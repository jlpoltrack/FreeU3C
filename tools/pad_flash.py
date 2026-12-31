#!/usr/bin/env python3
"""Write v1.00, or one of our test images, to an Ultimate 3C Bluetooth in boot mode. Without --write it only prints what it would send.

  pad_flash.py [V1.00.dat]                       dry run: every frame, no USB at all
  pad_flash.py --write --stage-only [V1.00.dat]  write and check all blocks, but don't install (no C4, no reset)
  pad_flash.py --write [V1.00.dat]               write, check, install, restart

  pad_flash.py [--write [--stage-only]] --image bringup FILE.bin [V1.00.dat]
                                                 the same with our image over the start of v1.00. trial likewise
  pad_flash.py [--write [--stage-only]] --image ultimate3c-full FILE.bin
                                                 our complete image, without v1.00

  pad_flash.py --write --no-checksums [V1.00.dat]  ONLY FOR RECOVERY, if boot mode hides what is in flash: writes and installs
                                                 all blocks without checksums, as 8BitDo's updater does

  pad_flash.py --restart                         only leave boot mode; needs no file

EVERY RUN WITH --write NEEDS THE OWNER'S GO-AHEAD. Plan and risks: docs/flash-plan.md.
--any-version: also if the pad doesn't report 1.00. Only to finish an interrupted run.
The frames are those of 8BitDo's updater. Added: all checksums before the first erase, after each block, and before the install.
Only from boot mode by L + R while plugging in, never from boot mode that our firmware jumped to. The tool first waits 16 s.
Every frame and reply goes to vendor/analysis/flash-DATE.log. On a Mac, so that it doesn't fall asleep:
caffeinate -i uv run --with hidapi tools/pad_flash.py ...
"""
import argparse
import hashlib
import struct
import sys
import time

import pad_read as pr
from pad_read import BLOCK, PadError
from usb_log import Logged, open_log

sys.path.insert(0, str(pr.Path(__file__).resolve().parent.parent / "third_party" / "cryptdo8"))
import cryptdo8
import fw_info
import radio_blob

CMD_WRITE, CMD_ERASE, CMD_RESET, CMD_INSTALL = 0x03, 0x04, 0x07, 0xC4
VERSION, INSTALL_MAGIC = 100, 0x20240306
CHUNK = 46
NAME = "80NF"                                   # to be typed before anything is written
RECOVERY_NAME = "80NF RECOVERY"                 # the same for --no-checksums
# Our own images, built by tools/make_images.sh on the Mac: docs/second-session.md. Any other file is refused.
OURS_BUILD = "0.1.1, built with GCC 15.3"
COMPLETE = "ultimate3c-full"                    # holds the radio microcode, so it goes without v1.00. Never share it
OURS = {"console": "18e611734f08c2fd7c2cf8f05cee08635c8d623f780f84ba02eaea92e577f665",
        "bringup": "175be7fbb1b20b2efc93c9c6e9d70fa011a3c5a312b6870751e14b0aa3c17f2e",
        "stages": "70639944aa96581c75d648210044a3cb667a47412934b9ee4d185876b2857342",
        "storetest": "4bf7e7fbd1ad9ce8e776fb238fd6115c2c5a8356c2f3657693dd9109e7d48f53",
        "trial": "9c061ae9b6ab48d968ec69a8b60a2550423fceacfa658b779e1f23ab1e9ecc32",
        "ultimate3c": "9faf8a6277a54ccf03ffc5f30eefd2b0b7b048197a9ec02e31c17f040389f13e",
        COMPLETE: "51e70c0c90229fb591c04f7e4bb31a2cfefd9f6c0a1a314fdc32bc9ec6d1366d"}  # SHA-256, also in web/flash3c.js; empty = not built yet, so refused
MICROCODE_AT = 0xE000                           # in the complete image: boards/ultimate3c/app.ld
OURS_END = 0x10000                             # the radio microcode's flash window starts there
WAY_BACK = "To go back to v1.00: hold L + R while plugging in, then pad_flash.py --write"
TRIES = 3                                      # per block, and per checksum
STEADY = 16.0                                  # s that boot mode must stay on by itself: longer than any watchdog time seen
ERASE_TIMEOUT, WRITE_TIMEOUT, INSTALL_TIMEOUT, SETTLE = 3.0, 1.0, 3.0, 1.0


def frame(cmd, total=0, address=0, payload=b""):
    head = struct.pack("<BBHHHHII", pr.OUT_3C, 5, cmd, 0, len(payload), pr.crc16(payload) if payload else 0, total, address)
    return (head + payload).ljust(pr.REPORT, b"\0")


def erase_frame(at):
    return frame(CMD_ERASE, BLOCK, at)


def write_frames(app, at):
    return [frame(CMD_WRITE, len(app), a, app[a:min(a + CHUNK, at + BLOCK)]) for a in range(at, at + BLOCK, CHUNK)]


def crc_frame(at):
    payload = pr.CRC_PAYLOADS[at]
    return frame(pr.CMD_CRC, len(payload), 0, payload)


def install_frame(app):
    return frame(CMD_INSTALL, 16, 0, struct.pack("<IIII", len(app), VERSION, INSTALL_MAGIC, pr.PID_3C_BT))


def encipher(app):
    words = struct.unpack(f"<{len(app) // 4}I", app)
    return struct.pack(f"<{len(words)}I", *cryptdo8.encrypt_payload(words, cryptdo8.CIPHERS["yichip"]))


def decipher(app):
    words = struct.unpack(f"<{len(app) // 4}I", app)
    return struct.pack(f"<{len(words)}I", *cryptdo8.decrypt_payload(words, cryptdo8.CIPHERS["yichip"]))


def our_image(name, path):
    ours = pr.Path(path).read_bytes()
    sha = hashlib.sha256(ours).hexdigest()
    kind = next((n for n, pin in OURS.items() if pin == sha), None)
    if kind not in (None, name):
        raise PadError(f"{path} is {kind}, not {name}: name the kind that you mean to install")
    if kind is None:
        raise PadError(f"{path} is not {name} from build {OURS_BUILD}")
    if ours[:4] != fw_info.APP_ENTRY or len(ours) > OURS_END:
        raise PadError(f"{path} doesn't start like an app, or is too long")
    return ours


def complete(path):
    """Our image with the microcode inside, and blank flash after it: as long as v1.00, but nothing else of it."""
    ours = our_image(COMPLETE, path)
    try:
        at = radio_blob.find(ours)
    except ValueError as e:
        raise PadError(f"stopped: {e}") from None
    if at != MICROCODE_AT:
        raise PadError(f"stopped: the radio microcode is at {at:#x}, not {MICROCODE_AT:#x}")
    print(f"{COMPLETE}: {len(ours)} bytes, the radio microcode at {at:#x} in it; the rest blank. Private: don't share this file")
    return encipher(ours.ljust(pr.OFFSETS.stop, b"\xFF"))


def over_stock(name, path, stock):
    """Our image over the start of v1.00; the rest, with the radio microcode, stays v1.00's. Same size as v1.00, so nothing depends on
    what the bootloader does beyond the end of a shorter image. Never share the result: it holds 8BitDo's code."""
    ours = our_image(name, path)
    whole = ours + decipher(stock)[len(ours):]
    try:
        print(f"{name}: {len(ours)} bytes over v1.00; radio microcode {radio_blob.report(whole)}")
    except ValueError as e:
        raise PadError(f"stopped: {e}") from None
    return encipher(whole)


def blank(size):
    """A blank app as C3 sees it: FF, enciphered."""
    return encipher(b"\xFF" * size)


class Flasher:
    """Reads go through pad_read. send() is the only place here that writes to USB, and only frames made from the one file."""

    def __init__(self, dev, app, stage_only):
        """app: None for only leaving boot mode."""
        if app is None:
            self._dev, self._pad, self._allowed = dev, pr.Pad(dev), {frame(CMD_RESET)}
            return
        if not app or len(app) % BLOCK or len(app) > pr.OFFSETS.stop:
            raise PadError(f"refusing an app of {len(app)} bytes")
        self._dev, self._app, self._pad = dev, app, pr.Pad(dev)
        self.blocks = range(0, len(app), BLOCK)
        self._allowed = {f for at in self.blocks for f in (erase_frame(at), *write_frames(app, at))}
        if not stage_only:
            self._allowed |= {install_frame(app), frame(CMD_RESET)}
        empty = blank(len(app))
        self._blank = {at: pr.crc16(empty[at:at + BLOCK]) for at in self.blocks}
        self.touched = self.installing = self.hidden = False

    def send(self, out):
        if out not in self._allowed:
            raise PadError(f"refusing a frame that is not part of this update: {bytes(out[:18]).hex(' ')}")
        if self._dev.write(out) != len(out):
            raise OSError("USB write failed")

    def _command(self, out, timeout):
        """One try. The pad's answer must be status 0 for the same command."""
        self.send(out)
        self._pad._reply(struct.unpack_from("<H", out, 2)[0], 0, 0, timeout)

    def _settle(self):
        """After a missing or bad answer: a late one must not pass for the answer to the next command."""
        end = time.monotonic() + SETTLE
        while time.monotonic() < end:
            self._dev.read(pr.REPORT, 20)

    def product(self):
        pid = self._pad.identify(only_3c=True)
        if pid != pr.PID_3C_BT:
            raise PadError(f"refusing to go on: the pad says it is {pid:#06x}, not {pr.PID_3C_BT:#06x}")

    def identify(self, any_version):
        self.product()
        replies = self._pad.version_replies()
        if not replies or not pr.is_version_reply(replies[-1]) or struct.unpack_from("<H", replies[-1], 2)[0]:
            raise PadError("no good answer to the version request")
        pid, version = struct.unpack_from("<H2xI", replies[-1], 18)
        print(f"Ultimate 3C Bluetooth in boot mode, version word {version:#010x}", flush=True)
        if (pid, version) != (pr.PID_3C_BT, VERSION) and not any_version:
            raise PadError("stopped: the pad does not report version 1.00")

    def steady(self):
        """Boot mode reached by a jump from our firmware can be cut off by the watchdog, in the middle of a write."""
        print(f"watching for {STEADY:.0f} s that boot mode stays on", flush=True)
        end = time.monotonic() + STEADY
        while time.monotonic() < end:
            self._dev.read(pr.REPORT, 100)                # fails if the pad goes away

    def checksum(self, at):
        """The pad's checksum of the block, over encrypted bytes."""
        for _ in range(TRIES):
            try:
                return self._pad.block_crc(at)
            except PadError as e:
                last = e
                self._settle()
        raise PadError(f"no checksum: {last}")

    def right(self, at):
        return pr.crc16(self._app[at:at + BLOCK])

    def program(self, at):
        """Erase and write, every command with status 0. Any doubt starts the block again with an erase. The updater repeats a
        single WRITE instead. What the bootloader does with a WRITE that it already carried out is unknown."""
        for n in range(TRIES):
            try:
                self.touched = True
                self._command(erase_frame(at), ERASE_TIMEOUT)
                for f in write_frames(self._app, at):
                    self._command(f, WRITE_TIMEOUT)
                return
            except (PadError, TimeoutError) as e:
                last = e
            self._settle()
            print(f"  offset {at:#07x}, try {n + 1}: {last}", flush=True)
        raise PadError(f"stopped at offset {at:#07x}: {last}")

    def write_block(self, at):
        for n in range(TRIES):
            self.program(at)
            got = self.checksum(at)
            if got == self.right(at):
                return
            last = f"checksum after writing {got:#06x}, expected {self.right(at):#06x}, blank would be {self._blank[at]:#06x}"
            if got == self._blank[at]:
                self.hidden = True              # no second erase: the block has probably been written correctly
                raise PadError(f"stopped at offset {at:#07x}: {last}")
            print(f"  offset {at:#07x}, try {n + 1}: {last}", flush=True)
        raise PadError(f"stopped at offset {at:#07x}: {last}")

    def write_unchecked(self):
        for n, at in enumerate(self.blocks, 1):
            self.program(at)
            print(f"offset {at:#07x}: written, not checked ({n} of {len(self.blocks)})", flush=True)

    def write_all(self, todo):
        for n, at in enumerate(todo, 1):
            self.write_block(at)
            print(f"offset {at:#07x}: written, checksum right ({n} of {len(todo)})", flush=True)
        if self.differing():
            raise PadError("stopped before the install command: a block that was right is wrong now")
        print(f"all {len(self.blocks)} blocks have the right checksum", flush=True)

    def differing(self):
        return [at for at in self.blocks if self.checksum(at) != self.right(at)]

    def install(self):
        """Once each. A second C4 would write the pad's metadata page again."""
        self.installing = True
        self._command(install_frame(self._app), INSTALL_TIMEOUT)
        print("install command accepted; restarting the pad", flush=True)
        try:
            self._command(frame(CMD_RESET), WRITE_TIMEOUT)
        except (PadError, OSError):             # the pad may be gone before it answers
            pass

    def state(self):
        if self.installing:
            return ("The install command was sent, but not confirmed. Don't run this again yet. Wait 10 s, unplug, and see "
                    "whether the pad starts. If not: hold L + R while plugging in, and ask before the next step.")
        if self.hidden:
            return ("The pad accepted every command, but reports the block as blank. Probably boot mode hides what is in flash, and "
                    "the block was written correctly; or writing had no effect. Don't run this again. Unplug, and see whether "
                    "the pad starts. Then ask before the next step: the recovery run is --no-checksums.")
        if self.touched:
            return ("The update is not complete, and the pad may not start. Turn it off, hold L + R while plugging in, "
                    "and run the same command again with --any-version: it goes on where it stopped. The v1.00 run works too. If both fail, "
                    "8BitDo's own updater may still repair it. The bootloader itself was not written to.")
        return "Nothing was erased or written."


def dry_run(app, stage_only, checksums):
    def show(what, f):
        print(f"{what:<22}{f.rstrip(bytes(1)).hex(' ')}")
    print("DRY RUN: nothing is sent. Frames of 64 bytes, zeros at the end left out. "
          + ("This is the case that every block differs." if checksums else "RECOVERY, without checksums."))
    show("identify", frame(pr.CMD_IDENTIFY))
    show("version", frame(pr.CMD_VERSION))
    blocks = range(0, len(app), BLOCK)
    checks = [(f"checksum {at:#07x}", crc_frame(at)) for at in blocks if checksums]
    for c in checks:
        show(*c)
    for i, at in enumerate(blocks):
        show(f"ERASE {at:#07x}", erase_frame(at))
        for n, f in enumerate(write_frames(app, at)):
            show(f"WRITE {at + n * CHUNK:#07x}", f)
        for c in checks[i:i + 1]:
            show(*c)
    for c in checks:
        show(*c)
    if not stage_only:
        show("INSTALL", install_frame(app))
        show("RESET", frame(CMD_RESET))


def confirm(ask, text, name):
    print("Keep the cable in, and don't touch the pad until this is done. On a Mac run this under `caffeinate -i`.")
    if ask(f"{text} Type {name} to go on: ").strip() != name:
        raise PadError("not confirmed")


def write(f, a, ask):
    f.steady()
    try:
        f.identify(a.any_version)
    except (PadError, OSError) as e:             # seen once, after a jump from our own firmware
        raise PadError(f"{e}\nIf boot mode doesn't answer at all: get the pad off, then hold L + R while plugging in") from None
    if a.no_checksums:
        confirm(ask, "ONLY FOR RECOVERY. This erases and writes the whole app and installs it, without checking what was written.",
                RECOVERY_NAME)
        f.write_unchecked()
    else:
        todo = f.differing()
        print(f"{len(todo)} of {len(f.blocks)} blocks to write, {len(f.blocks) - len(todo)} already right", flush=True)
        confirm(ask, f"This writes {a.image or 'v1.00'} to the pad" + ("." if a.stage_only else " and installs it."),
                f"{NAME} {a.image.upper()}" if a.image else NAME)
        f.write_all(todo)
    if a.stage_only:
        print("Written but not installed, as asked. Unplug the pad and see whether it starts normally.")
    else:
        f.install()
        print(f"Done. The pad should start with {a.image or 'v1.00'}, in about 8 s." + (f"\n{WAY_BACK}" if a.image else ""))


def flash(hid, app, a, ask, log):
    dev = pr.open_boot(hid)
    try:
        f = Flasher(Logged(dev, log), app, a.stage_only)
        try:
            write(f, a, ask)
        except (PadError, OSError, EOFError, KeyboardInterrupt) as e:
            raise PadError(f"{e or type(e).__name__}\n{f.state()}") from None
    finally:
        dev.close()


def restart(hid, log):
    """Leaves boot mode. Writes no flash, so it needs no file."""
    dev = pr.open_boot(hid)
    try:
        f = Flasher(Logged(dev, log), None, False)
        f.product()
        try:
            f._command(frame(CMD_RESET), WRITE_TIMEOUT)
            print("accepted: what is installed starts now")
        except (PadError, OSError) as e:        # the pad may be gone before it answers
            print(f"sent, but no answer ({e}). See what appears on USB")
    finally:
        dev.close()


def main(argv=None, hid=None, ask=input):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter, allow_abbrev=False)
    ap.add_argument("--write", action="store_true", help="really write; needs the owner's go-ahead")
    ap.add_argument("--restart", action="store_true", help="only leave boot mode: writes no flash. Needs the owner's go-ahead")
    way = ap.add_mutually_exclusive_group()
    way.add_argument("--stage-only", action="store_true", help="stop before the install command")
    way.add_argument("--no-checksums", action="store_true", help="only for recovery")
    ap.add_argument("--image", nargs=2, metavar=("NAME", "FILE.bin"), help=f"one of our own: {', '.join(OURS)}")
    ap.add_argument("--any-version", action="store_true", help="only to finish an interrupted run")
    ap.add_argument("file", nargs="?", metavar="V1.00.dat", help="8BitDo's file; default: vendor/stock-firmware")
    a = ap.parse_args(argv)
    try:
        a.image, path = a.image or (None, None)
        if a.restart and (a.write or a.stage_only or a.no_checksums or a.any_version or a.image or a.file):
            raise PadError("--restart goes alone")
        if a.image == COMPLETE and a.file:
            raise PadError(f"{COMPLETE} goes without 8BitDo's file")
        if a.image != COMPLETE and not a.restart:
            app = pr.load_stock([a.file or pr.STOCK / "Ultimate_3C_Bluetooth_Firmware_V1.00.dat"])["1.00"]
        if a.image is not None:
            if a.image not in OURS or a.no_checksums:
                raise PadError(f"--image is for {' and '.join(OURS)}, and not with --no-checksums")
            app = complete(path) if a.image == COMPLETE else over_stock(a.image, path, app)
        if not a.write and not a.restart:
            dry_run(app, a.stage_only, not a.no_checksums)
            return 0
        if hid is None:
            try:
                import hid
            except ImportError:
                raise PadError("hidapi is missing: uv run --with hidapi tools/pad_flash.py") from None
        with open_log("flash") as log:
            if a.restart:
                restart(hid, log)
            else:
                flash(hid, app, a, ask, log)
    except (PadError, OSError) as e:
        return f"error: {e}"
    return 0


if __name__ == "__main__":
    sys.exit(main())
