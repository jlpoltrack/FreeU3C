// The settings page: index.html. Layouts and transfers are in settings.js, profile.js and live.js; the picture is in pad.js.
const $ = (id) => document.getElementById(id);
const make = (tag, props = {}, ...children) => {
  const e = Object.assign(document.createElement(tag), props);
  e.append(...children);
  return e;
};
// The connection: "off", "reading", "on" or "lost". The page shows no values unless it is "on".
let link = "off";
let message = null; // { text, bad, detail }: shown in the bar in place of what drawBar would say
let fading = 0;
// One line. Errors stay until the next message, and so does "Sending…" and the like. The rest vanishes.
function say(text, bad = false, detail = "") {
  clearTimeout(fading);
  message = text ? { text, bad, detail } : null;
  if (text && !bad && !text.endsWith("…")) fading = setTimeout(() => say(""), 6000);
  drawBar();
}
// Our own errors are short and say what to do. The browser's are not: they go to the tooltip and the console.
const ours = (e) => e.constructor === Error;
function fail(e, instead) {
  if (!ours(e)) console.warn(e);
  say(ours(e) ? e.message : instead, true, e.detail ?? (ours(e) ? "" : String(e)));
}

const SIGNS = { Minus: "−", Plus: "+", Square: "■", Up: "▲", Down: "▼", Left: "◀", Right: "▶" };
const LEGEND = { buttons: "Remapped", macro: "Macro", shift: "Shift", layer: "Shifted", turbo: "Turbo", nothing: "Nothing" };
// The page names buttons as printed on the 3C. The Xbox modes go by position, so there these four have another name.
const XBOX = { A: "B", B: "A", X: "Y", Y: "X" };
const both = (name) => (XBOX[name] ? `${name} (Xbox ${XBOX[name]})` : name);
const MAPPABLE = Profile.BUTTONS.map((name, i) => ({ name, i })).filter(({ i }) => Profile.canMap(i));
const FIXED = {
  Home: "Turns the controller on, and off when held for 3 seconds. It can't be mapped.",
  Star: "Sets things up on the controller itself. Hold a button and press Star: once for turbo, twice for automatic turbo, again for off. " +
        "Hold a back button together with others and press Star to map it to them.",
  Pair: "Hold it for 3 seconds to pair with another device.",
};

let device = null;
let busy = false;     // sending or reading
let drafts = [];      // as edited: a profile, plus kinds (per button) and texts (per macro), which may be half typed
let stored = [];      // bytes, as the controller has them
let active = 0;       // the profile in use
let shown = 0;        // the profile being edited
let chosen = null;    // the button being edited
let several = false;  // it sends more than one button at once
let shiftLayer = false; // editing what it does while Shift is held
let recording = null; // { back, changes }
let kept = null;      // drafts that were not sent when the connection broke; null in place of an unchanged one

/* Connection */

function showLink(state, text = "", detail = "") {
  link = state;
  const on = state === "on";
  $("link").className = state;
  $("link").textContent = "Connected";
  $("link").title = on ? device?.productName || "" : "";
  $("link").hidden = !on; // else the card says it
  $("connect").textContent = text ? "Try again" : "Connect";
  $("off-title").textContent = { off: "No controller", reading: "Reading…", lost: "Connection lost" }[state] ?? "";
  $("off-text").textContent = text || (state === "lost" ? "It connects again by itself" : "") || "";
  $("off-text").title = detail;
  $("off-text").hidden = !$("off-text").textContent;
  $("off-kept").hidden = !kept || on;
  $("offcard").className = state;
  $("offcard").hidden = on;
  $("connect").disabled = state === "reading" || !navigator.hid;
  $("stage").classList.toggle("off", !on);
  pad.enable(on);
  for (const id of ["f-buttons", "f-sticks", "f-aim", "f-device", "live-on"]) $(id).hidden = !on;
  showIntro();
}

const showIntro = () => { $("intro").hidden = link === "on" || !$("p-update").hidden; };

/* Mode */

// Settings are in generic mode only, so a connected controller is in that one. Others are only guessed, and never opened.
function showMode(names, text) {
  const lamps = (m) => make("span", { className: "lamps" }, ...[1, 2, 3, 4].map((n) => make("i", { className: m.lights.includes(n) ? "on" : "" })));
  $("modes").replaceChildren(...Modes.LIST.map((m) => {
    const item = make("li", { title: `Player light ${m.lights.join(" and ")}` }, lamps(m), make("b", { textContent: m.name }), make("small", { textContent: `Hold ${m.hold}` }), ...(m.note ? [make("small", { textContent: m.note })] : []));
    if (names.includes(m.name)) item.setAttribute("aria-current", "true");
    return item;
  }));
  $("mode-now").textContent = text;
}

function findMode() {
  if (device) return showMode(["Generic"], "For another mode, hold its button while turning it on.");
  const seen = navigator.getGamepads ? [...navigator.getGamepads()].filter((g) => g && g.connected).map((g) => Modes.guess(g.id)) : [];
  const names = seen.find((n) => n.length) ?? [];
  if (names.includes("Generic")) return showMode(names, "It's in Generic mode: press Connect.");
  if (!names.length) return showMode([], "The lights tell the mode. Settings need Generic: B + Home.");
  showMode(names, `It's in ${names.join(" or ")} mode. Settings need Generic: B + Home.`);
}
addEventListener("gamepadconnected", findMode);
addEventListener("gamepaddisconnected", findMode);

/* Transfers */

const bytesOf = (view, id, size) => {
  const b = new Uint8Array(view.buffer, view.byteOffset, view.byteLength);
  return b.length === size + 1 && b[0] === id ? b.slice(1) : b; // browsers normally put the report ID first
};
const send = (report) => device.sendFeatureReport(Profile.REPORT_ID, report);
const receive = async () => bytesOf(await device.receiveFeatureReport(Profile.REPORT_ID), Profile.REPORT_ID, Profile.REPORT_SIZE);
const readSettings = async () =>
  Settings.decode(bytesOf(await device.receiveFeatureReport(Settings.REPORT_ID), Settings.REPORT_ID, Settings.SIZE));

// Changes only what is given: the rest may have been changed on the controller meanwhile.
async function writeSettings(change) {
  const wanted = { ...(await readSettings()), ...change };
  await device.sendFeatureReport(Settings.REPORT_ID, Settings.encode(wanted));
  const now = await readSettings(); // the controller ignores settings it does not accept, so check
  if (String(Settings.encode(now)) !== String(Settings.encode(wanted))) throw new Error("The controller refused this setting");
  active = now.profile;
}

let onLink = () => {}; // the Update tab's: connected, or no longer
let firmware = null; // the controller's version; null: none read, or from before 0.1.0

async function readAll() {
  const s = await readSettings();
  const read = [];
  const count = await Profile.count(send, receive);
  for (let i = 0; i < count; i++) read.push(await Profile.read(send, receive, i));
  stored = read;
  drafts = stored.map((b) => draft(Profile.decode(b)));
  active = shown = s.profile;
  $("per-mode").checked = s.perMode;
  showVibration(s.vibration);
  firmware = s.firmware;
  $("version").textContent = firmware ? `Firmware ${firmware}` : "Firmware from before 0.1.0";
}

let vibration = 100; // as the controller has it
function showStrength() {
  const v = Number($("vibration").value);
  $("vibration-out").textContent = v ? `${v}%` : "Off";
  $("vibration-note").textContent = v ? "Takes effect at once, and the controller buzzes" : "It never vibrates, not even when the battery is nearly empty";
}

function showVibration(v) {
  vibration = v;
  $("vibration").value = v;
  showStrength();
}

/* Drafts */

function draft(p) {
  const kindOf = (map) => (map === 0 ? "itself" : map === Profile.NOTHING ? "nothing" : "buttons");
  const clean = (map) => map.map((m) => (m === Profile.NOTHING ? 0 : m));
  const kinds = p.map.map((map, i) => (p.shiftButtons & (1 << i) ? "shift" : p.macros[Profile.BACK.indexOf(i)]?.steps.length ? "macro" : kindOf(map)));
  return { ...p, map: clean(p.map), kinds, shiftMap: clean(p.shiftMap), shiftKinds: p.shiftMap.map(kindOf), texts: p.macros.map((m) => Profile.formatMacro(m.steps)) };
}

// Throws if a macro can't be read.
function finish(d, number) {
  const macros = d.macros.map((m, k) => {
    const i = Profile.BACK[k];
    if (d.kinds[i] !== "macro") return { repeat: false, steps: [] };
    try {
      const steps = Profile.parseMacro(d.texts[k]);
      if (steps.length > Profile.STEPS) throw new Error(`more than ${Profile.STEPS} steps`);
      return { repeat: m.repeat, steps };
    } catch (e) { throw new Error(`Profile ${number + 1}, ${Profile.BUTTONS[i]} macro: ${e.message}`); }
  });
  if (["held", "unlessHeld"].includes(d.gyro.mode) && !d.gyro.buttons) throw new Error(`Profile ${number + 1}, gyro: choose at least one button`);
  const merge = (map, kinds) => map.map((m, i) => (kinds[i] === "nothing" ? Profile.NOTHING : kinds[i] === "buttons" ? m : 0));
  return Profile.encode({ ...d, macros, map: merge(d.map, d.kinds), shiftMap: merge(d.shiftMap, d.shiftKinds), shiftButtons: Profile.mask((i) => d.kinds[i] === "shift") });
}

const differs = (d, i) => { try { return String(finish(d, i)) !== String(stored[i]); } catch { return true; } };
const isDirty = () => drafts.some(differs);

// What a button does, or "" if nothing was changed. kindOf: the same as a colour.
const kindOf = (d, i) => (d.kinds[i] !== "itself" && (d.kinds[i] !== "macro" || d.texts[Profile.BACK.indexOf(i)]?.trim()) && (d.kinds[i] !== "buttons" || d.map[i])
  ? d.kinds[i] : d.turbo & (1 << i) ? "turbo" : "shift");
// now: "now" if the controller has it like this.
function describe(d, i, now = "") {
  const back = Profile.BACK.indexOf(i);
  const pressed = (map) => (map ? Profile.formatButtons(map).split("+").map(both).join(" + ") : "");
  const is = (text) => (text && now ? `${text} ${now}` : text);
  const shift = d.kinds.includes("shift") && d.kinds[i] !== "shift" ? { itself: "", nothing: "nothing", buttons: pressed(d.shiftMap[i]) }[d.shiftKinds[i]] : "";
  const what = { itself: "", nothing: "Sends nothing", shift: "Shift", buttons: d.map[i] ? `Sends ${pressed(d.map[i])}` : "", macro: macroText(d, back) }[d.kinds[i]];
  return [d.kinds[i] === "shift" ? what : is(what), d.turbo & (1 << i) ? (what ? "turbo" : "Turbo") : "", shift ? is(`${what ? "with" : "With"} ${shiftNames(d)} held sends ${shift}`) : ""].filter(Boolean).join(", ");
}

const shiftNames = (d) => Profile.BACK.filter((i) => d.kinds[i] === "shift").map((i) => Profile.BUTTONS[i]).join(" or ");

function macroText(d, k) {
  if (!d.texts[k]?.trim()) return "";
  const text = d.macros[k].repeat ? "Repeats a macro" : "Plays a macro";
  try { Profile.parseMacro(d.texts[k]); } catch { return `${text}, unfinished`; }
  return text;
}

// What a button does, to compare it. Two macros differ by their steps.
const does = (d, i) => describe(d, i) + (d.kinds[i] === "macro" ? d.texts[Profile.BACK.indexOf(i)] : "");
const waits = (d, saved, i) => does(d, i) !== does(saved, i);

// How many things differ from what the controller has.
function unsent() {
  const rest = ["leftDeadZone", "leftCurve", "rightDeadZone", "rightCurve", "slow", "gyro"];
  const parts = (d) => [...Profile.BUTTONS.map((_, i) => does(d, i)), ...rest.map((key) => JSON.stringify(d[key]))];
  return drafts.map((d, i) => {
    if (!differs(d, i)) return 0;
    const now = parts(d), then = parts(draft(Profile.decode(stored[i])));
    return Math.max(1, now.filter((x, k) => x !== then[k]).length);
  });
}

/* Drawing */

// One line, with more behind it.
const more = (short, long, open = false) => make("details", { className: "more", open }, make("summary", {}, short), make("p", {}, long));

const choice = (name, options, value, onpick) => options.map(([v, text]) => {
  const input = make("input", { type: "radio", name, value: v, checked: v === value });
  input.onchange = () => onpick(v);
  return make("label", { className: name === "kind" ? `k-${v}` : "" }, input, make("span", {}, text));
});

function drawProfiles() {
  $("profiles").replaceChildren(...choice("profile", drafts.map((_, i) => [i, String(i + 1)]), shown, (i) => {
    stopRecording();
    several = false;
    shown = i;
    draw();
    document.querySelector("[name=profile]:checked").focus();
  }));
  $("profiles").querySelectorAll("label").forEach((label, i) => {
    label.firstChild.ariaLabel = `Profile ${i + 1}${device && i === active ? ", in use" : ""}`;
    label.classList.toggle("active", Boolean(device) && i === active);
    label.title = device && i === active ? "In use" : "";
  });
  drawBar();
}

// The bottom bar: the last message, or what is left to do, with the buttons for it.
function drawBar() {
  const on = Boolean(device) && link === "on";
  const counts = on ? unsent() : [];
  const count = counts.reduce((a, b) => a + b, 0);
  const where = counts.flatMap((n, i) => (n ? [i + 1] : []));
  const dirty = count > 0 && ["p-live", "p-update"].every((id) => $(id).hidden); // nothing to apply on those tabs
  const other = on && active !== shown;
  const text = message?.text ?? (dirty ? (where.every((n) => n === shown + 1) ? `${count} unsent change${count === 1 ? "" : "s"}` : `Unsent: ${count} in ${where.length === 1 ? `profile ${where[0]}` : `${where.length} profiles`}`) : "");
  if ($("status").textContent !== text) $("status").textContent = text;
  $("status").title = message?.detail ?? "";
  $("status").className = message?.bad ? "bad" : message && !message.text.endsWith("…") ? "good" : "";
  $("use").hidden = !other || !$("p-update").hidden;
  $("use").textContent = `Use profile ${shown + 1}`;
  $("apply").hidden = !on || !$("p-live").hidden || !$("p-update").hidden;
  $("apply").disabled = busy || !dirty;
  $("discard").hidden = !dirty;
  $("bar").classList.toggle("empty", !text && $("apply").hidden && $("use").hidden);
}

function drawSteps() {
  const box = $("steps");
  if (!box) return;
  let steps = [];
  let error = "";
  try { steps = Profile.parseMacro(drafts[shown].texts[Profile.BACK.indexOf(chosen)]); } catch (e) { error = e.message; }
  if (steps.length > Profile.STEPS) error = `${steps.length} steps, but only ${Profile.STEPS} fit.`;
  box.hidden = !steps.length;
  box.replaceChildren(...steps.map(({ buttons, ms }) => {
    const bar = make("i", { className: buttons ? "" : "wait", title: `${Profile.formatButtons(buttons) || "wait"}, ${ms} ms` }, Profile.formatButtons(buttons) || "wait");
    bar.style.flex = `${ms} 1 0`;
    return bar;
  }));
  const total = steps.reduce((sum, s) => sum + s.ms, 0);
  $("macro-note").classList.toggle("bad", error !== "");
  $("macro").setAttribute("aria-invalid", error !== "");
  $("macro-note").textContent = error || (recording ? RECORDING : "") || (steps.length ? `${steps.length} of ${Profile.STEPS} steps, ${(total / 1000).toFixed(2)} s` : "Or type it in");
}

function macroEditor(d, k) {
  const text = make("textarea", { id: "macro", ariaLabel: `${Profile.BUTTONS[chosen]} macro`, spellcheck: false, placeholder: "A+Down 50, wait 100, B 50", value: d.texts[k] });
  text.oninput = () => { d.texts[k] = text.value; drawSteps(); changed(); };
  const record = make("button", { type: "button", id: "record" }, recording ? "Stop recording" : "Record");
  record.onclick = () => (recording ? stopRecording() : startRecording(k));
  const repeat = make("input", { type: "checkbox", id: "repeat", checked: d.macros[k].repeat });
  repeat.onchange = () => { d.macros[k].repeat = repeat.checked; changed(); };
  return [make("div", { id: "steps" }), text,
    make("div", { className: "row" }, record, make("label", { className: "check" }, repeat, make("span", {}, "Repeat while held")),
      make("span", { id: "macro-note", className: "hint", role: "status" })),
    more("Each step is buttons and a time in ms", "Sticks are not recorded. Pressing the button again stops the macro.")];
}

// One tap chooses the button and replaces the one before; several at once are the exception.
function mapEditor(map) {
  if (map[chosen] & (map[chosen] - 1)) several = true;
  const chips = MAPPABLE.filter(({ i }) => i !== chosen).map(({ name, i }) => {
    const box = make("input", { type: several ? "checkbox" : "radio", name: "target", checked: (map[chosen] & (1 << i)) !== 0, ariaLabel: both(name) });
    box.onchange = () => { map[chosen] = several ? map[chosen] ^ (1 << i) : 1 << i; changed(); };
    return make("label", { title: both(name) }, box, make("span", {}, SIGNS[name] ?? name, ...(XBOX[name] ? [make("small", {}, `Xbox ${XBOX[name]}`)] : [])));
  });
  const more = make("input", { type: "checkbox", id: "several", checked: several });
  more.onchange = () => {
    several = more.checked;
    if (!several) map[chosen] &= -map[chosen]; // keeps one
    drawEditor();
    changed();
    $("several").focus();
  };
  return [make("div", { className: "chips k-buttons", role: "group", ariaLabel: "Which button" }, ...chips),
    make("label", { className: "check" }, more, make("span", {}, "Several at once"))];
}

// What a button can be besides: turbo, or on the back Shift.
function extraEditor(d, name, back) {
  if (back >= 0) {
    const shift = make("input", { type: "checkbox", id: "shift", checked: d.kinds[chosen] === "shift" });
    shift.onchange = () => {
      stopRecording();
      d.kinds[chosen] = shift.checked ? "shift" : "itself";
      drawEditor();
      changed();
      $("shift").focus();
    };
    return [make("label", { className: "check k-shift" }, shift, make("span", {}, "Shift button", make("small", {}, `With ${name} held, other buttons send something else`)))];
  }
  if (!Profile.canTurbo(chosen)) return [];
  const turbo = make("input", { type: "checkbox", id: "turbo", checked: (d.turbo & (1 << chosen)) !== 0 });
  turbo.onchange = () => { d.turbo ^= 1 << chosen; changed(); };
  return [make("label", { className: "check k-turbo" }, turbo, make("span", {}, "Turbo", make("small", {}, `Repeats ${name} while it is held`)))];
}

function drawEditor() {
  const d = drafts[shown];
  if (chosen === null) {
    $("editor").replaceChildren(make("h2", {}, "Click a button on the controller to change it"),
      make("p", { className: "hint" }, "Those on the back (L4, R4, PL, PR) can also play a macro"));
    return;
  }
  const name = pad.NAMES[chosen];
  const back = Profile.BACK.indexOf(chosen);
  const layers = [];
  const shifts = shiftNames(d);
  shiftLayer = shiftLayer && shifts !== "";
  if (shifts && !FIXED[name] && d.kinds[chosen] !== "shift") {
    layers.push(make("div", { className: "choice", role: "radiogroup", ariaLabel: "Layer" }, ...choice("layer", [[false, "Normally"], [true, `While ${shifts} is held`]], shiftLayer, (v) => {
      stopRecording();
      shiftLayer = v;
      drawEditor();
      document.querySelector("[name=layer]:checked").focus();
    })));
  }
  if (FIXED[name]) return $("editor").replaceChildren(make("h2", {}, name), make("p", { className: "hint" }, FIXED[name]));
  if (d.kinds[chosen] === "shift") {
    return $("editor").replaceChildren(make("h2", {}, `${name} is a Shift button`),
      make("p", { className: "hint" }, `Now click another button to say what it sends with ${name} held`), ...extraEditor(d, name, back));
  }
  const layer = shiftLayer;
  const kinds = layer ? d.shiftKinds : d.kinds;
  const kind = kinds[chosen];
  const options = [["itself", layer ? "The same as normally" : `${name}, as normal`], ["buttons", "Another button"]];
  if (back >= 0 && !layer) options.push(["macro", "A macro"]);
  options.push(["nothing", "Nothing"]);
  const parts = [...layers, make("h2", {}, layer ? `While ${shifts} is held, ${both(name)} sends` : `When you press ${both(name)}, the controller sends`),
    make("div", { className: "choice", role: "radiogroup", ariaLabel: `${name} sends` }, ...choice("kind", options, kind, (v) => {
      stopRecording();
      several = false;
      kinds[chosen] = v;
      drawEditor();
      changed();
      document.querySelector("[name=kind]:checked").focus();
    }))];
  if (kind === "itself" && back >= 0 && !layer) parts.push(more("Most games don't know this button", `They see ${name} only in Generic mode, and as a paddle in Xbox Elite mode over Bluetooth. Let it send another button for the rest.`));
  if (kind === "buttons") parts.push(...mapEditor(layer ? d.shiftMap : d.map));
  if (kind === "macro") parts.push(...macroEditor(d, back));
  if (!layer) parts.push(...extraEditor(d, name, back));
  $("editor").replaceChildren(...parts);
  drawSteps();
}

// One button back to normal, in both layers.
function undo(i) {
  const d = drafts[shown], k = Profile.BACK.indexOf(i);
  stopRecording();
  d.kinds[i] = d.shiftKinds[i] = "itself";
  d.map[i] = d.shiftMap[i] = 0;
  d.turbo &= ~(1 << i);
  if (k >= 0) { d.texts[k] = ""; d.macros[k].repeat = false; }
  drawEditor();
  changed();
}

const SIDES = [["left", "leftDeadZone", "leftCurve", 0], ["right", "rightDeadZone", "rightCurve", 2]];

function drawSticks() {
  const line = { fill: "none", stroke: "var(--line)", "stroke-width": 2 };
  for (const [side, zoneKey, curveKey] of SIDES) {
    const { [zoneKey]: zone, [curveKey]: curve } = drafts[shown];
    $(side).value = zone;
    $(`${side}-out`).value = `${zone}%`;
    $(`${side}-curve`).value = curve;
    $(`${side}-curve-out`).value = curve === 0 ? "straight" : curve > 0 ? `${curve}%, finer` : `${-curve}%, quicker`;
    for (const id of [side, `${side}-curve`]) $(id).setAttribute("aria-valuetext", $(`${id}-out`).value);
    $(`zone-${side}`).replaceChildren(svg("circle", { r: 50, ...line }), svg("circle", { r: zone / 2, fill: "var(--accent)", opacity: 0.35 }),
      svg("circle", { id: `dot-${side}`, r: 5, fill: "var(--live)", stroke: "#16181d", "stroke-width": 1.5 }));
    const points = Array.from({ length: 51 }, (_, i) => `${2 * i},${(-100 * Profile.response(i / 50, zone, curve)).toFixed(1)}`).join(" ");
    $(`graph-${side}`).replaceChildren(svg("rect", { y: -100, width: 100, height: 100, ...line }),
      svg("rect", { y: -100, width: zone, height: 100, fill: "var(--accent)", opacity: 0.35 }), svg("polyline", { class: "line s1", points }));
  }
}

const AIMS = { off: "Off", held: "Hold a button", always: "Always", unlessHeld: "Until a button is held" };

// Controls for one value of an object, with id `${prefix}-${key}`.
function tick(object, key, prefix, text, small) {
  const input = make("input", { type: "checkbox", checked: object[key], id: `${prefix}-${key}` });
  input.onchange = () => { object[key] = input.checked; changed(); };
  return make("label", { className: "check" }, input, make("span", {}, text, ...(small ? [make("small", {}, small)] : [])));
}

function slider(object, key, prefix, text, [min, max, step], show, hint) {
  const out = make("output", {}, show(object[key]));
  const input = make("input", { type: "range", min, max, step, value: object[key], id: `${prefix}-${key}`, ariaLabel: text, ariaValueText: show(object[key]) });
  input.oninput = () => { object[key] = Number(input.value); out.textContent = input.ariaValueText = show(object[key]); changed(); };
  return make("div", { className: "setting" }, make("b", {}, text), " ", out, input, make("p", { className: "hint" }, hint));
}

// The buttons that switch something while held, in object.buttons.
const holdChips = (object, after = () => {}) => make("div", { className: "chips" }, ...Profile.BUTTONS.flatMap((name, i) => {
  if (!Profile.canHold(i)) return [];
  const box = make("input", { type: "checkbox", checked: (object.buttons & (1 << i)) !== 0, ariaLabel: name });
  box.onchange = () => { object.buttons ^= 1 << i; changed(); after(); };
  return [make("label", { title: name }, box, make("span", {}, SIGNS[name] ?? name))];
}));

for (const input of document.querySelectorAll("[name=sticks]")) input.onchange = () => { $("feel").hidden = input.value !== "feel"; $("slow").hidden = input.value !== "slow"; };

function drawSlow() {
  const slow = drafts[shown].slow;
  const settings = make("div", { className: "stack" });
  const showNow = () => { $("slow-now").textContent = slow.buttons ? `Slow with a button: ${slow.percent}%` : "Slow with a button: off"; };
  const redraw = () => {
    showNow();
    settings.replaceChildren(...(slow.buttons ? [
    slider(slow, "percent", "slow", "Speed", [10, 100, 5], (v) => `${v}%`, "50% is half speed"),
    tick(slow, "left", "slow", "Slow the left stick too")] : []));
  };
  settings.oninput = () => showNow();
  $("slow").replaceChildren(make("p", { className: "hint" }, "Aiming is slower while one of these is held, with motion too"),
    holdChips(slow, redraw), settings);
  redraw();
}

function drawAim() {
  const g = drafts[shown].gyro;
  const parts = [make("div", {}, make("h3", {}, "Aim by moving the controller"),
      make("p", { className: "hint" }, "Moves the right stick. Switch and DS4 modes use real motion")),
    make("div", { className: "choice", role: "radiogroup", ariaLabel: "Gyro aiming" }, ...choice("aim", Object.entries(AIMS), g.mode, (v) => {
      g.mode = v;
      drawAim();
      changed();
      document.querySelector("[name=aim]:checked").focus();
    }))];
  // Everything stays in view, and what has no effect now is greyed out.
  const group = (on, ...inside) => make("fieldset", { disabled: !on }, make("div", { className: "stack body-of" }, ...inside));
  parts.push(group(g.mode === "held" || g.mode === "unlessHeld", make("p", { className: "hint" }, "Which buttons? They keep their normal job."), holdChips(g)),
    group(g.mode !== "off",
      make("div", { className: "pair" },
        slider(g, "speed", "aim", "Sensitivity", [30, 600, 10], (v) => `full stick at ${v} °/s`, "Further left is more sensitive"),
        slider(g, "start", "aim", "Boost for slow turns", [0, 40, 1], (v) => `${v}%`, "Raise it if slow turns are lost")),
      tick(g, "tilt", "aim", "Tilt for left and right", "Lean the controller to the side instead of turning it"),
      make("div", { className: "pair" }, tick(g, "invertX", "aim", "Invert left and right"), tick(g, "invertY", "aim", "Invert up and down"))));
  $("aim").replaceChildren(...parts);
}

function drawCopies() {
  $("clear").textContent = `Reset profile ${shown + 1}`;
  $("copies-label").textContent = `Copy profile ${shown + 1} to`;
  $("copies").replaceChildren(...drafts.flatMap((_, i) => {
    if (i === shown) return [];
    const button = make("button", { type: "button", ariaLabel: `Copy profile ${shown + 1} to profile ${i + 1}` }, String(i + 1));
    button.onclick = () => {
      stopRecording();
      drafts[i] = structuredClone(drafts[shown]);
      changed();
      say(`Copied to profile ${i + 1}, not sent yet`);
    };
    return [button];
  }));
}

// After any edit: what depends on all of them.
function changed() {
  if (message && !message.text.endsWith("…")) say(""); // it was about something before this
  const d = drafts[shown];
  const saved = stored[shown] ? draft(Profile.decode(stored[shown])) : draft(Profile.empty());
  const all = Profile.BUTTONS.map((name, i) => ({ name, i, text: describe(d, i), waits: waits(d, saved, i), kind: kindOf(d, i), layer: kindOf(d, i) === "shift" && d.kinds[i] !== "shift" }));
  const list = all.filter((c) => c.text);
  pad.mark(chosen, new Map(list.map((c) => [c.i, { ...c, turbo: c.kind !== "turbo" && (d.turbo & (1 << c.i)) !== 0 }])));
  $("keyline").replaceChildren(make("span", { className: "k-live" }, "Pressed"), ...(chosen === null ? [] : [make("span", { className: "k-chosen" }, "Selected")]), ...Object.entries(LEGEND)
    .filter(([kind]) => list.some((c) => (c.layer ? "layer" : c.kind) === kind || (kind === "turbo" && d.turbo & (1 << c.i)))).map(([kind, text]) => make("span", { className: `k-${kind}` }, text)));
  // One row for each button that is changed, or that is back to normal here but not on the controller.
  const rows = all.filter((c) => c.text || c.waits);
  $("changes-title").textContent = rows.length ? `Changed in profile ${shown + 1}` : `Nothing changed in profile ${shown + 1} yet`;
  $("reset").hidden = !list.length;
  $("changed").classList.toggle("none", !rows.length);
  $("changes").replaceChildren(...rows.map(({ name, i, text, waits: waiting, kind, layer }) => {
    const what = waiting ? text || "Back to normal" : describe(d, i, "now");
    const words = make("span", { className: "does", title: what }, make("span", {}, what), ...(waiting ? [make("i", { className: "waits" }, ", not applied yet")] : []));
    const row = make("button", { type: "button" }, make("b", { className: `${text ? `k-${kind}` : "k-none"}${layer ? " layer" : ""}` }, name), " ", words);
    row.onclick = () => pick(i);
    if (!text) return make("div", {}, row);
    const back = make("button", { type: "button", className: "undo", title: "Back to normal", ariaLabel: `${name} back to normal` }, "×");
    back.onclick = () => { undo(i); ($("changes").querySelector(".undo") ?? $("tab-buttons")).focus(); };
    return make("div", {}, row, back);
  }));
  drawBar();
}

function draw() { drawProfiles(); drawEditor(); drawSticks(); drawSlow(); drawAim(); drawCopies(); changed(); }

function pick(i, byKey = false) {
  stopRecording();
  shiftLayer = drafts[shown].kinds[chosen] === "shift"; // coming from a Shift button: what does this one do with it?
  chosen = i;
  several = false;
  openTab("buttons");
  drawEditor();
  changed();
  if (byKey) $("editor").querySelector("input")?.focus();
}

function openTab(name) {
  if (name !== "buttons") stopRecording();
  for (const tab of $("tabs").children) {
    const on = tab.id === `tab-${name}`;
    tab.setAttribute("aria-selected", on);
    tab.tabIndex = on ? 0 : -1;
    $(tab.getAttribute("aria-controls")).hidden = !on;
  }
  showIntro();
  drawBar();
  watch();
}

// Live values are only read while their tab is open, and not in the middle of another transfer.
function watch() {
  if (device && !busy && !$("p-live").hidden) liveView.start(device, (e) => fail(e, "Live values stopped. Open this tab again"));
  else liveView.stop();
}

function enable(on) {
  busy = !on;
  for (const id of ["f-buttons", "f-sticks", "f-aim", "f-device", "use", "discard"]) $(id).disabled = !on;
  drawBar();
  watch();
}

/* Recording: from the gamepad's own reports, so it shows what a game would see. */

const RECORDING = "● Press buttons on the controller";

function startRecording(back) {
  recording = { back, changes: [{ at: performance.now(), buttons: 0 }] };
  $("record").textContent = "Stop recording";
  $("macro-note").classList.remove("bad");
  $("macro-note").textContent = RECORDING;
}

function stopRecording() {
  if (!recording) return;
  const { back, changes } = recording;
  recording = null;
  changes.push({ at: performance.now(), buttons: 0 });
  if (changes.some((c) => c.buttons)) drafts[shown].texts[back] = Profile.formatMacro(Profile.record(changes)); // else the old one stays
  drawEditor();
  changed();
}

function onInput({ reportId, data }) {
  if (reportId !== 1) return;
  const b = new Uint8Array(data.buffer, data.byteOffset, data.byteLength);
  if (!liveView.running()) {
    const sticks = Profile.sticksFromReport(b);
    pad.show({ pressed: Profile.allFromReport(b, firmware !== null), sticks });
    for (const [side, , , at] of SIDES) $(`dot-${side}`).setAttribute("transform", `translate(${50 * sticks[at]} ${50 * sticks[at + 1]})`);
  }
  if (!recording) return;
  const buttons = Profile.buttonsFromReport(b, firmware !== null);
  if (buttons !== recording.changes.at(-1).buttons) recording.changes.push({ at: performance.now(), buttons });
  else return;
  drafts[shown].texts[recording.back] = $("macro").value = Profile.formatMacro(Profile.record(recording.changes));
  drawSteps(); // shows it as it grows
}

/* Page */

function disconnected(state, text = "", detail = "") {
  stopRecording();
  if (link === "on" && isDirty()) kept = drafts.map((d, i) => (differs(d, i) ? d : null));
  drafts = Array.from({ length: Profile.COUNT }, () => draft(Profile.empty()));
  device = null;
  showLink(state, text, detail);
  onLink();
  enable(false);
  pad.show();
  draw();
  findMode();
  say("");
}

// The reason goes to the card, beside the Connect button.
function notConnected(e, picked = device) {
  if (device !== picked) return;
  if (!ours(e)) console.warn(e);
  disconnected("off", ours(e) ? e.message : "Couldn't read it. Try the USB cable", ours(e) ? "" : String(e));
}

const isAdapter = (d) => /adapter/.test(d.productName);

async function connect(picked) {
  if (link === "on" || link === "reading") return;
  try {
    device = picked;
    showLink("reading");
    say("");
    if (!picked.opened) await picked.open();
    picked.oninputreport = onInput;
    await readAll();
    if (device !== picked) return; // unplugged at the very end
    const back = kept !== null;
    drafts = drafts.map((d, i) => kept?.[i] ?? d);
    kept = null;
    showLink("on");
    onLink();
    draw();
    enable(true);
    findMode();
    if (back) say("Your unsent changes are back");
  } catch (e) { notConnected(e, picked); }
}

$("connect").onclick = async (e) => {
  try {
    const filters = [{ usagePage: Settings.USAGE_PAGE, usage: Settings.USAGE }];
    const [picked] = await navigator.hid.requestDevice({ filters });
    if (!picked) return;
    if (isAdapter(picked)) return disconnected("off", "That is the adapter. Choose the controller");
    await connect(picked);
    if (e.detail === 0 && link === "on") document.querySelector("#tabs [aria-selected=true]").focus(); // by keyboard: the button is gone
  } catch (error) { notConnected(error); }
};

// A controller that the person allowed before connects by itself. Some browsers forget that, or never allow it.
const isOurs = (d) => !isAdapter(d) && d.collections.some((c) => c.usagePage === Settings.USAGE_PAGE);
async function connectAgain() {
  const known = (await navigator.hid.getDevices()).filter(isOurs);
  if (known.length === 1) await connect(known[0]);
}

// Sends what was changed. True if all of it arrived.
async function apply() {
  let good = false;
  let error = null;
  try {
    stopRecording();
    const wanted = drafts.map(finish); // all are checked before anything is sent
    enable(false);
    say("Sending…");
    active = (await readSettings()).profile; // it can be switched on the controller
    for (let i = 0; i < stored.length; i++) {
      if (String(wanted[i]) === String(stored[i])) continue;
      const theirs = await Profile.read(send, receive, i);
      if (String(theirs) !== String(stored[i]) && !confirm(`Profile ${i + 1} was changed on the controller meanwhile. Replace it?`)) continue;
      await Profile.write(send, receive, i, wanted[i]);
      stored[i] = await Profile.read(send, receive, i);
      if (String(wanted[i]) !== String(stored[i])) throw new Error(`Profile ${i + 1} arrived damaged. Apply again`);
    }
    good = !isDirty();
  } catch (e) { error = e; }
  if (device) { enable(true); draw(); }
  if (error) fail(error, "Not applied. Try again, or use the USB cable");
  else say(good ? "Applied" : "");
  return good;
}
$("apply").onclick = apply;

$("discard").onclick = () => {
  recording = null;
  drafts = stored.map((b) => draft(Profile.decode(b)));
  draw();
  say("Changes discarded");
};

$("use").onclick = async () => { // what was changed goes first, or an old version would be in use
  if (isDirty() && !(await apply())) return;
  enable(false);
  try {
    await writeSettings({ profile: shown });
    say(`Profile ${active + 1} is in use`);
  } catch (e) { fail(e, "Not changed. Try again, or use the USB cable"); }
  if (device) { enable(true); drawProfiles(); }
};

$("per-mode").onchange = async () => {
  const on = $("per-mode").checked;
  enable(false);
  try {
    await writeSettings({ perMode: on });
    say(on ? "Each mode has its own profile" : "All modes share one profile");
  } catch (e) {
    $("per-mode").checked = !on;
    fail(e, "Not changed. Try again, or use the USB cable");
  }
  if (device) { enable(true); drawProfiles(); }
};

$("vibration").oninput = showStrength;
$("vibration").onchange = async () => {
  const wanted = +$("vibration").value;
  enable(false);
  try {
    await writeSettings({ vibration: wanted });
    showVibration(wanted);
    say(wanted ? `Vibration is at ${wanted}%` : "Vibration is off");
  } catch (e) {
    showVibration(vibration);
    fail(e, "Not changed. Try again, or use the USB cable");
  }
  if (device) { enable(true); drawProfiles(); }
};

for (const b of document.querySelectorAll("button.power-on")) b.onclick = () => $("power-on").showModal();


$("clear").onclick = () => {
  recording = null;
  drafts[shown] = draft(Profile.empty());
  draw();
  say(differs(drafts[shown], shown) ? `Profile ${shown + 1} is reset, not sent yet` : `Profile ${shown + 1} has no changes`);
};

$("reset").onclick = () => { for (const i of Profile.BUTTONS.keys()) undo(i); };

$("save-file").onclick = () => {
  try { download(Profile.toFile(drafts.map(finish)), "ultimate3c-profiles.json", "application/json"); } catch (e) { fail(e, "Not saved"); }
};
$("load-file").onclick = () => $("file").click();
$("file").onchange = async () => {
  const [file] = $("file").files;
  $("file").value = "";
  if (!file) return;
  try {
    const loaded = Profile.fromFile(await file.text(), drafts.length).map(draft);
    recording = null;
    drafts = [...loaded, ...drafts.slice(loaded.length)]; // a file with fewer leaves the others alone
    draw();
    say("Loaded, not sent yet");
  } catch (e) { fail(e, "Not loaded. Is it a file of this page?"); }
};

for (const [side, zoneKey, curveKey] of SIDES) {
  $(side).oninput = () => { drafts[shown][zoneKey] = Number($(side).value); drawSticks(); changed(); };
  $(`${side}-curve`).oninput = () => { drafts[shown][curveKey] = Number($(`${side}-curve`).value); drawSticks(); changed(); };
}
for (const tab of $("tabs").children) tab.onclick = () => openTab(tab.id.slice(4));
$("tabs").onkeydown = (e) => {
  const step = { ArrowRight: 1, ArrowLeft: -1 }[e.key];
  if (!step) return;
  const tabs = [...$("tabs").children];
  const next = tabs[(tabs.indexOf(document.activeElement) + step + tabs.length) % tabs.length];
  next.focus();
  openTab(next.id.slice(4));
};
pad.onpick = pick;
drafts = Array.from({ length: Profile.COUNT }, () => draft(Profile.empty()));
openTab("buttons");
disconnected("off");
if (navigator.hid) {
  navigator.hid.addEventListener("disconnect", (e) => { if (e.device === device) disconnected("lost"); });
  navigator.hid.addEventListener("connect", (e) => { if (isOurs(e.device) && !update.flashing) connect(e.device); });
  connectAgain().catch(() => {}); // then Connect is there
} else {
  showLink("off", "Use Chrome or Edge on a computer");
}
