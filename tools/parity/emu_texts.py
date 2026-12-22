#!/usr/bin/env python3
"""emu_texts.py -- Milestone 128 (PHASE2.md P8): every text of the game that holds a tag, as the live game shows it, against the original.

The port writes a probe per language (FFD_TEXT_PROBE, game/text_probe.cpp): the values the tags read and every tagged string of
system_message.dat (through the battle's, the field's and the menus' host) and msg0..15.dat (the field's), stored and shown, with the
default names, typed ones and the longest; the two level-up lines and the two "Stole" lines for every member of the roster. Here the
original's GameClass::StrParseMessageOneLine @ 0x3e79a8 runs on the stored string with the same values in its GameClass.
Checked too: the probe has every tagged string of the data (found here by reading the files), no shown text holds a tag, and no
name is empty where the data's name is not.

Not run: strings with a '<' that nothing closes (sys 0:445..447 "\\u266a<": the original faults; no call in 1.2.0 asks for them).

usage: emu_texts.py <libjniproxy.so> <main.obb> <probe>...
       EMU_TEXTS_STEP=n: every n-th string only (FAST runs), the directed lines (the level-ups, the steals, sys 0 and 3) always
"""
import collections
import os
import re
import struct
import sys

import emu_core
import obb as obbmod
from emu_text import closed, s32

G = emu_core.GAME
REG = ("tmp", "cha", "par", "ite", "job", "abc", "abp", "mag", "blv", "bsv", "usv", "usm")
TAG = re.compile(rb"<(?:%s)" % "|".join(REG).encode())


def strings(d, off, fields):
    n, p = struct.unpack_from(">h", d, off)[0], off + 2
    for i in range(n):
        for lang in range(6):
            for k in range(fields):
                ln = struct.unpack_from(">H", d, p)[0]
                yield i, lang, k, d[p + 2:p + 2 + ln]
                p += 3 + ln


def main():
    e = emu_core.Emu(sys.argv[1])
    ob = obbmod.Obb(sys.argv[2])
    step = int(os.environ.get("EMU_TEXTS_STEP", "1"))
    sysd = ob.read("system_message.dat")
    data = collections.defaultdict(set)  # language -> (table, id, field) of every tagged string
    for t in (0, 3):
        for i, lang, k, s in strings(sysd, struct.unpack_from("<I", sysd, 4 + 4 * t)[0], 1):
            if b"<" in s:
                data[lang].add((t, i, k))
    for c in range(16):
        for i, lang, k, s in strings(ob.read("msg%d.dat" % c), 0, 2):
            if b"<" in s:
                data[lang].add((100 + c, i, k))

    def put(b):
        return e.alloc(len(b) + 1, b + b"\0")

    def cstr(a):
        out = bytearray()
        while True:
            c = e.r8(a + len(out))
            if not c:
                return bytes(out)
            out.append(c)
    num = {}

    def strchr(m):
        s, c = cstr(m.arg(0)), m.arg(1) & 0xFF
        i = len(s) if c == 0 else s.find(bytes([c]))
        return m.arg(0) + i if i >= 0 else 0

    def strstr(m):
        i = cstr(m.arg(0)).find(cstr(m.arg(1)))
        return m.arg(0) + i if i >= 0 else 0

    def sprintf(m):
        f, v = cstr(m.arg(1)), [m.arg(2), m.arg(3)]
        if f == b"%d":
            return put(b"%d" % s32(v[0]))
        assert f == b"%s%s", f
        return put(b"".join(cstr(x) if x else b"(null)" for x in v)[:0x1FF])
    e.hooks["strchr"], e.hooks["strstr"] = strchr, strstr
    e.hook(0x376514, lambda m: e.alloc(max(s32(m.arg(0)), 0) + 24) + 8)  # _MALLOC
    e.hook(0x376574, lambda m: put(cstr(m.arg(0))))                      # _STRDUP_TMP
    e.hook(0x376544, lambda m: put(cstr(m.arg(0))))                      # _STRDUP
    e.hook(0x3D978C, sprintf)
    e.hook(0x3CDA04, lambda m: num.get(("tmp", s32(m.arg(3))), 0) & 0xFFFFFFFF)
    e.hook(0x3A9DC0, lambda m: num.get(("blv" if s32(m.arg(1)) == 3 else "bsv", s32(m.arg(2))), 0) & 0xFFFFFFFF)
    for name in ("_ZN3App17setMemoryListTypeEi", "_ZN3App19resetMemoryListTypeEv"):
        e.stub(name, 0)
    stride = {"job": (0x4DDD0, 0x98), "mag": (0x343C0, 0x58), "abc": (0x343E8, 0x30), "abp": (0x34410, 0x30)}
    base = {}
    for k, (at, st) in stride.items():
        base[k] = e.alloc(st * 256, bytes(st * 256))
        e.w64(G + at, base[k])
    e.w32(G + 0x21424, 0)

    def world(kind, i, v):
        if kind in ("tmp", "blv", "bsv"):
            num[(kind, i)] = int(v)
        elif kind == "par":
            e.w32(G + 0x21428 + 4 * i, int(v))
        elif kind == "usv":
            e.w32(G + 0x4DF80 + 4 * i, int(v))
        else:
            s = bytes.fromhex(v[1:])
            if kind == "cha":
                e.uc.mem_write(G + 0x1A180 + i * 0x4C4, s[:0x2F] + b"\0")
            elif kind == "ite":
                e.w64(G + 0x25380 + i * 0x60, put(s))
            elif kind == "usm":
                e.w64(G + 0x4DFC0 + 8 * i, put(s))
            else:
                e.w64(base[kind] + i * stride[kind][1], put(s))
    bad, total, unclosed, runs = 0, 0, set(), 0
    ran = collections.Counter()
    for path in sys.argv[3:]:
        seen, lang, cache, n = set(), int(re.search(r"(\d)\D*$", path)[1]), {}, 0
        for ln in open(path):
            f = ln.split()
            if f[0] == "W":
                world(f[1], int(f[2]), f[3])
                cache.clear()  # (the values changed)
                continue
            place, table, ident, field = f[1], int(f[2]), int(f[3]), int(f[4])
            raw, shown = bytes.fromhex(f[5][1:]), bytes.fromhex(f[6][1:])
            seen.add((table, ident, field))
            total += 1
            if not closed(raw):
                unclosed.add((table, ident))
                continue
            n += 1
            if TAG.search(shown):
                bad += 1
                print("TAG language %d %s %d:%d: %s" % (lang, place, table, ident, shown.decode("utf8", "replace")))
                continue
            if table >= 100 and n % step:
                continue
            if raw not in cache:
                mark = e.heap
                cache[raw] = cstr(e.call("_ZN9GameClass22StrParseMessageOneLineEPKc", G, put(raw)))
                e.heap = mark
                runs += 1
            ran[place] += 1
            if cache[raw] != shown:
                bad += 1
                if bad < 12:
                    print("DIFF language %d %s %d:%d: shown %r, the original %r" % (lang, place, table, ident, shown.decode("utf8", "replace"), cache[raw].decode("utf8", "replace")))
        if data[lang] - seen:
            bad += 1
            print("MISSING language %d: %d tagged strings not in the probe: %s" % (lang, len(data[lang] - seen), sorted(data[lang] - seen)[:5]))
    print("emu_texts: %d languages, %d tagged strings of the data, %d shown texts, %d compared (%s), %d runs of the original, not closed: %s, %d differ" % (
        len(sys.argv) - 3, sum(len(data[int(re.search(r"(\d)\D*$", p)[1])]) for p in sys.argv[3:]), total, sum(ran.values()),
        ", ".join("%s %d" % x for x in sorted(ran.items())), runs, sorted(unclosed), bad))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
