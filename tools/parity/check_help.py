#!/usr/bin/env python3
"""check_help.py -- T15: a story scene without its "How to play" page ends as the same scene with the page opened and closed.

usage: check_help.py <page's map> <trace with the page> <trace without it>    (FFD_FIELD_TRACE files, game/field_scene.cpp)
Both runs leave the page's map; at the first ticks on the next map every flag and variable (FieldClass+0xe464..+0xf2cc) and the
map number are equal, and the scene without the page takes fewer ticks."""
import sys


def run(path, page_map):
    """[(tick, map, {offset: value})] from the page's map on; the index of the first tick after it."""
    v, out, tick, m, cut = {}, [], 0, 0, None
    for line in open(path, errors="replace"):
        w = line.split()
        if line[0] == "T":
            tick, m = int(w[1]), int(w[4])
        elif line[0] == "V":
            for x in w[1:]:
                k, n = x.split(":")
                v[int(k)] = int(n)
            if m == page_map or out:
                if out and cut is None and m != page_map:
                    cut = len(out)
                out.append((tick, m, {k: n for k, n in v.items() if n}))
    return out, cut


def main():
    page_map = int(sys.argv[1])
    (a, i), (b, j) = run(sys.argv[2], page_map), run(sys.argv[3], page_map)
    if i is None or j is None:
        sys.exit("check_help: FAILED -- the run %s never leaves map %d" % ("with the page" if i is None else "without the page", page_map))
    for d in range(6):
        (_, ma, va), (_, mb, vb) = a[i + d], b[j + d]
        diff = {k: (va.get(k, 0), vb.get(k, 0)) for k in set(va) | set(vb) if va.get(k) != vb.get(k)}
        if ma != mb or diff:
            sys.exit("check_help: FAILED -- tick %d on map %d / %d: %s" % (d, ma, mb, diff))
    la, lb = a[i][0] - a[0][0], b[j][0] - b[0][0]
    if lb >= la:
        sys.exit("check_help: FAILED -- %d ticks with the page, %d without" % (la, lb))
    print("check_help: map %d -> %d: %d flag / variable words equal, %d ticks with the page, %d without" % (page_map, a[i][1], len(a[i][2]), la, lb))


main()
