#!/usr/bin/env python3
"""Runs the Python tests in parallel, one process per CPU: run_tests.py [name ...], e.g. test_plus_emu or test_plus_emu.T.test_adapter.
Without names: all. Builds the firmware in build/m0 and build/plus first, so that no old image is tested.
The slowest start first, by the times of earlier runs in build/test-times.json; tests without a time come before them."""
import collections
import concurrent.futures
import io
import json
import os
import pathlib
import queue
import subprocess
import sys
import threading
import time
import unittest

ROOT = pathlib.Path(__file__).resolve().parent.parent
TIMES = ROOT / "build/test-times.json"
LIMIT_S = 600   # for one test


def ids(suite):
    for test in suite:
        yield from ids(test) if isinstance(test, unittest.TestSuite) else [test.id()]


def worker():
    """Runs the test named on each line of stdin, and answers with a line of JSON. Its own output must not mix with what tests print."""
    answers = os.fdopen(os.dup(1), "w")
    os.dup2(2, 1)
    for line in sys.stdin:
        out, start = io.StringIO(), time.perf_counter()
        result = unittest.TextTestRunner(out, verbosity=0).run(unittest.defaultTestLoader.loadTestsFromName(line.strip()))
        ok = result.wasSuccessful() and bool(result.testsRun or result.skipped)
        answers.write(json.dumps({"ok": ok, "seconds": time.perf_counter() - start, "skipped": [reason for _, reason in result.skipped],
                                  "text": out.getvalue()}) + "\n")
        answers.flush()


class Worker:
    """A process that runs one test after the other. After a test that ends it, or takes too long, the next test gets a new one."""
    process = None

    def run(self, test):
        if not self.process:
            self.process = subprocess.Popen([sys.executable, __file__, "--worker"], cwd=ROOT, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                            text=True)
        self.process.stdin.write(test + "\n")
        self.process.stdin.flush()
        timer = threading.Timer(LIMIT_S, self.process.kill)
        timer.start()
        line = self.process.stdout.readline()
        timer.cancel()
        if line:
            return json.loads(line)
        code, self.process = self.process.wait(), None
        text = f"{test}: its process ended with {code}, or it took longer than {LIMIT_S} s\n"
        return {"ok": False, "seconds": LIMIT_S, "skipped": [], "text": text}

    def end(self):
        if self.process:
            self.process.stdin.close()
            self.process.wait()


def build():
    """Brings the firmware that the tests run up to date, where a build folder was set up."""
    for folder in ("build/m0", "build/plus"):
        if (ROOT / folder / "CMakeCache.txt").exists():
            done = subprocess.run(["cmake", "--build", folder], cwd=ROOT, capture_output=True, text=True, check=False)
            if done.returncode:
                sys.exit(f"{done.stdout}{done.stderr}{folder} doesn't build")


def main(names):
    build()
    names = [n.removeprefix("tests/").removesuffix(".py") for n in names] or sorted(p.stem for p in (ROOT / "tests").glob("test_*.py"))
    tests = [t for name in names for t in ids(unittest.defaultTestLoader.loadTestsFromName(f"tests.{name}"))]
    try:
        times = json.loads(TIMES.read_text())
    except (OSError, ValueError):
        times = {}
    start, failed, skipped, count, workers = time.monotonic(), 0, [], collections.Counter(), queue.SimpleQueue()
    jobs = os.cpu_count() or 4
    for _ in range(jobs):
        workers.put(Worker())

    def run(test):
        one = workers.get()
        try:
            return one.run(test)
        finally:
            workers.put(one)
    with concurrent.futures.ThreadPoolExecutor(jobs) as pool:
        running = {pool.submit(run, t): t for t in sorted(tests, key=lambda t: -times.get(t, LIMIT_S))}
        for done in concurrent.futures.as_completed(running):
            test, got = running[done], done.result()
            count[test.split(".")[1]] += 1
            skipped += [f"{test}: {reason}" for reason in got["skipped"]]
            if got["ok"]:
                times[test] = round(got["seconds"], 3)
            else:
                failed += 1
                print(got["text"], flush=True)
    for _ in range(jobs):
        workers.get().end()
    TIMES.parent.mkdir(exist_ok=True)
    TIMES.write_text(json.dumps(times, indent=0, sort_keys=True))
    print(", ".join(f"{name} {n}" for name, n in sorted(count.items())))
    for line in skipped:
        print("skipped", line)
    print(f"{len(tests)} tests, {time.monotonic() - start:.0f} s:", f"{failed} FAILED" if failed or not tests else "OK")
    return failed != 0 or not tests


if __name__ == "__main__":
    sys.path[:0] = [str(ROOT)]
    if sys.argv[1:] == ["--worker"]:
        worker()
    else:
        sys.exit(main(sys.argv[1:]))
