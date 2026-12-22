#!/usr/bin/env python3
"""emu_palette.py -- Milestone 106: game/palette_ctrl.cpp (PaletteCtrlClass) and game/battle_palette.cpp (BattleClass's
palette users) against libjniproxy.so under unicorn.

A case: up to 16 of the 512 slots with generated work records and texture words, 13 actors (the status / effect words
SetStatusPal reads, up to 4 images each), the target list, the battle script's current character; then up to 40 ops on
the same state. After every op: the return value, the whole 512-record work array, every texture's colour words, the
actors' +0x62a and BattleClass+0x20, and the log of the outside calls (texture release / load, the memory list).
Directed: every mode of SetPaletteChange and of the events through their whole length, every status / effect bit alone,
every level of the slow stone. Every instruction of RANGES must run (DEAD: proven). Reads below 0x1000 fail the run.
Canary: palette_cases --canary (PaletteExec twice a tick) must mismatch.

usage: emu_palette.py <libjniproxy.so> <palette_cases> [cases] [seed] [--canary]
"""
import os
import random
import struct
import subprocess
import sys
import tempfile
import zlib

from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ
from unicorn.arm64_const import (UC_ARM64_REG_LR, UC_ARM64_REG_SP, UC_ARM64_REG_X0, UC_ARM64_REG_X8, UC_ARM64_REG_X19,
                                 UC_ARM64_REG_X20, UC_ARM64_REG_X21)

import emu_core

G = emu_core.GAME
W = G + 0x180
B = G + 0x44D90
TEX, OBJ, PART, LIST, NAME = 0x60000000, 0x60100000, 0x60200000, 0x60300000, 0x60310000
P = "_ZN16PaletteCtrlClass"
Q = "_ZN11BattleClass"
OPS = {0: P + "4InitEv", 1: P + "23ReadResourceImageForPNGEPKci", 2: P + "12DisposeImageEi",
       3: P + "23ReadResourceImageForICPEPKci", 4: P + "14InitPalChgWorkEi", 5: P + "11PaletteSyncEv",
       6: P + "15IsPaletteChangeEi", 7: P + "16SetPaletteChangeEiiiiib", 8: P + "16SyncTextureColorEi",
       9: P + "14GetPaletteTimeEi", 10: P + "21ChangeOriginalPaletteEi", 11: P + "18PausePaletteChangeEi",
       12: P + "20RestartPaletteChangeEi", 13: P + "18ResetPaletteChangeEi", 14: P + "12FlushPaletteEi",
       15: P + "18SetOriginalPaletteEi", 16: P + "14GetPaletteWorkEii", 17: P + "17CreatePaletteFadeEiiii",
       18: P + "17CreatePaletteMonoEiiii", 19: P + "21CreatePaletteEnvColorEiiii", 20: P + "15SetPaletteColorEiiiiii",
       21: P + "19CreatePaletteChangeEii", 22: P + "16SetPaletteRotateEii", 23: P + "18IsPaletteEventExecEi",
       24: P + "18SetPaletteEventAllEiiiiiiibi", 25: P + "15SetPaletteEventEiiiiibi", 26: P + "17ResetPaletteEventEi",
       27: P + "11PaletteExecEv",
       30: Q + "12SetStatusPalER6BTLACT", 31: Q + "12SetPalRotateER6BTLACTii", 32: Q + "18SetTargetPalNormalEv",
       33: Q + "14SetPaletteFadeER6BTLACTi", 34: Q + "16SetTargetPalFadeEi", 35: Q + "17StartFlushPaletteER6BTLACT",
       36: Q + "20BSC_SetPaletteNormalEi", 37: Q + "18BSC_SetPaletteFadeEiiiib",
       38: Q + "18BSC_SetPaletteFadeER6BTLACTiiib", 39: Q + "17SetBtlBgFadeEventEiiib"}
RANGES = {"PaletteCtrlClass": (0x413B5C, 0x4147B0), "SetStatusPal": (0x39AD48, 0x39B114),
          "SetPalRotate..StartFlushPalette": (0x3A4984, 0x3A4CE4), "BSC_SetPalette x 2": (0x3AA95C, 0x3AACDC),
          "BSC_SetPaletteFade(act)": (0x3AB8C0, 0x3AB968), "SetBtlBgFadeEvent": (0x389C74, 0x389D00)}
# The palette calls inside functions other harnesses verify (their hooks do not see the arguments): run as slices.
SLICES = {40: (0x389370, 0x389440), 41: (0x3A5A74, 0x3A5ADC), 42: (0x3A7F84, 0x3A8018), 43: (0x3A815C, 0x3A81FC),
          44: (0x3A84AC, 0x3A8528), 45: (0x3A89AC, 0x3A8A18)}
RANGES.update({"slice %d" % k: (v[0], v[1]) for k, v in SLICES.items()})
RANGES["slice 40"], RANGES["slice 42"] = (0x3893B4, 0x389440), (0x3A7F84, 0x3A7FEC)
# Dead: the stack guards (read back from the same TLS slot); 0x414344 (SetPaletteColor with a type outside 0..2 would
# write through NULL: its callers, 0x39af14 / 0x39afc0 / 0x3a81b4, pass the constant 0).
DEAD = {0x4141F4, 0x4142A8, 0x414610, 0x414344}
ACT = (0x14, 0xB4, 0xB8, 0xBC, 0xC0, 0x138, 0x140, 0x144, 0x14C, 0x1F8)


def s32(v):
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v >= 1 << 31 else v


def f2i(x):
    return struct.unpack("<i", struct.pack("<f", x))[0]


def env(r):
    if r.random() < 0.5:
        return [0x2100] + [f2i(1.0)] * 4 + [0, 0, 0, f2i(1.0)]
    return [r.choice((0x2100, 0xBE2))] + [f2i(r.random()) for _ in range(8)]


def colour(r):
    return s32(r.choice((0xFF, 0xFFFFFFFF, 0xFF0000FF, 0x808000FF, r.getrandbits(32), r.getrandbits(32))))


def actor(r):
    bits = lambda n: 0 if r.random() < 0.3 else s32(1 << r.randrange(32)) if r.random() < n else r.getrandbits(31)  # noqa: E731
    a = {"b": [r.choice((1, 1, 1, 0)), r.choice((0, 0, 1)), r.randrange(2)], "w": [
        r.choice((0, 1, 1, 1)), bits(0.8), bits(0.8), r.getrandbits(16), bits(0.8)] +
        [r.choice((0x10, 0x10, 0x20, 0x21, 0x1F, 0, 0x40, r.randrange(-5, 100))) for _ in range(4)] +
        [r.choice((0, 10, 20, 100, r.randrange(-10, 300)))]}
    a["n"], a["pal"] = r.choice((0, 1, 1, 2, 4)), None
    return a


def gen(r, ops=None, actors=None):
    ids = r.sample(range(0x200), 15) + [12]
    slots = []
    for i in ids:
        if r.random() < 0.4:
            wk = [0] * 7
        else:
            wk = [r.choice((0, 1, 1, 4, 5, 2, r.getrandbits(4))), r.choice((0, 0, 1, 2, 2, 3)), r.randrange(0, 12),
                  r.choice((0, 1, 5, 10, 30, r.randrange(-3, 60))), r.choice((0, 1, 1, 2, 3, -1)), r.randrange(2),
                  r.choice((0, 0, 1, 4, -1))]
        slots.append([i] + wk + env(r) + env(r) + env(r) + [r.choice((1, 7, 7, 0))] + env(r))
    actors = actors or [actor(r) for _ in range(13)]
    for a in actors:
        a["pal"] = [r.choice(ids) for _ in range(4)]
    c = {"slots": slots, "party": r.choice((5, 5, 4, 0, -1)), "act": actors, "nt": r.choice((0, 1, 3, 12)),
         "tgt": [r.randrange(13) for _ in range(12)], "depth": r.randrange(4), "cur": [r.randrange(13) for _ in range(4)]}
    if ops is None:
        ops = []
        for _ in range(r.randrange(4, 40)):
            op = r.choice(sorted(OPS) + sorted(SLICES) + [27] * 12 + [5] * 8 + [7, 24, 25, 25, 20] * 2)
            i, lv = r.choice(ids), r.choice((0, 0x40, 0x80, 0xFF, 0x60, r.randrange(-20, 400)))
            ln = r.choice((0, 1, 2, 5, 8, r.randrange(-2, 40)))
            v = [i]
            if op == 7:
                v = [i, r.choice((-1, 0, 1, 2, 3, 4, 5, 6, 7, 8, -2)), colour(r), ln, r.choice((1, 1, 0, 2, 3)), r.randrange(2)]
            elif op == 16:
                v = [r.choice((0, 1, 2, 3, -1)), i]
            elif op in (17, 18, 19):
                v = [i, r.getrandbits(8), colour(r), lv]
            elif op == 20:
                v = [i, r.randrange(3), colour(r), lv, colour(r), r.randrange(256)]
            elif op in (21, 22):
                v = [i, r.getrandbits(8)]
            elif op == 24:
                v = [i, r.choice((1, 2, 2, 0, 3)), colour(r), lv, colour(r), r.randrange(256), ln * 2 + r.randrange(2),
                     r.choice((0, 0, 1, 5))]
            elif op == 25:
                v = [i, r.choice((1, 2, 2, 0, 3)), colour(r), lv, ln, r.randrange(2), r.choice((0, 0, 1, 5))]
            elif op in (30, 35):
                v = [r.randrange(13)]
            elif op == 31:
                v = [r.randrange(13), colour(r), r.choice((0, 3, 9))]
            elif op == 33:
                v = [r.randrange(13), colour(r)]
            elif op == 34:
                v = [colour(r)]
            elif op == 36:
                v = [r.choice((0, 1, 2, 3, 4, 255))]
            elif op == 37:
                v = [r.choice((0, 1, 2, 3, 4, 255)), colour(r), lv, ln, r.randrange(2)]
            elif op == 38:
                v = [r.randrange(13), colour(r), lv, ln, r.randrange(2)]
            elif op == 40:
                v = [r.choice((0, 1 << r.randrange(8), r.getrandbits(8)))]
            elif op in SLICES:
                v = [r.randrange(13), ln]
            elif op == 39:
                v = [colour(r), lv, ln, r.randrange(2)]
            elif op in (1, 2, 3) and r.random() < 0.6:
                op, v = 27, []
            elif i != 12 and op in (17, 22) and r.random() < 0.1:
                v[0] = r.choice((-1, 0x200, 0x300))  # outside the texture table: GetTexture's NULL
            ops.append((op, v))
    c["ops"] = [(o, list(v)) for o, v in ops]
    return c


def directed(r):
    out = []
    for mode in range(-1, 9):  # a change through its end, every mode, the last repetition applied or not
        for reps in (1, 2, 0):
            for ap in (0, 1):
                c = gen(r, [])
                i = c["slots"][0][0]
                c["slots"][0][0x8B // 4 + 1] = 7
                c["ops"] = [(7, [i, mode, colour(r), 3, reps, ap])] + [(5, []), (9, [i]), (6, [i])] * 10 + [(13, [i]), (5, [])]
                out.append(c)
    for mode in (1, 2):  # an event through two lengths
        for back in (0, 1):
            for op in (24, 25):
                c = gen(r, [])
                i = c["slots"][0][0]
                v = ([i, mode, colour(r), 255, colour(r), 200, 6 * 2 + back, 2] if op == 24 else
                     [i, mode, colour(r), 255, 6, back, 2])
                c["ops"] = [(op, v)] + [(27, []), (23, [i])] * 18
                out.append(c)
    zero = lambda: {"b": [1, 0, 1], "w": [1] + [0] * 9, "n": 2, "pal": None}  # noqa: E731
    for word in (1, 2, 4):  # every bit of +0xb4 / +0xb8 / +0xc0 alone
        for lo in range(0, 32, 13):
            acts = [zero() for _ in range(13)]
            for j, a in enumerate(acts):
                a["w"][word] = s32(1 << ((lo + j) & 31))
            out.append(gen(r, [(30, [k]) for k in range(13)] + [(27, [])] * 14, acts))
    for lo in range(0, 130, 13):  # the slow stone's counter
        acts = [zero() for _ in range(13)]
        for j, a in enumerate(acts):
            a["w"][1], a["w"][9] = 0x100, lo + j
        out.append(gen(r, [(30, [k]) for k in range(13)], acts))
    vals = (0xF, 0x10, 0x11, 0x1F, 0x20, 0x21)
    combos = [(a, b, c, d) for a in vals[:3] for b in vals[3:] for c in vals[3:] for d in vals[3:]]
    for k in range(0, len(combos), 13):  # the side effects' words
        acts = [zero() for _ in range(13)]
        for a, cb in zip(acts, combos[k:k + 13]):
            a["w"][5:9] = list(cb)
        out.append(gen(r, [(30, [j]) for j in range(13)], acts))
    return out


def pack(c):
    w = [len(c["slots"])]
    for s in c["slots"]:
        w += s
    w.append(c["party"])
    for a in c["act"]:
        w += a["b"] + a["w"] + [a["n"]] + a["pal"]
    w += [c["nt"]] + c["tgt"] + [c["depth"]] + c["cur"] + [len(c["ops"])]
    for op, v in c["ops"]:
        w += [op] + (v + [0] * 8)[:8]
    return struct.pack("<%di" % len(w), *[s32(x) for x in w])


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    canary = "--canary" in sys.argv
    so, binp = args[0], args[1]
    n = int(args[2]) if len(args) > 2 else 3000
    rng = random.Random(int(args[3]) if len(args) > 3 else 106)
    cases = directed(random.Random(106106)) + [gen(rng) for _ in range(n)]
    with tempfile.TemporaryDirectory() as td:
        fi, fo = os.path.join(td, "i"), os.path.join(td, "o")
        with open(fi, "wb") as f:
            f.write(struct.pack("<i", len(cases)))
            for c in cases:
                f.write(pack(c))
        r = subprocess.run([binp] + (["--canary"] if canary else []) + [fi, fo], capture_output=True, text=True)
        if r.returncode:
            print("emu_palette: palette_cases failed (%d): %s" % (r.returncode, r.stderr.strip()[-300:]))
            return 1
        port = struct.unpack("<%di" % (os.path.getsize(fo) // 4), open(fo, "rb").read())
    e = emu_core.Emu(so)
    uc = e.uc
    uc.mem_map(0x60000000, 0x400000)
    low, cov, log = [], set(), []
    act_at = lambda i: B + 0x1A8 + 0x840 * i  # noqa: E731
    uc.hook_add(UC_HOOK_MEM_READ, lambda u, t, a, s, v, d: low.append(a), begin=0, end=0xFFF)
    for lo, hi in RANGES.values():
        uc.hook_add(UC_HOOK_CODE, lambda u, a, s, d: cov.add(a), begin=lo, end=hi - 4)
    tex0 = struct.pack("<i", 0x2100) + struct.pack("<8f", 1, 1, 1, 1, 0, 0, 0, 1)

    def get_texture(m):
        i = s32(m.arg(0))
        return TEX + i * 0x40 if 0 <= i < 0x200 else 0

    def release(m):
        t = m.arg(0)
        log.extend((1, (t - TEX) // 0x40))
        uc.mem_write(t, bytes(0x14) + tex0 + bytes(8))
        return 0

    def load(kind):
        def fn(m):
            i = (m.arg(0) - TEX) // 0x40
            log.extend((kind, i * 1000 + len(m.cstr(m.arg(1)))))
            e.w32(m.arg(0) + 4, i + 1000)
            return 0
        return fn
    e.hook(e.syms["_Z10GetTexturei"], get_texture)
    uc.mem_write(act_at(0) + 0x608, bytes(4))
    e.hook(e.syms["_ZN10MtxTexture7ReleaseEv"], release)
    e.hook(e.syms["_ZN10MtxTexture22LoadTextureFromICPFileEPKcP14MtxFileManager"], load(2))
    e.hook(e.syms["_ZN10MtxTexture22LoadTextureFromPNGFileEPKcP14MtxFileManager"], load(3))
    e.hook(e.syms["_Z14GetFileManagerv"], lambda m: 0x60310100)
    e.hook(e.syms["_ZN3App17setMemoryListTypeEi"], lambda m: log.extend((4, s32(m.arg(1)))) or 0)
    e.hook(e.syms["_ZN3App19resetMemoryListTypeEv"], lambda m: log.extend((4, -1)) or 0)
    e.hook(e.syms["_ZN9GameClass19SetDbgTextureFilterEP10MtxTexture"],
           lambda m: log.extend((5, (m.arg(1) - TEX) // 0x40)) or 0)
    party_at = e.r64(0x45CA60)
    uc.mem_write(NAME, b"abc\0")
    uc.mem_write(NAME + 0x20, b"abcde\0")
    work0 = bytes(0x1C) + tex0 * 3
    allwork, alltex = work0 * 0x200, (bytes(0x14) + tex0 + bytes(8)) * 0x200
    pos = bad = nops = 0
    for ci, c in enumerate(cases):
        uc.mem_write(W, allwork)
        uc.mem_write(TEX, alltex)
        for s in c["slots"]:
            uc.mem_write(W + 0x88 * s[0], struct.pack("<34i", *[s32(x) for x in s[1:35]]))
            uc.mem_write(TEX + 0x40 * s[0] + 4, struct.pack("<i", s[35]))
            uc.mem_write(TEX + 0x40 * s[0] + 0x14, struct.pack("<9i", *[s32(x) for x in s[36:45]]))
        e.w32(party_at, c["party"])
        uc.mem_write(B + 0x20, b"\0")
        for i, a in enumerate(c["act"]):
            p = act_at(i)
            uc.mem_write(p, bytes([a["b"][0]]))
            uc.mem_write(p + 0x628, bytes([a["b"][1]]))
            uc.mem_write(p + 0x62A, bytes([a["b"][2]]))
            for off, v in zip(ACT, a["w"]):
                e.w32(p + off, s32(v))
            o = OBJ + 0x100 * i
            e.w64(p + 0x648, o)
            e.w64(o + 0x98, LIST + 32 * i)
            e.w32(o + 0xA0, a["n"])
            for j in range(4):
                e.w64(LIST + 32 * i + 8 * j, PART + 0x60 * (4 * i + j))
                e.w32(PART + 0x60 * (4 * i + j) + 0x58, a["pal"][j])
        e.w32(B + 0x7E9C, c["nt"])
        for i, t in enumerate(c["tgt"]):
            e.w64(B + 0x7EA0 + 8 * i, act_at(t))
        e.w32(B + 0x81C0, c["depth"])
        for i, t in enumerate(c["cur"]):
            e.w32(B + 0x81DC + 0x2C * i, t)
        for oi, (op, v) in enumerate(c["ops"]):
            log.clear()
            nops += 1
            v = (v + [0] * 8)[:8]
            if op in SLICES:
                r, a = 0, act_at(v[0])
                obj = OBJ + 0x100 * v[0]
                if op == 40:
                    e.w32(B + 0x154, v[0])
                    e.w32(B + 0x15C, 0x10)
                    regs = {UC_ARM64_REG_X0: B}
                else:
                    e.w32(a + 0x514, v[1])
                    regs = {41: {UC_ARM64_REG_X20: a}, 42: {UC_ARM64_REG_X21: obj}, 43: {UC_ARM64_REG_X19: a, UC_ARM64_REG_X20: B},
                            44: {UC_ARM64_REG_X19: obj, UC_ARM64_REG_X8: a},
                            45: {UC_ARM64_REG_X19: a, UC_ARM64_REG_X8: a, UC_ARM64_REG_X0: B}}[op]
                if op not in (43, 45) or c["act"][v[0]]["n"] >= 1:  # (without images these two go on elsewhere)
                    for k, x in regs.items():
                        uc.reg_write(k, x)
                    uc.reg_write(UC_ARM64_REG_SP, emu_core.STACK - 0x1000)
                    uc.reg_write(UC_ARM64_REG_LR, emu_core.RET)
                    uc.ctl_remove_cache(SLICES[op][1], SLICES[op][1] + 4)
                    uc.emu_start(SLICES[op][0], SLICES[op][1], timeout=5_000_000)
            elif op in (1, 3):
                r = e.call(OPS[op], W, NAME + (0x20 if op == 3 else 0), v[0])
            elif op == 24:
                # x0..x7, then bool and int on the stack
                sp = emu_core.STACK - 0x1000
                uc.mem_write(sp, struct.pack("<qi", v[6] & 1, v[7]))
                r = e.call(OPS[op], W, v[0], v[1], v[2], v[3], v[4], v[5], v[6] >> 1)
            elif op < 30:
                r = e.call(OPS[op], W, *v[:7])
            elif op in (30, 31, 33, 35, 38):
                r = e.call(OPS[op], B, act_at(v[0]), *v[1:6])
            else:
                r = e.call(OPS[op], B, *v[:6])
            r = s32(r) if op == 9 else (r & 1) if op in (6, 23) else 0 if op != 16 else (r - W if r else -1)
            ac = e.r8(B + 0x20)
            for i in range(13):
                ac = (ac * 31 + e.r8(act_at(i) + 0x62A)) & 0xFFFFFFFF
            lc = zlib.crc32(struct.pack("<%di" % len(log), *log), len(log)) if log else 0
            want = (r, s32(zlib.crc32(uc.mem_read(W, 0x88 * 0x200))), s32(zlib.crc32(uc.mem_read(TEX, 0x40 * 0x200))),
                    s32(ac), s32(lc))
            got = port[pos:pos + 5]
            pos += 5
            if want != got:
                bad += 1
                if bad <= 8:
                    print("MISMATCH case %d op %d (%d %s): emu %s port %s" % (ci, oi, op, v, want, got))
                pos += 5 * (len(c["ops"]) - oi - 1)
                break
    notfull = 0
    for k, (lo, hi) in RANGES.items():
        miss = [a for a in range(lo, hi, 4) if a not in cov and a not in DEAD]
        print("coverage %s: %d / %d instructions%s" % (k, (hi - lo) // 4 - len(miss), (hi - lo) // 4,
                                                       " not run: " + " ".join(hex(a) for a in miss[:20]) if miss else ""))
        notfull += bool(miss)
    if low:
        print("reads below 0x1000: %s" % [hex(a) for a in low[:5]])
    print("emu_palette: %d cases (%d ops), %d mismatches, %d ranges not full" % (len(cases), nops, bad, notfull))
    if canary:
        return 0 if bad else 1
    return 1 if bad or low or notfull else 0


if __name__ == "__main__":
    sys.exit(main())
