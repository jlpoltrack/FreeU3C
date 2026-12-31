"""A log of everything that goes to and comes from a pad, for the tools that can change its state."""
import os
import time

import pad_read as pr

LOGS = pr.STOCK.parent / "analysis"


class Logged:
    """The device, with every frame, reply and error written to `file` at once."""

    def __init__(self, dev, file):
        self._dev, self._file, self._start = dev, file, time.monotonic()

    def note(self, what):
        print(f"{time.monotonic() - self._start:10.4f} {what}", file=self._file, flush=True)

    def write(self, out):
        self.note(f"> {bytes(out).hex(' ')}")
        try:
            return self._dev.write(out)
        except (OSError, pr.PadError) as e:
            self.note(f"! {e}")
            raise

    def read(self, n, timeout):
        try:
            got = self._dev.read(n, timeout)
        except (OSError, pr.PadError) as e:
            self.note(f"! {e}")
            raise
        if got:
            self.note(f"< {bytes(got).hex(' ')}")
        return got

    def close(self):
        self._dev.close()


def open_log(name):
    LOGS.mkdir(parents=True, exist_ok=True)
    path = LOGS / time.strftime(f"{name}-%Y%m%d-%H%M%S.log")
    print(f"log: {path}", flush=True)
    return os.fdopen(os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600), "w")
