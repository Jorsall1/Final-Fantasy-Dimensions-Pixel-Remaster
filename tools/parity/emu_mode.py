#!/usr/bin/env python3
"""emu_mode.py -- FieldClass's mode machine (game/field_mode.cpp, Milestone 81).

Each case is the field mode state: the mode words FieldClass+0xc18..+0xc64, the mini map words +0xaf0 / +0xaf4,
InitInit's words (+0x340..+0x380, +0x5b0, the 16 resource image words +0xb24 + 0x10 i, the +0xf8ac..+0xfa28 block,
the 64 image infos' image word +0x9a78 + 12 i, the 64 charas' +0x04 / +0x48), +0xfba8 / +0xfbac, +0xfc22, +0xdc14,
+0xdc31 / +0xdc36, the trigger queue +0xf2cc, the player record's +0x74 / +0x78 ([FieldClass+0x9a68]), the map /
common events' root infos and stack counts ([FieldClass+0xf418] / [+0xf420]), the script buttons (+0xfc30 / +0xfc70 /
+0xfc98, the source widget [+0xfbe8]), the system menu widget [+0xfbd8] (NULL or not) with the pad [+0xfbe0] +0xa2 /
+0xa4, GetTouchInfo() +6 / +0x14, GameClass+0x3447c and field_constant.dat ([GameClass+0x44c90]). The original runs a
sequence of operations under unicorn and the port (tools/parity/mode_cases) runs the same sequence; after every
operation the whole state, the return value and the ordered log of every outside call (with arguments) must be
identical. Before an op, up to 8 pokes (field, value) change scalar fields or event root infos on both sides (the
outside world: mode requests, the fade counters, a menu widget, the player's state).

Hooked (and logged; each answers the op's next scripted value): GameClass::_sprintf (formatted by its %d / %s list),
FieldClass::SetVariable / SetFlag / InitFlagAndVariableOf{Select,Load,Continue,Reload} / ReleaseProcess / the Init*
resets / LoadShadow / IsSelectReturnEnabled / IsSaveEnabled / IsMovePlayerActive / ReleaseScriptButton / LoadMap /
InitFadeInfo / ResetSystemMenuButtonState / MoveMainProcess / MovePlayer / MoveMessageSelect / GetControlMemberPos /
SetControlMember / SetNextMode(int) / ModeBattlePause / ModeScenePause / ModeEnd / ModeConnectPause / LoadMiniMap /
ReleaseMiniMap, PaletteCtrlClass::DisposeImage, GameClass::GetColor / ModeCheck / ReserveSoft / StartSaveScene,
App::releaseMemoryList / setMemoryListType / resetMemoryListType, MenuWidget::ResetActiveItem /
ResetSelectState, SoundCtrlClass::BGMFadeInit, MenuClass::MenuInit / MenuFunc. Not logged: GetTouchInfo (the touch
block), FieldClass::GetChara (SyncScriptButton drops its result). Every function under test, GetModeName,
GetCommonEventCount, GetBuffToWord, IsCharaActionWait and IsCharaStateEvent run for real (SceneMain runs the real UpdateMode /
UpdateSoftkey / ModeInit / ModeMain / ModeMenuPause, UpdateMode the real InitInit).

Generator constraints (both sides): +0xc28 / +0xc2c stay inside the event count (ModeMain's IsRootEventWait indexes
the stacks with +0xc28 unchecked; UpdateMode copies +0xc2c into it); the trigger count stays 0..32; the player is
never NULL (IsMenuChangeVisible / IsSaveMenuVisible do not check it).

usage: emu_mode.py <libjniproxy.so> <mode_cases> [cases] [seed]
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
from unicorn.arm64_const import UC_ARM64_REG_LR, UC_ARM64_REG_PC, UC_ARM64_REG_SP, UC_ARM64_REG_X6, UC_ARM64_REG_X7

G = emu_core.GAME
F = G + 0x350D0
LIMIT = 2_000_000
NRV = 16
NPOKE = 8
P = "_ZN10FieldClass"

OPS = [  # (op, name, symbol, return kind: i int, b bool, v void, args)
    (1, "GetMode", P + "7GetModeEv", "i", 0),
    (2, "GetPrevMode", P + "11GetPrevModeEv", "i", 0),
    (3, "GetMainMode", P + "11GetMainModeEv", "i", 0),
    (4, "GetSubMode()", P + "10GetSubModeEv", "i", 0),
    (5, "GetSubMode(int)", P + "10GetSubModeEi", "i", 1),
    (6, "IsUpdateNextMainMode", P + "20IsUpdateNextMainModeEv", "b", 0),
    (7, "IsUpdateMainMode", P + "16IsUpdateMainModeEii", "b", 2),
    (8, "IsUpdateNextSceneChange", P + "23IsUpdateNextSceneChangeEv", "b", 0),
    (9, "UpdateMode", P + "10UpdateModeEv", "v", 0),
    (10, "InitInit", P + "8InitInitEv", "v", 0),
    (11, "InitMain", P + "8InitMainEv", "v", 0),
    (12, "InitMenuPause", P + "13InitMenuPauseEv", "v", 0),
    (13, "InitBattlePause", P + "15InitBattlePauseEv", "v", 0),
    (14, "InitConnectPause", P + "16InitConnectPauseEv", "v", 0),
    (15, "InitScenePause", P + "14InitScenePauseEv", "v", 0),
    (16, "InitEnd", P + "7InitEndEv", "v", 0),
    (17, "UpdateSoftkey", P + "13UpdateSoftkeyEv", "v", 0),
    (18, "IsUpdateSoftkeyOfModeMain", P + "25IsUpdateSoftkeyOfModeMainEv", "b", 0),
    (19, "ModeInit", P + "8ModeInitEv", "v", 0),
    (20, "ModeMain", P + "8ModeMainEv", "v", 0),
    (21, "ModeMenuPause", P + "13ModeMenuPauseEv", "v", 0),
    (22, "IsRootEventWait", P + "15IsRootEventWaitEi", "b", 1),
    (23, "IsMenuChangeVisible", P + "19IsMenuChangeVisibleEv", "b", 0),
    (24, "IsSaveMenuVisible", P + "17IsSaveMenuVisibleEv", "b", 0),
    (25, "SyncScriptButton", P + "16SyncScriptButtonEv", "v", 0),
    (26, "SceneMain", P + "9SceneMainEv", "v", 0),
]
NAMES = {o[0]: o[1] for o in OPS}
SYM = {o[0]: o[2] for o in OPS}
RET = {o[0]: o[3] for o in OPS}
RANGES = {
    "FieldScene": (0x3B01F4, 0x3B01F8),
    "SceneMain": (0x3B01F8, 0x3B0324),
    "GetMode..IsUpdateMainMode": (0x3B2828, 0x3B2854),
    "IsUpdateNextMainMode..IsUpdateNextSceneChange": (0x3B2868, 0x3B28DC),
    "UpdateMode": (0x3B28DC, 0x3B29FC),
    "InitInit": (0x3B29FC, 0x3B2BC0),
    "InitMain..InitEnd": (0x3B2BC0, 0x3B2C08),
    "UpdateSoftkey": (0x3B2C08, 0x3B2D00),
    "IsUpdateSoftkeyOfModeMain": (0x3B2D00, 0x3B2D10),
    "ModeInit": (0x3B2D10, 0x3B2FD4),
    "ModeMain": (0x3B2FD4, 0x3B3170),
    "ModeMenuPause": (0x3B3170, 0x3B34CC),
    "IsSaveMenuVisible": (0x3D0624, 0x3D0688),
    "IsMenuChangeVisible": (0x3D06AC, 0x3D0788),
    "IsRootEventWait": (0x3D2218, 0x3D2258),
    "SyncScriptButton": (0x3D63E0, 0x3D652C),
}
DEAD = set()
HOOKS = [  # (log kind, symbol, number of int args after this; -1: a free function with 1 arg (GetBuffToWord: off))
    (2, P + "11SetVariableEiii", 3), (3, P + "7SetFlagEiib", 3),
    (4, P + "27InitFlagAndVariableOfSelectEv", 0), (5, P + "25InitFlagAndVariableOfLoadEv", 0),
    (6, P + "29InitFlagAndVariableOfContinueEv", 0), (7, P + "27InitFlagAndVariableOfReloadEv", 0),
    (8, P + "14ReleaseProcessEv", 0), (9, "_ZN16PaletteCtrlClass12DisposeImageEi", 1),
    (10, "_ZN9GameClass8GetColorEiiii", 4),
    (12, P + "11InitMiniMapEv", 0), (13, P + "7InitFarEv", 0), (14, P + "16InitBGLayerAnimeEv", 0),
    (15, P + "14InitScrollInfoEv", 0), (16, P + "16InitScreenFilterEv", 0), (17, P + "14InitSelectInfoEv", 0),
    (18, P + "12InitSentenceEv", 0), (19, P + "16InitSentenceInfoEv", 0), (20, P + "10InitEffectEv", 0),
    (21, P + "13InitShakeInfoEv", 0), (22, P + "10LoadShadowEv", 0),
    (23, "_ZN9GameClass9ModeCheckEi", 1), (24, P + "21IsSelectReturnEnabledEv", 0),
    (25, "_ZN9GameClass11ReserveSoftEii", 2), (26, P + "13IsSaveEnabledEv", 0),
    (27, P + "18IsMovePlayerActiveEv", 0), (28, P + "19ReleaseScriptButtonEv", 0),
    (29, "_ZN3App17releaseMemoryListEi", 1), (30, "_ZN3App17setMemoryListTypeEi", 1),
    (31, "_ZN3App19resetMemoryListTypeEv", 0), (32, P + "7LoadMapEiiiiib", 6), (33, P + "12InitFadeInfoEv", 0),
    (35, "_ZN10MenuWidget15ResetActiveItemEv", 0), (36, "_ZN10MenuWidget16ResetSelectStateEv", 0),
    (37, "_ZN14SoundCtrlClass11BGMFadeInitEv", 0), (38, P + "26ResetSystemMenuButtonStateEib", 2),
    (39, P + "15MoveMainProcessEv", 0), (40, P + "10MovePlayerEv", 0), (41, P + "17MoveMessageSelectEv", 0),
    (42, "_ZN9MenuClass8MenuInitEib", 2), (43, "_ZN9MenuClass8MenuFuncEv", 0),
    (44, "_ZN9GameClass14StartSaveSceneEi", 1), (45, "_ZN9GameClass19GetControlMemberPosEv", 0),
    (46, P + "16SetControlMemberEi", 1), (47, P + "11SetNextModeEi", 1),
    (48, P + "15ModeBattlePauseEv", 0), (49, P + "14ModeScenePauseEv", 0), (50, P + "7ModeEndEv", 0),
    (51, P + "16ModeConnectPauseEv", 0), (52, P + "11LoadMiniMapEv", 0), (53, P + "14ReleaseMiniMapEv", 0),
]
MODES = (0, 0x10000, 0x10001, 0x10002, 0x10003, 0x20000, 0x20100, 0x20101, 0x20102, 0x21000, 0x30000, 0x30001,
         0x30002, 0x30003, 0x30004, 0x30005, 0x30006, 0x30007, 0x30100, 0x31000, 0x40000, 0x40001, 0x40002, 0x40004,
         0x40100, 0x41000, 0x50000, 0x50001, 0x51000, 0x60000, 0x60001, 0x60100, 0x61000, 0x100000, 0x100001,
         0x100002, 0x100003, 0x101000)
NSCALAR = 38
NARRAY = 16 + 16 + 95 + 64 + 64 + 64 + 64 + 32


def s32(v):
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v >> 31 else v


def gen_cases(n_cases, seed):
    rng = random.Random(seed)

    def small(lo, hi):
        return rng.randrange(lo, hi + 1)

    def word():
        return rng.choice((0, 0, 1, small(0, 31), small(-50, 50), rng.getrandbits(32) - (1 << 31), -1))

    def mode():
        return rng.choice(MODES) if rng.random() < 0.9 else rng.choice((small(-5, 0x110000), word()))

    cases = []
    for _ in range(n_cases):
        nmap, ncommon = small(0, 6), small(0, 3)
        if nmap + ncommon == 0:
            nmap = 1
        n = nmap + ncommon
        ev = [[rng.choice((0, 1, 1, 2, 3, -1)), rng.choice((0, 1, 2, 3, 3, 4, 5)), rng.choice((0, 1, 1, 2)),
               rng.choice((0, 0, 1))] for _ in range(n)]

        def scalar(i):
            if i in (0, 2):
                return mode()
            if i in (4, 5):
                return small(0, n - 1)
            if i == 8:
                return rng.choice((0, 1, 2, 1, small(-1, 4)))
            if i == 9:
                return rng.choice((0, 5, 6, 7, 8, small(-2, 20)))
            if i in (10, 22, 25, 27, 28, 29, 30, 31, 32):
                return rng.choice((0, 1, small(0, 255)))
            if i == 11:
                return small(-2, 8)
            if i == 7:
                return rng.choice((0, 1, small(-2, 5), word()))
            if i == 19:
                return rng.choice((0, 1, 1, 2, -1))
            if i in (20, 21):
                return rng.choice((0, 1, 2, -1))
            if i == 33:
                return rng.choice((0, 1, 2, 3, rng.getrandbits(32)))
            if i == 34:
                return rng.choice((0, 1))
            if i == 35:
                return rng.choice((0, 1, 5, 30, 31, 32, small(0, 32)))
            if i == 36:
                return rng.choice((3, 4, small(0, 5)))
            if i == 37:
                return rng.choice((0, 1, 1, 2))
            return word()

        sc = [scalar(i) for i in range(NSCALAR)]
        if rng.random() < 0.5:
            sc[2] = sc[0]
        c = {"player": small(0, 63), "nmap": nmap, "ncommon": ncommon, "ev": ev,
             "fconst": bytes(rng.getrandbits(8) for _ in range(256)), "sc": sc,
             "w340": [word() for _ in range(16)], "wb24": [rng.choice((0, 1, 2, -1, word())) for _ in range(16)],
             "f8ac": [word() for _ in range(95)], "img": [word() for _ in range(64)],
             "c4": [word() for _ in range(64)], "c48": [rng.getrandbits(32) for _ in range(64)],
             "trig": [word() for _ in range(64)], "bmask": rng.getrandbits(8),
             "btn": [[small(0, 255), small(0, 255), word(), word()] for _ in range(8)],
             "bid": [rng.choice((0, 1, 5, -1, small(-3, 9))) for _ in range(8)],
             "bsync": [rng.choice((0, 0, 1, small(0, 255))) for _ in range(8)],
             "src": [small(0, 255), small(0, 255), word(), word()]}
        ops = []
        for _ in range(small(1, 30)):
            op = rng.choice(list(range(1, 26)) + [26] * 30 + [9, 9, 17, 17, 19, 19, 20, 20, 21, 21, 21, 23, 24, 25])
            o = {"op": op, "a": [0, 0], "pokes": [], "rv": [rng.choice((0, 1, 1, small(0, 7), word()))
                                                            for _ in range(NRV)]}
            if op == 5:
                o["a"][0] = word()
            elif op == 7:
                o["a"] = [mode(), mode()]
            elif op == 22:
                o["a"][0] = small(0, n - 1)
            pokes = []
            r = rng.random()
            if r < 0.15:  # a mode request (SetNextMode)
                pokes.append((2, mode()))
            elif r < 0.25:  # a new mode running
                m = mode()
                pokes += [(0, m), (2, m)]
            elif r < 0.32:  # the menu pause: phase / counter
                pokes += [(8, rng.choice((0, 1, 2))), (9, rng.choice((6, 7, 8, small(0, 9))))]
            for _ in range(rng.choice((0, 0, 0, 1, 2, 3))):
                if rng.random() < 0.2:
                    pokes.append((100 + 4 * small(0, n - 1) + small(0, 3), rng.choice((0, 1, 2, 3, -1))))
                else:
                    i = small(0, NSCALAR - 1)
                    pokes.append((i, scalar(i)))
            o["pokes"] = pokes[:NPOKE]
            ops.append(o)
        c["ops"] = ops
        cases.append(c)
    return cases


def write_cases(path, cases):
    w = [struct.pack("<i", len(cases))]
    for c in cases:
        w.append(struct.pack("<3i", c["player"], c["nmap"], c["ncommon"]))
        for e in c["ev"]:
            w.append(struct.pack("<4i", *e))
        w.append(c["fconst"])
        w.append(struct.pack("<%di" % NSCALAR, *[s32(x) for x in c["sc"]]))
        for k in ("w340", "wb24", "f8ac", "img", "c4", "c48", "trig"):
            w.append(struct.pack("<%di" % len(c[k]), *[s32(x) for x in c[k]]))
        w.append(struct.pack("<i", c["bmask"]))
        for b in c["btn"]:
            w.append(struct.pack("<4i", *[s32(x) for x in b]))
        w.append(struct.pack("<8i", *c["bid"]))
        w.append(struct.pack("<8i", *c["bsync"]))
        w.append(struct.pack("<4i", *[s32(x) for x in c["src"]]))
        w.append(struct.pack("<i", len(c["ops"])))
        for o in c["ops"]:
            w.append(struct.pack("<3i", o["op"], *[s32(x) for x in o["a"]]))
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


FMT_RE = re.compile(rb"%[ds]")


def main():
    so, cases_bin = sys.argv[1:3]
    n_cases = int(sys.argv[3]) if len(sys.argv) > 3 else 2000
    seed = int(sys.argv[4]) if len(sys.argv) > 4 else 81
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
        print("emu_mode: mode_cases failed (%d): %s" % (r.returncode, r.stderr.strip()[-400:]))
        return 1
    port = Reader(open(cout, "rb").read())
    st = {"calls": [], "op": None, "low": False, "k": 0}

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

    def h_sprintf(m):
        fmt = cstr_b(m.arg(1))
        regs = [m.arg(2), m.arg(3), m.arg(4), m.arg(5), e.uc.reg_read(UC_ARM64_REG_X6), e.uc.reg_read(UC_ARM64_REG_X7)]
        ints, strs = [], [fmt]
        for k, spec in enumerate(FMT_RE.findall(fmt)):
            if spec == b"%d":
                ints.append(s32(regs[k]))
            else:
                strs.append(cstr_b(regs[k]))
        st["calls"].append((1, tuple(ints), tuple(strs)))
        return 0
    e.hook(e.syms["_ZN9GameClass8_sprintfEPKcz"], h_sprintf)

    argreg = emu_core.ARGS + (UC_ARM64_REG_X6, UC_ARM64_REG_X7)
    for kind, sym, n in HOOKS:
        if sym not in e.syms:
            raise RuntimeError("missing symbol " + sym)

        def fn(m, kind=kind, n=n, sym=sym):
            first = 0 if sym.startswith("_Z13") else 1
            if sym.startswith("_Z13"):  # GetBuffToWord(buf, off): log off
                args = (s32(e.uc.reg_read(argreg[1])),)
            else:
                args = tuple(s32(e.uc.reg_read(argreg[first + j])) for j in range(n))
            st["calls"].append((kind, args, ()))
            return nxt()
        e.hook(e.syms[sym], fn)
    e.hook(e.syms[P + "8GetCharaEi"], lambda m: 0)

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

    TOUCH = e.alloc(0x40, bytes(0x40))
    PAD = e.alloc(0x100, bytes(0x100))
    WIDGET = e.alloc(0x100, bytes(0x100))
    FC = e.alloc(0x100, bytes(0x100))
    BTN = [e.alloc(0x100, bytes(0x100)) for _ in range(8)]
    SRC = e.alloc(0x100, bytes(0x100))
    EVMAX = 16
    COUNTS = e.alloc(4 * EVMAX, bytes(4 * EVMAX))
    STACKS = e.alloc(8 * EVMAX, bytes(8 * EVMAX))
    LEVELS = [e.alloc(8 * 2, bytes(16)) for _ in range(EVMAX)]
    INFOS = [e.alloc(0x20, bytes(0x20)) for _ in range(EVMAX)]
    for i in range(EVMAX):
        e.w64(STACKS + 8 * i, LEVELS[i])
        e.w64(LEVELS[i], INFOS[i])
    e.hook(e.syms["_Z12GetTouchInfov"], lambda m: TOUCH)
    e.w64(G + 0x44C90, FC)
    e.w64(F + 0xFBE0, PAD)
    e.w64(F + 0xFBE8, SRC)
    e.w64(F + 0xF418, STACKS)
    e.w64(F + 0xF420, COUNTS)

    def chara(k):
        return F + 0xC68 + 0xC8 * k

    # The scalar fields: (address, size) with size 1 / 4, or a special kind.
    def scalar_addr(i):
        if i <= 19:
            return {10: (F + 0xC40, 1)}.get(i, (F + 0xC18 + 4 * i, 4))
        return {20: (F + 0xAF0, 4), 21: (F + 0xAF4, 4), 22: (F + 0x5B0, 1), 23: (F + 0xFBA8, 4),
                24: (F + 0xFBAC, 4), 25: (F + 0xFC22, 1), 26: (F + 0xDC14, 4), 27: (F + 0xDC31, 1),
                28: (F + 0xDC36, 1), 29: (TOUCH + 6, 1), 30: (TOUCH + 0x14, 1), 31: (PAD + 0xA2, 1),
                32: (PAD + 0xA4, 1), 33: (G + 0x3447C, 4), 34: (F + 0xFBD8, 8), 35: (F + 0xF2CC, 4),
                36: (st["player"] + 0x74, 4), 37: (st["player"] + 0x78, 4)}[i]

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
        a, sz = scalar_addr(i)
        if sz == 1:
            e.uc.mem_write(a, bytes([v & 0xFF]))
        elif sz == 8:
            e.w64(a, WIDGET if v else 0)
        else:
            e.w32(a, s32(v))

    def get_scalar(i):
        a, sz = scalar_addr(i)
        if sz == 1:
            return e.r8(a)
        if sz == 8:
            return 1 if e.r64(a) else 0
        return e.r32(a)

    def snap(ret):
        v = [get_scalar(i) for i in range(NSCALAR)]
        v += struct.unpack("<16i", bytes(e.uc.mem_read(F + 0x340, 64)))
        v += [e.r32(F + 0xB24 + 0x10 * i) for i in range(16)]
        v += struct.unpack("<95i", bytes(e.uc.mem_read(F + 0xF8AC, 95 * 4)))
        v += [e.r32(F + 0x9A78 + 12 * k) for k in range(64)]
        v += [e.r32(chara(k) + 4) for k in range(64)]
        v += [e.r32(chara(k) + 0x48) for k in range(64)]
        v += struct.unpack("<64i", bytes(e.uc.mem_read(F + 0xF2D0, 256)))
        for b in BTN:
            v += [e.r8(b + 0xC), e.r8(b + 0xD), e.r32(b + 0x74), e.r32(b + 0xB0)]
        return tuple(v), ret, tuple(st["calls"])

    entry = [0]

    def call(op, args):
        regs = [F] + list(args)
        for reg, val in zip(argreg, regs):
            e.uc.reg_write(reg, val & 0xFFFFFFFFFFFFFFFF)
        e.uc.reg_write(UC_ARM64_REG_SP, emu_core.STACK - 0x1000)
        e.uc.reg_write(UC_ARM64_REG_LR, emu_core.RET)
        try:
            entry[0] ^= op == 26
            e.uc.emu_start(e.syms[P + "10FieldSceneEv" if op == 26 and entry[0] else SYM[op]], emu_core.RET, count=LIMIT)
        except UcError as ex:
            raise RuntimeError("fault in %s (case %d): %s pc %#x" % (NAMES[op], st["ci"], ex,
                                                                    e.uc.reg_read(UC_ARM64_REG_PC)))
        if st["low"]:
            raise RuntimeError("%s loaded below 0x1000 at pc %#x" % (NAMES[op], e.uc.reg_read(UC_ARM64_REG_PC)))
        if e.uc.reg_read(UC_ARM64_REG_PC) != emu_core.RET:
            raise RuntimeError("%s did not return (pc %#x)" % (NAMES[op], e.uc.reg_read(UC_ARM64_REG_PC)))
        return e.uc.reg_read(emu_core.ARGS[0])

    mism = 0
    per = {}
    n_snaps = 0
    hits = {"update_init": 0, "update_menu": 0, "update_battle": 0, "menu_init": 0, "save_scene": 0,
            "menu_end": 0, "to_main": 0, "end_to_title": 0, "load_map": 0, "resume": 0, "overflow": 0,
            "softkey": 0, "softkey_on": 0, "buttons_on": 0}
    for ci, c in enumerate(cases):
        st["ci"] = ci
        st["n"] = c["nmap"] + c["ncommon"]
        st["player"] = chara(c["player"])
        e.w64(F + 0x9A68, st["player"])
        e.w32(F + 0xF3D8, c["nmap"])
        e.w32(F + 0xF3F8, c["ncommon"])
        for i, (cnt, state, active, par) in enumerate(c["ev"]):
            e.w32(COUNTS + 4 * i, cnt)
            e.w32(INFOS[i] + 0xC, state)
            e.w32(INFOS[i], active)
            e.w32(INFOS[i] + 0x10, par)
        e.uc.mem_write(FC, c["fconst"])
        for i in range(NSCALAR):
            set_scalar(i, c["sc"][i])
        e.uc.mem_write(F + 0x340, struct.pack("<16i", *[s32(x) for x in c["w340"]]))
        for i in range(16):
            e.w32(F + 0xB24 + 0x10 * i, s32(c["wb24"][i]))
        e.uc.mem_write(F + 0xF8AC, struct.pack("<95i", *[s32(x) for x in c["f8ac"]]))
        for k in range(64):
            e.w32(F + 0x9A78 + 12 * k, s32(c["img"][k]))
            e.w32(chara(k) + 4, s32(c["c4"][k]))
            e.w32(chara(k) + 0x48, s32(c["c48"][k]))
        e.uc.mem_write(F + 0xF2D0, struct.pack("<64i", *[s32(x) for x in c["trig"]]))
        for i in range(8):
            e.w64(F + 0xFC30 + 8 * i, BTN[i] if (c["bmask"] >> i) & 1 else 0)
            b = c["btn"][i]
            e.uc.mem_write(BTN[i] + 0xC, bytes([b[0], b[1]]))
            e.w32(BTN[i] + 0x74, s32(b[2]))
            e.w32(BTN[i] + 0xB0, s32(b[3]))
            e.w32(F + 0xFC70 + 4 * i, c["bid"][i])
            e.uc.mem_write(F + 0xFC98 + i, bytes([c["bsync"][i] & 0xFF]))
        sb = c["src"]
        e.uc.mem_write(SRC + 0xC, bytes([sb[0], sb[1]]))
        e.w32(SRC + 0x74, s32(sb[2]))
        e.w32(SRC + 0xB0, s32(sb[3]))
        oi = -1
        for oi, o in enumerate(c["ops"]):
            st["op"] = o
            st["calls"] = []
            st["low"] = False
            st["k"] = 0
            op = o["op"]
            for f, v in o["pokes"]:
                set_scalar(f, v)
            raw = call(op, o["a"][:{5: 1, 7: 2, 22: 1}.get(op, 0)])
            kind = RET[op]
            ret = s32(raw) if kind == "i" else (raw & 0xFF if kind == "b" else 0)
            mine = snap(ret)
            for k2, args, strs in st["calls"]:
                if k2 == 1 and strs[0].startswith(b" next-mode"):
                    nm = {b"main_main": "to_main", b"end_to_title": "end_to_title", b"menu_pause_end": "menu_end"}
                    if strs[2] in nm:
                        hits[nm[strs[2]]] += 1
                elif k2 == 1 and strs[0].startswith(b"AddTrigger"):
                    hits["overflow"] += 1
                elif k2 == 12:  # InitInit's InitMiniMap
                    hits["update_init"] += 1
                elif k2 == 42:
                    hits["menu_init"] += 1
                elif k2 == 44:
                    hits["save_scene"] += 1
                elif k2 == 32:
                    hits["load_map"] += 1
                elif k2 == 25:
                    hits["softkey"] += 1
                    if args != (0, 0):
                        hits["softkey_on"] += 1
                elif k2 == 2 and op in (9, 26) and not any(x[0] == 33 for x in st["calls"]):
                    hits["update_menu"] += 1  # UpdateMode's InitMenuPause (no ModeInit in the op)
            if op in (19, 26) and any(x[0] == 6 for x in st["calls"]):
                hits["resume"] += 1
            if op in (9, 26) and any(x[0] == 1 and x[2][0].startswith(b"UpdateMode") and x[2][2].startswith(b"battle")
                                     and not x[2][1].startswith(b"battle") for x in st["calls"]):
                hits["update_battle"] += 1
            if op == 25 and any(mine[0][NSCALAR + 16 + 16 + 95 + 64 * 4 + 4 * i] for i in range(8)):
                hits["buttons_on"] += 1
            theirs = read_snap(port)
            n_snaps += 1
            t = per.setdefault(op, [0, 0])
            t[0] += 1
            if mine != theirs:
                t[1] += 1
                mism += 1
                if mism <= 6:
                    print("emu_mode: MISMATCH case %d op %d %s args %r pokes %r:" % (ci, oi, NAMES[op], o["a"],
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
        print("emu_mode: %-28s %6d ops, %d mismatches" % (NAMES[op], per[op][0], per[op][1]))
    for k, v in hits.items():
        print("emu_mode: %s %d" % (k, v))
    for nm, (lo, hi) in RANGES.items():
        n = (hi - lo) // 4
        missing = [hex(x) for x in range(lo, hi, 4) if x not in seen and x not in DEAD]
        dead = len([x for x in range(lo, hi, 4) if x in DEAD])
        if os.environ.get("EMU_MISSING") and missing:
            print("emu_mode: missing", nm, " ".join(missing))
        print("emu_mode: coverage %-44s %d / %d instructions%s%s" % (
            nm, n - len(missing) - dead, n, (" + %d dead" % dead) if dead else "",
            (" (not run: %s)" % " ".join(missing[:12])) if missing else ""))
    print("emu_mode: %d cases, %d operations, %d mismatches" % (len(cases), n_snaps, mism))
    return 1 if mism else 0


if __name__ == "__main__":
    sys.exit(main())
