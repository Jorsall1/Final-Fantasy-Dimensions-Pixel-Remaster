#!/usr/bin/env python3
"""emu_ticks.py -- Milestone 95: whole battles tick by tick on the original (CLAUDE.md TOP PRIORITY item 3).

The port writes a trace of a live battle (FFD_BTL_TRACE=<file>, FFD_BTL_SEED=<n>; game/battle_system.cpp TraceStep):
  S <enemies> <speed idx> <battle mode> <message speed> <+0x7de8> <monster,x,y,flags>... p <party slots...>
  I <step> <tap> <touch14> <confirm held> <start> <cancel> <pass>     the step's inputs (only when one is set)
  W <step> <widget> <button> <row> <touch14>                           a menu widget result (a confirm on a list)
  K <step> <run> <auto>                                                the Run / auto buttons held (items 3 / 1 +0x12)
  X <step> B|G|I <offset> <hex>                                        words a test wrote before the step (BattleClass,
                                                                       GameClass, the bag's counts): battle_sweep.cpp
  T <step> <+0x6de8> <+0x6dec> <+0x7dc0> <+0x8134> <+0x8058> <+0x805c> <k:hp,+0x408,+0x40c,+0x410,+0x414,
    +0x504,+0x508,+0x474,+0xb4>...                                       the state after BattleScene step <step>

This tool boots the original game data under unicorn (emu_core.Emu.boot), sets up the same battle the way the game
does (GameClass::init's object / animator / effect / particle pools, the real BattleClass::LoadFormation on form.bin,
BattleSceneInit), seeds the original's random() (bionic TYPE_3, the libc rand() GameClass::Rand calls) with the same
seed at the same point, and then runs the real BattleClass::BattleScene once per step with the recorded inputs: the
key and touch reads answer the step's I line (GameClass::KeyTrigger 1 / 0x400000 / 0x82, KeyRepeat 0x100000,
GetTouchInfo +0x10 / +0x14), and MenuWidget::Update writes a W line's result (+0x40 = 1, +0x44, +0x48, the window's
+0xf8) on the widget it names in the step it names. Everything else runs for real: InitBtl with SetBtlPlayerModel /
SetBtlEnemyModel (the textures' sizes from the real image headers), the scheduler, the action handlers, the effect /
animator / object players and the battle scripts. Only the platform is stubbed: GL calls, the image decoder's JNI
buffer, the sound classes, the clock, the system message text.

Every T line must equal the original's. The tool also reports the timing expectations derived from the original's
trace (not the port's): for the first party action, the steps from the command's confirm to the action's start
(+0x504 set), the action's length (+0x504 set .. clear) and the steps until the scheduler counts again (+0x7dc0), and
each actor's ATB fill (the step +0x408 grows by, +0x40c, the steps from 0 to full).

usage: emu_ticks.py <libjniproxy.so> <main.obb> <trace> [seed]
       emu_ticks.py --field <libjniproxy.so> <main.obb> <field anime trace>
Exit 1 on any mismatch or a recorded input the original never asked for.

--field: the field chara animators (FFD_FIELD_ANM_TRACE=<file>, game/field_scene.cpp CharaHost::AnimeExec):
  A <tick> <anime slot> <field_anm.dat offset> <+0x84 id> <+0x88 time bits> <+0x94 speed bits> <+0x1a>
one line per MtxAnmCtrl::Exec. field_anm.dat is mapped at the port's own address (0x70000000); for each run of steps
with the same data / id / speed, the original MtxAnmCtrl::Initialize / SetAnimeData(char *, int) / SetAnimeID build
the animator, it starts at the port's first time and the original Exec runs once per tick: every later step's time
must equal the port's, and each slot must step exactly once per tick. From the original's frames
(MtxAnmData::CalcFrameIndex) it reports each idle anime's loop length in ticks.
"""
import os
import struct
import sys
import zlib

import emu_core
import obb as obbmod
from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ
from unicorn.arm64_const import (UC_ARM64_REG_X19, UC_ARM64_REG_X20, UC_ARM64_REG_X21, UC_ARM64_REG_SP,
                                 UC_ARM64_REG_PC, UC_ARM64_REG_LR, UC_ARM64_REG_X6, UC_ARM64_REG_X7, UC_ARM64_REG_X8, UC_ARM64_REG_X9)

G = emu_core.GAME
B = G + 0x44D80  # (BattleClass: ChangeMainFunc @ 0x3d8564; Milestone 115: it was 16 bytes off, so [B+8] was no message)
ACT0, ACT = 0x1A8, 0x840


class BionicRandom:
    """random() TYPE_3 (deg 31, sep 3) as bionic's rand() / srand() keep it (game/game_rand.cpp, check_rand)."""

    def __init__(self, seed):
        word = seed if seed else 1
        r = [0] * 31
        r[0] = word
        for i in range(1, 31):
            hi, lo = int(word / 127773), word % 127773
            word = 16807 * lo - 2836 * hi
            if word < 0:
                word += 2147483647
            r[i] = word
        self.r, self.f, self.b = r, 3, 0
        for _ in range(310):
            self.next()

    def next(self):
        v = (self.r[self.f] + self.r[self.b]) & 0xFFFFFFFF
        self.r[self.f] = v - (1 << 32) if v & 0x80000000 else v
        self.f = (self.f + 1) % 31
        self.b = (self.b + 1) % 31
        return v >> 1


# The A line (Milestone 115): every 0x40 bytes of these ranges of BattleClass and of each present BTLACT, without the
# pointers (game/battle_system.cpp TraceState holds the same table).
ACT_WORDS = ((0x10, 0x180), (0x190, 0x448), (0x468, 0x4A0), (0x4C0, 0x4E0), (0x500, 0x610), (0x628, 0x648), (0x830, 0x834),
             (0x838, 0x840))
BATTLE_WORDS = ((0x7C, 0x1A0), (0x6DF8, 0x6E10), (0x7C50, 0x7C60), (0x7C6C, 0x7C6D), (0x7D84, 0x7E88), (0x7E9C, 0x7EA0),
                (0x7FE8, 0x7FF0), (0x8130, 0x816C), (0x81C0, 0x81D0))


# SelectTargetDraw @ 0x396300..0x396754, DrawTargetCursor @ 0x397850..0x397a04 (Milestone 96).
STD_RANGES = ((0x396300, 0x396754), (0x397850, 0x397A04))


def s64(v):
    v &= (1 << 64) - 1
    return v - (1 << 64) if v >> 63 else v


def s32(v):
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v & 0x80000000 else v


def parse_trace(path):
    setup, inputs, widgets, steps, draws = None, {}, {}, [], {}
    for line in open(path):
        f = line.split()
        if not f:
            continue
        if f[0] == "S":
            n = int(f[1])
            setup = {"n": n, "speed": int(f[2]), "mode": int(f[3]), "msg": int(f[4]), "e8": int(f[5]),
                     "form": int(f[6]), "placed": [tuple(int(x) for x in f[7 + j].split(",")) for j in range(n)],
                     "party": [int(x) for x in f[f.index("p") + 1:]],
                     # (Milestone 150: "c<N>" Cursor location, GameClass+0x1a158; older traces: 0, Return)
                     "cursor": next((int(x[1:]) for x in f[7 + n:f.index("p")] if x.startswith("c")), 0)}
        elif f[0] == "Q":  # the port's random() state at BattleSceneInit
            setup["rstate"] = (int(f[1]), int(f[2]), [int(x) for x in f[3:34]])
        elif f[0] in ("G", "P"):
            setup.setdefault("mem", []).append((f[0], int(f[1], 16), bytes.fromhex(f[2]) if len(f) > 2 else b""))
        elif f[0] == "L":  # what the battle left the field (Milestone 117)
            setup.setdefault("left", []).append((f[1], int(f[2], 16), bytes.fromhex(f[3])))
        elif f[0] == "E":  # ENCOUNT's words (BattleClass+0x7dc4..+0x7de8)
            setup["enc"] = bytes.fromhex(f[2])
        elif f[0] == "I":
            inputs[int(f[1])] = [int(x) for x in f[2:8]]
        elif f[0] == "Y":  # a system message text the port served (GameClass::GetSystemMessage)
            setup.setdefault("text", {})[int(f[1])] = bytes.fromhex(f[2]) if len(f) > 2 else b""
        elif f[0] == "N":  # a command (5) / item (6) / spell (8) name the port served
            setup.setdefault("names", []).append((int(f[1]), int(f[2]), bytes.fromhex(f[3]) if len(f) > 3 else b""))
        elif f[0] == "R":
            setup.setdefault("rand", []).append(tuple(int(x) for x in f[1:4]))
        elif f[0] == "W":
            # (Milestone 144: "h<hand>" after a hand-list result: JobsMenuEquipList::TouchUp's tap on that hand, +0xb0 / the widget's +0x4c)
            hand = next((int(x[1:]) for x in f[6:] if x.startswith("h")), -1)
            widgets.setdefault(int(f[1]), []).append([int(x) for x in f[2:6]] + [hand])
        elif f[0] == "T":
            steps.append(line.strip())
        elif f[0] == "D":
            draws[int(f[1])] = line.strip()
        elif f[0] == "K":
            draws[("K", int(f[1]))] = (int(f[2]), int(f[3]))
        elif f[0] == "X":
            draws.setdefault(("X", int(f[1])), []).append((f[2], int(f[3], 16), bytes.fromhex(f[4])))
        elif f[0] == "Z":  # the step's sound orders
            draws["Z"] = True
            draws.setdefault(("Z", int(f[1])), []).append(f[2])
        elif f[0] == "V":  # a drawn step (the auto battle draws every second one); CalcEnemyGroup ran in it
            draws[("V", int(f[1]))] = int(f[2])
            draws["V"] = True
        elif f[0] == "A":
            draws[("A", int(f[1]))] = f[2:]
        elif f[0] == "U":  # Milestone 166 (T33 (f) (4)): the open list page's +0x6fc4..+0x7a4c as CRC blocks (FFD_BTL_LIST=1)
            draws[("U", int(f[1]))] = f[2:]
        elif f[0] == "C":  # Milestone 96: the step's SelectTargetDraw calls (the port's per-tick draw pass)
            draws[("C", int(f[1]))] = line.strip()
    return setup, inputs, widgets, steps, draws


class Original:
    def __init__(self, so, obb_path, seed):
        self.missing = []
        read = obbmod.Obb.read
        missing = self.missing

        def rd(pack, name):  # a name the data does not have loads as an empty file (logged)
            if name not in pack.files:
                missing.append(name)
                return b""
            return read(pack, name)
        obbmod.Obb.read = rd
        e = self.e = emu_core.Emu(so)
        if e.boot(obb_path) != 1:
            raise SystemExit("emu_ticks: LoadBootData failed")
        self.seed = seed
        self.rng = BionicRandom(seed)
        self.inp = [0] * 6
        self.events = []
        self.step = 0
        self.applied = 0
        self.low = []

        def low(uc, access, addr, size, value, _):
            self.low.append((addr, uc.reg_read(UC_ARM64_REG_PC), uc.reg_read(UC_ARM64_REG_LR)))
        e.uc.hook_add(UC_HOOK_MEM_READ, low, begin=0, end=0xFFF)
        # T57 (c) (Milestone 173): the original's own NULL read. BSC_SetPaletteFade(int, ...) mode 0 (the script's character) with no
        # character (+0x81dc = -1: formation 176's battle script, Cocytus) takes csel x8 = 0 and reads [x8] @ 0x3aaaf4: on a phone page 0 is
        # not mapped (a crash); here the library itself lies at address 0, so the read would see the ELF header and run on into garbage
        # (SetPaletteEvent writing outside the palette records). Answered as an empty page (0: no character, the cbz returns) -- the
        # port's answer (BscSetPaletteFade: no actor, nothing) -- and named in the output; every other read below 0x1000 still fails.
        self.null_reads = []

        def null_site(uc, at, n, _):
            if uc.reg_read(UC_ARM64_REG_X8) == 0:
                self.null_reads.append((self.step, at))
                uc.reg_write(UC_ARM64_REG_X9, 0)
                uc.reg_write(UC_ARM64_REG_PC, at + 4)
        e.uc.hook_add(UC_HOOK_CODE, null_site, begin=0x3AAAF4, end=0x3AAAF4)
        # BufferControl names (LoadBootData's BufferControl::Set, stubbed by the boot): bganm / bsc / form.bin.
        for off, name in ((0x4DF18, 0x72069), (0x4DF38, 0x72C7C), (0x4DF58, 0x72C84)):
            e.w64(G + off, name)
        # GameClass::init 0x3d69a8..0x3d6b0c: MtxTextureManager / the animator, object, effect pools / particles /
        # sprites (x19 = GameClass, x20 = GameClass+0x17498, x21 = the particle array's size).
        e.uc.reg_write(UC_ARM64_REG_X19, G)
        e.uc.reg_write(UC_ARM64_REG_X20, G + 0x17498)
        e.uc.reg_write(UC_ARM64_REG_X21, 0x3A000)
        e.uc.reg_write(UC_ARM64_REG_SP, emu_core.STACK - 0x1000)
        e.uc.ctl_remove_cache(0x3D6B0C, 0x3D6B10)
        e.uc.emu_start(0x3D69A8, 0x3D6B0C, timeout=20_000_000)
        # [App]+0x188 / +0x18c: App::initScreenRatio on the 640 x 384 logic screen, {1.0f, 1.0f} (the animators' +0x78,
        # ReadBtlPlayerModel / SetBtlEnemyModel).
        e.w64(e.r64(e.r64(0x45CA58)) + 0x188, 0x3F8000003F800000)
        # Platform stubs.
        empty = e.alloc(16, bytes(16))
        self.text = {}  # id -> the port's text (the trace's Y lines), else empty

        def sysmsg(emu):
            i = s32(emu.arg(1))
            if i not in self.text:
                return empty
            t = self.text[i]
            if not isinstance(t, int):
                self.text[i] = t = e.alloc(len(t) + 16, t + bytes(16))
            return t
        e.hook(e.syms["_ZN9GameClass16GetSystemMessageEi"], sysmsg)
        if not e.r64(G + 0x4DE00):  # the system text table (Java side): every entry an empty string
            tb = e.alloc(0x4000)
            e.uc.mem_write(tb, struct.pack("<Q", empty) * 0x800)
            e.w64(G + 0x4DE00, tb)
        self.battle_messages()
        glyph = e.alloc(0x40, struct.pack("<3i", 0, 0, 8).ljust(0x40, b"\0"))  # (the port's MsgFont: every glyph 8 wide)
        e.hook(0x36EFE8, lambda u: 0 if s32(u.arg(1)) == -1 else glyph)  # MtxFont::GetUniCharGlyph
        app = e.r64(e.r64(0x45CA58))
        fnt = e.alloc(0x800, bytes(0x800))  # ([App+8]: scale 1, English)
        e.uc.mem_write(fnt + 0xE8, struct.pack("<f", 1.0))
        e.w32(fnt + 0xA0, 1)
        e.w64(app + 8, fnt)

        def strchr(u):
            p, c = u.arg(0), u.arg(1) & 0xFF
            while e.r8(p) not in (c, 0):
                p += 1
            return p if e.r8(p) == c else 0
        e.hooks["strchr"] = strchr

        def strstr(u):
            a, b = e.cstr(u.arg(0)).encode("latin-1"), e.cstr(u.arg(1)).encode("latin-1")
            i = a.find(b)
            return u.arg(0) + i if i >= 0 else 0
        e.hooks["strstr"] = strstr

        def strcat(u):  # (Milestone 160: the job level up's "<job>'s stats increased!" / "<ability> learned!" lines join their words)
            d, src, n = u.arg(0), u.arg(1), 0
            while e.r8(d):
                d += 1
            while True:
                c = e.r8(src + n)
                e.uc.mem_write(d + n, bytes([c]))
                n += 1
                if not c:
                    return u.arg(0)
        e.hooks["strcat"] = e.hooks["__strcat_chk"] = strcat

        def sprintf(u):  # GameClass::_sprintf: StrParseMessageOneLine joins its words with it (a debug line: NULL)
            f = e.cstr(u.arg(1))
            if "%s" not in f or f.count("%") > 3 or "(" in f or "=" in f:
                return 0
            regs = [u.arg(i) or 0 for i in range(2, 6)] + [u.uc.reg_read(r) for r in (UC_ARM64_REG_X6, UC_ARM64_REG_X7)]
            for k, m in enumerate(f.split("%")[1:]):
                if m[0] == "s" and not regs[k]:
                    regs[k] = empty
            t = e.format_c(f, regs).encode("latin-1") + b"\0"
            return e.alloc(len(t), t)
        e.hook(e.syms["_ZN9GameClass8_sprintfEPKcz"], sprintf)
        for name in set(e.imports.values()):
            if name.startswith("gl"):
                e.hooks[name] = lambda emu: 0

        def gen_tex(emu):
            emu.w32(emu.arg(1), 7)
            return 0
        e.hooks["glGenTextures"] = gen_tex

        def clock(emu):
            emu.uc.mem_write(emu.arg(1), bytes(16))
            return 0
        e.hooks["clock_gettime"] = clock
        e.hooks["srand"] = lambda emu: 0
        e.hooks["rand"] = lambda emu: self.rng.next()
        self.rand_want, self.rand_i, self.rand_bad = None, 0, None

        def game_rand(emu):  # GameClass::Rand @ 0x3ec754: (GetRand() & 0x7fffffff) % n, 0 for n == 0
            n = s32(emu.arg(1))
            v = 0 if n == 0 else (self.rng.next() & 0x7FFFFFFF) % abs(n)  # sdiv / msub: C truncation
            if self.rand_want is not None and self.rand_bad is None:
                want = self.rand_want[self.rand_i] if self.rand_i < len(self.rand_want) else None
                if want != (self.step, n, v):
                    self.rand_bad = "Rand #%d at step %d: original (%d, %d) from lr %#x, port %s" % (
                        self.rand_i, self.step, n, v, emu.uc.reg_read(UC_ARM64_REG_LR), want)
            self.rand_i += 1
            return v
        e.hook(0x3EC754, game_rand)
        e.hook(e.syms["_Z17LoadICPDataBufferR9bytearrayRi"], lambda emu: emu.alloc(64))
        e.hook(e.syms["_Z20GetCurrentTimeMillisv"], lambda emu: 0)
        e.hook(e.syms["_Z15LoadImageBufferR9bytearrayRiS1_S1_S1_"], self.load_png)
        def icon_size(emu):  # GameClass::GetIconSize: the sysanm icon rects (UI layout; the data is not loaded)
            emu.w32(emu.arg(2), 0)
            emu.w32(emu.arg(3), 0)
            return 0
        e.hook(e.syms["_ZN9GameClass11GetIconSizeEiRiS0_"], icon_size)
        fmt = self.fmt
        e.hook(0x388EB8, fmt)  # the battle's snprintf wrapper (buf, size, fmt, ...): "btlbg%d_%d.dat", ...
        # Inputs.
        self.touch = e.alloc(0x400, bytes(0x400))
        self.gfx = e.alloc(0x600, bytes(0x600))  # a blank MtxGraphics3D (MenuWidget::Draw is hooked)
        e.hook(e.syms["_Z12GetTouchInfov"], lambda emu: self.touch)
        e.hook(e.syms["_ZN7MtxView12GetTouchInfoEv"], lambda emu: self.touch)
        e.hook(e.syms["_ZN9GameClass10KeyTriggerEi"], self.key_trigger)
        e.hook(e.syms["_ZN9GameClass9KeyRepeatEi"], lambda emu: int(s32(emu.arg(1)) == 0x100000 and self.inp[2] == 1))
        e.hook(e.syms["_ZN9GameClass8KeyStateEi"], lambda emu: 0)
        e.hook(e.syms["_ZN10MenuWidget6UpdateEv"], self.widget_update)
        self.snd = []
        for what, name in enumerate(("10ReserveBGMEib", "9ReserveSEEi", "10ReserveSE2Ei", "4StopEib")):
            e.hook(e.syms["_ZN14SoundCtrlClass" + name],
                   lambda u, what=what: (self.snd.append("%d,%d" % (what, s32(u.arg(1)))), 0)[1])
        self.efc_mgr = e.call("_Z13GetEfcManagerv")
        # Milestone 96: the original's SelectTargetDraw / DrawTargetCursor, run after each step as the draw pass
        # would (BattleSceneDraw -> BattleDraw -> BattleMenuDraw); MenuWidget::Draw and GameClass::DrawCursor record.
        self.calls = None
        self.std_cov = set()

        def widget_draw(emu):
            if self.calls is not None:
                self.calls.append("w%d" % (s64(emu.arg(0) - e.r64(B + 0x6E70))))
            return 0
        e.hook(e.syms["_ZN10MenuWidget4DrawER13MtxGraphics3D"], widget_draw)

        def draw_cursor(emu):
            if self.calls is not None:
                self.calls.append("c%d,%d,%d,%d" % tuple(s32(emu.arg(i)) for i in range(1, 5)))
            return 0
        e.hook(e.syms["_ZN9GameClass10DrawCursorEiiii"], draw_cursor)
        cov = self.std_cov
        for lo, hi in STD_RANGES:
            e.uc.hook_add(UC_HOOK_CODE, lambda uc, a, sz, _: cov.add(a), begin=lo, end=hi - 1)

    def battle_messages(self):
        """The battle messages ([GameClass+0x44d88] = [BattleClass+8], Milestone 115): GameClass::LoadMessageData on
        system_message.dat (the port's language, English); the other tables it fills keep the stubs above."""
        e = self.e
        keep = [(a, n, bytes(e.uc.mem_read(a, n))) for a, n in ((G, 0x18), (G + 0x213E0, 0x18), (G + 0x4DD00, 0x200))]
        at = G + 0x44D88  # = BattleClass+8
        e.w32(G + 0xC, 1)
        e.call("_ZN9GameClass15LoadMessageDataEv", G)
        self.msgs = (e.r64(at), e.r32(at + 0x10))
        for a, n, b in keep:
            e.uc.mem_write(a, b)

    def poke(self, words, buttons):
        """The trace's X lines and K line of the step (before it runs)."""
        e = self.e
        for tag, off, data in words or ():
            at = {"B": B, "G": G}.get(tag)
            e.uc.mem_write((e.r64(G + 0x25338) if at is None else at) + off, data)
        if buttons:
            arr = e.r64(e.r64(B + 0x6E40) + 0xB0)
            for i, v in ((3, buttons[0]), (1, buttons[1])):
                e.uc.mem_write(e.r64(arr + 8 * i) + 0x12, bytes([v]))

    def fmt(self, emu):
        e = self.e
        regs = [e.arg(3), e.arg(4), e.arg(5), e.uc.reg_read(UC_ARM64_REG_X6), e.uc.reg_read(UC_ARM64_REG_X7)]
        text = e.format_c(e.cstr(e.arg(2)), regs)
        out = text.encode("latin-1")[:max(0, e.arg(1) - 1)] + b"\0"
        e.uc.mem_write(e.arg(0), out)
        return len(out) - 1

    def load_png(self, emu):
        """LoadImageBuffer (bytearray&, int &w, int &h, int &pw, int &ph): the Java side's PNG decode. Only the
        sizes reach the game: the IHDR width / height and calcUpper2Pow of each; a dummy pixel buffer."""
        e = self.e
        ba = e.arg(0)
        data, size = e.r64(ba), e.r32(ba + 8)
        head = bytes(e.uc.mem_read(data, 24)) if size >= 24 else b""
        if head[:8] != b"\x89PNG\r\n\x1a\n":
            return 0
        w, h = struct.unpack(">II", head[16:24])

        def up2(v):
            p = 1
            while p < v:
                p <<= 1
            return p
        for reg, v in ((1, w), (2, h), (3, up2(w)), (4, up2(h))):
            e.w32(e.arg(reg), v)
        return e.alloc(64)

    def key_trigger(self, emu):
        key = s32(emu.arg(1))
        return {1: self.inp[3], 0x400000: self.inp[4], 0x82: self.inp[5]}.get(key, 0)

    def widget_update(self, emu):
        e = self.e
        base = e.r64(B + 0x6E70)
        this = e.arg(0)
        if not base or not 0 <= this - base < 6 * 0x50 or (this - base) % 0x50:
            return 0
        k = (this - base) // 0x50
        for ev in self.events:
            if ev[0] == k and not ev[4]:
                ev[4] = 1
                if ev[1] == 0:  # (Milestone 129: the d-pad moved the selection, no button)
                    win = e.r64(B + 0x6E50)
                    if win:
                        e.w32(win + k * 0x120 + 0xF8, ev[2])
                    break
                e.w32(this + 0x40, 1)
                e.w32(this + 0x44, ev[1])
                e.w32(this + 0x48, ev[2])
                if len(ev) > 5 and ev[5] >= 0:  # TouchUp @ 0x3ade1c: the item's +0xb0 = the hand, the widget's +0x4c
                    e.w32(e.r64(B + 0x6E68) + 0xB0, ev[5])
                    e.w32(this + 0x4C, ev[5])
                win = e.r64(B + 0x6E50)
                if win and ev[1] != -2:
                    e.w32(win + k * 0x120 + 0xF8, ev[2])
                if ev[3]:
                    e.uc.mem_write(self.touch + 0x14, b"\1")
                self.applied += 1
                break
        return 0

    def setup(self, s):
        e = self.e
        self.text = dict(s.get("text", {}))
        # The records' +0 name pointers (the Java-side text the loaders point them at): GetCommandAbilityData
        # [GameClass+0x343e8] + id * 0x30, GetItemData GameClass+0x25380 + id * 0x60, GetMgcData [GameClass+0x343c0] +
        # id * 0x58, pointed at the names the port served.
        for table, i, text in s.get("names", []):
            rec = {5: lambda: e.r64(G + 0x343E8) + i * 0x30, 6: lambda: G + 0x25380 + i * 0x60,
                   8: lambda: e.r64(G + 0x343C0) + i * 0x58}[table]()
            e.w64(rec, e.alloc(len(text) + 16, text + bytes(16)))
        e.w32(G + 0x1A14C, s["mode"])
        e.w32(G + 0x1A150, s["speed"])
        e.w32(G + 0x1A154, s["msg"])
        e.w32(G + 0x1A158, s.get("cursor", 0))
        for j, m in enumerate(s["party"]):
            e.w32(G + 0x21428 + 4 * j, m)
        for tag, off, data in s.get("mem", []):  # the GameClass state the battle starts from
            e.uc.mem_write(G + off if tag == "G" else e.r64(G + off), data)
        e.call(0x3ABA3C, B, s["form"])  # BattleClass::LoadFormation
        return [struct.unpack("<4i", e.uc.mem_read(B + 0x6CF0 + 16 * j, 16)) for j in range(e.r32(B + 0x6CEC))]

    def begin(self, s):
        e = self.e
        e.w32(B + 0x7DE8, s["e8"])
        self.pal_sync = "enc" in s  # (a trace of Milestone 115 on)
        if "enc" in s:
            e.uc.mem_write(B + 0x7DC4, s["enc"])
        self.rng = BionicRandom(self.seed)
        if "rstate" in s:  # continue the generator where the port's run left it (no FFD_BTL_SEED)
            self.rng.f, self.rng.b, self.rng.r = s["rstate"][0], s["rstate"][1], list(s["rstate"][2])
        e.call("_ZN11BattleClass15BattleSceneInitEv", B)

    def run_step(self, n, inp, events):
        e = self.e
        if self.pal_sync and n > 1:  # GameClass::run @ 0x3d7b60 after the last step (after the port's trace lines)
            e.call("_ZN16PaletteCtrlClass11PaletteSyncEv", G + 0x180)
        self.step = n
        self.inp = inp or [0] * 6
        self.events = [ev[:4] + [0] + ev[4:] for ev in events]
        # (the port's input map: a tap is Confirm, or Start while paused (+0x6de8 = 5))
        tap = self.inp[0] or (self.inp[3] and e.r32(B + 0x6DE8) == 5)
        e.uc.mem_write(self.touch + 0x10, bytes([1 if tap else 0]))
        e.uc.mem_write(self.touch + 0x14, bytes([self.inp[1]]))
        e.call("_ZN11BattleClass11BattleSceneEv", B)
        return [ev for ev in self.events if not ev[4]]

    def state(self, n):
        e = self.e
        out = "T %d %d %d %d %d %d %d" % (n, e.r32(B + 0x6DE8), e.r32(B + 0x6DEC), e.r32(B + 0x7DC0), e.r32(B + 0x8134),
                                          e.r32(B + 0x8058), e.r32(B + 0x805C))
        for k in range(13):
            a = B + ACT0 + k * ACT
            if not e.r8(a):
                continue
            out += " %d:%d,%d,%d,%d,%d,%d,%d,%d,%x" % (k, e.r32(a + 0x30), e.r32(a + 0x408), e.r32(a + 0x40C),
                                                       e.r32(a + 0x410), e.r32(a + 0x414), e.r8(a + 0x504),
                                                       e.r32(a + 0x508), e.r32(a + 0x474), e.r32(a + 0xB4) & 0xFFFFFFFF)
        return out


    def drawn(self, draws, n):
        """The step's draw pass: the original's BattleClass::CalcEnemyGroup @ 0x39e274 when DrawEnemyParamWindow ran (the
        monsters' rows +0xa0). True: the step was drawn."""
        if "V" not in draws:
            return True
        if draws.get(("V", n)):
            self.e.call("_ZN11BattleClass14CalcEnemyGroupEv", B)
        return ("V", n) in draws

    def sounds_diff(self, draws, n):
        """The step's ReserveBGM / ReserveSE / ReserveSE2 / Stop calls against the trace's Z lines ("" when equal)."""
        got, self.snd = self.snd, []
        want = draws.get(("Z", n), [])
        return "" if "Z" not in draws or got == want else "original %s port %s" % (got, want)

    def words_diff(self, want):
        """The A line against the image: the blocks that differ."""
        img = bytes(self.e.uc.mem_read(B, 0x81D0))
        at = [("B", 0, r) for r in BATTLE_WORDS]
        for k in range(13):
            a = ACT0 + k * ACT
            if img[a]:
                at += [("actor %d" % k, a, r) for r in ACT_WORDS]
        out, i = [], 0
        for name, base, (lo, hi) in at:
            for o in range(lo, hi, 0x40):
                b = img[base + o:base + min(o + 0x40, hi)]
                w = want[i] if i < len(want) else ""
                i += 1
                if os.environ.get("FFD_BTL_HEX"):
                    if w != b.hex():
                        for q in range(0, len(b), 4):
                            if b[q:q + 4].hex() != w[2 * q:2 * q + 8]:
                                out.append("%s +%#x %s | port %s" % (name, o + q, b[q:q + 4].hex(), w[2 * q:2 * q + 8]))
                    continue
                if w != "%x" % zlib.crc32(b):
                    out.append("%s +%#x.." % (name, o))
        return out

    def list_diff(self, want):
        """The U line (the menu's list: entries per row, count, ids, usable bytes) against the image: the blocks that differ."""
        img = bytes(self.e.uc.mem_read(B + 0x6FC4, 0x7A4C - 0x6FC4))
        out = []
        for i, o in enumerate(range(0, len(img), 0x40)):
            w = want[i] if i < len(want) else ""
            if w != "%x" % zlib.crc32(img[o:o + 0x40]):
                out.append("+%#x.." % (0x6FC4 + o))
        return out

    def step_draw(self, n):
        """The draw pass's SelectTargetDraw (when BattleSceneDraw would reach it): the C line, or None."""
        e = self.e
        r32 = lambda off: s32(e.r32(B + off))
        if r32(0x6DE8) not in (1, 2, 3, 5) or e.r8(B + 0x7D78) or not e.r8(B + 0x7C4C):
            return None
        if not (e.r8(B + 0x6E0C) and e.r8(B + 0x6E0D) and r32(0x6DFC) == 2):
            return None
        self.calls = []
        e.call("_ZN11BattleClass16SelectTargetDrawEP13MtxGraphics3D", B, self.gfx)
        out = "C %d%s t%d" % (n, "".join(" " + c for c in self.calls), self.slot_of(e.r64(B + 0x7C60)))
        self.calls = None
        return out

    def empty_targets(self):
        """The target window's list has no row (the last monster died while the window was open): SelectTargetDraw reads row 0
        of JobsMenuListControl::Create(0)'s 8-byte block, past its end -- what the heap holds there, undefined in the original."""
        e = self.e
        a = e.r64(B + 0x6E20)
        return bool(a) and e.r32(e.r64(B + 0x6E50) + (e.r32(a + 0x478) + 3) * 0x120 + 0xC0) == 0

    def slot_of(self, p):
        d = p - (B + ACT0)
        return d // ACT if p and 0 <= d < 13 * ACT and d % ACT == 0 else -1

    def palette_text(self, first):
        """Milestone 106: every texture slot whose PaletteCtrlClass record or MtxTexture colours (+0x14..+0x38) are not the
        defaults (game/palette_live.h TraceText)."""
        e = self.e
        env0 = struct.pack("<i8f", 0x2100, 1, 1, 1, 1, 0, 0, 0, 1)
        work0 = bytes(0x1C) + env0 * 3
        work = bytes(e.uc.mem_read(G + 0x180, 0x88 * 0x200))
        texs = bytes(e.uc.mem_read(e.r64(G + 0x173F8), 0x78 * 0x200))
        out = ""
        for i in range(first, 0x200):
            w, t = work[0x88 * i:0x88 * i + 0x88], texs[0x78 * i + 0x14:0x78 * i + 0x38]
            # (a record nothing has touched is still zero: GameClass::init leaves the 512 records cleared)
            if (w != work0 and any(w)) or t != env0:
                out += " %d:%08x.%08x" % (i, zlib.crc32(w if any(w) else work0), zlib.crc32(t))
        return out

    def draw_state(self, n):
        """The D line (Milestone 96): the step's presentation state, as game/battle_system.cpp TraceDraw writes it."""
        e = self.e

        def hx(a, lo, hi):
            return bytes(e.uc.mem_read(a + lo, hi - lo)).hex()

        def anm(a):
            return hx(a, 0x19, 0x21) + "." + hx(a, 0x38, 0xA0)
        out = "D %d" % n
        for k in range(13):
            a = B + ACT0 + k * ACT
            if not e.r8(a):
                continue
            o = e.r64(a + 0x648)
            out += " %d:" % k
            if o:
                out += hx(o, 0x19, 0x1B) + "." + hx(o, 0x28, 0x70) + "." + hx(o, 0x174, 0x1B4) + "/" + anm(o + 0x70)
            else:
                out += "-"
            out += "/" + anm(a + 0x650) + "/" + anm(a + 0x740)
        out += " E"
        c = e.r64(self.efc_mgr)
        guard = 0
        while c and guard < 0x100:
            out += " " + hx(c, 0x18, 0x20) + "." + hx(c, 0x2C, 0x40) + "." + hx(c, 0x50, 0x58) + "." + hx(c, 0x110, 0x120)
            c = e.r64(c + 8)
            guard += 1
        r32 = lambda off: s32(e.r32(B + off))
        r16 = lambda off: struct.unpack("<h", e.uc.mem_read(B + off, 2))[0]
        out += " P" + self.palette_text(12)
        out += " M " + " ".join(str(v) for v in (
            e.r8(B + 0x7C6C), r32(0x7D70), r32(0x7D74), r16(0x7D78), r32(0x7D88), r32(0x7D8C), r32(0x7D90),
            r32(0x7D98), r32(0x7DA4), r32(0x7DAC), r32(0x7C54), r32(0x7C58), r32(0x7C5C), r32(0x6DFC), r32(0x6E00),
            r32(0x6E18), r32(0x6E30), e.r8(B + 0x6E0D)))
        return out


def draw_diff(got, want):
    """The first differing field of two D lines, named."""
    g, w = got.split(), want.split()
    for i in range(max(len(g), len(w))):
        a = g[i] if i < len(g) else "<none>"
        b = w[i] if i < len(w) else "<none>"
        if a == b:
            continue
        if ":" in a and ":" in b and a.split(":")[0] == b.split(":")[0]:
            pa, pb = a.split(":")[1].split("/"), b.split(":")[1].split("/")
            names = ("object", "object animator", "model animator +0x650", "model animator +0x740")
            for j, (x, y) in enumerate(zip(pa, pb)):
                if x != y:
                    segs_x, segs_y = x.split("."), y.split(".")
                    for si, (sx, sy) in enumerate(zip(segs_x, segs_y)):
                        if sx != sy:
                            off = next(q for q in range(0, len(sx), 2) if sx[q:q + 2] != sy[q:q + 2]) // 2
                            return "actor %s %s segment %d byte +%#x: original %s, port %s" % (
                                a.split(":")[0], names[j], si, off, sx[off * 2:off * 2 + 16], sy[off * 2:off * 2 + 16])
        return "field %d: original %s, port %s" % (i, a[:200], b[:200])
    return ""


def timings(lines):
    """Timing expectations from the original's trace lines."""
    acts = []
    for line in lines:
        f = line.split()
        st = {"n": int(f[1]), "fc": int(f[4]), "act": {}}
        for tok in f[8:]:
            k, v = tok.split(":")
            st["act"][int(k)] = [int(x) if i < 8 else int(x, 16) for i, x in enumerate(v.split(","))]
        acts.append(st)
    out = []
    # The first party action (actor 0..4): the start, its length, the scheduler's next count.
    for i in range(1, len(acts)):
        prev, cur = acts[i - 1], acts[i]
        started = [k for k in cur["act"] if k < 5 and cur["act"][k][5] and not prev["act"].get(k, [0] * 9)[5]]
        if not started:
            continue
        k = started[0]
        j = i
        while j < len(acts) and acts[j]["act"].get(k, [0] * 9)[5]:
            j += 1
        if j >= len(acts):
            break
        m = j
        while m < len(acts) and acts[m]["fc"] == acts[j - 1]["fc"]:
            m += 1
        out.append("first party action: actor %d action %d at step %d, %d steps long, the scheduler counts again "
                   "%d steps after its start" % (k, cur["act"][k][6], cur["n"], j - i, m - i if m < len(acts) else -1))
        break
    # The ATB fill: per actor, the first run of steps where +0x408 grows from 0 to +0x40c.
    for k in sorted(acts[0]["act"]):
        start = None
        for i in range(1, len(acts)):
            a, p = acts[i]["act"].get(k), acts[i - 1]["act"].get(k)
            if not a or not p:
                continue
            if p[1] == 0 and a[1] > 0 and start is None:
                start, step, grow = i - 1, a[1], 0
            if start is not None:
                if a[1] > p[1]:
                    grow += 1
                if a[1] >= a[2]:
                    out.append("atb fill: actor %d step %d wait %d full after %d counting steps" % (k, step, a[2], grow))
                    break
    return out


def field_main(so, obb_path, trace):
    e = emu_core.Emu(so)
    if e.boot(obb_path) != 1:
        print("emu_ticks: LoadBootData failed")
        return 1
    anm = obbmod.Obb(obb_path).read("field_anm.dat")
    FILE = 0x70000000
    e.uc.mem_map(FILE, (len(anm) + 0x10FFF) & ~0xFFF)
    e.uc.mem_write(FILE, anm)
    low = []
    e.uc.hook_add(UC_HOOK_MEM_READ, lambda uc, a, ad, sz, v, _: low.append((ad, uc.reg_read(UC_ARM64_REG_PC))),
                  begin=0, end=0xFFF)
    rows = {}
    for line in open(trace):
        f = line.split()
        if len(f) == 8 and f[0] == "A":
            rows.setdefault(int(f[2]), []).append((int(f[1]), int(f[3]), int(f[4]), int(f[5], 16), int(f[6], 16),
                                                   int(f[7])))
    anim = e.alloc(0x100)

    def build(off, aid, speed, t):
        e.uc.mem_write(anim, bytes(0x100))
        e.call("_ZN10MtxAnmCtrl10InitializeEv", anim)
        e.call("_ZN10MtxAnmCtrl12SetAnimeDataEPci", anim, FILE, off)
        e.call("_ZN10MtxAnmCtrl10SetAnimeIDEi", anim, aid)
        e.uc.mem_write(anim + 0x94, struct.pack("<I", speed))
        e.uc.mem_write(anim + 0x88, struct.pack("<I", t))
        e.uc.mem_write(anim + 0x1A, b"\1")

    def frame(aid, t):
        tf = int(struct.unpack("<f", struct.pack("<I", t))[0])  # (MtxAnmCtrl::Draw: fcvtzs)
        lf = s32(e.call("_ZN10MtxAnmData13CalcLoopFrameEii", anim + 0xA0, aid, tf & 0xFFFFFFFF))
        return s32(e.call("_ZN10MtxAnmData14CalcFrameIndexEii", anim + 0xA0, aid, lf & 0xFFFFFFFF))
    bad = steps = 0
    loops = {}
    for slot, rs in sorted(rows.items()):
        ticks = [r[0] for r in rs]
        dup = len(ticks) - len(set(ticks))
        if dup:
            print("MISMATCH field slot %d: %d ticks with more than one animator step (the original steps once)" % (slot, dup))
            bad += 1
        i = 0
        while i < len(rs):
            j = i
            while j + 1 < len(rs) and rs[j + 1][1:3] + rs[j + 1][4:5] == rs[i][1:3] + rs[i][4:5] and \
                    rs[j + 1][0] == rs[j][0] + 1:
                j += 1
            tick0, off, aid, t0, sp, _ = rs[i]
            build(off, aid, sp, t0)
            for k in range(i + 1, j + 1):
                e.call("_ZN10MtxAnmCtrl4ExecEv", anim)
                got = struct.unpack("<I", bytes(e.uc.mem_read(anim + 0x88, 4)))[0]
                steps += 1
                if got != rs[k][3]:
                    bad += 1
                    if bad <= 5:
                        print("MISMATCH field slot %d tick %d: original time %08x, port %08x" % (slot, rs[k][0], got, rs[k][3]))
                    break
            key = (off, aid, sp)
            if key not in loops and j > i:  # the idle loop: the original's frames from time 0, one Exec per tick
                build(off, aid, sp, 0)
                seq = []
                for _ in range(600):
                    seq.append(frame(aid, struct.unpack("<I", bytes(e.uc.mem_read(anim + 0x88, 4)))[0]))
                    e.call("_ZN10MtxAnmCtrl4ExecEv", anim)
                period = next((p for p in range(1, 300) if seq[p:p + 300] == seq[:300]), -1)
                left = next((t for t in range(len(seq)) if seq[t] != seq[0]), None)  # the first cycle: back to frame 0
                cycle = next((t for t in range(left, len(seq)) if seq[t] == seq[0]), -1) if left is not None else 1
                loops[key] = (cycle, len(set(seq)), period)
                if os.environ.get("EMU_DBG"):
                    print(seq[:40])
                print("emu_ticks: original field anime: data %d anime %d speed %g: %d frames, cycle %d ticks (exact "
                      "repeat %d)" % (off, aid, struct.unpack("<f", struct.pack("<I", sp))[0], loops[key][1], cycle, period))
            i = j + 1
    if low:
        print("emu_ticks: read below 0x1000: %s" % ["%#x@%#x" % x for x in low[:4]])
        bad += 1
    print("emu_ticks: field: %d slots, %d animator steps compared, %d mismatches" % (len(rows), steps, bad))
    return 1 if bad else 0


def main():
    if sys.argv[1] == "--field":
        return field_main(*sys.argv[2:5])
    so, obb_path, trace = sys.argv[1:4]
    seed = int(sys.argv[4], 0) if len(sys.argv) > 4 else 12345
    setup, inputs, widgets, steps, draws = parse_trace(trace)
    if not setup or not steps:
        print("emu_ticks: no trace in %s" % trace)
        return 1
    o = Original(so, obb_path, seed)
    placed = o.setup(setup)
    bad = 0
    if [tuple(p) for p in placed] != setup["placed"]:
        print("MISMATCH formation: original %s, port %s" % (placed, setup["placed"]))
        bad += 1
    if setup.get("rand"):
        o.rand_want = setup["rand"]
    o.begin(setup)
    mine = []
    unused = 0
    ndraw = dbad = ncall = undefined = nlist = 0
    for i, want in enumerate(steps):
        n = int(want.split()[1])
        o.poke(draws.get(("X", n)), draws.get(("K", n)))
        left = o.run_step(n, inputs.get(n), widgets.get(n, []))
        if left:
            print("MISMATCH step %d: the original asked for no widget result %s" % (n, left))
            unused += len(left)
        drawn = o.drawn(draws, n)
        got = o.state(n)
        mine.append(got)
        if o.rand_bad and o.rand_bad != "reported":
            print("MISMATCH " + o.rand_bad)
            o.rand_bad = "reported"
            bad += 1
        if got != want:
            print("MISMATCH step %d\n  original: %s\n  port:     %s" % (n, got, want))
            bad += 1
            if bad > 3:
                break
        sd = o.sounds_diff(draws, n)
        if sd:
            print("MISMATCH sounds step %d: %s" % (n, sd))
            bad += 1
        if ("A", n) in draws:
            wd = o.words_diff(draws[("A", n)])
            if wd:
                print("MISMATCH words step %d: %s" % (n, "; ".join(wd)[:600]))
                bad += 1
                if bad > 3:
                    break
        if ("U", n) in draws:
            nlist += 1
            ld = o.list_diff(draws[("U", n)])
            if ld:
                print("MISMATCH list step %d: %s" % (n, " ".join(ld)[:300]))
                bad += 1
                if bad > 3:
                    break
        cgot, cwant = o.step_draw(n) if drawn else None, draws.get(("C", n))
        if cgot and o.empty_targets():
            undefined += 1
            cgot = cwant = None
        if cgot or cwant:
            ncall += 1
            if cgot != cwant:
                dbad += 1
                if dbad <= 3:
                    print("MISMATCH target draw step %d:\n  original: %s\n  port:     %s" % (n, cgot, cwant))
        if n in draws:
            dgot = o.draw_state(n)
            ndraw += 1
            if dgot != draws[n]:
                dbad += 1
                if dbad <= 3:
                    print("MISMATCH draw state step %d: %s" % (n, draw_diff(dgot, draws[n])))
                if dbad == 1 and os.environ.get("EMU_DBG"):
                    print("  original: %s\n  port:     %s" % (dgot, draws[n]))
        if o.low:
            print("emu_ticks: read below 0x1000: %s" % ["%#x@%#x lr %#x" % x for x in o.low[:4]])
            bad += 1
            break
    if o.null_reads:  # (T57 (c): named, never silent)
        print("emu_ticks: the original read NULL (BSC_SetPaletteFade @ 0x3aaaf4, no script character: a phone would crash) at steps %s; "
              "answered 0 as the port does" % sorted({n for n, _ in o.null_reads}))
    if o.missing:
        print("emu_ticks: files not in main.obb (loaded empty): %s" % sorted(set(o.missing)))
    for t in timings(mine):
        print("emu_ticks: original " + t)
    if setup.get("left") and not bad:  # the real BattleSceneEnd, then the records, the party, the gil and the bag
        o.e.call("_ZN11BattleClass14BattleSceneEndEv", B)
        for tag, off, data in setup["left"]:
            got = bytes(o.e.uc.mem_read(G + off if tag == "G" else o.e.r64(G + off), len(data)))
            d = [i for i in range(len(data)) if got[i] != data[i]]
            if d:
                bad += 1
                print("MISMATCH after the battle: %s+%#x: %d bytes (port/original) %s" % (tag, off, len(d), " ".join(
                    "%#x %02x/%02x" % (i, data[i], got[i]) for i in d[:16])))
        print("emu_ticks: after the battle: %d blocks compared" % len(setup["left"]))
    if undefined:
        print("emu_ticks: target draw: %d steps with an empty target list left out (undefined in the original)" % undefined)
    print("emu_ticks: target draw: %d steps, SelectTargetDraw / DrawTargetCursor instructions run %d of %d" % (
        ncall, len(o.std_cov), sum((hi - lo) // 4 for lo, hi in STD_RANGES)))
    if nlist:
        print("emu_ticks: list pages: %d steps compared" % nlist)
    print("emu_ticks: draw state: %d steps compared, %d mismatches" % (ndraw, dbad))
    if draws and not ndraw:
        bad += 1
    print("emu_ticks: %d steps compared, %d widget results applied, %d mismatches" % (len(mine), o.applied,
                                                                                    bad + unused + dbad))
    return 1 if bad or unused or dbad else 0


if __name__ == "__main__":
    sys.exit(main())
