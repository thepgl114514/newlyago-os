# -*- coding: utf-8 -*-
"""Generate an 8x16 bitmap font (ASCII 32..126) for the 64-bit framebuffer."""
from PIL import Image, ImageDraw, ImageFont
import os

OUT = r"C:\Users\admin\Desktop\Newly Go\build\font8x16.h"
CANDIDATES = [
    r"C:\Windows\Fonts\consola.ttf",
    r"C:\Windows\Fonts\cour.ttf",
    r"C:\Windows\Fonts\lucon.ttf",
    r"C:\Windows\Fonts\arial.ttf",
]

font_path = next((p for p in CANDIDATES if os.path.exists(p)), None)
if not font_path:
    raise SystemExit("no usable ttf found")

font = ImageFont.truetype(font_path, 13)
glyphs = []

for code in range(32, 127):
    img = Image.new("L", (8, 16), 0)
    d = ImageDraw.Draw(img)
    ch = chr(code)
    bbox = d.textbbox((0, 0), ch, font=font)
    w = bbox[2] - bbox[0]
    h = bbox[3] - bbox[1]
    x = (8 - w) // 2 - bbox[0]
    y = (16 - h) // 2 - bbox[1] - 1
    d.text((x, y), ch, font=font, fill=255)
    rows = []
    for yy in range(16):
        bits = 0
        for xx in range(8):
            if img.getpixel((xx, yy)) > 96:
                bits |= 0x80 >> xx
        rows.append(bits)
    glyphs.append(rows)

with open(OUT, "w", encoding="ascii") as f:
    f.write("/* auto-generated 8x16 font, ASCII 32..126 */\n")
    f.write("static const unsigned char font8x16[95][16] = {\n")
    for i, rows in enumerate(glyphs):
        f.write("  { " + ", ".join("0x%02x" % r for r in rows) + " },  /* %d */\n" % (32 + i))
    f.write("};\n")

print("font:", font_path, "glyphs:", len(glyphs), "->", OUT)
