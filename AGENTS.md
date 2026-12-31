# Agent guide: FreeU3C

Open firmware for two 8BitDo controllers: the Ultimate 3C Bluetooth (Yichip YC3121 family, exact variant open) and the Ultimate 3C+ Wireless (WCH CH585). USB and Bluetooth HID. The 3C runs on real hardware since 2026-12-29; the 3C+ never has.

## Layout

| Path | Contents |
|---|---|
| `src/` | Common firmware: nothing for one chip or pad. File list in `docs/firmware.md` |
| `boards/<pad>/` | One pad's chip, radio and pin code, `pad_config.h`, linker script, `pad.cmake` |
| `cmake/` | Toolchain file, strict warnings |
| `tests/` | Host tests (C), whole-firmware tests in an emulated pad (`pad_emu.py`, 3C+: `plus_emu.py`, both on `fast_uc.py`), page tests (`*.mjs`, helpers in `web3c/`) |
| `web/` | Settings page |
| `tools/` | Scripts |
| `docs/` | Docs: start with `firmware.md`; to do and test results in `validation.md` |
| `third_party/` | Vendored code with its licence |
| `vendor/` | Git-ignored: stock firmware, dumps, datasheets (`docs/vendor-docs.md`) |

## Build and test

- Host tests: `cmake -G Ninja -S . -B build/main && cmake --build build/main && ctest --test-dir build/main`
- Firmware: `docs/firmware.md`, "Building". No stock file needed: the radio microcode is used from the pad's flash.
- Then `python3 tools/run_tests.py` (builds the firmware, then all Python tests in parallel, also in an emulated pad; needs `unicorn` 2.1.4: `fast_uc.py` uses its private parts) and `node --test tests/*.mjs`.
- 3C+: `docs/3c-plus.md`, "Building". Its emulator tests are part of the same run.
- Refactors: run `tools/build_hashes.sh` on a `git archive HEAD` copy and on the working tree, and `diff` the outputs.

## Rules

Each rule states its scope and reason; delete a rule when its reason no longer holds.

### This project

- **A test result goes into `docs/validation.md` in the commit that changes it.** Reason: one place that says what works on a real controller (owner, 2026-12-30).
- **Releases:** the tag `vX.Y.Z`, `src/version.h`, the top entry in `CHANGELOG.md` and the release title have the same number, and each release is one commit on `main`. In docs, name versions, not commits. Boot mode keeps saying 1.00: that is 8BitDo's number, which our installer records. Reason: owner (2026-12-30); commits before a release are squashed away.
- **Cloud sessions: follow the owner's general rules too,** if their config repo is in the session: read its `CLAUDE.md` before other work, and its notes on repo setup before changing the repo's layout or docs. Skip what needs the owner's Mac (bench, probes, local paths). If it isn't there, say so once and carry on. Reason: cloud sessions don't load the owner's own settings (owner, 2026-12-27).
- **No write to a pad without the owner's explicit go-ahead**, in the order of `docs/firmware.md`, "On hardware". Reason: the way back to 8BitDo's firmware is not proven on the 3C.
- **Never write `0xC8128`-`0xC812F`.** Reason: on a related chip they set the battery charger's enable, current and voltage (`docs/analysis/analog-power.md`).
- **Saved data goes only in raw flash `0x01050000`-`0x01051FFF`.** Reason: other areas hold the bootloader, or this pad's calibration and pairing.
- **Images end before `0x01028000`, and tools erase no more than the image.** Reason: the stock app's radio microcode at `0x01030BBC`-`0x01032AF8` must survive our flashing (`docs/firmware.md`, "Radio microcode").
- **3C+: never write its bootloader (below `0x6000`), and save only in data flash `0x5000`-`0x6FFF`.** Reason: the rest is stock's, with the factory calibration.
- **No GPL code in this repo.** Reason: it is MIT, and the 3C+ links WCH's libraries, which have no source (`docs/ultimate3-family.md`). From 8bitdont take facts, not code.
- **No 8BitDo or Yichip files in git:** no firmware, decrypted images, dumps, microcode or datasheets. Reason: not ours to publish; dumps also hold pairing keys.
  - The owner's own complete image (`ultimate3c-full`) holds the microcode. It is built locally from their stock file, stays git-ignored and is never shared or uploaded (`docs/firmware.md`, "Radio microcode").
- **Five modes (generic, Xbox, Xbox Elite, Switch Pro, DualShock 4) over both USB and Bluetooth, on TinyUSB** (owner, 2026-12-27). The borrowed USB and Bluetooth IDs stay, also in a public release. Reason: 8BitDo's own firmware uses them too (owner, 2026-12-30); only `045E:0B05` (Xbox Elite) is ours alone.
- **USB packets of ours stay below 64 bytes, ID included,** unless a format is given (Switch, DualShock 4) (owner, 2026-12-30). A transfer that is a multiple of 64 can need a second, empty packet to show its end.
- **Built-in functions follow [8BitDo's 3C manual](https://download.8bitdo.com/Manual/Controller/Ultimate/Ultimate-3C-Bluetooth-Controller-EN.pdf):** same buttons, times and lights. Invent our own only for features the stock pad lacks. Reason: owner (2026-12-27); the printed manual stays valid.
- **Super loop, no RTOS.** Reason: the radio core does the Bluetooth work, and the rest is short periodic jobs.

### Power of Ten

Holzmann's JPL rules, enforced from the first commit. Reason: owner (2026-12-11); added later they cost a rewrite, as an earlier project showed.

- **Before every push of code, `tools/p10_check.py` and `tools/static_analysis.py` pass; CI only runs by hand** (cppcheck 2.22.0, clang-tidy 23.1.6, checks in `.clang-tidy`). The analysis skips what passed unchanged; `--no-cache` checks everything. Rewrite code the tools misread; suppress inline only when a rewrite would be worse, with the reason (`// NOLINT(check): why`, `// cppcheck-suppress id ; why`).
- **Control flow:** no goto, setjmp or recursion (`misc-no-recursion` sees one file; `tools/stack_depth.py` lists cycles across files). Functions stay under 60 lines.
- **Loops are bounded:** every hardware wait uses `P10_WAIT_UNTIL` (`src/p10.h`) and handles the timeout; the hardware watchdog runs from the first build. Only task and main loops run forever.
- **No heap:** static allocation only (FreeRTOS `configSUPPORT_DYNAMIC_ALLOCATION 0`); `p10_strict()` makes a heap call fail the link. Task stacks are sized from `tools/stack_depth.py` worst cases.
- **Assertions return:** `if (!P10_ASSERT(cond)) return <error>;` for parameters and states that should never happen; `_Static_assert` for anything known at compile time. No assertion that can never fail.
- **Return values:** check every non-void call; cast to `(void)` only where the result truly doesn't matter. Mark own functions that can fail `__attribute__((warn_unused_result))`.
- **Preprocessor:** variant differences live in `boards/<board>/`, chosen by the build system. Any other `#if` carries a `P10: reason` comment on its line. Macros expand to complete expressions or statements; no `##` or variadic macros.
- **Pointers:** one level of dereference; function pointers only where an SDK demands a callback (pass them to `stack_depth.py --indirect`).
- **Warnings:** `p10_strict()` on every own target (`-Werror` and more); SDK include folders are SYSTEM so their headers don't fail the build.

## Learnings

Record lessons here with scope and reason; delete those whose reason no longer holds.

- **The emulated pad proves the code matches our notes, not that the notes are right.** It is built from the same analysis, so a wrong register passes there too (2026-12-27).
