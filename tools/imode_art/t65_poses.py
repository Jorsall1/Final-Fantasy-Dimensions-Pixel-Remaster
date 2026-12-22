#!/usr/bin/env python3
"""PHASE2.md T65 (Milestone 174): a standing townsman is drawn with i-mode's STANDING cell, a walking one with its steps.

The townspeople sheets (Android fldchr<k>_<p>.dat on a 50 px grid, i-mode z11_<k>[_pal<p>].png 48 / 64 x 72 in 16 x 24 cells) have three
rows (down, up, left) of three columns. Which column is the stand is read from the pixels of BOTH games' sheets, row by row:
  front / back rows: the two step cells' lower bodies mirror each other, the third is the stand;
  the side row: the stand has the narrowest feet (the bottom three pixel rows' opaque span), the steps are wider.
The port's rule (field_chara_draw.cpp TownspeopleCell) must give every Android cell the i-mode cell of the same role (stand -> stand,
step -> step). Modes:
  --sheets            every sheet pair: the stand column per row in each game (prints the odd ones); exit 1 when a sheet's i-mode or
                      Android stand is not column 0 in a row where both can be told
  --log <sprite logs> FFD_SPRITE_LOG's "T <frame> <rec> <picture> <a col> <a row> <i col> <i row> <sheet w>" lines (the live game's
                      choice): each must keep the role; exit 1 on a wrong one or none drawn. --expect-fail: a canary run must fail.
"""
import glob
import os
import re
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from sprite_identity import ROOT, rgba, decode, obb_read  # noqa: E402


def stand_column(cells):
    """cells: three RGBA arrays (one row's columns 0..2), the same size. The stand's column, or None when it cannot be told."""
    h = cells[0].shape[0]
    low = [c[h * 14 // 24:, :, :] for c in cells]
    diff = lambda a, b: int((a != b).any(axis=2).sum())  # noqa: E731
    mirrored = [(i, j) for i, j in ((0, 1), (0, 2), (1, 2)) if diff(low[i], low[j][:, ::-1]) <= max(2, low[i][..., 3].astype(bool).sum() // 50)]
    if len(mirrored) == 1:
        return ({0, 1, 2} - set(mirrored[0])).pop()
    feet = []
    for c in cells:
        rows = c[h - max(1, h // 8):, :, 3] > 0
        xs = np.nonzero(rows.any(axis=0))[0]
        feet.append(int(xs.max() - xs.min() + 1) if len(xs) else 99)
    k = min(range(3), key=lambda i: feet[i])
    return k if sorted(feet)[1] > feet[k] else None


def sheets():
    table = {}
    for p in sorted(glob.glob(os.path.join(ROOT, 'assets/imode/*/sp/field_sprites/z11_*.png'))):
        m = re.search(r'z11_(\d+)(?:_pal(\d+))?\.png$', p)
        a = rgba(Image.open(p))
        # (T80, Milestone 177: every walking-sheet kind -- townspeople 48 / 64 x 72, the heroes' 80 x 144 and the 80 x 72 three-row
        # sheets (soldiers, guards, the women's jobs ...): rows 0-2 = down, up, left in both games, the walk in columns 0-2)
        if (a.shape[0], a.shape[1]) not in ((72, 48), (72, 64), (72, 80), (144, 80)):
            continue
        name = f'fldchr{int(m.group(1))}_{int(m.group(2) or 0)}'
        try:
            b = rgba(decode(obb_read(name + '.dat')))
        except Exception:
            continue
        if b.shape[0] < 150 or b.shape[1] < 150:
            continue
        im = [stand_column([a[r * 24:(r + 1) * 24, c * 16:(c + 1) * 16] for c in range(3)]) for r in range(3)]
        an = [stand_column([b[r * 50:(r + 1) * 50, c * 50:(c + 1) * 50] for c in range(3)]) for r in range(3)]
        table.setdefault(name, (im, an, os.path.relpath(p, ROOT), f'{a.shape[1]}x{a.shape[0]}'))
    return table


def main(argv):
    table = sheets()
    if '--sheets' in argv:
        # (i-mode's stand from its pixels must be column 0; Android's stand IS column 0 by field_anm.dat block 1 -- the pixels are
        # reported beside it: they agree in all rows but fldchr71's front row, whose step mirrors the stand's legs)
        told = bad = atold = aodd = same = 0
        kinds = {}
        for name, (im, an, p, kind) in sorted(table.items()):
            kinds[kind] = kinds.get(kind, 0) + 1
            for r in range(3):
                if an[r] is not None:
                    atold += 1
                    if an[r] != 0:
                        aodd += 1
                        print(f'(info) {name} row {r}: Android\'s pixels point at column {an[r]} (the anime says 0)')
                if im[r] is None:
                    continue
                told += 1
                if im[r] != 0 and im[r] == an[r]:  # (T80: both games' pixels point at the same other column -- fldchr29's caped back
                    same += 1                       # row fools the mirror test in both: the column-for-column mapping keeps the role)
                    print(f'(info) {name} row {r}: both games\' pixels point at column {im[r]}')
                elif im[r] != 0:
                    bad += 1
                    print(f'{name} row {r}: i-mode stand {im[r]} ({p})')
        print('t65 sheets by kind: ' + ', '.join(f'{k} {v}' for k, v in sorted(kinds.items())))
        print(f't65 sheets: {len(table)} walking sheets; i-mode: {told} rows told apart, {bad} with the stand elsewhere than column 0 '
              f'({same} where both games\' pixels agree on another column); '
              f'Android: {atold - aodd} of {atold} told rows column 0 by the pixels too: {"ok" if told and not bad else "FAIL"}')
        return 0 if told and not bad else 1
    if '--log' in argv:
        expect_fail = '--expect-fail' in argv
        logs = argv[argv.index('--log') + 1:]
        logs = [x for x in logs if not x.startswith('--')]
        n = bad = stand = 0
        errs = []
        seen = set()
        for path in logs:
            for line in open(path):
                f = line.split()
                if len(f) != 9 or f[0] != 'T':
                    continue
                pic, ac, ar, ic, ir = f[3], int(f[4]), int(f[5]), int(f[6]), int(f[7])
                if ac > 2 or ar > 2:
                    continue
                n += 1
                info = table.get(pic)
                # (a sheet without a told row: the rule column 0 = stand in both, which --sheets proves wherever it can be told)
                sa = 0  # (Android's stand: column 0, field_anm.dat block 1)
                si = 0 if not info or info[0][ir] is None else info[0][ir]
                if info and info[0][ir] is not None and info[0][ir] == info[1][ir]:
                    sa = si  # (T80: both games' pixels agree on the column: the role goes column for column)
                stand += ac == sa
                if (ac == sa) != (ic == si) or ar != ir:
                    bad += 1
                    key = (pic, ac, ar, ic, ir)
                    if key not in seen and len(errs) < 6:
                        seen.add(key)
                        errs.append(f'{pic}: Android cell ({ac}, {ar}) {"stand" if ac == sa else "step"} drawn as i-mode ({ic}, {ir}) '
                                    f'{"stand" if ic == si else "step"}')
        ok = n > 0 and stand > 0 and bad == 0
        print(f't65 log: {n} walking-sheet cells drawn ({stand} standing), {bad} with another role in i-mode: {"ok" if ok else "FAIL"}')
        for e in errs:
            print('  ' + e)
        if expect_fail:
            print('t65 canary: caught' if not ok else 'FAIL t65 canary: not caught')
            return 0 if not ok else 1
        return 0 if ok else 1
    print(__doc__)
    return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv))
