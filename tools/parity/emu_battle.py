#!/usr/bin/env python3
"""emu_battle.py -- BattleClass parity: original ARM64 vs the C++ port.

Runs the original libjniproxy.so functions under unicorn on generated
inputs and compares them with the port (tools/parity/battle_cases, built
from src/game/battle_formula.cpp):

  CalcPhysicAttackDmg @ 0x39eb9c   party / monster attacker, rows, defend,
                                   VIT, physical %, with GameClass::Rand
                                   hooked to return a chosen roll (the bound
                                   it is called with is checked too)
  IsPhysicAttackHit   @ 0x39eac4   the hit threshold (Rand(10000) <= chance)
  CalcMyTimer         @ 0x38a830   ATB wait from speed / base / AGI

usage: emu_battle.py <libjniproxy.so> <battle_cases binary> [cases]
Needs the `unicorn`, `pyelftools` modules. Exit 1 on any mismatch.
"""
import random
import struct
import subprocess
import sys

from elftools.elf.elffile import ELFFile
from elftools.elf.relocation import RelocationSection
from unicorn import Uc, UC_ARCH_ARM64, UC_MODE_ARM, UC_HOOK_CODE, UcError
from unicorn.arm64_const import (UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2, UC_ARM64_REG_X3,
                                 UC_ARM64_REG_LR, UC_ARM64_REG_SP, UC_ARM64_REG_PC, UC_ARM64_REG_TPIDR_EL0)

CALC_PHYSIC_DMG = 0x39EB9C
IS_PHYSIC_HIT = 0x39EAC4
CALC_MY_TIMER = 0x38A830
GAME_RAND = 0x3EC754          # GameClass::Rand(int)
IS_ATK_RANGE_BACK = 0x39E98C  # BattleClass::IsAtkRangeBack (item lookups: hooked)

THIS = 0x10000000      # BattleClass
ACT_A = 0x20000000     # attacker BTLACT
ACT_B = 0x20001000     # target BTLACT
MEMBER = 0x20002000    # MEMBER_STATUS behind a party BTLACT (+8)
STACK = 0x30000000
RET = 0x40000000       # return trap
IMPORTS = 0x41000000   # trampolines for unresolved imports
TLS = 0x42000000


class Emu:
    def __init__(self, so_path):
        self.uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
        data = open(so_path, "rb").read()
        elf = ELFFile(open(so_path, "rb"))
        top = 0
        for seg in elf.iter_segments():
            if seg["p_type"] != "PT_LOAD":
                continue
            lo = seg["p_vaddr"] & ~0xFFF
            hi = (seg["p_vaddr"] + seg["p_memsz"] + 0xFFF) & ~0xFFF
            top = max(top, hi)
        self.uc.mem_map(0, top)
        for seg in elf.iter_segments():
            if seg["p_type"] == "PT_LOAD":
                self.uc.mem_write(seg["p_vaddr"], data[seg["p_offset"]:seg["p_offset"] + seg["p_filesz"]])
        dynsym = elf.get_section_by_name(".dynsym")
        imports = {}
        for sec in elf.iter_sections():
            if not isinstance(sec, RelocationSection):
                continue
            for r in sec.iter_relocations():
                rtype, off = r["r_info_type"], r["r_offset"]
                add = r["r_addend"] if r.is_RELA() else 0
                if rtype == 1027:  # R_AARCH64_RELATIVE
                    self.uc.mem_write(off, struct.pack("<Q", add))
                elif rtype in (1025, 1026, 257):  # GLOB_DAT, JUMP_SLOT, ABS64
                    sym = dynsym.get_symbol(r["r_info_sym"])
                    if sym["st_value"]:
                        val = sym["st_value"] + add
                    else:
                        val = imports.setdefault(sym.name, IMPORTS + 0x10 * len(imports))
                    self.uc.mem_write(off, struct.pack("<Q", val))
        self.imports = {v: k for k, v in imports.items()}
        for base, size in ((THIS, 0x10000), (ACT_A & ~0xFFFF, 0x10000), (STACK - 0x100000, 0x100000),
                           (RET, 0x1000), (IMPORTS, 0x10000), (TLS, 0x1000)):
            self.uc.mem_map(base, size)
        self.uc.reg_write(UC_ARM64_REG_TPIDR_EL0, TLS)
        self.uc.mem_write(IMPORTS, b"\xc0\x03\x5f\xd6" * (0x10000 // 4))  # ret
        self.rolls = []
        self.rand_calls = []
        self.range_back = 1
        self.uc.hook_add(UC_HOOK_CODE, self._hook_rand, begin=GAME_RAND, end=GAME_RAND)
        self.uc.hook_add(UC_HOOK_CODE, self._hook_range, begin=IS_ATK_RANGE_BACK, end=IS_ATK_RANGE_BACK)
        self.uc.hook_add(UC_HOOK_CODE, self._hook_import, begin=IMPORTS, end=IMPORTS + 0xFFFF)

    def _ret(self, value):
        self.uc.reg_write(UC_ARM64_REG_X0, value & 0xFFFFFFFFFFFFFFFF)
        self.uc.reg_write(UC_ARM64_REG_PC, self.uc.reg_read(UC_ARM64_REG_LR))

    def _hook_rand(self, uc, addr, size, _):
        self.rand_calls.append(uc.reg_read(UC_ARM64_REG_X1) & 0xFFFFFFFF)
        self._ret(self.rolls.pop(0) if self.rolls else 0)

    def _hook_range(self, uc, addr, size, _):
        self._ret(self.range_back)

    def _hook_import(self, uc, addr, size, _):
        name = self.imports.get(addr)
        raise RuntimeError("unexpected import call %s" % name)

    def clear(self):
        for base in (THIS, ACT_A & ~0xFFFF):
            self.uc.mem_write(base, b"\0" * 0x10000)

    def w32(self, addr, v):
        self.uc.mem_write(addr, struct.pack("<i", v))

    def w64(self, addr, v):
        self.uc.mem_write(addr, struct.pack("<Q", v))

    def call(self, fn, *args):
        regs = (UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2, UC_ARM64_REG_X3)
        if len(args) > len(regs):  # Audit A1 (Milestone 99): never drop an argument silently
            raise ValueError("emu_battle call: %d arguments, x0..x3 loaded" % len(args))
        for r, v in zip(regs, args):
            self.uc.reg_write(r, v & 0xFFFFFFFFFFFFFFFF)
        self.uc.reg_write(UC_ARM64_REG_SP, STACK - 0x1000)
        self.uc.reg_write(UC_ARM64_REG_LR, RET)
        self.uc.emu_start(fn, RET, timeout=2_000_000)
        v = self.uc.reg_read(UC_ARM64_REG_X0) & 0xFFFFFFFF
        return v - (1 << 32) if v & 0x80000000 else v

    def btlact(self, base, party):
        # BTLACT::Init defaults the formulas read (+0x13c..+0x150, +0xa8).
        self.uc.mem_write(base, b"\1")  # present
        self.w64(base + 8, MEMBER)
        self.w32(base + 0x14, 0 if party else 1)
        for off, v in ((0x13C, 100), (0x140, 32), (0x144, 32), (0x148, 100), (0x14C, 32), (0x150, 100),
                       (0xA8, 100)):
            self.w32(base + off, v)
        self.w32(base + 0x174, -1)


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        return 2
    emu = Emu(sys.argv[1])
    n = int(sys.argv[3]) if len(sys.argv) > 3 else 400
    rng = random.Random(1234)
    cases, expect = [], []
    # --- CalcPhysicAttackDmg ---
    dmg_cases = []
    for i in range(n):
        party = i % 2 == 0
        atk = rng.randint(1, 255)
        strv, lv, mbyte = rng.randint(1, 255), rng.randint(1, 99), rng.randint(0, 8)
        dparty = rng.random() < 0.5
        d = dict(atk=atk, str=strv, lv=lv, mbyte=mbyte, party=party, dparty=dparty,
                 deff=rng.randint(0, 255), vit=rng.randint(0, 300), pct=rng.choice((100, 50, 0, 150, 200)),
                 sb=rng.random() < 0.3, db=rng.random() < 0.3, defend=rng.random() < 0.3)
        d["bound"] = max(128, atk * 64 // 20)
        d["roll"] = rng.randrange(d["bound"])
        dmg_cases.append(d)
    lines = []
    for d in dmg_cases:
        lines.append("mult %d %d" % (d["str"], d["lv"]))
        lines.append("bound %d" % d["atk"])
    port_aux = subprocess.run([sys.argv[2]], input="\n".join(lines) + "\n", capture_output=True, text=True,
                              check=True).stdout.split()
    lines = []
    for k, d in enumerate(dmg_cases):
        mult = int(port_aux[2 * k]) if d["party"] else d["mbyte"] * 64
        d["port_bound"] = int(port_aux[2 * k + 1])
        lines.append("dmg %d %d %d %d %d %d %d %d %d %d %d" % (
            d["party"], d["atk"], mult, d["sb"], d["dparty"], d["deff"], d["vit"], d["pct"], d["db"], d["defend"],
            d["roll"]))
    for i in range(n):
        acc, eva = rng.randint(0, 255), rng.randint(0, 255)
        lines.append("hit %d %d" % (acc, eva))
        cases.append(("hit", acc, eva))
    for i in range(n):
        s, b, a = rng.randint(1, 96), rng.randint(1, 255), rng.randint(0, 255)
        lines.append("timer %d %d %d" % (s, b, a))
        cases.append(("timer", s, b, a))
    port = [int(x) for x in subprocess.run([sys.argv[2]], input="\n".join(lines) + "\n", capture_output=True,
                                           text=True, check=True).stdout.split()]
    bad = 0
    # Damage.
    for k, d in enumerate(dmg_cases):
        emu.clear()
        emu.btlact(ACT_A, d["party"])
        emu.btlact(ACT_B, d["dparty"])
        if d["party"]:
            emu.w32(ACT_A + 0x28, d["lv"])
            emu.w32(ACT_A + 0x3C, d["str"])
        else:
            emu.w32(ACT_A + 0x50, d["mbyte"])
        emu.w32(ACT_A + 0x4C, d["atk"])
        emu.w32(ACT_A + 0xA0, 1 if d["sb"] else 0)
        emu.w32(ACT_B + 0x58, d["deff"])
        emu.w32(ACT_B + 0x40, d["vit"])
        emu.w32(ACT_B + 0x148, d["pct"])
        emu.w32(ACT_B + 0xA0, 1 if d["db"] else 0)
        emu.w32(ACT_B + 0xB8, (1 << 20) if d["defend"] else 0)
        emu.rolls, emu.rand_calls = [d["roll"]], []
        try:
            orig = emu.call(CALC_PHYSIC_DMG, THIS, ACT_A, ACT_B, 0)
        except (UcError, RuntimeError) as e:
            print("dmg case %d: emulation failed: %s" % (k, e))
            bad += 1
            continue
        if emu.rand_calls != [d["bound"]] or d["port_bound"] != d["bound"]:
            print("dmg case %d: Rand bound original %s, port %d" % (k, emu.rand_calls, d["port_bound"]))
            bad += 1
        if orig != port[k]:
            print("dmg case %d %s: original %d, port %d" % (k, d, orig, port[k]))
            bad += 1
    off = len(dmg_cases)
    # Hit threshold: the original hits for Rand() == chance and misses for chance + 1.
    for k, c in enumerate(cases):
        want = port[off + k]
        if c[0] == "hit":
            _, acc, eva = c
            emu.clear()
            emu.btlact(ACT_A, True)
            emu.btlact(ACT_B, False)
            emu.w32(ACT_A + 0x54, acc)
            emu.w32(ACT_B + 0x5C, eva)
            res = []
            for r in (want, want + 1):
                emu.rolls = [r]
                res.append(emu.call(IS_PHYSIC_HIT, THIS, ACT_A, ACT_B) & 1)
            # The threshold itself: hit at Rand() == chance, miss at chance + 1
            # (a negative chance never hits in play: Rand() >= 0).
            ok = res == [1, 0]
            if not ok:
                print("hit acc %d eva %d: port chance %d, original hit(%d)=%d hit(%d)=%d" % (
                    acc, eva, want, want, res[0], want + 1, res[1]))
                bad += 1
        else:
            _, s, b, a = c
            emu.clear()
            emu.btlact(ACT_A, True)
            emu.w32(THIS + 0x7DE0, s)
            emu.w32(THIS + 0x7E8C, b)
            emu.w32(ACT_A + 0x68, a)
            orig = emu.call(CALC_MY_TIMER, THIS, ACT_A)
            if orig != want:
                print("timer speed %d base %d agi %d: original %d, port %d" % (s, b, a, orig, want))
                bad += 1
    total = len(dmg_cases) + len(cases)
    print("emu_battle: %d cases (%d damage, %d hit, %d timer), %d mismatches" % (
        total, len(dmg_cases), sum(c[0] == "hit" for c in cases), sum(c[0] == "timer" for c in cases), bad))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
