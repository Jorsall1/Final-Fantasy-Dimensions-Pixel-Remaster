#!/usr/bin/env python3
"""T42 (Milestone 158): no flash of a whole page before it is typed out.

Reads a run's FFD_T42_LOG lines ("t42: frame state S page P of #N typed T budget B first '...'"), one per drawn frame of the field's
message window. For each page of each message (#N, P) that is typed out (T = 1, state 3), its first drawn frame must draw no letter
or the letters typed so far (B >= 0) -- never the whole page (B = -1) before the typing starts: the frame-by-frame flash the user saw
when a long message opened its second box. Prints one line per run; exit 1 on a flash or when no page change was seen.
"""
import re
import sys


def main():
    bad, pages, changes = [], set(), 0
    last = None
    for path in sys.argv[1:]:
        for line in open(path, errors='replace'):
            m = re.match(r"^t42: frame state (\d+) page (\d+) of #(\d+) typed (\d) budget (-?\d+)", line)
            if not m:
                continue
            state, page, serial, typed, budget = (int(x) for x in m.groups())
            key = (path, serial, page)
            if last and last[0] == path and last[1] == serial and last[2] != page:
                changes += 1
            last = key
            if typed != 1 or state != 3 or key in pages:
                continue
            pages.add(key)
            if budget == -1:
                bad.append(f'{path}: #{serial} page {page}: the whole page drawn before its typing')
    print(f't42: {len(pages)} typed pages, {changes} page changes inside a message, {len(bad)} flashes')
    for b in bad[:5]:
        print('  ' + b)
    return 1 if bad or not changes else 0


if __name__ == '__main__':
    sys.exit(main())
