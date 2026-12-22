#!/usr/bin/env python3
"""emu_title.py -- Milestone 113: game/game_main.cpp (GameClass's main function, its wipe, the scene change, the boot logos, the
title, the error screen) and game/save_images.cpp (the save list's pictures) against libjniproxy.so under unicorn.

Each case is the GameClass words of game_main.h with random or directed values, one function (the ticking ones run from random
states) and the answers of everything outside (touch, widgets, files, effect, sizes). Compared: the result, every outside call with
its arguments in order (texts by message number, floats by their bits) and every word. Every instruction of RANGES must run (DEAD:
proven). Reads below 0x1000 fail.
Canary: title_cases --canary (the logo slides one step short) must mismatch.

usage: emu_title.py <libjniproxy.so> <title_cases> [cases] [seed] [--canary]
"""
import os
import random
import struct
import subprocess
import sys
import tempfile

from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ
from unicorn.arm64_const import UC_ARM64_REG_PC, UC_ARM64_REG_S0, UC_ARM64_REG_S1, UC_ARM64_REG_SP, UC_ARM64_REG_X1

import emu_core

G = emu_core.GAME
MEM = 0x62000000
GFX, FONT, TOUCH, EFF, WID, TEX, MSGP, SYS, CELLS, ANMF, ACTL, ADAT, ITEM, LISTS, ATAB, STR = (MEM + x for x in (
    0, 0x1000, 0x1100, 0x1200, 0x1400, 0x2000, 0x8000, 0xA000, 0xA100, 0xB000, 0xC000, 0xD000, 0xE000, 0xF000, 0x12000, 0x13000))
GC, SP = "_ZN9GameClass", "P13MtxGraphics3D"
OPS = [("8MainFuncEv", 0x3D8218, 0x3D8454, 12), ("14ChangeMainFuncEv", 0x3D8458, 0x3D8590, 8), ("8EndSceneEi", 0x3D7214, 0x3D732C, 3),
       ("8MainDrawE" + SP, 0x3D8B78, 0x3D8D3C, 8), ("4drawE" + SP + "b", 0x3D8600, 0x3D86F4, 4), ("10ErrorSceneEv", 0x3DB5A0, 0x3DB678, 2),
       ("7SetWipeEiii", 0x3DD0D0, 0x3DD110, 1), ("10ModeChangeEib", 0x3E1B40, 0x3E1B54, 1), ("10ModeChangeEi", 0x3E1B54, 0x3E1B68, 1),
       ("13BootSceneInitEv", 0x3DC4CC, 0x3DC898, 3), ("9BootSceneEv", 0x3DA824, 0x3DAAF0, 14), ("13BootSceneDrawE" + SP, 0x3DB7A0, 0x3DB8F4, 4),
       ("14TitleSceneInitEv", 0x3DC898, 0x3DC9C8, 3), ("13TitleSceneEndEv", 0x3DCB04, 0x3DCB8C, 2), ("10TitleSceneEv", 0x3DAAF0, 0x3DB5A0, 24),
       ("23SetTitleSceneSelectModeEv", 0x3E098C, 0x3E0C04, 3), ("14TitleSceneDrawE" + SP, 0x3DB8F4, 0x3DC008, 14)]
IMGOPS = [("22ReadSaveSceneSlotImageEibbb", 0x3ECFBC, 0x3ED558, 10), ("22LoadSaveSceneSlotImageEiii", 0x3EFEF0, 0x3F0058, 2),
          ("20UpdateSaveInfoWidgetEi", 0x3ED558, 0x3ED7C0, 2)]
# __stack_chk_fail; TitleScene's item 14 (no button has the id: SetTitleSceneSelectMode makes the only ones) with the NewGame
# path's shared tail 0x3db58c..; DrawSaveSlotImage has none.
DEAD = {0x3ED7C0, 0x3DB59C, 0x3DC004, 0x3DC894, 0x3ED554, 0x3F0054} | set(range(0x3DB130, 0x3DB58C, 4))
# The state's words: (GameClass offset, size), the order of title_cases.cpp's Each.
WORDS = [(0x8, 4), (0xC, 4), (0x15, 1), (0x18, 4), (0xA4, 4), (0xA8, 4), (0x169C8, 1), (0x169E4, 4), (0x169F8, 12), (0x16A04, 4), (0x16A08, 4),
         (0x16A0C, 4), (0x17540, 4), (0x17544, 4), (0x17548, 4), (0x17568, 4), (0x17578, 4), (0x17580, 1), (0x175F0, 1), (0x175F8, 4), (0x175FC, 4),
         (0x17600, 4), (0x17604, 1), (0x17618, 1), (0x1761C, 4), (0x17620, 4), (0x17624, 8), (0x1762C, 4), (0x17630, 4), (0x17634, 4), (0x17638, 4),
         (0x1763C, 4), (0x17644, 4), (0x17648, 4), (0x1764C, 4), (0x17654, 4), (0x1766C, 16), (0x19FE4, 4), (0x1A0AC, 4), (0x34460, 1), (0x34462, 1),
         (0x43534, 4), (0x4D968, 1), (0x4DEF0, 1), (0x4DEF1, 1), (0x4DF10, 4), (0x4E0C8, 1), ("party", 4), ("e3", 1), ("widget", 1), ("effect", 1),
         ("web", 1), ("sys", 1), ("error", 4)]
SIZE = sum(z for _, z in WORDS)
F = {n: i + 1 for i, n in enumerate(
    "DialogExec PurchaseExec PurchaseEnd SaveSceneExec MenuFunc MenuEnd FieldScene BattleScene SE SE2 BGMFadeInit EndSaveScene FieldSceneEnd "
    "BattleSceneEnd FieldSceneInit BattleSceneInit DisposeImage Terminate SaveSystem ReserveBGM SoundStop EffectExec EffectSkip EffectPlay "
    "EffectPos EffectPlaying EffectDraw InitEffectWork ReleaseEffectWork Touched Tapped CloudTapped StartCloud CloudActive WebTo StartSaveScene "
    "LoadSaveInfo SlotUsed SaveEnabled HelpDialog MenuInit PurchaseStart FieldMapStart InitGameData ReadStartData ReadPNG ReadICP WidgetNew "
    "WidgetFree WidgetInit WidgetFinal WidgetUpdate WidgetReset WidgetResult WidgetButton MemoryList Version BlankTexture LoadAnime SetAnime "
    "AnimeImage SetAnimeImage LoadMessages LoadBootData SettingMessageData Clear PurchaseDraw SaveSceneDraw DrawMenu FieldDraw BattleDraw "
    "DownloadDraw DialogDraw Sprites SpritesDraw SpritesReset DrawWipe Fill Gradient Ellipse Cell Color Text TextW TextGfxW FontSize TextBox "
    "FontEdge CellW WidgetDraw WidgetItem Window Image ImageW ImageH ErrorFill ErrorText".split())}
PNG = ["cloud.png", "left.png", "right.png", "top.png", "bottom.png", "SQUAREENIX.png", "MATRIX.png"]
NANS = 25
ALEN = 4 * NANS + 16 * 4 + 4


def s32(v):
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v >> 31 else v


def fb(x):
    return struct.unpack("<i", struct.pack("<f", x))[0]


def gen(r, op):
    """The words by name -> value, then the answers."""
    w = {}
    for o, z in WORDS:
        w[o] = r.getrandbits(8) & 1 if z == 1 else r.choice((0, 1, 2, 3, r.randrange(40), s32(r.getrandbits(32)))) if z == 4 else 0
    f = lambda x: struct.pack("<3f", *x)  # noqa: E731
    w[0x169F8] = f((r.choice((0., -80., -4. * r.randrange(21), 13.5)), 0., r.choice((0., 5.))))
    w[0x17624] = struct.pack("<2i", r.choice((0, 1, 1, 2, 3)), r.choice((0, 1, 1, 2, 3)))
    w[0x1766C] = struct.pack("<4i", *[r.randrange(8) for _ in range(4)])
    w[0x1761C], w[0x17620], w[0x1762C] = r.randrange(2), r.choice((0, 0, 1)), r.choice((0, 5, 10, 11, 12, 15, 16))
    if op == 0 and r.random() < 0.1:
        w[0x17620] = 2
    w[0x17618] = int(r.random() < (0.4 if op in (0, 3) else 0.1))
    w[0x175F8], w[0x17600] = r.choice((0, 1, 2, 3, 4, 5, 6)), r.choice((0, 1, 2, 3, 4, 5, 6, 7))
    for o in (0x4DEF0, 0x4D968, 0x4E0C8):
        w[o] = int(r.random() < 0.15)
    w[0x34460], w[0x34462] = int(r.random() < 0.3), r.randrange(2)
    w[0x17634] = r.randrange(13) if op in (10, 11) or (op == 0 and w[0x175F8] == 0) else \
        r.choice((0, 1, 1, 2, 2, 3, 3, 3, 3, 3, 4, 10, 11, 5, 0x63, 0x64, 0x3E9, 0x3EB, 0x5DC, 0x7D0, 0x7D0, -1, 0x400, 500))
    w[0x17638] = r.choice((0, 1, 2, 13, 14, 15, 28, 29, 30, 58, 59, 60))
    w[0x1764C] = r.choice((0, 5, 6, 7, 8, 1))
    w[0x17648] = r.choice((0, 1, 2))
    w[0x16A04] = r.choice((0, 1, 5, 17, 18, 19, 20, 25))
    w[0x16A08] = r.choice((0, 1, 5, 10, 19, 20, 40))
    w[0x169E4] = r.choice((0, 1, 15, 29, 30, 31, 900))
    w[0x16A0C] = r.choice((-1, 0, 1, 2, 6, 13))
    w[0x17540] = r.randrange(100000)
    w[0x17544] = s32(r.getrandbits(32))
    w[0x17548] = r.choice((0, 0, 0x20, 0x100000, 0x400000, 0x200000, 0x600000, 4, s32(r.getrandbits(32))))
    w[0xC], w[0x18] = r.choice((0, 1, 2, 8)), r.choice((0, 5, 6, 6))
    w[0x4DF10] = r.choice((0x64, 0x65, 0))
    w["error"] = r.randrange(2)
    w["widget"] = int(r.random() < 0.9)
    touch = dict(touched=r.choice((0, 0, 0, 1)), tapped=r.choice((0, 1, 1)), move=fb(r.choice((0., 5., 6., 6.5, 100.))),
                 px=fb(r.choice((600., 600., 600., 572., 639.5, 640., 100.))), py=fb(r.choice((30., 30., 30., 0., 68., 1., 100.))))
    n = r.choice((10, 60, 80))
    e34 = r.choice((0., 5., float(n), n + 3., n - 0.5))
    a = [touch["touched"], touch["tapped"], touch["move"], touch["px"], touch["py"], fb(e34), n, r.getrandbits(16), r.getrandbits(8),
         r.choice((0, 0x8000, 0xFFFF, 0x4000, 1 << r.randrange(16), r.getrandbits(16))), r.choice((1, 1, 1, 0, 2)), r.choice((1, 1, 0, 2)),
         r.choice((0, 1, 2, 6, 13, 3, 4, 5, 12, 15, 40, w[0x16A0C], w[0x16A0C])), r.choice((0, 1, 2, 3)), int(r.random() < 0.9), fb(r.choice((448., 455.25, 8.))), fb(r.choice((240., 193.5))),
         r.randrange(400), r.randrange(700), r.choice((20, 24, 17, -3)), r.choice((16, 20)), r.choice((420, 641, 33, 256)), r.choice((274, 385, 33, 256)),
         r.randrange(4), r.choice((0, 1, 3))]
    if a[12] == 14:
        a[12] = 6
    img = [r.randrange(5) for _ in range(4)] + [r.choice((-1, 0, 3, 7, 300)) for _ in range(16)]
    args = [0, 0]
    if op == 2:
        args[0] = r.randrange(-1, 8)
    elif op == 4:
        args[0] = r.randrange(2)
    elif op in (6, 7, 8):
        args = [r.randrange(7), r.choice((15, 15, r.randrange(16)))]
    return dict(op=op, args=args, w=w, a=a, img=img, ends=r.randrange(2))


def pack(k):
    o = struct.pack("<3i", k["op"], *k["args"])
    for f, z in WORDS:
        v = k["w"][f]
        o += v if isinstance(v, bytes) else bytes([v & 0xFF]) if z == 1 else struct.pack("<i", v)
    return o + struct.pack("<%di" % NANS, *k["a"]) + struct.pack("<20i", *k["img"]) + struct.pack("<i", k["ends"])


def gen_image(r, op):
    if op == 102:
        lead = r.choice((0, 5, 8))
        return dict(op=op, args=[r.randrange(16), 0], v=[r.choice((0xFF, r.randrange(24))) if i < lead else 0xFF for i in range(8)] +
                    [r.randrange(50), r.randrange(50), r.randrange(6, 600), r.randrange(6, 300), r.choice((5, 5, 4, 8))])
    ids = [s32(0x9000000 | r.randrange(6) | r.randrange(3) << 16) for _ in range(10)]
    full = r.random() < 0.1
    uses = [r.choice((1, 2)) if full or r.random() < 0.3 else r.choice((0, 0, 0, -1)) for _ in range(120)]
    idt = [r.choice(ids) if u > 0 else -1 for u in uses]
    if r.random() < 0.7:  # one texture per picture, as the game keeps them
        seen = set()
        for i in range(120):
            if uses[i] > 0 and idt[i] in seen and not full:
                uses[i], idt[i] = 0, -1
            seen.add(idt[i])
    if full:
        idt[119] = r.choice((1, idt[119]))
    live = [i for i in range(120) if uses[i] > 0]
    at = [r.choice(live) if live and r.random() < 0.6 else -1 for _ in range(120)]
    key = [idt[a] if a >= 0 else 0 for a in at]
    look = lambda: [r.randrange(20), r.choice((0, 0, 1)), r.randrange(6), r.randrange(3), r.choice((r.randrange(6), r.randrange(6), -2)), r.randrange(3), r.randrange(256)]  # noqa: E731
    member = [r.choice((-1, r.randrange(24), r.randrange(24), r.randrange(24))) for _ in range(8)]
    now = {}
    for m in member:
        now.setdefault(m, look())
    a = [r.randrange(15), r.randrange(4)] if op == 100 else [r.choice(ids), r.randrange(6) | r.randrange(3) << 16]
    if op == 100 and r.random() < 0.1:
        a[0] = 15
    return dict(op=op, args=a, st=idt + uses + key + at, member=member, look=[look() for _ in range(8)],
                now=[now[m] for m in member], anime=r.choice((1, 1, 1, 0)), made=r.choice((0xFFFFFFFF, 0xFFFFFFFF, r.getrandbits(32), 0)), table=r.randrange(2))


def pack_image(k):
    if k["op"] == 102:
        return struct.pack("<16i", 102, *k["args"], *k["v"])
    return struct.pack("<3i", k["op"], *k["args"]) + struct.pack("<480i", *k["st"]) + struct.pack("<8i", *k["member"]) + \
        b"".join(struct.pack("<7i", *x) for x in k["look"] + k["now"]) + struct.pack("<iI", k["anime"], k["made"])


def sane(k):
    """What the game never has: the title without its logo effect, the web question without its widget (NULL reads)."""
    if k["op"] in (3, 4, 16):
        k["w"]["effect"] = 1
    if k["w"][0x17634] == 0x7D0:
        k["w"]["web"] = 1
    return k


def directed(r):
    out = []
    for dirty, res, ok in ((1, 0x64, 2), (1, 0x64, 0), (0, 0x64, 2), (1, 0x65, 2)):  # the quit question, the error screen's button
        for op in (14, 5):
            k = gen(r, op)
            k["w"].update({0x17634: 4, 0x17580: dirty, "sys": 1, 0x4DF10: res, 0x17548: 0x400000})
            k["a"][8] = ok
            out.append(k)
    for st in (0, 1, 2, 3, 4, 10, 11, 0x64, 0x3E9, 0x3EB, 0x5DC, 0x7D0):
        for _ in range(12):
            k = gen(r, r.choice((14, 14, 16)))
            k["w"][0x17634] = st
            out.append(k)
    for item in (*range(-1, 14), 15, 40):  # every item, marked already and not
        for same in (0, 1):
            k = gen(r, 14)
            k["w"].update({0x17634: 3, "widget": 1, 0x16A0C: item if same else 77})
            k["a"][10], k["a"][12] = 1, item
            out.append(k)
    for w44 in range(4):
        k = gen(r, 14)
        k["w"].update({0x17634: 0x7D0, "web": 1})
        k["a"][11], k["a"][13] = 1, w44
        out.append(k)
    for bits in range(16):  # the cloud button's edges
        k = gen(r, 14)
        k["w"].update({0x17634: 3, "widget": 1})
        k["a"][1:5] = [1, fb(7. if bits & 1 else 2.), fb(572. if bits & 2 else 600. if not bits & 8 else 640.), fb(0. if bits & 4 else 10. if not bits & 8 else 68.)]
        k["a"][10] = 0
        out.append(k)
    for lang in (0, 1):
        k = gen(r, 12)
        k["w"][0xC] = lang
        out.append(k)
    for st in range(14):
        for t in (0, 1, 14, 29, 59):
            for touch in (0, 1):
                for boot in (0, 4):
                    k = gen(r, 10)
                    k["w"].update({0x17634: st, 0x17638: t, 0x17548: 0})
                    k["a"][0], k["a"][8] = touch, boot
                    out.append(k)
    for m in range(7):
        for n in range(7):
            for force in (0, 1):
                k = gen(r, 1)
                k["w"].update({0x175F8: m, 0x17600: n, 0x17604: force})
                out.append(k)
        for _ in range(3):
            for op in (0, 3):
                k = gen(r, op)
                k["w"].update({0x175F8: m, 0x17618: 0, 0x4DEF0: 0, 0x4D968: 0, 0x4E0C8: 0, 0x34460: 0})
                out.append(k)
    for done in (0, 1):  # the save scene ends under the menu
        for ends in (0, 1):
            k = gen(r, 0)
            k["w"].update({0x17618: 0, 0x4DEF0: 0, 0x4D968: 0, 0x4E0C8: 1, 0x34460: 1, 0x34462: done})
            k["ends"] = ends
            out.append(k)
    for op in (2,):
        for m in range(-1, 7):
            k = gen(r, op)
            k["args"][0] = m
            out.append(k)
    return out


def main():
    av = [x for x in sys.argv[1:] if not x.startswith("--")]
    canary = "--canary" in sys.argv
    so, cases_bin = av[:2]
    total, seed = int(av[2]) if len(av) > 2 else 6000, int(av[3]) if len(av) > 3 else 113
    e = emu_core.Emu(so)
    uc, sy = e.uc, e.syms
    uc.mem_map(MEM, 0x20000)
    st, log = {}, []
    call = lambda n, *v: log.extend((F[n],) + v)  # noqa: E731
    A = lambda i: s32(e.arg(i))  # noqa: E731
    reg = lambda i: s32(uc.reg_read(UC_ARM64_REG_S0 + i) & 0xFFFFFFFF)  # noqa: E731
    stack = lambda o: e.r32(uc.reg_read(UC_ARM64_REG_SP) + o)  # noqa: E731

    def bad_arg(what):
        log.extend((-99, what))

    def chk(ok, what):
        if not ok:
            bad_arg(what)
        return 0
    H = lambda name, fn: e.hook(sy[name] if isinstance(name, str) else name, fn)  # noqa: E731

    def op(name, code, idx=(), ret=lambda: 0, want=()):
        def f(m):
            for i, v in want:
                chk(e.arg(i) == v, 1)
            call(code, *[A(i) for i in idx])
            return ret()
        H(name, f)
    ans = lambda i: st["k"]["a"][i]  # noqa: E731
    yes = lambda b: (lambda: ans(8) >> b & 1)  # noqa: E731
    real = lambda n: st["op"] < 100 and OPS[st["op"]][0] == n  # noqa: E731
    op(GC + "10DialogExecEv", "DialogExec")
    op("_ZN13PurchaseScene4ExecEv", "PurchaseExec", ret=yes(0), want=((0, G + 0x4D958),))
    op("_ZN13PurchaseScene3EndEv", "PurchaseEnd", want=((0, G + 0x4D958),))
    op("_ZN13PurchaseScene5StartEv", "PurchaseStart", want=((0, G + 0x4D958),))
    op("_ZN13PurchaseScene4DrawER13MtxGraphics3D", "PurchaseDraw", want=((0, G + 0x4D958), (1, GFX)))

    def save_exec(m):
        call("SaveSceneExec")
        if st["k"]["ends"]:
            uc.mem_write(G + 0x4E0C8, b"\0")
        return 0
    H(GC + "13SaveSceneExecEv", save_exec)
    M, FC, B = G + 0x34460, G + 0x350D0, G + 0x44D80
    op("_ZN9MenuClass8MenuFuncEv", "MenuFunc", want=((0, M),))
    op("_ZN9MenuClass7MenuEndEv", "MenuEnd", want=((0, M),))
    op("_ZN9MenuClass8MenuInitEib", "MenuInit", (1, 2), want=((0, M),))
    op("_ZN9MenuClass13SetHelpDialogEv", "HelpDialog", want=((0, M),))
    op("_ZN9MenuClass8DrawMenuE" + SP, "DrawMenu", want=((0, M), (1, GFX)))
    for n, c in (("10FieldSceneEv", "FieldScene"), ("13FieldSceneEndEv", "FieldSceneEnd"), ("14FieldSceneInitEv", "FieldSceneInit"), ("14FieldSceneDrawE" + SP, "FieldDraw")):
        op("_ZN10FieldClass" + n, c, want=((0, FC),))
    for n, c in (("11BattleSceneEv", "BattleScene"), ("14BattleSceneEndEv", "BattleSceneEnd"), ("15BattleSceneInitEv", "BattleSceneInit"), ("15BattleSceneDrawE" + SP, "BattleDraw")):
        op("_ZN11BattleClass" + n, c, want=((0, B),))
    op("_ZN10FieldClass13FieldMapStartEib", "FieldMapStart", (1, 2), want=((0, FC),))
    S = "_ZN14SoundCtrlClass"
    snd = ((0, G + 0xB0),)
    op(S + "9ReserveSEEi", "SE", (1,), want=snd)
    op(S + "10ReserveSE2Ei", "SE2", (1,), want=snd)
    op(S + "11BGMFadeInitEv", "BGMFadeInit", want=snd)
    op(S + "10ReserveBGMEib", "ReserveBGM", (1, 2), want=snd)
    op(S + "4StopEib", "SoundStop", (1, 2), want=snd)
    op(GC + "12EndSaveSceneEv", "EndSaveScene", want=((0, G),))
    pal = ((0, G + 0x180),)

    def dispose(m):
        if st["op"] >= 100:
            log.extend((101, A(1)))
        else:
            chk(e.arg(0) == G + 0x180, 2)
            call("DisposeImage", A(1))
        return 0
    H("_ZN16PaletteCtrlClass12DisposeImageEi", dispose)
    op(GC + "9terminateEv", "Terminate", want=((0, G),))

    def save_data(m):
        chk(e.cstr(e.arg(1)) == "save.bin" and A(2) == 0 and e.arg(3) == SYS, 3)
        call("SaveSystem", A(4))
        return ans(8) >> 1 & 1
    H(GC + "8saveDataEPKciPvi", save_data)
    op("_ZN10MtxEfcCtrl4ExecEv", "EffectExec", want=((0, EFF),))

    def play(m):
        chk(e.arg(0) == B and [A(i) for i in (3, 4, 5)] == [0, 0, 0], 4)
        call("EffectPlay", A(1), A(2))
        return EFF if ans(8) >> 5 & 1 else 0
    H("_ZN11BattleClass10EffectPlayEiiP6BTLACTS1_i", play)

    def draw_effect(m):
        p = e.arg(0) + 0x20
        call("EffectDraw", *[e.r32(p + 4 * i) for i in range(3)])
        return chk(e.arg(1) == GFX and e.arg(2) == 0, 5)
    H("_ZN10MtxEfcCtrl4DrawER13MtxGraphics3DP8matrix44", draw_effect)
    op("_ZN11BattleClass14InitEffectWorkEi", "InitEffectWork", (1,), want=((0, B),))
    op("_ZN11BattleClass17ReleaseEffectWorkEv", "ReleaseEffectWork", want=((0, B),))
    H("_Z12GetTouchInfov", lambda m: TOUCH)

    def ret_floats(*v):
        for i, x in enumerate(v):
            uc.reg_write(UC_ARM64_REG_S0 + i, x & 0xFFFFFFFF)
        return 0
    H("_ZN13MtxTouchPanel14CalcMoveLengthEi", lambda m: ret_floats(ans(2)))
    H("_ZN13MtxTouchPanel11GetPositionEi", lambda m: ret_floats(ans(3), ans(4)))
    # The JNI calls.
    uc.mem_map(emu_core.JNI, 0x10000)
    uc.mem_write(emu_core.JNI, b"\xc0\x03\x5f\xd6" * 64)
    env, vt = emu_core.JNI + 0x2000, emu_core.JNI + 0x1000
    for i in range(0x200):
        e.w64(vt + 8 * i, emu_core.JNI)
    e.w64(vt + 0x388, emu_core.JNI + 0x10), e.w64(vt + 0x538, emu_core.JNI + 0x20), e.w64(env, vt)
    for got in (0x45C978, 0x45C980):
        e.w64(e.r64(got), env)
    H(emu_core.JNI + 0x10, lambda m: st.update(jni=e.cstr(e.arg(2))) or 5)
    H(emu_core.JNI + 0x20, lambda m: st.update(url=e.cstr(e.arg(1))) or 6)
    jn = [n for n in sy if n.startswith("_ZN7_JNIEnv")]
    URL = {"http://an.sqexm.net/apprecommend": 0, "http://an.sqexm.net/sp/site/Page/sqmk/FFL/top": 1}

    def jvoid(m):
        if st["jni"] == "startCloud":
            call("StartCloud")
        else:
            chk(st["jni"] == "webTo", 6)
            call("WebTo", URL.get(st["url"], -1))
        return 0
    H(next(n for n in jn if "CallStaticVoidMethod" in n), jvoid)
    H(next(n for n in jn if "CallStaticBooleanMethod" in n), lambda m: chk(st["jni"] == "isCloudActive", 7) or call("CloudActive") or ans(8) >> 3 & 1)
    op(GC + "14StartSaveSceneEi", "StartSaveScene", (1,), want=((0, G),))
    op(GC + "12LoadSaveInfoEv", "LoadSaveInfo", want=((0, G),))
    op(GC + "12IsSaveEnableEv", "SaveEnabled", ret=yes(4))
    op(GC + "12InitGameDataEv", "InitGameData", want=((0, G),))
    op(GC + "13ReadStartDataEv", "ReadStartData", want=((0, G),))

    def png(m):
        chk(e.arg(0) == G + 0x180, 8)
        call("ReadPNG", PNG.index(e.cstr(e.arg(1))), A(2))
        return 0
    H("_ZN16PaletteCtrlClass23ReadResourceImageForPNGEPKci", png)

    def icp(m):
        name = e.cstr(e.arg(1))
        if st["op"] >= 100:
            i, p = name[6:-6].split("_")
            chk(name == "fldchr%s_%s_1.dat" % (i, p), 9)
            k = st["n"]
            st["n"] += 1
            log.extend((103, int(i), int(p), A(2)))
            e.w32(TEX + 64 * A(2) % 0x6000 + 4, st["k"]["made"] >> (k & 31) & 1)
            return 0
        call("ReadICP", int(name[6:-6]), A(2))
        return chk(name.startswith("sysimg") and name.endswith("_0.dat"), 9)
    H("_ZN16PaletteCtrlClass23ReadResourceImageForICPEPKci", icp)

    def fmt(m):
        t = e.format_c(e.cstr(e.arg(2)), [e.arg(3), e.arg(4)]).encode() + b"\0"
        uc.mem_write(e.arg(0), t)
        return len(t) - 1
    H(0x3DCBB4, fmt)
    W = "_ZN10MenuWidget"
    wn = lambda: (e.arg(0) - WID) // 0x100 if e.arg(0) else 0  # noqa: E731

    def new(m):
        n = A(0)
        if n == 0x50:
            return WID
        if st["op"] == 102:
            if n == 0xF8:
                return ITEM
            uc.mem_write(LISTS + 0x100 * (len(st["rows"]) + 1), b"\1" * 0x100)
            return LISTS + 0x100 * (len(st["rows"]) + 1)
        chk(n == 0xC0, 10)
        return ITEM
    H("_Znwm", new)

    def ctor(m):
        call("WidgetNew", wn())
        return e.arg(0)
    H(W + "C1Ev", ctor)
    H(W + "D1Ev", lambda m: 0)
    H("_ZdlPv", lambda m: call("WidgetFree", wn()) or 0)
    for n, c in (("10InitializeEv", "WidgetInit"), ("8FinalizeEv", "WidgetFinal"), ("6UpdateEv", "WidgetUpdate"), ("16ResetSelectStateEv", "WidgetReset")):
        H(W + n, (lambda c: lambda m: call(c, wn()) or 0)(c))
    H(W + "4DrawER13MtxGraphics3D", lambda m: call("WidgetDraw", wn()) or 0)

    def button(m):
        msg = (e.arg(4) - STR) // 16
        chk(A(1) == 4 and A(3) == -1, 11)
        st["btn"] = [A(2), msg, A(5), A(6), A(7), stack(0)]
        return 0
    H("_ZN14JobsMenuButtonC1EiiiPKciiii", button)
    H("_ZN8MenuItemC2Ev", lambda m: 0)
    H("_ZN23JobsMenuItemListControl10InitializeEv", lambda m: 0)

    def create(m):
        chk(A(1) == 8 and e.arg(0) == ITEM, 31)
        e.w32(ITEM + 0xAC, 8), e.w64(ITEM + 0xB0, LISTS)
        return 0
    H("_ZN23JobsMenuItemListControl6CreateEi", create)
    H("_ZN23JobsMenuItemListControl7SetSizeEiiii", lambda m: log.extend((A(1), A(2), A(3), A(4))) or 0)

    def window_list(m):
        chk(A(2) == 0x2A, 32)
        uc.mem_write(e.arg(1), struct.pack("<4i", *st["box"]))
        return 0
    H("_ZN9MenuClass18set_windowListDataEPii", window_list)
    H("_ZN22JobsMenuMemberInfoItemC1EP13MEMBER_STATUSP10MtxAnmCtrliiii",
      lambda m: st["rows"].append((e.arg(0), e.arg(1), e.arg(2), A(3), A(4), A(5), A(6))) or 0)
    H(W + "7AddItemEP8MenuItem", lambda m: None or chk(e.arg(1) == ITEM and e.r32(ITEM + 8) == 0 and e.r8(ITEM + 0xBB) == 0, 33) if st["op"] == 102 else call("WidgetButton", *st["btn"], e.r32(ITEM + 0x74), e.r32(ITEM + 0x18)) or chk(wn() == 0, 12))

    def get_item(m):
        chk(wn() == 0 and A(1) == st["sel"], 13)
        e.w32(ITEM + 0x28, ans(15)), e.w32(ITEM + 0x2C, ans(16))
        return ITEM if ans(14) else 0
    H(W + "7GetItemEi", get_item)
    H(GC + "22StrParseMessageOneLineEPKc", lambda m: e.arg(1))
    op("_ZN3App17setMemoryListTypeEi", "MemoryList", (1,))
    H("_ZN3App19resetMemoryListTypeEv", lambda m: call("MemoryList", -1) or 0)

    def load_file(m):
        n = e.cstr(e.arg(1))
        if n == "ver.txt":
            call("Version")
            v = ans(23)
            uc.mem_write(LISTS, ((b"", b"FFL", b"FF5", b"FF1")[v] + b"\0" * 4)[:4])
            return LISTS if v else 0
        chk(n == "sysanm.dat", 14)
        call("LoadAnime")
        uc.reg_write(UC_ARM64_REG_X1, 0x1234)
        cnt = ans(24)
        uc.mem_write(ANMF, struct.pack("<8i", cnt, *[100 + i for i in range(7)]))
        return ANMF
    H("_ZN14MtxFileManager8LoadFileEPKc", load_file)
    mal = [0]

    def malloc(m):
        n, cnt = A(0), ans(24)
        mal[0] ^= 1
        chk(n == cnt * (0xF0 if mal[0] else 0x48), 15)
        return ACTL if mal[0] else ADAT
    H("_Z7_MALLOCi", malloc)

    def set_data(m):
        i = (e.arg(0) - ADAT) // 0x48
        chk(e.arg(1) == ANMF and A(2) == 100 + i, 16)
        st["anm"] = i
        e.w64(ADAT + 0x48 * i + 0x18, ATAB + 0x40 * i)
        for k in range(4):
            uc.mem_write(ATAB + 0x40 * i + 2 + 4 * k, struct.pack("<h", st["k"]["img"][4 + ((i * 4 + k) & 15)]))
        return 0
    H("_ZN10MtxAnmData7SetDataEPci", set_data)

    def set_anime(m):
        if st["op"] >= 100:
            log.extend((104, (e.arg(0) - G - 0x74F08) // 0xF0))
            return chk(e.arg(1) == LISTS + 0x40 and A(2) == 777, 17)
        i = (e.arg(0) - ACTL) // 0xF0
        chk(i == st["anm"] and e.arg(1) == ADAT + 0x48 * i, 17)
        call("SetAnime", i)
        e.w32(ACTL + 0xF0 * i + 0x30, st["k"]["img"][i & 3])
        e.w64(ACTL + 0xF0 * i + 0x28, LISTS + 0x400 + 0x80 * i)
        st["texs"].append(i)
        return 0
    H("_ZN10MtxAnmCtrl12SetAnimeDataEP10MtxAnmData", set_anime)
    H("_ZN10MtxAnmCtrl12SetAnimeDataEPci", set_anime)
    H(GC + "15LoadMessageDataEv", lambda m: flush_anim() or call("LoadMessages") or 0)

    def flush_anim():  # the image lists were stored without a call: log them in order
        out = []
        at = 0
        while at < len(log):
            out.append(log[at])
            at += 1
        del log[:]
        i = 0
        while i < len(out):
            if out[i] == F["SetAnime"] and i + 1 < len(out) and i >= out.index(F["LoadAnime"]):
                log.extend(out[i:i + 2])
                n = out[i + 1]
                for k in range(st["k"]["img"][n & 3]):
                    t = e.r64(LISTS + 0x400 + 0x80 * n + 8 * k)
                    if t:
                        log.extend((F["SetAnimeImage"], n, k, (t - TEX) // 64))
                i += 2
            else:
                log.append(out[i])
                i += 1
    op(GC + "12LoadBootDataEb", "LoadBootData", ret=yes(2), want=((0, G), (1, 0)))
    op(GC + "18SettingMessageDataEv", "SettingMessageData", want=((0, G),))

    def tex_get(m):
        n = A(1)
        if st["op"] >= 100:
            return TEX + 64 * n % 0x6000
        if n == 0:
            call("BlankTexture", 0, 64, 64)
            return TEX if ans(8) >> 7 & 1 else 0
        e.w32(TEX + 64 * n % 0x6000 + 0x38, ans(21)), e.w32(TEX + 64 * n % 0x6000 + 0x3C, ans(22))
        return TEX + 64 * n
    H("_ZN17MtxTextureManager3GetEi", tex_get)
    H("_ZN10MtxTexture13CreateTextureEii", lambda m: chk(e.arg(0) == TEX and A(1) == 64 and A(2) == 64, 18))
    # Drawing.
    g = ((0, GFX),)
    H("_ZN13MtxGraphics3D9ClearViewEv", lambda m: call("Clear", e.r32(GFX + 0x4A8)) or 0)
    H("_ZN13MtxGraphics3D8FillRectEiiii", lambda m: call("Fill", e.r32(GFX + 0x4AC), *[A(i) for i in range(1, 5)]) or chk(e.arg(0) == GFX, 19))
    H("_ZN13MtxGraphics3D8FillRectEiiiiiiii", lambda m: call("Gradient", *[A(i) for i in range(1, 8)], stack(0)) or chk(e.arg(0) == GFX, 19))
    H("_ZN13MtxGraphics3D11FillEllipseEiifiiiiii", lambda m: call("Ellipse", A(1), A(2), reg(0), *[A(i) for i in range(3, 8)], stack(0)) or 0)
    op(GC + "13SaveSceneDrawE" + SP, "SaveSceneDraw")
    op(GC + "20ResourceDownloadDrawER13MtxGraphics3D", "DownloadDraw")
    op(GC + "10DialogDrawE" + SP, "DialogDraw")
    op("_ZN11SpriteClass11GetRegistryEv", "Sprites", ret=lambda: 3 if ans(8) >> 6 & 1 else 0xFFFFFFFF)
    H("_ZN11SpriteClass4DrawEP13MtxGraphics3DP10MtxTexture", lambda m: call("SpritesDraw") or chk(e.arg(1) == GFX and e.arg(2) == TEX + 0x77, 20))
    op("_ZN11SpriteClass5ResetEv", "SpritesReset")
    op(GC + "8DrawWipeE" + SP + "iiib", "DrawWipe", (2, 3, 4, 5), want=((1, GFX),))

    def cell(m):
        x, y, z = (e.r32(e.arg(4) + 4 * k) for k in range(3))
        chk(z == 0 and e.arg(2) == CELLS + 0x40 and e.arg(0) == CELLS + 0x80 and e.arg(1) == GFX, 21)
        call("Cell", A(3), x, y, A(5), A(6), A(7))
        return 0
    H("_ZN10MtxAnmData10DrawUVDataER13MtxGraphics3DPP10MtxTextureiR7vector3iii", cell)

    def uv_size(m):
        chk(A(1) == 0xA8, 22)
        for i, v in ((2, 11), (3, 12), (4, ans(20)), (5, 13)):
            e.w32(e.arg(i), v)
        return 0
    H("_ZN10MtxAnmData13GetUVDataSizeEiRiS0_S0_S0_", uv_size)

    def text_no(p):
        if STR <= p < STR + 16 * 0x300:
            return (p - STR) // 16
        t = bytes(uc.mem_read(p, 64)).split(b"\0")[0].decode("utf8", "replace")
        return -2 if t == "データの読み込みに失敗しました" else -1 if p == 0x319AD6 else -50
    op(GC + "8setColorEi", "Color", (1,))
    H(GC + "10drawStringEPKcii", lambda m: call("Text", text_no(e.arg(1)), A(2), A(3)) or 0)
    H(GC + "11stringWidthEPKc", lambda m: chk(text_no(e.arg(1)) == 38, 23) or ans(17))

    def gfx_width(m):
        n = text_no(e.arg(1))
        if n == 37:  # (read before the plate)
            return ans(18)
        return 0
    H("_ZN13MtxGraphics3D14GetStringWidthEPKc", gfx_width)
    H("_ZN13MtxGraphics3D11GetFontSizeEv", lambda m: ans(19) & 0xFFFFFFFF)
    H(GC + "19DrawStringMultiLineE" + SP + "PKciiii", lambda m: call("TextBox", text_no(e.arg(2)), *[A(i) for i in range(3, 7)]) or 0)
    op(GC + "10DrawWindowE" + SP + "iiiii", "Window", range(2, 7), want=((1, GFX),))
    H("_ZN13MtxGraphics3D9DrawImageER10MtxTextureffffffffii",
      lambda m: call("Image", (e.arg(1) - TEX) // 64, *[reg(i) for i in range(8)], A(2), A(3)) or chk(e.arg(0) == GFX, 24))
    op("_ZN11SpriteClass7BoxFSetEiiiiii", "ErrorFill", range(1, 7), want=((0, G + 0x11180),))

    def err_text(m):
        p = e.arg(1)
        t = bytes(uc.mem_read(p, 64)).split(b"\0")[0].decode("utf8", "replace") if p else ""
        call("ErrorText", 1 if t == "初期化に失敗しました" else 0 if not p else -9, *[A(i) for i in range(2, 6)])
        return 0
    H("_ZN11SpriteClass11StrBreakSetEPKciiii", err_text)
    # The scene functions when another one calls them: they run for real.
    # MtxFont+0xec is stored without a call: watch it.
    from unicorn import UC_HOOK_MEM_WRITE
    uc.hook_add(UC_HOOK_MEM_WRITE, lambda u, t, a, z, v, d: call("FontEdge", v & 0xFF), begin=FONT + 0xEC, end=FONT + 0xEC)
    # The pictures.
    place = lambda: (e.arg(0) - G - 0x74F08) // 0xF0  # noqa: E731
    H("_ZN10MtxAnmCtrl7ReleaseEv", lambda m: log.extend((102, place())) or 0)
    H("_ZN10MtxAnmCtrl12SetImageListEiP10MtxTexture", lambda m: log.extend((105, place(), st["slot_of"](e.arg(2)))) or chk(A(1) == 0, 25))
    H("_ZN10MtxAnmCtrl10SetAnimeIDEi", lambda m: log.extend((106, place())) or chk(A(1) == 0 and e.r64(e.arg(0) + 0x78) == 0x1122334455667788, 26))
    H("_ZN10MtxAnmCtrl4ExecEv", lambda m: 0)
    st["slot_of"] = lambda p: next(n for n in range(0x188, 0x188 + 120) if TEX + 64 * n % 0x6000 == p)

    seen, low = set(), []
    for _n, lo, hi, _w in OPS + IMGOPS:
        uc.hook_add(UC_HOOK_CODE, lambda u, a, z, _: seen.add(a), begin=lo, end=hi - 1)
        uc.ctl_remove_cache(lo, hi)
    uc.hook_add(UC_HOOK_MEM_READ, lambda u, t, a, n, v, _: low.append((hex(u.reg_read(UC_ARM64_REG_PC)), a)), begin=0, end=0xFFF)
    for i in range(0x200):
        e.w64(MSGP + 8 * i, STR + 16 * i)
        uc.mem_write(STR + 16 * i, b"m\0")
    e.w64(G + 0x4DE00, MSGP), e.w64(G + 0x172F8, GFX), e.w64(GFX + 0x4B0, FONT)
    e.w64(G + 0x4DE50, CELLS), e.w64(CELLS + 0x28, CELLS + 0x40), e.w64(G + 0x4DE58, CELLS + 0x80), e.w64(G + 0x173F8, TEX + 0x77)
    party, e3 = e.r64(0x45CA60), e.r64(0x45CAE8)
    r = random.Random(seed)
    cases = directed(random.Random(113113))
    wsum = sum(o[3] for o in OPS + IMGOPS)
    for i, o in enumerate(OPS + IMGOPS):
        for _ in range(max(40, total * o[3] // wsum)):
            cases.append(gen(r, i) if i < len(OPS) else gen_image(r, 100 + i - len(OPS)))
    cases = [sane(k) if k["op"] < 100 else k for k in cases]
    per, nbad, at = {}, 0, 0
    with tempfile.TemporaryDirectory() as td:
        cin, cout = os.path.join(td, "i"), os.path.join(td, "o")
        with open(cin, "wb") as fh:
            for k in cases:
                fh.write(pack(k) if k["op"] < 100 else pack_image(k))
        p = subprocess.run([cases_bin, cin, cout] + (["--canary"] if canary else []), capture_output=True, text=True)
        if p.returncode:
            print("emu_title: title_cases failed (%d) %s" % (p.returncode, p.stderr[-300:]))
            return 1
        port = open(cout, "rb").read()
    for j, k in enumerate(cases):
        o, w = k["op"], k.get("w")
        del log[:]
        st.update(k=k, op=o, n=0, texs=[], jni="", url="")
        n = struct.unpack_from("<i", port, at)[0]
        got = list(struct.unpack_from("<%di" % n, port, at + 4))
        at += 4 + 4 * n
        diffs = []
        if o == 102:
            s = k["args"][0]
            for i in range(8):
                uc.mem_write(G + 0x4E584 + s * 0x2620 + i * 0x4C4 + 0x30, bytes([k["v"][i]]))
            e.w32(party, k["v"][12])
            e.w64(G + 0x7BF90, WID)
            st.update(rows=[], box=k["v"][8:12])
            e.call(GC + IMGOPS[2][0], G, s)
            lst = ITEM
            slots = [e.r64(LISTS + 8 * i) for i in range(8)]
            chk(log[:4] == [F["WidgetFinal"], 0, F["WidgetInit"], 0], 34)
            del log[:4]
            want = log[:4]
            for i, (p, m, a, *rect) in enumerate(st["rows"]):
                chk(slots[i] == p and bytes(uc.mem_read(p + 0xB8, 2)) == b"\0\0" and e.r8(p + 0xF) == 0, 30)
                want += [(m - G - 0x4E584 - s * 0x2620) // 0x4C4, int(a != 0), *rect, int(e.r8(p + 0xBB) != 0)]
                if a and a != G + 0x74F08 + 0xF0 * (s % 15 * 8 + i):
                    want.append(-99)
            want += [int(struct.unpack("<f", uc.mem_read(lst + q, 4))[0]) for q in (0x48, 0x4C)] + log[4:]
            uc.mem_write(LISTS, bytes(0x1000))
        elif o >= 100:
            for q, b in enumerate((0x74784, 0x74964, 0x74B44, 0x74D24)):
                uc.mem_write(G + b, struct.pack("<120i", *k["st"][120 * q:120 * q + 120]))
            s = k["args"][0] if o == 100 else 0
            for i in range(8):
                base = G + 0x4E584 + s * 0x2620 + i * 0x4C4
                uc.mem_write(base + 0x30, struct.pack("<b", k["member"][i]))
                for b, x in ((base, k["look"][i]), (G + 0x1A180 + 0x4C4 * k["member"][i], k["now"][i])):
                    if b < G + 0x1A180:
                        continue
                    uc.mem_write(b + 0x31, bytes([x[0]])), uc.mem_write(b + 0xB0, struct.pack("<BxhBxhB", x[1], x[2], x[3], x[4], x[5]))
                    uc.mem_write(b + 0xBB, bytes([x[6]]))
            e.w64(G + 0x4DEA0, LISTS)
            e.w32(LISTS, 1 if k["anime"] or k["table"] else 0), e.w32(LISTS + 4, 0x40)
            e.w32(LISTS + 0x40, 10 if k["anime"] else 9), e.w32(LISTS + 0x68, 777)
            e.w64(e.r64(e.r64(0x45CA58)) + 0x188, 0x1122334455667788)
            for n_ in range(0x188, 0x188 + 120):
                e.w32(TEX + 64 * n_ % 0x6000 + 4, 0)
            if o == 100:
                v = e.call(GC + IMGOPS[0][0], G, s, 0, k["args"][1] & 1, k["args"][1] >> 1 & 1) & 1
            else:
                v = s32(e.call(GC + IMGOPS[1][0], G, k["args"][0] & 0xFFFFFFFF, k["args"][1] & 0xFFFF, k["args"][1] >> 16))
            want = list(log) + [v]
            ps = list(struct.unpack_from("<480i", port, at))
            pl = struct.unpack_from("<8i56i56ii", port, at + 1920)
            at += 1920 + 4 * 121
            es = [x for b in (0x74784, 0x74964, 0x74B44, 0x74D24) for x in struct.unpack("<120i", uc.mem_read(G + b, 480))]
            if ps != es:
                diffs.append("tables %s" % [(i, ps[i], es[i]) for i in range(480) if ps[i] != es[i]][:5])
            for i in range(8):
                base = G + 0x4E584 + s * 0x2620 + i * 0x4C4
                b = uc.mem_read(base, 0xC0)
                el = (b[0x31], b[0xB0], *struct.unpack_from("<h", b, 0xB2), b[0xB4], *struct.unpack_from("<h", b, 0xB6), b[0xB8], b[0xBB])
                if tuple(pl[8 + 7 * i:15 + 7 * i]) != el:
                    diffs.append("look %d %s want %s" % (i, pl[8 + 7 * i:15 + 7 * i], el))
        else:
            name = OPS[o][0]
            uc.mem_write(GFX, bytes(0x4B0))
            spec = dict(party=party, e3=e3)
            for f, z in WORDS:
                v = w[f]
                v = v if isinstance(v, bytes) else bytes([v & 0xFF]) if z == 1 else struct.pack("<i", v)
                if f == "widget":
                    e.w64(G + 0x169E8, WID if w[f] else 0)
                elif f == "effect":
                    e.w64(G + 0x169F0, EFF if w[f] else 0)
                elif f == "web":
                    e.w64(G + 0x16A10, WID + 0x100 if w[f] else 0)
                elif f == "sys":
                    e.w64(G + 0x17570, SYS if w[f] else 0)
                elif f == "error":
                    e.w64(G + 0x17610, 0x700E9 if w[f] else 0)
                else:
                    uc.mem_write(spec.get(f) or G + f, v)
            a = k["a"]
            uc.mem_write(TOUCH + 4, bytes([a[0]])), uc.mem_write(TOUCH + 0x10, bytes([a[1]]))
            e.w32(EFF + 0x34, a[5]), e.w32(EFF + 0x50, a[6]), uc.mem_write(EFF + 0x18, struct.pack("<H", a[7]))
            uc.mem_write(EFF + 0x20, bytes(12))
            for i in range(16):
                e.w32(G + 0x4E104 + 0x28 * i, a[9] >> i & 1)
            for i in range(2):
                e.w32(WID + 0x100 * i + 0x40, a[10 + i]), e.w32(WID + 0x100 * i + 0x44, a[12 + i])
            uc.mem_write(LISTS, bytes(0x1000))
            mal[0] = 0
            e.w64(G + 0x4DE50, CELLS), e.w64(G + 0x4DE58, CELLS + 0x80)  # (BootSceneInit stores them)
            st["sel"] = w[0x16A0C]
            args = {2: (k["args"][0] & 0xFFFFFFFF,), 3: (GFX,), 4: (GFX, k["args"][0]), 6: (k["args"][0], k["args"][1] & 3, k["args"][1] >> 2 & 3),
                    7: (k["args"][0], k["args"][1] & 1), 8: (k["args"][0],), 11: (GFX,), 16: (GFX,)}.get(o, ())
            # A widget that is not there: TitleSceneEnd finalizes NULL, the web question's page updates it (the game has both then).
            v = e.call(GC + name, G, *args)
            want = list(log)
            want += [v & 1 if o == 4 else 0, e.r32(EFF + 0x34), struct.unpack("<H", uc.mem_read(EFF + 0x18, 2))[0]] + [e.r32(EFF + 0x20 + 4 * i) for i in range(3)]
            pw = port[at:at + SIZE]
            at += SIZE
            q = 0
            for f, z in WORDS:
                if f == "widget":
                    ev = bytes([e.r64(G + 0x169E8) != 0])
                elif f == "effect":
                    ev = bytes([e.r64(G + 0x169F0) != 0])
                elif f == "web":
                    ev = bytes([e.r64(G + 0x16A10) != 0])
                elif f == "sys":
                    ev = bytes([e.r64(G + 0x17570) != 0])
                elif f == "error":
                    ev = struct.pack("<i", int(e.r64(G + 0x17610) != 0))
                else:
                    ev = bytes(uc.mem_read(spec.get(f) or G + f, z))
                if pw[q:q + z] != ev:
                    diffs.append("word %s %s want %s" % (hex(f) if isinstance(f, int) else f, pw[q:q + z].hex(), ev.hex()))
                q += z
        if got != want:
            d = next((i for i, (x, y) in enumerate(zip(got, want)) if x != y), min(len(got), len(want)))
            diffs.append("log at %d: %s want %s" % (d, got[max(0, d - 6):d + 8], want[max(0, d - 6):d + 8]))
        t = per.setdefault(o, [0, 0])
        t[0] += 1
        if diffs:
            t[1] += 1
            nbad += 1
            if nbad <= 10 and not canary:
                print("emu_title: MISMATCH op %d #%d state %s: %s" % (o, j, w and w[0x17634], "; ".join(diffs)[:700]))
    short = ran = 0
    for i, (name, lo, hi, _w) in enumerate(OPS + IMGOPS):
        rng = [x for x in range(lo, hi, 4) if x not in DEAD and e.r32(x) != s32(0xD503201F)]
        miss = [hex(x) for x in rng if x not in seen]
        ran += len(rng) - len(miss)
        short += bool(miss)
        if miss or os.environ.get("EMU_MISSING"):
            print("emu_title: %-32s %s, %d / %d instructions (not run: %s)" % (name, per.get(i if i < len(OPS) else 100 + i - len(OPS)), len(rng) - len(miss), len(rng), " ".join(miss[:30])))
    if low:
        print("emu_title: reads below 0x1000: %s" % low[:5])
    print("emu_title: %d cases, %d mismatches, %d ranges not full, %d instructions" % (len(cases), nbad, short, ran))
    if canary:
        return 0 if nbad else 1
    return 1 if nbad or short or low else 0


if __name__ == "__main__":
    sys.exit(main())
