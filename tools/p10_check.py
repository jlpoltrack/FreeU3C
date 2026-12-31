#!/usr/bin/env python3
"""Power of Ten checks the analyzers don't make: heap use, conditional compilation, setjmp, macro tricks.

Usage: tools/p10_check.py [ELF ...]   (default: every build/*/*.elf)
- Rule 3: no malloc, free or _sbrk in a linked image (newlib's float printf pulls them in too).
- Rule 8: every #if/#ifdef/#ifndef/#elif outside board folders and header guards carries a
  "P10: reason" comment on its line; no token pasting (##) or variadic macros.
- Rule 1: no goto or setjmp/longjmp (clang-tidy's goto check covers only C++).
NM overrides the nm used (default: arm-none-eabi-nm). Exit 1 on any finding.
"""
import os
import pathlib
import re
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
SKIP = ("third_party/", "vendor/", "build/", "_deps/")
BOARD_DIRS = ("boards/",)  # variant differences belong here, picked by the build system
HEAP = re.compile(r"\b(malloc|calloc|realloc|free|_sbrk|_malloc_r|_free_r)\b")
COND = re.compile(r"^\s*#\s*(if|ifdef|ifndef|elif)\b")
GUARD = re.compile(r"^\s*#\s*ifndef\s+(\w+)\s*$")
NM = os.environ.get("NM", "arm-none-eabi-nm")


def heap_symbols(elf):
    out = subprocess.run([NM, "--defined-only", str(elf)], capture_output=True, text=True, check=True, timeout=60).stdout
    return sorted({m.group(1) for m in HEAP.finditer(out)})


def source_findings():
    files = subprocess.run(["git", "-C", str(ROOT), "ls-files", "*.c", "*.h"], capture_output=True, text=True,
                           check=True, timeout=60).stdout.split()
    found = []
    for f in (f for f in files if not f.startswith(SKIP)):
        lines = (ROOT / f).read_text(errors="replace").splitlines()
        guard = next((GUARD.match(l).group(1) for l in lines if COND.match(l)), None) if f.endswith(".h") else None
        for n, line in enumerate(lines, 1):
            if re.search(r"\b(setjmp|longjmp)\s*\(|\bgoto\s+\w+\s*;", line):
                found.append(f"{f}:{n}: rule 1: goto or setjmp/longjmp")
            if line.lstrip().startswith("#define") and ("##" in line or "..." in line):
                found.append(f"{f}:{n}: rule 8: token pasting or variadic macro")
            in_board = any(f"/{d}" in f"/{f}" for d in BOARD_DIRS)
            if COND.match(line) and "P10:" not in line and not in_board and "__cplusplus" not in line and \
                    not (guard and re.match(rf"^\s*#\s*ifndef\s+{guard}\b", line)):
                found.append(f"{f}:{n}: rule 8: conditional compilation without a 'P10: reason' comment")
    return found


def main(elves):
    elves = [pathlib.Path(e) for e in elves] or sorted(ROOT.glob("build/*/*.elf"))
    found = source_findings()
    for elf in elves:
        syms = heap_symbols(elf)
        if syms:
            found.append(f"{elf}: rule 3: heap functions linked: {' '.join(syms)}")
    print("\n".join(found) if found else f"p10_check: ok ({len(elves)} images)")
    sys.exit(1 if found else 0)


if __name__ == "__main__":
    main(sys.argv[1:])
