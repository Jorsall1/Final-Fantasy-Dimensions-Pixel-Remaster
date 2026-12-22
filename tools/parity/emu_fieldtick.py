#!/usr/bin/env python3
"""emu_fieldtick.py -- the field tick by tick on the original (Milestone 105, CLAUDE.md "Seam safety").

The port writes a trace of a live field run (FFD_FIELD_TRACE=<file>, game/field_scene.cpp TraceFieldTick). This tool
boots the original game data under unicorn (emu_ticks.Original: the platform stubs, GameClass::init's pools), runs the
real FieldClass::Initialize, FieldSceneInit and the same SetMapChange, then the real FieldClass::SceneMain once per tick
(the real LoadMap, MoveEvent / MoveScript, MoveChara, MovePlayer, effects, scroll ...) with the trace's key words, the
same random() seed, and compares after every tick:
  T  the mode words, the map, the random state, a CRC of the flag / variable region (FieldClass+0xe464..+0xf2cc), every
     event's stack (depth, state, script, line) and 20 words of every chara record in use;
  N  per-tick call counts: how often each per-tick function ran (a double or missing step fails);
  P  GameClass's own records (Milestone 116): the party, the bags with their order, the gil, what the party knows, the member
     records. What a battle or a menu visit made of them is handed over (D), then both sides' are compared every tick.
A run that starts from save.bin (Load Game / Resume, the trace's G line) starts the original from the same image.
A menu visit (Milestone 109) is the port's own scene: MenuClass::MenuInit / MenuFunc and StartSaveScene answer at once (the
trace has no tick while the menu is open), the menu pause's ticks around it are compared; "B" is the script button the port
pressed ([FieldClass+0xfbd8] +0x44), "J" an item of --item, "H" the visit's FieldClass::CallItemEvent (an item / field spell with an event, Milestone 168). Since Milestone 112 the formation, the shop, the name input and a
script's save are such visits too, the connect pause too since Milestone 117 (the dialog answers "owned"). A battle is the port's
too, but the run goes on over it (Milestone 107): the battle pause's ticks, its reload and what follows are compared;
"R" hands over the random() state the battle left, "O" its result word (BattleClass +0x7dec), "A" the answers of SoundCtrlClass::IsPlayBGM (what the mixer plays).
"U" (T102 (a), Milestone 185): a sound order of the tick (what,a,b: 0 ReserveBGM, 1 ReserveSE, 2 ReserveSE2, 3 Stop, 4 ReserveJINGLE,
5 BGMFadeSet, 6 BGMFadeInit; 7 the pad UI's own SE, not compared), written after the tick's I / M line: the original's SoundCtrlClass calls
while its SceneMain runs must be the same, in the same order (a difference counts as a count mismatch).
A map change is one SceneMain of its own in the original (ModeInit), the trace's M line. (V lines: the variable words that changed, to name a CRC difference.)

The event sweep (Milestone 117, event_sweep.py): "Z" an item with the port's script state (then D / R), "K" its SetMapChangeSelect,
"Q" SetVariable; a difference stays in its item, and where the original leaves the field the rest of the item is skipped.

usage: emu_fieldtick.py <libjniproxy.so> <main.obb> <trace> [--canary] [--items <report>]   (--canary: exit 0 only when it mismatches)
"""
import os
import re
import struct
import sys
import zlib

from unicorn import UC_HOOK_CODE, UcError
from unicorn.arm64_const import UC_ARM64_REG_LR, UC_ARM64_REG_PC, UC_ARM64_REG_X1, UC_ARM64_REG_X8, UC_ARM64_REG_X9

import emu_core
import emu_ticks

G = emu_core.GAME
F = G + 0x350D0
P = "_ZN10FieldClass"
COUNT = [P + "15CheckRangeEventEv", P + "9MoveEventEv", P + "9MoveCharaEv", P + "11MoveMessageEv", P + "12MoveSentenceEv",
         P + "9MoveShakeEv", P + "10MoveScrollEv", P + "7MoveFarEv", P + "16MoveBGLayerAnimeEv", P + "8MoveFadeEv",
         P + "10MoveEffectEv", "_ZN16PaletteCtrlClass11PaletteExecEv", P + "11MoveObliqueEv", P + "11MoveMapZoomEv",
         P + "10MovePlayerEv", "_ZN10MtxAnmCtrl4ExecEv"]
NAMES = [c.split("Class")[-1].lstrip("0123456789")[:-2] for c in COUNT[:-1]] + ["anime Exec"]
OFF = (0x00, 0x08, 0x0C, 0x10, 0x14, 0x18, 0x1C, 0x30, 0x34, 0x38, 0x44, 0x48, 0x54, 0x58, 0x5C, 0x60, 0x68, 0x6C, 0x74, 0x78)
OFFN = "id layer cx cy z dir anime speed ox oy w44 flags px py look adir w68 alpha state action".split()



_NEAR = None


def near(e, pc):
    """The function an address of the original lies in (T8: where a NULL read happens)."""
    global _NEAR
    if _NEAR is None:
        import bisect
        _NEAR = sorted((v & ~1, k) for k, v in e.syms.items())
    import bisect
    k = bisect.bisect_right(_NEAR, (pc, "\uffff")) - 1
    return "%s+%#x" % (_NEAR[k][1], pc - _NEAR[k][0]) if k >= 0 else hex(pc)


def s32(v):
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v >> 31 else v


LANG_FONT = {0: "ja", 2: "fr", 3: "zhs", 4: "zht", 5: "ko"}  # the languages with a font of their own (src/render/lang_font_<name>.inc)


def font_widths(name):
    """{character: advance} of the port's font: both sides break their lines at the same places"""
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../src/render/lang_font_%s.inc" % name)
    return {chr(int(a, 16)): int(b) for a, b in re.findall(r"^\{(0x[0-9a-f]+),(\d+),", open(path, encoding="utf-8").read(), re.M)}


class Original(emu_ticks.Original):
    pick = button = None

    def widget_update(self, emu):  # MenuWidget::Update on the choice list [F+0xfc00]: the port's pick (W line)
        this = emu.arg(0)
        if this == emu.r64(F + 0xFBD8) and this:  # ... on the system menu's widget: the script button (B line)
            emu.w32(this + 0x40, 0)
            if self.button is not None:
                emu.w32(this + 0x40, 1)
                emu.w32(this + 0x44, self.button)
                self.button = None
        if this == emu.r64(F + 0xFC00) and this:
            emu.w32(this + 0x40, 0)
            if self.pick is not None:
                for o, v in ((0x40, 1), (0x44, 1), (0x48, self.pick)):
                    emu.w32(this + o, v)
                self.pick = None
        return 0


class Field:
    def __init__(self, so, obb, start):
        chapter, mp, layer, x, y, d, self.no_enc, seed = start
        o = self.o = Original(so, obb, seed)
        e = self.e = o.e
        S = e.syms
        e.uc.mem_map(emu_core.HEAP + emu_core.HEAP_SIZE, 0x10000000)  # (nothing is freed: room for every map load)
        self.trig = self.keys = self.rep = 0
        e.hooks["time"] = lambda u: 0
        # The autosave after a map load (the suspend file: SaveSuspendData writes the state out, it changes none).
        e.hook(S["_ZN9GameClass15SaveSuspendDataEv"], lambda u: 1)
        # GetReference's kind 18 (GetReferenceEncount inlined: ldr w0 @ 0x3cd1d4) reads [FieldClass+0xac8][a * 6 + b] without a check:
        # past the map's areas (+0xac0 of them; event 273 on a map without any) that is the heap's old contents, undefined on a phone
        # too. Both sides read 0 there (Milestone 119).
        self.undef = 0
        zero = e.alloc(16, bytes(16))

        def encount(uc, address, size, _):
            i = s32(uc.reg_read(UC_ARM64_REG_X8) & 0xFFFFFFFF)
            if not 0 <= i < 6 * s32(e.r32(F + 0xAC0)):
                self.undef += 1
                uc.reg_write(UC_ARM64_REG_X9, (zero - 4 * i) & 0xFFFFFFFFFFFFFFFF)
        e.uc.hook_add(UC_HOOK_CODE, encount, begin=0x3CD1D4, end=0x3CD1D4)
        # The font: English, every glyph as wide as the port's fixed cell (BitmapFont 6 x 2), scale 1, so the windows
        # break their lines at the same words.
        app = e.r64(e.r64(0x45CA58))
        fnt = e.alloc(0x800, bytes(0x800))
        e.uc.mem_write(fnt + 0xE8, struct.pack("<f", 1.0))
        # (Milestone 221: FFD_LANGUAGE, as the port's run: GameClass+0xc, SetLanguageType's font language, the language's glyph widths)
        lang = int(os.environ.get("EMU_LANGUAGE") or os.environ.get("FFD_LANGUAGE") or 1)  # (EMU_LANGUAGE: a canary)
        e.w32(fnt + 0xA0, (0, 1, 2, 6, 7, 8)[lang])
        e.w64(app + 8, fnt)
        e.w64(app + 0x18, o.gfx)
        e.w32(G + 0xC, lang)
        glyph = e.alloc(0x40, struct.pack("<3i", 0, 0, 12).ljust(0x40, b"\0"))
        e.hook(0x36EFE8, lambda u: 0 if s32(u.arg(1)) == -1 else glyph)
        e.hook(S["_ZN13MtxGraphics3D14GetStringWidthEPKc"], lambda u: 12 * len(e.cstr(u.arg(1))) if u.arg(1) else 0)
        if lang in LANG_FONT:
            adv = font_widths(LANG_FONT[lang])
            cells = {w: e.alloc(0x40, struct.pack("<3i", 0, 0, 2 * w).ljust(0x40, b"\0")) for w in set(adv.values())}
            char = lambda v: struct.pack("<I", v & 0xFFFFFFFF).rstrip(b"\0").decode("utf-8", "replace")
            e.hook(0x36EFE8, lambda u: 0 if s32(u.arg(1)) == -1 else cells.get(adv.get(char(u.arg(1))), glyph))
            e.hook(S["_ZN13MtxGraphics3D14GetStringWidthEPKc"],
                   lambda u: 2 * sum(adv.get(x, 6) for x in e.cstr(u.arg(1)).encode("latin-1").decode("utf-8", "replace")) if u.arg(1) else 0)

        def strchr(u):
            p, c = u.arg(0), u.arg(1) & 0xFF
            while True:
                b = e.r8(p)
                if b == c:
                    return p
                if not b:
                    return 0
                p += 1
        e.hooks["strchr"] = strchr

        def sprintf(u):
            """GameClass::_sprintf(fmt, ...): the text parser builds its words with it (the boot returns NULL)."""
            f = e.cstr(u.arg(1))
            if "%s" not in f or f.count("%") > 3 or "(" in f or "=" in f:
                return 0  # (a debug line: nobody reads it)
            regs = [u.arg(i) or 0 for i in range(2, 8)]
            for k, m in enumerate(x for x in f.split("%")[1:]):
                if m[0] == "s" and not regs[k]:
                    regs[k] = self.empty
            t = e.format_c(f, regs).encode("latin-1") + b"\0"
            return e.alloc(len(t), t)
        self.empty = e.alloc(16, bytes(16))
        e.hook(S["_ZN9GameClass8_sprintfEPKcz"], sprintf)

        def strstr(u):
            k = e.cstr(u.arg(0)).find(e.cstr(u.arg(1)))
            return u.arg(0) + k if k >= 0 else 0
        e.hooks["strstr"] = strstr
        e.hooks["strcat"] = lambda u: (e.uc.mem_write(u.arg(0) + len(e.cstr(u.arg(0))),
                                                      e.cstr(u.arg(1)).encode("latin-1") + b"\0"), u.arg(0))[1]
        e.hooks["__strcat_chk"] = e.hooks["strcat"]
        e.hook(S["_ZN10MtxTexture4BindEv"], lambda u: 0)
        e.hook(S["_ZN9GameClass10KeyTriggerEi"], lambda u: int((self.trig & u.arg(1)) != 0))
        e.hook(S["_ZN9GameClass8KeyStateEi"], lambda u: int((self.keys & u.arg(1)) != 0))
        e.hook(S["_ZN9GameClass9KeyRepeatEi"], lambda u: int((self.rep & u.arg(1)) != 0))

        e.w64(G + 0x172F8, o.gfx)  # GameClass's MtxGraphics3D (the matrix stack; nothing is drawn)
        e.field_real = True
        # The field's snprintf wrapper: "mc%d_%d.dat", "feimg%d_%d.dat" ... Its size is compiled in (x1 is not set).
        e.hook(0x3BBDC4, lambda u: (u.uc.reg_write(UC_ARM64_REG_X1, 0x40), o.fmt(u))[1])
        e.hooks["strcmp"] = lambda u: int(e.cstr(u.arg(0)) != e.cstr(u.arg(1)))
        # The battle pause: GameClass's main mode has left the battle again. Its transition effect plays for real (Milestone 116:
        # it answered "none" here, which hid that the port's transitions 2 / 3 were too short).
        e.hook_opt(S["_ZN9GameClass9ModeCheckEi"], lambda u: 0 if u.arg(1) == 4 else None)
        # The menu: opened and left again (its own state is not the field's; what it changes is not traced).
        for name, v in (("_ZN9MenuClass8MenuInitEib", 0), ("_ZN9MenuClass8MenuFuncEv", 1), ("_ZN9MenuClass13SetHelpDialogEiib", 0),
                        ("_ZN9GameClass14StartSaveSceneEi", 0)):
            e.hook(S[name], lambda u, v=v: v)
        # The connect pause's dialog (DOWNLOAD): the scenario is owned, step 11 "success" (Milestone 117; the port answers the same).
        e.hook(S[P + "18MoveConnectCertifyEv"], lambda u: (e.w32(F + 0xFBB0, 11), e.w32(F + 0xFBB4, 11), 0)[2])
        self.answers = []

        def is_play(u):
            if not self.answers:
                self.asked_more = True
                return 0
            return self.answers.pop(0)
        self.asked_more = False
        e.hook(S["_ZN14SoundCtrlClass9IsPlayBGMEv"], is_play)
        # T102 (a) (Milestone 185): the tick's sound orders (the trace's U lines), only while SceneMain runs.
        self.snd, self.in_tick = [], False
        for what, name, n in ((0, "10ReserveBGMEib", 2), (1, "9ReserveSEEi", 1), (2, "10ReserveSE2Ei", 1), (3, "4StopEib", 2),
                              (4, "13ReserveJINGLEEi", 1), (5, "10BGMFadeSetEii", 2), (6, "11BGMFadeInitEv", 0)):
            def order(u, what=what, n=n):
                if self.in_tick:
                    a = [emu_ticks.s32(u.arg(1)) if n >= 1 else 0, (u.arg(2) & (1 if what in (0, 3) else 0xFFFFFFFF)) if n >= 2 else 0]
                    self.snd.append("%d,%d,%d" % (what, a[0], emu_ticks.s32(a[1])))
                return 0
            e.hook(S["_ZN14SoundCtrlClass" + name], order)
        self.n, self.synced = [0] * len(COUNT), False
        for k, name in enumerate(COUNT):
            def cnt(uc, a, sz, _, k=k):
                # (the far backdrop, the background layer and the effects step animators of their own: the charas' only)
                if k < len(COUNT) - 1 or 0x3B55DC <= uc.reg_read(UC_ARM64_REG_LR) < 0x3B9400:
                    self.n[k] += 1
            e.uc.hook_add(UC_HOOK_CODE, cnt, begin=S[name], end=S[name])
            e.uc.ctl_remove_cache(S[name], S[name] + 4)
        if os.environ.get("EMU_DBG"):  # every script line the original runs
            def line(uc, a, sz, _):
                r = struct.unpack("<4i", uc.mem_read(e.arg(2), 16))
                print("script %d line %d: %s" % (r[0], r[3], bytes(uc.mem_read(e.arg(1), 24)).hex(" ")))
            e.uc.hook_add(UC_HOOK_CODE, line, begin=S[P + "10MoveScriptEPcPi"], end=S[P + "10MoveScriptEPcPi"])
        # The boot's platform stubs may name field functions (FieldImageDispose): the field itself runs for real.
        # TitleSceneInit @ 0x3dc9a0 / 0x3dc9a8: a new game's records, before a file is loaded too (Milestone 116)
        e.call("_ZN9GameClass12InitGameDataEv", G)
        e.call("_ZN9GameClass13ReadStartDataEv", G)
        e.call(P + "10InitializeEv", F)
        e.call(P + "14FieldSceneInitEv", F)
        e.call("_ZN9GameClass20ReadStoryMessageDataEv", G)  # (the boot read msg0.dat in language 0)
        e.w32(F + 0xE464, chapter)  # variable 5:3 (New Game's scenario)
        o.rng = emu_ticks.BionicRandom(seed)
        # SetMapChange(0x10000, map, layer, x, y, dir, keep 0)'s words
        e.uc.mem_write(F + 0xC50, struct.pack("<6i", mp, layer, x, y, d, 0))
        e.w32(F + 0xC20, 0x10000)
        o.low.clear()

    def load(self, slot, image):
        """The G line (Milestone 108): the game came from save.bin: GetGameData (and LoadResumeData for the suspend image)
        on the same bytes, then FieldMapLoad's / FieldMapContinue's SetMapChange words (the request itself: the wipe's)."""
        e, S = self.e, self.e.syms
        e.hook(S["_Z12SetFixScreenb"], lambda u: 0)
        e.hook(S["_ZN14SoundCtrlClass12SetBGMVolumeEi"], lambda u: 0)
        e.hook(S["_ZN14SoundCtrlClass11SetSEVolumeEi"], lambda u: 0)
        p = e.alloc(len(image) + 16, image)
        if e.call("_ZN9GameClass11GetGameDataEPc", G, p) & 1 != 1:
            raise SystemExit("emu_fieldtick: the original refuses the save image")
        if slot == 15:
            e.call(P + "14LoadResumeDataEPci", F, p, 0x3B5C)
        e.call("_ZN9GameClass20ReadStoryMessageDataEv", G)
        w = [e.r32(F + o) for o in (0xDC10, 0xC70, 0xC74, 0xC78, 0xC80)]
        e.uc.mem_write(F + 0xC50, struct.pack("<6i", *w, 1 if slot == 15 else 0))
        e.w32(F + 0xC20, 0x10002 if slot == 15 else 0x10001)
        self.o.low.clear()

    def tick(self):
        e = self.e
        self.n = [0] * len(COUNT)
        if self.synced:  # GameClass::run's PaletteSync after the last step
            e.call("_ZN16PaletteCtrlClass11PaletteSyncEv", G + 0x180)
        self.synced = True
        if self.no_enc:
            e.w32(F + 0xAD0, 0)
        e.w32(G + 0x17544, self.keys)
        e.w32(G + 0x17548, self.trig)
        e.w32(G + 0x1754C, self.rep)
        try:
            self.in_tick = True
            e.call(P + "9SceneMainEv", F)
            self.in_tick = False
        except Exception:
            print("emu_fieldtick: stopped at pc %#x lr %#x" % (e.uc.reg_read(UC_ARM64_REG_PC), e.uc.reg_read(UC_ARM64_REG_LR)))
            raise
        if e.uc.reg_read(UC_ARM64_REG_PC) != emu_core.RET:
            raise SystemExit("emu_fieldtick: SceneMain stopped at %#x" % e.uc.reg_read(UC_ARM64_REG_PC))

    def state(self, t):
        e, r = self.e, self.o.rng
        rd = e.uc.mem_read
        out = "T %d %x %x %d %d %d %08x |" % (t, e.r32(F + 0xC18) & 0xFFFFFFFF, e.r32(F + 0xC20) & 0xFFFFFFFF, e.r32(F + 0xDC10),
                                             r.f, r.r[r.f], zlib.crc32(bytes(rd(F + 0xE464, 0xF2CC - 0xE464))))
        n = e.r32(F + 0xF3F8) + e.r32(F + 0xF3D8)
        cnt, stk = e.r64(F + 0xF420), e.r64(F + 0xF418)
        for i in range(n):
            c = e.r32(cnt + 4 * i)
            if c > 0:
                w = struct.unpack("<7i", rd(e.r64(e.r64(stk + 8 * i) + 8 * (c - 1)), 28))
                out += " %d:%d,%d,%d,%d" % (i, c, w[3], w[5], w[6])
        out += " |"
        raw = bytes(rd(F + 0xC68, 64 * 0xC8))
        for k in range(64):
            w = [struct.unpack_from("<i", raw, k * 0xC8 + o)[0] for o in OFF]
            if w[11] & 0x800:
                out += " %d:" % k + ",".join(map(str, w))
        out += " |" + self.o.palette_text(0x2C) + " | fog:%08x menu:%08x save:%08x" % tuple(
            e.r32(a) & 0xFFFFFFFF for a in (F + 0xF9D0, e.r64(F + 0xFBE8) + 0x74, e.r64(F + 0xFBF0) + 0x74))
        for i in range(8):
            b = e.r64(F + 0xFC30 + 8 * i)
            if b and s32(e.r32(F + 0xFC70 + 4 * i)) >= 0 and e.r8(F + 0xFC98 + i):
                out += " button%d:%08x" % (i, e.r32(b + 0x74) & 0xFFFFFFFF)
        # (Milestone 132) the shake record +0xda70 and each layer's MAP_SCROLL velocity and accumulator: what moves the picture as a whole
        out += " | shake:" + ",".join(str(v) for v in struct.unpack("<15i", rd(F + 0xDA70, 60)))
        rec = e.r64(F + 0xDBA8)
        for i in range(s32(e.r32(F + 0xDC38)) if rec else 0):
            out += " drift%d:%d,%d,%d,%d" % ((i,) + struct.unpack("<4i", rd(rec + 0x30 * i + 0x10, 16)))
        # (T118, Milestone 203) each layer's scroll +0x00 / +0x04 and +0x28 / +0x2c: the camera of the drawn charas
        for i in range(s32(e.r32(F + 0xDC38)) if rec else 0):
            out += " cam%d:%d,%d,%d,%d" % ((i,) + struct.unpack("<2i", rd(rec + 0x30 * i, 8)) + struct.unpack("<2i", rd(rec + 0x30 * i + 0x28, 8)))
        # (T89 (b), Milestone 180) the fade / flash block FieldClass+0x1c..+0x40
        out += " | fade:" + ",".join(str(v) for v in struct.unpack("<9i", rd(F + 0x1C, 36)))
        return out


REGIONS = (("party", 0x21424, 4), ("slots", 0x21428, 0x60), ("gil", 0x21488, 12), ("magic", 0x21494, 96), ("ability", 0x214F4, 48),
           ("jobs", 0x21524, 3), ("entry", 0x2172C, 3), ("bag", 0x21730, 4), ("counts", 0x21734, 0x1E00),
           ("order", 0x23534, 0x1E00), ("memory", 0x4DEB4, 20), ("members", 0x1A180, 24 * 0x4C4))


def regions(e):
    """GameClass's own records (the trace's P line): name:crc, the members without their names."""
    out = []
    for name, off, n in REGIONS:
        b = bytearray(e.uc.mem_read(G + off, n))
        if name == "members":
            for k in range(0, n, 0x4C4):
                b[k:k + 0x30] = bytes(0x30)
        out.append("%s:%08x" % (name, zlib.crc32(bytes(b))))
    return out


CAM_RE = re.compile(r" cam\d+:[-0-9,]+")


def parts(line):
    """A T line's values, part by part (M182, T70 (a)'s side find: the original's shake part ends with a space the port's
    does not -- the raw text differed on every tick of such maps and hid real mismatches; values are compared, not spacing)."""
    return [p.split() for p in line.rstrip("\n").split("|")]


def diff(a, b):
    """What differs between two T lines, named."""
    pa, pb = a.split("|"), b.split("|")
    ha, hb = pa[0].split(), pb[0].split()
    names = ["", "tick", "mode", "next mode", "map", "random f", "random word", "variables"]
    out = ["%s %s/%s" % (names[i], x, y) for i, (x, y) in enumerate(zip(ha, hb)) if x != y]
    if pa[1] != pb[1]:
        out.append("stacks port%s original%s" % (pa[1], pb[1]))
    ca = dict(x.split(":") for x in pa[2].split())
    cb = dict(x.split(":") for x in pb[2].split())
    for k in sorted(set(ca) | set(cb), key=int):
        if ca.get(k) != cb.get(k):
            if k not in ca or k not in cb:
                out.append("chara %s only in the %s" % (k, "port" if k in ca else "original"))
                continue
            out.append("chara %s " % k + " ".join("%s %s/%s" % (OFFN[i], x, y) for i, (x, y) in
                                                   enumerate(zip(ca[k].split(","), cb[k].split(","))) if x != y))
    if pa[4:] != pb[4:]:
        ga, gb = dict(x.split(":") for x in pa[4].split()), dict(x.split(":") for x in pb[4].split())
        out.append("colours " + " ".join("%s %s/%s" % (k, ga.get(k), gb.get(k)) for k in sorted(set(ga) | set(gb)) if ga.get(k) != gb.get(k)))
    if pa[3] != pb[3]:
        ga, gb = dict(x.split(":") for x in pa[3].split()), dict(x.split(":") for x in pb[3].split())
        out.append("palettes " + " ".join("%#x %s/%s" % (int(k), ga.get(k), gb.get(k)) for k in
                                          sorted(set(ga) | set(gb), key=int) if ga.get(k) != gb.get(k)))
    return out


def main():
    args = [a for k, a in enumerate(sys.argv) if k and not a.startswith("--") and sys.argv[k - 1] != "--items"]
    canary = "--canary" in sys.argv
    lines = open(args[2]).read().split("\n")
    start = next(list(map(int, l.split()[1:])) for l in lines if l.startswith("S "))
    f = Field(args[0], args[1], start)
    for l in lines:  # the members' names, which Android takes from its Java side
        if l.startswith("Y "):
            k, name = int(l.split()[1]), bytes.fromhex((l.split() + [""])[2])
            f.e.w64(f.e.r64(G + 0x213E0) + 8 * k, f.e.alloc(len(name) + 1, name + b"\0"))
            f.e.uc.mem_write(G + 0x1A180 + 0x4C4 * k, (name + bytes(0x30))[:0x30])
    for l in lines:
        if l.startswith("G "):
            f.load(int(l.split()[1]), bytes.fromhex(l.split()[2]))
    f.tick()  # the first map's ModeInit
    ticks = bad = cbad = rbad = maps = cambad = 0
    recs = None
    first, vbad, region = None, False, bytearray(0xF2CC - 0xE464)
    # The event sweep (event_sweep.py, --items <file>): Z starts an item with the port's state, its counts are its own line.
    out = open(sys.argv[sys.argv.index("--items") + 1], "w") if "--items" in sys.argv else None
    item, left, said, at = None, "", [], (0, 0)

    def close():
        if item is not None and out:
            out.write("%d %d %d %s %s\n" % (item, ticks - at[0], bad + cbad + rbad - at[1], left or "-", " / ".join(said)[:700]))
            out.flush()
    total = [0] * len(COUNT)
    sbad, sorders, pads, port_snd = 0, 0, 0, []

    def sounds(at):
        """T102 (a): the last tick's sound orders, the port's U lines against the original's calls."""
        nonlocal sbad, sorders, port_snd
        sorders += bool(f.snd or port_snd)
        if f.snd != port_snd and not left:
            sbad += 1
            if sbad <= 5:
                print("emu_fieldtick: SOUND %s: port %s original %s" % (at, port_snd, f.snd))
            if len(said) < 2:
                said.append("%s: SOUND port %s original %s" % (at, port_snd, f.snd))
        f.snd, port_snd = [], []
    for li, l in enumerate(lines):
        if l.startswith("U "):
            if l.split()[1].startswith("7,"):  # (the pad UI's own sound, PlayUi: the port's ENHANCEMENT, T102 (b); counted, not compared)
                pads += 1
            else:
                port_snd.append(l.split()[1])
            continue
        if l == "M" or l.startswith("I "):
            sounds("before " + (l[:12] if l != "M" else "a map load"))
        if l.startswith("Z "):
            close()
            item, left, said, at = int(l.split()[1]), "", [], (ticks, bad + cbad + rbad)
            f.o.pick = f.o.button = None
            f.e.uc.mem_write(F + 0xE464, bytes.fromhex(l.split()[2]))
            f.e.uc.mem_write(F + 0xF2CC, bytes(0x104))  # (the trigger queue: an item cut off in the middle of a wait leaves one)
            continue
        if left:
            if l.startswith("P "):  # (the trace writes the records' line only when one changed)
                recs = l.split()[1:]
            continue
        if l == "M" or l.startswith("I "):  # this tick's answers: the trace wrote them before the tick's line
            f.answers = []
            for q in reversed(lines[:li]):
                if q[:2] in ("T ", "I ") or q == "M":
                    break
                if q.startswith("A "):
                    f.answers.insert(0, int(q[2:]))
        if l == "M" or l.startswith("I "):
            _, t, k, g, r = (l.split() + ["0"])[:5] if l != "M" else (0, 0, "0", "0", "0")
            f.keys, f.trig, f.rep = int(k, 16), int(g, 16), int(r, 16)
            try:
                f.tick()
            except (SystemExit, Exception) as x:
                if item is None:
                    raise
                # (an access outside the memory: the original itself crashes here, e.g. a PALETTE on a chara that is not there)
                left = "crash" if isinstance(x, UcError) else "stopped"
                said.append("the original stopped: %s at %#x" % (str(x)[:80], f.e.uc.reg_read(UC_ARM64_REG_PC)))
                bad += left == "stopped"
                continue
            if item is not None and f.o.low:
                # NULL read: the event names a chara that is not there (started without the story before it). A phone crashes; the
                # port skips the line. Nothing to compare from here.
                left = "null"
                said.append("NULL read %s" % ", ".join("%#x@%s<-%s" % (a, near(f.e, pc), near(f.e, lr)) for a, pc, lr in list(dict.fromkeys(f.o.low))[:2]))
                f.o.low.clear()
                continue
            if l == "M":
                maps += 1
                continue
            scene = f.e.r32(F + 0xC20)
            port = next((q.split()[3] for q in lines[li:] if q.startswith("T ")), "0")
            if scene >> 16 not in (1, 2, 3, 4, 5, 6) or (scene >> 16 == 3 and int(port, 16) >> 16 != 3):
                if item is not None:
                    left = {5: "connect", 0x10: "end"}.get(scene >> 16, "mode%x" % scene)
                    continue
                print("emu_fieldtick: the original leaves the field at tick %s (mode %#x: %s); the port's own scene from here"
                      % (t, scene, {3: "menu", 4: "battle", 5: "connect", 6: "sound wait"}.get(scene >> 16, "?")))
                break
            ticks += 1
        elif l.startswith("R "):
            w = list(map(int, l.split()[1:]))
            f.o.rng.f, f.o.rng.b, f.o.rng.r = w[0], w[1], w[2:33]
        elif l.startswith("D "):  # a piece of GameClass as a battle, a menu visit or the test's options left it
            off, h = int(l.split()[1], 16), bytes.fromhex(l.split()[2])
            if off == 0x1A180:  # (the members: their names stay)
                for k in range(0, len(h), 0x4C4):
                    f.e.uc.mem_write(G + off + k + 0x30, h[k + 0x30:k + 0x4C4])
            else:
                f.e.uc.mem_write(G + off, h)
                if off == 0x21730:  # (SetUseItemBagNo keeps the bag's counts and order as pointers too)
                    for p, base in ((0x25338, 0x21734), (0x25340, 0x23534)):
                        f.e.w64(G + p, G + base + 0xA00 * h[0])
        elif l.startswith("C "):  # a new / loaded game's records: what differs, by offset (a member's: member +offset)
            off, h = int(l.split()[1], 16), bytes.fromhex(l.split()[2])
            mine = bytes(f.e.uc.mem_read(G + off, len(h)))
            d = [i for i in range(len(h)) if h[i] != mine[i] and not (off == 0x1A180 and i % 0x4C4 < 0x30)]
            if d:
                rbad += 1
                print("emu_fieldtick: START GameClass+%#x: %d bytes differ: %s" % (off, len(d), " ".join(
                    ("%d+%#x" % (i // 0x4C4, i % 0x4C4) if off == 0x1A180 else "%#x" % i) + " %02x/%02x" % (h[i], mine[i]) for i in d[:24])))
        elif l.startswith("O "):  # BattleClass +0x7dec, what GetReferenceBattle reads as the battle's result
            f.e.w32(G + 0x4CB6C, int(l.split()[1]))
        elif l.startswith("W "):
            f.o.pick = int(l.split()[1])
        elif l.startswith("B "):
            f.o.button = int(l.split()[1])
        elif l.startswith("J "):
            f.e.call("_ZN9GameClass7AddItemEii", G, *map(int, l.split()[1:]))
        elif l.startswith("H "):  # (Milestone 168, STEP 4) a menu visit's item / field spell event: ItemFunc / MagicFunc call
            f.e.call(P + "13CallItemEventEi", F, int(l.split()[1]))  # FieldClass::CallItemEvent from inside MenuFunc
        elif l.startswith("F "):
            f.e.call(P + "7SetFlagEiib", F, *map(int, l.split()[1:]))
        elif l.startswith("Q "):
            f.e.call(P + "11SetVariableEiii", F, *[int(x) & 0xFFFFFFFF for x in l.split()[1:]])
        elif l.startswith("K "):  # SetMapChangeSelect's words (the sweep's map)
            w = list(map(int, l.split()[1:]))
            f.e.w32(F + 0xE464, w[0])
            f.e.uc.mem_write(F + 0xC50, struct.pack("<6i", *w[1:6], 0))
            f.e.w32(F + 0xC20, 0x10000)
        elif l.startswith("E "):
            f.e.call(P + "10StartEventEi", F, s32(f.e.call(P + "14EventIDToIndexEi", F, int(l.split()[1]))))
        elif l.startswith("V"):
            for x in l.split()[1:]:
                o, v = x.split(":")
                struct.pack_into("<i", region, int(o), int(v))
            if vbad:
                now = bytes(f.e.uc.mem_read(F + 0xE464, len(region)))
                print("emu_fieldtick:   variables (FieldClass+offset port/original): " + " ".join(
                    "%#x %d/%d" % (0xE464 + o, *struct.unpack_from("<i", region, o), *struct.unpack_from("<i", now, o))
                    for o in range(0, len(region) - 3, 4) if region[o:o + 4] != now[o:o + 4])[:600])
        elif l.startswith("T "):
            vbad = False
            want = f.state(int(l.split()[1]))
            # (T118, M203: each layer's scroll record "camN"; M204, THE CAMERA: the port's records are the original's at every window
            # size -- the renderer widens its own copy -- so a camera mismatch is a state mismatch again; still named on its own line)
            cams_p, cams_o = CAM_RE.findall(l), CAM_RE.findall(want)
            if cams_p != cams_o:
                cambad += 1
                if cambad <= 2:
                    print("emu_fieldtick: CAMERA tick %s: port %s, original %s" % (l.split()[1], " ".join(cams_p)[:200], " ".join(cams_o)[:200]))
            l, want = CAM_RE.sub("", l), CAM_RE.sub("", want)
            if parts(want) != parts(l) or cams_p != cams_o:
                bad += 1
                if len(said) < 2:
                    said.append("tick %s: %s" % (l.split()[1], "; ".join(diff(l, want))[:400]))
                if bad <= int(os.environ.get("EMU_SHOW", "5")):
                    vbad = l.split("|")[0].split()[7] != want.split("|")[0].split()[7]
                    print("emu_fieldtick: MISMATCH tick %s: %s" % (l.split()[1], "; ".join(diff(l, want))[:900]))
                    if os.environ.get("EMU_RAW"):  # (Milestone 164: both lines whole, e.g. a part diff() does not name)
                        print("emu_fieldtick: port     %s\nemu_fieldtick: original %s" % (l.rstrip("\n"), want.rstrip("\n")))
                first = first if first is not None else int(l.split()[1])
        elif l.startswith("N "):
            mine = list(map(int, l.split()[2:]))
            if li + 1 < len(lines) and lines[li + 1].startswith("P "):
                recs = lines[li + 1].split()[1:]
            now = regions(f.e)
            if recs is not None and now != recs:
                rbad += 1
                if len(said) < 2:
                    said.append("tick %s: RECORDS %s" % (l.split()[1], " ".join(a.split(":")[0] for a, b in zip(recs, now) if a != b)))
                if rbad <= int(os.environ.get("EMU_SHOW", "5")):
                    print("emu_fieldtick: RECORDS tick %s: %s" % (l.split()[1], " ".join(
                        a.split(":")[0] for a, b in zip(recs, now) if a != b)))
                    print("emu_fieldtick:   the original's: " + " ".join(
                        "%s %s" % (n, bytes(f.e.uc.mem_read(G + off, size)).hex()) for (n, off, size), a, b in zip(REGIONS, recs, now)
                        if a != b and size <= 0x60))
            total = [a + b for a, b in zip(total, f.n)]
            if mine != f.n:
                cbad += 1
                if len(said) < 2:
                    said.append("tick %s: COUNT %s" % (l.split()[1], ", ".join("%s %d/%d" % (NAMES[i], a, b) for i, (a, b) in
                                                                             enumerate(zip(mine, f.n)) if a != b)))
                if cbad <= 5:
                    print("emu_fieldtick: COUNT tick %s: %s" % (l.split()[1], ", ".join(
                        "%s port %d original %d" % (NAMES[i], a, b) for i, (a, b) in enumerate(zip(mine, f.n)) if a != b)))
    sounds("at the end")
    close()
    if f.asked_more:
        print("emu_fieldtick: the original asked for IsPlayBGM more often than the port")
        cbad += 1
    if f.o.low:
        print("emu_fieldtick: reads below 0x1000: %s" % sorted({(hex(a), hex(b), hex(c)) for a, b, c in f.o.low})[:6])
    print("emu_fieldtick: calls " + ", ".join("%s %d" % (n, c) for n, c in zip(NAMES, total)))
    if f.undef:
        print("emu_fieldtick: %d reads past the map's encounter areas (undefined in the original), answered 0 as in the port" % f.undef)
    cbad += sbad  # (T102 (a): a sound order is a call; the gates' "0 count mismatches" fails on it too)
    print("emu_fieldtick: sound orders compared: %d mismatches (%d ticks with orders; %d pad UI sounds not compared)" % (sbad, sorders, pads))
    print("emu_fieldtick: %d camera mismatches (the layers' scroll records)" % cambad)
    print("emu_fieldtick: %d ticks, %d map loads, %d state mismatches, %d count mismatches, %d record mismatches%s" % (
        ticks, maps + 1, bad, cbad, rbad, "" if first is None else " (first at tick %d)" % first))
    if canary:
        print("emu_fieldtick: canary %s" % ("caught" if bad or cbad or rbad else "NOT caught"))
        return 0 if bad or cbad or rbad else 1
    return 1 if bad or cbad or rbad or ticks == 0 else 0


if __name__ == "__main__":
    sys.exit(main())
