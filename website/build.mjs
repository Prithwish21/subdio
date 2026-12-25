/* Makes "htdocs", the folder to upload, from the files around this one:

     npm run website

   Every page is a plain file, except for the puzzle, which is PHP. */

import { createHash } from "node:crypto";
import { existsSync } from "node:fs";
import { cp, mkdir, readFile, rm, writeFile } from "node:fs/promises";
import { fileURLToPath } from "node:url";
import { build } from "vite";

const here = (path) => fileURLToPath(new URL(path, import.meta.url));
const out = (path) => here(`htdocs/${path}`);
const read = (path) => readFile(here(path), "utf8");
const write = async (path, text) => {
  await mkdir(out(`${path}/..`), { recursive: true });
  await writeFile(out(path), text);
};

/* ---- What the pages say about the app ---- */

const github = "https://github.com/Prithwish21/subdio";
/* Where the website is. Search engines get this address. */
const website = "https://subdio.gt.tc/";
const list = (await read("../src/stations.txt")).split("\n");
const stations = list.filter((line) => line.includes("|"));
const kind = (name) => stations.filter((line) => line.trim().endsWith(`|${name}`)).length;

const facts = {
  github,
  setup: `${github}/releases/latest/download/Subdio_setup.exe`,
  liteCode: `${github}-lite`,
  lite: `${github}-lite/releases/latest/download/Subdio_Lite_setup.exe`,
  setupSize: "1.6 MB",
  liteSize: "0.16 MB",
  dashboard: "https://www.weatherunion.com/dashboard/",
  places: stations.length,
  cities: list.filter((line) => line.startsWith("# ")).length,
  full: kind("full"),
  part: kind("part"),
  rain: kind("rain"),
  bars: bars(),
  swatches: swatches(),
  windows: windows(),
};

/** The day of the app's sample weather: warm in the afternoon, with a shower a few hours ago. */
function bars() {
  return Array.from({ length: 48 }, (_, i) => {
    const ago = (47 - i) / 2, warmth = (1 - Math.cos((ago / 24) * 2 * Math.PI)) / 2;
    return `<i style="--i:${i};--h:${(0.3 + 0.7 * warmth).toFixed(3)}"${ago >= 5 && ago < 8.5 ? ' class="wet"' : ""}></i>`;
  }).join("");
}

/** One window for each of six cities, in its own theme and with one thing to change. They start with this
    made-up weather, until home.ts has the live one. weather.php has the same stations in CITIES. */
function windows() {
  const all = [
    /* theme, place, station and a spare one, hour, temperature, label, humidity, wind in m/s, from, rain in mm/min, mm today, alert, what the slider changes, its name and range */
    ["monsoon", "Mumbai", "ZWL006995 ZWL004692", 16, 23.1, "Heavy rain", 96, 6.5, 215, 0.62, 41.8, ["Heavy rain", "0.62", "mm/min"], "rain", "Rain", 0, 1, 0.01],
    ["marigold", "Hyderabad", "ZWL004079 ZWL008208", 14, 41.7, "Clear", 22, 3, 300, 0, 0, ["Extreme heat", "41.7", "°C"], "temperature", "Heat", 2, 48, 0.1],
    ["indigo", "Bengaluru", "ZWL003467 ZWL004924", 23, 19.2, "Clear night", 61, 1.2, 20, 0, 0, null, "hour", "Time", 0, 23.75, 0.25],
    ["lotus", "Chennai", "ZWL005190 ZWL003387", 17, 25.8, "Windy", 55, 12.4, 285, 0, 0, ["High wind", "45", "km/h"], "wind", "Wind", 0, 20, 0.1],
    ["white", "Kolkata", "ZWL002918 ZWL009194", 9, 24.6, "Rain", 84, 3.8, 200, 0.12, 6.4, ["Rain starting", "0.12", "mm/min"], "rain", "Rain", 0, 1, 0.01],
    ["black", "Delhi", "ZWL009096 ZWL004800", 7, 14.8, "Humid haze", 91, 0.6, 90, 0, 0, null, "humidity", "Humidity", 20, 100, 1],
  ];
  return all.map(([theme, place, station, hour, temperature, label, humidity, wind, from, rain, today, alert, changes, name, min, max, step], i) => {
    const now = { hour, temperature, humidity, wind, from, rain, today };
    return `<li class="window sim ready" data-theme="${theme}" data-station="${station}" data-changes="${changes}" data-now='${JSON.stringify(now)}' style="--n:${i % 3}">
        <canvas></canvas>
        <div class="bar"><span>${place}</span><small><b class="state">Simulated</b> <span class="time">${hour % 12 || 12} ${hour < 12 ? "AM" : "PM"}</span><button class="undo" title="Back" aria-label="Back to how ${place} was" hidden><svg viewBox="0 0 24 24" aria-hidden="true"><path d="M4 12a8 8 0 1 0 2.6-5.9M4 4v4.5h4.5"/></svg></button></small></div>
        <div class="now">
          <div class="icon" aria-hidden="true"></div>
          <p class="temperature"><span>${temperature.toFixed(1)}</span><i>°</i></p>
          <p class="label">${label}</p>
        </div>
        <p class="alert${alert ? " on" : ""}"><b>${alert?.[0] ?? ""}</b><small><span>${alert?.[1] ?? ""}</span> <i>${alert?.[2] ?? ""}</i></small></p>
        <dl class="metrics">
          <div><dt>Humidity</dt><dd><span class="humidity">${humidity}</span><small>%</small></dd></div>
          <div><dt>Wind</dt><dd><span class="wind">${(wind * 3.6).toFixed(0)}</span><small>km/h</small></dd></div>
          <div><dt>Rain</dt><dd><span class="rain">${rain.toFixed(2)}</span><small>mm/min</small></dd><dd class="sub"><span class="today">${today.toFixed(1)}</span> mm today</dd></div>
        </dl>
        <label class="dial"><span>${name}</span><input type="range" min="${min}" max="${max}" step="${step}" value="${now[changes]}" aria-label="${name} in ${place}" style="--fill:${((now[changes] - min) / (max - min)).toFixed(3)}"></label>
      </li>`;
  }).join("\n      ");
}

function swatches() {
  const themes = ["Black", "White", "Monsoon", "Indigo", "Marigold", "Lotus"];
  const dots = themes.map((name) => `<button class="swatch" role="radio" data-theme="${name.toLowerCase()}" aria-checked="false" aria-label="${name}" title="${name}"></button>`);
  return `<div class="swatches" role="radiogroup" aria-label="Theme">${dots.join("")}</div>`;
}

/** Puts the values into the text. A name that nobody has filled in is a mistake. */
const fill = (text, values) =>
  text.replace(/\{\{(\w+)\}\}/g, (_, name) => {
    if (!(name in values)) throw new Error(`Nothing for {{${name}}}`);
    return values[name];
  });

/* ---- Files that pages load ---- */

await rm(out(""), { recursive: true, force: true });

/** Each script stands alone, so that a page loads one small file and no more. */
async function bundle(source, target) {
  const [, folder, name] = target.match(/^(.*)\/(.*)$/);
  const script = !name.endsWith(".css");
  await build({
    configFile: false, logLevel: "warn", root: here(""),
    build: {
      outDir: out(folder), emptyOutDir: false, target: "es2022", modulePreload: false,
      rolldownOptions: { input: here(source), output: { ...(script && { format: "iife" }), entryFileNames: name, assetFileNames: name } },
    },
  });
}
const made = {
  style: ["assets/style.css", "assets/style.css"],
  site: ["assets/site.js", "assets/site.js"],
  home: ["assets/home.ts", "assets/home.js"],
  features: ["assets/features.ts", "assets/features.js"],
  puzzleStyle: ["puzzle/puzzle.css", "puzzle/puzzle.css"],
  puzzle: ["puzzle/puzzle.js", "puzzle/puzzle.js"],
};
const copied = {
  icon: ["assets/icon.svg", "assets/icon.svg"],
  touchIcon: ["assets/icon-180.png", "assets/icon-180.png"],
};
await Promise.all([
  ...Object.values(made).map(([source, target]) => bundle(source, target)),
  ...Object.values(copied).map(([source, target]) => cp(here(source), out(target))),
  write("assets/stations.js", `/*\n${(await read("../docs/weather-union-rs-license.txt")).trim()}\n*/\nvar stations = ${JSON.stringify(list.join("\n"))};\n`),
]);

/** Every address changes whenever its file does, so that browsers can keep the file for good. */
const address = {};
for (const [name, [, target]] of Object.entries({ ...made, ...copied, stations: ["", "assets/stations.js"] })) {
  address[name] = `${target}?${createHash("sha256").update(await readFile(out(target))).digest("hex").slice(0, 8)}`;
}

/* ---- Pages ---- */

const shell = await read("shell.html");
const menu = [["features", "Features"], ["lite", "Lite"], ["start", "Get started"], ["puzzle", "Puzzle"]];

/** Tells search engines in their own words what this is. */
const about = JSON.stringify({
  "@context": "https://schema.org",
  "@graph": [
    { "@type": "WebSite", name: "Subdio", url: website },
    {
      "@type": "SoftwareApplication", name: "Subdio", url: website, applicationCategory: "WeatherApplication", operatingSystem: "Windows 10, Windows 11",
      description: "A quiet weather app for Windows with live readings from ground stations across India.",
      downloadUrl: facts.setup, sameAs: github, offers: { "@type": "Offer", price: "0", priceCurrency: "INR" },
    },
  ],
});

/** One page: the text from "source" inside the frame that all of them share. */
async function page(folder, source, title, description, { script, style } = {}) {
  const root = folder ? "../" : "./", dynamic = source.endsWith(".php");
  let text = await read(source), before = "";
  if (dynamic) [before, text] = text.split("{{page}}\n");
  const links = menu.map(([to, name]) => `<a href="${root}${to}/"${to === folder ? ' aria-current="page"' : ""}>${name}</a>`).join("\n      ");
  const head = [
    `<link rel="stylesheet" href="${root}${address.style}">`,
    style && `<link rel="stylesheet" href="${root}${address[style]}">`,
    `<link rel="icon" href="${root}${address.icon}" type="image/svg+xml">`,
    `<link rel="apple-touch-icon" href="${root}${address.touchIcon}">`,
    !folder && `<script type="application/ld+json">${about}</script>`,
    script && `<script src="${root}${address[script]}" defer></script>`,
    /* Gets the next page as soon as somebody reaches for its link. Not the puzzle: it would deal a new one. */
    !dynamic && `<script type="speculationrules">{"prefetch":[{"where":{"and":[{"href_matches":"/*"},{"not":{"href_matches":"*puzzle/*"}}]},"eagerness":"moderate"}]}</script>`,
  ].filter(Boolean).join("\n  ");
  const values = { ...facts, canonical: website + (folder && `${folder}/`), root, title, description, links, head, icon: root + address.icon, site: root + address.site, stations: root + address.stations, name: folder || "home" };
  /* The first page has its swatches next to the picture of the app. */
  values.themes = folder ? facts.swatches : "";
  const main = fill(text, values).trimEnd().replace(/\n(?=.)/g, "\n    ");
  await write(`${folder ? `${folder}/` : ""}index.${dynamic ? "php" : "html"}`, before + fill(shell, { ...values, main }));
}

await Promise.all([
  page("", "pages/home.html", "Subdio, a quiet weather app for Windows",
    "Live weather from ground stations across India, over a sky that moves with the real rain and wind. Free, small and private.", { script: "home" }),
  page("features", "pages/features.html", "What Subdio can do",
    `Live readings in ${facts.places} places, a search that forgives typos, the last 24 hours, alerts, six themes and a moving sky.`, { script: "features" }),
  page("lite", "pages/lite.html", "Subdio Lite, for old and slow PCs",
    "The same weather in 1.3 MB of memory. One small file, made for Windows 2000 to 11."),
  page("start", "pages/start.html", "Get started with Subdio",
    "Install Subdio, get your free weather key and choose your place. With answers to common questions."),
  page("privacy", "pages/privacy.html", "Privacy | Subdio",
    "What Subdio and this website know about you, and who they talk to."),
  page("puzzle", "puzzle/index.php", "Solve the sky | Subdio",
    "Place twenty stars. The first person who solves a sky wins a free weather key for Subdio.", { script: "puzzle", style: "puzzleStyle" }),
]);

/* ---- Pages for when something goes wrong. Each is complete in itself, whatever else is missing. ---- */

const troubles = [
  [403, "This part is closed", "There is nothing to see in this folder."],
  [404, "There is nothing at this address", "The link may be old, or it has a typing mistake."],
  [500, "Something broke on this website", "It isn't your fault. Try again in a moment."],
  [503, "The website needs a short break", "Too many people may be here at once. Try again in a moment."],
];
const error = await read("pages/error.html");
const icon = `data:image/svg+xml,${encodeURIComponent((await read("assets/icon.svg")).trim())}`;
await Promise.all(troubles.map(([code, title, note]) => write(`${code}.html`, fill(error, { code, title, note, icon }))));

/* ---- Everything else goes along as it is ---- */

const addresses = ["", ...menu.map(([to]) => `${to}/`), "privacy/"];
await write("sitemap.xml", `<?xml version="1.0" encoding="UTF-8"?>\n<urlset xmlns="http://www.sitemaps.org/schemas/sitemap/0.9">\n${addresses.map((to) => `  <url><loc>${website}${to}</loc></url>\n`).join("")}</urlset>\n`);
await write("robots.txt", `User-agent: *\nDisallow: /weather.php\nDisallow: /puzzle/claim.php\n\nSitemap: ${website}sitemap.xml\n`);
await cp(here(".htaccess"), out(".htaccess"));
await cp(here("weather.php"), out("weather.php"));
for (const name of ["lib.php", "claim.php", "skies.php", "data/.htaccess"]) await cp(here(`puzzle/${name}`), out(`puzzle/${name}`));
await cp(here(existsSync(here("puzzle/config.php")) ? "puzzle/config.php" : "puzzle/config.example.php"), out("puzzle/config.php"));
