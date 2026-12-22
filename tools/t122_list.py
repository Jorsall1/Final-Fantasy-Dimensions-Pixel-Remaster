#!/usr/bin/env python3
"""T122 (Milestone 194): every formation whose battle scripts show a message (bsc.dat ops 12 top / 15 bottom).

Walks each formation's scripts statically with battle_sweep.py's walker (the formation's own script = form.bin's turn id, and its
monsters' scripts, kind 0) and prints, per formation, the message words its reachable ops 12 / 15 name.
usage: t122_list.py <main.obb> [--first]   (--first: one formation per distinct message set, the run list of block t122)
Output lines: "t122: chapter C formation F script S op OP msg W" and a last line "t122: N formations, M scripts, K messages".
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [os.path.join(HERE, 'parity')]
import battle_sweep as bs  # noqa: E402
import obb  # noqa: E402


def main(argv):
    pack = obb.Obb(argv[1])
    form, bsc = bs.formations(pack.read('form.bin')), pack.read('bsc.dat')
    be = lambda at: struct.unpack_from('>h', bsc, at)[0]
    cache = {}

    def msgs(sid):
        if sid not in cache:
            seen, _ = bs.walk(bsc, bs.entries(bsc, 0, sid))
            cache[sid] = sorted({(op, be(p + 1)) for p, op in seen.items() if op in (12, 15)})
        return cache[sid]

    rows, sets = [], {}
    for c, f, turn, mons in form:
        found = []
        for sid in ([turn] if turn > 0 else []) + [m for m in mons if m >= 0]:
            found += [(sid, op, w) for op, w in msgs(sid)]
        if found:
            rows.append((c, f, found))
            sets.setdefault(tuple(sorted({(op, w) for _, op, w in found})), (c, f))
    first = '--first' in argv
    for c, f, found in rows:
        if first and sets.get(tuple(sorted({(op, w) for _, op, w in found}))) != (c, f):
            continue
        for sid, op, w in sorted(set(found)):
            print('t122: chapter %d formation %d script %d op %d msg %d' % (c, f, sid, op, w))
    print('t122: %d formations, %d message sets, %d messages' % (len(rows), len(sets), len({w for _, _, fd in rows for _, _, w in fd})))


if __name__ == '__main__':
    sys.exit(main(sys.argv))
