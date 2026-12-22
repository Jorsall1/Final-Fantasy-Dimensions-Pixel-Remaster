#!/usr/bin/env python3
"""emu_start.py -- the new game's MEMBER_STATUS records (game/start_data.cpp, Milestone 89).

Boots the original game data under unicorn (emu_core.Emu.boot: the real item / job / passive / level tables), then runs
random cases through the original functions and the port (tools/parity/start_cases), comparing the return value, the
whole roster (24 x 0x4c4), GameClass+0x1a17c (the member count), the bag / party words, the party table, the money,
the party-wide learned magic / abilities / jobs, +0x21400 (SetMemberEquipStatus's copy), the fixed stats, the menu
list block and the FieldClass::SetControlMember calls:
  1 GameClass::ReadStartData @ 0x3dffac (MtxFileManager::LoadFile served the case's chara_set.dat or NULL; the Java
    name table [GameClass+0x213e0] = the case's names; SetJobStatus / AddMemberSlotAbility / InitMemberAbilitySlot run
    for real)
  3 GameClass::AddJp @ 0x3e7024 (member 0..23, any jp; +0xbc bit 0 / +0xc0 drawn)
  2 GameClass::InitGameData @ 0x3dfc50 (MEMBER_STATUS::Init, FieldClass::SetPartyMember run for real;
    SetControlMember, SetFixScreen and the sound calls hooked) -- compared on its ability::GameState part and, since
    Milestone 90, on its other GameClass words (start::InitGameDataWords: the WORDS regions, the item bags, the bag
    pointers, SoundCtrlClass::SetVolume's and SetFixScreen's arguments; every case carries random pre-values for them
    from its own stream, field_constant.dat's +0x11e byte included).
The chara_set.dat files: the real one (every 7th case), the real one with its records' values redrawn (structure
kept), and synthetic files of 0..24 members (skip counts 0..12 or -1, signed level bytes, ids past the bit / table
limits that the original skips).

Generator constraints (both sides): member counts <= 24 (the loops run to GameClass+0x1a17c; past 24 they would walk
into the party table: chara_set.dat has 21); job ids, equipment ids and set-ability ids stay inside their tables (the
original reads whatever follows them); learned-ability ids >= -500 and spell ids >= -32 (a negative id sets a bit
before +0x9c / +0x5c: kept inside the spell bits / +0x58, not the equipment ids SetJobStatus then reads); names < 0x30 bytes (__strcpy_chk); the level index stays inside the level table.
Proven dead: ReadStartData's NULL-reader branches (the reader's data pointer GameClass+0x34448 is the loaded file from
0x3e0044 / 0x3e04b4 on and no callee writes it) and the __stack_chk_fail call.

usage: emu_start.py <libjniproxy.so> <main.obb> <start_cases> [cases] [seed] [--canary]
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
MEMBER = 0x4C4
ROSTER = G + 0x1A180
LIST = G + 0x17650
LIST_SIZE = 0x185BC - 0x17650
NAMES = {1: "ReadStartData", 2: "InitGameData", 3: "AddJp"}
SYMS = {1: "_ZN9GameClass13ReadStartDataEv", 2: "_ZN9GameClass12InitGameDataEv", 3: "_ZN9GameClass5AddJpEii"}
# The ported ranges (coverage): ReadStartData whole; InitGameData's roster loops and party words; MEMBER_STATUS::Init.
RANGES = {"ReadStartData": [(0x3DFFAC, 0x3E0710)],
          "InitGameData": [(0x3DFC50, 0x3DFFAC)],
          "MEMBER_STATUS::Init": [(0x3AD0F0, 0x3AD168)], "AddJp": [(0x3E7024, 0x3E708C)]}
DEAD = set(range(0x3E019C, 0x3E01C0, 4)) | {0x3E0298, 0x3E029C, 0x3E0378, 0x3E037C, 0x3E0380} | \
    set(range(0x3E048C, 0x3E04A4, 4)) | {0x3E0634, 0x3E0660, 0x3E070C}


# Milestone 90: InitGameData's GameClass words outside ability::GameState (start::GameWords): their pre-values come from
# the case (a seeded stream of its own, rng90: the older draws are unchanged), both sides compare them after every op.
# FieldClass is GameClass+0x350d0. The bag pointers [GameClass+0x25338] / [+0x25340] start at GameClass (offset 0).
WORDS = [(0x169CC, 4), (0x1A130, 0x30), (0x1A170, 0xC), (0x21420, 4), (0x2172C, 3), (0x21734, 0x3C00), (0x25348, 0x10),
         (0x3447C, 4), (0x34730, 8), (0x42CE0, 4), (0x43534, 4), (0x4BBB5, 1), (0x350D0, 1), (0x350D0 + 0xC70, 0x14)]
WORDS_SIZE = sum(n for _o, n in WORDS)


def s32(v):
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v >> 31 else v


def main():
    args = [a for a in sys.argv[1:] if a != "--canary"]
    canary = "--canary" in sys.argv
    so, obb_path, cases_bin = args[:3]
    n_cases = int(args[3]) if len(args) > 3 else 2000
    rng = random.Random(int(args[4]) if len(args) > 4 else 89)
    e = emu_core.Emu(so)
    if e.boot(obb_path) != 1:
        print("emu_start: LoadBootData failed")
        return 1
    pack = obbmod.Obb(obb_path)
    boot = pack.read("boot_data.dat")
    real = pack.read("chara_set.dat")
    with tempfile.TemporaryDirectory() as td:
        bpath = os.path.join(td, "boot.dat")
        open(bpath, "wb").write(boot)
        r = subprocess.run([cases_bin, "--levels", bpath], capture_output=True, text=True)
        nlev, njob = (int(x) for x in r.stdout.split())
    npas = e.r32(G + 0x34408)
    roster0 = [bytes(e.uc.mem_read(ROSTER + i * MEMBER, MEMBER)) for i in range(24)]
    boot_open = bytes(e.uc.mem_read(G + 0x21524, 4))
    boot_fixed = [e.r32(G + 0x4DEB4 + 4 * k) for k in range(5)]
    # The real file's records (the jobs / equipment / slot ids it uses).
    o0, o1 = struct.unpack_from("<ii", real, 4)
    jobs = list(range(njob))

    def small(lo, hi):
        return rng.randrange(lo, hi + 1)

    def be16(v):
        return struct.pack(">H", v & 0xFFFF)

    def record(skip=None):
        b = bytearray()
        n = skip if skip is not None else rng.choice((0, 2, 6, 8, small(0, 12), -1))
        if n == -1:  # (skip -1: the count byte is read again as +0x31)
            b.append(0xFF)
            gen["skip_neg"] += 1
        else:
            b.append(n)
            b += bytes(rng.getrandbits(8) for _ in range(n))
            b.append(small(0, 255))
        b += bytes([small(0, 255), rng.choice(jobs), rng.choice((0, 1, 3, 10, 50, 99, small(0, 255)))])
        b += bytes(rng.choice((0, 3, 10, 20, small(0, 255))) for _ in range(7))
        b.append(rng.choice((0, 0, 1, small(0, 255))))
        for _ in range(5):
            b += be16(rng.choice((0, 0, small(1, 0x27F))))
        b.append(small(0, 255))
        for _ in range(6):
            b += be16(rng.choice((0, 0, small(1, npas - 1), small(1, npas - 1))))
        b += bytes(small(0, 255) for _ in range(6))
        return bytes(b)

    rng90 = random.Random((int(args[4]) if len(args) > 4 else 89) * 7 + 90)
    words_pre = []
    gen = {"skip_neg": 0, "ab_ids": 0, "ab_skipped": 0, "spell_skipped": 0}

    def learned(count):
        b = bytearray()
        c = rng.choice((0, 2 * count, 2 * count, small(0, 2 * count + 3), small(0, 255)))
        b.append(c)
        for _ in range(min((c + 1) // 2, count) + rng.choice((0, 0, 1))):
            n = rng.choice((0, 1, 2, small(0, 5)))
            b.append(n)
            for _k in range(n):
                v = rng.choice((small(0, 0x7F), small(0, 0x7F), small(0x80, 0x7FFF), small(-500, -1)))
                gen["ab_ids" if v <= 0x7F else "ab_skipped"] += 1
                b += be16(v)
            n2 = rng.choice((0, 1, 6, small(0, 8)))
            b.append(n2)
            for _k in range(n2):
                v = rng.choice((small(0, 0xFF), small(0, 0xFF), small(0x100, 0x7FFF), small(-32, -1)))
                gen["spell_skipped"] += v > 0xFF
                b += be16(v)
        return bytes(b)

    def synth():
        count = rng.choice((0, 1, 2, 5, 21, 24, small(0, 24)))
        head = bytes(rng.getrandbits(8) for _ in range(rng.choice((0, 4, 8))))
        s0 = struct.pack(">h", count) + b"".join(record() for _ in range(count))
        s1 = learned(count)
        off0 = 12 + len(head)
        off1 = off0 + len(s0)
        return struct.pack("<iii", 2, off0, off1) + head + s0 + s1

    def redraw():
        # The real file's records with their values redrawn (the skip bytes kept).
        p = o0
        count = struct.unpack_from(">h", real, p)[0]
        s0 = bytearray(struct.pack(">h", count))
        p += 2
        for _k in range(count):
            n = real[p]
            ln = 1 + n + 4 + 7 + 12 + 12 + 6
            s0 += record(n) if rng.random() < 0.5 else real[p:p + ln]
            p += ln
        s1 = learned(count) if rng.random() < 0.5 else real[o1:]
        return struct.pack("<iii", 2, 12, 12 + len(s0)) + bytes(s0) + s1

    def mutate(m):
        m = bytearray(m)
        for _ in range(rng.choice((0, 2, 8))):
            off = rng.choice((small(0x5C, 0xBF), small(0x114, 0x123), small(0x0, 0x2F), small(0x494, 0x4C3),
                              small(0xD8, 0xEB)))
            m[off] = rng.getrandbits(8)
        if rng.random() < 0.2:
            m[0xC4:0xD8] = bytes(small(0, 30) for _ in range(20))
        return bytes(m)

    ops = [1] * 5 + [2] * 2 + [3]
    cases = []
    blob = bytearray()
    for i in range(n_cases):
        op = rng.choice(ops)
        roster = [mutate(roster0[k]) for k in range(24)]
        count = rng.choice((21, 21, 24, 0, small(0, 24)))
        w = [rng.choice((99, 99, small(0, 98))), rng.choice((0, 99, small(0, 255))),
             rng.choice((0, 0, small(-1, 23))), rng.choice((-1, small(-1, 23))), small(0, 2), small(0, 2)]
        file = None
        if op == 3:
            w[2] = small(0, 23)
            w[3] = rng.choice((0, 1, 5, 50, 255, 300, -1, -300, small(-0x80000000, 0x7FFFFFFF)))
            m = bytearray(roster[w[2]])
            m[0xBC] = rng.choice((0, 1, 2, 3, small(0, 255)))
            m[0xC0:0xC4] = struct.pack("<i", rng.choice((0, 10, 255, small(-300, 600), small(-0x80000000, 0x7FFFFFFF))))
            roster[w[2]] = bytes(m)
        if op == 1:
            r_ = rng.random()
            file = real if i % 7 == 0 else (None if r_ < 0.05 else (redraw() if r_ < 0.5 else synth()))
            # The level index MIN(cap, MAX(1, b) - 1) must stay inside the table.
            if w[0] >= nlev:
                w[0] = nlev - 1
        bag = small(0, 2)
        party = small(0, 2)
        slots = list(range(24))
        rng.shuffle(slots)
        slots = [s if rng.random() < 0.8 else -1 for s in slots]
        money = [small(0, 99999), small(0, 9), small(0, 99999)]
        pm = [bytes(rng.getrandbits(8) if rng.random() < 0.1 else 0 for _ in range(32)) for _ in range(3)]
        pa = [bytes(rng.getrandbits(8) if rng.random() < 0.1 else 0 for _ in range(16)) for _ in range(3)]
        job_open = boot_open if rng.random() < 0.5 else bytes(rng.getrandbits(8) for _ in range(4))
        stat_base = [small(-10, 300) for _ in range(8)]
        fixed = boot_fixed if rng.random() < 0.5 else [small(0, 400) for _ in range(5)]
        lst = bytes(rng.getrandbits(8) if rng.random() < 0.05 else 0 for _ in range(LIST_SIZE))
        names = [bytes(rng.choice(b"abcdefghijklmnopqrstuvwxyz ") for _ in range(rng.choice((0, 3, 5, small(0, 0x2F)))))
                 for _ in range(24)]
        cases.append((op, w, count, bag, party, slots, money, pm, pa, job_open, stat_base, fixed, roster, lst, names,
                       file))
        blob += struct.pack("<8i", op, *w[:2], *w[2:], count)
        blob += struct.pack("<ii", bag, party) + struct.pack("<24i", *slots) + struct.pack("<3i", *money)
        for x in pm + pa:
            blob += x
        blob += job_open + struct.pack("<8i", *stat_base) + struct.pack("<5i", *fixed)
        for m in roster:
            blob += m
        blob += lst
        for n in names:
            blob += n + bytes(0x30 - len(n))
        if file is None:
            blob += struct.pack("<I", 0xFFFFFFFF)
        else:
            blob += struct.pack("<I", len(file)) + file
        fbyte = rng90.getrandbits(8)
        pre = bytearray()
        for _o, n in WORDS:
            if n > 64:  # (the bags: sparse)
                pre += bytes(rng90.getrandbits(8) if rng90.random() < 0.02 else 0 for _ in range(n))
            else:
                pre += bytes(rng90.getrandbits(8) for _ in range(n))
        words_pre.append((fbyte, bytes(pre)))
        blob += struct.pack("<i", fbyte) + pre
    with tempfile.TemporaryDirectory() as td:
        bpath, cin, cout = os.path.join(td, "boot.dat"), os.path.join(td, "c.bin"), os.path.join(td, "o.bin")
        open(bpath, "wb").write(boot)
        open(cin, "wb").write(blob)
        r = subprocess.run([cases_bin] + (["--canary"] if canary else []) + [bpath, cin, cout], capture_output=True,
                           text=True)
        if r.returncode:
            print("emu_start: start_cases failed (%d): %s" % (r.returncode, r.stderr.strip()[-300:]))
            return 1
        port = open(cout, "rb").read()

    cov = set()
    for rl in RANGES.values():
        for lo, hi in rl:
            e.uc.hook_add(UC_HOOK_CODE, lambda uc, ad, s, _: cov.add(ad), begin=lo, end=hi - 4)
            e.uc.ctl_remove_cache(lo, hi)
    low = []
    e.uc.hook_add(UC_HOOK_MEM_READ, lambda uc, acc, ad, s, v, _: low.append(ad), begin=0, end=0xFFF)
    st = {"file": None, "calls": 0, "last": -99, "fix": [], "vol": []}

    def load_file(emu):
        from unicorn.arm64_const import UC_ARM64_REG_X1
        f = st["file"]
        if f is None:
            e.uc.reg_write(UC_ARM64_REG_X1, 0)
            return 0
        ptr = e.alloc(len(f) + 16, f + bytes(16))
        e.uc.reg_write(UC_ARM64_REG_X1, len(f))
        return ptr

    def control(emu):
        st["calls"] += 1
        st["last"] = s32(emu.arg(1))
        return 0
    e.hook(e.syms["_ZN14MtxFileManager8LoadFileEPKc"], load_file)
    e.hook(e.syms["_ZN10FieldClass16SetControlMemberEi"], control)
    def fix_screen(emu):
        st["fix"].append(emu.arg(0) & 0xFF)
        return 0

    def set_volume(emu):
        st["vol"].append(s32(emu.arg(1)))
        return 0
    e.hook(e.syms["_Z12SetFixScreenb"], fix_screen)
    e.hook(e.syms["_ZN14SoundCtrlClass9SetVolumeEi"], set_volume)
    # (InitGameData's [[g_pGame]] (x22: the GOT slot 0x45ca58) is this GameClass)
    assert e.r64(e.r64(e.r64(0x45CA58))) == G, "g_pGame is not GameClass"
    FCONST = e.r64(G + 0x4DE88)
    if FCONST == 0:
        FCONST = e.alloc(0x200)
        e.w64(G + 0x4DE88, FCONST)
    name_tbl = e.r64(G + 0x213E0)
    name_buf = [e.alloc(0x30) for _ in range(24)]
    for k in range(24):
        e.w64(name_tbl + 8 * k, name_buf[k])
    heap0 = e.heap
    rec = 4 * 4 + 4 * 24 + 4 * 3 + 96 + 48 + 4 + 4 * 8 + 4 * 5 + 24 * MEMBER + LIST_SIZE + 8 + WORDS_SIZE + 16 + 20
    mism = 0
    per = {}
    paths = {"real": 0, "null": 0, "synthetic": 0, "control": 0}
    for i, (op, w, count, bag, party, slots, money, pm, pa, job_open, stat_base, fixed, roster, lst, names,
            file) in enumerate(cases):
        e.heap = heap0
        e.w32(G + 0x1A0C0, w[0])
        e.uc.mem_write(G + 0x1A0C8, bytes([w[1] & 0xFF]))
        e.w32(G + 0x1A0D4, w[2])
        e.w32(G + 0x1A0D8, w[3])
        e.w32(G + 0x1A0DC, w[4])
        e.w32(G + 0x1A0E0, w[5])
        e.w32(G + 0x1A17C, count)
        e.w32(G + 0x21730, bag)
        e.w32(G + 0x21424, party)
        e.uc.mem_write(G + 0x21428, struct.pack("<24i", *slots))
        e.uc.mem_write(G + 0x21488, struct.pack("<3i", *money))
        for b in range(3):
            e.uc.mem_write(G + 0x21494 + 32 * b, pm[b])
            e.uc.mem_write(G + 0x214F4 + 16 * b, pa[b])
        e.uc.mem_write(G + 0x21524, job_open)
        e.uc.mem_write(G + 0x21400, struct.pack("<8i", *stat_base))
        e.uc.mem_write(G + 0x4DEB4, struct.pack("<5i", *fixed))
        e.uc.mem_write(ROSTER, b"".join(roster))
        e.uc.mem_write(LIST, lst)
        for k in range(24):
            e.uc.mem_write(name_buf[k], names[k] + b"\0")
        fbyte, pre = words_pre[i]
        e.uc.mem_write(FCONST + 0x11E, bytes([fbyte]))
        p = 0
        for off, n in WORDS:
            e.uc.mem_write(G + off, pre[p:p + n])
            p += n
        e.w64(G + 0x25338, G)
        e.w64(G + 0x25340, G)
        st.update(file=file, calls=0, last=-99, fix=[], vol=[])
        try:
            ret = e.call(SYMS[op], G, w[2] & 0xFFFFFFFF, w[3] & 0xFFFFFFFF) if op == 3 else e.call(SYMS[op], G)
        except Exception as ex:
            from unicorn.arm64_const import UC_ARM64_REG_PC
            print("emu_start: case %d %s: %s at pc 0x%x" % (i, NAMES[op], ex, e.uc.reg_read(UC_ARM64_REG_PC)))
            from unicorn.arm64_const import UC_ARM64_REG_X8, UC_ARM64_REG_X19, UC_ARM64_REG_X20
            print("  x8 %x x19 %x x20 %x" % tuple(e.uc.reg_read(r) for r in (UC_ARM64_REG_X8, UC_ARM64_REG_X19, UC_ARM64_REG_X20)))
            from unicorn.arm64_const import UC_ARM64_REG_LR
            print("  m3 equip", bytes(e.uc.mem_read(ROSTER + 3 * MEMBER + 0x4E, 10)).hex(), "pre", roster[3][0x4E:0x58].hex(),
                  "lr %x" % e.uc.reg_read(UC_ARM64_REG_LR), "reader pos", e.r32(G + 0x34450))
            if os.environ.get("EMU_DBG"):
                open("/tmp/m89/bad.dat", "wb").write(file or b"")
            return 1
        ret = ret & 1 if op in (1, 3) else 0
        emu = struct.pack("<4i", ret, e.r32(G + 0x1A17C), e.r32(G + 0x21730), e.r32(G + 0x21424)) + \
            bytes(e.uc.mem_read(G + 0x21428, 4 * 27)) + bytes(e.uc.mem_read(G + 0x21494, 96)) + \
            bytes(e.uc.mem_read(G + 0x214F4, 48)) + bytes(e.uc.mem_read(G + 0x21524, 4)) + \
            bytes(e.uc.mem_read(G + 0x21400, 32)) + bytes(e.uc.mem_read(G + 0x4DEB4, 20)) + \
            bytes(e.uc.mem_read(ROSTER, 24 * MEMBER)) + bytes(e.uc.mem_read(LIST, LIST_SIZE)) + \
            struct.pack("<2i", st["calls"], st["last"]) + \
            b"".join(bytes(e.uc.mem_read(G + off, n)) for off, n in WORDS) + \
            struct.pack("<2q", e.r64(G + 0x25338) - G, e.r64(G + 0x25340) - G) + \
            struct.pack("<5i", len(st["vol"]), *(st["vol"] + [0, 0])[:2], len(st["fix"]), (st["fix"] + [0])[0])
        q = port[i * rec:(i + 1) * rec]
        t = per.setdefault(op, [0, 0])
        t[0] += 1
        if op == 1:
            paths["real" if file == real else ("null" if file is None else "synthetic")] += 1
        paths["control"] += st["calls"]
        if q != emu:
            t[1] += 1
            mism += 1
            if mism <= 6 and not canary:
                diff = [j for j in range(rec) if q[j] != emu[j]][:12]
                base = 4 * 4 + 4 * 27 + 96 + 48 + 4 + 32 + 20
                where = [("m%d+0x%x" % ((j - base) // MEMBER, (j - base) % MEMBER)) if base <= j < base + 24 * MEMBER
                         else j for j in diff]
                print("emu_start: MISMATCH case %d %s: ret port %d emu %d; bytes %s" %
                      (i, NAMES[op], struct.unpack_from("<i", q)[0], ret, where))
    if canary:
        print("emu_start: canary: %d mismatches / %d cases" % (mism, len(cases)))
        return 0 if mism else 1
    bad = 0
    for name, rl in RANGES.items():
        allins = set()
        for lo, hi in rl:
            allins |= set(range(lo, hi, 4))
        miss = sorted(allins - cov - DEAD)
        print("emu_start: coverage %-20s %d / %d (%d proven dead)%s" %
              (name, len(allins & cov), len(allins), len(allins & DEAD),
               (", missing " + str([hex(x) for x in miss[:40]])) if miss else ""))
        bad += bool(miss)
    for op in sorted(per):
        print("emu_start: %-14s %5d cases, %d mismatches" % (NAMES[op], per[op][0], per[op][1]))
    print("emu_start: paths %s, generated %s" % (paths, gen))
    if low:
        print("emu_start: reads below 0x1000: %s" % [hex(x) for x in low[:4]])
    print("emu_start: %d cases, %d mismatches" % (len(cases), mism))
    return 1 if mism or bad or low or len(per) < len(NAMES) else 0


if __name__ == "__main__":
    sys.exit(main())
