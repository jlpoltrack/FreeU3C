# Offline analysis tools

`pad_read.py` and `app_read.py` talk to a controller, but can only identify and read. `pad_watch.py` only lists and reads, except `boot`.
**`hang_test.py --send` freezes a stock pad on purpose.** **`pad_flash.py --write` erases and writes flash**: only with the
owner's go-ahead for that run (`flash-plan.md`). Downloads and decrypted images go under
`build/`, which git ignores. Never commit 8BitDo files, dumps or radio blobs.

- `tools/fw_fetch.py`: search and download from 8BitDo's older server. It has
  no 3C firmware; get that from https://support.8bitdo.com/ in a browser (the
  site refuses scripted clients).
- `tools/fw_info.py FILE.dat --out build/plain`: identify an image, save plaintext.
  Known 3C files are listed in `3c-facts.md`
- `tools/fw_pack.py`: pack an app into a `.dat` for the 3C, offline. `--self-test`
  rebuilds both stock 3C files byte for byte
- `tools/thumbdis.py`, `lits.py`, `calls.py`, `blob.py`: work on that plaintext;
  `thumbdis.py` needs `capstone`
- `tools/app_read.py`: back up a 3C's app and calibration through its running stock v1.00 (`analysis/boot-flash.md` 12.1). `check` first, then `backup NAME`
- `tools/hang_test.py`: hung-app test on stock v1.00, one frame, then only watching. Needs sudo and libusb
- `tools/pad_watch.py`: which controllers are on USB, live values of our firmware, and the way to boot mode
- `tools/pad_flash.py`: writes 8BitDo's v1.00 or one of our pinned images (`OURS`) to a 3C in boot mode; without `--write` it only prints the frames. `--restart` leaves boot mode
- `tools/pad_read.py`: list 8BitDo USB devices (default), `identify`, `peek`
  at up to 32 bytes, or `read` flash to the git-ignored `vendor/dumps/`. On the 3C, reading shows what the last update staged, or `FF` if there was none (`3c-facts.md`), and `--sub` is refused.
  `crc` asks a 3C for the checksum of each 4 KB block of its app and compares them with 8BitDo's two files. Steps: `first-session.md`. Needs hidapi: `uv run --with hidapi tools/pad_read.py`

## Firmware build tools

- `tools/radio_blob.py`: takes the radio microcode out of your stock `.dat`; the build runs it
- `tools/build_hashes.sh`: clean-builds every image and prints its SHA-256, to prove a refactor changes nothing
- `tools/p10_check.py`, `static_analysis.py`, `stack_depth.py`: checks for the rules in `AGENTS.md`

Building and testing: `AGENTS.md` and `firmware.md`.

## Third-party code

`third_party/cryptdo8/cryptdo8.py` is an unmodified copy from
https://github.com/aeromodes/8cryptdo at commit `aaffcebafa481631de9c1d722a5693d02234e43a`
(MIT, Copyright 2026 AeroModes).
