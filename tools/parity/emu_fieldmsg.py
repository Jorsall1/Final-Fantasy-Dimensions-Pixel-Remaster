#!/usr/bin/env python3
"""emu_fieldmsg.py -- FieldClass's message window state machine (game/field_msg.cpp, M68).

Each case is a FieldClass message state (FieldClass+0x340..0x3d8: the window info, its lines array and
speaker name, the choice info) and a sequence of operations. The original runs under unicorn and the port
(tools/parity/fieldmsg_cases) runs the same sequence; after every operation the whole state, the touch
byte MoveMessage clears, App+0x30, the return value and the log of every outside call (in order, with
arguments) must be identical.

   1 SetMessage(src, id, pos, auto, speed, align, flags, speed_const, keep)   @ 0x3c45bc
   2 MoveMessage()                    @ 0x3c4c3c   (key = KeyTrigger's answer, touch +4 / +0x10 / +0x14)
   3 SetMessageYesNo(src, id, pos)    @ 0x3c4550
   4 StartMessageSelect()             @ 0x3c490c
   5 MoveMessageSelect()              @ 0x3c5834   (MenuWidget::Update leaves +0x40 / +0x44 / +0x48)
   6 DrawMessage(gfx)                 @ 0x3c5184
   7 InitMessage @ 0x3af710   8 InitMessageInfo @ 0x3af71c   9 ReleaseMessage @ 0x3b0a5c
  10 SetMessageFlags @ 0x3bdd74   11 SetMessageNextMode @ 0x3bdd98   12 IsMessageFlags @ 0x3bdda0
  13 InitSelectInfo @ 0x3c44f8   14 SetDivergeInfo @ 0x3c450c   15 SetDivergeParam @ 0x3c4520
  16 SetDivergeInfoItem @ 0x3c4530   17 SetMessageDiverge @ 0x3c453c   18 IsMessageActive @ 0x3c4c2c
  19 GetMessageWindowStartY @ 0x3c5168   20 IsSelectReturnEnabled @ 0x3c5828

Hooked (and logged): FieldClass::GetMessageData(src, id) / GetMessageNameData (the op's text / name; M66
verified them), GetMessageData(id) (label table[id mod n]), GameClass::GetSystemMessage (system table),
MtxFont::SetSize (logged only: the font stays as the case built it), GameClass::KeyTrigger, GetTouchInfo,
FieldClass::AddTrigger, GameClass::GetStringWidth (a byte hash), the MenuWidget / JobsMenuListControl calls
of StartMessageSelect (the list item's fields are read back after MenuWidget::AddItem), MenuWidget::Update,
SetTriggerSelectEnd, ResetSystemMenuState / ResetSystemMenuButtonState, DrawMessageName / DrawMessageText /
GetIconSize / DrawIcon. MtxFont::GetUniCharGlyph is emu_font's hash glyph, so CalcStrLineCount /
CreateStrParseMessage (M67) run for real. _MALLOC returns zeroed memory, _STRDUP copies, _FREE does nothing.

Text: real msg*.dat / system_message.dat strings and generated ones. The window constants
(field_constant.dat +0x6b..+0x70) are the shipped ones in half the cases and random small values otherwise.

usage: emu_fieldmsg.py <libjniproxy.so> <main.obb> <fieldmsg_cases> [cases] [seed]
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
from unicorn.arm64_const import UC_ARM64_REG_LR, UC_ARM64_REG_PC, UC_ARM64_REG_S0, UC_ARM64_REG_S1, \
    UC_ARM64_REG_SP, UC_ARM64_REG_X6, UC_ARM64_REG_X7

G = emu_core.GAME
F = G + 0x350D0             # FieldClass
APP = emu_core.GAME_HOLDER  # App: +0 GameClass *, +8 MtxFont *, +0x30 flags
LIMIT = 20_000_000
NAMES = {1: "SetMessage", 2: "MoveMessage", 3: "SetMessageYesNo", 4: "StartMessageSelect", 5: "MoveMessageSelect",
         6: "DrawMessage", 7: "InitMessage", 8: "InitMessageInfo", 9: "ReleaseMessage", 10: "SetMessageFlags",
         11: "SetMessageNextMode", 12: "IsMessageFlags", 13: "InitSelectInfo", 14: "SetDivergeInfo",
         15: "SetDivergeParam", 16: "SetDivergeInfoItem", 17: "SetMessageDiverge", 18: "IsMessageActive",
         19: "GetMessageWindowStartY", 20: "IsSelectReturnEnabled"}
SYM = {1: "_ZN10FieldClass10SetMessageEiiiiiiibb", 2: "_ZN10FieldClass11MoveMessageEv",
       3: "_ZN10FieldClass15SetMessageYesNoEiii", 4: "_ZN10FieldClass18StartMessageSelectEv",
       5: "_ZN10FieldClass17MoveMessageSelectEv", 6: "_ZN10FieldClass11DrawMessageEP13MtxGraphics3D",
       7: "_ZN10FieldClass11InitMessageEv", 8: "_ZN10FieldClass15InitMessageInfoEv",
       9: "_ZN10FieldClass14ReleaseMessageEv", 10: "_ZN10FieldClass15SetMessageFlagsEib",
       11: "_ZN10FieldClass18SetMessageNextModeEi", 12: "_ZN10FieldClass14IsMessageFlagsEi",
       13: "_ZN10FieldClass14InitSelectInfoEv", 14: "_ZN10FieldClass14SetDivergeInfoEiiii",
       15: "_ZN10FieldClass15SetDivergeParamEiii", 16: "_ZN10FieldClass18SetDivergeInfoItemEii",
       17: "_ZN10FieldClass17SetMessageDivergeEi", 18: "_ZN10FieldClass15IsMessageActiveEv",
       19: "_ZN10FieldClass22GetMessageWindowStartYEv", 20: "_ZN10FieldClass21IsSelectReturnEnabledEv"}
RANGES = {"InitMessage": (0x3AF710, 0x3AF71C), "InitMessageInfo": (0x3AF71C, 0x3AF760),
          "ReleaseMessage": (0x3B0A5C, 0x3B0AF0), "SetMessageFlags": (0x3BDD74, 0x3BDD98),
          "SetMessageNextMode": (0x3BDD98, 0x3BDDA0), "IsMessageFlags": (0x3BDDA0, 0x3BDDB0),
          "InitSelectInfo": (0x3C44F8, 0x3C450C), "SetDivergeInfo": (0x3C450C, 0x3C4520),
          "SetDivergeParam": (0x3C4520, 0x3C4530), "SetDivergeInfoItem": (0x3C4530, 0x3C453C),
          "SetMessageDiverge": (0x3C453C, 0x3C4550), "SetMessageYesNo": (0x3C4550, 0x3C45BC),
          "SetMessage": (0x3C45BC, 0x3C490C), "StartMessageSelect": (0x3C490C, 0x3C4C2C),
          "IsMessageActive": (0x3C4C2C, 0x3C4C3C), "MoveMessage": (0x3C4C3C, 0x3C5168),
          "GetMessageWindowStartY": (0x3C5168, 0x3C5184), "DrawMessage": (0x3C5184, 0x3C52AC),
          "IsSelectReturnEnabled": (0x3C5828, 0x3C5834), "MoveMessageSelect": (0x3C5834, 0x3C58B0)}
SHIPPED = (8, 2, 12, 0, 3)  # field_constant.dat +0x6b, +0x6c, +0x6d, +0x6e, +0x70


def s32(v):
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v >> 31 else v


def str_width(b):
    """GameClass::GetStringWidth's stand-in (fieldmsg_cases.cpp StrWidth)."""
    if b is None:
        return 0
    w = 0
    for c in b:
        w += (c * 7 + 3) % 11 + 4
    return s32(w)


def put_str(w, s):
    if s is None:
        w.append(struct.pack("<i", -1))
    else:
        w.append(struct.pack("<i", len(s)) + s)


def main():
    so, obb_path, cases_bin = sys.argv[1:4]
    n_cases = int(sys.argv[4]) if len(sys.argv) > 4 else 2000
    seed = int(sys.argv[5]) if len(sys.argv) > 5 else 68
    ob = obbmod.Obb(obb_path)
    # Words of 13+ bytes can be wider than SetMessage's 0x18c limit with the hash glyphs (up to 32 px): DrawStringR
    # would repeat its empty line forever (emu_font covers that path), so such strings are not used here.
    reals = [s for s in real_strings(ob) if s and len(s) < 0x300 and not any(0xF8 <= c <= 0xFB for c in s)
             and max(len(w) for w in s.replace(b"\n", b" ").split(b" ")) <= 12]
    fconst = ob.read("field_constant.dat")
    e = emu_core.Emu(so)
    with tempfile.TemporaryDirectory() as td:
        return run(e, cases_bin, reals, fconst, td, n_cases, seed)


def gen_cases(reals, n_cases, seed):
    rng = random.Random(seed)
    letters = b"abcdefghijklmnopqrstuvwxyz ABCDEFGHIJKLMNOPQRSTUVWXYZ.,!?'"

    def text():
        r = rng.random()
        if r < 0.55 and reals:
            return rng.choice(reals)
        out = bytearray()
        for _ in range(rng.randrange(1, 12)):
            q = rng.random()
            if q < 0.7:
                out += bytes(rng.choice(letters) for _ in range(rng.randrange(1, 11))) + b" "  # words under 0x18c px: no endless DrawStringR line
            elif q < 0.85:
                out += b"\n"
            else:
                out += rng.choice(("é".encode(), "ソ".encode(), "«".encode(), b" ", b"-"))
        return bytes(out) or b"x"

    def small(lo, hi):
        return rng.randrange(lo, hi + 1)

    cases = []
    for ci in range(n_cases):
        k = SHIPPED if rng.random() < 0.5 else (small(0, 15), small(0, 4), small(0, 14), small(0, 4), small(1, 5))
        lang = rng.choice((0, 1, 1, 2, 3, 4, 5, 1))
        flang = rng.choice((1, 1, 2, 0, 6, 8))
        lh, sc = rng.choice((24.0, 20.0, 31.9)), rng.choice((1.0, 1.5, 2.0))
        every = rng.random() < 0.8
        # The initial state.
        pl = k[4]
        st = {}
        nlines = small(1, 9)
        lines = [text().split(b"\n")[0][:60] for _ in range(nlines)]
        st["lines"] = lines if rng.random() < 0.9 else None
        st["count"] = nlines if st["lines"] is not None else 0
        st["state"] = rng.choice((0, 0, 1, 2, 3, 3, 4, 5, 6, -1))
        st["next"] = st["state"] if rng.random() < 0.6 else rng.choice((0, 1, 2, 3, 4, 5))
        st["speed"] = rng.choice((0, 0, 1, 2, 3, 4, 5, -1, k[3]))
        st["flags"] = rng.randrange(16) if rng.random() < 0.8 else rng.getrandbits(8)
        st["align"] = rng.choice((0x11, 0x12, 0x14, 0x21, 0x41, 0x24))
        st["page"] = small(0, max(0, (nlines - 1) // max(pl, 1))) if rng.random() < 0.9 else small(0, 4)
        st["shown"] = small(0, pl)
        st["chars"] = small(0, 8)
        st["timer"] = small(0, 20)
        st["auto"] = rng.choice((0, 0, 0, 1, 2, 5))
        st["pos"] = rng.choice((0, 1, 1, 2))
        st["name"] = rng.choice((None, b"", b"Aigis", text()[:20]))
        st["sel"] = [rng.choice((0, 1)), rng.randrange(4), small(0, 3), 0, small(0, 3), small(0, 3)]
        st["div"] = [(small(0, 400), small(-1, 60)) for _ in range(6)]
        if st["state"] == 1 and st["count"] < 1:
            st["state"] = 3
        widget = rng.random() < 0.5
        hide = rng.random() < 0.3
        labels = [text().split(b"\n")[0][:40] for _ in range(small(1, 6))]
        sysm = [b"?", rng.choice((b"Yes", b"Oui", b"Ja")), rng.choice((b"No", b"Non", b"Nein"))]
        # The operations: a message's life (set, ticks, select) mixed with the small setters.
        ops = []
        n_ops = small(1, 40)
        for _ in range(n_ops):
            r = rng.random()
            o = {"op": 2, "a": [0] * 9, "key": 0, "touch": (0, 0, 0), "text": None, "name": None, "upd": (0, 0, 0)}
            if r < 0.12:
                o["op"] = 1
                o["a"] = [rng.choice((0, 1, 0)), small(0, 300), rng.choice((0, 1, 2)), rng.choice((0, 0, 0, 1, 3, 10)),
                          rng.choice((0, 0, 1, 2, 3, 4, 7)), rng.choice((0x11, 0x12, 0x21, 0x41)),
                          rng.choice((6, 6, 2, 4, 0, 1, 3, 5, 7, 14)), rng.choice((1, 1, 0)), rng.choice((0, 0, 0, 1))]
                o["text"], o["name"] = text(), rng.choice((b"", b"", b"Rex", text()[:24]))
            elif r < 0.7:
                o["op"] = 2
                o["key"] = 1 if rng.random() < 0.25 else 0
                o["touch"] = tuple(1 if rng.random() < 0.15 else 0 for _ in range(3))
            elif r < 0.73:
                o["op"] = 3
                o["a"][:3] = [rng.choice((0, 1)), small(0, 300), rng.choice((0, 1))]
                o["text"], o["name"] = text(), b""
            elif r < 0.78:
                o["op"] = 4
            elif r < 0.83:
                o["op"] = 5
                o["upd"] = (rng.choice((0, 1, 1, 2)), rng.choice((0, 1, 1, 3)), small(-1, 5))
            elif r < 0.88:
                o["op"] = 6
            else:
                o["op"] = rng.choice((7, 8, 9, 10, 10, 11, 11, 12, 13, 14, 15, 15, 16, 17, 18, 19, 20))
                if o["op"] == 10:
                    o["a"][:2] = [rng.choice((1, 2, 4, 8, 8, 3, 0xff)), rng.choice((0, 1))]
                elif o["op"] == 11:
                    o["a"][0] = rng.choice((0, 1, 2, 3, 4, 5))
                elif o["op"] == 12:
                    o["a"][0] = rng.choice((1, 2, 4, 8, 6))
                elif o["op"] == 14:
                    o["a"][:4] = [rng.choice((0, 1)), small(0, 3), rng.choice((2, 2, 1, 3, 4, 5)), rng.choice((0, 1))]
                elif o["op"] == 15:
                    o["a"][:3] = [small(0, 5), small(-1, 300), small(-1, 80)]
                elif o["op"] == 16:
                    o["a"][:2] = [small(-5, 5), small(-5, 5)]
                elif o["op"] == 17:
                    o["a"][0] = rng.choice((0, 1, 2))
            if o["op"] == 7:  # InitMessage NULLs the lines array but keeps the count: only as the last op
                o["op"] = 8
            ops.append(o)
        if rng.random() < 0.15:
            ops.append({"op": 7, "a": [0] * 9, "key": 0, "touch": (0, 0, 0), "text": None, "name": None,
                        "upd": (0, 0, 0)})
        # Yes / No lists always have 2 rows (StartMessageSelect writes two slots of an n-slot array).
        cases.append({"k": k, "lang": lang, "flang": flang, "lh": lh, "sc": sc, "every": every, "st": st,
                      "widget": widget, "hide": hide, "labels": labels, "sys": sysm, "ops": ops})
    return cases


def write_cases(path, cases):
    w = []
    w.append(struct.pack("<i", len(cases)))
    for c in cases:
        st = c["st"]
        w.append(struct.pack("<5B", *c["k"]))
        w.append(struct.pack("<3i2f", c["lang"], c["flang"], 1 if c["every"] else 0, c["lh"], c["sc"]))
        w.append(struct.pack("<12i", st["state"], st["next"], st["speed"], st["flags"], st["align"], st["page"],
                             st["shown"], st["chars"], st["timer"], st["auto"], st["pos"], st["count"]))
        if st["lines"] is None:
            w.append(struct.pack("<i", -1))
        else:
            w.append(struct.pack("<i", len(st["lines"])))
            for s in st["lines"]:
                put_str(w, s)
        put_str(w, st["name"])
        w.append(struct.pack("<6i", *st["sel"]))
        for a, b in st["div"]:
            w.append(struct.pack("<2i", a, b))
        w.append(struct.pack("<2i", 1 if c["widget"] else 0, 1 if c["hide"] else 0))
        w.append(struct.pack("<i", len(c["labels"])))
        for s in c["labels"]:
            put_str(w, s)
        for s in c["sys"]:
            put_str(w, s)
        w.append(struct.pack("<i", len(c["ops"])))
        for o in c["ops"]:
            w.append(struct.pack("<10i", o["op"], *o["a"]))
            w.append(struct.pack("<4i", o["key"], *o["touch"]))
            w.append(struct.pack("<3i", *o["upd"]))
            put_str(w, o["text"])
            put_str(w, o["name"])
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
    """One snapshot as the port writes it (fieldmsg_cases.cpp PutSnap)."""
    ints = tuple(r.i() for _ in range(12))
    arr = r.i()
    lines = None
    if arr >= 0:
        lines = tuple(r.s() for _ in range(arr))
    name = r.s()
    sel = tuple(r.i() for _ in range(6 + 16))
    extra = (r.i(), r.i(), r.i())  # touch +0x14, App+0x30, return
    calls = []
    for _ in range(r.i()):
        kind = r.i()
        args = tuple(r.i() for _ in range(r.i()))
        strs = tuple(r.s() for _ in range(r.i()))
        calls.append((kind, args, strs))
    return ints, lines, name, sel, extra, tuple(calls)


def f2i(f):
    return struct.unpack("<i", struct.pack("<f", f))[0]


def run(e, cases_bin, reals, fconst, td, n_cases, seed):
    cases = gen_cases(reals, n_cases, seed)
    cin, cout = os.path.join(td, "cases.bin"), os.path.join(td, "out.bin")
    write_cases(cin, cases)
    canary = ["--canary"] if os.environ.get("EMU_CANARY") else []
    r = subprocess.run([cases_bin] + canary + [cin, cout], capture_output=True, text=True)
    if r.returncode:
        print("emu_fieldmsg: fieldmsg_cases failed (%d): %s" % (r.returncode, r.stderr.strip()[-400:]))
        return 1
    port = Reader(open(cout, "rb").read())

    st = {"calls": [], "op": None, "case": None, "low": False, "touch": 0, "widget_obj": 0, "item": 0}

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

    def h_msg2(m):
        log(1, (m.arg(1), m.arg(2)))
        return put(st["op"]["text"] or b"")
    hk("_ZN10FieldClass14GetMessageDataEii", h_msg2)

    def h_name(m):
        log(2, (m.arg(1), m.arg(2)))
        return put(st["op"]["name"] or b"")
    hk("_ZN10FieldClass18GetMessageNameDataEii", h_name)

    def h_msg1(m):
        i = s32(m.arg(1))
        log(3, (i,))
        lab = st["case"]["labels"]
        return put(lab[i % len(lab)] or b"")
    hk("_ZN10FieldClass14GetMessageDataEi", h_msg1)

    def h_sys(m):
        i = s32(m.arg(1))
        log(4, (i,))
        return put(st["case"]["sys"][i] if 0 <= i < 3 else b"")
    hk("_ZN9GameClass16GetSystemMessageEi", h_sys)

    def h_size(m):
        log(5, (m.arg(1), m.arg(2) & 1))
        return 0
    hk("_ZN7MtxFont7SetSizeEib", h_size)
    hk("_ZN3App17setMemoryListTypeEi", lambda m: 0)
    for name in ("glEnable", "glDisable", "glBindTexture", "glPushMatrix", "glPopMatrix", "glTranslatef",
                 "glVertexPointer", "glTexCoordPointer", "glEnableClientState", "glDisableClientState",
                 "glColor4f", "glDrawArrays"):
        e.hooks[name] = lambda m: 0
    hk("_ZN3App19resetMemoryListTypeEv", lambda m: 0)
    hk("_Z7_MALLOCi", lambda m: e.alloc(max(s32(m.arg(0)), 0) + 16, bytes(max(s32(m.arg(0)), 0) + 16)))
    hk("_Z5_FREEPv", lambda m: 0)
    hk("_Z7_STRDUPPKc", lambda m: put(cstr_b(m.arg(0)) or b""))

    def h_key(m):
        log(6, (m.arg(1),))
        return st["op"]["key"]
    hk("_ZN9GameClass10KeyTriggerEi", h_key)
    hk("_Z12GetTouchInfov", lambda m: st["touch"])

    def h_trig(m):
        log(7, (m.arg(1), m.arg(2)))
        return 0
    hk("_ZN10FieldClass10AddTriggerEii", h_trig)

    def h_width(m):
        log(8)
        return str_width(cstr_b(m.arg(1)))
    hk("_ZN9GameClass14GetStringWidthEPKc", h_width)

    def h_release(m):
        log(9)
        return 0
    hk("_ZN19JobsMenuListControl7ReleaseEv", h_release)

    def h_rsmbs(m):
        log(10, (m.arg(1), m.arg(2) & 1))
        return 0
    hk("_ZN10FieldClass26ResetSystemMenuButtonStateEib", h_rsmbs)
    hk("_ZN10MenuWidget5ClearEv", lambda m: log(11) or 0)
    hk("_ZN10MenuWidget10InitializeEv", lambda m: 0)
    hk("_ZN8MenuItemC2Ev", lambda m: 0)
    vt = e.r64(0x45CA70)
    e.hook(e.r64(vt + 0x20), lambda m: 0)  # the list's virtual +0x10 slot (its Initialize)

    def h_create(m):
        n = max(s32(m.arg(1)), 0)
        e.w64(m.arg(0) + 0xC8, e.alloc(n * 0x18 + 0x18, bytes(n * 0x18 + 0x18)))
        st["labels"] = []
        return 0
    hk("_ZN19JobsMenuListControl6CreateEi", h_create)

    def h_rowmsg(m):
        st["labels"].append((e.r8(m.arg(0)), cstr_b(m.arg(1))))
        return 0
    hk("_ZN19JobsMenuListControl16JobsMenuListItem10SetMessageEPKc", h_rowmsg)

    def h_additem(m):
        it = m.arg(1)
        rf = lambda o: struct.unpack("<i", e.uc.mem_read(it + o, 4))[0]
        args = (rf(0x18), rf(0x28), rf(0x2C), rf(0x30), rf(0x34), rf(0x8), rf(0xA4), rf(0xA8), e.r8(it + 0xB1),
                e.r8(it + 0xF5), rf(0xD0), rf(0xD4), rf(0xD8), rf(0xDC), rf(0xE0), rf(0xF8)) + \
            tuple(b for b, _ in st["labels"])
        log(12, args, [s for _, s in st["labels"]])
        return 0
    hk("_ZN10MenuWidget7AddItemEP8MenuItem", h_additem)

    def h_update(m):
        log(13)
        u = st["op"]["upd"]
        w = m.arg(0)
        e.w32(w + 0x40, u[0])
        e.w32(w + 0x44, u[1])
        e.w32(w + 0x48, u[2])
        return 0
    hk("_ZN10MenuWidget6UpdateEv", h_update)
    hk("_ZN10FieldClass19SetTriggerSelectEndEi", lambda m: log(14, (m.arg(1),)) or 0)
    hk("_ZN10FieldClass20ResetSystemMenuStateEv", lambda m: log(15) or 0)
    hk("_ZN10FieldClass15DrawMessageNameEP13MtxGraphics3Dii", lambda m: log(16, (m.arg(2), m.arg(3))) or 0)
    hk("_ZN10FieldClass15DrawMessageTextEP13MtxGraphics3Dii", lambda m: log(17, (m.arg(2), m.arg(3))) or 0)
    hk("_ZN9GameClass11GetIconSizeEiRiS0_", lambda m: log(18, (m.arg(1),)) or 0)

    def h_icon(m):
        f = lambda r: s32(e.uc.reg_read(r))
        log(19, (m.arg(2), f(UC_ARM64_REG_S0), f(UC_ARM64_REG_S1), m.arg(3), m.arg(4), m.arg(5),
                 e.uc.reg_read(UC_ARM64_REG_X6)))
        return 0
    hk("_ZN9GameClass8DrawIconEP13MtxGraphics3Diffiiii", h_icon)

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
        sp = emu_core.STACK - 0x1000
        if op == 1:  # SetMessage: x6 / x7, then the two bools on the stack
            e.uc.reg_write(UC_ARM64_REG_X6, regs[6] & 0xFFFFFFFFFFFFFFFF)
            e.uc.reg_write(UC_ARM64_REG_X7, regs[7] & 0xFFFFFFFFFFFFFFFF)
            e.uc.mem_write(sp, struct.pack("<QQ", regs[8] & 1, regs[9] & 1))
        e.uc.reg_write(UC_ARM64_REG_SP, sp)
        e.uc.reg_write(UC_ARM64_REG_LR, emu_core.RET)
        try:
            e.uc.emu_start(a, emu_core.RET, count=LIMIT)
        except UcError as ex:
            raise RuntimeError("fault in %s: %s" % (NAMES[op], ex))
        if st["low"]:
            raise RuntimeError("%s loaded below 0x1000 at pc %#x" % (NAMES[op], e.uc.reg_read(UC_ARM64_REG_PC)))
        if e.uc.reg_read(UC_ARM64_REG_PC) != emu_core.RET:
            raise RuntimeError("%s did not return (pc %#x, text %r)" % (NAMES[op], e.uc.reg_read(UC_ARM64_REG_PC), st["op"]["text"]))
        return s32(e.uc.reg_read(emu_core.ARGS[0]))

    def snap(ret):
        ints = tuple(e.r32(F + 0x340 + 4 * i) for i in range(12))
        arr = e.r64(F + 0x370)
        lines = None
        if arr:
            n = max(0, min(ints[11], 512))
            lines = tuple(cstr_b(e.r64(arr + 8 * i)) for i in range(n))
        name = cstr_b(e.r64(F + 0x378))
        sel = tuple(e.r32(F + 0x390 + 4 * i) for i in range(6)) + \
            tuple(e.r32(F + 0x3A8 + 4 * i) for i in range(16))
        extra = (e.r8(st["touch"] + 0x14), e.r32(APP + 0x30), ret)
        return ints, lines, name, sel, extra, tuple(st["calls"])

    mark = e.heap
    dropped = 0
    dropped_typing = 0
    mism = 0
    per = {}
    n_snaps = 0
    states = {}
    for ci, c in enumerate(cases):
        e.heap = mark
        glyph_cache.clear()
        st["case"] = c
        s = c["st"]
        # GameClass / App / font / constants.
        cfg = e.alloc(len(fconst) + 16, fconst + bytes(16))
        for off, v in zip((0x6B, 0x6C, 0x6D, 0x6E, 0x70), c["k"]):
            e.uc.mem_write(cfg + off, bytes([v]))
        e.w64(G + 0x44C90, cfg)
        e.w32(G + 0xC, c["lang"])
        fnt = e.alloc(0x800, bytes(0x800))
        e.uc.mem_write(fnt + 0x10, struct.pack("<f", c["lh"]))
        e.uc.mem_write(fnt + 0xE8, struct.pack("<f", c["sc"]))
        e.w32(fnt + 0xA0, c["flang"])
        e.w64(APP + 8, fnt)
        e.w32(APP + 0x30, 0)
        st["touch"] = e.alloc(0x40, bytes(0x40))
        # FieldClass.
        e.uc.mem_write(F + 0x340, bytes(0xA0))
        vals = (s["state"], s["next"], s["speed"], s["flags"], s["align"], s["page"], s["shown"], s["chars"],
                s["timer"], s["auto"], s["pos"], s["count"])
        for i, v in enumerate(vals):
            e.w32(F + 0x340 + 4 * i, v)
        if s["lines"] is not None:
            arr = e.alloc(8 * len(s["lines"]) + 8, bytes(8 * len(s["lines"]) + 8))
            for i, ln in enumerate(s["lines"]):
                if ln is not None:
                    e.w64(arr + 8 * i, put(ln))
            e.w64(F + 0x370, arr)
        e.w64(F + 0x378, put(s["name"]) if s["name"] is not None else 0)
        for i, v in enumerate(s["sel"]):
            e.w32(F + 0x390 + 4 * i, v)
        for i, (a, b) in enumerate(s["div"]):
            e.w32(F + 0x3A8 + 8 * i, a)
            e.w32(F + 0x3AC + 8 * i, b)
        for off in range(0x3D8, 0x428, 4):  # past InitSelectInfo's range (SetDivergeParam rows 6..15)
            e.w32(F + off, 0)
        widget = e.alloc(0x100, bytes(0x100))
        e.w64(F + 0xFC00, widget)
        e.w64(F + 0xFC08, e.alloc(0x120, bytes(0x120)) if c["widget"] else 0)
        e.uc.mem_write(F + 0x5B0, bytes([1 if c["hide"] else 0, 0]))
        alloc_n = len(s["lines"]) if s["lines"] is not None else -1

        def typing_reads_outside(n_alloc):
            pl = c["k"][4]
            state, nxt = e.r32(F + 0x340), e.r32(F + 0x344)
            page, count = e.r32(F + 0x354), e.r32(F + 0x36C)
            m = nxt if nxt != state else state
            if m != 1:
                return False
            if state == 2 and nxt != state:
                page = s32(page + 1)
            line = max(s32(min(s32(page * pl + min(pl, s32(count - s32(page * pl)))), count) - 1), 0)
            return n_alloc < 0 or line >= n_alloc
        for oi, o in enumerate(c["ops"]):
            st["op"] = o
            st["calls"] = []
            st["low"] = False
            e.uc.mem_write(st["touch"] + 4, bytes([o["touch"][0]]))
            e.uc.mem_write(st["touch"] + 0x10, bytes([o["touch"][1]]))
            e.uc.mem_write(st["touch"] + 0x14, bytes([o["touch"][2]]))
            op = o["op"]
            a = o["a"]
            pl = c["k"][4]
            rem = s32(e.r32(F + 0x36C) - s32(e.r32(F + 0x354) * pl))
            if op in (1, 3) and not e.r64(F + 0x370) and rem > 0:
                # A NULL lines array with old lines counted (after InitMessage): the original's _FREE loop
                # (0x3c4804) or keep copy (0x3c47dc) loads through NULL. Both sides skip the operation
                # (fieldmsg_cases.cpp does the same test).
                op = 0
                dropped += 1
            if op == 2 and typing_reads_outside(alloc_n):
                # MoveMessage's state 1 reads lines[line] (strlen at 0x3c4f40 / 0x3c4ff8): with no array or a slot
                # past the allocated ones the original reads garbage or loads through NULL. Reachable only
                # through SetMessageNextMode(1) on a message that never scrolled; both sides skip it.
                op = 0
                dropped_typing += 1
            if op == 1:
                args = a[:9]
            elif op == 6:
                args = [0x7777000]
            else:
                args = a[:4]
            states[(op, e.r32(F + 0x340))] = states.get((op, e.r32(F + 0x340)), 0) + 1
            ret = call(op, args) if op else 0
            if op not in (5, 12, 18, 19, 20):
                ret = 0
            if op in (1, 3):
                alloc_n = e.r32(F + 0x36C)
            elif op in (7, 9):
                alloc_n = -1
            mine = snap(ret)
            if st["low"]:
                print("emu_fieldmsg: case %d op %d loaded below 0x1000" % (ci, oi))
                return 1
            theirs = read_snap(port)
            n_snaps += 1
            t = per.setdefault(o["op"] if op else 0, [0, 0])
            t[0] += 1
            if mine != theirs:
                t[1] += 1
                mism += 1
                if mism <= 6:
                    labels = ("ints", "lines", "name", "select", "touch/app/ret", "calls")
                    diff = [(labels[i], theirs[i], mine[i]) for i in range(6) if mine[i] != theirs[i]]
                    print("emu_fieldmsg: MISMATCH case %d op %d %s a=%s:" % (ci, oi, NAMES[op], a))
                    for lab, p, m in diff:
                        print("   %s: port %r\n   %s  emu %r" % (lab, p, " " * len(lab), m))
                break  # the rest of the case would diverge
        else:
            continue
        # skip the port's remaining snapshots of a broken case
        for _ in range(oi + 1, len(c["ops"])):
            read_snap(port)
    for op in sorted(per):
        print("emu_fieldmsg: %-22s %6d ops, %d mismatches" % (NAMES.get(op, "skipped"), per[op][0], per[op][1]))
    for st_ in (0, 1, 2, 3, 4, 5):
        print("emu_fieldmsg: MoveMessage from state %d: %d" % (st_, states.get((2, st_), 0)))
    for nm, (lo, hi) in RANGES.items():
        n = (hi - lo) // 4
        missing = [hex(x) for x in range(lo, hi, 4) if x not in seen]
        if os.environ.get("EMU_MISSING") and missing:
            print("emu_fieldmsg: missing", nm, " ".join(missing))
        print("emu_fieldmsg: coverage %-22s %d / %d instructions%s" % (nm, n - len(missing), n,
              (" (not run: %s)" % " ".join(missing[:12])) if missing else ""))
    print("emu_fieldmsg: %d SetMessage / SetMessageYesNo operations skipped (NULL lines array with old lines counted: "
          "the original loads through NULL)" % dropped)
    print("emu_fieldmsg: %d MoveMessage operations skipped (state 1 would read a lines slot that was never allocated)"
          % dropped_typing)
    print("emu_fieldmsg: %d cases, %d operations, %d mismatches" % (len(cases), n_snaps, mism))
    return 1 if mism else 0


if __name__ == "__main__":
    sys.exit(main())
