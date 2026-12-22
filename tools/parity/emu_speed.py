#!/usr/bin/env python3
"""emu_speed.py -- where BattleClass+0x7de0 (the ATB speed) comes from.

Boots the original game data under unicorn (emu_core.Emu.boot: the real
GameClass::LoadBootData on main.obb), sets the config battle-speed index
(GameClass+0x1a150) and runs BattleClass::InitBtl @ 0x383e2c up to its
InitBtlPlayerParam call (0x383f8c) with a memory write-watch on
BattleClass+0x7de0. Every write is reported with its PC; the value must
come from 0x383f74 (str w9, [x23, #0x10f4], x23 = BattleClass + 0x6cec)
and equal the port's ffd::game::AtbSpeed (tools/parity/battle_cases
--speed). Exit 1 on any mismatch.

usage: emu_speed.py <libjniproxy.so> <main.obb> <battle_cases>
"""
import subprocess
import sys

import emu_core
from unicorn import UC_HOOK_MEM_WRITE
from unicorn.arm64_const import UC_ARM64_REG_PC

BATTLE = emu_core.GAME + 0x44D90   # GameClass+0x44d90
SPEED = BATTLE + 0x7DE0
CONFIG_SPEED = emu_core.GAME + 0x1A150
INIT_BTL = 0x383E2C
STOP = 0x383F8C                    # bl InitBtlPlayerParam


def main():
    so, obb, cases = sys.argv[1:4]
    e = emu_core.Emu(so)
    if e.boot(obb) != 1:
        print("emu_speed: LoadBootData failed")
        return 1
    writes = []

    def watch(uc, access, addr, size, value, _):
        if addr <= SPEED < addr + size:
            writes.append((uc.reg_read(UC_ARM64_REG_PC), value))
    e.uc.hook_add(UC_HOOK_MEM_WRITE, watch, begin=SPEED - 16, end=SPEED + 4)
    for name in ("_ZN6BTLACT4InitEv",):
        e.stub(name, 0)
    port = subprocess.run([cases, "--speed"], capture_output=True, text=True, check=True).stdout.split()
    port = [int(v) for v in port]
    bad = 0
    for idx in range(6):
        e.w32(CONFIG_SPEED, idx)
        writes.clear()
        e.run_until(INIT_BTL, STOP, BATTLE)
        got = e.r32(SPEED)
        pcs = ", ".join("0x%x" % pc for pc, _ in writes)
        ok = got == port[idx] and any(pc == 0x383F74 for pc, _ in writes)
        bad += not ok
        print("%s speed index %d: BattleClass+0x7de0 = %d (writes at %s), port %d" %
              ("ok  " if ok else "FAIL", idx, got, pcs or "none", port[idx]))
    print("emu_speed: %d mismatches" % bad)
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
