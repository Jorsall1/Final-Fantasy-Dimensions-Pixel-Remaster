#!/usr/bin/env python3
"""check_sky.py -- the i-mode sky over the tilted maps blends into the haze (PHASE2.md T2, Milestone 125).

check_sky.py <run's log> <sky picture feimg3_<p>> <fog word> [least number of pictures with a sky]

The run: FFD_SKY_LOG=1 (a "sky:" line for every drawn sky) and FFD_SKY_EMPTY=1 (no clouds), with screenshots. For each picture, per window row the
middle colour of the view (the median of the means of blocks 8 i-mode pixels wide: a castle, the hero or the mini map does not count):
  (1) no step between two neighbouring rows, from the top to just below the row where the ground begins, is larger than the sky picture's own largest;
  (2) above the fade each row is the row of the picture it must be: the horizon's row is the last one, moved down by the rows hidden above the view,
      50 at most (a view taller than the picture: its first row);
  (3) in the last row over the ground the colour is the map's fog word.
"""
import re
import sys

import numpy as np
from PIL import Image

DOWN, ROWS = 50, 160


def rows_of(a, px=1):
    w = 8 * px  # (whole i-mode pixels: the picture is dithered)
    n = a.shape[1] // w
    return np.median(a[:, :n * w].reshape(a.shape[0], n, w, 3).mean(2), axis=1)


def main():
    log, pic, word = sys.argv[1], sys.argv[2], int(sys.argv[3], 16)
    least = int(sys.argv[4]) if len(sys.argv) > 4 else 1
    own = rows_of(np.asarray(Image.open(pic).convert("RGB")).astype(float))
    limit = np.abs(np.diff(own, axis=0)).max() + 0.75  # (the screen's whole numbers)
    fog = np.array([word >> 16 & 255, word >> 8 & 255, word & 255], float)
    sky, seen, bad, worst, tilts = None, 0, [], 0.0, set()
    for line in open(log, errors="replace"):
        if line.startswith("sky: "):
            sky = line.split()[1:]
        m = re.match(r"screenshot: (\S+) ", line)
        if not m or not sky:
            continue
        tilt, horizon, end, _, scale, y0, f = int(sky[0]), float(sky[1]), float(sky[2]), int(sky[3]), float(sky[4]), int(sky[5]), sky[6]
        sky = None  # (a later picture needs a line of its own)
        seen += 1
        tilts.add(tilt)
        name = "%s (tilt %d)" % (m[1].split("/")[-1], tilt)
        a = rows_of(np.asarray(Image.open(m[1]).convert("RGB")).astype(float), round(2 * scale))[y0:]
        if int(f, 16) != word:
            bad.append("%s: fog word %s, want %08x" % (name, f, word))
        last = round(end * scale)
        steps = np.abs(np.diff(a[:last + 3], axis=0)).max(1)
        worst = max(worst, steps.max(initial=0))
        if steps.max(initial=0) > limit:
            bad.append("%s: a step of %.1f at row %d, the picture's own largest is %.1f" % (name, steps.max(), steps.argmax(), limit))
        top = np.floor(horizon + 4) - 2 * ROWS
        top += 2 * min(max(np.floor(-top / 2), 0), DOWN)
        for y in range(0, int((horizon - 13) * scale)):
            r = min(max(int(np.floor(((y + 0.5) / scale - top) / 2)), 0), ROWS - 1)
            if np.abs(a[y] - own[r]).max() > 1.5:
                bad.append("%s: row %d is %s, the picture's row %d is %s" % (name, y, a[y].round(), r, own[r].round()))
                break
        at = max(last - 1, 0)
        if np.abs(a[at] - fog).max() > 3:
            bad.append("%s: %s in the last row over the ground (row %d), the fog is %s" % (name, a[at].round(), at, fog))
    for b in bad[:8]:
        print("check_sky: " + b)
    if seen < least:
        bad.append("")
        print("check_sky: %d pictures with a sky, want %d" % (seen, least))
    print("check_sky: %d pictures, tilts %s, largest step %.1f of %.1f, %d wrong" % (seen, " ".join(map(str, sorted(tilts))), worst, limit, len(bad)))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
