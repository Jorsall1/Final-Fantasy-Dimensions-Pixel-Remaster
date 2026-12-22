#!/usr/bin/env python3
"""emu_font.py -- MtxFont's string measure / word wrap and the UTF-8 helpers (game/font_wrap.cpp, M67).

Runs the original functions under unicorn and the port (tools/parity/font_cases) on the same cases and
compares the return value, DrawStringR's width / height / line count, the lines it lists (out) and every
MtxFont::DrawString call (string, x, y, colour, draw flag) in order:

   1 GetUTF8Size(char const *)                            @ 0x37baf0
   2 GetUTF8Char(char const *)                            @ 0x37bb6c
   3 Length_MLS(char const *)                             @ 0x37bc50
   4 PointerOfIndex_MLS(char *, int)                      @ 0x37bcf0
   5 CharAt_MLS(char *, int)                              @ 0x37bee0
   6 CalcWordEnd(char const *, int)                       @ 0x36e7f0
   7 MtxFont::DrawString(char const *, int, int, int, bool) @ 0x36f118
   8 MtxFont::GetStringWidth(char const *)                @ 0x36f104
   9 MtxFont::GetUniCharWidth(int)                        @ 0x36efcc
  10 MtxFont::DrawStringR(...)                            @ 0x36f5c4
  11 MtxFont::GetStringSizeR(...)                         @ 0x36f57c
  12 GameClass::CalcStrLineCount(MtxFont &, char const *, int)            @ 0x3ebf9c
  13 GameClass::CreateStrParseMessage(MtxFont &, char const *, int, char const **) @ 0x3e95bc

The font is a zeroed MtxFont with +0x10 line height, +0xe8 scale, +0xa0 language (and the draw path's
atlas fields); MtxFont::GetUniCharGlyph @ 0x36efe8 is hooked: a glyph of width 4 + (h >> 8) % 29,
h = c * 0x9E3779B1, or NULL for c = -1 and (unless the case says every glyph exists) h >> 27 == 31.
CheckStringGlyphEnable @ 0x3704bc runs for real (no pending glyphs to create: it returns 1). The GL calls
are stubs. _STRDUP is a copy. A run that emits more than MAX_LINES lines (DrawStringR's endless empty line: a word
wider than the limit at a line start), loads below 0x1000 (the library sits at 0 in the emulator, so a
NULL load reads the ELF header there instead of faulting: such a load stops the run) or reaches __memcpy_chk with a length over its
0x400 bound (a negative line length) or faults (a '\\n' before a 0xfe / 0xff byte: DrawStringR loads
through the NULL PointerOfIndex_MLS gave) counts as "never returns"; the port must say so too (ok = 0).

Strings: generated (words, runs of spaces, '\\n', '-', French " !" / " ?" / "« " / " »", 2-4 byte UTF-8,
truncated sequences, stray 0x80..0xc1 / 0xfc..0xff bytes) plus real strings from system_message.dat and
msg*.dat. Never generated: lead bytes 0xf8..0xfb (GetUTF8Char copies 5 bytes into its 4-byte int and the
original fails its stack check) and lines of 0x400+ bytes (DrawStringR's NUL store lands on the guard).

usage: emu_font.py <libjniproxy.so> <main.obb> <font_cases> [cases] [seed]
EMU_OPS=a,b runs only those ops; EMU_CANARY=1 runs the port's canary (must mismatch); EMU_MISSING=1.
"""
import os
import random
import struct
import subprocess
import sys
import tempfile

import emu_core
import obb as obbmod
from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ

G = emu_core.GAME
LIMIT = 60_000_000
MAX_LINES = 1000   # DrawStringR's emitted lines: past this it is the endless empty line
EMIT = 0x36F84C    # DrawStringR's per-line DrawString call
NAMES = {1: "GetUTF8Size", 2: "GetUTF8Char", 3: "Length_MLS", 4: "PointerOfIndex_MLS", 5: "CharAt_MLS",
         6: "CalcWordEnd", 7: "DrawString", 8: "GetStringWidth", 9: "GetUniCharWidth", 10: "DrawStringR",
         11: "GetStringSizeR", 12: "CalcStrLineCount", 13: "CreateStrParseMessage"}
SYM = {1: "_Z11GetUTF8SizePKc", 2: "_Z11GetUTF8CharPKc", 3: "_Z10Length_MLSPKc", 4: "_Z18PointerOfIndex_MLSPci",
       5: "_Z10CharAt_MLSPci", 6: "_Z11CalcWordEndPKci", 7: "_ZN7MtxFont10DrawStringEPKciiib",
       8: "_ZN7MtxFont14GetStringWidthEPKc", 9: "_ZN7MtxFont15GetUniCharWidthEi",
       10: "_ZN7MtxFont11DrawStringREPKciiibRiS2_iPiPS1_", 11: "_ZN7MtxFont14GetStringSizeREPKcRiS2_iPiPS1_",
       12: "_ZN9GameClass16CalcStrLineCountER7MtxFontPKci",
       13: "_ZN9GameClass21CreateStrParseMessageER7MtxFontPKciPS3_"}
RANGES = {"GetUTF8Size": (0x37BAF0, 0x37BB6C), "GetUTF8Char": (0x37BB6C, 0x37BC28),
          "Length_MLS": (0x37BC50, 0x37BCF0), "PointerOfIndex_MLS": (0x37BCF0, 0x37BD94),
          "CharAt_MLS": (0x37BEE0, 0x37C028), "CalcWordEnd": (0x36E7F0, 0x36E9B8),
          "GetUniCharWidth": (0x36EFCC, 0x36EFE8), "GetStringWidth": (0x36F104, 0x36F118),
          "DrawString": (0x36F118, 0x36F57C), "GetStringSizeR": (0x36F57C, 0x36F5C4),
          "DrawStringR": (0x36F5C4, 0x36F938), "CalcStrLineCount": (0x3EBF9C, 0x3EC00C),
          "CreateStrParseMessage": (0x3E95BC, 0x3E9628)}
WEIGHT = {1: 1, 2: 1, 3: 1, 4: 1, 5: 1, 6: 3, 7: 2, 8: 1, 9: 1, 10: 6, 11: 3, 12: 2, 13: 2}
GLYPH = 0x36EFE8
MEMCPY_CHK = 0x438AD0


def s32(v):
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v >> 31 else v


def glyph_width(c, every):
    if c == -1:
        return None
    h = (c * 0x9E3779B1) & 0xFFFFFFFF
    if not every and h >> 27 == 31:
        return None
    return 4 + (h >> 8) % 29


def real_strings(ob):
    """Every string of system_message.dat and msg0..15.dat (raw bytes)."""
    out = []

    def walk(d, lo, hi):
        if hi - lo < 2:
            return
        p = lo + 2
        while p + 3 <= hi:
            n = (d[p] << 8) | d[p + 1]
            if p + 3 + n > hi or d[p + 2 + n] != 0:
                break
            out.append(bytes(d[p + 2:p + 2 + n]))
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


def usable(s):
    return len(s) < 0x300 and not any(0xF8 <= c <= 0xFB for c in s)


def main():
    so, obb_path, cases_bin = sys.argv[1:4]
    n_cases = int(sys.argv[4]) if len(sys.argv) > 4 else 6000
    seed = int(sys.argv[5]) if len(sys.argv) > 5 else 67
    e = emu_core.Emu(so)
    reals = real_strings(obbmod.Obb(obb_path))
    keep = [s for s in reals if s and usable(s)]
    print("emu_font: %d real strings (%d kept; %d empty, %d with a 0xf8..0xfb byte or 0x300+ bytes)" % (
        len(reals), len(keep), sum(1 for s in reals if not s), sum(1 for s in reals if s and not usable(s))))
    with tempfile.TemporaryDirectory() as td:
        return run(e, cases_bin, keep, td, n_cases, seed)


def run(e, cases_bin, reals, td, n_cases, seed):
    st = {"every": False, "traces": [], "abort": False, "low": False, "emits": 0, "low_cases": 0}
    glyph_cache = {}

    def cstr_b(a):
        out = bytearray()
        while True:
            c = e.r8(a + len(out))
            if not c:
                return bytes(out)
            out.append(c)

    def put(b):
        return e.alloc(len(b) + 17, b + bytes(17))

    def h_glyph(m):
        w = glyph_width(s32(m.arg(1)), st["every"])
        if w is None:
            return 0
        if w not in glyph_cache:
            g = bytearray(0x40)
            struct.pack_into("<i", g, 8, w)
            g[0x14] = 1
            glyph_cache[w] = e.alloc(0x40, bytes(g))
        return glyph_cache[w]
    e.hook(GLYPH, h_glyph)
    e.hook(0x376544, lambda m: put(cstr_b(m.arg(0))))  # _STRDUP
    for name in ("glEnable", "glDisable", "glBindTexture", "glPushMatrix", "glPopMatrix", "glTranslatef",
                 "glVertexPointer", "glTexCoordPointer", "glEnableClientState", "glDisableClientState",
                 "glColor4f", "glDrawArrays"):
        e.hooks[name] = lambda m: 0

    def h_chk(uc, addr, size, _):
        if e.arg(2) > e.arg(3):
            st["abort"] = True
            uc.emu_stop()
    e.uc.hook_add(UC_HOOK_CODE, h_chk, begin=MEMCPY_CHK, end=MEMCPY_CHK)
    e.uc.ctl_remove_cache(MEMCPY_CHK, MEMCPY_CHK + 4)

    def h_low(uc, access, addr, size, value, _):  # a load below 0x1000: the original faults on a device
        st["abort"] = st["low"] = True
        uc.emu_stop()
    e.uc.hook_add(UC_HOOK_MEM_READ, h_low, begin=0, end=0xFFF)

    def h_emit(uc, addr, size, _):
        # The loop's whole state at this call is the line start x26, the end x27 and the length x25 (the
        # counter only moves y): the same triple twice running is the endless empty line.
        from unicorn.arm64_const import UC_ARM64_REG_X25, UC_ARM64_REG_X26, UC_ARM64_REG_X27
        key = tuple(uc.reg_read(r) for r in (UC_ARM64_REG_X25, UC_ARM64_REG_X26, UC_ARM64_REG_X27))
        st["emits"] += 1
        repeat = key == st.get("last") and key[0] == 0 and key[1] == key[2]
        st["last"] = key
        if repeat or st["emits"] > MAX_LINES:
            st["abort"] = True
            uc.emu_stop()
    e.uc.hook_add(UC_HOOK_CODE, h_emit, begin=EMIT, end=EMIT)
    e.uc.ctl_remove_cache(EMIT, EMIT + 4)

    def h_trace(uc, addr, size, _):
        st["traces"].append((s32(e.arg(2)), s32(e.arg(3)), s32(e.arg(4)), e.arg(5) & 1, cstr_b(e.arg(1))))
    dsa = e.syms[SYM[7]]
    e.uc.hook_add(UC_HOOK_CODE, h_trace, begin=dsa, end=dsa)
    e.uc.ctl_remove_cache(dsa, dsa + 4)

    # -- the strings
    letters = b"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.,'"
    utf8 = ["é".encode(), "à".encode(), "ソ".encode(), "ル".encode(), "가".encode(), "中".encode(),
            "😀".encode(), "«".encode(), "»".encode(), "…".encode()]
    junk = [b"\x80", b"\xbf", b"\xc0", b"\xc1", b"\xfc", b"\xfd", b"\xfe", b"\xff", b"\xe3", b"\xe3\x81", b"\xf0\x9f"]

    def text(rng):
        out = bytearray()
        for _ in range(rng.randrange(0, 14)):
            r = rng.random()
            if r < 0.45:
                out += bytes(rng.choice(letters) for _ in range(rng.randrange(1, 10)))
            elif r < 0.6:
                out += b" " * rng.choice((1, 1, 1, 2, 3))
            elif r < 0.67:
                out += b"\n"
            elif r < 0.72:
                out += b"-"
            elif r < 0.8:
                out += rng.choice((b" !", b" ?", b" :", b" ;", b" %", "« ".encode(), " »".encode(), b" .", b" a"))
            elif r < 0.93:
                out += rng.choice(utf8)
            elif r < 0.95:
                out += rng.choice((b"\t", b"\x01", b"\x07", b"\x1f"))  # DrawString's draw path: controls
            else:
                out += rng.choice(junk)
        return bytes(out)

    def some_text(rng):
        t = rng.choice(reals) if reals and rng.random() < 0.3 else text(rng)
        if rng.random() < 0.08:  # CalcWordEnd's French "« " start
            t = "« ".encode() + t
        return t

    def seq_len(b):  # GetUTF8Size's ladder (0 for 0xfe / 0xff)
        return 1 if b < 0x80 else 2 if 0xC2 <= b <= 0xDF else 3 if b & 0xF0 == 0xE0 else 4 if b < 0xF8 else \
            5 if b < 0xFC else 6 if b < 0xFE else 0

    def chars(t):
        """The lead-byte offsets PointerOfIndex_MLS / CharAt_MLS walk (stopping at a 0xfe / 0xff byte or
        past the NUL: the walk does not stop at the NUL, it steps over the 16 zero pad bytes)."""
        out, p = [], 0
        while p < len(t) + 16:
            b = t[p] if p < len(t) else 0
            if b > 0xFD:
                break
            out.append(p)
            p += seq_len(b)
        return out

    def with_wide(t, rng):  # 0xf8..0xfb leads (5-byte steps), safe where nothing copies them
        if not t or rng.random() < 0.6:
            return t
        k = rng.randrange(len(t) + 1)
        return t[:k] + bytes([rng.randrange(0xF8, 0xFC)]) + b"abcd" + t[k:]

    def font(rng):
        return (rng.choice((16.0, 22.5, 24.0, 0.0, 31.9, 20.0)), rng.choice((1.0, 1.5, 2.0, 0.75, 3.0, 1.0)),
                rng.choice((-1, 0, 1, 1, 2, 2, 3, 4, 5, 6, 7, 8, 8, 9, 100)))

    def gen(op, rng):
        s = some_text(rng)
        a = b = c = d = 0
        mw = -1
        flags = 0
        lh, sc, lang = font(rng)
        if op in (1, 2):
            if op == 1:
                s = with_wide(s, rng)
            if rng.random() < 0.05:
                s = None
            else:
                a = rng.randrange(len(s) + 1) if s else 0
                if op == 2 and a < len(s) and 0xF8 <= s[a] <= 0xFB:
                    a = 0 if not 0xF8 <= s[0] <= 0xFB else len(s)
        elif op in (3, 6):
            if op == 3:
                s = with_wide(s, rng)
            if rng.random() < 0.05:
                s = None
        elif op in (4, 5):
            s = with_wide(s, rng)
            idx = chars(s)
            a = rng.choice((0, 1, 2, rng.randrange(0, len(idx)))) if idx else 0
            a = min(a, max(len(idx) - 1, 0))
            if op == 5:  # CharAt copies the character at a: never a 0xf8..0xfb lead (stack guard)
                while a > 0 and idx and idx[a] < len(s) and 0xF8 <= s[idx[a]] <= 0xFB:
                    a -= 1
                if idx and idx[a] < len(s) and 0xF8 <= s[idx[a]] <= 0xFB:
                    s = s.replace(bytes([s[idx[a]]]), b"x")
            if rng.random() < 0.05:
                s = None
        elif op == 7:
            a, b, c, d = rng.randrange(-50, 600), rng.randrange(-50, 400), s32(rng.getrandbits(32)), rng.randrange(2)
        elif op == 9:
            a = s32(rng.getrandbits(32)) if rng.random() < 0.5 else rng.randrange(-1, 0x10000)
        if op >= 7 and rng.random() < 0.5:
            flags |= 1
        if op >= 10:
            mw = rng.choice((-1, -1, -7, 0, rng.randrange(1, 12), rng.randrange(30, 400), rng.randrange(30, 400),
                             100000))
            if op in (10, 11, 13):
                flags |= 2 if rng.random() < 0.8 else 0
            if op == 10:
                a, b, c, d = rng.randrange(-50, 600), rng.randrange(-50, 400), s32(rng.getrandbits(32)), rng.randrange(2)
            if rng.random() < 0.03:
                s = None if op != 12 else s
        return s, a, b, c, d, mw, lang, flags, lh, sc

    keep = {int(x) for x in os.environ["EMU_OPS"].split(",")} if os.environ.get("EMU_OPS") else None
    total = sum(WEIGHT.values())
    cases = []
    cin, cout = os.path.join(td, "cases.bin"), os.path.join(td, "out.bin")
    with open(cin, "wb") as f:
        for op in sorted(WEIGHT):
            if keep and op not in keep:
                continue
            rng = random.Random(seed * 1000 + op)
            for _ in range(max(1, n_cases * WEIGHT[op] // total)):
                cs = gen(op, rng)
                s, a, b, c, d, mw, lang, flags, lh, sc = cs
                f.write(struct.pack("<8i2f", op, a, b, c, d, mw, lang, flags, lh, sc))
                f.write(struct.pack("<i", -1) if s is None else struct.pack("<i", len(s)) + s)
                cases.append((op,) + cs)
    canary = ["--canary"] if os.environ.get("EMU_CANARY") else []
    if os.environ.get("EMU_KEEP"):
        import shutil
        shutil.copy(cin, os.environ["EMU_KEEP"])
    r = subprocess.run([cases_bin] + canary + [cin, cout], capture_output=True, text=True)
    if r.returncode:
        print("emu_font: font_cases failed (%d): %s" % (r.returncode, r.stderr.strip()[-400:]))
        return 1
    port = open(cout, "rb").read()
    seen = set()

    def h_cov(uc, addr, size, _):
        seen.add(addr)
    for lo, hi in RANGES.values():
        e.uc.hook_add(UC_HOOK_CODE, h_cov, begin=lo, end=hi - 1)
        e.uc.ctl_remove_cache(lo, hi)

    from unicorn import UcError

    def start(addr):
        try:
            e.uc.emu_start(addr, emu_core.RET, count=LIMIT)
        except UcError:  # a fault (a load through NULL): never returns
            st["abort"] = True

    def call(fn, *args):
        from unicorn.arm64_const import UC_ARM64_REG_SP, UC_ARM64_REG_LR, UC_ARM64_REG_PC, UC_ARM64_REG_X0
        addr = e.syms[fn]
        for reg, v in zip(emu_core.ARGS, args):
            e.uc.reg_write(reg, v & 0xFFFFFFFFFFFFFFFF)
        e.uc.reg_write(UC_ARM64_REG_SP, emu_core.STACK - 0x1000)
        e.uc.reg_write(UC_ARM64_REG_LR, emu_core.RET)
        start(addr)
        done = e.uc.reg_read(UC_ARM64_REG_PC) == emu_core.RET and not st["abort"]
        return e.uc.reg_read(UC_ARM64_REG_X0), done

    def stack_args(*vals):  # DrawStringR's [sp] / [sp+8] / [sp+0x10] (args 9..11)
        from unicorn.arm64_const import UC_ARM64_REG_X6, UC_ARM64_REG_X7
        sp = emu_core.STACK - 0x1000
        e.uc.mem_write(sp, struct.pack("<qQQ", vals[0], vals[1], vals[2]))
        return UC_ARM64_REG_X6, UC_ARM64_REG_X7

    heap_mark = e.heap
    fnt = None
    po, per, mism, cover, hung = 0, {}, 0, {}, 0
    for i, (op, s, a, b, c, d, mw, lang, flags, lh, sc) in enumerate(cases):
        # the port's record
        p = struct.unpack_from("<5i", port, po)
        po += 20
        p_ret, p_w, p_h, p_lines, p_ok = p
        nt = struct.unpack_from("<i", port, po)[0]
        po += 4
        p_tr = []
        for _ in range(nt):
            tx, ty, tc, td_ = struct.unpack_from("<4i", port, po)
            n = struct.unpack_from("<i", port, po + 16)[0]
            p_tr.append((tx, ty, tc, td_, port[po + 20:po + 20 + n]))
            po += 20 + n
        ns = struct.unpack_from("<i", port, po)[0]
        po += 4
        p_out = []
        for _ in range(ns):
            n = struct.unpack_from("<i", port, po)[0]
            p_out.append(port[po + 4:po + 4 + n])
            po += 4 + n
        # the original
        e.heap = heap_mark
        glyph_cache.clear()
        st.update(every=bool(flags & 1), traces=[], abort=False, low=False, emits=0, last=None)
        fnt = e.alloc(0x800, bytes(0x800))
        e.uc.mem_write(fnt + 0x10, struct.pack("<f", lh))
        e.uc.mem_write(fnt + 0xE8, struct.pack("<f", sc))
        e.w32(fnt + 0xA0, lang)
        e.w32(fnt + 0x14, 16)
        e.w32(fnt + 0x18, 256)
        e.w32(fnt + 0x1C, 256)
        e.uc.mem_write(fnt + 4, struct.pack("<f", 16.0))
        e.uc.mem_write(fnt + 0xEC, bytes([i & 1]))  # the draw path's shadow pass (presentation)
        sp_ = put(s) if s is not None else 0
        ret, w, h, lines, ok, outs = 0, 0, 0, 0, 1, []
        wp = e.alloc(16, bytes(16))
        outa = e.alloc(0x40000, bytes(0x40000)) if flags & 2 else 0
        if op in (1, 2):
            ret, ok = call(SYM[op], sp_ + a if sp_ else 0)
            ret = s32(ret)
        elif op == 3:
            ret, ok = call(SYM[3], sp_)
            ret = s32(ret)
        elif op in (4, 6):
            v, ok = call(SYM[op], sp_, a if op == 4 else lang)
            ret = (v - sp_) if v else -1
            ret = s32(ret)
        elif op == 5:
            ret, ok = call(SYM[5], sp_, a)
            ret = s32(ret)
        elif op == 7:
            ret, ok = call(SYM[7], fnt, sp_, a, b, c, d)
            ret = s32(ret)
        elif op == 8:
            ret, ok = call(SYM[8], fnt, sp_)
            ret = s32(ret)
        elif op == 9:
            ret, ok = call(SYM[9], fnt, a)
            ret = s32(ret)
        elif op == 10:
            r6, r7 = stack_args(mw, wp + 8, outa)
            e.uc.reg_write(r6, wp)
            e.uc.reg_write(r7, wp + 4)
            # x6 / x7 are args 7 / 8 (emu_core.ARGS covers x0..x5)
            from unicorn.arm64_const import UC_ARM64_REG_SP, UC_ARM64_REG_LR, UC_ARM64_REG_PC
            for reg, v in zip(emu_core.ARGS, (fnt, sp_, a, b, c, d)):
                e.uc.reg_write(reg, v & 0xFFFFFFFFFFFFFFFF)
            e.uc.reg_write(UC_ARM64_REG_SP, emu_core.STACK - 0x1000)
            e.uc.reg_write(UC_ARM64_REG_LR, emu_core.RET)
            start(e.syms[SYM[10]])
            ok = e.uc.reg_read(UC_ARM64_REG_PC) == emu_core.RET and not st["abort"]
        elif op == 11:
            from unicorn.arm64_const import UC_ARM64_REG_X6
            e.uc.reg_write(UC_ARM64_REG_X6, outa)
            # GetStringSizeR(font, s, int &w, int &h, int max, int *lines, char **out): x0..x6
            from unicorn.arm64_const import UC_ARM64_REG_SP, UC_ARM64_REG_LR, UC_ARM64_REG_PC
            for reg, v in zip(emu_core.ARGS, (fnt, sp_, wp, wp + 4, mw, wp + 8)):
                e.uc.reg_write(reg, v & 0xFFFFFFFFFFFFFFFF)
            e.uc.reg_write(UC_ARM64_REG_SP, emu_core.STACK - 0x1000)
            e.uc.reg_write(UC_ARM64_REG_LR, emu_core.RET)
            start(e.syms[SYM[11]])
            ok = e.uc.reg_read(UC_ARM64_REG_PC) == emu_core.RET and not st["abort"]
        elif op == 12:
            ret, ok = call(SYM[12], G, fnt, sp_, mw)
            ret = s32(ret)
        elif op == 13:
            _, ok = call(SYM[13], G, fnt, sp_, mw, outa)
        if op in (10, 11):
            w, h, lines = e.r32(wp), e.r32(wp + 4), e.r32(wp + 8)
        if outa and ok:
            k = 0
            while k < 0x8000 and e.r64(outa + 8 * k):
                outs.append(cstr_b(e.r64(outa + 8 * k)))
                k += 1
        diffs = []
        if bool(p_ok) != bool(ok):
            diffs.append("returns: port %d emu %d" % (p_ok, ok))
        elif ok:
            if p_ret != ret:
                diffs.append("ret port %d emu %d" % (p_ret, ret))
            if (p_w, p_h, p_lines) != (w, h, lines):
                diffs.append("w/h/lines port %s emu %s" % ((p_w, p_h, p_lines), (w, h, lines)))
            if p_out != outs:
                diffs.append("lines port %r emu %r" % (p_out[:4], outs[:4]))
            if p_tr != st["traces"]:
                diffs.append("DrawString calls port %r emu %r" % (p_tr[:3], st["traces"][:3]))
        if not ok:
            hung += 1
        if st["low"]:
            st["low_cases"] += 1
        cv = cover.setdefault(op, {})

        def cnt(key, cond=True):
            cv[key] = cv.get(key, 0) + (1 if cond else 0)
        if op >= 10:
            cnt("never-returns", not ok)
            cnt("multi-line", (lines if op in (10, 11) else len(outs) if op == 13 else ret) > 1)
            cnt("wrapped", mw >= 1 and ok)
        t_ = per.setdefault(op, [0, 0])
        t_[0] += 1
        if diffs:
            t_[1] += 1
            mism += 1
            if mism <= 10:
                print("emu_font: MISMATCH case %d %s s=%r a=%d mw=%d lang=%d flags=%d lh=%g sc=%g: %s" % (
                    i, NAMES[op], s[:80] if s is not None else None, a, mw, lang, flags, lh, sc, "; ".join(diffs)))
    for op in sorted(per):
        cov = ", ".join("%s %d" % kv for kv in sorted(cover.get(op, {}).items()))
        print("emu_font: %-22s %5d cases, %d mismatches%s" % (NAMES[op], per[op][0], per[op][1],
                                                             (" (%s)" % cov) if cov else ""))
    for nm, (lo, hi) in RANGES.items():
        n = (hi - lo) // 4
        missing = [hex(x) for x in range(lo, hi, 4) if x not in seen]
        if os.environ.get("EMU_MISSING"):
            print("emu_font: missing", nm, " ".join(missing))
        print("emu_font: coverage %-22s %d / %d instructions%s" % (nm, n - len(missing), n,
              (" (not run: %s)" % " ".join(missing[:12])) if missing else ""))
    print("emu_font: %d cases, %d mismatches (%d never return; %d of them load below 0x1000)" % (
        len(cases), mism, hung, st["low_cases"]))
    return 1 if mism else 0


if __name__ == "__main__":
    sys.exit(main())
