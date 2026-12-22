#!/usr/bin/env python3
"""check_shake.py -- P12 (Milestone 132): charas, ground and shake, as drawn, against the original's rule.

usage: check_shake.py LOG [--ground 0|1] [--own all|some|none] [--view 2d|3d] [--drift] [--still] [--min FRAMES]

LOG = FFD_SHAKE_LOG of a run. Its T lines hold a tick's raw records (the shake FL+0x00 / +0x10 / +0x14 / F+0xdaa4, the scroll record's +0x00, the
charas' +0x50 / +0x54 / +0x58 / +0x34 / +0x38 / +0x14; suite fieldtick compares such records with the original's, tick by tick). The rule:
    chips  @ DrawMapChips:            p - scroll(+0x28), +0x28 = +0x00 - shake when FL+0 bit 0, + a drifting layer's accumulator             (MoveScroll 0x3c908c, VERIFIED)
    charas @ 0x3bff2c..0x3c0064:      p + shake (FL+0 bit 1, or the slot's bit in F+0xdaa4) - scroll(+0x00) of its layer  (DrawChara, VERIFIED)
F / C lines hold what a frame drew: the ground, and each chara's animator. On a tick (alpha 0 / 1) both stand where the rule says, between two ticks
on the straight line; a place is a whole window pixel, so 1 pixel off is allowed against the ground's own pixel. Computed here from the raw records
only, not with the port's interpolation code. Exit 1: a place is wrong, or the run did not show what it was made for.
"""
import argparse
import sys

import numpy as np

ap = argparse.ArgumentParser()
ap.add_argument("log")
ap.add_argument("--same")  # LOG and SAME: two folders of pictures (FFD_GRID_SHOTS, the second with FFD_HIDE_CHARA), all equal
ap.add_argument("--ground", type=int)
ap.add_argument("--own", choices=["all", "some", "none"])
ap.add_argument("--view", choices=["2d", "3d"])
ap.add_argument("--drift", action="store_true")
ap.add_argument("--still", action="store_true")  # every frame counts, also without a shake (Milestone 133: the maps with a drifting layer)
ap.add_argument("--min", type=int, default=40)
o = ap.parse_args()

CELL = 32

if o.same:
    import glob
    import os

    from PIL import Image
    n = seen = most = 0
    for f in sorted(glob.glob(o.log + "/*.png")):
        a, b = (np.asarray(Image.open(p).convert("RGB")) for p in (f, o.same + "/" + os.path.basename(f)))
        k = int((a != b).any(2).sum())
        n, seen, most = n + 1, seen + (k > 0), max(most, k)
    print(f"shake check: the hidden chara shows in {seen} of {n} pictures (at most {most} pixels)")
    sys.exit(1 if seen or n < o.min else 0)


class Tick:
    def __init__(s, f):
        v = [int(x) for x in f[1:13] + f[14:16]]
        s.n, s.map, s.load, s.tilt, s.mode, s.fl, s.sx, s.sy = v[:8]
        s.bits = v[8] | v[9] << 32
        s.pos, s.look = (v[10], v[11]), (v[12], v[13])
        ax, ay, w, h = (int(x) for x in f[13].split(","))  # the MAP_SCROLL accumulator, the map's size (0: the layer does not drift)
        s.drift, s.span = w > 0, np.array([w, h])
        s.ground = np.array([(v[10] + ax) % w if w else v[10], (v[11] + ay) % h if h else v[11]], float)
        sh = np.array([s.sx, s.sy], float) * (s.fl & 1)
        if s.drift:  # (MoveScroll: (position - shake + accumulator) % size)
            s.ground = np.array([(v[10] - sh[0] + ax) % w, (v[11] - sh[1] + ay) % h], float)
        else:
            s.ground = s.ground - sh
        s.c = {}
        for t in f[16:]:
            rec, slot, x, y, ox, oy, h, px, py, layer = (int(q) for q in t.split(":"))
            s.c[rec] = (slot, x + ox, y + 16 + oy, h, x, y, px, py, layer)

    def own(s, slot):
        return 1 if s.fl & 2 or s.bits >> slot & 1 else 0

    def shake(s):
        return np.array([s.sx, s.sy], float)


def homography(dst):
    """the plane -> the window, from the four logged points"""
    a = []
    for i, (u, v) in enumerate(dst):
        x, y = (100 if i & 1 else -100), (60 if i & 2 else -60)
        a.append([x, y, 1, 0, 0, 0, -u * x, -u * y, -u])
        a.append([0, 0, 0, x, y, 1, -v * x, -v * y, -v])
    h = np.linalg.svd(np.array(a, float))[2][-1].reshape(3, 3)

    def to(p):
        q = h @ np.array([p[0], p[1], 1.0])
        return q[:2] / q[2]
    return to


prev = now = None
frames = still = drift = shaking = charas = own_seen = other_seen = ground_seen = views = bad = 0
worst = worst_g = moved = 0.0
said = 0
last = {}
fr = None
for line in open(o.log):
    f = line.split()
    if f[0] == "T":
        prev, now = now, Tick(f)
        fr = None
        continue
    if now is None or prev is None or prev.n + 1 != now.n or prev.load != now.load or prev.tilt != now.tilt:
        fr = None
        continue
    if f[0] == "F":
        v = [float(x) for x in f[1:]]
        al, k, at = v[0], v[1], np.array(v[2:4])
        mix = lambda a, b: np.asarray(a, float) * (1 - al) + np.asarray(b, float) * al
        g0, g1 = prev.shake() * (prev.fl & 1), now.shake() * (now.fl & 1)
        fr = None
        frames += 1
        active = now.mode != -1 or prev.mode != -1
        if not active and not o.still:
            continue
        if now.tilt:
            if max(abs(a - b) for a, b in zip(prev.look, now.look)) > CELL:
                continue
            want = mix(prev.look, now.look) - mix(g0, g1)
            e = float(np.abs(at - want).max()) * k
            lim = 0.01
            to = homography(np.array(v[4:]).reshape(4, 2))
        else:
            a, b = prev.ground, now.ground
            want = at if np.abs(a - b).max() > CELL else mix(a, b)  # (the drift wraps round the map: a cut)
            if now.drift:
                want = want + np.round((at - want) / now.span) * now.span  # (such a layer goes round)
            e, lim, to = float(np.abs(at - want).max()) * k, 1.01, None  # (the window's pixel grid)
        shaking += 1
        views |= 2 if now.tilt else 1
        ground_seen += bool(now.fl & 1)
        worst_g = max(worst_g, e)
        if e > lim:
            bad += 1
            if said < 8:
                said += 1
                print(f"shake: tick {now.n} alpha {al:.3f}: the ground at {at}, want {want}")
        fr = (al, k, at, mix, to, want)
    elif f[0] == "C" and fr:
        al, k, at, mix, to, cam = fr
        rec, got = int(f[1]), np.array([float(f[3]), float(f[4])])
        if rec not in prev.c or rec not in now.c:
            continue
        p, c = prev.c[rec], now.c[rec]
        if max(abs(p[i] - c[i]) for i in range(1, 8)) > CELL or (to and (p[3] or c[3])):
            continue
        # the record's place, its own shake, less the scroll without the shake
        wp = np.array([p[1], p[2]], float) + prev.shake() * prev.own(p[0])
        wc = np.array([c[1], c[2]], float) + now.shake() * now.own(c[0])
        if to:
            want = to(mix(wp - np.array(prev.look), wc - np.array(now.look)))
        else:
            want = mix(wp - np.array([0, p[3]]) - np.array(p[6:8]), wc - np.array([0, c[3]]) - np.array(c[6:8]))
            # what stands and goes with the ground keeps its place on it to the pixel
            if not now.drift and not prev.drift and p == c and prev.own(p[0]) == (prev.fl & 1) and now.own(c[0]) == (now.fl & 1):
                on = got + at
                if rec in last and last[rec][0] == (now.load, c) and np.abs(on - last[rec][1]).max() * k > 0.01:
                    bad += 1
                    if said < 8:
                        said += 1
                        print(f"shake: tick {now.n} alpha {al:.3f}: chara {f[2]} moves against the ground it stands on, {last[rec][1]} -> {on}")
                last[rec] = ((now.load, c), on)
                still += 1
            else:
                last.pop(rec, None)
            drift += now.drift
        if now.drift and not to:  # (such a layer goes round: DrawChara's place modulo the map, 0x3bffa0)
            want = want + np.round((got - want) / now.span) * now.span
        e = float(np.abs(got - want).max()) * k
        charas += 1
        if now.own(c[0]):
            own_seen += 1
        elif now.sx or now.sy:
            other_seen += 1
        moved = max(moved, float(np.abs(now.shake()).max()) * k)
        worst = max(worst, e)
        if e > 1.01:
            bad += 1
            if said < 8:
                said += 1
                print(f"shake: tick {now.n} alpha {al:.3f}: chara {f[2]} drawn at {got}, want {want}: {e:.1f} window pixels off")

print(f"shake check: {shaking} of {frames} frames in a shake (flat {bool(views & 1)}, tilted {bool(views & 2)}; up to {moved:.0f} window pixels), "
      f"{ground_seen} with the ground, {charas} charas drawn ({own_seen} shaking, {other_seen} not, {still} standing on the ground, {drift} on a drifting layer): {bad} wrong, "
      f"charas at most {worst:.2f} px off, the ground {worst_g:.2f}")
fail = []
if shaking < o.min or not charas:
    fail.append("too few frames")
if moved < 1 and not o.still:
    fail.append("nothing shook")
if o.ground is not None and (o.ground != (ground_seen > 0)):
    fail.append("the ground's flag")
if o.own and ((o.own != "none") != (own_seen > 0) or (o.own == "some") != (other_seen > 0 and own_seen > 0)):
    fail.append("the charas' flags")
if o.view and not views & (2 if o.view == "3d" else 1):
    fail.append("the view")
if o.drift and not drift:
    fail.append("no drifting layer")
if fail:
    print("shake check: not the run it should be:", ", ".join(fail))
sys.exit(1 if bad or fail else 0)
