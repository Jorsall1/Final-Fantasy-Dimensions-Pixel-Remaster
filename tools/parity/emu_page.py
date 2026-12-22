#!/usr/bin/env python3
"""emu_page.py -- Milestone 109: game/menu_page.cpp (Config, Quick Save, Help, the memory edit's list, the shop's item
detail and MenuClass's small checks) and game/menu_worldmap.cpp (the world map page) against libjniproxy.so under
unicorn.

Each case is a MenuClass image (+0..+0xc0f, pointer slots apart), the config block, the Config widget's items, six item
records with the bag, the job table, a member record and a field's events; a sequence of ops runs on it with scripted
answers of the outside calls (keys, dialogs, touches as float bits). Compared after every op: the result, every outside
call with its arguments in order, the whole state, the world map's places, rows and floats bit for bit. Every instruction
of RANGES must run (DEAD: proven). Reads below 0x1000 fail.
The touch widgets themselves (MenuWidget, JobsMenu*) are hooked: their construction is compared as ids, messages and
rectangles.
Canary: page_cases --canary (the help's pages round down; a picked place one row off) must mismatch.

usage: emu_page.py <libjniproxy.so> <page_cases> [cases] [seed] [--canary]
"""
import os
import random
import struct
import subprocess
import sys
import tempfile

from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ
from unicorn.arm64_const import (UC_ARM64_REG_LR, UC_ARM64_REG_PC, UC_ARM64_REG_S0, UC_ARM64_REG_S1, UC_ARM64_REG_SP)

import emu_core

G = emu_core.GAME
M = G + 0x34460
F = G + 0x350D0
MEM = 0x61000000
W3, LEVELS, CH, TEX, TOUCH, JOBS, MEMB, EVS, HELPL, MSGS, CNT, BAG, VT, STORY = (MEM + x for x in (
    0, 0x1000, 0x2000, 0x8000, 0x8100, 0x9000, 0xB000, 0xC000, 0x12000, 0x20000, 0x40000, 0x41000, 0x42000, 0x50000))
HPAIR, HSTR = MEM + 0x48000, MEM + 0x49000
P = "_ZN9MenuClass"
OPS = [("10ConfigFuncEv", 0x4013D0, 0x401968), ("11SuspendFuncEv", 0x401968, 0x401B70), ("8HelpFuncEv", 0x401DEC, 0x401F10),
       ("14HelpFuncColumnEv", 0x405744, 0x405928), ("12HelpFuncPageEv", 0x405928, 0x405A58),
       ("18HelpFuncPageReturnEv", 0x405A58, 0x405AA0), ("13HelpFuncStartEv", 0x4056A4, 0x405744), ("7SetHelpEiiib", 0x405468, 0x405538),
       ("7SetHelpEv", 0x405608, 0x4056A4), ("13SetHelpDialogEiib", 0x405538, 0x405608), ("13SetHelpDialogEv", 0x4053CC, 0x405468),
       ("14InitHelpReturnEv", 0x3FA288, 0x3FA30C), ("16CreateMemoryListEv", 0x403A14, 0x403C30),
       ("17UpdateMemoryParamEv", 0x4038B0, 0x403A14), ("18InitMemoryEditInfoEv", 0x403818, 0x403828),
       ("26SetMemoryEditDialogConfirmEv", 0x403828, 0x403888), ("18GetItemMemoryParamEi", 0x403888, 0x4038B0),
       ("18ShopItemDetailFuncEi", 0x406344, 0x406520), ("18IsItemDetailEnableEP9ITEM_DATA", 0x403C30, 0x403C5C),
       ("10InitWidgetEb", 0x406520, 0x406578), ("9SetScrollEiiii", 0x406650, 0x4066D8), ("17SetScrollPotisionEi", 0x411688, 0x4116CC),
       ("15check_jobMasterEP13MEMBER_STATUSi", 0x40290C, 0x402968), ("18check_jobAllMasterEP13MEMBER_STATUS", 0x402968, 0x402A38),
       ("18check_equipAbilityEP13MEMBER_STATUS", 0x403024, 0x40303C), ("21IsAbilityChangeEnableEP13MEMBER_STATUS", 0x40303C, 0x40305C),
       ("_ZN9GameClass16GetHelpPageCountEi", 0x3F3440, 0x3F3470), ("12InitWorldMapEv", 0x3FA30C, 0x3FA330),
       ("15ReleaseWorldMapEv", 0x3F7B80, 0x3F7C00), ("16SetWorldMapParamEv", 0x3FA330, 0x3FA684),
       ("23CreateWorldMapPlaceListEi", 0x411810, 0x411C60), ("12ExecWorldMapEv", 0x401F10, 0x4026C4),
       ("_ZN9GameClass19GetUserMemberStringEi", 0x3E7B88, 0x3E7F7C), ("_ZN9GameClass10GetLvParamEii", 0x3E35D0, 0x3E3694),
       ("_ZN9GameClass8LoadHelpEv", 0x3DD9B4, 0x3DDB18), ("_ZN9GameClass20GetHelpMessageColumnEi", 0x3F34C0, 0x3F34EC),
       ("_ZN9GameClass18GetHelpMessageLineEiii", 0x3F34EC, 0x3F353C)]
# ExecWorldMap 0x4022c4: the tapped place is not on the list -- the list holds exactly the places of the tab's kind the same
# loop accepts. The exception landing pads after the returns (operator delete + _Unwind_Resume) and the stack guards' failure calls.
DEAD = set(range(0x3FA660, 0x3FA684, 4)) | set(range(0x411C34, 0x411C60, 4)) | {0x4026C0, 0x4022C4}
BOOL = {2, 3, 4, 5, 6, 17, 18, 22, 23, 24, 25, 31}
NRV, NFV = 24, 16
IMG = [o for o in range(0, 0xC10, 4) if not 0x748 <= o < 0x808]
CFG_IDS = range(0x1B4, 0x1D3)


def s32(v):
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v >= 1 << 31 else v


def fb(x):
    return struct.unpack("<i", struct.pack("<f", x))[0]


def hsh(s):
    h = 5381
    for c in s:
        h = (h * 33 + c) & 0xFFFFFFFF
    return s32(h)


WORDS = (0, 1, 2, -1, 5, 8)


def gen_op(r, op, n_ev, sets=()):
    a = [r.choice((0, 1, 2, 5, 7, 14, r.randrange(-20, 400), r.randrange(1 << 16))) for _ in range(4)]
    pk = {}

    def poke(o, *v):
        if r.random() < 0.75:
            pk[o] = r.choice(v)
    if op in (0, 1):
        poke(0x40, 0, 0, 0, 1, 2, 3 if op == 1 else 0)
    if op in (0, 3, 4, 2):
        poke(0xBA8, 0, 0x186, 0x4E20, 0x4E22)
    if 2 <= op <= 11:
        poke(0x888, 0, 1, 2, 2, 3)
        poke(0x88C, 0, 1, 2, 2, 3)
        row = r.randrange(16)
        pk[0x890] = r.choice((row, row, 14))
        poke(0xBA8, 0, 0x186, 0x4E20 + pk[0x890])
        poke(0xBAC, 0, 0x4E20, 0x4E25, 0x4E1F)
        poke(0x894, 0, 1, 2, 3)
        poke(0x898, -1, 8, 8, 3)
        poke(0x89C, 0, 1)
        poke(0x44, -1, 0, 4)
    if op == 13:
        pk[0x28] = r.randrange(64)
        pk[0x884] = r.randrange(0, 9)
    if op == 17:
        pk[0x300] = r.choice((0, 0, 0, 0x1000000))
        poke(0xBA8, 0, 0x18B)
        a[1] = int(r.random() < 0.1)
        a[2] = r.choice((0x280, 0x400, -1))
    if op == 18:
        a[1] = int(r.random() < 0.15)
    if op == 21:
        pk[0xBF4], pk[0xBF8], pk[0xBE8] = r.choice((32, 26, 0)), r.choice((240, 100, 0)), r.randrange(0, 20)
        a[0] = r.choice((0, 5, -3, 100, 400, 1000))
    if op in (22,):
        a[1] = int(r.random() < 0.1)
    if op == 32:
        a[0] = r.choice((r.randrange(0x24), r.randrange(0x24), r.randrange(0x24), r.randrange(0x24), 0x24, -1))
    if op == 33:
        a[0] = r.choice((0, 1, 2, 3, 3, 4, -1))
    if op == 24:
        pk[0x3D0] = r.randrange(8)
    rv = [r.choice((0, 0, 0, 1, 0x64, 0x64, 0x65, 0x67, 2, 77, r.randrange(500))) for _ in range(NRV)]
    if op == 31:
        rv = [int(r.random() < 0.06) for _ in range(NRV)]
    for i, v in sets:
        if i == "state":
            pk[0x40] = v
        else:
            rv[i] = v
    fv = [fb(r.choice((0.0, 192.0, 384.0, 3.0, 5.0, 5.5, r.uniform(-20, 420), r.uniform(-20, 420), float(r.randrange(400))))) for _ in range(NFV)]
    cw = [r.choice((0, 1, 1, 1)), r.choice((*CFG_IDS, *range(0x18B, 0x1D5), 0x18D, 0x1B1, 0x1B2, 0x1CF, 0x1D0, 0x1D0, 0x1D1)), 0]
    tabs = [int(r.random() < 0.12), r.choice((1, 2, 2, 3)), 0, int(r.random() < 0.05)]
    lst = [int(r.random() < 0.2), r.choice((1, 2, 2, 2, 2, 3)), r.randrange(40), int(r.random() < 0.05)]
    img = [int(r.random() < 0.97), r.choice((512, 420, 1024, 300)), r.choice((512, 420, 1024, 300))]
    t = [r.choice((0, 0, 1, 1, 2, 2, 3))] + [int(r.random() < p) for p in (0.15, 0.3, 0.85, 0.5, 0.7)]
    c = [op] + a + [len(pk)] + [x for kv in pk.items() for x in kv] + rv + fv + cw + tabs + lst + img + t
    if op == 31 and r.random() < 0.5:
        z = [r.choice((1.0, 1.0, 2.0, 3.5, r.uniform(0.5, 4))) for _ in range(2)]
        c += [1] + [fb(r.choice((0.0, r.uniform(-900, 10)))) for _ in range(2)] + [fb(x) for x in z] + \
            [fb(r.choice((0.0, r.uniform(-900, 10), -384.0))) for _ in range(2)]
    else:
        c += [0]
    c += [r.choice((-1, 0, 2, 9)), r.choice((-1, 0, 1, 7))] + [fb(r.uniform(-100, 100)) for _ in range(4)]
    return c


def gen(r, ops=None, sets=()):
    c = [s32(r.choice((0, 0, 1, -1, 3, r.getrandbits(32)))) for _ in IMG]
    c.append(0 if r.random() < 0.03 else 3)
    cfg = [r.choice((0, 0, 1, 2, 50)) for _ in range(10)]
    c += cfg
    for i in CFG_IDS:
        c += [int(r.random() < 0.93), r.randrange(2), s32(r.getrandbits(32)), r.choice((0, 50, 100))]
    c += [r.randrange(60), r.choice((15, 15, 15, 1, 7))]
    c += [r.choice((0, 1, 2, 3, 16, 17, 18, 35, 60, 200)) for _ in range(16)]
    ids = r.sample(range(1, 0x280), 6)
    for i in ids:
        rec = [r.randrange(256) for _ in range(0x60)]
        rec[0x10] = r.choice((0, 1, 5, 0xF, 0x17, 0x18, 0x19, r.randrange(1, 0x18), r.randrange(1, 0x18)))
        c += [i] + rec
    bag = [r.choice((0, *ids)) for _ in range(64)]
    c += bag + [r.choice((0, 1, 2, 9, 99)) for _ in range(6)]
    c += [r.choice((0, 1, 8, 21)), r.choice((0, 0, 0, 0, 1))]
    nj = r.choice((0, 2, 3, 20, 20))
    c.append(nj)
    jobs = bytearray(r.randrange(256) for _ in range(nj * 0x98))
    full = r.random() < 0.5
    for j in range(nj):
        jobs[j * 0x98 + 0x10] = r.choice((1, 2, 3, 0xFF, 0))
        jobs[j * 0x98 + 0x91] = r.choice((0, 1, 1, 1, 3))
    c += jobs
    mem = [r.randrange(256) for _ in range(0x4C4)]
    mem[0xBC] = r.choice((0, 1, 1, 1))
    mem[0x32] = r.choice((0, 1, 2, 4))
    mem[0xC4:0xD8] = [r.choice((20, 20, 99) if full else (0, 19, 20, 128)) for _ in range(20)]
    mem[0x34] = r.choice((0, 1, 1, r.randrange(max(nj, 1)))) % max(nj, 1)
    mem[0xD8:0xEC] = [r.choice((20, 5, 20, 1, 0, 130)) for _ in range(20)]
    if r.random() < 0.5:
        mem[0xC4:0xD8] = [r.choice((0, 1, 4, 19, 20, 255)) for _ in range(20)]
    mem[0x114] = r.choice((0, 50, 97, 98, r.randrange(98)))
    if r.random() < 0.7:
        mem[0x1F8:0x1FC] = struct.pack("<i", r.choice((10, 99, 100, 101, 200, -5)))
    mem[0x302:0x304] = struct.pack("<h", r.choice((-1, 0, 1, 5)))
    at = len(c)
    c += mem + [r.randrange(256) for _ in range(9 * 101 + 2)]
    c += [r.choice((64, 256, 200)), r.choice((64, 256, 180))]
    ne = r.choice((0, 1, 3, 8, 20, 40))
    c.append(ne)
    for _ in range(ne):
        d = [r.randrange(256) for _ in range(0x40)]
        d[0x2F] = r.choice((0, 2, 2, 2, 3, 3, 1))
        d[7] = r.choice((0, 0, 1))
        d[0x32:0x34] = struct.pack(">H", r.choice((0, 1, 5, r.randrange(1 << 16), 0x9000)))
        c += d + [int(r.random() < 0.85), r.getrandbits(16)]
    if ops is None:
        k = r.random()
        if k < 0.4:
            ops = [29] + [r.choice((31,) * 12 + (30, 28, 29)) for _ in range(r.randrange(3, 16))]
        elif k < 0.6:
            ops = [0] * r.randrange(1, 10)
        elif k < 0.8:
            ops = [r.choice((2, 2, 3, 3, 4, 4, 5, 6, 7, 8, 9, 10, 11)) for _ in range(r.randrange(2, 12))]
        else:
            ops = [r.choice((r.randrange(35), 32)) for _ in range(r.randrange(2, 12))]
    if 32 in ops:  # (job levels are 0..20: a negative one reads before the job's record)
        for i in range(at + 0xC4, at + 0xD8):
            c[i] = c[i] if c[i] < 128 else 0
    c.append(len(ops))
    for o in ops:
        c += gen_op(r, o, ne, sets)
    return c


def gen_tap(r):
    """The page with one finger's tap on a place (and beside it), then two resting fingers."""
    head = None
    for seed in range(400):  # find a head whose events hold a town
        rr = random.Random(r.getrandbits(32) + seed)
        h = gen(rr, [])
        ne_at = head_events(h)
        ne, mw, mh = h[ne_at], h[ne_at - 2], h[ne_at - 1]
        towns = []
        for i in range(ne):
            d = h[ne_at + 1 + 66 * i:ne_at + 1 + 66 * (i + 1)]
            if d[0x2F] == 2 and d[64]:
                towns.append(d[65])
        if towns:
            head = h
            break
    assert head
    ops = [gen_op(r, 29, 0)]
    for k in range(4):
        cell = r.choice(towns)
        iw, ih = 512, 420
        z = [r.choice((1.0, 2.0, 3.0)) for _ in range(2)]
        ps = [float(r.randrange(-200, 1)) for _ in range(2)]
        at = [(18 + v * (n - 36) / m) * (384 / n) * zz + q for v, n, m, zz, q in
              zip((cell & 255, cell >> 8 & 255), (iw, ih), (mw, mh), z, ps)]
        off = r.choice((0, 0, 8, 40)) if k < 3 else 0
        fv = [fb(2.0), fb(at[0] + off), fb(at[1] + 1)] + [0] * 13
        t = [0, 0, 0, 0, 1, 1]
        if k == 3:
            fv, t = [fb(100.0)] * 16, [2, 0, 0, 1, 0, 0]
        ops.append([31, 0, 0, 0, 0, 0] + [0] * NRV + fv + [0, 0, 0] + [0] * 8 + [1, iw, ih] + t +
                   [1] + [fb(x) for x in ps + z + ps] + [0, 0, 0, 0, 0, 0])
    return head[:-1] + [len(ops)] + [x for o in ops for x in o]


def head_events(h):
    """The index of the event count in a case made with no ops."""
    for at in range(len(h) - 2, 0, -1):
        if 0 <= h[at] <= 40 and at + 1 + 66 * h[at] + 1 == len(h) and h[at - 1] in (64, 256, 180) and h[at - 2] in (64, 256, 200):
            return at
    raise SystemExit("emu_page: no event block")


def directed(r):
    out = [gen(r, [op] * 4) for op in range(31) for _ in range(8)]
    out += [gen(r, [32] * 24) for _ in range(60)] + [gen(r, [33] * 8) for _ in range(4)]
    out += [gen(r, [34] * 3) for _ in range(20)]
    out += [gen(r, [0] * 6) for _ in range(80)]
    out += [gen(r, [29] + [31] * 10) for _ in range(40)]
    out += [gen(r, [17] * 6, ((1, 1), (2, 1))) for _ in range(10)]
    out += [gen(r, [17] * 6, ((0, v), (1, 0))) for v in (0, 1) for _ in range(6)]
    out += [gen(r, [1] * 3, (("state", 1), (0, 0x64), (1, v))) for v in (0, 1) for _ in range(4)]
    out += [gen_tap(r) for _ in range(30)]
    return out


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    canary = "--canary" in sys.argv
    so, binp = args[0], args[1]
    n = int(args[2]) if len(args) > 2 else 2000
    rng = random.Random(int(args[3]) if len(args) > 3 else 109)
    cases = directed(random.Random(109111)) + [gen(rng) for _ in range(n)]
    with tempfile.TemporaryDirectory() as td:
        fi, fo = os.path.join(td, "i"), os.path.join(td, "o")
        with open(fi, "wb") as f:
            f.write(struct.pack("<i", len(cases)))
            for c in cases:
                f.write(struct.pack("<%di" % (len(c) + 1), len(c), *[s32(x) for x in c]))
        p = subprocess.run([binp] + (["--canary"] if canary else []) + [fi, fo], capture_output=True, text=True)
        if p.returncode:
            print("emu_page: page_cases failed (%d): %s" % (p.returncode, p.stderr.strip()[-300:]))
            return 1
        port = open(fo, "rb").read()
    e = emu_core.Emu(so)
    uc, sy = e.uc, e.syms
    uc.mem_map(MEM, 0x100000)
    low, cov, log, st = [], set(), [], {}
    uc.hook_add(UC_HOOK_MEM_READ, lambda u, t, a, s, v, d: low.append((a, u.reg_read(UC_ARM64_REG_PC))), begin=0, end=0xFFF)
    for _, lo, hi in OPS:
        uc.hook_add(UC_HOOK_CODE, lambda u, a, s, d: cov.add(a), begin=lo, end=hi - 4)
    rv, fv, ix = [0] * NRV, [0] * NFV, [0, 0]

    def RV():
        ix[0] += 1
        return rv[(ix[0] - 1) % NRV]

    def H(name, code, nargs=0, ret=None, first=1):
        def fn(m):
            log.extend([code] + [s32(m.arg(i)) for i in range(first, first + nargs)])
            return RV() if ret else 0
        e.hook(sy[name], fn)

    def chk(ok, what=-99):
        if not ok:
            log.append(what)
    GC, SC, TP = "_ZN9GameClass", "_ZN14SoundCtrlClass", "_ZN13MtxTouchPanel"
    H(GC + "11ReserveSoftEii", 2, 2)
    H(GC + "10KeyTriggerEi", 3, 1, True)
    H(GC + "9KeyRepeatEi", 4, 1, True)
    H(SC + "9ReserveSEEi", 6, 1)
    H(GC + "15GetDialogResultEv", 8, 0, True)
    H(GC + "15SetRemainDialogEb", 9, 1)
    H(P + "11ResetWidgetEbb", 11, 2)
    H(P + "12InitMenuModeEibb", 12, 3)
    H(GC + "17SetDialogSelectSEEi", 102, 1)
    H(SC + "10ReserveBGMEib", 103, 2)
    H(GC + "7SetWipeEiii", 104, 3)
    H(SC + "12SetBGMVolumeEi", 105, 1)
    H(SC + "11SetSEVolumeEi", 106, 1)
    H(SC + "14IsReserveTrackEi", 107, 1, True)
    H(SC + "17GetReserveSoundIDEi", 108, 1, True)
    H(GC + "19IsPaymentItemEnableEi", 109, 1, True)
    H(GC + "25IsNoPaymentUseChipTuneBGMEi", 110, 1, True)
    e.hook(sy["_Z12SetFixScreenb"], lambda m: log.extend((111, m.arg(0) & 1)) or 0)
    H(GC + "15SaveSuspendDataEv", 112, 0, True)
    H(GC + "12LoadSaveInfoEv", 113)
    H(GC + "11CheckMemoryEi", 114, 1, True)
    H(GC + "9SetMemoryEii", 115, 2)
    H(P + "9AddWidgetEii", 117, 2)
    H(GC + "18GetLayoutDataParamEii", 91, 2, True)
    H(GC + "20SetMemberEquipStatusEi", 68, 1)

    def msg(p):
        return (p - MSGS) // 16 if MSGS <= p < MSGS + 0x8000 else -9

    def dialog(m):
        chk(m.arg(2) == 0)
        log.extend([66, msg(m.arg(3)), s32(m.arg(1)), s32(m.arg(4)), s32(m.arg(5)), m.arg(6) & 1])
        return 0
    e.hook(sy[GC + "11StartDialogEiPKcS1_iib"], dialog)
    e.hook(sy[GC + "16GetSystemMessageEi"], lambda m: MSGS + 16 * s32(m.arg(1)))
    e.hook(sy[P[:-len("9MenuClass")] + "10FieldClass14GetMessageDataEii"],
           lambda m: chk(m.arg(0) == F and s32(m.arg(1)) == 0) or STORY + (s32(m.arg(2)) & 0xFFFF) * 4)

    def model(m):
        who = (m.arg(1) - G - 0x1A180) / 0x4C4
        flag = e.r8(uc.reg_read(UC_ARM64_REG_SP))
        log.extend([49, int(who) if who == int(who) else -5, anm(m.arg(2)), s32(m.arg(3)), s32(m.arg(4)), m.arg(5) & 1,
                    uc.reg_read(emu_core.ARGS[6]) & 1, s32(uc.reg_read(emu_core.ARGS[7])), flag])
        return RV()
    anm = lambda p: (p - MEM - 0x60000) // 0x100  # noqa: E731
    e.hook(sy[GC + "18ReadPlayerJobModelER13MEMBER_STATUSR10MtxAnmCtrliibbib"], model)
    e.hook(sy["_ZN10MtxAnmCtrl10SetAnimeIDEi"], lambda m: log.extend((45, anm(m.arg(0)), s32(m.arg(1)))) or 0)

    def widx(p):
        return 0 if p and p == e.r64(M + 0xC28) else 1

    def update(m):
        log.extend((14, 3) if m.arg(0) == W3 else (118, widx(m.arg(0))))
        return 0
    e.hook(sy["_ZN10MenuWidget6UpdateEv"], update)

    def getitem(m):
        i = s32(m.arg(1)) - 0x1B4
        chk(m.arg(0) == W3)
        return CH + 0x100 * i if 0 <= i < len(CFG_IDS) and st["on"][i] else 0
    e.hook(sy["_ZN10MenuWidget7GetItemEi"], getitem)

    def sprintf(m):
        f = bytearray()
        while (ch := e.r8(m.arg(1) + len(f))):
            f.append(ch)
        if f.startswith(b"sys_etc_img"):
            chk(s32(m.arg(2)) == 0 and s32(m.arg(3)) == 0)
            return STORY - 64
        if st["op"] == 32:
            t = m.format_c(f.decode(), [m.arg(i) for i in range(2, 6)]).encode()
            return e.alloc(len(t) + 1, t + b"\0")
        log.extend([1000, hsh(f)] + [s32(m.arg(2 + i)) for i in range(f.count(b"%"))])
        return 0
    e.hook(sy[GC + "8_sprintfEPKcz"], sprintf)
    e.hook(sy["_ZN16PaletteCtrlClass23ReadResourceImageForICPEPKci"], lambda m: chk(m.arg(1) == STORY - 64 and m.arg(2) == 11) or
           log.append(129) or 0)
    # JNI: the help's row 14 (GetStaticMethodID 0x388, NewStringUTF 0x538, CallStaticVoidMethod)
    uc.mem_write(VT, struct.pack("<II", 0xD2800000, 0xD65F03C0))  # mov x0, #0; ret
    for i in range(0x180):
        e.w64(VT + 0x1000 + 8 * i, VT)
    e.w64(VT + 0x2000, VT + 0x1000)
    for got in (0x45C978, 0x45C980):
        e.w64(e.r64(got), VT + 0x2000)
    e.hook(sy["_ZN7_JNIEnv20CallStaticVoidMethodEP7_jclassP10_jmethodIDz"], lambda m: log.append(116) or 0)
    # The touch panel.
    e.hook(sy["_Z12GetTouchInfov"], lambda m: TOUCH)

    def fcall(code, two):
        def fn(m):
            log.extend([code, s32(m.arg(1))])
            for k in range(2 if two else 1):
                uc.reg_write(UC_ARM64_REG_S0 + k, fv[ix[1] % NFV] & 0xFFFFFFFF)
                ix[1] += 1
            return 0
        return fn
    for nm, code, two in (("11GetPositionEi", 85, 1), ("14CalcMoveLengthEi", 86, 0), ("16GetStartPositionEi", 87, 1),
                          ("17GetBeforePositionEi", 119, 1)):
        e.hook(sy[TP + nm], fcall(code, two))
    # The widgets of the world map.
    e.hook(sy["_Z10GetTexturei"], lambda m: chk(m.arg(0) == 11) or (TEX if st["img"] else 0))
    btn, wid = {}, {}

    def new(m):
        size = max(m.arg(0), 1)
        return e.alloc(size, b"\xCC" * size)
    e.hook(sy["_Znwm"], new)  # (the library has its own operator new / delete)
    e.hook(sy["_Znam"], new)

    def wctor(m):
        k = 1 if 0x411810 <= uc.reg_read(UC_ARM64_REG_LR) < 0x411C60 else 0
        wid[m.arg(0)] = k
        log.extend((122, k))
        return 0
    e.hook(sy["_ZN10MenuWidgetC1Ev"], wctor)
    dead = []
    e.hook(sy["_ZN10MenuWidgetD1Ev"], lambda m: log.extend((123, wid.get(m.arg(0), -7))) or dead.append(m.arg(0)) or 0)

    def delete(m):
        a = m.arg(0)
        if dead and dead[-1] == a:
            dead.pop()
        else:
            chk(a == st["places"])
            log.append(124)
        return 0
    e.hook(sy["_ZdlPv"], delete)

    def button(m):
        sp = uc.reg_read(UC_ARM64_REG_SP)
        a = [s32(m.arg(i)) for i in range(8)]
        btn[m.arg(0)] = a[1:4] + [msg(m.arg(4)), a[5], s32(uc.reg_read(emu_core.ARGS[6])), s32(uc.reg_read(emu_core.ARGS[7])), e.r32(sp)]
        return 0
    e.hook(sy["_ZN14JobsMenuButtonC1EiiiPKciiii"], button)
    bars = {}

    def bar(m):
        chk(m.arg(1) == st["list"])
        bars[m.arg(0)] = [s32(uc.reg_read(emu_core.ARGS[i])) for i in range(2, 8)]
        e.w64(m.arg(0), VT + 0x1000)
        return 0
    e.hook(sy["_ZN17JobsMenuScrollBarC1EP8MenuItemiiiiii"], bar)

    def additem(m):
        w, i = m.arg(0), m.arg(1)
        if i in btn:
            chk(wid[w] == 1 or e.r8(i + 0xB8) == 1)
            log.extend([121, wid[w]] + btn[i])
        elif i in bars:
            chk(e.r8(i + 0x15) == 0)
            log.extend([128] + bars[i])
        else:
            chk(i == st["list"])
            chk(struct.unpack("<4f", uc.mem_read(i + 0x28, 16)) == (388.0, 44.0, 216.0, 292.0))
            chk([e.r32(i + o) for o in (8, 0x18, 0xA8, 0xAC, 0xB4, 0xE0)] == [2, 1, 1, 2, 14, 0x12] and e.r8(i + 0xB0) == 0)
            chk(e.r32(i + 0xA4) == e.r32(i + 0xC0))
        return 0
    e.hook(sy["_ZN10MenuWidget7AddItemEP8MenuItem"], additem)
    e.hook(sy["_ZN8MenuItemC2Ev"], lambda m: 0)
    e.w64(0x45CA70, VT + 0x1000)

    def create(m):
        k = s32(m.arg(1))
        st["list"] = m.arg(0)
        items = e.alloc(max(k, 1) * 0x18, bytes(max(k, 1) * 0x18))
        e.w32(m.arg(0) + 0xC0, k)
        e.w64(m.arg(0) + 0xC8, items)
        log.extend((125, k))
        return 0
    e.hook(sy["_ZN19JobsMenuListControl6CreateEi"], create)

    def setmsg(m):
        it = m.arg(0)
        chk(e.r8(it) == 1)
        log.extend((126, (it - e.r64(st["list"] + 0xC8)) // 0x18, e.r32(it + 0x10), struct.unpack("<h", struct.pack("<H", (m.arg(1) - STORY) // 4))[0]))
        return 0
    e.hook(sy["_ZN19JobsMenuListControl16JobsMenuListItem10SetMessageEPKc"], setmsg)
    e.hook(sy["_ZN19JobsMenuListControl16SetFirstSelectIDEi"],
           lambda m: log.extend((127, s32(m.arg(1)))) or e.w32(m.arg(0) + 0xF8, s32(m.arg(1))) or 0)

    e.hook(sy["_ZN19JobsMenuListControl19SetViewEnableItemIDEi"], lambda m: log.extend((120, s32(m.arg(1)))) or 0)
    e.hook(sy["_ZN10FieldClass16CheckEventAppearEi"], lambda m: st["appear"][s32(m.arg(1))])
    e.hook(sy["_ZN10FieldClass16GetEventPositionEPc"], lambda m: st["cell"][(m.arg(1) - EVS) // 0x40])
    for i in range(0x300):
        e.w64(MSGS + 0x8000 + 8 * i, MSGS + 16 * i)
        uc.mem_write(MSGS + 16 * i, b"m%x\0" % i)
    e.w64(G + 0x4DE00, MSGS + 0x8000)
    e.w64(G + 0x213F8, LEVELS)
    for j in range(32):
        uc.mem_write(STORY - 0x400 + 8 * j, b"J%d\0" % j)
    e.w64(G + 0x7BFD8, HELPL)
    e.w64(G + 0x4DDD0, JOBS)
    e.w64(G + 0x25338, CNT)
    e.w64(G + 0x25340, BAG)
    e.w64(F + 0xF3E0, EVS + 0x4000)
    for i in range(64):
        e.w64(EVS + 0x4000 + 8 * i, EVS + 0x40 * i)
    heap0, pos, bad = e.heap, 0, 0
    for ci, c in enumerate(cases):
        e.heap = heap0
        for d in (btn, wid, bars):
            d.clear()
        dead.clear()
        log.clear()
        it = iter(c)
        I = lambda k=None: next(it) if k is None else [next(it) for _ in range(k)]  # noqa: E731,E741
        for o in IMG:
            e.w32(M + o, I())
        for i in range(24):
            e.w64(M + 0x748 + 8 * i, MEM + 0x60000 + 0x100 * (i + 1))
        e.w64(M + 0xC20, W3 if I() else 0)
        uc.mem_write(G + 0x1A138, struct.pack("<10i", *I(10)))
        st["on"] = []
        for i in range(len(CFG_IDS)):
            on, b12, w74, wa8 = I(4)
            st["on"].append(on)
            uc.mem_write(CH + 0x100 * i + 0x12, bytes([b12]))
            e.w32(CH + 0x100 * i + 0x74, w74)
            e.w32(CH + 0x100 * i + 0xA8, wa8)
        e.w32(G + 0x104, I())
        e.w32(G + 0x7BFD0, I())
        uc.mem_write(HELPL, struct.pack("<16i", *I(16)))
        uc.mem_write(G + 0x25380, bytes(0x280 * 0x60))
        ids = []
        for _ in range(6):
            ids.append(I())
            uc.mem_write(G + 0x25380 + 0x60 * ids[-1], bytes(I(0x60)))
        uc.mem_write(BAG, bytes(0x280 * 4))
        uc.mem_write(CNT, bytes(0x280 * 4))
        uc.mem_write(BAG, struct.pack("<64i", *I(64)))
        for i in ids:
            e.w32(CNT + 4 * i, I())
        e.w32(G + 0x1A17C, I())
        e.w32(G + 0x19EC4, I())
        nj = I()
        e.w32(G + 0x4DDC8, nj)
        if nj:
            uc.mem_write(JOBS, bytes(I(nj * 0x98)))
        uc.mem_write(MEMB, bytes(I(0x4C4)))
        uc.mem_write(MEMB, b"NAME\0")
        for j in range(nj):
            e.w64(JOBS + 0x98 * j, STORY - 0x400 + 8 * j)
        uc.mem_write(LEVELS, bytes(I(9 * 101 + 2)))
        e.w32(F + 0xDC18, I())
        e.w32(F + 0xDC1C, I())
        ne = I()
        e.w32(F + 0xF3D8, ne)
        st["appear"], st["cell"] = [], []
        for i in range(ne):
            uc.mem_write(EVS + 0x40 * i, bytes(I(0x40)))
            st["appear"].append(I())
            st["cell"].append(I())
        uc.mem_write(M + 0xC28, bytes(0x48))
        e.call(P + "12InitWorldMapEv", M)
        ops = []
        for _ in range(I()):
            op = st["op"] = I()
            ops.append(op)
            a = I(4)
            for _ in range(I()):
                o = I()
                e.w32(M + o, I())
            rv[:] = I(NRV)
            fv[:] = I(NFV)
            ix[:] = [0, 0]
            cw = I(3)
            for k, o in enumerate((0x40, 0x44, 0x48)):
                e.w32(W3 + o, cw[k])
            w0, w1 = e.r64(M + 0xC28), e.r64(M + 0xC30)
            tabs, lst = I(4), I(4)
            st["img"], iw, ih = I(3)
            e.w32(TEX + 0x38, iw)
            e.w32(TEX + 0x3C, ih)
            t = I(6)
            e.w32(TOUCH, t[0])
            for k, o in enumerate((4, 5, 6, 0x10, 0x14)):
                uc.mem_write(TOUCH + o, bytes([t[1 + k]]))
            if I():
                for o in (0xC58, 0xC5C, 0xC60, 0xC64, 0xC68, 0xC6C):
                    e.w32(M + o, I())
            sc = I(6)
            ls = e.r64(M + 0xC38)
            if ls:
                for o, v in zip((0xE8, 0xF8, 0xEC, 0xF0, 0x50, 0x54), sc):
                    e.w32(ls + o, v)
                rows = e.r32(ls + 0xC0)
                if rows == 0:
                    lst[0] = 0
                else:
                    lst[2] %= rows
            for w, v in ((w0, tabs), (w1, lst)):
                if w:
                    for k, o in enumerate((0x40, 0x44, 0x48)):
                        e.w32(w + o, v[k])
                    uc.mem_write(w + 0x18, bytes([v[3]]))
            st["places"] = e.r64(M + 0xC40)
            b = a[3] & 1
            item = ids[(a[0] & 0xFFFF) % 6]
            name = OPS[op][0] if OPS[op][0].startswith("_Z") else P + OPS[op][0]
            r = 0
            if op == 7:
                r = e.call(name, M, a[0], a[1], a[2], b)
            elif op == 9:
                r = e.call(name, M, a[0], a[1], b)
            elif op == 16:
                r = e.call(name, M, item)
            elif op == 17:
                r = e.call(name, M, a[2] if a[1] else item)
            elif op == 18:
                r = e.call(name, M, 0 if a[1] else G + 0x25380 + 0x60 * item)
            elif op == 19:
                r = e.call(name, M, b)
            elif op == 20:
                r = e.call(name, M, *a)
            elif op == 21:
                r = e.call(name, M, a[0])
            elif op == 22:
                r = e.call(name, M, 0 if a[1] else MEMB, a[0] & 15)
            elif op in (23, 24, 25):
                r = e.call(name, M, MEMB)
            elif op == 26:
                r = e.call(name, G, a[0] & 15)
            elif op == 32:
                if nj:
                    e.w64(G + 0x4E040, 0 if a[3] >= 0 and a[3] % 16 == 5 else MEMB)
                    e.w32(G + 0x4DF80, (a[1] & 0xFFFF) % nj)
                    r = hsh(e.cstr(e.call(name, G, a[0])).encode("latin-1"))
            elif op == 34:
                for k in range(8):
                    v = rv[k] & 31
                    uc.mem_write(HPAIR + 4 * k, struct.pack("<hh", v, v + (rv[8 + k] & 31)))
                for k in range(64):
                    e.w64(HSTR + 8 * k, HSTR + 0x400 + 2 * k)
                    uc.mem_write(HSTR + 0x400 + 2 * k, bytes([0 if abs(rv[k % 24]) % 3 == 0 else 65, 0]))
                e.w64(G + 0x4DE18, HSTR)
                e.w32(G + 0x4DE30, 8)
                e.w64(G + 0x4DE38, HPAIR)
                keep = (e.r32(G + 0x7BFD0), e.r64(G + 0x7BFD8))
                chk(e.call(name, G) == 1)

                def line(p, null=-2):
                    return null if p == 0 else (p - HSTR - 0x400) // 2 if HSTR <= p < HSTR + 0x1000 else -1 if e.r8(p) == 0 else -9
                cn, tx = e.r64(G + 0x7BFD8), e.r64(G + 0x7BFE0)
                for k in range(8):
                    q = e.r32(cn + 4 * k)
                    log.append(q)
                    log.extend(line(e.r64(e.r64(tx + 8 * k) + 8 * j)) for j in range(q))
                for k in range(10):
                    log.append(line(e.call("_ZN9GameClass20GetHelpMessageColumnEi", G, k)))
                    log.append(line(e.call("_ZN9GameClass18GetHelpMessageLineEiii", G, k, 0, 3 * k)))
                    log.append(line(e.call("_ZN9GameClass18GetHelpMessageLineEiii", G, k, 1, k)))
                e.w32(G + 0x7BFD0, keep[0])
                e.w64(G + 0x7BFD8, keep[1])
            elif op == 33:
                r = e.call(name, G, (a[1] & 0xFFFF) % 100, a[0])
            elif op == 27:  # (InitWorldMap leaks what is there: the page releases first)
                e.call(P + "15ReleaseWorldMapEv", M)
                e.call(name, M)
            elif op == 29:
                if not w0:
                    e.call(name, M)
            elif op == 30:
                if w0:
                    e.call(name, M, 1 if a[0] & 1 else 2 if a[1] else 0)
            else:
                r = e.call(name, M)
            log.extend([-1, op, (r & 1) if op in BOOL else s32(r) if op in (16, 26, 32, 33) else 0])
            log.extend(e.r32(M + o) for o in IMG)
            log.extend(struct.unpack("<10i", uc.mem_read(G + 0x1A138, 40)))
            for i in range(len(CFG_IDS)):
                log.extend((e.r8(CH + 0x100 * i + 0x12), e.r32(CH + 0x100 * i + 0x74)))
            log.extend(struct.unpack("<64i", uc.mem_read(BAG, 256)))
            log.extend(e.r32(CNT + 4 * i) for i in ids)
            log.extend(int(e.r64(M + o) != 0) for o in (0xC28, 0xC30, 0xC38, 0xC40))
            log.extend(e.r32(M + o) for o in range(0xC48, 0xC70, 4))
            ls = e.r64(M + 0xC38)
            if ls:
                k = e.r32(ls + 0xC0)
                log.extend([e.r32(ls + o) for o in (0xE8, 0xF8, 0xEC, 0xF0, 0x50, 0x54)] + [k])
                log.extend(e.r32(e.r64(ls + 0xC8) + 0x18 * i + 0x10) for i in range(k))
            pl = e.r64(M + 0xC40)
            if pl:
                for i in range(e.r32(M + 0xC4C)):
                    q = pl + 32 * i
                    log.extend([e.r8(q)] + [e.r32(q + o) for o in (4, 8, 0xC, 0x10, 0x14, 0x18, 0x1C)])
        m = struct.unpack_from("<i", port, pos)[0]
        got = list(struct.unpack_from("<%di" % m, port, pos + 4))
        pos += 4 + 4 * m
        if got != log:
            bad += 1
            if bad <= 8:
                d = next((i for i, (x, y) in enumerate(zip(log, got)) if x != y), min(len(log), len(got)))
                k = sum(1 for i in range(d) if log[i] == -1 and i + 1 < len(log) and log[i + 1] in ops)
                print("MISMATCH case %d ops %s (near op %d): at %d of %d / %d emu %s port %s" % (
                    ci, ops, k, d, len(log), len(got), log[max(0, d - 6):d + 8], got[max(0, d - 6):d + 8]))
    notfull = total = 0
    for nm, lo, hi in OPS:
        miss = [x for x in range(lo, hi, 4) if x not in cov and x not in DEAD and e.r32(x) != s32(0xD503201F)]
        total += (hi - lo) // 4 - sum(1 for x in DEAD if lo <= x < hi)
        if miss:
            notfull += 1
            print("coverage %s: not run %s" % (nm, " ".join(hex(x) for x in miss[:30])))
    if low:
        print("reads below 0x1000: %s" % [(hex(x), hex(p)) for x, p in low[:5]])
    print("emu_page: %d cases, %d mismatches, %d ranges not full, %d instructions" % (len(cases), bad, notfull, total))
    if canary:
        return 0 if bad else 1
    return 1 if bad or low or notfull else 0


if __name__ == "__main__":
    sys.exit(main())
