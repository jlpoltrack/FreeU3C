#!/usr/bin/env python3
"""Pack an app binary into an 8BitDo .dat for the Ultimate 3C BT. Offline: it cannot flash.

  fw_pack.py APP.bin OUT.dat --version N      e.g. --version 101 for v1.01
  fw_pack.py --self-test STOCK.dat            unpack and repack a stock file, compare every byte
"""
import argparse
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "third_party" / "cryptdo8"))
import cryptdo8
import fw_info

BLOCK = cryptdo8.BLOCK * 4
STOCK_SIZE = 118784       # largest app seen on a 3C; more is unproven, so refused


def pack(app, version):
    if not 0 < version < 1000:
        raise ValueError("version is an integer such as 101 for v1.01")
    if app[:4] != fw_info.APP_ENTRY:
        raise ValueError("no Yichip entry stub at offset 0: the boot code could not start this")
    if len(app) > STOCK_SIZE:
        raise ValueError(f"app is {len(app)} bytes; the stock size limit is {STOCK_SIZE}")
    return cryptdo8.build_section(app, cryptdo8.CIPHERS["yichip"], version,
                                  addr=fw_info.APP_BASE, pid=fw_info.PID_3C_BT)


def self_test(raw):
    secs = cryptdo8.parse_image(raw)
    if len(secs) != 1 or secs[0]["pid"] != fw_info.PID_3C_BT:
        raise ValueError("not a stock Ultimate 3C BT file")
    app = cryptdo8.decrypt_section(raw, secs[0], cryptdo8.CIPHERS["yichip"])
    return pack(app, secs[0]["id"]) == raw


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("app", nargs="?", type=Path)
    ap.add_argument("out", nargs="?", type=Path)
    ap.add_argument("--version", type=int)
    ap.add_argument("--self-test", type=Path, metavar="STOCK")
    a = ap.parse_args(argv)
    try:
        if a.self_test:
            ok = self_test(a.self_test.read_bytes())
            print("identical" if ok else "DIFFERENT")
            return 0 if ok else 1
        if not (a.app and a.out and a.version):
            ap.error("need APP.bin, OUT.dat and --version")
        data = pack(a.app.read_bytes(), a.version)
        with a.out.open("xb") as f:         # never overwrite a stock file
            f.write(data)
        print(f"{a.out}: {len(data)} bytes, version {a.version}")
    except (ValueError, OSError) as e:
        return f"error: {e}"
    return 0


if __name__ == "__main__":
    sys.exit(main())
