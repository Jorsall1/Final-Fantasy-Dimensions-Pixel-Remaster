#!/usr/bin/env python3
"""map_kinds.py -- (Milestone 198) a map's cells by chip attribute: kind (capk.dat word >> 28: 0 plain, 1 sea, 2 forest, 3 / 4
shore / peak ...) and pass mask (word & 0xff), the values FieldClass::GetReferenceMapPosition types 6 / 2 read (0x3cf424).
Found with it: the black chocobo's landing cells (common event 267 sub 0x10 lines 212-213: pass 0xf and kind 2).

usage: map_kinds.py <chapter> <map> <kind> <x> <y> [grid [R]]
  prints the counts per (layer, kind), the 15 cells of <kind> nearest (x, y) on any layer, and with "grid" layer 0's
  "<kind><pass hex>" around (x, y) (radius R, default 6; 9 = no chip). Needs build/maps.txt (ffd --dump-maps build/maps.txt).
"""
import collections
import os
import struct
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, 'tools/imode_art'))
import obb_names  # noqa: E402


def attributes():
    d, r = obb_names.entries(os.path.join(ROOT, 'orig/android/assets/main.obb'))
    o, n = r['capk.dat']
    b = d[o:o + n]
    cap = {}
    for i in range(struct.unpack_from('<I', b)[0]):
        p = struct.unpack_from('<I', b, 4 + 4 * i)[0]
        cap[i] = [struct.unpack_from('>I', b, p + 2 + 7 * c)[0] for c in range(struct.unpack_from('>H', b, p)[0])]
    return cap


def cells(ch, mid):
    """(layer, x, y) -> (kind, pass) of every chip of the map"""
    cap = attributes()
    lines = open(os.path.join(ROOT, 'build/maps.txt')).read().split('\n')
    for i, ln in enumerate(lines):
        if ln.startswith(f'map {ch} {mid} '):
            f = ln.split()
            w, h, imgs, nl = int(f[3]), int(f[4]), [int(f[5]), int(f[7])], int(f[9])
            layers = [lines[i + 1 + k].split()[2] for k in range(nl)]
            break
    else:
        sys.exit(f'map {ch} {mid} not in build/maps.txt')
    grid = {}
    for li, s in enumerate(layers):
        if s == '-':
            continue
        for y in range(h):
            for x in range(w):
                c = int(s[4 * (y * w + x):4 * (y * w + x) + 4], 16)
                im, inner = c >> 8, c & 0xff
                if im >= 2 or imgs[im] < 0:
                    continue
                blk = cap.get(imgs[im], [])
                if inner < len(blk):
                    grid[li, x, y] = (blk[inner] >> 28, blk[inner] & 0xff)
    return grid


def main():
    ch, mid, want, cx, cy = (int(a) for a in sys.argv[1:6])
    grid = cells(ch, mid)
    print(collections.Counter((k[0], v[0]) for k, v in grid.items()))
    for hit in sorted((abs(x - cx) + abs(y - cy), li, x, y, v) for (li, x, y), v in grid.items() if v[0] == want)[:15]:
        print(hit)
    if len(sys.argv) > 6 and sys.argv[6] == 'grid':
        r = int(sys.argv[7]) if len(sys.argv) > 7 else 6
        for y in range(cy - r, cy + r + 1):
            print(y, ' '.join('%d%x' % grid.get((0, x, y), (9, 0)) for x in range(cx - r, cx + r + 1)))


if __name__ == '__main__':
    main()
