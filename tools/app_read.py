#!/usr/bin/env python3
"""Back up an Ultimate 3C BT's app and calibration through its running stock firmware. Read-only.

  app_read.py check [V1.00.dat]            version, calibration, first block of the app, and two small probes
  app_read.py backup NAME [V1.00.dat]      read 0x01017000-0x01034FFF twice, compare, save to vendor/dumps/NAME

The pad must be on and wired, in Switch mode (057e:2009) or D-input mode (2dc8:2089). Only for stock v1.00, where the command was studied:
docs/analysis/boot-flash.md, 12.1. Commands one byte away write or erase, so send() can produce one frame per mode only,
with one of a fixed set of addresses. Needs hidapi: uv run --with hidapi tools/app_read.py
--libusb goes straight to the USB endpoints instead, Switch mode only, with sudo: docs/first-session.md
"""
import argparse
import hashlib
import os
import struct
import sys
import time

if os.geteuid() == 0:
    sys.dont_write_bytecode = True            # no files that belong to root

import pad_read as pr
import usb_direct
from pad_read import PadError

sys.path.insert(0, str(pr.Path(__file__).resolve().parent.parent / "third_party" / "cryptdo8"))
import cryptdo8

CHUNK, REPORT = 32, 64
START, APP, END = 0x01017000, 0x01018000, 0x01035000
VERSION_AT, CALIBRATION_AT = 0x01017040, 0x01017060
PROBES = {0x010C0000: "update staging", 0x01080000: "button profiles"}
ADDRESSES = frozenset(range(START, END, CHUNK)) | frozenset(PROBES)
REQUEST = bytes.fromhex("04 0b00 0000 2000 0000 20000000")   # class, command, subcommand, length, CRC, total
ANSWER = bytes.fromhex("04 0400 0b00 2000")
ANSWER_END = bytes.fromhex("20000000 00000000")              # after the CRC: total, offset
REFUSED = bytes.fromhex("04 0500 0b00")
# Before the class byte, in the request and in the answer. In Switch mode the pad also reads the request as a normal output
# report 01. Its subcommand byte is then the first CRC byte: 0, which does nothing, also on a Nintendo controller.
MODES = {(0x2DC8, 0x2089): ("D-input mode", bytes.fromhex("81"), bytes.fromhex("02")),
         (0x057E, 0x2009): ("Switch mode", bytes.fromhex("01 66 aa"), bytes.fromhex("81 66 a5"))}
CALIBRATION_MAGIC = 0x01348A68
BUS_BLUETOOTH = 2
TIMEOUT, SETTLE = 0.06, 0.05                # s; the pad reports every 10 ms, and an answer comes between two reports
REPEATS = 40                                 # per address, only when no answer came
GAMEPAD = (0x30, 0x03)                       # report IDs in Switch and D-input mode
OTHER_ANSWER = bytes.fromhex("02 04")        # an answer in D-input form
LISTEN, KEEP = 1.0, 60                       # s after the last try of `check`; reports to print


class App:
    def __init__(self, dev, ids, timeout=TIMEOUT, settle=SETTLE):
        self.mode, self._out, self._in = MODES[ids]
        self._dev, self._timeout, self._settle = dev, timeout, settle
        self.last_reply = b""
        self.repeats, self.listen = 0, 0.0
        self.counts, self.strange, self._sent_at = {}, [], None

    def send(self, addr):
        """The only place that writes to USB: always the same frame for the mode, with one of ADDRESSES."""
        if (self._out, self._in) not in [m[1:] for m in MODES.values()]:
            raise PadError("refusing an unknown mode")
        if type(addr) is not int or addr not in ADDRESSES:
            raise PadError(f"refusing address {addr!r}")
        out = (self._out + REQUEST + struct.pack("<I", addr)).ljust(REPORT, b"\0")
        self._sent_at = time.monotonic()
        if self._dev.write(out) != REPORT:
            raise PadError("USB write failed")

    def _read(self, ms):
        """The only place that reads. Counts every report, and keeps the first ones that are not from the gamepad."""
        got = bytes(self._dev.read(REPORT, ms))
        if got:
            self.counts[got[0]] = self.counts.get(got[0], 0) + 1
            if got[0] not in GAMEPAD and len(self.strange) < KEEP:
                self.strange.append((None if self._sent_at is None else time.monotonic() - self._sent_at, got))
        return got

    def print_log(self):
        print("reports by ID:", ", ".join(f"{i:02x}: {n}" for i, n in sorted(self.counts.items())) or "none")
        print(f"not from the gamepad, first {KEEP} at most: {len(self.strange)}")
        for after, got in self.strange:
            when = "before the first request" if after is None else f"{after * 1000:.1f} ms after a request"
            print(f"  {when}: {got.hex(' ')}")

    def _quiet(self, seconds):
        """Drops everything for this long. Answers don't repeat the address, so none may be left over."""
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            self._read(5)

    def _wait_for_report(self):
        """Empties the queue and returns just after a gamepad report. The pad does not wait for the host to collect a packet
        before it writes the next one, so an answer survives best in the pause between two reports."""
        for _ in range(1000):
            if not self._read(1):
                break
        self._read(30)

    def block(self, addr):
        """32 bytes. One try."""
        skip = len(self._in)
        self.send(addr)
        others = 0
        end = time.monotonic() + self._timeout
        while time.monotonic() < end:
            r = self._read(50)
            if skip > 1 and r.startswith(OTHER_ANSWER):
                raise PadError(f"an answer in D-input form at {addr:#010x}, not used: {r.hex(' ')}")
            whole = r
            if skip > 1 and r[:1] == b"\0":     # seen on the owner's pad: the first packet after a request starts with 00
                r = self._in[:1] + r[1:]
            if not r.startswith(self._in + ANSWER[:1]):  # nothing, or another report
                others += bool(r)
                continue
            self.last_reply = whole
            if r.startswith(REFUSED, skip):
                raise PadError(f"the pad refused {addr:#010x}: {whole.hex(' ')}")
            if len(r) < skip + 17 + CHUNK or not r.startswith(ANSWER, skip) or not r.startswith(ANSWER_END, skip + 9):
                raise PadError(f"unexpected answer at {addr:#010x}: {whole.hex(' ')}")
            data = r[skip + 17:skip + 17 + CHUNK]
            if struct.unpack_from("<H", r, skip + 7)[0] != pr.crc16(data):
                raise PadError(f"wrong CRC at {addr:#010x}: {whole.hex(' ')}")
            return data
        raise TimeoutError(f"no answer at {addr:#010x} ({others} other reports came)")

    def patient_block(self, addr, repeats):
        """Asks again if no answer came, and only then. A late answer to one address can't be taken for another's: after
        every repeat the pad gets time to send it, and it is dropped."""
        for n in range(repeats + 1):
            self._wait_for_report()
            try:
                data = self.block(addr)
            except TimeoutError as e:
                self.repeats += 1
                last = e
                self._quiet(self._settle)
                continue
            if n:
                self._quiet(self._settle)
            return data
        self._quiet(self.listen)
        raise PadError(f"{last}, asked {repeats + 1} times")


def open_app(hid):
    """The device and its IDs. A Nintendo Pro Controller has the same IDs as the pad in Switch mode: none may be connected."""
    every = {d["path"]: (d, (vid, d["product_id"])) for vid in (0x2DC8, 0x057E) for d in hid.enumerate(vid, 0)}.values()
    if len(every) != 1 or next(iter(every))[1] not in MODES:
        names = ", ".join(f"{ids[0]:04x}:{ids[1]:04x}" for _, ids in every) or "none"
        raise PadError(f"need exactly one 8BitDo or Nintendo device, 057e:2009 or 2dc8:2089; found: {names}. "
                       "Turn the pad on and connect it by USB.")
    found = [d for d, _ in every]
    ids = next(iter(every))[1]
    if found[0].get("bus_type") == BUS_BLUETOOTH:
        raise PadError("the pad is connected by Bluetooth: use the cable")
    dev = hid.device()
    dev.open_path(found[0]["path"])
    return dev, ids


def stock_app(path):
    path = path or pr.STOCK / "Ultimate_3C_Bluetooth_Firmware_V1.00.dat"
    raw = pr.Path(path).read_bytes()
    if hashlib.sha256(raw).hexdigest() != pr.STOCK_FILES["1.00"]:
        raise PadError(f"{path} is not 8BitDo's v1.00 for the Ultimate 3C Bluetooth")
    return bytes(cryptdo8.decrypt_section(raw, cryptdo8.parse_image(raw)[0], cryptdo8.CIPHERS["yichip"]))


def confirm(app, stock):
    """Stops at the first sign that this is not the firmware we studied."""
    got = app.patient_block(VERSION_AT, REPEATS)
    print(f"version block: {got.hex(' ')}\n  whole reply: {app.last_reply.hex(' ')}", flush=True)
    if struct.unpack_from("<I", got)[0] != 100:
        raise PadError("stopped: this is not version 1.00")
    if app.patient_block(APP, REPEATS) != stock[:CHUNK]:
        raise PadError(f"stopped: the first block of the app is not v1.00's: {app.last_reply.hex(' ')}")
    print("version 1.00, and the app starts like 8BitDo's file", flush=True)


def cmd_check(app, stock):
    app.listen = LISTEN
    confirm(app, stock)
    got = app.patient_block(CALIBRATION_AT, REPEATS)
    known = struct.unpack_from("<I", got)[0] == CALIBRATION_MAGIC
    print(f"stick calibration: {'present' if known else 'NOT RECOGNISED'}: {got.hex(' ')}", flush=True)
    for addr, name in PROBES.items():
        print(f"{name}, {addr:#010x}: {app.patient_block(addr, REPEATS).count(0xFF)} of {CHUNK} bytes are FF", flush=True)
    print(f"asked again {app.repeats} times", flush=True)


def read_all(app):
    out = bytearray()
    for addr in range(START, END, CHUNK):
        out += app.patient_block(addr, REPEATS)
        if (addr + CHUNK - START) % 0x4000 == 0:
            print(f"  {addr + CHUNK - START:#x}/{END - START:#x}", flush=True)
    return bytes(out)


def cmd_backup(app, stock, path):
    confirm(app, stock)
    first = read_all(app)
    second = read_all(app)
    pr.save(path, first)
    print(f"{path}: {len(first)} bytes from {START:#010x}, sha256 {hashlib.sha256(first).hexdigest()}, "
          f"asked again {app.repeats} times")
    if first != second:
        n = sum(a != b for a, b in zip(first, second))
        raise PadError(f"the two reads differ in {n} bytes: this is NO reliable backup")
    code = first[APP - START:]
    differ = [APP + i for i in range(0, len(code), CHUNK) if code[i:i + CHUNK] != stock[i:i + CHUNK]]
    print("both reads are equal")
    print("the app is 8BitDo's v1.00, byte for byte" if not differ else
          f"the app DIFFERS from v1.00 in {len(differ)} blocks of 32: {', '.join(f'{a:#010x}' for a in differ[:16])}")


def load(name, package):
    try:
        return __import__(name)
    except ImportError:
        raise PadError(f"{package} is missing: docs/first-session.md") from None


def connect(direct, lib):
    if direct:
        return usb_direct.Direct(lib or load("usb1", "libusb1")), usb_direct.IDS
    return open_app(lib or load("hid", "hidapi"))


def main(argv=None, lib=None):
    """`lib` replaces the hid or usb1 module in tests."""
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter, allow_abbrev=False)
    ap.add_argument("--libusb", action="store_true", help="straight to the USB endpoints, with sudo")
    sub = ap.add_subparsers(dest="cmd", required=True)
    c = sub.add_parser("check", allow_abbrev=False)
    b = sub.add_parser("backup", allow_abbrev=False)
    b.add_argument("name")
    for p in (c, b):
        p.add_argument("stock", nargs="?", metavar="V1.00.dat")
    a = ap.parse_args(argv)
    try:
        if a.libusb:
            usb_direct.drop_root()
        path = pr.new_dump_path(a.name) if a.cmd == "backup" else None      # fail before touching USB
        stock = stock_app(a.stock)
        dev, ids = connect(a.libusb, lib)
        try:
            app = App(dev, ids)
            print(app.mode)
            try:
                cmd_check(app, stock) if a.cmd == "check" else cmd_backup(app, stock, path)
            finally:
                app.print_log()
        finally:
            dev.close()
    except (PadError, OSError) as e:                     # TimeoutError is an OSError
        return f"error: {e}"
    except KeyboardInterrupt:
        return "stopped; nothing was saved"
    return 0


if __name__ == "__main__":
    sys.exit(main())
