#!/usr/bin/env python3
"""emu_chara.py -- FieldClass's field chara lookups, CheckMovePass and the chara event producers
(game/field_chara.cpp, M72).

Each case is a FieldClass field state: 64 charas at +0xc68 (every word random, the read ones shaped), the player
pointer +0x9a68 and the look index +0x9d78, a map (+0xdaf0 chip attribute table, +0xdc18 width / +0xdc1c height,
+0xdc38 layer count, +0xdc40 layer records with chips and attribute bytes), M map events (+0xf3d8 / +0xf3e0) and the
trigger queue (+0xf2cc). The original runs a sequence of operations under unicorn and the port
(tools/parity/chara_cases) runs the same sequence; after every operation the 64 charas, the trigger queue, the
return value and the ordered log of every outside call (with arguments) must be identical.

Hooked (and logged): GameClass::_sprintf, FieldClass::GetAfterPosition(int*) (a per-chara scripted compressed
position), CheckEventAppear(char *) (bit `op index & 7` of data +0x10), SetNextCharaCommand (+0x84 += 1),
SetCharaState (+0x74 = state), MoveCharaAction (+0x44 = the op's scripted value unless it is 0x7fffffff).
GetEventID(char *), GetBuffToWord and every function under test run for real.

usage: emu_chara.py <libjniproxy.so> <chara_cases> [cases] [seed]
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
from unicorn.arm64_const import UC_ARM64_REG_LR, UC_ARM64_REG_PC, UC_ARM64_REG_SP, UC_ARM64_REG_X6

G = emu_core.GAME
F = G + 0x350D0
CH = F + 0xC68
LIMIT = 2_000_000
DATA_SZ = 0x30
NWORDS = 0xC8 // 4
NO_CHANGE = 0x7FFFFFFF
MAXW = 12

OPS = [  # (op id, name, symbol, argument kinds) -- k: chara index -> pointer
    (1, "GetCharaOfLook", "_ZN10FieldClass14GetCharaOfLookEv", ""),
    (2, "GetCharaOfEmpty", "_ZN10FieldClass15GetCharaOfEmptyEv", ""),
    (3, "GetCharaOfPosition", "_ZN10FieldClass18GetCharaOfPositionEiii", "iii"),
    (4, "IsCharaFlags", "_ZN10FieldClass12IsCharaFlagsEPii", "ki"),
    (5, "GetCharaOfEventID", "_ZN10FieldClass17GetCharaOfEventIDEi", "i"),
    (6, "GetCharaOfLookAt", "_ZN10FieldClass16GetCharaOfLookAtEPi", "k"),
    (7, "GetCharaOfMoveDirAt", "_ZN10FieldClass19GetCharaOfMoveDirAtEPii", "ki"),
    (8, "CheckMovePass", "_ZN10FieldClass13CheckMovePassEPiiiiii", "kiiiii"),
    (9, "SetCharaFlags", "_ZN10FieldClass13SetCharaFlagsEPiib", "kii"),
    (10, "SetCharaFlagsDisabled", "_ZN10FieldClass21SetCharaFlagsDisabledEPii", "ki"),
    (11, "SetCharaFlagsEnabled", "_ZN10FieldClass20SetCharaFlagsEnabledEPii", "ki"),
    (12, "GetOwnerCharaState", "_ZN10FieldClass18GetOwnerCharaStateEPi", "k"),
    (13, "MoveCharaEvent", "_ZN10FieldClass14MoveCharaEventEPi", "k"),
    (14, "MoveCharaPassiveHit(c)", "_ZN10FieldClass19MoveCharaPassiveHitEPi", "k"),
    (15, "IsCharaActionMove", "_ZN10FieldClass17IsCharaActionMoveEPi", "k"),
    (16, "IsSelectedEvent", "_ZN10FieldClass15IsSelectedEventEPii", "ki"),
    (17, "MoveCharaActiveHit", "_ZN10FieldClass18MoveCharaActiveHitEPi", "k"),
    (18, "IsCharaActionWalkEnd", "_ZN10FieldClass20IsCharaActionWalkEndEPi", "k"),
    (19, "HasNextCharaCommand(c)", "_ZN10FieldClass19HasNextCharaCommandEPi", "k"),
    (20, "MoveCharaPassiveHit(c,d)", "_ZN10FieldClass19MoveCharaPassiveHitEPii", "ki"),
    (21, "IsCharaActionWait", "_ZN10FieldClass17IsCharaActionWaitEPi", "k"),
    (22, "SelectedEvent", "_ZN10FieldClass13SelectedEventEPi", "k"),
    (23, "DirToMoveFlag", "_ZN10FieldClass13DirToMoveFlagEi", "i"),
    (24, "DirToHitFlag", "_ZN10FieldClass12DirToHitFlagEi", "i"),
    (25, "DirToPassFlag", "_ZN10FieldClass13DirToPassFlagEi", "i"),
    (26, "IsCharaActionSync(c)", "_ZN10FieldClass17IsCharaActionSyncEPi", "k"),
    (27, "HasNextCharaCommand(i,n)", "_ZN10FieldClass19HasNextCharaCommandEii", "ii"),
    (28, "IsCharaActionSync(a)", "_ZN10FieldClass17IsCharaActionSyncEi", "i"),
    (29, "IsCharaStateEvent", "_ZN10FieldClass17IsCharaStateEventEPi", "k"),
    (30, "EventOptionToCharaFlags", "_ZN10FieldClass23EventOptionToCharaFlagsEi", "i"),
    (31, "CompressToCellX", "_ZN10FieldClass15CompressToCellXEi", "i"),
    (32, "CompressToCellY", "_ZN10FieldClass15CompressToCellYEi", "i"),
    (33, "CompressToLayer", "_ZN10FieldClass15CompressToLayerEi", "i"),
    (34, "CompressToTurnCount", "_ZN10FieldClass19CompressToTurnCountEi", "i"),
    (35, "CompressToCellZ", "_ZN10FieldClass15CompressToCellZEi", "i"),
    (36, "GetAppearEventDataOfPosition", "_ZN10FieldClass28GetAppearEventDataOfPositionEiii", "iii"),
]
NAMES = {o: n for o, n, _, _ in OPS}
SYM = {o: s for o, _, s, _ in OPS}
KINDS = {o: k for o, _, _, k in OPS}
RET_PTR = (1, 2, 3, 5, 6, 7)
RET_BOOL = (4, 15, 16, 18, 19, 21, 26, 27, 28, 29)
RET_INT = (8, 12, 23, 24, 25, 30, 31, 32, 33, 34, 35)
RANGES = {
    "SetCharaFlagsDisabled": (0x3B64E8, 0x3B64F8), "SetCharaFlagsEnabled": (0x3B64F8, 0x3B6508),
    "GetCharaOfLook": (0x3B67DC, 0x3B67F8), "GetCharaOfEmpty": (0x3B67F8, 0x3B6820),
    "GetCharaOfPosition": (0x3B6820, 0x3B6870), "IsCharaFlags": (0x3B6870, 0x3B6880),
    "GetCharaOfEventID": (0x3B6880, 0x3B68A8), "GetCharaOfLookAt": (0x3B68A8, 0x3B6960),
    "GetCharaOfMoveDirAt": (0x3B6960, 0x3B6A14), "CheckMovePass": (0x3B6A14, 0x3B6F14),
    "SetCharaFlags": (0x3B6F14, 0x3B6F38), "GetOwnerCharaState": (0x3B71D8, 0x3B71F0),
    "MoveCharaEvent": (0x3B7C84, 0x3B7D78), "MoveCharaPassiveHit(c)": (0x3B8000, 0x3B8008),
    "IsCharaActionMove": (0x3B8008, 0x3B8028), "IsSelectedEvent": (0x3B820C, 0x3B83E0),
    "MoveCharaActiveHit": (0x3B83E0, 0x3B8530), "IsCharaActionWalkEnd": (0x3B8530, 0x3B8558),
    "HasNextCharaCommand(c)": (0x3B8558, 0x3B8568), "MoveCharaPassiveHit(c,d)": (0x3B85D8, 0x3B8710),
    "IsCharaActionWait": (0x3B8710, 0x3B8720), "SelectedEvent": (0x3B892C, 0x3B8BDC),
    "DirToFlags": (0x3B9784, 0x3B97A8), "IsCharaActionSync(c)+HasNext(i,n)": (0x3B9A44, 0x3B9A60),
    "IsCharaActionSync(a)+IsCharaStateEvent": (0x3BAE40, 0x3BAE5C), "EventOptionToCharaFlags": (0x3BC644, 0x3BC64C),
    "CompressTo*": (0x3CC75C, 0x3CC784), "GetAppearEventDataOfPosition": (0x3CFAA4, 0x3CFBC8),
}


def s32(v):
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v >> 31 else v


def gen_cases(n_cases, seed):
    rng = random.Random(seed)

    def small(lo, hi):
        return rng.randrange(lo, hi + 1)

    cases = []
    for _ in range(n_cases):
        w = rng.choice((1, 2, 3, 4, 5, 6, 6, 8, small(1, MAXW)))
        h = rng.choice((1, 2, 3, 4, 5, 6, 6, 8, small(1, MAXW)))
        nl = rng.choice((0, 1, 1, 2, 2, 2, 3))
        layers = []
        for _l in range(nl):
            hc = 1 if rng.random() < 0.85 else 0
            ha = 1 if rng.random() < 0.5 else 0
            lx = 1 if rng.random() < 0.2 else 0
            ly = 1 if rng.random() < 0.2 else 0
            chips = [rng.choice((0, 0x001, 0x002, 0x003, (small(0, 1) << 8) | small(0, 15))) for _ in range(w * h)]
            attr = [rng.choice((0, 0, 0, 0, 1, 2, 9, 11, small(0, 18))) for _ in range(w * h)]
            layers.append((hc, ha, lx, ly, chips, attr))
        recs = []
        for _r in range(32):
            recs.append((rng.choice((15, 15, 15, 0, small(0, 15), small(0, 255))),
                         rng.choice((0, 0, 0, 0, 1, 2, 0x20, 0x20, 0x200, 0x22, 0x201, 0x220, small(0, 0x3FF)))))
        m = rng.choice((0, 1, 2, 3, 4, 5, 6, small(0, 8)))
        ids = [rng.choice((small(-2, 12), small(0, 12), 0x7D)) for _ in range(m)]
        data = []
        for i in range(m):
            d = bytearray(rng.randrange(256) for _ in range(DATA_SZ))
            d[0:2] = struct.pack(">h", ids[i])
            d[2], d[3] = small(0, w), small(0, h)
            d[4], d[5] = rng.choice((0, 1, 1, 1, 2, 3)), rng.choice((0, 1, 1, 1, 2, 3))
            d[6] = rng.choice((0, 1, 1, small(0, 255)))
            d[7] = rng.choice((0, 0, 1, 1, 1, small(0, 255)))
            d[0x2E] = rng.choice((0, 0, 1, 2, small(0, max(nl, 1)), small(0, 0x13)))
            d[0x10] = rng.choice((0xFF, 0xFF, small(0, 255)))
            data.append(bytes(d))
        charas = []
        for k in range(64):
            cw = [rng.choice((0, 0, 0, 1, -1, small(-5, 300))) for _ in range(NWORDS)]
            cw[0] = rng.choice(ids + [-1, -1, small(-2, 14), 0x7D]) if ids else rng.choice((-1, small(-2, 14)))
            cw[2] = rng.choice((0, 0, 0, 1, 2, small(-1, 3)))
            cw[3], cw[4] = small(-1, w), small(-1, h)
            cw[0x18 // 4] = small(0, 7)
            cw[0x44 // 4] = small(0, 6)
            cw[0x68 // 4] = rng.choice((cw[0x44 // 4], cw[0x44 // 4], small(0, 6)))
            cw[0x48 // 4] = (rng.choice((0xC40, 0xC40, 0x4C40, 0xC00, 0x840, 0x800, 0, small(0, 0xFFFF))) |
                             rng.choice((0, 0, 1, 1, 0x100, 0x101)))
            cw[0x50 // 4] = small(-2, 40)
            cw[0x5C // 4] = small(0, 7)
            cw[0x74 // 4] = rng.choice((2, 3, 4, 5, small(0, 6)))
            cw[0x78 // 4] = rng.choice((0, 1, 1, 2, 2, 3, 4, 5, 6, 7, 8, 9, -1, small(0, 40)))
            cw[0x84 // 4] = small(0, 4)
            cw[0x88 // 4] = rng.choice((cw[0x84 // 4], small(0, 4)))
            charas.append(cw)
        player = small(0, 63)
        # Crowd the player's neighbourhood (the chara-blocked paths).
        pc = charas[player]
        pc[0x48 // 4] |= 0xC40 if rng.random() < 0.9 else 0
        for _n in range(rng.choice((0, 1, 2, 3, 6))):
            k = small(0, 63)
            if k == player:
                continue
            dd = small(0, 7)
            dxs = (0, 0, -1, 1, -1, -1, 1, 1)
            dys = (-1, 1, 0, 0, -1, 1, -1, 1)
            charas[k][2], charas[k][3], charas[k][4] = pc[2], pc[3] + dxs[dd], pc[4] + dys[dd]
            if rng.random() < 0.7:
                charas[k][0x48 // 4] |= 0xC40
        for kk, cid in zip(rng.sample(range(64), min(len(ids), 64)), ids):  # the event IDs have charas
            if rng.random() < 0.8:
                charas[kk][0] = cid
        after = []
        for k in range(64):
            cw = charas[k]
            x, y, ly = cw[3], cw[4], cw[2]
            if rng.random() < 0.5:
                x += rng.choice((-1, 0, 1))
                y += rng.choice((-1, 0, 1))
            if rng.random() < 0.1:
                ly = small(0, 15)
            after.append(((x & 0xFF) | ((y & 0xFF) << 8) | ((ly & 0xF) << 20) | (rng.choice((0, 0, small(0, 255))) << 24))
                         & 0x7FFFFFFF)
        trig = [[small(1, 0x23), small(-2, 20)] for _ in range(rng.choice((0, 0, 1, 2, small(0, 32), 31, 32)))]
        if rng.random() < 0.1:  # no empty slot (GetCharaOfEmpty's NULL exit)
            for cw in charas:
                if cw[0] == -1:
                    cw[0] = small(0, 14)
        # "Open field" cases: open chips, the player on layer 0 in the map's middle, solid charas in the cells
        # around it and events on and around it (the chara-blocked / hit / select paths).
        hood = []
        if rng.random() < 0.45 and layers:
            recs = [(15, rng.choice((0, 0, 0, 0, 0, 0x20, 0x200))) for _ in range(32)]
            for li in range(len(layers)):
                hc, ha, lx, ly, chips, attr = layers[li]
                layers[li] = (hc, ha, lx, ly, chips, [0] * (w * h))
            pc[2], pc[3], pc[4] = 0, small(0, w - 1), small(0, h - 1)
            pc[0x48 // 4] |= 0xC40
            pc[0x78 // 4] = rng.choice((1, 1, 1, 2, 0))
            dxs = (0, 0, -1, 1, -1, -1, 1, 1)
            dys = (-1, 1, 0, 0, -1, 1, -1, 1)
            for dd in range(8):
                if rng.random() < 0.6:
                    k = small(0, 63)
                    if k == player:
                        continue
                    cw = charas[k]
                    cw[2], cw[3], cw[4] = 0, pc[3] + dxs[dd], pc[4] + dys[dd]
                    cw[0x48 // 4] |= 0xC40 if rng.random() < 0.85 else 0x800
                    cw[0x18 // 4] = (1, 0, 3, 2, 7, 6, 5, 4)[dd] if rng.random() < 0.7 else small(0, 7)
                    cw[0x78 // 4] = rng.choice((0, 0, 3, 5, 6, 9, 1, 2))
                    if rng.random() < 0.6:
                        cw[0x68 // 4] = cw[0x44 // 4] + small(1, 3)
                    hood.append(k)
            for i in range(len(data)):
                if rng.random() < 0.6:
                    d = bytearray(data[i])
                    d[0x2E] = 0
                    d[2], d[3] = max(0, pc[3] + small(-2, 1)), max(0, pc[4] + small(-2, 1))
                    d[7] = rng.choice((0, 1, 1))
                    d[0x10] = 0xFF
                    data[i] = bytes(d)
            if data and rng.random() < 0.7:
                # An event right in front of the player's look direction (or one further: a counter cell).
                i = small(0, len(data) - 1)
                d = bytearray(data[i])
                lk = pc[0x5C // 4]
                far = 2 if rng.random() < 0.4 else 1
                d[0x2E], d[7], d[0x10] = 0, rng.choice((1, 1, 0)), 0xFF
                d[2] = (pc[3] + far * dxs[lk]) % w if rng.random() < 0.5 else max(0, pc[3] + far * dxs[lk])
                d[3] = (pc[4] + far * dys[lk]) % h if rng.random() < 0.5 else max(0, pc[4] + far * dys[lk])
                d[4], d[5] = 1, 1
                if rng.random() < 0.25:
                    d[0:2] = struct.pack(">h", 0x7123)  # no chara carries it
                elif rng.random() < 0.5:
                    t = small(0, 63)
                    if t != player:
                        charas[t][0] = struct.unpack(">h", d[0:2])[0]
                        charas[t][0x48 // 4] = rng.choice((1, 0x101, 0x4C41, 0xC41, 0))
                        charas[t][3], charas[t][4] = d[2] + small(-1, 1), d[3] + small(-1, 1)
                data[i] = bytes(d)
                if far == 2 and rng.random() < 0.8:
                    recs = [(p_, f_ | 0x20) for p_, f_ in recs]
            for k in hood:
                after[k] = (charas[k][3] & 0xFF) | ((charas[k][4] & 0xFF) << 8)
        ops = []
        for oi in range(small(1, 16)):
            o = {"op": 8, "a": [0] * 6, "mca": rng.choice((NO_CHANGE, NO_CHANGE, small(0, 6)))}
            r = rng.random()
            k = player if rng.random() < 0.5 else small(0, 63)
            if hood and rng.random() < 0.5:
                k = rng.choice(hood) if rng.random() < 0.5 else player
                o["op"] = rng.choice((17, 17, 14, 20, 20, 22, 22, 16, 6, 7, 8))
                o["a"] = [k, small(0, 7), 0, 0, 0, 0]
                if o["op"] == 8:
                    o["a"] = [k, 0, charas[k][3], charas[k][4], small(-1, 1), small(-1, 1)]
            elif r < 0.25:
                o["op"] = 8
                ly = rng.choice((charas[k][2], charas[k][2], small(-1, 3)))
                o["a"] = [k, ly, rng.choice((charas[k][3], small(-1, w))), rng.choice((charas[k][4], small(-1, h))),
                          rng.choice((0, 0, -1, 1, small(-2, 2), small(-20, 20))), rng.choice((0, 0, -1, 1, small(-2, 2)))]
            elif r < 0.45:
                o["op"] = rng.choice((22, 22, 16, 17, 17, 20, 14, 6, 7))
                o["a"] = [k, small(0, 7), 0, 0, 0, 0]
            elif r < 0.55:
                o["op"] = 13
                o["a"] = [k, 0, 0, 0, 0, 0]
            elif r < 0.65:
                o["op"] = rng.choice((3, 36, 36))
                o["a"] = [rng.choice((charas[k][2], small(-1, 3))), small(-1, w), small(-1, h), 0, 0, 0]
            elif r < 0.75:
                o["op"] = rng.choice((9, 10, 11, 4))
                o["a"] = [k, rng.choice((1, 0x40, 0x100, 0x400, 0x800, 0xC40, 0x4C00, small(0, 0xFFFF))),
                          rng.choice((0, 1)), 0, 0, 0]
            elif r < 0.88:
                o["op"] = rng.choice((1, 2, 5, 12, 15, 18, 19, 21, 26, 29))
                o["a"] = [k, 0, 0, 0, 0, 0]
                if o["op"] == 5:
                    o["a"][0] = rng.choice(ids + [small(-2, 14), -1]) if ids else small(-2, 14)
            else:
                o["op"] = rng.choice((23, 24, 25, 27, 28, 30, 31, 32, 33, 34, 35))
                o["a"] = [rng.choice((small(0, 8), small(-40, 40), rng.getrandbits(32) - (1 << 31))),
                          small(-3, 5), 0, 0, 0, 0]
            ops.append(o)
        cases.append({"w": w, "h": h, "layers": layers, "recs": recs, "data": data, "charas": charas,
                      "player": player, "look": small(-2, 70), "after": after, "after_null": small(0, 0xFFFFF),
                      "trig": trig, "ops": ops})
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
        w(struct.pack("<2i", c["player"], c["look"]))
        w(struct.pack("<64i", *c["after"]))
        w(struct.pack("<i", c["after_null"]))
        w(struct.pack("<i", len(c["trig"])))
        for t in c["trig"]:
            w(struct.pack("<2i", *t))
        w(struct.pack("<i", len(c["ops"])))
        for o in c["ops"]:
            w(struct.pack("<8i", o["op"], *o["a"], o["mca"]))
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
    seed = int(sys.argv[4]) if len(sys.argv) > 4 else 72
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
        print("emu_chara: chara_cases failed (%d): %s" % (r.returncode, r.stderr.strip()[-400:]))
        return 1
    port = Reader(open(cout, "rb").read())
    st = {"calls": [], "op": None, "low": False, "oi": 0}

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

    def handle(p):
        return -1 if p == 0 else (p - CH) // 0xC8

    # Memory: map chips / attribute bytes / layer records, the two-level attribute table, event data.
    CHIPS = e.alloc(3 * MAXW * MAXW * 2)
    ATTRB = e.alloc(3 * MAXW * MAXW)
    LREC = e.alloc(3 * 0x28)
    RECS = e.alloc(32 * 0x2C)
    SLOT = e.alloc(2 * 256 * 8)
    TBL = e.alloc(2 * 8)
    DATA = e.alloc(8 * DATA_SZ)
    DPTR = e.alloc(8 * 8)
    for s in range(2):
        e.w64(TBL + 8 * s, SLOT + 256 * 8 * s)
        e.uc.mem_write(SLOT + 256 * 8 * s, b"".join(struct.pack("<Q", RECS + 0x2C * (16 * s + (i & 15)))
                                                     for i in range(256)))

    def h_sprintf(m):
        fmt = cstr_b(m.arg(1))
        regs = [e.uc.reg_read(r) for r in emu_core.ARGS[2:]]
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

    def h_after(m):
        k = handle(m.arg(1))
        log(2, (k,))
        return st["case"]["after_null"] if k < 0 else st["case"]["after"][k]
    hk("_ZN10FieldClass16GetAfterPositionEPi", h_after)

    def h_appear(m):
        d = m.arg(1)
        i = (d - DATA) // DATA_SZ
        v = (e.r8(d + 0x10) >> (st["oi"] & 7)) & 1
        log(3, (i, v))
        return v
    hk("_ZN10FieldClass16CheckEventAppearEPc", h_appear)

    def h_next(m):
        p = m.arg(1)
        log(4, (handle(p),))
        e.w32(p + 0x84, s32(e.r32(p + 0x84) + 1))
        return 0
    hk("_ZN10FieldClass19SetNextCharaCommandEPi", h_next)

    def h_state(m):
        p = m.arg(1)
        log(5, (handle(p), m.arg(2)))
        e.w32(p + 0x74, s32(m.arg(2)))
        return 0
    hk("_ZN10FieldClass13SetCharaStateEPii", h_state)

    def h_action(m):
        p = m.arg(1)
        log(6, (handle(p),))
        if st["op"]["mca"] != NO_CHANGE:
            e.w32(p + 0x44, st["op"]["mca"])
        return 0
    hk("_ZN10FieldClass15MoveCharaActionEPi", h_action)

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
        for reg, v in zip(emu_core.ARGS + (UC_ARM64_REG_X6,), regs):
            e.uc.reg_write(reg, v & 0xFFFFFFFFFFFFFFFF)
        e.uc.reg_write(UC_ARM64_REG_SP, emu_core.STACK - 0x1000)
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
        v.append(e.r32(F + 0xF2CC))
        v += list(struct.unpack("<64i", bytes(e.uc.mem_read(F + 0xF2D0, 0x100))))
        return tuple(v), ret, tuple(st["calls"])

    mism = 0
    per = {}
    n_snaps = 0
    hits = {"blocked_chara": 0, "blocked": 0, "pass": 0, "select_trig": 0, "active_trig": 0, "passive_trig": 0,
            "move_end_trig": 0, "turn": 0, "overflow": 0, "event_found": 0}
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
        e.w64(F + 0x9A68, CH + 0xC8 * c["player"])
        e.w32(F + 0x9D78, c["look"])
        e.w32(F + 0xF2CC, len(c["trig"]))
        e.uc.mem_write(F + 0xF2D0, bytes(0x100))
        for k, t in enumerate(c["trig"]):
            e.w32(F + 0xF2D0 + 8 * k, t[0])
            e.w32(F + 0xF2D4 + 8 * k, t[1])
        oi = -1
        for oi, o in enumerate(c["ops"]):
            st.update(op=o, oi=oi, calls=[], low=False)
            op, a = o["op"], o["a"]
            args = [(CH + 0xC8 * x) if kd == "k" else x for kd, x in zip(KINDS[op], a)]
            n0 = e.r32(F + 0xF2CC)
            try:
                raw = call(op, args)
            except RuntimeError:
                print("emu_chara: case %d op %d %s %r" % (ci, oi, NAMES[op], a))
                raise
            if op in RET_PTR:
                ret = handle(raw)
            elif op == 36:
                ret = -1 if raw == 0 else (raw - DATA) // DATA_SZ
                if ret >= 0:
                    hits["event_found"] += 1
            elif op in RET_BOOL:
                ret = s32(raw) & 1
            elif op in RET_INT:
                ret = s32(raw)
            else:
                ret = 0
            if op == 8:
                hits[("pass", "blocked", "blocked_chara")[ret] if ret in (0, 1, 2) else "pass"] += 1
            if e.r32(F + 0xF2CC) > n0:
                hits[{22: "select_trig", 17: "active_trig", 14: "passive_trig", 20: "passive_trig",
                      13: "move_end_trig"}.get(op, "pass")] += 1
            if any(cl[0] == 1 for cl in st["calls"]):
                hits["overflow"] += 1
            mine = snap(ret)
            theirs = read_snap(port)
            if op == 22 and mine[0][:64 * NWORDS] != tuple(v for cw in c["charas"] for v in cw):
                hits["turn"] += 1
            n_snaps += 1
            tt = per.setdefault(op, [0, 0])
            tt[0] += 1
            if mine != theirs:
                tt[1] += 1
                mism += 1
                if mism <= 6:
                    print("emu_chara: MISMATCH case %d op %d %s %r:" % (ci, oi, NAMES[op], a))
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
        print("emu_chara: %-30s %6d ops, %d mismatches" % (NAMES[op], per[op][0], per[op][1]))
    for k, v in hits.items():
        print("emu_chara: %s %d" % (k, v))
    for nm, (lo, hi) in RANGES.items():
        n = (hi - lo) // 4
        missing = [hex(x) for x in range(lo, hi, 4) if x not in seen]
        if os.environ.get("EMU_MISSING") and missing:
            print("emu_chara: missing", nm, " ".join(missing))
        print("emu_chara: coverage %-36s %d / %d instructions%s" % (nm, n - len(missing), n,
              (" (not run: %s)" % " ".join(missing[:12])) if missing else ""))
    print("emu_chara: %d cases, %d operations, %d mismatches" % (len(cases), n_snaps, mism))
    return 1 if mism else 0


if __name__ == "__main__":
    sys.exit(main())
