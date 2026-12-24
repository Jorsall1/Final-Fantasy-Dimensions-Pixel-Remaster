#!/usr/bin/env python3
"""check_flash_edges.py <picture.png>... -- T180: a battle effect that should fill the view must not end inside it. A hard vertical line down (nearly) the
whole field (the rows above the bottom windows) is the end of a box: exit 1."""
import sys
import numpy as np
from PIL import Image
bad = 0
for f in sys.argv[1:]:
    a = np.asarray(Image.open(f).convert("RGB")).astype(int)
    a = a[a.shape[0] // 72 : a.shape[0] * 47 // 72]
    v = (np.abs(np.diff(a, axis=1)).sum(-1) > 9).mean(0)
    if v.max() >= 0.97:
        bad += 1
        print("box: %s ends at column %d" % (f, int(v.argmax())))
print("flash edges: %d pictures, %d with a box" % (len(sys.argv) - 1, bad))
sys.exit(1 if bad else 0)
