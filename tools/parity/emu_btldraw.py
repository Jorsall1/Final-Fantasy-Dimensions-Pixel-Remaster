#!/usr/bin/env python3
"""emu_btldraw.py -- the battle scene's draw and teardown parity (game/battle_draw.cpp, Milestone 58).

Boots the original game data under unicorn (emu_core.Emu.boot), then runs random cases through the
original functions and the port (tools/parity/btldraw_cases) and compares the draw callees in order
(with their arguments; floats as raw bits, strings hashed), the MtxGraphics3D colour (+0x4ac), the
BattleClass image and the menu-object arena:

   1 BattleClass::BattleSceneDraw   @ 0x384fd8 (BattleDraw / BattleResultDraw / BattleMenuDraw real)
   2 BattleClass::BattleDraw        @ 0x385244 (BattleMenuDraw real)
   3 BattleClass::BattleResultDraw  @ 0x3855cc
   4 BattleClass::BattleMenuDraw    @ 0x388740
   5 BattleClass::DrawMenuActCursor @ 0x387704
   6..9 BattleClass::DrawBattleMenuMain / Skill / Item / EquipChange @ 0x396754 / 0x39675c / 0x3967c4 / 0x39684c
  10 BattleClass::BattleSceneEnd    @ 0x38310c
  11 BattleClass::BottomMsgDraw     @ 0x3874cc (Milestone 64; the MtxGraphics3D's font +0x4b0 is set, so
     MtxFont::SetSize is always reached and recorded; GetIconSize recorded by icon)

Recorded callees: the MtxGraphics3D state / FillRect, GameClass's SetColor / FillRect / DrawWindow /
DrawString / DrawIcon / DrawValueString / DrawBtlIconAnime, the particle / sprite managers (SetEffect
over a fake MtxEfcCtrl list), the BattleClass / MenuWidget leaf draws, GetCommandAbilityData, _FREE,
ReleaseEffectWork, BufferControl::Release, MenuWidget::Finalize / ~MenuWidget, ~MenuItem,
JobsMenuListControl::Release and operator delete / delete[]. GetItemData returns a record with the real
kind byte and the name "I<id>"; GameClass::GetColor and MATH_MIN / MATH_MAX run real.

Each op draws its cases from its own stream (seed * 1000 + op), so adding ops never shifts the others.
usage: emu_btldraw.py <libjniproxy.so> <main.obb> <btldraw_cases> [cases] [seed]
EMU_OPS=a,b runs only those ops; EMU_MISSING=1 lists the instructions not run. Exit 1 on any mismatch.
"""
import os
import random
import struct
import subprocess
import sys
import tempfile

import emu_core
import obb as obbmod
from unicorn.arm64_const import (UC_ARM64_REG_S0, UC_ARM64_REG_S1, UC_ARM64_REG_S2, UC_ARM64_REG_X5,
                                 UC_ARM64_REG_X6)

G = emu_core.GAME
B = G + 0x44D90
ACT0, ACT = 0x1A8, 0x840
BSIZE = 0x8BD0
OSIZE = 0x100
ASIZE = 0x2000
NCALLS = 160
NAMES = {1: "BattleSceneDraw", 2: "BattleDraw", 3: "BattleResultDraw", 4: "BattleMenuDraw", 5: "DrawMenuActCursor",
         6: "DrawBattleMenuMain", 7: "DrawBattleMenuSkill", 8: "DrawBattleMenuItem", 9: "DrawBattleMenuEquip",
         10: "BattleSceneEnd", 11: "BottomMsgDraw", 12: "SelectTargetDraw"}
P = "EP13MtxGraphics3D"
SYM = {1: "_ZN11BattleClass15BattleSceneDraw" + P, 2: "_ZN11BattleClass10BattleDraw" + P,
       3: "_ZN11BattleClass16BattleResultDraw" + P, 4: "_ZN11BattleClass14BattleMenuDraw" + P,
       5: "_ZN11BattleClass17DrawMenuActCursor" + P, 6: "_ZN11BattleClass18DrawBattleMenuMain" + P,
       7: "_ZN11BattleClass19DrawBattleMenuSkill" + P, 8: "_ZN11BattleClass18DrawBattleMenuItem" + P,
       9: "_ZN11BattleClass25DrawBattleMenuEquipChange" + P, 10: "_ZN11BattleClass14BattleSceneEndEv",
       11: 0x3874CC, 12: 0x396300}
RANGES = {"BattleSceneDraw": (0x384FD8, 0x385244), "BattleDraw": (0x385244, 0x3855CC),
          "BattleResultDraw": (0x3855CC, 0x385814), "BattleMenuDraw": (0x388740, 0x3888A8),
          "DrawMenuActCursor": (0x387704, 0x38778C), "DrawBattleMenuMain": (0x396754, 0x39675C),
          "DrawBattleMenuSkill": (0x39675C, 0x3967C4), "DrawBattleMenuItem": (0x3967C4, 0x39684C),
          "DrawBattleMenuEquip": (0x39684C, 0x3968CC), "BattleSceneEnd": (0x38310C, 0x383310),
          "BottomMsgDraw": (0x3874CC, 0x387704), "SelectTargetDraw": (0x396300, 0x396754),
          "DrawTargetCursor": (0x397850, 0x397A04)}
WEIGHT = {1: 5, 2: 5, 3: 3, 4: 3, 5: 2, 6: 1, 7: 1, 8: 1, 9: 1, 10: 3}
TOTAL_W = sum(WEIGHT.values())  # (the Milestone 58 ops' case counts stay fixed as ops are added)
WEIGHT[11] = 3
WEIGHT[12] = 3
EFC = 0x1400  # the fake MtxEfcCtrl nodes in the arena (5 x 0x120)


def shash(b):
    v = 0x811C9DC5
    for ch in b:
        v = ((v ^ ch) * 0x01000193) & 0xFFFFFFFF
    return v & 0x7FFFFFFF


def s32(v):
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v >> 31 else v


def fbits(v):
    return s32(v & 0xFFFFFFFF)


def main():
    so, obb_path, cases_bin = sys.argv[1:4]
    n_cases = int(sys.argv[4]) if len(sys.argv) > 4 else 3000
    seed = int(sys.argv[5]) if len(sys.argv) > 5 else 58
    e = emu_core.Emu(so)
    if e.boot(obb_path) != 1:
        print("emu_btldraw: LoadBootData failed")
        return 1
    boot = obbmod.Obb(obb_path).read("boot_data.dat")
    with tempfile.TemporaryDirectory() as td:
        boot_path = os.path.join(td, "boot_data.dat")
        open(boot_path, "wb").write(boot)
        return run(e, cases_bin, boot_path, td, n_cases, seed)


def run(e, cases_bin, boot_path, td, n_cases, seed):
    gfx, arena, objs_p = e.alloc(0x500), e.alloc(ASIZE), e.alloc(13 * OSIZE)
    efc_cell, rec_p, dummy = e.alloc(16), e.alloc(16 * 0x60), e.alloc(0x100)
    state = {"calls": [], "nrec": 0}
    strs = {}

    def string(s):
        if s not in strs:
            strs[s] = e.alloc(len(s) + 1, s.encode() + b"\0")
        return strs[s]
    mtab = e.alloc(0x1000)
    e.w64(mtab + 0x98, string("MT19"))
    e.w64(G + 0x4DE00, mtab)

    def call(*v):
        state["calls"].extend(v)

    def a(i):
        return s32(e.arg(i))

    def reg(r):
        return s32(e.uc.reg_read(r))

    def fl(r):
        return fbits(e.uc.reg_read(r))

    def off(p):
        return s32(p - arena)

    def rec(code, nargs=0, first=1):
        def f(emu):
            call(code, *[a(first + i) for i in range(nargs)])
            return 0
        return f

    def H(name, fn):
        e.hook(e.syms[name], fn)
    H("_ZN13MtxGraphics3D12SetDepthTestEb", lambda emu: (call(1, e.arg(1) & 1), 0)[1])
    H("_ZN13MtxGraphics3D10PushMatrixEv", rec(2))
    H("_ZN13MtxGraphics3D9PopMatrixEv", rec(3))
    H("_ZN13MtxGraphics3D4FlipEi", rec(4, 1))
    H("_ZN13MtxGraphics3D9TranslateEfff",
      lambda emu: (call(5, fl(UC_ARM64_REG_S0), fl(UC_ARM64_REG_S1), fl(UC_ARM64_REG_S2)), 0)[1])
    H("_ZN13MtxGraphics3D8FillRectEiiii",
      lambda emu: (call(6, a(1), a(2), a(3), a(4), e.r32(e.arg(0) + 0x4AC)), 0)[1])
    H("_ZN9GameClass8SetColorEP13MtxGraphics3Di", rec(7, 1, 2))
    H("_ZN9GameClass8SetColorEi", rec(8, 1))
    H("_ZN9GameClass8FillRectEiiii", rec(9, 4))
    H("_ZN9GameClass10DrawWindowEP13MtxGraphics3Diiiii",
      lambda emu: (call(10, a(2), a(3), a(4), a(5), reg(UC_ARM64_REG_X6)), 0)[1])
    H("_ZN9GameClass10DrawStringEP13MtxGraphics3DPKciii",
      lambda emu: (call(11, shash(e.cstr(e.arg(2)).encode("latin-1")), a(3), a(4), a(5)), 0)[1])
    H("_ZN9GameClass10DrawStringEPKciii",
      lambda emu: (call(12, shash(e.cstr(e.arg(1)).encode("latin-1")), a(2), a(3), a(4)), 0)[1])
    H("_ZN9GameClass8DrawIconEP13MtxGraphics3Diffiiii",
      lambda emu: (call(13, a(2), fl(UC_ARM64_REG_S0), fl(UC_ARM64_REG_S1), a(3), a(4), reg(UC_ARM64_REG_X5),
                        reg(UC_ARM64_REG_X6)), 0)[1])
    H("_ZN9GameClass15DrawValueStringEiiii", rec(14, 4))
    H("_ZN9GameClass16DrawBtlIconAnimeEP13MtxGraphics3Diiffii",
      lambda emu: (call(15, a(2), a(3), a(4), fl(UC_ARM64_REG_S0), fl(UC_ARM64_REG_S1), reg(UC_ARM64_REG_X5)), 0)[1])
    for n in ("_Z18GetParticleManagerv", "_Z16GetSpriteManagerv", "_Z13GetAnmManagerv", "_Z13GetObjManagerv"):
        H(n, lambda emu: dummy)
    H("_Z13GetEfcManagerv", lambda emu: efc_cell)
    H("_ZN18MtxParticleManager4DrawER13MtxGraphics3D", rec(16))
    H("_ZN16MtxSpriteManager5ResetEv", rec(17))
    H("_ZN16MtxSpriteManager15SetAnimeManagerER13MtxAnmManager", rec(18))
    H("_ZN16MtxSpriteManager15SetObjctManagerER13MtxObjManager", rec(19))
    H("_ZN16MtxSpriteManager9SetEffectEP10MtxEfcCtrli", lambda emu: (call(20, off(e.arg(1)), a(2)), 0)[1])
    H("_ZN16MtxSpriteManager4SortEv", rec(21))
    H("_ZN16MtxSpriteManager4DrawER13MtxGraphics3D", rec(22))
    def leaf34(uc, address, size, _):  # BottomMsgDraw: a recorded leaf, except when op 11 calls it directly
        if state.get("op") == 11:
            return
        call(34)
        e._ret(0)
    e.uc.hook_add(emu_core.UC_HOOK_CODE, leaf34, begin=0x3874CC, end=0x3874CC)
    e.uc.ctl_remove_cache(0x3874CC, 0x3874D0)
    def leaf40(uc, address, size, _):  # SelectTargetDraw: a recorded leaf, except when op 12 calls it directly
        if state.get("op") == 12:
            return
        call(40)
        e._ret(0)
    e.uc.hook_add(emu_core.UC_HOOK_CODE, leaf40, begin=0x396300, end=0x396300)
    e.uc.ctl_remove_cache(0x396300, 0x396304)
    H("_ZN9GameClass10DrawCursorEiiii", rec(43, 4))
    for code, n in ((30, "9DrawBtlBg"), (31, "14StatusDispDraw"), (33, "14TopMessageDraw"),
                    (35, "31DrawPlayerParamWindowTargetMode"), (36, "19DrawSkillInfoWindow"),
                    (37, "21DrawPlayerParamWindow"), (38, "20DrawEnemyParamWindow"), (39, "20BattleScaduleWinDraw")):
        H("_ZN11BattleClass" + n + P, rec(code))
    H("_ZN11BattleClass16ScreenEffectDrawEP13MtxGraphics3DPiiiii",
      lambda emu: (call(32, s32(e.arg(2) - B), a(3), a(4), a(5), reg(UC_ARM64_REG_X6)), 0)[1])
    H("_ZN10MenuWidget4DrawER13MtxGraphics3D", lambda emu: (call(41, off(e.arg(0))), 0)[1])
    H("_ZN9GameClass21GetCommandAbilityDataEi", lambda emu: (call(42, a(1)), dummy)[1])
    H("_ZN9GameClass16GetSystemMessageEi", lambda emu: string("S%d" % a(1)))
    H("_ZN7MtxFont7SetSizeEib", lambda emu: (call(59, a(1)), 0)[1])
    H("_ZN9GameClass11GetIconSizeEiRiS0_", lambda emu: (call(60, a(1)), 0)[1])

    def h_item(emu):  # a record with the real kind byte and the name "I<id>"
        i = a(1)
        r = rec_p + (state["nrec"] % 16) * 0x60
        state["nrec"] += 1
        kind = e.r8(G + 0x25380 + i * 0x60 + 0x10) if 0 <= i < 0x280 else 0
        e.uc.mem_write(r, bytes(0x60))
        e.w64(r, string("I%d" % i))
        e.uc.mem_write(r + 0x10, bytes([kind]))
        return r
    H("_ZN9GameClass11GetItemDataEi", h_item)
    # BattleSceneEnd's callees.
    H("_Z5_FREEPv", lambda emu: (call(50, e.arg(0) & 0x7FFFFFFF), 0)[1])
    H("_ZN11BattleClass17ReleaseEffectWorkEv", rec(51))
    H("_ZN13BufferControl7ReleaseEv", rec(52))
    H("_ZN10MenuWidget8FinalizeEv", lambda emu: (call(53, off(e.arg(0))), 0)[1])
    H("_ZN10MenuWidgetD1Ev", lambda emu: (call(54, off(e.arg(0))), 0)[1])
    H("_ZN8MenuItemD2Ev", lambda emu: (call(55, off(e.arg(0))), 0)[1])
    H("_ZN19JobsMenuListControl7ReleaseEv", lambda emu: (call(56, off(e.arg(0))), 0)[1])
    H("_ZdlPv", lambda emu: (call(57, off(e.arg(0))), 0)[1])
    H("_ZdaPv", lambda emu: (call(58, off(e.arg(0))), 0)[1])
    seen = set()

    def h_cov(uc, addr, size, _):
        seen.add(addr)
    for lo, hi in RANGES.values():
        e.uc.hook_add(emu_core.UC_HOOK_CODE, h_cov, begin=lo, end=hi - 1)
        e.uc.ctl_remove_cache(lo, hi)

    def w32(b, o, v):
        struct.pack_into("<I", b, o, v & 0xFFFFFFFF)

    def wf(b, o, v):
        struct.pack_into("<f", b, o, v)

    def w64(b, o, v):
        struct.pack_into("<Q", b, o, v)

    def rfloat(rng):
        return rng.choice((0.0, 0.0, 0.5, 1.0, -1.0, 0.25, 100.5, -37.75, rng.uniform(-300, 600), 1e10, -1e10,
                           float("nan"), rng.uniform(0, 1)))

    def gen(op, rng):
        b = bytearray(BSIZE)
        ar = bytearray(ASIZE)
        objs = bytearray(13 * OSIZE)
        for _j in range(40):
            b[rng.randrange(BSIZE)] = rng.getrandbits(8)
        w32(b, 0x6DE8, rng.choice((0, 1, 1, 2, 2, 2, 3, 3, 4, 5, 5, 6, -1)))
        w32(b, 0x6DF0, rng.choice((0, 1, 5, 9, 10, 11, -1, 100, rng.randrange(0, 12), rng.getrandbits(32))))
        w32(b, 0x6DF8, rng.choice((0, 0, 1, 0x18, 0xE8, 255, -5, rng.getrandbits(32))))
        w32(b, 0x6DFC, rng.choice((0, 1, 2, 2, 2, 3, 3, 4)))
        w32(b, 0x7DE8, rng.choice((0, 0, 4, 1, 2, 0x14, rng.getrandbits(8), rng.getrandbits(32))))
        for o in (0xD4, 0xD8, 0xDC):
            wf(b, o, rfloat(rng) if rng.random() < 0.5 else rng.uniform(0, 1))
        wf(b, 0xE0, rng.choice((0.0, 0.0, 0.0, -0.5, rng.uniform(0, 1), 1.0, rfloat(rng))))
        for o, p in ((0x7C6C, 0.3), (0x7D78, 0.3), (0x6E0D, 0.6), (0x6E0C, 0.7), (0x7C4C, 0.3)):
            b[o] = (rng.choice((1, 1, 2, 0x80)) if rng.random() < p else 0)
        w32(b, 0x6E18, rng.choice((0, 1, 1, 2, 2, 3, 3, 4, 5, 6, -1, 7)))
        w32(b, 0x6E30, rng.choice((0, 0, 1, -1, 5)))
        w32(b, 0x6E28, rng.choice((0, 1, 7, 0x3F, -1)))
        w32(b, 0x6E10, rng.choice((0, 1, 2, rng.getrandbits(32))))
        # The skill / item pages read the acting BTLACT's +0x478 unguarded: the menu is open on an actor
        # whenever those pages show (a null +0x6e20 there would fault in the original too).
        k = rng.randrange(13)
        page = struct.unpack_from("<i", b, 0x6E18)[0]
        need = op in (4, 7, 8) or page in (2, 3)
        w64(b, 0x6E20, (B + ACT0 + k * ACT) if rng.random() < 0.85 or need else 0)
        for j in range(13):
            act = ACT0 + j * ACT
            w64(b, act + 0x648, (objs_p + j * OSIZE) if rng.random() < 0.9 else 0)
            w32(b, act + 0x478, rng.choice((0, 1, 2, 3, 4, 5, -1)))
            o = j * OSIZE
            objs[o + 0x8E] = rng.choice((0, 1, 1, 1, 0x40))
            for fo in (0xB8, 0xBC, 0xC4, 0xC8):
                wf(objs, o + fo, rfloat(rng) if rng.random() < 0.3 else rng.uniform(-50, 400))
        w64(b, 0x6E38, rng.choice((0, arena + 0x400, rng.getrandbits(40))))
        w64(b, 0x6E70, rng.choice((arena + 0x600, arena + 0x600, 0, rng.getrandbits(40))))
        w64(b, 0x6E50, rng.choice((arena + 0xA00, arena + 0xA00, 0)))
        for i in range(10):
            w32(b, 0x7E30 + 4 * i, rng.choice((0, 0, -1, 1, rng.randrange(1, 0x280), 0x27F, 0x280, 0x7FFFFFFF)))
            w32(b, 0x7E58 + 4 * i, rng.choice((0, 1, 1, 2, 99, -1)))
        # The effect list: up to 5 nodes (+8 next, +0x19 shown, +0x11c layer).
        n = rng.choice((0, 0, 1, 2, 3, 5))
        head = arena + EFC if n else 0
        for i in range(n):
            nd = EFC + i * 0x120
            w64(ar, nd + 8, (arena + EFC + (i + 1) * 0x120) if i + 1 < n else 0)
            ar[nd + 0x19] = rng.choice((0, 1, 1, 2))
            w32(ar, nd + 0x11C, rng.choice((0, 3, 6, 7, 8, 12, -1, rng.getrandbits(32))))
        if op == 10:
            n = rng.choice((0, 0, 1, 3, 6))
            w64(b, 0x7D80, (arena + 0x100) if n or rng.random() < 0.3 else 0)
            w32(b, 0x7D88, n if rng.random() < 0.95 else -1)
            for i in range(n):
                w64(ar, 0x100 + 8 * i, 0 if rng.random() < 0.3 else 0x10000 + rng.getrandbits(20))
            w64(b, 0x6E40, arena + 0x200)
            w64(ar, 0x200 + 0xB0, arena + 0x280)
            w64(ar, 0x288, arena + 0x2C0)
            ar[0x2C0 + 0x12] = rng.choice((0, 1, rng.getrandbits(8)))
            w64(b, 0x6E38, rng.choice((0, arena + 0x400)))
            w64(b, 0x6E70, rng.choice((arena + 0x600, arena + 0x600, 0)))
            w64(ar, 0x5F8, rng.choice((0, 1, 6, 6)))
            w64(ar, 0x9F8, rng.choice((0, 1, 6, 6)))
            w64(b, 0x8BB8, rng.getrandbits(64))
            b[0x6E35] = rng.getrandbits(8)
        if op == 11:  # the bottom message: the line list (arena +0x100) and its texts (arena +0x800..)
            n = rng.choice((0, 1, 2, 3, 4, 5, 7, 9))
            w64(b, 0x7D80, (arena + 0x100) if rng.random() < 0.9 else 0)
            w32(b, 0x7D88, n if rng.random() < 0.9 else rng.choice((0, -1, 0x7FFFFFFF)))
            w32(b, 0x7D8C, rng.choice((0, 0, 4, 8, rng.randrange(0, 10), -1, -4)))
            if struct.unpack_from("<Q", b, 0x7D80)[0] == 0:  # (no list: no line to read, or the original faults)
                w32(b, 0x7D88, struct.unpack_from("<i", b, 0x7D8C)[0] - rng.choice((0, 1, 5)))
            for i in range(-4, 16):  # (a negative +0x7d8c reads before the list: still in the arena)
                txt = bytes(0x41 + (i * 7 + j) % 26 for j in range(rng.randrange(0, 40)))
                ar[0x800 + 0x40 * (i + 4):0x800 + 0x40 * (i + 4) + len(txt)] = txt
                w64(ar, 0x100 + 8 * i, arena + 0x800 + 0x40 * (i + 4))
            b[0x7D79] = rng.choice((0, 0, 1))
            w32(b, 0x7DA4, rng.choice((0, 0, -3, 1, 10)))
            b[0x7DA8] = rng.choice((0, 0, 1))
            w32(b, 0x7D9C, rng.choice((0, 3, 4, 7, 8, 11, 12, -1, -4, -5, -8, rng.getrandbits(32))))
        if op == 12:  # the target choice: the acting member, its window's selected entry, the targets' objects
            w32(b, 0x7C68, rng.choice((0, 0, 0, 0, 1, -1, 5)))
            w32(b, 0x7C58, rng.choice((0xB, 0xB, 0, 1, 9, 3)))
            w32(b, 0x7DBC, rng.choice((0, 1, 2, 3, 7, 13, -1, -5, rng.getrandbits(31), -rng.getrandbits(31))))
            w32(b, 0x7DE8, rng.choice((0, 0, 4, 0x14, 1, rng.getrandbits(8))))
            m = rng.randrange(13)
            # (+0x6e20 is dereferenced unguarded at 0x396348: the menu is always open on an actor here. So 0x3964a8,
            # the loop's re-read of a null +0x6e20, is dead: nothing in between stores it.)
            w64(b, 0x6E20, B + ACT0 + m * ACT)
            w64(b, 0x6E70, arena + 0x600)
            w64(b, 0x6E50, arena + 0xA00)
            for j in range(13):
                act = ACT0 + j * ACT
                b[act] = rng.choice((1, 1, 1, 1, 0))
                w32(b, act + 4, j if rng.random() < 0.9 else rng.randrange(13))
                w32(b, act + 0x14, rng.choice((0, 1, 0, 1, 2)) if rng.random() < 0.2 else (0 if j < 5 else 1))
                w32(b, act + 0x478, rng.choice((0, 1, 2)))
                w32(b, act + 0xB4, rng.choice((0, 0, 0, 0x40, 0x80, rng.getrandbits(32))))
                w32(b, act + 0xB8, rng.choice((0, 0, 0, 0x400, 0x20000, 0x400 << 8, rng.getrandbits(32))))
                w64(b, act + 0x648, (objs_p + j * OSIZE) if rng.random() < 0.92 else 0)
                o = j * OSIZE
                for fo in (0x1C, 0x20, 0xB8, 0xBC):
                    wf(objs, o + fo, rfloat(rng) if rng.random() < 0.15 else rng.uniform(-60, 640))
                wf(objs, o + 0xB0, rng.choice((0.0, 32.0, 47.9, 48.0, 49.0, 50.0, 96.0, 128.5, -3.0, 1e10,
                                               float("nan"), rng.uniform(0, 200))))
            for k in range(3):
                win = 0xA00 + (k + 3) * 0x120
                w32(ar, win + 0xF8, rng.choice((0, 0, 1, 2, 3, -1)))
                w64(ar, win + 0xC8, arena + 0x1800 + k * 0xC0)
                for r_ in range(8):
                    w32(ar, 0x1800 + k * 0xC0 + r_ * 0x18 + 0x10,
                        rng.choice((-2, -2, -4, -4, -6, -6, -1, -3, 0, 1, 2, 4, 5, 7, 12, 13, 100, rng.randrange(13))))
        t = rng.choice((0, 7, 8, 15, 16, -1, -8, -9, rng.getrandbits(31), -rng.getrandbits(31)))
        color = rng.getrandbits(32)
        return b, ar, objs, head, t, color

    keep = {int(x) for x in os.environ["EMU_OPS"].split(",")} if os.environ.get("EMU_OPS") else None
    total = TOTAL_W
    cases, blob = [], bytearray()
    for op in sorted(WEIGHT):
        if keep and op not in keep:
            continue
        rng = random.Random(seed * 1000 + op)
        for _ in range(n_cases * WEIGHT[op] // total):
            b, ar, objs, head, t, color = gen(op, rng)
            blob += struct.pack("<iiI", op, s32(t), color) + struct.pack("<4Q", B, arena, objs_p, head)
            blob += bytes(ar) + bytes(objs) + bytes(b)
            cases.append((op, b, ar, objs, head, t, color))
    cin, cout = os.path.join(td, "cases.bin"), os.path.join(td, "out.bin")
    open(cin, "wb").write(blob)
    r = subprocess.run([cases_bin, boot_path, cin, cout], capture_output=True, text=True)
    if r.returncode:
        print("emu_btldraw: btldraw_cases failed (%d): %s" % (r.returncode, r.stderr.strip()[-400:]))
        return 1
    port = open(cout, "rb").read()
    rec_size = 4 * (3 + NCALLS) + BSIZE + ASIZE
    per, mism, cover = {}, 0, {}
    for i, (op, b, ar, objs, head, t, color) in enumerate(cases):
        e.w32(G + 0x17568, s32(t))
        e.uc.mem_write(arena, bytes(ar))
        e.uc.mem_write(objs_p, bytes(objs))
        e.uc.mem_write(B, bytes(b))
        e.w64(efc_cell, head)
        e.uc.mem_write(gfx, bytes(0x500))
        e.w32(gfx + 0x4AC, s32(color))
        if op == 11:
            e.w64(gfx + 0x4B0, dummy)
        state.update(calls=[], nrec=0, op=op)
        try:
            if op == 10:
                e.call(SYM[op], B)
            else:
                e.call(SYM[op], B, gfx)
        except Exception as ex:
            print("emu_btldraw: case %d %s faulted at pc 0x%x: %s" % (i, NAMES[op], e.uc.reg_read(emu_core.UC_ARM64_REG_PC), ex))
            raise
        emu = {"calls": state["calls"], "color": e.r32(gfx + 0x4AC), "b": bytes(e.uc.mem_read(B, BSIZE)),
               "arena": bytes(e.uc.mem_read(arena, ASIZE))}
        p = port[i * rec_size:(i + 1) * rec_size]
        p_color, p_nc, p_over = struct.unpack_from("<iii", p, 0)
        p_calls = list(struct.unpack_from("<%di" % NCALLS, p, 12))[:min(p_nc, NCALLS)]
        o = 12 + 4 * NCALLS
        parts = {"b": p[o:o + BSIZE], "arena": p[o + BSIZE:o + BSIZE + ASIZE]}
        diffs = []
        if p_color != emu["color"]:
            diffs.append("color port %#x emu %#x" % (p_color & 0xFFFFFFFF, emu["color"] & 0xFFFFFFFF))
        if p_nc != len(emu["calls"]) or p_calls != emu["calls"][:NCALLS]:
            k = next((j for j in range(min(len(p_calls), len(emu["calls"]))) if p_calls[j] != emu["calls"][j]), 0)
            diffs.append("calls (from %d) port %s emu %s" % (k, p_calls[max(0, k - 4):k + 16], emu["calls"][max(0, k - 4):k + 16]))
        for name in ("b", "arena"):
            if parts[name] != emu[name]:
                js = [j for j in range(len(emu[name])) if parts[name][j] != emu[name][j]]
                diffs.append("%s bytes %s" % (name, [hex(j) for j in js[:40]]))
        c = cover.setdefault(op, {})

        def cnt(key, cond=True):
            c[key] = c.get(key, 0) + (1 if cond else 0)
        calls = emu["calls"]
        if op == 1:
            cnt("state %d" % s32(struct.unpack_from("<i", b, 0x6DE8)[0]))
        if op in (1, 2):
            cnt("tint", 6 in calls[::1] and struct.unpack_from("<f", b, 0xE0)[0] > 0)
            cnt("efc", 20 in calls)
            cnt("menu", 40 in calls or 10 in calls)
        if op == 3:
            cnt("icons", 13 in calls)
        if op == 10:
            cnt("freed", 50 in calls)
        if op == 11:
            cnt("lines4", calls.count(11) == 4)
            cnt("arrow", 13 in calls)
        if op == 12:
            cnt("cursors", 43 in calls)
            cnt("several", calls.count(43) >= 3)
            cnt("mirrored", 43 in calls and (struct.unpack_from("<i", b, 0x7DE8)[0] & 4) != 0)
        t_ = per.setdefault(op, [0, 0])
        t_[0] += 1
        if diffs:
            t_[1] += 1
            mism += 1
            if mism <= 10:
                print("emu_btldraw: MISMATCH case %d %s: %s" % (i, NAMES[op], "; ".join(diffs)))
    for op in sorted(per):
        cov = ", ".join("%s %d" % kv for kv in sorted(cover.get(op, {}).items()))
        print("emu_btldraw: %-19s %5d cases, %d mismatches%s" % (NAMES[op], per[op][0], per[op][1],
                                                                " (" + cov + ")" if cov else ""))
    for name, (lo, hi) in RANGES.items():
        n = (hi - lo) // 4
        missing = [hex(x) for x in range(lo, hi, 4) if x not in seen]
        if os.environ.get("EMU_MISSING"):
            print("emu_btldraw: missing", name, " ".join(missing))
        print("emu_btldraw: coverage %-19s %d / %d instructions%s" % (name, n - len(missing), n,
              (" (not run: %s)" % " ".join(missing[:12])) if missing else ""))
    print("emu_btldraw: %d cases, %d mismatches" % (len(cases), mism))
    return 1 if mism else 0


if __name__ == "__main__":
    sys.exit(main())
