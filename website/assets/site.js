/* Runs before anything is shown, so that every page appears in the right colours at once. */

const PAPER = { black: "#000000", white: "#ffffff", monsoon: "#12303a", indigo: "#20205a", marigold: "#f6b11f", lotus: "#f6ccd6" };
const LIGHT = ["white", "marigold", "lotus"];
const root = document.documentElement;
const light = matchMedia("(prefers-color-scheme: light)");
const swatches = () => [...document.querySelectorAll(".swatch")];

/* Private windows may refuse to remember anything. */
function remembered() {
  try { return localStorage.getItem("theme"); } catch { return null; }
}
let chosen = remembered();

function paint() {
  const theme = chosen in PAPER ? chosen : light.matches ? "white" : "black";
  root.dataset.theme = theme;
  document.querySelector("meta[name=theme-color]").content = PAPER[theme];
  for (const swatch of swatches()) {
    const on = swatch.dataset.theme === theme;
    swatch.setAttribute("aria-checked", on);
    swatch.tabIndex = on ? 0 : -1;
  }
  paint_tab();
  dispatchEvent(new Event("theme"));
}

/* The icon in the browser's tab is a copy of the logo in the colours it has now. */
function paint_tab() {
  const logo = document.querySelector(".logo"), link = document.querySelector("link[rel=icon]");
  if (!logo || !link) return;
  const copy = logo.cloneNode(true);
  copy.setAttribute("xmlns", "http://www.w3.org/2000/svg");
  const parts = copy.querySelectorAll("[class]");
  logo.querySelectorAll("[class]").forEach((part, i) => parts[i].setAttribute("fill", getComputedStyle(part).fill));
  link.href = `data:image/svg+xml,${encodeURIComponent(copy.outerHTML)}`;
}

function choose(theme) {
  chosen = theme;
  try { localStorage.setItem("theme", theme); } catch { /* Then only this page has it. */ }
  if (!document.startViewTransition) return paint();
  /* Choosing again before it has ended cuts it short, which is fine. */
  document.startViewTransition(paint).ready.catch(() => {});
}

paint();
light.addEventListener("change", paint);
/* Back to a page that was left open in the background, perhaps with another theme. */
addEventListener("pageshow", (event) => {
  if (event.persisted) chosen = remembered(), paint();
});

/* For its first hour the website let browsers keep pages for a month. Whoever still has such
   an old copy gets the current page instead. This looks only once and only into the cache. */
async function replace_old_pages() {
  try {
    if (localStorage.getItem("pages") === "current") return;
    const start = document.querySelector(".brand").href;
    for (const folder of ["", "features/", "lite/", "start/", "privacy/"]) for (const end of ["", "?i=1"]) {
      const page = new URL(folder + end, start);
      const old = await fetch(page, { cache: "only-if-cached", mode: "same-origin" }).catch(() => null);
      if (old?.headers.get("cache-control")?.includes("max-age=2592000")) await fetch(page, { cache: "reload" });
    }
    localStorage.setItem("pages", "current");
  } catch { /* The next page tries again. */ }
}

addEventListener("DOMContentLoaded", () => {
  paint();
  if (location.protocol !== "file:") replace_old_pages();
  document.getElementById("theme").addEventListener("click", () => choose(LIGHT.includes(root.dataset.theme) ? "black" : "white"));
  for (const swatch of swatches()) {
    swatch.addEventListener("click", () => choose(swatch.dataset.theme));
    swatch.addEventListener("keydown", (event) => {
      const step = { ArrowRight: 1, ArrowDown: 1, ArrowLeft: -1, ArrowUp: -1 }[event.key];
      if (!step) return;
      event.preventDefault();
      const group = [...swatch.parentNode.children], next = group.at((group.indexOf(swatch) + step) % group.length);
      choose(next.dataset.theme);
      next.focus();
    });
  }

  const share = document.getElementById("share");
  if (share && (navigator.share || navigator.clipboard)) {
    const link = new URL(share.dataset.link, location.href.split("?")[0]).href, label = share.textContent;
    share.hidden = false;
    share.addEventListener("click", async () => {
      try {
        if (navigator.share) return await navigator.share({ title: "Subdio", text: "A quiet weather app for Windows", url: link });
        await navigator.clipboard.writeText(link);
        share.textContent = "Link copied";
        setTimeout(() => { share.textContent = label; }, 2000);
      } catch { /* Closed without sending it. */ }
    });
  }

  /* Opened from a folder instead of a website, where "features/" doesn't lead to its page. */
  if (location.protocol === "file:") {
    for (const link of document.links) {
      if (link.protocol !== "file:" || !link.pathname.endsWith("/")) continue;
      if (link.pathname.endsWith("/puzzle/")) {
        link.addEventListener("click", (event) => { event.preventDefault(); alert("The puzzle works once the website is online."); });
      } else link.pathname += "index.html";
    }
  }
});
