#!/usr/bin/env python3
"""build_imode_extra.py -- i-mode art build_imode_battle.py does not produce.

1. Monsters whose i-mode sprite has the same number but a slightly redrawn outline (86, 113, 120).
2. Android palettes 8..11, which the first dump of the Android sheets left out.
3. Field charas / objects whose i-mode sheet exists but lacks the Android palette (and 119, a 2-frame walker).

A palette the i-mode game has is used as it is. Any other is made from the i-mode base sheet: Android's palette 0 and
palette P sheets have the same pixels, so they give the exact colour change, applied to the nearest i-mode colours.
These recoloured sheets are derived, not original i-mode art; report.txt says which is which.

4. Variants for which build_imode_battle.py picked another variant's i-mode palette (its colour limit is wide): recoloured
   from the sheet it matched for palette 0. These REPLACE files of assets/imode_battle (written to shared/).

Inputs: build/mon, build/chr and --mon8 DIR (ffd --dump-texture); output: --out DIR (monsters/, characters/, shared/, report.txt)
"""
import argparse
import collections
import glob
import hashlib
import os
import re

import numpy as np
from PIL import Image

MONSTERS = {86: [0], 113: [0, 1, 2], 120: [0, 1, 2, 3, 4], 0: [8], 1: [8], 2: [8, 9, 10, 11], 4: [8], 16: [8, 9], 19: [8],
            36: [8, 9, 10, 11], 41: [8], 48: [8, 9], 56: [8], 68: [8], 71: [8, 9]}
CHARAS = {11: [3, 4, 5, 6], 57: [5], 59: [5, 6, 7], 107: [1], 113: [2], 125: [1], 119: [0]}
GENUINE = 9.0   # mean colour distance on a 4 x 4 grid; build_imode_battle.py's 18 gives different variants one palette


def load(f):
    return np.array(Image.open(f).convert('RGBA'))


def crop(a):
    y, x = np.nonzero(a[..., 3] > 127)
    return a[y.min():y.max() + 1, x.min():x.max() + 1]


def grid_distance(a, b):
    d = []
    for i in range(4):
        for j in range(4):
            c = []
            for s in (a, b):
                h, w = s.shape[:2]
                p = s[i * h // 4:(i + 1) * h // 4, j * w // 4:(j + 1) * w // 4].reshape(-1, 4)
                p = p[p[:, 3] > 127]
                c.append(p[:, :3].mean(0) if len(p) else None)
            if c[0] is not None and c[1] is not None:
                d.append(np.abs(c[0] - c[1]).mean())
    return float(np.mean(d))


def recolour(im, a0, ap):
    """i-mode base sheet + Android palette 0 / P sheets (same pixels) -> the i-mode sheet in palette P."""
    if a0.shape != ap.shape or ((a0[..., 3] > 127) != (ap[..., 3] > 127)).mean() > 0.002:
        return None
    m = (a0[..., 3] > 127) & (ap[..., 3] > 127)
    votes = collections.defaultdict(collections.Counter)
    for s, t in zip(map(tuple, a0[m][:, :3].tolist()), map(tuple, ap[m][:, :3].tolist())):
        votes[s][t] += 1
    src = np.array(list(votes), float)
    dst = np.array([v.most_common(1)[0][0] for v in votes.values()], float)
    n = np.array([sum(v.values()) for v in votes.values()])
    keep = n >= max(2, n.sum() // 2000)
    src, dst = src[keep], dst[keep]
    out = im.copy()
    op = im[..., 3] > 127
    for c in {tuple(x) for x in im[op][:, :3].tolist()}:
        k = np.abs(src - np.array(c)).sum(1).argmin()
        out[op & (im[..., :3] == c).all(-1), :3] = dst[k]
    return out


def shared_variants():
    """(monster, palette) pairs whose sheet in assets/imode_battle is the closer match of another Android palette."""
    groups = collections.defaultdict(list)
    for f in glob.glob('assets/imode_battle/mon*.png'):
        k, p = map(int, re.findall(r'\d+', os.path.basename(f)))
        if os.path.exists('build/mon/mon%d_%d.dat.png' % (k, p)):
            groups[k, hashlib.md5(load(f).tobytes()).digest()].append(p)
    out = []
    for (k, _), ps in sorted(groups.items()):
        android = {p: load('build/mon/mon%d_%d.dat.png' % (k, p)) for p in ps}
        im = load('assets/imode_battle/mon%d_%d.png' % (k, ps[0]))
        best = min(ps, key=lambda p: (grid_distance(im, crop(android[p])), p))
        out += [(k, p) for p in sorted(ps) if not np.array_equal(android[p], android[best])]
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--mon8', required=True)
    ap.add_argument('--out', required=True)
    a = ap.parse_args()
    os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
    rep = []
    for kind, table in (('monsters', MONSTERS), ('characters', CHARAS)):
        os.makedirs(os.path.join(a.out, kind), exist_ok=True)
        for k, pals in table.items():
            mon = kind == 'monsters'
            pat = ['assets/imode_extract/sprites/%s/*/%03d_*.png' % (kind, k)]
            pat.append('assets/imode/*/sp/monsters/m%03d*.png' % k if mon else 'assets/imode/*/sp/field_sprites/z11_%03d*.png' % k)
            files = [f for p in pat for f in sorted(glob.glob(p))]
            base = [f for f in files if f.endswith(('_00.png', 'm%03d.png' % k, 'z11_%03d.png' % k))]
            fit = crop if mon else (lambda x: x)
            src = (lambda p: next(f for f in ('build/mon/mon%d_%d.dat.png' % (k, p), '%s/mon%d_%d.dat.png' % (a.mon8, k, p))
                                  if os.path.exists(f))) if mon else (lambda p: 'build/chr/fldchr%d_%d.dat.png' % (k, p))
            a0 = load(src(0))
            for p in pals:
                name = 'mon%d_%d' % (k, p) if mon else '%03d_%02d' % (k, p)
                ak = load(src(p))
                img, how = None, ''
                if mon:
                    d, f = min((grid_distance(crop(load(f)), crop(ak)), f) for f in files)
                    if d <= GENUINE or p == 0:
                        img, how = crop(load(f)), 'i-mode palette %s (colour %.1f)' % (f, d)
                elif k == 119:  # two frames per direction: the third column repeats the first
                    s = load(base[0])
                    img, how = np.concatenate([s, s[:, :16]], 1), 'i-mode sheet %s, third column = first' % base[0]
                if img is None:
                    img, how = recolour(fit(load(base[0])), a0, ak), 'RECOLOURED from %s' % base[0]
                if img is None:
                    rep.append('%s: not made (Android palette 0 and %d differ in shape)' % (name, p))
                    continue
                Image.fromarray(np.ascontiguousarray(img)).save(os.path.join(a.out, kind, name + '.png'))
                rep.append('%s: %s' % (name, how))
    matched = dict(re.findall(r'^mon(\d+)_0 \S+ (\S+) iou', open('assets/imode_battle/report.txt').read(), re.M))
    os.makedirs(os.path.join(a.out, 'shared'), exist_ok=True)
    for k, p in shared_variants():
        a0, ak = load('build/mon/mon%d_0.dat.png' % k), load('build/mon/mon%d_%d.dat.png' % (k, p))
        img = recolour(crop(load(matched[str(k)])), a0, ak) if str(k) in matched and p else None
        old = grid_distance(load('assets/imode_battle/mon%d_%d.png' % (k, p)), crop(ak))
        if img is None or grid_distance(img, crop(ak)) >= old:
            rep.append('shared mon%d_%d: kept (colour %.1f)' % (k, p, old))
            continue
        Image.fromarray(np.ascontiguousarray(img)).save(os.path.join(a.out, 'shared', 'mon%d_%d.png' % (k, p)))
        rep.append('shared mon%d_%d: RECOLOURED from %s, colour %.1f -> %.1f' % (k, p, matched[str(k)], old, grid_distance(img, crop(ak))))
    open(os.path.join(a.out, 'report.txt'), 'w').write('\n'.join(rep) + '\n')
    print('\n'.join(rep))


if __name__ == '__main__':
    main()
