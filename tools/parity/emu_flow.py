#!/usr/bin/env python3
"""emu_flow.py -- MenuClass's formation page, name input, end and small helpers (game/menu_flow.cpp, Milestone 112) against
libjniproxy.so under unicorn.

Each case is a MenuClass image (its pointer slots hold small ids, as the port's), the party, the members' rows, the two widget
items with their entries, the keys, a pick or a drag and the text field; one function runs. Compared: the result, every outside
call with its arguments in order, the party, the rows, the names, the widget's bytes and the whole image. Every instruction of
RANGES must run. Reads below 0x1000 fail.
Canary: flow_cases --canary (a swap leaves the rows with the places) must mismatch.

usage: emu_flow.py <libjniproxy.so> <flow_cases> [cases] [seed] [--canary]
"""
import os
import random
import struct
import subprocess
import sys
import tempfile

from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ
from unicorn.arm64_const import (UC_ARM64_REG_PC, UC_ARM64_REG_S0, UC_ARM64_REG_S1, UC_ARM64_REG_SP, UC_ARM64_REG_X6,
                                 UC_ARM64_REG_X7)

import emu_core

G = emu_core.GAME
M = G + 0x34460
ROSTER, MSIZE = G + 0x1A180, 0x4C4
P, GC = "_ZN9MenuClass", "_ZN9GameClass"
MS = "P13MEMBER_STATUS"
# (symbol, start, end, weight)
OPS = [("13FormationFuncEv", 0x400C74, 0x4013D0, 30), ("13NameInputFuncEv", 0x401C50, 0x401DEC, 10), ("7MenuEndEv", 0x3F79F8, 0x3F7B80, 3),
       ("27InitMenuItemCtrlSelectParamEi", 0x3F8B5C, 0x3F8D10, 4), ("17ReadMenuImage_AllEPiib", 0x3F8F74, 0x3F907C, 3),
       ("13ReadMenuImageEiibibb", 0x3F92F8, 0x3F93F8, 3), ("14ReadMenuImage2E" + MS + "iib", 0x3FA200, 0x3FA280, 1),
       ("18ReadPartyEditImageEv", 0x411568, 0x411624, 1), ("16ReleaseMenuImageEi", 0x3F7C00, 0x3F7C60, 1),
       ("18set_windowListDataEPii", 0x3F8AC0, 0x3F8B5C, 1), ("17set_jobStatusListE" + MS + "i", 0x4028B4, 0x40290C, 1),
       ("16set_equipAbilityE" + MS, 0x403018, 0x403024, 1), ("8IsSelectEib", 0x4026C4, 0x402750, 3), ("8ScrollToEi", 0x4037E8, 0x403818, 2),
       ("12InitHelpInfoEv", 0x4053AC, 0x4053CC, 1), ("14GetFreeSlotTopE" + MS, 0x3F952C, 0x3F9548, 1), ("10SetProcessEib", 0x3F95FC, 0x3F9610, 1),
       ("10ChangeModeEi", 0x3F7C60, 0x3F7C68, 1), ("21SetNameInputSelectStrEi", 0x3FA280, 0x3FA288, 1),
       ("17Set_MenuAnimationEii", 0x4110E4, 0x4110F4, 1), ("13GetFusionInfoEii", 0x410FFC, 0x411064, 1),
       ("18Draw_MenuAnimationEiiii", 0x409C00, 0x409C30, 1), ("15GetMenuItemCtrlEi", 0x3F7C68, 0x3F7C84, 1),
       ("18UpdateMenuItemCtrlEi", 0x3F8D10, 0x3F8D2C, 1)]
NCALLS = 400
# The port's call numbers (menu_class.h Fn).
F = dict(soft=2, key=3, rep=4, se=6, reset=11, update=14, save=76, fin=36, dtor=37, dele=38, arel=44, setanm=45, item=46, model=49, dispose=61,
         layout=91, active=130, sync=131, relmem=132, move=133, swap=134, tstart=135, tupd=136, tend=137, tfree=138, saveword=139)
SENT = 0x66000000  # object n: SENT + n * 0x1000


def s32(v):
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v >> 31 else v


def fb(x):
    return struct.unpack("<i", struct.pack("<f", x))[0]


def shash(b):
    v = 0x811C9DC5
    for ch in b:
        v = ((v ^ ch) * 0x01000193) & 0xFFFFFFFF
    return v & 0x7FFFFFFF


def gen(r, op, i):
    img = bytearray(r.getrandbits(8) for _ in range(0xC70))
    w = lambda o, v: struct.pack_into("<i", img, o, v)  # noqa: E731
    q = lambda o, v: struct.pack_into("<q", img, o, v)  # noqa: E731
    for k in range(24):
        q(0x748 + 8 * k, r.choice((0, k + 1, k + 1, k + 1)) if op in (2, 8) else k + 1)
        w(0x808 + 4 * k, r.randrange(-1, 50))
        w(0x54 + 4 * k, k)
    q(0xC10, r.choice((1, 1, 1, 0)))
    q(0xC18, r.choice((2, 2, 0)))
    q(0xC20, r.choice((3, 3, 0)))
    for o in (0xC28, 0xC30, 0xC40):
        q(o, 0)
    if op == 2 and r.random() < 0.6:
        for o, v in ((0xC28, 25), (0xC30, 26), (0xC40, 27)):
            q(o, r.choice((0, v)))
    a = [r.randrange(-1, 12) for _ in range(4)]
    d = dict(keys=0, repeat=0, item=r.choice((3, 3, 3, 1, 2, 0)), w40=0, w48=r.randrange(8), w4c=r.randrange(8), d0=-1, tx=0, ty=0, touch10=r.randrange(2),
             text=0, end=0, party=r.randrange(3), active=r.choice((5, 5, 1, 8, 0)), e3=r.choice((0, 0, 1)), save=r.randrange(2))
    sl = []
    for _ in range(3):
        ids = r.sample(range(24), 8)
        sl += [x if r.random() < 0.65 else -1 for x in ids]
    rows = [r.choice((0, 1)) for _ in range(24)]
    looks = [r.choice((0, 0x80, 0xFF, r.getrandbits(20))) for _ in range(24)]
    ent = [bytes(r.randrange(2) for _ in range(5)) for _ in range(17)]
    dflt, typed = r.choice(("Sol", "Dusk", "", "Elgo")), r.choice(("Abc", "Abcdef", "Abcdefg", "", "あいう", "éèabcd"))
    if op == 0:
        d["item"] |= 1
        sub = r.choice((0, 0, 0, 1, 1, 1, 2, -1)) if r.random() < 0.95 else 5
        w(0x40, sub)
        w(0x24, r.randrange(8))
        w(0x28, r.randrange(8) if sub != 0 else -1)
        w(0xBA8, r.choice((0, 0, 0, 0, 0x186)))
        w(0xBAC, r.choice((0, 0x4E20 + r.randrange(8), 0x4E28, 0x4E1F)))
        mode = r.randrange(6)
        if mode < 3:  # a pick
            d["w40"] = r.choice((1, 1, 1, 2))
            if sub == 1 and r.random() < 0.3:
                d["w48"] = struct.unpack_from("<i", img, 0x28)[0]
            if r.random() < 0.25:  # two empty places / one
                for s in (d["w48"], struct.unpack_from("<i", img, 0x28)[0] % 8):
                    if r.random() < 0.8:
                        sl[d["party"] * 8 + s] = -1
            if sub == 1 and d["w48"] == struct.unpack_from("<i", img, 0x28)[0] and sl[d["party"] * 8 + d["w48"]] == -1 and r.random() < 0.5:
                sl[d["party"] * 8 + d["w48"]] = next(x for x in range(24) if x not in sl)
            if r.random() < 0.1:
                d["item"] = 2  # (GetItem(0) NULL is met only by the second read: see `first`)
        elif mode == 3:  # a drag
            d.update(w40=1, d0=d["w48"], tx=fb(r.choice((-30.0, 30.0, 24.0, -24.0, 0.0, 100.0, -25.5))), ty=fb(r.choice((0.0, 23.9, -23.5, 24.0, -40.0))))
        elif mode == 4:
            d["keys"] = r.choice((0x400000, 0x40000, 0x10000, 0x40, 0x10))
        else:
            d["repeat"] = r.choice((0x20000, 4, 0x80000, 0x100, 0))
        if r.random() < 0.3 and mode in (4, 5):
            w(0xBA8, 0)
    elif op == 1:
        w(0x40, r.choice((0, 0, 0, 0, 1, 1, 1, 2)))
        w(0xBA8, r.choice((0, 0x162, 0x163, 0x163, 0x186)))
        nm = r.choice((b"", b"Abc", b"Rex", "あい".encode()))
        img[0x5B0:0x5B0 + 0x28] = nm + bytes(0x28 - len(nm))
        w(0x5E0, r.randrange(24))
        d["text"] = int(struct.unpack_from("<i", img, 0x40)[0] == 1 and r.random() < 0.85)
        d["end"] = r.choice((0, 1, 1))
    elif op == 3:
        a[0] = r.choice((0, 0, 0, 1, 2, 3, -1))
    elif op == 4:
        a[0] = r.choice((0, 1, 5, 8, 8, -1))
    elif op == 5:
        a = [r.choice((0, 3, -1, 5, 5)), r.randrange(0, 16), r.randrange(8), r.randrange(4)]
        if a[2] & 1:
            a[1] %= 8
            sl[d["party"] * 8 + a[1]] = next(x for x in range(24) if x not in sl)
    elif op == 10:
        a[1] = r.randrange(2)
    elif op == 12:
        a[0] = r.choice((0, 1, 5, 8, 9, 9, 10, 10, 10, 11, 15))
        w(0x1C, r.choice((-1, -1, r.getrandbits(31))))
    elif op == 13:
        w(0xBF4, r.choice((32, 26)))
        w(0xBF8, r.choice((240, 100)))
        w(0xBE4, r.choice((0, 100, 300, -20)))
    elif op == 20:
        a = [r.choice((0, 1, 2, 3)), r.randrange(64), 0, 0]
    elif op == 21:
        a = [r.randrange(8), r.randrange(-50, 700), r.randrange(-50, 400), 0]
    elif op in (22, 23):
        a[0] = r.choice((0, 1, 2, 3, -1))
    return dict(op=op, a=a, slots=sl, rows=rows, looks=looks, ent=ent, img=img, dflt=dflt, typed=typed, **d)


def pack(k):
    o = struct.pack("<21i", k["op"], *k["a"], k["keys"], k["repeat"], k["item"], k["w40"], k["w48"], k["w4c"], k["d0"], k["tx"], k["ty"], k["touch10"],
                    k["text"], k["end"], k["party"], k["active"], k["e3"], k["save"])
    o += k["dflt"].encode().ljust(32, b"\0") + k["typed"].encode().ljust(32, b"\0")
    return o + struct.pack("<72i", *k["slots"], *k["rows"], *k["looks"]) + b"".join(k["ent"]) + b"\0" * 3 + bytes(k["img"])


def main():
    av = [x for x in sys.argv[1:] if not x.startswith("--")]
    canary = "--canary" in sys.argv
    so, cases_bin = av[:2]
    total, seed = int(av[2]) if len(av) > 2 else 6000, int(av[3]) if len(av) > 3 else 112
    e = emu_core.Emu(so)
    e.uc.mem_map(SENT, 0x100000)
    items, ents, touch, strs, vt = SENT + 0x80000, SENT + 0x90000, SENT + 0xA0000, SENT + 0xB0000, SENT + 0xC0000
    tabs = SENT + 0xD0000
    st = {}
    calls = []
    obj = lambda n: SENT + n * 0x1000  # noqa: E731
    num = lambda p: (p - SENT) // 0x1000 if p else 0  # noqa: E731
    call = lambda *v: calls.extend(v)  # noqa: E731
    A = lambda i: s32(e.arg(i) if i < 6 else e.uc.reg_read(UC_ARM64_REG_X6 if i == 6 else UC_ARM64_REG_X7))  # noqa: E731
    sy = e.syms

    def H(name, fn):
        e.hook(sy[name] if isinstance(name, str) else name, fn)

    def member_no(p):
        if ROSTER <= p < ROSTER + 24 * MSIZE:
            return (p - ROSTER) // MSIZE
        off = p - (G + 0x4E584)
        return 0x10000 + (off // 0x2620) * 8 + (off % 0x2620) // MSIZE
    H(GC + "11ReserveSoftEii", lambda m: (call(F["soft"], A(1), A(2) & 1), 0)[1])
    H(GC + "10KeyTriggerEi", lambda m: (call(F["key"], A(1)), int(bool(st["k"]["keys"] & A(1))))[1])
    H(GC + "9KeyRepeatEi", lambda m: (call(F["rep"], A(1)), int(bool(st["k"]["repeat"] & A(1))))[1])
    H("_ZN14SoundCtrlClass9ReserveSEEi", lambda m: (call(F["se"], A(1)), 0)[1])
    H(P + "11ResetWidgetEbb", lambda m: (call(F["reset"], A(1) & 1, A(2) & 1), 0)[1])
    H("_ZN10MenuWidget6UpdateEv", lambda m: (call(F["update"], num(e.arg(0))), 0)[1])
    H("_ZN10FieldClass13IsSaveEnabledEv", lambda m: (call(F["save"]), st["k"]["save"])[1])
    H("_ZN10MenuWidget8FinalizeEv", lambda m: (call(F["fin"], num(e.arg(0))), 0)[1])
    H("_ZN10MenuWidgetD1Ev", lambda m: (call(F["dtor"], num(e.arg(0))), 0)[1])

    def dele(m):
        n = num(e.arg(0))
        if n != 40:  # (the text field's: part of kTextEnd)
            call(F["dele"], n)
        return 0
    H("_ZdlPv", dele)
    H("_ZN10MtxAnmCtrl7ReleaseEv", lambda m: (call(F["arel"], num(e.arg(0))), 0)[1])
    H("_ZN10MtxAnmCtrl10SetAnimeIDEi", lambda m: (call(F["setanm"], num(e.arg(0)), A(1)), 0)[1])

    def get_item(m):
        n = A(1)
        call(F["item"], num(e.arg(0)), n)
        on = st["k"]["item"] >> n & 1
        if st["k"]["op"] == 0 and n == 0 and not st["first"]:  # (FormationFunc reads the first answer unguarded)
            st["first"] = on = 1
        return items + n * 0x200 if on else 0
    H("_ZN10MenuWidget7GetItemEi", get_item)
    H("_ZN10MenuWidget15ResetActiveItemEv", lambda m: (call(F["active"], num(e.arg(0))), 0)[1])
    H("_ZN23JobsMenuItemListControl10SyncScrollEv", lambda m: (call(F["sync"]), 0)[1])
    H("_ZN3App17releaseMemoryListEi", lambda m: (call(F["relmem"], A(1)), 0)[1])
    H("_ZN16PaletteCtrlClass12DisposeImageEi", lambda m: (call(F["dispose"], A(1)), 0)[1])
    H(GC + "18GetLayoutDataParamEii", lambda m: (call(F["layout"], A(1), A(2)), A(1) * 10 + A(2))[1])

    def model(m):
        who = member_no(e.arg(1))
        if who >= 0x10000:
            call(F["saveword"], (who - 0x10000) // 8, who % 8, 0x120)
        stack = e.r8(e.uc.reg_read(UC_ARM64_REG_SP)) & 1
        call(F["model"], who, num(e.arg(2)), A(3), A(4), A(5) & 1, A(6) & 1, A(7) & 0xFF, stack)
        return 1000 + who % 0x1000 + len(calls)
    H(next(s for s in sy if s.startswith(GC + "18ReadPlayerJobModel")), model)

    def move(m):
        call(F["move"])
        e.uc.reg_write(UC_ARM64_REG_S0, st["k"]["tx"] & 0xFFFFFFFF)
        e.uc.reg_write(UC_ARM64_REG_S1, st["k"]["ty"] & 0xFFFFFFFF)
        return 0
    H("_ZN8MenuItem13CalcTouchMoveEv", move)

    def swap(m):
        x, y = A(1), A(2)
        call(F["swap"], x, y)
        t = G + 0x21428 + st["k"]["party"] * 32
        ids = [e.r32(t + 4 * x), e.r32(t + 4 * y)]
        for i in ids:
            if i >= 0:
                e.w32(ROSTER + i * MSIZE + 0x134, 0)
        e.w32(t + 4 * x, ids[1])
        e.w32(t + 4 * y, ids[0])
        return 0
    H("_ZN10FieldClass15SwapPartyMemberEii", swap)
    H("_Z12GetTouchInfov", lambda m: touch)
    H("_Znwm" if "_Znwm" in sy else e.syms.get("_Znwm", 0) or next(s for s in sy if s.startswith("_Znwm")), lambda m: obj(40))
    T = "_ZN19MtxTextInputControl"
    H(next(s for s in sy if s.startswith(T + "10StartInput")), lambda m: (call(F["tstart"], A(2)), 0)[1])
    H(T + "6UpdateEv", lambda m: (call(F["tupd"]), 0)[1])
    H(T + "10IsEndInputEv", lambda m: (call(F["tend"]), st["k"]["end"])[1])
    H(T + "7GetTextEv", lambda m: strs + 0x100)
    H(T + "8EndInputEv", lambda m: (call(F["tfree"]), 0)[1])
    H(T + "8FinalizeEv", lambda m: 0)

    def named(tag):
        def f(m):
            s = ("%s%d" % (tag, A(1))).encode() + b"\0"
            e.uc.mem_write(strs + 0x200, s)
            e.w64(strs + 0x300, strs + 0x200)
            return strs + 0x300
        return f
    H(GC + "21GetCommandAbilityDataEi", named("C"))
    H(GC + "10GetMgcDataEi", named("S"))
    H(next(s for s in sy if s.startswith(GC + "9DrawAnime")), lambda m: 0)
    seen, low = set(), []
    for _n, lo, hi, _w in OPS:
        e.uc.hook_add(UC_HOOK_CODE, lambda uc, a, size, _: seen.add(a), begin=lo, end=hi - 1)
        e.uc.ctl_remove_cache(lo, hi)
    e.uc.hook_add(UC_HOOK_MEM_READ, lambda uc, t, a, n, v, _: low.append((hex(uc.reg_read(UC_ARM64_REG_PC)), a)), begin=0, end=0xFFF)
    for n in range(2):
        e.w64(items + n * 0x200 + 0xB0, tabs + n * 0x100)
        for i in range(8):
            e.w64(tabs + n * 0x100 + 8 * i, ents + (1 + n * 8 + i) * 0x100)
    active, e3 = e.r64(0x45CA60), e.r64(0x45CAE8)
    r = random.Random(seed)
    wsum = sum(o[3] for o in OPS)
    plan = [op for op, o in enumerate(OPS) for _ in range(max(40, total * o[3] // wsum))]
    EO = (0xF, 0xB4, 0xB8, 0xB9, 0xBB)
    size = 16 + 4 + 4 * NCALLS + 192 + 16 + 85 + 24 * 0x30 + 0xC70
    per, bad = {}, 0
    with tempfile.TemporaryDirectory() as td:
        for at in range(0, len(plan), 3000):
            cs = [gen(r, op, i) for i, op in enumerate(plan[at:at + 3000])]
            cin, cout = os.path.join(td, "i"), os.path.join(td, "o")
            open(cin, "wb").write(b"".join(pack(k) for k in cs))
            p = subprocess.run([cases_bin, cin, cout] + (["--canary"] if canary else []), capture_output=True, text=True)
            if p.returncode:
                print("emu_flow: flow_cases failed (%d) %s" % (p.returncode, p.stderr[-300:]))
                return 1
            port = open(cout, "rb").read()
            for j, k in enumerate(cs):
                op, a = k["op"], k["a"]
                img = bytearray(k["img"])
                for o in list(range(0x748, 0x808, 8)) + [0xC10, 0xC18, 0xC20, 0xC28, 0xC30, 0xC40]:
                    v = struct.unpack_from("<q", img, o)[0]
                    struct.pack_into("<q", img, o, obj(v) if v else 0)
                if op == 1:
                    e.uc.mem_write(strs, k["dflt"].encode() + b"\0")
                    e.uc.mem_write(strs + 0x100, k["typed"].encode() + b"\0")
                    struct.pack_into("<Q", img, 0x5D8, strs)
                e.uc.mem_write(M, bytes(img))
                e.w32(G + 0x21424, k["party"])
                e.uc.mem_write(G + 0x21428, struct.pack("<24i", *k["slots"]))
                for i in range(24):
                    b = ROSTER + i * MSIZE
                    rec = bytearray(MSIZE)
                    nm = b"M%d" % i
                    rec[:len(nm)] = nm
                    rec[0x30] = i
                    struct.pack_into("<i", rec, 0x134, k["rows"][i])
                    struct.pack_into("<i", rec, 0x120, k["looks"][i])
                    rec[0x12C], rec[0x302], rec[0x2F4] = k["looks"][i] >> 8 & 255, k["looks"][i] >> 16 & 3, i + 1
                    for q in range(7):
                        rec[0x1D4 + 4 * q] = (i * 8 + q) & 255
                    e.uc.mem_write(b, bytes(rec))
                for s in range(4):
                    for i in range(8):
                        e.w32(G + 0x4E584 + s * 0x2620 + i * MSIZE + 0x120, k["looks"][i])
                for i in range(17):
                    for o, v in zip(EO, k["ent"][i]):
                        e.uc.mem_write(ents + i * 0x100 + o, bytes([v]))
                w = obj(1)
                e.w32(w + 0x40, k["w40"])
                e.w32(w + 0x48, k["w48"])
                e.w32(w + 0x4C, k["w4c"])
                e.w32(items + 0xD0, k["d0"])
                for n in range(2):
                    e.uc.mem_write(items + n * 0x200 + 0xC8, b"\1")
                e.w64(items + 0x250, 5)
                e.uc.mem_write(touch + 0x10, bytes([k["touch10"]]))
                e.w64(0x465280, obj(40) if k["text"] else 0)
                e.w32(active, k["active"])
                e.uc.mem_write(e3, bytes([k["e3"]]))
                del calls[:]
                st.update(k=k, first=0)
                mem = ROSTER + (a[0] & 15) * MSIZE
                u = lambda v: v & 0xFFFFFFFF  # noqa: E731
                args = {3: (u(a[0]),), 4: (G + 0x21428 + k["party"] * 32, u(a[0]), a[1] & 1),
                        5: (u(a[0]), u(a[1]), a[2] & 1, a[3] & 3, a[2] >> 1 & 1, a[2] >> 2 & 1), 6: (mem, u(a[1]), a[2] & 15, 0), 8: (a[0] & 15,),
                        9: (strs + 0x400, u(a[0])), 10: (mem, a[1] & 0xFFFFFFFF), 11: (mem,), 12: (u(a[0]), a[1] & 1), 13: (u(a[0]),), 15: (mem,),
                        16: (u(a[0]), a[1] & 1), 17: (u(a[0]),), 18: (u(a[0]),), 19: (a[0] & 15, u(a[1])), 20: (u(a[0]), a[1] & 63),
                        21: (a[0] & 15, u(a[1]), u(a[2]), 0), 22: (u(a[0]),), 23: (u(a[0]),)}.get(op, ())
                x0 = e.call(P + OPS[op][0], M, *args)
                res = [0] * 4
                if op in (1, 12, 18):
                    res[0] = x0 & 1
                elif op in (11, 15):
                    res[0] = s32(x0)
                elif op == 22:
                    res[0] = num(x0)
                elif op == 9:
                    res = [e.r32(strs + 0x400 + 4 * i) for i in range(4)]
                elif op == 20:
                    res[0] = shash(e.cstr(x0).encode("latin-1"))
                elif op == 21:
                    an = obj((a[0] & 15) + 1)
                    res[:2] = [e.r32(an + 0x48), e.r32(an + 0x4C)]
                o = j * size
                got = struct.unpack_from("<5i", port, o)
                pc = list(struct.unpack_from("<%di" % min(got[4], NCALLS), port, o + 20))
                o += 20 + 4 * NCALLS
                diffs = []
                if list(got[:4]) != res:
                    diffs.append("result %s want %s" % (got[:4], res))
                want = list(calls)
                if pc != want:
                    n = next((i for i in range(min(len(pc), len(want))) if pc[i] != want[i]), min(len(pc), len(want)))
                    diffs.append("calls at %d %s want %s" % (n, pc[max(0, n - 5):n + 8], want[max(0, n - 5):n + 8]))
                words = struct.unpack_from("<52i", port, o)
                o += 208
                emu_words = struct.unpack("<24i", e.uc.mem_read(G + 0x21428, 96)) + tuple(e.r32(ROSTER + i * MSIZE + 0x134) for i in range(24))
                emu_words += (int(e.r64(0x465280) != 0 and not (op == 1 and F["tfree"] in calls)), e.r8(items + 0xC8), e.r8(items + 0x2C8), e.r32(items + 0x250))
                if words != emu_words:
                    diffs.append("state %s" % [(i, words[i], emu_words[i]) for i in range(52) if words[i] != emu_words[i]][:6])
                pe = port[o:o + 85]
                ee = b"".join(bytes(e.r8(ents + i * 0x100 + q) for q in EO) for i in range(17))
                if pe != ee:
                    diffs.append("entries %s" % [(i // 5, EO[i % 5]) for i in range(85) if pe[i] != ee[i]][:6])
                o += 85
                pn = port[o:o + 24 * 0x30]
                en = b"".join(bytes(e.uc.mem_read(ROSTER + i * MSIZE, 0x30)) for i in range(24))
                if [x.split(b"\0")[0] for x in (pn[i:i + 0x30] for i in range(0, len(pn), 0x30))] != [x.split(b"\0")[0] for x in (en[i:i + 0x30] for i in range(0, len(en), 0x30))]:
                    diffs.append("names")
                o += 24 * 0x30
                pi = bytearray(port[o:o + 0xC70])
                ei = bytearray(e.uc.mem_read(M, 0xC70))
                for q in list(range(0x748, 0x808, 8)) + [0xC10, 0xC18, 0xC20, 0xC28, 0xC30, 0xC40]:
                    struct.pack_into("<q", ei, q, num(struct.unpack_from("<Q", ei, q)[0]))
                if op == 1:
                    ei[0x5D8:0x5E0] = pi[0x5D8:0x5E0]
                if pi != ei:
                    diffs.append("image %s" % [hex(q) for q in range(0xC70) if pi[q] != ei[q]][:10])
                t = per.setdefault(op, [0, 0])
                t[0] += 1
                if diffs:
                    t[1] += 1
                    bad += 1
                    if bad <= 8 and not canary:
                        print("emu_flow: MISMATCH %s #%d: %s" % (OPS[op][0], j, "; ".join(diffs)))
    short = 0
    for op, (name, lo, hi, _w) in enumerate(OPS):
        miss = [hex(x) for x in range(lo, hi, 4) if x not in seen]
        short += bool(miss)
        if miss or per.get(op, [0, 0])[1] or os.environ.get("EMU_MISSING"):
            print("emu_flow: %-32s %5d cases, %d mismatches, %d / %d instructions (not run: %s)" %
                  (name, *per.get(op, [0, 0]), (hi - lo) // 4 - len(miss), (hi - lo) // 4, " ".join(miss[:10])))
    if low:
        print("emu_flow: reads below 0x1000: %s" % low[:5])
    print("emu_flow: %d cases, %d mismatches, %d ranges not full" % (len(plan), bad, short))
    if canary:
        return 0 if bad else 1
    return 1 if bad or short or low else 0


if __name__ == "__main__":
    sys.exit(main())
