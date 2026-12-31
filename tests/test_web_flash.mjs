// web/flash.js against a simulated bootloader. It follows docs/3c-plus.md, so it proves that the page does what the notes say,
// not that the notes are right.
import assert from "node:assert/strict";
import test from "node:test";
import Flash from "../web/flash.js";

const BASE = 0x6000;

class Bootloader {
  constructor(fault = {}) {
    Object.assign(this, { fault, flash: new Map(), erased: new Set(), log: [], replies: [], time: 0, finished: false, writes: 0 });
  }
  now() { return this.time; }
  async receive(ms) {
    const r = this.replies.shift();
    this.time += r ? 1 : ms;
    return r ?? null;
  }
  reply(op, address, status = 0, crc = 0) {
    const b = new Uint8Array(63), v = new DataView(b.buffer);
    b[0] = 5;
    v.setUint16(1, status, true);
    v.setUint16(3, op, true);
    v.setUint32(13, address, true);
    v.setUint16(17, crc, true);
    this.replies.push(b);
  }
  bytes(address, size) { return Uint8Array.from({ length: size }, (_, i) => this.flash.get(address + i) ?? 0xff); }
  async send(p) {
    assert.equal(p.length, 63);
    const v = new DataView(p.buffer);
    const [op, zero, count, crc, length, address] = [v.getUint16(1, true), v.getUint16(3, true), v.getUint16(5, true), v.getUint16(7, true), v.getUint32(9, true), v.getUint32(13, true)];
    const data = p.slice(17, 17 + count);
    assert.equal(p[0] + zero, 5);
    this.log.push(op);
    if (this.fault.silent) return;
    if (op === 0xc0) { assert.deepEqual([count, length, address, crc], [46, 48, 0, 0]); return this.reply(op, 0); }
    if (op === 7) { this.finished = true; if (!this.fault.quietEnd) this.reply(op, 0); return; }
    assert.ok(address >= BASE && address < 0x70000, "outside the app area");
    if (op === 0xc3) {
      assert.equal(crc, Flash.crc16(data));
      const w = new DataView(data.buffer);
      assert.deepEqual([count, w.getUint32(0, true), w.getUint32(4, true), w.getUint32(8, true)], [12, address, length, 0]);
      this.reply(4, address); // a late answer to something else
      return this.reply(op, address, 0, Flash.crc16(this.bytes(address, length)));
    }
    if (op === 4) {
      assert.deepEqual([address % 4096, count, length, crc], [0, 4096, 4096, 0]);
      for (let i = 0; i < 4096; i++) this.flash.delete(address + i);
      this.reply(op, address, 0x10);
      this.reply(op, address, 0x10);
      return this.reply(op, 0);
    }
    assert.equal(op, 3);
    assert.ok(count > 0 && count <= 46 && length === this.total && crc === Flash.crc16(data));
    this.writes++;
    if (this.writes === this.fault.refuse) return this.reply(op, address, 3);
    data.forEach((b, i) => { assert.ok(!this.flash.has(address + i), "written twice"); this.flash.set(address + i, b); });
    if (this.writes === this.fault.damage || this.fault.alwaysDamage) this.flash.set(address, data[0] ^ 1);
    if (this.writes !== this.fault.lose) this.reply(op, address);
  }
  async install(payload, onProgress) { this.total = payload.length; return Flash.run(this, payload, onProgress); }
}

const app = (size, seed = 1) => Uint8Array.from({ length: size }, () => (seed = (seed * 1103515245 + 12345) >>> 0) >>> 16);
const same = (b, payload) => assert.deepEqual(b.bytes(BASE, payload.length), payload);

const file = ({ size = 1024, product = 0x2066, address = BASE, version = 102, said = size } = {}) => {
  const f = new Uint8Array(28 + size), v = new DataView(f.buffer);
  [version, address, said, product].forEach((x, i) => v.setUint32(4 * i, x, true));
  return f;
};

test("CRC-16/MODBUS", () => assert.equal(Flash.crc16(Buffer.from("123456789")), 0x4b37));

test("tells update files apart", () => {
  assert.equal(Flash.parse(file()).name, "8BitDo's firmware 1.02");
  const ours = file({ version: 1 });
  ours.set(Buffer.from("OPEN"), 16);
  assert.deepEqual([Flash.parse(ours).name, Flash.parse(ours).payload.length], ["Open firmware 1", 1024]);
  for (const bad of [{ product: 0x2068 }, { product: 0x2072, address: 0x4000 }, { address: 0 }, { said: 512 }, { size: 1000 }, { size: 0 }, { size: 0x6a200 }]) {
    assert.throws(() => Flash.parse(file(bad)));
  }
  assert.throws(() => Flash.parse(new Uint8Array(10)));
  const pick = ({ device, filter }) => [device, filter.vendorId, filter.productId]; // each file only for its own bootloader
  assert.deepEqual(pick(Flash.parse(file())), ["controller", 0x2dc8, 0x2065]);
  assert.deepEqual(pick(Flash.parse(file({ product: 0x2069 }))), ["adapter", 0x2dc8, 0x2068]);
});

test("asks 8BitDo's adapter for its bootloader", async () => {
  const sent = [], sendReport = async (id, data) => sent.push([id, data.length, data[0], data[1], Math.max(...data.slice(2))]);
  await Flash.bootStockAdapter({ vendorId: 0x2dc8, productId: 0x207d, sendReport });
  assert.deepEqual(sent, [[0x81, 63, 0, 0x50, 0]]);
  assert.throws(() => Flash.bootStockAdapter({ vendorId: 0x2dc8, productId: 0x2066, sendReport }));
});

test("installs, checks and finishes", async () => {
  for (const size of [4096, 3 * 4096, 2 * 4096 + 1024]) { // stock files end within a sector
    const b = new Bootloader(), seen = [];
    assert.equal(await b.install(app(size), (p) => seen.push(p)), Math.ceil(size / 4096));
    same(b, app(size));
    assert.ok(b.finished && seen.at(-1) === 1 && seen.every((p, i) => i === 0 || p >= seen[i - 1]));
  }
});

test("goes on where it stopped", async () => {
  const b = new Bootloader({ refuse: 100 }), payload = app(3 * 4096);
  await assert.rejects(b.install(payload), /refused/);
  assert.equal(b.finished, false);
  b.log = [];
  assert.equal(await b.install(payload), 2);
  assert.equal(b.log.filter((op) => op === 4).length, 2);
  same(b, payload);
});

test("repeats a sector that was damaged or not answered", async () => {
  for (const fault of [{ damage: 30 }, { lose: 95 }]) {
    const b = new Bootloader(fault);
    await b.install(app(8192));
    same(b, app(8192));
    assert.equal(b.log.filter((op) => op === 4).length, 3);
  }
});

test("never finishes a bad update", async () => {
  const b = new Bootloader({ alwaysDamage: true });
  await assert.rejects(b.install(app(8192)), /could not be written/);
  assert.equal(b.finished, false);
  const dead = new Bootloader({ silent: true });
  await assert.rejects(dead.install(app(512)), /does not answer/);
  assert.deepEqual(dead.log, [0xc0, 0xc0, 0xc0]); // nothing erased
  await assert.rejects(new Bootloader().install(app(0x6a200)), /too large/);
});

test("a restart without an answer is fine", async () => {
  await new Bootloader({ quietEnd: true }).install(app(512));
});
