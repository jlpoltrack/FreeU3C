#!/usr/bin/env python3
"""Does saving work on this pad, and does it touch nothing else? Talks to our test image `storetest`. Needs pyserial:
  uv run --with pyserial tools/pad_store.py            only reads: may the two sectors be used?
  uv run --with pyserial tools/pad_store.py --write    the same, then the write test, a restart, and the clean-up: about 2 minutes
  uv run --with pyserial tools/pad_store.py --clear    only after a broken-off test: erases what it left

--write AND --clear WRITE FLASH AND NEED THE OWNER'S GO-AHEAD. Keep the cable in until the end. They ask for a typed word first.
It ends with PASS or STOP. After a STOP leave the pad as it is, and keep the log in vendor/analysis. docs/second-session.md, part S."""
import argparse
import io
import re
import sys

import pad_console as pc
from usb_log import open_log

WORD = "WRITE"
WAIT = 180.0
SECTORS = 256


class Stop(Exception):
    pass


class Tee(io.StringIO):
    def __init__(self, show):
        super().__init__()
        self.show = show

    def write(self, text):
        self.show.write(text)
        return super().write(text)

    def flush(self):
        self.show.flush()


class Store:
    def __init__(self, ports, open_port, log, show):
        self.out = Tee(show)
        self.c = pc.Console(ports, open_port, log, self.out)
        self.first = None                                     # checksums of the first check

    def step(self, keys):
        """Sends them, and returns what the pad says until the next prompt."""
        at = len(self.out.getvalue())
        self.c.send(keys)
        if self.c.port is None or not self.c.until_prompt(WAIT):
            raise Stop(f"no answer after key {keys[0]}: the pad restarted or hangs")
        text = self.out.getvalue()[at:]
        found = re.search(r"^STOP: .*", text, re.M)
        if found:
            raise Stop(f"the pad says: {found[0]}")
        return text

    def begin(self):
        problem = pc.begin(self.c)
        if problem:
            raise Stop(problem)
        for _ in range(3):                                    # an old prompt may still be waiting to be read
            if "check, only reads" in self.step("?"):
                return
        raise Stop("this is not the image storetest")

    def check(self):
        """True if both sectors are blank, False if a test left something."""
        text = self.step("1")
        sums = [int(x, 16) for row in re.findall(r"^crc [0-9a-f]{8}((?: [0-9a-f]{8}){4})$", text, re.M) for x in row.split()]
        if len(sums) != SECTORS:
            raise Stop(f"{len(sums)} checksums, not {SECTORS}")
        self.first = self.first or sums
        changed = [f"{0x01000000 + 0x1000 * i:08x}" for i in range(SECTORS) if sums[i] != self.first[i]]
        if "CHECK PASSED" in text:
            if changed:
                raise Stop(f"differs from the first check: {' '.join(changed)}")
            return True
        if "LEFTOVER" not in text:
            raise Stop("no verdict from the pad")
        if set(changed) - {"01050000", "01051000"}:
            raise Stop(f"changed outside the two sectors: {' '.join(changed)}")
        return False

    def expect(self, keys, text):
        if text not in (said := self.step(keys)):
            raise Stop(f"the pad didn't say: {text}")
        return said

    def restart(self):
        self.c.send(pc.RESTART)
        if not pc.goes_away(self.c):
            raise Stop("the pad didn't restart")
        problem = pc.begin(self.c)
        if problem:
            raise Stop(problem)

    def write(self):
        if not self.check():
            raise Stop("an earlier test left something. After asking the owner: --clear")
        self.expect("2" + WORD, "WRITE PASSED")
        self.restart()
        if self.check():
            raise Stop("the saved data is gone after the restart")
        if "SAVED DATA CAME BACK" not in self.expect("3" + WORD, "CLEARED"):
            raise Stop("the saved data came back wrong")
        if not self.check():
            raise Stop("not blank after the clean-up")
        return "saving works, survives a restart, and changed nothing else. The two sectors are blank again"

    def clear(self):
        if self.check():
            return "nothing to clear"
        self.expect("3" + WORD, "CLEARED")
        if not self.check_blank():
            raise Stop("not blank after the clean-up")
        return "cleared"

    def check_blank(self):
        blank = [self.first[i] for i in range(SECTORS)]
        self.first = None                                     # the first check was of the leftover
        done = self.check()
        same = all(a == b for i, (a, b) in enumerate(zip(blank, self.first)) if i not in (0x50, 0x51))
        if not same:
            raise Stop("something outside the two sectors changed")
        return done

    def read_only(self):
        return "raw reads are right, and both sectors are blank. Nothing was written" if self.check() else \
            "only our own leftover of a test is there. After asking the owner: --clear"


def main(argv, ports, open_port, ask=input):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    group = ap.add_mutually_exclusive_group()
    group.add_argument("--write", action="store_true")
    group.add_argument("--clear", action="store_true")
    a = ap.parse_args(argv)
    if (a.write or a.clear) and ask(f"This writes flash in 01050000-01051fff. Type {WORD} to go on: ") != WORD:
        return "nothing done"
    with open_log("pad-store") as log:
        s = Store(ports, open_port, log, sys.stdout)
        try:
            s.begin()
            print(f"\nPASS: {(s.write if a.write else s.clear if a.clear else s.read_only)()}")
        except Stop as e:
            s.c.note(f"[STOP: {e}]")
            return f"\nSTOP: {e}"
    return 0


if __name__ == "__main__":
    import serial
    from serial.tools import list_ports
    sys.exit(main(sys.argv[1:], list_ports.comports, lambda name: serial.Serial(name, 115200, timeout=0.05)))
