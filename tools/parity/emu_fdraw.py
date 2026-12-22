#!/usr/bin/env python3
"""emu_fdraw.py -- Milestone 92: FieldClass::DrawChara (game/field_drawchara.cpp) against libjniproxy.so under unicorn.

Verified: FieldClass::DrawChara(MtxGraphics3D*, int*, matrix44*) (the outer: position, loop wrap, cull, chip flags,
alpha), FieldClass::DrawChara(MtxGraphics3D*, int*, int, int, int, int, int, matrix44*) (the inner: the 3D fade, the
flag-0x8 animator, translate / billboard, scale, texture filters, the mode-1 scissored passes),
Get3DAnimeAlphaOfPosition, DrawCharaShadow, IsShakeTargetOfChara, MtxAnmData::GetAnimeRect.

Memory: FieldClass at F (0x10000 bytes: the View words, the chara's animators at F+0x3e68 / F+0x9d80 + slot * 0xf0),
the arena at A = F + 0x10000 (the chara record, 4 layer records, the layer scroll table, chips / attribute bytes, the
two-level chip attribute table, 8 MtxTexture records, the image lists, a synthetic anime block, field_constant), the
real field_anm.dat / btlanm_sp.dat / sysanm.dat at DATA. Compared per op: the return words, the call log
(PushMatrix, PopMatrix, Translate, Scale, SetTransposeMatrix, BindTexture, MtxTexture::SetInterpolateFilter,
UnProject / UnProjectRatio1 with their input vectors, SetScissor, ResetScissor, MtxAnmCtrl::Draw with the animator's
position and colour words at the call, Micro3DApp_sin); after the case: both animators, and the rest of FieldClass
unchanged. Reads below 0x1000 fail the run.

Rare paths come from fixed directed cases (DIRECTED, outside the random stream). Canary: fdraw_cases --canary (the
mode-1 half alpha dropped) must mismatch.

usage: emu_fdraw.py <libjniproxy.so> <main.obb> <fdraw_cases> [n_cases] [seed]
"""
import os
import random
import struct
import subprocess
import sys
import tempfile

import emu_core
import emu_anm
from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ
from unicorn.arm64_const import (UC_ARM64_REG_X6, UC_ARM64_REG_X8, UC_ARM64_REG_X7, UC_ARM64_REG_S0, UC_ARM64_REG_S1,
                                 UC_ARM64_REG_S2, UC_ARM64_REG_S3)

F, A, DATA, GFX = 0x60000000, 0x60010000, 0x61000000, 0x20000000
FSIZE, ARENA = 0x10000, 0x3460
REC, LAYERS, SCROLL, CHIPS = A + 0x0, A + 0x100, A + 0x230, A + 0x400
CHIP_TOP, CHIP_2ND, CHIP_REC = A + 0x1000, A + 0x1010, A + 0x2100
TEX, LIST1, LIST2, SYN, FCONST = A + 0x2200, A + 0x2600, A + 0x2640, A + 0x2800, A + 0x3400
MATRIX = A + 0x3440
EFFECT_GOT = 0x45CAF8

R = lambda a, b: (a, b)  # noqa: E731
RANGES = {
    "DrawChara": R(0x3BFED0, 0x3C0340), "DrawCharaAt": R(0x3C0340, 0x3C0770),
    "Get3DAnimeAlphaOfPosition": R(0x3C0770, 0x3C08CC), "DrawCharaShadow": R(0x3C08CC, 0x3C091C),
    "IsShakeTargetOfChara": R(0x3C58EC, 0x3C5940), "GetAnimeRect": R(0x369324, 0x36952C),
}
# Proven dead: 0x3c076c __stack_chk_fail (the guard word is read back from the same TLS slot, unchanged); 0x3c0150
# the loop-wrap copy's "no loop" arm: it is only entered after 0x3c0070..0x3c0090 found 0 <= layer < the layer count
# and the loop-x byte set, and nothing between (IsShakeTargetOfChara reads only) changes either.
DEAD = {0x3C076C, 0x3C0150}
SYM = {
    0: "_ZN10MtxAnmData12GetAnimeRectEi", 1: "_ZN10FieldClass20IsShakeTargetOfCharaEPi",
    2: "_ZN10FieldClass25Get3DAnimeAlphaOfPositionEiii",
    3: "_ZN10FieldClass9DrawCharaEP13MtxGraphics3DPiiiiiiP8matrix44",
    4: "_ZN10FieldClass15DrawCharaShadowEP13MtxGraphics3DPiiii",
    5: "_ZN10FieldClass9DrawCharaEP13MtxGraphics3DPiP8matrix44",
}
GATES = {  # path -> address (hits counted per case)
    "loop_recompute": 0x3C00C0, "cull_x": 0x3C01B8, "cull_pass": 0x3C01EC, "attr_flags": 0x3C0250,
    "chip_read": 0x3C027C, "draw_call": 0x3C030C, "mode3d": 0x3C03D8, "flag8": 0x3C046C,
    "no_scale": 0x3C056C, "matrix": 0x3C052C, "tex_bound": 0x3C05D4, "nearest": 0x3C05A4, "mode1": 0x3C0610,
    "mode1_second": 0x3C06D4, "alpha_loop_y": 0x3C087C, "alpha_ratio": 0x3C08A8, "rect_part": 0x36944C,
    "rect_skip_image": 0x36943C,
}


def f2u(f):
    return struct.unpack("<I", struct.pack("<f", f))[0]


def u2f(u):
    return struct.unpack("<f", struct.pack("<I", u & 0xFFFFFFFF))[0]


def sin_of(a):
    return (((a & 0xFFFFFFFF) * 2654435761 & 0xFFFFFFFF) >> 19) - 4096


class Gen:
    def __init__(self, data, blks, rng):
        self.data, self.rng = data, rng
        self.field = [b for b in blks if b[0] == DATA + 0x10000] or blks
        self.blks = blks

    def mem_read(self, a, n):
        if DATA <= a < DATA + len(self.data):
            return self.data[a - DATA:a - DATA + n]
        if SYN <= a < SYN + 0xC00:
            return self.syn[a - SYN:a - SYN + n]
        raise ValueError(hex(a))

    def flt(self, kind):
        r = self.rng
        if kind == "screen":
            return r.choice((320.0, 640.0, 192.0, 384.0, 100.0, 0.0, r.uniform(0, 700)))
        if kind == "fine":
            return r.choice((0.0, 0.0, 0.5, 15.75, -3.25, r.uniform(-40, 40), r.uniform(-3e9, 3e9)))
        if kind == "scale":
            return r.choice((1.0, 1.0, 1.0, 2.0, 0.5, 1.25, r.uniform(0.1, 4)))
        if kind == "depth":
            return r.choice((0.0, 100.0, 500.0, 1000.0, r.uniform(-200, 2000)))
        return r.uniform(-1000, 1000)

    def case(self):
        r = self.rng
        self.syn = emu_anm.syn_block(r)
        v = {}
        v["screen_w"], v["screen_h"] = self.flt("screen"), self.flt("screen")
        v["mode3d"] = r.choice((0, 0, 0, 1, 1, 2))
        v["fl_flags"] = r.choice((0, 0, 0, 2, r.randrange(256)))
        v["shake_x"], v["shake_y"] = r.choice((0, 0, 3, -4, r.randrange(-20, 20))), r.choice((0, 0, 2, r.randrange(-20, 20)))
        v["bits"] = [r.choice((0, 0, 0xFFFFFFFF, r.getrandbits(32))) for _ in range(2)]
        v["map_w"], v["map_h"] = r.choice((1, 2, 8, 16, r.randrange(1, 17))), r.choice((1, 4, 8, 16, r.randrange(1, 17)))
        if r.random() < 0.03:
            v["map_w"] = 0
        v["layers"] = r.choice((0, 1, 2, 3, 4, 4))
        v["fine_x"], v["fine_y"] = self.flt("fine"), self.flt("fine")
        v["scale"] = [self.flt("scale") for _ in range(3)]
        v["f8ac"], v["f8bc"], v["f9d4"] = self.flt("depth"), self.flt("depth"), self.flt("depth")
        v["f8c8"], v["fa00"], v["fa14"] = (r.choice((0, 64, 128, r.randrange(-500, 500))), r.randrange(0, 4096),
                                         r.choice((4096, 4096, 2048, 8192, r.randrange(0, 20000))))
        v["fc58"] = r.choice((255, 255, 128, 100, 1, 0, r.randrange(256)))
        slot = r.choice((0, 1, 5, 31, 32, 33, 63, r.randrange(64)))
        # the chara record
        rec = [0] * 50
        layer = r.choice((-1, 0, 0, 1, 2, 3, 4, 5)) if v["layers"] else r.choice((-1, 0, 1))
        rec[0x04 // 4] = r.choice((-1, 0, 3, 7, 12))
        rec[0x08 // 4] = layer
        mw, mh = max(1, v["map_w"]), v["map_h"]
        rec[0x0C // 4] = r.choice((0, mw - 1, mw, -1, r.randrange(0, mw)))
        rec[0x10 // 4] = r.choice((0, mh - 1, mh, -1, r.randrange(0, mh)))
        rec[0x14 // 4] = r.choice((0, 0, 8, 15, 16, 32, -5, r.randrange(-40, 60)))
        rec[0x34 // 4] = r.choice((0, 0, 4, -8, r.randrange(-40, 40)))
        rec[0x38 // 4] = r.choice((0, 0, 4, -8, r.randrange(-40, 40)))
        rec[0x48 // 4] = r.choice((0xC00, 0xC08, 0xC20, 0xC28, r.getrandbits(16)))
        rec[0x50 // 4] = slot
        scroll = [r.choice((0, 0, 32, 320, r.randrange(-500, 1000))) for _ in range(6)]
        sy = [r.choice((0, 0, 32, 192, r.randrange(-500, 1000))) for _ in range(6)]
        li = max(0, min(layer, 5))
        rec[0x54 // 4] = scroll[li] + r.choice((0, 16, 300, 700, -400, r.randrange(-200, 900)))
        rec[0x58 // 4] = sy[li] + r.choice((0, 16, 180, 400, -300, r.randrange(-200, 600)))
        rec[0x6C // 4] = r.choice((255, 255, 128, 0, 300, -1, r.randrange(256)))
        # the arena
        ar = bytearray(ARENA)
        struct.pack_into("<50i", ar, REC - A, *rec)
        for k in range(4):
            lr = LAYERS - A + 0x28 * k
            ar[lr + 0] = r.choice((0, 1, 1, 1))
            ar[lr + 2] = r.choice((0, 1, 1))
            ar[lr + 3] = r.choice((0, 0, 1))
            ar[lr + 4] = r.choice((0, 0, 1))
            struct.pack_into("<QQ", ar, lr + 0x10, CHIPS + 0x300 * k, 0)
            struct.pack_into("<Q", ar, lr + 0x20, CHIPS + 0x300 * k + 0x200)
            for i in range(256):
                struct.pack_into("<H", ar, CHIPS - A + 0x300 * k + 2 * i, r.choice((0, 1, 0x105, 0x1FF, r.randrange(0x200))))
                ar[CHIPS - A + 0x300 * k + 0x200 + i] = r.choice((0, 0, 0, 5, 9, 10, r.randrange(19)))
        for i in range(6):
            struct.pack_into("<ii", ar, SCROLL - A - 0x30 + 0x30 * i, scroll[(i - 1) % 6], sy[(i - 1) % 6])
        struct.pack_into("<QQ", ar, CHIP_TOP - A, CHIP_2ND, CHIP_2ND + 0x800)
        recs = [r.choice((0, 0, 0x40, 0x100, 0x140, r.getrandbits(16))) for _ in range(8)]
        for i, fl in enumerate(recs):
            struct.pack_into("<iii", ar, CHIP_REC - A + 16 * i, 0, 0, fl)
        for i in range(512):
            struct.pack_into("<Q", ar, CHIP_2ND - A + 8 * i, CHIP_REC + 16 * r.randrange(8))
        for t in range(8):
            struct.pack_into("<i", ar, TEX - A + 0x80 * t + 4, r.choice((0, 1, 1, 64)))
            ar[TEX - A + 0x80 * t + 0x64] = r.choice((0, 1))
        for lst in (LIST1, LIST2):
            for i in range(8):
                struct.pack_into("<Q", ar, lst - A + 8 * i, r.choice((0, TEX + 0x80 * r.randrange(8), TEX)))
        ar[SYN - A:SYN - A + 0xC00] = self.syn
        ar[FCONST - A + 0x58] = v["fc58"]
        # the animators
        anms = []
        for which in range(2):
            a = bytearray(r.getrandbits(8) for _ in range(0xF0))
            buf, off = (SYN, 0) if r.random() < 0.25 else r.choice(self.field if r.random() < 0.8 else self.blks)
            rec_b, cnt, _imax = emu_anm.rec_of(self.mem_read, buf, off)
            a[0xA0:0xE8] = rec_b
            lst = r.choice((LIST1, LIST1, LIST2, 0)) if which == 0 else LIST2
            struct.pack_into("<Q", a, 0x28, lst)
            # (SetAnimeData _MALLOCs the list with its count: no list means count 0)
            struct.pack_into("<i", a, 0x30, r.choice((0, 1, 2, 8, 3, -1)) if lst else r.choice((0, -1)))
            struct.pack_into("<i", a, 0x84, r.choice((0, 1, cnt - 1, r.randrange(cnt), cnt, -1)))
            anms.append(bytes(a))
        u3 = [r.choice((0.0, 100.0, 192.0, 384.0, -20.0, r.uniform(-500, 900))) for _ in range(3)]
        u4 = [r.choice((0.0, 1.0, r.uniform(-1000, 3000))) for _ in range(4)]
        words = [r.choice((384.0, 768.0, 0.0, r.uniform(-100, 900))), r.choice((1.0, 2.0, 1.5)),
                 r.choice((1.0, 2.0, 1.5, -1.0, 0.0))]
        ops = []
        for _ in range(r.choice((1, 1, 2, 3))):
            op = r.choice([0] * 3 + [1, 2, 2] + [3] * 5 + [4] + [5] * 10)
            g = [0] * 6
            if op == 0:
                g[0] = r.choice((0, 1, -1, 2, 5, r.randrange(0, 40)))
            elif op == 2:
                g[0] = r.choice((layer, 0, 1, 2, 3, -1))
                g[1] = r.choice((rec[0x58 // 4], r.randrange(-400, 800)))
            elif op == 3:
                g[0], g[1] = r.randrange(-300, 900), r.randrange(-300, 600)
                g[2] = r.choice((255, 128, 0, -3, r.randrange(256)))
                g[3] = r.choice((0, 0, 1, 1, 2))
                g[4] = r.choice((0, 0, MATRIX))
            elif op == 4:
                g[0], g[1], g[2] = r.randrange(-300, 900), r.randrange(-300, 600), r.choice((255, 7, -5, r.randrange(256)))
            elif op == 5:
                g[4] = r.choice((0, 0, MATRIX))
            ops.append((op, g))
        return {"v": v, "rec": rec, "slot": slot, "arena": bytes(ar), "anm": anms, "u3": u3, "u4": u4,
                "words": words, "ops": ops}


def directed(data, blks):
    """Fixed hand-built cases for the rare paths (their templates from a seeded stream of their own)."""
    rng = random.Random(92092)
    gen = Gen(data, blks, rng)
    out = []

    def tweak(c, **kw):
        c["v"].update(kw.get("v", {}))
        for off, val in kw.get("rec", {}).items():
            c["rec"][off // 4] = val
        ar = bytearray(c["arena"])
        struct.pack_into("<50i", ar, REC - A, *c["rec"])
        for off, b in kw.get("arena", {}).items():
            ar[off:off + len(b)] = b
        c["arena"] = bytes(ar)
        if "ops" in kw:
            c["ops"] = kw["ops"]
        return c

    # (1) mode 1 (a chip with flag 0x100, height < 16): both scissored passes (line > 0) and the first only.
    for k in range(40):
        c = gen.case()
        lay = k % 4
        cx, cy = 0, 0
        lr = LAYERS - A + 0x28 * lay
        arena = {lr + 2: b"\x01", CHIPS - A + 0x300 * lay + 0x200: bytes([10])}
        c = tweak(c, v={"layers": 4, "map_w": 4, "map_h": 4, "screen_w": 4000.0, "screen_h": 4000.0,
                        "mode3d": k % 3 == 0 and 1 or 0},
                  rec={0x08: lay, 0x0C: cx, 0x10: cy, 0x14: k % 16, 0x04: 3}, arena=arena,
                  ops=[(5, [0, 0, 0, 0, MATRIX if k % 5 == 0 else 0, 0])])
        c["words"] = [384.0, 1.0, 1.0] if k % 2 else [0.0, 1.0, 1.0]
        c["u3"] = [10.0, 100.0 + k, 0.0]
        out.append(c)
    # (2) a looping layer whose chara is off the left / right edge: the copy one span over (kept / replaced).
    for k in range(40):
        c = gen.case()
        lay = k % 4
        lr = LAYERS - A + 0x28 * lay
        c = tweak(c, v={"layers": 4, "map_w": 8, "screen_w": 320.0, "fine_x": 0.0},
                  rec={0x08: lay, 0x54: (-300 - 7 * k) if k % 2 else (500 + 9 * k)},
                  arena={lr + 3: b"\x01"}, ops=[(5, [0] * 6)])
        out.append(c)
    # (3) the chip flag 0x40 hides the chara (the attribute byte's effect 5 = 0x40, and the chip's own flags).
    for k in range(120):
        c = gen.case()
        lay = k % 4
        lr = LAYERS - A + 0x28 * lay
        arena = {lr + 2: bytes([k % 2]), CHIPS - A + 0x300 * lay + 0x200: bytes([5 if k % 2 else 0])}
        if not k % 2:
            arena[CHIP_REC - A + 8] = struct.pack("<i", 0x40)
            arena[CHIP_2ND - A] = struct.pack("<Q", CHIP_REC)
            arena[CHIPS - A + 0x300 * lay] = struct.pack("<H", 0)
            arena[lr] = b"\x01"
        c = tweak(c, v={"layers": 4, "map_w": 4, "map_h": 4, "screen_w": 4000.0, "screen_h": 4000.0},
                  rec={0x08: lay, 0x0C: 0, 0x10: 0}, arena=arena, ops=[(5, [0] * 6)])
        out.append(c)
    # (4) Get3DAnimeAlphaOfPosition inside the fade band, on a looping layer and not.
    for k in range(30):
        c = gen.case()
        lay = k % 4
        lr = LAYERS - A + 0x28 * lay
        c = tweak(c, v={"layers": 4, "screen_h": 384.0, "fa14": 4096, "f8c8": 0, "map_h": 8},
                  arena={lr + 4: bytes([k % 2]), SCROLL - A + 0x30 * lay + 4: struct.pack("<i", 0)},
                  ops=[(2, [lay, -60 + 3 * k, 0, 0, 0, 0])])
        out.append(c)
    return out


def write_cases(path, data, effect, cases):
    with open(path, "wb") as f:
        f.write(b"FDR1" + struct.pack("<I", len(data)) + data + struct.pack("<19I", *effect))
        f.write(struct.pack("<I", len(cases)))
        for c in cases:
            v = c["v"]
            f.write(struct.pack("<ffiBiiIIiiiffffffffiiiB", v["screen_w"], v["screen_h"], v["mode3d"], v["fl_flags"],
                                v["shake_x"], v["shake_y"], v["bits"][0], v["bits"][1], v["map_w"], v["map_h"],
                                v["layers"], v["fine_x"], v["fine_y"], *v["scale"], v["f8ac"], v["f8bc"], v["f9d4"],
                                v["f8c8"], v["fa00"], v["fa14"], v["fc58"]))
            f.write(struct.pack("<50i", *c["rec"]) + struct.pack("<i", c["slot"]) + c["anm"][0] + c["anm"][1])
            f.write(c["arena"])
            f.write(struct.pack("<3f4f3f", *c["u3"], *c["u4"], *c["words"]))
            f.write(struct.pack("<I", len(c["ops"])))
            for op, g in c["ops"]:
                f.write(struct.pack("<I6i", op, *[(x - (1 << 32) if x >= 1 << 31 else x) for x in
                                                  [(y & 0xFFFFFFFF) for y in g]]))


def field_image(c):
    v = c["v"]
    b = bytearray(FSIZE)
    struct.pack_into("<ff", b, 0xC, v["screen_w"], v["screen_h"])
    struct.pack_into("<i", b, 0xAF0, v["mode3d"])
    b[0xDA78] = v["fl_flags"]
    struct.pack_into("<ii", b, 0xDA88, v["shake_x"], v["shake_y"])
    struct.pack_into("<Q", b, 0xDAF0, CHIP_TOP)
    struct.pack_into("<II", b, 0xDAA4, *v["bits"])
    struct.pack_into("<Q", b, 0xDBA8, SCROLL)
    struct.pack_into("<fff", b, 0xDBC4, *v["scale"])
    struct.pack_into("<ii", b, 0xDC18, v["map_w"], v["map_h"])
    struct.pack_into("<i", b, 0xDC38, v["layers"])
    struct.pack_into("<Q", b, 0xDC40, LAYERS)
    struct.pack_into("<f", b, 0xF8AC, v["f8ac"])
    struct.pack_into("<f", b, 0xF8BC, v["f8bc"])
    struct.pack_into("<f", b, 0xF9D4, v["f9d4"])
    struct.pack_into("<i", b, 0xF8C8, v["f8c8"])
    struct.pack_into("<i", b, 0xFA00, v["fa00"])
    struct.pack_into("<i", b, 0xFA14, v["fa14"])
    struct.pack_into("<ff", b, 0xFC14, v["fine_x"], v["fine_y"])
    s = c["slot"]
    b[0x3E68 + 0xF0 * s:0x3E68 + 0xF0 * (s + 1)] = c["anm"][0]
    b[0x9D80 + 0xF0 * s:0x9D80 + 0xF0 * (s + 1)] = c["anm"][1]
    return bytes(b)


def read_port(f, nops):
    res = []
    for _ in range(nops):
        ret = struct.unpack("<4I", f.read(16))
        n = struct.unpack("<I", f.read(4))[0]
        res.append((ret, [struct.unpack("<13I", f.read(52)) for _ in range(n)]))
    return res, f.read(0xF0), f.read(0xF0)


def main():
    so, obb_path, cases_bin = sys.argv[1:4]
    n_cases = int(sys.argv[4]) if len(sys.argv) > 4 else 4000
    seed = int(sys.argv[5]) if len(sys.argv) > 5 else 92
    data, files = emu_anm.load_data(obb_path)
    blks = emu_anm.blocks(data, files)
    e = emu_core.Emu(so)
    e.uc.mem_map(F, 0x20000)
    e.uc.mem_map(DATA, emu_anm.DATA_SIZE)
    e.uc.mem_write(DATA, data)
    eff_tab = struct.unpack("<Q", e.uc.mem_read(EFFECT_GOT, 8))[0]
    effect = struct.unpack("<19I", e.uc.mem_read(eff_tab, 76))
    e.w64(emu_core.GAME + 0x44C90, FCONST)
    low = []
    e.uc.hook_add(UC_HOOK_MEM_READ, lambda uc, acc, ad, sz, v, _: low.append(ad), begin=0, end=0xFFF)
    st = {"log": [], "u3": [0.0] * 3, "u4": [0.0] * 4}
    rs = lambda r: e.uc.reg_read(r) & 0xFFFFFFFF  # noqa: E731

    def g(kind, *w):
        st["log"].append(tuple([kind] + [x & 0xFFFFFFFF for x in w] + [0] * (12 - len(w))))
        return 0

    def vec(a, n):
        return [struct.unpack("<I", e.uc.mem_read(a + 4 * i, 4))[0] for i in range(n)]

    def ret_floats(vals):
        for reg, x in zip((UC_ARM64_REG_S0, UC_ARM64_REG_S1, UC_ARM64_REG_S2, UC_ARM64_REG_S3), vals):
            e.uc.reg_write(reg, f2u(x))
        return 0

    def anm_draw(m):
        a = m.arg(0)
        if m.arg(1) != GFX:
            raise RuntimeError("MtxAnmCtrl::Draw gfx %x" % m.arg(1))
        w = vec(a + 0x48, 3) + vec(a + 0x64, 1)
        return g(15, a & 0xFFFFFFFF, a >> 32, *w)

    def sin(m):
        a = m.arg(0) & 0xFFFFFFFF
        g(16, a)
        return sin_of(a) & 0xFFFFFFFF

    MG = "_ZN13MtxGraphics3D"
    e.hook(e.syms[MG + "10PushMatrixEv"], lambda m: g(1))
    e.hook(e.syms[MG + "9PopMatrixEv"], lambda m: g(2))
    e.hook(e.syms[MG + "9TranslateEfff"], lambda m: g(3, rs(UC_ARM64_REG_S0), rs(UC_ARM64_REG_S1), rs(UC_ARM64_REG_S2)))
    e.hook(e.syms[MG + "5ScaleEffff"], lambda m: g(6, rs(UC_ARM64_REG_S0), rs(UC_ARM64_REG_S1), rs(UC_ARM64_REG_S2),
                                                   rs(UC_ARM64_REG_S3)))
    e.hook(e.syms[MG + "18SetTransposeMatrixEfffR8matrix44"],
           lambda m: g(8, rs(UC_ARM64_REG_S0), rs(UC_ARM64_REG_S1), rs(UC_ARM64_REG_S2), m.arg(1), m.arg(1) >> 32))
    e.hook(e.syms[MG + "11BindTextureER10MtxTexture"], lambda m: g(9, m.arg(1), m.arg(1) >> 32))
    e.hook(e.syms["_ZN10MtxTexture20SetInterpolateFilterENS_18INTERPOLATE_FILTERES0_"],
           lambda m: g(10, m.arg(0), m.arg(0) >> 32, m.arg(1), m.arg(2)))
    e.hook(e.syms[MG + "9UnProjectER7vector3"], lambda m: (g(11, *vec(m.arg(1), 3)), ret_floats(st["u3"]))[1])
    e.hook(e.syms[MG + "15UnProjectRatio1ER7vector3"], lambda m: (g(12, *vec(m.arg(1), 3)), ret_floats(st["u4"]))[1])
    e.hook(e.syms[MG + "10SetScissorEiiii"], lambda m: g(13, m.arg(1), m.arg(2), m.arg(3), m.arg(4)))
    e.hook(e.syms[MG + "12ResetScissorEv"], lambda m: g(14))
    e.hook(e.syms["_ZN10MtxAnmCtrl4DrawER13MtxGraphics3D"], anm_draw)
    e.hook(e.syms["_Z14Micro3DApp_sini"], sin)
    hits_at = {k: 0 for k in GATES}
    for key, addr in GATES.items():
        e.uc.hook_add(UC_HOOK_CODE, lambda uc, ad, s, k: hits_at.__setitem__(k, hits_at[k] + 1), key, begin=addr,
                      end=addr)
    hits_at["chip_hidden"] = 0  # the tbnz at 0x3c02b8 taken (flag 0x40)

    def hidden(uc, ad, s, _):
        if uc.reg_read(UC_ARM64_REG_X8) & 0x40:
            hits_at["chip_hidden"] += 1
    e.uc.hook_add(UC_HOOK_CODE, hidden, None, begin=0x3C02B8, end=0x3C02B8)
    cov = set()
    for lo, hi in RANGES.values():
        e.uc.hook_add(UC_HOOK_CODE, lambda uc, ad, s, _: cov.add(ad), begin=lo, end=hi - 4)

    rng = random.Random(seed)
    gen = Gen(data, blks, rng)
    cases = [gen.case() for _ in range(n_cases)] + directed(data, blks)
    canary = os.environ.get("EMU_CANARY")
    td = tempfile.mkdtemp(prefix="emu_fdraw")
    cin, cout = os.path.join(td, "cases.bin"), os.path.join(td, "out.bin")
    write_cases(cin, data, effect, cases)
    r = subprocess.run([cases_bin] + (["--canary"] if canary else []) + [cin, cout], capture_output=True, text=True)
    os.unlink(cin)
    if r.returncode:
        print("emu_fdraw: fdraw_cases failed (%d): %s" % (r.returncode, r.stderr.strip()[-400:]))
        return 1
    pf = open(cout, "rb")
    bad = nops = 0
    for ci, c in enumerate(cases):
        img = field_image(c)
        e.uc.mem_write(F, img)
        e.uc.mem_write(A, c["arena"])
        e.uc.mem_write(GFX + 0x4CC, struct.pack("<f", c["words"][0]))
        e.uc.mem_write(GFX + 0x5B4, struct.pack("<ff", c["words"][1], c["words"][2]))
        st["u3"], st["u4"] = c["u3"], c["u4"]
        emu_res = []
        for op, a in c["ops"]:
            st["log"] = []
            low.clear()
            sym = e.syms[SYM[op]]
            m = a[4] | (a[5] << 32)
            if op == 0:
                e.call(sym, F + 0x3E68 + 0xF0 * c["slot"] + 0xA0, a[0])
                ret = tuple(rs(x) for x in (UC_ARM64_REG_S0, UC_ARM64_REG_S1, UC_ARM64_REG_S2, UC_ARM64_REG_S3))
            elif op == 1:
                ret = (e.call(sym, F, REC) & 1, 0, 0, 0)
            elif op == 2:
                ret = (e.call(sym, F, a[0], 0, a[1]) & 0xFFFFFFFF, 0, 0, 0)
            elif op == 3:
                e.uc.reg_write(UC_ARM64_REG_X6, a[2] & 0xFFFFFFFF)
                e.uc.reg_write(UC_ARM64_REG_X7, a[3] & 0xFFFFFFFF)
                e.uc.mem_write(emu_core.STACK - 0x1000, struct.pack("<Q", m))
                e.call(sym, F, GFX, REC, a[0], a[1], 0x5A5A)
                ret = (0, 0, 0, 0)
            elif op == 4:
                e.call(sym, F, GFX, REC, a[0], a[1], a[2])
                ret = (0, 0, 0, 0)
            else:
                e.call(sym, F, GFX, REC, m)
                ret = (0, 0, 0, 0)
            if low:
                print("emu_fdraw: case %d op %d read below 0x1000: [0x%x]" % (ci, op, low[0]))
                return 1
            emu_res.append((ret, list(st["log"])))
            nops += 1
        port, pa1, pa2 = read_port(pf, len(c["ops"]))
        s = c["slot"]
        m1, m2 = 0x3E68 + 0xF0 * s, 0x9D80 + 0xF0 * s
        after = bytes(e.uc.mem_read(F, FSIZE))
        for k, ((er, el), (pr, pl)) in enumerate(zip(emu_res, port)):
            if tuple(er) != tuple(pr) or [tuple(x) for x in el] != [tuple(x) for x in pl]:
                bad += 1
                if bad <= 8:
                    print("MISMATCH case %d op %d (%d): ret %s / %s, log %d / %d calls" %
                          (ci, k, c["ops"][k][0], [hex(x) for x in er], [hex(x) for x in pr], len(el), len(pl)))
                    for x, y in zip(el, pl):
                        if tuple(x) != tuple(y):
                            print("   emu  %s\n   port %s" % (x, y))
                            break
        if after[m1:m1 + 0xF0] != pa1 or after[m2:m2 + 0xF0] != pa2:
            bad += 1
            if bad <= 8:
                print("MISMATCH case %d animators" % ci)
        rest_a = after[:m1] + after[m1 + 0xF0:m2] + after[m2 + 0xF0:]
        rest_b = img[:m1] + img[m1 + 0xF0:m2] + img[m2 + 0xF0:]
        if rest_a != rest_b or bytes(e.uc.mem_read(A, ARENA)) != c["arena"]:
            bad += 1
            if bad <= 8:
                print("MISMATCH case %d: the original wrote outside the animators" % ci)
    os.unlink(cout)
    for name, (lo, hi) in RANGES.items():
        n = (hi - lo) // 4
        dead = [x for x in DEAD if lo <= x < hi]
        missed = [x for x in range(lo, hi, 4) if x not in cov and x not in DEAD]
        print("emu_fdraw: coverage %-26s %d / %d instructions%s%s" %
              (name, n - len(missed) - len(dead), n - len(dead), " + %d dead" % len(dead) if dead else "",
               " (not run: %s)" % " ".join("0x%x" % x for x in missed[:12]) if missed else ""))
    for k, v in hits_at.items():
        print("emu_fdraw: %s %d" % (k, v))
    print("emu_fdraw: %d cases (%d directed), %d operations, %d mismatches" %
          (len(cases), len(cases) - n_cases, nops, bad))
    if canary:
        return 0 if bad else 1
    full = all(not [x for x in range(lo, hi, 4) if x not in cov and x not in DEAD] for lo, hi in RANGES.values())
    return 0 if bad == 0 and full else 1


if __name__ == "__main__":
    sys.exit(main())
