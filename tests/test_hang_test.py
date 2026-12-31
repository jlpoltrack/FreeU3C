"""hang_test against a fake pad on a fake libusb, on a clock that costs no time; no hardware needed."""
import ast, contextlib, io, os, sys, tempfile, unittest
from pathlib import Path
from unittest import mock
sys.path.insert(0, str(Path(__file__).resolve().parent))
import test_app_read as base
import test_usb_direct as tu
import app_read as ar
import hang_test as ht
import usb_direct as ud
import usb_log

APP, BOOT = (0x057E, 0x2009), (0x2DC8, 0x2088)
HANG = bytes.fromhex("0166aa001b") + bytes(59)


class Pad(tu.Usb):
    """Reports every 8 ms until it hangs, leaves USB `reset` s later and comes back after another 2 s as `back`."""
    def __init__(self, flash, reset=5.6, back=(APP,), reports=True, obeys=True):
        super().__init__(base.Dev(flash))
        self.reset, self.back, self.reports, self.obeys = reset, list(back), reports, obeys
        self.hung, self.next, self.held, self.frames = None, 0, False, []

    def gone(self):
        return self.hung is not None and self.reset is not None and tu.Clock.now > self.hung + self.reset

    def __enter__(self): return self
    def __exit__(self, *_): pass

    def getDeviceList(self, skip_on_error):
        if self.gone():
            self.ids = self.back if tu.Clock.now > self.hung + self.reset + 2 else []
        return super().getDeviceList(skip_on_error)

    def interruptWrite(self, end, frame, timeout):
        self.frames.append(bytes(frame))
        if bytes(frame) == HANG:
            self.log.append(("write", end))
            if self.obeys:
                self.hung = tu.Clock.now
            return len(frame)
        return super().interruptWrite(end, frame, timeout)

    def handleEventsTimeout(self, tv):
        tu.Clock.now += min(tv, .004)
        for t in [t for t in self.waiting if t.cancelled]:
            t.done(3, b"")
        if self.gone():
            for t in list(self.waiting):
                t.done(5, b"")
        elif self.hung is None and self.waiting:
            if self.dev.queue:
                self.waiting[0].done(0, bytes(self.dev.read(64)))
            elif self.reports and tu.Clock.now >= self.next:
                self.next = tu.Clock.now + .008
                self.waiting[0].done(0, bytes([0x30] + [0] * 63))


class T(tu.T):
    def setUp(self):
        super().setUp()
        tu.Clock.now = 0
        t = tempfile.TemporaryDirectory()
        self.addCleanup(t.cleanup)
        self.logs = Path(t.name)
        for obj, name, value in ((usb_log, "LOGS", self.logs), (ht, "time", tu.Clock()), (ar, "time", tu.Clock()),
                                 (ar.App.__init__, "__defaults__", (ar.TIMEOUT, ar.SETTLE))):
            p = mock.patch.object(obj, name, value)
            p.start()
            self.addCleanup(p.stop)

    def run_tool(self, pad, *argv, answer="HANG"):
        self.uid = 0
        for f in self.logs.glob("*"):
            f.unlink()
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            code = ht.main(list(argv), pad, answer if callable(answer) else lambda _: answer)
        return code, out.getvalue()

    def check_frames(self, pad, hangs):
        """Whatever happened: only reads we know, then at most one hang command, last."""
        self.assertEqual(pad.frames.count(HANG), hangs)
        if hangs:
            self.assertEqual(pad.frames[-1], HANG)
        for f in pad.frames[:len(pad.frames) - hangs]:
            self.assertEqual(f[:16], bytes.fromhex("0166aa040b00000020000000 20000000"))
            self.assertIn(base.address(f), {ar.VERSION_AT, ar.APP, *ht.HANG_CODE})
        self.assertEqual(pad.log[-4:], self.GIVEN_BACK)

    def test_watchdog_works(self):
        pad = Pad(self.flash)
        code, out = self.run_tool(pad, "--send")
        self.assertEqual(code, 0, out)
        for text in ("PASSED: the watchdog resets a hung app", "frozen: the last report", "the pad left USB", "on USB: nothing", "on USB: 057e:2009"):
            self.assertIn(text, out)
        self.assertNotIn("HOLD L + R", out)
        self.check_frames(pad, 1)
        self.assertIn("> 01 66 aa 00 1b", next(self.logs.glob("*")).read_text())

    def test_boot_mode(self):
        pad = Pad(self.flash, back=(BOOT,))
        code, out = self.run_tool(pad, "--send", "--boot")
        self.assertEqual(code, 0)
        self.assertLess(out.index("HOLD L + R NOW"), out.index("the pad left USB"))
        self.assertIn("PASSED: a hung app can be recovered", out)
        code, out = self.run_tool(Pad(self.flash), "--send", "--boot")
        self.assertIn("boot mode did not come up", out)
        self.assertNotIn("PASSED", out)
        self.assertIn("UNEXPECTED", self.run_tool(Pad(self.flash, back=(BOOT,)), "--send")[1])

    def test_failures_after_the_command(self):
        for pad, text in ((Pad(self.flash, reset=None), "PROBABLY FROZEN"), (Pad(self.flash, back=()), "did not come back"),
                          (Pad(self.flash, obeys=False), "no effect")):
            code, out = self.run_tool(pad, "--send")
            self.assertIn(text, code)
            self.assertNotIn("PASSED", out)
            self.check_frames(pad, 1)

    def test_stops_before_the_command(self):
        def other(at):
            return lambda a: bytes(32) if a == at else self.flash(a)
        silent = Pad(self.flash, reports=False)
        for pad, answer, text in ((Pad(other(ar.VERSION_AT)), "HANG", "not version 1.00"), (Pad(other(ar.APP)), "HANG", "not v1.00's"),
                                  (Pad(other(ht.HANG_CODE[0])), "HANG", "the code for this command"), (Pad(other(ht.HANG_CODE[1])), "HANG", "the code for this command"),
                                  (silent, "HANG", "the watchdog may be off"), (Pad(self.flash), "hang", "not confirmed")):
            code, _ = self.run_tool(pad, "--send", answer=answer)
            self.assertIn(text, code)
            self.check_frames(pad, 0)

        def interrupt(_):
            raise KeyboardInterrupt
        pad = Pad(self.flash)
        self.assertIn("nothing sent", self.run_tool(pad, "--send", answer=interrupt)[0])
        self.check_frames(pad, 0)
        pad = Pad(self.flash)

        def fall_silent(_):
            pad.reports = False
            return "HANG"
        self.assertIn("the watchdog may be off", self.run_tool(pad, "--send", answer=fall_silent)[0])
        self.check_frames(pad, 0)

    def test_dry_run_and_single_send(self):
        for argv in ((), ("--boot",)):
            pad = Pad(self.flash)
            code, out = self.run_tool(pad, *argv)
            self.assertEqual((code, pad.log, list(self.logs.glob("*"))), (0, [], []))
            self.assertIn("01 66 aa 00 1b, then zeros", out)
        test = ht.Test(base.Dev(self.flash), print)
        test.sent_at = 0
        with self.assertRaisesRegex(ar.PadError, "twice"):
            test.send()
        tree = ast.parse((base.ROOT / "tools/hang_test.py").read_text())
        self.assertEqual([ast.unparse(n) for n in ast.walk(tree) if isinstance(n, ast.Call) and ast.unparse(n.func).endswith(".write")],
                         ["self._dev.write(HANG)"])
        self.assertEqual(ht.HANG, HANG)
        names = {a.name for n in ast.walk(tree) if isinstance(n, ast.Import) for a in n.names}
        self.assertNotIn("pad_flash", names)


for name in [n for n in dir(tu.T) if n.startswith("test_") and n not in T.__dict__]:
    setattr(T, name, None)                   # only the helpers of the other tests

if __name__ == "__main__":
    unittest.main()
