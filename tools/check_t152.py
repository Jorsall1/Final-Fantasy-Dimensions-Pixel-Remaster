#!/usr/bin/env python3
"""check_t152.py -- PHASE2.md T152 (Milestone 213, the user's request): the shop's sell list shows SEVEN WHOLE rows.

  check_t152.py LOG [--expect-fail]
      LOG = a run with FFD_T152_LOG=1: "t152: sell first <i> hand <at> of <n> cells <at>:<name> ..." once per change of the drawn sell list.
      Gates, every line: each of the 7 rows from the first cell shows BOTH its cells (a cell past the list's end excepted) -- never a lone
      left cell -- and nothing below the seventh row; over the run: every item of the list shown, in order (the first row only moves
      down), and the hand on the last item. --expect-fail: exit 0 only when a gate fails (FFD_T152_CANARY=lone: the lone cell again)."""
import re, sys


def check(path):
    ok, seen, hand, firsts, n = True, set(), set(), [], 0
    for line in open(path, errors="replace"):
        m = re.match(r"t152: sell first (-?\d+) hand (-?\d+) of (-?\d+) cells(.*)$", line.rstrip("\n"))
        if not m:
            continue
        first, h, n = int(m.group(1)), int(m.group(2)), int(m.group(3))
        cells = [int(c.split(":")[0]) for c in re.findall(r" (\d+:[^ ][^:]*?)(?= \d+:|$)", m.group(4))]
        shown = set(cells)
        for r in range(7):
            for at in (first + 2 * r, first + 2 * r + 1):
                if at < n and at not in shown:
                    print("FAIL first %d: row %d's cell %d not drawn (%s)" % (first, r + 1, at, sorted(shown))); ok = False
        if any(at >= first + 14 for at in shown):
            print("FAIL first %d: a cell below the seventh row: %s" % (first, sorted(a for a in shown if a >= first + 14))); ok = False
        seen |= shown; hand.add(h); firsts.append(first)
    if n <= 14:
        print("FAIL the list has %d items (want more than 14)" % n); ok = False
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
