#!/usr/bin/env python3
"""emu_mapchg.py -- MoveScript MAP_WRITE (0x2f) / MAP_FLAGS_CHANGE (0x64) parity (Milestone 98, playtest bug B5).

Runs the original FieldClass::MoveScript @ 0x3d292c under unicorn on a generated map (layer records FieldClass+0xdc40,
width / height +0xdc18 / +0xdc1c, layer count +0xdc38), map flags (+0xdc28 word, +0xdc2c word, +0xdc30..+0xdc35
bytes), work variables (+0xe9ac) and a MAP_WRITE / MAP_FLAGS_CHANGE line, then calls IsEventStartEnabled, and
compares every layer's rates (+0x08 / +0x0c), chips and attribute bytes, the flag words, the parameter words +0xf46c
and IsEventStartEnabled with the port (tools/parity/mapchg_cases, game/field_charscript.cpp).

Cases: a seeded random stream plus directed cases -- every MAP_WRITE / MAP_FLAGS_CHANGE line of the shipped event
scripts (all scenarios, from main.obb), applied to a map large enough for its cells, and one case per flag bit.
Coverage: every instruction of the ranges below must run. Reads below 0x1000 fail the run.

usage: emu_mapchg.py <libjniproxy.so> <mapchg_cases> [cases] [seed] [--canary]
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

G = emu_core.GAME
F = G + 0x350D0
MOVESCRIPT, ISEVSTART = 0x3D292C, 0x3D2260
RANGES = {
    "MoveScript prologue": (0x3D292C, 0x3D2990),
    "MoveScript MAP_WRITE": (0x3D3914, 0x3D3A48),
    "MoveScript MAP_FLAGS_CHANGE": (0x3D40E4, 0x3D429C),
    "MoveScript epilogue": (0x3D58A8, 0x3D58CC),
    "IsMapFlags": (0x3B63D8, 0x3B63EC),
    "IsLayerEnable": (0x3B63EC, 0x3B6428),
    "IsLayerAttributeEnable": (0x3B6428, 0x3B6464),
    "IsEventStartEnabled": (0x3D2260, 0x3D2274),
}
MAXW, MAXL = 128, 4
PLANT = 0x5A5A5A5A


def s16be(v):
    return struct.pack(">h", ((v + 0x8000) & 0xFFFF) - 0x8000)


def obb_files(obb):
    """main.obb's entries by name (FFDL directory, every byte after the magic XORed with 0x14; obb_archive.h)."""
    f = open(obb, "rb").read()

    def x(b):
        return bytes(c ^ 0x14 for c in b)

    def u32(o):
        return struct.unpack("<I", x(f[o:o + 4]))[0]
    cnt = u32(8)
    offs = [u32(12 + 4 * i) for i in range(cnt + 1)]
    b0 = offs[0]
    names, n = u32(b0 + 8), u32(b0 + 16)
    out = {}
    for i in range(n):
        ent = b0 + 20 + 24 * i
        no, sz, blk = u32(ent), u32(ent + 4), u32(ent + 12)
        off = struct.unpack("<Q", x(f[ent + 16:ent + 24]))[0]
        p = b0 + names + no
        ln = f[p] ^ 0x14
        name = x(f[p + 1:p + 1 + ln]).decode()
        if name.startswith("mpk"):
            a = offs[blk] + off
            out[name] = x(f[a:a + sz])
    return out


def real_lines(obb):
    """Every 0x2f / 0x64 line of mpkh<s>.dat's maps (the evdump layout, ~/ffd-notes/evdump.py)."""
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
                        if line and line[0] in (0x2F, 0x64):
                            out.append(bytes(line))
    return sorted(set(out))


def gen_cases(n, seed, obb_dir):
    rng = random.Random(seed)
    cases = []

    def layers_for(w, h, nl, rnd=True):
        ls = []
        for _ in range(nl):
            cells = w * h
            ls.append(dict(chips=rng.choice((1, 1, 1, 0)), attr=rng.choice((1, 1, 0)),
                           rx=rng.choice((0, 8, 16, rng.randrange(-5, 300))), ry=rng.choice((0, 8, 16, rng.randrange(300))),
                           c=[rng.getrandbits(16) if rnd else 0 for _ in range(cells)],
                           a=bytes(rng.getrandbits(8) if rnd else 0 for _ in range(cells))))
        return ls

    def flags():
        return [rng.choice((0, rng.getrandbits(14), rng.getrandbits(32) - 2**31)), rng.choice((0, 1, rng.getrandbits(8))),
                *[rng.choice((0, 1, rng.getrandbits(8))) for _ in range(6)]]

    def vars_():
        return [rng.choice((0, 1, rng.randrange(-40, 600), rng.getrandbits(32) - 2**31)) for _ in range(256)]

    def write_line(w, h, nl, vs, layer=None, value=None):
        cw, ch = rng.choice((0, 1, 1, 2, 3, 4)), rng.choice((0, 1, 1, 2, 3))
        mask = rng.getrandbits(4) if rng.random() < 0.4 else 0
        mask |= rng.choice((0, 0, 0xF0, 0x30))
        if layer is None:
            layer = rng.choice((-1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 11, -4, rng.randrange(-300, 300)))
        x = rng.randrange(0, max(1, w - cw + 1))
        y = rng.randrange(0, max(1, h - ch + 1))
        if value is None:
            value = rng.choice((0, 331, 0x92, rng.getrandbits(16), rng.randrange(-200, 200)))
        vals = [layer, x, y, value]
        shorts = []
        for i, v in enumerate(vals):
            if (mask >> i) & 1:
                idx = rng.randrange(256)
                while idx in [s for s, _ in shorts]:
                    idx = rng.randrange(256)
                shorts.append((idx, v))
            else:
                shorts.append((None, v))
        # resolve variable slots (distinct indexes so they do not clobber each other)
        body = bytearray([0x2F, cw, ch, rng.getrandbits(8), mask])
        for i, (idx, v) in enumerate(shorts):
            if idx is not None:
                vs[idx] = v
                body += s16be(idx)
            else:
                body += s16be(v)
        return bytes(body)

    def flags_line(nl):
        mask = rng.choice((1, 0x20, 0x40, 0x200, 0x50, 0x140, 0x10, 0x80, 1 << rng.randrange(10),
                           rng.getrandbits(10), rng.getrandbits(16)))
        if nl < 2:
            mask &= ~0x4  # bit 2 (flag 0x40) stores into layer 1's record
        if nl < 1:
            mask &= ~0xA  # bits 1 / 3 (flags 0x10 / 0x20) store into layer 0's record
        value = rng.choice((0, 0xFFFF, rng.getrandbits(16), 1 << rng.choice((2, 4, 5, 6, 7, 8, 9, 11, 12, 13))))
        return bytes([0x64]) + s16be(mask) + s16be(value)

    # Directed: one case per MAP_FLAGS_CHANGE table bit, set and clear, on a 2-layer map.
    for bit in range(10):
        for val in (0, 0xFFFF):
            w, h = 4, 4
            cases.append(dict(w=w, h=h, L=layers_for(w, h, 2), f=flags(), v=vars_(),
                              line=bytes([0x64]) + s16be(1 << bit) + s16be(val)))
    # Directed: every shipped line (its variables pointed at in-range cells). A line whose cells lie outside a
    # MAXW x MAXW map is listed (skipped) -- none in 1.2.0 (the widest write is x 118).
    skipped = []
    for line in real_lines(obb_dir):
        vs = vars_()
        if line[0] == 0x2F:
            mask = line[4]
            vals = [struct.unpack(">h", line[5 + 2 * i:7 + 2 * i])[0] for i in range(4)]
            for i in range(4):
                if (mask >> i) & 1:
                    idx = vals[i] & 0xFF if 0 <= vals[i] < 256 else None
                    if idx is None:
                        break
                    vs[idx] = (rng.randrange(0, 3) if i == 0 else (rng.randrange(0, 40) if i < 3 else 331))
                    vals[i] = vs[idx]
            w = max(8, min(MAXW, vals[1] + line[1] + 2)) if vals[1] >= 0 else 8
            h = max(8, min(MAXW, vals[2] + line[2] + 2)) if vals[2] >= 0 else 8
            if vals[1] + line[1] > MAXW or vals[2] + line[2] > MAXW or vals[1] < 0 or vals[2] < 0:
                skipped.append(line.hex())
                continue
            cases.append(dict(w=w, h=h, L=layers_for(w, h, 4, rnd=False), f=flags(), v=vs, line=line, real=True))
        else:
            cases.append(dict(w=6, h=6, L=layers_for(6, 6, 4), f=flags(), v=vs, line=line, real=True))
    if skipped:
        print("emu_mapchg: shipped lines skipped (cells beyond %d): %s" % (MAXW, skipped))
    # Random stream.
    for _ in range(n):
        w, h = rng.randrange(1, 25), rng.randrange(1, 25)
        nl = rng.choice((0, 1, 2, 3, 3, 4, 4))
        vs = vars_()
        line = write_line(w, h, nl, vs) if rng.random() < 0.6 else flags_line(nl)
        cases.append(dict(w=w, h=h, L=layers_for(w, h, nl), f=flags(), v=vs, line=line))
    return cases


def pack_case(c):
    b = bytearray(struct.pack("<3i", c["w"], c["h"], len(c["L"])))
    for L in c["L"]:
        b += struct.pack("<4i", L["chips"], L["attr"], L["rx"], L["ry"])
        b += struct.pack("<%dH" % len(L["c"]), *L["c"]) + L["a"]
    b += struct.pack("<8i", *c["f"])
    b += struct.pack("<256i", *[((v + 2**31) % 2**32) - 2**31 for v in c["v"]])
    b += c["line"].ljust(64, b"\0")
    return bytes(b)


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    canary = "--canary" in sys.argv
    so, cases_bin = args[0], args[1]
    n = int(args[2]) if len(args) > 2 else 3000
    seed = int(args[3]) if len(args) > 3 else 98
    here = os.path.dirname(os.path.abspath(__file__))
    obb_dir = os.path.join(here, "..", "..", "orig", "android", "assets", "main.obb")
    e = emu_core.Emu(so)
    cases = gen_cases(n, seed, obb_dir)
    n_real = sum(1 for c in cases if c.get("real"))
    with tempfile.TemporaryDirectory() as td:
        cin, cout = os.path.join(td, "in.bin"), os.path.join(td, "out.bin")
        with open(cin, "wb") as f:
            for c in cases:
                f.write(pack_case(c))
        r = subprocess.run([cases_bin] + (["--canary"] if canary else []) + [cin, cout], capture_output=True, text=True)
        if r.returncode:
            print("emu_mapchg: mapchg_cases failed (%d): %s" % (r.returncode, r.stderr.strip()[-300:]))
            return 1
        port = open(cout, "rb").read()

    st = {"low": False}

    def h_low(uc, access, addr, size, value, _):
        st["low"] = True
        uc.emu_stop()
    e.uc.hook_add(UC_HOOK_MEM_READ, h_low, begin=0, end=0xFFF)
    seen = set()

    def h_cov(uc, addr, size, _):
        seen.add(addr)
    for lo, hi in RANGES.values():
        e.uc.hook_add(UC_HOOK_CODE, h_cov, begin=lo, end=hi - 1)

    LREC = e.alloc(MAXL * 0x28)
    CHIPS = [e.alloc(MAXW * MAXW * 2) for _ in range(MAXL)]
    ATTR = [e.alloc(MAXW * MAXW) for _ in range(MAXL)]
    LINE = e.alloc(0x40)
    pos, bad, per = 0, 0, {}
    for ci, c in enumerate(cases):
        w, h, nl = c["w"], c["h"], len(c["L"])
        cells = w * h
        e.w32(F + 0xDC18, w)
        e.w32(F + 0xDC1C, h)
        e.w32(F + 0xDC38, nl)
        e.w64(F + 0xDC40, LREC if nl else 0)
        e.uc.mem_write(LREC, bytes(MAXL * 0x28))
        for i, L in enumerate(c["L"]):
            rec = LREC + 0x28 * i
            e.uc.mem_write(rec, bytes([L["chips"], 0, L["attr"], 0, 0]))
            e.w32(rec + 8, L["rx"])
            e.w32(rec + 12, L["ry"])
            e.w64(rec + 0x10, CHIPS[i])
            e.w64(rec + 0x20, ATTR[i])
            e.uc.mem_write(CHIPS[i], struct.pack("<%dH" % cells, *L["c"]))
            e.uc.mem_write(ATTR[i], L["a"])
        f = c["f"]
        e.w32(F + 0xDC28, f[0])
        e.w32(F + 0xDC2C, f[1])
        e.uc.mem_write(F + 0xDC30, bytes(v & 0xFF for v in f[2:8]))
        e.uc.mem_write(F + 0xE9AC, struct.pack("<256i", *[((v + 2**31) % 2**32) - 2**31 for v in c["v"]]))
        e.uc.mem_write(F + 0xF46C, struct.pack("<10I", *[PLANT] * 10))
        e.uc.mem_write(LINE, c["line"].ljust(64, b"\0"))
        st["low"] = False
        e.call(MOVESCRIPT, F, LINE, F + 0xF428)
        start_ok = e.call(ISEVSTART, F) & 1
        emu = bytearray()
        for i in range(nl):
            rec = LREC + 0x28 * i
            emu += bytes(e.uc.mem_read(rec + 8, 8))
            emu += bytes(e.uc.mem_read(CHIPS[i], cells * 2))
            emu += bytes(e.uc.mem_read(ATTR[i], cells))
        fl = [e.r32(F + 0xDC28), e.r32(F + 0xDC2C)] + list(e.uc.mem_read(F + 0xDC30, 6))
        emu += struct.pack("<8i", *fl)
        emu += bytes(e.uc.mem_read(F + 0xF46C, 40))
        size = len(emu)
        mine = port[pos:pos + size]
        pos += size
        # IsEventStartEnabled: the port's answer from its flags (byte +0xdc35 == 0).
        port_start = 1 if mine[size - 40 - 4] == 0 else 0
        kind = "MAP_WRITE" if c["line"][0] == 0x2F else "MAP_FLAGS_CHANGE"
        t = per.setdefault(kind + (" (shipped)" if c.get("real") else ""), [0, 0])
        t[0] += 1
        if st["low"] or mine != bytes(emu) or port_start != start_ok:
            t[1] += 1
            bad += 1
            if bad <= 6:
                diff = [j for j in range(size) if j >= len(mine) or mine[j] != emu[j]][:8]
                print("emu_mapchg: MISMATCH case %d %s line %s: low %s bytes %s start %d/%d" %
                      (ci, kind, c["line"][:13].hex(), st["low"], diff, port_start, start_ok))
    for k in sorted(per):
        print("emu_mapchg: %-28s %5d cases, %d mismatches" % (k, per[k][0], per[k][1]))
    miss = 0
    for name, (lo, hi) in RANGES.items():
        nins = (hi - lo) // 4
        got = sum(1 for a in range(lo, hi, 4) if a in seen)
        if not canary:
            print("emu_mapchg: coverage %-28s %d/%d" % (name, got, nins))
        if got != nins:
            miss += 1
            if not canary:
                print("emu_mapchg:   missed %s" % [hex(a) for a in range(lo, hi, 4) if a not in seen][:10])
    print("emu_mapchg: %d cases (%d shipped lines), %d mismatches, %d ranges not full" % (len(cases), n_real, bad, miss))
    if canary:
        print("emu_mapchg: canary %s" % ("caught" if bad else "NOT caught"))
        return 0 if bad else 1
    return 1 if bad or miss or n_real == 0 else 0


if __name__ == "__main__":
    sys.exit(main())
