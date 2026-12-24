#!/usr/bin/env python3
"""sun.py (T182, user 2026-12-24: "fix the sun too") -- the sun of 14:1300 (mc79_0): its lower left quarter showed two jagged tiles (90, 106: i-mode's numbers hold a mountain there).
The sun is the same above and below: 90 = i-mode's own 202 upside down, 106 = 186 and 122 (the glow at the right) = 170 upside down; 185 = i-mode's own (its other lower tiles are that already, to a few
pixels). The original sheet stays as it is; the tiles go into the recreation assets/imode_chips/redone/mc79_0.png. Prints the sha1 for chip_redone.txt."""
import hashlib, os, shutil
import numpy as np
from PIL import Image, PngImagePlugin

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..")
CH2 = os.path.join(ROOT, "build/scratch/ch2/round7")
keep = os.path.join(CH2, "redone_before_t182/mc79_0.png")
if not os.path.exists(keep):
    os.makedirs(os.path.dirname(keep), exist_ok=True)
    shutil.copy(os.path.join(ROOT, "assets/imode_chips/redone/mc79_0.png"), keep)
old = Image.open(keep)
a = np.array(old)
i = np.array(Image.open(os.path.join(ROOT, "assets/imode_chips/mc79_0.png")).convert("RGBA"))
at = lambda c: np.s_[c // 16 * 16:c // 16 * 16 + 16, c % 16 * 16:c % 16 * 16 + 16]
for low, up in ((90, 202), (106, 186), (122, 170)):
    a[at(low)] = i[at(up)][::-1]
a[at(185)] = i[at(185)]  # (the recoloured copy had a grey corner)
info = PngImagePlugin.PngInfo()
info.add_text("ffd-recreation", old.info["ffd-recreation"] + "; sun.py")
out = os.path.join(ROOT, "assets/imode_chips/redone/mc79_0.png")
Image.fromarray(a).save(out, pnginfo=info)
shutil.copy(out, os.path.join(CH2, "redone/mc79_0.png"))
print(hashlib.sha1(open(out, "rb").read()).hexdigest())
