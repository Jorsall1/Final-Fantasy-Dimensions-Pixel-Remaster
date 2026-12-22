#!/usr/bin/env python3
"""emu_text.py -- the message text parser's parity (game/text_parse.cpp, Milestone 66).

Runs the original GameClass text functions under unicorn and the port (tools/parity/text_cases) on the
same cases and compares the return value, the strings produced (NULL kept apart from "") and the
GetReferenceVariable / BSC_GetValue calls in order:

   1 GameClass::StrParseMessageOneLine(char const *)          @ 0x3e79a8
   2 GameClass::StrParseMessage(char const *, int, char const **) @ 0x3ec1dc
   3 GameClass::StrParseMessage(char const *, char const **)  @ 0x3ec1d0
   4 GameClass::StrParseLine(char const *, int)               @ 0x3ec588
   5 GameClass::StrParseWords(char const *, int)              @ 0x3ec304
   6 GameClass::StrGetTagEnd(char const *, int)               @ 0x3ec460
   7 GameClass::StrParseRegular(char const *)                 @ 0x3eba9c
   8 GameClass::StrRegularToType(char const *)                @ 0x3ebb50
   9 GameClass::StrRegularToIndex(char const *, int)          @ 0x3ebd48
  10 GameClass::StrGetRegularName(int, int)                   @ 0x3ebdd8
  11 GameClass::StrGetLineCount(char const *)                 @ 0x3ec00c
  12 GameClass::StrGetLineCount(char const *, int)            @ 0x3ec08c
  13 GameClass::StrGetLineBreak(char const *, int, char const *) @ 0x3ec10c
  14 ATOI(char const *)                                        @ 0x382328
  15 GameClass::GetSystemMessage(int)                         @ 0x3e0f00
  16 FieldClass::GetMessageData(int)                          @ 0x3bddbc
  17 FieldClass::GetMessageData(int, int)                     @ 0x3bddd8
  18 FieldClass::GetMessageNameData(int, int)                 @ 0x3bde04

The C runtime the functions call is served in Python: strlen / memcpy (emu_core), strchr / strstr,
_MALLOC (8 bytes of slack before each block: StrParseRegular's empty word stores buf[-1]), _STRDUP /
_STRDUP_TMP (copies), GameClass::_sprintf ("%s%s" / "%d" as bionic, NULL as "(null)"; 0x200 bytes or
more is the original's __vsprintf_chk abort and fails the case). FieldClass::GetReferenceVariable and
BattleClass::BSC_GetValue are hooked (formula() values, recorded). The GameClass tables the tags read
(the roster names, the party table, items, jobs, commands, passives, magic, usv / usm) are generated
and written into the emulator's GameClass; text_cases gets the same tables.

Strings: generated (plain text, tags of all 12 names and junk words, nesting through <usvN>, stray '>',
newlines, UTF-8), plus every real system_message.dat / msg*.dat string that contains '<' (all 6
languages). Real strings with a '<' that has no '>' after it are dropped (the original's StrParseWords
copies (size_t)-start bytes there and faults) and counted.

Not run: 0x3ebf7c..0x3ebf98 (the inlined GetItemData error for <ite n> with n >= 0x280: the original
runs on into CalcStrLineCount; no data string has an <ite> tag), 0x3ec4d4 (StrGetTagEnd's '<' depth
wrapping to 0: 2^32 - 1 '<' in a string whose length is an int), 0x3ec584 / 0x3ec1cc / 0x3ec300 /
0x3ec750 (__stack_chk_fail).
usage: emu_text.py <libjniproxy.so> <main.obb> <text_cases> [cases] [seed]
EMU_OPS=a,b runs only those ops; EMU_CANARY=1 runs the port's canary (must mismatch); EMU_MISSING=1;
EMU_DBG=1 prints each case before the original runs.
"""
import os
import random
import struct
import subprocess
import sys
import tempfile

import emu_core
import obb as obbmod

G = emu_core.GAME
F = G + 0x350D0          # FieldClass
BCLASS = G + 0x44D80     # BattleClass (StrGetRegularName's BSC_GetValue this)
NAMES = {1: "StrParseMessageOneLine", 2: "StrParseMessage", 3: "StrParseMessage0", 4: "StrParseLine",
         5: "StrParseWords", 6: "StrGetTagEnd", 7: "StrParseRegular", 8: "StrRegularToType",
         9: "StrRegularToIndex", 10: "StrGetRegularName", 11: "StrGetLineCount", 12: "StrGetLineCountAt",
         13: "StrGetLineBreak", 14: "ATOI", 15: "GetSystemMessage", 16: "GetMessageData",
         17: "GetMessageData2", 18: "GetMessageNameData"}
SYM = {1: "_ZN9GameClass22StrParseMessageOneLineEPKc", 2: "_ZN9GameClass15StrParseMessageEPKciPS1_",
       3: "_ZN9GameClass15StrParseMessageEPKcPS1_", 4: "_ZN9GameClass12StrParseLineEPKci",
       5: "_ZN9GameClass13StrParseWordsEPKci", 6: "_ZN9GameClass12StrGetTagEndEPKci",
       7: "_ZN9GameClass15StrParseRegularEPKc", 8: "_ZN9GameClass16StrRegularToTypeEPKc",
       9: "_ZN9GameClass17StrRegularToIndexEPKci", 10: "_ZN9GameClass17StrGetRegularNameEii",
       11: "_ZN9GameClass15StrGetLineCountEPKc", 12: "_ZN9GameClass15StrGetLineCountEPKci",
       13: "_ZN9GameClass15StrGetLineBreakEPKciS1_", 14: "_Z4ATOIPKc",
       15: "_ZN9GameClass16GetSystemMessageEi", 16: "_ZN10FieldClass14GetMessageDataEi",
       17: "_ZN10FieldClass14GetMessageDataEii", 18: "_ZN10FieldClass18GetMessageNameDataEii"}
RANGES = {"StrParseMessageOneLine": (0x3E79A8, 0x3E7B1C), "StrParseMessage": (0x3EC1DC, 0x3EC304),
          "StrParseMessage0": (0x3EC1D0, 0x3EC1DC), "StrParseLine": (0x3EC588, 0x3EC754),
          "StrParseWords": (0x3EC304, 0x3EC460), "StrGetTagEnd": (0x3EC460, 0x3EC588),
          "StrParseRegular": (0x3EBA9C, 0x3EBB50), "StrRegularToType": (0x3EBB50, 0x3EBD48),
          "StrRegularToIndex": (0x3EBD48, 0x3EBDD8), "StrGetRegularName": (0x3EBDD8, 0x3EBF9C),
          "StrGetLineCount": (0x3EC00C, 0x3EC08C), "StrGetLineCountAt": (0x3EC08C, 0x3EC10C),
          "StrGetLineBreak": (0x3EC10C, 0x3EC1D0), "ATOI": (0x382328, 0x382370),
          "GetSystemMessage": (0x3E0F00, 0x3E0F14), "GetMessageData": (0x3BDDBC, 0x3BDDD8),
          "GetMessageData2": (0x3BDDD8, 0x3BDE04), "GetMessageNameData": (0x3BDE04, 0x3BDE30)}
WEIGHT = {1: 8, 2: 3, 3: 1, 4: 3, 5: 3, 6: 2, 7: 2, 8: 1, 9: 1, 10: 3, 11: 1, 12: 1, 13: 2, 14: 1, 15: 1,
          16: 1, 17: 1, 18: 1}
REG = ["tmp", "cha", "par", "ite", "job", "abc", "abp", "mag", "blv", "bsv", "usv", "usm"]
# Index ranges inside the generated tables (the tables are this size).
NMEM, NITEM, NTAB, NUSV, NUSM = 24, 0x280, 40, 16, 16


def s32(v):
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v >> 31 else v


def formula(kind, typ, n):
    u = n & 0xFFFFFFFF
    if u % 5 == 4:
        return s32(u * 0x9E3779B1 + (typ & 0xFFFFFFFF) * 0x85EBCA6B + kind)
    return s32(((u * 7 + (typ & 0xFFFFFFFF) * 3 + kind) & 0xFFFFFFFF) % 16)


def real_strings(ob):
    """Every string in system_message.dat and msg0..15.dat that contains '<' (raw bytes)."""
    out = []

    def walk(d, lo, hi):
        if hi - lo < 2:
            return
        p = lo + 2
        while p + 3 <= hi:
            n = (d[p] << 8) | d[p + 1]
            if p + 3 + n > hi or d[p + 2 + n] != 0:
                break
            s = bytes(d[p + 2:p + 2 + n])
            if b"<" in s:
                out.append(s)
            p += 3 + n
    d = ob.read("system_message.dat")
    cnt = struct.unpack_from("<I", d, 0)[0]
    offs = list(struct.unpack_from("<%dI" % cnt, d, 4)) + [len(d)]
    for t in range(cnt):
        walk(d, offs[t], offs[t + 1])
    for i in range(16):
        try:
            m = ob.read("msg%d.dat" % i)
        except Exception:
            continue
        walk(m, 0, len(m))
    return out


def closed(s):
    """Every '<' has a '>' after it (else the original faults)."""
    for i, c in enumerate(s):
        if c == 0x3C and b">" not in s[i + 1:]:
            return False
    return True


def main():
    so, obb_path, cases_bin = sys.argv[1:4]
    n_cases = int(sys.argv[4]) if len(sys.argv) > 4 else 6000
    seed = int(sys.argv[5]) if len(sys.argv) > 5 else 66
    e = emu_core.Emu(so)
    ob = obbmod.Obb(obb_path)
    reals = real_strings(ob)
    keep_real = [s for s in reals if closed(s) and len(s) <= 300]
    print("emu_text: %d real strings with '<' (%d dropped: %d unclosed '<', %d longer than 300 bytes)" % (
        len(reals), len(reals) - len(keep_real), sum(1 for s in reals if not closed(s)),
        sum(1 for s in reals if closed(s) and len(s) > 300)))
    with tempfile.TemporaryDirectory() as td:
        return run(e, cases_bin, keep_real, td, n_cases, seed)


def run(e, cases_bin, reals, td, n_cases, seed):
    sy = e.syms
    rng0 = random.Random(seed)
    st = {"calls": [], "abort": False}

    def cstr_b(a):
        out = bytearray()
        while True:
            c = e.r8(a + len(out))
            if not c:
                return bytes(out)
            out.append(c)

    def put(b):
        return e.alloc(len(b) + 1, b + b"\0")

    # -- the C runtime
    def h_strchr(m):
        a, c = m.arg(0), m.arg(1) & 0xFF
        s = cstr_b(a)
        if c == 0:
            return a + len(s)
        i = s.find(bytes([c]))
        return a + i if i >= 0 else 0

    def h_strstr(m):
        a, nd = cstr_b(m.arg(0)), cstr_b(m.arg(1))
        i = a.find(nd)
        return m.arg(0) + i if i >= 0 else 0
    e.hooks["strchr"] = h_strchr
    e.hooks["strstr"] = h_strstr

    def h_malloc(m):
        n = s32(m.arg(0))
        return e.alloc(max(n, 0) + 24) + 8

    def h_dup(m):
        return put(cstr_b(m.arg(0)))

    def fmt(f, regs):
        out, it, i = bytearray(), iter(regs), 0
        while i < len(f):
            if f[i] == 0x25 and i + 1 < len(f):
                k = f[i + 1]
                v = next(it)
                if k == 0x73:  # %s
                    out += cstr_b(v) if v else b"(null)"
                elif k == 0x64:  # %d
                    out += str(s32(v)).encode()
                else:
                    raise RuntimeError("emu_text: unexpected format %r" % f)
                i += 2
            else:
                out.append(f[i])
                i += 1
        return bytes(out)

    def h_sprintf(m):
        s = fmt(cstr_b(m.arg(1)), [m.arg(2), m.arg(3), m.arg(4)])
        if len(s) >= 0x200:
            st["abort"] = True
            s = s[:0x1FF]
        return put(s)

    def h_refvar(m):  # FieldClass::GetReferenceVariable(this, 0, 2, n)
        if m.arg(0) != F or m.arg(1) != 0:
            st["abort"] = True
        st["calls"] += [1, s32(m.arg(2)), s32(m.arg(3))]
        return formula(1, s32(m.arg(2)), s32(m.arg(3))) & 0xFFFFFFFF

    def h_bsc(m):
        if m.arg(0) != BCLASS:
            st["abort"] = True
        st["calls"] += [2, s32(m.arg(1)), s32(m.arg(2))]
        return formula(2, s32(m.arg(1)), s32(m.arg(2))) & 0xFFFFFFFF
    e.hook(0x376514, h_malloc)
    e.hook(0x376574, h_dup)       # _STRDUP_TMP
    e.hook(0x376544, h_dup)       # _STRDUP
    e.hook(0x3D978C, h_sprintf)   # GameClass::_sprintf
    e.hook(0x3CDA04, h_refvar)
    e.hook(0x3A9DC0, h_bsc)
    for name in ("_ZN3App17setMemoryListTypeEi", "_ZN3App19resetMemoryListTypeEv"):
        e.stub(name, 0)

    # -- the world
    letters = b"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ .,!?'-"
    utf8 = ["é".encode(), "à".encode(), "ソ".encode(), "ル".encode(), "가".encode(),
            "中".encode()]

    def name(rng, null_ok=True):
        r = rng.random()
        if null_ok and r < 0.05:
            return None
        if r < 0.1:
            return b""
        s = bytearray()
        for _ in range(rng.randrange(1, 11)):
            s += rng.choice(utf8) if rng.random() < 0.1 else bytes([rng.choice(letters)])
        return bytes(s)
    party = rng0.randrange(3)
    party_words = [rng0.randrange(NMEM) for _ in range(64)]
    # (small: real strings nest <ite<usv15>> / <cha<usvN>>, and the tables are 16+ long)
    usv = [rng0.randrange(16) for _ in range(NUSV)]
    members = [name(rng0, False) for _ in range(NMEM)]
    items = [name(rng0) for _ in range(NITEM)]
    jobs, cmds, pas, mags = ([name(rng0) for _ in range(NTAB)] for _ in range(4))
    usm = [name(rng0) for _ in range(NUSM)]
    e.w32(G + 0x21424, party)
    for i, v in enumerate(party_words):
        e.w32(G + 0x21428 + 4 * i, v)
    for i, v in enumerate(usv):
        e.w32(G + 0x4DF80 + 4 * i, v)
    for i, s in enumerate(members):
        e.uc.mem_write(G + 0x1A180 + i * 0x4C4, s[:0x40] + b"\0")
    for i, s in enumerate(items):
        e.w64(G + 0x25380 + i * 0x60, put(s) if s is not None else 0)

    def table(lst, stride):
        base = e.alloc(stride * len(lst), bytes(stride * len(lst)))
        for i, s in enumerate(lst):
            e.w64(base + i * stride, put(s) if s is not None else 0)
        return base
    e.w64(G + 0x4DDD0, table(jobs, 0x98))
    e.w64(G + 0x343C0, table(mags, 0x58))
    e.w64(G + 0x343E8, table(cmds, 0x30))
    e.w64(G + 0x34410, table(pas, 0x30))
    for i, s in enumerate(usm):
        e.w64(G + 0x4DFC0 + 8 * i, put(s) if s is not None else 0)
    heap_mark = e.heap

    def enc(s):
        return struct.pack("<i", -1) if s is None else struct.pack("<i", len(s)) + s
    world = struct.pack("<i", party) + struct.pack("<64i", *party_words) + struct.pack("<16i", *usv)
    for lst in (members, items, jobs, cmds, pas, mags, usm):
        world += struct.pack("<i", len(lst)) + b"".join(enc(x) for x in lst)

    # -- the strings
    limit = {1: NMEM, 2: 8, 3: NITEM, 4: NTAB, 5: NTAB, 6: NTAB, 7: NTAB, 10: NUSV, 11: NUSM}

    def number(rng, k):
        if k in (0, 8, 9):  # formula values: any number
            return str(rng.choice((rng.randrange(20), rng.getrandbits(31), rng.getrandbits(40)))).encode()
        v = rng.randrange(limit[k])
        return (b"0" * rng.choice((0, 0, 0, 1, 2))) + str(v).encode()

    def word(rng):
        """A tag body that stays inside the tables."""
        r = rng.random()
        if r < 0.75:
            k = rng.randrange(12)
            return REG[k].encode() + number(rng, k) + (rng.choice((b"", b"", b"x", b" ")))
        if r < 0.82:  # nested: the inner tag is <usv i> (0..15 or a large number)
            k = rng.choice((0, 1, 8, 9, 10))
            if k in (1, 10):
                i = rng.choice([j for j, v in enumerate(usv) if 0 <= v < 16])
            else:
                i = rng.randrange(NUSV)
            return REG[k].encode() + b"<usv" + str(i).encode() + b">"
        if r < 0.9:  # a junk prefix (letters only) before a name: the number is read from word + 3
            k = rng.randrange(12)
            return bytes(rng.choice(b"xyzqw") for _ in range(rng.randrange(1, 3))) + REG[k].encode() + \
                rng.choice((b"", b"1", b"2"))
        return rng.choice((b"", b"ARGY", b"temp1", b"t m p", b"abc", b"CHA3", b"\xc3\xa9"))

    def text(rng, n_parts=None):
        out = bytearray()
        for _ in range(n_parts if n_parts is not None else rng.randrange(0, 9)):
            r = rng.random()
            if r < 0.4:
                out += b"<" + word(rng) + b">"
            elif r < 0.5:
                out += b"\n"
            elif r < 0.55:
                out += b">"
            elif r < 0.6:
                out += rng.choice(utf8)
            else:
                out += bytes(rng.choice(letters) for _ in range(rng.randrange(1, 12)))
        return bytes(out)

    def some_text(rng):
        return rng.choice(reals) if reals and rng.random() < 0.35 else text(rng)

    def start_in(rng, s):
        return rng.choice((0, 0, rng.randrange(len(s) + 1), len(s))) if s else 0

    def gen(op, rng):
        s, t, a, b = b"", None, 0, 0
        if op in (1, 15, 16):
            s = some_text(rng)
        elif op in (2, 4, 12):
            s = some_text(rng)
            a = start_in(rng, s)
            if op != 12:
                # StrParseLine reads from str + start: keep it on a line start or a tag-free spot
                lines = [0] + [i + 1 for i, c in enumerate(s) if c == 10]
                a = rng.choice(lines) if rng.random() < 0.7 else a
        elif op in (3, 11):
            s = some_text(rng)
        elif op in (5, 6):
            s = some_text(rng)
            lts = [i + 1 for i, c in enumerate(s) if c == 0x3C]
            if op == 5:
                if not lts:
                    s, lts = b"<" + word(rng) + b">", [1]
                a = rng.choice(lts)
            else:
                a = rng.choice(lts) if lts and rng.random() < 0.6 else start_in(rng, s)
        elif op == 7:
            s = word(rng).split(b"<")[0] if rng.random() < 0.9 else rng.choice((b"", b"usm", b"cha"))
        elif op == 8:
            s = word(rng) if rng.random() < 0.8 else text(rng, 2)
        elif op == 9:
            a = rng.randrange(-1, 12)
            s = (REG[a].encode() if a >= 0 else b"Z") + rng.choice((b"", b"7", b"123", b"4294967301", b"x9"))
        elif op == 10:
            a = rng.choice((rng.randrange(12), rng.randrange(12), -1, 12, rng.choice((-0x80000000, 0x7FFFFFFF))))
            k = a if 0 <= a < 12 else 0
            b = int(number(rng, k)) if 0 <= a < 12 else rng.getrandbits(31)
            b = s32(b)
        elif op == 13:
            s = some_text(rng)
            a = start_in(rng, s)
            t = rng.choice((b"", b"\n", b" ", b"<", b"> ", b" \n.", bytes(rng.choice(letters) for _ in range(3))))
        elif op == 14:
            a = 1 if rng.random() < 0.05 else 0
            s = rng.choice((b"", b"0", b"7", b"123", b"00042", b"-5", b"4294967296", b"99999999999", b"12ab",
                            b" 1", str(rng.getrandbits(32)).encode()))
        elif op in (17, 18):
            a = rng.choice((0, 0, 1, -1, 5))
            s = some_text(rng)
            t = some_text(rng)
        return s, t, a, b

    keep = {int(x) for x in os.environ["EMU_OPS"].split(",")} if os.environ.get("EMU_OPS") else None
    total = sum(WEIGHT.values())
    cases = []
    cin, cout = os.path.join(td, "cases.bin"), os.path.join(td, "out.bin")
    with open(cin, "wb") as f:
        f.write(world)
        for op in sorted(WEIGHT):
            if keep and op not in keep:
                continue
            rng = random.Random(seed * 1000 + op)
            for _ in range(max(1, n_cases * WEIGHT[op] // total)):
                s, t, a, b = gen(op, rng)
                f.write(struct.pack("<4i", op, a, b, 0) + enc(s) + enc(t))
                cases.append((op, s, t, a, b))
    canary = ["--canary"] if os.environ.get("EMU_CANARY") else []
    r = subprocess.run([cases_bin] + canary + [cin, cout], capture_output=True, text=True)
    if r.returncode:
        print("emu_text: text_cases failed (%d): %s" % (r.returncode, r.stderr.strip()[-400:]))
        return 1
    port = open(cout, "rb").read()
    seen = set()

    def h_cov(uc, addr, size, _):
        seen.add(addr)
    for lo, hi in RANGES.values():
        e.uc.hook_add(emu_core.UC_HOOK_CODE, h_cov, begin=lo, end=hi - 1)
        e.uc.ctl_remove_cache(lo, hi)

    out_arr = G + 0x7D000  # the char *[] StrParseMessage fills (GameClass slack past +0x7c230)
    sys_tab = G + 0x7E000  # [GameClass+0x4de00] and [FieldClass+0x380] / +0x388 tables (one entry used)
    fld_tab, nam_tab = sys_tab + 0x100, sys_tab + 0x200
    e.w64(G + 0x4DE00, sys_tab)
    e.w64(F + 0x380, fld_tab)
    e.w64(F + 0x388, nam_tab)
    po, per, mism, cover, aborted = 0, {}, 0, {}, 0
    for i, (op, s, t, a, b) in enumerate(cases):
        # the port's record
        p_ret, p_nc = struct.unpack_from("<ii", port, po)
        po += 8
        p_calls = list(struct.unpack_from("<%di" % (3 * p_nc), port, po))
        po += 12 * p_nc
        p_ns = struct.unpack_from("<i", port, po)[0]
        po += 4
        p_strs = []
        for _ in range(p_ns):
            n = struct.unpack_from("<i", port, po)[0]
            po += 4
            if n < 0:
                p_strs.append(None)
            else:
                p_strs.append(port[po:po + n])
                po += n
        # the original
        e.heap = heap_mark
        st.update(calls=[], abort=False)
        sp = put(s)
        tp = put(t) if t is not None else put(b"")
        ret, strs = 0, []
        if os.environ.get("EMU_DBG"):
            print("case", i, op, s[:60], t, a, b)
        if op == 1:
            strs = [cstr_b(e.call(SYM[1], G, sp))]
        elif op in (2, 3):
            e.uc.mem_write(out_arr, bytes(8 * 256))
            if op == 2:
                e.call(SYM[2], G, sp, a, out_arr)
            else:
                e.call(SYM[3], G, sp, out_arr)
            k = 0
            while k < 256 and e.r64(out_arr + 8 * k):
                strs.append(cstr_b(e.r64(out_arr + 8 * k)))
                k += 1
        elif op == 4:
            strs = [cstr_b(e.call(SYM[4], G, sp, a))]
        elif op in (5, 7, 10):
            v = e.call(SYM[op], G, sp, a) if op == 5 else e.call(SYM[7], G, sp) if op == 7 else \
                e.call(SYM[10], G, a, b)
            strs = [cstr_b(v) if v else None]
        elif op in (6, 9, 12):
            ret = s32(e.call(SYM[op], G, sp, a))
        elif op in (8, 11):
            ret = s32(e.call(SYM[op], G, sp))
        elif op == 13:
            ret = s32(e.call(SYM[13], G, sp, a, tp))
        elif op == 14:
            ret = s32(e.call(SYM[14], 0 if a else sp))
        elif op == 15:
            e.w64(sys_tab, sp)
            strs = [cstr_b(e.call(SYM[15], G, 0))]
        elif op == 16:
            e.w64(fld_tab, sp)
            strs = [cstr_b(e.call(SYM[16], F, 0))]
        elif op == 17:
            e.w64(fld_tab, sp)
            e.w64(sys_tab, tp)
            strs = [cstr_b(e.call(SYM[17], F, a, 0))]
        elif op == 18:
            e.w64(nam_tab, sp)
            strs = [cstr_b(e.call(SYM[18], F, a, 0))]
        diffs = []
        if st["abort"]:
            diffs.append("the original aborted (a _sprintf of 0x200+ bytes or a wrong this)")
            aborted += 1
        if p_ret != ret:
            diffs.append("ret port %d emu %d" % (p_ret, ret))
        if p_calls != st["calls"]:
            diffs.append("calls port %s emu %s" % (p_calls[:18], st["calls"][:18]))
        if p_strs != strs:
            diffs.append("strings port %r emu %r" % (p_strs[:4], strs[:4]))
        c = cover.setdefault(op, {})

        def cnt(key, cond=True):
            c[key] = c.get(key, 0) + (1 if cond else 0)
        if op in (1, 2, 3, 4, 15, 16, 17):
            cnt("tags", b"<" in s)
            cnt("calls", bool(st["calls"]))
            cnt("multi", len(strs) > 1)
        if op == 10:
            cnt("null", strs == [None])
        t_ = per.setdefault(op, [0, 0])
        t_[0] += 1
        if diffs:
            t_[1] += 1
            mism += 1
            if mism <= 10:
                print("emu_text: MISMATCH case %d %s s=%r t=%r a=%d b=%d: %s" % (i, NAMES[op], s[:80], t, a, b,
                                                                                "; ".join(diffs)))
    for op in sorted(per):
        cov = ", ".join("%s %d" % kv for kv in sorted(cover.get(op, {}).items()))
        print("emu_text: %-22s %5d cases, %d mismatches%s" % (NAMES[op], per[op][0], per[op][1],
                                                             (" (%s)" % cov) if cov else ""))
    for nm, (lo, hi) in RANGES.items():
        n = (hi - lo) // 4
        missing = [hex(x) for x in range(lo, hi, 4) if x not in seen]
        if os.environ.get("EMU_MISSING"):
            print("emu_text: missing", nm, " ".join(missing))
        print("emu_text: coverage %-22s %d / %d instructions%s" % (nm, n - len(missing), n,
              (" (not run: %s)" % " ".join(missing[:12])) if missing else ""))
    print("emu_text: %d cases, %d mismatches (%d aborted)" % (len(cases), mism, aborted))
    return 1 if mism else 0


if __name__ == "__main__":
    sys.exit(main())
