#!/usr/bin/env python3
"""Find the radio core's microcode in stock Ultimate 3C BT firmware.

  radio_blob.py STOCK.dat OUT.bin     take it out, for ultimate3c-full (RADIO_BUILT_IN=ON); never commit the result
  radio_blob.py --stub OUT.bin        a stand-in, for the emulator: nothing of the real one
  radio_blob.py --find APP.bin        is it in this plain dump from 0x01018000, where our firmware looks?
"""
import hashlib
import struct
import sys
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "third_party" / "cryptdo8"))
import cryptdo8
import fw_info

SHA256 = "2cc9b7149ff2b6ae"         # start of the hash of the whole blob: 3C v1.00 and v1.01
SIZE, CRC = 7988, 0x94BCDBEA        # as in boards/ultimate3c/radio_source.h and radio_in_place.c
PLACES = {0x01030BC4: "v1.01", 0x01030BBC: "v1.00"}


def find(app):
    """Its offset in a plain app."""
    found = fw_info.find_radio_blob(app)
    if not found:
        raise ValueError("no radio microcode found")
    if not hashlib.sha256(app[found[0]:found[0] + found[3]]).hexdigest().startswith(SHA256):
        raise ValueError("unknown radio microcode: this firmware was written for the one in v1.00 and v1.01")
    return found[0]


def extract(raw):
    secs = cryptdo8.parse_image(raw)
    if len(secs) != 1 or secs[0]["pid"] != fw_info.PID_3C_BT:
        raise ValueError("not a stock Ultimate 3C BT file")
    app = cryptdo8.decrypt_section(raw, secs[0], cryptdo8.CIPHERS["yichip"])
    at = find(app)
    return app[at:at + SIZE]


def report(app):
    address = fw_info.APP_BASE + find(app)
    if address not in PLACES:
        raise ValueError(f"the right microcode, but at 0x{address:08x}: add that to boards/ultimate3c/radio_in_place.c first")
    return f"found at 0x{address:08x}, as in {PLACES[address]}"


def stub():
    """For the tests: nothing but the record that sets up both rings as the real one does, with the size and CRC of
    the real one. The last record exists for the CRC: running it backwards gives the 4 bytes that lead to the wanted one."""
    rings = struct.pack("<8H", 0x1C00, 0x1FFF, 0x1C00, 0x1C00, 0x4C80, 0x4FE0, 0x4C80, 0x4C80)
    records = struct.pack("<HHH", 0x55AA, len(rings), 0x4FF0) + rings + struct.pack("<HHH", 0x55AA, 4, 0x3000)
    ucode = bytes(SIZE - 6 - len(records) - 4)
    body = struct.pack("<HHH", 0x0200, 0x55AA, len(ucode)) + ucode + records
    crc = CRC ^ 0xFFFFFFFF
    for _ in range(32):
        crc = (crc ^ 0xEDB88320) << 1 | 1 if crc >> 31 else crc << 1
    return body + struct.pack("<I", crc ^ zlib.crc32(body) ^ 0xFFFFFFFF)


def main(argv):
    if len(argv) != 2:
        return __doc__
    try:
        if argv[0] == "--find":
            print(report(Path(argv[1]).read_bytes()))
        elif argv[0] == "--stub":
            Path(argv[1]).write_bytes(stub())
        else:
            Path(argv[1]).write_bytes(extract(Path(argv[0]).read_bytes()))
    except (ValueError, OSError) as e:
        return f"error: {e}"
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
