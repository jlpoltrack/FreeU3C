// Flashes the Ultimate 3C Bluetooth (81/80NF) in boot mode, with the frames, order and checks of tools/pad_flash.py: change both
// together. tests/test_web_flash3c.mjs compares them. Facts: docs/3c-facts.md, "Boot mode"; risks: docs/flash-plan.md.
// 8BitDo's file is never shipped. The page doesn't ask for it either (owner, 2026-12-31): what needs it here is for the tests against the tool.
const Flash3C = (() => {
  const VENDOR = 0x2dc8, BOOT = 0x2088, PRODUCT = 0x2089;
  const OUT = 0x81, IN = 0x02;
  const FRAME = 64, HEAD = 18, CHUNK = 46, BLOCK = 0x1000, SIZE = 0x1d000, READ_CHUNK = 32; // a frame counts the report ID. Offsets count from the app's start
  const HEADER = 28, OURS_END = 0x10000; // the radio microcode's flash window starts there
  const WRITE = 3, ERASE = 4, READ = 5, RESET = 7, IDENTIFY = 8, VERSION = 0xc0, CRC = 0xc3, INSTALL = 0xc4;
  const V100 = 100, V101 = 101, INSTALL_MAGIC = 0x20240306;
  const TRIES = 3;
  const MS = { ask: 1000, crc: 3000, erase: 3000, write: 1000, install: 3000, settle: 1000, steady: 16000, send: 3000, open: 10000, leave: 3000, grace: 20 };

  // SHA-256, as in tools/pad_flash.py and pad_read.py. Any other file is refused.
  const STOCK = "33ca65675c1846471c143de918e6c946177f34087bdcaabc6aaae5e59cee3015";
  const STOCK_101 = "312a9ef393af1b207dd77a12532a3b11bc2a385ba7ef7201af5e66013a98f919"; // only as a source of the microcode
  const OURS = {
    console: "18e611734f08c2fd7c2cf8f05cee08635c8d623f780f84ba02eaea92e577f665",
    bringup: "175be7fbb1b20b2efc93c9c6e9d70fa011a3c5a312b6870751e14b0aa3c17f2e",
    stages: "70639944aa96581c75d648210044a3cb667a47412934b9ee4d185876b2857342",
    storetest: "4bf7e7fbd1ad9ce8e776fb238fd6115c2c5a8356c2f3657693dd9109e7d48f53",
    trial: "9c061ae9b6ab48d968ec69a8b60a2550423fceacfa658b779e1f23ab1e9ecc32",
    ultimate3c: "9faf8a6277a54ccf03ffc5f30eefd2b0b7b048197a9ec02e31c17f040389f13e",
    "ultimate3c-full": "51e70c0c90229fb591c04f7e4bb31a2cfefd9f6c0a1a314fdc32bc9ec6d1366d",
  };
  const COMPLETE = "ultimate3c-full"; // holds the radio microcode, so it goes without v1.00. Private: never in git or on a public page
  const APP_ENTRY = [0x59, 0x48, 0x00, 0x47];
  const MICROCODE = { at: 0x18bbc, at101: 0x18bc4, size: 7988, sha: "2cc9b7149ff2b6ae" }; // where v1.00 and v1.01 have it, and the start of its hash
  // Where staging may hold it: our complete image (app.ld), v1.00, v1.01. Ours has it in two blocks of its own, before the others. So a run
  // that breaks off always leaves one whole copy: ours is written before theirs is erased, and between two of ours those blocks stay.
  const HOLE = 0xe000, PLACES = [HOLE, MICROCODE.at, MICROCODE.at101];

  const PRODUCTS = {
    0x2089: "Ultimate 3C", 0x2066: "Ultimate 3C+", 0x2069: "Ultimate 3C+ adapter", 0x208c: "Ultimate 3C Wireless",
    0x600f: "Ultimate 2 Bluetooth", 0x301a: "Ultimate 2C Bluetooth",
  };
  const CHOICES = { // what can be chosen on the page: the USB product of its boot mode
    "3c": { boot: BOOT, name: "Ultimate 3C" },
    controller: { boot: 0x2065, name: "Ultimate 3C+" },
    adapter: { boot: 0x2068, name: "Ultimate 3C+ adapter" },
  };

  const hex = (n, digits = 4) => `0x${n.toString(16).padStart(digits, "0")}`;
  const dump = (bytes) => Array.from(bytes, (b) => b.toString(16).padStart(2, "0")).join(" ");
  const view = (b) => new DataView(b.buffer, b.byteOffset, b.length);

  // message: one short line for the user. detail: what happened, for a report. code: for the page.
  function problem(code, message, detail = "", cause = undefined) {
    return Object.assign(new Error(message, { cause }), { code, detail });
  }
  const gone = (detail, cause) => problem("gone", "The pad is gone. Hold L1 + R1, plug it in, and start again.", detail, cause);
  const mismatch = (there, chosen) => problem("wrong-device", `Found: ${there}. Chosen: ${chosen}.`);

  /* Files */

  function crc16(bytes) { // CRC-16/MODBUS
    let crc = 0xffff;
    for (const b of bytes) {
      crc ^= b;
      for (let i = 0; i < 8; i++) crc = crc & 1 ? (crc >> 1) ^ 0xa001 : crc >> 1;
    }
    return crc;
  }

  async function sha256(bytes) {
    if (!globalThis.crypto?.subtle) throw problem("browser", "Open this page over https or from a file, in Chrome or Edge.");
    return dump(new Uint8Array(await crypto.subtle.digest("SHA-256", bytes))).replaceAll(" ", "");
  }

  // The .dat cipher, only the way in. From 8CryptDo, https://github.com/aeromodes/8cryptdo
  // SPDX-FileCopyrightText: 2026 AeroModes <mail@aeromod.es>, SPDX-License-Identifier: MIT (third_party/cryptdo8/LICENSE)
  const SEEDS = (
    "f42850c33071722a848d0dd75b3e56ef3ad3510a0147417a886c12ae3c9c5dd32d6e615bd68b5bccd3e32d48c15ba3425e544d90af307a7405a85e0b53b4c56a" +
    "db566f88367e38144e53184e2227002477054fd042ae71c55004bff01e713330f02a470b41422ea056ec424f79821361d7c30dc815525537a2b94e967243a00a" +
    "c620ed93e24f82dc0be4240b7118dd34f0d2e4067f07f800327bdb9c547afcc28835539a320df492e6ec26bc6fc3a9c800e9c11bd224199a24841f47ce362f14" +
    "997268016c865c3382740e1ff5f6885f02b3960539bcdbbd9e2ded7d5968e436a8dd19815b9a93f491d54cbe5cfc8fc31484101c425117bffb91f1560b4a2205" +
    "949f1e4ec9f0b66caccf5c44e3bb5bfdf3eca47c6bc846b3b5cdd2237022046fb7c80b51d416504195d1b7f0456fec16e1198bd443adc04f16b2802dd7e216ac" +
    "833f1660993ed4f49ac7e9a112a50504931eecc2157de013856286939237d7f7c59deac27cd0ba885bd109b59c15acc0aa020fde434de9e58be7601e8b552e39" +
    "1c1d0cdc1e81e40582aff6c253e93e0a09dd173ea207d23d5ddf182e1a62c02eedb90d6a668737b41edceacdc515495b39b299729e49ac4ed36496b7bbb5412e" +
    "8bb7a6473a9c93cf0ad3388c9c1c82680bcdc8146521608a7120dbcad2d0fa37c9a556c82066f8c91872352b1908991ea47845a30e8c2486e2938d5529122129"
  ).match(/.{4}/g).map((s) => parseInt(s, 16));
  const INDEX_XOR = [[0x00, 0x82, 0x83, 0x81, 0x03, 0x81, 0x83, 0x81], [0x86, 0x83, 0x81, 0x82, 0x03, 0x05, 0x82, 0x82]];
  const GROUP = 128; // words
  const rotr = (x, r) => (r ? ((x >>> r) | (x << (32 - r))) >>> 0 : x);

  function keyWord(i) {
    const group = Math.floor(i / GROUP), pos = i % GROUP;
    const e = (group + (group >> 8)) & 0xff;
    const seed = (n) => SEEDS[n ^ INDEX_XOR[n >> 7][n & 7]];
    const key = ((seed(e) << 16) | seed(e ^ 0xf9)) >>> 0;
    const counter = (Math.imul(group, 0x01200210) + (group >> 8) + Math.imul(pos, 0xee97fafa)) >>> 0;
    return (counter ^ rotr(key, (16 * pos) & 31)) >>> 0;
  }

  // Each word depends on the enciphered one before it, within a group.
  const chain = (v, i) => (i % GROUP ? rotr(v.getUint32(4 * i - 4, true), 18) : 0);

  function encipher(plain) {
    const out = new Uint8Array(plain.length), from = view(plain), to = view(out);
    for (let i = 0; i < plain.length / 4; i++) to.setUint32(4 * i, from.getUint32(4 * i, true) ^ keyWord(i) ^ chain(to, i), true);
    return out;
  }

  function decipher(app) {
    const out = new Uint8Array(app.length), from = view(app), to = view(out);
    for (let i = 0; i < app.length / 4; i++) to.setUint32(4 * i, from.getUint32(4 * i, true) ^ keyWord(i) ^ chain(from, i), true);
    return out;
  }

  // The bytes stay in here, so nothing outside can change them after the check.
  const stocks = new WeakMap(), sources = new WeakMap(), images = new WeakMap(), targets = new WeakMap(), microcodes = new WeakMap();
  const sealed = (map, fields, bytes) => {
    const o = Object.freeze(fields);
    map.set(o, bytes);
    return o;
  };
  const copy = (input) => new Uint8Array(new Uint8Array(input)); // of an ArrayBuffer or a Uint8Array

  // The product that an update file names, if it is one.
  function productOf(file) {
    if (file.length <= HEADER || view(file).getUint32(8, true) !== file.length - HEADER) return null;
    return PRODUCTS[view(file).getUint32(12, true)] ?? null;
  }

  function refuseOther(file) {
    const product = productOf(file);
    if (product && product !== PRODUCTS[PRODUCT]) throw problem("wrong-file", `This file is for: ${product}. Chosen: ${PRODUCTS[PRODUCT]}.`);
  }

  // microcodeOnly: V1.01 will do too, but only for microcodeOf. makeTarget refuses it, so the way back stays V1.00.
  async function checkStock(input, { microcodeOnly = false } = {}) {
    const file = copy(input), sha = await sha256(file);
    if (microcodeOnly && sha === STOCK_101 && file.length === HEADER + SIZE) return sealed(sources, { name: "8BitDo's V1.01" }, file.slice(HEADER));
    if (sha === STOCK && file.length === HEADER + SIZE) return sealed(stocks, { name: "8BitDo's V1.00" }, file.slice(HEADER));
    refuseOther(file);
    if (sha === STOCK_101) throw problem("wrong-file", "This is V1.01. Choose 8BitDo's V1.00 for the Ultimate 3C.");
    throw problem("wrong-file", "This is not 8BitDo's V1.00 file for the Ultimate 3C Bluetooth.", `SHA-256 ${sha}`);
  }

  async function checkImage(input) {
    const file = copy(input), sha = await sha256(file);
    const name = Object.keys(OURS).find((n) => OURS[n] === sha);
    if (!name) {
      refuseOther(file);
      throw problem("wrong-file", "This page doesn't know this file. Take the one made for this page.", `SHA-256 ${sha}`);
    }
    if (APP_ENTRY.some((b, i) => file[i] !== b) || file.length > OURS_END) {
      throw problem("wrong-file", "This file can't be installed. Take another one.", `${name}: not an app, or too long`);
    }
    return sealed(images, { name, bytes: file.length }, file);
  }

  const sameMicrocode = async (b) => b.length === MICROCODE.size && (await sha256(b)).startsWith(MICROCODE.sha);

  // The microcode out of the user's own V1.00 or V1.01 file; readMicrocode gets it from the pad.
  async function microcodeOf(stock) {
    const app = stocks.get(stock) ?? sources.get(stock), at = stocks.has(stock) ? MICROCODE.at : MICROCODE.at101;
    if (!app) throw problem("wrong-file", "Choose the files again.", "not from checkStock");
    const found = decipher(app).slice(at, at + MICROCODE.size);
    if (!await sameMicrocode(found)) throw problem("wrong-file", "The radio part of this file is not as expected. Don't install this.");
    return sealed(microcodes, { from: "file" }, found);
  }

  // Our complete image, put together here. template: the part of it before the microcode, which is all ours. The result must have the pinned hash.
  async function complete(template, microcode) {
    const found = microcodes.get(microcode);
    if (!found) throw problem("bug", "Stopped: a fault in this page.", "not from microcodeOf or readMicrocode");
    const whole = new Uint8Array(HOLE + MICROCODE.size).fill(0xff);
    whole.set(copy(template).subarray(0, HOLE));
    whole.set(found, HOLE);
    return checkImage(whole);
  }

  // image: from checkImage, or null for the way back to v1.00. Ours lies over the start of v1.00; the rest, with the radio microcode,
  // stays v1.00's. Never share the result: it holds 8BitDo's code.
  // The complete image takes stock = null, and blank flash after it.
  async function makeTarget(stock, image = null) {
    if (stock === null && images.has(image) && image.name === COMPLETE) {
      const alone = new Uint8Array(SIZE).fill(0xff);
      alone.set(images.get(image));
      return sealed(targets, { name: image.name, ours: true, blocks: SIZE / BLOCK }, encipher(alone));
    }
    const app = stocks.get(stock), ours = images.get(image);
    if (!app || (image !== null && !ours) || image?.name === COMPLETE) throw problem("wrong-file", "Choose the files again.", "not from checkStock or checkImage");
    if (!ours) return sealed(targets, { name: "v1.00", ours: false, blocks: SIZE / BLOCK }, app);
    const whole = decipher(app);
    whole.set(ours);
    const { at, size, sha } = MICROCODE;
    if (!(await sha256(whole.slice(at, at + size))).startsWith(sha)) {
      throw problem("wrong-file", "The radio part of V1.00 is not as expected. Don't install this.", `no known microcode at offset ${hex(at)}`);
    }
    return sealed(targets, { name: image.name, ours: true, blocks: SIZE / BLOCK }, encipher(whole));
  }

  /* Frames: 64 bytes, the report ID first */

  function frame(cmd, total = 0, address = 0, payload = new Uint8Array(0)) {
    const f = new Uint8Array(FRAME), v = view(f);
    f.set([OUT, 5]);
    v.setUint16(2, cmd, true);
    v.setUint16(6, payload.length, true);
    v.setUint16(8, payload.length ? crc16(payload) : 0, true);
    v.setUint32(10, total, true);
    v.setUint32(14, address, true);
    f.set(payload, HEAD);
    return f;
  }

  function words(...values) {
    const b = new Uint8Array(4 * values.length);
    values.forEach((x, i) => view(b).setUint32(4 * i, x, true));
    return b;
  }

  const eraseFrame = (at) => frame(ERASE, BLOCK, at);
  const crcFrame = (at) => frame(CRC, 12, 0, words(at, BLOCK, BLOCK));
  function readFrame(at, length) {
    const f = frame(READ, length, at);
    view(f).setUint16(6, length, true); // of the answer
    return f;
  }
  const installFrame = (app) => frame(INSTALL, 16, 0, words(app.length, V100, INSTALL_MAGIC, PRODUCT));
  const offsets = (from, to, step) => Array.from({ length: Math.ceil((to - from) / step) }, (_, i) => from + i * step);
  const writeFrames = (app, at) => offsets(at, at + BLOCK, CHUNK).map((a) => frame(WRITE, app.length, a, app.slice(a, Math.min(a + CHUNK, at + BLOCK))));
  const BLOCKS = offsets(0, SIZE, BLOCK);
  const readParts = (at) => offsets(at, at + MICROCODE.size, READ_CHUNK).map((a) => [a, Math.min(READ_CHUNK, at + MICROCODE.size - a)]);

  /* The link over WebHID */

  // Throws unless this is the boot mode of what was chosen: "3c", or "controller" or "adapter" of the 3C+ (web/flash.js).
  // Their frames look alike, so call it before Flash.run too.
  function checkDevice(device, choice) {
    const chosen = CHOICES[choice];
    if (!chosen) throw problem("wrong-device", "Choose a device first.", `no choice ${choice}`);
    if (device?.vendorId === VENDOR && device.productId === chosen.boot) return;
    const found = device?.vendorId === VENDOR ? device.productId : null;
    if (choice === "3c" && found === PRODUCT) throw problem("not-boot", "Not in boot mode. Unplug it, hold L1 + R1, and plug it in.");
    const boot = Object.values(CHOICES).find((c) => c.boot === found);
    throw mismatch(boot?.name ?? PRODUCTS[found] ?? "another device", chosen.name);
  }

  function checkReports(device) {
    const has = (c, kind, id) => c[kind]?.some((r) => r.reportId === id);
    if (!device.collections.some((c) => has(c, "outputReports", OUT) && has(c, "inputReports", IN))) {
      throw problem("wrong-device", "This page doesn't know this boot mode. Nothing was sent.", "unexpected HID reports");
    }
  }

  // Null if it isn't done in time.
  function within(ms, promise) {
    let timer;
    const late = new Promise((done) => { timer = setTimeout(done, ms, null); });
    return Promise.race([promise, late]).finally(() => clearTimeout(timer));
  }

  const links = new WeakSet(); // made here, so checked
  const answered = new WeakSet(); // links over which the whole microcode was read
  const busy = new WeakSet(); // devices that a step is running on

  async function openDevice(device) {
    let why = "opening took too long";
    try {
      if (device.opened || await within(MS.open, device.open().then(() => true))) return;
    } catch (e) { why = e.message; }
    throw problem("open", "Can't open the pad. Close other programs that use it, then retry.", why);
  }

  function journal() {
    const start = performance.now(), lines = [];
    return { lines, note: (what) => lines.push(`${((performance.now() - start) / 1000).toFixed(4).padStart(10)} ${what}`) };
  }

  function bytesOf(e) { // an input report, with its ID in front
    const r = new Uint8Array(1 + e.data.byteLength);
    r[0] = e.reportId;
    r.set(new Uint8Array(e.data.buffer, e.data.byteOffset, e.data.byteLength), 1);
    return r;
  }

  // Opens the device and returns the link for check, install and restart. log() gives every frame and reply; it holds 8BitDo's code.
  async function hidLink(device, hid = globalThis.navigator?.hid) {
    checkDevice(device, "3c");
    checkReports(device);
    await openDevice(device);
    const { lines, note } = journal();
    let waiting = [], wake = () => {}, dead = "";
    const lose = (why) => {
      if (!dead) note(`! ${why}`);
      dead ||= why;
      wake();
    };
    const alive = () => {
      if (!dead && !device.opened) lose("closed");
      if (dead) throw gone(dead);
    };
    const onDisconnect = (e) => { if (e.device === device) lose("disconnected"); };
    hid?.addEventListener("disconnect", onDisconnect);
    device.oninputreport = (e) => {
      const r = bytesOf(e);
      note(`< ${dump(r)}`);
      waiting.push(r);
      wake();
    };
    const link = Object.freeze({
      device,
      log: () => `${lines.join("\n")}\n`,
      drop() { waiting = []; },
      // Any failure ends the link: whether the frame still goes out is unknown.
      async write(f) {
        alive();
        note(`> ${dump(f)}`);
        try {
          if (await within(MS.send, device.sendReport(f[0], f.slice(1)).then(() => true)) === null) lose("sending took too long");
        } catch (e) { lose(`sending failed: ${e.message}`); }
        alive();
      },
      // The next reply, or null if none came in time. The grace: after a busy moment of the browser, its timer can fire before
      // a reply that has long been there is passed on.
      async read(ms) {
        for (const wait of [ms, MS.grace]) {
          if (waiting.length) break;
          alive();
          await within(wait, new Promise((done) => { wake = done; }));
        }
        if (!waiting.length) alive();
        return waiting.shift() ?? null;
      },
      async close() {
        hid?.removeEventListener("disconnect", onDisconnect);
        device.oninputreport = null;
        lose("closed by the page");
        try { await within(MS.send, device.close()); } catch { /* it may be gone already */ }
      },
    });
    links.add(link);
    return link;
  }

  /* One run */

  const keyOf = (f) => String.fromCharCode(...f);

  // Every frame that this step may send. what: "check", "read", "stage", "install" or "restart".
  function allowed(app, what) {
    const frames = [frame(IDENTIFY)];
    if (what !== "restart") frames.push(frame(VERSION), ...BLOCKS.map(crcFrame));
    if (what === "read") frames.push(...PLACES.flatMap(readParts).map(([at, length]) => readFrame(at, length)));
    if (what === "stage" || what === "install") frames.push(...BLOCKS.flatMap((at) => [eraseFrame(at), ...writeFrames(app, at)]));
    if (what === "install") frames.push(installFrame(app));
    if (what === "install" || what === "restart") frames.push(frame(RESET));
    return new Set(frames.map(keyOf));
  }

  const retryable = (e) => e.code === "silent" || e.code === "refused";

  class Run {
    constructor(link, app, what, onProgress) {
      Object.assign(this, { link, app, onProgress, allowed: allowed(app, what), touched: false, hidden: false, installing: false });
      if (app) this.blank = encipher(new Uint8Array(SIZE).fill(0xff));
    }

    progress(part, phase) {
      try { this.onProgress(part, phase); } catch { /* a fault in the page must not stop a write */ }
    }

    // The only place that sends.
    async send(f) {
      if (!this.allowed.has(keyOf(f))) throw problem("bug", "Stopped: a fault in this page.", `frame refused: ${dump(f.slice(0, HEAD))}`);
      await this.link.write(f);
    }

    // The data of the answer to cmd. Only a missing or bad answer may be tried again.
    // at: for READ, the offset that was asked for.
    async reply(cmd, length, ms, at = null) {
      const end = performance.now() + ms, seen = [];
      for (let left = ms; left > 0; left = end - performance.now()) {
        const r = await this.link.read(left);
        if (r === null) continue;
        if (r.length < HEAD + length || r[0] !== IN || r[1] !== 5 || view(r).getUint16(4, true) !== cmd || (at !== null && view(r).getUint32(14, true) !== at)) {
          seen.push(dump(r));
          continue;
        }
        const status = view(r).getUint16(2, true);
        if (status) throw problem("refused", "The pad refused a step. Hold L1 + R1, plug it in, and try again.", `command ${hex(cmd)}: status ${hex(status)}`);
        return r.slice(HEAD, HEAD + length);
      }
      throw problem("silent", "The pad doesn't answer. Turn it off, hold L1 + R1, and plug it in.",
        `command ${hex(cmd)}: no reply${seen.length ? `, but ${seen.slice(0, 4).join("; ")}` : ""}`);
    }

    async command(f, ms) {
      await this.send(f);
      await this.reply(view(f).getUint16(2, true), 0, ms);
    }

    // After a missing or bad answer: a late one must not pass for the answer to the next command.
    async settle() {
      const end = performance.now() + MS.settle;
      for (let left = MS.settle; left > 0; left = end - performance.now()) await this.link.read(left);
    }

    // Boot mode reached by a jump from our firmware can be cut off by the watchdog, in the middle of a write.
    async steady() {
      const start = performance.now();
      for (let ms = 0; ms < MS.steady; ms = performance.now() - start) {
        this.progress(0.2 * ms / MS.steady, "waiting");
        await this.link.read(Math.min(500, MS.steady - ms));
      }
    }

    async askProduct() {
      for (let n = 1; ; n++) {
        this.link.drop();
        await this.send(frame(IDENTIFY));
        try { return view(await this.reply(IDENTIFY, 4, MS.ask)).getUint16(0, true); } catch (e) {
          if (e.code !== "silent" || n === TRIES) throw e;
        }
      }
    }

    async identify() {
      const product = await this.askProduct();
      if (product !== PRODUCT) throw mismatch(PRODUCTS[product] ?? `unknown pad ${hex(product)}`, PRODUCTS[PRODUCT]);
    }

    // V1.01 is good enough for the complete image, which uses nothing of what was there.
    async version(anyVersion, alone = false) {
      this.link.drop();
      await this.send(frame(VERSION));
      const v = view(await this.reply(VERSION, 8, MS.ask));
      const product = v.getUint16(0, true), version = v.getUint32(4, true);
      if ((product !== PRODUCT || !(version === V100 || (alone && version === V101))) && !anyVersion) {
        throw problem("version", "The pad doesn't report V1.00. Install that with 8BitDo's app first.",
          `product ${hex(product)}, version word ${hex(version, 8)}`);
      }
      return version;
    }

    // The pad's checksum of the block, over enciphered bytes.
    async checksum(at) {
      for (let n = 1; ; n++) {
        try {
          this.link.drop();
          await this.send(crcFrame(at));
          return view(await this.reply(CRC, 2, MS.crc)).getUint16(0, true);
        } catch (e) {
          if (!retryable(e)) throw e;
          await this.settle();
          if (n === TRIES) throw e;
        }
      }
    }

    // Of what is staged, deciphered by the pad. Reads only.
    async bytes(at, length) {
      for (let n = 1; ; n++) {
        try {
          this.link.drop();
          await this.send(readFrame(at, length));
          return await this.reply(READ, length, MS.ask, at);
        } catch (e) {
          if (!retryable(e)) throw e;
          await this.settle();
          if (n === TRIES) throw e;
        }
      }
    }

    // Null if it isn't whole there.
    async microcodeAt(place) {
      const found = new Uint8Array(MICROCODE.size);
      for (const [at, length] of readParts(place)) {
        const part = await this.bytes(at, length);
        if (at === place && part.every((b) => b === 0xff)) return null; // blank: spare the user the wait
        found.set(part, at - place);
        this.progress((at - place) / MICROCODE.size, "reading");
      }
      return await sameMicrocode(found) ? found : null;
    }

    right(at) { return crc16(this.app.subarray(at, at + BLOCK)); }

    async differing(from, to, phase) {
      const wrong = [];
      for (const at of BLOCKS) {
        if (await this.checksum(at) !== this.right(at)) wrong.push(at);
        this.progress(from + (to - from) * (at + BLOCK) / SIZE, phase);
      }
      return wrong;
    }

    // Any doubt starts the block again with an erase: what the bootloader does with a WRITE that it already carried out is unknown.
    async program(at) {
      for (let n = 1; ; n++) {
        try {
          this.touched = true;
          await this.command(eraseFrame(at), MS.erase);
          for (const f of writeFrames(this.app, at)) await this.command(f, MS.write);
          return;
        } catch (e) {
          if (!retryable(e)) throw e;
          await this.settle();
          if (n === TRIES) throw e;
        }
      }
    }

    async writeBlock(at) {
      const right = this.right(at), blank = crc16(this.blank.subarray(at, at + BLOCK));
      let detail = "";
      for (let n = 0; n < TRIES; n++) {
        await this.program(at);
        const got = await this.checksum(at);
        if (got === right) return;
        detail = `offset ${hex(at, 5)}: checksum after writing ${hex(got)}, expected ${hex(right)}, blank would be ${hex(blank)}`;
        this.hidden = got === blank; // then no second erase: the block has probably been written correctly
        if (this.hidden) break;
      }
      throw problem("checksum", "A block stays wrong.", detail);
    }

    async writeAll(todo) {
      for (const [n, at] of todo.entries()) {
        await this.writeBlock(at);
        this.progress(0.25 + 0.65 * (n + 1) / todo.length, "writing");
      }
      const wrong = await this.differing(0.9, 0.95, "verifying");
      if (wrong.length) throw problem("checksum", "A block stays wrong.", `right before, wrong now: ${wrong.map((at) => hex(at, 5)).join(", ")}`);
    }

    // Once each. A second INSTALL would write the pad's metadata page again.
    // Resolves to whether the pad left boot mode.
    async install() {
      this.progress(0.95, "installing");
      this.installing = true;
      await this.command(installFrame(this.app), MS.install);
      return this.restart();
    }

    // Whether it left: it said yes, or it went away. It may be gone before it answers.
    async restart() {
      try {
        await this.command(frame(RESET), MS.write);
        return true;
      } catch (e) {
        if (e.code === "bug") throw e;
        if (e.code === "gone") return true;
      }
      const end = performance.now() + MS.leave;
      try {
        for (let left = MS.leave; left > 0; left = end - performance.now()) await this.link.read(left);
      } catch { return true; }
      return false;
    }

    // What the user has to know depends on how far it came.
    explain(e) {
      const detail = `${e.message} ${e.detail ?? ""}`.trim();
      const say = (state, message) => Object.assign(problem(e.code ?? "bug", message, detail, e), { state });
      if (this.installing) return say("installing", "Don't repeat this yet. Wait 10 s, unplug, and see if the pad starts.");
      if (this.hidden) return say("hidden", "Stopped. Don't repeat this. Unplug, and see if the pad starts.");
      if (this.touched) return say("incomplete", "Not finished. Hold L1 + R1, plug the pad in, and install again.");
      return Object.assign(e, { state: "untouched" });
    }
  }

  // One step at a time on a link that was made here, with a target that was made here.
  async function run(link, app, what, onProgress, work) {
    if (!links.has(link)) throw problem("wrong-device", "Connect the pad again.", "not a link from hidLink");
    checkDevice(link.device, "3c");
    if (busy.has(link.device)) throw problem("busy", "Wait until the current step is done.");
    busy.add(link.device);
    let r = null;
    try {
      r = new Run(link, app, what, onProgress);
      return await work(r);
    } catch (e) {
      throw r ? r.explain(e) : e;
    } finally { busy.delete(link.device); }
  }

  function appOf(target) {
    const app = targets.get(target);
    if (!app) throw problem("wrong-file", "Choose the files again.", "not from makeTarget");
    return app;
  }

  // Changes nothing: product, version and checksums only. differing: offsets of the blocks that install would write.
  async function check(link, target, { anyVersion = false, onProgress = () => {} } = {}) {
    return run(link, appOf(target), "check", onProgress, async (r) => {
      await r.identify();
      const version = await r.version(anyVersion, target.name === COMPLETE);
      return { version, blocks: BLOCKS.length, differing: await r.differing(0, 1, "checking") };
    });
  }

  // confirm({ name, ours, blocks, differing }) is asked after the checksums and before the first erase; only true goes on.
  // anyVersion: only to finish an interrupted run. stageOnly: writes and checks, but doesn't install.
  // onProgress(part 0..1, "waiting" | "checking" | "writing" | "verifying" | "installing"). Resolves to
  // { written, restarted }: the number of blocks, and whether the pad left boot mode.
  async function install(link, target, onProgress, { confirm, anyVersion = false, stageOnly = false } = {}) {
    if (typeof confirm !== "function") throw problem("bug", "Stopped: a fault in this page.", "install needs a confirm function");
    return run(link, appOf(target), stageOnly ? "stage" : "install", onProgress ?? (() => {}), async (r) => {
      // Not after the microcode was read (owner): boot mode works then, and if it still goes away while staging is written, nothing is lost.
      if (!answered.has(link)) await r.steady();
      await r.identify();
      await r.version(anyVersion, target.name === COMPLETE);
      const differing = await r.differing(0.2, 0.25, "checking");
      if (await confirm({ ...target, differing: [...differing] }) !== true) throw problem("cancelled", "Cancelled. Nothing was changed.");
      await r.writeAll(differing);
      const restarted = stageOnly ? false : await r.install();
      r.progress(1, stageOnly ? "verifying" : "installing");
      return { written: differing.length, restarted };
    });
  }

  // The radio microcode out of the pad's staging area, where the last update left it: 8BitDo's, or ours. Writes nothing.
  async function readMicrocode(link, { onProgress = () => {} } = {}) {
    return run(link, null, "read", onProgress, async (r) => {
      await r.identify();
      for (const place of PLACES) {
        const found = await r.microcodeAt(place);
        if (!found) continue;
        answered.add(link);
        return sealed(microcodes, { from: "pad" }, found);
      }
      throw problem("no-microcode", "Update via 8BitDo first, then try again", "no whole microcode in the staging area");
    });
  }

  // Leaves boot mode; writes no flash. What is installed starts. Resolves to whether it left.
  async function restart(link) {
    return run(link, null, "restart", () => {}, async (r) => {
      await r.identify();
      return r.restart();
    });
  }

  return { FILTER: { vendorId: VENDOR, productId: BOOT },
    checkStock, checkImage, makeTarget, checkDevice, hidLink, check, install, restart, readMicrocode, microcodeOf, complete, HOLE, crc16, encipher, decipher };
})();
if (typeof module !== "undefined") module.exports = Flash3C;
