#!/usr/bin/env python3
"""emu_script.py -- the rest of FieldClass::MoveScript and its helpers (Milestone 105, game/field_script.cpp).

Boots the original game data under unicorn (emu_core.boot: the real item and level tables), then runs per case, on a
generated world (the MEMBER_STATUS records, the parties, the bags and their order lists, gil, the party-wide spell /
ability bits, the work variables, the chara records, the result block), either the real FieldClass::MoveScript
@ 0x3d292c on one line or one helper directly, and compares with the port (tools/parity/script_cases): the return
value, the result block, every word the handlers store, the bags, the members and the ordered log of the calls into
other modules (hooked; the ones that answer something give the same scripted answer on both sides).

Lines: every distinct shipped line of these opcodes (all 16 scenarios' maps, from main.obb), each on its own world;
random lines of every opcode of the module; directed cases (the rare paths). A variable index outside the generated
work variables is remapped into them on both sides (counted).
Coverage: every instruction of RANGES must run (DEAD lists the proven exceptions). Reads below 0x1000 fail.

usage: emu_script.py <libjniproxy.so> <main.obb> <script_cases> [random cases] [seed] [--canary]
       EMU_SCRIPT_REAL=<percent> (FAST runs): the share of the shipped lines to run.
"""
import os
import random
import struct
import subprocess
import sys
import tempfile

from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ
from unicorn.arm64_const import UC_ARM64_REG_LR, UC_ARM64_REG_PC, UC_ARM64_REG_SP, UC_ARM64_REG_W0

import emu_core
import emu_mapchg

G = emu_core.GAME
F = G + 0x350D0
REC, MEMBERS, VARS, ITEMS = 0x4C4, 24, 512, 0x280
M0 = G + 0x1A180
OTHER = {0x03, 0x04, 0x13, 0x1A, 0x1B, 0x1F, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x2A, 0x2B, 0x2C, 0x2E, 0x2F,
         0x3D, 0x42, 0x43, 0x54, 0x55, 0x5A, 0x64, 0x68, 0x6B, 0x70, 0x72, 0x7A}
NOTHING = {0x05, 0x0A, 0x0C, 0x0F, 0x15, 0x19, 0x1C, 0x1D, 0x1E, 0x2D, 0x33, 0x3E, 0x44, 0x56, 0x65, 0x6A, 0xA2}


def R(a, b):
    return (a, b)


# MoveScript's ranges here; the rest of the function is checked by emu_var, emu_charact, emu_scroll, emu_fieldfx,
# emu_fieldefc, emu_mapchg and emu_btlact (RECOVER).
RANGES = {
    "MoveScript 00..0e": [R(0x3D292C, 0x3D2AF4), R(0x3D2B28, 0x3D2CB0), R(0x3D2E2C, 0x3D3088)],
    "MoveScript 14..18": [R(0x3D3104, 0x3D32B4)],
    "MoveScript PALETTE": [R(0x3D377C, 0x3D3804)],
    "MoveScript 30..41": [R(0x3D3A48, 0x3D3CF8), R(0x3D3D28, 0x3D3DD4)],
    "MoveScript 4f..57": [R(0x3D3E40, 0x3D3EDC), R(0x3D3F5C, 0x3D3F70)],
    "MoveScript 5e..69": [R(0x3D404C, 0x3D40E4), R(0x3D429C, 0x3D4308), R(0x3D43AC, 0x3D43D0)],
    "MoveScript 6c..79": [R(0x3D4520, 0x3D45B0), R(0x3D462C, 0x3D4694), R(0x3D46D8, 0x3D48C8)],
    "MoveScript 7b..ab": [R(0x3D4968, 0x3D4D4C), R(0x3D4D68, 0x3D4D94)],
    "MoveScript tails": [R(0x3D4DB8, 0x3D4FF4), R(0x3D5080, 0x3D51C0), R(0x3D52B0, 0x3D52C4), R(0x3D52D8, 0x3D52FC),
                         R(0x3D53A0, 0x3D54BC), R(0x3D5728, 0x3D57F0), R(0x3D5894, 0x3D5944)],
    "ReadScriptVariableParamsOfShort": [R(0x3D5944, 0x3D59D4)],
    "SetMemberMp": [R(0x3D59D4, 0x3D5A24)], "SetMemberCondition": [R(0x3D5A24, 0x3D5A84)],
    "SetPartyMemoryParam": [R(0x3D5B30, 0x3D5C08)], "SetMemberLevel": [R(0x3D5C08, 0x3D5C54)],
    "SetMemberHp": [R(0x3D02B8, 0x3D0330)],
    "ScriptShop": [R(0x3BCC70, 0x3BCD6C)],
    "InitPaletteChangeTarget": [R(0x3AEF08, 0x3AEF54)], "InitPaletteChange": [R(0x3BBD38, 0x3BBD58)],
    "IsPaletteChangeTargetEnabled": [R(0x3C098C, 0x3C09D8)], "GetPaletteChangeControlID": [R(0x3C09D8, 0x3C0A4C)],
    "SetPaletteChange": [R(0x3C0A4C, 0x3C0B64)], "SetPaletteChangeTarget": [R(0x3C0B64, 0x3C0E58)],
    "UpdatePaletteChange": [R(0x3C0E58, 0x3C0F64)],
    "SetUseItemBagNo": [R(0x3E1D54, 0x3E1D84)], "DegeonReset": [R(0x3E1DA0, 0x3E1DB4)],
    "SortItem": [R(0x3E2B20, 0x3E2D48), R(0x3E2F30, 0x3E2F78)], "MargeItem": [R(0x3E2F78, 0x3E3188)],
    "AddItem": [R(0x3E3188, 0x3E3268)], "AddMoney": [R(0x3E3334, 0x3E3390)],
    "MargePartyData": [R(0x3E33D0, 0x3E346C)], "MargeLearnAbility": [R(0x3E34A4, 0x3E34CC)],
    "SetLV": [R(0x3E34CC, 0x3E35D0)], "SetMemory": [R(0x3E3B14, 0x3E3B5C)],
    "LearnAbility": [R(0x3E3E6C, 0x3E3ED8), R(0x3E6F5C, 0x3E6FDC)], "ForgetMagic": [R(0x3EA9C4, 0x3EAA0C)],
    "AbilityGlobal": [R(0x3EAA60, 0x3EAB64), R(0x3EABCC, 0x3EAC80)], "ForgetAbility": [R(0x3EACB4, 0x3EAD34)],
    "CalcSortValue": [R(0x4110F4, 0x4111BC)],
}
# Instructions no input reaches, with the proof.
DEAD = {
    # SetMemberHp and its copy in MoveScript: a member with +0x120 bit 6 returned at the top, so after the KO bit is
    # cleared "bit 6 still set" (tbz w8, #6) never holds.
    0x3D0318, 0x3D031C, 0x3D0320, 0x3D4D1C, 0x3D4D20, 0x3D4D24,
}
# Checked by an earlier harness already (not new in Milestone 105).
KNOWN = {"AddMoney", "AddItem"}

FN = {n: i + 1 for i, n in enumerate(
    "Sprintf Rand ReserveBGM ReserveJINGLE ReserveSE BGMFadeSet SetMessage ScriptSentence SetMessageYesNo "
    "SetMessageDiverge SetDivergeInfo SetDivergeParam StartMessageSelect IsMessageActive SetMessageNextMode "
    "SetMapChangeSelect EventIDToIndex IsEventActorActionActive ScriptEncount ReadString SetConnect SetConnectCertify "
    "SetHelpDialog SetMenuNameInput SetEncountEffect MemberName AddScriptButton RemoveScriptButton "
    "InitEntryPartyMember AddEntryPartyMember RemovePartyMember SetPartyMember PartyMemberAway SetUsePartyNumber "
    "InitControlMember AddJp LearnMagic LearnMagicGlobal ForgetMagicGlobal LearnJob ForgetJob IsLearnJob ChangeJob "
    "Equip UnEquip SetJobStatus InitAbilitySlot SetMemberEquipStatus IsImgWorkSet PalChange PalIsChange PalPause "
    "PalRestart PalOriginal PalReset".split())}
FMT = {0x7358D: 0, 0x71DA5: 1, 0x7279C: 2, 0x70BE4: 3, 0x71ABE: 4}
BOOLS = {FN[n] for n in ("IsMessageActive", "IsEventActorActionActive", "IsLearnJob", "Equip", "UnEquip",
                         "PalIsChange", "IsImgWorkSet")}
# op -> (original, argument kinds): 'M' a member record pointer (-1: NULL), 'R' GameClass, 'F' FieldClass.
DIRECT = {
    1: (0x3D02B8, "FMii"), 2: (0x3D59D4, "FMii"), 3: (0x3D5A24, "FMiii"), 4: (0x3E34CC, "Gii"), 5: (0x3E6F5C, "Gii"),
    6: (0x3E3E6C, "GMi"), 7: (0x3EACB4, "Gii"), 8: (0x3EA9C4, "Gii"), 9: (0x3EAA60, "Gi"), 10: (0x3EAAB0, "Gi"),
    11: (0x3EABCC, "Gi"), 12: (0x3E3B14, "Gii"), 13: (0x3D5B30, "Fiii"), 14: (0x3E3334, "Gi"), 15: (0x3E3188, "Gii"),
    16: (0x4110F4, "GIii"), 17: (0x3E2B20, "Gi"), 18: (0x3E2F30, "G"), 19: (0x3E2F40, "G"), 20: (0x3E33D0, "G"),
    21: (0x3BBD38, "F"), 22: (0x3AEF08, "F"), 23: (0x3C098C, "Fi"), 24: (0x3C09D8, "F"), 25: (0x3C0E58, "Fiii"),
    26: (0x3D5C08, "Fiii"), 27: (0x3C0A4C, "Fiiiiii"),
}
RETURNS = {9: 1, 15: None, 16: None, 23: 1, 24: None, 27: None}  # op -> result mask (None: the whole word)


def s32(v):
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v >> 31 else v


def mix(seed, fn, a0):
    x = (seed ^ (fn * 0x9E3779B1)) & 0xFFFFFFFF
    x ^= ((a0 & 0xFFFFFFFF) * 0x85EBCA6B) & 0xFFFFFFFF
    x = (x * 0xC2B2AE35) & 0xFFFFFFFF
    return x ^ (x >> 15)


def answer(seed, fn, a0):
    x = mix(seed, fn, a0)
    if fn == FN["Rand"]:
        return x % a0 if a0 > 0 else 0
    if fn == FN["ScriptSentence"]:
        return x % 4 - 1
    if fn == FN["EventIDToIndex"]:
        return x % 40 - 1
    return x & 1 if fn in BOOLS else 0


def shipped(obb_path):
    """Every distinct line of every map (and common) event of the 16 scenarios."""
    files = emu_mapchg.obb_files(obb_path)
    out = set()
    for s in range(16):
        h = files.get("mpkh%d.dat" % s)
        if h is None:  # (no scenario 13 in 1.2.0)
            continue
        a, b, c, ng = h[4:8]
        p = 8
        for g in range(ng):
            n = int.from_bytes(h[p:p + a], "big")
            p += a
            off, data = 0, files["mpk%d_%d.dat" % (s, g)]
            for _ in range(n):
                p += b
                size = int.from_bytes(h[p:p + c], "big")
                p += c
                blob, off = data[off:off + size], off + size
                q = int.from_bytes(blob[:4], "big") + 4
                cnt = blob[q]
                q += 1
                for _e in range(cnt):
                    nl = int.from_bytes(blob[q + 0x3F:q + 0x41], "big")
                    q += 0x41
                    for _l in range(nl):
                        ln = blob[q]
                        if ln:
                            out.add(bytes(blob[q + 1:q + 1 + ln]))
                        q += 1 + ln
    return sorted(out)


# op -> the (offset, mask offset, mask bit or None, size) fields that may be variable indices: kept in range.
def var_fields(l):
    op, L = l[0], lambda i: l[i] if i < len(l) else 0
    s = lambda i: struct.unpack(">h", bytes((L(i), L(i + 1))))[0]
    if op in (0x08, 0x0B):
        return [(2 + 2 * i, 2) for i in range(2) if L(1) >> i & 1]
    if op == 0x09:
        return [(4 + 2 * i, 2) for i in range(2) if L(3) >> i & 1]
    if op == 0x41:
        return [(2 + 2 * i, 2) for i in range(5) if L(1) >> i & 1]
    if op == 0x5E:
        return [(2 + 2 * i, 2) for i in range(4) if L(1) >> i & 1]
    if op == 0x66:
        return [(3 + 2 * i, 2) for i in range(2) if L(2) >> i & 1]
    if op == 0x06:
        return [(5 + 2 * i, 2) for i in range(2) if L(4) >> i & 1]
    if op == 0xAB:
        return [(2, 2)] if L(1) & 1 else []
    if op in (0x10, 0x11, 0x7B, 0x7C):
        return [(3, 2)] if L(1) & 8 else []
    if op in (0x35, 0x36, 0x75):
        return [(2, 2)] if L(1) else []
    if op == 0x07:
        return [(2, 4)] if L(1) else []
    return []


def member_vars(l):
    """(work variable offsets, value kind) whose value must be a roster member / an item id / a slot."""
    op, L = l[0], lambda i: l[i] if i < len(l) else 0
    s = lambda i: struct.unpack(">h", bytes((L(i), L(i + 1))))[0]
    out = []
    if op == 0x09 and L(3) & 2:
        out.append((s(6), "item"))
    if op == 0x08 and L(1) & 1:
        out.append((s(2), "item"))
    if op == 0xAB and L(1) & 1:
        out.append((s(2), "member"))
    if op == 0x73 and L(1) & 4:
        out.append((L(2), "member"))
    if op == 0x7B and L(1) & 4:
        out.append((L(2), "mem5"))
    if op == 0x18:
        if L(2) & 8:
            out.append((L(6), "slot"))
    return out


class Gen:
    def __init__(self, seed, items):
        self.rng = random.Random(seed)
        self.items = items

    def world(self):
        r = self.rng
        party = [-1] * 24
        for p in range(3):
            ids = r.sample(range(24), r.choice((0, 1, 3, 5, 5, 8)))
            for k, m in enumerate(ids):
                party[p * 8 + k] = m
            if r.random() < 0.3:
                part = party[p * 8:p * 8 + 8]
                r.shuffle(part)
                party[p * 8:p * 8 + 8] = part
        counts, orders = [], []
        for b in range(3):
            c, o, k = [0] * ITEMS, [0] * ITEMS, 0
            for i in r.sample(range(1, ITEMS), r.choice((0, 3, 12, 40))):
                c[i] = r.choice((1, 1, 2, 5, 98, 99, r.randrange(1, 100)))
                o[k] = i
                k += 1
            if k > 2 and r.random() < 0.4:
                o[r.randrange(k)] = 0
            counts.append(c)
            orders.append(o)
        mem = bytearray(r.getrandbits(8) if r.random() < 0.3 else 0 for _ in range(MEMBERS * REC))
        for m in range(MEMBERS):
            base = m * REC
            mh, mm = r.randrange(1, 10000), r.randrange(0, 1000)
            cond = r.choice((0, 0, 0, 0x80, 0x40, 0xC0, r.getrandbits(14), r.getrandbits(32) - 2**31))
            hp = 0 if cond & 0x80 and r.random() < 0.7 else r.choice((0, 1, mh, r.randrange(0, mh + 1)))
            struct.pack_into("<iii", mem, base + 0x118, hp, r.randrange(0, mm + 1), cond)
            struct.pack_into("<ii", mem, base + 0x1F0, mh, mm)
            struct.pack_into("<i", mem, base + 0x134, r.choice((0, 1)))
            mem[base + 0x114] = r.randrange(0, 99)
            for k in range(5):
                struct.pack_into("<h", mem, base + 0x4E + 2 * k, r.choice((0, 0, r.randrange(1, ITEMS))))
        charas = []
        for k in range(64):
            charas.append((r.choice((k, k, 0x7D if k == 0 else k)), r.choice((-1, r.randrange(0, 0x13), r.randrange(0, 64))),
                           r.choice((0, 0x800, 0x800, r.getrandbits(16)))))
        return dict(seed=r.getrandbits(32), count=r.choice((0, 1, 21, 24)), sort=r.choice((0, 0, 1, 2, 3, 4, 5)),
                    party_no=r.randrange(3), party=party,
                    money=[r.choice((0, 99999999, r.randrange(100000), 60000000)) for _ in range(3)],
                    magic=[bytes(r.getrandbits(8) for _ in range(32)) for _ in range(3)],
                    ability=[bytes(r.getrandbits(8) for _ in range(16)) for _ in range(3)], bag=r.randrange(3),
                    counts=counts, orders=orders, memory=[r.choice((10, 255, r.randrange(10, 256))) for _ in range(5)],
                    degeon=[r.randrange(-1, 2000) for _ in range(4)], mem=mem,
                    vars=[r.choice((0, 1, r.randrange(24), r.randrange(-40, 700), r.getrandbits(32) - 2**31))
                          for _ in range(VARS)],
                    chara=charas, chips=[r.choice((-1, 3)) for _ in range(2)],
                    f=[r.getrandbits(4), r.getrandbits(16), r.getrandbits(16)], fc=r.choice((0, 1, 0x100, 0x101)),
                    pal=r.choice((0, 0xFFFFFFFF, r.getrandbits(32))),
                    res=[r.randrange(-1, 60) for _ in range(17)], item=bytes(0x60), op=0, arg=[0] * 6, line=b"")

    def fit(self, w, line):
        """A line whose variable fields / values stay inside the generated world (as valid game data would)."""
        r = self.rng
        l = bytearray(line)
        moved = 0
        for off, size in var_fields(l):
            while len(l) < off + size:
                l.append(0)
            v = int.from_bytes(l[off:off + size], "big", signed=True)
            if not 0 <= v < VARS:
                l[off:off + size] = r.randrange(VARS).to_bytes(size, "big")
                moved = 1
        for i, kind in member_vars(l):
            w["vars"][i] = {"item": r.randrange(ITEMS), "member": r.randrange(24), "mem5": r.randrange(5),
                            "slot": r.randrange(8)}[kind]
        # The distinct charas of kind 1 exist (the original scans past the table otherwise).
        if l[0] in (0x27, 0x28, 0x29):
            kind, tgt = (8, 9) if l[0] == 0x27 else (1, 2)
            while len(l) <= max(tgt, 11):
                l.append(0)
            if l[kind] == 1 and all(c[0] != l[tgt] for c in w["chara"]):
                k = r.randrange(64)
                w["chara"][k] = (l[tgt],) + w["chara"][k][1:]
        w["line"], w["op"] = bytes(l), 0
        return w, moved

    def random_line(self, op):
        r = self.rng
        s = lambda v: struct.pack(">h", ((v + 0x8000) & 0xFFFF) - 0x8000)
        b = lambda *a: bytes(x & 0xFF for x in a)
        sv = lambda: s(r.choice((0, 1, -1, r.randrange(-300, 700), r.randrange(-32768, 32768))))
        iv = lambda: s(r.randrange(ITEMS))
        mk = lambda n: r.getrandbits(n)
        if op == 0x08:
            return b(op, mk(2)) + iv() + sv()
        if op == 0x09:
            return b(op, mk(1), r.choice((0, 0, 1, 1, 2, 3, 4)), mk(2)) + s(r.choice((r.randrange(24), 24, -1))) + \
                s(r.choice((0, r.randrange(ITEMS), r.randrange(1, 40))))
        if op == 0x0B:
            return b(op, mk(2)) + s(r.choice((r.randrange(24), 24, -1))) + s(r.randrange(20))
        if op in (0x0D, 0x6D):
            return b(op, r.randrange(24), r.choice((r.randrange(128), 127, 128, 255)), mk(3))
        if op == 0x0E:
            return b(op, r.randrange(24)) + s(r.choice((r.randrange(256), 255, 256, 300))) + b(mk(3))
        if op in (0x10, 0x11, 0x7C):
            return b(op, mk(4), r.randrange(26)) + sv()
        if op == 0x7B:
            return b(op, mk(4), r.randrange(5)) + s(r.randrange(-300, 300))
        if op == 0x12:
            return b(op, mk(4), r.randrange(24)) + s(r.choice((0x80, 0x40, 0xC0, mk(13), -1)))
        if op == 0x14:
            n = r.randrange(0, 9)
            return b(op, n, *[r.randrange(24) for _ in range(n)])
        if op == 0x17:
            return b(op, *[x for _ in range(5) for x in (r.choice((-1, r.randrange(24))), mk(1))])
        if op == 0x18:
            return b(op, mk(3), mk(4) & r.getrandbits(4), r.choice((r.randrange(24), r.randrange(24), 30)), mk(1), mk(1),
                     r.randrange(8))
        if op == 0x27:
            return b(op, r.randrange(7), mk(8), mk(8), mk(8)) + sv() + b(r.choice((0, 1)), r.choice((0, 0, 1, 2)), mk(3),
                                                                        mk(1), mk(1))
        if op in (0x28, 0x29):
            return b(op, r.choice((0, 0, 1)), mk(3))
        if op == 0x40:
            n = r.randrange(0, 8)
            return b(op, n) + b"".join(sv() for _ in range(n + 1))
        if op == 0x3C:
            n = r.randrange(0, 6)
            return b(op, mk(2), n) + b"".join(sv() for _ in range(2 * n))
        if op == 0x4F:
            n = r.choice((0, 5, 63, 64, 80))
            return b(op, mk(1)) + sv() + sv() + sv() + b(mk(8), n) + b"".join(iv() for _ in range(n))
        if op == 0x73:
            return b(op, mk(4), r.randrange(24), mk(8))
        if op == 0x79:
            return b(op, r.randrange(24)) + s(r.randrange(400))
        if op == 0xAB:
            return b(op, mk(1)) + s(r.randrange(24)) + sv()
        if op == 0x71:
            return b(op, mk(2), r.randrange(3), r.randrange(3))
        if op == 0x06:
            return b(op, r.choice((0, 0, 0, 1, 2, 3)), mk(1), mk(1), mk(2)) + sv() + sv()
        return b(op, *[r.choice((0, 1, mk(8))) for _ in range(0x18)])

    def directs(self, n):
        r, out = self.rng, []
        for _ in range(n):
            w = self.world()
            op = r.choice(sorted(DIRECT))
            m, v = r.randrange(24), r.choice((0, 1, -1, 9999, r.randrange(-12000, 12000), 2**31 - 1, -2**31))
            idb = r.choice((r.randrange(128), 0, 127, 128, 500))
            arg = {1: [r.choice((m, m, m, -1)), v, r.getrandbits(1)], 2: [r.choice((m, m, m, -1)), v, r.getrandbits(1)],
                   3: [r.choice((m, m, m, -1)), r.choice((0x80, 0x40, 1, r.getrandbits(14), -1)), r.getrandbits(1), r.getrandbits(1)],
                   4: [m, r.choice((0, 1, 99, r.randrange(1, 100), w["mem"][m * REC + 0x114] + 1))],
                   5: [m, idb], 6: [m, idb], 7: [m, idb], 8: [m, r.choice((idb, 255, 256))], 9: [idb], 10: [idb], 11: [idb],
                   12: [r.randrange(5), v], 13: [r.randrange(5), r.randrange(-300, 300), r.getrandbits(1)], 14: [v],
                   15: [r.randrange(ITEMS), r.choice((1, -1, 99, -99, r.randrange(-120, 120)))],
                   16: [r.getrandbits(3), r.choice((0, 1, 2, 3, 0x64, 0x64))], 17: [r.randrange(3)], 23: [r.randrange(0, 0x1D4)],
                   25: [r.randrange(4), r.choice((0, 1)), r.getrandbits(3)], 26: [r.choice((m, m, 24, -1)), r.randrange(0, 50), r.getrandbits(1)],
                   27: [r.randrange(-1, 8), s32(r.getrandbits(32)), r.randrange(100), 1, r.choice((0, 1, 2)), r.getrandbits(3)]}.get(op, [])
            if op in (25, 27) and arg[-2] == 1:
                arg[-1] = w["chara"][r.randrange(64)][0]
            if op == 15 and r.random() < 0.5:  # a held item: the count runs out / fills up
                held = [i for i, c in enumerate(w["counts"][w["bag"]]) if c]
                if held:
                    arg[0] = r.choice(held)
            if op == 15 and r.random() < 0.1:  # a full order list
                w["orders"][w["bag"]] = [1] * ITEMS
            if op in (17, 18, 19, 20) and r.random() < 0.3:  # counted ids without an order entry, negative counts
                for b in range(3):
                    for i in r.sample(range(ITEMS), 30):
                        w["counts"][b][i] = r.choice((-120, -1, 1, 60))
            if op == 20 and r.random() < 0.3:
                w["orders"][0] = [r.choice((7, 9)) for _ in range(ITEMS)]
            if op in (17, 18, 19) and r.random() < 0.1:
                w["counts"] = [[1] * ITEMS for _ in range(3)]
            if op == 16:
                it = bytearray(r.getrandbits(8) for _ in range(0x60))
                it[0x10] = r.choice((0, 1, 0xF, 0x10, 0x17, 0x18, 0x19, r.randrange(0x1A)))
                it[0x18] = r.choice((r.randrange(0x12), 0x11, 0x12, 200))
                w["item"] = bytes(it)
            w["op"], w["arg"] = op, (arg + [0] * 6)[:6]
            out.append(w)
        return out


def pack(w):
    b = struct.pack("<i6iIiii", w["op"], *w["arg"], w["seed"], w["count"], w["sort"], w["party_no"])
    b += struct.pack("<24i3i", *w["party"], *w["money"]) + b"".join(w["magic"]) + b"".join(w["ability"])
    b += struct.pack("<i", w["bag"]) + b"".join(struct.pack("<640i", *c) for c in w["counts"] + w["orders"])
    b += struct.pack("<5i4i", *w["memory"], *w["degeon"]) + bytes(w["mem"]) + struct.pack("<512i", *w["vars"])
    b += b"".join(struct.pack("<3i", *c) for c in w["chara"]) + struct.pack("<2i", *w["chips"])
    b += struct.pack("<4iI17i", *w["f"], w["fc"], w["pal"], *w["res"])
    return b + struct.pack("<i", len(w["line"])) + w["line"] + w["item"]


class Original:
    def __init__(self, so, obb):
        e = self.e = emu_core.Emu(so)
        if e.boot(obb) != 1:
            raise SystemExit("emu_script: LoadBootData failed")
        self.items = bytes(e.uc.mem_read(G + 0x25380, ITEMS * 0x60))
        lv = e.r64(G + 0x213F8)
        self.levels = bytes(e.uc.mem_read(lv - 9 * 128, 2 * 9 * 128 + 16))  # (the s8 level byte's whole range)
        self.LINE, self.ITEM, self.SENT, self.MSG = e.alloc(0x200), e.alloc(0x60), e.alloc(0x60), e.alloc(0x40, b"NAME\0")
        self.log, self.low, self.seed, self.msg = [], [], 0, (0, 0)
        S = e.syms

        def low(uc, access, addr, size, value, _):
            self.low.append((addr, uc.reg_read(UC_ARM64_REG_PC)))
        e.uc.hook_add(UC_HOOK_MEM_READ, low, begin=0, end=0xFFF)

        def hk(name, addr, args):
            fn = FN[name]

            def cb(emu):
                a = [s32(emu.arg(i + 1)) & (1 if k == "b" else 0xFFFFFFFF) for i, k in enumerate(args) if k != "-"]
                a = [s32(v) for v in a]
                return self.call(fn, a)
            e.hook(addr, cb)
        sym = lambda n: S[n]
        P = "_ZN10FieldClass"
        for name, mangled, args in (
                ("Rand", "_ZN9GameClass4RandEi", "i"), ("ReserveBGM", "_ZN14SoundCtrlClass10ReserveBGMEib", "ib"),
                ("ReserveJINGLE", "_ZN14SoundCtrlClass13ReserveJINGLEEi", "i"),
                ("ReserveSE", "_ZN14SoundCtrlClass9ReserveSEEi", "i"),
                ("BGMFadeSet", "_ZN14SoundCtrlClass10BGMFadeSetEii", "ii"),
                ("SetMessageYesNo", P + "15SetMessageYesNoEiii", "iii"),
                ("SetMessageDiverge", P + "17SetMessageDivergeEi", "i"),
                ("SetDivergeInfo", P + "14SetDivergeInfoEiiii", "iiii"),
                ("SetDivergeParam", P + "15SetDivergeParamEiii", "iii"),
                ("StartMessageSelect", P + "18StartMessageSelectEv", ""),
                ("IsMessageActive", P + "15IsMessageActiveEv", ""),
                ("SetMessageNextMode", P + "18SetMessageNextModeEi", "i"),
                ("SetMapChangeSelect", P + "18SetMapChangeSelectEiiiii", "iiiii"),
                ("EventIDToIndex", P + "14EventIDToIndexEi", "i"),
                ("IsEventActorActionActive", P + "24IsEventActorActionActiveEi", "i"),
                ("ScriptEncount", P + "13ScriptEncountEPc", ""),
                ("SetConnect", P + "10SetConnectEii", "ii"), ("SetConnectCertify", P + "17SetConnectCertifyEv", ""),
                ("SetHelpDialog", "_ZN9MenuClass13SetHelpDialogEiib", "iib"),
                ("SetMenuNameInput", P + "16SetMenuNameInputEiiii", "iiii"),
                ("SetEncountEffect", P + "16SetEncountEffectEii", "ii"),
                ("RemoveScriptButton", P + "18RemoveScriptButtonEi", "i"),
                ("InitEntryPartyMember", P + "20InitEntryPartyMemberEv", ""),
                ("AddEntryPartyMember", P + "19AddEntryPartyMemberEi", "i"),
                ("RemovePartyMember", P + "17RemovePartyMemberEi", "i"),
                ("SetPartyMember", P + "14SetPartyMemberEiii", "iii"),
                ("PartyMemberAway", P + "15PartyMemberAwayEv", ""),
                ("SetUsePartyNumber", "_ZN9GameClass17SetUsePartyNumberEi", "i"),
                ("InitControlMember", P + "17InitControlMemberEv", ""), ("AddJp", "_ZN9GameClass5AddJpEii", "ii"),
                ("LearnMagic", "_ZN9GameClass10LearnMagicEii", "ii"),
                ("LearnMagicGlobal", "_ZN9GameClass16LearnMagicGlobalEi", "i"),
                ("ForgetMagicGlobal", "_ZN9GameClass17ForgetMagicGlobalEi", "i"),
                ("LearnJob", "_ZN9GameClass8LearnJobEi", "i"), ("ForgetJob", "_ZN9GameClass9ForgetJobEi", "i"),
                ("IsLearnJob", "_ZN9GameClass10IsLearnJobEi", "i"),
                ("Equip", "_ZN9MenuClass5EquipEiii", "iii"), ("UnEquip", "_ZN9MenuClass7UnEquipEii", "ii"),
                ("IsImgWorkSet", "_ZN11BattleClass12IsImgWorkSetEi", "i"),
                ("PalChange", "_ZN16PaletteCtrlClass16SetPaletteChangeEiiiiib", "iiiiib"),
                ("PalIsChange", "_ZN16PaletteCtrlClass15IsPaletteChangeEi", "i"),
                ("PalPause", "_ZN16PaletteCtrlClass18PausePaletteChangeEi", "i"),
                ("PalRestart", "_ZN16PaletteCtrlClass20RestartPaletteChangeEi", "i"),
                ("PalOriginal", "_ZN16PaletteCtrlClass21ChangeOriginalPaletteEi", "i"),
                ("PalReset", "_ZN16PaletteCtrlClass18ResetPaletteChangeEi", "i")):
            hk(name, sym(mangled), args)

        def member(p):
            return (p - M0) // REC
        e.hook(sym("_ZN9GameClass12SetJobStatusER13MEMBER_STATUSb"),
               lambda u: self.call(FN["SetJobStatus"], [member(u.arg(1)), u.arg(2) & 1]))
        e.hook(sym("_ZN9GameClass21InitMemberAbilitySlotER13MEMBER_STATUSb"),
               lambda u: self.call(FN["InitAbilitySlot"], [member(u.arg(1)), u.arg(2) & 1]))
        e.hook(0x3E6764, lambda u: self.call(FN["SetMemberEquipStatus"], [s32(u.arg(1))]))
        e.hook(sym("_ZN9GameClass9ChangeJobER13MEMBER_STATUSi"),
               lambda u: self.call(FN["ChangeJob"], [member(u.arg(1)), s32(u.arg(2))]))

        def sentence(u):
            v = self.call(FN["ScriptSentence"], [])
            if u.arg(1) != self.LINE:
                raise SystemExit("emu_script: ScriptSentence's line")
            if v == -1:
                return 0
            u.uc.mem_write(self.SENT + 0x44, bytes([v & 0xFF, 0, 0, 0]))
            return self.SENT
        e.hook(sym(P + "14ScriptSentenceEPc"), sentence)
        e.hook(sym(P + "10ReadStringEPci"), lambda u: self.call(FN["ReadString"], [s32(u.arg(2))]))

        def sprintf(u):
            k = FMT[u.arg(1)]
            return self.call(FN["Sprintf"], [k, s32(u.arg(2)), s32(u.arg(3)) if k == 3 else 0])
        e.hook(sym("_ZN9GameClass8_sprintfEPKcz"), sprintf)

        def message(u):
            sp = u.uc.reg_read(UC_ARM64_REG_SP)
            return self.call(FN["SetMessage"], [s32(u.arg(i)) for i in range(1, 8)] + [u.r8(sp) & 1, u.r8(sp + 8) & 1])
        e.hook(sym(P + "10SetMessageEiiiiiiibb"), message)

        def msg1(u):
            self.msg = (-1, s32(u.arg(1)))
            return self.MSG
        e.hook(sym(P + "14GetMessageDataEi"), msg1)

        def msg2(u):
            self.msg = (s32(u.arg(1)), s32(u.arg(2)))
            return self.MSG
        e.hook(sym(P + "14GetMessageDataEii"), msg2)

        def button(u):
            if u.arg(2) != self.MSG:
                raise SystemExit("emu_script: AddScriptButton's text")
            sp = u.uc.reg_read(UC_ARM64_REG_SP)
            return self.call(FN["AddScriptButton"], [s32(u.arg(1)), *self.msg] + [s32(u.arg(i)) for i in range(3, 7)] +
                             [u.arg(7) & 1, u.r8(sp) & 1])
        e.hook(sym(P + "15AddScriptButtonEiPKciiiibb"), button)

        def strcpy(u):  # MEMBER_NAME_CHANGE's __strcpy_chk(member + 0, text, 0x30)
            self.call(FN["MemberName"], [member(u.arg(0)), self.msg[1]])
            if u.arg(1) != self.MSG or u.arg(2) != 0x30:
                raise SystemExit("emu_script: strcpy's arguments")
            return u.arg(0)
        e.hooks["__strcpy_chk"] = strcpy
        self.cov = set()
        for rs in RANGES.values():
            for lo, hi in rs:
                e.uc.hook_add(UC_HOOK_CODE, lambda uc, a, sz, _: self.cov.add(a), begin=lo, end=hi - 1)
        self.cnt = [G + 0x21734 + b * 0xA00 for b in range(3)]
        self.ord = [G + 0x23534 + b * 0xA00 for b in range(3)]

    def call(self, fn, a):
        self.log += [fn, len(a)] + a
        return answer(self.seed, fn, a[0] if a else 0)

    def run(self, w):
        e = self.e
        wr = e.uc.mem_write
        wr(M0 - 4, struct.pack("<i", w["count"]))
        wr(M0, bytes(w["mem"]))
        wr(G + 0x21420, struct.pack("<ii24i3i", w["sort"], w["party_no"], *w["party"], *w["money"]))
        wr(G + 0x21494, b"".join(w["magic"]))
        wr(G + 0x214F4, b"".join(w["ability"]))
        wr(G + 0x21730, struct.pack("<i", w["bag"]))
        for b in range(3):
            wr(self.cnt[b], struct.pack("<640i", *w["counts"][b]))
            wr(self.ord[b], struct.pack("<640i", *w["orders"][b]))
        wr(G + 0x25338, struct.pack("<QQ", self.cnt[w["bag"]], self.ord[w["bag"]]))
        wr(G + 0x4DEB4, struct.pack("<5i", *w["memory"]))
        wr(G + 0x25348, struct.pack("<4i", *w["degeon"]))
        wr(F + 0xE9AC, struct.pack("<512i", *w["vars"]))
        for k, (i, im, fl) in enumerate(w["chara"]):
            wr(F + 0xC68 + k * 0xC8, struct.pack("<ii", i, im))
            wr(F + 0xC68 + k * 0xC8 + 0x48, struct.pack("<i", fl))
        wr(F + 0xDAB0, struct.pack("<i", w["chips"][0]))
        wr(F + 0xDAC0, struct.pack("<i", w["chips"][1]))
        wr(F, bytes([w["f"][0]]))
        wr(F + 4, struct.pack("<ii", *w["f"][1:]))
        wr(F + 0xFC21, struct.pack("<H", w["fc"]))
        wr(F + 0xF46C, b"\x5a" * 40)
        wr(F + 0x5B0, b"\3\3")
        for o in (0x5B4, 0xAD0, 0xAE8, 0xDC58, 0xF9D0):
            e.w32(F + o, 0)
        wr(F + 0xDB88, bytes(0x1C))
        wr(F + 0xFCA0, bytes(12))
        wr(G + 0x169C8, b"\0")
        e.w32(G + 0x17548, 0x55AA)
        wr(G + 0x19EC4, b"\x11" * (69 * 4))
        wr(F + 0xFAA0, struct.pack("<I", w["pal"]) * 59)
        wr(F + 0xF428, struct.pack("<17i", *w["res"]))
        wr(self.LINE, w["line"].ljust(0x200, b"\0"))
        wr(self.ITEM, w["item"])
        self.log, self.seed, self.low = [], w["seed"], []
        op, ret = w["op"], 0
        if op == 0:
            e.call(0x3D292C, F, self.LINE, F + 0xF428)
            ret = 1
        else:
            addr, kinds = DIRECT[op]
            it = iter(w["arg"])
            a = []
            for k in kinds:
                if k in "GF":
                    a.append(G if k == "G" else F)
                elif k == "I":
                    a.append(self.ITEM)
                elif k == "M":
                    v = next(it)
                    a.append(0 if v < 0 else M0 + v * REC)
                else:
                    a.append(next(it))
            v = e.call(addr, *a)
            if e.uc.reg_read(UC_ARM64_REG_PC) != emu_core.RET:
                raise SystemExit("emu_script: op %d did not return" % op)
            if op in RETURNS:
                ret = s32(v if RETURNS[op] is None else v & RETURNS[op])
        rd = lambda a, n: bytes(e.uc.mem_read(a, n))
        b8 = lambda a: struct.pack("<i", e.r8(a))
        out = struct.pack("<i", ret) + rd(F + 0xF428, 68) + rd(G + 0x21488, 12) + rd(G + 0x21494, 96) + rd(G + 0x214F4, 48)
        bag = e.r32(G + 0x21730)
        if (e.r64(G + 0x25338), e.r64(G + 0x25340)) != (self.cnt[bag], self.ord[bag]):
            raise SystemExit("emu_script: the bag pointers do not follow the bag")
        out += struct.pack("<i", bag) + rd(G + 0x4DEB4, 20) + rd(G + 0x25348, 16)
        out += b8(F) + rd(F + 4, 8) + b8(F + 0x5B0) + b8(F + 0x5B1) + rd(F + 0x5B4, 4) + rd(F + 0xAD0, 4) + rd(F + 0xAE8, 4)
        out += rd(F + 0xDC58, 4) + rd(F + 0xDB88, 12) + b8(F + 0xDB94) + b8(F + 0xDB95) + rd(F + 0xDB98, 12)
        out += rd(F + 0xF9D0, 4) + b8(F + 0xFC21) + b8(F + 0xFC22) + rd(F + 0xFCA0, 12) + b8(G + 0x169C8) + rd(G + 0x17548, 4)
        out += rd(G + 0x19EC4, 276) + rd(F + 0xFAA0, 236) + rd(F + 0xF46C, 40)
        out += rd(self.cnt[0], 3 * 0xA00) + rd(self.ord[0], 3 * 0xA00) + rd(M0, MEMBERS * REC)
        return out + struct.pack("<i%di" % len(self.log), len(self.log), *self.log)


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    canary = "--canary" in sys.argv
    so, obb, cases_bin = args[:3]
    n = int(args[3]) if len(args) > 3 else 4000
    seed = int(args[4]) if len(args) > 4 else 105
    o = Original(so, obb)
    g = Gen(seed, o.items)
    lines = [l for l in shipped(obb) if l[0] not in OTHER and (l[0] not in NOTHING)]
    total_real = len(lines)
    pct = int(os.environ.get("EMU_SCRIPT_REAL", "100"))
    if pct < 100:
        lines = g.rng.sample(lines, max(1, len(lines) * pct // 100))
    ours = sorted(set(range(0xAC)) - OTHER - {0x56, 0x6A, 0x65}) + [0xAC, 0xFF]
    todo = [("real", l) for l in lines]
    for i in range(n):
        todo.append(("rand", ours[i % len(ours)]) if i % 2 else ("direct", None))
    # Directed lines: the EQUIP paths (forced, each hand, two-handed weapons either side), opcode 6's flag paths.
    two = [i for i in range(1, ITEMS) if o.items[i * 0x60 + 0x26] & 1 and o.items[i * 0x60 + 0x10] < 0x18][:4]
    one = [i for i in range(1, ITEMS) if not o.items[i * 0x60 + 0x26] & 1 and 1 <= o.items[i * 0x60 + 0x10] < 0x18][:4]
    for rep in range(12):
        for part in (0, 1, 2):
            for it, oth in ((two[0], one[0]), (one[0], two[0]), (one[1], one[0]), (0, one[0])):
                todo.append(("equip", (part, it, oth)))
    # Directed lines of the branches a random line rarely takes.
    for rep in range(6):
        for x in ("10 01 00 0005", "10 03 00 0005", "10 0c 05 0007", "11 01 00 0005", "11 04 03 0005", "11 02 03 0005",
                  "7b 04 03 0005", "7b 01 00 0005", "7b 0b 00 0005", "7c 01 00 0005", "7c 03 00 0009", "7c 0f 00 0009",
                  "7c 04 05 0009", "73 01 00 05", "73 04 05 05", "73 0c 05 06", "78 00", "78 01", "12 01 00 0080",
                  "12 0d 00 0080", "12 09 00 0080", "12 0e 04 0040", "0d 03 11 02", "0d 03 11 00", "0d 03 11 01",
                  "0d 03 11 03", "75 00 0005", "75 01 0005", "0e 00 0005 02", "0e 00 0005 03", "06 02 00 00 00 0001 0001",
                  "06 01 01 00 00 0001 0001", "0b 00 0003 0002", "0b 00 0004 0003", "0b 00 0005 0004",
                  "18 00 00 03 01 01 02", "18 01 00 04 01 01 02", "28 00 07", "29 00 07", "27 03 112233 0010 01 00 07 01 01"):
            todo.append(("rawline", bytes.fromhex(x.replace(" ", ""))))
        for d in ((1, [m_, 5, 1], "ko") for m_ in (1, 2)):
            todo.append(("ddirect", d))
        todo += [("ddirect", (25, [2, 0, 7], "")), ("ddirect", (25, [0, 1, 0x7D], "first")), ("ddirect", (15, [300, 1], "full")),
                 ("ddirect", (20, [], "neg"))]
    if canary:
        todo = [t for t in todo if t[0] == "rawline"] + [t for t in todo if t[0] not in ("real", "rawline")][:n]
    bad, done, moved, per = 0, 0, 0, {}
    CH = 400
    with tempfile.TemporaryDirectory() as td:
        for c0 in range(0, len(todo), CH):
            ws = []
            for kind, v in todo[c0:c0 + CH]:
                if kind == "direct":
                    ws += g.directs(1)
                    continue
                w = g.world()
                if kind == "ddirect":
                    w["op"], w["arg"] = v[0], (v[1] + [0] * 6)[:6]
                    if v[2] == "ko":
                        struct.pack_into("<3i", w["mem"], v[1][0] * REC + 0x118, 0, 0, 0x80)
                        struct.pack_into("<i", w["mem"], v[1][0] * REC + 0x1F0, 100)
                    elif v[2] == "first":
                        w["chara"][0] = (0x7D, 5, 0x800)
                    elif v[2] == "full":
                        w["orders"][w["bag"]], w["counts"][w["bag"]][300] = [1] * ITEMS, 0
                    elif v[2] == "neg":  # bag 0 owes: the sum is 0, the order slot empties
                        for b in (1, 2):
                            w["counts"][b] = [2 if i == (20, 300)[b - 1] else 0 for i in range(ITEMS)]
                        w["counts"][0][20], w["counts"][0][300] = -2, -2
                        w["orders"][0][3], w["orders"][0][5] = 20, 300
                elif kind == "equip":
                    part, it, oth = v
                    m = g.rng.randrange(24)
                    struct.pack_into("<h", w["mem"], m * REC + 0x4E + 2 * (1 - part if part < 2 else 0), oth)
                    w["line"] = struct.pack(">BBBBhh", 9, 1, part, 0, m, it)
                else:
                    if kind == "rawline":
                        w["party"][w["party_no"] * 8:w["party_no"] * 8 + 3] = [3, 4, 5]
                    w, mv = g.fit(w, v if kind in ("real", "rawline") else g.random_line(v))
                    moved += mv
                ws.append(w)
            fin, fout = os.path.join(td, "i"), os.path.join(td, "o")
            with open(fin, "wb") as f:
                f.write(o.items + struct.pack("<i", len(o.levels)) + o.levels)
                for w in ws:
                    f.write(pack(w))
            r = subprocess.run([cases_bin] + (["--canary"] if canary else []) + [fin, fout], capture_output=True, text=True)
            if r.returncode:
                print("emu_script: script_cases failed (%d) %s" % (r.returncode, r.stderr[-300:]))
                return 1
            port, p = open(fout, "rb").read(), 0
            for w in ws:
                size = struct.unpack_from("<i", port, p)[0]
                mine = port[p + 4:p + 4 + size]
                p += 4 + size
                emu = o.run(w)
                name = "op %02x" % w["line"][0] if w["op"] == 0 else "direct %d" % w["op"]
                t = per.setdefault(name, [0, 0])
                t[0] += 1
                done += 1
                if mine != emu or o.low:
                    t[1] += 1
                    bad += 1
                    if bad <= 8:
                        d = [j for j in range(0, min(len(mine), len(emu)), 4) if mine[j:j + 4] != emu[j:j + 4]][:6]
                        print("emu_script: MISMATCH case %d %s %s arg %s: sizes %d/%d low %s words %s" % (
                            done, name, w["line"][:16].hex(), w["arg"], len(mine), len(emu), o.low[:2],
                            [(j, mine[j:j + 4].hex(), emu[j:j + 4].hex()) for j in d]))
    miss = 0
    new = 0
    for name, rs in RANGES.items():
        want = [a for lo, hi in rs for a in range(lo, hi, 4)]
        # nop padding the assembler left (a madd erratum nop runs; nothing is skipped here)
        lost = [a for a in want if a not in o.cov and a not in DEAD]
        new += 0 if name in KNOWN else len(want)
        if lost:
            miss += 1
        if not canary:
            print("emu_script: coverage %-32s %d/%d%s" % (name, len(want) - len(lost), len(want),
                                                          "" if not lost else " missed " + " ".join("%x" % a for a in lost[:12])))
    if not canary:
        print("emu_script: ops " + " ".join("%s:%d" % (k.replace("op ", ""), v[0]) for k, v in sorted(per.items())))
        print("emu_script: %d instructions in the ranges (%d not checked before), %d lines remapped" % (
            sum((hi - lo) // 4 for rs in RANGES.values() for lo, hi in rs), new, moved))
    print("emu_script: %d cases (%d of %d shipped lines), %d mismatches, %d ranges not full" % (
        done, 0 if canary else len(lines), total_real, bad, miss))
    if canary:
        print("emu_script: canary %s" % ("caught" if bad else "NOT caught"))
        return 0 if bad else 1
    return 1 if bad or miss else 0


if __name__ == "__main__":
    sys.exit(main())
