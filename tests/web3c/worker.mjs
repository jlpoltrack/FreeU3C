// A thread of tests/test_web_flash3c.mjs: takes one task after the other, as [name, ...arguments], and answers each with its result.
import assert from "node:assert/strict";
import { spawn } from "node:child_process";
import { createInterface } from "node:readline";
import { parentPort, workerData } from "node:worker_threads";
import Real from "../../web/flash3c.js";
import { bench, BLOCK, BRIDGE, Clock, COMPOSITE, Device, FULL, HOLE, filled, load, madePins, madeTarget, noise, Pad, STOCK, staged, TEMPLATE, UCODE, V101, yes } from "./bench.mjs";

const { folder, made } = workerData;

// tests/web3c_bridge.py serve: the tool, and the emulated bootloader of tests/test_second_session.py. One process for all tasks of this thread.
class Bridge {
  constructor() {
    this.process = spawn("python3", [BRIDGE, "serve", folder], { stdio: ["pipe", "pipe", "inherit"] });
    this.lines = createInterface({ input: this.process.stdout })[Symbol.asyncIterator]();
  }
  async ask(...words) {
    this.process.stdin.write(`${words.join(" ")}\n`);
    const { value, done } = await this.lines.next();
    assert.ok(!done, "the emulator stopped");
    return JSON.parse(value);
  }
  async take(f) {
    const got = await this.ask(Buffer.from(f).toString("hex"));
    return { ...got, replies: got.replies.map((r) => Buffer.from(r, "hex")) };
  }
}
let bridge = null;

async function compare(kind, n, ...args) {
  const name = `${kind} at ${n}`;
  bridge ??= new Bridge();
  const want = await bridge.ask("run", kind, n, ...args);
  await bridge.ask("pad", kind, n, ...args); // a new one
  const clock = new Clock(), F = load(madePins(made), clock), device = new Device(clock, bridge);
  const target = await madeTarget(F, folder, args[0] === "ours");
  const run = async () => F.install(await F.hidLink(device, device.hid), target, null, yes);
  const error = await run().then(() => null, (e) => e);
  assert.deepEqual(device.sent, want.frames, name);
  assert.equal(error === null, want.code === 0, `${name}: ${error?.detail} / ${want.code}`);
  assert.equal((await bridge.ask("state")).installed, want.installed, name);
  if (error) {
    const state = /install command was sent/.test(want.code) ? "installing" : /not complete/.test(want.code) ? "incomplete" : "untouched";
    assert.equal(error.state, state, name);
    await bridge.ask("reconnect");
    device.opened = false;
    await run();
    assert.ok((await bridge.ask("state")).installed, `${name}, second run`);
  }
}

const STAGES = {
  "V1.00": [STOCK.slice(28), 100], "V1.01": [staged(...V101), 101], "ultimate3c over V1.00": [Real.encipher(COMPOSITE), 100],
  "an older ultimate3c-full": [staged([0, filled(noise(30000, 8))]), 100],
};

// Breaks off after block `first`, `first + step` and so on, until the install is over before. Returns the first block that it never reached.
async function breaks(name, first, step) {
  const [stage, version] = STAGES[name];
  const wholeIn = (pad) => {
    const now = Real.decipher(pad.stage);
    return [HOLE, 0x18bbc, 0x18bc4].some((at) => Buffer.compare(now.slice(at, at + 7988), UCODE) === 0);
  };
  for (let stop = first; ; stop += step) {
    let erases = 0;
    let broke = false;
    const pad = new Pad({ stage: stage.slice(), version, fault: (n, cmd) => {
      if (cmd === 4) erases++;
      if (cmd === 4) return (p) => assert.ok(wholeIn(p), `${name}, erase ${erases}`);
      broke ||= cmd === 3 && erases === stop; // in the middle of this block
      return broke ? "unplug" : n % 97 === 0 && cmd === 3 ? "lost" : null; // and now and then a block that is started again
    } });
    const go = async () => {
      const b = await bench(pad), link = await b.connect();
      await b.F.install(link, await b.F.makeTarget(null, await b.F.complete(TEMPLATE, await b.F.readMicrocode(link))), null, yes);
    };
    await go().then(() => assert.ok(!broke), (e) => assert.ok(broke && e.state === "incomplete", e.stack));
    const over = !broke;
    if (broke) {
      pad.fault = (n, cmd) => (cmd === 4 ? (p) => assert.ok(wholeIn(p), `${name}, second run after ${stop}`) : null);
      await go();
    }
    assert.deepEqual(pad.installed, staged([0, FULL]));
    if (name.startsWith("an older")) assert.ok(!pad.erased.includes(HOLE) && !pad.erased.includes(HOLE + BLOCK));
    if (over) return stop;
  }
}

const tasks = { compare, breaks };
parentPort.on("message", async ([name, ...args]) => {
  parentPort.postMessage(await tasks[name](...args) ?? null);
});
