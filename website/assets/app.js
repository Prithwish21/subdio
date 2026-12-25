/* The puzzle on the page. It only knows the rules, never the solution: claim.php
   decides who has solved it. */

const SIZE = 10, EMPTY = 0, OUT = 1, STAR = 2;
const $ = (id) => document.getElementById(id);
const board = $("board"), { sky, areas, age, open } = board.dataset;

/* ---- Colours, like the app: the button swaps light and dark, the dots pick a theme ---- */

const LIGHT = ["white", "marigold", "lotus"];
const root = document.documentElement;
const swatches = [...$("themes").children];

function theme() {
  return root.dataset.theme ?? (matchMedia("(prefers-color-scheme: light)").matches ? "white" : "black");
}

function show_theme() {
  for (const s of swatches) s.setAttribute("aria-checked", s.dataset.theme === theme());
}

function set_theme(name) {
  const change = () => { root.dataset.theme = name; show_theme(); };
  document.startViewTransition ? document.startViewTransition(change) : change();
  document.cookie = `theme=${name}; path=/; max-age=31536000; samesite=lax`;
}

$("theme").addEventListener("click", () => set_theme(LIGHT.includes(theme()) ? "black" : "white"));
for (const s of swatches) s.addEventListener("click", () => set_theme(s.dataset.theme));
show_theme();

/* ---- The board ---- */

if (areas) {
  const cells = new Uint8Array(SIZE * SIZE), buttons = [], history = [];
  const row = (c) => Math.floor(c / SIZE), column = (c) => c % SIZE;
  const touch = (a, b) => a !== b && Math.abs(row(a) - row(b)) < 2 && Math.abs(column(a) - column(b)) < 2;
  const shades = shade_areas();
  let solved = false, taken = 0;

  /* Neighbouring areas get different shades, so that shapes are easier to see. */
  function shade_areas() {
    const shade = {}, steps = [0, 0.05, 0.1, 0.025, 0.075];
    for (const letter of [...new Set(areas)]) {
      const near = new Set();
      for (let c = 0; c < areas.length; c++) {
        if (areas[c] !== letter) continue;
        if (column(c)) near.add(shade[areas[c - 1]]);
        if (column(c) < SIZE - 1) near.add(shade[areas[c + 1]]);
        near.add(shade[areas[c - SIZE]]).add(shade[areas[c + SIZE]]);
      }
      shade[letter] = steps.find((s) => !near.has(s)) ?? 0;
    }
    return shade;
  }

  function svg(name, attributes) {
    const element = document.createElementNS("http://www.w3.org/2000/svg", name);
    for (const [key, value] of Object.entries(attributes)) element.setAttribute(key, value);
    return element;
  }

  const lines = svg("svg", { viewBox: `0 0 ${SIZE} ${SIZE}`, "aria-hidden": "true" });

  function build() {
    let thin = "", thick = `M0 0H${SIZE}V${SIZE}H0Z`;
    board.textContent = "";
    for (let y = 0; y < SIZE; y++) {
      const line = board.appendChild(document.createElement("div"));
      line.className = "row";
      line.setAttribute("role", "row");
      for (let x = 0; x < SIZE; x++) {
        const c = y * SIZE + x, button = line.appendChild(document.createElement("button"));
        button.className = "cell";
        button.type = "button";
        button.tabIndex = c ? -1 : 0;
        button.setAttribute("role", "gridcell");
        button.style.setProperty("--shade", shades[areas[c]]);
        buttons.push(button);
        if (x) areas[c - 1] === areas[c] ? thin += `M${x} ${y}v1` : thick += `M${x} ${y}v1`;
        if (y) areas[c - SIZE] === areas[c] ? thin += `M${x} ${y}h1` : thick += `M${x} ${y}h1`;
      }
    }
    lines.append(svg("path", { class: "thin", d: thin }), svg("path", { class: "thick", d: thick }));
    board.append(lines);
  }

  /* Which stars break a rule, and what to say about it. */
  function check() {
    const stars = [], bad = new Set(), groups = {};
    cells.forEach((value, c) => value === STAR && stars.push(c));
    let trouble = "";
    for (const c of stars) {
      for (const group of [`row ${row(c) + 1}`, `column ${column(c) + 1}`, `area ${areas[c]}`]) (groups[group] ??= []).push(c);
      if (stars.some((other) => touch(c, other))) bad.add(c), trouble = "Stars can't touch";
    }
    for (const [name, members] of Object.entries(groups)) {
      if (members.length < 3) continue;
      members.forEach((c) => bad.add(c));
      trouble ||= `Too many stars in ${name.startsWith("area") ? "one area" : name}`;
    }
    const done = Object.entries(groups).filter(([name, members]) => name.startsWith("area") && members.length === 2).length;
    return { stars, bad, trouble, done };
  }

  function render() {
    const { stars, bad, trouble, done } = check();
    cells.forEach((value, c) => {
      const button = buttons[c];
      button.classList.toggle("star", value === STAR);
      button.classList.toggle("out", value === OUT);
      button.classList.toggle("bad", bad.has(c));
      button.setAttribute("aria-label", `Row ${row(c) + 1}, column ${column(c) + 1}, area ${areas[c].toUpperCase()}, ${["empty", "ruled out", "star"][value]}`);
    });
    $("count").textContent = stars.length;
    $("done").textContent = done;
    $("undo").disabled = !history.length;
    $("clear").disabled = !cells.some(Boolean);
    say(trouble);
    if (stars.length === 20 && !bad.size) finish(stars);
    save();
  }

  function save() {
    try { localStorage.setItem("sky", `${sky} ${cells.join("")} ${taken}`); } catch { /* Private windows may refuse. */ }
  }

  function say(bold, plain = "", action) {
    const pill = $("alert"), extra = pill.children[1];
    pill.hidden = !bold;
    pill.children[0].textContent = bold;
    extra.replaceChildren(plain);
    if (!action) return;
    const button = extra.appendChild(document.createElement("button"));
    button.textContent = "Try again";
    button.addEventListener("click", action);
  }

  function remember() {
    history.push(cells.slice());
    if (history.length > 300) history.shift();
  }

  function undo() {
    if (solved || !history.length) return;
    cells.set(history.pop());
    render();
  }

  /* ---- Mouse, touch and keyboard ---- */

  let drag = null;
  const cell_at = (x, y) => buttons.indexOf(document.elementFromPoint(x, y)?.closest(".cell"));

  function set(c, value) {
    remember();
    cells[c] = value;
    render();
  }

  const turn = (c) => set(c, (cells[c] + 1) % 3);

  board.addEventListener("pointerdown", (event) => {
    const c = buttons.indexOf(event.target.closest(".cell"));
    if (c < 0 || solved || event.pointerType !== "mouse") return;
    if (event.button === 2) return set(c, cells[c] === STAR ? EMPTY : STAR);
    if (event.button) return;
    drag = { from: c, was: cells[c], moved: false, x: event.clientX, y: event.clientY };
    turn(c);
  });
  addEventListener("pointermove", (event) => {
    if (!drag || solved) return;
    /* A quick mouse jumps over cells, so walk along the way it took. */
    const far = Math.hypot(event.clientX - drag.x, event.clientY - drag.y), steps = Math.ceil(far / 8);
    for (let i = 1; i <= steps; i++) drag_over(cell_at(drag.x + (event.clientX - drag.x) * i / steps, drag.y + (event.clientY - drag.y) * i / steps));
    drag.x = event.clientX, drag.y = event.clientY;
  });

  /* Dragging from an empty cell rules cells out, from a ruled-out one it clears them. */
  function drag_over(c) {
    if (c < 0 || drag.was === STAR || (c === drag.from && !drag.moved)) return;
    const value = drag.was === EMPTY ? OUT : EMPTY, before = cells.join();
    if (!drag.moved) cells[drag.from] = value;
    if (cells[c] !== STAR) cells[c] = value;
    drag.moved = true;
    if (cells.join() !== before) render();
  }
  addEventListener("pointerup", () => { drag = null; });
  addEventListener("pointercancel", () => { drag = null; });
  board.addEventListener("contextmenu", (event) => event.preventDefault());
  /* On a touch screen a press may be the start of scrolling, so wait for the tap. */
  board.addEventListener("click", (event) => {
    const c = buttons.indexOf(event.target.closest(".cell"));
    if (c >= 0 && !solved && event.pointerType && event.pointerType !== "mouse") turn(c);
  });

  board.addEventListener("keydown", (event) => {
    const c = buttons.indexOf(event.target), step = { ArrowLeft: -1, ArrowRight: 1, ArrowUp: -SIZE, ArrowDown: SIZE }[event.key];
    if (c < 0 || event.ctrlKey || event.metaKey || event.altKey) return;
    if (step) {
      event.preventDefault();
      const to = c + step;
      if (to < 0 || to >= cells.length || (Math.abs(step) === 1 && row(to) !== row(c))) return;
      buttons[c].tabIndex = -1;
      buttons[to].tabIndex = 0;
      buttons[to].focus();
      return;
    }
    if (solved) return;
    const key = event.key.toLowerCase();
    if (key === " " || key === "enter") event.preventDefault(), turn(c);
    if (key === "s") set(c, cells[c] === STAR ? EMPTY : STAR);
    if (key === "x") set(c, cells[c] === OUT ? EMPTY : OUT);
  });
  addEventListener("keydown", (event) => {
    if ((event.ctrlKey || event.metaKey) && event.key.toLowerCase() === "z") event.preventDefault(), undo();
  });

  $("undo").addEventListener("click", undo);
  $("clear").addEventListener("click", () => { remember(); cells.fill(EMPTY); render(); });
  $("new").addEventListener("click", (event) => {
    const link = event.currentTarget;
    if (solved || !cells.some(Boolean) || link.dataset.sure) return;
    event.preventDefault();
    link.dataset.sure = 1;
    link.textContent = "Leave this one?";
    setTimeout(() => { delete link.dataset.sure; link.textContent = "New sky"; }, 3000);
  });

  /* ---- Time ---- */

  const seconds = () => Math.floor(Number(age) + performance.now() / 1000);

  function show_time() {
    const s = solved ? taken : seconds(), two = (n) => String(n).padStart(2, "0"), hours = Math.floor(s / 3600);
    $("time").textContent = (hours ? `${hours}:${two(Math.floor(s / 60) % 60)}` : Math.floor(s / 60)) + `:${two(s % 60)}`;
  }

  /* ---- Solved ---- */

  /* The shortest set of lines that joins all stars, like a constellation. */
  function constellation(stars) {
    const joined = [stars[0]], rest = stars.slice(1), links = [];
    while (rest.length) {
      let best = [Infinity];
      for (const a of joined) for (const b of rest) {
        const far = Math.hypot(row(a) - row(b), column(a) - column(b));
        if (far < best[0]) best = [far, a, b];
      }
      links.push(best.slice(1));
      joined.push(best[2]);
      rest.splice(rest.indexOf(best[2]), 1);
    }
    return links;
  }

  function finish(stars) {
    solved = true, taken ||= seconds();
    constellation(stars).forEach(([a, b], i) => {
      const line = svg("path", { class: "link", pathLength: 1, d: `M${column(a) + 0.5} ${row(a) + 0.5}L${column(b) + 0.5} ${row(b) + 0.5}` });
      line.style.setProperty("--i", i);
      lines.append(line);
    });
    board.classList.add("solved");
    show_time();
    if ($("prize").hidden) $("title").textContent = "You solved it";
    if (open === "1" && $("prize").hidden) claim(stars);
  }

  async function claim(stars) {
    say("Asking for the key");
    let answer;
    try {
      const reply = await fetch("claim.php", { method: "POST", body: new URLSearchParams({ stars: stars.join() }) });
      answer = await reply.json();
    } catch {
      return say("No answer from the server", "", () => claim(stars));
    }
    say("");
    const note = $("note");
    if (answer.result === "won") {
      $("title").textContent = "You solved it, and the key is yours";
      $("key").textContent = answer.key;
      $("prize").hidden = false;
      $("left").textContent = Math.max(0, Number($("left").textContent) - 1);
      note.hidden = true;
    } else if (answer.result === "gone") {
      $("title").textContent = "You solved it, but the key was already gone";
      $("left").textContent = 0;
    } else {
      /* The cookie is gone or belongs to another puzzle, for example from a second window. */
      say("This sky is no longer yours", "Start a new one");
    }
  }

  $("copy").addEventListener("click", async () => {
    try {
      await navigator.clipboard.writeText($("key").textContent);
    } catch {
      /* Without https there is only the old way. */
      getSelection().selectAllChildren($("key"));
      document.execCommand("copy");
    }
    $("copy").textContent = "Copied";
    setTimeout(() => { $("copy").textContent = "Copy"; }, 2000);
  });

  build();
  try {
    const [saved, state, time] = (localStorage.getItem("sky") ?? "").split(" ");
    if (saved === sky && /^[012]{100}$/.test(state)) cells.set([...state].map(Number)), taken = Number(time) || 0;
  } catch { /* Nothing saved. */ }
  render();
  show_time();
  setInterval(show_time, 1000);
}
