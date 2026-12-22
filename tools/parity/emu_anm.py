#!/usr/bin/env python3
"""emu_anm.py -- Milestone 91: the animation player (game/mtx_anm.cpp) against libjniproxy.so under unicorn.

Verified: MtxAnmCtrl::Initialize / Finalize / Release / SetAnimeData (both) / CopyAnimeData / SetParentData /
SetImageList / SetAnimeID / Exec / Draw, MtxAnmManager::Exec, MtxAnmData::Initialize / SetData (both) /
CalcLoopFrame / CalcFrameIndex / Draw, MtxObjCtrl::Initialize / UpdateParam / Exec / Draw, MtxObjManager::Exec /
IsObjMoving, color4f::ToRGBA, color4b::Mul, vector3::Add.

Both sides share one address space: the arena at BASE (0x3000 bytes: the work objects 0x0..0x1000, the _MALLOC bump
heap 0x1000..0x2000, 16 MtxTexture records at 0x2000, a synthetic anime block at 0x2400) and the data area at DATA
(the real btlanm_sp.dat, field_anm.dat and sysanm.dat from main.obb, at DATA + 0 / 0x10000 / 0x20000). Each case is
an arena image and 1..8 ops; compared: each op's return value and MtxGraphics3D call log (PushMatrix, PopMatrix,
Translate, Flip, RotateRad (the axis must be the vector at 0x318034), Scale, DrawImageEx), the _MALLOC / _FREE log and
the whole arena afterwards. Reads below 0x1000 fail the run.

Random cases come from the seeded stream; the rare paths are fixed directed cases (DIRECTED, outside the stream).
Canary: anm_cases --canary (MtxObjCtrl drops the facing -> flip copy) must mismatch.

usage: emu_anm.py <libjniproxy.so> <main.obb> <anm_cases> [n_cases] [seed]
"""
import os
import random
import struct
import subprocess
import sys
import tempfile

import emu_core
import obb
from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ
from unicorn.arm64_const import (UC_ARM64_REG_X6, UC_ARM64_REG_X7, UC_ARM64_REG_S0, UC_ARM64_REG_S1,
                                 UC_ARM64_REG_S2, UC_ARM64_REG_S3, UC_ARM64_REG_S4, UC_ARM64_REG_S5,
                                 UC_ARM64_REG_S6, UC_ARM64_REG_S7)

BASE, DATA = 0x60000000, 0x61000000
ARENA, DATA_SIZE = 0x3000, 0x30000
HEAP, HEAP_END = BASE + 0x1000, BASE + 0x2000
TEX, SYN = BASE + 0x2000, BASE + 0x2400
ANM = [BASE + 0x100 * k for k in range(4)]
OBJ = [BASE + 0x400, BASE + 0x5C0]
DREC = [BASE + 0x780, BASE + 0x7D0]
COL, COL2, VEC, VEC2 = BASE + 0x820, BASE + 0x830, BASE + 0x840, BASE + 0x850
MGR_A, MGR_O = BASE + 0x860, BASE + 0x868
IMG = BASE + 0x880
GFX = 0x20000000
AXIS = 0x318034
FILES = (("btlanm_sp.dat", 0), ("field_anm.dat", 0x10000), ("sysanm.dat", 0x20000))

R = lambda a, b: (a, b)  # noqa: E731
RANGES = {
    "AnmInitialize": R(0x369800, 0x369878), "AnmFinalize": R(0x369878, 0x369914), "AnmRelease": R(0x369914, 0x3699B0),
    "AnmSetAnimeData": R(0x3699B0, 0x369AEC), "AnmSetAnimeDataD": R(0x369AEC, 0x369BE8),
    "AnmCopyAnimeData": R(0x369BE8, 0x369DB0), "AnmSetParentData": R(0x369DB0, 0x369E68),
    "AnmSetImageList": R(0x369E68, 0x369EF0), "AnmSetAnimeID": R(0x369EF0, 0x369EF8), "AnmExec": R(0x369EF8, 0x369F14),
    "AnmDraw": R(0x369F14, 0x36A0A4), "AnmManagerExec": R(0x36A0A4, 0x36A0DC),
    "AnmDataInitialize": R(0x368D54, 0x368D70), "AnmDataSetData": R(0x368D70, 0x368DC8),
    "AnmDataSetDataRef": R(0x368DC8, 0x368E04), "AnmDataDraw": R(0x368E04, 0x3691EC),
    "AnmDataCalcLoopFrame": R(0x3691EC, 0x369278), "AnmDataCalcFrameIndex": R(0x369278, 0x3692D8),
    "ObjInitialize": R(0x376758, 0x3767DC), "ObjUpdateParam": R(0x3768FC, 0x37695C), "ObjExec": R(0x37695C, 0x376A58),
    "ObjDraw": R(0x376A58, 0x376CD8), "ObjManagerExec": R(0x376D5C, 0x376D98),
    "ObjManagerIsMoving": R(0x376DE0, 0x376E14), "Color4fToRGBA": R(0x3676B8, 0x36770C),
    "Color4bMul": R(0x3672EC, 0x3673C8), "Vector3Add": R(0x363D58, 0x363D7C),
}
# Proven dead: the three __stack_chk_fail calls (the guard word is read back from the same TLS slot, unchanged).
DEAD = {0x36A0A0, 0x3691E8, 0x376CD4}
OPS = {  # op -> (symbol, kind)
    0: "_ZN10MtxAnmCtrl10InitializeEv", 1: "_ZN10MtxAnmCtrl8FinalizeEv", 2: "_ZN10MtxAnmCtrl7ReleaseEv",
    3: "_ZN10MtxAnmCtrl12SetAnimeDataEPci", 4: "_ZN10MtxAnmCtrl12SetAnimeDataEP10MtxAnmData",
    5: "_ZN10MtxAnmCtrl13CopyAnimeDataEPS_", 6: "_ZN10MtxAnmCtrl13SetParentDataEPS_",
    7: "_ZN10MtxAnmCtrl12SetImageListEiP10MtxTexture", 8: "_ZN10MtxAnmCtrl10SetAnimeIDEi",
    9: "_ZN10MtxAnmCtrl4ExecEv", 10: "_ZN10MtxAnmCtrl4DrawER13MtxGraphics3D", 11: "_ZN13MtxAnmManager4ExecEv",
    12: "_ZN10MtxObjCtrl10InitializeEv", 13: "_ZN10MtxObjCtrl11UpdateParamEv", 14: "_ZN10MtxObjCtrl4ExecEv",
    15: "_ZN10MtxObjCtrl4DrawER13MtxGraphics3D", 16: "_ZN13MtxObjManager4ExecEv",
    17: "_ZN13MtxObjManager11IsObjMovingEv", 18: "_ZN10MtxAnmData10InitializeEv", 19: "_ZN10MtxAnmData7SetDataEPci",
    20: "_ZN10MtxAnmData7SetDataERS_", 21: "_ZN10MtxAnmData13CalcLoopFrameEii",
    22: "_ZN10MtxAnmData14CalcFrameIndexEii", 23: "_ZN10MtxAnmData4DrawER13MtxGraphics3DPP10MtxTextureiiR7vector3ii",
    24: "_ZN7color4f6ToRGBAEv", 25: "_ZN7color4b3MulERKS_", 26: "_ZN7vector33AddERS_",
}
RET32 = {21, 22, 24}  # w0 results
RET1 = {17}           # bool results


def f2u(f):
    return struct.unpack("<I", struct.pack("<f", f))[0]


def u2f(u):
    return struct.unpack("<f", struct.pack("<I", u & 0xFFFFFFFF))[0]


# ---------------------------------------------------------------------------------------------------------------
# Data: the real anime files and their blocks.

def load_data(obb_path):
    o = obb.Obb(obb_path)
    data = bytearray(DATA_SIZE)
    for name, off in FILES:
        d = o.read(name)
        data[off:off + len(d)] = d
    return bytes(data), [(name, off, len(o.read(name))) for name, off in FILES]


def valid_block(data, at, limit):
    if at < 0 or at + 24 > limit:
        return False
    offs = struct.unpack_from("<6i", data, at)
    if not all(0 < x < limit - at for x in offs):
        return False
    cnt, cells, imax = struct.unpack_from("<Ihh", data, at + offs[0])
    return 0 < cnt < 512 and 0 < cells < 4096 and 0 <= imax < 64


def blocks(data, files):
    """(buf, off) pairs SetAnimeData accepts: the files' block tables and their sub-tables."""
    out = []
    for _name, base, size in files:
        cnt = struct.unpack_from("<I", data, base)[0]
        if not 0 < cnt < 4096:
            continue
        for i in range(cnt):
            b = struct.unpack_from("<i", data, base + 4 + 4 * i)[0]
            if valid_block(data, base + b, base + size):
                out.append((DATA + base, b))
            sub = base + b
            if 0 <= b < size - 8:
                c2 = struct.unpack_from("<I", data, sub)[0]
                if 0 < c2 < 512 and sub + 4 + 4 * c2 <= base + size:
                    for j in range(c2):
                        o2 = struct.unpack_from("<i", data, sub + 4 + 4 * j)[0]
                        if valid_block(data, sub + o2, base + size):
                            out.append((DATA + sub, o2))
    return out


def rec_of(mem_read, buf, off):
    """MtxAnmData::SetData's 0x48-byte record (Python mirror, for the generator's initial images)."""
    blk = buf + off
    o = struct.unpack("<6i", mem_read(blk, 24))
    hdr = blk + o[0]
    cnt, cells, imax = struct.unpack("<Ihh", mem_read(hdr, 8))
    r = struct.pack("<QIiiI", blk, cnt, cells, imax, 0) + struct.pack("<Q", hdr + 8)
    r += b"".join(struct.pack("<Q", blk + x) for x in o[1:])
    assert len(r) == 0x48
    return r, cnt, imax


# ---------------------------------------------------------------------------------------------------------------
# The generator.

def syn_block(rng):
    """A synthetic anime block at SYN (edge values: empty loops, negative durations, out-of-range cells / images)."""
    b = bytearray(0xC00)
    ncell, nanim, imax = rng.randrange(1, 9), rng.randrange(1, 5), rng.randrange(0, 5)
    o_hdr, o_cell, o_anim, o_loop, o_frame, o_part = 0x18, 0x20, 0x70, 0xB0, 0x100, 0x1A0
    struct.pack_into("<6i", b, 0, o_hdr, o_cell, o_anim, o_loop, o_frame, o_part)
    struct.pack_into("<Ihh", b, o_hdr, nanim, ncell, imax)
    for c in range(ncell):
        struct.pack_into("<5h", b, o_cell + 10 * c, rng.choice((0, 0, 1, imax, imax + 1, -1, rng.randrange(0, 5))),
                         rng.randrange(0, 256), rng.randrange(0, 256), rng.randrange(1, 64), rng.randrange(1, 64))
    nf = nl = 0
    for k in range(nanim):
        fc, lc = rng.choice((0, 1, 2, 3, 5)), rng.choice((0, 0, 1, 2, 3))
        fc, lc = min(fc, 20 - nf), min(lc, 12 - nl)
        struct.pack_into("<4i", b, o_anim + 16 * k, fc, nf, lc, nl)
        nf += fc
        nl += lc
    for i in range(12):
        s = rng.choice((0, 0, 2, 5, rng.randrange(-5, 30)))
        struct.pack_into("<3h", b, o_loop + 6 * i, s, s + rng.choice((0, -1, 1, 4, 10, rng.randrange(-3, 20))),
                         rng.choice((0, 0, -1, 1, 8, 30, rng.randrange(-3, 60))))
    npart = 0
    for i in range(20):
        pc = rng.choice((0, 1, 1, 2, 3))
        pc = min(pc, 40 - npart)
        struct.pack_into("<hhi", b, o_frame + 8 * i, rng.choice((1, 2, 3, 4, 8, 0, -1, rng.randrange(-3, 12))), pc,
                         npart)
        npart += pc
    for i in range(40):
        struct.pack_into("<hhhhhh", b, o_part + 20 * i, rng.choice((0, 1, ncell - 1, ncell, -1, rng.randrange(0, 9))),
                         rng.randrange(-40, 40), rng.randrange(-40, 40), 1, 1, rng.choice((0, 0, 1, 2, 3)))
        b[o_part + 20 * i + 12:o_part + 20 * i + 16] = bytes(rng.choice((255, 255, 128, 0, rng.randrange(256)))
                                                             for _ in range(4))
        struct.pack_into("<f", b, o_part + 20 * i + 16, rng.choice((0.0, 0.0, 90.0, -45.0, rng.uniform(-360, 360))))
    return bytes(b)


def rnd_float(rng, kind="any"):
    if kind == "frame":
        return rng.choice((0.0, 0.5, 1.0, 3.0, 7.9, 12.0, 40.0, -1.0, -0.5, rng.uniform(0, 300), rng.uniform(-20, 400),
                           float(rng.randrange(0, 500))))
    if kind == "unit":
        return rng.choice((0.0, 1.0, 1.0, 0.5, 0.25, 1.5, -0.2, rng.uniform(0, 1), rng.uniform(-0.5, 2)))
    if kind == "pos":
        return rng.choice((0.0, -0.0, 1.0, 100.0, 320.0, -64.0, 490.0, rng.uniform(-700, 700),
                           float(rng.randrange(-700, 700))))
    return rng.choice((0.0, 1.0, -1.0, 2.0, rng.uniform(-1000, 1000)))


class Gen:
    def __init__(self, data, blks, rng):
        self.data, self.blks, self.rng = data, blks, rng

    def mem_read(self, a, n):
        if DATA <= a and a + n <= DATA + DATA_SIZE:
            return self.data[a - DATA:a - DATA + n]
        if SYN <= a and a + n <= BASE + ARENA:
            return self.syn[a - SYN:a - SYN + n]
        raise ValueError("read outside data %x" % a)

    def pick_block(self):
        rng = self.rng
        if rng.random() < 0.25:
            return SYN, 0
        return rng.choice(self.blks)

    def rec(self):
        buf, off = self.pick_block()
        return rec_of(self.mem_read, buf, off)

    def anm(self, arena, at, plain=False):
        rng = self.rng
        a = bytearray(rng.getrandbits(8) for _ in range(0xF0))
        # the reset template, then the fields the cases vary
        st = {0x28: struct.pack("<Q", 0), 0x30: struct.pack("<i", 0)}
        for off, v in st.items():
            a[off:off + len(v)] = v
        a[0x19] = rng.choice((0, 1, 1))
        a[0x1A] = rng.choice((0, 1, 1, 1))
        a[0x1E] = rng.choice((0, 1, 1, 1, 2))
        a[0x20] = rng.choice((0, 0, 0, 0, 1, 1, 2, 0xFF))
        if rng.random() < 0.6:
            n = rng.choice((0, 1, 2, 4, 8, -1))
            a[0x28:0x30] = struct.pack("<Q", IMG)
            a[0x30:0x34] = struct.pack("<i", n)
        for off, kind in ((0x38, "pos"), (0x3C, "pos"), (0x40, "pos"), (0x44, "pos"), (0x48, "pos"), (0x4C, "pos"),
                          (0x50, "pos"), (0x54, "pos"), (0x58, "pos"), (0x5C, "pos"), (0x68, "unit"), (0x6C, "unit"),
                          (0x70, "unit"), (0x74, "any"), (0x78, "unit"), (0x7C, "unit"), (0x80, "unit"),
                          (0x88, "frame"), (0x90, "any"), (0x94, "unit")):
            struct.pack_into("<f", a, off, rnd_float(rng, kind))
        struct.pack_into("<i", a, 0x60, rng.choice((0, 0, 1, 2, 3, -1)))
        struct.pack_into("<I", a, 0x64, rng.choice((0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFF80, 0x80808080,
                                                     rng.getrandbits(32))))
        if plain or rng.random() < 0.8:
            r, cnt, _imax = self.rec()
            a[0xA0:0xE8] = r
            # (an animator with anime data always has its image list: MtxAnmData::Draw reads it unchecked)
            a[0x28:0x30] = struct.pack("<Q", IMG)
            a[0x30:0x34] = struct.pack("<i", rng.choice((0, 1, 2, 4, 8)))
            a[0xB4] = rng.choice((0, 0, 0, 1))
            struct.pack_into("<i", a, 0x84, rng.choice((0, 0, 1, 2, 3, cnt - 1, cnt, rng.randrange(0, max(cnt, 1)), -1)))
            struct.pack_into("<i", a, 0x8C, rng.choice((-1, -1, -1, 0, rng.randrange(0, max(cnt, 1)), -5)))
        else:
            a[0xA0:0xE8] = bytes(0x48)
            struct.pack_into("<i", a, 0x84, rng.randrange(-1, 5))
            struct.pack_into("<i", a, 0x8C, rng.choice((-1, 0, 2)))
        a[8:16] = bytes(8)  # (the manager's next pointer: set by the list setup)
        arena[at - BASE:at - BASE + 0xF0] = a

    def obj(self, arena, at):
        rng = self.rng
        o = bytearray(rng.getrandbits(8) for _ in range(0x1B8))
        arena[at - BASE:at - BASE + 0x1B8] = o
        self.anm(arena, at + 0x70)
        o = arena[at - BASE:at - BASE + 0x1B8]
        o[0x19] = rng.choice((0, 1, 1, 1))
        o[0x1A] = rng.choice((0, 1, 1, 1))
        for off, kind in ((0x28, "pos"), (0x2C, "pos"), (0x30, "pos"), (0x34, "pos"), (0x38, "pos"), (0x3C, "pos"),
                          (0x44, "unit"), (0x48, "unit"), (0x4C, "unit"), (0x50, "unit"), (0x54, "any"), (0x58, "unit"),
                          (0x5C, "unit"), (0x60, "unit"), (0x184, "pos"), (0x188, "pos"), (0x18C, "pos"),
                          (0x190, "pos"), (0x194, "pos"), (0x198, "pos")):
            struct.pack_into("<f", o, off, rnd_float(rng, kind))
        struct.pack_into("<i", o, 0x40, rng.choice((0, 0, 1, 1, 2, -1, rng.getrandbits(31))))
        struct.pack_into("<i", o, 0x174, rng.choice((0, 0, 0, 1, 2, 3, 4, 7, rng.getrandbits(31))))
        o[0x178] = rng.choice((0, 0, 1, 1, 2))
        steps = rng.choice((0, 1, 2, 6, 12, 20, -1, rng.randrange(0, 40)))
        struct.pack_into("<i", o, 0x180, steps)
        struct.pack_into("<i", o, 0x17C, rng.choice((0, steps, steps - 1, max(steps, 0) // 2, rng.randrange(0, 40))))
        struct.pack_into("<i", o, 0x19C, rng.choice((-1, -1, 0, 1, 8, 9, 13, rng.randrange(-3, 20))))
        struct.pack_into("<i", o, 0x1B0, rng.choice((0, 1, 2, 3, 4, 5, rng.randrange(0, 1000), -7)))
        o[8:16] = bytes(8)
        arena[at - BASE:at - BASE + 0x1B8] = o

    def case(self):
        rng = self.rng
        arena = bytearray(ARENA)
        self.syn = syn_block(rng)
        arena[SYN - BASE:SYN - BASE + len(self.syn)] = self.syn
        for t in range(16):  # MtxTexture records: +4 (the image's id / loaded flag)
            struct.pack_into("<I", arena, TEX - BASE + 0x40 * t + 4, rng.choice((1, 1, 1, 0, rng.getrandbits(32))))
        for k in range(8):
            struct.pack_into("<Q", arena, IMG - BASE + 8 * k, rng.choice((TEX + 0x40 * k, TEX + 0x40 * k, 0,
                                                                         TEX + 0x40 * rng.randrange(16))))
        for at in ANM:
            self.anm(arena, at)
        for at in OBJ:
            self.obj(arena, at)
        self.dcount = {}
        for at in DREC:
            r, self.dcount[at], _i = self.rec()
            arena[at - BASE:at - BASE + 0x48] = r
            arena[at - BASE + 0x14] = rng.choice((0, 0, 1))
        for at in (COL, COL2):
            for k in range(4):
                struct.pack_into("<f", arena, at - BASE + 4 * k, rnd_float(rng, "unit"))
            if rng.random() < 0.5:
                arena[at - BASE:at - BASE + 4] = bytes(rng.getrandbits(8) for _ in range(4))
        for at in (VEC, VEC2):
            for k in range(3):
                struct.pack_into("<f", arena, at - BASE + 4 * k, rnd_float(rng, "pos"))
        # the managers' lists: a random subset of the animators / objects, linked by +8
        for mgr, pool in ((MGR_A, ANM + [o + 0x70 for o in OBJ]), (MGR_O, OBJ)):
            members = [p for p in pool if rng.random() < 0.7]
            rng.shuffle(members)
            struct.pack_into("<Q", arena, mgr - BASE, members[0] if members else 0)
            for i, p in enumerate(members):
                struct.pack_into("<Q", arena, p - BASE + 8, members[i + 1] if i + 1 < len(members) else 0)
        ops = []
        for _ in range(rng.randrange(1, 9)):
            op, g = self.op()
            ops.append((op, g))
            if op == 18:  # (a cleared record is set again before the loop / frame reads, which have no NULL check)
                b = self.pick_block()
                ops.append((19, [g[0], b[0], b[1], 0, 0, 0, 0, 0]))
                self.dcount[g[0]] = rec_of(self.mem_read, b[0], b[1])[1]
        return {"arena": bytes(arena), "ops": ops}

    def op(self):
        rng = self.rng
        anms = ANM + [o + 0x70 for o in OBJ]
        op = rng.choice([0, 1, 2] + [3] * 4 + [4, 4, 5, 5, 5, 6, 6] + [7] * 4 + [8] * 3 + [9] * 3 + [10] * 8 +
                        [11] * 2 + [12, 13] + [14] * 8 + [15] * 8 + [16] * 2 + [17] * 2 + [18, 19, 19, 20] +
                        [21] * 4 + [22] * 4 + [23] * 8 + [24] * 2 + [25] * 2 + [26])
        g = [0] * 8
        if op in (0, 1, 2, 9, 10):
            g[0] = rng.choice(anms)
        elif op == 3:
            g[0] = rng.choice(anms)
            g[1], g[2] = rng.choice((self.pick_block(), self.pick_block(), (0, 0)))
        elif op == 4:
            g[0], g[1] = rng.choice(anms), rng.choice(DREC + [0])
        elif op in (5, 6):
            g[0] = rng.choice(anms)
            g[1] = rng.choice([a for a in anms if a != g[0]] + [0])
        elif op == 7:
            g[0] = rng.choice(anms)
            g[1] = rng.choice((0, 0, 1, 2, 3, 7, -1, rng.randrange(-2, 12))) & 0xFFFFFFFF
            g[2] = rng.choice((TEX, TEX + 0x40 * rng.randrange(16), 0))
        elif op == 8:
            g[0] = rng.choice(anms)
            g[1] = rng.choice((0, 1, 8, 9, 13, -1, rng.randrange(0, 40))) & 0xFFFFFFFF
        elif op == 11:
            g[0] = MGR_A
        elif op in (12, 13, 14, 15):
            g[0] = rng.choice(OBJ)
        elif op in (16, 17):
            g[0] = MGR_O
        elif op == 18:
            g[0] = rng.choice(DREC)
        elif op == 19:
            g[0] = rng.choice(DREC)
            g[1], g[2] = self.pick_block()
            self.dcount[g[0]] = rec_of(self.mem_read, g[1], g[2])[1]
        elif op == 20:
            g[0] = rng.choice(DREC)
            g[1] = [d for d in DREC if d != g[0]][0]
            self.dcount[g[0]] = self.dcount[g[1]]
        elif op in (21, 22, 23):
            # the record must stay valid: write a fresh one by the op's own SetData first (op 19)
            g[0] = rng.choice(DREC)
            g[1] = IMG
            g[2] = rng.choice((0, 0, 1, 2, 3, rng.randrange(0, 6))) & 0xFFFFFFFF
            g[3] = rng.choice((0, 1, 2, 3, 5, 8, 12, 20, 33, 60, 100, -1, -5, rng.randrange(0, 400),
                               rng.randrange(-50, 2000))) & 0xFFFFFFFF
            if op == 23:
                g[4] = rng.choice((VEC, VEC2))
                g[5] = rng.choice((0, 0, 1, 2, -1)) & 0xFFFFFFFF
                g[6] = rng.choice((0xFFFFFFFF, 0xFFFFFFFF, 0x80808080, 0xFF0000FF, rng.getrandbits(32)))
                g[2] = rng.choice((0, 1, 2, 3, -1, -2, 6, rng.randrange(0, 8))) & 0xFFFFFFFF
            else:  # (no bounds check on the anime index: keep it inside the record's count)
                g[1], g[2] = rng.randrange(0, self.dcount[g[0]]), g[3]
                g[3] = 0
        elif op == 24:
            g[0] = rng.choice((COL, COL2))
        elif op == 25:
            g[0], g[1] = COL, COL2
        elif op == 26:
            g[0], g[1] = VEC, VEC2
        return (op, g)


def directed(data, blks):
    """Fixed hand-built cases for the rare paths (no rng draws decide them; the template arena comes from a seeded
    stream of its own)."""
    rng = random.Random(91091)
    gen = Gen(data, blks, rng)
    out = []
    # (1) SetImageList on a type-1 animator with no list (the one-entry _MALLOC) and with one; on type 0 with no list.
    for k in range(6):
        c = gen.case()
        ar = bytearray(c["arena"])
        a = ANM[k % 4]
        ar[a - BASE + 0x20] = 1 if k < 4 else 0
        ar[a - BASE + 0x28:a - BASE + 0x30] = struct.pack("<Q", 0 if k % 2 == 0 else IMG)
        if k >= 4 and k % 2 == 0:  # (type 0 with no list: no anime data either)
            ar[a - BASE + 0xA0:a - BASE + 0xE8] = bytes(0x48)
        c["arena"] = bytes(ar)
        c["ops"] = [(7, [a, k % 3, TEX + 0x40 * k, 0, 0, 0, 0, 0]), (10, [a] + [0] * 7)]
        out.append(c)
    # (2) MtxObjCtrl::Draw with each after-image count 1..3 and each tick phase (the quarter / half alpha picks).
    for n in (1, 2, 3):
        for t in range(4):
            c = gen.case()
            ar = bytearray(c["arena"])
            o = OBJ[t % 2]
            struct.pack_into("<i", ar, o - BASE + 0x174, n)
            struct.pack_into("<i", ar, o - BASE + 0x1B0, t)
            ar[o - BASE + 0x70 + 0x1E] = 1
            c["arena"] = bytes(ar)
            c["ops"] = [(15, [o] + [0] * 7), (14, [o] + [0] * 7), (15, [o] + [0] * 7)]
            out.append(c)
    # (3) a move that ends: the anime after the move (+0x19c >= 0) and none (-1); the last step's lerp.
    for k in range(8):
        c = gen.case()
        ar = bytearray(c["arena"])
        o = OBJ[k % 2]
        ar[o - BASE + 0x1A] = 1
        ar[o - BASE + 0x178] = 1
        struct.pack_into("<iii", ar, o - BASE + 0x17C, 2 + k % 2, 3, 0)
        struct.pack_into("<i", ar, o - BASE + 0x19C, -1 if k >= 6 else k + 8)
        c["arena"] = bytes(ar)
        c["ops"] = [(14, [o] + [0] * 7)] * 3 + [(17, [MGR_O] + [0] * 7)]
        out.append(c)
    # (4) the half-texel flag (+0x14) on MtxAnmData::Draw, a forced id (+0x8c >= 0), the type-1 image draw.
    for k in range(8):
        c = gen.case()
        ar = bytearray(c["arena"])
        d = DREC[k % 2]
        ar[d - BASE + 0x14] = 1
        a = ANM[k % 4]
        if k % 2:
            struct.pack_into("<i", ar, a - BASE + 0x8C, 0)
        if k >= 4:
            ar[a - BASE + 0x20] = 1
            ar[a - BASE + 0x1E] = 1
            ar[a - BASE + 0x28:a - BASE + 0x30] = struct.pack("<Q", IMG)
            struct.pack_into("<Q", ar, IMG - BASE, TEX + 0x40 * k)
            struct.pack_into("<I", ar, TEX - BASE + 0x40 * k + 4, 1)
        c["arena"] = bytes(ar)
        c["ops"] = [(23, [d, IMG, 0, k * 3, VEC, k % 2, 0xFFFFFFFF if k < 2 else 0x80808080, 0]),
                    (10, [a] + [0] * 7)]
        out.append(c)
    return out


# ---------------------------------------------------------------------------------------------------------------
# The emulator side.

def write_cases(path, data, cases):
    with open(path, "wb") as f:
        f.write(b"ANM1" + struct.pack("<I", len(data)) + data + struct.pack("<I", len(cases)))
        for c in cases:
            f.write(struct.pack("<I", 1) + struct.pack("<II", 0, ARENA) + c["arena"])
            f.write(struct.pack("<I", len(c["ops"])))
            for op, g in c["ops"]:
                f.write(struct.pack("<I8Q", op, *[x & 0xFFFFFFFFFFFFFFFF for x in g]))


def read_port(f, nops):
    res = []
    for _ in range(nops):
        ret = struct.unpack("<Q", f.read(8))[0]
        n = struct.unpack("<I", f.read(4))[0]
        log = [struct.unpack("<13I", f.read(52)) for _ in range(n)]
        res.append((ret, log))
    nh = struct.unpack("<I", f.read(4))[0]
    heap = [struct.unpack("<IQ", f.read(12)) for _ in range(nh)]
    arena = f.read(ARENA)
    return res, heap, arena


def main():
    so, obb_path, cases_bin = sys.argv[1:4]
    n_cases = int(sys.argv[4]) if len(sys.argv) > 4 else 4000
    seed = int(sys.argv[5]) if len(sys.argv) > 5 else 91
    data, files = load_data(obb_path)
    blks = blocks(data, files)
    e = emu_core.Emu(so)
    e.uc.mem_map(BASE, 0x4000)
    e.uc.mem_map(DATA, DATA_SIZE)
    e.uc.mem_write(DATA, data)
    low = []
    e.uc.hook_add(UC_HOOK_MEM_READ, lambda uc, acc, ad, sz, v, _: low.append(ad), begin=0, end=0xFFF)
    st = {"log": [], "heap": [], "hp": HEAP}
    rs = lambda r: e.uc.reg_read(r) & 0xFFFFFFFF  # noqa: E731

    def g(kind, *w):
        st["log"].append(tuple([kind] + [x & 0xFFFFFFFF for x in w] + [0] * (12 - len(w))))
        return 0
    MG = "_ZN13MtxGraphics3D"
    e.hook(e.syms[MG + "10PushMatrixEv"], lambda m: g(1))
    e.hook(e.syms[MG + "9PopMatrixEv"], lambda m: g(2))
    e.hook(e.syms[MG + "9TranslateEfff"], lambda m: g(3, rs(UC_ARM64_REG_S0), rs(UC_ARM64_REG_S1), rs(UC_ARM64_REG_S2)))
    e.hook(e.syms[MG + "4FlipEi"], lambda m: g(4, m.arg(1)))

    def rot(m):
        if m.arg(1) != AXIS:
            raise RuntimeError("RotateRad axis %x" % m.arg(1))
        return g(5, rs(UC_ARM64_REG_S0))
    e.hook(e.syms[MG + "9RotateRadERK7vector3f"], rot)
    e.hook(e.syms[MG + "5ScaleEffff"], lambda m: g(6, rs(UC_ARM64_REG_S0), rs(UC_ARM64_REG_S1), rs(UC_ARM64_REG_S2),
                                                   rs(UC_ARM64_REG_S3)))
    e.hook(e.syms[MG + "11DrawImageExER10MtxTextureffffffffiii"],
           lambda m: g(7, m.arg(1), *[rs(r) for r in (UC_ARM64_REG_S0, UC_ARM64_REG_S1, UC_ARM64_REG_S2,
                                                       UC_ARM64_REG_S3, UC_ARM64_REG_S4, UC_ARM64_REG_S5,
                                                       UC_ARM64_REG_S6, UC_ARM64_REG_S7)],
                       m.arg(2), m.arg(3), m.arg(4)))

    def malloc(m):
        n = m.arg(0) & 0xFFFFFFFF
        n = n - (1 << 32) if n >> 31 else n
        size = 1 if n < 1 else n
        a = 0
        if n >= 0 and st["hp"] + ((size + 15) & ~15) <= HEAP_END:
            a = st["hp"]
            st["hp"] += (size + 15) & ~15
        st["heap"].append((1, a))
        return a

    def free(m):
        st["heap"].append((2, m.arg(0)))
        return 0
    e.hook(e.syms["_Z7_MALLOCi"], malloc)
    e.hook(e.syms["_Z5_FREEPv"], free)
    e.hook(e.syms["_Z17setMemoryListTypei"], lambda m: 0)
    e.hook(e.syms["_Z19resetMemoryListTypev"], lambda m: 0)
    at_hits = {"move_end_anime": 0, "move_step": 0, "type1_draw": 0, "loop_wrap": 0, "draw_loop_wrap": 0,
               "half_texel": 0, "color_mul": 0}
    for addr, key in ((0x376A28, "move_end_anime"), (0x3769D8, "move_step"), (0x369FFC, "type1_draw"),
                      (0x36922C, "loop_wrap"), (0x368EA0, "draw_loop_wrap"), (0x368FA0, "half_texel"),
                      (0x3690A0, "color_mul")):
        e.uc.hook_add(UC_HOOK_CODE, lambda uc, ad, s, k: at_hits.__setitem__(k, at_hits[k] + 1), key, begin=addr,
                      end=addr)
    cov = set()
    for lo, hi in RANGES.values():
        e.uc.hook_add(UC_HOOK_CODE, lambda uc, ad, s, _: cov.add(ad), begin=lo, end=hi - 4)

    rng = random.Random(seed)
    gen = Gen(data, blks, rng)
    cases = [gen.case() for _ in range(n_cases)] + directed(data, blks)
    canary = os.environ.get("EMU_CANARY")
    td = tempfile.mkdtemp(prefix="emu_anm")
    cin, cout = os.path.join(td, "cases.bin"), os.path.join(td, "out.bin")
    write_cases(cin, data, cases)
    r = subprocess.run([cases_bin] + (["--canary"] if canary else []) + [cin, cout], capture_output=True, text=True)
    if r.returncode:
        print("emu_anm: anm_cases failed (%d): %s" % (r.returncode, r.stderr.strip()[-400:]))
        return 1
    pf = open(cout, "rb")
    bad = nops = 0
    hits = {"draw_parts": 0, "after_images": 0, "move_end_anime": 0, "move_step": 0, "list_copy": 0,
            "type1_draw": 0, "loop_wrap": 0}
    for ci, c in enumerate(cases):
        e.uc.mem_write(BASE, c["arena"])
        st["hp"] = HEAP
        st["heap"] = []
        emu_res = []
        for op, a in c["ops"]:
            st["log"] = []
            low.clear()
            sym = e.syms[OPS[op]]
            if op == 23:
                e.uc.reg_write(UC_ARM64_REG_X6, a[5] & 0xFFFFFFFFFFFFFFFF)
                e.uc.reg_write(UC_ARM64_REG_X7, a[6] & 0xFFFFFFFFFFFFFFFF)
                ret = e.call(sym, a[0], GFX, a[1], a[2], a[3], a[4])
            elif op in (10, 15):
                ret = e.call(sym, a[0], GFX)
            elif op in (21, 22):
                ret = e.call(sym, a[0], a[1], a[2])
            else:
                ret = e.call(sym, *a[:3])
            if low:
                print("emu_anm: case %d op %d read below 0x1000: [0x%x]" % (ci, op, low[0]))
                return 1
            if op in RET32:
                ret &= 0xFFFFFFFF
            elif op in RET1:
                ret &= 1
            else:
                ret = 0
            emu_res.append((ret, list(st["log"])))
            nops += 1
            if op in (10, 15, 23) and any(x[0] == 7 for x in st["log"]):
                hits["draw_parts"] += 1
            if op == 15 and sum(1 for x in st["log"] if x[0] == 1) > 2:
                hits["after_images"] += 1
        port, heap, arena = read_port(pf, len(c["ops"]))
        emu_arena = bytes(e.uc.mem_read(BASE, ARENA))
        for k, ((er, el), (pr, pl)) in enumerate(zip(emu_res, port)):
            if er != pr or [tuple(x) for x in el] != [tuple(x) for x in pl]:
                bad += 1
                if bad <= 8:
                    print("MISMATCH case %d op %d (%d): ret %x / %x, log %d / %d calls" %
                          (ci, k, c["ops"][k][0], er, pr, len(el), len(pl)))
                    for x, y in zip(el, pl):
                        if tuple(x) != tuple(y):
                            print("   emu  %s\n   port %s" % (x, y))
                            break
        if [tuple(x) for x in st["heap"]] != [tuple(x) for x in heap]:
            bad += 1
            if bad <= 8:
                print("MISMATCH case %d heap log %s / %s" % (ci, st["heap"], heap))
        if emu_arena != arena:
            bad += 1
            if bad <= 8:
                diff = [i for i in range(ARENA) if emu_arena[i] != arena[i]]
                print("MISMATCH case %d arena: %d bytes differ, first +0x%x (emu %02x port %02x) ops %s" %
                      (ci, len(diff), diff[0], emu_arena[diff[0]], arena[diff[0]], [o for o, _ in c["ops"]]))
        if any(h[0] == 1 for h in st["heap"]) and any(op == 5 for op, _ in c["ops"]):
            hits["list_copy"] += 1
    hits.update(at_hits)
    total_bad = bad
    for name, (lo, hi) in RANGES.items():
        n = (hi - lo) // 4
        dead = [a for a in DEAD if lo <= a < hi]
        missed = [a for a in range(lo, hi, 4) if a not in cov and a not in DEAD]
        print("emu_anm: coverage %-24s %d / %d instructions%s%s" %
              (name, n - len(missed) - len(dead), n - len(dead), " + %d dead" % len(dead) if dead else "",
               " (not run: %s)" % " ".join("0x%x" % a for a in missed[:12]) if missed else ""))
    for k, v in hits.items():
        print("emu_anm: %s %d" % (k, v))
    print("emu_anm: %d cases (%d directed), %d operations, %d mismatches" %
          (len(cases), len(cases) - n_cases, nops, total_bad))
    if canary:
        return 0 if total_bad else 1
    full = all(not [a for a in range(lo, hi, 4) if a not in cov and a not in DEAD] for lo, hi in RANGES.values())
    return 0 if total_bad == 0 and full else 1


if __name__ == "__main__":
    sys.exit(main())
