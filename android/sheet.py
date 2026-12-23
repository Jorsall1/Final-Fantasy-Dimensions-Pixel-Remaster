#!/usr/bin/env python3
"""sheet.py OUT.png A B [A B]... -- for looking: each row the PC's picture, the emulator's, and where they differ (white)."""
import sys
import numpy as np
from PIL import Image
f = sys.argv[2:]
o = Image.new("RGB", (1920, 360 * (len(f) // 2)))
for i in range(0, len(f), 2):
    a, b = (Image.open(p).convert("RGB") for p in f[i:i + 2])
    d = (abs(np.asarray(a).astype(int) - np.asarray(b)).max(axis=2) > 8) * 255
    for j, im in enumerate((a, b, Image.fromarray(d.astype("uint8")).convert("RGB"))):
        o.paste(im.resize((640, 360)), (j * 640, i // 2 * 360))
o.save(sys.argv[1])
