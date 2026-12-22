#!/usr/bin/env python3
"""emu_sound.py -- Milestone 107: audio/sound_ctrl.cpp (SoundCtrlClass, MtxSoundManager's sources, the SE cache) against
libjniproxy.so under unicorn.

A case: 3 sources, 6 + 8 buffers, the cache's ids / use counts, SoundCtrlClass's 0xd0 bytes, the config's BGM set, the two
flag tables; then up to 24 ops on the same state. After every op the return value, every source / buffer / cache word, the
whole SoundCtrlClass block and the log of the outside calls (OpenSL ES play state / volume / mute / destroy,
SetBufferList, UpdateSource, the file loads, the clock) must be equal; each outside call answers the op's next scripted
value on both sides. Directed: whole tunes / jingles / fades run step by step, every fade mode, every flag table edge.
Every instruction of RANGES must run (DEAD: proven). Reads below 0x1000 fail the run.
Canary: sound_cases --canary (a jingle leaves the tune's id in +0x54) must mismatch.

usage: emu_sound.py <libjniproxy.so> <sound_cases> [cases] [seed] [--canary]
"""
import os
import random
import struct
import subprocess
import sys
import tempfile

from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ
from unicorn.arm64_const import UC_ARM64_REG_S0, UC_ARM64_REG_X1

import emu_core

G = emu_core.GAME
SC, MGR, DM = G + 0xB0, G + 0x174D8, G + 0x17500
MEM = 0x60000000
SRC, BUF, CBUF, CID, CUSE, LISTS, NAMES, SL, SLCODE, TABS, SCR = (MEM + 0x1000 * i for i in range(1, 12))
S, BF, M, D, C = ("_ZN14MtxSoundSource", "_ZN14MtxSoundBuffer", "_ZN15MtxSoundManager", "_ZN19MtxSoundDataManager",
                  "_ZN14SoundCtrlClass")
FM = "P14MtxFileManager"
OPS = {0: S + "11IsSetBufferEP14MtxSoundBuffer", 1: S + "10InitializeEv", 2: S + "6CreateEv", 3: S + "7ReleaseEv",
       4: S + "9SetBufferEP14MtxSoundBufferb", 5: S + "6IsPlayEv", 6: S + "4PlayEv", 7: S + "9SetVolumeEf",
       8: S + "4StopEb", 9: S + "7SetLoopEb", 10: S + "7SuspendEv", 11: S + "6ResumeEv", 12: S + "19GetPlaySampleOffsetEv",
       13: S + "17GetPlayByteOffsetEv", 14: BF + "9IsPlayingEv", 15: BF + "11GetPlayTimeEv", 16: M + "7SuspendEv",
       17: M + "6ResumeEv", 18: M + "10PlaySourceEi", 19: M + "4PlayEiP14MtxSoundBufferbS1_", 20: M + "4PlayEiibi",
       21: M + "6RePlayEi", 22: M + "12StopAllSoundEv", 23: M + "6UpdateEv",
       24: M + "13LoadSoundDataEPKciN14MtxSoundBuffer15SoundBufferTypeEi" + FM, 25: M + "13LoadSoundDataEPKcii" + FM,
       26: M + "15UnloadSoundDataEi", 27: D + "7ReleaseEv", 28: D + "8FinalizeEv",
       29: D + "13LoadSoundDataEPKciiP15MtxSoundManager" + FM, 30: D + "9CalcIndexEi", 31: D + "13CalcFreeIndexEv",
       32: D + "12GetSoundDataEi", 33: C + "4InitEv", 34: C + "7releaseEv", 35: C + "17ReadResourceSoundEv",
       36: C + "7SuspendEv", 37: C + "6ResumeEv", 38: C + "15EndUpdateThreadEv", 39: C + "17StartUpdateThreadEv",
       40: C + "11BGMFadeInitEv", 41: C + "10BGMFadeSetEii", 42: C + "11BGMFadeFuncEv", 43: C + "4StopEib",
       44: C + "14ResetBGMVolumeEv", 45: C + "10SyncUpdateEv", 46: C + "6UpdateEv", 47: C + "13UpdateChannelEib",
       48: C + "4PlayEiiib", 49: C + "12SetBGMVolumeEi", 50: C + "9SetVolumeEii", 51: C + "11SetSEVolumeEi",
       52: C + "9SetVolumeEi", 53: C + "9ReserveSEEi", 54: C + "10ReserveSE2Ei", 55: C + "10ReserveBGMEib",
       56: C + "13ReserveJINGLEEi", 57: C + "9IsPlayBGMEv", 58: C + "11IsPlayTrackEi", 59: C + "14IsReserveTrackEi",
       60: C + "17GetReserveSoundIDEi", 61: "_ZN17SoundUpdateObject3RunEPv", 62: D + "10InitializeEv"}
BOOLS = {0, 2, 5, 6, 8, 14, 18, 19, 20, 24, 25, 29, 39, 42, 47, 48, 57, 58}
VOID = {1, 3, 4, 7, 9, 10, 11, 16, 17, 21, 22, 23, 26, 33, 34, 36, 37, 38, 40, 41, 43, 44, 45, 46, 49, 50, 51, 52, 53, 54, 55,
        56, 61}
EXTRA = {C + "13ReserveJINGLEEi": (0x41A8E4, 0x41A8FC), "DM Create": (0x37B1D8, 0x37B2A4)}
# Dead: the stack guards; _MALLOC'd tables never overlap their source (the scalar heads of the flag loops run for the
# tails); Create's negative count / count 0, 1 exits (GameClass::Initialize passes 8).
GUARD = "__stack_chk_fail"
NFUN = 24


def s32(v):
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v >= 1 << 31 else v


def f2i(x):
    return struct.unpack("<i", struct.pack("<f", x))[0]


def name(c):
    return "" if c < 0 else "%s%d_%d.dat" % ("sndc" if c >= 1000 else "snd", c // 100 % 10, c % 100)


def hsh(s):
    h = 5381
    for c in s.encode():
        h = (h * 33 + c) & 0xFFFFFFFF
    return s32(h)


def rvs(r, good=0.4):
    if r.random() < good:  # every call succeeds (states 1..3)
        return [r.choice((1, 2, 3, 4, 5, 7, 11, 13, 17, 19, 23)) for _ in range(NFUN)]
    if r.random() < 0.2:
        return [r.choice((0, 10, 20, 30, 40)) for _ in range(NFUN)]
    return [r.randrange(1000) for _ in range(NFUN)]


def buffer(r, kind):
    return [r.choice((0, 1, 1, 2)), r.choice((-1, kind * 100 + r.randrange(6), kind * 100 + r.randrange(6),
                                              1000 + kind * 100 + r.randrange(6))),
            r.choice((-1, 0, 1, 2)), r.choice((0, r.randrange(1, 500000))), 44100, r.choice((1, 2)), 16, r.randrange(6)]


def source(r, i):
    nb = r.choice((0, 1, 1, 1, 2))
    pl = r.choice((0, 1, 1, 1))
    itf = int(pl and r.random() < 0.85)
    if itf == 0 and r.random() < 0.8:
        nb = 0  # (Play / Stop read the play interface unchecked once a player and a list exist)
    if pl and not itf:
        nb = 0
    return [f2i(r.choice((0.0, 1.0, 0.5, r.random()))), r.randrange(1000), nb] + \
        [r.choice((r.randrange(6), 100 + r.randrange(8))) for _ in range(2)] + \
        [pl, itf, itf, r.randrange(2), r.randrange(2), r.randrange(2) if itf or not pl else 0, r.randrange(1000)]


def ctrl(r):
    w = bytearray(0xD0)
    p8 = lambda o, v: struct.pack_into("<B", w, o, v)  # noqa: E731
    p32 = lambda o, v: struct.pack_into("<i", w, o, s32(v))  # noqa: E731
    for c in range(3):
        for o in (0, 0x1C, 0x1F, 0x3C, 0x3F, 0x74):
            p8(o + c, r.choice((0, 0, 1)))
        for o in (4, 0x24):
            p32(o + 4 * c, r.choice((0, 1)) if c == 0 else 2)
        for o in (0x10, 0x30, 0x78):
            p32(o + 4 * c, r.choice((0, 1, 2, 3, 4, 5, 5, -1)))
        p32(0x44 + 4 * c, r.choice((100, 50, 0, r.randrange(101))))
    p32(0x50, r.choice((-1, -1, -1, 70)))
    p32(0x54, r.randrange(6))
    p32(0x68, r.choice((-1, -1, 0, 1, 2)))
    p32(0x6C, r.randrange(20))
    p32(0x70, r.randrange(30))
    p8(0x84, r.choice((0, 0, 0, 1)))
    p8(0xC8, int(r.random() < 0.04))
    return list(struct.unpack("<52i", w))


def op(r, o=None):
    o = r.choice(sorted(OPS) + [45] * 25 + [53, 54, 55, 55, 56, 56, 48, 48, 41, 5, 58, 57, 29, 29, 31] * 2) if o is None else o
    v = [r.randrange(3), r.choice((r.randrange(6), 100 + r.randrange(8))), 0, 0, 0]
    if o == 7:
        v[1] = f2i(r.choice((0.0, 0.005, 0.01, 0.02, 0.5, 0.99, 1.0, 2.0, -1.0, r.random(), r.random())))
    elif o in (4, 19):
        v[1] = r.choice((-1, v[1], v[1], v[1]))
        v[2], v[3] = r.randrange(2), r.choice((-1, -1, r.randrange(6)))
        if o == 19 and r.random() < 0.15:
            v[0] = r.choice((-1, 3))
    elif o in (18, 21):
        v[0] = r.choice((0, 1, 2, 2, 1, 0, -1, 3))
    elif o == 20:
        v[0] = r.choice((0, 1, 2, 0, 1, 2, -1, 3))
        v[1], v[2], v[3] = r.choice((0, 1, 3, 5, -1, 6)), r.randrange(2), r.choice((-1, 0, 2, 6))
    elif o in (24, 25, 26):
        v[1] = r.randrange(6)
        v[2], v[3], v[4] = r.choice((0, 100, 200)) + r.randrange(6), r.choice((0, 3, 1)), r.choice((-1, 100))
    elif o == 29:
        v[0], v[3], v[4] = r.randrange(6), r.randrange(2), r.choice((-1, 64))
    elif o in (30, 32):
        v[0] = r.randrange(-1, 8)
    elif o == 41:
        v[0], v[1] = r.choice((0, 0, 1, 1, 2, -1)), r.choice((-1, 0, 1, 5, 12, r.randrange(30)))
    elif o == 43:
        v[1] = r.randrange(2)
    elif o == 47:
        v[1] = r.choice((1, 1, 1, 0))
    elif o == 48:
        v[0] = r.randrange(3)
        v[1] = r.choice((0, 1)) if v[0] == 0 else 2
        if r.random() < 0.1:
            v[1] = r.choice((0, 1, 2, 3))
        v[2] = r.choice((0, 1, 2, 3, 4, 5, 9, 40, 90, -1))
    elif o in (49, 51, 52):
        v[0] = r.choice((0, 1, 50, 100, r.randrange(101)))
    elif o == 50:
        v[0], v[1] = r.randrange(101), r.choice((0, 1, 2, 3, -1))
    elif o in (53, 54, 55, 56):
        v[0], v[1] = r.choice((0, 1, 2, 3, 4, 5, 40)), r.choice((0, 0, 1))
    elif o == 61:
        v[0] = r.choice((1, 1, 0))
    return [o] + v + rvs(r)


def gen(r, ops=None):
    c = {"src": [source(r, i) for i in range(3)], "buf": [buffer(r, r.randrange(2)) for _ in range(6)],
         "cache": [buffer(r, 2) for _ in range(8)], "use": [r.randrange(6) for _ in range(8)], "ctrl": ctrl(r),
         "mode": r.choice((0, 1, 1)), "init": int(r.random() < 0.8), "cap": -1,
         "tab": [[int(r.random() < 0.9), [r.choice((0, 0, 1, 2)) for _ in range(r.choice((0, 3, 7, 8, 33, 45, 70, 96)))]]
                 for _ in range(2)]}
    ids = r.sample(range(8), 8)
    c["cid"] = [i if r.random() < 0.8 else -1 for i in ids]
    if ops is None:
        ops = [op(r, 35)] if r.random() < 0.8 else []
        ops += [op(r) for _ in range(r.randrange(4, 24))]
    c["ops"], c["cap2"] = ops, r.randrange(2)
    return c


def directed(r):
    out = []
    good = [1, 2, 4, 5, 7, 11, 13, 14, 17, 22, 23, 25] * 2
    g = lambda o, *v: [o] + (list(v) + [0] * 5)[:5] + good  # noqa: E731
    for n in (0, 1, 7, 8, 9, 31, 32, 33, 40, 64, 72, 75):  # every vector / scalar mix of the flag loops
        c = gen(r, [g(35)])
        c["tab"] = [[1, [(i * 7 % 3) for i in range(n)]], [1, [(i * 5 % 3) for i in range(n)]]]
        out.append(c)
    for mode in (0, 1, 2):  # a tune, a fade through its end, a jingle over it, the tune again
        for ln in (1, 5, 12):
            for set_ in (0, 1):
                ops = [g(33), g(35), g(55, 3, 0), g(45), g(45), g(41, mode, ln)] + [g(45)] * (ln + 2)
                ops += [g(56, 2), g(45), g(57), g(45), g(55, 3, 0), g(45), g(55, 3, 0), g(45), g(55, 3, 1), g(45), g(55, 0, 0),
                        g(45), g(45)]
                c = gen(r, ops)
                c["mode"] = set_
                out.append(c)
    for ch, res in ((1, 53), (2, 54)):
        out.append(gen(r, [g(33), g(35)] + [x for i in (1, 2, 3, 1, 9, 10, 11, 12, 13, 14, 0) for x in (g(res, i), g(45))]))
    for o in sorted(OPS):  # every op on many states
        for _ in range(12):
            out.append(gen(r, [op(r, 35)] + [op(r, o) for _ in range(6)]))
    return out


def pack(c):
    w = []
    for s in c["src"] + c["buf"] + c["cache"]:
        w += s
    w += c["cid"] + c["use"] + c["ctrl"] + [c["mode"], c["init"], c["cap"]]
    for ok, t in c["tab"]:
        w += [ok, len(t)] + t
    w.append(len(c["ops"]))
    for o in c["ops"]:
        w += o
    return struct.pack("<%di" % len(w), *[s32(x) for x in w])


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    canary = "--canary" in sys.argv
    so, binp = args[0], args[1]
    n = int(args[2]) if len(args) > 2 else 3000
    rng = random.Random(int(args[3]) if len(args) > 3 else 107)
    cases = directed(random.Random(107107)) + [gen(rng) for _ in range(n)]
    with tempfile.TemporaryDirectory() as td:
        fi, fo = os.path.join(td, "i"), os.path.join(td, "o")
        with open(fi, "wb") as f:
            f.write(struct.pack("<i", len(cases)))
            for c in cases:
                f.write(pack(c))
        r = subprocess.run([binp] + (["--canary"] if canary else []) + [fi, fo], capture_output=True, text=True)
        if r.returncode:
            print("emu_sound: sound_cases failed (%d): %s" % (r.returncode, r.stderr.strip()[-300:]))
            return 1
        port = open(fo, "rb").read()
    e = emu_core.Emu(so)
    uc = e.uc
    uc.mem_map(MEM, 0x100000)
    uc.mem_write(SLCODE, b"\xc0\x03\x5f\xd6" * 64)
    ranges = {}
    for k, nm in OPS.items():
        a = e.syms[nm]
        ranges[nm] = a
    ends = sorted(set(e.syms.values()))
    import bisect
    ranges = {k: (a, ends[bisect.bisect_right(ends, a)]) for k, a in ranges.items()}
    ranges.update(EXTRA)
    low, cov, log, rv, st = [], set(), [], [], [0]
    uc.hook_add(UC_HOOK_MEM_READ, lambda u, t, a, s, v, d: low.append((a, u.reg_read(emu_core.UC_ARM64_REG_PC))), begin=0,
                end=0xFFF)
    for lo, hi in ranges.values():
        uc.hook_add(UC_HOOK_CODE, lambda u, a, s, d: cov.add(a), begin=lo, end=hi - 4)

    def R():
        st[0] += 1
        return rv[(st[0] - 1) % len(rv)]
    # The fake OpenSL ES objects of source i: SL + 0x100 i: object +0, play +0x10, volume +0x20; the vtables hold hooked code.
    for j in range(32):
        e.w64(SL + 0x800 + 8 * j, SLCODE + 0xF0)
    for vt, slots in ((SL + 0x400, {6: 0}), (SL + 0x480, {0: 1, 1: 2}), (SL + 0x500, {0: 3, 3: 4})):
        for k in range(16):
            e.w64(vt + 8 * k, SLCODE + 0xF0)
        for k, code in slots.items():
            e.w64(vt + 8 * k, SLCODE + 4 * code)
    for i in range(3):
        e.w64(SL + 0x100 * i, SL + 0x400)
        e.w64(SL + 0x100 * i + 0x10, SL + 0x480)
        e.w64(SL + 0x100 * i + 0x20, SL + 0x500)
    who = lambda m: (m.arg(0) - SL) // 0x100  # noqa: E731

    def get_state(m):
        v = R()
        log.extend((1, who(m)))
        e.w32(m.arg(1), 1 + v % 3)
        return 0 if v % 10 else 1

    def set_state(m):
        log.extend((2, who(m), s32(m.arg(1))))
        return 0 if R() % 10 else 1
    e.hook(SLCODE, lambda m: log.extend((5, who(m))) or 0)
    e.hook(SLCODE + 4, set_state)
    e.hook(SLCODE + 8, get_state)
    e.hook(SLCODE + 12, lambda m: log.extend((3, who(m), s32((m.arg(1) & 0xFFFF) << 16) >> 16)) or 0)
    e.hook(SLCODE + 16, lambda m: log.extend((4, who(m), m.arg(1) & 1)) or 0)

    def bid(a):
        if not a:
            return -1
        return (a - BUF) // 0x90 if BUF <= a < BUF + 0x1000 else 100 + (a - e.r64(DM + 8)) // 0x90
    baddr = lambda b: 0 if b < 0 else BUF + 0x90 * b if b < 100 else e.r64(DM + 8) + 0x90 * (b - 100)  # noqa: E731
    saddr = lambda i: SRC + 0x60 * i  # noqa: E731

    def set_list(m):
        p, n = m.arg(0), s32(m.arg(2))
        i = (p - SRC) // 0x60
        bufs = [e.r64(m.arg(1) + 8 * k) for k in range(n)]
        log.extend([6, i, n] + [bid(b) for b in bufs])
        v = R() % 10
        e.w64(p + 0x10, LISTS + 0x40 * i + 0x400)
        e.w32(p + 0x18, n)
        for k, b in enumerate(bufs):
            e.w64(LISTS + 0x40 * i + 0x400 + 8 * k, b)
        uc.mem_write(p + 0x50, b"\0")
        for off, d in ((0x30, 0), (0x38, 0x10), (0x48, 0x20)):
            e.w64(p + off, SL + 0x100 * i + d if v else 0)
        return 0

    def intern(s):
        a = e.alloc(len(s) + 1, s.encode() + b"\0")
        return a

    def load(m):
        b, nm, ty, cap = m.arg(0), m.cstr(m.arg(1)), s32(m.arg(2)), s32(m.arg(3))
        log.extend((8, bid(b), hsh(nm), ty, cap))
        v = R()
        if v % 8 == 0:
            return 0
        e.w32(b, 1 if ty == 0 else 2)
        e.w64(b + 8, intern(nm))
        e.w32(b + 0x2C, v % 6)
        return 1

    def release(m):
        log.extend((9, bid(m.arg(0))))
        e.w32(m.arg(0), 0)
        e.w64(m.arg(0) + 8, 0)
        return 0
    quiet = [False]

    def init(m):
        if not quiet[0]:
            log.extend((10, bid(m.arg(0))))
        else:
            uc.mem_write(m.arg(0), bytes(0x90))
        return 0
    e.hook(e.syms[S + "13SetBufferListEPP14MtxSoundBufferib"], set_list)
    e.hook(e.syms[M + "12UpdateSourceEib"], lambda m: log.extend((7, s32(m.arg(1)), m.arg(2) & 1)) or 0)
    e.hook(e.syms[BF + "8LoadDataEPKcNS_15SoundBufferTypeEi" + FM], load)
    e.hook(e.syms[BF + "7ReleaseEv"], release)
    e.hook(e.syms[BF + "10InitializeEv"], init)
    e.hook(e.syms["_ZN14MtxFileManager11IsFileExistEPKc"], lambda m: log.extend((11, hsh(m.cstr(m.arg(1))))) or int(R() % 3 != 0))
    e.hook(e.syms["_ZN9GameClass19IsPaymentItemEnableEi"], lambda m: log.extend((12, s32(m.arg(1)))) or R() % 2)
    e.hook(e.syms["_ZN9GameClass25IsNoPaymentUseChipTuneBGMEi"], lambda m: log.extend((13, s32(m.arg(1)))) or R() % 2)
    e.hook(e.syms["_Z20GetCurrentTimeMillisv"], lambda m: log.append(15) or 1000 + R())
    e.hook(e.syms["_ZN3App17setMemoryListTypeEi"], lambda m: 0)
    e.hook(e.syms["_ZN3App19resetMemoryListTypeEv"], lambda m: 0)
    e.hook(e.syms["_ZN9bytearray4freeEv"], lambda m: 0)
    e.hooks["strcmp"] = lambda m: int(m.cstr(m.arg(0)) != m.cstr(m.arg(1)))

    def fmt(m):
        t = m.format_c(m.cstr(m.arg(2)), [m.arg(3), m.arg(4)])
        uc.mem_write(m.arg(0), t.encode() + b"\0")
        return len(t)
    e.hook(0x41A8FC, fmt)
    cur = [None]
    give = []
    e.hooks["malloc"] = lambda m: give.pop(0) if give else e.alloc(m.arg(0) or 1)

    def create():  # the same memory again, so that the sources' pointers into the old cache stay what they were
        give[:] = [CBUF, CUSE, CID]
        quiet[0] = True
        r = e.call(D + "6CreateEi", DM, 8) & 1
        quiet[0] = False
        return r

    def data(m):
        nm = m.cstr(m.arg(1))
        log.extend((14, hsh(nm)))
        ok, t = cur[0]["tab"][0 if nm[0] == "b" else 1]
        if not ok:
            uc.reg_write(UC_ARM64_REG_X1, 0)
            return 0
        raw = struct.pack(">H", len(t)) + bytes(t)
        a = TABS + 0x100 * (nm[0] == "b")  # (above the heap: the loops' other no-overlap test)
        if cur[0]["cap2"]:
            a = e.alloc(len(t) + 64)
        uc.mem_write(a, raw)
        uc.reg_write(UC_ARM64_REG_X1, len(t) + 2)
        return a
    e.hook(e.syms["_ZN9GameClass16CreateDataBufferEPKc"], data)
    capp = e.r64(0x45CC08)
    heap0, pos, bad, nops = e.heap, 0, 0, 0
    for ci, c in enumerate(cases):
        e.heap = heap0
        cur[0] = c
        e.w32(MGR, 3)
        e.w64(MGR + 8, SRC)
        e.w32(MGR + 0x10, 6)
        e.w64(MGR + 0x18, BUF)
        uc.mem_write(MGR + 0x20, b"\0\0")
        e.w32(DM, 8)
        e.w64(DM + 8, CBUF)
        e.w64(DM + 0x10, CID)
        e.w64(DM + 0x18, CUSE)
        for i, s in enumerate(c["src"]):
            p = saddr(i)
            uc.mem_write(p, bytes(0x60))
            e.w32(p, s[0])
            e.w64(p + 8, s[1])
            e.w64(p + 0x10, LISTS + 0x40 * i if s[2] else 0)
            e.w32(p + 0x18, s[2])
            for k in range(2):
                e.w64(LISTS + 0x40 * i + 8 * k, baddr(s[3 + k]))
            for off, d, f in ((0x30, 0, s[5]), (0x38, 0x10, s[6]), (0x48, 0x20, s[7])):
                e.w64(p + off, SL + 0x100 * i + d if f else 0)
            e.w64(p + 0x28, SCR if s[1] & 1 else 0)  # (the streaming scratch buffer: freed with the list)
            uc.mem_write(p + 0x50, bytes(s[8:11]))
            e.w64(p + 0x58, s[11])
        for i, b in enumerate(c["buf"] + c["cache"]):
            p = BUF + 0x90 * i if i < 6 else CBUF + 0x90 * (i - 6)
            uc.mem_write(p, bytes(0x90))
            e.w32(p, b[0])
            e.w64(p + 8, intern(name(b[1])) if b[1] >= 0 else 0)
            e.w64(p + 0x10, saddr(b[2]) if b[2] >= 0 else 0)
            for off, v in zip((0x18, 0x1C, 0x20, 0x24, 0x2C), b[3:8]):
                e.w32(p + off, v)
        uc.mem_write(CID, struct.pack("<8i", *c["cid"]))
        uc.mem_write(CUSE, struct.pack("<8i", *c["use"]))
        uc.mem_write(SC, struct.pack("<52i", *c["ctrl"]))
        uc.mem_write(SC + 0x94, bytes(0x1C))
        e.w32(G + 0x1A144, c["mode"])
        uc.mem_write(G + 0x17520, bytes([c["init"]]))
        e.w32(capp, c["cap"])
        for oi, o in enumerate(c["ops"]):
            nops += 1
            k, v = o[0], o[1:6]
            rv[:] = o[6:]
            st[0] = 0
            log.clear()
            f = OPS[k]
            if k == 7:
                uc.reg_write(UC_ARM64_REG_S0, v[1] & 0xFFFFFFFF)
                r = e.call(f, saddr(v[0]))
            elif k in (0, 4):
                r = e.call(f, saddr(v[0]), baddr(v[1]), v[2])
            elif k == 9:
                r = e.call(f, saddr(v[0]), v[1] & 1)
            elif k < 14:
                r = e.call(f, saddr(v[0]), 0)
            elif k < 16:
                r = e.call(f, baddr(v[1]))
                if k == 15:
                    r = uc.reg_read(UC_ARM64_REG_S0)
            elif k in (18, 21):
                r = e.call(f, MGR, v[0])
            elif k == 19:
                r = e.call(f, MGR, v[0], baddr(v[1]), v[2], baddr(v[3]))
            elif k == 20:
                r = e.call(f, MGR, v[0], v[1], v[2], v[3])
            elif k in (24, 25):
                a = intern(name(v[2]))
                r = e.call(f, MGR, a, v[1], *((v[3], v[4]) if k == 24 else (v[4],)), 0)
            elif k == 26:
                r = e.call(f, MGR, v[1])
            elif k < 24:
                r = e.call(f, MGR)
            elif k in (27, 28):
                e.call(f, DM)
                if v[0] & 1:
                    e.call(D + "10InitializeEv", DM)
                r = create()
            elif k == 62:
                e.call(f, DM)
                r = (e.call(OPS[29], DM, intern("x"), v[0], 0, 0, 0) & 1) * 4 + s32(e.call(OPS[31], DM))
                r += create() * 16
            elif k == 29:
                r = e.call(f, DM, intern(name(200 + v[0])), v[0], v[4], MGR if v[3] else 0, 0)
            elif k in (30, 32):
                r = e.call(f, DM, v[0])
                r = bid(r) if k == 32 else r
            elif k == 31:
                r = e.call(f, DM)
            elif k == 61:
                r = e.call(f, SCR, SC if v[0] else 0)
            else:
                r = e.call(f, SC, *v[:4])
            if k == 35:
                r &= 1
                for cn, pt in ((0xA0, 0xA8), (0x94, 0x98)):
                    if e.r64(SC + pt):
                        for x in uc.mem_read(e.r64(SC + pt), e.r32(SC + cn)):
                            r = (r * 3 + x) & 0xFFFFFFFF
            r = 0 if k in VOID else (r & 1) if k in BOOLS else s32(r)
            t = [r]
            for i in range(3):
                p = saddr(i)
                nb = e.r32(p + 0x18)
                lp = e.r64(p + 0x10)
                t += [e.r32(p), s32(e.r64(p + 8)), nb] + [bid(e.r64(lp + 8 * j)) if j < nb else -1 for j in range(2)]
                t += [int(e.r64(p + x) != 0) for x in (0x30, 0x38, 0x48)] + list(uc.mem_read(p + 0x50, 3)) + [s32(e.r64(p + 0x58))]
            t.append(e.r8(MGR + 0x20) | e.r8(MGR + 0x21) << 8)
            for i in range(14):
                p = baddr(i if i < 6 else 94 + i)
                t += [e.r32(p), hsh(e.cstr(e.r64(p + 8))) if e.r64(p + 8) else 0]
            for i in range(8):
                t += [e.r32(e.r64(DM + 0x10) + 4 * i), e.r32(e.r64(DM + 0x18) + 4 * i)]
            w = list(struct.unpack("<52i", uc.mem_read(SC, 0xD0)))
            t += [0 if 0x94 <= 4 * i < 0xB0 else x for i, x in enumerate(w)]
            t += [len(log)] + log
            m = struct.unpack_from("<i", port, pos)[0]
            got = list(struct.unpack_from("<%di" % m, port, pos + 4))
            pos += 4 + 4 * m
            if got != t:
                bad += 1
                if bad <= 8:
                    d = [(i, a, b) for i, (a, b) in enumerate(zip(t, got)) if a != b][:6]
                    print("MISMATCH case %d op %d (%s %s): (index, emu, port) %s log emu %s port %s" % (
                        ci, oi, f.split("E")[0][-18:], v, d, log[:24], got[len(t) - len(log):][:24]))
                for _ in range(len(c["ops"]) - oi - 1):
                    pos += 4 + 4 * struct.unpack_from("<i", port, pos)[0]
                break
    notfull = total = 0
    chk = e.imports and [a for a, nm in e.imports.items() if nm == GUARD][0]
    del chk
    seen = set()
    for k, (lo, hi) in sorted(ranges.items(), key=lambda x: x[1]):
        if lo in seen:
            continue
        seen.add(lo)
        code = uc.mem_read(lo, hi - lo)
        miss = []
        for a in range(lo, hi, 4):
            if a in cov:
                continue
            w = struct.unpack_from("<I", code, a - lo)[0]
            tgt = a + (((w & 0x3FFFFFF) ^ 0x2000000) - 0x2000000) * 4
            if w >> 26 == 0x25 and tgt == 0x4376C0 or w == 0xD503201F and a > lo:
                continue  # the stack guard, the alignment nops after it
            miss.append(a)
        total += (hi - lo) // 4
        if [a for a in miss if a not in DEAD]:
            notfull += 1
            print("coverage %s: not run %s" % (k, " ".join(hex(a) for a in miss if a not in DEAD)))
    if low:
        print("reads below 0x1000: %s" % [(hex(a), hex(p)) for a, p in low[:5]])
    print("emu_sound: %d cases (%d ops), %d mismatches, %d ranges not full, %d instructions" % (
        len(cases), nops, bad, notfull, total))
    if canary:
        return 0 if bad else 1
    return 1 if bad or low or notfull else 0


DEAD = {0x379F88, 0x379F8C}  # PlaySource with a list of 0 buffers: SetBufferList stores a list only with 1 or more

if __name__ == "__main__":
    sys.exit(main())
