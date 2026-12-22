#!/usr/bin/env python3
"""emu_fieldsent.py -- FieldClass's SENTENCE text blocks (game/field_sentence.cpp, M69).

Each case is a FieldClass sentence state (FieldClass+0x5b8, the 16 slots of 0x48 bytes at +0x5bc and the
16 line arrays at +0xa40) and a sequence of operations. The original runs under unicorn and the port
(tools/parity/fieldsent_cases) runs the same sequence; after every operation the whole state (every slot
field and every line of every array), the return value and the log of every outside call (in order, with
arguments) must be identical.

   1 ScriptSentence(line)             @ 0x3c662c   (a SENTENCE line: the shipped ones and variations)
   2 MoveSentence()                   @ 0x3c6b44   (key = KeyTrigger's answer, touch +0x10)
   3 DrawSentence(gfx)                @ 0x3c6f58
   4 IsSentenceActive @ 0x3c6a44   5 ReleaseSentence() @ 0x3c608c   6 ReleaseSentence(slot) @ 0x3c635c
   7 InitSentenceInfo @ 0x3c63f0   8 InitSentence @ 0x3c65fc   9 SetSentenceNextMode(slot, mode) @ 0x3c6624
  10 SetMenuNameInput(prompt, text, member, flag) @ 0x3be0d0 (and MenuClass::Set_NameInputData @ 0x409c30): the
     snapshot's call log ends with the MenuClass fields (+0x5b0 text, +0x5d8, +0x5e0, +0x5e4, +0x5e8) and the
     member's name buffer; GameClass::StrParseMessageOneLine is hooked to "<src|current name of that member>",
     so the order of the parses and the default-name copy is checked.

Hooked (and logged): FieldClass::GetMessageData(id) (the op's text), MtxFont::SetSize, GameClass::KeyTrigger,
GetTouchInfo, FieldClass::AddTrigger, GameClass::DrawWindow / GetColor (a hash) / SetColor / DrawString,
MtxGraphics3D::SetScissor / ResetScissor. MtxFont::GetUniCharGlyph is emu_font's hash glyph, so
CalcStrLineCount / CreateStrParseMessage (M67) run for real; MATH_MIN / MATH_MAX run for real. _MALLOC
returns zeroed memory (its size is tracked: a snapshot reads every array to its allocated length), _STRDUP
copies, _FREE does nothing.

usage: emu_fieldsent.py <libjniproxy.so> <main.obb> <fieldsent_cases> [cases] [seed]
EMU_CANARY=1 runs the port's canary (must mismatch); EMU_MISSING=1 lists unrun instructions.
"""
import os
import random
import struct
import subprocess
import sys
import tempfile

import emu_core
import obb as obbmod
from emu_font import glyph_width, real_strings
from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ, UcError
from unicorn.arm64_const import UC_ARM64_REG_LR, UC_ARM64_REG_PC, UC_ARM64_REG_SP, UC_ARM64_REG_X6

G = emu_core.GAME
F = G + 0x350D0             # FieldClass
APP = emu_core.GAME_HOLDER  # App: +0 GameClass *, +8 MtxFont *
LIMIT = 20_000_000
NAMES = {1: "ScriptSentence", 2: "MoveSentence", 3: "DrawSentence", 4: "IsSentenceActive",
         5: "ReleaseSentence()", 6: "ReleaseSentence(slot)", 7: "InitSentenceInfo", 8: "InitSentence",
         9: "SetSentenceNextMode", 10: "SetMenuNameInput"}
SYM = {1: "_ZN10FieldClass14ScriptSentenceEPc", 2: "_ZN10FieldClass12MoveSentenceEv",
       3: "_ZN10FieldClass12DrawSentenceEP13MtxGraphics3D", 4: "_ZN10FieldClass16IsSentenceActiveEv",
       5: "_ZN10FieldClass15ReleaseSentenceEv", 6: "_ZN10FieldClass15ReleaseSentenceEPi",
       7: "_ZN10FieldClass16InitSentenceInfoEv", 8: "_ZN10FieldClass12InitSentenceEv",
       9: "_ZN10FieldClass19SetSentenceNextModeEPii", 10: "_ZN10FieldClass16SetMenuNameInputEiiii"}
RANGES = {"ReleaseSentence()": (0x3C608C, 0x3C635C), "ReleaseSentence(slot)": (0x3C635C, 0x3C63F0),
          "InitSentenceInfo": (0x3C63F0, 0x3C65FC), "InitSentence": (0x3C65FC, 0x3C6624),
          "SetSentenceNextMode": (0x3C6624, 0x3C662C), "ScriptSentence": (0x3C662C, 0x3C6A44),
          "IsSentenceActive": (0x3C6A44, 0x3C6B44), "MoveSentence": (0x3C6B44, 0x3C6F58),
          "DrawSentence": (0x3C6F58, 0x3C75E8), "SetMenuNameInput": (0x3BE0D0, 0x3BE204),
          "Set_NameInputData": (0x409C30, 0x409C50)}
MENU = G + 0x34460          # MenuClass
SLOT_FIELDS = 18


def s32(v):
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v >> 31 else v


def color_hash(r, g, b, a):
    """GameClass::GetColor's stand-in (fieldsent_cases.cpp ColorHash)."""
    v = ((r * 0x1000193) ^ (g * 0x3B9) ^ (b * 0x10001) ^ a) & 0xFFFFFFFF
    return s32(v)


def real_sentence_ops(ob):
    """Every SENTENCE line (op 1, 25 bytes) of every map's events (mpkh<s>.dat / mpk<s>_<g>.dat)."""
    def be(b, o, n):
        return int.from_bytes(b[o:o + n], "big")
    out = []
    for s in range(20):
        try:
            h = ob.read("mpkh%d.dat" % s)
        except Exception:
            continue
        sz1, sz2, sz3, ng = h[4], h[5], h[6], h[7]
        p = 8
        for g in range(ng):
            n = be(h, p, sz1)
            p += sz1
            off = 0
            try:
                data = ob.read("mpk%d_%d.dat" % (s, g))
            except Exception:
                data = b""
            for _ in range(n):
                p += sz2
                size = be(h, p, sz3)
                p += sz3
                blob = data[off:off + size]
                off += size
                if len(blob) < 8:
                    continue
                try:
                    q = be(blob, 0, 4) + 4
                    cnt = blob[q]
                    q += 1
                    for _ in range(cnt):
                        nl = be(blob, q + 0x3F, 2)
                        r = q + 0x41
                        for _ in range(nl):
                            ln = blob[r]
                            line = blob[r + 1:r + 1 + ln]
                            if line and line[0] == 1 and len(line) >= 25:
                                out.append(bytes(line[:25]))
                            r += 1 + ln
                        q = r
                except IndexError:
                    continue
    return out


def put_str(w, s):
    if s is None:
        w.append(struct.pack("<i", -1))
    else:
        w.append(struct.pack("<i", len(s)) + s)


def max_word(s):
    return max(len(w) for w in s.replace(b"\n", b" ").split(b" "))


def main():
    so, obb_path, cases_bin = sys.argv[1:4]
    n_cases = int(sys.argv[4]) if len(sys.argv) > 4 else 2000
    seed = int(sys.argv[5]) if len(sys.argv) > 5 else 69
    ob = obbmod.Obb(obb_path)
    reals = [s for s in real_strings(ob) if s and len(s) < 0x300 and not any(0xF8 <= c <= 0xFB for c in s)
             and max_word(s) <= 12]
    ops = real_sentence_ops(ob)
    e = emu_core.Emu(so)
    with tempfile.TemporaryDirectory() as td:
        return run(e, cases_bin, reals, ops, td, n_cases, seed)


def gen_cases(reals, real_ops, n_cases, seed):
    rng = random.Random(seed)
    letters = b"abcdefghijklmnopqrstuvwxyz ABCDEFGHIJKLMNOPQRSTUVWXYZ.,!?'"
    by_word = {}
    for s in reals:
        by_word.setdefault(max_word(s), []).append(s)

    def text(width):
        # Every word must stay narrower than the wrap width (hash glyphs are up to 32 px): a wider word at a
        # line start makes DrawStringR repeat its empty line forever (emu_font covers that path).
        mw = 12 if width < 0 else min(12, (width - 1) // 32 - 1)
        mw = max(mw, 1)
        if rng.random() < 0.55:
            pool = [s for k in range(1, mw + 1) for s in by_word.get(k, ())[:400]]
            if pool:
                return rng.choice(pool)
        out = bytearray()
        for _ in range(rng.randrange(1, 14)):
            q = rng.random()
            if q < 0.7:
                out += bytes(rng.choice(letters[:26]) for _ in range(rng.randrange(1, mw + 1))) + b" "
            elif q < 0.85:
                out += b"\n"
            elif mw >= 3:
                out += rng.choice(("é".encode(), "ソ".encode(), "«".encode(), b" ", b"-"))
        return bytes(out) or b"x"

    def small(lo, hi):
        return rng.randrange(lo, hi + 1)

    def be16(v):
        return struct.pack(">h", v)

    def gen_line():
        if real_ops and rng.random() < 0.4:
            ln = bytearray(rng.choice(real_ops))
        else:
            base = bytearray(rng.choice(real_ops)) if real_ops else bytearray(25)
            base[0] = 1
            base[3:5] = be16(rng.choice((0, 1, 2, 3, 4, 6, 8, 10, -1, -3, small(0, 30))))
            base[5:7] = be16(rng.choice((0, 0, 1, 2, 3, 5, -1, small(0, 20))))
            base[7] = rng.choice((0, 0, 1, 1, 2, 2, 3, 4))
            base[8] = rng.choice((0, 1, 2, 3))
            base[9] = rng.choice((0, 2, 5, 10, 200))
            base[10:12] = be16(small(-60, 400))
            base[12:14] = be16(rng.choice((small(-80, 420), small(0, 60), 110, 300)))
            base[14:16] = be16(rng.choice((640, 390, 320, 200, 128, 100, 64, -1, small(40, 700))))
            base[16:18] = be16(rng.choice((384, 26, 52, 100, 150, 0, small(-20, 500), 40, 60)))
            base[18] = rng.choice((0, 1, 2))
            for k in range(19, 25):
                base[k] = rng.choice((0, 0xFF, 0x80, small(0, 255)))
            ln = base
        ln[1:3] = be16(small(0, 600))
        return bytes(ln)

    def width_of(line):
        return struct.unpack_from(">h", line, 14)[0]

    cases = []
    for ci in range(n_cases):
        lang = rng.choice((1, 1, 2, 2, 0, 3, 4, 5))
        scen = rng.choice((0xE, 0xE, 0xF, 0xF, 0, 3))
        mapno = rng.choice((0x57D, 0x57D, 0xC8, 0xC8, 0, 100))
        alt = rng.random() < 0.7
        flang = rng.choice((1, 1, 2, 0, 6, 8))
        every = rng.random() < 0.8
        lh = rng.choice((24.0, 20.0, 31.9))
        # The initial state.
        started = rng.random() < 0.75
        slots, arrays = [], []
        mode_all = rng.random() < 0.12  # every slot busy (IsSentenceActive true, ScriptSentence finds none)
        busy_p = 1.0 if mode_all else rng.choice((0.0, 0.2, 0.4, 0.7))
        for i in range(16):
            ln = gen_line()
            sl = [0] * SLOT_FIELDS
            sl[0] = i if rng.random() < 0.95 else small(0, 15)
            fade_in = struct.unpack_from(">h", ln, 3)[0]
            hold = struct.unpack_from(">h", ln, 5)[0]
            count = small(0, 6)
            mode = ln[7]
            fade_out = (int(fade_in / count) if count else 0) if mode == 2 else fade_in
            sl[4:SLOT_FIELDS] = [count, fade_in, hold, fade_out, mode, ln[8], ln[9],
                                 struct.unpack_from(">h", ln, 10)[0], struct.unpack_from(">h", ln, 12)[0],
                                 width_of(ln), struct.unpack_from(">h", ln, 16)[0],
                                 (ln[19] << 16) | (ln[20] << 8) | ln[21], (ln[22] << 16) | (ln[23] << 8) | ln[24],
                                 (1 if ln[18] else 0) | (2 if hold == 0 else 0) | (4 if fade_out > 0 else 0)]
            if rng.random() < 0.1:
                sl[17] = rng.randrange(8)
            busy = rng.random() < busy_p
            if busy:
                st = rng.choice((1, 1, 2, 2, 3, 3, 4, -1)) if rng.random() < 0.97 else 5
                sl[1] = st
                sl[2] = st if rng.random() < 0.7 else rng.choice((0, 1, 2, 3))
                sl[3] = rng.choice((0, max(fade_in - 1, 0), fade_in, max(hold - 1, 0), max(fade_out - 1, 0),
                                    small(0, 30), small(0, 3)))
            elif rng.random() < 0.6:
                sl[1:] = [0] * (SLOT_FIELDS - 1)
            slots.append(sl)
            if rng.random() < (0.995 if busy else 0.3):
                arrays.append([text(sl[13]).split(b"\n")[0][:50] if rng.random() < 0.97 else None
                               for _ in range(count + (small(0, 2) if rng.random() < 0.2 else 0))])
            else:
                arrays.append(None)
        # An aliased id frees another slot's array with this slot's count: keep it inside that array.
        for k, sl in enumerate(slots):
            if sl[0] != k and (arrays[sl[0]] is None or len(arrays[sl[0]]) < sl[4]):
                sl[0] = k
        # SetMenuNameInput's tables: [FieldClass+0x380] messages, the default names, the current names.
        def short():
            return bytes(rng.choice(letters[:52]) for _ in range(small(0, 12)))
        msgs = [short() for _ in range(small(2, 8))]
        defaults = [short() for _ in range(16)]
        names = [short() for _ in range(16)]
        # The operations.
        ops = []
        for _ in range(small(1, 50)):
            r = rng.random()
            o = {"op": 2, "a": [0, 0, 0, 0], "key": 0, "press": 0, "line": bytes(32), "text": None}
            if r < 0.12:
                o["op"] = 1
                ln = gen_line()
                o["line"] = ln + bytes(32 - len(ln))
                o["text"] = text(width_of(ln))
            elif r < 0.55:
                o["op"] = 2
                o["key"] = 1 if rng.random() < 0.25 else 0
                o["press"] = 1 if rng.random() < 0.15 else 0
            elif r < 0.85:
                o["op"] = 3
            elif r < 0.88:
                o["op"] = 10
                o["a"] = [small(0, len(msgs) - 1), small(0, len(msgs) - 1), small(0, 15), rng.choice((0, 1, 2))]
            else:
                o["op"] = rng.choice((4, 4, 4, 5, 6, 7, 8, 9, 9, 9, 9))
                o["a"] = [small(0, 15), rng.choice((0, 0, 1, 2, 3, 4)), 0, 0]
            ops.append(o)
        cases.append({"lang": lang, "scen": scen, "map": mapno, "alt": alt, "flang": flang, "every": every,
                      "lh": lh, "started": started, "slots": slots, "arrays": arrays, "ops": ops, "msgs": msgs,
                      "defaults": defaults, "names": names})
    return cases


def write_cases(path, cases):
    w = [struct.pack("<i", len(cases))]
    for c in cases:
        w.append(struct.pack("<6i2f", c["lang"], c["scen"], c["map"], 1 if c["alt"] else 0, c["flang"],
                             1 if c["every"] else 0, c["lh"], 1.0))
        w.append(struct.pack("<i", 1 if c["started"] else 0))
        for sl in c["slots"]:
            w.append(struct.pack("<18i", *sl))
        for a in c["arrays"]:
            if a is None:
                w.append(struct.pack("<i", -1))
            else:
                w.append(struct.pack("<i", len(a)))
                for s in a:
                    put_str(w, s)
        w.append(struct.pack("<i", len(c["msgs"])))
        for t in c["msgs"] + c["defaults"] + c["names"]:
            put_str(w, t)
        w.append(struct.pack("<i", len(c["ops"])))
        for o in c["ops"]:
            w.append(struct.pack("<5i", o["op"], *o["a"]))
            w.append(struct.pack("<2i", o["key"], o["press"]))
            w.append(struct.pack("<32i", *o["line"]))
            put_str(w, o["text"])
    open(path, "wb").write(b"".join(w))


class Reader:
    def __init__(self, b):
        self.b, self.p = b, 0

    def i(self):
        v = struct.unpack_from("<i", self.b, self.p)[0]
        self.p += 4
        return v

    def s(self):
        n = self.i()
        if n < 0:
            return None
        v = self.b[self.p:self.p + n]
        self.p += n
        return bytes(v)


def read_snap(r):
    started = r.i()
    slots = tuple(r.i() for _ in range(16 * SLOT_FIELDS))
    arrays = []
    for _ in range(16):
        n = r.i()
        arrays.append(None if n < 0 else tuple(r.s() for _ in range(n)))
    ret = r.i()
    calls = []
    for _ in range(r.i()):
        kind = r.i()
        args = tuple(r.i() for _ in range(r.i()))
        strs = tuple(r.s() for _ in range(r.i()))
        calls.append((kind, args, strs))
    return started, slots, tuple(arrays), ret, tuple(calls)


def run(e, cases_bin, reals, real_ops, td, n_cases, seed):
    cases = gen_cases(reals, real_ops, n_cases, seed)
    cin, cout = os.path.join(td, "cases.bin"), os.path.join(td, "out.bin")
    write_cases(cin, cases)
    canary = ["--canary"] if os.environ.get("EMU_CANARY") else []
    r = subprocess.run([cases_bin] + canary + [cin, cout], capture_output=True, text=True)
    if r.returncode:
        print("emu_fieldsent: fieldsent_cases failed (%d): %s" % (r.returncode, r.stderr.strip()[-400:]))
        return 1
    port = Reader(open(cout, "rb").read())

    st = {"calls": [], "op": None, "case": None, "low": False, "touch": 0, "sizes": {}}

    def cstr_b(a):
        if not a:
            return None
        out = bytearray()
        while True:
            c = e.r8(a + len(out))
            if not c:
                return bytes(out)
            out.append(c)

    def put(b):
        return e.alloc(len(b) + 17, b + bytes(17))

    def log(kind, args=(), strs=()):
        st["calls"].append((kind, tuple(s32(a) for a in args), tuple(strs)))

    def hk(name, fn):
        e.hook(e.syms[name], fn)

    glyph_cache = {}

    def h_glyph(m):
        w = glyph_width(s32(m.arg(1)), st["case"]["every"])
        if w is None:
            return 0
        if w not in glyph_cache:
            g = bytearray(0x40)
            struct.pack_into("<i", g, 8, w)
            g[0x14] = 1
            glyph_cache[w] = e.alloc(0x40, bytes(g))
        return glyph_cache[w]
    e.hook(0x36EFE8, h_glyph)

    def h_msg(m):
        log(1, (m.arg(1),))
        return put(st["op"]["text"] or b"")
    hk("_ZN10FieldClass14GetMessageDataEi", h_msg)
    hk("_ZN7MtxFont7SetSizeEib", lambda m: log(2, (m.arg(1), m.arg(2) & 1)) or 0)
    hk("_ZN3App17setMemoryListTypeEi", lambda m: 0)
    hk("_ZN3App19resetMemoryListTypeEv", lambda m: 0)

    def h_malloc(m):
        n = max(s32(m.arg(0)), 0)
        a = e.alloc(n + 16, bytes(n + 16))
        st["sizes"][a] = n // 8
        return a
    hk("_Z7_MALLOCi", h_malloc)
    hk("_Z5_FREEPv", lambda m: 0)
    hk("_Z7_STRDUPPKc", lambda m: put(cstr_b(m.arg(0)) or b""))

    def h_key(m):
        log(3, (m.arg(1),))
        return st["op"]["key"]
    hk("_ZN9GameClass10KeyTriggerEi", h_key)
    hk("_Z12GetTouchInfov", lambda m: st["touch"])
    hk("_ZN10FieldClass10AddTriggerEii", lambda m: log(4, (m.arg(1), m.arg(2))) or 0)
    hk("_ZN9GameClass10DrawWindowEP13MtxGraphics3Diiiii",
       lambda m: log(5, (m.arg(2), m.arg(3), m.arg(4), m.arg(5), e.uc.reg_read(UC_ARM64_REG_X6))) or 0)
    hk("_ZN13MtxGraphics3D10SetScissorEiiii", lambda m: log(6, (m.arg(1), m.arg(2), m.arg(3), m.arg(4))) or 0)
    hk("_ZN13MtxGraphics3D12ResetScissorEv", lambda m: log(7) or 0)

    def h_getcolor(m):
        a = tuple(s32(m.arg(i)) for i in range(1, 5))
        log(8, a)
        return color_hash(*a) & 0xFFFFFFFF
    hk("_ZN9GameClass8GetColorEiiii", h_getcolor)
    hk("_ZN9GameClass8SetColorEP13MtxGraphics3Di", lambda m: log(9, (m.arg(2),)) or 0)
    hk("_ZN9GameClass10DrawStringEP13MtxGraphics3DPKciii",
       lambda m: log(10, (m.arg(3), m.arg(4), m.arg(5)), (cstr_b(m.arg(2)),)) or 0)

    for name in ("glEnable", "glDisable", "glBindTexture", "glPushMatrix", "glPopMatrix", "glTranslatef",
                 "glVertexPointer", "glTexCoordPointer", "glEnableClientState", "glDisableClientState",
                 "glColor4f", "glDrawArrays"):
        e.hooks[name] = lambda m: 0  # MtxFont::DrawStringR's draw path (CreateStrParseMessage measures only)

    def name_of(m):
        return cstr_b(G + 0x1A180 + m * 0x4C4) or b""

    def h_parse(m):
        src = cstr_b(m.arg(1))
        log(12, (), (src,))
        return put(b"<" + (src or b"") + b"|" + name_of(st["op"]["a"][2]) + b">")
    hk("_ZN9GameClass22StrParseMessageOneLineEPKc", h_parse)

    def h_low(uc, access, addr, size, value, _):
        st["low"] = True
        uc.emu_stop()
    e.uc.hook_add(UC_HOOK_MEM_READ, h_low, begin=0, end=0xFFF)

    seen = set()

    def h_cov(uc, addr, size, _):
        seen.add(addr)
    for lo, hi in RANGES.values():
        e.uc.hook_add(UC_HOOK_CODE, h_cov, begin=lo, end=hi - 1)
        e.uc.ctl_remove_cache(lo, hi)

    def call(op, args):
        a = e.syms[SYM[op]]
        regs = [F] + list(args)
        for reg, v in zip(emu_core.ARGS, regs[:6]):
            e.uc.reg_write(reg, v & 0xFFFFFFFFFFFFFFFF)
        e.uc.reg_write(UC_ARM64_REG_SP, emu_core.STACK - 0x1000)
        e.uc.reg_write(UC_ARM64_REG_LR, emu_core.RET)
        try:
            e.uc.emu_start(a, emu_core.RET, count=LIMIT)
        except UcError as ex:
            raise RuntimeError("fault in %s: %s" % (NAMES[op], ex))
        if st["low"]:
            raise RuntimeError("%s loaded below 0x1000 at pc %#x" % (NAMES[op], e.uc.reg_read(UC_ARM64_REG_PC)))
        if e.uc.reg_read(UC_ARM64_REG_PC) != emu_core.RET:
            raise RuntimeError("%s did not return (pc %#x)" % (NAMES[op], e.uc.reg_read(UC_ARM64_REG_PC)))
        return e.uc.reg_read(emu_core.ARGS[0])

    def snap(ret):
        started = e.r8(F + 0x5B8)
        slots = tuple(e.r32(F + 0x5BC + 4 * k) for k in range(16 * SLOT_FIELDS))
        arrays = []
        for k in range(16):
            a = e.r64(F + 0xA40 + 8 * k)
            if not a:
                arrays.append(None)
                continue
            n = st["sizes"][a]
            arrays.append(tuple(cstr_b(e.r64(a + 8 * j)) for j in range(n)))
        return started, slots, tuple(arrays), ret, tuple(st["calls"])

    def draw_reads_null():
        for k in range(16):
            base = F + 0x5BC + 0x48 * k
            if e.r32(base + 4) != 0 and e.r32(base + 0x10) >= 1 and not e.r64(F + 0xA40 + 8 * k):
                return True
        return False

    def free_overruns(op, a):
        """A _FREE loop (lines[id][0 .. count-1] = NULL) would write past lines[id]'s allocation."""
        def over(k):
            base = F + 0x5BC + 0x48 * k
            i = e.r32(base)
            arr = e.r64(F + 0xA40 + 8 * i) if 0 <= i < 16 else 0
            return bool(arr) and e.r32(base + 0x10) > st["sizes"][arr]
        if op == 2:
            return e.r8(F + 0x5B8) != 0 and any(
                e.r32(F + 0x5BC + 0x48 * k + 4) != 0 and e.r32(F + 0x5BC + 0x48 * k + 8) == 0 and over(k)
                for k in range(16))
        if op == 5:
            return any(over(k) for k in range(16))
        if op == 6:
            return over(a[0])
        return False

    mark = e.heap
    dropped_free = 0
    mism = 0
    per = {}
    n_snaps = 0
    dropped = 0
    paths = {}
    for ci, c in enumerate(cases):
        e.heap = mark
        glyph_cache.clear()
        st["case"] = c
        st["sizes"] = {}
        e.w32(G + 0xC, c["lang"])
        e.w32(G + 0x19FE0, c["scen"])
        e.w32(F + 0xDC10, c["map"])
        holder = e.alloc(0x500, bytes(0x500))
        e.w64(holder + 0x4B0, e.alloc(0x100, bytes(0x100)) if c["alt"] else 0)
        e.w64(G + 0x172F8, holder)
        fnt = e.alloc(0x800, bytes(0x800))
        e.uc.mem_write(fnt + 0x10, struct.pack("<f", c["lh"]))
        e.uc.mem_write(fnt + 0xE8, struct.pack("<f", 1.0))
        e.w32(fnt + 0xA0, c["flang"])
        e.w64(APP + 8, fnt)
        st["touch"] = e.alloc(0x40, bytes(0x40))
        tab = e.alloc(8 * len(c["msgs"]) + 8)
        for k, t in enumerate(c["msgs"]):
            e.w64(tab + 8 * k, put(t))
        e.w64(F + 0x380, tab)
        dtab = e.alloc(8 * 16 + 8)
        for k, t in enumerate(c["defaults"]):
            e.w64(dtab + 8 * k, put(t))
        e.w64(G + 0x213E0, dtab)
        for k, t in enumerate(c["names"]):
            e.uc.mem_write(G + 0x1A180 + k * 0x4C4, t + bytes(0x30 - len(t)))
        e.uc.mem_write(MENU + 0x5B0, bytes(0x40))
        e.uc.mem_write(F + 0x5B8, bytes([1 if c["started"] else 0, 0, 0, 0]))
        for k, sl in enumerate(c["slots"]):
            for j, v in enumerate(sl):
                e.w32(F + 0x5BC + 0x48 * k + 4 * j, v)
        for k, a in enumerate(c["arrays"]):
            if a is None:
                e.w64(F + 0xA40 + 8 * k, 0)
                continue
            arr = e.alloc(8 * len(a) + 8, bytes(8 * len(a) + 8))
            st["sizes"][arr] = len(a)
            for j, s in enumerate(a):
                if s is not None:
                    e.w64(arr + 8 * j, put(s))
            e.w64(F + 0xA40 + 8 * k, arr)
        oi = -1
        for oi, o in enumerate(c["ops"]):
            st["op"] = o
            st["calls"] = []
            st["low"] = False
            e.uc.mem_write(st["touch"] + 0x10, bytes([o["press"]]))
            op = o["op"]
            if op == 3 and draw_reads_null():
                # A busy slot whose array is NULL (after ReleaseSentence(slot) / InitSentence): the original's
                # DrawString argument loads through NULL (0x3c72b8). Both sides skip the operation.
                op = 0
                dropped += 1
            if op and free_overruns(op, o["a"]):
                # Only reachable through an aliased slot id (+0) whose array is shorter than this slot's count:
                # the original writes NULLs past the allocation. Both sides skip the operation.
                op = 0
                dropped_free += 1
            if op == 1:
                args = [put(o["line"])]
            elif op == 3:
                args = [0x7777000]
            elif op in (6, 9):
                args = [F + 0x5BC + 0x48 * o["a"][0], o["a"][1]]
            elif op == 10:
                args = list(o["a"])
            else:
                args = []
            if op == 2:
                for k in range(16):
                    s_ = e.r32(F + 0x5BC + 0x48 * k + 4)
                    if s_:
                        paths[s_] = paths.get(s_, 0) + 1
            raw = call(op, args) if op else 0
            ret = 0
            if op == 1:
                ret = -1 if raw == 0 else (raw - (F + 0x5BC)) // 0x48
            elif op == 4:
                ret = s32(raw) & 1
            if op == 10:
                mm = o["a"][2]
                log(11, (e.r32(MENU + 0x5E0), e.r32(MENU + 0x5E4)),
                    (cstr_b(MENU + 0x5B0), cstr_b(e.r64(MENU + 0x5D8)), cstr_b(e.r64(MENU + 0x5E8)), name_of(mm)))
            mine = snap(ret)
            theirs = read_snap(port)
            n_snaps += 1
            t = per.setdefault(op, [0, 0])
            t[0] += 1
            if mine != theirs:
                t[1] += 1
                mism += 1
                if mism <= 6:
                    labels = ("started", "slots", "arrays", "ret", "calls")
                    print("emu_fieldsent: MISMATCH case %d op %d %s:" % (ci, oi, NAMES.get(op, "skipped")))
                    for i in range(5):
                        if mine[i] != theirs[i]:
                            p, m = theirs[i], mine[i]
                            if i == 1:
                                p = [(k // SLOT_FIELDS, k % SLOT_FIELDS, p[k], m[k]) for k in range(len(m)) if p[k] != m[k]]
                                m = "(slot, field, port, emu) above"
                            print("   %s: port %r\n   %s  emu %r" % (labels[i], p, " " * len(labels[i]), m))
                break
        else:
            continue
        for _ in range(oi + 1, len(c["ops"])):
            read_snap(port)
    for op in sorted(per):
        print("emu_fieldsent: %-22s %6d ops, %d mismatches" % (NAMES.get(op, "skipped"), per[op][0], per[op][1]))
    for s_ in (1, 2, 3):
        print("emu_fieldsent: MoveSentence slot in state %d: %d" % (s_, paths.get(s_, 0)))
    for nm, (lo, hi) in RANGES.items():
        n = (hi - lo) // 4
        missing = [hex(x) for x in range(lo, hi, 4) if x not in seen]
        if os.environ.get("EMU_MISSING") and missing:
            print("emu_fieldsent: missing", nm, " ".join(missing))
        print("emu_fieldsent: coverage %-22s %d / %d instructions%s" % (nm, n - len(missing), n,
              (" (not run: %s)" % " ".join(missing[:12])) if missing else ""))
    print("emu_fieldsent: %d real SENTENCE lines used as templates" % len(real_ops))
    print("emu_fieldsent: %d DrawSentence operations skipped (a busy slot with a NULL line array: the original "
          "loads through NULL)" % dropped)
    print("emu_fieldsent: %d operations skipped (a _FREE loop would write past an aliased slot's line array)"
          % dropped_free)
    print("emu_fieldsent: %d cases, %d operations, %d mismatches" % (len(cases), n_snaps, mism))
    return 1 if mism else 0


if __name__ == "__main__":
    sys.exit(main())
