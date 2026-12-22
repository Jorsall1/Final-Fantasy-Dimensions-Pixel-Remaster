"""btlact_m54.py -- Milestone 54 case generators and hooks for emu_btlact.py (ops 108..113).

The menu pages' data:
  108 BattleClass::InitTargetCursor(int)              @ 0x396ee4 (CreateTargetIDList real)
  109 BattleClass::StartBattleMenuSkill(bool, bool)   @ 0x392344 (MakeListToCommand / CheckBattleMenuSkill /
                                                                  StartBattleMenuEquipChange real)
  110 BattleClass::CheckBattleMenuSkill()             @ 0x392954 (IsEquip / GetMagicUseLostValue real)
  111 BattleClass::StartBattleMenuEquipChange(int, b) @ 0x392f60 (IsPartEquip / IsEquip real)
  112 MenuClass::IsEquip(int, int, int, bool)         @ 0x4111bc
  113 MenuClass::IsPartEquip(int, int)                @ 0x404b38

The widgets are hooks (codes as in btlact_cases.cpp): 9460 / 9466 + k MenuWidget::Finalize /
Initialize, 9430 + k then n JobsMenuListControl::Create (writes +0xc0 / +0xc8 and the fresh
items into the item store `items_p`, CAP items per window), 9440 then a text hash SetMessage,
9441 _FREE, 9450 / 9451 / 9452 then an argument hash the JobsMenuButton / JobsMenuScrollBar /
JobsMenuEquipList constructors (the scroll bar gets the fake vtable `sb_vt`), 9500 + k then the
item's address MenuWidget::AddItem, 9510 then the address the scroll bar's virtual Update,
9520 + k then a hash SetScrollPosition; operator new hands out 0xc0-byte slots of `newobj_p`.
The monster records' +0 names are "E<id>". Drawn from a sixth seeded stream (rng54).
"""
import struct

from unicorn import UC_HOOK_CODE
from unicorn.arm64_const import UC_ARM64_REG_SP, UC_ARM64_REG_X6, UC_ARM64_REG_X7

OPS54 = [108] * 40 + [109] * 50 + [110] * 40 + [111] * 30 + [112] * 40 + [113] * 15
NAMES54 = {108: "InitTargetCursor", 109: "StartBattleMenuSkill", 110: "CheckBattleMenuSkill",
           111: "StartBattleMenuEquipChange", 112: "IsEquip", 113: "IsPartEquip"}
SYM54 = {108: "_ZN11BattleClass16InitTargetCursorEi", 109: "_ZN11BattleClass20StartBattleMenuSkillEbb",
         110: "_ZN11BattleClass20CheckBattleMenuSkillEv", 111: "_ZN11BattleClass26StartBattleMenuEquipChangeEib",
         112: "_ZN9MenuClass7IsEquipEiiib", 113: "_ZN9MenuClass11IsPartEquipEii"}
RANGES54 = {"InitTargetCursor": (0x396EE4, 0x3973C8), "StartBattleMenuSkill": (0x392344, 0x392934),
            "CheckBattleMenuSkill": (0x392954, 0x392F60), "StartBattleMenuEquipChange": (0x392F60, 0x3933A4),
            "IsEquip": (0x4111BC, 0x411568), "IsPartEquip": (0x404B38, 0x404BDC)}
CAP = 0x40          # items per window in the store
ISIZE = 6 * CAP * 0x18
NSIZE = 16 * 0xC0   # operator new's slots (Milestone 55: 16)
WIDGETS = 0xA00
PLT_NEW, PLT_FREE = 0x4388A0, 0x438330


def H(*vals):
    v = 0x811C9DC5
    for x in vals:
        v = ((v ^ (x & 0xFFFFFFFF)) * 0x01000193) & 0xFFFFFFFF
    return v & 0x7FFFFFFF


def SH(b):
    v = 0x811C9DC5
    for c in b:
        v = ((v ^ c) * 0x01000193) & 0xFFFFFFFF
    return v & 0x7FFFFFFF


class Ctx:
    """What the generators need from emu_btlact (set by emu_btlact.run / install)."""
    rng = None
    B = 0
    G = 0
    ACT = 0x840
    ROSTER = 0
    MEMBER = 0x4C4
    win_base = 0
    win_fn = 0
    win_vt = 0
    items_p = 0
    newobj_p = 0
    sb_vt = 0
    adj_p = 0
    n_cmd = 0
    c1e = ()
    c20 = ()
    recs = ()
    kinds = ()
    item26 = ()
    c2c = ()
    n_jobs = 1
    n_mon = 1
    cmd_ub = ()


def act_off(k):
    return 0x1A8 + k * 0x840


def s16(v):
    return struct.pack("<h", v)


def member_equip(c, m):
    """The MEMBER_STATUS fields IsEquip / IsPartEquip read."""
    rng = c.rng
    lock = 0
    for b in range(5):
        if rng.random() < 0.12:
            lock |= 1 << b
    struct.pack_into("<I", m, 0x58, lock | (rng.getrandbits(27) << 5 if rng.random() < 0.1 else 0))
    pools = [c.weapons, c.two_hand, c.shields, c.armour, list(range(1, 0x280))]
    for o in (0x4E, 0x50):
        v = 0 if rng.random() < 0.3 else rng.choice(rng.choice(pools))
        m[o:o + 2] = s16(v)
    m[0x12C] = (m[0x12C] & ~6) | rng.choice((0, 0, 2, 4, 6))
    m[0x34] = rng.randrange(c.n_jobs)
    mask = 0
    for b in range(23):
        if rng.random() < 0.6:
            mask |= 1 << b
    struct.pack_into("<I", m, 0x128, mask if rng.random() < 0.9 else 0xFFFFFFFF)


def item_pick(c):
    rng = c.rng
    r = rng.random()
    if r < 0.3:
        return rng.choice(c.weapons)
    if r < 0.45:
        return rng.choice(c.two_hand)
    if r < 0.55:
        return rng.choice(c.shields)
    if r < 0.8:
        return rng.choice(c.armour)
    return rng.randrange(1, 0x280)


def items_blob(c, fill):
    rng = c.rng
    out = bytearray(ISIZE)
    if fill:
        for j in range(ISIZE // 0x18):
            struct.pack_into("<BxxxiQii", out, j * 0x18, rng.randrange(2), rng.randrange(-1, 0x50),
                             0 if rng.random() < 0.5 else rng.getrandbits(40) | 1, rng.randrange(-1, 0x280),
                             rng.randrange(-1, 99))
    return out


def scene(c, op, bimg, wins, roster, items, order):
    """Ops 108..113 on the menu scene emu_btlact built. Returns (a1, a3, a4, a5, ext)."""
    rng, B = c.rng, c.B
    a1 = a3 = a4 = a5 = 0
    ext = {"adj": rng.choice((0, 0, 0, 1, 2, 3, -1, -4, -5)), "g169": rng.choice((0, 1, 5, 0x1234, -1)),
           "items": items_blob(c, op == 110 or rng.random() < 0.5), "newobj": bytearray(NSIZE)}
    if op in (112, 113):
        who = rng.randrange(24)
        m = bytearray(roster[who])
        member_equip(c, m)
        roster[who] = bytes(m)
        if op == 112:
            a3 = item_pick(c) if rng.random() < 0.9 else rng.choice((0, 0x280, -1, 0x27F, 0x7FFFFFFF))
            if rng.random() < 0.2:  # a two-handed weapon beside a shield (0x411458)
                a3 = rng.choice(c.two_hand)
                m[0x4E:0x50] = s16(rng.choice(c.shields))
                m[0x50:0x52] = s16(rng.choice(c.shields))
                m[0x12C] &= ~4
                roster[who] = bytes(m)
            a4 = rng.choice((0, 0, 1, 1, 2, 3, 4)) if rng.random() < 0.92 else rng.choice((5, -1, 7))
            a5 = who if rng.random() < 0.95 else rng.choice((24, -1, 0x7F))
            a1 = rng.randrange(2)
        else:
            a3 = rng.choice((0, 0, 1, 1, 2, 3, 4)) if rng.random() < 0.9 else rng.choice((5, 31, 32, -1))
            a4 = who
        return a1, a3, a4, a5, ext
    # the menu actor: a party member (side 0), its roster entry by index and by pointer
    mk = rng.randrange(5)
    mo = act_off(mk)
    who = rng.randrange(24)
    struct.pack_into("<Q", bimg, 0x6E20, B + mo)
    bimg[mo] = 1
    struct.pack_into("<Q", bimg, mo + 8, c.ROSTER + who * c.MEMBER)
    struct.pack_into("<ii", bimg, mo + 0x10, who, 0)
    k = rng.choice((0, 0, 1, 2))
    struct.pack_into("<i", bimg, mo + 0x478, k)
    struct.pack_into("<Q", bimg, 0x6E70, c.win_base + WIDGETS)
    struct.pack_into("<Q", bimg, 0x6E50, c.win_base)
    m = bytearray(roster[who])
    m[0x30] = who if rng.random() < 0.9 else rng.randrange(24)
    member_equip(c, m)
    if op == 108:
        for j in range(13):
            o = act_off(j)
            bimg[o] = 0 if rng.random() < 0.1 else 1
            side = 0 if j < 5 else 1 if rng.random() < 0.95 else 0
            struct.pack_into("<i", bimg, o + 0x14, side)
            struct.pack_into("<i", bimg, o + 0x10, rng.randrange(24) if side == 0 else rng.randrange(c.n_mon))
            bimg[o + 0xB4] = rng.choice((0, 0, 0, 0, 0x40, 0x80, 0x20))
            struct.pack_into("<I", bimg, o + 0xB8, rng.choice((0, 0, 0, 0x400, 0x20000, 4)))
            struct.pack_into("<i", bimg, o + 4, j)
        struct.pack_into("<i", bimg, mo + 0x10, who)
        bimg[mo] = 1
        bimg[0x7DE8] = (bimg[0x7DE8] & ~4) | rng.choice((0, 0, 4))
        flags = rng.choice((1, 2, 3, 4, 8, 12, 5, 15, 0, 10, 6, 9)) | rng.choice((0, 0, 0x10, 0x20))
        struct.pack_into("<i", bimg, 0x7C50, flags)
        a3 = rng.choice((0, 0, 1, 1, 4, 4, 5, 5, 8, 9, 11, 2, -1, 3))
        roster[who] = bytes(m)
        return a1, a3, a4, a5, ext
    # 109..111: the bag (eight counted ids), its slots, the page's list, the windows' stores
    bag = [item_pick(c) for _ in range(8)]
    for j in range(8):
        items[j] = (bag[j], rng.choice((1, 1, 2, 5, 99, 0, -1)))
    if rng.random() < 0.5:  # the equipped items' counts (the "remove" slot's <= 0x62 test)
        for j, o in ((6, 0x4E), (7, 0x50)):
            hv = struct.unpack_from("<h", m, o)[0]
            if hv > 0:
                items[j] = (hv, rng.choice((0, 1, 0x62, 0x63, 99)))
    for j in range(16):
        order[j] = rng.choice(bag + [0, rng.randrange(1, 0x280)]) if rng.random() < 0.8 else 0  # (no negative slots: game data)
    kind = rng.choice((2, 2, 3, 3, 4, 5, 1, 6))
    struct.pack_into("<i", bimg, 0x6E18, kind)
    cnt = rng.choice((0, 1, 2, 3, 4, 6, 8, 12, 16, -1))
    struct.pack_into("<i", bimg, 0x6FC8, cnt)
    struct.pack_into("<i", bimg, 0x6FC4, rng.choice((2, 3)))
    for j in range(CAP):
        if kind not in (3, 4, 5) or (op == 109 and kind != 3):  # spells (109's other pages turn into page 2)
            v = rng.choice(c.magic_ids) if rng.random() < 0.8 else rng.choice((0, -1))
        else:
            v = rng.choice(bag + [item_pick(c)]) if rng.random() < 0.8 else rng.choice((0, -1, 0))
        struct.pack_into("<i", bimg, 0x6FCC + 4 * j, v)
        bimg[0x79CC + j] = rng.randrange(2)
    for w in range(1, 6):
        wb = 0x120 * w
        struct.pack_into("<Q", wins, wb, c.win_vt)  # the vtable with +0x10 / +0x58 / +0x70
        struct.pack_into("<i", wins, wb + 0xC0, rng.choice((0, 1, 2, 4, 6, 9, 14, 20)))
        struct.pack_into("<Q", wins, wb + 0xC8, c.items_p + w * CAP * 0x18)
        struct.pack_into("<i", wins, wb + 0xA8, rng.choice((2, 3, 0, 1)))
        wins[wb + 0xB8] = rng.choice((0, 1))
        struct.pack_into("<i", wins, wb + 0xBC, rng.choice((0, -2, 3)))
    bimg[0x6E14] = rng.getrandbits(8)
    bimg[0x6E2D] = rng.choice((0, 1, 1))
    ao = mo
    struct.pack_into("<I", bimg, ao + 0xC0, (struct.unpack_from("<I", bimg, ao + 0xC0)[0] & ~0x40000000) |
                     rng.choice((0, 0x40000000)))
    bimg[ao + 0xC3] = (bimg[ao + 0xC3] & ~0x40) | rng.choice((0, 0, 0x40))
    struct.pack_into("<I", bimg, ao + 0xB4, rng.choice((0, 0, 0, 8, 0x20, 0x28)))
    struct.pack_into("<i", bimg, ao + 0x38, rng.choice((0, 3, 10, 50, 999)))
    for q in range(4):  # the party's learned spells (IsUseMagic: +0x2b4 bits of member +0x30's entry)
        m[0x2B4 + rng.randrange(0x40)] = rng.getrandbits(8)
    if op == 109:
        a3 = rng.choice((1, 1, 1, 0))
        a4 = rng.choice((0, 0, 0, 1))
        # (the commands whose list fits the store: CAP items per window)
        r = rng.random()
        struct.pack_into("<i", bimg, 0x6E28, rng.choice(c.cmd_zero) if r < 0.35 else rng.choice(c.cmd_ok) if r < 0.95 else 0)
        if rng.random() < 0.6:  # sparse learned spells (MEMBER_STATUS +0x5c bits): the unlearned zeros, empty rows
            p = rng.choice((0.1, 0.3, 0.5))
            for q in range(0x20):
                m[0x5C + q] = sum(1 << b for b in range(8) if rng.random() < p)
        cmd = struct.unpack_from("<i", bimg, 0x6E28)[0]
        # the remembered entry: an id of the command's list, a hand, or anything
        kk = k
        hands = [struct.unpack_from("<h", m, o)[0] for o in (0x4E, 0x50)]
        want = rng.choice(hands + hands + [rng.choice(c.magic_ids), rng.choice(bag), 0, -1])
        if c.c20[cmd] & 1 and rng.random() < 0.5:
            want = rng.choice(bag)
        m[0x4A0 + 2 * kk:0x4A2 + 2 * kk] = s16(want)
        m[0x4A8 + kk] = rng.choice((0, 1, 1))
    elif op == 111:
        a3 = rng.choice((0, 0, 1, 1, 2, -1))
        a4 = rng.randrange(2)
    roster[who] = bytes(m)
    return a1, a3, a4, a5, ext


def prepare(c):
    """Derived pools from the booted tables (called once by install)."""
    c.weapons = [i for i in range(1, 0x280) if 1 <= c.kinds[i] <= 14 and not c.item26[i] & 1]
    c.two_hand = [i for i in range(1, 0x280) if 1 <= c.kinds[i] <= 14 and c.item26[i] & 1]
    c.shields = [i for i in range(1, 0x280) if c.kinds[i] == 16]
    c.armour = [i for i in range(1, 0x280) if 15 <= c.kinds[i] <= 23 and c.kinds[i] != 16]
    c.magic_ids = list(range(1, len(c.recs)))
    per_school = {}
    for j in range(len(c.recs)):
        per_school[c.recs[j][0x10]] = per_school.get(c.recs[j][0x10], 0) + 1
    ok = []
    for i in range(c.n_cmd):
        ub = 16 if c.c20[i] & 1 else 0
        for bit in range(1, 20):
            if (c.c20[i] >> bit) & 1:
                ub += per_school.get(bit, 0) + 3
        if ub + 6 <= CAP:
            ok.append(i)
    c.cmd_ok = ok
    # the spell commands that list the unlearned spells as 0 (+0x2c bit 3 clear)
    c.cmd_zero = [i for i in ok if c.c20[i] & ~1 and not c.c2c[i] & 8] or ok


def install(e, c, state, names):
    """The widget hooks (only while an op 108..113 runs: else the real code / older hooks)."""
    B = c.B

    def cond(addr, fn):
        def cb(uc, address, size, _):
            if state.get("op", 0) in names:
                e._ret(fn(e))
        e.uc.hook_add(UC_HOOK_CODE, cb, begin=addr, end=addr)
        e.uc.ctl_remove_cache(addr, addr + 4)

    def widx(p):
        return (p - e.r64(B + 0x6E70)) // 0x50

    def win_k(p):
        return (p - c.win_base) // 0x120

    calls = lambda: state["calls"]  # noqa: E731
    cond(e.syms["_ZN10MenuWidget8FinalizeEv"], lambda emu: (calls().append(9460 + widx(emu.arg(0))), 0)[1])
    cond(e.syms["_ZN10MenuWidget10InitializeEv"], lambda emu: (calls().append(9466 + widx(emu.arg(0))), 0)[1])

    def h_create(emu):
        w, n = emu.arg(0), emu.arg(1) & 0xFFFFFFFF
        n = n - (1 << 32) if n & 0x80000000 else n
        k = win_k(w)
        calls().extend([9430 + k, n])
        e.w32(w + 0xC0, n)
        lst = c.items_p + k * CAP * 0x18
        e.w64(w + 0xC8, lst)
        for i in range(max(0, min(n, CAP))):
            e.uc.mem_write(lst + i * 0x18, struct.pack("<BxxxiQii", 0, -1, 0, -1, -1))
        return 0
    cond(e.syms["_ZN19JobsMenuListControl6CreateEi"], h_create)

    def h_msg(emu):
        p = emu.arg(1)
        calls().extend([9440, SH(e.cstr(p).encode("latin-1")) if p else 0])
        return 0
    cond(e.syms["_ZN19JobsMenuListControl16JobsMenuListItem10SetMessageEPKc"], h_msg)
    cond(PLT_FREE, lambda emu: (calls().append(9441), 0)[1])

    def h_new(emu):
        i = state.get("newobj", 0)
        state["newobj"] = i + 1
        return c.newobj_p + i * 0xC0 if i < NSIZE // 0xC0 else 0
    cond(PLT_NEW, h_new)

    def s32(v):
        v &= 0xFFFFFFFF
        return v - (1 << 32) if v & 0x80000000 else v

    def h_button(emu):
        msg = emu.arg(4)
        mh = SH(e.cstr(msg).encode("latin-1")) if msg else 0
        sp = e.uc.reg_read(UC_ARM64_REG_SP)
        calls().extend([9450, H(emu.arg(1), emu.arg(2), emu.arg(3), mh, emu.arg(5), e.uc.reg_read(UC_ARM64_REG_X6),
                                e.uc.reg_read(UC_ARM64_REG_X7), e.r32(sp))])
        return 0
    cond(e.syms["_ZN14JobsMenuButtonC1EiiiPKciiii"], h_button)

    def h_sbar(emu):
        calls().extend([9451, H(emu.arg(1), emu.arg(2), emu.arg(3), emu.arg(4), emu.arg(5),
                                e.uc.reg_read(UC_ARM64_REG_X6), e.uc.reg_read(UC_ARM64_REG_X7))])
        e.w64(emu.arg(0), c.sb_vt)
        return 0
    cond(e.syms["_ZN17JobsMenuScrollBarC1EP8MenuItemiiiiii"], h_sbar)
    cond(e.syms["_ZN17JobsMenuEquipListC1EP6BTLACTi"],
         lambda emu: (calls().extend([9452, H(emu.arg(1), emu.arg(2))]), 0)[1])

    def h_add(emu):
        calls().extend([9500 + widx(emu.arg(0)), emu.arg(1) & 0x7FFFFFFF])
        return 0
    cond(e.syms["_ZN10MenuWidget7AddItemEP8MenuItem"], h_add)

    def h_scroll(emu):
        x, y = struct.unpack("<II", e.uc.mem_read(emu.arg(1), 8))
        calls().extend([9520 + win_k(emu.arg(0)), H(x, y)])
        return 0
    cond(e.syms["_ZN19JobsMenuListControl17SetScrollPositionER7vector2"], h_scroll)
    cond(e.syms["_ZN19JobsMenuListControl6UpdateEv"], lambda emu: (calls().extend([9510, emu.arg(0) & 0x7FFFFFFF]), 0)[1])
    # the monster records' +0 names
    mon_tab = e.r64(c.G + 0x34398)
    names_p = e.alloc(16 * c.n_mon)
    for i in range(c.n_mon):
        e.uc.mem_write(names_p + 16 * i, b"E%d\0" % i)
        e.w64(mon_tab + i * 0x50, names_p + 16 * i)
    # the windows' vtable for ops 108..111: +0x10 Initialize (emu_btlact's 870 + k hook), +0x70
    # SetScrollPosition (window 0's list overlaps the template vtable's +0x40..)
    wvt = e.alloc(0x80, bytes(0x80))
    e.w64(wvt + 0x10, c.win_fn)
    e.w64(wvt + 0x70, e.syms["_ZN19JobsMenuListControl17SetScrollPositionER7vector2"])
    c.win_vt = wvt
    vt = e.alloc(0x80, bytes(0x80))
    e.w64(vt + 0x58, e.syms["_ZN19JobsMenuListControl6UpdateEv"])
    c.sb_vt = vt
    c.items_p = e.alloc(ISIZE)
    c.newobj_p = e.alloc(NSIZE)
    c.adj_p = e.r64(0x45CA80)  # s_ListRowCountAdj (GOT)
