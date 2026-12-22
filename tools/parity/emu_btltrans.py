#!/usr/bin/env python3
"""emu_btltrans.py -- Milestone 110: game/battle_transform.cpp (the battle actors' frog / mini looks, the battlefield's
element, the weapon pictures of effects) against libjniproxy.so under unicorn.

The game data are booted from main.obb. Each case is a zero BattleClass with a few words and one BTLACT; the model loaders
and the action start run for real on both sides (SetBtlPlayerModel / SetBtlEnemyModel: emu_btlmodel; SetPlayAction /
SetStartAction: emu_btlact). Compared: the outside calls in order, the whole BattleClass, the sprite object, the result.
Every instruction of the ranges must run. Canary: btltrans_cases --canary (the field's element lasts half as long).

usage: emu_btltrans.py <libjniproxy.so> <main.obb> <btltrans_cases> [cases] [seed] [--canary]
"""
import os
import random
import struct
import subprocess
import sys
import tempfile

from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ
from unicorn.arm64_const import UC_ARM64_REG_PC

import emu_core
import obb

G = emu_core.GAME
B = G + 0x44D90
SIZE, ACT0, ACT, OBJ = 0x8BD0, 0x1A8, 0x840, 0x200
BC = "_ZN11BattleClass"
OPS = [(BC + "18SetPlayerTransformER6BTLACT", 0x39B9F8, 0x39BA64), (BC + "23SetEnemyTransformStatusER6BTLACTb", 0x39BBEC, 0x39BD1C),
       (BC + "17CalcActivateParamEb", 0x3A2D28, 0x3A2E54), (BC + "18IsWeaponAnimeSetOKEii", 0x399150, 0x399368),
       (BC + "14SetBtlBgEffectEiiii", 0x397EEC, 0x397FFC), (BC + "19PlayThrowItemEffectER6BTLACTS1_", 0x3A3F40, 0x3A4054)]
# The effects (six of 0x168 bytes) and their manager, at the same addresses on both sides.
EFC, EFCN, ESIZE, MGR, ESPAN = 0x64000000, 6, 0x168, 0x64001000, 0x1020
# After the status' picture is chosen the original asks again whether the actor is in use, a monster and changed (inlined
# SetEnemyTransform): nothing in between changes that, so those ways out never run.
DEAD = {0x39BC74, 0x39BC88, 0x39BC9C}
PC = "_ZN16PaletteCtrlClass"


def s32(v):
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v >= 1 << 31 else v


def hsh(s):
    h = 5381
    for c in s.encode("latin-1"):
        h = (h * 33 + c) & 0xFFFFFFFF
    return s32(h)


def gen_effects(r, op, k):
    """The manager's lists (some effects in use, the rest free), BattleClass's words for the two effect starters."""
    mem = bytearray(ESPAN)

    def w(a, v):
        struct.pack_into("<Q", mem, a - EFC, v)
    use = r.sample(range(EFCN), r.randrange(EFCN))
    free = [i for i in range(EFCN) if i not in use]
    at = lambda i: EFC + ESIZE * i  # noqa: E731
    for j, i in enumerate(use):  # +0x10 the next one, +8 the one before; the manager: +8 the first, +0 the last
        mem[ESIZE * i + 0x18] = int(r.random() < 0.9)
        mem[ESIZE * i + 0x19] = mem[ESIZE * i + 0x1C] = r.randrange(2)
        w(at(i) + 8, at(use[j - 1]) if j else 0)
        w(at(i) + 0x10, at(use[j + 1]) if j + 1 < len(use) else 0)
    for j, i in enumerate(free):
        w(at(i) + 8, at(free[j + 1]) if j + 1 < len(free) else 0)
    w(MGR + 8, at(use[0]) if use else 0)
    w(MGR, at(use[-1]) if use else 0)
    w(MGR + 0x10, at(free[0]) if free else 0)
    res = [r.choice((0, at(r.randrange(EFCN)), at(r.randrange(EFCN)), at(r.randrange(EFCN)))) for _ in range(4)]
    b, act = {}, {}
    slot = r.randrange(6)
    if op == 4:
        e = at(r.choice(use)) if use and r.random() < 0.8 else 0
        b = {0x28 + 8 * slot: e, 0x2C + 8 * slot: 0}
    else:
        n = r.choice((0, 1, 3, 8))
        b = {0x7E9C: n}
        for i in range(n):
            b[0x7EA0 + 8 * i] = B + ACT0 + ACT * r.randrange(13)
        for j in range(13):
            b[ACT0 + ACT * j + 0xBC] = r.choice((0, 0x10, 0x200, 0x3F0, 0x40C))
            b[ACT0 + ACT * j + 0x648] = 0x50001000 + 0x200 * j
        act = {0x470: r.choice((0, r.randrange(0x280), r.randrange(0x280), r.randrange(0x280), 0x280, -1)), 0x83C: r.randrange(2)}
    return bytes(mem), res, b, act, (slot, r.randrange(1, 7), r.randrange(50), r.randrange(-1, 3))


def gen(r, op, table, nmag, nmon, fields):
    """(op, k, pokes of BTLACT k {offset: s32}, pokes of BattleClass, the texture there, arguments)"""
    k = r.randrange(13)
    side = r.choice((op, op, op, op, 0, 1)) if op < 2 else r.randrange(2)
    act = {0: r.choice((1, 1, 1, 1, 0)), 4: k, 0x14: side, 0x10: r.randrange(21) if side == 0 else r.randrange(1, nmon),
           0xB4: r.choice((0, 0, 0x20, 0x10, 0x30, r.getrandbits(8))), 0xB8: r.choice((0, 0x10000, r.getrandbits(32))),
           0xBC: r.choice((0x4000, 0x4000, 0x4001, 0x4404, 0, r.getrandbits(32))), 0x608: r.choice((0, 0, 1, 2)),
           0x830: r.randrange(2), 0x628: r.randrange(2), 0x1C: r.randrange(3), 0x508: r.choice((0, 1, 0x10))}
    base = {0x7DB8: r.choice((0, -1, r.randrange(1, nmag), r.choice(fields), r.choice(fields))), 0x7DE0: r.choice((0, 1, 2, 5)),
            0x7DF4: r.choice((0, 1, 8)), 0x7DF8: r.choice((0, 3, 10, 40)), 0x8130: r.randrange(9)}
    for i in range(13):
        base[0x8138 + 4 * i] = r.choice((-1, -1, k, r.randrange(13)))
    if op == 3:
        n = struct.unpack(">h", table[:2])[0]
        row = r.choice((r.randrange(n), r.randrange(n), -1, n, n + 3))
        rec = table[2 + 16 * row:18 + 16 * row] if 0 <= row < n else b"\1"
        args = (row, r.choice((r.choice(rec) - 1, r.randrange(80))))
    else:
        args = (r.randrange(2), 0)
    mem, res, b2, a2, xs = gen_effects(r, op, k) if op >= 4 else (bytes(ESPAN), [0] * 4, {}, {}, (0, 0, 0, 0))
    base.update(b2)
    act.update(a2)
    return op, k, act, base, r.randrange(2), args, mem, res, xs


def main():
    argv = [a for a in sys.argv[1:] if not a.startswith("--")]
    canary = "--canary" in sys.argv
    so, pack, binp = argv[:3]
    n = int(argv[3]) if len(argv) > 3 else 2000
    rng = random.Random(int(argv[4]) if len(argv) > 4 else 110)
    e = emu_core.Emu(so)
    uc, sy = e.uc, e.syms
    e.boot(pack)
    ob = obb.Obb(pack)
    boot, anm = ob.read("boot_data.dat"), ob.read("btlanm_sp.dat")
    lo, hi = struct.unpack_from("<2i", boot, 0x30)
    # (rows longer than the shipped ones reach every compare: the table is written again on both sides)
    rows = [bytes([j + 1 for j in range(i)] + [0] * (16 - i)) for i in range(17)]
    table = struct.pack(">h", (hi - lo - 2) // 16 + len(rows)) + boot[lo + 2:lo + 2 + (hi - lo - 2) // 16 * 16] + b"".join(rows)
    e.w64(G + 0x4DF78, e.alloc(len(table), table))
    mag = e.r64(G + 0x343C0)
    with tempfile.TemporaryDirectory() as td:
        f = [os.path.join(td, x) for x in ("boot", "anm", "table", "in", "out")]
        for p, d in zip(f, (boot, anm, table)):
            open(p, "wb").write(d)
        p = subprocess.run([binp, "--counts", f[0]], capture_output=True, text=True)
        nmag, nmon = map(int, p.stdout.split())
        fields = [i for i in range(1, nmag) if e.r8(mag + 0x58 * i + 0x3D)]
        cases = [gen(rng, i % 6, table, nmag, nmon, fields) for i in range(n)]
        with open(f[3], "wb") as fh:
            fh.write(struct.pack("<i", n))
            for op, k, act, base, tex, args, mem, res, xs in cases:
                w = [(ACT0 + ACT * k + o, v) for o, v in act.items()] + list(base.items())
                fh.write(struct.pack("<4i4Q", *xs, *res) + mem + struct.pack("<6i", op, k, tex, *args, len(w)) + b"".join(struct.pack("<2i", o, s32(v)) for o, v in w))
        p = subprocess.run([binp] + (["--canary"] if canary else []) + f, capture_output=True, text=True)
        if p.returncode:
            print("emu_btltrans: btltrans_cases failed (%d): %s" % (p.returncode, p.stderr[-300:]))
            return 1
        port = open(f[4], "rb").read()
    log, cov, low, st = [], set(), [], {}
    uc.hook_add(UC_HOOK_MEM_READ, lambda u, t, a, z, v, d: low.append((a, u.reg_read(UC_ARM64_REG_PC))), begin=0, end=0xFFF)
    for _, a, b in OPS:
        uc.hook_add(UC_HOOK_CODE, lambda u, x, z, d: cov.add(x), begin=a, end=b - 4)
    obj, texr = e.alloc(OBJ), e.alloc(0x60)
    e.w32(texr + 0x38, 48)
    e.w32(texr + 0x3C, 64)

    def H(name, code, idx, ret=0):
        e.hook(sy[name], lambda m: log.extend([code] + [s32(m.arg(i)) for i in idx]) or ret)
    H("_ZN14SoundCtrlClass11ReserveSE2Ei" if "_ZN14SoundCtrlClass11ReserveSE2Ei" in sy else "_ZN14SoundCtrlClass10ReserveSE2Ei", 1, (1,))
    H("_ZN9GameClass14LoadCharaImageEiiib", 2, (1, 2, 3), 1)
    e.hook(0x388EB8, lambda m: (lambda t: uc.mem_write(m.arg(0), t) or len(t) - 1)(
        e.format_c(e.cstr(m.arg(2)), [m.arg(3), m.arg(4), m.arg(5)]).encode("latin-1") + b"\0"))
    e.hook(sy[PC + "23ReadResourceImageForICPEPKci"], lambda m: log.extend((3, hsh(e.cstr(m.arg(1))), s32(m.arg(2)))) or 0)
    H(PC + "17ResetPaletteEventEi", 4, (1,))
    H(PC + "12DisposeImageEi", 5, (1,))
    H(PC + "15SetPaletteEventEiiiiibi", 6, range(1, 8))
    H("_ZN10MtxAnmCtrl10InitializeEv", 7, ())
    H("_ZN10MtxAnmCtrl12SetAnimeDataEPci", 8, (2,))
    H("_ZN10MtxAnmCtrl12SetImageListEiP10MtxTexture", 9, (1,))
    e.hook(sy["_Z10GetTexturei"], lambda m: log.extend((10, s32(m.arg(0)))) or (texr if st["tex"] else 0))
    e.w32(texr + 4, 1)
    uc.mem_map(EFC, 0x2000)
    e.hook(sy["_Z13GetEfcManagerv"], lambda m: MGR)

    def play(m):  # EffectPlay(type, id, base, target, variant, layer, item)
        log.extend([11] + [s32(m.arg(i)) for i in (1, 2, 3, 4, 5)] + [s32(uc.reg_read(emu_core.ARGS[i])) for i in (6, 7)])
        st["n"] += 1
        return st["res"][(st["n"] - 1) % 4]
    e.hook(sy[BC + "10EffectPlayEiiP10MtxObjCtrlS1_iii"], play)
    H("_ZN10MtxEfcCtrl8FinalizeEv", 12, (0,))
    H("_ZN10MtxEfcCtrl10InitializeEv", 13, (0,))
    e.w32(e.r64(0x45CA60), 5)
    e.w64(e.r64(e.r64(0x45CA58)) + 0x188, 0x1122334455667788)
    uc.mem_write(G + 0x1A180, bytes(24 * 0x4C4))  # (the members' looks: zero on both sides; emu_btlmodel draws them)
    pos, bad = 0, 0
    for ci, (op, k, act, base, tex, args, mem, res, xs) in enumerate(cases):
        log.clear()
        st["tex"] = tex
        a = B + ACT0 + ACT * k
        uc.mem_write(B, bytes(SIZE))
        uc.mem_write(obj, bytes(OBJ))
        for o, v in act.items():
            e.w32(a + o, s32(v))
        for o, v in base.items():
            e.w32(B + o, s32(v))
        uc.mem_write(EFC, mem)
        st["res"], st["n"] = res, 0
        own = e.r64(a + 0x648)
        if op < 4:
            e.w64(a + 0x648, obj)
        name = OPS[op][0]
        ret = 0
        if op == 0:
            e.call(name, B, a)
        elif op == 1:
            e.call(name, B, a, args[0])
        elif op == 2:
            e.call(name, B, args[0])
        elif op == 3:
            ret = e.call(name, B, args[0], args[1]) & 1
        elif op == 4:
            ret = e.call(name, B, *xs) & 1
        else:
            e.call(name, B, a, a)
        e.w64(a + 0x648, own)
        img, o2 = bytes(uc.mem_read(B, SIZE)), bytes(uc.mem_read(obj, OBJ))
        nl = struct.unpack_from("<i", port, pos)[0]
        got = list(struct.unpack_from("<%di" % nl, port, pos + 4))
        pos += 4 + 4 * nl
        pret = struct.unpack_from("<i", port, pos)[0]
        pimg, pobj = port[pos + 4:pos + 4 + SIZE], port[pos + 4 + SIZE:pos + 4 + SIZE + OBJ]
        pos += 4 + SIZE + OBJ
        pmem, e2 = port[pos:pos + ESPAN], bytes(uc.mem_read(EFC, ESPAN))
        pos += ESPAN
        if pmem != e2:
            log.append(-99)
        if got != log or pret != ret or pimg != img or pobj != o2:
            bad += 1
            if bad <= 8:
                print("MISMATCH case %d op %d: calls emu %s port %s; ret %d %d; image %s; object %s" % (
                    ci, op, log, got, ret, pret, [hex(i) for i in range(SIZE) if pimg[i] != img[i]][:12],
                    [hex(i) for i in range(OBJ) if pobj[i] != o2[i]][:12]))
    notfull = total = 0
    for nm, a, b in OPS:
        miss = [x for x in range(a, b, 4) if x not in cov and x not in DEAD and e.r32(x) != s32(0xD503201F)]
        total += (b - a) // 4 - sum(1 for x in DEAD if a <= x < b)
        if miss:
            notfull += 1
            print("coverage %s: not run %s" % (nm, " ".join(hex(x) for x in miss[:40])))
    if low:
        print("reads below 0x1000: %s" % [(hex(x), hex(p)) for x, p in low[:5]])
    print("emu_btltrans: %d cases, %d mismatches, %d ranges not full, %d instructions" % (n, bad, notfull, total))
    if canary:
        return 0 if bad else 1
    return 1 if bad or low or notfull else 0


if __name__ == "__main__":
    sys.exit(main())
