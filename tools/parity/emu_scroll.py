#!/usr/bin/env python3
"""emu_scroll.py -- FieldClass scroll / view state parity (Milestone 100, the "After B6" story-path block).

Runs the original FieldClass scroll functions (InitScrollInfo, InitScroll, MoveScroll, GetScrollPosX / Y / Z,
GetScrollPosition, GetCurrentScrollX / Y, IsAddScroll, GetScrollDistanceX / Y), the 3D view state (InitViewMode,
ChangeViewMode, SetNextViewMode, IsUpdateViewMode, UpdateViewMode, IsViewMode3D, InitObliqueInfo / InitMapZoomInfo,
SetOblique / SetMapZoom, MoveOblique / MoveMapZoom, IsObliqueActive / IsMapZoomActive, GetFogAlpha), the readers
IsMiniMapVisible / IsTeleportEnabled / GameClass::IsMapDataEnabled, and MoveScript's MAP_SCROLL (0x2e),
VIEW_MODE_CHANGE (0x42), OBLIQUE (0x43) and MAP_ZOOM (0x72) under unicorn as op sequences on a generated FieldClass
image, and compares after every op the return value, the mini map load / release calls, the AddTrigger overflow log,
the view words (+0xaf0 / +0xaf4), the oblique / zoom blocks (+0xfa00 / +0xfa14), the trigger queue (+0xf2cc), the
result words (+0xf454..+0xf46c) and every scroll record ([+0xdba8]) with the port (tools/parity/scroll_cases,
game/field_scroll.cpp).

Cases: a seeded random stream plus directed cases -- every MAP_SCROLL / VIEW_MODE_CHANGE / OBLIQUE / MAP_ZOOM line of
the shipped event scripts (all scenarios, from main.obb), each followed by the ticks that run it out, and the
trigger-queue overflow of both tween ends. Coverage: every instruction of the ranges below must run. Reads below
0x1000 fail the run.

usage: emu_scroll.py <libjniproxy.so> <scroll_cases> [cases] [seed] [--canary]
Exit 1 on any mismatch (with --canary: exit 0 only when the canary port mismatches).
"""
import os
import random
import struct
import subprocess
import sys
import tempfile

from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ

import emu_core
from emu_mapchg import obb_files

G = emu_core.GAME
F = G + 0x350D0
MOVESCRIPT = 0x3D292C
FN = {
    0: 0x3C908C, 1: 0x3C8FD0, 2: 0x3C8AC0, 3: 0x3C8AF0, 4: 0x3C8C6C, 5: 0x3C8D64, 6: 0x3C8D7C, 7: 0x3C8E54,
    8: 0x3C8E14, 9: 0x3C8EEC, 10: 0x3C8F78, 11: 0x3C8BE8, 13: 0x3C3590, 14: 0x3C3680, 15: 0x3C378C, 16: 0x3C3814,
    17: 0x3C1018, 18: 0x3C1030, 19: 0x3C3770, 20: 0x3B40F0, 21: 0x3B4104, 22: 0x3BAFFC, 23: 0x3C3784, 24: 0x3AEA60,
    25: 0x3C3480, 26: 0x3C34BC, 27: 0x3C38A0, 28: 0x3CAEFC, 29: 0x3CFBC8,
}
NAMES = {
    0: "MoveScroll", 1: "InitScroll", 2: "InitScrollInfo", 3: "GetScrollPosX", 4: "GetScrollPosY",
    5: "GetScrollPosZ", 6: "GetCurrentScrollX", 7: "GetCurrentScrollY", 8: "IsAddScroll", 9: "GetScrollDistanceX",
    10: "GetScrollDistanceY", 11: "GetScrollPosition", 12: "MoveScript", 13: "MoveOblique", 14: "MoveMapZoom",
    15: "SetOblique", 16: "SetMapZoom", 17: "IsObliqueActive", 18: "IsMapZoomActive", 19: "ChangeViewMode",
    20: "IsUpdateViewMode", 21: "UpdateViewMode", 22: "InitViewMode", 23: "SetNextViewMode", 24: "IsViewMode3D",
    25: "InitObliqueInfo", 26: "InitMapZoomInfo", 27: "GetFogAlpha", 28: "IsMiniMapVisible",
    29: "IsTeleportEnabled", 30: "poke",
}
RANGES = {
    "InitScrollInfo": (0x3C8AC0, 0x3C8AF0),
    "GetScrollPosX": (0x3C8AF0, 0x3C8BE8),
    "GetScrollPosition": (0x3C8BE8, 0x3C8C6C),
    "GetScrollPosY": (0x3C8C6C, 0x3C8D64),
    "GetScrollPosZ": (0x3C8D64, 0x3C8D7C),
    "GetCurrentScrollX": (0x3C8D7C, 0x3C8E14),
    "IsAddScroll": (0x3C8E14, 0x3C8E54),
    "GetCurrentScrollY": (0x3C8E54, 0x3C8EEC),
    "GetScrollDistanceX": (0x3C8EEC, 0x3C8F44),
    "GetScrollDistanceY": (0x3C8F78, 0x3C8FD0),
    "InitScroll": (0x3C8FD0, 0x3C908C),
    "MoveScroll": (0x3C908C, 0x3C923C),
    "IsViewMode3D": (0x3AEA60, 0x3AEA70),
    "IsUpdateViewMode": (0x3B40F0, 0x3B4104),
    "UpdateViewMode": (0x3B4104, 0x3B4124),
    "InitViewMode": (0x3BAFFC, 0x3BB008),
    "IsObliqueActive": (0x3C1018, 0x3C1030),
    "IsMapZoomActive": (0x3C1030, 0x3C1048),
    "InitObliqueInfo": (0x3C3480, 0x3C34BC),
    "InitMapZoomInfo": (0x3C34BC, 0x3C34FC),
    "MoveOblique": (0x3C3590, 0x3C3680),
    "MoveMapZoom": (0x3C3680, 0x3C3770),
    "ChangeViewMode": (0x3C3770, 0x3C3784),
    "SetNextViewMode": (0x3C3784, 0x3C378C),
    "SetOblique": (0x3C378C, 0x3C3814),
    "SetMapZoom": (0x3C3814, 0x3C38A0),
    "GetFogAlpha": (0x3C38A0, 0x3C38DC),
    "IsMiniMapVisible": (0x3CAEFC, 0x3CAF38),
    "IsTeleportEnabled": (0x3CFBC8, 0x3CFBFC),
    "IsMapDataEnabled": (0x3F27F4, 0x3F2864),
    "MoveScript prologue": (0x3D292C, 0x3D2990),
    "MoveScript MAP_SCROLL": (0x3D38DC, 0x3D3914),
    "MoveScript VIEW_MODE_CHANGE": (0x3D3DD4, 0x3D3DFC),
    "MoveScript OBLIQUE": (0x3D3DFC, 0x3D3E40),
    "MoveScript MAP_ZOOM": (0x3D4694, 0x3D46E0),
    "MoveScript wait store": (0x3D4B90, 0x3D4B9C),
    "MoveScript epilogue": (0x3D58A8, 0x3D58CC),
}
OPS = (0x2E, 0x42, 0x43, 0x72)
VOID = (0, 1, 2, 13, 14, 15, 16, 19, 21, 22, 23, 25, 26)
MAXL = 4
NOUT = 5 + 2 + 10 + 1 + 64 + 6
PLANT = 0x5A5A5A5A


def real_lines(obb):
    """Every MAP_SCROLL / VIEW_MODE_CHANGE / OBLIQUE / MAP_ZOOM line of mpkh<s>.dat's maps (the evdump layout)."""
    out = []
    if not os.path.exists(obb):
        return out
    files = obb_files(obb)
    for s in range(16):
        h = files.get("mpkh%d.dat" % s)
        if h is None:
            continue
        sz1, sz2, sz3, ng = h[4], h[5], h[6], h[7]
        p = 8
        for g in range(ng):
            n = int.from_bytes(h[p:p + sz1], "big")
            p += sz1
            off = 0
            data = files.get("mpk%d_%d.dat" % (s, g), b"")
            for _ in range(n):
                p += sz2
                size = int.from_bytes(h[p:p + sz3], "big")
                p += sz3
                blob = data[off:off + size]
                off += size
                if len(blob) < 8:
                    continue
                q = int.from_bytes(blob[0:4], "big") + 4
                cnt = blob[q]
                q += 1
                for _e in range(cnt):
                    nl = int.from_bytes(blob[q + 0x3F:q + 0x41], "big")
                    q += 0x41
                    for _l in range(nl):
                        ln = blob[q]
                        line = blob[q + 1:q + 1 + ln]
                        q += 1 + ln
                        if line and line[0] in OPS:
                            out.append(bytes(line))
    return sorted(set(out))


def s32(v):
    return ((v + 2**31) % 2**32) - 2**31


def gen_fconst(rng):
    b = bytearray(rng.getrandbits(8) for _ in range(0x200))
    if rng.random() < 0.8:  # the shipped values (field_constant.dat): oblique 0..90 / 40, fog 60, zoom 0x800..0x1000
        b[0x9A], b[0x9B], b[0x9C], b[0x9E] = 0, 90, 40, rng.choice((60, 45, 0, 255))
        b[0x9F:0xA1] = struct.pack(">h", rng.choice((0x800, 0x400, -5)))
        b[0xA1:0xA3] = struct.pack(">h", rng.choice((0x1000, 0x1800, 0x7FFF)))
        b[0xA3:0xA5] = struct.pack(">h", rng.choice((0xC00, 0x1000)))
    return bytes(b)


def gen_tween(rng):
    fr = rng.choice((0, 1, 2, 5, 16, 30, 60, -1, -3, rng.randrange(-100, 300)))
    age = rng.choice((0, 1, fr - 1, fr, fr + 1, rng.randrange(-3, 70)))
    big = lambda: rng.choice((0, 40, 90, 0xC00, 0x1000, rng.randrange(-500, 5000), s32(rng.getrandbits(32))))
    return [big(), big(), big(), age, fr]


def gen_rec(rng):
    v = lambda: rng.choice((0, 0, rng.randrange(-3000, 3000), s32(rng.getrandbits(32))))
    r = [v() for _ in range(12)]
    if rng.random() < 0.5:
        r[4] = r[5] = 0
    return r


def gen_case(rng, lines=None, directed=None):
    nl = rng.choice((1, 1, 2, 3, 4, 4, 0)) if directed is None else directed.get("nl", rng.choice((1, 2, 3, 4)))
    w = rng.choice((0, 1, 8, 20, 21, 40, 64, 128, rng.randrange(1, 300))) if rng.random() < 0.97 else 0
    h = rng.choice((0, 1, 8, 12, 13, 30, 64, 128, rng.randrange(1, 300))) if rng.random() < 0.97 else 0
    rate = lambda: rng.choice((16, 16, 16, 0, 8, 32, rng.randrange(-40, 40), s32(rng.getrandbits(32))))
    c = dict(w=w, h=h, L=[[rate(), rate()] for _ in range(nl)],
             flags=[rng.choice((0, 1, 2)) for _ in range(4)], fconst=gen_fconst(rng),
             sw=rng.choice((640.0, 640.0, 853.333, 1138.6667, 720.5, 0.0, rng.uniform(0, 3000))),
             sh=rng.choice((384.0, 384.0, 480.0, 383.9, 0.0, rng.uniform(0, 2000))),
             fl0=rng.choice((0, 1, 2, 3, 0xFF)), shx=rng.randrange(-8, 9), shy=rng.randrange(-8, 9),
             recs=[gen_rec(rng) for _ in range(nl)], view=rng.choice((0, 1, 2, -1)), nview=rng.choice((0, 1, 2)),
             obl=gen_tween(rng), zoom=gen_tween(rng), trig=rng.choice((0, 0, 3, 31, 32, rng.randrange(0, 33))),
             tq=[[rng.randrange(0, 40), rng.randrange(-2, 5)] for _ in range(32)],
             res=[PLANT] * 6, dungeon=rng.choice((-1, 0, 100, 300, 600, rng.randrange(0, 2000))),
             config=rng.choice((0, 1, 2)), groups=[], look=rng.randrange(0, 64))
    for _ in range(rng.choice((0, 1, 2, 3))):
        c["groups"].append([rng.choice((100, 300, 600, 1, rng.randrange(0, 2000))) for _ in range(rng.choice((0, 1, 4, 9)))])
    pw, ph = max(1, w) * 32, max(1, h) * 32
    c["lk"] = [rng.randrange(-40, 40), rng.randrange(-20, 20), rng.randrange(-20, 20),
               rng.randrange(-64, pw + 64), rng.randrange(-64, ph + 64)]  # +0x14, +0x34, +0x38, +0x54, +0x58
    ops = []

    def L():
        return rng.randrange(0, nl)

    def add(op, a=(), line=b""):
        a = list(a) + [0] * (6 - len(a))
        ops.append((op, a, line.ljust(16, b"\0")))

    def script_line():
        k = rng.choice(OPS)
        if k == 0x2E:
            return bytes([k, L(), rng.getrandbits(8), rng.getrandbits(8), rng.getrandbits(8), rng.getrandbits(8)])
        if k == 0x42:
            return bytes([k])
        fr = rng.choice((0, 1, 15, 30, 60, -1, rng.randrange(-200, 200)))
        return bytes([k, rng.getrandbits(8)]) + struct.pack(">h", fr) + bytes([rng.choice((0, 1, 2))])

    if directed is not None:
        for (op, a, line) in directed["ops"]:
            add(op, a, line)
        c["ops"] = ops
        if "trig" in directed:
            c["trig"] = directed["trig"]
        if "nl" in directed:
            c["L"] = [[16, 16] for _ in range(nl)]
            c["recs"] = [gen_rec(rng) for _ in range(nl)]
        return c
    for _ in range(rng.randrange(4, 30)):
        if nl == 0:
            op = rng.choice((0, 1, 2, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29))
        else:
            op = rng.randrange(0, 31)
        if op in (3, 4, 6, 7, 8, 9, 10):
            add(op, [L()])
        elif op == 11:
            add(op, [rng.choice((0, 16, 8, rng.randrange(-40, 40))), rng.getrandbits(8),
                     rng.choice((0, 1, -1, -64, 640, rng.randrange(-2000, 4000))), rng.randrange(-500, 4000),
                     rng.choice((320, 192, 0, rng.randrange(-100, 1000)))])
        elif op == 12:
            if nl == 0:
                k = rng.choice((0x42, 0x43, 0x72))
                fr = rng.choice((0, 1, 15, -1))
                add(op, line=bytes([k]) if k == 0x42 else bytes([k, rng.getrandbits(8)]) + struct.pack(">h", fr) + b"\x01")
            else:
                add(op, line=script_line())
        elif op in (15, 16):
            add(op, [rng.choice((0, 40, 90, 200, -5, 0x800, 0xC00, 0x1000, rng.randrange(-100, 9000))),
                     rng.choice((0, 1, 2, 15, 30, 60, -1, rng.randrange(-50, 300)))])
        elif op == 23:
            add(op, [rng.choice((0, 1, 2, -1))])
        elif op == 30:
            pw, ph = max(1, w) * 32, max(1, h) * 32
            add(op, [rng.randrange(0, 64), rng.randrange(-64, pw + 64), rng.randrange(-64, ph + 64),
                     rng.randrange(-20, 20), rng.randrange(-20, 20), rng.choice((0, 1, 2, 3))],
                bytes([rng.getrandbits(8), rng.getrandbits(8), rng.choice((0, 1, 5)), rng.choice((0, 1, 5))]))
        elif op in (13, 14):
            for _ in range(rng.choice((1, 1, 3, 20))):
                add(op)
        else:
            add(op)
    c["ops"] = ops
    return c


def gen_cases(n, seed, obb):
    rng = random.Random(seed)
    cases = []
    # Directed: every shipped line on a 4-layer map, then MoveScroll / the tween ticks that run it out.
    shipped = real_lines(obb)
    for line in shipped:
        ops = [(0, [], b""), (12, [], line)]
        if line[0] == 0x2E:
            ops += [(0, [], b"")] * 3 + [(6, [line[1] % MAXL], b""), (7, [line[1] % MAXL], b""), (8, [line[1] % MAXL], b"")]
        elif line[0] == 0x42:
            ops += [(20, [], b""), (21, [], b""), (24, [], b"")]
        else:
            k = 13 if line[0] == 0x43 else 14
            fr = struct.unpack(">h", line[2:4])[0]
            ops += [(k, [], b"")] * max(1, min(fr + 1, 200)) + [(17 if k == 13 else 18, [], b""), (27, [], b"")]
        c = gen_case(rng, directed=dict(nl=MAXL, ops=ops, trig=rng.randrange(0, 8)))
        c["real"] = True
        cases.append(c)
    # Directed: a full trigger queue at each tween's end (the overflow log), and an end that fills it.
    for k, st in ((13, 15), (14, 16)):
        for t in (31, 32):
            ops = [(st, [rng.choice((10, 60, 0x900, 0xF00)), 2], b""), (k, [], b""), (k, [], b""), (k, [], b"")]
            cases.append(gen_case(rng, directed=dict(nl=1, ops=ops, trig=t)))
    for _ in range(n):
        cases.append(gen_case(rng))
    return cases, len(shipped)


def pack_case(c):
    b = bytearray(struct.pack("<3i", c["w"], c["h"], len(c["L"])))
    for rx, ry in c["L"]:
        b += struct.pack("<2i", s32(rx), s32(ry))
    b += struct.pack("<4i", *c["flags"])
    b += c["fconst"]
    b += struct.pack("<2f", c["sw"], c["sh"])
    b += struct.pack("<3i", c["fl0"], c["shx"], c["shy"])
    for r in c["recs"]:
        b += struct.pack("<12i", *[s32(v) for v in r])
    b += struct.pack("<2i", c["view"], c["nview"])
    b += struct.pack("<5i", *[s32(v) for v in c["obl"]]) + struct.pack("<5i", *[s32(v) for v in c["zoom"]])
    b += struct.pack("<i", c["trig"])
    for k, p in c["tq"]:
        b += struct.pack("<2i", k, p)
    b += struct.pack("<6i", *[s32(v) for v in c["res"]])
    b += struct.pack("<3i", c["dungeon"], c["config"], len(c["groups"]))
    for g in c["groups"]:
        b += struct.pack("<i", len(g)) + struct.pack("<%di" % len(g), *g)
    b += struct.pack("<i", c["look"]) + struct.pack("<5i", *c["lk"])
    b += struct.pack("<i", len(c["ops"]))
    for op, a, line in c["ops"]:
        b += struct.pack("<7i", op, *[s32(v) for v in a]) + line
    return bytes(b)


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    canary = "--canary" in sys.argv
    so, cases_bin = args[0], args[1]
    n = int(args[2]) if len(args) > 2 else 3000
    seed = int(args[3]) if len(args) > 3 else 100
    here = os.path.dirname(os.path.abspath(__file__))
    obb = os.path.join(here, "..", "..", "orig", "android", "assets", "main.obb")
    e = emu_core.Emu(so)
    cases, n_shipped = gen_cases(n, seed, obb)
    with tempfile.TemporaryDirectory() as td:
        cin, cout = os.path.join(td, "in.bin"), os.path.join(td, "out.bin")
        with open(cin, "wb") as f:
            for c in cases:
                f.write(pack_case(c))
        r = subprocess.run([cases_bin] + (["--canary"] if canary else []) + [cin, cout], capture_output=True, text=True)
        if r.returncode:
            print("emu_scroll: scroll_cases failed (%d): %s" % (r.returncode, r.stderr.strip()[-300:]))
            return 1
        port = open(cout, "rb").read()

    st = {"low": False, "ld": 0, "rl": 0, "ovf": 0, "ovk": 0}

    def h_low(uc, access, addr, size, value, _):
        st["low"] = True
        uc.emu_stop()
    e.uc.hook_add(UC_HOOK_MEM_READ, h_low, begin=0, end=0xFFF)
    seen = set()

    def h_cov(uc, addr, size, _):
        seen.add(addr)
    for lo, hi in RANGES.values():
        e.uc.hook_add(UC_HOOK_CODE, h_cov, begin=lo, end=hi - 1)

    def h_ld(m):
        st["ld"] += 1
        return 0

    def h_rl(m):
        st["rl"] += 1
        return 0

    def h_sprintf(m):
        st["ovf"] += 1
        name = m.cstr(m.arg(2))
        st["ovk"] = 24 if name == "oblique" else 33 if name == "map_zoom_end" else -1
        return 0
    e.hook(e.syms["_ZN10FieldClass11LoadMiniMapEv"], h_ld)
    e.hook(e.syms["_ZN10FieldClass14ReleaseMiniMapEv"], h_rl)
    e.hook(e.syms["_ZN9GameClass8_sprintfEPKcz"], h_sprintf)

    LTAB = e.alloc(MAXL * 0x28)
    RECS = e.alloc(MAXL * 0x30)
    FC = e.alloc(0x200)
    LINE = e.alloc(0x40)
    MAPS = e.alloc(0x2000)
    e.w64(G + 0x44C90, FC)
    pos, bad, per = 0, 0, {}
    for ci, c in enumerate(cases):
        nl = len(c["L"])
        e.w32(F + 0xDC18, c["w"])
        e.w32(F + 0xDC1C, c["h"])
        e.w32(F + 0xDC38, nl)
        e.w64(F + 0xDC40, LTAB)
        e.uc.mem_write(LTAB, bytes(MAXL * 0x28))
        for i, (rx, ry) in enumerate(c["L"]):
            e.w32(LTAB + 0x28 * i + 8, s32(rx))
            e.w32(LTAB + 0x28 * i + 12, s32(ry))
        fl = c["flags"]
        e.uc.mem_write(F + 0xDC30, bytes([fl[0]]))
        e.uc.mem_write(F + 0xDC32, bytes([fl[1], fl[2], fl[3]]))
        e.uc.mem_write(FC, c["fconst"])
        e.uc.mem_write(F + 0xC, struct.pack("<2f", c["sw"], c["sh"]))
        e.uc.mem_write(F + 0xDA78, bytes([c["fl0"]]))
        e.w32(F + 0xDA88, c["shx"])
        e.w32(F + 0xDA8C, c["shy"])
        e.w64(F + 0xDBA8, RECS)
        e.uc.mem_write(RECS, b"".join(struct.pack("<12i", *[s32(v) for v in r]) for r in c["recs"]).ljust(MAXL * 0x30, b"\0"))
        e.w32(F + 0xAF0, c["view"])
        e.w32(F + 0xAF4, c["nview"])
        e.uc.mem_write(F + 0xFA00, struct.pack("<10i", *[s32(v) for v in c["obl"] + c["zoom"]]))
        e.w32(F + 0xF2CC, c["trig"])
        e.uc.mem_write(F + 0xF2D0, b"".join(struct.pack("<2i", k, p) for k, p in c["tq"]))
        e.uc.mem_write(F + 0xF454, struct.pack("<6i", *[s32(v) for v in c["res"]]))
        e.w32(G + 0x25348, c["dungeon"])
        e.w32(G + 0x1A15C, c["config"])
        # GameClass+0x7bff4: group count, +0x7bff8 the counts, +0x7c000 the arrays of map data pointers.
        ng = len(c["groups"])
        cnt_a, arr_a = MAPS, MAPS + 0x40
        e.uc.mem_write(G + 0x7BFF4, struct.pack("<i", ng))
        e.uc.mem_write(G + 0x7BFF8, struct.pack("<Q", cnt_a))
        e.uc.mem_write(G + 0x7C000, struct.pack("<Q", arr_a))
        q = MAPS + 0x80
        for gi, g in enumerate(c["groups"]):
            e.w32(cnt_a + 4 * gi, len(g))
            ptrs = q
            q += 8 * max(1, len(g))
            for mi, mid in enumerate(g):
                e.w64(ptrs + 8 * mi, q)          # entry -> map data q
                e.w32(q + 4, mid)                # q +4 = the map number
                q += 0x20
            e.w64(arr_a + 8 * gi, ptrs)
        e.uc.mem_write(F + 0xC68, bytes(0xC8 * 64))
        e.w32(F + 0x9D78, c["look"])
        lk = F + 0xC68 + 0xC8 * c["look"]
        for off, v in zip((0x14, 0x34, 0x38, 0x54, 0x58), c["lk"]):
            e.w32(lk + off, v)
        case_bad = False
        for oi, (op, a, line) in enumerate(c["ops"]):
            st["ld"] = st["rl"] = st["ovf"] = st["ovk"] = 0
            st["low"] = False
            ret = 0
            if op == 30:
                e.w32(F + 0x9D78, a[0])
                ch = F + 0xC68 + 0xC8 * (a[0] & 63)
                e.w32(ch + 0x54, a[1])
                e.w32(ch + 0x58, a[2])
                e.w32(ch + 0x34, a[3])
                e.w32(ch + 0x38, a[4])
                e.uc.mem_write(F + 0xDA78, bytes([a[5] & 0xFF]))
                e.w32(F + 0xDA88, struct.unpack("b", line[0:1])[0])
                e.w32(F + 0xDA8C, struct.unpack("b", line[1:2])[0])
                e.uc.mem_write(F + 0xDC32, bytes([line[2]]))
                e.uc.mem_write(F + 0xDC34, bytes([line[3]]))
            elif op == 12:
                e.uc.mem_write(LINE, line.ljust(0x40, b"\0"))
                e.call(MOVESCRIPT, F, LINE, F + 0xF428)
            else:
                ret = e.call(FN[op], F, *[v & 0xFFFFFFFF for v in a[:5]]) & 0xFFFFFFFF
                ret = s32(ret) if op not in VOID else 0
                if op in (8, 17, 18, 20, 24, 28, 29):
                    ret &= 0xFF
            emu = [ret, st["ld"], st["rl"], st["ovf"], st["ovk"], e.r32(F + 0xAF0), e.r32(F + 0xAF4)]
            emu += list(struct.unpack("<10i", e.uc.mem_read(F + 0xFA00, 40)))
            emu += [e.r32(F + 0xF2CC)] + list(struct.unpack("<64i", e.uc.mem_read(F + 0xF2D0, 256)))
            emu += list(struct.unpack("<6i", e.uc.mem_read(F + 0xF454, 24)))
            rp = e.r64(F + 0xDBA8)
            recs = bytes(e.uc.mem_read(rp, nl * 0x30)) if (rp and nl > 0) else bytes(nl * 0x30)
            mine_o = list(struct.unpack("<%di" % NOUT, port[pos:pos + 4 * NOUT]))
            pos += 4 * NOUT
            mine_r = port[pos:pos + nl * 0x30]
            pos += nl * 0x30
            if op in (8, 17, 18, 20, 24, 28, 29):
                mine_o[0] &= 0xFF
            name = NAMES[op] + (" " + "%02x" % line[0] if op == 12 else "")
            t = per.setdefault(name + (" (shipped)" if c.get("real") and op == 12 else ""), [0, 0])
            t[0] += 1
            if st["low"] or mine_o != emu or mine_r != recs:
                t[1] += 1
                if not case_bad:
                    bad += 1
                case_bad = True
                if bad <= 6:
                    diff = [j for j in range(NOUT) if mine_o[j] != emu[j]][:6]
                    rd = [j for j in range(0, len(recs), 4) if mine_r[j:j + 4] != recs[j:j + 4]][:6]
                    print("emu_scroll: MISMATCH case %d op %d %s args %s line %s: low %s out %s (port %s emu %s) recs %s" %
                          (ci, oi, name, a, line[:6].hex(), st["low"], diff, [mine_o[j] for j in diff],
                           [emu[j] for j in diff], rd))
    for k in sorted(per):
        print("emu_scroll: %-32s %6d ops, %d mismatches" % (k, per[k][0], per[k][1]))
    miss = 0
    for name, (lo, hi) in RANGES.items():
        nins = (hi - lo) // 4
        got = sum(1 for a in range(lo, hi, 4) if a in seen)
        if not canary:
            print("emu_scroll: coverage %-28s %d/%d" % (name, got, nins))
        if got != nins:
            miss += 1
            if not canary:
                print("emu_scroll:   missed %s" % [hex(a) for a in range(lo, hi, 4) if a not in seen][:10])
    print("emu_scroll: %d cases (%d shipped lines), %d mismatches, %d ranges not full" % (len(cases), n_shipped, bad, miss))
    if canary:
        print("emu_scroll: canary %s" % ("caught" if bad else "NOT caught"))
        return 0 if bad else 1
    return 1 if bad or miss or n_shipped == 0 else 0


if __name__ == "__main__":
    sys.exit(main())
