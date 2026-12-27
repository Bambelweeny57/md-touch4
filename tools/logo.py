#!/usr/bin/env python3
"""Draw the menu's two logos, MEGA DRIVE and GENESIS (our own lettering) -> main/logo.bin
Each LOGO_W x LOGO_H (main/gfx.h): the colours as RGB565, then how much of each pixel is covered, 0-16.

    PYTHONPATH=<folder with Pillow> ~/.platformio/penv/Scripts/python.exe tools/logo.py [preview.png]
"""
import struct
import sys
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageFilter

W, H, U = 100, 56, 8            # drawn U times larger, then reduced
LEAN = 0.22
B = 0.21                        # thickness of level strokes, for a letter 1 high; T, below: of upright ones

# Letters 1 high and w wide: shapes to add, then shapes to cut away
C = 0.16                        # cut corner


def box(x0, y0, x1, y1):
    return [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]


def letter(ch, w, T):
    m = (1 - B) / 2
    if ch == "E":
        return [box(0, 0, T, 1), box(0, 0, w, B), box(0, m, w * 0.86, m + B), box(0, 1 - B, w, 1)], []
    if ch == "I":
        return [box(0, 0, w, 1)], []
    if ch == "M":
        return [[(0, 1), (0, 0), (T * 1.1, 0), (w / 2, 0.5), (w - T * 1.1, 0), (w, 0), (w, 1), (w - T, 1), (w - T, 0.42),
                 (w / 2, 0.86), (T, 0.42), (T, 1)]], []
    if ch == "N":
        return [[(0, 1), (0, 0), (T * 1.1, 0), (w - T, 0.58), (w - T, 0), (w, 0), (w, 1), (w - T * 1.1, 1), (T, 0.42), (T, 1)]], []
    if ch == "V":
        return [[(0, 0), (T * 1.1, 0), (w / 2, 0.66), (w - T * 1.1, 0), (w, 0), (w / 2 + T * 0.55, 1), (w / 2 - T * 0.55, 1)]], []
    if ch == "A":
        return [[(0, 1), (w / 2 - T * 0.6, 0), (w / 2 + T * 0.6, 0), (w, 1), (w - T * 1.1, 1), (w / 2, 0.34), (T * 1.1, 1)],
                box(w * 0.3, 0.64, w * 0.7, 0.64 + B * 0.8)], []
    if ch == "D":
        return [[(0, 0), (w - C, 0), (w, C), (w, 1 - C), (w - C, 1), (0, 1)]], [box(T, B, w - T, 1 - B)]
    if ch == "G":
        return [[(C, 0), (w, 0), (w, 1), (C, 1), (0, 1 - C), (0, C)]], [box(T, B, w - T, 1 - B), box(w - T - 0.01, B, w + 0.01, 0.45)], \
               [box(w * 0.5, 0.45, w, 0.45 + B * 0.9)]
    if ch == "R":
        return [[(0, 0), (w - C, 0), (w, C), (w, 0.62 - C * 0.6), (w - C, 0.62), (w, 1), (w - T * 1.15, 1), (w * 0.45, 0.62), (T, 0.62), (T, 1), (0, 1)]], \
               [box(T, B, w - T, 0.62 - B * 0.85)]
    if ch == "S":
        return [box(0, 0, w, B), box(0, 0, T, m + B), box(0, m, w, m + B), box(w - T, m, w, 1), box(0, 1 - B, w, 1)], []
    raise KeyError(ch)


def word(mask, text, x, y, width, height, T, gap):
    """Fills width exactly; the letters get what it takes"""
    narrow = sum(T for c in text if c == "I")
    wide = sum(1.12 if c == "M" else 1 for c in text if c != "I")
    each = ((width - LEAN * height) / height - narrow - gap * (len(text) - 1)) / wide
    at = 0
    for ch in text:
        w = T if ch == "I" else each * (1.12 if ch == "M" else 1)
        one = Image.new("L", mask.size)
        d = ImageDraw.Draw(one)
        for i, shapes in enumerate(letter(ch, w, T)):
            for shape in shapes:
                d.polygon([((x + ((px + at) + (1 - py) * LEAN) * height) * U, (y + py * height) * U) for px, py in shape],
                          fill=0 if i == 1 else 255)
        mask.paste(ImageChops.lighter(mask, one))
        at += w + gap


def gradient(size, stops):
    img = Image.new("RGB", (1, size[1]))
    for y in range(size[1]):
        t = y / (size[1] - 1)
        for (t0, c0), (t1, c1) in zip(stops, stops[1:]):
            if t0 <= t <= t1:
                k = (t - t0) / (t1 - t0)
                img.putpixel((0, y), tuple(round(a + (b - a) * k) for a, b in zip(c0, c1)))
                break
    return img.resize(size)


CHROME = [(0, (255, 255, 255)), (0.46, (186, 190, 198)), (0.5, (84, 87, 94)), (0.54, (138, 142, 150)), (1, (246, 247, 250))]
RED = [(0, (255, 90, 80)), (1, (190, 16, 24))]


def logo(rows, bar, scale=1):
    colour, cover = Image.new("RGB", (W * U, H * U)), Image.new("L", (W * U, H * U))

    def paint(mask, stops, y, h):
        g = Image.new("RGB", colour.size)
        g.paste(gradient((W * U, round(h * U)), stops), (0, round(y * U)))
        colour.paste(g, mask=mask)
        cover.paste(ImageChops.lighter(cover, mask))
    masks = []
    for text, x, y, w, h, thick, gap in rows:
        mask = Image.new("L", colour.size)
        word(mask, text, x, y, w, h, thick, gap)
        masks.append((mask, CHROME, y, h))
    mask = Image.new("L", colour.size)
    x, y, w, h = bar
    ImageDraw.Draw(mask).polygon([((x + dx + (h - dy) * LEAN) * U, (y + dy) * U) for dx, dy in ((0, 0), (w, 0), (w, h), (0, h))], fill=255)
    masks.append((mask, RED, y, h))
    # A dark edge first, so that it stands out
    edge = Image.new("L", colour.size)
    for m, *_ in masks:
        edge.paste(ImageChops.lighter(edge, m))
    edge = edge.filter(ImageFilter.MaxFilter(2 * U + 1))
    colour.paste((0, 0, 0), mask=edge)
    cover.paste(edge)
    for m in masks:
        paint(*m)
    size = W * scale, H * scale
    return colour.resize(size, Image.BOX), cover.resize(size, Image.BOX)


MEGA_DRIVE = [("MEGA", 2, 3, 96, 21, 0.27, 0.13), ("DRIVE", 2, 28, 96, 21, 0.27, 0.13)], (2, 52, 90, 2.6)
LOGOS = [logo(*MEGA_DRIVE),
         logo([("GENESIS", 1, 14, 98, 22, 0.165, 0.1)], (1, 40, 93, 2.6))]

if __name__ == "__main__":
    out = b""
    for colour, cover in LOGOS:
        px = list(struct.iter_unpack("BBB", colour.tobytes()))
        out += struct.pack(f"<{W * H}H", *[(r >> 3) << 11 | (g >> 2) << 5 | b >> 3 for r, g, b in px])
        out += bytes((a * 16 + 127) // 255 for a in cover.tobytes())
    file = Path(__file__).resolve().parents[1] / "main" / "logo.bin"
    file.write_bytes(out)
    print(file, len(out), "bytes")
    if len(sys.argv) > 1:
        sheet = Image.new("RGB", (W * 8, H * 4), (14, 22, 40))
        for i, (colour, cover) in enumerate(LOGOS):
            sheet.paste(colour.resize((W * 4, H * 4), Image.NEAREST), (i * W * 4, 0), cover.resize((W * 4, H * 4), Image.NEAREST))
        sheet.save(sys.argv[1])
