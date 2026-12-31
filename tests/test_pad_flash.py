"""pad_flash against a simulated bootloader; no hardware, hidapi or stock file needed."""
import ast, contextlib, functools, io, struct, sys, tempfile, unittest
from pathlib import Path
from unittest import mock
ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import pad_flash as pf
import pad_read as pr
import usb_log

SIZE = 2 * pr.BLOCK
KEY = bytes((i * 31 + (i >> 8) * 7 + 5) & 0xFF for i in range(SIZE))       # stands for the .dat cipher
OLD, NEW = bytes(i * 3 & 0xFF for i in range(SIZE)), bytes((i * 5 + (i >> 9)) & 0xFF for i in range(SIZE))


def remembered(function, size):
    """The same bytes go through the same cipher and checksum hundreds of times: each result is worked out once per process."""
    known = functools.lru_cache(size)(function)
    return lambda *args: known(*(bytes(a) if isinstance(a, bytearray) else a for a in args))


def cipher(data, at=0):
    return bytes(a ^ b for a, b in zip(data, KEY[at:]))


cipher, pr.crc16 = remembered(cipher, 4096), remembered(pr.crc16, 1 << 16)


APP = cipher(NEW)


class Boot:
    """Collects 512 bytes and then programs them, like the stock app's own WRITE. Programming only clears bits.
    direct: works on the app itself. masked: C3 always answers as if flash were blank. fault(n, frame) may return lost, nothing, status, unplug or unplug_after for the nth write."""
    def __init__(self, direct, pid=pr.PID_3C_BT, version=100, masked=False):
        self.direct, self.pid, self.version, self.masked = direct, pid, version, masked
        self.want = NEW
        self.app, self.stage = bytearray(OLD), bytearray(b"\xFF" * SIZE)
        self.work = self.app if direct else self.stage
        self.fault = lambda n, f: None
        self.connect()

    def encrypt(self, at, data): return cipher(data, at)
    def decrypt(self, at, data): return cipher(data, at)

    def connect(self):
        self.page, self.buf, self.gone, self.queue, self.sent, self.pending = None, bytearray(1024), False, [], [], False

    def enumerate(self, vid, pid): return [{"path": b"x", "product_id": 0x2088}]
    def device(self): return self
    def open_path(self, path): pass
    def close(self): pass

    def read(self, n, timeout=0):
        if self.gone:
            raise OSError("read error")
        return self.queue.pop(0) if self.queue else []

    def write(self, b):
        if self.gone:
            raise OSError("write error")
        self.sent.append(bytes(b))
        fault = self.fault(len(self.sent), b)
        if fault == "unplug":
            self.gone = True
            raise OSError("unplugged")
        if fault == "nothing":
            return len(b)
        cmd, _, length, crc, total, addr = struct.unpack_from("<HHHHII", b, 2)
        data = bytes(b[18:18 + length])
        status, answer = (1, b"") if fault == "status" else self.run(cmd, data, crc, total, addr)
        if fault == "unplug_after":
            self.gone = True
        if fault != "lost":
            r = struct.pack("<BBHHHHII", 2, 5, status, cmd, len(answer), pr.crc16(answer), len(answer), addr) + answer
            self.queue.append(list(r.ljust(64, b"\0")))
        return len(b)

    def run(self, cmd, data, crc, total, addr):
        if cmd == pr.CMD_IDENTIFY:
            return 0, struct.pack("<I", self.pid)
        if cmd == pr.CMD_VERSION:
            return 0, struct.pack("<HHI", self.pid, 100, self.version)
        if data and crc != pr.crc16(data):
            return 1, b""
        if cmd == pr.CMD_CRC:
            at, n, _ = struct.unpack("<III", data)
            return 0, struct.pack("<H", pr.crc16(self.encrypt(at, b"\xFF" * n if self.masked else bytes(self.work[at:at + n]))))
        if cmd == pf.CMD_ERASE:
            assert total == pr.BLOCK and addr % pr.BLOCK == 0 and addr < len(self.app)
            self.work[addr:addr + pr.BLOCK] = b"\xFF" * pr.BLOCK
        elif cmd == pf.CMD_WRITE:
            assert total == len(self.app) and addr + len(data) <= len(self.app)
            self.program(addr, data)
        elif cmd == pf.CMD_INSTALL:
            assert struct.unpack("<IIII", data) == (len(self.app), 100, 0x20240306, 0x2089)
            assert self.work == self.want, "installed an incomplete image"
            self.pending = True
        elif cmd == pf.CMD_RESET:
            if self.pending:
                self.app[:] = self.work
            self.gone = True
        else:
            raise AssertionError(cmd)
        return 0, b""

    def program(self, at, data):
        if self.page is None or not self.page <= at < self.page + 512:
            self.page = at & ~511
            self.buf[at - self.page:at - self.page + len(data)] = data
            return
        end = at - self.page + len(data)
        self.buf[at - self.page:end] = data
        if end >= 512:
            plain = self.decrypt(self.page, bytes(self.buf[:512]))
            for i, v in enumerate(plain):
                self.work[self.page + i] &= v
            self.page += 512
            self.buf[:end - 512] = self.buf[512:end]


class T(unittest.TestCase):
    def setUp(self):
        t = tempfile.TemporaryDirectory()
        self.addCleanup(t.cleanup)
        self.logs = Path(t.name) / "analysis"
        count = iter(range(10**9))                           # many runs within one second
        for obj, name, value in ((usb_log, "LOGS", self.logs), (usb_log.time, "strftime", lambda f: f"{f[:5]}-{next(count)}.log"), (pf, "ERASE_TIMEOUT", .001), (pf, "WRITE_TIMEOUT", .001), (pf, "INSTALL_TIMEOUT", .001), (pf, "SETTLE", 0), (pf, "STEADY", 0),
                                 (pf, "blank", lambda size: cipher(b"\xFF" * size)),
                                 (pr, "load_stock", lambda files: {"1.00": APP}),
                                 (pr.Pad.block_crc, "__defaults__", (.001,)), (pr.Pad.version_replies, "__defaults__", (.001,)),
                                 (pr.Pad.identify, "__defaults__", (.001, False))):
            p = mock.patch.object(obj, name, value)
            p.start()
            self.addCleanup(p.stop)

    def run_main(self, boot, *argv, answer="80NF"):
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            code = pf.main(["--write", *argv], boot, lambda text: answer)
        return code, out.getvalue()

    def commands(self, boot):
        return [struct.unpack_from("<H", f, 2)[0] for f in boot.sent]

    def test_the_updaters_frames(self):
        """As decoded from 8BitDo's Windows app V1.40, for the real size."""
        app = bytes(0x1D000)
        for f, want in ((pf.erase_frame(0x1000), "81 05 04 00 00 00 00 00 00 00 00 10 00 00 00 10 00 00"),
                        (pf.install_frame(app), "81 05 c4 00 00 00 10 00 00 bd 10 00 00 00 00 00 00 00 00 d0 01 00 64 00 00 00 06 03 24 20 89 20 00 00"),
                        (pf.frame(pf.CMD_RESET), "81 05 07")):
            self.assertEqual(f, bytes.fromhex(want).ljust(64, b"\0"))
        w = pf.write_frames(app, 0x1C000)
        self.assertEqual(len(w), 90)
        self.assertEqual(struct.unpack_from("<BBHHHHII", w[89]), (0x81, 5, 3, 0, 2, pr.crc16(bytes(2)), 0x1D000, 0x1CFFE))
        dev = mock.Mock(**{"write.return_value": 64})
        pad = pr.Pad(dev)
        pad.pid = pr.PID_3C_BT
        pad.send(pr.CMD_CRC, 0x1000, pr.BLOCK)
        self.assertEqual(dev.write.call_args[0][0], pf.crc_frame(0x1000))

    def test_good_run(self):
        for direct in (False, True):
            boot = Boot(direct)
            code, out = self.run_main(boot)
            self.assertEqual((code, bytes(boot.app)), (0, NEW))
            self.assertIn("all 2 blocks have the right checksum", out)
            block = [4] + [3] * 90 + [0xC3]
            self.assertEqual(self.commands(boot), [8, 0xC0] + [0xC3] * 2 + block * 2 + [0xC3] * 2 + [0xC4, 7])
            self.assertIn("2 of 2 blocks to write", out)
            boot.connect()                                   # a second time nothing is erased
            code, out = self.run_main(boot)
            self.assertEqual(code, 0)
            self.assertIn("0 of 2 blocks to write, 2 already right", out)
            self.assertEqual(self.commands(boot), [8, 0xC0] + [0xC3] * 4 + [0xC4, 7])

    def test_dry_run_shows_exactly_what_would_be_sent(self):
        for extra, answer in (([], "80NF"), (["--stage-only"], "80NF"), (["--no-checksums"], "80NF RECOVERY")):
            boot, out = Boot(False), io.StringIO()
            self.run_main(boot, *extra, answer=answer)
            with contextlib.redirect_stdout(out):
                self.assertEqual(pf.main(extra, mock.Mock(side_effect=AssertionError)), 0)
            shown = [bytes.fromhex(line[22:]).ljust(64, b"\0") for line in out.getvalue().splitlines()[1:]]
            self.assertEqual(shown, boot.sent)

    def test_boot_mode_that_goes_away(self):
        """Boot mode reached by a jump can restart: then nothing is sent."""
        boot = Boot(False)
        with mock.patch.object(pf, "STEADY", .05), mock.patch.object(boot, "read", side_effect=OSError("gone")):
            self.assertIn("gone", str(self.run_main(boot)[0]))
        self.assertEqual(boot.sent, [])

    def test_restart_needs_no_file(self):
        """It asks which pad it is, and only a 3C gets the reset."""
        boot, out = Boot(False), io.StringIO()
        with contextlib.redirect_stdout(out):
            with mock.patch.object(pr, "STOCK", Path("/nowhere")):
                self.assertEqual(pf.main(["--restart"], boot), 0)
            self.assertEqual((boot.sent, bytes(boot.app), boot.gone), ([pf.frame(pr.CMD_IDENTIFY), pf.frame(pf.CMD_RESET)], OLD, True))
            for extra in (["--write"], ["V1.00.dat"]):
                self.assertIn("goes alone", pf.main(["--restart", *extra], None))
            other = Boot(False, pid=0x600F)
            self.assertIn("refusing to go on", pf.main(["--restart"], other))
            self.assertEqual(other.sent, [pf.frame(pr.CMD_IDENTIFY)])

    def test_stage_only(self):
        boot = Boot(False)
        code, _ = self.run_main(boot, "--stage-only")
        self.assertEqual((code, bytes(boot.app), bytes(boot.stage)), (0, OLD, NEW))
        self.assertFalse({0xC4, 7} & set(self.commands(boot)))
        f = pf.Flasher(boot, APP, True)
        for bad in (pf.install_frame(APP), pf.frame(pf.CMD_RESET)):
            with self.assertRaises(pr.PadError):
                f.send(bad)

    def test_only_frames_of_this_update(self):
        boot = Boot(False)
        f = pf.Flasher(boot, APP, False)
        for bad in (pf.erase_frame(SIZE), pf.erase_frame(0x01018000), pf.erase_frame(1), pf.frame(pf.CMD_ERASE, 0x2000, 0), pf.frame(6),
                    pf.frame(pf.CMD_WRITE, SIZE, 0, bytes(46)), pf.frame(pf.CMD_WRITE, SIZE, 0x01018000, APP[:46]), b""):
            with self.assertRaises(pr.PadError):
                f.send(bad)
        self.assertEqual(boot.sent, [])
        for app in (b"", bytes(100), bytes(0x1E000)):
            with self.assertRaises(pr.PadError):
                pf.Flasher(boot, app, False)
        tree = ast.parse((ROOT / "tools/pad_flash.py").read_text())
        inside = {n for g in ast.walk(tree) if isinstance(g, ast.FunctionDef) and g.name == "send" for n in ast.walk(g)}
        writes = [n for n in ast.walk(tree) if isinstance(n, ast.Attribute) and n.attr == "write" and ast.unparse(n) != "a.write"]
        self.assertEqual(sorted((ast.unparse(w), w in inside) for w in writes), [("self._dev.write", True)])

    def test_log(self):
        """Every frame and reply, also those before an unplug. The only other place that passes frames on is Logged.write in usb_log.py."""
        boot = Boot(False)
        boot.fault = lambda n, f: "unplug_after" if n == 50 else None
        self.run_main(boot)
        [path] = self.logs.iterdir()
        self.assertEqual(path.stat().st_mode & 0o777, 0o600)
        lines = [line.split(maxsplit=2) for line in path.read_text().splitlines()]
        self.assertEqual([bytes.fromhex(x) for _, k, x in lines if k == ">"], boot.sent)
        self.assertEqual(sum(k == "<" for _, k, _ in lines), 49)
        self.assertEqual(lines[-1][1], "!")

    def test_refuses_before_touching_flash(self):
        for boot, answer, text in ((Boot(False, pid=0x600F), "80NF", "not 0x2089"), (Boot(False, version=101), "80NF", "not report version 1.00"),
                                   (Boot(False, version=0xFFFFFFFF), "80NF", "not report version 1.00"), (Boot(False), "yes", "not confirmed")):
            code, _ = self.run_main(boot, answer=answer)
            self.assertIn(text, code)
            self.assertIn("Nothing was erased", code)
            self.assertLessEqual(set(self.commands(boot)), {8, 0xC0, 0xC3})
        self.assertEqual(self.run_main(Boot(False, version=0xFFFFFFFF), "--any-version")[0], 0)

    def test_a_block_that_stays_wrong_stops_everything(self):
        for direct in (False, True):
            boot = Boot(direct)
            write = boot.program
            boot.program = lambda at, data: write(at, bytes(len(data)))
            code, _ = self.run_main(boot)
            self.assertIn("stopped at offset 0x00000: checksum after writing", code)
            self.assertIn("may not start", code)
            erased = [struct.unpack_from("<I", f, 14)[0] for f in boot.sent if f[2] == 4]
            self.assertEqual(erased, [0, 0, 0])
            self.assertFalse({0xC4, 7} & set(self.commands(boot)))

    def test_masked_checksums(self):
        """Boot mode may hide flash: then C3 says blank after a good write. One erase, a clear message, and the recovery run."""
        for direct in (False, True):
            boot = Boot(direct, masked=True)
            code, _ = self.run_main(boot, "--stage-only")
            blank = pr.crc16(cipher(b"\xFF" * pr.BLOCK))
            self.assertIn(f"checksum after writing {blank:#06x}, expected {pr.crc16(APP[:pr.BLOCK]):#06x}, blank would be {blank:#06x}", code)
            self.assertIn("Probably boot mode hides", code)
            self.assertEqual(self.commands(boot).count(4), 1)
            self.assertEqual(boot.work[:pr.BLOCK], NEW[:pr.BLOCK])
            boot.connect()
            code, _ = self.run_main(boot, "--no-checksums", answer="80NF")
            self.assertIn("not confirmed", code)
            self.assertEqual(self.commands(boot), [8, 0xC0])
            boot.connect()
            code, out = self.run_main(boot, "--no-checksums", answer="80NF RECOVERY")
            self.assertEqual((code, bytes(boot.app)), (0, NEW))
            self.assertIn("not checked", out)
            self.assertEqual(self.commands(boot), [8, 0xC0] + ([4] + [3] * 90) * 2 + [0xC4, 7])
        with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
            pf.main(["--no-checksums", "--stage-only"])

    def test_recovery_with_faults(self):
        for direct in (False, True):
            for kind in ("lost", "nothing", "status", "unplug", "unplug_after"):
                for n in (3, 4, 5, 15, 48, 93, 94, 95, 184):
                    with self.subTest(direct=direct, kind=kind, n=n):
                        boot = Boot(direct, masked=True)
                        boot.fault = lambda i, f: kind if i == n else None
                        code, _ = self.run_main(boot, "--no-checksums", answer="80NF RECOVERY")
                        self.assertEqual(code == 0, "unplug" not in kind)
                        if code:
                            self.assertNotIn(0xC4, self.commands(boot))
                            boot.connect()
                            boot.fault = lambda i, f: None
                            self.assertEqual(self.run_main(boot, "--no-checksums", answer="80NF RECOVERY")[0], 0)
                        self.assertEqual(boot.app, NEW)
        boot = Boot(True, masked=True)                       # a write that always fails: three erases of one block, no install
        boot.fault = lambda i, f: "status" if f[2] == 3 else None
        self.assertIn("stopped at offset 0x00000", self.run_main(boot, "--no-checksums", answer="80NF RECOVERY")[0])
        self.assertEqual(self.commands(boot), [8, 0xC0] + [4, 3] * 3)

    def test_one_fault_at_every_step(self):
        """The first run ends well or stops with the right advice. After it, a second run always completes the app."""
        good = Boot(False)
        self.run_main(good)
        last = len(good.sent)
        points = sorted({*range(1, 20), *range(20, last - 100, 9), *range(92, 102), *range(last - 6, last + 1)})
        for direct in (False, True):
            for kind in ("lost", "nothing", "status", "unplug", "unplug_after"):
                for n in points:
                    with self.subTest(direct=direct, kind=kind, n=n):
                        boot = Boot(direct)
                        boot.fault = lambda i, f: kind if i == n else None
                        code, _ = self.run_main(boot)
                        sent = self.commands(boot)
                        self.assertLessEqual(sent.count(0xC4), 1)
                        if code:
                            at_install = sent[-1] == 0xC4
                            self.assertEqual("install command was sent" in code, at_install)
                            self.assertEqual("Nothing was erased" in code, 4 not in sent)
                        if kind in ("lost", "nothing", "status") and 3 < n < last - 1:
                            self.assertEqual(code, 0)
                        if code == 0 and n < last:
                            self.assertEqual(boot.app, NEW)
                        boot.connect()
                        boot.fault = lambda i, f: None
                        self.assertEqual(self.run_main(boot)[0], 0)
                        self.assertEqual(boot.app, NEW)


if __name__ == "__main__":
    unittest.main()
