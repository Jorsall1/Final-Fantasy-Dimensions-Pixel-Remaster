#!/usr/bin/env python3
"""check_t93.py -- T93 (Milestone 180): L / R on the Status, Equipment, Ability and Job pages always head a member.

  check_t93.py LOG SLOTS N
      LOG: a run whose replay opens Status, Equipment, Ability and Job in that order on the party's first member and presses L N times,
      then R N times ("menu: head page P slot S NAME", NAME "none" for an empty head). SLOTS: the party's filled slots (e.g. 0,2,3,5).
      Each page's slots must follow the verified GetNextMemberPos (0x3e708c: Mod8, the 8 slots scanned in the key's direction): L the
      previous filled slot, R the next, both wrapping; and every head names a member.
Canary: FFD_T93_CANARY=five (the menu's members from 5 slots, as before) -> a slot past 4 heads nobody -> fails."""
import re
import sys


def main(argv):
    if len(argv) != 4:
        print(__doc__)
        return 2
    log, slots, n = argv[1], sorted(int(x) for x in argv[2].split(",")), int(argv[3])
    got = {}
    bad = []
    for line in open(log, errors="replace"):
        m = re.match(r"menu: head page (\d+) slot (\d+) (.+)$", line.strip())
        if m:
            got.setdefault(int(m.group(1)), []).append(int(m.group(2)))
            if m.group(3) == "none":
                bad.append("page %s slot %s: an empty head" % (m.group(1), m.group(2)))
    want, s = [], slots[0]
    for _ in range(n):
        s = slots[(slots.index(s) - 1) % len(slots)]
        want.append(s)
    for _ in range(n):
        s = slots[(slots.index(s) + 1) % len(slots)]
        want.append(s)
    for page in (6, 5, 2, 1):
        if got.get(page) != want:
            bad.append("page %d: slots %s, want %s" % (page, got.get(page), want))
    for b in bad[:10]:
        print("FAIL t93: " + b)
    print("t93 %s: slots %s, L / R x %d on Status, Equipment, Ability, Job: %s" % (log.split("/")[-1], argv[2], n, "FAILED" if bad else "passed"))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
