#!/usr/bin/env python3
"""check_grid.py <folder> -- SHARP (PHASE2.md STEP 2 (c)): the pictures of FFD_GRID_SHOTS=<folder>:<every> (the flat view's map and
standing sprites, no windows): every colour edge lies on the pixel grid of the i-mode art, which the frame's scroll places: one i-mode
pixel is the same whole number of window pixels everywhere. Rectangles that the log names (whatever moves, Android's own pictures) are
left out; a layer with a scroll of its own (clouds) has a grid of its own. Judged from the picture alone; the scroll only says where the grid starts. Exit 0: every edge on the grid, 1: not."""
import os
import sys

import numpy as np
from PIL import Image


def main():
    folder = sys.argv[1]
    pictures = edges = off = tested = own = 0
    for line in open(os.path.join(folder, 'grid.log')):
        f = line.split()
        k, cx, cy = (float(v) for v in f[1:4])
        if k != int(k) or cx != int(cx) or cy != int(cy):
            print(f'grid check: {f[0]}: {k:g} window pixels per i-mode pixel, scroll {cx:g} {cy:g}: not whole')
            return 1
        k = int(k)
        px = np.asarray(Image.open(os.path.join(folder, f[0])).convert('RGB')).astype(int)
        h, w = px.shape[:2]
        ok = np.ones((h, w), bool)
        layers = [tuple(int(float(v)) for v in r.split(',')[1:]) for r in f[4:] if r.startswith('layer')] or [(int(cx), int(cy))]
        own += len({(x % k, y % k) for x, y in layers}) > 1
        for r in f[4:]:
            if r.startswith('layer'):
                continue
            x0, y0, x1, y1 = (float(v) for v in r.split(','))
            ok[max(0, int(y0) - 1):max(0, int(y1) + 2), max(0, int(x0) - 1):max(0, int(x1) + 2)] = False
        bad = 0
        for axis, scroll in ((1, {x % k for x, _ in layers}), (0, {y % k for _, y in layers})):
            a, o = (px, ok) if axis == 1 else (px.transpose(1, 0, 2), ok.T)
            diff = (a[:, 1:] != a[:, :-1]).any(2) & o[:, 1:] & o[:, :-1]
            at = np.arange(1, a.shape[1])
            on = np.isin(-at % k, list(scroll))
            edges += int(diff.sum())
            bad += int(diff[:, ~on].sum())
            if diff[:, ~on].any() and off == 0:
                y, x = np.argwhere(diff & ~on)[0]
                print(f'grid check: {f[0]}: an edge off the grid at {"xy"[1 - axis]} {x + 1}, {"yx"[1 - axis]} {y}')
        off += bad > 0
        pictures += 1
        tested += int(ok.sum())
        if bad:
            print(f'grid check: {f[0]}: {bad} edges off the grid of {k}')
    share = tested / max(1, pictures) / (w * h) if pictures else 0
    print(f'grid check: {pictures} pictures, {share:.0%} of each tested, {edges} colour edges, {off} pictures with an edge off the grid; {own} with layers that scroll apart')
    return 0 if pictures and edges > 1000 * pictures and off == 0 else 1


sys.exit(main())
