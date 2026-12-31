"""pad_read against a fake HID device; no hardware or hidapi needed."""
import ast, contextlib, hashlib, io, struct, sys, tempfile, unittest
from pathlib import Path
from unittest import mock
ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import pad_read as pr


class FakeDev:
    """Answers like the known bootloader; records everything written."""
    def __init__(self, pid=pr.PID_3C_BT, silent=False, drop=0, status=0, accept=lambda b: True, head=0):
        self.pid, self.silent, self.drop, self.status, self.accept = pid, silent, drop, status, accept
        self.head = head
        self.sent, self.queue, self.closed = [], [], False

    def open_path(self, path): self.path = path
    def close(self): self.closed = True
    def read(self, n, timeout=0): return self.queue.pop(0) if self.queue else []

    def write(self, b):
        self.sent.append(bytes(b))
        f = b[1:] if len(b) == 65 or b[0] == pr.OUT_3C else b
        cmd, (length, _, _, addr) = struct.unpack_from("<H", f, 1)[0], struct.unpack_from("<HHII", f, 5)
        if self.drop:
            self.drop -= 1
        elif not self.silent and self.accept(bytes(b)):
            r = bytearray(64)
            r[:2] = self.head, 5
            struct.pack_into("<HHH", r, 2, self.status, cmd, length)
            struct.pack_into("<I", r, 14, addr)
            data = (struct.pack("<I", self.pid) if cmd == pr.CMD_IDENTIFY
                    else bytes((addr + i) & 0xFF for i in range(length)))
            r[18:18 + len(data)] = data
            struct.pack_into("<H", r, 8, pr.crc16(data))
            self.queue += [[9] * 64, list(r)]      # an unrelated report first
        return len(b)


class CrcDev(FakeDev):
    """A 3C with an encrypted app that answers C3 for `answers` blocks."""
    def __init__(self, app, answers=29, bad_status=0, good=0, **kw):          # good: answers before bad_status
        super().__init__(head=2, accept=lambda b: b[0] == pr.OUT_3C, **kw)
        self.app, self.answers, self.bad_status, self.good = app, answers, bad_status, good

    def write(self, b):
        if struct.unpack_from("<H", b, 2)[0] != pr.CMD_CRC:
            return super().write(b)
        self.sent.append(bytes(b))
        if self.answers:
            self.answers -= 1
            at, length, _ = struct.unpack_from("<III", b, 18)
            status = 0 if self.good > 0 else self.bad_status
            self.good -= 1
            r = struct.pack("<BBHHHHII", 2, 5, status, pr.CMD_CRC, 2, 0, 2, 0)
            self.queue.append(list((r + struct.pack("<H", pr.crc16(self.app[at:at + length]))).ljust(64, b"\0")))
        return len(b)


class VersionDev(FakeDev):
    """Answers C0 with exactly `reply`."""
    def __init__(self, reply=None, **kw):
        super().__init__(head=2, accept=lambda b: b[0] == pr.OUT_3C, **kw)
        self.reply = reply

    def write(self, b):
        if struct.unpack_from("<H", b, 2)[0] != pr.CMD_VERSION:
            return super().write(b)
        self.sent.append(bytes(b))
        if self.reply:
            self.queue.append(list(self.reply))
        return len(b)


class FakeHid:
    def __init__(self, dev, pids=(0x2088,)):
        self.dev, self.pids, self.opened = dev, pids, 0

    def enumerate(self, vid, pid):
        assert vid == 0x2DC8
        return [dict(path=str(p).encode(), product_id=p, usage=u) for p in self.pids for u in (1, 2)]

    def device(self):
        self.opened += 1
        return self.dev


class T(unittest.TestCase):
    def setUp(self):
        t = tempfile.TemporaryDirectory()
        self.addCleanup(t.cleanup)
        self.tmp = t.name
        old = bytes(i * 7 >> 3 & 0xFF for i in range(0x1D000))              # the two differ from block 3 on
        self.apps = {"1.00": old, "1.01": old[:0x3000] + bytes(b ^ 0x5A for b in old[0x3000:])}
        for v, app in self.apps.items():
            (Path(t.name) / f"{v}.dat").write_bytes(bytes(28) + app)
        p = mock.patch.object(pr, "DUMPS", Path(t.name) / "dumps")
        p.start()
        self.addCleanup(p.stop)

    def run_main(self, hid, *argv):
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            return pr.main(list(argv), hid), out.getvalue()

    def test_only_read_and_identify_can_be_sent(self):
        dev = FakeDev()
        pad = pr.Pad(dev)
        self.assertEqual(pr.ALLOWED, {5, 8, 0xC3, 0xC0})                    # C3, C0: see their guard tests
        for cmd in [c for c in range(0x10000) if c not in (5, 8, 0xC3, 0xC0)] + [-1, "5", None, 0x10005]:
            with self.assertRaises(pr.PadError):
                pad.send(cmd)
        self.assertEqual(dev.sent, [])

    def test_crc_frames(self):
        dev = CrcDev(self.apps["1.00"])
        pad = pr.Pad(dev)
        pad.identify(only_3c=True)
        self.assertEqual(list(pr.CRC_PAYLOADS), [n * 0x1000 for n in range(29)])
        for at in pr.CRC_PAYLOADS:
            self.assertEqual(pad.block_crc(at), pr.crc16(self.apps["1.00"][at:at + 0x1000]))
            data = at.to_bytes(4, "little") + bytes.fromhex("00100000 00100000")
            self.assertEqual(dev.sent[-1], (bytes.fromhex("81 05 c300 0000 0c00") + pr.crc16(data).to_bytes(2, "little")
                                            + bytes.fromhex("0c000000 00000000") + data).ljust(64, b"\0"))
        self.assertEqual(dev.sent[1][:30].hex(), "8105c30000000c00" + "7406" + "0c00000000000000" + "000000000010000000100000")
        self.assertEqual(len(dev.sent), 1 + 29)

    def test_crc_against_long_division(self):
        for data in (b"", b"123456789", pr.CRC_PAYLOADS[0], pr.CRC_PAYLOADS[0x1C000], bytes(range(256))):
            bits = "".join(f"{b:08b}"[::-1] for b in data) + "0" * 16
            n = int(bits, 2) ^ 0xFFFF << len(bits) - 16                     # start value FFFF, bits in sending order
            for i in range(len(bits) - 1, 15, -1):
                n ^= (0x18005 << i - 16) if n >> i & 1 else 0
            self.assertEqual(pr.crc16(data), int(f"{n:016b}"[::-1], 2))

    def test_crc_guard(self):
        dev = CrcDev(self.apps["1.00"])
        pad = pr.Pad(dev)
        with self.assertRaisesRegex(pr.PadError, "not identified"):
            pad.send(pr.CMD_CRC, 0, 0x1000)
        pad.identify(only_3c=True)
        sent = len(dev.sent)
        for at, length in ((1, 0x1000), (0x800, 0x1000), (0x1D000, 0x1000), (0x01018000, 0x1000), (-0x1000, 0x1000), (0, 0),
                           (0, 0xFFF), (0, 0x2000), (0.0, 0x1000), (False, 0x1000), (None, 0x1000), ("0", 0x1000)):
            with self.assertRaises(pr.PadError):
                pad.send(pr.CMD_CRC, at, length)
        pad.way = ("Micro", None)
        with self.assertRaisesRegex(pr.PadError, "not identified"):
            pad.send(pr.CMD_CRC, 0, 0x1000)
        self.assertEqual(len(dev.sent), sent)

    def run_crc(self, dev, files=None, *options, **kw):
        names = [str(Path(self.tmp) / f"{v}.dat") for v in self.apps] if files is None else files
        sha = {v: hashlib.sha256(bytes(28) + app).hexdigest() for v, app in self.apps.items()}
        with mock.patch.object(pr, "STOCK_FILES", sha), mock.patch.object(pr.Pad.block_crc, "__defaults__", (0.01,)):
            return self.run_main(FakeHid(dev, **kw), "crc", *options, *names)

    def test_crc_tells_the_version(self):
        for version, other in (("1.00", "1.01"), ("1.01", "1.00")):
            dev = CrcDev(self.apps[version])
            code, out = self.run_crc(dev)
            self.assertEqual((code, len(dev.sent)), (0, 30))
            self.assertIn(f"v{version}: 29 match = the whole app", out)
            self.assertIn(f"v{other}: 3 match\n", out)
            self.assertIn("neither: none", out)
            self.assertEqual([struct.unpack_from("<I", b, 18)[0] for b in dev.sent[1:5]], [0x3000, 0, 0x1000, 0x2000])
            self.assertEqual(out.count("whole reply"), 1)

    def test_crc_goes_on_after_an_odd_block(self):
        app = bytearray(self.apps["1.01"])
        app[0x7000] ^= 1
        code, out = self.run_crc(CrcDev(app))
        self.assertEqual((code, out.count("whole reply")), (0, 2))
        self.assertIn("NEITHER VERSION", out)
        self.assertIn("v1.01: 28 match\n", out)
        self.assertIn("neither: 0x7000", out)

    def test_crc_stops(self):
        app = self.apps["1.00"]
        for dev, sent, text in ((CrcDev(bytes(len(app))), 2, "fits neither"), (CrcDev(app, bad_status=1), 2, "status 0x0001"),
                                (CrcDev(app, answers=0), 2, "after 0 of 29 blocks.*no reply"), (CrcDev(app, answers=4), 6, "after 4 of 29.*no reply"),
                                (CrcDev(app, pid=0x600F), 1, "expected 0x2089"), (FakeDev(accept=lambda b: b[0] != pr.OUT_3C), 3, "none of the known")):
            with self.subTest(text=text), mock.patch.object(pr.Pad.identify, "__defaults__", (0.01, False)):
                self.assertRegex(self.run_crc(dev)[0], f"(?s){text}")
                self.assertEqual(len(dev.sent), sent)                       # nothing is repeated

    def test_crc_all_goes_on_after_the_first_block(self):
        app = self.apps["1.00"]
        shared = bytes(0x1000) + app[0x1000:0x2000] + bytes(len(app) - 0x2000)          # as if only 0x1000 were known
        dev = CrcDev(shared)
        code, out = self.run_crc(dev, None, "--all")
        self.assertEqual((code, len(dev.sent), out.count("whole reply"), out.count("NEITHER VERSION")), (0, 30, 1, 28))
        self.assertEqual(sorted(b[18:30] for b in dev.sent[1:]), sorted(pr.CRC_PAYLOADS.values()))
        self.assertIn("offset 0x01000  CRC " + f"{pr.crc16(shared[0x1000:0x2000]):#06x}  v1.00 and v1.01\n", out)
        self.assertIn("v1.00: 1 match\n", out)
        for dev, sent, text in ((CrcDev(shared, answers=0), 2, "after 0 of 29.*no reply"), (CrcDev(shared, answers=5), 7, "after 5 of 29.*no reply"),
                                (CrcDev(shared, bad_status=3), 2, "after 0 of 29.*status 0x0003"),
                                (CrcDev(shared, good=4, bad_status=3), 6, "after 4 of 29.*status 0x0003"), (CrcDev(shared, pid=0x600F), 1, "expected")):
            code, out = self.run_crc(dev, None, "--all")
            self.assertRegex(code, f"(?s){text}")
            self.assertEqual((len(dev.sent), out.count("  CRC ")), (sent, max(0, sent - 2)))      # the answers so far were printed

    def test_version_guard(self):
        dev = VersionDev()
        with self.assertRaisesRegex(pr.PadError, "not identified"):
            pr.Pad(dev).send(pr.CMD_VERSION)
        for sub in (0, 0x5B):
            pad = pr.Pad(dev, read_sub=sub)
            pad.identify(only_3c=True)
            with self.assertRaisesRegex(pr.PadError, "subcommand"):
                pad.send(pr.CMD_VERSION)
        pad = pr.Pad(dev)
        pad.identify(only_3c=True)
        for args in ((1, 0), (0, 1), (0x01017040, 4), (0, 0x1000), (None, 0), ("0", 0)):
            with self.assertRaisesRegex(pr.PadError, "refusing"):
                pad.send(pr.CMD_VERSION, *args)
        pad.way = ("Micro", None)
        with self.assertRaisesRegex(pr.PadError, "not identified"):
            pad.send(pr.CMD_VERSION)
        self.assertTrue(all(b[2:4] == b"\x08\0" for b in dev.sent))         # nothing but IDENTIFY went out

    def test_version(self):
        good = "02 05 0000 c000 0800 0000 08000000 00000000 8920 0000"
        for reply, code, texts in ((good + "64000000", 0, ("version: 1.00, beta 0", "length field 8")), (good + "65000200", 0, ("version: 1.01, beta 2",)),
                                   (good + "ffffffff", 0, ("none stored",)), (good.replace("8920", "6620") + "66000000", 0, ("1.02", "WARNING")),
                                   (good.replace("0800", "0400", 1) + "64000000", 0, ("1.00", "length field 4")),
                                   (good.replace("0800", "2c00", 1) + "64000000", 0, ("1.00", "length field 44")),
                                   (good.replace("0000", "0300", 1) + "64000000", "error: pad returned status 0x0003", ()),
                                   ("07 01 02", "error: no reply fits the version request", ()), (None, "error: no answer to the version request", ())):
            dev = VersionDev(reply and bytes.fromhex(reply).ljust(64, b"\0"))
            with self.subTest(reply=reply), mock.patch.object(pr.Pad.version_replies, "__defaults__", (0.01,)):
                got, out = self.run_main(FakeHid(dev), "version")
                self.assertEqual((got, len(dev.sent)), (code, 2))
                self.assertEqual(dev.sent[1], bytes.fromhex("8105c000").ljust(64, b"\0"))
                for t in texts + (() if reply is None else (f"whole reply: {dev.reply.hex(' ')}",)):
                    self.assertIn(t, out)
        dev = VersionDev(pid=0x600F)
        self.assertIn("expected 0x2089", self.run_main(FakeHid(dev), "version")[0])
        self.assertEqual(len(dev.sent), 1)

    def test_crc_checks_the_files_first(self):
        dev = CrcDev(self.apps["1.00"])
        one, two = (str(Path(self.tmp) / f"{v}.dat") for v in self.apps)
        for files, text in (((two, one), "is not 8BitDo's v1.00"), ((one,), "both files"), ((one, one + "x"), "No such file")):
            hid = FakeHid(dev)
            self.assertIn(text, self.run_crc(dev, files)[0])
        self.assertEqual((dev.sent, hid.opened), ([], 0))

    def test_send_is_the_only_usb_output(self):
        tree = ast.parse((ROOT / "tools/pad_read.py").read_text())
        inside = {n for f in ast.walk(tree) if isinstance(f, ast.FunctionDef) and f.name == "send" for n in ast.walk(f)}
        for n in ast.walk(tree):
            if isinstance(n, ast.Attribute) and n not in inside:
                self.assertNotIn("feature", n.attr)
                self.assertNotIn("output_report", n.attr)
                if n.attr == "write":              # the dump file's f.write only
                    self.assertEqual(ast.unparse(n), "f.write")

    def test_default_lists_and_sends_nothing(self):
        hid = FakeHid(FakeDev(), (0x2089, 0x2088))
        code, out = self.run_main(hid)
        self.assertEqual((code, hid.opened, len(out.splitlines())), (0, 0, 2))

    def test_identify_frame(self):
        dev = FakeDev(accept=lambda b: b[0] != pr.OUT_3C)
        self.assertEqual(pr.Pad(dev, "linux").identify(timeout=0.01), 0x2089)
        self.assertEqual(pr.Pad(dev, "darwin").identify(timeout=0.01), 0x2089)
        first, second = [b for b in dev.sent if b[0] != pr.OUT_3C]
        self.assertEqual(first, b"\0" + second)
        self.assertEqual(second, bytes.fromhex("050800000004000000" "04000000" "00000000").ljust(64, b"\0"))

    def test_3c_frames(self):
        for platform in ("darwin", "linux", "win32"):
            dev = FakeDev(accept=lambda b: b[0] == pr.OUT_3C, head=2)
            pad = pr.Pad(dev, platform)
            self.assertEqual(pad.identify(), 0x2089)
            self.assertEqual(pad.way_name(), "Ultimate 3C layout, report ID 0x81")
            self.assertEqual(pad.last_reply[:8], bytes.fromhex("0205 0000 0800 0000"))
            self.assertEqual(pad.read_flash(0x01018000, 0x21), bytes(range(0x21)))
            self.assertEqual(dev.sent, [bytes.fromhex(f).ljust(64, b"\0") for f in (
                "81 05 0800 0000 0000 0000 00000000 00000000",
                "81 05 0500 0000 2000 0000 20000000 00800101",
                "81 05 0500 0000 0100 0000 01000000 20800101")])

    def test_subcommand_is_0_or_5b(self):
        for sub, want in ((None, 0), (0, 0), (0x5B, 0x5B)):
            dev = FakeDev()
            pr.Pad(dev, "darwin", read_sub=sub).read_flash(0x01018000, 32)
            self.assertEqual(dev.sent, [bytes.fromhex(f"81 05 0500 {want:02x}00 2000 0000 20000000 00800101").ljust(64, b"\0")])
        for sub in (1, 0x5A, 0x15B, -1, "0"):
            with self.assertRaises(pr.PadError):
                pr.Pad(FakeDev(), read_sub=sub)
        hid = FakeHid(FakeDev())
        with self.assertRaises(SystemExit), contextlib.redirect_stderr(io.StringIO()):
            pr.main(["peek", "--addr", "0x01018000", "--sub", "4"], hid)
        self.assertEqual(hid.opened, 0)

    def test_no_subcommand_for_a_3c(self):
        dev = FakeDev()
        code, _ = self.run_main(FakeHid(dev), "peek", "--addr", "0x01017040", "--sub", "0x5b")
        self.assertIn("refusing --sub for a 3C", code)
        self.assertEqual(len(dev.sent), 1)                                  # only the question which pad it is

    def test_offsets_and_addresses_cannot_be_mixed_up(self):
        dev = FakeDev(head=2)
        code, out = self.run_main(FakeHid(dev), "peek", "--offset", "0x1040")
        self.assertEqual((code, len(dev.sent)), (0, 2))
        self.assertEqual(dev.sent[1], bytes.fromhex("81 05 0500 0000 2000 0000 20000000 40100000").ljust(64, b"\0"))
        self.assertIn("offset 0x1040 into the app: 32 bytes", out)
        _, out = self.run_main(FakeHid(FakeDev()), "peek", "--addr", "0x01018000")
        self.assertIn("absolute address 0x01018000: 32 bytes", out)
        for args in (("--offset", "0x01018000"), ("--offset", "0x1d000"), ("--offset", "0x1cff0"), ("--offset", "-1"),
                     ("--addr", "0"), ("--addr", "0x1040")):
            hid = FakeHid(FakeDev())
            self.assertIn("range must be inside", self.run_main(hid, "peek", *args)[0])
            self.assertEqual(hid.opened, 0)
        for args in ((), ("--offset", "0", "--addr", "0x01018000"), ("--off", "0"), ("0x1040",)):
            for cmd in (("peek",), ("read", "a")):
                with self.assertRaises(SystemExit), contextlib.redirect_stderr(io.StringIO()):
                    pr.main([*cmd, *args], hid)
        self.assertEqual(hid.opened, 0)
        for space in (range(0, 1 << 32), range(0, 0x20000)):
            with self.assertRaises(pr.PadError):
                pr.Pad(FakeDev()).read_flash(0, 32, space=space)

    def test_read_by_offset_takes_the_whole_app(self):
        dev = FakeDev()
        code, out = self.run_main(FakeHid(dev), "read", "o.bin", "--offset", "0")
        self.assertEqual((code, (pr.DUMPS / "o.bin").stat().st_size, len(dev.sent)), (0, 0x1D000, 1 + 0x1D000 // 32))
        self.assertIn("bytes from offset 0x0 into the app", out)

    def test_peek_shows_and_saves_nothing(self):
        self.assertEqual(pr.crc16(b"123456789"), 0x4B37)
        dev = FakeDev(head=2)
        code, out = self.run_main(FakeHid(dev), "peek", "--addr", "0x01017040")
        self.assertEqual((code, len(dev.sent)), (0, 2))                     # identify and one read
        self.assertIn("40 41 42", out)
        crc = f"{pr.crc16(bytes(range(0x40, 0x60))):#06x}"
        self.assertIn(f"CRC field {crc}, CRC of these bytes {crc}", out)
        _, out = self.run_main(FakeHid(FakeDev()), "peek", "--addr", "0x0107E040")
        self.assertIn("32 bytes, 0 of them FF\n  not shown", out)
        self.assertNotIn("40 41 42", out)
        for args in (("--addr", "0x01018000", "--length", "33"), ("--offset", "0", "--length", "0")):
            self.assertIn("1 to 32", self.run_main(FakeHid(FakeDev()), "peek", *args)[0])
        self.assertIn("range", self.run_main(FakeHid(FakeDev()), "peek", "--addr", "0x000c8128")[0])
        self.assertFalse(pr.DUMPS.exists())

    def test_unknown_replies_are_shown_whole(self):
        dev = FakeDev(accept=lambda b: b[0] == pr.OUT_3C, head=7)
        with self.assertRaises(pr.PadError) as e:
            pr.Pad(dev, "darwin").identify(timeout=0.01)
        self.assertIn("Ultimate 3C layout, report ID 0x81", str(e.exception))
        self.assertIn(bytes.fromhex("0705 0000 0800").hex(" "), str(e.exception))
        self.assertIn("09 " * 63 + "09;", str(e.exception))

    def test_reply_to_an_early_try_is_shown(self):
        dev = FakeDev(silent=True)
        dev.queue = [[], [7, 5, 1, 2]]                                      # the first read empties the queue of late replies
        with self.assertRaisesRegex(pr.PadError, "unexpected reply 07 05 01 02; no reply"):
            pr.Pad(dev, "linux").identify(timeout=0.01)

    def test_late_reply_is_not_taken_for_the_next_layout(self):
        late = bytes.fromhex("0205 0000 0800 0000").ljust(64, b"\1")
        dev = FakeDev(accept=lambda b: b[0] != pr.OUT_3C)
        dev.queue = [late]
        self.assertEqual(pr.Pad(dev, "linux").identify(timeout=0.01), 0x2089)

    def test_other_layouts_are_tried_and_kept(self):
        micro = bytes.fromhex("05 0800 0000 0000 ffff 00000000 00000000").ljust(64, b"\0")
        for want in (micro, b"\0" + micro):
            dev = FakeDev(accept=lambda b: b == want or b[0] != pr.OUT_3C and b[-64:][1] == pr.CMD_READ)
            pad = pr.Pad(dev, "darwin")
            self.assertEqual(pad.identify(timeout=0.01), 0x2089)
            self.assertEqual(dev.sent[-1], want)
            self.assertEqual(pad.read_flash(0x01018000, 32), bytes(range(32)))
            read = bytes.fromhex("05 0500 5b00 2000 0000 20000000 00800101").ljust(64, b"\0")
            self.assertEqual(dev.sent[-1], read if len(want) == 64 else b"\0" + read)

    def test_no_layout_answers(self):
        dev = FakeDev(silent=True)
        with self.assertRaisesRegex(pr.PadError, "(?s)Ultimate 3C.*0x81.*Ultimate 2 BT.*0x05.*Micro.*unnumbered"):
            pr.Pad(dev, "darwin").identify(timeout=0.01)
        self.assertEqual({struct.unpack_from("<H", b, 2 if b[0] in (0, pr.OUT_3C) else 1)[0] for b in dev.sent}, {pr.CMD_IDENTIFY})

    def test_identify_command_does_not_read(self):
        dev = FakeDev(head=2)
        code, out = self.run_main(FakeHid(dev), "identify")
        self.assertEqual(code, 0)
        self.assertIn("whole reply: 02 05 00 00 08 00", out)
        self.assertEqual(len(dev.sent), 1)
        self.assertTrue(dev.closed)

    def test_read_saves_private_file_once(self):
        args = ("read", "a.bin", "--addr", "0x01018000", "--length", "0x47")
        code, _ = self.run_main(FakeHid(FakeDev()), *args)
        p = pr.DUMPS / "a.bin"
        self.assertEqual(code, 0)
        self.assertEqual(p.read_bytes(), bytes(range(0x47)))
        self.assertEqual(p.stat().st_mode & 0o777, 0o600)
        hid = FakeHid(FakeDev())
        self.assertIn("already exists", self.run_main(hid, *args)[0])
        self.assertEqual(hid.opened, 0)

    def test_refusals(self):
        for hid, args, text in (
            (FakeHid(FakeDev(pid=0x600F)), ("read", "a", "--offset", "0"), "expected 0x2089"),
            (FakeHid(FakeDev(), (0x2089,)), ("identify",), "found 0"),
            (FakeHid(FakeDev(), (0x2088, 0x3208)), ("identify",), "found 2"),
            (FakeHid(FakeDev()), ("read", "../a", "--offset", "0"), "plain file name"),
            (FakeHid(FakeDev()), ("read", "a", "--addr", "0x000c8010"), "range"),
            (FakeHid(FakeDev()), ("read", "a", "--addr", "0x010fffff", "--length", "2"), "range"),
            (FakeHid(FakeDev(status=3)), ("identify",), "status 0x0003")):
            with self.subTest(text=text, args=args):
                self.assertIn(text, self.run_main(hid, *args)[0])
        self.assertFalse(pr.DUMPS.exists())

    def test_retry_then_give_up(self):
        dev = FakeDev(drop=1)
        self.assertEqual(pr.Pad(dev).ask(8, length=4, timeout=0.01), struct.pack("<I", 0x2089))
        self.assertEqual(len(dev.sent), 2)
        dev = FakeDev(silent=True)
        with self.assertRaisesRegex(pr.PadError, "no reply"):
            pr.Pad(dev).ask(8, length=4, timeout=0.01)
        self.assertEqual(len(dev.sent), 3)


if __name__ == "__main__":
    unittest.main()
