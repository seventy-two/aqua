#!/usr/bin/env python3
"""Draw the AquaAqua app icon (our own artwork: no game art, logos or marks)
and write a macOS .iconset folder for iconutil.

Usage: python3 tools/aqua-app/make_icon.py OUTPUT.iconset | OUTPUT.png | OUTPUT.ico
"""
from __future__ import annotations

from pathlib import Path
import sys

from PIL import Image, ImageDraw, ImageFilter, ImageFont

SIZE = 1024
FONTS = ('/System/Library/Fonts/Supplemental/Arial Black.ttf', '/System/Library/Fonts/SFNS.ttf', '/System/Library/Fonts/HelveticaNeue.ttc',
         '/System/Library/Fonts/Helvetica.ttc')


def gradient(size: int, top: tuple[int, int, int], bottom: tuple[int, int, int]) -> Image.Image:
    image = Image.new('RGB', (size, size))
    draw = ImageDraw.Draw(image)
    for y in range(size):
        t = y / (size - 1)
        draw.line([(0, y), (size, y)], fill=tuple(round(a + (b - a) * t) for a, b in zip(top, bottom)))
    return image


def font(size: int) -> ImageFont.FreeTypeFont:
    for path in FONTS:
        try:
            return ImageFont.truetype(path, size)
        except OSError:
            continue
    return ImageFont.load_default()


def draw_master() -> Image.Image:
    # macOS icon grid: an 824-pixel rounded square centred on a 1024 canvas.
    canvas = Image.new('RGBA', (SIZE, SIZE), (0, 0, 0, 0))
    inset, radius = 100, 185
    box = (inset, inset, SIZE - inset, SIZE - inset)

    shadow = Image.new('RGBA', (SIZE, SIZE), (0, 0, 0, 0))
    ImageDraw.Draw(shadow).rounded_rectangle((box[0], box[1] + 14, box[2], box[3] + 14), radius, fill=(0, 0, 0, 110))
    canvas.alpha_composite(shadow.filter(ImageFilter.GaussianBlur(18)))

    mask = Image.new('L', (SIZE, SIZE), 0)
    ImageDraw.Draw(mask).rounded_rectangle(box, radius, fill=255)
    body = gradient(SIZE, (40, 170, 235), (10, 60, 150)).convert('RGBA')

    art = ImageDraw.Draw(body)
    # Two waves along the bottom.
    for top, colour in ((640, (120, 215, 250, 255)), (720, (230, 248, 255, 255))):
        points = [(x, top + 34 * __import__('math').sin(x / 95.0 + top)) for x in range(0, SIZE + 8, 8)]
        art.polygon(points + [(SIZE, SIZE), (0, SIZE)], fill=colour)
    # A water drop: a circle with a point on top.
    drop = Image.new('RGBA', (SIZE, SIZE), (0, 0, 0, 0))
    d = ImageDraw.Draw(drop)
    cx, cy, r = 512, 520, 170
    d.ellipse((cx - r, cy - r, cx + r, cy + r), fill=(255, 255, 255, 255))
    d.polygon([(cx, 200), (cx - r * 0.86, cy - r * 0.5), (cx + r * 0.86, cy - r * 0.5)], fill=(255, 255, 255, 255))
    d.ellipse((cx - 95, cy - 40, cx - 35, cy + 60), fill=(150, 215, 245, 255))
    shadow = Image.new('RGBA', (SIZE, SIZE), (0, 0, 0, 0))
    shadow.paste((0, 40, 90, 120), (0, 0), drop.split()[3])
    body.alpha_composite(shadow.filter(ImageFilter.GaussianBlur(14)), (0, 12))
    body.alpha_composite(drop)

    canvas.paste(body, (0, 0), mask)
    return canvas


def main() -> int:
    out = Path(sys.argv[1])
    master = draw_master()
    if out.suffix == '.png':      # tools/aqua-app/aqua.png (Linux package)
        master.save(out)
        return 0
    if out.suffix == '.ico':      # src/app/windows/aqua.ico
        master.save(out, sizes=[(n, n) for n in (16, 24, 32, 48, 64, 128, 256)])
        return 0
    out.mkdir(parents=True, exist_ok=True)
    for base in (16, 32, 128, 256, 512):
        for scale in (1, 2):
            pixels = base * scale
            name = f'icon_{base}x{base}{"@2x" if scale == 2 else ""}.png'
            master.resize((pixels, pixels), Image.LANCZOS).save(out / name)
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
