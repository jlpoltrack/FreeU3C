#!/usr/bin/env python3
"""Read-only USB access to an 8BitDo pad in boot mode. It cannot write, erase or reset.

  pad_read.py                              list 8BitDo HID devices; sends nothing
  pad_read.py identify                     ask the boot-mode pad which model it is
  pad_read.py read NAME WHERE [--length N]
                                           save flash to vendor/dumps/NAME
  pad_read.py peek WHERE [--length N]
                                           show up to 32 bytes, save nothing
  pad_read.py version                      ask a 3C for its firmware version, once
  pad_read.py crc [--all] [V1.00.dat V1.01.dat]
                                           ask a 3C for the checksum of each block of its app and
                                           compare with 8BitDo's files (vendor/stock-firmware/);
                                           --all: go on if the first block fits neither

WHERE is --offset O, from the start of the app as 8BitDo's updater counts on the 3C, or
--addr A, an absolute address as on other pads. One of them must be given.

Needs the hidapi package, e.g. uv run --with hidapi tools/pad_read.py
Identify tries the 3C's layout first, as read from 8BitDo's app, then those of other 8BitDo
Yichip pads. No answer means "different layout", not "broken".
The checksum request is the one 8BitDo's updater sends before it erases anything. That it only
reads is very likely, not proven, so it goes out for a 3C only, once per block, in one fixed form.
Dumps hold 8BitDo code and pairing keys: keep them private.
"""
import argparse
import hashlib
import os
import re
import struct
import sys
import time
from pathlib import Path

VID = 0x2DC8
PID_3C_BT = 0x2089
BOOT_PIDS = {0x2088: "Ultimate 3C BT boot mode", 0x3208: "shared 8BitDo boot mode"}
NAMES = {PID_3C_BT: "Ultimate 3C BT", **BOOT_PIDS}

CMD_READ, CMD_IDENTIFY, CMD_CRC, CMD_VERSION = 0x0005, 0x0008, 0x00C3, 0x00C0
ALLOWED = frozenset((CMD_READ, CMD_IDENTIFY, CMD_CRC, CMD_VERSION))   # nothing else can leave send()

# Layouts used by working tools: read subcommand, identify length and CRC field.
LAYOUTS = {"Ultimate 3C": (0, 0, 0), "Ultimate 2 BT": (0, 4, 0), "Micro": (0x5B, 0, 0xFFFF)}
OUT_3C = 0x81                                   # the only output report in the 3C's descriptor
REPLY_HEADS = (b"\x02\x05", b"\0\x05")         # the 3C's input report is 2

REPORT = 64
READ_CHUNK = 32
READ_SUBS = (0, 0x5B)                          # 0x5B: only the Micro is known to use it
FLASH = range(0x01000000, 0x01100000)           # flash window only, never registers
OFFSETS = range(0, 0x1D000)                     # the app, counted from its start
PRIVATE = range(0x0107C000, 0x010C0000)         # pairing keys among others: peek never shows these bytes
DUMPS = Path(__file__).resolve().parent.parent / "vendor" / "dumps"

# CMD_CRC can leave with these payloads only: offset, length and block size, as 8BitDo's updater sends them to a 3C.
# On some other pads the same command does more than read (docs/3c-facts.md).
BLOCK = 0x1000
CRC_PAYLOADS = {at: struct.pack("<III", at, BLOCK, BLOCK) for at in range(0, 0x1D000, BLOCK)}
CRC_TIMEOUT = 3.0
STOCK = Path(__file__).resolve().parent.parent / "vendor" / "stock-firmware"
STOCK_FILES = {                                 # SHA-256 as in docs/3c-facts.md
    "1.00": "33ca65675c1846471c143de918e6c946177f34087bdcaabc6aaae5e59cee3015",
    "1.01": "312a9ef393af1b207dd77a12532a3b11bc2a385ba7ef7201af5e66013a98f919"}


class PadError(Exception):
    pass


class Pad:
    def __init__(self, dev, platform=sys.platform, read_sub=None):
        if read_sub is not None and read_sub not in READ_SUBS:
            raise PadError(f"refusing read subcommand {read_sub!r}")
        self._dev, self._read_sub = dev, read_sub   # None: the layout's own
        # Other pads on macOS: report ID 5 first, as the 80NA tool sends it. Elsewhere: unnumbered only.
        self._ways = [("Ultimate 3C", OUT_3C)]
        for report in ((5, None) if platform == "darwin" else (None,)):
            self._ways += [("Ultimate 2 BT", report), ("Micro", report)]
        self.last_reply = b""                   # the one that was accepted, whole
        self.pid = None                         # what it answered to IDENTIFY
        self.way = self._ways[0]

    def send(self, cmd, addr=0, length=0):
        """The only place that writes to USB. Refuses anything not in ALLOWED."""
        if cmd not in ALLOWED:
            raise PadError(f"refusing command {cmd!r}: this tool is read-only")
        name, report = self.way
        payload = b""
        if cmd in (CMD_CRC, CMD_VERSION) and (self.pid != PID_3C_BT or report != OUT_3C):
            raise PadError(f"refusing command {cmd:#04x}: not identified as an Ultimate 3C BT")
        if cmd == CMD_VERSION and (addr != 0 or length != 0 or self._read_sub is not None):
            raise PadError("refusing a version request with an address, length or subcommand")
        if cmd == CMD_CRC:
            if type(addr) is not int or addr not in CRC_PAYLOADS or length != BLOCK:
                raise PadError("refusing a checksum request for anything but one block of the app")
            payload = CRC_PAYLOADS[addr]
            addr, length = 0, len(payload)      # the offset is only in the payload
        if cmd == CMD_READ and self.pid == PID_3C_BT and self._read_sub:
            raise PadError("refusing --sub for a 3C: nobody has seen what it does there")
        read_sub, id_length, id_crc = LAYOUTS[name]
        read_sub = read_sub if self._read_sub is None else self._read_sub
        sub, crc = {CMD_READ: (read_sub, 0), CMD_IDENTIFY: (0, id_crc), CMD_CRC: (0, crc16(payload)),
                    CMD_VERSION: (0, 0)}[cmd]
        if cmd == CMD_IDENTIFY:
            length = id_length
        f = bytearray(REPORT)
        f[0] = 0x05
        struct.pack_into("<HHHHII", f, 1, cmd, sub, length, crc, length, addr)  # second length: total
        f[17:17 + len(payload)] = payload
        if report == OUT_3C:
            out = bytes([OUT_3C]) + bytes(f[:REPORT - 1])   # the frame's last byte is always unused here
        else:
            out = bytes(f) if report else b"\0" + bytes(f)
        if self._dev.write(out) != len(out):
            raise PadError("USB write failed")

    def _reply(self, cmd, addr, length, timeout):
        """Reply: 02 05 or 00 05, u16 status, u16 command, u16 length, ..., u32 address at 14, data at 18."""
        seen = []
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            r = bytes(self._dev.read(REPORT, 50))
            if not r:
                continue
            if r not in seen:
                seen.append(r)
            if len(r) < 18 + length or r[:2] not in REPLY_HEADS:
                continue
            status, echo, got = struct.unpack_from("<HHH", r, 2)
            if echo != cmd:
                continue
            if status:
                raise PadError(f"pad returned status {status:#06x}: {r.hex(' ')}")
            if cmd == CMD_READ and (got, struct.unpack_from("<I", r, 14)[0]) != (length, addr):
                continue
            self.last_reply = r
            return r[18:18 + length]
        raise TimeoutError("; ".join(f"unexpected reply {r.hex(' ')}" for r in seen[:4]) or "no reply")

    def _drain(self):
        """Drops late replies, so that none is taken for an answer to the next layout."""
        for _ in range(100):
            if not self._dev.read(REPORT, 1):
                return

    def ask(self, cmd, addr=0, length=0, tries=3, timeout=1.0, expect=None):
        """Returns `expect` bytes of the answer, or else `length`."""
        errors = []                             # of every try: a late or odd reply may come only once
        for _ in range(tries):
            self.send(cmd, addr, length)
            try:
                return self._reply(cmd, addr, length if expect is None else expect, timeout)
            except TimeoutError as e:
                if str(e) not in errors:
                    errors.append(str(e))
        raise PadError(f"command {cmd:#04x} at {addr:#010x}: {'; '.join(errors)}")

    def block_crc(self, offset, timeout=CRC_TIMEOUT):
        """The pad's CRC-16 of one encrypted block of the app. One try only."""
        self._drain()
        return struct.unpack("<H", self.ask(CMD_CRC, offset, BLOCK, 1, timeout, 2))[0]

    def version_replies(self, timeout=1.0):
        """Asks once. Every report that came, whatever it holds, up to the first one that answers the request."""
        self._drain()
        self.send(CMD_VERSION)
        seen = []
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            r = bytes(self._dev.read(REPORT, 50))
            if r:
                seen.append(r)
                if is_version_reply(r):
                    break
        return seen

    def identify(self, timeout=1.0, only_3c=False):
        """Try each known layout, and keep the first one the pad answers."""
        errors = []
        self.pid = None
        for self.way in self._ways[:1] if only_3c else self._ways:
            self._drain()
            try:
                self.pid = struct.unpack("<I", self.ask(CMD_IDENTIFY, length=4, timeout=timeout))[0] & 0xFFFF
                return self.pid
            except PadError as e:
                errors.append(f"{self.way_name()}: {e}")
        raise PadError("\n  ".join(["the pad answered none of the known layouts", *errors]))

    def way_name(self):
        name, report = self.way
        return f"{name} layout, {f'report ID {report:#04x}' if report else 'unnumbered report'}"

    def read_flash(self, addr, length, progress=lambda done: None, space=FLASH):
        """space: FLASH for absolute addresses, OFFSETS for offsets into the app."""
        check_range(space, addr, length)
        out = bytearray()
        while len(out) < length:
            n = min(READ_CHUNK, length - len(out))
            out += self.ask(CMD_READ, addr + len(out), n)
            progress(len(out))
        return bytes(out)


def is_version_reply(r):
    return len(r) >= 26 and r[:2] in REPLY_HEADS and struct.unpack_from("<H", r, 4)[0] == CMD_VERSION


def check_range(space, start, length):
    """The two spaces do not overlap, so neither kind of number can pass for the other."""
    if space not in (FLASH, OFFSETS):
        raise PadError("unknown address space")
    if length <= 0 or start not in space or start + length - 1 not in space:
        kind = "offsets" if space == OFFSETS else "absolute addresses"
        raise PadError(f"range must be inside {space.start:#010x}-{space.stop:#010x} for {kind}")


def devices(hid):
    """One entry per path: macOS lists a device once per HID usage."""
    return list({d["path"]: d for d in hid.enumerate(VID, 0)}.values())


def open_boot(hid):
    found = [d for d in devices(hid) if d["product_id"] in BOOT_PIDS]
    if len(found) != 1:
        raise PadError(f"need exactly one pad in boot mode, found {len(found)}. "
                       "Turn it off, then hold L + R while plugging in USB.")
    dev = hid.device()
    dev.open_path(found[0]["path"])
    return dev


def new_dump_path(name):
    if not re.fullmatch(r"\w[\w.-]*", name):
        raise PadError("NAME must be a plain file name; dumps go to vendor/dumps/")
    path = DUMPS / name
    if path.exists():
        raise PadError(f"{path} already exists")
    return path


def save(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    with os.fdopen(fd, "wb") as f:
        f.write(data)


def cmd_list(hid):
    found = devices(hid)
    for d in found:
        pid = d["product_id"]
        print(f"{VID:04x}:{pid:04x}  {NAMES.get(pid, 'other 8BitDo device')}  "
              f"{d.get('product_string') or ''}  usage {d.get('usage_page', 0):#x}/{d.get('usage', 0):#x}")
    if not found:
        print("no 8BitDo HID devices found")


def show(where, addr, data, reply):
    """Bytes and the reply's CRC field: if the CRC is not that of the bytes, the pad changed them after reading."""
    blank = data.count(0xFF)
    print(f"{where}: {len(data)} bytes, {blank} of them FF")
    if addr + len(data) > PRIVATE.start and addr < PRIVATE.stop:
        print("  not shown: may hold pairing keys")
        return
    print(f"  {data.hex(' ')}")
    print(f"  CRC field {struct.unpack_from('<H', reply, 8)[0]:#06x}, CRC of these bytes {crc16(data):#06x}")


def crc16(data):
    """CRC-16/MODBUS, as in the frames."""
    crc = 0xFFFF
    for b in data:
        crc = crc >> 8 ^ CRC_TABLE[(crc ^ b) & 0xFF]
    return crc


def _crc_entry(n):
    for _ in range(8):
        n = n >> 1 ^ 0xA001 if n & 1 else n >> 1
    return n


CRC_TABLE = [_crc_entry(n) for n in range(256)]


def load_stock(files):
    """The encrypted app of each version. Refuses anything but 8BitDo's own files."""
    out = {}
    for (version, sha), path in zip(STOCK_FILES.items(), files):
        data = Path(path).read_bytes()
        if hashlib.sha256(data).hexdigest() != sha:
            raise PadError(f"{path} is not 8BitDo's v{version} for the Ultimate 3C Bluetooth")
        out[version] = data[28:]
    return out


def cmd_crc(hid, a):
    if len(a.files) not in (0, 2):
        raise PadError("give both files, v1.00 first, or none")
    stock = load_stock(a.files or [STOCK / f"Ultimate_3C_Bluetooth_Firmware_V{v}.dat" for v in STOCK_FILES])
    known = {at: {v: crc16(app[at:at + BLOCK]) for v, app in stock.items()} for at in CRC_PAYLOADS}
    first = next(at for at in known if len(set(known[at].values())) == len(stock))   # tells the versions apart
    with_3c(hid, lambda pad: compare_blocks(pad, known, first, a.all))


def with_3c(hid, work):
    dev = open_boot(hid)
    try:
        pad = Pad(dev)
        pid = pad.identify(only_3c=True)
        print(f"pad says it is {pid:#06x}, {pad.way_name()}")
        if pid != PID_3C_BT:
            raise PadError(f"refusing to go on: expected {PID_3C_BT:#06x}")
        work(pad)
    finally:
        dev.close()


def show_version(pad):
    """Data as 8BitDo's app reads it: u16 PID, 2 unexplained bytes, u32 version. It may be what the last update stored."""
    replies = pad.version_replies()
    for r in replies:
        print(f"whole reply: {r.hex(' ')}", flush=True)
    if not replies or not is_version_reply(replies[-1]):
        raise PadError("no answer to the version request" if not replies else "no reply fits the version request")
    status, _, length = struct.unpack_from("<HHH", replies[-1], 2)
    if status:
        raise PadError(f"pad returned status {status:#06x}")
    pid, version = struct.unpack_from("<H2xI", replies[-1], 18)
    print(f"length field {length}, PID {pid:#06x}, version word {version:#010x}")
    print("version: none stored" if version == 0xFFFFFFFF else f"version: {(version & 0xFFFF) / 100:.2f}, beta {version >> 16}")
    if pid != PID_3C_BT:
        print(f"WARNING: the PID is not {PID_3C_BT:#06x}: the numbers may mean something else")


def compare_blocks(pad, known, first, go_on=False):
    """Any missing or refused answer ends it. A CRC that fits no version ends it only at the first block, unless go_on."""
    fits = {}
    for at in [first, *(at for at in known if at != first)]:
        try:
            crc = pad.block_crc(at)
        except PadError as e:
            raise PadError(f"stopped at offset {at:#07x}, after {len(fits)} of {len(known)} blocks: {e}") from e
        fits[at] = [v for v, want in known[at].items() if want == crc]
        print(f"offset {at:#07x}  CRC {crc:#06x}  {'v' + ' and v'.join(fits[at]) if fits[at] else 'NEITHER VERSION'}", flush=True)
        if at == first or not (fits[at] or go_on):
            print(f"  whole reply: {pad.last_reply.hex(' ')}", flush=True)
        if not (fits[first] or go_on):
            raise PadError("stopped: the first block fits neither version")
    print(f"{len(fits)} blocks compared")
    for v in STOCK_FILES:
        n = sum(v in f for f in fits.values())
        print(f"  v{v}: {n} match{' = the whole app' if n == len(known) else ''}")
    odd = [f"{at:#x}" for at in sorted(fits) if not fits[at]]
    print(f"  neither: {', '.join(odd) or 'none'}")


def cmd_pad(hid, a):
    path = new_dump_path(a.name) if a.cmd == "read" else None   # fail before touching USB
    if a.cmd == "peek" and not 0 < a.length <= READ_CHUNK:
        raise PadError(f"peek takes 1 to {READ_CHUNK} bytes")
    if a.cmd != "identify":
        space, start = (FLASH, a.addr) if a.offset is None else (OFFSETS, a.offset)
        if a.length is None:
            a.length = OFFSETS.stop - start if space == OFFSETS else 0x1D000
        check_range(space, start, a.length)
        where = f"offset {start:#x} into the app" if space == OFFSETS else f"absolute address {start:#010x}"
    dev = open_boot(hid)
    try:
        pad = Pad(dev, read_sub=getattr(a, "sub", None))
        pid = pad.identify()
        print(f"pad says it is {pid:#06x} ({NAMES.get(pid, 'not an Ultimate 3C BT')}), {pad.way_name()}")
        print(f"whole reply: {pad.last_reply.hex(' ')}")
        if a.cmd == "identify":
            return
        if pid != PID_3C_BT:
            raise PadError(f"refusing to read: expected {PID_3C_BT:#06x}")
        if a.cmd == "peek":
            show(where, start, pad.read_flash(start, a.length, space=space), pad.last_reply)
            return
        data = pad.read_flash(start, a.length,
                              lambda n: n % 0x4000 or print(f"  {n:#x}/{a.length:#x}"), space)
        save(path, data)
        print(f"{path}: {len(data)} bytes from {where}, sha256 {hashlib.sha256(data).hexdigest()}")
        if data.count(0xFF) == len(data):
            print("WARNING: every byte is FF. This is no backup: the pad may hide the data, or a block failed its check.")
    finally:
        dev.close()


def main(argv=None, hid=None):
    ap = argparse.ArgumentParser(allow_abbrev=False, description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd")
    sub.add_parser("identify")
    r = sub.add_parser("read", allow_abbrev=False)
    r.add_argument("name")
    r.add_argument("--length", type=lambda s: int(s, 0), help="default: the app, or what is left of it")
    sub.add_parser("version", allow_abbrev=False)
    c = sub.add_parser("crc", allow_abbrev=False)
    c.add_argument("--all", action="store_true", help="go on if the first block fits neither version")
    c.add_argument("files", nargs="*", metavar="FILE.dat")
    k = sub.add_parser("peek", allow_abbrev=False)
    k.add_argument("--length", type=lambda s: int(s, 0), default=READ_CHUNK)
    for p in (r, k):
        w = p.add_mutually_exclusive_group(required=True)
        w.add_argument("--offset", type=lambda s: int(s, 0))
        w.add_argument("--addr", type=lambda s: int(s, 0))
        p.add_argument("--sub", type=lambda s: int(s, 0), choices=READ_SUBS, help="READ subcommand, instead of the layout's own. Refused for a 3C")
    a = ap.parse_args(argv)
    if hid is None:
        try:
            import hid
        except ImportError:
            return "hidapi is missing: uv run --with hidapi tools/pad_read.py"
    try:
        {None: lambda: cmd_list(hid), "crc": lambda: cmd_crc(hid, a),
         "version": lambda: with_3c(hid, show_version)}.get(a.cmd, lambda: cmd_pad(hid, a))()
    except (PadError, OSError) as e:
        return f"error: {e}"
    return 0


if __name__ == "__main__":
    sys.exit(main())
