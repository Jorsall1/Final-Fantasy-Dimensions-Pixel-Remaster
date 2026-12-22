#!/usr/bin/env python3
"""t30_poses.py -- PHASE2.md T30 (c) (Milestone 173): "the poses i-mode composes at draw time".

(1) From the jar's own anime data (imode_anime.py reads it as the i-mode game does): every body pose of the party's and the human enemies'
    animes (entries 0:0 walk sheets, 0:1 job sheets, 0:2, 1:0) is ONE cell, drawn at one anchor -- the cell's middle column and its lowest
    row on the same spot (x = -w / 2, y = -12) --, the only exception the KO pose (a cell turned a quarter: flip 4, its own place). So i-mode
    composes no pose from parts, draws none lower, cuts none and lays no weapon over a body cell (weapons are effect layers: check_battle_art's
    "hand"). The port draws each body cell at that anchor (check_battle_art.py: one cell, the anime's; the middle; the feet on the box's row).
(2) With the user's rips (build/scratch/art/spriters/party_<hero>.png, when present): every rip cell of every hero x job block against the
    job sheet the port uses (T30's table): equal, or explained -- 'flip' (the sheet's cell mirrored: the turned-round pose), 'box' (the same
    pixels in a 16 x 24 box the ripper placed one pixel off: every pixel of the cell inside the box, none lost or added), 'variant' (at most
    5 pixels differ: a build's variant or a rip edit; i-mode's file is kept); a box one pixel off may cut the cell's edge row / column
    (the kneeling pose's hat, the Warrior's elbow: the rip lost them, i-mode's file has them). Anything else fails.
usage: t30_poses.py [--rips DIR] [--table OUT.txt]"""
import argparse
import collections
import glob
import os
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import imode_anime as A  # noqa: E402

ROOT = A.ROOT
ap = argparse.ArgumentParser()
ap.add_argument("--rips", default=os.path.join(ROOT, "build/scratch/art/spriters"))
ap.add_argument("--table")
o = ap.parse_args()
bad = []

# (1) the anime data
parts = 0
for kind, entry in ((0, 0), (0, 1), (0, 2), (1, 0)):
    cells, anims = A.imode_anime(kind, entry)
    for k, frames in enumerate(anims):
        for fr in frames:
            if len(fr) != 1: bad.append("anime %d:%d %d: a frame of %d parts" % (kind, entry, k, len(fr)))
            for cell, px, py, flip, alpha in fr:
                parts += 1
                w = cells[cell][2]
                if flip & 4:
                    if (kind, entry, k) not in ((0, 1, 9),): bad.append("anime %d:%d %d: a turned cell" % (kind, entry, k))
                    continue
                if (px, py) != (-(w // 2), -12) or alpha != 255:
                    bad.append("anime %d:%d %d: cell %d at %d,%d alpha %d (not the one anchor)" % (kind, entry, k, cell, px, py, alpha))
print("t30_poses: the anime data: %d body parts, every frame one cell at the one anchor (the KO pose turned)%s" % (parts, "" if not bad else "; %d NOT" % len(bad)))

# (2) the rips
HEROES = [("Sol", 0, "L", "m"), ("Aigis", 1, "L", "m"), ("Dusk", 2, "L", "m"), ("Sarah", 3, "L", "f"), ("Nacht", 4, "D", "m"), ("Alba", 5, "D", "f"),
          ("Diana", 6, "D", "f"), ("Glaive", 7, "D", "m")]
BASE = {"m": [30, 32, 34, 39, 36, 37, 38], "f": [31, 33, 35, 5, 36, 37, 38]}  # (T30's table: PHASE2.md T30, job_sheets.py)
LATE = {("L", "m"): [40, 42, 44, 46, 48], ("L", "f"): [123, 126, 143, 144, 145], ("D", "m"): [41, 43, 45, 47, 49], ("D", "f"): [124, 132, 135, 142, 146]}


def rip_cells(path):
    """The rip's 16 x 24 boxes (grey 115 around them, grey 190 = transparent): {(y, x): (rgb, mask)}"""
    a = np.array(Image.open(path).convert("RGB")).astype(int)
    fg = ~np.all(a == (115, 115, 115), axis=2)
    H, W = fg.shape
    out = {}
    for y in range(H):
        for x in range(W):
            if fg[y, x] and (x == 0 or not fg[y, x - 1]) and (y == 0 or not fg[y - 1, x]):
                w = h = 0
                while x + w < W and fg[y, x + w]: w += 1
                while y + h < H and fg[y + h, x]: h += 1
                if h == 24 and w == 16:
                    c = a[y:y + 24, x:x + 16]
                    out[(y, x)] = (c, ~np.all(c == (190, 190, 190), axis=2))
    return out


def sheet(k, pal):
    for p in sorted(glob.glob(os.path.join(ROOT, "assets/imode/*/sp/field_sprites/z11_%03d%s.png" % (k, "_pal%d" % pal if pal else "")))):
        im = Image.open(p).convert("RGBA")
        if im.size == (112, 48): return np.array(im).astype(int)
    return None


def explain(rgb, m, A_):
    cells = [A_[y:y + 24, x:x + 16] for y in (0, 24) for x in range(0, 112, 16)]
    for c in cells:
        if ((c[..., 3] > 127) == m).all(): return "equal"
    for c in cells:
        cm = c[..., 3] > 127
        if (cm[:, ::-1] == m).all(): return "flip"
    shifts = []
    for c in cells:
        cm = c[..., 3] > 127
        for dx in (-1, 0, 1):
            for dy in (-1, 0, 1):
                if not dx and not dy: continue
                big = np.zeros((26, 18), bool)
                big[1 + dy:25 + dy, 1 + dx:17 + dx] = cm
                win = big[1:25, 1:17]
                lost = int(cm.sum() - win.sum())
                if (win == m).all(): return "box %+d,%+d" % (dx, dy) + (" (its edge row / column cut by the box: %d px)" % lost if lost else "")
                shifts.append((int((win != m).sum()), lost, dx, dy))
    for c in cells:
        if int(((c[..., 3] > 127) != m).sum()) <= 5: return "variant"
    if shifts and min(shifts)[0] <= 5:
        d, lost, dx, dy = min(shifts)
        return "box %+d,%+d variant (%d px differ, %d cut)" % (dx, dy, d, lost)
    return None


table, tally = [], collections.Counter()
if os.path.isdir(o.rips):
    for hero, pal, grp, sex in HEROES:
        path = os.path.join(o.rips, "party_%s.png" % hero)
        if not os.path.exists(path): bad.append("no rip of %s" % hero); continue
        cl = rip_cells(path)
        rows = sorted({y for y, _ in cl if y >= 144})
        blocks = [rows[i:i + 2] for i in range(0, len(rows), 2)]
        for j, k in enumerate(BASE[sex] + LATE[(grp, sex)]):
            A_ = sheet(k, pal)
            if A_ is None or j >= len(blocks): continue
            for y in blocks[j]:
                for (yy, x), (rgb, m) in sorted(cl.items()):
                    if yy != y or not m.any(): continue
                    why = explain(rgb, m, A_)
                    tally[(why or "UNEXPLAINED").split()[0]] += 1
                    if why != "equal": table.append("%s z11_%03d set %d rip cell (%d, %d): %s" % (hero, k, pal, y, x, why or "UNEXPLAINED"))
                    if not why: bad.append("%s z11_%03d rip cell (%d, %d) unexplained" % (hero, k, y, x))
    print("t30_poses: the rips: %s" % ", ".join("%d %s" % (v, k) for k, v in sorted(tally.items())))
    if sum(tally.values()) < 1000: bad.append("only %d rip cells" % sum(tally.values()))
else:
    print("t30_poses: the rips: not here (%s); the data proof only" % o.rips)
if o.table:
    with open(o.table, "w") as f: f.write("\n".join(table) + "\n")
for b in bad[:12]: print("  " + b)
print("t30_poses: %d wrong" % len(bad))
sys.exit(1 if bad else 0)
