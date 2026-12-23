export interface Point {
  latitude: number;
  longitude: number;
}

export interface Palette {
  paper: string;
  ink: string;
  dark: boolean;
}

interface Tile {
  image: HTMLImageElement;
  /** The tile redrawn in the theme's two colours, once it has loaded. */
  toned: HTMLCanvasElement | null;
  shownAt: number;
  failed: boolean;
}

const TILE = 256;
const MIN_ZOOM = 4;
const MAX_ZOOM = 17;
const HOME_ZOOM = 12;
/** Each toned tile takes 256 KB. */
const MAX_TILES = 48;
const FADE_MS = 260;
/** Shown when the place is a locality ID, which has no coordinates. */
const INDIA: Point = { latitude: 22.5, longitude: 80 };

const clamp = (value: number, low: number, high: number) => Math.min(high, Math.max(low, value));

/** Web Mercator, scaled so the whole world runs from 0 to 1. */
const toWorld = ({ latitude, longitude }: Point) => {
  const sin = Math.sin((clamp(latitude, -85, 85) * Math.PI) / 180);
  return { x: (longitude + 180) / 360, y: 0.5 - Math.log((1 + sin) / (1 - sin)) / (4 * Math.PI) };
};
const toPoint = (x: number, y: number): Point => ({
  latitude: (Math.atan(Math.sinh(Math.PI * (1 - 2 * y))) * 180) / Math.PI,
  longitude: x * 360 - 180,
});

/**
 * A small street map in the theme's two colours. It draws only while something
 * moves, and asks for tiles only while it is on screen.
 */
export class StreetMap {
  private readonly ctx: CanvasRenderingContext2D;
  private readonly tiles = new Map<string, Tile>();
  private palette: Palette = { paper: "#000", ink: "#fff", dark: true };
  private centre = toWorld(INDIA);
  private zoom = MIN_ZOOM;
  private wantedZoom = MIN_ZOOM;
  /** The spot, from the middle of the map, that stays put while zooming. */
  private anchor = { x: 0, y: 0 };
  /** Glide after letting go, in pixels per second. */
  private glide = { x: 0, y: 0 };
  private home: Point | null = null;
  private label = "";
  private picked: Point | null = null;
  private width = 0;
  private height = 0;
  private seen = false;
  private frame = 0;
  private last = 0;
  private readonly still = matchMedia("(prefers-reduced-motion: reduce)");

  /** `onPick` gets the clicked point, or null when the pin is taken away. */
  constructor(
    private readonly canvas: HTMLCanvasElement,
    private readonly onPick: (point: Point | null) => void,
  ) {
    this.ctx = canvas.getContext("2d")!;
    new ResizeObserver(() => this.resize()).observe(canvas);
    new IntersectionObserver(([entry]) => {
      this.seen = entry!.isIntersecting;
      this.redraw();
    }).observe(canvas);
    this.listen();
  }

  /** Marks the place and, when it is a different one, moves there. */
  show(home: Point | null, label: string): void {
    const moved = home?.latitude !== this.home?.latitude || home?.longitude !== this.home?.longitude;
    this.home = home;
    this.label = label;
    if (moved) {
      this.centre = toWorld(home ?? INDIA);
      this.zoom = this.wantedZoom = home ? HOME_ZOOM : MIN_ZOOM;
      this.glide = { x: 0, y: 0 };
      this.pick(null);
    }
    this.retry();
    this.redraw();
  }

  setPalette(palette: Palette): void {
    this.palette = palette;
    for (const tile of this.tiles.values()) if (tile.toned) this.tone(tile);
    this.redraw();
  }

  zoomBy(steps: number, x = 0, y = 0): void {
    this.anchor = { x, y };
    this.wantedZoom = clamp(Math.round(this.wantedZoom) + steps, MIN_ZOOM, MAX_ZOOM);
    this.retry();
    this.redraw();
  }

  /** Frees the tiles when the map is turned off. */
  release(): void {
    this.tiles.clear();
  }

  // ------------------------------------------------------------------ Input

  private listen(): void {
    const { canvas } = this;
    let held: { x: number; y: number; at: number; travelled: number } | null = null;

    canvas.addEventListener("pointerdown", (e) => {
      canvas.setPointerCapture(e.pointerId);
      held = { x: e.clientX, y: e.clientY, at: e.timeStamp, travelled: 0 };
      this.glide = { x: 0, y: 0 };
    });
    canvas.addEventListener("pointermove", (e) => {
      if (!held) return;
      const [dx, dy] = [e.clientX - held.x, e.clientY - held.y];
      const seconds = Math.max(1, e.timeStamp - held.at) / 1000;
      // Averaged a little, so one jittery event can't throw the map.
      this.glide.x = this.glide.x * 0.6 + (dx / seconds) * 0.4;
      this.glide.y = this.glide.y * 0.6 + (dy / seconds) * 0.4;
      held = { x: e.clientX, y: e.clientY, at: e.timeStamp, travelled: held.travelled + Math.hypot(dx, dy) };
      if (held.travelled > 4) this.pan(dx, dy);
      this.redraw();
    });
    canvas.addEventListener("pointerup", (e) => {
      if (!held) return;
      const paused = e.timeStamp - held.at > 80;
      const clicked = held.travelled <= 4;
      held = null;
      if (paused || clicked || this.still.matches) this.glide = { x: 0, y: 0 };
      if (clicked) {
        const box = canvas.getBoundingClientRect();
        const size = this.worldSize();
        const x = this.centre.x + (e.clientX - box.left - this.width / 2) / size;
        this.pick(toPoint(((x % 1) + 1) % 1, this.centre.y + (e.clientY - box.top - this.height / 2) / size));
      }
      this.redraw();
    });
    canvas.addEventListener("pointercancel", () => (held = null));

    canvas.addEventListener(
      "wheel",
      (e) => {
        // Until the map is clicked, the wheel scrolls the page. Pinching always zooms.
        if (!e.ctrlKey && document.activeElement !== canvas) return;
        e.preventDefault();
        const box = canvas.getBoundingClientRect();
        this.anchor = { x: e.clientX - box.left - this.width / 2, y: e.clientY - box.top - this.height / 2 };
        const step = clamp(-e.deltaY * (e.ctrlKey ? 0.02 : 0.004), -1, 1);
        this.wantedZoom = clamp(this.wantedZoom + step, MIN_ZOOM, MAX_ZOOM);
        this.redraw();
      },
      { passive: false },
    );
    canvas.addEventListener("pointerleave", () => canvas.blur());
    canvas.addEventListener("keydown", (e) => {
      const pans: Record<string, [number, number]> = {
        ArrowLeft: [60, 0],
        ArrowRight: [-60, 0],
        ArrowUp: [0, 60],
        ArrowDown: [0, -60],
      };
      const pan = pans[e.key];
      if (pan) this.pan(...pan);
      else if (e.key === "+" || e.key === "=") this.zoomBy(1);
      else if (e.key === "-") this.zoomBy(-1);
      else if (e.key === "Enter") this.pick(toPoint(this.centre.x, this.centre.y));
      else if (e.key === "Escape" && this.picked) this.pick(null);
      else return;
      e.preventDefault();
      e.stopPropagation();
      this.redraw();
    });
  }

  private pick(point: Point | null): void {
    this.picked = point;
    this.onPick(point);
  }

  private pan(dx: number, dy: number): void {
    const size = this.worldSize();
    this.centre.x = (((this.centre.x - dx / size) % 1) + 1) % 1;
    this.centre.y = clamp(this.centre.y - dy / size, 0, 1);
  }

  private worldSize(): number {
    return TILE * 2 ** this.zoom;
  }

  // ------------------------------------------------------------------ Tiles

  private tile(z: number, x: number, y: number): Tile {
    const key = `${z}/${x}/${y}`;
    let tile = this.tiles.get(key);
    if (tile) {
      // Moved to the end, so the front of the map is the least recently used.
      this.tiles.delete(key);
    } else {
      const image = new Image();
      const fresh: Tile = { image, toned: null, shownAt: 0, failed: false };
      image.onload = () => {
        this.tone(fresh);
        fresh.shownAt = performance.now();
        this.redraw();
      };
      image.onerror = () => (fresh.failed = true);
      image.src = `https://tile.openstreetmap.org/${key}.png`;
      tile = fresh;
    }
    this.tiles.set(key, tile);
    return tile;
  }

  /** Forgets tiles that failed, so the next drawing asks for them again. */
  private retry(): void {
    for (const [key, tile] of this.tiles) if (tile.failed) this.tiles.delete(key);
  }

  private tone(tile: Tile): void {
    const { paper, ink, dark } = this.palette;
    const canvas = (tile.toned ??= document.createElement("canvas"));
    canvas.width = canvas.height = TILE;
    const ctx = canvas.getContext("2d")!;
    ctx.filter = dark ? "grayscale(1) invert(1) contrast(1.15) brightness(0.8)" : "grayscale(1) brightness(1.07) contrast(1.05)";
    ctx.drawImage(tile.image, 0, 0);
    ctx.filter = "none";
    // Light grey becomes paper and dark grey becomes ink, or the other way round.
    ctx.globalCompositeOperation = "multiply";
    ctx.fillStyle = dark ? ink : paper;
    ctx.fillRect(0, 0, TILE, TILE);
    ctx.globalCompositeOperation = "screen";
    ctx.fillStyle = dark ? paper : ink;
    ctx.fillRect(0, 0, TILE, TILE);
  }

  // ---------------------------------------------------------------- Drawing

  private resize(): void {
    const scale = Math.min(devicePixelRatio || 1, 2);
    const { clientWidth, clientHeight } = this.canvas;
    if (clientWidth === 0) return; // Hidden.
    this.width = clientWidth;
    this.height = clientHeight;
    this.canvas.width = Math.round(clientWidth * scale);
    this.canvas.height = Math.round(clientHeight * scale);
    this.ctx.setTransform(scale, 0, 0, scale, 0, 0);
    this.draw(performance.now());
  }

  private redraw(): void {
    if (this.frame || !this.seen) return;
    this.last = performance.now();
    this.frame = requestAnimationFrame(this.tick);
  }

  private readonly tick = (now: number): void => {
    this.frame = 0;
    const dt = clamp((now - this.last) / 1000, 0, 0.05);
    this.last = now;
    const moving = this.move(dt);
    const fading = this.draw(now);
    if ((moving || fading) && this.seen) this.frame = requestAnimationFrame(this.tick);
  };

  private move(dt: number): boolean {
    const before = this.worldSize();
    const gap = this.wantedZoom - this.zoom;
    this.zoom = Math.abs(gap) < 0.002 || this.still.matches ? this.wantedZoom : this.zoom + gap * (1 - Math.exp(-11 * dt));
    const after = this.worldSize();
    this.centre.x += this.anchor.x * (1 / before - 1 / after);
    this.centre.y = clamp(this.centre.y + this.anchor.y * (1 / before - 1 / after), 0, 1);

    const { glide } = this;
    const gliding = Math.hypot(glide.x, glide.y) > 4;
    if (gliding && !this.canvas.matches(":active")) {
      this.pan(glide.x * dt, glide.y * dt);
      const slow = Math.exp(-4.5 * dt);
      glide.x *= slow;
      glide.y *= slow;
    }
    return this.zoom !== this.wantedZoom || gliding;
  }

  /** Returns true while tiles are still fading in. */
  private draw(now: number): boolean {
    const { ctx, width, height } = this;
    if (!this.seen || width === 0) return false;
    ctx.fillStyle = this.palette.paper;
    ctx.fillRect(0, 0, width, height);

    const z = clamp(Math.round(this.zoom), MIN_ZOOM, MAX_ZOOM);
    const across = 2 ** z;
    const size = this.worldSize() / across;
    const left = this.centre.x * across * size - width / 2;
    const top = this.centre.y * across * size - height / 2;
    let fading = false;
    for (let y = Math.max(0, Math.floor(top / size)); y <= Math.min(across - 1, Math.floor((top + height) / size)); y++) {
      for (let column = Math.floor(left / size); column <= Math.floor((left + width) / size); column++) {
        const x = ((column % across) + across) % across;
        const tile = this.tile(z, x, y);
        const alpha = tile.toned ? Math.min(1, (now - tile.shownAt) / FADE_MS) : 0;
        // Rounded out to whole pixels, so no seams show between tiles.
        const [px, py] = [Math.floor(column * size - left), Math.floor(y * size - top)];
        const side = Math.ceil(size) + 1;
        if (alpha < 1) this.drawWider(z, x, y, px, py, side);
        if (tile.toned) {
          ctx.globalAlpha = Math.max(0, alpha);
          ctx.drawImage(tile.toned, px, py, side, side);
          ctx.globalAlpha = 1;
          fading ||= alpha < 1;
        }
      }
    }
    for (const key of this.tiles.keys()) {
      if (this.tiles.size <= MAX_TILES) break;
      this.tiles.delete(key);
    }

    if (this.picked) this.ring(this.picked);
    if (this.home) this.marker(this.home);
    return fading;
  }

  /** Stretches a tile from further out over the gap while the sharp one loads. */
  private drawWider(z: number, x: number, y: number, px: number, py: number, side: number): void {
    for (let up = 1; up <= 4 && z - up >= MIN_ZOOM; up++) {
      const wide = this.tiles.get(`${z - up}/${x >> up}/${y >> up}`);
      if (!wide?.toned) continue;
      const part = TILE >> up;
      const mask = (1 << up) - 1;
      this.ctx.drawImage(wide.toned, (x & mask) * part, (y & mask) * part, part, part, px, py, side, side);
      return;
    }
  }

  private place(point: Point): [x: number, y: number] {
    const { x, y } = toWorld(point);
    const size = this.worldSize();
    return [this.width / 2 + (x - this.centre.x) * size, this.height / 2 + (y - this.centre.y) * size];
  }

  private ring(point: Point): void {
    const { ctx, palette } = this;
    const [x, y] = this.place(point);
    for (const [colour, lineWidth] of [
      [palette.paper, 5],
      [palette.ink, 2],
    ] as const) {
      ctx.strokeStyle = colour;
      ctx.lineWidth = lineWidth;
      ctx.beginPath();
      ctx.arc(x, y, 7, 0, Math.PI * 2);
      ctx.stroke();
    }
  }

  /** A dot on the place, with its reading in a pill above. */
  private marker(point: Point): void {
    const { ctx, palette, label } = this;
    const [x, y] = this.place(point);
    ctx.fillStyle = palette.paper;
    ctx.beginPath();
    ctx.arc(x, y, 7, 0, Math.PI * 2);
    ctx.fill();
    ctx.fillStyle = palette.ink;
    ctx.beginPath();
    ctx.arc(x, y, 4.5, 0, Math.PI * 2);
    ctx.fill();
    if (!label) return;
    ctx.font = `600 13px ${getComputedStyle(this.canvas).fontFamily}`;
    ctx.textAlign = "center";
    ctx.textBaseline = "middle";
    const wide = ctx.measureText(label).width + 20;
    ctx.beginPath();
    ctx.roundRect(x - wide / 2, y - 39, wide, 26, 13);
    ctx.fill();
    ctx.fillStyle = palette.paper;
    ctx.fillText(label, x, y - 25.5);
  }
}
