"""bscexec_m64.py -- emu_bscexec.py's Milestone 64 ops: the real bsc.dat scripts and StartBottomMessage.

   9 the real-script replay: StartBattleScript @ 0x38b578 (once, or twice: a second frame under the first)
     on a real bsc.dat script, then BattleClass::BattleScriptExec @ 0x38c4ec for 1..12 frames (stopping
     early once the depth +0x81c0 drops below 0). Every (table, script, type) entry the data holds is run
     (case i takes entry i % n, so every run covers them all): table 0 (the monsters' AI) types 0..3 where
     the entry's word is >= 0, type 4 (the main script, pc + 8) and type 100; table 1 (the command
     abilities) the same. The actor is random (0..12), the BattleClass image is the op 3 / 6 random one
     (emu_bscexec.build), so the scripts take their branches on varied states. [BattleClass+8] (the battle
     message table) points at a 0x1000-entry table here so the real message ids stay in it.
  10 BattleClass::StartBottomMessage @ 0x397c48..0x397d7c on its own (random lines / counts / an old list).

Hooked for op 10 (and inside ops 6 / 9, where op 15 now runs the port): GameClass::CalcStrLineCount (answers
f(text) = the case's line count rule, recorded as 57 len hash), _MALLOC (answers an address in the heap
region, recorded 58 n), GameClass::CreateStrParseMessage (writes the line pointers into the list; recorded
59 len hash list), App::setMemoryListType / resetMemoryListType (stubbed, as at boot). The old
StartBottomMessage call record (50 len hash) is gone: the port runs the function.

Not generated: table ids whose entry is the table's end (table 1 ids >= its last script read past the
buffer), a negative type-0..3 word (StartBattleScript returns false: run, but nothing executes).
"""
import random
import struct

BSC_KIND = (0, 1)
BIG_N = 0x1000
HEAP_N = 0x400
LINES_RULE = 7
RANGES = {10: [(0x397C48, 0x397D7C)]}
NAMES = {9: "BattleScriptReal", 10: "StartBottomMsg"}
FN = {10: 0x397C48}
WEIGHT = {10: 6}
START = 0x38B578
EXEC = 0x38C4EC


def entries(bsc):
    """Every distinct (kind, id, type) the data holds."""
    out = []
    for kind in BSC_KIND:
        base = struct.unpack_from("<I", bsc, 4 + 4 * kind)[0]
        first = struct.unpack_from(">I", bsc, base)[0]
        seen = set()
        for i in range(first // 4):
            off = struct.unpack_from(">I", bsc, base + 4 * i)[0]
            pc = base + off
            if off in seen or pc + 8 > len(bsc):
                continue
            seen.add(off)
            for t in range(4):
                if struct.unpack_from(">h", bsc, pc + 2 * t)[0] >= 0:
                    out.append((kind, i, t))
            out.append((kind, i, 4))
            out.append((kind, i, 100))
    return out


def line_count(text, salt):
    """CalcStrLineCount's answer for text (both sides): 0..LINES_RULE lines from the length and salt."""
    if not text:
        return salt % 2
    return 1 + (len(text) + salt) % LINES_RULE


def gen_case9(rng, i, ents, c):
    kind, sid, t = ents[i % len(ents)]
    c["a1"], c["a2"] = kind, sid
    ex = [t, rng.randrange(13), rng.choice((1, 1, 2, 3, 4, 6, 8, 12)), -1, -1, -1]
    if rng.random() < 0.2:
        k2, s2, t2 = ents[rng.randrange(len(ents))]
        ex[3], ex[4], ex[5] = k2, s2, t2
    c["ex"] = ex
    c["cur_ok"] = True
    c["msg_salt"] = rng.randrange(1 << 20)


def gen_case10(rng, c):
    c["a1"] = rng.randrange(1 << 20)  # the text salt
    c["a2"] = rng.choice((0, 1, 2, 5, 40, 120, 250))  # the text length
    c["msg_salt"] = rng.randrange(1 << 20)


def text10(c):
    n = c["a2"]
    return bytes(0x41 + (c["a1"] + 3 * j) % 26 for j in range(n))


def build_extra(c, b, big_tbl):
    """Op 9 / 10 additions to the case image (after emu_bscexec.build's)."""
    if c["op"] not in (9, 10):
        return
    rng = random.Random(c["seed"] ^ 0x64646464)
    if c["op"] == 9:
        struct.pack_into("<Q", b, 8, big_tbl)
        struct.pack_into("<i", b, 0x81C0, -1)
    # the bottom message state (+0x7d78..+0x7dac)
    for off in range(0x7D78, 0x7DB0):
        if off not in range(0x7D80, 0x7D90):
            b[off] = rng.getrandbits(8)


def install_hooks(e, state, call, heap):
    """CalcStrLineCount / _MALLOC / CreateStrParseMessage (both sides record them the same way)."""
    sy = e.syms

    def fnv(t):
        h = 2166136261
        for ch in t:
            h = ((h ^ ch) * 16777619) & 0xFFFFFFFF
        return h & 0x7FFFFFFF

    def text(emu, p):
        out = bytearray()
        while len(out) < 0x400:
            ch = emu.uc.mem_read(p + len(out), 1)[0]
            if ch == 0:
                break
            out.append(ch)
        return bytes(out)

    def h_count(emu):
        t = text(emu, emu.arg(2))
        call(57, len(t), fnv(t))
        return line_count(t, state["salt"])

    def h_malloc(emu):
        n = emu.arg(0) & 0xFFFFFFFF
        n = n - (1 << 32) if n >> 31 else n
        call(58, n)
        return heap

    def h_create(emu):
        t = text(emu, emu.arg(2))
        lst = emu.arg(4)
        call(59, len(t), fnv(t), 1 if lst == heap else (0 if lst == 0 else -2))
        k = line_count(t, state["salt"])
        if lst == heap:
            for j in range(min(k, HEAP_N // 8 - 1)):
                emu.uc.mem_write(heap + 8 * j, struct.pack("<Q", 0x30000000 + 0x100 * j))
        return 0
    e.hook(sy["_ZN9GameClass16CalcStrLineCountER7MtxFontPKci"], h_count)
    e.hook(sy["_Z7_MALLOCi"], h_malloc)
    e.hook(sy["_ZN9GameClass21CreateStrParseMessageER7MtxFontPKciPS3_"], h_create)
