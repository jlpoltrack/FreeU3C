// What tests/test_web_page.mjs and tools/readme_shots.mjs run in the settings page.

// Runs in the page: a controller that speaks the firmware's reports.
export function simulate() {
  const mem = Array.from({ length: 4 }, () => Profile.encode(Profile.empty()));
  let settings = Settings.encode({ btReportMs: 8, profile: 0, perMode: true, vibration: 100 });
  let at = [0, 0], result = 0, incoming = new Uint8Array(816), ms = 1000;
  const live = () => {
    const v = new DataView(new ArrayBuffer(61));
    ms += 30;
    v.setUint8(0, 5); v.setUint8(1, 1); v.setUint8(2, 5); v.setUint8(3, 1); v.setUint8(4, 0);
    v.setUint32(5, ms, true); v.setUint32(9, 1, true); v.setUint32(13, 1, true);
    for (let i = 0; i < 4; i++) v.setUint16(17 + 2 * i, 2048, true);
    return v;
  };
  window.sim = { mem, fail: null, dropWrites: false, version: [0, 1, 0] }; // what the pad reports: all 0 before 0.1.0
  window.dev = {
    opened: false, vendorId: 0x1209, productId: 1, productName: "FreeU3C", collections: [{ usagePage: Settings.USAGE_PAGE, usage: Settings.USAGE }],
    async open() { this.opened = true; }, async close() { this.opened = false; },
    async receiveFeatureReport(id) {
      if (sim.fail) throw new DOMException(sim.fail, "NotAllowedError");
      if (id === Settings.REPORT_ID) return new DataView(Uint8Array.of(id, ...settings.slice(0, 5), ...sim.version, ...settings.slice(8)).buffer);
      if (id === Live.REPORT_ID) return live();
      const r = new Uint8Array(56);
      r.set([4, result, at[0], at[1], mem.length]);
      r.set(mem[at[0]].subarray(at[1] * 48, at[1] * 48 + 48), 8);
      return new DataView(r.buffer);
    },
    async sendFeatureReport(id, d) {
      if (sim.fail) throw new DOMException(sim.fail, "NotAllowedError");
      if (sim.dropWrites) return;
      if (id === Settings.REPORT_ID) { settings = new Uint8Array(d); return; }
      const [command, profile, block] = d;
      if (command === 1) at = [profile, block];
      if (command === 2) incoming.set(d.slice(7), block * 48);
      if (command === 3) { mem[profile] = incoming.slice(); result = 1; }
    },
  };
}

// A profile that uses everything.
export const FULL = () => {
  const d = drafts[0], bit = (n) => 1 << Profile.BUTTONS.indexOf(n);
  d.kinds[14] = "buttons"; d.map[14] = bit("A") | bit("Right");
  d.kinds[15] = "macro"; d.texts[1] = "A+Down 50, wait 100, B 50"; d.macros[1].repeat = true;
  d.kinds[17] = "shift"; d.shiftKinds[0] = "buttons"; d.shiftMap[0] = bit("B"); d.shiftKinds[1] = "nothing";
  d.kinds[8] = "nothing"; d.turbo = bit("Y") | bit("X");
  Object.assign(d, { leftDeadZone: 5, rightDeadZone: 20, leftCurve: -30, rightCurve: 40 });
  Object.assign(d.gyro, { mode: "held", buttons: bit("PL"), speed: 250, start: 10, tilt: true, invertY: true });
  Object.assign(d.slow, { buttons: bit("L4"), percent: 25, left: true });
  draw();
};
