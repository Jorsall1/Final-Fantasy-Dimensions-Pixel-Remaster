#!/usr/bin/env python3
"""emu_fusion.py -- Milestone 95: BattleClass::CheckInvokeFusion @ 0x3a2028..0x3a2244 (game/battle_core.cpp) against
libjniproxy.so under unicorn.

The emu_ticks whole-battle replays found it: ChrActionStart asks it, for every party command, whether the command
(kind 1, the command id) or the spell (kind 2) invokes a fusion spell with a partner the member can use now. Each
fusion record (GameClass::GetFusionData: [GameClass+0x4ddf8], 12 bytes, the count +0x4ddf0, from LoadFusionData)
whose spell the member has not learned rolls Rand(256) against its rate, so the port's old -1 stub left the game's
random sequence behind the original's after the first attack.

Boots the real game data (emu_core.Emu.boot: the real LoadFusionData), then runs random cases on both sides: the actor
(a party or monster BTLACT of the battle image, +0x8 a roster record or null), kind / id (most taken from a fusion
record's pair, so the partner checks run), the roster's learned spells (+0x9c.., IsMagicLearn) and usable spells
(+0x2b4.., IsUseMagic), the party-wide learned spells (GameClass+0x21494 + bag * 0x20), the actor's status (+0xb4),
its abilities (+0x3b4..) and hands (+0x164 / +0x168, IsAbilityUse), and the Rand rolls (half of them under the record's
rate); 8% of the cases replace one fusion record on both sides with a synthetic one whose spells are of kind >= 0x11
(no shipped record has one: the gate's kind >= 0x11 branch). Compared: the result and the Rand bounds in order. Real: GetFusionData, IsMagicLearn (both forms), IsUseMagic,
IsAbilityUse, GetCommandAbilityData, GetItemData, GetMgcData. Hooked: GameClass::Rand (the case's rolls).
15% of the cases run GameClass::LearnMagic(int, int) @ 0x3e6fdc instead (the fusion's learning; the MEMBER_STATUS form
@ 0x3e4008 is its tail call): a member 0..23 and a magic -40..299, compared on the whole roster.
Canary: fusion_cases --canary (Rand one more) must mismatch.

usage: emu_fusion.py <libjniproxy.so> <main.obb> <fusion_cases> [cases] [seed]
EMU_CANARY=1 runs the canary; EMU_MISSING=1 lists the instructions not run. Exit 1 on any mismatch or open gate.
"""
import os
import random
import struct
import subprocess
import sys
import tempfile

import emu_core
import obb as obbmod
from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ
from unicorn.arm64_const import UC_ARM64_REG_PC

G = emu_core.GAME
B = G + 0x44D90
ROSTER = G + 0x1A180
MEMBER, ACT, ACT0, BSIZE = 0x4C4, 0x840, 0x1A8, 0x8BD0
RANGE = (0x3A2028, 0x3A2244)
LEARN = (0x3E6FDC, 0x3E7024)  # GameClass::LearnMagic(int, int)
GATES = ("found", "magic_partner", "ability_partner", "second_pair", "status_refused", "learned_skip", "roll_fail",
         "monster", "no_member", "member_off", "synthetic", "learn")


def main():
    so, obb_path, cases_bin = sys.argv[1:4]
    n_cases = int(sys.argv[4]) if len(sys.argv) > 4 else 3000
    rng = random.Random(int(sys.argv[5]) if len(sys.argv) > 5 else 95)
    e = emu_core.Emu(so)
    if e.boot(obb_path) != 1:
        print("emu_fusion: LoadBootData failed")
        return 1
    boot = obbmod.Obb(obb_path).read("boot_data.dat")
    nf, fp = e.r32(G + 0x4DDF0), e.r64(G + 0x4DDF8)
    fusions = [struct.unpack("<hBBhhhh", bytes(e.uc.mem_read(fp + 12 * i, 12))) for i in range(nf)]
    n_cmd = e.r32(G + 0x343E0) or 0x100
    mt = e.r64(G + 0x343C0)
    high = [i for i in range(1, 512) if e.r8(mt + i * 0x58 + 0x10) >= 0x11]  # spells of kind >= 0x11
    roster0 = [bytearray(e.uc.mem_read(ROSTER + i * MEMBER, MEMBER)) for i in range(24)]
    print("emu_fusion: %d fusion records, %d commands" % (nf, n_cmd))

    state = {"rolls": [], "used": 0, "bounds": []}

    def h_rand(emu):
        n = emu.arg(1) & 0xFFFFFFFF
        n = n - (1 << 32) if n & 0x80000000 else n
        k = state["used"]
        state["used"] += 1
        state["bounds"].append(n)
        r = state["rolls"][k] if k < len(state["rolls"]) else 0
        return r % n if n > 0 else 0
    e.hook(e.syms["_ZN9GameClass4RandEi"], h_rand)
    low = []
    e.uc.hook_add(UC_HOOK_MEM_READ, lambda uc, a, ad, s, v, _: low.append((ad, uc.reg_read(UC_ARM64_REG_PC))),
                  begin=0, end=0xFFF)
    seen = set()
    for lo, hi in (RANGE, LEARN):
        e.uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, _: seen.add(a), begin=lo, end=hi - 1)
        e.uc.ctl_remove_cache(lo, hi)

    cases = []
    with tempfile.TemporaryDirectory() as td:
        cin, cout, bpath = (os.path.join(td, x) for x in ("cases.bin", "out.bin", "boot_data.dat"))
        open(bpath, "wb").write(boot)
        with open(cin, "wb") as blob:
            for _ in range(n_cases):
                c = make_case(rng, fusions, n_cmd, roster0, high)
                if rng.random() < 0.15:  # GameClass::LearnMagic(int, int) on the case's roster
                    c["actor"], c["kind"] = -1, rng.randrange(24)
                    c["id"] = rng.choice((rng.randrange(-40, 300), rng.randrange(0, 256), 255, 256, -1, -8, 0))
                cases.append(c)
                blob.write(pack_case(c))
        r = subprocess.run([cases_bin] + (["--canary"] if os.environ.get("EMU_CANARY") else []) + [bpath, cin, cout],
                           capture_output=True, text=True)
        if r.returncode:
            print("emu_fusion: fusion_cases failed (%d): %s" % (r.returncode, r.stderr.strip()[-300:]))
            return 1
        port = open(cout, "rb").read()
        tab = open(cout + ".tab", "rb").read()
    # GameClass::LoadFusionData @ 0x3dee1c (ab::Tables::Parse): the port's records equal the original's.
    want = struct.pack("<i", nf) + bytes(e.uc.mem_read(fp, 12 * nf))
    if tab != want:
        print("MISMATCH LoadFusionData: the port's fusion table differs from the original's")
        return 1
    print("emu_fusion: LoadFusionData: %d records equal the original's" % nf)
    pos, bad = 0, 0
    paths = dict.fromkeys(GATES, 0)
    for i, c in enumerate(cases):
        ret_p, nb = struct.unpack_from("<ii", port, pos)
        bounds_p = list(struct.unpack_from("<%di" % nb, port, pos + 8))
        pos += 8 + 4 * nb
        if c["actor"] < 0:
            roster_p = port[pos:pos + 24 * MEMBER]
            pos += 24 * MEMBER
        for k, m in enumerate(c["roster"]):
            e.uc.mem_write(ROSTER + k * MEMBER, bytes(m))
        e.uc.mem_write(B, bytes(c["bimg"]))
        if c["fov"][0] >= 0 and c["actor"] >= 0:
            e.uc.mem_write(fp + 12 * c["fov"][0], c["fov"][1])
        e.w32(G + 0x21730, c["bag"])
        e.uc.mem_write(G + 0x21494, bytes(c["pmagic"]))
        state["rolls"], state["used"], state["bounds"] = c["rolls"], 0, []
        low.clear()
        if c["actor"] < 0:
            e.call("_ZN9GameClass10LearnMagicEii", G, c["kind"] & 0xFFFFFFFF, c["id"] & 0xFFFFFFFF)
            got = bytes(e.uc.mem_read(ROSTER, 24 * MEMBER))
            paths["learn"] += 1
            if got != roster_p:
                bad += 1
                d = next(k for k in range(len(got)) if got[k] != roster_p[k])
                print("MISMATCH case %d LearnMagic(%d, %d): roster byte %#x original %02x port %02x" % (
                    i, c["kind"], c["id"], d, got[d], roster_p[d]))
            continue
        ret = e.call("_ZN11BattleClass17CheckInvokeFusionER6BTLACTii", B, B + ACT0 + c["actor"] * ACT,
                     c["kind"] & 0xFFFFFFFF, c["id"] & 0xFFFFFFFF) & 0xFFFFFFFF
        ret = ret - (1 << 32) if ret & 0x80000000 else ret
        if low:
            print("emu_fusion: case %d read below 0x1000: [%s]" % (i, ", ".join("%#x@%#x" % x for x in low[:3])))
            bad += 1
            continue
        if ret != ret_p or state["bounds"] != bounds_p:
            bad += 1
            if bad <= 5:
                print("MISMATCH case %d (actor %d kind %d id %d): original %d %s, port %d %s" % (
                    i, c["actor"], c["kind"], c["id"], ret, state["bounds"], ret_p, bounds_p))
        if c["fov"][0] >= 0:
            e.uc.mem_write(fp + 12 * c["fov"][0], struct.pack("<hBBhhhh", *fusions[c["fov"][0]]))
            if ret >= 0:
                paths["synthetic"] += 1
            continue
        classify(c, ret, state["bounds"], fusions, paths)
    missing = []
    for name, (lo, hi) in (("CheckInvokeFusion", RANGE), ("LearnMagic", LEARN)):
        miss = [a for a in range(lo, hi, 4) if a not in seen]
        missing += miss
        print("emu_fusion: coverage %s %d / %d instructions" % (name, (hi - lo) // 4 - len(miss), (hi - lo) // 4))
    if missing and os.environ.get("EMU_MISSING"):
        print("emu_fusion: not run: %s" % " ".join("%#x" % a for a in missing))
    gates_bad = [k for k in GATES if paths[k] < 20]
    for k in GATES:
        print("emu_fusion: %s %d" % (k, paths[k]))
    print("emu_fusion: %d cases, %d mismatches" % (len(cases), bad))
    return 1 if bad or missing or gates_bad else 0


def make_case(rng, fusions, n_cmd, roster0, high):
    roster = [bytearray(m) for m in roster0]
    for k, m in enumerate(roster):
        m[0x30] = k
        m[0xBC] = rng.choice((0, 0, 0, 0, 2, 1, 3)) if rng.random() < 0.15 else m[0xBC] & 0xFD
        for o in range(0x9C, 0x9C + 0x40):  # learned spells (IsMagicLearn)
            m[o] = rng.getrandbits(8) & rng.getrandbits(8) if rng.random() < 0.5 else 0
        for o in range(0x2B4, 0x2B4 + 0x40):  # usable spells (IsUseMagic)
            m[o] = rng.getrandbits(8) | rng.getrandbits(8) if rng.random() < 0.7 else rng.getrandbits(8)
    bimg = bytearray(BSIZE)
    actor = rng.randrange(13) if rng.random() < 0.2 else rng.randrange(5)
    a = ACT0 + actor * ACT
    bimg[a] = 1
    side = 1 if actor >= 5 and rng.random() < 0.7 else (1 if rng.random() < 0.05 else 0)
    struct.pack_into("<i", bimg, a + 0x14, side)
    who = rng.randrange(24)
    r = rng.random()
    struct.pack_into("<Q", bimg, a + 8, 0 if r < 0.05 else ROSTER + who * MEMBER)
    st = rng.choice((0, 0, 0, 0, 8, 0x20, 0x28, 0x10, rng.getrandbits(32) & rng.getrandbits(32)))
    struct.pack_into("<I", bimg, a + 0xB4, st)
    for v in range(0, 0x120):
        bimg[a + 0x3B4 + v] = 1 if rng.random() < 0.5 else 0
    for o in (0x164, 0x168):
        struct.pack_into("<i", bimg, a + o, rng.choice((0, 0, -1, rng.randrange(1, 0x50), rng.randrange(1, 0x280))))
    if fusions and rng.random() < 0.85:
        f = rng.choice(fusions)
        j = rng.choice((0, 2))
        kind, cid = f[3 + j], f[4 + j]
        if rng.random() < 0.1:
            cid = rng.randrange(1, n_cmd)
    else:
        kind = rng.choice((1, 2, 0, 3))
        cid = rng.randrange(0, 0x100)
    fov = (-1, bytes(12))
    if rng.random() < 0.08:  # a synthetic fusion record (both sides): a kind >= 0x11 partner / fusion spell
        i = rng.randrange(len(fusions))
        j = rng.choice((0, 2))
        kind, cid = rng.choice((1, 2)), rng.randrange(1, 0x60)
        pair = [(kind, cid), (2, rng.choice(high))]
        if j:
            pair.reverse()
        rec = struct.pack("<hBBhhhh", rng.choice(high), rng.choice((64, 128, 255)), 0, pair[0][0], pair[0][1],
                          pair[1][0], pair[1][1])
        fov = (i, rec)
        struct.pack_into("<I", bimg, a + 0xB4, rng.choice((0x20, 0x20, 0x28, 0, 8)))
        for m in roster:  # the partner castable, the fusion unlearned
            for o in range(0x2B4, 0x2B4 + 0x40):
                m[o] = 0xFF
            for o in range(0x9C, 0x9C + 0x40):
                m[o] = 0
    rolls = []
    for _ in range(64):
        if rng.random() < 0.5:
            rolls.append(rng.randrange(0, 0x40) + 0x100 * rng.getrandbits(20))
        else:
            rolls.append(rng.getrandbits(32))
    pm = bytearray(0x60)
    if rng.random() < 0.3:
        for o in range(0x60):
            pm[o] = rng.getrandbits(8) & rng.getrandbits(8)
    return {"actor": actor, "kind": kind, "id": cid, "bag": rng.choice((0, 0, 1, 2)), "pmagic": pm, "rolls": rolls,
            "roster": roster, "bimg": bimg, "who": who, "fov": fov}


def pack_case(c):
    out = struct.pack("<iiii", c["actor"], c["kind"], c["id"], c["bag"]) + struct.pack("<QQ", B, ROSTER)
    out += struct.pack("<i", c["fov"][0]) + c["fov"][1]
    out += bytes(c["pmagic"]) + struct.pack("<i", len(c["rolls"])) + struct.pack("<%dI" % len(c["rolls"]), *c["rolls"])
    return out + b"".join(bytes(m) for m in c["roster"]) + bytes(c["bimg"])


def classify(c, ret, bounds, fusions, paths):
    a = ACT0 + c["actor"] * ACT
    side = struct.unpack_from("<i", c["bimg"], a + 0x14)[0]
    mp = struct.unpack_from("<Q", c["bimg"], a + 8)[0]
    if side == 1:
        paths["monster"] += 1
        return
    if not mp:
        paths["no_member"] += 1
        return
    m = c["roster"][(mp - ROSTER) // MEMBER]
    if m[0xBC] & 2:
        paths["member_off"] += 1
        return
    if len(bounds) < len(fusions):
        paths["learned_skip"] += 1
    rolls = c["rolls"]
    if any(rolls[k] % 256 >= 0 for k in range(len(bounds))) and ret < 0:
        paths["roll_fail"] += 1
    if ret >= 0:
        paths["found"] += 1
        f = next(f for f in fusions if f[0] == ret)
        j = 0 if (f[3], f[4]) == (c["kind"], c["id"]) else 2
        other = f[3 + (j ^ 2)]
        paths["magic_partner" if other == 2 else "ability_partner"] += 1
        if j == 2:
            paths["second_pair"] += 1
    else:
        st = struct.unpack_from("<I", c["bimg"], a + 0xB4)[0]
        if st & 0x28 and len(bounds):
            paths["status_refused"] += 1


if __name__ == "__main__":
    sys.exit(main())
