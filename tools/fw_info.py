#!/usr/bin/env python3
"""Identify an 8BitDo firmware .dat offline. Never talks to a controller.

  fw_info.py FILE.dat [...] [--out DIR]    --out also saves decrypted sections

Reports the sections, cipher, whether the plaintext is a Yichip Cortex-M0
app, the model code, and the radio core's microcode blob.
"""
import argparse, hashlib, re, struct, sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "third_party" / "cryptdo8"))
import cryptdo8

APP_BASE = 0x01018000
APP_ENTRY = bytes.fromhex("59480047")      # ldr r0,[pc,#0x164]; bx r0
# Header PID; the 3C family values come from 8BitDo's PC app, not from an image.
PRODUCTS = {
    0x2089: "Ultimate 3C Bluetooth (80NF)", 0x2066: "Ultimate 3C+ Wireless (81HL, not the 3C BT)",
    0x208C: "Ultimate 3C Wireless (not the 3C BT)", 0x600F: "Ultimate 2 Bluetooth",
    0x301A: "Ultimate 2C Bluetooth", 0x6007: "Ultimate Bluetooth (80NA)",
    0x3018: "Ultimate C Bluetooth (80KA)", 0x9018: "Zero 2 (80EL)",
}
PID_3C_BT = 0x2089          # the 3C image holds other pads' model codes, never its own 80NF
KNOWN_UCODE = {                            # sha256 prefix -> seen in
    "1a1d499e74e3": "Ultimate BT 1.11, Ultimate C BT 1.07, Zero 2 1.08, Ultimate 2 BT 1.04",
    "6b5c0c1ea694": "Ultimate 2 BT 2.00",
    "8554a0a6c0a2": "Ultimate 3C BT 1.00 and 1.01",
}
RADIO_REGS = {0xC4FE0: "IPC ring", 0xC8020: "BT ucode port", 0xC8040: "BT config",
              0xF8520: "BT wakeup"}


def u16(d, o):
    return struct.unpack_from("<H", d, o)[0]


def literals(d):
    """32-bit values loaded by Thumb 'ldr rX,[pc,#imm]' instructions."""
    out = set()
    for o in range(0, len(d) - 1, 2):
        h = u16(d, o)
        if h >> 11 == 9:
            t = ((o + 4) & ~3) + (h & 0xFF) * 4
            if t + 4 <= len(d):
                out.add(struct.unpack_from("<I", d, t)[0])
    return out


def find_radio_blob(d):
    """u16 ?, 0x55AA, u16 len, ucode, then {0x55AA, u16 len, u16 addr, data}*

    Record addresses are offsets from 0xC0000, the radio core's RAM window.
    Returns (offset, ucode, [(addr, data)], total_length) or None.
    """
    o = 1
    while (o := d.find(b"\xaa\x55", o + 1)) >= 0:
        if o + 4 > len(d):
            break
        n = u16(d, o + 2)
        p = o + 4 + n
        recs = []
        while p + 6 <= len(d) and d[p:p + 2] == b"\xaa\x55":
            size = u16(d, p + 2)
            if p + 6 + size > len(d):
                break
            recs.append((0xC0000 + u16(d, p + 4), d[p + 6:p + 6 + size]))
            p += 6 + size
        if n >= 256 and len(recs) >= 8:
            return o - 2, d[o + 4:o + 4 + n], recs, p - (o - 2)
    return None


def report(path, outdir):
    raw = Path(path).read_bytes()
    print(f"\n{path}: {len(raw)} bytes, md5 {hashlib.md5(raw).hexdigest()}")
    secs = cryptdo8.parse_sections(raw)
    if not secs:
        print("  no valid 8BitDo section header")
        return False
    is_yichip = is_3c = False
    for n, s in enumerate(secs):
        c = cryptdo8.detect_cipher(raw, s)
        print(f"  section {n}: version {s['id']}, load 0x{s['addr']:08x}, "
              f"{s['payload_len']} bytes, pid 0x{s['pid']:04x}, "
              f"cipher {c.NAME if c else 'UNKNOWN'}")
        if s["pid"] in PRODUCTS:
            print(f"    product: {PRODUCTS[s['pid']]}")
        is_3c |= s["pid"] == PID_3C_BT
        if not c:
            continue
        d = cryptdo8.decrypt_section(raw, s, c)
        if outdir:
            outdir.mkdir(parents=True, exist_ok=True)
            (outdir / f"{Path(path).stem}_s{n}.bin").write_bytes(d)
        if s["addr"] != APP_BASE or c.NAME != "yichip":
            continue
        entry = d[:4] == APP_ENTRY
        regs = [name for a, name in RADIO_REGS.items() if a in literals(d)]
        codes = sorted({m.decode() for m in re.findall(rb"(?<![\w])(\d\d[A-Z]{2})\0", d)})
        print(f"    Yichip app entry stub: {'yes' if entry else 'NO'}")
        print(f"    radio registers used: {', '.join(regs) or 'none'}")
        print(f"    model codes in image (shared code, not identity): {', '.join(codes) or 'none'}")
        blob = find_radio_blob(d)
        if blob:
            off, uc, recs, total = blob
            h = hashlib.sha256(uc).hexdigest()[:12]
            print(f"    radio blob at 0x{APP_BASE + off:08x}: {total} bytes, "
                  f"{len(uc)} ucode + {len(recs)} RAM records")
            print(f"    ucode {h}: {KNOWN_UCODE.get(h, 'NOT SEEN BEFORE')}")
        else:
            print("    radio blob: not found")
        is_yichip |= entry and len(regs) == len(RADIO_REGS) and blob is not None
    print("  Ultimate 3C Bluetooth image:", "yes" if is_3c else "no")
    print("  verdict:", "YC3121-family app with the known radio interface"
          if is_yichip else "not a match for the known YC3121 app layout")
    return is_yichip


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("files", nargs="+")
    ap.add_argument("--out", type=Path)
    a = ap.parse_args()
    for f in a.files:
        report(f, a.out)
