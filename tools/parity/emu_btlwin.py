#!/usr/bin/env python3
"""emu_btlwin.py -- the battle's windows, status marks, background, tints and target steps (game/battle_windows.cpp, M112).

Runs the original functions under unicorn on random and directed cases and compares with the port (btlwin_cases): every draw
leaf in order with its arguments (floats as bits, texts hashed), the result, the BattleClass image and the sprite objects.
Leaves: 7 / 8 SetColor (gfx / no gfx), 9 FillRect, 10 DrawWindow, 11 / 12 DrawString, 13 DrawIcon, 14 DrawValueString, 16
DrawBorderWindow (all nine arguments), 17 GetIconRect, 18 GetIconSize, 19 stringWidth, 20 DrawStringMultiLine, 21
DrawBtlStatusAnime, 22 DrawImageEx, 23 MtxEfcCtrl::Draw, 30 / 31 KeyTrigger / KeyRepeat, 32 ReserveSE.
Cases where the original would follow a NULL it never meets (no acting member's list, no sprite object) are not built.

usage: emu_btlwin.py <libjniproxy.so> <main.obb> <btlwin_cases> [cases] [seed] [--canary]
EMU_OPS=a,b runs only those ops; EMU_MISSING=1 lists the instructions not run. Exit 1 on a mismatch or a range not full.
"""
import os
import random
import struct
import subprocess
import sys
import tempfile

import emu_core
import obb as obbmod
from unicorn.arm64_const import (UC_ARM64_REG_LR, UC_ARM64_REG_S0, UC_ARM64_REG_SP, UC_ARM64_REG_X0, UC_ARM64_REG_X6,
                                 UC_ARM64_REG_X7)

G = emu_core.GAME
B = G + 0x44D90
ACT0, ACT, BSIZE, ASIZE, OSIZE, NCALLS = 0x1A8, 0x840, 0x8BD0, 0x2000, 13 * 0x100, 2400
P = "EP13MtxGraphics3D"
C = "_ZN11BattleClass"
# op: name, symbol or address, [ranges], weight
OPS = {
    1: ("DrawPlayerParamWindow", C + "21DrawPlayerParamWindow" + P, [(0x387F48, 0x388654), (0x3968CC, 0x396D14)], 6),
    2: ("DrawPlayerParamWindowTargetMode", C + "31DrawPlayerParamWindowTargetMode" + P, [(0x38778C, 0x387BC0), (0x396DE4, 0x396EE4)], 6),
    3: ("DrawSkillInfoWindow", C + "19DrawSkillInfoWindow" + P, [(0x387BC0, 0x387F48)], 6),
    4: ("BattleScaduleWinDraw", C + "20BattleScaduleWinDraw" + P, [(0x3888A8, 0x388D48)], 4),
    5: ("StatusDispDraw", C + "14StatusDispDraw" + P, [(0x386F3C, 0x387204)], 4),
    6: ("DrawBtlBg", C + "9DrawBtlBg" + P, [(0x386D64, 0x386F18)], 3),
    7: ("ScreenEffectDraw", C + "16ScreenEffectDrawEP13MtxGraphics3DPiiiii", [(0x387204, 0x387360)], 3),
    8: ("TopMessageDraw", C + "14TopMessageDraw" + P, [(0x387360, 0x3874CC)], 2),
    9: ("DrawEnemyParamWindow", C + "20DrawEnemyParamWindow" + P, [(0x388654, 0x388740), (0x39E274, 0x39E418)], 4),
    10: ("DrawPlayerErrorStatusIcon", 0x396D38, [(0x396D38, 0x396DE4)], 1),
    11: ("MovePlayerTargetCursor", 0x397450, [(0x397450, 0x3976C0)], 6),
    12: ("MoveEnemyTargetCursor", 0x3976C0, [(0x3976C0, 0x397850)], 4),
    13: ("GetCursorMove", 0x3959A4, [(0x3959A4, 0x395AD8)], 2),
    14: ("CalcYuukouTarget", 0x39E154, [(0x39E154, 0x39E274)], 3),
    15: ("SetTargetBuf_Atk", 0x39DE80, [(0x39DE80, 0x39DF18)], 1),
    16: ("SetTargetBuf_Refrec", 0x39DF18, [(0x39DF18, 0x39DFF0)], 2),
    17: ("SetTargetBuf_Last", 0x39DFF0, [(0x39DFF0, 0x39E0E8)], 2),
    18: ("BSC_SetDrawFlag(int)", 0x3AACDC, [(0x3AACDC, 0x3AADF4)], 2),
    19: ("BSC_SetDrawFlag(act)", 0x3AB968, [(0x3AB968, 0x3AB980)], 1),
    20: ("ScreenEffectExec", 0x386CD0, [(0x386CD0, 0x386D64)], 2),
    21: ("IsMagicStatusIconDraw", 0x396D14, [(0x396D14, 0x396D38)], 1),
    22: ("IsTargetModeEnable", 0x397A04, [(0x397A04, 0x397A70)], 1),
}
# Never run, with the reason (the code proves it).
DEAD = {0x388650: "__stack_chk_fail", 0x3874C8: "__stack_chk_fail",
        0x39DFE8: "0x39dfdc sets w13 = 0 and w11 is 0 there (it starts at 0 and only grows; < 1 took the branch)"}
MEMBERS, WINS, LISTS, MENU, PARTS, EFC = 0x1000, 0x0, 0x1400, 0x1A00, 0x1BC0, 0x1D00


def shash(b):
    v = 0x811C9DC5
    for ch in b:
        v = ((v ^ ch) * 0x01000193) & 0xFFFFFFFF
    return v & 0x7FFFFFFF


def s32(v):
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v >> 31 else v


def w32(b, o, v):
    struct.pack_into("<I", b, o, v & 0xFFFFFFFF)


def wf(b, o, v):
    struct.pack_into("<f", b, o, v)


def w64(b, o, v):
    struct.pack_into("<Q", b, o, v)


class Gen:
    def __init__(self, arena, objs, real_magic):
        self.arena, self.objs_p, self.real_magic = arena, objs, real_magic

    def case(self, op, i, r):
        """One case: (a1, a2, language, party, ext, battle, arena, objs)."""
        b, ar, ob = bytearray(BSIZE), bytearray(ASIZE), bytearray(OSIZE)
        big = lambda: r.getrandbits(32)  # noqa: E731
        party = r.choice((5, 5, 5, 5, 4, 1, 3)) if op != 1 or i % 40 else 0
        for j in range(13):
            a = ACT0 + j * ACT
            b[a] = r.choice((1, 1, 1, 1, 0))
            w32(b, a + 4, j)
            w64(b, a + 8, self.arena + MEMBERS + (j % 10) * 0x60)
            w32(b, a + 0x10, r.randrange(24) if j < 5 else r.choice((3, 3, 7, 7, 19, 200, 5, 9, 11)))
            w32(b, a + 0x14, (0 if j < 5 else 1) if r.random() < 0.9 else r.choice((0, 1, 2)))
            for o in (0x2C, 0x30, 0x38):
                w32(b, a + o, r.choice((0, 7, 999, 9999, -3, r.randrange(10000))))
            w32(b, a + 0xB4, r.choice((0, 0, 0, 0x40, 0x80, 0x3F, 1 << r.randrange(16), 1 << r.randrange(16), big())))
            w32(b, a + 0xB8, r.choice((0, 0, 1, 2, 0x20, 0x40, 0x80, 0x400, 0x20000, 0xA0, 0x2000000, 1 << r.randrange(32), big())))
            w32(b, a + 0xBC, r.choice((0, 0, 4, 0x100000, 0x200000, 0x80000, 0x300000, big())))
            w32(b, a + 0x138, r.choice((0x10, 0x10, 0x11, 8, 0x20, 0)))
            for o in (0x140, 0x144, 0x14C):
                w32(b, a + o, r.choice((0x20, 0x20, 0x30, 0x10, 0x1F, 0x21)))
            for o in (0x1B0, 0x1B4, 0x1B8, 0x1BC, 0x1C0, 0x1E0):
                w32(b, a + o, r.choice((0, 5, 30, 31, 100)))
            w32(b, a + 0x1CC, r.choice((0, 3, 4, 8, -1, -4, -5, 1)))
            w32(b, a + 0x1F0, r.choice((0, 3, 9, 10, 57, 99, 100, 12, 1234, -15, -5)))
            w32(b, a + 0x220, r.choice((0, 1, 2, -1)))
            w32(b, a + 0x224, r.choice((0, 1 << r.randrange(8), 0x100, 0xFF, r.getrandbits(8))))
            full = r.choice((100, 1000, 3000, 1, 0, 7))
            w32(b, a + 0x408, r.choice((0, full, full + 1, r.randrange(full + 1), -5)))
            w32(b, a + 0x40C, full)
            w32(b, a + 0x410, r.choice((0, 5, 50, 100, 200)))
            w32(b, a + 0x414, r.choice((0, 100, 1, -1)))
            w32(b, a + 0x418, big())
            w32(b, a + 0x46C, big())
            w32(b, a + 0x478, r.choice((0, 1, 2, 3)))
            b[a + 0x504] = r.choice((0, 0, 0, 1))
            b[a + 0x505] = r.choice((0, 1))
            b[a + 0x834] = r.choice((0, 1, 1))
            w32(b, a + 0x838, r.choice((0, 1, 5, -1)))
            w32(b, a + 0x63C, r.choice((r.randrange(0, 400), 100, 200)))
            w32(b, a + 0x640, r.choice((r.randrange(0, 400), 100, 200)))
            w64(b, a + 0x648, self.objs_p + j * 0x100 if op not in (11, 12) or r.random() < 0.9 else 0)
            o = j * 0x100
            ob[o + 0x8E] = r.choice((0, 1, 1, 1))
            w32(ob, o + 0x40, r.getrandbits(3))
            for f in (0xB8, 0xBC):
                wf(ob, o + f, r.choice((r.uniform(-50, 640), 100.5, 1e10, -33.25)) if r.random() < 0.2 else r.uniform(0, 600))
            for f in (0xB0, 0xB4):
                wf(ob, o + f, r.choice((32.0, 48.0, 64.0, r.uniform(0, 200))))
            for f in (0xC4, 0xC8):
                wf(ob, o + f, r.choice((0.0, 0.0, r.uniform(-20, 20))))
        for k in range(10):
            m = MEMBERS + k * 0x60
            ar[m:m + 3] = b"P%d\0" % k
            for q in range(3):
                struct.pack_into("<h", ar, m + 0x4E + 2 * q, r.choice((0, -1, 5, r.randrange(1, 0x280))))
        # The words the draws read.
        w32(b, 0, big() if r.random() < 0.1 else r.randrange(5000))
        b[0x6E0D] = r.choice((0, 1, 1))
        act = r.randrange(5)
        w64(b, 0x6E20, B + ACT0 + act * ACT if r.random() < 0.85 else 0)
        w32(b, 0x7DBC, r.randrange(64))
        w32(b, 0x7DE0, 30)
        w32(b, 0x7DE8, r.choice((0, 0, 4, 0x14, r.getrandbits(8))))
        w32(b, 0x6DE8, r.choice((0, 1, 2, 2, 3)))
        w32(b, 0x6DF0, r.choice((0, 1, 5, 9, 10, 11, 12, -3, 40)))
        w32(b, 0x6E18, r.choice((1, 2, 2, 3, 3, 4, 4, 5, 6, 0)))
        ext = [r.randrange(0, 100) for _ in range(8)]
        ext[2], ext[6], ext[7] = r.choice((54, 100)), r.choice((50, 48, 1, 0)), r.choice((8, 6, 1))
        ext += [r.choice((1, 1, 1, 0)), r.choice((1, 1, 1, 0)), r.choice((1, 1, 1, 0)), r.choice((640, 512, 480, 1)),
                r.choice((320, 384, 276, 7)), 0, 0, 0]
        a1, a2 = act, r.randrange(2)
        if op == 3:
            w64(b, 0x6E50, self.arena + WINS if r.random() < 0.9 or struct.unpack_from("<i", b, 0x6E18)[0] in (4, 5) else 0)
            w64(b, 0x6E68, self.arena + PARTS)
            w64(b, 0x6E70, self.arena + MENU)
            w32(ar, PARTS + 0xB0, r.choice((0, 1, 2, 2, 3, -1)))
            w64(ar, MENU + 0x198, r.choice((0, self.arena + PARTS, self.arena + PARTS, self.arena + PARTS, self.arena + PARTS)))
            w32(ar, PARTS + 8, r.choice((4, 4, 6, 6, 6, 5, 0)))
            for k in range(6):
                w = WINS + k * 0x120
                w32(ar, w + 0xF8, r.choice((0, 1, 2, 3, 3, -1)))
                w64(ar, w + 0xC8, self.arena + LISTS + k * 0x60 if r.random() < 0.9 else 0)
                off = r.choice((0, 5, 0x1E7, 77))
                ar[w + 0xB8] = r.choice((0, 1))
                w32(ar, w + 0xBC, off)
                for q in range(4):
                    w32(ar, LISTS + k * 0x60 + q * 0x18 + 0x10, r.choice((0, -1, off, off, r.randrange(1, 200), r.choice(self.real_magic))))
        elif op == 4:
            w32(b, 0x6E00, r.choice((1, 2, 3, 4, 4, 4, 5, 0x65, 0x66, 0x67, 0x68, 0x69, 0x12C, 100, -1)))
            w32(b, 0x6E04, r.randrange(-1, 5))
            for o in (0x7E04, 0x7E08, 0x7E0C):
                w32(b, o, r.choice((0, 1, 120, 99999, -1)))
            if r.random() < 0.15:
                w64(b, ACT0 + r.randrange(5) * ACT + 8, 0)
        elif op == 6:
            w32(b, 0xE4, r.getrandbits(2))
            w32(b, 0xE8, r.randrange(-12, 13))
            w32(b, 0xEC, r.randrange(-12, 13))
            for o in (0x28, 0x30):
                w64(b, o, r.choice((0, self.arena + EFC + o)))
        elif op == 8:
            t = bytes(0x41 + r.randrange(26) for _ in range(r.choice((0, 3, 12, 40, 68, 70, 72, 90))))
            b[0x7C6D:0x7C6D + len(t) + 1] = t + b"\0"
            w32(b, 0x7D74, r.choice((0, -1, 1, 52, 61, 0x95, r.randrange(1, 200))))
        elif op == 9 and r.random() < 0.4:  # more kinds than the window has lines
            for j in range(5, 13):
                a = ACT0 + j * ACT
                b[a] = 1
                w32(b, a + 0x10, r.choice((j, j, j, 4, -1 if r.random() < 0.1 else 8)))
                w32(b, a + 0xB4, 0)
                w32(b, a + 0xB8, r.choice((0, 0, 0, 0x10000)))
        elif op == 10:
            a2 = r.randrange(-50, 600)
        elif op in (11, 12):
            a1 = r.choice((1, 2, 1, 2, 4, 8)) if op == 12 else r.choice((1, 1, 2, 2, 2, 3))
            if r.random() < 0.1:
                a1 = r.choice((0, 3, 5, 9, -1))
            cur = r.randrange(5) if op == 11 else r.randrange(5, 13)
            if op == 11 and r.random() < 0.5:  # (at the end of the party: the search goes round)
                cur = r.choice((0, 4))
                for j in range(5):
                    w32(b, ACT0 + j * ACT + 0x640, 100 + 30 * j)
            w64(b, 0x7C60, B + ACT0 + cur * ACT)
            if r.random() < 0.3:  # (nobody else there)
                for j in range(13):
                    a = ACT0 + j * ACT
                    if r.random() < 0.8:
                        w32(b, a + 0xB4, 0x80)
                        w32(b, a + 0xB8, 0x400)
            elif r.random() < 0.5:
                for j in range(13):
                    a = ACT0 + j * ACT
                    b[a] = 1
                    w32(b, a + 0xB4, r.choice((0, 0, 0, 0x40)))
                    w32(b, a + 0xB8, r.choice((0, 0, 0, 0x20000)))
            if op == 11 and i % 25 == 0:
                party = 0
        elif op == 13:
            w32(b, 0x6FC4, r.choice((0, 1, 2, 2)))
            masks = (0, 0, 0, 0x10000, 0x10, 0x40000, 0x40, 0x20000, 4, 0x80000, 0x100)
            ext[13], ext[14] = r.choice(masks), r.choice(masks)
        elif op in (14, 15, 16, 17, 18):
            n = r.choice((0, 1, 2, 3, 4, 5, 8, 13, -1))
            w32(b, 0x7F08, n)
            for k in range(13):
                w64(b, 0x7F10 + 8 * k, B + ACT0 + r.randrange(13) * ACT if op != 14 or r.random() < 0.85 else 0)
                w64(b, 0x7F80 + 8 * k, B + ACT0 + r.randrange(13) * ACT)
            for j in range(13):
                a = ACT0 + j * ACT
                if op in (16, 17):
                    b[a + 0xBC] = r.choice((0, 4, 4, 0xFB))
                if op == 14:
                    w32(b, a + 0xB8, r.choice((0, 0, 0x400, 0x800, 0xF3FF)))
            if op == 14 and r.random() < 0.5:
                w32(b, 0x7F08, r.choice((2, 4, 5)))
            b[0x7DF1] = r.choice((0, 2, 0xFD))
            for k in range(0x7E9C, 0x7F08):
                b[k] = r.getrandbits(8)
            if op == 18:
                a1 = r.choice((0, 1, 2, 3, 3, 4, -1))
                w32(b, 0x7E9C, r.choice((0, 1, 3, 5)))
                for k in range(13):
                    w64(b, 0x7EA0 + 8 * k, B + ACT0 + r.randrange(13) * ACT) if k < 12 else None
                e = r.randrange(4)
                w32(b, 0x81C0, e)
                w32(b, 0x81DC + e * 0x2C, r.randrange(13))
                if i % 10 == 0:
                    party = 0
            if op == 17:
                a1 = r.randrange(13)
        elif op == 21:
            a1 = r.choice((0, 29, 30, 31, -5))
        elif op == 22:
            a1 = r.choice((0, 1, 2, 3, 4, 5, 6, -1))
            b[0x7C50] = r.getrandbits(8)
        if op in (6, 7, 20):
            p = 0x50
            w32(b, p, r.choice((0, 1, 2, 2, 3, 6, 7, 0xA, 0xE, 0xF, 0x22, 0x33, 0x20, 0x30, 0x32)))
            for o in (4, 8, 0x1C):
                w32(b, p + o, big())
            for o in (0xC, 0x10):
                w32(b, p + o, r.randrange(256))
            n = r.choice((0, 1, 10, 20))
            w32(b, p + 0x18, n)
            w32(b, p + 0x14, r.choice((0, 1, n, -1, r.randrange(n + 1))))
            w32(b, p + 0x20, r.choice((0, 0, 0, 1, 3, -1)))
            w32(b, p + 0x24, r.choice((2, 4)))
            w32(b, p + 0x28, r.choice((0, 1, 1, 2, 3, -1)))
        return a1, a2, r.choice((0, 1, 2, 2, 5)), party, ext, b, ar, ob


def main():
    av = [a for a in sys.argv[1:] if not a.startswith("--")]
    canary = "--canary" in sys.argv
    so, obb_path, cases_bin = av[:3]
    total = int(av[3]) if len(av) > 3 else 6000
    seed = int(av[4]) if len(av) > 4 else 112
    e = emu_core.Emu(so)
    if e.boot(obb_path) != 1:
        print("emu_btlwin: LoadBootData failed")
        return 1
    gfx, arena, objs_p = e.alloc(0x500), e.alloc(ASIZE), e.alloc(OSIZE)
    tex = {2: e.alloc(0x80), 12: e.alloc(0x80)}
    recs = e.alloc(16 * 0x60)
    party_p = e.r64(0x45CA60)  # g_ActivePartyCount
    st = {"calls": [], "n": 0, "ext": [0] * 16, "user": 0}
    strs = {}

    def string(s):
        if s not in strs:
            strs[s] = e.alloc(len(s) + 1, s.encode() + b"\0")
        return strs[s]

    for i in range(24):
        e.uc.mem_write(G + 0x1A180 + i * 0x4C4, b"N%d\0" % i)

    call = lambda *v: st["calls"].extend(v)  # noqa: E731
    A = lambda i: s32(e.arg(i) if i < 6 else e.uc.reg_read(UC_ARM64_REG_X6 if i == 6 else UC_ARM64_REG_X7))  # noqa: E731
    F = lambda i: s32(e.uc.reg_read(UC_ARM64_REG_S0 + i))  # noqa: E731

    def H(name, fn):
        e.hook(e.syms[name] if isinstance(name, str) else name, fn)

    def rec(code, n, first):
        return lambda emu: (call(code, *[A(first + k) for k in range(n)]), 0)[1]

    def text(i):
        return shash(e.cstr(e.arg(i)).encode("latin-1"))
    GC = "_ZN9GameClass"
    H(GC + "8SetColorEP13MtxGraphics3Di", rec(7, 1, 2))
    H(GC + "8SetColorEi", rec(8, 1, 1))
    H(GC + "8FillRectEiiii", rec(9, 4, 1))
    H(GC + "10DrawWindowEP13MtxGraphics3Diiiii", rec(10, 5, 2))
    H(GC + "10DrawStringEP13MtxGraphics3DPKciii", lambda emu: (call(11, text(2), A(3), A(4), A(5)), 0)[1])
    H(GC + "10DrawStringEPKciii", lambda emu: (call(12, text(1), A(2), A(3), A(4)), 0)[1])
    H(GC + "8DrawIconEP13MtxGraphics3Diffiiii", lambda emu: (call(13, A(2), F(0), F(1), A(3), A(4), A(5), A(6)), 0)[1])
    H(GC + "15DrawValueStringEiiii", rec(14, 4, 1))

    def border(emu):
        sp = e.uc.reg_read(UC_ARM64_REG_SP)
        call(16, *[A(k) for k in range(2, 8)], s32(e.r32(sp)), e.r8(sp + 8))
        return 0
    H(GC + "16DrawBorderWindowEP13MtxGraphics3Diiiiiiib", border)

    def icon_rect(emu):
        call(17, A(1))
        for k in range(4):
            e.w32(e.arg(2 + k), st["ext"][(4 if A(1) == 0x89 else 0) + k])
        return 0
    H(GC + "11GetIconRectEiRiS0_S0_S0_", icon_rect)

    def icon_size(emu):
        call(18, A(1))
        e.w32(e.arg(2), 10 + A(1) % 13)
        e.w32(e.arg(3), 99)
        return 0
    H(GC + "11GetIconSizeEiRiS0_", icon_size)
    H(GC + "11stringWidthEPKc", lambda emu: (call(19, text(1)), 9 * len(e.cstr(e.arg(1))))[1])
    H(GC + "19DrawStringMultiLineEP13MtxGraphics3DPKciiii",
      lambda emu: (call(20, text(2), A(3), A(4), A(5), A(6)), 0)[1])
    H(GC + "18DrawBtlStatusAnimeEP13MtxGraphics3Diiffii", lambda emu: (call(21, A(2), A(3), F(0), F(1), A(4), A(5)), 0)[1])
    H("_Z10GetTexturei", lambda emu: tex[A(0)] if st["ext"][8 if A(0) == 2 else 9] else 0)
    H("_ZN13MtxGraphics3D11DrawImageExEP10MtxTextureffffffffiii" if "_ZN13MtxGraphics3D11DrawImageExEP10MtxTextureffffffffiii" in e.syms
      else next(s for s in e.syms if s.startswith("_ZN13MtxGraphics3D11DrawImageEx")),
      lambda emu: (call(22, 2 if e.arg(1) == tex[2] else 12, *[F(k) for k in range(8)], A(2), A(3), A(4)), 0)[1])
    H(next(s for s in e.syms if s.startswith("_ZN10MtxEfcCtrl4Draw")), lambda emu: (call(23, s32(e.arg(0) - arena)), 0)[1])
    def sprintf(emu):
        fmt = e.cstr(e.arg(1))
        assert fmt == "%d", fmt
        return string("%d" % A(2))
    H(GC + "8_sprintfEPKcz", sprintf)
    H(GC + "16GetSystemMessageEi", lambda emu: string("S%d" % A(1)))

    def member(emu):
        st["user"] = e.arg(1)
        return 0
    H(GC + "13SetUserMemberER13MEMBER_STATUS", member)
    H(GC + "19GetUserMemberStringEi", lambda emu: string("U%d_%d" % (st["user"] - arena, A(1))))

    def record(tag, kind=None):
        def f(emu):
            i = A(1)
            p = recs + (st["n"] % 16) * 0x60
            st["n"] += 1
            e.uc.mem_write(p, bytes(0x60))
            e.w64(p, string("%s%d" % (tag, i)))
            e.w64(p + 8, string("%sT%d" % (tag, i)))
            if kind:
                e.uc.mem_write(p + 0x18, bytes(kind(i)))
            return p
        return f
    magic = e.r64(G + 0x343C0)
    H(GC + "11GetItemDataEi", record("I"))
    H(GC + "10GetMgcDataEi", record("M", lambda i: e.uc.mem_read(magic + i * 0x58 + 0x18, 2)))
    H(GC + "12GetEnemyDataEi", record("E"))
    H(GC + "10KeyTriggerEi", lambda emu: (call(30, A(1)), 1 if st["ext"][13] & A(1) else 0)[1])
    H(GC + "9KeyRepeatEi", lambda emu: (call(31, A(1)), 1 if st["ext"][14] & A(1) else 0)[1])
    H("_ZN14SoundCtrlClass9ReserveSEEi", rec(32, 1, 1))
    seen = set()
    for _n, _s, ranges, _w in OPS.values():
        for lo, hi in ranges:
            e.uc.hook_add(emu_core.UC_HOOK_CODE, lambda uc, a, size, _: seen.add(a), begin=lo, end=hi - 1)
            e.uc.ctl_remove_cache(lo, hi)

    kinds = {}
    for i in range(1, 400):
        kinds.setdefault(e.r8(magic + i * 0x58 + 0x18), []).append(i)
    gen = Gen(arena, objs_p, [x for v in kinds.values() for x in v[:4]])
    keep = {int(x) for x in os.environ["EMU_OPS"].split(",")} if os.environ.get("EMU_OPS") else set(OPS)
    wsum = sum(o[3] for o in OPS.values())
    plan = []
    for op in sorted(keep):
        r = random.Random(seed * 1000 + op)
        plan += [(op, r, i) for i in range(max(60, total * OPS[op][3] // wsum))]
    size = 8 + 4 * NCALLS + BSIZE + OSIZE
    per, bad, done = {}, 0, 0
    with tempfile.TemporaryDirectory() as td:
        boot = os.path.join(td, "boot.dat")
        open(boot, "wb").write(obbmod.Obb(obb_path).read("boot_data.dat"))
        for at in range(0, len(plan), 1500):
            cases = [(op,) + gen.case(op, i, r) for op, r, i in plan[at:at + 1500]]
            cin, cout = os.path.join(td, "in"), os.path.join(td, "out")
            with open(cin, "wb") as f:
                for op, a1, a2, lang, party, ext, b, ar, ob in cases:
                    f.write(struct.pack("<21i", op, a1, a2, lang, party, *ext) + struct.pack("<3Q", B, arena, objs_p))
                    f.write(bytes(ar) + bytes(ob) + bytes(b))
            env = dict(os.environ, EMU_WINDOWS_CANARY="1") if canary else os.environ
            p = subprocess.run([cases_bin, boot, cin, cout], capture_output=True, text=True, env=env)
            if p.returncode:
                print("emu_btlwin: btlwin_cases failed (%d) %s" % (p.returncode, p.stderr[-400:]))
                return 1
            port = open(cout, "rb").read()
            for k, (op, a1, a2, lang, party, ext, b, ar, ob) in enumerate(cases):
                e.uc.mem_write(arena, bytes(ar))
                e.uc.mem_write(objs_p, bytes(ob))
                e.uc.mem_write(B, bytes(b))
                e.w32(party_p, party)
                e.w32(G + 0xC, lang)
                e.w32(tex[12] + 4, ext[10])
                e.w32(tex[12] + 0x38, ext[11])
                e.w32(tex[12] + 0x3C, ext[12])
                st.update(calls=[], ext=ext)
                act = B + ACT0 + a1 * ACT
                fn = OPS[op][1]
                args = {7: (B, gfx, B + 0x50, 1, 2, 3, 4), 10: (B, gfx, act, a2, 77), 11: (B, a1 & 0xFFFFFFFF),
                        12: (B, a1 & 0xFFFFFFFF), 13: (B,), 14: (B,), 15: (B,), 16: (B,), 17: (B, act if a2 else 0),
                        18: (B, a1 & 0xFFFFFFFF, a2), 19: (B, act, a2), 20: (B, B + 0x50), 21: (B, a1 & 0xFFFFFFFF),
                        22: (B, a1 & 0xFFFFFFFF)}.get(op, (B, gfx))
                ret = s32(e.call(fn, *[x & 0xFFFFFFFFFFFFFFFF for x in args]))
                if op not in (11, 12, 13, 14, 21, 22):
                    ret = 0
                o = k * size
                pr, pn = struct.unpack_from("<2i", port, o)
                pc = list(struct.unpack_from("<%di" % min(pn, NCALLS), port, o + 8))
                o += 8 + 4 * NCALLS
                diffs = []
                if pr != ret:
                    diffs.append("result %d want %d" % (pr, ret))
                if pc != st["calls"] or pn > NCALLS:
                    j = next((x for x in range(min(len(pc), len(st["calls"]))) if pc[x] != st["calls"][x]), min(len(pc), len(st["calls"])))
                    diffs.append("calls from %d port %s want %s" % (j, pc[max(0, j - 6):j + 8], st["calls"][max(0, j - 6):j + 8]))
                for name, p0, q in (("battle", port[o:o + BSIZE], bytes(e.uc.mem_read(B, BSIZE))),
                                    ("objs", port[o + BSIZE:o + BSIZE + OSIZE], bytes(e.uc.mem_read(objs_p, OSIZE)))):
                    if p0 != q:
                        diffs.append("%s at %s" % (name, [hex(x) for x in range(len(q)) if p0[x] != q[x]][:12]))
                t = per.setdefault(op, [0, 0, 0])
                t[0] += 1
                t[2] += bool(st["calls"])
                done += 1
                if diffs:
                    t[1] += 1
                    bad += 1
                    if bad <= 8 and not canary:
                        print("emu_btlwin: MISMATCH %s #%d: %s" % (OPS[op][0], k, "; ".join(diffs)))
    short = 0
    for op in sorted(per):
        lo_hi = OPS[op][2]
        want = [x for lo, hi in lo_hi for x in range(lo, hi, 4) if x not in DEAD]
        miss = [hex(x) for x in want if x not in seen]
        short += bool(miss)
        print("emu_btlwin: %-32s %5d cases, %d mismatches, %d with calls, %d / %d instructions%s" %
              (OPS[op][0], per[op][0], per[op][1], per[op][2], len(want) - len(miss), len(want),
               " (not run: %s)" % " ".join(miss[:None if os.environ.get("EMU_MISSING") else 8]) if miss else ""))
    print("emu_btlwin: %d cases, %d mismatches, %d ranges not full" % (done, bad, short))
    if canary:
        return 0 if bad else 1
    return 1 if bad or (short and not os.environ.get("FFD_FAST_COV")) else 0


if __name__ == "__main__":
    sys.exit(main())
