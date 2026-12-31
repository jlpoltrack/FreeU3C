// Draws web/power-on.svg and docs/images/power-on-*.svg from the settings page's picture of the controller.
// Run after changing web/pad.js or a power-on button: node tools/draw_power_on.mjs
import { readFileSync, writeFileSync } from "node:fs";
import vm from "node:vm";

const file = (path) => new URL(`../${path}`, import.meta.url);
const INK = "#16181d";
const COLOR = { device: "#6fe3b4", mode: "#ffb27a", go: "#ffd21f", other: "#ff9fc0" };

// Just enough of a page for web/pad.js to build its drawing in.
class Node {
  constructor(tag) { Object.assign(this, { tag, attrs: {}, children: [] }); }
  setAttribute(k, v) { this.attrs[k] = v; }
  append(...c) { this.children.push(...c); }
  get name() { return this.attrs["aria-label"]; }
}
const root = new Node("g");
const page = vm.createContext({ document: { createElementNS: (_, tag) => new Node(tag), getElementById: () => root } });
vm.runInContext(["profile", "pad"].map((f) => readFileSync(file(`web/${f}.js`), "utf8")).join("\n"), page);

// The controller with some buttons coloured: { X: "mode" }.
function draw(node, held) {
  if (typeof node === "string") return node;
  if (node.tag === "title" || node.attrs.class === "mark") return "";
  const attrs = Object.entries(node.attrs).filter(([k]) => !["role", "tabindex", "aria-label"].includes(k));
  if (node.name in held) attrs.push(["style", `--cap:${COLOR[held[node.name]]};--label:${INK}`]);
  return `<${node.tag}${attrs.map(([k, v]) => ` ${k}="${v}"`).join("")}>${node.children.map((c) => draw(c, held)).join("")}</${node.tag}>\n`;
}
const controller = (held, x, y, scale) => `<g class="pad" transform="translate(${x} ${y}) scale(${scale})">${root.children.map((c) => draw(c, held)).join("")}</g>\n`;

const text = (x, y, s, cls = "") => `<text x="${x}" y="${y}" class="${cls}">${s}</text>\n`;
const chip = (x, y, label, kind) => `<circle cx="${x}" cy="${y}" r="17" fill="${COLOR[kind]}"/>${text(x, y + 6, label, "chip")}`;
const STYLE = `text{font:500 18px system-ui,-apple-system,"Segoe UI",Roboto,sans-serif;fill:#fff}
.h{font-size:22px;font-weight:700}.soft{fill:#dbe3ff;font-size:16px}.b{font-weight:700}.chip{font-weight:700;fill:${INK};text-anchor:middle}.mid{text-anchor:middle}
.pad text{font:650 13px system-ui,-apple-system,"Segoe UI",Roboto,sans-serif;fill:var(--label,#fff);text-anchor:middle}.pad .note{font-size:11px;font-weight:500}
.cap{fill:var(--cap,#2a2d35)}.heart{fill:var(--label,#fff)}.gate{fill:#c3c8d2}.hole{fill:#16181d}.dish{fill:#dfe2e8;stroke:#c3c8d2;stroke-width:1.5}`;

function save(path, width, height, title, body) {
  writeFileSync(file(path),
    `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 ${width} ${height}" width="${width}" height="${height}" role="img">\n<title>${title}</title>\n` +
    `<style>${STYLE}</style>\n<rect width="${width}" height="${height}" rx="20" fill="#2350d8"/>\n${body}</svg>\n`);
}

const DEVICES = [["▲", "Device 1"], ["▶", "Device 2"], ["▼", "Device 3"], ["◀", "Device 4"]];
const MODES = [["X", "Xbox Elite", "with back paddles", [2, 3]], ["A", "DualShock 4", "motion", [4]],
  ["B", "Generic", "every button separate", [1]], ["Y", "Switch Pro", "motion", [3]]];

const everything = { Up: "device", Right: "device", Down: "device", Left: "device", A: "mode", B: "mode", X: "mode", Y: "mode", Home: "go", R1: "mode" };
save("web/power-on.svg", 1100, 560, "Hold a D-pad direction to choose a device and a face button to choose a mode, then press Home",
  controller(everything, 230, 40, 1) +
  text(36, 180, "Which device?", "h") + text(36, 206, "Hold a D-pad direction", "soft") +
  DEVICES.map(([key, name], i) => chip(53, 246 + 48 * i, key, "device") + text(84, 252 + 48 * i, name, "b")).join("") +
  text(852, 180, "Which mode?", "h") + text(852, 206, "Hold a face button", "soft") +
  MODES.map(([key, name, note], i) => chip(869, 250 + 58 * i, key, "mode") + text(900, 248 + 58 * i, name, "b") + text(900, 269 + 58 * i, note, "soft")).join("") +
  text(852, 488, "Hold R1 with X for plain Xbox", "soft") +
  text(550, 40, "Then press Home", "h mid") + `<path d="M550 52V146" stroke="${COLOR.go}" stroke-width="3"/>\n` +
  text(550, 532, "Hold one, both or neither. What you don’t choose stays as it was last time.", "mid"));

const EXAMPLES = [
  ["Home", "Same device and mode as last time", { Home: "go" }],
  ["X + Home", "Last device, now as an Xbox Elite pad", { X: "mode", Home: "go" }],
  ["▶ + Home", "Device 2, in the mode it used last", { Right: "device", Home: "go" }],
  ["▲ + B + Home", "Device 1, generic mode", { Up: "device", B: "mode", Home: "go" }],
  ["R1 + X + Home", "Last device, plain Xbox", { R1: "mode", X: "mode", Home: "go" }],
  ["L1 + R1, then plug in USB", "Bootloader, for updates and rescue", { L1: "other", R1: "other" }]];
save("docs/images/power-on-examples.svg", 1100, 700, "Six examples of buttons to hold at power-on",
  EXAMPLES.map(([keys, does, held], i) => {
    const x = 20 + 360 * (i % 3), y = 20 + 335 * Math.floor(i / 3);
    return `<rect x="${x}" y="${y}" width="340" height="325" rx="14" fill="#0003"/>\n` + controller(held, x + 10, y + 5, 0.5) +
      text(x + 170, y + 268, keys, "h mid") + text(x + 170, y + 297, does, "soft mid");
  }).join(""));

const lights = (x, y, on, color) => [1, 2, 3, 4].map((n) => `<circle cx="${x + 34 * n}" cy="${y}" r="11" ${on.includes(n) ? `fill="${color}"` : 'fill="#0004" stroke="#fff6"'}/>` +
  (on.includes(n) ? text(x + 34 * n, y + 5, n, "chip").replace("class=", 'style="font-size:14px" class=') : "")).join("\n") + "\n";
save("docs/images/power-on-lights.svg", 1100, 380, "Player lights at power-on: the device number blinks, then the mode shows",
  text(36, 52, "First: the device blinks", "h") + text(36, 78, "For 1.5 seconds, only if you held a D-pad direction", "soft") +
  DEVICES.map(([key, name], i) => chip(53, 124 + 50 * i, key, "device") + text(84, 130 + 50 * i, name, "b") + lights(200, 124 + 50 * i, [i + 1], COLOR.device)).join("") +
  text(590, 52, "Then: the mode", "h") + text(590, 78, "Until the computer or console sets its own lights", "soft") +
  [...MODES, ["X", "Plain Xbox, with R1", "", [2]]].map(([key, name, , on], i) => chip(607, 124 + 50 * i, key, "mode") + text(638, 130 + 50 * i, name, "b") + lights(820, 124 + 50 * i, on, COLOR.mode)).join(""));
