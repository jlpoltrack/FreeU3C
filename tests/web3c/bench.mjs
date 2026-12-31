// What tests/test_web_flash3c.mjs and its workers share: made-up files, a clock, and a pad in boot mode as WebHID shows it.
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { join } from "node:path";
import Real from "../../web/flash3c.js";

export const SOURCE = readFileSync(new URL("../../web/flash3c.js", import.meta.url), "utf8");
export const BRIDGE = new URL("../web3c_bridge.py", import.meta.url).pathname;

/* Time that runs only while everybody waits */

export class Clock {
  constructor() { Object.assign(this, { time: 0, timers: new Map(), ids: 0, working: 0, pumping: false }); }
  set = (fn, ms, ...args) => {
    this.timers.set(++this.ids, { at: this.time + ms, fn: () => fn(...args) });
    this.pump();
    return this.ids;
  };
  clear = (id) => this.timers.delete(id);
  pump() {
    if (this.pumping) return;
    this.pumping = true;
    setImmediate(() => {
      this.pumping = false;
      if (!this.working && this.timers.size) {
        const [id, next] = [...this.timers].reduce((a, b) => (b[1].at < a[1].at ? b : a));
        this.timers.delete(id);
        this.time = Math.max(this.time, next.at);
        next.fn();
      }
      if (this.timers.size) this.pump();
    });
  }
}

// The module as it is, but with other pins and this clock. The real one has no way to change its pins.
export function load(pins, clock) {
  let source = SOURCE;
  for (const [from, to] of pins) {
    assert.equal(source.split(from).length, 2, from);
    source = source.replace(from, to);
  }
  const module = {};
  new Function("module", "setTimeout", "clearTimeout", "performance", source)(module, clock.set, clock.clear, { now: () => clock.time });
  return module.exports;
}

/* Made-up files */

export const pinOf = (name) => SOURCE.match(new RegExp(`${name}(?: =|:) "([0-9a-f]+)"`))[1];
export const SIZE = 0x1d000, BLOCK = 0x1000, BLOB = 0x18bbc;
export const noise = (size, seed) => Uint8Array.from({ length: size }, () => (seed = (Math.imul(seed, 1103515245) + 12345) >>> 0) >>> 16);
export const sha = async (b) => Buffer.from(await crypto.subtle.digest("SHA-256", b)).toString("hex");

export function updateFile(app, product = 0x2089) {
  const f = new Uint8Array(28 + app.length), v = new DataView(f.buffer);
  [100, 0x01018000, app.length, product].forEach((x, i) => v.setUint32(4 * i, x, true));
  f.set(app, 28);
  return f;
}
export const PLAIN = noise(SIZE, 1);
export const IMAGE = noise(9001, 2);
IMAGE.set([0x59, 0x48, 0, 0x47]);
export const TEMPLATE = noise(20001, 5); // the complete image without the microcode
TEMPLATE.set(IMAGE.subarray(0, 4));
export const HOLE = 0xe000, UCODE = PLAIN.slice(BLOB, BLOB + 7988);
export const filled = (t) => { const f = new Uint8Array(HOLE + 7988).fill(0xff); f.set(t); f.set(UCODE, HOLE); return f; };
export const FULL = filled(TEMPLATE);
export const FULL_PIN = SOURCE.match(/"ultimate3c-full": "[0-9a-f]*"/)[0];
export const STOCK = updateFile(Real.encipher(PLAIN));
export const LATER = PLAIN.slice(); // v1.01: the microcode is 8 bytes later
LATER.set(UCODE, 0x18bc4);
export const STOCK_101 = updateFile(Real.encipher(LATER));
export const PINS = [[pinOf("STOCK"), await sha(STOCK)], [pinOf("ultimate3c"), await sha(IMAGE)],
  [FULL_PIN, `"ultimate3c-full": "${await sha(FULL)}"`], [pinOf("sha"), (await sha(PLAIN.slice(BLOB, BLOB + 7988))).slice(0, 16)],
  [pinOf("STOCK_101"), await sha(STOCK_101)]];
export const COMPOSITE = PLAIN.slice();
COMPOSITE.set(IMAGE);

/* A pad in boot mode as WebHID shows it */

export const boot = [{ usagePage: 0xffa0, usage: 1, inputReports: [{ reportId: 2 }], outputReports: [{ reportId: 0x81 }] }];

export class Device {
  constructor(clock, pad, { vendorId = 0x2dc8, productId = 0x2088, collections = boot } = {}) {
    Object.assign(this, { clock, pad, vendorId, productId, collections, opened: false, oninputreport: null, sent: [] });
    this.hid = new EventTarget();
  }
  async open() { this.opened = true; }
  async close() { this.opened = false; }
  leave() {
    this.opened = false;
    this.hid.dispatchEvent(Object.assign(new Event("disconnect"), { device: this }));
  }
  async sendReport(id, data) {
    assert.equal(data.length, 63);
    const f = Uint8Array.of(id, ...data);
    this.sent.push(Buffer.from(f).toString("hex"));
    this.clock.working++;
    let stuck = false;
    try {
      const { ok, gone, replies, ...rest } = await this.pad.take(f);
      stuck = rest.stuck;
      for (const r of replies ?? []) setImmediate(() => this.oninputreport?.({ reportId: r[0], data: new DataView(Uint8Array.from(r).buffer, 1) }));
      await new Promise(setImmediate);
      if (gone) this.leave();
      if (ok === false) throw new Error("Failed to write the report.");
    } finally { this.clock.working--; }
    if (stuck) await new Promise(() => {});
  }
}

// The bootloader as docs/3c-facts.md has it. Staging holds enciphered bytes. fault(n, cmd) for the nth frame: lost, nothing, status, stuck,
// unplug, unplug_after, or a function that changes staging after the frame.
export class Pad {
  constructor({ product = 0x2089, version = 100, stage = null, fault = () => null } = {}) {
    this.blank = Real.encipher(new Uint8Array(SIZE).fill(0xff));
    Object.assign(this, { product, version, fault, stage: stage ?? this.blank.slice(), count: 0, log: [], erased: [], installed: null, pending: null });
  }
  async take(f) {
    const v = new DataView(f.buffer), cmd = v.getUint16(2, true);
    this.count++;
    this.log.push(cmd);
    const fault = this.fault(this.count, cmd);
    if (fault === "stuck") return { stuck: true };
    if (fault === "unplug") return { ok: false, gone: true, replies: [] };
    if (fault === "nothing") return { ok: true, replies: [] };
    if (cmd !== 5) this.plain = null; // may change staging
    const answer = fault === "status" ? null : this.run(cmd, v, f);
    if (typeof fault === "function") fault(this);
    const r = new Uint8Array(64), w = new DataView(r.buffer);
    r.set([2, 5]);
    w.setUint16(2, answer ? 0 : 1, true);
    w.setUint16(4, cmd, true);
    w.setUint32(14, v.getUint32(14, true), true);
    r.set(answer ?? [], 18);
    return { ok: true, gone: fault === "unplug_after" || cmd === 7, replies: fault === "lost" ? [] : [r] };
  }
  run(cmd, v, f) {
    const length = v.getUint16(6, true), total = v.getUint32(10, true), at = v.getUint32(14, true), data = f.slice(18, 18 + length);
    assert.equal(f[0] + f[1], 0x86);
    assert.equal(v.getUint16(8, true), length && cmd !== 5 ? Real.crc16(data) : 0);
    const w = new DataView(data.buffer), u16 = (x) => [x & 255, x >> 8];
    if (cmd === 8) return [...u16(this.product), 0, 0];
    if (cmd === 0xc0) return [...u16(this.product), 0, 100, ...u16(this.version & 0xffff), ...u16(this.version >>> 16)];
    if (cmd === 0xc3) return u16(Real.crc16(this.stage.slice(w.getUint32(0, true), w.getUint32(0, true) + w.getUint32(4, true))));
    if (cmd === 4) {
      assert.ok(total === BLOCK && at % BLOCK === 0 && at < SIZE && length === 0);
      this.erased.push(at);
      this.stage.set(this.blank.subarray(at, at + BLOCK), at);
      return [];
    }
    if (cmd === 5) {
      assert.ok(length === total && length <= 32 && at + length <= SIZE);
      this.plain ??= Real.decipher(this.stage);
      return this.plain.slice(at, at + length);
    }
    if (cmd === 3) {
      assert.ok(total === SIZE && at + length <= SIZE);
      this.stage.set(data, at);
      return [];
    }
    if (cmd === 0xc4) {
      assert.deepEqual([0, 4, 8, 12].map((i) => w.getUint32(i, true)), [SIZE, 100, 0x20240306, 0x2089]);
      this.pending = this.stage.slice();
      return [];
    }
    assert.equal(cmd, 7);
    this.installed = this.pending;
    return [];
  }
}

export async function bench(pad = new Pad(), ids = {}) {
  const clock = new Clock(), F = load(PINS, clock), device = new Device(clock, pad, ids);
  const stock = await F.checkStock(STOCK), image = await F.checkImage(IMAGE);
  const [ours, back] = [await F.makeTarget(stock, image), await F.makeTarget(stock)];
  const connect = () => F.hidLink(device, device.hid);
  return { clock, F, device, pad, stock, image, ours, back, connect };
}
export const yes = { confirm: async () => true };

// The files that web3c_bridge.py made in a folder, and their hashes.
export const madePins = (made) => [[pinOf("STOCK"), made.stock], [pinOf("ultimate3c"), made.image], [FULL_PIN, `"ultimate3c-full": "${made.full}"`], [pinOf("sha"), made.microcode]];

export async function madeTarget(F, folder, ours) {
  if (ours === "full") return F.makeTarget(null, await F.checkImage(readFileSync(join(folder, "full.bin"))));
  const stock = await F.checkStock(readFileSync(join(folder, "stock.dat")));
  return F.makeTarget(stock, ours ? await F.checkImage(readFileSync(join(folder, "image.bin"))) : null);
}

export const staged = (...parts) => { // [offset, bytes] over blank flash
  const app = new Uint8Array(SIZE).fill(0xff);
  for (const [at, bytes] of parts) app.set(bytes, at);
  return Real.encipher(app);
};
export const V101 = [[0, noise(0x18000, 9)], [0x18bc4, UCODE]];
