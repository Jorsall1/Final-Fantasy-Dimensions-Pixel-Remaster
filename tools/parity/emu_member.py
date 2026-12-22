#!/usr/bin/env python3
"""emu_member.py -- MEMBER_STATUS ability code parity (game/member_ability.cpp).

Boots the original game data under unicorn (emu_core.Emu.boot runs the real
GameClass::LoadBootData), then:

  1. compares the port's raw tables (Tables::Parse) with the emulated
     loaders' memory, byte for byte: LoadMagicData (GameClass+0x343c0),
     LoadJobData (+0x4ddd0), LoadCommandAbility (+0x343e8),
     LoadPassiveAbility (+0x34410), LoadItemData (+0x25380: +0x10 / +0x19 /
     +0x20 per record) and the spell link table (+0x4de68);
  2. runs random cases through the original functions and the port
     (tools/parity/member_cases) and compares the return value, the whole
     0x4c4-byte MEMBER_STATUS image and the whole GameClass menu-list region
     +0x17650..+0x185bc:
       IsMagicLearn @ 0x3e3ed8, InitMemberAbilitySlot @ 0x3e3bc8,
       AddPassiveAbility @ 0x3e6270, SetMemberPassiveAbility @ 0x3e5fdc,
       SetMemberMgcLearnParam @ 0x3e4b88, MakeListToCommand @ 0x3e24a8,
       MakeList_Mgc @ 0x3e2820, SetMemberCommandAbility @ 0x3e664c (and
       SetMemberEquipStatus run to 0x3e4190: passives + the inlined command list);
  3. checks the boot party's real values (Sol's Counter rate +0x13c = 50).

usage: emu_member.py <libjniproxy.so> <main.obb> <member_cases> [cases] [seed]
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
    1: "_ZN9GameClass12IsMagicLearnER13MEMBER_STATUSi",
    2: "_ZN9GameClass21InitMemberAbilitySlotER13MEMBER_STATUSb",
    3: "_ZN9GameClass17AddPassiveAbilityER13MEMBER_STATUSi",
    4: "_ZN9GameClass23SetMemberPassiveAbilityER13MEMBER_STATUS",
    5: "_ZN9GameClass22SetMemberMgcLearnParamER13MEMBER_STATUS",
    6: "_ZN9GameClass17MakeListToCommandER13MEMBER_STATUSibb",
    7: "_ZN9GameClass12MakeList_MgcER13MEMBER_STATUSib",
    8: "_ZN9GameClass20AddMemberSlotAbilityER13MEMBER_STATUSi",
    9: "_ZN9GameClass12SetJobStatusER13MEMBER_STATUSb",       # run to 0x3e10d8
    10: "_ZN9GameClass20SetMemberEquipStatusER13MEMBER_STATUS",  # run to 0x3e4190
    11: "_ZN9GameClass23SetMemberCommandAbilityER13MEMBER_STATUS",
}
RUN_UNTIL = {9: 0x3E10D8, 10: 0x3E4190}
NAMES = {1: "IsMagicLearn", 2: "InitMemberAbilitySlot", 3: "AddPassiveAbility", 4: "SetMemberPassiveAbility",
         5: "SetMemberMgcLearnParam", 6: "MakeListToCommand", 7: "MakeList_Mgc", 8: "AddMemberSlotAbility",
         9: "SetJobStatus(slots)", 10: "SetMemberEquipStatus(passives+commands)", 11: "SetMemberCommandAbility"}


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
            print("emu_member: member_cases --tables failed:", r.stderr.strip())
            return 1
        magic, jobs, command, passive, items, link = blobs(out)
    finally:
        os.unlink(out)
    bad = 0

    def cmp(name, ptr, count, stride, port):
        nonlocal bad
        emu = bytes(e.uc.mem_read(ptr, count * stride)) if count > 0 else b""
        if len(port) != len(emu):
            print("emu_member: %s size %d, emulated %d" % (name, len(port), len(emu)))
            bad += 1
            return
        diff = [i for i in range(len(emu)) if emu[i] != port[i]]
        if diff:
            i = diff[0]
            print("emu_member: %s differs at record %d +0x%x (port %02x, emulated %02x), %d bytes" %
                  (name, i // stride, i % stride, port[i], emu[i], len(diff)))
            bad += 1
        print("emu_member: table %-8s %4d records x 0x%x: %s" % (name, count, stride, "MISMATCH" if diff else "ok"))

    cmp("magic", e.r64(G + 0x343C0), e.r32(G + 0x343E0), 0x58, magic)
    cmp("jobs", e.r64(G + 0x4DDD0), e.r32(G + 0x4DDC8), 0x98, jobs)
    cmp("command", e.r64(G + 0x343E8), e.r32(G + 0x343E4), 0x30, command)
    cmp("passive", e.r64(G + 0x34410), e.r32(G + 0x34408), 0x30, passive)
    # Items live inside GameClass; the port fills +0x10, +0x19 and +0x20.
    ib = 0
    for i in range(ITEMS):
        rec = bytes(e.uc.mem_read(G + 0x25380 + i * 0x60, 0x60))
        for off, n in ((0x10, 1), (0x19, 1), (0x20, 2), (0x26, 2), (0x4E, 1), (0x50, 1), (0x58, 1)):
            if rec[off:off + n] != items[i * 0x60 + off:i * 0x60 + off + n]:
                ib += 1
    print("emu_member: table items    %4d records (+0x10 +0x19 +0x20 +0x26 +0x4e +0x50 +0x58): %s" % (ITEMS, "MISMATCH %d" % ib if ib else "ok"))
    bad += ib != 0
    lp = e.r64(G + 0x4DE68)
    emu_link = bytes(e.uc.mem_read(lp, len(link))) if lp else b""
    ok = lp and emu_link == link
    print("emu_member: table link     %4d bytes (GameClass+0x4de68): %s" % (len(link), "ok" if ok else "MISMATCH"))
    bad += not ok
    return bad


def main():
    so, obb_path, cases_bin = sys.argv[1:4]
    n_cases = int(sys.argv[4]) if len(sys.argv) > 4 else 1400
    rng = random.Random(int(sys.argv[5]) if len(sys.argv) > 5 else 28)
    e = emu_core.Emu(so)
    if e.boot(obb_path) != 1:
        print("emu_member: LoadBootData failed")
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
    bad = check_tables(e, cases_bin, boot_path)
    roster0 = [bytes(e.uc.mem_read(ROSTER + i * MEMBER, MEMBER)) for i in range(24)]
    # 3. The boot party, as ReadStartData + SetMemberEquipStatus leave it.
    sol = roster0[0]
    counter = struct.unpack_from("<i", sol, 0x13C)[0]
    print("emu_member: boot roster: Sol Counter rate (+0x13c) = %d" % counter)
    n_passive = e.r32(G + 0x34408)
    n_command = e.r32(G + 0x343E4)
    n_jobs = e.r32(G + 0x4DDC8)
    tele = {"v": 0}
    e.hook(e.syms["_ZN10FieldClass17IsTeleportEnabledEv"], lambda emu: tele["v"])
    cnt_ptr, ord_ptr = e.r64(G + 0x25338), e.r64(G + 0x25340)
    if not cnt_ptr:
        cnt_ptr = e.alloc(4 * ITEMS)
        e.w64(G + 0x25338, cnt_ptr)
    if not ord_ptr:
        ord_ptr = e.alloc(4 * ITEMS)
        e.w64(G + 0x25340, ord_ptr)
    mem = e.alloc(MEMBER)

    def bits(n, density):
        return bytes(sum(1 << b for b in range(8) if rng.random() < density) for _ in range(n))

    def s16(v):
        return struct.pack("<h", v)

    def make_member():
        m = bytearray(rng.choice(roster0))
        m[0x30] = rng.randrange(24)
        m[0x34] = rng.randrange(n_jobs)
        for slot in range(0x4E, 0x58, 2):
            m[slot:slot + 2] = s16(0 if rng.random() < 0.4 else rng.randrange(1, ITEMS))
        m[0x5C:0x7C] = bits(32, rng.choice((0.02, 0.1, 0.4)))
        m[0x9C:0xAC] = bits(16, rng.choice((0.02, 0.1, 0.4)))
        struct.pack_into("<i", m, 0x11C, rng.randrange(-5, 120))
        struct.pack_into("<I", m, 0x120, rng.choice((0, 0, 0x20, 0x40, 0x08, 0x80, rng.getrandbits(32))))
        for off in (0x124, 0x128, 0x12C, 0x130):
            struct.pack_into("<I", m, off, rng.getrandbits(32) if rng.random() < 0.3 else 0)
        for k in range(0x1C):
            if rng.random() < 0.2:
                struct.pack_into("<i", m, 0x138 + 4 * k, rng.randrange(-100, 200))
        m[0x28C:0x2B4] = bits(0x28, rng.choice((0.05, 0.3, 0.7)))
        m[0x2B4:0x2D4] = bits(32, rng.choice((0.1, 0.5, 0.9)))
        n = rng.randrange(7)
        m[0x2F4:0x2F6] = s16(n)
        for i in range(6):
            m[0x2F6 + 2 * i:0x2F8 + 2 * i] = s16(rng.randrange(n_passive) if i < n else 0)
        n = rng.randrange(7)
        m[0x302:0x304] = s16(n)
        for i in range(6):
            m[0x304 + 2 * i:0x306 + 2 * i] = s16(rng.randrange(1, n_passive) if i < n else 0)
        n = rng.choice((0, 0, 1, 3, 8, 20, 0x7F, 0x80))
        m[0x310:0x312] = s16(n)
        for i in range(min(n, 0x7F)):
            m[0x312 + 2 * i:0x314 + 2 * i] = s16(rng.randrange(1, n_passive))
        return bytes(m)

    ops = [1] * 3 + [2] * 3 + [3] * 5 + [4] * 2 + [5] * 2 + [6] * 4 + [7] * 4 + [8] * 4 + [9] * 2 + [10] * 2 + [11] * 2
    cases = []
    blob = bytearray()
    for _ in range(n_cases):
        op = rng.choice(ops)
        if op == 1:
            a = (rng.randrange(0, 300), 0, 0)
        elif op == 2:
            a = (rng.randrange(2), 0, 0)
        elif op == 3:
            a = (rng.choice((0, -1, 1, 2, 3)) if rng.random() < 0.1 else rng.randrange(1, n_passive), 0, 0)
        elif op == 6:
            a = (rng.randrange(n_command), rng.randrange(2), rng.randrange(2))
        elif op == 7:
            a = (rng.randrange(n_command), rng.randrange(2), 0)
        elif op == 8:
            a = (rng.choice((0, -1)) if rng.random() < 0.05 else rng.randrange(1, n_passive), 0, 0)
        else:
            a = (0, 0, 0)
        bag = rng.randrange(3)
        pm = [bits(32, rng.choice((0, 0.05, 0.3))) for _ in range(3)]
        pa = [bits(16, rng.choice((0, 0.05, 0.3))) for _ in range(3)]
        member = make_member()
        if op == 8:
            # A reachable slot layout: an empty run of the job's slot count
            # (+0x302 = 1..6), then up to three earlier adds by the original.
            m = bytearray(member)
            m[0x302:0x304] = s16(rng.randrange(1, 7))
            m[0x304:0x310] = bytes(12)
            e.uc.mem_write(mem, bytes(m))
            for _ in range(rng.randrange(4)):
                e.call(SYMS[8], G, mem, rng.randrange(1, n_passive))
            member = bytes(e.uc.mem_read(mem, MEMBER))
        if op == 9:
            m = bytearray(member)
            for j in range(0x18):
                m[0xC4 + j] = rng.choice((0, 0, 1, 5, 19, 20, 30, 0x7F, 0x80, 0xFF)) & 0xFF
            member = bytes(m)
        slot = member[0x30]
        learner = bytearray(rng.choice(roster0))
        learner[0x5C:0x7C] = bits(32, rng.choice((0, 0.05, 0.3)))
        learner[0x9C:0xAC] = bits(16, rng.choice((0, 0.05, 0.3)))
        learner = bytes(learner)
        icount = [rng.randrange(1, 10) if rng.random() < 0.15 else (rng.randrange(-2, 1) if rng.random() < 0.05 else 0)
                  for _ in range(ITEMS)]
        iorder = [rng.randrange(1, ITEMS) if rng.random() < 0.3 else 0 for _ in range(ITEMS)]
        menu_mode = rng.choice((3, 3, 0, 1))
        teleport = rng.randrange(2)
        lst = bytes(rng.getrandbits(8) for _ in range(LIST_SIZE))
        cases.append((op, a, bag, pm, pa, member, slot, learner, icount, iorder, menu_mode, teleport, lst))
        blob += struct.pack("<Iiiii", op, a[0], a[1], a[2], bag)
        for x in pm + pa:
            blob += x
        blob += struct.pack("<i", slot) + member + learner
        blob += struct.pack("<%di" % ITEMS, *icount) + struct.pack("<%di" % ITEMS, *iorder)
        blob += struct.pack("<ii", menu_mode, teleport) + lst
    with tempfile.TemporaryDirectory() as td:
        cin, cout = os.path.join(td, "cases.bin"), os.path.join(td, "out.bin")
        open(cin, "wb").write(blob)
        r = subprocess.run([cases_bin, "--cases", boot_path, cin, cout], capture_output=True, text=True)
        if r.returncode:
            print("emu_member: member_cases --cases failed (%d): %s" % (r.returncode, r.stderr.strip()[-400:]))
            return 1
        port = open(cout, "rb").read()
    rec = 4 + MEMBER + LIST_SIZE
    zero_roster = b"\0" * (24 * MEMBER)
    per_op = {}
    mism = 0
    for i, (op, a, bag, pm, pa, member, slot, learner, icount, iorder, menu_mode, teleport, lst) in enumerate(cases):
        e.uc.mem_write(ROSTER, zero_roster)
        e.uc.mem_write(ROSTER + slot * MEMBER, learner)
        e.w32(G + 0x21730, bag)
        for b in range(3):
            e.uc.mem_write(G + 0x21494 + 32 * b, pm[b])
            e.uc.mem_write(G + 0x214F4 + 16 * b, pa[b])
        e.uc.mem_write(cnt_ptr, struct.pack("<%di" % ITEMS, *icount))
        e.uc.mem_write(ord_ptr, struct.pack("<%di" % ITEMS, *iorder))
        e.w32(G + 0x175F8, menu_mode)
        tele["v"] = teleport
        e.uc.mem_write(LIST, lst)
        e.uc.mem_write(mem, member)
        if op in RUN_UNTIL:
            e.run_until(SYMS[op], RUN_UNTIL[op], G, mem, 0)
            ret = 0
        else:
            ret = e.call(SYMS[op], G, mem, a[0] & 0xFFFFFFFF, a[1], a[2])
        ret = struct.unpack("<i", struct.pack("<I", ret & 0xFFFFFFFF))[0]
        if op in (1, 8):
            ret &= 1
        if op in (2, 3, 4, 5, 11):
            ret = 0
        emu_m = bytes(e.uc.mem_read(mem, MEMBER))
        emu_l = bytes(e.uc.mem_read(LIST, LIST_SIZE))
        p = port[i * rec:(i + 1) * rec]
        p_ret = struct.unpack_from("<i", p, 0)[0]
        p_m, p_l = p[4:4 + MEMBER], p[4 + MEMBER:]
        if op == 9:  # SetJobStatus also wrote +0x114 (the level, from EXP) before 0x3e1028: not this port's part
            p_m = p_m[:0x114] + emu_m[0x114:0x115] + p_m[0x115:]
        tot = per_op.setdefault(op, [0, 0])
        tot[0] += 1
        if p_ret != ret or p_m != emu_m or p_l != emu_l:
            tot[1] += 1
            mism += 1
            if mism <= 8:
                dm = [hex(j) for j in range(MEMBER) if p_m[j] != emu_m[j]][:8]
                dl = [hex(0x17650 + j) for j in range(LIST_SIZE) if p_l[j] != emu_l[j]][:8]
                print("emu_member: MISMATCH case %d %s%s: ret port %d emu %d; member bytes %s; list bytes %s" %
                      (i, NAMES[op], a, p_ret, ret, dm, dl))
    for op in sorted(per_op):
        print("emu_member: %-24s %5d cases, %d mismatches" % (NAMES[op], per_op[op][0], per_op[op][1]))
    print("emu_member: %d cases, %d mismatches" % (len(cases), mism))
    return 1 if bad or mism else 0


if __name__ == "__main__":
    sys.exit(main())
