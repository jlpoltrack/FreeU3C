#!/usr/bin/env python3
"""cppcheck and clang-tidy on this repo's own sources, from each build's compile database.

Usage: tools/static_analysis.py [--no-cache] [BUILD_DIR ...]   (default: every build/*/compile_commands.json)
Build first; CMake writes the database with CMAKE_EXPORT_COMPILE_COMMANDS (cmake/strict.cmake sets it).
Target, predefined macros and system headers come from the GCC each database names, so any GCC
cross compiler works. Needs cppcheck 2.22.0 on PATH; clang-tidy is the pinned PyPI build through uvx
(CLANG_TIDY overrides). Checks: .clang-tidy. Exit 1 on any finding.
A source is checked once with each command that compiles it. What passed is remembered in build/analysis-cache, by the content of
the source, all its headers, the commands, .clang-tidy, the tools' versions and this script: the same again is not checked again.
"""
import argparse
import collections
import concurrent.futures
import functools
import hashlib
import json
import os
import pathlib
import shlex
import subprocess
import sys
import time

ROOT = pathlib.Path(__file__).resolve().parent.parent
SKIP = ("/third_party/", "/vendor/", "/build/", "/_deps/")  # path parts never analysed
CLANG_TIDY = shlex.split(os.environ.get("CLANG_TIDY", "uvx --from clang-tidy==23.1.6 clang-tidy"))
JOBS = os.cpu_count() or 4
TIMEOUT = 600
CACHE = ROOT / "build/analysis-cache"
GCC_ONLY = ("-fcallgraph-info", "-fno-tree-", "-fanalyzer", "-Wl,", "-masm-syntax-unified")  # clang rejects these; dropped


def own_entries(db_file):
    db = json.loads(db_file.read_text())
    keep = [e for e in db if str(ROOT) in os.path.abspath(e["file"]) and e["file"].endswith(".c") and not any(s in e["file"] for s in SKIP)]
    for e in keep:
        args = e.pop("arguments", None) or shlex.split(e.pop("command"))
        e["arguments"] = [a for a in args if not a.startswith(GCC_ONLY)]
    return keep


def gcc_of(entry):
    return entry["arguments"][0]


def gcc_facts(gcc, out_dir):
    """Write GCC's predefined macros for cppcheck; return its target triple and system include dirs."""
    run = lambda *a, **k: subprocess.run([gcc, *a], capture_output=True, text=True, check=True, timeout=60, **k)
    predefs = out_dir / "gcc_predefs.h"
    predefs.write_text(run("-dM", "-E", "-x", "c", os.devnull).stdout)
    search = run("-x", "c", "-E", "-v", os.devnull).stderr
    block = search.split("#include <...> search starts here:")[1].split("End of search list.")[0]
    includes = [pathlib.Path(l.strip()).resolve() for l in block.splitlines() if l.strip()]
    triple = run("-dumpmachine").stdout.strip()
    return triple.replace("riscv-", "riscv32-"), predefs, includes  # clang wants the size in the name


@functools.cache
def content(path):
    return hashlib.sha256(pathlib.Path(path).read_bytes()).hexdigest()


def fingerprint(entry):
    """Everything about one compilation that a finding can depend on: the command, and the content of every file it reads."""
    args = list(entry["arguments"])
    del args[args.index("-o"):args.index("-o") + 2]
    args.remove("-c")   # Apple's clang warns that -M doesn't use it, and -Werror makes that an error
    run = subprocess.run([*args, "-M", "-MT", "x"], cwd=entry["directory"], capture_output=True, text=True, check=True, timeout=60)
    files = shlex.split(run.stdout.replace("\\\n", " "))[1:]
    where = [] if all(map(os.path.isabs, files)) else [entry["directory"]]     # two builds may compile a file in the same way: checked once
    return [*where, *args, *(x for f in files for x in (f, content(os.path.join(entry["directory"], f))))]


def tidy_configs(path):
    return [content(d / ".clang-tidy") for d in pathlib.Path(path).parents if (d / ".clang-tidy").exists()]


class Cache:
    """Names of what passed. A finding is never stored, so it is shown every time."""
    def __init__(self, on):
        self.on = on

    def key(self, *parts):
        return hashlib.sha256(json.dumps([content(__file__), *parts]).encode()).hexdigest()

    def has(self, key):
        return self.on and (CACHE / key).exists()

    def passed(self, key):
        if self.on:
            CACHE.mkdir(parents=True, exist_ok=True)
            (CACHE / key).touch()


def version(cmd):
    return subprocess.run([*cmd, "--version"], capture_output=True, text=True, check=True, timeout=TIMEOUT).stdout


def cppcheck(db_dir, predefs):
    cmd = ["cppcheck", f"--project={db_dir}/compile_commands.json", f"-j{JOBS}", "--quiet",
           "--enable=warning,style,performance,portability", "--inline-suppr", "--error-exitcode=1",
           "--platform=unix32", f"--include={predefs}", "--suppress=missingIncludeSystem",
           "--suppress=unusedFunction", *[f"--suppress=*:*{s}*" for s in SKIP],
           "--template={file}:{line}: cppcheck {severity}/{id}: {message}"]
    p = subprocess.run(cmd, capture_output=True, text=True, timeout=TIMEOUT)
    return p.returncode, (p.stdout + p.stderr).strip()


def find_clang_tidy():
    """The program itself: uvx takes longer to start than some of the checks."""
    if CLANG_TIDY[0] != "uvx":
        return CLANG_TIDY
    p = subprocess.run([*CLANG_TIDY[:-1], "sh", "-c", f"command -v {CLANG_TIDY[-1]}"], capture_output=True, text=True, timeout=TIMEOUT)
    return [p.stdout.strip()] if p.returncode == 0 and p.stdout.strip() else CLANG_TIDY


def clang_tidy(tool, db_dir, file, triple, includes):
    """With every command that the database has for this file: clang-tidy finds them all by its name."""
    extra = [f"--extra-arg=--target={triple}", "--extra-arg=-nostdinc", "--extra-arg=-Wno-unknown-warning-option",
             "--extra-arg=-Wno-unknown-attributes"] + [f"--extra-arg=-isystem{i}" for i in includes]
    p = subprocess.run([*tool, "-p", str(db_dir), "--quiet", *extra, file], capture_output=True, text=True, timeout=TIMEOUT)
    return p.returncode, p.stdout.strip()


def report(name, tool, what, known, seconds, code, out):
    print(f"{name} {tool}: {what}{f', {known} unchanged' if known else ''}, {seconds:.1f} s, {'FAIL' if code else 'ok'}", flush=True)
    if code:
        print(out, flush=True)
    return code != 0


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--no-cache", action="store_true", help="check everything")
    ap.add_argument("dirs", nargs="*", metavar="BUILD_DIR")
    a = ap.parse_args(argv)
    dbs = [pathlib.Path(d).resolve() / "compile_commands.json" for d in a.dirs] or sorted(ROOT.glob("build/*/compile_commands.json"))
    if not dbs:
        sys.exit("no build/*/compile_commands.json: build first")
    cache, tool, failed, jobs = Cache(not a.no_cache), find_clang_tidy(), False, []
    versions = version(["cppcheck"]), version(tool)
    with concurrent.futures.ThreadPoolExecutor(JOBS) as pool:
        for db in dbs:
            entries = own_entries(db)
            if not entries:                                 # e.g. set up in another checkout
                failed |= report(str(db.parent), "analysis", "no source of this checkout", 0, 0, 1, "Set this build folder up again.")
                continue
            t = time.time()
            out_dir = db.parent / "analysis"
            out_dir.mkdir(exist_ok=True)
            (out_dir / "compile_commands.json").write_text(json.dumps(entries, indent=1))
            triple, predefs, includes = gcc_facts(gcc_of(entries[0]), out_dir)
            name = str(db.parent.relative_to(ROOT) if ROOT in db.parents else db.parent)
            by_file = collections.defaultdict(list)
            for e, facts in zip(entries, pool.map(fingerprint, entries)):
                by_file[e["file"]].append(facts)
            key = cache.key(versions[0], predefs.read_text(), sorted(by_file.items()))
            known = cache.has(key)
            code, out = (0, "") if known else cppcheck(out_dir, predefs)
            if not code:
                cache.passed(key)
            failed |= report(name, "cppcheck", f"{len(entries)} compilations", len(entries) if known else 0, time.time() - t, code, out)
            jobs.append((name, len(entries), [(len(facts), out_dir, file, triple, includes, cache.key(
                versions[1], triple, [str(i) for i in includes], tidy_configs(file), file, facts)) for file, facts in by_file.items()]))

        def one(job):
            _, out_dir, file, triple, includes, key = job
            t = time.time()
            code, out = (0, "") if cache.has(key) else clang_tidy(tool, out_dir, file, triple, includes)
            if not code:
                cache.passed(key)
            return code, out, time.time() - t
        new = {job[-1]: not cache.has(job[-1]) for _, _, files in jobs for job in files}
        todo = {job[-1]: job for _, _, files in jobs for job in files}
        running = {job[-1]: pool.submit(one, job) for job in sorted(todo.values(), key=lambda j: -j[0])}     # most compilations first
        for name, count, files in jobs:
            results = [running[job[-1]].result() for job in files]
            failed |= report(name, "clang-tidy", f"{count} compilations", sum(job[0] for job in files if not new[job[-1]]),
                             sum(r[2] for r in results), max(r[0] for r in results), "\n".join(r[1] for r in results if r[1]))
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main(sys.argv[1:])
