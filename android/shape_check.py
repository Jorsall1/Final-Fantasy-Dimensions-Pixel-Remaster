#!/usr/bin/env python3
"""shape_check.py [--stretch] [--blur] SCALE PICTURE... -- from a field picture alone: the size of one art pixel across and down (folded over the
colour edges) must be the same, and 2 x SCALE (SCALE: real pixels a pixel of the 640x384 layout, the log's "view:" line, or "auto" = from the
picture's size); no in-between colours: an art pixel is several real ones wide, so a run of one single pixel is a blurred edge.
  --stretch  the canary: the picture made 5% wider first   --blur  the canary: drawn at 75% and enlarged"""
import sys
import numpy as np
from PIL import Image


def pitch(edges, want):
    x = np.arange(len(edges)); w = edges / edges.sum()
    ps = np.linspace(want * 0.9, want * 1.1, 4001)
    r = np.abs(np.exp(2j * np.pi * x[None, :] / ps[:, None]) @ w)
    return ps[r.argmax()], r.max()


def check(path, scale, stretch, blur):
    im = Image.open(path).convert("RGB")
    if scale == "auto": scale = max(min(im.width / 640, im.height / 360), 0)
    scale = float(scale)
    if stretch: im = im.resize((round(im.width * 1.05), im.height), Image.NEAREST)
    if blur: im = im.resize((im.width * 3 // 4, im.height * 3 // 4), Image.NEAREST).resize(im.size, Image.BILINEAR)
    a = np.asarray(im).astype(int)
    h = (np.abs(a[:, 1:] - a[:, :-1]).max(2) > 24)
    v = (np.abs(a[1:] - a[:-1]).max(2) > 24)
    px, rx = pitch(np.concatenate([[0], h.sum(0)]).astype(float), 2 * scale)
    py, ry = pitch(np.concatenate([[0], v.sum(1)]).astype(float), 2 * scale)
    between = 0.0
    if scale >= 2:  # (a pixel of the font is 2 real ones at least)
        lo, hi = np.minimum(a[:, :-2], a[:, 2:]), np.maximum(a[:, :-2], a[:, 2:])
        m = a[:, 1:-1]
        one = ((m > lo + 3) & (m < hi - 3)).any(2) & (m >= lo).all(2) & (m <= hi).all(2)  # one pixel between its neighbours' colours
        between = one.sum() / max(1, h.sum())
    ok = abs(px / py - 1) < 0.004 and abs(px / (2 * scale) - 1) < 0.006 and between < 0.01
    print(f"{'ok  ' if ok else 'FAIL'} {path.split('build/android/')[-1]}: art pixel {px:.3f} x {py:.3f} (2 x {scale:.4f}; {rx:.2f} {ry:.2f}), in-between edges {between:.2%}")
    return ok


if __name__ == "__main__":
    a = [x for x in sys.argv[1:] if not x.startswith("--")]
    sys.exit(not all([check(p, a[0], "--stretch" in sys.argv, "--blur" in sys.argv) for p in a[1:]]))
