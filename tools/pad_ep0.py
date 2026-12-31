#!/usr/bin/env python3
"""Control data over USB, tested against our image `console` (1209:0002). No sudo, writes no flash. Needs pyserial and hidapi:
  uv run --with pyserial --with hidapi tools/pad_ep0.py                100 rounds of each sequence, in each stage
  uv run --with pyserial --with hidapi tools/pad_ep0.py --batches 50   500 rounds
  uv run --with pyserial --with hidapi tools/pad_ep0.py --refusals     compares four ways to refuse a request, 1000 rounds each

A set sends a feature report with a known pattern, and the pad says what came: 8 or 56 bytes must arrive, 64 must be refused at once, as
our driver takes 56 at most. A get reads 56 bytes, checked here; a bad-get asks for
a report that doesn't exist, and must be refused too. A refusal that the host takes for a success is counted by itself. The
sequences follow each other directly, with a random pause between two rounds. Stages: with the pad's trace, which is in the log in
vendor/analysis; without it, but with an input report every millisecond, as from the gamepad; and with every interrupt late by 40, 60 and
100 us, so that a request and all its data wait in the chip. After a failure the pad is restarted and the next sequence begins."""
import argparse
import random
import re
import sys
import time

import pad_console as pc
from usb_log import open_log

SIZES = {1: 8, 2: 56, 3: 64}                   # report ID: bytes with the ID
REFUSED = 3                                    # more than the driver takes
REFUSE_WAIT = 1.0                              # s
GET = 2
NO_REPORT = 9                                  # reading it must be refused, by the stack
SEQUENCES = ((1,), (2,), (3,), ("get",), (2, "get"), ("get", 1), ("get", 2), ("get", 3), ("get", 1, 2), ("bad-get",))
# Name, and the keys for it after a restart
STAGES = (("trace", ""), ("input reports, no trace", "qe"), ("40 us late", "n"), ("60 us late", "nn"),
          ("100 us late", "nnn"))
# To compare: does a refused request ever look like a success, and does all go on afterwards?
WAYS = (("empty, stall, trigger", "q"), ("empty, stall", "qs"), ("stall, empty, trigger", "qss"), ("stall, empty", "qsss"))
REFUSALS = ((3,), ("get", 3), ("bad-get",), ("get", "bad-get"), (3, 1, 2), ("bad-get", 2, "get"))
BATCH = 10                                     # rounds; the trace holds 64 interrupts
OPEN_WAIT = 5.0
UNKNOWN = re.compile(r"^unknown reports asked for: (\d+)$", re.M)
PAUSE = 0.02                                   # s, at most, between two requests
COUNT = re.compile(r"^report (\d) right (\d+) wrong (\d+)$", re.M)


def pattern(report, start):
    return bytes([report] + [(start + i) & 0xFF for i in range(SIZES[report] - 1)])


def ask(c, key):
    """What the pad prints for one key, or None if it didn't come to its prompt."""
    c.kept = ""
    c.send(key)
    return c.kept if c.port is not None and c.until_prompt(pc.STEP_WAIT) else None


class Console(pc.Console):
    kept = ""

    def read(self):
        text = super().read()
        self.kept += text
        return text


def open_reports(hid):
    found = {d["path"] for d in hid.enumerate(*pc.IDS) if d.get("usage_page", 0xFF00) == 0xFF00}
    if len(found) != 1:
        raise OSError(f"need exactly one test interface on 1209:0002, found {len(found)}")
    dev = hid.device()
    dev.open_path(found.pop())
    return dev


class Got:
    """What came of one sequence in one stage."""
    def __init__(self):
        self.right = self.wrong = self.lost = self.refused = self.as_sent = self.gets = self.bad_gets = self.failed = self.unseen = 0

    def __str__(self):
        sets = f"set: right {self.right}, wrong {self.wrong}, lost {self.lost}; " if self.right + self.wrong + self.lost else ""
        gets = f"get: right {self.gets}, wrong {self.bad_gets}; " if self.gets + self.bad_gets else ""
        refused = f"refused {self.refused}, but reported as sent {self.as_sent}; " if self.refused + self.as_sent else ""
        refused += f"never reached the pad {self.unseen}; " if self.unseen else ""
        return f"{sets}{refused}{gets}failed on the host {self.failed}"

    def bad(self):
        return self.wrong + self.lost + self.bad_gets + self.failed


def right_answer(data):
    """The pattern, one byte higher each time. Returns its first byte, or None."""
    data = bytes(data)
    return data[1] if data == pattern(GET, data[1] if len(data) > 1 else 0) else None


def refused(step, dev, rng):
    try:
        if step == "bad-get":
            dev.get_feature_report(NO_REPORT, SIZES[GET])
            return False
        return dev.send_feature_report(pattern(step, rng.randrange(256))) < 0
    except OSError:
        return True


def batch(c, dev, sequence, rng, got):
    """Some rounds. False if the port failed. It ends at the first request that fails on the host: then the trace holds the reason."""
    sent, unknown, last = 0, 0, None
    try:
        for step in ("pause", *sequence) * BATCH:
            start = time.monotonic()
            if step == "pause":
                time.sleep(rng.random() * PAUSE)
            elif step == "get":
                first = right_answer(dev.get_feature_report(GET, SIZES[GET]))
                good = first is not None and first != last
                got.gets, got.bad_gets, last = got.gets + good, got.bad_gets + (not good), first
            elif step in (REFUSED, "bad-get"):
                good = refused(step, dev, rng)
                if time.monotonic() - start > REFUSE_WAIT:
                    raise OSError("not refused at once")
                got.refused, got.as_sent = got.refused + good, got.as_sent + (not good)
                unknown += step == "bad-get"
            elif dev.send_feature_report(pattern(step, rng.randrange(256))) < 0:
                raise OSError("refused")
            else:
                sent += 1
    except OSError as e:
        got.failed += 1
        c.note(f"[{step} failed on the host after {time.monotonic() - start:.3f} s: {e}]")
    text = ask(c, "u")
    if text is None:
        return False
    asked = UNKNOWN.search(text)
    if asked and int(asked[1]) < unknown:
        c.note(f"[{unknown} reads of an unknown report, the pad saw {asked[1]}]")
        got.unseen += unknown - int(asked[1])
    right, wrong = (sum(int(m[k]) for m in COUNT.findall(text)) for k in (1, 2))
    got.right, got.wrong, got.lost = got.right + right, got.wrong + wrong, got.lost + max(sent - right - wrong, 0)
    return True


def fresh(c, hid, keys):
    """The test interface in the wanted stage, after a restart. Raises OSError with the reason if that fails."""
    c.send(pc.RESTART)
    problem = "" if pc.goes_away(c) else "the pad didn't restart"
    problem = problem or pc.begin(c)
    if problem:
        raise OSError(problem)
    for key in "u" + keys:                         # u: the trace of the set-up
        if ask(c, key) is None:
            raise OSError(f"no prompt after {key}")
    end = time.monotonic() + OPEN_WAIT
    while True:
        try:
            return open_reports(hid)
        except OSError:                            # it can come a little after the port
            if time.monotonic() > end:
                raise
            time.sleep(0.1)


def measure(c, hid, batches, rng, say, stages, sequences):
    """All sequences in all stages. Returns 0, or what was wrong."""
    bad, as_sent = [], []
    restart = False
    for stage, keys in stages:
        for sequence in sequences:
            name = " ".join(f"set{SIZES[s]}" if s in SIZES else s for s in sequence)
            if restart or sequence == sequences[0]:     # the keys count from a fresh start
                dev = fresh(c, hid, keys)
            got = Got()
            for _ in range(batches):
                if got.failed:
                    break
                if not batch(c, dev, sequence, rng, got):
                    return f"no prompt after {name} in the stage: {stage}"
            restart = got.failed > 0
            say(f"  {stage}, {name}: {got}")
            if got.bad():
                bad.append(f"{stage}, {name}")
            if got.as_sent:
                as_sent.append(f"{stage}, {name} ({got.as_sent})")
            if restart or sequence == sequences[-1]:
                dev.close()
    if bad:
        return f"NOT RIGHT: {'; '.join(bad)}"
    return f"DATA RIGHT, but refusals reported as sent: {'; '.join(as_sent)}" if as_sent else 0


def main(argv, hid, ports, open_port):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--refusals", action="store_true", help="compare the four ways to refuse a request")
    ap.add_argument("--batches", type=int, help=f"of {BATCH} rounds; 10, or 100 for --refusals")
    ap.add_argument("--seed", type=int, default=1)
    a = ap.parse_args(argv)
    with open_log("pad-ep0") as log:
        c = Console(ports, open_port, log, show=log)

        def say(text):
            print(text, flush=True)
            c.note(text)
        problem = pc.begin(c)
        if problem:
            return problem
        try:
            stages, sequences = (WAYS, REFUSALS) if a.refusals else (STAGES, SEQUENCES)
            return measure(c, hid, a.batches or (100 if a.refusals else 10), random.Random(a.seed), say, stages, sequences)
        except OSError as e:
            return f"error: {e}"


if __name__ == "__main__":
    import hid
    import serial
    from serial.tools import list_ports
    sys.exit(main(sys.argv[1:], hid, list_ports.comports, lambda name: serial.Serial(name, 115200, timeout=0.05)))
