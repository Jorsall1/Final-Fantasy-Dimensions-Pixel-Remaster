#!/usr/bin/env python3
"""T144 (Milestone 204): the Item page shows the hand on Use from its FIRST drawn frame, every opening.

Reads ffd logs run with FFD_MENU_PLACE=1. The place log prints a page's frame only when it differs from that page's last one, so the
opening's first frame is either the next logged "place: 3.x" frame (checked) or, when none is logged before the first item command,
the page's last logged frame (it was drawn again unchanged: its hand is checked). The hand on Use = "hand 16 4". Needs >= 3 openings."""
import re
import sys

USE = ('16', '4')


def check(path):
    hand3 = None        # the last logged page-3 frame's hand
    cur = None          # the page of the frame being read
    pending = False     # an Item opening whose first frame is not seen yet
    opens, bad = 0, []
    frame = '?'
    for ln in open(path, errors='replace'):
        if ln.startswith('menu: Item page ('):
            if pending:
                bad.append('opening without a frame')
            pending = True
            opens += 1
            continue
        if pending and ln.startswith('menu: item command') and 'commands open' not in ln:
            # (no new page-3 frame before the first key: the opening drew the last logged page-3 frame again)
            if hand3 != USE:
                bad.append(f'opening drew the last page-3 frame again: hand {hand3}')
            pending = False
            continue
        m = re.match(r'place: (\d+)\.\d+ frame (\d+)', ln)
        if m:
            cur, frame = m.group(1), m.group(2)
            continue
        m = re.match(r'place: (\d+)\.\d+ hand (\S+) (\S+)', ln)
        if m and m.group(1) == '3':
            hand3 = (m.group(2), m.group(3))
            if pending:
                pending = False
                if hand3 != USE:
                    bad.append(f'frame {frame}: hand {hand3[0]},{hand3[1]}')
    return opens, bad


def main():
    ok = True
    for p in sys.argv[1:]:
        o, b = check(p)
        if o < 3 or b:
            ok = False
            print(f't144: {p}: {o} openings; not on Use: {b[:3]}')
    print('t144: ok' if ok else 't144: FAIL')
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main())
