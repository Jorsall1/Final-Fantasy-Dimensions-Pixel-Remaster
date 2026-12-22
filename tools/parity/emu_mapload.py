#!/usr/bin/env python3
"""emu_mapload.py -- Milestone 109: game/field_mapload.cpp (FieldClass::LoadMap whole, InitEventData, ReloadEventData,
Initialize, InitMapInfo, Init3DData, InitCharaAnime, InitShadow and the Release* / FieldSceneEnd functions) and
game/field_button.cpp (AddScriptButton, RemoveScriptButton, ReleaseScriptButton: sequences on the eight slots) against
libjniproxy.so under unicorn.

Every case calls one function on random words. Compared: every outside call with its arguments in order, every log
line, every block freed, the result, every word of WORDS, and after a load the event tables (whose entries are the
common events', the cleared stacks, counts and wait words) and the chip tables. Every instruction of RANGES must run but
LoadMap's chara animator loop (fieldchr::LoadMapCharaAnime, emu_fdraw). Reads below 0x1000 fail.
Canary: mapload_cases --canary (a kept load takes the map's encounter ratio) must mismatch.

usage: emu_mapload.py <libjniproxy.so> <mapload_cases> [cases] [seed] [--canary]
"""
import os
import random
import struct
import subprocess
import sys
import tempfile

from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ
from unicorn.arm64_const import UC_ARM64_REG_LR, UC_ARM64_REG_PC, UC_ARM64_REG_SP

import emu_core

G = emu_core.GAME
MEM = 0x61000000
F, FC, BUF, LISTS = MEM, MEM + 0x20000, MEM + 0x21000, MEM + 0x30000
TAG = 0x70000000  # block entries: never dereferenced
Q, A = "_ZN10FieldClass", "_ZN3App"
KINDS = [("LoadMapEiiiiib", 0x3B1BD4, 0x3B2408), ("InitEventDataEib", 0x3BBC84, 0x3BBD38),
         ("ReloadEventDataEPc", 0x3BC144, 0x3BC1D0), ("InitializeEv", 0x3AEAE4, 0x3AEE74),
         ("InitMapInfoEv", 0x3AF3E8, 0x3AF458), ("Init3DDataEv", 0x3AF458, 0x3AF514),
         ("InitCharaAnimeEv", 0x3AF514, 0x3AF570), ("InitShadowEv", 0x3AEF54, 0x3AEFBC),
         ("ReleaseProcessEv", 0x3B0608, 0x3B0708), ("ReleaseMapEv", 0x3B08D0, 0x3B0A24),
         ("ReleaseEventEv", 0x3D1640, 0x3D1768), ("ReleaseCommonEventEv", 0x3B0824, 0x3B08D0),
         ("ReleaseOfInitEv", 0x3B0AF0, 0x3B0BAC), ("FieldSceneEndEv", 0x3AFBC8, 0x3AFC68),
         ("ReleaseOfEndEv", 0x3AFC68, 0x3AFD10)]
BTN = [("15AddScriptButtonEiPKciiiibb", 0x3D5C54, 0x3D5FA8), ("18RemoveScriptButtonEi", 0x3D5FA8, 0x3D6138),
       ("19ReleaseScriptButtonEv", 0x3D635C, 0x3D63E0)]
DEAD = set(range(0x3D5F94, 0x3D5FA8, 4))  # AddScriptButton's exception landing pad
LOOP = (0x3B2270, 0x3B2328)  # LoadMapCharaAnime's body (verified by emu_fdraw; no chara here has an event)
# (offset, words) in mapload_cases.cpp's order; a negative count: that many bytes
WORDS = [(0x5B0, -1), (0x5B1, -1), (0x5B2, -1), (0x5B4, 1), (0xAC0, 1), (0xAD0, 10), (0xDAB0, 16), (0xDC10, 7), (0xDC38, 1),
         (0xDC48, 4), (0xDC58, 1), (0xDC5C, 1), (0x9D78, 1), (0xFBD0, 1), (0xFC23, -1), (0xE464, 1), (0xE468, 1), (0xE46C, 1),
         (0xF2CC, 65), (0x340, 12), (0xF8AC, 95), (0xC, 2), (0xC18, 8), (0xC40, -1), (0xC44, 9), (0xFBB0, 4), (0xFAA0, 59),
         (0xFB8C, 6), (0xF3D8, 1), (0xF3F8, 1), (G - F + 0x19FE0, 1), (G - F + 0x19FE4, 1), (G - F + 0x19FE8, 1)]
NW = sum(abs(n) for _, n in WORDS)
AT = {}
_i = 0
for _o, _n in WORDS:
    for _k in range(abs(_n)):
        AT[_o + (4 * _k if _n > 0 else _k)] = _i
        _i += 1
# Block enum of field_mapload.h: (list pointer offset or 0, owner) -- the pointers' places
(B_CELL, B_LAYERS, B_CHIP, B_CHIPS, B_HEADER, B_LINE, B_LINES, B_NAME, B_STACK, B_STACKS, B_COUNTS, B_WAITS, B_EVLINE, B_EVLINES,
 B_EVCOUNTS, B_EVHEADS, B_CLINE, B_CHEAD, B_CCOUNTS, B_CLINES, B_CHEADS, B_PRIMS, B_MENU, B_BUTTONS, B_LIST, NB) = range(26)
SINGLE = {B_LAYERS: 0xDC40, B_CHIPS: 0xDAF0, B_HEADER: 0xAC8, B_LINES: 0x370, B_NAME: 0x378, B_STACKS: 0xF418, B_COUNTS: 0xF420,
          B_WAITS: 0xF3D0, B_EVLINES: 0xF3F0, B_EVCOUNTS: 0xF3E8, B_EVHEADS: 0xF3E0, B_CCOUNTS: 0xF400, B_CLINES: 0xF410,
          B_CHEADS: 0xF408, B_PRIMS: 0xDBB0, B_MENU: 0xFBD8, B_BUTTONS: 0xFC00, B_LIST: 0xFC08}
ENTRY = {B_CELL: B_LAYERS, B_CHIP: B_CHIPS, B_LINE: B_LINES, B_STACK: B_STACKS, B_EVLINE: B_EVLINES, B_CLINE: B_CLINES,
         B_CHEAD: B_CHEADS}


def s32(v):
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v >= 1 << 31 else v


def hsh(s):
    h = 5381
    for c in s:
        h = (h * 33 + c) & 0xFFFFFFFF
    return s32(h)


def gen(r, kind=None):
    kind = kind if kind is not None else r.choice((0,) * 10 + tuple(range(1, 15)))
    w = [r.choice((0, 1, -1, 5, r.randrange(-300, 300), s32(r.getrandbits(32)))) for _ in range(NW)]

    def put(o, v):
        w[AT[o]] = v
    for o, n in WORDS:
        if n < 0:
            put(o, r.choice((0, 1, r.randrange(256))))
    ev, ce, lay, lines = r.choice((0, 1, 2, r.randrange(9))), r.choice((0, 1, r.randrange(7))), r.randrange(5), r.randrange(6)
    put(0xF3D8, ev)
    put(0xF3F8, ce)
    put(0xDC38, lay)
    put(0x36C, lines)
    for o in (0xDAB0, 0xDAC0):
        put(o, r.choice((-1, -1, 0, 3, 100)))
    sc = r.randrange(16)
    put(0xE464, r.choice((sc, r.randrange(16))))
    put(G - F + 0x19FE8, sc)
    fc = [r.randrange(256) for _ in range(0x200)]
    mp = r.randrange(0, 1200)
    lo, hi = r.choice(((0, 1199), (mp, mp), (mp - 1, mp + 1), (mp + 1, 1300), (0, mp - 1))) if r.random() < 0.3 else (0, 1199)
    fc[0x89:0x8D] = struct.pack(">hh", lo, hi)
    blocks = [[] for _ in range(NB)]
    some = lambda n, p=0.8: [int(r.random() < p) for _ in range(n)]  # noqa: E731
    for b in SINGLE:
        blocks[b] = some(1, 0.85)
    chips = sum(w[AT[o]] != -1 for o in (0xDAB0, 0xDAC0))
    if chips:
        blocks[B_CHIPS] = [1]
    for b, n in ((B_CELL, 3 * lay), (B_CHIP, chips), (B_LINE, lines), (B_STACK, ev + ce), (B_EVLINE, ev), (B_CLINE, ce), (B_CHEAD, ce)):
        blocks[b] = some(n)
        if n:
            blocks[ENTRY[b]] = [1]
    if kind == 0:  # (the tables it reads)
        blocks[B_CLINES] = blocks[B_CHEADS] = blocks[B_CCOUNTS] = [1]
        blocks[B_CLINE] = blocks[B_CHEAD] = [1] * ce
    ids = [r.randrange(-1, 90) for _ in range(64)]
    if kind == 0:
        ids = [-1] * 64
    c = [kind] + w + fc
    for b in blocks:
        c += [len(b)] + b
    c += ids + [r.randrange(-1, 500) for _ in range(128)] + [s32(r.getrandbits(32)) for _ in range(64)]
    c += [r.choice((0, 0, -1, 1, 40)) for _ in range(16)]
    d = [r.randrange(256) for _ in range(0x40)]
    d[7] = r.choice((0, 0, 0, 1, 2))
    d[0:2] = struct.pack(">h", r.choice(ids) if r.random() < 0.7 else 7000)
    c += d
    c += [r.choice((0, 1, 900, r.randrange(3000))), r.choice((0, 1, 2, r.randrange(12))), int(r.random() > 0.05), r.randrange(16),
          r.randrange(8), r.randrange(64)]
    c += [mp, r.choice((-1, -1, 0, 1, 3)), r.randrange(200), r.randrange(200), r.randrange(8), r.randrange(2)]
    return c


def gen_buttons(r):
    full = r.random() < 0.35
    c = [15]
    for _ in range(8):
        on = int(full or r.random() < 0.4)
        c += [on, r.choice((-1, r.randrange(4), 7)) if not full else r.randrange(12), r.randrange(2), r.randrange(2), int(r.random() < 0.9)]
    n = r.randrange(1, 9)
    ops = [r.choice((0, 0, 0, 1, 1, 2)) for _ in range(n)]
    if 1 in ops:  # (RemoveScriptButton reads the button's widget: AddItem gave every button one)
        c[5:41:5] = [1] * 8
    c.append(n)
    for o in ops:
        w = r.randrange(20, 200)
        c += [o, r.choice((r.randrange(4), 7, r.randrange(12))), r.randrange(100), r.randrange(640), r.randrange(384), w,
              r.randrange(60), r.randrange(2), r.randrange(2), r.randrange(-1, 8), r.choice((w - 17, w - 16, w - 15, 0, 300))]
    return c


def directed(r):
    return [gen_buttons(r) for _ in range(300)] + [gen(r, k) for k in range(15) for _ in range(60 if k in (0, 1, 2, 8, 9, 10, 11) else 12)]


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    canary = "--canary" in sys.argv
    so, binp = args[0], args[1]
    n = int(args[2]) if len(args) > 2 else 2000
    rng = random.Random(int(args[3]) if len(args) > 3 else 109)
    cases = directed(random.Random(109110)) + [gen(rng) if i % 4 else gen_buttons(rng) for i in range(n)]
    with tempfile.TemporaryDirectory() as td:
        fi, fo = os.path.join(td, "i"), os.path.join(td, "o")
        with open(fi, "wb") as f:
            f.write(struct.pack("<i", len(cases)))
            for c in cases:
                f.write(struct.pack("<%di" % (len(c) + 1), len(c), *[s32(x) for x in c]))
        p = subprocess.run([binp] + (["--canary"] if canary else []) + [fi, fo], capture_output=True, text=True)
        if p.returncode:
            print("emu_mapload: mapload_cases failed (%d): %s" % (p.returncode, p.stderr.strip()[-300:]))
            return 1
        port = open(fo, "rb").read()
    e = emu_core.Emu(so)
    uc, sy = e.uc, e.syms
    uc.mem_map(MEM, 0x100000)
    low, cov, log, st = [], set(), [], {"fn": 0}
    uc.hook_add(UC_HOOK_MEM_READ, lambda u, t, a, s, v, d: low.append((a, u.reg_read(UC_ARM64_REG_PC))), begin=0, end=0xFFF)
    for _, lo, hi in KINDS + BTN:
        uc.hook_add(UC_HOOK_CODE, lambda u, a, s, d: cov.add(a), begin=lo, end=hi - 4)
    uc.hook_add(UC_HOOK_CODE, lambda u, a, s, d: log.append(15) if st["kind"] == 0 else None, begin=0x3B2244, end=0x3B2244)

    def H(name, code, nargs=0, ret=0, pre=None):
        """The call's log entry (only from inside: the case's own call runs)."""
        def fn(m):
            if uc.reg_read(UC_ARM64_REG_LR) == emu_core.RET and (sy[name] == st["fn"] or st["kind"] == 15):
                return None
            if pre:
                pre(m)
            log.extend([code] + [s32(m.arg(i)) for i in range(1, 1 + nargs)])
            return ret(m) if callable(ret) else ret
        e.hook_opt(sy[name], fn)

    def chk(ok):
        if not ok:
            log.append(-99)
    H("_ZN9GameClass24ReadBuffPackAndHeaderMapEi", 1, 1, lambda m: BUF if st["found"] else 0)
    H("_ZN9GameClass17LoadStoryGameDataEv", 2, 0, lambda m: e.w32(G + 0x19FE8, st["story"]) or 1)
    H("_ZN9GameClass10SetRomReadEPci", 3, pre=lambda m: chk(m.arg(1) == BUF and s32(m.arg(2)) == 0))
    e.hook(sy["_ZN9GameClass13RomReadIntBigEv"], lambda m: st["size"])
    H(Q + "11LoadMapInfoEPci", 4, pre=lambda m: chk(m.arg(1) == BUF + 4 and s32(m.arg(2)) == 0))
    H(Q + "9InitCharaEv", 6)
    H(Q + "10InitPlayerEiiii", 7, 4)
    H(Q + "10InitScrollEv", 9)

    def chip(m):
        chk(m.arg(1) == BUF + 0x5000)
        log.extend([10, s32(m.arg(2)), s32(m.arg(3))])
        return 0
    e.hook(sy[Q + "17LoadChipAttributeEPcii"], chip)
    e.hook(sy["_ZN9GameClass16CreateDataBufferEPKc"], lambda m: chk(m.cstr(m.arg(1)) == "capk.dat") or BUF + 0x5000)

    def evdata(m):
        p = [e.r64(F + o) for o in (0xF3E0, 0xF3F0, 0xF3E8)]
        chk(m.arg(1) == BUF and [m.arg(3), m.arg(4), m.arg(5)] == p)
        log.extend([11, s32(m.arg(2)), s32(uc.reg_read(emu_core.ARGS[6]))])
        return 0
    e.hook(sy[Q + "13LoadEventDataEPciPS0_PS1_Pii"], evdata)
    H(Q + "13InitEventDataEib", 12, 2)
    H("_ZN9GameClass19GetControlMemberPosEv", 13, 0, lambda m: st["member"])
    H(Q + "16SetControlMemberEi", 14, 1)
    H(Q + "16SetPaletteChangeEiiiiiib", 16, 7)
    H(Q + "13InitEventInfoEv", 17)
    H(Q + "22InitEventObserveTargetEv", 18)

    def image(m):
        p = m.arg(1)
        log.extend([19, (p - F - 0xC68) // 0xC8 if p else -1, s32(m.arg(2)), m.arg(3) & 0xFF])
        return 0
    e.hook(sy[Q + "14LoadCharaImageEPiii"], image)
    e.hook(sy[Q + "20InitEventDataOfCharaEPc"], lambda m: chk(m.arg(1) == BUF + 0x6000) or log.extend([20, 0]) or 0)
    e.hook(sy["_ZN16PaletteCtrlClass12DisposeImageEi"], lambda m: chk(m.arg(0) == G + 0x180) or log.extend([22, s32(m.arg(1))]) or 0)
    for nm, code in (("19ReleaseScriptButtonEv", 26), ("10ReleaseMapEv", 27), ("12ReleaseEventEv", 28), ("10ReleaseFarEv", 30),
                     ("19ReleaseBGLayerAnimeEv", 31), ("19ReleaseScreenFilterEv", 32), ("15ReleaseSentenceEv", 34),
                     ("14ReleaseProcessEv", 41), ("12ReleaseOfEndEv", 42), ("13ReleaseEffectEv", 43), ("17FieldImageDisposeEv", 44),
                     ("9InitFlagsEv", 60), ("13InitVariablesEv", 61), ("15InitEffectInfosEv", 62), ("13InitTimerInfoEv", 63),
                     ("12InitFadeInfoEv", 64), ("13InitShakeInfoEv", 65), ("16InitResourceInfoEv", 69), ("12LoadResourceEv", 70),
                     ("9InitEventEv", 71), ("15LoadCommonEventEv", 72), ("11InitMiniMapEv", 74), ("7InitFarEv", 75),
                     ("16InitBGLayerAnimeEv", 76), ("14InitScrollInfoEv", 77), ("16InitScreenFilterEv", 78), ("14InitSelectInfoEv", 79),
                     ("12InitSentenceEv", 80), ("16InitSentenceInfoEv", 81), ("16InitScriptButtonEv", 82)):
        H(Q + nm, code)
    H(A + "17releaseMemoryListEi", 35, 1)
    H(A + "17setMemoryListTypeEi", 66, 1)
    H(A + "19resetMemoryListTypeEv", 67)
    e.hook(sy["_ZN10MtxAnmCtrl7ReleaseEv"], lambda m: log.extend([29, (m.arg(0) - F - 0x3E68) // 0xF0]) or 0)
    e.hook(sy["_ZN10MtxAnmCtrl10InitializeEv"], lambda m: log.extend([68, (m.arg(0) - F - 0x9D80) // 0xF0]) or 0)
    e.hook(sy["_ZN9GameClass8GetColorEiiii"], lambda m: log.extend([73] + [s32(m.arg(i)) for i in range(1, 5)]) or 0x1234567)
    tags = {}

    def free(m):
        p = m.arg(0)
        if p != BUF + 0x5000:  # (capk.dat)
            log.extend([33] + list(tags.get(p, (-1, p))))
        return 0
    e.hook(sy["_Z5_FREEPv"], free)
    e.hook(sy["_ZN12MtxPrimitive7ReleaseEv"], lambda m: log.extend([45, (m.arg(0) - st["lists"][B_PRIMS]) // 0x60]) or 0)
    which = lambda p: tags.get(p, (-1,))[0]  # noqa: E731
    e.hook(sy["_ZN10MenuWidget5ClearEv"], lambda m: log.extend([46, which(m.arg(0))]) or 0)
    e.hook(sy["_ZN10MenuWidget8FinalizeEv"], lambda m: log.extend([47, which(m.arg(0))]) or 0)
    dele = []
    e.hook(sy["_ZN10MenuWidgetD1Ev"], lambda m: dele.append(m.arg(0)) or 0)
    e.hook(sy["_ZdlPv"], lambda m: chk(dele and dele.pop() == m.arg(0)) or 0)
    e.hook(sy["_ZN19JobsMenuListControl7ReleaseEv"], lambda m: log.append(48) or 0)
    arr = {}

    def malloc(n):
        p = e.alloc(max(n, 1), b"\xCC" * max(n, 1))
        arr[p] = n
        return p
    e.hook(sy["_Z7_MALLOCi"], lambda m: malloc(s32(m.arg(0))))

    def array2d(m):
        el, rows, cols = (s32(m.arg(i)) for i in range(3))
        t = malloc(8 * rows)
        body = malloc(el * rows * cols)
        uc.mem_write(t, b"".join(struct.pack("<Q", body + el * cols * i) for i in range(rows)))
        arr[t] = (el, rows, cols)
        return t
    e.hook(sy["_Z13createArray2Diii"], array2d)

    def sprintf(m):
        f = bytearray()
        while (ch := e.r8(m.arg(1) + len(f))):
            f.append(ch)
        k = f.count(b"%")
        v = [s32(m.arg(2 + i)) for i in range(k)]
        if b"%s" in f:
            v = [{0x704B6: 1, 0x70352: 0}.get(m.arg(2), -5)]
        log.extend([1000, hsh(f)] + v)
        return 0
    e.hook(sy["_ZN9GameClass8_sprintfEPKcz"], sprintf)
    e.w64(G + 0x44C90, FC)
    e.w64(G + 0x4DE88, FC)
    e.w64(G + 0x4DE98, FC + 0x300)
    heap0, pos, bad = e.heap, 0, 0

    def words(put=None):
        out, i = [], 0
        for o, k in WORDS:
            for j in range(abs(k)):
                a = F + o + (4 * j if k > 0 else j)
                if put is None:
                    out.append(e.r32(a) if k > 0 else e.r8(a))
                elif k > 0:
                    e.w32(a, put[i])
                else:
                    uc.mem_write(a, bytes([put[i] & 0xFF]))
                i += 1
        return out
    WID, BTNS = LISTS + 0x40000, LISTS + 0x41000  # the system menu's widget, the buttons the case starts with
    where = {}

    def slot_of(p):
        return next((i for i in range(8) if e.r64(F + 0xFC30 + 8 * i) == p), -9)

    def btn_ctor(m):
        chk(s32(m.arg(1)) == 3 and s32(m.arg(3)) == -1)
        p = m.arg(0)
        log.extend((201, s32(m.arg(2))))
        r = [s32(uc.reg_read(emu_core.ARGS[k])) for k in (5, 6, 7)] + [e.r32(uc.reg_read(UC_ARM64_REG_SP))]
        uc.mem_write(p, bytes(0xC0))
        uc.mem_write(p + 0x28, struct.pack("<4f", *r))
        uc.mem_write(p + 0xC, b"\1\1")
        where[p] = (m.arg(4) - TAG) // 16
        return 0
    e.hook(sy["_ZN14JobsMenuButtonC1EiiiPKciiii"], btn_ctor)
    e.hook(sy["_ZN8MenuItem7SetTextEPKc"], lambda m: where.__setitem__(m.arg(0), (m.arg(1) - TAG) // 16) or 0)
    e.hook(sy["_ZN13MtxGraphics3D14GetStringWidthEPKc"], lambda m: log.extend((200, (m.arg(1) - TAG) // 16)) or st["width"])
    e.hook(sy["_ZN10MenuWidget7AddItemEP8MenuItem"], lambda m: chk(m.arg(0) == WID) or log.extend((202, slot_of(m.arg(1)))) or
           e.w64(m.arg(1) + 0x20, WID) or 0)
    e.hook(sy["_ZN10MenuWidget10RemoveItemEP8MenuItem"], lambda m: chk(m.arg(0) == WID) or log.extend((203, slot_of(m.arg(1)))) or 0)
    e.hook(sy["_ZN10MenuWidget16ResetSelectStateEv"], lambda m: chk(m.arg(0) == WID) or log.append(204) or 0)

    def run_buttons(I):
        where.clear()
        e.w64(F + 0xFBD8, WID)
        for i in range(8):
            on, bid, push, sync, owned = I(5)
            p = BTNS + 0x100 * i
            uc.mem_write(p, bytes(0x100))
            e.w64(p + 0x20, WID if owned else 0)
            e.w64(F + 0xFC30 + 8 * i, p if on else 0)
            e.w32(F + 0xFC70 + 4 * i, bid)
            uc.mem_write(F + 0xFC90 + i, bytes([push]))
            uc.mem_write(F + 0xFC98 + i, bytes([sync]))
        for _ in range(I()):
            op = I()
            a = I(9)
            st["width"] = I()
            act = e.r64(F + 0xFC30 + 8 * a[8]) if a[8] >= 0 else 0
            e.w64(WID, act or 1)
            if op == 0:
                e.w32(emu_core.STACK - 0x1000, a[7])
                e.call(Q + BTN[0][0], F, a[0], TAG + 16 * a[1], a[2], a[3], a[4], a[5], a[6])
            elif op == 1:
                e.call(Q + BTN[1][0], F, a[0])
            else:
                e.call(Q + BTN[2][0], F)
            for i in range(8):
                p = e.r64(F + 0xFC30 + 8 * i)
                log.extend((int(p != 0), e.r32(F + 0xFC70 + 4 * i), e.r8(F + 0xFC90 + i), e.r8(F + 0xFC98 + i)))
                if p and e.r32(p + 0xB0):
                    log.extend([e.r8(p + 0xC), e.r8(p + 0xD)] + [int(v) for v in struct.unpack("<4f", uc.mem_read(p + 0x28, 16))])
                    log.extend((e.r32(p + 0x70), e.r32(p + 0xB0), where[p]))
    for ci, c in enumerate(cases):
        e.heap = heap0
        log.clear()
        tags.clear()
        arr.clear()
        dele.clear()
        it = iter(c)
        I = lambda k=None: next(it) if k is None else [next(it) for _ in range(k)]  # noqa: E731,E741
        kind = st["kind"] = I()
        if kind == 15:
            run_buttons(I)
            m = struct.unpack_from("<i", port, pos)[0]
            got = list(struct.unpack_from("<%di" % m, port, pos + 4))
            pos += 4 + 4 * m
            if got != log:
                bad += 1
                d = next((i for i, (x, y) in enumerate(zip(log, got)) if x != y), min(len(log), len(got)))
                if bad <= 8:
                    print("MISMATCH case %d buttons: at %d of %d / %d emu %s port %s" % (
                        ci, d, len(log), len(got), log[max(0, d - 4):d + 8], got[max(0, d - 4):d + 8]))
            continue
        words(I(NW))
        uc.mem_write(FC, bytes(I(0x200)))
        e.w64(F + 0xFBC0, FC)
        lists = st["lists"] = {b: LISTS + 0x1000 * i for i, b in enumerate(SINGLE)}
        blocks = [I(I()) for _ in range(NB)]
        for b, o in SINGLE.items():
            e.w64(F + o, lists[b] if blocks[b][0] else 0)
            tags[lists[b]] = (b, 0)
        place = {}
        for b, own in ENTRY.items():
            for i, on in enumerate(blocks[b]):
                a = lists[own] + (0x28 * (i // 3) + 0x10 + 8 * (i % 3) if b == B_CELL else 8 * i)
                place[(b, i)] = a
                t = TAG + (b << 16) + (i << 4)
                tags[t] = (b, i)
                e.w64(a, t if on else 0)
        uc.mem_write(lists[B_CCOUNTS], struct.pack("<16i", *[300 + i for i in range(16)]))
        ids, img, c4, c48, res = I(64), I(64), I(64), I(64), I(16)
        for k in range(64):
            e.w32(F + 0xC68 + 0xC8 * k, ids[k])
            e.w32(F + 0xC6C + 0xC8 * k, c4[k])
            e.w32(F + 0xCB0 + 0xC8 * k, c48[k])
            e.w32(F + 0x9A78 + 12 * k, img[k])
        for k in range(16):
            e.w32(F + 0xB24 + 16 * k, res[k])
        data = bytes(I(0x40))
        uc.mem_write(BUF + 0x6000, data)
        st["size"], count, st["found"], st["story"], st["member"], anim = I(6)
        uc.mem_write(BUF + 4 + st["size"], bytes([count]))
        e.w64(F + 0x9A68, F + 0x1F000)
        e.w32(F + 0x1F050, anim)
        a = I(6)
        if kind in (1, 2):  # (GetEventData(0) reads [F+0xf3e0][0])
            e.w64(F + 0xF3E0, lists[B_EVHEADS])
            e.w64(lists[B_EVHEADS], BUF + 0x6000)
        fn = st["fn"] = KINDS[kind][1]
        if kind == 0:
            log.append(e.call(fn, F, *a) & 1)
        elif kind == 1:
            e.call(fn, F, 0, a[5])
        elif kind == 2:
            e.call(fn, F, BUF + 0x6000)
        else:
            e.call(fn, F)
        ok = kind == 0 and log[-1] == 1
        log.extend(words())
        for o in (0x9A78, 0xC6C, 0xCB0):
            log.extend(e.r32(F + o + (12 if o == 0x9A78 else 0xC8) * k) for k in range(64))
        log.extend(e.r32(F + 0xB24 + 16 * k) for k in range(16))
        if kind == 3:
            chk(e.r64(F + 0xFBC0) == FC and e.r64(F + 0xFBC8) == FC + 0x300)
        if kind != 0:
            for b in range(NB):
                if b in SINGLE:
                    one = int(e.r64(F + SINGLE[b]) != 0)
                    if kind in (1, 2) and b == B_EVHEADS:
                        one = blocks[b][0]
                    # (a reset drops the port's entry; here the pointer is 0)
                    reset = {3: (B_HEADER, B_CHIPS, B_LAYERS, B_LINES, B_NAME), 4: (B_HEADER, B_CHIPS, B_LAYERS),
                             13: (B_MENU, B_BUTTONS, B_LIST)}.get(kind, ())
                    if b in reset and (kind != 13 or blocks[b][0]):
                        chk(one == 0)
                    else:
                        log.append(one)
                else:
                    log.extend(int(e.r64(place[(b, i)]) != 0) for i in range(len(blocks[b])))
        elif ok:
            t = e.r64(F + 0xDAF0)
            nt = arr[t] // 8
            for i in range(nt):
                row = e.r64(t + 8 * i)
                chk(arr[row] == (4, 0x100, 11) and not any(uc.mem_read(e.r64(row), 44 * 256)))
            ce = e.r32(F + 0xF3F8)
            heads, lns, cnts, waits, stacks, cn = (e.r64(F + o) for o in (0xF3E0, 0xF3F0, 0xF3E8, 0xF3D0, 0xF418, 0xF420))
            total = count + ce
            chk(arr[heads] == (1, total, 0x40) and arr[waits] == (4, total, 3))
            log.extend([nt, total])
            for i in range(total):
                h, l, k = e.r64(heads + 8 * i), e.r64(lns + 8 * i), e.r32(cnts + 4 * i)
                j = i - count
                if j >= 0 and tags.get(h) == (B_CHEAD, j) and tags.get(l) == (B_CLINE, j) and k == 300 + j:
                    com = j
                else:
                    com = -1 if not any(uc.mem_read(h, 0x40)) and l == 0 and k == 0 else -7
                s = e.r64(stacks + 8 * i)
                chk(arr[s] == (4, 10, 7))
                log.extend([com] + list(struct.unpack("<3i", uc.mem_read(e.r64(waits + 8 * i), 12))) + [e.r32(cn + 4 * i)])
                log.extend(struct.unpack("<70i", uc.mem_read(e.r64(s), 280)))
        m = struct.unpack_from("<i", port, pos)[0]
        got = list(struct.unpack_from("<%di" % m, port, pos + 4))
        pos += 4 + 4 * m
        if got != log:
            bad += 1
            if bad <= 8:
                d = next((i for i, (x, y) in enumerate(zip(log, got)) if x != y), min(len(log), len(got)))
                print("MISMATCH case %d %s args %s: at %d of %d / %d emu %s port %s" % (
                    ci, KINDS[kind][0], a, d, len(log), len(got), log[max(0, d - 4):d + 8], got[max(0, d - 4):d + 8]))
    notfull = total = 0
    for nm, lo, hi in KINDS + BTN:
        miss = [x for x in range(lo, hi, 4) if x not in cov and x not in DEAD and not (kindloop(x))]
        total += (hi - lo) // 4 - sum(1 for x in DEAD if lo <= x < hi)
        if miss:
            notfull += 1
            print("coverage %s: not run %s" % (nm, " ".join(hex(x) for x in miss[:30])))
    total -= (LOOP[1] - LOOP[0]) // 4
    if low:
        print("reads below 0x1000: %s" % [(hex(x), hex(p)) for x, p in low[:5]])
    print("emu_mapload: %d cases, %d mismatches, %d ranges not full, %d instructions" % (len(cases), bad, notfull, total))
    if canary:
        return 0 if bad else 1
    return 1 if bad or low or notfull else 0


def kindloop(x):
    return LOOP[0] <= x < LOOP[1]


if __name__ == "__main__":
    sys.exit(main())
