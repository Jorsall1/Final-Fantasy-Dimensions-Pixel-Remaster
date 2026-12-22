#!/usr/bin/env python3
"""emu_party.py -- the party table parity (game/field_party.cpp, Milestone 59).

Boots the original game data under unicorn (emu_core.Emu.boot), then runs random cases through the
original functions and the port (tools/parity/party_cases) and compares the return value, the party
number (GameClass+0x21424), the 3 x 8 party slots (+0x21428), the entry bits (+0x2172c), every
member's HP / condition / row (MEMBER_STATUS +0x118 / +0x120 / +0x134; the emulator also checks that
no other roster byte changed) and the hooked callees in order (FieldClass::SetControlMember(pos),
GameClass::_sprintf's member / isEntry string):

   1 GameClass::GetPartyMemberID      @ 0x3e20e8    12 FieldClass::RemovePartyMember      @ 0x3bd278
   2 GameClass::SetPartyMemberID      @ 0x3e3390    13 FieldClass::SetPartyMember(ii)     @ 0x3bd284
   3 GameClass::GetUsePartyNumber     @ 0x3e32a4    14 FieldClass::SetPartyMember(iii)    @ 0x3bd2f4
   4 GameClass::SetUsePartyNumber     @ 0x3e32b4    15 FieldClass::GetPartyMemberFormation @ 0x3bd3c8
   5 GameClass::GetPartyMemberData    @ 0x3e3710    16 FieldClass::IsMemberExist          @ 0x3bd41c
   6 GameClass::GetControlMemberPos   @ 0x3f3314    17 FieldClass::GetMemberPosition      @ 0x3bd438
   7 GameClass::GetMemberNo           @ 0x3ea6d4    18 FieldClass::GetPartyEmptyPosition  @ 0x3bd558
   8 FieldClass::InitEntryPartyMember @ 0x3bd00c    19 FieldClass::PartyMemberAway        @ 0x3bd660
   9 FieldClass::AddEntryPartyMember  @ 0x3bd04c    20 FieldClass::IsMemberCondition      @ 0x3d0014
  10 FieldClass::SetEntryPartyMember  @ 0x3bd0c4    21 FieldClass::SetMemberCondition(*,i,b) @ 0x3d5a84
  11 FieldClass::SwapPartyMember      @ 0x3bd15c

Each op draws its cases from its own stream (seed * 1000 + op), so adding ops never shifts the others.
Inputs the original faults on are not generated: a flat slot index (party * 8 + slot) outside the
3 x 8 table (but -1, the party number before it) for the unchecked GetPartyMemberID / SetPartyMemberID, SetPartyMember(ii) /
GetPartyMemberFormation with a slot outside 0..7 holding a member (nullptr +0x134), roster indices
>= 24 stored in the party (MEMBER_STATUS outside the roster), IsMemberCondition(nullptr).
Any emulated read below 0x1000 fails the run.

usage: emu_party.py <libjniproxy.so> <main.obb> <party_cases> [cases] [seed]
EMU_CANARY=1 runs the port's canary build (party_cases --canary): it must mismatch.
EMU_MISSING=1 lists the instructions not run. Exit 1 on any mismatch.
"""
import os
import random
import struct
import subprocess
import sys
import tempfile

import emu_core
from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ
from unicorn.arm64_const import UC_ARM64_REG_PC

G = emu_core.GAME
MEMBER = 0x4C4
ROSTER = G + 0x1A180
NCALLS = 16
NAMES = {1: "GetPartyMemberID", 2: "SetPartyMemberID", 3: "GetUsePartyNumber", 4: "SetUsePartyNumber",
         5: "GetPartyMemberData", 6: "GetControlMemberPos", 7: "GetMemberNo", 8: "InitEntryPartyMember",
         9: "AddEntryPartyMember", 10: "SetEntryPartyMember", 11: "SwapPartyMember", 12: "RemovePartyMember",
         13: "SetPartyMember2", 14: "SetPartyMember3", 15: "GetPartyMemberFormation", 16: "IsMemberExist",
         17: "GetMemberPosition", 18: "GetPartyEmptyPosition", 19: "PartyMemberAway", 20: "IsMemberCondition",
         21: "SetMemberCondition"}
SYM = {1: "_ZN9GameClass16GetPartyMemberIDEi", 2: "_ZN9GameClass16SetPartyMemberIDEii",
       3: "_ZN9GameClass17GetUsePartyNumberEv", 4: "_ZN9GameClass17SetUsePartyNumberEi",
       5: "_ZN9GameClass18GetPartyMemberDataEi", 6: "_ZN9GameClass19GetControlMemberPosEv",
       7: "_ZN9GameClass11GetMemberNoEi", 8: "_ZN10FieldClass20InitEntryPartyMemberEv",
       9: "_ZN10FieldClass19AddEntryPartyMemberEi", 10: "_ZN10FieldClass19SetEntryPartyMemberEib",
       11: "_ZN10FieldClass15SwapPartyMemberEii", 12: "_ZN10FieldClass17RemovePartyMemberEi",
       13: "_ZN10FieldClass14SetPartyMemberEii", 14: "_ZN10FieldClass14SetPartyMemberEiii",
       15: "_ZN10FieldClass23GetPartyMemberFormationEi", 16: "_ZN10FieldClass13IsMemberExistEi",
       17: "_ZN10FieldClass17GetMemberPositionEi", 18: "_ZN10FieldClass21GetPartyEmptyPositionEv",
       19: "_ZN10FieldClass15PartyMemberAwayEv", 20: "_ZN10FieldClass17IsMemberConditionEP13MEMBER_STATUSi",
       21: "_ZN10FieldClass18SetMemberConditionEP13MEMBER_STATUSib"}
GAMECLASS_OPS = (1, 2, 3, 4, 5, 6, 7)
RANGES = {"GetPartyMemberID": (0x3E20E8, 0x3E210C), "SetPartyMemberID": (0x3E3390, 0x3E33B4),
          "GetUsePartyNumber": (0x3E32A4, 0x3E32B4), "SetUsePartyNumber": (0x3E32B4, 0x3E32C4),
          "GetPartyMemberData": (0x3E3710, 0x3E375C), "GetControlMemberPos": (0x3F3314, 0x3F3410),
          "GetMemberNo": (0x3EA6D4, 0x3EA7D0), "InitEntryPartyMember": (0x3BD00C, 0x3BD04C),
          "AddEntryPartyMember": (0x3BD04C, 0x3BD0C4), "SetEntryPartyMember": (0x3BD0C4, 0x3BD15C),
          "SwapPartyMember": (0x3BD15C, 0x3BD278), "RemovePartyMember": (0x3BD278, 0x3BD284),
          "SetPartyMember2": (0x3BD284, 0x3BD2F4), "SetPartyMember3": (0x3BD2F4, 0x3BD3C8),
          "GetPartyMemberFormation": (0x3BD3C8, 0x3BD41C), "IsMemberExist": (0x3BD41C, 0x3BD438),
          "GetMemberPosition": (0x3BD438, 0x3BD558), "GetPartyEmptyPosition": (0x3BD558, 0x3BD660),
          "PartyMemberAway": (0x3BD660, 0x3BD944), "IsMemberCondition": (0x3D0014, 0x3D0024),
          "SetMemberCondition": (0x3D5A84, 0x3D5ADC)}
WEIGHT = {1: 2, 2: 2, 3: 1, 4: 1, 5: 2, 6: 3, 7: 3, 8: 1, 9: 2, 10: 3, 11: 4, 12: 3, 13: 4, 14: 6, 15: 2, 16: 2,
          17: 3, 18: 3, 19: 5, 20: 2, 21: 4}


def s32(v):
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v >> 31 else v


def gen_case(rng, op):
    party = rng.choice((0, 0, 1, 2))
    # The slots: mostly distinct members (a real party), sometimes duplicates.
    members = list(range(24))
    rng.shuffle(members)
    fill = rng.choice((0.0, 0.3, 0.5, 0.7, 0.9, 1.0))
    slots = [members[k] if rng.random() < fill else -1 for k in range(24)]
    if rng.random() < 0.1:
        slots[rng.randrange(24)] = slots[rng.randrange(24)]
    entry = bytes(rng.getrandbits(8) for _ in range(3)) + b"\0"
    hp = [rng.choice((0, 0, 1, 5, 120, 9999, rng.randrange(-3, 3000))) for _ in range(24)]
    cond = [(rng.getrandbits(32) if rng.random() < 0.2 else rng.choice((0, 0, 0x40, 0x80, 0xC0, 0x2000, 0x2003F,
                                                                         0x1, 0x3C))) & 0xFFFFFFFF for _ in range(24)]
    row = [rng.choice((0, 0, 1, 1, 2, 255, rng.randrange(-5, 300))) for _ in range(24)]
    a1 = a2 = a3 = 0
    in_party = [m for m in slots[party * 8:party * 8 + 8] if m != -1]
    pick_member = lambda: (rng.choice(in_party) if in_party and rng.random() < 0.5 else rng.randrange(-1, 24))
    if op in (1, 2):
        a1 = rng.randrange(0, 8) if rng.random() < 0.8 else rng.randrange(-party * 8, 24 - party * 8)
        a2 = rng.randrange(-1, 24)
        if op == 1 and a2 < 2:  # flat index -1: the word before the table, the party number (Milestone 117: MEMBER_ENTRY, place -1)
            a1 = -1 - party * 8
    elif op == 4:
        a1 = rng.choice((0, 1, 2, rng.randrange(-5, 10), rng.getrandbits(31)))
    elif op == 5:  # (no read outside 0..7: the uxtw slot is checked first)
        a1 = rng.randrange(0, 8) if rng.random() < 0.8 else rng.choice((-1, 8, 9, 0x40000000, -0x40000000))
    elif op in (7, 16, 17):
        a1 = (slots[party * 8 + rng.randrange(8)] if rng.random() < 0.5 else pick_member()) if rng.random() < 0.9 else rng.choice((-1, 24, 99, -7))
        a1 = a1 if a1 != -1 or rng.random() < 0.3 else pick_member()
    elif op in (9, 10):
        a1 = rng.randrange(0, 24) if rng.random() < 0.85 else rng.choice((-1, 24, 25, 0x7F, -100))
        a2 = rng.choice((0, 1))
    elif op == 11:
        a1 = rng.randrange(0, 8) if rng.random() < 0.9 else rng.choice((-1, 8, 9))
        a2 = rng.randrange(0, 8) if rng.random() < 0.9 else rng.choice((-1, 8, 9))
        if rng.random() < 0.1:
            a2 = a1
    elif op == 12:
        a1 = rng.randrange(0, 8) if rng.random() < 0.9 else rng.choice((-1, 8, 9))
    elif op in (13, 15):
        a1 = rng.randrange(0, 8) if rng.random() < 0.85 else rng.randrange(-party * 8, 24 - party * 8)
        if not (0 <= a1 < 8):
            slots[party * 8 + a1] = -1  # (a member there: the original reads +0x134 of nullptr)
        a2 = pick_member() if rng.random() < 0.6 else rng.randrange(-1, 24)
    elif op == 14:
        a1 = rng.randrange(0, 8) if rng.random() < 0.9 else rng.choice((-2, -1, 8, 9))
        a2 = pick_member() if rng.random() < 0.4 else rng.randrange(-1, 24)
        a3 = rng.choice((0, 1, rng.randrange(0, 256), rng.randrange(-100, 100)))
    elif op == 19:
        if rng.random() < 0.5:  # most parties healthy: the early return
            for k in range(24):
                cond[k] &= ~0xC0
            if rng.random() < 0.5:
                cond[rng.randrange(24)] |= rng.choice((0x40, 0x80, 0xC0))
    elif op == 20:
        a1 = rng.randrange(24)
        a2 = rng.choice((0xC0, 0x80, 0x40, 1, 0x2000, rng.getrandbits(32)))
    elif op == 21:
        a1 = rng.randrange(24) if rng.random() < 0.95 else -1
        a2 = rng.choice((0xC0, 0x80, 0x40, 1, 2, 0x2000, 0x3C, rng.getrandbits(32)))
        a3 = rng.choice((0, 1))
    return op, s32(a1), s32(a2), s32(a3), party, slots, entry, hp, cond, row


def main():
    so, obb_path, cases_bin = sys.argv[1:4]
    n_cases = int(sys.argv[4]) if len(sys.argv) > 4 else 3000
    seed = int(sys.argv[5]) if len(sys.argv) > 5 else 59
    e = emu_core.Emu(so)
    if e.boot(obb_path) != 1:
        print("emu_party: LoadBootData failed")
        return 1
    only = {int(x) for x in os.environ.get("EMU_OPS", "").split(",") if x}
    tot_w = sum(WEIGHT.values())
    cases = []
    for op in sorted(WEIGHT):
        rng = random.Random(seed * 1000 + op)
        n = max(20, n_cases * WEIGHT[op] // tot_w)
        cs = [gen_case(rng, op) for _ in range(n)]
        if not only or op in only:
            cases += cs
    roster0 = bytes(e.uc.mem_read(ROSTER, 24 * MEMBER))

    state = {"calls": [], "low": None}
    field = e.alloc(0x10000)  # FieldClass (the party functions only pass `this` on)

    def ctrl(emu):
        state["calls"].append(100 + s32(emu.arg(1)))
        return 0

    def sprintf(emu):
        s = bytes(emu.uc.mem_read(emu.arg(3), 3))
        state["calls"].append(0x40000000 | ((s32(emu.arg(2)) & 0xFFFFFF) << 1) | (1 if s == b"\xe2\x97\x8b" else 0))
        return 0
    e.hook(e.syms["_ZN10FieldClass16SetControlMemberEi"], ctrl)
    e.hook(e.syms["_ZN9GameClass8_sprintfEPKcz"], sprintf)
    seen = set()

    def cov(uc, address, size, _):
        seen.add(address)
    for lo, hi in RANGES.values():
        e.uc.hook_add(UC_HOOK_CODE, cov, begin=lo, end=hi - 4)
        e.uc.ctl_remove_cache(lo, hi)

    def low(uc, access, address, size, value, _):
        if state["low"] is None:
            state["low"] = (address, uc.reg_read(UC_ARM64_REG_PC))
    e.uc.hook_add(UC_HOOK_MEM_READ, low, begin=0, end=0xFFF)

    blob = bytearray()
    for (op, a1, a2, a3, party, slots, entry, hp, cond, row) in cases:
        blob += struct.pack("<Iiiii", op, a1, a2, a3, party) + struct.pack("<24i", *slots) + entry
        for k in range(24):
            blob += struct.pack("<iIi", hp[k], cond[k], row[k])
    with tempfile.TemporaryDirectory() as td:
        cin, cout = os.path.join(td, "cases.bin"), os.path.join(td, "out.bin")
        open(cin, "wb").write(blob)
        cmd = [cases_bin] + (["--canary"] if os.environ.get("EMU_CANARY") else []) + [cin, cout]
        r = subprocess.run(cmd, capture_output=True, text=True)
        if r.returncode:
            print("emu_party: party_cases failed (%d): %s" % (r.returncode, r.stderr.strip()[-400:]))
            return 1
        port = open(cout, "rb").read()
    rec = 4 * 26 + 4 + 12 * 24 + 4 * (1 + NCALLS)
    per, cover, mism = {}, {}, 0
    for i, (op, a1, a2, a3, party, slots, entry, hp, cond, row) in enumerate(cases):
        img = bytearray(roster0)
        for k in range(24):
            struct.pack_into("<i", img, k * MEMBER + 0x118, hp[k])
            struct.pack_into("<I", img, k * MEMBER + 0x120, cond[k])
            struct.pack_into("<i", img, k * MEMBER + 0x134, row[k])
        img = bytes(img)
        e.uc.mem_write(ROSTER, img)
        e.w32(G + 0x21424, party)
        e.uc.mem_write(G + 0x21428, struct.pack("<24i", *slots))
        e.uc.mem_write(G + 0x2172C, entry)
        state["calls"] = []
        this = G if op in GAMECLASS_OPS else field
        if op in (20, 21):
            ptr = ROSTER + a1 * MEMBER if a1 >= 0 else 0
            raw = e.call(SYM[op], field, ptr, a2, a3)
        else:
            raw = e.call(SYM[op], this, a1, a2, a3)
        if op == 5:
            ret = -1 if raw == 0 else (raw - ROSTER) // MEMBER
        elif op in (16, 20):
            ret = raw & 1
        else:
            ret = s32(raw)
        if op in (2, 4, 8, 9, 10, 11, 12, 13, 14, 19, 21):
            ret = 0
        e_party = e.r32(G + 0x21424)
        e_slots = list(struct.unpack("<24i", e.uc.mem_read(G + 0x21428, 96)))
        e_entry = bytes(e.uc.mem_read(G + 0x2172C, 3)) + b"\0"
        e_img = bytes(e.uc.mem_read(ROSTER, 24 * MEMBER))
        e_fields = []
        for k in range(24):
            e_fields += [struct.unpack_from("<i", e_img, k * MEMBER + 0x118)[0],
                         struct.unpack_from("<i", e_img, k * MEMBER + 0x120)[0],
                         struct.unpack_from("<i", e_img, k * MEMBER + 0x134)[0]]
        other = [k for k in range(len(img)) if img[k] != e_img[k] and (k % MEMBER) not in
                 (0x118, 0x119, 0x11A, 0x11B, 0x120, 0x121, 0x122, 0x123, 0x134, 0x135, 0x136, 0x137)]
        p = port[i * rec:(i + 1) * rec]
        vals = struct.unpack_from("<26i", p, 0)
        p_entry = p[104:108]
        p_fields = list(struct.unpack_from("<72i", p, 108))
        p_nc = struct.unpack_from("<i", p, 108 + 288)[0]
        p_calls = list(struct.unpack_from("<%di" % NCALLS, p, 112 + 288))[:min(p_nc, NCALLS)]
        diffs = []
        if vals[0] != ret:
            diffs.append("ret port %d emu %d" % (vals[0], ret))
        if vals[1] != e_party:
            diffs.append("party port %d emu %d" % (vals[1], e_party))
        if list(vals[2:26]) != e_slots:
            diffs.append("slots port %s emu %s" % (list(vals[2:26]), e_slots))
        if p_entry != e_entry:
            diffs.append("entry port %s emu %s" % (p_entry.hex(), e_entry.hex()))
        if p_fields != e_fields:
            ks = [k for k in range(72) if p_fields[k] != e_fields[k]]
            diffs.append("members %s" % ["m%d.%s port %d emu %d" % (k // 3, ("hp", "cond", "row")[k % 3], p_fields[k],
                                                                   e_fields[k]) for k in ks[:6]])
        if other:
            diffs.append("emu changed other roster bytes %s" % [hex(k) for k in other[:8]])
        if p_nc != len(state["calls"]) or p_calls != state["calls"][:NCALLS]:
            diffs.append("calls port %s emu %s" % (p_calls, state["calls"]))
        if state["low"] is not None:
            diffs.append("emulated read below 0x1000 at %#x (pc %#x)" % state["low"])
            state["low"] = None
        c = cover.setdefault(op, {})

        def cnt(key, cond_=True):
            c[key] = c.get(key, 0) + (1 if cond_ else 0)
        if op in (13, 14, 11, 12):
            cnt("ctrl", any(100 <= x < 108 for x in state["calls"]))
            cnt("changed", e_slots != slots)
        if op in (9, 10):
            cnt("error", any(x >= 0x40000000 for x in state["calls"]))
        if op == 19:
            cnt("cleared", e_img != img)
        t = per.setdefault(op, [0, 0])
        t[0] += 1
        if diffs:
            t[1] += 1
            mism += 1
            if mism <= 10:
                print("emu_party: MISMATCH case %d %s(%d, %d, %d) party %d: %s" %
                      (i, NAMES[op], a1, a2, a3, party, "; ".join(diffs)))
    for op in sorted(per):
        cv = ", ".join("%s %d" % kv for kv in sorted(cover.get(op, {}).items()))
        print("emu_party: %-23s %5d cases, %d mismatches%s" % (NAMES[op], per[op][0], per[op][1],
                                                              " (" + cv + ")" if cv else ""))
    for name, (lo, hi) in RANGES.items():
        n = (hi - lo) // 4
        missing = [hex(x) for x in range(lo, hi, 4) if x not in seen]
        if os.environ.get("EMU_MISSING"):
            print("emu_party: missing", name, " ".join(missing))
        print("emu_party: coverage %-23s %d / %d instructions%s" % (name, n - len(missing), n,
              (" (not run: %s)" % " ".join(missing[:12])) if missing else ""))
    print("emu_party: %d cases, %d mismatches" % (len(cases), mism))
    return 1 if mism else 0


if __name__ == "__main__":
    sys.exit(main())
