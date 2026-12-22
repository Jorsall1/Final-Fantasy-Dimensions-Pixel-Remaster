#!/usr/bin/env python3
"""emu_tick.py -- FieldClass's field tick body, the system menu button resets, the battle pause mode, SetMapChange,
FieldSceneInit and GameClass::LoadStoryGameData (game/field_tick.cpp, Milestone 82).

Each case is the state those functions read and write: the mode words (+0xc18 / +0xc20 / +0xc28 / +0xc2c, LoadMap's
+0xc50..+0xc64), the mini map word +0xaf0, the countdowns +0xe468 / +0xe46c, +0xfbd0, +0xfc21, +0x5b1, the view chara
+0x9d78, the screen floats +0xc / +0x10 / +0x14, +0xfbf8 / +0xfc10 / +0xfc14..+0xfc1c / +0xfc23, the matrices
+0xdbb8.. / +0xdbd0.., the system menu widget [+0xfbd8] (its active item, +0x40 / +0x44), the slide pad [+0xfbe0]
(+8, +0xa0, +0xa2, +0xa4, +0xac vector), the two buttons [+0xfbe8] / [+0xfbf0] and the 8 script buttons (+0xfc30 /
+0xfc70 / +0xfc90 / +0xfc98), the touch block (+6 / +0x10 / +0x14), GameClass's keys (+0x17544 / +0x17548), config
+0x1a140, scenario +0x19fe0 / +0x19fe8, +0x169c8, +0x17608, +0x3447c, the group table [+0x1a050], App+0x2c / +0x30,
the suspend byte [GOT 0x45cae8], the battle pause words +0xdc10 / +0xdc14 / +0xfb8c..+0xfb94, the effect [+0xfba8]
(+0x18 / +0x19 / +0x50 / +0x128) and the effect manager's list (three nodes + the manager), +0xe470 / +0xe474, the
trigger queue, the charas' +0x14 and the event stacks (SyncScriptButton's sync event loop). The original runs a
sequence of operations under unicorn and the port (tools/parity/tick_cases) runs the same sequence; after every
operation the whole state, the return value and the ordered log of every outside call (with arguments) must be
identical. Before an op, up to 8 pokes (field, value) change scalar fields or event root infos on both sides.

Hooked (and logged; each answers the op's next scripted value): GameClass::_sprintf, every Move* the tick calls,
CheckRangeEvent / MoveEvent / MoveChara / MoveMessage / MoveSentence, KeyTrigger / KeyState, IsPlayerMoveEnd,
GetReferenceVariable, the MtxGraphics3D matrix calls (Ortho's float args, CalcTransposeMatrix's 16 words), Set3DMode,
PaletteExec, MenuWidget (Update / ResetActiveItem / ResetSelectState / SetActiveItem / the ctor / Initialize /
AddItem), CheckSyncEventActive, IsMovePlayerActive, IsMenuChangeEnabled, IsSaveMenuEnabled, SaveSuspendData,
GetColor, MtxTouchPanel::GetPosition, JobsMenuSlidePad (GetPadSize / CalcDir / CalcSubDir / the ctor), vector2::Length,
IsIPad, BattleClass::EffectPlay, GetVariable, ReserveSE2, the MtxEfc calls, GetEfcManager, SetWipe, ModeCheck,
ModeChange, operator new, JobsMenuButton's ctor, GetSystemMessage, GetStringWidth, setMemoryListType /
resetMemoryListType, _MALLOC, MtxPrimitive::Init, the 0x3dcbb4 snprintf (formatted), MtxFileManager::LoadFile,
InitMapDataInfo, bytearray::free, BufferControl::Init, ReadStoryMessageData, InitFlagAndVariableOfSelect / OfLoad and
SetFlag (with +0xe474). Not logged: GetChara (SyncScriptButton drops it), GetTouchInfo, vector2::operator-= (f32
subtraction), MATH_MIN. Run for real: every function under test, SyncScriptButton, GetModeName.

Generator constraints (both sides): the system menu widget, the slide pad and both buttons exist for MoveMainProcess
(it reads them unchecked); the view chara stays 0..63; the scenario stays 0..15 for LoadStoryGameData (the group table
is unchecked); the effect / manager links are node ids; the trigger count stays 0..32.

usage: emu_tick.py <libjniproxy.so> <tick_cases> [cases] [seed]
EMU_CANARY=1 runs the port's canary (must mismatch); EMU_MISSING=1 lists unrun instructions.
"""
import os
import random
import struct
import subprocess
import sys
import tempfile

import emu_core
from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ, UcError
from unicorn.arm64_const import (UC_ARM64_REG_LR, UC_ARM64_REG_PC, UC_ARM64_REG_SP, UC_ARM64_REG_X6,
                                 UC_ARM64_REG_X7, UC_ARM64_REG_X8, UC_ARM64_REG_S0, UC_ARM64_REG_S1,
                                 UC_ARM64_REG_S2, UC_ARM64_REG_S3, UC_ARM64_REG_S4, UC_ARM64_REG_S5)

G = emu_core.GAME
F = G + 0x350D0
APP = emu_core.GAME_HOLDER
LIMIT = 2_000_000
NRV = 24
NPOKE = 8
NARG = 8
NSCALAR = 70
NARRAY = 3 + 3 + 16 + 9 + 64 + 4 + 4 + 32
P = "_ZN10FieldClass"

OPS = [  # (op, name, symbol, return kind, args)
    (1, "MoveMainProcess", P + "15MoveMainProcessEv", "v", 0),
    (2, "ResetSystemMenuState", P + "20ResetSystemMenuStateEv", "v", 0),
    (3, "ResetSystemMenuButtonState", P + "26ResetSystemMenuButtonStateEib", "v", 2),
    (4, "IsScriptButtonSelectPushEnable", P + "30IsScriptButtonSelectPushEnableEv", "b", 0),
    (5, "ModeBattlePause", P + "15ModeBattlePauseEv", "v", 0),
    (6, "SetMapChange", P + "12SetMapChangeEiiiiiibb", "v", 8),
    (7, "FieldSceneInit", P + "14FieldSceneInitEv", "v", 0),
    (8, "LoadStoryGameData", "_ZN9GameClass17LoadStoryGameDataEv", "b", 0),
]
NAMES = {o[0]: o[1] for o in OPS}
SYM = {o[0]: o[2] for o in OPS}
RET = {o[0]: o[3] for o in OPS}
NARGS = {o[0]: o[4] for o in OPS}
RANGES = {
    "MoveMainProcess": (0x3B43C4, 0x3B4EB8),
    "ResetSystemMenuState": (0x3B42B8, 0x3B4300),
    "ResetSystemMenuButtonState": (0x3B4300, 0x3B43C4),
    "IsScriptButtonSelectPushEnable": (0x3D652C, 0x3D663C),
    "ModeBattlePause": (0x3B34CC, 0x3B3AD8),
    "SetMapChange": (0x3AFDE4, 0x3AFF88),
    "FieldSceneInit": (0x3AF8E4, 0x3AFBA4),
    "LoadStoryGameData": (0x3DFA2C, 0x3DFC4C),
}
# Proven dead (the other stack canary failure calls are outside the ranges):
# - 0x3b4eb4: MoveMainProcess's __stack_chk_fail call.
# - 0x3b447c..0x3b4514: the inlined MoveTrigger's entry shift (RemoveTrigger's memmove). The loop runs i = count - 1
#   down to 0 with x13 = i + 1 and w17 = the count; both start at the count and both drop by 1 on every pass (0x3b4448
#   w17 - 1, 0x3b4460 x13 - 1), so x13 >= w17 always holds at 0x3b4474 and the b.ge never falls through; when w17
#   reaches 0 the loop ends at 0x3b445c (x13 = 0 <= 1).
DEAD = {0x3B4EB4} | set(range(0x3B447C, 0x3B4514, 4))
HOOKS = [  # (log kind, symbol, number of int args after `this` (-1: a free function, args from x0))
    (10, "_ZN9GameClass8GetColorEiiii", 4), (23, "_ZN9GameClass9ModeCheckEi", 1),
    (27, P + "18IsMovePlayerActiveEv", 0), (30, "_ZN3App17setMemoryListTypeEi", 1),
    (31, "_ZN3App19resetMemoryListTypeEv", 0), (35, "_ZN10MenuWidget15ResetActiveItemEv", 0),
    (36, "_ZN10MenuWidget16ResetSelectStateEv", 0), (4, P + "27InitFlagAndVariableOfSelectEv", 0),
    (5, P + "25InitFlagAndVariableOfLoadEv", 0),
    (55, P + "15CheckRangeEventEv", 0), (56, P + "9MoveEventEv", 0), (57, P + "9MoveCharaEv", 0),
    (58, P + "11MoveMessageEv", 0), (59, P + "12MoveSentenceEv", 0), (60, "_ZN9GameClass10KeyTriggerEi", 1),
    (61, P + "15IsPlayerMoveEndEv", 0), (62, P + "20GetReferenceVariableEiii", 3), (63, P + "9MoveShakeEv", 0),
    (64, P + "9MoveTimerEv", 0), (65, P + "10MoveScrollEv", 0), (66, P + "7MoveFarEv", 0),
    (67, P + "16MoveBGLayerAnimeEv", 0), (68, "_ZN13MtxGraphics3D10PushMatrixEv", 0),
    (69, P + "9Set3DModeEP13MtxGraphics3D", 0), (70, "_ZN13MtxGraphics3D13SetMatrixModeEi", 1),
    (71, "_ZN13MtxGraphics3D12LoadIdentiryEv", 0), (74, "_ZN13MtxGraphics3D9PopMatrixEv", 0),
    (75, P + "8MoveFadeEv", 0), (76, P + "10MoveEffectEv", 0), (77, "_ZN16PaletteCtrlClass11PaletteExecEv", 0),
    (78, P + "11MoveObliqueEv", 0), (79, P + "11MoveMapZoomEv", 0), (80, P + "11MoveMiniMapEv", 0),
    (81, "_ZN10MenuWidget6UpdateEv", 0), (82, P + "20CheckSyncEventActiveEv", 0),
    (83, P + "19IsMenuChangeEnabledEv", 0), (84, "_ZN9GameClass15SaveSuspendDataEv", 0),
    (85, P + "17IsSaveMenuEnabledEv", 0),
    (89, "_ZN10MenuWidget13SetActiveItemEP8MenuItem", 0), (91, "_Z6IsIPadv", -1),
    (92, "_ZN16JobsMenuSlidePad10CalcSubDirEv", 0), (93, "_ZN9GameClass8KeyStateEi", 1),
    (95, P + "11GetVariableEii", 2), (96, "_ZN14SoundCtrlClass10ReserveSE2Ei", 1),
    (97, "_ZN15MtxEfcEventCtrl10InitializeEv", 0), (98, "_ZN10MtxEfcCtrl4ExecEv", 0),
    (100, "_ZN10MtxEfcCtrl8FinalizeEv", 0), (101, "_ZN10MtxEfcCtrl10InitializeEv", 0),
    (102, "_ZN9GameClass7SetWipeEiii", 3), (104, "_ZN9GameClass10ModeChangeEi", 1),
    (106, "_ZN10MenuWidgetC1Ev", 0), (107, "_ZN10MenuWidget10InitializeEv", 0),
    (108, "_ZN16JobsMenuSlidePadC1Eiiii", 4),
    (116, "_ZN9GameClass15InitMapDataInfoEPci", -2), (117, "_ZN9bytearray4freeEv", 0),
    (118, "_ZN13BufferControl4InitEv", 0), (119, "_ZN9GameClass20ReadStoryMessageDataEv", 0),
]
MODES = (0x40000, 0x40001, 0x40002, 0x40003, 0x40004, 0x40100, 0x41000, 0x20000, 0x10000, 0x10003, 0x30000,
         0x20101, 0x100000)
# The node ids of the effect list: 0 NULL, 1 the effect, 2 / 3 two other nodes, 4 the manager.
BYTES = {14, 15, 20, 22, 26, 27, 28, 29, 30, 39, 48, 49, 51, 61, 64}


def s32(v):
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v >> 31 else v


def f2b(x):
    return struct.unpack("<I", struct.pack("<f", x))[0]


def b2f(b):
    return struct.unpack("<f", struct.pack("<I", b & 0xFFFFFFFF))[0]


def gen_cases(n_cases, seed):
    rng = random.Random(seed)

    def small(lo, hi):
        return rng.randrange(lo, hi + 1)

    def word():
        return rng.choice((0, 0, 1, small(0, 31), small(-50, 50), rng.getrandbits(32) - (1 << 31), -1))

    def flt():  # (never a NaN: ARM and x86 pick different NaN operands)
        v = rng.choice((f2b(rng.choice((0.0, 1.0, 0.5, 640.0, 384.0, -3.0, 0.005, 0.05))), f2b(rng.uniform(-100, 100)),
                        f2b(rng.uniform(0, 0.1)), rng.getrandbits(32)))
        return v & ~0x00800000 if (v >> 23) & 0xFF == 0xFF else v

    def mode():
        return rng.choice(MODES) if rng.random() < 0.9 else rng.choice((small(0x3FFFE, 0x41001), word()))

    def scalar(i, n):
        if i in (0, 1):
            return mode()
        if i in (2, 3):
            return small(0, max(n - 1, 0))
        if i == 10:
            return rng.choice((0, 1, 1, 2))
        if i in (11, 12):
            return rng.choice((0, 1, 2, 5, -1, small(-3, 20), word()))
        if i == 13:
            return rng.choice((0, 15, 16, 17, 40, small(0, 30), word()))
        if i == 16:
            return small(0, 63)
        if i in (17, 18, 19, 31, 32):
            return flt()
        if i == 21:
            return rng.choice((0, -1, 1, 5, small(-3, 6), word()))
        if i == 23:
            return rng.choice((0, 0, 1, 2, 3, 4))
        if i == 24:
            return rng.choice((0, 1, 1, 2, -1))
        if i == 25:
            return rng.choice((0, 1, 1, 1, 2, 3, 4, 0x10000 | small(0, 3), 0x10000 | small(0, 3), 0x10000 | small(0, 0xFFFF),
                               word()))
        if i in BYTES:
            return rng.choice((0, 0, 1, 1, small(0, 255)))
        if i == 33:
            return rng.choice((0, 1, 1, 2))
        if i in (34, 35):
            return rng.choice((0, 0, 0x10000, 0x20000, 0x40000, 0x80000, rng.getrandbits(32)))
        if i in (36, 37):
            return rng.choice((0, rng.getrandbits(32)))
        if i == 38:
            return rng.choice((0, 14, 14, small(0, 15)))
        if i == 40:
            return 1
        if i == 41:
            return rng.choice((0, 1, 5, 31, 32, small(0, 32)))
        if i in (42, 43):
            return word()
        if i == 44:
            return rng.choice((2, 3, 3, 2, small(0, 4)))
        if i in (45, 46):
            return rng.choice((0, 1, 2, 3, small(-2, 10), word()))
        if i == 47:
            return rng.choice((0, 1, 1))
        if i == 50:
            return rng.choice((0, 1, 3, 10, small(-2, 40)))
        if i in range(52, 61):
            return rng.choice((0, 1, 2, 3, 4, 0))
        if i == 66:
            return rng.choice((0, 1, 1, rng.getrandbits(32)))
        if i in (67, 68, 69):
            return rng.choice((0, small(0, 5), word()))
        return word()

    cases = []
    for _ in range(n_cases):
        nmap, ncommon = small(0, 6), small(0, 3)
        if nmap + ncommon == 0:
            nmap = 1
        n = nmap + ncommon
        ev = [[rng.choice((0, 1, 1, 2, 3, -1)), rng.choice((0, 1, 2, 3, 3, 4, 5)), rng.choice((0, 1, 1, 2)),
               rng.choice((0, 0, 1))] for _ in range(n)]
        sc = [scalar(i, n) for i in range(NSCALAR)]
        if rng.random() < 0.5:
            sc[1] = sc[0]
        bmask = rng.getrandbits(8) if rng.random() < 0.85 else rng.choice((0x80, 0xC0, 0))
        c = {"nmap": nmap, "ncommon": ncommon, "ev": ev, "n": n,
             "fconst": bytes(rng.getrandbits(8) for _ in range(256)), "sc": sc,
             "c14": [word() for _ in range(64)], "trig": [word() for _ in range(64)], "bmask": bmask,
             "btn": [[small(0, 255), small(0, 255), word(), rng.choice((0, 0x20, 0xa8, 0xc8, word()))]
                     for _ in range(8)],
             "bid": [rng.choice((0, 1, 5, -1, small(-3, 9), small(0, 3), small(0, 3))) for _ in range(8)],
             "bsync": [rng.choice((0, 0, 1, small(0, 255))) for _ in range(8)],
             "bpush": [rng.choice((0, 0, 1, small(0, 255))) for _ in range(8)],
             "src": [rng.choice((0, 1, 1)), small(0, 255), word(), rng.choice((0, 0x20, 0xa8, 0xc8, small(-40, 300)))],
             "f0": [rng.choice((0, 1, 1)), small(0, 255), word(), rng.choice((0, 0x20, 0xa8, 0xc8, small(-40, 300)))],
             "groups": [rng.choice((0, 1, 2, 3, 4, 5, word())) for _ in range(16)],
             "dbb8": [word() for _ in range(3)], "fc14": [word() for _ in range(3)],
             "dbd0": [word() for _ in range(16)], "f40": [word() for _ in range(9)]}
        ops = []
        widget_off = False
        for _ in range(small(1, 30)):
            op = rng.choice([1] * 14 + [2, 3, 4] + [5] * 10 + [6, 6, 7, 8, 8])
            o = {"op": op, "a": [0] * NARG, "pokes": [],
                 "rv": [rng.choice((0, 1, 1, small(0, 9), rng.choice((1, 2, 4, 8)), f2b(1.0), word(), flt()))
                        for _ in range(NRV)]}
            if op == 3:
                o["a"][:2] = [rng.choice((0, 1, 5, small(-5, 5), word())), rng.choice((0, 1, 2, 3))]
            elif op == 6:
                o["a"] = [small(0, 3), word(), rng.choice((-1, small(0, 5))), word(), word(), small(0, 4),
                          rng.choice((0, 1, 2, 3)), rng.choice((0, 1, 2, 3))]
            pokes = []
            r = rng.random()
            if op == 5 and r < 0.6:  # the battle pause modes
                m = rng.choice(MODES[:7])
                pokes += [(0, m), (1, m)]
            elif r < 0.15:
                pokes.append((1, mode()))
            elif op == 8 and r < 0.5:
                pokes.append((38, small(0, 15)))
            for _ in range(rng.choice((0, 0, 1, 2, 3))):
                if rng.random() < 0.15:
                    pokes.append((100 + 4 * small(0, n - 1) + small(0, 3), rng.choice((0, 1, 2, 3, -1))))
                else:
                    i = small(0, NSCALAR - 1)
                    if i in (40,):
                        continue
                    pokes.append((i, scalar(i, n)))
            pokes = pokes[:NPOKE - 2]
            if widget_off:  # the widget comes back (MoveMainProcess reads it unchecked)
                pokes.insert(0, (40, 1))
                widget_off = False
            if op in (2, 3) and rng.random() < 0.3:
                pokes.append((40, 0))
                widget_off = True
            if op == 8:
                pokes.append((38, small(0, 15)))
            o["pokes"] = pokes
            ops.append(o)
        c["ops"] = ops
        cases.append(c)
    return cases


def write_cases(path, cases):
    w = [struct.pack("<i", len(cases))]
    for c in cases:
        w.append(struct.pack("<2i", c["nmap"], c["ncommon"]))
        for e in c["ev"]:
            w.append(struct.pack("<4i", *e))
        w.append(c["fconst"])
        w.append(struct.pack("<%di" % NSCALAR, *[s32(x) for x in c["sc"]]))
        for k in ("c14", "trig"):
            w.append(struct.pack("<%di" % len(c[k]), *[s32(x) for x in c[k]]))
        w.append(struct.pack("<i", c["bmask"]))
        for b in c["btn"]:
            w.append(struct.pack("<4i", *[s32(x) for x in b]))
        for k in ("bid", "bsync", "bpush"):
            w.append(struct.pack("<8i", *c[k]))
        for k in ("src", "f0"):
            w.append(struct.pack("<4i", *[s32(x) for x in c[k]]))
        for k in ("groups", "dbb8", "fc14", "dbd0", "f40"):
            w.append(struct.pack("<%di" % len(c[k]), *[s32(x) for x in c[k]]))
        w.append(struct.pack("<i", len(c["ops"])))
        for o in c["ops"]:
            w.append(struct.pack("<%di" % (1 + NARG), o["op"], *[s32(x) for x in o["a"]]))
            pk = list(o["pokes"]) + [(-1, 0)] * (NPOKE - len(o["pokes"]))
            for f, v in pk:
                w.append(struct.pack("<2i", f, s32(v)))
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
        v = self.b[self.p:self.p + n]
        self.p += n
        return bytes(v)


def read_snap(r):
    ints = r.ints(NSCALAR + NARRAY)
    ret = r.i()
    calls = []
    for _ in range(r.i()):
        kind = r.i()
        args = r.ints(r.i())
        strs = tuple(r.s() for _ in range(r.i()))
        calls.append((kind, tuple(args), strs))
    return ints, ret, tuple(calls)


def main():
    so, cases_bin = sys.argv[1:3]
    n_cases = int(sys.argv[3]) if len(sys.argv) > 3 else 2000
    seed = int(sys.argv[4]) if len(sys.argv) > 4 else 82
    e = emu_core.Emu(so)
    with tempfile.TemporaryDirectory() as td:
        return run(e, cases_bin, td, n_cases, seed)


def run(e, cases_bin, td, n_cases, seed):
    import re
    cases = gen_cases(n_cases, seed)
    cin, cout = os.path.join(td, "cases.bin"), os.path.join(td, "out.bin")
    write_cases(cin, cases)
    canary = ["--canary"] if os.environ.get("EMU_CANARY") else []
    r = subprocess.run([cases_bin] + canary + [cin, cout], capture_output=True, text=True)
    if r.returncode:
        print("emu_tick: tick_cases failed (%d): %s" % (r.returncode, r.stderr.strip()[-400:]))
        return 1
    port = Reader(open(cout, "rb").read())
    st = {"calls": [], "op": None, "low": False, "k": 0, "new": 0}
    fmt_re = re.compile(rb"%[ds]")

    def cstr_b(a):
        out = bytearray()
        while True:
            ch = e.r8(a + len(out))
            if not ch:
                return bytes(out)
            out.append(ch)

    def nxt():
        v = st["op"]["rv"][st["k"] % NRV]
        st["k"] += 1
        return v & 0xFFFFFFFF

    def log(kind, args=()):
        st["calls"].append((kind, tuple(s32(a) for a in args), ()))

    argreg = emu_core.ARGS + (UC_ARM64_REG_X6, UC_ARM64_REG_X7)
    reg = e.uc.reg_read

    def hk(sym, fn):
        if sym not in e.syms:
            raise RuntimeError("missing symbol " + sym)
        e.hook(e.syms[sym], fn)

    def h_sprintf(m):
        fmt = cstr_b(m.arg(1))
        regs = [m.arg(2), m.arg(3), m.arg(4), m.arg(5), reg(UC_ARM64_REG_X6), reg(UC_ARM64_REG_X7)]
        ints, strs = [], [fmt]
        for k, spec in enumerate(fmt_re.findall(fmt)):
            if spec == b"%d":
                ints.append(s32(regs[k]))
            else:
                strs.append(cstr_b(regs[k]))
        st["calls"].append((1, tuple(ints), tuple(strs)))
        return 0
    hk("_ZN9GameClass8_sprintfEPKcz", h_sprintf)

    for kind, sym, n in HOOKS:
        def fn(m, kind=kind, n=n):
            if n == -1:
                args = ()
            elif n == -2:
                args = (reg(argreg[2]),)
            else:
                args = tuple(reg(argreg[1 + j]) for j in range(n))
            log(kind, args)
            return nxt()
        hk(sym, fn)
    hk(P + "8GetCharaEi", lambda m: 0)

    TOUCH = e.alloc(0x40, bytes(0x40))
    WIDGET = e.alloc(0x100, bytes(0x100))
    WIDGET2 = e.alloc(0x100, bytes(0x100))
    PAD = e.alloc(0x100, bytes(0x100))
    BTN_E8 = e.alloc(0x100, bytes(0x100))
    BTN_F0 = e.alloc(0x100, bytes(0x100))
    OTHER = e.alloc(0x100, bytes(0x100))
    BTN = [e.alloc(0x100, bytes(0x100)) for _ in range(8)]
    EFF = e.alloc(0x200, bytes(0x200))
    NODES = [0, EFF, e.alloc(0x40, bytes(0x40)), e.alloc(0x40, bytes(0x40))]
    MGR = e.alloc(0x40, bytes(0x40))
    IDS = {0: 0, EFF: 1, NODES[2]: 2, NODES[3]: 3, MGR: 4}
    PTRS = [0, EFF, NODES[2], NODES[3], MGR]
    DUMMY = e.alloc(0x200, bytes(0x200))  # (EFF+0x128 set by a poke)
    MSG = e.alloc(0x400, bytes(0x400))
    PRIM = e.alloc(0x400, bytes(0x400))
    DATA = e.alloc(0x40, bytes(0x40))
    GROUPS = e.alloc(0x40, bytes(0x40))
    EVMAX = 16
    COUNTS = e.alloc(4 * EVMAX, bytes(4 * EVMAX))
    STACKS = e.alloc(8 * EVMAX, bytes(8 * EVMAX))
    LEVELS = [e.alloc(8 * 2, bytes(16)) for _ in range(EVMAX)]
    INFOS = [e.alloc(0x20, bytes(0x20)) for _ in range(EVMAX)]
    for i in range(EVMAX):
        e.w64(STACKS + 8 * i, LEVELS[i])
        e.w64(LEVELS[i], INFOS[i])
    NOSUS = e.r64(0x45CAE8)
    FC = e.alloc(0x100, bytes(0x100))
    e.w64(G + 0x44C90, FC)
    e.w64(F + 0xFBC0, FC)
    e.w64(F + 0xFBE0, PAD)
    e.w64(F + 0xFBE8, BTN_E8)
    e.w64(F + 0xFBF0, BTN_F0)
    e.w64(F + 0xF418, STACKS)
    e.w64(F + 0xF420, COUNTS)
    e.w64(G + 0x1A050, GROUPS)
    hk("_Z12GetTouchInfov", lambda m: TOUCH)
    ITEMS = {0: 0, 1: BTN_E8, 2: BTN_F0, 3: PAD, 4: OTHER}

    def h_ortho(m):
        log(72, [reg(r) & 0xFFFFFFFF for r in (UC_ARM64_REG_S0, UC_ARM64_REG_S1, UC_ARM64_REG_S2, UC_ARM64_REG_S3,
                                               UC_ARM64_REG_S4, UC_ARM64_REG_S5)])
        return nxt()
    hk("_ZN13MtxGraphics3D5OrthoEffffff", h_ortho)

    def h_transpose(m):
        log(73)
        out = reg(UC_ARM64_REG_X8)
        e.uc.mem_write(out, struct.pack("<16I", *[nxt() for _ in range(16)]))
        return 0
    hk("_ZN13MtxGraphics3D19CalcTransposeMatrixEv", h_transpose)

    def h_getpos(m):
        log(86, (m.arg(1),))
        x, y = nxt(), nxt()
        e.uc.reg_write(UC_ARM64_REG_S0, x)
        e.uc.reg_write(UC_ARM64_REG_S1, y)
        return x
    hk("_ZN13MtxTouchPanel11GetPositionEi", h_getpos)

    def h_padsize(m):
        log(87)
        v = nxt()
        e.uc.reg_write(UC_ARM64_REG_S0, v)
        return v
    hk("_ZN16JobsMenuSlidePad10GetPadSizeEv", h_padsize)

    def h_sub(m):  # vector2::operator-=(const vector2 &): f32 subtraction, not logged
        a, b = m.arg(0), m.arg(1)
        for j in (0, 4):
            x = b2f(e.r32(a + j)) - b2f(e.r32(b + j))
            try:
                v = struct.pack("<f", x)
            except OverflowError:
                v = struct.pack("<f", x * float("inf"))
            e.uc.mem_write(a + j, v)
        return a
    hk("_ZN7vector2mIERKS_", h_sub)

    def h_length(m):
        a = m.arg(0)
        log(88, (e.r32(a), e.r32(a + 4)))
        v = nxt()
        e.uc.reg_write(UC_ARM64_REG_S0, v)
        return v
    hk("_ZN7vector26LengthEv", h_length)

    def h_calcdir(m):
        log(90)
        d = nxt()
        e.w32(m.arg(1), s32(nxt()))
        return d
    hk("_ZN16JobsMenuSlidePad7CalcDirEPf", h_calcdir)
    hk("_Z8MATH_MINii", lambda m: s32(m.arg(0)) if s32(m.arg(0)) < s32(m.arg(1)) else s32(m.arg(1)))

    def h_effplay(m):
        log(94, (m.arg(1), m.arg(2), m.arg(5)))
        return EFF if nxt() & 1 else 0
    hk("_ZN11BattleClass10EffectPlayEiiP6BTLACTS1_i", h_effplay)

    def h_mgr(m):
        log(99)
        nxt()
        return MGR
    hk("_Z13GetEfcManagerv", h_mgr)

    NEWS = [WIDGET, PAD, BTN_F0, BTN_E8, WIDGET2]

    def h_new(m):
        log(105, (m.arg(0),))
        nxt()
        a = NEWS[st["new"] % len(NEWS)]
        st["new"] += 1
        return a
    hk("_Znwm", h_new)

    def item_id(a):
        return {e.r64(F + 0xFBE0): 1, e.r64(F + 0xFBF0): 2, e.r64(F + 0xFBE8): 3}.get(a, 9)

    def h_additem(m):
        log(109, (item_id(m.arg(1)),))
        return nxt()
    hk("_ZN10MenuWidget7AddItemEP8MenuItem", h_additem)

    def h_sysmsg(m):
        log(110, (m.arg(1),))
        nxt()
        return MSG + (m.arg(1) & 0x3FF)
    hk("_ZN9GameClass16GetSystemMessageEi", h_sysmsg)

    def h_width(m):
        log(111, (m.arg(1) - MSG,))
        return nxt()
    hk("_ZN13MtxGraphics3D14GetStringWidthEPKc", h_width)

    def h_button(m):
        log(112, (m.arg(1), m.arg(2), m.arg(3), m.arg(4) - MSG, m.arg(5), reg(UC_ARM64_REG_X6),
                  reg(UC_ARM64_REG_X7), e.r32(reg(UC_ARM64_REG_SP))))
        return nxt()
    hk("_ZN14JobsMenuButtonC1EiiiPKciiii", h_button)

    def h_malloc(m):
        log(113, (m.arg(0),))
        nxt()
        return PRIM
    hk("_Z7_MALLOCi", h_malloc)

    def h_prim(m):
        log(114, ((m.arg(0) - PRIM) // 0x60, m.arg(1), m.arg(2), m.arg(3)))
        return nxt()
    hk("_ZN12MtxPrimitive4InitEiii", h_prim)

    def h_snprintf(m):  # 0x3dcbb4 (buf, size, fmt, ...)
        txt = cstr_b(m.arg(2)).replace(b"%d", str(s32(m.arg(3))).encode())
        e.uc.mem_write(m.arg(0), txt + b"\0")
        return len(txt)
    e.hook(0x3DCBB4, h_snprintf)

    def h_loadfile(m):
        name = cstr_b(m.arg(1))
        mm = re.match(rb"mpkh(-?\d+)\.dat$", name)
        log(115, (int(mm.group(1)) if mm else -999,))
        ok = nxt() & 1
        e.uc.reg_write(emu_core.ARGS[1], 0x40 if ok else 0)
        return DATA if ok else 0
    hk("_ZN14MtxFileManager8LoadFileEPKc", h_loadfile)

    def h_setflag(m):
        log(120, (m.arg(1), m.arg(2), m.arg(3) & 0xFF, e.r32(F + 0xE474)))
        return nxt()
    hk(P + "7SetFlagEiib", h_setflag)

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

    # The scalar fields: (address, size); size 8 = a pointer kind.
    SCALAR = {0: (F + 0xC18, 4), 1: (F + 0xC20, 4), 2: (F + 0xC28, 4), 3: (F + 0xC2C, 4), 9: (F + 0xC64, 4),
              10: (F + 0xAF0, 4), 11: (F + 0xE468, 4), 12: (F + 0xE46C, 4), 13: (F + 0xFBD0, 4),
              14: (F + 0xFC21, 1), 15: (F + 0x5B1, 1), 16: (F + 0x9D78, 4), 17: (F + 0xC, 4), 18: (F + 0x10, 4),
              19: (F + 0x14, 4), 20: (F + 0xFBF8, 1), 21: (F + 0xFC10, 4), 22: (F + 0xFC23, 1), 23: ("item",),
              24: (WIDGET + 0x40, 4), 25: (WIDGET + 0x44, 4), 26: (TOUCH + 6, 1), 27: (TOUCH + 0x10, 1),
              28: (TOUCH + 0x14, 1), 29: (PAD + 0xA2, 1), 30: (PAD + 0xA4, 1), 31: (PAD + 0xAC, 4),
              32: (PAD + 0xB0, 4), 33: (G + 0x1A140, 4), 34: (G + 0x17544, 4), 35: (G + 0x17548, 4),
              36: (APP + 0x2C, 4), 37: (APP + 0x30, 4), 38: (G + 0x19FE0, 4), 39: (NOSUS, 1), 40: ("widget",),
              41: (F + 0xF2CC, 4), 42: (F + 0xDC10, 4), 43: (F + 0xDC14, 4), 44: (F + 0xFB8C, 4),
              45: (F + 0xFB90, 4), 46: (F + 0xFB94, 4), 47: ("eff",), 48: (EFF + 0x18, 1), 49: (EFF + 0x19, 1),
              50: (EFF + 0x50, 4), 51: ("e128",), 61: (G + 0x169C8, 1), 62: (G + 0x17608, 4), 63: (PAD + 8, 4),
              64: (PAD + 0xA0, 1), 65: (F + 0xF8C4, 4), 66: (G + 0x3447C, 4), 67: (G + 0x19FE8, 4),
              68: (F + 0xE470, 4), 69: (F + 0xE474, 4)}
    for i in range(5):
        SCALAR[4 + i] = (F + 0xC50 + 4 * i, 4)
    for i in range(6):
        SCALAR[52 + i] = (NODES[1 + i // 2] + (8, 0x10)[i % 2], "link")
    for i in range(3):
        SCALAR[58 + i] = (MGR + (0, 8, 0x10)[i], "link")

    def set_scalar(i, v):
        if i >= 100:
            ev, j = (i - 100) // 4, (i - 100) % 4
            if ev >= st["n"]:
                return
            if j == 0:
                e.w32(COUNTS + 4 * ev, s32(v))
            else:
                e.w32(INFOS[ev] + (0xC, 0, 0x10)[j - 1], s32(v))
            return
        d = SCALAR[i]
        if d[0] == "item":
            e.w64(WIDGET, ITEMS.get(v, OTHER))
        elif d[0] == "widget":
            e.w64(F + 0xFBD8, WIDGET if v else 0)
        elif d[0] == "eff":
            e.w64(F + 0xFBA8, EFF if v else 0)
        elif d[0] == "e128":
            e.w64(EFF + 0x128, DUMMY if v else 0)
        elif d[1] == "link":
            e.w64(d[0], PTRS[v] if 0 <= v < 5 else PTRS[0])
        elif d[1] == 1:
            e.uc.mem_write(d[0], bytes([v & 0xFF]))
        else:
            e.w32(d[0], s32(v))

    def get_scalar(i):
        d = SCALAR[i]
        if d[0] == "item":
            p = e.r64(WIDGET)
            return {0: 0, BTN_E8: 1, BTN_F0: 2, PAD: 3}.get(p, 4)
        if d[0] == "widget":
            return 1 if e.r64(F + 0xFBD8) else 0
        if d[0] == "eff":
            return 1 if e.r64(F + 0xFBA8) else 0
        if d[0] == "e128":
            return 1 if e.r64(EFF + 0x128) else 0
        if d[1] == "link":
            return IDS.get(e.r64(d[0]), 99)
        if d[1] == 1:
            return e.r8(d[0])
        return e.r32(d[0])

    def rd_btn(b):
        return [e.r8(b + 0xC), e.r8(b + 0xD), e.r32(b + 0x74), e.r32(b + 0xB0)]

    def snap(ret):
        v = [get_scalar(i) for i in range(NSCALAR)]
        v += [e.r32(F + 0xDBB8 + 4 * i) for i in range(3)]
        v += [e.r32(F + 0xFC14 + 4 * i) for i in range(3)]
        v += [e.r32(F + 0xDBD0 + 4 * i) for i in range(16)]
        v += [e.r32(F + 0x40 + 4 * i) for i in range(9)]
        v += struct.unpack("<64i", bytes(e.uc.mem_read(F + 0xF2D0, 256)))
        v += rd_btn(e.r64(F + 0xFBE8)) + rd_btn(e.r64(F + 0xFBF0))
        for b in BTN:
            v += rd_btn(b)
        return tuple(v), ret, tuple(st["calls"])

    def call(op, args):
        regs = [F if op != 8 else G] + list(args[:7])
        for rg, val in zip(argreg + (UC_ARM64_REG_X7,), regs):
            e.uc.reg_write(rg, val & 0xFFFFFFFFFFFFFFFF)
        sp = emu_core.STACK - 0x1000
        e.uc.reg_write(UC_ARM64_REG_SP, sp)
        if op == 6:
            e.uc.mem_write(sp, struct.pack("<Q", args[7] & 0xFF))
        e.uc.reg_write(UC_ARM64_REG_LR, emu_core.RET)
        try:
            e.uc.emu_start(e.syms[SYM[op]], emu_core.RET, count=LIMIT)
        except UcError as ex:
            raise RuntimeError("fault in %s (case %d): %s pc %#x" % (NAMES[op], st["ci"], ex, reg(UC_ARM64_REG_PC)))
        if st["low"]:
            raise RuntimeError("%s loaded below 0x1000 at pc %#x (case %d)" % (NAMES[op], reg(UC_ARM64_REG_PC),
                                                                              st["ci"]))
        if reg(UC_ARM64_REG_PC) != emu_core.RET:
            raise RuntimeError("%s did not return (pc %#x)" % (NAMES[op], reg(UC_ARM64_REG_PC)))
        return reg(emu_core.ARGS[0])

    mism = 0
    per = {}
    n_snaps = 0
    hits = {"touch": 0, "pad_reset": 0, "pad_active": 0, "slide_keys": 0, "script_push": 0, "save_btn": 0,
            "fade": 0, "suspend": 0, "menu_off": 0, "ortho": 0, "set3d": 0, "map_name_end": 0, "eff_play": 0,
            "eff_unlink": 0, "se": 0, "to_battle": 0, "battle_end": 0, "wipe": 0, "story_ok": 0, "story_fail": 0,
            "wide_button": 0}
    for ci, c in enumerate(cases):
        st["ci"] = ci
        st["n"] = c["n"]
        e.w32(F + 0xF3D8, c["nmap"])
        e.w32(F + 0xF3F8, c["ncommon"])
        for i, (cnt, state, active, par) in enumerate(c["ev"]):
            e.w32(COUNTS + 4 * i, cnt)
            e.w32(INFOS[i] + 0xC, state)
            e.w32(INFOS[i], active)
            e.w32(INFOS[i] + 0x10, par)
        e.uc.mem_write(FC, c["fconst"])
        e.w64(F + 0xFBE0, PAD)
        e.w64(F + 0xFBE8, BTN_E8)
        e.w64(F + 0xFBF0, BTN_F0)
        for i in range(NSCALAR):
            set_scalar(i, c["sc"][i])
        for k in range(64):
            e.w32(F + 0xC68 + 0xC8 * k + 0x14, s32(c["c14"][k]))
        e.uc.mem_write(F + 0xF2D0, struct.pack("<64i", *[s32(x) for x in c["trig"]]))
        for i in range(8):
            e.w64(F + 0xFC30 + 8 * i, BTN[i] if (c["bmask"] >> i) & 1 else 0)
            b = c["btn"][i]
            e.uc.mem_write(BTN[i] + 0xC, bytes([b[0], b[1]]))
            e.w32(BTN[i] + 0x74, s32(b[2]))
            e.w32(BTN[i] + 0xB0, s32(b[3]))
            e.w32(F + 0xFC70 + 4 * i, c["bid"][i])
            e.uc.mem_write(F + 0xFC98 + i, bytes([c["bsync"][i] & 0xFF]))
            e.uc.mem_write(F + 0xFC90 + i, bytes([c["bpush"][i] & 0xFF]))
        for b, v in ((BTN_E8, c["src"]), (BTN_F0, c["f0"])):
            e.uc.mem_write(b + 0xC, bytes([v[0] & 0xFF, v[1] & 0xFF]))
            e.w32(b + 0x74, s32(v[2]))
            e.w32(b + 0xB0, s32(v[3]))
        e.uc.mem_write(GROUPS, struct.pack("<16i", *[s32(x) for x in c["groups"]]))
        e.uc.mem_write(F + 0xDBB8, struct.pack("<3i", *[s32(x) for x in c["dbb8"]]))
        e.uc.mem_write(F + 0xFC14, struct.pack("<3i", *[s32(x) for x in c["fc14"]]))
        e.uc.mem_write(F + 0xDBD0, struct.pack("<16i", *[s32(x) for x in c["dbd0"]]))
        e.uc.mem_write(F + 0x40, struct.pack("<9i", *[s32(x) for x in c["f40"]]))
        oi = -1
        for oi, o in enumerate(c["ops"]):
            st["op"] = o
            st["calls"] = []
            st["low"] = False
            st["k"] = 0
            st["new"] = 0
            op = o["op"]
            for f, v in o["pokes"]:
                set_scalar(f, v)
            before = snap(0)[0]
            raw = call(op, o["a"][:NARGS[op]])
            kind = RET[op]
            ret = s32(raw) if kind == "i" else (raw & 0xFF if kind == "b" else 0)
            mine = snap(ret)
            kinds = [x[0] for x in st["calls"]]
            if op == 1:
                if before[NSCALAR - 70 + 20] and not mine[0][20]:
                    hits["touch"] += 1
                if 87 in kinds and 35 in kinds:
                    hits["pad_reset"] += 1
                if 89 in kinds:
                    hits["pad_active"] += 1
                if 90 in kinds and (mine[0][36] != before[36]):
                    hits["slide_keys"] += 1
                if mine[0][37] != before[37] and not 90 in kinds:
                    hits["script_push"] += 1
                if mine[0][NSCALAR + 31 + 64 + 4] == 1 and not before[NSCALAR + 31 + 64 + 4] == 1:
                    hits["save_btn"] += 1
                if any(x[0] == 10 and x[1][3] != 0 for x in st["calls"]):
                    hits["fade"] += 1
                if 84 in kinds:
                    hits["suspend"] += 1
                if kinds.count(10) >= 2 and 83 in kinds and 5 == mine[0][21]:
                    hits["menu_off"] += 1
                if 72 in kinds:
                    hits["ortho"] += 1
                if 69 in kinds:
                    hits["set3d"] += 1
                if before[15] and not mine[0][15]:
                    hits["map_name_end"] += 1
            elif op == 5:
                if 94 in kinds and mine[0][47]:
                    hits["eff_play"] += 1
                if 100 in kinds:
                    hits["eff_unlink"] += 1
                if 96 in kinds:
                    hits["se"] += 1
                if 102 in kinds:
                    hits["to_battle"] += 1
                if mine[0][41] == before[41] + 1 and before[0] == 0x41000:
                    hits["battle_end"] += 1
            elif op == 6:
                if 102 in kinds:
                    hits["wipe"] += 1
            elif op == 7:
                if any(x[0] == 112 and x[1][3] == 0x20 and x[1][4] != 0x1B4 for x in st["calls"]):
                    hits["wide_button"] += 1
            elif op == 8:
                hits["story_ok" if ret else "story_fail"] += 1
            theirs = read_snap(port)
            n_snaps += 1
            t = per.setdefault(op, [0, 0])
            t[0] += 1
            if mine != theirs:
                t[1] += 1
                mism += 1
                if mism <= int(os.environ.get("EMU_SHOW", "6")):
                    print("emu_tick: MISMATCH case %d op %d %s args %r pokes %r:" % (ci, oi, NAMES[op], o["a"],
                                                                                    o["pokes"]))
                    if mine[0] != theirs[0]:
                        d = [(k, theirs[0][k], mine[0][k]) for k in range(len(mine[0])) if theirs[0][k] != mine[0][k]]
                        print("   state (index, port, emu): %r" % d[:16])
                    if mine[1] != theirs[1]:
                        print("   ret: port %r emu %r" % (theirs[1], mine[1]))
                    if mine[2] != theirs[2]:
                        print("   calls: port %r\n          emu %r" % (theirs[2], mine[2]))
                break
        else:
            continue
        for _ in range(oi + 1, len(c["ops"])):
            read_snap(port)
    for op in sorted(per):
        print("emu_tick: %-32s %6d ops, %d mismatches" % (NAMES[op], per[op][0], per[op][1]))
    for k, v in hits.items():
        print("emu_tick: %s %d" % (k, v))
    for nm, (lo, hi) in RANGES.items():
        n = (hi - lo) // 4
        missing = [hex(x) for x in range(lo, hi, 4) if x not in seen and x not in DEAD]
        dead = len([x for x in range(lo, hi, 4) if x in DEAD])
        if os.environ.get("EMU_MISSING") and missing:
            print("emu_tick: missing", nm, " ".join(missing))
        print("emu_tick: coverage %-34s %d / %d instructions%s%s" % (
            nm, n - len(missing) - dead, n, (" + %d dead" % dead) if dead else "",
            (" (not run: %s)" % " ".join(missing[:12])) if missing else ""))
    print("emu_tick: %d cases, %d operations, %d mismatches" % (len(cases), n_snaps, mism))
    return 1 if mism else 0


if __name__ == "__main__":
    sys.exit(main())
