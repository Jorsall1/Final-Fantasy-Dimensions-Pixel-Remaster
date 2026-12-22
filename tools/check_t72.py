#!/usr/bin/env python3
"""check_t72.py -- Milestone 184, PHASE2.md T72: the world map page's place list (the pad layer's view, ENHANCEMENT).

Reads the game's "menu: world map view tab T place P top S of N back B" lines (game/field_menu_view_pages.cpp: one per change) of a
walk over both tabs and checks:
  margin  (d) a list longer than its 10 rows keeps, on the way UP, the row before the hand in view (P == 0 or P > S) and the row after it
          (P == N-1 or P < S + 10); on the way DOWN it scrolls only with the hand on the bottom row (Milestone 188: the margin is Up only)
  back    (a) the list and Back are one loop: the last place -> Back -> the first place, the first place -> Back -> the last place
          (each seen on every tab the walk opens); never the last place straight to the first or back (the old skip)

  check_t72.py LOG...   exit 1 on a failure
"""
import re
import sys

VIEW = re.compile(r'^menu: world map view tab (\d+) place (-?\d+) top (\d+) of (\d+) back (\d)$')
SHOWN = 10  # (M190, C2: 10 rows above the Back button; was 11)


def check(path):
    bad, seen, prev = [], {}, None
    views = 0
    for line in open(path, errors='replace'):
        m = VIEW.match(line.strip())
        if not m:
            continue
        tab, p, top, n, back = (int(x) for x in m.groups())
        views += 1
        # (Milestone 188, THE SCROLL RULE -- UP ONLY: going up the rows above and below the hand stay in view; going down the hand reaches
        #  the bottom row before the list scrolls: no margin)
        step = p - prev[1] if prev and prev[0] == tab and prev[3] == n and not prev[4] and not back else 0
        if n > SHOWN and not back and p >= 0 and step == -1:
            if p > 0 and p <= top:
                bad.append('margin: tab %d place %d is the top row %d going up (the row above out of view)' % (tab, p, top))
            if p < n - 1 and p >= top + SHOWN - 1:
                bad.append('margin: tab %d place %d is the bottom row going up (top %d: the row below out of view)' % (tab, p, top))
        if n > SHOWN and not back and p >= 0 and step == 1 and top != prev[2] and p != top + SHOWN - 1:
            bad.append('margin: tab %d place %d: the list scrolled down before the hand reached the bottom row (top %d)' % (tab, p, top))
        if prev and prev[0] == tab and prev[3] == n and n > 1:
            pp, pb = prev[1], prev[4]
            s = seen.setdefault(tab, set())
            if not pb and back and pp == n - 1:
                s.add('last->back')
            if not pb and back and pp == 0:
                s.add('first->back')
            if pb and not back and p == 0:
                s.add('back->first')
            if pb and not back and p == n - 1:
                s.add('back->last')
            if not pb and not back and {pp, p} == {0, n - 1}:
                bad.append('back: tab %d place %d -> %d skips Back' % (tab, pp, p))
        prev = (tab, p, top, n, back)
    for tab, s in sorted(seen.items()):
        for want in ('last->back', 'back->first', 'first->back', 'back->last'):
            if want not in s:
                bad.append('back: tab %d never %s' % (tab, want))
    if not seen:
        bad.append('no world map list walked')
    return views, bad


def main():
    fails = 0
    for path in sys.argv[1:]:
        views, bad = check(path)
        for b in bad[:10]:
            print('t72: FAIL %s: %s' % (path, b))
        print('t72: %s: %d views, %d failures' % (path, views, len(bad)))
        fails += len(bad)
    print('t72: %s' % ('passed' if not fails else 'FAILED'))
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main())
