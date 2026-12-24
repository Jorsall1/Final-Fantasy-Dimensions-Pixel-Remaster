#!/usr/bin/env python3
"""sunset.py (T172, user 2026-12-23) -- mc9_2's sky (the sunset; a recoloured recreation, i-mode has no such palette): the plain sky chips are i-mode's own tiles at
their own numbers (Chapter_3 entry009_pal0) through ONE colour table, the one its cloud chips 181 / 182 / 224 already have, so the bands meet beside the clouds.
Before: 178 / 163 / 179 showed other rows' colours, 177 a table of its own, 164's row a darker dither. Input: build/scratch/ch2/round7/redone_before_t172 (kept).
Writes assets/imode_chips/redone/mc9_2.png and its source in build/scratch/ch2/round7/redone; prints the sha1 for chip_redone.txt."""
import hashlib, os, shutil
import numpy as np
from PIL import Image, PngImagePlugin

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..")
CH2 = os.path.join(ROOT, "build/scratch/ch2/round7")
COLOURS = {(156, 214, 247): (106, 40, 6), (165, 222, 247): (131, 57, 19), (181, 231, 255): (152, 66, 22), (198, 239, 255): (155, 73, 30),
           (206, 247, 255): (177, 93, 48), (214, 247, 255): (196, 107, 58), (222, 255, 255): (224, 125, 71)}
WHOLE, DITHER = (163, 177, 178, 179), (164, 176, 224, 225, 226)  # drawn anew; only the band above's colour

old = Image.open(os.path.join(CH2, "redone_before_t172/mc9_2.png"))
a = np.array(old)
i = np.array(Image.open(os.path.join(ROOT, "assets/imode_extract/tilesets/mobile/Chapter_3/entry009_pal0.png")).convert("RGBA"))
for c in WHOLE + DITHER:
    at = np.s_[c // 16 * 16:c // 16 * 16 + 16, c % 16 * 16:c % 16 * 16 + 16]
    src, dst = i[at], a[at]
    for frm, to in COLOURS.items():
        if c in WHOLE or frm == (181, 231, 255):
            dst[(src[..., :3] == frm).all(-1)] = (*to, 255)
    if c in WHOLE:
        assert {tuple(map(int, p)) for p in src.reshape(-1, 4)[:, :3]} <= set(COLOURS), c
info = PngImagePlugin.PngInfo()
info.add_text("ffd-recreation", old.info["ffd-recreation"] + "; sunset.py")
out = os.path.join(ROOT, "assets/imode_chips/redone/mc9_2.png")
Image.fromarray(a).save(out, pnginfo=info)
shutil.copy(out, os.path.join(CH2, "redone/mc9_2.png"))
print(hashlib.sha1(open(out, "rb").read()).hexdigest())
