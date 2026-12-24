#!/usr/bin/env python3
"""check_beams.py <log> -- T184: a run's FFD_BEAM_LOG lines. While the beam's near end stands still at its caster (it does not fly away), it is drawn within
8% of the view (a mark at launch: 97 of 1707) of a flash of the same sheet; an end that lay off the original's 640 wide screen by 60 or more lies off the view. Exit 1 otherwise."""
import collections
import sys
stars, same, last, held, bad, n = collections.deque(maxlen=60), 0, None, 0, [], 0
for line in open(sys.argv[1], errors="replace"):
    w = line.split()
    if line.startswith("beam star "):
        stars.append(float(w[2]))
    elif line.startswith("beam ends "):
        a, c, was_a, was_c, view = float(w[2]), float(w[3]), float(w[5]), float(w[6]), float(w[8])
        n += 1
        same = same + 1 if was_a == last else 0
        last = was_a
        if same >= 4 and 0 <= was_a <= 640 and stars:
            held += 1
            gap = min(abs(a - s) for s in stars)
            if gap > 0.08 * view:
                bad.append("the beam starts %.0f units from its flash" % gap)
        for x, was in ((a, was_a), (c, was_c)):
            if (was <= -60 and x > 0.5) or (was >= 700 and x < view - 0.5):
                bad.append("an end at %.0f is inside the view of %.0f" % (x, view))
for b in sorted(set(bad))[:4]:
    print("BAD " + b)
print("beams: %d drawn, %d standing at the caster, %d bad" % (n, held, len(bad)))
sys.exit(1 if bad or not n else 0)
