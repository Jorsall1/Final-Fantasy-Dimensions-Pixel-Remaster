#!/usr/bin/env python3
"""emu_bscexec.py -- BattleScriptExec parity (game/battle_script.cpp, Milestones 61 / 62).

Boots the original game data under unicorn (emu_core.Emu.boot), then runs random cases through the original
functions and the port (tools/parity/bscexec_cases) and compares the return value, the hooked callees in order,
the whole BattleClass image (0x8bd0 bytes), the actors' sprite objects (BTLACT +0x648), the battle menu chain
([+0x6e40] +0xb0 / +8), the +0x7d80 list, the bag and the three bags' gil:

   1 BattleClass::BSC_SetTarget      @ 0x3aa3c0   4 GameClass::IsAbilityLearn(int, int) @ 0x3e4e40
   2 BattleClass::BSC_SetAction      @ 0x3a967c   5 GameClass::IsMagicLearn(int, int)   @ 0x3e27e4
   3 BattleClass::BattleScriptExec   @ 0x38c4ec (part 1: the frame loop and 30 opcode handlers)
   6..8 (Milestone 62, tools/parity/bscexec_m62.py): BattleScriptExec's other 40 handlers (with
     ResetChrAction / MoveActionPos run for real), BSC_SetEventStartParam (both forms), BSC_SetEffect
   9..10 (Milestone 64, tools/parity/bscexec_m64.py): every real bsc.dat script through StartBattleScript +
     BattleScriptExec for several frames (the real-script replay), BattleClass::StartBottomMessage

BattleScriptExec runs synthetic scripts: 1..14 instructions drawn from the ported opcodes (7-11, 13, 16, 29,
30, 50, 51, 55, 71, 72, 81, 100-105, 111-114, 220, 221, 230, 243, 247) with in-range operands, op 9's jumps
forward to an instruction boundary (or to pc 0), ended by an unmapped opcode (the default: the frame pops).
The code sits in its own buffer that BattleClass+0x81b8 points at. Coverage is counted over the instructions
those handlers reach (EXEC_RUNS, 1234 instructions), not the whole function.

Hooked (recorded, both sides): GameClass::Rand (the case's value % n, or the raw value: op 101's no-pick
path), FieldClass::IsFlagEnabled / SetFlag, SetChrWaitAnim / SetPlayerBasePos (BSC_SetParamValue's tails),
SetCommand, ResetAction (the stub clears BTLACT +0x504 so op 104's loop ends), ClearCommand, ClsChrGuard,
ClsWaitEffect, InitATBWait, SetAtkTargetBuf, SetPlayAction, SetStartAction, CheckEnemyPosition (all VERIFIED
in emu_btlact / emu_btlinit) and _FREE. Real: the M60 BSC_* helpers, GetCommandAbilityData / GetItemData /
GetMgcData, IsMagicLearn(MEMBER_STATUS &), MATH_MIN / MAX / ABS, GetBuffToWord / GetBuffToLong, memmove.

Not generated (the original faults or leaves the modelled memory): ops 220 / 221 sub 0 with no valid current
character (a null BTLACT read) and sub 3 over null target pointers; SetAction ids outside the item / spell /
command tables; target counts past 16 (BattleScriptExec: past 12, see build()); BTLACT +0x41c outside 0..3; flag / value / status operands the M60
harness excludes (emu_bsc.py); op 9 sub 5 on a member whose MEMBER_STATUS +0x30 is outside the roster;
negative IsAbilityLearn / IsMagicLearn ids; a null +0x7d80 list with a positive count. Any emulated read below 0x1000 fails the run.

usage: emu_bscexec.py <libjniproxy.so> <main.obb> <bscexec_cases> [cases] [seed]
EMU_CANARY=1 runs the port's canary build (bscexec_cases --canary): it must mismatch.
EMU_OPS=a,b runs only those ops; EMU_MISSING=1 lists the instructions not run. Exit 1 on any mismatch.
"""
import os
import random
import struct
import subprocess
import sys
import tempfile

import bscexec_m62 as m62
import bscexec_m64 as m64
import emu_core
import obb as obbmod
from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ
from unicorn.arm64_const import UC_ARM64_REG_PC, UC_ARM64_REG_X6

G = emu_core.GAME
B = G + 0x44D90
MEMBER = 0x4C4
ROSTER = G + 0x1A180
ACT = 0x840
ACT0 = 0x1A8
BSIZE = 0x8BD0
NITEMS = 0x280
NCALLS = 128
CHUNK = 500
CODE_N = 0x400
OSIZE = 0x200
MENU_N = 0x100
LIST_N = 0x80
NAMES = {1: "BSC_SetTarget", 2: "BSC_SetAction", 3: "BattleScriptExec", 4: "IsAbilityLearn", 5: "IsMagicLearn"}
SYM = {1: "_ZN11BattleClass13BSC_SetTargetEi", 2: "_ZN11BattleClass13BSC_SetActionEii",
       3: "_ZN11BattleClass16BattleScriptExecEv", 4: "_ZN9GameClass14IsAbilityLearnEii",
       5: "_ZN9GameClass12IsMagicLearnEii"}
RANGES = {1: [(0x3AA3C0, 0x3AA61C)], 2: [(0x3A967C, 0x3A99B0)], 4: [(0x3E4E40, 0x3E4EC8)], 5: [(0x3E27E4, 0x3E27F8)]}
EXEC_RUNS = [(0x38C4EC, 0x38C61C), (0x38C63C, 0x38C6B0), (0x38C6C4, 0x38C728), (0x38C82C, 0x38C860), (0x38C8F4, 0x38C944), (0x38C9CC, 0x38CAE8), (0x38CBDC, 0x38CC64), (0x38CD88, 0x38CE08), (0x38CF2C, 0x38CFB4), (0x38D000, 0x38D088), (0x38D0E0, 0x38D168), (0x38D21C, 0x38D270), (0x38D304, 0x38D3B0), (0x38D40C, 0x38D524), (0x38D56C, 0x38D5E0), (0x38D5F8, 0x38D6F0), (0x38D710, 0x38D740), (0x38D7B8, 0x38D7DC), (0x38D8C0, 0x38DA1C), (0x38DAA4, 0x38DC54), (0x38DD20, 0x38DD28), (0x38DD38, 0x38DD44), (0x38E1DC, 0x38E3D4), (0x38E494, 0x38E4F0), (0x38E568, 0x38E620), (0x38E6C0, 0x38E880), (0x38E888, 0x38E93C), (0x38EAF0, 0x38EAFC), (0x38EBE0, 0x38EC5C)]
RANGES[3] = EXEC_RUNS
WEIGHT = {1: 10, 2: 12, 3: 70, 4: 4, 5: 4}
TOT_W = sum(WEIGHT.values())  # (the Milestone 61 ops' shares stay fixed as Milestone 62's are added)
NAMES.update(m62.NAMES)
RANGES.update(m62.RANGES)
WEIGHT.update(m62.WEIGHT)
NAMES.update(m64.NAMES)
RANGES.update(m64.RANGES)
WEIGHT.update(m64.WEIGHT)
PARAM_GET = list(range(28)) + [50, 51, 52, 53, 54, 55, 56, 100, 101, 102, 103, 110, 111, 112]
PARAM_SET = list(range(28)) + [50, 53, 54, 100, 101, 102, 103]
OTHER_GET = [0, 1, 2, 3, 4, 5, 50, 51, 52, 100, 101, 102, 103, 104, 105, 6, 49, 106]
OTHER_SET = [0, 1, 2, 3, 4, 5, 51, 100, 6, 50, 52, 101]
EXEC_OPS = [230, 113, 50, 51, 102, 72, 71, 243, 16, 220, 221, 13, 103, 104, 7, 9, 8, 10, 11, 112, 111, 29, 55,
            100, 101, 30, 81, 105, 114, 247]
EXEC_W = {230: 3, 113: 3, 50: 2, 51: 2, 102: 2, 72: 3, 71: 3, 243: 2, 16: 2, 220: 3, 221: 3, 13: 1, 103: 1,
          104: 2, 7: 6, 9: 14, 8: 10, 10: 6, 11: 4, 112: 2, 111: 3, 29: 2, 55: 4, 100: 5, 101: 5, 30: 3, 81: 1,
          105: 3, 114: 2, 247: 1}
UNMAPPED = [0, 0, 0, 18, 19, 20, 31, 40, 62, 70, 99, 106, 120, 200, 211, 244, 248, 249]


def s32(v):
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v >> 31 else v


def be16(v):
    return struct.pack(">H", v & 0xFFFF)


def be32(v):
    return struct.pack(">I", v & 0xFFFFFFFF)


class Gen:
    """Operand generators shared by the ops (the ranges emu_bsc.py keeps in the modelled memory)."""

    def __init__(self, rng, tabs):
        self.r = rng
        self.nmag, self.ncmd = tabs

    def rnd(self):
        return s32(self.r.getrandbits(32))

    def flag(self):
        r = self.r
        k = r.choice((0, 1, 1, 2, 3, 4, 5, 5, 6, 9))
        if k == 0:
            i = r.randrange(16)
        elif k == 1:
            if r.random() < 0.3:
                i = 0x8000 | r.choice((0, 1, 2, 3, 4, 0xFFF))
            else:
                i = r.choice((0, 0x1000, 0x2000, 0x3000, 0x4000)) | r.choice((r.randrange(32), r.randrange(0x1000)))
        elif k == 2:
            i = r.randrange(NITEMS)
        elif k == 5:
            i = r.choice((0x8000 | r.choice((0, 1, 2, 3, 4)), r.choice((0, 0x1000, 0x2000)) | r.randrange(0x1000)))
        else:
            i = r.randrange(0x400)
        return k, i

    def value(self, settable=False):
        """(kind, v) valid for BSC_GetValue (and BSC_SetValue when settable)."""
        r = self.r
        k = r.choice((1, 2, 3, 4, 6, 0, 5) if settable else (0, 0, 1, 2, 3, 4, 5, 6, 7))
        if k == 0:
            v = r.choice((0, 1, 2, 5, 100, -1, -100, 9999, self.rnd(), -0x80000000))
        elif k == 1:
            v = r.randrange(16)
        elif k == 2:
            v = r.choice(PARAM_SET + [r.randrange(200, 244)]) if settable else \
                r.choice(PARAM_GET + [r.randrange(200, 244), r.randrange(250, 282)])
        elif k == 3:
            v = r.randrange(0x80)
        elif k == 4:
            v = (r.randrange(NITEMS) << 16) | (0 if settable else r.choice((0, 1, 2)))
        elif k == 5:
            v = (r.randrange(200) << 16) | r.randrange(200)
        elif k == 6:
            v = r.choice(OTHER_SET if settable else OTHER_GET)
        else:
            v = r.randrange(16)
        return k, s32(v)

    def action(self):
        r = self.r
        k = r.choice((0, 0, 1, 1, 2, 2, 3, 4, 7))
        if k == 0:
            v = r.randrange(self.ncmd)
        elif k == 1:
            v = r.randrange(self.nmag)
        elif k == 2:
            v = r.randrange(NITEMS)
        else:
            v = r.randrange(0x100)
        return k, v

    def search(self):
        r = self.r
        k = r.choice((0, 1, 1, 2, 2, 3, 3, 4))
        ind = 1 if r.random() < 0.15 else 0
        if ind:
            v = r.randrange(0x80)
        elif k in (1, 2):
            v = r.randrange(7)
        elif k == 3:
            v = r.randrange(-1, 15)
        else:
            v = r.randrange(-50, 50)
        return k, ind, v


def gen_program(g, cur_ok, n=None, force_op=None):
    """A list of (bytes, jump_pos or None) instructions; the jumps are fixed up by assemble()."""
    r = g.r
    single = n is not None
    if n is None:
        n = r.choice((1, 1, 2, 3, 4, 5, 6, 8, 10, 14))
    ins = []
    bad_cur = not cur_ok
    ops = list(EXEC_W)
    wts = [EXEC_W[o] for o in ops]
    for _ in range(n):
        op = force_op if force_op is not None else r.choices(ops, wts)[0]
        b = bytes([op])
        jump = None
        if op == 230:
            b += bytes([r.choice((0xFF, 0xFF, r.randrange(12)))])
        elif op == 113:
            b += bytes([r.getrandbits(8), r.getrandbits(8)]) + be16(r.getrandbits(13) if r.random() < 0.8 else r.getrandbits(16))
        elif op == 50:
            b += bytes(r.getrandbits(8) for _ in range(3))
        elif op == 102:
            b += bytes([r.getrandbits(8)]) + be16(r.getrandbits(16)) + bytes([r.getrandbits(8)])
        elif op in (71, 72):
            b += bytes([r.randrange(9) if r.random() < 0.9 else r.randrange(9, 256)])
        elif op in (220, 221):
            s = r.choice((1, 2, 3, 3, 4, 7) + (() if bad_cur else (0, 0)))
            b += bytes([s])
        elif op == 104:
            b += bytes([r.getrandbits(8)])
        elif op == 7:
            k, i = g.flag()
            b += bytes([k]) + be16(i) + bytes([r.choice((0, 1, 2, 3, 7))])
        elif op == 9:
            s = r.choice((0, 0, 1, 1, 1, 2, 2, 3, 4, 4, 5, 5, 6, 0x80))
            b += bytes([s])
            if s == 0:
                k, i = g.flag()
                b += bytes([k]) + be16(i) + bytes([r.choice((0, 1, 2)), r.choice((0, 0, 1))])
            elif s == 1:
                k1, v1 = g.value()
                k2, v2 = g.value()
                b += bytes([k1]) + be32(v1) + bytes([r.choice((0, 1, 2, 3, 4, 5, 6)), k2]) + be32(v2)
            elif s == 2:
                b += bytes([r.randrange(12)]) + be32(r.choice((r.getrandbits(32), 1 << r.randrange(32), 0, 0xFFFFFFFF))) + \
                    bytes([r.choice((0, 1, 2, 3)), r.choice((0, 0, 1))])
            elif s == 3:
                b += bytes([r.choice((0, 1, 2, 3))]) + be16(r.choice((0, 1, 2, 3, r.randrange(-5, 50))))
            elif s == 4:
                k, ind, v = g.search()
                b += bytes([k, ind]) + be16(v)
            elif s == 5:
                b += bytes([r.choice((0, 0, 1, 1, 2))]) + be16(r.choice((r.randrange(0x80), r.randrange(0x100), r.randrange(0x200))))
            jump = len(b)
            b += b"\0\0"
        elif op == 8:
            k1, v1 = g.value(settable=True)
            k2, v2 = g.value()
            b += bytes([k1]) + be32(v1) + bytes([r.choice(tuple(range(10)) + (12,)), k2]) + be32(v2)
        elif op == 10:
            b += bytes([r.choice(tuple(range(13)) + (250, 251, 252, 253, 254, 255, 250, 254) + (r.randrange(256),))])
        elif op == 11:
            k, ind, v = g.search()
            b += bytes([k, ind]) + be16(v)
            bad_cur = True
        elif op == 111:
            ind = r.choice((0, 1, 2))
            b += bytes([ind]) + be16(r.randrange(0x80) if ind == 1 else r.getrandbits(16))
        elif op == 29:
            b += bytes([r.getrandbits(8)]) + be16(r.getrandbits(16)) + bytes([r.getrandbits(8)])
        elif op == 55:
            b += bytes([r.randrange(12)]) + be32(r.getrandbits(32)) + bytes([r.choice((0, 1, 2))])
        elif op == 100:
            k, v = g.action()
            b += bytes([k]) + be16(v)
        elif op == 101:
            m = r.choice((0, 1, 2, 3, 4, 5, 9, 10, 12, 17))
            b += bytes([m])
            for _ in range(m):
                k, v = g.action()
                b += bytes([r.choice((0, 1, 5, 10, 50, 255)), k]) + be16(v)
        elif op == 30:
            k, ind, v = g.search()
            b += bytes([r.choice((0, 1, 2)), k, ind]) + be16(v)
        elif op == 81:
            b += bytes(r.getrandbits(8) for _ in range(3))
        ins.append((b, jump))
    if single:
        return ins
    ins.append((bytes([r.choice(UNMAPPED)]), None))
    return ins


def assemble(rng, ins, start):
    offs, o = [], start
    for b, _ in ins:
        offs.append(o)
        o += len(b)
    code = bytearray()
    for i, (b, jump) in enumerate(ins):
        b = bytearray(b)
        if jump is not None:
            at = offs[i] + jump
            if rng.random() < 0.08:
                w = -at  # pc 0: the loop stops
            else:
                w = offs[rng.randrange(i + 1, len(ins))] - at
            b[jump:jump + 2] = struct.pack(">h", w)
        code += b
    return bytes(code)


def part1_ins(g, op, bad_cur):
    """One part-1 instruction (bytes, jump, sets_bad_cur) for op 6's mixed programs."""
    b, jump = gen_program(g, not bad_cur, n=1, force_op=op)[0]
    return b, jump, op == 11


def gen_case(rng, op, tabs):
    seed = rng.getrandbits(48)
    g = Gen(rng, tabs)
    cur_ok = rng.random() < 0.85
    a1 = a2 = 0
    prog = b""
    if op == 1:
        a1 = rng.choice(tuple(range(13)) + (250, 251, 252, 253, 254, 255) * 2 + (rng.randrange(256), -1))
    elif op == 2:
        a1, a2 = g.action()
        if rng.random() < 0.05:
            a1 = rng.choice((-1, 3, 5))
    elif op == 3:
        prog = assemble(rng, gen_program(g, cur_ok), 0x10)
        if len(prog) + 0x10 > CODE_N:
            prog = prog[:CODE_N - 0x10 - 1] + b"\0"
    elif op in (4, 5):
        a1 = rng.randrange(24)
        a2 = rng.choice((rng.randrange(0x80), rng.randrange(0x100), rng.randrange(0x200), 0x7F, 0x80, 0xFF, 0x100))
    elif op == 6:
        ins = m62.gen_program2(g, cur_ok, lambda o, bc: part1_ins(g, o, bc))
        ins.append((bytes([rng.choice(UNMAPPED)]), None))
        prog = assemble(rng, ins, 0x10)
        if len(prog) + 0x10 > CODE_N:
            prog = prog[:CODE_N - 0x10 - 1] + b"\0"
    c = dict(op=op, a1=s32(a1), a2=s32(a2), prog=prog, seed=seed, cur_ok=cur_ok,
             party_slots=5 if rng.random() < 0.85 else rng.choice((0, 1, 3, 4, -1)), bag=rng.choice((0, 0, 1, 2)),
             flag_ret=rng.choice((0, 1)), rand_val=rng.getrandbits(31), rand_raw=1 if rng.random() < 0.1 else 0,
             ex=[0] * 6, efc_ret=0, msg_salt=0)
    if op in (6, 7, 8):
        m62.gen_case_extra(rng, op, c, tabs)
    elif op == 10:
        m64.gen_case10(rng, c)
    return c


def build(c, nmon, objs, menu, lst, code_addr, tbl_addr=0, efc_addr=0, big_tbl=0):
    """The case's BattleClass image, regions, bag, gil and learned bits (from its own seed)."""
    rng = random.Random(c["seed"])
    op = c["op"]
    b = bytearray(rng.randbytes(BSIZE))

    def w32(off, v):
        struct.pack_into("<I", b, off, v & 0xFFFFFFFF)

    def w64(off, v):
        struct.pack_into("<Q", b, off, v)

    def aptr(k):
        return B + ACT0 + k * ACT
    depth = rng.choice((0, 0, 1, 2, 3, rng.randrange(0, 31))) if op not in (3, 6, 7, 8, 9) or rng.random() < 0.97 else -1
    w32(0x81C0, depth)
    serial = rng.randrange(0, 1000)
    w32(0x8130, serial)
    for f in range(33):
        e = 0x81CC + (f - 1) * 0x2C
        w32(e + 8, serial + rng.choice((0, 0, 0, 1, 5)) if rng.random() < 0.97 else serial - 1)
        w32(e + 0xC, rng.randrange(13))
        w32(e + 0x10, rng.randrange(13) if c["cur_ok"] else rng.choice((-1, 13, 99, -100, 0x7FFFFFFF)))
        w32(e + 0x14, 0x10 if rng.random() < 0.97 else 0)
        w32(e + 0x24, -1 if rng.random() < 0.6 else rng.randrange(0, 13))
        w32(e + 0x28, rng.randrange(-1, 13))
    w64(0x81B8, code_addr)
    for k in range(13):
        a = ACT0 + k * ACT
        b[a] = (1 if rng.random() < 0.97 else rng.choice((2, 0x80))) if rng.random() < 0.75 else 0
        w32(a + 4, k)
        side = 0 if k < 5 else 1
        if rng.random() < 0.05:
            side = rng.choice((0, 1, 2))
        w32(a + 0x14, side)
        w32(a + 0x10, rng.randrange(0, 6) if rng.random() < 0.6 else rng.randrange(0, nmon if side else 24))
        w64(a + 8, ROSTER + rng.randrange(24) * MEMBER)
        b[a + 0xB4] = rng.choice((0, 0, 0, 0x80, 0x40, 0xC0, 2, rng.getrandbits(8)))
        w32(a + 0x470, rng.randrange(0, NITEMS))
        for off in (0x28, 0x2C, 0x30, 0x34, 0x38):
            w32(a + off, rng.choice((0, 1, 7, 99, 500, 9999, rng.randrange(0, 10000), s32(rng.getrandbits(32)))))
        w32(a + 0x41C, rng.randrange(4))
        for j in range(4):
            w64(a + 0x448 + 8 * j, aptr(rng.randrange(13)) if rng.random() < 0.85 else 0)
            w32(a + 0x434 + 4 * j, rng.choice((0, 1, 4, 5, 9, rng.randrange(13))))
        w64(a + 0x4F0, aptr(rng.randrange(13)))
        w64(a + 0x618, aptr(rng.randrange(13)))
        b[a + 0x504] = rng.choice((0, 0, 1))
        w64(a + 0x648, objs + k * OSIZE)
        w32(a + 0x4F8, rng.choice((0, 1, 2, 2, 3)))
        w32(a + 0x4FC, rng.choice((0, 1, 2, 3, rng.randrange(-5, 50))))
    # (BattleScriptExec: the counts stay in 0..12 -- TargetLoad(8)'s id table is the +0x8b6c counts, so a
    # count of 13 / -1 there becomes a target outside the actors / a null one that op 220 / 221 sub 3 reads.)
    small = (0, 1, 2, 3, 4, 5, 8, 12, rng.randrange(0, 13))
    n = rng.choice(small if op in (3, 6, 7, 8, 9) else (0, 1, 2, 3, 4, 5, 8, 13, rng.randrange(0, 14), -1))
    w32(0x7E9C, n)
    for i in range(16):
        w64(0x7EA0 + 8 * i, aptr(rng.randrange(13)) if (op in (3, 6, 7, 8, 9) or rng.random() < 0.85) else 0)
    w32(0x7F08, rng.choice(small if op in (3, 6, 7, 8, 9) else (0, 1, 2, 3, 5, 8, 13, rng.randrange(14), -1, 16)))
    for i in range(16):
        w64(0x7F10 + 8 * i, aptr(rng.randrange(13)) if (op in (3, 6, 7, 8, 9) or rng.random() < 0.85) else 0)
    w32(0x6D78, rng.choice(small if op in (3, 6, 7, 8, 9) else (0, 1, 2, 3, 4, 5, 8, 13, rng.randrange(14), -1)))
    for i in range(13):
        w64(0x6D80 + 8 * i, aptr(rng.randrange(13)) if (op in (3, 6, 7, 8, 9) or rng.random() < 0.9) else 0)
    for k in range(9):
        w32(0x8B6C + 4 * k, rng.choice(small if op in (3, 6, 7, 8, 9) else (0, 1, 2, 3, 4, 5, 7, 8, 12, 13, -1, rng.randrange(0, 14))))
        for i in range(13):
            w32(0x89CC + 0x34 * k + 4 * i, rng.randrange(13) if (op in (3, 6, 7, 8, 9) or rng.random() < 0.85) else -1)
    r = rng.random()
    if r < 0.2:
        w32(0x7DE0, 0)
    elif r < 0.7:
        w32(0x7DE0, rng.randrange(1, 50))
        w32(0x7DC0, rng.randrange(0, 5000))
    has_list = rng.random() < 0.9
    w64(0x7D80, lst if has_list else 0)
    w32(0x7D88, rng.choice((0, 1, 2, 5, 16, rng.randrange(17), -1)) if has_list else rng.choice((0, -1)))
    w64(0x6E40, menu)
    obj = bytearray(rng.randbytes(13 * OSIZE))
    mb = bytearray(rng.randbytes(MENU_N))
    struct.pack_into("<Q", mb, 0xB0, menu + 0xC0)
    struct.pack_into("<Q", mb, 0xC8, menu + 0xE0)
    lb = bytearray(LIST_N)
    for i in range(16):
        if rng.random() < 0.6:
            struct.pack_into("<Q", lb, 8 * i, 0x10000000 + rng.randrange(1, 1 << 20) * 16)
    money = [rng.choice((0, 1, 1000, 99999999, rng.randrange(0, 100000000))) for _ in range(3)]
    counts, order = [0] * NITEMS, [0] * NITEMS
    ids = [rng.randrange(1, NITEMS) for _ in range(rng.randrange(0, 40))]
    for j, i in enumerate(ids):
        counts[i] = rng.choice((1, 5, 98, 99, rng.randrange(0, 100)))
        if counts[i] and i not in order:
            order[j] = i
    learned = bytes(rng.getrandbits(8) & rng.getrandbits(8) for _ in range(3 * 0x20 + 3 * 0x10))
    code = bytearray(rng.randbytes(CODE_N))
    code[0x10:0x10 + len(c["prog"])] = c["prog"]
    tbl, efc = m62.build_extra(c, b, obj, None, tbl_addr, efc_addr, B, ACT0, ACT, OSIZE, aptr)
    m64.build_extra(c, b, big_tbl)
    return b, bytes(obj), bytes(mb), bytes(lb), money, counts, order, learned, bytes(code), tbl, efc


def main():
    so, obb_path, cases_bin = sys.argv[1:4]
    from unicorn.arm64_const import UC_ARM64_REG_W8
    n_cases = int(sys.argv[4]) if len(sys.argv) > 4 else 3000
    seed = int(sys.argv[5]) if len(sys.argv) > 5 else 61
    e = emu_core.Emu(so)
    if e.boot(obb_path) != 1:
        print("emu_bscexec: LoadBootData failed")
        return 1
    o = obbmod.Obb(obb_path)
    boot, bsc = o.read("boot_data.dat"), o.read("bsc.dat")
    e.stub("_ZN3App17setMemoryListTypeEi", 0)
    e.stub("_ZN3App19resetMemoryListTypeEv", 0)
    nmon = e.r32(G + 0x343B8)
    tabs = (e.r32(G + 0x343E0), e.r32(G + 0x343E4))
    slots_p = e.r64(0x45CA60)
    counts_p, order_p = e.r64(G + 0x25338), e.r64(G + 0x25340)
    code_addr, objs, menu, lst = e.alloc(CODE_N), e.alloc(13 * OSIZE), e.alloc(MENU_N), e.alloc(LIST_N)
    tbl_addr, efc_addr, txt_buf = e.alloc(m62.TBL_N), e.alloc(m62.EFC_N), e.alloc(0x200)
    # Milestone 64: the real bsc.dat behind the battle-script BufferControl (GameClass+0x4df38, as emu_bsc),
    # the 0x1000-entry battle message table op 9 points [BattleClass+8] at, and the _MALLOC heap region.
    bsc_addr = e.alloc(len(bsc) + 16, bsc + bytes(16))
    e.w32(G + 0x4DF38 + 8, 1)
    e.w64(G + 0x4DF38 + 0x10, bsc_addr)
    e.w32(G + 0x4DF38 + 0x18, len(bsc))
    big_tbl = e.alloc(8 * m64.BIG_N, b"".join(struct.pack("<Q", 0x20000000 + m62.STR_N * i) for i in range(m64.BIG_N)))
    heap = e.alloc(m64.HEAP_N)
    ents = m64.entries(bsc)
    print("emu_bscexec: bsc.dat %d bytes, %d real script entries (table, script, type)" % (len(bsc), len(ents)))
    print("emu_bscexec: %d monsters, %d spells, %d command abilities, party slots %d" % (nmon, tabs[0], tabs[1],
                                                                                         e.r32(slots_p)))
    # The roster: the boot members, +0x30 their own index (op 9 sub 5's member), random learned bits.
    rr = random.Random(seed * 7 + 1)
    roster = bytearray(e.uc.mem_read(ROSTER, 24 * MEMBER))
    for m in range(24):
        roster[m * MEMBER + 0x30] = m if rr.random() < 0.9 else rr.randrange(24)
        roster[m * MEMBER + 0x31] = rr.getrandbits(8)
        for j in range(0x20):
            roster[m * MEMBER + 0x5C + j] = rr.getrandbits(8) & rr.getrandbits(8)
        for j in range(0x10):
            roster[m * MEMBER + 0x9C + j] = rr.getrandbits(8) & rr.getrandbits(8)
        for j in range(32):
            struct.pack_into("<I", roster, m * MEMBER + 0x138 + 4 * j, rr.getrandbits(32))
    e.uc.mem_write(ROSTER, bytes(roster))

    state = {"calls": [], "low": None, "flag": 0, "rand": 0, "raw": 0, "efc_ret": 0, "salt": 0, "bg": (0, 0),
             "op": 0}
    ops_seen = {}
    spins = []

    def call(*v):
        state["calls"].extend(v)

    def actor(p):
        if p == 0:
            return -1
        d = p - B - ACT0
        return d // ACT if 0 <= d < 13 * ACT and d % ACT == 0 else -2

    def h_rand(emu):
        n = s32(emu.arg(1))
        call(1, n)
        if state["raw"]:
            return state["rand"]
        return state["rand"] % n if n > 0 else 0

    def h_reset(emu):
        call(11, actor(emu.arg(1)), 0, 0, 0)
        emu.uc.mem_write(emu.arg(1) + 0x504, b"\0")
        return 0

    def rec(which, nargs):
        def f(emu):
            if which == 9:
                call(19, -1, 0, 0, 0)
            elif which == 6:
                call(16, actor(emu.arg(2)), s32(emu.arg(1)), s32(emu.arg(4)), actor(emu.arg(3)))
            else:
                a = s32(emu.arg(2)) if nargs > 0 else 0
                bb = (emu.arg(3) & 1) if nargs > 1 else 0
                call(10 + which, actor(emu.arg(1)), a, bb, 0)
            return 0
        return f
    e.hook(e.syms["_ZN9GameClass4RandEi"], h_rand)
    e.hook(e.syms["_ZN10FieldClass13IsFlagEnabledEii"],
           lambda emu: (call(2, s32(emu.arg(1)), s32(emu.arg(2))), state["flag"])[1])
    e.hook(e.syms["_ZN10FieldClass7SetFlagEiib"],
           lambda emu: (call(3, s32(emu.arg(1)), s32(emu.arg(2)), emu.arg(3) & 1), 0)[1])
    e.hook(e.syms["_ZN11BattleClass14SetChrWaitAnimER6BTLACT"], lambda emu: (call(4, actor(emu.arg(1))), 0)[1])
    e.hook(e.syms["_ZN11BattleClass16SetPlayerBasePosER6BTLACT"], lambda emu: (call(5, actor(emu.arg(1))), 0)[1])
    e.hook(e.syms["_ZN11BattleClass10SetCommandER6BTLACTi"], rec(0, 1))
    e.hook(e.syms["_ZN11BattleClass11ResetActionER6BTLACT"], h_reset)
    e.hook(e.syms["_ZN11BattleClass12ClearCommandER6BTLACT"], rec(2, 0))
    e.hook(e.syms["_ZN11BattleClass11ClsChrGuardER6BTLACT"], rec(3, 0))
    e.hook(e.syms["_ZN11BattleClass13ClsWaitEffectER6BTLACT"], rec(4, 0))
    e.hook(e.syms["_ZN11BattleClass11InitATBWaitER6BTLACT"], rec(5, 0))
    e.hook(e.syms["_ZN11BattleClass15SetAtkTargetBufEiP6BTLACTS1_i"], rec(6, 0))
    e.hook(e.syms["_ZN11BattleClass13SetPlayActionER6BTLACTi"], rec(7, 1))
    e.hook(e.syms["_ZN11BattleClass14SetStartActionER6BTLACTib"], rec(8, 2))
    e.hook(e.syms["_ZN11BattleClass18CheckEnemyPositionEv"], rec(9, 0))
    e.hook(e.syms["_Z5_FREEPv"], lambda emu: (call(20, emu.arg(0) & 0x7FFFFFFF), 0)[1])
    m62.install_hooks(e, state, call, actor, B, objs, OSIZE, 0x20000000, txt_buf, efc_addr)
    m64.install_hooks(e, state, call, heap)

    def h_dispatch(uc, address, size, _):  # BattleScriptExec's opcode byte (str w8, [+0x81e4])
        if state["op"] == 9:
            o = uc.reg_read(UC_ARM64_REG_W8) & 0xFF
            ops_seen[o] = ops_seen.get(o, 0) + 1
    e.uc.hook_add(UC_HOOK_CODE, h_dispatch, begin=0x38C5E8, end=0x38C5E8)
    e.uc.ctl_remove_cache(0x38C5E8, 0x38C5EC)
    seen = set()

    def cov(uc, address, size, _):
        seen.add(address)
    for runs in RANGES.values():
        for lo, hi in runs:
            e.uc.hook_add(UC_HOOK_CODE, cov, begin=lo, end=hi - 4)
            e.uc.ctl_remove_cache(lo, hi)

    def low(uc, access, address, size, value, _):
        if state["low"] is None:
            state["low"] = (address, uc.reg_read(UC_ARM64_REG_PC))
    e.uc.hook_add(UC_HOOK_MEM_READ, low, begin=0, end=0xFFF)

    only = {int(x) for x in os.environ.get("EMU_OPS", "").split(",") if x}
    tot_w = TOT_W
    cases = []
    for op in sorted(set(WEIGHT) | {9}):
        rng = random.Random(seed * 1000 + op)
        n = max(20, n_cases * WEIGHT.get(op, 0) // tot_w)
        if op == 9:  # every real entry once per 3000 cases of the schedule (at least once)
            n = len(ents) * max(1, n_cases // 3000)
            if os.environ.get("EMU_REAL_N"):  # (debugging: only the first entries)
                n = int(os.environ["EMU_REAL_N"])
            cs = []
            for i in range(n):
                c = gen_case(rng, 3, tabs)
                c.update(op=9, prog=b"")
                m64.gen_case9(rng, i, ents, c)
                cs.append(c)
        else:
            cs = [gen_case(rng, op, tabs) for _ in range(n)]
        if not only or op in only:
            cases += cs
    header = struct.pack("<QQQQQQQQQQ", B, ROSTER, code_addr, objs, menu, lst, tbl_addr, efc_addr, bsc_addr, heap) + \
        bytes(roster)
    REG_N = 13 * OSIZE + MENU_N + LIST_N + m62.TBL_N + m62.EFC_N + m64.HEAP_N
    RO_N = 24 * MEMBER
    rec_n = 8 + 4 + 4 * NCALLS + BSIZE + REG_N + 8 * NITEMS + 12 + RO_N
    per, cover, mism = {}, {}, 0
    with tempfile.TemporaryDirectory() as td:
        boot_path, bsc_path = os.path.join(td, "boot_data.dat"), os.path.join(td, "bsc.dat")
        open(boot_path, "wb").write(boot)
        open(bsc_path, "wb").write(bsc)
        for c0 in range(0, len(cases), CHUNK):
            chunk = cases[c0:c0 + CHUNK]
            built = [build(c, nmon, objs, menu, lst, code_addr, tbl_addr, efc_addr, big_tbl) for c in chunk]
            cin, cout = os.path.join(td, "cases.bin"), os.path.join(td, "out.bin")
            with open(cin, "wb") as f:
                f.write(header)
                for c, (b, obj, mb, lb, money, counts, order, learned, code, tbl, efc) in zip(chunk, built):
                    f.write(struct.pack("<11i", c["op"], c["a1"], c["a2"], c["party_slots"], c["bag"], *money,
                                        c["flag_ret"], c["rand_val"], c["rand_raw"]))
                    f.write(struct.pack("<2i6i", c["efc_ret"], c["msg_salt"], *c["ex"]))
                    f.write(struct.pack("<%di" % NITEMS, *counts) + struct.pack("<%di" % NITEMS, *order))
                    f.write(learned + code + b + obj + mb + lb + tbl + efc + bytes(m64.HEAP_N) + bytes(roster))
            cmd = [cases_bin] + (["--canary"] if os.environ.get("EMU_CANARY") else []) + [boot_path, bsc_path, cin, cout]
            r = subprocess.run(cmd, capture_output=True, text=True)
            if r.returncode:
                print("emu_bscexec: bscexec_cases failed (%d): %s" % (r.returncode, r.stderr.strip()[-400:]))
                return 1
            port = open(cout, "rb").read()
            for j, (c, (b, obj, mb, lb, money, counts, order, learned, code, tbl, efc)) in enumerate(zip(chunk, built)):
                i = c0 + j
                op = c["op"]
                e.uc.mem_write(B, bytes(b))
                e.uc.mem_write(objs, obj)
                e.uc.mem_write(menu, mb)
                e.uc.mem_write(lst, lb)
                e.uc.mem_write(code_addr, code)
                e.uc.mem_write(tbl_addr, tbl)
                e.uc.mem_write(efc_addr, efc)
                e.uc.mem_write(heap, bytes(m64.HEAP_N))
                if op == 10:
                    e.uc.mem_write(txt_buf, m64.text10(c) + b"\0")
                e.uc.mem_write(ROSTER, bytes(roster))
                e.w32(slots_p, c["party_slots"])
                e.w32(G + 0x21730, c["bag"])
                e.uc.mem_write(G + 0x21494, learned[:0x60])
                e.uc.mem_write(G + 0x214F4, learned[0x60:])
                e.uc.mem_write(G + 0x21488, struct.pack("<3i", *money))
                e.uc.mem_write(counts_p, struct.pack("<%di" % NITEMS, *counts))
                e.uc.mem_write(order_p, struct.pack("<%di" % NITEMS, *order))
                state.update(calls=[], flag=c["flag_ret"], rand=c["rand_val"], raw=c["rand_raw"],
                             efc_ret=(efc_addr + c["efc_ret"]) if c["efc_ret"] else 0, salt=c["msg_salt"], op=op)
                fn = m62.FN.get(op) or m64.FN.get(op) or (RANGES[op][0][0] if op in RANGES else 0)
                ex = c["ex"]
                p_ret0 = struct.unpack_from("<Q", port, j * rec_n)[0]
                if op == 9 and p_ret0 == (1 << 64) - 1:
                    # The port's script never yielded (1M+ callee records): the original must not return
                    # either within 4M instructions; the case is dropped (counted, listed) either way.
                    act = B + ACT0 + ex[1] * ACT
                    e.call(m64.START, B, c["a1"], act, ex[0], c["a2"])
                    if ex[3] >= 0:
                        e.call(m64.START, B, ex[3], act, ex[5], ex[4])
                    from unicorn.arm64_const import UC_ARM64_REG_LR, UC_ARM64_REG_SP
                    returned, f = True, 0
                    while returned and f < ex[2] and s32(e.r32(B + 0x81C0)) >= 0:
                        e.uc.reg_write(emu_core.ARGS[0], B)
                        e.uc.reg_write(UC_ARM64_REG_SP, emu_core.STACK - 0x1000)
                        e.uc.reg_write(UC_ARM64_REG_LR, emu_core.RET)
                        try:
                            e.uc.emu_start(m64.EXEC, emu_core.RET, count=4_000_000)
                        except Exception:
                            pass
                        returned = e.uc.reg_read(UC_ARM64_REG_PC) == emu_core.RET
                        f += 1
                    spins.append((i, c["a1"], c["a2"], ex[0], ex[3], ex[4], ex[5], returned))
                    per.setdefault(op, [0, 0])[0] += 1
                    if returned:
                        mism += 1
                        per[op][1] += 1
                        print("emu_bscexec: MISMATCH case %d: the port spins, the original returns" % i)
                    continue
                try:
                    if op in (1, 3, 6):
                        raw = e.call(fn, B, c["a1"])
                    elif op == 7:
                        raw = e.call(fn, B, c["a1"], ex[0], ex[1])
                    elif op == 8:  # (emu_core.call sets x0..x5: the 7th argument goes in x6 here)
                        e.uc.reg_write(UC_ARM64_REG_X6, ex[3] & 0xFFFFFFFFFFFFFFFF)
                        raw = e.call(fn, B, c["a1"], c["a2"], B + ACT0 + ex[0] * ACT, B + ACT0 + ex[1] * ACT, ex[2])
                    elif op == 2:
                        raw = e.call(fn, B, c["a1"], c["a2"])
                    elif op == 9:
                        act = B + ACT0 + ex[1] * ACT
                        s1 = e.call(m64.START, B, c["a1"], act, ex[0], c["a2"]) & 1
                        s2 = (e.call(m64.START, B, ex[3], act, ex[5], ex[4]) & 1) if ex[3] >= 0 else 0
                        f = 0
                        while f < ex[2] and s32(e.r32(B + 0x81C0)) >= 0:
                            e.call(m64.EXEC, B)
                            f += 1
                        raw = s1 | (s2 << 1) | (f << 8)
                    elif op == 10:
                        raw = e.call(fn, B, txt_buf)
                    else:
                        raw = e.call(fn, G, c["a1"], c["a2"])
                except Exception as ex:  # the original faulted: a generator bug, reported as a mismatch
                    print("emu_bscexec: FAULT case %d %s(%d, %d) prog %s: %s (pc %#x)" % (
                        i, NAMES[op], c["a1"], c["a2"], c["prog"].hex(), ex, e.uc.reg_read(UC_ARM64_REG_PC)))
                    mism += 1
                    per.setdefault(op, [0, 0])[1] += 1
                    continue
                ret = raw if op in (8, 9) else 0 if op in (7, 10) else raw & 1
                e_img = bytes(e.uc.mem_read(B, BSIZE))
                e_reg = bytes(e.uc.mem_read(objs, 13 * OSIZE)) + bytes(e.uc.mem_read(menu, MENU_N)) + \
                    bytes(e.uc.mem_read(lst, LIST_N)) + bytes(e.uc.mem_read(tbl_addr, m62.TBL_N)) + \
                    bytes(e.uc.mem_read(efc_addr, m62.EFC_N)) + bytes(e.uc.mem_read(heap, m64.HEAP_N))
                e_ro = bytes(e.uc.mem_read(ROSTER, RO_N))
                e_bag = bytes(e.uc.mem_read(counts_p, 4 * NITEMS)) + bytes(e.uc.mem_read(order_p, 4 * NITEMS))
                e_money = bytes(e.uc.mem_read(G + 0x21488, 12))
                p = port[j * rec_n:(j + 1) * rec_n]
                p_ret, p_nc = struct.unpack_from("<Qi", p, 0)
                p_calls = list(struct.unpack_from("<%di" % NCALLS, p, 12))[:min(p_nc, NCALLS)]
                q = 12 + 4 * NCALLS
                p_img = p[q:q + BSIZE]
                q += BSIZE
                p_reg = p[q:q + REG_N]
                q += REG_N
                p_bag = p[q:q + 8 * NITEMS]
                p_money = p[q + 8 * NITEMS:q + 8 * NITEMS + 12]
                p_ro = p[q + 8 * NITEMS + 12:q + 8 * NITEMS + 12 + RO_N]
                diffs = []
                if p_ret != ret:
                    diffs.append("ret port %#x emu %#x" % (p_ret, ret))
                if p_nc != len(state["calls"]) or p_calls != state["calls"][:NCALLS]:
                    diffs.append("calls port %s emu %s" % (p_calls, state["calls"]))
                if p_img != e_img:
                    ks = [k for k in range(BSIZE) if p_img[k] != e_img[k]]
                    diffs.append("image %d bytes differ, first %s" % (len(ks), ["+%#x port %02x emu %02x" % (
                        k, p_img[k], e_img[k]) for k in ks[:6]]))
                if p_reg != e_reg:
                    ks = [k for k in range(len(e_reg)) if p_reg[k] != e_reg[k]]
                    diffs.append("regions %d bytes differ, first %s" % (len(ks), ["+%#x" % k for k in ks[:6]]))
                if p_bag != e_bag:
                    diffs.append("bag differs")
                if p_money != e_money:
                    diffs.append("gil differs")
                if p_ro != e_ro:
                    ks = [k for k in range(RO_N) if p_ro[k] != e_ro[k]]
                    diffs.append("roster %d bytes differ, first %s" % (len(ks), ["+%#x" % k for k in ks[:6]]))
                if state["low"] is not None:
                    diffs.append("emulated read below 0x1000 at %#x (pc %#x)" % state["low"])
                    state["low"] = None
                cv = cover.setdefault(op, {})

                def cnt(key, cond_=True):
                    cv[key] = cv.get(key, 0) + (1 if cond_ else 0)
                cnt("true", ret == 1)
                if op in (3, 6, 9):
                    cnt("changed", e_img != bytes(b))
                if op == 9:
                    cnt("started", ret & 1)
                    cnt("frames", (ret >> 8) > 0)
                    cnt("ended", s32(e.r32(B + 0x81C0)) < 0)
                t = per.setdefault(op, [0, 0])
                t[0] += 1
                if diffs:
                    t[1] += 1
                    mism += 1
                    if mism <= 10:
                        print("emu_bscexec: MISMATCH case %d %s(%d, %d) prog %s: %s" %
                              (i, NAMES[op], c["a1"], c["a2"], c["prog"].hex(), "; ".join(diffs)))
    for op in sorted(per):
        cv = ", ".join("%s %d" % kv for kv in sorted(cover.get(op, {}).items()))
        print("emu_bscexec: %-18s %5d cases, %d mismatches%s" % (NAMES[op], per[op][0], per[op][1],
                                                                 " (" + cv + ")" if cv else ""))
    for op, runs in sorted(RANGES.items()):
        if only and op not in only:
            continue
        addrs = [x for lo, hi in runs for x in range(lo, hi, 4)]
        missing = [hex(x) for x in addrs if x not in seen]
        if os.environ.get("EMU_MISSING"):
            print("emu_bscexec: missing", NAMES[op], " ".join(missing))
        print("emu_bscexec: coverage %-18s %d / %d instructions%s" % (NAMES[op], len(addrs) - len(missing), len(addrs),
              (" (not run: %s)" % " ".join(missing[:12])) if missing else ""))
    if spins:
        print("emu_bscexec: %d real-script cases dropped (the script never yields on that state, both sides): %s" % (
            len(spins), " ".join("%d:(%d,%d,t%d)" % sp[:4] for sp in spins[:20])))
    if ops_seen:
        print("emu_bscexec: real-script opcodes run (%d distinct): %s" % (len(ops_seen), " ".join(
            "%d:%d" % kv for kv in sorted(ops_seen.items()))))
    print("emu_bscexec: %d cases, %d mismatches" % (len(cases), mism))
    return 1 if mism else 0


if __name__ == "__main__":
    sys.exit(main())
