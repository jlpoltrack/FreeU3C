// The picture of the controller. pad.show() lights it, pad.onpick is called with the index of a clicked button.
const svg = (tag, attrs = {}, ...children) => {
  const e = document.createElementNS("http://www.w3.org/2000/svg", tag);
  for (const [k, v] of Object.entries(attrs)) e.setAttribute(k, v);
  e.append(...children);
  return e;
};

const download = (text, name, type) => {
  const url = URL.createObjectURL(new Blob([text], { type }));
  Object.assign(document.createElement("a"), { href: url, download: name }).click();
  setTimeout(() => URL.revokeObjectURL(url), 1000);
};

const pad = (() => {
  const NAMES = [...Profile.BUTTONS, "Star", "Pair"]; // the firmware's bit order
  const LABEL = { Minus: "−", Plus: "+", Home: "", Square: "■", Star: "★", Pair: "", Up: "▲", Down: "▼", Left: "◀", Right: "▶", L3: "", R3: "" };
  // Proportions of the front view in 8BitDo's manual. Triggers, bumpers and back paddles are moved outside the body.
  const BODY = "M320 84 H229 C192 95 144 106 116 119 C92 148 84 178 76 214 C70 250 63 288 58 322 C52 368 54 396 68 413 C79 427 94 436 107 441 Q110 442 114 440 " +
               "C146 418 166 380 187 351 C198 336 208 333 236 332 H404 C432 333 442 336 453 351 C474 380 494 418 526 440 Q530 442 533 441 " +
               "C546 436 561 427 572 413 C586 396 588 368 582 322 C577 288 570 250 564 214 C556 178 548 148 524 119 C496 106 448 95 411 84 Z";
  const HEART = [[1, 0], [3, 0], [0, 1], [2, 1], [4, 1], [1, 2], [3, 2], [2, 3]].map(([x, y]) => `M${4 * x - 10} ${4 * y - 8} h4 v4 h-4 Z`).join(" ");
  // Drawn for the left side around 0, 0; the right side is mirrored.
  const TRIGGER = "M-36 22 C-38 -2 -28 -22 -2 -24 H20 Q34 -24 34 -10 V14 Q34 22 26 22 Z";
  const BUMPER = "M-56 21 C-58 2 -36 -8 -14 -14 C10 -21 40 -21 53 -16 C60 -13 58 -5 51 -3 C22 3 -20 8 -56 21 Z";
  const PADDLE = "M35 -33 Q35 -43 23 -43 H3 C-18 -43 -35 -9 -35 15 C-35 33 -29 43 -22 43 C-9 43 -9 9 9 4 C22 1 35 2 35 -7 Z";
  // Name: centre, then radius, or half width, half height and corner radius, or a path with where its label and mark go.
  const KEYS = {
    L2: [150, 40, TRIGGER, [2, 4], [28, -18]], R2: [490, 40, TRIGGER, [2, 4], [28, -18], true], L4: [212, 50, 20, 12, 7], R4: [428, 50, 20, 12, 7],
    L1: [172, 86, BUMPER, [6, -9], [50, -14]], R1: [468, 86, BUMPER, [6, -9], [50, -14], true],
    PL: [252, 392, PADDLE, [4, -14], [31, -39]], PR: [388, 392, PADDLE, [4, -14], [31, -39], true], Pair: [284, 75, 12, 5, 5],
    A: [502, 179, 18], B: [465, 215, 18], X: [465, 142, 18], Y: [429, 179, 18], Minus: [253, 135, 13], Plus: [387, 135, 13], Home: [320, 135, 21],
    Square: [285, 173, 13], Star: [355, 173, 13], Up: [249, 234, 14, 14, 5], Down: [249, 288, 14, 14, 5], Left: [222, 261, 14, 14, 5], Right: [276, 261, 14, 14, 5] };
  const STICKS = { L3: [175, 179], R3: [391, 261] };
  const root = document.getElementById("pad");
  const keys = [];
  const caps = [];
  const view = { onpick: null, show, mark, enable };

  // One stop for the Tab key; the arrow keys go on from there. None without a controller.
  function stop(at) { for (const { g } of keys) g.setAttribute("tabindex", g === at ? 0 : -1); }
  function enable(on) { stop(on ? keys[0].g : null); }

  function key(name, [x, y, w, h, rx, mirrored]) {
    const i = NAMES.indexOf(name);
    const side = mirrored ? -1 : 1;
    const path = typeof w === "string";
    const shape = path ? svg("path", { class: "cap", d: w, transform: `translate(${x} ${y}) scale(${side} 1)` })
      : h ? svg("rect", { class: "cap", x: x - w, y: y - h, width: 2 * w, height: 2 * h, rx }) : svg("circle", { class: "cap", cx: x, cy: y, r: w });
    const [labelX, labelY] = path ? h : [0, 0];
    const [markX, markY] = path ? rx : h ? [w - 2, 2 - h] : [w * 0.72, -w * 0.72];
    const g = svg("g", { class: "key", role: "button", tabindex: -1, "aria-label": name }, svg("title", {}, name), shape,
      svg("text", { x: x + side * labelX, y: y + labelY + 4.5 }, LABEL[name] ?? name));
    if (name === "Home") g.append(svg("path", { class: "heart", d: HEART, transform: `translate(${x} ${y})` }));
    g.append(svg("circle", { class: "mark", cx: x + side * markX, cy: y + markY, r: 5.5 }));
    g.onclick = () => view.onpick?.(i);
    g.onkeydown = (e) => {
      const step = { ArrowRight: 1, ArrowDown: 1, ArrowLeft: -1, ArrowUp: -1 }[e.key];
      if (e.key === "Enter" || e.key === " ") view.onpick?.(i, true);
      else if (step) keys[(keys.findIndex((k) => k.g === g) + step + keys.length) % keys.length].g.focus();
      else return;
      e.preventDefault();
    };
    g.onfocus = () => stop(g);
    keys.push({ i, g });
    return g;
  }

  function stick(name) {
    const [x, y] = STICKS[name];
    const cap = key(name, [x, y, 24]);
    cap.append(svg("circle", { cx: x, cy: y, r: 17, fill: "none", stroke: "#fff3", "stroke-width": 2, "pointer-events": "none" }));
    caps.push(cap);
    return svg("g", {}, svg("circle", { class: "gate", cx: x, cy: y, r: 41 }), svg("circle", { class: "hole", cx: x, cy: y, r: 34 }), cap);
  }

  // pressed and sent: button masks; sticks: left X, left Y, right X, right Y, each -1 to 1.
  function show({ pressed = 0, sent = pressed, sticks = [0, 0, 0, 0] } = {}) {
    for (const { i, g } of keys) {
      g.toggleAttribute("data-pressed", ((pressed >>> i) & 1) === 1);
      g.toggleAttribute("data-sent", ((sent >>> i) & 1) === 1 && !((pressed >>> i) & 1));
    }
    caps.forEach((cap, k) => cap.setAttribute("transform", `translate(${10 * sticks[2 * k]} ${10 * sticks[2 * k + 1]})`));
  }

  // changed: button -> { kind, turbo, text }. The colour shows the kind; the dot says that turbo is on as well.
  function mark(chosen, changed) {
    for (const { i, g } of keys) {
      const c = changed.get(i);
      const label = c ? `${NAMES[i]}: ${c.text}` : NAMES[i];
      g.setAttribute("class", `key${i === chosen ? " chosen" : ""}${c ? ` changed k-${c.kind}` : ""}${c?.turbo ? " turbo" : ""}${c?.layer ? " layer" : ""}`);
      g.setAttribute("aria-label", label);
      g.querySelector("title").textContent = label;
      g.setAttribute("aria-pressed", i === chosen);
    }
  }

  const stops = (...list) => list.map(([offset, color]) => svg("stop", { offset, "stop-color": color }));
  root.append(
    svg("defs", {}, svg("linearGradient", { id: "shell", x1: 0, y1: 0, x2: 0, y2: 1 }, ...stops([0, "#ffffff"], [0.55, "#eceef2"], [1, "#c9cdd6"]))),
    svg("path", { d: BODY, fill: "#0003", transform: "translate(0 10)" }), svg("path", { d: BODY, fill: "url(#shell)" }),
    svg("circle", { class: "dish", cx: 249, cy: 261, r: 52 }), svg("circle", { class: "gate", cx: 320, cy: 135, r: 24 }),
    svg("circle", { cx: 320, cy: 173, r: 2.5, fill: "#8d93a0" }), svg("rect", { x: 234, y: 246, width: 30, height: 30, fill: "#2a2d35" }),
    svg("text", { class: "note", x: 284, y: 64 }, "Pair"),
    ...Object.keys(STICKS).map(stick), ...Object.entries(KEYS).map(([name, at]) => key(name, at)));
  return Object.assign(view, { NAMES });
})();
