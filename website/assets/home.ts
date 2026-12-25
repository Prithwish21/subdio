/* The app's window on the first page. It shows live weather and can be used like the app.
   Without a server or a key it shows the app's own sample weather instead. */

import type { Condition, Reading } from "../../src/bridge";
import { comfort, compassPoint, dewPoint, feelsLike, moonLit, moonName, sunTimes, windName } from "../../src/details";
import { iconFor, moonPhase, type Look } from "../../src/icons";
import { Sky } from "../../src/particles";
import { attachFinder } from "./finder";

type Measured = Pick<Reading, "temperature" | "humidity" | "wind_speed" | "wind_direction" | "rain_intensity" | "rain_accumulation"> & { aqi_pm_10?: number | null; aqi_pm_2_point_5?: number | null };
interface Answer {
  problem: string | null;
  at: number;
  /** The server's clock, because the visitor's may be wrong. */
  now: number;
  reading: Measured | null;
  history: [at: number, temperature: number | null, rain: number | null][];
  spot: [latitude: number, longitude: number];
}

type Value = number | null;
const sample = (temperature: Value, humidity: Value, wind_speed: Value, wind_direction: Value, rain_intensity: Value = 0, rain_accumulation: Value = 0): Measured =>
  ({ temperature, humidity, wind_speed, wind_direction, rain_intensity, rain_accumulation });
const SAMPLES: Record<string, [Condition, Measured]> = {
  black: ["clear_day", sample(27.4, 48, 2.1, 140)],
  white: ["rain", sample(24.6, 88, 3.8, 200, 0.12, 6.4)],
  monsoon: ["heavy_rain", sample(23.1, 96, 6.5, 215, 0.62, 41.8)],
  indigo: ["clear_night", sample(19.2, 61, 1.2, 20)],
  marigold: ["clear_day", sample(41.7, 22, 3, 300)],
  lotus: ["windy", sample(25.8, 55, 12.4, 285)],
};

const root = document.documentElement;
const frame = document.querySelector<HTMLElement>(".window")!;
const find = <T extends HTMLElement = HTMLElement>(name: string) => frame.querySelector<T>(`[data-is=${name}]`)!;
const sky = new Sky(frame.querySelector("canvas")!, () => {});
/* A phone draws half as many pictures a second, which saves its battery. */
const small = matchMedia("(pointer: coarse), (max-width: 880px)").matches;
if (small) sky.setMotion("normal");
const wait = (ms: number) => new Promise((done) => setTimeout(done, ms));

/* ---- The app's rules, as in weather.rs ---- */

function conditionOf(r: Measured, at: number): Condition {
  const rain = r.rain_intensity ?? 0, hour = Math.floor((at + 19_800) / 3600) % 24;
  if (rain > 0.25) return "heavy_rain";
  if (rain > 0) return "rain";
  if ((r.wind_speed ?? 0) >= 8) return "windy";
  if ((r.humidity ?? 0) >= 85) return "humid_haze";
  return hour >= 6 && hour < 18 ? "clear_day" : "clear_night";
}
const LABELS: Record<Condition, string> = { heavy_rain: "Heavy rain", rain: "Rain", windy: "Windy", humid_haze: "Humid haze", clear_day: "Clear", clear_night: "Clear night" };

function alertOf({ rain_intensity: rain, temperature, wind_speed: wind }: Measured): [title: string, detail: string] | null {
  if (rain !== null && rain > 0.05) return [rain > 0.25 ? "Heavy rain" : "Rain starting", `${rain.toFixed(2)} mm/min`];
  if (temperature !== null && temperature >= 38) return ["Extreme heat", `${temperature.toFixed(1)} °C`];
  if (temperature !== null && temperature <= 8) return ["Cold wave", `${temperature.toFixed(1)} °C`];
  if (wind !== null && wind >= 10) return ["High wind", `${(wind * 3.6).toFixed(0)} km/h`];
  return null;
}

/* ---- What the window shows ---- */

let place = { id: "ZWL006995", name: "Bandra West" };
let live: Answer | null = null, received = 0, note = "";

const number = (value: number | null, digits: number) => (value === null ? "—" : value.toFixed(digits));

function draw(reading: Measured, condition: Condition, at: number): void {
  const gauge = reading.temperature === null, dry = reading.humidity === null && condition.startsWith("clear"), look: Look = dry ? "dry" : condition;
  const { wind_speed: wind, wind_direction: from } = reading, alert = alertOf(reading);
  const text: Record<string, string> = {
    temperature: number(gauge ? reading.rain_accumulation : reading.temperature, 1), unit: gauge ? "mm today" : "°", label: dry ? "No rain" : LABELS[condition],
    humidity: number(reading.humidity, 0), wind: number(wind === null ? null : wind * 3.6, 0), rain: number(reading.rain_intensity, 2), today: number(reading.rain_accumulation, 1),
  };
  for (const [name, value] of Object.entries(text)) find(name).textContent = value;
  find("unit").classList.toggle("small", gauge);
  find("icon").innerHTML = iconFor(look, at);
  find("compass").toggleAttribute("hidden", wind === null || from === null);
  find("compass").style.transform = `rotate(${(from ?? 0) + 180}deg)`;
  find("alert").hidden = !alert;
  if (alert) find("alert").replaceChildren(Object.assign(document.createElement("b"), { textContent: alert[0] }), alert[1]);
  sky.show(condition, reading.rain_intensity ?? 0, wind ?? 0, from ?? 0);
  drawMore(reading, at);
}

/** Worked out from the reading, as in the app. */
function drawMore(reading: Measured, at: number): void {
  const all: Reading = { device_type: 1, pm_2_5: null, pm_10: null, ...reading }, degrees = (value: number | null) => (value === null ? "—" : `${value.toFixed(0)}°`);
  const dew = dewPoint(all), { temperature, wind_speed: speed, wind_direction: from, aqi_pm_2_point_5: fine = null, aqi_pm_10: coarse = null } = reading;
  const day = live ? live.history.flatMap(([, measured]) => measured ?? []) : temperature === null ? [] : [temperature, temperature + 6.8];
  const [latitude, longitude] = live?.spot ?? [19.0689, 72.833], sun = sunTimes(latitude, longitude, new Date(at * 1000)), phase = moonPhase(at);
  const clock = (time: number) => new Date(time).toLocaleTimeString([], { hour: "numeric", minute: "2-digit", timeZone: "Asia/Kolkata" });
  const since = live?.history[0]?.[0];
  const text: Record<string, string> = {
    span: since && at - since < 82_800 ? `Since ${new Date(since * 1000).toLocaleTimeString([], { hour: "numeric", minute: "2-digit", timeZone: "Asia/Kolkata" })}` : "Last 24 hours",
    feels: degrees(feelsLike(all)), dew: degrees(dew), comfort: dew === null ? "" : comfort(dew),
    high: degrees(day.length ? Math.max(...day) : null), low: degrees(day.length ? Math.min(...day) : null),
    breeze: speed === null ? "—" : windName(speed), from: speed === null ? "Not measured now" : from === null || speed < 0.5 ? "" : `from the ${compassPoint(from)}`,
    moon: moonName(phase), lit: `${moonLit(phase)}% lit`,
    air: fine === null ? "—" : `${fine.toFixed(0)} PM2.5`, dust: coarse !== null ? `${coarse.toFixed(0)} PM10` : fine === null ? "Not measured here" : "",
  };
  for (const [name, value] of Object.entries(text)) find(name).textContent = value;
  find("sun").hidden = !sun;
  if (!sun) return;
  const now = Date.now(), along = Math.min(1, Math.max(0, (now - sun.rise) / (sun.set - sun.rise))), minutes = Math.round((sun.set - sun.rise) / 60_000);
  find("sunrise").textContent = `Sunrise ${clock(sun.rise)}`;
  find("sunset").textContent = `Sunset ${clock(sun.set)}`;
  find("daylight").textContent = `${Math.floor(minutes / 60)} h ${minutes % 60} m`;
  find("sun").classList.toggle("night", now < sun.rise || now > sun.set);
  sunAt = along;
  cancelAnimationFrame(rising);
  placeSun(along);
}

let sunAt = 0, rising = 0;
function placeSun(along: number): void {
  const path = find("sun").querySelector<SVGPathElement>(".path")!, dot = path.getPointAtLength(along * path.getTotalLength()), circle = find("sun").querySelector("circle")!;
  find("sun").style.setProperty("--sun", along.toFixed(4));
  circle.setAttribute("cx", dot.x.toFixed(2));
  circle.setAttribute("cy", dot.y.toFixed(2));
}
/** The sun travels from sunrise to where it stands now. */
function riseSun(): void {
  cancelAnimationFrame(rising);
  if (matchMedia("(prefers-reduced-motion: reduce)").matches) return placeSun(sunAt);
  const begin = performance.now() + 180;
  const step = (now: number) => {
    const part = Math.min(1, Math.max(0, (now - begin) / 1100));
    placeSun(sunAt * (1 - (1 - part) ** 3));
    if (part < 1) rising = requestAnimationFrame(step);
  };
  placeSun(0);
  rising = requestAnimationFrame(step);
}

/** One bar for each half hour of the last day. Where nothing was measured, only a stub stands. */
const made_up = find("bars").innerHTML;
function drawDay({ history, now }: Answer): void {
  const slots: ([number | null, boolean] | undefined)[] = Array(48).fill(undefined);
  for (const [at, temperature, rain] of history) {
    const slot = 47 - Math.floor((now - at) / 1800);
    if (slot >= 0) slots[slot] = [temperature, (rain ?? 0) > 0 || Boolean(slots[slot]?.[1])];
  }
  const known = slots.flatMap((slot) => slot?.[0] ?? []), low = Math.min(...known), span = Math.max(4, Math.max(...known) - low);
  find("bars").replaceChildren(
    ...slots.map((slot, i) => {
      const bar = document.createElement("i");
      bar.style.setProperty("--i", String(i));
      bar.style.setProperty("--h", (!slot ? 0.07 : slot[0] === null ? 0.3 : 0.4 + (0.6 * (slot[0] - low)) / span).toFixed(3));
      if (slot?.[1]) bar.className = "wet";
      return bar;
    }),
  );
}

function show(): void {
  sky.setInk(getComputedStyle(root).getPropertyValue("--ink").trim());
  if (live?.reading) draw(live.reading, conditionOf(live.reading, live.at), live.at);
  else {
    const [condition, reading] = SAMPLES[root.dataset.theme!]!;
    draw(reading, condition, Date.now() / 1000);
  }
  tell();
}

function tell(): void {
  const age = live ? live.now - live.at + (performance.now() - received) / 1000 : 0;
  const ago = age < 60 ? "just now" : age < 3600 ? `${Math.floor(age / 60)} min ago` : `${Math.floor(age / 3600)} h ago`;
  find("status").replaceChildren(...(live?.reading ? [Object.assign(document.createElement("b"), { textContent: "Live" }), ` Updated ${ago}`] : [note || "Sample data"]));
}

/* ---- Asking ---- */

const PROBLEMS: Record<string, string> = { unsupported: "No station here any more", unavailable: "This station isn't answering", busy: "Enough live weather for today" };
let asked = 0;

async function ask(next = place): Promise<void> {
  const mine = ++asked, moved = next.id !== place.id || !frame.classList.contains("ready");
  if (moved) frame.classList.remove("ready");
  find("refresh").classList.add("busy");
  let answer: Answer | null = null;
  try {
    if (location.protocol === "file:") throw 0;
    const [reply] = await Promise.all([fetch(`${frame.dataset.weather}?id=${next.id}`, { signal: AbortSignal.timeout(15_000) }), wait(moved ? 300 : 700)]);
    answer = await reply.json();
  } catch { /* Then there is sample weather. */ }
  if (mine !== asked) return;
  find("refresh").classList.remove("busy");
  const same = next.id === place.id;
  place = next;
  find("name").textContent = place.name;
  if (answer?.reading) {
    live = answer, received = performance.now(), note = "";
    drawDay(answer);
  } else if (!same || !live) {
    live = null;
    note = answer?.problem && PROBLEMS[answer.problem] ? `${PROBLEMS[answer.problem]}. Sample data` : "";
    find("bars").innerHTML = made_up;
  }
  show();
  frame.classList.add("ready");
}

/* ---- Using it like the app ---- */

const search = find("search"), input = search.querySelector("input")!, hint = search.querySelector("p")!;
const suggestions = attachFinder({
  input, list: search.querySelector("ul")!, nothing: "No station by that name",
  say: (text) => { hint.textContent = text; },
  choose: ({ title, stations }) => {
    const next = { id: stations[0]!.id, name: title };
    try { localStorage.setItem("place", JSON.stringify(next)); } catch { /* Then only this visit has it. */ }
    toggle(false);
    void ask(next);
  },
});
const more = find("more");
function toggleMore(open: boolean): void {
  more.classList.toggle("open", open);
  more.inert = !open;
  if (open) riseSun();
  find("open").ariaExpanded = String(open);
}
find("open").addEventListener("click", () => toggleMore(!more.classList.contains("open")));
function toggle(open: boolean): void {
  if (open) toggleMore(false);
  search.classList.toggle("open", open);
  search.inert = !open;
  find("place").ariaExpanded = String(open);
  input.value = hint.textContent = "";
  suggestions.clear();
  if (open) input.focus({ preventScroll: true });
}
find("place").addEventListener("click", () => toggle(!search.classList.contains("open")));
frame.addEventListener("keydown", (event) => {
  if (event.key !== "Escape") return;
  if (search.classList.contains("open")) toggle(false), find("place").focus();
  else if (more.classList.contains("open")) toggleMore(false), find("open").focus();
});
find("refresh").addEventListener("click", () => void ask());
find("theme").addEventListener("click", () => document.getElementById("theme")!.click());

const wake = document.querySelector<HTMLButtonElement>(".wake")!;
function sleep(asleep: boolean): void {
  toggleMore(false);
  toggle(false);
  frame.classList.toggle("asleep", asleep);
  frame.inert = asleep;
  wake.hidden = !asleep;
  sky.setPace(asleep ? "off" : "run");
  (asleep ? wake : find("place")).focus({ preventScroll: true });
}
find("close").addEventListener("click", () => sleep(true));
wake.addEventListener("click", () => sleep(false));

/* ---- Start ---- */

const hour = new Date().getHours();
find("greeting").textContent = hour < 5 || hour > 22 ? "Up late" : hour < 12 ? "Good morning" : hour < 17 ? "Good afternoon" : "Good evening";
find("times").replaceChildren(
  ...[24, 18, 12, 6].map((ago) => new Date(Date.now() - ago * 3_600_000).toLocaleTimeString([], { hour: "numeric" })).concat("Now").map((text) => Object.assign(document.createElement("span"), { textContent: text })),
);
try {
  const { id, name } = JSON.parse(localStorage.getItem("place") ?? "{}");
  if (/^ZWL\d{6}$/.test(id) && typeof name === "string") place = { id, name };
} catch { /* Nothing saved. */ }
find("name").textContent = place.name;
search.inert = more.inert = true;
void ask();
addEventListener("theme", show);
/* A page that stays open keeps up, but only while somebody can see it. */
setInterval(() => {
  if (document.hidden) return;
  if (live && live.now - live.at + (performance.now() - received) / 1000 > 16 * 60 && !frame.classList.contains("asleep")) void ask();
  else tell();
}, 60_000);
/* ---- The six cities ---- */

const calm = matchMedia("(prefers-reduced-motion: reduce)");
/** Lets a number run to its new value. */
function count(where: Element, to: Value, digits: number, from = Number(where.textContent), ms = 900): void {
  const begin = performance.now(), mine = String(begin);
  (where as HTMLElement).dataset.run = mine;
  if (to === null) return void (where.textContent = "—");
  if (calm.matches || !ms || from === to || Number.isNaN(from)) return void (where.textContent = to.toFixed(digits));
  const step = (now: number) => {
    if ((where as HTMLElement).dataset.run !== mine) return;
    const part = Math.min(1, Math.max(0, (now - begin) / ms));
    where.textContent = (from + (to - from) * (1 - (1 - part) ** 4)).toFixed(digits);
    if (part < 1) requestAnimationFrame(step);
  };
  requestAnimationFrame(step);
}

const deck = document.querySelector<HTMLElement>(".deck")!, dots = document.querySelector(".dots")!.children;
interface Simulated { sky: Sky; seen: number; sway(): void; wake(): void }
const simulated = new Map<Element, Simulated>();

type Made = Record<"temperature" | "humidity" | "wind" | "from" | "rain" | "today", Value> & { hour: number };
/** Made only once somebody comes near, so that the page itself opens as fast as before. */
function simulate(box: HTMLElement): Simulated {
  /* What it goes back to: the live weather, or made-up weather where there is none. */
  let start: Made = JSON.parse(box.dataset.now!), live = false;
  const usual = JSON.parse(box.dataset.now!), changes = box.dataset.changes as keyof Made, part = (name: string) => box.querySelector<HTMLElement>(name)!;
  const sky = new Sky(box.querySelector("canvas")!, () => {}), dial = box.querySelector("input")!, icon = part(".icon"), alert = part(".alert");
  const midnight = Math.floor(Date.now() / 86_400_000) * 86_400 - 19_800;
  let made = start, before = "", touched = false;

  /** Follows the same rules as the live window. */
  const show = (next: Made, ms: number) => {
    made = next;
    const { hour, temperature, humidity, wind, from, rain, today } = made, at = midnight + hour * 3600, reading = sample(temperature, humidity, wind, from, rain, today);
    const condition = conditionOf(reading, at), warning = alertOf(reading);
    sky.show(condition, rain ?? 0, wind ?? 0, from ?? 0);
    if (condition !== before) {
      icon.innerHTML = iconFor(condition, at);
      part(".label").textContent = LABELS[condition];
      if (before && !calm.matches) for (const one of [icon.firstElementChild!, part(".label")]) one.animate([{ opacity: 0, scale: 0.85 }, { opacity: 1, scale: 1 }], { duration: 450, easing: "cubic-bezier(0.22, 1, 0.36, 1)" });
      before = condition;
    }
    count(part(".rain"), rain, 2, undefined, ms);
    count(part(".wind"), wind === null ? null : wind * 3.6, 0, undefined, ms);
    count(part(".humidity"), humidity, 0, undefined, ms);
    count(part(".today"), today, 1, undefined, ms);
    alert.classList.toggle("on", Boolean(warning));
    alert.ariaHidden = String(!warning);
    if (warning) {
      const [value, unit] = warning[1].split(" ") as [string, string];
      part(".alert b").textContent = warning[0];
      part(".alert i").textContent = unit;
      count(part(".alert span"), Number(value), value.split(".")[1]?.length ?? 0, undefined, ms);
    }
    const minutes = Math.floor((hour % 1) * 60 + 0.01), clock = `${Math.floor(hour) % 12 || 12}${minutes ? `:${String(minutes).padStart(2, "0")}` : ""} ${hour < 12 ? "AM" : "PM"}`;
    part(".time").textContent = clock;
    part(".state").textContent = live && !touched ? "Live" : "Simulated";
    box.classList.toggle("live", live && !touched);
    part(".undo").hidden = !touched;
    const value = Number(made[changes] ?? usual[changes]), min = Number(dial.min);
    if (Number(dial.value) !== value) dial.value = String(value);
    dial.style.setProperty("--fill", Math.min(1, Math.max(0, (value - min) / (Number(dial.max) - min))).toFixed(3));
    dial.ariaValueText = changes === "hour" ? clock : changes === "rain" ? `${value.toFixed(2)} mm a minute` : changes === "wind" ? `${(value * 3.6).toFixed(0)} km/h` : changes === "humidity" ? `${value} percent` : `${value.toFixed(1)} degrees`;
  };
  sky.setMotion("normal");
  sky.setPace("off");
  sky.setInk(getComputedStyle(box).getPropertyValue("--ink").trim());
  const warm = part(".temperature span");
  show(start, 0);
  const wake = () => {
    if (box.classList.contains("awake")) return;
    count(warm, made.temperature, 1, (made.temperature ?? 9) - 9, 1400);
    box.classList.add("awake");
    setTimeout(() => box.classList.add("settled"), 1600);
  };
  dial.addEventListener("input", () => {
    touched = true;
    box.classList.add("settled");
    show({ ...made, [changes]: Number(dial.value) }, 0);
    count(warm, made.temperature, 1, undefined, 0);
  });
  const back = (ms = 900) => {
    touched = false;
    show(start, ms);
    count(warm, start.temperature, 1, undefined, ms);
  };
  part(".undo").addEventListener("click", () => (back(), dial.focus({ preventScroll: true })));
  const refresh = async () => {
    try {
      if (location.protocol === "file:") return;
      /* Thermometers fail now and then. Then the city's other station is asked. */
      let answer!: Answer, now: Measured | null = null;
      for (const id of box.dataset.station!.split(" ")) {
        answer = await (await fetch(`${frame.dataset.weather}?id=${id}`, { signal: AbortSignal.timeout(15_000) })).json();
        now = answer.reading;
        if (now && now.temperature !== null) break;
      }
      if (!now || now.temperature === null) return;
      start = {
        hour: ((answer.at + 19_800) % 86_400) / 3600, temperature: now.temperature, humidity: now.humidity, wind: now.wind_speed,
        from: now.wind_direction, rain: now.rain_intensity, today: now.rain_accumulation,
      };
      live = true;
      if (!touched) back();
    } catch { /* Then it stays simulated, and says so. */ }
  };
  void refresh();
  setInterval(() => { if (!document.hidden && !box.classList.contains("held")) void refresh(); }, 31 * 60_000);
  box.addEventListener("click", ({ target }) => (target as Element).closest(".dial, button") || sky.stir());
  if (matchMedia("(hover: hover) and (pointer: fine)").matches) {
    box.addEventListener("pointerenter", () => (box.classList.add("held"), sky.stir()));
    box.addEventListener("pointermove", ({ clientX, clientY, target }) => {
      /* The window lies still under a hand on the slider. */
      const still = calm.matches || (target as Element).closest(".dial");
      const { left, top, width, height } = box.getBoundingClientRect(), x = (clientX - left) / width, y = (clientY - top) / height;
      const now: Record<string, string> = { "--x": `${x * 100}%`, "--y": `${y * 100}%`, "--rx": still ? "0deg" : `${(0.5 - y) * 7}deg`, "--ry": still ? "0deg" : `${(x - 0.5) * 7}deg` };
      for (const [property, value] of Object.entries(now)) box.style.setProperty(property, value);
      sky.lookTowards(x * 2 - 1, y * 2 - 1);
    }, { passive: true });
    box.addEventListener("pointerleave", () => {
      box.classList.remove("held");
      box.style.removeProperty("--rx");
      box.style.removeProperty("--ry");
      sky.lookTowards(0, 0);
    });
  }
  const sway = () => {
    const gust = 0.85 + Math.random() * 0.3;
    /* A real reading, or whatever somebody has set, stays as it is. */
    if (!touched && !live) show({ ...start, rain: (start.rain ?? 0) * gust, wind: (start.wind ?? 0) * gust }, 900);
  };
  return { sky, seen: 0, wake, sway };
}
const near = new IntersectionObserver((entries) => {
  for (const { target, isIntersecting } of entries) {
    if (!isIntersecting) continue;
    near.unobserve(target);
    simulated.set(target, simulate(target as HTMLElement));
    seen.observe(target);
  }
}, { rootMargin: "300px" });
/* Only a window that is mostly in sight moves. One at the edge stands still. */
const seen = new IntersectionObserver((entries) => {
  for (const { target, intersectionRatio: ratio } of entries) {
    const one = simulated.get(target)!;
    if (ratio > 0.55 && one.seen <= 0.55 && small) one.sky.stir();
    one.seen = ratio;
    if (ratio > (small ? 0 : 0.15)) target.classList.add("risen");
    if (ratio > 0.35) one.wake();
    one.sky.setPace(ratio > 0.55 ? "run" : ratio > 0 ? "rest" : "off");
  }
}, { threshold: [0, 0.01, 0.16, 0.36, 0.55, 0.56] });
for (const box of deck.children) near.observe(box);
/* Real rain and wind are never quite steady. */
setInterval(() => {
  if (!document.hidden) for (const one of simulated.values()) if (one.seen > 0.55) one.sway();
}, 4000);
let turning = 0;
deck.addEventListener("scroll", () => {
  turning ||= requestAnimationFrame(() => {
    turning = 0;
    const room = deck.scrollWidth - deck.clientWidth, here = room > 0 ? Math.round((deck.scrollLeft / room) * (dots.length - 1)) : 0;
    [...dots].forEach((dot, i) => dot.classList.toggle("on", i === here));
  });
}, { passive: true });

/* Out of sight it costs nothing. */
new IntersectionObserver(([entry]) => sky.setPace(entry!.isIntersecting && !frame.classList.contains("asleep") ? "run" : "off")).observe(frame);
if (matchMedia("(hover: hover) and (pointer: fine)").matches) {
  addEventListener("pointermove", (event) => sky.lookTowards((event.clientX / innerWidth) * 2 - 1, (event.clientY / innerHeight) * 2 - 1), { passive: true });
}
