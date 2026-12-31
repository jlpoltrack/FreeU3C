// Profiles, shared with the firmware: src/profile.h and src/profile_report.h hold the same layout, change all.
const Profile = {
  COUNT: 4, SIZE: 816, OLD_SIZE: 912, VERSION: 3, STEPS: 32, NOTHING: 0x80000000,
  REPORT_ID: 4, REPORT_SIZE: 55, BLOCK: 48, READ: 1, WRITE: 2, COMMIT: 3, DONE: 1,
  MIN_MS: 20, MAX_MS: 10230, UNIT_MS: 10,

  // Bit order of the firmware, names from 8BitDo's manual.
  BUTTONS: ["A", "B", "X", "Y", "L1", "R1", "L2", "R2", "Minus", "Plus", "L3", "R3", "Home", "Square",
            "L4", "R4", "PL", "PR", "Up", "Down", "Left", "Right"],
  HOME: 12, BACK: [14, 15, 16, 17], DPAD: [18, 19, 20, 21],

  canMap(i) { return i !== this.HOME && !this.BACK.includes(i) && i < this.BUTTONS.length; },
  canTurbo(i) { return this.canMap(i) && !this.DPAD.includes(i); },
  mask(test) { return this.BUTTONS.reduce((m, _, i) => (test.call(this, i) ? m | (1 << i) : m), 0); },

  GYRO: ["off", "held", "always", "unlessHeld"],
  canHold(i) { return this.canMap(i) || this.BACK.includes(i); },

  // gyro: { mode, buttons: mask, speed: degrees/s for a full stick, start: percent, tilt, invertX, invertY }
  // slow: { buttons: mask, percent, left }; shiftButtons: mask; shiftMap: like map, 0 = as without shift
  // { leftDeadZone, rightDeadZone, turbo: mask, map: 22 masks, macros: 4 x { repeat, steps: [{ buttons, ms }] } }
  empty() {
    return { leftDeadZone: 8, rightDeadZone: 8, leftCurve: 0, rightCurve: 0,
             gyro: { mode: "off", buttons: 0, speed: 200, start: 15, tilt: false, invertX: false, invertY: false }, turbo: 0, map: this.BUTTONS.map(() => 0),
             slow: { buttons: 0, percent: 40, left: false }, shiftButtons: 0, shiftMap: this.BUTTONS.map(() => 0),
             macros: this.BACK.map(() => ({ repeat: false, steps: [] })) };
  },

  encode(p) {
    const only = (mask, allowed, what) => {
      if (mask & ~allowed) throw new Error(`${what} uses a button that can't be used there.`);
      return mask;
    };
    const canMap = this.mask(this.canMap);
    const view = new DataView(new ArrayBuffer(this.SIZE));
    for (const [at, zone] of [[1, p.leftDeadZone], [2, p.rightDeadZone]]) {
      if (!Number.isInteger(zone) || zone < 0 || zone > 30) throw new Error("A dead zone is out of range.");
      view.setUint8(at, zone);
    }
    for (const [at, curve] of [[624, p.leftCurve], [625, p.rightCurve]]) {
      if (!Number.isInteger(curve) || Math.abs(curve) > 100) throw new Error("A response curve is out of range.");
      view.setInt8(at, curve);
    }
    const g = p.gyro;
    const mode = this.GYRO.indexOf(g.mode);
    const speed = Math.round(g.speed / 10);
    if (mode < 0 || !(speed >= 3 && speed <= 60) || !Number.isInteger(g.start) || g.start < 0 || g.start > 40) throw new Error("A gyro setting is out of range.");
    view.setUint8(626, mode);
    view.setUint8(627, (g.invertX ? 1 : 0) | (g.invertY ? 2 : 0) | (g.tilt ? 4 : 0));
    view.setUint32(628, only(g.buttons, this.mask(this.canHold), "Gyro aiming"), true);
    view.setUint8(632, speed);
    view.setUint8(633, g.start);
    view.setUint8(0, this.VERSION);
    view.setUint32(4, only(p.turbo, this.mask(this.canTurbo), "Turbo"), true);
    if (!Number.isInteger(p.slow.percent) || p.slow.percent < 10 || p.slow.percent > 100) throw new Error("The slow aiming speed is out of range.");
    view.setUint8(634, p.slow.percent);
    view.setUint8(635, p.slow.left ? 1 : 0);
    view.setUint32(636, only(p.shiftButtons, this.mask(this.canHold), "Shift"), true);
    view.setUint32(640, only(p.slow.buttons, this.mask(this.canHold), "Slow aiming"), true);
    for (const [at, map] of [[8, p.map], [644, p.shiftMap]]) {
      map.forEach((m, i) => view.setUint32(at + 4 * i, m === this.NOTHING && i !== this.HOME ? m : only(m, i === this.HOME ? 0 : canMap, this.BUTTONS[i]), true));
    }
    p.macros.forEach(({ repeat, steps }, k) => {
      const name = `The ${this.BUTTONS[this.BACK[k]]} macro`;
      if (steps.length > this.STEPS) throw new Error(`${name} has more than ${this.STEPS} steps.`);
      view.setUint8(96 + 4 * k, steps.length);
      view.setUint8(97 + 4 * k, repeat && steps.length ? 1 : 0);
      steps.forEach(({ buttons, ms }, n) => {
        const units = Math.round(ms / this.UNIT_MS);
        if (!(units >= 2 && units <= 1023)) throw new Error(`${name}: a step must take ${this.MIN_MS} to ${this.MAX_MS} ms.`);
        view.setUint32(112 + 4 * (k * this.STEPS + n), ((units << 22) | only(buttons, canMap, name)) >>> 0, true);
      });
    });
    return new Uint8Array(view.buffer);
  },

  decode(bytes) {
    if (bytes.length !== this.SIZE) throw new Error("The controller sent an unexpected reply.");
    if (bytes[0] !== this.VERSION) throw new Error("The controller's firmware needs a different version of this page.");
    const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
    const step = (k, n) => {
      const v = view.getUint32(112 + 4 * (k * this.STEPS + n), true);
      return { buttons: v & 0x3fffff, ms: (v >>> 22) * this.UNIT_MS };
    };
    return {
      leftDeadZone: bytes[1], rightDeadZone: bytes[2], leftCurve: view.getInt8(624), rightCurve: view.getInt8(625),
      gyro: { mode: this.GYRO[bytes[626]], buttons: view.getUint32(628, true), speed: 10 * bytes[632], start: bytes[633],
              tilt: (bytes[627] & 4) !== 0, invertX: (bytes[627] & 1) !== 0, invertY: (bytes[627] & 2) !== 0 },
      turbo: view.getUint32(4, true),
      map: this.BUTTONS.map((_, i) => view.getUint32(8 + 4 * i, true)),
      slow: { buttons: view.getUint32(640, true), percent: bytes[634], left: bytes[635] === 1 },
      shiftButtons: view.getUint32(636, true), shiftMap: this.BUTTONS.map((_, i) => view.getUint32(644 + 4 * i, true)),
      macros: this.BACK.map((_, k) => ({ repeat: bytes[97 + 4 * k] === 1,
        steps: Array.from({ length: Math.min(bytes[96 + 4 * k], this.STEPS) }, (_, n) => step(k, n)) })),
    };
  },

  // Feature report without its ID, which WebHID passes separately.
  request(command, profile, block, data = []) {
    const r = new Uint8Array(this.REPORT_SIZE);
    r.set([command, profile, block]);
    r.set(data, 7);
    return r;
  },

  // How many profiles the controller has.
  async count(send, receive) {
    await send(this.request(this.READ, 0, 1));
    const r = await receive();
    if (!r[3]) throw new Error("This firmware is too old for this page");
    if (r[2] !== 1) throw new Error("This firmware needs the USB cable for settings");
    return r[3];
  },

  // send(report) and receive() -> report, both without the ID.
  async read(send, receive, profile) {
    const bytes = new Uint8Array(this.SIZE);
    for (let block = 0; block * this.BLOCK < this.SIZE; block++) {
      await send(this.request(this.READ, profile, block));
      const r = await receive();
      if (r.length !== this.REPORT_SIZE || r[1] !== profile || r[2] !== block) throw new Error("The controller sent an unexpected reply.");
      bytes.set(r.subarray(7), block * this.BLOCK);
    }
    return bytes;
  },

  async write(send, receive, profile, bytes) {
    for (let block = 0; block * this.BLOCK < this.SIZE; block++) {
      await send(this.request(this.WRITE, profile, block, bytes.subarray(block * this.BLOCK, (block + 1) * this.BLOCK)));
    }
    await send(this.request(this.COMMIT, profile, 0));
    if ((await receive())[0] !== this.DONE) throw new Error(`The controller refused profile ${profile + 1}`);
  },

  // A stick's output for v = 0 to 1, as src/stick.c works it out.
  response(v, deadZone, curve) {
    const cube = (x, c) => x + (x ** 3 - x) * c / 100;
    const moved = Math.max(0, (v - deadZone / 100) / (1 - deadZone / 100));
    return curve >= 0 ? cube(moved, curve) : 1 - cube(1 - moved, -curve);
  },

  // A file with any number of profiles, as text.
  toFile(all) {
    return JSON.stringify({ type: "ultimate3c-profiles", version: this.VERSION,
      profiles: all.map((b) => Array.from(b, (x) => x.toString(16).padStart(2, "0")).join("")) }, null, 1);
  },
  // Checks everything, as the file may come from anywhere. count: how many profiles the controller has.
  fromFile(text, count = this.COUNT) {
    let f = null;
    try { f = JSON.parse(text); } catch { /* reported below */ }
    if (f?.type !== "ultimate3c-profiles" || !Array.isArray(f.profiles) || !f.profiles.length) throw new Error("This is not a file with profiles");
    if (f.version !== this.VERSION) throw new Error("This file is from another version of the page.");
    if (f.profiles.length > count) throw new Error(`The file has ${f.profiles.length} profiles, the controller ${count}`);
    return f.profiles.map((hex, n) => {
      const bytes = Uint8Array.from(String(hex).match(/[0-9a-f]{2}/g) || [], (x) => parseInt(x, 16));
      // Older files have more unused bytes at the end.
      try {
        const p = this.decode(bytes.length === this.OLD_SIZE && !bytes.subarray(this.SIZE).some(Boolean) ? bytes.slice(0, this.SIZE) : bytes);
        this.encode(p);
        return p;
      } catch (cause) { throw new Error(`Profile ${n + 1} in this file is damaged`, { cause }); }
    });
  },

  formatButtons(mask) { return this.BUTTONS.filter((_, i) => mask & (1 << i)).join("+"); },

  // "A+Down 50, wait 100, B 50"
  formatMacro(steps) { return steps.map(({ buttons, ms }) => `${this.formatButtons(buttons) || "wait"} ${ms}`).join(", "); },

  parseMacro(text) {
    const brief = (t) => (t.trim().length > 14 ? `${t.trim().slice(0, 13)}…` : t.trim());
    return text.split(/[,\n]/).map((part) => part.trim()).filter(Boolean).map((part) => {
      const [, names, ms] = /^(.*?)\s+(\d+)(?:\s*ms)?$/i.exec(part) || [];
      if (!ms) throw new Error(`can't read "${brief(part)}". Example: A+Down 50`);
      if (Number(ms) < this.MIN_MS || Number(ms) > this.MAX_MS) throw new Error(`"${brief(part)}" must take ${this.MIN_MS} to ${this.MAX_MS} ms`);
      let buttons = 0;
      for (const name of names.toLowerCase() === "wait" ? [] : names.split("+")) {
        const i = this.BUTTONS.findIndex((b) => b.toLowerCase() === name.trim().toLowerCase());
        if (i < 0 || !this.canMap(i)) throw new Error(`no button "${brief(name)}" for macros`);
        buttons |= 1 << i;
      }
      return { buttons, ms: Math.round(Number(ms) / this.UNIT_MS) * this.UNIT_MS };
    });
  },

  // Buttons in the gamepad's input report (src/hid_report.c), without its ID. byPosition: from firmware 0.1.0 the first four are
  // B, A, Y, X, before that A, B, X, Y.
  allFromReport(b, byPosition) {
    const hat = b[2] >> 4;
    const dpad = hat > 7 ? 0 : [1, 9, 8, 10, 2, 6, 4, 5][hat]; // Up 1, Down 2, Left 4, Right 8
    const low = byPosition ? (b[0] & 0xf0) | ((b[0] & 5) << 1) | ((b[0] & 10) >> 1) : b[0];
    return (low | (b[1] << 8) | ((b[2] & 3) << 16) | (dpad << 18)) >>> 0;
  },
  // Those that a macro can press.
  buttonsFromReport(b, byPosition) { return (this.allFromReport(b, byPosition) & this.mask(this.canMap)) >>> 0; },
  // Left X, left Y, right X, right Y, each -1 to 1.
  sticksFromReport(b) { return [3, 5, 7, 9].map((at) => ((b[at] | (b[at + 1] << 8)) << 16 >> 16) / 32767); },

  // changes: [{ at (ms), buttons }], in order. The time before the first press and after the last is dropped.
  record(changes) {
    const steps = [];
    for (let i = 0; i + 1 < changes.length; i++) {
      const { at, buttons } = changes[i];
      const last = steps[steps.length - 1];
      const ms = Math.min(this.MAX_MS, Math.max(this.MIN_MS, Math.round((changes[i + 1].at - at) / this.UNIT_MS) * this.UNIT_MS));
      if (!steps.length && !buttons) continue;
      if (last && last.buttons === buttons) last.ms = Math.min(this.MAX_MS, last.ms + ms);
      else steps.push({ buttons, ms });
    }
    if (steps.length && !steps[steps.length - 1].buttons) steps.pop();
    return steps;
  },
};
if (typeof module !== "undefined") module.exports = Profile;
