#!/usr/bin/env python3
"""Play every game in some folders at once, and put their last screens together in build/all.png (needs Pillow for that).

    test/megadrive/all.py frames folder ... [frame:buttons:length ...]
"""
import os
import sys
import zlib
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import run

QUIET = "-q" in sys.argv          # only what looks wrong
if QUIET:
    sys.argv.remove("-q")
frames = sys.argv[1]
folders = [a for a in sys.argv[2:] if Path(a).is_dir()]
inputs = [a for a in sys.argv[2:] if not Path(a).is_dir()]
roms = sorted(f for d in folders for f in Path(d).rglob("*") if f.suffix.lower() in (".bin", ".md", ".gen", ".smd"))
run.build()
with ThreadPoolExecutor(max(1, (os.cpu_count() or 2) - 2)) as pool:
    results = list(pool.map(lambda r: run.play(r, frames, "0", *inputs), roms))
for rom, (code, text, out) in zip(roms, results):
    shots = list(out.glob("shot_*.png"))
    blank = shots and len(set(zlib.decompress(shots[-1].read_bytes()[41:-16]))) <= 2       # one colour
    if QUIET and code == 0 and not blank and "loudest 0;" not in text:
        continue
    print("BLANK " if blank else "", end="")
    print(f"{rom.stem}: {'' if code == 0 else f'CODE {code} '}{' | '.join(text.splitlines())}")
try:
    from PIL import Image, ImageDraw
except ImportError:
    sys.exit()
across = 8
PER = 48                                # games on a sheet: all_0.png, all_1.png ...
for n in range(0, len(roms), PER):
    part = list(zip(roms, results))[n:n + PER]
    sheet = Image.new("RGB", (across * 244, (len(part) + across - 1) // across * 184), "gray")
    draw = ImageDraw.Draw(sheet)
    for i, (rom, (_, _, out)) in enumerate(part):
        x, y = i % across * 244, i // across * 184
        for f in list(out.glob("shot_*.png"))[-1:]:
            sheet.paste(Image.open(f).resize((240, 168)), (x, y + 12))
        draw.text((x, y), rom.stem[:38], "yellow")
    sheet.save(run.OUT / f"all_{n // PER}.png")
