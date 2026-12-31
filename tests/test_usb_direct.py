"""usb_direct and app_read --libusb against a fake libusb; no hardware, root or libusb needed."""
import ast, os, signal, sys, unittest
from pathlib import Path
from types import SimpleNamespace as NS
from unittest import mock
sys.path.insert(0, str(Path(__file__).resolve().parent))
import test_app_read as base
from test_app_read import ROOT, SWITCH, Dev, ar, pr
import usb_direct as ud


class USBError(Exception): pass
class NotFound(USBError): pass


class Clock:
    """Waiting costs no real time."""
    now = 0
    def monotonic(self): return Clock.now
    def sleep(self, s): Clock.now += s


class Usb:
    """usb1, its context, the device and its handle in one."""
    USBError, USBErrorNotFound, TRANSFER_COMPLETED = USBError, NotFound, 0

    def __init__(self, dev=None, ids=(SWITCH,), ends=((0x81, 3, 64), (0x02, 3, 64)), fail=(), config=1, interface=True):
        self.dev, self.ids, self.ends, self.fail, self.config, self.interface = dev, ids, ends, fail, config, interface
        self.log, self.waiting = [], []

    def step(self, name, *args):
        self.log.append((name, *args) if args else name)
        if name in self.fail:
            raise USBError(name)

    def USBContext(self): return self
    def close(self): self.step("close")
    def getConfiguration(self): return self.config
    def detachKernelDriver(self, n): self.step("detach")
    def claimInterface(self, n): self.step("claim")
    def releaseInterface(self, n): self.step("release")
    def attachKernelDriver(self, n): self.step("attach")
    def getTransfer(self): return Transfer(self)

    def open(self):
        self.step("open")
        return self

    def kernelDriverActive(self, n):
        if not self.interface:
            raise NotFound("none")
        return False

    def getDeviceList(self, skip_on_error):
        ends = [NS(getAddress=lambda a=a: a, getAttributes=lambda t=t: t, getMaxPacketSize=lambda m=m: m) for a, t, m in self.ends]
        setting = NS(getNumber=lambda: 0, iterEndpoints=lambda: ends)
        config = NS(iterInterfaces=lambda: [NS(iterSettings=lambda: [setting])])
        other = NS(getVendorID=lambda: 0x05AC, getProductID=lambda: 1)
        return [other] + [NS(getVendorID=lambda v=v: v, getProductID=lambda p=p: p, iterConfigurations=lambda: [config], open=self.open)
                          for v, p in self.ids]

    def interruptWrite(self, end, frame, timeout):
        self.step("write", end)
        return self.dev.write(frame)

    def handleEventsTimeout(self, tv):
        for t in [t for t in self.waiting if t.cancelled]:
            t.done(3, b"")
        if self.waiting and (r := self.dev.read(64)):
            self.waiting[0].done(0, bytes(r))
        else:
            Clock.now += tv


class Transfer:
    def __init__(self, usb): self.usb, self.cancelled = usb, False
    def setInterrupt(self, end, size, callback): self.end, self.callback = end, callback
    def isSubmitted(self): return self in self.usb.waiting
    def cancel(self): self.cancelled = True
    def getStatus(self): return self.status
    def getBuffer(self): return self.data.ljust(64, b"\xEE")
    def getActualLength(self): return len(self.data)

    def submit(self):
        assert self.end == 0x81
        self.usb.waiting.append(self)

    def done(self, status, data):
        self.usb.waiting.remove(self)
        self.status, self.data = status, data
        self.callback(self)


class T(base.T):
    def setUp(self):
        super().setUp()
        self.uid, self.uids = 0, []
        for name, value in (("geteuid", lambda: self.uid), ("seteuid", self.seteuid), ("setegid", lambda g: self.uids.append(("gid", g)))):
            p = mock.patch.object(os, name, value)
            p.start()
            self.addCleanup(p.stop)
        p = mock.patch.object(ud, "time", Clock())
        p.start()
        self.addCleanup(p.stop)
        p = mock.patch.dict(os.environ, SUDO_UID="501", SUDO_GID="20")
        p.start()
        self.addCleanup(p.stop)

    def seteuid(self, uid):
        self.uid = uid
        self.uids.append(uid)

    GIVEN_BACK = ["release", "attach", "close", "close"]

    def test_check_and_backup(self):
        usb = Usb(Dev(self.flash))
        old = signal.getsignal(signal.SIGTERM)
        code, out = self.run_main(usb, "--libusb", "check")
        self.assertEqual(code, 0, out)
        self.assertIn("Switch mode", out)
        self.assertEqual(usb.log, ["open", "open", "detach", "claim"] + [("write", 0x02)] * 5 + self.GIVEN_BACK)
        self.assertEqual((self.uids, self.uid), ([("gid", 20), 501, 0, 501, 0, 501], 501))
        self.assertIs(signal.getsignal(signal.SIGTERM), old)
        self.uid = 0
        usb = Usb(Dev(self.flash, lose=(1, 50)))
        saved = []
        with mock.patch.object(pr, "save", lambda path, data: saved.append((self.uid, data))):
            code, out = self.run_main(usb, "--libusb", "backup", "a.bin")
        self.assertEqual((code, saved), (0, [(501, self.image)]), out)

    def test_stops_before_taking_the_pad(self):
        for usb in (Usb(ids=()), Usb(ids=(SWITCH, SWITCH)), Usb(ids=(SWITCH, (0x2DC8, 0x600F))), Usb(ids=((0x2DC8, 0x2089),)),
                    Usb(ends=((0x81, 3, 64),)), Usb(ends=((0x81, 3, 64), (0x01, 3, 64))), Usb(ends=((0x81, 2, 64), (0x02, 2, 64))),
                    Usb(config=0)):
            self.uid = 0
            self.assertIn("error", self.run_main(usb, "--libusb", "check")[0])
            self.assertLessEqual(set(usb.log), {"open", "close"})
        for uid, sudo in ((501, "501"), (0, "0")):
            self.uid = uid
            with mock.patch.dict(os.environ, SUDO_UID=sudo):
                self.assertIn("needs sudo", self.run_main(None, "--libusb", "check")[0])

    def test_never_claims_without_a_configuration(self):
        usb = Usb(interface=False)
        self.assertIn("no active USB configuration", self.run_main(usb, "--libusb", "check")[0])
        self.assertEqual(usb.log, ["open", "open", "detach", "attach", "close", "close"])

    def test_always_gives_the_pad_back(self):
        def stop(n, r):
            os.kill(os.getpid(), signal.SIGINT)
            return r

        def break_reads(usb):
            def change(n, r):
                usb.waiting[0].done(5, b"")
                return r
            return change
        for name in ("detach", "claim", "write", "release", "attach"):
            self.uid = 0
            usb = Usb(Dev(self.flash), fail=(name,))
            code, out = self.run_main(usb, "--libusb", "check")
            self.assertIn("attach", usb.log)
            self.assertEqual(usb.log[-2:], ["close", "close"])
            self.assertEqual("error" in str(code), name not in ("release", "attach"), out)
        self.uid = 0
        usb = Usb(Dev(self.flash, change=stop))
        self.assertIn("nothing was saved", self.run_main(usb, "--libusb", "backup", "b.bin")[0])
        self.assertEqual(usb.log[-4:], self.GIVEN_BACK)
        self.uid = 0
        usb = Usb()
        usb.dev = Dev(self.flash, change=break_reads(usb))
        self.run_main(usb, "--libusb", "check")
        self.assertEqual(usb.log[-4:], self.GIVEN_BACK)

    def test_no_answer(self):
        usb = Usb(Dev(self.flash, lose=range(1, 99)))
        self.assertIn("asked 41 times", self.run_main(usb, "--libusb", "check")[0])
        self.assertEqual(usb.log[-4:], self.GIVEN_BACK)

    def test_only_the_calls_we_know(self):
        tree = ast.parse((ROOT / "tools/usb_direct.py").read_text())
        calls = [n.attr for n in ast.walk(tree) if isinstance(n, ast.Attribute)]
        self.assertEqual(calls.count("interruptWrite"), 1)
        for word in ("control", "bulk", "iso", "setconf", "reset", "clearhalt", "setinterfacealt", "autodetach"):
            self.assertFalse([c for c in calls if word in c.lower()], word)


for name in [n for n in dir(base.T) if n.startswith("test_") and n not in T.__dict__]:
    setattr(T, name, None)                   # only the helpers of the other test, not its tests

if __name__ == "__main__":
    unittest.main()
