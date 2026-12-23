#!/usr/bin/env python3
"""make_icon.py OUT_RES -- the launcher icon from the PC game's icon (assets/icon/ffd.ico): its own 48 x 48 pixels at a whole-number
scale, in the middle of the adaptive icon's 108 dp layer (the background is the icon's own plain white: res/values/styles.xml)."""
import os, sys
from PIL import Image

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
src = Image.open(os.path.join(ROOT, "assets/icon/ffd.ico")).ico.getimage((48, 48)).convert("RGBA")
for name, side, k in (("mdpi", 108, 1), ("hdpi", 162, 2), ("xhdpi", 216, 2), ("xxhdpi", 324, 3), ("xxxhdpi", 432, 4)):
    layer = Image.new("RGBA", (side, side), (255, 255, 255, 255))
    layer.paste(src.resize((48 * k, 48 * k), Image.NEAREST), ((side - 48 * k) // 2, (side - 48 * k) // 2))
    d = os.path.join(sys.argv[1], "mipmap-" + name)
    os.makedirs(d, exist_ok=True)
    layer.save(os.path.join(d, "ic_front.png"))
