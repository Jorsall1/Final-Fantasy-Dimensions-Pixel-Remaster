#!/usr/bin/env python3
"""emu_bsc.py -- the battle-script helpers' parity (game/battle_script.cpp, Milestone 60).

Boots the original game data under unicorn (emu_core.Emu.boot), loads the real bsc.dat through
BufferControl::Load on GameClass+0x4df38, then runs random cases through the original functions and the
port (tools/parity/bsc_cases) and compares the return value, the hooked callees in order, the whole
BattleClass image (0x8bd0 bytes), the bag (GameClass+0x25338 counts / +0x25340 slots) and the three
bags' gil (GameClass+0x21488):

   1 BattleClass::StartBattleScript      @ 0x38b578   15 BattleClass::BSC_SearchCharacter  @ 0x3aa228
   2 BattleClass::IsBattleScriptEnable   @ 0x383084   16 BattleClass::BSC_TargetSave       @ 0x3aa61c
   3 BattleClass::InitBattleScript       @ 0x382fac   17 BattleClass::BSC_TargetLoad       @ 0x3aa690
   4 BattleClass::InitActionActWork      @ 0x38304c   18 BattleClass::BSC_SetCharacter     @ 0x3aa7e4
   5 BattleClass::CheckBattleScriptState @ 0x3a95b4   19 BattleClass::BSC_SetAttackStatus  @ 0x3aa830
   6 BattleClass::SearchCharacter        @ 0x3a95f8   20 BattleClass::BSC_ClearAttackStatus @ 0x3aa938
   7 BattleClass::EndBattleScript        @ 0x3a9660   21 BattleClass::BSC_SetParamValue    @ 0x3ab008
   8 BattleClass::GetBscCharacter        @ 0x3a99b0   22 BattleClass::BSC_SetItemParam     @ 0x3ab25c
   9 BattleClass::BSC_GetFlag            @ 0x3a99e4   23 BattleClass::BSC_SetOtherValue    @ 0x3ab2dc
  10 BattleClass::BSC_SetFlag            @ 0x3a9bb4   24 BattleClass::BSC_GetItemParam     @ 0x3ab360
  11 BattleClass::BSC_GetValue           @ 0x3a9dc0   25 BattleClass::BSC_GetOtherValue    @ 0x3ab414
  12 BattleClass::BSC_SetValue           @ 0x3a9f64   26 BattleClass::BSC_GetParamValue    @ 0x3ab5e8
  13 BattleClass::BSC_GetStatus          @ 0x3aa0f0   27 GameClass::GetMoney               @ 0x3e32c4
  14 BattleClass::BSC_SetStatus          @ 0x3aa190   28 GameClass::SetMoney               @ 0x3e32e4

Hooked (recorded, both sides): GameClass::Rand (answers the case's value % n), FieldClass::IsFlagEnabled /
SetFlag (the field's flags; IsFlagEnabled answers the case's value), SetChrWaitAnim / SetPlayerBasePos
(VERIFIED in emu_btlact; recorded by actor), BufferControl::Load in InitBattleScript (answers a1 & 1).
Real: GameClass::GetItemData / GetEnemyData / AddItem / GetMoney / SetMoney, MATH_MAX / MATH_MIN,
BufferControl::Get, GetBuffToLong / GetBuffToWord on the real bsc.dat.

Each op draws its cases from its own stream (seed * 1000 + op); a case's images are rebuilt from its own
seed, so the run is streamed in chunks of 500 cases. Inputs the original faults on (or that leave the
modelled memory) are not generated: a bsc.dat table kind other than 0 / 1 or a script id outside the
table (reads past the buffer), item id 0x1000 with no current character (a null BTLACT +0x470 read),
SetItemParam / SetValue(4) ids outside 0..0x27f (an unchecked [GameClass+0x25338] index),
GetParamValue 52 / 56 on a party actor without a MEMBER_STATUS (null +0x31 / +0x30 read), enemy ids
outside the monster table, BSC_SearchCharacter(0) with a frame actor outside 0..12, a target count that
indexes past the image. Any emulated read below 0x1000 fails the run.

usage: emu_bsc.py <libjniproxy.so> <main.obb> <bsc_cases> [cases] [seed]
EMU_CANARY=1 runs the port's canary build (bsc_cases --canary): it must mismatch.
EMU_OPS=a,b runs only those ops; EMU_MISSING=1 lists the instructions not run. Exit 1 on any mismatch.
"""
import os
import random
import struct
import subprocess
import sys
import tempfile

import emu_core
import obb as obbmod
from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ
from unicorn.arm64_const import UC_ARM64_REG_PC

G = emu_core.GAME
B = G + 0x44D90
MEMBER = 0x4C4
ROSTER = G + 0x1A180
ACT = 0x840
ACT0 = 0x1A8
BSIZE = 0x8BD0
NITEMS = 0x280
NCALLS = 24
CHUNK = 500
NAMES = {1: "StartBattleScript", 2: "IsBattleScriptEnable", 3: "InitBattleScript", 4: "InitActionActWork",
         5: "CheckBattleScriptState", 6: "SearchCharacter", 7: "EndBattleScript", 8: "GetBscCharacter",
         9: "BSC_GetFlag", 10: "BSC_SetFlag", 11: "BSC_GetValue", 12: "BSC_SetValue", 13: "BSC_GetStatus",
         14: "BSC_SetStatus", 15: "BSC_SearchCharacter", 16: "BSC_TargetSave", 17: "BSC_TargetLoad",
         18: "BSC_SetCharacter", 19: "BSC_SetAttackStatus", 20: "BSC_ClearAttackStatus", 21: "BSC_SetParamValue",
         22: "BSC_SetItemParam", 23: "BSC_SetOtherValue", 24: "BSC_GetItemParam", 25: "BSC_GetOtherValue",
         26: "BSC_GetParamValue", 27: "GetMoney", 28: "SetMoney"}
RANGES = {1: (0x38B578, 0x38B70C), 2: (0x383084, 0x38310C), 3: (0x382FAC, 0x38304C), 4: (0x38304C, 0x383074),
          5: (0x3A95B4, 0x3A95C8), 6: (0x3A95F8, 0x3A9660), 7: (0x3A9660, 0x3A967C), 8: (0x3A99B0, 0x3A99E4),
          9: (0x3A99E4, 0x3A9BB4), 10: (0x3A9BB4, 0x3A9DC0), 11: (0x3A9DC0, 0x3A9F64), 12: (0x3A9F64, 0x3AA0F0),
          13: (0x3AA0F0, 0x3AA190), 14: (0x3AA190, 0x3AA228), 15: (0x3AA228, 0x3AA3C0), 16: (0x3AA61C, 0x3AA690),
          17: (0x3AA690, 0x3AA7E4), 18: (0x3AA7E4, 0x3AA830), 19: (0x3AA830, 0x3AA938), 20: (0x3AA938, 0x3AA95C),
          21: (0x3AB008, 0x3AB25C), 22: (0x3AB25C, 0x3AB2DC), 23: (0x3AB2DC, 0x3AB360), 24: (0x3AB360, 0x3AB414),
          25: (0x3AB414, 0x3AB5E8), 26: (0x3AB5E8, 0x3AB828), 27: (0x3E32C4, 0x3E32E4), 28: (0x3E32E4, 0x3E3334)}
WEIGHT = {1: 8, 2: 3, 3: 1, 4: 1, 5: 1, 6: 3, 7: 1, 8: 2, 9: 8, 10: 8, 11: 8, 12: 10, 13: 4, 14: 4, 15: 4, 16: 3,
          17: 4, 18: 4, 19: 2, 20: 1, 21: 10, 22: 3, 23: 3, 24: 3, 25: 6, 26: 10, 27: 1, 28: 2}
BOOL_OPS = (1, 2, 3, 5, 9)
PTR_OPS = (6, 8, 15)
VOID_OPS = (4, 7, 10, 12, 14, 16, 17, 18, 19, 20, 21, 22, 23, 28)
PARAM_KS = list(range(28)) + [50, 51, 52, 53, 54, 55, 56, 100, 101, 102, 103, 110, 111, 112]


def s32(v):
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v >> 31 else v


def gen_case(rng, op, nmon):
    """The case's arguments plus its image seed; the images come from build(seed, ...)."""
    seed = rng.getrandbits(48)
    depth = rng.choice((-1, 0, 0, 1, 2, 3, rng.randrange(0, 31)))
    party_slots = 5 if rng.random() < 0.85 else rng.choice((0, 1, 3, 4, -1))
    bag = rng.choice((0, 0, 1, 2))
    flag_ret = rng.choice((0, 1))
    rand_val = rng.getrandbits(31)
    cur_ok = rng.random() < 0.85  # the frame's +0x10 character is an actor 0..12
    a1 = a2 = a3 = a4 = 0
    rnd = lambda: s32(rng.getrandbits(32))
    if op == 1:
        a1 = rng.choice((0, 0, 1))
        a2 = rng.randrange(13)
        a3 = rng.choice((0, 1, 2, 3, 4, 4, 4, 4, 100, 100, rng.randrange(5, 8)))
        a4 = rng.randrange(0, 1025) if rng.random() < 0.93 else -1
        depth = rng.choice((-1, -1, 0, 1, 5, rng.randrange(0, 31), 30, 31, 40))
    elif op == 2:
        a1 = rng.choice((0, 1))
        a2 = rng.choice((0, 1, 2, 3, 4))
        a3 = rng.randrange(0, 1025) if rng.random() < 0.93 else -1
    elif op == 3:
        a1 = rng.choice((0, 1, 1))
    elif op == 6:
        a1 = rng.randrange(0, 6) if rng.random() < 0.8 else rnd()
        a2 = rng.choice((0, 0, 1, 1, 2, -1))
    elif op in (9, 10):
        a1 = rng.choice((0, 1, 1, 2, 3, 4, 5, 5, -1, 6))
        if a1 == 0:
            a2 = rng.randrange(0, 16)
        elif a1 == 1:
            if rng.random() < 0.3:
                a2 = 0x8000 | rng.choice((0, 1, 2, 3, 4, 0xFFF)) | (rng.choice((0, 0x1000, 0x3000)) if rng.random() < 0.2 else 0)
            else:
                a2 = rng.choice((0, 0x1000, 0x2000, 0x3000, 0x4000, 0x7000)) | rng.choice((rng.randrange(32), rng.randrange(0x1000)))
        elif a1 == 2:
            a2 = rng.randrange(0, NITEMS)
        elif a1 == 5:
            r = rng.random()
            if r < 0.3:
                a2 = 0x8000 | rng.choice((0, 1, 2, 3, 4, 7))
            elif r < 0.4:
                a2 = rng.choice((0x9000, 0x9001, 0xA002, 0xF003))
            else:
                a2 = rng.choice((0, 0x1000, 0x2000, 0x4000)) | rng.randrange(0, 0x1000)
        else:
            a2 = rng.randrange(0, 0x400) if rng.random() < 0.8 else rnd()
        a3 = rng.choice((0, 1))
    elif op in (11, 12):
        a1 = rng.choice((0, 1, 1, 2, 2, 3, 4, 4, 5, 6, 6, -1, 7, 8))
        k = a1 if op == 11 else a1  # the value / index form by kind
        if k == 0:
            v = rnd()
        elif k == 1:
            v = rng.randrange(0, 16)
        elif k == 2:
            v = rng.choice(PARAM_KS + [rng.randrange(200, 244), rng.randrange(250, 282)]) if op == 11 else \
                rng.choice(list(range(28)) + [50, 53, 54, 100, 101, 102, 103, rng.randrange(200, 244), 60, 250])
        elif k == 3:
            v = rng.randrange(0, 0x80)
        elif k == 4:
            iid = rng.randrange(0, NITEMS) if rng.random() < 0.85 else (0x1000 if cur_ok else rng.randrange(0, NITEMS))
            if op == 11 and rng.random() < 0.08:
                iid = rng.choice((0x280, 0x300, 0xFFFF))
            v = (iid << 16) | rng.choice((0, 0, 1, 1, 2, 7))
        elif k == 5:
            lo, hi = rng.randrange(0, 200), rng.randrange(0, 200)
            v = (lo << 16) | hi
        elif k == 6:
            v = rng.choice((0, 1, 2, 3, 4, 5, 50, 51, 52, 100, 101, 102, 103, 104, 105, 6, 49, 106, -1)) if op == 11 else \
                rng.choice((0, 1, 2, 3, 4, 5, 51, 100, 6, 50, 52, 101, -1))
        else:
            v = rng.randrange(0, 16)
        a2 = s32(v)
        a3 = rng.choice((0, 1, 5, 99, 100, -1, -50, 9999, rnd()))
        if op == 12 and k == 4:
            a3 = rng.choice((0, 1, 5, 98, 99, 100, -1, rng.randrange(0, 100)))
    elif op in (13, 14):
        a1 = rng.randrange(-1, 11)
        a2 = rnd()
    elif op in (15, 18):
        a1 = rng.choice((0, 0, 1, 1, 2, 2, 3, 3, -1, 4))
        if a1 in (1, 2):
            a2 = rng.randrange(0, 6) if rng.random() < 0.85 else rnd()
        elif a1 == 3:
            a2 = rng.randrange(-1, 15)
        else:
            a2 = rnd()
    elif op in (16, 17):
        a1 = rng.randrange(-1, 10)
    elif op == 19:
        a1 = rng.randrange(13)
        a2 = rng.getrandbits(13) if rng.random() < 0.8 else rnd()
    elif op == 20:
        a1 = rng.randrange(13)
    elif op == 21:
        a1 = rng.choice(list(range(28)) + [5, 5, 5, 7, 8, 9, 10, 24, 25, 26, 27, 50, 50, 53, 54, 100, 101, 102, 103] +
                        [rng.randrange(200, 244) for _ in range(6)] + [rng.randrange(28, 50), rng.randrange(55, 100),
                                                                       rng.randrange(104, 200), 244, 300, -1, 99])
        a2 = rng.choice((0, 1, 7, 50, 99, 100, 255, 999, 9999, -1, -100, rnd(), rng.randrange(0, 5000)))
    elif op == 22:
        a1 = rng.randrange(0, NITEMS) if rng.random() < 0.85 else (0x1000 if cur_ok else rng.randrange(NITEMS))
        a2 = rng.choice((0, 0, 0, 1, 2, -1))
        a3 = rng.choice((0, 1, 5, 98, 99, 100, -1, rng.randrange(0, 100)))
    elif op == 23:
        a1 = rng.choice((0, 0, 1, 2, 3, 4, 5, 51, 100, 6, 50, 52, 99, 101, -1))
        a2 = rng.choice((0, 1, 100, 99999999, 100000000, -1, -5000, rnd(), rng.randrange(0, 100000)))
    elif op == 24:
        a1 = rng.randrange(0, NITEMS) if rng.random() < 0.7 else rng.choice(
            (0x1000 if cur_ok else 1, 0x1000 if cur_ok else 2, 0x280, 0x300, -1, 0x7FFF))
        a2 = rng.choice((0, 0, 1, 1, 2, -1))
    elif op == 25:
        a1 = rng.choice((0, 1, 2, 3, 4, 5, 50, 51, 52, 52, 100, 101, 102, 102, 102, 103, 103, 103, 104, 105,
                         rng.randrange(6, 50), rng.randrange(53, 100), 106, -1))
    elif op == 26:
        a1 = rng.randrange(13)
        a2 = rng.choice(PARAM_KS + [9, 10, 52, 56, 110, 111, 112] + [rng.randrange(200, 244), rng.randrange(250, 282),
                                                                    rng.randrange(28, 50), rng.randrange(57, 100),
                                                                    rng.randrange(104, 110), rng.randrange(113, 200),
                                                                    244, 249, 282, -1])
    elif op == 28:
        a1 = rng.choice((0, 1, 500, 99999999, 100000000, 0x7FFFFFFF, -1, -0x80000000, rnd()))
    return (op, s32(a1), s32(a2), s32(a3), s32(a4), party_slots, bag, flag_ret, rand_val, depth, cur_ok, seed)


def build(case, nmon):
    """The BattleClass image, the bag and the gil for one case (from its own seed)."""
    op, a1, a2, a3, a4, party_slots, bag, flag_ret, rand_val, depth, cur_ok, seed = case
    rng = random.Random(seed)
    b = bytearray(rng.randbytes(BSIZE))

    def w32(off, v):
        struct.pack_into("<I", b, off, v & 0xFFFFFFFF)

    def w64(off, v):
        struct.pack_into("<Q", b, off, v)
    w32(0x81C0, depth)
    for f in range(33):  # frames -1..31 (frame -1 = +0x81a0)
        e = 0x81CC + (f - 1) * 0x2C
        w32(e + 0xC, rng.randrange(13))
        w32(e + 0x10, rng.randrange(13) if cur_ok else rng.choice((-1, 13, 99, -100, 0x7FFFFFFF)))
    for k in range(13):
        a = ACT0 + k * ACT
        b[a] = (1 if rng.random() < 0.97 else rng.choice((2, 0x80))) if rng.random() < 0.75 else 0
        w32(a + 4, k)
        side = 0 if k < 5 else 1
        if rng.random() < 0.05:
            side = rng.choice((0, 1, 2))
        w32(a + 0x14, side)
        if side:
            w32(a + 0x10, rng.randrange(0, 6) if rng.random() < 0.6 else rng.randrange(0, nmon))
            w64(a + 8, 0)
        else:
            w32(a + 0x10, rng.randrange(0, 6) if rng.random() < 0.7 else rng.randrange(0, 24))
            w64(a + 8, ROSTER + rng.randrange(24) * MEMBER if rng.random() < 0.9 or op in (26, 11) else 0)
        if op in (26, 11) and side == 0 and struct.unpack_from("<Q", b, a + 8)[0] == 0 and rng.random() < 0.5:
            w64(a + 8, ROSTER + rng.randrange(24) * MEMBER)
        b[a + 0xB4] = rng.choice((0, 0, 0, 0x80, 0x40, 0xC0, 2, rng.getrandbits(8)))
        b[a + 0xB5] = rng.getrandbits(8)
        w32(a + 0x470, rng.randrange(0, NITEMS))
        for off in (0x28, 0x2C, 0x30, 0x34, 0x38):
            w32(a + off, rng.choice((0, 1, 7, 99, 500, 9999, rng.randrange(0, 10000), s32(rng.getrandbits(32)))))
    # GetOtherValue 102 / 103 with no live actor on the side (the zero count).
    if op == 25 and rng.random() < 0.2:
        for k in range(13):
            b[ACT0 + k * ACT + 0xB4] |= 0xC0
    # Fix up op 26 / GetValue(2) actors whose member pointer would be null (52 / 56 read through it).
    for k in range(13):
        a = ACT0 + k * ACT
        if struct.unpack_from("<i", b, a + 0x14)[0] == 0 and struct.unpack_from("<Q", b, a + 8)[0] == 0:
            w64(a + 8, ROSTER + k * MEMBER)
    n = rng.choice((0, 0, 1, 2, 3, 4, 5, 8, 13, -1, -2, rng.randrange(0, 14), 14, 16))
    w32(0x7E9C, n)
    for i in range(16):
        w64(0x7EA0 + 8 * i, (B + ACT0 + rng.randrange(13) * ACT) if rng.random() < 0.85 else 0)
    for k in range(9):
        w32(0x8B6C + 4 * k, rng.choice((0, 1, 2, 3, 4, 5, 7, 8, 12, 13, -1, rng.randrange(0, 14))))
        for i in range(13):
            w32(0x89CC + 0x34 * k + 4 * i, rng.randrange(13) if rng.random() < 0.85 else rng.choice((-1, -5, 0x7FFFFFFF & 0)))
    # GetOtherValue 52: the divisor (+0x7de0) and the INT_MIN / -1 corner.
    r = rng.random()
    if r < 0.2:
        w32(0x7DE0, 0)
    elif r < 0.3:
        w32(0x7DE0, -1)
        w32(0x7DC0, -0x80000000)
    elif r < 0.7:
        w32(0x7DE0, rng.randrange(1, 50))
        w32(0x7DC0, rng.randrange(0, 5000))
    money = [rng.choice((0, 1, 1000, 99999999, rng.randrange(0, 100000000))) for _ in range(3)]
    counts, order = [0] * NITEMS, [0] * NITEMS
    ids = [rng.randrange(1, NITEMS) for _ in range(rng.randrange(0, 40))]
    for j, i in enumerate(ids):
        counts[i] = rng.choice((1, 5, 98, 99, rng.randrange(0, 100)))
        if counts[i] and i not in order:
            order[j] = i
    return b, money, counts, order


def main():
    so, obb_path, cases_bin = sys.argv[1:4]
    n_cases = int(sys.argv[4]) if len(sys.argv) > 4 else 3000
    seed = int(sys.argv[5]) if len(sys.argv) > 5 else 60
    e = emu_core.Emu(so)
    if e.boot(obb_path) != 1:
        print("emu_bsc: LoadBootData failed")
        return 1
    o = obbmod.Obb(obb_path)
    boot, bsc = o.read("boot_data.dat"), o.read("bsc.dat")
    e.stub("_ZN3App17setMemoryListTypeEi", 0)
    e.stub("_ZN3App19resetMemoryListTypeEv", 0)
    # GameClass+0x4df38: the battle-script BufferControl. Boot stubs BufferControl::Set (the name), so the
    # loaded state is set up here as Load leaves it: +8 the use count, +0x10 / +0x18 the data and its size.
    bc = G + 0x4DF38
    bsc_addr = e.alloc(len(bsc) + 16, bsc + bytes(16))
    e.w32(bc + 8, 1)
    e.w64(bc + 0x10, bsc_addr)
    e.w32(bc + 0x18, len(bsc))
    nmon = e.r32(G + 0x343B8)
    slots_p = e.r64(0x45CA60)
    counts_p, order_p = e.r64(G + 0x25338), e.r64(G + 0x25340)
    print("emu_bsc: bsc.dat %d bytes at %#x, %d monsters, party slots %d" % (len(bsc), bsc_addr, nmon, e.r32(slots_p)))
    # The roster: the boot members with random bytes in the fields GetParamValue reads.
    rr = random.Random(seed * 7 + 1)
    roster = bytearray(e.uc.mem_read(ROSTER, 24 * MEMBER))
    for m in range(24):
        roster[m * MEMBER + 0x30] = rr.getrandbits(8)
        roster[m * MEMBER + 0x31] = rr.getrandbits(8)
        for j in range(32):
            struct.pack_into("<I", roster, m * MEMBER + 0x138 + 4 * j, rr.getrandbits(32))
    e.uc.mem_write(ROSTER, bytes(roster))

    state = {"calls": [], "low": None, "flag": 0, "rand": 0, "load": 0}

    def call(*v):
        state["calls"].extend(v)

    def h_rand(emu):
        n = s32(emu.arg(1))
        call(1, n)
        return state["rand"] % n if n > 0 else 0

    def actor(p):
        return s32((p - B - ACT0) // ACT)
    e.hook(e.syms["_ZN9GameClass4RandEi"], h_rand)
    e.hook(e.syms["_ZN10FieldClass13IsFlagEnabledEii"],
           lambda emu: (call(2, s32(emu.arg(1)), s32(emu.arg(2))), state["flag"])[1])
    e.hook(e.syms["_ZN10FieldClass7SetFlagEiib"],
           lambda emu: (call(3, s32(emu.arg(1)), s32(emu.arg(2)), emu.arg(3) & 1), 0)[1])
    e.hook(e.syms["_ZN11BattleClass14SetChrWaitAnimER6BTLACT"], lambda emu: (call(4, actor(emu.arg(1))), 0)[1])
    e.hook(e.syms["_ZN11BattleClass16SetPlayerBasePosER6BTLACT"], lambda emu: (call(5, actor(emu.arg(1))), 0)[1])
    e.hook(e.syms["_ZN13BufferControl4LoadEv"], lambda emu: (call(6), state["load"])[1])
    seen = set()

    def cov(uc, address, size, _):
        seen.add(address)
    for lo, hi in RANGES.values():
        e.uc.hook_add(UC_HOOK_CODE, cov, begin=lo, end=hi - 4)
        e.uc.ctl_remove_cache(lo, hi)

    def low(uc, access, address, size, value, _):
        if state["low"] is None:
            state["low"] = (address, uc.reg_read(UC_ARM64_REG_PC))
    e.uc.hook_add(UC_HOOK_MEM_READ, low, begin=0, end=0xFFF)

    only = {int(x) for x in os.environ.get("EMU_OPS", "").split(",") if x}
    tot_w = sum(WEIGHT.values())
    cases = []
    for op in sorted(WEIGHT):
        rng = random.Random(seed * 1000 + op)
        n = max(20, n_cases * WEIGHT[op] // tot_w)
        cs = [gen_case(rng, op, nmon) for _ in range(n)]
        if not only or op in only:
            cases += cs
    header = struct.pack("<QQQ", B, ROSTER, bsc_addr) + bytes(roster)
    rec = 8 + 4 + 4 * NCALLS + BSIZE + 8 * NITEMS + 12
    per, cover, mism = {}, {}, 0
    sym = {1: "_ZN11BattleClass17StartBattleScriptEiR6BTLACTii", 2: "_ZN11BattleClass20IsBattleScriptEnableEiii",
           3: "_ZN11BattleClass16InitBattleScriptEv", 4: "_ZN11BattleClass17InitActionActWorkEv",
           5: "_ZN11BattleClass21CheckBattleScriptStateEv", 6: "_ZN11BattleClass15SearchCharacterEii",
           7: "_ZN11BattleClass15EndBattleScriptEv", 8: "_ZN11BattleClass15GetBscCharacterEv",
           9: "_ZN11BattleClass11BSC_GetFlagEii", 10: "_ZN11BattleClass11BSC_SetFlagEiib",
           11: "_ZN11BattleClass12BSC_GetValueEii", 12: "_ZN11BattleClass12BSC_SetValueEiii",
           13: "_ZN11BattleClass13BSC_GetStatusEi", 14: "_ZN11BattleClass13BSC_SetStatusEii",
           15: "_ZN11BattleClass19BSC_SearchCharacterEii", 16: "_ZN11BattleClass14BSC_TargetSaveEi",
           17: "_ZN11BattleClass14BSC_TargetLoadEi", 18: "_ZN11BattleClass16BSC_SetCharacterEii",
           19: "_ZN11BattleClass19BSC_SetAttackStatusER6BTLACTi", 20: "_ZN11BattleClass21BSC_ClearAttackStatusER6BTLACT",
           21: "_ZN11BattleClass17BSC_SetParamValueEii", 22: "_ZN11BattleClass16BSC_SetItemParamEiii",
           23: "_ZN11BattleClass17BSC_SetOtherValueEii", 24: "_ZN11BattleClass16BSC_GetItemParamEii",
           25: "_ZN11BattleClass17BSC_GetOtherValueEi", 26: "_ZN11BattleClass17BSC_GetParamValueER6BTLACTi",
           27: "_ZN9GameClass8GetMoneyEv", 28: "_ZN9GameClass8SetMoneyEi"}
    with tempfile.TemporaryDirectory() as td:
        boot_path, bsc_path = os.path.join(td, "boot_data.dat"), os.path.join(td, "bsc.dat")
        open(boot_path, "wb").write(boot)
        open(bsc_path, "wb").write(bsc)
        for c0 in range(0, len(cases), CHUNK):
            chunk = cases[c0:c0 + CHUNK]
            built = [build(c, nmon) for c in chunk]
            cin, cout = os.path.join(td, "cases.bin"), os.path.join(td, "out.bin")
            with open(cin, "wb") as f:
                f.write(header)
                for c, (b, money, counts, order) in zip(chunk, built):
                    op, a1, a2, a3, a4, party_slots, bag, flag_ret, rand_val = c[:9]
                    f.write(struct.pack("<10i", op, a1, a2, a3, a4, party_slots, bag, *money) +
                            struct.pack("<ii", flag_ret, rand_val))
                    f.write(struct.pack("<%di" % NITEMS, *counts) + struct.pack("<%di" % NITEMS, *order))
                    f.write(b)
            cmd = [cases_bin] + (["--canary"] if os.environ.get("EMU_CANARY") else []) + [boot_path, bsc_path, cin, cout]
            r = subprocess.run(cmd, capture_output=True, text=True)
            if r.returncode:
                print("emu_bsc: bsc_cases failed (%d): %s" % (r.returncode, r.stderr.strip()[-400:]))
                return 1
            port = open(cout, "rb").read()
            for j, (c, (b, money, counts, order)) in enumerate(zip(chunk, built)):
                i = c0 + j
                op, a1, a2, a3, a4, party_slots, bag, flag_ret, rand_val = c[:9]
                e.uc.mem_write(B, bytes(b))
                e.w32(slots_p, party_slots)
                e.w32(G + 0x21730, bag)
                e.uc.mem_write(G + 0x21488, struct.pack("<3i", *money))
                e.uc.mem_write(counts_p, struct.pack("<%di" % NITEMS, *counts))
                e.uc.mem_write(order_p, struct.pack("<%di" % NITEMS, *order))
                state.update(calls=[], flag=flag_ret, rand=rand_val, load=a1 & 1)
                if op in (19, 20, 26):
                    raw = e.call(RANGES[op][0], B, B + ACT0 + a1 * ACT, a2)
                elif op == 1:
                    raw = e.call(RANGES[op][0], B, a1, B + ACT0 + a2 * ACT, a3, a4)
                elif op in (27, 28):
                    raw = e.call(RANGES[op][0], G, a1)
                else:
                    raw = e.call(RANGES[op][0], B, a1, a2, a3)
                if op in BOOL_OPS:
                    ret = raw & 1
                elif op in PTR_OPS:
                    ret = raw
                elif op in VOID_OPS:
                    ret = 0
                else:
                    ret = raw & 0xFFFFFFFF
                e_img = bytes(e.uc.mem_read(B, BSIZE))
                e_counts = bytes(e.uc.mem_read(counts_p, 4 * NITEMS))
                e_order = bytes(e.uc.mem_read(order_p, 4 * NITEMS))
                e_money = bytes(e.uc.mem_read(G + 0x21488, 12))
                p = port[j * rec:(j + 1) * rec]
                p_ret, p_nc = struct.unpack_from("<Qi", p, 0)
                p_calls = list(struct.unpack_from("<%di" % NCALLS, p, 12))[:min(p_nc, NCALLS)]
                o = 12 + 4 * NCALLS
                p_img = p[o:o + BSIZE]
                p_counts = p[o + BSIZE:o + BSIZE + 4 * NITEMS]
                p_order = p[o + BSIZE + 4 * NITEMS:o + BSIZE + 8 * NITEMS]
                p_money = p[o + BSIZE + 8 * NITEMS:o + BSIZE + 8 * NITEMS + 12]
                diffs = []
                if p_ret != ret:
                    diffs.append("ret port %#x emu %#x" % (p_ret, ret))
                if p_nc != len(state["calls"]) or p_calls != state["calls"][:NCALLS]:
                    diffs.append("calls port %s emu %s" % (p_calls, state["calls"]))
                if p_img != e_img:
                    ks = [k for k in range(BSIZE) if p_img[k] != e_img[k]]
                    diffs.append("image %d bytes differ, first %s" % (len(ks), ["+%#x port %02x emu %02x" % (
                        k, p_img[k], e_img[k]) for k in ks[:6]]))
                if p_counts != e_counts or p_order != e_order:
                    diffs.append("bag differs")
                if p_money != e_money:
                    diffs.append("gil port %s emu %s" % (struct.unpack("<3i", p_money), struct.unpack("<3i", e_money)))
                if state["low"] is not None:
                    diffs.append("emulated read below 0x1000 at %#x (pc %#x)" % state["low"])
                    state["low"] = None
                cv = cover.setdefault(op, {})

                def cnt(key, cond_=True):
                    cv[key] = cv.get(key, 0) + (1 if cond_ else 0)
                if op == 1:
                    cnt("pushed", ret == 1)
                if op in (2, 9, 5, 3):
                    cnt("true", ret == 1)
                if op in (6, 15, 8):
                    cnt("found", ret != 0)
                if op in (10, 12, 14, 16, 17, 18, 21, 22, 23, 28):
                    cnt("changed", e_img != bytes(b) or e_counts != struct.pack("<%di" % NITEMS, *counts) or
                        e_money != struct.pack("<3i", *money))
                if op == 21:
                    cnt("tail", any(x in (4, 5) for x in state["calls"]))
                t = per.setdefault(op, [0, 0])
                t[0] += 1
                if diffs:
                    t[1] += 1
                    mism += 1
                    if mism <= 10:
                        print("emu_bsc: MISMATCH case %d %s(%d, %d, %d, %d) depth %d: %s" %
                              (i, NAMES[op], a1, a2, a3, a4, c[9], "; ".join(diffs)))
    for op in sorted(per):
        cv = ", ".join("%s %d" % kv for kv in sorted(cover.get(op, {}).items()))
        print("emu_bsc: %-22s %5d cases, %d mismatches%s" % (NAMES[op], per[op][0], per[op][1],
                                                            " (" + cv + ")" if cv else ""))
    for op, (lo, hi) in sorted(RANGES.items()):
        if only and op not in only:
            continue
        n = (hi - lo) // 4
        missing = [hex(x) for x in range(lo, hi, 4) if x not in seen]
        if os.environ.get("EMU_MISSING"):
            print("emu_bsc: missing", NAMES[op], " ".join(missing))
        print("emu_bsc: coverage %-22s %d / %d instructions%s" % (NAMES[op], n - len(missing), n,
              (" (not run: %s)" % " ".join(missing[:12])) if missing else ""))
    print("emu_bsc: %d cases, %d mismatches" % (len(cases), mism))
    return 1 if mism else 0


if __name__ == "__main__":
    sys.exit(main())
