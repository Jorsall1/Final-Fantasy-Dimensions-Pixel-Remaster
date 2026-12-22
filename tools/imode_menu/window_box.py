#!/usr/bin/env python3
"""Reference drawing of the i-mode window box (not used by the game or run_tests.sh). See README.md.
  python3 tools/imode_menu/window_box.py W H OUT.png [SCALE]"""
import os
import sys

from PIL import Image, ImageDraw

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
ICONS = os.path.join(ROOT, "assets/imode/gladiators_hall_v1.7.0/icon_all.png")
BORDER = (180, 248, 120)


def box(im, x, y, w, h, icons):
    d = ImageDraw.Draw(im)  # PIL includes both ends of a line, as DoJa's drawLine does
    for i in range(8):
        c = (56 - i * 40 // 7, 56 - i * 40 // 7, 160 - i * 72 // 7)
        top, rows = y + 3 + (h - 6) * i // 8, (h - 6 + 7) // 8
        if w > 6 and rows > 0:
            d.rectangle([x + 3, top, x + 3 + w - 6 - 1, top + rows - 1], fill=c)
    for i, g in enumerate(BORDER):
        c = (g, g, g)
        d.line([x + 3, y + i, x + w - 3, y + i], fill=c)
        d.line([x + 3, y + h - 3 + i, x + w - 3, y + h - 3 + i], fill=c)
        d.line([x + i, y + 3, x + i, y + h - 3], fill=c)
        d.line([x + w - 3 + i, y + 3, x + w - 3 + i, y + h - 3], fill=c)
    for dx, dy, sx, sy in ((0, 0, 0, 40), (w - 4, 0, 4, 40), (0, h - 4, 0, 44), (w - 4, h - 4, 4, 44)):
        piece = icons.crop((sx, sy, sx + 4, sy + 4))
        im.paste(piece, (x + dx, y + dy), piece)


if __name__ == "__main__":
    if len(sys.argv) < 4:
        sys.exit(__doc__)
    w, h, scale = int(sys.argv[1]), int(sys.argv[2]), int(sys.argv[4]) if len(sys.argv) > 4 else 1
    im = Image.new("RGB", (w + 8, h + 8), (60, 90, 60))
    box(im, 4, 4, w, h, Image.open(ICONS).convert("RGBA"))
    im.resize((im.width * scale, im.height * scale), Image.NEAREST).save(sys.argv[3])
