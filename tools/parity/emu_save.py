#!/usr/bin/env python3
"""emu_save.py -- save.bin parity (Milestone 108): game/save_bin.cpp and game/save_flow.cpp.

After the real boot (the job / ability / item tables and the members of a new game) it runs the original on generated
GameClass / FieldClass images:
  1..9    SaveData, LoadData, SaveResumeData, LoadResumeData, SetMemberData, ReadMemberData, SetGameData, GetGameData,
          LoadSaveSlotInfo(slot, buffer) on slot images (valid ones, wrong sums, other status bytes)
  10..21  LoadSaveSlotInfo(slot), LoadSaveInfo, IsSaveEnable / IsSusupendSaveEnable, SaveGameData, SwapSaveData,
          LoadGameData, SaveSuspendData, LoadSuspendData, DeleteSaveData, InitSystemSaveBuffer, FlushSystemSave,
          Save / GetSystemSave on a whole 260,000-byte save.bin (loadSaveFile / GameClass::saveData served from memory)
  30..37  the save scene: SaveSceneExec (with UpdateSaveSceneMode, EndSaveScene, StartEndSaveScene, StartDialog),
          StartSaveScene (both, with InitSaveScene), SetSaveSceneStartClearSave, ReleaseSaveSceneImage, the getters
and compares the result, every image byte, every file write and the scene's ordered calls with the port's
(tools/parity/save_cases.cpp). Every instruction of RANGES must run (DEAD: the proven exceptions); reads below 0x1000
fail. Canary: job points read little endian, the list wraps one row early.

usage: emu_save.py <libjniproxy.so> <main.obb> <save_cases> [cases] [seed] [--canary]
"""
import os
import random
import struct
import subprocess
import sys
import tempfile

from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ
from unicorn.arm64_const import UC_ARM64_REG_PC, UC_ARM64_REG_SP, UC_ARM64_REG_X1

import emu_core
import obb as obbmod

G = emu_core.GAME
F = 0x350D0
FILE = 260000
SLOT, SUSPEND = 0x3B5C, 0x5A9D
RANGES = {
    "FieldClass::SaveData": (0x3B0BAC, 0x3B1060), "FieldClass::LoadData": (0x3B1060, 0x3B15BC),
    "FieldClass::SaveResumeData": (0x3B15BC, 0x3B1788), "FieldClass::LoadResumeData": (0x3B179C, 0x3B1994),
    "ReadMemberData": (0x3F0274, 0x3F08AC), "SetMemberData": (0x3F08AC, 0x3F0D20), "SetGameData": (0x3F0D20, 0x3F149C),
    "GetGameData": (0x3F149C, 0x3F1C8C), "SaveSuspendData": (0x3F1C8C, 0x3F1DB0),
    "LoadSaveSlotInfo(int)": (0x3F1DB0, 0x3F1EA4), "LoadGameData(char*)": (0x3F1EA4, 0x3F1EA8),
    "LoadSaveSlotInfo": (0x3F1EA8, 0x3F21A4), "SaveGameData": (0x3EDDD4, 0x3EDEF0), "SwapSaveData": (0x3EDEF0, 0x3EE09C),
    "LoadGameData": (0x3EE09C, 0x3EE190), "LoadSuspendData": (0x3EE190, 0x3EE270), "DeleteSaveData": (0x3EE270, 0x3EE314),
    "LoadSaveInfo": (0x3E0C3C, 0x3E0DF0), "IsSusupendSaveEnable": (0x3E0DF0, 0x3E0E08), "IsSaveEnable": (0x3E0E08, 0x3E0F00),
    "InitSystemSaveBuffer": (0x3D9864, 0x3D9934), "FlushSystemSave": (0x3D8590, 0x3D8600), "Save": (0x3D9A04, 0x3D9A9C),
    "GetSystemSave": (0x3EAEA8, 0x3EAEBC),
    "SaveSceneExec": (0x3D9D1C, 0x3DA824), "EndSaveScene": (0x3DC9DC, 0x3DCAD4), "StartSaveScene(int)": (0x3E1680, 0x3E16EC),
    "StartSaveScene(int, int)": (0x3EC8C8, 0x3EC934), "InitSaveScene": (0x3EC934, 0x3ECC00),
    "UpdateSaveSceneMode": (0x3ECC00, 0x3ECFB8), "SetSaveSceneStartClearSave": (0x3ED7E4, 0x3ED854),
    "StartEndSaveScene": (0x3ED854, 0x3ED8C0), "ReleaseSaveSceneImage": (0x3ED8C0, 0x3ED944),
    "IsSaveSceneExec": (0x3D9D0C, 0x3D9D1C), "GetSaveSceneSelectSlot": (0x3ED954, 0x3ED964),
    "StartDialog": (0x3EDBD0, 0x3EDDD4), "DialogExec": (0x3D9BA8, 0x3D9D0C), "EndDialog": (0x3F2AD8, 0x3F2B24),
}
# GameClass offset, size: the order of save_cases.cpp's EachGame.
GAME = [(0x19FDC, 4), (0x19FE0, 4), (0x19FE4, 4), (0x19FE8, 4), (0x1A130, 8), (0x1A138, 4), (0x1A13C, 4), (0x1A140, 4),
        (0x1A144, 4), (0x1A148, 4), (0x1A14C, 20), (0x1A170, 4), (0x1A174, 4), (0x1A178, 4), (0x21734, 0x1E00),
        (0x23534, 0x1E00), (0x2172C, 3), (0x25348, 16), (F, 1), (F + 4, 4), (F + 0x5B4, 4), (F + 0xAD0, 4), (F + 0xAE8, 4),
        (F + 0xDC10, 4), (F + 0xDC58, 4), (F + 0xC68, 0x3200), (F + 0x7A68, 0x2000), (F + 0x9D78, 4),
        (0x1A180, 24 * 0x4C4), (0x21730, 4), (0x21494, 0x60), (0x214F4, 0x30), (0x21488, 12), (0x21424, 4), (0x21428, 0x60),
        (0x21400, 0x20), (0x21524, 3), (0x4DEB4, 20), (F + 0xE464, 0xF2CC - 0xE464)]
SLOTS = [(0x4E104, 16 * 0x28), (0x4E384, 16 * 0x20), (0x4E584, 16 * 0x2620)]
SCENE = [(0x4E0C8, 1), (0x4E0CC, 4), (0x4E0D0, 4), (0x4E0D4, 4), (0x4E0DC, 4), (0x4E0E0, 4), (0x4E0E4, 4), (0x4E0E8, 4),
         (0x4E0EC, 4), (0x4E0F0, 4), (0x4E0F4, 4), (0x4E0F8, 4), (0x4E0FC, 1), (0x4E100, 4), (0x4DEF0, 1), (0x4DEF1, 1),
         (0x4DEF4, 4), (0x4DEF8, 4), (0x4DF10, 4), (0x4DF14, 1), (0xA4, 4), (0xA8, 4), (0x17604, 1), (0x17618, 1),
         (0x1761C, 16), (0x1762C, 8), (0x17544, 16), (0x175F8, 4), (0x19FE0, 4), (0x34460, 1), (0x35004, 4), (0x35008, 4),
         (0x35014, 4), (0x35018, 4), (0x3502C, 1), (0x35044, 4), (0x35048, 4), (0x35064, 4)]
OPS = {1: "_ZN10FieldClass8SaveDataEPci", 2: "_ZN10FieldClass8LoadDataEPci", 3: "_ZN10FieldClass14SaveResumeDataEPci",
       4: "_ZN10FieldClass14LoadResumeDataEPci", 5: "_ZN9GameClass13SetMemberDataER13MEMBER_STATUSPci",
       6: "_ZN9GameClass14ReadMemberDataER13MEMBER_STATUSPci", 7: "_ZN9GameClass11SetGameDataEPc",
       8: "_ZN9GameClass11GetGameDataEPc", 9: "_ZN9GameClass16LoadSaveSlotInfoEiPc", 10: "_ZN9GameClass16LoadSaveSlotInfoEi",
       11: "_ZN9GameClass12LoadSaveInfoEv", 12: "_ZN9GameClass12IsSaveEnableEv", 13: "_ZN9GameClass12SaveGameDataEi",
       14: "_ZN9GameClass12SwapSaveDataEii", 15: "_ZN9GameClass12LoadGameDataEi", 16: "_ZN9GameClass15SaveSuspendDataEv",
       17: "_ZN9GameClass15LoadSuspendDataEv", 18: "_ZN9GameClass14DeleteSaveDataEi",
       19: "_ZN9GameClass20InitSystemSaveBufferEv", 20: "_ZN9GameClass15FlushSystemSaveEv", 21: "_ZN9GameClass4SaveEii",
       30: "_ZN9GameClass13SaveSceneExecEv", 31: "_ZN9GameClass14StartSaveSceneEi", 32: "_ZN9GameClass14StartSaveSceneEii",
       33: "_ZN9GameClass26SetSaveSceneStartClearSaveEv", 34: "_ZN9GameClass21ReleaseSaveSceneImageEv",
       35: "_ZN9GameClass17StartEndSaveSceneEv", 36: "_ZN9GameClass15IsSaveSceneExecEv",
       37: "_ZN9GameClass22GetSaveSceneSelectSlotEv", 38: "_ZN9GameClass11StartDialogEiPKcS1_iib",
       39: "_ZN9GameClass10DialogExecEv", 40: "_ZN9GameClass9EndDialogEv"}
# save_flow.h Fn
(SE, STOP, INITW, MOVEW, ADDW, ADDR, SCROLL, SCROLLTO, PANEL, UPDINFO, READIMG, RELIMG, NEWW, FREEW, CLEAR, DTEXT, DBTN, TITLE,
 SAVE, LOAD, LOADS, DEL, SWAP, USED, SYS, MAPLOAD, MAPCONT, DLGW, DLGRESET, DLGFREE) = range(1, 31)
BUF = 0x60000000  # the buffers
NAMES = 0x60400000
TEXT = 0x60100000  # the system messages: message i at TEXT + 16 * i
TITLE_TEXT, PARSED = TEXT + 0x10000, TEXT + 0x20000
s32 = lambda v: struct.unpack("<i", struct.pack("<I", v & 0xFFFFFFFF))[0]  # noqa: E731


def dead():
    """The proven exceptions (one reason per group of DEAD)."""
    d = set()
    for lo, hi in DEAD:
        d.update(range(lo, hi, 4))
    return d


DEAD = [
    # The compiler's "do the ranges overlap" copies of vectorised loops: the image is a bytearray's own heap block, never
    # inside GameClass / FieldClass, so the overlap tests are never true.
    (0x3B1740, 0x3B1764), (0x3B194C, 0x3B1970), (0x3F0530, 0x3F0538), (0x3F0794, 0x3F07B8), (0x3F0B10, 0x3F0B28),
    (0x3F0C40, 0x3F0C74), (0x3F0EC0, 0x3F0F18), (0x3F119C, 0x3F11CC), (0x3F1704, 0x3F1744), (0x3F19E4, 0x3F1A00),
    # ReadMemberData's 16-wide fill needs an ability of 17+ slots that fits the member's slot count +0x302; SetJobStatus
    # (just run) sets that count to the job's own (+0x24) + 2, plus rewards while it is <= 5 (main checks the job table).
    (0x3F071C, 0x3F0754),
    # __stack_chk_fail calls.
    (0x3F1498, 0x3F149C), (0x3F1DAC, 0x3F1DB0), (0x3F1EA0, 0x3F1EA4), (0x3EDEEC, 0x3EDEF0), (0x3EE098, 0x3EE09C),
    (0x3EE18C, 0x3EE190), (0x3EE26C, 0x3EE270), (0x3EE310, 0x3EE314), (0x3E0DEC, 0x3E0DF0), (0x3D9930, 0x3D9934),
    (0x3D9A98, 0x3D9A9C),
    # The exits for a NULL buffer: malloc failed (the port's vectors throw instead).
    (0x3F1D84, 0x3F1D88), (0x3F1E70, 0x3F1E74), (0x3EDEBC, 0x3EDEC0), (0x3EE050, 0x3EE054),
    # C++ landing pads of operator new / the widget constructors (nothing throws).
    (0x3ECBEC, 0x3ECC00), (0x3EDDB0, 0x3EDDD4),
    # system message 476 is NULL: LoadMessageData fills every entry in every language (emu_load).
    (0x3DA39C, 0x3DA3A0),
]


class Original:
    def __init__(self, so, obb_path):
        e = self.e = emu_core.Emu(so)
        e.boot(obb_path)
        e.field_real = True
        uc, S = e.uc, e.syms
        uc.mem_map(BUF, 0x200000)
        e.uc.mem_map(NAMES, 0x40000)
        self.low, self.cov = [], set()
        self.log = bytearray()
        self.ok, self.ans = 1, {}
        self.file = b""
        self.saveptr = 0

        def low(uc_, access, addr, size, value, _):
            self.low.append((addr, uc.reg_read(UC_ARM64_REG_PC)))
        uc.hook_add(UC_HOOK_MEM_READ, low, begin=0, end=0xFFF)
        for lo, hi in RANGES.values():
            uc.hook_add(UC_HOOK_CODE, lambda uc_, a, sz, _: self.cov.add(a), begin=lo, end=hi - 1)
        for n in ("_ZN3App17setMemoryListTypeEi", "_ZN3App19resetMemoryListTypeEv"):
            e.stub(n, 0)

        def pack(*v):
            self.log += struct.pack("<%di" % len(v), *[s32(x) for x in v])

        def load_file(_):
            p = e.alloc(FILE + 16, self.file)
            uc.reg_write(UC_ARM64_REG_X1, FILE)
            return p
        e.hook(S["_Z12loadSaveFilePKc"], load_file)

        def save(_):
            off, p, n = s32(e.arg(2)), e.arg(3), s32(e.arg(4))
            d = bytes(uc.mem_read(p, n))
            pack(ord("W"), off, n)
            self.log += d
            if self.ok:
                f = bytearray(self.file)
                f[off:off + n] = d
                self.file = bytes(f)
            return self.ok
        e.hook(S["_ZN9GameClass8saveDataEPKciPvi"], save)

        def story(_):
            pack(ord("L"), e.r32(G + 0x19FE0))
            e.w32(G + 0x19FE8, e.r32(G + 0x19FE0))
            return 1
        e.hook(S["_ZN9GameClass17LoadStoryGameDataEv"], story)
        vol = [0, 0]

        def bgm(_):
            vol[0] = e.arg(1)

        def se(_):
            vol[1] = e.arg(1)
        e.hook(S["_ZN14SoundCtrlClass12SetBGMVolumeEi"], bgm)
        e.hook(S["_ZN14SoundCtrlClass11SetSEVolumeEi"], se)
        e.hook(S["_Z12SetFixScreenb"], lambda _: pack(ord("V"), vol[0], vol[1], e.arg(0) & 1))
        tm = e.alloc(64, struct.pack("<9i", 59, 41, 22, 15, 11, 126, 0, 0, 0))
        e.hooks["time"] = lambda _: 0
        e.hooks["gmtime"] = lambda _: tm

        # The save scene's calls.
        call = lambda fn, *a: pack(fn, len(a), *a)  # noqa: E731
        self.tok = tok = []

        def hook(name, fn):
            e.hook(S[name], fn)
        x = e.arg
        hook("_ZN14SoundCtrlClass9ReserveSEEi", lambda _: call(SE, x(1)))
        hook("_ZN14SoundCtrlClass4StopEib", lambda _: call(STOP, x(1), x(2)))
        hook("_ZN9MenuClass10InitWidgetEb", lambda _: call(INITW, x(1)))
        hook("_ZN9MenuClass10MoveWidgetEv", lambda _: call(MOVEW))
        hook("_ZN9MenuClass9AddWidgetEii", lambda _: call(ADDW, x(1), x(2)))
        hook("_ZN9MenuClass9AddWidgetEiiiiii", lambda _: call(ADDR, *[x(i) for i in range(1, 7)]))
        hook("_ZN9MenuClass9SetScrollEiiii", lambda _: call(SCROLL, x(1), x(2), x(3), x(4)))
        hook("_ZN9MenuClass8ScrollToEi", lambda _: call(SCROLLTO, x(1)))

        def widget_update(_):
            if self.dialog and x(0) == self.dialog:
                call(DLGW)
                e.w32(x(0) + 0x40, 1 if self.ans["panel"] > 0 else 0)
                e.w32(x(0) + 0x44, self.ans["panel"])
                return
            call(PANEL)
            uc.mem_write(x(0) + 0x18, bytes([self.ans["panel"]]))
        hook("_ZN10MenuWidget6UpdateEv", widget_update)
        hook("_ZN9GameClass20UpdateSaveInfoWidgetEi", lambda _: call(UPDINFO, x(1)))
        hook("_ZN9GameClass22ReadSaveSceneSlotImageEibbb", lambda _: call(READIMG, *[x(i) for i in range(1, 5)]))
        hook("_ZN10MenuWidget16ResetSelectStateEv", lambda _: call(DLGRESET))
        touch = e.alloc(0x40, bytes(0x40))
        self.touch = touch
        e.hook(S["_Z12GetTouchInfov"], lambda _: touch)
        img = [0]

        def dispose(_):
            img[0] = s32(x(1))
        hook("_ZN16PaletteCtrlClass12DisposeImageEi", dispose)

        def release(_):
            i = (x(0) - (G + 0x74F08)) // 0xF0
            call(RELIMG, i if img[0] == 0x188 + i else -1)
        hook("_ZN10MtxAnmCtrl7ReleaseEv", release)

        def token(t, done=None):  # the widget calls that make one step of the port's
            def fn(_):
                if t in "FD" and self.dialog and x(0) == self.dialog:
                    return call(DLGFREE) if t == "D" else None
                tok.append(t)
                for seq, f in (("CICI", NEWW), ("CIBBAA", DBTN), ("FDFD", FREEW), ("FF", FREEW)):
                    if "".join(tok) == seq:
                        call(f)
                        tok.clear()
            return fn
        hook("_ZN10MenuWidgetC1Ev", token("C"))
        hook("_ZN10MenuWidget10InitializeEv", token("I"))
        hook("_ZN10MenuWidget8FinalizeEv", token("F"))
        hook("_ZN10MenuWidgetD1Ev", token("D"))

        def button(_):
            n, sp = s32(x(2)), uc.reg_read(UC_ARM64_REG_SP)
            want = (3, n, -1, {1: 0x88, 2: 0x160}[n], 0xCC, 0x98)
            got = tuple(s32(x(i)) for i in (1, 2, 3, 5, 6, 7))
            if got != want or x(4) != TEXT + 16 * n or e.r32(sp) != 0x28:
                pack(-77)
            return token("B")(_)
        hook("_ZN14JobsMenuButtonC1EiiiPKciiii", button)

        def add_item(_):
            if struct.unpack("<2i", uc.mem_read(x(1) + 0xAC, 8)) != struct.unpack("<2i", uc.mem_read(0x6F5A8, 8)):
                pack(-78)
            return token("A")(_)
        hook("_ZN10MenuWidget7AddItemEP8MenuItem", add_item)

        def title(_):
            call(TITLE, x(1))
            return TITLE_TEXT
        hook("_ZN9GameClass19CreateStoryTitleAllEi", title)
        hook("_ZN9GameClass22StrParseMessageOneLineEPKc", lambda _: x(1) - TEXT + PARSED)

        def dup(_):
            p = x(0)
            if self.titled and p == TEXT + 16 * 7:
                call(DTEXT, 0, 7, 0)
                return p
            call(DTEXT, 1, (p - (PARSED if p >= PARSED else TEXT)) // 16, 1 if p >= PARSED else 0)
            return p
        hook("_Z7_STRDUPPKc", dup)
        self.scene_on = self.titled = False
        self.dialog = 0

        def scene(name, fn):  # (in the scene ops these answer; in the file ops they run)
            e.hook_opt(S[name], lambda _: fn() if self.scene_on else None)
        scene("_ZN9GameClass12SaveGameDataEi", lambda: (call(SAVE, x(1)), self.ans["ok"])[1])
        scene("_ZN9GameClass12LoadGameDataEi", lambda: (call(LOAD, x(1)), self.ans["ok"])[1])
        scene("_ZN9GameClass15LoadSuspendDataEv", lambda: (call(LOADS), self.ans["ok"])[1])
        scene("_ZN9GameClass14DeleteSaveDataEi", lambda: (call(DEL, x(1)), 1)[1])
        scene("_ZN9GameClass12SwapSaveDataEii", lambda: (call(SWAP, x(1), x(2)), 1)[1])
        scene("_ZN9GameClass20InitSystemSaveBufferEv", lambda: (call(SYS), 1)[1])
        scene("_ZN10FieldClass12FieldMapLoadEv", lambda: (call(MAPLOAD), 1)[1])
        scene("_ZN10FieldClass16FieldMapContinueEv", lambda: (call(MAPCONT), 1)[1])

        def used(uc_, access, addr, size, value, _):  # the file's "used" word
            if self.scene_on and addr < G + 0x4E384 and (addr - G - 0x4E104) % 0x28 == 0:
                call(USED, (addr - G - 0x4E104) // 0x28)
        uc.hook_add(UC_HOOK_MEM_READ, used, begin=G + 0x4E104, end=G + 0x4E383)

        def mset(_):
            if x(0) == G + 0x74964 and x(2) == 0x3C0:
                call(CLEAR)
            if x(2):
                uc.mem_write(x(0), bytes([x(1) & 0xFF]) * x(2))
            return x(0)
        e.hooks["memset"] = mset
        self.heap = e.heap
        self.scen_flags = e.r64(G + 0x1A108)
        self.boot = b"".join(bytes(uc.mem_read(G + o, n)) for o, n in GAME)

    def read(self, regs):
        return b"".join(bytes(self.e.uc.mem_read(G + o, n)) for o, n in regs)

    def write(self, regs, d):
        p = 0
        for o, n in regs:
            self.e.uc.mem_write(G + o, d[p:p + n])
            p += n

    def run(self, op, a, game, flags, ok, loaded, buf, slots):
        e, uc = self.e, self.e.uc
        e.heap = self.heap
        del self.log[:]
        self.scene_on = False
        self.write(GAME, game)
        uc.mem_write(self.scen_flags, flags)
        self.ok = ok
        # the loaded map's name for the log (GetGameData @ 0x3f1c14)
        e.w32(G + 0x1A030, 0x7FFF if a[0] & 1 else 0)
        e.w64(G + 0x1A020, NAMES)
        sysb = e.alloc(0x40, slots[-0x41:-1]) if op >= 9 else 0
        if op >= 9:
            self.write(SLOTS, slots[:-0x41])
            e.w64(G + 0x17570, sysb if loaded else 0)
            e.w32(G + 0x17578, 0x40)
            e.w32(G + 0x17580, slots[-1])
        bufs = op < 10
        uc.mem_write(BUF, buf if bufs else b"")
        self.file = b"" if bufs else buf
        r = 0
        if op in (1, 2, 3, 4):
            e.call(OPS[op], G + F, BUF, a[0])
        elif op in (5, 6):
            if op == 6:
                uc.mem_write(e.r64(G + 0x34410) + 0x30 * a[2] + 0x10, bytes([a[3]]))
            e.call(OPS[op], G, G + 0x1A180 + a[1] * 0x4C4, BUF, a[0])
        elif op in (7, 8):
            # LoadGameData(char *) is GetGameData
            r = e.call(0x3F1EA4 if op == 8 and a[0] else OPS[op], G, BUF)
            r = r & 1 if op == 8 else 0
        elif op == 9:
            r = e.call(OPS[op], G, a[0], 0 if a[1] else BUF) & 1
        elif op == 12:
            r = (e.call(OPS[op], G) & 1) | (e.call("_ZN9GameClass20IsSusupendSaveEnableEv", G) & 1) << 1
        elif op == 21:
            r = e.call(OPS[op], G, a[0], a[1]) & 1
            r |= (e.call("_ZN9GameClass13GetSystemSaveEi", G, a[2]) & 0xFF) << 8
        else:
            r = e.call(OPS[op], G, a[0], a[1]) & 1
        log = bytes(self.log)
        if op == 8 and r or op in (15, 17) and r:
            bag = e.r32(G + 0x21730)
            if e.r64(G + 0x25338) != G + 0x21734 + bag * 0xA00 or e.r64(G + 0x25340) != G + 0x23534 + bag * 0xA00:
                log += b"bag pointers"
        out = self.read(GAME) + (bytes(uc.mem_read(BUF, len(buf))) if bufs else self.file)
        if op >= 9:
            p = e.r64(G + 0x17570)
            out += self.read(SLOTS) + (bytes(uc.mem_read(p, 0x40)) if p else slots[-0x41:-1]) + bytes([e.r8(G + 0x17580)])
        return struct.pack("<ii", r, len(log)) + log + out

    def scene(self, op, a, st, used, ok, panel, last, rect):
        e, uc = self.e, self.e.uc
        e.heap = self.heap
        del self.log[:]
        self.tok.clear()
        self.write(SCENE, st)
        for i in range(16):
            e.w32(G + 0x4E104 + 0x28 * i, used[i])
        sysb = bytearray(0x40)
        sysb[0xD] = last
        e.w64(G + 0x17570, e.alloc(0x40, sysb))
        tab = e.alloc(8 * 0x200)
        uc.mem_write(tab, struct.pack("<512Q", *[TEXT + 16 * i for i in range(512)]))
        e.w64(G + 0x4DE00, tab)
        r = e.alloc(0x1000, bytes(0x1000))
        uc.mem_write(r, rect[:2])
        uc.mem_write(r + 0xF8D, rect[2:])
        e.w64(G + 0x4DE60, r)
        old = a[2]  # the last dialog's strings and the two widgets are there / not there
        for o in (0x4DF00, 0x4DF08):
            e.w64(G + o, e.alloc(32, bytes(32)) + 16 if old else 0)
        w = e.alloc(0x100, bytes(0x100)) if a[3] else 0
        e.w64(G + 0x7BF88, w)
        e.w64(G + 0x7BF90, w)
        uc.mem_write(G + 0x74784, b"\x05" * 0x780)
        self.ans = {"ok": ok, "panel": panel}
        self.dialog = e.alloc(0x100, bytes(0x100)) if op in (39, 40) and a[3] else 0
        if op in (39, 40):
            e.w64(G + 0x4DEE8, self.dialog)
        uc.mem_write(self.touch + 0x10, bytes([last & 1]))
        self.scene_on = True
        self.titled = op == 38
        if op == 38:
            v = e.call(OPS[op], G, a[0], TEXT + 16 * 7 if a[1] & 1 else 0, TEXT + 16 * 9 if a[1] & 2 else 0, 0, 0, a[1] >> 2)
        else:
            v = e.call(OPS[op], G, a[0], a[1])
        self.scene_on = False
        v = v & 0xFF if op in (31, 32, 36) else s32(v) if op == 37 else 0
        log = bytes(self.log)
        if self.tok:
            log += b"".join(t.encode() for t in self.tok)
        calls = []
        p = 0
        while p + 8 <= len(self.log):
            fn, n = struct.unpack_from("<2i", self.log, p)
            if not 0 < fn < 31:
                break
            calls.append(fn)
            p += 8 + 4 * n
        pics = bytes(uc.mem_read(G + 0x74784, 0x3C0))
        if RELIMG in calls and pics != b"\xff" * 0x1E0 + bytes(0x1E0):
            log += b"pictures"
        if CLEAR in calls and bytes(uc.mem_read(G + 0x74784, 0x780)) != b"\xff" * 0x1E0 + bytes(0x3C0) + b"\xff" * 0x1E0:
            log += b"picture table"
        if FREEW in calls and (e.r64(G + 0x7BF88) or e.r64(G + 0x7BF90)):
            log += b"widgets"
        if DLGFREE in calls and e.r64(G + 0x4DEE8):
            log += b"dialog widget"
        if TITLE in calls and e.r64(G + 0x4DFC0) != TITLE_TEXT:
            log += b"title"
        self.calls = calls
        return struct.pack("<ii", v, len(log)) + log + self.read(SCENE)


class Gen:
    def __init__(self, o, seed):
        self.o, self.r = o, random.Random(seed)
        e = o.e
        self.jobs, self.passive = e.r32(G + 0x4DDC8), e.r32(G + 0x34408)
        tab = e.r64(G + 0x34410)
        size = {i: e.r8(tab + 0x30 * i + 0x10) for i in range(1, min(self.passive, 256))}
        jt = e.r64(G + 0x4DDD0)
        assert max(e.r8(jt + 0x98 * j + 0x24) for j in range(self.jobs)) + 2 < 17
        self.wide = [i for i, n in size.items() if n >= 2]
        self.none = [i for i, n in size.items() if n == 0]
        self.size = size
        self.off = {}
        p = 0
        for k, (a, n) in enumerate(GAME):
            self.off[a] = p
            p += n

    def member(self, b, pos, slots=None):
        r = self.r
        n = r.choice((0, 1, 3, 6, 12, 0x2E))
        b[pos + 0x1761] = n
        b[pos + 0x1762:pos + 0x1762 + n] = bytes(r.choice((r.randrange(1, 256),) * 60 + (0,)) for _ in range(n))
        for i in range(0x1791, 0x17AB):
            b[pos + i] = r.getrandbits(8)
        b[pos + 0x1791] = r.randrange(self.jobs)
        for i in range(5):
            struct.pack_into(">H", b, pos + 0x17A0 + 2 * i, r.randrange(0x280) if r.random() < 0.7 else 0)
        pool = r.choice((list(self.size), self.wide, self.wide + self.none))
        for i in range(6):
            b[pos + 0x17AB + i] = r.choice(pool) if r.random() < 0.6 else 0
        if slots:
            b[pos + 0x17AB:pos + 0x17B1] = bytes(slots)
        for i in range(0x17B1, 0x17E1):
            b[pos + i] = r.getrandbits(8) & r.getrandbits(8)
        b[pos + 0x17E1] = r.randrange(1, 100)
        for i in range(0x17E2, 0x180A):
            b[pos + i] = r.randrange(0, 21)
        for i in range(0x180A, 0x1832):
            b[pos + i] = r.getrandbits(8)

    def image(self, size=SLOT, status=3, good=True, scen=None, slots=None, opt=None):
        """A slot image: random bytes with the indices the original does not check kept in range."""
        r = self.r
        b = bytearray(r.randbytes(size))
        b[0] = status
        b[0x13] = r.randrange(16) if scen is None else scen
        b[0x14] = r.randrange(16)
        b[0x20] = r.randrange(3)
        b[0x16A1] = r.randrange(3)
        for i in range(24):
            b[0x16A2 + i] = r.choice((0xFF, r.randrange(24)))
        for i in range(24):
            self.member(b, i * 0xD1, slots)
        b[0x3ADA] = r.choice((0, 1, 1)) if opt is None else opt
        if size > SLOT:  # the charas' command lists
            p = SLOT
            kind = [1, 0, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0]
            rec = self.rec
            at = sum((1, 2, 4)[k] for k in kind)
            for i in range(64):
                b[p + i * rec + at] = r.randrange(64)
        b[0x3B5B] = (sum(b[:0x3B5B]) + (0 if good else r.randrange(1, 256))) & 0xFF
        return bytes(b)

    rec = None

    def game(self):
        """The booted game with random words; the members keep the fields the status code looks up in range."""
        r, o = self.r, self.off
        b = bytearray(self.o.boot)

        def w(a, v):
            struct.pack_into("<i", b, o[a], s32(v))
        for a in (0x1A138, 0x1A13C, 0x1A140, 0x1A144, 0x1A148, 0x1A170, 0x1A174, 0x1A178, F + 4, F + 0x5B4, F + 0xAD0,
                  F + 0xAE8, F + 0xDC10, F + 0xDC58, F + 0x9D78):
            w(a, r.choice((0, 1, r.randrange(-300, 300), r.getrandbits(32))))
        struct.pack_into("<q", b, o[0x1A130], r.choice((0, 999, 1000, r.getrandbits(32), -r.getrandbits(33), r.getrandbits(50))))
        for i in range(5):
            struct.pack_into("<i", b, o[0x1A14C] + 4 * i, r.randrange(-2, 300))
        for a, n in ((0x21734, 0x1E00), (0x23534, 0x1E00), (0x21488, 12), (F + 0xE464, 0xF2CC - 0xE464)):
            b[o[a]:o[a] + n] = r.randbytes(n)
        for a, n in ((0x2172C, 3), (0x25348, 16), (F, 1), (F + 0xC68, 0x3200), (F + 0x7A68, 0x2000), (0x21494, 0x60),
                     (0x214F4, 0x30), (0x21524, 3)):
            b[o[a]:o[a] + n] = r.randbytes(n)
        for i in range(64):
            struct.pack_into("<i", b, o[F + 0xC68] + 0xC8 * i + 0x50, r.randrange(64))
        for i in range(5):
            struct.pack_into("<i", b, o[0x4DEB4] + 4 * i, r.randrange(256))
        scen = r.randrange(16)
        w(0x19FE0, scen), w(0x19FE4, r.randrange(16)), w(0x19FE8, r.choice((scen, r.randrange(16))))
        v = o[F + 0xE464]
        struct.pack_into("<i", b, v, r.choice((scen, r.randrange(16))))  # the scenario to load
        struct.pack_into("<2i", b, v + 0xC, r.randrange(6), r.randrange(6))  # the groups
        w(0x21730, r.randrange(3)), w(0x21424, r.randrange(3))
        for i in range(24):
            struct.pack_into("<i", b, o[0x21428] + 4 * i, r.randrange(-1, 24))
        for i in range(24):
            m = o[0x1A180] + 0x4C4 * i
            for off, n in ((0x38, 8), (0x118, 8), (0x120, 4), (0x5C, 0x20), (0x9C, 0x10), (0xEC, 40), (0x134, 4)):
                b[m + off:m + off + n] = r.randbytes(n)
            name = bytes(r.randrange(1, 256) for _ in range(r.choice((0, 5, 12, 0x2E))))
            b[m:m + 0x30] = name + bytes(0x30 - len(name))
            b[m + 0x34] = r.randrange(self.jobs)
            b[m + 0xC0] = r.randrange(1, 100)
            for k in range(40):
                b[m + 0xC4 + k] = r.randrange(21)
            for k in range(5):
                struct.pack_into("<h", b, m + 0x4E + 2 * k, r.choice((0, r.randrange(0x280))))
            b[m + 0x58] = r.getrandbits(8)
            for k in range(6):
                struct.pack_into("<h", b, m + 0x304 + 2 * k, r.choice((0, -1, -2, r.choice(list(self.size)))))
        return bytes(b)

    def savefile(self, slots=None):
        r = self.r
        b = bytearray(r.randbytes(0x80)) + bytearray(FILE - 0x80)
        b[5] = r.choice((3, 3, 3, 0))
        b[0xD] = r.randrange(15)
        for i in range(16):
            st = r.choice((3, 3, 3, 0, 1))
            if slots and i in slots:
                st = 3
            if st:
                n = SUSPEND if i == 15 else SLOT
                b[0x80 + i * SLOT:0x80 + i * SLOT + n] = self.image(n, st, r.random() < 0.8 or bool(slots and i in slots))
        return bytes(b)

    def slots(self, loaded):
        r = self.r
        s = bytearray(r.randbytes(16 * 0x28)) + bytearray(r.randbytes(16 * 0x20))
        for i in range(16):
            struct.pack_into("<i", s, i * 0x28, 0)
        for i in r.sample(range(16), r.choice((0, 1, 1, 5))):
            struct.pack_into("<i", s, i * 0x28, 1)
        boot = self.o.boot[self.off[0x1A180]:self.off[0x1A180] + 24 * 0x4C4]
        for _ in range(128):
            k = r.randrange(24)
            s += boot[k * 0x4C4:(k + 1) * 0x4C4]
        y = bytearray(r.randbytes(0x40)) if loaded else bytearray(0x40)
        if loaded:
            y[5], y[0xD] = r.choice((3, 3, 0)), r.randrange(16)
        return bytes(s) + bytes(y) + bytes([r.choice((0, 1))])

    def data(self, op, sub):
        """One case of ops 1..21: (op, args, game, flags, ok, loaded, buf, slots); `sub` counts the op's cases."""
        r = self.r
        game = bytearray(self.game())
        a, ok, loaded = [0, 0, 0, 0], 1 if r.random() < 0.85 or sub == 0 else 0, 1
        flags = struct.pack("<32i", *[r.getrandbits(8) & r.choice((0xFF, 0xEF)) for _ in range(32)])
        buf = b""
        if op in (1, 2):
            a[0] = r.choice((0x2C2A, 0, 7))
            buf = r.randbytes(0x3B5C)
            game[self.off[F]] = r.choice((0, 8, 9, 0xFF, 1))
        elif op in (3, 4):
            a[0] = SLOT
            buf = self.image(SUSPEND)
        elif op in (5, 6):
            a[0], a[1] = 0xD1 * r.randrange(24), r.randrange(24) if sub % 3 else r.randrange(8)
            set_ = [None, [self.wide[0]] * 6, [0, 0, self.wide[0], 0, self.wide[-1], 0]][sub % 3]
            buf = bytearray(self.image())
            self.member(buf, a[0], set_)
            # ability a[2] takes a[3] slots for this case and the later ones: 0 (no shipped ability) / its own number again
            a[2] = next(i for i, n in self.size.items() if n == 1)
            a[3] = 0 if sub % 4 == 2 else 1
            if sub % 4 == 2 and op == 6:
                buf[a[0] + 0x17AB + r.randrange(5)] = a[2]
            elif op == 6 and not sub % 4:
                buf[a[0] + 0x17AB] = a[2]
        elif op == 7:
            buf = bytes(SLOT)
        elif op == 8:
            a[0] = sub & 1
            buf = self.image(status=3 if sub % 6 else r.choice((0, 1)), good=sub % 5 != 1)
        elif op == 9:
            a[0], a[1] = r.randrange(16), 1 if sub % 9 == 4 else 0
            buf = self.image(status=(3, 3, 0, 1, 3)[sub % 5])
            mode = sub % 4
            if mode == 1:  # no scenario word has the bit
                flags = bytes(128)
            if mode == 2:
                struct.pack_into("<i", game, self.off[0x19FDC], r.choice((0, 1, 2)))
        else:
            slot = [15, r.randrange(15), r.randrange(15)][sub % 3]
            a[0] = slot
            want = {slot}
            if op == 14:
                a[0], a[1] = r.randrange(16), r.randrange(16)
                if sub % 5 == 4:
                    a[r.randrange(2)] = r.choice((16, -1, 40))
            if op == 18 and sub % 5 == 4:
                a[0] = r.choice((16, -1))
            if op in (15, 17) and sub % 4 == 3:
                want = set()
            if op == 17:
                want = {15} if sub % 4 != 3 else set()
            if op in (11, 19):
                loaded = sub & 1
            buf = self.savefile(want)
            if op in (15, 17) and sub % 4 == 3:
                buf = bytearray(buf)
                buf[0x80 + (slot if op == 15 else 15) * SLOT] = r.choice((0, 2))
            if op == 20:
                loaded = 0 if sub % 6 == 5 else 1
            if op == 21:
                a = [r.choice((0x40, 0x7F, 5, 0xD, r.randrange(0x40))), r.getrandbits(8), r.randrange(0x40), 0]
        s = self.slots(loaded) if op >= 9 else b""
        if op == 15 and sub % 3 == 1:  # the slot is the remembered one already
            s = s[:-0x41 + 0xD] + bytes([a[0]]) + s[-0x41 + 0xE:]
        if op == 13 and sub % 3 == 1:
            s = s[:-0x41 + 0xD] + bytes([a[0]]) + s[-0x41 + 0xE:]
        if op == 12 and sub < 18:  # each slot alone, none
            s = bytearray(s)
            for i in range(16):
                struct.pack_into("<i", s, i * 0x28, 1 if i == sub else 0)
            s = bytes(s)
        if op == 20 and sub % 6 == 5:
            s = s[:-1] + b"\1"
        return op, a, bytes(game), flags, ok, loaded, bytes(buf), s

    STATES = (0, 1, 1, 1, 2, 3, 4, 5, 0xA, 0xA, 0xA, 0x14, 0x15, 0x1E, 0x32, 0x34, 0x34, 6, 0x64, 0x21)
    KEYS = (0, 0, 0x100020, 0x20, 0x400000, 0x100000)

    def scene(self, op, sub, kw=None):
        r = self.r
        kw = kw or {}
        st = {a: 0 for a, _ in SCENE}
        state = r.choice(self.STATES)
        slot = r.randrange(15)
        st.update({
            0x4E0C8: r.choice((0, 1)), 0x4E0CC: r.randrange(5), 0x4E0D0: r.choice((0, 1, 2, 3, 4, 5, 5, 6)), 0x4E0D4: r.choice((0, 1, 2)),
            0x4E0DC: 7, 0x4E0E0: r.choice((0, 1, 1, 1, 2)), 0x4E0E4: r.choice((0, 5, 6, 7, 8)), 0x4E0EC: state,
            0x4E0E8: state if r.random() < 0.6 else r.choice(self.STATES), 0x4E0F0: slot, 0x4E0F4: r.choice((slot, r.randrange(15))),
            0x4E0F8: r.choice((0, 1)), 0x4E0FC: r.choice((0, 1)), 0x4E100: r.choice((0, 1)), 0x4DEF0: r.choice((0, 1)),
            0x4DEF1: r.choice((0, 1)), 0x4DEF4: r.choice((0, 1)), 0x4DEF8: 3, 0x4DF10: r.choice((0x64, 0x64, 0x65, 0x67, 0, 0x66)),
            0x4DF14: r.choice((0, 1)), 0xA4: 9, 0xA8: 9, 0x17604: 0, 0x17618: 0, 0x175F8: r.randrange(20), 0x19FE0: r.randrange(16),
            0x34460: r.choice((0, 0, 1)), 0x35004: r.choice((0, 0x4E1F, 0x4E20 + r.randrange(15))),
            0x35008: r.choice((0, 0, 0x142, 0x143, 0x186, 0x191, 0x4E20 + slot, 0x4E20 + r.randrange(15), 0x4E2F, 0x4E1F)),
            0x35014: r.choice((0, 29, 30, 60)), 0x35018: r.choice((0, 0x4E1F, 0x4E20 + slot, 0x4E20 + r.randrange(15))),
            0x3502C: r.choice((0, 0, 1)), 0x35044: r.randrange(500), 0x35048: 3, 0x35064: r.randrange(500)})
        key = [r.getrandbits(8), r.choice(self.KEYS), r.choice((0, 0, 4, 0x20000, 0x100, 0x80000)), 5]
        if "key" in kw:
            key[1], key[2] = kw["key"]
        st.update({k: v for k, v in kw.items() if k in st})
        b = b""
        for a, n in SCENE:
            if a == 0x17544:
                b += struct.pack("<4i", *key)
            elif n in (8, 16):
                b += r.randbytes(n)
            elif n == 1:
                b += bytes([st[a]])
            else:
                b += struct.pack("<i", s32(st[a]))
        a = [r.choice((0, 1, 2, 3, 4, 5)), r.randrange(3), r.choice((0, 1)), r.choice((0, 1, 1))]
        if "a" in kw:
            a[0] = kw["a"]
        if "a1" in kw:
            a[1] = kw["a1"]
        used = [r.choice((0, 1)) for _ in range(16)]
        panel = r.choice((0, 1))
        if "tick" in kw:
            b = bytearray(b)
            struct.pack_into("<i", b, sum(n for o, n in SCENE[:[o for o, _ in SCENE].index(0x4DEF8)]), kw["tick"])
            b, panel = bytes(b), kw["w"]
        if "used" in kw:
            used = [kw["used"]] * 16
        rect = struct.pack(">hhh", r.choice((0x11C, 0x11D, 0x200, -5, 0)), r.randrange(-50, 300), r.randrange(-50, 300))
        return op, a, b, used, kw.get("ok", r.choice((0, 1, 1))), panel, r.randrange(16), rect

    def directed(self):
        """The scene's rare paths, each with its own case."""
        base = {0x4E0E0: 1, 0x4E0E4: 0, 0x35008: 0, 0x35014: 0, 0x35004: 0, "key": (0, 0)}

        def st(n, **kw):
            d = dict(base)
            d.update({0x4E0E8: n, 0x4E0EC: n})
            for k, v in kw.items():
                d[{"mode": 0x4E0D0, "hit": 0x35008, "slot": 0x4E0F0, "drag": 0x4E0F4, "no": 0x4E0F8, "res": 0x4DF10,
                   "menu": 0x34460, "over": 0x35018, "touch": 0x3502C, "long": 0x35014, "down": 0x35004, "arg": 0x4E0D4,
                   "fade": 0x4E0E0, "tick": 0x4E0E4}.get(k, k)] = v
            return d
        C, X = (0x20, 0), (0x400000, 0)
        out = []
        for mode in (0, 1, 2, 5):
            for used in (0, 1):
                for ok in (0, 1):
                    out.append(st(1, mode=mode, used=used, ok=ok, key=C))
                    out.append(st(1, mode=mode, used=used, ok=ok, slot=3, hit=0x4E23))
        for used in (0, 1):
            out.append(st(1, used=used, hit=0x191))
            out.append(st(1, used=used, long=30, down=0x4E22))
        out += [st(1, long=30, down=0x4E1F), st(1, long=29, down=0x4E22), st(1, slot=2, hit=0x4E2E), st(1, slot=2, hit=0x4E2F)]
        for mode in (0, 5):
            out += [st(1, mode=mode, key=X), st(1, mode=mode, hit=0x186), st(1, mode=mode, hit=0x186, menu=1)]
        for k in (4, 0x100, 0x20000, 0x80000):
            for slot in (0, 7, 14):
                out.append(st(1, slot=slot, key=(0, k)))
            for no in (0, 1, -1, -2):
                out.append(st(0xA, no=no, key=(0, k)))
        for mode in range(7):
            for ok in (0, 1):
                out += [st(0xA, mode=mode, ok=ok, no=0, key=C), st(0xA, mode=mode, ok=ok, hit=0x142),
                        st(0xA, mode=mode, no=1, key=C), st(0xA, mode=mode, hit=0x143), st(0xA, mode=mode, hit=0x186),
                        st(0xA, mode=mode, key=X), st(0xA, mode=mode, no=2, key=C)]
            out += [st(0, mode=mode), st(0x1E, mode=mode), st(0x1E, mode=mode)]
            for arg in (0, 1):
                for menu in (0, 1):
                    out += [st(0x34, mode=mode, arg=arg, res=0x64, menu=menu), st(0x34, mode=mode, arg=arg, res=0x65, menu=menu)]
        out += [st(2, key=C), st(2, hit=0x142), st(2, key=X), st(2, hit=0x186), st(2, hit=0x143), st(2)]
        out += [st(n, res=v) for n in (3, 0x32) for v in (0x64, 0x65, 0x67, 0x66)]
        out += [st(4), st(0x14, menu=0), st(0x14, menu=1), st(0x15, menu=0), st(0x15, menu=1), st(0x35), st(0x64), st(-1)]
        out += [st(5, over=0x4E23, drag=3, touch=0), st(5, over=0x4E23, drag=4, touch=0), st(5, over=0x4E1F, drag=4, touch=0),
                st(5, over=0x4E23, drag=4, touch=1)]
        for f in (0, 1, 2):
            out += [st(1, fade=f, tick=t) for t in (5, 6, 7)]
        for n in range(-1, 0x36):
            d = st(0)
            d[0x4E0E8], d[0x4E0EC] = n, 0x7F
            d[0x4E0E0], d[0x4E0E4] = 2, 0
            out.append(d)
        return [self.scene(30, 0, d) for d in out]


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    canary = "--canary" in sys.argv
    so, obb_path, cases_bin = args[:3]
    n = int(args[3]) if len(args) > 3 else 2000
    o = Original(so, obb_path)
    kinds = struct.unpack("<100i", o.e.uc.mem_read(o.e.r64(0x45CAE0), 400))[::2]
    Gen.rec = sum((1, 2, 4)[k] for k in kinds)
    g = Gen(o, int(args[4]) if len(args) > 4 else 108)
    data_ops = [k for k in OPS if k < 30]
    per_op = max(6, n // (2 * len(data_ops)))
    plan = [("d", op, k) for op in data_ops for k in range(max(per_op, 18) if op in (9, 12) else per_op)]
    plan += [("x", c, 0) for c in (g.directed())]
    plan += [("s", op, k) for op in (31, 32) for k in range(12)] + [("s", op, k) for op in (33, 34, 35, 36, 37) for k in range(6)]
    plan += [("s", 38, k) for k in range(16)] + [("s", 39, k) for k in range(240)] + [("s", 40, k) for k in range(6)]
    plan += [("s", 30, k) for k in range(n)]
    if canary:
        plan = [p for p in plan if p[0] != "d" or p[1] in (6, 8)]
    with tempfile.TemporaryDirectory() as td:
        boot = os.path.join(td, "boot.dat")
        with open(boot, "wb") as f:
            f.write(obbmod.Obb(obb_path).read("boot_data.dat"))
        per, bad, total, seen = {}, 0, 0, {}
        for at in range(0, len(plan), 250):
            reqs, want = [], []
            for kind, op, k in plan[at:at + 250]:
                if kind == "d":
                    op, a, game, flags, ok, loaded, buf, slots = g.data(op, k)
                    q = struct.pack("<5i", op, *a) + game + flags + struct.pack("<3i", ok, loaded, len(buf)) + buf + slots
                    w = o.run(op, a, game, flags, ok, loaded, buf, slots)
                else:
                    c = op if kind == "x" else g.scene(op, k, {"a": k % 6} if op in (31, 32) else {"a": k >> 3, "a1": k & 7} if op == 38 else {"tick": (0, 1, 1, 1, 2, 3)[k % 6], "w": k // 6 % 4} if op == 39 else None)
                    op, a, st, used, ok, panel, last, rect = c
                    if not a[3]:
                        panel = -1
                    w = o.scene(*c)
                    for fn in o.calls:
                        seen[fn] = seen.get(fn, 0) + 1
                    q = struct.pack("<5i", op, *a) + st + struct.pack("<16i3i", *used, ok, panel, last) + rect
                reqs.append(struct.pack("<i", len(q)) + q)
                want.append((op, w))
            fin, fout = os.path.join(td, "i"), os.path.join(td, "o")
            with open(fin, "wb") as f:
                f.write(b"".join(reqs))
            rc = subprocess.run([cases_bin] + (["--canary"] if canary else []) + [boot, fin, fout], capture_output=True, text=True)
            if rc.returncode:
                print("emu_save: save_cases failed (%d) %s" % (rc.returncode, rc.stderr[-300:]))
                return 1
            port = open(fout, "rb").read()
            p = 0
            for k, (op, w) in enumerate(want):
                size = struct.unpack_from("<i", port, p)[0]
                mine = port[p + 4:p + 4 + size]
                p += 4 + size
                t = per.setdefault(op, [0, 0])
                t[0] += 1
                total += 1
                if mine != w:
                    t[1] += 1
                    bad += 1
                    if bad <= int(os.environ.get("EMU_SHOW", 8)):
                        explain(op, at + k, mine, w)
    miss = 0
    skip = dead()
    for name, (lo, hi) in RANGES.items():
        lost = [a for a in range(lo, hi, 4) if a not in o.cov and a not in skip]
        miss += 1 if lost else 0
        if lost and not canary:
            print("emu_save: coverage %s missed %s" % (name, " ".join("%x" % a for a in lost[:400])))
    for op in sorted(per):
        print("emu_save: %-2d %-30s %5d cases, %d mismatches" % (op, OPS[op].split("Class")[1][2:], per[op][0], per[op][1]))
    if o.low:
        print("emu_save: reads below 0x1000: %s" % [(hex(a), hex(b)) for a, b in o.low[:4]])
        bad += 1
    print("emu_save: scene calls seen: %d of 30 kinds" % len(seen))
    total_i = sum((b - a) // 4 for a, b in RANGES.values())
    print("emu_save: %d instructions in the ranges, %d of them never run (DEAD)" % (total_i, len(skip)))
    print("emu_save: %d cases, %d mismatches, %d ranges not full" % (total, bad, miss))
    if canary:
        print("emu_save: canary %s" % ("caught" if bad else "NOT caught"))
        return 0 if bad else 1
    return 1 if bad or miss else 0


def explain(op, k, mine, w):
    (r0, l0), (r1, l1) = struct.unpack_from("<ii", mine), struct.unpack_from("<ii", w)
    print("emu_save: MISMATCH #%d op %d %s: result port %d original %d" % (k, op, OPS[op].split("Class")[1], r0, r1))
    a, b = mine[8:8 + l0], w[8:8 + l1]
    if a != b:
        i = next((i for i in range(min(l0, l1)) if a[i] != b[i]), min(l0, l1))
        print("   log %d / %d bytes, first difference at %d" % (l0, l1, i))
        if op >= 30:
            show = lambda d: struct.unpack("<%di" % (len(d) // 4), d[:len(d) // 4 * 4])[:60]  # noqa: E731
            print("   port", show(a), "\n   orig", show(b))
    a, b, p = mine[8 + l0:], w[8 + l1:], 0
    if len(a) != len(b):
        print("   image sizes %d / %d" % (len(a), len(b)))
    for o, n in (SCENE if op >= 30 else GAME + [("buffer", len(b))]):
        x, y = a[p:p + n], b[p:p + n]
        if x != y:
            i = next(i for i in range(min(len(x), len(y))) if x[i] != y[i])
            print("   %s +0x%x: port %s original %s" % (hex(o) if isinstance(o, int) else o, i, x[i:i + 8].hex(), y[i:i + 8].hex()))
            break
        p += n


if __name__ == "__main__":
    sys.exit(main())
