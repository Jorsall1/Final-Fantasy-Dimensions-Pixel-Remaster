#!/usr/bin/env python3
"""emu_var.py -- FieldClass's script flags / variables, references, conditions and resets (game/field_var.cpp, M80).

Each case is a FieldClass flag / variable region (FieldClass+0xe464..+0xf2cc: the pseudo variable words, the six-group
flag and variable banks), the byte +0xdc36, GameClass+0x19fe0 (scenario), +0xc (language), +0x1a174 (flag type 5),
+0x3447c (menu flags), the parameter words +0xf46c (10), a MoveScript result block (17 words), the encount table
[FieldClass+0xac8] (256 words) and the member look bytes (GameClass + m * 0x4c4 + 0x1a236 / 0x1a239, m 0..31). The
original runs a sequence of operations under unicorn and the port (tools/parity/var_cases) runs the same sequence;
after every operation the whole state, the return value (or string) and the ordered log of every outside call (with
arguments) must be identical.

Hooked (and logged): GameClass::_sprintf (formatted by its %d / %s list), GameClass::Rand, the reference kinds
GetReference tail-calls (Chara, Party, Event, Item, Battle, Etc, MapPosition, Map), GameClass::GetMemberNo /
GetControlMemberPos / GetPartyMemberID and FieldClass::InitControlMember (each answers the op's next scripted value).
Every function under test, GetBuffToWord and the name tables run for real (MoveScript itself for the six opcodes).

Generator constraints (both sides): the group word stays 0..5 (5:2 is only written with 0..5 or > 0xfe, +0xe470 is
0..5); work variables 0..15 hold 0..31 (indirect operands read them) and no generated write reaches them or the
group words with another value; every generated index stays inside the region (the port counts any other access in
State::oob, part of the snapshot).

usage: emu_var.py <libjniproxy.so> <var_cases> [cases] [seed]
EMU_CANARY=1 runs the port's canary (must mismatch); EMU_MISSING=1 lists unrun instructions.
"""
import os
import random
import re
import struct
import subprocess
import sys
import tempfile

import emu_core
from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ, UcError
from unicorn.arm64_const import (UC_ARM64_REG_LR, UC_ARM64_REG_PC, UC_ARM64_REG_SP, UC_ARM64_REG_X6,
                                 UC_ARM64_REG_X7)

G = emu_core.GAME
F = G + 0x350D0
LIMIT = 2_000_000
BASE, END = 0xE464, 0xF2CC
RSIZE = END - BASE
NREG = 17
NENC = 256
NOUT = 16
LINE_SZ = 64
NRV = 16
PROTECT = [(0xE470, 0xE478), (0xE9AC, 0xE9EC)]  # the group words, work variables 0..15
FLAG_BASE = {0: (0xE478, 0), 1: (0xE494, 0x40), 2: (0xE488, 0), 3: (0xE614, 0x40), 4: (0xE794, 4)}
VAR_BASE = {0: (0xE7AC, 0), 1: (0xEA2C, 0x140), 2: (0xE9AC, 0), 3: (0xF1AC, 0), 4: (0xF20C, 0x20)}
FLAG_SIZE = [4, 16, 3, 16, 1, 1]
VAR_SIZE = [128, 80, 32, 24, 8, 8]

P = "_ZN10FieldClass"
OPS = [  # (op, name, symbol, return kind: i int, s string, v void)
    (1, "GetFlagSize", P + "11GetFlagSizeEi", "i"),
    (2, "GetVariableSize", P + "15GetVariableSizeEi", "i"),
    (3, "GetFlagValue", P + "12GetFlagValueEii", "i"),
    (4, "SetFlagValue", P + "12SetFlagValueEiii", "v"),
    (5, "SetFlag", P + "7SetFlagEiib", "v"),
    (6, "IndexToBit", P + "10IndexToBitEi", "i"),
    (7, "IndexToOffset", P + "13IndexToOffsetEi", "i"),
    (8, "GetVariable", P + "11GetVariableEii", "i"),
    (9, "SetVariable", P + "11SetVariableEiii", "v"),
    (10, "IsFlagEnabled", P + "13IsFlagEnabledEii", "b"),
    (11, "ScriptIf", P + "8ScriptIfEPcPi", "v"),
    (12, "GetReferenceIndex", P + "17GetReferenceIndexEbi", "i"),
    (13, "GetReference", P + "12GetReferenceEiiii", "i"),
    (14, "CheckCondition", P + "14CheckConditionEiii", "b"),
    (15, "SetRegistryNegative", P + "19SetRegistryNegativeEPii", "v"),
    (16, "SetReferenceFlag", P + "16SetReferenceFlagEiii", "v"),
    (17, "GetReferenceFlag", P + "16GetReferenceFlagEiii", "i"),
    (18, "SetReferenceVariable", P + "20SetReferenceVariableEiiiiiii", "v"),
    (19, "GetReferenceVariable", P + "20GetReferenceVariableEiii", "i"),
    (20, "CalculateVariable", P + "17CalculateVariableEiii", "i"),
    (21, "GetReferenceName", P + "16GetReferenceNameEi", "s"),
    (22, "GetReferenceOperator", P + "20GetReferenceOperatorEiii", "i"),
    (23, "GetReferenceFlagState", P + "21GetReferenceFlagStateEiii", "b"),
    (24, "GetReferenceConstant", P + "20GetReferenceConstantEiii", "i"),
    (25, "GetReferenceInput", P + "17GetReferenceInputEiii", "i"),
    (26, "GetReferenceRandom", P + "18GetReferenceRandomEiii", "i"),
    (27, "GetReferenceEncount", P + "19GetReferenceEncountEiii", "i"),
    (28, "GetFlagName", P + "11GetFlagNameEi", "s"),
    (29, "GetVariableName", P + "15GetVariableNameEi", "s"),
    (30, "GetOperatorName", P + "15GetOperatorNameEi", "s"),
    (31, "GetCalcOperatorName", P + "19GetCalcOperatorNameEi", "s"),
    (32, "InitFlags()", P + "9InitFlagsEv", "v"),
    (33, "InitFlags(int)", P + "9InitFlagsEi", "v"),
    (34, "InitVariables()", P + "13InitVariablesEv", "v"),
    (35, "InitVariables(int)", P + "13InitVariablesEi", "v"),
    (36, "InitFlagAndVariableOfStart", P + "26InitFlagAndVariableOfStartEv", "v"),
    (37, "InitFlagAndVariableOfSelect", P + "27InitFlagAndVariableOfSelectEv", "v"),
    (38, "InitFlagAndVariableOfLoad", P + "25InitFlagAndVariableOfLoadEv", "v"),
    (39, "InitFlagAndVariableOfContinue", P + "29InitFlagAndVariableOfContinueEv", "v"),
    (40, "InitFlagAndVariableOfReload", P + "27InitFlagAndVariableOfReloadEv", "v"),
    (41, "KeyWaitParamToKeyFlags", P + "22KeyWaitParamToKeyFlagsEi", "i"),
    (42, "KeyWaitParamToVariableType", P + "26KeyWaitParamToVariableTypeEi", "i"),
    (43, "KeyWaitParamToVariableIndex", P + "27KeyWaitParamToVariableIndexEi", "i"),
    (44, "GetInputKeys", P + "12GetInputKeysEii", "i"),
    (45, "GetBuffToLong", "_Z13GetBuffToLongPci", "i"),
    (46, "ReadScriptVariableParamsOfShort", P + "31ReadScriptVariableParamsOfShortEPciiPi", "v"),
    (47, "ReadScriptVariableParamsOfByte", P + "30ReadScriptVariableParamsOfByteEPciiPi", "v"),
    (48, "ReadScriptVariableParams", P + "24ReadScriptVariableParamsEPciiPii", "v"),
    (49, "MoveScript(var op)", P + "10MoveScriptEPcPi", "v"),
]
NAMES = {o: n for o, n, _, _ in OPS}
SYM = {o: s for o, _, s, _ in OPS}
RET = {o: r for o, _, _, r in OPS}
RANGES = {
    "GetBuffToLong": (0x38219C, 0x3821C4), "KeyWaitParamToKeyFlags": (0x3C25F4, 0x3C25FC),
    "GetInputKeys": (0x3C25FC, 0x3C2650), "KeyWaitParamToVariableType": (0x3C2650, 0x3C2658),
    "KeyWaitParamToVariableIndex": (0x3C2658, 0x3C2660), "GetFlagName": (0x3C3A98, 0x3C3AC0),
    "GetVariableName": (0x3C3AC0, 0x3C3AE8), "GetOperatorName": (0x3C3AE8, 0x3C3B10),
    "GetCalcOperatorName": (0x3C3B10, 0x3C3B38), "InitFlags()": (0x3C3B38, 0x3C3CA4),
    "InitFlags(int)": (0x3C3CA4, 0x3C3D08), "InitVariables()": (0x3C3D08, 0x3C3E74),
    "InitVariables(int)": (0x3C3E74, 0x3C3ED8), "InitFlagAndVariableOfStart": (0x3C3ED8, 0x3C3F90),
    "InitFlagAndVariableOfSelect": (0x3C3F90, 0x3C40B4), "InitFlagAndVariableOfLoad": (0x3C40B4, 0x3C41D8),
    "InitFlagAndVariableOfContinue": (0x3C41D8, 0x3C42FC), "InitFlagAndVariableOfReload": (0x3C42FC, 0x3C44F4),
    "GetFlagSize": (0x3CC0E8, 0x3CC0F8), "GetVariableSize": (0x3CC0F8, 0x3CC108),
    "GetFlagValue": (0x3CC108, 0x3CC1E8), "SetFlagValue": (0x3CC1E8, 0x3CC284), "SetFlag": (0x3CC284, 0x3CC39C),
    "IndexToBit": (0x3CC39C, 0x3CC3A8), "IndexToOffset": (0x3CC3A8, 0x3CC3BC), "GetVariable": (0x3CC3BC, 0x3CC524),
    "SetVariable": (0x3CC524, 0x3CC634), "IsFlagEnabled": (0x3CC634, 0x3CC72C), "ScriptIf": (0x3CCD10, 0x3CCF54),
    "GetReferenceIndex": (0x3CCF54, 0x3CCF6C), "GetReference": (0x3CCF6C, 0x3CD290),
    "CheckCondition": (0x3CD290, 0x3CD370), "SetRegistryNegative": (0x3CD370, 0x3CD37C),
    "SetReferenceFlag": (0x3CD37C, 0x3CD6A4), "GetReferenceFlag": (0x3CD6A4, 0x3CD798),
    "SetReferenceVariable": (0x3CD798, 0x3CDA04), "GetReferenceVariable": (0x3CDA04, 0x3CDA10),
    "CalculateVariable": (0x3CDA10, 0x3CDAE4), "GetReferenceName": (0x3CDAE4, 0x3CDB0C),
    "GetReferenceOperator": (0x3CDB0C, 0x3CDB1C), "GetReferenceFlagState": (0x3CDB1C, 0x3CDB28),
    "GetReferenceConstant": (0x3CF0C8, 0x3CF0D0), "GetReferenceInput": (0x3CF0D0, 0x3CF0D8),
    "GetReferenceRandom": (0x3CF524, 0x3CF57C), "GetReferenceEncount": (0x3CF764, 0x3CF778),
    "ReadScriptVariableParamsOfShort": (0x3D5944, 0x3D59D4), "ReadScriptVariableParamsOfByte": (0x3D5ADC, 0x3D5B30),
    "ReadScriptVariableParams": (0x3D6138, 0x3D61F4),
    "MoveScript VARIABLE": (0x3D2CB0, 0x3D2DD0), "MoveScript FLAG": (0x3D2DD0, 0x3D2E2C),
    "MoveScript MEMBER_ANIME_CHANGE": (0x3D32B4, 0x3D3370), "MoveScript IF": (0x3D3CF8, 0x3D3D28),
    "MoveScript VARIABLE_SET_LIST": (0x3D43D0, 0x3D4520), "MoveScript MENU_FLAGS_CONTROL": (0x3D45B0, 0x3D462C),
}
# The dead instructions (proof: each repeats the branch right before it on unchanged flags, so it can only run when
# that branch was not taken, i.e. when its own condition is false).
DEAD = {0x3CC120, 0x3CC290, 0x3CC314, 0x3CC318, 0x3CC3E0, 0x3CC660, 0x3CCFDC, 0x3CD3F4, 0x3CD6CC}
HOOKS = [  # (log kind, symbol, number of int args after this)
    (3, P + "17GetReferenceCharaEiii", 3), (4, P + "17GetReferencePartyEiii", 3),
    (5, P + "17GetReferenceEventEiii", 3), (6, P + "16GetReferenceItemEiii", 3),
    (7, P + "18GetReferenceBattleEiii", 3), (8, P + "15GetReferenceEtcEiii", 3),
    (9, P + "23GetReferenceMapPositionEiii", 3), (10, P + "15GetReferenceMapEiii", 3),
    (11, "_ZN9GameClass11GetMemberNoEi", 1), (12, "_ZN9GameClass19GetControlMemberPosEv", 0),
    (13, "_ZN9GameClass16GetPartyMemberIDEi", 1), (14, P + "17InitControlMemberEv", 0),
]


def s32(v):
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v >> 31 else v


def ranges_ok(base, stride, lo, hi, write):
    """Every word base + stride * g + 4 i (g 0..5, i lo..hi) inside the region (and off the protected words)."""
    for g in range(6):
        for off in (base + stride * g + 4 * lo, base + stride * g + 4 * hi):
            if off < BASE or off + 4 > END:
                return False
        if write:
            a, b = base + stride * g + 4 * lo, base + stride * g + 4 * hi + 4
            for p0, p1 in PROTECT:
                if a < p1 and p0 < b:
                    return False
    return True


def gen_cases(n_cases, seed):
    rng = random.Random(seed)

    def small(lo, hi):
        return rng.randrange(lo, hi + 1)

    def word():
        return rng.choice((0, 0, 1, small(0, 31), small(-50, 50), rng.getrandbits(32) - (1 << 31),
                           1 << small(0, 31), -1))

    def var_index(t, write):
        """An index of variable type t (0..4) whose word stays inside the region (and off the protected ones)."""
        base, stride = VAR_BASE[t]
        size = VAR_SIZE[t]
        for _ in range(50):
            r = rng.random()
            if r < 0.75:
                i = small(0, size - 1)
            elif r < 0.9:
                i = small(size, size + 60)
            else:
                i = small(-60, -1)
            if write and t == 2 and i < 16:
                continue
            if ranges_ok(base, stride, i, i, write):
                return i
        return size - 1

    def flag_index(t, write, bit=True):
        """A bit index (bit) or word index of flag type t (0..4) inside the region."""
        base, stride = FLAG_BASE[t]
        size = FLAG_SIZE[t]
        for _ in range(50):
            r = rng.random()
            w = small(0, size - 1) if r < 0.8 else small(size, size + 30) if r < 0.92 else small(-20, -1)
            if not ranges_ok(base, stride, w, w, write):
                continue
            if not bit:
                return w
            # A bit index i with i / 32 (toward zero) == w.
            if w >= 0:
                return w * 32 + small(0, 31)
            return w * 32 - small(0, 31)
        return 0

    def any_type():
        return rng.choice((0, 1, 2, 3, 4, 5, 5, small(-3, 9)))

    def flag_args(write):
        t = any_type()
        if 0 <= t <= 4:
            return t, flag_index(t, write)
        return t, rng.choice((small(0, 31), small(-40, 80), word()))

    def var_args(write, set5_safe=True):
        t = any_type()
        if 0 <= t <= 4:
            return t, var_index(t, write)
        if t == 5:
            i = rng.choice((0, 1, 2, 3, 4, 5, 6, 7, 8, small(-3, 12)))
            if write and i == 2 and not set5_safe:
                i = 3
            return t, i
        return t, small(-5, 40)

    def work_value(i):
        """A value for work variable i (indirect operands read 0..15; variable 15 is VARIABLE's indirect type, so it
        never holds 2, 4 or 5)."""
        return rng.choice((0, 1, 3, 6, 9)) if i == 15 else small(0, 31)

    def set5_value(i):
        if i == 2:
            return rng.choice((0, 1, 2, 3, 4, 5, 0xFF, 0x100, 1000, 0xFE % 6))
        return word()

    def ref_args(write_free):
        """(kind, a, b, c) for GetReference."""
        kind = rng.choice((0, 1, 1, 2, 3, 3, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 15, 16, 17, 18, 18,
                           small(-3, 22)))
        a, b, c = word(), word(), word()
        if kind == 0:
            c = small(-12, 9)
        elif kind == 1:
            b, c = flag_args(False)
        elif kind == 3:
            b, c = var_args(False)
        elif kind == 15:
            b, c = small(-100, 100), small(-100, 100)
        elif kind == 18:
            a, b = small(0, 35), small(0, 5)
            if rng.random() < 0.2:
                a, b = small(-5, 40), small(-10, 10)
                if not 0 <= a * 6 + b < NENC:
                    a, b = 1, 1
        return kind, a, b, c

    def be16(v):
        return struct.pack(">H", v & 0xFFFF)

    def be32(v):
        return struct.pack(">i", s32(v))

    def put(line, pos, data):
        line[pos:pos + len(data)] = data

    def s16(v):
        v &= 0xFFFF
        return v - 0x10000 if v >> 15 else v

    def ref_side(mask, shift):
        """One reference's (kind, a16, b16, c32) and its mask bits (shift + 0..2 for a / b / c): a set bit makes
        the word a work variable 0..15 index (which holds 0..31; never kind 0's c: s_Operators has 10 entries;
        never kind 18's a / b: the encount table has 256 words)."""
        kind, a, b, c = ref_args(False)
        kind = kind if 0 <= kind <= 255 else 19
        a, b = s16(a), s16(b)
        vals = [a, b, c]
        for j in range(3):
            bit = 1 << (shift + j)
            if not mask & bit:
                continue
            # (Kinds 1 / 3: the type word picks the index range, so it stays literal, and variable type 4's
            # 8 words x 6 groups end the region, so its index stays literal too.)
            if ((kind == 0 and j == 2) or (kind == 18 and j < 2) or (kind in (1, 3) and j == 1) or
                    (kind == 3 and j == 2 and b == 4)):
                mask &= ~bit
            else:
                vals[j] = small(0, 15)
        return kind, vals, mask

    def gen_line(code):
        line = bytearray(rng.getrandbits(8) for _ in range(LINE_SZ))
        line[0] = code
        if code == 0x03:  # VARIABLE {kind, mask, s16 type, index, calc, a, b, s32 c}
            t, i = var_args(True, set5_safe=False)
            if t == 2 and i < 16:
                i = 16 + (i & 15)
            if t == 5 and i == 2:
                i = 3
            calc = rng.choice((0, 1, 2, 3, 4, 5, 6, 7, 8, small(-2, 11)))
            mask = rng.getrandbits(6) & ~3
            kind, vals, mask = ref_side(mask, 3)
            if mask & 4:
                calc = small(0, 15)
            r = rng.random()
            if r < 0.08:  # the type from work variable 15 (0, 1, 3, 6 or 9) with an index every one of them keeps
                mask |= 1
                t, i = 15, small(16, 23)
            elif r < 0.16:  # the index from a work variable 0..15 (0..31) of type 0, 1 or 3
                mask |= 2
                t, i = rng.choice((0, 1, 3)), small(0, 15)
            line[1], line[2] = kind, mask
            put(line, 3, be16(s16(t)) + be16(s16(i)) + be16(calc) + be16(vals[0]) + be16(vals[1]) + be32(vals[2]))
        elif code == 0x3D:  # IF {mask, b2, kind, s16 a, b, s32 c, b12, kind, s16 a, b, s32 c, s16 op, s16 line}
            mask = rng.getrandbits(7)
            ka, va, mask = ref_side(mask, 0)
            kb, vb, mask = ref_side(mask, 3)
            op = rng.choice((0, 1, 2, 3, 4, 5, 6, 7, 8, small(-2, 12)))
            if mask & 0x40:
                op = small(0, 15)
            line[1], line[3], line[0xD] = mask, ka, kb
            put(line, 4, be16(va[0]) + be16(va[1]) + be32(va[2]))
            put(line, 0xE, be16(vb[0]) + be16(vb[1]) + be32(vb[2]))
            put(line, 0x16, be16(op) + be16(small(-5, 400)))
        elif code == 0x04:  # FLAG {mask, type, index, control}
            t, i = flag_args(True)
            ctl = rng.choice((0, 1, 2, 0, 1, 2, small(-2, 5)))
            mask = rng.choice((0, 0, 4, rng.getrandbits(3)))
            vals = [t, i, ctl]
            for j in range(3):
                if (mask >> j) & 1:
                    vals[j] = small(0, 15)
            if mask & 1 and not mask & 2:
                vals[1] = small(0, 127)  # a type from a work variable (0..31): keep the index inside every bank
            line[1] = mask
            put(line, 2, be16(vals[0]) + be16(vals[1]) + be16(vals[2]))
        elif code == 0x1A:  # MEMBER_ANIME_CHANGE {mask, member, +0xb9, +0xb6}
            mask = rng.choice((0, 0, rng.getrandbits(3)))
            vals = [small(0, 31), small(-200, 300), small(-300, 300)]
            for j in range(3):
                if (mask >> j) & 1:
                    vals[j] = small(0, 15)
            line[1] = mask
            put(line, 2, be16(vals[0]) + be16(vals[1]) + be16(vals[2]))
        elif code == 0x6B:  # VARIABLE_SET_LIST {type, n, n x {index, value}}
            t = any_type()
            n = rng.choice((0, 1, 2, small(0, 9)))
            line[1], line[2] = t & 0xFF, n
            t = line[1]
            for k in range(n):
                if 0 <= t <= 4:
                    i = var_index(t, True)
                    v = word() if t != 2 or i >= 16 else work_value(i)
                elif t == 5:
                    i = rng.choice((0, 1, 2, 3, 4, 5, 6, 7, small(-3, 12)))
                    v = set5_value(i)
                else:
                    i, v = small(-5, 40), word()
                put(line, 3 + 6 * k, be16(i) + be32(v))
        elif code == 0x70:  # MENU_FLAGS_CONTROL {values, mask}
            put(line, 1, be16(rng.getrandbits(16) - 32768) + be16(rng.getrandbits(16) - 32768))
        return line

    cases = []
    for _ in range(n_cases):
        region = bytearray(RSIZE)
        for o in range(0, RSIZE, 4):
            struct.pack_into("<i", region, o, s32(word()))
        for o in range(0xE9AC, 0xE9EC, 4):
            struct.pack_into("<i", region, o - BASE, work_value((o - 0xE9AC) // 4))
        struct.pack_into("<i", region, 0xE470 - BASE, small(0, 5))
        struct.pack_into("<i", region, 0xE474 - BASE, small(0, 5))
        c = {"region": bytes(region), "dc36": rng.choice((0, 1)), "chapter": small(0, 15),
             "language": rng.choice((0, 1, 2, 5, 5, small(0, 9))), "sys": rng.getrandbits(32),
             "menu": rng.choice((0xFFFFFFFF, 0, rng.getrandbits(32))),
             "f46c": [word() for _ in range(10)], "reg": [small(-9, 99) for _ in range(NREG)],
             "enc": [word() for _ in range(NENC)]}
        ops = []
        for _ in range(small(1, 24)):
            o = {"op": 0, "a": [0] * 8, "line": bytes(LINE_SZ), "rv": [small(0, 3) if rng.random() < 0.5 else word()
                                                                       for _ in range(NRV)]}
            op = rng.choice(list(range(1, 49)) + [49] * 30 + [8, 9, 3, 13, 13, 16, 16, 18, 18, 11, 11])
            a = o["a"]
            if op == 1:
                a[0] = small(0, 21)
            elif op == 2:
                a[0] = small(-6, 15)
            elif op == 3:
                t = any_type()
                a[0], a[1] = t, (flag_index(t, False, bit=False) if 0 <= t <= 4 else word())
            elif op == 4:
                t = any_type()
                a[0], a[1], a[2] = t, (flag_index(t, True, bit=False) if 0 <= t <= 4 else word()), word()
            elif op == 5:
                a[0], a[1] = flag_args(True)
                a[2] = rng.choice((0, 1))
            elif op in (6, 7):
                a[0] = word()
            elif op == 8:
                a[0], a[1] = var_args(False)
            elif op == 9:
                a[0], a[1] = var_args(True)
                a[2] = set5_value(a[1]) if a[0] == 5 else (work_value(a[1]) if a[0] == 2 and a[1] < 16 else word())
            elif op == 10:
                a[0], a[1] = flag_args(False)
            elif op == 12:
                a[0] = rng.choice((0, 1))
                a[1] = small(0, 31) if a[0] else word()
                if a[0] and rng.random() < 0.2:
                    a[1] = var_index(2, False)
            elif op == 13:
                a[0:4] = ref_args(False)
            elif op in (14, 20):
                a[0], a[1], a[2] = word(), rng.choice((0, 1, 2, 3, 4, 5, 6, 7, 8, small(-3, 12))), word()
                if rng.random() < 0.25:
                    a[2] = a[0]
                if op == 20 and rng.random() < 0.15:
                    a[2] = rng.choice((0, -1))
                    a[0] = rng.choice((a[0], -(1 << 31)))
            elif op == 15:
                a[0] = small(-50, 500)
            elif op == 16:
                a[0], a[1] = flag_args(True)
                a[2] = rng.choice((0, 1, 2, 0, 1, 2, small(-3, 6)))
            elif op == 17:
                a[0] = word()
                a[1], a[2] = flag_args(False)
            elif op == 18:
                t, i = var_args(True, set5_safe=False)
                if t == 2 and i < 16:
                    i = 16 + (i & 15)
                a[0], a[1] = t, i
                a[2] = rng.choice((0, 1, 2, 3, 4, 5, 6, 7, 8, small(-3, 12)))
                a[3:7] = ref_args(False)
                if rng.random() < 0.06:  # the group word through calc 0 and a constant reference
                    a[0], a[1], a[2] = 5, 2, 0
                    a[3:7] = [rng.choice((9, 10)), word(), word(), rng.choice((0, 1, 2, 3, 4, 5, 0xFF, 0x7FFFFFFF))]
            elif op == 19:
                a[0] = word()
                a[1], a[2] = var_args(False)
            elif op in (21, 28, 29, 30, 31):
                a[0] = small(-3, 22)
            elif op in (22,):
                a[0], a[1], a[2] = word(), word(), small(-12, 9)
            elif op in (23, 24, 25):
                a[0], a[1], a[2] = word(), word(), word()
            elif op == 26:
                a[0], a[1], a[2] = word(), small(-1000, 1000), small(-1000, 1000)
                if rng.random() < 0.1:
                    a[1], a[2] = word(), word()
            elif op == 27:
                a[0], a[1], a[2] = small(0, 41), small(0, 5), word()
            elif op == 33:
                a[0] = small(0, 21)
            elif op == 35:
                a[0] = small(-6, 15)
            elif op in (41, 42, 43):
                a[0] = word()
            elif op == 44:
                a[0], a[1] = rng.getrandbits(32), rng.getrandbits(32)
            elif op == 45:
                a[0] = small(0, LINE_SZ - 4)
                o["line"] = bytes(rng.getrandbits(8) for _ in range(LINE_SZ))
            elif op in (46, 47, 48):
                a[0] = small(0, 12)
                a[1] = rng.choice((0, 1, 2, 3, small(-2, 8)))
                a[2] = rng.choice((1, 2, 2, small(-1, 4)))
                line = bytearray(rng.getrandbits(8) for _ in range(LINE_SZ))
                # Indirect values (bit set) index work variables 0..15 (bytes: any 0..255 is fine for 47 / 48's byte
                # form? no: the region holds 0x23c words above +0xe9ac, so bytes stay below 0x100).
                for j in range(8):
                    if (line[a[0]] >> j) & 1:
                        pos = a[0] + 1 + (j if op == 47 or (op == 48 and a[2] == 1) else 2 * j)
                        if pos + 1 < LINE_SZ:
                            if op == 47 or (op == 48 and a[2] == 1):
                                line[pos] = small(0, 255)
                            else:
                                line[pos:pos + 2] = be16(small(-300, 500))
                o["line"] = bytes(line)
            elif op == 49:
                o["line"] = bytes(gen_line(rng.choice((0x03, 0x03, 0x04, 0x04, 0x1A, 0x3D, 0x3D, 0x3D, 0x6B, 0x70))))
            o["op"] = op
            ops.append(o)
        c["ops"] = ops
        cases.append(c)
    return cases


def write_cases(path, cases):
    w = [struct.pack("<i", len(cases))]
    for c in cases:
        w.append(c["region"])
        w.append(struct.pack("<3iII", c["dc36"], c["chapter"], c["language"], c["sys"], c["menu"]))
        w.append(struct.pack("<10i", *[s32(x) for x in c["f46c"]]))
        w.append(struct.pack("<%di" % NREG, *c["reg"]))
        w.append(struct.pack("<%di" % NENC, *[s32(x) for x in c["enc"]]))
        w.append(struct.pack("<i", len(c["ops"])))
        for o in c["ops"]:
            w.append(struct.pack("<9i", o["op"], *[s32(x) for x in o["a"]]))
            w.append(o["line"])
            w.append(struct.pack("<%di" % NRV, *[s32(x) for x in o["rv"]]))
    open(path, "wb").write(b"".join(w))


class Reader:
    def __init__(self, b):
        self.b, self.p = b, 0

    def i(self):
        v = struct.unpack_from("<i", self.b, self.p)[0]
        self.p += 4
        return v

    def ints(self, n):
        v = struct.unpack_from("<%di" % n, self.b, self.p)
        self.p += 4 * n
        return v

    def s(self):
        n = self.i()
        if n < 0:
            return None
        v = self.b[self.p:self.p + n]
        self.p += n
        return bytes(v)


NINTS = 6 + 10 + NREG + NOUT + 64


def read_snap(r):
    ints = r.ints(NINTS)
    region = r.s()
    ret = r.i()
    rs = r.s()
    calls = []
    for _ in range(r.i()):
        kind = r.i()
        args = r.ints(r.i())
        strs = tuple(r.s() for _ in range(r.i()))
        calls.append((kind, tuple(args), strs))
    return ints, region, ret, rs, tuple(calls)


FMT_RE = re.compile(rb"%[ds]")


def main():
    so, cases_bin = sys.argv[1:3]
    n_cases = int(sys.argv[3]) if len(sys.argv) > 3 else 2000
    seed = int(sys.argv[4]) if len(sys.argv) > 4 else 80
    e = emu_core.Emu(so)
    with tempfile.TemporaryDirectory() as td:
        return run(e, cases_bin, td, n_cases, seed)


def run(e, cases_bin, td, n_cases, seed):
    cases = gen_cases(n_cases, seed)
    cin, cout = os.path.join(td, "cases.bin"), os.path.join(td, "out.bin")
    write_cases(cin, cases)
    canary = ["--canary"] if os.environ.get("EMU_CANARY") else []
    r = subprocess.run([cases_bin] + canary + [cin, cout], capture_output=True, text=True)
    if r.returncode:
        print("emu_var: var_cases failed (%d): %s" % (r.returncode, r.stderr.strip()[-400:]))
        return 1
    port = Reader(open(cout, "rb").read())
    st = {"calls": [], "op": None, "low": False, "k": 0}

    def cstr_b(a):
        if not a:
            return None
        out = bytearray()
        while True:
            ch = e.r8(a + len(out))
            if not ch:
                return bytes(out)
            out.append(ch)

    def log(kind, args=(), strs=()):
        st["calls"].append((kind, tuple(s32(a) for a in args), tuple(strs)))

    def nxt():
        v = st["op"]["rv"][st["k"] % NRV]
        st["k"] += 1
        return v & 0xFFFFFFFF

    def h_sprintf(m):
        fmt = cstr_b(m.arg(1))
        regs = [m.arg(2), m.arg(3), m.arg(4), m.arg(5), e.uc.reg_read(UC_ARM64_REG_X6), e.uc.reg_read(UC_ARM64_REG_X7)]
        ints, s = [], None
        for k, spec in enumerate(FMT_RE.findall(fmt)):
            if spec == b"%d":
                ints.append(regs[k])
            else:
                s = cstr_b(regs[k])
        log(1, ints, (fmt, s))
        return 0
    e.hook(e.syms["_ZN9GameClass8_sprintfEPKcz"], h_sprintf)

    def h_rand(m):
        log(2, (m.arg(1),))
        return nxt()
    e.hook(e.syms["_ZN9GameClass4RandEi"], h_rand)
    for kind, sym, n in HOOKS:
        e.hook(e.syms[sym], (lambda kind, n: lambda m: log(kind, tuple(m.arg(1 + j) for j in range(n))) or nxt())(kind, n))

    def h_low(uc, access, addr, size, value, _):
        st["low"] = True
        uc.emu_stop()
    e.uc.hook_add(UC_HOOK_MEM_READ, h_low, begin=0, end=0xFFF)

    seen = set()

    def h_cov(uc, addr, size, _):
        seen.add(addr)
    for lo, hi in RANGES.values():
        e.uc.hook_add(UC_HOOK_CODE, h_cov, begin=lo, end=hi - 1)
        e.uc.ctl_remove_cache(lo, hi)

    def call(op, args):
        a = e.syms[SYM[op]]
        regs = list(args) if op == 45 else [F] + list(args)
        for reg, v in zip(emu_core.ARGS + (UC_ARM64_REG_X6, UC_ARM64_REG_X7), regs[:8]):
            e.uc.reg_write(reg, v & 0xFFFFFFFFFFFFFFFF)
        e.uc.reg_write(UC_ARM64_REG_SP, emu_core.STACK - 0x1000)
        e.uc.reg_write(UC_ARM64_REG_LR, emu_core.RET)
        try:
            e.uc.emu_start(a, emu_core.RET, count=LIMIT)
        except UcError as ex:
            raise RuntimeError("fault in %s (case %d line %s): %s pc %#x" % (NAMES[op], st["ci"], bytes(e.uc.mem_read(LINE, 0x1c)).hex(), ex, e.uc.reg_read(UC_ARM64_REG_PC)))
        if st["low"]:
            raise RuntimeError("%s loaded below 0x1000 at pc %#x" % (NAMES[op], e.uc.reg_read(UC_ARM64_REG_PC)))
        if e.uc.reg_read(UC_ARM64_REG_PC) != emu_core.RET:
            raise RuntimeError("%s did not return (pc %#x)" % (NAMES[op], e.uc.reg_read(UC_ARM64_REG_PC)))
        return e.uc.reg_read(emu_core.ARGS[0])

    LINE = e.alloc(LINE_SZ + 16, bytes(LINE_SZ + 16))
    REG = e.alloc(4 * NREG, bytes(4 * NREG))
    OUT = e.alloc(4 * NOUT, bytes(4 * NOUT))
    ENC = e.alloc(4 * NENC, bytes(4 * NENC))
    e.w64(F + 0xAC8, ENC)

    def looks():
        v = []
        for m in range(32):
            b = G + m * 0x4C4
            v += [e.r8(b + 0x1A239), e.r16s(b + 0x1A236)]
        return tuple(v)

    def snap(ret, rs):
        ints = (e.r8(F + 0xDC36), e.r32(G + 0x19FE0), e.r32(G + 0xC), e.r32(G + 0x1A174), e.r32(G + 0x3447C), 0) + \
            struct.unpack("<10i", bytes(e.uc.mem_read(F + 0xF46C, 40))) + \
            struct.unpack("<%di" % NREG, bytes(e.uc.mem_read(REG, 4 * NREG))) + \
            struct.unpack("<%di" % NOUT, bytes(e.uc.mem_read(OUT, 4 * NOUT))) + looks()
        return ints, bytes(e.uc.mem_read(F + BASE, RSIZE)), ret, rs, tuple(st["calls"])

    mism = 0
    per = {}
    n_snaps = 0
    hits = {"jump": 0, "no_jump": 0, "log": 0, "group_restore": 0, "init_control": 0, "set5": 0, "div0": 0}
    for ci, c in enumerate(cases):
        st["case"] = c
        st["ci"] = ci
        e.uc.mem_write(F + BASE, c["region"])
        e.uc.mem_write(F + 0xDC36, bytes([c["dc36"]]))
        e.w32(G + 0x19FE0, c["chapter"])
        e.w32(G + 0xC, c["language"])
        e.uc.mem_write(G + 0x1A174, struct.pack("<I", c["sys"]))
        e.uc.mem_write(G + 0x3447C, struct.pack("<I", c["menu"]))
        e.uc.mem_write(F + 0xF46C, struct.pack("<10i", *[s32(x) for x in c["f46c"]]))
        e.uc.mem_write(REG, struct.pack("<%di" % NREG, *c["reg"]))
        e.uc.mem_write(ENC, struct.pack("<%di" % NENC, *[s32(x) for x in c["enc"]]))
        for m in range(32):
            b = G + m * 0x4C4
            e.uc.mem_write(b + 0x1A236, bytes(4))
        oi = -1
        for oi, o in enumerate(c["ops"]):
            st["op"] = o
            st["calls"] = []
            st["low"] = False
            st["k"] = 0
            op = o["op"]
            a = o["a"]
            e.uc.mem_write(LINE, o["line"])
            e.uc.mem_write(OUT, bytes(4 * NOUT))
            if op in (11,):
                args = [LINE, REG]
            elif op == 15:
                args = [REG, a[0]]
            elif op == 45:
                args = [LINE, a[0]]
            elif op in (46, 47):
                args = [LINE, a[0], a[1], OUT]
            elif op == 48:
                args = [LINE, a[0], a[1], OUT, a[2]]
            elif op == 49:
                args = [LINE, REG]
            else:
                args = a
            reg_before = bytes(e.uc.mem_read(REG, 4 * NREG))
            raw = call(op, args)
            kind = RET[op]
            ret, rs = 0, None
            if kind == "i":
                ret = s32(raw)
            elif kind == "b":
                ret = raw & 0xFF
            elif kind == "s":
                rs = cstr_b(raw)
            mine = snap(ret, rs)
            if op in (11, 49) and (op == 11 or o["line"][0] == 0x3D):
                hits["jump" if bytes(e.uc.mem_read(REG, 4 * NREG)) != reg_before else "no_jump"] += 1
            if any(k == 1 for k, _, _ in st["calls"]):
                hits["log"] += 1
            if any(k == 14 for k, _, _ in st["calls"]):
                hits["init_control"] += 1
            if op == 9 and a[0] == 5:
                hits["set5"] += 1
                if a[1] == 2 and s32(a[2]) > 0xFE:
                    hits["group_restore"] += 1
            if op == 20 and a[1] in (4, 5) and a[2] == 0:
                hits["div0"] += 1
            theirs = read_snap(port)
            n_snaps += 1
            t = per.setdefault(op, [0, 0])
            t[0] += 1
            if mine != theirs:
                t[1] += 1
                mism += 1
                if mism <= 6:
                    print("emu_var: MISMATCH case %d op %d %s args %r line %s:" % (ci, oi, NAMES[op], a,
                                                                                    o["line"][:0x1C].hex()))
                    labels = ("state", "region", "ret", "str", "calls")
                    for i, lab in enumerate(labels):
                        if mine[i] != theirs[i]:
                            if i == 0:
                                d = [(k, theirs[0][k], mine[0][k]) for k in range(len(mine[0])) if theirs[0][k] != mine[0][k]]
                                print("   state (index, port, emu): %r" % d)
                            elif i == 1:
                                d = [(hex(BASE + k), theirs[1][k:k + 4].hex(), mine[1][k:k + 4].hex())
                                     for k in range(0, RSIZE, 4) if theirs[1][k:k + 4] != mine[1][k:k + 4]]
                                print("   region (offset, port, emu): %r" % d[:12])
                            else:
                                print("   %s: port %r\n   %s  emu %r" % (lab, theirs[i], " " * len(lab), mine[i]))
                break
        else:
            continue
        for _ in range(oi + 1, len(c["ops"])):
            read_snap(port)
    for op in sorted(per):
        print("emu_var: %-34s %6d ops, %d mismatches" % (NAMES[op], per[op][0], per[op][1]))
    for k, v in hits.items():
        print("emu_var: %s %d" % (k, v))
    for nm, (lo, hi) in RANGES.items():
        n = (hi - lo) // 4
        missing = [hex(x) for x in range(lo, hi, 4) if x not in seen and x not in DEAD]
        dead = len([x for x in range(lo, hi, 4) if x in DEAD])
        if os.environ.get("EMU_MISSING") and missing:
            print("emu_var: missing", nm, " ".join(missing))
        print("emu_var: coverage %-32s %d / %d instructions%s%s" % (
            nm, n - len(missing) - dead, n, (" + %d dead" % dead) if dead else "",
            (" (not run: %s)" % " ".join(missing[:12])) if missing else ""))
    print("emu_var: %d cases, %d operations, %d mismatches" % (len(cases), n_snaps, mism))
    return 1 if mism else 0


if __name__ == "__main__":
    sys.exit(main())
