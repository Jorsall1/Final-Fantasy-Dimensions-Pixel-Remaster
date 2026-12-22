#!/usr/bin/env python3
"""emu_trigger.py -- FieldClass's trigger queue and event waits (game/field_trigger.cpp, M70).

Each case is a FieldClass state (the trigger queue at +0xf2cc / +0xf2d0, an event wait block, a registry, the
64 charas at +0xc68, the map words SetTriggerKeyPush's touch path reads) and a sequence of operations. The
original runs under unicorn and the port (tools/parity/trigger_cases) runs the same sequence; after every
operation the queue, the wait block, the registry, the player chara, App+0x30, GameClass+0x169c8, the return
value and the ordered log of every outside call (with arguments) must be identical.

Ops: 1 InitTriggerInfo, 2 AddTrigger(k, p), 3 AddTrigger(int *), 4 RemoveTrigger(i), 5 GetTriggerInfo(i),
6 GetTriggerName(k), 7 CheckTrigger(k, p), 8 MoveTrigger, 9..21 SetTrigger<X>(p), 22 SetTriggerSoundEnd,
23 SetTriggerKeyTrigger, 24 SetTriggerKeyPush, 25 MovePlayerOfTrigger, 26 IsMovePlayerActiveOfTrigger,
27 IsAppearEventRangeInTrigger, 28 SetRegistryPositive, 29 UpdateWait, 30 MoveWait.

Hooked (and logged): GameClass::_sprintf (the overflow message), KeyTrigger, KeyState, AddKeyState, AddTrigger,
MtxTouchPanel::GetPosition, IsShakeTargetOfChara, CompressPosition (a hash), PaletteCtrlClass::IsPaletteChange,
SoundCtrlClass::IsPlayBGM, FieldClass::SetVariable, IsDamagedFloor / DamagedFloor / IsDiseaseDamageEnabled /
IsDamagedPoison / DamagedPoison, IsMovePlayerActive, GetEventID. GetTouchInfo returns the case's touch block.
MATH_ABS, SetRegistryPositive and the inlined RemoveTrigger / AddTrigger run for real.

usage: emu_trigger.py <libjniproxy.so> <trigger_cases> [cases] [seed]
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
from unicorn.arm64_const import (UC_ARM64_REG_LR, UC_ARM64_REG_PC, UC_ARM64_REG_S0, UC_ARM64_REG_S1,
                                 UC_ARM64_REG_SP, UC_ARM64_REG_X5)

G = emu_core.GAME
F = G + 0x350D0
FL = F + 0xDA78
CH = F + 0xC68
LIMIT = 2_000_000
SET_NAMES = ["WaitEnd", "SelectEnd", "BattleEnd", "PaletteEnd", "EffectEnd", "ActorMoveEnd", "ActorActionAllEnd",
             "ActiveHit", "PassiveHit", "RangeInTrigger", "RangeInAlways", "RangeInSelect", "EventSelect"]
SET_SYMS = ["_ZN10FieldClass17SetTriggerWaitEndEi", "_ZN10FieldClass19SetTriggerSelectEndEi",
            "_ZN10FieldClass19SetTriggerBattleEndEi", "_ZN10FieldClass20SetTriggerPaletteEndEi",
            "_ZN10FieldClass19SetTriggerEffectEndEi", "_ZN10FieldClass22SetTriggerActorMoveEndEi",
            "_ZN10FieldClass27SetTriggerActorActionAllEndEi", "_ZN10FieldClass19SetTriggerActiveHitEi",
            "_ZN10FieldClass20SetTriggerPassiveHitEi", "_ZN10FieldClass24SetTriggerRangeInTriggerEi",
            "_ZN10FieldClass23SetTriggerRangeInAlwaysEi", "_ZN10FieldClass23SetTriggerRangeInSelectEi",
            "_ZN10FieldClass21SetTriggerEventSelectEi"]
NAMES = {1: "InitTriggerInfo", 2: "AddTrigger(k,p)", 3: "AddTrigger(int*)", 4: "RemoveTrigger", 5: "GetTriggerInfo",
         6: "GetTriggerName", 7: "CheckTrigger", 8: "MoveTrigger", 22: "SetTriggerSoundEnd",
         23: "SetTriggerKeyTrigger", 24: "SetTriggerKeyPush", 25: "MovePlayerOfTrigger",
         26: "IsMovePlayerActiveOfTrigger", 27: "IsAppearEventRangeInTrigger", 28: "SetRegistryPositive",
         29: "UpdateWait", 30: "MoveWait"}
SYM = {1: "_ZN10FieldClass15InitTriggerInfoEv", 2: "_ZN10FieldClass10AddTriggerEii",
       3: "_ZN10FieldClass10AddTriggerEPi", 4: "_ZN10FieldClass13RemoveTriggerEi",
       5: "_ZN10FieldClass14GetTriggerInfoEi", 6: "_ZN10FieldClass14GetTriggerNameEi",
       7: "_ZN10FieldClass12CheckTriggerEii", 8: "_ZN10FieldClass11MoveTriggerEv",
       22: "_ZN10FieldClass18SetTriggerSoundEndEv", 23: "_ZN10FieldClass20SetTriggerKeyTriggerEv",
       24: "_ZN10FieldClass17SetTriggerKeyPushEv", 25: "_ZN10FieldClass19MovePlayerOfTriggerEv",
       26: "_ZN10FieldClass27IsMovePlayerActiveOfTriggerEv", 27: "_ZN10FieldClass27IsAppearEventRangeInTriggerEPc",
       28: "_ZN10FieldClass19SetRegistryPositiveEPii", 29: "_ZN10FieldClass10UpdateWaitEPi",
       30: "_ZN10FieldClass8MoveWaitEPiS0_"}
for _k, (_n, _s) in enumerate(zip(SET_NAMES, SET_SYMS)):
    NAMES[9 + _k] = "SetTrigger" + _n
    SYM[9 + _k] = _s
RANGES = {"InitTriggerInfo": (0x3AF28C, 0x3AF2C0), "AddTrigger(k,p)": (0x3B4234, 0x3B42B8),
          "MoveTrigger": (0x3B54D4, 0x3B55DC), "SetTriggerBattleEnd": (0x3B5CA0, 0x3B5D10),
          "SetTriggerActorMoveEnd": (0x3B8568, 0x3B85D8), "SetTriggerPassiveHit": (0x3B8720, 0x3B8790),
          "SetTriggerActiveHit": (0x3B8790, 0x3B8800), "SetTriggerEventSelect": (0x3B8BDC, 0x3B8C4C),
          "MovePlayerOfTrigger": (0x3C1048, 0x3C10D4), "SetTriggerRangeInAlways": (0x3C10EC, 0x3C115C),
          "SetTriggerRangeInTrigger": (0x3C115C, 0x3C11CC), "SetTriggerRangeInSelect": (0x3C11CC, 0x3C123C),
          "MoveWait": (0x3C210C, 0x3C22C4), "UpdateWait": (0x3C22C4, 0x3C2560),
          "GetTriggerInfo": (0x3C2560, 0x3C2570), "SetTriggerWaitEnd": (0x3C2660, 0x3C26D0),
          "SetTriggerKeyPush": (0x3C26D0, 0x3C2B3C), "SetTriggerPaletteEnd": (0x3C2B3C, 0x3C2BAC),
          "SetTriggerActorActionAllEnd": (0x3C2BAC, 0x3C2C1C), "SetTriggerSoundEnd": (0x3C2C1C, 0x3C2C8C),
          "GetTriggerName": (0x3C2C8C, 0x3C2CB0), "AddTrigger(int*)": (0x3C2CB0, 0x3C2CBC),
          "RemoveTrigger": (0x3C2CBC, 0x3C2D10), "CheckTrigger": (0x3C2D10, 0x3C2D74),
          "SetTriggerKeyTrigger": (0x3C2D74, 0x3C2E7C), "SetTriggerSelectEnd": (0x3C2E7C, 0x3C2EEC),
          "SetTriggerEffectEnd": (0x3C2EEC, 0x3C2F5C), "IsMovePlayerActiveOfTrigger": (0x3D05BC, 0x3D05FC),
          "IsAppearEventRangeInTrigger": (0x3D14DC, 0x3D1508), "SetRegistryPositive": (0x3D2290, 0x3D22A0)}
KEYS = [0x20004, 0x80100, 0x10010, 0x40040, 0x100020, 0, 0x200000, 0x400000]
WAIT_TRIGGER = [36, 1, 2, 4, 7, 7, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 20, 21, 24, 32, 33, 35, 34]
# A chara: id, layer, cx, cy, cz, dir, ox, flags49, px, py, prev_dir, dir60, dir64, pos98, owner (+0x70), state (+0x74)
CH_OFF = [0x0, 0x8, 0xC, 0x10, 0x14, 0x18, 0x34, None, 0x54, 0x58, 0x5C, 0x60, 0x64, 0x98, 0x70, 0x74]
CH_FIELDS = len(CH_OFF)


def s32(v):
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v >> 31 else v


def fbits(f):
    return struct.unpack("<I", struct.pack("<f", f))[0]


def compress_hash(a):
    """FieldClass::CompressPosition's stand-in (trigger_cases.cpp CompressHash)."""
    v = 0
    for x in a:
        v = (v * 0x2F + (x & 0xFFFFFFFF)) & 0xFFFFFFFF
    return s32(v ^ 0x5A5A)


def gen_cases(n_cases, seed):
    rng = random.Random(seed)

    def small(lo, hi):
        return rng.randrange(lo, hi + 1)

    def entry():
        k = rng.choice((small(0, 0x24), 1, 2, 7, 9, 0xA, 0xE, 0x13, 0x15, 0x1B, small(0, 40)))
        if k == 7:
            p = small(0, 7)
        elif k == 2:
            p = small(0, 255)
        else:
            p = rng.choice((0, 0, 1, 2, 3, small(0, 20), -1))
        return [k, p]

    cases = []
    for _ in range(n_cases):
        touch_map = rng.random() < 0.4
        c = {"scen": 7 if touch_map or rng.random() < 0.3 else rng.choice((0, 1, 7, 14)),
             "map": 0x15E if touch_map or rng.random() < 0.2 else rng.choice((0, 0x15E, 100, 0x57D)),
             "sw": rng.choice((640.0, 640.0, 480.0, 1280.0, 853.5)),
             "sh": rng.choice((384.0, 384.0, 320.0, 768.0, 480.0)),
             "flags": rng.choice((0, 0, 2, 1, 3)), "shx": rng.choice((0, 0, small(-6, 6))),
             "shy": rng.choice((0, 0, small(-6, 6))), "mw": small(1, 40), "mh": small(1, 40),
             "lcount": small(0, 8), "fx": rng.choice((0.0, 12.5, float(small(-50, 300)))),
             "fy": rng.choice((0.0, -7.75, float(small(-50, 300)))),
             "layers": [[rng.choice((0, small(-100, 600))), rng.choice((0, small(-100, 600))),
                         rng.random() < 0.5, rng.random() < 0.5] for _ in range(8)],
             "keyflags": rng.choice((0, 0x4, small(0, 0xFFFF)))}
        ids = list(range(2, 18)) + [small(0, 40) for _ in range(48)]
        rng.shuffle(ids)
        charas = []
        for k in range(64):
            ch = [ids[k], small(0, 7), small(0, 30), small(0, 30), small(0, 2), small(0, 7), rng.choice((0, 0, small(-8, 8))),
                  rng.choice((0, 1, 8, 9, small(0, 255))), 0, 0, small(0, 7), small(0, 7), small(0, 7), small(0, 999),
                  rng.choice((0, 1, 2, small(0, 20))), rng.choice((0, 4, 4, 1))]
            ch[8] = ch[2] * 32 + rng.choice((16, 16, small(0, 31)))
            ch[9] = ch[3] * 32 + rng.choice((16, 16, small(0, 31)))
            charas.append(ch)
        player = small(0, 63)
        c["charas"], c["player"] = charas, player
        c["shake"] = [rng.random() < 0.3 for _ in range(64)]
        c["select"] = [small(-5, 50) for _ in range(8)]
        n = rng.choice((0, 0, small(0, 6), small(0, 32), 32, 31))
        c["trig"] = [entry() for _ in range(n)]
        wk = rng.choice((0, 1, 1, 2, 2, 4, 8, 9, 11, 13, 13, 15, 18, 18, 22, small(0, 23)))
        c["wait"] = [rng.choice((0, 1, 2, small(0, 9))), wk, rng.choice((0, 1, 2, 3, small(-2, 9)))]
        if wk == 2:
            c["wait"][2] = (small(0, 4) << 24) | (small(0, 40) << 8) | small(0, 255)
        c["reg"] = [small(-9, 9) for _ in range(3)]
        ops = []
        for _ in range(small(1, 30)):
            r = rng.random()
            o = {"op": 8, "a": [0, 0], "kt": 0, "ks": 0, "press": 0, "tx": 0.0, "ty": 0.0, "pal": 0, "bgm": 0,
                 "dmg": 0, "active": 0, "evid": 0}
            if r < 0.14:
                o["op"] = rng.choice((2, 2, 3))
                o["a"] = entry()
            elif r < 0.2:
                o["op"] = 4
                o["a"] = [small(0, 40), 0]
            elif r < 0.24:
                o["op"] = rng.choice((5, 6))
                o["a"] = [small(0, 31) if o["op"] == 5 else small(-3, 40), 0]
            elif r < 0.33:
                o["op"] = 7
                o["a"] = entry()
            elif r < 0.37:
                o["op"] = rng.choice((1, 8, 8))
            elif r < 0.47:
                o["op"] = rng.choice(range(9, 23))
                o["a"] = [small(0, 7) if o["op"] == 10 else rng.choice((0, 1, small(-3, 30))), 0]
            elif r < 0.62:
                o["op"] = rng.choice((23, 24, 24))
            elif r < 0.68:
                o["op"] = rng.choice((25, 26, 27, 28))
                o["a"] = [small(-9, 99), 0]
            else:
                o["op"] = rng.choice((29, 30, 30, 30))
                if rng.random() < 0.35:
                    # A fresh wait (as the script ops start one).
                    wk = rng.choice((1, 2, 4, 5, 6, 8, 9, 13, 15, 17, 18, 11, 22, small(0, 23)))
                    o["wait"] = [rng.choice((0, 1, 2, small(0, 9))), wk, rng.choice((0, 1, 2, 3, small(0, 9)))]
                    if wk == 2:
                        o["wait"][2] = (small(0, 4) << 24) | (small(0, 40) << 8) | small(0, 255)
                    if rng.random() < 0.5:
                        o["seed"] = [WAIT_TRIGGER[wk], o["wait"][0] if wk == 1 else
                                     (small(0, 7) if wk in (4, 5, 6) else
                                      small(0, 255) if wk == 2 else o["wait"][2])]
            o["kt"] = rng.choice((0, 0, 1 << small(0, 7), small(0, 255)))
            o["ks"] = rng.choice((0, 0, 1 << small(0, 7), small(0, 255)))
            o["press"] = 1 if rng.random() < (0.5 if touch_map else 0.15) else 0
            if o["press"]:
                # Near a chara 2..17's screen spot (the port's formula without shake / loop) or anywhere.
                want = 17 if rng.random() < 0.25 else small(2, 17)
                ch = next(x for x in charas if x[0] == want)
                sx = ch[6] + ch[8] - c["layers"][ch[1]][0] - int(c["fx"])
                sy = ch[9] + 0x10 - c["layers"][ch[1]][1] - int(c["fy"])
                tx = int(sx + c["sw"] * 0.5) / c["sw"] * 640.0
                ty = int(c["sh"] * 0.5 + sy) / c["sh"] * 384.0 - 26.0
                if rng.random() < 0.7:
                    o["tx"] = float(int(tx) + small(-30, 30)) + rng.choice((0.0, 0.5, 0.25))
                    o["ty"] = float(int(ty) + small(-38, 38)) + rng.choice((0.0, 0.5))
                    if rng.random() < 0.3:
                        p = charas[player]
                        p[2], p[3] = ch[2], ch[3] + 1
                else:
                    o["tx"], o["ty"] = float(small(0, 640)), float(small(0, 384))
            o["pal"] = 1 if rng.random() < 0.5 else 0
            o["bgm"] = 1 if rng.random() < 0.5 else 0
            o["dmg"] = small(0, 31)
            o["active"] = 1 if rng.random() < 0.6 else 0
            o["evid"] = rng.choice((0, 1, 2, small(0, 20)))
            ops.append(o)
        c["ops"] = ops
        cases.append(c)
    return cases


def write_cases(path, cases):
    w = [struct.pack("<i", len(cases))]
    for c in cases:
        w.append(struct.pack("<2i2f3i", c["scen"], c["map"], c["sw"], c["sh"], c["flags"], c["shx"], c["shy"]))
        w.append(struct.pack("<3i2fi", c["mw"], c["mh"], c["lcount"], c["fx"], c["fy"], c["keyflags"]))
        for l in c["layers"]:
            w.append(struct.pack("<4i", l[0], l[1], int(l[2]), int(l[3])))
        for ch in c["charas"]:
            w.append(struct.pack("<%di" % CH_FIELDS, *ch))
        w.append(struct.pack("<i", c["player"]))
        w.append(struct.pack("<64i", *[int(x) for x in c["shake"]]))
        w.append(struct.pack("<8i", *c["select"]))
        w.append(struct.pack("<i", len(c["trig"])))
        for t in c["trig"]:
            w.append(struct.pack("<2i", *t))
        w.append(struct.pack("<3i", *c["wait"]))
        w.append(struct.pack("<3i", *c["reg"]))
        w.append(struct.pack("<i", len(c["ops"])))
        for o in c["ops"]:
            wt = o.get("wait")
            sd = o.get("seed")
            w.append(struct.pack("<3i", o["op"], *o["a"]))
            w.append(struct.pack("<3i2f6i", o["kt"], o["ks"], o["press"], o["tx"], o["ty"], o["pal"], o["bgm"],
                                 o["dmg"], o["active"], o["evid"], 1 if wt else 0))
            w.append(struct.pack("<3i", *(wt or [0, 0, 0])))
            w.append(struct.pack("<3i", 1 if sd else 0, *(sd or [0, 0])))
    open(path, "wb").write(b"".join(w))


class Reader:
    def __init__(self, b):
        self.b, self.p = b, 0

    def i(self):
        v = struct.unpack_from("<i", self.b, self.p)[0]
        self.p += 4
        return v

    def s(self):
        n = self.i()
        if n < 0:
            return None
        v = self.b[self.p:self.p + n]
        self.p += n
        return bytes(v)


def read_snap(r):
    ints = tuple(r.i() for _ in range(1 + 64 + 3 + 3 + CH_FIELDS + 2))
    ret = r.i()
    rs = r.s()
    calls = []
    for _ in range(r.i()):
        kind = r.i()
        args = tuple(r.i() for _ in range(r.i()))
        strs = tuple(r.s() for _ in range(r.i()))
        calls.append((kind, args, strs))
    return ints, ret, rs, tuple(calls)


def main():
    so, cases_bin = sys.argv[1:3]
    n_cases = int(sys.argv[3]) if len(sys.argv) > 3 else 2000
    seed = int(sys.argv[4]) if len(sys.argv) > 4 else 70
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
        print("emu_trigger: trigger_cases failed (%d): %s" % (r.returncode, r.stderr.strip()[-400:]))
        return 1
    port = Reader(open(cout, "rb").read())
    st = {"calls": [], "op": None, "low": False}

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

    def h_sprintf(m):
        log(1, (m.arg(3),), (cstr_b(m.arg(1)), cstr_b(m.arg(2))))
        return 0
    hk("_ZN9GameClass8_sprintfEPKcz", h_sprintf)

    def key_bit(mask, ans):
        k = KEYS.index(s32(mask)) if s32(mask) in KEYS else -1
        return 1 if k >= 0 and (ans >> k) & 1 else 0

    def h_kt(m):
        log(2, (m.arg(1),))
        return key_bit(m.arg(1), st["op"]["kt"])
    hk("_ZN9GameClass10KeyTriggerEi", h_kt)

    def h_ks(m):
        log(3, (m.arg(1),))
        return key_bit(m.arg(1), st["op"]["ks"])
    hk("_ZN9GameClass8KeyStateEi", h_ks)
    hk("_ZN9GameClass11AddKeyStateEi", lambda m: log(4, (m.arg(1),)) or 0)
    hk("_Z12GetTouchInfov", lambda m: st["touch"])

    def h_pos(m):
        log(6, (m.arg(1),))
        e.uc.reg_write(UC_ARM64_REG_S0, fbits(st["op"]["tx"]))
        e.uc.reg_write(UC_ARM64_REG_S1, fbits(st["op"]["ty"]))
        return 0
    hk("_ZN13MtxTouchPanel11GetPositionEi", h_pos)
    hk("_ZN9GameClass10AddTriggerEi", lambda m: log(8, (m.arg(1),)) or 0)

    def h_shake(m):
        k = (m.arg(1) - CH) // 0xC8
        log(9, (k,))
        return 1 if st["case"]["shake"][k] else 0
    hk("_ZN10FieldClass20IsShakeTargetOfCharaEPi", h_shake)

    def h_comp(m):
        a = [s32(m.arg(i)) for i in range(1, 5)] + [s32(e.uc.reg_read(UC_ARM64_REG_X5))]
        log(10, a)
        return compress_hash(a) & 0xFFFFFFFF
    hk("_ZN10FieldClass16CompressPositionEiiiii", h_comp)
    hk("_ZN16PaletteCtrlClass15IsPaletteChangeEi", lambda m: log(11, (m.arg(1),)) or st["op"]["pal"])
    hk("_ZN14SoundCtrlClass9IsPlayBGMEv", lambda m: log(12) or st["op"]["bgm"])
    hk("_ZN10FieldClass11SetVariableEiii", lambda m: log(13, (m.arg(1), m.arg(2), m.arg(3))) or 0)
    for i, nm in enumerate(("_ZN10FieldClass14IsDamagedFloorEv", "_ZN10FieldClass12DamagedFloorEv",
                            "_ZN10FieldClass22IsDiseaseDamageEnabledEv", "_ZN10FieldClass15IsDamagedPoisonEv",
                            "_ZN10FieldClass13DamagedPoisonEv")):
        hk(nm, (lambda i: lambda m: log(14 + i) or ((st["op"]["dmg"] >> i) & 1))(i))
    hk("_ZN10FieldClass18IsMovePlayerActiveEv", lambda m: log(19) or st["op"]["active"])
    hk("_ZN10FieldClass10GetEventIDEPc", lambda m: log(20, (), (cstr_b(m.arg(1)),)) or st["op"]["evid"])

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
        regs = [F] + list(args)
        for reg, v in zip(emu_core.ARGS, regs[:6]):
            e.uc.reg_write(reg, v & 0xFFFFFFFFFFFFFFFF)
        e.uc.reg_write(UC_ARM64_REG_SP, emu_core.STACK - 0x1000)
        e.uc.reg_write(UC_ARM64_REG_LR, emu_core.RET)
        try:
            e.uc.emu_start(a, emu_core.RET, count=LIMIT)
        except UcError as ex:
            raise RuntimeError("fault in %s: %s" % (NAMES[op], ex))
        if st["low"]:
            raise RuntimeError("%s loaded below 0x1000 at pc %#x" % (NAMES[op], e.uc.reg_read(UC_ARM64_REG_PC)))
        if e.uc.reg_read(UC_ARM64_REG_PC) != emu_core.RET:
            raise RuntimeError("%s did not return (pc %#x)" % (NAMES[op], e.uc.reg_read(UC_ARM64_REG_PC)))
        return e.uc.reg_read(emu_core.ARGS[0])

    def write_chara(k, ch):
        base = CH + 0xC8 * k
        for j, off in enumerate(CH_OFF):
            if off is None:
                e.uc.mem_write(base + 0x49, bytes([ch[j] & 0xFF]))
            else:
                e.w32(base + off, ch[j])

    def read_chara(k):
        base = CH + 0xC8 * k
        return tuple(e.r8(base + 0x49) if off is None else e.r32(base + off) for off in CH_OFF)

    WAIT = e.alloc(0x40, bytes(0x40))
    PAIR = e.alloc(0x40, bytes(0x40))
    REG = e.alloc(0x40, bytes(0x40))
    EVSTR = e.alloc(0x10, b"EV" + bytes(14))
    st["touch"] = e.alloc(0x40, bytes(0x40))
    LAYERS = e.alloc(0x30 * 9, bytes(0x30 * 9))
    LINFO = e.alloc(0x28 * 9, bytes(0x28 * 9))

    def snap(ret, rs):
        ints = (e.r32(F + 0xF2CC),) + tuple(e.r32(F + 0xF2D0 + 4 * k) for k in range(64)) + \
            tuple(e.r32(WAIT + 4 * k) for k in range(3)) + tuple(e.r32(REG + 0x10 + 4 * k) for k in range(3)) + \
            read_chara(st["case"]["player"]) + (e.r32(emu_core.GAME_HOLDER + 0x30), e.r8(G + 0x169C8))
        return ints, ret, rs, tuple(st["calls"])

    mism = 0
    per = {}
    n_snaps = 0
    hits = {"touch_path": 0, "wait_done": 0, "overflow": 0}
    for ci, c in enumerate(cases):
        st["case"] = c
        e.w32(G + 0x19FE0, c["scen"])
        e.w32(FL + 0x198, c["map"])
        e.uc.mem_write(F + 0xC, struct.pack("<2f", c["sw"], c["sh"]))
        e.uc.mem_write(FL, bytes([c["flags"]]))
        e.w32(FL + 0x10, c["shx"])
        e.w32(FL + 0x14, c["shy"])
        e.w32(FL + 0x1A0, c["mw"])
        e.w32(FL + 0x1A4, c["mh"])
        e.w32(FL + 0x1C0, c["lcount"])
        e.uc.mem_write(FL + 0x219C, struct.pack("<2f", c["fx"], c["fy"]))
        e.w32(emu_core.GAME_HOLDER + 0x30, c["keyflags"])
        e.uc.mem_write(G + 0x169C8, b"\0")
        e.w64(FL + 0x130, LAYERS)
        e.w64(FL + 0x1C8, LINFO)
        for k, l in enumerate(c["layers"]):
            e.w32(LAYERS + 0x30 * k, l[0])
            e.w32(LAYERS + 0x30 * k + 4, l[1])
            e.uc.mem_write(LINFO + 0x28 * k + 3, bytes([int(l[2]), int(l[3])]))
        for k, ch in enumerate(c["charas"]):
            write_chara(k, ch)
        e.w64(F + 0x9A68, CH + 0xC8 * c["player"])
        for k, v in enumerate(c["select"]):
            e.w32(F + 0x3AC + 8 * k, v)
        e.w32(F + 0xF2CC, len(c["trig"]))
        e.uc.mem_write(F + 0xF2D0, bytes(0x100))
        for k, t in enumerate(c["trig"]):
            e.w32(F + 0xF2D0 + 8 * k, t[0])
            e.w32(F + 0xF2D4 + 8 * k, t[1])
        for k, v in enumerate(c["wait"]):
            e.w32(WAIT + 4 * k, v)
        e.uc.mem_write(REG, bytes(0x20))
        for k, v in enumerate(c["reg"]):
            e.w32(REG + 0x10 + 4 * k, v)
        oi = -1
        for oi, o in enumerate(c["ops"]):
            st["op"] = o
            st["calls"] = []
            st["low"] = False
            e.uc.mem_write(st["touch"] + 0x10, bytes([o["press"]]))
            if o.get("wait"):
                for k, v in enumerate(o["wait"]):
                    e.w32(WAIT + 4 * k, v)
            if o.get("seed"):
                n = e.r32(F + 0xF2CC)
                if n < 32:
                    e.w32(F + 0xF2D0 + 8 * n, o["seed"][0])
                    e.w32(F + 0xF2D4 + 8 * n, o["seed"][1])
                    e.w32(F + 0xF2CC, n + 1)
            op = o["op"]
            a = o["a"]
            if op in (2, 7):
                args = a
            elif op == 3:
                e.w32(PAIR, a[0])
                e.w32(PAIR + 4, a[1])
                args = [PAIR]
            elif op in (4, 5, 6) or 9 <= op <= 21:
                args = [a[0]]
            elif op == 27:
                args = [EVSTR]
            elif op == 28:
                args = [REG, a[0]]
            elif op == 29:
                args = [WAIT]
            elif op == 30:
                args = [WAIT, REG]
            else:
                args = []
            if op == 24 and o["press"] and c["scen"] == 7 and c["map"] == 0x15E:
                hits["touch_path"] += 1
            if e.r32(F + 0xF2CC) >= 32:
                hits["overflow"] += 1
            raw = call(op, args)
            ret, rs = 0, None
            if op == 5:
                ret = (raw - (F + 0xF2D0)) // 8
            elif op == 6:
                rs = cstr_b(raw)
            elif op in (7, 26, 27, 30):
                ret = s32(raw) & 1
            if op == 30 and o.get("seed") and not ret:
                hits["wait_done"] += 1
            mine = snap(ret, rs)
            theirs = read_snap(port)
            n_snaps += 1
            t = per.setdefault(op, [0, 0])
            t[0] += 1
            if mine != theirs:
                t[1] += 1
                mism += 1
                if mism <= 6:
                    print("emu_trigger: MISMATCH case %d op %d %s:" % (ci, oi, NAMES[op]))
                    for i, lab in enumerate(("state", "ret", "str", "calls")):
                        if mine[i] != theirs[i]:
                            if i == 0:
                                d = [(k, theirs[0][k], mine[0][k]) for k in range(len(mine[0])) if theirs[0][k] != mine[0][k]]
                                print("   state (index, port, emu): %r" % d)
                            else:
                                print("   %s: port %r\n   %s  emu %r" % (lab, theirs[i], " " * len(lab), mine[i]))
                break
        else:
            continue
        for _ in range(oi + 1, len(c["ops"])):
            read_snap(port)
    for op in sorted(per):
        print("emu_trigger: %-28s %6d ops, %d mismatches" % (NAMES[op], per[op][0], per[op][1]))
    for k, v in hits.items():
        print("emu_trigger: %s %d" % (k, v))
    for nm, (lo, hi) in RANGES.items():
        n = (hi - lo) // 4
        missing = [hex(x) for x in range(lo, hi, 4) if x not in seen]
        if os.environ.get("EMU_MISSING") and missing:
            print("emu_trigger: missing", nm, " ".join(missing))
        print("emu_trigger: coverage %-28s %d / %d instructions%s" % (nm, n - len(missing), n,
              (" (not run: %s)" % " ".join(missing[:12])) if missing else ""))
    print("emu_trigger: %d cases, %d operations, %d mismatches" % (len(cases), n_snaps, mism))
    return 1 if mism else 0


if __name__ == "__main__":
    sys.exit(main())
