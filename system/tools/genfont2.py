# -*- coding: utf-8 -*-
"""Generate a 16x32 bitmap font (ASCII 32..126) for the 1024x768 desktop."""
from PIL import Image, ImageDraw, ImageFont
import os

OUT = r"C:\Users\admin\Desktop\Newly Go\build\font16x32.h"
CANDIDATES = [
    r"C:\Windows\Fonts\consola.ttf",
    r"C:\Windows\Fonts\cour.ttf",
    r"C:\Windows\Fonts\lucon.ttf",
]

font_path = next((p for p in CANDIDATES if os.path.exists(p)), None)
if not font_path:
    raise SystemExit("no usable ttf found")

font = ImageFont.truetype(font_path, 26)
glyphs = []

for code in range(32, 127):
    img = Image.new("L", (16, 32), 0)
    d = ImageDraw.Draw(img)
    ch = chr(code)
    bbox = d.textbbox((0, 0), ch, font=font)
    w = bbox[2] - bbox[0]
    h = bbox[3] - bbox[1]
    x = (16 - w) // 2 - bbox[0]
    y = (32 - h) // 2 - bbox[1] - 1
    d.text((x, y), ch, font=font, fill=255)
    rows = []
    for yy in range(32):
        hi = 0
        lo = 0
        for xx in range(8):
            if img.getpixel((xx, yy)) > 96:
                hi |= 0x80 >> xx
        for xx in range(8, 16):
            if img.getpixel((xx, yy)) > 96:
                lo |= 0x80 >> (xx - 8)
        rows.append((hi, lo))
    glyphs.append(rows)

with open(OUT, "w", encoding="ascii") as f:
    f.write("/* auto-generated 16x32 font, ASCII 32..126 (2 bytes per row) */\n")
    f.write("static const unsigned char font16x32[95][32][2] = {\n")
    for i, rows in enumerate(glyphs):
        f.write("  { " + ", ".join("{0x%02x,0x%02x}" % r for r in rows) + " },  /* %d */\n" % (32 + i))
    f.write("};\n")

print("font16x32:", len(glyphs), "glyphs ->", OUT, os.path.getsize(OUT), "bytes")
