#!/usr/bin/env python3
"""emu_view.py -- Milestones 110 / 111: game/menu_view.cpp and menu_view_pages.cpp (what the menu pages draw: layout.dat's player,
the hand cursor, Status, the top page, Item, Magic, Ability, Job, Equip, Help, name input, world map, shop) against libjniproxy.so under unicorn.

The original's GameClass is booted from main.obb (its real tables and layout.dat). Each case pokes a MenuClass image, member
records, the bag, the menu lists and the drawing's GameClass words, then runs a few draw functions. Compared: every draw
command with its arguments in order (texts by content: each record's and message's pointer is replaced by a unique string),
the results, the user value / member / animator words, and the MenuClass words the drawing writes. Every instruction of RANGES
must run (DEAD: proven). Reads below 0x1000 fail. Directed cases cover the pages' sub modes; the random ones mix them.
Canaries: view_cases --canary (right-anchored layout texts one pixel off), --canary-cursor (the hand does not bob), --canary-save (a cleared
prologue's file keeps the prologue's name): must mismatch.

usage: emu_view.py <libjniproxy.so> <main.obb> <view_cases> [cases] [seed] [--canary | --canary-cursor]
"""
import os
import random
import struct
import subprocess
import sys
import tempfile

from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ
from unicorn.arm64_const import UC_ARM64_REG_PC, UC_ARM64_REG_S0, UC_ARM64_REG_SP

import emu_core
import obb

G = emu_core.GAME
M = G + 0x34460
MEM = 0x62000000
GFX, FONT, TEX, ANM, CELLS, WIDGET, WITEM, WENT, CMDS, FLAGS, ALT, WTAB, MSGP, WTEX, WCHARA, WPLAYER, WLIST, WROWS, WPLACES, WCONST, WMAPW, CFGW = (MEM + x for x in (
    0, 0x1000, 0x2000, 0x3000, 0x8000, 0x9000, 0xA000, 0xB000, 0xD000, 0xE000, 0xF000, 0x10000, 0x11000,
    0x20000, 0x20100, 0x20200, 0x20400, 0x20600, 0x20A00, 0x20E00, 0x21000, 0x22000))
GC, MC, SP = "_ZN9GameClass", "_ZN9MenuClass", "P13MtxGraphics3D"
# op: (symbol, start, end)
FNS = [(MC + "8DrawMenuE" + SP, 0x409C50, 0x409E80), (MC + "12DrawMainMenuE" + SP + "i", 0x409E80, 0x40A70C),
       (MC + "10DrawStatusE" + SP + "P13MEMBER_STATUSi", 0x40E7D0, 0x40F06C), (MC + "8DrawItemE" + SP, 0x40C080, 0x40CF48),
       (MC + "9DrawMagicE" + SP, 0x40CF48, 0x40DB44), (MC + "11DrawAbilityE" + SP, 0x40B7C4, 0x40C080),
       (GC + "14DrawLayoutDataE" + SP + "iii", 0x3E82A0, 0x3E87F8), (GC + "18DrawLayoutDataListEiiii", 0x3E8BD4, 0x3E8C44),
       (GC + "18GetLayoutDataParamEii", 0x3E8C44, 0x3E8D38), (GC + "12DrawPlayTimeE" + SP + "iiib", 0x3E89FC, 0x3E8BB4),
       (GC + "14DrawMemberInfoER13MEMBER_STATUSP10MtxAnmCtrliii", 0x3EF3F0, 0x3EF828),
       (MC + "8DrawEdgeEi", 0x40FED4, 0x40FFA4), (MC + "8DrawEdgeEiiiib", 0x4062E4, 0x406344),
       (MC + "16DrawScrollCursorE" + SP, 0x40FFA4, 0x4100D4), (MC + "12DrawItemDataEP9ITEM_DATAii", 0x410C54, 0x410CFC),
       (MC + "12DrawMenuItemEP9ITEM_DATAiiii", 0x410A58, 0x410C54), (MC + "13DrawMagicHelpE" + SP + "iii", 0x410CFC, 0x410FFC),
       (GC + "10DrawCursorEiiiib", 0x3E18D0, 0x3E1998), (GC + "15DrawValueStringEiiii", 0x3E9444, 0x3E94A8),
       (MC + "17DrawAbilityWindowE" + SP + "P13MEMBER_STATUSiiibbb", 0x4101E8, 0x410630),
       (GC + "19DrawStringMultiLineE" + SP + "PKciiii", 0x3E87F8, 0x3E8948),
       (MC + "14DrawItemDetailEP9ITEM_DATA", 0x409944, 0x409C00),
       # Milestone 111
       (MC + "7DrawJobE" + SP, 0x40A70C, 0x40B7C4), (MC + "9DrawEquipE" + SP, 0x40DB44, 0x40E7D0), (MC + "8DrawHelpE" + SP, 0x405AA0, 0x405ABC),
       (MC + "14DrawHelpColumnE" + SP, 0x405ABC, 0x405CDC), (MC + "12DrawHelpPageE" + SP, 0x405CDC, 0x405ED8),
       (MC + "13DrawNameInputE" + SP, 0x40F4AC, 0x40F640), (MC + "12DrawWorldMapE" + SP, 0x40F640, 0x40FCC0),
       (MC + "8DrawShopE" + SP, 0x407CA8, 0x407EB0), (MC + "10DrawShopBgE" + SP, 0x407EB0, 0x408324),
       (MC + "18DrawShopTopMessageE" + SP, 0x408324, 0x40833C), (MC + "16DrawShopTopMoneyE" + SP, 0x40833C, 0x408470),
       (MC + "17DrawShopTopCursorE" + SP, 0x408470, 0x408544), (MC + "13DrawShopCharaE" + SP, 0x408544, 0x408768),
       (MC + "15DrawShopItemBuyE" + SP, 0x408768, 0x408A5C), (MC + "16DrawShopItemInfoE" + SP, 0x408A5C, 0x408D5C),
       (MC + "23DrawShopItemEtcRightBuyE" + SP, 0x408D5C, 0x408F84), (MC + "17DrawShopItemCountE" + SP, 0x408F84, 0x40911C),
       (MC + "19DrawShopItemConfirmE" + SP, 0x40911C, 0x409214), (MC + "16DrawShopItemSealE" + SP, 0x409214, 0x40953C),
       (MC + "24DrawShopItemEtcRightSealE" + SP, 0x40953C, 0x409944),
       (GC + "10DrawCursorEiiii", 0x3E8FB4, 0x3E903C), (GC + "10DrawCursorEiib", 0x3E903C, 0x3E9104), (GC + "10DrawCursorEii", 0x3E9104, 0x3E918C),
       (GC + "14DrawMoveCursorEiii", 0x3E918C, 0x3E9244), (GC + "16DrawLayoutCursorE" + SP + "iii", 0x3E8064, 0x3E81B0),
       (GC + "13DrawCursorSprEiiiiib", 0x3E8DDC, 0x3E8E64), (GC + "13DrawCursorSprEiiiii", 0x3E8E64, 0x3E8ECC),
       (GC + "13DrawCursorSprEiiib", 0x3E8ECC, 0x3E8F50), (GC + "13DrawCursorSprEiii", 0x3E8F50, 0x3E8FB4),
       # Milestone 112
       (MC + "10DrawConfigE" + SP, 0x40F1D0, 0x40F4AC),
       # Milestone 113 (game/save_view.cpp)
       (GC + "13SaveSceneDrawE" + SP, 0x3DB678, 0x3DB7A0), (GC + "16DrawSaveSlotListEv", 0x3EE314, 0x3EE738),
       (GC + "16DrawSaveSlotInfoE" + SP + "i", 0x3EE738, 0x3EEB7C), (GC + "12DrawSaveSlotEib", 0x3EEB7C, 0x3EF3F0),
       (GC + "10DialogDrawE" + SP, 0x3DC084, 0x3DC248), (GC + "18DrawMemberInfoSub2ER13MEMBER_STATUSR10MtxAnmCtrlii", 0x3EFB64, 0x3EFEA0),
       (GC + "19CreateStoryTitleAllEi", 0x3ED9FC, 0x3EDBD0)]
(MENU, MAIN, STATUS, ITEM, MAGIC, ABILITY, LAYOUT, LLIST, LPARAM, PTIME, MINFO, EDGE, EDGE5, SCROLL, IDATA, MITEM, MHELP, CURSOR,
 VSTR, AWIN, MULTI, IDETAIL, JOB, EQUIP, HELP, HCOL, HPAGE, NAMEIN, WORLD, SHOP, SHOPTXT, STMSG, STMONEY, STCUR, SCHARA, SBUY, SINFO,
 SERB, SCOUNT, SCONF, SSEAL, SERS, CUR4, CURB, CUR2, MCUR, LCUR, SPR6, SPR5, SPR4, SPR3, CONFIG,
 SVSCENE, SVLIST, SVINFO, SVSLOT, DIALOG, MSUB2, TITLEALL) = range(len(FNS))
SAVEOPS = (SVSCENE, SVLIST, SVINFO, SVSLOT, DIALOG, MSUB2, TITLEALL)
PLACES = ["", "Place one", "Abc\nDef", "one\ttwo\nthree", "éé\n漢字x".encode().decode("latin-1"),
          "a long name of a place\nand its second line", "\n", "x\n\ty"]
PAGE_OF = {CONFIG: 8, JOB: 1, EQUIP: 5, HELP: 11, HCOL: 11, HPAGE: 11, NAMEIN: 15, WORLD: 16, **{o: 13 for o in range(SHOP, SERS + 1)}}
RANGES = [(a, b) for _, a, b in FNS] + [
    (0x3E8948, 0x3E89FC), (0x3E8BB4, 0x3E8BD4), (0x3DD7D4, 0x3DD804), (0x3E1850, 0x3E1898), (0x3EF828, 0x3EFB64),
    (0x40F06C, 0x40F1D0), (0x40FCC0, 0x40FED4), (0x4100D4, 0x4101E8), (0x4107F4, 0x410A58), (0x3E7B50, 0x3E7B88),
    (0x3E7F7C, 0x3E7F90), (0x3EB300, 0x3EB3F8), (0x3EB4AC, 0x3EB648)]
# __stack_chk_fail calls; the item record of an id past the table (0x3e86e4: GetItemData's NULL, whose +0x10 is read next: a
# crash, so no caller passes one).
DEAD = {0x3E87F4, 0x3E8944, 0x3E8BB0, 0x3EF824, 0x3EFB60, 0x40FED0, 0x40C07C, 0x3E1994, 0x3E9038, 0x3E9100, 0x3E9188, 0x3E9240, 0x3E81AC,
        0x3EE734, 0x3EEB78, 0x3EF3EC, 0x3DC244, 0x3EFE9C, 0x3EDBCC, 0x3EB644,
        0x3EB538,  # SplitString: the loop starts on a character that was just found
        0x3EEF28, 0x3EEF2C, 0x3EEF30, 0x3EEF40, 0x3EEF44, 0x3EEF48,  # DrawSaveSlot with g_ActivePartyCount 0 (4, 5 or 8; its lead would be NULL)
        *range(0x3E86EC, 0x3E8718, 4)}
IMG_OUT = (0x6CC, 0x6D0, 0x6D4)
LEARNT = 0x21494  # GameClass::IsLearnMagicGlobal's bits, 0x20 bytes a bag
S_IMG, S_MEM, S_LIST, S_SEL, S_ORD, S_CNT, S_MISC, S_SLOT = range(8)


def s32(v):
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v >= 1 << 31 else v


def hsh(s):
    h = 5381
    for c in s.encode("latin-1"):
        h = (h * 33 + c) & 0xFFFFFFFF
    return s32(h)


class Gen:
    """One case: pokes (space, offset, value, bytes) on a zero state, then the ops with six arguments each."""

    def __init__(self, r, t):
        self.r, self.t, self.p, self.ops = r, t, [], []

    def poke(self, sp, off, v, n=4):
        self.p.append((sp, off, s32(v), n))

    def img(self, off, *v):
        self.poke(S_IMG, off, self.r.choice(v))

    def misc(self, i, v):
        self.poke(S_MISC, i, v)

    def state(self):
        r, t = self.r, self.t
        party = r.randrange(3)
        self.misc(0, party)
        ids = r.sample(range(24), r.choice((1, 2, 4, 5, 5, 5)))
        if r.random() < 0.3:
            ids[0] = 0xB if 0xB not in ids else ids[0]
        slots = [-1] * 24
        places = list(range(5)) if r.random() < 0.7 else r.sample(range(8), 8)
        for p, i in zip(places, ids):
            slots[party * 8 + p] = i
        self.slot = r.choice([p for p in range(8) if slots[party * 8 + p] >= 0])
        for i, v in enumerate(slots):
            self.misc(10 + i, v)
        self.ids = ids
        for i in ids:
            self.member(i)
        for i in range(8):
            self.poke(S_IMG, 0x54 + 4 * i, r.randrange(24))
        for o in (0x308, 0x33C):
            for k in range(13):
                self.img(o + 4 * k, r.randrange(1000), -1, 0)
        self.img(4, 0, 1, 1, 2)
        self.img(8, 0, 1, 3, 5, 6, 9)
        self.page = r.choice((*range(17), 17, -1, 0, 2, 3, 4, 6, 1, 5, 13, 13, 16))
        self.poke(S_IMG, 0x10, self.page)
        self.img(0x18, *range(0, 20))
        self.img(0x1C, -1, r.getrandbits(32), r.getrandbits(12), 0x7FE)
        self.img(0x20, *range(10))
        self.img(0x28, 0, 1, 2, 3, r.randrange(12))
        self.img(0x2C, 0, 1, 2, 3, r.randrange(12))
        self.poke(S_IMG, 0x38, self.slot)
        self.img(0x40, 0, 1, 2, 3, 4, 5, 6, 7, 10, 12, 13, 14, 20, 21, 22, -1)
        self.img(0x2B4, 0, 1, 2)
        self.img(0x2BC, 0, 1, 2)
        self.img(0x2C4, 0, 1)
        self.img(0x2CC, 0, 1, 2)
        self.img(0x2D0, 0, 1, 2, 3)
        self.img(0x3EC, 0, 0, 1, 1, 2)
        for k in range(5):
            self.img(0x870 + 4 * k, 0, 0, 1, 5, 200)
        self.img(0x884, 0, 1, 3)
        self.img(0x888, 0, 1, 2, 3, -1)
        self.img(0xBD4, 0, 0, 40, -120)
        line = r.choice((32, 26, 35, 1, 0))
        self.poke(S_IMG, 0xBF4, line)
        self.img(0xBE4, 0, 0, line, line * 2 + 5, 17, -9)
        self.img(0xBE8, 0, 1, 3, 9, 20)
        self.img(0xBEC, 0x87, 0x8E, 0x9B)
        self.img(0xBF0, 80, 100)
        self.img(0xBF8, 0, 170, 240)
        self.poke(S_IMG, 0xC00, r.choice((0, 0x10000)))
        bag = [r.choice((0, r.choice(t.items), r.choice(t.items), r.choice(t.odd_items))) for _ in range(40)]
        for i, v in enumerate(bag):
            self.poke(S_ORD, 4 * i, v)
        for v in set(bag):
            if v:
                self.poke(S_CNT, 4 * v, r.choice((1, 5, 99)))
        n = r.choice((0, 1, 5, 14, 40))
        self.poke(S_LIST, 0, r.choice((1, 2, 3, 3)))
        self.poke(S_LIST, 4, n)
        self.poke(S_LIST, 8, r.choice((0, 1, 4, r.randrange(max(n, 1)))))
        for i in range(n):
            self.poke(S_LIST, 0x1C + 4 * i, r.choice((0, r.choice(t.magic), r.choice(t.magic), r.choice(t.fusion))))
            self.poke(S_LIST, 0xA1C + 2 * i, r.choice((0, 0x6A, 0x70, 0x92)), 2)
        for i in range(4):
            self.poke(S_LIST, 0xF1C + 4 * i, r.getrandbits(32))
        n = r.choice((0, 3, 12, 30))
        self.poke(S_SEL, 0, n)
        for i in range(30):
            self.poke(S_SEL, 4 + 4 * i, r.choice(t.passive))
        for k in range(16):
            # (an item id past the table crashes the original: the item records use the odd values and 0)
            self.misc(40 + k, r.choice((0, 1, 7, r.randrange(400), -5, r.randrange(0x280) if k & 1 or k == 0 else r.getrandbits(22))))
            self.misc(60 + k, r.randrange(2))
        self.misc(80, r.choice(ids))
        for k in range(8):
            self.misc(81 + k, r.randrange(0, 25))
        self.misc(90, r.choice((0, 3, 4, 8, 15, 16, r.randrange(1 << 20), -7)))
        self.misc(91, r.choice((0, 0, 0, 1, 2, -5, -6)))
        self.misc(92, r.randrange(500))
        self.misc(93, r.choice((0, 1, 2, 3, 8, 9, 40)))
        ms = r.choice((0, 999, r.randrange(1 << 40), -5000, 359999000 + 5000))
        self.misc(94, ms)
        self.misc(95, ms >> 32)
        self.misc(96, r.random() < 0.3)
        self.misc(97, r.randrange(1 << 24))
        self.misc(98, r.randrange(3))
        self.misc(99, r.choice((3, 3, 1)))
        for i in (100, 101):
            self.misc(i, r.randrange(2))
        self.misc(102, r.choice((0, 0, 1)))
        self.misc(103, r.choice((0, 0, 1, 2, 4)))
        self.misc(104, r.choice((5, 5, 5, 4, 8, 0)))
        for k in range(5):
            self.misc(105 + k, r.choice((0, 3, 254, 255, 120)))
        n = r.choice((0, 1, 3, 12))
        self.misc(110, n)
        self.misc(111, r.random() < 0.85)
        self.misc(112, r.choice((16, 12, 15, -3)))
        self.misc(113, r.choice((16, 13)) * 4 + r.randrange(4))
        self.misc(115, r.choice((-1, r.getrandbits(32))))
        self.misc(116, r.random() < 0.9)
        e = r.random() < 0.9
        for k in range(8):
            self.misc(120 + k, k + 1 if e and r.random() < 0.85 else 0)
        self.misc(128, r.randrange(9))
        for k in range(1, 9):
            self.misc(130 + k, r.random() < 0.7)
        for k in range(32):
            self.misc(200 + k, r.choice(t.command))
        for k in range(t.ncmd):
            self.misc(240 + k, r.randrange(2))

    def fix(self, page, sub=None, op=-1):
        """Milestone 111: the words page `page` gives its own meaning."""
        r, t = self.r, self.t
        for i in range(14):
            self.poke(S_IMG, 0x370 + 4 * i, r.randrange(t.njob))
        self.poke(S_LIST, 0xC, r.choice((0, 1, 4, 9)))
        self.img(0x24, 0, 1)
        if page in (1, 5, 13):  # (their scrolls never go below 0: the rows before the first are other words)
            self.img(0xBE4, 0, 0, 26, 44, 57)
        if page == 1:
            self.img(0x40, 0, 1, 1, 2, 2, 2, 10, 3, -1)
            self.img(0x28, *range(13))
            self.img(0x2C, 0, 1, 1, 2)
            self.img(0x3C0, 0, 5, 9, 13, 14)
            self.img(0x6C8, 0, 10, 20)
        elif page == 5:
            self.img(0x40, 1, 1, 2, 2, 2, 10, 11, 0, 3, -1, 12)
            self.img(0x2C, *range(5))
            self.img(0x2D4, 0, 1, 2)
            self.img(0x30, 0, 1, 2, 5, 30)
            self.poke(S_LIST, 0, r.choice((4, 4, 1, 5)))
        elif page == 11:
            self.img(0x890, 0, 1, 3, 5, 12)
            self.misc(535, r.choice((0, 1, 3, 5, 12, 14)))
        elif page == 15:
            for k in range(4):
                self.poke(S_IMG, 0x5B0 + 4 * k, int.from_bytes(bytes(r.randrange(65, 91) for _ in range(4)), "little"))
            self.poke(S_IMG, 0x5B0 + r.randrange(16), 0, 1)
            self.misc(533, r.randrange(3))
        elif page == 13:
            sub = r.choice((*range(10), 0, 0, 2, 6, 6, 7, -1)) if sub is None else sub
            sub = {SCONF: 3, SCOUNT: r.choice((2, 4, 7, 8)), SERB: 0, SERS: 6}.get(op, sub)
            self.poke(S_IMG, 0x40, sub)
            self.img(0x20, 0, 1, 1, 2)
            self.img(0x24, 0, 1, 2, 5, 9)
            self.img(0x28, 1, 9, 99)
            self.img(0x30, 10, 99999, -3)
            magic = r.randrange(2)
            item = r.choice(t.magic) if sub in (3, 5) else r.choice((r.choice(t.items), r.choice(t.two), r.choice(t.odd_items), -1 if sub in (0, 6) else 1))
            self.poke(S_IMG, 0x2C, item)
            self.poke(S_IMG, 0x300, r.choice((0, 1, 0x100, 0x10000, 0x10001, 0x1000001)))
            self.poke(S_IMG, 0x304, r.choice(t.items))
            for i in range(8):
                self.img(0x2DC + 4 * i, *range(6), -1)
            self.img(0x2FC, 0, 1, 5)
            self.img(0xBFC, 2, 2, 2, 1, 3, 0, -1)
            self.poke(S_LIST, 0, r.choice((4, 5, 4, 3)))
            self.misc(540, r.choice((magic, magic, 2)) if magic else 0)
            self.misc(541, r.choice((0, 3, 6, 12)))
            self.misc(542, r.randrange(300))
            for i in range(64):
                self.misc(700 + i, r.choice((r.choice(t.magic if magic else t.items), r.choice(t.magic if magic else t.odd_items), 0 if magic else 1)))  # (item 0's kind is past the icon table)
            for i in range(32):
                self.misc(570 + i, r.getrandbits(8))
            for i in self.ids:  # (worn by some)
                if r.random() < 0.5:
                    self.poke(S_MEM, i * 0x4C4 + 0x4E + 2 * r.randrange(5), item, 2)
        elif page == 16:
            def f(x):
                return s32(struct.unpack("<I", struct.pack("<f", x))[0])
            n = r.choice((0, 1, 5, 8))
            self.misc(620, r.random() < 0.95)
            self.misc(621, r.choice((384, 256, 512, 100)))
            self.misc(622, r.choice((384, 256, 512, 100)))
            for i in range(0x80):
                self.misc(1000 + 0xB0 + i, r.choice((0, 1, 7, r.getrandbits(8))))
            self.misc(530, r.getrandbits(32)), self.misc(531, r.getrandbits(32)), self.misc(532, r.getrandbits(32))
            self.misc(623, r.randrange(200)), self.misc(624, r.randrange(200))
            self.img(0xC48, 0, 1, 1, 0, 2)
            self.poke(S_IMG, 0xC4C, n)
            self.img(0xC50, 256, 64, 100, 37)
            self.img(0xC54, 256, 64, 100, 41)
            for o in (0xC58, 0xC5C):
                self.poke(S_IMG, o, f(r.choice((0., -0., -120.5, -33.3, 10.25, r.uniform(-900, 50)))))
            z = r.choice((1., 2., 3.5, r.uniform(1, 4)))
            self.poke(S_IMG, 0xC60, f(z))
            self.poke(S_IMG, 0xC64, f(r.choice((z, z, r.uniform(1, 4)))))
            rows = r.randrange(n + 1)
            self.misc(625, r.random() < 0.9)
            self.misc(626, rows)
            self.misc(627, r.choice((-1, 0, 0, 1, rows - 1, rows)))
            for i in range(8):
                self.misc(630 + i, r.randrange(max(n, 1)))
                for k, v in enumerate((r.choice((1, 1, 1, 0, 0x100)), r.choice((2, 3, 2, 3, 5)), r.randrange(50), r.randrange(256), r.randrange(256))):
                    self.misc(640 + 5 * i + k, v)

    def save(self, op):
        """Milestone 113: the save scene's words, files and pictures."""
        r = self.r
        m = {2001: r.choice((16, 16, 5)), 2002: s32(r.getrandbits(32)), 2003: r.choice((8, 8, 3)), 2010: r.choice((0, 0, 1, 1, 2, 3, 4, 5, 5)),
             2011: r.choice((0, 1, 1, 1, 2, 3, 4, 5, 5, 10, 0x14, 0x15, 0x1E, 0x32, 0x34, 0x64, 6, 0x33, 0x65)), 2012: r.randrange(16), 2013: r.randrange(15),
             2014: r.randrange(3), 2015: r.choice((0, 1, 5, 6, 7, 9)), 2016: r.choice((0, 0, 0x58, 100, 0x58 * 11, -20)), 2017: r.randrange(2),
             2018: r.randrange(1 << 16), 2019: r.choice((0, 72)), 2020: r.choice((0x108, 0x108, 0x58 * 15)), 2021: r.choice((40, 100, 640)),
             2022: r.getrandbits(15), 2030: r.randrange(3), 2031: r.randrange(2), 2032: r.randrange(2), 2033: r.randrange(2)}
        for k in range(16):
            m[2100 + k], m[2120 + k] = r.choice((2, 2, 2, 1, 0)), r.choice((0, 1, 2, 2, 3))
        full = r.random()
        for k in range(120):
            m[2200 + k] = int(r.random() < full)
        for k, v in m.items():
            self.misc(k, v)
        self.misc(104, r.choice((5, 5, 5, 4, 8)))  # (no file has fewer)
        if op == DIALOG or op == MSUB2 or op == TITLEALL:
            return
        self.misc(90, r.choice((0, 3, 4, 8, 15, 16, r.randrange(1 << 20))))
        for f in range(16):
            def w(o, v):
                self.poke(S_SLOT, f * 0x28 + o, v)
            if r.random() < 0.25:
                continue
            w(0, r.choice((1, 1, 3)))
            w(4, r.randrange(400000)), w(8, r.randrange(1 << 24)), w(0x10, r.randrange(-1, 10)), w(0x14, r.choice((0, 0, 1, 5, 15))), w(0x24, r.randrange(4))
            lead = r.choice((0, 0, 0, 1, 3))
            for j in range(8):
                if j < lead or (j > lead and r.random() < 0.3):
                    self.poke(S_SLOT, 0x480 + f * 0x2620 + j * 0x4C4 + 0x30, 0xFF, 1)
                else:
                    self.poke(S_SLOT, 0x480 + f * 0x2620 + j * 0x4C4 + 0x30, r.randrange(24), 1)
                    self.member(0x480 + f * 0x2620 + j * 0x4C4, S_SLOT)

    def member(self, i, space=None):
        r, t = self.r, self.t

        def b(o, v, n=1):
            self.poke(S_MEM if space is None else space, (i * 0x4C4 if space is None else i) + o, v, n)
        job = r.randrange(t.njob)
        b(0x34, job)
        b(0xBC, r.randrange(2))
        for k in range(t.njob):
            b(0xC4 + k, r.choice((0, 1, 5, 19, 20, 20, -1)))
            b(0xD8 + k, r.choice((0, 5, 20)))
        mx = r.choice((8, 100, 999, 7, -9))
        b(0x1F0, mx, 4)
        b(0x118, r.choice((0, 1, mx // 8, mx // 8 + 1, mx)), 4)
        b(0x120, r.choice((0, 0, 0x80, 0x7D, r.getrandbits(8))), 4)
        b(0x12C, r.choice((0, 2, 8, 4, 6)), 4)
        b(0x134, r.randrange(2), 4)
        for k in range(1, 7):
            v = r.randrange(100)
            b(0x1F0 + 4 * k, v, 4)
            b(0x1D4 + 4 * k, v + r.choice((0, 0, 3, -3)), 4)
        for k in range(5):
            b(0x4E + 2 * k, r.choice((0, r.choice(t.items), r.choice(t.two) if k < 2 else 0)), 2)
        b(0x58, r.choice((0, 0, r.randrange(32))), 4)
        n = r.choice((0, 1, 2, 3, 4))
        b(0x2F4, n, 2)
        for k in range(n):
            b(0x2F6 + 2 * k, r.choice(t.passive), 2)
        n = r.choice((0, 1, 3, 5, 6))
        b(0x302, n, 2)
        for k in range(n):
            b(0x304 + 2 * k, r.choice((0, -1, r.choice(t.passive), r.choice(t.passive))), 2)
        n = r.choice((0, 2, 5))
        b(0x412, n, 2)
        for k in range(n):
            b(0x414 + 2 * k, r.choice(t.command), 2)

    def op(self, op):
        r, t = self.r, self.t
        a = [r.choice((0, 1, 5, r.randrange(-50, 600))) for _ in range(7)]
        mem = r.choice(self.ids)
        if op == MAIN:
            a[0] = r.choice((0, 0, 7, 9))
        elif op == STATUS:
            a[:2] = [mem, r.randrange(8)]
        elif op == LAYOUT:
            a[0] = r.choice((r.randrange(-1, 64), r.randrange(64), r.randrange(t.nlay + 3)))
        elif op == LLIST:
            a[0] = r.randrange(60)
            a[1] = a[0] + r.randrange(-1, 4)
        elif op == LPARAM:
            a[:2] = [r.choice((r.randrange(t.nlay + 3), -1)), r.randrange(-1, 11)]
        elif op == PTIME:
            a[0], a[3] = r.choice((0, 59, 3600, 359999, 400000, r.randrange(360000))), r.randrange(2)
        elif op == MINFO:
            a[:2], a[4] = [mem, r.randrange(0, 25)], r.choice((0, 1, 1, 2))
        elif op in (CUR4, CURB, CUR2, MCUR, SPR6, SPR5, SPR4, SPR3):
            a[2] = r.choice((0, 1, 2, 5, 13, -7)) if op in (CURB, MCUR) else a[2]
            a[3] = r.choice((0xFF, 0x40, 1))
            a[5] = r.randrange(2)
        elif op == LCUR:
            a[0] = r.randrange(-1, 7)
        elif op in (SVINFO, SVSLOT):
            a[:2] = [r.randrange(16 if op == SVINFO else 15), r.randrange(2)]
        elif op == MSUB2:
            a[:2] = [mem, r.randrange(1, 25)]
        elif op == TITLEALL:
            a[0] = r.randrange(-1, 18)
        elif op in (EDGE5, CURSOR):
            a[4] = r.randrange(2)
            a[3] = r.choice((0xFF, 0x40, 0xC0)) if op == CURSOR else a[3]
        elif op in (IDATA, MITEM, IDETAIL):
            a[0] = r.choice((r.choice(t.items), r.choice(t.odd_items), -1 if op == MITEM else 1))
            if op == MITEM:
                a[4] = r.choice((0x11, 9, 0x21))
        elif op == MHELP:
            a[0] = r.choice((r.choice(t.magic), r.choice(t.magic), r.choice(t.fusion), 0))
        elif op in (VSTR, MULTI):
            a[3] = r.choice((9, 0xA, 0xC, 0x11, 0x12, 0x14, 0x21, 0x24))
        elif op == AWIN:
            a[0], a[3] = mem, r.randrange(-1, 8)
            a[4:7] = [r.randrange(2), r.choice((1, 1, 0)), r.randrange(2)]
        self.ops.append([op] + a)

    def data(self):
        out = [len(self.p)] + [x for p in self.p for x in p] + [len(self.ops)] + [s32(x) for o in self.ops for x in o]
        return struct.pack("<%di" % (len(out) + 1), len(out), *out)


def gen(r, t, ops=None, sets=(), misc=()):
    g = Gen(r, t)
    g.state()
    c = random.Random(r.random())  # (the Config page: its buttons there / lit, the active item, the widget; M112)
    for k in range(12):
        g.misc(800 + k, int(c.random() < 0.9)), g.misc(820 + k, 0)
    if c.random() < 0.7:
        g.misc(820 + c.randrange(12), 1)
    g.misc(840, c.choice((-1, c.randrange(423, 467), c.randrange(423, 467), c.randrange(436, 467), c.randrange(423, 435), 900)))
    g.misc(841, int(c.random() < 0.9))
    alt = int(r.random() < 0.3 if ops is None else ops[:1] in ([LAYOUT], [LLIST]) and r.random() < 0.7)
    g.misc(114, alt)
    if ops is None:
        ops = [r.choice((LAYOUT, LAYOUT, LLIST, LPARAM))] * 6 if alt else \
            [r.choice((MENU, MENU, MENU, MENU, MENU, r.randrange(CONFIG + 1)))] * r.randrange(1, 3)
    if ops and ops[0] in SAVEOPS:
        g.save(ops[0])
    page = next((v for o, v in sets if o == 0x10), PAGE_OF.get(ops[0] if ops else -1, g.page))
    g.fix(page, next((v for o, v in sets if o == 0x40), None), ops[0] if ops else -1)
    if page == 8:
        g.poke(S_IMG, 0x28, c.randrange(6))
    for o, v in sets:
        g.poke(S_IMG, o, v)
    for o, v in misc:
        g.misc(o, v)
    for o in ops:
        g.op(o)
    return g


def directed(r, t):
    """The pages in each of their sub modes, every helper, every kind of layout record."""
    out = [gen(r, t, [op] * 2) for op in range(len(FNS)) for _ in range(12)]
    for page, subs in ((0, (0, 1, 2)), (7, (0,)), (3, range(-1, 15)), (4, range(-1, 4)), (2, (-1, 0, 1, 2, 5, 20, 21, 22))):
        out += [gen(r, t, [MENU], ((0x10, page), (0x40, s))) for s in subs for _ in range(8)]
    out += [gen(r, t, [MENU], ((0x10, 6), (0x3EC, k))) for k in (0, 1, 2) for _ in range(20)]
    out += [gen(r, t, [LAYOUT] * 8) for _ in range(120)]
    out += [gen(r, t, [LPARAM] * 12) for _ in range(20)]
    out += [gen(r, t, [MENU], ((0x10, 11), (0x888, k))) for k in (0, 1, 2, 3, -1) for _ in range(2)]
    out += [gen(r, t, [CONFIG] * 2) for _ in range(150)] + [gen(r, t, [MENU], ((0x10, 8),)) for _ in range(20)]
    # Milestone 111: the new pages in each of their sub modes.
    for page, subs in ((1, (-1, 0, 1, 2, 2, 2, 3, 10)), (5, (-1, 0, 1, 2, 2, 3, 10, 11, 12)), (13, range(-1, 10))):
        out += [gen(r, t, [MENU], ((0x10, page), (0x40, s))) for s in subs for _ in range(24)]
    out += [gen(r, t, [MENU], ((0x10, p),)) for p in (11, 15, 16, 16, 16, 16) for _ in range(20)]
    out += [gen(r, t, [JOB], ((0x40, 2), (0x2C, k), (0x6C8, 20), (0xBF4, 32), (0xBE4, 32 * n))) for k in (0, 1) for n in range(16) for _ in range(3)]
    out += [gen(r, t, [o]) for o in range(JOB, SERS + 1) for _ in range(40)]
    out += [gen(r, t, [MINFO] * 6) for _ in range(60)]
    # The patched records.
    for k in range(0x277, 0x27F):
        for m in range(8):
            g = gen(r, t, [], (), ((99, 3 if m & 1 else 1), (100, m >> 1 & 1), (102, m >> 2)))
            g.ops = [[MITEM, k, 5, 8, 9, 0x11, 0, 0]]
            out.append(g)
    for k, m in ((MHELP, t.magic[-1]), (MHELP, t.fusion[1])):
        g = gen(r, t, [])
        g.ops = [[k, m, 3, 4, 0, 0, 0, 0]]
        out.append(g)
    out.append(gen(r, t, [SINFO], ((0x40, 0), (0x24, 0)), ((540, 1), (700, t.magic[-1]))))  # (an HP cost)
    for k in (1, 2):
        out.append(gen(r, t, [ABILITY], ((0x40, 1), (0x2C, 1))))
        out[-1].poke(S_SEL, 4, t.npas - k)
    # The save command's and the tents' conditions, the spells' page with the member-wide target.
    out += [gen(r, t, [MENU], ((0x10, 0), (0x40, 0), (0x1C, -1)), ((96, s), (101, e))) for s in (0, 1) for e in (0, 1)]
    out += [gen(r, t, [MITEM] * 12, ((0x1C, c),), ((99, m), (100, e), (101, e), (102, 0)))
            for c in (0, 0x400) for m in (1, 3) for e in (0, 1) for _ in range(3)]
    out += [gen(r, t, [MHELP] * 10, (), ((111, 1),)) for _ in range(10)]
    r = random.Random(113)  # Milestone 113
    for st in (0, 1, 2, 3, 4, 5, 10, 0x14, 0x15, 0x1E, 0x32, 0x34, 0x64, 7, 0x65):
        for mode in range(6):
            out.append(gen(r, t, [SVSCENE], (), ()))
            out[-1].misc(2011, st), out[-1].misc(2010, mode)
    for st in (1, 5):  # a layout.dat without the page's records
        for k in range(8):
            out.append(gen(r, t, [SVSLOT] * 2, (), ((114, 1), (2011, st), (2012, k), (2013, k), (2016, 0))))
            for o in out[-1].ops:
                o[1] = k
    out += [gen(r, t, [SVSLOT] * 3) for _ in range(150)] + [gen(r, t, [SVINFO] * 2) for _ in range(60)] + [gen(r, t, [SVLIST]) for _ in range(40)]
    out += [gen(r, t, [DIALOG] * 2, (), ((111, 1),)) for _ in range(40)] + [gen(r, t, [MSUB2] * 3) for _ in range(40)] + [gen(r, t, [TITLEALL] * 6) for _ in range(60)]
    return out


class Tables:
    pass


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    canary = next((a for a in sys.argv if a.startswith("--canary")), "")
    so, pack, binp = args[:3]
    n = int(args[3]) if len(args) > 3 else 2000
    rng = random.Random(int(args[4]) if len(args) > 4 else 110)
    e = emu_core.Emu(so)
    uc, sy = e.uc, e.syms
    e.boot(pack)
    uc.mem_map(MEM, 0x40000)
    t = Tables()
    # The texts: every record's name / description and every message becomes a unique string.
    made = {}

    def s(text):
        if text not in made:
            made[text] = e.alloc(len(text) + 1, text.encode("latin-1") + b"\0")
        return made[text]

    def table(ptr, size, count, tag):
        for i in range(count):
            e.w64(ptr + size * i, s("%s%dn" % (tag, i)))
            e.w64(ptr + size * i + 8, s("%s%dd" % (tag, i)))
    items, magic, jobs, command, passive = (G + 0x25380, e.r64(G + 0x343C0), e.r64(G + 0x4DDD0), e.r64(G + 0x343E8), e.r64(G + 0x34410))
    boot = obb.Obb(pack).read("boot_data.dat")
    layout = bytes(obb.Obb(pack).read("layout.dat"))
    with tempfile.TemporaryDirectory() as td:
        f = [os.path.join(td, x) for x in ("boot", "layout", "in", "out", "alt")]
        open(f[0], "wb").write(boot)
        open(f[1], "wb").write(layout)
        p = subprocess.run([binp, "--counts", f[0]], capture_output=True, text=True)
        nmag, njob, ncmd, npas, nfus = map(int, p.stdout.split())
        table(items, 0x60, 0x280, "I")
        table(magic, 0x58, nmag, "G")
        table(command, 0x30, ncmd, "C")
        table(passive, 0x30, npas, "P")
        for j in range(njob):
            e.w64(jobs + 0x98 * j, s("J%dn" % j))
            e.w64(jobs + 0x98 * j + 8, s("J%dd" % j))
        fus = e.r64(G + 0x4DDF8)
        rec = lambda i: bytes(uc.mem_read(items + 0x60 * i, 0x60))  # noqa: E731
        # Records the shipped tables have no example of (the same bytes on both sides): (table, id, offset, value).
        patch = [(0, 0x27E, 0x10, 1), (0, 0x27E, 0x20, 2), (0, 0x27D, 0x20, 1), (0, 0x27D, 0x18, 14), (0, 0x27C, 0x20, 3), (0, 0x27C, 0x18, 14),
                 (0, 0x27B, 0x20, 9), (0, 0x27A, 0x20, 1), (0, 0x27A, 0x18, 13), (0, 0x279, 0x20, 3), (0, 0x279, 0x18, 5), (0, 0x278, 0x20, 1),
                 (0, 0x278, 0x18, 0), (0, 0x277, 0x20, 0), (1, nmag - 1, 0x18, 2), (1, nmag - 1, 0x19, 7),
                 (2, npas - 1, 0x10, 10), (2, npas - 1, 0x24, 0), (2, npas - 2, 0x10, 3), (2, npas - 2, 0x24, 0), (3, 1, 4, 3), (3, 1, 8, 3),
                 (4, 3, 0x54, 3), (4, 3, 0x68, 1), (4, 3, 0x69, 0), (4, 3, 0x55, 3), (4, 3, 0x6A, 2), (4, 3, 0x56, 4), (4, 3, 0x57, 0), (4, 3, 0x58, 2)]
        tabs = (items, magic, passive, fus, jobs)
        for k, i, o, v in patch:
            uc.mem_write(tabs[k] + (0x60, 0x58, 0x30, 12, 0x98)[k] * i + o, bytes([v]))
        recs = [rec(i) for i in range(0x280)]
        t.items = [i for i in range(1, 0x280) if recs[i][0x10]] or [1]
        t.odd_items = [i for i in range(1, 0x280) if recs[i][0x20] & 0xB or recs[i][0x18] in (13, 14) or recs[i][0x10] in (0xF, 0x18, 0x19)]
        t.two = [i for i in range(1, 0x280) if recs[i][0x26] & 3]
        t.magic = list(range(1, nmag))
        t.fusion = [e.r16s(fus + 12 * i) for i in range(nfus)]
        t.command = list(range(1, ncmd))
        t.passive = [i for i in range(1, npas) if e.r8(passive + 0x30 * i + 0x10)]
        t.npas, t.njob, t.ncmd = npas, min(njob, 20), min(ncmd, 256)
        t.nlay = struct.unpack(">h", layout[:2])[0]
        ar, alt = random.Random(5), bytearray(struct.pack(">h", 64))
        top = {1: 400, 2: 12, 4: 16, 5: 36, 6: 8, 7: 16, 8: 16, 9: 5, 10: 16, 11: 16, 12: 26, 13: 4}
        for i in range(64):
            k = i % 15
            alt += struct.pack(">BhhhBBhhB", k, ar.randrange(top.get(k, 5)) | (k == 11), ar.randrange(-20, 640), ar.randrange(-20, 400), ar.randrange(256),
                               ar.randrange(256), ar.randrange(-5, 600), ar.randrange(-9, 300), ar.randrange(256))
        open(f[4], "wb").write(alt)
        lay = e.r64(G + 0x4DE60) or e.alloc(len(layout), layout)
        assert bytes(uc.mem_read(lay, len(layout))) == layout
        uc.mem_write(ALT, bytes(alt))
        cases = directed(random.Random(110110), t) + [gen(rng, t) for _ in range(n)]
        r113 = random.Random(113113)
        cases += [gen(r113, t, [r113.choice((SVSCENE, SVSLOT, SVINFO, DIALOG, TITLEALL, MSUB2))]) for _ in range(n // 8)]
        with open(f[2], "wb") as fh:
            fh.write(struct.pack("<i", len(patch)) + b"".join(struct.pack("<4i", *x) for x in patch))
            fh.write(struct.pack("<i", len(cases)))
            for c in cases:
                fh.write(c.data())
        p = subprocess.run([binp] + ([canary] if canary else []) + f, capture_output=True, text=True)
        if p.returncode:
            print("emu_view: view_cases failed (%d): %s" % (p.returncode, p.stderr.strip()[-400:]))
            return 1
        port = open(f[3], "rb").read()
    low, cov, log, cs = [], set(), [], {}
    uc.hook_add(UC_HOOK_MEM_READ, lambda u, k, a, z, v, d: low.append((a, u.reg_read(UC_ARM64_REG_PC))), begin=0, end=0xFFF)
    for lo, hi in RANGES:
        uc.hook_add(UC_HOOK_CODE, lambda u, a, z, d: cov.add(a), begin=lo, end=hi - 4)

    def chk(ok, what):
        if not ok:
            log.extend((-99, what))

    def sarg(i):
        return s32(e.arg(i))

    def stack(o):
        return e.r32(uc.reg_read(UC_ARM64_REG_SP) + o)

    def flt(i):
        v = struct.unpack("<f", struct.pack("<I", uc.reg_read(UC_ARM64_REG_S0 + i) & 0xFFFFFFFF))[0]
        chk(v == int(v), 1)
        return int(v)

    def mf(a):
        return struct.unpack("<f", uc.mem_read(a, 4))[0]

    hook0, opt0 = e.hook, e.hook_opt

    def wrap_only(fn):  # (DrawShopBg on its own: only the colours and texts are compared; its windows are not ported)
        def f(m):
            at = len(log)
            v = fn(m)
            if cs["op"] == SHOPTXT and len(log) > at and log[at] not in (1, 3, -99):
                del log[at:]
            return v
        return f
    e.hook = lambda a, f: hook0(a, wrap_only(f))
    e.hook_opt = lambda a, f: opt0(a, wrap_only(f))
    cs["op"], cs["world"] = -1, False

    def op(name, code, idx, first=()):
        e.hook(sy[name], lambda m: log.extend([code, *first] + [sarg(i) for i in idx]) or 0)

    def anm(p):
        if p >= G and p < G + 0x80000:  # the save list's places
            return 100 + (p - G - 0x74F08) // 0xF0
        chk((p - ANM) % 0x100 == 0, 2)
        return (p - ANM) // 0x100
    for nm in ("8SetColorEi", "8setColorEi"):
        op(GC + nm, 1, (1,))
    e.hook(sy["_ZN7MtxFont7SetSizeEib"], lambda m: chk(m.arg(0) == FONT and not m.arg(2) & 1, 3) or log.extend((2, sarg(1))) or 0)
    e.hook(sy[GC + "10drawStringEPKcii"], lambda m: log.extend((3, hsh(e.cstr(m.arg(1))), sarg(2), sarg(3))) or 0)
    e.hook(sy["_ZN13MtxGraphics3D10DrawStringEPKciii"],
           lambda m: log.extend((4, hsh(e.cstr(m.arg(1))), sarg(2), sarg(3), sarg(4))) or 0)

    def image(m):
        if cs["world"]:
            v = [flt(i) for i in range(8)]
            chk(v == [0, 0, e.r32(WTEX + 0x38), e.r32(WTEX + 0x3C)] + [0, 0, v[2], v[3]] and m.arg(0) == GFX and m.arg(1) == WTEX and sarg(2) == 0
                and sarg(3) == 0xFF and face["b"][4:] == [0, struct.unpack("<i", struct.pack("<f", 1.))[0]], 13)
            log.extend([27] + face["b"][:4] + v[2:4])
            return 0
        v = [flt(i) for i in range(8)]
        chk(v[6:] == v[2:4] and sarg(2) == 0 and sarg(3) == 0xFF and m.arg(0) == GFX, 4)
        log.extend([5, (m.arg(1) - TEX) // 16] + v[:6])
        return 0
    e.hook(sy["_ZN13MtxGraphics3D9DrawImageER10MtxTextureffffffffii"], image)
    e.hook(sy["_ZN17MtxTextureManager3GetEi"], lambda m: TEX + 16 * sarg(1))
    op(GC + "10DrawWindowE" + SP + "iiiii", 6, range(2, 7))

    def border(m):
        log.extend([7] + [sarg(i) for i in range(2, 8)] + [stack(0), stack(8) & 1])
        return 0
    e.hook(sy[GC + "16DrawBorderWindowE" + SP + "iiiiiiib"], border)
    e.hook(sy[GC + "15DrawWindowFrameE" + SP + "iiiiiii"], lambda m: log.extend([8] + [sarg(i) for i in range(2, 8)] + [stack(0)]) or 0)
    e.hook(sy[GC + "8DrawIconE" + SP + "iffiiii"],
           lambda m: log.extend(([25, sarg(2), bits(0), bits(1)] if cs["world"] else [9, sarg(2), flt(0), flt(1)]) + [sarg(i) for i in range(3, 7)]) or 0)

    def cell(m):
        x, y, z = (mf(m.arg(4) + 4 * k) for k in range(3))
        chk(z == 0 and x == int(x) and y == int(y) and m.arg(2) == CELLS + 0x40 and m.arg(0) == CELLS + 0x80, 5)
        log.extend([10, sarg(3), int(x), int(y), sarg(5), sarg(6), sarg(7)])
        return 0
    e.hook(sy["_ZN10MtxAnmData10DrawUVDataER13MtxGraphics3DPP10MtxTextureiR7vector3iii"], cell)
    e.hook(sy["_ZN10MtxAnmCtrl4DrawER13MtxGraphics3D"],
           lambda m: log.extend([11, anm(m.arg(0)), int(mf(m.arg(0) + 0x48)), int(mf(m.arg(0) + 0x4C))]) or 0)
    e.hook(sy["_ZN10MtxAnmCtrl10SetAnimeIDEi"], lambda m: log.extend((12, anm(m.arg(0)), sarg(1))) or 0)
    e.hook_opt(sy[GC + "16DrawLayoutCursorE" + SP + "iii"], lambda m: None if cs["op"] == LCUR else log.extend([13] + [sarg(i) for i in (2, 3, 4)]) or 0)
    op(GC + "8FillRectEiiii", 14, (1, 2, 3, 4))
    e.hook(sy["_ZN13MtxGraphics3D8FillRectEiiii"], lambda m: log.extend([15, e.r32(GFX + 0x4AC)] + [sarg(i) for i in range(1, 5)]) or 0)
    op("_ZN13MtxGraphics3D10SetScissorEiiii", 16, (1, 2, 3, 4))
    op("_ZN13MtxGraphics3D12ResetScissorEv", 17, ())
    op(GC + "10DrawMenuBGE" + SP, 18, ())
    op(MC + "10DrawWidgetE" + SP, 19, ())
    e.hook(sy["_ZN10MenuWidget4DrawER13MtxGraphics3D"],
           lambda m: log.extend([28, (m.arg(0) - WMAPW) // 16] if WMAPW <= m.arg(0) < WMAPW + 32 else [20]) or 0)

    def get_item(m):
        if m.arg(0) == CFGW:  # the Config page's buttons
            k = sarg(1) - 0x1A7
            chk(0 <= k < 12, 6)
            return CFGW + 0x100 * (k + 1) if cs["misc"][800 + k] else 0
        return chk(sarg(1) == 0 and m.arg(0) == WIDGET, 6) or cs["item"]
    e.hook(sy["_ZN10MenuWidget7GetItemEi"], get_item)
    face = {}
    op_none = lambda m: 0  # noqa: E731
    e.hook(sy["_ZN13MtxGraphics3D10PushMatrixEv"], op_none)
    e.hook(sy["_ZN13MtxGraphics3D9PopMatrixEv"], op_none)
    e.hook(sy["_ZN13MtxGraphics3D9TranslateEfff"], lambda m: face.update(b=[bits(0), bits(1)]) or (cs["world"] or face.update(x=flt(0), y=flt(1))) and None or chk(flt(2) == 0, 7) or 0)
    e.hook(sy["_ZN13MtxGraphics3D5ScaleEffff"], lambda m: face.update(b=face["b"] + [bits(i) for i in range(4)]) or (
        cs["world"] or face.update(s=[flt(i) for i in range(4)])) and 0 or 0)

    def facedraw(m):
        a = m.arg(0) - 0xA0
        chk(face["s"] == [int(mf(a + o)) for o in (0x68, 0x6C, 0x70)] + [1] and m.arg(2) == e.r64(a + 0x28) and sarg(4) == 0
            and sarg(6) == 0 and [mf(m.arg(5) + 4 * k) for k in range(3)] == [0, 0, 0], 8)
        log.extend([21, anm(a), face["x"], face["y"], sarg(3), sarg(7)])
        return 0
    e.hook(sy["_ZN10MtxAnmData4DrawER13MtxGraphics3DPP10MtxTextureiiR7vector3ii"], facedraw)
    e.hook_opt(sy[MC + "10DrawShopBgE" + SP], lambda m: None if cs["op"] == SHOPTXT else log.append(24) or 0)
    e.hook(sy["_ZN10FieldClass14GetMessageDataEi"], lambda m: s("Y%d" % sarg(1)))

    def help_title(m):
        k = sarg(1)
        return s("H%d" % k) if k & 7 != 5 else 0
    e.hook(sy[GC + "20GetHelpMessageColumnEi"], help_title)
    e.hook(sy[GC + "18GetHelpMessageLineEiii"], lambda m: s("L%d:%d:%d" % (sarg(1), sarg(2), sarg(3))) if sarg(3) & 7 != 3 else 0)

    def sprite(m):
        chk(m.arg(0) == G + 0x11180, 10)
        log.extend([29] + [sarg(i) for i in range(1, 8)] + [stack(0), stack(8), stack(16)])
        return 0
    e.hook(sy["_ZN11SpriteClass8ImgUVSetEiiiiiiiiii"], sprite)

    def bits(i):
        return s32(uc.reg_read(UC_ARM64_REG_S0 + i) & 0xFFFFFFFF)

    def get_texture(m):
        cs["world"] = True
        chk(sarg(0) == 11, 11)
        return WTEX if cs["misc"].get(620) else 0
    e.hook(sy["_Z10GetTexturei"], get_texture)
    e.hook(sy[GC + "13DrawIconAnimeE" + SP + "iiffiiii"],
           lambda m: log.extend([26, sarg(2), sarg(3), bits(0), bits(1)] + [sarg(i) for i in range(4, 8)]) or 0)

    def chara(m):
        k = sarg(1)
        e.w32(WCHARA + 0xC, k * 7 % 50), e.w32(WCHARA + 0x10, k * 3 % 40), e.w32(WCHARA, k)
        return WCHARA if cs["misc"][530] >> (k & 31) & 1 else 0
    e.hook(sy["_ZN10FieldClass17GetCharaOfEventIDEi"], chara)
    e.hook(sy["_ZN10FieldClass11IsCharaShowEPi"], lambda m: cs["misc"][531] >> (e.r32(m.arg(1)) & 31) & 1)
    e.hook(sy["_ZN10FieldClass13IsFlagEnabledEii"], lambda m: chk(sarg(1) == 0, 12) or cs["misc"][532] >> (sarg(2) & 31) & 1)
    op(MC + "16DrawMenuItemCtrlE" + SP + "i", 23, (2,))
    # The texts and their sizes.
    e.hook(sy[GC + "16GetSystemMessageEi"], lambda m: s("S%d:%d" % (sarg(1), e.r32(G + 0x4DF80))))
    e.hook(sy[GC + "10GetMapNameEi"], lambda m: s("M%d" % sarg(1)))

    def who(p):
        q = p - G - 0x4E584
        return -1 if not p else 1000 + q // 0x2620 * 8 + q % 0x2620 // 0x4C4 if q >= 0 else (p - G - 0x1A180) // 0x4C4

    def member_text(m):
        p = e.r64(G + 0x4E040)
        return s("U%d:%d:%d" % (sarg(1), who(p), e.r32(G + 0x4DF80)))
    e.hook(sy[GC + "19GetUserMemberStringEi"], member_text)
    e.hook(sy[GC + "22StrParseMessageOneLineEPKc"], lambda m: s("P(" + e.cstr(m.arg(1)) + ")"))
    e.hook(sy[GC + "8_sprintfEPKcz"], lambda m: s(e.format_c(e.cstr(m.arg(1)), [m.arg(i) for i in range(2, 8)])))
    e.hook(sy[GC + "11stringWidthEPKc"], lambda m: (lambda x: 7 * len(x) + (hsh(x) & 3))(e.cstr(m.arg(1))))
    e.hook(sy["_ZN13MtxGraphics3D14GetStringWidthEPKc"], lambda m: 30 * len(e.cstr(m.arg(1))) + (hsh(e.cstr(m.arg(1))) & 63))
    e.hook(sy["_ZN13MtxGraphics3D15GetStringWidthREPKci"], lambda m: min(sarg(2), 5 * len(e.cstr(m.arg(1)))))
    e.hook(sy["_ZN13MtxGraphics3D11GetFontSizeEv"], lambda m: cs["misc"][112] & 0xFFFFFFFF)

    def wrap(m):  # MtxFont::GetStringSizeR(text, int &w, int &h, int wrap, int *count, char **lines)
        x = e.cstr(m.arg(1))
        k = (hsh(x) & 0xFF) % 4
        e.w32(m.arg(2), 5 * len(x))
        e.w32(m.arg(3), 18 * k + 1)
        e.w32(m.arg(5), k)
        lines = uc.reg_read(emu_core.ARGS[6])
        if lines:
            for i in range(k):
                e.w64(lines + 8 * i, s("%s/%d/%d" % (x, i, sarg(4))))
        return 0
    e.hook(sy["_ZN7MtxFont14GetStringSizeREPKcRiS2_iPiPS1_"], wrap)
    e.hook(sy["_Z7_MALLOCi"], lambda m: e.alloc(max(sarg(0), 1)))

    def strcat(m):
        a = m.arg(0) + len(e.cstr(m.arg(0)))
        uc.mem_write(a, e.cstr(m.arg(1)).encode("latin-1") + b"\0")
        return m.arg(0)
    e.hooks["__strcat_chk"] = strcat
    e.hook(sy["_Z11_STRDUP_TMPPKc"], lambda m: s(e.cstr(m.arg(0))))
    e.hook(sy["_ZN10FieldClass13IsSaveEnabledEv"], lambda m: log.append(76) or cs["misc"][101])
    e.hook(sy["_ZN10FieldClass17IsTeleportEnabledEv"], lambda m: cs["misc"][100])
    for i in range(0x280):
        e.w64(MSGP + 8 * i, s("R%d" % i))
    e.w64(G + 0x4DE00, MSGP)
    e.w64(G + 0x172F8, GFX)
    uc.mem_write(GFX, bytes(0x1000))
    e.w64(G + 0x4DE50, CELLS)
    e.w64(CELLS + 0x28, CELLS + 0x40)
    e.w64(G + 0x4DE58, CELLS + 0x80)
    for i in range(25):
        a = ANM + 0x100 * i
        uc.mem_write(a + 0x68, struct.pack("<3f", i + 1, i + 2, i + 3))
        e.w64(a + 0x28, CELLS + 0x200 + i)
    e.w64(G + 0x34440, CMDS)
    e.w64(G + 0x34438, FLAGS)
    extra, nosus, active = (e.r64(x) for x in (0x45CA80, 0x45CAE8, 0x45CA60))
    order, count = e.r64(G + 0x25340), e.r64(G + 0x25338)
    base = {S_IMG: M, S_MEM: G + 0x1A180, S_LIST: G + 0x17650, S_SEL: G + 0x21528, S_ORD: order, S_CNT: count}
    sizes = {S_IMG: 0xC70, S_MEM: 24 * 0x4C4, S_LIST: 0x185BC - 0x17650, S_SEL: 0x204, S_ORD: 0xA00, S_CNT: 0xA00}
    # Milestone 113: the save scene.
    base[S_SLOT] = G + 0x4E104
    op(GC + "8fillRectEiiii", 14, (1, 2, 3, 4))
    e.hook(sy["_ZN13MtxGraphics3D8FillRectEiiiiiiii"], lambda m: chk(m.arg(0) == GFX, 14) or log.extend([30] + [sarg(i) for i in range(1, 8)] + [stack(0)]) or 0)

    def read_images(m):
        f = sarg(1)
        log.extend([90, f, sarg(2) & 1, sarg(3) & 1, sarg(4) & 1])
        if not cs["misc"][2022] >> f & 1:
            return 0
        for k in range(8):
            e.w32(G + 0x74F08 + 0xF0 * (f % 15 * 8 + k) + 0xB0, 1)
        return 1
    e.hook(sy[GC + "22ReadSaveSceneSlotImageEibbb"], read_images)

    def strcmp(m):
        x, y = e.cstr(m.arg(0)), e.cstr(m.arg(1))
        return 0 if x == y else 1 if x > y else 0xFFFFFFFF
    e.hooks["strcmp"] = strcmp
    e.hooks["__strlen_chk"] = lambda m: len(e.cstr(m.arg(0)))
    uc.mem_map(MEM + 0x100000, 0x10000)
    ST, NUL = MEM + 0x100000, s("")
    for k, (p, q) in enumerate(((0x19FF0, 0), (0x19FF8, 0), (0x1A000, 1), (0x1A020, 2))):
        e.w64(G + p, ST + 0x100 * k)
        for i in range(16):
            if q:
                e.w64(ST + 0x100 * k + 8 * i, s("K%d" % i) if q == 1 else s(PLACES[i & 7]))
    made0, heap0, pos, bad = dict(made), e.heap, 0, 0
    for ci, c in enumerate(cases):
        if e.heap > heap0 + 0x400000:
            e.heap = heap0
            made.clear()
            made.update(made0)
        log.clear()
        for k, z in sizes.items():
            uc.mem_write(base[k], bytes(z))
        for i in range(24):
            uc.mem_write(G + 0x1A180 + 0x4C4 * i, b"N%d\0" % i)
            uc.mem_write(G + 0x1A180 + 0x4C4 * i + 0x30, bytes([i]))
            e.w64(M + 0x748 + 8 * i, ANM + 0x100 * (i + 1))
        if any(o[0] in SAVEOPS for o in c.ops):
            uc.mem_write(G + 0x4E104, bytes(0x480 + 16 * 0x2620))
        ms = cs["misc"] = {}
        for sp, off, v, z in c.p:
            if sp == S_MISC:
                ms[off] = v
            else:
                uc.mem_write(base[sp] + off, struct.pack("<i", v)[:z])
        e.w32(G + 0x21424, ms[0])
        uc.mem_write(G + 0x21428, struct.pack("<24i", *[ms[10 + i] for i in range(24)]))
        for k in range(16):
            e.w32(G + 0x4DF80 + 4 * k, ms[40 + k])
            e.w64(G + 0x4DFC0 + 8 * k, s("c%d" % k) if ms[60 + k] else 0)
        e.w64(G + 0x4E040, G + 0x1A180 + 0x4C4 * ms[80])
        for k in range(8):
            e.w64(G + 0x4E048 + 8 * k, ANM + 0x100 * ms[81 + k] if ms[81 + k] else 0)
        for a, i in ((G + 0x17540, 90), (extra, 91), (G + 0x35684, 92), (G + 0xC, 93), (G + 0x1A130, 94), (G + 0x1A134, 95),
                     (G + 0x21488 + 4 * ms[98], 97), (G + 0x21730, 98), (G + 0x175F8, 99), (G + 0x4DEB0, 103), (active, 104),
                     (G + 0x34430, 110), (G + 0x21524, 115)):
            e.w32(a, ms[i])
        uc.mem_write(nosus, bytes([ms[96] & 1]))
        uc.mem_write(G + 0x42D01, bytes([ms[102] & 1]))
        uc.mem_write(G + 0x4DEB4, struct.pack("<5i", *[ms[105 + k] for k in range(5)]))
        e.w64(GFX + 0x4B0, FONT if ms[111] else 0)
        uc.mem_write(FONT + 0x10, struct.pack("<f", ms[113] / 4))
        e.w64(G + 0x4DE60, ALT if ms[114] else lay)
        e.w64(M + 0xC18, WIDGET if ms[116] else 0)
        cs["item"] = WITEM if any(ms[120 + k] for k in range(8)) else 0
        e.w64(WITEM + 0xB0, WTAB)
        for k in range(8):
            e.w64(WTAB + 8 * k, WENT + 0x100 * ms[120 + k] if ms[120 + k] else 0)
        e.w64(WITEM + 0xE0, WENT + 0x100 * ms[128] if ms[128] else 0)
        for k in range(1, 9):
            uc.mem_write(WENT + 0x100 * k + 0x14, bytes([ms[130 + k] & 1]))
            uc.mem_write(WENT + 0x100 * k + 0xB8, b"\0\0")
        uc.mem_write(CMDS, struct.pack("<32i", *[ms[200 + k] for k in range(32)]))
        uc.mem_write(FLAGS, bytes(ms.get(240 + k, 0) & 1 for k in range(256)))
        e.w64(M + 0xC28, WMAPW), e.w64(M + 0xC30, WMAPW + 16), e.w64(M + 0xC38, WLIST if ms.get(625) else 0)
        e.w64(M + 0xC40, WPLACES), e.w64(WLIST + 0xC8, WROWS), e.w64(G + 0x44C90, WCONST), e.w64(G + 0x3EB38, WPLAYER)
        e.w32(WLIST + 0xC0, ms.get(626, 0)), e.w32(WLIST + 0xF8, ms.get(627, 0))
        e.w32(WTEX + 0x38, ms.get(621, 1)), e.w32(WTEX + 0x3C, ms.get(622, 1))
        e.w32(WPLAYER + 0xC, ms.get(623, 0)), e.w32(WPLAYER + 0x10, ms.get(624, 0))
        uc.mem_write(WCONST, bytes(ms.get(1000 + k, 0) & 0xFF for k in range(0x200)))
        for k in range(8):
            e.w32(WROWS + 0x18 * k + 0x10, ms.get(630 + k, 0))
            uc.mem_write(WPLACES + 32 * k, struct.pack("<5i", *[ms.get(640 + 5 * k + j, 0) for j in range(5)]))
        e.w64(M + 0xC20, CFGW if ms[841] else 0)
        e.w64(CFGW + 8, CFGW + 0x1000 if ms[840] >= 0 else 0), e.w32(CFGW + 0x1008, ms[840])
        for k in range(12):
            e.w32(CFGW + 0x100 * (k + 1) + 8, 0x1A7 + k)
            uc.mem_write(CFGW + 0x100 * (k + 1) + 0xB4, bytes([ms[820 + k]]))
        e.w64(M + 0x5E8, s("Q") if ms.get(533) else 0)
        e.w32(G + 0x4DE34, ms.get(535, -1))
        uc.mem_write(G + 0x19EC4, struct.pack("<3i", *[ms.get(540 + k, 0) for k in range(3)]))
        uc.mem_write(G + 0x19ED8, struct.pack("<64i", *[ms.get(700 + k, 0) for k in range(64)]))
        uc.mem_write(G + LEARNT + 0x20 * ms[98], bytes(ms.get(570 + k, 0) for k in range(32)))
        if 2010 in ms:
            for i, x in ((2001, 0x19FDC), (2002, 0x1A0EC), (2003, 0x1A030), (2010, 0x4E0D0), (2011, 0x4E0EC), (2012, 0x4E0F0), (2013, 0x4E0F4), (2014, 0x4E0E0),
                         (2015, 0x4E0E4), (2016, 0x35044), (2018, 0x17568), (2019, 0x35050), (2020, 0x35058), (2021, 0x17584), (2030, 0x4DEF4)):
                e.w32(G + x, ms[i])
            e.w64(G + 0x7BF90, WIDGET if ms[2017] else 0), e.w64(G + 0x4DEE8, WIDGET if ms[2032] else 0)
            uc.mem_write(G + 0x4DF14, bytes([ms[2031]]))
            e.w64(G + 0x4DF00, s("dt") if ms[2033] else 0), e.w64(G + 0x4DF08, s("dialog text"))
            for k in range(16):
                x, y = ms[2100 + k], ms[2120 + k]
                e.w64(ST + 8 * k, 0 if not x else NUL if x == 1 else s("T%d" % k))
                e.w64(ST + 0x100 + 8 * k, 0 if not y else NUL if y == 1 else s("%s%d" % ("B" if y == 2 else "T", k)))
            for k in range(120):
                uc.mem_write(G + 0x74F08 + 0xF0 * k, bytes(0xF0))
                e.w32(G + 0x74F08 + 0xF0 * k + 0xB0, ms[2200 + k])
        for o, *a in c.ops:
            log.extend((-1, o))
            cs["op"], cs["world"] = o, False
            if os.environ.get("EMU_DBG") == "2":
                print("case", ci, o, a, "page", e.r32(M + 0x10), "sub", e.r32(M + 0x40), "2c", e.r32(M + 0x2C), flush=True)
            name, rec_ = FNS[o][0], G + 0x1A180 + 0x4C4 * (a[0] % 24)
            it = items + 0x60 * a[0] if a[0] >= 0 else 0
            ret = 0
            if o in (MENU, ITEM, MAGIC, ABILITY, SCROLL, CONFIG) or JOB <= o <= SERS:
                e.call(name, M, GFX)
            elif o == MAIN:
                e.call(name, M, GFX, a[0])
            elif o == STATUS:
                e.call(name, M, GFX, rec_, a[1])
            elif o in (SVSCENE, DIALOG):
                e.call(name, G, GFX)
            elif o == SVLIST:
                e.call(name, G)
            elif o == SVINFO:
                e.call(name, G, GFX, a[0] & 15)
            elif o == SVSLOT:
                ret = e.call(name, G, a[0] % 15, a[1] & 1) & 1
            elif o == MSUB2:
                e.call(name, G, rec_, ANM + 0x100 * a[1], a[2], a[3])
            elif o == TITLEALL:
                ret = hsh(e.cstr(e.call(name, G, a[0])))
            elif o == LAYOUT:
                e.call(name, G, GFX, *a[:3])
            elif o == LLIST:
                e.call(name, G, *a[:4])
            elif o == LPARAM:
                ret = s32(e.call(name, G, *a[:2]))
            elif o == PTIME:
                e.call(name, G, GFX, *a[:4])
            elif o == MINFO:
                e.call(name, G, rec_, ANM + 0x100 * a[1] if a[1] else 0, *a[2:5])
            elif o == EDGE:
                e.call(name, M, 0x8E + a[0] % 8)
            elif o == EDGE5:
                e.call(name, M, *a[:5])
            elif o == IDATA:
                e.call(name, M, it, a[1], a[2])
            elif o == MITEM:
                e.call(name, M, it, a[1], a[2], a[3], a[4])
            elif o == IDETAIL:
                e.call(name, M, it)
            elif o == MHELP:
                e.call(name, M, GFX, *a[:3])
            elif o in (CUR4, SPR4):
                e.call(name, G, *a[:4]) if o == CUR4 else e.call(name, G, *a[:3], a[5])
            elif o in (CURB, MCUR, SPR3):
                e.call(name, G, *a[:3])
            elif o == CUR2:
                e.call(name, G, *a[:2])
            elif o == LCUR:
                e.call(name, G, GFX, *a[:3])
            elif o in (SPR6, SPR5):
                e.call(name, G, *a[:6 if o == SPR6 else 5])
            elif o == CURSOR:
                e.call(name, G, *a[:5])
            elif o == VSTR:
                e.call(name, G, *a[:4])
            elif o == MULTI:
                e.call(name, G, GFX, s("c%d" % a[0]), a[1], a[2], a[3], a[4])
            elif o == AWIN:  # (its last bool is on the stack)
                e.w64(emu_core.STACK - 0x1000, a[6])
                ret = s32(e.call(name, M, GFX, rec_, a[1], a[2], a[3], a[4], a[5]))
            log.append(ret)
            p = e.r64(G + 0x4E040)
            q = e.r64(G + 0x4E048)
            log.extend([-2, e.r32(G + 0x4DF80), who(p), anm(q) if q else 0] + [e.r32(M + x) for x in IMG_OUT])
            for k in range(1, 9):
                log.extend((e.r8(WENT + 0x100 * k + 0xB8), e.r8(WENT + 0x100 * k + 0xB9)))
            log.extend(e.r8(CFGW + 0x100 * (k + 1) + 0xB4) for k in range(12))
        m = struct.unpack_from("<i", port, pos)[0]
        got = list(struct.unpack_from("<%di" % m, port, pos + 4))
        pos += 4 + 4 * m
        if got != log:
            bad += 1
            if bad <= 8:
                d = next((i for i, (x, y) in enumerate(zip(log, got)) if x != y), min(len(log), len(got)))
                print("MISMATCH case %d ops %s: at %d of %d / %d emu %s port %s" % (
                    ci, [o[:6] for o in c.ops], d, len(log), len(got), log[max(0, d - 12):d + 8], got[max(0, d - 12):d + 8]))
                if os.environ.get("EMU_DBG"):
                    names = {hsh(x): x for x in made}
                    print("   texts:", [names[x] for x in log[max(0, d - 12):d + 8] if x in names],
                          [names.get(x) for x in got[max(0, d - 12):d + 8] if x in names])
    notfull = total = 0
    for lo, hi in RANGES:
        miss = [x for x in range(lo, hi, 4) if x not in cov and x not in DEAD and e.r32(x) != s32(0xD503201F)]
        total += (hi - lo) // 4 - sum(1 for x in DEAD if lo <= x < hi)
        if miss:
            notfull += 1
            print("coverage 0x%x: not run %s" % (lo, " ".join(hex(x) for x in miss[:40])))
    if low:
        print("reads below 0x1000: %s" % [(hex(x), hex(p)) for x, p in low[:5]])
    print("emu_view: %d cases, %d mismatches, %d ranges not full, %d instructions" % (len(cases), bad, notfull, total))
    if canary:
        return 0 if bad else 1
    return 1 if bad or low or notfull else 0


if __name__ == "__main__":
    sys.exit(main())
