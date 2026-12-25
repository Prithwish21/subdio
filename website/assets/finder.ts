/* A search for places with suggestions, the same as in the app. */

import { Places, type Suggestion } from "../../src/places";

let loading: Promise<Places> | undefined;

/** The list of stations is only loaded once somebody asks. As a script, it also works without a server. */
export const load = (address: string) =>
  (loading ??= new Promise<Places>((done, failed) => {
    const script = document.createElement("script");
    script.src = address;
    script.onload = () => done(new Places((window as unknown as { stations: string }).stations));
    script.onerror = failed;
    document.head.append(script);
  }).catch((error) => {
    loading = undefined;
    throw error;
  }));

interface Options {
  input: HTMLInputElement;
  list: HTMLElement;
  /** What to say below: nothing, or why there are no suggestions. */
  say: (text: string) => void;
  choose: (choice: Suggestion, places: Places) => void;
  nothing: string;
}

export function attachFinder({ input, list, say, choose, nothing }: Options): { clear: () => void } {
  const address = input.dataset.list!;
  let shown: Suggestion[] = [], active = 0;

  function mark(index: number): void {
    active = index;
    [...list.children].forEach((row, i) => (row.ariaSelected = String(i === index)));
    if (shown.length) input.setAttribute("aria-activedescendant", `place-${index}`);
    else input.removeAttribute("aria-activedescendant");
  }

  function offer(suggestions: Suggestion[]): void {
    shown = suggestions;
    list.replaceChildren(
      ...suggestions.map(({ title, detail, rainOnly }, i) => {
        const row = document.createElement("li");
        row.id = `place-${i}`;
        row.role = "option";
        row.append(Object.assign(document.createElement("span"), { textContent: title }), Object.assign(document.createElement("small"), { textContent: rainOnly ? `${detail}, rain only` : detail }));
        row.addEventListener("pointerenter", () => mark(i));
        row.addEventListener("click", () => void pick(i));
        return row;
      }),
    );
    input.ariaExpanded = String(shown.length > 0);
    mark(0);
  }

  async function pick(index: number): Promise<void> {
    const choice = shown[index];
    if (!choice) return;
    const places = await load(address);
    offer([]);
    choose(choice, places);
  }

  input.addEventListener("focus", () => void load(address).catch(() => {}));
  input.addEventListener("input", async () => {
    const typed = input.value;
    try {
      const places = await load(address);
      if (typed !== input.value) return;
      offer(places.search(typed, 5));
      say(typed.trim() && !shown.length ? nothing : "");
    } catch {
      say("The list of stations didn't load. Check your connection and type again.");
    }
  });
  input.addEventListener("keydown", (event) => {
    if (!shown.length) return;
    if (event.key === "ArrowDown") mark((active + 1) % shown.length);
    else if (event.key === "ArrowUp") mark((active + shown.length - 1) % shown.length);
    else if (event.key === "Enter") void pick(active);
    else if (event.key === "Escape") offer([]);
    else return;
    event.preventDefault();
    event.stopPropagation();
  });
  return { clear: () => offer([]) };
}
