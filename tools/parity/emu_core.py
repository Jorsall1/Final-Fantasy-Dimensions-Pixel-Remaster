"""emu_core.py -- run libjniproxy.so functions under unicorn (ARM64).

Shared by the parity tools: maps the PT_LOAD segments, applies the dynamic
relocations (RELATIVE / GLOB_DAT / JUMP_SLOT / ABS64) so PLT calls land on
the real functions, and serves the libc imports the game code uses (malloc,
memcpy, memset, ...) from Python. A bump heap and a fake GameClass /
BattleClass area are provided.
"""
import os
import sys
import math
import struct

from elftools.elf.elffile import ELFFile
from elftools.elf.relocation import RelocationSection
from unicorn import Uc, UC_ARCH_ARM64, UC_MODE_ARM, UC_HOOK_CODE
from unicorn.arm64_const import (UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2, UC_ARM64_REG_X3,
                                 UC_ARM64_REG_X4, UC_ARM64_REG_X5, UC_ARM64_REG_X6, UC_ARM64_REG_X7,
                                 UC_ARM64_REG_LR, UC_ARM64_REG_SP,
                                 UC_ARM64_REG_PC, UC_ARM64_REG_TPIDR_EL0)

# Audit A1 (Milestone 99): x0..x7, the AAPCS64 integer argument registers (Milestone 93 found that call() loaded only
# x0..x5 and silently dropped a 7th / 8th argument). More than 8 integer arguments go on the stack: call() refuses.
ARGS = (UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2, UC_ARM64_REG_X3, UC_ARM64_REG_X4, UC_ARM64_REG_X5,
        UC_ARM64_REG_X6, UC_ARM64_REG_X7)
# FFD_A1_LOG=<file>: append "<harness> <function> <count>" for every call() with more than 6 arguments (the A1 audit).
_A1_LOG = os.environ.get("FFD_A1_LOG")
_A1_SEEN = set()
GAME = 0x10000000        # GameClass (sizeof > 0x7c000)
GAME_SIZE = 0x100000
STACK = 0x30000000
RET = 0x40000000
IMPORTS = 0x41000000
TLS = 0x42000000
JNI = 0x43000000
HEAP = 0x50000000
HEAP_SIZE = 0x4000000
GAME_PTR_GOT_TARGET = None


class Emu:
    def __init__(self, so_path):
        self.uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
        data = open(so_path, "rb").read()
        elf = ELFFile(open(so_path, "rb"))
        top = 0
        for seg in elf.iter_segments():
            if seg["p_type"] == "PT_LOAD":
                top = max(top, (seg["p_vaddr"] + seg["p_memsz"] + 0xFFF) & ~0xFFF)
        self.uc.mem_map(0, top)
        for seg in elf.iter_segments():
            if seg["p_type"] == "PT_LOAD":
                self.uc.mem_write(seg["p_vaddr"], data[seg["p_offset"]:seg["p_offset"] + seg["p_filesz"]])
        dynsym = elf.get_section_by_name(".dynsym")
        self.syms = {s.name: s["st_value"] for s in dynsym.iter_symbols() if s["st_value"]}
        imports = {}
        for sec in elf.iter_sections():
            if not isinstance(sec, RelocationSection):
                continue
            for r in sec.iter_relocations():
                rtype, off = r["r_info_type"], r["r_offset"]
                add = r["r_addend"] if r.is_RELA() else 0
                if rtype == 1027:
                    self.uc.mem_write(off, struct.pack("<Q", add))
                elif rtype in (1025, 1026, 257):
                    sym = dynsym.get_symbol(r["r_info_sym"])
                    val = (sym["st_value"] + add) if sym["st_value"] else imports.setdefault(
                        sym.name, IMPORTS + 0x10 * len(imports))
                    self.uc.mem_write(off, struct.pack("<Q", val))
        self.imports = {v: k for k, v in imports.items()}
        for base, size in ((GAME, GAME_SIZE), (0x20000000, 0x100000), (STACK - 0x100000, 0x100000), (RET, 0x1000),
                           (IMPORTS, 0x10000), (TLS, 0x1000), (HEAP, HEAP_SIZE)):
            self.uc.mem_map(base, size)
        self.uc.reg_write(UC_ARM64_REG_TPIDR_EL0, TLS)
        self.uc.mem_write(IMPORTS, b"\xc0\x03\x5f\xd6" * (0x10000 // 4))
        self.heap = HEAP
        self.hooks = {}
        self.uc.hook_add(UC_HOOK_CODE, self._hook_import, begin=IMPORTS, end=IMPORTS + 0xFFFF)
        # The global GameClass** used everywhere (GOT 0x45ca58 -> a .bss
        # pointer): point it at the fake GameClass.
        got = struct.unpack("<Q", self.uc.mem_read(0x45CA58, 8))[0]
        if got:
            self.w64(got, GAME_HOLDER)
        self.w64(GAME_HOLDER, GAME)
        if os.environ.get("FFD_LEAF_LOG"):
            self._leaf_log(*os.environ["FFD_LEAF_LOG"].split(":"))

    def _leaf_log(self, wanted, folder):
        """FFD_LEAF_LOG=<list>:<folder> (Milestone 114, tools/parity/leaf_runs.py): which small functions of the list ("<start>
        <end>" in hex per line) run for real inside this harness, every instruction: one file per process."""
        import atexit
        seen = {}

        def watch(a, b):
            got = seen[a] = set()
            self.uc.hook_add(UC_HOOK_CODE, lambda uc, at, n, _: got.add(at), begin=a, end=b - 1)
        for ln in open(wanted):
            a, b = (int(x, 16) for x in ln.split()[:2])
            watch(a, b)

        def done():
            name = os.path.basename(sys.argv[0])[:-3]
            with open(os.path.join(folder, "%s.%d" % (name, os.getpid())), "w") as f:
                for a, got in seen.items():
                    if got:
                        f.write("%x %s\n" % (a, " ".join("%x" % x for x in sorted(got))))
        atexit.register(done)

    # -- memory helpers
    def w32(self, a, v): self.uc.mem_write(a, struct.pack("<i", v))
    def w64(self, a, v): self.uc.mem_write(a, struct.pack("<Q", v))
    def r8(self, a): return self.uc.mem_read(a, 1)[0]
    def r16s(self, a): return struct.unpack("<h", self.uc.mem_read(a, 2))[0]
    def r32(self, a): return struct.unpack("<i", self.uc.mem_read(a, 4))[0]
    def r64(self, a): return struct.unpack("<Q", self.uc.mem_read(a, 8))[0]

    def alloc(self, n, data=None):
        a = self.heap
        self.heap = (self.heap + n + 15) & ~15
        if data is not None:
            self.uc.mem_write(a, bytes(data))
        return a

    def hook(self, addr, fn):
        """fn(emu) -> return value; replaces the function at addr."""
        def cb(uc, address, size, _):
            self._ret(fn(self))
        self.uc.hook_add(UC_HOOK_CODE, cb, begin=addr, end=addr)
        # A block translated before the hook existed would skip it.
        self.uc.ctl_remove_cache(addr, addr + 4)

    def hook_opt(self, addr, fn):
        """Milestone 97: like hook, but fn returning None lets the original function run (a per-case switch)."""
        def cb(uc, address, size, _):
            v = fn(self)
            if v is not None:
                self._ret(v)
        self.uc.hook_add(UC_HOOK_CODE, cb, begin=addr, end=addr)
        self.uc.ctl_remove_cache(addr, addr + 4)

    def arg(self, i):
        return self.uc.reg_read(ARGS[i])

    def _ret(self, value):
        self.uc.reg_write(UC_ARM64_REG_X0, (value or 0) & 0xFFFFFFFFFFFFFFFF)
        self.uc.reg_write(UC_ARM64_REG_PC, self.uc.reg_read(UC_ARM64_REG_LR))

    def _hook_import(self, uc, addr, size, _):
        name = self.imports.get(addr, "?")
        a = [self.arg(i) for i in range(4)]
        if name in self.hooks:  # a harness's own hook wins (emu_tick logs operator new)
            return self._ret(self.hooks[name](self))
        if name in ("malloc", "_Znwm", "_Znam"):
            return self._ret(self.alloc(a[0] or 1))
        if name == "calloc":
            n = a[0] * a[1]
            return self._ret(self.alloc(n, b"\0" * n))
        if name in ("free", "_ZdlPv", "_ZdaPv"):
            return self._ret(0)
        if name in ("memcpy", "memmove", "__memcpy_chk", "__memmove_chk"):
            if a[2]:
                self.uc.mem_write(a[0], bytes(self.uc.mem_read(a[1], a[2])))
            return self._ret(a[0])
        if name in ("memset", "__memset_chk"):
            if a[2]:
                self.uc.mem_write(a[0], bytes([a[1] & 0xFF]) * a[2])
            return self._ret(a[0])
        if name in ("strlen",):
            n = 0
            while self.r8(a[0] + n):
                n += 1
            return self._ret(n)
        if name in ("strchr", "__strchr_chk"):
            at = 0
            while (c := self.r8(a[0] + at)) != a[1] & 0xFF and c:
                at += 1
            return self._ret(a[0] + at if c == a[1] & 0xFF else 0)
        if name in ("__strcpy_chk", "strcpy"):
            n = 0
            while True:
                c = self.r8(a[1] + n)
                self.uc.mem_write(a[0] + n, bytes([c]))
                n += 1
                if not c:
                    break
            return self._ret(a[0])
        if name in self.hooks:
            return self._ret(self.hooks[name](self))
        if name in ("__vsprintf_chk", "vsprintf", "sprintf", "__sprintf_chk", "vsnprintf", "__vsnprintf_chk",
                    "snprintf", "__snprintf_chk"):
            self.uc.mem_write(a[0], b"\0")  # formatted text is only ever logged
            return self._ret(0)
        if name in ("__android_log_print", "__android_log_vprint", "puts", "printf"):
            return self._ret(0)
        if name in _FLOAT_MATH:  # float libm (s0 [, s1]) -> s0
            from unicorn.arm64_const import UC_ARM64_REG_S0, UC_ARM64_REG_S1
            f = lambda r: struct.unpack("<f", struct.pack("<I", self.uc.reg_read(r) & 0xFFFFFFFF))[0]
            v = _FLOAT_MATH[name](f(UC_ARM64_REG_S0), f(UC_ARM64_REG_S1))
            self.uc.reg_write(UC_ARM64_REG_S0, struct.unpack("<I", struct.pack("<f", v))[0])
            self.uc.reg_write(UC_ARM64_REG_PC, self.uc.reg_read(UC_ARM64_REG_LR))
            return None
        raise RuntimeError("unexpected import call %s" % name)

    def stub(self, name, value=0):
        """Replace the function `name` (mangled) with `return value`."""
        self.hook(self.syms[name], lambda emu: value)

    def boot(self, obb_path):
        """Run the original GameClass::LoadBootData(true) @ 0x3dd110 against
        main.obb: MtxFileManager::LoadFile is served from the pack (obb.py),
        the Android-only work (JNI calls, sound banks, field image boot,
        memory-list bookkeeping) is stubbed. Afterwards the GameClass holds
        the real boot tables (items, magic, jobs, abilities, monsters, ...),
        the start data (ReadStartData) and InitGameData's state."""
        import obb as obbmod
        pack = obbmod.Obb(obb_path)
        self.files_loaded = []

        def load_file(emu):
            path = self.cstr(self.arg(1))
            data = pack.read(path)
            self.files_loaded.append(path)
            ptr = self.alloc(len(data) + 16, data + bytes(16))
            from unicorn.arm64_const import UC_ARM64_REG_X1
            self.uc.reg_write(UC_ARM64_REG_X1, len(data))
            return ptr
        self.hook(self.syms["_ZN14MtxFileManager8LoadFileEPKc"], load_file)
        for name, value in (("_ZN3App17releaseMemoryListEi", 0), ("_ZN3App17setMemoryListTypeEi", 0),
                            ("_ZN3App19resetMemoryListTypeEv", 0), ("_ZN14SoundCtrlClass17ReadResourceSoundEv", 1),
                            ("_ZN10FieldClass14FieldSceneBootEv", 1), ("_ZN10FieldClass17FieldImageDisposeEv", 0),
                            ("_ZN13BufferControl3SetEPKc", 0), ("_ZN9bytearray4freeEv", 0),
                            ("_ZN9GameClass8_sprintfEPKcz", 0),
                            # in-app purchase catalogue (MtxPurchaseManager): not game state
                            ("_ZN13PurchaseScene12LoadItemDataEPci", 1), ("_ZN13PurchaseScene11SetItemDataEv", 0)):
            if name in self.syms:
                # (Milestone 105: field_real = True lets the field's pack buffers work after the boot.)
                if name in ("_ZN13BufferControl3SetEPKc", "_ZN9bytearray4freeEv", "_ZN10FieldClass17FieldImageDisposeEv"):
                    self.hook_opt(self.syms[name], lambda emu: None if getattr(self, "field_real", False) else 0)
                else:
                    self.stub(name, value)
        # Audio output (OpenSL ES sources / players): no game state.
        for name in list(self.syms):
            if name.startswith(("_ZN14MtxSoundSource", "_ZN14SoundCtrlClass", "_ZN15MtxSoundManager")) and \
                    "ReadResourceSound" not in name:
                self.stub(name, 0)
        # The static snprintf wrapper at 0x3dcbb4 (buf, size, fmt, ...) builds
        # the data file names (e.g. "%s%d.dat"): format it here.
        def fmt(emu):
            from unicorn.arm64_const import UC_ARM64_REG_X6, UC_ARM64_REG_X7
            regs = [self.arg(3), self.arg(4), self.arg(5), self.uc.reg_read(UC_ARM64_REG_X6),
                    self.uc.reg_read(UC_ARM64_REG_X7)]
            text = self.format_c(self.cstr(self.arg(2)), regs)
            out = text.encode("latin-1")[:max(0, self.arg(1) - 1)] + b"\0"
            self.uc.mem_write(self.arg(0), out)
            return len(out) - 1
        self.hook(0x3DCBB4, fmt)
        # JNIEnv: every vtable slot returns 0 (NewByteArray, SetByteArrayRegion,
        # GetStaticMethodID, CallStaticVoidMethod ...).
        self.uc.mem_map(JNI, 0x10000)
        self.uc.mem_write(JNI, struct.pack("<II", 0xD2800000, 0xD65F03C0))  # mov x0, #0; ret
        vtable = JNI + 0x1000
        for i in range(0x200):
            self.w64(vtable + 8 * i, JNI)
        env = JNI + 0x2000
        self.w64(env, vtable)
        for got in (0x45C978, 0x45C980):  # JNIEnv** and the activity jclass
            holder = struct.unpack("<Q", self.uc.mem_read(got, 8))[0]
            if holder:
                self.w64(holder, env)
        # Member names (GameClass+0x213e0: char*[], filled from the Java side
        # text on Android): empty strings, so ReadStartData's strcpy is safe.
        if not self.r64(GAME + 0x213E0):
            empty = self.alloc(16, bytes(16))
            names = self.alloc(8 * 64)
            for i in range(64):
                self.w64(names + 8 * i, empty)
            self.w64(GAME + 0x213E0, names)
        self.init_state()
        return self.call("_ZN9GameClass12LoadBootDataEb", GAME, 1)

    def init_state(self):
        """Run the GameClass-state slice of GameClass::init @ 0x3d68a8..0x3d69a4
        (the app runs init before LoadBootData): MEMBER_STATUS +0x30 = the
        member's own roster index for all 24 members, GameClass+0x17584 = 0x280,
        +0x1a160 = 0, +0x4deb0 = 0 and the three party tables +0x21428..+0x21488
        = -1. The sound / battle / sprite / texture inits around it hold no
        game state the parity harnesses read."""
        from unicorn.arm64_const import (UC_ARM64_REG_X19, UC_ARM64_REG_X22, UC_ARM64_REG_X23,
                                         UC_ARM64_REG_X24, UC_ARM64_REG_X25, UC_ARM64_REG_X26,
                                         UC_ARM64_REG_X27)
        for r, off in ((UC_ARM64_REG_X19, 0), (UC_ARM64_REG_X22, 0x1A160), (UC_ARM64_REG_X23, 0x20100),
                       (UC_ARM64_REG_X24, 0x1EDF0), (UC_ARM64_REG_X25, 0x1DAE0), (UC_ARM64_REG_X26, 0x1C7D0),
                       (UC_ARM64_REG_X27, 0x1B4C0)):
            self.uc.reg_write(r, GAME + off)
        self.uc.reg_write(UC_ARM64_REG_SP, STACK - 0x1000)
        self.uc.ctl_remove_cache(0x3D69A4, 0x3D69A8)
        self.uc.emu_start(0x3D68A8, 0x3D69A4, timeout=1_000_000)

    def format_c(self, f, regs):
        """printf with integer / string arguments taken from `regs` in order."""
        import re
        args = iter(regs)

        def conv(m):
            spec = m.group(0)
            if spec == "%%":
                return "%"
            v = next(args)
            if spec.endswith("s"):
                return self.cstr(v)
            v &= 0xFFFFFFFF
            if spec[-1] in "di" and v >= 1 << 31:
                v -= 1 << 32
            return (spec[:-1] + ("d" if spec[-1] in "diu" else spec[-1])) % v
        return re.sub(r"%[-0-9.]*[a-zA-Z%]", conv, f)

    def cstr(self, a):
        out = bytearray()
        while True:
            c = self.r8(a + len(out))
            if not c:
                return out.decode("latin-1")
            out.append(c)

    def run_until(self, fn, until, *args):
        """Run `fn` from its entry until the instruction at `until` (not run)."""
        if isinstance(fn, str):
            fn = self.syms[fn]
        for r, v in zip(ARGS, args):
            self.uc.reg_write(r, v & 0xFFFFFFFFFFFFFFFF)
        self.uc.reg_write(UC_ARM64_REG_SP, STACK - 0x1000)
        self.uc.reg_write(UC_ARM64_REG_LR, RET)
        # A block translated earlier (e.g. during boot) that contains `until`
        # would run straight through it: flush it first.
        self.uc.ctl_remove_cache(until, until + 4)
        self.uc.emu_start(fn, until, timeout=20_000_000)

    def call(self, fn, *args):
        name = fn if isinstance(fn, str) else None
        if isinstance(fn, str):
            fn = self.syms[fn]
        if len(args) > len(ARGS):
            raise ValueError("emu_core.call: %d integer arguments (x0..x7 only; the rest go on the stack)" % len(args))
        if _A1_LOG and len(args) > 6 and (fn, len(args)) not in _A1_SEEN:
            _A1_SEEN.add((fn, len(args)))
            with open(_A1_LOG, "a") as f:
                f.write("%s %s %d\n" % (os.path.basename(sys.argv[0]), name or hex(fn), len(args)))
        for r, v in zip(ARGS, args):
            self.uc.reg_write(r, v & 0xFFFFFFFFFFFFFFFF)
        self.uc.reg_write(UC_ARM64_REG_SP, STACK - 0x1000)
        self.uc.reg_write(UC_ARM64_REG_LR, RET)
        self.uc.emu_start(fn, RET, timeout=20_000_000)
        v = self.uc.reg_read(UC_ARM64_REG_X0)
        return v


_FLOAT_MATH = {
    "logf": lambda a, b: math.log(a) if a > 0 else float("-inf"),
    "expf": lambda a, b: math.exp(a),
    "powf": lambda a, b: math.pow(a, b),
    "sqrtf": lambda a, b: math.sqrt(a) if a >= 0 else float("nan"),
    "sinf": lambda a, b: math.sin(a),
    "cosf": lambda a, b: math.cos(a),
    "tanf": lambda a, b: math.tan(a),
    "floorf": lambda a, b: math.floor(a),
    "ceilf": lambda a, b: math.ceil(a),
}

GAME_HOLDER = 0x20000000 + 0xFF000  # holds GameClass* (the .bss global points here)
