# Flashing the Ultimate 3C Bluetooth: plan

2026-12-29. **v1.00 was written and installed with our tool, and since then our own images, up to 0.1.0 on 2026-12-30.** They start and work (`validation.md`).
Every run with `--write` needs the owner's go-ahead. The owner chose our tool, not 8BitDo's app, for the first write.
[C] confirmed, [I] inferred, [?] unknown. Evidence: `3c-facts.md` "Boot mode", `analysis/boot-flash.md`.

## Result of the first write (2026-12-29, `--stage-only`)

- 29 of 29 blocks written, every checksum right after its block and again at the end. No `C4`, no RESET. [C]
- 3 x 29 `C3`, 29 ERASE, 2610 WRITE: all answered with status 0, no retry, 21 s in all. [C]
- Answer times: ERASE 87-93 ms, WRITE 4.6-8.6 ms, `C3` 23-25 ms, IDENTIFY and `C0` 7 ms. [C]
- **`C3` shows what was written**, so checksums are not masked. [C] Before, it showed blank flash while v1.00 was running. So boot mode writes to a
  separate area, not to the app: the "staging" case below. [I], strongly supported.
- The pad started normally afterwards, with the image in staging. [C]

## Result of the complete run (2026-12-29, same tool)

- "0 of 29 blocks to write": staging survived a normal start. So only `C4` and RESET were sent, once each, status 0. [C]
- `C4` answered after 222 ms, RESET after 6 ms. Replies: `02 05 00 00 C4 00 28 3A 02 00 10 00` and `02 05 00 00 07 00 28 3A 02 00`, rest zeros. [C]
- USB: the boot device was gone 2 s after the tool ended, the pad was back as `057e:2009` after 8 s. **About 6 s in which power must not be lost:**
  that probably includes the copy from staging to the app. [I]
- **Not proven: that the bootloader copied anything.** The version was the same before and after.

## Installing without 8BitDo's file

Two ways, both with the complete image, all `0x1D000` bytes and blank after ours. How: [firmware.md](firmware.md#radio-microcode).

Both worked on a pad (`validation.md`).

| Way | Needs | Not proven on a pad |
|---|---|---|
| The owner's private `ultimate3c-full` | Built on the owner's Mac | |
| The page reads the microcode from staging | One update with 8BitDo's software before | A pad that runs 8BitDo's V1.01: what `C0` reports, and our `C4` recording 1.00 over it |

## Proposal for `bringup`

Built, not approved. **The steps: `second-session.md`.**

- **Image: our `bringup` over the start of v1.00, the rest of v1.00 unchanged,** put together on the Mac from the owner's `.dat`. Never share or commit it.
  Tried offline with the 4076-byte `bringup`: only block `0x0` differs from v1.00, and the radio microcode stays at `0x01030BBC` with the right hash. So
  question 3.2b (does the rest survive?) doesn't arise, and `C4` has the same size as in the run that worked. `trial` changes 9 blocks.
- **`C4`: size `0x1D000`, version 100, PID `2089`,** the same frame as for v1.00. If the bootloader skips a version it already has, v1.00 simply stays.
- **The tool** takes only our test images whose SHA-256 it knows, from one build, and needs the owner's v1.00 `.dat` as well.
- **Back to v1.00:** L + R, then the normal run. It writes block `0x0` again, then `C4` and RESET.
- **`bringup` never sets the power hold (PA7), and drives it low at the start.** On USB it isn't needed, and unplugging should then
  always switch the pad off. That is the first thing to test: lights out when unplugged, before any hang on purpose.
- **Hung-app test with stock** (`analysis/boot-flash.md`, section 12, checks 4 and 5): stock holds its power, so if the watchdog failed there, the pad would stay hung
  until its battery is empty. The changed `bringup` can test the same with a way out. **The owner decided on 2026-12-29 to skip the stock test.**

## Answers

1. **Can the pad always get back to boot mode?** Very likely while the bootloader is intact, not proven with a broken app.
2. **Point of no return: the first ERASE.** Written before the first write, when staging wasn't shown. Now the old app very
   probably stays until SAVE-INFO (`C4`), so **`C4` is the real point of no return** [I]. The tool still treats the app as gone from the first ERASE on. From there the way out is forward: L + R, and write v1.00 completely.
3. **L + R is read by the bootloader, not the app:**
   - No key combination in the app leads to boot mode, and its USB data has no trace of the boot-mode device: neither the name "Boot" nor its
     report descriptor, in v1.00 and v1.01. [C]
   - On the owner's pad, L + R with USB from power-off gives that device. [C] So other code reads the keys at power-up.
   - So it reads them before it starts the app, as it no longer runs after that. [I], strong. Whether it checks the app first, and what it does with a
     broken one: [?]. Gen 1 pads were restored this way.
   - A hung app on battery is a separate risk: the bootloader only runs after a reset. v1.00 doesn't raise it; `bringup` does.
4. **Does an update erase `0x01017000`-`0x01017FFF`?** Not by an ERASE: offsets count from `0x01018000`. [C] for the updater, [I] for what
   the bootloader does with them. `C4` probably rewrites part of that page [I]: the version at `0x01017040` reads 100, and the app never writes it.

## What is specific to this pad

| Data | If lost |
|---|---|
| `0x01017060`-`0x010170BF`: stick and trigger calibration | Can be redone on the pad (not tried) |
| `0x010170C0`: extra buttons, mode | Set again |
| `0x01017100`: index 0-11, perhaps region or colour | **We have no way to restore it.** The app then uses 0 [C]; effect unknown |
| `0x01017000`-`0x0101703F` | **Contents unknown** |
| Pairing, settings, profiles | Set again |
| Bluetooth address | Default comes from the chip ID, not from this page [I] |

8BitDo's updater makes the same writes on every pad, so normally these survive. A power cut while this page is rewritten can also damage about
3 KB of `0x01010000`-`0x01016FFF` (bootloader range; whether code is there is unknown).

## Steps and power loss

"Staging" is the likely case, "direct" the worst case, in which boot mode writes the app itself. Boot mode by L + R is [I] wherever the app is damaged.

| # | Step | After power or USB loss: staging | Direct |
|---|---|---|---|
| 1 | IDENTIFY, `C0`, 29 x `C3` | Nothing changed | Nothing changed |
| 2 | Per 4 KB block: ERASE, WRITE, `C3` | Old app starts | App broken: L + R, start again |
| 3 | All 29 `C3` again; stop if one differs | Old app starts | App complete |
| 4 | `C4` | Before: old app. During: metadata at risk (above) | App complete; same metadata risk |
| 5 | RESET; the bootloader copies staging to the app | **App broken until copied.** Whether it starts the copy again is [?]; else L + R | Nothing to copy |

**Third case, "masked" (ruled out by the first write):** boot mode writes the app directly, but READ and `C3` always act as if flash were blank. That fits all we have seen as
well: READ all `FF`, 29 blank checksums, and a working app. 8BitDo's updater wouldn't notice, as it never checks after writing. Then our
tool writes block 0, sees the blank checksum and stops after that one erase. With v1.00 over v1.00 the pad should still start, because the block
is probably right. The way on is `--no-checksums`.

The bootloader itself is never addressed. The step that no tool can check is the copy in step 5.

## 8BitDo's sequence in boot mode

From the Windows app V1.40, decoded on the Mac [C]. Frame: `3c-facts.md`, "Boot mode". The data is the `.dat` file from byte 28, still encrypted.

| Step | Command | Length, total | Address | Payload |
|---|---|---|---|---|
| Per block: checksum | `C3` | 12, 12 | 0 | offset, bytes in the block, `0x1000` |
| If it differs: erase | `04` | 0, `0x1000` | offset | none |
| Write, 90 per block | `03` | up to 46, image size | offset | data |
| After all blocks | `C4` | 16, 16 | 0 | image size, version, `0x20240306`, PID |
| Restart | `07` | 0, 0 | 0 | none; the result is ignored |

- Matching blocks are skipped. `C4` and `07` go out even if all match. No checksum is read after writing.
- **The macOS app V1.0.23 differs in `C4`:** in three of its update classes the last word is read from the same field of the `.dat` header as the first,
  the image size, instead of the PID [C] (arm64 code, 2026-12-31). So it would send `0x1D000` where the Windows app and our tool send `0x2089`.
  Probably that is why boot mode installed nothing in three tries, with all of V1.01 staged [I]. Not checked: which class serves the 3C in boot mode, the frame on
  the wire, and whether the stock app takes such a `C4`. The Windows app was not tried on a pad.
- Every command: up to 3 tries, 1 s for the answer, 0.1 s between tries. After that it stops, without `C4` and `07`.

## The tool

- Same frames. **Different from the updater:** all 29 checksums before the first erase; a checksum after each written block, and of all blocks before
  `C4`; after a missing or bad answer the whole block is erased and written again, up to 3 times; `C4` is sent once.
- Without `--write` it prints every frame and doesn't use USB. With it, `80NF` must be typed in before the first erase.
- Accepts only 8BitDo's v1.00 `.dat`, by SHA-256. It can send only frames made from that file; with `--stage-only` not even `C4` or `07`.
- Needs exactly one pad in boot mode, IDENTIFY = `0x2089` and `C0` = 1.00. `--any-version` drops the last condition, to finish an interrupted run.
- If a written block stays wrong, it stops before it erases another one. If its checksum is still that of a blank block, it stops after a single
  erase and says so: masked, or writing had no effect.
- **`--no-checksums` is only for recovery.** All 29 blocks, `C4` and `07`, as the updater does when every block differs; each command needs status 0.
  It asks for `80NF RECOVERY`, and can't be combined with `--stage-only`.
- On a Mac, run it under `caffeinate -i`, so that the Mac doesn't sleep.
- When it stops, it says what may be in flash and what to do. Every frame and answer goes to `vendor/analysis/flash-DATE.log` (private, not in git).
- `C3` works after a write [C]. The stock app's own `C3` reads flash and enciphers it (`0x010200E8`-`0x010200FC`).

## Can an image in staging start by itself, without `C4`?

- **Not through the stock app** (v1.00 and v1.01) [C, within a scan of all addresses]: only its USB update commands use staging. It writes the update
  record at `0x01017800` only for `C4`, and never reads it.
- **The bootloader: unknown** [?]. A complete checked v1.00 would do no harm. After an interrupted `--stage-only`, finish the run before
  using the pad.

## First use

1. Done on 2026-12-29: v1.00 with `--stage-only`. Unplug, and check that the pad starts normally. It holds a complete v1.00 if boot mode uses staging
   or writes directly. If the tool stops at block 0 with a blank checksum ("masked"), also check the start, and decide then.
2. Done on 2026-12-29: the complete run with v1.00. Still to check: buttons, sticks, Bluetooth.
3. L + R again. Only then `bringup`: "Proposal for `bringup`" above.
