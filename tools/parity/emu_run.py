#!/usr/bin/env python3
"""emu_run.py -- Milestone 114: game/game_run.cpp (GameClass::run with the keys' repeat and the clocks, init, LoadBootData,
SettingMessageData, the members' looks, FieldClass::GetCharaData, small state functions) and ability::LoadMonsterData against
libjniproxy.so under unicorn.

Each case is random or directed words and the answers of everything outside. Compared: the result, every outside call with its
arguments in order, and every word. Every instruction of RANGES must run (DEAD: proven). Reads below 0x1000 fail.
Canary: run_cases --canary (the play time also counts on the title) must mismatch.

usage: emu_run.py <libjniproxy.so> <run_cases> [cases] [seed] [--canary]
"""
import os
import random
import struct
import subprocess
import sys
import tempfile

from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ
from unicorn.arm64_const import UC_ARM64_REG_D0, UC_ARM64_REG_SP, UC_ARM64_REG_X1

import emu_core

G = emu_core.GAME
F = G + 0x350D0
MEM = 0x62000000
APP, FONT, TEXM, MEMB, JOBS, ANMC, CHRF, BOOT, TXT, SYSB, VT = (MEM + x for x in (0, 0x100, 0x200, 0x1000, 0x2000, 0x3000, 0x3800, 0x10000, 0x40000, 0x300, 0x6000))
REC = MEM + 0x100000
GC, SND, PS = "_ZN9GameClass", "_ZN14SoundCtrlClass", "_ZN13PurchaseScene"
RANGES = {
    "run": (0x3D7830, 0x3D7CFC), "init": (0x3D6818, 0x3D6B3C), "LoadBootData": (0x3DD110, 0x3DD59C), "SettingMessageData": (0x3DD5BC, 0x3DD7D0),
    "LoadMonsterData": (0x3DF604, 0x3DF9D4), "ReadPlayerJobModel": (0x3F3724, 0x3F3918), "LoadCharaImage": (0x3F3544, 0x3F3648),
    "CalcPlayerJobModelPattern": (0x3F013C, 0x3F0218), "GetCharaData": (0x3CC784, 0x3CCB04), "LearnJob": (0x3E0F14, 0x3E0F48),
    "ForgetJob": (0x3EA880, 0x3EA8B8), "ForgetMagicGlobal": (0x3EA974, 0x3EA9C4), "ModeCheck": (0x3E1B68, 0x3E1B80), "LoadShadow": (0x3B4124, 0x3B4234), "CheckMemory": (0x3E3AF8, 0x3E3B14),
}
DEAD = {0x3DD598, 0x3F3644}  # __stack_chk_fail
DEAD |= {0x3D7A4C}  # run: 30 >= 30 (with +0x17588 set what is due is the constant 30)
# LoadMonsterData: its cursor is the file it has just read the count from, never NULL.
DEAD |= set(range(0x3DF84C, 0x3DF864, 4)) | set(range(0x3DF8A8, 0x3DF8B0, 4)) | set(range(0x3DF8F4, 0x3DF8FC, 4)) | set(range(0x3DF998, 0x3DF9A4, 4))
RF = {n: i + 1 for i, n in enumerate("TouchClear Recreate TextureCount HasFont TextureOn FontResume InitFont PurchaseResume SoundResume BattleResume Initialize "
                                     "RecreateCheck FontTexture CheckFont TouchUpdate MainFunc PaletteSync ChangeMainFunc FontSync SoundSync SaveSystem".split())}
BF = {n: i + 1 for i, n in enumerate("MemoryRelease MemoryList Sound Load Levels Table Section Purchase PurchaseSet Story InitGame Start Field FieldDispose Pack".split())}
FILES = ["boot_data.dat", "layout.dat", "field_constant.dat", "field_anm.dat", "feanm.dat", "feefc.dat", "btlanm_sp.dat", "btlefc_sp.dat"]
# The words of run: (address, size) in the order of run_cases.cpp.
RUN = [(G + 0x15, 1), (G + 0x175F0, 1), (G + 0x175F8, 4), (G + 0x17540, 4), (G + 0x17544, 4), (G + 0x17548, 4), (G + 0x17570, "p"), (G + 0x17578, 4), (G + 0x17580, 1),
       (G + 0x169C8, 1), (APP + 0x24, 4), (APP + 0x28, 4), (APP + 0x2C, 4), (APP + 0x30, 4), (G + 0x1C, 4), (G + 0x20, 4), (G + 0x24, 4), (G + 0x1754C, 4),
       (G + 0x17550, 4), (G + 0x17554, 4), (G + 0x1755C, 4), (G + 0x17560, 4), (G + 0x17564, 4), (G + 0x175BC, 4), (G + 0x17588, 1), (G + 0x175F4, 4)]


def s32(v):
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v >> 31 else v


def two(v):
    return [s32(v), s32(v >> 32)]


class Original:
    def __init__(self, so):
        self.e = e = emu_core.Emu(so)
        e.uc.mem_map(MEM, 0x400000)
        self.seen, self.low, self.log, self.k, self.mode = set(), [], [], None, ""
        for a, b in RANGES.values():
            e.uc.hook_add(UC_HOOK_CODE, lambda uc, at, n, _: self.seen.add(at), begin=a, end=b - 1)
        e.uc.hook_add(UC_HOOK_MEM_READ, lambda uc, t, a, n, v, _: self.low.append(a), begin=0, end=0xFFF)
        S = e.syms
        arg = lambda i: s32(e.arg(i))  # noqa: E731

        def on(name, fn):
            e.hook(S[name], lambda em: fn())

        def say(*w, ret=0):
            self.log += list(w)
            return ret
        # run
        on("_Z12GetTouchInfov", lambda: TEXM)
        on("_ZN13MtxTouchPanel5ClearEv", lambda: say(RF["TouchClear"]))
        on("_ZN17MtxTextureManager8ReCreateEi", lambda: say(RF["Recreate"], arg(1), ret=self.a[0]))
        on("_ZN7MtxFont6ResumeEv", lambda: say(RF["FontResume"]))
        on("_ZN3App8initFontER13MtxGraphics3D", lambda: say(RF["InitFont"]))
        on(PS + "6ResumeEv", lambda: say(RF["PurchaseResume"]))
        on(SND + "6ResumeEv", lambda: say(RF["SoundResume"]))
        on("_ZN11BattleClass6ResumeEv", lambda: say(RF["BattleResume"]))
        on(GC + "10InitializeER13MtxGraphics3D", lambda: say(RF["Initialize"], ret=self.a[4]))
        on("_ZN17MtxTextureManager13ReCreateCheckEv", lambda: say(RF["RecreateCheck"]))
        on("_ZN3App9checkFontER13MtxGraphics3D", lambda: say(RF["CheckFont"]))
        on("_ZN13MtxTouchPanel6UpdateEv", lambda: say(RF["TouchUpdate"]))
        on(GC + "8MainFuncEv", self.main_func)
        on("_ZN16PaletteCtrlClass11PaletteSyncEv", lambda: say(RF["PaletteSync"]))
        on(GC + "14ChangeMainFuncEv", lambda: say(RF["ChangeMainFunc"]))
        on("_Z20GetCurrentTimeMillisv", self.now)
        on("_ZN7MtxFont4SyncEb", lambda: say(RF["FontSync"]))
        on(SND + "10SyncUpdateEv", lambda: say(RF["SoundSync"]))
        on(GC + "8saveDataEPKciPvi", lambda: say(RF["SaveSystem"], arg(4), ret=self.a[5]))
        e.hooks["glEnable"] = lambda em: say(RF["TextureOn"])
        e.hooks["glIsTexture"] = lambda em: int(self.a[3] == 1)
        # init
        pools = {SND + "4InitEv": None, "_ZN11BattleClass4initEv": None, "_ZN11SpriteClass4InitEv": None, PS + "10InitializeEv": None,
                 "_ZN14MtxFileManager10InitializeEv": None, "_ZN17MtxTextureManager6CreateEi": 0, "_ZN18MtxObjectAllocaterI10MtxAnmCtrlE6CreateEi": 1,
                 "_ZN18MtxObjectAllocaterI10MtxObjCtrlE6CreateEi": 2, "_ZN18MtxObjectAllocaterI10MtxEfcCtrlE6CreateEi": 3,
                 "_ZN11MtxParticle10InitializeEv": None, "_ZN9MtxSprite10InitializeEv": None, "_ZN10MtxTexture10InitializeEv": None}
        for n, p in pools.items():
            on(n, (lambda p: lambda: 0 if p is None else say(p, arg(1)))(p))
        self.news = []
        e.hook(S["_Znam"], lambda em: self.news.append((em.arg(0), em.alloc(em.arg(0)))) or self.news[-1][1])
        # LoadBootData
        on("_ZN3App17releaseMemoryListEi", lambda: say(BF["MemoryRelease"], arg(1)))
        on("_ZN3App17setMemoryListTypeEi", lambda: say(BF["MemoryList"], arg(1)))
        on("_ZN3App19resetMemoryListTypeEv", lambda: say(BF["MemoryList"], -1))
        on(SND + "17ReadResourceSoundEv", lambda: say(BF["Sound"], ret=self.b(0)))
        on("_ZN14MtxFileManager8LoadFileEPKc", self.load_file)
        on("_Z7_MALLOCi", self.malloc)
        on("_ZN7_JNIEnv20CallStaticVoidMethodEP7_jclassP10_jmethodIDz", lambda: 0)
        for i, n in enumerate(("12LoadItemDataEPc", "13LoadMagicDataEPc", "11LoadJobDataEPc", "18LoadCommandAbilityEPc", "18LoadPassiveAbilityEPc",
                               "14LoadFusionDataEPc", "16LoadScenarioDataEPc", "15LoadMonsterDataEPc")):
            e.hook_opt(S[GC + n], (lambda i: lambda em: say(BF["Table"], i) if self.mode == "boot" else None)(i))
        on(PS + "12LoadItemDataEPci", lambda: say(BF["Purchase"], ret=self.b(11)))
        on(PS + "11SetItemDataEv", lambda: say(BF["PurchaseSet"]))
        on("_ZN9bytearray4freeEv", lambda: 0)
        on(GC + "17LoadStoryGameDataEv", lambda: say(BF["Story"], ret=self.b(12)))
        on(GC + "12InitGameDataEv", lambda: say(BF["InitGame"]))
        on(GC + "13ReadStartDataEv", lambda: say(BF["Start"], ret=self.b(13)))
        on("_ZN10FieldClass14FieldSceneBootEv", lambda: say(BF["Field"], ret=self.b(14)))
        on("_ZN10FieldClass17FieldImageDisposeEv", lambda: say(BF["FieldDispose"]))
        on("_ZN13BufferControl3SetEPKc", lambda: say(BF["Pack"], {"bganm.dat": (0x4DF18, 0), "bsc.dat": (0x4DF38, 1), "form.bin": (0x4DF58, 2)}[e.cstr(e.arg(1))][1]))
        e.hooks["memcpy"] = self.memcpy
        # The Java side.
        e.uc.mem_map(emu_core.JNI, 0x1000)
        e.uc.mem_write(emu_core.JNI, struct.pack("<II", 0xD2800000, 0xD65F03C0))
        for i in range(0x200):
            e.w64(VT + 8 + 8 * i, emu_core.JNI)
        e.w64(VT, VT + 8)
        for got in (0x45C978, 0x45C980):
            e.w64(e.r64(got), VT)
        on(GC + "8LoadHelpEv", lambda: say(99))
        # The looks.
        on("_ZN16PaletteCtrlClass17ResetPaletteEventEi", lambda: say(1, arg(1)))
        on("_ZN16PaletteCtrlClass12DisposeImageEi", lambda: say(2, arg(1)))
        e.hook_opt(S[GC + "14LoadCharaImageEiiib"], lambda em: say(3, *[arg(i) for i in range(1, 5)]) if self.mode == "look" else None)
        on("_ZN17MtxTextureManager3GetEi", lambda: TEXM)
        on("_ZN10MtxAnmCtrl12SetAnimeDataEPci", self.set_anime)
        on("_ZN10MtxAnmCtrl12SetImageListEiP10MtxTexture", lambda: self.animator(1, e.arg(2) - 0x7200000000) if self.mode == "shadow" else
           say(6, self.k["slot"]) if arg(1) == 0 and e.arg(2) == TEXM else say(-9))
        on(GC + "11isFileExistEPKc", lambda: self.exists)
        on("_ZN16PaletteCtrlClass23ReadResourceImageForICPEPKci", lambda: setattr(self, "file", (e.cstr(e.arg(1)), arg(2))) or 0)
        e.hook(0x3DCBB4, self.name)
        on("_ZN10FieldClass17LoadResourceImageEii", lambda: say(1, arg(1), arg(2), ret=self.slots.pop(0)))
        on("_Z10GetTexturei", lambda: 0x7200000000 + arg(0))
        on("_ZN10MtxAnmCtrl12SetAnimeDataEP10MtxAnmData", lambda: self.animator(0, e.arg(1)))
        on("_ZN10MtxAnmCtrl10SetAnimeIDEi", lambda: self.animator(2, arg(1)))
        on(GC + "11GetMemberNoEi", lambda: self.member_no)
        on(GC + "8_sprintfEPKcz", lambda: setattr(self, "bad", {"GetCharaData() invalid member. charaID=%d type=%d": 0,
                                                               "GetCharaData() invalid param. charaID=%d type=%d param=%d": 1}[e.cstr(e.arg(1))]) or 0)

    # LoadShadow's animators: SetAnimeData(record), SetImageList(0, texture), SetAnimeID(id) of F+0x9d80 + 0xf0 i (64: F+0xd980).
    def animator(self, what, v):
        i = (self.e.arg(0) - (F + 0x9D80)) // 0xF0 if self.e.arg(0) != F + 0xD980 else 64
        if what == 0:
            rec, rest = divmod(v - 0x7100000000 - 0xA0, 0xF0)
            assert rest == 0
            self.log += [2, i, rec]
        else:
            assert self.log[-1 - what] == i, (what, i)
            self.log.append(v)
        return 0

    def b(self, i):
        return self.bits >> i & 1

    def now(self):
        v = self.clock[self.t % 16]
        self.t += 1
        return v

    def main_func(self):
        e = self.e
        r = lambda a: s32(e.r32(a))  # noqa: E731
        self.log += [RF["MainFunc"], r(G + 0x17544), r(G + 0x17548), r(G + 0x1754C), r(G + 0x17540)]
        e.w32(G + 0x175F8, self.a[8] + self.steps % 3)
        e.w32(G + 0x1C, self.a[7])
        if self.a[6] >> (self.steps & 31) & 1:
            e.uc.mem_write(G + 0x169C8, b"\1")
        self.steps += 1
        return 0

    def name(self, em):
        t = em.format_c(em.cstr(em.arg(2)), [em.arg(3), em.arg(4)])
        em.uc.mem_write(em.arg(0), t.encode() + b"\0")
        return len(t)

    def set_anime(self):
        e = self.e
        block = e.arg(1) - CHRF
        assert block == 0x40, block
        self.log += [4, s32(e.arg(2)) - 1000]
        return 0

    def load_file(self):
        e = self.e
        n = FILES.index(e.cstr(e.arg(1)))
        self.log += [BF["Load"], n]
        e.uc.reg_write(UC_ARM64_REG_X1, 0x500000000 | 0x1234)
        return BOOT if n == 0 or self.b(n) else 0

    # The four copies of boot_data.dat's sections: the size gives the section away.
    def malloc(self):
        n = s32(self.e.arg(0))
        if self.mode != "boot":
            return self.e.alloc(max(n, 1), bytes(max(n, 1)))
        sec = {0x100: 8, 0x110: 10, 0x120: 12, 0x130: 14}[n]
        if sec == 8:
            self.log += [BF["Levels"]]
            return REC
        self.log += [BF["Section"], sec]
        return REC + 0x1000 * sec if self.b(8 + (sec - 10) // 2) else 0

    def memcpy(self, em):
        if em.arg(0):
            em.uc.mem_write(em.arg(0), bytes(em.uc.mem_read(em.arg(1), em.arg(2))))
        return em.arg(0)

    def run(self, op, w, k):
        e = self.e
        self.log, self.low, self.k = [], [], k
        e.heap = emu_core.HEAP
        if op == 0:
            return self.step(w)
        if op == 1:
            self.mode, self.bits = "boot", w[3]
            e.uc.mem_write(BOOT, bytes(0x2000))
            offs = {8: 0x200, 9: 0x300, 10: 0x400, 11: 0x510, 12: 0x600, 13: 0x720, 14: 0x800, 15: 0x930}
            for i, o in offs.items():
                e.w32(BOOT + 4 * i, o)
            for a, v in ((0x19FD8, w[0] & 1), (0x19FE0, w[1]), (0x43534, -5), (0x169D0, -5), (0x169D4, -5), (0x169D8, -5), (0x169DC, -5)):
                e.w32(G + a, v)
            e.uc.mem_write(G + 0x19FD9, bytes(3))
            ok = e.call(GC + "12LoadBootDataEb", G, w[2]) & 1
            self.mode = ""
            return self.log + [ok, e.r8(G + 0x19FD8)] + [s32(e.r32(G + a)) for a in (0x19FE0, 0x43534, 0x169D0, 0x169D4, 0x169D8, 0x169DC)]
        if op == 2:
            return self.names(w)
        if op == 3:
            data = struct.pack("<%di" % len(w), *w)
            e.uc.mem_write(BOOT, data + bytes(64))
            e.call(GC + "15LoadMonsterDataEPc", G, BOOT)
            n = s32(e.r32(G + 0x343B8))
            assert e.r64(G + 0x34448) == 0 and s32(e.r32(G + 0x34450)) == -1
            return [n] + (list(struct.unpack("<%di" % (n * 20), e.uc.mem_read(e.r64(G + 0x34398), n * 80))) if n > 0 else [])
        if op == 4:
            return self.init()
        if op in (5, 6):
            return self.look(op, w)
        if op == 7:
            self.exists, self.file = w[3], None
            e.w32(TEXM + 4, w[4])
            r = e.call(GC + "14LoadCharaImageEiiib", G, 9, w[0], w[1], w[2]) & 1
            assert self.file[1] == 9 and r == (w[4] != 0)
            return [ord(c) for c in self.file[0]]
        if op == 8:
            m = w[0]
            rec = G + 0x1A180 + 0x4C4 * (m if 0 <= m < 24 else 0)
            e.uc.mem_write(rec, struct.pack("<305i", *w[4:4 + 305]))
            self.member_no, self.bad = w[3] & 0xFFFFFFFF, -1
            v = e.call("_ZN10FieldClass12GetCharaDataEiii", F, m, w[1], w[2]) if w[2] or k["full"] else e.call("_ZN10FieldClass12GetCharaDataEii", F, m, w[1])
            return [s32(v), self.bad]
        if op == 10:
            self.mode, self.slots = "shadow", list(w[3:5])
            e.uc.mem_write(MEM + 0x700, struct.pack("<3i", *w[:3]))
            e.w64(G + 0x44C90, MEM + 0x700)
            e.w64(F + 0xB00, 0x7100000000)
            e.call("_ZN10FieldClass10LoadShadowEv", F)
            self.mode = ""
            return self.log
        c, a, b = w[:3]
        base = {0: 0x21524, 1: 0x21524, 2: 0x21494, 3: 0x21524, 4: 0x4DEB4}[c]
        keep = bytes(e.uc.mem_read(G + base, 0x400))
        e.uc.mem_write(G + base, struct.pack("<32i", *w[3:35]))
        if c == 2:
            e.w32(G + 0x21730, b)
        if c == 3:
            e.w32(G + 0x175F8, b)
        v = e.call(GC + ("8LearnJobEi", "9ForgetJobEi", "17ForgetMagicGlobalEi", "9ModeCheckEi", "11CheckMemoryEi")[c], G, a)
        out = [v & 1 if c > 2 else 0] + list(struct.unpack("<32i", e.uc.mem_read(G + base, 128)))
        e.uc.mem_write(G + base, keep)
        return out

    def step(self, w):
        e = self.e
        self.a, self.t, self.steps = w[30:39], 0, 0
        self.clock = [w[39 + 2 * i] & 0xFFFFFFFF | (w[40 + 2 * i] & 0xFFFFFFFF) << 32 for i in range(16)]
        e.w64(G, APP)
        for (at, z), v in zip(RUN, w):
            if z == "p":
                e.w64(at, SYSB if v else 0)
            elif z == 1:
                e.uc.mem_write(at, bytes([v & 0xFF]))
            else:
                e.w32(at, v)
        e.uc.mem_write(G + 0x17538, struct.pack("<2i", *w[26:28]))
        e.uc.mem_write(G + 0x1A130, struct.pack("<2i", *w[28:30]))
        e.w32(G + 0x17400, self.a[1])
        holder = e.r64(0x45CA58)
        holder = e.r64(holder)
        e.w64(holder + 8, FONT if self.a[2] else 0)
        e.w32(FONT + 0x2C, 7 if self.a[3] else 0)
        ok = e.call(GC + "3runEP13MtxGraphics3D", G, MEM + 0x400) & 1
        e.w64(holder + 8, 0)
        out = self.log + [ok]
        for at, z in RUN:
            out.append(int(e.r64(at) != 0) if z == "p" else e.r8(at) if z == 1 else s32(e.r32(at)))
        return out + list(struct.unpack("<2i", e.uc.mem_read(G + 0x17538, 8))) + list(struct.unpack("<2i", e.uc.mem_read(G + 0x1A130, 8)))

    def init(self):
        e = self.e
        e.uc.mem_write(G + 0x17000, b"\x55" * 0x12000)
        e.uc.mem_write(G, b"\x55" * 0x200)
        e.uc.mem_write(G + 0x4DE00, b"\x55" * 0x200)
        self.news = []
        e.call(GC + "4initEv", G)
        out = [v for i in range(24) for v in (100 + i, e.r8(G + 0x1A180 + 0x4C4 * i + 0x30))] + self.log
        # The particles and the sprites: a free list through every node, the last one first.
        for (n, at), size, head, pool, flags in zip(self.news, (0x1D0, 0x60), (0x17498, 0x174C0), (4, 5), ((0x18,), (0x18,))):
            count = s32(e.r32(G + head + 8))
            assert n == count * size and e.r64(G + head + 0x10) == at and e.r64(G + head) == at + (count - 1) * size, (n, count, pool)
            for i in range(count):
                node = at + i * size
                assert e.r8(node) == 0 and e.r16s(node + 0x18) == 0x101 and e.r64(node + 8) == (node - size if i else 0) and e.r64(node + 0x10) == 0, (pool, i)
            out += [pool, count]
        r = lambda a: s32(e.r32(G + a))  # noqa: E731
        # (member 0's own number lies at +0x1a1b0)
        return out + [r(0x17584), r(0x4DEB0), e.r8(G + 0x1A160), e.r8(G + 0x1A1B0)] + [r(0x21428 + 4 * i) for i in range(24)] + \
            [r(0x1C), e.r8(G + 0x17520), e.r8(G + 0xA0), e.r8(G + 0x175F0), r(0x17568), r(0x175F4)]

    def names(self, w):
        e = self.e
        # magic, jobs, commands, passives, monsters, scenarios, purchases: [count word, records, stride, texts, fields]
        t = {0: (None, G + 0x25380, 0x60, 0x34380, 2), 1: (0x343E0, 0x343C0, 0x58, 0x343C8, 2), 2: (0x4DDC8, 0x4DDD0, 0x98, 0x4DDD8, 2),
             3: (0x343E4, 0x343E8, 0x30, 0x343F0, 2), 4: (0x34408, 0x34410, 0x30, 0x34418, 2), 5: (0x343B8, 0x34398, 0x50, 0x343A0, 1)}
        marks = {}
        at = TXT

        def texts(of, n):
            nonlocal at
            base = at
            for i in range(n):
                e.w64(at + 8 * i, 0x7000000000 + of * 0x100000 + i)
            at += 8 * n
            return base
        rec = REC
        recs = {}
        for of, (c, r, stride, tx, f) in t.items():
            n = 0x280 if of == 0 else max(0, w[of - 1])
            if c:
                e.w32(G + c, w[of - 1])
                e.w64(G + r, rec)
                recs[of] = rec
                e.uc.mem_write(rec, bytes(n * stride + 16))
                rec += n * stride + 16
            else:
                recs[of] = r
                e.uc.mem_write(r, bytes(n * stride))
            e.w64(G + tx, texts(of, n * f))
        ns = max(0, w[5])
        e.w32(G + 0x19FDC, w[5])
        e.w64(G + 0x1A008, texts(6, ns * 3))
        for i, o in enumerate((0x1A000, 0x19FF0, 0x19FF8)):
            e.w64(G + o, rec)
            recs[(6, i)] = rec
            rec += 8 * ns + 8
        e.w32(G + 0x4D974, w[6])
        e.w64(G + 0x4D978, rec)
        e.w64(G + 0x1A038, texts(7, 6))
        e.uc.mem_write(rec, bytes(0x30 * 7))
        e.call(GC + "18SettingMessageDataEv", G)
        assert self.log == [99]
        out = []

        def text(of, a):
            v = e.r64(a) - 0x7000000000 - of * 0x100000
            assert 0 <= v < 0x100000, (of, hex(v))
            return v
        for of, (c, r, stride, tx, f) in t.items():
            for i in range(0x280 if of == 0 else max(0, w[of - 1])):
                for k in range(f):
                    out += [of, i, k, text(of, recs[of] + stride * i + 8 * k)]
            assert of == 0 or e.r64(recs[of] + stride * max(0, w[of - 1])) == 0
        for i in range(ns):
            for k in range(3):
                out += [6, i, k, text(6, recs[(6, k)] + 8 * i)]
        out.append(99)
        n = sum(1 for i in range(7) if e.r64(rec + 0x30 * i))
        for i in range(n):
            out += [7, i, 0, text(7, rec + 0x30 * i)]
        return out

    def look(self, op, w):
        e = self.e
        h = 4 if op == 5 else 8
        e.uc.mem_write(MEMB, struct.pack("<305i", *w[h:h + 305]))
        e.uc.mem_write(JOBS, struct.pack("<%di" % (len(w) - h - 305), *w[h + 305:]))
        e.w64(G + 0x4DDD0, JOBS)
        e.uc.mem_write(emu_core.STACK - 0x1000, struct.pack("<q", w[3]))
        out = MEM + 0x500

        def pattern():
            e.call(GC + "25CalcPlayerJobModelPatternER13MEMBER_STATUSRiS2_S2_bbib", G, MEMB, out, out + 4, out + 8, w[0], w[1], w[2])
            return list(struct.unpack("<3i", e.uc.mem_read(out, 12)))
        if op == 5:
            return pattern()
        now = w[5]
        if now == -2:
            p, i, c = pattern()
            now = s32(i | p << 24 | c << 16)
        self.mode, self.k = "look", dict(slot=w[4])
        e.w32(TEXM + 4, w[6] & 1)
        e.w64(G + 0x4DEA0, CHRF)
        n = w[7]
        e.w32(CHRF, 1 if n >= 0 else 0)
        e.w32(CHRF + 4, 0x40)
        e.w32(CHRF + 0x40, max(n, 0))
        for i in range(max(n, 0)):
            e.w32(CHRF + 0x44 + 4 * i, 1000 + i)
        app = e.r64(0x45CA58)
        app = e.r64(app)
        e.w64(app + 0x188, 0x1122334455667788)
        e.w64(ANMC + 0x78, 0)
        v = e.call(GC + "18ReadPlayerJobModelER13MEMBER_STATUSR10MtxAnmCtrliibbib", G, MEMB, ANMC, w[4], now, w[0], w[1], w[2])
        self.mode = ""
        size = e.r64(ANMC + 0x78)
        e.w64(app + 0x188, 0)
        log = self.log
        if size:  # (a store, not a call: between the animation and the image)
            assert size == 0x1122334455667788
            at = len(log) - 2
            assert log[at] == 6, log
            log = log[:at] + [5] + log[at:]
        return log + [s32(v)]


def gen_run(r):
    big = lambda: s32(r.getrandbits(32))  # noqa: E731
    key = r.choice((0, 0, 0x20, 0x100, 4, big()))
    mode = r.choice((0, 1, 2, 3, 3, 3, 4, 4, 5, 6, 7, 9, -1))
    held = r.choice((0, key, key, 0x20))
    now = r.choice((r.randrange(1 << 42), 1765700000000, 999, 100000))
    last = now - r.choice((0, 1, 33, 34, 999, 1000, 1001, -5, 33, r.randrange(2000)))
    play = r.choice((0, 12345, 3599940000, 3599940998, 3599940999, 3599940966, 3599940000 - 34, r.randrange(1 << 40)))
    w = [int(r.random() < 0.85), int(r.random() < 0.2), mode, r.choice((0, 5, 0x7FFFFFFD, 0x7FFFFFFE, r.getrandbits(31))), big(), big(), r.randrange(2), r.randrange(100), r.randrange(2),
         r.randrange(2), r.choice((0, held)), r.choice((0, 0, 0, 0x20)), r.choice((0, 0, held)), r.choice((0, 0, 0, key)),
         r.choice((1, 1, 1, 2, 3, 0, -1)), r.choice((30, 30, 10)), r.choice((30, 30, 30, 0, 29, 60, 95, 31, -40)), big(), r.choice((key, held, 0)),
         r.choice((1, 2, 3, 4, 0, -2147483648, 1)), r.randrange(100), r.choice((now // 1000, 0)) & 0x7FFFFFFF, r.randrange(100), r.randrange(100), int(r.random() < 0.15), r.randrange(4)]
    w += two(last & (1 << 64) - 1) + two(play)
    n = r.randrange(4)
    w += [n, r.choice((n, n, 3)), r.randrange(2), r.randrange(3), r.choice((1, 1, 1, 0)), r.randrange(2), r.choice((0, 0, r.getrandbits(8))), r.choice((1, 2, 1)), r.choice((0, 1, 3, 4, 5))]
    for _ in range(16):
        w += two(now)
        now += r.choice((0, 1, 33, 34, 33, 34, 600, 1200))
    return w


def record(r, n):
    return [s32(r.getrandbits(32) & r.choice((0xFFFFFFFF, 0xFFFFFFFF, 0, 0x01010101))) for _ in range(n)]


def gen_look(r, op):
    m = bytearray(struct.pack("<305i", *record(r, 305)))
    m[0x34], m[0x31], m[0xB0] = r.randrange(20), r.randrange(3), r.choice((0, 0, 0, 1, 7))
    for o in (0xB5, 0xBA):
        m[o] = r.choice((r.randrange(16), m[o]))
    jobs = bytearray(r.randbytes(20 * 0x98))
    for j in range(20):
        for k in range(3):
            jobs[j * 0x98 + k + 0x11] = r.choice((0, 5, 200))
    w = [r.randrange(2), int(r.random() < 0.8), r.choice((0, 0, 0x80, 0x80, 0x20, 0x10, 0x30, r.getrandbits(8))), int(r.random() < 0.3)]
    if op == 6:
        w += [r.randrange(0x200), r.choice((-1, -1, -1, -2)), int(r.random() < 0.8), r.choice((-1, 0, 3, 10, 20, 20, 20))]
    return w + list(struct.unpack("<305i", bytes(m))) + list(struct.unpack("<760i", bytes(jobs)))


def gen(r, op):
    if op == 0:
        return gen_run(r), {}
    if op == 1:
        bits = r.choice((0x7FFF, 0x7FFF ^ 1 << r.randrange(15), 0x7FFF ^ 1 << r.randrange(15), r.getrandbits(15)))
        return [r.randrange(2), r.randrange(16), r.randrange(2), bits], {}
    if op == 2:
        return [r.choice((0, -1, 1, r.randrange(1, 40))) for _ in range(6)] + [r.choice((-3, 0, 1, 4, 6, 9))], {}
    if op == 3:
        n = r.choice((0, 1, 5, r.randrange(30), -2))
        b = bytearray(0x30) + r.randbytes(r.randrange(9))
        struct.pack_into("<i", b, 0x24, len(b))
        b += struct.pack(">h", n)
        for _ in range(max(n, 0)):
            ln = r.choice((0xFF, 0, 4, 11, r.randrange(255)))
            b += bytes([ln]) + (b"" if ln == 0xFF else r.randbytes(ln + 64))
        b += bytes(-len(b) % 4)
        return list(struct.unpack("<%di" % (len(b) // 4), bytes(b))), {}
    if op == 4:
        return [], {}
    if op in (5, 6):
        return gen_look(r, op), {}
    if op == 7:
        return [r.randrange(300), r.randrange(5), r.randrange(2), r.randrange(2), r.randrange(2)], {}
    if op == 8:
        rec = bytearray(struct.pack("<305i", *record(r, 305)))
        rec[0x34] = r.randrange(20)
        return [r.choice((r.randrange(24), r.randrange(24), r.randrange(24), 24, -1)), r.choice((r.randrange(35), r.randrange(35), r.randrange(35), 35, -1)),
                r.choice((0, r.randrange(5))), r.randrange(-1, 8)] + list(struct.unpack("<305i", bytes(rec))), dict(full=r.randrange(2))
    if op == 10:
        return [s32(r.getrandbits(32)) for _ in range(3)] + [r.randrange(16), r.randrange(16)], {}
    c = r.randrange(5)
    a = {0: r.randrange(-2, 24), 1: r.randrange(0, 24), 2: r.randrange(0, 260), 3: r.randrange(8), 4: r.randrange(5)}[c]
    return [c, a, r.randrange(3) if c != 3 else r.randrange(8)] + [r.choice((0, 254, 255, 256, -1, s32(r.getrandbits(32)))) for _ in range(32)], {}


def main(argv):
    canary = "--canary" in argv
    argv = [a for a in argv if a != "--canary"]
    so, exe = argv[1:3]
    n = int(argv[3]) if len(argv) > 3 else 12000
    r = random.Random(int(argv[4]) if len(argv) > 4 else 1)
    ops = [0] * 40 + [1] * 60 + [2] * 6 + [3] * 12 + [4] + [5] * 30 + [6] * 30 + [7] * 10 + [9] * 40 + [10] * 3 + r.choices(range(10), [40, 8, 1, 5, 0, 8, 8, 2, 20, 8], k=max(0, n - 232 - 35))
    cases = [(op, *gen(r, op)) for op in ops]
    for kind in range(35):  # every word of a member
        w, _ = gen(r, 8)
        cases.append((8, [kind % 24, kind, kind % 4, 3] + w[4:], dict(full=kind & 1)))
    orig = Original(so)
    with tempfile.TemporaryDirectory() as tmp:
        fi, fo = os.path.join(tmp, "in"), os.path.join(tmp, "out")
        with open(fi, "wb") as f:
            for op, w, _ in cases:
                f.write(struct.pack("<2i", op, len(w)) + struct.pack("<%di" % len(w), *w))
        subprocess.run([exe, fi, fo] + (["--canary"] if canary else []), check=True)
        out, at = open(fo, "rb").read(), 0
    bad, per = 0, {}
    for op, w, x in cases:
        k = struct.unpack_from("<i", out, at)[0]
        got = list(struct.unpack_from("<%di" % k, out, at + 4))
        at += 4 + 4 * k
        want = orig.run(op, w, x)
        low = [a for a in orig.low if a < 0x1000]
        if low or got != want:
            bad += 1
            per[op] = per.get(op, 0) + 1
            if per[op] <= int(os.environ.get("EMU_SHOW", 2)) and not canary:
                i = next((i for i, (a, b) in enumerate(zip(got, want)) if a != b), -1)
                print("op %d %s: word %d of %d / %d: port %s original %s%s" %
                      (op, w[:8], i, len(got), len(want), got[max(0, i - 3):i + 5], want[max(0, i - 3):i + 5], " LOW READ" if low else ""))
    missing = {k: [a for a in range(*v, 4) if a not in orig.seen and a not in DEAD] for k, v in RANGES.items()}
    notfull = {k: v for k, v in missing.items() if v}
    if not canary:
        for k, v in notfull.items():
            print("not run in %s: %d: %s" % (k, len(v), " ".join("%x" % a for a in v[:16])))
    print("emu_run: %d cases, %d mismatches, %d ranges not full, %d instructions%s" %
          (len(cases), bad, len(notfull), sum((b - a) // 4 for a, b in RANGES.values()) - len(DEAD), " (by op: %s)" % per if per else ""))
    if canary:
        return 0 if bad else 1  # (caught)
    return 1 if bad or notfull else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
