#!/usr/bin/env python3
"""emu_fieldefc.py -- Milestone 104: game/field_effect.cpp, game/field_load.cpp and fs::ParseMapInfo against
libjniproxy.so under unicorn.

Cases:
  1 image: the field effects, the background layer anime and the far backdrop on one shared address space: FieldClass
    and BattleClass at their place in GameClass, an arena (pools of 64 MtxEfcCtrl / 192 MtxAnmCtrl / 32 MtxObjCtrl, their
    managers, textures, scroll / layer records, field_constant, a zeroing _MALLOC heap) and the real btlefc_sp.dat /
    btlanm_sp.dat / feanm.dat. Each case is a list of byte patches and up to ~80 ops (InitEffect, every shipped EFFECT /
    EFFECT_STOP line through MoveScript, ticks of MoveEffect, the six AddEffect overloads, the actor helpers; the BG
    layer anime's and the far backdrop's load / move / draw). Compared after every op: the return value, MoveScript's
    wait words and the ordered log of outside calls; after the case: every byte of both regions.
  2 encount: every shipped ENCOUNT line + generated ones; LoadFormation on every formation of form.bin.
  3 SetMapChange and its eight callers.  4 LoadChipAttribute on every block of capk.dat.  5 LoadChipImage runs.
  6 map: LoadMapInfo + LoadEncountData on every shipped map against fs::ParseMapInfo (the live parser).
Coverage: every instruction of RANGES must run (DEAD lists the proven-dead ones). Accesses below 0x1000 fail the run.
Canary: fieldefc_cases --canary must mismatch in every kind that has one.

usage: emu_fieldefc.py <libjniproxy.so> <main.obb> <fieldefc_cases> [cases] [seed] [--canary]
"""
import os
import random
import struct
import subprocess
import sys
import tempfile

from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ, UC_HOOK_MEM_WRITE
from unicorn.arm64_const import (UC_ARM64_REG_S0, UC_ARM64_REG_S1, UC_ARM64_REG_S2, UC_ARM64_REG_S3,
                                 UC_ARM64_REG_SP)

import emu_core
import emu_mapchg
import obb as obbmod

G = emu_core.GAME
F = G + 0x350D0
B = G + 0x44D80
GEND = G + 0x4E000
BASE, ARENA, DATA = 0x60000000, 0x80000, 0x61000000
EFCP, ANMP, OBJP = BASE + 0x60000, BASE + 0x66000, BASE + 0x5200
EFC_MGR, ANM_MGR, OBJ_MGR, PAR_MGR = BASE + 0x9000, BASE + 0x9030, BASE + 0x9060, BASE + 0x9090
TEX, TM, REF, ITEM = BASE + 0x9400, BASE + 0x9800, BASE + 0x9840, BASE + 0x9A00
SCR, LREC, FCONST, GFX = BASE + 0xA000, BASE + 0xA400, BASE + 0xB000, BASE + 0xC000
HEAP, HEAP_END = BASE + 0x10000, BASE + 0x60000
LINE, RESULT = 0x20010000, F + 0xF428
ACT = [B + 0x1A8 + 0x840 * i for i in range(13)]
R = lambda a, b: (a, b)  # noqa: E731
RANGES = {
    "effects": R(0x3C75E8, 0x3C8AC0), "InitBtlAct": R(0x3835C0, 0x3836DC), "Alloc/FreeObjCtrl": R(0x398BC0, 0x398CB8),
    "ObjCtrlWorkDraw": R(0x398CCC, 0x398CF0), "ObjCtrlWorkExec": R(0x386B08, 0x386B1C),
    "MtxObjManager Exec/Draw": R(0x376D5C, 0x376DE0),
    "ToScreenX": R(0x3B5F94, 0x3B6000), "ToScreenY": R(0x3B6064, 0x3B60D4),
    "GetCharaAnimePositionX/Y": R(0x3B9428, 0x3B94B4), "MoveScript EFFECT": R(0x3D3668, 0x3D377C),
    "MoveScript EFFECT b": R(0x3D4FF4, 0x3D5080), "MoveScript EFFECT c": R(0x3D54BC, 0x3D553C),
    "MoveScript EFFECT d": R(0x3D57F0, 0x3D58A8),
    "BG layer anime": R(0x3C9CB0, 0x3CA2DC), "far": R(0x3C923C, 0x3C9CB0),
    "LoadResourceImage": R(0x3BC9AC, 0x3BCC58), "InitResourceInfo": R(0x3AEFBC, 0x3AF0F4),
    "LoadResource": R(0x3AF0F4, 0x3AF28C), "ReleaseResource": R(0x3B0708, 0x3B07D8),
    "ScriptEncount": R(0x3BCD6C, 0x3BD00C), "LoadFormation": R(0x3ABA3C, 0x3ABCD0),
    "InitDropData": R(0x39C920, 0x39C950), "InitAppearEnemy": R(0x382418, 0x382448),
    "SetMapChange": R(0x3AFDE4, 0x3AFF88), "SetMapChangeSelect(b) / FieldMapStart / Load": R(0x3AFD10, 0x3AFDD4),
    "FieldMapContinue": R(0x3AFF88, 0x3AFFCC), "SetMapChange wrappers": R(0x3B1994, 0x3B1A84),
    "LoadChipImage": R(0x3BB5E0, 0x3BB768), "LoadEncountData": R(0x3BB768, 0x3BB8D8),
    "LoadChipAttribute": R(0x3BB8E8, 0x3BBA68), "LoadMapInfo": R(0x3BB03C, 0x3BB5E0),
}
DEAD = {0x3C94B0: "LoadFar: [F+0xdb00] was tested and nothing in the loop clears it",
        0x3C9640: "MoveFar: the same", 0x3C97CC: "MoveFarAnime: the same",
        # An info's anchors are the BTLACT indices AddEffect stored (0..12: both searches end at 12).
        0x3C7B40: "MoveEffect: anchor > 12", 0x3C7B44: "", 0x3C86E0: "SetEffect: anchor > 12", 0x3C86E4: "",
        # SetEffect's "no object left" exit: it would release the NULL object (a write through NULL). GameClass::init
        # makes 32 objects (0x3d69d8), the anchors hold at most 13 and InitEffect returns them all.
        **{a: "SetEffect: an empty object pool" for a in range(0x3C884C, 0x3C8874, 4)},
        0x3CA2D8: "__stack_chk_fail", 0x3BCC54: "__stack_chk_fail", 0x3BB764: "__stack_chk_fail"}
OPS = {1: "_ZN10FieldClass10InitEffectEv", 2: "_ZN10FieldClass15InitEffectInfosEv",
       3: "_ZN10FieldClass13ReleaseEffectEv", 4: "_ZN10FieldClass10MoveEffectEv",
       5: "_ZN10FieldClass19UpdateEffectsActiveEv", 8: "_ZN10FieldClass9AddEffectEiiiii",
       9: "_ZN10FieldClass24GetEmptyEffectActorIndexEv", 10: "_ZN10FieldClass24GetEmptyEffectActorIndexEi",
       11: "_ZN10FieldClass14GetEffectActorEi", 12: "_ZN10FieldClass19GetEffectActorStateEP6BTLACT",
       13: "_ZN10FieldClass24GetEffectInfoOfObserveIDEi", 14: "_ZN10FieldClass14SetEffectActorEP6BTLACTii",
       17: "_ZN10FieldClass25GetEmptyEffectActorObjectEv",
       20: "_ZN10FieldClass16InitResourceInfoEv", 21: "_ZN10FieldClass12LoadResourceEv",
       22: "_ZN10FieldClass15ReleaseResourceEv", 23: "_ZN10FieldClass17LoadResourceImageEii",
       30: "_ZN10FieldClass16InitBGLayerAnimeEv", 31: "_ZN10FieldClass19ReleaseBGLayerAnimeEv",
       32: "_ZN10FieldClass16LoadBGLayerImageEii", 33: "_ZN10FieldClass15SetBGLayerAnimeEii",
       34: "_ZN10FieldClass16LoadBGLayerAnimeEii", 35: "_ZN10FieldClass16MoveBGLayerAnimeEv",
       40: "_ZN10FieldClass7InitFarEv", 41: "_ZN10FieldClass10ReleaseFarEv", 42: "_ZN10FieldClass12LoadFarImageEii",
       43: "_ZN10FieldClass11SetFarAnimeEii", 44: "_ZN10FieldClass7LoadFarEii", 45: "_ZN10FieldClass7MoveFarEv",
       46: "_ZN10FieldClass12MoveFarAnimeEv", 48: "_ZN10FieldClass11GetFarAnimeEi",
       49: "_ZN10FieldClass21GetFarAnimeLayerCountEv"}
GFXOPS = {6: "_ZN10FieldClass10DrawEffectEP13MtxGraphics3D", 36: "_ZN10FieldClass16DrawBGLayerAnimeEP13MtxGraphics3D",
          47: "_ZN10FieldClass7DrawFarEP13MtxGraphics3D"}
RET32 = {9, 10, 12, 23, 49}


def s32(v):
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v >> 31 else v


def s64(v):
    v &= 0xFFFFFFFFFFFFFFFF
    return v - (1 << 64) if v >> 63 else v


def maps(files):
    """(scenario, map id, blob) of every shipped map."""
    for s in range(16):
        h = files.get("mpkh%d.dat" % s)
        if h is None:
            continue
        sz1, sz2, sz3, ng = h[4:8]
        p = 8
        for g in range(ng):
            n = int.from_bytes(h[p:p + sz1], "big")
            p += sz1
            off = 0
            data = files.get("mpk%d_%d.dat" % (s, g), b"")
            for _ in range(n):
                mid = int.from_bytes(h[p:p + sz2], "big")
                p += sz2
                size = int.from_bytes(h[p:p + sz3], "big")
                p += sz3
                blob = data[off:off + size]
                off += size
                if len(blob) >= 8:
                    yield s, mid, blob


def lines(blob, want):
    q = int.from_bytes(blob[0:4], "big") + 4
    cnt = blob[q]
    q += 1
    for _ in range(cnt):
        nl = int.from_bytes(blob[q + 0x3F:q + 0x41], "big")
        q += 0x41
        for _l in range(nl):
            ln = blob[q]
            if ln and blob[q + 1] in want:
                yield bytes(blob[q + 1:q + 1 + ln])
            q += 1 + ln


def formations(form):
    """(scenario, id) of every entry of form.bin's offset tables."""
    out = []
    for c in range(struct.unpack_from("<I", form, 0)[0]):
        s = struct.unpack_from("<I", form, 4 + 4 * c)[0]
        lim, i = 1 << 30, 0
        while 2 * i < lim:
            o = struct.unpack_from(">H", form, s + 2 * i)[0]
            if o:
                lim = min(lim, o)
            out.append((c, i))
            i += 1
    return out


class Gen:
    def __init__(self, rng, shipped, efc_counts):
        self.r, self.shipped, self.efc_counts = rng, shipped, efc_counts

    def words(self, at, *v):
        return (at, struct.pack("<%di" % len(v), *[s32(x) for x in v]))

    def floats(self, at, *v):
        return (at, struct.pack("<%df" % len(v), *v))

    def base(self):
        """The field words every image case starts from."""
        r = self.r
        p = []
        wide = r.choice((640.0, 640.0, 853.0, 1024.5))
        p.append(self.floats(F + 0xC, wide, r.choice((384.0, 384.0, 480.0)), 1.0))
        p.append(self.words(F + 0xAF0, r.choice((0, 0, 1))))
        p.append((F + 0xDA78, bytes([r.choice((0, 0, 1, 2, 3))])))
        p.append(self.words(F + 0xDA88, r.randrange(-8, 9), r.randrange(-8, 9)))
        p.append(self.words(F + 0xDAA4, r.choice((0, r.getrandbits(32))), r.choice((0, r.getrandbits(32)))))
        p.append((F + 0xDBA8, struct.pack("<Q", SCR + 0x30)))
        sc = r.choice((1.0, 1.0, 1.3333, 0.75, 2.0))
        p.append(self.floats(F + 0xDBB8, sc, sc, sc))
        p.append(self.words(F + 0xDC18, r.choice((20, 40, 64, 128, 1)), r.choice((12, 40, 64, 128, 1))))
        p.append(self.words(F + 0xDC24, r.getrandbits(32)))
        p.append(self.words(F + 0xDC38, r.choice((0, 1, 4, 4))))
        p.append((F + 0xDC40, struct.pack("<Q", LREC)))
        p.append(self.floats(F + 0xFC14, wide / 2 if r.random() < 0.7 else 0.0, r.choice((192.0, 0.0, -33.7)), 0.0))
        for k in range(-1, 7):
            p.append(self.words(SCR + 0x30 + 0x30 * k, *[r.choice((0, r.randrange(-3000, 6000))) for _ in range(12)]))
        for k in range(8):
            p.append((LREC + 0x28 * k, bytes([1, 0, 0, r.choice((0, 1)), r.choice((0, 1))])))
        fc = bytearray(r.randrange(256) for _ in range(0x200))
        fc[0x98] = r.choice((1, 2, 4, 8, 0, 3, fc[0x98]))
        p.append((FCONST, bytes(fc)))
        for k in range(64):
            c = [0] * 50
            c[2] = r.choice((0, 0, 1, 2, 3, 5, -1))
            c[5] = r.choice((0, 0, r.randrange(0, 60)))
            c[13], c[14] = r.choice((0, r.randrange(-40, 40))), r.choice((0, r.randrange(-40, 40)))
            c[20] = k
            c[21], c[22] = r.randrange(-64, 4000), r.randrange(-64, 4000)
            p.append(self.words(F + 0xC68 + 0xC8 * k, *c))
        for k in range(4):  # the references' / items' words EffectPlay reads
            p.append(self.words(REF + 0x60 * k + 0x58, r.choice((0, 1, 2, 3, 5, 7, -1))))
            p.append((ITEM + 0x60 * k + 0x4E, struct.pack("<h", r.choice((-1, 0, 1, 3, 7)))))
        return p

    def pools(self):
        return [(0, (EFC_MGR, EFCP, 64, 0x168, 0), b""), (0, (ANM_MGR, ANMP, 192, 0xF0, 1), b""),
                (0, (OBJ_MGR, OBJP, 32, 0x1B8, 2), b"")]

    def effect_line(self):
        r = self.r
        if r.random() < 0.6 and self.shipped:
            return r.choice(self.shipped)
        t = r.choice((3, 4, 6, 7, r.randrange(len(self.efc_counts))))
        w = lambda: struct.pack(">h", r.choice((0, 1, 5, 20, r.randrange(-50, 700))))  # noqa: E731
        return bytes([0x25, t, r.randrange(max(1, self.efc_counts[t])) & 0xFF, r.choice((1, 1, 2, 3, 9)),
                      r.randrange(256), r.choice((0, 1, 255)), r.choice((0, 0, 1, 2, 1, 9))]) + w() + w() + \
            bytes([r.choice((0, 0, 1, 2, 1, 9))]) + w() + w() + \
            bytes([r.choice((0, 1, 2, 4, 8, 12, 12, 13, 14, 15, r.randrange(256)))])

    def effects(self, line=None):
        r = self.r
        ops = self.pools() + [(1, (), b"")]
        n = 1 if line else r.randrange(4, 30)
        for _ in range(n):
            if line:
                ops.append((7, (), line))
                for _t in range(r.choice((3, 12, 40))):
                    ops.append((4, (), b""))
                ops.append((7, (), bytes([0x26, line[3]])))
                ops.append((4, (), b""))
                break
            k = r.random()
            if k < 0.35:
                ops.append((7, (), self.effect_line()))
            elif k < 0.7:
                for _t in range(r.choice((1, 2, 5, 30))):
                    ops.append((4, (), b""))
            elif k < 0.75:
                ops.append((7, (), bytes([0x26, r.choice((1, 1, 2, 3, 9, 77))])))
            elif k < 0.8:
                ops.append((r.choice((5, 6, 9, 2, 3)), (), b""))
            elif k < 0.85:
                ops.append((8, (r.choice((4, 6, 7)), r.randrange(6), r.randrange(600), r.randrange(380), 5), b""))
            elif k < 0.88:
                ops.append((10, (r.choice((0, 3, 12, 13, 40, 5)),), b""))
            elif k < 0.9:
                ops.append((11, (r.choice((0, 5, 12, 13, -1)),), b""))
            elif k < 0.93:
                ops.append((12, (r.choice([0] + ACT),), b""))
            elif k < 0.96:
                ops.append((13, (r.choice((0, 1, 2, 3, 9)),), b""))
            else:
                ops.append((60, (F + 0xAF0, r.choice((0, 1))), b""))
        return {"kind": 1, "lang": r.randrange(6), "patch": self.base(), "fl": [0.0], "ops": ops, "what": "effect"}

    def full(self):
        """No free info / actors: 15 lasting effects, then ticks with both view modes."""
        ops = self.pools() + [(1, (), b"")]
        for i in range(15):
            ops.append((7, (), bytes([0x25, 4, i, 100 + i, 0, 1, 0, 0, i, 0, 0, 0, 0, i + 1, 0, 0, 12])))
            ops.append((9, (), b""))
        ops += [(4, (), b"")] * 3 + [(5, (), b""), (6, (), b""), (3, (), b""), (4, (), b"")]
        return {"kind": 1, "lang": 1, "patch": self.base(), "fl": [0.0], "ops": ops, "what": "effect"}

    def slots(self):
        """Every info ticking at once (the six effects the 13 anchors allow, copied into the other infos)."""
        ops = self.pools() + [(1, (), b"")]
        ops.append((7, (), bytes([0x25, 4, 1, 3, 0, 1, 0, 0, 9, 0, 9, 0, 0, 8, 0, 9, 12])))
        for i in range(1, 13):
            for w, v in ((0, 2), (1, i), (2, (0x3C, 0xC, 0x14)[i % 3]), (3, i), (4, i + 1), (5, 0), (6, 1), (7, i),
                         (8, 10 * i), (9, 20), (10, 30), (11, 5 * i)):
                ops.append((60, (F + 0x64 + 0x30 * i + 4 * w, v), b""))
        ops += [(4, (), b"")] * 2 + [(13, (i,), b"") for i in (3, 12, 99)]
        return {"kind": 1, "lang": 1, "patch": self.base(), "fl": [0.0], "ops": ops, "what": "effect"}

    def layer_objects(self):
        """An effect's layer holding an anchor object (op 61): the anchor's release leaves it to the effect."""
        out = []
        for t, i in ((7, 5), (7, 8), (7, 10), (4, 1)):
            for la, lb in ((0, 1), (1, 0), (1, 2), (2, 1)):
                ops = self.pools() + [(1, (), b"")]
                ops.append((7, (), bytes([0x25, t, i, 3, 0, 1, 0, 0, 9, 0, 9, 0, 0, 8, 0, 9, 12])))
                ops += [(4, (), b""), (61, (la, ACT[0]), b""), (61, (lb, ACT[1]), b"")]
                ops += [(15, (EFC_MGR, ACT[a] + 0x648), b"") for a in (0, 1)]
                ops += [(7, (), bytes([0x26, 3])), (4, (), b""), (4, (), b"")]
                out.append({"kind": 1, "lang": 1, "patch": self.base(), "fl": [0.0], "ops": ops, "what": "effect"})
        ops = self.pools() + [(1, (), b""), (7, (), bytes([0x25, 4, 1, 3, 0, 1, 0, 0, 9, 0, 9, 0, 0, 8, 0, 9, 12])),
                              (61, (-1, 0), b""), (15, (EFC_MGR, ACT[0] + 0x648), b"")]
        out.append({"kind": 1, "lang": 1, "patch": self.base(), "fl": [0.0], "ops": ops, "what": "effect"})
        return out

    def gone(self, a, b):
        """UpdateEffectsActive removing an info whose effect is gone: anchors a / b (past 12: none) that no effect
        uses, the info's effect pointer still set."""
        ops = self.pools() + [(1, (), b"")]
        ops.append((7, (), bytes([0x25, 4, 1, 3, 0, 1, 0, 0, 9, 0, 9, 0, 0, 8, 0, 9, 12])))
        ops += [(14, (ACT[i], 5, 6), b"") for i in (7, 8)]
        for w, v in ((0, 2), (1, 0), (2, 12), (5, a), (6, b)):
            ops.append((60, (F + 0x64 + 0x30 * 3 + 4 * w, v), b""))
        ops += [(5, (), b""), (60, (F + 0x64, 0), b""), (60, (F + 0x64 + 0x90, 0), b""), (4, (), b"")]
        return {"kind": 1, "lang": 1, "patch": self.base(), "fl": [0.0], "ops": ops, "what": "effect"}

    def synthmap(self, nl):
        """A small generated map (layers with attribute A, no layer at all: none ships)."""
        r = self.r
        w, h = r.randrange(1, 9), r.randrange(1, 9)
        s16 = lambda v: struct.pack(">h", v)  # noqa: E731
        ub = lambda k: bytes(r.randrange(256) for _ in range(k))  # noqa: E731
        bl = lambda: bytes([r.choice((0, 1))])  # noqa: E731
        b = ub(1) + bl() + s16(r.randrange(-5, 900)) + s16(w) + s16(h) + s16(r.randrange(-5, 900)) + ub(4) + ub(7)
        ls = [(r.randrange(2), r.randrange(2), r.randrange(2)) for _ in range(nl)]
        b += bytes([nl]) + b"".join(bytes(x) + ub(2) + bl() + bl() for x in ls)
        for on, attr_b, attr_a in ls:
            if on:
                b += ub(2 * w * h) + (ub(w * h) if attr_a else b"") + (ub(w * h) if attr_b else b"")
        b += ub(1) + s16(r.randrange(99)) + s16(r.randrange(99)) + ub(1) + ub(4) + bl() + ub(2) + bl() + ub(2)
        b += s16(r.randrange(-9, 9)) + s16(r.randrange(-9, 9)) + ub(1) + bl() + bl() + bl()
        k = r.randrange(5)
        b += bytes([k]) + ub(7 * k)
        return {"kind": 6, "scen": -1, "id": nl, "blob": struct.pack(">I", len(b)) + b + b"\0"}

    def infos(self):
        """Every info index and anchor record as the first free one (the state words set by hand)."""
        out = []
        for k in range(14):
            ops = self.pools() + [(1, (), b"")]
            for i in range(k):
                ops.append((60, (F + 0x64 + 0x30 * i, 1), b""))
            ops += [(9, (), b""), (7, (), bytes([0x25, 4, 1, 3, 0, 1, 1, 0, 9, 0, 9, 1, 0, 9, 0, 9, 12])), (9, (), b"")]
            out.append({"kind": 1, "lang": 1, "patch": self.base(), "fl": [0.0], "ops": ops, "what": "effect"})
            ops = self.pools() + [(1, (), b"")]
            for i in range(k):
                ops.append((60, (ACT[i], 1), b""))
            for i in range(0, 14):
                ops.append((10, (i,), b""))
            ops += [(9, (), b""), (7, (), bytes([0x25, 6, 0, 3, 0, 1, 1, 0, 9, 0, 9, 1, 0, 9, 0, 9, 12])), (9, (), b"")]
            # an anchor gap: the second free record far from the first
            ops += [(60, (ACT[0], 0), b""), (7, (), bytes([0x25, 6, 0, 4, 0, 1, 1, 0, 9, 0, 9, 0, 0, 9, 0, 9, 12]))]
            out.append({"kind": 1, "lang": 1, "patch": self.base(), "fl": [0.0], "ops": ops, "what": "effect"})
        return out

    def cards(self):
        """Type 7's language table: every entry in every language, ids outside it."""
        out = []
        for lang in range(6):
            ids = [5, 8, 9, 6, 7, 145, 10, 24, 28, 92, 127, 157, 0, 1, 130, 91, 98, 101, 108, 112, 113, 118, 150, 151]
            for i0 in range(0, len(ids), 6):
                ops = self.pools() + [(1, (), b"")]
                for i in ids[i0:i0 + 6]:
                    ops.append((7, (), bytes([0x25, 7, i, 3, 2, 255, 1, 1, 64, 0, 192, 1, 1, 64, 0, 192, 13])))
                    ops.append((4, (), b""))
                    ops.append((7, (), bytes([0x26, 3])))
                    ops.append((4, (), b""))
                out.append({"kind": 1, "lang": lang, "patch": self.base(), "fl": [0.0], "ops": ops, "what": "effect"})
        return out

    def actors(self):
        """The actor helpers without a caller: SetEffectActor, ReleaseEffectActor, the layer test, the object pool."""
        r = self.r
        out = []
        for t, i in ((4, 1), (6, 0), (4, 5), (3, 2), (7, 5), (1, 4)):
            ops = self.pools() + [(1, (), b""), (14, (ACT[5], 100, -50), b""), (12, (ACT[5],), b"")]
            ops.append((7, (), bytes([0x25, t, i, 3, 0, 1, 1, 0, 9, 0, 9, 1, 0, 9, 0, 9, 12])))
            ops += [(4, (), b"")] * 2
            for a in (0, 1, 5):
                ops.append((15, (EFC_MGR, ACT[a] + 0x648), b""))
            ops += [(16, (EFC_MGR, ACT[5]), b""), (16, (EFC_MGR, 0), b""), (16, (EFC_MGR, ACT[1]), b""),
                    (60, (F + 0x64, 0), b""), (4, (), b"")]
            ops += [(17, (), b"")] * r.choice((3, 40)) + [(18, (OBJP + 0x1B8 * k,), b"") for k in (30, 31, 0, 12, 12)]
            ops += [(6, (), b""), (60, (OBJP + 0x1B8 * 20 + 0x18, 0), b""), (4, (), b""), (6, (), b"")]
            out.append({"kind": 1, "lang": 1, "patch": self.base(), "fl": [0.0], "ops": ops, "what": "effect"})
        return out

    def views(self):
        r = self.r
        return [r.choice((0.0, 10.0, -5.0, 100.0, 383.0, 400.0, 640.0, r.uniform(-100, 700))) for _ in range(40)]

    def layers(self, bg):
        """The background layer anime (bg) or the far backdrop: load / move / draw."""
        r = self.r
        p = self.base()
        ops = [(20, (), b""), (21, (), b""), (30 if bg else 40, (), b"")]
        anime = r.randrange(5)
        if bg:
            p.append((F + 0xDB48, bytes([r.choice((1, 1, 1, 1, 0))])))
            p.append(self.words(F + 0xDB54, r.choice((0, 0, 3, -2)), r.choice((0, 0, 1, -4))))
            body = [34, 34, 35, 35, 35, 35, 36, 36, 33, 32, 23]
            if r.random() < 0.9:
                ops.append((34, (anime, r.randrange(3)), b""))
        else:
            p.append((F + 0xDAF8, bytes([r.choice((1, 1, 1, 0))])))
            body = [44, 45, 45, 45, 46, 47, 47, 42, 43, 48, 49, 50, 51, 61]
            if r.random() < 0.9:
                ops.append((44, (r.choice((2, 2, anime)), r.randrange(3)), b""))
        for _ in range(r.randrange(3, 40)):
            op = r.choice(body)
            if op == 61:
                ops.append((60, (SCR + 0x30 + r.choice((0, 4, 0x20, 0x24)), r.randrange(-4200, 4200)), b""))
            elif op in (34, 44, 32, 42):
                ops.append((op, (r.randrange(5), r.randrange(3)), b""))
            elif op in (33, 43):
                # (the BG block has one animator; the far one three)
                ops.append((op, (0 if op == 33 else r.randrange(3), r.randrange(5)), b""))
            elif op == 23:
                ops.append((23, (r.randrange(40), r.randrange(3)), b""))
            elif op == 48:
                ops.append((48, (r.randrange(3),), b""))
            elif op == 50:
                ops.append((50, (r.randrange(-3000, 3000), r.randrange(-3000, 3000), r.choice((1, 2, 4, 7))), b""))
            else:
                ops.append((op, (), b""))
        if r.random() < 0.3:
            ops.append((31 if bg else 41, (), b""))
            ops += [(op, (), b"") for op in ((35, 36, 31) if bg else (45, 47, 49, 41))]
        if r.random() < 0.3:
            ops += [(22, (), b""), (20, (), b""), (22, (), b"")]
        if bg:  # 17 images: the slot table fills up
            if r.random() < 0.1:
                ops += [(23, (100 + i, 0), b"") for i in range(18)]
        ops = [o for o in ops if o[0] != 43 or not bg]
        return {"kind": 1, "lang": 1, "patch": p, "fl": self.views(), "ops": ops, "what": "bg" if bg else "far"}

    def tiled(self, i):
        """DrawBGLayerAnime with the shipped anime and a plausible view (rows and columns drawn)."""
        r = self.r
        p = self.base()
        p.append((F + 0xDB48, b"\1"))
        ops = [(20, (), b""), (21, (), b""), (30, (), b""), (34, (3 + i % 2, 0), b"")] + [(35, (), b""), (36, (), b"")] * 4
        fl = []
        for k in range(30):  # UnProject (x3) x 2, UnProjectRatio (x4), Project (x2) x 2
            fl += [0.0, 30.0 * (k % 12), 0.0, 0.0, 30.0 * (k % 12) + 32, 0.0, 0.0, 1.0, 2.0, 1.0, -320.0, 0.0, 320.0,
                   0.0]
        return {"kind": 1, "lang": 1, "patch": p, "fl": fl, "ops": ops, "what": "bg"}

    def encount(self, line=None, form=None):
        r = self.r
        c = {"kind": 2, "mode": 0, "scen": r.randrange(16), "party": 5, "battle": r.choice((0, 1, 2, 0)),
             "var": [r.randrange(0, 60) for _ in range(16)]}
        if form is not None:
            c.update(mode=1, scen=form[0], line=struct.pack(">H", form[1]))
        elif line is not None:
            c["line"] = line
        else:
            b = bytes([0x50])
            for k in range(7):
                v = {0: r.randrange(0, 60), 3: r.choice((0, 1, 2, 3, 4, -1)), 4: 7, 5: r.choice((7, 3)),
                     6: r.randrange(4)}.get(k, r.randrange(100))
                var = r.random() < 0.3
                b += bytes([r.choice((1, 2, 255)) if var else 0]) + struct.pack(">h", r.randrange(16) if var else v)
            c["line"] = b
        return c

    def mapchange(self, op):
        r = self.r
        return {"kind": 3, "op": op, "main": r.choice((3, 4, 0)), "a": [r.randrange(-1, 3000) for _ in range(5)],
                "p": [r.randrange(0, 60) for _ in range(4)], "map": r.randrange(3000), "wipe": r.randrange(2)}

    def chipimage(self):
        r = self.r
        n = r.randrange(1, 12)
        return {"kind": 5, "init": [r.choice((-1, 0, 5)), 0, 0, r.choice((0, 1)), -1, 0, 0, 0],
                "ops": [(r.randrange(2), r.choice((-1, 0, 5, 12)), r.choice((0, 0, 1, 2)), r.randrange(2))
                        for _ in range(n)]}


def encode(c):
    if c["kind"] == 1:
        b = struct.pack("<iii", 1, c["lang"], len(c["patch"]))
        for at, d in c["patch"]:
            b += struct.pack("<QI", at, len(d)) + d
        b += struct.pack("<i", len(c["fl"])) + struct.pack("<%df" % len(c["fl"]), *c["fl"])
        b += struct.pack("<i", len(c["ops"]))
        for op, a, ln in c["ops"]:
            a = list(a) + [0] * (12 - len(a))
            b += struct.pack("<i12q", op, *a) + ln.ljust(24, b"\0")[:24]
        return b
    if c["kind"] == 2:
        return struct.pack("<iiiii16i", 2, c["mode"], c["scen"], c["party"], c["battle"], *c["var"]) + \
            c["line"].ljust(24, b"\0")
    if c["kind"] == 3:
        return struct.pack("<iii5i4iii", 3, c["op"], c["main"], *c["a"], *c["p"], c["map"], c["wipe"])
    if c["kind"] == 4:
        return struct.pack("<iii", 4, c["slot"], c["block"])
    if c["kind"] == 5:
        return struct.pack("<ii8i", 5, len(c["ops"]), *c["init"]) + b"".join(struct.pack("<4i", *o) for o in c["ops"])
    return struct.pack("<iI", 6, len(c["blob"])) + c["blob"]


def main():
    args = [a for a in sys.argv[1:] if a != "--canary"]
    canary = "--canary" in sys.argv
    so, obb_path, binary = args[:3]
    n = int(args[3]) if len(args) > 3 else 1500
    seed = int(args[4]) if len(args) > 4 else 104
    rng = random.Random(seed)
    o = obbmod.Obb(obb_path)
    files = {k: o.read(k) for k in o.files if k.startswith("mpk")}
    all_maps = list(maps(files))
    eff, enc = set(), set()
    for _s, _m, blob in all_maps:
        for ln in lines(blob, (0x25, 0x50)):
            (eff if ln[0] == 0x25 else enc).add(ln)
    eff, enc = sorted(eff), sorted(enc)
    raw = {k: o.read(k) for k in ("btlefc_sp.dat", "btlanm_sp.dat", "feanm.dat", "capk.dat", "form.bin")}
    # feefc.dat ships one empty block; a synthetic one (an empty block, btlefc_sp.dat's effect (4, 1), an empty block)
    # runs LoadResource's effect branch.
    be = raw["btlefc_sp.dat"]
    t4 = struct.unpack_from("<i", be, 4 + 16)[0]
    e1, e2 = struct.unpack_from("<2i", be, t4 + 4 + 4)
    ent = be[t4 + e1:t4 + e2]
    raw["feefc.dat"] = struct.pack("<5i", 3, 20, 20, 20 + len(ent), 0) + ent
    # No shipped formation has guests: a synthetic form.bin (scenarios 100 / 101) with every guest count.
    syn = random.Random(1040)
    subs = []
    for c in range(2):
        tab, body = [], b""
        for i in range(8):
            k, gs = syn.randrange(0, 11), (0, 1, 2, 5, 3, 1, 4, 2)[i]
            tab.append(16 + len(body) if i != 5 or c else 0)
            body += bytes([syn.randrange(2)]) + struct.pack(">h", syn.randrange(-3, 400)) + bytes([k])
            body += bytes(syn.randrange(256) for _ in range(7 * k)) + bytes([gs])
            body += b"".join(bytes([syn.randrange(5), syn.randrange(24)]) + struct.pack(">h", syn.randrange(-9, 99))
                             for _ in range(gs))
        subs.append(struct.pack(">8H", *tab) + body)
    raw["form2"] = struct.pack("<3I", 2, 12, 12 + len(subs[0])) + subs[0] + subs[1]
    block = bytearray(64)
    at = {}
    for k in ("btlefc_sp.dat", "btlanm_sp.dat", "feanm.dat", "feefc.dat", "capk.dat", "form.bin", "form2"):
        while len(block) & 15:
            block.append(0)
        at[k] = DATA + len(block)
        block += raw[k] + bytes(64)
    struct.pack_into("<4Q3I", block, 0, at["btlefc_sp.dat"], at["btlanm_sp.dat"], at["feanm.dat"], at["feefc.dat"],
                     at["capk.dat"] - DATA, at["form.bin"] - DATA, at["form2"] - DATA)
    ntypes = struct.unpack_from("<i", be, 0)[0]
    counts = [struct.unpack_from("<i", be, struct.unpack_from("<i", be, 4 + 4 * t)[0])[0] for t in range(ntypes)]

    g = Gen(rng, eff, counts)
    fast = n < 1000
    pick = lambda v, k: v if not fast else [v[i] for i in range(0, len(v), max(1, len(v) // k))]  # noqa: E731
    cases = [g.full(), g.slots(), g.slots()] + g.infos() + g.cards() + g.actors() + [g.tiled(i) for i in range(6)]
    cases += [g.effects(ln) for ln in pick(eff, 40)]
    cases += [g.encount(line=ln) for ln in enc] + [g.encount() for _ in range(60)]
    cases += [g.encount(form=f) for f in pick(formations(raw["form.bin"]), 150)]
    cases += [g.mapchange(op) for op in range(8) for _ in range(6)]
    nblocks = struct.unpack_from("<I", raw["capk.dat"], 0)[0]
    cases += [{"kind": 4, "slot": i & 1, "block": i} for i in pick(range(nblocks), 10)]
    cases += [g.chipimage() for _ in range(30)]
    cases += [{"kind": 6, "scen": s, "id": m, "blob": b} for s, m, b in pick(all_maps, 60)]
    cases += [g.gone(7, 8), g.gone(13, 8), g.gone(7, 20), g.gone(13, -1), g.gone(0, 13)] + g.layer_objects()
    cases += [g.synthmap(k % 5) for k in range(40)]
    cases += [g.encount(form=(100 + i % 2, i % 8)) for i in range(16)]
    cases.append({"kind": 1, "lang": 1, "patch": g.base(), "fl": [0.0], "what": "far",
                  "ops": [(20, (), b""), (21, (), b""), (20, (), b""), (22, (), b"")]})
    directed = len(cases)
    for i in range(n):
        cases.append(g.effects() if i % 3 == 0 else g.layers(i % 3 == 1))

    e = emu_core.Emu(so)
    S = e.syms
    e.uc.mem_map(BASE, ARENA)
    e.uc.mem_map(DATA, (len(block) + 0xFFFF) & ~0xFFFF)
    e.uc.mem_write(DATA, bytes(block))
    st = {"log": [], "hp": HEAP, "fl": [0.0], "fi": 0, "k": 1}
    low = []
    e.uc.hook_add(UC_HOOK_MEM_READ | UC_HOOK_MEM_WRITE, lambda uc, acc, ad, sz, v, _: low.append(ad), begin=0, end=0xFFF)
    cov = set()
    for lo, hi in RANGES.values():
        e.uc.hook_add(UC_HOOK_CODE, lambda uc, ad, s, _: cov.add(ad), begin=lo, end=hi - 4)

    def lg(*w):
        st["log"].append(tuple([s64(x) for x in w] + [0] * (6 - len(w))))
        return 0

    def malloc(m):
        k = s32(m.arg(0))
        size = 1 if k < 1 else k
        a = 0
        if st["k"] != 1:
            return e.alloc(size, bytes(size))
        if k >= 0 and st["hp"] + ((size + 15) & ~15) <= HEAP_END:
            a = st["hp"]
            st["hp"] += (size + 15) & ~15
            e.uc.mem_write(a, bytes(size))
        lg(1, k, a)
        return a
    a1 = lambda m, i: s32(m.arg(i))  # noqa: E731
    h = lambda name, fn: e.hook(S[name], fn)  # noqa: E731
    h("_Z7_MALLOCi", malloc)
    h("_Z5_FREEPv", lambda m: lg(2, m.arg(0)))
    for name in ("_Z17setMemoryListTypei", "_Z19resetMemoryListTypev", "_ZN3App17setMemoryListTypeEi",
                 "_ZN3App19resetMemoryListTypeEv", "_ZN9GameClass8_sprintfEPKcz", "_Z14GetFileManagerv",
                 "_ZN10MtxTexture20SetInterpolateFilterENS_18INTERPOLATE_FILTERES0_",
                 "_ZN9GameClass19SetDbgTextureFilterEP10MtxTexture", "_ZN13BufferControl4LoadEv",
                 "_ZN13BufferControl7ReleaseEv"):
        e.stub(name, 0)
    h("_ZN17MtxTextureManager17FreeReferenceWorkEP10MtxTexture", lambda m: lg(3, m.arg(0), m.arg(1)))
    h("_Z13GetEfcManagerv", lambda m: EFC_MGR)
    h("_Z13GetAnmManagerv", lambda m: ANM_MGR)
    h("_Z13GetObjManagerv", lambda m: OBJ_MGR)
    h("_Z18GetParticleManagerv", lambda m: PAR_MGR)
    h("_Z17GetTextureManagerv", lambda m: TM)
    h("_ZN17MtxTextureManager17InitReferenceWorkEii", lambda m: lg(16, a1(m, 1), a1(m, 2)))

    def gettex(m):
        if st["k"] != 1:
            st["tex"] = a1(m, 0)
            return TEX
        lg(4, a1(m, 0))
        return TEX + 0x80 * (a1(m, 0) & 7)
    h("_Z10GetTexturei", gettex)

    def rpbi(m):
        a, b, c = a1(m, 1), a1(m, 2), a1(m, 3)
        lg(5, a, b, c)
        r = ((a * 3 + b) & 0xFF) % 10
        return -1 if r >= 8 else r
    h("_ZN11BattleClass19ReadPackBufferImageEiii", rpbi)

    def item(m):
        i = a1(m, 1)
        lg(6, i)
        return ITEM + 0x60 * (i - 1) if 1 <= i <= 4 else 0
    h("_ZN9GameClass11GetItemDataEi", item)

    def wok(m):
        a, b = a1(m, 1), a1(m, 2)
        lg(7, a, b)
        return 1 if (a + b) & 3 else 0
    h("_ZN11BattleClass18IsWeaponAnimeSetOKEii", wok)

    def rwi(m):
        a, b = a1(m, 1), a1(m, 2)
        lg(8, a, b)
        r = (a + 2 * b) & 7
        return -1 if r == 7 else r
    h("_ZN11BattleClass15ReadWeaponImageEii", rwi)

    def refget(m):
        i = a1(m, 1)
        lg(9, i)
        return 0 if (i & 3) == 0 else REF + 0x60 * (i & 3)
    h("_ZN17MtxTextureManager16GetReferenceWorkEi", refget)

    def refalloc(m):
        i = a1(m, 1)
        lg(10, i)
        return REF if i & 4 else 0
    h("_ZN17MtxTextureManager18AllocReferenceWorkEi", refalloc)
    h("_ZN9GameClass14LoadCharaImageEiiib", lambda m: lg(11, a1(m, 1), a1(m, 2)))

    def snp(m):
        s = e.format_c(e.cstr(m.arg(2)), [m.arg(3), m.arg(4), m.arg(5)]).encode()
        e.uc.mem_write(m.arg(0), s + b"\0")
        return len(s)
    e.hook(0x388EB8, snp)
    e.hook(0x3BBDC4, lambda m: (e.uc.mem_write(m.arg(0), e.format_c(e.cstr(m.arg(2)), [m.arg(3), m.arg(4)]).encode() +
                                               b"\0"), 0)[1])

    def icp(m):
        s = e.cstr(m.arg(1))
        if s.startswith("feimg"):
            i, p = (int(x) for x in s[5:-4].split("_"))
            lg(22, i, p, a1(m, 2))
        else:
            lg(12, int(s[3:].split("_")[0]), a1(m, 2))
        return 1
    h("_ZN16PaletteCtrlClass23ReadResourceImageForICPEPKci", icp)
    h("_ZN10FieldClass19SetTriggerEffectEndEi", lambda m: lg(20, a1(m, 1)))

    def chara(m):
        i = a1(m, 1)
        lg(21, i)
        return F + 0xC68 + 0xC8 * (i & 63)
    h("_ZN10FieldClass17GetCharaOfEventIDEi", chara)
    uc = e.uc
    SR = [UC_ARM64_REG_S0, UC_ARM64_REG_S1, UC_ARM64_REG_S2, UC_ARM64_REG_S3]
    fs = lambda i: uc.reg_read(SR[i]) & 0xFFFFFFFF  # noqa: E731
    pk = lambda a, b: a | b << 32  # noqa: E731

    def nxt(k):
        for i in range(k):
            v = st["fl"][st["fi"] % len(st["fl"])]
            st["fi"] += 1
            uc.reg_write(SR[i], struct.unpack("<I", struct.pack("<f", v))[0])

    def gfx(tail, fn):
        e.hook(S["_ZN13MtxGraphics3D" + tail], fn)
    gfx("12SetDepthTestEb", lambda m: lg(30, m.arg(1) & 1))
    gfx("10PushMatrixEv", lambda m: lg(31))
    gfx("9PopMatrixEv", lambda m: lg(32))
    gfx("9TranslateEfff", lambda m: lg(33, fs(0), fs(1), fs(2)))
    gfx("5ScaleEffff", lambda m: lg(34, fs(0), fs(1), fs(2), fs(3)))

    def unp(kind, k):
        def f(m):
            lg(kind, *struct.unpack("<3I", uc.mem_read(m.arg(1), 12)))
            nxt(k)
            return 0
        return f
    gfx("9UnProjectER7vector3", unp(35, 3))
    gfx("14UnProjectRatioER7vector3", unp(36, 4))
    gfx("20GetDestinationHeightEv", lambda m: lg(37) or 384)

    def project(m):
        p = struct.unpack("<2I", uc.mem_read(m.arg(1), 8))
        q = struct.unpack("<4I", uc.mem_read(m.arg(2), 16))
        if (m.arg(3), m.arg(4), m.arg(5)) != (F + 0xF8CC, F + 0xF90C, F + 0xF94C):
            lg(99)
        lg(38, pk(*p), pk(*q[:2]), pk(*q[2:]))
        nxt(2)
        return 0
    gfx("7ProjectER7vector2R7vector4R8matrix44S5_S5_", project)
    gfx("8FillRectEiiii", lambda m: lg(41, a1(m, 1), a1(m, 2), a1(m, 3), a1(m, 4), e.r32(GFX + 0x4AC) & 0xFFFFFFFF))
    h("_ZN10MtxAnmCtrl4DrawER13MtxGraphics3D",
      lambda m: lg(39, m.arg(0), *struct.unpack("<2I", uc.mem_read(m.arg(0) + 0x48, 8)), e.r8(m.arg(0) + 0xB4)))
    h("_ZN10MtxObjCtrl4DrawER13MtxGraphics3D", lambda m: lg(40, m.arg(0)))
    # ENCOUNT / map change / loaders
    h("_ZN10FieldClass18GetReferenceBattleEiii", lambda m: (st["ref"].extend((a1(m, 1), a1(m, 2), a1(m, 3))), st["bt"])[1])
    h("_ZN13BufferControl3GetEv", lambda m: at[st["form"]])
    h("_ZN9GameClass9ModeCheckEi", lambda m: (st["ref"].extend((1, a1(m, 1), 0, 0)), int(st["main"] == a1(m, 1)))[1])
    h("_ZN9GameClass10ModeChangeEi", lambda m: st["ref"].extend((2, a1(m, 1), 0, 0)) or 0)
    h("_ZN9GameClass7SetWipeEiii", lambda m: st["ref"].extend((3, a1(m, 1), a1(m, 2), a1(m, 3))) or 0)

    def exists(m):
        i, p = (int(x) for x in e.cstr(m.arg(1))[2:-4].split("_"))
        st["ref"].extend((1, i, p, 0))
        return st["exists"]
    h("_ZN9GameClass11isFileExistEPKc", exists)

    def loadtex(m):
        i, p = (int(x) for x in e.cstr(m.arg(1))[2:-4].split("_"))
        st["ref"].extend((2, st["tex"] - 0x6C, i, p if st["exists"] else -1))
        return 1
    h("_ZN10MtxTexture22LoadTextureFromICPFileEPKcP14MtxFileManager", loadtex)
    # LoadMapInfo's loaders run as their own kinds: here only their arguments count.
    for name, key in (("_ZN10FieldClass13LoadChipImageEiii", "chip"), ("_ZN10FieldClass7LoadFarEii", "far"),
                      ("_ZN10FieldClass16LoadBGLayerAnimeEii", "bg")):
        e.hook_opt(S[name], lambda m, key=key: st["sub"].append((key, a1(m, 1), a1(m, 2), a1(m, 3))) or 0
                   if st["k"] == 6 else None)
    e.w32(e.r64(0x45CA60), 5)  # g_ActivePartyCount

    bad, per, stats = 0, {}, {"track": 0, "wait": 0, "playing": 0, "bgdraw": 0, "strip": 0, "removed": 0}
    for k, a in (("track", 0x3C7B20), ("wait", 0x3D5884), ("removed", 0x3C780C), ("bgdraw", 0x3CA260),
                 ("strip", 0x3C9BA4), ("playing", 0x3C7D04), ("localize", 0x3C8884), ("loop_x", 0x3B5FD4),
                 ("loop_y", 0x3B60A8), ("freed", 0x398C80), ("free_mid", 0x398C6C), ("far_wrap", 0x3C969C),
                 ("far_wrap_neg", 0x3C96A8), ("far_fill", 0x3C983C), ("slot_shared", 0x3BCA48), ("slots_full", 0x3BCB2C),
                 ("no_rolls", 0x3BCF28), ("no_gameover", 0x3BCF38), ("keep_bgm", 0x3BCF50), ("in_battle", 0x3BCF8C),
                 ("auto_off", 0x3ABB24), ("attr_a", 0x3BB348), ("attr_b", 0x3BB38C)):
        stats[k] = 0

        def hit(uc_, ad, s, _, k=k):
            stats[k] += 1
        uc.hook_add(UC_HOOK_CODE, hit, begin=a, end=a)

    def report(ci, what, a, b):
        nonlocal bad
        bad += 1
        if bad <= 10:
            print("emu_fieldefc: MISMATCH case %d %s\n   emu  %s\n   port %s" % (ci, what, a, b))

    def pool(a):
        mgr, base, cnt, stride, kind = a[:5]
        init = S[("_ZN10MtxEfcCtrl10InitializeEv", "_ZN10MtxAnmCtrl10InitializeEv",
                  "_ZN10MtxObjCtrl10InitializeEv")[kind]]
        uc.mem_write(mgr, bytes(0x18))
        for i in range(cnt):
            x = base + stride * i
            uc.mem_write(x, b"\0")
            uc.mem_write(x + 0x18, b"\1\1")
            e.call(init, x)
        for i in range(cnt):
            x = base + stride * i
            e.w64(x + 8, e.r64(mgr + 0x10))
            e.w64(x + 0x10, 0)
            e.w64(mgr + 0x10, x)
        e.w32(mgr + 0x18, cnt)
        e.w64(mgr + 0x20, base)

    def run_image(ci, c, buf):
        pos = 0
        uc.mem_write(F, bytes(GEND - F))
        uc.mem_write(BASE, bytes(ARENA))
        st["hp"], st["fl"], st["fi"] = HEAP, c["fl"], 0
        e.w32(G + 0xC, c["lang"])
        e.w64(G + 0x44C90, FCONST)
        e.w64(G + 0x4DEA8, at["btlefc_sp.dat"])
        e.w64(G + 0x4DEA0, at["btlanm_sp.dat"])
        e.w64(G + 0x4DE78, at["feanm.dat"])
        e.w64(G + 0x4DE80, at["feefc.dat"])
        own = (G + 0x44C90, G + 0x4DEA8, G + 0x4DEA0, G + 0x4DE78, G + 0x4DE80)
        for ad, d in c["patch"]:
            uc.mem_write(ad, d)
        for k, (op, a, ln) in enumerate(c["ops"]):
            st["log"] = []
            wait = [0x5A5A5A5A] * 6
            ret = 0
            a = list(a) + [0] * (8 - len(a))
            if op == 0:
                pool(a)
            elif op == 60:
                e.w32(a[0], a[1])
            elif op == 61:  # the first effect's layer a[0] (under its count) holds the anchor's object; -1: no layers
                x = e.r64(EFC_MGR)
                if a[0] < 0:
                    e.w32(x + 0x54, 0)
                elif a[0] < e.r32(x + 0x54):
                    e.w64(e.r64(x + 0x100) + 0x18 + 0x20 * a[0], e.r64(a[1] + 0x648))
            elif op == 7:
                uc.mem_write(LINE, ln.ljust(64, b"\0"))
                uc.mem_write(RESULT + 0x2C, struct.pack("<6i", *wait))
                e.call("_ZN10FieldClass10MoveScriptEPcPi", F, LINE, RESULT)
                wait = list(struct.unpack("<6i", uc.mem_read(RESULT + 0x2C, 24)))
                uc.mem_write(RESULT + 0x2C, bytes(24))
            elif op in GFXOPS:
                e.call(GFXOPS[op], F, GFX)
                uc.mem_write(GFX + 0x4AC, bytes(4))
            elif op == 15:
                ret = e.call("_ZN10FieldClass25IsEffectObjectActorActiveEP10MtxEfcCtrlP10MtxObjCtrl", F, e.r64(a[0]),
                             e.r64(a[1])) & 1
            elif op == 16:
                e.call("_ZN10FieldClass18ReleaseEffectActorEP10MtxEfcCtrlP6BTLACT", F, e.r64(a[0]), a[1])
            elif op == 18:
                e.call("_ZN11BattleClass11FreeObjCtrlER10MtxObjCtrl", B, a[0])
            elif op == 50:
                e.call("_ZN10FieldClass13DrawFarOfForeEP13MtxGraphics3DP10MtxAnmCtrliii", F, GFX, e.r64(F + 0xDB08), a[0],
                       a[1], a[2])
            elif op == 51:
                e.call("_ZN10FieldClass13DrawFarOfBackEP13MtxGraphics3DP10MtxAnmCtrl", F, GFX, e.r64(F + 0xDB00))
            else:
                ret = e.call(OPS[op], F, *a[:6])
                ret = s32(ret) if op in RET32 else s64(ret) if op in (8, 11, 13, 17, 48) else 0
            mr = struct.unpack_from("<q6ii", buf, pos)
            pos += 36
            ml = [struct.unpack_from("<6q", buf, pos + 48 * i) for i in range(mr[7])]
            pos += 48 * mr[7]
            emu = [ret] + [s32(x) for x in wait]
            if emu != list(mr[:7]):
                report(ci, "%s op %d (%d) result / wait" % (c["what"], k, op), emu, mr[:7])
            if st["log"] != ml:
                i = next((i for i, (x, y) in enumerate(zip(st["log"], ml)) if x != y), min(len(ml), len(st["log"])))
                report(ci, "%s op %d (%d) log (%d / %d, first diff %d)" % (c["what"], k, op, len(st["log"]), len(ml), i),
                       st["log"][i:i + 3], ml[i:i + 3])
            if low:
                report(ci, "%s op %d (%d) access below 0x1000: 0x%x" % (c["what"], k, op, low[0]), "", "")
                low.clear()
            if bad > 10 and not canary:
                return
        for ad in own:
            e.w64(ad, 0)
        for lo, size in ((F, GEND - F), (BASE, ARENA)):
            a, b = bytes(uc.mem_read(lo, size)), buf[pos:pos + size]
            pos += size
            if a != b:
                d = [i for i in range(0, size, 4) if a[i:i + 4] != b[i:i + 4]]
                base = G if lo == F else 0
                report(ci, "%s memory: %d words, at %s" % (c["what"], len(d), [hex(lo + i - base) for i in d[:8]]),
                       [a[i:i + 4].hex() for i in d[:8]], [b[i:i + 4].hex() for i in d[:8]])

    def run_encount(ci, c, buf):
        uc.mem_write(B + 0x6CE8, bytes(0x2300))
        for i in range(10):
            e.w32(B + 0x7DC4 + 4 * i, 0x11)
        uc.mem_write(B + 0x6E35, b"\1")
        uc.mem_write(B + 0x7E04, bytes([0xAA]) * 0x80)
        uc.mem_write(B + 0x8BB8, struct.pack("<Qii", 0, 0x77, 0))
        st["form"] = "form2" if c["scen"] >= 100 else "form.bin"
        e.w32(G + 0x19FE0, c["scen"] % 100)
        uc.mem_write(F + 0xE9AC, struct.pack("<16i", *c["var"]))
        uc.mem_write(F + 0xF46C, bytes(36))
        st["ref"], st["bt"] = [], c["battle"]
        uc.mem_write(LINE, c["line"].ljust(64, b"\0"))
        if c["mode"] == 0:
            e.call("_ZN10FieldClass13ScriptEncountEPc", F, LINE)
            if uc.mem_read(B + 0x7E04, 12) != bytes(12) or uc.mem_read(B + 0x7E2C, 0x54) != bytes(0x54):
                report(ci, "InitDropData", "", "")
        else:
            e.call("_ZN11BattleClass13LoadFormationEi", B, struct.unpack(">H", c["line"])[0])
        emu = list(struct.unpack("<10i", uc.mem_read(B + 0x7DC4, 40))) + [e.r32(B + 0x6CEC)] + \
            list(struct.unpack("<32i", uc.mem_read(B + 0x6CF0, 128))) + [int(uc.mem_read(B + 0x6E35, 1)[0] == 0)] + \
            [e.r32(B + 0x8BC0), e.r32(B + 0x8BC4)]
        guest = e.r64(B + 0x8BB8)
        emu += [int(guest != 0), 5 if guest else 0]
        for i in range(5 if guest else 0):
            p = e.r64(guest + 8 * i)
            m, w = e.r32(p), e.r32(p + 4)
            emu += [m, 0 if m == -1 else w]
        emu += list(struct.unpack("<9i", uc.mem_read(F + 0xF46C, 36))) + [len(st["ref"])] + st["ref"]
        mine = list(struct.unpack("<%di" % (len(buf) // 4), buf))
        if emu != mine:
            report(ci, "encount mode %d scen %d" % (c["mode"], c["scen"]), emu, mine)

    def run_map(ci, c, buf):
        blob = c["blob"]
        a = e.alloc(len(blob) + 16, blob + bytes(16))
        uc.mem_write(F + 0xDAF8, bytes(0x200))
        st["sub"] = []
        e.call("_ZN10FieldClass11LoadMapInfoEPci", F, a, 4)
        w = lambda off: e.r32(F + off)  # noqa: E731
        b = lambda off: e.r8(F + off)  # noqa: E731
        sub = {}
        for k in st["sub"]:
            sub.setdefault(k[0], []).append(k[1:])
        chip = {x[0]: x[1:] for x in sub.get("chip", [])}
        far, bg = sub.get("far", [(0, 0, 0)])[0], sub.get("bg")
        if (bg is not None) != bool(b(0xDB48)) or (bg and bg[0][:2] != (w(0xDB4C), w(0xDB50))):
            report(ci, "LoadBGLayerAnime's arguments", bg, "")
        nl = w(0xDC38)
        v = [b(0x5B2), w(0x5B4), w(0xDC18), w(0xDC1C), w(0xDC20), None, w(0xDC5C), w(0xAEC), w(0xAD8), w(0xAE0),
             w(0xADC), w(0xAE4), w(0xAD4), nl, w(0xDC48), w(0xDC4C), w(0xDC50), w(0xDC54), *chip[0], *chip[1],
             b(0xDAF8), far[0], far[1], b(0xDB48), w(0xDB4C), w(0xDB50), w(0xDB54), w(0xDB58), w(0xDC2C), b(0xDC30),
             b(0xDC31), b(0xDC32), w(0xAC0)]
        col = e.r32(F + 0xDC24)  # GetColor(r, g, b, a) of the big-endian {a?, r, g, b} word
        raw_c = int.from_bytes(blob[4 + 10:4 + 14], "big")
        v[5] = s32(raw_c)
        if col != s32(((raw_c & 0xFFFFFF) << 8) | raw_c >> 24):
            report(ci, "map colour", hex(col), hex(raw_c))
        if (w(0xDC28), bytes(uc.mem_read(F + 0xDC33, 4))) != (0, b"\0\0\0\1"):
            report(ci, "map flag words", w(0xDC28), "")
        emu = struct.pack("<i%di" % len(v), len(v), *v)
        recs = e.r64(F + 0xDC40)
        cells = v[2] * v[3]
        for j in range(nl):
            r = recs + 0x28 * j
            fl = [e.r8(r + k) for k in (0, 1, 2, 3, 4)] + [e.r32(r + 8), e.r32(r + 12)]
            emu += struct.pack("<7i", *fl)
            for on, ptr, size in ((fl[0], 0x10, 2), (fl[0] and fl[1], 0x18, 1), (fl[0] and fl[2], 0x20, 1)):
                cnt = cells if on else 0
                emu += struct.pack("<i", cnt) + (bytes(uc.mem_read(e.r64(r + ptr), cnt * size)) if cnt else b"")
        areas = e.r64(F + 0xAC8)
        emu += bytes(uc.mem_read(areas, 24 * v[-1])) if v[-1] else b""
        emu += struct.pack("<i", 1)
        if emu != buf:
            i = next((i for i in range(0, min(len(emu), len(buf)), 4) if emu[i:i + 4] != buf[i:i + 4]), 0)
            report(ci, "map %d of scenario %d (%d / %d bytes, first diff at word %d)" %
                   (c["id"], c["scen"], len(emu), len(buf), i // 4), emu[i:i + 24].hex(), buf[i:i + 24].hex())

    chunk = 60
    heap0 = e.heap
    with tempfile.TemporaryDirectory() as tmp:
        dp, cp, op_ = (os.path.join(tmp, x) for x in ("data.bin", "cases.bin", "out.bin"))
        open(dp, "wb").write(bytes(block))
        for c0 in range(0, len(cases), chunk):
            part = cases[c0:c0 + chunk]
            with open(cp, "wb") as f:
                f.write(struct.pack("<i", len(part)) + b"".join(encode(c) for c in part))
            subprocess.run([binary] + (["--canary"] if canary else []) + [dp, cp, op_], check=True)
            res = open(op_, "rb").read()
            pos = 0
            for i, c in enumerate(part):
                size = struct.unpack_from("<I", res, pos)[0]
                buf = res[pos + 4:pos + 4 + size]
                pos += 4 + size
                ci = c0 + i
                st["k"], e.heap = c["kind"], heap0
                low.clear()
                name = c.get("what") or {2: "encount", 3: "mapchange", 4: "chipattr", 5: "chipimage", 6: "map"}[c["kind"]]
                t = per.setdefault(name, [0, 0])
                t[0] += 1
                b0 = bad
                if c["kind"] == 1:
                    run_image(ci, c, buf)
                elif c["kind"] == 2:
                    run_encount(ci, c, buf)
                elif c["kind"] == 3:
                    st["ref"], st["main"] = [], c["main"]
                    uc.mem_write(F + 0xC68 + 8, struct.pack("<3i", *c["p"][:3]))
                    e.w32(F + 0xC68 + 0x18, c["p"][3])
                    e.w32(F + 0xDC10, c["map"])
                    e.w32(F + 0xC20, 0x55)
                    e.w32(F + 0xC2C, 0x55)
                    fn, a = {0: ("_ZN10FieldClass18SetMapChangeSelectEib", (c["a"][0], c["wipe"])),
                             1: ("_ZN10FieldClass13FieldMapStartEib", (c["a"][0], c["wipe"])),
                             2: ("_ZN10FieldClass18SetMapChangeSelectEiiiii", c["a"]),
                             3: ("_ZN10FieldClass16SetMapChangeLoadEiiiii", c["a"]),
                             4: ("_ZN10FieldClass20SetMapChangeContinueEiiiii", c["a"]),
                             5: ("_ZN10FieldClass18SetMapChangeReloadEi", c["a"][:1]),
                             6: ("_ZN10FieldClass12FieldMapLoadEv", ()),
                             7: ("_ZN10FieldClass16FieldMapContinueEv", ())}[c["op"]]
                    e.call(fn, F, *a)
                    emu = list(struct.unpack("<6i", uc.mem_read(F + 0xC50, 24))) + [e.r32(F + 0xC20), e.r32(F + 0xC2C)] + \
                        [len(st["ref"])] + st["ref"]
                    mine = list(struct.unpack("<%di" % (len(buf) // 4), buf))
                    if emu != mine:
                        report(ci, "mapchange op %d" % c["op"], emu, mine)
                elif c["kind"] == 4:
                    top, sec, recs = e.alloc(16), e.alloc(8 * 256), e.alloc(0x2C * 256)
                    for k in range(256):
                        e.w64(sec + 8 * k, recs + 0x2C * k)
                    for k in range(2):
                        e.w64(top + 8 * k, sec)
                    e.w64(F + 0xDAF0, top)
                    e.call("_ZN10FieldClass17LoadChipAttributeEPcii", F, at["capk.dat"], c["slot"], c["block"])
                    tail = list(struct.unpack("<4i", uc.mem_read(F + 0xDAD0 + 16 * c["slot"], 16)))
                    emu = struct.pack("<4i", *tail) + bytes(uc.mem_read(recs, 0x2C * max(tail[3], 0)))
                    if emu != buf:
                        report(ci, "chip block %d" % c["block"], emu[:64].hex(), buf[:64].hex())
                elif c["kind"] == 5:
                    uc.mem_write(F + 0xDAB0, struct.pack("<8i", *c["init"]))
                    p = 0
                    for op in c["ops"]:
                        st["ref"], st["exists"] = [], op[3]
                        e.call("_ZN10FieldClass13LoadChipImageEiii", F, *op[:3])
                        emu = list(struct.unpack("<8i", uc.mem_read(F + 0xDAB0, 32))) + [len(st["ref"])] + st["ref"]
                        cnt = struct.unpack_from("<i", buf, p + 32)[0]
                        mine = list(struct.unpack_from("<%di" % (9 + cnt), buf, p))
                        p += 4 * len(mine)
                        if emu != mine:
                            report(ci, "chip image %s" % (op,), emu, mine)
                else:
                    run_map(ci, c, buf)
                if low:
                    report(ci, "%s access below 0x1000: 0x%x" % (name, low[0]), "", "")
                if bad != b0:
                    t[1] += 1
                if bad > 10 and not canary:
                    break
            if bad > 10 and not canary:
                break
    for k in sorted(per):
        print("emu_fieldefc: %-10s %5d cases, %d mismatching" % (k, per[k][0], per[k][1]))
    miss = total = 0
    for name, (lo, hi) in RANGES.items():
        missed = [a for a in range(lo, hi, 4) if a not in cov and a not in DEAD]
        total += (hi - lo) // 4
        if missed:
            miss += 1
            if not canary:
                print("emu_fieldefc: coverage %-26s %d of %d missed: %s" % (name, len(missed), (hi - lo) // 4,
                                                                         [hex(a) for a in missed[:40]]))
    zero = [k for k, v in stats.items() if v == 0]
    if not canary:
        print("emu_fieldefc: paths " + " ".join("%s=%d" % kv for kv in stats.items()))
    print("emu_fieldefc: %d cases (%d directed, %d EFFECT / %d ENCOUNT lines, %d maps), %d instructions, %d mismatches, "
          "%d ranges not full, %d gates at 0" % (len(cases), directed, len(eff), len(enc), len(all_maps), total, bad, miss,
                                                  len(zero)))
    if canary:
        kinds = [k for k in per if per[k][1]]
        print("emu_fieldefc: canary %s (%s)" % ("caught" if bad else "NOT caught", ", ".join(kinds)))
        want = {"effect", "bg", "far", "encount", "mapchange", "map"}
        return 0 if want <= set(kinds) else 1
    return 1 if bad or miss or zero else 0


if __name__ == "__main__":
    sys.exit(main())
