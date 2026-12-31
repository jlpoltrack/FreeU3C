"""For test_web_flash3c.mjs: tools/pad_flash.py and the emulated bootloader of the Python tests, with made-up files instead of 8BitDo's.

  web3c_bridge.py pins             the constants that web/flash3c.js must share, as JSON
  web3c_bridge.py read OFFSET LENGTH     the frames that pad_read.py sends for it, as JSON
  web3c_bridge.py files DIR        makes stock.dat, image.bin and full.bin in DIR, and prints the replacements for the pins
  web3c_bridge.py dry DIR ARG...   what pad_flash.py prints without --write
  web3c_bridge.py serve DIR        answers lines on stdin: the frames that pad_flash.py sends to the emulated bootloader, and how it ends; or that
                                   bootloader itself, frame by frame. FAULT: at the Nth frame, or none
"""
import contextlib, hashlib, io, json, random, struct, sys, tempfile
from pathlib import Path
from unittest import mock
ROOT = Path(__file__).resolve().parent.parent
sys.path[:0] = [str(ROOT / "tools"), str(ROOT / "tests")]
import pad_flash as pf
import pad_read as pr
import radio_blob
import usb_log
import test_second_session as session

IMAGE, ANSWERS = "ultimate3c", {True: "80NF ULTIMATE3C", False: "80NF"}
FULL = pf.COMPLETE                                          # "full" in ARG: this image, in full.bin


def microcode():
    """Shaped like the real one, with nothing of it."""
    records = b"".join(struct.pack("<HHH", 0x55AA, 8, 0x4F00 + 8 * i) + bytes([i] * 8) for i in range(9))
    ucode = bytes(radio_blob.SIZE - 6 - len(records))
    return struct.pack("<HHH", 0x0200, 0x55AA, len(ucode)) + ucode + records


def noise(seed, size):
    return pf.fw_info.APP_ENTRY + random.Random(seed).randbytes(size - 4).replace(b"\xAA\x55", b"\0\0")


def make_files(folder):
    app = bytearray(noise(3, session.SIZE))
    blob = microcode()
    app[session.BLOB_AT:session.BLOB_AT + len(blob)] = blob
    header = struct.pack("<IIII", pf.VERSION, 0x01018000, len(app), pr.PID_3C_BT).ljust(28, b"\0")
    (folder / "stock.dat").write_bytes(header + pf.encipher(bytes(app)))
    (folder / "image.bin").write_bytes(noise(4, 9001))      # not a multiple of 4: its last word is mixed with v1.00's
    (folder / "full.bin").write_bytes(noise(5, 6002).ljust(pf.MICROCODE_AT, b"\xFF") + microcode())


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def pins():
    return {"stock": pr.STOCK_FILES["1.00"], "stock101": pr.STOCK_FILES["1.01"], "ours": pf.OURS, "microcode": radio_blob.SHA256,
            "microcodeSize": radio_blob.SIZE, "places": {v: a - pf.fw_info.APP_BASE for a, v in radio_blob.PLACES.items()},
            "entry": list(pf.fw_info.APP_ENTRY), "oursEnd": pf.OURS_END, "steady": pf.STEADY, "erase": pf.ERASE_TIMEOUT, "write": pf.WRITE_TIMEOUT,
            "install": pf.INSTALL_TIMEOUT, "settle": pf.SETTLE, "crc": pr.CRC_TIMEOUT, "tries": pf.TRIES, "size": pr.OFFSETS.stop}


def new_pins(folder):
    return {"stock": sha(folder / "stock.dat"), "image": sha(folder / "image.bin"), "full": sha(folder / "full.bin"), "microcode": hashlib.sha256(microcode()).hexdigest()[:16]}


@contextlib.contextmanager
def patched(folder):
    """Only the pins, the waiting times and the log's place. The real checks run. The times leave room for a busy computer."""
    new = new_pins(folder)
    with tempfile.TemporaryDirectory() as logs, contextlib.ExitStack() as stack:
        for obj, name, value in ((pf, "OURS", {IMAGE: new["image"], FULL: new["full"]}), (pr, "STOCK_FILES", {"1.00": new["stock"]}), (radio_blob, "SHA256", new["microcode"]),
                                 (usb_log, "LOGS", Path(logs)), (pf, "ERASE_TIMEOUT", .2), (pf, "WRITE_TIMEOUT", .2), (pf, "INSTALL_TIMEOUT", .2),
                                 (pf, "SETTLE", 0), (pf, "STEADY", 0), (pr.Pad.block_crc, "__defaults__", (.2,)),
                                 (pr.Pad.version_replies, "__defaults__", (.2,)), (pr.Pad.identify, "__defaults__", (.2, False))):
            stack.enter_context(mock.patch.object(obj, name, value))
        yield


def arguments(folder, args):
    if "full" in args:
        return ["--image", FULL, str(folder / "full.bin"), *(a for a in args if a != "full")]
    image = ["--image", IMAGE, str(folder / "image.bin")] if "ours" in args else []
    return [*image, *(a for a in args if a != "ours"), str(folder / "stock.dat")]


def boot(folder, fault, at, image):
    stock = pf.decipher((folder / "stock.dat").read_bytes()[28:])
    ours = (folder / "image.bin").read_bytes()
    b = session.Boot(stock)
    b.stage[:] = b"\xFF" * len(b.stage)                    # as on the owner's pad before the first write
    b.want = ours + stock[len(ours):] if image else stock
    b.fault = lambda n, _: fault if n == int(at) else None
    return b


def run(folder, fault, at, *args):
    b, out = boot(folder, fault, at, "ours" in args), io.StringIO()
    with patched(folder), contextlib.redirect_stdout(out):
        code = pf.main(["--write", *arguments(folder, args)], b, lambda _: ANSWERS["ours" in args])
    return {"code": code, "frames": [f.hex() for f in b.sent], "installed": b.app == b.want}


def serve(folder):
    """One JSON line for each line on stdin: "run FAULT N ARG..."; "pad FAULT N [ours]" for a new pad in boot mode; and then for that pad
    a frame in hex, "reconnect" or "state"."""
    b = None
    for line in sys.stdin:
        what, *args = line.split()
        if what == "run":
            print(json.dumps(run(folder, *args)), flush=True)
            continue
        ok = True
        if what == "pad":
            b = boot(folder, args[0], args[1], "ours" in args)
        elif what == "reconnect":                           # plugged in again, the fault gone; flash stays
            b.connect()
            b.fault = lambda n, f: None
        elif what != "state":
            try:
                b.write(bytes.fromhex(what))
            except OSError:
                ok = False
        print(json.dumps({"ok": ok, "gone": b.gone, "replies": [bytes(r).hex() for r in b.queue], "installed": b.app == b.want}), flush=True)
        b.queue.clear()


def read_frames(at, length):
    """What pad_read.py sends to read from the 3C."""
    sent = []

    class Device:
        def write(self, b):
            sent.append(bytes(b))
            return len(b)

        def read(self, n, timeout=0):
            _, _, cmd, _, size, _, _, address = struct.unpack_from("<BBHHHHII", sent[-1])
            return list(struct.pack("<BBHHHHII", 2, 5, 0, cmd, size, 0, size, address).ljust(64, b"\0"))
    pr.Pad(Device()).read_flash(at, length, space=pr.OFFSETS)
    return [f.hex() for f in sent]


def main(what, *args):
    if what == "read":
        print(json.dumps(read_frames(*map(int, args))))
        return
    folder = Path(args[0]) if args else None
    if what == "pins":
        print(json.dumps(pins()))
    elif what == "files":
        make_files(folder)
        print(json.dumps(new_pins(folder)))
    elif what == "dry":
        with patched(folder):
            sys.exit(pf.main(arguments(folder, args[1:])))
    elif what == "serve":
        serve(folder)


if __name__ == "__main__":
    main(*sys.argv[1:])
