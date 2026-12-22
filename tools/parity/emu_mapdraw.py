#!/usr/bin/env python3
"""emu_mapdraw.py -- Milestone 106: game/field_minimap.cpp and game/field_mapdraw.cpp against libjniproxy.so under
unicorn.

Case kinds (each on its own generated map / charas / chip records / field_constant bytes):
  1 the mini map: the window, the pieces, the range tests, the draw functions (the calls with their arguments);
  2 LoadMiniMap / CreateMiniMapImage: the wrap modes and the whole image;
  3 the chips: the chip id functions (animation, clear chip, scroll) and DrawMapChips with every vertex and texel;
  4 the cameras: Set2DMode, Set3DMode, SetFieldInvertMatrix, DrawMapField: every call and every FieldClass word written;
  5 a frame: DrawMapName (MesCut / GetMapName on generated names), DrawMoveTriggerDamage, DrawMapChipBgColor,
    DrawMainProcess' order.
The MtxGraphics3D calls are logged (the matrices answer generated numbers). Directed: all loop / edge combinations of the
window, all chip animations, all 32 answers x 8 mode pairs of a frame. Every instruction of RANGES must run (DEAD:
proven). Reads below 0x1000 fail the run. Canary: the mini map's window one cell off must mismatch.

usage: emu_mapdraw.py <libjniproxy.so> <mapdraw_cases> [cases] [seed] [--canary]
"""
import itertools
import os
import random
import struct
import subprocess
import sys
import tempfile
import zlib

from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ
from unicorn.arm64_const import (UC_ARM64_REG_S0, UC_ARM64_REG_S1, UC_ARM64_REG_S2, UC_ARM64_REG_S3, UC_ARM64_REG_S4,
                                 UC_ARM64_REG_S5, UC_ARM64_REG_S6, UC_ARM64_REG_S7, UC_ARM64_REG_X8)

import emu_core

G = emu_core.GAME
F = G + 0x350D0
FL = F + 0xDC18
GFX, MAPMEM, RECTAB, RECS, FCONST, TEX, PRIM, MISC = (0x60000000, 0x60010000, 0x60400000, 0x60410000, 0x60600000,
                                                      0x60610000, 0x60620000, 0x60700000)
SREG = (UC_ARM64_REG_S0, UC_ARM64_REG_S1, UC_ARM64_REG_S2, UC_ARM64_REG_S3, UC_ARM64_REG_S4, UC_ARM64_REG_S5,
        UC_ARM64_REG_S6, UC_ARM64_REG_S7)
P = "_ZN10FieldClass"
RANGES = {"GetMapName": (0x3E7B1C, 0x3E7B50), "MesCut": (0x3EB678, 0x3EB80C), "DrawMainProcess": (0x3B5124, 0x3B528C),
          "Set3DMode": (0x3B5774, 0x3B5A58), "Set2DMode": (0x3B5A58, 0x3B5B58),
          "GetUpdateChipID..GetCurrentChipAnime": (0x3BE250, 0x3BEA3C), "SetFieldInvertMatrix": (0x3BEA3C, 0x3BEB1C),
          "DrawMapField": (0x3BEB1C, 0x3BEDE4), "DrawMapName": (0x3BF080, 0x3BF164),
          "DrawMoveTriggerDamage": (0x3BF164, 0x3BF1DC), "DrawMapChips": (0x3BF1DC, 0x3BF93C),
          "DrawMapChipBgColor": (0x3BF93C, 0x3BF95C), "CreateMiniMapImage": (0x3C314C, 0x3C3418),
          "InitMiniMap..GetMiniMapDistanceY": (0x3CAA60, 0x3CAEFC), "DrawMiniMap..CulcMiniMapFloor": (0x3CAF38, 0x3CC0E8),
          "GetEventPosition": (0x3D15A4, 0x3D160C)}
# Dead: the stack guards (read back from the same TLS slot); 0x3c33ec (CreateMiniMapImage's free of its palette: the
# pointer the allocation answered is never NULL there, it was written through before).
DEAD = {0x3B5A54, 0x3B5B54, 0x3BEB18, 0x3BEDE0, 0x3BF938}
CHARAS = 64
POOLS = 6
VEHICLE = []  # field_constant +0x127 of each pool


def s32(v):
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v >= 1 << 31 else v


def f2i(x):
    return struct.unpack("<i", struct.pack("<f", x))[0]


def f32(x):
    return struct.unpack("<f", struct.pack("<f", x))[0]


def pool(r):
    recs = []
    for i in range(768):
        recs.append([i, r.getrandbits(8), r.getrandbits(23), r.choice((0, 0, 1, 1, 2)), r.choice((0, 0, 1, 1, 2, 3)),
                     r.choice((1, 2, 3, 3, 4, 8)), r.randrange(0, 4), r.getrandbits(6), r.getrandbits(4), r.randrange(0, 7),
                     r.choice((0, 1))])
        if 504 <= i < 512:  # an animation must stay inside the two chip images
            recs[-1][3] = 0
    fc = [r.randrange(256) for _ in range(0x200)]
    fc[0xAB] = r.choice((12, 5, 8))
    for i in range(7):
        fc[0xB8 + i] = r.randrange(fc[0xAB])
    for i in range(4):
        fc[0x91 + i] = r.choice((1, 2, 6, 14, 30))
    for i in range(5):
        fc[0x128 + i] = r.choice((0, 1, 1, 3))
        fc[0x12D + i] = r.randrange(1, 5)
    fc[0x127] = r.choice((0, 3, 200))
    return recs, fc


def world(r, w=None, h=None, loops=None, hi=2):
    w = w or r.choice((1, 5, 12, 30, 59, 60, 61, 70, 100, r.randrange(1, 90)))
    h = h or r.choice((1, 5, 12, 30, 59, 60, 61, 64, r.randrange(1, 70)))
    layers = []
    for j in range(4):
        lx, ly = loops if loops else (r.randrange(2), r.randrange(2))
        runs = []
        while len(runs) < w * h:
            c = r.choice((0, 0, 1, r.randrange(hi * 256), r.randrange(hi * 256), r.randrange(hi * 256)))
            for k in range(r.choice((1, 1, 3, 9))):
                runs.append((c + k) % (hi * 256))
        layers.append([r.choice((1, 1, 1, 0)) if j else r.choice((1, 1, 1, 1, 1, 0)), lx, ly] + runs[:w * h])
    charas = []
    for _ in range(CHARAS):
        charas.append([r.choice((0, w - 1, w // 2, r.randrange(0, w))), r.choice((0, h - 1, h // 2, r.randrange(0, h))),
                       r.choice((0xC00, 0xC00, 0xC00, 0x800, 0x400, 0, r.getrandbits(16)))])
    return {"w": w, "h": h, "n": r.choice((0, 1, 2, 4, 4, 4)) if loops is None else 4, "layers": layers,
            "recs": r.randrange(POOLS), "fc": r.randrange(POOLS), "player": r.randrange(CHARAS),
            "look": r.randrange(CHARAS), "charas": charas}


def pack_world(v):
    out = [v["w"], v["h"], v["n"]]
    for la in v["layers"]:
        out += la
    out += [v["recs"], v["fc"], v["player"], v["look"]]
    for c in v["charas"]:
        out += c
    return out


def gen_mini(r, wd=None, win=None, ops=None):
    wd = wd or world(r)
    w, h = wd["w"], wd["h"]
    if win is None:
        x0, y0 = r.randrange(-70, w + 5), r.randrange(-70, h + 5)
        win = [x0, y0, x0 + r.choice((60, min(60, w), r.randrange(1, 61))), y0 + r.choice((60, min(60, h), r.randrange(1, 61)))]
    ev = []
    for _ in range(r.choice((0, 1, 3, 8))):
        ev.append([r.choice((1, 1, 0)), 0, r.randrange(16), r.randrange(w), r.randrange(h), r.randrange(1, 4),
                   r.randrange(1, 4), r.choice((0, 1, 1)), r.randrange(4), r.choice((0, 1, 2, 3, 4))])
    c = {"k": 1, "wd": wd, "corner": r.choice((0, 1, 1)), "m": [r.choice((62, 62, 0, 100, r.randrange(0, 101)))] + win,
         "ev": ev, "ids": [[i if i < 8 else 200 + i - 8 if i < 13 else 3 + i - 5, r.choice((-1, r.randrange(CHARAS), r.randrange(CHARAS)))]
                           for i in range(16)],
         "after": [r.choice((-1, r.getrandbits(28), r.randrange(w) | r.randrange(h) << 8)) for _ in range(CHARAS)],
         "var": r.choice((0, 1, 3, 4, 200, 201, r.randrange(-5, 210))), "flags": r.getrandbits(32) | r.getrandbits(32),
         "blink": r.choice((0, 8, 23, 24, 31, 32, -9, r.randrange(-100, 1000))), "shown": r.choice((1, 1, 1, 0)),
         "tex": r.choice((1, 1, 1, 0))}
    if ops is None:
        ops = []
        for _ in range(r.randrange(3, 14)):
            op = r.choice((0, 1, 1, 2, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 11, 11, 12, 13, 13, 14, 15, 16))
            ops.append([op, r.randrange(-5, w + 5), r.randrange(-5, h + 5), r.choice((1, 1, 2, 5)), r.choice((1, 1, 3))]
                       if op != 13 else [13, r.getrandbits(2), r.randrange(-5, w + 5), r.randrange(-5, h + 5), r.randrange(1, 5)])
    c["ops"] = ops
    if r.random() < 0.6:  # the vehicle the player rides, with and without its flag
        base = VEHICLE[wd["fc"]]
        c["var"] = base + r.randrange(5)
        c["ids"] = [[base + i if i < 5 else i, r.randrange(CHARAS)] for i in range(16)]
    return c


def gen_image(r):
    wd = world(r, r.choice((4, 16, 30, 60, 1)), r.choice((4, 16, 30, 1)))
    return {"k": 2, "wd": wd, "tex": [r.choice((wd["w"], 16, 32, 64)), r.choice((wd["h"], 16, 32))]}


def gen_chips(r, ops=None):
    wd = world(r)
    fl = lambda a, b: r.choice((0.0, r.uniform(a, b)))  # noqa: E731
    vw, vh = r.choice(((640.0, 384.0), (640.0, 384.0), (683.0, 384.0), (320.0, 200.0)))
    c = {"k": 3, "wd": wd, "ticks": r.choice((0, 7, 30, 100, r.randrange(0, 5000))),
         "clear": r.choice((0, 0, 1, r.randrange(1, 512))), "cam": [vw, vh, vw / 2, vh / 2], "m3d": r.choice((0, 1, 2)),
         "tex": [[r.choice((1, 1, 1, 0)), r.choice((512, 256, 1024)), r.choice((512, 256)), r.choice((0, 1))] for _ in range(2)],
         "f": [-1.0, vh / 2, 0.0, fl(-0.2, 0.2), vw if r.random() < 0.7 else r.uniform(-400, 700), fl(-0.2, 0.2)],
         "dh": int(vh)}
    c["f"][4] = min(max(c["f"][4], -400.0), 700.0)
    if r.random() < 0.4:
        c["f"][0], c["f"][1] = -r.uniform(0.5, 2), r.uniform(0, vh)
    # the port's window: x - width / 2 is added by the fine scroll, so the view's left edge is -w / 2
    c["f"][2] -= vw / 2
    c["f"][4] -= vw / 2
    if ops is None:
        ops = []
        for _ in range(r.randrange(1, 10)):
            op = r.choice((0, 0, 0, 1, 1, 2, 2, 3, 4, 5, 6, 7, 8))
            a, b, d = r.choice((0, 0, 1, 2, 3, 4, -1)), r.randrange(-3, wd["w"] + 3), r.randrange(-3, wd["h"] + 3)
            if op == 0:
                ops.append([0, a, r.choice((0, r.randrange(-200, wd["w"] * 32))), r.choice((0, r.randrange(-200, wd["h"] * 32))), 0, 0])
            else:
                ops.append([op, a, b, d, r.randrange(-3000, 3000), r.randrange(-3000, 3000)])
    c["ops"] = ops
    return c


def gen_camera(r, op=None, m3d=None):
    fs = lambda n: [r.uniform(-900, 900) for _ in range(n)]  # noqa: E731
    vw, vh = r.choice(((640.0, 384.0), (640.0, 384.0), (640.0, 400.0), (r.uniform(300, 900), r.uniform(200, 500))))
    return {"k": 4, "f": [vw, vh, r.choice((1.0, 1.0, 2.0)), r.choice((1.125, 1.125, 0.7))],
            "i": [r.choice((0, 1, 1, 2)) if m3d is None else m3d, r.choice((40, 0, 90, r.randrange(0, 120))),
                  r.choice((3072, 2048, 4096, r.randrange(1, 9000))), r.choice((0, 0, 16, r.randrange(-50, 400))),
                  r.choice((1, 1, 1, 1, 0))],
            "m": fs(64) + fs(4), "zoom": r.choice((1.0, 1.6, r.uniform(0.5, 3))), "op": r.randrange(4) if op is None else op}


def gen_frame(r, ans=None, mode=None):
    names = []
    for _ in range(r.choice((1, 2, 5))):
        s = []
        for _ in range(r.choice((0, 3, 12, 30))):
            s.append(10 if r.random() < 0.15 else r.randrange(32, 127))
        names.append(s)
    mode = mode or (s32(r.choice((0x20000, 0x30001, 0x40000, 0x20101, r.getrandbits(20)))),
                    s32(r.choice((0x20000, 0x30001, 0x40000, 0x20101, r.getrandbits(20)))))
    return {"k": 5, "font": r.randrange(2), "shown": r.choice((0, 1, 1, 1)), "id": r.choice((-1, 0, 1, 1, 2, 3, 5)),
            "names": names, "ans": ans or [r.randrange(2) for _ in range(5)], "w": [r.choice((1, 1, 1, 0)), mode[0], mode[1],
                                                                                   r.choice((0, 0, -3, 1, 7))]}


def directed(r):
    out = []
    allops = [[op, 3, 4, 2, 2] for op in (0, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16)]
    for lx, ly in itertools.product((0, 1), repeat=2):  # the window at every edge, looping or not
        for (w, h) in ((30, 20), (80, 64)):
            for x0 in (-10, 0, 5, w - 20):
                for y0 in (-10, 0, 5, h - 12):
                    out.append(gen_mini(r, world(r, w, h, (lx, ly)), [x0, y0, x0 + min(60, w), y0 + min(60, h)],
                                        [list(o) for o in allops]))
    for k in range(40):
        c = gen_chips(r)
        c["wd"]["n"] = 4
        c["ops"] = [[0, k % 4, 0, 0, 0, 0], [0, 0, -300, -300, 0, 0], [3, 0, 0, 0, 0, 0]] + \
                   [[6, 0, 0, 0, 37 * k + j, 0] for j in range(12)]
        c["clear"] = 0 if k % 5 == 0 else 1 + 13 * k
        out.append(c)
    for op in range(4):
        for m3d in (0, 1):
            for _ in range(4):
                out.append(gen_camera(r, op, m3d))
    modes = [(0x20000, 0x20001), (0x20000, 0x30000), (0x30000, 0x30001), (0x10000, 0x10000)]
    for bits in itertools.product((0, 1), repeat=5):
        for m in modes:
            c = gen_frame(r, list(bits), m)
            c["w"][0], c["w"][3] = 1, r.choice((0, 0, 2))
            out.append(c)
    return out


def pack(c):
    k = c["k"]
    w = [k]
    if k == 1:
        w += pack_world(c["wd"]) + [c["corner"]] + c["m"] + [len(c["ev"])]
        for e in c["ev"]:
            w += e
        for i in c["ids"]:
            w += i
        w += c["after"] + [c["var"], c["flags"], c["blink"], c["shown"], c["tex"], len(c["ops"])]
        for o in c["ops"]:
            w += o
    elif k == 2:
        w += pack_world(c["wd"]) + c["tex"]
    elif k == 3:
        w += pack_world(c["wd"]) + [c["ticks"], c["clear"]] + [f2i(x) for x in c["cam"]] + [c["m3d"]]
        for t in c["tex"]:
            w += t
        w += [f2i(x) for x in c["f"]] + [c["dh"], len(c["ops"])]
        for o in c["ops"]:
            w += o
    elif k == 4:
        w += [f2i(x) for x in c["f"]] + c["i"] + [f2i(x) for x in c["m"]] + [f2i(c["zoom"]), c["op"]]
    else:
        w += [c["font"], c["shown"], c["id"], len(c["names"])]
        for s in c["names"]:
            w += [len(s)] + s
        w += c["ans"] + c["w"]
    return struct.pack("<%di" % len(w), *[s32(x) for x in w])


class Orig:
    def __init__(self, so, pools):
        self.e = e = emu_core.Emu(so)
        uc = e.uc
        uc.mem_map(0x60000000, 0x1000000)
        self.log, self.c, self.low, self.cov = [], None, [], set()
        uc.hook_add(UC_HOOK_MEM_READ, lambda u, t, a, s, v, d: self.low.append(a), begin=0, end=0xFFF)
        for lo, hi in RANGES.values():
            uc.hook_add(UC_HOOK_CODE, lambda u, a, s, d: self.cov.add(a), begin=lo, end=hi - 4)
        self.hooks()
        # chip records: [F+0xdaf0] -> per pool a table of 3 pointers -> 256 pointers -> the record
        at = RECS
        for p, (recs, fc) in enumerate(pools):
            for hi in range(3):
                tab = RECTAB + 0x2000 * p + 0x100 + hi * 0x800
                e.w64(RECTAB + 0x2000 * p + 8 * hi, tab)
                for lo in range(256):
                    e.w64(tab + 8 * lo, at)
                    uc.mem_write(at, struct.pack("<11i", *recs[hi * 256 + lo]))
                    at += 0x2C
            uc.mem_write(FCONST + 0x200 * p, bytes(fc))
        self.corner = e.r64(0x45CB58)

    def s(self, i): return self.e.uc.reg_read(SREG[i]) & 0xFFFFFFFF
    def sf(self, i): return struct.unpack("<f", struct.pack("<I", self.s(i)))[0]
    def setf(self, *v):
        for i, x in enumerate(v):
            self.e.uc.reg_write(SREG[i], struct.unpack("<I", struct.pack("<f", x))[0])

    def L(self, *v):
        self.log.extend(s32(x) for x in v)
        return 0

    def LF(self, n):
        self.log.extend(s32(self.s(i)) for i in range(n))
        return 0

    def floats(self, a, n): return struct.unpack("<%df" % n, self.e.uc.mem_read(a, 4 * n))
    def ints(self, a, n): return struct.unpack("<%di" % n, self.e.uc.mem_read(a, 4 * n))

    def hooks(self):
        e, L, LF = self.e, self.L, self.LF
        sy = lambda n: e.syms[n]  # noqa: E731
        a = lambda i: s32(e.arg(i))  # noqa: E731
        M = "_ZN13MtxGraphics3D"
        h = lambda n, f: e.hook(sy(n), lambda m: f())  # noqa: E731
        c = lambda: self.c  # noqa: E731
        # the mini map
        h(P + "13GetEventCountEv", lambda: len(c()["ev"]) if c()["k"] == 1 else 0)
        h(P + "12GetEventDataEi", lambda: MISC + 0x40 * a(1))
        h(P + "16CheckEventAppearEi", lambda: c()["ev"][a(1)][0])

        def chara_of():
            for i, k in c()["ids"]:
                if i == a(1):
                    return F + 0xC68 + 0xC8 * k if k >= 0 else 0
            return 0
        h(P + "17GetCharaOfEventIDEi", chara_of)
        h(P + "16GetAfterPositionEPi", lambda: c()["after"][(e.arg(1) - F - 0xC68) // 0xC8] if e.arg(1) else -1)
        h(P + "20GetReferenceVariableEiii", lambda: (L(20, a(3)), c()["var"])[1])
        h(P + "13IsFlagEnabledEii", lambda: (c()["flags"] >> (a(2) & 31)) & 1)

        def get_texture():
            i = a(0)
            if c()["k"] == 1:
                L(3, i)
                return TEX if c()["tex"] else 0
            return TEX + 0x100 * (i - 0x6C)
        h("_Z10GetTexturei", get_texture)
        h("_ZN9GameClass8SetColorEP13MtxGraphics3Di", lambda: L(1, a(2)))
        h("_ZN9GameClass8FillRectEiiii", lambda: L(2, a(1), a(2), a(3), a(4)))
        h(M + "9DrawImageER10MtxTextureffffffffii", lambda: (L(4), LF(8), L(a(3)))[0])
        # the image
        h("_Z7_MALLOCi", lambda: e.alloc(max(16, a(0))))
        h("_Z5_FREEPv", lambda: 0)
        h("_ZN10MtxTexture7ReleaseEv", lambda: 0)
        h("_ZN10MtxTexture10InitializeEv", lambda: 0)

        def create():
            L(10, a(1), a(2))
            e.w32(e.arg(0) + 0x40, c()["tex"][0])
            e.w32(e.arg(0) + 0x44, c()["tex"][1])
            return 0
        h("_ZN10MtxTexture13CreateTextureEii", create)
        h("_ZN10MtxTexture11SetWrapModeENS_9WRAP_MODEES0_", lambda: L(a(1), a(2)))

        def set_image():
            w, hh = a(4), a(5)
            return L(11, w, hh, zlib.crc32(e.uc.mem_read(e.arg(1), w * hh * 4)))
        h("_ZN10MtxTexture10SetImage2DEPciiiiiiii", set_image)
        # the chips
        slot = lambda p: ((p - PRIM) // 0x60) & 1  # noqa: E731
        tslot = lambda p: (p - TEX) // 0x100  # noqa: E731
        h("_ZN12MtxPrimitive18InitPrimitiveCountEv", lambda: L(30, slot(e.arg(0))))
        h(M + "11BindTextureER10MtxTexture", lambda: L(31, tslot(e.arg(1))))
        h("_ZN10MtxTexture20SetInterpolateFilterENS_18INTERPOLATE_FILTERES0_", lambda: L(32, tslot(e.arg(0)), a(1)))

        def unproject():
            y = self.floats(e.arg(1), 3)[1]
            L(f2i(y))
            f = c()["f"]
            self.setf(0.0, f32(f32(f32(f[0]) * y) + f32(f[1])), 0.0)
            return 0
        h(M + "9UnProjectER7vector3", unproject)
        h(M + "20GetDestinationHeightEv", lambda: c()["dh"])
        h(M + "14UnProjectRatioER7vector3", lambda: self.setf(self.floats(e.arg(1), 3)[1], 1.0, 2.0, 3.0))

        def project():
            v, rt, f = self.floats(e.arg(1), 2), self.floats(e.arg(2), 4), [f32(x) for x in c()["f"]]
            L(*[f2i(x) for x in v + rt])
            assert (e.arg(3) - F, e.arg(4) - F, e.arg(5) - F) == (0xF8CC, 0xF90C, 0xF94C)
            self.setf(f32(f32(rt[0] * f[3]) + f[2]) if v[0] == 0.0 else f32(f32(rt[0] * f[5]) + f[4]), 0.0, 0.0)
            return 0
        h(M + "7ProjectER7vector2R7vector4R8matrix44S5_S5_", project)
        h("_ZN12MtxPrimitive8Vertex3fEfff", lambda: (L(33, slot(e.arg(0))), LF(3))[0])
        h("_ZN12MtxPrimitive10TexCoord2fEff", lambda: (L(34, slot(e.arg(0))), LF(2))[0])
        h(M + "13DrawPrimitiveER12MtxPrimitive", lambda: L(35, slot(e.arg(1))))
        # the cameras
        h(M + "10PushMatrixEv", lambda: L(40))
        h(M + "9PopMatrixEv", lambda: L(41))
        h(M + "13SetMatrixModeEi", lambda: L(42, a(1)))
        h(M + "12LoadIdentiryEv", lambda: L(43))
        h(M + "5OrthoEffffff", lambda: (L(44), LF(6))[0])
        h(M + "11PerspectiveEffff", lambda: (L(45), LF(4))[0])

        def up():
            L(46, *self.ints(e.arg(0), 9))
            LF(1)
            e.uc.mem_write(e.arg(0) + 24, struct.pack("<2f", *c()["m"][64:66]))
            return 0
        h("_ZN8camera3D13BuildUpVectorEf", up)
        h(M + "6LookAtERK7vector3S2_S2_", lambda: L(47, *(self.ints(e.arg(1), 3) + self.ints(e.arg(2), 3) + self.ints(e.arg(3), 3))))

        def ratio1():
            p = self.floats(e.arg(1), 3)
            L(48, *[f2i(x) for x in p])
            self.setf(*[f32(f32(x) + p[1]) for x in c()["m"][64:68]])
            return 0
        h(M + "15UnProjectRatio1ER7vector3", ratio1)

        def mat_out(x, *lg):
            L(*lg)
            e.uc.mem_write(e.uc.reg_read(UC_ARM64_REG_X8), struct.pack("<16f", *x))
            return 0
        h(M + "19CalcTransposeMatrixEv", lambda: mat_out(c()["m"][0:16], 49))
        h("_Z14CalcFlipMatrixi", lambda: mat_out([1.0] * 16, 50, a(0)))

        def each(p, fn):
            e.uc.mem_write(p, struct.pack("<16f", *[fn(x) for x in self.floats(p, 16)]))
            return 0
        h("_ZN8matrix443MulERS_", lambda: (L(51), each(e.arg(0), lambda x: x * 2))[0])
        h(M + "12SetDepthTestEb", lambda: L(52, a(1) & 1))
        h(M + "12SetFogEnableEb", lambda: L(53, a(1) & 1))
        h(M + "5ScaleEffff", lambda: (L(54), LF(4))[0])

        def viewport():
            L(55)
            LF(4)
            e.uc.mem_write(e.arg(0), struct.pack("<16f", *c()["m"][16:32]))
            return 0
        h("_ZN8matrix448ViewPortEffff", viewport)

        def get_matrix():
            L(56, a(1))
            p = MISC + 0x8000
            e.uc.mem_write(p, struct.pack("<16f", *c()["m"][32 + 16 * a(1):48 + 16 * a(1)]))
            return p
        h(M + "9GetMatrixEi", get_matrix)
        h("_ZN8matrix446InvertEv", lambda: (L(57), each(e.arg(0), lambda x: -x))[0])
        for n, k in (("7DrawFarEP13MtxGraphics3D", 60), ("16DrawBGLayerAnimeEP13MtxGraphics3D", 62),
                     ("10DrawEffectEP13MtxGraphics3D", 64), ("16DrawScreenFilterEP13MtxGraphics3D", 65)):
            h(P + n, lambda k=k: L(k))
        h(P + "8Set3DFogER13MtxGraphics3Db", lambda: L(61, a(2) & 1))

        def map_all():
            assert e.arg(2) == F + 0xDBD0
            return L(63)
        h(P + "10DrawMapAllEP13MtxGraphics3DP8matrix44", map_all)
        # the frame
        h(M + "8FillRectEiiii", lambda: L(70, e.r32(GFX + 0x4AC), a(1), a(2), a(3), a(4)))
        h("_ZN7MtxFont7SetSizeEib", lambda: L(71, a(1), a(2) & 1))
        h("_ZN9GameClass10DrawWindowEP13MtxGraphics3Diiiii", lambda: L(72, a(2), a(3), a(4), a(5), s32(e.arg(6))))

        def raw(p):
            out = b""
            while True:
                b = e.r8(p + len(out))
                if not b:
                    return out
                out += bytes([b])

        def draw_string():
            t = raw(e.arg(1))
            return L(73, e.r32(GFX + 0x4AC), len(t), zlib.crc32(t), a(2), a(3), a(4))
        h(M + "10DrawStringEPKciii", draw_string)

        def cat():
            assert raw(e.arg(1)) == b"%s%s"
            t = raw(e.arg(2)) + raw(e.arg(3)) + b"\0"
            return e.alloc(len(t), t)
        h("_ZN9GameClass8_sprintfEPKcz", cat)
        h("_Z11_STRDUP_TMPPKc", lambda: e.alloc(len(raw(e.arg(0))) + 1, raw(e.arg(0)) + b"\0"))
        h("_ZN3App17setMemoryListTypeEi", lambda: 0)
        h("_ZN3App19resetMemoryListTypeEv", lambda: 0)

        def strstr(m):
            i = raw(e.arg(0)).find(raw(e.arg(1)))
            return e.arg(0) + i if i >= 0 else 0
        e.hooks["strstr"] = strstr

        self.frame_map = False
        # DrawMapField / DrawMapName / DrawMiniMap run for real in their own cases, logged in a frame
        for n, f in (("12DrawMapFieldEP13MtxGraphics3Df", lambda: (L(80), LF(1))[0]), ("9DrawTimerEP13MtxGraphics3D", lambda: L(81)),
                     ("11DrawMiniMapEP13MtxGraphics3D", lambda: L(82)), ("11DrawMapNameEP13MtxGraphics3D", lambda: L(83)),
                     ("12DrawSentenceEP13MtxGraphics3D", lambda: L(84)), ("15DrawMoneyWindowEP13MtxGraphics3D", lambda: L(85))):
            e.hook_opt(sy(P + n), lambda m, f=f: f() if self.frame_map else None)
        for i, n in enumerate(("27IsMovePlayerActiveOfTriggerEv", "22IsDiseaseDamageEnabledEv", "15IsDamagedPoisonEv",
                               "14IsDamagedFloorEv", "20CheckSyncEventActiveEv")):
            h(P + n, lambda i=i: c()["ans"][i])
        h("_ZN10MenuWidget4DrawER13MtxGraphics3D", lambda: L(86))
        h(P + "8DrawFadeEP13MtxGraphics3DPi", lambda: L(87, e.arg(2) - F))
        h(P + "11DrawMessageEP13MtxGraphics3D", lambda: L(88))
        h(P + "17DrawMessageSelectEP13MtxGraphics3D", lambda: L(89))

    def world(self, v):
        e, uc = self.e, self.e.uc
        e.w32(F + 0xDC18, v["w"])
        e.w32(F + 0xDC1C, v["h"])
        e.w32(F + 0xDC38, v["n"])
        e.w64(F + 0xDC40, MAPMEM)
        for j, la in enumerate(v["layers"]):
            p = MAPMEM + 0x28 * j
            uc.mem_write(p, bytes([la[0], 0, 0, la[1], la[2]]))
            q = MAPMEM + 0x1000 + 0x8000 * j
            e.w64(p + 0x10, q)
            uc.mem_write(q, struct.pack("<%dH" % (len(la) - 3), *la[3:]))
        e.w64(F + 0xDAF0, RECTAB + 0x2000 * v["recs"])
        e.w64(G + 0x44C90, FCONST + 0x200 * v["fc"])
        e.w64(F + 0x9A68, F + 0xC68 + 0xC8 * v["player"])
        e.w32(F + 0x9D78, v["look"])
        for k, ch in enumerate(v["charas"]):
            p = F + 0xC68 + 0xC8 * k
            uc.mem_write(p + 0xC, struct.pack("<2i", ch[0], ch[1]))
            e.w32(p + 0x48, s32(ch[2]))

    def run(self, c):
        e, L = self.e, self.L
        uc = e.uc
        self.c, self.log, e.heap = c, [], emu_core.HEAP
        self.L = L
        call = lambda n, *a: s32(e.call(P + n, *a))  # noqa: E731
        b1 = lambda n, *a: e.call(P + n, *a) & 1  # noqa: E731
        k = c["k"]
        if k == 1:
            self.world(c["wd"])
            e.w32(self.corner, c["corner"])
            uc.mem_write(F + 0xFA28, struct.pack("<5i", *c["m"]) + bytes(0x60) + struct.pack("<i", 0x6E))
            for i, ev in enumerate(c["ev"]):
                d = bytearray(0x40)
                for off, x in zip((0, 1, 2, 3, 4, 5, 7, 0x2E, 0x2F), ev[1:]):
                    d[off] = x
                uc.mem_write(MISC + 0x40 * i, bytes(d))
            e.w32(F + 0xC24, c["blink"])
            uc.mem_write(F + 0xDC33, b"\1")
            e.w32(G + 0x1A15C, c["shown"])
            r4 = F + 0xFA2C
            for op, a, b, cc, d in c["ops"]:
                L(100 + op)
                q = MISC + 0x9000
                uc.mem_write(q, struct.pack("<6i", 1, 2, 3, 4, 5, 6))
                if op == 0:
                    L(call("16GetMiniMapStartXEv", F), call("16GetMiniMapStartYEv", F), call("16GetMiniMapRangeXEv", F),
                      call("16GetMiniMapRangeYEv", F))
                elif op == 1:
                    call("11MoveMiniMapEv", F)
                elif op == 2:
                    L(b1("19IsValidMiniMapRangeEiiii", F, a, b, cc, d))
                elif op == 3:
                    L(call("19GetMiniMapDistanceXEPii", F, r4, a), call("19GetMiniMapDistanceYEPii", F, r4, b))
                elif op == 4:
                    e.call(P + "24GetMiniMapFloorPositionsEv", F)
                elif op == 5:
                    for n in "X1 Y1 W1 H1 U1 V1 X2 Y2 W2 H2 U2 V2".split():
                        L(call("17GetMiniMapFloor%sEPi" % n, F, r4))
                    for n in "W1 H1 X2 Y2 W2 H2".split():
                        L(call("18CulcMiniMapFloor%sEPi" % n, F, r4))
                elif op in (6, 7, 8, 9):
                    e.call(P + "37SetMiniMapFloorPositionOutRangeFace%sEPiS0_" % ("LT", "RT", "LB", "RB")[op - 6], F, r4, q)
                    L(*self.ints(q + 8, 3))
                elif op == 10:
                    e.call(P + "31SetMiniMapFloorPositionOutRangeEPi", F, q)
                    L(*self.ints(q + 8, 3))
                elif op == 11:
                    e.call(P + "11DrawMiniMapEP13MtxGraphics3D", F, GFX)
                elif op == 12:
                    e.call(P + "19DrawMiniMapOfPlayerEP13MtxGraphics3D", F, GFX)
                elif op == 13:
                    e.call(P + "18DrawMiniMapOfPointEP13MtxGraphics3Diiiii", F, GFX, a & 3, b, cc, d, 2)
                elif op == 14:
                    e.call(P + "11InitMiniMapEv", F)
                    L0 = e.r32(F + 0xFA9C)
                    assert L0 == 0
                    e.w32(F + 0xFA9C, 0x6E)
                elif op == 15:
                    e.call(P + "14ReleaseMiniMapEv", F)
                elif op == 16 and c["ev"]:
                    n = len(c["ev"])
                    i = (a & 0xFFFFFFFFFFFFFFFF) % n
                    L(call("16GetEventPositionEPc", F, MISC + 0x40 * i))
                L(*self.ints(F + 0xFA28, 29))
        elif k == 2:
            self.world(c["wd"])
            uc.mem_write(TEX + 0x200, bytes(0x78))
            e.call(P + "11LoadMiniMapEv", F)
            L(e.r32(F + 0xFA9C))
        elif k == 3:
            self.world(c["wd"])
            e.w32(F + 0xC34, c["ticks"])
            e.w32(F + 0xDC20, c["clear"])
            uc.mem_write(F + 0xC, struct.pack("<2f", *c["cam"][:2]))
            uc.mem_write(F + 0xFC14, struct.pack("<2f", *c["cam"][2:]))
            e.w32(F + 0xAF0, c["m3d"])
            e.w64(F + 0xDBB0, PRIM + 0x1800)
            for i, t in enumerate(c["tex"]):
                p = TEX + 0x100 * i
                e.w32(p + 4, t[0])
                uc.mem_write(p + 0x40, struct.pack("<2i", t[1], t[2]))
                uc.mem_write(p + 0x64, bytes([t[3]]))
            for op, a, b, cc, d, ee in c["ops"]:
                L(200 + op)
                i = d & 0x2FF
                if op == 0:
                    uc.mem_write(PRIM, bytes(0x4000))
                    e.call(P + "12DrawMapChipsEP13MtxGraphics3Diii", F, GFX, a, b, cc)
                    for j in (0, 1):
                        q = PRIM + 0x1800 + (2 * a + j) * 0x60
                        L((e.r64(q) - TEX) // 0x100, e.r32(q + 0xC))
                elif op == 1:
                    L(call("15GetUpdateChipIDEiiiii", F, a, b, cc, d, ee))
                elif op == 2:
                    L(call("25GetUpdateChipIDOfPositionEiii", F, a, b, cc))
                elif op == 3:
                    L(call("14GetClearChipIDEv", F))
                elif op == 4:
                    L(b1("28IsCurrentChipAnimeOfPositionEiii", F, a, b, cc),
                      b1("35IsCurrentChipPaletteAnimeOfPositionEiii", F, a, b, cc))
                elif op == 5:
                    L(call("29GetCurrentChipAnimeOfPositionEiii", F, a, b, cc))
                elif op == 6:
                    rec = e.r64(RECTAB + 0x2000 * c["wd"]["recs"] + 0x100 + (i >> 8) * 0x800 + 8 * (i & 0xFF))
                    L(b1("26IsCurrentChipAnimeOfChipIDEi", F, i), call("27GetCurrentChipAnimeOfChipIDEi", F, i),
                      b1("18IsCurrentChipAnimeEPi", F, rec), call("19GetCurrentChipAnimeEPi", F, rec),
                      b1("33IsCurrentChipPaletteAnimeOfChipIDEi", F, i), b1("25IsCurrentChipPaletteAnimeEPi", F, rec))
                elif op == 7:
                    L(call("19ScrollToOffsetCellXEi", F, d), call("19ScrollToOffsetCellYEi", F, ee))
                elif op == 8:
                    L(call("14GetScrollCellXEiii", F, a, d, b), call("14GetScrollCellYEiii", F, a, ee, cc))
        elif k == 4:
            uc.mem_write(F + 0xC, struct.pack("<4f", *c["f"]))
            m3d, obl, zoom, z, loaded = c["i"]
            e.w32(F + 0xAF0, m3d)
            e.w32(F + 0xFA00, obl)
            e.w32(F + 0xFA14, zoom)
            e.w32(F + 0x9D78, 5)
            e.w32(F + 0xC68 + 0xC8 * 5 + 0x14, z)
            e.w64(F + 0xDC40, MAPMEM if loaded else 0)
            for off, n in ((0xDBB8, 0x18), (0xFC14, 12), (0xF8AC, 0xE0), (0xDBD0, 0x40)):
                uc.mem_write(F + off, bytes(n))
            n = ("9Set2DModeEP13MtxGraphics3D", "9Set3DModeEP13MtxGraphics3D", "20SetFieldInvertMatrixEP13MtxGraphics3D",
                 "12DrawMapFieldEP13MtxGraphics3Df")[c["op"]]
            uc.reg_write(UC_ARM64_REG_S0, struct.unpack("<I", struct.pack("<f", c["zoom"]))[0])
            e.call(P + n, F, GFX)
            L(*self.ints(F + 0xF8AC, 1), *self.ints(F + 0xDBB8, 6), *self.ints(F + 0xFC14, 3), *self.ints(F + 0xF8B0, 4),
              *self.ints(F + 0xDBD0, 16), *self.ints(F + 0xF8CC, 48))
        else:
            e.w64(GFX + 0x4B0, MISC if c["font"] else 0)
            uc.mem_write(GFX + 0x4AC, bytes(4))
            uc.mem_write(F + 0x5B1, bytes([c["shown"]]))
            e.w32(F + 0x5B4, c["id"])
            tab = e.alloc(8 * len(c["names"]) + 8)
            for i, s in enumerate(c["names"]):
                e.w64(tab + 8 * i, e.alloc(len(s) + 1, bytes(s) + b"\0"))
            e.w64(G + 0x1A020, tab)
            e.w32(G + 0x1A030, len(c["names"]))
            loaded, mode, nxt, e46 = c["w"]
            e.w32(F + 0xC18, s32(mode))
            e.w32(F + 0xC20, s32(nxt))
            e.w32(F + 0xE46C, e46)
            e.w64(F + 0xDC40, MAPMEM if loaded else 0)
            fade = bytes(range(0x21, 0x21 + 0x24))
            uc.mem_write(F + 0x1C, fade)
            uc.mem_write(F + 0x40, bytes(0x24))
            e.call(P + "11DrawMapNameEP13MtxGraphics3D", F, GFX)
            e.call(P + "21DrawMoveTriggerDamageEP13MtxGraphics3D", F, GFX)
            e.call(P + "18DrawMapChipBgColorEP13MtxGraphics3Diii", F, GFX, c["id"], len(c["names"]), s32(mode))
            self.frame_map = True
            e.call(P + "15DrawMainProcessEP13MtxGraphics3D", F, GFX)
            self.frame_map = False
            if bytes(uc.mem_read(F + 0x40, 0x24)) == fade:  # the fade block was kept, before the last call
                self.log[-2:-2] = [90]
        return self.log


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    canary = "--canary" in sys.argv
    so, binp = args[0], args[1]
    n = int(args[2]) if len(args) > 2 else 2000
    rng = random.Random(int(args[3]) if len(args) > 3 else 106)
    prng = random.Random(1061)
    pools = [pool(prng) for _ in range(POOLS)]
    VEHICLE.extend(fc[0x127] for _, fc in pools)
    cases = directed(random.Random(1062))
    for _ in range(n):
        k = rng.random()
        cases.append(gen_mini(rng) if k < 0.4 else gen_image(rng) if k < 0.45 else gen_chips(rng) if k < 0.8 else
                     gen_camera(rng) if k < 0.92 else gen_frame(rng))
    with tempfile.TemporaryDirectory() as td:
        fi, fo = os.path.join(td, "i"), os.path.join(td, "o")
        with open(fi, "wb") as f:
            f.write(struct.pack("<i", POOLS))
            for recs, fc in pools:
                for r in recs:
                    f.write(struct.pack("<11i", *r))
                f.write(struct.pack("<512i", *fc))
            f.write(struct.pack("<i", len(cases)))
            for c in cases:
                f.write(pack(c))
        r = subprocess.run([binp] + (["--canary"] if canary else []) + [fi, fo], capture_output=True, text=True)
        if r.returncode:
            print("emu_mapdraw: mapdraw_cases failed (%d): %s" % (r.returncode, r.stderr.strip()[-300:]))
            return 1
        out = open(fo, "rb").read()
    o = Orig(so, pools)
    at = bad = 0
    kinds = {}
    for ci, c in enumerate(cases):
        ln = struct.unpack_from("<i", out, at)[0]
        got = list(struct.unpack_from("<%di" % ln, out, at + 4))
        at += 4 + 4 * ln
        want = list(o.run(c))
        kinds[c["k"]] = kinds.get(c["k"], 0) + 1
        if want != got:
            bad += 1
            if bad <= 6:
                i = next((i for i, (x, y) in enumerate(zip(want, got)) if x != y), min(len(want), len(got)))
                print("MISMATCH case %d kind %d at %d (%d / %d words): emu %s port %s" %
                      (ci, c["k"], i, len(want), len(got), want[max(0, i - 8):i + 6], got[max(0, i - 8):i + 6]))
    notfull = 0
    for k, (lo, hi) in RANGES.items():
        miss = [a for a in range(lo, hi, 4) if a not in o.cov and a not in DEAD]
        print("coverage %s: %d / %d instructions%s" % (k, (hi - lo) // 4 - len(miss), (hi - lo) // 4,
                                                       " not run: " + " ".join(hex(a) for a in miss[:20]) if miss else ""))
        notfull += bool(miss)
    if o.low:
        print("reads below 0x1000: %s" % [hex(a) for a in o.low[:5]])
    print("emu_mapdraw: %d cases (kinds %s), %d mismatches, %d ranges not full" % (len(cases), sorted(kinds.items()), bad, notfull))
    if canary:
        return 0 if bad else 1
    return 1 if bad or o.low or notfull else 0


if __name__ == "__main__":
    sys.exit(main())
