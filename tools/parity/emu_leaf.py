#!/usr/bin/env python3
"""emu_leaf.py -- Milestone 118 (CLAUDE.md (22)): the last functions that were only ever compared inside their callers, each one called directly
on the original under unicorn:

  GameClass::ReadLevelData 0x3ddb18          boot_data.dat as shipped: the bytes at GameClass+0x213f8, and every field of every level record
  GameClass::GetCommandAbilityData 0x3e27ac  every id of the shipped table (place and record) and ids out of range (place: base + id * size)
  GameClass::GetEnemyData 0x3e7938           the same
  FieldClass::GetBootConditionName 0x3d0788  -300..300 and the extreme ids
  MATH_MINF 0x380688 / MATH_MAXF 0x380694    every pair of a list of special values (-0.0, NaN, infinities, denormals) and random bits

FieldClass::FieldScene 0x3b01f4 (a jump to SceneMain) is emu_mode's op 26. Every instruction of the ranges must run; reads below 0x1000 fail.
Canary (--canary): the port one id / one byte off and MATH_MAXF with its operands turned: every op must mismatch.

usage: emu_leaf.py <libjniproxy.so> <main.obb> <leaf_cases> [random float pairs] [--canary]
"""
import os
import random
import struct
import subprocess
import sys
import tempfile

from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ
from unicorn.arm64_const import UC_ARM64_REG_S0, UC_ARM64_REG_S1, UC_ARM64_REG_X0

import emu_core
import obb as obbmod

G = emu_core.GAME
RANGES = {"ReadLevelData": (0x3DDB18, 0x3DDBF4), "GetCommandAbilityData": (0x3E27AC, 0x3E27C8), "GetEnemyData": (0x3E7938, 0x3E7954),
          "GetBootConditionName": (0x3D0788, 0x3D07B0), "MATH_MINF": (0x380688, 0x380694), "MATH_MAXF": (0x380694, 0x3806A0)}
NAMES = {0: "ReadLevelData", 1: "level record fields", 2: "GetCommandAbilityData", 3: "GetEnemyData", 4: "GetBootConditionName", 5: "MATH_MINF", 6: "MATH_MAXF"}
IDS = [-1, -2, -100, -2**31, -2**31 + 1, 2**31 - 1, 2**31 - 2, 10000, 65536, -65536, 1 << 24]
FLOATS = [0x00000000, 0x80000000, 0x3F800000, 0xBF800000, 0x3F800001, 0x7F800000, 0xFF800000, 0x7FC00000, 0xFFC00000, 0x7FC01234, 0x00000001,
          0x80000001, 0x00800000, 0x7F7FFFFF, 0xFF7FFFFF, 0x43200000, 0xC3C00000]


def s32(v):
    return v - (1 << 32) if v >> 31 else v


def main():
    args = [a for a in sys.argv[1:] if a != "--canary"]
    canary = len(args) < len(sys.argv) - 1
    so, obb_path, binp = args[:3]
    pairs = int(args[3]) if len(args) > 3 else 20000
    e = emu_core.Emu(so)
    if e.boot(obb_path) != 1:
        print("emu_leaf: LoadBootData failed")
        return 1
    boot = obbmod.Obb(obb_path).read("boot_data.dat")
    seen, low = set(), []
    for a, b in RANGES.values():
        e.uc.hook_add(UC_HOOK_CODE, lambda uc, at, n, _: seen.add(at), begin=a, end=b - 1)
    e.uc.hook_add(UC_HOOK_MEM_READ, lambda uc, t, a, n, v, _: low.append(a), begin=0, end=0xFFF)
    e.uc.ctl_remove_cache(0x380000, 0x3F0000)

    lo, hi = struct.unpack_from("<II", boot, 0x20)
    levels = struct.unpack_from(">h", boot, lo)[0]
    n_cmd, n_enemy = struct.unpack_from(">h", boot, struct.unpack_from("<I", boot, 0x10)[0])[0], struct.unpack_from(">h", boot, hi)[0]
    cmd, enemy = e.r64(G + 0x343E8), e.r64(G + 0x34398)
    assert 0 < n_cmd < 1000 and 600 < n_enemy < 1000 and levels >= 99, (n_cmd, n_enemy, levels)
    cases = [(0, 0, 0)] + [(1, i, 0) for i in range(1, 100)]
    cases += [(2, i, 1) for i in range(n_cmd)] + [(2, i, 0) for i in IDS + [n_cmd, n_cmd + 1]]
    cases += [(3, i, 1) for i in range(n_enemy)] + [(3, i, 0) for i in IDS + [n_enemy, n_enemy + 1]]
    cases += [(4, i, 0) for i in list(range(-300, 301)) + IDS]
    rng = random.Random(118)
    both = [(a, b) for a in FLOATS for b in FLOATS]
    both += [(rng.getrandbits(32), rng.getrandbits(32)) for _ in range(pairs)]
    both += [(a, a) for a in (rng.getrandbits(32) for _ in range(200))]
    cases += [(op, s32(a), s32(b)) for a, b in both for op in (5, 6)]

    with tempfile.TemporaryDirectory() as td:
        f = [os.path.join(td, n) for n in ("boot", "in", "out")]
        open(f[0], "wb").write(boot)
        open(f[1], "wb").write(b"".join(struct.pack("<iii", *c) for c in cases))
        p = subprocess.run([binp] + f + (["--canary"] if canary else []), capture_output=True, text=True, timeout=600)
        if p.returncode:
            print("emu_leaf: leaf_cases failed (%d) %s" % (p.returncode, p.stderr[-300:]))
            return 1
        out = open(f[2], "rb").read()
    at = 0

    def blob():
        nonlocal at
        n = struct.unpack_from("<I", out, at)[0]
        at += 4 + n
        return out[at - n:at]
    bad, count = dict.fromkeys(NAMES, 0), dict.fromkeys(NAMES, 0)
    raw = b""
    for op, a, b in cases:
        port = [blob()]
        if op == 0:
            mem = e.alloc(len(boot), boot)
            e.w64(G + 0x213F8, 0)
            e.call("_ZN9GameClass13ReadLevelDataEPc", G, mem)
            raw = bytes(e.uc.mem_read(e.r64(G + 0x213F8), hi - lo))
            orig = [raw]
        elif op == 1:  # (the readers of a record: SetJobStatus hp +2, mp +4, stat +6; AddExp exp +7)
            hp, mp, stat, exp = struct.unpack_from(">hhBI", raw, 2 + (a - 1) * 9)
            orig = [struct.pack("<5q", hp, mp, stat, exp, 99)]
        elif op in (2, 3):
            e.call("_ZN9GameClass21GetCommandAbilityDataEi" if op == 2 else "_ZN9GameClass12GetEnemyDataEi", G, a & 0xFFFFFFFF)
            x0 = e.uc.reg_read(UC_ARM64_REG_X0)
            d = (x0 - (cmd if op == 2 else enemy)) & (1 << 64) - 1
            orig = [struct.pack("<Q", d)]
            if b:
                port.append(blob())
                rec = bytearray(e.uc.mem_read(x0, 0x30 if op == 2 else 0x50))
                if op == 3:
                    rec[:8] = port[1][:8] if not canary else rec[:8]  # (+0: the name's pointer)
                orig.append(bytes(rec))
        elif op == 4:
            e.call("_ZN10FieldClass20GetBootConditionNameEi", 0x1000000, a & 0xFFFFFFFF)
            orig = [e.cstr(e.uc.reg_read(UC_ARM64_REG_X0))]
            orig = [orig[0].encode() if isinstance(orig[0], str) else bytes(orig[0])]
        else:
            e.uc.reg_write(UC_ARM64_REG_S0, a & 0xFFFFFFFF)
            e.uc.reg_write(UC_ARM64_REG_S1, b & 0xFFFFFFFF)
            e.call("_Z9MATH_MINFff" if op == 5 else "_Z9MATH_MAXFff")
            orig = [struct.pack("<I", e.uc.reg_read(UC_ARM64_REG_S0))]
        count[op] += 1
        if port != orig:
            bad[op] += 1
            if bad[op] <= 2 and not canary:
                print("MISMATCH %s(%d, %d): port %s original %s" % (NAMES[op], a, b, [x[:60] for x in port], [x[:60] for x in orig]))
    gaps = 0
    for n, (a, b) in RANGES.items():
        miss = [hex(x) for x in range(a, b, 4) if x not in seen]
        gaps += bool(miss)
        print("emu_leaf: %s: %d of %d instructions%s" % (n, (b - a) // 4 - len(miss), (b - a) // 4, " NOT RUN " + " ".join(miss[:8]) if miss else ""))
    if low:
        print("emu_leaf: reads below 0x1000: [%s" % hex(low[0]))
    print("emu_leaf: " + ", ".join("%s %d" % (NAMES[k], count[k]) for k in NAMES))
    print("emu_leaf: %d cases, %d mismatches, %d ranges not full" % (len(cases), sum(bad.values()), gaps))
    if canary:  # every op but the port's own level fields and MATH_MINF must notice
        return 0 if all(bad[k] for k in (0, 2, 3, 4, 6)) else 1
    return 1 if any(bad.values()) or gaps or low else 0


if __name__ == "__main__":
    sys.exit(main())
