#!/usr/bin/env python3
"""check_staff.py <log>... -- T181: the staff roll's names (FFD_STAFF_LOG=1) stand in the page's dark half: every line clear of the scene and of the view's
side, inside its height, no two lines touching. Exit 1 on a line that is not, or when a page wrote none."""
import re
import sys
bad = lines = 0
for f in sys.argv[1:]:
    seen = {tuple(map(int, m[:8])) + (m[8],) for m in re.findall(r'staff: page (\d+) view (\d+) (\d+) half (-?\d+) edge (-?\d+): (-?\d+) (-?\d+) (\d+) "(.*)"', open(f, errors="replace").read())}
    if not seen:
        print("no names:", f); bad += 1
    lines += len(seen)
    for t in seen:
        page, vw, vh, side, edge, x, y, w, text = t
        near = x - edge if side > 0 else edge - (x + w)
        far = vw - (x + w) if side > 0 else x
        touch = [u[8] for u in seen if u is not t and u[:5] == t[:5] and x < u[5] + u[7] + 4 and u[5] < x + w + 4 and y < u[6] + 16 and u[6] < y + 16]
        if near < 3 or far < 3 or y < 0 or y + 18 > vh or touch:
            print("page %d in %dx%d: %r: %d from the scene, %d from the side, touches %s" % (page, vw, vh, text, near, far, touch)); bad += 1
print("staff roll: %d lines, %d wrong" % (lines, bad))
sys.exit(bad > 0)
