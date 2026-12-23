import type { Condition } from "./bridge";

const svg = (body: string, cls = "") => `<svg viewBox="0 0 24 24" class="${cls}">${body}</svg>`;

const CLOUD = `<path d="M7 15.5a4 4 0 0 1-.4-8 5.5 5.5 0 0 1 10.5 1.3 3.4 3.4 0 0 1-.1 6.7z"/>`;

/** The moon's age as a fraction of its cycle: 0 is new, 0.5 is full. */
export function moonPhase(at: number): number {
  const NEW_MOON = 947_182_440; // 6 January 2000, 18:14 UTC
  const CYCLE = 29.530588853 * 86_400;
  return (((at - NEW_MOON) / CYCLE) % 1 + 1) % 1;
}

/** Tonight's moon as seen from the northern hemisphere, with its lit side filled. */
function moon(at: number): string {
  const phase = moonPhase(at);
  const waxing = phase < 0.5;
  const edge = Math.abs(Math.cos(phase * 2 * Math.PI)) * 7.5;
  const crescent = phase < 0.25 || phase > 0.75;
  const lit = `M12 4.5a7.5 7.5 0 0 1 0 15A${edge.toFixed(2)} 7.5 0 0 ${crescent ? 0 : 1} 12 4.5z`;
  return svg(
    `<circle cx="12" cy="12" r="7.5" opacity=".45"/>
     <path class="solid" d="${lit}"${waxing ? "" : ` transform="matrix(-1 0 0 1 24 0)"`}/>
     <path class="twinkle" d="M20.5 3v2.6M19.2 4.3h2.6"/>`,
  );
}

export type Look = Condition | "dry" | "cloudy";

export const iconFor = (look: Look, at: number) => (look === "clear_night" ? moon(at) : icons[look]);

const icons: Record<Exclude<Look, "clear_night">, string> = {
  clear_day: svg(
    `<circle cx="12" cy="12" r="4"/>
     <path class="spin" d="M12 2.5v2M12 19.5v2M2.5 12h2M19.5 12h2M5.3 5.3l1.4 1.4M17.3 17.3l1.4 1.4M18.7 5.3l-1.4 1.4M6.7 17.3l-1.4 1.4"/>`,
  ),
  cloudy: svg(`<g class="drift">${CLOUD}</g>`),
  rain: svg(`${CLOUD}<path class="fall" d="m9 18.5-.7 2"/><path class="fall" d="m12.8 18.5-.7 2"/><path class="fall" d="m16.6 18.5-.7 2"/>`),
  heavy_rain: svg(
    `${CLOUD}<path class="fall" d="m7.4 18-1.2 3.4"/><path class="fall" d="m10.6 18-1.2 3.4"/><path class="fall" d="m13.8 18-1.2 3.4"/><path class="fall" d="m17 18-1.2 3.4"/>`,
    "fast",
  ),
  windy: svg(
    `<path class="drift" d="M3 9h10.5a2.75 2.75 0 1 0-2.6-3.6"/>
     <path class="drift" d="M3 12.5h15.2a2.6 2.6 0 1 1-2.5 3.4"/>
     <path class="drift" d="M3 16h7.6a2.3 2.3 0 1 1-2.2 3"/>`,
  ),
  dry: svg(`<path d="M12 3.5c3.4 4 5.5 7 5.5 10a5.5 5.5 0 0 1-11 0c0-3 2.1-6 5.5-10z"/><path class="twinkle" d="M9.3 14a2.8 2.8 0 0 0 2.2 2.6"/>`),
  humid_haze: svg(
    `<path d="M7.8 9.5a4.3 4.3 0 0 1 8.4 0"/>
     <path class="drift" d="M4 13h16"/><path class="drift" d="M6.5 16.5h11"/><path class="drift" d="M9 20h6"/>`,
  ),
};
