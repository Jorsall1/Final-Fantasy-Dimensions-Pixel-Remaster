#!/usr/bin/env python3
"""check_digits.py <game log> -- the battle's digits in i-mode's drawing (game/imode_sys.h).

Each "syscell: sysimg1 U V 15 15 imode X Y 8 8" line of the log (FFD_SYSCELL_LOG=1, game/imode_sys.h) names the btl_system.png cell the
game drew for an Android digit cell of sysimg1_0.dat. Every such pair must be the best match of that Android cell among all 40 i-mode cells: the digit's face
(alpha > 0, bright) of the i-mode cell at 2 x 2 against the Android cell (shifts of one pixel allowed), plus the face's colour.
Without a log: every Android cell against its best i-mode cell (the table as the game builds it: digit d of row r at (8 d, 16 + 8 r)).
Fails on a wrong pair, or on a log without any pair. Canary: FFD_DIGIT_CANARY=1 (the next digit's drawing) must fail here.
"""
import glob, os, re, sys

sys.path[:0] = [os.path.dirname(os.path.abspath(__file__))]
import numpy as np
from PIL import Image

import check_battle_art as C


def android():
    b = C.obb_read("sysimg1_0.dat")
    return np.array(Image.open(C.io.BytesIO(b)).convert("RGBA")) if b[:4] == b"\x89PNG" else np.array(C.decode(b))


def imode():
    sheets = sorted(glob.glob(os.path.join(C.ROOT, "assets/imode/*/btl_system.png")))
    if not sheets: sys.exit("check_digits: no btl_system.png under assets/imode")
    cells = {tuple(np.array(Image.open(p).convert("RGBA"))[16:48, :80].ravel()) for p in sheets}
    if len(cells) != 1: sys.exit("check_digits: the builds' digits differ")
    return np.array(Image.open(sheets[0]).convert("RGBA"))


def face(c):
    return (c[..., 3] > 0) & (c[..., :3].astype(int).sum(-1) > 200)


def score(ca, ci):
    fa, best = face(ca), 1 << 30
    for dy in (-1, 0, 1):
        for dx in (-1, 0, 1):
            best = min(best, int((fa ^ np.roll(np.roll(face(ci), dy, 0), dx, 1)).sum()))
    col = lambda c: c[..., :3][face(c)].astype(float).mean(0)
    return best + np.abs(col(ca) - col(ci)).sum() / 10


def main():
    a, im = android(), imode()
    icell = {(8 * d, 16 + 8 * r): np.kron(im[16 + 8 * r:24 + 8 * r, 8 * d:8 * d + 8], np.ones((2, 2, 1), np.uint8))
             for r in range(4) for d in range(10)}

    def best(u, v):
        return min(icell, key=lambda k: score(a[v:v + 16, u:u + 16], icell[k]))

    if len(sys.argv) > 1:
        pairs = [tuple(map(int, m.groups())) for m in re.finditer(r"^syscell: sysimg1 (\d+) (\d+) 15 15 imode (\d+) (\d+) 8 8$",
                                                                  open(sys.argv[1], errors="replace").read(), re.M)]
        if not pairs: sys.exit("check_digits: FAIL: no digit pair in " + sys.argv[1])
    else:
        pairs = [(16 * d, 16 * r, 8 * d, 16 + 8 * r) for r in range(4) for d in range(10)]
    bad = [(u, v, x, y, best(u, v)) for u, v, x, y in pairs if best(u, v) != (x, y)]
    for u, v, x, y, b in bad: print(f"check_digits: android ({u}, {v}) drawn as i-mode ({x}, {y}); its drawing is ({b[0]}, {b[1]})")
    print(f"check_digits: {len(pairs)} digit cells, {len(bad)} wrong")
    sys.exit(1 if bad else 0)


main()
