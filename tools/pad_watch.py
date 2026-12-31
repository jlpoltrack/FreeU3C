#!/usr/bin/env python3
"""Watch a pad from the computer. No sudo. Needs hidapi: uv run --with hidapi tools/pad_watch.py ...

  pad_watch.py usb [SECONDS]     which controllers come and go on USB, with times. Only lists, opens nothing.
                                 Our Xbox mode (2dc8:310b) is no HID device, so it doesn't show
  pad_watch.py live [SECONDS]    our firmware in generic mode (1209:0001): what it measures, and a summary at the end
  pad_watch.py boot              our firmware in generic mode: go to boot mode (2dc8:2088). Writes no flash
"""
import argparse
import struct
import sys
import time

from pad_read import PadError
from usb_log import open_log

VENDORS = (0x2DC8, 0x057E, 0x1209, 0x054C)
NAMES = {(0x2DC8, 0x2088): "BOOT MODE", (0x057E, 0x2009): "stock firmware, or ours in Switch mode", (0x2DC8, 0x2089): "stock firmware, D-input",
         (0x1209, 0x0001): "OUR FIRMWARE, generic mode", (0x054C, 0x05C4): "ours in DualShock 4 mode"}
OURS = (0x1209, 0x0001)
LIVE_ID, BOOT = 5, b"\x03BOOT\0\0\0"           # src/live.h, src/hid_report.h
LIVE = struct.Struct("<4B3I4H4h3h3h3hhHH4B")    # live_t
POLL, SHOW = 0.05, 1.0
BUTTONS = ("A", "B", "X", "Y", "L", "R", "ZL", "ZR", "MINUS", "PLUS", "L3", "R3", "HOME", "CAPTURE", "L4", "R4", "PL", "PR",
           "UP", "DOWN", "LEFT", "RIGHT", "STAR", "PAIR")      # src/pad_input.h
SENSORS = ("none found", "BMI160", "ICM-40607", "ICM-42670-P", "QMI8658", "unknown, ID 0x86")
BLUETOOTH = ("off", "starting", "waiting to be paired", "calling the known host", "connected", "failed")


def decode(report):
    """None while the pad has nothing to show yet. search: what the search for a motion sensor saw, as in src/imu.h."""
    if len(report) != 1 + LIVE.size or report[0] != LIVE_ID or report[1] > 1:
        raise PadError(f"unexpected live report: {bytes(report).hex(' ')}")
    if report[1] == 0:
        return None
    v = LIVE.unpack(bytes(report[1:]))
    return {"usb": bool(v[1] & 4), "save_failed": bool(v[1] & 16), "sensor": SENSORS[v[2]] + (f", search {v[24] & 0xFFFF:04x}" if v[2] in (0, 5) else ""), "bluetooth": BLUETOOTH[v[3]], "ms": v[4],
            "buttons": [n for i, n in enumerate(BUTTONS) if v[5] >> i & 1], "raw": v[7:11], "sticks": v[11:15], "accel": v[15:18],
            "gyro": v[18:21], "battery_mv": v[26], "battery_percent": v[27], "asserts": v[28], "longest_ms": v[29]}


def devices(hid):
    return sorted({(d["vendor_id"], d["product_id"], d.get("product_string") or "") for v in VENDORS for d in hid.enumerate(v, 0)})


def cmd_usb(hid, seconds, note):
    seen, start = None, time.monotonic()
    while time.monotonic() - start < seconds:
        now = devices(hid)
        if now != seen:
            seen = now
            what = "; ".join(f"{v:04x}:{p:04x} {name!r} {NAMES.get((v, p), '')}" for v, p, name in now) or "nothing"
            note(f"{time.monotonic() - start:6.1f} s  {what}")
        time.sleep(0.2)


def open_ours(hid):
    found = {d["path"]: d for d in hid.enumerate(*OURS)}
    if len(found) != 1:
        raise PadError(f"need exactly one 1209:0001, found {len(found)}. Our firmware shows it in generic mode: hold B while plugging in")
    dev = hid.device()
    dev.open_path(next(iter(found)))
    return dev


def cmd_live(hid, seconds, note):
    dev = open_ours(hid)
    seen, low, high, last, shown = set(), [0xFFFF] * 4, [0] * 4, None, None
    try:
        start = time.monotonic()
        while (now := time.monotonic() - start) < seconds:
            got = decode(dev.get_feature_report(LIVE_ID, 1 + LIVE.size))
            if got:
                changed = last is None or got["buttons"] != last["buttons"]
                seen |= set(got["buttons"])
                low, high = [min(p) for p in zip(low, got["raw"])], [max(p) for p in zip(high, got["raw"])]
                last = got
                if changed or now - shown > SHOW:
                    shown = now
                    note(f"{now:6.1f} s  {' '.join(got['buttons']) or '-'} | raw {got['raw']} sticks {got['sticks']} | accel {got['accel']} "
                         f"gyro {got['gyro']} | {got['battery_mv']} mV | slowest pass {got['longest_ms']} ms")
            time.sleep(POLL)
    finally:
        dev.close()
    if last is None:
        raise PadError("the pad answers, but measured nothing")
    note(f"SUMMARY\n  buttons seen: {' '.join(n for n in BUTTONS if n in seen) or 'none'}\n  not seen: {' '.join(n for n in BUTTONS if n not in seen)}\n"
         f"  raw sticks, LX LY RX RY: lowest {low}, highest {high}\n  motion sensor: {last['sensor']}\n  Bluetooth: {last['bluetooth']}\n"
         f"  battery: {last['battery_mv']} mV, {last['battery_percent']} %\n  failed checks: {last['asserts']} (`trial` refuses to save, which counts)")


def cmd_boot(hid, note):
    dev = open_ours(hid)
    try:
        dev.send_feature_report(BOOT)
    except OSError as e:                        # it may be gone before it answers
        note(f"the pad left while answering: {e}")
    finally:
        dev.close()
    note("asked for boot mode")
    cmd_usb(hid, 10, note)


def main(argv=None, hid=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter, allow_abbrev=False)
    ap.add_argument("cmd", choices=("usb", "live", "boot"))
    ap.add_argument("seconds", nargs="?", type=float, default=60)
    a = ap.parse_args(argv)
    try:
        if hid is None:
            try:
                import hid
            except ImportError:
                raise PadError("hidapi is missing: uv run --with hidapi tools/pad_watch.py") from None
        with open_log(f"watch-{a.cmd}") as log:
            def note(text):
                print(text, flush=True)
                print(text, file=log, flush=True)
            if a.cmd == "boot":
                cmd_boot(hid, note)
            else:
                (cmd_usb if a.cmd == "usb" else cmd_live)(hid, a.seconds, note)
    except (PadError, OSError) as e:
        return f"error: {e}"
    except KeyboardInterrupt:
        return "stopped"
    return 0


if __name__ == "__main__":
    sys.exit(main())
