"""docs/second-session.md from end to end, parts B and C: the real tools and images, a simulated bootloader with the real cipher and size, and
the installed bytes running in the emulated pad. Part A is test_hang_test.py. It proves the tools, not our notes on the hardware."""
import contextlib, hashlib, io, random, struct, sys, tempfile, unittest
from pathlib import Path
from unittest import mock
sys.path.insert(0, str(Path(__file__).resolve().parent))
import test_pad_flash as fake
import pad_flash as pf
import pad_read as pr
import pad_watch as pw
import radio_blob
import usb_log
try:
    import pad_emu
    IMAGES = {n: pad_emu.BUILD / f"{n}.bin" for n in ("bringup", "stages", "console", "trial", "storetest", "ultimate3c", "ultimate3c-stub")} if pad_emu.image() else None
except ImportError:
    IMAGES = None
YICHIP = pf.cryptdo8.CIPHERS["yichip"]
YICHIP.keystream = fake.remembered(YICHIP.keystream, None)
pf.encipher, pf.decipher = fake.remembered(pf.encipher, 64), fake.remembered(pf.decipher, 64)
SIZE, BLOB_AT = 0x1D000, 0x01030BBC - 0x01018000


def stock():
    """As big as v1.00, with a stand-in for the microcode where v1.00 has it."""
    app = bytearray(random.Random(3).randbytes(SIZE).replace(b"\xAA\x55", b"\0\0"))
    app[:4] = pf.fw_info.APP_ENTRY
    blob = radio_blob.stub()
    app[BLOB_AT:BLOB_AT + len(blob)] = blob
    return bytes(app)


def report(app):
    """For the stand-in. The real one ran over the real v1.00 by hand."""
    if app.find(radio_blob.stub()) != BLOB_AT:
        raise ValueError("no radio microcode found")
    return "found at 0x01030bbc, as in v1.00"


def encrypt(at, data):
    """Only this part: the cipher starts afresh every 512 bytes."""
    first, words = at // 4, struct.unpack(f"<{len(data) // 4}I", data)
    plain, out = [0] * first + list(words), [0] * first
    for i in range(first, len(plain)):
        out.append(pf.cryptdo8.encrypt_word(plain, out, i, YICHIP))
    return struct.pack(f"<{len(words)}I", *out[first:])


def decrypt(at, data):
    first, words = at // 4, struct.unpack(f"<{len(data) // 4}I", data)
    code = [0] * first + list(words)
    return struct.pack(f"<{len(words)}I", *(pf.cryptdo8.decrypt_word(code, i, YICHIP) for i in range(first, len(code))))


encrypt, decrypt = fake.remembered(encrypt, 4096), fake.remembered(decrypt, 4096)


class Boot(fake.Boot):
    """The bootloader as we understand it: staging survives, RESET copies it. copy_stops: power is lost after so many bytes of the copy."""
    def __init__(self, app):
        super().__init__(False)
        self.app, self.stage, self.copy_stops = bytearray(app), bytearray(app), None
        self.work = self.stage

    def encrypt(self, at, data): return encrypt(at, data)
    def decrypt(self, at, data): return decrypt(at, data)

    def run(self, cmd, data, crc, total, addr):
        before = bytes(self.app)
        got = super().run(cmd, data, crc, total, addr)
        if cmd == pf.CMD_RESET and self.copy_stops is not None:
            self.app[:] = self.app[:self.copy_stops] + before[self.copy_stops:]
        return got


class Hid:
    """The emulated pad's USB as hidapi shows it."""
    def __init__(self, pad):
        self.pad, self.closed = pad, False
        device, _ = pad.enumerate()
        self.ids = struct.unpack_from("<HH", device, 8)

    def enumerate(self, vid, pid):
        ok = vid == self.ids[0] and pid in (0, self.ids[1])
        return [{"path": b"x", "vendor_id": self.ids[0], "product_id": self.ids[1], "product_string": "x"}] if ok else []

    def device(self): return self
    def open_path(self, _): pass
    def close(self): self.closed = True

    def send_feature_report(self, data):
        self.pad.control(0x21, 9, 0x0300 | data[0], 0, len(data), bytes(data))
        self.pad.tick(5)
        return len(data)

    def get_feature_report(self, i, n):
        self.pad.tick(40)
        return list(self.pad.control(0xA1, 1, 0x0300 | i, 0, n))


@unittest.skipUnless(IMAGES, "needs unicorn and the build/m0 build")
class T(unittest.TestCase):
    def setUp(self):
        t = tempfile.TemporaryDirectory()
        self.addCleanup(t.cleanup)
        self.stock, count = stock(), iter(range(10**6))
        sha = {n: hashlib.sha256(p.read_bytes()).hexdigest() for n, p in IMAGES.items()}
        for obj, name, value in ((usb_log, "LOGS", Path(t.name)), (usb_log.time, "strftime", lambda f: f"{f[:5]}-{next(count)}.log"),
                                 (pf, "OURS", sha), (radio_blob, "report", report),
                                 (pr, "load_stock", lambda files: {"1.00": pf.encipher(self.stock)}),
                                 (pf, "ERASE_TIMEOUT", .001), (pf, "WRITE_TIMEOUT", .001), (pf, "INSTALL_TIMEOUT", .001), (pf, "SETTLE", 0), (pf, "STEADY", 0),
                                 (pr.Pad.block_crc, "__defaults__", (.001,)), (pr.Pad.version_replies, "__defaults__", (.001,)),
                                 (pr.Pad.identify, "__defaults__", (.001, False))):
            p = mock.patch.object(obj, name, value)
            p.start()
            self.addCleanup(p.stop)

    def composite(self, name):
        ours = IMAGES[name].read_bytes()
        return ours + self.stock[len(ours):]

    def flash(self, boot, name=None, *argv, answer=None):
        """One run of pad_flash.py. Returns its result, what it printed, and the blocks it erased."""
        boot.connect()
        boot.want = self.composite(name) if name else self.stock
        out = io.StringIO()
        image = ["--image", name, str(IMAGES[name])] if name else []
        with contextlib.redirect_stdout(out):
            code = pf.main(["--write", *image, *argv], boot, lambda _: answer or ("80NF " + name.upper() if name else "80NF"))
        return code, out.getvalue(), sum(f[2] == 4 and f[1] == 5 for f in boot.sent)

    def back(self, boot):
        code, _, _ = self.flash(boot)
        self.assertEqual((code, bytes(boot.app)), (0, self.stock))

    def start(self, boot, name, *held, **kw):
        """Starts what the pad has installed."""
        self.assertEqual(bytes(boot.app), self.composite(name))
        return pad_emu.Pad(set(held), name, usb=True, stock_app=bytes(boot.app), **kw)

    def test_the_whole_session(self):
        boot = Boot(self.stock)
        code, out, erased = self.flash(boot, "bringup")                             # B1
        blocks = -(-IMAGES["bringup"].stat().st_size // 4096)
        self.assertEqual((code, erased), (0, blocks), out)
        self.assertIn("radio microcode found at 0x01030bbc, as in v1.00", out)
        self.assertIn("start with bringup", out)
        self.run_bringup(boot)                                                      # B2 to B10
        code, _, erased = self.flash(boot)
        self.assertEqual((code, erased, bytes(boot.app)), (0, blocks, self.stock))         # B11
        code, _, _ = self.flash(boot, "stages")                                     # D2
        self.assertEqual(code, 0)
        p = self.start(boot, "stages", "B")
        p.go(p.sym["soc_sleep"])
        p.tick(5)
        hid = Hid(p)
        self.assertEqual((hid.ids, p.pins[7]), ((0x1209, 1), 0x3E))
        with self.assertRaisesRegex(pad_emu.Reset, "bootloader"):
            self.watch(hid, "boot")
        self.back(boot)
        code, _, erased = self.flash(boot, "trial")                                 # C1
        self.assertEqual((code, erased), (0, -(-IMAGES["trial"].stat().st_size // 4096)))
        self.run_trial(boot)                                                        # C2 to C5
        self.back(boot)                                                             # C8

    def test_the_complete_image(self):
        """Without v1.00, over any state of staging: ours, then blank flash. It runs, and v1.00 can come back."""
        file = IMAGES["ultimate3c-stub"]
        ours = file.read_bytes()
        want = ours.ljust(SIZE, b"\xFF")
        pins = {**pf.OURS, pf.COMPLETE: hashlib.sha256(ours).hexdigest()}
        del pins["ultimate3c-stub"]

        def run(boot, *argv, answer="80NF ULTIMATE3C-FULL"):
            boot.connect()
            boot.want, out = want, io.StringIO()
            with contextlib.redirect_stdout(out):
                return pf.main(["--write", *argv], boot, lambda _: answer), out.getvalue()
        filled = sum(any(b != 0xFF for b in want[i:i + 4096]) for i in range(0, SIZE, 4096))
        no_file = mock.Mock(side_effect=AssertionError("asked for v1.00"))
        with mock.patch.object(pf, "OURS", pins), mock.patch.object(radio_blob, "find", lambda app: app.index(radio_blob.stub())):
            for staged, erased in ((self.stock, 29), (b"\xFF" * SIZE, filled), (self.composite("ultimate3c"), 29)):
                boot = Boot(self.stock)
                boot.stage[:] = staged
                with mock.patch.object(pr, "load_stock", no_file):
                    code, out = run(boot, "--image", pf.COMPLETE, str(file))
                self.assertEqual(code, 0, out)
                self.assertTrue(bytes(boot.app) == want)
                self.assertEqual(sum(f[2] == 4 and f[1] == 5 for f in boot.sent), erased)
                p = pad_emu.Pad({"B"}, "ultimate3c-stub", usb=True, stock_app=bytes(boot.app))
                p.go(p.sym["soc_sleep"])
                self.assertGreater(len(p.ucode), 3)
            self.back(boot)
            for argv, why in ((("ultimate3c", str(file)), "is ultimate3c-full, not ultimate3c"), ((pf.COMPLETE, str(IMAGES["ultimate3c"])), "is ultimate3c, not ultimate3c-full"),
                              ((pf.COMPLETE, str(file), "stock.dat"), "goes without 8BitDo's file")):
                code, _ = run(boot, "--image", *argv)
                self.assertIn(why, str(code))
                self.assertEqual(boot.sent, [])

    def run_bringup(self, boot):
        def run(*held, ms=1100, **kw):
            p = self.start(boot, "bringup", *held, **kw)
            p.go(pad_emu.STOP, 3000000)
            for _ in range(ms):
                p.irq(0x16)
                p.go(pad_emu.STOP, 4000)
            p.go(pad_emu.STOP, 3000000)
            self.assertEqual(p.pins[7], 0x3E)                                       # unplugging switches it off
            return p
        self.assertGreater(run().kicks, 100)
        for held, kw in ((("L", "R"), {}), (("HOME",), {}), ((), {"reset_cause": 2})):
            with self.assertRaisesRegex(pad_emu.Reset, "bootloader"):
                run(*held, **kw)
        for button in ("A", "B"):
            p = run(button)
            kicks = p.kicks
            for _ in range(20):
                p.irq(0x16)
                p.go(pad_emu.STOP, 4000)
            self.assertEqual(p.kicks, kicks)
        p = run("X")                                                                # with the microcode that came along with v1.00
        self.assertTrue(p.led("LINK") and p.led("FUNCTION"))
        self.assertTrue(radio_blob.stub()[6:].startswith(p.ucode))

    def watch(self, hid, *argv):
        out = io.StringIO()
        now = [0.0]

        def clock():
            now[0] += .05
            return now[0]
        with contextlib.redirect_stdout(out), mock.patch.object(pw.time, "monotonic", clock), mock.patch.object(pw.time, "sleep", lambda _: None):
            code = pw.main(list(argv), hid)
        return code, out.getvalue()

    def run_trial(self, boot):
        p = self.start(boot, "trial", "B")
        p.go(p.sym["soc_sleep"])
        p.held = {"A"}
        p.i2c.regs[0x17] = 0x10                                                     # gravity: all zeros would count as no sample
        p.tick(700)
        hid = Hid(p)
        self.assertEqual(hid.ids, (0x1209, 1))
        code, out = self.watch(hid, "usb", "2")
        self.assertIn("1209:0001 'x' OUR FIRMWARE, generic mode", out)
        code, out = self.watch(hid, "live", "6")
        self.assertEqual((code, hid.closed), (0, True), out)
        for text in ("buttons seen: A\n", "not seen: B X Y L", "lowest [2816, 2816, 2816, 2816]", "BMI160", "mV"):
            self.assertIn(text, out)
        with self.assertRaisesRegex(pad_emu.Reset, "bootloader"):
            self.watch(hid, "boot")
        self.assertEqual((p.flash, p.erased), ({}, []))                             # trial wrote nothing
        for held, ids in ((("X",), (0x2DC8, 0x310B)), (("Y",), (0x057E, 0x2009)), (("A",), (0x054C, 0x05C4))):
            q = self.start(boot, "trial", *held)
            q.go(q.sym["soc_sleep"])
            q.tick(5)
            self.assertEqual(Hid(q).ids, ids)

    def test_every_flash_step_can_fail(self):
        """Whatever goes wrong while ours is written, the v1.00 run brings v1.00 back."""
        good = Boot(self.stock)
        self.flash(good, "bringup")
        last = len(good.sent)
        for kind in ("lost", "nothing", "status", "unplug", "unplug_after"):
            for n in (1, 2, 3, 31, 32, 33, 34, 80, 122, 123, 124, 140, last - 1, last):
                with self.subTest(kind=kind, n=n):
                    boot = Boot(self.stock)
                    boot.fault = lambda i, f: kind if i == n else None
                    code, _, _ = self.flash(boot, "bringup")
                    self.assertIn(bytes(boot.app), (self.stock, self.composite("bringup")))
                    if code == 0 and n < last:
                        self.assertEqual(bytes(boot.app), self.composite("bringup"))
                    boot.fault = lambda i, f: None
                    self.back(boot)

    def test_power_lost_during_the_copy(self):
        for name in IMAGES:
            for stop in (0, 100, 4096, 20000, SIZE - 1):
                boot = Boot(self.stock)
                boot.copy_stops = stop
                self.flash(boot, name)
                boot.copy_stops = None
                self.back(boot)                                                     # if L + R still gives boot mode

    def test_refusals(self):
        boot = Boot(self.stock)
        other = pad_emu.BUILD / "boot_test.bin"
        for argv, text in ((["--image", "bringup", str(other)], "is not bringup"), (["--image", "trial", str(IMAGES["bringup"])], ", not trial"),
                           (["--image", "boot_test", str(other)], "--image is for"), (["--image", "bringup", str(IMAGES["bringup"]), "--no-checksums"], "not with"),
                           (["--image", "bringup", "/nowhere"], "No such file")):
            for write in (["--write"], []):
                with contextlib.redirect_stdout(io.StringIO()):
                    self.assertIn(text, pf.main(write + argv, boot, lambda _: "80NF BRINGUP"))
        self.assertEqual(boot.sent, [])
        code, _, erased = self.flash(boot, "bringup", answer="80NF")
        self.assertIn("not confirmed", code)
        self.assertEqual(erased, 0)
        self.stock = self.stock.replace(radio_blob.stub(), bytes(len(radio_blob.stub())))
        with contextlib.redirect_stdout(io.StringIO()):
            self.assertIn("no radio microcode", pf.main(["--image", "bringup", str(IMAGES["bringup"])], boot))
        with mock.patch.object(pf, "OURS", {"bringup": "", "trial": ""}):
            self.assertIn("is not bringup", pf.main(["--image", "bringup", str(IMAGES["bringup"])], boot))

    def test_dry_run_is_what_is_sent(self):
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            self.assertEqual(pf.main(["--image", "bringup", str(IMAGES["bringup"])], None), 0)
        boot = Boot(self.stock)
        self.flash(boot, "bringup")
        shown = {line[22:] for line in out.getvalue().splitlines()}
        for f in boot.sent:
            self.assertIn(f.rstrip(b"\0").hex(" "), shown)

    def test_watching(self):
        class Two:
            asked = 0
            def enumerate(self, vid, pid):
                self.asked += 1
                ids = (0x2DC8, 0x2088) if self.asked < 20 else (0x057E, 0x2009) if self.asked > 60 else None
                return [{"path": b"x", "vendor_id": ids[0], "product_id": ids[1], "product_string": "p"}] if ids and ids[0] == vid else []
        code, out = self.watch(Two(), "usb", "5")
        self.assertEqual(code, 0)
        self.assertLess(out.index("BOOT MODE"), out.index("nothing"))
        self.assertLess(out.index("nothing"), out.index("stock firmware"))
        self.assertIn("found 0", self.watch(Two(), "live")[0])
        self.assertIn("found 0", self.watch(Two(), "boot")[0])
        names = (fake.ROOT / "src/pad_input.h").read_text().split("PAD_BUTTONS\n")[0].split("typedef enum {")[1]
        order = [w.strip().removeprefix("PAD_") for w in names.replace(" = PAD_HID_BUTTONS", "").replace("PAD_HID_BUTTONS,", "")
                 .replace("/* used by the pad itself, never sent to a host */", "").split(",") if w.strip()]
        self.assertEqual(tuple(order), pw.BUTTONS)
        for bad in (b"", bytes(61), b"\5\2" + bytes(59)):
            with self.assertRaises(pr.PadError):
                pw.decode(bad)


if __name__ == "__main__":
    unittest.main()
