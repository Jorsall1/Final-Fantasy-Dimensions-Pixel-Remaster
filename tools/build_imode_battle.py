#!/usr/bin/env python3
"""build_imode_battle.py -- i-mode battle sprites for the Android monster images.

Every Android monster sheet mon<id>_<pal>.dat is a redraw of an i-mode
monster at twice the size. The i-mode builds number their monsters per
chapter (chapter 1 matches the Android ids, later builds do not), so each
Android sheet is matched by content instead: among all i-mode monster images
(assets/imode/<build>/sp/monsters/*.png and
assets/imode_extract/sprites/monsters/<Chapter>/*.png) of exactly half its
size (compared on their opaque bounding boxes: the extract pads sprites to
fixed cells such as 40 x 48), the one whose silhouette (alpha, 2x nearest)
overlaps best and whose colours on a 4 x 4 grid are closest. The match is
written cropped to its bounding box. When no i-mode palette is close (the
Android build added palettes), an indexed i-mode image is recoloured: each
palette index takes the Android colour most often found under it.

Inputs:  build/mon/mon<id>_<pal>.dat.png   (ffd --dump-texture mon...,build/mon)
Output:  assets/imode_battle/mon<id>_<pal>.png + report.txt

usage: tools/build_imode_battle.py [--root DIR]   (needs numpy + Pillow)
"""
import argparse
import glob
import os
import re
import shutil

import numpy as np
from PIL import Image

MIN_IOU = 0.80      # silhouette overlap (intersection / union)
MAX_COLOUR = 28.0   # mean abs RGB difference over the 4 x 4 grid cells


def grid(rgba):
    al = rgba[..., 3] > 127
    h, w = al.shape
    g = np.zeros((4, 4, 3))
    n = np.zeros((4, 4))
    for y in range(4):
        for x in range(4):
            sl = (slice(y * h // 4, (y + 1) * h // 4), slice(x * w // 4, (x + 1) * w // 4))
            m = al[sl]
            n[y, x] = m.sum()
            if n[y, x]:
                g[y, x] = rgba[sl][..., :3][m].mean(axis=0)
    return g, n


def crop(rgba):
    al = rgba[..., 3] > 127
    if not al.any():
        return None
    ys, xs = np.nonzero(al)
    return rgba[ys.min():ys.max() + 1, xs.min():xs.max() + 1]


SLACK = 2  # px of bounding-box size / position difference allowed


def compare(small, sa, ga, na, B):
    """Best silhouette IoU over small shifts, the shift, and the grid colour distance."""
    sb = B[..., 3] > 127
    H = max(sa.shape[0], sb.shape[0]) + 2 * SLACK
    W = max(sa.shape[1], sb.shape[1]) + 2 * SLACK
    ca = np.zeros((H, W), bool)
    ca[SLACK:SLACK + sa.shape[0], SLACK:SLACK + sa.shape[1]] = sa
    best = (0.0, 0, 0)
    for dy in range(-SLACK, SLACK + 1):
        for dx in range(-SLACK, SLACK + 1):
            y0, x0 = SLACK + dy, SLACK + dx
            if y0 < 0 or x0 < 0 or y0 + sb.shape[0] > H or x0 + sb.shape[1] > W:
                continue
            cb = np.zeros((H, W), bool)
            cb[y0:y0 + sb.shape[0], x0:x0 + sb.shape[1]] = sb
            union = (ca | cb).sum()
            iou = (ca & cb).sum() / union if union else 0.0
            if iou > best[0]:
                best = (iou, dy, dx)
    if best[0] < MIN_IOU:
        return best[0], 999.0, best[1:]
    gb, nb = grid(B.astype(float))
    both = (na > 0) & (nb > 0)
    return best[0], (float(np.abs(ga[both] - gb[both]).mean()) if both.any() else 999.0), best[1:]


def recolour(path, box, small, shift):
    """Indexed i-mode image -> RGBA with Android colours per palette index."""
    im = Image.open(path)
    if im.mode != 'P':
        return None
    y0, y1, x0, x1 = box
    idx = np.array(im)[y0:y1, x0:x1]
    rgba = np.array(im.convert('RGBA'))[y0:y1, x0:x1].copy()
    opaque = rgba[..., 3] > 127
    # Android pixel under each i-mode pixel (i-mode crop sits at `shift`
    # relative to the Android crop).
    dy, dx = shift
    H, W = idx.shape
    ys, xs = np.mgrid[0:H, 0:W]
    ay, ax = ys + dy, xs + dx
    inside = (ay >= 0) & (ax >= 0) & (ay < small.shape[0]) & (ax < small.shape[1])
    for i in np.unique(idx[opaque]):
        sel = (idx == i) & opaque & inside
        if not sel.any():
            continue
        under = small[ay[sel], ax[sel]]
        under = under[under[:, 3] > 127][:, :3]
        if not len(under):
            continue
        cols, counts = np.unique(under, axis=0, return_counts=True)
        rgba[(idx == i) & opaque, :3] = cols[counts.argmax()]
    return rgba


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--root', default=os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
    root = os.path.abspath(ap.parse_args().root)
    cands = sorted(glob.glob(os.path.join(root, 'assets/imode/*/sp/monsters/*.png')) +
                   glob.glob(os.path.join(root, 'assets/imode_extract/sprites/monsters/*/*.png')))
    by_size = {}
    for f in cands:
        a = np.array(Image.open(f).convert('RGBA'))
        al = a[..., 3] > 127
        if not al.any():
            continue
        ys, xs = np.nonzero(al)
        box = (ys.min(), ys.max() + 1, xs.min(), xs.max() + 1)
        c = a[box[0]:box[1], box[2]:box[3]]
        by_size.setdefault(c.shape[:2], []).append((f, c, box))
    out = os.path.join(root, 'assets/imode_battle')
    os.makedirs(out, exist_ok=True)
    report, matched, recoloured, total = [], 0, 0, 0
    for p in sorted(glob.glob(os.path.join(root, 'build/mon/mon*_*.dat.png')),
                    key=lambda s: [int(x) for x in re.findall(r'\d+', os.path.basename(s))]):
        name = os.path.basename(p)[:-len('.dat.png')]
        A = np.array(Image.open(p).convert('RGBA'))
        total += 1
        small = crop(A[::2, ::2])
        if small is None:
            continue
        sa = small[..., 3] > 127
        ga, na = grid(small.astype(float))
        best = None   # (key, path, iou, colour, crop, box)
        shape_best = None
        h0, w0 = small.shape[:2]
        pool = [c for dh in range(-SLACK, SLACK + 1) for dw in range(-SLACK, SLACK + 1)
                for c in by_size.get((h0 + dh, w0 + dw), [])]
        for f, B, box in pool:
            iou, d, shift = compare(small, sa, ga, na, B)
            if iou < MIN_IOU:
                continue
            if shape_best is None or iou > shape_best[2]:
                shape_best = (0, f, iou, d, B, box, shift)
            if d > MAX_COLOUR:
                continue
            key = d - 40.0 * iou
            if best is None or key < best[0]:
                best = (key, f, iou, d, B, box, shift)
        img, how = None, ''
        if best is not None and best[3] <= 18.0:
            img, how = best[4], f'{os.path.relpath(best[1], root)} iou {best[2]:.2f} colour {best[3]:.1f}'
        elif shape_best is not None:
            rc = recolour(shape_best[1], shape_best[5], small, shape_best[6])
            if rc is not None:
                recoloured += 1
                img, how = rc, f'{os.path.relpath(shape_best[1], root)} iou {shape_best[2]:.2f} recoloured from Android'
        if img is None and best is not None:
            img, how = best[4], f'{os.path.relpath(best[1], root)} iou {best[2]:.2f} colour {best[3]:.1f}'
        if img is None:
            report.append(f'{name} {A.shape[1]}x{A.shape[0]}: no i-mode match')
            continue
        matched += 1
        Image.fromarray(np.ascontiguousarray(img), 'RGBA').save(os.path.join(out, name + '.png'))
        report.append(f'{name} {A.shape[1]}x{A.shape[0]}: {how}')
    with open(os.path.join(out, 'report.txt'), 'w') as f:
        f.write('\n'.join(report) + f'\n\n{matched}/{total} monster sheets matched ({recoloured} recoloured)\n')
    print(f'build_imode_battle: {matched}/{total} monster sheets matched ({recoloured} recoloured) -> {out}')


if __name__ == '__main__':
    main()
