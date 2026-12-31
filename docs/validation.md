# To do and validation

What works on a real controller, what still has to be tried, and what is left to build. As of 2026-12-31, firmware 0.1.1.
Update it in the commit that changes a result. Details stay in the linked docs. By system: [compatibility.md](compatibility.md). Finer open questions: [hardware-questions.md](hardware-questions.md).

**Tests need the owner's controller and a Mac.** No Switch, Windows, Linux, phone or tablet here, so those stay "not tested".
**OK** in "Who": a write to the controller, or entering boot mode for one, only with the owner's go-ahead for that version.

## Next session, in this order

0.1.1 is on the pad. These short checks are still open.

| # | What | Who | Passes when |
|---|---|---|---|
| 2 | Settings page with 0.1.1 | Owner | Controller tab: "Firmware 0.1.1". The page lights the button that is pressed |
| 3 | Switch off, plug the cable in within 10 s with B held | Owner | It starts in generic mode. With nothing held and with L1 + R1 it works (2026-12-31) |
| 4 | Settings page over USB | Owner | A change survives off and on |
| 5 | Switch and DualShock 4 modes over Bluetooth | Owner | They connect, and the face buttons are right: bottom is Switch B and cross |

An install is a write even with 0 blocks to write: the install command itself changes the version page in flash ([flash-plan.md](flash-plan.md)).

## 3C: still to try

| What | Passes when | Status |
|---|---|---|
| Charging, once from low to full | The current ends as with 8BitDo's firmware; the light goes off when full | Open: seen only with a full battery |
| Low battery | Light blinks, buzz at 5 %, off at 3.3 V | Open. Needs one full discharge |
| Battery percentage | Fits the discharge log | Open: a straight line from 3.40 to 4.10 V for now |
| Bluetooth range | As good as with 8BitDo's firmware | Open |
| Rumble when the link drops | It stops | Open |
| Install with the microcode from the pad, after an update with 8BitDo's software | The page reads it, installs, and Bluetooth works | After V1.00 from `tools/pad_flash.py`: installed, see "works". After 8BitDo's macOS app, run on a pad with 0.1.1 (2026-12-31): it staged all of V1.01 (29 checksums), again didn't install it, and **Check only** on the page then read the microcode: "29 of 29 blocks differ". The owner then installed 0.1.1 from the page: back after 5.9 s, right version, no failed checks, profiles the same. Skipped (owner, 2026-12-31): 8BitDo's app on a pad that runs their firmware, not in boot mode. By the code their firmware stages in the same place, and the page's install over V1.00 worked |
| Two devices, chosen with the D-pad | Each keeps its own mode and pairing | Not planned: the owner won't test a second device |
| R4 macro over Bluetooth without "Repeat while held" | It plays once | Open. With repeat it works |
| Power lost while saving | The old or the new settings, never broken ones | In the emulator only |
| Back to 8BitDo's firmware with 8BitDo's own software, from boot mode | It finds the controller, installs, and the controller works as before | **Failed three times** (macOS app V1.0.23, from 0.1.0, 2026-12-31). It offered V1.01 as new, and the owner saw a normal install. But 0.6 s after the restart 0.1.0 was back, unharmed, with its profiles. In boot mode after that: all 29 checksums are V1.01's, version still 1.00. So the transfer worked and the install command had no effect; a second try ended the same way. Probable cause: [flash-plan.md](flash-plan.md#8bitdos-sequence-in-boot-mode) |
| Back to 8BitDo's V1.00 with `tools/pad_flash.py` | It starts, pairs, and the sticks are right | **Installed from 0.1.0, 2026-12-31:** 28 blocks written, all 29 checksums right, back after 7 s as `057e:2009`, sends reports, sticks centred. The owner then checked buttons, sticks, Bluetooth and switching off: good. Boot mode was entered from 0.1.0 over USB, not with L + R |

## 3C: still to build or decide

- [ ] **Sleep:** built, switched off, never tried in `ultimate3c`. Owner decides when. Until then the battery lasts less long than it could.
- [ ] **Switch mode on a Mac: motion reads as zero in games.** Our reports carry it (251 of 251). Next: record what macOS asks, with `console`. Low priority.
- [x] **Update from the browser:** checking and installing work on the pad (2026-12-31). The page installs only our firmware, and offers no way back (owner, 2026-12-31).
- [ ] **The page takes no file of 8BitDo's any more** (owner, 2026-12-31): it says "Update via 8BitDo first". So this must work with their own software, also on a pad that still has their firmware, before a public release. The page reads the microcode from the pad's staging area in boot mode, where 8BitDo's own updater should leave it. Details: [firmware.md](firmware.md#radio-microcode). Their updater leaves staging filled with V1.01 (all checksums right, 2026-12-31, before it was installed). Not known: whether it still is after an install; what it offers a pad that has the newest version already; how the pad reports 1.01.
- [ ] **0.1.1 is on the pad since 2026-12-31** (built with GCC 15.3.1). Still to see: the points below. For the install from the page with the pad's own Bluetooth part, `web/ultimate3c-full.js` must not be there: with it the page doesn't look in the pad. From the review of 0.1.0 and its first day:
  | Changed | To see on the pad |
  |---|---|
  | The watchdog is paused before every restart, and runs again if the restart doesn't come. Boot mode went away once, 2 s after it came up, and was back 4 s later (0.1.0, L1 + R1 held while plugging in within 10 s of switching off): probably a watchdog that ran on, not proven | **Passed so far (2026-12-31):** with L1 + R1 and the cable within 10 s of switching off, boot mode stayed on for the 25 s watched (its first seconds weren't logged). Entered over USB, four more times: up after 2.7 s, no drop in 20 s. The page no longer waits 16 s first if it has just read the microcode (owner, 2026-12-31; not yet used on a pad); `pad_flash.py` still does |
  | Switch mode over Bluetooth tells stick changes also before a host asks for full reports. Open: what a real Pro Controller does | A Mac asks at once, so nothing new to see there: it still works |
  | A tap of Home too short to start the pad no longer cuts the motion sensor's power at once | Passed, 2026-12-31: tapped within 10 s of switching off, then started normally (owner). The sensor was read only later, over USB: it works |
  | The radio's ring pointers are read until two reads agree, and a report that couldn't be posted is sent again | Nothing: it still works |
  | Saved data: a failed read is tried again, and never saved over with defaults | Passed, 2026-12-31: profiles the same byte for byte, and the Mac connects without pairing again |
  | The name is FreeU3C in generic mode, and "FreeU3C Xbox" in Xbox mode over USB | Passed, 2026-12-31: FreeU3C over USB, and over Bluetooth the Mac connects without pairing again. Open: which name it shows there |
  | Reading flash calls nothing in flash; taking over the power leaves the motors alone | Nothing: it still works |
- [x] **USB and Bluetooth IDs stay as they are** (owner, 2026-12-30). 8BitDo's V1.00 holds `045E:02E0`, `057E:2009`, `054C:05C4` and `2DC8:310B` too; `045E:0B05` (Xbox Elite) is only in ours.
- [ ] Known and accepted: the gyro can stay silent when started about 11 to 17 s after switching off. Cure: 10 s off ([power-on.md](power-on.md)).

## 3C: works

On the owner's controller with a Mac, by 2026-12-30.

| What | Tried how |
|---|---|
| Installing, checksums of all blocks, into boot mode and back | Many times with `tools/pad_flash.py` |
| **0.1.1 installed from the web page**, Chrome on macOS, over 8BitDo's V1.00 | By the owner, 2026-12-31. The page had no complete image, and the owner chose no file: the microcode came from the pad's staging area, where V1.00 was. Read over USB after it: `FreeU3C`, 0.1.1, live flag 32, no failed checks, motion sensor found |
| Profiles outlive 8BitDo's firmware: 0.1.0, V1.00, 0.1.1 | All four the same byte for byte, 2026-12-31 |
| **0.1.0 complete, with the microcode inside**: installed at the first try, all 29 checksums right | `tools/pad_flash.py` from the Mac, 2026-12-30. SHA-256 `61beefcc6ba3a7f6` … |
| Bluetooth from the microcode in our image | Live flag 32 set; generic, Xbox Elite and Xbox connect, 2026-12-30 |
| Settings, four profiles and the L4 mapping kept from the build before to 0.1.0 | Profiles the same byte for byte, 2026-12-30 |
| Face buttons by position | Generic over USB: 1, 2, 3, 4. Xbox Elite and Xbox over Bluetooth: macOS says A, B, X, Y. 2026-12-30 |
| Cable within 10 s after switching off, L1 + R1 held: boot mode comes up | Once, 2026-12-30 |
| The radio microcode of V1.00 survives our installs | Bluetooth runs from it, `RADIO_BUILT_IN` off |
| A hang resets it, and boot mode works afterwards | `console`, keys `h` and `k` |
| **Check only** from the browser: Chrome on macOS, boot mode | "Nothing written: all 29 blocks are right already", 2026-12-30 |
| Boot mode gives back what is staged, microcode included | Read whole with `05`, right hash, 2026-12-30 ([3c-facts.md](3c-facts.md)) |
| All five modes over Bluetooth; generic, Switch and DualShock 4 over USB | [compatibility.md](compatibility.md) |
| Reconnecting by itself | Generic and Elite |
| Vibration left, right, both, and its strength setting | Bluetooth; USB in Switch and DualShock 4 modes |
| Battery while off: hardly lower after a night | 0.1.0, off for about 12 hours (owner's estimate), then read over Bluetooth before any cable: 4093 to 4099 mV, 2026-12-31. The voltage at switch-off wasn't noted; the last reading, 19 hours before, was 4109 mV |
| Gyro, also after a quick restart (soft off) | Repeated starts |
| Gyro aiming "Always": right directions, still at rest | Bluetooth, 2026-12-30 |
| Mapping, macro recorded on the page, profiles | USB. Over Bluetooth: a macro on R4 with "Repeat while held", 2026-12-30 |
| Profile 4 and back, by D-pad + Star | Bluetooth, 2026-12-30 |
| L4, PL and PR are the right way round | Live tab, 2026-12-30 |
| Settings page over Bluetooth: reading, changing, applying | Every tab, and a change over a reload, 2026-12-30 |
| Settings, macros and profiles survive a restart and an update | Read back from the controller |
| Stick calibration by buttons | Once |

## 3C+: nothing has run on real hardware

Plan, risks and first session: [3c-plus-bringup.md](3c-plus-bringup.md).

- [ ] 8BitDo's original firmware for controller and dongle on the Mac, as the way back (`Ultimate_3CPlus_Firmware.zip`, from the owner)
- [ ] The missing WCH documents listed in the bring-up plan
- [ ] Review of its firmware on the Mac
- [ ] First session, read only
- [ ] First write to the controller: **OK**
- [ ] The dongle last: it has no button to recover with

## For public releases

- [x] USB IDs: some modes use other makers' IDs. They stay (owner, 2026-12-30; above).
- [ ] Ask 8BitDo for permission to pass the radio microcode on. There is a precedent: the firmware repository of fwupd says "These files are distributed with permission of 8Bitdo". If not, the user's own copy is needed, as today
- [ ] A check that no 8BitDo or Yichip file is in git or in a download. For the microcode `tests/test_no_microcode.py` does it
- [x] The systems we couldn't test are named in the README
- [x] Version number, full review, release notes: done with 0.1.0. Making the repo public is the owner's call.
- [x] Name: **FreeU3C** (owner, 2026-12-31). README, page and firmware (0.1.1) have it.
- [ ] A USB ID of our own from pid.codes for generic mode, once the repo is public: they want to see an open repo. `1209:0001` is for private testing only, and `1209:0002` too. Page, tools and firmware change together, and hosts see a new device
- [ ] Settings page at <https://jlpoltrack.github.io/FreeU3C/>: in the public repo, Settings, Pages, Source "GitHub Actions", then run the workflow "Settings page" by hand. Never run yet. Then open it, connect the controller, and do **Check only**
- [ ] New README pictures if the page changed: `node tools/readme_shots.mjs`
