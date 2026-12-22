#!/usr/bin/env python3
"""emu_btlcmd.py -- battle command / counter / range / reward parity (game/battle_core.cpp).

Boots the original game data under unicorn (emu_core.Emu.boot runs the real
GameClass::LoadBootData), then runs random cases through the original
functions and the port (tools/parity/btlcmd_cases) and compares the return
value, the GameClass::Rand calls consumed, the SetStartAction calls, the
current bag's gil, the CreateMemberSelectAbilityList list (GameClass+0x21528),
the whole 0x840-byte BTLACT and the whole BattleClass image (0x8bd0 bytes, but SetBtlEquipParam's scratch item pointers +0x8198..+0x81a7):

  1 BattleClass::SetBtlPlayerAbility @ 0x38bb80 (+ CreateMemberSelectAbilityList @ 0x3e4ca8)
  2 BattleClass::IsAtkRangeBack     @ 0x39e98c (+ CheckEquipFlag @ 0x39cfa4)
  3 BattleClass::CheckCounter       @ 0x38ed3c (StartBattleScript stubbed false,
                                                SetStartAction recorded)
  4 BattleClass::AddEnemyDropData   @ 0x39c4f8 (real monster table, GetEnemyData)
  5 BattleClass::AddDropItem        @ 0x39ca60
  6 BattleClass::AddDropExp / AddDropGil / AddDropAP @ 0x39c950 / 0x39c9ac / 0x39ca08
  7 BattleClass::InitDropData       @ 0x39c920
  8 BattleClass::BattleScaduleWin   @ 0x390560, state 1: the reward step
                                    (AddMoney, IsMemberAddApEnable real)

Also checks the monster table (LoadMonsterData @ 0x3df604) byte for byte.

usage: emu_btlcmd.py <libjniproxy.so> <main.obb> <btlcmd_cases> [cases] [seed]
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
B = G + 0x44D90
MEMBER = 0x4C4
ROSTER = G + 0x1A180
ACT = 0x840
BSIZE = 0x8BD0
ACT0 = 0x1A8
SEL = G + 0x21528
NAMES = {1: "SetBtlPlayerAbility", 2: "IsAtkRangeBack", 3: "CheckCounter", 4: "AddEnemyDropData",
         5: "AddDropItem", 6: "AddDropExp/Gil/AP", 7: "InitDropData", 8: "BattleScaduleWin(rewards)"}
SYM = {
    "ability": "_ZN11BattleClass19SetBtlPlayerAbilityER6BTLACT",
    "range": "_ZN11BattleClass14IsAtkRangeBackER6BTLACT",
    "counter": "_ZN11BattleClass12CheckCounterEv",
    "enemy": "_ZN11BattleClass16AddEnemyDropDataER6BTLACT",
    "item": "_ZN11BattleClass11AddDropItemEi",
    "exp": "_ZN11BattleClass10AddDropExpEi",
    "gil": "_ZN11BattleClass10AddDropGilEi",
    "ap": "_ZN11BattleClass9AddDropAPEi",
    "init": "_ZN11BattleClass12InitDropDataEv",
    "win": "_ZN11BattleClass16BattleScaduleWinEv",
    "rand": "_ZN9GameClass4RandEi",
    "start_action": "_ZN11BattleClass14SetStartActionER6BTLACTib",
    "start_script": "_ZN11BattleClass17StartBattleScriptEiR6BTLACTii",
    "script_exec": "_ZN11BattleClass16BattleScriptExecEv",
    "sysmsg": "_ZN9GameClass16GetSystemMessageEi",
}


def main():
    so, obb_path, cases_bin = sys.argv[1:4]
    n_cases = int(sys.argv[4]) if len(sys.argv) > 4 else 1600
    rng = random.Random(int(sys.argv[5]) if len(sys.argv) > 5 else 30)
    e = emu_core.Emu(so)
    if e.boot(obb_path) != 1:
        print("emu_btlcmd: LoadBootData failed")
        return 1
    boot = obbmod.Obb(obb_path).read("boot_data.dat")
    with tempfile.TemporaryDirectory() as td:
        boot_path = os.path.join(td, "boot_data.dat")
        open(boot_path, "wb").write(boot)
        return run(e, cases_bin, boot_path, td, n_cases, rng)


def run(e, cases_bin, boot_path, td, n_cases, rng):
    bad = 0
    # Monster table (GameClass+0x34398, count +0x343b8): checked through the
    # port by case op 4 reading it; here the raw records, +8..+0x50.
    n_mon = e.r32(G + 0x343B8)
    mon_ptr = e.r64(G + 0x34398)
    mons = [bytes(e.uc.mem_read(mon_ptr + i * 0x50, 0x50)) for i in range(n_mon)]
    mout = os.path.join(td, "monsters.bin")
    r = subprocess.run([cases_bin, "--monsters", boot_path, mout], capture_output=True, text=True)
    pm = open(mout, "rb").read() if r.returncode == 0 else b""
    mbad = [i for i in range(n_mon) if pm[i * 0x50 + 8:(i + 1) * 0x50] != mons[i][8:]] if len(pm) == n_mon * 0x50 else ["size"]
    print("emu_btlcmd: table monsters %d records x 0x50 (+8..+0x50): %s" %
          (n_mon, "ok" if not mbad else "MISMATCH %s" % mbad[:5]))
    bad += 1 if mbad else 0
    n_passive = e.r32(G + 0x34408)
    n_jobs = e.r32(G + 0x4DDC8)
    items = [bytes(e.uc.mem_read(G + 0x25380 + i * 0x60, 0x60)) for i in range(0x280)]
    flag26 = [struct.unpack_from("<H", it, 0x26)[0] for it in items]
    long_range = [i for i in range(1, 0x280) if flag26[i] & 0x20] or [1]
    flag2000 = [i for i in range(1, 0x280) if flag26[i] & 0x2000] or [1]
    droppers = [i for i in range(n_mon) if mons[i][0x3C]] or [0]
    roster0 = [bytes(e.uc.mem_read(ROSTER + i * MEMBER, MEMBER)) for i in range(24)]
    party_slots = e.r32(e.r64(0x45CA60))
    print("emu_btlcmd: %d monsters, %d passives, %d jobs, party slots %d, long-range items %d, flag-0x2000 items %d" %
          (n_mon, n_passive, n_jobs, party_slots, len(long_range), len(flag2000)))

    # Hooks: Rand from the case's roll list, SetStartAction recorded,
    # StartBattleScript neutral (no script), GetSystemMessage -> "Counter".
    state = {"rolls": [], "used": 0, "actions": []}

    def h_rand(emu):
        n = emu.arg(1) & 0xFFFFFFFF
        n = n - (1 << 32) if n & 0x80000000 else n
        k = state["used"]
        state["used"] += 1
        r = state["rolls"][k] if k < len(state["rolls"]) else 0
        return r % n if n > 0 else 0

    def h_start_action(uc, addr, size, _):  # recorded; the real SetStartAction then runs (Milestone 34)
        a = e.arg(1)
        d = a - B - ACT0
        state["actions"].append((d // ACT if d % ACT == 0 and 0 <= d < 13 * ACT else -2, e.arg(2) & 0xFFFFFFFF,
                                 e.arg(3) & 1))

    msg = e.alloc(16, b"Counter\0")
    unk = e.alloc(4, b"?\0")
    e.hook(e.syms[SYM["rand"]], h_rand)
    sa = e.syms[SYM["start_action"]]
    e.uc.hook_add(emu_core.UC_HOOK_CODE, h_start_action, begin=sa, end=sa)
    e.uc.ctl_remove_cache(sa, sa + 4)
    e.stub(SYM["start_script"], 0)
    e.stub(SYM["script_exec"], 0)
    e.hook(e.syms[SYM["sysmsg"]], lambda emu: msg if (emu.arg(1) & 0xFFFFFFFF) == 0x13A else unk)
    act_p = e.alloc(ACT)

    def s32(v):
        return struct.pack("<i", v)

    def word(buf, off, v):
        struct.pack_into("<i", buf, off, v)

    def bits(n, density):
        return bytes(sum(1 << b for b in range(8) if rng.random() < density) for _ in range(n))

    def member_ptr(k):
        return ROSTER + k * MEMBER

    def make_member(k):
        m = bytearray(rng.choice(roster0))
        m[0x30] = k if rng.random() < 0.8 else rng.randrange(24)
        m[0x34] = rng.randrange(n_jobs)
        for slot in range(0x4E, 0x58, 2):
            v = 0 if rng.random() < 0.4 else (rng.choice(flag2000) if rng.random() < 0.2 else rng.randrange(1, 0x280))
            m[slot:slot + 2] = struct.pack("<h", v)
        m[0x9C:0xAC] = bits(16, rng.choice((0.05, 0.3, 0.7)))
        struct.pack_into("<I", m, 0xAC, rng.getrandbits(32) if rng.random() < 0.5 else 0)
        for j in range(0x14):
            m[0xC4 + j] = rng.choice((0, 0, 1, 5, 19, 20, 0xFF))
            m[0xD8 + j] = rng.choice((0, 1, 5, 19, 20, 30))
        m[0x12C] = rng.getrandbits(8) if rng.random() < 0.4 else 0
        word(m, 0x13C, rng.choice((0, 0, 50, 100, rng.randrange(-10, 120))))
        for off in (0x160, 0x164, 0x168, 0x16C, 0x170):
            word(m, off, rng.choice((0, 0, 0, 10, 50, 100, rng.randrange(-60, 300))))
        n = rng.choice((0, 0, 1, 3, 5, 8, 20, 0x3F, -1))
        struct.pack_into("<h", m, 0x412, n)
        for i in range(0x40):
            struct.pack_into("<h", m, 0x414 + 2 * i,
                             rng.choice((0, rng.randrange(1, 0x40), rng.randrange(1, 0x50), -1, -3)) if i < max(n, 0) else 0)
        return bytes(m)

    cases, blob = [], bytearray()
    ops = [1] * 5 + [2] * 4 + [3] * 4 + [4] * 4 + [5] * 2 + [6] * 2 + [7] * 1 + [8] * 4
    for _ in range(n_cases):
        op = rng.choice(ops)
        a1 = a2 = 0
        bag = rng.randrange(3)
        rates = [100, 100, 100] if rng.random() < 0.6 else [rng.choice((50, 100, 150, 200, 0)) for _ in range(3)]
        money = [rng.choice((0, 100, 5000, 99999990, rng.randrange(0, 10**6))) for _ in range(3)]
        pab = [bits(16, rng.choice((0, 0.05, 0.3))) for _ in range(3)]
        sel = bytes(rng.getrandbits(8) for _ in range(0x204)) if rng.random() < 0.5 else bytes(0x204)
        rolls = [rng.getrandbits(32) for _ in range(64)]
        members = {}
        act = bytearray(ACT)
        bimg = bytearray(BSIZE)
        for k in range(13):  # the action queue CheckCounter's SetStartAction fills (-1 free)
            word(bimg, 0x8138 + 4 * k, -1 if rng.random() < 0.7 else rng.randrange(24))
        word(bimg, 0x8130, rng.randrange(0, 40))
        if op == 1:
            k = rng.randrange(24)
            members[k] = make_member(k)
            r = members[k][0x30]
            if r not in members:
                members[r] = make_member(r)
            word(act, 0x10, k if rng.random() < 0.95 else -1)
            f = 0
            if rng.random() < 0.3:
                f |= 1 << 30
                if rng.random() < 0.4:
                    f |= 1 << 29
            word(act, 0xC0, f | (rng.getrandbits(8) if rng.random() < 0.3 else 0))
            cnt = rng.choice((0, 1, 2, 3, 4))
            word(act, 0x3F4, cnt)
            for j in range(4):
                word(act, 0x3F8 + 4 * j, rng.randrange(1, n_passive) if j < cnt else -1)
            word(act, 0x2B0, rng.randrange(-5, 70))
            for j in range(0x40):
                if rng.random() < 0.1:
                    word(act, 0x2B4 + 4 * j, rng.randrange(-5, 70))
        elif op == 2:
            k = rng.randrange(24)
            members[k] = make_member(k)
            act[0] = rng.choice((0, 1, 1, 1))
            word(act, 0x10, k)
            word(act, 0x14, rng.choice((0, 0, 0, 1)))
            act[0xBD] = rng.getrandbits(8) if rng.random() < 0.2 else 0
            act[0xB9] = rng.getrandbits(8) if rng.random() < 0.2 else 0
            word(act, 0x174, -1 if rng.random() < 0.6 else rng.randrange(0, 50))
            word(act, 0x17C, 0 if rng.random() < 0.3 else (rng.choice(long_range) if rng.random() < 0.5 else rng.randrange(1, 0x280)))
            for off in (0x164, 0x168):
                word(act, off, rng.choice((0, -1, rng.choice(long_range), rng.choice(long_range), rng.randrange(1, 0x280))))
            for off in (0x16C, 0x170):
                word(act, off, rng.choice((-1, 0, 1, 2, 30)))
            act[0x15C] = rng.choice((0, 0, 1))
            p = rng.randrange(24)
            if p not in members:
                members[p] = make_member(p)
            struct.pack_into("<Q", act, 8, member_ptr(p))
        else:
            # A BattleClass with 13 actors: 0..4 party (MEMBER_STATUS pointers), 5..12 enemies.
            for i in range(13):
                a = ACT0 + i * ACT
                present = rng.random() < (0.85 if i < 5 else 0.5)
                bimg[a] = 1 if present else 0
                side = (0 if i < 5 else 1) if rng.random() < 0.95 else rng.randrange(3)
                word(bimg, a + 0x14, side)
                word(bimg, a + 0x4, rng.randrange(24))
                word(bimg, a + 0x10, rng.randrange(n_mon) if side == 1 else rng.randrange(24))
                word(bimg, a + 0x18, rng.randrange(10))
                word(bimg, a + 0xB4, rng.choice((0, 0, 0, 0x40, 0x80, 0x200, 0x400, 0x1000, rng.getrandbits(16))))
                word(bimg, a + 0xB8, rng.choice((0, 0, 0x10000, 2, 0x10002, rng.getrandbits(32) - 2**31)))
                word(bimg, a + 0xBC, rng.choice((0, 1 << 23, 1 << 24, 3 << 23, rng.getrandbits(32) - 2**31)))
                word(bimg, a + 0xA8, rng.randrange(0, 200))
                bimg[a + 0x1A4] = rng.choice((0, 1, 1, 3))
                if rng.random() < 0.7:
                    j = rng.randrange(13)
                    struct.pack_into("<Q", bimg, a + 0x4F0, B + ACT0 + j * ACT)
                if i < 5:
                    k = rng.randrange(24)
                    if k not in members:
                        members[k] = make_member(k)
                    struct.pack_into("<Q", bimg, a + 8, member_ptr(k))
            bimg[0x7DF0] = rng.choice((0, 0, 0, 1, 2))
            bimg[0x7DED] = rng.choice((0, 8, rng.getrandbits(8)))
            for off in (0x7E04, 0x7E08, 0x7E0C):
                word(bimg, off, rng.choice((0, 0, 1, 10, 500, 9999990, rng.randrange(-100, 100000))))
            n_items = rng.choice((0, 0, 1, 3, 9, 10, 11, -1))
            word(bimg, 0x7E2C, n_items)
            pool = [rng.randrange(1, 300) for _ in range(4)]
            for j in range(10):
                word(bimg, 0x7E30 + 4 * j, rng.choice(pool) if j < max(n_items, 0) or rng.random() < 0.1 else 0)
                word(bimg, 0x7E58 + 4 * j, rng.randrange(0, 5))
            for off in (0xA8, 0xAC, 0xB0, 0xB4, 0xB8, 0xBC, 0xC0, 0x7DF4):
                word(bimg, off, rng.getrandbits(16))
            if op == 3 and rng.random() < 0.6:
                # A party member just hit by an enemy, ready to counter.
                i = rng.randrange(5)
                a = ACT0 + i * ACT
                bimg[a] = 1
                word(bimg, a + 0x14, 0)
                word(bimg, a + 0xB4, 0)
                word(bimg, a + 0xB8, rng.choice((0, 0, 0x10000)))
                word(bimg, a + 0xBC, (1 << 23) | rng.choice((0, 1 << 24)))
                bimg[a + 0x1A4] = 1
                j = rng.randrange(5, 13)
                struct.pack_into("<Q", bimg, a + 0x4F0, B + ACT0 + j * ACT)
                word(bimg, ACT0 + j * ACT + 0x14, 1)
                word(bimg, ACT0 + j * ACT + 0xB4, rng.choice((0, 0, 0, 0x40)))
                k = (struct.unpack_from("<Q", bimg, a + 8)[0] - ROSTER) // MEMBER
                m = bytearray(members[k])
                word(m, 0x13C, rng.choice((50, 100, rng.randrange(1, 100))))
                members[k] = bytes(m)
                bimg[0x7DF0] &= ~1
            if op == 4:
                a1 = rng.randrange(5, 13) if rng.random() < 0.9 else rng.randrange(13)
                if rng.random() < 0.6:
                    rolls[0] = rng.randrange(0, 0x1000)  # a roll under the drop chance
                if rng.random() < 0.8:
                    word(bimg, ACT0 + a1 * ACT + 0x14, 1)
                    word(bimg, ACT0 + a1 * ACT + 0x10, rng.choice(droppers))
            elif op == 5:
                a1 = rng.choice(pool + [rng.randrange(-2, 400), 0])
            elif op == 6:
                a1, a2 = rng.randrange(3), rng.choice((0, 1, 7, 100, 999, 123456, -50, 2**31 - 1, rng.randrange(-10**5, 10**7)))
            elif op == 8:
                word(bimg, 0x6E00, 1)
                bimg[0x6E7B] = 0
        member_blob = bytearray()
        for k, m in members.items():
            member_blob += s32(k) + m
        case = bytearray()
        case += struct.pack("<iiii", op, a1, a2, bag) + struct.pack("<3i", *rates) + struct.pack("<3i", *money)
        for x in pab:
            case += x
        case += sel + struct.pack("<QQ", B, ROSTER)
        case += s32(len(rolls)) + struct.pack("<%dI" % len(rolls), *rolls)
        case += s32(len(members)) + member_blob + bytes(act) + bytes(bimg)
        blob += case
        cases.append((op, a1, a2, bag, rates, money, pab, sel, rolls, members, bytes(act), bytes(bimg)))
    cin, cout = os.path.join(td, "cases.bin"), os.path.join(td, "out.bin")
    open(cin, "wb").write(blob)
    r = subprocess.run([cases_bin, boot_path, cin, cout], capture_output=True, text=True)
    if r.returncode:
        print("emu_btlcmd: btlcmd_cases failed (%d): %s" % (r.returncode, r.stderr.strip()[-400:]))
        return 1
    port = open(cout, "rb").read()
    rec = 4 * 3 + 12 * 4 + 12 + 0x204 + ACT + BSIZE
    per, mism, cover = {}, 0, {}
    zero_roster = bytes(24 * MEMBER)
    for i, (op, a1, a2, bag, rates, money, pab, sel, rolls, members, act, bimg) in enumerate(cases):
        e.uc.mem_write(ROSTER, zero_roster)
        for k, m in members.items():
            e.uc.mem_write(ROSTER + k * MEMBER, m)
        e.w32(G + 0x21730, bag)
        for k in range(3):
            e.w32(G + 0x169D4 + 4 * k, rates[k])
            e.w32(G + 0x21488 + 4 * k, money[k])
            e.uc.mem_write(G + 0x214F4 + 16 * k, pab[k])
        e.uc.mem_write(SEL, sel)
        e.uc.mem_write(act_p, act)
        e.uc.mem_write(B, bimg)
        state["rolls"], state["used"], state["actions"] = rolls, 0, []
        ret = 0
        if op == 1:
            e.call(SYM["ability"], B, act_p)
        elif op == 2:
            ret = e.call(SYM["range"], B, act_p) & 1
        elif op == 3:
            ret = e.call(SYM["counter"], B) & 1
        elif op == 4:
            e.call(SYM["enemy"], B, B + ACT0 + a1 * ACT)
        elif op == 5:
            e.call(SYM["item"], B, a1 & 0xFFFFFFFF)
        elif op == 6:
            e.call(SYM[("exp", "gil", "ap")[a1]], B, a2 & 0xFFFFFFFF)
        elif op == 7:
            e.call(SYM["init"], B)
        elif op == 8:
            e.call(SYM["win"], B)
        emu = {
            "ret": ret, "used": state["used"], "actions": state["actions"][:4], "n_actions": len(state["actions"]),
            "money": [e.r32(G + 0x21488 + 4 * k) for k in range(3)],
            "sel": bytes(e.uc.mem_read(SEL, 0x204)), "act": bytes(e.uc.mem_read(act_p, ACT)),
            "b": bytes(e.uc.mem_read(B, BSIZE)),
        }
        p = port[i * rec:(i + 1) * rec]
        o = 0
        p_ret, p_used, p_na = struct.unpack_from("<iii", p, o)
        o += 12
        p_actions = [struct.unpack_from("<iii", p, o + 12 * k) for k in range(4)]
        o += 48
        p_money = list(struct.unpack_from("<3i", p, o))
        o += 12
        p_sel = p[o:o + 0x204]
        o += 0x204
        p_act = p[o:o + ACT]
        o += ACT
        p_b = p[o:o + BSIZE]
        e_actions = [tuple(x) for x in emu["actions"]] + [(-1, -1, -1)] * (4 - len(emu["actions"]))
        diffs = []
        if p_ret != emu["ret"]:
            diffs.append("ret port %d emu %d" % (p_ret, emu["ret"]))
        if p_used != emu["used"]:
            diffs.append("rand calls port %d emu %d" % (p_used, emu["used"]))
        if p_na != emu["n_actions"] or [tuple(x) for x in p_actions] != e_actions:
            diffs.append("actions port %s emu %s" % (p_actions[:p_na], emu["actions"]))
        if p_money != emu["money"]:
            diffs.append("money port %s emu %s" % (p_money, emu["money"]))
        if p_sel != emu["sel"]:
            diffs.append("select list bytes %s" % [hex(j) for j in range(0x204) if p_sel[j] != emu["sel"][j]][:6])
        if p_act != emu["act"]:
            diffs.append("BTLACT bytes %s" % [hex(j) for j in range(ACT) if p_act[j] != emu["act"][j]][:6])
        p_b = p_b[:0x8198] + bytes(16) + p_b[0x81A8:]  # SetBtlEquipParam's scratch item pointers (unmodelled)
        emu["b"] = emu["b"][:0x8198] + bytes(16) + emu["b"][0x81A8:]
        if p_b != emu["b"]:
            diffs.append("BattleClass bytes %s" % [hex(j) for j in range(BSIZE) if p_b[j] != emu["b"][j]][:6])
        c = cover.setdefault(op, {})
        if op == 1:
            c["random-ability path"] = c.get("random-ability path", 0) + (emu["used"] > 0)
            c["commands > 0"] = c.get("commands > 0", 0) + (struct.unpack_from("<i", emu["act"], 0x2B0)[0] > 0)
        elif op in (2, 3):
            c["true"] = c.get("true", 0) + emu["ret"]
            if op == 3:
                c["counters"] = c.get("counters", 0) + (emu["n_actions"] > 0)
        elif op == 4:
            c["item dropped"] = c.get("item dropped", 0) + (emu["b"][0x7E2C:0x7E80] != bimg[0x7E2C:0x7E80])
        elif op == 8:
            st = struct.unpack_from("<i", emu["b"], 0x6E00)[0]
            c["state %d" % st] = c.get("state %d" % st, 0) + 1
            c["gil paid"] = c.get("gil paid", 0) + (emu["money"] != money)
        t = per.setdefault(op, [0, 0])
        t[0] += 1
        if diffs:
            t[1] += 1
            mism += 1
            if mism <= 10:
                print("emu_btlcmd: MISMATCH case %d %s(%d, %d): %s" % (i, NAMES[op], a1, a2, "; ".join(diffs)))
    for op in sorted(per):
        cov = ", ".join("%s %d" % kv for kv in sorted(cover.get(op, {}).items()))
        print("emu_btlcmd: %-26s %5d cases, %d mismatches%s" % (NAMES[op], per[op][0], per[op][1],
                                                                 " (" + cov + ")" if cov else ""))
    print("emu_btlcmd: %d cases, %d mismatches" % (len(cases), mism))
    return 1 if bad or mism else 0


if __name__ == "__main__":
    sys.exit(main())
