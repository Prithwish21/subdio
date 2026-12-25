/* The app's window on the first page: its real sky, with its own sample weather for each theme. */

import type { Condition } from "../../src/bridge";
import { iconFor } from "../../src/icons";
import { Sky } from "../../src/particles";

interface Scene {
  condition: Condition;
  label: string;
  temperature: number;
  humidity: number;
  /** In m/s, and where it comes from in degrees. */
  wind: [speed: number, from: number];
  /** In mm/min, and in mm today. */
  rain: [now: number, today: number];
  alert?: [title: string, detail: string];
}

const SCENES: Record<string, Scene> = {
  black: { condition: "clear_day", label: "Clear", temperature: 27.4, humidity: 48, wind: [2.1, 140], rain: [0, 0] },
  white: { condition: "rain", label: "Rain", temperature: 24.6, humidity: 88, wind: [3.8, 200], rain: [0.12, 6.4], alert: ["Rain starting", "0.12 mm/min"] },
  monsoon: { condition: "heavy_rain", label: "Heavy rain", temperature: 23.1, humidity: 96, wind: [6.5, 215], rain: [0.62, 41.8], alert: ["Heavy rain", "0.62 mm/min"] },
  indigo: { condition: "clear_night", label: "Clear night", temperature: 19.2, humidity: 61, wind: [1.2, 20], rain: [0, 0] },
  marigold: { condition: "clear_day", label: "Clear", temperature: 41.7, humidity: 22, wind: [3, 300], rain: [0, 0], alert: ["Extreme heat", "41.7 °C"] },
  lotus: { condition: "windy", label: "Windy", temperature: 25.8, humidity: 55, wind: [12.4, 285], rain: [0, 0], alert: ["High wind", "45 km/h"] },
};

const root = document.documentElement;
const frame = document.querySelector<HTMLElement>(".window")!;
const find = (name: string) => frame.querySelector<HTMLElement>(`[data-is=${name}]`)!;
const sky = new Sky(frame.querySelector("canvas")!, () => {});

function show(): void {
  const { condition, label, temperature, humidity, wind, rain, alert } = SCENES[root.dataset.theme!]!;
  const text: Record<string, string> = {
    temperature: temperature.toFixed(1), label, humidity: String(humidity), wind: (wind[0] * 3.6).toFixed(0), rain: rain[0].toFixed(2), today: rain[1].toFixed(1),
  };
  for (const [name, value] of Object.entries(text)) find(name).textContent = value;
  find("icon").innerHTML = iconFor(condition, Date.now() / 1000);
  find("compass").style.transform = `rotate(${wind[1] + 180}deg)`;
  find("alert").hidden = !alert;
  if (alert) find("alert").replaceChildren(Object.assign(document.createElement("b"), { textContent: alert[0] }), alert[1]);
  frame.ariaLabel = `The Subdio window with sample weather: ${label}, ${temperature} degrees`;
  sky.setInk(getComputedStyle(root).getPropertyValue("--ink").trim());
  sky.show(condition, rain[0], wind[0], wind[1]);
}

const hour = new Date().getHours();
find("greeting").textContent = `${hour < 5 || hour > 22 ? "Up late" : hour < 12 ? "Good morning" : hour < 17 ? "Good afternoon" : "Good evening"}, Alex`;
find("times").replaceChildren(
  ...[24, 18, 12, 6].map((ago) => new Date(Date.now() - ago * 3_600_000).toLocaleTimeString([], { hour: "numeric" })).concat("Now").map((text) => Object.assign(document.createElement("span"), { textContent: text })),
);
show();
frame.classList.add("ready");
addEventListener("theme", show);
/* Out of sight it costs nothing. */
new IntersectionObserver(([entry]) => sky.setPace(entry!.isIntersecting ? "run" : "off")).observe(frame);
if (matchMedia("(hover: hover) and (pointer: fine)").matches) {
  addEventListener("pointermove", (event) => sky.lookTowards((event.clientX / innerWidth) * 2 - 1, (event.clientY / innerHeight) * 2 - 1), { passive: true });
}
