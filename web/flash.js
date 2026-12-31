// Flashes the Ultimate 3C+ or its 2.4 GHz adapter through its bootloader (docs/3c-plus.md, "Update"). The bootloader decrypts, checks each address
// against its own limits, and starts only an app with a good checksum: a broken-off update leaves it waiting for another.
const Flash = (() => {
  const VENDOR = 0x2dc8;
  const DEVICES = { // by the product in the file; the bootloader has an ID of its own
    0x2066: { device: "controller", bootloader: 0x2065 },
    0x2069: { device: "adapter", bootloader: 0x2068 },
  };
  const STOCK_IDLE_ADAPTER = 0x207d, STOCK_PAGE = 0xffa0; // 8BitDo's adapter while its controller is off
  const STOCK_REPORT = 0x81, STOCK_BOOT = 0x50;
  const HEADER = 28, BASE = 0x6000, END = 0x70000, SECTOR = 4096, CHUNK = 46;
  const PACKET = 63; // without the report ID
  const MAGIC = 5, HELLO = 0xc0, CHECK = 0xc3, ERASE = 4, WRITE = 3, FINISH = 7;
  const OK = 0, BUSY = 0x10;
  const TRIES = 3;
  const hex = (n) => `0x${n.toString(16)}`;

  function crc16(bytes) { // CRC-16/MODBUS
    let crc = 0xffff;
    for (const b of bytes) {
      crc ^= b;
      for (let i = 0; i < 8; i++) crc = crc & 1 ? (crc >> 1) ^ 0xa001 : crc >> 1;
    }
    return crc;
  }

  // An update file: one header and the encrypted app. Throws if it is for neither device.
  function parse(bytes) {
    if (bytes.length < HEADER) throw new Error("This is not an update file.");
    const v = new DataView(bytes.buffer, bytes.byteOffset, bytes.length);
    const [version, address, size, product] = [0, 4, 8, 12].map((at) => v.getUint32(at, true));
    if (size === 0 || size % 512 !== 0 || size !== bytes.length - HEADER) throw new Error("This is not an update file, or it is damaged.");
    const known = DEVICES[product];
    if (!known || address !== BASE) throw new Error("This file is for another device, not for the Ultimate 3C+ or its adapter.");
    if (BASE + size > END) throw new Error("This file is too large.");
    const open = String.fromCharCode(...bytes.slice(16, 20)) === "OPEN";
    const name = open ? `Open firmware ${version}` : `8BitDo's firmware ${(version / 100).toFixed(2)}`;
    return { name, open, device: known.device, filter: { vendorId: VENDOR, productId: known.bootloader }, payload: bytes.slice(HEADER) };
  }

  function packet(op, { address = 0, length = 0, data = new Uint8Array(0), count = data.length } = {}) {
    const p = new Uint8Array(PACKET);
    const v = new DataView(p.buffer);
    p[0] = MAGIC;
    v.setUint16(1, op, true);
    v.setUint16(5, count, true);
    v.setUint16(7, data.length === 0 ? 0 : crc16(data), true);
    v.setUint32(9, length, true);
    v.setUint32(13, address, true);
    p.set(data, 17);
    return p;
  }

  // The bootloader's answer to one request, or null if none came in time. Late answers to others are skipped.
  async function answer(link, op, address, ms) {
    const end = link.now() + ms;
    for (let left = ms; left > 0; left = end - link.now()) {
      const b = await link.receive(left);
      if (b === null) return null;
      const v = new DataView(b.buffer, b.byteOffset, b.length);
      if (b.length < 19 || b[0] !== MAGIC || v.getUint16(3, true) !== op) continue;
      const about = v.getUint32(13, true);
      if (about !== address && (op === CHECK || about !== 0)) continue;
      const status = v.getUint16(1, true);
      if (status === BUSY) continue;
      if (status !== OK) throw new Error(`The bootloader refused a step at ${hex(address)} (${hex(status)}).`);
      return v.getUint16(17, true);
    }
    return null;
  }

  // Only for requests that change nothing, so they can be repeated.
  async function ask(link, op, fields) {
    for (let i = 0; i < TRIES; i++) {
      await link.send(packet(op, fields));
      const got = await answer(link, op, fields.address ?? 0, 1000);
      if (got !== null) return got;
    }
    throw new Error("The bootloader does not answer.");
  }

  function check(link, address, size) {
    const data = new Uint8Array(12);
    const v = new DataView(data.buffer);
    v.setUint32(0, address, true);
    v.setUint32(4, size, true);
    return ask(link, CHECK, { address, length: size, data });
  }

  // False if an answer is missing: then the whole sector has to be done again.
  async function writeSector(link, address, sector, total, wrote) {
    await link.send(packet(ERASE, { address, length: SECTOR, count: SECTOR }));
    if (await answer(link, ERASE, address, 5000) === null) return false;
    for (let at = 0; at < sector.length; at += CHUNK) {
      const data = sector.slice(at, at + CHUNK);
      await link.send(packet(WRITE, { address: address + at, length: total, data }));
      if (await answer(link, WRITE, address + at, 1000) === null) return false;
      wrote(at + data.length);
    }
    return true;
  }

  // link: { send(bytes), receive(ms) -> bytes or null, now() }. onProgress gets 0..1. Sectors that are right already are kept,
  // so an update that broke off goes on where it stopped.
  async function run(link, payload, onProgress = () => {}) {
    if (payload.length === 0 || BASE + payload.length > END) throw new Error("This file is too large.");
    await ask(link, HELLO, { length: 48, count: CHUNK });
    let written = 0;
    for (let at = 0; at < payload.length; at += SECTOR) {
      const sector = payload.slice(at, at + SECTOR);
      const wanted = crc16(sector);
      let good = await check(link, BASE + at, sector.length) === wanted;
      for (let i = 0; i < TRIES && !good; i++) {
        const complete = await writeSector(link, BASE + at, sector, payload.length, (n) => onProgress((at + n) / payload.length));
        good = complete && await check(link, BASE + at, sector.length) === wanted;
        if (good) written++;
      }
      if (!good) throw new Error(`The part at ${hex(BASE + at)} could not be written.`);
      onProgress((at + sector.length) / payload.length);
    }
    await link.send(packet(FINISH));
    try {
      await answer(link, FINISH, 0, 2000); // it may restart before it answers
    } catch { throw new Error("Everything is written, but the bootloader did not accept it."); }
    return written;
  }

  // The link over WebHID, for an opened device. The 3C takes frames of the same shape, so nothing else gets one.
  function hidLink(device) {
    if (device.vendorId !== VENDOR || !Object.values(DEVICES).some((d) => d.bootloader === device.productId)) throw new Error("This is not a 3C+ or its dongle in boot mode");
    const reports = (kind) => device.collections.flatMap((c) => c[kind] ?? []);
    const out = reports("outputReports")[0];
    if (!out) throw new Error("This is not the bootloader that this page knows.");
    const waiting = [];
    let wake = null;
    device.oninputreport = (e) => {
      waiting.push(new Uint8Array(e.data.buffer.slice(e.data.byteOffset, e.data.byteOffset + e.data.byteLength)));
      wake?.();
    };
    return {
      now: () => performance.now(),
      send: (bytes) => device.sendReport(out.reportId, bytes),
      async receive(ms) {
        if (waiting.length === 0) {
          await new Promise((done) => { const timer = setTimeout(done, ms); wake = () => { clearTimeout(timer); done(); }; });
          wake = null;
        }
        return waiting.shift() ?? null;
      },
    };
  }

  // 8BitDo's adapter has no button, so its own firmware has to be asked for the bootloader.
  function bootStockAdapter(device) {
    if (device.vendorId !== VENDOR || device.productId !== STOCK_IDLE_ADAPTER) throw new Error("This is not the adapter.");
    const report = new Uint8Array(PACKET);
    report[1] = STOCK_BOOT;
    return device.sendReport(STOCK_REPORT, report);
  }

  return { STOCK_ADAPTER: { vendorId: VENDOR, productId: STOCK_IDLE_ADAPTER, usagePage: STOCK_PAGE }, bootStockAdapter, parse, run, hidLink, crc16, packet };
})();
if (typeof module !== "undefined") module.exports = Flash;
