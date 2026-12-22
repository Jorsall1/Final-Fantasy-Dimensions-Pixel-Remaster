#!/usr/bin/env python3
"""t83_check.py -- T83 (Milestone 178): no window-less moment between two dialogue windows.

Reads FFD_COVER_LOG frame logs ("<tick> <fraction> <brightness> <spread> <main mode> ... <marks>": the last word's "w" = a message
window was drawn in that frame). A gap = frames without "w" between two frames with it, at most LIMIT ticks long, while the field's
mode stays main_main (0x20000 / 0x20101: a fade, a menu or a battle in between is not a gap). Prints the windowed frames and the gaps.

usage: t83_check.py [--expect-gap] [--any] <cover log> ...   (--expect-gap: the canary; exit 0 only when a gap is found;
       --any: a log may hold no window at all -- run_tests.sh's run() checks every flash-checked run with it)
"""
import sys

LIMIT = 3


def gaps(path):
    rows = []
    for line in open(path, errors="replace"):
        w = line.split()
        if len(w) < 6 or not line.endswith("\n"):
            continue
        rows.append((int(w[0]), w[1], "w" in w[-1], w[5]))
    out, run, seen_w, win = [], [], False, 0
    for tick, frac, has_w, mode in rows:
        if has_w:
            win += 1
            if seen_w and run and run[-1][0] - run[0][0] < LIMIT and all(m.startswith("20") for _, _, m in run):
                out.append((run[0][0], run[0][1], len(run)))
            run, seen_w = [], True
        elif seen_w:
            run.append((tick, frac, mode))
    return win, out


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    expect = "--expect-gap" in sys.argv
    found = 0
    for p in args:
        win, g = gaps(p)
        found += len(g)
        print("t83: %s: %d frames with a window, %d gaps%s" % (p, win, len(g), "".join(" [tick %d+%s, %d frames]" % x for x in g[:4])))
        if win < 10 and not expect and "--any" not in sys.argv:
            print("t83: too few windowed frames")
            return 1
    if expect:
        print("t83: canary %s" % ("caught" if found else "NOT caught"))
        return 0 if found else 1
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main())
