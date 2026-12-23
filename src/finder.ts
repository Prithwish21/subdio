import { api } from "./bridge";
import type { Places, Station, Suggestion } from "./places";

/** The place a search box ended up with. */
export interface Choice {
  name: string;
  stations: Station[];
}

interface Options {
  input: HTMLInputElement;
  /** Holds the list, and is what it is positioned against. */
  box: HTMLElement;
  /** Told about "no match" and the like. */
  status: HTMLElement;
  /** Where the app is now, to suggest what is around it. */
  here: () => { latitude: number; longitude: number } | { id: string } | null;
  choose: (choice: Choice) => void;
}

const ROWS = 5;
/** Kept in step with .places li in styles.css. */
const ROW_HEIGHT = 42;
const PAUSE = 350;
/** With this many good matches in the list there is no need to ask online. */
const ENOUGH = 3;

let loading: Promise<Places> | undefined;

/** The station list is only read once someone starts to search. */
export function loadPlaces(): Promise<Places> {
  loading ??= Promise.all([import("./places"), import("./stations.txt?raw")]).then(
    ([module, text]) => new module.Places(text.default),
  );
  return loading;
}

const answers = new Map<string, Suggestion[]>();

async function searchOnline(places: Places, words: string): Promise<Suggestion[]> {
  const known = answers.get(words);
  if (known) return known;
  const found = places.locate(await api.findPlaces(words), ROWS);
  if (answers.size > 40) answers.clear();
  answers.set(words, found);
  return found;
}

let count = 0;

/**
 * A text box with suggestions below it. The rows are made once and reused, so
 * typing only changes their text, and the highlight is a single element that
 * slides from row to row.
 */
export function attachFinder({ input, box, status, here, choose }: Options): { best: () => Choice | null } {
  const id = `places-${++count}`;
  const panel = document.createElement("div");
  panel.className = "places";
  panel.innerHTML = `<i></i><ul id="${id}" role="listbox" aria-label="Places"></ul><p>Some places © OpenStreetMap</p>`;
  const [glow, list, credit] = panel.children as unknown as [HTMLElement, HTMLElement, HTMLElement];
  const rows = Array.from({ length: ROWS }, (_, i) => {
    const row = document.createElement("li");
    row.id = `${id}-${i}`;
    row.role = "option";
    row.innerHTML = "<b></b><small></small><em>Rain only</em>";
    row.addEventListener("pointermove", () => highlight(i));
    row.addEventListener("click", () => pick(i));
    list.append(row);
    return row;
  });
  // Pressing a row must not take the focus, and with it the list, away.
  panel.addEventListener("pointerdown", (e) => e.preventDefault());
  box.append(panel);

  input.role = "combobox";
  input.ariaAutoComplete = "list";
  input.ariaExpanded = "false";
  input.setAttribute("aria-controls", id);

  let shown: Suggestion[] = [];
  let active = 0;
  let timer = 0;

  const isOpen = () => panel.classList.contains("open");

  function highlight(index: number): void {
    active = index;
    glow.style.transform = `translateY(${index * ROW_HEIGHT}px)`;
    for (const [i, row] of rows.entries()) row.ariaSelected = String(i === index);
    input.setAttribute("aria-activedescendant", rows[index]!.id);
  }

  function show(suggestions: Suggestion[], online = false): void {
    shown = suggestions;
    if (suggestions.length === 0) return close();
    for (const [i, row] of rows.entries()) {
      const suggestion = suggestions[i];
      row.hidden = !suggestion;
      if (!suggestion) continue;
      const [title, detail, rain] = row.children as unknown as [HTMLElement, HTMLElement, HTMLElement];
      if (title.textContent !== suggestion.title) title.textContent = suggestion.title;
      if (detail.textContent !== suggestion.detail) detail.textContent = suggestion.detail;
      rain.hidden = !suggestion.rainOnly;
    }
    credit.hidden = !online;
    panel.style.height = `${suggestions.length * ROW_HEIGHT + (online ? 22 : 0) + 10}px`;
    if (!isOpen()) glow.style.transition = "none";
    highlight(0);
    if (!isOpen()) requestAnimationFrame(() => (glow.style.transition = ""));
    panel.classList.add("open");
    input.ariaExpanded = "true";
  }

  function close(): void {
    clearTimeout(timer);
    panel.classList.remove("open");
    input.ariaExpanded = "false";
    input.removeAttribute("aria-activedescendant");
  }

  function pick(index: number): void {
    const suggestion = shown[index];
    if (!suggestion) return;
    input.value = suggestion.title;
    shown = [];
    close();
    choose({ name: suggestion.title, stations: suggestion.stations });
  }

  async function update(): Promise<void> {
    clearTimeout(timer);
    status.textContent = "";
    const typed = input.value;
    const places = await loadPlaces();
    if (typed !== input.value || document.activeElement !== input) return;

    if (!typed.trim()) {
      const at = here();
      const point = at && "id" in at ? places.station(at.id) : at;
      show(point ? places.nearby(point, 4) : []);
      return;
    }
    const local = places.search(typed, ROWS);
    show(local);
    if (local.length >= ENOUGH || typed.trim().length < 3) return;
    timer = setTimeout(async () => {
      let found: Suggestion[] = [];
      let problem = "";
      try {
        found = await searchOnline(places, typed.trim().toLowerCase());
      } catch (error) {
        problem = ` ${String(error)}`;
      }
      if (typed !== input.value || document.activeElement !== input) return;
      const fresh = found.filter((f) => !local.some((l) => l.title === f.title));
      if (fresh.length > 0) {
        const kept = active;
        show([...local, ...fresh].slice(0, ROWS), true);
        highlight(Math.min(kept, shown.length - 1));
      } else if (local.length === 0) status.textContent = `No station near “${typed.trim()}”.${problem}`;
    }, PAUSE);
  }

  input.addEventListener("input", () => void update());
  input.addEventListener("focus", () => {
    input.select();
    void update();
  });
  input.addEventListener("blur", close);
  input.addEventListener("keydown", (e) => {
    if (!isOpen()) {
      if (e.key === "ArrowDown") void update();
      return;
    }
    if (e.key === "ArrowDown") highlight((active + 1) % shown.length);
    else if (e.key === "ArrowUp") highlight((active + shown.length - 1) % shown.length);
    else if (e.key === "Enter") pick(active);
    else if (e.key === "Escape") close();
    else return;
    e.preventDefault();
    e.stopPropagation();
  });

  return {
    /** What Enter would pick right now. */
    best: () => {
      const suggestion = input.value.trim() ? shown[active] : undefined;
      return suggestion ? { name: suggestion.title, stations: suggestion.stations } : null;
    },
  };
}
