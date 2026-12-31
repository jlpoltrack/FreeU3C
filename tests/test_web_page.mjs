// The settings page in a real browser, against a simulated controller. Skipped without Playwright, except on CI: there that is a failure.
// SHOTS=dir also saves pictures of every tab there.
import assert from "node:assert/strict";
import { createRequire } from "node:module";
import test, { after } from "node:test";
import { FULL, simulate } from "./web3c/page_sim.mjs";

const PAGE = new URL("../web/index.html", import.meta.url).href;
const PLACES = [["buttons"], ["sticks"], ["sticks", "label:has([name=sticks][value=slow])"], ["aim"], ["live"], ["device"], ["update"], ["update", "#models label:nth-child(2)"], ["update", "#models label:nth-child(3)"]];
const TABS = ["buttons", "sticks", "aim", "live", "device", "update"];
const WIDE = [[1440, 733], [1280, 720], [1920, 1080]];
let browser = null;
try { browser = await createRequire(import.meta.url)("playwright").chromium.launch(); } catch { /* skipped */ }
const skip = browser ? false : "no Playwright";
if (skip && process.env.CI) throw new Error("no Playwright: the page would go untested");
if (skip) console.error("WARNING: no Playwright, so the page is NOT tested in a browser");
after(() => browser?.close());

async function open(width, height, { connected = true } = {}) {
  const page = await browser.newPage({ viewport: { width, height }, deviceScaleFactor: process.env.SHOTS ? 2 : 1 });
  page.setDefaultTimeout(5000);
  page.errors = [];
  page.on("pageerror", (e) => page.errors.push(e.message));
  page.on("dialog", (d) => d.accept());
  await page.addInitScript(() => Object.defineProperty(navigator, "hid", { value: { requestDevice: async () => [window.dev], getDevices: async () => [], addEventListener() {} } }));
  await page.goto(PAGE);
  await page.evaluate(simulate);
  if (connected) {
    await page.click("#connect");
    await page.waitForFunction(() => link === "on");
  }
  return page;
}
const tab = (page, name) => page.click(`#tab-${name}`);
const status = (page) => page.textContent("#status");
const stored = (page, n) => page.evaluate((i) => Array.from(sim.mem[i]), n);
const applied = async (page) => { await page.click("#apply"); await page.waitForFunction(() => $("status").textContent !== "Sending…"); };

// Everything on the page that is taller than one line although it should not be, or has a single word on its last line.
const badLines = (page, all) => page.evaluate((oneLine) => {
  const out = [];
  for (const e of document.querySelectorAll("#panel :is(h2, h3, p, summary, small, span, b, output, button), #stage :is(p, h1, h2, small, b, button)")) {
    if (e.closest("dialog") || !e.textContent.trim() || e.querySelector("p, div, small, b + span, h3 + output")) continue;
    if (e.checkVisibility && !e.checkVisibility({ visibilityProperty: true })) continue;
    const range = document.createRange();
    range.selectNodeContents(e);
    const lines = []; // { bottom, left, right }
    for (const r of [...range.getClientRects()].filter((x) => x.width > 1).sort((x, y) => x.top - y.top)) {
      const last = lines.at(-1);
      if (last && r.top < last.bottom - 6) Object.assign(last, { bottom: Math.max(last.bottom, r.bottom), left: Math.min(last.left, r.left), right: Math.max(last.right, r.right) });
      else lines.push({ bottom: r.bottom, left: r.left, right: r.right });
    }
    if (lines.length < 2) continue;
    const inDetails = e.closest("details > p");
    const widths = lines.map((l) => l.right - l.left);
    if ((oneLine && !inDetails) || widths.at(-1) < 0.25 * Math.max(...widths)) out.push(e.textContent.trim().slice(0, 80));
  }
  return out;
}, all);

for (const [width, height] of WIDE) {
  {
    test(`every tab at ${width} x ${height}: no error, no scrolling, no odd lines`, { skip }, async () => {
      const page = await open(width, height);
      const problems = [];
      for (const full of [false, true]) {
        if (full) await page.evaluate(FULL);
        for (const [name, extra] of PLACES) {
          await tab(page, name);
          if (extra && full) {
            await page.click(extra);
          }
          await page.waitForTimeout(name === "live" ? 150 : 20);
          if (process.env.SHOTS) await page.screenshot({ path: `${process.env.SHOTS}/${width}-${name}${full ? "-full" : ""}${extra ? extra.replace(/\D*(\d?)\D*$/, "-$1") : ""}.png` });
          const [bad, over, wide] = await page.evaluate((id) => {
            const p = $(`p-${id}`);
            return [$("status").className === "bad" ? $("status").textContent : "", p.scrollHeight - p.clientHeight, document.documentElement.scrollWidth - innerWidth];
          }, name);
          const where = `${name}${extra ? " 2" : ""}${full ? " (full)" : ""}`;
          if (bad) problems.push(`${where}: ${bad}`);
          if (wide > 0) problems.push(`${where} is ${wide} px too wide`);
          if (over > 0) problems.push(`${where} scrolls by ${over} px`);
          problems.push(...(await badLines(page, true)).map((text) => `${where}, not one line: ${text}`));
        }
      }
      assert.ok(await page.evaluate(() => document.querySelector("#modes").getBoundingClientRect().bottom <= innerHeight), "the modes are in view");
      assert.deepEqual(problems, []);
      assert.deepEqual(page.errors, []);
      await page.close();
    });
  }
}

test("every button's editor fits without scrolling", { skip }, async () => {
  await Promise.all(WIDE.map(async ([width, height]) => { // at the same time: each page has its own process
    const page = await open(width, height);
    const problems = [];
    for (const full of [false, true]) {
      if (full) await page.evaluate(FULL);
      for (const name of await page.evaluate(() => pad.NAMES)) {
        await page.evaluate((n) => pick(pad.NAMES.indexOf(n)), name);
        for (const kind of await page.$$eval("[name=kind]", (list) => list.map((x) => x.value))) {
          await page.click(`label:has([name=kind][value=${kind}])`);
          for (const extra of ["", "#several", "#shift", "[name=layer][value=true]"]) {
            if (extra && !(await page.$(extra))) continue;
            await page.evaluate((x) => { if (x) document.querySelector(x).click(); }, extra);
            const over = await page.evaluate(() => $("p-buttons").scrollHeight - $("p-buttons").clientHeight);
            const where = `${width} ${name} ${kind} ${extra}${full ? " (full)" : ""}`;
            if (over > 0) problems.push(`${where} scrolls by ${over} px`);
            problems.push(...(await badLines(page, true)).map((text) => `${where}, not one line: ${text}`));
            await page.evaluate((x) => { const e = x ? document.querySelector(x) : null; if (e?.type === "checkbox") e.click(); else if (x) document.querySelector("[name=layer]")?.click(); }, extra);
          }
        }
      }
    }
    assert.deepEqual([...new Set(problems)], []);
    assert.deepEqual(page.errors, []);
    await page.close();
  }));
});

test("a phone: every tab fits the width", { skip }, async () => {
  const page = await open(390, 844);
  await page.evaluate(FULL);
  for (const name of TABS) {
    await tab(page, name);
    if (process.env.SHOTS) await page.screenshot({ path: `${process.env.SHOTS}/phone-${name}.png`, fullPage: true });
    assert.ok(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth), name);
  }
  assert.deepEqual(page.errors, []);
  await page.close();
});

test("L4 sends A, R4 a macro, and both undone", { skip }, async () => {
  const page = await open(1440, 733);
  const before = await stored(page, 0);
  await page.click("#pad [aria-label=L4]");
  await page.click("text=Another button");
  await page.click(".chips label:has([aria-label='A (Xbox B)'])");
  assert.equal(await status(page), "1 unsent change");
  await page.click("#pad [aria-label=R4]");
  await page.click("text=A macro");
  await page.click("#record");
  await page.evaluate(() => { recording.changes.push({ at: performance.now(), buttons: 2 }, { at: performance.now() + 60, buttons: 0 }); });
  await page.click("#record");
  assert.match(await page.textContent("#changes"), /L4 Sends A \(Xbox B\), not applied yet.*R4 Plays a macro, not applied yet/);
  await applied(page);
  assert.equal(await status(page), "Applied");
  const now = await page.evaluate(() => { const p = Profile.decode(sim.mem[0]); return [p.map[14], p.macros[1].steps[0].buttons]; });
  assert.deepEqual(now, [1, 2]);
  assert.match(await page.textContent("#changes"), /L4 Sends A \(Xbox B\) now.*R4 Plays a macro now/);
  await page.click(".undo >> nth=0");
  await page.click(".undo >> nth=0");
  assert.match(await page.textContent("#changes"), /L4 Back to normal, not applied yet/);
  await applied(page);
  assert.deepEqual(await stored(page, 0), before);
  await page.close();
});

test("Shift: the next button opens on its side, and the one after it does not", { skip }, async () => {
  const page = await open(1440, 733);
  await page.click("#pad [aria-label=PL]");
  await page.click("#shift");
  await page.click("#pad [aria-label=A]");
  await page.click("text=Another button");
  await page.click(".chips label:has([aria-label=Up])");
  assert.match(await page.textContent("#changes"), /A With PL held sends Up/);
  await page.click("#pad [aria-label=B]");
  assert.equal(await page.isChecked("[name=layer][value=false]"), true);
  await page.close();
});

test("using a changed profile sends it first", { skip }, async () => {
  const page = await open(1280, 720);
  await page.evaluate(FULL);
  await tab(page, "device");
  await page.click("[aria-label='Copy profile 1 to profile 3']");
  assert.equal(await status(page), "Copied to profile 3, not sent yet");
  await page.click("#profiles label:nth-child(3)");
  assert.equal(await page.evaluate(() => $("status").getBoundingClientRect().bottom > $("apply").getBoundingClientRect().top), true, "one row");
  await page.click("#use");
  await page.waitForFunction(() => $("status").textContent === "Profile 3 is in use");
  assert.deepEqual(await stored(page, 2), await stored(page, 0));
  assert.equal(await page.evaluate(() => isDirty()), false);
  await page.click("#pad [aria-label=R1]");
  await page.click("#turbo");
  assert.equal(await status(page), "1 unsent change");
  await page.close();
});

test("a profile that uses everything comes back the same", { skip }, async () => {
  const page = await open(1440, 733);
  await page.evaluate(FULL);
  await applied(page);
  const bytes = await stored(page, 0);
  assert.notDeepEqual(bytes, await stored(page, 1));
  for (const name of TABS) await tab(page, name);
  for (const { i } of await page.evaluate(() => Profile.BUTTONS.map((_, i) => ({ i })))) await page.evaluate((b) => pick(b), i);
  assert.deepEqual(await page.evaluate(() => Array.from(finish(draft(Profile.decode(sim.mem[0])), 0))), bytes);
  assert.deepEqual(await page.evaluate(() => Array.from(finish(drafts[0], 0))), bytes);
  await page.close();
});

test("errors fit one line and say what to do", { skip }, async () => {
  for (const [width, height] of WIDE) {
    const page = await open(width, height, { connected: false });
    assert.deepEqual(await badLines(page, false), []);
    await page.evaluate(() => { sim.fail = "Failed to receive the feature report."; });
    await page.click("#connect");
    await page.waitForFunction(() => $("off-text").textContent);
    assert.equal(await page.textContent("#off-text"), "Couldn't read it. Try the USB cable");
    assert.match(await page.getAttribute("#off-text", "title"), /Failed to receive/);
    assert.deepEqual(await badLines(page, false), []);
    await page.evaluate(() => { sim.fail = null; });
    await page.click("#connect");
    await page.waitForFunction(() => link === "on");
    await page.evaluate(FULL);
    const long = [
      "Your unsent changes are back", "Not changed. Try again, or use the USB cable", "Not applied. Try again, or use the USB cable",
      "The controller's firmware needs a different version of this page.", "The bootloader refused a step at 0x00000 (0x00).",
      "This file is for the 3C+ Dongle, but 3C+ is chosen", "Profile 4, R4 macro: can't read \"ABCDEFGHIJKLM…\". Example: A+Down 50",
      "This file is for another device, not for the Ultimate 3C+ or its adapter.", "Everything is written, but the bootloader did not accept it."];
    for (const text of long) {
      await page.evaluate((t) => say(t, true), text);
      assert.deepEqual(await badLines(page, true), [], text);
    }
    await page.close();
  }
});

test("Update, the 3C: check, install, and what may not be repeated", { skip }, async () => {
  const page = await open(1280, 720);
  await tab(page, "update");
  await page.evaluate(() => filesLoaded);
  await page.evaluate(() => { template = null; drawUpdate(); }); // a page without our firmware
  assert.deepEqual([await page.isDisabled("#install"), await page.isDisabled("#check"), await page.isVisible("#missing")], [true, true, true]);
  await page.evaluate(() => { // the real ones are in test_web_flash3c.mjs, and need 8BitDo's file here
    window.calls = [];
    template = new Uint8Array(4);
    drawUpdate();
    Object.assign(Flash3C, {
      readMicrocode: async () => "pad", complete: async (t, m) => m, makeTarget: async (s, i) => ({ ours: s === null && i === "pad" }),
      hidLink: async () => ({ close: async () => calls.push("close") }),
      check: async (l, t, o) => { calls.push(`check ${o.anyVersion}`); if (!o.anyVersion) throw Object.assign(new Error("no"), { code: "version" }); return { blocks: 29, differing: [0, 4096] }; },
      install: async (l, t, p, o) => { calls.push(`install ${t.ours} ${await o.confirm({ blocks: 29, differing: [0] })}`); p(0.5, "writing"); if (window.stays) return { written: 1, restarted: false }; if (window.broken) throw Object.assign(new Error("Stopped. Don't repeat this."), { state: "hidden" }); return { written: 1, restarted: true }; },
      restart: async () => !window.stays,
    });
    window.asked = [];
    window.confirm = (text) => asked.push(text) > 0;
  });
  const pick = (id, byte) => page.setInputFiles(id, { name: "x", mimeType: "x/y", buffer: Buffer.from([byte]) });
  assert.equal(await page.isDisabled("#install"), false);
  await page.click("#check");
  await page.waitForFunction(() => $("status").textContent === "Nothing written: 2 of 29 blocks differ");
  await page.click("#install");
  await page.waitForFunction(() => $("status").textContent.startsWith("Installed"));
  assert.match(await page.evaluate(() => asked.at(-1)), /can't bring 8BitDo's firmware back/);
  await page.evaluate(() => { window.stays = true; });
  await page.click("#install");
  await page.waitForFunction(() => $("status").textContent.startsWith("Written, but it didn't restart"));
  assert.deepEqual(await badLines(page, true), []);
  await page.evaluate(() => $("leave").click());
  await page.waitForFunction(() => $("status").textContent.startsWith("No answer"));
  assert.deepEqual(await badLines(page, true), []);
  await page.evaluate(() => { window.stays = false; $("leave").click(); });
  await page.waitForFunction(() => $("status").textContent === "It left the bootloader");
  await page.evaluate(() => { calls.length = 4; window.broken = true; });
  await page.click("#install");
  await page.waitForFunction(() => $("status").textContent.startsWith("Stopped"));
  assert.equal(await page.isDisabled("#install"), true);
  assert.deepEqual(await page.evaluate(() => calls), ["check false", "check true", "close", "install true true", "install true true", "close"]);
  await page.click("#models label:nth-child(2)");
  await page.evaluate(() => { Flash.parse = () => ({ open: false, device: "controller", name: "8BitDo's" }); });
  await pick("#firmware", 1);
  await page.waitForFunction(() => $("status").textContent.startsWith("Only our firmware here"));
  assert.equal(await page.isDisabled("#install"), true);
  for (const [n, device] of [[2, "controller"], [3, "adapter"]]) { // even with a good file: never tried on a real one
    await page.click(`#models label:nth-child(${n})`);
    await page.evaluate((d) => { Flash.parse = () => ({ open: true, device: d, name: "Ours" }); }, device);
    await pick("#firmware", 1);
    await page.waitForFunction(() => update.firmware);
    assert.deepEqual([await page.isDisabled("#install"), await page.isDisabled("#boot"), await page.isVisible("#missing")], [true, true, false]);
    assert.match(await page.textContent("#model-state"), /Installing is switched off/);
    await page.evaluate(() => $("install").onclick());
    assert.deepEqual([await page.evaluate(() => update.flashing), await badLines(page, false)], [false, []]);
  }
  assert.deepEqual(page.errors, []);
  await page.close();
});

test("Update, the 3C: the complete firmware beside the page needs nothing from the pad", { skip }, async () => {
  const page = await open(1280, 720);
  await tab(page, "update");
  await page.evaluate(() => filesLoaded);
  await page.evaluate(async () => {
    window.seen = [];
    template = null;
    Object.assign(Flash3C, {
      checkImage: async () => ({ name: "ultimate3c-full" }), readMicrocode: async () => { throw new Error("read"); }, makeTarget: async (s, i) => { seen.push([s, i.name]); return {}; },
      hidLink: async () => ({ close: async () => {} }), check: async () => ({ blocks: 29, differing: [] }),
    });
    builtIn = null;
    await take("AAAA", "ultimate3c-full"); // as the file beside the page does
    drawUpdate();
  });
  assert.deepEqual([await page.isVisible("#firmware-row"), await page.isVisible("#complete")], [false, true]);
  assert.deepEqual(await badLines(page, false), []);
  await page.click("#check");
  await page.waitForFunction(() => $("status").textContent.startsWith("Nothing written"));
  assert.deepEqual(await page.evaluate(() => window.seen), [[null, "ultimate3c-full"]]);
  await page.click("#models label:nth-child(2)");
  assert.equal(await page.isVisible("#complete"), false);
  assert.deepEqual(page.errors, []);
  await page.close();
});

test("Update, the 3C: no file to choose, and an update via 8BitDo first if the pad has no microcode", { skip }, async () => {
  const page = await open(1280, 720);
  await tab(page, "update");
  await page.evaluate(() => filesLoaded);
  await page.evaluate(() => {
    window.calls = [];
    builtIn = null;
    template = new Uint8Array(4);
    drawUpdate();
    Object.assign(Flash3C, {
      complete: async (t, m) => m,
      readMicrocode: async () => { if (window.blank) throw Object.assign(new Error("Update via 8BitDo first, then try again"), { code: "no-microcode" }); return "pad"; },
      makeTarget: async (s, i) => { calls.push([s, i]); return {}; }, hidLink: async () => ({ close: async () => {} }), check: async () => ({ blocks: 29, differing: [] }),
    });
    navigator.hid.requestDevice = async () => [{ opened: false }];
  });
  assert.deepEqual([await page.isVisible("#firmware-row"), await page.isDisabled("#check"), await page.textContent("#first")], [false, false, "Update via 8BitDo first"]);
  assert.deepEqual(await badLines(page, false), []);
  const check = async (expected) => {
    await page.click("#check");
    await page.waitForFunction((t) => $("status").textContent.startsWith(t), expected);
    assert.deepEqual(await badLines(page, true), []);
  };
  await check("Nothing written");
  await page.evaluate(() => { window.blank = true; say(""); });
  await check("Update via 8BitDo first");
  assert.deepEqual(await page.evaluate(() => calls), [[null, "pad"]]);
  await page.evaluate(() => { navigator.hid.requestDevice = async () => []; });
  await check("Nothing in the list?");
  assert.deepEqual(page.errors, []);
  await page.close();
});

test("the version: shown, compared with the page's own, and it says how presses are read", { skip }, async () => {
  const page = await open(1280, 720);
  const again = async (version, own) => {
    await page.evaluate(async ([v, mine]) => {
      disconnected("off");
      sim.version = v;
      pageVersion = mine;
      await connect(window.dev);
    }, [version, own]);
    const pressed = await page.evaluate(() => {
      const { show } = pad;
      let got = 0;
      pad.show = (now) => { got = now.pressed; };
      onInput({ reportId: 1, data: new DataView(Uint8Array.of(1, 0, 0x80, 0, 0, 0, 0, 0, 0, 0, 0).buffer) }); // button 1
      pad.show = show;
      return Profile.formatButtons(got);
    });
    return [await page.textContent("#version"), await page.evaluate(() => ($("newer").hidden ? "" : $("newer").textContent)), pressed];
  };
  assert.deepEqual(await again([0, 1, 0], "0.1.0"), ["Firmware 0.1.0", "Your controller already has this version, 0.1.0", "B"]);
  assert.deepEqual(await again([0, 0, 0], "0.1.0"), ["Firmware from before 0.1.0", "New: 0.1.0. Your controller has an older one", "A"]);
  assert.deepEqual(await again([0, 1, 0], "0.2.0"), ["Firmware 0.1.0", "New: 0.2.0. Your controller has 0.1.0", "B"]);
  assert.deepEqual(await again([0, 3, 0], "0.2.0"), ["Firmware 0.3.0", "Your controller has 0.3.0, which is newer than 0.2.0 here", "B"]);
  assert.deepEqual(await again([0, 1, 0], null), ["Firmware 0.1.0", "", "B"]); // the page's firmware has no version
  await page.evaluate(() => { pageVersion = "0.2.0"; drawUpdate(); disconnected("off"); });
  assert.equal(await page.isHidden("#newer"), true);
  assert.deepEqual(page.errors, []);
  await page.close();
});

test("writes that don't arrive are noticed", { skip }, async () => {
  const page = await open(1440, 733, { connected: false });
  await page.evaluate(() => { sim.dropWrites = true; });
  await page.click("#connect");
  await page.waitForFunction(() => $("off-text").textContent);
  assert.match(await page.textContent("#off-text"), /USB cable/);
  await page.close();
});

test("the ring of the tab shows after the keyboard only, and an empty bar is gone", { skip }, async () => {
  const outline = (page) => page.$eval("#tab-buttons", (e) => getComputedStyle(e).outlineStyle);
  let page = await open(1440, 733);
  assert.equal(await outline(page), "none");
  for (const name of ["live", "update"]) {
    await tab(page, name);
    assert.equal(await page.isVisible("#bar"), false, name);
  }
  await tab(page, "sticks");
  assert.equal(await page.isVisible("#bar"), true);
  await page.close();
  page = await open(1440, 733, { connected: false });
  await page.focus("#connect");
  await page.keyboard.press("Enter");
  await page.waitForFunction(() => link === "on" && document.activeElement === $("tab-buttons"));
  assert.equal(await outline(page), "solid");
  await page.close();
});
