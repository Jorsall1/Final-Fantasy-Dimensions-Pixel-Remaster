#!/usr/bin/env python3
"""emu_spar.py -- a replay's physical damage against the original's range (Milestone 67).

The port, run with FFD_DUMP_PHYS=<dump>, appends one record per
BattleClass::CalcPhysicAttackDmg call (game/battle_system.cpp DumpPhysCall):
the src / dst BTLACT offsets, the power, the BattleClass image and the 24
MEMBER_STATUS images. This tool boots the original game data under unicorn
(emu_core.Emu.boot), loads each record into the emulated BattleClass /
roster (the BTLACT +0x8 member pointers relocated) and runs the original
CalcPhysicAttackDmg @ 0x39eb9c twice, with every GameClass::Rand(n) pinned to
0 and to n - 1: the damage range of that call. It then checks the replay
log's "battle: A -> B: n" lines, in order, against the records' ranges (the
line is the HP change, so a killing blow -- the line before "B down" -- may be
below the minimum).

usage: emu_spar.py <libjniproxy.so> <main.obb> <dump> <log> [--canary]
--canary moves the first logged hit to its range's maximum + 1 and must fail.
Exit 1 on any hit outside its range or a record / line count mismatch.
"""
import re
import struct
import sys

import emu_core

G = emu_core.GAME
B = G + 0x44D90
ROSTER = G + 0x1A180
MEMBER = 0x4C4
BATTLE_SIZE = 0x8BD0
ACT0, ACT_SIZE, ACTS = 0x1A8, 0x840, 13
RAND = 0x3EC754
CALC = "_ZN11BattleClass19CalcPhysicAttackDmgER6BTLACTS1_i"


def records(path):
    data = open(path, "rb").read()
    size = 24 + BATTLE_SIZE + 24 * MEMBER
    if len(data) % size:
        raise SystemExit("emu_spar: %s is not a whole number of records" % path)
    for p in range(0, len(data), size):
        src, dst, power, _, rbase = struct.unpack_from("<IIiIQ", data, p)
        img = bytearray(data[p + 24:p + 24 + BATTLE_SIZE])
        roster = data[p + 24 + BATTLE_SIZE:p + size]
        yield src, dst, power, rbase, img, roster


def main():
    if len(sys.argv) < 5:
        print(__doc__)
        return 2
    so, obb_path, dump, log = sys.argv[1:5]
    canary = "--canary" in sys.argv[5:]
    e = emu_core.Emu(so)
    e.boot(obb_path)
    pin = {"mode": 0, "bounds": []}

    def h_rand(emu):
        n = emu.arg(1) & 0xFFFFFFFF
        n = n - (1 << 32) if n & 0x80000000 else n
        pin["bounds"].append(n)
        return 0 if n <= 0 or pin["mode"] == 0 else n - 1
    e.hook(RAND, h_rand)

    ranges = []
    for src, dst, power, rbase, img, roster in records(dump):
        # The BTLACT +0x8 member pointers: the port's roster_base -> the emulated GameClass+0x1a180.
        for k in range(ACTS):
            o = ACT0 + k * ACT_SIZE + 8
            v = struct.unpack_from("<Q", img, o)[0]
            if rbase <= v < rbase + 24 * MEMBER:
                struct.pack_into("<Q", img, o, ROSTER + (v - rbase))
        out = []
        for mode in (0, 1):
            e.uc.mem_write(B, bytes(img))
            e.uc.mem_write(ROSTER, roster)
            pin["mode"], pin["bounds"] = mode, []
            r = e.call(CALC, B, B + src, B + dst, power) & 0xFFFFFFFF
            out.append(r - (1 << 32) if r & 0x80000000 else r)
        lo, hi = min(out), max(out)
        side = lambda off: "party" if struct.unpack_from("<i", img, off + 0x14)[0] == 0 else "enemy"
        ranges.append((lo, hi))
        print("emu_spar: call %d: %s slot %d -> %s slot %d, power %d, Rand bounds %s: damage %d..%d" %
              (len(ranges), side(src), (src - ACT0) // ACT_SIZE, side(dst), (dst - ACT0) // ACT_SIZE, power,
               pin["bounds"], lo, hi))

    lines = open(log, encoding="utf-8", errors="replace").read().splitlines()
    lines = [l for l in lines if l.startswith("battle: ")]
    hits = []
    for i, l in enumerate(lines):
        m = re.match(r"battle: (.+) -> (.+): (-?\d+)$", l)
        if m:
            target = m.group(2)
            kill = i + 1 < len(lines) and lines[i + 1].startswith("battle: %s down" % target)
            hits.append((l, int(m.group(3)), kill))
    bad = 0
    if len(hits) != len(ranges):
        print("emu_spar: FAIL %d damage lines in the log, %d CalcPhysicAttackDmg records" % (len(hits), len(ranges)))
        bad = 1
    for k, ((l, n, kill), (lo, hi)) in enumerate(zip(hits, ranges)):
        if canary and k == 0:
            n = hi + 1
        ok = n <= hi and (n >= lo or kill)
        print("emu_spar: %s  [%d..%d]%s %s" % (l, lo, hi, " (killing blow)" if kill else "", "ok" if ok else "FAIL"))
        bad |= not ok
    print("emu_spar: %d hits, %s" % (len(hits), "FAIL" if bad else "all inside the original's range"))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
