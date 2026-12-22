#!/usr/bin/env python3
"""check_t130.py -- Milestone 192, PHASE2.md T130: A MEMBER'S BAD STATUSES TAKE TURNS WITH ITS ATB GAUGE IN THE BATTLE BAR.

Reads the "atbcell <row> <tick> gauge | icons <ids> <x0> <x1> <len> | word <msg> <w> <len>" lines (FFD_ROW_LOG, BattleGfx::StatusCell,
one per drawn frame) and checks, per party row, against the statuses the run gave (--row R:ICONS, the icons in the verified
DrawPlayerErrorStatusIcon order, empty = none):
  - a row without a bad status shows the gauge on every frame;
  - a row with some: the gauge for 60 ticks, then the icons three a turn, 36 ticks each, in that order, then the gauge again (the cycle
    repeats; the first and the last segment of the run may be cut);
  - every frame of one tick shows the same thing (the cycle goes by ticks: the same at 30 / 60 / 240 Hz);
  - the icons stay inside the gauge's cell (x0 >= 0, x1 <= len).
usage: check_t130.py <log> --row 0: --row 1:57 ... [--expect-fail]
"""
import re
import sys


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 2
    rows, expect_fail = {}, "--expect-fail" in argv
    args = [a for a in argv[2:] if a != "--expect-fail"]
    for i, a in enumerate(args):
        if a == "--row":
            r, _, ic = args[i + 1].partition(":")
            rows[int(r)] = [int(x) for x in ic.split(",") if x]
    cells = {}
    for line in open(argv[1], errors="replace"):
        m = re.match(r"^atbcell (\d+) (\d+) (gauge|icons|word)(.*)$", line.rstrip("\n"))
        if not m:
            continue
        r, t, kind, rest = int(m.group(1)), int(m.group(2)), m.group(3), m.group(4).split()
        what = "gauge" if kind == "gauge" else ("icons " + " ".join(rest[:-3]) if kind == "icons" else "word " + rest[0])
        if kind == "icons" and (float(rest[-3]) < 0 or float(rest[-2]) > float(rest[-1])):
            cells.setdefault(r, {}).setdefault("_bad", []).append("tick %d: icons outside the cell (%s)" % (t, " ".join(rest[-3:])))
        cells.setdefault(r, {}).setdefault(t, set()).add(what)
    bad = []
    for r, icons in sorted(rows.items()):
        c = cells.get(r, {})
        bad += c.pop("_bad", [])
        ticks = sorted(c)
        if len(ticks) < 150:
            bad.append("row %d: %d ticks drawn (too few)" % (r, len(ticks)))
            continue
        for t in ticks:
            if len(c[t]) != 1:
                bad.append("row %d tick %d: two things in one tick %s" % (r, t, sorted(c[t])))
        seq = [next(iter(c[t])) for t in ticks]
        segs = []  # [what, first tick, last tick]
        for t, w in zip(ticks, seq):
            if segs and segs[-1][0] == w and t == segs[-1][2] + 1:
                segs[-1][2] = t
            else:
                segs.append([w, t, t])
        groups = ["icons " + " ".join(map(str, icons[k:k + 3])) for k in range(0, len(icons), 3)]
        want = ["gauge"] + groups
        if not icons:
            if any(w != "gauge" for w in seq):
                bad.append("row %d: no bad status, yet %s" % (r, sorted(set(seq) - {"gauge"})))
            print("row %d: gauge only, %d ticks" % (r, len(ticks)))
            continue
        # the order: each segment is the next of the cycle; the inner segments' lengths 60 / 36
        at = want.index(segs[0][0]) if segs[0][0] in want else -1
        if at < 0:
            bad.append("row %d: first turn %s not in %s" % (r, segs[0][0], want))
            continue
        cycles = 0
        for k, (w, a, b) in enumerate(segs):
            if w != want[at]:
                bad.append("row %d tick %d: %s, want %s" % (r, a, w, want[at]))
                break
            n = b - a + 1
            if 0 < k < len(segs) - 1 and n != (60 if w == "gauge" else 36):
                bad.append("row %d tick %d: %s for %d ticks, want %d" % (r, a, w, n, 60 if w == "gauge" else 36))
            at = (at + 1) % len(want)
            cycles += at == 0
        print("row %d: %d turns over %d ticks, %d full cycles, order %s" % (r, len(segs), len(ticks), cycles, want))
        if cycles < 1:
            bad.append("row %d: not one full cycle" % r)
    for b in bad[:12]:
        print("FAIL", b)
    print("check_t130: %s" % ("FAILED (%d)" % len(bad) if bad else "ok"))
    if expect_fail:
        return 0 if bad else 1
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
