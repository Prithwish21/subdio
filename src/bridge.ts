import { invoke } from "@tauri-apps/api/core";
import { listen } from "@tauri-apps/api/event";
import type { CloudHour } from "./details";
import type { Found } from "./places";

export type Condition = "clear_day" | "clear_night" | "rain" | "heavy_rain" | "windy" | "humid_haze";
export type Problem = "unsupported" | "invalid_key" | "quota_exceeded" | "refused" | "unavailable" | "offline";
export type Theme = "black" | "white" | "monsoon" | "indigo" | "marigold" | "lotus";
export type Motion = "normal" | "smooth";

export type Location =
  | { kind: "coords"; name: string; latitude: number; longitude: number }
  | { kind: "locality"; name: string; id: string };

export interface Thresholds {
  rain: number;
  heavy_rain: number;
  heat: number;
  cold: number;
  wind: number;
}

export interface Reading {
  device_type: number;
  temperature: number | null;
  humidity: number | null;
  wind_speed: number | null;
  wind_direction: number | null;
  rain_intensity: number | null;
  rain_accumulation: number | null;
  pm_2_5: number | null;
  pm_10: number | null;
}

/** A reading with the words and picture that go with it. `at` is in Unix seconds. */
export interface Moment {
  at: number;
  reading: Reading;
  condition: Condition;
  label: string;
}

/** Optional parts of the page, below the current weather. */
export interface Extras {
  details: boolean;
  map: boolean;
}

export interface Snapshot {
  /** null until asked, empty if skipped. */
  name: string | null;
  location: Location | null;
  now: Moment | null;
  /** The last 24 hours, oldest first. */
  history: Moment[];
  alerts: { kind: string; title: string; detail: string }[];
  problem: Problem | null;
  demo: boolean;
  theme: Theme;
  motion: Motion;
  cycle_themes: boolean;
  extras: Extras;
  calls_today: number;
  daily_limit: number;
  key_hint: string;
  notifications: boolean;
  thresholds: Thresholds;
}

declare global {
  interface Window {
    /** Written by create_window in main.rs before the page loads. */
    SNAPSHOT: Snapshot;
  }
}

/** The commands defined in src-tauri/src/main.rs. */
export const api = {
  snapshot: () => invoke<Snapshot>("get_snapshot"),
  refresh: () => invoke<{ fetched: boolean; snapshot: Snapshot }>("refresh"),
  /** `fallbacks` are other stations for the same place, asked if the first has no temperature. */
  setLocation: (location: Location, fallbacks: Location[] = []) =>
    invoke<Snapshot>("set_location", { location, fallbacks }),
  findPlaces: (words: string) => invoke<Found[]>("find_places", { words }),
  clouds: (latitude: number, longitude: number) => invoke<CloudHour[]>("cloud_hours", { latitude, longitude }),
  /** Says that the page has drawn itself after being woken, so the window can fade in. */
  painted: () => invoke<void>("painted"),
  setApiKey: (key: string) => invoke<Snapshot>("set_api_key", { key }),
  setName: (name: string) => invoke<Snapshot>("set_name", { name }),
  setMotion: (motion: Motion) => invoke<void>("set_motion", { motion }),
  setCycleThemes: (cycle: boolean) => invoke<void>("set_cycle_themes", { cycle }),
  startsWithWindows: () => invoke<boolean>("starts_with_windows"),
  setStartsWithWindows: (enabled: boolean) => invoke<void>("set_starts_with_windows", { enabled }),
  setExtras: (extras: Extras) => invoke<void>("set_extras", { extras }),
  openLink: (link: "dashboard" | "map_credits" | "cloud_credits" | "website") => invoke<void>("open_link", { link }),
  setTheme: (theme: Theme) => invoke<void>("set_theme", { theme }),
  setAlerts: (notifications: boolean, thresholds: Thresholds) =>
    invoke<Snapshot>("set_alerts", { notifications, thresholds }),
  setDemo: (scene: string | null) => invoke<Snapshot>("set_demo", { scene }),
  minimize: () => invoke<void>("minimize_window"),
  hide: () => invoke<void>("hide_window"),
  onWeather: (handler: (snapshot: Snapshot) => void) => listen<Snapshot>("weather", (e) => handler(e.payload)),
  /** The window went to the tray, as opposed to being minimized. */
  onStowed: (handler: () => void) => listen("stowed", handler),
  onVisible: (handler: (visible: boolean) => void) => listen<boolean>("visible", (e) => handler(e.payload)),
};
