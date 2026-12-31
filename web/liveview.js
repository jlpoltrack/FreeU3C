// The Live tab: figures, the gyro of the last 10 s, and every value. liveView.start(device, failed) and .stop().
const liveView = (() => {
  const WINDOW_MS = 10000, LEFT = 48, RIGHT = 22, TOP = 8, BOTTOM = 24;
  const AXES = ["X", "Y", "Z"];
  const get = (id) => document.getElementById(id);
  const signed = (x, digits) => `${x < 0 ? "−" : "+"}${Math.abs(x).toFixed(digits)}`;
  const list = (values, digits) => values.map((x) => signed(x, digits)).join(", ");
  const names = (mask) => pad.NAMES.filter((_, i) => (mask >>> i) & 1).join(", ") || "none";
  let device = null, timer = 0, samples = [], pointer = null;

  function drawTiles(s) {
    const tiles = [
      ["Battery", `${s.batteryPercent}%`, `${(s.batteryMv / 1000).toFixed(2)} V${s.usbPower ? (s.charged ? ", full" : ", USB") : s.batteryPercent <= 15 ? ", low" : ""}`, s.usbPower || s.batteryPercent > 15 ? "ok" : "warn"],
      ["Motion sensor", s.sensorTemp === null ? "–" : `${s.sensorTemp.toFixed(1)} °C`, s.sensorSilent ? "Not responding" : s.sensor.split(",")[0], s.sensorSilent ? "warn" : ""],
      ["Turning", `${Math.hypot(...s.gyro).toFixed(0)} °/s`, Math.hypot(...s.gyro) < 2 ? "at rest" : "all axes"],
      ["Longest loop", `${s.longestMs} ms`, s.longestMs > 2 ? "too slow" : "good", s.longestMs > 2 ? "warn" : "ok"]];
    get("tiles").replaceChildren(...tiles.map((texts) => {
      const tile = document.createElement("div");
      if (texts[3]) tile.className = `k-${texts[3]}`;
      tile.append(...["span", "b", "small"].map((tag, i) => Object.assign(document.createElement(tag), { textContent: texts[i] })));
      return tile;
    }));
  }

  function drawTable(s) {
    get("sensor-help").hidden = !s.sensorSilent;
    const rows = [
      ["Pressed", names(s.buttons)], ["Sent to the host", names(s.sent)],
      ["Left stick", `${list(s.stick.slice(0, 2), 3)} (raw ${s.raw[0]}, ${s.raw[1]})`], ["Right stick", `${list(s.stick.slice(2), 3)} (raw ${s.raw[2]}, ${s.raw[3]})`],
      ["Gyro X, Y, Z", `${list(s.gyro, 1)} °/s`], ["Gyro zero, taken off", `${list(s.gyroZero, 1)} °/s`], ["Acceleration", `${list(s.accel, 2)} g`],
      ["Motion sensor", s.sensor], ["Chip temperature", `${s.chipTemp} (raw; its scale is not documented)`], ["Bluetooth", s.bluetooth], ["Bluetooth part", s.radioBuiltIn ? "in our firmware" : "8BitDo's copy in the controller"],
      ["Profile", `${s.profile}${s.playing ? ", turbo, macro or mapping at work" : ""}`],
      ["Last save", s.saveFailed ? "failed: changes are lost at power-off" : "no problem", s.saveFailed], ["Failed checks", String(s.asserts), s.asserts > 0],
      ["Running for", `${(s.ms / 1000).toFixed(0)} s`]];
    get("values").replaceChildren(...rows.map(([name, value, bad]) => {
      const tr = document.createElement("tr");
      tr.append(Object.assign(document.createElement("th"), { scope: "row", textContent: name }),
                Object.assign(document.createElement("td"), { textContent: value, className: bad ? "bad" : "" }));
      return tr;
    }));
  }

  function drawGyro() {
    const W = get("gyro").clientWidth || 600, H = get("gyro").clientHeight || 180;
    const end = samples.at(-1).ms;
    const shown = samples.slice(-WINDOW_MS / 10).filter((s) => s.ms > end - WINDOW_MS && s.ms <= end);
    const peak = Math.max(...shown.map((s) => Math.max(...s.gyro.map(Math.abs))));
    const top = [5, 10, 20, 50, 100, 200, 500, 1000, 2000].find((t) => t >= peak) || 2100;
    const x = (ms) => LEFT + (W - LEFT - RIGHT) * (1 - (end - ms) / WINDOW_MS);
    const y = (v) => TOP + ((H - BOTTOM - TOP) * (1 - v / top)) / 2;
    const parts = [top, 0, -top].flatMap((v) => [
      svg("line", { class: v ? "grid" : "axis", x1: LEFT, x2: W - RIGHT, y1: y(v), y2: y(v) }),
      svg("text", { x: LEFT - 8, y: y(v) + 4, "text-anchor": "end" }, v ? signed(v, 0) : "0")]);
    for (const [s, anchor] of [[10, "start"], [5, "middle"], [0, "end"]]) {
      parts.push(svg("text", { x: x(end - s * 1000), y: H - 4, "text-anchor": anchor }, s ? `−${s} s` : "now"));
    }
    AXES.forEach((_, i) => parts.push(svg("polyline", { class: `line s${i + 1}`, points: shown.map((s) => `${x(s.ms).toFixed(1)},${y(s.gyro[i]).toFixed(1)}`).join(" ") })));
    // The names at the ends of the lines, kept apart, so that the colour isn't needed.
    let last = -Infinity;
    const ends = AXES.map((name, i) => ({ name, i, at: y(shown.at(-1).gyro[i]) })).sort((a, b) => a.at - b.at);
    ends.forEach((e, k) => { last = e.at = Math.max(Math.min(e.at, H - BOTTOM - 14 * (2 - k)), last + 14); });
    for (const e of ends) parts.push(svg("text", { class: `end s${e.i + 1}`, x: W - RIGHT + 6, y: e.at + 4 }, e.name));
    const at = pointer === null ? shown.at(-1) : shown.reduce((a, b) => (Math.abs(x(b.ms) - pointer) < Math.abs(x(a.ms) - pointer) ? b : a));
    if (pointer !== null) parts.push(svg("line", { class: "axis", x1: x(at.ms), x2: x(at.ms), y1: TOP, y2: H - BOTTOM }));
    get("gyrotip").textContent = `${pointer === null ? "now" : `${((end - at.ms) / 1000).toFixed(1)} s ago`}: ${list(at.gyro, 1)}`;
    get("gyro").replaceChildren(...parts);
  }

  async function step(mine) {
    const data = await mine.receiveFeatureReport(Live.REPORT_ID);
    const b = new Uint8Array(data.buffer, data.byteOffset, data.byteLength);
    const s = Live.decode(b.length === Live.SIZE + 1 ? b.slice(1) : b);
    if (!s || mine !== device) return;
    if (samples.length && s.ms < samples.at(-1).ms) samples = []; // the controller was restarted
    if (samples.length && s.ms === samples.at(-1).ms) return;
    samples.push(s);
    if (samples.length > Live.LOG_MAX) samples.shift();
    pad.show({ pressed: s.buttons, sent: s.sent, sticks: s.stick });
    get("live-on").hidden = false;
    drawTiles(s);
    drawTable(s);
    drawGyro();
  }

  async function run(mine, failed) {
    try { await step(mine); } catch (e) {
      if (mine === device) { stop(); failed(e); }
      return;
    }
    if (mine === device) timer = setTimeout(run, Live.POLL_MS, mine, failed);
  }

  function start(dev, failed) {
    if (device === dev) return;
    stop();
    device = dev;
    run(dev, failed);
  }

  function stop() {
    clearTimeout(timer);
    device = null;
  }

  get("savelog").onclick = () => download(Live.csv(samples), "ultimate3c-live.csv", "text/csv");
  get("gyro").onpointermove = (e) => {
    pointer = e.clientX - get("gyro").getBoundingClientRect().left;
    if (samples.length) drawGyro();
  };
  get("gyro").onpointerleave = () => { pointer = null; if (samples.length) drawGyro(); };
  return { start, stop, running: () => device !== null };
})();
