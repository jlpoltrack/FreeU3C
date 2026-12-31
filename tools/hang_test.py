#!/usr/bin/env python3
"""Hung-app test: makes stock v1.00 on an Ultimate 3C BT hang on purpose, then only watches. Writes no flash.

  hang_test.py [V1.00.dat]               dry run: prints the frames, no USB
  hang_test.py --send [V1.00.dat]        does the watchdog reset the pad?
  hang_test.py --send --boot [V1.00.dat] the same, with L + R held during the reset: does boot mode come up?

EVERY RUN WITH --send NEEDS THE OWNER'S GO-AHEAD: without a watchdog the pad stays frozen until its battery is empty.
Turn the pad on, on the cable, just before; never on Bluetooth. It must be in Switch mode (057e:2009). Uses libusb, so it needs sudo, as
app_read.py --libusb: docs/first-session.md. What it proves, and the risk: docs/second-session.md, part A
"""
import argparse
import os
import sys
import time

if os.geteuid() == 0:
    sys.dont_write_bytecode = True            # no files that belong to root

import app_read
import usb_direct
from pad_read import PadError
from usb_log import Logged, open_log

HANG = bytes.fromhex("01 66 aa 00 1b").ljust(64, b"\0")     # Switch mode, class 00, command 1B
HANG_CODE = (0x0102D180, 0x0102D1A0)          # the part of the running app that handles it: must be v1.00's
REPORT_ID, ENOUGH = 0x30, 20                  # gamepad reports wanted within SAMPLE s
SAMPLE, QUIET, NO_EFFECT, FROZEN, WATCH, STEADY, POLL = 0.5, 0.5, 2.0, 20.0, 30.0, 5.0, 0.5
APP, BOOT = usb_direct.IDS, (0x2DC8, 0x2088)
STUCK = """THE PAD IS PROBABLY FROZEN. Nothing was written to its flash. In this order:
  1. Unplug it, wait 10 s, plug it in again. 2. Unplugged: hold Home for 30 s. Whether that cuts the power is unknown.
  3. Leave it unplugged until the battery is empty, up to about a day or more. Then plug it in; if needed with L + R held.
  Whether the cell is protected against running too low is unknown. Opening the pad and unplugging the battery is gentler, if that is an option."""


class Test:
    def __init__(self, dev, note):
        self._dev, self._note, self.sent_at = dev, note, None

    def say(self, what):
        self._note(what)
        print(what, flush=True)

    def after(self):
        return time.monotonic() - self.sent_at

    def check_alive(self):
        """Reports come from the main loop, which also feeds the watchdog. It started just before that loop. In the other state in
        which the pad takes commands, "off but charging", the watchdog is stopped, and no reports come."""
        for limit in (0.2, SAMPLE):                                 # first what piled up while the user typed
            reports, end = 0, time.monotonic() + limit
            while time.monotonic() < end:
                got = self._dev.read(64, 20)
                reports += bool(got) and got[0] == REPORT_ID
        if reports < ENOUGH:
            raise PadError(f"stopped, nothing sent: only {reports} gamepad reports in {SAMPLE} s, so the watchdog may be off")

    def send(self):
        """Once, and always this frame."""
        if self.sent_at is not None:
            raise PadError("refusing to send it twice")
        self.sent_at = time.monotonic()
        if self._dev.write(HANG) != len(HANG):
            raise PadError("USB write failed")

    def wait_for_reset(self, boot):
        """Until reading fails, because the pad has left USB."""
        last, silent = 0.0, False
        while self.after() < FROZEN:
            try:
                got = self._dev.read(64, 50)
            except PadError as e:
                self.say(f"{self.after():.1f} s: the pad left USB ({e})")
                return
            if got:
                last = self.after()
            if not silent and self.after() - last > QUIET:
                silent = True
                self.say(f"frozen: the last report came {last:.2f} s after the command")
                if boot:
                    self.say(">>> HOLD L + R NOW, and keep holding until this program ends <<<")
            if not silent and self.after() > NO_EFFECT:
                raise PadError("the command had no effect: the pad still sends reports")
        raise PadError(f"no reset within {FROZEN:.0f} s\n{STUCK}")

    def watch(self, present):
        """What is on USB from now on, until a device has stayed for a while."""
        seen, since = None, time.monotonic()
        while self.after() < WATCH:
            now = present()
            if now != seen:
                seen, since = now, time.monotonic()
                self.say(f"{self.after():.1f} s: on USB: {', '.join(f'{v:04x}:{p:04x}' for v, p in now) or 'nothing'}")
            if now and time.monotonic() - since > STEADY:
                break
            time.sleep(POLL)
        return seen


def verdict(seen, boot):
    if not seen:
        raise PadError("the pad did not come back. Unplug it and turn it on; if that fails, hold L + R while plugging it in")
    if seen == [BOOT if boot else APP]:
        return "PASSED: a hung app can be recovered with L + R" if boot else "PASSED: the watchdog resets a hung app"
    if boot and seen == [APP]:
        return "The watchdog works, but boot mode did not come up. Were L + R held in time?"
    return "UNEXPECTED: something else came back. Turn the pad off and on"


def dry_run(boot):
    print("DRY RUN: nothing is sent.\nReads first, repeated until answered, to be sure that v1.00 is running:")
    for addr in (app_read.VERSION_AT, app_read.APP, *HANG_CODE):
        print(f"  {(app_read.MODES[APP][1] + app_read.REQUEST).hex(' ')} {addr.to_bytes(4, 'little').hex(' ')}, then zeros to 64 bytes")
    print(f"Then once, after HANG was typed:\n  {HANG.rstrip(bytes(1)).hex(' ')}, then zeros to 64 bytes")
    print(f"Then only watching{', with L + R held' if boot else ''}. A frozen pad looks like this after {FROZEN:.0f} s:\n{STUCK}")


def run(lib, stock, boot, ask, log):
    dev = Logged(usb_direct.Direct(lib), log)
    test = Test(dev, dev.note)
    try:
        app = app_read.App(dev, APP)
        app_read.confirm(app, stock)
        for addr in HANG_CODE:
            if app.patient_block(addr, app_read.REPEATS) != stock[addr - app_read.APP:][:app_read.CHUNK]:
                raise PadError("stopped, nothing sent: the code for this command is not v1.00's")
        test.check_alive()
        print("The pad will freeze, and should restart by itself after about 3 s. Don't touch it"
              + (" until you are told to hold L + R." if boot else ", and don't unplug it."))
        if ask("Was it turned on just now, on the cable, without Bluetooth? Then type HANG to go on: ").strip() != "HANG":
            raise PadError("not confirmed, nothing sent")
        test.check_alive()
        test.send()
        test.wait_for_reset(boot)
    except KeyboardInterrupt:
        raise PadError("stopped" + (", nothing sent" if test.sent_at is None else f" after the command\n{STUCK}")) from None
    finally:
        dev.close()
    test.say(verdict(test.watch(lambda: usb_direct.present(lib)), boot))


def main(argv=None, lib=None, ask=input):
    """`lib` replaces the usb1 module in tests."""
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter, allow_abbrev=False)
    ap.add_argument("--send", action="store_true", help="really hang the pad; needs the owner's go-ahead")
    ap.add_argument("--boot", action="store_true", help="L + R will be held during the reset")
    ap.add_argument("stock", nargs="?", metavar="V1.00.dat")
    a = ap.parse_args(argv)
    try:
        if not a.send:
            dry_run(a.boot)
            return 0
        usb_direct.drop_root()
        stock = app_read.stock_app(a.stock)
        with open_log("hang") as log:
            run(lib or app_read.load("usb1", "libusb1"), stock, a.boot, ask, log)
    except (PadError, OSError, EOFError) as e:
        return f"error: {e}"
    return 0


if __name__ == "__main__":
    sys.exit(main())
