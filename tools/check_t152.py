#!/usr/bin/env python3
"""check_t152.py -- PHASE2.md T152 (Milestone 213) and the user's request of 2026-12-22: the shop's lists show whole rows down to the window's
bottom -- 10 buying (one column), 9 selling (two columns).

  check_t152.py LOG [--expect-fail]
      LOG = a run with FFD_T152_LOG=1: "t152: buy|sell first <i> hand <at> of <n> cells <at>:<name> ..." once per change of the drawn list.
      Gates, every line: each of the list's rows from the first cell shows ALL its cells (a cell past the list's end excepted) and nothing
      below the last row; the hand on a drawn cell; over the run: more items than fit, every item shown, in order (the first row only
      moves down), and the hand on the last item. --expect-fail: exit 0 only when a gate fails (FFD_T152_CANARY=lone / old)."""
import re, sys


def check(path):
    ok, seen, hand, firsts, n, fit = True, set(), set(), [], 0, 0
    for line in open(path, errors="replace"):
        m = re.match(r"t152: (buy|sell) first (-?\d+) hand (-?\d+) of (-?\d+) cells(.*)$", line.rstrip("\n"))
        if not m:
            continue
        rows, cols = (9, 2) if m.group(1) == "sell" else (10, 1)
        fit = rows * cols
        first, h, n = int(m.group(2)), int(m.group(3)), int(m.group(4))
        cells = [int(c.split(":")[0]) for c in re.findall(r" (\d+:[^ ][^:]*?)(?= \d+:|$)", m.group(5))]
        shown = set(cells)
        for r in range(rows):
            for at in range(first + cols * r, first + cols * r + cols):
                if at < n and at not in shown:
                    print("FAIL first %d: row %d's cell %d not drawn (%s)" % (first, r + 1, at, sorted(shown))); ok = False
        if h not in shown:
            print("FAIL first %d: the hand on %d, not a drawn cell" % (first, h)); ok = False
        if any(at >= first + fit for at in shown):
            print("FAIL first %d: a cell below the last row: %s" % (first, sorted(a for a in shown if a >= first + fit))); ok = False
        seen |= shown; hand.add(h); firsts.append(first)
    if n <= fit or not fit:
        print("FAIL the list has %d items (want more than %d)" % (n, fit)); ok = False
    if seen != set(range(n)):
        print("FAIL items never shown: %s" % sorted(set(range(n)) - seen)); ok = False
    if any(b < a for a, b in zip(firsts, firsts[1:])):
        print("FAIL the first row moved up while scrolling down"); ok = False
    if n - 1 not in hand:
        print("FAIL the hand never on the last item (%d)" % (n - 1)); ok = False
    print("t152: %d list states, %d items, all shown in whole rows: %s" % (len(firsts), n, "ok" if ok else "FAILED"))
    return ok


if __name__ == "__main__":
    ok = check(sys.argv[1])
    if "--expect-fail" in sys.argv:
        print("t152 canary: %s" % ("caught" if not ok else "NOT caught"))
        sys.exit(0 if not ok else 1)
    sys.exit(0 if ok else 1)
