#!/usr/bin/env python3
"""Talk to our test image `console` over its USB serial port (1209:0002). No sudo. Needs pyserial:
  uv run --with pyserial tools/pad_console.py            type keys yourself; Ctrl-C ends
  uv run --with pyserial tools/pad_console.py --rescue       restarts the pad when the port can't be opened, because control requests are dead
  uv run --with pyserial tools/pad_console.py --run ifocam   these steps one after another, then ends. g restarts the pad and goes on;
                                                             h, k and j end in boot mode, so only as the last one

It waits for the port, opens it again after a restart, and logs everything with times to vendor/analysis.
The keys are listed by the pad. h hangs the pad, k crashes it, and j goes to boot mode; nothing writes flash."""
import argparse
import os
import select
import sys
import time

from usb_log import open_log

IDS = (0x1209, 0x0002)
PROMPT = "> "
STEPS, RESTART, LAST = "ifocamybltprvwunsqe", "g", "hkj"
PORT_WAIT, STEP_WAIT, GONE_WAIT = 60.0, 90.0, 10.0
PAIR_WAIT = 330.0                              # for w


class Console:
    def __init__(self, ports, open_port, log, show=sys.stdout):
        self.ports, self.open_port, self.log, self.show = ports, open_port, log, show
        self.port, self.line, self.start = None, "", time.monotonic()

    def note(self, text):
        print(f"{time.monotonic() - self.start:9.3f} {text}", file=self.log, flush=True)

    def connect(self):
        found = [p.device for p in self.ports() if (p.vid, p.pid) == IDS]
        if len(found) != 1:
            return False
        try:
            self.port = self.open_port(found[0])
        except OSError:                             # the port can appear before it can be opened
            return False
        self.line = ""
        self.note("[port open]")
        return True

    def lost(self):
        self.note(f"{self.line}[port gone]")
        print("\n[the pad went away; waiting for it]", file=self.show, flush=True)
        self.port = None

    def read(self):
        """New text, or "" if there is none. The log gets whole lines, each with the time of its end."""
        try:
            text = self.port.read(256).decode("ascii", "replace").replace("\r", "")
        except OSError:
            self.lost()
            return ""
        self.show.write(text)
        self.show.flush()
        self.line += text
        *whole, self.line = self.line.split("\n")
        for one in whole:
            self.note(one)
        return text

    def send(self, key):
        self.note(f"[key {key}]")
        try:
            self.port.write(key.encode("ascii"))
        except OSError:
            self.lost()

    def until_prompt(self, seconds):
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            if self.port is None:
                return False
            self.read()
            if self.line == PROMPT:
                self.line = ""
                return True
        return False


def begin(c):
    end = time.monotonic() + PORT_WAIT
    while not c.connect():
        if time.monotonic() > end:
            return "no console on USB. Look at the lamps: docs/second-session.md, part E"
        time.sleep(0.05)
    return "" if c.until_prompt(STEP_WAIT) else "the port is there, but no prompt"


def goes_away(c):
    end = time.monotonic() + GONE_WAIT
    while c.port is not None and time.monotonic() < end:
        c.read()
    return c.port is None


def run_steps(c, keys):
    problem = begin(c)
    if problem:
        return problem
    for key in keys:
        c.send(key)
        if key in RESTART + LAST:
            if not goes_away(c):
                return f"the pad didn't restart after {key}"
            problem = begin(c) if key in RESTART else ""
            if problem:
                return problem
            continue
        if c.port is None or not c.until_prompt(PAIR_WAIT if key == "w" else STEP_WAIT):
            return f"no prompt after step {key}: the pad restarted or hangs."
    return 0


def interactive(c, keys):
    while True:
        if c.port is None:
            if not c.connect():
                time.sleep(0.05)
            continue
        c.read()
        key = keys()
        if key and c.port is not None:
            c.send(key)


def rescue(ports):
    """Sends g without setting up the port, as that needs control requests."""
    found = [p.device for p in ports() if (p.vid, p.pid) == IDS]
    if len(found) != 1:
        return f"need exactly one console, found {len(found)}"
    port = os.open(found[0], os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    try:
        os.write(port, RESTART.encode("ascii"))
    finally:
        os.close(port)
    print("sent g: the pad should restart within a few seconds")
    return 0


def typed():
    """One key typed here, or ""."""
    return sys.stdin.read(1) if select.select([sys.stdin], [], [], 0)[0] else ""


def main(argv, ports, open_port):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--run", metavar="KEYS", help=f"of {STEPS}{RESTART}, and one of {LAST} at the end")
    ap.add_argument("--rescue", action="store_true", help="restart a pad whose control requests are dead")
    a = ap.parse_args(argv)
    if a.rescue:
        return rescue(ports)
    if a.run and (set(a.run) - set(STEPS + RESTART + LAST) or set(a.run[:-1]) & set(LAST)):
        return f"--run takes only the keys {STEPS}{RESTART}, and one of {LAST} at the end"
    with open_log("pad-console") as log:
        c = Console(ports, open_port, log)
        if a.run:
            return run_steps(c, a.run)
        if not sys.stdin.isatty():
            return "without --run this needs a terminal"
        import termios
        import tty
        before = termios.tcgetattr(sys.stdin)
        try:
            tty.setcbreak(sys.stdin)
            interactive(c, typed)
        except KeyboardInterrupt:
            print()
        finally:
            termios.tcsetattr(sys.stdin, termios.TCSADRAIN, before)
    return 0


if __name__ == "__main__":
    import serial
    from serial.tools import list_ports
    sys.exit(main(sys.argv[1:], list_ports.comports, lambda name: serial.Serial(name, 115200, timeout=0.05)))
