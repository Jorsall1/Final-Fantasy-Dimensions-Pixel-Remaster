#!/usr/bin/env python3
"""check_cursor_art.py -- Milestone 111: game/hand_cursor.cpp's art table against the data.

The Android cells (sysanm.dat block 0 cell 0: the hand; block 1 anime 1's cells 4..6: the acting member's marker) have the
sizes of the table; the i-mode rectangles of icon_all.png hold the whole picture (its pixels touch the rectangle's edges and
none lies just above, below or right of it) in every build that has the sheet.
usage: check_cursor_art.py <main.obb> <assets/imode dir> <hand_cursor.cpp>
"""
import glob
import os
import re
import struct
import sys

import obb
from PIL import Image


def main():
    pack, imode, src = sys.argv[1:4]
    d, t = bytes(obb.Obb(pack).read("sysanm.dat")), open(src, encoding="utf-8").read()
    bad = []

    def cell(block, n):
        b = struct.unpack_from("<i", d, 4 + 4 * block)[0]
        return struct.unpack_from("<5h", d, b + struct.unpack_from("<i", d, b + 4)[0] + 10 * n)
    hand = [int(x) for x in re.search(r"kHandCell\{(\d+), (\d+), (\d+), (\d+)\}", t).groups()]
    art = [[int(x) for x in g] for g in re.findall(r"\{\{(\d+), (\d+), (\d+), (\d+)\}, (\d+), (\d+)\}", re.search(r"kArt\[2\] = (.*);", t)[1])]
    if list(cell(0, 0)) != [0] + hand:
        bad.append("the hand's cell is %s" % (cell(0, 0),))
    if list(cell(0, 0)[3:]) != art[0][4:] or any(list(cell(1, k)[3:]) != art[1][4:] for k in (4, 5, 6)):
        bad.append("a cell's size differs from the table's box")
    sheets = sorted(glob.glob(os.path.join(imode, "*", "icon_all.png")))
    for f in sheets:
        im = Image.open(f).convert("RGBA")
        on = lambda x, y: 0 <= x < im.size[0] and 0 <= y < im.size[1] and im.getpixel((x, y))[3] > 0  # noqa: E731
        for x, y, w, h, _, _ in art:
            xs, ys = range(x, x + w), range(y, y + h)
            if not (any(on(i, y) for i in xs) and any(on(i, y + h - 1) for i in xs) and any(on(x, j) for j in ys) and any(on(x + w - 1, j) for j in ys)):
                bad.append("%s: (%d, %d) %dx%d is larger than its picture" % (f, x, y, w, h))
            # (left of the hand: the next icon, an 8 x 8 ring, touches it)
            if any(on(x + w, j) for j in ys) or any(on(i, y - 1) or on(i, y + h) for i in xs):
                bad.append("%s: (%d, %d) %dx%d cuts its picture" % (f, x, y, w, h))
    if not sheets:
        bad.append("no icon_all.png under " + imode)
    print("\n".join(bad))
    print("cursor art: %d cells, %d sheets, %d problems" % (len(art), len(sheets), len(bad)))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
