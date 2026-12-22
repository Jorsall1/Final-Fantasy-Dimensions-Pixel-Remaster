#!/usr/bin/env python3
"""check_t113.py -- no bare frame after A on a choice (PHASE2.md T113 (a), Milestone 182).

<run log> has "choice: picked N -> line L tick T"; <cover log> (FFD_COVER_LOG) one line a frame: tick, fraction, brightness, spread, ...,
the flags token ("w" = a window drawn, "m" = the menu) and "menu:..." while the menu is open. After each pick at tick T, the frames up to
the first one that is black all over (spread <= 6, brightness < 2), the menu's, or a window's again: when that end comes within LIMIT
ticks, every frame between must draw a window (the held dialogue) -- a frame without one is the flash. A pick that leads on to the bare
play (no end in LIMIT ticks: "Leave") has no rule. Prints the picks and how each ended.

usage: check_t113.py [--expect-fail] <run log> <cover log> [<run log> <cover log> ...]
"""
import re
import sys

LIMIT = 30


def frames(path):
    out = []
    for line in open(path, errors="replace"):
        w = line.split()
        if len(w) < 5 or not line.endswith("\n"):
            continue
        flags = next((x for x in reversed(w) if x.endswith(".") and not x.startswith("menu:")), ".")
        menu = any(x.startswith("menu:") for x in w)
        out.append((int(w[0]), w[1], float(w[2]), int(w[3]), "w" in flags, menu or "m" in flags))
    return out


def check(run, cover):
    picks = [int(m.group(1)) for m in re.finditer(r"choice: picked -?\d+ -> line -?\d+ tick (\d+)", open(run, errors="replace").read())]
    fr = frames(cover)
    res = []
    for t in picks:
        seq = [f for f in fr if t < f[0] <= t + LIMIT]
        bare, end = [], None
        for f in seq:
            black = f[3] <= 6 and f[2] < 2.0
            if black or f[5] or (f[4] and bare):
                end = "black" if black else "menu" if f[5] else "window"
                break
            if not f[4]:
                bare.append("%d.%s" % (f[0], f[1][2:]))
        res.append((t, end, bare if end else []))
    return res


def main():
    argv = sys.argv[1:]
    expect = "--expect-fail" in argv
    paths = [a for a in argv if not a.startswith("--")]
    total, picks, ends = 0, 0, {}
    for run, cover in zip(paths[::2], paths[1::2]):
        for t, end, bare in check(run, cover):
            picks += 1
            ends[end or "play"] = ends.get(end or "play", 0) + 1
            total += len(bare)
            if bare and not expect:
                print("t113: %s: pick at tick %d -> %s, %d bare frames first %s" % (run.rsplit("/", 1)[-1], t, end, len(bare), " ".join(bare[:4])))
    print("check_t113: %d picks (%s), %d bare frames" % (picks, ", ".join("%s %d" % kv for kv in sorted(ends.items())), total))
    if picks == 0:
        return 1
    return (total == 0) if expect else (total > 0)


if __name__ == "__main__":
    sys.exit(int(main()))
