#!/usr/bin/env python3
"""t86_check.py -- T86 (Milestone 178): the airship's take-off / landing frames at the display rate.

Reads FFD_SPRITE_LOG ("S <frame> <slot> <picture> I <sx> <sy> ... <x> <y>") of a 240 Hz run that boards, flies and lands. For the
airship's picture (fldchr77_*): exactly one sprite in every frame it shows; no back-step (a coordinate or the scale reversing for one
frame and going on); while the tilt changes (the scale moves) the scale changes on nearly every frame (interpolated, not tick-stepped);
both cells of i-mode's sheet are used (the spinning-propeller cell = the "blur" the playtester saw: original art, shown as it is).

usage: t86_check.py <sprite log> [--expect-fail]
"""
import sys


def main():
    path = sys.argv[1]
    expect_fail = "--expect-fail" in sys.argv[2:]
    per = {}
    for line in open(path, errors="replace"):
        w = line.split()
        if len(w) >= 19 and w[0] == "S" and w[3].startswith("fldchr77_"):
            per.setdefault(int(w[1]), []).append((float(w[5]), float(w[17]), float(w[18]), w[11]))
    frames = sorted(per)
    doubles = [f for f in frames if len(per[f]) != 1]
    sc = [per[f][0][0] for f in frames]
    xs = [per[f][0][1] for f in frames]
    ys = [per[f][0][2] for f in frames]
    cells = sorted({per[f][0][3] for f in frames})
    back = 0
    for v, tol in ((sc, 0.0005), (xs, 0.7), (ys, 0.7)):
        for i in range(1, len(v) - 2):
            d0, d1, d2 = v[i] - v[i - 1], v[i + 1] - v[i], v[i + 2] - v[i + 1]
            if d0 * d1 < 0 and abs(d0) > tol and abs(d1) > tol and (d2 * d0 > 0 or abs(d2) <= tol):
                back += 1
    # (inside a tilt change: frames whose scale differs from both neighbours' run)
    moving = stalls = 0
    for i in range(1, len(sc) - 1):
        if sc[i - 1] != sc[i + 1]:
            moving += 1
            if sc[i] == sc[i - 1] or sc[i] == sc[i + 1]:
                stalls += 1
    ok = frames and not doubles and back == 0 and moving >= 50 and stalls * 10 < moving and len(cells) >= 2
    print("t86: %d airship frames, %d with two pictures, %d back-steps, tilt %d frames (%d repeats), cells %s: %s" % (
        len(frames), len(doubles), back, moving, stalls, ",".join(cells), "ok" if ok else "FAULT"))
    if expect_fail:
        print("t86: canary %s" % ("caught" if not ok else "NOT caught"))
        return 0 if not ok else 1
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
