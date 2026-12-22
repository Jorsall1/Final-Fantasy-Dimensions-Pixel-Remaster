#!/usr/bin/env python3
"""T3 (Milestone 146): the dash, read from a run's field tick trace (FFD_FIELD_TRACE) and animator trace (FFD_FIELD_ANM_TRACE).

For the player's record (event id --id, 125) every walked cell: its ticks (+0x68, set when the cell starts), whether it ends on a cell's
centre (the grid), and per tick the walk animation's step (the animator's frame +0x88 against its speed +0x94): a cell of `len` ticks
must step walk / len times the speed (--walk, the walking ticks a cell: 6), so the feet keep step.

Prints "cells a,b,c ..." (the ticks of each cell in order), "grid N off", "anime N ticks, M bad"; exit 1 on an off-grid end or a bad step.
"""
import argparse
import struct
import sys


def f32(h):
    return struct.unpack('>f', bytes.fromhex(h))[0]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('ft')
    ap.add_argument('anm', nargs='?')
    ap.add_argument('--id', type=int, default=125)
    ap.add_argument('--walk', type=int, default=6)
    ap.add_argument('--slot', type=int, default=0, help="the player's animator slot (+0x50)")
    ap.add_argument('--map', type=int, help='only the ticks on this map')
    a = ap.parse_args()
    rows = {}  # T tick -> (x, y, w44, w68)
    for line in open(a.ft):
        if not line.startswith('T '):
            continue
        parts = line.split('|')
        head = parts[0].split()
        if a.map is not None and int(head[4]) != a.map:
            continue
        for rec in parts[2].split():
            k, _, v = rec.partition(':')
            f = v.split(',')
            if len(f) > 16 and int(f[0]) == a.id:
                rows[int(head[1])] = (int(f[12]), int(f[13]), int(f[10]), int(f[16]))
                break
    cells, off, starts = [], 0, {}
    ticks = sorted(rows)
    for i, t in enumerate(ticks):
        x, y, w44, w68 = rows[t]
        prev = rows.get(t - 1)
        if w44 == 1 and w68 > 0 and prev and (prev[0], prev[1]) != (x, y):
            cells.append(w68)
            starts[t] = w68
        if w68 > 0 and w44 == w68 and prev and (prev[0], prev[1]) != (x, y):
            if (x - 16) % 32 or (y - 16) % 32:
                off += 1
                print(f'off grid: tick {t} at ({x},{y})')
    print('cells ' + ','.join(map(str, cells)))
    print(f'grid {off} off')
    bad = n = 0
    if a.anm:
        frames = {}
        for line in open(a.anm):
            p = line.split()
            if p[0] != 'A':
                continue
            frames.setdefault(int(p[2]), {})[int(p[1]) - 1] = (int(p[4]), f32(p[5]), f32(p[6]))
        fr = frames.get(a.slot, {})
        cur = 0
        for t in ticks:
            x, y, w44, w68 = rows[t]
            if t in starts:
                cur = starts[t]
            if not cur or w44 < 2 or w44 > w68 or w68 != cur:
                continue
            if t not in fr or t - 1 not in fr or fr[t][0] != fr[t - 1][0]:
                continue
            step = fr[t][1] - fr[t - 1][1]
            want = fr[t][2] * a.walk / cur
            n += 1
            if abs(step - want) > 1e-4:
                bad += 1
                if bad <= 4:
                    print(f'anime: tick {t} cell of {cur}: step {step:g}, want {want:g}')
        print(f'anime {n} ticks, {bad} bad')
    return 1 if off or bad else 0


if __name__ == '__main__':
    sys.exit(main())
