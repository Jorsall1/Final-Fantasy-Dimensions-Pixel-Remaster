#!/usr/bin/env python3
"""emu_scene.py -- Milestone 107: game/field_window.cpp (SceneDraw, the message window's name and text, the gil window, the
field timer, the screen filter, GetNumberString), game/field_pause.cpp (the connect / scene pause and end modes) and
game/mtx_particle.cpp (MtxParticle, its manager, the spawns of the three monster deaths) against libjniproxy.so under
unicorn.

Every case calls one of them (the modes, the timer and the particles: a sequence on the same state); compared: every draw
call with its arguments and the colour set at that moment, every log line, return value and word written, every byte of
every particle record and the manager's lists after every step. The spawns run as slices of EneActionDead /
EneActionBossDead / EneActionZanntetuDead. Every instruction of RANGES must run (DEAD: proven). Reads below 0x1000 fail.
Canary: scene_cases --canary (the menu pause fades over 6 ticks; particles without gravity) must mismatch.

usage: emu_scene.py <libjniproxy.so> <scene_cases> [cases] [seed] [--canary]
"""
import os
import random
import re
import struct
import subprocess
import sys
import tempfile

from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ
from unicorn.arm64_const import (UC_ARM64_REG_LR, UC_ARM64_REG_PC, UC_ARM64_REG_S0, UC_ARM64_REG_S1, UC_ARM64_REG_S2,
                                 UC_ARM64_REG_S3, UC_ARM64_REG_S4, UC_ARM64_REG_S5, UC_ARM64_REG_SP, UC_ARM64_REG_X0,
                                 UC_ARM64_REG_X19, UC_ARM64_REG_X8, UC_ARM64_REG_X22)

import emu_core

G = emu_core.GAME
MEM = 0x61000000
F, GFX, FC, PMGR, PREC, MSGS, TXT, OBJ, ACT, TEXS, LINES = (MEM + x for x in (
    0, 0x20000, 0x22000, 0x23000, 0x24000, 0x30000, 0x34000, 0x50000, 0x51000, 0x52000, 0x53000))
REC = 0x1D0
S = (UC_ARM64_REG_S0, UC_ARM64_REG_S1, UC_ARM64_REG_S2, UC_ARM64_REG_S3, UC_ARM64_REG_S4, UC_ARM64_REG_S5)
Q, P, GG = "_ZN10FieldClass", "_ZN11MtxParticle", "P13MtxGraphics3D"
MODES = [Q + "16ModeConnectPauseEv", Q + "14ModeScenePauseEv", Q + "7ModeEndEv", Q + "11MoveConnectEv",
         Q + "19ConnectResultToModeEv", Q + "14MoveScenePauseEv", Q + "11IsSoundPlayEv"]
WINS = [Q + "15DrawMessageNameE" + GG + "ii", Q + "15DrawMessageTextE" + GG + "ii", Q + "15DrawMessageIconE" + GG + "ii",
        Q + "17DrawMessageWindowE" + GG + "ii", Q + "17DrawMessageSelectE" + GG, Q + "15DrawMoneyWindowE" + GG]
TIMER = [Q + "9MoveTimerEv", Q + "9DrawTimerE" + GG, Q + "13InitTimerInfoEv"]
SET = {(g, f): P + "%d%s" % (len(n), n) + "E" + t for g, (b, t) in enumerate((
    ("SetPosition", "fff"), ("SetScale", "fff"), ("SetRotate", "fff"), ("SetGravity", "fff"), None or ("", ""),
    ("SetColor", "ffff"))) if b for f, n in enumerate((b, b + "Velocity", b + "Accelerate", b + "Decelerate"))}
SET[(6, 0)], SET[(7, 0)] = P + "7SetSizeEff", P + "12SetTextureUVEffff"
V = P + "13ParticelValue"
SINGLE = [Q + "16DrawScreenFilterE" + GG, Q + "9SceneDrawE" + GG, "_ZN9MenuClass15GetNumberStringEiib", P + "4ExecEv",
          P + "4DrawER13MtxGraphics3D", "_ZN18MtxParticleManager4ExecEv", "_ZN18MtxParticleManager4DrawER13MtxGraphics3D",
          "_ZN18MtxObjectAllocaterI11MtxParticleE4FreeEPS0_", "_ZN11BattleClass20InitParticleCtrlWorkEv",
          "_ZN11BattleClass20FreeParticleCtrlWorkEv", "_ZN11BattleClass20ParticleCtrlWorkExecEv",
          "_ZN11BattleClass20ParticleCtrlWorkDrawE" + GG, "_ZN11BattleClass17AllocParticleCtrlEv", V + "10InitializeEv",
          V + "8AddValueEf", V + "4MoveEv"]
SLICES = {"EneActionDead strips": (0x3A8210, 0x3A8350), "EneActionBossDead dust": (0x3A85B4, 0x3A879C),
          "EneActionZanntetuDead slices": (0x3A8A28, 0x3A8B5C)}
DEAD = {0x3A8348, 0x3A834C}  # EneActionDead's own code between the strips loop's parts (another state)


def s32(v):
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v >= 1 << 31 else v


def f2i(x):
    return struct.unpack("<i", struct.pack("<f", x))[0]


def hsh(s):
    h = 5381
    for c in (s if isinstance(s, bytes) else s.encode("latin-1")):
        h = (h * 33 + c) & 0xFFFFFFFF
    return s32(h)


def rgba(r):
    return s32(r.choice((0xFF, 0x000000FF, 0xFF8000C0, r.getrandbits(32), r.getrandbits(32))))


def text(r, lo=1):
    n = r.choice((1, 2, 5, 12, 30, 60, 90))
    return "".join(r.choice("abcdefgh XYZ.,!") for _ in range(max(lo, n)))


def gen_modes(r, start=None, steps=None):
    ms = (0x50000, 0x50001, 0x51000, 0x60000, 0x60001, 0x60100, 0x61000, 0x100000, 0x100001, 0x100002, 0x100003, 0x101000,
          0x20000, 0x50002)
    mode = start if start is not None else r.choice(ms)
    prev = r.choice((0x60000, 0x60001, 0x20000, 0x100000, 0x100001, 0x100002, 0x100003))
    if mode == 0x101000:
        prev = 0x100000 + r.randrange(4)
    c = [mode, r.choice((mode, r.choice(ms))), r.randrange(9), r.randrange(9), prev, r.randrange(-1, 14),
         r.randrange(-1, 14), r.choice((0, 147, 148, 149, 150, r.randrange(200))), r.choice((0, 3, 31, 32))]
    n = steps or r.randrange(1, 6)
    c.append(n)
    for _ in range(n):
        by = {5: 0, 6: 1, 0x10: 2}.get(mode >> 16, 0)
        op = by if steps or r.random() < 0.6 else r.randrange(7)
        if op == 2 and mode == 0x101000 and (prev >> 16) != 0x10:
            op = 1
        mv = 0 if op == 2 else int(steps is not None or r.random() < 0.5)
        c += [op, r.randrange(2), r.randrange(2), r.randrange(2), mv]
        if mv:
            if not steps:  # (the new mode is only known to the two sides)
                c[9] = (len(c) - 10) // 5
                break
    return [0] + c


def gen_window(r):
    op = r.choice((0, 1, 1, 1, 1, 2, 3, 4, 5))
    pl = r.choice((1, 2, 3, 3))
    lines = [text(r) for _ in range(r.randrange(1, 9))]
    page = r.randrange(0, (len(lines) - 1) // pl + 1)
    shown = r.randrange(0, pl + 1)
    state = r.choice((1, 1, 2, 3, 4, 5))
    end = min(page * pl + shown, len(lines))
    if state == 1 and end >= len(lines):
        shown = max(0, len(lines) - 1 - page * pl)
    c = [op, int(r.random() < 0.85), r.choice((0, 0, r.randrange(-50, 50))), r.choice((0, 0x124, r.randrange(400))), state,
         r.getrandbits(4), r.choice((0, 0, 2, 4, 0x20, 0x40, 0x22, 0x44, 6, 0x60, r.getrandbits(7))), page, shown,
         r.choice((0, 1, 5, 20, 60, 90, 120)), r.randrange(0, 40), r.choice((0, 1, 1, 2)), len(lines), r.choice((8, 4, 0)),
         r.choice((12, 5, 1)), pl]
    name = text(r, 0) if r.random() < 0.8 else ""
    c += [len(name)] + [ord(x) for x in name] + [len(lines)]
    for t in lines:
        c += [len(t)] + [ord(x) for x in t]
    return [1] + c + [r.randrange(4), r.choice((0, 5, 123456, 9999999))]


def gen_timer(r, intro=None):
    fl = 2 | r.randrange(2) | r.randrange(2) << 2 | (r.randrange(2) << 3 if intro is None else 8)
    if r.random() < 0.08:
        fl = r.randrange(16)
    lim = r.choice((90000, 100, 89999))
    c = [fl, r.choice((0, 1, 2, lim - 1, lim, r.randrange(lim + 1))), r.randrange(0, 18) if intro is None else intro,
         r.randrange(256), r.randrange(256), r.randrange(256), r.choice((8, 4, 0, 1)), lim, r.randrange(64)]
    ops = [r.choice((0, 0, 0, 1, 1, 2)) if intro is None else i % 2 for i in range(r.randrange(2, 12) if intro is None else 40)]
    return [2] + c + [len(ops)] + ops


def fl(r, big=300):
    return f2i(r.choice((0.0, 1.0, -1.0, 0.5, r.uniform(-big, big), r.uniform(-2, 2), float(r.randrange(-big, big)))))


def gen_particles(r):
    n = r.choice((1, 3, 6, 16))
    ops = []
    pad = lambda o, *v: ops.append([o] + (list(v) + [0] * 9)[:9])  # noqa: E731
    for _ in range(r.randrange(5, 30)):
        o = r.choice((2, 2, 3, 3, 3, 4, 4, 5, 6, 7, 8, 9, 9, 9, 10, 11, 12, 13, 13, 0, 1))
        at = r.randrange(n)
        if o == 6 or o == 7:
            pad(o, 0, r.randrange(1, 300), r.choice((8, 16, 24, 40, 96, r.randrange(1, 260))), fl(r), fl(r))
        elif o == 8:
            pad(o, 0, r.choice((4, 4, 5, 9)), fl(r), fl(r), f2i(r.choice((0.0, -3.0, 4.0, 16.0, 30.5))), fl(r), fl(r), fl(r, 8),
                r.randrange(10000))
        elif o == 9:
            g, f = r.choice(sorted(SET))
            pad(o, at, g, f, fl(r), fl(r), fl(r), fl(r))
        elif o in (10, 13, 11):
            pad(o, at, r.randrange(16) if r.random() < 0.8 else 2, 0, fl(r))
        elif o == 12:
            w = r.choice((0x1C, 0x20, 0x1C8, 0x1C8))
            pad(o, at, w, {0x1C: r.randrange(3), 0x20: r.choice((0, 1, 5, 40)), 0x1C8: r.choice((0, 1, 3))}[w])
        else:
            pad(o, at)
    return [6, n, len(ops)] + [x for o in ops for x in o]


def gen(r):
    k = r.choice((0, 1, 1, 1, 2, 3, 4, 5, 6))
    if k == 0:
        return gen_modes(r)
    if k == 1:
        return gen_window(r)
    if k == 2:
        return gen_timer(r)
    if k == 3:
        return [3, r.choice((0, 1, 1, 2, 2, 3)), rgba(r), f2i(r.choice((0.0, 0.5, 1.0, 1.5, 2.0, 3.0, -0.5, r.uniform(0, 2), 1.001)))]
    if k == 4:
        return gen_scene(r)
    if k == 5:
        return [5, r.choice((0, 5, 10, 99, 100, 12345, -7, -120, r.randrange(100000))), r.randrange(0, 11), r.randrange(2)]
    return gen_particles(r)


def gen_scene(r, mode=None, c38=None, c3c=None):
    mode = mode if mode is not None else r.choice((0x10000, 0x10001, 0x20000, 0x30000, 0x30005, 0x40000, 0x40001, 0x40002, 0x40003,
                                                   0x40100, 0x50000, 0x50001, 0x60000, 0x60100, 0x100000, 0x101000, 0x70000, 0x110000, 0))
    return [4, mode, r.randrange(4) if c38 is None else c38, r.randrange(9) if c3c is None else c3c, r.randrange(2),
            r.randrange(9), r.choice((7, 7, 5, 1, 0))] + [r.randrange(60) for _ in range(4)] + \
        [f2i(r.choice((1.0, 2.0, 1.5))), f2i(r.choice((1.0, 2.0, 1.25))), f2i(r.choice((1.0, 2.0, 1.75)))]


def directed(r):
    out = [gen_scene(r, 0x30000, a, b) for a in range(4) for b in range(9)]
    out += [gen_timer(r, 0) for _ in range(6)]
    out += [[5, v, d, p] for v in (0, 7, 10, 100, 105, 98765432) for d in (0, 1, 2, 3, 8, 9, 10) for p in (0, 1)]
    for m in (0x50000, 0x60000, 0x60001, 0x100000):
        for _ in range(6):
            out.append(gen_modes(r, m, 1))
    out += [[0, 0x60100, 0x60100, 0, 0, pv, 0, 0, n, 1, 1, 1, v, v, v, 0] for pv in (0x60000, 0x60001) for n in (0, 148, 149, 150)
            for v in (0, 1)]
    out += [gen_modes(r, m) for m in (0x50001, 0x51000, 0x60100, 0x61000, 0x101000) for _ in range(30)]
    out.append([6, 0, 3] + [1] + [0] * 9 + [2] + [0] * 9 + [0] * 10)  # an empty pool
    for _ in range(4):  # a death from the spawn to the last particle
        for sp in ([6, 0, 64, 96, f2i(100.0), f2i(80.0)], [7, 0, 64, 96, f2i(100.0), f2i(80.0)],
                   [8, 0, 4, f2i(200.0), f2i(100.0), f2i(30.0), f2i(90.0), f2i(8.0), f2i(3.0), 77]):
            ops = [(sp + [0] * 9)[:10]] + [[3] + [0] * 9, [4] + [0] * 9] * 62
            out.append([6, 16, len(ops)] + [x for o in ops for x in o])
    return out


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    canary = "--canary" in sys.argv
    so, binp = args[0], args[1]
    n = int(args[2]) if len(args) > 2 else 4000
    rng = random.Random(int(args[3]) if len(args) > 3 else 107)
    cases = directed(random.Random(107108)) + [gen(rng) for _ in range(n)]
    with tempfile.TemporaryDirectory() as td:
        fi, fo = os.path.join(td, "i"), os.path.join(td, "o")
        with open(fi, "wb") as f:
            f.write(struct.pack("<i", len(cases)))
            for c in cases:
                f.write(struct.pack("<%di" % len(c), *[s32(x) for x in c]))
        r = subprocess.run([binp] + (["--canary"] if canary else []) + [fi, fo], capture_output=True, text=True)
        if r.returncode:
            print("emu_scene: scene_cases failed (%d): %s" % (r.returncode, r.stderr.strip()[-300:]))
            return 1
        port = open(fo, "rb").read()
    e = emu_core.Emu(so)
    uc = e.uc
    uc.mem_map(MEM, 0x100000)
    sy = e.syms
    import bisect
    ends = sorted(set(sy.values()))
    ranges = {}
    for nm in MODES + WINS + TIMER + SINGLE + sorted(SET.values()):
        a = sy[nm]
        ranges[nm] = (a, ends[bisect.bisect_right(ends, a)])
    ranges.update(SLICES)
    low, cov, log, rv = [], set(), [], []
    uc.hook_add(UC_HOOK_MEM_READ, lambda u, t, a, s, v, d: low.append((a, u.reg_read(UC_ARM64_REG_PC))), begin=0, end=0xFFF)
    for lo, hi in ranges.values():
        uc.hook_add(UC_HOOK_CODE, lambda u, a, s, d: cov.add(a), begin=lo, end=hi - 4)
    sreg = lambda i: s32(uc.reg_read(S[i]) & 0xFFFFFFFF)  # noqa: E731
    col = lambda: e.r32(GFX + 0x4AC)  # noqa: E731
    H = lambda nm, fn: e.hook(sy[nm], fn)  # noqa: E731
    args_ = lambda m, a, b: [s32(m.arg(i)) for i in range(a, b)]  # noqa: E731

    def rec(kind, a, b):
        return lambda m: log.extend([kind] + args_(m, a, b)) or 0
    H("_ZN7MtxFont7SetSizeEib", rec(1, 1, 2))
    H("_ZN9GameClass14GetStringWidthEPKc", lambda m: log.extend((2, hsh(m.cstr(m.arg(1))))) or
      (hsh(m.cstr(m.arg(1))) & 0xFFFFFFFF) % 430)
    H("_ZN9GameClass10DrawWindowE" + GG + "iiiii", rec(3, 2, 7))
    H("_ZN9GameClass8SetColorE" + GG + "i", lambda m: e.w32(m.arg(1) + 0x4AC, s32(m.arg(2))) or 0)
    H("_ZN9GameClass10DrawStringE" + GG + "PKciii",
      lambda m: log.extend([4, hsh(m.cstr(m.arg(2)))] + args_(m, 3, 6) + [col()]) or 0)
    for nm in ("_ZN9GameClass10DrawStringEPKciii", "_ZN13MtxGraphics3D10DrawStringEPKciii"):
        H(nm, lambda m: log.extend([4, hsh(m.cstr(m.arg(1)))] + args_(m, 2, 5) + [col()]) or 0)
    H("_ZN13MtxGraphics3D10SetScissorEiiii", rec(5, 1, 5))
    H("_ZN13MtxGraphics3D12ResetScissorEv", rec(6, 0, 0))
    H("_ZN13MtxGraphics3D8FillRectEiiii", lambda m: log.extend([7] + args_(m, 1, 5) + [col()]) or 0)
    H("_ZN13MtxGraphics3D8FillRectEiiiiiiii",
      lambda m: log.extend([8] + args_(m, 1, 8) + [e.r32(uc.reg_read(UC_ARM64_REG_SP))]) or 0)
    H("_ZN13MtxGraphics3D10FillCircleEiifiii", lambda m: log.extend([9] + args_(m, 1, 3) + [sreg(0)] + args_(m, 3, 6)) or 0)
    H("_ZN9GameClass11GetIconSizeEiRiS0_", lambda m: 0)
    H("_ZN9GameClass8DrawIconE" + GG + "iffiiii",
      lambda m: log.extend([10, s32(m.arg(2)), sreg(0), sreg(1)] + args_(m, 3, 7)) or 0)
    H("_ZN10MenuWidget4DrawER13MtxGraphics3D", rec(11, 0, 0))
    H("_ZN9GameClass16GetSystemMessageEi", lambda m: e.r64(MSGS + 8 * s32(m.arg(1))))
    H("_Z11_STRDUP_TMPPKc", lambda m: intern(m.cstr(m.arg(0))))
    H("_ZN9GameClass8GetMoneyEv", lambda m: e.r32(F + 0x1F000))
    H(Q + "15DrawMainProcessE" + GG, rec(20, 0, 0))
    H(Q + "8DrawFadeE" + GG + "Pi", lambda m: log.append(21 if m.arg(2) == F + 0x40 else -21) or 0)
    H(Q + "17DrawEncountEffectE" + GG + "iiiii", rec(22, 3, 7))
    H(Q + "18DrawConnectCertifyE" + GG, rec(23, 0, 0))
    H(Q + "18MoveConnectCertifyEv", lambda m: log.extend((30, 121)) or RV())
    H("_ZN14SoundCtrlClass9IsPlayBGMEv", lambda m: log.extend((30, 122)) or RV())
    H(Q + "11MoveMessageEv", lambda m: log.extend((30, 58)) or RV())
    H(Q + "15IsMessageActiveEv", lambda m: log.extend((30, 123)) or RV())
    H("_ZN9GameClass7SetWipeEiii", lambda m: log.extend([30, 102] + args_(m, 1, 4)) or RV())
    H("_Z18GetParticleManagerv", lambda m: PMGR)
    e.hooks["__strcat_chk"] = lambda m: uc.mem_write(m.arg(0) + len(m.cstr(m.arg(0))), m.cstr(m.arg(1)).encode("latin-1") +
                                                     b"\0") or m.arg(0)
    H("_ZN13MtxGraphics3D11DrawImageExER10MtxTextureffffffffiii", lambda m: log.extend(
        [40, (m.arg(1) - TEXS) // 0x100] + [sreg(i) for i in range(6)] + [s32(m.arg(3))] +
        ([] if args_(m, 2, 3) + args_(m, 4, 5) == [0, 9] and sreg(2) == s32(uc.reg_read(UC_ARM64_REG_S0 + 6) & 0xFFFFFFFF) else [-1])) or 0)
    rand = [0]

    def h_rand(m):
        log.extend((41, s32(m.arg(1))))
        rand[0] = (rand[0] * 37 + 11) % 10007
        return rand[0] % s32(m.arg(1))
    H("_ZN9GameClass4RandEi", h_rand)
    logs, rvk = [False], [0]

    def RV():
        rvk[0] += 1
        return rv[(rvk[0] - 1) % 3]

    def sprintf(m):
        f_ = m.cstr(m.arg(1))
        regs = [m.arg(i) for i in range(2, 8)]
        if logs[0]:
            log.extend((31, hsh(f_)))
            spec = re.findall(r"%[sd]", f_)
            log.extend([hsh(m.cstr(a)) for a, s in zip(regs, spec) if s == "%s"] + [s32(a) for a, s in zip(regs, spec) if s == "%d"])
        return intern(m.format_c(f_, regs))
    H("_ZN9GameClass8_sprintfEPKcz", sprintf)

    def intern(s):
        return e.alloc(len(s) + 1, s.encode("latin-1") + b"\0")
    for i in range(0x200):
        e.w64(MSGS + 8 * i, intern("%x." % i))
    e.w64(G + 0x4DE00, MSGS)
    e.w64(G + 0x44C90, FC)
    e.w64(F + 0xFBC0, FC)
    e.w64(F + 0xFC00, MEM + 0x60000)
    app = emu_core.GAME_HOLDER
    heap0, pos, bad = e.heap, 0, 0
    PTR = (8, 0x10)

    def pid(a):
        return (a - PREC) // REC + 1 if a else 0

    def pool(n):
        log.extend(pid(e.r64(PMGR + o)) for o in (0, 8, 0x10))
        raw = bytearray(uc.mem_read(PREC, REC * n))
        for i in range(n):
            for o in PTR:
                struct.pack_into("<Q", raw, REC * i + o, pid(struct.unpack_from("<Q", raw, REC * i + o)[0]))
            t = struct.unpack_from("<Q", raw, REC * i + 0x1A8)[0]
            struct.pack_into("<Q", raw, REC * i + 0x1A8, (t - TEXS) // 0x100 if t else 0)
        log.extend(struct.unpack("<%di" % (REC * n // 4), raw))

    def slice_(lo, hi, regs):
        for k, v in regs.items():
            uc.reg_write(k, v)
        uc.reg_write(UC_ARM64_REG_SP, emu_core.STACK - 0x1000)
        uc.reg_write(UC_ARM64_REG_LR, emu_core.RET)
        uc.ctl_remove_cache(hi, hi + 4)
        uc.emu_start(lo, hi, timeout=5_000_000)
    for ci, c in enumerate(cases):
        e.heap = heap0
        log.clear()
        it = iter(c)
        I = lambda: next(it)  # noqa: E731,E741
        kind = I()
        if kind == 0:
            logs[0] = True
            for o in (0xC18, 0xC20, 0xC28, 0xC2C, 0xC1C, 0xFBB0, 0xFBB4, 0xFCA8, 0xF2CC):
                e.w32(F + o, I())
            uc.mem_write(F + 0xF2D0, bytes(256))
            for _ in range(I()):
                op = I()
                rv[:] = [I(), I(), I()]
                rvk[0] = 0
                r = e.call(MODES[op], F)
                r = 0 if op < 3 else s32(r) if op == 4 else r & 1
                log.append(r)
                log.extend(e.r32(F + o) for o in (0xC18, 0xC20, 0xC28, 0xC2C, 0xC1C, 0xFBB0, 0xFBB4, 0xFCA8, 0xF2CC))
                log.extend(struct.unpack("<64i", uc.mem_read(F + 0xF2D0, 256)))
                if I():
                    e.w32(F + 0xC1C, e.r32(F + 0xC18))
                    e.w32(F + 0xC18, e.r32(F + 0xC20))
            logs[0] = False
        elif kind == 1:
            op, font, x, y = I(), I(), I(), I()
            e.w64(GFX + 0x4B0, MEM + 0x60100 if font else 0)
            for o in (0x340, 0x34C, 0x350, 0x354, 0x358, 0x35C, 0x360, 0x368, 0x36C):
                e.w32(F + o, I())
            for o in (0x6B, 0x6D, 0x70):
                uc.mem_write(FC + o, bytes([I()]))
            e.w64(F + 0x378, intern("".join(chr(I()) for _ in range(I()))))
            nl = I()
            for i in range(nl):
                e.w64(LINES + 8 * i, intern("".join(chr(I()) for _ in range(I()))))
            e.w64(F + 0x370, LINES)
            uc.mem_write(F + 0x5B0, bytes([I()]))
            e.w32(F + 0x1F000, I())
            e.w32(GFX + 0x4AC, 0)
            e.call(WINS[op], F, GFX, x, y)
        elif kind == 2:
            uc.mem_write(F, bytes([I()]))
            e.w32(F + 4, I())
            e.w32(F + 8, I())
            for o in (0x64, 0x65, 0x66, 0x67):
                uc.mem_write(FC + o, bytes([I()]))
            uc.mem_write(FC + 0x5F, struct.pack(">i", I()))
            t = I()
            for _ in range(I()):
                e.w32(F + 0xC34, t)
                e.call(TIMER[I()], F, GFX)
                t += 1
                log.extend((e.r8(F), e.r32(F + 4), e.r32(F + 8)))
        elif kind == 3:
            e.w32(F + 0xDB88, I())
            e.w32(F + 0xDB8C, I())
            e.w32(F + 0xDB90, I())
            e.call(SINGLE[0], F, GFX)
        elif kind == 4:
            for o in (0xC18, 0xC38, 0xC3C):
                e.w32(F + o, I())
            uc.mem_write(F + 0xC40, bytes([I()]))
            for o in (0xC44, 0xC48, 0xFB90, 0xFB94, 0xFB98, 0xFB9C):
                e.w32(F + o, I())
            for o in (0x178, 0x17C, 0x184):
                e.w32(app + o, I())
            e.call(SINGLE[1], F, GFX)
            log.extend((e.r32(F + 0xC), e.r32(F + 0x10)))
            if [struct.unpack("<f", uc.mem_read(F + o, 4))[0] for o in (0x14, 0x18, 0xDBB8, 0xDBBC, 0xDBC0)] != [1, 1.125, 1, 1, 1]:
                log.append(-99)
        elif kind == 5:
            v, d, p = I(), I(), I()
            log.append(hsh(e.cstr(e.call(SINGLE[2], G + 0x34460, v, d, p))))
        else:
            n = I()
            e.w32(PMGR + 0x18, n)
            e.w64(PMGR + 0x20, PREC)
            uc.mem_write(PREC, bytes(REC * n))
            e.call("_ZN11BattleClass20InitParticleCtrlWorkEv", 0)
            for _ in range(I()):
                op = I()
                v = [I() for _ in range(9)]
                at = PREC + REC * v[0]
                fs = lambda k, m_: [uc.reg_write(S[i], v[k + i] & 0xFFFFFFFF) for i in range(m_)]  # noqa: E731
                ramp = at + 0x24 + 0x18 * v[1]
                if op in (0, 1):
                    e.call("_ZN11BattleClass20%sParticleCtrlWorkEv" % ("Init" if op == 0 else "Free"), 0)
                elif op == 2:
                    log.append(pid(e.call("_ZN11BattleClass17AllocParticleCtrlEv", 0)))
                elif op == 3:
                    e.call("_ZN11BattleClass20ParticleCtrlWorkExecEv", 0)
                elif op == 4:
                    e.call("_ZN11BattleClass20ParticleCtrlWorkDrawE" + GG, 0, GFX)
                elif op == 5:
                    q = e.r64(PMGR)  # (a running one only: see scene_cases.cpp)
                    while q and q != at:
                        q = e.r64(q + 8)
                    if q:
                        e.call(SINGLE[7], PMGR, at)
                elif op in (6, 7):
                    tex = TEXS + 0x100 * (op + 1)
                    e.w32(tex + 0x38, v[1])
                    e.w32(tex + 0x3C, v[2])
                    e.w32(OBJ + 0x28, v[3])
                    e.w32(OBJ + 0x2C, v[4])
                    e.w64(OBJ + 0x98, OBJ + 0x200)
                    e.w64(OBJ + 0x200, tex)
                    e.w64(ACT + 0x648, OBJ)
                    if op == 6:
                        slice_(0x3A8210, 0x3A8350, {UC_ARM64_REG_X19: ACT, UC_ARM64_REG_X8: OBJ + 0x200})
                    else:
                        slice_(0x3A8A28, 0x3A8BBC, {UC_ARM64_REG_X19: ACT, UC_ARM64_REG_X22: OBJ})
                elif op == 8:
                    for o, x in zip((0x28, 0x2C, 0xB0, 0xB4, 0xAC, 0xC4), v[2:8]):
                        e.w32(OBJ + o, x)
                    e.w64(OBJ + 0x98, OBJ + 0x200)
                    e.w64(OBJ + 0x200, TEXS + 0x900)
                    rand[0] = v[8]
                    slice_(0x3A85B4, 0x3A88AC, {UC_ARM64_REG_X19: OBJ, UC_ARM64_REG_X0: v[1]})
                elif op == 9:
                    fs(3, 4)
                    e.call(SET[(v[1], v[2])], at)
                elif op == 10:
                    fs(3, 1)
                    e.call(V + "8AddValueEf", ramp)
                elif op == 11:
                    e.call(V + "10InitializeEv", ramp)
                elif op == 12:
                    e.w32(at + v[1], v[2])
                elif op == 13:
                    e.call(V + "4MoveEv", ramp)
                pool(n)
        m = struct.unpack_from("<i", port, pos)[0]
        got = list(struct.unpack_from("<%di" % m, port, pos + 4))
        pos += 4 + 4 * m
        if got != log:
            bad += 1
            if bad <= 8:
                d = next((i for i, (a, b) in enumerate(zip(log, got)) if a != b), min(len(log), len(got)))
                print("MISMATCH case %d kind %d %s: at %d of %d / %d emu %s port %s" % (
                    ci, kind, c[1:14], d, len(log), len(got), log[max(0, d - 4):d + 8], got[max(0, d - 4):d + 8]))
    notfull = total = 0
    for k, (lo, hi) in sorted(ranges.items(), key=lambda x: x[1]):
        code = uc.mem_read(lo, hi - lo)
        miss = []
        for a in range(lo, hi, 4):
            if a in cov or a in DEAD:
                continue
            w = struct.unpack_from("<I", code, a - lo)[0]
            tgt = a + (((w & 0x3FFFFFF) ^ 0x2000000) - 0x2000000) * 4
            if w >> 26 == 0x25 and tgt == 0x4376C0:
                continue  # the stack guard
            miss.append(a)
        total += (hi - lo) // 4
        if miss:
            notfull += 1
            print("coverage %s: not run %s" % (k, " ".join(hex(a) for a in miss[:30])))
    if low:
        print("reads below 0x1000: %s" % [(hex(a), hex(p)) for a, p in low[:5]])
    print("emu_scene: %d cases, %d mismatches, %d ranges not full, %d instructions" % (len(cases), bad, notfull, total))
    if canary:
        return 0 if bad else 1
    return 1 if bad or low or notfull else 0


if __name__ == "__main__":
    sys.exit(main())
