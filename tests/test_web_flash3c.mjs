// web/flash3c.js against tools/pad_flash.py, against the emulated bootloader of the Python tests, and against a small one in here.
// All files are made up. It proves that the page does what the tool does, not that a pad behaves like the emulator.
import assert from "node:assert/strict";
import { execFileSync, spawnSync } from "node:child_process";
import { mkdtempSync, readFileSync, rmSync } from "node:fs";
import { availableParallelism, tmpdir } from "node:os";
import { join } from "node:path";
import test, { after } from "node:test";
import { Worker } from "node:worker_threads";
import Flash from "../web/flash.js";
import Real from "../web/flash3c.js";
import { bench, BLOB, BLOCK, boot, BRIDGE, Clock, COMPOSITE, Device, filled, FULL, HOLE, IMAGE, load, madePins, madeTarget, noise, Pad, pinOf, PINS, PLAIN, sha, SIZE, SOURCE, staged, STOCK, STOCK_101, TEMPLATE, UCODE, updateFile, V101, yes } from "./web3c/bench.mjs";

const python = !spawnSync("python3", ["--version"]).error;
const needsPython = { skip: !python && "needs python3" };
const bridge = (...args) => execFileSync("python3", [BRIDGE, ...args.map(String)], { encoding: "utf8", maxBuffer: 1 << 26 });

const fresh = (b) => Object.assign(b.pad, { fault: () => null, log: [], erased: [] });
const inOrder = (log) => log.filter((c, i) => c !== log[i - 1]);

// Every error that reaches the page: short, one line, with a code and a state.
async function fails(promise, code, state) {
  const e = await promise.then(() => assert.fail("did not fail"), (x) => x);
  assert.equal(e.code, code, e.stack);
  assert.ok(e.message.length <= 70 && !e.message.includes("\n"), e.message);
  assert.equal(e.state, state, e.message);
  return e;
}

/* The same as the tool */

test("reads with the frames of tools/pad_read.py", needsPython, async () => {
  const b = await bench(new Pad({ stage: STOCK.slice(28) }));
  await b.F.readMicrocode(await b.connect());
  assert.deepEqual(b.device.sent.slice(-250), JSON.parse(bridge("read", 0x18bbc, 7988)));
});

test("the pins and limits are those of the Python tools", needsPython, () => {
  const want = JSON.parse(bridge("pins"));
  const ours = Object.fromEntries([...SOURCE.match(/const OURS = \{(.*?)\};/s)[1].matchAll(/"?([\w-]+)"?: "([0-9a-f]*)"/g)].map((m) => [m[1], m[2]]));
  assert.deepEqual(ours, want.ours);
  assert.deepEqual([pinOf("STOCK"), pinOf("STOCK_101"), pinOf("sha")], [want.stock, want.stock101, want.microcode]);
  const number = (name) => Number(SOURCE.match(new RegExp(`\\b${name}(?: =|:) (0x[0-9a-f]+|\\d+)`))[1]);
  assert.deepEqual([number("at"), number("size"), number("OURS_END"), number("SIZE"), number("TRIES")],
    [want.places["v1.00"], want.microcodeSize, want.oursEnd, want.size, want.tries]);
  for (const name of ["steady", "erase", "write", "install", "settle", "crc"]) assert.equal(number(name), 1000 * want[name], name);
  assert.deepEqual(SOURCE.match(/APP_ENTRY = \[(.*?)\]/)[1].split(", ").map(Number), want.entry);
});

const folder = python ? mkdtempSync(join(tmpdir(), "flash3c-")) : null;
after(() => folder && rmSync(folder, { recursive: true }));
const made = python ? JSON.parse(bridge("files", folder)) : null;

// Runs the tasks of web3c/worker.mjs in as many threads as there are CPUs, and returns their results. The first that fails ends it.
async function inThreads(tasks) {
  const left = [...tasks.entries()], threads = [], results = [];
  try {
    await Promise.all(Array.from({ length: Math.min(availableParallelism(), tasks.length) }, () => new Promise((resolve, reject) => {
      const thread = new Worker(new URL("./web3c/worker.mjs", import.meta.url), { workerData: { folder, made } });
      const next = () => {
        if (!left.length) return resolve();
        const [i, task] = left.shift();
        thread.once("message", (result) => { results[i] = result; next(); });
        thread.postMessage(task);
      };
      threads.push(thread);
      thread.on("error", reject).on("exit", (code) => reject(new Error(`thread ended: ${code}`)));
      next();
    })));
  } finally { await Promise.all(threads.map((t) => t.terminate())); }
  assert.equal(Object.keys(results).length, tasks.length);
  return results;
}

test("byte for byte what the tool's dry run shows, and refuses all else", needsPython, async () => {
  for (const args of [["ours"], [], ["full"], ["ours", "--stage-only"]]) {
    const shown = bridge("dry", folder, ...args).split("\n").filter((l) => / 81 05 /.test(l)).map((l) => l.slice(22).replaceAll(" ", "").padEnd(128, "0"));
    const clock = new Clock(), F = load(madePins(made), clock), pad = new Pad({ stage: STOCK.slice(28) }), device = new Device(clock, pad); // every block differs
    await F.install(await F.hidLink(device, device.hid), await madeTarget(F, folder, args[0] === "full" ? "full" : args[0] === "ours"), null, { ...yes, stageOnly: args.includes("--stage-only") });
    assert.equal(shown.length, 2 + 29 * 94 + (args.includes("--stage-only") ? 0 : 2));
    assert.deepEqual(device.sent, shown);
  }
});

test("the same run as the tool on the Python tests' bootloader, with any one fault", { ...needsPython, timeout: 600000 }, async () => {
  const last = 2 + 29 * 94 + 2; // frames of a full run
  const cases = [["none", 0, "ours"], ["none", 0]];
  for (const kind of ["lost", "nothing", "status", "unplug", "unplug_after"]) for (const n of [1, 2, 5, 32, 33, 80, 123, 125, last - 1, last]) cases.push([kind, n, "ours"]);
  await inThreads(cases.map((c) => ["compare", ...c]));
});

/* The run by itself */

test("installs, and goes back to v1.00 with only the blocks that differ", async () => {
  const b = await bench(), seen = [];
  assert.deepEqual(await b.F.install(await b.connect(), b.ours, (part, phase) => seen.push([part, phase]), yes), { written: 29, restarted: true });
  assert.deepEqual(b.pad.installed, Real.encipher(COMPOSITE));
  assert.deepEqual(inOrder(b.pad.log).slice(0, 7), [8, 0xc0, 0xc3, 4, 3, 0xc3, 4]);
  assert.deepEqual(b.pad.log.slice(-31), [...Array(29).fill(0xc3), 0xc4, 7]); // all blocks once more, then the install
  assert.ok(seen.every(([p], i) => p >= (seen[i - 1]?.[0] ?? 0)) && seen.at(-1)[0] === 1);
  assert.deepEqual([...new Set(seen.map((s) => s[1]))], ["waiting", "checking", "writing", "verifying", "installing"]);
  fresh(b);
  const asked = [];
  assert.deepEqual(await b.F.install(await b.connect(), b.back, null, { confirm: (w) => asked.push(w) === 1 }), { written: 3, restarted: true });
  assert.deepEqual([b.pad.erased, b.pad.installed], [[0, 0x1000, 0x2000], Real.encipher(PLAIN)]);
  assert.deepEqual(asked, [{ name: "v1.00", ours: false, blocks: 29, differing: [0, 0x1000, 0x2000] }]);
  fresh(b);
  assert.deepEqual(await b.F.install(await b.connect(), b.back, null, yes), { written: 0, restarted: true }); // nothing to write, but installed, as the tool does
  assert.deepEqual(inOrder(b.pad.log), [8, 0xc0, 0xc3, 0xc4, 7]);
});

test("the complete image goes without v1.00, with blank flash after it", async () => {
  const b = await bench(), full = await b.F.checkImage(FULL), want = new Uint8Array(SIZE).fill(0xff);
  want.set(FULL);
  const target = await b.F.makeTarget(null, full);
  assert.deepEqual(await b.F.install(await b.connect(), target, null, yes), { written: 7, restarted: true }); // staging was blank
  assert.deepEqual(b.pad.installed, Real.encipher(want));
  fresh(b);
  assert.deepEqual(await b.F.install(await b.connect(), b.ours, null, yes), { written: 29, restarted: true }); // and over it, the kind that needs v1.00
  assert.deepEqual(b.pad.installed, Real.encipher(COMPOSITE));
  await assert.rejects(b.F.makeTarget(null, b.image));
  await assert.rejects(b.F.makeTarget(null));
  await assert.rejects(b.F.makeTarget(b.stock, full)); // not mixed up
});

test("the microcode from the pad's staging area makes our complete image, whichever version left it there", async () => {
  for (const [name, stage, version] of [["V1.00", STOCK.slice(28), 100], ["V1.01", staged(...V101), 101], ["ours", staged([0, filled(noise(30000, 8))]), 100],
    ["V1.00, begun to be overwritten", staged([0, PLAIN], [0, IMAGE]), 100], ["one place damaged", staged([HOLE, noise(7988, 3)], [0x18bc4, UCODE]), 101]]) {
    const b = await bench(new Pad({ stage, version })), link = await b.connect(), phases = new Set();
    const microcode = await b.F.readMicrocode(link, { onProgress: (p, phase) => phases.add(phase) });
    assert.deepEqual([[...phases], new Set(b.pad.log)], [["reading"], new Set([8, 5])], name); // nothing else was sent
    const target = await b.F.makeTarget(null, await b.F.complete(TEMPLATE, microcode));
    phases.clear();
    await b.F.install(link, target, (p, phase) => phases.add(phase), yes);
    assert.deepEqual(b.pad.installed, staged([0, FULL]), name);
    assert.ok(!phases.has("waiting") && phases.has("verifying"), name); // it has just answered 250 times
  }
});

test("no microcode in staging: says what to do, and writes nothing", async () => {
  const wrong = PLAIN.slice();
  wrong[BLOB + 5000] ^= 1;
  for (const stage of [null, Real.encipher(wrong), staged([0, IMAGE]), staged([0x18bbc, UCODE.slice(0, 4000)])]) {
    const b = await bench(new Pad({ stage })), before = b.pad.stage.slice();
    const e = await fails(b.F.readMicrocode(await b.connect()), "no-microcode", "untouched");
    assert.match(e.message, /Update via 8BitDo first/);
    assert.deepEqual([b.pad.stage, new Set(b.pad.log)], [before, new Set([8, 5])]);
  }
  const { F, stock } = await bench();
  await F.makeTarget(null, await F.complete(TEMPLATE, await F.microcodeOf(stock))); // from a file: not on the page any more
  const later = await F.checkStock(STOCK_101, { microcodeOnly: true }); // V1.01 will do for that, and for nothing else
  assert.deepEqual([(await F.checkStock(STOCK, { microcodeOnly: true })).name, later.name], ["8BitDo's V1.00", "8BitDo's V1.01"]);
  await F.makeTarget(null, await F.complete(TEMPLATE, await F.microcodeOf(later)));
  await fails(F.checkStock(STOCK_101), "wrong-file", undefined);
  await fails(F.makeTarget(later), "wrong-file", undefined);
  await fails(F.makeTarget(later, await F.checkImage(IMAGE)), "wrong-file", undefined);
  await assert.rejects(F.complete(noise(20001, 6), await F.microcodeOf(stock))); // not the pinned image
  await assert.rejects(F.complete(TEMPLATE, UCODE));
});

test("an install that breaks off after any block leaves a whole microcode in staging, and the second run finishes", { timeout: 600000 }, async () => {
  const names = ["V1.00", "V1.01", "ultimate3c over V1.00", "an older ultimate3c-full"];
  const over = await inThreads(names.flatMap((name) => [["breaks", name, 1, 2], ["breaks", name, 2, 2]])); // odd blocks, even blocks
  names.forEach((name, i) => assert.ok(Math.min(over[2 * i], over[2 * i + 1]) > 5, name));
});

test("reading: a lost answer is asked again, and an answer for another place is not taken", async () => {
  const b = await bench(new Pad({ stage: STOCK.slice(28), fault: (n) => (n === 40 ? "lost" : n === 60 ? "status" : null) }));
  await b.F.readMicrocode(await b.connect());
  const c = await bench(new Pad({ stage: STOCK.slice(28), fault: (n) => (n > 40 ? "unplug" : null) }));
  await fails(c.F.readMicrocode(await c.connect()), "gone", "untouched");
  const d = await bench(new Pad({ stage: STOCK.slice(28) })), take = d.pad.take.bind(d.pad);
  d.pad.take = async (f) => {
    const got = await take(f);
    if (f[2] === 5) new DataView(got.replies[0].buffer).setUint32(14, 0, true);
    return got;
  };
  await fails(d.F.readMicrocode(await d.connect()), "silent", "untouched");
});

test("stays inside the app: no other address is ever sent", async () => {
  const b = await bench();
  await b.F.install(await b.connect(), b.ours, null, yes);
  const writes = b.device.sent.map((f) => Buffer.from(f, "hex")).filter((f) => f[2] === 3 || f[2] === 4);
  const end = Math.max(...writes.map((f) => 0x01018000 + f.readUInt32LE(14) + (f[2] === 4 ? BLOCK : f.readUInt16LE(6))));
  assert.equal(writes.length, 29 * 91);
  assert.equal(end, 0x01035000); // saved data starts at 0x01050000
});

test("the check writes nothing, and the pad can be restarted", async () => {
  const b = await bench(new Pad({ stage: STOCK.slice(28) })), before = b.pad.stage.slice(), link = await b.connect();
  assert.deepEqual(await b.F.check(link, b.ours), { version: 100, blocks: 29, differing: [0, 0x1000, 0x2000] });
  assert.deepEqual(await b.F.check(link, b.back), { version: 100, blocks: 29, differing: [] });
  assert.deepEqual([[...new Set(b.pad.log)], b.pad.stage], [[8, 0xc0, 0xc3], before]);
  assert.equal(link.log().match(/ > 81 05/g).length, 62);
  fresh(b);
  assert.equal(await b.F.restart(link), true);
  assert.deepEqual([b.pad.log, b.pad.stage], [[8, 7], before]);
});

test("whether the pad left boot mode: it answered or went away", async () => {
  for (const [kind, left] of [["lost", true], ["unplug", true], ["unplug_after", true], ["nothing", false], ["status", false]]) {
    const pad = new Pad({ fault: (n, cmd) => (cmd === 7 ? kind : null) }), take = pad.take.bind(pad);
    if (kind === "status") pad.take = async (f) => ({ ...await take(f), gone: false }); // refused, and still there
    const b = await bench(pad);
    assert.deepEqual(await b.F.install(await b.connect(), b.ours, null, yes), { written: 29, restarted: left }, kind);
    b.device.opened = false;
    assert.equal(await b.F.restart(await b.connect()), left, kind);
    assert.equal(b.pad.log.filter((c) => c === 7).length, 2); // once each
  }
});

test("without a yes, or with stageOnly, nothing is installed", async () => {
  const b = await bench();
  for (const confirm of [() => false, () => undefined, () => 1]) await fails(b.F.install(await b.connect(), b.ours, null, { confirm }), "cancelled", "untouched");
  await fails(b.F.install(await b.connect(), b.ours), "bug", undefined);
  assert.deepEqual(b.pad.erased, []);
  await b.F.install(await b.connect(), b.ours, null, { ...yes, stageOnly: true });
  assert.ok(!b.pad.log.includes(0xc4) && !b.pad.log.includes(7));
  assert.deepEqual(b.pad.stage, Real.encipher(COMPOSITE));
});

test("goes on after a break", async () => {
  const b = await bench(new Pad({ fault: (n) => (n === 1000 ? "unplug" : null) }));
  const e = await fails(b.F.install(await b.connect(), b.ours, null, yes), "gone", "incomplete");
  assert.match(e.detail, /disconnected/);
  const done = b.pad.erased.length - 1;
  assert.ok(done > 5 && !b.pad.log.includes(0xc4));
  fresh(b);
  assert.deepEqual(await b.F.install(await b.connect(), b.ours, null, yes), { written: 29 - done, restarted: true });
  assert.deepEqual(b.pad.installed, Real.encipher(COMPOSITE));
});

test("a pad that goes away ends the run at once, also between two frames", async () => {
  const b = await bench(), link = await b.connect(); // while it only waits
  const run = b.F.install(link, b.ours, null, yes);
  b.clock.set(() => b.device.leave(), 5000);
  await fails(run, "gone", "untouched");
  assert.deepEqual([b.pad.log, b.clock.time], [[], 5000]);
  await fails(b.F.check(link, b.ours), "gone", "untouched"); // the old link stays closed
  b.pad.fault = (n, cmd) => (cmd === 4 ? "unplug_after" : null);
  await fails(b.F.install(await b.connect(), b.ours, null, yes), "gone", "incomplete");
  assert.equal(b.pad.log.at(-1), 4);
});

test("no reply, or a frame that never goes out, gives an error in time", async () => {
  const b = await bench(new Pad({ fault: () => "nothing" }));
  const silent = await fails(b.F.check(await b.connect(), b.ours), "silent", "untouched");
  assert.match(silent.detail, /no reply/);
  assert.deepEqual(b.pad.log, [8, 8, 8]);
  assert.ok(b.clock.time < 4000);
  b.pad.fault = (n, cmd) => (cmd === 3 ? "nothing" : null);
  await fails(b.F.install(await b.connect(), b.ours, null, yes), "silent", "incomplete");
  assert.deepEqual(b.pad.erased, [0, 0, 0]);
  const start = b.clock.time;
  Object.assign(fresh(b), { fault: (n, cmd) => (cmd === 4 ? "stuck" : null) });
  const link = await b.connect();
  await fails(b.F.install(link, b.ours, null, yes), "gone", "incomplete");
  assert.equal(b.pad.log.filter((c) => c === 4).length, 1); // whether it still goes out is unknown, so nothing follows
  assert.ok(b.clock.time - start < 25000);
  await fails(b.F.check(link, b.ours), "gone", "untouched");
  b.device.opened = false;
  b.device.open = () => new Promise(() => {});
  await fails(b.connect(), "open", undefined);
});

test("a block that stays wrong is never installed", async () => {
  const b = await bench(new Pad({ fault: (n, cmd) => (cmd === 3 ? (p) => { p.stage[5] = 0; } : null) }));
  const e = await fails(b.F.install(await b.connect(), b.ours, null, yes), "checksum", "incomplete");
  assert.match(e.detail, /offset 0x00000: checksum after writing/);
  assert.deepEqual([b.pad.erased, b.pad.log.includes(0xc4), b.pad.log.includes(7)], [[0, 0, 0], false, false]);
});

test("a block that goes wrong later is found before the install", async () => {
  const b = await bench(new Pad({ fault: (n, cmd) => (cmd === 4 && n > 2000 ? (p) => { p.stage[5] = 0; } : null) }));
  const e = await fails(b.F.install(await b.connect(), b.ours, null, yes), "checksum", "incomplete");
  assert.match(e.detail, /right before, wrong now: 0x00000/);
  assert.ok(!b.pad.log.includes(0xc4));
});

test("a write without effect stops after one erase", async () => {
  const b = await bench(new Pad({ fault: (n, cmd) => (cmd === 3 ? (p) => p.stage.set(p.blank) : null) }));
  const e = await fails(b.F.install(await b.connect(), b.ours, null, yes), "checksum", "hidden");
  assert.match(e.detail, /blank would be/);
  assert.deepEqual(b.pad.erased, [0]);
  assert.ok(!b.pad.log.includes(0xc4));
});

test("an install command without a good answer is not repeated", async () => {
  for (const kind of ["lost", "status", "unplug_after"]) {
    const b = await bench(new Pad({ fault: (n, cmd) => (cmd === 0xc4 ? kind : null) }));
    await fails(b.F.install(await b.connect(), b.ours, null, yes), kind === "lost" ? "silent" : kind === "status" ? "refused" : "gone", "installing");
    assert.equal(b.pad.log.filter((c) => c === 0xc4).length, 1);
    assert.equal(b.pad.log.at(-1), 0xc4);
  }
});

/* The right pad and the right file */

test("another device gets nothing, or only the first question", async () => {
  const text = [];
  for (const ids of [{ productId: 0x2065 }, { productId: 0x2068 }, { productId: 0x2066 }, { productId: 0x3208 }, { vendorId: 0x1209 }]) {
    const b = await bench(new Pad(), ids);
    text.push((await fails(b.connect(), "wrong-device", undefined)).message);
    assert.deepEqual([b.device.sent, b.device.opened], [[], false]);
  }
  assert.deepEqual(text.slice(0, 4), ["Found: Ultimate 3C+. Chosen: Ultimate 3C.", "Found: Ultimate 3C+ adapter. Chosen: Ultimate 3C.",
    "Found: Ultimate 3C+. Chosen: Ultimate 3C.", "Found: another device. Chosen: Ultimate 3C."]);
  await fails((await bench(new Pad(), { productId: 0x2089 })).connect(), "not-boot", undefined);
  await fails((await bench(new Pad(), { collections: [{ ...boot[0], outputReports: [{ reportId: 5 }] }] })).connect(), "wrong-device", undefined);
  for (const step of ["check", "install", "restart"]) {
    const b = await bench(new Pad({ product: 0x600f })), link = await b.connect();
    const run = step === "restart" ? b.F.restart(link) : step === "check" ? b.F.check(link, b.ours) : b.F.install(link, b.ours, null, yes);
    assert.equal((await fails(run, "wrong-device", "untouched")).message, "Found: Ultimate 2 Bluetooth. Chosen: Ultimate 3C.");
    assert.deepEqual(b.pad.log, [8]);
  }
});

test("another version only when asked for", async () => {
  for (const version of [101, 0xffffffff]) {
    const b = await bench(new Pad({ version }));
    await fails(b.F.install(await b.connect(), b.ours, null, yes), "version", "untouched");
    assert.deepEqual(b.pad.log, [8, 0xc0]);
    assert.deepEqual(await b.F.install(await b.connect(), b.ours, null, { ...yes, anyVersion: true }), { written: 29, restarted: true });
  }
});

test("the two pads' modules don't take each other's things", async () => {
  const b = await bench(), link = await b.connect();
  b.F.checkDevice({ vendorId: 0x2dc8, productId: 0x2065 }, "controller");
  b.F.checkDevice({ vendorId: 0x2dc8, productId: 0x2068 }, "adapter");
  assert.throws(() => b.F.checkDevice(b.device, "controller"), { message: "Found: Ultimate 3C. Chosen: Ultimate 3C+." });
  assert.throws(() => b.F.checkDevice(b.device, "toaster"), { code: "wrong-device" });
  assert.throws(() => Flash.parse(STOCK), /another device/);
  await assert.rejects(Flash.run(link, new Uint8Array(4096))); // no such link for the 3C+
  assert.throws(() => Flash.hidLink(b.device), /not a 3C\+/);
  await fails(b.F.check({ device: b.device }, b.ours), "wrong-device", undefined);
  assert.deepEqual(b.device.sent, []);
  const plus = await fails(b.F.checkStock(updateFile(noise(1024, 3), 0x2066)), "wrong-file", undefined);
  assert.equal(plus.message, "This file is for: Ultimate 3C+. Chosen: Ultimate 3C.");
  await fails(b.F.checkImage(updateFile(noise(1024, 3), 0x2069)), "wrong-file", undefined);
});

test("only the pinned files", async () => {
  const b = await bench(), changed = STOCK.slice(), ours = IMAGE.slice();
  changed[5000] ^= 1;
  ours[5000] ^= 1;
  for (const bad of [changed, STOCK.slice(0, -1), new Uint8Array(0), IMAGE]) await fails(b.F.checkStock(bad), "wrong-file", undefined);
  for (const bad of [ours, STOCK, new Uint8Array(0)]) await fails(b.F.checkImage(bad), "wrong-file", undefined);
  await fails(Real.checkStock(STOCK), "wrong-file", undefined); // the module as shipped knows neither of these files
  await fails(Real.checkImage(IMAGE), "wrong-file", undefined);
  assert.equal((await b.F.checkImage(IMAGE.buffer)).name, "ultimate3c");
  for (const forged of [{ ...b.ours }, null, new Uint8Array(SIZE)]) await fails(b.F.install(await b.connect(), forged, null, yes), "wrong-file", undefined);
  await fails(b.F.makeTarget({ ...b.stock }, b.image), "wrong-file", undefined);
  await fails(b.F.makeTarget(b.stock, b.stock), "wrong-file", undefined);
  await fails(b.F.checkImage("x"), "wrong-file", undefined);
  assert.deepEqual(b.device.sent, []);
});

test("a pinned image still has to fit, and the radio part to be there", async () => {
  const long = noise(0x10001, 5), noEntry = noise(4096, 6);
  long.set(IMAGE.slice(0, 4));
  for (const bad of [long, noEntry]) {
    const F = load([PINS[0], [PINS[1][0], await sha(bad)], PINS[2]], new Clock());
    await fails(F.checkImage(bad), "wrong-file", undefined);
  }
  const F = load(PINS.slice(0, 2), new Clock()); // looks for the real microcode
  await fails(F.checkStock(STOCK).then(async (s) => F.makeTarget(s, await F.checkImage(IMAGE))), "wrong-file", undefined);
});

test("one step at a time, and a fault in the page's progress stops nothing", async () => {
  const b = await bench(), link = await b.connect();
  const first = b.F.install(link, b.ours, () => { throw new Error("page"); }, yes);
  await fails(b.F.install(link, b.back, null, yes), "busy", undefined);
  assert.equal((await first).written, 29);
});

test("the firmware that comes with the page is the pinned one, or none", async () => {
  const template = readFileSync(new URL("../web/ultimate3c-template.js", import.meta.url), "utf8").match(/ULTIMATE3C_TEMPLATE = "(.*)"/)[1];
  if (template) { // all ours: tests/test_no_microcode.py. A new build: put its hash here
    const bytes = Buffer.from(template, "base64");
    assert.deepEqual([bytes.length, await sha(bytes)], [Real.HOLE, "3924817f6b176e2a38c9f850382074e8beac825c48504e36b031372695810119"]);
  }
});
