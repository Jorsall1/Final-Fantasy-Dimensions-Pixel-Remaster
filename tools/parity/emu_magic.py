#!/usr/bin/env python3
"""emu_magic.py -- BattleClass::CalcMagicDmg @ 0x3a03c4 parity.

Boots the original game data under unicorn (emu_core.Emu.boot runs the real
GameClass::LoadBootData on main.obb, so GameClass::GetMgcData serves the
magic table LoadMagicData builds), then runs the original CalcMagicDmg on
generated BTLACT pairs and compares every result with the port's
ffd::game::CalcMagicDamage (tools/parity/battle_cases, battle_formula.cpp):

  - half the cases use the real magic records (ids 1..255), half synthetic
    records that cover every formula 1..8, source, kind and flag bit;
  - the callees (GetCharacterParam, CalcElementPoint, CalcRevisionDmg,
    GameClass::Rand, SetUseWeaponParam + CalcPhysicAttackDmg,
    GameClass::GetItemData) are hooked to return chosen values; the port
    gets the same values through MagicHooks, and the call sequence with its
    arguments (Rand bounds, revision input, stat indices) must match too;
  - the attacker's +0xb8 / +0xc0 flag words written by the function must
    match.

usage: emu_magic.py <libjniproxy.so> <main.obb> <battle_cases> [cases]
Exit 1 on any mismatch.
"""
import random
import struct
import subprocess
import sys

import emu_core

BATTLE = emu_core.GAME + 0x44D90
CALC_MAGIC_DMG = 0x3A03C4
GET_MGC_DATA = 0x3E27C8
HOOKS = {
    "cp": 0x38A908,      # BattleClass::GetCharacterParam(BTLACT &, int, int)
    "elem": 0x39E54C,    # BattleClass::CalcElementPoint(BTLACT &, int, bool)
    "rev": 0x39E6D4,     # BattleClass::CalcRevisionDmg(BTLACT &, int, bool)
    "weapon": 0x3A0A50,  # BattleClass::SetUseWeaponParam(BTLACT &, int)
    "phys": 0x39EB9C,    # BattleClass::CalcPhysicAttackDmg(BTLACT &, BTLACT &, int)
    "rand": 0x3EC754,    # GameClass::Rand(int)
    "item": 0x3E78A0,    # GameClass::GetItemData(int)
}
ACT_FIELDS = ((0x0, "b"), (0x14, "i"), (0x28, "i"), (0x2C, "i"), (0x30, "i"), (0x60, "i"), (0xB4, "I"), (0xB8, "I"),
              (0xC0, "I"), (0x154, "b"), (0x158, "i"), (0x468, "i"), (0x470, "i"), (0x631, "b"), (0x14C, "i"),
              (0x150, "i"))


def s16(v):
    v &= 0xFFFF
    return v - 0x10000 if v >= 0x8000 else v


def main():
    so, obb, cases = sys.argv[1:4]
    n_cases = int(sys.argv[4]) if len(sys.argv) > 4 else 1000
    e = emu_core.Emu(so)
    if e.boot(obb) != 1:
        print("emu_magic: LoadBootData failed")
        return 1
    rng = random.Random(int(sys.argv[5]) if len(sys.argv) > 5 else 27)
    # GetMgcData @ 0x3e27c8: GameClass+0x343c0 (the LoadMagicData table) +
    # id * 0x58.
    table = e.r64(emu_core.GAME + 0x343C0)
    real = [bytes(e.uc.mem_read(table + mid * 0x58, 0x58)) for mid in range(1, 256)] if table else []
    # The port's boot_data.dat parser (fs::MagicTable) must give the same
    # fields as the emulated LoadMagicData table, record for record.
    import obb as obbmod
    import tempfile
    boot = obbmod.Obb(obb).read("boot_data.dat")
    with tempfile.NamedTemporaryFile(suffix=".dat") as tmp:
        tmp.write(boot)
        tmp.flush()
        port_tab = subprocess.run([cases, "--magic-table", tmp.name], capture_output=True, text=True).stdout.split("\n")
    tab_bad = 0
    for line in filter(None, port_tab):
        v = [int(x) for x in line.split()]
        rec = bytes(e.uc.mem_read(table + v[0] * 0x58, 0x58))
        want = [rec[0x10], struct.unpack_from("<H", rec, 0x24)[0], struct.unpack_from("<H", rec, 0x26)[0],
                struct.unpack_from("<h", rec, 0x28)[0], struct.unpack_from("<h", rec, 0x2A)[0],
                struct.unpack_from("<h", rec, 0x2C)[0], rec[0x3D], struct.unpack_from("<H", rec, 0x42)[0]]
        if v[1:] != want:
            tab_bad += 1
            if tab_bad <= 3:
                print("magic table mismatch id %d: port %s orig %s" % (v[0], v[1:], want))
    print("emu_magic: magic table %d records, %d mismatches" % (len(list(filter(None, port_tab))), tab_bad))
    synth_rec = e.alloc(0x58, bytes(0x58))
    item_rec = e.alloc(0x60, bytes(0x60))
    src, dst = e.alloc(0x840), e.alloc(0x840)
    member = e.alloc(0x4C4)
    others = [e.alloc(0x840) for _ in range(16)]
    st = {}

    def log(name, v):
        st["log"].append("%s:%d" % (name, v))

    def cp(emu):
        act, k = emu.arg(1), emu.arg(3) & 0xFFFFFFFF
        if act == src:
            log("cps", k)
            return st["hk"][1]
        log("cpd", k)
        return st["hk"][2] if k == 3 else st["hk"][3]

    def elem(emu):
        log("elem", emu.arg(2) & 0xFFFFFFFF)
        return st["hk"][0]

    def rev(emu):
        log("rev", struct.unpack("<i", struct.pack("<I", emu.arg(2) & 0xFFFFFFFF))[0])
        return st["hk"][4]

    def rnd(emu):
        log("rand", struct.unpack("<i", struct.pack("<I", emu.arg(1) & 0xFFFFFFFF))[0])
        v = st["hk"][5 + min(st["rands"], 1)]
        st["rands"] += 1
        return v

    def phys(emu):
        log("phys", struct.unpack("<i", struct.pack("<I", emu.arg(3) & 0xFFFFFFFF))[0])
        return st["hk"][7]

    def item(emu):
        log("item", emu.arg(1) & 0xFFFFFFFF)
        e.uc.mem_write(item_rec + 0x1E, bytes([st["hk"][8]]))
        return item_rec

    e.hook(HOOKS["cp"], cp)
    e.hook(HOOKS["elem"], elem)
    e.hook(HOOKS["rev"], rev)
    e.hook(HOOKS["weapon"], lambda emu: 0)
    e.hook(HOOKS["phys"], phys)
    e.hook(HOOKS["rand"], rnd)
    e.hook(HOOKS["item"], item)
    use_rec = {"addr": 0}
    e.hook(GET_MGC_DATA, lambda emu: use_rec["addr"])

    lines, expect = [], []
    for i in range(n_cases):
        if i % 2 == 0 and real:
            rec = rng.choice(real)
        else:
            b = bytearray(0x58)
            b[0x10] = rng.choice((0, 0, 1, 2, 3, 5, 13))
            struct.pack_into("<H", b, 0x24, rng.choice((0, 1, 2, 3)))
            struct.pack_into("<H", b, 0x26, rng.choice((0, 1, 2)))
            struct.pack_into("<h", b, 0x28, rng.choice((0, 1, 2, 3, 4, 5, 6, 7, 8, 9, -1)))
            struct.pack_into("<h", b, 0x2A, rng.randint(-20, 300))
            struct.pack_into("<h", b, 0x2C, rng.choice((0, 1, 2, 5, 50, 100, 150, -3)))
            b[0x3D] = rng.randint(0, 9)
            struct.pack_into("<H", b, 0x42, rng.choice((0, 0x10, 0x20, 0x100, 0x400, 0x130, 0x530)))
            rec = bytes(b)
        e.uc.mem_write(synth_rec, rec)
        use_rec["addr"] = synth_rec
        r = [rec[0x10], struct.unpack_from("<H", rec, 0x24)[0], struct.unpack_from("<H", rec, 0x26)[0],
             struct.unpack_from("<h", rec, 0x28)[0], struct.unpack_from("<h", rec, 0x2A)[0],
             struct.unpack_from("<h", rec, 0x2C)[0], rec[0x3D], struct.unpack_from("<H", rec, 0x42)[0]]

        def gen_act():
            return [rng.choice((1, 1, 1, 0)), rng.choice((0, 1)), rng.randint(1, 99), rng.randint(1, 9999),
                    rng.randint(0, 9999), rng.randint(0, 300), rng.choice((0, 0, 0x20, 0x40, 0x80)),
                    rng.choice((0, 0, 0x4000, 0x8000, 0x100000, 0x400, 0x800)), rng.choice((0, 0, 0x2000000, 0x1000000)),
                    1 if rng.random() < 0.04 else 0, rng.randint(-999, 999), rng.choice((0, 0, 0, 2)),
                    rng.randint(0, 600), 1 if rng.random() < 0.03 else 0, rng.choice((100, 100, 0, 50, 150, 200)),
                    rng.choice((100, 100, 0, 50, 150, 200)), rng.randint(-150, 150)]
        a, d = gen_act(), gen_act()
        for base, v in ((src, a), (dst, d)):
            e.uc.mem_write(base, bytes(0x840))
            for (off, fmt), x in zip(ACT_FIELDS, v):
                e.uc.mem_write(base + off, struct.pack("<B" if fmt == "b" else "<I", x & (0xFF if fmt == "b" else 0xFFFFFFFF)))
        e.uc.mem_write(src + 8, struct.pack("<Q", member))
        e.w32(member + 0x198, a[16])
        e.w32(src + 0x46C, rng.randint(1, 255))
        fr = rng.choice((0, 0, 10, -20, 50))
        e.w32(BATTLE + 0x11C, fr)
        tc = rng.choice((0, 1, 2, 3, 5, 8))
        targets = []
        e.w32(BATTLE + 0x7F08, tc)
        for k in range(16):
            present = rng.random() < 0.85
            b4, b8 = rng.choice((0, 0, 0, 0x40, 0x80)), rng.choice((0, 0, 0, 0x400, 0x800))
            ptr = others[k] if present else 0
            if present:
                e.w32(ptr + 0xB4, b4)
                e.w32(ptr + 0xB8, b8)
            e.uc.mem_write(BATTLE + 0x7F10 + 8 * k, struct.pack("<Q", ptr))
            targets += [1 if present else 0, b4, b8]
        hk = [rng.choice((16, 16, 0, 8, 24, 32, -16, -8)), rng.randint(0, 120), rng.randint(0, 255),
              rng.randint(0, 255), rng.randint(-500, 50000), rng.randint(0, 200), rng.randint(0, 500),
              rng.randint(-9999, 9999), rng.randint(0, 255)]
        st.update(hk=hk, log=[], rands=0)
        res = e.call(CALC_MAGIC_DMG, BATTLE, src, dst) & 0xFFFFFFFF
        res = res - (1 << 32) if res >= 1 << 31 else res
        b8 = struct.unpack("<i", e.uc.mem_read(src + 0xB8, 4))[0]
        c0 = struct.unpack("<i", e.uc.mem_read(src + 0xC0, 4))[0]
        expect.append(" ".join([str(res), str(b8), str(c0)] + st["log"]))
        # The port reads the post-flag-update words the same way: pass the
        # values as written before the call.
        lines.append("magic " + " ".join(str(x) for x in r + [v & 0xFFFFFFFF if j in (6, 7, 8) else v for j, v in
                                                                 enumerate(a)] +
                                         [v & 0xFFFFFFFF if j in (6, 7, 8) else v for j, v in enumerate(d)] +
                                         [fr, tc] + targets + hk))
    out = subprocess.run([cases], input="\n".join(lines) + "\n", capture_output=True, text=True)
    got = out.stdout.splitlines()
    if out.returncode != 0 or len(got) != len(expect):
        print("emu_magic: battle_cases failed (exit %d, %d lines)" % (out.returncode, len(got)))
        return 1
    bad = 0
    for i, (g, x) in enumerate(zip(got, expect)):
        gw, xw = g.split(), x.split()
        gw[1:3] = [str(int(v) - (1 << 32) if int(v) >= 1 << 31 else int(v)) for v in gw[1:3]]
        if gw != xw:
            bad += 1
            if bad <= 5:
                print("mismatch case %d:\n  in   %s\n  orig %s\n  port %s" % (i, lines[i], x, g))
    formulas = sorted(set(int(l.split()[4]) for l in lines))
    print("emu_magic: %d cases (formulas %s, %d real magic records), %d mismatches" %
          (len(lines), formulas, len(real), bad))
    return 1 if bad or tab_bad else 0


if __name__ == "__main__":
    sys.exit(main())
