#!/usr/bin/env python3
"""emu_load.py -- the text / map / event file loaders and the item table (Milestone 105, fs/rom_loaders.cpp).

Runs the original loaders under unicorn on the shipped files (served from main.obb) and compares everything they leave
in memory with the port (tools/parity/load_cases):
  LoadMessageData           system_message.dat in all 6 languages: the 13 string arrays and the help pairs;
  ReadStoryMessageData      msg<N>.dat of every scenario, 6 languages: texts and speakers (+ a missing file);
  LoadMapHeader / InitMapDataInfo  mpkh<N>.dat of every scenario (+ generated directories of every field width);
  ReadBuffPackAndHeaderMap  every map of every scenario: the bytes (+ ids that do not exist);
  LoadCommonEvent / LoadEventData  every map's event block: the headers, the line counts, every line's bytes;
  InitEventObserveTarget    the change bits of every map's events;
  LoadItemData              boot_data.dat: all 0x280 ITEM_DATA records, every byte but the two name pointers
                            (+ a generated table of more than 0x280 items).
Coverage: every instruction of RANGES must run (DEAD: the proven exceptions). Reads below 0x1000 fail.

usage: emu_load.py <libjniproxy.so> <main.obb> <load_cases> [percent of the maps] [--canary]
"""
import os
import random
import struct
import subprocess
import sys
import tempfile

from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ
from unicorn.arm64_const import UC_ARM64_REG_PC, UC_ARM64_REG_X1, UC_ARM64_REG_X6, UC_ARM64_REG_X7, UC_ARM64_REG_X8

import emu_core
import obb as obbmod

G = emu_core.GAME
F = G + 0x350D0
LANGS = 6
DEST = (0x4DE00, 0x44D88, 0x213E0, 0x34380, 0x343C8, 0x4DDD8, 0x343F0, 0x34418, 0x343A0, 0x1A008, 0x1A020, 0x4DE18, 0x1A038)
RANGES = {
    "LoadCommonEvent": (0x3AF2C0, 0x3AF3E8), "LoadEventData": (0x3BBA78, 0x3BBC84),
    "LoadMessageData": (0x3DCC58, 0x3DD0B8), "LoadMessageData_UTF8": (0x3DD804, 0x3DD954),
    "LoadItemData": (0x3DDBF4, 0x3DE088), "LoadMapHeader": (0x3E0710, 0x3E07D4),
    "ReadStoryMessageData": (0x3E07D4, 0x3E098C), "InitMapDataInfo": (0x3F22A4, 0x3F2644),
    "ReadBuffPackAndHeaderMap": (0x3F2864, 0x3F29C4), "InitEventObserveTarget": (0x3D61F4, 0x3D6334),
}
DEAD = {}


def dead(why, *addrs):
    for a in addrs:
        DEAD[a] = why


dead("__stack_chk_fail", 0x3BBC80, 0x3DD0B4, 0x3E07D0, 0x3E0988, 0x3F29C0)
# LoadItemData / LoadMessageData set the cursor to their own argument, already read from (a NULL faults earlier).
dead("cursor NULL after it was read through", 0x3DD020, 0x3DD024, *range(0x3DDFA0, 0x3DDFC0, 4))
# LoadMessageData_UTF8(NULL): its callers pass a loaded file. InitMapDataInfo(NULL): LoadMapHeader checks the file;
# then no pack is read, so the per-pack NULL exits never run with a NULL cursor.
dead("text NULL", 0x3DD868)
dead("data NULL", *range(0x3F23AC, 0x3F23C0, 4))
dead("LoadCommonEvent: LoadFile gave NULL after its bytes were read", *range(0x3AF3D4, 0x3AF3E8, 4))


class Original:
    def __init__(self, so, obb_path):
        e = self.e = emu_core.Emu(so)
        self.pack = obbmod.Obb(obb_path)
        self.missing = False
        self.cache = {}
        self.low = []
        S = e.syms

        def low(uc, access, addr, size, value, _):
            self.low.append((addr, uc.reg_read(UC_ARM64_REG_PC)))
        e.uc.hook_add(UC_HOOK_MEM_READ, low, begin=0, end=0xFFF)

        def load_file(emu):
            name = e.cstr(e.arg(1))
            if self.missing or name not in self.pack.files:
                e.uc.reg_write(UC_ARM64_REG_X1, 0)
                return 0
            if name not in self.cache:
                self.cache.clear()
                self.cache[name] = self.pack.read(name)
            d = self.cache[name]
            p = e.alloc(len(d) + 16, d + bytes(16))
            e.uc.reg_write(UC_ARM64_REG_X1, len(d))
            return p
        e.hook(S["_ZN14MtxFileManager8LoadFileEPKc"], load_file)
        for n in ("_ZN3App17releaseMemoryListEi", "_ZN3App17setMemoryListTypeEi", "_ZN3App19resetMemoryListTypeEv",
                  "_Z17setMemoryListTypei", "_Z19resetMemoryListTypev", "_ZN9GameClass8_sprintfEPKcz"):
            e.stub(n, 0)

        def fmt(emu):
            regs = [e.arg(3), e.arg(4), e.arg(5), e.uc.reg_read(UC_ARM64_REG_X6), e.uc.reg_read(UC_ARM64_REG_X7)]
            out = e.format_c(e.cstr(e.arg(2)), regs).encode("latin-1")[:max(0, e.arg(1) - 1)] + b"\0"
            e.uc.mem_write(e.arg(0), out)
            return len(out) - 1
        e.hook(0x3DCBB4, fmt)

        def strcmp(emu):
            a, b = e.cstr(e.arg(0)), e.cstr(e.arg(1))
            return 0 if a == b else 1
        e.hooks["strcmp"] = strcmp
        self.cov = set()
        for lo, hi in RANGES.values():
            e.uc.hook_add(UC_HOOK_CODE, lambda uc, a, sz, _: self.cov.add(a), begin=lo, end=hi - 1)
        self.base = e.heap

    def reset(self):  # (every loader allocates through _MALLOC, which zeroes)
        self.e.heap = self.base

    def text(self, p):
        e, out = self.e, bytearray()
        while True:
            b = bytes(e.uc.mem_read(p + len(out), 64))
            z = b.find(0)
            if z >= 0:
                return bytes(out + b[:z])
            out += b

    def array(self, at, n):
        p = self.e.r64(at)
        ptrs = struct.unpack("<%dQ" % n, self.e.uc.mem_read(p, 8 * n)) if n else ()
        return pack_list([self.text(q) for q in ptrs])

    def messages(self, lang):
        e = self.e
        self.reset()
        e.w32(G + 0xC, lang)
        e.call("_ZN9GameClass15LoadMessageDataEv", G)
        out = b""
        for d in DEST:
            out += struct.pack("<I", d) + self.array(G + d, e.r32(G + d + 0x10))
        n = e.r32(G + 0x4DE30)
        out += struct.pack("<ii", n, e.r32(G + 0x4DE34))
        if n:
            out += struct.pack("<%di" % (2 * n), *struct.unpack("<%dh" % (2 * n), e.uc.mem_read(e.r64(G + 0x4DE38), 4 * n)))
        return out

    def story(self, scen, lang, missing=False, keep=False):
        """`keep`: the last scenario's texts are still loaded (the function frees them)."""
        e = self.e
        if not keep:
            self.reset()
        e.w32(G + 0xC, lang)
        e.w32(G + 0x19FE0, scen)
        if not keep:
            for o in range(0x25358, 0x25380, 8):
                e.w64(G + o, 0)
        self.missing = missing
        ok = e.call("_ZN9GameClass20ReadStoryMessageDataEv", G) & 1
        self.missing = False
        if not ok:
            return struct.pack("<iii", 0, 0, 0)
        n = e.r32(G + 0x25368) // 2
        return struct.pack("<i", 1) + self.array(G + 0x25370, n) + self.array(G + 0x25378, n)

    def directory(self):
        e, B = self.e, G + 0x7BFE8
        w = struct.unpack("<4i", e.uc.mem_read(B, 16))
        out = struct.pack("<4i", *w)
        for p in range(w[3]):
            n = e.r32(e.r64(B + 0x10) + 4 * p)
            out += struct.pack("<i", n)
            rows = e.r64(e.r64(B + 0x18) + 8 * p)
            for i in range(max(0, n)):
                out += bytes(e.uc.mem_read(e.r64(rows + 8 * i), 16))
        return out

    def header(self, scen):
        e = self.e
        self.reset()
        e.uc.mem_write(G + 0x7BFE8, bytes(0x40))
        e.w32(G + 0x19FE0, scen)
        if e.call("_ZN9GameClass13LoadMapHeaderEv", G) & 1 != 1:
            raise SystemExit("emu_load: LoadMapHeader failed")
        self.base2 = e.heap
        return struct.pack("<i", 1) + self.directory()

    def synthetic(self, d):
        e = self.e  # (no heap reset: the function frees the last directory, and _FREE touches the freed blocks)
        p = e.alloc(len(d) + 16, d + bytes(16))
        e.call("_ZN9GameClass15InitMapDataInfoEPci", G, p, 0)
        return struct.pack("<i", 1) + self.directory()

    def map_bytes(self, i, n):
        e = self.e
        p = e.call("_ZN9GameClass24ReadBuffPackAndHeaderMapEi", G, i)
        return bytes(e.uc.mem_read(p, n)) if p else None

    def events(self, i):
        """LoadCommonEvent with the common map's id ([F+0xfbc0] + 0x8d, field_constant.dat) = i."""
        e = self.e
        c = e.alloc(0x100, bytes(0x100))
        e.uc.mem_write(c + 0x8D, struct.pack(">H", i & 0xFFFF))
        e.w64(F + 0xFBC0, c)
        e.call("_ZN10FieldClass15LoadCommonEventEv", F)
        n = e.r32(F + 0xF3F8)
        out = [struct.pack("<ii", 1, n)]
        cnt, hdr, lin = e.r64(F + 0xF400), e.r64(F + 0xF408), e.r64(F + 0xF410)
        for k in range(n):
            out.append(bytes(e.uc.mem_read(e.r64(hdr + 8 * k), 0x3F)))
            m = e.r32(cnt + 4 * k)
            out.append(struct.pack("<i", m))
            if m:
                q = struct.unpack("<%dQ" % m, e.uc.mem_read(e.r64(lin + 8 * k), 8 * m))
                # StringArray::create packs the lines {bytes, 0} one after the other: the next one gives the length.
                end = [b - a - 1 for a, b in zip(q, q[1:])]
                blob = bytes(e.uc.mem_read(q[0], q[-1] - q[0] + 256))
                last = self.last_len(blob[q[-1] - q[0]:])
                for a, ln in zip(q, end + [last]):
                    out.append(struct.pack("<i", ln) + blob[a - q[0]:a - q[0] + ln])
        # InitEventObserveTarget() on the same events (as the map's own, no common ones)
        e.uc.mem_write(F + 0xF3D8, struct.pack("<iiQ", n, 0, hdr))
        e.w32(F + 0xF3F8, 0)
        e.w32(F + 0xF494, 0)
        e.call("_ZN10FieldClass22InitEventObserveTargetEv", F)
        out.append(struct.pack("<i", e.r32(F + 0xF494)))
        return b"".join(out)

    def last_len(self, tail):
        return self.want_last.pop(0)  # (the last line has no successor: its length from the file, its bytes compared)


def pack_list(v):
    return struct.pack("<i", len(v)) + b"".join(struct.pack("<i", len(s)) + s for s in v)


def last_lengths(blob):
    """The length of every event's last line, from the map's bytes."""
    p = int.from_bytes(blob[:4], "big") + 4
    n, p, out = blob[p], p + 1, []
    for _ in range(n):
        m = int.from_bytes(blob[p + 0x3F:p + 0x41], "big", signed=True)
        p += 0x41
        for _k in range(m):
            ln = blob[p]
            p += 1 + ln
        if m > 0:
            out.append(ln)
    return out


def gen_dir(r):
    cw, iw, sw = (r.choice((1, 2, 4, 1, 2, 4, 3)) for _ in range(3))
    wid = {1: 1, 2: 2, 4: 4, 3: 0}
    val = lambda w, v: (v & ((1 << (8 * wid[w])) - 1)).to_bytes(wid[w], "big") if wid[w] else b""
    out = bytes(4) + bytes((cw, iw, sw))
    packs = r.randrange(0, 4)
    out += bytes((packs,))
    for _ in range(packs):
        n = r.choice((0, 1, 5, 20))
        out += val(cw, n)
        for _i in range(n if wid[cw] else 0):
            out += val(iw, r.randrange(-200, 40000)) + val(sw, r.choice((5, 200, 40000, -3)))
    return out


def gen_items(r, boot, n):
    """boot_data.dat with an item section of n records (ids 0x280.. are logged and skipped, ids past n unused)."""
    body = struct.pack(">h", n)
    for _ in range(n):
        a, b = r.randrange(4), r.randrange(4)
        body += bytes((a,)) + b"x" * a + bytes((b,)) + b"y" * b + bytes(r.getrandbits(8) for _ in range(0x36))
    d = bytearray(boot)
    struct.pack_into("<i", d, 0x14, len(d))
    return bytes(d) + body


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    canary = "--canary" in sys.argv
    so, obb_path, cases_bin = args[:3]
    pct = int(args[3]) if len(args) > 3 else 100
    o = Original(so, obb_path)
    e, pack = o.e, o.pack
    r = random.Random(105)
    reqs, want, names = [], [], []

    def ask(name, op, a, data, answer):
        reqs.append(struct.pack("<6i", op, *(list(a) + [0] * 4)[:4], len(data)) + data)
        want.append(answer)
        names.append(name)
    sysmsg = pack.read("system_message.dat")
    for lang in range(LANGS):
        ask("system text", 1, [lang], sysmsg, o.messages(lang))
    scens = [s for s in range(16) if "mpkh%d.dat" % s in pack.files]
    for s in scens:
        d = pack.read("msg%d.dat" % s)
        for lang in range(LANGS) if pct == 100 or s == 0 else (1,):
            ask("story text", 2, [lang], d, o.story(s, lang))
    ask("story text", 2, [1], d, o.story(scens[-1], 1, keep=True))
    ask("story text missing", 2, [1], b"", o.story(0, 1, missing=True))
    nmaps = 0
    for s in scens if not canary else []:
        hd = pack.read("mpkh%d.dat" % s)
        ans = o.header(s)
        ask("map directory", 3, [0], hd, ans)
        rows, p = [], 20
        for k in range(struct.unpack_from("<i", ans, 16)[0]):
            n = struct.unpack_from("<i", ans, p)[0]
            p += 4
            rows += [struct.unpack_from("<4i", ans, p + 16 * i) for i in range(n)]
            p += 16 * n
        e.heap = o.base2
        for i in (-1, 31999):
            if o.map_bytes(i, 0) is not None:
                raise SystemExit("emu_load: map %d exists" % i)
            ask("map entry", 7, [i], b"", struct.pack("<i", 0))
        for k, (pk, i, size, off) in enumerate(rows):
            if pct < 100 and k % (100 // pct):
                continue
            nmaps += 1
            blob = pack_read(pack, "mpk%d_%d.dat" % (s, pk))[off:off + size]
            got = o.map_bytes(i, size)
            first = next(x for x in rows if x[1] == i)
            ask("map entry", 7, [i], b"", struct.pack("<5i", 1, *first) if got == blob or first[3] != off else b"bytes differ")
            if first != (pk, i, size, off):
                continue
            o.want_last = last_lengths(blob)
            ask("map events", 4, [], blob, o.events(i))
            # (the pack stays in the BufferControl; the rest of the heap is free again when the pack changes)
            if e.heap > emu_core.HEAP + emu_core.HEAP_SIZE - 0x1800000:
                e.call("_ZN13BufferControl7ReleaseEv", G + 0x7C008)
                e.w64(G + 0x7C008, 0)
                e.heap = o.base2
        # the directory stays for the next scenario's InitMapDataInfo, which frees it
    for _ in range(0 if canary else 400):
        d = gen_dir(r)
        ask("generated directory", 3, [0], d, o.synthetic(d))
    if not canary:  # a map without events (none shipped): served in place of the first map's pack
        s0 = scens[0]
        o.header(s0)
        blob = struct.pack(">I", 3) + b"abc" + b"\0"
        o.cache = {"mpk%d_0.dat" % s0: blob + bytes(0x100000)}
        _id = struct.unpack("<4i", bytes(e.uc.mem_read(e.r64(e.r64(e.r64(G + 0x7C000))), 16)))[1]
        o.want_last = []
        ask("map events", 4, [], blob, o.events(_id))
        o.cache = {}
    for _ in range(100):  # the direct call: other language counts, no field
        langs, fields, n = r.randrange(1, 7), r.choice((0, 1, 2, 3)), r.choice((0, 1, 7))
        body = bytes(r.randrange(4)) + struct.pack(">h", n)
        off = len(body) - 2
        for _k in range(n * langs * fields):
            t = bytes(r.randrange(1, 256) for _ in range(r.randrange(12)))
            body += struct.pack(">h", len(t)) + t + b"\0"
        lang = r.randrange(langs)
        o.reset()
        p, sret = e.alloc(len(body) + 16, body + bytes(16)), e.alloc(0x20, bytes(0x20))
        e.uc.reg_write(UC_ARM64_REG_X8, sret)
        e.call("_ZN9GameClass20LoadMessageData_UTF8EPciiii", G, p, off, lang, fields, langs)
        ask("text table", 5, [off, lang, fields, langs], body, struct.pack("<i", 1) + o.array(sret, n * fields))
    ask("attribute flags", 8, [], b"", bytes(e.uc.mem_read(0x318954, 4 * 0x13)))
    boot = pack.read("boot_data.dat")
    for d in (boot, *[gen_items(r, boot, n) for n in (0x283, 0, 100, 101, 0x27F, 0x27E)]):
        o.reset()
        e.uc.mem_write(G + 0x25380, bytes(0x280 * 0x60))
        p = e.alloc(len(d) + 16, d + bytes(16))
        e.call("_ZN9GameClass12LoadItemDataEPc", G, p)
        ask("items", 6, [], d, bytes(e.uc.mem_read(G + 0x25380, 0x280 * 0x60)))
    with tempfile.TemporaryDirectory() as td:
        fin, fout = os.path.join(td, "i"), os.path.join(td, "o")
        with open(fin, "wb") as f:
            f.write(b"".join(reqs))
        rc = subprocess.run([cases_bin] + (["--canary"] if canary else []) + [fin, fout], capture_output=True, text=True)
        if rc.returncode:
            print("emu_load: load_cases failed (%d) %s" % (rc.returncode, rc.stderr[-300:]))
            return 1
        port = open(fout, "rb").read()
    p, bad, per = 0, 0, {}
    for k, (name, w) in enumerate(zip(names, want)):
        size = struct.unpack_from("<i", port, p)[0]
        mine = port[p + 4:p + 4 + size]
        p += 4 + size
        t = per.setdefault(name, [0, 0])
        t[0] += 1
        if name == "items":
            # +0x00 / +0x08: the name pointers (the Java-side text).
            diff = [(i, j) for i in range(0x280) for j in range(0x10, 0x60) if mine[i * 0x60 + j] != w[i * 0x60 + j]]
            same = not diff
        else:
            diff, same = [], mine == w
        if not same:
            t[1] += 1
            bad += 1
            if bad <= 8:
                d0 = next((i for i in range(min(len(mine), len(w))) if mine[i] != w[i]), -1)
                if os.environ.get("EMU_DBG"):
                    print(mine[:60].hex(), reqs[k][24:80].hex(), mine[d0 - 8:d0 + 24].hex(), w[d0 - 8:d0 + 24].hex())
                print("emu_load: MISMATCH %s #%d sizes %d/%d first %d %s" % (name, t[0], len(mine), len(w), d0, diff[:6]))
    miss = 0
    for name, (lo, hi) in RANGES.items():
        all_ = list(range(lo, hi, 4))
        lost = [a for a in all_ if a not in o.cov and a not in DEAD]
        miss += 1 if lost else 0
        if not canary:
            print("emu_load: coverage %-26s %d/%d%s" % (name, len(all_) - len(lost), len(all_), "" if not lost else
                                                         " missed " + " ".join("%x" % a for a in lost[:16])))
    for k, v in per.items():
        print("emu_load: %-20s %5d cases, %d mismatches" % (k, v[0], v[1]))
    if o.low:
        print("emu_load: reads below 0x1000: %s" % [(hex(a), hex(b)) for a, b in o.low[:4]])
        bad += 1
    print("emu_load: %d instructions in the ranges, %d maps" % (sum((b - a) // 4 for a, b in RANGES.values()), nmaps))
    print("emu_load: %d cases, %d mismatches, %d ranges not full" % (len(want), bad, miss))
    if canary:
        print("emu_load: canary %s" % ("caught" if bad else "NOT caught"))
        return 0 if bad else 1
    return 1 if bad or miss else 0


_packs = {}


def pack_read(pack, name):
    if name not in _packs:
        _packs.clear()
        _packs[name] = pack.read(name)
    return _packs[name]


if __name__ == "__main__":
    sys.exit(main())
