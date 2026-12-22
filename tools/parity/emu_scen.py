#!/usr/bin/env python3
"""emu_scen.py -- GameClass::LoadScenarioData parity (game/scenario_data.cpp, Milestone 88).

Boots the original game data under unicorn (emu_core.Emu.boot), then runs cases through the original
LoadScenarioData @ 0x3def44 and the port (tools/parity/scen_cases): the real boot_data.dat (and mutations of its
scenario section) plus synthetic sections (random counts 1..40, random Pascal string lengths, random fields; the
colour indices of the start data stay inside GameClass::_color_tbl's 27 words, the count >= 1: a count < 1 reads
the group of scenario 0 from a 0-byte _MALLOC block). Compared: GameClass+0x19fdc..+0x1a130 (the twelve table
pointer slots masked), tables 3..11 (count entries each; tables 0..2 are allocated and never written), the reader
(GameClass+0x34448 NULL, +0x34450), GameClass+0x43540 / +0x43544 and the debug _sprintf's argument. Each case starts
from a random GameClass image. Instruction coverage of 0x3def44..0x3df604 must be full but the proven-dead NULL-reader
branch 0x3df578..0x3df598; reads below 0x1000 fail the run.

usage: emu_scen.py <libjniproxy.so> <main.obb> <scen_cases> [cases] [seed] [--canary]
Exit 1 on any mismatch (with --canary: exit 1 unless the canary port mismatches).
"""
import os
import random
import struct
import subprocess
import sys
import tempfile

from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ

import emu_core
import obb as obbmod

G = emu_core.GAME
BASE, END = 0x19FDC, 0x1A130
SLOTS = (0x19FF0, 0x19FF8, 0x1A000, 0x1A050, 0x1A058, 0x1A0F0, 0x1A0F8, 0x1A100, 0x1A118, 0x1A120, 0x1A128, 0x1A108)
LO, HI = 0x3DEF44, 0x3DF604
DEAD = set(range(0x3DF578, 0x3DF59C, 4))


def mask(img):
    b = bytearray(img)
    for s in SLOTS:
        b[s - BASE:s - BASE + 8] = b"\0" * 8
    return bytes(b)


def pstr(rng):
    n = rng.choice((0, 1, 4, 8, 12, rng.randrange(0, 40)))
    return bytes([n]) + bytes(rng.getrandbits(8) for _ in range(n))


def start_block(rng):
    b = bytearray(rng.getrandbits(8) for _ in range(0x2E))
    b[5 + 30] = rng.randrange(27)
    b[5 + 31] = rng.randrange(27)
    return bytes(b)


def synthetic(rng):
    count = rng.choice((1, 2, 5, 16, 16, rng.randrange(1, 41)))
    sec = bytearray(struct.pack(">h", count))
    for i in range(count):
        for _ in range(4):
            sec += pstr(rng)
        sec += bytes(rng.getrandbits(8) for _ in range(6))  # s16 x3
        sec += bytes([rng.choice((0, 0x80, 0x08, 0x88, rng.getrandbits(8)))])
        sec += bytes([rng.choice((0, 1, 2, 3, 4, 5, rng.getrandbits(8)))])
        sec += bytes(rng.getrandbits(8) for _ in range(1 + 8 + 1))
        if i == 0:
            sec += start_block(rng)
        else:
            sec += bytes(rng.getrandbits(8) for _ in range(0x2E))
    off = rng.choice((8, 12, 64, rng.randrange(8, 200)))
    head = bytearray(rng.getrandbits(8) for _ in range(off))
    head[4:8] = struct.pack("<i", off)
    return bytes(head) + bytes(sec) + bytes(rng.getrandbits(8) for _ in range(rng.randrange(0, 16)))


def mutated(rng, boot):
    b = bytearray(boot)
    off = struct.unpack_from("<i", b, 4)[0]
    # record 0's 18 bytes of fields (after its four strings) and its start block
    p = off + 2
    for _ in range(4):
        p += b[p] + 1
    for k in range(p, p + 18 + 0x2E):
        if rng.random() < 0.5:
            b[k] = rng.getrandbits(8)
    b[p + 18 + 5 + 30] = rng.randrange(27)
    b[p + 18 + 5 + 31] = rng.randrange(27)
    if rng.random() < 0.3:  # fewer scenarios
        struct.pack_into(">h", b, off, rng.randrange(1, 16))
    return bytes(b)


STORY_RANGES = {"LoadData": (0x3B1060, 0x3B1138), "LoadMap": (0x3B1CBC, 0x3B1D54)}


def story(e, cases_bin, rng, canary, n):
    """SyncStory: FieldClass::LoadData's prefix (run from its entry) and LoadMap's copy (run from 0x3b1cbc with
    LoadMap's registers: x19 FieldClass, x27 FieldClass+0xdab0, x28 the g_myApplet GOT value, w20 the map)."""
    from unicorn.arm64_const import UC_ARM64_REG_X19, UC_ARM64_REG_X20, UC_ARM64_REG_X27, UC_ARM64_REG_X28, \
        UC_ARM64_REG_SP, UC_ARM64_REG_LR
    F = G + 0x350D0
    vals = lambda: rng.choice((0, 1, 2, 3, 5, 9, 14, 15, rng.randrange(-3, 20), rng.getrandbits(32) - (1 << 31)))
    cases = []
    for _ in range(n):
        e464, a, b, c = vals(), vals(), vals(), vals()
        if rng.random() < 0.4:
            c = e464
        cases.append((e464, a, b, c, rng.choice((e464, vals()))))
    with tempfile.TemporaryDirectory() as td:
        cin, cout = os.path.join(td, "s.bin"), os.path.join(td, "o.bin")
        open(cin, "wb").write(b"".join(struct.pack("<5i", *x) for x in cases))
        r = subprocess.run([cases_bin] + (["--canary"] if canary else []) + ["--story", cin, cout],
                           capture_output=True, text=True)
        if r.returncode:
            print("emu_scen: scen_cases --story failed (%d)" % r.returncode)
            return 1
        port = open(cout, "rb").read()
    st = {"arg": -1, "calls": 0, "next": 0}

    def h_sprintf(m):
        st["arg"] = struct.unpack("<i", struct.pack("<I", m.arg(2) & 0xFFFFFFFF))[0]
        return 0

    def h_lsgd(m):
        st["calls"] += 1
        e.w32(G + 0x19FE8, st["next"])
        return 1
    e.hook(e.syms["_ZN9GameClass17LoadStoryGameDataEv"], h_lsgd)
    e.hook(e.syms["_ZN9GameClass8_sprintfEPKcz"], h_sprintf)
    cov = {k: set() for k in STORY_RANGES}
    for k, (lo, hi) in STORY_RANGES.items():
        e.uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, _, k=k: cov[k].add(a), begin=lo, end=hi - 4)
        e.uc.ctl_remove_cache(lo, hi)
    bad = 0
    loads = 0
    for i, (e464, a, b, c, nxt) in enumerate(cases):
        exp = struct.unpack_from("<5i", port, 20 * i)
        for which in STORY_RANGES:
            e.w32(F + 0xE464, e464)
            e.uc.mem_write(G + 0x19FE0, struct.pack("<3i", a, b, c))
            st.update(arg=-1, calls=0, next=nxt)
            if which == "LoadData":
                e.run_until("_ZN10FieldClass8LoadDataEPci", 0x3B1138, F, 0, 0)
            else:
                lo, hi = STORY_RANGES[which]
                e.uc.reg_write(UC_ARM64_REG_X19, F)
                e.uc.reg_write(UC_ARM64_REG_X27, F + 0xDAB0)
                e.uc.reg_write(UC_ARM64_REG_X28, e.r64(0x45CA58))
                e.uc.reg_write(UC_ARM64_REG_X20, 7)
                e.uc.reg_write(UC_ARM64_REG_SP, emu_core.STACK - 0x1000)
                e.uc.reg_write(UC_ARM64_REG_LR, emu_core.RET)
                e.uc.ctl_remove_cache(hi, hi + 4)
                e.uc.emu_start(lo, hi, timeout=2_000_000)
            got = struct.unpack("<3i", bytes(e.uc.mem_read(G + 0x19FE0, 12))) + (st["arg"], st["calls"])
            if which == "LoadData":  # (LoadData stores +0x19fe4 at 0x3b1134 itself; LoadMap at 0x3b1d50: both in range)
                pass
            loads += st["calls"]
            if got != exp:
                bad += 1
                if bad <= 4 and not canary:
                    print("emu_scen: story MISMATCH case %d %s: in %s port %s emu %s" %
                          (i, which, (e464, a, b, c, nxt), exp, got))
    for k, (lo, hi) in STORY_RANGES.items():
        miss = sorted(set(range(lo, hi, 4)) - cov[k])
        print("emu_scen: story %s 0x%x..0x%x: coverage %d / %d, missing %s" %
              (k, lo, hi, len(cov[k]), (hi - lo) // 4, [hex(x) for x in miss[:6]]))
        bad += bool(miss) and not canary
    print("emu_scen: story %d cases x 2 copies (%d LoadStoryGameData calls), %d mismatches" % (len(cases), loads, bad))
    return bad


def main():
    args = [a for a in sys.argv[1:] if a != "--canary"]
    canary = "--canary" in sys.argv
    so, obb_path, cases_bin = args[:3]
    n_cases = int(args[3]) if len(args) > 3 else 1000
    rng = random.Random(int(args[4]) if len(args) > 4 else 88)
    e = emu_core.Emu(so)
    if e.boot(obb_path) != 1:
        print("emu_scen: LoadBootData failed")
        return 1
    boot = obbmod.Obb(obb_path).read("boot_data.dat")
    cases = []
    for i in range(n_cases):
        if i == 0 or i % 97 == 1:
            buf = boot
        elif rng.random() < 0.3:
            buf = mutated(rng, boot)
        else:
            buf = synthetic(rng)
        img = bytes(rng.getrandbits(8) for _ in range(END - BASE))
        cases.append((buf, img))
    blob = bytearray()
    for buf, img in cases:
        blob += struct.pack("<I", len(buf)) + buf + img
    with tempfile.TemporaryDirectory() as td:
        cin, cout = os.path.join(td, "cases.bin"), os.path.join(td, "out.bin")
        open(cin, "wb").write(blob)
        cmd = [cases_bin] + (["--canary"] if canary else []) + [cin, cout]
        r = subprocess.run(cmd, capture_output=True, text=True)
        if r.returncode:
            print("emu_scen: scen_cases failed (%d): %s" % (r.returncode, r.stderr.strip()[-400:]))
            return 1
        port = open(cout, "rb").read()

    cov = set()
    low = []
    e.uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, _: cov.add(a), begin=LO, end=HI - 4)
    e.uc.hook_add(UC_HOOK_MEM_READ, lambda uc, acc, a, s, v, _: low.append(a), begin=0, end=0xFFF)
    e.uc.ctl_remove_cache(LO, HI)
    arg = [None]

    def h_sprintf(m):
        arg[0] = m.arg(2) & 0xFFFFFFFF
        return 0
    e.hook(e.syms["_ZN9GameClass8_sprintfEPKcz"], h_sprintf)
    heap0 = e.heap
    p = 0
    mism = 0
    real_groups = None
    for i, (buf, img) in enumerate(cases):
        e.heap = heap0
        a = e.alloc(len(buf), buf)
        e.uc.mem_write(G + BASE, img)
        e.w64(G + 0x34448, 0x1234567)
        e.w32(G + 0x34450, 0x55)
        e.w32(G + 0x43540, 0x77)
        e.w32(G + 0x43544, 0x78)
        arg[0] = None
        e.call("_ZN9GameClass16LoadScenarioDataEPc", G, a)
        emu_img = bytes(e.uc.mem_read(G + BASE, END - BASE))
        count = struct.unpack_from("<i", emu_img, 0)[0]
        tabs = b"".join(bytes(e.uc.mem_read(e.r64(G + SLOTS[k]), 4 * count)) for k in range(3, 12))
        emu_tail = struct.pack("<Biiii", 1 if e.r64(G + 0x34448) else 0, e.r32(G + 0x34450), e.r32(G + 0x43540),
                               e.r32(G + 0x43544), -1 if arg[0] is None else struct.unpack("<i", struct.pack("<I", arg[0]))[0])
        n = (END - BASE) + 4 + len(tabs) + len(emu_tail)
        q = port[p:p + n]
        p += n
        p_img, p_count, p_tabs, p_tail = q[:END - BASE], q[END - BASE:END - BASE + 4], q[END - BASE + 4:-17], q[-17:]
        if buf is boot and real_groups is None:
            real_groups = struct.unpack_from("<%di" % count, tabs, 0)
            print("emu_scen: boot_data.dat: %d scenarios, groups %s, start map %d" %
                  (count, list(real_groups), struct.unpack_from("<i", emu_img, 0x1A0AC - BASE)[0]))
        if mask(p_img) != mask(emu_img) or p_count != emu_img[:4] or p_tabs != tabs or p_tail != emu_tail:
            mism += 1
            if mism <= 6 and not canary:
                di = [hex(BASE + k) for k in range(END - BASE) if mask(p_img)[k] != mask(emu_img)[k]][:8]
                dt = [k for k in range(len(tabs)) if k < len(p_tabs) and p_tabs[k] != tabs[k]][:6]
                print("emu_scen: MISMATCH case %d (count %d): image %s, tables %s, tail port %s emu %s" %
                      (i, count, di, dt, p_tail.hex(), emu_tail.hex()))
    mism += story(e, cases_bin, rng, canary, n_cases)
    if p != len(port):
        print("emu_scen: port output size mismatch (%d of %d)" % (p, len(port)))
        mism += 1
    if canary:
        print("emu_scen: canary: %d mismatches / %d cases" % (mism, len(cases)))
        return 0 if mism else 1
    allins = set(range(LO, HI, 4))
    missing = sorted(allins - cov - DEAD)
    dead_hit = sorted(DEAD & cov)
    print("emu_scen: coverage %d / %d instructions (%d proven dead), missing %s, dead reached %s" %
          (len(cov & allins), len(allins), len(DEAD), [hex(x) for x in missing[:8]], [hex(x) for x in dead_hit[:4]]))
    if low:
        print("emu_scen: reads below 0x1000: %s" % [hex(x) for x in low[:4]])
    print("emu_scen: %d cases, %d mismatches" % (len(cases), mism))
    return 1 if mism or missing or dead_hit or low else 0


if __name__ == "__main__":
    sys.exit(main())
