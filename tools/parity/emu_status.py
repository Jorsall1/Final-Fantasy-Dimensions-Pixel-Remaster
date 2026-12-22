#!/usr/bin/env python3
"""emu_status.py -- BattleClass status / element terms parity (battle_formula.cpp).

Runs the original BattleClass::CalcElementPoint @ 0x39e54c, FieldClass::SetMemberCondition @ 0x3d5a24,
CalcRevisionDmg @ 0x39e6d4 and GetCharacterParam @ 0x38a908 under unicorn on
random BTLACT images (statuses, element masks, revision flags, percentage
fields), a random BattleClass head (+0x11c party percentages, +0x154..+0x15c
battle-wide element boost) and a MEMBER_STATUS for party actors, and compares
the return value and the whole 0x840-byte BTLACT afterwards (the +0xbc /
+0xc0 flag writes) with the port (tools/parity/battle_cases --btl).

usage: emu_status.py <libjniproxy.so> <battle_cases> [cases] [seed]
Exit 1 on any mismatch.
"""
import os
import random
import struct
import subprocess
import sys
import tempfile

import emu_core

BATTLE = emu_core.GAME + 0x44D90
FUNCS = {1: 0x39E54C, 2: 0x39E6D4, 3: 0x38A908, 4: 0x3D5A24}
NAMES = {1: "CalcElementPoint", 2: "CalcRevisionDmg", 3: "GetCharacterParam", 4: "SetMemberCondition"}
ACT, BHEAD, MEMBER = 0x840, 0x200, 0x4C4


def main():
    so, cases_bin = sys.argv[1:3]
    n = int(sys.argv[3]) if len(sys.argv) > 3 else 3000
    rng = random.Random(int(sys.argv[4]) if len(sys.argv) > 4 else 28)
    e = emu_core.Emu(so)
    act_p, mem_p = e.alloc(ACT), e.alloc(MEMBER)

    def word(off, buf, v):
        struct.pack_into("<i", buf, off, v)

    def rbits():
        return rng.choice((0, 0, 1, 2, 4, 8, 0x10, 0x20, 0x40, 0x80, rng.getrandbits(8), rng.getrandbits(32) - 2**31))

    cases, blob = [], bytearray()
    for _ in range(n):
        op = rng.choice((1, 1, 2, 2, 3, 3, 3, 4))
        act = bytearray(rng.getrandbits(8) if rng.random() < 0.02 else 0 for _ in range(ACT))
        act[0] = rng.choice((0, 1))
        word(0x14, act, rng.choice((0, 0, 1)))
        for off in (0x70, 0x74, 0x78, 0x7C, 0x224):
            word(off, act, rbits())
        word(0x220, act, rng.randrange(0, 6))
        word(0xB4, act, rng.getrandbits(16) if rng.random() < 0.6 else 0)
        word(0xB8, act, rng.getrandbits(32) - 2**31 if rng.random() < 0.5 else (1 << rng.choice((22, 26))))
        word(0xBC, act, rng.getrandbits(16))
        word(0xC0, act, rng.getrandbits(8) if rng.random() < 0.7 else 0)
        act[0xBA] = rng.getrandbits(8)
        for off in (0x28, 0x3C, 0x40, 0x44, 0x48, 0x4C, 0x68, 0x138):
            word(off, act, rng.randrange(-50, 1000))
        for off in (0xA8, 0x200, 0x208, 0x210, 0x218, 0x240, 0x244, 0x248, 0x24C, 0x250):
            word(off, act, rng.choice((0, 50, 100, 150, 200, rng.randrange(-200, 400))))
        battle = bytearray(BHEAD)
        for k in range(48):
            word(0x11C + 4 * k, battle, rng.choice((0, 0, 10, 25, -30, rng.randrange(-100, 200))))
        word(0x15C, battle, rng.choice((0, 1, 3)))
        word(0x154, battle, rbits())
        word(0x158, battle, rng.choice((100, 150, 200, rng.randrange(-300, 400))))
        member = bytearray(MEMBER)
        word(0x184, member, rng.randrange(-150, 150))
        word(0x188, member, rng.randrange(-150, 150))
        if op == 1:
            a1, a2 = rbits(), rng.randrange(2)
        elif op == 2:
            a1, a2 = rng.choice((rng.randrange(-100, 10000), rng.randrange(-2**31, 2**31))), rng.randrange(2)
        elif op == 3:
            a1, a2 = rng.choice((-1, 0, 1, 2, 3, 4, 5)), rng.choice((0, 1, 2, 3, 4, 5, 6, 7, 8, -1))
        else:
            word(0x120, member, rng.choice((0, 0x80, 0x40, 0xC0, 0x2000, rng.getrandbits(16))))
            word(0x118, member, rng.choice((0, 0, 1, 50, 999)))
            a1, a2 = rng.choice((0x80, 0x40, 0x01, 0x203D, rng.getrandbits(16), -1)), rng.randrange(4)
        cases.append((op, a1, a2, bytes(act), bytes(battle), bytes(member)))
        blob += struct.pack("<iii", op, a1, a2) + act + battle + member
    with tempfile.TemporaryDirectory() as td:
        cin, cout = os.path.join(td, "in.bin"), os.path.join(td, "out.bin")
        open(cin, "wb").write(blob)
        r = subprocess.run([cases_bin, "--btl", cin, cout], capture_output=True, text=True)
        if r.returncode:
            print("emu_status: battle_cases --btl failed:", r.stderr.strip())
            return 1
        port = open(cout, "rb").read()
    per, bad = {}, 0
    for i, (op, a1, a2, act, battle, member) in enumerate(cases):
        e.uc.mem_write(act_p, act)
        e.w64(act_p + 8, mem_p)  # BTLACT+8 -> MEMBER_STATUS
        e.uc.mem_write(BATTLE, battle)
        e.uc.mem_write(mem_p, member)
        if op == 4:  # FieldClass::SetMemberCondition(this, MEMBER_STATUS *, bits, set, fix)
            e.call(FUNCS[op], 0, mem_p, a1 & 0xFFFFFFFF, a2 & 1, (a2 >> 1) & 1)
            m = bytes(e.uc.mem_read(mem_p, MEMBER))
            ret = struct.unpack_from("<i", m, 0x120)[0]
            emu_act = bytearray(act)
            emu_act[0:4] = m[0x118:0x11C]
        else:
            ret = e.call(FUNCS[op], BATTLE, act_p, a1 & 0xFFFFFFFF, a2 & 0xFFFFFFFF)
            ret = struct.unpack("<i", struct.pack("<I", ret & 0xFFFFFFFF))[0]
            emu_act = bytearray(e.uc.mem_read(act_p, ACT))
            emu_act[8:16] = act[8:16]  # the pointer the harness planted
        rec = port[i * (4 + ACT):(i + 1) * (4 + ACT)]
        p_ret = struct.unpack_from("<i", rec, 0)[0]
        p_act = rec[4:]
        t = per.setdefault(op, [0, 0])
        t[0] += 1
        if p_ret != ret or p_act != bytes(emu_act):
            t[1] += 1
            bad += 1
            if bad <= 8:
                diff = [hex(j) for j in range(ACT) if p_act[j] != emu_act[j]][:6]
                print("emu_status: MISMATCH case %d %s(%d, %d): port %d emu %d; BTLACT bytes %s" %
                      (i, NAMES[op], a1, a2, p_ret, ret, diff))
    for op in sorted(per):
        print("emu_status: %-18s %5d cases, %d mismatches" % (NAMES[op], per[op][0], per[op][1]))
    print("emu_status: %d cases, %d mismatches" % (len(cases), bad))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
