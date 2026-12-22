#!/usr/bin/env python3
"""emu_efc.py -- Milestone 93: the effect player (game/mtx_efc.cpp) against libjniproxy.so under unicorn.

Verified: MtxEfcEventCtrl::Initialize, MtxEfcData::KeyFrameParam::Initialize / Copy, MtxEfcData::Initialize / SetData /
Release / CalcLoopFrame / CalcKeyIndex / CalcAnchorPosition / SetKeyViewParam / SetKeyViewInterpolateParam /
SetViewParam, MtxEfcCtrl::Initialize / Finalize / Release / SetEffectData (both) / SetImage / SetAnmCtrl / SetEfcCtrl /
SetObjCtrl / SetBaseObj / SetTargetObj / Exec, MtxEfcManager::Exec / IsPlaying / IsNotCheckPlaying, SinToDeg,
CosToDeg, color4f::FromRGBA, and BattleClass::EffectPlay (all three) / FreeEfcCtrl / SetEfcData / EfcCtrlWorkExec /
PlayDamageEfc / PlayMissEfc / PlayStanEfc / PlayAttackMotion / PlayAttackEffect.

Both sides share one address space: the arena at BASE (0x40000 bytes: pools of 24 MtxEfcCtrl and 48 MtxAnmCtrl with
their managers, 3 MtxObjCtrl, 4 BTLACT, the BattleClass words +0x7d80..+0x81c0, textures / references / items, and a
zeroing _MALLOC bump heap at +0x10000) and the data area at DATA (the real btlefc_sp.dat and btlanm_sp.dat from
main.obb: [GameClass+0x4dea8] / [GameClass+0x4dea0]). Each case is an arena image, the language / party count and up
to ~60 ops (effects started by the battle callers, then run tick by tick by MtxEfcManager::Exec until they end).
Compared: each op's return value, the outside-call log (_MALLOC / _FREE / FreeReferenceWork / GetTexture /
ReadPackBufferImage / GetItemData / IsWeaponAnimeSetOK / ReadWeaponImage / Get- / AllocReferenceWork / LoadCharaImage /
ReadResourceImageForICP("mon%d_%d.dat")) and the whole arena afterwards. Reads or writes below 0x1000 drop the case
(the original's null effect in PlayDamageEfc / PlayMissEfc / PlayStanEfc / PlayAttackMotion with an empty pool or a
bad id writes through it); dropped cases are counted.

Random cases come from the seeded stream; the rare paths are fixed directed cases (DIRECTED, outside the stream).
Canary: efc_cases --canary (MtxEfcManager::Exec never releases a finished effect) must mismatch.

usage: emu_efc.py <libjniproxy.so> <main.obb> <efc_cases> [n_cases] [seed]
"""
import os
import random
import struct
import subprocess
import sys
import tempfile

import emu_core
import obb
import shard
from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ, UC_HOOK_MEM_WRITE, UcError
from unicorn.arm64_const import UC_ARM64_REG_S0, UC_ARM64_REG_S1, UC_ARM64_REG_X6, UC_ARM64_REG_X7

BASE, DATA = 0x60000000, 0x61000000
ARENA = 0x40000
EFC = [BASE + 0x168 * i for i in range(24)]
ANM = [BASE + 0x2400 + 0xF0 * i for i in range(48)]
OBJ = [BASE + 0x5200 + 0x1B8 * i for i in range(3)]
ACT = [BASE + 0x5800 + 0x850 * i for i in range(4)]
DD, DD2, K1, K2, EV, EV2, COL, LAYER = (BASE + 0x8000, BASE + 0x80C0, BASE + 0x8200, BASE + 0x82C0, BASE + 0x8380,
                                        BASE + 0x83C0, BASE + 0x8400, BASE + 0x8410)
EFC_MGR, ANM_MGR = BASE + 0x9000, BASE + 0x9030
TEX, TM, REF, ITEM = BASE + 0x9400, BASE + 0x9800, BASE + 0x9840, BASE + 0x9A00
B_ADDR = BASE + 0xA000 - 0x7D80
HEAP, HEAP_END = BASE + 0x10000, BASE + 0x40000
# Milestone 94: the object / particle managers and pools, the magic records and the objects' image lists.
OBJ_MGR, PAR_MGR = BASE + 0x9060, BASE + 0x9090
PARP = [BASE + 0xA500 + 0x1D0 * i for i in range(4)]
OBJP = [BASE + 0xAC80 + 0x1B8 * i for i in range(4)]
MGC = [BASE + 0xB400 + 0x58 * i for i in range(8)]
IMGL = BASE + 0xB800

R = lambda a, b: (a, b)  # noqa: E731
RANGES = {
    "EventInitialize": R(0x36B0B0, 0x36B0D8), "KfpInitialize": R(0x36B0D8, 0x36B160), "KfpCopy": R(0x36B160, 0x36B19C),
    "DataInitialize": R(0x36B19C, 0x36B1C8), "DataSetData": R(0x36B1C8, 0x36B27C), "DataRelease": R(0x36B380, 0x36B3D8),
    "CalcLoopFrame": R(0x36B3D8, 0x36B474), "CalcKeyIndex": R(0x36B474, 0x36B500),
    "CalcAnchorPosition": R(0x36B500, 0x36B670), "SetKeyViewParam": R(0x36B670, 0x36B8F8),
    "SetKeyViewInterpolateParam": R(0x36B8F8, 0x36BC78), "SetViewParam": R(0x36BC78, 0x36C5A4),
    "EfcExec": R(0x36CCEC, 0x36CD44), "EfcInitialize": R(0x36CD90, 0x36CE00), "EfcFinalize": R(0x36CE00, 0x36D114),
    "EfcRelease": R(0x36D114, 0x36D1EC), "SetEffectData": R(0x36D1EC, 0x36D3D4),
    "SetEffectDataD": R(0x36D508, 0x36D684), "SetSlots": R(0x36D684, 0x36D744), "SetBaseObj": R(0x36D744, 0x36D770),
    "SetTargetObj": R(0x36D770, 0x36D79C), "ManagerExec": R(0x36D79C, 0x36D930), "IsPlaying": R(0x36D9B4, 0x36D9EC),
    "IsNotCheckPlaying": R(0x36D9EC, 0x36DA24), "SinToDeg": R(0x368120, 0x3681C0), "CosToDeg": R(0x3681C0, 0x368260),
    "FromRGBA": R(0x367664, 0x3676B8), "EffectPlay": R(0x3980A0, 0x3988F4), "FreeEfcCtrl": R(0x3988F4, 0x39898C),
    "SetEfcData": R(0x398E80, 0x398EC0), "EffectPlayAct5": R(0x398EDC, 0x398F44),
    "EffectPlayAct6": R(0x398F44, 0x398FA0), "EfcCtrlWorkExec": R(0x386B1C, 0x386B4C),
    "PlayDamageEfc": R(0x3A22D0, 0x3A2574), "PlayMissEfc": R(0x3A2574, 0x3A273C), "PlayStanEfc": R(0x3A273C, 0x3A2904),
    "PlayAttackMotion": R(0x3A3C58, 0x3A3DE8), "PlayAttackEffect": R(0x3A3DE8, 0x3A3F40),
    # Milestone 94
    "PlayMagicStartEffect": R(0x3A4304, 0x3A4350), "PlayTargetMagicEffect": R(0x3A4414, 0x3A4874),
    "PlayActionEffect": R(0x399574, 0x399608), "SetTargetPalRotate": R(0x3A4874, 0x3A4984),
    "InitEffectWork": R(0x382E18, 0x382FAC), "ReleaseEffectWork": R(0x383398, 0x3835A4),
    "ParticleInitialize": R(0x376F04, 0x377030), "ParticleFinalize": R(0x377030, 0x37715C),
    "ObjFinalize": R(0x3767DC, 0x37686C),
    # Milestone 97
    "EfcDataDraw": R(0x36C5A4, 0x36CCEC), "EfcDraw": R(0x36CD44, 0x36CD90), "ManagerDraw": R(0x36D930, 0x36D9B4),
    "TexGet": R(0x37F1E0, 0x37F20C), "TexInitRefs": R(0x37F20C, 0x37F29C), "TexAllocRef": R(0x37F29C, 0x37F2FC),
    "TexFreeRef": R(0x37F2FC, 0x37F340), "TexGetRef": R(0x37F340, 0x37F3A8), "TexInitRef": R(0x37E070, 0x37E078),
    "ReadPackBufferImage": R(0x398FA0, 0x3990A0), "ReadWeaponImage": R(0x3993D0, 0x3994B4),
    "EfcCtrlWorkDraw": R(0x398D64, 0x398D90), "SprReset": R(0x37B60C, 0x37B658), "SprSort": R(0x37B658, 0x37B704),
    "SprSetTexture": R(0x37B704, 0x37B78C), "SprSetAnime": R(0x37B78C, 0x37B7F4), "SprSetObj": R(0x37B7F4, 0x37B85C),
    "SprSetEffect": R(0x37B85C, 0x37B8C4), "SprSetAnimeManager": R(0x37B8C4, 0x37B940),
    "SprSetObjctManager": R(0x37B940, 0x37B9BC), "SprSetEffectManager": R(0x37B9BC, 0x37BA38),
    "SprDraw": R(0x37BA38, 0x37BAF0),
}
# Proven dead: the __stack_chk_fail calls (the guard word is read back from the same TLS slot, unchanged).
DEAD = {0x36B8F4, 0x36BC74, 0x36C5A0, 0x3988F0,
        # EffectPlay's sub-effect unlink: the sub-effect is appended after its parent, which stays in the list (so it
        # is never the head), and its own sub-effects were unlinked before it returned (so it is the tail: no next).
        0x3983A4, 0x3983A8, 0x3983C4,
        # PlayDamageEfc's first-number "(+0xbc & 0x30) == 0" exit: bit 4 was tested set just before.
        0x3A2314,
        # Milestone 97: the __stack_chk_fail calls of MtxEfcData::Draw / ReadPackBufferImage / ReadWeaponImage.
        0x36CCE8, 0x39909C, 0x3994B0}
# Open gaps (not dead; not reached with the shipped data): EffectPlay's monster-image LoadCharaImage path (an image
# id >= 0x200 in a btlanm_sp.dat table-6 anime: none in 1.2.0's data).
GAPS = set(range(0x39867C, 0x3986A0, 4)) | {
    # EffectPlay's target child animator popped into an empty animator list: no effect in the data allocates the
    # target's child (layer subtype 1, second use) before any other animator.
    0x39887C,
    # SetViewParam's two key searches finding a negative key index (a negative key start: none in the data; the
    # original's truncating midpoint never ends the search for most such tracks).
    0x36BFBC, 0x36C450}
OPS = {
    0: "_ZN15MtxEfcEventCtrl10InitializeEv", 1: "_ZN10MtxEfcData13KeyFrameParam10InitializeEv",
    2: "_ZN10MtxEfcData13KeyFrameParam4CopyERS0_", 3: "_ZN10MtxEfcData10InitializeEv",
    4: "_ZN10MtxEfcData7SetDataEPci", 5: "_ZN10MtxEfcData7ReleaseEv", 6: "_ZN10MtxEfcData13CalcLoopFrameEii",
    7: "_ZN10MtxEfcData12CalcKeyIndexEii", 8: "_ZN10MtxEfcData18CalcAnchorPositionENS_10AnchorDataE",
    9: "_ZN10MtxEfcData15SetKeyViewParamERNS_13KeyFrameParamEiii",
    10: "_ZN10MtxEfcData26SetKeyViewInterpolateParamERNS_13KeyFrameParamERNS_5LayerEiii",
    11: "_ZN10MtxEfcData12SetViewParamEPNS_13KeyFrameParamEiP10MtxEfcCtrlP15MtxEfcEventCtrlb",
    12: "_ZN10MtxEfcCtrl10InitializeEv", 13: "_ZN10MtxEfcCtrl8FinalizeEv", 14: "_ZN10MtxEfcCtrl7ReleaseEv",
    15: "_ZN10MtxEfcCtrl13SetEffectDataEPci", 16: "_ZN10MtxEfcCtrl13SetEffectDataEP10MtxEfcData",
    17: "_ZN10MtxEfcCtrl8SetImageEiP10MtxTexture", 18: "_ZN10MtxEfcCtrl10SetAnmCtrlEiP10MtxAnmCtrl",
    19: "_ZN10MtxEfcCtrl10SetEfcCtrlEiPS_", 20: "_ZN10MtxEfcCtrl10SetObjCtrlEiP10MtxObjCtrl",
    21: "_ZN10MtxEfcCtrl10SetBaseObjEP10MtxObjCtrl", 22: "_ZN10MtxEfcCtrl12SetTargetObjEP10MtxObjCtrl",
    23: "_ZN10MtxEfcCtrl4ExecEv", 24: "_ZN13MtxEfcManager4ExecEP15MtxEfcEventCtrl",
    25: "_ZN13MtxEfcManager9IsPlayingEv", 26: "_ZN13MtxEfcManager17IsNotCheckPlayingEv",
    27: "_ZN11BattleClass10EffectPlayEiiP10MtxObjCtrlS1_iii", 28: "_ZN11BattleClass10EffectPlayEiiP6BTLACTS1_i",
    29: "_ZN11BattleClass10EffectPlayEiiP6BTLACTS1_ii", 30: "_ZN11BattleClass11FreeEfcCtrlER10MtxEfcCtrl",
    31: "_ZN11BattleClass10SetEfcDataER10MtxEfcCtrlii", 32: "_ZN11BattleClass15EfcCtrlWorkExecEP15MtxEfcEventCtrl",
    33: "_ZN11BattleClass13PlayDamageEfcER6BTLACTb", 34: "_ZN11BattleClass11PlayMissEfcER6BTLACT",
    35: "_ZN11BattleClass11PlayStanEfcER6BTLACT", 36: "_ZN11BattleClass16PlayAttackMotionER6BTLACT",
    37: "_ZN11BattleClass16PlayAttackEffectER6BTLACTb", 38: "_Z8SinToDegf", 39: "_Z8CosToDegf",
    40: "_ZN7color4f8FromRGBAEi",
    41: "_ZN11BattleClass20PlayMagicStartEffectER6BTLACTi",
    42: "_ZN11BattleClass21PlayTargetMagicEffectER8MGC_DATAR6BTLACTb",
    43: "_ZN11BattleClass16PlayActionEffectEiP6BTLACTS1_i", 44: "_ZN11BattleClass18SetTargetPalRotateEi",
    45: "_ZN11BattleClass14InitEffectWorkEi", 46: "_ZN11BattleClass17ReleaseEffectWorkEv",
    47: "_ZN11MtxParticle10InitializeEv", 48: "_ZN11MtxParticle8FinalizeEv", 49: "_ZN10MtxObjCtrl8FinalizeEv",
    # Milestone 97 (60: the texture mode switch, harness-only)
    61: "_ZN17MtxTextureManager3GetEi", 62: "_ZN17MtxTextureManager18AllocReferenceWorkEi",
    63: "_ZN17MtxTextureManager16GetReferenceWorkEi", 64: "_ZN17MtxTextureManager17FreeReferenceWorkEP10MtxTexture",
    65: "_ZN17MtxTextureManager17InitReferenceWorkEii", 66: "_ZN10MtxTexture17InitReferenceWorkEv",
    67: "_ZN11BattleClass19ReadPackBufferImageEiii", 68: "_ZN11BattleClass15ReadWeaponImageEii",
    69: "_ZN10MtxEfcCtrl4DrawER13MtxGraphics3DP8matrix44", 70: "_ZN13MtxEfcManager4DrawER13MtxGraphics3DP8matrix44",
    71: "_ZN11BattleClass15EfcCtrlWorkDrawEP13MtxGraphics3DP8matrix44", 72: "_ZN16MtxSpriteManager5ResetEv",
    73: "_ZN16MtxSpriteManager4SortEv", 74: "_ZN16MtxSpriteManager10SetTextureEP10MtxTextureffffffffiiii",
    75: "_ZN16MtxSpriteManager8SetAnimeEP10MtxAnmCtrli", 76: "_ZN16MtxSpriteManager6SetObjEP10MtxObjCtrli",
    77: "_ZN16MtxSpriteManager9SetEffectEP10MtxEfcCtrli", 79: "_ZN16MtxSpriteManager4DrawER13MtxGraphics3D",
}
SPR_MGR_SYMS = {2: "_ZN16MtxSpriteManager15SetAnimeManagerER13MtxAnmManager",
                3: "_ZN16MtxSpriteManager15SetObjctManagerER13MtxObjManager",
                4: "_ZN16MtxSpriteManager16SetEffectManagerER13MtxEfcManager"}
BATTLE_OPS = {27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 41, 42, 43, 44, 45, 46, 67, 68, 71}
RET_W = {6, 7, 67, 68}     # w0 results
RET_B = {25, 26, 74, 75, 76, 77}  # bool results
RET_X = {27, 28, 29, 33, 34, 35, 61, 62, 63}
# Milestone 97: the graphics object, the float block of op 74, a matrix44, the sprite manager and its nodes.
G3D, FLT, MAT, SPR = BASE + 0xC000, BASE + 0xC700, BASE + 0xC780, BASE + 0xC800
SPRN = SPR + 0x30
GFX = {"PushMatrixEv": 30, "PopMatrixEv": 31, "TranslateEfff": 32, "FlipEi": 33, "RotateRadERK7vector3f": 34,
       "ScaleEffff": 35, "SetBlendModeEi": 36, "SetTransposeMatrixEfffR8matrix44": 37, "FillRectEiiii": 38,
       "DrawRectEiiii": 39, "FillCircleEiifiii": 40, "DrawCircleEiifi": 41, "ResetEnvColorModeEv": 42,
       "DrawImageExER10MtxTextureffffffffiii": 43}


def gfx_hooks(e, lg, sx, st):
    """Milestone 97: every MtxGraphics3D member logged (the known ones with their arguments, as LogGfx in
    efc_cases.cpp; any other as kind 99 + a name hash, which the port never logs: a mismatch)."""
    from unicorn.arm64_const import (UC_ARM64_REG_S2, UC_ARM64_REG_S3, UC_ARM64_REG_S4, UC_ARM64_REG_S5,
                                     UC_ARM64_REG_S6, UC_ARM64_REG_S7)
    S = [UC_ARM64_REG_S0, UC_ARM64_REG_S1, UC_ARM64_REG_S2, UC_ARM64_REG_S3, UC_ARM64_REG_S4, UC_ARM64_REG_S5,
         UC_ARM64_REG_S6, UC_ARM64_REG_S7]
    st.setdefault("axis_bad", 0)

    def f(i):
        return e.uc.reg_read(S[i]) & 0xFFFFFFFF

    def p2(a, b):
        return (a & 0xFFFFFFFF) | (b & 0xFFFFFFFF) << 32

    def mk(kind, name):
        def h(m):
            a = lambda i: m.arg(i)  # noqa: E731
            if kind == 30 or kind == 31 or kind == 42:
                lg(kind)
            elif kind == 32:
                lg(32, f(0), f(1), f(2))
            elif kind in (33, 36):
                lg(kind, sx(a(1)))
            elif kind == 34:
                if struct.unpack("<3f", e.uc.mem_read(a(1), 12)) != (0.0, 0.0, 1.0):
                    st["axis_bad"] += 1
                lg(34, f(0))
            elif kind == 35:
                lg(35, p2(f(0), f(1)), p2(f(2), f(3)))
            elif kind == 37:
                lg(37, f(0), f(1), f(2), a(1))
            elif kind in (38, 39):
                lg(kind, sx(a(1)), sx(a(2)), sx(a(3)), sx(a(4)))
            elif kind == 40:
                lg(40, p2(a(1), a(2)), f(0), p2(a(3), a(4)), sx(a(5)))
            elif kind == 41:
                lg(41, p2(a(1), a(2)), f(0), sx(a(3)))
            elif kind == 43:
                lg(43, a(1), p2(f(0), f(1)), p2(f(2), f(3)), p2(f(4), f(5)))
                lg(44, p2(f(6), f(7)), sx(a(2)), a(3) & 0xFFFFFFFF, sx(a(4)))
            else:
                lg(99, sum(name.encode()) & 0xFFFF)
            return 0
        return h
    for name, addr in e.syms.items():
        if not name.startswith("_ZN13MtxGraphics3D") or not addr:
            continue
        tail = name[len("_ZN13MtxGraphics3D"):].lstrip("0123456789")
        e.hook(addr, mk(GFX.get(tail, 99), name))


def f2u(f):
    return struct.unpack("<I", struct.pack("<f", f))[0]


# ---------------------------------------------------------------------------------------------------------------
# Data

class Pack:
    def __init__(self, raw, addr):
        self.raw, self.addr = raw, addr
        s32 = lambda a: struct.unpack_from("<i", raw, a)[0]  # noqa: E731
        self.types = [s32(4 + 4 * t) for t in range(s32(0))]
        self.counts = [s32(o) for o in self.types]
        self.s32 = s32

    def block(self, t, i):
        so = self.types[t]
        return so, self.s32(so + 4 + 4 * i)   # (the type table's offset, the entry offset in it)


def key_mode(pack, info, key):
    blk = info["so"] + info["off"]
    return struct.unpack_from("<H", pack.raw, blk + pack.s32(blk + 12) + 6 * key + 2)[0]


def efc_info(pack, t, i):
    so, off = pack.block(t, i)
    blk = so + off
    s32, raw = pack.s32, pack.raw
    hdr = blk + s32(blk)
    frames, nl = s32(hdr), s32(hdr + 4)
    lay = blk + s32(blk + 4)
    trk = blk + s32(blk + 8)
    layers = [struct.unpack_from("<Hhhhhh", raw, lay + 16 * k) for k in range(nl)]
    ntr = 0
    for L in layers:
        ntr = max(ntr, L[5] + L[4])
    return {"so": so, "off": off, "frames": frames, "layers": layers, "ntracks": ntr, "trk": trk}


# ---------------------------------------------------------------------------------------------------------------
# The generator

def rnd_float(rng, kind):
    if kind == "deg":
        return rng.choice((0.0, 90.0, 180.0, 270.0, 360.0, -90.0, 45.0, 0.125, -0.125, 719.9, -1000.5,
                           rng.uniform(-720, 720), float(rng.randrange(-400, 400)), rng.uniform(-1e6, 1e6)))
    if kind == "pos":
        return rng.choice((0.0, 100.0, 320.0, -64.0, 192.0, rng.uniform(-400, 700)))
    if kind == "unit":
        return rng.choice((0.0, 1.0, 0.5, 2.0, rng.uniform(0, 2)))
    return rng.uniform(-100, 100)


class Gen:
    def __init__(self, efc, anm, rng):
        self.efc, self.anm, self.rng = efc, anm, rng
        self.valid = [(t, i) for t in range(len(efc.counts)) for i in range(efc.counts[t])]
        self.small = [(t, i) for (t, i) in self.valid if len(efc_info(efc, t, i)["layers"]) <= 24]

    def pick_efc(self, small=True):
        return self.rng.choice(self.small if small and self.rng.random() < 0.8 else self.valid)

    def arena(self):
        rng = self.rng
        ar = bytearray(ARENA)
        for o in OBJ:
            b = bytearray(0x1B8)
            for off, kind in ((0x1C, "pos"), (0x20, "pos"), (0x28, "pos"), (0x2C, "pos"), (0x30, "pos"),
                              (0x64, "unit"), (0x68, "pos"), (0x44, "unit"), (0x48, "unit"), (0x4C, "unit"),
                              (0x50, "unit"), (0x58, "unit"), (0x5C, "unit"), (0x60, "unit")):
                struct.pack_into("<f", b, off, rnd_float(rng, kind))
            struct.pack_into("<i", b, 0x40, rng.choice((0, 1, 2)))
            b[0x170] = rng.choice((0, 0, 1))
            b[0x19] = b[0x1A] = 1
            # its animator (+0x70): a plain record, no anime data
            struct.pack_into("<f", b, 0x70 + 0x94, 1.0)
            struct.pack_into("<i", b, 0x70 + 0x84, rng.randrange(0, 4))
            ar[o - BASE:o - BASE + 0x1B8] = b
        for k, a in enumerate(ACT):
            b = bytearray(0x850)
            struct.pack_into("<i", b, 0x14, rng.choice((0, 0, 1, 1, 2)))
            struct.pack_into("<i", b, 4, rng.choice((0, 1, 2, 3, 4, -1)))
            struct.pack_into("<I", b, 0xB4, rng.choice((0, 0, 0x10, 0x20, 0x30, rng.getrandbits(8))))
            struct.pack_into("<I", b, 0xBC, rng.choice((0x10, 0x20, 0x30, 0x10, 0, 0x3F0, rng.getrandbits(10))))
            struct.pack_into("<i", b, 0xC8, rng.choice((0, 1, 9, 10, 99, 100, 999, 9999, -5, -120, 12345,
                                                         rng.randrange(-9999, 9999))))
            struct.pack_into("<i", b, 0xD0, rng.choice((0, 7, 42, -300, 1000, rng.randrange(-9999, 9999))))
            hand = rng.choice((0, 1))
            struct.pack_into("<i", b, 0x178, hand)
            for hnd in (0, 1):
                struct.pack_into("<i", b, 0x164 + 4 * hnd, rng.choice((1, 2, 3, 4, 0, 7)))
                struct.pack_into("<i", b, 0x16C + 4 * hnd, rng.choice((0, 1, 1)))
            struct.pack_into("<i", b, 0x17C, rng.choice((0, 1, 2, 3, 4, 4)))
            struct.pack_into("<Q", b, 0x648, OBJ[k % 3])
            b[0x83C] = rng.choice((0, 0, 1))
            ar[a - BASE:a - BASE + 0x850] = b
        bs = bytearray(0x440)
        bs[0x7DB3 - 0x7D80] = rng.choice((0, 1))
        bs[0x7DE8 - 0x7D80] = rng.choice((0, 4, rng.getrandbits(8)))
        nt = rng.choice((0, 1, 1, 2, 3))
        struct.pack_into("<i", bs, 0x7E9C - 0x7D80, nt)
        for i in range(3):
            struct.pack_into("<Q", bs, 0x7EA0 - 0x7D80 + 8 * i, rng.choice(ACT))
        bs[0x81A8 - 0x7D80] = 1 if rng.random() < 0.2 else 0
        t, i = self.pick_efc()
        struct.pack_into("<iii", bs, 0x81AC - 0x7D80, t, i, rng.choice((-1, 0, 1, 2)))
        ar[0xA000:0xA440] = bs
        for k in range(8):  # textures: +0x70 the owning texture manager (FreeReferenceWork's this) or none
            struct.pack_into("<Q", ar, TEX - BASE + 0x80 * k + 0x70, TM if rng.random() < 0.8 else 0)
        for k in range(4):
            struct.pack_into("<i", ar, REF - BASE + 0x60 * k + 0x58, rng.choice((0, 1, 2, 3, 5, 7, -1)))
            it = ITEM - BASE + 0x60 * k
            struct.pack_into("<hhhhhhh", ar, it + 0x4E, rng.choice((-1, 0, 1, 3, 7)), rng.randrange(0, 4), 0, 0,
                             rng.randrange(0, 3), rng.choice((0, 1, 2, 5, 9, 0)), rng.choice((-1, 0, 1, 2)))
            struct.pack_into("<h", ar, it + 0x56, rng.randrange(0, 3))
            struct.pack_into("<h", ar, it + 0x58, rng.choice((0, 1, 2, 5, 9, 30, 200)))
            struct.pack_into("<h", ar, it + 0x5A, rng.choice((-1, 0, 1, 2)))
        return ar

    def pools(self):
        return [(50, [EFC_MGR, EFC[0], len(EFC), 0x168, 0, 0, 0, 0]),
                (50, [ANM_MGR, ANM[0], len(ANM), 0xF0, 1, 0, 0, 0])]

    def case(self):
        rng = self.rng
        ar = self.arena()
        ops = self.pools()
        if rng.random() < 0.6:
            self.sim(ops)
        else:
            self.helpers(ops)
        return {"arena": bytes(ar), "lang": rng.randrange(0, 6), "party": rng.randrange(0, 5), "ops": ops}

    def start(self, ops):
        rng = self.rng
        k = rng.choice((27, 27, 27, 28, 29, 33, 33, 34, 35, 36, 37))
        if k == 27:
            t, i = self.pick_efc()
            if rng.random() < 0.05:
                t, i = rng.choice(((t, 999), (99, 0), (-1, 0), (t, -1)))
            ops.append((27, [t, i, rng.choice(OBJ + [0]), rng.choice(OBJ + [0, 0]), rng.choice((-1, 0, 1, 2, 3)),
                             rng.choice((7, 1, 2, 3)), rng.choice((-1, 0, 1, 2, 3, 4)), 0]))
        elif k in (28, 29):
            t, i = self.pick_efc()
            ops.append((k, [t, i, rng.choice(ACT + [0]), rng.choice(ACT + [0]), rng.choice((7, 1, 2)),
                            rng.choice((7, 1, 2)), 0, 0]))
        elif k == 33:
            ops.append((33, [rng.choice(ACT), rng.choice((0, 1)), 0, 0, 0, 0, 0, 0]))
        elif k in (34, 35, 36):
            ops.append((k, [rng.choice(ACT)] + [0] * 7))
        else:
            ops.append((37, [rng.choice(ACT), rng.choice((0, 1)), 0, 0, 0, 0, 0, 0]))

    def sim(self, ops):
        """Effects started by the battle callers, then the manager run tick by tick."""
        rng = self.rng
        for _ in range(rng.choice((1, 1, 2, 3))):
            self.start(ops)
        ticks = rng.choice((1, 3, 8, 20, 40))
        for tk in range(ticks):
            r = rng.random()
            if r < 0.06:  # jump an effect near its end (the release path)
                e = rng.choice(EFC[18:])
                ops.append((51, [e + 0x34, f2u(rng.choice((50.0, 58.5, 59.0, 118.0, 1798.0, 5.0))), 0, 0, 0, 0, 0, 0]))
            elif r < 0.09:
                self.start(ops)
            elif r < 0.11:
                e = rng.choice(EFC[18:])
                ops.append((30, [e] + [0] * 7))
            elif r < 0.13:
                ops.append((51, [rng.choice(EFC[18:]) + 0x1C, rng.choice((0, 1)), 0, 0, 0, 0, 0, 0]))
            elif r < 0.15:
                ops.append((51, [rng.choice(EFC[18:]) + 0x3C, rng.choice((0, 1)), 0, 0, 0, 0, 0, 0]))
            if rng.random() < 0.5:
                ops.append((32, [rng.choice((EV, EV, 0))] + [0] * 7))
            else:
                ops.append((24, [EFC_MGR, rng.choice((EV, EV2, 0))] + [0] * 6))
            if rng.random() < 0.3:
                ops.append((rng.choice((25, 26)), [EFC_MGR] + [0] * 7))
        if rng.random() < 0.3:
            ops.append((13, [rng.choice(EFC[:4])] + [0] * 7))

    def helpers(self, ops):
        """An effect's data set directly, then its helpers with valid indexes."""
        rng = self.rng
        e = rng.choice(EFC[:4])
        t, i = self.pick_efc()
        info = efc_info(self.efc, t, i)
        so = self.efc.addr + info["so"]
        ops.append((15, [e, so, info["off"], 0, 0, 0, 0, 0]))
        d = e + 0x40
        nl = len(info["layers"])
        ntr = max(info["ntracks"], 1)
        ops.append((21, [e, rng.choice(OBJ), 0, 0, 0, 0, 0, 0]))
        ops.append((22, [e, rng.choice(OBJ), 0, 0, 0, 0, 0, 0]))
        if rng.random() < 0.7:
            ops.append((51, [e + 0x110, 640, 0, 0, 0, 0, 0, 0]))
            ops.append((51, [e + 0x114, 384, 0, 0, 0, 0, 0, 0]))
        frames = max(info["frames"], 1)
        for _ in range(rng.randrange(2, 14)):
            k = rng.choice([6, 7, 7, 8, 8, 9, 9, 9, 10, 10, 10, 11, 11, 11, 11, 23, 23, 38, 39, 40, 0, 1, 2, 3, 4, 5,
                            16, 17, 18, 19, 20, 12, 14, 31, 13])
            tm = rng.choice((0, 1, frames // 2, frames - 1, frames, frames + 7, rng.randrange(0, frames + 1), -3))
            if k in (6, 7):
                ops.append((k, [d, rng.randrange(0, ntr), tm, 0, 0, 0, 0, 0]))
            elif k == 8:
                a = rng.choice((0, 1, 2, 3, 4, 5, 6, 7, 0xFF, rng.randrange(0, 8))) | \
                    rng.choice((0, 1, 2)) << 8 | rng.choice((0, 1, 2, 3, 4, 5, 6, 9, 0xFE)) << 16 | \
                    rng.choice((0, 1, 2)) << 24
                ops.append((8, [d, a, 0, 0, 0, 0, 0, 0]))
            elif k in (9, 10):
                L = rng.randrange(0, nl) if nl else 0
                lay = info["layers"][L] if nl else (0, 0, 0, 0, 0, 0)
                tr = rng.randrange(0, 9)
                kind = lay[1] if rng.random() < 0.7 else rng.randrange(0, 9)
                # a key inside the track's keys (the track the layer's own track tr names)
                tix = lay[5] + min(tr, max(lay[4] - 1, 0))
                rec = info["trk"] + 10 * tix
                kn, ks = struct.unpack_from("<hh", self.efc.raw, rec + 2)
                if kn < 2:
                    continue
                key = ks + rng.randrange(0, kn - 1)
                if k == 10 and key_mode(self.efc, info, key) != 1:  # (mode 0: the uninitialised-stack store)
                    continue
                kfr = struct.unpack_from("<h", self.efc.raw, self.efc.s32(self.efc.types[t] + info["off"] + 12) +
                                         self.efc.types[t] + info["off"] + 6 * (key + 1))[0]
                if k == 9:
                    ops.append((9, [d, K1, kind, tr, key, 0, 0, 0]))
                else:
                    lay_addr = LAYER
                    ops.append((51, [LAYER, 0 | (kind & 0xFFFF) << 16, 0, 0, 0, 0, 0, 0]))
                    ops.append((10, [d, rng.choice((K1, K2)), lay_addr, rng.randrange(0, 8), key,
                                     rng.choice((kfr - 1, kfr, tm, kfr - 3)), 0, 0]))
            elif k in (11, 23):
                if k == 23:
                    ops.append((51, [e + 0x34, f2u(float(tm)), 0, 0, 0, 0, 0, 0]))
                    ops.append((51, [e + 0x1B, rng.choice((0, 1)), 0, 0, 0, 0, 0, 0]))
                    ops.append((23, [e] + [0] * 7))
                else:
                    kf = rng.choice(("own", "own", "k1"))
                    ops.append((11, [d, "kfps:%x" % e if kf == "own" else K1, tm, rng.choice((e, e, 0)),
                                     rng.choice((EV, 0)), rng.choice((0, 1)), 0, 0]))
            elif k in (38, 39):
                ops.append((k, [f2u(rnd_float(rng, "deg"))] + [0] * 7))
            elif k == 40:
                ops.append((40, [COL, rng.getrandbits(32)] + [0] * 6))
            elif k == 0:
                ops.append((0, [rng.choice((EV, EV2))] + [0] * 7))
            elif k == 1:
                ops.append((1, [rng.choice((K1, K2))] + [0] * 7))
            elif k == 2:
                ops.append((2, [K1, K2] + [0] * 6))
            elif k == 3:
                ops.append((3, [rng.choice((DD, DD2))] + [0] * 7))
            elif k == 4:
                t2, i2 = self.pick_efc()
                inf2 = efc_info(self.efc, t2, i2)
                ops.append((4, [DD, self.efc.addr + inf2["so"], inf2["off"], 0, 0, 0, 0, 0]))
            elif k == 5:
                ops.append((5, [rng.choice((DD, DD2))] + [0] * 7))
            elif k == 16:
                t2, i2 = self.pick_efc()
                inf2 = efc_info(self.efc, t2, i2)
                ops.append((4, [DD, self.efc.addr + inf2["so"], inf2["off"], 0, 0, 0, 0, 0]))
                ops.append((16, [rng.choice(EFC[4:8]), rng.choice((DD, DD, 0)), 0, 0, 0, 0, 0, 0]))
            elif k in (17, 18, 19, 20):
                ops.append((k, [e, rng.choice((0, 1, nl - 1, nl, -1, 2)) & 0xFFFFFFFF,
                                rng.choice((TEX, ANM[47], EFC[23], OBJ[0], 0)), 0, 0, 0, 0, 0]))
            elif k in (12, 14):
                ops.append((k, [rng.choice(EFC[4:8])] + [0] * 7))
            elif k == 31:
                t2, i2 = self.pick_efc()
                ops.append((31, [rng.choice(EFC[4:8]), t2, i2, 0, 0, 0, 0, 0]))
            elif k == 13:
                ops.append((13, [e] + [0] * 7))
                break


def directed(efc, anm):
    """Fixed hand-built cases for the rare paths (their template arena from a seeded stream of their own)."""
    rng = random.Random(93093)
    gen = Gen(efc, anm, rng)
    out = []
    # (1) every effect id of type 0 (damage / miss / stun) and type 4's first ten, run to the end.
    for (t, i) in [(0, k) for k in range(efc.counts[0])] + [(4, k) for k in range(10)] + [(7, 3), (6, 0)]:
        c = gen.case()
        ops = gen.pools()
        ops.append((27, [t, i, OBJ[0], OBJ[1], 1, 7, 2, 0]))
        info = efc_info(efc, t, i)
        for tk in range(min(info["frames"] + 2, 70)):
            ops.append((32, [EV] + [0] * 7))
            ops.append((25, [EFC_MGR] + [0] * 7))
        c["ops"] = ops
        out.append(c)
    # (2) the anime layer subtypes 0..7 and 6 with id 0, from the effects that hold them (first two of each).
    seen = {}
    for (t, i) in gen.valid:
        info = efc_info(efc, t, i)
        if len(info["layers"]) > 40:
            continue
        for L in info["layers"]:
            if L[0] == 0 and L[1] in (2, 3) and seen.get((L[2], L[3] == 0), 0) < 2:
                seen[(L[2], L[3] == 0)] = seen.get((L[2], L[3] == 0), 0) + 1
                c = gen.case()
                ops = gen.pools()
                ops.append((27, [t, i, OBJ[0], OBJ[1], 0, 7, rng.choice((1, 2, 3, 4)), 0]))
                ops += [(32, [EV] + [0] * 7)] * 4
                ops.append((13, [EFC[0]] + [0] * 7))
                c["ops"] = ops
                out.append(c)
                break
    # (3) the release: an auto-release effect at its length, a held one (+0x1c), an exhausted pool.
    for k in range(6):
        c = gen.case()
        ops = gen.pools()
        if k == 5:  # pool of 1
            ops = [(50, [EFC_MGR, EFC[0], 1, 0x168, 0, 0, 0, 0]), gen.pools()[1]]
        ops.append((27, [0, 0, OBJ[0], 0, -1, 7, -1, 0]))
        ops.append((27, [4, 3, OBJ[1], OBJ[2], -1, 7, -1, 0]))
        ops.append((51, [EFC[23 if k != 5 else 0] + 0x34, f2u(200.0), 0, 0, 0, 0, 0, 0]))
        if k % 2:
            ops.append((51, [EFC[23] + 0x1C, 1, 0, 0, 0, 0, 0, 0]))
        ops += [(24, [EFC_MGR, EV] + [0] * 6), (25, [EFC_MGR] + [0] * 7), (26, [EFC_MGR] + [0] * 7)] * 3
        c["ops"] = ops
        out.append(c)
    # (4) synthetic tables (SYN): loops with an end frame, a negative key start, a layer without tracks, an event
    # layer with loops; SetData on a block whose count word is >= 1.
    for k in range(24):
        c = gen.case()
        ar = bytearray(c["arena"])
        syn(ar, random.Random(9300 + k))
        c["arena"] = bytes(ar)
        ops = gen.pools()
        for tm in range(0, 40, 3 if k % 2 else 5):
            ops.append((11, [SYND, SYNK, tm + k % 3, 0, EV, k % 4 == 3, 0, 0]))
            ops.append((6, [SYND, k % 8, tm, 0, 0, 0, 0, 0]))
            ops.append((7, [SYND, (k + tm) % 16, tm, 0, 0, 0, 0, 0]))
        ops.append((4, [DD2, SYNBLK, 0, 0, 0, 0, 0, 0]))
        c["ops"] = ops
        out.append(c)
    # (5) owned data released (+0 / +0x40 set), SetEffectData with no buffer, a Release with slots.
    for k in range(4):
        c = gen.case()
        ops = gen.pools()
        t, i = gen.valid[k * 7 % len(gen.valid)]
        info = efc_info(efc, t, i)
        ops.append((15, [EFC[1], efc.addr + info["so"], info["off"], 0, 0, 0, 0, 0]))
        ops.append((51, [EFC[1] + 0x40, 1, 0, 0, 0, 0, 0, 0]))
        ops.append(((14, 13, 15, 16)[k], [EFC[1], 0, 0, 0, 0, 0, 0, 0]))
        ops.append((4, [DD, efc.addr + info["so"], info["off"], 0, 0, 0, 0, 0]))
        ops.append((51, [DD, 1, 0, 0, 0, 0, 0, 0]))
        ops.append((5, [DD] + [0] * 7))
        c["ops"] = ops
        out.append(c)
    # (6) FreeEfcCtrl on started effects; IsNotCheckPlaying true; a sub-effect at its owner's head / tail.
    for k in range(6):
        c = gen.case()
        ops = gen.pools()
        ops.append((27, [4, k, OBJ[0], OBJ[1], -1, 7, -1, 0]))
        ops.append((27, [0, k % 4, OBJ[2], 0, -1, 7, -1, 0]))
        ops.append((51, [EFC[22] + 0x3C, 1, 0, 0, 0, 0, 0, 0]))
        ops += [(26, [EFC_MGR] + [0] * 7), (25, [EFC_MGR] + [0] * 7), (30, [EFC[23]] + [0] * 7),
                (30, [EFC[22]] + [0] * 7), (24, [EFC_MGR, EV] + [0] * 6)]
        c["ops"] = ops
        out.append(c)
    for k in range(6):  # a held sub-effect finalized while it is its owner list's head / tail / has a next
        c = gen.case()
        ops = gen.pools()
        t, i = ((1, 9), (1, 25), (1, 43), (4, 14), (4, 17), (4, 19))[k]
        ops.append((27, [t, i, OBJ[0], OBJ[1], -1, 7, -1, 0]))
        for sub in EFC[18:23]:
            if k < 4:
                ops.append((51, [EFC_MGR + (0 if k % 2 else 8), sub & 0xFFFFFFFF, 0, 0, 0, 0, 0, 0]))
                ops.append((51, [EFC_MGR + (4 if k % 2 else 12), sub >> 32, 0, 0, 0, 0, 0, 0]))
            else:
                ops.append((51, [sub + 8, EFC[3] & 0xFFFFFFFF, 0, 0, 0, 0, 0, 0]))
                ops.append((51, [sub + 12, EFC[3] >> 32, 0, 0, 0, 0, 0, 0]))
        ops.append((13, [EFC[23]] + [0] * 7))
        c["ops"] = ops
        out.append(c)
    # (6b) track 0 of a kind-5 layer interpolated (1, 57 / 1, 58: their sub-anime cells).
    for k in range(8):
        c = gen.case()
        t, i = ((1, 57), (1, 58), (1, 76), (1, 85))[k % 4]
        info = efc_info(efc, t, i)
        ops = gen.pools()
        ops.append((15, [EFC[0], efc.addr + info["so"], info["off"], 0, 0, 0, 0, 0]))
        for li, L in enumerate(info["layers"]):
            if L[0] == 0 and L[1] in (5, 7):
                rec = info["trk"] + 10 * L[5]
                kn, ks = struct.unpack_from("<hh", efc.raw, rec + 2)
                ops.append((51, [LAYER, L[1] << 16, 0, 0, 0, 0, 0, 0]))
                for key in range(ks, ks + max(kn - 1, 0)):
                    if key_mode(efc, info, key) != 1:
                        continue
                    ops.append((10, [EFC[0] + 0x40, K1, LAYER, 0, key, key * 3 + k, 0, 0]))
                ops.append((51, [LAYER, 7 << 16, 0, 0, 0, 0, 0, 0]))
                if kn >= 2 and key_mode(efc, info, ks) == 1:
                    ops.append((10, [EFC[0] + 0x40, K2, LAYER, 0, ks, k, 0, 0]))
        c["ops"] = ops
        out.append(c)
    # (7) PlayDamageEfc with an empty pool (returns 0), PlayAttackMotion / PlayAttackEffect with a null target.
    for k in range(6):
        c = gen.case()
        ar = bytearray(c["arena"])
        a = ACT[k % 4]
        o = struct.unpack_from("<Q", ar, a - BASE + 0x648)[0]
        ar[o - BASE + 0x170] = 0
        ar[0xA000 + 0x7DE8 - 0x7D80] = 0
        struct.pack_into("<I", ar, a - BASE + 0xBC, 0x10)
        struct.pack_into("<i", ar, 0xA000 + 0x7E9C - 0x7D80, 2)
        struct.pack_into("<Q", ar, 0xA000 + 0x7EA0 - 0x7D80, 0)
        ar[0xA000 + 0x81A8 - 0x7D80] = k % 2
        struct.pack_into("<iii", ar, 0xA000 + 0x81AC - 0x7D80, 99, 0, -1)
        struct.pack_into("<I", ar, a - BASE + 0xB4, 0)
        struct.pack_into("<i", ar, a - BASE + 0x17C, 1)
        struct.pack_into("<h", ar, ITEM - BASE + 0x58, 0x7FFF)
        c["arena"] = bytes(ar)
        ops = [(50, [EFC_MGR, EFC[0], 0, 0x168, 0, 0, 0, 0]), gen.pools()[1]]
        ops += [(33, [a, 1, 0, 0, 0, 0, 0, 0]), (36, [a] + [0] * 7), (37, [a, 1, 0, 0, 0, 0, 0, 0])]
        c["ops"] = ops
        out.append(c)
    return out


class Gen94:
    """Milestone 94's cases (their own seeded stream: the older cases are unchanged): PlayMagicStartEffect,
    PlayTargetMagicEffect, PlayActionEffect, SetTargetPalRotate, InitEffectWork / ReleaseEffectWork and the pools'
    Initialize / Finalize, then the effects run to their end."""

    def __init__(self, efc, anm, seed):
        self.rng = random.Random(seed)
        self.gen = Gen(efc, anm, self.rng)
        self.efc = efc

    def arena(self):
        rng = self.rng
        ar = bytearray(self.gen.arena())
        n4 = self.efc.counts[4]
        for k, m in enumerate(MGC):
            o = m - BASE
            ids = lambda: rng.choice((0, 0, -1, 1, 2, rng.randrange(1, n4 + 1), rng.randrange(1, n4 + 1), n4 + 5))  # noqa
            struct.pack_into("<hhh", ar, o + 0x46, ids(), ids(), ids())
            ar[o + 0x4E] = rng.choice((0, 1, 2, 0xFF, rng.getrandbits(8)))
            ar[o + 0x4F] = rng.choice((0, 1, 2, 0xFF))
            ar[o + 0x50] = rng.choice((0, 1, 2, 0xFF))
            ar[o + 0x52] = rng.choice((0, 0, 1, 2, 5, 27, 28, 100, 255))
            struct.pack_into("<H", ar, o + 0x56, rng.choice((0, 2, 4, 8, 0xE, 0x200, rng.getrandbits(16))))
        bs = 0xA000 - 0x7D80
        struct.pack_into("<i", ar, bs + 0x7E9C, rng.choice((1, 1, 2, 3, 4, 0, -1)))
        for i in range(4):
            struct.pack_into("<Q", ar, bs + 0x7EA0 + 8 * i, rng.choice(ACT))
        ar[bs + 0x7DE8] = rng.choice((0, 4, 0xFF, rng.getrandbits(8)))
        for a in ACT:
            o = a - BASE
            struct.pack_into("<I", ar, o + 0xBC, rng.choice((0, 4, 0x10, 0x14, 0x3F0, 0x3F4, rng.getrandbits(12))))
            struct.pack_into("<i", ar, o + 0x14, rng.choice((0, 0, 1, 1, 2)))
            struct.pack_into("<Q", ar, o + 0x448, rng.choice(ACT + [0, 0]))
            ar[o + 0x62A] = 0
        for k, ob in enumerate(OBJ):  # the objects' image lists (animator +0x28 / +0x30 = object +0x98 / +0xA0)
            n = rng.choice((0, 0, 1, 2, 3, -1))
            struct.pack_into("<i", ar, ob - BASE + 0xA0, n)
            struct.pack_into("<Q", ar, ob - BASE + 0x98, IMGL + 0x20 * k)
            for j in range(4):
                struct.pack_into("<Q", ar, IMGL - BASE + 0x20 * k + 8 * j, TEX + 0x80 * rng.randrange(0, 8))
        for k in range(8):
            struct.pack_into("<i", ar, TEX - BASE + 0x80 * k + 0x58, rng.randrange(0, 40))
        # the managers' counts / arrays (+0x18 / +0x20)
        for mgr, arr, n in ((EFC_MGR, EFC[0], len(EFC)), (ANM_MGR, ANM[0], len(ANM)), (OBJ_MGR, OBJP[0], 4),
                            (PAR_MGR, PARP[0], 4)):
            cnt = n if rng.random() < 0.85 else rng.choice((0, 1, -1))
            struct.pack_into("<iiQ", ar, mgr - BASE + 0x18, cnt, 0, arr)
        for p in PARP:
            ar[p - BASE] = rng.choice((0, 1))
            for off in range(0x1C, 0x1D0, 4):
                struct.pack_into("<I", ar, p - BASE + off, rng.getrandbits(32))
        for ob in OBJP:
            src = rng.choice(OBJ)
            ar[ob - BASE:ob - BASE + 0x1B8] = ar[src - BASE:src - BASE + 0x1B8]
            ar[ob - BASE] = rng.choice((0, 1))
            struct.pack_into("<i", ar, ob - BASE + 0xA0, 0)
        return ar

    def start(self, ops):
        rng = self.rng
        k = rng.choice((41, 42, 42, 42, 43, 43, 44))
        n3, n1 = self.efc.counts[3], self.efc.counts[1]
        if k == 41:
            ops.append((41, [rng.choice(ACT), rng.choice((rng.randrange(0, n3), rng.randrange(0, n3), -1, n3 + 2)),
                             0, 0, 0, 0, 0, 0]))
        elif k == 42:
            ops.append((42, [rng.choice(MGC), rng.choice(ACT), rng.choice((0, 1, 1)), 0, 0, 0, 0, 0]))
        elif k == 43:
            act, oth = rng.choice(ACT + [0]), rng.choice(ACT + [0, 0])
            if not act and not oth:
                act = ACT[0]
            ops.append((43, [rng.choice((rng.randrange(0, n1), rng.randrange(0, n1), 0x15, 6, 0x19)), act, oth,
                             rng.choice((7, 7, 1, 2)), 0, 0, 0, 0]))
        else:
            ops.append((44, [rng.choice((0xFFFFFFFF, 0xFF0000FF, rng.getrandbits(32)))] + [0] * 7))

    def case(self):
        rng = self.rng
        ar = self.arena()
        ops = self.gen.pools()
        if rng.random() < 0.25:
            ops.append((45, [rng.choice((0x23, 0, 5))] + [0] * 7))
        for _ in range(rng.choice((1, 1, 2, 3))):
            self.start(ops)
        for _ in range(rng.choice((1, 3, 8, 20))):
            if rng.random() < 0.05:
                self.start(ops)
            ops.append((32, [EV] + [0] * 7) if rng.random() < 0.5 else (24, [EFC_MGR, EV] + [0] * 6))
            if rng.random() < 0.2:
                ops.append((25, [EFC_MGR] + [0] * 7))
        r = rng.random()
        if r < 0.3:
            ops.append((46, [0] * 8))
        elif r < 0.4:
            ops.append((45, [0x23] + [0] * 7))
        elif r < 0.5:
            ops.append((rng.choice((47, 48, 49)), [rng.choice(PARP) if rng.random() < 0.5 else rng.choice(OBJP)] +
                        [0] * 7))
            if ops[-1][0] == 49:
                ops[-1] = (49, [rng.choice(OBJP + OBJ)] + [0] * 7)
            else:
                ops[-1] = (ops[-1][0], [rng.choice(PARP)] + [0] * 7)
        return {"arena": bytes(ar), "lang": rng.randrange(0, 6), "party": rng.randrange(0, 5), "ops": ops}


class Gen97:
    """Milestone 97's cases (their own seeded stream): the texture manager's reference work and the battle's effect
    image loaders run for real (op 60), effects started and run, then drawn every tick (MtxEfcCtrl / MtxEfcManager /
    EfcCtrlWorkDraw, the sprite manager's passes), with direct texture-manager and sprite-manager calls."""

    def __init__(self, efc, anm, seed):
        self.rng = random.Random(seed)
        self.g94 = Gen94(efc, anm, seed + 1)
        self.g94.rng = self.g94.gen.rng = self.rng
        self.efc = efc

    def arena(self):
        rng = self.rng
        ar = bytearray(self.g94.arena())
        ntex = rng.choice((8, 8, 8, 6, 1))
        lo, hi = rng.choice(((2, 7), (2, 7), (0, 7), (1, 5), (3, 3), (5, 2), (0, 0)))
        struct.pack_into("<Qiii", ar, TM - BASE, TEX, ntex, lo, hi)
        ar[TEX - BASE:TEX - BASE + 0x400] = b"\0" * 0x400
        for k in range(8):
            t = TEX - BASE + 0x78 * k
            struct.pack_into("<iii", ar, t + 0x58, k, rng.choice((0, 0, 0x1000000, 0x1010003, rng.getrandbits(25))),
                             rng.choice((0, 0, 0, 1, 2, 5, -1)))
            struct.pack_into("<ii", ar, t + 0x38, rng.choice((32, 64, 128)), rng.choice((32, 64, 128)))
        struct.pack_into("<i", ar, TEX - BASE - 0x18, rng.choice((0, 1, 2)))  # record -1's count word
        for k in range(8):
            struct.pack_into("<f", ar, FLT - BASE + 4 * k, rnd_float(rng, rng.choice(("pos", "unit"))))
        for k in range(16):
            struct.pack_into("<f", ar, MAT - BASE + 4 * k, rnd_float(rng, "unit"))
        struct.pack_into("<iiQ", ar, SPR - BASE + 0x18, rng.choice((20, 20, 20, 3, 1, 0)), 0, SPRN)
        for ob in OBJ:
            struct.pack_into("<i", ar, ob - BASE + 0x160, rng.choice((0, 1, 5, 10, -1)))
        if rng.random() < 0.6:  # a linked object list (the sprite pass's SetObjctManager)
            o = OBJ_MGR - BASE
            struct.pack_into("<Q", ar, o, OBJ[0])
            struct.pack_into("<Q", ar, OBJ[0] - BASE + 8, OBJ[1])
            struct.pack_into("<Q", ar, OBJ[1] - BASE + 8, OBJ[2] if rng.random() < 0.5 else 0)
            struct.pack_into("<Q", ar, OBJ[2] - BASE + 8, 0)
            ar[OBJ[1] - BASE + 0x19] = rng.choice((0, 1))
        return ar

    def sprite_pass(self, ops):
        rng = self.rng
        ops.append((72, [SPR] + [0] * 7))
        if rng.random() < 0.7:
            ops.append((78, [SPR, 3, OBJ_MGR, 0, 0, 0, 0, 0]))
        if rng.random() < 0.5:
            ops.append((78, [SPR, 4, EFC_MGR, 0, 0, 0, 0, 0]))
        else:
            for e in rng.sample(EFC[14:], rng.randrange(0, 6)):
                ops.append((77, [SPR, e, rng.choice((0, 3, 7, 9, -2)), 0, 0, 0, 0, 0]))
        if rng.random() < 0.3:
            ops.append((78, [SPR, 2, ANM_MGR, 0, 0, 0, 0, 0]))
        for _ in range(rng.choice((0, 0, 1, 2))):
            ops.append((rng.choice((74, 75, 76)), [SPR, rng.choice((TEX + 0x78 * rng.randrange(0, 8), ANM[40], OBJ[2], 0)),
                                                   rng.choice((0, 2, 8, -1)), rng.choice((0, 1)), rng.getrandbits(32),
                                                   rng.choice((1, 9)), 0, 0]))
        if rng.random() < 0.9:
            ops.append((73, [SPR] + [0] * 7))
        ops.append((79, [SPR, G3D] + [0] * 6))

    def direct(self, ops):
        rng = self.rng
        k = rng.choice((61, 62, 63, 63, 64, 65, 66, 67, 67, 68))
        tex = TEX + 0x78 * rng.randrange(0, 8)
        ids = (0, 0x1000000, 0x1010003, 0x2000005, 0x1000001 | 3 << 16, rng.getrandbits(26))
        if k == 61:
            ops.append((61, [TM, rng.choice((-1, 0, 3, 5, 7, 8, 100))] + [0] * 6))
        elif k in (62, 63):
            ops.append((k, [TM, rng.choice(ids)] + [0] * 6))
        elif k == 64:
            ops.append((64, [TM, tex] + [0] * 6))
        elif k == 65:
            ops.append((65, [TM, rng.choice((0, 2, -4, 5, 9)), rng.choice((7, 99, 3, -1, 1))] + [0] * 5))
        elif k == 66:
            ops.append((66, [tex] + [0] * 7))
        elif k == 67:
            ops.append((67, [rng.choice((0, 1, 2, 5)), rng.randrange(0, 40), rng.choice((0, 0, 1, 3))] + [0] * 5))
        else:
            ops.append((68, [rng.randrange(0, 30), rng.choice((0, 1, 2))] + [0] * 6))

    def draw(self, ops):
        rng = self.rng
        r = rng.random()
        if r < 0.35:
            ops.append((71, [G3D, rng.choice((0, 0, MAT))] + [0] * 6))
        elif r < 0.5:
            ops.append((70, [EFC_MGR, G3D, rng.choice((0, MAT))] + [0] * 5))
        elif r < 0.65:
            ops.append((69, [rng.choice(EFC[12:]), G3D, rng.choice((0, MAT))] + [0] * 5))
        else:
            self.sprite_pass(ops)

    def case(self):
        rng = self.rng
        ar = self.arena()
        ops = self.g94.gen.pools()
        ops.append((60, [0] * 8))
        if rng.random() < 0.3:
            ops.append((65, [TM, rng.choice((2, 0, 3)), rng.choice((7, 99, 5))] + [0] * 5))
        for _ in range(rng.choice((1, 1, 2, 3))):
            (self.g94.start if rng.random() < 0.4 else self.g94.gen.start)(ops)
        for _ in range(rng.choice((1, 3, 6, 12, 25))):
            if rng.random() < 0.05:
                self.g94.gen.start(ops)
            if rng.random() < 0.15:
                self.direct(ops)
            ops.append((32, [EV] + [0] * 7) if rng.random() < 0.5 else (24, [EFC_MGR, EV] + [0] * 6))
            self.draw(ops)
            if rng.random() < 0.04:
                e = rng.choice(EFC[18:])
                ops.append((30, [e] + [0] * 7))
        if rng.random() < 0.3:
            ops.append((46, [0] * 8))
        return {"arena": bytes(ar), "lang": rng.randrange(0, 6), "party": rng.randrange(0, 5), "ops": ops}


def directed97(efc, anm):
    """Milestone 97's fixed cases: every effect with a rectangle (kind 5) or circle (kind 7) layer started in both
    variants and drawn each tick through its length; animators with +0x19 in the sprite pass's SetAnimeManager."""
    g = Gen97(efc, anm, 97097)
    out = []
    picks = []
    for (t, i) in g.g94.gen.valid:
        info = efc_info(efc, t, i)
        kinds = {L[1] for L in info["layers"] if L[0] == 0}
        if kinds & {5, 7}:
            picks.append((t, i, info["frames"]))
    for n, (t, i, frames) in enumerate(picks):
        c = g.case()
        ops = g.g94.gen.pools() + [(60, [0] * 8)]
        ops.append((27, [t, i, OBJ[0], OBJ[1], (-1, 0, 1)[n % 3], 7, 2, 0]))
        for tk in range(min(frames + 1, 90)):
            ops.append((32, [EV] + [0] * 7))
            if tk % 4 == 3:
                g.sprite_pass(ops)
            else:
                ops.append((71, [G3D, MAT if n % 2 else 0] + [0] * 6))
        c["ops"] = ops
        out.append(c)
    for n, (t, i, frames) in enumerate(picks[:12]):  # the outline rectangle / circle (+4 == 0: none in the data)
        c = g.case()
        info = efc_info(efc, t, i)
        ops = g.g94.gen.pools() + [(60, [0] * 8)]
        ops.append((27, [t, i, OBJ[0], OBJ[1], -1, 7, 2, 0]))
        for tk in range(min(frames, 90)):
            ops.append((32, [EV] + [0] * 7))
            if tk % 3 == n % 3:
                for li, L in enumerate(info["layers"]):
                    if L[0] == 0 and L[1] in (5, 7):
                        ops.append((51, ["kfp:%x:%x" % (EFC[23], li * 0xB4 + 4), 0, 0, 0, 0, 0, 0, 0]))
                ops.append((69, [EFC[23], G3D, 0] + [0] * 5))
        c["ops"] = ops
        out.append(c)
    for n in range(4):  # active animators in the animator manager's list
        c = g.case()
        ops = g.g94.gen.pools() + [(60, [0] * 8)]
        ops.append((27, [4, 3 + n, OBJ[0], OBJ[1], -1, 7, 2, 0]))
        for a in ANM[44:48]:
            ops.append((51, [a + 0x18, 0x101, 0, 0, 0, 0, 0, 0]))
        ops += [(72, [SPR] + [0] * 7), (78, [SPR, 2, ANM_MGR, 0, 0, 0, 0, 0]), (73, [SPR] + [0] * 7),
                (79, [SPR, G3D] + [0] * 6)]
        c["ops"] = ops
        out.append(c)
    return out


SYN = BASE + 0x8800
SYND, SYNK, SYNBLK = SYN + 0x400, SYN + 0x4D0, BASE + 0x8440


def syn(ar, rng):
    """The synthetic effect record at SYND (layers, tracks, keys, loops and value tables in SYN; key-frame block
    at SYNK) and a block at SYNBLK whose count word (offset 23) is >= 1."""
    o = SYN - BASE
    layers = [(1, 0, 0, 0, 4, 0, 0), (0, rng.choice((0, 2, 3)), 0, 0, 8, 4, 0), (0, 3, 0, 0, 0, 0, 1),
              (0, 0, 0, 0, 4, 12, rng.choice((0, 1)))]
    for i, L in enumerate(layers):
        struct.pack_into("<HhhhhhH", ar, o + 16 * i, *L)
    nk = 0
    neg = rng.random() < 0.5
    for t in range(16):  # tracks: n keys from start, loops
        n = rng.choice((0, 1, 2, 3, 4))
        start = nk
        nl = rng.choice((0, 1, 2))
        struct.pack_into("<hhhhh", ar, o + 0x100 + 10 * t, 0, n, start, nl, rng.randrange(0, 6))
        nk += n
    fr = 0
    for k in range(40):
        fr += rng.choice((0, 1, 3, 5))
        struct.pack_into("<hHh", ar, o + 0x200 + 6 * k, fr - 4, rng.choice((0, 1)), rng.randrange(0, 4))
    for k in range(8):  # loops: start, end, end frame (limit)
        st = rng.choice((0, 2, 5, -1, 40))
        struct.pack_into("<hhh", ar, o + 0x300 + 6 * k, st, st + rng.choice((0, 3, 8, -2)), rng.choice((0, 1, 9, 30)))
    for k in range(32):
        struct.pack_into("<f", ar, o + 0x380 + 4 * k, rng.choice((0.0, 1.0, 0.5, 30.0, -12.0)))
    struct.pack_into("<I", ar, o + 0x380, 0)  # (the event word: 0 = a colour)
    d = SYND - BASE
    struct.pack_into("<QQiiQQQQ", ar, d, 0, SYN + 0x380, 40, 4, SYN, SYN + 0x100, SYN + 0x200, SYN + 0x300)
    for off in range(0x38, 0x80, 8):
        struct.pack_into("<Q", ar, d + off, SYN + 0x380)
    struct.pack_into("<ii", ar, d + 0xB8, 640, 384)
    b = SYNBLK - BASE  # a block: offsets 0..23 (all to +0x60), +0x60 {frames, layers} = {5, 0}, count word 2
    for k in range(24):
        struct.pack_into("<i", ar, b + 4 * k, 0x60)
    struct.pack_into("<iii", ar, b + 0x60, 5, 0, 0)
    struct.pack_into("<i", ar, b + 4 * 23, 0x6C)
    struct.pack_into("<i", ar, b + 0x6C, 2)


# ---------------------------------------------------------------------------------------------------------------
# The two sides

def in_list(e, mgr, x):
    p, n = e.r64(mgr), 0
    while p and n < 64:
        if p == x:
            return True
        p, n = e.r64(p + 8), n + 1
    return False


def write_cases(path, data, packs, cases):
    with open(path, "wb") as f:
        f.write(b"EFC1" + struct.pack("<I", len(data)) + data + struct.pack("<QQ", *packs) +
                struct.pack("<I", len(cases)))
        for c in cases:
            f.write(c["arena"] + struct.pack("<iiI", c["lang"], c["party"], len(c["ops"])))
            for op, g in c["ops"]:
                f.write(struct.pack("<I8Q", op, *[x & 0xFFFFFFFFFFFFFFFF for x in g]))


def read_port(f, nops):
    res = []
    for _ in range(nops):
        ret = struct.unpack("<Q", f.read(8))[0]
        n = struct.unpack("<I", f.read(4))[0]
        log = [struct.unpack("<I4Q", f.read(36)) for _ in range(n)]
        res.append((ret, log))
    return res, f.read(ARENA)


def main():
    so, obb_path, cases_bin = sys.argv[1:4]
    n_cases = int(sys.argv[4]) if len(sys.argv) > 4 else 2000
    seed = int(sys.argv[5]) if len(sys.argv) > 5 else 93
    o = obb.Obb(obb_path)
    efc_raw, anm_raw = o.read("btlefc_sp.dat"), o.read("btlanm_sp.dat")
    anm_at = (len(efc_raw) + 0xFFFF) & ~0xFFFF
    data = bytearray(anm_at + len(anm_raw) + 0x10000)
    data[0:len(efc_raw)] = efc_raw
    data[anm_at:anm_at + len(anm_raw)] = anm_raw
    data = bytes(data)
    efc = Pack(efc_raw, DATA)
    anm = Pack(anm_raw, DATA + anm_at)
    e = emu_core.Emu(so)
    e.uc.mem_map(BASE, ARENA)
    e.uc.mem_map(DATA, (len(data) + 0xFFFF) & ~0xFFFF)
    e.uc.mem_write(DATA, data)
    G = emu_core.GAME
    e.w64(G + 0x4DEA8, DATA)
    e.w64(G + 0x4DEA0, DATA + anm_at)
    party_var = e.r64(0x45CA60)
    low = []
    e.uc.hook_add(UC_HOOK_MEM_READ, lambda uc, acc, ad, sz, v, _: low.append(ad), begin=0, end=0xFFF)
    e.uc.hook_add(UC_HOOK_MEM_WRITE, lambda uc, acc, ad, sz, v, _: low.append(ad), begin=0, end=0xFFF)
    st = {"log": [], "hp": HEAP, "real": False}

    def lg(*w):
        st["log"].append(tuple([w[0]] + [x & 0xFFFFFFFFFFFFFFFF for x in w[1:]] + [0] * (5 - len(w))))

    def sx(v):
        v &= 0xFFFFFFFF
        return v - (1 << 32) if v >> 31 else v

    def malloc(m):
        n = sx(m.arg(0))
        size = 1 if n < 1 else n
        a = 0
        if n >= 0 and st["hp"] + ((size + 15) & ~15) <= HEAP_END:
            a = st["hp"]
            st["hp"] += (size + 15) & ~15
            e.uc.mem_write(a, b"\0" * size)
        lg(1, n, a)
        return a
    e.hook(e.syms["_Z7_MALLOCi"], malloc)
    e.hook(e.syms["_Z5_FREEPv"], lambda m: lg(2, m.arg(0)))
    e.hook(e.syms["_Z17setMemoryListTypei"], lambda m: 0)
    e.hook(e.syms["_Z19resetMemoryListTypev"], lambda m: 0)
    e.hook_opt(e.syms["_ZN17MtxTextureManager17FreeReferenceWorkEP10MtxTexture"],
               lambda m: None if st["real"] else lg(3, m.arg(0), m.arg(1)) or 0)
    e.hook(e.syms["_Z13GetEfcManagerv"], lambda m: EFC_MGR)
    e.hook(e.syms["_Z13GetAnmManagerv"], lambda m: ANM_MGR)
    e.hook(e.syms["_Z17GetTextureManagerv"], lambda m: TM)
    e.hook(e.syms["_Z13GetObjManagerv"], lambda m: OBJ_MGR)
    e.hook(e.syms["_Z18GetParticleManagerv"], lambda m: PAR_MGR)
    e.hook_opt(e.syms["_ZN17MtxTextureManager17InitReferenceWorkEii"],
               lambda m: None if st["real"] else lg(16, sx(m.arg(1)), sx(m.arg(2))) or 0)

    def mgc(m):
        i = sx(m.arg(1))
        lg(13, i)
        return MGC[0] + 0x58 * (i & 7)
    e.hook(e.syms["_ZN9GameClass10GetMgcDataEi"], mgc)
    e.hook(e.syms["_ZN16PaletteCtrlClass17CreatePaletteFadeEiiii"],
           lambda m: lg(14, sx(m.arg(1)), sx(m.arg(2)), sx(m.arg(3)), sx(m.arg(4))))

    def p2(lo, hi):
        return (lo & 0xFFFFFFFF) | (hi & 0xFFFFFFFF) << 32

    def palev(m):
        x6, x7 = e.uc.reg_read(UC_ARM64_REG_X6), e.uc.reg_read(UC_ARM64_REG_X7)
        lg(15, p2(m.arg(1), m.arg(2)), p2(m.arg(3), m.arg(4)), p2(m.arg(5), x6 & 1), sx(x7))
    e.hook(e.syms["_ZN16PaletteCtrlClass15SetPaletteEventEiiiiibi"], palev)

    def gettex(m):
        i = sx(m.arg(0))
        lg(4, i)
        if st["real"]:  # GetTexture @ 0x3d6674 (GLUE: MtxTextureManager::Get on the game's manager; Get: op 61)
            if i < 0 or struct.unpack("<i", e.uc.mem_read(TM + 8, 4))[0] <= i:
                return 0
            t = e.r64(TM) + 0x78 * i
            e.w64(t + 0x70, TM)
            return t
        return TEX + 0x80 * i if 0 <= i < 8 else 0
    e.hook(e.syms["_Z10GetTexturei"], gettex)

    def rpbi(m):
        a, b, c = sx(m.arg(1)), sx(m.arg(2)), sx(m.arg(3))
        lg(5, a, b, c)
        r = ((a * 3 + b) & 0xFF) % 10
        return -1 if r >= 8 else r
    e.hook_opt(e.syms["_ZN11BattleClass19ReadPackBufferImageEiii"], lambda m: None if st["real"] else rpbi(m))

    def item(m):
        i = sx(m.arg(1))
        lg(6, i)
        return ITEM + 0x60 * (i - 1) if 1 <= i <= 4 else 0
    e.hook(e.syms["_ZN9GameClass11GetItemDataEi"], item)

    def wok(m):
        a, b = sx(m.arg(1)), sx(m.arg(2))
        lg(7, a, b)
        return 1 if (a + b) & 3 else 0
    e.hook(e.syms["_ZN11BattleClass18IsWeaponAnimeSetOKEii"], wok)

    def rwi(m):
        a, b = sx(m.arg(1)), sx(m.arg(2))
        lg(8, a, b)
        r = (a + 2 * b) & 7
        return -1 if r == 7 else r
    e.hook_opt(e.syms["_ZN11BattleClass15ReadWeaponImageEii"], lambda m: None if st["real"] else rwi(m))

    def refget(m):
        i = sx(m.arg(1))
        lg(9, i)
        return 0 if (i & 3) == 0 else REF + 0x60 * (i & 3)
    e.hook_opt(e.syms["_ZN17MtxTextureManager16GetReferenceWorkEi"], lambda m: None if st["real"] else refget(m))

    def refalloc(m):
        i = sx(m.arg(1))
        lg(10, i)
        return REF if i & 4 else 0
    e.hook_opt(e.syms["_ZN17MtxTextureManager18AllocReferenceWorkEi"], lambda m: None if st["real"] else refalloc(m))
    e.hook(e.syms["_ZN9GameClass14LoadCharaImageEiiib"], lambda m: lg(11, sx(m.arg(1)), sx(m.arg(2))))

    def snp(m):  # the snprintf wrapper at 0x388eb8 ("mon%d_%d.dat", v, 0) / ("efcimg%d_%d_%d.dat", a, b, c)
        if m.arg(2) == 0x70748:
            s = ("efcimg%d_%d_%d.dat" % (sx(m.arg(3)), sx(m.arg(4)), sx(m.arg(5)))).encode() + b"\0"
        else:
            s = ("mon%d_%d.dat" % (sx(m.arg(3)), sx(m.arg(4)))).encode() + b"\0"
        e.uc.mem_write(m.arg(0), s)
        return len(s) - 1
    e.hook(0x388EB8, snp)

    def icp(m):
        s = bytes(e.uc.mem_read(m.arg(1), 32)).split(b"\0")[0].decode()
        if s.startswith("efcimg"):
            a, b, c = (int(x) for x in s[6:-4].split("_"))
            lg(18, a, b, c, sx(m.arg(2)))
            return 1
        mon = int(s[3:].split("_")[0])
        lg(12, mon, sx(m.arg(2)))
        return 1
    e.hook(e.syms["_ZN16PaletteCtrlClass23ReadResourceImageForICPEPKci"], icp)
    e.hook(e.syms["_ZN10MtxTexture7ReleaseEv"], lambda m: lg(17, m.arg(0)) or 0)
    gfx_hooks(e, lg, sx, st)
    cov = set()
    for lo, hi in RANGES.values():
        e.uc.hook_add(UC_HOOK_CODE, lambda uc, ad, s, _: cov.add(ad), begin=lo, end=hi - 4)
    hits = {"release": 0, "sub_effect": 0, "flash": 0, "sound": 0, "interp": 0, "obj_update": 0, "anime_layer": 0,
            "weapon": 0, "monster": 0, "pack_images": 0, "parent": 0, "finalize_anm": 0, "finalize_efc": 0,
            "digits": 0, "pool_empty": 0, "whole": 0, "each": 0, "reflect": 0, "stagger": 0, "pal_fade": 0,
            "rotate": 0, "fin_particle": 0, "fin_obj": 0, "fin_efc": 0, "action_other": 0, "action_noact": 0,
            # Milestone 97 (the draw paths; gated >= 20)
            "d_image": 0, "d_sub": 0, "d_anime": 0, "d_fillrect": 0, "d_rect": 0, "d_fillcircle": 0, "d_circle": 0,
            "d_child": 0, "d_env": 0, "d_matrix": 0, "spr_swap": 0, "img_load": 0, "ref_alloc": 0, "ref_get": 0,
            "ref_release": 0}
    for addr, key in ((0x36D7DC, "release"), (0x3983C8, "sub_effect"), (0x36C338, "flash"), (0x36C488, "sound"),
                      (0x36C04C, "interp"), (0x36C2E8, "obj_update"), (0x36C254, "anime_layer"),
                      (0x398748, "weapon"), (0x398648, "monster"), (0x398824, "pack_images"), (0x398868, "parent"),
                      (0x36CE48, "finalize_anm"), (0x36CF90, "finalize_efc"), (0x3A2504, "digits"),
                      (0x39816C, "pool_empty"), (0x3A45A0, "whole"), (0x3A46A4, "each"), (0x3A4800, "reflect"),
                      (0x3A46F0, "stagger"), (0x3A4764, "pal_fade"), (0x3A491C, "rotate"),
                      (0x3833E8, "fin_particle"), (0x383530, "fin_obj"), (0x38348C, "fin_efc"),
                      (0x399598, "action_other"), (0x3995E0, "action_noact"),
                      (0x36C9A0, "d_image"), (0x36CA88, "d_sub"), (0x36CB08, "d_anime"), (0x36CB60, "d_fillrect"),
                      (0x36CBEC, "d_rect"), (0x36CBE4, "d_fillcircle"), (0x36CC14, "d_circle"), (0x36C7E8, "d_child"),
                      (0x36C784, "d_env"), (0x36C8A8, "d_matrix"), (0x37B694, "spr_swap"), (0x399064, "img_load"),
                      (0x37F2E8, "ref_alloc"), (0x37F394, "ref_get"), (0x37F318, "ref_release")):
        e.uc.hook_add(UC_HOOK_CODE, lambda uc, ad, s, k: hits.__setitem__(k, hits[k] + 1), key, begin=addr, end=addr)

    rng = random.Random(seed)
    gen = Gen(efc, anm, rng)
    canary = os.environ.get("EMU_CANARY")
    td = tempfile.mkdtemp(prefix="emu_efc")
    cin, cout = os.path.join(td, "cases.bin"), os.path.join(td, "out.bin")
    bad = nops = dropped = total = 0
    dir_cases = directed(efc, anm) + directed97(efc, anm)
    CH = 100
    chunks = []  # (stream, count or the directed slice start)
    todo = n_cases
    while todo > 0:
        chunks.append(("gen", min(CH, todo)))
        todo -= chunks[-1][1]
    n94 = max(n_cases // 2, 50) if n_cases >= 100 else n_cases
    gen94 = Gen94(efc, anm, seed * 1000 + 94)
    while n94 > 0:
        chunks.append(("94", min(CH, n94)))  # Milestone 94's stream
        n94 -= min(CH, n94)
    n97 = max(n_cases // 2, 50) if n_cases >= 100 else n_cases
    gen97 = Gen97(efc, anm, seed * 1000 + 97)
    while n97 > 0:
        chunks.append(("97", min(CH, n97)))  # Milestone 97's stream
        n97 -= min(CH, n97)
    DCH = 40  # the directed cases in slices of 40 (S1: spread over the shard workers)
    for k in range(0, len(dir_cases), DCH):
        chunks.append(("dir", k))
    ndir = len(dir_cases)
    if canary and os.environ.get("FFD_FAST") == "1":  # the test economy: a FAST canary runs ~100 directed cases only
        chunks = [c for c in chunks if c[0] == "dir"][::2]
    for idx, (kind, nc) in enumerate(chunks):
        cases = ([gen.case() for _ in range(nc)] if kind == "gen" else [gen94.case() for _ in range(nc)] if kind == "94"
                 else [gen97.case() for _ in range(nc)] if kind == "97" else dir_cases[nc:nc + DCH])
        if not shard.mine(idx):  # (S1: another worker runs this chunk; the streams still advance)
            continue
        # (the "kfps:<efc>" arguments -- that effect's key-frame block -- resolve while the emulator runs the case)
        emu_out = []
        drop = []
        for ci, c in enumerate(cases):
            e.uc.mem_write(BASE, c["arena"])
            e.uc.mem_write(party_var, struct.pack("<i", c["party"]))
            e.w32(G + 0xC, c["lang"])
            st["hp"] = HEAP
            st["real"] = False
            res = []
            low.clear()
            for k, (op, a) in enumerate(c["ops"]):
                st["log"] = []
                a = list(a)
                if isinstance(a[0], str):  # "kfp:<efc>:<off>": a word of that effect's key-frame block
                    _, ef, off = a[0].split(":")
                    kb = e.r64(int(ef, 16) + 0x108)
                    if kb:
                        a[0] = kb + int(off, 16)
                    else:  # (no key-frame block: no poke)
                        op, a = 25, [EFC_MGR] + [0] * 7
                    c["ops"][k] = (op, a)
                if isinstance(a[1], str):  # "kfps:<efc>"
                    a[1] = e.r64(int(a[1].split(":")[1], 16) + 0x108)
                    c["ops"][k] = (op, a)
                if op == 30 and not in_list(e, EFC_MGR, a[0]):  # (FreeEfcCtrl only on a started effect)
                    op, a = 25, [EFC_MGR] + [0] * 7
                    c["ops"][k] = (op, a)
                if op == 60:
                    st["real"] = True
                try:
                    if os.environ.get("EMU_TRACE"): print("run", total + ci, k, op, file=sys.stderr, flush=True)
                    ret = run_op(e, op, a)
                except UcError:  # the original faults (a null effect's layers read through the ELF header)
                    low.append(0)
                    break
                res.append((ret, list(st["log"])))
            if low:
                drop.append(ci)
            emu_out.append((res, bytes(e.uc.mem_read(BASE, ARENA))))
        write_cases(cin, data, (DATA, DATA + anm_at), cases)
        r = subprocess.run([cases_bin] + ((["--canary-draw"] if canary == "draw" else ["--canary"]) if canary else []) +
                           [cin, cout], capture_output=True, text=True)
        if r.returncode:
            print("emu_efc: efc_cases failed (%d): %s" % (r.returncode, r.stderr.strip()[-400:]))
            return 1
        with open(cout, "rb") as pf:
            for ci, c in enumerate(cases):
                port, arena = read_port(pf, len(c["ops"]))
                total += 1
                if ci in drop:
                    dropped += 1
                    continue
                res, emu_arena = emu_out[ci]
                nops += len(c["ops"])
                for k, ((er, el), (pr, pl)) in enumerate(zip(res, port)):
                    if er != pr or [tuple(x) for x in el] != [tuple(x) for x in pl]:
                        bad += 1
                        if bad <= 8:
                            print("MISMATCH case %d op %d (%d): ret %x / %x, log %d / %d calls" %
                                  (total - 1, k, c["ops"][k][0], er, pr, len(el), len(pl)))
                            for x, y in zip(el, pl):
                                if tuple(x) != tuple(y):
                                    print("   emu  %s\n   port %s" % (x, y))
                                    break
                if emu_arena != arena:
                    bad += 1
                    if bad <= 8:
                        diff = [i for i in range(ARENA) if emu_arena[i] != arena[i]]
                        if os.environ.get("EMU_DBG"): print("   diffs", [(hex(i), emu_arena[i], arena[i]) for i in diff[:24]])
                        print("MISMATCH case %d arena: %d bytes differ, first +0x%x (emu %02x port %02x) ops %s" %
                              (total - 1, len(diff), diff[0], emu_arena[diff[0]], arena[diff[0]],
                               [op for op, _ in c["ops"]][:40]))
    if shard.spec():
        shard.dump(cov=cov, hits=hits, bad=bad, nops=nops, dropped=dropped, total=total)
        print("emu_efc: shard %s: %d cases, %d mismatches" % (os.environ["EMU_SHARD"], total, bad))
        return 1 if bad else 0
    if shard.merging():
        m = shard.merge()
        cov, bad, nops, dropped, total = m.get("cov", set()), m["bad"], m["nops"], m["dropped"], m["total"]
        hits = {k: m["hits"].get(k, 0) for k in hits}
    for name, (lo, hi) in RANGES.items():
        n = (hi - lo) // 4
        dead = [a for a in DEAD if lo <= a < hi]
        missed = [a for a in range(lo, hi, 4) if a not in cov and a not in DEAD and a not in GAPS]
        print("emu_efc: coverage %-28s %d / %d instructions%s%s" %
              (name, n - len(missed) - len(dead), n - len(dead), " + %d dead" % len(dead) if dead else "",
               " (not run: %s)" % " ".join("0x%x" % a for a in missed[:int(os.environ.get("EMU_MISS", "12"))]) if missed else ""))
    for k, v in hits.items():
        print("emu_efc: %s %d" % (k, v))
    if not canary:  # (before the last line: emu_fast.sh reads the mismatch count from the last line)
        print("emu_efc: open gaps (not reached with shipped data): %d instructions" % len([a for a in GAPS if a not in cov]))
    print("emu_efc: %d cases (%d directed), %d operations, %d dropped (null effect), %d mismatches" %
          (total, ndir, nops, dropped, bad))
    if canary:
        return 0 if bad else 1
    full = all(not [a for a in range(lo, hi, 4) if a not in cov and a not in DEAD and a not in GAPS]
               for lo, hi in RANGES.values())
    return 0 if bad == 0 and full else 1


def run_op(e, op, a):
    sym = e.syms[OPS[op]] if op in OPS else None
    if op == 50:  # the pool set-up (MtxObjectAllocater::Create's loops on the real Initialize)
        mgr, base, n, stride, kind = a[0], a[1], a[2], a[3], a[4]
        e.uc.mem_write(mgr, b"\0" * 0x18)
        init = e.syms["_ZN10MtxEfcCtrl10InitializeEv" if kind == 0 else "_ZN10MtxAnmCtrl10InitializeEv"]
        for i in range(n):
            x = base + stride * i
            e.uc.mem_write(x, b"\0")
            e.uc.mem_write(x + 0x18, b"\x01\x01")
            e.call(init, x)
        for i in range(n):
            x = base + stride * i
            e.w64(x + 8, e.r64(mgr + 0x10))
            e.w64(x + 0x10, 0)
            e.w64(mgr + 0x10, x)
        return 0
    if op == 51:
        e.uc.mem_write(a[0], struct.pack("<I", a[1] & 0xFFFFFFFF))
        return 0
    if op == 60:
        return 0
    if op == 74:  # SetTexture(tex, 8 floats from FLT, prio, a, b, c)
        from unicorn.arm64_const import (UC_ARM64_REG_S2, UC_ARM64_REG_S3, UC_ARM64_REG_S4, UC_ARM64_REG_S5,
                                         UC_ARM64_REG_S6, UC_ARM64_REG_S7)
        regs = [UC_ARM64_REG_S0, UC_ARM64_REG_S1, UC_ARM64_REG_S2, UC_ARM64_REG_S3, UC_ARM64_REG_S4, UC_ARM64_REG_S5,
                UC_ARM64_REG_S6, UC_ARM64_REG_S7]
        for i, v in enumerate(struct.unpack("<8I", e.uc.mem_read(FLT, 32))):
            e.uc.reg_write(regs[i], v)
        return e.call(sym, a[0], a[1], a[2], a[3], a[4], a[5]) & 1
    if op == 78:
        e.call(e.syms[SPR_MGR_SYMS[a[1]]], a[0], a[2])
        return 0
    if op in (38, 39):
        e.uc.reg_write(UC_ARM64_REG_S0, a[0])
        e.call(sym)
        return e.uc.reg_read(UC_ARM64_REG_S0) & 0xFFFFFFFF
    if op == 8:
        e.call(sym, a[0], a[1])
        return (e.uc.reg_read(UC_ARM64_REG_S0) & 0xFFFFFFFF) | (e.uc.reg_read(UC_ARM64_REG_S1) & 0xFFFFFFFF) << 32
    args = [B_ADDR] + list(a[:7]) if op in BATTLE_OPS else list(a[:8])
    e.uc.reg_write(UC_ARM64_REG_X6, args[6] & 0xFFFFFFFFFFFFFFFF)
    e.uc.reg_write(UC_ARM64_REG_X7, args[7] & 0xFFFFFFFFFFFFFFFF)
    ret = e.call(sym, *args[:6])
    if op in RET_W:
        return ret & 0xFFFFFFFF
    if op in RET_B:
        return ret & 1
    if op in RET_X:
        return ret
    return 0


if __name__ == "__main__":
    sys.exit(main())
