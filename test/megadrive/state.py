#!/usr/bin/env python3
"""Does a saved state hold everything? Each game is played twice, the second time saved, spoiled and loaded again on the way:
pictures and sound have to be the same to the last bit.

    test/megadrive/state.py [folder or game ...]      (games/ and roms/)
"""
import os
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from run import HERE, build, play

ARGS = ["780", "300:0x80:6", "420:0x80:6", "500:0x48:200", "shot=560,600,700"]
KINDS = (".md", ".bin", ".gen", ".smd")


def result(game, *more):
    code, text, out = play(game, *ARGS[:1], "0", *ARGS[1:], *more)
    return code, [f.read_bytes() for f in sorted(out.glob("shot_*.png"))] + [(out / "sound.wav").read_bytes()], text


def test(game):
    try:
        a, b = result(game), result(game, "state=555")
    except Exception as e:  # noqa: BLE001
        return game.name, f"failed: {e}"
    if a[0] or b[0]:
        return game.name, "does not run" if a[0] else "crashed after loading"
    return game.name, "" if a[1] == b[1] else "differs"


if __name__ == "__main__":
    build()
    places = [Path(p) for p in sys.argv[1:]] or [HERE.parents[1] / "games", HERE.parents[1] / "roms"]
    games = [f for p in places for f in ([p] if p.is_file() else sorted(p.rglob("*"))) if f.suffix.lower() in KINDS]
    with ThreadPoolExecutor(max(1, (os.cpu_count() or 2) - 2)) as pool:
        results = list(pool.map(test, games))
    for name, bad in results:
        if bad:
            print(f"{name}: {bad}")
    print(f"{sum(not bad for _, bad in results)} of {len(results)} the same")
