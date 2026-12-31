# Firmware

0.1.1 runs on a real 3C: `validation.md` says what was tried. The rest is tested only in an
emulated pad (`tests/pad_emu.py`), which follows our notes on the hardware: that proves
the code does what the notes say, not that the notes are right.

Size: 40 KB of flash, 8 KB of RAM. Code can grow to 64 KB ("Radio microcode").
By estimate the main loop takes 8,000 of the 24,000 clocks in
each millisecond, and most of one when it reads the motion sensor.

## Using it

Choosing a device and a mode, with pictures: `power-on.md`.

| Hold at power-on | Mode | USB ID | Player light |
|---|---|---|---|
| B | Generic gamepad: every button separate | `1209:0001` | 1 |
| X | Xbox Elite: Xbox 360 on USB, Elite Series 2 with paddles on Bluetooth | `2dc8:310b` | 2 and 3 |
| R + X | Plain Xbox: the same on USB, Xbox One S on Bluetooth | `2dc8:310b` | 2 |
| Y | Switch Pro Controller | `057e:2009` | 3 |
| A | DualShock 4 | `054c:05c4` | 4 |
| L + R | Bootloader | `2dc8:2088` | |

**Four devices:** hold a D-pad direction at power-on to choose a host: Up, Right, Down, Left are 1 to 4, and that light blinks.
Each comes back with the mode it used last, and a mode button can be held as well. Without a direction, the last device is used.
Every mode of every device has its own Bluetooth address and pairing, so pairing one never replaces another.
**[?]** Three buttons at once (Up + R + X) could be misread if the button matrix has no diodes: check on the pad.

Buttons and lights follow [8BitDo's manual](https://download.8bitdo.com/Manual/Controller/Ultimate/Ultimate-3C-Bluetooth-Controller-EN.pdf):

| Do | For |
|---|---|
| Press Home; hold 3 s | On; off (on battery the power goes 10 s later, see "Soft off") |
| Hold Pair 3 s | Look for a new host. The old one is forgotten once the new one has paired |
| Hold a button, press Star once | Turbo while it is held. Again: off |
| Hold a button, press Star twice | Automatic turbo: runs by itself, pauses while the button is held. Star once: off |
| Hold L4, R4, PL or PR and other buttons, press Star | The back button now presses those. Saved |
| Hold L4, R4, PL or PR, press Star | Clears that |
| Hold L1 + R1 + Minus + Plus 8 s | Stick calibration: turn both sticks around, then press the same buttons to save. Gives up after 60 s |

Our own additions, as the manual has nothing for them:

| Do | For |
|---|---|
| Hold D-pad Left or Right, press Star | Previous or next profile. The player lights blink its number |
| Press L4, R4, PL or PR with a macro on it | Play the macro: once, or for as long as it is held. Pressing it again stops it |

- **Four profiles** (3C+: three), one per player light, for all modes, set up on the settings page. Each holds what every button does,
  turbo, stick dead zones and response curves, gyro aiming, slow aim, a shift layer, and a macro for each back button: up to 32 steps of 20 ms to 10.23 s, buttons
  only. Mapping a back button with Star changes the profile in use and removes that button's macro.
- **Each mode remembers the profile it used last.** A switch on the settings page turns that off: then all modes share one.
  Turning it on again starts every mode with the profile now in use.
- **Turbo** works on everything but the D-pad, Home and stick directions. What was set on the
  pad is forgotten when it disconnects or switches off; what a profile sets stays.
- **A back button without a mapping** is a button of its own in generic mode, and a paddle in Elite mode over
  Bluetooth: R4, PR, L4 and PL are P1 to P4. Elsewhere it does nothing, as those controllers have no such button. Home and stick directions can't be mapped.
- **Shift layer:** a button set to Shift sends nothing itself. What is pressed while it is held uses the second set of
  mappings, and keeps it until let go, so letting go of Shift never changes a button in mid-press. There, a mapped
  button replaces a macro. Turbo counts after mapping, in both layers.
- **Slow aim** scales the right stick, with gyro aiming included, while a chosen button is held; the left stick on request.
- **Gyro aiming** (`src/gyro_aim.c`) adds the pad's turning to the right stick in generic and both Xbox modes: always, or
  while chosen buttons are held or not held. Its directions follow the documented axes and are **[?]** until tried on a pad.
- **The gyro's zero** is set again whenever the pad has lain still for half a second to a second. A slow steady
  turn can look the same, so a zero more than 2 degrees/s away from the last must come up 8 times in a row.
- **Status LED:** on = connected, slow blink = calling the known host or calibrating, fast = waiting
  to be paired. **Mapping LED:** blinks while turbo, a macro or a mapped back button is at work. **Power
  LED:** on = charging, off = full, blinks = low.
- **Off by itself** 10 s after the host disconnects (stock: at once; ours tries to reconnect first), after 1 min without a connection, 15 min without use, or when the battery stays
  below 3.3 V. On USB power, "off" leaves only the charge light.
- **USB is used whenever a computer is there**, Bluetooth otherwise. A plain charger counts as no
  computer after 2 s.
- **Vibration strength** on the settings page scales every mode's rumble. The pad also buzzes once, for 0.8 s, when the battery
  falls to 5 % on battery power. Both Xbox modes report the battery over Bluetooth, in four steps: the format has only two bits for it.
- **Elite mode's report** has the size and byte positions of a real Elite Series 2 on Bluetooth Classic (`045e:0b05`). **[?]** until tried on this pad.
  - **Real controller:** xpadneo publishes [its descriptor](https://github.com/atar-axis/xpadneo/blob/master/docs/descriptors/xbe2_linux.md): 39 bytes, View in byte 16,
    paddles in 17, profile in 19, AC Home in report 2, battery in report 4. Ours is written separately, shorter, and leaves out its settings reports.
  - **Windows:** a [driver database](https://treexy.com/products/driver-fusion/database/id/bthenum/00001124-0000-1000-8000-00805f9b34fb-_vid/0002045e_pid/) lists this ID on Bluetooth Classic under Microsoft's
    "Bluetooth XINPUT compatible input device" (seen only as a search summary). The Ultimate 2 project's LE pad with this ID gets no XInput; its Classic pad is reported to work on Windows.
    For the paddles, Steam's *Xbox Extended Feature Support* driver may be needed.
  - **Mac, iPhone:** Apple makes paddles only for `0b02` and `0b05`, and reads them from byte 17 while byte 19 is 0
    ([tests on another 8BitDo pad](https://github.com/craigmdennis/8bitdo-ultimate-toolkit/tree/u2w-xbox-rumble/u2w_xbox)). An iPad on iPadOS 15 would not pair with the Ultimate 2's version.
  - **Linux, Android:** the [Ultimate 2 project](https://github.com/ClosetPie107/8bitdo-ultimate2-custom-firmware) reports all four paddles working. SDL reads the same bytes.
  - **Not tested on Windows** (the owner has none). First check there: does Elite mode show up as an XInput pad (`joy.cpl`, then a game outside Steam)? If not, swap the two Xbox modes' keys in `chosen_mode` (`src/app.c`).
- The Xbox, Nintendo and Sony IDs are what makes hosts accept those modes, and `1209:0001`
  is a shared test ID. Settle all of them before any public release.

## Compared with the stock firmware

From 8BitDo's manual, product page and the v1.01 code. Missing here:

| Stock feature | How stock does it | Where |
|---|---|---|
| Shake to wake a Switch | Not connected: quick turns back and forth within 1 s. Then command `70` with the paired console's address and key (Switch 1), or probably Bluetooth LE advertising with data learned by a scan after pairing (Switch 2). Left out: no Switch here to test with | `0x0101CE1C`, `0x01023390`, `0x0102A98C`, `0x0101D798` |
| Home for 8 s forces the pad off | Unknown; may be in the hardware | manual only |

Differences on purpose: L4 + Star makes the button itself again in generic mode, where stock leaves it
dead; Pair needs the manual's 3 s, where the stock code needs only 1 s.

Only here: the generic, Xbox, Xbox Elite and DualShock 4 modes over Bluetooth, the back buttons as separate inputs,
gyro aiming, slow aim, response curves, a shift layer, profiles, macros and settings without 8BitDo's app, debounce, and a low-battery cut-off.

## Files

**Common, in `src/`**, for the 3C now and other pads later. Tested on the host unless noted:

| File | Does |
|---|---|
| `mode`, `mode_xbox`, `mode_switch`, `mode_ds4`, `hid_report` | One encoder per mode, for both USB and Bluetooth |
| `hid_map` | Finds the reports in a HID descriptor, for the services of Bluetooth LE |
| `switch_memory` | The calibration and colours a Switch reads |
| `store` | Settings, profiles, mode, pairings and calibration in two alternating flash sectors with a checksum |
| `triggers` | Trigger travel behind the profile's mapping, for pads with analog triggers |
| `sticks`, `stick`, `settings`, `report_pacer`, `debounce`, `battery`, `holds` | As named. The battery's voltage table is still the 3C's |
| `profile`, `extras`, `macro`, `gyro_aim` | Profiles; mapping and turbo; playing macros; gyro to right stick |
| `profile_report` | Moves profiles to and from the settings page |
| `main`, `app` | Main loop, link and power decisions. Runs on a real 3C |
| `usb_link`, `usb_xinput` | TinyUSB descriptors, Xbox 360 interface. Xbox 360 interface: emulator only |
| `imu` | Motion sensor: all five types that stock supports. On a real 3C: the part with ID 0x86; the others in the emulator only |

**One pad, in `boards/ultimate3c/`:**

| File | Does |
|---|---|
| `pad_config.h` | What the common code needs to know: name, flash addresses, stick limits, pairing size |
| `pad.cmake`, `app.ld` | Its images and memory layout |
| `bt`, `bt_link`, `sdp` | Bluetooth: set-up, pairing, reconnecting and reports, by polling the radio's rings; our own service records. Host tests |
| `radio_ring`, `radio_blob` | Radio packets and start-up blob; formats in `radio.md`. Host tests |
| `stock_cal` | Reads the stock app's stick calibration. Host tests |
| `radio`, `radio_in_place`, `rom`, `flash`, `identity` | Radio start, ROM calls, saved data, per-pad address and factory calibration |
| `startup.S`, `soc` | Entry table, watchdog, clock, tick, sleep, bootloader entry |
| `recovery` | The way to the bootloader: L + R, after a hang, or on request |
| `board`, `lights`, `adc`, `rumble`, `i2c` | Pins, what the lights show, sticks and battery, motors, motion sensor's bus |
| `dcd_yc3121`, `tusb_config.h` | TinyUSB controller driver and settings |

**The 3C+**, in `boards/ultimate3c_plus/`: hardware notes, Bluetooth LE, state and build in `3c-plus.md`.

**Another pad** gets its own folder and is built with `-DPAD=<folder>`. It must supply `pad_config.h`, `tusb_config.h`, `pad.cmake`,
and the code behind these headers in `src/`: `soc`, `board`, `lights`, `recovery`, `adc`, `rumble`, `i2c`, `flash`, `identity`,
`radio`, `bt`. The host build compiles the common code for a made-up pad too (`tests/other_pad/`), so that nothing of the 3C creeps back in.

Images in `build/m0`:

| Image | Use |
|---|---|
| `bringup` | **First image to flash.** Little more than the watchdog and the way back to the bootloader |
| `trial` | Second. The whole firmware, but it writes no flash and never sleeps |
| `ultimate3c` | The firmware |
| `boot_test` | Emulator only. **Never flash it** |

`bringup`, `stages` and `console` leave the debugger's pins PA14 and PA15 alone, so they assume USB power and never
light player light 3. `ultimate3c` and `trial` use both pins, which probably ends SWD access until the next reset.

## Radio microcode

It is 8BitDo's or Yichip's, so it is not in the repo. There are two kinds of our firmware:

| Image | Microcode | For |
|---|---|---|
| `ultimate3c` | The copy that the stock app left in flash (`radio_in_place.c`) | Can be shared. Installed over V1.00 |
| `ultimate3c-full` | Inside the image (`radio_built_in.c`), and only that one is used | **Private, never share it.** Goes without V1.00 |

The Live tab shows which one is in use ("Bluetooth part"). `ultimate3c-stub` is the second kind with a stand-in, for the emulator; it can't run a radio.

`ultimate3c`:

- v1.00 has the microcode at `0x01030BBC`, v1.01 at `0x01030BC4`: the same 7988 bytes. Both places are tried, then the whole app area is scanned. The CRC must match.
- Our images end before `0x01028000`, a whole 32 KB flash window below it: the chip mixes blocks within a window.
- **A pad must have stock v1.00 or v1.01 on it when it is flashed**, and the flashing tool must not erase more than our image. The rest stays intact: seen on the pad.
- Without the microcode there is no USB, sticks or Bluetooth. The pad then goes to the bootloader, or on battery switches off.

`ultimate3c-full`, for the owner's own pad:

- `tools/make_images.sh` builds it into `build/private/` if 8BitDo's V1.00 file is in `vendor/stock-firmware/` (`-DRADIO_BUILT_IN=ON`). Git ignores both.
- **The microcode sits at offset `0xE000`, in two flash blocks of its own** (`app.ld`). Code that reaches it stops the link. The rest may grow to 56 KB; it has 40.
  So tools can find it, and the blocks between two versions of ours stay as they are.
- `pad_flash.py --image ultimate3c-full build/private/ultimate3c-full.bin`, without V1.00. It sends the full `0x1D000` bytes, blank after our image: the way that is proven on the pad. An install of only our size isn't tried.
- On the page: `node tools/page_firmware.mjs build/private/ultimate3c-full.bin` writes `web/ultimate3c-full.js`, ignored by git. If it is there, the Update tab installs it and doesn't look in the pad.
- After it, `ultimate3c` needs V1.00 again, as always.

**The microcode from the pad itself** (page only; worked on a pad, 2026-12-31: with V1.00 staged by our tool, and with V1.01 staged by 8BitDo's Mac app). In boot mode READ gives back what the last update staged. So after one
update with 8BitDo's software, V1.00 or V1.01, the page can:

1. read the microcode from staging, at our place or either of theirs, and check its hash;
2. put it into our image: `web/ultimate3c-template.js`, the complete image up to `0xE000`, which is all ours and may be public. `page_firmware.mjs` writes it too;
3. check the whole against the pinned hash of `ultimate3c-full`, and install that.

Nothing of 8BitDo's passes through us. With a blank staging area, on a pad that never had an update, the page asks for that update. It takes no file of theirs (owner, 2026-12-31). While the template is empty, it can't install.

**If such an install breaks off**, staging still holds one whole copy: ours is written and checked before theirs is erased, and between two of ours those blocks
stay. Simulated for a break in every block, from V1.00, V1.01, `ultimate3c` and an older `ultimate3c-full`. This covers what we write to staging; the bootloader's own copying
into place is out of our hands. **The other way it does not hold:** from `ultimate3c-full` to `ultimate3c` or V1.00 there is no whole copy for a while. Those need
the V1.00 file anyway, so repeat with that.

- `tests/test_no_microcode.py` searches every tracked file for the microcode, by hashes of its pieces.

## Design choices

Open to change:

- **Debounce adds no delay**, at the cost that one noise spike counts as a press.
- **Stick calibration:** the user's, else the factory's, else learned: centre at start,
  range as the sticks move.
- **The radio is polled every millisecond**, not by interrupt.
- **The radio ring's pointers are checked on every use**, because the radio core can
  change them. If the core stops answering for 3 s it is restarted.
- **Saved data goes in raw flash `0x01050000`-`0x01051FFF`**, which looks unused by stock.
  The code can't erase anywhere else, and refuses a sector holding anything it did not
  write. A dump must confirm that the area is blank.
- **The Bluetooth address** comes from the chip's own number, but differs from stock's, so
  that hosts don't use an old pairing.
- **A host that has lost its key** ends every call at once. After three such calls the pad stops calling and waits to be paired. The old pairing stays until there is a new one.
- **Bluetooth LE is left out on the 3C.** The 3C+ has nothing else.
- **The Switch does not see factory calibration** from the pad: sticks are already
  calibrated, so it gets fixed ideal values.

## Start order

1. Watchdog, before RAM is set up, and clear any interrupts the bootloader left on.
2. RAM, reset cause, clock, tick.
3. Pins. On battery PA7 (power hold) goes high at once and never low in between: a dip might upset the motion sensor. If the start hangs after that, the
   watchdog resets the pad after about 3 s, and that next start lets go of the power. On USB PA7 stays low for the first 5 s, so unplugging ends any hang.
   Then read the buttons: L + R means recovery.
4. Interrupts on.

`recovery.c` goes to the bootloader instead of step 3 if the last run hung or L + R are
held, before interrupts have ever been on. It starts the radio core first, as the
bootloader probably expects, but goes there even if that fails. After a hang on battery
it lets go of the power, so the pad switches off instead of draining the cell.

Faults and unused interrupts wait for the watchdog, so they count as a hang. Nothing in RAM survives a restart (seen), so a crash
that restarts at once, without the watchdog's mark, isn't noticed.
`+0x9C` in the entry table works as an entry of its own, as some Yichip
bootloaders need.

## Sleep test

`soc_sleep` uses the standard `wfi` instruction. No clear use of it was found in
the stock app, and the related YC3122 has a separate enable bit for it, so it needs
its own test. The datasheet says peripherals keep running in light sleep. The
watchdog runs from the CPU clock, so deep sleep could stop it.

Protections:

- The watchdog starts before anything else, with its clock forced on, and resets the
  pad in about 3 s (measured). Only a new tick kicks it: if ticks stop, so do the kicks.
- Deep sleep is switched off, whatever the bootloader left set.
- No sleep for the first 10 s, so a debugger can get in after every start.
- After a watchdog reset the pad does not sleep again until its next normal start.
  If the bootloader hides the reset cause, the pad would instead repeat 10 s awake
  and a reset, which can still be recovered.

The `bringup` image tests this, in this order, each button held for 1 s. Player light 1
blinks while it runs. **It runs on USB power only,** as it never holds the power: unplugging the cable should always
switch the pad off. Steps, in order: `second-session.md`.

`stages` is `trial` with one more lamp per step of the start, for a pad on which `trial` stays dark. It never holds the power either.
`console` has a USB serial port (`1209:0002`) and runs one step of the start per key: `second-session.md`, part E. It never holds the power.
The other images hold it on USB only after the main loop has run for 5 s.

At every start it first shows the chip's reset causes for 1 s with the Status LED on, then for 1 s
as they read after clearing, with the Mapping LED on. Player lights 1, 2 and 4 are bits 0, 1 and 2.
Bit 1 (light 2) is the watchdog, and with it set the pad goes to boot mode. Note both:
if light 2 is on at a normal start, or stays on after clearing, no image of ours can run
until `soc_was_hung` is changed.

1. Home: the pad must appear in boot mode (`2dc8:2088`). Also try L + R at power-on.
   If neither works, stop.
2. A: hangs on purpose. **The pad must reset by itself in about 3 s** and then appear in
   boot mode. If not, stop: sleep is not safe to try.
3. X: starts the radio core, which USB, sticks and Bluetooth all need. Status LED on = it answered within
   0.1 s, blinking = within 1 s, off = failed. Mapping LED on = our ring to it is empty and in the right place.
4. Minus: sleeps between ticks. The light must keep blinking, with less current. If it
   only blinks for a few seconds and then resets, sleep does not work.
5. B: interrupts off and asleep for good, to prove the watchdog still resets the pad
   **while asleep**. This is the one test that could leave it stuck, so first
   confirm that unplugging switches the pad off.

**Until 4 and 5 have passed, `ultimate3c` is built with `SOC_SLEEPS=0`** (`pad.cmake`) and never sleeps.

## Report rate

**Over USB,** in generic and both Xbox modes: buttons at once (the computer asks every 1 ms), sticks alone at most every 4 ms (250 Hz, owner's choice, `USB_STICK_MS`). The last
position is always sent. Switch sends every 8 ms and DualShock 4 every 4 ms. The chip can do more: 9999 reports of 20 bytes in 10.0 s, none missing (`console`, 2026-12-30).

**Over Bluetooth,** stick changes go out at most every 8 ms (125 Hz). In generic and both Xbox modes button changes go at once and
nothing is sent when nothing changes. Switch and DualShock 4 modes send motion data steadily at that
rate, so a button can wait that long. The radio's own interval can add to all of this.

The firmware also accepts 20 ms (50 Hz) in the settings report, but the page has no control for it. **[?]** Measure
the battery current at both rates, with a test script that sets each mode: if 20 ms saves less than about 10 %, delete the setting.

## Settings page

`web/index.html` uses WebHID, so it needs Chrome or Edge on a computer. It opens
straight from disk. `tests/test_web_page.mjs` tries it in Chromium with a simulated controller; on a real 3C settings, macros and profiles
work over USB and Bluetooth (macOS, 2026-12-30).

- **Tabs:** Buttons, Sticks (with slow aim), Gyro, Live, Controller (vibration, profiles, files, devices) and Update. Nothing scrolls from 1280 x 720 up, and every message is one line: the test checks both.
- **One meaning per colour,** always with a text beside it, and only as a fill under dark ink: mint connected, and as an outline the profile in use, yellow pressed now, pink remapped, cyan macro, lavender Shift,
  peach turbo and warnings, red nothing (coral was too close to peach). The page is always dark: the owner wants no light version.
- **No signs or symbols on the coloured keys or in the legend,** only colours and words: tried and taken out again (owner, 2026-12-30). Don't bring them back in a review. The words are in the list, in each key's tooltip
  and for screen readers. A small peach dot shows turbo on top of another change.
- After a change to a script or the style sheet run `node tools/page_version.mjs`: browsers then don't mix old and new files.

- `web/settings.js` must match `src/settings.h`, and `web/profile.js` must match `src/profile.h`
  and `src/profile_report.h`. The tests on both sides check the same example bytes.
- The firmware refuses a report with any bad value. A profile travels in 17 blocks and replaces
  the old one only when all have arrived and it is valid.
- Each profile has 816 bytes, 84 of them spare, and the settings 8 spare, all 0. A new feature that is off at 0 can use them without a new
  version, so saved profiles and files stay good. On the 3C the 4 KB flash block is full: 16 bytes are left. The 3C+ has room for three only, as its pairings are longer.
- Early builds had three profiles of 912 bytes. The firmware reads such data and keeps everything; the next save writes the new format.
  Going back to older firmware loses settings and pairings. The page still loads older files, and asks the controller how many profiles it has.
- `web/page.js` edits and sends, `web/pad.js` draws the controller, `web/liveview.js` the Live tab. Clicking a button on
  the picture opens its settings; nothing is sent until **Apply to controller**, except vibration, the profile in use and "each mode remembers its own profile", which take effect at once. Pressed buttons light up from the
  gamepad's own reports.
- **Over USB and Bluetooth.** In early builds nothing written over Bluetooth had any effect: the radio core passes SET_REPORT on as event `B2`, which we ignored, and tells the host
  "success" by itself. So a host never learns that we refused something: the page reads everything back. The bootloader report is refused over Bluetooth, as the bootloader needs the cable.
- It works in generic mode only, but profiles apply in every mode. The pad saves by itself.
- Recording a macro reads the gamepad's own reports, so it shows what a game would see.
- Its bootloader button sends feature report 3, `BOOT`. Over USB, a vendor request (type `0x40`, request `0xB0`,
  value `0x4F42`, index `0x544F`, no data) does the same in every mode. No tool sends it yet.
- An adapter (`mode_config_t.adapter`) offers no settings: only the bootloader report, also while it shows no gamepad (`idle`).
- **Live view** (`src/live.h`, `web/live.js`, feature report 5): buttons, sticks, motion, battery, temperatures and
  the firmware's own health, about 30 times a second, with a CSV log. The firmware measures
  only while the values are read, and stops 1 to 2 s later.
- **Profile files** are JSON with each profile's bytes in hex. Loading one checks every value and only fills the page.
- **Motion sensor's bus:** everything goes through the chip's I2C block, as in stock (`docs/analysis/imu-rumble.md`): search and set-up at about 50 kHz, samples at
  about 190 kHz, and no internal pull-ups on PC0 and PB15, as the board has its own. A sample takes 0.73 ms (measured), so it is started a millisecond before it is needed.
  The block doesn't report a missing answer: the read then gives FF (measured). So writes are judged by the samples that follow. Pins are driven only to free a data line that is held low, and
  for the reset pattern of I3C, sent when nothing answers. Whether this sensor knows that pattern is **[?]**.
- **Soft off:** on battery the pad stays powered for 10 s after it was switched off or switched itself off, dark and without Bluetooth. Holding Home for 100 ms in that time restarts the chip, so mode keys, L + R and the saved profile work as after a real off,
  but the sensor never lost its power. The same on the 3C after a tap of Home too short to start the pad: the sensor has got power by then. Not if the sensor is silent already (only a real off cures that), the battery is low or USB is plugged in: then the power goes at once.
- **Known issue:** the sensor stays silent if the power comes back 1 to about 7 s after it went, so about 11 to 17 s after switching off. The cure is in `power-on.md`. No more work is planned on it.
- **The sensor is found and set up at every start,** needed or not, 150 ms in. Samples are read only when something uses them.
- The sensor temperature uses the makers' formulas. The chip's own thermometer is ADC mode 6 in the
  datasheet, which gives no scale, and stock never uses it, so the raw value is shown. Whether it works is **[?]**.
- **Flashing the 3C from the page** (`web/flash3c.js`, `web/update.js`) installed 0.1.1 on a real pad on 2026-12-31 (`validation.md`). It sends the frames of `tools/pad_flash.py` in the same order, with the same checks:
  `tests/test_web_flash3c.mjs` compares the two, also with faults on the way. Our firmware comes with the page, the Bluetooth part from the pad ("Radio microcode"), both known by their hash. After a new build put the hashes into both files (a test compares them), then run `node tools/page_firmware.mjs build/private/ultimate3c-full.bin` and `node tools/page_version.mjs`.
  **The page installs only our firmware** (owner, 2026-12-30): also now that 8BitDo's Mac app turned out not to bring theirs back (2026-12-31): we don't work around a bug in their flasher. `tools/pad_flash.py` does it, for whoever can use it.
  **An update via 8BitDo is needed before a first install:** boot mode writes a staging area, which was blank on a pad that never had an update (`flash-plan.md`), so the microcode isn't there yet.
  First installation, with the owner's go-ahead: one in which all blocks are right already. The way into boot mode is L + R, as for the tool. The 3C+ is in `3c-plus.md`.

## To do

In [validation.md](validation.md), with what works on a real controller.

## Building

    cmake -G Ninja -S . -B build/m0 -DCMAKE_BUILD_TYPE=MinSizeRel \
      -DCMAKE_TOOLCHAIN_FILE=cmake/cortex-m0.cmake
    cmake --build build/m0
    python3 tools/fw_pack.py build/m0/bringup.bin build/bringup.dat --version 102

The last step makes an update file. Whether the bootloader accepts any version number, and
whether 8BitDo's own updater would send the file, is unknown.

### Test images

**The Mac makes them; CI doesn't run by itself while we test** (owner, 2026-12-29). `gh workflow run ci.yml --ref main` still starts it by hand.

    tools/make_images.sh

It builds the committed state into `build/images`, with `BUILD.txt` and `SHA256SUMS`.

- **Every push that changes code: the pusher runs all checks first,** as CI did: the C tests, `python3 tools/run_tests.py` with none skipped,
  `node --test tests/*.mjs`, `tools/p10_check.py`, `tools/static_analysis.py`.
- **Before flashing:** the Mac builds from the pushed commit, and its hashes go into `OURS` in `tools/pad_flash.py`, with the commit. The tool takes nothing else.
- GCC 15.3 gives the same bytes on every machine tried, so a second machine with it can check the hashes without passing files around.
- `boot_test` is left out, as it is for the emulator only.
- Having an image is not permission to flash it: see "On hardware".

## On hardware

What to try next, and what has worked: `validation.md`.

1. `first-session.md`: read only. Check that raw `0x01050000`-`0x01051FFF` is blank.
2. Study the bootloader, then the hung-app test.
3. With the owner's go-ahead: flash the unmodified stock image, then `bringup`, then `trial`.
4. The full firmware. Most likely to need changes, in this order: USB pull-up and its
   clock, the radio's commands, the light and button map, stick directions, motion axes.
5. Early checks for DualShock 4 over Bluetooth: the longest report the radio accepts, and
   whether feature-report requests reach the app.
