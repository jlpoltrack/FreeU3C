#!/usr/bin/env node
// The README's pictures of the settings page, with a simulated controller: node tools/readme_shots.mjs [DIR]   (default docs/images)
// Needs Playwright. Run it again when the page looks different.
import { createRequire } from "node:module";
import { fileURLToPath } from "node:url";
import { FULL, simulate } from "../tests/web3c/page_sim.mjs";

const DIR = process.argv[2] ?? fileURLToPath(new URL("../docs/images", import.meta.url));

// Runs in the page: a controller that is moved about, so that the Live tab has something to show.
function moving() {
  const other = dev.receiveFeatureReport.bind(dev);
  let ms = 1000;
  dev.receiveFeatureReport = async (id) => {
    if (id !== Live.REPORT_ID) return other(id);
    const v = new DataView(new ArrayBuffer(1 + Live.SIZE)), t = (ms += Live.POLL_MS) / 1000;
    const list = (at, values) => values.forEach((x, i) => v.setInt16(1 + at + 2 * i, x, true));
    [Live.REPORT_ID, Live.VERSION, 5, 5, 0].forEach((x, i) => v.setUint8(i, x)); // on USB power, with a host
    v.setUint32(5, ms, true);
    v.setUint32(9, 1 << Profile.BUTTONS.indexOf("A"), true);
    v.setUint32(13, 1 << Profile.BUTTONS.indexOf("A"), true);
    list(16, [2048, 2048, 2500, 1800]);
    list(24, [0, 0, 16000, -9000]);
    list(32, [200, -300, 4080]);
    list(38, [[70, 1.9, 0], [45, 2.7, 1], [25, 1.1, 2]].map(([size, speed, from]) => size * 16.384 * Math.sin(speed * t + from)));
    list(50, [0x86d7 - 0x10000, 1500, 4050]);
    v.setUint8(57, 90);
    v.setUint8(59, 1);
    return v;
  };
}

const browser = await createRequire(import.meta.url)("playwright").chromium.launch();
const page = await browser.newPage({ viewport: { width: 1280, height: 720 }, deviceScaleFactor: 2 });
await page.addInitScript(() => Object.defineProperty(navigator, "hid", { value: { requestDevice: async () => [window.dev], getDevices: async () => [], addEventListener() {} } }));
await page.goto(new URL("../web/index.html", import.meta.url).href);
await page.evaluate(simulate);
await page.evaluate(moving);
await page.click("#connect");
await page.waitForFunction(() => link === "on");
await page.evaluate(FULL);
await page.click("#apply");
await page.waitForFunction(() => $("status").textContent !== "Sending…");
await page.evaluate(() => pick(15)); // R4, with its macro
for (const [tab, wait] of [["buttons", 300], ["sticks", 300], ["aim", 300], ["live", 11000]]) { // Live shows the last 10 s
  await page.click(`#tab-${tab}`);
  await page.waitForTimeout(wait);
  await page.screenshot({ path: `${DIR}/page-${tab}.png` });
}
await browser.close();
