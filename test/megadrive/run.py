#!/usr/bin/env python3
"""Play a game on the PC and save its screens as PNGs (and sound.wav) in test/megadrive/build/<name>/.

    test/megadrive/run.py game.md frames [region] [frame:buttons:length ...] [shot=frame,frame...]
"""
import os
import subprocess
import sys
import wave
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
from ppm2png import png  # noqa: E402

SRC = HERE.parents[1] / "components"
OUT = HERE / "build"
ZIG = os.environ.get("ZIG", "D:/Github/Tools/zig/ziglang/zig.exe")


def build():
    OUT.mkdir(exist_ok=True)
    exe = OUT / "md_run.exe"
    sources = [HERE / "md_run.c", *sorted((SRC / "megadrive").glob("*.c"))]
    inputs = sources + [f for d in ("megadrive", "m68k", "z80") for f in (SRC / d).glob("*.h")]
    if not exe.exists() or any(f.stat().st_mtime > exe.stat().st_mtime for f in inputs):
        subprocess.run([ZIG, "cc", "-std=gnu11", "-O2", "-Wall", "-Wextra", "-Wno-unused-function", "-fno-sanitize=all",
                        *[f"-I{SRC / d}" for d in ("megadrive", "m68k", "z80")], "-o", exe, *sources], check=True)
    return exe


def play(rom, *args):
    exe = build()
    out = OUT / "".join(c if c.isalnum() else "_" for c in Path(rom).stem)
    out.mkdir(exist_ok=True)
    for f in out.glob("shot_*"):
        f.unlink()
    r = subprocess.run([exe, Path(rom).resolve(), *args], cwd=out, capture_output=True, text=True)
    for f in out.glob("*.ppm"):
        png(f)
    raw = out / "sound.raw"
    if raw.exists():
        with wave.open(str(out / "sound.wav"), "wb") as w:
            w.setnchannels(2), w.setsampwidth(2), w.setframerate(48000)
            w.writeframes(raw.read_bytes())
        raw.unlink()
    return r.returncode, r.stdout + r.stderr, out


if __name__ == "__main__":
    code, text, out = play(*sys.argv[1:])
    print(text, end="")
    print(out)
    sys.exit(code)
