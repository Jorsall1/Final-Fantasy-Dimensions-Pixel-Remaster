#!/usr/bin/env python3
"""emu_menu.py -- MenuClass's entry / dispatch (MenuInit, MenuFunc, UpdateMode), the item page (ItemFunc), the status
and shop dispatch (StatusFunc, ShopFunc), the field use of items and spells (UseItem, ItemEffect, UseMagic) and the
GameClass / BattleClass helpers they call (AddHitPoint, AddMagicPoint, AddMaxHitPoint, AddMaxMagicPoint,
SetPartyMemberJobStatus, GetPartyMemberIDList, CalcTargetDivDamage, GetItemData, GetMgcData) (game/menu_class.cpp,
Milestone 83).

Each case is the state those functions read and write: the whole MenuClass object (GameClass+0x34460, 0xc28 bytes;
its pointer slots +0x748 + 8 i / +0xc10 / +0xc18 / +0xc20 as object ids), the three MenuWidgets' +0x40 / +0x44 / +0x48,
the widget item's +0xb0 entry table / +0xe0, the 24 MtxAnmCtrl objects' +0x88, GetTouchInfo() +0x10, GameClass+0x21420,
the party (GameClass+0x21424 / +0x21428; +0x21488 = -1), the roster's MEMBER_STATUS fields +0x3c / +0x3e / +0x114 /
+0x118 / +0x11c / +0x120 / +0x1f0 / +0x1f4 / +0x204 / +0x208, six item records (GameClass+0x25380) and four magic
records ([GameClass+0x343c0]), the bag ([GameClass+0x25340], 64 slots) and the item counts ([GameClass+0x25338]).
The original runs a sequence of operations under unicorn and the port (tools/parity/menu_cases) runs the same
sequence; after every operation the whole state, the return value (bit 0 for the bool functions) and the ordered log
of every outside call (with arguments) must be identical. Before an op, up to 8 pokes change fields.

Hooked (and logged; each answers the op's next scripted value): GameClass::_sprintf, ReserveSoft, KeyTrigger,
KeyRepeat, ReserveSE, ReserveSE2, GetDialogResult, SetRemainDialog, Rand, MenuClass::ResetWidget / InitMenuMode /
MoveWidget / SelectMember / the pages' functions (MenuSelectFunc, JobFunc, AbilityFunc, MagicFunc, EquipFunc,
FormationFunc, ConfigFunc, SuspendFunc, HelpFunc, NameInputFunc, ExecWorldMap) / the shop pages (ShopFuncItemBuySelect
.. SealComplete) / CreateMemoryList / UpdateMemoryParam / SetMemoryEditDialogConfirm / IsItemSelect / IsItemDelete /
CalcItemListSelectCount / ReadMenuImage_All, MenuWidget (Update, GetItem, Finalize, the ctor / dtor, Initialize),
operator new / delete, App::setMemoryListType / resetMemoryListType, _MALLOC, MtxAnmCtrl (Initialize, Exec, Release,
SetAnimeID), GameClass::GetNextMemberPos (the value mod 8: a party position), ReadPlayerJobModel,
SetMemberEquipStatus, SetJobStatus, SortItem, GetMemory, FieldClass::CallItemEvent, PaletteCtrlClass::DisposeImage.
Run for real: every function under test, GetPartyMemberID / GetPartyMemberData, CalcParamLimitAdjust, AddItem,
MATH_MAX / MATH_MIN, GetTouchInfo (the touch block).

Generator constraints (both sides): the target slot +0x30 stays 0..7 and the caster slot +0x38 0..8 (party 2 slot 8
reads +0x21488 = -1); a caster-dependent spell record (the level / INT / MND formula, or a percentage of the caster's
HP) always has a caster (the original reads address 0 otherwise); the bag holds 0 or the case's six item ids (no NULL
item record); bag cursors (+0x28 / +0x2c, the touch picks 0x4e20 + n) stay inside the snapshot's 64 slots; the widget
[+0xc18] exists and its picked index +0x48 stays 0..7; the memory edit's slot count +0x86c stays below 16 and its
touch pick +0xbb0 is 0x4e20..0x4e29 or outside; ItemEffect's slot 8 only with items other than kinds 7 / 8 (the
original's GetPartyMemberData(8) is NULL); magic ids stay inside the 512-record table.

usage: emu_menu.py <libjniproxy.so> <menu_cases> [cases] [seed]
EMU_CANARY=1 runs the port's canary (must mismatch); EMU_MISSING=1 lists unrun instructions.
"""
import os
import random
import re
import struct
import subprocess
import sys
import tempfile
import mmap
import pickle
import zlib

import emu_core
import shard
import menu_m84 as m84
import menu_m85 as m85
import menu_m86 as m86
import menu_m87 as m87
from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ, UcError
from unicorn.arm64_const import (UC_ARM64_REG_LR, UC_ARM64_REG_PC, UC_ARM64_REG_S0, UC_ARM64_REG_S1, UC_ARM64_REG_S2,
                                  UC_ARM64_REG_S3, UC_ARM64_REG_SP, UC_ARM64_REG_X6, UC_ARM64_REG_X7)

G = emu_core.GAME
M = G + 0x34460
MSIZE = 0xC70  # (0xc28 + the world map page's words +0xc28..+0xc6f, Milestone 86)
ROSTER = G + 0x1A180
SLOTS = G + 0x21428
ITEMS = G + 0x25380
LIMIT = 3_000_000
NRV = 48
NPOKE = 8
NARG = 4
NITEMS = 6
NMAGIC = 4
BAGSNAP = 64
ROFF = (0x3C, 0x3E, 0x114, 0x118, 0x11C, 0x120, 0x1F0, 0x1F4, 0x204, 0x208)
RSIZE = (2, 2, 1, 4, 4, 4, 4, 4, 4, 4)
MC = "_ZN9MenuClass"
GC = "_ZN9GameClass"

OPS = [  # (op, name, symbol, return kind: v / b (bit 0) / i, this: M / G / B)
    (1, "MenuInit", MC + "8MenuInitEib", "v", "M"),
    (2, "MenuFunc", MC + "8MenuFuncEv", "b", "M"),
    (3, "UpdateMode", MC + "10UpdateModeEv", "v", "M"),
    (4, "ItemFunc", MC + "8ItemFuncEv", "b", "M"),
    (5, "StatusFunc", MC + "10StatusFuncEv", "v", "M"),
    (6, "ShopFunc", MC + "8ShopFuncEv", "b", "M"),
    (7, "UseItem", MC + "7UseItemEi", "b", "M"),
    (8, "ItemEffect", MC + "10ItemEffectEP9ITEM_DATAii", "b", "M"),
    (9, "UseMagic", MC + "8UseMagicEib", "b", "M"),
    (10, "AddHitPoint", GC + "11AddHitPointEii", "v", "G"),
    (11, "AddMagicPoint", GC + "13AddMagicPointEii", "v", "G"),
    (12, "AddMaxHitPoint", GC + "14AddMaxHitPointEii", "v", "G"),
    (13, "AddMaxMagicPoint", GC + "16AddMaxMagicPointEii", "v", "G"),
    (14, "SetPartyMemberJobStatus", GC + "23SetPartyMemberJobStatusEi", "v", "G"),
    (15, "CalcTargetDivDamage", "_ZN11BattleClass19CalcTargetDivDamageEiii", "i", "B"),
    (16, "GetPartyMemberIDList", GC + "20GetPartyMemberIDListEv", "i", "G"),
    (17, "GetItemData", GC + "11GetItemDataEi", "i", "G"),
    (18, "GetMgcData", GC + "10GetMgcDataEi", "i", "G"),
]
OPS += m84.OPS  # Milestone 84: the shop (tools/parity/menu_m84.py)
OPS += m85.OPS  # Milestone 85: the Equip / Magic pages (tools/parity/menu_m85.py)
OPS += m86.OPS  # Milestone 86: the page setup / member strip (tools/parity/menu_m86.py)
OPS += m87.OPS  # Milestone 87: the Job / Ability pages, the top menu (tools/parity/menu_m87.py)
NAMES = {o[0]: o[1] for o in OPS}
SYM = {o[0]: o[2] for o in OPS}
RET = {o[0]: o[3] for o in OPS}
THIS = {o[0]: o[4] for o in OPS}
RANGES = {
    "MenuInit": (0x3F6DF8, 0x3F6F94),
    "MenuFunc": (0x3FA684, 0x3FA968),
    "UpdateMode": (0x3FA968, 0x3FA9D4),
    "ItemFunc": (0x3FE0C0, 0x3FF258),
    "StatusFunc": (0x400B7C, 0x400C74),
    "ShopFunc": (0x401B70, 0x401C50),
    "UseItem": (0x403E0C, 0x404038),
    "ItemEffect": (0x404038, 0x4041E0),
    "UseMagic": (0x4041E0, 0x404B38),
    "AddHitPoint": (0x3E3694, 0x3E3710),
    "AddMagicPoint": (0x3E375C, 0x3E37D8),
    "AddMaxHitPoint": (0x3E37D8, 0x3E3880),
    "AddMaxMagicPoint": (0x3E3880, 0x3E3928),
    "SetPartyMemberJobStatus": (0x3E6778, 0x3E67B0),
    "GetPartyMemberIDList": (0x3E33B4, 0x3E33D0),
    "CalcTargetDivDamage": (0x39E0E8, 0x39E154),
    "GetItemData": (0x3E78A0, 0x3E78F0),
    "GetMgcData": (0x3E27C8, 0x3E27E4),
}
RANGES.update(m84.RANGES)
RANGES.update(m85.RANGES)
RANGES.update(m86.RANGES)
RANGES.update(m87.RANGES)
# Proven dead:
# - 0x3fe668 (ItemFunc's sort page, the bag row count's cursor clamp): +0x28 was just zeroed (0x3fe450) and the row
#   count is MATH_MAX(n, 2) (0x3fe64c), so `cmp w10 (0), w9 (>= 1); b.lt` at 0x3fe660..0x3fe664 always skips it.
DEAD = {0x3FE668} | m85.DEAD | m86.DEAD | m87.DEAD
SIMPLE = [  # (log kind, symbol, int args after `this` (-1: a free function, args from x0))
    (2, GC + "11ReserveSoftEii", 2), (3, GC + "10KeyTriggerEi", 1), (4, GC + "9KeyRepeatEi", 1),
    (6, "_ZN14SoundCtrlClass9ReserveSEEi", 1), (7, "_ZN14SoundCtrlClass10ReserveSE2Ei", 1),
    (8, GC + "15GetDialogResultEv", 0), (9, GC + "15SetRemainDialogEb", 1), (10, GC + "4RandEi", 1),
    (11, MC + "11ResetWidgetEbb", 2), (12, MC + "12InitMenuModeEibb", 3), (13, MC + "10MoveWidgetEv", 0),
    (15, MC + "14MenuSelectFuncEv", 0), (16, MC + "7JobFuncEv", 0), (17, MC + "11AbilityFuncEv", 0),
    (18, MC + "9MagicFuncEv", 0), (19, MC + "9EquipFuncEv", 0), (20, MC + "13FormationFuncEv", 0),
    (21, MC + "10ConfigFuncEv", 0), (22, MC + "11SuspendFuncEv", 0), (23, MC + "8HelpFuncEv", 0),
    (24, MC + "13NameInputFuncEv", 0), (25, MC + "12ExecWorldMapEv", 0), (27, MC + "12SelectMemberEii", 2),
    (28, MC + "21ShopFuncItemBuySelectEv", 0), (29, MC + "19ShopFuncItemBuyItemEv", 0),
    (30, MC + "20ShopFuncItemBuyMagicEv", 0), (31, MC + "22ShopFuncItemSealSelectEv", 0),
    (32, MC + "20ShopFuncItemSealItemEv", 0), (33, MC + "24ShopFuncItemSealCompleteEv", 0),
    (34, "_ZN3App17setMemoryListTypeEi", 1), (35, "_ZN3App19resetMemoryListTypeEv", 0),
    (52, "_ZN10FieldClass13CallItemEventEi", 1), (53, MC + "16CreateMemoryListEv", 0),
    (54, MC + "17UpdateMemoryParamEv", 0), (55, MC + "26SetMemoryEditDialogConfirmEv", 0),
    (56, MC + "12IsItemSelectEi", 1), (57, MC + "12IsItemDeleteEib", 2), (58, MC + "23CalcItemListSelectCountEv", 0),
    (59, GC + "8SortItemEv", 0), (61, "_ZN16PaletteCtrlClass12DisposeImageEi", 1), (62, GC + "9GetMemoryEi", 1),
] + m84.SIMPLE + m85.SIMPLE + m86.SIMPLE + m87.SIMPLE
# MenuClass fields the generator sets (offset, size, kind).
FIELDS = [
    (0, 1, "byte"), (1, 1, "byte"), (2, 1, "byte"), (4, 4, "phase"), (8, 4, "ticks"), (0xC, 4, "page"),
    (0x10, 4, "page"), (0x14, 4, "page"), (0x18, 4, "w"), (0x20, 4, "w"), (0x24, 4, "w"), (0x28, 4, "cur"),
    (0x2C, 4, "cur"), (0x30, 4, "slot"), (0x34, 4, "w"), (0x38, 4, "caster"), (0x40, 4, "sub"), (0x44, 4, "next"),
    (0x48, 4, "timer"), (0x50, 4, "w"), (0x2B4, 4, "b01"), (0x2BC, 4, "tab"), (0x2C4, 1, "byte01"),
    (0x2C8, 4, "rows"), (0x2CC, 4, "w"), (0x303, 1, "byte01"), (0x304, 4, "w"), (0x3C8, 4, "timer"),
    (0x3EC, 4, "w"), (0x5F0, 4, "b01"), (0x868, 4, "b01"), (0x86C, 4, "nmem"), (0x884, 4, "small"),
    (0xBA4, 4, "pick"), (0xBA8, 4, "pick"), (0xBB0, 4, "mpick"), (0xBB4, 4, "w30"), (0xBB8, 4, "pick"),
    (0xBCC, 1, "byte01"), (0xBD0, 4, "w"), (0xBD4, 4, "w"), (0xBD8, 4, "w"), (0xBE4, 4, "w"), (0xBE8, 4, "w"),
    (0xBF4, 4, "small"), (0xBF8, 4, "small"),
] + [(0x54 + 4 * i, 4, "w") for i in range(8)] + [(0x808 + 4 * i, 4, "w") for i in range(24)] + [
    (0x870 + 4 * k, 4, "small") for k in range(5)]
# ResetWidget answering this value sets MenuClass+0x40 = 12 (its real body rewrites the page's sub mode; the callers
# re-read +0x40 after it). menu_cases' host does the same.
RESET12 = 0xC0C
PICKS = (0x93, 0x94, 0x95, 0x170, 0x186, 0x188, 0x190, 0x192)


def s32(v):
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v >> 31 else v


def caster_dependent(rec):
    t22, t24, t26 = struct.unpack_from("<3H", rec, 0x22)
    f = struct.unpack_from("<h", rec, 0x28)[0]
    if 1 <= t22 <= 2 and t24 == 2 and f != 6:
        return True
    return f in (3, 4, 5) and t26 != 2


def gen_cases(n_cases, seed):
    rng = random.Random(seed)

    def small(lo, hi):
        return rng.randrange(lo, hi + 1)

    def word():
        return rng.choice((0, 0, 1, small(0, 31), small(-50, 50), rng.getrandbits(32) - (1 << 31), -1))

    def field(kind):
        if kind == "byte":
            return rng.choice((0, 1, small(0, 255)))
        if kind == "byte01":
            return rng.choice((0, 0, 1, 1, small(0, 255)))
        if kind == "phase":
            return rng.choice((0, 1, 1, 1, 1, 2, 3))
        if kind == "ticks":
            return rng.choice((0, 3, 4, 5, 6, 10, small(-2, 12)))
        if kind == "page":
            r = rng.random()
            return rng.choice((0, 3, 3, 3, 6, 6, 13, 13)) if r < 0.5 else (small(0, 17) if r < 0.95 else word())
        if kind == "cur":
            return small(0, 47)
        if kind == "slot":  # (0x7fffffff: UseMagic's end slot wraps, its loops are skipped)
            return small(0, 7) if rng.random() < 0.97 else 0x7FFFFFFF
        if kind == "caster":
            return small(0, 8)
        if kind == "sub":
            return rng.choice((0, 0, 1, 2, 3, 4, 5, 5, 6, 6, 7, 8, 10, 12, 13, small(0, 14), word()))
        if kind == "next":
            return rng.choice((-1, -1, 0, 3, small(0, 13)))
        if kind == "timer":
            return rng.choice((0, 1, 2, -1, 6, small(-3, 10)))
        if kind == "b01":
            return rng.choice((0, 1, 1, 2, small(-2, 4)))
        if kind == "tab":
            return rng.choice((0, 0, 1, 2, 2, small(-3, 6)))
        if kind == "rows":
            return rng.choice((2, 4, 10, 48, small(0, 64)))
        if kind == "nmem":
            return rng.choice((0, 1, 3, 5, small(-2, 15)))
        if kind == "small":
            return rng.choice((0, 1, 5, 30, small(-5, 300)))
        if kind == "w30":
            return rng.choice((0, 29, 30, 31, small(0, 60)))
        if kind == "pick":
            return rng.choice(PICKS + (0x4E20 + small(0, 47), 0x4E20 + small(0, 7), 0x4E20 + small(0, 7),
                                       0x4E1F, small(0, 0x200)))
        if kind == "mpick":
            return rng.choice((0x4E20 + small(0, 9), 0x4E20 + small(0, 9), 0x4E2A, 0x4E1F, small(0, 0x200)))
        return word()

    def magic_rec():
        r = bytearray(0x58)
        r[0x19] = rng.choice((0, 3, 5, 12, small(0, 255)))
        struct.pack_into("<H", r, 0x22, rng.choice((1, 1, 2, 2, 0, 3)))
        struct.pack_into("<H", r, 0x24, rng.choice((2, 2, 2, 1, 0)))
        struct.pack_into("<H", r, 0x26, rng.choice((2, 0, 1)))
        struct.pack_into("<h", r, 0x28, rng.choice((6, 6, 1, 2, 3, 4, 5, 7, 0, 8)))
        struct.pack_into("<h", r, 0x2A, rng.choice((2, 20, 50, 100, small(-5, 300), small(-32768, 32767))))
        struct.pack_into("<h", r, 0x2C, rng.choice((1, 2, 50, small(-3, 100), small(-32768, 32767))))
        struct.pack_into("<h", r, 0x34, rng.choice((0, 0, 0, 1, 2, 3)))
        r[0x3E] = rng.choice((0, 0, 1, 2, 2, 3))
        struct.pack_into("<H", r, 0x40, rng.choice((0, 0x80, 0x40, 0x30, 0x2030, 0x8000, rng.getrandbits(16))))
        r[0x42] = rng.choice((0, 0x20, small(0, 255)))
        return bytes(r)

    def item_rec(magics):
        r = bytearray(0x60)
        r[0x10] = rng.choice((0, 0, 0, 0, 15, 0x19, 0x1A, small(1, 23), small(0, 40)))
        r[0x18] = rng.choice((0, 0, 1, 4, 4, 7, 8, 0x11, small(0, 20)))
        struct.pack_into("<H", r, 0x1A, rng.choice((0, 0, 0, 1, small(1, 40))))
        struct.pack_into("<H", r, 0x1C, rng.choice(magics + (0,)))
        struct.pack_into("<H", r, 0x20, rng.choice((0, 0x10, 0x10, 0x20, 0x30, rng.getrandbits(16))))
        struct.pack_into("<H", r, 0x26, rng.choice((0, 8, rng.getrandbits(16))))
        struct.pack_into("<h", r, 0x38, rng.choice((1, 5, 100, small(-300, 300), small(-32768, 32767))))
        return bytes(r)

    cases = []
    for _ in range(n_cases):
        party = rng.choice((0, 0, 1, 2))
        slots = [rng.choice((-1, -1, small(0, 23), small(0, 23), small(0, 23))) for _ in range(24)]
        roster = []
        for _m in range(24):
            mh = rng.choice((100, 999, 9999, 9998, small(1, 9999), small(-5, 20000)))
            mm = rng.choice((10, 999, 998, small(0, 999), small(-5, 2000)))
            hp = rng.choice((mh, 0, small(0, max(mh, 0)), small(-5, 10000)))
            mp = rng.choice((mm, 0, small(0, max(mm, 0)), small(-5, 1000)))
            cond = rng.choice((0, 0, 0x80, 0x40, 0xC0, 0x30, 0x10, rng.getrandbits(32) - (1 << 31)))
            roster.append([small(-40, 40), small(-40, 40), small(-128, 127), hp, mp, cond, mh, mm,
                           rng.choice((10, 99, 100, 150, small(0, 255))), rng.choice((10, 99, 100, 150, small(0, 255)))])
        magic_ids = rng.sample(range(1, 512), NMAGIC)
        mrecs = [magic_rec() for _ in range(NMAGIC)]
        item_ids = rng.sample(range(1, 0x280), NITEMS)
        irecs = [item_rec(tuple(magic_ids)) for _ in range(NITEMS)]
        img = bytearray(MSIZE)
        for off, size, kind in FIELDS:
            v = field(kind)
            img[off:off + size] = struct.pack("<i", s32(v))[:size] if size == 4 else bytes([v & 0xFF])
        anm = [rng.choice((i + 1, i + 1, i + 1, 0, small(1, 24))) for i in range(24)]
        for i in range(24):
            struct.pack_into("<Q", img, 0x748 + 8 * i, anm[i])
        wids = [rng.choice((1, 1, 0)), rng.choice((2, 2, 1)), rng.choice((3, 3, 0))]
        for i, off in enumerate((0xC10, 0xC18, 0xC20)):
            struct.pack_into("<Q", img, off, wids[i])
        # A caster-dependent spell needs a caster.
        caster = struct.unpack_from("<i", img, 0x38)[0]
        if any(caster_dependent(r) for r in mrecs) or rng.random() < 0.7:
            fi = party * 8 + caster
            if fi < 24:
                slots[fi] = small(0, 23)
            else:
                caster = small(0, 7)
                struct.pack_into("<i", img, 0x38, caster)
                slots[party * 8 + caster] = small(0, 23)
        top = 48 if rng.random() < 0.7 else small(1, 12)
        bag = [rng.choice((0, 0) + tuple(item_ids)) if i < top else 0 for i in range(BAGSNAP)]
        counts = [rng.choice((0, 1, 5, 99))] + [rng.choice((0, 1, 1, 2, 5, 99, small(0, 120))) for _ in range(NITEMS)]
        widgets = [[rng.choice((1, 1, 0, small(0, 3))), rng.choice((0, 0, 1, 2, small(-1, 3))), small(0, 7)]
                   for _ in range(3)]
        item_b0 = [rng.choice((i + 1, i + 1, 0)) for i in range(8)]
        e0 = rng.choice((0, small(1, 8)))
        anm88 = [rng.getrandbits(32) for _ in range(24)]
        c = {"party": party, "slots": slots, "roster": roster, "item_ids": item_ids, "irecs": irecs,
             "magic_ids": magic_ids, "mrecs": mrecs, "bag": bag, "counts": counts, "img": bytes(img),
             "widgets": widgets, "b0": item_b0, "e0": e0, "anm88": anm88, "touch": rng.choice((0, 0, 1)),
             "g21420": rng.choice((0, 1, 2, small(-3, 5)))}
        safe_slot8 = [i for i in range(NITEMS) if irecs[i][0x18] not in (7, 8)]
        ops = []
        restore = None
        for _ in range(small(1, 30)):
            op = rng.choice([1, 2, 2, 2, 2, 2, 3] + [4] * 22 + [5, 5, 6, 6, 7, 7, 7] + [8] * 6 + [9] * 8 +
                            [10, 11, 12, 13, 14, 15, 15, 16, 17, 18])
            a = [0] * NARG
            if op == 1:
                a = [rng.choice((0, 3, 6, 13, small(0, 16))), rng.choice((0, 1)), 0, 0]
            elif op == 8:
                k = small(0, NITEMS - 1)
                slot = rng.choice((0, 1, 2, 3, small(0, 7), -1, 9))
                if rng.random() < 0.1 and safe_slot8:
                    k, slot = rng.choice(safe_slot8), 8
                a = [item_ids[k], slot, rng.choice(item_ids + [0]), 0]
            elif op == 9:
                a = [rng.choice(magic_ids), rng.choice((0, 1)), 0, 0]
            elif op in (10, 11, 12, 13):
                a = [rng.choice((0, 1, small(0, 7), 8, -1, small(0, 7))),
                     rng.choice((1, 100, -100, 9999, -9999, small(-500, 500), word())), 0, 0]
            elif op == 14:
                a = [small(0, 7), 0, 0, 0]
            elif op == 15:
                a = [rng.choice((0, 1, 2, -1)), rng.choice((100, 999, small(-2000, 9999), word())),
                     rng.choice((0, 1, 2, 3, 5, 8, small(-3, 20))), 0]
            elif op == 16:
                a = [small(0, 7), 0, 0, 0]
            elif op == 17:
                a = [rng.choice(item_ids + [0, 0x27F, 0x280, -1, small(0, 0x400)]), 0, 0, 0]
            elif op == 18:
                a = [small(0, 511), 0, 0, 0]
            pokes = []
            for _p in range(rng.choice((0, 0, 1, 2, 3, 4))):
                r = rng.random()
                if r < 0.6:
                    off, size, kind = rng.choice(FIELDS)
                    pokes.append(((0 if size == 4 else 1) << 16 | off, field(kind)))
                elif r < 0.7:
                    pokes.append((2 << 16 | small(0, 8), rng.choice((0, 1, 1, 2, small(-1, 3))) if True else 0))
                elif r < 0.75:
                    pokes.append((3 << 16, rng.choice((0, 1))))
                elif r < 0.8:
                    pokes.append((4 << 16, rng.choice((0, 1, 2))))
                elif r < 0.9:
                    pokes.append((5 << 16 | (small(0, 23) * 10 + small(0, 9)),
                                  rng.choice((0, 0x80, 0x40, 999, 9999, small(-10, 10000)))))
                elif r < 0.95:
                    pokes.append((6 << 16 | small(0, 47), rng.choice((0,) + tuple(item_ids))))
                else:
                    pokes.append((7 << 16 | small(0, NITEMS), rng.choice((0, 1, 98, 99))))
            if any(caster_dependent(r) for r in mrecs):  # (the caster stays)
                pokes = [(f, v) for f, v in pokes if f != 0x38]
            # (a widget's picked index stays 0..7)
            pokes = [(f, (v & 7) if (f >> 16 == 2 and (f & 0xFFFF) % 3 == 2) else v) for f, v in pokes]
            pokes = pokes[:NPOKE - 4]
            if restore is not None:  # (the NULL item's slot goes back to empty)
                pokes.insert(0, (6 << 16 | restore, 0))
                restore = None
            if op == 4 and rng.random() < 0.04:
                # A bag id >= 0x280 under the cursor on the item list (GetItemData's NULL, 0x3fe774): the list tab is
                # not 0, so the original never dereferences the NULL record (IsItemSelect's use path needs tab 0).
                k = small(0, 47)
                pokes += [(0x40, 0), (0x2BC, rng.choice((1, 2, 3))), (0x28, k),
                          (6 << 16 | k, rng.choice((0x280, -1, 0x7FFF)))]
                restore = k
            o = {"op": op, "a": a, "pokes": pokes[:NPOKE],
                 "rv": [rng.choice((0, 0, 0, 0, 1, 1, small(0, 9), 0x64, 0x65, 0x67, rng.choice((2, 3, 4)), word(),
                                    rng.choice((RESET12, 0, 1))))
                        for _ in range(NRV)]}
            ops.append(o)
        c["ops"] = ops
        cases.append(c)
    return cases


def Z(c):
    """A generated case, pickled and zlib-compressed until it runs (Milestone 89: 10000 raw case dicts and the whole
    port output took ~12 GB; run_tests runs four suites at a time under ~4 GB each)."""
    return zlib.compress(pickle.dumps(c, 4), 1)


def U(z):
    return pickle.loads(zlib.decompress(z))


def write_cases(path, cases):
    fh = open(path, "wb")
    fh.write(struct.pack("<i", len(cases)))
    for z in cases:
        c = U(z)
        w = []
        w.append(struct.pack("<i", c["party"]))
        w.append(struct.pack("<24i", *c["slots"]))
        for r in c["roster"]:
            w.append(struct.pack("<10i", *[s32(x) for x in r]))
        w.append(struct.pack("<%di" % NITEMS, *c["item_ids"]))
        w.extend(c["irecs"])
        w.append(struct.pack("<%di" % NMAGIC, *c["magic_ids"]))
        w.extend(c["mrecs"])
        w.append(struct.pack("<%di" % BAGSNAP, *c["bag"]))
        w.append(struct.pack("<%di" % (NITEMS + 1), *c["counts"]))
        w.append(c["img"])
        for x in c["widgets"]:
            w.append(struct.pack("<3i", *x))
        w.append(struct.pack("<8i", *c["b0"]))
        w.append(struct.pack("<i", c["e0"]))
        w.append(struct.pack("<24i", *[s32(x) for x in c["anm88"]]))
        w.append(struct.pack("<2i", c["touch"], s32(c["g21420"])))
        m84.write_state(w, c.get("m84") or m84.default_state())
        m85.write_state(w, c.get("m85") or m85.default_state())
        m86.write_state(w, c.get("m86"))
        m87.write_state(w, c.get("m87"))
        w.append(struct.pack("<i", len(c["ops"])))
        for o in c["ops"]:
            w.append(struct.pack("<%di" % (1 + NARG), o["op"], *[s32(x) for x in o["a"]]))
            pk = list(o["pokes"]) + [(-1, 0)] * (NPOKE - len(o["pokes"]))
            for f, v in pk:
                w.append(struct.pack("<2i", f, s32(v)))
            w.append(struct.pack("<%di" % NRV, *[s32(x) for x in o["rv"]]))
        fh.write(b"".join(w))
    fh.close()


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
    return ints, ret, tuple(calls)


def main():
    so, cases_bin = sys.argv[1:3]
    n_cases = int(sys.argv[3]) if len(sys.argv) > 3 else 2000
    seed = int(sys.argv[4]) if len(sys.argv) > 4 else 83
    e = emu_core.Emu(so)
    with tempfile.TemporaryDirectory() as td:
        return run(e, cases_bin, td, n_cases, seed)


def run(e, cases_bin, td, n_cases, seed):
    cases = [Z(c) for c in gen_cases(n_cases, seed)]
    if not os.environ.get("EMU_NO84"):
        cases += [Z(c) for c in m84.gen_cases(n_cases, seed, MSIZE, NITEMS, NMAGIC, BAGSNAP, NRV, NPOKE, NARG)]
    k85 = len(cases)
    if not os.environ.get("EMU_NO85"):
        cases += [Z(c) for c in m85.gen_cases(n_cases, seed, MSIZE, NITEMS, NMAGIC, BAGSNAP, NRV, NPOKE, NARG, m84)]
    k86 = len(cases)
    if not os.environ.get("EMU_NO86"):
        cases += [Z(c) for c in m86.gen_cases(n_cases, seed, MSIZE, NITEMS, NMAGIC, BAGSNAP, NRV, NPOKE, NARG, m84, m85)]
    k87 = len(cases)
    if not os.environ.get("EMU_NO87"):
        cases += [Z(c) for c in m87.gen_cases(n_cases, seed, MSIZE, NITEMS, NMAGIC, BAGSNAP, NRV, NPOKE, NARG, m84, m85,
                                               m86)]
    k87d = len(cases)
    if not os.environ.get("EMU_NO87"):
        # (Milestone 91: the directed M87 rare-path cases, hand-built from fixed templates outside the random streams)
        cases += [Z(c) for c in m87.directed_cases(MSIZE, NITEMS, NMAGIC, BAGSNAP, NRV, NPOKE, NARG, m84, m85, m86)]
    if os.environ.get("EMU_ONLY84"):
        cases = cases[n_cases:2 * n_cases]
    if os.environ.get("EMU_ONLY85"):
        cases = cases[k85:k86]
    if os.environ.get("EMU_ONLY86"):
        cases = cases[k86:k87]
    if os.environ.get("EMU_ONLY87"):
        cases = cases[k87:]
    if os.environ.get("EMU_ONLY87D"):
        cases = cases[k87d:]
    n_all = len(cases)
    sh = shard.spec()
    if shard.merging():  # (S1: the merge run runs no case)
        cases = []
    elif sh:  # (S1: every N-th chunk of 64 cases; the port binary runs the same subset)
        cases = [c for i, c in enumerate(cases) if (i // 64) % sh[1] == sh[0]]
    cin, cout = os.path.join(td, "cases.bin"), os.path.join(td, "out.bin")
    write_cases(cin, cases)
    cv = os.environ.get("EMU_CANARY")
    canary = ({"84": ["--canary84"], "85": ["--canary85"], "86": ["--canary86"], "87": ["--canary87"]}.get(cv, ["--canary"])) if cv else []
    port = None
    if cases:  # (the S1 merge run has none)
        r = subprocess.run([cases_bin] + canary + [cin, cout], capture_output=True, text=True)
        if r.returncode:
            print("emu_menu: menu_cases failed (%d): %s" % (r.returncode, r.stderr.strip()[-400:]))
            return 1
        port_f = open(cout, "rb")  # (mapped; the compared pages are dropped as the run goes)
        port = Reader(mmap.mmap(port_f.fileno(), 0, access=mmap.ACCESS_READ))
    hits = {"heal": 0, "heal_all_div": 0, "spread": 0, "revive": 0, "cure": 0, "toggle": 0, "full": 0, "mp_cost": 0,
            "models": 0, "item_used": 0, "item_up": 0, "swap": 0, "sort": 0, "discard": 0, "memory": 0,
            "use_page": 0, "menu_close": 0, "page_change": 0, "shop": 0, "status": 0}
    for k in list(m84.AT.values()) + list(m85.AT.values()) + list(m86.AT.values()) + list(m87.AT.values()):
        hits[k] = 0

    st = {"calls": [], "op": None, "low": False, "k": 0, "new": 0, "malloc": 0}
    fmt_re = re.compile(rb"%[ds]")
    reg = e.uc.reg_read
    argreg = emu_core.ARGS + (UC_ARM64_REG_X6, UC_ARM64_REG_X7)

    def cstr_b(a):
        out = bytearray()
        while True:
            ch = e.r8(a + len(out))
            if not ch:
                return bytes(out)
            out.append(ch)

    def nxt():
        v = st["op"]["rv"][st["k"] % NRV]
        st["k"] += 1
        return v & 0xFFFFFFFF

    def log(kind, args=()):
        st["calls"].append((kind, tuple(s32(a) for a in args), ()))

    def hk(sym, fn, real=()):
        if sym not in e.syms:
            raise RuntimeError("missing symbol " + sym)
        if not real:
            e.hook(e.syms[sym], fn)
            return

        def cb(uc, address, size, _):  # (run for real during the `real` ops)
            if st["op"]["op"] not in real:
                e._ret(fn(e))
        e.uc.hook_add(UC_HOOK_CODE, cb, begin=e.syms[sym], end=e.syms[sym])
        e.uc.ctl_remove_cache(e.syms[sym], e.syms[sym] + 4)

    # Objects: three widgets, 24 anm ctrls, the widget item with its 8 entries, the touch block, the tables.
    WIDGETS = [0] + [e.alloc(0x100, bytes(0x100)) for _ in range(3)]
    ANMS = [0] + [e.alloc(0x100, bytes(0x100)) for _ in range(24)]
    ITEMOBJ = e.alloc(0x100, bytes(0x100))
    B0 = e.alloc(0x40, bytes(0x40))
    ENTRIES = [0] + [e.alloc(0x100, bytes(0x100)) for _ in range(16)]
    e.w64(ITEMOBJ + 0xB0, B0)
    ITEMOBJ2 = e.alloc(0x100, bytes(0x100))
    B1 = e.alloc(0x40, bytes(0x40))
    e.w64(ITEMOBJ2 + 0xB0, B1)
    TOUCH = e.alloc(0x40, bytes(0x40))
    MAGIC = e.alloc(512 * 0x58, bytes(512 * 0x58))
    COUNTS = e.alloc(4 * 0x280, bytes(4 * 0x280))
    BAG = e.alloc(4 * 0x280, bytes(4 * 0x280))
    e.w64(G + 0x343C0, MAGIC)
    e.w64(G + 0x25338, COUNTS)
    e.w64(G + 0x25340, BAG)
    WID_ID = {a: i for i, a in enumerate(WIDGETS)}
    ANM_ID = {a: i for i, a in enumerate(ANMS)}
    ENT_ID = {a: i for i, a in enumerate(ENTRIES)}

    def h_sprintf(m):
        fmt = cstr_b(m.arg(1))
        regs = [m.arg(2), m.arg(3), m.arg(4), m.arg(5), reg(UC_ARM64_REG_X6), reg(UC_ARM64_REG_X7)]
        ints = [s32(regs[k]) for k, spec in enumerate(fmt_re.findall(fmt)) if spec == b"%d"]
        st["calls"].append((1, tuple(ints), (fmt,)))
        return 0
    hk(GC + "8_sprintfEPKcz", h_sprintf)

    for kind, sym, n in SIMPLE:
        def fn(m, kind=kind, n=n):
            log(kind, tuple(reg(argreg[1 + j]) for j in range(n)))
            v = nxt()
            if kind == 11 and v == RESET12:
                e.w32(M + 0x40, 12)
            return v
        real = ((m84.M84_OPS if kind in m84.PAGE_KINDS else ()) + (m85.M85_OPS if kind in m85.REAL_KINDS else ()) +
                (m86.M86_OPS if kind in m86.REAL_KINDS else ()) + (m87.M87_OPS if kind in m87.REAL_KINDS else ()))
        if real:  # (run for real during the M84 / M85 ops)
            def cb(uc, address, size, _, fn=fn, real=real):
                if st["op"]["op"] not in real:
                    e._ret(fn(e))
            e.uc.hook_add(UC_HOOK_CODE, cb, begin=e.syms[sym], end=e.syms[sym])
            e.uc.ctl_remove_cache(e.syms[sym], e.syms[sym] + 4)
            continue
        hk(sym, fn)

    # Milestone 84: the system message table [GameClass+0x4de00] (entry n -> MSGSTR + 16 n), StartDialog,
    # SetMemberEquipStatus(int), CalcViewAtc.
    MSGSTR = e.alloc(16 * 1024, bytes(16 * 1024))
    MSGTAB = e.alloc(8 * 1024, struct.pack("<1024Q", *[MSGSTR + 16 * i for i in range(1024)]))
    e.w64(G + 0x4DE00, MSGTAB)

    def h_dialog(m):
        log(66, ((m.arg(3) - MSGSTR) // 16, m.arg(1), m.arg(4), m.arg(5), reg(UC_ARM64_REG_X6) & 0xFF))
        return nxt()
    hk(GC + "11StartDialogEiPKcS1_iib", h_dialog)

    def h_equip_id(m):
        mi = s32(m.arg(1))
        eq = [e.r16s(ROSTER + mi * 0x4C4 + 0x4E + 2 * k) for k in range(5)] if 0 <= mi < 24 else [999] * 5
        log(68, tuple([mi] + eq))
        v = nxt()
        if 0 <= mi < 24:  # (the recomputed defence: the armour preview compares +0x214 with the copy +0x360)
            e.w32(ROSTER + mi * 0x4C4 + 0x214, s32(v))
        return v
    hk(GC + "20SetMemberEquipStatusEi", h_equip_id)

    def h_viewatc(m):
        log(69, (member(m.arg(1)),))
        return nxt()
    hk(GC + "11CalcViewAtcER13MEMBER_STATUS", h_viewatc)

    def obj(kind, ids, ret=None):
        def fn(m):
            log(kind, (ids.get(m.arg(0), 999),))
            v = nxt()
            return v if ret is None else ret
        return fn
    hk("_ZN10MenuWidget6UpdateEv", obj(14, WID_ID))
    hk("_ZN10MenuWidget8FinalizeEv", obj(36, WID_ID))
    hk("_ZN10MenuWidgetD1Ev", obj(37, WID_ID))
    hk("_ZN10MenuWidgetC1Ev", obj(40, WID_ID))
    hk("_ZN10MenuWidget10InitializeEv", obj(41, WID_ID))
    hk("_ZN10MtxAnmCtrl4ExecEv", obj(26, ANM_ID))
    hk("_ZN10MtxAnmCtrl10InitializeEv", obj(43, ANM_ID))
    hk("_ZN10MtxAnmCtrl7ReleaseEv", obj(44, ANM_ID))

    def h_delete(m):
        log(38, (WID_ID.get(m.arg(0), 999),))
        nxt()
        return 0
    hk("_ZdlPv", h_delete)

    def h_new(m):
        log(39, (m.arg(0),))
        nxt()
        a = WIDGETS[st["new"] % 3 + 1]
        st["new"] += 1
        return a
    hk("_Znwm", h_new)

    def h_malloc(m):
        log(42, (m.arg(0),))
        nxt()
        a = ANMS[st["malloc"] % 24 + 1]
        st["malloc"] += 1
        return a
    hk("_Z7_MALLOCi", h_malloc)

    def h_setanime(m):
        log(45, (ANM_ID.get(m.arg(0), 999), m.arg(1)))
        return nxt()
    hk("_ZN10MtxAnmCtrl10SetAnimeIDEi", h_setanime)

    def h_getitem(m):
        log(46, (WID_ID.get(m.arg(0), 999), m.arg(1)))
        nxt()
        return ITEMOBJ2 if st["op"]["op"] in m87.M87_OPS and m.arg(1) != 0 else ITEMOBJ
    hk("_ZN10MenuWidget7GetItemEi", h_getitem)

    st["teleport"] = 0
    ACTIVE = e.syms["g_ActivePartyCount"]
    CMDTAB = e.alloc(m86.NCMDTAB * 0x30, bytes(m86.NCMDTAB * 0x30))
    PASTAB = e.alloc(m86.NPAS * 0x30, bytes(m86.NPAS * 0x30))
    FLAGS = e.alloc(256, bytes(256))
    LINK = e.alloc(m86.NLINK, bytes(m86.NLINK))
    e.w64(G + 0x4DE68, LINK)
    e.w64(G + 0x343E8, CMDTAB)
    e.w64(G + 0x34410, PASTAB)
    e.w64(G + 0x34438, FLAGS)

    def filled_slot(v):  # (M85 ops: a filled slot of the current party, picked by the scripted value)
        pt = s32(e.r32(G + 0x21424))
        fs = [i for i in range(8) if s32(e.r32(SLOTS + 4 * (pt * 8 + i))) != -1]
        return fs[v % len(fs)]

    def h_nextpos(m):
        log(47, (m.arg(1), m.arg(2)))
        v = nxt()
        return filled_slot(v) if st["op"]["op"] in m85.M85_OPS + m86.M86_OPS + m87.M87_OPS else v % 8

    def cb_nextpos(uc, address, size, _):  # (op 55 runs it for real)
        if st["op"]["op"] != 55:
            e._ret(h_nextpos(e))
    e.uc.hook_add(UC_HOOK_CODE, cb_nextpos, begin=e.syms[GC + "16GetNextMemberPosEii"],
                  end=e.syms[GC + "16GetNextMemberPosEii"])
    e.uc.ctl_remove_cache(e.syms[GC + "16GetNextMemberPosEii"], e.syms[GC + "16GetNextMemberPosEii"] + 4)

    def member(p):
        d = p - ROSTER
        return d // 0x4C4 if d % 0x4C4 == 0 else 999

    def member_or_null(p):
        return -1 if p == 0 else member(p)

    def h_model(m):
        sp = reg(UC_ARM64_REG_SP)
        mi = member(m.arg(1))
        extra = (e.r8(ROSTER + mi * 0x4C4 + 0x34),) if st["op"]["op"] in m87.M87_OPS and mi < 24 else ()
        log(49, (mi, ANM_ID.get(m.arg(2), 999), m.arg(3), m.arg(4), m.arg(5),
                 reg(UC_ARM64_REG_X6) & 0xFF, reg(UC_ARM64_REG_X7) & 0xFFFFFFFF, e.r8(sp)) + extra)
        return nxt()
    hk(GC + "18ReadPlayerJobModelER13MEMBER_STATUSR10MtxAnmCtrliibbib", h_model)

    def h_equip(m):
        log(50, (member(m.arg(1)),))
        return nxt()
    hk(GC + "20SetMemberEquipStatusER13MEMBER_STATUS", h_equip)

    def h_jobstatus(m):
        log(51, (member(m.arg(1)), m.arg(2) & 0xFF))
        return nxt()
    hk(GC + "12SetJobStatusER13MEMBER_STATUSb", h_jobstatus)

    def h_readall(m):
        log(60, ((m.arg(1) - SLOTS) // 4, m.arg(2), m.arg(3) & 0xFF))
        return nxt()
    hk(MC + "17ReadMenuImage_AllEPiib", h_readall)

    # Milestone 85.
    def h_tapindex(m):
        log(71)
        v = s32(nxt())
        return filled_slot(v) & 0xFFFFFFFF if v >= 0 else v & 0xFFFFFFFF
    hk(MC + "22CalcPlayerIconTapIndexEv", h_tapindex, m86.M86_OPS)

    def h_member_call(kind, nargs):
        def fn(m):
            log(kind, (member_or_null(m.arg(1)),) + tuple(m.arg(2 + j) & (0xFF if j == 1 else 0xFFFFFFFF)
                                                          for j in range(nargs)))
            return nxt()
        return fn
    hk(MC + "14SetEquipStrongEP13MEMBER_STATUS", h_member_call(73, 0), m86.M86_OPS + m87.M87_OPS)
    hk(GC + "23CreateMemberMenuCommandER13MEMBER_STATUS", h_member_call(74, 0), m86.M86_OPS)
    hk(GC + "12MakeList_MgcER13MEMBER_STATUSib", h_member_call(75, 2), m86.M86_OPS)
    # Milestone 86.
    for kind, sym, n in m86.MEMBER_HOOKS:
        hk(sym, h_member_call(kind, n), m87.M87_OPS)

    # Milestone 87.
    def h_member_full(kind, nargs):
        def fn(m):
            log(kind, (member_or_null(m.arg(1)),) + tuple(m.arg(2 + j) for j in range(nargs)))
            return nxt()
        return fn
    for kind, sym, n in m87.MEMBER_HOOKS:
        hk(sym, h_member_full(kind, n))

    e.w64(G + 0x4DEE8, 0)  # (M90: SetDialogSelectSE runs for real; no dialog widget)

    def h_parent(m):
        log(92, (ANM_ID.get(m.arg(0), 999), ANM_ID.get(m.arg(1), 999)))
        return nxt()
    hk("_ZN10MtxAnmCtrl13SetParentDataEPS_", h_parent)

    def f2b(v):
        return struct.unpack("<I", struct.pack("<f", float(s32(v))))[0]

    def h_touchpos(kind, two):
        def fn(m):
            log(kind, (m.arg(1),))
            e.uc.reg_write(UC_ARM64_REG_S0, f2b(nxt()))
            if two:
                e.uc.reg_write(UC_ARM64_REG_S1, f2b(nxt()))
            return 0
        return fn
    hk("_ZN13MtxTouchPanel11GetPositionEi", h_touchpos(85, True))
    hk("_ZN13MtxTouchPanel14CalcMoveLengthEi", h_touchpos(86, False))
    hk("_ZN13MtxTouchPanel16GetStartPositionEi", h_touchpos(87, True))

    def h_rect(m):
        log(89, tuple(reg(r) & 0xFFFFFFFF for r in (UC_ARM64_REG_S0, UC_ARM64_REG_S1, UC_ARM64_REG_S2, UC_ARM64_REG_S3))
            + (m.arg(1),))
        return nxt()
    hk("_ZN13MtxTouchPanel12SetTouchRectEffffi", h_rect)
    hk("_ZN10FieldClass17IsTeleportEnabledEv", lambda m: st["teleport"])

    def h_sysmsg(m):
        log(78, (m.arg(1),))
        nxt()
        return MSGSTR + 16 * (m.arg(1) & 1023)
    hk(GC + "16GetSystemMessageEi", h_sysmsg)
    CMDLIST = e.alloc(4 * m85.NCMD, bytes(4 * m85.NCMD))
    hk("_Z12GetTouchInfov", lambda m: TOUCH)

    def h_low(uc, access, addr, size, value, _):
        st["low"] = True
        uc.emu_stop()
    e.uc.hook_add(UC_HOOK_MEM_READ, h_low, begin=0, end=0xFFF)

    seen = set()
    # Path counters by address: the bag swap's store, the all-target spell split (CalcTargetDivDamage).
    AT = {0x3FE1B4: "swap", 0x4048C4: "heal_all_div"}
    AT.update(m84.AT)
    AT.update(m85.AT)
    AT.update(m86.AT)
    AT.update(m87.AT)

    def h_cov(uc, addr, size, _):
        seen.add(addr)
        if addr in AT:
            hits[AT[addr]] += 1
    for lo, hi in RANGES.values():
        e.uc.hook_add(UC_HOOK_CODE, h_cov, begin=lo, end=hi - 1)
        e.uc.ctl_remove_cache(lo, hi)

    PTRS = [(0x748 + 8 * i, ANMS, ANM_ID) for i in range(24)] + [(o, WIDGETS, WID_ID) for o in (0xC10, 0xC18, 0xC20)]

    def put_image(img):
        b = bytearray(img)
        for off, objs, _ in PTRS:
            i = struct.unpack_from("<Q", b, off)[0]
            struct.pack_into("<Q", b, off, objs[i] if 0 <= i < len(objs) else 0)
        e.uc.mem_write(M, bytes(b))

    def get_image():
        b = bytearray(e.uc.mem_read(M, MSIZE))
        for off, _, ids in PTRS:
            a = struct.unpack_from("<Q", b, off)[0]
            struct.pack_into("<Q", b, off, ids.get(a, 999))
        return struct.unpack("<%di" % (MSIZE // 4), bytes(b))

    def roster_get(mi, f):
        a = ROSTER + mi * 0x4C4 + ROFF[f]
        if RSIZE[f] == 1:
            return struct.unpack("<b", e.uc.mem_read(a, 1))[0]
        if RSIZE[f] == 2:
            return e.r16s(a)
        return e.r32(a)

    def roster_set(mi, f, v):
        a = ROSTER + mi * 0x4C4 + ROFF[f]
        e.uc.mem_write(a, struct.pack("<i", s32(v))[:RSIZE[f]])

    def poke(c, code, v):
        kind, x = code >> 16, code & 0xFFFF
        if kind == 0:
            e.w32(M + x, s32(v))
        elif kind == 1:
            e.uc.mem_write(M + x, bytes([v & 0xFF]))
        elif kind == 2:
            e.w32(WIDGETS[x // 3 + 1] + (0x40, 0x44, 0x48)[x % 3], s32(v))
        elif kind == 3:
            e.uc.mem_write(TOUCH + 0x10, bytes([v & 0xFF]))
        elif kind == 4:
            e.w32(G + 0x21420, s32(v))
        elif kind == 5:
            roster_set(x // 10, x % 10, v)
        elif kind == 6:
            e.w32(BAG + 4 * x, s32(v))
        elif kind == 7:
            e.w32(COUNTS + 4 * (0 if x == 0 else c["item_ids"][x - 1]), s32(v))
        elif kind == 8:  # (M84) the list's count / cursor / top row
            e.w32(G + (0x17654, 0x17658, 0x17660)[x], s32(v))
        elif kind == 9:  # (M84) the current bag's gil
            e.w32(G + 0x21488 + 4 * e.r32(G + 0x21730), s32(v))
        elif kind == 10:  # (M84) the shop's kind / count
            e.w32(G + 0x19EC4 + 4 * x, s32(v))
        elif kind == 11:  # (M85) the spell page count, +0x4deb0, IsDialogExec, +0x42d01
            if x == 0:
                e.w32(G + 0x34430, s32(v))
            elif x == 1:
                e.w32(G + 0x4DEB0, s32(v))
            else:
                e.uc.mem_write(G + (0x4DEF0 if x == 2 else 0x42D01), bytes([v & 0xFF]))
        elif kind == 12:  # (M85) a member's equipment word
            e.uc.mem_write(ROSTER + (x // 5) * 0x4C4 + 0x4E + 2 * (x % 5), struct.pack("<H", v & 0xFFFF))
        elif kind == 13:  # (M86) GetTouchInfo() +6, g_ActivePartyCount
            if x == 0:
                e.uc.mem_write(TOUCH + 6, bytes([v & 0xFF]))
            else:
                e.w32(ACTIVE, s32(v))
        elif kind == 14:  # (M87) g_IsE3Mode, the jobs the party has (GameClass+0x21524 + x - 1)
            e.uc.mem_write(E3 if x == 0 else G + 0x21524 + x - 1, bytes([v & 0xFF]))
        elif kind == 16:  # (M87) the whole bag (0x280 slots) holds item v
            e.uc.mem_write(BAG, struct.pack("<i", s32(v)) * 0x280)
        elif kind == 15:  # (M87) a roster field (menu_m87.POKE87)
            off, size = m87.POKE87[x % 64]
            e.uc.mem_write(ROSTER + (x // 64) * 0x4C4 + off, struct.pack("<i", s32(v))[:size])

    def snap(c, ret):
        v = list(get_image())
        for w in WIDGETS[1:]:
            v += [e.r32(w + 0x40), e.r32(w + 0x44), e.r32(w + 0x48)]
        v += [ENT_ID.get(e.r64(B0 + 8 * i), 999) for i in range(8)]
        v.append(ENT_ID.get(e.r64(ITEMOBJ + 0xE0), 999))
        v += [e.r32(a + 0x88) for a in ANMS[1:]]
        v.append(e.r8(TOUCH + 0x10))
        v.append(e.r32(G + 0x21420))
        for mi in range(24):
            for f in range(10):
                v.append(roster_get(mi, f))
        v += list(struct.unpack("<%di" % BAGSNAP, bytes(e.uc.mem_read(BAG, 4 * BAGSNAP))))
        v.append(e.r32(COUNTS))
        v += [e.r32(COUNTS + 4 * i) for i in c["item_ids"]]
        # (M84) the gil, the party-wide spells, the list (+0..+0x18, 64 ids, 64 icons, the 20 enabled words, the flag),
        # the members' equipment.
        v += [s32(e.r32(G + 0x21488 + 4 * k)) for k in range(3)]
        v += list(struct.unpack("<24i", bytes(e.uc.mem_read(G + 0x21494, 96))))
        v += list(struct.unpack("<7i", bytes(e.uc.mem_read(G + 0x17650, 28))))
        v += list(struct.unpack("<64i", bytes(e.uc.mem_read(G + 0x1766C, 256))))
        v += list(struct.unpack("<32i", bytes(e.uc.mem_read(G + 0x1806C, 128))))
        v += list(struct.unpack("<20i", bytes(e.uc.mem_read(G + 0x1856C, 80))))
        v.append(s32(e.r32(G + 0x185BC)))
        for mi in range(24):
            v += [e.r16s(ROSTER + mi * 0x4C4 + 0x4E + 2 * k) for k in range(5)]
        # (M86) the member's command pages: the count, the first 16 ids and flags, GameClass+0x4deb0.
        v.append(e.r32(G + 0x34430))
        v += list(struct.unpack("<16i", bytes(e.uc.mem_read(CMDLIST, 64))))
        v += list(struct.unpack("<4i", bytes(e.uc.mem_read(FLAGS, 16))))
        v.append(e.r32(G + 0x4DEB0))
        # (M87) the second widget item's current entry, the entries' +0xf / +0xb4 / +0xb8, the select list (count, 16
        # ids), the roster's job fields and set slots.
        v.append(ENT_ID.get(e.r64(ITEMOBJ2 + 0xE0), 999))
        v += [e.r8(a + 0xF) | e.r8(a + 0xB4) << 8 | e.r8(a + 0xB8) << 16 for a in ENTRIES[1:]]
        v += list(struct.unpack("<17i", bytes(e.uc.mem_read(G + 0x21528, 68))))
        for mi in range(24):
            for off, n in m87.RBLOB87 + ((0x2F4, 0x1C),):
                v += list(e.uc.mem_read(ROSTER + mi * 0x4C4 + off, n))
        return tuple(v), ret, tuple(st["calls"])

    def call(op, a):
        this = {"M": M, "G": G, "B": G + 0x44D90}[THIS[op]]
        args = [this] + list(a)
        if op == 8:
            args = [M, ITEMS + a[0] * 0x60, a[1], a[2]]
        if op == 20:
            args = [M, ITEMS + a[0] * 0x60]
        if op == 47:
            args = [M, ROSTER + a[0] * 0x4C4, MAGIC + a[1] * 0x58]
        if op in m86.MEMBER_ARG_OPS:
            args = [this, ROSTER + a[0] * 0x4C4]
        if op in m87.MEMBER_ARG_OPS:
            args = [this, ROSTER + a[0] * 0x4C4, a[1], a[2]]
        for rg, val in zip(emu_core.ARGS, args):
            e.uc.reg_write(rg, val & 0xFFFFFFFFFFFFFFFF)
        e.uc.reg_write(UC_ARM64_REG_SP, emu_core.STACK - 0x1000)
        e.uc.reg_write(UC_ARM64_REG_LR, emu_core.RET)
        try:
            e.uc.emu_start(e.syms[SYM[op]], emu_core.RET, count=LIMIT)
        except UcError as ex:
            raise RuntimeError("fault in %s (case %d): %s pc %#x" % (NAMES[op], st["ci"], ex, reg(UC_ARM64_REG_PC)))
        if st["low"]:
            raise RuntimeError("%s loaded below 0x1000 at pc %#x (case %d)" % (NAMES[op], reg(UC_ARM64_REG_PC),
                                                                              st["ci"]))
        if reg(UC_ARM64_REG_PC) != emu_core.RET:
            raise RuntimeError("%s did not return (pc %#x, case %d)" % (NAMES[op], reg(UC_ARM64_REG_PC), st["ci"]))
        x0 = reg(emu_core.ARGS[0])
        if op == 16:
            return e.r32(x0 + 4 * a[0])
        if op == 17:
            return -1 if x0 == 0 else (x0 - ITEMS) // 0x60
        if op == 18:
            return (x0 - MAGIC) // 0x58
        return x0

    zero_list = bytes(0x185C0 - 0x17650)

    def put84(s4):
        for mi, r in enumerate(s4["roster"]):
            base = ROSTER + mi * 0x4C4
            e.uc.mem_write(base + 0x4E, struct.pack("<5H", *[x & 0xFFFF for x in r[:5]]))
            for k, off in enumerate(m84.STATOFF):
                e.w32(base + off, s32(r[5 + k]))
            e.uc.mem_write(base + 0x28C, struct.pack("<32H", *[x & 0xFFFF for x in r[14:46]]))
        e.uc.mem_write(G + 0x19EC4, struct.pack("<%di" % m84.NSHOP, *[s32(x) for x in s4["shop"]]))
        e.uc.mem_write(G + 0x17650, zero_list)
        lst = s4["list"]
        e.w32(G + 0x17654, s32(lst[0]))
        e.w32(G + 0x17658, s32(lst[1]))
        e.w32(G + 0x17660, s32(lst[2]))
        e.uc.mem_write(G + 0x1766C, struct.pack("<64i", *[s32(x) for x in lst[3:]]))
        for k in range(3):
            e.w32(G + 0x21488 + 4 * k, s32(s4["money"][k]))
        e.w32(G + 0x21730, s4["bag"])
        e.uc.mem_write(G + 0x21494, s4["pmagic"])
        for a, v in zip(ANMS[1:], s4["anm84"]):
            e.w32(a + 0x84, s32(v))

    def put85(s5):
        for mi, r in enumerate(s5["roster"]):
            base = ROSTER + mi * 0x4C4
            e.uc.mem_write(base + 0x30, bytes([r[0] & 0xFF]))
            e.w32(base + 0x58, s32(r[1]))
            e.w32(base + 0x128, s32(r[2]))
            e.uc.mem_write(base + 0x12C, bytes([r[3] & 0xFF]))
        e.w32(G + 0x34430, s5["cmd_count"])
        e.w64(G + 0x34440, CMDLIST)
        e.uc.mem_write(CMDLIST, struct.pack("<%di" % m85.NCMD, *[s32(x) for x in s5["cmds"]]))
        e.w32(G + 0x4DEB0, s5["g4deb0"])
        e.uc.mem_write(G + 0x4DEF0, bytes([s5["g4def0"] & 0xFF]))
        e.uc.mem_write(G + 0x42D01, bytes([s5["g42d01"] & 0xFF]))
        e.uc.mem_write(G + 0x1856C, struct.pack("<2i", *[s32(x) for x in s5["bits"]]))

    zero_cmd = bytes(m86.NCMDTAB * 0x30)
    zero_pas = bytes(m86.NPAS * 0x30)

    def put86(s6):
        e.uc.mem_write(FLAGS, bytes(256))
        if s6 is None:
            s6 = {"nmagic": 0, "ncmd": 0, "npas": 0, "cmdtab": zero_cmd, "pastab": zero_pas, "roster": None,
                  "pability": bytes(48), "menu_mode": 0, "teleport": 0, "touch6": 0, "active": 5,
                  "link": bytes(m86.NLINK)}
        e.uc.mem_write(LINK, s6["link"])
        e.w32(G + 0x343E0, s6["nmagic"])
        e.w32(G + 0x343E4, s6["ncmd"])
        e.w32(G + 0x34408, s6["npas"])
        e.uc.mem_write(CMDTAB, s6["cmdtab"])
        e.uc.mem_write(PASTAB, s6["pastab"])
        if s6["roster"] is not None:
            for mi, b in enumerate(s6["roster"]):
                p = 0
                for off, n in m86.RBLOB:
                    e.uc.mem_write(ROSTER + mi * 0x4C4 + off, b[p:p + n])
                    p += n
        e.uc.mem_write(G + 0x214F4, s6["pability"])
        e.w32(G + 0x175F8, s6["menu_mode"])
        st["teleport"] = s6["teleport"]
        e.uc.mem_write(TOUCH + 6, bytes([s6["touch6"]]))
        e.w32(ACTIVE, s6["active"])

    E3 = e.syms["g_IsE3Mode"]
    JOBS = e.alloc(m87.NJOB * 0x98, bytes(m87.NJOB * 0x98))
    e.w64(G + 0x4DDD0, JOBS)
    zero_jobs = bytes(m87.NJOB * 0x98)

    def put87(s7):
        e.uc.mem_write(G + 0x21528, bytes(0x204))
        e.uc.mem_write(ITEMOBJ2, bytes(0x100))
        e.w64(ITEMOBJ2 + 0xB0, B1)
        for a in ENTRIES[1:]:
            e.uc.mem_write(a, bytes(0x100))
        for it in (ITEMOBJ, ITEMOBJ2):
            for off in (0xAC, 0xF, 0xD8):
                e.uc.mem_write(it + off, bytes(8 if off == 0xD8 else 4 if off == 0xAC else 1))
        if s7 is None:
            e.w32(G + 0x4DDC8, 0)
            e.uc.mem_write(JOBS, zero_jobs)
            e.uc.mem_write(G + 0x21524, bytes(4))
            e.uc.mem_write(E3, bytes(1))
            e.uc.mem_write(B1, bytes(0x40))
            return
        e.w32(G + 0x4DDC8, s7["njob"])
        e.uc.mem_write(JOBS, s7["jobs"])
        e.uc.mem_write(G + 0x21524, s7["open"])
        for mi, b in enumerate(s7["roster"]):
            p = 0
            for off, n in m87.RBLOB87:
                e.uc.mem_write(ROSTER + mi * 0x4C4 + off, b[p:p + n])
                p += n
        e.uc.mem_write(E3, bytes([s7["e3"] & 0xFF]))
        for it, x in zip((ITEMOBJ, ITEMOBJ2), s7["items"]):
            e.w32(it + 0xAC, x["ac"])
            e.uc.mem_write(it + 0xF, bytes([x["f"] & 0xFF]))
            e.w64(it + 0xD8, ENTRIES[x["d8"]])
        for i in range(8):
            e.w64(B1 + 8 * i, ENTRIES[s7["b1"][i]])
        e.w64(ITEMOBJ2 + 0xE0, ENTRIES[s7["e1"]])
        for a, x in zip(ENTRIES[1:], s7["ent"]):
            e.uc.mem_write(a + 0xF, bytes([x[0] & 0xFF]))
            e.uc.mem_write(a + 0xB4, bytes([x[1] & 0xFF]))
            e.uc.mem_write(a + 0xB8, bytes([x[2] & 0xFF]))

    mism = 0
    per = {}
    n_snaps = 0
    zero_items = bytes(0x280 * 0x60)
    zero_magic = bytes(512 * 0x58)
    zero_roster = bytes(24 * 0x4C4)
    zero_bag = bytes(4 * 0x280)
    mism = 0
    per = {}
    n_snaps = 0
    for ci, c in enumerate(cases):
        c = U(c)
        st["ci"] = ci
        if ci % 256 == 255 and hasattr(port.b, "madvise"):
            port.b.madvise(mmap.MADV_DONTNEED, 0, port.p & ~(mmap.PAGESIZE - 1))
        e.uc.mem_write(ITEMS, zero_items)
        e.uc.mem_write(MAGIC, zero_magic)
        e.uc.mem_write(ROSTER, zero_roster)
        e.uc.mem_write(BAG, zero_bag)
        e.uc.mem_write(COUNTS, zero_bag)
        e.w32(G + 0x21424, c["party"])
        e.uc.mem_write(SLOTS, struct.pack("<24i", *c["slots"]))
        e.w32(G + 0x21488, -1)
        for mi, r in enumerate(c["roster"]):
            for f in range(10):
                roster_set(mi, f, r[f])
        for i, rec in zip(c["item_ids"], c["irecs"]):
            e.uc.mem_write(ITEMS + i * 0x60, rec)
        for i, rec in zip(c["magic_ids"], c["mrecs"]):
            e.uc.mem_write(MAGIC + i * 0x58, rec)
        e.uc.mem_write(BAG, struct.pack("<%di" % BAGSNAP, *c["bag"]))
        e.w32(COUNTS, c["counts"][0])
        for i, n in zip(c["item_ids"], c["counts"][1:]):
            e.w32(COUNTS + 4 * i, n)
        put_image(c["img"])
        for w, x in zip(WIDGETS[1:], c["widgets"]):
            e.w32(w + 0x40, x[0])
            e.w32(w + 0x44, x[1])
            e.w32(w + 0x48, x[2])
        for i in range(8):
            e.w64(B0 + 8 * i, ENTRIES[c["b0"][i]])
        e.w64(ITEMOBJ + 0xE0, ENTRIES[c["e0"]])
        for a, v in zip(ANMS[1:], c["anm88"]):
            e.w32(a + 0x88, s32(v))
        e.uc.mem_write(TOUCH + 0x10, bytes([c["touch"]]))
        e.w32(G + 0x21420, s32(c["g21420"]))
        put84(c.get("m84") or m84.default_state())
        put85(c.get("m85") or m85.default_state())
        put86(c.get("m86"))
        put87(c.get("m87"))
        oi = -1
        for oi, o in enumerate(c["ops"]):
            st["op"] = o
            st["calls"] = []
            st["low"] = False
            st["k"] = 0
            st["new"] = 0
            st["malloc"] = 0
            op = o["op"]
            for f, v in o["pokes"]:
                poke(c, f, v)
            before = snap(c, 0)[0]
            raw = call(op, o["a"])
            kind = RET[op]
            ret = s32(raw) if kind == "i" else (raw & 1 if kind == "b" else 0)
            mine = snap(c, ret)
            kinds = [x[0] for x in st["calls"]]
            nb = MSIZE // 4
            if 10 in kinds:
                hits["spread"] += 1
            changed = [i for i in range(nb + 9 + 9 + 24 + 2, nb + 9 + 9 + 24 + 2 + 240) if mine[0][i] != before[i]]
            if any((i - (nb + 44)) % 10 == 3 for i in changed):
                hits["heal"] += 1
            if op in (8, 9) and any(x[0] == 6 and x[1] == (0x3C,) for x in st["calls"]):
                hits["revive"] += 1
            if 49 in kinds:
                hits["models"] += 1
            if 7 in kinds:
                hits["toggle"] += 1
            if op == 4:
                b40 = before[0x40 // 4]
                if 59 in kinds:
                    hits["sort"] += 1
                if b40 == 3 and 58 not in kinds and mine[0][0x40 // 4] == 0:
                    hits["discard"] += 1
                if b40 == 6:
                    hits["memory"] += 1
                if b40 == 5:
                    hits["use_page"] += 1
            if op == 2:
                if ret:
                    hits["menu_close"] += 1
                if 12 in kinds:
                    hits["page_change"] += 1
                if any(28 <= k <= 33 for k in kinds):
                    hits["shop"] += 1
                if 27 in kinds:
                    hits["status"] += 1
            if op == 9 and 50 in kinds and any(x[0] == 6 for x in st["calls"]):
                if mine[0][nb + 44:nb + 44 + 240] != before[nb + 44:nb + 44 + 240]:
                    hits["cure"] += 1
            if op in (8, 4) and ret and op == 8:
                hits["item_used"] += 1
            if 51 in kinds:
                hits["item_up"] += 1
            if op == 9 and o["a"][1] and ret:
                hits["mp_cost"] += 1
            if op == 9 and all(x[0] != 10 for x in st["calls"]) and ret:
                hits["full"] += 1
            theirs = read_snap(port)
            n_snaps += 1
            t = per.setdefault(op, [0, 0])
            t[0] += 1
            if mine != theirs:
                t[1] += 1
                mism += 1
                if mism <= int(os.environ.get("EMU_SHOW", "6")):
                    print("emu_menu: MISMATCH case %d op %d %s args %r pokes %r:" % (ci, oi, NAMES[op], o["a"],
                                                                                    o["pokes"]))
                    if mine[0] != theirs[0]:
                        d = [(k, theirs[0][k], mine[0][k]) for k in range(min(len(mine[0]), len(theirs[0])))
                             if theirs[0][k] != mine[0][k]]
                        print("   state (index, port, emu): %r (n %d / %d)" % (d[:16], len(theirs[0]), len(mine[0])))
                    if mine[1] != theirs[1]:
                        print("   ret: port %r emu %r" % (theirs[1], mine[1]))
                    if mine[2] != theirs[2]:
                        print("   calls: port %r\n          emu %r" % (theirs[2], mine[2]))
                break
        else:
            continue
        for _ in range(oi + 1, len(c["ops"])):
            read_snap(port)
    ncases = len(cases)
    if sh:
        shard.dump(seen=seen, hits=hits, per_n={str(k): v[0] for k, v in per.items()},
                   per_m={str(k): v[1] for k, v in per.items()}, mism=mism, n_snaps=n_snaps, ncases=ncases)
        print("emu_menu: shard %s: %d cases, %d mismatches" % (os.environ["EMU_SHARD"], ncases, mism))
        return 1 if mism else 0
    if shard.merging():
        m = shard.merge()
        seen = m.get("seen", set())
        hits = {k: m["hits"].get(k, 0) for k in hits}
        per = {int(k): [v, m["per_m"].get(k, 0)] for k, v in m["per_n"].items()}
        mism, n_snaps, ncases = m["mism"], m["n_snaps"], m["ncases"]
        assert ncases == n_all, "shards ran %d of %d cases" % (ncases, n_all)
    for op in sorted(per):
        print("emu_menu: %-26s %6d ops, %d mismatches" % (NAMES[op], per[op][0], per[op][1]))
    for k, v in hits.items():
        print("emu_menu: %s %d" % (k, v))
    for nm, (lo, hi) in RANGES.items():
        n = (hi - lo) // 4
        missing = [hex(x) for x in range(lo, hi, 4) if x not in seen and x not in DEAD]
        dead = len([x for x in range(lo, hi, 4) if x in DEAD])
        if os.environ.get("EMU_MISSING") and missing:
            print("emu_menu: missing", nm, " ".join(missing))
        print("emu_menu: coverage %-26s %d / %d instructions%s%s" % (
            nm, n - len(missing) - dead, n, (" + %d dead" % dead) if dead else "",
            (" (not run: %s)" % " ".join(missing[:12])) if missing else ""))
    print("emu_menu: %d cases, %d operations, %d mismatches" % (ncases, n_snaps, mism))
    return 1 if mism else 0


if __name__ == "__main__":
    sys.exit(main())
