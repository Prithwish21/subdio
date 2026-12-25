import { api, type Location, type Moment, type Motion, type Problem, type Snapshot, type Theme } from "./bridge";
import {
  cloudChange, cloudHeight, cloudsNear, cloudWord, comfort, compassPoint, dewPoint, feelsLike, moonLit, moonName, sunTimes, windName,
  type CloudHour,
} from "./details";
import { attachFinder, loadPlaces, type Choice } from "./finder";
import { iconFor, moonPhase, type Look } from "./icons";
import type { Point, StreetMap } from "./map";
import { Sky } from "./particles";

const $ = <T extends Element = HTMLElement>(selector: string, root: ParentNode = document): T => {
  const element = root.querySelector<T>(selector);
  if (!element) throw new Error(`missing element: ${selector}`);
  return element;
};

const EASE = "cubic-bezier(0.22, 1, 0.36, 1)";
const root = document.documentElement;
const SPRING = getComputedStyle(root).getPropertyValue("--spring");
const sky = new Sky($<HTMLCanvasElement>("#sky"), stepAmbientMotion);

const still = matchMedia("(prefers-reduced-motion: reduce)");

let snapshot: Snapshot = window.SNAPSHOT;
let scene: string | null = null;
/** False until the first picture is up: it appears at once, without a fade. */
let started = false;

// ----------------------------------------------------------- Ambient motion

let ambient: Animation[] = [];

/**
 * Left alone, the endless CSS animations (icon, status dot, alert) redraw at the
 * full rate of the display. They are paused and moved along by the canvas loop
 * instead, so one loop sets the pace for everything and stopping it stops all.
 */
function stepAmbientMotion(milliseconds: number): void {
  for (const animation of ambient) animation.currentTime = milliseconds;
}

/** Call after anything that adds or removes an endless animation. */
function adoptAmbientMotion(): void {
  ambient = document.getAnimations().filter((a) => a.effect?.getTiming().iterations === Infinity);
  for (const animation of ambient) animation.pause();
}

// ---------------------------------------------------------------- Rendering

/** Changes text with a short rise and fade, only when it is really different. */
function setText(selector: string, text: string, animate = true): void {
  const element = $(selector);
  if (element.textContent === text) return;
  element.textContent = text;
  element.classList.toggle("missing", text === "—");
  if (!animate || !started) return;
  element.animate(
    [
      { opacity: 0, transform: "translateY(6px)" },
      { opacity: 1, transform: "none" },
    ],
    { duration: 420, easing: EASE },
  );
}

const fixed = (value: number | null | undefined, digits: number) => (value == null ? "—" : value.toFixed(digits));

const rolling = new Map<string, { value: number; frame: number }>();

/** Runs a number up or down to its new value: slowly for news, quickly under a finger. */
function setNumber(selector: string, value: number | null | undefined, digits: number, animate = true): void {
  const element = $(selector);
  const from = rolling.get(selector);
  if (from) cancelAnimationFrame(from.frame);
  if (value == null || !from || !started || still.matches) {
    if (value == null) rolling.delete(selector);
    else rolling.set(selector, { value, frame: 0 });
    setText(selector, fixed(value, digits), animate);
    return;
  }
  const start = from.value;
  const began = performance.now();
  const duration = animate ? 700 : 180;
  const step = (now: number) => {
    const t = Math.min(1, Math.max(0, (now - began) / duration));
    const current = t === 1 ? value : start + (value - start) * (1 - (1 - t) ** 3);
    element.textContent = current.toFixed(digits);
    rolling.set(selector, { value: current, frame: t === 1 ? 0 : requestAnimationFrame(step) });
  };
  if (start.toFixed(digits) === value.toFixed(digits)) element.textContent = value.toFixed(digits);
  else step(began);
}

const PROBLEMS: Record<Problem, string> = {
  quota_exceeded: "Quota limit reached",
  invalid_key: "API key not accepted",
  unsupported: "Location not covered",
  refused: "Weather Union is busy",
  unavailable: "Station unavailable",
  offline: "Offline",
};

function render(next: Snapshot): void {
  snapshot = next;
  if (next.theme !== root.dataset.theme) paintTheme(next.theme);
  sky.setMotion(next.motion);
  if (!next.demo) scene = null;

  setText("#place-name", next.demo ? "Demo" : (next.location?.name ?? "Subdio"));
  $("#dot").classList.toggle("live", next.now !== null && next.problem === null && !next.demo);
  renderGreeting(next.name);
  renderWelcome(next);

  const alert = next.alerts[0];
  $("#alert").hidden = !alert;
  if (alert) {
    $("#alert-title").textContent = alert.title;
    $("#alert-detail").textContent = alert.detail;
  }

  locate();
  buildDay(next.history);
  if (looking === null) renderMoment(next.now);
  renderUpdated();
  renderSettings(next);
  void renderExtras(next);
  adoptAmbientMotion();
}

/** Draws one reading: the live one, or an earlier one picked from the day strip. */
function renderMoment(moment: Moment | null, animate = true): void {
  const reading = moment?.reading;
  // A rain gauge has no thermometer, so its own measurement takes the big spot.
  const gauge = reading !== undefined && reading.temperature === null;
  setNumber("#value", gauge ? reading.rain_accumulation : reading?.temperature, 1, animate);
  const unit = $("#unit");
  unit.textContent = gauge ? "mm today" : reading ? "°" : "";
  unit.classList.toggle("small", gauge);

  const cover = snapshot.extras.details ? (cloudsFor(moment)?.cover ?? 0) : 0;
  // The stations can't see clouds, so "clear" only means that it is dry.
  const label = moment?.label.startsWith("Clear") && cover >= 35 ? (cover < 65 ? "Partly cloudy" : "Cloudy") : moment?.label;
  setText("#label", label ?? (snapshot.location && !snapshot.problem ? "Loading" : ""), animate);
  setText("#note", gauge ? "This station reports no temperature" : "", animate);
  renderSky(moment, label === "Cloudy", animate);

  setNumber("#humidity", reading?.humidity, 0, animate);
  setNumber("#wind", reading?.wind_speed == null ? null : reading.wind_speed * 3.6, 0, animate);
  pointCompass(reading?.wind_speed == null ? null : reading.wind_direction);
  setNumber("#rain", reading?.rain_intensity, 2, animate);
  setNumber("#rain-total", reading?.rain_accumulation, 1, animate);
  if (snapshot.extras.details) renderDetails(moment, animate);
}

function renderSky(moment: Moment | null, cloudy: boolean, animate: boolean): void {
  const icon = $("#icon");
  if (!moment) {
    icon.replaceChildren();
    delete root.dataset.look;
    return;
  }
  const { reading, condition } = moment;
  // Without a humidity sensor "no rain" is all we know, so don't draw a clear sky.
  const look: Look = cloudy ? "cloudy" : reading.humidity === null && condition.startsWith("clear") ? "dry" : condition;
  if (root.dataset.look !== look) {
    root.dataset.look = look;
    icon.innerHTML = iconFor(look, moment.at);
    adoptAmbientMotion();
    if (started) drawOn(icon, animate ? 900 : 260);
  }
  sky.show(cloudy ? "humid_haze" : condition, reading.rain_intensity ?? 0, reading.wind_speed ?? 0, reading.wind_direction ?? 0);
}

/** Draws an icon's lines as if with a pen. */
function drawOn(icon: Element, duration: number): void {
  for (const line of icon.querySelectorAll("path:not(.solid), circle")) {
    line.setAttribute("pathLength", "1");
    line.animate(
      [
        { strokeDasharray: "1 1", strokeDashoffset: 1 },
        { strokeDasharray: "1 1", strokeDashoffset: 0 },
      ],
      { duration, easing: EASE },
    );
  }
  icon.animate([{ opacity: 0 }, { opacity: 1 }], { duration: duration / 2, easing: "ease-out" });
}

function renderGreeting(name: string | null): void {
  const hour = new Date().getHours();
  const part = hour < 5 ? "Up late" : hour < 12 ? "Good morning" : hour < 17 ? "Good afternoon" : hour < 23 ? "Good evening" : "Up late";
  setText("#greeting", name ? `${part}, ${name}` : "");
}

let heading = 0;

/** The API gives the direction wind comes from; the arrow shows where it goes. */
function pointCompass(from: number | null): void {
  const compass = $<SVGElement>("#compass");
  compass.toggleAttribute("hidden", from === null);
  if (from === null) return;
  // Turn the short way round instead of unwinding through north.
  const turn = ((((from + 180 - heading) % 360) + 540) % 360) - 180;
  heading += turn;
  compass.style.transform = `rotate(${heading}deg)`;
}

function age(seconds: number): string {
  if (seconds < 60) return "just now";
  if (seconds < 3600) return `${Math.floor(seconds / 60)}m ago`;
  if (seconds < 86400) return `${Math.floor(seconds / 3600)}h ago`;
  return `${Math.floor(seconds / 86400)}d ago`;
}

const clockTime = (at: number) => new Date(at * 1000).toLocaleTimeString([], { hour: "numeric", minute: "2-digit" });

function renderUpdated(): void {
  const { demo, problem, now } = snapshot;
  const seen = looking === null ? null : slots[looking];
  if (seen) {
    $("#updated").textContent = `Looking back at ${clockTime(seen.at)}`;
    return;
  }
  const updated = now === null ? "" : `Updated ${age(Date.now() / 1000 - now.at)}`;
  const parts = demo ? ["Sample data"] : [problem ? PROBLEMS[problem] : "", updated];
  $("#updated").textContent = parts.filter(Boolean).join(" · ");
}

// ------------------------------------------------------------------- Extras

function renderDetails(moment: Moment | null, animate: boolean): void {
  const reading = moment?.reading;
  const dew = reading ? dewPoint(reading) : null;
  setNumber("#feels", reading ? feelsLike(reading) : null, 0, animate);
  setNumber("#dew", dew, 0, animate);
  setText("#comfort", dew === null ? "" : comfort(dew), animate);

  const temperatures = [...snapshot.history, ...(moment ? [moment] : [])].flatMap((m) => m.reading.temperature ?? []);
  setNumber("#high", temperatures.length ? Math.max(...temperatures) : null, 0, animate);
  setNumber("#low", temperatures.length ? Math.min(...temperatures) : null, 0, animate);

  const { wind_speed: speed = null, wind_direction: from = null } = reading ?? {};
  setText("#wind-name", speed === null ? "—" : windName(speed), animate);
  setText("#wind-from", speed === null ? "Not reported now" : from === null || speed < 0.5 ? "" : `from the ${compassPoint(from)}`, animate);
  setNumber("#pm-2-5", reading?.pm_2_5, 0, animate);
  const coarse = reading?.pm_10;
  setText("#air-note", coarse != null ? `${coarse.toFixed(0)} PM10` : reading?.pm_2_5 == null ? "Not measured here" : "", animate);

  const at = moment ? moment.at * 1000 : Date.now();
  const phase = moonPhase(at / 1000);
  setText("#moon-name", moonName(phase), animate);
  setText("#moon-lit", `${moonLit(phase)}% lit`, animate);
  renderSun(at);
  renderClouds(moment, animate);
}

function renderSun(at: number): void {
  const sun = spot ? sunTimes(spot.latitude, spot.longitude, new Date(at)) : null;
  $("#sun").hidden = sun === null;
  if (!sun) return;
  const minutes = Math.round((sun.set - sun.rise) / 60_000);
  $("#sunrise").textContent = `Sunrise ${clockTime(sun.rise / 1000)}`;
  $("#sunset").textContent = `Sunset ${clockTime(sun.set / 1000)}`;
  $("#daylight").textContent = `${Math.floor(minutes / 60)} h ${minutes % 60} m`;
  const along = Math.min(1, Math.max(0, (at - sun.rise) / (sun.set - sun.rise)));
  $("#sun").style.setProperty("--sun", along.toFixed(4));
  $("#sun").classList.toggle("night", at < sun.rise || at > sun.set);
}

function renderClouds(moment: Moment | null, animate: boolean): void {
  $("#clouds").hidden = snapshot.demo || spot === null;
  const cloud = cloudsFor(moment);
  const later = cloud && cloudsNear(clouds, cloud.at + 3 * 3600);
  const [height, range] = cloud ? cloudHeight(cloud) : ["—", ""];
  setText("#cloud-word", cloud ? cloudWord(cloud.cover) : "—", animate);
  setText("#cloud-cover", cloud ? `${cloud.cover.toFixed(0)}% of the sky` : "Not known now", animate);
  setText("#cloud-height", height, animate);
  setText("#cloud-range", range, animate);
  setText("#cloud-later", later ? `${later.cover.toFixed(0)}%` : "—", animate);
  setText("#cloud-change", cloud && later ? cloudChange(cloud.cover, later.cover) : "", animate);
}

const CLOUDS_FRESH_MS = 30 * 60_000;
const CLOUDS_RETRY_MS = 5 * 60_000;

/** Where the place is on the map, once known. */
let spot: Point | null = null;
/** The place that `spot` and `clouds` belong to. */
let spotOf = "";
let clouds: CloudHour[] = [];
let cloudsDue = 0;

/** The clouds at the moment that is shown: now, or an earlier one from the day strip. */
function cloudsFor(moment: Moment | null): CloudHour | null {
  if (snapshot.demo) return null;
  return cloudsNear(clouds, looking === null || !moment ? Date.now() / 1000 : moment.at);
}

/** Finds the position the extras need. A station is saved by its ID, so its position is in the list. */
function locate(): void {
  const { location, extras } = snapshot;
  if (!extras.details && !extras.map) return;
  const key = JSON.stringify(location);
  if (key !== spotOf) {
    spotOf = key;
    spot = location?.kind === "coords" ? location : null;
    clouds = [];
    cloudsDue = 0;
    if (location?.kind === "locality") {
      void loadPlaces().then(({ stations }) => {
        if (key !== spotOf) return;
        spot = stations.find((s) => s.id === location.id) ?? null;
        if (spot) redrawPlace();
      });
    }
  }
  void loadClouds();
}

function redrawPlace(): void {
  renderMoment(looking === null ? snapshot.now : (slots[looking] ?? null));
  void renderExtras(snapshot);
  void loadClouds();
}

/** Asks at most twice an hour, and only while the window is open. */
async function loadClouds(): Promise<void> {
  if (!snapshot.extras.details || snapshot.demo || !spot || Date.now() < cloudsDue) return;
  const key = spotOf;
  cloudsDue = Date.now() + CLOUDS_FRESH_MS;
  try {
    const hours = await api.clouds(spot.latitude, spot.longitude);
    if (key !== spotOf) return;
    clouds = hours;
    redrawPlace();
  } catch {
    if (key === spotOf) cloudsDue = Date.now() + CLOUDS_RETRY_MS;
  }
}

let map: StreetMap | null = null;
let picked: Point | null = null;

/** The map's code is only loaded once someone turns the map on. */
async function renderExtras(s: Snapshot): Promise<void> {
  const { details, map: wantsMap } = s.extras;
  $("#details").hidden = !details;
  $("#map").hidden = !wantsMap;
  $("#more").hidden = !details && !wantsMap;
  $<HTMLInputElement>("#show-details").checked = details;
  $<HTMLInputElement>("#show-map").checked = wantsMap;
  if (!wantsMap) {
    map?.release();
    return;
  }
  if (!map) {
    const { StreetMap } = await import("./map");
    map ??= new StreetMap($<HTMLCanvasElement>("#map-canvas"), onPick);
    paintMap();
  }
  map.show(spot);
}

function paintMap(): void {
  const style = getComputedStyle(root);
  const colour = (name: string) => style.getPropertyValue(name).trim();
  map?.setPalette({ paper: colour("--bg"), ink: colour("--text"), dark: toneOf(root.dataset.theme as Theme) === "dark" });
}

const MAP_HINT = "Click anywhere to check the weather there.";

function onPick(point: Point | null): void {
  picked = point;
  $("#map-use").hidden = point === null;
  $("#map-message").textContent = point ? `${point.latitude.toFixed(4)}, ${point.longitude.toFixed(4)}` : MAP_HINT;
}

$("#map-in").addEventListener("click", () => map?.zoomBy(1));
$("#map-out").addEventListener("click", () => map?.zoomBy(-1));
$("#map-credits").addEventListener("click", () => void api.openLink("map_credits"));
$("#website").addEventListener("click", () => void api.openLink("website"));
$("#cloud-credits").addEventListener("click", () => void api.openLink("cloud_credits"));
$("#map-use").addEventListener("click", async () => {
  if (!picked) return;
  const button = $<HTMLButtonElement>("#map-use");
  button.disabled = true;
  try {
    render(await api.setLocation({ kind: "coords", name: "", ...picked }));
    main.scrollTo({ top: 0, behavior: "smooth" });
  } catch (error) {
    $("#map-message").textContent = String(error);
  } finally {
    button.disabled = false;
  }
});

const main = $("#main");
main.addEventListener("scroll", () => sky.setScroll(main.scrollTop), { passive: true });
$("#more").addEventListener("click", () => main.scrollTo({ top: $("#page").clientHeight, behavior: "smooth" }));

for (const name of ["details", "map"] as const) {
  $("#show-" + name).addEventListener("change", (e) => {
    snapshot.extras[name] = (e.target as HTMLInputElement).checked;
    locate();
    if (looking === null) renderMoment(snapshot.now, false);
    void renderExtras(snapshot);
    void api.setExtras(snapshot.extras);
  });
}

$("#icon").addEventListener("click", () => {
  sky.stir();
  $("#icon svg").animate([{ transform: "scale(0.86) rotate(-6deg)" }, { transform: "none" }], { duration: 700, easing: SPRING });
});

// ---------------------------------------------------------------- Day strip

const SLOTS = 48;
const SLOT_SECONDS = 1800;

/** The latest reading in each half hour, oldest first. Gaps stay empty. */
let slots: (Moment | undefined)[] = [];
/** The slot being looked at, or null when showing live weather. */
let looking: number | null = null;

const day = $("#day");
day.append(
  ...Array.from({ length: SLOTS }, (_, i) => {
    const bar = document.createElement("i");
    bar.style.setProperty("--i", String(i));
    return bar;
  }),
);

function buildDay(history: Moment[]): void {
  const end = Date.now() / 1000;
  slots = new Array<Moment | undefined>(SLOTS).fill(undefined);
  for (const moment of history) {
    const slot = SLOTS - 1 - Math.floor((end - moment.at) / SLOT_SECONDS);
    if (slot >= 0) slots[Math.min(slot, SLOTS - 1)] = moment;
  }
  const temperatures = slots.flatMap((m) => m?.reading.temperature ?? []);
  const low = Math.min(...temperatures);
  const spread = Math.max(4, Math.max(...temperatures) - low);
  slots.forEach((moment, i) => {
    const bar = day.children[i] as HTMLElement;
    const temperature = moment?.reading.temperature;
    const height = temperature == null ? 0.2 : 0.3 + 0.7 * ((temperature - low) / spread);
    bar.style.transform = `scaleY(${moment ? height.toFixed(3) : 0.08})`;
    bar.className = !moment ? "empty" : (moment.reading.rain_intensity ?? 0) > 0 ? "wet" : "";
  });
  const times = [0, 12, 24, 36].map((slot) => {
    const at = new Date((end - (SLOTS - slot) * SLOT_SECONDS) * 1000);
    return at.toLocaleTimeString([], { hour: "numeric" });
  });
  $("#day-times").replaceChildren(
    ...[...times, "Now"].map((text) => Object.assign(document.createElement("span"), { textContent: text })),
  );
  markLooking();
}

function lookAt(slot: number | null): void {
  let next = slot;
  if (next !== null) {
    // Land on the nearest half hour that has a reading.
    const wanted = Math.min(SLOTS - 1, Math.max(0, next));
    const known = slots.flatMap((m, i) => (m ? [i] : []));
    if (known.length < 2) return;
    next = known.reduce((best, i) => (Math.abs(i - wanted) < Math.abs(best - wanted) ? i : best));
    if (next === known[known.length - 1]) next = null;
  }
  if (next === looking) return;
  looking = next;
  renderMoment(next === null ? snapshot.now : slots[next]!, false);
  renderUpdated();
  markLooking();
}

function markLooking(): void {
  [...day.children].forEach((bar, i) => bar.classList.toggle("here", i === looking));
  day.classList.toggle("looking", looking !== null);
  root.classList.toggle("past", looking !== null);
  day.ariaValueNow = String(looking ?? SLOTS - 1);
  const seen = looking === null ? null : slots[looking];
  day.ariaValueText = seen ? `${clockTime(seen.at)}, ${seen.label}` : "Now";
}

const slotUnder = (event: PointerEvent) => {
  const box = day.getBoundingClientRect();
  return Math.floor(((event.clientX - box.left) / box.width) * SLOTS);
};
day.addEventListener("pointerdown", (e) => {
  day.setPointerCapture(e.pointerId);
  lookAt(slotUnder(e));
});
day.addEventListener("pointermove", (e) => lookAt(slotUnder(e)));
day.addEventListener("pointerleave", () => lookAt(null));
day.addEventListener("pointerup", (e) => day.releasePointerCapture(e.pointerId));
day.addEventListener("blur", () => lookAt(null));
day.addEventListener("keydown", (e) => {
  const from = looking ?? SLOTS - 1;
  if (e.key === "ArrowLeft") {
    const earlier = slots.findLastIndex((m, i) => m !== undefined && i < from);
    if (earlier >= 0) lookAt(earlier);
  } else if (e.key === "ArrowRight") {
    const later = slots.findIndex((m, i) => m !== undefined && i > from);
    lookAt(later < 0 ? null : later);
  } else if (e.key === "Escape" || e.key === "End") lookAt(null);
  else if (e.key === "Home") lookAt(0);
  else return;
  e.preventDefault();
});

// -------------------------------------------------------------------- Theme

type Tone = "dark" | "light";

const THEMES: [id: Theme, name: string, tone: Tone][] = [
  ["black", "Black", "dark"],
  ["white", "White", "light"],
  ["monsoon", "Monsoon", "dark"],
  ["indigo", "Indigo", "dark"],
  ["marigold", "Marigold", "light"],
  ["lotus", "Lotus", "light"],
];

const toneOf = (theme: Theme) => THEMES.find(([id]) => id === theme)![2];

function paintTheme(theme: Theme): void {
  root.dataset.theme = theme;
  // Remembered so the light/dark button returns to the pair of themes you like.
  localStorage.setItem(toneOf(theme), theme);
  sky.setInk(getComputedStyle(root).getPropertyValue("--ink").trim());
  paintMap();
  for (const swatch of $("#themes").children) swatch.ariaChecked = String((swatch as HTMLElement).dataset.theme === theme);
}

function chooseTheme(theme: Theme): void {
  if (theme === root.dataset.theme) return;
  snapshot.theme = theme;
  // One cross-fade of the whole window; timing is in styles.css.
  if (still.matches) paintTheme(theme);
  else document.startViewTransition(() => paintTheme(theme));
  void api.setTheme(theme);
}

/** The most recently used theme of the opposite tone, or plain black or white. */
function opposite(theme: Theme): Theme {
  const tone: Tone = toneOf(theme) === "dark" ? "light" : "dark";
  const last = THEMES.find(([id, , t]) => t === tone && id === localStorage.getItem(tone));
  return last?.[0] ?? (tone === "dark" ? "black" : "white");
}

for (const [id, name] of THEMES) {
  const swatch = document.createElement("button");
  swatch.type = "button";
  swatch.className = "swatch";
  swatch.role = "radio";
  swatch.dataset.theme = id;
  swatch.title = name;
  swatch.ariaLabel = name;
  swatch.addEventListener("click", () => chooseTheme(id));
  $("#themes").append(swatch);
}

$("#theme").addEventListener("click", () => {
  const theme = root.dataset.theme as Theme;
  const at = THEMES.findIndex(([id]) => id === theme);
  chooseTheme(snapshot.cycle_themes ? THEMES[(at + 1) % THEMES.length]![0] : opposite(theme));
});

function labelThemeButton(): void {
  const text = snapshot.cycle_themes ? "Next theme" : toneOf(snapshot.theme) === "dark" ? "Switch to light" : "Switch to dark";
  $("#theme").title = text;
  $("#theme").ariaLabel = text;
}

$("#theme").addEventListener("pointerenter", labelThemeButton);
$("#top-button").addEventListener("change", (e) => {
  snapshot.cycle_themes = (e.target as HTMLInputElement).value === "all";
  labelThemeButton();
  void api.setCycleThemes(snapshot.cycle_themes);
});

// ------------------------------------------------------------------- Motion

const MOTION_HINTS: Record<Motion, string> = {
  smooth: "As fast as your display allows. Rests while you use another app.",
  normal: "30 frames a second, to save power. Rests while you use another app.",
};

$("#motion").addEventListener("change", (e) => {
  const motion = (e.target as HTMLInputElement).value as Motion;
  snapshot.motion = motion;
  sky.setMotion(motion);
  $("#motion-hint").textContent = MOTION_HINTS[motion];
  void api.setMotion(motion);
});

// ------------------------------------------------------------------ Refresh

let turns = 0;
let refreshing = false;

async function refresh(): Promise<void> {
  if (refreshing) return;
  refreshing = true;
  $<SVGElement>("#refresh svg").style.transform = `rotate(${++turns * 360}deg)`;
  try {
    const { fetched, snapshot: next } = await api.refresh();
    render(next);
    if (!fetched) nudge($("#updated"));
  } finally {
    refreshing = false;
  }
}

$("#refresh").addEventListener("click", () => void refresh());

function nudge(element: HTMLElement): void {
  element.classList.remove("nudge");
  void element.offsetWidth; // Restarts the animation.
  element.classList.add("nudge");
}

// ------------------------------------------------------------------- Sheets

const isOpen = (selector: string) => $(selector).classList.contains("open");

function toggleSheet(selector: string, open: boolean): void {
  const sheet = $(selector);
  sheet.classList.toggle("open", open);
  sheet.inert = !open;
}

function toggleSettings(open: boolean): void {
  if (open === isOpen("#settings") || (open && isOpen("#welcome"))) return;
  toggleSheet("#settings", open);
  $("#main").inert = open || isOpen("#welcome");
  $(open ? "#close-settings" : "#open-settings").focus({ preventScroll: true });
}

$("#open-settings").addEventListener("click", () => toggleSettings(true));
$("#close-settings").addEventListener("click", () => toggleSettings(false));
$("#minimize").addEventListener("click", () => void api.minimize());
$("#close").addEventListener("click", () => void api.hide());

addEventListener("keydown", (e) => {
  if (e.key === "Escape") toggleSettings(false);
  else if (e.ctrlKey && e.key === ",") toggleSettings(!isOpen("#settings"));
  else if (e.key === "F5" || (e.ctrlKey && e.key === "r")) void refresh();
  else return;
  e.preventDefault();
});

// -------------------------------------------------------------- First start

function renderWelcome(s: Snapshot): void {
  const step = s.demo ? null : s.name === null ? "name" : s.key_hint === "" ? "key" : s.location === null ? "place" : null;
  toggleSheet("#welcome", step !== null);
  $("#main").inert = step !== null || isOpen("#settings");
  // Every setting behind this button is asked for here first.
  $("#open-settings").toggleAttribute("disabled", step !== null);
  if (step === null) return;
  for (const panel of document.querySelectorAll<HTMLElement>("#welcome [data-step]")) {
    const show = panel.dataset.step === step;
    if (show && panel.hidden) {
      panel.hidden = false;
      panel.animate([{ opacity: 0, transform: "translateX(24px)" }, { opacity: 1, transform: "none" }], { duration: 480, easing: EASE });
      panel.querySelector("input")?.focus();
    } else if (!show) panel.hidden = true;
  }
}

const saveName = async (name: string) => render(await api.setName(name));

$("#welcome-name").addEventListener("submit", (e) => {
  e.preventDefault();
  void saveName($<HTMLInputElement>("#welcome-name input").value);
});
$("#welcome-name [data-skip]").addEventListener("click", () => void saveName(""));
$("#name").addEventListener("change", (e) => void saveName((e.target as HTMLInputElement).value));
$("#try-demo").addEventListener("click", () => void playScene("rain"));

/** Runs a form's request with its button disabled and any error shown beside it. */
async function submitForm(form: HTMLFormElement, busy: string, request: () => Promise<Snapshot>): Promise<void> {
  const message = $(".message", form);
  const button = $<HTMLButtonElement>(".primary", form);
  const label = button.textContent;
  message.textContent = "";
  button.disabled = true;
  button.textContent = busy;
  try {
    const next = await request();
    form.reset();
    form.dispatchEvent(new Event("input"));
    toggleSettings(false);
    render(next);
  } catch (error) {
    message.textContent = String(error);
  } finally {
    button.disabled = false;
    button.textContent = label;
  }
}

function buildKeyForm(slot: Element): void {
  slot.append($<HTMLTemplateElement>("#key-form").content.cloneNode(true));
  $("[data-dashboard]", slot).addEventListener("click", () => void api.openLink("dashboard"));
  const form = $<HTMLFormElement>("form", slot);
  form.addEventListener("submit", (event) => {
    event.preventDefault();
    void submitForm(form, "Checking", () => api.setApiKey($<HTMLInputElement>("input", form).value));
  });
}

// ----------------------------------------------------------------- Location

/** The cities with full weather stations. Everywhere else only rain is measured. */
const CITIES = ["Kolkata", "Delhi", "Mumbai", "Bengaluru", "Hyderabad", "Chennai", "Pune"];

function buildLocationForm(slot: Element): void {
  slot.append($<HTMLTemplateElement>("#location-form").content.cloneNode(true));
  const form = $<HTMLFormElement>("form", slot);
  const field = (name: string) => $<HTMLInputElement>(`input[name="${name}"]`, form);
  const mode = () => $<HTMLInputElement>('input[name="mode"]:checked', form).value;
  const message = $(".message", form);
  const firstStart = slot.closest("#welcome") !== null;
  let exact = false;
  let chosen: Choice | null = null;

  const sync = () => {
    $(".find", form).hidden = $("[data-cities]", form).hidden = exact;
    $(".exact", form).hidden = !exact;
    // In Settings a pick is used at once. The first start has one more choice below.
    $(".primary", form).hidden = !exact && !firstStart;
    $("[data-switch]", form).textContent = exact ? "Search by name" : "Enter coordinates or an ID";
    for (const group of form.querySelectorAll<HTMLElement>("[data-mode]")) group.hidden = group.dataset.mode !== mode();
    for (const chip of form.querySelectorAll<HTMLElement>(".chip")) {
      chip.ariaPressed = String(chip.textContent === chosen?.name);
    }
  };

  const send = (location: Location, fallbacks: Location[] = []) =>
    submitForm(form, "Checking", async () => {
      const next = await api.setLocation(location, fallbacks);
      if (firstStart) await keepReady($<HTMLInputElement>("#welcome-ready").checked);
      return next;
    });

  const useChoice = ({ name, stations }: Choice) => {
    const [location, ...fallbacks] = stations.map(({ id }): Location => ({ kind: "locality", name, id }));
    if (location) void send(location, fallbacks);
  };

  const choose = (choice: Choice) => {
    chosen = choice;
    message.textContent = "";
    sync();
    if (!firstStart) useChoice(choice);
  };

  const finder = attachFinder({
    input: field("query"),
    box: $(".find", form),
    status: message,
    here: () => {
      const at = snapshot.location;
      return at?.kind === "locality" ? { id: at.id } : at;
    },
    choose,
  });

  for (const name of CITIES) {
    const chip = makeChip(name, async () => {
      const city = (await loadPlaces()).city(name);
      if (!city) return;
      field("query").value = name;
      choose({ name, stations: city.stations });
    });
    $("[data-cities]", form).append(chip);
  }

  $("[data-switch]", form).addEventListener("click", () => {
    exact = !exact;
    message.textContent = "";
    sync();
    field(exact ? "latitude" : "query").focus();
  });
  form.addEventListener("input", (event) => {
    if (event.target === field("query")) chosen = null;
    sync();
  });
  form.addEventListener("reset", () => (chosen = null));
  sync();

  form.addEventListener("submit", (event) => {
    event.preventDefault();
    if (!exact) {
      const choice = chosen ?? finder.best();
      if (choice) useChoice(choice);
      else message.textContent ||= "Type a place and pick it from the list.";
      return;
    }
    const name = field("name").value;
    let location: Location = { kind: "locality", name, id: field("id").value };
    if (mode() === "coords") {
      const latitude = parseFloat(field("latitude").value);
      const longitude = parseFloat(field("longitude").value);
      if (Number.isNaN(latitude) || Number.isNaN(longitude)) {
        message.textContent = "Enter a latitude and a longitude.";
        return;
      }
      location = { kind: "coords", name, latitude, longitude };
    }
    void send(location);
  });
}

function makeChip(text: string, onClick: () => void): HTMLButtonElement {
  const chip = document.createElement("button");
  chip.type = "button";
  chip.className = "chip";
  chip.textContent = text;
  chip.ariaPressed = "false";
  chip.addEventListener("click", onClick);
  return chip;
}

// ----------------------------------------------------------------- Settings

const SCENES: [id: string | null, name: string][] = [
  [null, "Off"],
  ["clear_day", "Clear"],
  ["clear_night", "Night"],
  ["rain", "Rain"],
  ["heavy_rain", "Heavy rain"],
  ["windy", "Windy"],
  ["humid_haze", "Haze"],
  ["extreme_heat", "Heat"],
  ["cold_wave", "Cold"],
  ["rain_gauge", "Rain gauge"],
];

async function playScene(id: string | null): Promise<void> {
  const next = await api.setDemo(id);
  scene = id;
  toggleSettings(false);
  render(next);
}

for (const [id, name] of SCENES) {
  const chip = makeChip(name, () => void playScene(id));
  chip.dataset.scene = id ?? "";
  $("#scenes").append(chip);
}

const ready = $<HTMLInputElement>("#ready");
ready.addEventListener("change", () => void keepReady(ready.checked));

async function keepReady(wanted: boolean): Promise<void> {
  const message = $("#ready-message");
  message.textContent = "";
  ready.checked = wanted;
  try {
    await api.setStartsWithWindows(wanted);
  } catch (error) {
    ready.checked = !wanted;
    message.textContent = String(error);
  }
}

const alertsForm = $<HTMLFormElement>("#alerts-form");
const LEVELS = ["rain", "heavy_rain", "heat", "cold", "wind"] as const;
const alertInput = (name: string) => $<HTMLInputElement>(`[name="${name}"]`, alertsForm);

function renderSettings(s: Snapshot): void {
  $("#calls").textContent = `${s.calls_today} / ${s.daily_limit} calls`;
  $("#calls-bar").style.transform = `scaleX(${Math.min(1, s.calls_today / s.daily_limit)})`;
  $("#key-hint").textContent = s.key_hint || "None yet";
  $<HTMLInputElement>(`#motion [value="${s.motion}"]`).checked = true;
  $("#motion-hint").textContent = MOTION_HINTS[s.motion];
  $<HTMLInputElement>(`#top-button [value="${s.cycle_themes ? "all" : "pair"}"]`).checked = true;
  labelThemeButton();
  for (const chip of document.querySelectorAll<HTMLElement>("#scenes .chip")) {
    chip.ariaPressed = String(chip.dataset.scene === (scene ?? ""));
  }
  // Never overwrite a field while someone is typing in it.
  const name = $<HTMLInputElement>("#name");
  if (document.activeElement !== name) name.value = s.name ?? "";
  if (alertsForm.contains(document.activeElement)) return;
  alertInput("notifications").checked = s.notifications;
  for (const level of LEVELS) alertInput(level).value = String(s.thresholds[level]);
}

alertsForm.addEventListener("submit", (e) => e.preventDefault());
alertsForm.addEventListener("change", async () => {
  const message = $(".message", alertsForm);
  const level = (name: (typeof LEVELS)[number]) => alertInput(name).valueAsNumber;
  if (LEVELS.some((name) => Number.isNaN(level(name)))) {
    message.textContent = "Every alert level needs a number.";
    return;
  }
  try {
    const next = await api.setAlerts(alertInput("notifications").checked, {
      rain: level("rain"),
      heavy_rain: level("heavy_rain"),
      heat: level("heat"),
      cold: level("cold"),
      wind: level("wind"),
    });
    message.textContent = "";
    render(next);
  } catch (error) {
    message.textContent = String(error);
  }
});

// --------------------------------------------------------- Sleep and startup

let shown = true;
let clock = 0;

/**
 * Motion is only for someone who is looking. It eases to rest while another app
 * is in front, and stops at once when the window is hidden.
 */
function updateAwake(): void {
  const visible = shown && document.visibilityState === "visible";
  sky.setPace(!visible ? "off" : document.hasFocus() ? "run" : "rest");
  clearInterval(clock);
  if (visible) {
    renderUpdated();
    clock = setInterval(renderUpdated, 30_000);
  }
}

document.addEventListener("visibilitychange", updateAwake);
addEventListener("focus", updateAwake);
addEventListener("blur", updateAwake);

addEventListener("pointermove", (e) => sky.lookTowards((e.clientX / innerWidth) * 2 - 1, (e.clientY / innerHeight) * 2 - 1));
document.addEventListener("pointerleave", () => sky.lookTowards(0, 0));

/**
 * The window is still invisible when this runs. It fades in as soon as the page
 * has drawn, and the weather rises into place along with it.
 */
function arrive(): void {
  requestAnimationFrame(() =>
    requestAnimationFrame(() => {
      if (!still.matches) {
        for (const part of [$(".bar"), main]) {
          part.animate([{ transform: "translateY(16px)" }, { transform: "none" }], { duration: 520, easing: EASE });
        }
      }
      void api.painted();
    }),
  );
}

async function start(): Promise<void> {
  document.querySelectorAll("[data-key-form]").forEach(buildKeyForm);
  document.querySelectorAll("[data-location-form]").forEach(buildLocationForm);
  // The data came with the page, so the very first frame shows the weather.
  render(snapshot);
  updateAwake();
  requestAnimationFrame(() => (started = true));
  arrive();

  await api.onWeather(render);
  // Opened from the tray, it shows the weather and not where Settings was left.
  await api.onStowed(() => toggleSettings(false));
  await api.onVisible((visible) => {
    shown = visible;
    updateAwake();
    if (visible) arrive();
  });
  render(await api.snapshot()); // Anything that changed while the page loaded.
  ready.checked = await api.startsWithWindows();
}

void start();
