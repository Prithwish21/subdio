import type { Condition, Motion } from "./bridge";

type Kind = "rain" | "sun" | "stars" | "currents" | "haze";

/** run: animate. rest: ease to a still picture. off: stop at once. */
export type Pace = "run" | "rest" | "off";

interface Particle {
  x: number;
  y: number;
  /** 0 to 1. Nearer particles are larger, faster and brighter. */
  depth: number;
  phase: number;
}

interface Ripple {
  x: number;
  y: number;
  age: number;
}

const KINDS: Record<Condition, Kind> = {
  clear_day: "sun",
  clear_night: "stars",
  rain: "rain",
  heavy_rain: "rain",
  windy: "currents",
  humid_haze: "haze",
};

/** How strongly each sky shows in the theme's ink. Text has to stay easy to read. */
const STRENGTH: Record<Kind, number> = { rain: 0.36, sun: 0.34, stars: 0.75, currents: 0.4, haze: 0.45 };
const COUNTS: Record<Kind, number> = { rain: 170, sun: 30, stars: 75, currents: 13, haze: 7 };
const MAX_RIPPLES = 14;
/** In Normal motion, waiting on a timer before asking for a frame gives about
 *  thirty a second and keeps a 120 Hz screen from waking the page 120 times. */
const FRAME_GAP_MS = 27;
const TAU = Math.PI * 2;

/** Moves `from` towards `to` at the same speed whatever the frame rate. */
const ease = (from: number, to: number, rate: number, dt: number) => to + (from - to) * Math.exp(-rate * dt);

/**
 * The atmosphere behind the interface, drawn in the current theme's ink. All
 * motion runs on one clock that can slow to a stop and start again.
 */
export class Sky {
  private readonly ctx: CanvasRenderingContext2D;
  private readonly cloud = document.createElement("canvas");
  private readonly shafts = document.createElement("canvas");
  private particles: Particle[] = [];
  private ripples: Ripple[] = [];
  private kind: Kind = "sun";
  private wanted: Kind | null = null;
  private fade = 0;
  private intensity = 0;
  private targetIntensity = 0;
  /** Sideways wind on screen, -1 to 1. Positive blows to the right. */
  private wind = 0;
  private targetWind = 0;
  private gust = 0;
  private lookX = 0;
  private lookY = 0;
  private targetLookX = 0;
  private targetLookY = 0;
  private scroll = 0;
  private flash = 0;
  private flashTarget = 0;
  /** Seconds until the next lightning or shooting star. */
  private untilEvent = 8;
  private star: { x: number; y: number; age: number } | null = null;

  private motion: Motion = "smooth";
  private pace: Pace = "run";
  private tempo = 1;
  /** Seconds of motion so far. Stands still while resting. */
  private time = 0;
  private ink = "255,255,255";
  /** Light drawn in dark ink looks like shadow, so light themes get less of it. */
  private glow = 1;
  private width = 0;
  private height = 0;
  private frame = 0;
  private timer = 0;
  private last = 0;
  private readonly still = matchMedia("(prefers-reduced-motion: reduce)");

  /** `onFrame` runs on every drawn frame, so other slow motion can share the clock. */
  constructor(
    private readonly canvas: HTMLCanvasElement,
    private readonly onFrame: (milliseconds: number) => void,
  ) {
    this.ctx = canvas.getContext("2d")!;
    new ResizeObserver(() => this.resize()).observe(canvas);
    this.still.addEventListener("change", () => this.run());
    this.resize();
  }

  /**
   * `rain` is in mm/min; about 0.6 reads as a downpour. `windSpeed` is in m/s and
   * `windFrom` in degrees, so the sky leans the way the real wind blows.
   */
  show(condition: Condition, rain: number, windSpeed: number, windFrom: number): void {
    this.wanted = KINDS[condition];
    this.targetIntensity = Math.min(1, Math.sqrt(Math.max(0, rain) / 0.6));
    this.targetWind = -Math.sin((windFrom * Math.PI) / 180) * Math.min(1, windSpeed / 12);
    this.run();
  }

  /** A puff of wind that dies down by itself. */
  stir(): void {
    this.gust = this.targetWind < 0 ? -1 : 1;
    this.run();
  }

  /** Shifts near things more than far ones. Both values run from -1 to 1. */
  lookTowards(x: number, y: number): void {
    this.targetLookX = x;
    this.targetLookY = y;
  }

  /** Keeps the light behind the sun or moon as the page scrolls. */
  setScroll(top: number): void {
    this.scroll = top;
  }

  setInk(rgb: string): void {
    this.ink = rgb;
    this.glow = parseInt(rgb) < 128 ? 0.5 : 1;
    this.paintCloud();
    this.paintShafts();
    this.run();
  }

  setMotion(motion: Motion): void {
    if (motion === this.motion) return;
    this.motion = motion;
    this.run();
  }

  setPace(pace: Pace): void {
    if (pace === this.pace) return;
    this.pace = pace;
    this.run();
  }

  // ------------------------------------------------------------------ Clock

  private run(): void {
    cancelAnimationFrame(this.frame);
    clearTimeout(this.timer);
    if (this.pace === "off" || !this.wanted) return;
    if (this.still.matches || (this.pace === "rest" && this.tempo === 0)) {
      this.settle(this.wanted);
      return;
    }
    this.last = performance.now();
    this.frame = requestAnimationFrame(this.tick);
  }

  /** Draws the scene once, as it would look after settling in. */
  private settle(kind: Kind): void {
    if (kind !== this.kind || this.particles.length === 0) this.populate(kind);
    this.fade = 1;
    this.intensity = this.targetIntensity;
    this.wind = this.targetWind;
    this.draw(0);
  }

  private readonly tick = (now: number): void => {
    const real = Math.min(Math.max(now - this.last, 0), 100) / 1000;
    this.last = now;
    const resting = this.pace === "rest";
    this.tempo = ease(this.tempo, resting ? 0 : 1, 3.5, real);
    if (resting && this.tempo < 0.02) {
      this.tempo = 0;
      if (this.wanted) this.settle(this.wanted);
      return;
    }
    if (this.motion === "smooth") this.frame = requestAnimationFrame(this.tick);
    else this.timer = setTimeout(() => (this.frame = requestAnimationFrame(this.tick)), FRAME_GAP_MS);

    const dt = real * this.tempo;
    this.time += dt;

    // Fade the old weather out before the new weather comes in.
    if (this.wanted && (this.wanted !== this.kind || this.particles.length === 0)) {
      this.fade -= real * 2.6;
      if (this.fade <= 0 || this.particles.length === 0) this.populate(this.wanted);
    } else {
      this.fade = Math.min(1, this.fade + real * 1.4);
    }
    this.intensity = ease(this.intensity, this.targetIntensity, 1.5, real);
    this.wind = ease(this.wind, this.targetWind, 1.5, real);
    this.lookX = ease(this.lookX, this.targetLookX, 3, real);
    this.lookY = ease(this.lookY, this.targetLookY, 3, real);
    this.gust = ease(this.gust, 0, 1.8, dt);
    if (Math.abs(this.gust) > 0.01) this.blow(dt);
    this.draw(dt);
    this.onFrame(this.time * 1000);
  };

  private blow(dt: number): void {
    const margin = 40;
    const span = this.width + margin * 2;
    for (const p of this.particles) {
      p.x += this.gust * (140 + 420 * p.depth) * dt;
      p.x = ((((p.x + margin) % span) + span) % span) - margin;
    }
  }

  private populate(kind: Kind): void {
    this.kind = kind;
    this.fade = 0;
    this.ripples = [];
    this.star = null;
    this.flash = this.flashTarget = 0;
    this.untilEvent = 5 + Math.random() * 6;
    this.particles = Array.from({ length: COUNTS[kind] }, () => ({
      x: Math.random() * this.width,
      y: Math.random() * this.height,
      depth: Math.random(),
      phase: Math.random() * TAU,
    }));
  }

  private resize(): void {
    const scale = Math.min(devicePixelRatio || 1, 2);
    const { clientWidth, clientHeight } = this.canvas;
    if (clientWidth === 0) return; // Hidden.
    this.width = clientWidth;
    this.height = clientHeight;
    this.canvas.width = Math.round(clientWidth * scale);
    this.canvas.height = Math.round(clientHeight * scale);
    this.ctx.setTransform(scale, 0, 0, scale, 0, 0);
    this.particles = [];
    this.run();
  }

  // ---------------------------------------------------------------- Drawing

  private draw(dt: number): void {
    const { ctx } = this;
    ctx.clearRect(0, 0, this.width, this.height);
    if (this.fade <= 0) return;
    ctx.globalAlpha = 1;
    this[this.kind](dt);
  }

  private colour(alpha: number): string {
    return `rgba(${this.ink},${(alpha * this.fade * STRENGTH[this.kind]).toFixed(3)})`;
  }

  /** A soft cloud, painted once per theme and then only moved and stretched. */
  private paintCloud(): void {
    const { cloud } = this;
    cloud.width = 256;
    cloud.height = 128;
    const ctx = cloud.getContext("2d")!;
    const puffs: [x: number, y: number, r: number][] = [
      [70, 72, 52],
      [118, 56, 56],
      [168, 66, 58],
      [204, 80, 44],
      [128, 84, 44],
    ];
    for (const [x, y, r] of puffs) {
      const puff = ctx.createRadialGradient(x, y, 0, x, y, r);
      puff.addColorStop(0, `rgba(${this.ink},0.34)`);
      puff.addColorStop(0.55, `rgba(${this.ink},0.13)`);
      puff.addColorStop(1, `rgba(${this.ink},0)`);
      ctx.fillStyle = puff;
      ctx.fillRect(x - r, y - r, r * 2, r * 2);
    }
  }

  /** Soft beams around a centre, painted once per theme and then only turned. */
  private paintShafts(): void {
    const { shafts } = this;
    const half = 256;
    shafts.width = shafts.height = half * 2;
    const ctx = shafts.getContext("2d")!;
    const beams = ctx.createConicGradient(0, half, half);
    const list: [at: number, reach: number, strength: number][] = [
      [0.07, 0.04, 0.8],
      [0.2, 0.06, 0.5],
      [0.33, 0.035, 0.9],
      [0.47, 0.055, 0.6],
      [0.61, 0.04, 0.85],
      [0.76, 0.06, 0.5],
      [0.9, 0.045, 0.75],
    ];
    for (const [at, reach, strength] of list) {
      for (let k = -4; k <= 4; k++) {
        const alpha = strength * Math.cos((k * Math.PI) / 8) ** 2;
        beams.addColorStop(at + (reach * k) / 4, `rgba(${this.ink},${alpha.toFixed(3)})`);
      }
    }
    ctx.fillStyle = beams;
    ctx.fillRect(0, 0, half * 2, half * 2);
    ctx.globalCompositeOperation = "destination-in";
    const fall = ctx.createRadialGradient(half, half, 0, half, half, half);
    fall.addColorStop(0, "rgba(0,0,0,0)");
    fall.addColorStop(0.09, "rgba(0,0,0,0.9)");
    fall.addColorStop(0.45, "rgba(0,0,0,0.35)");
    fall.addColorStop(1, "rgba(0,0,0,0)");
    ctx.fillStyle = fall;
    ctx.fillRect(0, 0, half * 2, half * 2);
  }

  /** Drifting clouds: `y` and `size` are fractions of the window. */
  private clouds(count: number, y: number, size: number, alpha: number, speed: number): void {
    const { ctx, width, height, time } = this;
    const direction = this.wind < 0 ? -1 : 1;
    for (let i = 0; i < count; i++) {
      const near = (i + 1) / count;
      const w = width * size * (0.8 + near * 0.5);
      const h = w * 0.5;
      const span = width + w;
      const travelled = time * speed * (0.5 + near) * direction + (i * span) / count + i * 57;
      const x = (((travelled % span) + span) % span) - w + this.lookX * near * 10;
      ctx.globalAlpha = alpha * this.fade * (0.6 + 0.4 * near);
      ctx.drawImage(this.cloud, x, height * y + ((i * 37) % 50) - h / 2 + this.lookY * near * 6, w, h);
    }
    ctx.globalAlpha = 1;
  }

  /** Light around the sun or moon, which sits in the top corner of the page. */
  private halo(radius: number, alpha: number): void {
    const { ctx, width } = this;
    const [x, y] = this.lamp();
    const light = ctx.createRadialGradient(x, y, 0, x, y, radius);
    light.addColorStop(0, this.colour(alpha * this.glow));
    light.addColorStop(0.4, this.colour(alpha * this.glow * 0.35));
    light.addColorStop(1, this.colour(0));
    ctx.fillStyle = light;
    ctx.fillRect(x - radius, 0, width - x + radius, y + radius);
  }

  /** The centre of #icon; see .weather-icon in styles.css. */
  private lamp(): [number, number] {
    return [this.width - 66, 96 - this.scroll];
  }

  private rain(dt: number): void {
    const { ctx, width, height, intensity } = this;
    this.lightning(dt);
    this.clouds(4, 0.04, 0.95, 0.24 + 0.16 * intensity, 7);

    const active = Math.round(COUNTS.rain * (0.15 + 0.85 * intensity));
    // Even still air gets a slight lean: perfectly vertical rain looks wrong.
    const lean = this.wind * 0.5 + this.gust * 0.5;
    const slant = Math.abs(lean) < 0.06 ? 0.06 : lean;
    const drift = height * slant;
    ctx.lineCap = "round";
    // Three depths, one stroke each: far rain is fine and slow, near rain bold and fast.
    for (let band = 0; band < 3; band++) {
      ctx.strokeStyle = this.colour(0.3 + band * 0.32);
      ctx.lineWidth = 0.55 + band * 0.35;
      const shift = this.lookX * band * 5;
      ctx.beginPath();
      for (let i = band; i < active; i += 3) {
        const p = this.particles[i]!;
        const near = (band + p.depth) / 3;
        const speed = (300 + 520 * intensity) * (0.55 + near);
        const length = (8 + 18 * intensity) * (0.5 + near);
        p.y += speed * dt;
        p.x += speed * slant * dt;
        if (p.y - length > height) {
          p.y = -Math.random() * 60;
          p.x = Math.random() * (width + Math.abs(drift)) - Math.max(0, drift);
        }
        ctx.moveTo(p.x + shift, p.y);
        ctx.lineTo(p.x + shift - length * slant, p.y - length);
      }
      ctx.stroke();
    }
    this.splash(dt);
  }

  /** Rings where drops land, near the bottom of the window. */
  private splash(dt: number): void {
    const { ctx, width, height, ripples } = this;
    if (ripples.length < MAX_RIPPLES && Math.random() < dt * (2 + 16 * this.intensity)) {
      ripples.push({ x: Math.random() * width, y: height * (0.84 + Math.random() * 0.15), age: 0 });
    }
    ctx.lineWidth = 0.8;
    for (const ring of ripples) {
      ring.age += dt * 1.5;
      const reach = 1 - (1 - Math.min(1, ring.age)) ** 2;
      const nearness = (ring.y / height - 0.84) / 0.15;
      const radius = (8 + 12 * nearness) * reach;
      ctx.strokeStyle = this.colour(0.9 * Math.max(0, 1 - ring.age));
      ctx.beginPath();
      ctx.ellipse(ring.x, ring.y, radius, radius * 0.28, 0, 0, TAU);
      ctx.stroke();
    }
    this.ripples = ripples.filter((r) => r.age < 1);
  }

  /** One slow swell of light behind the clouds in a downpour. Never a strobe. */
  private lightning(dt: number): void {
    if (this.targetIntensity > 0.85) this.untilEvent -= dt;
    if (this.untilEvent <= 0) {
      this.flashTarget = 1;
      this.untilEvent = 14 + Math.random() * 14;
    }
    this.flash = ease(this.flash, this.flashTarget, this.flashTarget ? 9 : 2, dt);
    if (this.flash > 0.9) this.flashTarget = 0;
    if (this.flash < 0.01) return;
    const { ctx, width, height } = this;
    const glow = ctx.createRadialGradient(width * 0.3, 0, 0, width * 0.3, 0, height * 0.75);
    glow.addColorStop(0, this.colour(0.5 * this.flash));
    glow.addColorStop(1, this.colour(0));
    ctx.fillStyle = glow;
    ctx.fillRect(0, 0, width, height);
  }

  private sun(dt: number): void {
    const { ctx, time } = this;
    const [x, y] = this.lamp();
    this.halo(300, 0.42 + 0.06 * Math.sin(time * 0.5));

    // Two sets of beams turning opposite ways, so their light slowly shifts.
    const reach = Math.hypot(this.width, this.height);
    for (const [turn, alpha] of [
      [0.014, 0.24],
      [-0.01, 0.16],
    ] as const) {
      ctx.save();
      ctx.translate(x, y);
      ctx.rotate(time * turn);
      ctx.globalAlpha = alpha * this.fade * this.glow;
      ctx.drawImage(this.shafts, -reach, -reach, reach * 2, reach * 2);
      ctx.restore();
    }

    for (const p of this.particles) {
      p.y -= (3 + 7 * p.depth) * dt;
      p.x += (Math.sin(time * 0.3 + p.phase) * 5 + this.wind * 14) * dt;
      if (p.y < -4) {
        p.y = this.height + 4;
        p.x = Math.random() * this.width;
      }
      this.disc(p, 0.5 + p.depth * 0.9, 0.3 + 0.6 * Math.sin(time * 0.6 + p.phase) ** 2);
    }
  }

  private stars(dt: number): void {
    const { ctx, time, width, height } = this;
    this.halo(170, 0.3);
    for (const p of this.particles) {
      this.disc(p, 0.35 + p.depth ** 3 * 1.1, 0.2 + 0.8 * Math.sin(time * (0.2 + p.depth * 0.4) + p.phase) ** 2);
    }

    this.untilEvent -= dt;
    if (this.untilEvent <= 0) {
      this.star = { x: width * (0.35 + Math.random() * 0.4), y: height * (0.08 + Math.random() * 0.25), age: 0 };
      this.untilEvent = 12 + Math.random() * 14;
    }
    if (!this.star) return;
    this.star.age += dt * 1.1;
    const { x, y, age } = this.star;
    if (age >= 1) {
      this.star = null;
      return;
    }
    const travel = 170 * (1 - (1 - age) ** 2);
    const tail = 70 * Math.sin(age * Math.PI);
    const [headX, headY] = [x - travel, y + travel * 0.42];
    const streak = ctx.createLinearGradient(headX, headY, headX + tail, headY - tail * 0.42);
    streak.addColorStop(0, this.colour(Math.sin(age * Math.PI)));
    streak.addColorStop(1, this.colour(0));
    ctx.strokeStyle = streak;
    ctx.lineWidth = 1.2;
    ctx.beginPath();
    ctx.moveTo(headX, headY);
    ctx.lineTo(headX + tail, headY - tail * 0.42);
    ctx.stroke();
  }

  private currents(dt: number): void {
    const { ctx, width, height, time } = this;
    this.clouds(3, 0.08, 0.9, 0.26, 34);
    ctx.save();
    if (this.wind < 0) ctx.transform(-1, 0, 0, 1, width, 0);
    for (const p of this.particles) {
      const length = 80 + p.depth * 190;
      p.x += (70 + 190 * p.depth) * dt;
      if (p.x - length > width) {
        p.x = -Math.random() * 120;
        p.y = Math.random() * height;
      }
      const stroke = ctx.createLinearGradient(p.x - length, 0, p.x, 0);
      stroke.addColorStop(0, this.colour(0));
      stroke.addColorStop(0.75, this.colour(0.35 + p.depth * 0.6));
      stroke.addColorStop(1, this.colour(0));
      ctx.strokeStyle = stroke;
      ctx.lineWidth = 0.6 + p.depth * 0.8;
      ctx.beginPath();
      for (let step = 0; step <= 12; step++) {
        const x = p.x - length + (length * step) / 12;
        const y = p.y + Math.sin(x * 0.016 + time * 0.8 + p.phase) * (4 + p.depth * 5) + this.lookY * p.depth * 8;
        if (step === 0) ctx.moveTo(x, y);
        else ctx.lineTo(x, y);
      }
      ctx.stroke();
    }
    ctx.restore();
  }

  private haze(dt: number): void {
    const { ctx, width, time } = this;
    this.clouds(3, 0.12, 1.25, 0.26, 5);
    this.clouds(4, 0.72, 1.5, 0.22, 9);
    ctx.lineWidth = 0.8;
    for (const p of this.particles) {
      const length = 70 + p.depth * 130;
      p.x += (4 + 8 * p.depth) * dt;
      if (p.x - length > width) p.x = 0;
      const line = ctx.createLinearGradient(p.x - length, 0, p.x, 0);
      line.addColorStop(0, this.colour(0));
      line.addColorStop(0.5, this.colour(0.2 + 0.4 * Math.sin(time * 0.3 + p.phase) ** 2));
      line.addColorStop(1, this.colour(0));
      ctx.strokeStyle = line;
      ctx.beginPath();
      ctx.moveTo(p.x - length, p.y);
      ctx.lineTo(p.x, p.y);
      ctx.stroke();
    }
  }

  private disc(p: Particle, radius: number, alpha: number): void {
    this.ctx.fillStyle = this.colour(alpha);
    this.ctx.beginPath();
    this.ctx.arc(p.x + this.lookX * p.depth * 12, p.y + this.lookY * p.depth * 8, radius, 0, TAU);
    this.ctx.fill();
  }
}
