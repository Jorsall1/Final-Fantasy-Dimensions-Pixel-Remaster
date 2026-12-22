#!/usr/bin/env python3
"""check_bar_outline.py SHOT.png --scale S --frames N -- the battle bar's outlines whole (PHASE2.md T110 (7), Milestone 193: "make sure there's
no pixelation in the menu outline"). The game draws every window with i-mode's box (game/imode_window: 3 frame lines of one i-mode px each,
grey 180 / white 248 / grey 120 from the outside in; two neighbours share one such border). In the bar of SHOT (S screen px per i-mode px):
  - the top and bottom frame's white line run unbroken from the first frame column to the last (no notch where two windows meet);
  - exactly N full-height frame columns (a command turn: 4 = left | enemy / command | command / party | right; no command list, or a list
    page in the bar: 3 -- the enemy window runs over the command window's place as ONE window, no dividing line);
  - every frame column whole: its grey 180 left of it and grey 120 right of it on every row between the top and bottom frames;
  - no leftover: no other column inside the bar holds a vertical white run longer than 12 i-mode px (letters are at most 9 tall).
Exit 1 on any failure. Canary (run_tests.sh block t193): FFD_ROW_CANARY=lineleft (the command window's left frame left behind in the
merged window) -> must fail.
"""
import argparse
import sys
from PIL import Image

WHITE, LIGHT, DARK = (248, 248, 248), (180, 180, 180), (120, 120, 120)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("shot")
    ap.add_argument("--scale", type=int, default=2)
    ap.add_argument("--frames", type=int, required=True)
    a = ap.parse_args()
    im = Image.open(a.shot).convert("RGB")
    W, H = im.size
    px = im.load()
    S = a.scale
    bad = []
    rows = [y for y in range(H // 2, H) if sum(px[x, y] == WHITE for x in range(W)) > W * 0.9]
    if len(rows) < 2:
        print("check_bar_outline: %s: no bar frame found: FAILED" % a.shot)
        return 1
    top, bot = rows[0], rows[-1]
    inner = range(top + 3 * S, bot - 3 * S + 1)  # (the box's corner pieces reach 2 i-mode px under the top line)
    cols = [x for x in range(W) if sum(px[x, y] == WHITE for y in inner) >= len(inner) * 0.95]
    lines = []
    for x in cols:
        if lines and x - lines[-1][-1] == 1:
            lines[-1].append(x)
        else:
            lines.append([x])
    if len(lines) != a.frames:
        bad.append("%d frame columns at x %s, want %d" % (len(lines), [l[0] for l in lines], a.frames))
    for l in lines:
        x0, x1 = l[0], l[-1]
        for y in inner:
            if x0 - 1 >= 0 and px[x0 - 1, y] != LIGHT:
                bad.append("frame column x %d: row %d left of it %s, not grey 180" % (x0, y, px[x0 - 1, y]))
                break
            if x1 + 1 < W and px[x1 + 1, y] != DARK:
                bad.append("frame column x %d: row %d right of it %s, not grey 120" % (x0, y, px[x1 + 1, y]))
                break
    near = set()
    for l in lines:
        near.update(range(l[0] - 2 * S, l[-1] + 2 * S + 1))
    if lines:
        for y in (top, bot):  # (the box's own corners -- where a frame column crosses the line -- are the routine's drawing)
            gaps = [x for x in range(lines[0][0], lines[-1][-1] + 1) if px[x, y] != WHITE and x not in near]
            if gaps:
                bad.append("the %s frame line broken at x %s" % ("top" if y == top else "bottom", gaps[:6]))
    for x in range(W):
        if x in near:
            continue
        run = best = 0
        for y in inner:
            run = run + 1 if px[x, y] == WHITE else 0
            best = max(best, run)
        if best > 12 * S:
            bad.append("a white line left behind at x %d (%d i-mode px tall)" % (x, best // S))
            break
    for b in bad[:8]:
        print("FAIL", a.shot, b)
    print("check_bar_outline: %s: %d frame columns, bar rows %d..%d: %s" % (a.shot, len(lines), top, bot, "FAILED (%d)" % len(bad) if bad else "ok"))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
