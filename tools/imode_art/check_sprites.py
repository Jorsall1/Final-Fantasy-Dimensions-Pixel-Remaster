#!/usr/bin/env python3
"""check_sprites.py -- STEP 5 "Sprites" (Milestone 173): every chara quad the live field drew (FFD_SPRITE_LOG), judged by the rules of
PHASE2.md STEP 2 / STEP 5, from the log's raw numbers only (not with the renderer's code):
  scale     one i-mode pixel = 2 x 2 Android pixels (an i-mode picture, kind I) or 1 x 1 (Android's art that stays, kind A), times the zoom
            of the verified matrix and the view's scale (the 3D view's distance): drawn side / its texels = default x zoom x scale, both sides;
  inside    the source rectangle lies in the picture and on whole texels (a scissor's cut aside: whole rows, but not a whole quad);
  whole     a 16 x 24 cell sheet of i-mode's (80 x 144, 112 x 48, 48 / 64 x 72) shows whole cells: 16 x 24, or 24 x 24 in the 80 x 144 sheets'
            last row (BodyCell's own columns) -- nothing cut off, no neighbour's pixels;
  doubled   no quad drawn twice in one frame (the same chara, picture, source and place);
  missing   no chara whose picture is not loaded ("M" lines: the chara would vanish for a frame).
Wobbling against the map is check_shake.py's (blocks shake, drift_maps: every chara at the rule's place every frame); the battle's sprites
are check_battle_art.py's (block battle_art: the same scale rule, the weapon in the hand, the monster on its row).

usage: check_sprites.py LOG... [--min-frames N] [--min-pictures N] [--need-kind I,A] [--need-zoom]
Exit 1 when a rule is broken or the runs did not show what they were made for."""
import argparse
import collections
import sys

ap = argparse.ArgumentParser()
ap.add_argument("logs", nargs="+")
ap.add_argument("--min-frames", type=int, default=60)
ap.add_argument("--min-pictures", type=int, default=1)
ap.add_argument("--need-kind", default="I")
ap.add_argument("--need-zoom", action="store_true", help="a run with the view's scale not 1 (the tilted 3D view)")
o = ap.parse_args()

DEFAULT = {"I": 2.0, "A": 1.0}
CELL_SHEETS = {(80, 144), (112, 48), (48, 72), (64, 72)}
bad, count, pictures, kinds, frames, zoomed = [], collections.Counter(), set(), set(), 0, 0


def wrong(rule, line, why):
    count["wrong " + rule] += 1
    if len(bad) < 12: bad.append("%s: %s (%s)" % (rule, why, " ".join(line[:4])))


for path in o.logs:
    seen = set()
    for raw in open(path):
        f = raw.split()
        if not f: continue
        if f[0] == "F":
            frames += 1
            seen = set()
            continue
        if f[0] == "M":
            wrong("missing", f, "chara %s's picture fldchr%s_%s is not loaded" % (f[2], f[3], f[4]))
            continue
        if f[0] != "S" or len(f) != 19: continue
        _, fr, rec, name, kind = f[:5]
        r1, r2, zx, zy, sc, u0, v0, u1, v1 = map(float, f[5:14])
        w, h, cut = int(f[14]), int(f[15]), int(f[16])
        count["quads"] += 1
        pictures.add(name)
        kinds.add(kind)
        if abs(sc - 1.0) > 0.01: zoomed += 1
        k = DEFAULT[kind]
        for r, z, axis in ((r1, zx, "x"), (r2, zy, "y")):
            if z * sc <= 1e-6: continue
            got = r / (z * sc)
            if abs(got - k) > 0.01 * k: wrong("scale", f, "%s: %.3f Android pixels a texel, the default is %g" % (axis, got, k))
        if u0 < -0.01 or v0 < -0.01 or u1 > w + 0.01 or v1 > h + 0.01: wrong("inside", f, "source %g,%g-%g,%g outside %d x %d" % (u0, v0, u1, v1, w, h))
        whole = all(abs(c - round(c)) < 0.02 for c in (u0, v0, u1, v1))
        if not cut and not whole: wrong("inside", f, "source %g,%g-%g,%g not on whole texels" % (u0, v0, u1, v1))
        if kind == "I" and (w, h) in CELL_SHEETS and not cut:
            cw, ch = round(u1 - u0), round(v1 - v0)
            ok = (cw, ch) == (16, 24) and round(u0) % 16 == 0 and round(v0) % 24 == 0
            ok = ok or ((w, h) == (80, 144) and (cw, ch) == (24, 24) and round(v0) == 120 and round(u0) in (0, 24, 48))
            if not ok: wrong("whole", f, "shows %d x %d at %g,%g of a cell sheet" % (cw, ch, u0, v0))
        key = (rec, name, tuple(f[10:14]), f[17], f[18])
        if key in seen: wrong("doubled", f, "drawn twice in frame %s" % fr)
        seen.add(key)

for b in bad: print("  " + b)
need = []
if frames < o.min_frames: need.append("only %d frames" % frames)
if len(pictures) < o.min_pictures: need.append("only %d pictures" % len(pictures))
for k in filter(None, o.need_kind.split(",")):
    if k not in kinds: need.append("no picture of kind %s" % k)
if o.need_zoom and not zoomed: need.append("no quad at another view scale")
wrongs = sum(v for k, v in count.items() if k.startswith("wrong"))
print("check_sprites: %d frames, %d quads, %d pictures (%s), %d at another view scale; %d wrong%s%s" % (
    frames, count["quads"], len(pictures), ",".join(sorted(kinds)), zoomed, wrongs,
    "".join(" [%s %d]" % (k[6:], v) for k, v in sorted(count.items()) if k.startswith("wrong")), ("; " + "; ".join(need)) if need else ""))
sys.exit(1 if wrongs or need else 0)
