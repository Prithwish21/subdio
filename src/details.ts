import type { Reading } from "./bridge";

// Everything here is worked out on this PC, so it costs no API calls.

const DAY_MS = 86_400_000;
const RAD = Math.PI / 180;

/** Apparent temperature in the shade, as Australia's Bureau of Meteorology defines it. */
export function feelsLike({ temperature, humidity, wind_speed }: Reading): number | null {
  if (temperature === null || humidity === null) return null;
  const vapour = (humidity / 100) * 6.105 * Math.exp((17.27 * temperature) / (237.7 + temperature));
  return temperature + 0.33 * vapour - 0.7 * (wind_speed ?? 0) - 4;
}

/** The temperature at which this air would start to form dew (Magnus formula). */
export function dewPoint({ temperature, humidity }: Reading): number | null {
  if (temperature === null || humidity === null || humidity <= 0) return null;
  const gamma = Math.log(humidity / 100) + (17.62 * temperature) / (243.12 + temperature);
  return (243.12 * gamma) / (17.62 - gamma);
}

/** The first word whose limit is above the value. */
const word = (value: number, scale: [below: number, text: string][]) =>
  scale.find(([below]) => value < below)?.[1] ?? scale.at(-1)![1];

export const comfort = (dew: number) =>
  word(dew, [
    [10, "Dry"],
    [16, "Comfortable"],
    [20, "Humid"],
    [24, "Muggy"],
    [Infinity, "Oppressive"],
  ]);

/** The Beaufort scale, from metres per second. */
export const windName = (speed: number) =>
  word(speed, [
    [0.5, "Calm"],
    [1.6, "Light air"],
    [3.4, "Light breeze"],
    [5.5, "Gentle breeze"],
    [8, "Moderate breeze"],
    [10.8, "Fresh breeze"],
    [13.9, "Strong breeze"],
    [17.2, "Near gale"],
    [20.8, "Gale"],
    [24.5, "Strong gale"],
    [Infinity, "Storm"],
  ]);

const POINTS = ["north", "north-east", "east", "south-east", "south", "south-west", "west", "north-west"];

export const compassPoint = (degrees: number) => POINTS[Math.round((((degrees % 360) + 360) % 360) / 45) % 8]!;

const MOONS = [
  "New moon",
  "Waxing crescent",
  "First quarter",
  "Waxing gibbous",
  "Full moon",
  "Waning gibbous",
  "Last quarter",
  "Waning crescent",
];

export const moonName = (phase: number) => MOONS[Math.round(phase * 8) % 8]!;
export const moonLit = (phase: number) => Math.round(((1 - Math.cos(phase * 2 * Math.PI)) / 2) * 100);

/**
 * Sunrise and sunset on the calendar day of `date`, to within a minute or two.
 * null near the poles on days when the sun doesn't rise or doesn't set.
 */
export function sunTimes(latitude: number, longitude: number, date: Date): { rise: number; set: number } | null {
  const day = Date.UTC(date.getFullYear(), date.getMonth(), date.getDate()) / DAY_MS - 10_957; // Since 1 Jan 2000.
  const noon = day - longitude / 360;
  const anomaly = (357.5291 + 0.98560028 * noon) * RAD;
  const centre = 1.9148 * Math.sin(anomaly) + 0.02 * Math.sin(2 * anomaly) + 0.0003 * Math.sin(3 * anomaly);
  const ecliptic = anomaly + (centre + 180 + 102.9372) * RAD;
  const transit = noon + 0.0053 * Math.sin(anomaly) - 0.0069 * Math.sin(2 * ecliptic);
  const declination = Math.asin(Math.sin(ecliptic) * Math.sin(23.4397 * RAD));
  // The sun's edge shows when its centre is still 0.833 degrees below the horizon.
  const cosine =
    (Math.sin(-0.833 * RAD) - Math.sin(latitude * RAD) * Math.sin(declination)) /
    (Math.cos(latitude * RAD) * Math.cos(declination));
  if (Math.abs(cosine) > 1) return null;
  const half = Math.acos(cosine) / (2 * Math.PI);
  const toTime = (days: number) => (days + 10_957.5) * DAY_MS;
  return { rise: toTime(transit - half), set: toTime(transit + half) };
}

/** One hour of cloud cover in percent, in total and at each height. `at` is in Unix seconds. */
export interface CloudHour {
  at: number;
  cover: number;
  low: number;
  mid: number;
  high: number;
}

/** The hour closest to a moment, or null if none is within 90 minutes. */
export function cloudsNear(hours: CloudHour[], at: number): CloudHour | null {
  let best: CloudHour | null = null;
  for (const hour of hours) if (!best || Math.abs(hour.at - at) < Math.abs(best.at - at)) best = hour;
  return best && Math.abs(best.at - at) <= 5400 ? best : null;
}

export const cloudWord = (cover: number) =>
  cover < 10 ? "Clear" : cover < 35 ? "Mostly clear" : cover < 65 ? "Partly cloudy" : cover < 90 ? "Mostly cloudy" : "Overcast";

/** Which height has the most cloud. */
export function cloudHeight({ cover, low, mid, high }: CloudHour): [name: string, range: string] {
  if (cover < 10) return ["—", "Hardly any cloud"];
  if (low >= mid && low >= high) return ["Low", "Below 3 km"];
  return mid >= high ? ["Middle", "3 to 8 km"] : ["High", "Above 8 km"];
}

export const cloudChange = (now: number, later: number) =>
  later - now > 10 ? "More cloud" : later - now < -10 ? "Less cloud" : "About the same";
