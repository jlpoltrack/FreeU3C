# Ultimate 3C+: what can go wrong the first time

Our firmware for this pad has never run on one. This lists what to expect, what to prepare, and the first session step by step.
Pins, flash map and bootloader requests: [3c-plus.md](3c-plus.md). As of 2026-12-30. "Fixed" = in the code and the emulator tests, not on a pad.
**Nothing here approves a write. Never write below `0x6000`:** the bootloader is there, and it is the only way back we know.
Sources: "stock" = read in 8BitDo's v1.02 code; "8bitdont" = that project's reports from a real pad; "DS" = CH585 datasheet V1.6; "inferred" = our conclusion.
Paths without a folder are in `boards/ultimate3c_plus/`.

## Risks, worst first

| # | Problem | How likely | How bad | How we would notice | Prepare now | Source |
|---|---|---|---|---|---|---|
| 1 | **Bluetooth does not start.** It never would have: we asked for Secure Connections, which WCH's library refuses without key functions, and took that for a dead radio. **Fixed**; the real library has still never run with our code | Low now | High: no wireless; on battery the pad switches itself off | Battery: goes off soon after start. USB is not affected | `console` that shows each call's result (task 4) | `le_link.c`; library code; WCH's example says the same |
| 2 | LB + RB does not bring up the bootloader on this pad | Low | Very high: no recovery from a bad app | No `2dc8:2065` on the Mac | Test it before any write | 8bitdont: works. Untried by us |
| 3 | Bootloader comes up after our jump but answers nothing. Seen on the 3C after a jump with USB running; there we now go through a reset | Medium | Medium: LB + RB from power-off remains | `2065` listed, HELLO times out | Task 5. Stock jumps directly and from user mode too, and we now leave the interrupt switch as it does | `soc_enter_bootloader`; `second-session.md:228`; stock |
| 4 | In boot mode on USB, unplugging does not switch the pad off. **Fixed:** we let go of the power pin there | Low now, unless the bootloader holds it | Medium: battery drains, no simple off switch | Still on after unplugging | Step 7c | `recovery_enter` |
| 5 | USB: control requests die while input reports run (a fault of a sister chip) | Medium | High: settings page and enumeration fail | Pad there, then requests time out | Task 4; a `pad_ep0.py` for this pad | TinyUSB `wch_usbfs_reg.h:196`: "CH58x untested" |
| 6 | USB does not appear at all: the crystal is not running after our fixed wait, or the pull-up is off | Low to medium | Medium: LB + RB still works | Lights, but nothing on the Mac | Staged start (task 4) | `soc.c:75`; no check that the crystal runs |
| 7 | A hang that still feeds the watchdog, in `trial` | Low | Medium: only LB + RB, and the pad stays on | Runs, but no USB and no reaction | **Fixed:** `trial` goes back to the bootloader after 30 min, or 5 min without a host. A hang in an interrupt remains | `pad.cmake` |
| 8 | Watchdog resets the pad, but the next start does not know why | Medium | Medium: restart loop instead of boot mode | `bringup`, A: no boot mode after 2 s | Test before `trial` | `soc.c:86-107`; RAM marks: inferred. On the 3C RAM did not survive |
| 9 | A save blocks longer than expected: WCH says 1 to 4 ms per "word" and doesn't say how big that is. Interrupts are off for each page; the 2 s watchdog is not fed during a save | Low | High for the link; a reset can cut the save | Link drops or pad restarts after pairing or saving | Measure one page and one erase in `console` | DS table 22-9; `flash.c:22-27`; `store.c:175-193` |
| 10 | Sleep between ticks does not work on this chip | Low | Medium: stops, then the watchdog | `bringup`, View, light stops | **Avoided:** no image but `bringup` sleeps for now | `soc_sleep` |
| 11 | WCH's library disturbs the main loop, or the other way round | Medium | Medium: dropped links, uneven reports | Link drops; watch the longest pass | Timer in `console` | WCH's BLE manual 6.7: don't switch off interrupts for long |
| 12 | Our data area is not empty | Very low | Low: we refuse to save | Settings are gone after a restart | Read it first (task 4) | `store.c:182`; no fixed stock address found there |
| 13 | Factory calibration lost | Very low | High: cannot be restored without a backup | Sticks off-centre in stock too | Back it up before `ultimate3c_plus` | Ours only reads it: `identity.c:33,41` |
| 14 | Wrong stick direction, trigger range or light | Medium | Low | Live tab | A list to tick off | Pins: stock. Directions, colours: open |

## Details by topic

**Recovery**
- The bootloader checks LB + RB itself, at power-on and at reset, and starts only an app with the right IDs and checksum (8bitdont). So a broken-off update should stay in boot mode.
- **Hang early, on USB:** the watchdog is started before RAM is set up (`startup.S:50`) and resets after 2 s. The next start goes to the bootloader before it touches the crystal (`recovery.c:40-41`).
- **Hang early, on battery:** the reset lets go of the power pin, so the pad should switch off (inferred). Then plug in with LB + RB held.
- **Not covered:** code that hangs in its first few instructions, before the watchdog. Only LB + RB helps then.
- **Back to stock:** flash 8BitDo's own `.dat`. 8bitdont reports that this works.
- **Below the bootloader:** the chip has WCH's own boot ROM and a debug port (DS tables 2-2-1, 2-3), both on by default. Whether 8BitDo left them on is unknown.
  Our white light uses the debug pin PB14. Don't use WCH's flashing tool: it may erase 8BitDo's bootloader, which we cannot replace (inferred).

**Backup before the first write**
- The app needs none: 8BitDo's file restores it. The bootloader gives only checksums, so we can compare the app with 8BitDo's files, not read it out.
- The bootloader and the data flash cannot be read without our own code on the pad, which is a write. `bringup` and `trial` never write data flash, so it can still be saved after they are installed.
- Calibration is in data flash `0x200` and `0x220`. The bootloader takes only `0x6000` to `0x70000`; data flash lies above that (DS table 2-2-1).

**Power and start**
- PB20 high keeps the pad on. Stock sets it early in its start, right after the clock. We do too (`recovery.c:41-42`); `bringup` adds about half a second to show the reset cause.
- **Hold Home until a light comes on.** If it is let go too early, `src/app.c:285` switches off. Off: hold Home 3 s, after letting go once.
- On the 3C, "only the battery light blinks" was boot mode, which holds the power itself (`second-session.md`). Check for it here before blaming the start.
- Order in `startup.S`: interrupts off, stack, watchdog, data, bss, chip settings, `main` in user mode.
- On USB the power is held only after 5 s, as on the 3C, so until then unplugging ends a hang.

**USB**
- Full speed, 64-byte packets, endpoints `0x81` and `0x02` (`tusb_config.h:9-10`, `src/usb_link.c:12-14`). The chip's high-speed port uses pins that are button columns here.
- **The 3C's two USB faults should not come back:** they were an overflowing FIFO and reading too early. This chip delivers whole packets by DMA and answers NAK by itself until we clear the
  interrupt (DS, `RB_UC_INT_BUSY`). A different fault is possible: risk 5.
- macOS: the Xbox modes have no driver over USB there. Test with generic mode (B). 8bitdont did not test macOS.

**Wireless**
- WCH's library V1.5; stock has V1.4.4. It gets 12 KB (`radio.c:16`). RAM is no problem: about 45 of 96 KB used, plus a 4 KB stack.
- It runs from our main loop, 8 steps per tick, plus two interrupts of its own. Its real run time is unknown: all our tests use a stand-in.
- **A host that lost its key** cannot connect again until Pair is held for 3 s, as a known pad refuses new pairings (`le_link.c:173`). On the Mac: forget the pad, then hold Pair.
- **Out of scope for the first session:** the 2.4 GHz adapter, its firmware and its link. Leave the adapter in its box and the switch at Bluetooth. It has no button, so a bad image there is worse.

**Pins, lights, controls**
- Confirmed in stock: the matrix, Home, trigger switches, power pin, sticks, triggers, light pins and which level is on, motors.
- Taken from 8bitdont: the button names. Inferred: PB7 = charging, PA14. Open: the button at PB23/PA10, stick directions, whether the lights really are white and red.
- **"No motion sensor" is likely, not proven.** Stock uses no I2C and names no sensor. It has an SPI0 interrupt routine, but all of that port's pins do other jobs. It also has code
  for a serial port (UART2), and 8BitDo advertises a second chip, so a sensor behind one is not ruled out.

**Saved data**
- Data flash `0x5000`-`0x6FFF` is the chip's **separate** data flash with its own addresses. It is not program flash `0x5000`, which is the bootloader. `flash.c` only has the data flash
  commands and refuses other addresses (`flash.c:14-20`).
- One save: 3 profiles of 816 bytes and 20 pairings of 55, in 15 pages of one 4 KB sector. The two sectors take turns, so a power cut costs only the save under way.
- Stock's fixed addresses are `0`-`0xDFF`, `0x3000` and `0x7D00`-`0x7EFF`. A few of its calls compute the address, so only reading the area on the pad settles it.

**Tools**

| Tool | For the 3C+ |
|---|---|
| Flash tool, own images, 8BitDo's files | Yes: `web/flash.js` in Chrome or Edge. Checks file, product and every sector. Never used on a real pad |
| `bringup`, `trial` | Yes, emulator only |
| Emulated pad | Yes. The Bluetooth library is a stand-in, so what the real one does stays hidden |
| Identity check before writing | Partly: USB ID only. The answer to HELLO is not looked at (`flash.js`, `run`) |
| Dry run, checksum-only compare | **No** |
| Pinned hashes of our images | **No** |
| `console` over USB serial, `stages`, `storetest` | **No**, 3C only |
| `pad_watch.py`, `pad_ep0.py`, `pad_store.py`, `pad_console.py` | **Written for the 3C**; check IDs and images before use |

## Tasks we can do now

Done on 2026-12-30: Secure Connections dropped (1), power in boot mode and at the start on USB (2), time limit of `trial` (3), no sleep in `ultimate3c_plus` (6), and `bringup`
no longer takes the Home press that started it for a request (8). Both stand-ins for the library now refuse Secure Connections too. Open, most valuable first:

4. **Build `console` and `stages` for the 3C+.** Console, read-only at first: clock and crystal, reset cause, buttons, lights, raw sticks, **dump of the whole data flash**, longest main-loop pass, start of the
   library with each call's result. Later, with approval: time one erase and one page. Keep dumps out of git: they hold this pad's own data.
5. **Go to the bootloader through a watchdog reset, as on the 3C?** Only if step 7 shows that the direct jump leaves it silent: stock jumps directly too, from user mode.
7. **Flash tool:** a dry run that only sends HELLO and checksums and says which 8BitDo version is installed; show HELLO's answer; accept only pinned hashes of our images.
9. Get 8BitDo's v1.00 and v1.02 files ready on the Mac, and check that the page accepts both.

## Missing vendor documents

- **CH585 errata sheet**, if there is one. None is in WCH's repository.
- **WCH's flashing tool manual (WCHISPTool) and the CH585's boot ROM description:** which pin starts it, and what it erases.
- **WCH-Link user manual:** whether a debugger can attach to a CH585 with these pins in use.
- **Release notes of the BLE library, V1.4.4 to V1.5.** Known only: the development manual V1.7, without timings or memory needs.
- **A clear flash timing for the data flash.** DS table 22-9 gives "single word" only.
- **8BitDo's manual for the 81HL.** The files we fetched under that name are web pages, not manuals.

We have: QingKe V3 processor manual V1.6 (on the Mac; our start-up code agrees with it), CH585DS1 V1.6, the BLE development manual, WCH's examples.

## First session

One pad, one Mac with Chrome, a data cable. No adapter. **WRITE = needs the owner's explicit yes for that step, on that day.** Tasks 4, 7 and 9 should be done first.
Hands = the owner has to press or plug something. After any stop: LB + RB and a look at boot mode, nothing else.

| # | Step | Hands | Expect | Stop if |
|---|---|---|---|---|
| 1 | Stock as it is: charge, press everything, look at sticks and triggers in a browser gamepad test, note lights and the USB ID. No 8BitDo app, no calibration | Yes | All works. This is what to compare with later | The pad is faulty: exchange it |
| 2 | Off. Hold LB + RB, plug in | Yes | Mac lists `2dc8:2065` | It doesn't, in 3 tries: **no writes at all** |
| 3 | Unplug in boot mode. Does it go off? How does one get back to normal? | Yes | Stock starts again. Note how | It cannot be left: find out first |
| 4 | Boot mode, dry run: HELLO, then checksums against 8BitDo's files | Plug in | One version matches completely | No answer, or an unknown version |
| 5 | **WRITE.** Install the same 8BitDo version again. All sectors are right, so only "finish" is sent | Yes | "0 written", stock starts, sticks as in step 1 | Any difference, or it stays in boot mode |
| 6 | **WRITE.** Install `bringup` | Yes | White and red may show the cause for half a second or more, then white blinks | No light: LB + RB, go to step 9 |
| 7 | `bringup` on USB: a) LB + RB from power-off, b) Home 1 s, each followed by HELLO, c) unplug in boot mode | Yes | Boot mode answers each time; c) goes off | a) fails. For b): note it, go on with LB + RB only |
| 8 | `bringup` on USB: hold A 1 s (hangs on purpose), later View (sleep), then B (hangs asleep) | Yes | Boot mode about 2 s after A and after B. Note the light: white = chip's flag, red = our marks | After A no reset in 20 s: unplug. **No `trial`.** After View or B only: sleep stays off |
| 9 | **WRITE.** Back to 8BitDo's file | Yes | Stock works, sticks as in step 1 | Anything differs. **Until this has worked, install nothing bigger** |
| 10 | **WRITE.** `console`: crystal, buttons, lights, sticks, then save the data flash dump on the Mac, twice, and compare. Is `0x5000`-`0x6FFF` all `FF`? | Yes | Port appears, two equal dumps, area blank | No port: use `stages`. Area not blank: no `ultimate3c_plus` |
| 11 | **WRITE.** `trial` on USB, B held at the start: Live tab, all buttons, sticks, triggers, rumble, 10 minutes. Then control requests while reports run | Yes | Stays connected, requests answered | USB dies: note the last request, LB + RB, back to stock |
| 12 | `trial` on battery: Home until a light shows, hold Pair 3 s, pair with the Mac. Off and on again. `trial` saves nothing, so it forgets the pairing | Yes | Pairs, inputs arrive, no restart while pairing | It goes off by itself: risk 1 |
| 13 | **WRITE.** Back to 8BitDo's file, as in step 9 | Yes | As step 1 | |

**Not in the first session:** `ultimate3c_plus`, which is the first image that writes data flash (**WRITE**, and another yes for its first save); power cuts during a save; the lost-key test;
battery run-down; the adapter; Windows, Switch, phone and tablet, as there is none here.

If step 10's `console` is not built by then, skip steps 10 to 12: `trial` alone tells too little when it stays dark.
