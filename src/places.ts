/**
 * Finds places by name. The stations come from stations.txt, one per line under
 * the name of their city: name|id|latitude|longitude|kind.
 */

/** What a station measured when the list was checked: everything, not the temperature, or only rain. */
export type Kind = "full" | "part" | "rain";

export interface Station {
  name: string;
  city: string;
  id: string;
  latitude: number;
  longitude: number;
  kind: Kind;
}

export interface Suggestion {
  title: string;
  detail: string;
  rainOnly: boolean;
  /** The stations that can answer for this place, best first. */
  stations: Station[];
}

/** A place that is not in the list, as the online search returns it. */
export interface Found {
  name: string;
  context: string;
  latitude: number;
  longitude: number;
}

interface Point {
  latitude: number;
  longitude: number;
}

interface Entry {
  title: string;
  folded: string;
  words: string[];
  /** Other words that lead here: old names, and the city of a station. */
  extra: string[];
  station: Station | null;
  city: City;
  /** Kilometres from the middle of the city. */
  out: number;
}

interface City extends Point {
  name: string;
  stations: Station[];
}

/** The middle of each city, and other names people know it by. */
const CITIES: Record<string, [latitude: number, longitude: number, aliases?: string]> = {
  Delhi: [28.6315, 77.2167, "new delhi ncr"],
  Gurugram: [28.4595, 77.0266, "gurgaon ncr"],
  Noida: [28.5708, 77.3261, "ncr"],
  Ghaziabad: [28.6692, 77.4538, "ncr"],
  Faridabad: [28.4089, 77.3178, "ncr"],
  Kolkata: [22.5448, 88.3553, "calcutta"],
  Mumbai: [19.076, 72.8777, "bombay"],
  "Navi Mumbai": [19.033, 73.0297, "new bombay"],
  Thane: [19.2183, 72.9781, "thana"],
  Bengaluru: [12.9716, 77.5946, "bangalore"],
  Pune: [18.5204, 73.8567, "poona"],
  Hyderabad: [17.4065, 78.4772, "secunderabad"],
  Chennai: [13.0604, 80.2496, "madras"],
  Lucknow: [26.8467, 80.9462],
  Kochi: [9.9816, 76.2999, "cochin"],
  Jaipur: [26.9124, 75.7873],
  Ahmedabad: [23.0225, 72.5714, "amdavad gandhinagar"],
  Chandigarh: [30.7333, 76.7794],
  Goa: [15.4909, 73.8278, "panaji panjim"],
  Ludhiana: [30.901, 75.8573],
  Guwahati: [26.1445, 91.7362, "gauhati"],
  Amritsar: [31.634, 74.8723],
  Bhopal: [23.2599, 77.4126],
  Visakhapatnam: [17.6868, 83.2185, "vizag"],
  Bhubaneswar: [20.2961, 85.8245, "bhubaneshwar"],
  Coimbatore: [11.0168, 76.9558, "kovai"],
  Mangaluru: [12.9141, 74.856, "mangalore"],
  Vadodara: [22.3072, 73.1812, "baroda"],
  Nagpur: [21.1458, 79.0882],
  Mysuru: [12.2958, 76.6394, "mysore"],
  Surat: [21.1702, 72.8311],
  Thiruvananthapuram: [8.5241, 76.9366, "trivandrum"],
  Vijayawada: [16.5062, 80.648, "bezawada"],
  Jalandhar: [31.326, 75.5762],
  Jammu: [32.7266, 74.857],
  Raipur: [21.2514, 81.6296],
};

/** How far a station may be and still speak for a landmark or a whole city. */
const LANDMARK_REACH = 8;
const CITY_REACH = 15;

export const fold = (text: string): string =>
  text
    .normalize("NFD")
    .replace(/[\u0300-\u036f'’]/g, "")
    .toLowerCase()
    .replace(/[^a-z0-9]+/g, " ")
    .trim();

/** Kilometres between two points. Flat-earth maths is exact enough within a city. */
export function distance(a: Point, b: Point): number {
  const middle = ((a.latitude + b.latitude) / 2) * (Math.PI / 180);
  return Math.hypot(a.latitude - b.latitude, (a.longitude - b.longitude) * Math.cos(middle)) * 111.2;
}

/**
 * True if `word` starts with `typed`, allowing for a slip or two: a wrong,
 * missing, extra or swapped letter.
 */
export function nearly(typed: string, word: string): boolean {
  const allowed = typed.length >= 8 ? 2 : typed.length >= 4 ? 1 : 0;
  if (allowed === 0 || /\d/.test(typed) || typed[0] !== word[0]) return false;
  let before: number[] = [];
  let last = Array.from({ length: word.length + 1 }, (_, j) => j);
  for (let i = 1; i <= typed.length; i++) {
    const row = [i];
    for (let j = 1; j <= word.length; j++) {
      const same = typed[i - 1] === word[j - 1];
      let cost = Math.min(last[j]! + 1, row[j - 1]! + 1, last[j - 1]! + (same ? 0 : 1));
      if (i > 1 && j > 1 && typed[i - 1] === word[j - 2] && typed[i - 2] === word[j - 1]) {
        cost = Math.min(cost, before[j - 2]! + 1);
      }
      row.push(cost);
    }
    [before, last] = [last, row];
  }
  return Math.min(...last) <= allowed;
}

export class Places {
  readonly stations: Station[] = [];
  private cities: City[] = [];
  private entries: Entry[] = [];

  constructor(text: string) {
    let city: City | undefined;
    for (const line of text.split("\n")) {
      if (line.startsWith("# ")) {
        const name = line.slice(2).trim();
        const [latitude, longitude, aliases = ""] = CITIES[name] ?? [0, 0];
        city = { name, latitude, longitude, stations: [] };
        this.cities.push(city);
        const folded = fold(name);
        const extra = aliases ? aliases.split(" ") : [];
        this.entries.push({ title: name, folded, words: folded.split(" "), extra, station: null, city, out: 0 });
      } else if (line && city) {
        const [name = "", id = "", latitude, longitude, kind] = line.trim().split("|");
        const station: Station = {
          name,
          city: city.name,
          id,
          latitude: Number(latitude),
          longitude: Number(longitude),
          kind: kind as Kind,
        };
        city.stations.push(station);
        this.stations.push(station);
      }
    }
    for (const { extra, city } of this.entries.slice()) {
      const words = [...fold(city.name).split(" "), ...extra];
      for (const station of city.stations) {
        const folded = fold(station.name);
        const out = distance(city, station);
        this.entries.push({ title: station.name, folded, words: folded.split(" "), extra: words, station, city, out });
      }
    }
  }

  /** The best matches for what has been typed so far. */
  search(typed: string, limit: number): Suggestion[] {
    const query = fold(typed);
    if (!query) return [];
    const tokens = query.split(" ");
    const rank = (forgiving: boolean) => {
      const scored: [score: number, entry: Entry][] = [];
      for (const entry of this.entries) {
        const score = scoreOf(entry, query, tokens, forgiving);
        if (score > 0) scored.push([score, entry]);
      }
      return scored.sort((a, b) => b[0] - a[0] || a[1].title.localeCompare(b[1].title)).slice(0, limit);
    };
    let found = rank(false);
    // Guess at typos only when nothing fits as it was typed.
    if (found.length === 0) found = rank(true);
    return found.map(([, entry]) => this.suggest(entry));
  }

  /** The stations around a point, nearest first. */
  nearby(point: Point, limit: number): Suggestion[] {
    return this.byDistance(point)
      .filter(([km]) => km > 0.05 && km < 25)
      .slice(0, limit)
      .map(([km, s]) => ({
        title: s.name,
        detail: `${s.city}, ${km.toFixed(1)} km away`,
        rainOnly: s.kind === "rain",
        stations: [s],
      }));
  }

  city(name: string): Suggestion | undefined {
    const entry = this.entries.find((e) => e.station === null && e.title === name);
    return entry && this.suggest(entry);
  }

  station(id: string): Station | undefined {
    return this.stations.find((s) => s.id === id);
  }

  /** Ties places from the online search to stations, and drops the ones without any. */
  locate(found: Found[], limit: number): Suggestion[] {
    const suggestions: Suggestion[] = [];
    const kept: Found[] = [];
    for (const place of found) {
      if (suggestions.length === limit) break;
      // One landmark is often mapped several times: the gate, its station, its bus stop.
      if (kept.some((k) => fold(k.name) === fold(place.name) && distance(k, place) < 5)) continue;
      const stations = this.around(place, LANDMARK_REACH);
      const first = stations[0];
      if (!first) continue;
      kept.push(place);
      const from = `${first.name} station, ${distance(place, first).toFixed(1)} km`;
      const context = place.context && fold(place.context) !== fold(place.name) ? `${place.context} · ` : "";
      suggestions.push({ title: place.name, detail: context + from, rainOnly: first.kind === "rain", stations });
    }
    return suggestions;
  }

  private suggest({ title, station, city }: Entry): Suggestion {
    if (station) return { title, detail: city.name, rainOnly: station.kind === "rain", stations: [station] };
    const stations = this.around(city, CITY_REACH);
    const count = city.stations.length;
    return {
      title,
      detail: count === 1 ? "1 station" : `City, ${count} stations`,
      rainOnly: stations[0]?.kind === "rain",
      stations,
    };
  }

  /** Stations that can speak for a point: full ones first, with a rain gauge as the last resort. */
  private around(point: Point, reach: number): Station[] {
    const close = this.byDistance(point).filter(([km]) => km <= reach);
    const pick = (kind: Kind, count: number) =>
      close.filter(([, s]) => s.kind === kind).slice(0, count).map(([, s]) => s);
    return [...pick("full", 2), ...pick("part", 1), ...pick("rain", 1)];
  }

  private byDistance(point: Point): [km: number, station: Station][] {
    return this.stations.map((s): [number, Station] => [distance(point, s), s]).sort((a, b) => a[0] - b[0]);
  }
}

/** 0 when some typed word fits nowhere. */
function scoreOf(entry: Entry, query: string, tokens: string[], forgiving: boolean): number {
  let score = 0;
  let own = false;
  for (const token of tokens) {
    let best = 0;
    for (const [i, word] of entry.words.entries()) {
      if (word === token) best = Math.max(best, i === 0 ? 11 : 10);
      else if (word.startsWith(token)) best = Math.max(best, i === 0 ? 9 : 8);
      else if (forgiving && nearly(token, word)) best = Math.max(best, 4);
    }
    if (best > 0) own = true;
    for (const word of entry.extra) {
      if (word === token) best = Math.max(best, 6);
      else if (word.startsWith(token)) best = Math.max(best, 5);
      else if (forgiving && nearly(token, word)) best = Math.max(best, 3);
    }
    if (best === 0) return 0;
    score += best;
  }
  score /= tokens.length;
  if (entry.folded === query) score += 6;
  else if (entry.folded.startsWith(query)) score += 3;
  if (entry.station === null) return score + 4;
  if (entry.station.kind !== "rain") score += 1;
  // Among areas found only through their city, the central ones come first.
  return score - Math.min(entry.out, 40) * (own ? 0.01 : 0.05);
}
