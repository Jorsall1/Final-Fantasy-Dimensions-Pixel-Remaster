#!/usr/bin/env python3
"""emu_btlinit.py -- the battle setup chain's parity (game/battle_core.cpp, Milestone 56).

Boots the original game data under unicorn (emu_core.Emu.boot runs the real
GameClass::LoadBootData), then runs random cases through the original functions and the port
(tools/parity/btlinit_cases) and compares the return value, the GameClass::Rand bounds in order,
the hooked calls in order, the whole BattleClass image (but SetBtlEquipParam's scratch item
pointers +0x8198..+0x81a7), the 24-member roster, GameClass+0x21400 (SetMemberEquipStatus's
stat copy), the 16 sprite objects (but +0x8..+0x17, the object manager's list links) and the
guest list:

  1 BattleClass::InitBtl              @ 0x383e2c (everything below real but CalcBattleFieldParam)
  2 BattleClass::InitBtlPlayerParam   @ 0x399798 (SetBtlPlayerParam, SetJobStatus real;
                                                  FieldClass::SetPartyMember recorded)
  3 BattleClass::InitBtlEnemyParam    @ 0x399a48 (SetBtlEnemyParam real)
  4 BattleClass::InitBtlStatus        @ 0x399ac8
  5 BattleClass::AppearBtlCharacter   @ 0x399f20 (SetChrWaitAnim, SetChrStatusNoDisp, SetMagicStatus,
                                                  MtxObjCtrl::SetMove, MtxAnmCtrl::SetAnimeID real)
  6 BattleClass::SetStartATB          @ 0x39a350 (InitATBWait real)
  7 BattleClass::InitBaseTimer        @ 0x39b758
  8 BattleClass::CheckEnemyPosition   @ 0x3919a4
  9 BattleClass::CalcBattleFieldParam @ 0x391728 (GetMgcData real)

Hooks (both sides record them; codes as in btlinit_cases.cpp): SetStatusPal (but SetBtlPlayerParam's,
which the port leaves to the presentation layer), EffectPlay (the wait effect: returns 0), the
background palette load (the snprintf wrapper 0x388eb8 + ReadResourceImageForICP), ReserveBGM,
StartBattleScript (a per-case mask) / BattleScriptExec, the opening script word (GetBuffToWord),
FieldClass::SetPartyMember, MtxAnmManager / MtxObjManager::Exec. GetObjManager is a fake manager
whose free list pops the 16 case objects in order (the port's NewObject hands out the same).
SetBtlPlayerModel / SetBtlEnemyModel / MtxAnmCtrl::Initialize / CopyAnimeData are stubbed
(presentation).

usage: emu_btlinit.py <libjniproxy.so> <main.obb> <btlinit_cases> [cases] [seed]
EMU_OPS=a,b runs only those ops; EMU_MISSING=1 lists the instructions not run.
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
from unicorn.arm64_const import UC_ARM64_REG_LR

G = emu_core.GAME
B = G + 0x44D90
MEMBER = 0x4C4
ROSTER = G + 0x1A180
ACT = 0x840
BSIZE = 0x8BD0
ACT0 = 0x1A8
NOBJ, OSIZE, GSIZE = 16, 0x200, 0x80
NBOUNDS, NCALLS = 16, 96
NAMES = {1: "InitBtl", 2: "InitBtlPlayerParam", 3: "InitBtlEnemyParam", 4: "InitBtlStatus",
         5: "AppearBtlCharacter", 6: "SetStartATB", 7: "InitBaseTimer", 8: "CheckEnemyPosition",
         9: "CalcBattleFieldParam"}
SYM = {1: "_ZN11BattleClass7InitBtlEv", 2: "_ZN11BattleClass18InitBtlPlayerParamEv",
       3: "_ZN11BattleClass17InitBtlEnemyParamEv", 4: "_ZN11BattleClass13InitBtlStatusEv",
       5: "_ZN11BattleClass18AppearBtlCharacterEv", 6: "_ZN11BattleClass11SetStartATBEv",
       7: "_ZN11BattleClass13InitBaseTimerEv", 8: "_ZN11BattleClass18CheckEnemyPositionEv",
       9: "_ZN11BattleClass20CalcBattleFieldParamEv"}
RANGES = {"InitBtl": (0x383E2C, 0x384160), "InitBtlPlayerParam": (0x399798, 0x399A48),
          "InitBtlEnemyParam": (0x399A48, 0x399AC8), "InitBtlStatus": (0x399AC8, 0x399F20),
          "AppearBtlCharacter": (0x399F20, 0x39A350), "SetStartATB": (0x39A350, 0x39A53C),
          "InitBaseTimer": (0x39B758, 0x39B884), "CheckEnemyPosition": (0x3919A4, 0x391AE4),
          "CalcBattleFieldParam": (0x391728, 0x391918)}
PLAYER_PARAM = (0x39AB30, 0x39AD48)


def main():
    so, obb_path, cases_bin = sys.argv[1:4]
    n_cases = int(sys.argv[4]) if len(sys.argv) > 4 else 3000
    rng = random.Random(int(sys.argv[5]) if len(sys.argv) > 5 else 56)
    e = emu_core.Emu(so)
    if e.boot(obb_path) != 1:
        print("emu_btlinit: LoadBootData failed")
        return 1
    boot = obbmod.Obb(obb_path).read("boot_data.dat")
    with tempfile.TemporaryDirectory() as td:
        boot_path = os.path.join(td, "boot_data.dat")
        open(boot_path, "wb").write(boot)
        return run(e, cases_bin, boot_path, td, n_cases, rng)


def run(e, cases_bin, boot_path, td, n_cases, rng):
    n_mon = e.r32(G + 0x343B8)
    n_passive = e.r32(G + 0x34408)
    n_jobs = e.r32(G + 0x4DDC8)
    mon_ptr = e.r64(G + 0x34398)
    mons = [bytes(e.uc.mem_read(mon_ptr + i * 0x50, 0x50)) for i in range(n_mon)]
    items = [bytes(e.uc.mem_read(G + 0x25380 + i * 0x60, 0x60)) for i in range(0x280)]
    weapons = [i for i in range(1, 0x280) if items[i][0x10] < 0x10] or [1]
    others = [i for i in range(1, 0x280) if items[i][0x10] >= 0x10] or [1]
    mg_ptr = e.r64(G + 0x343C0)
    field_magic = [i for i in range(1, 511) if struct.unpack_from("<h", e.uc.mem_read(mg_ptr + i * 0x58 + 0x2E, 2))[0]]
    roster0 = [bytes(e.uc.mem_read(ROSTER + i * MEMBER, MEMBER)) for i in range(24)]
    slots_p = e.r64(0x45CA60)
    slots0 = e.r32(slots_p)
    nosurprise = [i for i in range(n_mon) if mons[i][0x25] & 6]
    print("emu_btlinit: %d monsters (%d with no-surprise bits), %d passives, %d jobs, party slots %d, "
          "%d field-effect spells" % (n_mon, len(nosurprise), n_passive, n_jobs, slots0, len(field_magic)))

    objs_p, guest_p, mgr = e.alloc(NOBJ * OSIZE), e.alloc(GSIZE), e.alloc(0x40)
    buf = e.alloc(0x40, bytes(0x40))
    state = {"rolls": [], "used": 0, "bounds": [], "calls": [], "word": -1, "mask": 0}

    def act_index(p):
        d = p - B - ACT0
        return d // ACT if d % ACT == 0 and 0 <= d < 13 * ACT else -2

    def h_rand(emu):
        n = emu.arg(1) & 0xFFFFFFFF
        n = n - (1 << 32) if n & 0x80000000 else n
        k = state["used"]
        state["used"] += 1
        state["bounds"].append(n)
        r = state["rolls"][k] if k < len(state["rolls"]) else 0
        return r % n if n > 0 else 0

    def lr():
        return e.uc.reg_read(UC_ARM64_REG_LR)

    def h_pal(emu):
        if not PLAYER_PARAM[0] <= lr() < PLAYER_PARAM[1]:
            state["calls"] += [1, act_index(emu.arg(1))]
        return 0

    def h_efc(emu):
        state["calls"].append(2)
        return 0

    def h_fmt(emu):  # the snprintf wrapper (buf, 0x40, "btlbg%d_%d.dat", bg, pal)
        a, b = emu.arg(3) & 0xFFFFFFFF, emu.arg(4) & 0xFFFFFFFF
        state["calls"] += [3, a - (1 << 32) if a >> 31 else a, b - (1 << 32) if b >> 31 else b]
        return 0

    def h_bgm(emu):
        v = emu.arg(1) & 0xFFFFFFFF
        state["calls"] += [4, v - (1 << 32) if v >> 31 else v]
        return 0

    def h_start(emu):
        k = act_index(emu.arg(2))
        kind, arg = emu.arg(3) & 0xFFFFFFFF, emu.arg(4) & 0xFFFFFFFF
        state["calls"] += [5, k, kind, arg - (1 << 32) if arg >> 31 else arg]
        return 1 if k >= 0 and (state["mask"] >> k) & 1 else 0

    def h_exec(emu):
        state["calls"].append(6)
        return 0

    def h_word(emu):
        state["calls"] += [7, e.r32(B + 0x8BC0)]
        return state["word"] & 0xFFFFFFFF

    def h_party(emu):
        a, b = emu.arg(1) & 0xFFFFFFFF, emu.arg(2) & 0xFFFFFFFF
        state["calls"] += [8, a - (1 << 32) if a >> 31 else a, b - (1 << 32) if b >> 31 else b]
        return 0

    def rec(code):
        def f(emu):
            state["calls"].append(code)
            return 0
        return f

    e.hook(e.syms["_ZN9GameClass4RandEi"], h_rand)
    e.hook(e.syms["_ZN11BattleClass12SetStatusPalER6BTLACT"], h_pal)
    e.hook(0x3980A0, h_efc)  # BattleClass::EffectPlay (SetChrWaitAnim's wait effect)
    e.hook(0x388EB8, h_fmt)
    e.stub("_ZN16PaletteCtrlClass23ReadResourceImageForICPEPKci", 0)
    e.hook(e.syms["_ZN14SoundCtrlClass10ReserveBGMEib"], h_bgm)
    e.hook(e.syms["_ZN11BattleClass17StartBattleScriptEiR6BTLACTii"], h_start)
    e.hook(e.syms["_ZN11BattleClass16BattleScriptExecEv"], h_exec)
    e.hook(e.syms["_ZN13BufferControl3GetEv"], lambda emu: buf)
    e.hook(e.syms["_Z13GetBuffToLongPci"], lambda emu: 0)
    e.hook(e.syms["_Z13GetBuffToWordPci"], h_word)
    e.hook(e.syms["_ZN10FieldClass14SetPartyMemberEii"], h_party)
    e.hook(e.syms["_ZN13MtxAnmManager4ExecEv"], rec(9))
    e.hook(e.syms["_ZN13MtxObjManager4ExecEv"], rec(10))
    e.hook(e.syms["_Z13GetAnmManagerv"], lambda emu: 0)
    e.hook(e.syms["_Z13GetObjManagerv"], lambda emu: mgr)
    for name in ("_ZN11BattleClass17SetBtlPlayerModelER6BTLACT", "_ZN11BattleClass16SetBtlEnemyModelER6BTLACTiib",
                 "_ZN10MtxAnmCtrl10InitializeEv", "_ZN10MtxAnmCtrl13CopyAnimeDataEPS_"):
        e.stub(name, 0)
    seen = set()

    def h_cov(uc, addr, size, _):
        seen.add(addr)
    for lo, hi in RANGES.values():
        e.uc.hook_add(emu_core.UC_HOOK_CODE, h_cov, begin=lo, end=hi - 1)
        e.uc.ctl_remove_cache(lo, hi)

    def s16(v):
        return struct.pack("<h", v)

    def w32(buf_, off, v):
        struct.pack_into("<I", buf_, off, v & 0xFFFFFFFF)

    def f32(buf_, off, v):
        struct.pack_into("<f", buf_, off, v)

    def bits(p, mask=0xFFFFFFFF):
        v = 0
        for b in range(32):
            if rng.random() < p:
                v |= 1 << b
        return v & mask

    def member(k):
        m = bytearray(roster0[k])
        if rng.random() < 0.7:
            m[0x34] = rng.randrange(n_jobs) if rng.random() < 0.5 else m[0x34]
            for slot in range(2):
                pool = rng.choice((weapons, weapons, others))
                m[0x4E + 2 * slot:0x50 + 2 * slot] = s16(0 if rng.random() < 0.3 else rng.choice(pool))
            struct.pack_into("<i", m, 0x38, rng.choice((0, 50, 500, 5000, 200000)))
            struct.pack_into("<iiI", m, 0x118, rng.randrange(0, 900), rng.randrange(0, 200),
                             rng.choice((0, 0, 0, 0x80, 0x10, 0x40, 1, rng.getrandbits(32))))
            struct.pack_into("<i", m, 0x134, rng.choice((0, 0, 1)))
            n = rng.randrange(7)
            m[0x302:0x304] = s16(n)
            for i in range(6):
                m[0x304 + 2 * i:0x306 + 2 * i] = s16(rng.randrange(1, n_passive) if i < n else 0)
        for o in (0x158, 0x15C):  # the sneak / back attack cancel rates (InitBtlStatus alone)
            w32(m, o, rng.choice((0, 0, 0, 30, 50, 100, 100, -5)))
        return bytes(m)

    def objects():
        o = bytearray(NOBJ * OSIZE)
        for i in range(NOBJ):
            base = i * OSIZE
            if rng.random() < 0.3:
                o[base:base + OSIZE] = bytes(rng.getrandbits(8) if rng.random() < 0.1 else 0 for _ in range(OSIZE))
            struct.pack_into("<Q", o, base + 8, objs_p + (i + 1) * OSIZE if i + 1 < NOBJ else 0)
            struct.pack_into("<Q", o, base + 0x10, 0)
            for off in (0x28, 0x2C):
                f32(o, base + off, rng.choice((0.0, 100.0, 300.0, float(rng.randrange(0, 480)), rng.uniform(-50, 500))))
            w = rng.choice((16.0, 32.0, 48.0, 64.0, 96.0, 33.0, 47.5, float(rng.randrange(8, 160))))
            h = rng.choice((16.0, 32.0, 48.0, 64.0, 96.0, 25.0, 60.5, float(rng.randrange(8, 160))))
            f32(o, base + 0xB0, w)
            f32(o, base + 0xB4, h)
        return o

    def party_lists():
        party = rng.choice((0, 0, 0, 1, 2))
        ps = [-1] * 24
        for p in range(3):
            for s in range(8):
                ps[p * 8 + s] = rng.randrange(24) if rng.random() < 0.7 else -1
        return party, ps

    def guest_list(ps, party):
        """The +0x8bb8 list: 5 pointers to {member, the actor's +0x18}; some already in the party."""
        g = bytearray(GSIZE)
        for k in range(5):
            struct.pack_into("<Q", g, 8 * k, guest_p + 0x40 + 8 * k)
            r = rng.random()
            if r < 0.4:
                mid = -1
            elif r < 0.7:
                mid = ps[party * 8 + rng.randrange(5)]
            else:
                mid = rng.randrange(24)
            struct.pack_into("<ii", g, 0x40 + 8 * k, mid, rng.randrange(-2, 12))
        return g

    def present_actor(b, k, side):
        a = ACT0 + k * ACT
        b[a] = 1
        w32(b, a + 4, k if rng.random() < 0.95 else rng.randrange(13))
        w32(b, a + 0x14, side)
        return a

    cases, blob = [], bytearray()
    ops = [1] * 6 + [2] * 4 + [3] * 3 + [4] * 5 + [5] * 6 + [6] * 4 + [7] * 2 + [8] * 4 + [9] * 4
    keep = {int(x) for x in os.environ["EMU_OPS"].split(",")} if os.environ.get("EMU_OPS") else None
    for _ in range(n_cases):
        op = rng.choice(ops)
        if keep and op not in keep:
            rng.random()
            continue
        game_mode = rng.choice((0, 0, 0, 1, 1, 2))
        slots = slots0 if rng.random() < 0.85 else rng.choice((4, 3, 1, 0))
        speed, c154 = rng.randrange(6), rng.randrange(6)
        party, ps = party_lists()
        roster = [member(k) for k in range(24)]
        objs = objects()
        guest = bytearray(GSIZE)
        bimg = bytearray(BSIZE)
        for _j in range(40):  # stale bytes the functions must overwrite (or leave)
            bimg[rng.randrange(BSIZE)] = rng.getrandbits(8)
        for k in range(13):
            w32(bimg, ACT0 + k * ACT + 4, k)  # the actor's slot (the constructor's)
            bimg[ACT0 + k * ACT + 0x188:ACT0 + k * ACT + 0x190] = bytes(8)  # no effect object (the manager's list)
        word, mask = -1, 0
        rolls = [rng.getrandbits(32) for _ in range(48)]
        if op in (1, 4) and rng.random() < 0.4:  # the surprise rolls' edges (preemptive 0xe0.., back 0xbf..)
            rolls[0] = rng.choice((rng.randrange(0xE0, 0x100), rng.randrange(0xE1, 0x100), 0xE0, 0xFF, 0xFF, 0xFF))
            rolls[1] = rng.choice((rng.randrange(0xBF, 0x100), rng.randrange(0, 0xBF), 0xBF, 0xBE))
        if op in (1, 2, 3):
            n = rng.choice((1, 1, 2, 3, 4, 5, 6, 8, 0))
            w32(bimg, 0x6CEC, n)
            for k in range(8):
                mon = rng.choice(nosurprise) if nosurprise and rng.random() < 0.15 else rng.randrange(n_mon)
                flags = rng.choice((0, 0, 0, 0, 1, 2, 3))
                struct.pack_into("<iiii", bimg, 0x6CF0 + 16 * k, mon, rng.randrange(0, 240), rng.randrange(0, 200), flags)
            if op != 3 and rng.random() < 0.3:
                guest = guest_list(ps, party)
                struct.pack_into("<Q", bimg, 0x8BB8, guest_p)
            else:
                struct.pack_into("<Q", bimg, 0x8BB8, 0)
            bimg[0x7DE8] = rng.choice((0, 0, 0, 0, 1, 2, 4, 8, 0x80, 0x10))
            for off in (0x7DC8, 0x7DCC, 0x7DD0):
                w32(bimg, off, rng.randrange(0, 40))
            w32(bimg, 0x8BC0, rng.choice((0, 0, 0, 1, 3, 17, -1)))
            word = rng.choice((-1, -1, 0, 5))
            mask = rng.getrandbits(13)
            if op == 2:
                for k in range(5):  # some actors left present (pass 2's free-slot search)
                    if rng.random() < 0.2:
                        bimg[ACT0 + k * ACT] = 1
        elif op in (4, 6, 7):
            for k in range(13):
                if rng.random() < (0.8 if k < 5 else 0.5):
                    a = present_actor(bimg, k, 0 if k < 5 else 1)
                    if rng.random() < 0.03:
                        bimg[a] = rng.choice((2, 0x80))
                    w32(bimg, a + 0x28, rng.choice((1, 5, 20, 50, 99, rng.randrange(0, 120))) if k >= 5 or rng.random() < 0.5
                        else rng.choice((99, 255, 400)))
                    w32(bimg, a + 0x68, rng.choice((1, 10, 30, 60, 99, rng.randrange(0, 255))))
                    w32(bimg, a + 0xA4, 0 if rng.random() < 0.85 else rng.choice((2, 4, 6)))
                    bimg[a + 0xB4] = rng.choice((0, 0, 0, 0, 0x40, 0x80, 1))
                    w32(bimg, a + 0xBC, bits(0.05) if rng.random() < 0.3 else 0)
                    w32(bimg, a + 0xC0, bits(0.05) if rng.random() < 0.3 else 0)
                    w32(bimg, a + 0x13C, rng.choice((100, 100, 50, 150, 0)))
                    w32(bimg, a + 0x40C, rng.randrange(0, 2000))
                    if k < 5:
                        struct.pack_into("<Q", bimg, a + 8, ROSTER + rng.randrange(24) * MEMBER)
            bimg[0x7DE8] = rng.choice((0, 0, 0, 0, 0, 1, 2, 4, 3, 8, 0x10))
            if op == 4 and rng.random() < 0.25:  # a back / sneak attack that the members' rates do not cancel
                bimg[0x7DE8] = 0
                for k in range(13):
                    w32(bimg, ACT0 + k * ACT + 0xA4, 0)
                rolls[0], rolls[1] = 0xFF, rng.choice((0xFF, 0x10))
                rolls[2:8] = [99] * 6
            w32(bimg, 0x7DE0, rng.choice((60, 76, 90, 100, 112, 124)))
            w32(bimg, 0x7E8C, rng.randrange(1, 100))
        elif op == 5:
            for k in range(13):
                if rng.random() < (0.8 if k < 5 else 0.5):
                    a = present_actor(bimg, k, (0 if k < 5 else 1) if rng.random() < 0.95 else rng.choice((0, 1, 2)))
                    struct.pack_into("<Q", bimg, a + 0x648, objs_p + k * OSIZE)
                    w32(bimg, a + 0xA0, rng.choice((0, 0, 1, 1, 2)))
                    w32(bimg, a + 0x63C, rng.randrange(0, 480))
                    w32(bimg, a + 0x640, rng.randrange(0, 300))
                    w32(bimg, a + 0xB4, rng.choice((0, 0, 0, 0x40, 0x80, 0x400, 0x10, 1, 0x1000)))
                    w32(bimg, a + 0xB8, rng.choice((0, 0, 0, 2, 0x20000, 0x100000, 1)))
                    w32(bimg, a + 0xBC, rng.choice((0, 0, 0x8000, 0x80 << 8, bits(0.05))))
                    bimg[a + 0xBA] = rng.choice((0, 0, 0, 1))
                    bimg[a + 0x628] = rng.choice((0, 0, 0, 1))
                    w32(bimg, a + 0x608, rng.choice((0, 0, 1, 2, -1, 5)))
                    bimg[a + 0x504] = rng.choice((0, 0, 1))
                    bimg[a + 0x506] = rng.choice((0, 0, 1))
                    w32(bimg, a + 0x638, rng.randrange(0, 14))
                    w32(bimg, a + 0x190, rng.choice((0, 0, 0, 1, 5)))
                    w32(bimg, a + 0x9C, (1 << rng.randrange(18)) if rng.random() < 0.15 else 0)
                    if game_mode == 2 and k < 5 and rng.random() < 0.4:  # already standing at the walk-in end
                        w32(bimg, a + 0x14, 0)
                        w32(bimg, a + 0xB4, 0x400)
                        bimg[a + 0xB9] &= ~4
                        w32(bimg, a + 0x63C, 12 * struct.unpack_from("<i", bimg, a + 4)[0] + 0x68)
                    w32(bimg, a + 0x98, bits(0.1, 0x3FFFF) if rng.random() < 0.2 else 0)
                    if k < 5:
                        struct.pack_into("<Q", bimg, a + 8, ROSTER + rng.randrange(24) * MEMBER)
            bimg[0x7DE8] = rng.choice((0, 0, 0, 0, 1, 2, 4, 6, 0x80, 0x81))
            bimg[0x7DEC] = rng.choice((0, 1))
            w32(bimg, 0x7DF8, rng.choice((0, 3, 5, 9)))
            w32(bimg, 0x6CE8, rng.randrange(0, 5))
            w32(bimg, 0x7DE0, rng.choice((60, 90, 124)))
        elif op == 8:
            for k in range(5, 13):
                if rng.random() < 0.7:
                    a = present_actor(bimg, k, 1)
                    struct.pack_into("<Q", bimg, a + 0x648, objs_p + k * OSIZE)
                    bimg[a + 0xB4] = rng.choice((0, 0, 0, 0, 0x40, 0x80))
                    w32(bimg, a + 0x63C, rng.randrange(0, 200) if rng.random() < 0.7 else rng.randrange(60, 90))
                    w32(bimg, a + 0x640, rng.randrange(0, 160) if rng.random() < 0.7 else rng.randrange(60, 90))
                    w32(bimg, a + 0xA0, rng.choice((0, 1, 7)))
        elif op == 9:
            for k in range(13):
                if rng.random() < 0.7:
                    a = present_actor(bimg, k, rng.choice((0, 1)))
                    bimg[a + 0xBA] = rng.choice((0x20, 0x20, 0, 0x21, 0xFF))
                    mid = rng.choice(field_magic) if field_magic and rng.random() < 0.8 else rng.randrange(1, 511)
                    w32(bimg, a + 0x500, mid)
            for off in range(0x11C, 0x190, 4):
                if rng.random() < 0.3:
                    w32(bimg, off, rng.randrange(-200, 200))
            w32(bimg, 0x7DE0, rng.choice((60, 90, 124)))
        case = bytearray()
        case += struct.pack("<6i", op, game_mode, slots, speed, c154, party) + struct.pack("<24i", *ps)
        case += struct.pack("<QQQQ", B, ROSTER, objs_p, guest_p) + struct.pack("<ii", word, mask)
        case += struct.pack("<i", len(rolls)) + struct.pack("<%dI" % len(rolls), *rolls)
        for m in roster:
            case += m
        case += bytes(objs) + bytes(guest) + bytes(bimg)
        blob += case
        cases.append((op, game_mode, slots, speed, c154, party, ps, word, mask, rolls, roster, bytes(objs),
                      bytes(guest), bytes(bimg)))
    cin, cout = os.path.join(td, "cases.bin"), os.path.join(td, "out.bin")
    open(cin, "wb").write(blob)
    r = subprocess.run([cases_bin, boot_path, cin, cout], capture_output=True, text=True)
    if r.returncode:
        print("emu_btlinit: btlinit_cases failed (%d): %s" % (r.returncode, r.stderr.strip()[-400:]))
        return 1
    port = open(cout, "rb").read()
    rec_size = 4 * (2 + NBOUNDS + 1 + NCALLS) + 24 * MEMBER + NOBJ * OSIZE + GSIZE + BSIZE + 32
    per, mism, cover = {}, 0, {}
    pal0 = bytes(e.uc.mem_read(G + 0x21494, 3 * 0x20))
    for i, (op, game_mode, slots, speed, c154, party, ps, word, mask, rolls, roster, objs, guest, bimg) in enumerate(cases):
        for k, m in enumerate(roster):
            e.uc.mem_write(ROSTER + k * MEMBER, m)
        e.w32(G + 8, game_mode)
        e.w32(slots_p, slots)
        e.w32(G + 0x1A150, speed)
        e.w32(G + 0x1A154, c154)
        e.w32(G + 0x21424, party)
        e.uc.mem_write(G + 0x21428, struct.pack("<24i", *ps))
        e.uc.mem_write(G + 0x21400, bytes(32))
        e.uc.mem_write(G + 0x21528, bytes(0x204))
        e.w32(G + 0x21730, 0)
        e.uc.mem_write(G + 0x214F4, bytes(48))
        e.uc.mem_write(G + 0x21494, pal0)
        e.uc.mem_write(objs_p, objs)
        e.uc.mem_write(guest_p, guest)
        e.uc.mem_write(mgr, struct.pack("<QQQ", 0, 0, objs_p))
        e.uc.mem_write(B, bimg)
        state.update(rolls=rolls, used=0, bounds=[], calls=[], word=word, mask=mask)
        try:
            ret = e.call(SYM[op], B)
        except Exception as ex:
            print("emu_btlinit: case %d %s faulted at pc 0x%x: %s" % (i, NAMES[op], e.uc.reg_read(emu_core.UC_ARM64_REG_PC), ex))
            raise
        ret = ret & 1 if op == 1 else 0
        emu = {"ret": ret, "used": state["used"], "bounds": state["bounds"][:NBOUNDS], "calls": state["calls"],
               "roster": bytes(e.uc.mem_read(ROSTER, 24 * MEMBER)), "objs": bytes(e.uc.mem_read(objs_p, NOBJ * OSIZE)),
               "guest": bytes(e.uc.mem_read(guest_p, GSIZE)), "b": bytes(e.uc.mem_read(B, BSIZE)),
               "stat": bytes(e.uc.mem_read(G + 0x21400, 32))}
        p = port[i * rec_size:(i + 1) * rec_size]
        o = 0
        p_ret, p_used = struct.unpack_from("<ii", p, o)
        o += 8
        p_bounds = list(struct.unpack_from("<%di" % NBOUNDS, p, o))
        o += 4 * NBOUNDS
        p_nc = struct.unpack_from("<i", p, o)[0]
        o += 4
        p_calls = list(struct.unpack_from("<%di" % NCALLS, p, o))[:min(p_nc, NCALLS)]
        o += 4 * NCALLS
        p_roster = p[o:o + 24 * MEMBER]
        o += 24 * MEMBER
        p_objs = p[o:o + NOBJ * OSIZE]
        o += NOBJ * OSIZE
        p_guest = p[o:o + GSIZE]
        o += GSIZE
        p_b = p[o:o + BSIZE]
        o += BSIZE
        p_stat = p[o:o + 32]
        diffs = []
        if p_ret != emu["ret"]:
            diffs.append("ret port %d emu %d" % (p_ret, emu["ret"]))
        e_bounds = emu["bounds"] + [0] * (NBOUNDS - len(emu["bounds"]))
        if p_used != emu["used"] or p_bounds != e_bounds:
            diffs.append("rand port %d %s emu %d %s" % (p_used, p_bounds[:p_used], emu["used"], emu["bounds"]))
        if p_nc != len(emu["calls"]) or p_calls != emu["calls"][:NCALLS]:
            diffs.append("calls port %s emu %s" % (p_calls[:24], emu["calls"][:24]))
        if p_roster != emu["roster"]:
            j = next(j for j in range(24 * MEMBER) if p_roster[j] != emu["roster"][j])
            diffs.append("roster member %d +0x%x" % (j // MEMBER, j % MEMBER))
        if p_stat != emu["stat"]:
            diffs.append("stat_base")

        def mask_obj(x):
            x = bytearray(x)
            for k in range(NOBJ):
                x[k * OSIZE + 0x8:k * OSIZE + 0x18] = bytes(16)
            return bytes(x)
        po, eo = mask_obj(p_objs), mask_obj(emu["objs"])
        if po != eo:
            js = [j for j in range(NOBJ * OSIZE) if po[j] != eo[j]]
            diffs.append("objects %s" % ["%d+0x%x" % (j // OSIZE, j % OSIZE) for j in js[:6]])
        if p_guest != emu["guest"]:
            diffs.append("guest list")
        pb = p_b[:0x8198] + bytes(16) + p_b[0x81A8:]
        eb = emu["b"][:0x8198] + bytes(16) + emu["b"][0x81A8:]
        if pb != eb:
            diffs.append("BattleClass bytes %s" % [hex(j) for j in range(BSIZE) if pb[j] != eb[j]][:8])
        c = cover.setdefault(op, {})

        def cnt(key, cond=True):
            c[key] = c.get(key, 0) + (1 if cond else 0)
        sur = emu["b"][0x7DE8]
        if op in (1, 4):
            cnt("rolled", emu["used"] > 0)
            cnt("preemptive", sur & 1 and not bimg[0x7DE8] & 1)
            cnt("back attack", sur & 4 and not bimg[0x7DE8] & 4)
            cnt("sneak attack", sur & 2 and not bimg[0x7DE8] & 2)
        if op in (1, 2):
            cnt("guests", struct.unpack_from("<Q", bimg, 0x8BB8)[0] != 0)
            cnt("SetPartyMember", 8 in emu["calls"][::1])
        if op == 1:
            cnt("script ran", 6 in emu["calls"])
        if op == 5:
            cnt("walk-in moves", any(emu["objs"][k * OSIZE + 0x178] != objs[k * OSIZE + 0x178] for k in range(13)))
            cnt("wait effects", 2 in emu["calls"])
        if op == 8:
            cnt("overlap", any(struct.unpack_from("<i", emu["b"], ACT0 + k * ACT + 0xA0)[0] == 1 and emu["b"][ACT0 + k * ACT]
                               for k in range(5, 13)))
        if op == 9:
            cnt("field values", emu["b"][0x11C:0x14C] != bytes(0x30))
        t = per.setdefault(op, [0, 0])
        t[0] += 1
        if diffs:
            t[1] += 1
            mism += 1
            if mism <= 10:
                print("emu_btlinit: MISMATCH case %d %s: %s" % (i, NAMES[op], "; ".join(diffs)))
    for op in sorted(per):
        cov = ", ".join("%s %d" % kv for kv in sorted(cover.get(op, {}).items()))
        print("emu_btlinit: %-22s %5d cases, %d mismatches%s" % (NAMES[op], per[op][0], per[op][1],
                                                                 " (" + cov + ")" if cov else ""))
    for name, (lo, hi) in RANGES.items():
        n = (hi - lo) // 4
        missing = [hex(a) for a in range(lo, hi, 4) if a not in seen]
        if os.environ.get("EMU_MISSING"):
            print("emu_btlinit: missing", name, " ".join(missing))
        print("emu_btlinit: coverage %-22s %d / %d instructions%s" % (name, n - len(missing), n,
              (" (not run: %s)" % " ".join(missing[:12])) if missing else ""))
    print("emu_btlinit: %d cases, %d mismatches" % (len(cases), mism))
    return 1 if mism else 0


if __name__ == "__main__":
    sys.exit(main())
