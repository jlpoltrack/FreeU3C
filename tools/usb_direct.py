"""The 3C's two interrupt endpoints through libusb, for app_read.py --libusb and hang_test.py. Read docs/analysis/boot-flash.md, 12.1, first.

macOS doesn't deliver our requests to the endpoint where the pad looks for them, so this takes the pad from macOS and gives
it back. That needs root; everything else, files included, is done as the user who called sudo.
"""
import contextlib
import os
import signal
import time

from pad_read import PadError

IDS = (0x057E, 0x2009)
VENDORS = (0x057E, 0x2DC8)
OUT, IN, SIZE = 0x02, 0x81, 64
INTERRUPT = 3
READS = 4                                    # reads kept waiting, so that none ever has to be cancelled for a time-out
SIGNALS = (signal.SIGINT, signal.SIGTERM, signal.SIGHUP)


def drop_root():
    """From here on we are the user who called sudo, except inside as_root()."""
    uid, gid = int(os.environ.get("SUDO_UID", 0)), int(os.environ.get("SUDO_GID", 0))
    if os.geteuid() != 0 or uid == 0:
        raise PadError("--libusb needs sudo, called by a normal user")
    os.setegid(gid)
    os.seteuid(uid)


@contextlib.contextmanager
def as_root():
    uid = os.geteuid()
    os.seteuid(0)
    try:
        yield
    finally:
        os.seteuid(uid)


def _stop(number, _frame):
    raise KeyboardInterrupt(signal.Signals(number).name)


def _the_pad(devices):
    """The only device of either maker, if it is the pad in Switch mode with the endpoints we know. Sends nothing."""
    found = [d for d in devices if d.getVendorID() in VENDORS]
    if [(d.getVendorID(), d.getProductID()) for d in found] != [IDS]:
        names = ", ".join(f"{d.getVendorID():04x}:{d.getProductID():04x}" for d in found) or "none"
        raise PadError(f"need exactly one 8BitDo or Nintendo device, 057e:2009; found: {names}")
    settings = [s for c in found[0].iterConfigurations() for i in c.iterInterfaces() for s in i.iterSettings()]
    ends = [(s.getNumber(), sorted((e.getAddress(), e.getAttributes() & 3, e.getMaxPacketSize()) for e in s.iterEndpoints()))
            for s in settings]
    if ends != [(0, [(OUT, INTERRUPT, SIZE), (IN, INTERRUPT, SIZE)])]:
        raise PadError(f"this is not the pad: other interfaces or endpoints: {ends}")
    return found[0]


def present(usb1):
    """IDs of the devices of either maker that are connected now. Opens none."""
    try:
        with usb1.USBContext() as context:
            return sorted((d.getVendorID(), d.getProductID()) for d in context.getDeviceList(skip_on_error=True) if d.getVendorID() in VENDORS)
    except usb1.USBError as e:
        raise PadError(f"libusb: {e}") from e


class Direct:
    """read(), write() and close() like a hidapi device."""
    def __init__(self, usb1):
        self._usb1 = usb1
        self._context = self._handle = None
        self._detached = self._claimed = False
        self._transfers, self._queue, self._failed = [], [], None
        self._old = {s: signal.signal(s, _stop) for s in SIGNALS}
        try:
            self._open()
        except usb1.USBError as e:
            self.close()
            raise PadError(f"libusb could not take the pad: {e}") from e
        except BaseException:
            self.close()
            raise

    def _open(self):
        with as_root():
            self._context = self._usb1.USBContext().open()
            self._handle = _the_pad(self._context.getDeviceList(skip_on_error=True)).open()
            if self._handle.getConfiguration() == 0:
                raise PadError("stopped: the pad has no active USB configuration")
            self._detached = True                    # before the call: it may fail halfway
            self._handle.detachKernelDriver(0)
            self._wait_for_interface()
            self._handle.claimInterface(0)
            self._claimed = True
        for _ in range(READS):
            t = self._handle.getTransfer()
            t.setInterrupt(IN, SIZE, callback=self._received)
            t.submit()
            self._transfers.append(t)

    def _wait_for_interface(self):
        """Without an active configuration there is no interface. claimInterface() would then set one by itself: not approved."""
        for _ in range(100):
            try:
                self._handle.kernelDriverActive(0)
                return
            except self._usb1.USBErrorNotFound:
                time.sleep(0.01)
        raise PadError("stopped: the pad has no active USB configuration after macOS let it go")

    def _received(self, t):
        if t.getStatus() != self._usb1.TRANSFER_COMPLETED:
            self._failed = self._failed or f"reading failed, libusb status {t.getStatus()}"
            return
        self._queue.append(bytes(t.getBuffer()[:t.getActualLength()]))
        t.submit()

    def read(self, _size, timeout):
        """The next packet, or nothing after `timeout` ms."""
        end = time.monotonic() + timeout / 1000
        while not self._queue:
            if self._failed:
                raise PadError(self._failed)
            left = end - time.monotonic()
            if left <= 0:
                return b""
            self._pump(left)
        return self._queue.pop(0)

    def _pump(self, seconds):
        try:
            self._context.handleEventsTimeout(seconds)
        except self._usb1.USBError as e:
            raise PadError(f"libusb: {e}") from e

    def write(self, frame):
        """The only output, only to the OUT endpoint. Any failure ends the run."""
        try:
            return self._handle.interruptWrite(OUT, frame, timeout=1000)
        except self._usb1.USBError as e:
            raise PadError(f"USB write failed: {e}") from e

    def close(self):
        """Gives the pad back to macOS. Ctrl-C has to wait for this."""
        for s in SIGNALS:
            signal.signal(s, signal.SIG_IGN)
        try:
            with as_root():
                self._try(self._cancel)
                if self._claimed:
                    self._try(lambda: self._handle.releaseInterface(0))
                if self._detached:
                    self._try(lambda: self._handle.attachKernelDriver(0))
                    print("gave the pad back to macOS; if it doesn't work there, unplug it and plug it in again", flush=True)
                for thing in (self._handle, self._context):
                    if thing is not None:
                        self._try(thing.close)
                self._claimed = self._detached = False
                self._handle = self._context = None
        finally:
            for s, old in self._old.items():
                signal.signal(s, old)

    def _cancel(self):
        for t in self._transfers:
            if t.isSubmitted():
                self._try(t.cancel)
        for _ in range(20):
            if not any(t.isSubmitted() for t in self._transfers):
                break
            self._context.handleEventsTimeout(0.05)

    def _try(self, step):
        """Every step of giving the pad back runs, whatever happened to the one before."""
        try:
            step()
        except (self._usb1.USBError, PadError) as e:
            print(f"while giving the pad back: {e}", flush=True)
