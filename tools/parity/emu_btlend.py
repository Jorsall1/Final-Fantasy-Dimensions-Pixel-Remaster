#!/usr/bin/env python3
"""emu_btlend.py -- the battle frame's state machine and exit parity (game/battle_core.cpp, Milestone 57).

Boots the original game data under unicorn (emu_core.Emu.boot), then runs random cases through the
original functions and the port (tools/parity/btlend_cases) and compares the return value, the hooked
calls in order, the bag (GameClass+0x25338 counts / +0x25340 slots), the 24-member roster, the menu
block (the command list's pause item), the 13 sprite objects and the whole BattleClass image:

  1 BattleClass::BattleScene   @ 0x383b08 (InitBtl / BattleMain / IsBtlWait / EndBattle recorded;
                                           the inlined BattleResult real)
  2 BattleClass::GetBtlEndType @ 0x388f78
  3 BattleClass::BattleResult  @ 0x384a8c (GameClass::AddItem real)
  4 BattleClass::EndBattle     @ 0x384b80 (_FREE, MtxAnmCtrl::Release, the palette run, ReserveBGM,
                                           App::releaseMemoryList, GameClass::ModeChange recorded)
  5 BattleClass::BattleSceneInit @ 0x382470 (BTLACT::Init real; InitEffectWork, BufferControl::Load, the
                                           script word, operator new / new[] (a bump arena), the menu
                                           constructors / methods / virtual slots recorded; the
                                           exception landing pads 0x382d28.. are not run)

Each op draws its cases from its own stream (seed + op), so adding ops never shifts the others.
usage: emu_btlend.py <libjniproxy.so> <main.obb> <btlend_cases> [cases] [seed]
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
from unicorn.arm64_const import UC_ARM64_REG_SP, UC_ARM64_REG_X5, UC_ARM64_REG_X6, UC_ARM64_REG_X7

G = emu_core.GAME
B = G + 0x44D90
MEMBER = 0x4C4
ROSTER = G + 0x1A180
ACT = 0x840
BSIZE = 0x8BD0
ACT0 = 0x1A8
MSIZE, OSIZE = 0x400, 0x100
NITEMS, NCALLS = 0x280, 64
NAMES = {1: "BattleScene", 2: "GetBtlEndType", 3: "BattleResult", 4: "EndBattle", 5: "BattleSceneInit"}
SYM = {1: "_ZN11BattleClass11BattleSceneEv", 2: "_ZN11BattleClass13GetBtlEndTypeEv",
       3: "_ZN11BattleClass12BattleResultEv", 4: "_ZN11BattleClass9EndBattleEv",
       5: "_ZN11BattleClass15BattleSceneInitEv"}
RANGES = {"BattleScene": (0x383B08, 0x383E2C), "GetBtlEndType": (0x388F78, 0x388FF0),
          "BattleResult": (0x384A8C, 0x384B80), "EndBattle": (0x384B80, 0x384FD8),
          "BattleSceneInit": (0x382470, 0x382D28)}
WEIGHT = {1: 4, 2: 1, 3: 2, 4: 3, 5: 3}
ASIZE = 0x1000


def fnv(vals):
    v = 0x811C9DC5
    for x in vals:
        v = ((v ^ (x & 0xFFFFFFFF)) * 0x01000193) & 0xFFFFFFFF
    return v & 0x7FFFFFFF


def shash(b):
    v = 0x811C9DC5
    for ch in b:
        v = ((v ^ ch) * 0x01000193) & 0xFFFFFFFF
    return v & 0x7FFFFFFF


def s32(v):
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v >> 31 else v


def main():
    so, obb_path, cases_bin = sys.argv[1:4]
    n_cases = int(sys.argv[4]) if len(sys.argv) > 4 else 3000
    seed = int(sys.argv[5]) if len(sys.argv) > 5 else 57
    e = emu_core.Emu(so)
    if e.boot(obb_path) != 1:
        print("emu_btlend: LoadBootData failed")
        return 1
    boot = obbmod.Obb(obb_path).read("boot_data.dat")
    with tempfile.TemporaryDirectory() as td:
        boot_path = os.path.join(td, "boot_data.dat")
        open(boot_path, "wb").write(boot)
        return run(e, cases_bin, boot_path, td, n_cases, seed)


def run(e, cases_bin, boot_path, td, n_cases, seed):
    roster0 = [bytes(e.uc.mem_read(ROSTER + i * MEMBER, MEMBER)) for i in range(24)]
    items = [bytes(e.uc.mem_read(G + 0x25380 + i * 0x60, 0x60)) for i in range(NITEMS)]
    kind19 = [i for i in range(1, NITEMS) if items[i][0x10] == 0x19]
    slots_p = e.r64(0x45CA60)
    slots0 = e.r32(slots_p)
    counts_p, order_p = e.r64(G + 0x25338), e.r64(G + 0x25340)
    print("emu_btlend: party slots %d, bag at %#x / %#x, %d kind-0x19 items" % (slots0, counts_p, order_p, len(kind19)))
    menu_p, objs_p, touch_p = e.alloc(MSIZE), e.alloc(13 * OSIZE), e.alloc(0x40)
    state = {"op": 0, "calls": [], "key": 0, "wait": 0, "pal": 12, "palk": 0, "next": 0, "load": 0, "word": -1}

    def call(*v):
        state["calls"].extend(v)

    def rec(code, nargs=0, ret=0):
        def f(emu):
            call(code, *[s32(emu.arg(1 + i)) for i in range(nargs)])
            return ret
        return f

    def cond(name, fn):  # BattleScene's callees: recorded only in its cases
        addr = e.syms[name]

        def cb(uc, address, size, _):
            if state["op"] == 1:
                e._ret(fn(e))
        e.uc.hook_add(emu_core.UC_HOOK_CODE, cb, begin=addr, end=addr)
        e.uc.ctl_remove_cache(addr, addr + 4)

    cond("_ZN11BattleClass7InitBtlEv", rec(10, 0, 1))
    cond("_ZN11BattleClass10BattleMainEv", rec(12))
    cond("_ZN11BattleClass9IsBtlWaitEv", lambda emu: (call(13), state["wait"])[1])
    cond("_ZN11BattleClass9EndBattleEv", rec(14))
    e.hook(e.syms["_ZN9GameClass11ReserveSoftEii"], lambda emu: (call(1, emu.arg(2) & 1), 0)[1])
    e.hook(e.syms["_ZN9GameClass10KeyTriggerEi"], lambda emu: (call(2, s32(emu.arg(1))), state["key"])[1])
    e.hook(e.syms["_ZN14SoundCtrlClass9ReserveSEEi"], rec(3, 1))
    e.hook(e.syms["_ZN14SoundCtrlClass4StopEib"], rec(4, 1))
    e.hook(e.syms["_ZN14SoundCtrlClass10ReserveBGMEib"], rec(5, 1))
    e.hook(e.syms["_Z12GetTouchInfov"], lambda emu: touch_p)
    e.hook(e.syms["_Z5_FREEPv"], lambda emu: (call(20, emu.arg(0) & 0x7FFFFFFF), 0)[1])

    def h_anm(emu):
        off = emu.arg(0) - B - ACT0
        k, r = off // ACT, off % ACT
        call(21, 2 * k + (0 if r == 0x650 else 1 if r == 0x740 else 99))
        return 0
    e.hook(e.syms["_ZN10MtxAnmCtrl7ReleaseEv"], h_anm)

    def h_pal(kind):  # one code for the whole in-order run 12..0x1ff, -1 on any deviation
        def f(emu):
            i = s32(emu.arg(1))
            if i != state["pal"] or kind != state["palk"]:
                call(-1, i, kind)
            if kind == 0 and i == 12:
                call(22)
            if kind == 1:
                state["pal"] += 1
            state["palk"] = 1 - kind
            return 0
        return f
    e.hook(e.syms["_ZN16PaletteCtrlClass17ResetPaletteEventEi"], h_pal(0))
    e.hook(e.syms["_ZN16PaletteCtrlClass12DisposeImageEi"], h_pal(1))
    e.hook(e.syms["_ZN3App17releaseMemoryListEi"], rec(23, 1))
    e.hook(e.syms["_ZN9GameClass10ModeChangeEi"], rec(24, 1))
    # Milestone 57 op 5: BattleSceneInit's callees.
    arena = e.alloc(ASIZE)
    vt_item, vt_win = e.r64(0x45CA68) + 0x10, e.r64(0x45CA70) + 0x10
    fn_item, fn_win = e.r64(vt_item + 0x10), e.r64(vt_win + 0x10)
    strs = {}
    for i in (0x1D5, 0x1D6, 0x1D7):
        strs[i] = e.alloc(16, b"S%d\0" % i)
    mtab = e.alloc(0x1000)
    e.w64(mtab + 0xFB0, e.alloc(16, b"MT502\0"))
    e.w64(G + 0x4DE00, mtab)
    print("emu_btlend: vtables %#x / %#x, slot functions %#x / %#x" % (vt_item, vt_win, fn_item, fn_win))

    def cond_addr(addr, fn):
        def cb(uc, address, size, _):
            if state["op"] == 5:
                e._ret(fn(e))
        e.uc.hook_add(emu_core.UC_HOOK_CODE, cb, begin=addr, end=addr)
        e.uc.ctl_remove_cache(addr, addr + 4)

    def h_new(emu):
        size = emu.arg(0)
        call(32, size)
        p = state["next"]
        state["next"] += (size + 15) & ~15
        return p

    def off(p):
        return s32(p - arena)

    def h_button(emu):
        sp = e.uc.reg_read(UC_ARM64_REG_SP)
        hh = s32(e.r32(sp))
        m = emu.arg(4)
        call(38, fnv([off(emu.arg(0)), emu.arg(1), emu.arg(2), emu.arg(3), shash(e.cstr(m).encode("latin-1")) if m else 0,
                      e.uc.reg_read(UC_ARM64_REG_X5), e.uc.reg_read(UC_ARM64_REG_X6), e.uc.reg_read(UC_ARM64_REG_X7), hh]))
        return 0
    e.hook(e.syms["_Znwm"], h_new)
    e.hook(e.syms["_Znam"], h_new)
    e.stub("_ZN10MtxAnmCtrl10InitializeEv", 0)  # BTLACT::Init's animation controllers (presentation, as emu_btlinit)
    e.stub("_ZN3App17setMemoryListTypeEi", 0)
    e.stub("_ZN3App19resetMemoryListTypeEv", 0)
    e.hook(e.syms["_ZN11BattleClass14InitEffectWorkEi"], rec(30, 1))
    e.hook(e.syms["_ZN13BufferControl4LoadEv"], lambda emu: (call(31), state["load"])[1])
    e.hook(e.syms["_ZN13BufferControl3GetEv"], lambda emu: arena)
    e.hook(e.syms["_Z13GetBuffToLongPci"], lambda emu: 0)
    e.hook(e.syms["_Z13GetBuffToWordPci"], lambda emu: (call(7, e.r32(B + 0x8BC0)), state["word"] & 0xFFFFFFFF)[1])
    e.hook(e.syms["_ZN10MenuWidgetC1Ev"], lambda emu: (call(33, off(emu.arg(0))), 0)[1])
    e.hook(e.syms["_ZN8MenuItemC2Ev"], lambda emu: (call(34, off(emu.arg(0))), 0)[1])
    cond_addr(fn_item, lambda emu: (call(35, off(emu.arg(0))), 0)[1])
    def h_create(emu):  # Create(n): the item array (here at arena +0xf00) into +0xb0
        call(36, s32(emu.arg(1)))
        e.w64(emu.arg(0) + 0xB0, arena + 0xF00)
        return 0
    e.hook(e.syms["_ZN23JobsMenuItemListControl6CreateEi"], h_create)
    e.hook(e.syms["_ZN23JobsMenuItemListControl7SetSizeEiiii"],
           lambda emu: (call(37, fnv([emu.arg(1), emu.arg(2), emu.arg(3), emu.arg(4)])), 0)[1])
    e.hook(e.syms["_ZN14JobsMenuButtonC1EiiiPKciiii"], h_button)
    e.hook(e.syms["_ZN10MenuWidget7AddItemEP8MenuItem"], lambda emu: (call(39, off(emu.arg(1))), 0)[1])
    cond_addr(fn_win, lambda emu: (call(40, (emu.arg(0) - e.r64(B + 0x6E50)) // 0x120), 0)[1])
    e.hook(e.syms["_ZN10MenuWidget10InitializeEv"], lambda emu: (call(41, (emu.arg(0) - e.r64(B + 0x6E70)) // 0x50), 0)[1])
    e.hook(e.syms["_ZN9GameClass16GetSystemMessageEi"], lambda emu: strs.get(s32(emu.arg(1)), strs[0x1D5]))
    seen = set()

    def h_cov(uc, addr, size, _):
        seen.add(addr)
    for lo, hi in RANGES.values():
        e.uc.hook_add(emu_core.UC_HOOK_CODE, h_cov, begin=lo, end=hi - 1)
        e.uc.ctl_remove_cache(lo, hi)

    def w32(b, off, v):
        struct.pack_into("<I", b, off, v & 0xFFFFFFFF)

    def gen(op, rng):
        slots = slots0 if rng.random() < 0.85 else rng.choice((4, 3, 1, 0, 2))
        key, touch, wait = rng.choice((0, 0, 1)), rng.choice((0, 0, 1)), rng.choice((0, 0, 1))
        counts, order = [0] * NITEMS, [0] * NITEMS
        ids = [rng.randrange(1, NITEMS) for _ in range(rng.randrange(0, 12))]
        for j, i in enumerate(ids):
            counts[i] = rng.choice((1, 5, 98, 99, rng.randrange(0, 100)))
            if counts[i] and i not in order:
                order[j] = i
        roster = [bytearray(m) for m in roster0]
        menu = bytearray(MSIZE)
        objs = bytearray(13 * OSIZE)
        for k in range(13):
            for o in range(0, OSIZE, 4):
                if rng.random() < 0.05:
                    w32(objs, k * OSIZE + o, rng.getrandbits(32))
        b = bytearray(BSIZE)
        for _j in range(40):
            b[rng.randrange(BSIZE)] = rng.getrandbits(8)
        # The menu block: M +0 (+0xb0 -> the item array at +0x100), items 0..3 at +0x140 + 0x40 * i.
        # (BattleScene's paused tap reads [+0x6e40] unguarded: the menu object always exists there,
        # BattleSceneInit builds it, so op 1 keeps it; the draw stays so the streams don't shift.)
        struct.pack_into("<Q", b, 0x6E40, menu_p if rng.random() < 0.95 or op == 1 else 0)
        struct.pack_into("<Q", menu, 0xB0, menu_p + 0x100)
        for i in range(4):
            struct.pack_into("<Q", menu, 0x100 + 8 * i, menu_p + 0x140 + 0x40 * i)
            menu[0x140 + 0x40 * i + 0x12] = rng.choice((0, 1))
        for k in range(13):
            a = ACT0 + k * ACT
            w32(b, a + 4, k)
            if rng.random() < (0.75 if k < 5 else 0.5):
                b[a] = 1 if rng.random() < 0.97 else rng.choice((2, 0x80))
            w32(b, a + 0x14, (0 if k < 5 else 1) if rng.random() < 0.93 else rng.choice((0, 1, 2, -1)))
            b[a + 0xB4] = rng.choice((0, 0, 0, 0x80, 0x40, 0xC0, 2, 3, 1, rng.getrandbits(8)))
            if rng.random() < 0.2:
                b[a + 0xB5:a + 0xB8] = bytes(rng.getrandbits(8) for _ in range(3))
            struct.pack_into("<Q", b, a + 0x648, objs_p + k * OSIZE if rng.random() < 0.9 else 0)
            if k < 5:
                struct.pack_into("<Q", b, a + 8, ROSTER + rng.randrange(24) * MEMBER)
                mx = rng.choice((1, 30, 99, 500, 9999))
                w32(b, a + 0x2C, mx)
                w32(b, a + 0x30, rng.choice((0, 1, mx, rng.randrange(0, mx + 1), mx + 5)))
                mm = rng.choice((0, 1, 20, 99, 999))
                w32(b, a + 0x34, mm)
                w32(b, a + 0x38, rng.choice((0, mm, rng.randrange(0, mm + 1))))
        if op == 4:
            for m in roster:
                for o in (0x174, 0x178, 0x17C, 0x180):
                    w32(m, o, rng.choice((0, 0, 0, 10, 25, 50, 100, -30, rng.randrange(-5, 200))))
                for o in (0x1F0, 0x1F4):
                    w32(m, o, rng.choice((1, 99, 500, 9999, rng.randrange(0, 2000))))
                w32(m, 0x118, rng.randrange(0, 999))
                m[0xB0] = rng.getrandbits(8)
            n = rng.choice((0, 0, 0, 1, 3, 6))
            lst = 0x300
            struct.pack_into("<Q", b, 0x7D80, (menu_p + lst) if n or rng.random() < 0.3 else 0)
            w32(b, 0x7D88, n)
            for i in range(n):
                struct.pack_into("<Q", menu, lst + 8 * i, 0 if rng.random() < 0.3 else 0x10000 + rng.getrandbits(20))
            w32(b, 0x7DD4, rng.choice((0, 0, 2, 4, 8, 0xA, 0xE, rng.getrandbits(5))))
            b[0x7DED] = rng.choice((0, 1, 2, 3, 3, rng.getrandbits(8)))
            b[0x7DE9] = rng.choice((0, 0, 1))
            w32(b, 0x8BB0, rng.choice((0, 1, 2, 5)))
        elif op == 1:
            cur = rng.choice((0, 1, 1, 2, 2, 3, 3, 3, 4, 5, 5, 6, -1))
            nxt = cur if rng.random() < 0.75 else rng.choice((0, 1, 2, 3, 4, 5, 7))
            w32(b, 0x6DE8, cur)
            w32(b, 0x6DEC, nxt)
            w32(b, 0x6DF0, rng.choice((0, 1, 5, 8, 9, 10, 12, -2, rng.randrange(0, 12))))
            w32(b, 0x6DF4, rng.choice((0, 0, 2, 2, 100, 1, 3)))
            w32(b, 0x6DF8, rng.choice((0, 0xD0, 0xE7, 0xE8, 0xF0, rng.randrange(0, 0x100))))
        elif op == 3:
            w32(b, 0x6DF4, rng.choice((0, 0, 2, 2, 100, 1, -1)))
            w32(b, 0x6DF8, rng.choice((0, 0xD0, 0xE7, 0xE8, 0xF0, rng.randrange(0, 0x100))))
        if op in (1, 3):
            for i in range(10):
                w32(b, 0x7E30 + 4 * i, rng.choice((0, 0, -1, rng.randrange(1, NITEMS),
                                                     rng.choice(kind19) if kind19 else 1)))
                w32(b, 0x7E58 + 4 * i, rng.choice((0, 1, 1, 2, 99, -1)))
        if op == 2 and rng.random() < 0.3:
            w32(b, 0x7DEC, rng.getrandbits(32))
        extra = (0, -1, 0, 0, 0)
        if op == 5:
            for _j in range(400):  # stale bytes everywhere: the function must overwrite them
                b[rng.randrange(BSIZE)] = rng.getrandbits(8)
            b[0x6E35] = rng.choice((0, 1))
            w32(b, 0x8BC0, rng.choice((0, 0, 1, 3, 1000, -1)))
            for m in roster:
                for j in range(4):
                    struct.pack_into("<H", m, 0x4AC + 2 * j, rng.choice((0, 0, 1, 4, 4, 2, 0xFFFF)))
                    struct.pack_into("<H", m, 0x4B4 + 2 * j, rng.getrandbits(16))
                    struct.pack_into("<H", m, 0x4BC + 2 * j, rng.getrandbits(16))
                struct.pack_into("<H", m, 0x494, rng.getrandbits(16))
                w32(m, 0x49C, rng.getrandbits(32))
            extra = (rng.choice((0, 1)), rng.choice((-1, -1, 0, 7, -32768)), rng.choice((0, 1, 1, 2)),
                     rng.choice((0, 1, 5, 12, 24, 24)), rng.choice((0, 1, 3, 7)))
        return slots, key, touch, wait, counts, order, roster, menu, objs, b, extra

    keep = {int(x) for x in os.environ["EMU_OPS"].split(",")} if os.environ.get("EMU_OPS") else None
    total = sum(WEIGHT.values())
    cases, blob = [], bytearray()
    for op in sorted(WEIGHT):
        if keep and op not in keep:
            continue
        rng = random.Random(seed * 1000 + op)
        for _ in range(n_cases * WEIGHT[op] // total):
            slots, key, touch, wait, counts, order, roster, menu, objs, b, extra = gen(op, rng)
            case = struct.pack("<5i", op, slots, key, touch, wait) + struct.pack("<4Q", B, ROSTER, menu_p, objs_p)
            case += struct.pack("<5i", *extra) + struct.pack("<3Q", arena, vt_item, vt_win) + bytes(ASIZE)
            case += struct.pack("<%di" % NITEMS, *counts) + struct.pack("<%di" % NITEMS, *order)
            for m in roster:
                case += bytes(m)
            case += bytes(menu) + bytes(objs) + bytes(b)
            blob += case
            cases.append((op, slots, key, touch, wait, counts, order, roster, menu, objs, b, extra))
    cin, cout = os.path.join(td, "cases.bin"), os.path.join(td, "out.bin")
    open(cin, "wb").write(blob)
    r = subprocess.run([cases_bin, boot_path, cin, cout], capture_output=True, text=True)
    if r.returncode:
        print("emu_btlend: btlend_cases failed (%d): %s" % (r.returncode, r.stderr.strip()[-400:]))
        return 1
    port = open(cout, "rb").read()
    rec_size = 4 * (2 + NCALLS) + 8 * NITEMS + 24 * MEMBER + MSIZE + 13 * OSIZE + BSIZE + ASIZE
    per, mism, cover = {}, 0, {}
    gc_saved = (e.r32(G + 0x17608), e.r32(G + 0x1A158), e.r32(G + 0x1A17C))
    for i, (op, slots, key, touch, wait, counts, order, roster, menu, objs, b, extra) in enumerate(cases):
        load, word, cursor, rcount, g17608 = extra
        if op == 5:
            e.w32(G + 0x17608, g17608)
            e.w32(G + 0x1A158, cursor)
            e.w32(G + 0x1A17C, rcount)
        else:
            e.w32(G + 0x17608, gc_saved[0])
            e.w32(G + 0x1A158, gc_saved[1])
            e.w32(G + 0x1A17C, gc_saved[2])
        e.uc.mem_write(arena, bytes(ASIZE))
        for k, m in enumerate(roster):
            e.uc.mem_write(ROSTER + k * MEMBER, bytes(m))
        e.w32(slots_p, slots)
        e.uc.mem_write(counts_p, struct.pack("<%di" % NITEMS, *counts))
        e.uc.mem_write(order_p, struct.pack("<%di" % NITEMS, *order))
        e.uc.mem_write(menu_p, bytes(menu))
        e.uc.mem_write(objs_p, bytes(objs))
        e.uc.mem_write(touch_p, bytes(0x10) + bytes([touch]) + bytes(0x2F))
        e.uc.mem_write(B, bytes(b))
        state.update(op=op, calls=[], key=key, wait=wait, pal=12, palk=0, next=arena, load=load, word=word)
        try:
            ret = e.call(SYM[op], B)
        except Exception as ex:
            print("emu_btlend: case %d %s faulted at pc 0x%x: %s" % (i, NAMES[op], e.uc.reg_read(emu_core.UC_ARM64_REG_PC), ex))
            raise
        ret = s32(ret) if op == 2 else 0
        if op == 4 and state["pal"] != 0x200:
            state["calls"].append(-2)
        emu = {"calls": state["calls"], "counts": bytes(e.uc.mem_read(counts_p, 4 * NITEMS)),
               "order": bytes(e.uc.mem_read(order_p, 4 * NITEMS)), "roster": bytes(e.uc.mem_read(ROSTER, 24 * MEMBER)),
               "menu": bytes(e.uc.mem_read(menu_p, MSIZE)), "objs": bytes(e.uc.mem_read(objs_p, 13 * OSIZE)),
               "b": bytes(e.uc.mem_read(B, BSIZE)), "arena": bytes(e.uc.mem_read(arena, ASIZE))}
        p = port[i * rec_size:(i + 1) * rec_size]
        p_ret, p_nc = struct.unpack_from("<ii", p, 0)
        p_calls = list(struct.unpack_from("<%di" % NCALLS, p, 8))[:min(p_nc, NCALLS)]
        o = 8 + 4 * NCALLS
        parts = {}
        for name, n in (("counts", 4 * NITEMS), ("order", 4 * NITEMS), ("roster", 24 * MEMBER), ("menu", MSIZE),
                        ("objs", 13 * OSIZE), ("b", BSIZE), ("arena", ASIZE)):
            parts[name] = p[o:o + n]
            o += n
        diffs = []
        if p_ret != ret:
            diffs.append("ret port %d emu %d" % (p_ret, ret))
        if p_nc != len(emu["calls"]) or p_calls != emu["calls"][:NCALLS]:
            diffs.append("calls port %s emu %s" % (p_calls[:24], emu["calls"][:24]))
        for name in ("counts", "order", "roster", "menu", "objs", "b", "arena"):
            if parts[name] != emu[name]:
                js = [j for j in range(len(emu[name])) if parts[name][j] != emu[name][j]]
                diffs.append("%s bytes %s" % (name, [(hex((j - 0x1A8) % 0x840) if name == "b" and 0x1A8 <= j < 0x1A8 + 13 * 0x840 else hex(j)) for j in js[:40]]))
        c = cover.setdefault(op, {})

        def cnt(k, cond=True):
            c[k] = c.get(k, 0) + (1 if cond else 0)
        eb = emu["b"]
        if op == 1:
            cnt("state %d" % s32(struct.unpack_from("<i", eb, 0x6DE8)[0]))
            cnt("paused", 2 in emu["calls"] and struct.unpack_from("<i", eb, 0x6DE8)[0] == 5)
        if op == 2:
            cnt("ret %#x" % ret)
        if op in (1, 3):
            cnt("items added", emu["counts"] != struct.pack("<%di" % NITEMS, *counts))
        if op == 4:
            cnt("recovered", emu["roster"] != b"".join(bytes(m) for m in roster) and eb[0x7DED] & 1)
            cnt("freed", 20 in emu["calls"])
            cnt("bgm", not struct.unpack_from("<I", b, 0x7DD4)[0] & 4 and not b[0x7DE9] & 1)
            cnt("mode 3", struct.unpack_from("<i", eb, 0x8BB0)[0] == 3 and struct.unpack_from("<i", b, 0x8BB0)[0] != 3)
        if op == 5:
            cnt("script tables", 31 in emu["calls"] and load)
            cnt("script cleared", struct.unpack_from("<i", eb, 0x8BC0)[0] == 0 and struct.unpack_from("<i", b, 0x8BC0)[0] > 0)
            cnt("cursor memory kept", cursor == 1)
        t = per.setdefault(op, [0, 0])
        t[0] += 1
        if diffs:
            t[1] += 1
            mism += 1
            if mism <= 10:
                print("emu_btlend: MISMATCH case %d %s: %s" % (i, NAMES[op], "; ".join(diffs)))
    for op in sorted(per):
        cov = ", ".join("%s %d" % kv for kv in sorted(cover.get(op, {}).items()))
        print("emu_btlend: %-14s %5d cases, %d mismatches%s" % (NAMES[op], per[op][0], per[op][1],
                                                               " (" + cov + ")" if cov else ""))
    for name, (lo, hi) in RANGES.items():
        n = (hi - lo) // 4
        missing = [hex(a) for a in range(lo, hi, 4) if a not in seen]
        if os.environ.get("EMU_MISSING"):
            print("emu_btlend: missing", name, " ".join(missing))
        print("emu_btlend: coverage %-14s %d / %d instructions%s" % (name, n - len(missing), n,
              (" (not run: %s)" % " ".join(missing[:12])) if missing else ""))
    print("emu_btlend: %d cases, %d mismatches" % (len(cases), mism))
    return 1 if mism else 0


if __name__ == "__main__":
    sys.exit(main())
