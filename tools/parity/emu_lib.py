#!/usr/bin/env python3
"""emu_lib.py -- Milestone 114: the engine's leaf code the game needs, against libjniproxy.so under unicorn.

  game/mtx_math.cpp     matrix44, camera3D::BuildUpVector, CalcFlipMatrix, MtxGraphics3D's projections: bit for bit (a NaN is a NaN)
  game/sprite_list.cpp  SpriteClass (lists of up to 260 calls, then the draw calls in order), the UI cells, the icon calls
  fs/rom_reader.h       GameClass::RomRead*
  render/icp_image.cpp  MtxTexture::LoadTextureFromICPBuffer / LoadICPDataBuffer after the PNG (the Java side's part): the header words
                        and every byte given to glCompressedTexImage2D
  game/game_rand.cpp    GetRand's seed

Every instruction of RANGES must run (DEAD: proven). Reads below 0x1000 fail.
Canary: lib_cases --canary (LookAt forgets the eye's height; the sprite layers turned over) must mismatch.

usage: emu_lib.py <libjniproxy.so> <lib_cases> [cases] [seed] [--canary]
"""
import math
import os
import random
import struct
import subprocess
import sys
import tempfile

from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ
from unicorn.arm64_const import UC_ARM64_REG_S0, UC_ARM64_REG_SP, UC_ARM64_REG_X8

import emu_core

G = emu_core.GAME
MEM = 0x62000000
M1, M2, M3, M4, GFX, OUT, SPR, TEX, STRS, BUF, JENV, ANM = (MEM + x for x in (0, 0x100, 0x200, 0x300, 0x1000, 0x2000, 0x4000, 0xA000, 0xB000, 0x20000, 0x1F000, 0x1D000))
MAT, GF, SP, GC = "_ZN8matrix44", "_ZN13MtxGraphics3D", "_ZN11SpriteClass", "_ZN9GameClass"
RANGES = {
    "matrix44::Identity": (0x36407C, 0x3640A0), "Transpose": (0x3640A0, 0x3640EC), "Invert": (0x3640EC, 0x364400), "Copy": (0x364400, 0x364414),
    "Mul": (0x364628, 0x36470C), "Scale": (0x36473C, 0x36475C), "RotateRad": (0x36475C, 0x364950), "ViewPort": (0x3651D4, 0x36521C),
    "Perspective": (0x36530C, 0x3654BC), "LookAt": (0x3654BC, 0x36579C), "BuildUpVector": (0x365D14, 0x365F84), "vector4::Mul": (0x36400C, 0x364060),
    "CalcFlipMatrix": (0x36845C, 0x3684E4), "CalcTransposeMatrix": (0x3714BC, 0x371518), "UnProject..Project": (0x374480, 0x3746D0),
    "SpriteClass::Draw..Init": (0x41AA74, 0x41AE64), "SpriteClass::StrBreakSet..BoxFSet": (0x41AE98, 0x41B2A0),
    "GetUVDataSize": (0x36952C, 0x369580), "DrawUVData": (0x369580, 0x369684), "GetIconSize..DrawIcon": (0x3E1774, 0x3E1850),
    "GetIconRect": (0x3F3918, 0x3F3928), "DrawIconAnime..DrawBtlStatusAnime": (0x3F398C, 0x3F3AEC),
    "RomReadByte": (0x3E7298, 0x3E72C4), "RomReadSkip": (0x3E72C4, 0x3E72E4), "RomReadIntBig": (0x3E78F0, 0x3E7938), "RomReadUByte": (0x3E0F48, 0x3E0F74),
    "RomReadBoolean": (0x3EB05C, 0x3EB090), "GetRomPoint": (0x3EB1F0, 0x3EB200), "SetRomRead..CloseRomRead": (0x3DD954, 0x3DD9B4), "RomRead": (0x3F2A34, 0x3F2A80),
    "LoadICPDataBuffer": (0x37DA74, 0x37DE48), "LoadTextureFromICPBuffer": (0x37E8F4, 0x37EB1C), "GetRand": (0x380768, 0x380830),
}
DEAD = {0x3643FC, 0x364708, 0x365720, 0x36578C, 0x365F80, 0x374528, 0x3745A4, 0x37462C, 0x3746CC, 0x41ADBC, 0x3E17D0, 0x3E184C,  # __stack_chk_fail
        0x3F3A00, 0x3F3A74, 0x3F3AE8, 0x37DE44, 0x37EB18, 0x38082C}
# SpriteClass::Draw: the kinds only functions without a caller make (LineSet 6, WindowSet 9, AnimeSet 0xa, LayoutDataSet 0xb).
DEAD |= set(range(0x41AC40, 0x41AC80, 4)) | set(range(0x41ACBC, 0x41ACF8, 4)) | set(range(0x41AD34, 0x41AD58, 4))
# LoadICPDataBuffer: the stream's buffer is fresh from _MALLOC, it never overlaps the Java side's pixels.
DEAD |= set(range(0x37DCCC, 0x37DCD8, 4))
# ... and its loop for 8 to 15 pixels: the palette alone takes 343.
DEAD |= {0x37DCC4, 0x37DCC8}
# LoadTextureFromICPBuffer's other containers: an INP (LoadImageBuffer, the Java side's bitmap: the port's PNG decoder).
DEAD |= set(range(0x37EA5C, 0x37EAE0, 4))


def fbits(x):
    return struct.unpack("<i", struct.pack("<f", x))[0]


def f32(v):
    return struct.unpack("<f", struct.pack("<i", v))[0]


def s32(v):
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v >> 31 else v


class Original:
    def __init__(self, so):
        self.e = e = emu_core.Emu(so)
        e.uc.mem_map(MEM, 0x400000)
        self.seen, self.low, self.log = set(), [], []
        self.ranges = list(RANGES.values())
        for a, b in self.ranges:
            e.uc.hook_add(UC_HOOK_CODE, lambda uc, at, n, _: self.seen.add(at), begin=a, end=b - 1)
        e.uc.hook_add(UC_HOOK_MEM_READ, lambda uc, t, a, n, v, _: self.low.append(a), begin=0, end=0xFFF)
        S = e.syms

        def log(tag, fn):
            def cb(em):
                self.log += [tag] + fn(em)
                return 0
            return cb
        arg = lambda i: s32(e.arg(i))  # noqa: E731
        e.hook(S[GC + "8SetColorEP13MtxGraphics3Di"], log(2, lambda _: [arg(2)]))
        e.hook(S[GC + "8drawRectEiiii"], log(3, lambda _: [arg(i) for i in range(1, 5)]))
        e.hook(S[GC + "8fillRectEiiii"], log(4, lambda _: [arg(i) for i in range(1, 5)]))
        e.hook(S[GC + "10DrawStringEPKciii"], log(5, lambda _: [int(e.cstr(e.arg(1)))] + [arg(i) for i in range(2, 5)]))
        e.hook(S[GC + "19DrawStringMultiLineEPKciiii"], log(6, lambda _: [int(e.cstr(e.arg(1)))] + [arg(i) for i in range(2, 6)]))
        e.hook(S[GF + "9DrawImageER10MtxTextureffffffffii"],
               log(1, lambda _: [(e.arg(1) - TEX) // 0x78] + [self.s(i) for i in range(8)] + [arg(2), arg(3)]))
        for n in ("_Z5_FREEPv", "_ZN3App17setMemoryListTypeEi", "_ZN3App19resetMemoryListTypeEv", "_Z17setMemoryListTypei", "_Z19resetMemoryListTypev",
                  GF + "10PushMatrixEv", GF + "9PopMatrixEv", "_ZN10MtxTexture7ReleaseEv"):
            e.stub(n)
        e.hook(S["_Z7_STRDUPPKc"], lambda em: em.arg(0))
        e.hook(S["_Z7_MALLOCi"], lambda em: 0 if self.no_memory else BUF + 0x100000)
        self.no_memory = False
        self.pos = [0, 0, 0]
        e.hook(S[GF + "9TranslateEfff"], lambda em: setattr(self, "pos", [self.s(i) for i in range(3)]) or 0)
        e.hook(S[GF + "11DrawImageExER10MtxTextureffffffffiii"],
               lambda em: self.log.extend([(em.arg(1) - TEX) // 0x78] + self.pos + [self.s(i) for i in range(8)] + [arg(2), arg(3), arg(4)]) or 0)
        e.hook(S["_ZN10MtxAnmData4DrawER13MtxGraphics3DPP10MtxTextureiiR7vector3ii"], self.anm)
        # The Java side's loadTexture and GL.
        e.uc.mem_map(0x43000000, 0x1000)
        for i, (off, fn) in enumerate(((0x580, lambda em: 0x77), (0x680, lambda em: 0), (0x388, lambda em: 1), (0x5D8, lambda em: BUF), (0x618, lambda em: 0))):
            e.w64(JENV + 0x100 + off, 0x43000000 + 16 * i)
            e.uc.mem_write(0x43000000 + 16 * i, b"\xc0\x03\x5f\xd6" * 4)
            e.hook(0x43000000 + 16 * i, fn)
        e.w64(JENV, JENV + 0x100)
        for got in (0x45C978, 0x45C980):
            e.w64(e.r64(got), JENV)
        e.hook(S["_ZN7_JNIEnv22CallStaticObjectMethodEP7_jclassP10_jmethodIDz"], lambda em: 0x78)
        e.hooks["glGenTextures"] = lambda em: em.w32(em.arg(1), self.gl_name)
        for n in ("glBindTexture", "glTexParameteri"):
            e.hooks[n] = lambda em: 0
        e.hooks["glCompressedTexImage2D"] = self.upload
        e.hooks["clock_gettime"] = self.clock
        e.hooks["srand"] = lambda em: self.log.append(s32(em.arg(0))) or 0
        e.hooks["rand"] = lambda em: 12345
        e.w64(G + 0x4DE58, ANM)
        e.w64(G + 0x4DE50, ANM + 0x100)
        for k in (0, 1, 3):
            e.w64(ANM + 0x100 + 0xF0 * k + 0x28, ANM + 0x800 + 16 * k)
        e.w64(ANM + 0x20, ANM + 0x900)

    def s(self, i):
        return s32(self.e.uc.reg_read(UC_ARM64_REG_S0 + i))

    def floats(self, v):
        for i, x in enumerate(v[:8]):
            self.e.uc.reg_write(UC_ARM64_REG_S0 + i, x & 0xFFFFFFFF)

    def anm(self, em):
        a = [em.arg(i) for i in range(8)]
        block = (a[0] - (ANM)) // 0x48
        assert a[2] == ANM + 0x800 + 16 * block, hex(a[2])
        self.log += [block, s32(a[3]), s32(a[4])] + list(struct.unpack("<3i", em.uc.mem_read(a[5], 12))) + [s32(a[6]), s32(a[7])]
        return 0

    def upload(self, em):
        sizes = [s32(em.arg(i)) for i in (2, 3, 4, 6)]
        assert sizes[0] == 0x8B96 and sizes[3] == sizes[1] * sizes[2] + 1024, sizes
        self.log.append(bytes(em.uc.mem_read(em.arg(7), sizes[3])))
        return 0

    def clock(self, em):
        em.uc.mem_write(em.arg(1), struct.pack("<qq", self.sec, self.nsec))
        return self.no_clock

    def put(self, a, words):
        self.e.uc.mem_write(a, struct.pack("<%di" % len(words), *words))

    def get(self, a, n):
        return list(struct.unpack("<%di" % n, self.e.uc.mem_read(a, 4 * n)))

    def sprites(self, w):
        e = self.e
        for i in range(4):
            e.uc.mem_write(TEX + 0x78 * i, bytes(0x78))
            e.w32(TEX + 0x78 * i + 4, w[3 * i])
            self.put(TEX + 0x78 * i + 0x38, w[3 * i + 1:3 * i + 3])
        names = ["11StrBreakSetEPKciiii", "11StrBreakSetEPKciiiii", "6StrSetEPKciiii", "6StrSetEPKciiiii", "6ImgSetEiiii", "6ImgSetEiiiiii",
                 "8ImgUVSetEiiiiiiii", "8ImgUVSetEiiiiiiiiii", "6BoxSetEiiiiii", "7BoxFSetEiiiiii", "5ResetEv", "4DrawEP13MtxGraphics3DP10MtxTexture"]
        count = [5, 6, 5, 6, 4, 6, 8, 10, 6, 6, 0, 0]
        e.call(SP + "4InitEv", SPR)
        out = []
        for i in range(12, len(w), 11):
            k, a = w[i], list(w[i + 1:i + 1 + count[w[i]]])
            if k < 4:
                at = STRS + 16 * (a[0] & 0xFFF)
                e.uc.mem_write(at, b"%d\0" % a[0])
                a[0] = at
            if k == 11:
                a = [GFX, TEX]
            # (the ninth integer argument and on: the stack)
            e.uc.mem_write(emu_core.STACK - 0x1000, b"".join(struct.pack("<iI", v, 0) for v in a[7:]) + bytes(8))
            self.log = []
            e.call(SP + names[k], SPR, *a[:7])
            out += self.log + [s32(e.call(SP + "11GetRegistryEv", SPR))]
        return out + [e.call(SP + "8GetFontHEv", SPR)]

    def cells(self, op, w):
        e = self.e
        n = w[0]
        e.w32(ANM + 0xC, n)
        e.uc.mem_write(ANM + 0x900, b"".join(struct.pack("<h", v) for v in w[1:1 + 5 * n]))
        a = w[1 + 5 * n:]
        for i in range(2):
            e.w64(ANM + 0x800 + 8 * i, TEX + 0x78 * i if a[i] else 0)
        a = a[2:]
        self.put(OUT, [-7] * 4)
        if op == 22:
            r = e.call(GC + "11GetIconRectEiRiS0_S0_S0_", G, a[0], OUT, OUT + 4, OUT + 8, OUT + 12)
            return [r] + self.get(OUT, 4)
        if op == 23:
            r = e.call(GC + "11GetIconSizeEiRiS0_", G, a[0], OUT, OUT + 4)
            return [r & 1] + self.get(OUT, 2)
        self.floats(a[1:3])
        e.call(GC + "8DrawIconEP13MtxGraphics3Diffiiii", G, GFX, a[0], a[3], a[4], a[5], a[6])
        return self.log

    def reader(self, w):
        e = self.e
        n = w[0]
        e.uc.mem_write(BUF, struct.pack("<%di" % n, *w[2:2 + n]))
        e.call(GC + "10SetRomReadEPci", G, BUF, w[1])
        out = []
        names = {0: "12RomReadUByteEv", 1: "14RomReadBooleanEv", 2: "15RomReadShortBigEv", 3: "13RomReadIntBigEv", 4: "11RomReadSkipEi"}
        for i in range(2 + n, len(w), 2):
            k, a = w[i], w[i + 1]
            if k == 5:
                self.put(OUT, [0])
                e.call(GC + "7RomReadEPvii", G, OUT, 0, a)
                x = self.get(OUT, 1)[0]
            else:
                if k == 0 and a & 1:
                    x = s32(e.call(GC + "11RomReadByteEv", G))
                else:
                    x = s32(e.call(GC + names[k], G, a))
                x = 0 if k == 4 else x
            out += [x, s32(e.call(GC + "11GetRomPointEv", G))]
        e.call(GC + "12CloseRomReadEv", G)  # no buffer: every read gives 0
        for nm in list(names.values()) + ["11RomReadByteEv"]:
            v = e.call(GC + nm, G, 3)
            if nm != names[4]:
                assert v == 0, nm
        assert s32(e.call(GC + "11GetRomPointEv", G)) == -1
        return out

    def icp(self, w, extra):
        e = self.e
        data = struct.pack("<%di" % len(w), *w)
        e.uc.mem_write(BUF, struct.pack("<2i", extra["cw"], extra["ch"]) + data[12:])
        e.uc.mem_write(OUT + 0x200, data[:12] + b"PNG!")
        e.uc.mem_write(OUT, struct.pack("<Qii", OUT + 0x200, 12 + 400, 0))
        e.uc.mem_write(M4, bytes(0x78))
        self.no_memory, self.gl_name = extra.get("no_memory", False), extra.get("gl", 5)
        ok = e.call("_ZN10MtxTexture24LoadTextureFromICPBufferER9bytearray", M4, OUT) & 1
        self.no_memory = False
        if not ok:
            return [0]
        h = self.get(M4 + 0x38, 4)
        assert self.get(M4 + 0x10, 1) == [2] and self.get(M4 + 0x68, 2) == [0x2601, 0x2601] and e.r8(M4) == 1
        b = self.log[0]
        return [1] + h + [e.r8(M4 + 0x64), len(b)] + list(struct.unpack("<%di" % ((len(b) + 3) // 4), b + bytes(-len(b) % 4)))

    def run(self, op, w, extra):
        e = self.e
        self.log, self.low = [], []
        e.heap = emu_core.HEAP
        m = lambda name, *a: e.call(name, *a)  # noqa: E731
        if op == 20:
            return self.sprites(w)
        if op in (21, 22, 23):
            return self.cells(op, w)
        if op in (24, 25, 26):
            self.floats(w[2:4])
            if op == 24:
                m(GC + "13DrawIconAnimeEP13MtxGraphics3Diiffiiii", G, GFX, w[0], w[1], 77, w[4], w[5], w[6])
            else:
                m(GC + ("16DrawBtlIconAnimeEP13MtxGraphics3Diiffii" if op == 25 else "18DrawBtlStatusAnimeEP13MtxGraphics3Diiffii"), G, GFX, *w[:2], *w[4:6])
            return self.log
        if op == 27:
            return self.reader(w)
        if op == 28:
            return self.icp(w, extra)
        if op == 29:
            e.uc.mem_write(e.r64(0x45CA20), b"\0")
            self.sec, self.nsec, self.no_clock = (w[0] & 0xFFFFFFFF) | w[1] << 32, w[2], 0
            assert m("_Z7GetRandv") == 12345 and m("_Z7GetRandv") == 12345  # (seeded once)
            out = list(self.log)
            e.uc.mem_write(e.r64(0x45CA20), b"\0")
            self.log, self.no_clock = [], 1
            m("_Z7GetRandv")
            assert self.log == [0]
            return out
        self.put(M1, w[:16])
        if op == 0:
            m(MAT + "6InvertEv", M1)
        elif op == 1:
            self.put(M2, w[16:32])
            m(MAT + "3MulERS_", M1, M2)
        elif op == 2:
            m(MAT + "9TransposeEv", M1)
        elif op == 3:
            m(MAT + "8IdentityEv", M1)
        elif op == 19:
            m(MAT + "4CopyERS_", M2, M1)
            return self.get(M2, 16)
        elif op in (4, 6, 7):
            self.floats(w[:4])
            m(MAT + {4: "5ScaleEffff", 6: "8ViewPortEffff", 7: "11PerspectiveEffff"}[op], M1)
        elif op == 5:
            self.put(M2, w[:3])
            self.floats(w[3:4])
            m(MAT + "9RotateRadERK7vector3f", M1, M2)
        elif op == 8:
            self.put(M2, w[:9])
            m(MAT + "6LookAtERK7vector3S2_S2_", M1, M2, M2 + 12, M2 + 24)
        elif op == 9:
            self.floats(w[:8])
            e.uc.mem_write(emu_core.STACK - 0x1000, struct.pack("<i", w[8]))
            m(MAT + "6LookAtEfffffffff", M1)
        elif op == 10:
            self.put(M2, w[:9])
            m(MAT + "6LookAtERK8camera3D", M1, M2)
        elif op == 11:
            e.uc.reg_write(UC_ARM64_REG_X8, M1)
            m("_Z14CalcFlipMatrixi", w[0])
        elif op == 12:
            self.put(M2, w[4:20])
            m("_ZN7vector43MulER8matrix44", M1, M2)
            return self.get(M1, 4)
        elif op == 13:
            self.floats(w[9:10])
            m("_ZN8camera3D13BuildUpVectorEf", M1)
            return self.get(M1, 9)
        elif op in (14, 15, 16, 17):
            self.put(GFX + 0x1C, w[:32])
            if op == 14:
                e.w32(GFX + 0x18, w[32])
                e.uc.reg_write(UC_ARM64_REG_X8, M1)
                m(GF + "19CalcTransposeMatrixEv", GFX)
                return self.get(M1, 16)
            self.put(GFX + 0x4C8, w[35:37])
            self.put(M2, w[32:35])
            m(GF + {15: "9UnProjectER7vector3", 16: "14UnProjectRatioER7vector3", 17: "15UnProjectRatio1ER7vector3"}[op], GFX, M2)
            return [self.s(i) for i in range(3 if op == 15 else 4)]
        elif op == 18:
            self.put(M2, w[:6])
            self.put(M3, w[6:54])
            m(GF + "7ProjectER7vector2R7vector4R8matrix44S5_S5_", GFX, M2, M2 + 8, M3, M3 + 64, M3 + 128)
            return [self.s(i) for i in range(4)]
        return self.get(M1, 16)


def rf(r):
    return fbits(r.choice((0., 1., -1., 0.5, r.uniform(-1, 1), r.uniform(-700, 700), r.uniform(-40, 40), float(r.randrange(-640, 640)), r.uniform(-1e-3, 1e-3))))


def matrix(r):
    k = r.random()
    if k < 0.5:
        return [rf(r) for _ in range(16)]
    if k < 0.6:  # one with a pivot of 0
        m = [0] * 16
        for i in range(r.randrange(5)):
            m[r.randrange(16)] = rf(r)
        return m
    f = r.uniform(0.5, 5)
    if k < 0.8:
        return [fbits(v) for v in (f / 1.7, 0, 0, 0, 0, f, 0, 0, 0, 0, -1.01, -1, 0, 0, r.uniform(-5, 0), 0)]
    a = r.uniform(-3, 3)
    c, s = math.cos(a), math.sin(a)
    return [fbits(v) for v in (1, 0, 0, 0, 0, c, s, 0, 0, -s, c, 0, r.uniform(-9, 9), r.uniform(-99, 99), r.uniform(-400, 0), 1)]


def camera(r):
    d, a, z = r.uniform(200, 900), math.radians(r.choice((90., 60., r.uniform(0, 90)))), float(r.randrange(-64, 64))
    v = r.random()
    eye = (0., d * math.cos(a), -d * math.sin(a) - z) if v < 0.6 else tuple(r.uniform(-300, 300) for _ in range(3))
    tgt = (0., 0., -z) if v < 0.6 else tuple(r.uniform(-300, 300) for _ in range(3))
    if v > 0.9:  # looking along y, or nowhere
        tgt = (eye[0], eye[1] + r.choice((-50., 70., 0.)), eye[2])
    up = r.choice(((0., 0., -1.), (0., 1., 0.), (0., 0., 0.), tuple(r.uniform(-1, 1) for _ in range(3))))
    return [fbits(x) for x in eye + tgt + up]


def sprite_calls(r, full):
    w = []
    for _ in range(4):
        w += [r.choice((0, 3, 9)), r.randrange(1, 512), r.randrange(1, 512)]

    def one(k, layer=None):
        xy = [r.randrange(-700, 700), r.randrange(-400, 400)]
        la = r.randrange(12) if layer is None else layer
        col = s32(r.getrandbits(32))
        sz = [r.choice((-3, 0, 1, 2, 40, 640)), r.choice((-3, 0, 1, 2, 40, 384))]
        a = {0: [r.randrange(4096)] + xy + [la, col], 1: [r.randrange(4096)] + xy + [la, col, r.randrange(40)], 2: [r.randrange(4096)] + xy + [la, col],
             3: [r.randrange(4096)] + xy + [la, col, r.randrange(40)], 4: [r.randrange(4)] + xy + [la], 5: [r.randrange(4)] + xy + [la, r.randrange(4), r.randrange(256)],
             6: [r.randrange(4)] + xy + [r.randrange(200), r.randrange(200)] + sz + [la],
             7: [r.randrange(4)] + xy + [r.randrange(200), r.randrange(200)] + sz + [la, r.randrange(4), r.randrange(256)],
             8: xy + sz + [la, col], 9: xy + sz + [la, col]}.get(k, [])
        return [k] + a + [0] * (10 - len(a))
    if full:
        for _ in range(256):
            w += [9, 1, 2, 3, 4, r.randrange(12), 5, 0, 0, 0, 0]
        for k in range(10):
            c = one(k)
            if k in (6, 7, 8, 9):
                at = 6 if k < 8 else 3
                c[at:at + 2] = [5, 5]
            w += c
        return w + one(11) + one(11)
    for _ in range(r.randrange(1, 12)):
        w += one(r.randrange(10))
        if r.random() < 0.03:
            w += one(10)
    return w + one(11)


def gen(r, op):
    x = {}
    f = lambda: rf(r)  # noqa: E731
    if op in (0, 2, 19):
        w = matrix(r)
    elif op == 1:
        w = matrix(r) + matrix(r)
    elif op == 3:
        w = []
    elif op == 4:
        w = [f() for _ in range(4)]
    elif op == 5:
        w = [f(), f(), f(), fbits(r.choice((0., 3.14159265, r.uniform(-20, 20))))]
        if r.random() < 0.05:
            w[:3] = [0, 0, 0]
    elif op == 6:
        w = [fbits(v) for v in (0., 0., r.choice((640., 854., r.uniform(1, 2000))), r.choice((384., 480., r.uniform(1, 2000))))]
        if r.random() < 0.5:
            w = [f() for _ in range(4)]
    elif op == 7:
        w = [fbits(v) for v in (r.choice((45., r.uniform(-360, 360))), r.uniform(0.3, 3), r.choice((1., r.uniform(0.1, 9))), r.choice((1024., r.uniform(10, 3000))))]
    elif op in (8, 9, 10):
        w = camera(r)
    elif op == 11:
        w = [r.randrange(-2, 10)]
    elif op == 12:
        w = [f() for _ in range(4)] + matrix(r)
    elif op == 13:
        w = camera(r) + [fbits(r.choice((180., 180., 0., r.uniform(-400, 400))))]
    elif op in (14, 15, 16, 17):
        w = matrix(r) + matrix(r) + ([r.randrange(2)] if op == 14 else [f(), f(), f(), fbits(r.choice((640., 853., 641.5))), fbits(r.choice((384., 481., 384.5)))])
    elif op == 18:
        w = [f() for _ in range(6)] + matrix(r) + matrix(r) + matrix(r)
    elif op == 20:
        w = sprite_calls(r, r.random() < 0.02)
    elif op in (21, 22, 23):
        n = r.randrange(1, 6)
        w = [n] + [v for _ in range(n) for v in (r.randrange(2), *[r.randrange(-300, 300) for _ in range(4)])] + [r.randrange(2), 1, r.randrange(-1, n + 1), f(), f(),
                                                                                                                  r.randrange(40), r.randrange(8), r.randrange(256), s32(r.getrandbits(32))]
    elif op in (24, 25, 26):
        w = [r.randrange(40), r.randrange(1000), f(), f(), r.randrange(4), r.randrange(256), s32(r.getrandbits(32))]
    elif op == 27:
        n = r.randrange(16, 30)
        w = [n, r.randrange(4)] + [s32(r.getrandbits(32) & r.choice((-1, 0xFF00FF, 0))) for _ in range(n)]
        for _ in range(r.randrange(1, 12)):
            k = r.randrange(6)
            w += [k, r.randrange(5) if k in (4, 5) else r.randrange(2)]
    elif op == 28:
        tw, th = r.choice((1, 2, 4, 8, 16, 32, 64)), r.choice((1, 2, 4, 8, 16, 32))
        need = (4 + 1024 + tw * th + 2) // 3
        cw = r.choice((need, need + 1, need + r.randrange(20), 1))
        ch = 1 if cw != 1 else need
        key = [0, 1, 2]
        r.shuffle(key)
        px = bytearray(r.randbytes(4 * cw * ch))
        px[0:4] = bytes(key + [r.choice((0xFF, 0xFF, 0x80, 3))])
        head = b"ICP" + bytes([r.randrange(256)]) + struct.pack("<4h", r.randrange(1, tw + 1), r.randrange(1, th + 1), tw, th)
        w = list(struct.unpack("<%di" % (3 + cw * ch), head + bytes(px)))
        x = dict(cw=cw, ch=ch)
    else:
        sec = r.choice((1765700000, r.getrandbits(31), r.getrandbits(40)))
        w = [s32(sec), sec >> 32, r.choice((0, 999999999, 999999, r.randrange(10**9)))]
    return op, w, x


def nan(v):
    return v & 0x7FFFFFFF > 0x7F800000


def same(op, a, b):
    return len(a) == len(b) and (a == b or (op < 20 and all(x == y or (nan(x) and nan(y)) for x, y in zip(a, b))))


def main(argv):
    canary = "--canary" in argv
    argv = [a for a in argv if a != "--canary"]
    so, exe = argv[1:3]
    n = int(argv[3]) if len(argv) > 3 else 20000
    r = random.Random(int(argv[4]) if len(argv) > 4 else 1)
    weight = [6, 3, 1, 1, 1, 3, 1, 3, 6, 2, 2, 1, 2, 6, 1, 2, 2, 2, 3, 1, 6, 3, 2, 2, 1, 1, 1, 3, 2, 1]
    cases = [gen(r, op) for op in range(30) for _ in range(12)]
    cases += [gen(r, op) for op in r.choices(range(30), weight, k=max(0, n - len(cases)))]
    cases += [(20, sprite_calls(r, True), {}) for _ in range(2)] + [(11, [i], {}) for i in range(-1, 9)]
    orig = Original(so)
    with tempfile.TemporaryDirectory() as tmp:
        fi, fo = os.path.join(tmp, "in"), os.path.join(tmp, "out")
        with open(fi, "wb") as f:
            for op, w, _ in cases:
                f.write(struct.pack("<2i", op, len(w)) + struct.pack("<%di" % len(w), *w))
        subprocess.run([exe, fi, fo] + (["--canary"] if canary else []), check=True)
        out, at = open(fo, "rb").read(), 0
    bad, per = 0, {}
    for op, w, x in cases:
        k = struct.unpack_from("<i", out, at)[0]
        got = list(struct.unpack_from("<%di" % k, out, at + 4))
        at += 4 + 4 * k
        want = orig.run(op, w, x)
        low = [a for a in orig.low if a < 0x1000]
        if low or not same(op, got, want):
            bad += 1
            per[op] = per.get(op, 0) + 1
            if per[op] <= int(os.environ.get("EMU_SHOW", 2)) and not canary:
                i = next((i for i, (a, b) in enumerate(zip(got, want)) if a != b), -1)
                print("op %d: word %d of %d / %d: port %s original %s%s" % (op, i, len(got), len(want), got[i:i + 4], want[i:i + 4], " LOW READ" if low else ""))
                if op < 20:
                    print("   in", [f32(v) for v in w[:10]])
    if not canary:  # the failures an ICP can have: no memory, no texture name, another file
        good = next(c for c in cases if c[0] == 28)
        for x in (dict(no_memory=True), dict(gl=0)):
            assert orig.run(28, good[1], dict(good[2], **x)) == [0]
        for tag in (b"XCP", b"IXP", b"ICX"):
            w = list(good[1])
            w[0] = struct.unpack("<i", tag + b"\0")[0]
            assert orig.run(28, w, good[2]) == [0]
    missing = {k: [a for a in range(*v, 4) if a not in orig.seen and a not in DEAD] for k, v in RANGES.items()}
    notfull = {k: v for k, v in missing.items() if v}
    if not canary:
        for k, v in notfull.items():
            print("not run in %s: %d: %s" % (k, len(v), " ".join("%x" % a for a in v[:12])))
    print("emu_lib: %d cases, %d mismatches, %d ranges not full, %d instructions%s" %
          (len(cases), bad, len(notfull), sum((b - a) // 4 for a, b in RANGES.values()) - len(DEAD), " (by op: %s)" % per if per else ""))
    if canary:
        return 0 if bad else 1  # (caught)
    return 1 if bad or notfull else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
