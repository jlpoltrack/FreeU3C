// The Update tab. What is sent is in flash.js (3C+ and its dongle) and flash3c.js (3C); the rest of the page is in page.js.
// The choice at the top only selects what is shown: the device and the files must still match it.
// off: no way to install, until it has run on a real one.
const MODELS = {
  "3c": { name: "3C", state: "Works on the one 3C it was tried on, with Chrome on a Mac.", step: "Update via 8BitDo first",
    boot: "Turn it off, wait 15 seconds, hold L1 + R1, and plug in the USB cable.",
    again: "Hold L1 + R1, plug in, and install again: it goes on where it stopped.",
    stock: "Not from this page: the README says how. 8BitDo's Mac app didn't bring theirs back in three tries." },
  controller: { name: "3C+", off: true, state: "Installing is switched off: our firmware never ran on a real 3C+.", image: "Open firmware (.dat)",
    boot: "Turn it off, hold L1 + R1, and plug in the USB cable.",
    again: "Repeat steps 2 and 3: it goes on where it stopped.",
    stock: "Hold L1 + R1, plug in, and update it with 8BitDo Ultimate Software. We haven't tried this yet." },
  adapter: { name: "3C+ Dongle", off: true, state: "Installing is switched off: never tried, and it has no button to recover with.", image: "Open firmware (.dat)",
    boot: "Plug the dongle in, leave the controller off, and press the button.",
    again: "Repeat steps 2 and 3: it goes on where it stopped.",
    stock: "Do step 2, then update it with 8BitDo Ultimate Software. We haven't tried this yet." },
};
const PHASES = { reading: "Reading the Bluetooth part, nothing is written…", waiting: "Checking that boot mode is steady…", checking: "Comparing, nothing is written…", writing: "Writing, keep the cable in…",
                 verifying: "Checking what was written…", installing: "Installing, keep the cable in…" };
const update = {
  model: "3c",
  firmware: null, // the checked file, for the 3C+ and its dongle
  flashing: false, stopped: false, // stopped: the 3C must not be written again before someone has looked at it
};

let builtIn = null; // our complete firmware for the 3C, private, if it lies beside the page: needs nothing of 8BitDo's
let template = null; // the same without the microcode, which then comes from the pad
let pageVersion = typeof ULTIMATE3C_VERSION === "undefined" ? null : ULTIMATE3C_VERSION; // of the firmware that came with the page; builds before 0.1.0 have none

// How the page's firmware compares with that of the connected 3C. "" if one of the two isn't known.
function newer() {
  if (update.model !== "3c" || link !== "on" || /3C\+/.test(device.productName) || !pageVersion) return "";
  const order = Settings.compare(pageVersion, firmware);
  if (order === 0) return `Your controller already has this version, ${pageVersion}`;
  return order > 0 ? `New: ${pageVersion}. Your controller has ${firmware ?? "an older one"}` : `Your controller has ${firmware}, which is newer than ${pageVersion} here`;
}

function drawUpdate() {
  const m = MODELS[update.model], is3c = update.model === "3c";
  $("models").replaceChildren(...choice("model", Object.entries(MODELS).map(([key, { name }]) => [key, name]), update.model, (v) => {
    Object.assign(update, { model: v, firmware: null });
    drawUpdate();
    document.querySelector("[name=model]:checked").focus();
  }));
  $("model-state").textContent = m.state;
  $("newer").textContent = newer();
  $("newer").hidden = !newer();
  $("model-boot").textContent = m.boot;
  $("model-again").textContent = m.again;
  $("model-stock").textContent = m.stock;
  $("check").hidden = $("leave").hidden = !is3c;
  $("boot").hidden = is3c;
  $("first").textContent = m.step ?? "Choose the file";
  $("complete").hidden = !is3c;
  $("complete").textContent = builtIn ? "Not needed: complete firmware here. Private, don't share this folder" : "Once is enough. We need the Bluetooth part that it leaves";
  $("firmware-row").hidden = is3c;
  $("firmware-name").textContent = update.firmware?.name ?? m.image;
  const ready = is3c ? builtIn ?? template : update.firmware;
  $("missing").hidden = Boolean(ready || m.off);
  $("missing").textContent = is3c ? "This copy of the page has no firmware for the 3C" : "Choose the file first";
  $("check").disabled = !ready || update.flashing;
  $("install").disabled = !ready || update.flashing || update.stopped || Boolean(m.off);
  $("boot").disabled = update.flashing || Boolean(m.off);
  $("leave").disabled = $("pick-firmware").disabled = update.flashing;
  $("flashing").hidden = !update.flashing;
  for (const input of document.querySelectorAll("[name=model]")) input.disabled = update.flashing;
}

/* Files */

async function readFirmware(bytes) {
  const read = Flash.parse(bytes);
  if (!read.open) throw new Error("Only our firmware here. Use 8BitDo's software for theirs");
  if (read.device !== update.model) throw new Error(`This file is for the ${MODELS[read.device].name}, but ${MODELS[update.model].name} is chosen`);
  return read;
}

function filePicker(button, input, key, read) {
  $(button).onclick = () => $(input).click();
  $(input).onchange = async () => {
    const [file] = $(input).files;
    $(input).value = "";
    if (!file) return;
    update[key] = null;
    try {
      update[key] = await read(new Uint8Array(await file.arrayBuffer()));
      say("The file is right");
    } catch (e) { fail(e, "This file can't be read"); }
    drawUpdate();
  };
}
filePicker("pick-firmware", "firmware", "firmware", readFirmware);

/* Into the bootloader: the controller that is connected, or any device with the open firmware, or 8BitDo's dongle */

$("boot").onclick = async () => {
  try {
    const open = { usagePage: Settings.USAGE_PAGE, usage: Settings.USAGE };
    const dongle = update.model === "adapter";
    const target = (dongle ? null : device) ?? (await navigator.hid.requestDevice({ filters: dongle ? [open, Flash.STOCK_ADAPTER] : [open] }))[0];
    if (!target) return;
    const ownFirmware = target.collections.some((c) => c.usagePage === Settings.USAGE_PAGE);
    if ((isAdapter(target) || !ownFirmware) !== dongle) throw new Error(`That is ${dongle ? "a controller" : "a dongle"}, but ${MODELS[update.model].name} is chosen`);
    if (!confirm(`Restart ${target.productName || "the device"} in its bootloader? It does nothing else until it is installed again or restarted.`)) return;
    if (!target.opened) await target.open();
    if (ownFirmware) await target.sendFeatureReport(Settings.BOOT_REPORT_ID, Settings.BOOT_REPORT);
    else await Flash.bootStockAdapter(target);
    if (target === device) disconnected("off");
    say("Restarting in its bootloader");
  } catch (e) { fail(e, "It didn't restart. Plug it in again and retry"); }
};

/* Installing */

function progress(part, phase = "writing") {
  $("flashing").value = part;
  if (message?.text !== PHASES[phase]) say(PHASES[phase]);
}

// Runs one step with the bootloader that the person picks. Keeps the screen on, and other steps out.
async function withBoot(filter, step) {
  let boot = null, lock = null;
  try {
    [boot] = await navigator.hid.requestDevice({ filters: [filter] });
    if (!boot) { // often because the list was empty
      say(update.model === "adapter" ? "Nothing chosen" : "Nothing in the list? Unplug, wait 15 seconds, and do step 2 again");
      return;
    }
    update.flashing = true;
    drawUpdate();
    $("flashing").value = 0;
    lock = await navigator.wakeLock?.request("screen").catch(() => null);
    say(await step(boot));
  } catch (e) {
    if (["installing", "hidden"].includes(e.state)) update.stopped = true;
    fail(e, "Not finished. Repeat steps 2 and 3");
  } finally {
    lock?.release().catch(() => {});
    if (boot?.opened) boot.close().catch(() => {}); // it may be gone already
    update.flashing = false;
    drawUpdate();
  }
}

// After an installation that broke off, the 3C may report another version.
async function anyVersion(step) {
  try { return await step(false); } catch (e) {
    if (e.code !== "version" || !confirm("The controller doesn't report V1.00. Go on only to finish an installation that broke off.")) throw e;
    return step(true);
  }
}

async function with3c(boot, step) {
  const link = await Flash3C.hidLink(boot);
  try { return await step(link); } finally { await link.close(); }
}
async function target3c(link) {
  return Flash3C.makeTarget(null, builtIn ?? await Flash3C.complete(template, await Flash3C.readMicrocode(link, { onProgress: progress })));
}

$("check").onclick = () => withBoot(Flash3C.FILTER, (boot) => with3c(boot, async (link) => {
  const target = await target3c(link);
  const { blocks, differing } = await anyVersion((any) => Flash3C.check(link, target, { anyVersion: any, onProgress: progress }));
  return differing.length ? `Nothing written: ${differing.length} of ${blocks} blocks differ` : `Nothing written: all ${blocks} blocks are right already`;
}));

const install3c = (boot) => with3c(boot, async (link) => {
  const target = await target3c(link);
  const sure = ({ blocks, differing }) => confirm(`Install the open firmware? It writes ${differing.length} of ${blocks} blocks. Keep the cable in until it is done. This page can't bring 8BitDo's firmware back: see the README.`);
  const { restarted } = await anyVersion((any) => Flash3C.install(link, target, progress, { confirm: sure, anyVersion: any }));
  if (!restarted) throw new Error("Written, but it didn't restart. Press Leave bootloader below");
  return "Installed. Keep the cable in for 10 more seconds";
});

async function installPlus(boot) {
  const { firmware, model } = update;
  Flash3C.checkDevice(boot, model);
  const risk = model === "adapter"
    ? " The dongle has no button: if this firmware is faulty, it may stay unusable. Install dongle_bringup.dat first." : "";
  if (!confirm(`Install ${firmware.name}? It replaces the firmware that is on the ${MODELS[model].name} now.${risk}`)) return "Cancelled, nothing was changed";
  if (!boot.opened) await boot.open();
  await Flash.run(Flash.hidLink(boot), firmware.payload, (part) => progress(part));
  return "Installed. If it doesn't restart, plug it in again";
}

$("install").onclick = () => MODELS[update.model].off || (update.model === "3c" ? withBoot(Flash3C.FILTER, install3c) : withBoot(update.firmware.filter, installPlus));

// Unplugging doesn't end the 3C's boot mode, and its battery would run down.
$("leave").onclick = () => withBoot(Flash3C.FILTER, (boot) => with3c(boot, async (link) => {
  if (!await Flash3C.restart(link)) throw new Error("No answer: it may still be in the bootloader. Try again");
  return "It left the bootloader";
}));

addEventListener("beforeunload", (e) => { if (update.flashing) e.preventDefault(); });
drawUpdate();
onLink = drawUpdate;
// Our firmware beside the page. The complete one is private and mostly not there: then the page goes on without it.
async function take(text, name) {
  try {
    const image = await Flash3C.checkImage(Uint8Array.from(atob(text), (c) => c.charCodeAt(0)));
    if (image.name === name) builtIn = image;
  } catch (e) { console.warn(`${name}.js is not the build that this page knows`); }
}
const script = (src) => new Promise((done) => {
  document.head.append(Object.assign(document.createElement("script"), { src, onload: () => done(true), onerror: () => done(false) }));
});
const filesLoaded = (async () => {
  if (await script("ultimate3c-full.js")) await take(ULTIMATE3C_FULL, "ultimate3c-full");
  if (ULTIMATE3C_TEMPLATE) template = Uint8Array.from(atob(ULTIMATE3C_TEMPLATE), (c) => c.charCodeAt(0)); // checked once it is whole
  drawUpdate();
})();
