# FreeU3C

Open firmware for the 8BitDo Ultimate 3C Bluetooth controller (Yichip YC3121 family). It works as a generic, Xbox-style, Xbox Elite-style, Switch Pro or DualShock 4 gamepad, over USB and Bluetooth.
Firmware for the Ultimate 3C+ Wireless is in the repo, but unfinished ([state](docs/3c-plus.md)).

**Not made or supported by 8BitDo.** Names are used only to say which hardware this is for. Installing it is at your own risk: it can leave the controller unusable, and it may cost you the warranty.

![The settings page: a picture of the controller, and what each button does](docs/images/page-buttons.png)

**[Web flasher and settings page](https://jlpoltrack.github.io/FreeU3C/)**, for Chrome or Edge on a computer. Installing: [below](#install-ultimate-3c-bluetooth-only). It also works from a download of this repo: open `web/index.html`.

## Status

Started 2026-12-27. **Ultimate 3C:** version 0.1.1 runs on one real controller, installed from the settings page. [Going back](#going-back-to-8bitdos-firmware) to 8BitDo's firmware worked, with our tool only. **Not proven yet:** charging from low to full, and the switch-off at low battery.
What is in it, and its known problems: [CHANGELOG.md](CHANGELOG.md). What was tried: [docs/validation.md](docs/validation.md).

**Tried on macOS only.** All five modes work there over Bluetooth; generic, Switch and DualShock 4 mode also over USB. A real Switch, Windows, Android, iOS and Linux are **not tested**:
those parts come from public documentation and an emulated pad. **[Which mode works where](docs/compatibility.md)**

**Ultimate 3C+ and its adapter:** never run on a real one. Do not flash them yet.

## Features

**Connections**

- **Five modes:** generic, Xbox, Xbox Elite, Switch Pro and DualShock 4, each over USB and Bluetooth. A button held at power-on chooses the mode. A new 3C starts in Switch Pro mode.
- **Four paired devices,** chosen with the D-pad at power-on. Each mode has its own pairings.
- **Rumble, player lights and motion** (motion in Switch and DualShock 4 modes).

**Buttons**

- **L4, R4, PL and PR** are buttons of their own in generic mode, Xbox Elite paddles over Bluetooth, or stand for other buttons in any mode.
- **Four profiles,** switched on the controller. Each mode can remember its own.
- **Remapping, turbo, and macros** on the back buttons, with a recorder.
- **Shift button:** while it is held, the other buttons send something else.

**Sticks and motion**

- **Dead zone and response curve** for each stick, and calibration.
- **Slow aim:** a held button makes the sticks finer.
- **Gyro aiming** in generic and both Xbox modes: turning the controller moves the right stick, always or while a button is held.

**Settings page**

- All of this in the browser, without 8BitDo's app. Profiles can be saved to a file.
- **Live view:** buttons, sticks, gyro, temperatures and battery, with a CSV log.
- Vibration strength.

Turbo, pairing, calibration and lights work as in [8BitDo's manual](https://download.8bitdo.com/Manual/Controller/Ultimate/Ultimate-3C-Bluetooth-Controller-EN.pdf).
Not included: waking a Switch by shaking.

| Sticks | Motion | Live |
|---|---|---|
| ![Dead zone and response of both sticks](docs/images/page-sticks.png) | ![Aiming by moving the controller](docs/images/page-aim.png) | ![Battery and gyro, live](docs/images/page-live.png) |

The pictures show a simulated controller.

## Install (Ultimate 3C Bluetooth only)

You need a computer with Chrome or Edge, a USB data cable, and the controller. **Read [Status](#status) first.** Installing from the page worked both times it was tried, on one controller, with Chrome on a Mac.

1. Check the model. It must be the **Ultimate 3C Bluetooth**, not the 3C+ or another Ultimate.
2. Update the controller via 8BitDo first, with [their software](https://support.8bitdo.com/). Once is enough. The Bluetooth part of the firmware is theirs, and the page takes it from what that update leaves in your controller.
   Not tried yet on a controller that still runs 8BitDo's firmware. If their software offers no update, the page can't install: it says so, and changes nothing.
3. Open the [web flasher](https://jlpoltrack.github.io/FreeU3C/) in Chrome or Edge. Choose **Update**, then **3C**.
4. Boot mode: turn the controller off, wait 15 seconds, hold L1 + R1, and plug in the cable.
5. Press **Check only**. It writes nothing.
6. Press **Install**, and keep the cable in until the page says it is done, and 10 seconds more.

**When it gets stuck:** repeat steps 4 and 6; it goes on where it stopped. If it stays in boot mode, open "If it breaks off" and press **Leave bootloader**. Unplugging doesn't end boot mode.
If boot mode doesn't come up, unplug, hold Home for 10 to 20 seconds, and try step 4 again.

### Going back to 8BitDo's firmware

Done once, on 2026-12-31, from 0.1.0 to 8BitDo's V1.00: everything tried afterwards worked. It needs a computer with [uv](https://docs.astral.sh/uv/), a download of this repo, and
8BitDo's V1.00 file for the 3C. V1.01 doesn't work here.

1. Start boot mode as in step 4 above.
2. In the repo's folder: `uv run --with hidapi tools/pad_flash.py --write V1.00.dat`, with the path of the file. It checks the controller and the file, and asks before it writes.
3. Keep the cable in until it says it is done, and 10 seconds more.

8BitDo's own Mac app (V1.0.23) doesn't do it: it looks like a normal install, but ours is still there. Tried three times. The page can still use what it leaves, so step 2 above works. Their Windows app is untested.

## Layout

| Folder | Holds |
|---|---|
| `src/` | Firmware that any pad can share |
| `boards/ultimate3c/` | What only the 3C has: chip, radio, pins, linker script |
| `boards/ultimate3c_plus/` | The same for the 3C+, and its 2.4 GHz adapter |
| `cmake/` | Toolchain files, strict warnings |
| `tests/` | Host tests and the emulated pad |
| `web/` | Page for settings and firmware updates (WebHID) |
| `tools/` | Firmware file, analysis and check scripts |
| `docs/` | Hardware notes, firmware guide, test results |
| `third_party/` | Vendored code and licence texts |

Some docs and comments name notes that aren't published: `docs/analysis/`, `notes.md`, `first-session.md` and `second-session.md`. They are about 8BitDo's own firmware, or logs of our tests.

## Build

Needs CMake, Ninja, Python 3 and the Arm GNU Toolchain 15.3. The radio's microcode is not included: the
firmware uses the copy that stock v1.00 or v1.01 left in the controller's flash.

    cmake -G Ninja -S . -B build/m0 -DCMAKE_TOOLCHAIN_FILE=cmake/cortex-m0.cmake
    cmake --build build/m0

Tests: [AGENTS.md](AGENTS.md). For the 3C+: [docs/3c-plus.md](docs/3c-plus.md).

## Usage

**Gyro not working?** Unplug the cable, hold Home for 3 seconds, wait 10 seconds, press Home. More in [docs/power-on.md](docs/power-on.md#if-gyro-or-motion-doesnt-work).

Choosing a device and a mode at power-on, with pictures: [docs/power-on.md](docs/power-on.md).
While it is on and not connected, anyone nearby can pair with it, as with 8BitDo's firmware.
Modes, buttons and lights: [docs/firmware.md](docs/firmware.md).
Modes and platforms: [docs/compatibility.md](docs/compatibility.md).
To do, and what was tried on a real controller: [docs/validation.md](docs/validation.md).
Chips in the other Ultimate 3 models: [docs/ultimate3-family.md](docs/ultimate3-family.md).

## License

MIT, see [LICENSE](LICENSE). It also lists the third-party parts and their licences: cryptdo8 and TinyUSB (MIT, texts in `third_party/`), and WCH's libraries for the 3C+ (Apache-2.0).
