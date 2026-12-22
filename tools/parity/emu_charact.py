#!/usr/bin/env python3
"""emu_charact.py -- FieldClass's chara command / action core (game/field_charact.cpp, M73).

Each case is a FieldClass field state: 64 charas at +0xc8 stride from +0xc68 (the words the action code reads are
shaped, the rest random), the chara command lists +0x7a68 (32 per slot), the 64 MtxAnmCtrl at +0x3e68 (0xf0 each),
the anime type table [+0xfbc8], the player pointer +0x9a68, a map (+0xdaf0 chip attribute table, +0xdc18.. size,
layer records), map events (+0xf3d8 / +0xf3e0), the trigger queue +0xf2cc, field_constant.dat [GameClass+0x44c90]
and GameClass+0x169cc. The original runs a sequence of operations under unicorn and the port
(tools/parity/charact_cases) runs the same sequence; after every operation the 64 charas, the anime controls'
words (+0x60 / +0x84 / +0x88 / +0x94), the trigger queue, the return value and the ordered log of every outside
call (with arguments) must be identical.

Hooked (and logged): GameClass::Rand (the op's scripted values: raw[j % 16] % n, 0 for n <= 0), MtxAnmCtrl::Exec,
CheckEventAppear(char *) (bit `op index & 7` of data +0x10), GameClass::_sprintf. Everything else (SetAnimeID,
GetParabolaY, MATH_MIN / MAX, CheckMovePass, MoveCharaPassiveHit, the CompressTo* helpers) runs for real.

usage: emu_charact.py <libjniproxy.so> <charact_cases> [cases] [seed]
EMU_CANARY=1 runs the port's canary (must mismatch); EMU_CANARY=2 the second one (SetNextCharaCommand ignores flag
0x2000, GetPassFlags skips the event rectangle's bottom edge); EMU_MISSING=1 lists unrun instructions.
"""
import os
import random
import struct
import subprocess
import sys
import tempfile

import charanim_m78 as m78
import player_m79 as m79
import emu_core
from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ, UcError
from unicorn.arm64_const import (UC_ARM64_REG_X19, UC_ARM64_REG_LR, UC_ARM64_REG_PC, UC_ARM64_REG_SP, UC_ARM64_REG_X6,
                                 UC_ARM64_REG_X7)

G = emu_core.GAME
F = G + 0x350D0
CH = F + 0xC68
ANIM = F + 0x3E68
CMDS = F + 0x7A68
LIMIT = 4_000_000
DATA_SZ = 0x30
NWORDS = 0xC8 // 4
MAXW = 12
FC_SZ = 0x200
TBL_SZ = 0x100

S = "_ZN10FieldClass"
OPS = [  # (op id, name, symbol, argument kinds) -- k: chara index -> pointer; s: stack argument
    (1, "SetCharaState", S + "13SetCharaStateEPii", "ki"),
    (2, "SetCharaAppear", S + "14SetCharaAppearEPi", "k"),
    (3, "SetCharaHide", S + "12SetCharaHideEPi", "k"),
    (4, "EndCharaStateEvent", S + "18EndCharaStateEventEPi", "k"),
    (5, "InitCharaStateWait", S + "18InitCharaStateWaitEPi", "k"),
    (6, "InitCharaStateAuto", S + "18InitCharaStateAutoEPi", "k"),
    (7, "InitCharaStateControl", S + "21InitCharaStateControlEPi", "k"),
    (8, "InitCharaStateEvent", S + "19InitCharaStateEventEPi", "k"),
    (9, "InitCharaStateHide", S + "18InitCharaStateHideEPi", "k"),
    (10, "SetCharaEventActionStart", S + "24SetCharaEventActionStartEPiiiii", "kiiii"),
    (11, "SetCharaCommand", S + "15SetCharaCommandEPiib", "kii"),
    (12, "PatternToWaitCommandOfAuto", S + "26PatternToWaitCommandOfAutoEi", "i"),
    (13, "SetNextCharaCommand", S + "19SetNextCharaCommandEPi", "k"),
    (14, "IsCharaActionActive", S + "19IsCharaActionActiveEPi", "k"),
    (15, "MoveCharaAction", S + "15MoveCharaActionEPi", "k"),
    (16, "MoveCharaActionBefore", S + "21MoveCharaActionBeforeEPi", "k"),
    (17, "MoveCharaActionOfWalk", S + "21MoveCharaActionOfWalkEPi", "k"),
    (18, "MoveCharaActionOfJump", S + "21MoveCharaActionOfJumpEPi", "k"),
    (19, "MoveCharaActionOfFly", S + "20MoveCharaActionOfFlyEPi", "k"),
    (20, "MoveCharaActionAfter", S + "20MoveCharaActionAfterEPi", "k"),
    (21, "GetLayerOfPosition", S + "18GetLayerOfPositionEiii", "iii"),
    (22, "UpdateCharaAnimeDir", S + "19UpdateCharaAnimeDirEPi", "k"),
    (23, "IsCharaFrequencyMax", S + "19IsCharaFrequencyMaxEPi", "k"),
    (24, "IsCharaCommandSync", S + "18IsCharaCommandSyncEPii", "ki"),
    (25, "IsValidCharaCommand", S + "19IsValidCharaCommandEPii", "ki"),
    (26, "CommandToAction(c)", S + "15CommandToActionEPii", "ki"),
    (27, "WalkCommandToDirCommand", S + "23WalkCommandToDirCommandEPii", "ki"),
    (28, "CommandToMoveDir(c)", S + "16CommandToMoveDirEPii", "ki"),
    (29, "GetAfterPosition(c,...)", S + "16GetAfterPositionEPiiiiiiii", "kiiiiiis"),
    (30, "CommandToMoveDirOfLook", S + "22CommandToMoveDirOfLookEPii", "ki"),
    (31, "CommandToPose(c)", S + "13CommandToPoseEPii", "ki"),
    (32, "CommandToFrequency(c)", S + "18CommandToFrequencyEPii", "ki"),
    (33, "CommandToAlpha(c)", S + "14CommandToAlphaEPii", "ki"),
    (34, "CommandToFlags(c)", S + "14CommandToFlagsEPii", "ki"),
    (35, "CommandToSpeed(iii)", S + "14CommandToSpeedEiii", "iii"),
    (36, "SetCharaAction", S + "14SetCharaActionEPiiiiiiiii", "kiiiiiiss"),
    (37, "GetAfterPosition(c)", S + "16GetAfterPositionEPi", "k"),
    (38, "CalcCharaAnimeSpeed", S + "19CalcCharaAnimeSpeedEi", "i"),
    (39, "GetCommandFlags", S + "15GetCommandFlagsEi", "i"),
    (40, "CommandToAction(ii)", S + "15CommandToActionEii", "ii"),
    (41, "CommandToMoveDir(iiii)", S + "16CommandToMoveDirEiiii", "iiii"),
    (42, "GetDirOfRelative", S + "16GetDirOfRelativeEiiii", "iiii"),
    (43, "GetDirOfRandom", S + "14GetDirOfRandomEi", "i"),
    (44, "CommandToPose(ii)", S + "13CommandToPoseEii", "ii"),
    (45, "CommandToFrequency(iii)", S + "18CommandToFrequencyEiii", "iii"),
    (46, "CommandToSpeed(c)", S + "14CommandToSpeedEPii", "ki"),
    (47, "CommandToAlpha(ii)", S + "14CommandToAlphaEii", "ii"),
    (48, "CommandToFlags(ii)", S + "14CommandToFlagsEii", "ii"),
    (49, "GetAfterPositionOfWalk", S + "22GetAfterPositionOfWalkEiiii", "iiii"),
    (50, "GetAfterPositionOfJump", S + "22GetAfterPositionOfJumpEPiiiiiiii", "kiiiiiis"),
    (51, "GetCommandTurnCount", S + "19GetCommandTurnCountEi", "i"),
    (52, "CompressPosition(3)", S + "16CompressPositionEiii", "iii"),
    (53, "CompressPosition(5)", S + "16CompressPositionEiiiii", "iiiii"),
    (54, "CompressPosition(4)", S + "16CompressPositionEiiii", "iiii"),
    (55, "GetParabolaY", "_ZN9GameClass12GetParabolaYEiii", "iii"),
    # Milestone 74: the chara ticks and pass-flag helpers (tools/parity/emu_charact.py gen_m74).
    (56, "MoveCharaWait", S + "13MoveCharaWaitEPi", "k"),
    (57, "MoveCharaAuto", S + "13MoveCharaAutoEPi", "k"),
    (58, "MoveCharaHide", S + "13MoveCharaHideEPi", "k"),
    (59, "MoveCharaControl", S + "16MoveCharaControlEPi", "k"),
    (60, "GetPassFlagsOfAuto", S + "18GetPassFlagsOfAutoEPi", "k"),
    (61, "PassFlagsToCharaCommand", S + "23PassFlagsToCharaCommandEib", "ii"),
    (62, "SetMoveCharaControlParam", S + "24SetMoveCharaControlParamEPii", "ki"),
    (63, "GetPassFlagsOfControl", S + "21GetPassFlagsOfControlEPii", "ki"),
    (64, "GetPassFlags(c,i)", S + "12GetPassFlagsEPii", "ki"),
    (65, "KeyStateToMoveFlag", S + "18KeyStateToMoveFlagEi", "i"),
    (66, "GetPassFlags(c,iiii)", S + "12GetPassFlagsEPiiiii", "kiiii"),
    (67, "GetBuffToWord", "_Z13GetBuffToWordPci", "pi"),
    (68, "GameClass::GetBuffToWord", "_ZN9GameClass13GetBuffToWordEPci", "pi"),
    (69, "KeyState", "_ZN9GameClass8KeyStateEi", "i"),
    # Milestone 75: the per-state dispatcher over all 64 charas (gen_m75; every tick runs for real).
    (70, "MoveChara", S + "9MoveCharaEv", ""),
    (71, "InitChara", S + "9InitCharaEv", ""),
    (72, "InitPlayer", S + "10InitPlayerEiiii", "iiii"),
    (73, "InitEventDataOfChara", S + "20InitEventDataOfCharaEPc", "d"),
    # Milestone 76: the chara record writers and the MoveScript chara opcodes (gen_m76; op 81 runs the real
    # FieldClass::MoveScript on a generated line: L = the line buffer, R = the result block FieldClass+0xf428).
    (74, "SetCharaPosition(5)", S + "16SetCharaPositionEPiiiii", "kiiii"),
    (75, "SetCharaPosition(6)", S + "16SetCharaPositionEPiiiiii", "kiiiii"),
    (76, "SetCharaLookDir(2)", S + "15SetCharaLookDirEPii", "ki"),
    (77, "SetCharaLookDir(3)", S + "15SetCharaLookDirEPiib", "kii"),
    (78, "SetLookChara", S + "12SetLookCharaEPi", "k"),
    (79, "InitCharaCommands", S + "17InitCharaCommandsEPi", "k"),
    (80, "IsEventActorActionActive", S + "24IsEventActorActionActiveEi", "i"),
    (81, "MoveScript(chara op)", S + "10MoveScriptEPcPi", "LR"),
]
OPS += m78.OPS  # Milestone 78: the chara anime / image helpers (tools/parity/charanim_m78.py)
OPS += m79.OPS  # Milestone 79: the player tick and its predicates (tools/parity/player_m79.py)
THIS_G = (55, 68, 69) + m79.THIS_G
THIS_NONE = (67,)
NAMES = {o: n for o, n, _, _ in OPS}
SYM = {o: s for o, _, s, _ in OPS}
KINDS = {o: k for o, _, _, k in OPS}
RET_BOOL = (14, 15, 23, 24, 25, 69, 80) + m79.RET_BOOL
RET_VOID = (1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 16, 17, 18, 19, 20, 22, 36, 56, 57, 58, 59, 70, 71, 72, 73, 74, 75,
            76, 77, 78, 79, 81) + m78.RET_VOID + m79.RET_VOID + m79.RET_STR
# The per-op scripted inputs (M74; M73 ops carry the neutral X0): 0 keys (GameClass+0x17544), 1 config
# (GameClass+0x1a140), 2 / 3 touch +6 / +7, 4 FieldClass+0xe468, 5 +0xe46c, 6 +0xc18, 7 +0xc20, 8 +0xfbd0,
# 9 app+0x184 (float bits; the app object [GOT 0x45ca58] holds the GameClass pointer at +0), 10 CalcDir's return, 11 its length (float bits), 12 CalcSubDir's return,
# 13 CheckEventActive's result, 14 CheckSyncEventActive's, 15 GetResultCommonEvent's, 16..23 four (offset, value)
# pokes of chara a[0]'s words before the op (offset -1: none), 24..27 reserved (0).
NX = 28
X0 = [0] * 16 + [-1, 0] * 4 + [0] * 4
NARGS = 9
RANGES = {
    "SetCharaState": (0x3B6704, 0x3B67DC), "SetCharaAppear..SetCharaEventActionStart": (0x3B7034, 0x3B71D8),
    "SetCharaCommand+PatternToWait": (0x3B71F0, 0x3B73C8), "SetNextCharaCommand": (0x3B73C8, 0x3B75D8),
    "IsCharaActionActive+MoveCharaAction": (0x3B7D7C, 0x3B7ECC),
    "MoveCharaActionBefore..After": (0x3B8CAC, 0x3B922C), "GetLayerOfPosition": (0x3B922C, 0x3B9330),
    "UpdateCharaAnimeDir": (0x3B9330, 0x3B9428), "IsCharaFrequencyMax": (0x3B94B4, 0x3B94E8),
    "IsCharaCommandSync+IsValidCharaCommand..CommandToMoveDir(c)": (0x3B97A8, 0x3B9A44),
    "GetAfterPosition(c,...)..SetCharaAction..GetAfterPosition(c)": (0x3B9A60, 0x3BA190),
    "CalcCharaAnimeSpeed..CommandToFlags(ii)": (0x3BA3F0, 0x3BAACC),
    "GetAfterPositionOfWalk..GetCommandTurnCount": (0x3BAACC, 0x3BAE40),
    "CompressPosition*": (0x3CC72C, 0x3CC75C), "GetParabolaY": (0x3EAD34, 0x3EAD5C),
    "MoveCharaWait+Auto+Control": (0x3B75D8, 0x3B7C80), "MoveCharaHide": (0x3B7D78, 0x3B7D7C),
    "GetPassFlagsOfAuto+PassFlagsToCharaCommand": (0x3B7ECC, 0x3B8000),
    "SetMoveCharaControlParam+GetPassFlagsOfControl": (0x3B8028, 0x3B820C),
    "GetPassFlags(c,i)+KeyStateToMoveFlag+GetPassFlags(c,iiii)": (0x3B94E8, 0x3B9784),
    "GetBuffToWord": (0x382128, 0x38213C), "GameClass::GetBuffToWord": (0x3E1CB4, 0x3E1CC8),
    "GameClass::KeyState": (0x3EC7E8, 0x3EC800),
    "MoveChara": (0x3B55DC, 0x3B56C4), "InitChara": (0x3AF570, 0x3AF6FC), "InitPlayer": (0x3B65C0, 0x3B6704),
    "InitEventDataOfChara": (0x3BC1D0, 0x3BC3DC),
    "GetCharaCommands": (0x3B1788, 0x3B179C), "SetCharaPosition(5)": (0x3B6508, 0x3B65A8),
    "SetCharaPosition(6)": (0x3B6F38, 0x3B6FDC), "SetCharaLookDir(2)+(3)": (0x3B7004, 0x3B7034),
    "InitCharaCommands": (0x3BAE5C, 0x3BAE84), "SetLookChara": (0x3BB8D8, 0x3BB8E8),
    "IsEventActorActionActive": (0x3C1FF4, 0x3C2044),
    "MoveScript prologue": (0x3D292C, 0x3D2990), "MoveScript CHARA_OFFSET": (0x3D2AF4, 0x3D2B28),
    "MoveScript LOOK_CHARA..CHARA_HIT": (0x3D3370, 0x3D3668), "MoveScript CHARA_ACTION": (0x3D4308, 0x3D43AC),
    "MoveScript CHARA_PARAM_CHANGE": (0x3D48C8, 0x3D4968), "MoveScript CHARA_POSITION tail": (0x3D4D4C, 0x3D4D68),
    "MoveScript CHARA_OFFSET / PARAM tails": (0x3D4D94, 0x3D4DB8),
    "MoveScript error logs": (0x3D5280, 0x3D52D8), "MoveScript CHARA_PARAM words": (0x3D52FC, 0x3D53A0),
    "MoveScript CHARA_SPEED default": (0x3D553C, 0x3D55AC), "MoveScript epilogue": (0x3D58A8, 0x3D58CC),
}
RANGES.update(m78.RANGES)
RANGES.update(m79.RANGES)
INIT_OPS = (71, 72, 73)
M76_OPS = (74, 75, 76, 77, 78, 79, 80, 81)


def m76_vars(x):
    """Op 81's work variables FieldClass+0xe9ac (256 words, both sides): word i = x[i % 16]."""
    return [x[i % 16] for i in range(256)]


def m76_line(x):
    """Op 81's line: x[16..27] packed little-endian (48 bytes)."""
    return struct.pack("<12i", *[s32(v) for v in x[16:28]])


def m76_fix(chars_ids, line, vars_):
    """Generator constraint (both sides): CHARA_POSITION_CHANGE does not check GetCharaOfEventID (a NULL chara is
    read): its ID must be loaded. Returns the chara index whose ID word to set, or -1."""
    if line[0] != 0x20:
        return -1, 0
    cid = vars_[line[3]] if line[2] & 1 else line[3]
    if cid in chars_ids:
        return -1, 0
    return cid & 63, cid


def event_buf(seed, ev_id):
    """Op 73's 0x40-byte event data (both sides): an LCG byte stream, the ID big-endian at 0, dir byte 0x36 & 7
    (0x797e0 has 8 entries)."""
    b = bytearray(0x40)
    v = seed & 0xFFFFFFFF
    for i in range(0x40):
        v = (v * 1103515245 + 12345) & 0xFFFFFFFF
        b[i] = v >> 24
    b[0:2] = struct.pack(">h", ev_id)
    b[0x36] &= 7
    for i in (0x28, 0x29, 0x2A):  # anime ids index the anime type table (the harness's has 0x100 bytes)
        b[i] %= 41
    b[0x3C] &= 7  # the anime set (+0x9c): row * 9 of the same table
    return bytes(b)
# The command pool: every s_CharaCommandTable command, the list stops (0x31 / 0x33) and unknown ones.
TABLE_CMDS = list(range(0, 0xE)) + list(range(0x10, 0x1E)) + list(range(0x20, 0x2E)) + [0x30, 0x31, 0x32, 0x33] + \
    list(range(0x40, 0x46)) + list(range(0x80, 0x8E)) + [0x90, 0x91]
WALK_CMDS = list(range(0, 0xE))


def s32(v):
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v >> 31 else v


def f32(v):
    return struct.unpack("<I", struct.pack("<f", v))[0]


# CalcDir lengths around MoveCharaControl's thresholds (0.005 / 0.05 dead zones, 0.0375 / 0.075 small-pad walk
# halves, 0.075 / 0.15 big-pad).
PAD_LENS = (0.0, 0.001, 0.004, 0.005, 0.006, 0.03, 0.0375, 0.04, 0.049, 0.05, 0.051, 0.07, 0.074, 0.075, 0.076,
            0.1, 0.149, 0.15, 0.151, 0.2, 0.5)
KEY_BITS = (0x10000, 0x20000, 0x40000, 0x80000, 0x4, 0x100, 0x10, 0x40)


def gen_m74(seed, ci, ops, w, h, m, player, fc):
    """Appends the Milestone 74 ops (56..69) to a case, drawn from their own stream (the M73 ops stay the same)."""
    rng = random.Random((seed * 1000003 + ci) * 74 + 1)

    def small(lo, hi):
        return rng.randrange(lo, hi + 1)

    for _ in range(small(1, 8)):
        k = player if rng.random() < 0.4 else small(0, 63)
        x = list(X0)
        keys = 0
        for _b in range(rng.choice((0, 1, 1, 1, 2, 3))):
            keys |= rng.choice(KEY_BITS)
        x[0] = keys if rng.random() < 0.9 else rng.getrandbits(31)
        x[1] = rng.choice((0, 0, 1, 1, 2))
        x[2], x[3] = rng.choice((0, 1)), rng.choice((0, 0, 0, 1))
        x[4], x[5] = rng.choice((-1, 0, 0, 0, 1, 2)), rng.choice((0, 0, 0, 1, -1))
        x[6] = rng.getrandbits(31)
        x[7] = (x[6] & 0xFFFF0000) | rng.getrandbits(16) if rng.random() < 0.85 else rng.getrandbits(31)
        x[8] = rng.choice((0x10, 0x10, 0x20, 0x11, 0xF, 0, small(0, 0x40)))
        x[9] = f32(rng.choice((0.0, 1.0, 0.5, rng.uniform(-2, 2))))
        x[10] = rng.choice((0, 1, 2, 3, 4, 5, 6, 7, 8, small(0, 9), small(-1, 10)))
        x[11] = f32(rng.choice(PAD_LENS + (rng.uniform(0, 0.3),)))
        x[12] = rng.choice((0, 1, 2, 4, 8, small(0, 15), small(0, 15)))
        x[13] = 1 if rng.random() < 0.35 else 0
        x[14] = 1 if rng.random() < 0.15 else 0
        x[15] = rng.choice((0, 0, 0, 0xF, small(0, 15), rng.getrandbits(31)))
        # Pokes: the action counter (ended mostly), the auto pattern and its map event (GetEventData has no bounds
        # check: a pattern-2 chara always gets a valid event index), the speed words.
        pk = []
        if rng.random() < 0.75:
            n68 = small(0, 8)
            pk += [(0x44, n68 if rng.random() < 0.75 else small(0, max(n68 - 1, 0))), (0x68, n68)]
        pat = rng.choice((0, 1, 2, 2, 3, 3)) if m else rng.choice((0, 1, 3, 3))
        pk.append((0x3C, pat))
        pk.append((0x4C, small(0, m - 1) if m else 0))
        if len(pk) < 4 and rng.random() < 0.6:
            pk.append(rng.choice(((0x30, rng.choice((-1, -2, -3, small(0, 20)))), (0x40, fc[0x40] - 1),
                                  (0x78, rng.choice((1, 2, 4, 3, 7, 8, 9, 0))))))
        for i, (off, val) in enumerate(pk[:4]):
            x[16 + 2 * i], x[17 + 2 * i] = off, val
        o = {"op": 57, "a": [k] + [0] * (NARGS - 1), "rs": [rng.getrandbits(31) for _ in range(16)], "x": x}
        r = rng.random()
        if r < 0.30:
            o["op"] = 59
            o["a"][0] = player if rng.random() < 0.8 else k
        elif r < 0.50:
            o["op"] = 57
        elif r < 0.58:
            o["op"] = rng.choice((56, 56, 58))
        elif r < 0.68:
            o["op"] = rng.choice((60, 62, 63, 64))
            o["a"][1] = rng.choice((0, 1, 2, 4, 8, 0xF, small(0, 15), small(-1, 0x20)))
        elif r < 0.78:
            o["op"] = 66
            o["a"][1:5] = [rng.choice((0, 0, 1, small(-1, 3))), small(-1, w), small(-1, h), small(0, 15)]
        elif r < 0.86:
            o["op"] = 61
            o["a"][0:2] = [rng.choice((0, small(0, 15), small(0, 0xFF), rng.getrandbits(32) - (1 << 31))), small(0, 1)]
        elif r < 0.93:
            o["op"] = rng.choice((65, 69))
            o["a"][0] = rng.choice((0, 0, 1, 2, 4, 8, rng.choice(KEY_BITS), rng.getrandbits(31)))
        else:
            o["op"] = rng.choice((67, 68))
            o["a"][0:2] = [0, small(0, 14)]
        ops.append(o)


def gen_m75(seed, ci, ops, m, player, ids):
    """Appends the Milestone 75 MoveChara ops (70) to a case from their own stream (the M73 / M74 ops stay the same).
    a[0] picks the chara the four pokes go to (the player mostly: its control tick)."""
    rng = random.Random((seed * 1000003 + ci) * 75 + 7)

    def small(lo, hi):
        return rng.randrange(lo, hi + 1)

    for _ in range(rng.choice((0, 1, 1, 2, 3))):
        x = list(X0)
        keys = 0
        for _b in range(rng.choice((0, 1, 1, 2))):
            keys |= rng.choice(KEY_BITS)
        x[0] = keys
        x[1] = rng.choice((0, 0, 1))
        x[2], x[3] = rng.choice((0, 1)), rng.choice((0, 0, 1))
        x[4], x[5] = rng.choice((0, 0, 0, 1)), rng.choice((0, 0, 1))
        x[6] = rng.getrandbits(31)
        x[7] = (x[6] & 0xFFFF0000) | rng.getrandbits(16) if rng.random() < 0.85 else rng.getrandbits(31)
        x[8] = rng.choice((0x10, 0x10, 0x20, 0xF))
        x[9] = f32(rng.choice((0.0, 1.0, 0.5)))
        x[10] = rng.choice((0, 0, small(0, 8)))
        x[11] = f32(rng.choice(PAD_LENS))
        x[12] = rng.choice((0, 1, 2, 4, 8))
        x[13] = 1 if rng.random() < 0.3 else 0
        x[14] = 1 if rng.random() < 0.15 else 0
        x[15] = rng.choice((0, 0, 0xF, small(0, 15)))
        k = player if rng.random() < 0.7 else small(0, 63)
        pk = [(0x74, rng.choice((1, 2, 3, 3, 4, 5, small(0, 6)))), (0x48, rng.choice((0xC40, 0x4C40, 0xC00)))]
        if rng.random() < 0.7:
            n68 = small(0, 8)
            pk += [(0x44, n68 if rng.random() < 0.7 else small(0, max(n68 - 1, 0))), (0x68, n68)]
        for i, (off, val) in enumerate(pk[:4]):
            x[16 + 2 * i], x[17 + 2 * i] = off, val
        o = {"op": 70, "a": [k] + [0] * (NARGS - 1), "rs": [rng.getrandbits(31) for _ in range(16)], "x": x}
        r = rng.random()
        if r < 0.15:
            o["op"] = 71
        elif r < 0.35:
            o["op"] = 72
            o["a"][0:4] = [rng.choice((0, 0, 1, small(-1, 3))), small(-2, 14), small(-2, 14), small(0, 7)]
        elif r < 0.6:
            o["op"] = 73
            o["a"][1] = rng.getrandbits(31)
            o["a"][2] = rng.choice(ids + [small(-3, 20)]) if ids else small(-3, 20)
        ops.append(o)
        if o["op"] == 71 and rng.random() < 0.06:  # every record taken: the 65th chara overflows
            for _n in range(65):
                ops.append(dict(o, op=73, a=[0, rng.getrandbits(31), small(0, 20)] + [0] * (NARGS - 3)))
        elif o["op"] in (71, 73) and rng.random() < 0.5:  # a map load: the chara setup, then a tick
            for _n in range(small(1, 4)):
                o2 = dict(o, op=73, a=[0, rng.getrandbits(31), rng.choice(ids + [small(-3, 20)]) if ids else 0] +
                          [0] * (NARGS - 3))
                ops.append(o2)


def gen_m76(seed, ci, ops, charas, ids, fc, w, h):
    """Appends the Milestone 76 ops (74..81) to a case from their own stream (the M73..M75 ops stay the same)."""
    rng = random.Random((seed * 1000003 + ci) * 76 + 11)

    def small(lo, hi):
        return rng.randrange(lo, hi + 1)

    known = sorted(set(cw[0] for cw in charas if cw[0] >= 0)) or [0]

    def cid():
        return rng.choice(known + known + [fc[0xB], small(0, 14), small(200, 255)])

    for _ in range(rng.choice((1, 2, 3, 4, 6))):
        o = {"op": 81, "a": [0] * NARGS, "rs": [rng.getrandbits(31) for _ in range(16)], "x": list(X0)}
        r = rng.random()
        k = small(0, 63)
        if r < 0.08:
            o["op"] = rng.choice((74, 75))
            o["a"][0:6] = [k, rng.choice((0, 1, 2, small(-1, 3))), small(-2, w + 1), small(-2, h + 1), small(0, 7),
                           rng.choice((0, small(-3, 6), small(-100, 100)))]
        elif r < 0.14:
            o["op"] = rng.choice((76, 77))
            o["a"][0:3] = [k, rng.choice((small(0, 3), small(-2, 9))), small(0, 1)]
        elif r < 0.18:
            o["op"] = rng.choice((78, 79))
            o["a"][0] = k
        elif r < 0.24:
            o["op"] = 80
            o["a"][0] = rng.choice((small(-1, 60), rng.choice([cw[0x70 // 4] for cw in charas])))
        else:
            x = o["x"]
            for i in range(16):
                x[i] = rng.choice((small(0, 7), rng.choice(known), small(-3, 20), rng.getrandbits(32) - (1 << 31)))
            small_idx = [i for i in range(16) if 0 <= x[i] <= 7]
            id_idx = [i for i in range(16) if x[i] in known]

            def var_or(val_fn, idx, p=0.3):
                """(byte, is_var): a work variable index from idx (value constraint), else a plain byte."""
                if idx and rng.random() < p:
                    return rng.choice(idx) + 16 * small(0, 15), 1
                return val_fn() & 0xFF, 0
            line = bytearray(48)
            op = rng.choice((0x1B, 0x1F, 0x1F, 0x20, 0x20, 0x20, 0x21, 0x22, 0x23, 0x24, 0x68, 0x68, 0x7A, 0x7A))
            line[0] = op
            o["a"][0] = rng.choice((small(-1, 60), small(0, 0x7FFF)))  # the result block's event ID (+8)
            if op == 0x1B:
                b, v = var_or(cid, id_idx)
                line[1], line[2] = v | rng.choice((0, 2, 0x80)), b
            elif op == 0x1F:
                line[1] = cid() & 0xFF
                line[2] = rng.choice((0xFF, 0xFF, small(0, 12), small(0x80, 0xFE), small(0, 255)))
            elif op == 0x20:
                mask = rng.choice((0x1F, 0x1E, 0x06, 0x0E, 0x10, 0, small(0, 255)))
                vf = 0
                b0, v0 = var_or(cid, id_idx)
                vals = [b0]
                vf |= v0
                for bit, fn, idx in ((1, lambda: rng.choice((0, 1, 2, small(0, 3))), None),
                                     (2, lambda: small(0, w + 2), None), (3, lambda: small(0, h + 2), None),
                                     (4, lambda: small(0, 7), small_idx), (5, lambda: small(0, 20), None)):
                    if idx is None:
                        bb, vv = (rng.randrange(256), 1) if rng.random() < 0.2 else (fn() & 0xFF, 0)
                    else:
                        bb, vv = var_or(fn, idx)
                    vals.append(bb)
                    vf |= vv << bit
                line[1], line[2] = mask, vf | rng.choice((0, 0, 0x40, 0x80))
                line[3:9] = bytes(vals)
            elif op in (0x21, 0x24):
                line[1], line[2] = cid() & 0xFF, rng.choice((0, 1, small(0, 255)))
            elif op in (0x22, 0x23):
                line[1] = cid() & 0xFF
                line[2:4] = struct.pack(">h", rng.choice((small(-40, 40), small(-32768, 32767))))
            elif op == 0x68:
                fl = rng.choice((0, 1, 2, 3, small(0, 255)))
                b, v = var_or(cid, id_idx)
                if v:
                    fl |= 4
                else:
                    fl &= ~4
                n = rng.choice((0, 1, small(1, 8), small(1, 32), 32))
                line[1:5] = bytes([b, small(0, 12), fl, n])
                for i in range(n):
                    line[5 + i] = rng.choice((rng.choice(TABLE_CMDS), rng.choice(TABLE_CMDS), small(0, 255)))
            else:
                b, v = var_or(cid, id_idx)
                line[1], line[2] = v | rng.choice((0, 2)), b
                vv = rng.getrandbits(32)
                if rng.random() < 0.5:
                    vv &= 0xFFFF00FF | (rng.getrandbits(8) << 8)
                line[3:7] = struct.pack(">I", vv)
                for i in range(7, 16):
                    line[i] = rng.choice((small(0, 7), small(0, 20), rng.randrange(256)))
            x[16:28] = list(struct.unpack("<12i", bytes(line)))
        ops.append(o)


def gen_cases(n_cases, seed):
    rng = random.Random(seed)

    def small(lo, hi):
        return rng.randrange(lo, hi + 1)

    def cmd():
        return rng.choice((rng.choice(TABLE_CMDS), rng.choice(TABLE_CMDS), rng.choice(WALK_CMDS),
                           rng.choice((0x0E, 0x1F, 0x50, 0x99, small(-2, 0x95)))))

    def flags():
        return (rng.choice((0xC40, 0xC40, 0x4C40, 0xC00, 0x840, 0, small(0, 0xFFFF))) |
                rng.choice((0, 0, 1, 2, 0x10, 0x100, 0x200, 0x2000, 0x2002, 0x2010, 4, small(0, 0x3FFF))))

    cases = []
    for _ in range(n_cases):
        w = rng.choice((1, 2, 3, 4, 5, 6, 8, small(1, MAXW)))
        h = rng.choice((1, 2, 3, 4, 5, 6, 8, small(1, MAXW)))
        nl = rng.choice((0, 1, 1, 2, 2, 3))
        layers = []
        for _l in range(nl):
            hc = 1 if rng.random() < 0.85 else 0
            ha = 1 if rng.random() < 0.5 else 0
            lx = 1 if rng.random() < 0.3 else 0
            ly = 1 if rng.random() < 0.3 else 0
            chips = [rng.choice((0, 0, 0x001, 0x002, (small(0, 1) << 8) | small(0, 15))) for _ in range(w * h)]
            attr = [rng.choice((0, 0, 0, 0, 1, 2, 3, 4, 16, small(0, 18))) for _ in range(w * h)]
            layers.append((hc, ha, lx, ly, chips, attr))
        recs = [(rng.choice((15, 15, 0, small(0, 15))),
                 rng.choice((0, 0, 0, 4, 8, 0x800, 0x20, small(0, 0xFFF)))) for _ in range(32)]
        m = rng.choice((0, 0, 1, 2, 3))
        ids = [small(0, 12) for _ in range(m)]
        data = []
        for i in range(m):
            d = bytearray(rng.randrange(256) for _ in range(DATA_SZ))
            d[0:2] = struct.pack(">h", ids[i])
            d[2], d[3] = small(0, w), small(0, h)
            d[4], d[5] = rng.choice((1, 1, 2)), rng.choice((1, 1, 2))
            d[7] = rng.choice((0, 1, 1))
            d[0x2E] = rng.choice((0, 0, 1, small(0, 3)))
            d[0x10] = rng.choice((0xFF, 0xFF, small(0, 255)))
            data.append(bytes(d))
        charas = []
        for k in range(64):
            cw = [rng.choice((0, 0, 1, -1, small(-5, 300))) for _ in range(NWORDS)]
            cw[0] = rng.choice(ids + [-1, -1, small(0, 14)]) if ids else rng.choice((-1, small(0, 14)))
            cw[2] = rng.choice((0, 0, 0, 1, 2, small(-1, 3)))
            cw[3], cw[4] = small(-1, w), small(-1, h)
            cw[0x14 // 4] = rng.choice((0, 0, small(-64, 200), small(-2000, 2000)))
            cw[0x18 // 4] = small(0, 7)
            cw[0x1C // 4] = small(0, 60)
            cw[0x20 // 4] = small(-3, 3)
            cw[0x24 // 4] = rng.choice((0, small(0, 40)))
            cw[0x2C // 4] = small(0, 15)
            cw[0x30 // 4] = rng.choice((-1, -2, small(0, 20), 0x80 | small(0, 15), small(-5, 300)))
            cw[0x3C // 4] = rng.choice((0, 1, 1, 2, 3))
            cw[0x40 // 4] = small(0, 12)
            cw[0x44 // 4] = small(0, 8)
            cw[0x48 // 4] = flags()
            cw[0x50 // 4] = k if rng.random() < 0.8 else small(0, 63)
            cw[0x54 // 4] = cw[3] * 32 + rng.choice((16, 16, small(0, 31), small(-40, 80)))
            cw[0x58 // 4] = cw[4] * 32 + rng.choice((16, 16, small(0, 31), small(-40, 80)))
            cw[0x5C // 4] = small(0, 7)
            cw[0x60 // 4] = small(0, 3)  # a 4-way dir (0x798c0 has 4 rows)
            cw[0x64 // 4] = small(0, 7)
            cw[0x68 // 4] = rng.choice((0, small(1, 8), small(1, 8), small(1, 20)))
            cw[0x6C // 4] = small(0, 20)
            cw[0x74 // 4] = small(0, 6)
            cw[0x78 // 4] = small(0, 9)
            cw[0x7C // 4] = small(0, 9)
            cw[0x80 // 4] = small(0, 40)
            cw[0x88 // 4] = rng.choice((0, small(0, 6), small(0, 32), 32))
            cw[0x84 // 4] = rng.choice((0, 0, small(0, max(cw[0x88 // 4], 1)), small(0, 8)))
            cw[0x8C // 4], cw[0x90 // 4] = small(-2, 2), small(-2, 2)
            cw[0x94 // 4] = small(-4, 4)
            cw[0x98 // 4] = ((cw[3] & 0xFF) | ((cw[4] & 0xFF) << 8) | ((small(0, 3) & 0xF) << 20) |
                             (small(0, 7) << 16) | (small(0, 16) << 24))
            cw[0x9C // 4] = small(0, 7)
            cw[0xA0 // 4] = small(0, 40)
            cw[0xA4 // 4] = small(0, 20)
            cw[0xA8 // 4] = small(0, 12)
            cw[0xB0 // 4] = small(0, 40)
            cw[0xB4 // 4] = small(0, 40)
            cw[0xB8 // 4] = rng.choice((small(0, 20), -1, -2))
            charas.append(cw)
        player = small(0, 63)
        # Crowd some charas around others (the CheckMovePass-blocked paths of IsValidCharaCommand).
        for _n in range(rng.choice((0, 2, 6, 12))):
            a, b = small(0, 63), small(0, 63)
            dd = small(0, 7)
            dxs = (0, 0, -1, 1, -1, -1, 1, 1)
            dys = (-1, 1, 0, 0, -1, 1, -1, 1)
            charas[b][2], charas[b][3], charas[b][4] = charas[a][2], charas[a][3] + dxs[dd], charas[a][4] + dys[dd]
            charas[b][0x48 // 4] |= 0xC40
            charas[a][0x48 // 4] |= 0xC40
        stops = rng.random() < 0.5
        cmds = []
        for _s in range(64):
            lst = [cmd() for _ in range(32)]
            if stops:
                for _t in range(small(0, 3)):
                    lst[small(0, 31)] = rng.choice((0x31, 0x33))
            cmds.append(lst)
        anim = [[rng.getrandbits(32) for _ in range(5)] for _ in range(64)]
        fc = [rng.choice((small(0, 20), small(0, 20), small(0, 255))) for _ in range(FC_SZ)]
        fc[0x32], fc[0x33], fc[0x34] = small(0, 3), rng.choice((small(4, 12), 0, 1)), rng.choice((small(4, 12), 0))
        fc[0x3F], fc[0x40] = small(0, 2), rng.choice((small(3, 12), 0, 1))
        fc[0x57], fc[0x58] = small(0, 3), small(4, 16)
        fc[0x5A], fc[0x5B] = small(0, 40), rng.choice((small(1, 8), 0))
        tbl = [rng.randrange(256) for _ in range(TBL_SZ)]
        trig = [[small(1, 0x23), small(-2, 20)] for _ in range(rng.choice((0, 0, 1, small(0, 32), 31, 32)))]
        ops = []
        if rng.random() < 0.3:
            # A chara whose next command walks into the waiting player (the invalid-walk turn and the passive_hit
            # trigger of SetNextCharaCommand).
            pc = charas[player]
            k = small(0, 63)
            if k != player and w > 1 and h > 1:
                dd = small(0, 7)
                dxs = (0, 0, -1, 1, -1, -1, 1, 1)
                dys = (-1, 1, 0, 0, -1, 1, -1, 1)
                pc[3], pc[4] = small(0, w - 1), small(0, h - 1)
                pc[0x48 // 4] |= 0xC40
                pc[0x78 // 4] = 1
                ck = charas[k]
                ck[2], ck[3], ck[4] = pc[2], pc[3] - dxs[dd], pc[4] - dys[dd]
                ck[0x48 // 4] |= 0xC40 | rng.choice((0, 0x2000))
                ck[0x78 // 4] = rng.choice((0, 3, 5, 1, 9))
                if rng.random() < 0.5:
                    ck[0x40 // 4] = fc[0x40] - 1
                ck[0x84 // 4], ck[0x88 // 4] = 0, small(1, 4)
                cmds[ck[0x50 // 4]][0] = dd if rng.random() < 0.8 else rng.choice((8, 9, 0xA, 0x10))
                ops.append({"op": 13, "a": [k] + [0] * (NARGS - 1), "rs": [rng.getrandbits(31) for _ in range(16)],
                            "x": X0})
        for _oi in range(small(1, 12)):
            k = player if rng.random() < 0.2 else small(0, 63)
            ck = charas[k]
            o = {"op": 13, "a": [k] + [0] * (NARGS - 1), "rs": [rng.getrandbits(31) for _ in range(16)], "x": X0}
            r = rng.random()
            if r < 0.14:
                o["op"] = 13
            elif r < 0.24:
                o["op"] = rng.choice((1, 1, 2, 3, 4, 5, 6, 7, 8, 9))
                if o["op"] == 1:
                    o["a"][1] = rng.choice((1, 2, 3, 4, 5, small(0, 7)))
            elif r < 0.30:
                o["op"] = 10
                o["a"][1:5] = [small(-1, 60), small(0, 12), flags(), rng.choice((0, small(0, 8), small(0, 32)))]
            elif r < 0.40:
                o["op"] = 11
                o["a"][1:3] = [cmd(), small(0, 1)]
            elif r < 0.52:
                o["op"] = rng.choice((15, 15, 15, 16, 17, 18, 19, 20, 22))
                if rng.random() < 0.7:  # a moving action, mid-way
                    ck[0x78 // 4] = rng.choice((2, 2, 4, 4, 7, 8))
                    ck[0x68 // 4] = small(1, 12)
                    ck[0x44 // 4] = small(0, ck[0x68 // 4])
            elif r < 0.60:
                o["op"] = 36
                o["a"][1:9] = [small(0, 9), small(0, 7), small(0, 15), small(0, 12),
                               rng.choice((-1, -2, small(0, 20), 0x80 | small(0, 15))), small(0, 20), flags(),
                               rng.choice((0x32, cmd()))]
            elif r < 0.68:
                o["op"] = rng.choice((25, 25, 25, 24, 26, 27, 28, 30, 31, 32, 33, 34, 46))
                o["a"][1] = cmd() if rng.random() < 0.7 else small(0x80, 0x8D)
                if o["op"] == 25 and rng.random() < 0.2:
                    o["a"][1] = 8
                    ck[3], ck[4] = charas[player][3], charas[player][4]
            elif r < 0.76:
                o["op"] = rng.choice((29, 50, 37, 37))
                o["a"][1:8] = [rng.choice((2, 4, 4, 1, 0, 7)), rng.choice((ck[2], small(-1, 3))), small(-1, w),
                               small(-1, h), small(-3, 10), small(0, 7), small(0, max(ck[0x88 // 4], 1))]
                if o["op"] == 50:
                    o["a"][1] = 4
            elif r < 0.84:
                o["op"] = rng.choice((21, 49, 49))
                o["a"][0:4] = [rng.choice((0, 0, 1, 2, small(-1, 3))), small(-1, w), small(-1, h), small(0, 7)]
            elif r < 0.92:
                o["op"] = rng.choice((35, 38, 39, 40, 41, 41, 42, 43, 44, 45, 47, 48, 51, 12))
                o["a"][0:4] = [rng.choice((small(-2, 20), 0x80 | small(0, 15), small(-5, 300))), small(-2, 20),
                               cmd(), small(-3, 3)]
                if o["op"] in (39, 51):
                    o["a"][0] = cmd() if rng.random() < 0.6 else small(0x13, 0x1A)
                elif o["op"] in (40, 44):  # (int, int): the command is the second argument
                    o["a"][0:2] = [small(-3, 3), cmd()]
                elif o["op"] == 41:
                    o["a"][0:4] = [small(0, 7), small(-1, w), small(-1, h), cmd()]
                elif o["op"] == 42:
                    o["a"][0:4] = [small(-3, 3), small(-3, 3), small(-3, 3), small(-3, 3)]
                elif o["op"] == 43:
                    o["a"][0] = small(-1, 8)
                elif o["op"] in (47, 48):
                    o["a"][0:2] = [rng.choice((small(-2, 20), flags())), rng.choice((cmd(), small(0x80, 0x8D)))]
                elif o["op"] == 12:
                    o["a"][0] = small(-1, 3)
            else:
                o["op"] = rng.choice((14, 23, 52, 53, 54, 55))
                if o["op"] >= 52:
                    o["a"] = [rng.getrandbits(32) - (1 << 31) if rng.random() < 0.3 else small(-3, 300)
                              for _ in range(NARGS)]
                    if o["op"] == 55:
                        o["a"][0:3] = [small(-5, 40), small(-2, 20), rng.choice((0, small(-3, 20)))]
            ops.append(o)
        gen_m74(seed, len(cases), ops, w, h, len(data), player, fc)
        gen_m75(seed, len(cases), ops, len(data), player, ids)
        gen_m76(seed, len(cases), ops, charas, ids, fc, w, h)
        st78 = m78.gen_state(seed, len(cases))
        m78.gen_m78(seed, len(cases), ops, X0, NARGS, st78, ids, w, h)
        st79 = m79.gen_state(seed, len(cases), len(data))
        m79.gen_m79(seed, len(cases), ops, X0, NARGS, st78["full"], fc, w, h, layers, recs, data)
        m78.gen_m92(seed, len(cases), ops, X0, NARGS)
        cases.append({"m78": st78, "m79": st79, "w": w, "h": h, "layers": layers, "recs": recs, "data": data, "charas": charas,
                      "player": player, "cmds": cmds, "anim": anim, "fc": fc, "tbl": tbl,
                      "g169cc": rng.choice((1, 2, 3, 4, small(-3, 50))), "trig": trig, "ops": ops})
    return cases


def write_cases(path, cases):
    out = [struct.pack("<i", len(cases))]
    for c in cases:
        w = out.append
        w(struct.pack("<3i", c["w"], c["h"], len(c["layers"])))
        for hc, ha, lx, ly, chips, attr in c["layers"]:
            w(struct.pack("<4i", hc, ha, lx, ly))
            w(struct.pack("<%dH" % len(chips), *chips))
            w(bytes(attr))
        for p, f in c["recs"]:
            w(struct.pack("<2i", p, f))
        w(struct.pack("<i", len(c["data"])))
        for d in c["data"]:
            w(d)
        for cw in c["charas"]:
            w(struct.pack("<%di" % NWORDS, *cw))
        w(struct.pack("<i", c["player"]))
        for lst in c["cmds"]:
            w(struct.pack("<32i", *lst))
        for an in c["anim"]:
            w(struct.pack("<5I", *an))
        w(bytes(c["fc"]))
        w(bytes(c["tbl"]))
        w(struct.pack("<i", c["g169cc"]))
        w(struct.pack("<i", len(c["trig"])))
        for t in c["trig"]:
            w(struct.pack("<2i", *t))
        st78 = c["m78"]
        for t in st78["img"]:
            w(struct.pack("<3i", *t))
        w(struct.pack("<%di" % m78.N_ADATA, *[s32(v) for v in st78["adata"]]))
        for t in st78["members"]:
            w(struct.pack("<3i", *t))
        for hp, cond, mx in c["m79"]["members"]:
            w(struct.pack("<3i", s32(hp), s32(cond), s32(mx)))
        for t in c["m79"]["stacks"]:
            w(struct.pack("<3i", *t))
        w(struct.pack("<i", len(c["ops"])))
        for o in c["ops"]:
            w(struct.pack("<i", o["op"]))
            w(struct.pack("<%di" % NARGS, *[s32(x) for x in o["a"]]))
            w(struct.pack("<16i", *o["rs"]))
            w(struct.pack("<%di" % NX, *[s32(x) for x in o["x"]]))
            w(struct.pack("<%di" % m79.NY, *[s32(x) for x in o.get("y", m79.Y0)]))
    open(path, "wb").write(b"".join(out))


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


def read_snap(r):
    ints = r.ints(r.i())
    ret = r.i()
    calls = []
    for _ in range(r.i()):
        kind = r.i()
        args = r.ints(r.i())
        strs = tuple(r.s() for _ in range(r.i()))
        calls.append((kind, tuple(args), strs))
    return tuple(ints), ret, tuple(calls)


def main():
    so, cases_bin = sys.argv[1:3]
    n_cases = int(sys.argv[3]) if len(sys.argv) > 3 else 2000
    seed = int(sys.argv[4]) if len(sys.argv) > 4 else 73
    e = emu_core.Emu(so)
    with tempfile.TemporaryDirectory() as td:
        return run(e, cases_bin, td, n_cases, seed)


def run(e, cases_bin, td, n_cases, seed):
    cases = gen_cases(n_cases, seed)
    if os.environ.get("EMU_CASE"):  # debugging: run one generated case alone
        cases = [cases[int(os.environ["EMU_CASE"])]]
    cin, cout = os.path.join(td, "cases.bin"), os.path.join(td, "out.bin")
    write_cases(cin, cases)
    cv = os.environ.get("EMU_CANARY")
    canary = ({"2": ["--canary2"], "3": ["--canary3"], "4": ["--canary4"]}.get(cv, ["--canary"])) if cv else []
    r = subprocess.run([cases_bin] + canary + [cin, cout], capture_output=True, text=True)
    if r.returncode:
        print("emu_charact: charact_cases failed (%d): %s" % (r.returncode, r.stderr.strip()[-400:]))
        return 1
    port = Reader(open(cout, "rb").read())
    st = {"calls": [], "op": None, "low": False, "oi": 0, "nrand": 0}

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

    def hk(name, fn):
        e.hook(e.syms[name], fn)

    CHIPS = e.alloc(3 * MAXW * MAXW * 2)
    ATTRB = e.alloc(3 * MAXW * MAXW)
    LREC = e.alloc(3 * 0x28)
    RECS = e.alloc(32 * 0x2C)
    SLOT = e.alloc(2 * 256 * 8)
    TBL = e.alloc(2 * 8)
    DATA = e.alloc(8 * DATA_SZ)
    DPTR = e.alloc(8 * 8)
    FCB = e.alloc(FC_SZ)
    ATBL = e.alloc(TBL_SZ)
    for s in range(2):
        e.w64(TBL + 8 * s, SLOT + 256 * 8 * s)
        e.uc.mem_write(SLOT + 256 * 8 * s, b"".join(struct.pack("<Q", RECS + 0x2C * (16 * s + (i & 15)))
                                                     for i in range(256)))
    e.w64(G + 0x44C90, FCB)
    e.w64(F + 0xFBC8, ATBL)
    # M74: GetTouchInfo()'s block ([0x464d20] + 0x3c), the slide pad [FieldClass+0xfbe0]. (FieldClass+0xfbc0, the
    # buffer GetPassFlagsOfControl reads, is GameClass+0x44c90: field_constant.dat.)
    LINE = e.alloc(0x40)
    TOUCH = e.alloc(0x100)
    PAD = e.alloc(0x100)
    DBUF = e.alloc(0x40)
    APP = e.r64(0x465268)  # the app object ([GOT 0x45ca58]); its +0 is the GameClass pointer
    e.w64(0x464D20, TOUCH)
    e.w64(F + 0xFBE0, PAD)

    def h_sprintf(m):
        fmt = cstr_b(m.arg(1))
        regs = [e.uc.reg_read(rr) for rr in emu_core.ARGS[2:]]
        ints, strs, k, i = [], [], 0, 0
        while i < len(fmt):
            if fmt[i] == 0x25 and i + 1 < len(fmt):
                if fmt[i + 1] == 0x64:
                    ints.append(regs[k])
                    k += 1
                elif fmt[i + 1] == 0x73:
                    strs.append(cstr_b(regs[k]))
                    k += 1
                i += 2
            else:
                i += 1
        log(1, ints, (fmt,) + tuple(strs))
        return 0
    hk("_ZN9GameClass8_sprintfEPKcz", h_sprintf)

    def h_appear(m):
        d = m.arg(1)
        i = (d - DATA) // DATA_SZ
        v = (e.r8(d + 0x10) >> (st["oi"] & 7)) & 1
        log(3, (i, v))
        return v
    hk("_ZN10FieldClass16CheckEventAppearEPc", h_appear)

    def h_rand(m):
        n = s32(m.arg(1))
        j = st["nrand"]
        st["nrand"] += 1
        v = st["op"]["rs"][j % 16] % n if n > 0 else 0
        log(7, (n, v))
        return v
    hk("_ZN9GameClass4RandEi", h_rand)

    def h_evact(m):
        v = st["op"]["x"][13] & 1
        log(9, (m.arg(1), v))
        return v
    hk("_ZN10FieldClass16CheckEventActiveEi", h_evact)

    def h_sync(m):
        v = st["op"]["x"][14] & 1
        log(10, (v,))
        return v
    hk("_ZN10FieldClass20CheckSyncEventActiveEv", h_sync)

    def h_calcdir(m):
        x = st["op"]["x"]
        e.w32(m.arg(1), x[11])
        log(11, (x[10],))
        return x[10] & 0xFFFFFFFF
    hk("_ZN16JobsMenuSlidePad7CalcDirEPf", h_calcdir)

    def h_subdir(m):
        x = st["op"]["x"]
        log(12, (x[12],))
        return x[12] & 0xFFFFFFFF
    hk("_ZN16JobsMenuSlidePad10CalcSubDirEv", h_subdir)

    def h_common(m):
        x = st["op"]["x"]
        log(13, (m.arg(1), x[15]))
        return x[15] & 0xFFFFFFFF
    hk("_ZN10FieldClass20GetResultCommonEventEi", h_common)

    def h_loadimg(uc, address, size, _):  # hooked for op 73 only (M78: it runs for real)
        if st["op"]["op"] != 73:
            return
        log(14, ((e.arg(1) - CH) // 0xC8, e.arg(2), e.arg(3)))
        e._ret(0)
    a_li = e.syms["_ZN10FieldClass14LoadCharaImageEPiii"]
    e.uc.hook_add(UC_HOOK_CODE, h_loadimg, begin=a_li, end=a_li)
    e.uc.ctl_remove_cache(a_li, a_li + 4)

    # Milestone 78: the engine calls of the anime / image helpers (tools/parity/charanim_m78.py).
    ADATA = e.alloc(4 * m78.N_ADATA)
    TEXB = e.alloc(0x100 * 0x100)
    MEMB = G + 0x1A180
    e.w64(G + 0x4DE70, ADATA)

    def h_animedata(m):
        log(15, ((m.arg(0) - ANIM) // 0xF0, s32(m.arg(2))))
        return 0
    hk("_ZN10MtxAnmCtrl12SetAnimeDataEPci", h_animedata)

    def h_gettex(m):
        sl = s32(m.arg(0))
        log(16, (sl,))
        return TEXB + 0x100 * (sl & 0xFF)
    hk("_Z10GetTexturei", h_gettex)

    def h_imglist(m):
        log(17, ((m.arg(0) - ANIM) // 0xF0, s32(m.arg(1)), (m.arg(2) - TEXB) // 0x100))
        return 0
    hk("_ZN10MtxAnmCtrl12SetImageListEiP10MtxTexture", h_imglist)

    def h_dispose(m):
        log(18, (s32(m.arg(1)),))
        return 0
    hk("_ZN16PaletteCtrlClass12DisposeImageEi", h_dispose)

    def h_loadtex(m):
        log(19, (m.arg(1), m.arg(2), m.arg(3)))
        return 0
    hk("_ZN10FieldClass14LoadCharaImageEiii", h_loadtex)

    def h_pmember(m):
        sl = s32(m.arg(1))
        log(20, (sl,))
        if st["op"]["op"] in m79.M79_OPS and 0 <= sl <= 7 and (st["op"]["y"][0] >> sl) & 1:
            return 0
        return MEMB + 0x4C4 * (sl % 24)
    hk("_ZN9GameClass18GetPartyMemberDataEi", h_pmember)

    def h_ctlpos(m):
        v = st["op"]["x"][26]
        log(21, (v,))
        return v & 0xFFFFFFFF
    hk("_ZN9GameClass19GetControlMemberPosEv", h_ctlpos)

    # Milestone 79 (tools/parity/player_m79.py): the event stacks, the inlined GetResultCommonEvent's calls, the SEs.
    STKP = e.alloc(8 * 8)
    STKA = e.alloc(8 * 10 * 8)
    INFO = e.alloc(8 * 0x1C)
    CNT = e.alloc(8 * 4)

    def h_callce(m):
        log(22, (m.arg(1),))
        return 0
    hk("_ZN10FieldClass15CallCommonEventEi", h_callce)

    def h_moveev(m):
        log(23, (m.arg(1), m.arg(2) & 0xFF))
        e.w32(F + 0xE9AC, s32(st["op"]["y"][7]))
        return 0
    hk("_ZN10FieldClass9MoveEventEib", h_moveev)

    def h_se(m):
        log(24, (m.arg(1),))
        return 0
    hk("_ZN14SoundCtrlClass9ReserveSEEi", h_se)

    def h_se2(m):
        log(25, (m.arg(1),))
        return 0
    hk("_ZN14SoundCtrlClass10ReserveSE2Ei", h_se2)

    def h_exec(m):
        log(8, ((m.arg(0) - ANIM) // 0xF0,))
        return 0
    hk("_ZN10MtxAnmCtrl4ExecEv", h_exec)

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

    def call(op, regs, stack):
        a = e.syms[SYM[op]]
        if op == 121:  # LoadMap's chara animator loop: x19 = FieldClass, from 0x3b2244 to 0x3b2328
            e.uc.reg_write(UC_ARM64_REG_X19, F)
            e.uc.reg_write(UC_ARM64_REG_SP, emu_core.STACK - 0x1000)
            e.uc.ctl_remove_cache(m78.LOADMAP_LOOP[1], m78.LOADMAP_LOOP[1] + 4)
            try:
                e.uc.emu_start(m78.LOADMAP_LOOP[0], m78.LOADMAP_LOOP[1], count=LIMIT)
            except UcError as ex:
                raise RuntimeError("fault in %s: %s (pc %#x)" % (NAMES[op], ex, e.uc.reg_read(UC_ARM64_REG_PC)))
            if st["low"]:
                raise RuntimeError("%s loaded below 0x1000 at pc %#x" % (NAMES[op], e.uc.reg_read(UC_ARM64_REG_PC)))
            if e.uc.reg_read(UC_ARM64_REG_PC) != m78.LOADMAP_LOOP[1]:
                raise RuntimeError("%s did not finish (pc %#x)" % (NAMES[op], e.uc.reg_read(UC_ARM64_REG_PC)))
            return 0
        regs = ([] if op in THIS_NONE else [G if op in THIS_G else F]) + list(regs)
        for reg, v in zip(emu_core.ARGS + (UC_ARM64_REG_X6, UC_ARM64_REG_X7), regs):
            e.uc.reg_write(reg, v & 0xFFFFFFFFFFFFFFFF)
        sp = emu_core.STACK - 0x1000
        for i, v in enumerate(stack):
            e.w64(sp + 8 * i, v & 0xFFFFFFFFFFFFFFFF)
        e.uc.reg_write(UC_ARM64_REG_SP, sp)
        e.uc.reg_write(UC_ARM64_REG_LR, emu_core.RET)
        try:
            e.uc.emu_start(a, emu_core.RET, count=LIMIT)
        except UcError as ex:
            raise RuntimeError("fault in %s: %s (pc %#x)" % (NAMES[op], ex, e.uc.reg_read(UC_ARM64_REG_PC)))
        if st["low"]:
            raise RuntimeError("%s loaded below 0x1000 at pc %#x" % (NAMES[op], e.uc.reg_read(UC_ARM64_REG_PC)))
        if e.uc.reg_read(UC_ARM64_REG_PC) != emu_core.RET:
            raise RuntimeError("%s did not return (pc %#x)" % (NAMES[op], e.uc.reg_read(UC_ARM64_REG_PC)))
        return e.uc.reg_read(emu_core.ARGS[0])

    def snap(ret):
        v = list(struct.unpack("<%di" % (64 * NWORDS), bytes(e.uc.mem_read(CH, 64 * 0xC8))))
        for sl in range(64):
            b = ANIM + 0xF0 * sl
            v += list(struct.unpack("<2i", bytes(e.uc.mem_read(b + 0x60, 8))))
            v += [e.r32(b + 0x84), e.r32(b + 0x88), e.r32(b + 0x94)]
        v.append(e.r32(F + 0xF2CC))
        v += list(struct.unpack("<64i", bytes(e.uc.mem_read(F + 0xF2D0, 0x100))))
        v += [e.r8(PAD + 0xA2), e.r8(PAD + 0xA4), s32(e.r32(PAD + 0xB8)), e.r8(F + 0xFC20), e.r8(F + 0xFC21),
              s32(e.r32(F + 0xFC24))]
        if st["op"]["op"] in INIT_OPS:  # the setup's own words: player / its anime control, +0xfc28, the lists
            v += [(e.r64(F + 0x9A68) - CH) // 0xC8, (e.r64(F + 0x9A70) - ANIM) // 0xF0, s32(e.r32(F + 0xFC28))]
        if st["op"]["op"] == 71:
            v += list(struct.unpack("<%di" % (64 * 32), bytes(e.uc.mem_read(CMDS, 64 * 0x80))))
        if st["op"]["op"] in M76_OPS:  # the look index, the command lists, GameClass+0x169cc, the parameter words
            v.append(s32(e.r32(F + 0x9D78)))
            v += list(struct.unpack("<%di" % (64 * 32), bytes(e.uc.mem_read(CMDS, 64 * 0x80))))
            v.append(s32(e.r32(G + 0x169CC)))
            v += list(struct.unpack("<10i", bytes(e.uc.mem_read(F + 0xF46C, 40))))
        if st["op"]["op"] in M76_OPS + m78.M78_OPS + m79.M79_OPS:  # M78: the image infos, +0xdc10, the result block
            if st["op"]["op"] not in M76_OPS:
                v.append(s32(e.r32(F + 0x9D78)))
                v += list(struct.unpack("<%di" % (64 * 32), bytes(e.uc.mem_read(CMDS, 64 * 0x80))))
                v.append(s32(e.r32(G + 0x169CC)))
                v += list(struct.unpack("<10i", bytes(e.uc.mem_read(F + 0xF46C, 40))))
            v += list(struct.unpack("<192i", bytes(e.uc.mem_read(F + 0x9A78, 64 * 12))))
            v.append(s32(e.r32(F + 0xDC10)))
            v += list(struct.unpack("<6i", bytes(e.uc.mem_read(F + 0xF454, 24))))
        if st["op"]["op"] in m79.M79_OPS:  # M79: the mode words, the damage flash byte, the members' HP / cond / max
            v += [s32(e.r32(F + 0xC18)), s32(e.r32(F + 0xC20)), s32(e.r32(F + 0xC28)), s32(e.r32(F + 0xC2C)),
                  e.r8(G + 0x169C8)]
            for mi in range(24):
                b = MEMB + 0x4C4 * mi
                v += [s32(e.r32(b + 0x118)), s32(e.r32(b + 0x120)), s32(e.r32(b + 0x1F0))]
        return tuple(v), ret, tuple(st["calls"])

    mism = 0
    per = {}
    n_snaps = 0
    hits = {"rand": 0, "exec": 0, "passive_trig": 0, "valid": 0, "invalid": 0, "jump_after": 0,
            "pad_dir": 0, "common_event": 0, "event_active": 0, "move_end": 0, "auto_walk": 0, "movechara_calls": 0, "init_event": 0,
            "init_overflow": 0, "script_ops": 0, "script_missing": 0, "actor_active": 0,
            "anime_change": 0, "anime_mode3": 0, "game_clear": 0, "img_load": 0, "img_recycle": 0, "img_free": 0,
            "look_changed": 0, "look_same": 0, "floor_damage": 0, "poison_damage": 0, "save_request": 0,
            "menu_request": 0, "player_select": 0, "player_active": 0, "ctl_look": 0, "null_member": 0}
    for ci, c in enumerate(cases):
        st["case"] = c
        w, h = c["w"], c["h"]
        e.w32(F + 0xDC18, w)
        e.w32(F + 0xDC1C, h)
        e.w32(F + 0xDC38, len(c["layers"]))
        e.w64(F + 0xDC40, LREC)
        e.w64(F + 0xDAF0, TBL)
        e.uc.mem_write(LREC, bytes(3 * 0x28))
        for li, (hc, ha, lx, ly, chips, attr) in enumerate(c["layers"]):
            b = LREC + 0x28 * li
            e.uc.mem_write(b, bytes([hc, 0, ha, lx, ly]))
            ca, aa = CHIPS + li * MAXW * MAXW * 2, ATTRB + li * MAXW * MAXW
            e.uc.mem_write(ca, struct.pack("<%dH" % len(chips), *chips))
            e.uc.mem_write(aa, bytes(attr))
            e.w64(b + 0x10, ca)
            e.w64(b + 0x20, aa)
        for ri, (p, f) in enumerate(c["recs"]):
            e.w32(RECS + 0x2C * ri + 4, p)
            e.w32(RECS + 0x2C * ri + 8, f)
        e.w32(F + 0xF3D8, len(c["data"]))
        e.w64(F + 0xF3E0, DPTR)
        for i, d in enumerate(c["data"]):
            e.uc.mem_write(DATA + DATA_SZ * i, d)
            e.w64(DPTR + 8 * i, DATA + DATA_SZ * i)
        e.uc.mem_write(CH, b"".join(struct.pack("<%di" % NWORDS, *cw) for cw in c["charas"]))
        e.uc.mem_write(CMDS, b"".join(struct.pack("<32i", *lst) for lst in c["cmds"]))
        for sl, an in enumerate(c["anim"]):
            b = ANIM + 0xF0 * sl
            e.uc.mem_write(b + 0x60, struct.pack("<2I", an[0], an[1]))
            e.uc.mem_write(b + 0x84, struct.pack("<I", an[2]))
            e.uc.mem_write(b + 0x88, struct.pack("<I", an[3]))
            e.uc.mem_write(b + 0x94, struct.pack("<I", an[4]))
        e.uc.mem_write(FCB, bytes(c["fc"]))
        e.uc.mem_write(ATBL, bytes(c["tbl"]))
        e.w32(G + 0x169CC, c["g169cc"])
        e.w64(F + 0x9A68, CH + 0xC8 * c["player"])
        e.w64(F + 0x9A70, ANIM + 0xF0 * c["player"])
        e.w32(F + 0xFC28, 0)
        e.w32(F + 0x9D78, 0)
        e.uc.mem_write(F + 0xF46C, bytes(40))
        e.w32(F + 0xF3F8, 0)  # no common events (EventIDToIndex scans map + common)
        e.w32(F + 0xF2CC, len(c["trig"]))
        e.uc.mem_write(F + 0xF2D0, bytes(0x100))
        e.uc.mem_write(PAD, bytes(0x100))
        e.uc.mem_write(F + 0xFC20, bytes(8))
        for k, t in enumerate(c["trig"]):
            e.w32(F + 0xF2D0 + 8 * k, t[0])
            e.w32(F + 0xF2D4 + 8 * k, t[1])
        st78 = c["m78"]
        e.uc.mem_write(F + 0x9A78, b"".join(struct.pack("<3i", *t) for t in st78["img"]))
        e.uc.mem_write(ADATA, struct.pack("<%di" % m78.N_ADATA, *[s32(v) for v in st78["adata"]]))
        for mi, (im, pa, se) in enumerate(st78["members"]):
            e.uc.mem_write(MEMB + 0x4C4 * mi + 0xB6, struct.pack("<hBB", im, pa & 0xFF, se & 0xFF))
        e.w32(F + 0xDC10, 0)
        e.uc.mem_write(F + 0xF454, bytes(24))
        st79 = c["m79"]
        for mi, (hp, cond, mx) in enumerate(st79["members"]):
            b = MEMB + 0x4C4 * mi
            e.w32(b + 0x118, s32(hp))
            e.w32(b + 0x120, s32(cond))
            e.w32(b + 0x1F0, s32(mx))
        e.w64(F + 0xF418, STKP)
        e.w64(F + 0xF420, CNT)
        for i, (cnt, act, par) in enumerate(st79["stacks"]):
            e.w64(STKP + 8 * i, STKA + 80 * i)
            e.w64(STKA + 80 * i, INFO + 0x1C * i)
            e.uc.mem_write(INFO + 0x1C * i, struct.pack("<7i", act, 0, 0, 0, par, 0, 0))
            e.w32(CNT + 4 * i, cnt)
        event_ids = [struct.unpack(">h", d[0:2])[0] for d in c["data"]]
        oi = -1
        for oi, o in enumerate(c["ops"]):
            st.update(op=o, oi=oi, calls=[], low=False, nrand=0)
            op, a = o["op"], o["a"]
            kinds = KINDS[op]
            x = o["x"]
            if op in (73, 99):
                e.uc.mem_write(DBUF, event_buf(a[1], a[2]))
            if op == 81:
                vars_ = m76_vars(x)
                line = m76_line(x)
                e.uc.mem_write(F + 0xE9AC, struct.pack("<256i", *[s32(v) for v in vars_]))
                e.uc.mem_write(LINE, line)
                e.w32(F + 0xF428 + 8, s32(a[0]))
                ids_now = [s32(e.r32(CH + 0xC8 * kk)) for kk in range(64)]
                fk, fid = m76_fix(ids_now, line, vars_)
                if fk >= 0:
                    e.w32(CH + 0xC8 * fk, s32(fid))
            if op in m78.M78_OPS or (op == 81 and x[16] & 0xFF == 0x5A):
                player = (e.r64(F + 0x9A68) - CH) // 0xC8
                pokes, line2 = m78.fix_pokes(op, a, line if op == 81 else None,
                                             lambda kk, off: s32(e.r32(CH + 0xC8 * kk + off)), player, event_ids,
                                             c["fc"][0xB], vars_ if op == 81 else None)
                for kk, off, val in pokes:
                    e.w32(CH + 0xC8 * kk + off, s32(val))
                if line2 is not None:
                    e.uc.mem_write(LINE, line2)
                if op in m78.M78_OPS and KINDS[op][:1] == "k" and a[8] & 1:
                    a = [player] + list(a[1:])
            m79_restore = []
            if op in m79.M79_OPS:
                y = o["y"]
                player = (e.r64(F + 0x9A68) - CH) // 0xC8
                nt = e.r32(F + 0xF2CC)
                if y[0] & 0x400 and nt < 32:
                    e.w32(F + 0xF2D0 + 8 * nt, 0x13)
                    e.w32(F + 0xF2D4 + 8 * nt, 0)
                    e.w32(F + 0xF2CC, nt + 1)
                for pi in range(8):
                    if y[8 + 2 * pi] >= 0:
                        e.w32(CH + 0xC8 * player + y[8 + 2 * pi], s32(y[9 + 2 * pi]))
                for kk, off, val in m79.fix_pokes(op, lambda kk, off: s32(e.r32(CH + 0xC8 * kk + off)), player,
                                                   c["data"]):
                    e.w32(CH + 0xC8 * kk + off, s32(val))
                if KINDS[op][:1] == "k" and a[8] & 1:
                    a = [player] + list(a[1:])
                e.w32(G + 0x17548, s32(y[1]))
                e.w32(G + 0x3447C, s32(y[2]))
                e.uc.mem_write(F + 0xDC31, bytes([y[3] & 0xFF]))
                e.uc.mem_write(F + 0xDC36, bytes([(y[3] >> 8) & 0xFF]))
                e.w32(F + 0xC28, s32(y[4]))
                e.w32(F + 0xC2C, s32(y[5]))
                e.uc.mem_write(F + 0xE7AC, bytes(0x400))
                e.w32(F + 0xE7AC + 4 * c["fc"][0x2F], s32(y[6]))
                e.uc.mem_write(G + 0x169C8, b"\0")
                if y[0] & 0x100:
                    m79_restore.append((F + 0x9A68, e.r64(F + 0x9A68)))
                    e.w64(F + 0x9A68, 0)
                if y[0] & 0x200:
                    m79_restore.append((G + 0x4DE70, e.r64(G + 0x4DE70)))
                    e.w64(G + 0x4DE70, 0)
            if (kinds and kinds[0] == "k") or op == 70:
                for pi in range(4):
                    if x[16 + 2 * pi] >= 0:
                        e.w32(CH + 0xC8 * a[0] + x[16 + 2 * pi], s32(x[17 + 2 * pi]))
            if op == 70:
                # Generator constraint (both sides): a pattern-2 chara's map event index must be valid (GetEventData
                # has no bounds check); with no map events it wanders as pattern 3.
                nd = len(c["data"])
                for kk in range(64):
                    b = CH + 0xC8 * kk
                    if s32(e.r32(b + 0x3C)) == 2:
                        if nd:
                            e.w32(b + 0x4C, s32(e.r32(b + 0x4C)) % nd)
                        else:
                            e.w32(b + 0x3C, 3)
            e.w32(G + 0x17544, s32(x[0]))
            e.w32(G + 0x1A140, s32(x[1]))
            e.uc.mem_write(TOUCH + 0x3C + 6, bytes([x[2] & 0xFF, x[3] & 0xFF]))
            e.w32(F + 0xE468, s32(x[4]))
            e.w32(F + 0xE46C, s32(x[5]))
            e.w32(F + 0xC18, s32(x[6]))
            e.w32(F + 0xC20, s32(x[7]))
            e.w32(F + 0xFBD0, s32(x[8]))
            e.w32(APP + 0x184, s32(x[9]))
            regs = [(CH + 0xC8 * x) if kd == "k" else (FCB if kd == "p" else (DBUF if kd == "d" else
                    (LINE if kd == "L" else (F + 0xF428 if kd == "R" else x))))
                    for kd, x in zip(kinds, a) if kd != "s"]
            stack = [x for kd, x in zip(kinds, a) if kd == "s"]
            n0 = e.r32(F + 0xF2CC)
            try:
                raw = call(op, regs, stack)
            except RuntimeError:
                print("emu_charact: case %d op %d %s %r" % (ci, oi, NAMES[op], a))
                raise
            for addr, val in m79_restore:
                e.w64(addr, val)
            if op in m79.RET_STR:
                st["calls"].append((26, (), (cstr_b(raw),)))
            if op in m78.RET_PTR:
                ret = s32(raw - (F + 0x9A78))
            elif op in RET_BOOL:
                ret = s32(raw) & 1
            elif op in RET_VOID:
                ret = 0
            else:
                ret = s32(raw)
            if e.r32(F + 0xF2CC) > n0:
                hits["passive_trig"] += 1
            hits["rand"] += sum(1 for cl in st["calls"] if cl[0] == 7)
            hits["exec"] += sum(1 for cl in st["calls"] if cl[0] == 8)
            if op == 25:
                hits["valid" if ret else "invalid"] += 1
            if op in (29, 37, 50) and a[1] == 4:
                hits["jump_after"] += 1
            hits["pad_dir"] += sum(1 for cl in st["calls"] if cl[0] == 11 and cl[1][0])
            hits["common_event"] += sum(1 for cl in st["calls"] if cl[0] == 13)
            hits["event_active"] += sum(1 for cl in st["calls"] if cl[0] == 9 and cl[1][1])
            if op == 59 and e.r32(F + 0xF2CC) > n0:
                hits["move_end"] += 1
            if op == 57 and e.r32(CH + 0xC8 * a[0] + 0x78) == 2:
                hits["auto_walk"] += 1
            if op == 70:
                hits["movechara_calls"] += len(st["calls"])
            if op == 73:
                hits["init_overflow" if any(cl[0] == 1 for cl in st["calls"]) else "init_event"] += 1
            if op == 81:
                hits["script_ops"] += 1
                hits["script_missing"] += sum(1 for cl in st["calls"] if cl[0] == 1)
            if op == 80 and ret:
                hits["actor_active"] += 1
            if op == 81 and x[16] & 0xFF == 0x5A:
                hits["anime_change"] += 1
                hits["anime_mode3"] += (x[16] >> 8) & 0xFF == 3
            if op == 81 and x[16] & 0xFF == 0x55:
                hits["game_clear"] += 1
            for cl in st["calls"]:
                if cl[0] == 1 and cl[2] and cl[2][0].startswith(b"LoadCharaImage() load"):
                    hits["img_load"] += 1
                if cl[0] == 1 and cl[2] and cl[2][0].startswith(b"LoadCharaImage() recycle"):
                    hits["img_recycle"] += 1
                if cl[0] == 18 and op != 98:
                    hits["img_free"] += 1
            if op == 92 or (op == 81 and x[16] & 0xFF == 0x5A):
                kk = a[0] if op == 92 else -1
                if kk >= 0:
                    hits["look_changed" if e.r32(CH + 0xC8 * kk + 0x48) & 0x8000 else "look_same"] += 1
            if op in m79.M79_OPS:
                hits["floor_damage"] += sum(1 for cl in st["calls"] if cl[0] == 25)
                hits["poison_damage"] += sum(1 for cl in st["calls"] if cl[0] == 24)
                hits["null_member"] += o["y"][0] & 0xFF != 0
                if op == 116:
                    c20 = e.r32(F + 0xC20)
                    hits["save_request"] += c20 == 0x30005 and x[7] != 0x30005
                    hits["menu_request"] += c20 == 0x30000 and x[7] != 0x30000
                    hits["player_select"] += e.r32(F + 0xF2CC) > n0 and any(cl[0] == 3 for cl in st["calls"])
                if op == 115 and ret:
                    hits["player_active"] += 1
                if op in m79.LOAD_OPS and any(cl[0] == 15 for cl in st["calls"]):
                    hits["ctl_look"] += 1
            mine = snap(ret)
            theirs = read_snap(port)
            n_snaps += 1
            tt = per.setdefault(op, [0, 0])
            tt[0] += 1
            if mine != theirs:
                tt[1] += 1
                mism += 1
                if mism <= 6:
                    print("emu_charact: MISMATCH case %d op %d %s %r:" % (ci, oi, NAMES[op], a))
                    if mine[0] != theirs[0]:
                        d = [(k, theirs[0][k], mine[0][k]) for k in range(min(len(mine[0]), len(theirs[0])))
                             if theirs[0][k] != mine[0][k]]
                        print("   state (index, port, emu): %r" % d[:12])
                    if mine[1] != theirs[1]:
                        print("   ret port %r emu %r" % (theirs[1], mine[1]))
                    if mine[2] != theirs[2]:
                        print("   calls: port %r\n          emu %r" % (theirs[2][:30], mine[2][:30]))
                break
        else:
            continue
        for _ in range(oi + 1, len(c["ops"])):
            read_snap(port)
    for op in sorted(per):
        print("emu_charact: %-30s %6d ops, %d mismatches" % (NAMES[op], per[op][0], per[op][1]))
    for k, v in hits.items():
        print("emu_charact: %s %d" % (k, v))
    for nm, (lo, hi) in RANGES.items():
        n = (hi - lo) // 4
        missing = [hex(x) for x in range(lo, hi, 4) if x not in seen]
        if os.environ.get("EMU_MISSING") and missing:
            print("emu_charact: missing", nm, " ".join(missing))
        print("emu_charact: coverage %-60s %d / %d instructions%s" % (nm, n - len(missing), n,
              (" (not run: %s)" % " ".join(missing[:12])) if missing else ""))
    print("emu_charact: %d cases, %d operations, %d mismatches" % (len(cases), n_snaps, mism))
    return 1 if mism else 0


if __name__ == "__main__":
    sys.exit(main())
