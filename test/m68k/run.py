#!/usr/bin/env python3
"""Test our 68000 on the PC with SingleStepTests' files, several at once.

    ~/.platformio/penv/Scripts/python.exe test/m68k/run.py [name ...]
"""
import os
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
CORE = HERE.parents[1] / "components" / "m68k"
OUT = HERE / "build"
DATA = HERE / "data"
ZIG = os.environ.get("ZIG", "D:/Github/Tools/zig/ziglang/zig.exe")

if not DATA.exists():
    subprocess.run(["git", "clone", "-q", "--depth", "1", "https://github.com/SingleStepTests/m68000", DATA], check=True)
OUT.mkdir(exist_ok=True)
exe = OUT / "m68k_test.exe"
subprocess.run([ZIG, "cc", "-std=gnu11", "-O2", "-Wall", "-Wextra", "-fno-sanitize=all", "-I", CORE, "-o", exe,
                HERE / "m68k_test.c"], check=True)
files = sorted(f for f in (DATA / "v1").glob("*.bin") if not sys.argv[1:] or f.name.split(".json")[0] in sys.argv[1:])


def run(f):
    r = subprocess.run([exe, f.as_posix()], capture_output=True, text=True)
    return r.returncode, r.stdout + (f"{f.name}: crashed\n" if r.returncode not in (0, 1) else "")


with ThreadPoolExecutor(max(1, (os.cpu_count() or 2) - 2)) as pool:
    results = list(pool.map(run, files))
print("".join(text for code, text in results if code), end="")
print(f"{sum(code == 0 for code, _ in results)} of {len(results)} files pass")
sys.exit(any(code for code, _ in results))
