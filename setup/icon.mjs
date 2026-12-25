// Draws Subdio's icon in every size: `node setup/icon.mjs`. It uses Microsoft Edge to draw.
//
// The picture is the dome of the sky over the horizon, in black and greys.
// Every size gets its own drawing: the horizon sits on a whole pixel, and small ones have
// fewer rings, so that the icon stays clear by the clock.

import { execFileSync } from "node:child_process";
import { mkdtempSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";

const root = fileURLToPath(new URL("..", import.meta.url));

/* The app shows the icon in the colours of its theme: sky, outer ring, inner ring, sun, ground.
   Black is the icon itself. The website has the same colours in style.css. */
const THEMES = {
  white: ["#ececef", "#c6c6cc", "#85858d", "#1c1c1f", "#d8d8dd"],
  monsoon: ["#0b2029", "#2b5d6b", "#6ba3a8", "#e4f3f2", "#1d4a57"],
  indigo: ["#15154a", "#4a4ab2", "#918de2", "#ecebff", "#3838a0"],
  marigold: ["#e2990c", "#ffcd58", "#ffe9b0", "#fffdf6", "#6b4500"],
  lotus: ["#e59bb0", "#f7ccd7", "#fce6ec", "#ffffff", "#8a3c5a"],
};

function draw(size, round = true, theme) {
  const y = (Math.round(size * 0.71) * 256) / size;
  const own = THEMES[theme];
  const rings = own ? [[138, own[1]], [98, own[2]], [54, own[3]]] : size > 40
    ? [[172, "#29292c"], [128, "#404044"], [86, "#66666b"], [46, "#b4b4ba"]]
    : [[138, "#434347"], [98, "#717177"], [54, "#c6c6cb"]];
  const [top, low, ground] = own ? [own[0], own[0], own[4]] : size > 40 ? ["#0f0f10", "#19191b", "#222225"] : ["#161618", "#1c1c1e", "#2c2c2f"];
  return `<svg xmlns="http://www.w3.org/2000/svg" width="${size}" height="${size}" viewBox="0 0 256 256">
  <clipPath id="tile"><rect width="256" height="256" rx="${round ? 58 : 0}"/></clipPath>
  <clipPath id="sky"><path d="M0 0h256v${y}H0z"/></clipPath>
  <linearGradient id="night" x2="0" y2="1"><stop stop-color="${top}"/><stop offset="1" stop-color="${low}"/></linearGradient>
  <g clip-path="url(#tile)">
    <path d="M0 ${y}h256V256H0z" fill="${ground}"/>
    <g clip-path="url(#sky)">
      <path d="M0 0h256v${y}H0z" fill="url(#night)"/>
      ${rings.map(([r, colour]) => `<circle cx="128" cy="${y}" r="${r}" fill="${colour}"/>`).join("\n      ")}
    </g>
  </g>
</svg>
`;
}

/** Turns drawings into pixels with a browser that stays out of sight: [{ png, rgba, width }]. */
function paint(drawings) {
  const folder = mkdtempSync(join(tmpdir(), "icon-"));
  const page = join(folder, "page.html");
  /* Pictures in the page itself are ready when it has loaded, and Edge waits for that. */
  writeFileSync(page, `<!doctype html><meta charset="utf-8">${drawings.map(([svg]) => `<img src="data:image/svg+xml,${encodeURIComponent(svg)}">`).join("")}<pre></pre><script>
    onload = () => {
      const out = [...document.images].map((image) => {
        const canvas = document.createElement("canvas"), context = canvas.getContext("2d");
        const width = canvas.width = image.naturalWidth, height = canvas.height = image.naturalHeight;
        context.drawImage(image, 0, 0);
        const rgba = width > 64 ? "" : btoa(String.fromCharCode(...context.getImageData(0, 0, width, height).data));
        return { width, rgba, png: canvas.toDataURL().split(",")[1] };
      });
      document.querySelector("pre").textContent = JSON.stringify(out);
    };
  </script>`);
  const edge = join(process.env["ProgramFiles(x86)"], "Microsoft/Edge/Application/msedge.exe");
  const html = execFileSync(edge, ["--headless=new", "--disable-gpu", "--no-first-run", `--user-data-dir=${join(folder, "profile")}`, "--dump-dom", pathToFileURL(page).href], { maxBuffer: 1 << 28, stdio: ["ignore", "pipe", "ignore"] }).toString();
  rmSync(folder, { recursive: true, force: true, maxRetries: 5 });
  return JSON.parse(html.match(/<pre>(.*)<\/pre>/s)[1]).map((p) => ({ width: p.width, png: Buffer.from(p.png, "base64"), rgba: Buffer.from(p.rgba, "base64") }));
}

/** The kind of picture that Windows before Vista reads: rows from the bottom up, then a mask. */
function bitmap({ width, rgba }) {
  const row = Math.ceil(width / 32) * 4, out = Buffer.alloc(40 + width * width * 4 + row * width);
  out.writeUInt32LE(40, 0), out.writeInt32LE(width, 4), out.writeInt32LE(width * 2, 8), out.writeUInt16LE(1, 12), out.writeUInt16LE(32, 14);
  for (let y = 0; y < width; y++) for (let x = 0; x < width; x++) {
    const from = (y * width + x) * 4, up = width - 1 - y, to = 40 + (up * width + x) * 4;
    out[to] = rgba[from + 2], out[to + 1] = rgba[from + 1], out[to + 2] = rgba[from], out[to + 3] = rgba[from + 3];
    if (rgba[from + 3] < 128) out[40 + width * width * 4 + up * row + (x >> 3)] |= 128 >> (x & 7);
  }
  return out;
}

function ico(pictures) {
  const parts = pictures.map((p) => (p.width > 64 ? p.png : bitmap(p)));
  const head = Buffer.alloc(6 + 16 * parts.length);
  head.writeUInt16LE(1, 2), head.writeUInt16LE(parts.length, 4);
  let at = head.length;
  parts.forEach((part, i) => {
    const entry = 6 + 16 * i;
    head[entry] = head[entry + 1] = pictures[i].width & 255;
    head.writeUInt16LE(1, entry + 4), head.writeUInt16LE(32, entry + 6);
    head.writeUInt32LE(part.length, entry + 8), head.writeUInt32LE(at, entry + 12);
    at += part.length;
  });
  return Buffer.concat([head, ...parts]);
}

const sizes = [16, 20, 24, 32, 40, 48, 64, 128, 192, 256, 512];
const all = Object.fromEntries(paint(sizes.map((s) => [draw(s)])).map((p) => [p.width, p]));
const [touch] = paint([[draw(180, false)]]);
const save = (name, data) => { writeFileSync(join(root, name), data); console.log(name, data.length); };

save("src-tauri/icons/app.svg", draw(256));
save("src-tauri/icons/32x32.png", all[32].png);
save("src-tauri/icons/64x64.png", all[64].png);
save("src-tauri/icons/128x128.png", all[128].png);
save("src-tauri/icons/128x128@2x.png", all[256].png);
save("src-tauri/icons/icon.png", all[512].png);
for (const s of [16, 20, 24]) save(`src-tauri/icons/tray-${s}.png`, all[s].png);
for (const theme in THEMES) {
  const sizes = [16, 20, 24, 32];
  paint(sizes.map((s) => [draw(s, true, theme)])).forEach((p, i) => save(`src-tauri/icons/${theme}-${sizes[i]}.png`, p.png));
}
/* The window shows the first one, so that is a size that scales down well. */
save("src-tauri/icons/icon.ico", ico([48, 16, 20, 24, 32, 40, 64, 256].map((s) => all[s])));
save("lite/app.ico", ico([16, 20, 24, 32, 48].map((s) => all[s])));
/* The website shows it next to the name, so it gets the drawing for small sizes. */
save("website/assets/icon.svg", draw(32));
save("website/assets/icon-180.png", touch.png);
