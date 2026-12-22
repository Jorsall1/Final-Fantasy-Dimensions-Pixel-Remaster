#!/usr/bin/env python3
"""build_imode_chips.py -- i-mode chip atlases from the i-mode map renders.

The i-mode extract (assets/imode_extract/maps/mobile/<Chapter>__map<ID>__<name>.png)
has every i-mode map rendered at 16 px per cell. The Android maps keep the
i-mode cell grid (sometimes widened), so each Android chip id can be read off
the render: the 16 px cell i-mode drew where Android places that chip.

Inputs (generate first):
  build/maps.txt        ffd --dump-maps build/maps.txt
  build/mc/*.png        ffd --dump-texture <mc sheets> build/mc   (alignment + alpha)
Output:
  assets/imode_chips/mc<N>_<P>.png   256 x 256, 16 x 16 chips of 16 px
  assets/imode_chips/mc<N>_<P>.txt   256 chars per chip: '1' read from a render,
                                     '2' from the twin i-mode tileset, '3' from the
                                     best tileset by content, '4' an indexed i-mode
                                     tileset recoloured to the Android palette,
                                     '0' unresolved
  assets/imode_chips/report.txt      per-map alignment, per-sheet coverage

Per render: candidate Android maps with the same id (any chapter); for every
offset of the render inside the Android map, score the mean-colour distance of
render cells to the Android chips (2x downsampled); keep the best offset if
its score is low. Cells whose visible chip is known (exactly one non-empty
layer, or the top non-empty chip is fully opaque in Android) vote a 16 x 16
pattern for that (sheet, palette, chip); the most common pattern wins. Alpha
comes from the Android chip (i-mode renders have black where nothing is drawn).
Chips no map uses come from the sheet's twin: the i-mode tileset + palette
reproducing >= 85% of the render-resolved chips at the same index (Android mcN
is normally i-mode entryN, palette P = i-mode palette P).

usage: tools/build_imode_chips.py [--root DIR]   (needs numpy + Pillow)
"""
import argparse
import collections
import glob
import os
import re
import sys

import numpy as np
from PIL import Image

T = 16          # i-mode chip px
MAX_SCORE = 28  # mean abs RGB distance per channel for an accepted alignment
# A cell votes only if its mean colour is within this distance of the Android
# chip's: the i-mode renders differ from the Android maps in places (map 1's
# north-east mountains are plain grass in i-mode), and without the check
# those cells out-voted the real chip (mc0_0 0x30, the solid mountain, came
# out as grass: green holes in every mountain range).
MAX_CELL_DIFF = 36


def load_maps(path):
    maps = collections.defaultdict(list)
    cur = None
    with open(path) as f:
        for line in f:
            p = line.split()
            if p[0] == 'map':
                ch, mid, w, h, i0, p0, i1, p1, nl = map(int, p[1:])
                cur = dict(ch=ch, id=mid, w=w, h=h, img=[(i0, p0), (i1, p1)], layers=[])
                maps[mid].append(cur)
            elif p[0] == 'L':
                if p[2] == '-':
                    cur['layers'].append(None)
                else:
                    a = np.frombuffer(bytes.fromhex(p[2]), dtype='>u2').astype(np.int32)
                    cur['layers'].append(a.reshape(cur['h'], cur['w']))
    return maps


class Sheets:
    """Android chip sheets (32 px chips), downsampled to i-mode size."""

    def __init__(self, d):
        self.d, self.cache = d, {}

    def get(self, img, pal):
        key = (img, pal)
        if key not in self.cache:
            path = os.path.join(self.d, f'mc{img}_{pal}.dat.png')
            if not os.path.exists(path):
                self.cache[key] = None
            else:
                a = np.array(Image.open(path).convert('RGBA'))
                small = a[::2, ::2]  # nearest 2x down: 16 px chips
                chips = small.reshape(small.shape[0] // T, T, 16, T, 4).transpose(0, 2, 1, 3, 4).reshape(-1, T, T, 4)
                alpha = chips[..., 3] > 127
                cov = alpha.sum(axis=(1, 2))
                mean = np.zeros((len(chips), 3))
                nz = cov > 0
                mean[nz] = (chips[..., :3] * alpha[..., None]).sum(axis=(1, 2))[nz] / cov[nz, None]
                self.cache[key] = dict(chips=chips, alpha=alpha, opaque=alpha.all(axis=(1, 2)), cov=cov, mean=mean)
        return self.cache[key]


def prepare(m, sheets):
    """Per Android cell: the visible chip (sheet slot, inner) and its colour.

    A cell's chip is known when exactly one layer is non-empty, or the top
    non-empty chip is fully opaque. Cached on the map dict."""
    if 'vis' in m:
        return m
    h, w = m['h'], m['w']
    count = np.zeros((h, w), np.int32)
    top = np.zeros((h, w), np.int32)
    for layer in m['layers']:
        if layer is None:
            continue
        ne = layer != 0
        count += ne
        top = np.where(ne, layer, top)
    slot, inner = top >> 8, top & 0xff
    vis = count > 0
    opaque = np.zeros((h, w), bool)
    full = np.zeros((h, w), bool)
    mean = np.zeros((h, w, 3))
    key = np.full((h, w), -1, np.int64)
    for sl in (0, 1):
        img, pal = m['img'][sl]
        sel = vis & (slot == sl)
        s = sheets.get(img, pal) if img >= 0 else None
        if s is None:
            vis &= ~sel
            continue
        opaque[sel] = s['opaque'][inner[sel]]
        full[sel] = s['cov'][inner[sel]] == T * T
        mean[sel] = s['mean'][inner[sel]]
        key[sel] = (img * 64 + pal) * 256 + inner[sel]
    vis &= (count == 1) | opaque
    vis &= slot <= 1
    m.update(vis=vis, full=vis & full, mean=mean, key=key)
    return m


def align(rmean, m):
    rh, rw = rmean.shape[:2]
    best = None
    for oy in range(min(0, m['h'] - rh), max(0, m['h'] - rh) + 1):
        for ox in range(min(0, m['w'] - rw), max(0, m['w'] - rw) + 1):
            # Overlap of the render (ry, rx) with Android (ry + oy, rx + ox).
            y0, y1 = max(0, oy), min(m['h'], rh + oy)
            x0, x1 = max(0, ox), min(m['w'], rw + ox)
            if y1 <= y0 or x1 <= x0:
                continue
            sel = m['full'][y0:y1, x0:x1]
            n = int(sel.sum())
            if n < max(4, 0.3 * min(int(m['full'].sum()), rw * rh)):
                continue
            d = np.abs(rmean[y0 - oy:y1 - oy, x0 - ox:x1 - ox] - m['mean'][y0:y1, x0:x1]).mean(axis=2)[sel]
            score = float(np.median(d))
            if best is None or score < best[0]:
                best = (score, ox, oy, n)
    return best


def chip_diff(px, alpha, android_mean):
    """Mean abs RGB distance of an i-mode chip (opaque texels) to the Android chip."""
    if alpha.sum() == 0:
        return 0.0
    return float(np.abs(px[alpha].reshape(-1, 3).mean(axis=0) - android_mean).mean())


def pattern_diff(chip, android):
    """Palette-free 4 x 4 block difference of two (16, 16, 4) RGBA chips (the
    content pass's d): compares where light and dark sit, not the colours.
    Blocks either side leaves (nearly) transparent are skipped."""
    m, c = block_means(np.stack([chip, android]))
    both = (c[0] > 8) & (c[1] > 8)
    n = int(both.sum())
    if n < 4:
        return float('inf')
    g0, g1 = m[0][both].mean(axis=0), m[1][both].mean(axis=0)
    return float(np.abs((m[0][both] - g0) - (m[1][both] - g1)).mean())


TWIN_MIN_CHIPS = 8     # render-resolved opaque chips needed to trust a twin
TWIN_MIN_AGREE = 0.60  # share of them the twin must reproduce exactly (each chip is also colour-checked)
# A render chip loses to the twin's chip at the same index when the twin's is
# this much closer to the Android chip's layout (pattern_diff). The renders
# vote by mean colour only, which cannot tell plain grass from grass with a
# fern corner: map 300's tall-grass patch has a different outline in i-mode,
# so mc2_0 0x78 (bottom-left fern corner) came out as plain grass.
TWIN_OVERRIDE_MARGIN = 4.0


def load_tilesets(root):
    base = os.path.join(root, 'assets/imode_extract/tilesets/mobile')
    out = {}
    for f in sorted(glob.glob(base + '/*/*.png')):
        a = np.array(Image.open(f).convert('RGBA'))
        if a.shape[:2] == (16 * T, 16 * T):
            out[os.path.relpath(f, base)] = a
    return out


def find_twin(atlas, mask, tilesets):
    idx = []
    for i, c in enumerate(mask):
        cy, cx = divmod(i, 16)
        if c == '1' and atlas[cy * T:(cy + 1) * T, cx * T:(cx + 1) * T, 3].min() == 255:
            idx.append(i)
    if not idx:
        return None, 0, 0
    a = atlas.reshape(16, T, 16, T, 4).transpose(0, 2, 1, 3, 4).reshape(256, T, T, 4)[idx, ..., :3]
    best = (None, -1)
    for name, t in tilesets.items():
        tc = t.reshape(16, T, 16, T, 4).transpose(0, 2, 1, 3, 4).reshape(256, T, T, 4)[idx, ..., :3]
        agree = int((tc == a).all(axis=(1, 2, 3)).sum())
        if agree > best[1]:
            best = (name, agree)
    return best[0], best[1], len(idx)


CONTENT_MAX_D = 22.0      # palette-free 4 x 4 block difference (loader: 30)
CONTENT_MAX_G = 30.0      # mean colour difference
CONTENT_MIN_SHARE = 0.40  # share of the sheet's non-blank chips the tileset must match
CONTENT_MIN_CHIPS = 16


def block_means(chips):
    """(N, 256, 16, 16, 4) uint8 -> block means (N, 256, 16, 3) and opaque counts (N, 256, 16)."""
    a = chips.astype(np.float32)
    op = (a[..., 3] > 127).astype(np.float32)
    shp = a.shape[:-3]
    rgb = (a[..., :3] * op[..., None]).reshape(*shp, 4, 4, 4, 4, 3).sum(axis=(-4, -2))
    cnt = op.reshape(*shp, 4, 4, 4, 4).sum(axis=(-3, -1))
    rgb = rgb.reshape(*shp, 16, 3)
    cnt = cnt.reshape(*shp, 16)
    return rgb / np.maximum(cnt, 1)[..., None], cnt


def content_pass(sheets_dir, tilesets, have):
    """For every Android sheet: the i-mode tileset matching the most chips by
    content (any entry, palette, chapter), and per chip whether it passes.
    `have`: (img, pal) -> mask list to extend (created when missing)."""
    names = sorted(tilesets)
    tchips = np.stack([tilesets[n].reshape(16, T, 16, T, 4).transpose(0, 2, 1, 3, 4).reshape(256, T, T, 4) for n in names])
    tm, tc = block_means(tchips)                       # (S, 256, 16, 3), (S, 256, 16)
    tcov = (tchips[..., 3] > 127).sum(axis=(-2, -1))   # (S, 256)
    out = {}
    for f in sorted(glob.glob(os.path.join(sheets_dir, 'mc*_*.dat.png'))):
        mo = re.match(r'mc(\d+)_(\d+)\.dat\.png', os.path.basename(f))
        img, pal = int(mo.group(1)), int(mo.group(2))
        a = np.array(Image.open(f).convert('RGBA'))
        if a.shape != (512, 512, 4):
            continue
        ach = a[::2, ::2].reshape(16, T, 16, T, 4).transpose(0, 2, 1, 3, 4).reshape(256, T, T, 4)
        am, ac = block_means(ach[None])
        acov = (ach[..., 3] > 127).sum(axis=(-2, -1))
        both = (tc > 8) & (ac > 8)                     # (S, 256, 16)
        n = both.sum(axis=-1)
        w = both[..., None].astype(np.float32)
        ga = (am * w).sum(axis=2) / np.maximum(n, 1)[..., None]
        gt = (tm * w).sum(axis=2) / np.maximum(n, 1)[..., None]
        g = np.abs(ga - gt).mean(axis=-1)
        d = (np.abs((am - ga[:, :, None]) - (tm - gt[:, :, None])) * w).sum(axis=(2, 3)) / np.maximum(3 * n, 1)
        nonblank = acov > 0
        cov_ok = np.abs(tcov - acov) * 4 <= T * T
        ok = cov_ok & nonblank & (n >= 4) & (d <= CONTENT_MAX_D) & (g <= CONTENT_MAX_G)
        score = ok.sum(axis=1)
        best = int(score.argmax())
        if score[best] < CONTENT_MIN_CHIPS or score[best] < CONTENT_MIN_SHARE * nonblank.sum():
            continue
        # Chips the best tileset lacks: the same i-mode entry in another
        # chapter / palette (best-scoring first), same strict test.
        chips = tchips[best].copy()
        good = ok[best].copy()
        entry = os.path.basename(names[best]).split('_pal')[0]
        for t in sorted((i for i, nm in enumerate(names) if os.path.basename(nm).split('_pal')[0] == entry and i != best),
                        key=lambda i: -score[i]):
            add = ok[t] & ~good
            chips[add] = tchips[t][add]
            good |= add
        out[(img, pal)] = (names[best], chips, good, int(good.sum()), int(nonblank.sum()))
    return out


def recolour_pass(sheets_dir, root, masks):
    """Android palettes no i-mode build has (the autumn mc2_2, ...): take the
    indexed i-mode tileset (assets/imode/<build>/sp/tilesets/*.png) whose
    chips match the most of the sheet's by shape alone, give each palette
    index the Android colour most often under it on those chips, and return
    the recoloured chips that then pass the shape and colour tests.
    `masks`: (img, pal) -> current mask (chips already resolved are kept)."""
    paths, idxs, rgbas = [], [], []
    for f in sorted(glob.glob(os.path.join(root, 'assets/imode/*/sp/tilesets/*.png'))):
        im = Image.open(f)
        if im.mode != 'P' or im.size != (16 * T, 16 * T):
            continue
        paths.append(f)
        idxs.append(np.array(im))
        rgbas.append(np.array(im.convert('RGBA')))
    if not paths:
        return {}
    tchips = np.stack([r.reshape(16, T, 16, T, 4).transpose(0, 2, 1, 3, 4).reshape(256, T, T, 4) for r in rgbas])
    tidx = np.stack([i.reshape(16, T, 16, T).transpose(0, 2, 1, 3).reshape(256, T, T) for i in idxs])
    tm, tc = block_means(tchips)
    tcov = (tchips[..., 3] > 127).sum(axis=(-2, -1))
    out = {}
    for f in sorted(glob.glob(os.path.join(sheets_dir, 'mc*_*.dat.png'))):
        mo = re.match(r'mc(\d+)_(\d+)\.dat\.png', os.path.basename(f))
        img, pal = int(mo.group(1)), int(mo.group(2))
        mask = masks.get((img, pal), ['0'] * 256)
        a = np.array(Image.open(f).convert('RGBA'))
        if a.shape != (512, 512, 4):
            continue
        ach = a[::2, ::2].reshape(16, T, 16, T, 4).transpose(0, 2, 1, 3, 4).reshape(256, T, T, 4)
        acov = (ach[..., 3] > 127).sum(axis=(-2, -1))
        nonblank = acov > 0
        todo = nonblank & (np.array(mask) == '0')
        if todo.sum() < 8:
            continue
        am, ac = block_means(ach[None])
        both = (tc > 8) & (ac > 8)
        n = both.sum(axis=-1)
        w = both[..., None].astype(np.float32)
        ga = (am * w).sum(axis=2) / np.maximum(n, 1)[..., None]
        gt = (tm * w).sum(axis=2) / np.maximum(n, 1)[..., None]
        d = (np.abs((am - ga[:, :, None]) - (tm - gt[:, :, None])) * w).sum(axis=(2, 3)) / np.maximum(3 * n, 1)
        shape_ok = (np.abs(tcov - acov) * 4 <= T * T) & nonblank & (n >= 4) & (d <= 16.0)
        score = shape_ok.sum(axis=1)
        best = int(score.argmax())
        if score[best] < CONTENT_MIN_CHIPS or score[best] < CONTENT_MIN_SHARE * nonblank.sum():
            continue
        # Palette votes over the shape-matching chips.
        sel = shape_ok[best]
        ii = tidx[best][sel].reshape(-1)
        op = (tchips[best][sel][..., 3] > 127).reshape(-1) & (ach[sel][..., 3] > 127).reshape(-1)
        col = ach[sel][..., :3].reshape(-1, 3)
        lut = {}
        for i in np.unique(ii[op]):
            cs, counts = np.unique(col[op & (ii == i)], axis=0, return_counts=True)
            lut[int(i)] = cs[counts.argmax()]
        rec = tchips[best].copy()
        for i, c in lut.items():
            m = (tidx[best] == i) & (rec[..., 3] > 127)
            rec[m, :3] = c
        rm, rc = block_means(rec[None])
        both = (rc > 8) & (ac > 8)
        n = both.sum(axis=-1)
        w = both[..., None].astype(np.float32)
        ga = (am * w).sum(axis=2) / np.maximum(n, 1)[..., None]
        gr = (rm * w).sum(axis=2) / np.maximum(n, 1)[..., None]
        g = np.abs(ga - gr).mean(axis=-1)[0]
        dd = ((np.abs((am - ga[:, :, None]) - (rm - gr[:, :, None])) * w).sum(axis=(2, 3)) / np.maximum(3 * n, 1))[0]
        unvoted = np.array([any(int(v) not in lut for v in np.unique(tidx[best][k][rec[k][..., 3] > 127])) for k in range(256)])
        ok = todo & (np.abs(tcov[best] - acov) * 4 <= T * T) & (n[0] >= 4) & (dd <= CONTENT_MAX_D) & \
            (g <= CONTENT_MAX_G) & ~unvoted
        if ok.sum():
            out[(img, pal)] = (os.path.relpath(paths[best], root), rec, ok)
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--root', default=os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
    args = ap.parse_args()
    root = os.path.abspath(args.root)
    maps = load_maps(os.path.join(root, 'build/maps.txt'))
    sheets = Sheets(os.path.join(root, 'build/mc'))
    out = os.path.join(root, 'assets/imode_chips')
    os.makedirs(out, exist_ok=True)
    votes = collections.defaultdict(collections.Counter)  # (img, pal, inner) -> pattern bytes -> n
    report = []
    renders = sorted(glob.glob(os.path.join(root, 'assets/imode_extract/maps/mobile/*.png')))
    if not renders:
        sys.exit('no renders in assets/imode_extract/maps/mobile')
    used = 0
    for path in renders:
        name = os.path.basename(path)
        mo = re.match(r'(.+?)__map(\d+)__', name)
        if not mo:
            continue
        mid = int(mo.group(2))
        r = np.array(Image.open(path).convert('RGB'))
        if r.shape[0] % T or r.shape[1] % T:
            report.append(f'{name}: not a multiple of {T} px')
            continue
        rh, rw = r.shape[0] // T, r.shape[1] // T
        cells = r.reshape(rh, T, rw, T, 3).transpose(0, 2, 1, 3, 4)
        rmean = cells.reshape(rh, rw, -1, 3).mean(axis=2)
        best = None
        for m in maps.get(mid, []):
            a = align(rmean, prepare(m, sheets))
            if a and (best is None or a[0] < best[0][0]):
                best = (a, m)
        if not best or best[0][0] > MAX_SCORE:
            report.append(f'{name}: no match' + (f' (best score {best[0][0]:.1f})' if best else ''))
            continue
        (score, ox, oy, n), m = best
        used += 1
        report.append(f'{name}: android ch{m["ch"]} map {mid} {m["w"]}x{m["h"]}, render {rw}x{rh} at ({ox},{oy}), '
                      f'score {score:.1f} over {n} cells')
        ys, xs = np.nonzero(m['vis'])
        for y, x in zip(ys, xs):
            ry, rx = y - oy, x - ox
            if 0 <= ry < rh and 0 <= rx < rw:
                if m['full'][y, x] and np.abs(rmean[ry, rx] - m['mean'][y, x]).mean() > MAX_CELL_DIFF:
                    continue  # this cell differs between i-mode and Android
                k = int(m['key'][y, x])
                votes[(k >> 14, (k >> 8) & 63, k & 255)][cells[ry, rx].tobytes()] += 1

    by_sheet = collections.defaultdict(dict)
    for (img, pal, inner), c in votes.items():
        by_sheet[(img, pal)][inner] = c
    tilesets = load_tilesets(root)
    summary = []
    for (img, pal), chips in sorted(by_sheet.items()):
        s = sheets.get(img, pal)
        atlas = np.zeros((16 * T, 16 * T, 4), np.uint8)
        mask = ['0'] * 256
        dropped = 0
        for inner, c in chips.items():
            pat, n = c.most_common(1)[0]
            if n * 2 < sum(c.values()) and n < 3:
                continue  # no clear winner
            px = np.frombuffer(pat, np.uint8).reshape(T, T, 3)
            if chip_diff(px.astype(float), s['alpha'][inner], s['mean'][inner]) > MAX_CELL_DIFF:
                dropped += 1
                continue  # the winner is not this chip's graphic: keep Android's
            cy, cx = divmod(inner, 16)
            atlas[cy * T:(cy + 1) * T, cx * T:(cx + 1) * T, :3] = px
            atlas[cy * T:(cy + 1) * T, cx * T:(cx + 1) * T, 3] = (s['alpha'][inner] * 255).astype(np.uint8)
            mask[inner] = '1'
        # Twin tileset: the i-mode sheet + palette that agrees with the most
        # render-resolved opaque chips *at the same index*. Android mcN is
        # usually i-mode entryN with the same palette number; chips no map
        # uses come from it when the agreement is high.
        twin, agree, n_opaque = find_twin(atlas, mask, tilesets)
        filled = overridden = 0
        if twin and n_opaque >= TWIN_MIN_CHIPS and agree >= TWIN_MIN_AGREE * n_opaque:
            t = tilesets[twin]
            for inner in range(256):
                if mask[inner] == '1' and s['cov'][inner] > 0:
                    cy, cx = divmod(inner, 16)
                    rc = atlas[cy * T:(cy + 1) * T, cx * T:(cx + 1) * T]
                    tc = t[cy * T:(cy + 1) * T, cx * T:(cx + 1) * T].copy()
                    if (tc[..., :3] == rc[..., :3]).all():
                        continue
                    tc[..., 3] = rc[..., 3]  # alpha always comes from Android
                    tcov = int((t[cy * T:(cy + 1) * T, cx * T:(cx + 1) * T, 3] > 127).sum())
                    if abs(tcov - int(s['cov'][inner])) * 4 > T * T:
                        continue
                    if chip_diff(tc[..., :3].astype(float), s['alpha'][inner], s['mean'][inner]) > MAX_CELL_DIFF:
                        continue
                    if pattern_diff(tc, s['chips'][inner]) + TWIN_OVERRIDE_MARGIN < pattern_diff(rc, s['chips'][inner]):
                        atlas[cy * T:(cy + 1) * T, cx * T:(cx + 1) * T] = tc
                        mask[inner] = '2'
                        overridden += 1
                    continue
                if mask[inner] != '0' or s['cov'][inner] == 0:
                    continue
                cy, cx = divmod(inner, 16)
                tc = t[cy * T:(cy + 1) * T, cx * T:(cx + 1) * T]
                tcov = int((tc[..., 3] > 127).sum())
                if tcov == 0 or abs(tcov - int(s['cov'][inner])) * 4 > T * T:
                    continue  # blank or a different shape: leave it to Android
                if chip_diff(tc[..., :3].astype(float), tc[..., 3] > 127, s['mean'][inner]) > MAX_CELL_DIFF:
                    continue  # another palette / graphic than Android's chip
                atlas[cy * T:(cy + 1) * T, cx * T:(cx + 1) * T] = tc
                mask[inner] = '2'
                filled += 1
        Image.fromarray(atlas, 'RGBA').save(os.path.join(out, f'mc{img}_{pal}.png'))
        with open(os.path.join(out, f'mc{img}_{pal}.txt'), 'w') as f:
            f.write(''.join(mask) + '\n')
        used_chips = int((s['cov'] > 0).sum())
        tw = f'twin {twin} {agree}/{n_opaque}' if twin else 'no twin'
        summary.append(f'mc{img}_{pal}: {mask.count("1")} from renders + {filled} from {tw} '
                       f'({overridden} render chips replaced by the twin); '
                       f'{used_chips} non-blank in Android; {dropped} render chips rejected (colour)')
    # Content pass: every Android sheet (including palettes no i-mode map
    # render covers, e.g. mc9_2, mc53_0) takes the remaining chips from the
    # i-mode tileset that matches the most of them by shape and colour. The
    # loader checks every chip again (game/asset_override.cpp ChipMismatch).
    for (img, pal), (tname, tch, ok, score, nonblank) in sorted(content_pass(os.path.join(root, 'build/mc'), tilesets, None).items()):
        png = os.path.join(out, f'mc{img}_{pal}.png')
        txt = os.path.join(out, f'mc{img}_{pal}.txt')
        if os.path.exists(txt):
            atlas = np.array(Image.open(png).convert('RGBA'))
            mask = list(open(txt).read().strip())
        else:
            atlas = np.zeros((16 * T, 16 * T, 4), np.uint8)
            mask = ['0'] * 256
        filled = 0
        for inner in range(256):
            if mask[inner] != '0' or not ok[inner]:
                continue
            cy, cx = divmod(inner, 16)
            atlas[cy * T:(cy + 1) * T, cx * T:(cx + 1) * T] = tch[inner]
            mask[inner] = '3'
            filled += 1
        if filled == 0:
            continue
        Image.fromarray(atlas, 'RGBA').save(png)
        with open(txt, 'w') as f:
            f.write(''.join(mask) + '\n')
        summary.append(f'mc{img}_{pal}: +{filled} by content from {tname} ({score}/{nonblank} chips match)')
    # Recolour pass: palettes only the Android build has.
    masks = {}
    for txt in glob.glob(os.path.join(out, 'mc*_*.txt')):
        mo = re.match(r'mc(\d+)_(\d+)\.txt', os.path.basename(txt))
        masks[(int(mo.group(1)), int(mo.group(2)))] = list(open(txt).read().strip())
    for (img, pal), (tname, rec, ok) in sorted(recolour_pass(os.path.join(root, 'build/mc'), root, masks).items()):
        png = os.path.join(out, f'mc{img}_{pal}.png')
        mask = masks.get((img, pal), ['0'] * 256)
        atlas = np.array(Image.open(png).convert('RGBA')) if (img, pal) in masks else np.zeros((16 * T, 16 * T, 4), np.uint8)
        filled = 0
        for inner in range(256):
            if mask[inner] != '0' or not ok[inner]:
                continue
            cy, cx = divmod(inner, 16)
            atlas[cy * T:(cy + 1) * T, cx * T:(cx + 1) * T] = rec[inner]
            mask[inner] = '4'
            filled += 1
        if filled == 0:
            continue
        Image.fromarray(atlas, 'RGBA').save(png)
        with open(os.path.join(out, f'mc{img}_{pal}.txt'), 'w') as f:
            f.write(''.join(mask) + '\n')
        summary.append(f'mc{img}_{pal}: +{filled} recoloured from {tname} (palette taken from Android)')
    with open(os.path.join(out, 'report.txt'), 'w') as f:
        f.write('\n'.join(report + [''] + summary) + '\n')
    print(f'build_imode_chips: {used}/{len(renders)} renders aligned, {len(by_sheet)} sheets written to {out}')
    print('\n'.join(summary[:12]))


if __name__ == '__main__':
    main()
