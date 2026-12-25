/* The parts of the features page that can be tried out. They run the app's own code. */

import type { Condition } from "../../src/bridge";
import { iconFor } from "../../src/icons";
import { Sky } from "../../src/particles";
import { attachFinder } from "./finder";

const root = document.documentElement;
const $ = <T extends Element = HTMLElement>(selector: string) => document.querySelector<T>(selector)!;

/* ---- The sky ---- */

const SCENES: Record<string, [condition: Condition, rain: number, wind: number, from: number, detail: string]> = {
  Rain: ["rain", 0.12, 3.8, 200, "0.12 mm a minute, wind 14 km/h"],
  "Heavy rain": ["heavy_rain", 0.62, 6.5, 215, "0.62 mm a minute, wind 23 km/h"],
  Clear: ["clear_day", 0, 2.1, 140, "Wind 8 km/h"],
  Windy: ["windy", 0, 12.4, 285, "Wind 45 km/h"],
  "Humid haze": ["humid_haze", 0, 0.6, 90, "91% humidity, wind 2 km/h"],
  Night: ["clear_night", 0, 1.2, 20, "Wind 4 km/h"],
};
const scene = $(".scene"), chips = $(".chips");
const sky = new Sky(scene.querySelector("canvas")!, () => {});
const ink = () => sky.setInk(getComputedStyle(root).getPropertyValue("--ink").trim());

function play(name: string): void {
  const [condition, rain, wind, from, detail] = SCENES[name]!;
  sky.show(condition, rain, wind, from);
  scene.querySelector("p")!.replaceChildren(Object.assign(document.createElement("b"), { textContent: name }), detail);
  scene.querySelector(".icon")!.innerHTML = iconFor(condition, Date.now() / 1000);
  for (const chip of chips.children) chip.ariaPressed = String(chip.textContent === name);
}
for (const name of Object.keys(SCENES)) {
  const chip = document.createElement("button");
  chip.className = "chip";
  chip.textContent = name;
  chip.addEventListener("click", () => play(name));
  chips.append(chip);
}
ink();
play("Rain");
addEventListener("theme", ink);
new IntersectionObserver(([entry]) => sky.setPace(entry!.isIntersecting ? "run" : "off")).observe(scene);

/* ---- Is my place covered? ---- */

const answer = $(".finder output"), input = $<HTMLInputElement>("#place");
attachFinder({
  input, list: $("#places"), nothing: "No station by that name. The app can also look for landmarks and addresses.",
  say: (text) => { answer.textContent = text; },
  choose: (choice, { stations }) => {
    const all = stations.filter((s) => s.city === choice.title), full = all.filter((s) => s.kind === "full").length, some = all.filter((s) => s.kind !== "rain").length;
    const kind = choice.stations[0]?.kind;
    let text = kind === "full" ? "has a full station: temperature, humidity, wind and rain." : kind === "part" ? "has a station, but it didn't report a temperature when the list was checked." : "has a rain gauge. Subdio shows today's rain there, without a temperature.";
    if (all.length) text = full ? `has ${all.length} stations. ${full} of them measure everything from temperature to rain.` : some ? `has ${all.length} stations, most of them for rain only.` : `has ${all.length} rain gauges. Subdio shows today's rain there, without a temperature.`;
    if (all.length === 1) text = "has one rain gauge. Subdio shows today's rain there, without a temperature.";
    input.value = choice.title;
    answer.replaceChildren(Object.assign(document.createElement("b"), { textContent: choice.title }), ` ${text}`);
  },
});

/* ---- The last 24 hours ---- */

const bars = $(".strip .bars"), reading = $(".strip output");
const LAST = bars.children.length - 1;

function look(slot: number | null): void {
  const at = slot === null ? LAST : Math.min(LAST, Math.max(0, slot)), ago = (LAST - at) / 2;
  const when = new Date(Date.now() - ago * 3_600_000), rain = bars.children[at]!.className.includes("wet");
  when.setMinutes(when.getMinutes() < 30 ? 0 : 30);
  const time = ago ? when.toLocaleTimeString([], { hour: "numeric", minute: "2-digit" }) : "Now";
  /* The same made-up day the app shows in its sample weather. */
  const temperature = `${(27.4 + 3.4 * (1 - Math.cos((ago / 24) * 2 * Math.PI))).toFixed(1)}°`;
  reading.querySelector("b")!.textContent = temperature;
  reading.querySelector("span")!.textContent = rain ? `${time}, rain` : time;
  [...bars.children].forEach((bar, i) => bar.classList.toggle("here", ago > 0 && i === at));
  bars.classList.toggle("looking", ago > 0);
  bars.ariaValueNow = String(at);
  bars.ariaValueText = `${time}, ${temperature}`;
}
const under = (event: PointerEvent) => {
  const box = bars.getBoundingClientRect();
  look(Math.floor(((event.clientX - box.left) / box.width) * (LAST + 1)));
};
bars.addEventListener("pointerdown", under);
bars.addEventListener("pointermove", under);
bars.addEventListener("pointerleave", () => look(null));
bars.addEventListener("blur", () => look(null));
bars.addEventListener("keydown", (event) => {
  const at = Number(bars.ariaValueNow);
  if (event.key === "ArrowLeft") look(at - 1);
  else if (event.key === "ArrowRight") look(at + 1);
  else if (event.key === "Home") look(0);
  else if (event.key === "End" || event.key === "Escape") look(null);
  else return;
  event.preventDefault();
});
$(".strip .times").replaceChildren(
  ...[24, 18, 12, 6].map((ago) => new Date(Date.now() - ago * 3_600_000).toLocaleTimeString([], { hour: "numeric" })).concat("Now").map((text) => Object.assign(document.createElement("span"), { textContent: text })),
);
look(null);
