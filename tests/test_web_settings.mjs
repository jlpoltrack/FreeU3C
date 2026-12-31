// The page and the firmware must agree on the bytes: tests/test_settings.c and test_profile.c have the same examples.
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import test from "node:test";
import Live from "../web/live.js";
import Modes from "../web/modes.js";
import Profile from "../web/profile.js";
import Settings from "../web/settings.js";
import { versioned } from "../tools/page_version.mjs";

test("knows the modes by their IDs", () => {
  assert.deepEqual(Modes.guess("Wireless Controller (STANDARD GAMEPAD Vendor: 054c Product: 05c4)"), ["DualShock 4"]);
  assert.deepEqual(Modes.guess("Xbox 360 Controller (XInput STANDARD GAMEPAD)"), ["Xbox Elite", "Xbox"]);
  assert.deepEqual(Modes.guess("Pad (Vendor: 2DC8 Product: 310B)"), ["Xbox Elite", "Xbox"]);
  assert.deepEqual(Modes.guess("Some stick (Vendor: 1234 Product: 5678)"), []);
  const source = readFileSync(new URL("../src/mode.c", import.meta.url), "utf8").toLowerCase();
  for (const id of Modes.LIST.flatMap((m) => m.ids)) assert.ok(source.includes(id.replace(/(....):(....)/, "0x$1, 0x$2")), id);
});

const lowPower = { btReportMs: 20, profile: 1, perMode: true, vibration: 60 };
test("same bytes as the firmware", () => {
  assert.deepEqual([Settings.REPORT_ID, ...Settings.encode(lowPower)], [2, 4, 20, 1, 1, 60, ...Array(11).fill(0)]);
  const old = { ...lowPower, firmware: null }; // a controller from before 0.1.0 has zeros there
  assert.deepEqual(Settings.decode(Uint8Array.of(2, 4, 20, 1, 1, 60, ...Array(11).fill(0))), old);
  assert.deepEqual(Settings.decode(Settings.encode(lowPower)), old);
  const now = Settings.decode(Uint8Array.of(2, 4, 20, 1, 1, 60, 0, 1, 0, ...Array(8).fill(0)));
  assert.deepEqual(now, { ...lowPower, firmware: "0.1.0" });
  assert.deepEqual(Settings.encode(now), Settings.encode(lowPower)); // never sent back
  assert.ok(Settings.compare("0.1.0", null) > 0 && Settings.compare("0.10.0", "0.9.1") > 0 && Settings.compare("0.1.0", "0.1.1") < 0 && Settings.compare("1.2.3", "1.2.3") === 0);
});
test("same bootloader request as the firmware", () => {
  assert.deepEqual([Settings.BOOT_REPORT_ID, ...Settings.BOOT_REPORT], [3, ...Buffer.from("BOOT"), 0, 0, 0]);
});
test("refuses bad values and replies", () => {
  for (const bad of [{ btReportMs: 4 }, { btReportMs: 51 }, { profile: 4 }, { profile: NaN }, { vibration: 101 }]) {
    assert.throws(() => Settings.encode({ ...lowPower, ...bad }));
  }
  assert.throws(() => Settings.decode(new Uint8Array(3)));
  assert.throws(() => Settings.decode(Uint8Array.of(9, 20, 1, 1, ...Array(12).fill(0))));
});

const bit = (name) => 1 << Profile.BUTTONS.indexOf(name);
const example = () => {
  const p = Profile.empty();
  p.leftDeadZone = 5;
  p.turbo = bit("Y");
  p.map[0] = bit("B");
  p.map[8] = Profile.NOTHING;
  p.map[14] = bit("A") | bit("Right");
  p.macros[1] = { repeat: true, steps: Profile.parseMacro("A+down 50,\nwait 10230 ms") };
  p.leftCurve = -30;
  p.rightCurve = 40;
  p.gyro = { mode: "held", buttons: bit("PL"), speed: 250, start: 10, tilt: true, invertX: false, invertY: true };
  p.slow = { buttons: bit("L4"), percent: 25, left: true };
  p.shiftButtons = bit("PR");
  p.shiftMap.splice(0, 3, bit("Down"), bit("A"), Profile.NOTHING);
  return p;
};
test("same profile bytes as the firmware", () => {
  const want = new Uint8Array(Profile.SIZE);
  for (const [at, value] of [[0, 3], [1, 5], [2, 8], [4, 0x08], [8, 0x02], [43, 0x80], [64, 1], [66, 0x20], [100, 2], [101, 1],
                             [240, 0x01], [242, 0x48], [243, 0x01], [246, 0xc0], [247, 0xff],
                             [624, 0xe2], [625, 40], [626, 1], [627, 6], [630, 1], [632, 25], [633, 10],
                             [634, 25], [635, 1], [638, 2], [641, 0x40], [646, 0x08], [648, 1], [655, 0x80]]) want[at] = value;
  assert.deepEqual(Profile.encode(example()), want);
  assert.deepEqual(Profile.decode(want), example());
});
test("tells an old firmware and a link that drops the page's writes apart", async () => {
  const answer = (block, count) => async () => Uint8Array.of(0, 0, block, count, ...new Array(51).fill(0));
  assert.equal(await Profile.count(async () => {}, answer(1, 4)), 4);
  await assert.rejects(Profile.count(async () => {}, answer(0, 0)), /too old/);
  await assert.rejects(Profile.count(async () => {}, answer(0, 4)), /USB cable/);
});

test("refuses bad profiles and macros", () => {
  for (const change of [(p) => { p.leftDeadZone = 31; }, (p) => { p.turbo = bit("Up"); }, (p) => { p.leftCurve = 101; }, (p) => { p.gyro.speed = 20; },
                        (p) => { p.gyro.buttons = bit("Home"); }, (p) => { p.gyro.start = 41; }, (p) => { p.gyro.mode = "x"; },
                        (p) => { p.slow.percent = 9; }, (p) => { p.shiftButtons = bit("Home"); }, (p) => { p.shiftMap[12] = bit("A"); }, (p) => { p.map[1] = bit("L4"); },
                        (p) => { p.map[12] = bit("A"); }, (p) => { p.map[12] = Profile.NOTHING; }, (p) => { p.shiftMap[12] = Profile.NOTHING; }, (p) => { p.macros[0].steps = Array(33).fill({ buttons: 1, ms: 50 }); },
                        (p) => { p.macros[0].steps = [{ buttons: bit("Home"), ms: 50 }]; }, (p) => { p.macros[0].steps = [{ buttons: 1, ms: 10 }]; }]) {
    const p = example();
    change(p);
    assert.throws(() => Profile.encode(p));
  }
  for (const text of ["A", "50", "Q 50", "Home 50", "L4 50", "A 10", "A 10240"]) assert.throws(() => Profile.parseMacro(text), text);
  assert.deepEqual(Profile.parseMacro(" "), []);
  assert.equal(Profile.formatMacro(Profile.parseMacro("b + A 54, WAIT 20")), "A+B 50, wait 20");
});
test("records what the controller sends", () => {
  const report = (...held) => Uint8Array.of(held[0], held[1], held[2], 0, 0, 0, 0, 0, 0, 0, 0);
  assert.equal(Profile.buttonsFromReport(report(1, 0x40, 0x83)), bit("A")); // L4, PL and PR are left out
  assert.deepEqual([0, 1, 2, 3, 4, 5, 6, 7, 8].map((hat) => Profile.formatButtons(Profile.buttonsFromReport(report(0, 0, hat << 4)))),
    ["Up", "Up+Right", "Right", "Down+Right", "Down", "Down+Left", "Left", "Up+Left", ""]);
  // From 0.1.0 by position: 1 bottom, 2 right, 3 left, 4 top.
  assert.deepEqual([1, 2, 4, 8, 0x1f].map((bits) => Profile.formatButtons(Profile.buttonsFromReport(report(bits, 0, 0x80), true))), ["B", "A", "Y", "X", "A+B+X+Y+L1"]);
  const steps = Profile.record([{ at: 0, buttons: 0 }, { at: 1000, buttons: 1 }, { at: 1052, buttons: 0 }, { at: 1055, buttons: 2 },
                                { at: 1100, buttons: 0 }, { at: 9000, buttons: 0 }]);
  assert.equal(Profile.formatMacro(steps), "A 50, wait 20, B 50");
});

test("reads the live values", () => {
  const b = new Uint8Array(Live.SIZE);
  assert.equal(Live.decode(b), null);
  const v = new DataView(b.buffer);
  b.set([1, 5, 1, 4]);
  v.setUint32(4, 5000, true);
  v.setUint32(8, 1 << 14, true);
  v.setUint32(12, 1, true);
  v.setUint16(16, 0xb00, true);
  v.setInt16(24, -32767, true);
  v.setInt16(36, 4096, true);
  v.setInt16(38, -16384, true);
  v.setInt16(50, 512, true);
  v.setUint16(54, 3900, true);
  b.set([70, 0, 1, 2], 56);
  const s = Live.decode(b);
  assert.deepEqual([s.usbPower, s.charged, s.usbHost, s.sensor, s.bluetooth, s.ms, s.buttons, s.sent, s.raw[0], s.stick[0], s.accel[2], s.gyro[0],
                    s.sensorTemp, s.batteryMv, s.batteryPercent, s.asserts, s.longestMs, s.profile],
    [true, false, true, "Bosch BMI160", "connected", 5000, 16384, 1, 0xb00, -1, 1, -1000, 24, 3900, 70, 0, 1, 3]);
  b[2] = 0;
  b.set([0xc0, 0xff], 50);
  const none = Live.decode(b);
  b.set([0, 0], 50); // a controller without one
  assert.deepEqual([s.sensorSilent, none.sensorSilent, none.sensor, Live.decode(b).sensorSilent], [false, true, "none found, search ffc0", false]);
  const [head, row, end] = Live.csv([s]).split("\n");
  assert.equal(head.split(",").length, row.split(",").length);
  assert.equal(end, "");
});

test("profiles survive a file, and bad files are refused", () => {
  const all = [Profile.empty(), example(), Profile.empty()];
  const file = Profile.toFile(all.map((p) => Profile.encode(p)));
  assert.deepEqual(Profile.fromFile(file), all);
  assert.throws(() => Profile.fromFile(file, 2), /controller 2/);
  const old = file.replaceAll(/"([0-9a-f]{1632})"/g, `"$1${"0".repeat(192)}"`); // 912 bytes, before there were four
  assert.notEqual(old, file);
  assert.deepEqual(Profile.fromFile(old), all);
  assert.throws(() => Profile.fromFile(old.replaceAll(`00"`, `01"`)), { message: "Profile 1 in this file is damaged" });
  for (const bad of ["", "{}", "null", file.replace("0308", "0108"), file.replace("0308", "03ff"), file.replace("0308", ""), file.replace('version": 3', 'version": 2')]) {
    assert.throws(() => Profile.fromFile(bad), /./, bad.slice(0, 80));
  }
});
test("response curves meet the ends", () => {
  for (const c of [-100, 0, 60, 100]) assert.deepEqual([Profile.response(0.05, 8, c), Profile.response(1, 8, c)].map((x) => Math.round(x * 1e9) / 1e9), [0, 1]);
  assert.equal(Profile.response(0.5, 0, 100), 0.125);
});

test("the page's scripts carry the version of their contents: node tools/page_version.mjs", () => {
  const { html, wanted } = versioned();
  assert.equal(html, wanted);
});
