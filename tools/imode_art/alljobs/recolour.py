#!/usr/bin/env python3
"""All-jobs cheat art (chat 2026-12-20): a character's sprite for a job of the other side = the job's OFFICIAL i-mode sheet of a
character who has it, recoloured to the target's colours. The colour relation source -> target is learnt from a job both share
(Warrior: men 30, women 31 -- same drawing, per-character colour sets); each colour of the job sheet maps to the nearest
source-Warrior colour's target counterpart plus the same offset (shading kept). Pure colour swap: shape identical.
usage: recolour.py <job sheet men> <job sheet women> <source man pal> <source woman pal> <out dir> <label>"""
import os, sys
import numpy as np
from PIL import Image, PngImagePlugin
B = 'assets/imode_extract/sprites/characters/Postgame/'
WOMEN = {3, 5, 6}
NAMES = {0: 'Sol', 1: 'Aigis', 2: 'Dusk', 3: 'Sarah', 4: 'Nacht', 5: 'Alba', 6: 'Diana', 7: 'Glaive'}
def L(s, p): return np.asarray(Image.open(f'{B}{s:03d}_{p:02d}.png').convert('RGBA')).astype(int)
def invariant(sheet, pals):
    """pixels whose colour is the same in every official colour set of this sheet (part of the job's look: Magus's moon,
    Seer's red ears, Ninja's gold trim) -- kept as they are"""
    arrs = [L(sheet, p) for p in pals]
    if len(arrs) < 2: return np.zeros(arrs[0].shape[:2], bool)
    same = np.ones(arrs[0].shape[:2], bool)
    for a in arrs[1:]: same &= (a == arrs[0]).all(2)
    return same & (arrs[0][..., 3] > 0)
def recolour(sheet, src, base, tgt, keep=None):
    A = L(base, src).reshape(-1, 4); T = L(base, tgt).reshape(-1, 4); m = {}
    for a, t in zip(A, T):
        if a[3]: m[tuple(a[:3])] = tuple(t[:3])
    keys = np.array(list(m)); S = L(sheet, src); out = S.copy(); cache = {}
    for y in range(S.shape[0]):
        for x in range(S.shape[1]):
            if not S[y, x, 3]: continue
            c = tuple(S[y, x, :3])
            if c not in cache:
                if c in m: cache[c] = m[c]
                else:
                    k = keys[np.argmin(((keys - np.array(c)) ** 2).sum(1))]
                    cache[c] = tuple(np.clip(np.array(m[tuple(k)]) + (np.array(c) - k), 0, 255))
            out[y, x, :3] = cache[c]
    if keep is not None: out[keep] = S[keep]
    return out.astype(np.uint8)
if __name__ == '__main__':
    men, women, sm, sw, outd, label = int(sys.argv[1]), int(sys.argv[2]), int(sys.argv[3]), int(sys.argv[4]), sys.argv[5], sys.argv[6]
    os.makedirs(outd, exist_ok=True)
    official = {sm, sw} | ({0, 1, 2, 3} if sm == 0 else {4, 5, 6, 7})
    for p in range(8):
        if p in official: continue
        w = p in WOMEN
        sh = women if w else men
        offs = sorted(q for q in official if (q in WOMEN) == w)
        keep = invariant(sh, offs)
        if w and len(offs) < 2:  # (one official woman: the job's shared colours from the men's officials, by colour value)
            mo = sorted(q for q in official if q not in WOMEN); mk = invariant(men, mo); Ms = L(men, mo[0])
            shared = {tuple(c) for c in Ms[mk][:, :3]}
            Sw = L(sh, sw); keep = np.array([[Sw[y, x, 3] > 0 and tuple(Sw[y, x, :3]) in shared for x in range(Sw.shape[1])] for y in range(Sw.shape[0])])
        img = Image.fromarray(recolour(sh, sw if w else sm, 31 if w else 30, p, keep))
        info = PngImagePlugin.PngInfo(); info.add_text('ffd-recreation', f'{label}: {NAMES[p]} = sheet {women if w else men} colour {sw if w else sm} recoloured (all-jobs cheat)')
        img.save(f'{outd}/{label}_{NAMES[p]}_{(women if w else men):03d}_{p:02d}.png', pnginfo=info)
        print('made', label, NAMES[p])
