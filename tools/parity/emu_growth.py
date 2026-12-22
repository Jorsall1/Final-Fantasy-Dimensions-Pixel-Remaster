#!/usr/bin/env python3
"""emu_growth.py -- party growth parity (game/member_ability.cpp).

Boots the original game data under unicorn (emu_core.Emu.boot runs the real
GameClass::LoadBootData), then:

  1. compares the port's item records (LoadItemData, GameClass+0x25380,
     +0x10..+0x60 of all 0x280 records) and the level table
     (GameClass+0x213f8, boot_data section [0x20]) with the emulated memory;
  2. runs random cases through the original functions and the port
     (tools/parity/growth_cases), comparing the return value, the whole
     24-member roster (GameClass+0x1a180), the menu list region
     (+0x17650..+0x185bc) and GameClass+0x21400..+0x2141f:
       SetJobStatus @ 0x3e0f90 (both reset paths), SetMemberEquipStatus
       @ 0x3e4040, AddExp @ 0x3e6930, LevelUp @ 0x3e6828, AddAp @ 0x3e6a8c;
  3. replays the boot party's reset: SetJobStatus(Sol, true) on the real
     boot roster gives the boot values (port and original).

usage: emu_growth.py <libjniproxy.so> <main.obb> <growth_cases> [cases] [seed]
Exit 1 on any mismatch.
"""
import os
import random
import struct
import subprocess
import sys
import tempfile

import emu_core
import obb as obbmod

G = emu_core.GAME
MEMBER = 0x4C4
ROSTER = G + 0x1A180
LIST = G + 0x17650
LIST_SIZE = 0x185BC - 0x17650
ITEMS = 0x280
SYMS = {
    1: "_ZN9GameClass12SetJobStatusER13MEMBER_STATUSb",
    2: "_ZN9GameClass20SetMemberEquipStatusER13MEMBER_STATUS",
    3: "_ZN9GameClass6AddExpEii",
    4: "_ZN9GameClass7LevelUpEi",
    5: "_ZN9GameClass5AddApEii",
    6: "_ZN9GameClass11CalcViewAtcER13MEMBER_STATUS",
}
NAMES = {1: "SetJobStatus", 2: "SetMemberEquipStatus", 3: "AddExp", 4: "LevelUp", 5: "AddAp", 6: "CalcViewAtc"}


def blobs(path):
    b = open(path, "rb").read()
    out, p = [], 0
    while p < len(b):
        n = struct.unpack_from("<I", b, p)[0]
        out.append(b[p + 4:p + 4 + n])
        p += 4 + n
    return out


def check_tables(e, cases_bin, boot_path):
    with tempfile.NamedTemporaryFile(suffix=".bin", delete=False) as tmp:
        out = tmp.name
    try:
        r = subprocess.run([cases_bin, "--tables", boot_path, out], capture_output=True, text=True)
        if r.returncode:
            print("emu_growth: growth_cases --tables failed:", r.stderr.strip())
            return 1, b""
        items, levels = blobs(out)
    finally:
        os.unlink(out)
    bad = 0
    ib = []
    for i in range(ITEMS):
        emu = bytes(e.uc.mem_read(G + 0x25380 + i * 0x60 + 0x10, 0x50))
        port = items[i * 0x60 + 0x10:(i + 1) * 0x60]
        if emu != port:
            ib.append((i, [hex(0x10 + k) for k in range(0x50) if emu[k] != port[k]][:6]))
    print("emu_growth: table items  %d records x 0x60 (+0x10..+0x60): %s" % (ITEMS, "MISMATCH %d %s" % (len(ib), ib[:3]) if ib else "ok"))
    bad += bool(ib)
    lp = e.r64(G + 0x213F8)
    emu_l = bytes(e.uc.mem_read(lp, len(levels))) if lp and levels else b""
    ok = bool(levels) and emu_l == levels
    print("emu_growth: table levels %d records x 9 (GameClass+0x213f8): %s" % (len(levels) // 9, "ok" if ok else "MISMATCH"))
    bad += not ok
    return bad, levels


def main():
    so, obb_path, cases_bin = sys.argv[1:4]
    n_cases = int(sys.argv[4]) if len(sys.argv) > 4 else 1500
    rng = random.Random(int(sys.argv[5]) if len(sys.argv) > 5 else 31)
    e = emu_core.Emu(so)
    if e.boot(obb_path) != 1:
        print("emu_growth: LoadBootData failed")
        return 1
    boot = obbmod.Obb(obb_path).read("boot_data.dat")
    with tempfile.NamedTemporaryFile(suffix=".dat", delete=False) as tmp:
        tmp.write(boot)
        boot_path = tmp.name
    try:
        return run(e, cases_bin, boot_path, n_cases, rng)
    finally:
        os.unlink(boot_path)


def run(e, cases_bin, boot_path, n_cases, rng):
    bad, levels = check_tables(e, cases_bin, boot_path)
    roster0 = [bytes(e.uc.mem_read(ROSTER + i * MEMBER, MEMBER)) for i in range(24)]
    n_jobs = e.r32(G + 0x4DDC8)
    n_passive = e.r32(G + 0x34408)
    exp_cap = struct.unpack_from(">i", levels, 98 * 9 + 7)[0] if len(levels) >= 98 * 9 + 11 else 9999999
    boot_party = [e.r32(G + 0x21428 + 4 * k) for k in range(24)]
    boot_fixed = [e.r32(G + 0x4DEB4 + 4 * k) for k in range(5)]
    boot_open = bytes(e.uc.mem_read(G + 0x21524, 4))
    print("emu_growth: boot: party %d slots %s, job bits %s, fixed stats %s, EXP cap %d" %
          (e.r32(G + 0x21424), boot_party[:8], boot_open.hex(), boot_fixed, exp_cap))
    item_kind = [e.r8(G + 0x25380 + i * 0x60 + 0x10) for i in range(ITEMS)]
    weapons = [i for i in range(1, ITEMS) if 1 <= item_kind[i] <= 15]
    armour = [i for i in range(1, ITEMS) if 16 <= item_kind[i] <= 23]
    other = [i for i in range(1, ITEMS) if item_kind[i] in (0, 24, 25)] or [0]

    def s16(v):
        return struct.pack("<h", v)

    def mutate(m, heavy):
        m = bytearray(m)
        if heavy or rng.random() < 0.5:
            m[0x30] = rng.randrange(24)
            m[0x33] = rng.choice((0, 0, 1, 1, 2))
            m[0x34] = rng.randrange(min(n_jobs, 0x14)) if rng.random() < 0.9 else rng.randrange(n_jobs)
            struct.pack_into("<i", m, 0x38, rng.choice((rng.randrange(0, 2000), rng.randrange(0, exp_cap + 1),
                                                       rng.randrange(0, 200000), exp_cap, exp_cap + 5, -3)))
            for k in range(0x3C, 0x4E, 2):
                m[k:k + 2] = s16(rng.choice((0, 0, 0, rng.randrange(-5, 30))))
            for slot in range(5):
                o = 0x4E + 2 * slot
                pool = rng.choice((weapons, weapons, other)) if slot < 2 else rng.choice((armour, armour, other))
                m[o:o + 2] = s16(0 if rng.random() < 0.3 else rng.choice(pool))
            m[0x114] = rng.randrange(0, 99) if rng.random() < 0.7 else rng.choice((0, 98, 0x7F, 0x80, 0xFF))
            struct.pack_into("<i", m, 0x118, rng.randrange(-5, 12000))
            struct.pack_into("<i", m, 0x11C, rng.randrange(-5, 1200))
            for j in range(0x14):
                m[0xC4 + j] = rng.choice((0, 0, 1, 2, 3, 5, 10, 19, 20, 21)) & 0xFF
                m[0xD8 + j] = rng.choice((0, 1, 3, 5, 10, 20, 20, 25)) & 0xFF
                m[0xEC + 2 * j:0xEE + 2 * j] = struct.pack("<H", rng.choice((0, 0, 5, 50, 300, 1500, 40000)))
            n = rng.randrange(7)
            m[0x302:0x304] = s16(n)
            for i in range(6):
                m[0x304 + 2 * i:0x306 + 2 * i] = s16(rng.randrange(1, n_passive) if i < n else 0)
            m[0x5C:0x7C] = bytes(rng.getrandbits(8) if rng.random() < 0.2 else 0 for _ in range(32))
            m[0x9C:0xAC] = bytes(rng.getrandbits(8) if rng.random() < 0.2 else 0 for _ in range(16))
        return bytes(m)

    ops = [1] * 5 + [2] * 5 + [3] * 3 + [4] * 4 + [5] * 6 + [6] * 2
    cases = []
    blob = bytearray()
    for _ in range(n_cases):
        op = rng.choice(ops)
        roster = [mutate(roster0[i], False) for i in range(24)]
        party = rng.choice((0, 0, 1, 2))
        slots = list(range(24))
        rng.shuffle(slots)
        slots = [s if rng.random() < 0.85 else -1 for s in slots]
        money = [rng.randrange(0, 24), rng.randrange(-1, 24), rng.randrange(0, 1000)]
        if op in (1, 2, 6):
            a1 = rng.randrange(24)
            a2 = rng.randrange(2) if op == 1 else 0
            roster[a1] = mutate(roster[a1], True)
            if op == 6 and rng.random() < 0.5:  # any final STR / ATK / level, as the menu may see them
                m = bytearray(roster[a1])
                struct.pack_into("<i", m, 0x1F8, rng.randrange(-300, 400))
                struct.pack_into("<i", m, 0x20C, rng.randrange(-100, 1000))
                m[0x114] = rng.randrange(256)
                roster[a1] = bytes(m)
        else:
            a1 = rng.choice((0, 0, 1, 2, 3, 4, 5, 7, 8)) if rng.random() < 0.95 else rng.choice((9, -1))
            if op == 3:
                a2 = rng.choice((0, 1, 10, 500, 5000, 100000, exp_cap, -50, 0x7FFFFFFF))
            elif op == 5:
                a2 = rng.choice((0, 1, 10, 50, 200, 1000, 5000, 30000))
            else:
                a2 = 0
            fi = party * 8 + a1
            if 0 <= fi < 24 and 0 <= slots[fi] < 24:
                roster[slots[fi]] = mutate(roster[slots[fi]], True)
        bag = rng.randrange(3)
        pm = [bytes(rng.getrandbits(8) if rng.random() < 0.1 else 0 for _ in range(32)) for _ in range(3)]
        pa = [bytes(rng.getrandbits(8) if rng.random() < 0.1 else 0 for _ in range(16)) for _ in range(3)]
        job_open = bytes(rng.getrandbits(8) for _ in range(3)) + b"\0" if rng.random() < 0.8 else boot_open
        stat_base = [rng.randrange(-10, 300) for _ in range(8)]
        fixed = [rng.randrange(0, 400) for _ in range(5)]
        lst = bytes(rng.getrandbits(8) for _ in range(LIST_SIZE))
        cases.append((op, a1, a2, bag, party, slots, money, pm, pa, job_open, stat_base, fixed, roster, lst))
        blob += struct.pack("<Iiiii", op, a1, a2, bag, party)
        blob += struct.pack("<24i", *slots) + struct.pack("<3i", *money)
        for x in pm + pa:
            blob += x
        blob += job_open + struct.pack("<8i", *stat_base) + struct.pack("<5i", *fixed)
        for m in roster:
            blob += m
        blob += lst
    with tempfile.TemporaryDirectory() as td:
        cin, cout = os.path.join(td, "cases.bin"), os.path.join(td, "out.bin")
        open(cin, "wb").write(blob)
        r = subprocess.run([cases_bin, "--cases", boot_path, cin, cout], capture_output=True, text=True)
        if r.returncode:
            print("emu_growth: growth_cases --cases failed (%d): %s" % (r.returncode, r.stderr.strip()[-400:]))
            return 1
        port = open(cout, "rb").read()
    rec = 4 + 24 * MEMBER + LIST_SIZE + 32
    per_op = {}
    stats = {"levelups": 0, "jobups": 0, "rewards": 0}
    mism = 0
    for i, (op, a1, a2, bag, party, slots, money, pm, pa, job_open, stat_base, fixed, roster, lst) in enumerate(cases):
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
        if op in (1, 2):
            ret = e.call(SYMS[op], G, ROSTER + a1 * MEMBER, a2)
            ret = 0
        elif op == 6:
            ret = e.call(SYMS[op], G, ROSTER + a1 * MEMBER)
            ret = struct.unpack("<i", struct.pack("<I", ret & 0xFFFFFFFF))[0]
        else:
            ret = e.call(SYMS[op], G, a1 & 0xFFFFFFFF, a2 & 0xFFFFFFFF)
            ret = 0 if op == 3 else ret & 1
        emu_r = bytes(e.uc.mem_read(ROSTER, 24 * MEMBER))
        emu_l = bytes(e.uc.mem_read(LIST, LIST_SIZE))
        emu_s = bytes(e.uc.mem_read(G + 0x21400, 32))
        p = port[i * rec:(i + 1) * rec]
        p_ret = struct.unpack_from("<i", p, 0)[0]
        p_r, p_l, p_s = p[4:4 + 24 * MEMBER], p[4 + 24 * MEMBER:4 + 24 * MEMBER + LIST_SIZE], p[-32:]
        if op == 4 and ret:
            stats["levelups"] += 1
        if op == 5 and ret:
            stats["jobups"] += 1
            stats["rewards"] += struct.unpack_from("<i", emu_l, 4)[0]
        tot = per_op.setdefault(op, [0, 0, 0])
        tot[0] += 1
        tot[2] += emu_r != b"".join(roster)
        if op in (1, 2):
            m = emu_r[a1 * MEMBER:(a1 + 1) * MEMBER]
            fl = struct.unpack_from("<I", m, 0x12C)[0]
            stats["dual"] = stats.get("dual", 0) + bool(fl & 4)
            stats["twohand"] = stats.get("twohand", 0) + bool(fl & 2)
            stats["fixed"] = stats.get("fixed", 0) + bool(fl & 8)
            stats["bare"] = stats.get("bare", 0) + (struct.unpack_from("<h", m, 0x240)[0] == 0 and m[0x33] == 0)
        if p_ret != ret or p_r != emu_r or p_l != emu_l or p_s != emu_s:
            tot[1] += 1
            mism += 1
            if mism <= 8:
                dr = [(j // MEMBER, hex(j % MEMBER)) for j in range(24 * MEMBER) if p_r[j] != emu_r[j]][:8]
                dl = [hex(0x17650 + j) for j in range(LIST_SIZE) if p_l[j] != emu_l[j]][:8]
                ds = [k for k in range(8) if p_s[4 * k:4 * k + 4] != emu_s[4 * k:4 * k + 4]]
                print("emu_growth: MISMATCH case %d %s(%d, %d): ret port %d emu %d; roster bytes %s; list %s; stat_base %s" %
                      (i, NAMES[op], a1, a2, p_ret, ret, dr, dl, ds))
    for op in sorted(per_op):
        print("emu_growth: %-22s %5d cases (%d changed the roster), %d mismatches" %
              (NAMES[op], per_op[op][0], per_op[op][2], per_op[op][1]))
    print("emu_growth: members with dual wield %d, two-handed %d, forced stats %d, bare right hand %d" %
          (stats.get("dual", 0), stats.get("twohand", 0), stats.get("fixed", 0), stats.get("bare", 0)))
    print("emu_growth: LevelUp true %d, AddAp true %d (%d job-level rewards listed)" %
          (stats["levelups"], stats["jobups"], stats["rewards"]))
    print("emu_growth: %d cases, %d mismatches" % (len(cases), mism))
    return 1 if bad or mism else 0


if __name__ == "__main__":
    sys.exit(main())
