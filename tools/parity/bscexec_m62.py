"""bscexec_m62.py -- emu_bscexec.py's Milestone 62 ops (BattleScriptExec part 2).

   6 BattleClass::BattleScriptExec    the other 40 opcode handlers (with part 1's mixed in)
   7 BattleClass::BSC_SetEventStartParam(int, bool, bool) @ 0x3aaeb8 (and the BTLACT & form @ 0x3ab980)
   8 BattleClass::BSC_SetEffect @ 0x3aadf4

ResetChrAction @ 0x39b708 and MoveActionPos @ 0x3a3bf8 run for real on both sides inside op 6 (op 61 / op 80
sub 2). Each op draws from its own seeded stream (seed * 1000 + op, as in emu_bscexec) and build_extra() takes
its own rng from the case seed, so the Milestone 61 cases replay unchanged.

Not generated (the original faults or leaves the modelled memory): op 54 slots past +0x48 (the +0x50 / +0xa8
background blocks follow) and SetBtlBgEffect kinds past the 6-entry table 0x3187c8; colour indices past
GameClass::_color_tbl's 27 words; battle message indices outside the 16-entry table; ops 250-252 / op 7 kind 0
with no current character (a null BTLACT); NaN / huge sprite floats (x86 and ARM NaN payloads differ);
BTLACT +0x608 outside -1..3 (op 53's / ResetChrAction's unchecked +0x508 / +0x510 strides); message lines of
0x100+ bytes (__strcpy_chk aborts).
"""
import random
import struct

EXEC2_RUNS = [(0x38C61C, 0x38C63C), (0x38C6B0, 0x38C6C4), (0x38C728, 0x38C82C), (0x38C860, 0x38C8F4), (0x38C944, 0x38C9CC), (0x38CAE8, 0x38CBDC), (0x38CC64, 0x38CD88), (0x38CE08, 0x38CF2C), (0x38CFB4, 0x38D000), (0x38D088, 0x38D0E0), (0x38D168, 0x38D21C), (0x38D270, 0x38D304), (0x38D3B0, 0x38D40C), (0x38D524, 0x38D56C), (0x38D5E0, 0x38D5F8), (0x38D6F0, 0x38D710), (0x38D740, 0x38D7B8), (0x38D7DC, 0x38D8C0), (0x38DA1C, 0x38DAA4), (0x38DC54, 0x38E1DC), (0x38E3D4, 0x38E494), (0x38E4F0, 0x38E568), (0x38E588, 0x38E598), (0x38E620, 0x38E6C0), (0x38E718, 0x38E720), (0x38E880, 0x38E888), (0x38E8A4, 0x38E8B4), (0x38E93C, 0x38EAF0), (0x38EAFC, 0x38EBE0), (0x38EC5C, 0x38ED38)]
EXEC2_RUNS += [(0x39B708, 0x39B758), (0x3A3BF8, 0x3A3C58)]  # ResetChrAction, MoveActionPos
RANGES = {6: EXEC2_RUNS, 7: [(0x3AAEB8, 0x3AB008), (0x3AB980, 0x3ABA3C)], 8: [(0x3AADF4, 0x3AAEB8)]}
NAMES = {6: "BattleScriptExec2", 7: "SetEventStartParam", 8: "BSC_SetEffect"}
FN = {6: 0x38C4EC, 7: 0x3AAEB8, 8: 0x3AADF4}
WEIGHT = {6: 60, 7: 8, 8: 8}
TBL_N = 0x80
EFC_N = 0x440
STR_N = 0x40
NCOLORS = 27

P2_W = {1: 3, 2: 2, 3: 1, 4: 1, 5: 1, 6: 1, 12: 4, 14: 2, 15: 2, 17: 1, 21: 4, 22: 4, 23: 1, 24: 4, 25: 2, 26: 2,
        27: 6, 28: 1, 52: 1, 53: 4, 54: 5, 56: 3, 60: 1, 61: 4, 80: 6, 82: 1, 83: 5, 110: 16, 210: 1, 240: 1,
        241: 1, 242: 1, 245: 2, 246: 2, 250: 2, 251: 3, 252: 2, 253: 1, 254: 1, 255: 1}
P1_MIX = [7, 8, 10, 11, 30, 100, 105, 112, 230, 102]


def be16(v):
    return struct.pack(">H", v & 0xFFFF)


def be32(v):
    return struct.pack(">I", v & 0xFFFFFFFF)


def msg_text(idx, salt):
    """The text both sides serve for message idx (bscexec_cases.cpp MsgText)."""
    n = (salt + idx * 7) % 200
    if (salt + idx) % 13 == 0:
        return b""
    return ("Msg%d:" % idx).encode() + bytes([ord("a") + (salt + idx) % 26]) * n


def fnv(b):
    h = 2166136261
    for c in b:
        h = ((h ^ c) * 16777619) & 0xFFFFFFFF
    return h & 0x7FFFFFFF


def gen_program2(g, cur_ok, part1):
    """Part-2 instructions, a few part-1 ones mixed in (part1(op) builds those operands)."""
    r = g.r
    n = r.choice((1, 1, 2, 3, 4, 5, 6, 8, 10))
    ins = []
    bad_cur = not cur_ok
    ops = list(P2_W)
    wts = [P2_W[o] for o in ops]
    for _ in range(n):
        if r.random() < 0.15:
            b, jump, bc = part1(r.choice(P1_MIX), bad_cur)
            bad_cur = bad_cur or bc
            ins.append((b, jump))
            continue
        op = r.choices(ops, wts)[0]
        b = bytes([op])
        jump = None
        rb = lambda: r.getrandbits(8)
        if op == 1:
            jump = 1
            b += b"\0\0"
        elif op in (2, 3, 5, 23):
            b += bytes([rb()])
        elif op == 12:
            b += be16(r.randrange(16)) + bytes([r.choice((0, 0, 1, rb()))])
        elif op == 15:
            b += be16(r.randrange(16))
        elif op == 26:
            b += bytes([r.choice((0, 1, 2, 3))])
        elif op == 21:
            b += bytes([r.choice((0xFF, rb())), r.choice((0, 1, 2))])
        elif op == 22:
            b += bytes([r.choice((0, 1, 2)), r.choice((0, 1, 2)), r.randrange(NCOLORS)])
        elif op == 24:
            b += bytes([r.choice((0, 1, 2, 3)), r.randrange(NCOLORS), rb(), rb(), rb(), r.choice((0, 1, rb()))])
        elif op == 25:
            b += bytes([r.choice((0, 1, 2, 3))])
        elif op == 27:
            b += bytes([r.choice((0, 1, 1, 2)), r.choice((0, 1)), r.choice((0, 1, 1, 2, 3, 4, 5, 6))])
            b += be16(r.choice((0x1000, r.randrange(0x200), r.getrandbits(16)))) + bytes([rb(), r.choice((rb(), 0x80, 0xFF, 3))])
        elif op == 52:
            b += bytes([rb(), rb()])
        elif op == 53:
            b += be16(r.getrandbits(16)) + bytes([rb(), r.choice((0, 1))])
        elif op == 54:
            b += bytes([r.choice((0, 1, 1)), r.randrange(5), r.randrange(6)]) + be16(r.getrandbits(16)) + bytes([rb()])
        elif op == 56:
            b += be16(r.choice((0, r.getrandbits(16)))) + bytes([rb(), rb()])
        elif op == 61:
            b += bytes([r.choice((r.randrange(24), r.randrange(6), rb()))])
        elif op == 80:
            b += bytes([r.choice((0, 1, 2, 3, 4))]) + be16(r.randrange(-300, 300)) + be16(r.randrange(-300, 300)) + bytes([rb()])
        elif op == 83:
            b += bytes([r.choice((0, 1, 2, 3))]) + be16(r.randrange(-300, 300)) + be16(r.randrange(-300, 300))
        elif op == 110:
            s = r.choice((0, 1, 2, 3, 4, 4, 4, 5, 5, 6, 9))
            ind = r.choice((0, 0, 1, 2))
            pw = r.randrange(0x80) if ind == 1 else r.choice((0, 50, 100, 150, r.randrange(0x400), r.getrandbits(16)))
            b += bytes([s, r.choice((0, 1)), r.choice((0, 1)), ind]) + be16(pw)
            if s == 0:
                b += bytes([rb(), rb()]) + be16(r.getrandbits(13) if r.random() < 0.8 else r.getrandbits(16))
            elif s in (1, 2):
                i7 = r.choice((0, 1))
                b += bytes([i7]) + be16(r.randrange(0x80) if i7 == 1 else r.getrandbits(16))
                b += bytes([rb(), rb()]) + be16(r.getrandbits(16))
            elif s == 3:
                b += be16(r.choice((0, -1, 1, r.randrange(0x200))))
            elif s == 4:
                k, v = g.value()
                lo = r.randrange(-20, 20)
                hi = lo + r.choice((0, 1, 5, 20, -3))
                b += bytes([r.choice((0, 0, 1, 1, 2)), lo & 0xFF, hi & 0xFF, k]) + be32(v)
            elif s == 5:
                b += be16(r.choice((0, 1, 2, 2, 1, 3)))
        elif op == 210:
            b += bytes([rb(), r.randrange(NCOLORS), rb(), rb(), r.choice((0, 1, rb()))])
        elif op in (250, 251, 252):
            b += bytes([r.choice((1, 2, 3, 3, 4, 7) + (() if bad_cur else (0, 0)))])
        ins.append((b, jump))
    return ins


def gen_case_extra(rng, op, c, tabs):
    """Op 7 / 8 arguments (c: the case dict, a1 / a2 / ex filled here)."""
    ex = [0] * 6
    if op == 7:
        c["a1"] = rng.choice((0, 1, 2, 3, 3, 4, 9))
        if c["a1"] == 0:
            c["cur_ok"] = True
        ex[0], ex[1] = rng.choice((0, 1)), rng.choice((0, 1, 1))
    elif op == 8:
        c["a1"] = rng.choice((0, 1, 1, 2, 3, 4, 5, 6, -1, 9))
        c["a2"] = rng.choice((0x1000, 0x1000, rng.randrange(0x200), rng.getrandbits(16) - 0x8000))
        ex[0], ex[1] = rng.randrange(13), rng.randrange(13)
        ex[2], ex[3] = rng.randrange(-2, 256), rng.randrange(-2, 8)
    c["ex"] = ex
    c["efc_ret"] = rng.choice((0, 0, 0x40 + 0x40 * rng.randrange(16)))
    c["msg_salt"] = rng.randrange(1 << 20)


def build_extra(c, b, obj, roster, tbl_addr, efc_addr, B, ACT0, ACT, OSIZE, aptr):
    """Op 6 / 7 / 8 additions to the case image (its own rng from the case seed). Returns (tbl, efc)."""
    rng = random.Random(c["seed"] ^ 0x62626262)
    tbl = bytearray(TBL_N)
    efc = bytearray(rng.randbytes(EFC_N))
    if c["op"] < 6:
        return bytes(tbl), bytes(efc)

    def w32(off, v):
        struct.pack_into("<I", b, off, v & 0xFFFFFFFF)

    def w64(off, v):
        struct.pack_into("<Q", b, off, v)
    w64(8, tbl_addr)
    for i in range(16):
        struct.pack_into("<Q", tbl, 8 * i, 0x20000000 + STR_N * i)  # the text pointers (resolved by the hook)
    for f in range(1, 33):  # (frame -1 would overlap +0x81b8, the code pointer)
        e = 0x81CC + (f - 1) * 0x2C
        w32(e + 0x1C, rng.randrange(13))
        w32(e + 0x20, rng.randrange(13))
        w32(e, rng.choice((1, 2)) if rng.random() < 0.2 else 0)
        w32(e + 4, rng.choice((0, 1, 2, 3, 3, 4, 100, 5)))
    for k in range(13):
        a = ACT0 + k * ACT
        w32(a + 0x608, rng.choice((-1, 0, 0, 1, 2, 3)))
        b[a + 0x506] = rng.choice((0, 1))
        b[a + 0x83C] = rng.choice((0, 1))
        b[a + 0xBC] = rng.getrandbits(8)
        b[a + 0xBD] = rng.getrandbits(8) if rng.random() < 0.5 else 0
        b[a + 0xB9] = rng.choice((0, 0, 4, 8, rng.getrandbits(8)))
        b[a + 0xC1] = rng.choice((0, 0x20, rng.getrandbits(8)))
        w32(a + 0xA4, rng.choice((0, 0, 1)))
        w32(a + 0x63C, rng.randrange(-500, 500))
        w32(a + 0x640, rng.randrange(-500, 500))
        w32(a + 0xC8, rng.choice((0, 100, -100, 9999, -9999, 50000, rng.randrange(-200000, 200000))))
        w32(a + 0xD0, rng.choice((0, 5, -5, 999, -999, rng.randrange(-2000, 2000))))
        if rng.random() < 0.3:
            w32(a + 0x10, rng.randrange(6))  # a party guest id op 61 may find present
        o = k * OSIZE
        for off in (0x1C, 0x20, 0x28, 0x2C):
            struct.pack_into("<f", obj, o + off, rng.choice((0.0, 12.5, -7.25, float(rng.randrange(-400, 400)))))
    for i in range(14, 30):  # +0x7f80.. (op 245's covered-target entries)
        w64(0x7F10 + 8 * i, aptr(rng.randrange(13)))
    # op 54's effect slots +0x28..+0x48 and the manager / object links (efc+0: manager, +0x40 * (1 + i): objects)
    objs_e = [efc_addr + 0x40 * (1 + i) for i in range(16)]
    for i in range(5):
        w64(0x28 + 8 * i, rng.choice(objs_e) if rng.random() < 0.8 else 0)
    pick = lambda: rng.choice(objs_e) if rng.random() < 0.6 else 0
    for j in range(3):
        struct.pack_into("<Q", efc, 8 * j, pick())
    for i in range(16):
        o = 0x40 * (1 + i)
        struct.pack_into("<QQ", efc, o + 8, pick(), pick())
        efc[o + 0x18] = rng.choice((0, 1, 1))
    b[0x6E7C] = rng.choice((0, 1))
    b[0x7DF1] = rng.choice((0, 2, rng.getrandbits(8)))
    for w in (0x7DF8, 0x7DF4, 0x7D70, 0x7DE4):
        if rng.random() < 0.5:
            w32(w, rng.choice((-1, 0, 1, 30, rng.randrange(100))))
    return bytes(tbl), bytes(efc)


def install_hooks(e, state, call, actor, B, objs, OSIZE, tbl_strs, txt_buf, efc_addr):
    """The Milestone 62 callee hooks (recorded in the same order and form as bscexec_cases.cpp)."""
    def s32(v):
        v &= 0xFFFFFFFF
        return v - (1 << 32) if v >> 31 else v

    def objactor(p):
        d = p - objs
        return d // OSIZE if 0 <= d < 13 * OSIZE and d % OSIZE == 0 else -2

    def pval(p):
        if p == 0:
            return 0
        k = actor(p)
        if k >= 0:
            return 1000 + k
        if efc_addr <= p < efc_addr + EFC_N:
            return 0x10000 + p - efc_addr
        return -2

    def fx(which, act_arg, p_fn, args_fn, ret=lambda emu: 0):
        def f(emu):
            a = actor(emu.arg(act_arg)) if act_arg is not None else -1
            v = args_fn(emu)
            call(60 + which, a, p_fn(emu), len(v), *v)
            return ret(emu)
        return f
    A = lambda emu, i: s32(emu.arg(i))
    no_p = lambda emu: 0
    sy = e.syms
    e.hook(sy["_ZN11BattleClass20BSC_SetPaletteNormalEi"], fx(0, None, no_p, lambda m: [A(m, 1)]))
    e.hook(sy["_ZN11BattleClass14SetPaletteFadeER6BTLACTi"], fx(1, 1, no_p, lambda m: [A(m, 2)]))
    e.hook(sy["_ZN11BattleClass12SetPalRotateER6BTLACTii"], fx(2, 1, no_p, lambda m: [A(m, 2), A(m, 3)]))
    e.hook(sy["_ZN11BattleClass16SetTargetPalFadeEi"], fx(3, None, no_p, lambda m: [A(m, 1)]))
    e.hook(sy["_ZN11BattleClass18SetTargetPalRotateEi"], fx(4, None, no_p, lambda m: [A(m, 1)]))
    e.hook(sy["_ZN11BattleClass17SetBtlBgFadeEventEiiib"], fx(5, None, no_p, lambda m: [A(m, 1), A(m, 2), A(m, 3), m.arg(4) & 1]))
    e.hook(sy["_ZN11BattleClass18BSC_SetPaletteFadeEiiiib"],
           fx(6, None, no_p, lambda m: [A(m, 1), A(m, 2), A(m, 3), A(m, 4), m.arg(5) & 1]))
    e.hook(sy["_ZN11BattleClass14SetBtlBgEffectEiiii"], fx(7, None, no_p, lambda m: [A(m, 1), A(m, 2), A(m, 3), A(m, 4)]))
    e.hook(sy["_ZN11BattleClass16SetBtlEnemyModelER6BTLACTiib"], fx(8, 1, no_p, lambda m: [A(m, 2), A(m, 3), m.arg(4) & 1]))
    e.hook(sy["_ZN11BattleClass17SetBtlPlayerModelER6BTLACT"], fx(9, 1, no_p, lambda m: []))

    def h_effect(emu):
        from unicorn.arm64_const import UC_ARM64_REG_X6, UC_ARM64_REG_X7
        k = objactor(emu.arg(3))
        t = objactor(emu.arg(4))
        call(70, k, 1000 + t if t >= 0 else -2, 5, A(emu, 1), A(emu, 2), A(emu, 5),
             s32(emu.uc.reg_read(UC_ARM64_REG_X6)), s32(emu.uc.reg_read(UC_ARM64_REG_X7)))
        return state["efc_ret"]
    e.hook(sy["_ZN11BattleClass10EffectPlayEiiP10MtxObjCtrlS1_iii"], h_effect)
    e.hook(sy["_ZN11BattleClass19PlayThrowItemEffectER6BTLACTS1_"], fx(11, 1, lambda m: pval(m.arg(2)), lambda m: []))
    e.hook(sy["_ZN10MtxEfcCtrl8FinalizeEv"], fx(12, None, lambda m: pval(m.arg(0)), lambda m: []))
    e.hook(sy["_ZN10MtxEfcCtrl10InitializeEv"], fx(13, None, lambda m: pval(m.arg(0)), lambda m: []))
    # Milestone 63: VERIFIED in emu_btlact (ops 124..126); recorded as Hooks::ExecCalleeOverride 17..19.
    e.hook(sy["_ZN11BattleClass27SetTargetNormalPhysicAttackER6BTLACTb"],
           lambda m: (call(87, actor(m.arg(1)), 0, m.arg(2) & 1, 0), 0)[1])
    e.hook(sy["_ZN11BattleClass26SetTargetNormalMagicAttackER6BTLACTbbi"],
           lambda m: (call(88, actor(m.arg(1)), A(m, 4), (m.arg(2) & 1) | ((m.arg(3) & 1) << 1), 0), 0)[1])
    e.hook(sy["_ZN11BattleClass20SetActionMagicAttackER6BTLACT"], lambda m: (call(89, actor(m.arg(1)), 0, 0, 0), 0)[1])
    e.hook(sy["_Z13GetEfcManagerv"], lambda emu: efc_addr)
    # The verified callees (Hooks::ExecCalleeOverride 10..16: 70 + which actor a b p).
    e.hook(sy["_ZN11BattleClass17SetUseWeaponParamER6BTLACTi"], lambda m: (call(80, actor(m.arg(1)), A(m, 2), 0, 0), 0)[1])
    e.hook(sy["_ZN11BattleClass11MoveBasePosER6BTLACTib"], lambda m: (call(81, actor(m.arg(1)), A(m, 2), m.arg(3) & 1, 0), 0)[1])
    e.hook(sy["_ZN11BattleClass7MovePosER6BTLACTiiii"], lambda m: (call(82, actor(m.arg(1)), A(m, 2), A(m, 3), A(m, 4)), 0)[1])
    e.hook(sy["_ZN11BattleClass12AddMenuQueueER6BTLACT"], lambda m: (call(83, actor(m.arg(1)), 0, 0, 0), 0)[1])
    e.hook(sy["_ZN11BattleClass16DeadBtlCharacterER6BTLACTb"], lambda m: (call(84, actor(m.arg(1)), 0, m.arg(2) & 1, 0), 0)[1])
    e.hook(sy["_ZN11BattleClass17SetBtlPlayerParamER6BTLACTi"], lambda m: (call(85, actor(m.arg(1)), A(m, 2), 0, 0), 0)[1])
    e.hook(sy["_ZN11BattleClass18SetChrStatusNoDispER6BTLACT"], lambda m: (call(86, actor(m.arg(1)), 0, 0, 0), 0)[1])
    # Text, sound and the other recorded callees.
    e.hook(sy["_ZN14SoundCtrlClass10ReserveBGMEib"], lambda m: (call(52, A(m, 1)), 0)[1])
    e.hook(sy["_ZN14SoundCtrlClass10ReserveSE2Ei"], lambda m: (call(53, A(m, 1)), 0)[1])
    e.hook(sy["_ZN11BattleClass12SetStatusPalER6BTLACT"], lambda m: (call(54, actor(m.arg(1))), 0)[1])
    e.hook(sy["_ZN10FieldClass14SetPartyMemberEii"], lambda m: (call(55, A(m, 1), A(m, 2)), 0)[1])

    def h_msg(emu):
        idx = (emu.arg(1) - tbl_strs) // STR_N
        call(51, idx)
        t = msg_text(idx, state["salt"])
        emu.uc.mem_write(txt_buf, t + b"\0")
        return txt_buf
    e.hook(sy["_ZN9GameClass22StrParseMessageOneLineEPKc"], h_msg)

    # (Milestone 64: StartBottomMessage runs for real; bscexec_m64.install_hooks serves its callees.)

    def h_fmt(emu):  # the static snprintf wrapper at 0x388eb8 ("btlbg%d_%d.dat")
        state["bg"] = (A(emu, 3), A(emu, 4))
        emu.uc.mem_write(emu.arg(0), b"btlbg\0")
        return 0
    e.hook(0x388EB8, h_fmt)
    e.hook(sy["_ZN16PaletteCtrlClass23ReadResourceImageForICPEPKci"], lambda m: (call(56, *state["bg"]), 0)[1])
