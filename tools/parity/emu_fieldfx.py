#!/usr/bin/env python3
"""emu_fieldfx.py -- Milestone 103: game/field_fx.cpp against libjniproxy.so under unicorn.

Verified: FieldClass::InitShakeInfo / ScriptShake / MoveShake (the shake record F+0xda70), InitFadeInfo / SetFade /
MoveFade / DrawFade (the fade / flash block F+0x1c), MoveScript FADE / FLASH / SHAKE (0x2a..0x2c: the handlers and
their wait words), GameClass::GetColor, GetSceneEffectActive, SortIndexOfChara + GameClass::IndexSort + DrawMapAll
(the layer / chara / effect draw order), CallItemEvent.

Cases (one kind each):
  1 shake / fade: an initial shake record + fade block, then up to 40 ops (InitShakeInfo, a MoveScript line --
    FADE / FLASH / SHAKE, every shipped line of the three opcodes as directed cases --, MoveShake, InitFadeInfo,
    SetFade, MoveFade, DrawFade, GetSceneEffectActive); compared after each op: both blocks, the result's wait words,
    the ordered log (AddTrigger, Rand, GetCharaOfEventID, DrawWipe, SetColor, FillRect, the return value).
  4 sort: DrawMapAll on a generated map (4 layers, 64 charas, up to 24 effects, the chip attribute tables, the
    scroll records, field_constant): the log of SetDepthTest, MtxEfcCtrl::Draw, DrawChara, DrawMapChips and
    UnProjectRatio (its input vector; the answers come from the case).
  5 item: CallItemEvent: the system flag words and the log of CallCommonEvent / GetEventID / MoveEvent.
Coverage: every instruction of RANGES must run (DEAD lists the proven-dead ones). Reads below 0x1000 fail the run.
Canary: fieldfx_cases --canary (the triangle wave one pixel off; the layer split one higher) must mismatch.

usage: emu_fieldfx.py <libjniproxy.so> <fieldfx_cases> [cases] [seed] [--canary]
"""
import math
import os
import random
import struct
import subprocess
import sys
import tempfile

from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ
from unicorn.arm64_const import (UC_ARM64_REG_S0, UC_ARM64_REG_S1, UC_ARM64_REG_S2, UC_ARM64_REG_S3,
                                 UC_ARM64_REG_S4, UC_ARM64_REG_S5, UC_ARM64_REG_X8,
                                 UC_ARM64_REG_SP)

import emu_core
import emu_mapchg

G = emu_core.GAME
F = G + 0x350D0
GFX = 0x60000000
R = lambda a, b: (a, b)  # noqa: E731
RANGES = {
    "InitShakeInfo": R(0x3C58C8, 0x3C58EC), "ScriptShake": R(0x3C5940, 0x3C5A80), "MoveShake": R(0x3C5A80, 0x3C5E30),
    "InitFadeInfo": R(0x3C5E30, 0x3C5E44), "SetFade": R(0x3C5E44, 0x3C5E70), "MoveFade": R(0x3C5E70, 0x3C5F60),
    "DrawFade": R(0x3C5F60, 0x3C608C), "GetColor": R(0x3DC444, 0x3DC458),
    "MoveScript FADE/FLASH/SHAKE": R(0x3D3804, 0x3D38DC), "MoveScript wait tail": R(0x3D46D8, 0x3D46E0),
    "MoveScript wait store": R(0x3D4B90, 0x3D4B9C),
    "GetSceneEffectActive": R(0x3C0F64, 0x3C1018), "SortIndexOfChara": R(0x3BF95C, 0x3BFEBC),
    "DrawMapAll": R(0x3BEF08, 0x3BF080), "IndexSort": R(0x3EAEF8, 0x3EAFA4), "CallItemEvent": R(0x3D1D94, 0x3D1EF0),
    "SetEncountEffect(int)": R(0x3C1264, 0x3C12BC), "SetEncountEffect(int,int)": R(0x3C12BC, 0x3C1314),
    "MoveEncountEffect": R(0x3B5C5C, 0x3B5C70), "DrawEncountEffect(gfx)": R(0x3B5D10, 0x3B5D24),
    "DrawEncountEffect": R(0x3C13FC, 0x3C16EC), "MATH_ABSF": R(0x3806A0, 0x3806B0),
    "DrawWipe": R(0x3DC248, 0x3DC444), "setColor": R(0x3AD5B4, 0x3AD5CC), "fillRect": R(0x3AD5E0, 0x3AD5FC),
    "InitFog": R(0x3C3418, 0x3C3480), "Set3DFog": R(0x3BEDE4, 0x3BEF08), "Micro3DApp_sin": R(0x3AD088, 0x3AD0B4),
    "MATH_MIN": R(0x380664, 0x380670),
}
# Proven dead: 0x3c5a48 (ScriptShake's counter reset: mode = ldrb, never -1); 0x3bfeb8 / 0x3bf07c
# (__stack_chk_fail: the guard is read back from the same TLS slot); 0x3bf9b4..0x3bf9c4 (SortIndexOfChara's
# overlap test of its key buffer and the index array: the only caller, DrawMapAll @ 0x3bef54, passes its own frame's
# array, which lies above SortIndexOfChara's whole frame, so the first test at 0x3bf9b0 always branches).
DEAD = {0x3C5A48, 0x3BFEB8, 0x3BF07C, 0x3BF9B4, 0x3BF9B8, 0x3BF9BC, 0x3BF9C0, 0x3BF9C4, 0x3C16E8}
GATES = {"shake_end_const": 0x3C5E00, "shake_end_off": 0x3C5DCC, "shake_zero_len": 0x3C5BC8, "tri_far": 0x3C5BA0,
         "fade_in_end": 0x3C5EFC, "fade_out_end": 0x3C5ED8, "flash_end": 0x3C5F48, "wipe": 0x3C5FB0,
         "fill": 0x3C6018, "flash_fill": 0x3C6078, "sort_3d": 0x3BFBF8, "sort_cull": 0x3BFE3C,
         "sort_loopx": 0x3BFC6C, "sort_loopy": 0x3BFD4C, "sort_band7": 0x3BFAF0, "sort_band4": 0x3BFE48,
         "item_found": 0x3D1EA0, "item_none": 0x3D1E9C, "enc_hero2d": 0x3C151C, "enc_hero3d": 0x3C150C,
         "enc_white": 0x3C168C, "enc_efc": 0x3C1640, "wipe_top": 0x3DC2FC, "wipe_bottom": 0x3DC370}
CHARA_FAKE = 0x60010000
EFC = 0x60020000
SORT = 0x60030000  # layers / chips / attr / scroll / chip tables / fconst


def f2u(x):
    return struct.unpack("<I", struct.pack("<f", x))[0]


def s32(v):
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v >= 1 << 31 else v


def shipped_lines(obb):
    """Every 0x2a / 0x2b / 0x2c line of mpkh<s>.dat's maps (emu_mapchg's walk)."""
    out = []
    if not os.path.exists(obb):
        return out
    files = emu_mapchg.obb_files(obb)
    for s in range(16):
        h = files.get("mpkh%d.dat" % s)
        if h is None:
            continue
        sz1, sz2, sz3, ng = h[4], h[5], h[6], h[7]
        p = 8
        for g in range(ng):
            n = int.from_bytes(h[p:p + sz1], "big")
            p += sz1
            off = 0
            data = files.get("mpk%d_%d.dat" % (s, g), b"")
            for _ in range(n):
                p += sz2
                size = int.from_bytes(h[p:p + sz3], "big")
                p += sz3
                blob = data[off:off + size]
                off += size
                if len(blob) < 8:
                    continue
                q = int.from_bytes(blob[0:4], "big") + 4
                cnt = blob[q]
                q += 1
                for _e in range(cnt):
                    nl = int.from_bytes(blob[q + 0x3F:q + 0x41], "big")
                    q += 0x41
                    for _l in range(nl):
                        ln = blob[q]
                        line = blob[q + 1:q + 1 + ln]
                        q += 1 + ln
                        if line and line[0] in (0x2A, 0x2B, 0x2C):
                            out.append(bytes(line))
    return sorted(set(out))


def w16(v):
    return struct.pack(">h", ((v + 0x8000) & 0xFFFF) - 0x8000)


class Gen:
    def __init__(self, rng):
        self.r = rng

    def shake_line(self):
        r = self.r
        n = r.choice((0, 0, 1, 2, 4))
        line = bytes([0x2C, r.choice((0, 1, 2, 0, 1, 3, 9)), r.choice((0, 1, 2, 3, 0, 1, 2, 3, 4, 7))])
        line += w16(r.choice((0, 0, 10, 30, 1, 2, r.randrange(-5, 200))))
        line += bytes([r.choice((0, 2, 4, 8, 16, r.randrange(256)))])
        line += w16(r.choice((0, 1, 2, 4, 8, 16, 3, -4, r.randrange(-50, 300))))
        line += bytes([r.choice((0, 2, 4, 8, r.randrange(256)))])
        line += w16(r.choice((0, 1, 2, 4, 8, 6, -3, r.randrange(-50, 300))))
        line += bytes([r.choice((0, 0, 1, 2)), r.choice((0, 1, 2, 3, r.randrange(256))), n])
        line += bytes(r.choice((1, 2, 5, 7, 9, 200, r.randrange(256))) for _ in range(n))
        return line

    def fade_line(self):
        r = self.r
        return (bytes([0x2A, r.choice((0, 1, 2)), r.choice((0, 0, 1, 3)), r.randrange(256), r.randrange(256),
                       r.randrange(256), r.choice((255, 128, 0, r.randrange(256)))]) +
                w16(r.choice((0, 1, 10, 30, r.randrange(-5, 100)))) + bytes([r.choice((0, 1, 2))]))

    def flash_line(self):
        r = self.r
        return bytes([0x2B, r.randrange(256), r.randrange(256), r.randrange(256),
                      r.choice((0, 1, 3, 10, 127, 128, 255, r.randrange(256)))])

    def shakefade(self, lines=None):
        r = self.r
        shake = [-1] + [0] * 15
        if r.random() < 0.3:
            shake = [r.choice((-1, 0, 1, 2)), r.randrange(0, 5), r.randrange(4), r.choice((0, 2**31 - 2, r.randrange(100))),
                     r.randrange(0, 40), r.choice((0, 10, 30)), r.randrange(-9, 9), r.randrange(-9, 9),
                     r.randrange(0, 20), r.randrange(0, 20), r.choice((0, 4, 8, r.randrange(-3, 30))),
                     r.choice((0, 4, 8, r.randrange(-3, 30))), r.randrange(2), r.getrandbits(32), r.getrandbits(32),
                     r.getrandbits(32)]
        fade = [0] * 9
        if r.random() < 0.4:
            fade = [r.choice((0, 1, 2, 3)), r.choice((0, 1, 2, 3)), r.choice((0, 1, 2)), r.choice((0, 0, 1, 2)),
                    r.getrandbits(32), r.randrange(0, 40), r.choice((0, 10, 30, r.randrange(-3, 60))),
                    r.getrandbits(32), r.choice((0, 0, 1, 2, 5, -1, r.randrange(-3, 300)))]
        ids = []
        for i in range(16):
            ids.append((r.choice((1, 2, 5, 7, 9, 200, r.randrange(256))), r.choice((-999, r.randrange(64)))))
        words = [r.choice((0, 0, 1, 3)), r.choice((0, 8, 9, r.getrandbits(8))), r.randrange(-2, 30),
                 r.randrange(-2, 30), r.randrange(-2, 30), r.randrange(-2, 30), r.randrange(2)]
        rands = [r.getrandbits(32) for _ in range(160)]
        ops = []
        for line in (lines or []):
            ops.append((1, line))
            for _ in range(r.choice((1, 3, 12, 40))):
                ops.append((r.choice((2, 2, 2, 5, 5, 6, 7)), b""))
        if not lines:
            for _ in range(r.randrange(1, 40)):
                k = r.random()
                if k < 0.12:
                    ops.append((1, r.choice((self.shake_line, self.fade_line, self.flash_line))()))
                elif k < 0.5:
                    ops.append((2, b""))
                elif k < 0.75:
                    ops.append((5, b""))
                elif k < 0.85:
                    ops.append((6, b""))
                elif k < 0.9:
                    ops.append((7, b""))
                elif k < 0.95:
                    ops.append((4, struct.pack("<4i", r.choice((0, 1, 2)), r.choice((0, 0, 1, 2)), s32(r.getrandbits(32)),
                                               r.choice((0, 1, 5, 30, -1)))))
                else:
                    ops.append((r.choice((0, 3)), b""))
        return {"kind": 1, "shake": shake, "fade": fade, "fc69": r.choice((1, 2, 3, 4, 0xFF, 0, r.randrange(256))),
                "rands": rands, "ids": ids, "words": words, "ops": ops[:60]}

    def sort(self):
        r = self.r
        v = {"mode3d": r.choice((0, 0, 1, 1, 2)), "neff": r.choice((0, 0, 1, 3, 8, 24)),
             "fl0": r.choice((0, 0, 1, 2, 3)), "sx": r.randrange(-10, 10), "sy": r.randrange(-10, 10),
             "bits": [r.choice((0, 0xFFFFFFFF, r.getrandbits(32))) for _ in range(2)],
             "w": r.choice((1, 4, 8, 16, r.randrange(1, 17))), "h": r.choice((1, 4, 8, 16, r.randrange(1, 17))),
             "split": r.choice((-1, 0, 1, 2, 3, 0, 1)), "nl": r.choice((0, 1, 2, 3, 4, 4, 4)),
             "scale": [r.choice((1.0, 2.0, 0.5, r.uniform(0.2, 3))) for _ in range(2)],
             "fine": [r.choice((0.0, 0.5, -3.25, r.uniform(-40, 40))) for _ in range(2)], "g8": r.choice((0, 1, 1, 2))}
        if r.random() < 0.03:
            v["w"] = 0
        keys = [r.choice((0, 50, 200, r.randrange(-100, 1000))) for _ in range(v["neff"])]
        layers = []
        for j in range(4):
            layers.append([r.choice((0, 1, 1, 1)), r.choice((0, 1, 1)), r.choice((0, 0, 1)), r.choice((0, 0, 1)),
                           [r.choice((0, 1, 0x105, 0x1FF, r.randrange(0x200))) for _ in range(256)],
                           [r.choice((0, 0, 0, 5, 9, 10, r.randrange(19))) for _ in range(256)]])
        scroll = [[r.choice((0, 32, 320, r.randrange(-500, 1000))) for _ in range(12)] for _ in range(8)]
        recs = [r.choice((0, 0, 0x40, 0x80, 0x1000, 0x2000, 0x1080, r.getrandbits(16))) for _ in range(8)]
        cf = [[recs[r.randrange(8)] for _ in range(256)] for _ in range(2)]
        charas = []
        for k in range(64):
            c = [r.getrandbits(32) if r.random() < 0.1 else r.randrange(-50, 400) for _ in range(50)]
            c[0x48 // 4] = r.choice((0xC00, 0xC00, 0xC08, 0x400, 0x800, 0, r.getrandbits(16)))
            c[0x08 // 4] = r.choice((-1, 0, 0, 1, 2, 3, 4, 5, 6))
            mw, mh = max(1, v["w"]), max(1, v["h"])
            c[0x0C // 4] = r.choice((0, mw - 1, mw, -1, r.randrange(0, mw)))
            c[0x10 // 4] = r.choice((0, mh - 1, mh, -1, r.randrange(0, mh)))
            c[0x14 // 4] = r.choice((0, 0, 8, 16, -5, r.randrange(-40, 60)))
            c[0x28 // 4] = r.randrange(0, 100)
            c[0x50 // 4] = r.randrange(64)
            charas.append(c)
        fconst = [r.randrange(256) for _ in range(512)]
        ratios = [r.choice((0.0, 0.25, 0.5, 1.0, 0.999, -0.1, 1.1, float("nan"), r.uniform(-0.2, 1.2)))
                  for _ in range(64)]
        return {"kind": 4, "v": v, "keys": keys, "layers": layers, "scroll": scroll, "cf": cf, "recs": recs,
                "charas": charas, "fconst": fconst, "ratios": ratios}

    def item(self):
        r = self.r
        fc = [r.randrange(256) for _ in range(0x40)]
        fc[0x23] = r.randrange(128)
        fc[0x25] = r.randrange(80)
        fc[0x0C] = r.choice((0, 1, 2, r.randrange(256)))
        common, mp = r.randrange(0, 30), r.randrange(0, 30)
        tid = ((fc[0x0C] - 256 if fc[0x0C] >= 128 else fc[0x0C]) << 8 | fc[0x0D]) | fc[0x18]
        ids = [r.choice((r.randrange(0, 600), tid)) if r.random() < 0.1 else r.randrange(0, 600)
               for _ in range(common + mp)]
        if ids and r.random() < 0.5:
            ids[r.randrange(len(ids))] = s32(tid)
        return {"kind": 5, "flags": [r.getrandbits(32) for _ in range(16)], "fc": fc, "item": r.randrange(0, 40),
                "common": common, "map": mp, "ids": ids}


def gen_encount(r):
    flo = lambda: r.choice((640.0, 384.0, 320.0, 1.0, 2.0, 0.5, r.uniform(-10, 900)))  # noqa: E731
    c = {"kind": 6, "blk": [r.randrange(8), r.randrange(0, 40), r.choice((22, 45, r.randrange(-3, 60))),
                            r.choice((0, 0, 3, r.randrange(-5, 30))), r.choice((8, 15, 2, 10, r.getrandbits(8))), 0],
         "w": flo(), "h": flo(), "s14": r.choice((1.0, 2.0, 0.5, r.uniform(0.1, 4))), "m3d": r.choice((0, 0, 1, 2)),
         "pflags": r.choice((0xC00, 0xC08, 0x400, 0, r.getrandbits(16))), "scale": [flo() for _ in range(3)],
         "save": [flo() for _ in range(3)], "mtx": [r.uniform(-5, 5) for _ in range(16)],
         "fine": [flo() for _ in range(3)], "efc": r.choice((0, 1)), "player": r.randrange(64),
         "cmtx": [r.uniform(-5, 5) for _ in range(16)], "ops": []}
    for _ in range(r.randrange(1, 12)):
        k = r.random()
        if k < 0.2:
            c["ops"].append((0, r.randrange(8), r.choice((0, 1)), 0, 0))
        elif k < 0.5:
            c["ops"].append((1, 0, 0, 0, 0))
        elif k < 0.8:
            c["ops"].append((2, 0, 0, 0, 0))
        else:
            c["ops"].append((3, r.randrange(-2, 60), r.choice((22, 45, 0, r.randrange(-3, 60))),
                             r.choice((8, 15, 2, 10, 0, r.getrandbits(8))), r.choice((0, 3, r.randrange(-5, 50)))))
    return c


def gen_wipe(r):
    ops = []
    for _ in range(r.randrange(1, 20)):
        ln = r.choice((10, 30, 45, 1, 0, -3, r.randrange(-5, 100)))
        ops.append((r.choice((0, 0, 0, 1, 2, 3)), r.choice((0, ln, ln // 2 if ln else 0, r.randrange(-5, 100))), ln,
                    r.choice((0, 1))))
    return {"kind": 7, "ops": ops}


def gen_fog(r, angle=None):
    fc = [r.randrange(256) for _ in range(0x100)]
    fc[0x9E] = angle if angle is not None else r.choice((1, 7, 30, 45, 60, 90, 255, r.randrange(1, 256)))
    return {"kind": 8, "fc": fc, "start": r.choice((386.0, 0.0, 100.5, r.uniform(-500, 2000))),
            "h": r.choice((384.0, 768.0, 0.0, 1.0, r.uniform(-10, 2000))),
            "obl": r.choice((0, 1, 45, 60, 300, -5, r.randrange(-100, 5000))), "color": r.getrandbits(32),
            "w": [r.getrandbits(32) for _ in range(11)], "init": r.choice((0, 1))}


def pack(c):
    w = [c["kind"]]
    if c["kind"] == 1:
        w += c["shake"] + c["fade"] + [c["fc69"], len(c["rands"])] + c["rands"]
        for a, b in c["ids"]:
            w += [a, b]
        w += c["words"] + [len(c["ops"])]
        for op, a in c["ops"]:
            w += [op] + list(struct.unpack("<16i", a.ljust(64, b"\0")[:64]))
    elif c["kind"] == 4:
        v = c["v"]
        w += [v["mode3d"], v["neff"], v["fl0"], v["sx"], v["sy"], v["bits"][0], v["bits"][1], v["w"], v["h"],
              v["split"], v["nl"], f2u(v["scale"][0]), f2u(v["scale"][1]), f2u(v["fine"][0]), f2u(v["fine"][1]), v["g8"]]
        w += c["keys"]
        for L in c["layers"]:
            w += L[:4] + L[4] + L[5]
        for s in c["scroll"]:
            w += s
        for row in c["cf"]:
            w += row
        w += list(c["effect"]) + [0] * (32 - len(c["effect"]))
        for ch in c["charas"]:
            w += ch
        w += c["fconst"] + [len(c["ratios"])] + [f2u(x) for x in c["ratios"]]
    elif c["kind"] == 8:
        w += c["fc"] + [f2u(c["start"]), f2u(c["h"]), c["obl"], c["color"]] + c["w"] + [c["init"]]
    elif c["kind"] == 7:
        w += [len(c["ops"])]
        for op in c["ops"]:
            w += list(op)
    elif c["kind"] == 6:
        w += c["blk"] + [f2u(c["w"]), f2u(c["h"]), f2u(c["s14"]), c["m3d"], c["pflags"]]
        w += [f2u(x) for x in c["scale"] + c["save"] + c["mtx"] + c["fine"]] + [c["efc"], c["player"]]
        w += [f2u(x) for x in c["cmtx"]] + [len(c["ops"])]
        for op in c["ops"]:
            w += list(op)
    else:
        w += c["flags"] + c["fc"] + [c["item"], c["common"], c["map"], len(c["ids"])] + c["ids"]
    return struct.pack("<%di" % len(w), *[s32(x) for x in w])


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    canary = "--canary" in sys.argv
    so, cases_bin = args[0], args[1]
    n = int(args[2]) if len(args) > 2 else 3000
    seed = int(args[3]) if len(args) > 3 else 103
    here = os.path.dirname(os.path.abspath(__file__))
    obb = os.path.join(here, "..", "..", "orig", "android", "assets", "main.obb")
    e = emu_core.Emu(so)
    e.uc.mem_map(0x60000000, 0x100000)
    eff_tab = struct.unpack("<Q", e.uc.mem_read(0x45CAF8, 8))[0]  # s_AttributeEffectToFlags
    effect = struct.unpack("<19I", e.uc.mem_read(eff_tab, 76))
    rng = random.Random(seed)
    gen = Gen(rng)
    real = shipped_lines(obb)
    cases = []
    # directed: every shipped FADE / FLASH / SHAKE line, followed by ticks
    for i in range(0, len(real), 3):
        cases.append(gen.shakefade(real[i:i + 3]))
    n_real = len(real)
    # directed: the rare paths (the shake reaching its length, fades running out, the 3D sort with culling)
    drng = random.Random(103103)
    dgen = Gen(drng)
    for k in range(60):
        c = dgen.shakefade()
        c["ops"] = [(1, bytes([0x2C, k % 3, k % 4]) + w16(3 + k % 5) + bytes([8]) + w16(8) + bytes([4]) + w16(6) +
                     bytes([k % 2, 3, 0]))] + [(2, b"")] * 12 + [(1, bytes([0x2A, k % 2, 0, 1, 2, 3, 255]) + w16(4) +
                                                                     bytes([1]))] + [(5, b""), (6, b"")] * 8
        cases.append(c)
    for k in range(40):
        c = dgen.sort()
        c["v"]["mode3d"] = 1
        cases.append(c)
    for k in range(24):  # directed: every type through a whole transition, 2D and 3D, with the hero shown
        c = gen_encount(drng)
        c["m3d"], c["pflags"], c["blk"] = k % 2, 0xC00, [0, 0, 0, 0, 0, 0]
        c["ops"] = [(0, k % 4, k % 2, 0, 0)] + [(1, 0, 0, 0, 0), (2, 0, 0, 0, 0)] * 46
        cases.append(c)
    for a in range(1, 256):  # directed: every fog angle byte (fc[0x9e]; 0 divides by zero in the original too)
        cases.append(gen_fog(drng, a))
    for _ in range(n):
        k = rng.random()
        cases.append(gen.shakefade() if k < 0.5 else gen.sort() if k < 0.75 else gen.item() if k < 0.82
                     else gen_encount(rng) if k < 0.92 else gen_wipe(rng) if k < 0.97 else gen_fog(rng))
    for c in cases:
        if c["kind"] == 4:
            c["effect"] = effect

    with tempfile.TemporaryDirectory() as td:
        cin, cout = os.path.join(td, "in.bin"), os.path.join(td, "out.bin")
        with open(cin, "wb") as f:
            f.write(struct.pack("<i", len(cases)))
            for c in cases:
                f.write(pack(c))
        r = subprocess.run([cases_bin] + (["--canary"] if canary else []) + [cin, cout], capture_output=True, text=True)
        if r.returncode:
            print("emu_fieldfx: fieldfx_cases failed (%d): %s" % (r.returncode, r.stderr.strip()[-300:]))
            return 1
        port = struct.unpack("<%di" % (os.path.getsize(cout) // 4), open(cout, "rb").read())

    low = []
    e.uc.hook_add(UC_HOOK_MEM_READ, lambda uc, acc, ad, sz, v, _: low.append(ad), begin=0, end=0xFFF)
    cov = set()
    for lo, hi in RANGES.values():
        e.uc.hook_add(UC_HOOK_CODE, lambda uc, ad, s, _: cov.add(ad), begin=lo, end=hi - 4)
    hits = {k: 0 for k in GATES}
    for key, addr in GATES.items():
        e.uc.hook_add(UC_HOOK_CODE, lambda uc, ad, s, k: hits.__setitem__(k, hits[k] + 1), key, begin=addr, end=addr)
    st = {"wipe": False, "log": [], "rands": [], "ri": 0, "ids": [], "words": [0] * 7, "ratios": [], "rr": 0, "ids5": [],
          "common": 0, "map": 0}

    def L(*w):
        w = [s32(x) for x in w] + [0] * (6 - len(w))
        st["log"].append(tuple(w))

    def rand(m):
        nn = s32(m.arg(1))
        L(2, nn)
        raw = st["rands"][st["ri"]] if st["ri"] < len(st["rands"]) else 0
        st["ri"] += 1
        return (raw % nn) if nn > 0 else 0

    def chara_of(m):
        i = s32(m.arg(1))
        L(7, i)
        for a, b in st["ids"]:
            if a == i and b != -999:
                e.w32(CHARA_FAKE + 0x50, b)
                return CHARA_FAKE
        return 0

    def ret_ratio(m):
        v = struct.unpack("<3i", e.uc.mem_read(m.arg(1), 12))
        L(10, *v)
        x = st["ratios"][st["rr"]] if st["rr"] < len(st["ratios"]) else 0.0
        st["rr"] += 1
        for reg, val in zip((UC_ARM64_REG_S0, UC_ARM64_REG_S1, UC_ARM64_REG_S2, UC_ARM64_REG_S3), (0.0, 0.0, x, 1.0)):
            e.uc.reg_write(reg, f2u(val))
        return 0

    def efc_draw(m):
        a = m.arg(0)
        L(12, (a - EFC) // 0x200)
        return 0

    def get_event_id(m):
        i = s32(m.arg(1))
        L(21, i)
        return (st["ids5"][i] if 0 <= i < len(st["ids5"]) else -1) & 0xFFFFFFFF

    S = e.syms
    e.hook(S["_ZN10FieldClass10AddTriggerEii"], lambda m: L(1, m.arg(1), m.arg(2)))
    e.hook(S["_ZN9GameClass4RandEi"], rand)
    e.hook(S["_ZN10FieldClass17GetCharaOfEventIDEi"], chara_of)
    e.hook_opt(S["_ZN9GameClass8DrawWipeEP13MtxGraphics3Diiib"],
               lambda m: None if st["wipe"] else L(3, m.arg(2), m.arg(3), m.arg(4), m.arg(5) & 1) or 0)
    e.hook(S["_ZN9GameClass8SetColorEP13MtxGraphics3Di"], lambda m: L(4, m.arg(2)))
    e.hook(S["_ZN9GameClass8FillRectEiiii"], lambda m: L(5, m.arg(1), m.arg(2), m.arg(3), m.arg(4)))
    e.hook(S["_ZN10FieldClass16IsSentenceActiveEv"], lambda m: st["words"][6])
    e.hook(S["_ZN13MtxGraphics3D14UnProjectRatioER7vector3"], ret_ratio)
    e.hook(S["_ZN13MtxGraphics3D12SetDepthTestEb"], lambda m: L(11, m.arg(1) & 1))
    e.hook(S["_ZN10MtxEfcCtrl4DrawER13MtxGraphics3DP8matrix44"], efc_draw)
    e.hook(S["_ZN10FieldClass9DrawCharaEP13MtxGraphics3DPiP8matrix44"], lambda m: L(13, (m.arg(2) - F - 0xC68) // 0xC8))
    e.hook(S["_ZN10FieldClass12DrawMapChipsEP13MtxGraphics3Diii"], lambda m: L(14, m.arg(2), m.arg(3), m.arg(4)))
    e.hook(S["_ZN10FieldClass15CallCommonEventEi"], lambda m: L(20, m.arg(1)))
    e.hook(S["_ZN10FieldClass19GetCommonEventCountEv"], lambda m: st["common"])
    e.hook(S["_ZN10FieldClass10GetEventIDEi"], get_event_id)
    e.hook(S["_ZN10FieldClass9MoveEventEib"], lambda m: L(22, m.arg(1), m.arg(2) & 1))
    st["enc"] = False

    def h_opt(name, fn):
        e.hook_opt(S[name], lambda m: fn(m) if st["enc"] else None)
    h_opt("_ZN10FieldClass8DrawFadeEP13MtxGraphics3DPi", lambda m: (L(39), 0)[1])
    e.hook(S["_ZN10FieldClass12DrawMapFieldEP13MtxGraphics3Df"],
           lambda m: L(30, e.uc.reg_read(UC_ARM64_REG_S0) & 0xFFFFFFFF))
    e.hook(S["_ZN13MtxGraphics3D10PushMatrixEv"], lambda m: L(31))
    e.hook(S["_ZN13MtxGraphics3D9PopMatrixEv"], lambda m: L(32))
    e.hook(S["_ZN10FieldClass9Set3DModeEP13MtxGraphics3D"], lambda m: L(33))
    e.hook(S["_ZN13MtxGraphics3D13SetMatrixModeEi"], lambda m: L(34, m.arg(1)))
    e.hook(S["_ZN13MtxGraphics3D12LoadIdentiryEv"], lambda m: L(35))

    def ortho(m):
        f = [e.uc.reg_read(r) & 0xFFFFFFFF for r in (UC_ARM64_REG_S0, UC_ARM64_REG_S1, UC_ARM64_REG_S2,
                                                     UC_ARM64_REG_S3, UC_ARM64_REG_S4, UC_ARM64_REG_S5)]
        L(36, *f[:5])
        L(36, f[5])
        return 0
    e.hook(S["_ZN13MtxGraphics3D5OrthoEffffff"], ortho)

    def calc_t(m):
        L(37)
        e.uc.mem_write(e.uc.reg_read(UC_ARM64_REG_X8), struct.pack("<16f", *st["cmtx"]))
        return 0
    e.hook(S["_ZN13MtxGraphics3D19CalcTransposeMatrixEv"], calc_t)
    e.hook(S["_ZN13MtxGraphics3D5ScaleEffff"],
           lambda m: L(38, *[e.uc.reg_read(r) & 0xFFFFFFFF for r in (UC_ARM64_REG_S0, UC_ARM64_REG_S1,
                                                                     UC_ARM64_REG_S2, UC_ARM64_REG_S3)]))
    e.hook(S["_ZN13MtxGraphics3D8FillRectEiiii"],
           lambda m: L(40, m.arg(1), m.arg(2), m.arg(3), m.arg(4), e.r32(GFX + 0x4AC)))
    regs4 = (UC_ARM64_REG_S0, UC_ARM64_REG_S1, UC_ARM64_REG_S2, UC_ARM64_REG_S3)
    e.hook(S["_ZN13MtxGraphics3D12SetFogEnableEb"], lambda m: L(50, m.arg(1) & 1))
    e.hook(S["_ZN13MtxGraphics3D12SetFogLinearEff"],
           lambda m: L(51, *[e.uc.reg_read(r) & 0xFFFFFFFF for r in regs4[:2]]))
    e.hook(S["_ZN13MtxGraphics3D11SetFogColorEffff"],
           lambda m: L(52, *[e.uc.reg_read(r) & 0xFFFFFFFF for r in regs4]))

    def fill8(m):
        sp = e.uc.reg_read(UC_ARM64_REG_SP)
        L(42, m.arg(1), m.arg(2), m.arg(3), m.arg(4))
        L(43, m.arg(5), m.arg(6), m.arg(7), e.r32(sp))
        return 0
    e.hook(S["_ZN13MtxGraphics3D8FillRectEiiiiiiii"], fill8)
    e.w64(G + 0x172F8, GFX)
    LINE = e.alloc(0x40)
    FCONST = e.alloc(0x200)
    e.w64(G + 0x44C90, FCONST)
    MOVESCRIPT = S["_ZN10FieldClass10MoveScriptEPcPi"]
    pos, bad, per = 0, 0, {}

    def take(nw):
        nonlocal pos
        v = port[pos:pos + nw]
        pos += nw
        return list(v)

    def take_log():
        cnt = take(1)[0]
        return [tuple(take(6)) for _ in range(cnt)]

    def report(ci, what, a, b):
        nonlocal bad
        bad += 1
        if bad <= 8:
            print("emu_fieldfx: MISMATCH case %d %s\n   emu  %s\n   port %s" % (ci, what, a, b))

    for ci, c in enumerate(cases):
        low.clear()
        kind = {1: "shake/fade", 4: "sort", 5: "item", 6: "encount", 7: "wipe", 8: "fog"}[c["kind"]]
        st["enc"] = c["kind"] == 6
        st["wipe"] = c["kind"] == 7
        t = per.setdefault(kind, [0, 0])
        t[0] += 1
        b0 = bad
        if c["kind"] == 1:
            e.uc.mem_write(F + 0xDA70, struct.pack("<16i", *[s32(x) for x in c["shake"]]))
            e.uc.mem_write(F + 0x1C, struct.pack("<9i", *[s32(x) for x in c["fade"]]))
            fcb = bytearray(0x200)
            fcb[0x69] = c["fc69"]
            e.uc.mem_write(FCONST, bytes(fcb))
            st["rands"], st["ri"], st["ids"], st["words"] = c["rands"], 0, c["ids"], c["words"]
            wd = c["words"]
            e.w32(F + 0x340, wd[0])
            e.w32(F + 0x34C, wd[1])
            e.uc.mem_write(F + 0xFA0C, struct.pack("<2i", wd[2], wd[3]))
            e.uc.mem_write(F + 0xFA20, struct.pack("<2i", wd[4], wd[5]))
            for k, (op, a) in enumerate(c["ops"]):
                st["log"] = []
                wait = [0x5A5A5A5A] * 6
                if op == 0:
                    e.call(S["_ZN10FieldClass13InitShakeInfoEv"], F)
                elif op == 1:
                    e.uc.mem_write(LINE, a.ljust(64, b"\0")[:64])
                    e.uc.mem_write(F + 0xF428 + 0x2C, struct.pack("<6i", *wait))
                    e.call(MOVESCRIPT, F, LINE, F + 0xF428)
                    wait = list(struct.unpack("<6i", e.uc.mem_read(F + 0xF428 + 0x2C, 24)))
                elif op == 2:
                    e.call(S["_ZN10FieldClass9MoveShakeEv"], F)
                elif op == 3:
                    e.call(S["_ZN10FieldClass12InitFadeInfoEv"], F)
                elif op == 4:
                    p = struct.unpack("<4i", a)
                    e.call(S["_ZN10FieldClass7SetFadeEiiii"], F, *p)
                elif op == 5:
                    e.call(S["_ZN10FieldClass8MoveFadeEv"], F)
                elif op == 6:
                    e.call(S["_ZN10FieldClass8DrawFadeEP13MtxGraphics3DPi"], F, GFX, F + 0x1C)
                elif op == 7:
                    L(6, e.call(S["_ZN10FieldClass20GetSceneEffectActiveEv"], F))
                emu = list(struct.unpack("<16i", e.uc.mem_read(F + 0xDA70, 64))) + \
                    list(struct.unpack("<9i", e.uc.mem_read(F + 0x1C, 36))) + [s32(x) for x in wait]
                mine = take(31)
                ml = take_log()
                if emu != mine:
                    report(ci, "op %d (%d) words" % (k, op), emu, mine)
                if st["log"] != ml:
                    report(ci, "op %d (%d) log" % (k, op), st["log"], ml)
                if low:
                    report(ci, "op %d read below 0x1000 at 0x%x" % (k, low[0]), "", "")
                    low.clear()
        elif c["kind"] == 4:
            v = c["v"]
            # layout at SORT: layer recs (4 x 0x28), chips (4 x 0x200), attr (4 x 0x100), scroll table (8 x 0x30),
            # the chip tables (top 2 pointers, 2 x 256 pointers, 8 records), fconst copy (0x200), efc blocks.
            LREC, CHP, ATR, SCR = SORT, SORT + 0x100, SORT + 0x900, SORT + 0xD00
            TOP, SEC, REC8 = SORT + 0x1000, SORT + 0x1010, SORT + 0x2010
            for j, L0 in enumerate(c["layers"]):
                rec = bytearray(0x28)
                rec[0], rec[2], rec[3], rec[4] = L0[0], L0[1], L0[2], L0[3]
                struct.pack_into("<QQQ", rec, 0x10, CHP + 0x200 * j, 0, ATR + 0x100 * j)
                e.uc.mem_write(LREC + 0x28 * j, bytes(rec))
                e.uc.mem_write(CHP + 0x200 * j, struct.pack("<256H", *L0[4]))
                e.uc.mem_write(ATR + 0x100 * j, bytes(L0[5]))
            e.uc.mem_write(SCR, b"".join(struct.pack("<12i", *[s32(x) for x in s]) for s in c["scroll"]))
            e.uc.mem_write(TOP, struct.pack("<QQ", SEC, SEC + 0x800))
            for i, fl in enumerate(c["recs"]):
                e.uc.mem_write(REC8 + 16 * i, struct.pack("<iii", 0, 0, s32(fl)))
            ptrs = []
            for row in c["cf"]:
                for fl in row:
                    ptrs.append(REC8 + 16 * c["recs"].index(fl))
            e.uc.mem_write(SEC, struct.pack("<512Q", *ptrs))
            e.uc.mem_write(FCONST, bytes(c["fconst"]))
            for i, kk in enumerate(c["keys"]):
                e.w32(EFC + 0x200 * i + 0x11C, kk)
                e.w64(F + 0xDC60 + 8 * i, EFC + 0x200 * i)
            e.w32(F + 0xE460, v["neff"])
            e.w32(F + 0xAF0, v["mode3d"])
            e.uc.mem_write(F + 0xDA78, bytes([v["fl0"]]))
            e.uc.mem_write(F + 0xDA88, struct.pack("<2i", v["sx"], v["sy"]))
            e.uc.mem_write(F + 0xDAA4, struct.pack("<2I", *v["bits"]))
            e.w64(F + 0xDAF0, TOP)
            e.w64(F + 0xDBA8, SCR + 0x30)
            e.uc.mem_write(F + 0xDBB8, struct.pack("<2f", *v["scale"]))
            e.uc.mem_write(F + 0xDC18, struct.pack("<2i", v["w"], v["h"]))
            e.w32(F + 0xDC2C, v["split"])
            e.w32(F + 0xDC38, v["nl"])
            e.w64(F + 0xDC40, LREC)
            e.uc.mem_write(F + 0xFC14, struct.pack("<2f", *v["fine"]))
            e.w32(G + 8, v["g8"])
            e.uc.mem_write(F + 0xC68, b"".join(struct.pack("<50i", *[s32(x) for x in ch]) for ch in c["charas"]))
            st["ratios"], st["rr"], st["log"] = c["ratios"], 0, []
            e.call(S["_ZN10FieldClass10DrawMapAllEP13MtxGraphics3DP8matrix44"], F, GFX, 0)
            ml = take_log()
            if st["log"] != ml:
                k = next((i for i, (x, y) in enumerate(zip(st["log"], ml)) if x != y), min(len(ml), len(st["log"])))
                report(ci, "sort log (%d / %d entries, first diff %d)" % (len(st["log"]), len(ml), k),
                       st["log"][k:k + 3], ml[k:k + 3])
            if low:
                report(ci, "sort read below 0x1000 at 0x%x" % low[0], "", "")
        elif c["kind"] == 8:
            e.uc.mem_write(FCONST, bytes(c["fc"]).ljust(0x200, b"\0"))
            e.uc.mem_write(F + 0xF8AC, struct.pack("<f", c["start"]))
            e.uc.mem_write(F + 0x10, struct.pack("<f", c["h"]))
            e.w32(F + 0xFA00, c["obl"])
            e.uc.mem_write(F + 0xF9D0, struct.pack("<12I", c["color"], *c["w"]))
            st["log"] = []
            if c["init"]:
                e.call(S["_ZN10FieldClass7InitFogEv"], F)
            e.call(S["_ZN10FieldClass8Set3DFogER13MtxGraphics3Db"], F, GFX, 1)
            emu = list(struct.unpack("<12i", e.uc.mem_read(F + 0xF9D0, 48)))
            mine = take(12)
            ml = take_log()
            if emu != mine or st["log"] != ml:
                report(ci, "fog", (emu, st["log"]), (mine, ml))
        elif c["kind"] == 7:
            for k, op in enumerate(c["ops"]):
                st["log"] = []
                e.w32(G + 0x10, 0x5A5A5A5A)
                e.w32(GFX + 0x4AC, 0x5A5A5A5A)
                e.call(S["_ZN9GameClass8DrawWipeEP13MtxGraphics3Diiib"], G, GFX, *op)
                emu = [e.r32(G + 0x10)]
                mine = take(1)
                ml = take_log()
                if emu != mine or st["log"] != ml:
                    report(ci, "wipe op %d %s" % (k, op), (emu, st["log"]), (mine, ml))
            if low:
                report(ci, "wipe read below 0x1000 at 0x%x" % low[0], "", "")
        elif c["kind"] == 6:
            e.uc.mem_write(F + 0xFB8C, struct.pack("<6i", *[s32(x) for x in c["blk"]]))
            e.uc.mem_write(F + 0xC, struct.pack("<3f", c["w"], c["h"], c["s14"]))
            e.w32(F + 0xAF0, c["m3d"])
            pl = F + 0xC68 + 0xC8 * c["player"]
            e.w64(F + 0x9A68, pl)
            e.w32(pl + 0x48, c["pflags"])
            e.uc.mem_write(F + 0xDBB8, struct.pack("<22f", *(c["scale"] + c["save"] + c["mtx"])))
            e.uc.mem_write(F + 0xFC14, struct.pack("<3f", *c["fine"]))
            e.w64(F + 0xFBA8, EFC if c["efc"] else 0)
            st["cmtx"] = c["cmtx"]
            for k, op in enumerate(c["ops"]):
                st["log"] = []
                if op[0] == 0:
                    e.call(S["_ZN10FieldClass16SetEncountEffectEi" if op[2] == 0 else "_ZN10FieldClass16SetEncountEffectEii"],
                           F, op[1], 7)
                elif op[0] == 1:
                    e.call(S["_ZN10FieldClass17MoveEncountEffectEv"], F)
                elif op[0] == 2:
                    e.call(S["_ZN10FieldClass17DrawEncountEffectEP13MtxGraphics3D"], F, GFX)
                else:
                    # (x2 unused: the wrapper never sets it) counter, length, flags, fade start
                    e.call(S["_ZN10FieldClass17DrawEncountEffectEP13MtxGraphics3Diiiii"], F, GFX, 0, op[1], op[2],
                           op[3], op[4])
                emu = list(struct.unpack("<6i", e.uc.mem_read(F + 0xFB8C, 24))) + [e.r32(pl + 0x48)] + \
                    list(struct.unpack("<22i", e.uc.mem_read(F + 0xDBB8, 88))) + \
                    list(struct.unpack("<3i", e.uc.mem_read(F + 0xFC14, 12)))
                mine = take(32)
                ml = take_log()
                if emu != mine:
                    report(ci, "encount op %d (%d) words" % (k, op[0]), emu, mine)
                if st["log"] != ml:
                    report(ci, "encount op %d (%d) log" % (k, op[0]), st["log"], ml)
            if low:
                report(ci, "encount read below 0x1000 at 0x%x" % low[0], "", "")
        else:
            e.uc.mem_write(F + 0xE478, struct.pack("<16I", *c["flags"]))
            e.uc.mem_write(FCONST, bytes(c["fc"]).ljust(0x200, b"\0"))
            e.w32(F + 0xF3D8, c["map"])
            st["common"], st["ids5"], st["log"] = c["common"], c["ids"], []
            e.call(S["_ZN10FieldClass13CallItemEventEi"], F, c["item"])
            emu = list(struct.unpack("<16i", e.uc.mem_read(F + 0xE478, 64)))
            mine = take(16)
            ml = take_log()
            if emu != mine or st["log"] != ml:
                report(ci, "item", (emu, st["log"]), (mine, ml))
            if low:
                report(ci, "item read below 0x1000 at 0x%x" % low[0], "", "")
        if bad != b0:
            t[1] += 1
    if pos != len(port):
        print("emu_fieldfx: port output has %d words left over" % (len(port) - pos))
        bad += 1
    for k in sorted(per):
        print("emu_fieldfx: %-12s %5d cases, %d mismatching" % (k, per[k][0], per[k][1]))
    miss = 0
    for name, (lo, hi) in RANGES.items():
        nins = (hi - lo) // 4
        dead = [x for x in DEAD if lo <= x < hi]
        got = sum(1 for a in range(lo, hi, 4) if a in cov)
        missed = [a for a in range(lo, hi, 4) if a not in cov and a not in DEAD]
        if not canary:
            print("emu_fieldfx: coverage %-28s %d/%d%s%s" % (name, got, nins - len(dead),
                                                            " + %d dead" % len(dead) if dead else "",
                                                            " missed %s" % [hex(a) for a in missed[:10]] if missed else ""))
        if missed:
            miss += 1
    if not canary:
        print("emu_fieldfx: gates " + " ".join("%s=%d" % kv for kv in hits.items()))
    zero = [k for k, v in hits.items() if v == 0]
    print("emu_fieldfx: %d cases (%d shipped lines), %d mismatches, %d ranges not full, %d gates at 0" %
          (len(cases), n_real, bad, miss, len(zero)))
    if canary:
        print("emu_fieldfx: canary %s" % ("caught" if bad else "NOT caught"))
        return 0 if bad else 1
    return 1 if bad or miss or zero or n_real == 0 else 0


if __name__ == "__main__":
    sys.exit(main())
