#!/usr/bin/env python3
"""Draw the README's banner, with the screenshot docs/controls.png in it -> docs/banner.png

    PYTHONPATH=<folder with Pillow> ~/.platformio/penv/Scripts/python.exe tools/banner.py
"""
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

from logo import MEGA_DRIVE, gradient, logo

DOCS = Path(__file__).resolve().parents[1] / "docs"
W, H, U = 1280, 440, 2                  # drawn twice as large, then reduced
SCREEN = (626, 42, 1226, 402)           # 800 x 480 at 3/4
POINTS = [("Written from scratch", "68000, Z80, VDP, YM2612 and PSG"), ("Full speed", "59.92 frames a second, 50 for Europe"),
          ("Touch or real buttons", "three or six button pad")]


def font(name, size):
    return ImageFont.truetype(f"C:/Windows/Fonts/{name}.ttf", size * U)


def rounded(r, radius):
    mask = Image.new("L", (W * U, H * U))
    ImageDraw.Draw(mask).rounded_rectangle([v * U for v in r], radius * U, fill=255)
    return mask


def fill(img, r, radius, stops):
    x0, y0, x1, y1 = [v * U for v in r]
    layer = Image.new("RGB", img.size)
    layer.paste(gradient((x1 - x0 + 1, y1 - y0 + 1), stops), (x0, y0))
    img.paste(layer, mask=rounded(r, radius))


img = gradient((W * U, H * U), [(0, (6, 6, 7)), (0.5, (16, 17, 19)), (1, (34, 36, 40))])

# The screen: black glass with a silver rim, on a soft glow
x0, y0, x1, y1 = SCREEN
glow = rounded((x0 - 20, y0 - 14, x1 + 20, y1 + 22), 30).filter(ImageFilter.GaussianBlur(22 * U)).point(lambda v: v * 50 // 255)
img.paste((150, 170, 200), mask=glow)
fill(img, (x0 - 16, y0 - 16, x1 + 15, y1 + 15), 20, [(0, (240, 242, 246)), (0.5, (112, 116, 124)), (1, (190, 194, 202))])
fill(img, (x0 - 14, y0 - 14, x1 + 13, y1 + 13), 18, [(0, (44, 46, 50)), (0.2, (12, 12, 14)), (1, (4, 4, 5))])
shot = Image.open(DOCS / "controls.png").convert("RGB").resize(((x1 - x0) * U, (y1 - y0) * U), Image.LANCZOS)
img.paste(shot, (x0 * U, y0 * U))
# Light falling over the glass
shine = Image.new("L", img.size)
ImageDraw.Draw(shine).polygon([(v * U, w * U) for v, w in ((x0, y0), (x0 + 330, y0), (x0 + 120, y1), (x0, y1))], fill=16)
img.paste((255, 255, 255), mask=ImageChops.multiply(shine, rounded((x0 - 14, y0 - 14, x1 + 13, y1 + 13), 18)))

d = ImageDraw.Draw(img)
colour, cover = logo(*MEGA_DRIVE, scale=4)
size = 214 * U, 120 * U
img.paste(colour.resize(size, Image.LANCZOS), (40 * U, 30 * U), cover.resize(size, Image.LANCZOS))
d.text((284 * U, 46 * U), "md-touch4", (255, 255, 255), font("segoeuib", 50))
d.text((44 * U, 164 * U), 'A Mega Drive emulator on a 4.3" ESP32-P4 touch screen', (176, 180, 188), font("segoeui", 21))
for i, (head, line) in enumerate(POINTS):
    y = 214 + i * 66
    fill(img, (44, y + 4, 49, y + 48), 2, [(0, (255, 90, 80)), (1, (190, 16, 24))])
    d.text((64 * U, y * U), head, (255, 255, 255), font("segoeuib", 21))
    d.text((64 * U, (y + 28) * U), line, (176, 180, 188), font("consola", 16))
img.resize((W, H), Image.LANCZOS).save(DOCS / "banner.png", optimize=True)
