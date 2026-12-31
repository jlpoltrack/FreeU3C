"""app_read against a fake pad; no hardware, hidapi or stock file needed."""
import ast, contextlib, io, struct, sys, tempfile, unittest
from pathlib import Path
from unittest import mock
ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import app_read as ar
import pad_read as pr

PAD = [3] + [0] * 11                                     # a gamepad report
DINPUT, SWITCH = (0x2DC8, 0x2089), (0x057E, 0x2009)


def address(b):
    return struct.unpack_from("<I", b, 16 if b[0] == 1 else 14)[0]


class Dev:
    def __init__(self, flash, lose=(), change=lambda n, r: r):
        self.flash, self.lose, self.change = flash, lose, change
        self.sent, self.queue, self.closed = [], [], False

    def open_path(self, path): pass
    def close(self): self.closed = True
    def read(self, n, timeout=0): return self.queue.pop(0) if self.queue else []

    def write(self, b):
        self.sent.append(bytes(b))
        n = len(self.sent)
        self.queue.append(PAD)
        if n not in self.lose:
            switch = b[0] == 1
            addr = address(b)
            data = self.flash(addr)
            r = (b"\x81\x66\xa5" if switch else b"\x02") + struct.pack("<BHHHHII", 4, 4, 11, 32, pr.crc16(data), 32, 0) + data
            self.queue.append(list(self.change(n, bytearray(r.ljust(64, b"\0")))))
        self.queue.append(PAD)
        return len(b)


class Hid:
    def __init__(self, dev, ids=(DINPUT,), bus=1):
        self.dev, self.ids, self.bus, self.opened = dev, ids, bus, 0

    def enumerate(self, vid, pid):
        return [{"path": b"%d" % i, "product_id": p, "bus_type": self.bus} for i, (v, p) in enumerate(self.ids) if v == vid]

    def device(self):
        self.opened += 1
        return self.dev


class T(unittest.TestCase):
    def setUp(self):
        t = tempfile.TemporaryDirectory()
        self.addCleanup(t.cleanup)
        self.stock = bytes((i >> 5) * 13 + i & 0xFF for i in range(0x1D000))
        meta = bytearray(b"\xFF" * 0x1000)
        struct.pack_into("<I", meta, 0x40, 100)
        struct.pack_into("<I", meta, 0x60, ar.CALIBRATION_MAGIC)
        self.image = bytes(meta) + self.stock
        for obj, name, value in ((pr, "DUMPS", Path(t.name) / "dumps"), (ar, "stock_app", lambda p: self.stock),
                                 (ar, "LISTEN", 0.01), (ar.App.__init__, "__defaults__", (0.002, 0.001))):
            p = mock.patch.object(obj, name, value)
            p.start()
            self.addCleanup(p.stop)

    def flash(self, addr):
        return self.image[addr - ar.START:][:32] if addr < ar.END else b"\xFF" * 32

    def run_main(self, hid, *argv):
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            code = ar.main(list(argv), hid)
        return code, out.getvalue()

    def test_exact_frames_and_nothing_else(self):
        dev = Dev(self.flash)
        self.assertEqual(len(ar.ADDRESSES), 0x1E000 // 32 + 2)
        for ids, head in ((DINPUT, "81"), (SWITCH, "0166aa")):
            app = ar.App(dev, ids)
            for addr in ar.ADDRESSES:
                app.send(addr)
                self.assertEqual(dev.sent[-1], (bytes.fromhex(head + "040b000000200000002000 0000") + addr.to_bytes(4, "little")).ljust(64, b"\0"))
        sent = len(dev.sent)
        for addr in (0, 0x01016FE0, 0x01035000, 0x01017010, 0x01017001, 0x0107E000, 0x010C0020, 0x20000, 0x80000000, 0xC8128, -32,
                     float(ar.APP), True, None, "0x01018000"):
            with self.assertRaises(ar.PadError):
                app.send(addr)
        with self.assertRaises(KeyError):
            ar.App(dev, (0x2DC8, 0x2088))
        app._out = b"\x81\x05"
        with self.assertRaises(ar.PadError):
            app.send(ar.APP)
        self.assertEqual(len(dev.sent), sent)

    def test_send_is_the_only_usb_output(self):
        tree = ast.parse((ROOT / "tools/app_read.py").read_text())
        inside = {n for f in ast.walk(tree) if isinstance(f, ast.FunctionDef) and f.name == "send" for n in ast.walk(f)}
        writes = [n for n in ast.walk(tree) if isinstance(n, ast.Attribute) and n.attr in ("write", "send_feature_report", "send_output_report")]
        self.assertEqual(len(writes), 1)
        self.assertIn(writes[0], inside)

    def test_check(self):
        for ids, mode in ((DINPUT, "D-input"), (SWITCH, "Switch")):
            dev = Dev(self.flash)
            code, out = self.run_main(Hid(dev, (ids,)), "check")
            self.assertEqual((code, dev.closed), (0, True))
            self.assertEqual([address(b) for b in dev.sent], [0x01017040, 0x01018000, 0x01017060, 0x010C0000, 0x01080000])
            self.assertIn(mode, out)
            self.assertIn("stick calibration: present", out)
            self.assertEqual(out.count("32 of 32 bytes are FF"), 2)

    def test_check_stops_at_once(self):
        def bad_crc(n, r):
            r[10 if r[0] == 0x81 else 8] ^= 1
            return r

        def refused(n, r):
            r[4 if r[0] == 0x81 else 2] = 5
            return r
        other = bytearray(self.image)
        other[0x40] = 101
        for dev, sent, text in ((Dev(lambda a: bytes(other[a - ar.START:][:32])), 1, "not version 1.00"), (Dev(self.flash, lose=range(1, 99)), 41, "asked 41 times"),
                                (Dev(self.flash, change=bad_crc), 1, "wrong CRC"), (Dev(self.flash, change=refused), 1, "refused"),
                                (Dev(lambda a: self.flash(a) if a < ar.APP else bytes(32)), 2, "not v1.00's")):
            for ids in (DINPUT, SWITCH):
                with self.subTest(text, ids=ids):
                    dev.sent, dev.queue = [], []
                    self.assertIn(text, self.run_main(Hid(dev, (ids,)), "check")[0])
                    self.assertEqual(len(dev.sent), sent)

    def test_reads_in_one_place(self):
        tree = ast.parse((ROOT / "tools/app_read.py").read_text())
        inside = {n for f in ast.walk(tree) if isinstance(f, ast.FunctionDef) and f.name == "_read" for n in ast.walk(f)}
        reads = [n for n in ast.walk(tree) if isinstance(n, ast.Attribute) and n.attr == "read"]
        self.assertEqual(len(reads), 1)
        self.assertIn(reads[0], inside)

    def test_first_byte_zero(self):
        """The owner's pad: the first packet after a request starts with 00, the answer or the gamepad report that replaced it."""
        def zero(n, r):
            r[0] = 0
            return r if n % 3 == 0 else bytearray(bytes.fromhex("00 38 70 00 00 00 97 18 6d")).ljust(64, b"\0")
        code, out = self.run_main(Hid(Dev(self.flash, change=zero), (SWITCH,)), "check")
        self.assertEqual(code, 0)
        self.assertIn("whole reply: 00 66 a5 04 04 00 0b", out)

        def but(at, value):
            def f(n, r):
                r[0], r[at] = 0, value
                return r
            return f
        for change, text in ((but(4, 5), "refused"), (but(4, 6), "unexpected"), (but(8, 31), "unexpected"), (but(12, 1), "unexpected"),
                             (but(16, 1), "unexpected"), (but(10, 0x5A), "wrong CRC"), (but(30, 9), "wrong CRC"), (but(2, 1), "no answer")):
            self.assertIn(text, self.run_main(Hid(Dev(self.flash, change=change), (SWITCH,)), "check")[0])
        self.assertIn("no answer", self.run_main(Hid(Dev(self.flash, change=but(5, 0))), "check")[0])      # D-input: 00 is not accepted

    def test_log_of_strange_reports(self):
        class Odd(Dev):                                  # never answers; one odd report at once, one within the last second
            asked = 0

            def write(self, b):
                self.asked = ar.time.monotonic()
                self.queue.append([0x21, len(self.sent)])
                return super().write(b)

            def read(self, n, timeout=0):
                if len(self.sent) == 41 and self.asked and ar.time.monotonic() > self.asked + 0.006:
                    self.asked = 0
                    return [0x81, 0x99]
                return super().read(n, timeout)
        dev = Odd(self.flash, lose=range(1, 99))
        dev.queue.append([0x3F, 7])
        code, out = self.run_main(Hid(dev, (SWITCH,)), "check")
        self.assertIn("asked 41 times", code)
        self.assertIn("before the first request: 3f 07", out)
        self.assertEqual(out.count("ms after a request: 21 "), 41)
        self.assertIn("ms after a request: 81 99", out)
        self.assertIn("reports by ID: 03: 82, 21: 41, 3f: 1, 81: 1", out)

    def test_answer_in_the_other_form_is_not_used(self):
        dev = Dev(self.flash, change=lambda n, r: b"\x02" + r[3:] + bytes(2))
        code, out = self.run_main(Hid(dev, (SWITCH,)), "check")
        self.assertIn("in D-input form at 0x01017040, not used: 02 04", code)
        self.assertEqual(len(dev.sent), 1)
        self.assertIn("ms after a request: 02 04", out)

    def test_backup(self):
        dev = Dev(self.flash, lose=(5, 6, 900))
        code, out = self.run_main(Hid(dev, (SWITCH,)), "backup", "a.bin")
        self.assertEqual(code, 0)
        self.assertEqual((pr.DUMPS / "a.bin").read_bytes(), self.image)
        self.assertRegex(out, r"asked again ([3-9]|[1-9]\d) times")          # a busy computer adds some
        self.assertIn("byte for byte", out)
        hid = Hid(dev)
        self.assertIn("already exists", self.run_main(hid, "backup", "a.bin")[0])
        self.assertEqual(hid.opened, 0)

    def test_backup_reports_differences(self):
        def once(n, r):                                  # one block of the first read is wrong, with a good CRC
            if n == 100:
                r[18] ^= 1
                struct.pack_into("<H", r, 8, pr.crc16(r[18:50]))
            return r
        code, _ = self.run_main(Hid(Dev(self.flash, change=once)), "backup", "b.bin")
        self.assertIn("NO reliable backup", code)
        self.image = self.image[:0x5000] + b"\x55" + self.image[0x5001:]
        code, out = self.run_main(Hid(Dev(self.flash)), "backup", "c.bin")
        self.assertEqual(code, 0)
        self.assertIn("DIFFERS from v1.00 in 1 blocks of 32: 0x0101c000", out)
        self.assertIn("asked 41 times", self.run_main(Hid(Dev(self.flash, lose=range(3, 99))), "backup", "d.bin")[0])
        self.assertFalse((pr.DUMPS / "d.bin").exists())

    def test_answers_that_come_late(self):
        """Every answer may be lost, or come only after the next request, when it could pass for that one's."""
        class Late(Dev):
            late, seed = None, 1

            def write(self, b):
                n = super().write(b)
                self.seed = self.seed * 1103515245 + 12345 & 0x7FFFFFFF
                if (self.seed >> 16) % 5 < 2:                           # two of five: keep the answer back
                    self.late, self.queue[1:2] = self.queue[1], []
                    self.due = ar.time.monotonic() + 0.0025             # after the timeout, within the settle time
                return n

            def read(self, n, timeout=0):
                if self.late and ar.time.monotonic() >= self.due:
                    late, self.late = self.late, None
                    return late
                return super().read(n, timeout)
        with mock.patch.object(ar.App.__init__, "__defaults__", (0.002, 0.004)):
            app = ar.App(Late(self.flash), SWITCH)
            for addr in range(ar.APP, ar.APP + 300 * 32, 32):
                self.assertEqual(app.patient_block(addr, 40), self.flash(addr))
        self.assertGreater(app.repeats, 50)

    def test_only_the_right_device(self):
        for hid in (Hid(None, ()), Hid(None, ((0x2DC8, 0x2088),)), Hid(None, (DINPUT, DINPUT)), Hid(None, (SWITCH, DINPUT)),
                    Hid(None, (SWITCH, SWITCH)), Hid(None, ((0x057E, 0x2069),)), Hid(None, bus=2), Hid(None, (SWITCH,), bus=2)):
            self.assertIn("error", self.run_main(hid, "check")[0])
            self.assertEqual(hid.opened, 0)


if __name__ == "__main__":
    unittest.main()
