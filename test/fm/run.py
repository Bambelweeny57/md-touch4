#!/usr/bin/env python3
"""Compare our YM2612 with ymfm on the PC (needs the vgm-soundcard repo next to this one).

    ~/.platformio/penv/Scripts/python.exe test/fm/run.py
"""
import os
import subprocess
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
YMFM = Path(os.environ.get("YMFM", ROOT.parent / "vgm-soundcard" / "components" / "ymfm"))
ZIG = os.environ.get("ZIG", "D:/Github/Tools/zig/ziglang/zig.exe")
OUT = HERE / "build"
OUT.mkdir(exist_ok=True)
MD = ROOT / "components" / "megadrive"
jobs = [[ZIG, "cc", "-O2", "-fno-sanitize=all", "-c", MD / "fm.c", "-o", OUT / "fm.o"]]
cpp = [ZIG, "c++", "-std=c++17", "-O2", "-fno-sanitize=all", "-w", "-include", "array", "-include", "algorithm", "-I", YMFM, "-I", MD]
jobs.append([*cpp, "-c", HERE / "fm_test.cpp", "-o", OUT / "fm_test.o"])
parts = ("opn", "adpcm", "ssg")
jobs += [[*cpp, "-c", YMFM / f"ymfm_{n}.cpp", "-o", OUT / f"{n}.o"] for n in parts if not (OUT / f"{n}.o").exists()]
for p in [subprocess.Popen(j) for j in jobs]:
    assert p.wait() == 0
subprocess.run([ZIG, "c++", *[OUT / f"{n}.o" for n in ("fm", "fm_test", *parts)], "-o", OUT / "fm_test.exe"], check=True, capture_output=True)
subprocess.run([OUT / "fm_test.exe"], check=True)
