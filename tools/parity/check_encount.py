#!/usr/bin/env python3
"""The battle transition "New" (T1) frame by frame against the original's formulas: usage: check_encount.py LOG [ANDROID_LOG]
LOG = FFD_ENCOUNT_LOG of a run with the i-mode art, ANDROID_LOG = of the same run with --android-art (must be the same, pictures too).
FieldClass::DrawEncountEffect @ 0x3c13fc: zoom 1 + 0.6 t + 0.8 |sin(360 t)| about the middle of the screen, the hero alone on top with
flag 2, white 255 (tick - start) / (length - start) with flag 8; kinds 2 / 3 play the battle pack's effects 6 / 0x2c, 0x2d (their draw:
emu_efc) on the 640 x 384 screen, which covers the whole view."""
import math, re, sys

CLASSIC = "--classic" in sys.argv  # (T140: a Classic run's log; its lines are checked for their ticks only)


def lines(path):
    return [l.rstrip("\n") for l in open(path) if l.strip()]


def check(path):
    bad, kinds, pictures, ticks = [], set(), 0, set()
    for l in lines(path):
        head, *quads = l.split(" | ")
        c = re.match(r"classic (\d+) (\d+) (\d+)$", head)
        if c and CLASSIC:  # (T140: the Classic look, its ticks only: below)
            kinds.add(int(c[1])), ticks.add((int(c[1]), int(c[2])))
            if int(c[2]) < 1: bad.append("kind %s: the effect drawn at tick 0 -- outside SceneDraw's 0x40002 (T140)" % c[1])
            continue
        m = re.match(r"new (\d+) (\d+) (\d+) (\d+) (\d+) alpha (\S+) view (\S+) (\S+) map (\S+) at (\S+) (\S+) hero (\d) fill (\S+) efc (\d)(?: cover (\S+) (\S+) (\S+))?$", head)
        if not m:
            bad.append("not the New transition: " + head[:60])
            continue
        kind, tick, length, start, flags = map(int, m.groups()[:5])
        alpha, vw, vh, zoom, x, y = map(float, m.groups()[5:11])
        kinds.add(kind), ticks.add((kind, tick))
        # (T140, M201: SceneDraw draws the effect in mode 0x40002 only, whose step counts +0xfb90 up first: never at 0)
        if tick < 1: bad.append("kind %d: the effect drawn at tick 0 -- outside SceneDraw's 0x40002 (T140)" % kind)

        def at(t):
            deg = int(t * 360 / length)
            return 1 + 0.6 * t / length + 0.8 * abs(math.sin(math.radians(deg)))
        want = at(max(0, tick - 1)) * (1 - alpha) + at(tick) * alpha
        if abs(want - zoom) > 2e-3: bad.append("kind %d tick %d: map zoom %.4f, the original's %.4f" % (kind, tick, zoom, want))
        if abs(x - vw / 2 * (1 - zoom)) > 0.05 or abs(y - vh / 2 * (1 - zoom)) > 0.05: bad.append("kind %d tick %d: zoomed about another point" % (kind, tick))
        fill = None if m[13] == "none" else int(m[13], 16)  # (T140, M201: "none" = no fill drawn; full white is ffffffff)
        white = 255 * (tick - start) // (length - start) if flags & 8 and tick > start else None
        if (None if white is None else 0xffffff00 | min(255, white)) != fill: bad.append("kind %d tick %d: fill %s, the original's white %s" % (kind, tick, m[13], white))
        if kind < 2 and m[14] != "0": bad.append("kind %d has an effect" % kind)
        if zoom < 1: bad.append("kind %d tick %d: the map does not cover the view" % (kind, tick))
        if m[15]:  # the effect's 640 x 384 screen: over the whole view, in its middle
            k, cx, cy = map(float, m.groups()[14:17])
            if 640 * k < vw - 0.1 or 384 * k < vh - 0.1 or abs(cx + 320 * k - vw / 2) > 0.1 or abs(cy + 192 * k - vh / 2) > 0.1:
                bad.append("kind %d tick %d: the effect does not cover the view" % (kind, tick))
        for q in quads:
            p = q.split()
            pictures += 1
            if not p[0].endswith(".dat"): bad.append("kind %d tick %d: the transition's picture is %s, not Android's" % (kind, tick, p[0]))
    return bad, kinds, pictures, ticks


def main():
    argv = [a for a in sys.argv if a != "--classic"]
    bad, kinds, pictures, ticks = check(argv[1])
    if len(argv) > 2 and lines(argv[1]) != lines(argv[2]):
        n = next((i for i, (a, b) in enumerate(zip(lines(argv[1]), lines(argv[2]))) if a != b), -1)
        bad.append("line %d differs from the run with Android's art" % n)
    if not ticks: bad.append("no transition drawn")
    for k in kinds:
        if k >= 2 and not pictures and not CLASSIC: bad.append("kind %d: no picture of its effect" % k)
    for b in bad[:6]: print("  " + b)
    print("check_encount: %d ticks, kinds %s, %d pictures; %d wrong" % (len(ticks), sorted(kinds), pictures, len(bad)))
    return bool(bad)


sys.exit(main())
