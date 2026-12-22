"""btlact_m51.py -- Milestone 51 case generators for emu_btlact.py (ops 84..93).

The spell / item action and its targeting:
  84 BattleClass::IsMagicUse            @ 0x38bf10
  85 BattleClass::CalcMagicUseLostValue @ 0x39d394 (GetMagicUseLostValue real)
  86 GameClass::AddItem                 @ 0x3e3188
  87 BattleClass::IsMagicHit            @ 0x3a01f0 (GetCharacterParam real)
  88 BattleClass::CheckRefrec           @ 0x3a00b4 (SetRandomTarget real)
  89 BattleClass::SetMagicHit           @ 0x3a1080
  90 BattleClass::SetTargetMagicDamage  @ 0x3a11b0 (SetMagicDamage real)
  91 BattleClass::SetMagicTarget        @ 0x3a4078 (SetTarget / SetAtkTargetBuf real)
  92 BattleClass::ChrActionMagic        @ 0x3a62dc
  93 BattleClass::ChrActionMagicUse     @ 0x3a6a34

The scene is the Milestone 45 attack scene (13 image battlers, a target list
in +0x7f08 / +0x7f10 / +0x7f80) built by emu_btlact; `magic_scene` then sets
the spell fields. Kept out of emu_btlact.py so that file stops growing.
"""
import struct

OPS51 = [84] * 10 + [85] * 10 + [86] * 15 + [87] * 25 + [88] * 20 + [89] * 25 + [90] * 25 + [91] * 30 + \
    [92] * 80 + [93] * 70
NAMES51 = {84: "IsMagicUse", 85: "CalcMagicUseLostValue", 86: "AddItem", 87: "IsMagicHit", 88: "CheckRefrec",
           89: "SetMagicHit", 90: "SetTargetMagicDamage", 91: "SetMagicTarget", 92: "ChrActionMagic",
           93: "ChrActionMagicUse"}
SYM51 = {84: "_ZN11BattleClass10IsMagicUseER6BTLACTi",
         85: "_ZN11BattleClass21CalcMagicUseLostValueER6BTLACTR8MGC_DATA",
         86: "_ZN9GameClass7AddItemEii",
         87: "_ZN11BattleClass10IsMagicHitER6BTLACTS1_b",
         88: "_ZN11BattleClass11CheckRefrecER6BTLACTS1_",
         89: "_ZN11BattleClass11SetMagicHitER6BTLACT",
         90: "_ZN11BattleClass20SetTargetMagicDamageER6BTLACT",
         91: "_ZN11BattleClass14SetMagicTargetER6BTLACTR8MGC_DATA",
         92: "_ZN11BattleClass14ChrActionMagicER6BTLACT",
         93: "_ZN11BattleClass17ChrActionMagicUseER6BTLACT"}
RANGES51 = {"IsMagicUse": (0x38BF10, 0x38BF80), "CalcMagicUseLostValue": (0x39D394, 0x39D3F0),
            "AddItem": (0x3E3188, 0x3E3268), "IsMagicHit": (0x3A01F0, 0x3A03C4),
            "CheckRefrec": (0x3A00B4, 0x3A01F0), "SetMagicHit": (0x3A1080, 0x3A1158),
            "SetTargetMagicDamage": (0x3A11B0, 0x3A1314), "SetMagicTarget": (0x3A4078, 0x3A4304),
            "ChrActionMagic": (0x3A62DC, 0x3A6A34), "ChrActionMagicUse": (0x3A6A34, 0x3A7018)}
# ChrActionMagic's steps (+0x510 of the current entry) and ChrActionMagicUse's.
STEPS = {92: (0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 2, 2, 2, 100, 100, 101, 101, 400, 400, 500, 7, 600),
         93: (0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 100, 100, 200, 200, 201, 201, 9)}


class Ctx:
    """What the generators need from emu_btlact (set by emu_btlact.run)."""
    rng = None
    n_magic = 0
    recs = ()
    B = 0
    ACT = 0x840
    item_ids = ()
    kind19 = ()
    bits = None


def act_off(k):
    return 0x1A8 + k * 0x840


def synth_magic(c, base):
    """A magic record covering the forms the action code tests."""
    rng = c.rng
    m = bytearray(base)
    m[0x10] = rng.choice((0, 1, 2, 3, 4, 0x10, 0x11, 0x12, 16, 17, rng.randrange(256)))
    m[0x18] = rng.choice((0, 1, 2, 3))
    m[0x19] = rng.choice((0, 1, 5, 30, 99, 255))
    m[0x1A] = rng.choice((0, 50, 100, 150, 255))
    struct.pack_into("<h", m, 0x1E, rng.choice((100, 100, 50, 0, 200, -10)))
    m[0x20] = rng.choice((0, 8, 0x20, 0x40, 0x60, 0x68, rng.randrange(256)))
    struct.pack_into("<h", m, 0x28, rng.choice((0, 0, 1, 2, 3, 5)))
    struct.pack_into("<h", m, 0x34, rng.choice((0, 0, 1, 2, 5, 5, 6, 6, 9, 10, 11, 12, 13, 13, 14)))
    struct.pack_into("<h", m, 0x36, rng.choice((0, 0, 0, 0, 3, -1)))
    m[0x3E] = rng.choice((0, 1, 2, 2, 3))
    struct.pack_into("<H", m, 0x40, rng.choice((0, 0x40, 0x80, 0xC0, 0x20, 0x60, 0xE0, rng.randrange(0x10000))))
    struct.pack_into("<H", m, 0x42, rng.choice((0, 1, 1, 4, 8, 0x80, 0x200, 0x200, 0x201, 0x81, 0x400,
                                                rng.randrange(0x10000))))
    struct.pack_into("<h", m, 0x4C, rng.choice((0, 0, 1, 2, 5, -3)))
    m[0x51] = rng.randrange(8)
    return bytes(m)


def magic_scene(c, op, bimg, roster, a1, items_out, order_out):
    """Spell fields on the attack scene. Returns (a3, a4, a5, mover)."""
    rng, B = c.rng, c.B
    n_magic = c.n_magic
    mover = (-1, bytes(0x58))
    for k in range(13):
        o = act_off(k)
        struct.pack_into("<i", bimg, o + 0x28, rng.choice((1, 10, 50, 99)))
        struct.pack_into("<i", bimg, o + 0x38, rng.choice((0, 3, 30, 200, 999)))
        struct.pack_into("<i", bimg, o + 0x34, 999)
        struct.pack_into("<i", bimg, o + 0x64, rng.choice((0, 10, 50, 120, 300)))
        struct.pack_into("<i", bimg, o + 0xA4, rng.choice((0, 0, 0, 1, 4)))
        struct.pack_into("<i", bimg, o + 0x13C, rng.choice((100, 100, 50, 0, 250)))
        kind = rng.choice((0, 1, 1, 1, 1, 2, 2, 3, 4))
        struct.pack_into("<i", bimg, o + 0x468, kind)
        if kind in (2, 3, 4):
            iid = rng.choice(c.item_ids) if rng.random() < 0.9 else rng.choice((0x280, 0x2FF, 0))
        else:
            iid = rng.choice((rng.randrange(1, n_magic), rng.randrange(1, n_magic), 0, -1))
        struct.pack_into("<ii", bimg, o + 0x46C, iid, rng.randrange(0, 0x280))
        c0 = struct.unpack_from("<I", bimg, o + 0xC0)[0]
        c0 |= rng.choice((0, 0, 0, 0x2000, 0x4000, 0x8000000))
        struct.pack_into("<I", bimg, o + 0xC0, c0 & 0xFFFFFFFF)
        bimg[o + 0xB9] = rng.choice((0, 0, 0, 0x10, 0x20, bimg[o + 0xB9]))
        bimg[o + 0x628] = rng.randrange(2)
        bimg[o + 0x62C] = rng.randrange(2)
        bimg[o + 0x83C] = rng.randrange(2)
        struct.pack_into("<i", bimg, o + 0x17C, rng.randrange(4))
        struct.pack_into("<iii", bimg, o + 0x190, 0, rng.choice((0, 1, 2)), 0)
        # +0x418 a command id (ChrActionMagic reads its record +0x18 / +0x20)
        struct.pack_into("<i", bimg, o + 0x418, rng.randrange(50))
        if op in (92, 93):
            j = struct.unpack_from("<i", bimg, o + 0x608)[0]
            if k == a1:
                struct.pack_into("<i", bimg, o + 0x510 + 32 * j, rng.choice(STEPS[op]))
    o1 = act_off(a1)
    bimg[o1] = 1
    if rng.random() < 0.15:  # a monster caster
        struct.pack_into("<i", bimg, o1 + 0x14, 1)
    mid = struct.unpack_from("<i", bimg, o1 + 0x46C)[0]
    if op != 92:  # a spell (+0x468 0 / 1)
        struct.pack_into("<i", bimg, o1 + 0x468, rng.choice((0, 1, 1, 1)))
        if not 0 < mid < n_magic:  # (ChrActionMagicUse also gets no spell: it ends at once)
            mid = rng.choice((0, -1)) if op == 93 and rng.random() < 0.1 else rng.randrange(1, n_magic)
            struct.pack_into("<i", bimg, o1 + 0x46C, mid)
    if op == 92:
        # Step 2 runs on the spell steps 0 / 1 left in +0x46c (an item's +0x1c / +0x22 /
        # +0x24 magic), and step 1 needs a spell when +0x468 < 2: no id outside the table.
        j = struct.unpack_from("<i", bimg, o1 + 0x608)[0]
        st = struct.unpack_from("<i", bimg, o1 + 0x510 + 32 * j)[0]
        kind = struct.unpack_from("<i", bimg, o1 + 0x468)[0]
        if not 0 < mid < n_magic and (st == 2 or (st == 1 and kind < 2)):
            mid = rng.randrange(1, n_magic)
            struct.pack_into("<i", bimg, o1 + 0x46C, mid)
    if op in (85, 87, 88, 89, 90, 91, 93) or (op == 92 and struct.unpack_from("<i", bimg, o1 + 0x468)[0] < 2):
        if 0 < mid < n_magic and rng.random() < 0.6:
            mover = (mid, synth_magic(c, c.recs[mid]))
    # BattleClass state
    struct.pack_into("<i", bimg, 0x81C0, rng.choice((-1, -1, 0, 3)))
    struct.pack_into("<I", bimg, 0x6DFC, rng.choice((2, 2, 2, 1)))
    bimg[0x7DED] = rng.choice((0, 0, 4, bimg[0x7DED]))
    struct.pack_into("<I", bimg, 0x7DF0, c.bits(0.1) | rng.choice((0, 0, 0x200, 2, 0x20000)))
    bimg[0x7DF2] = rng.choice((0, 2, bimg[0x7DF2]))
    struct.pack_into("<I", bimg, 0x7DF4, c.bits(0.1))
    struct.pack_into("<i", bimg, 0x7DF8, rng.choice((0, 3, 7, 12)))
    struct.pack_into("<i", bimg, 0x7DE4, rng.choice((1, 2, 4, 16, -3)))
    struct.pack_into("<i", bimg, 0x7E98, rng.choice((0, 0, 2, 4, 6, 1)))
    bimg[0x6E7C] = rng.randrange(2)
    bimg[0x7C6C] = rng.randrange(2)
    for side in range(3):  # the field revisions (+0x11c + 24 * side)
        struct.pack_into("<i", bimg, 0x11C + 24 * side, rng.choice((0, 0, 10, -20, 50)))
    # the reflect-all form: a +0xb8 bit 28 actor
    if rng.random() < 0.3:
        t = rng.randrange(13)
        to = act_off(t)
        struct.pack_into("<I", bimg, to + 0xB8, 0x10000000 | rng.choice((0, 0, 0x400)))
        bimg[to + 0xB4] &= 0x3F
        bimg[to] = 1
    # reflect: targets with +0xb8 bit 5
    for k in range(13):
        if rng.random() < 0.15:
            to = act_off(k)
            struct.pack_into("<I", bimg, to + 0xB8, struct.unpack_from("<I", bimg, to + 0xB8)[0] | 0x20)
    if op in (89, 90, 92, 93) and rng.random() < 0.5:  # hit / reflect marks on the listed targets
        n = struct.unpack_from("<i", bimg, 0x7F08)[0]
        for k in range(max(0, n)):
            for base in (0x7F10, 0x7F80):
                p = struct.unpack_from("<Q", bimg, base + 8 * k)[0]
                to = p - B
                if 0x1A8 <= to < 0x1A8 + 13 * 0x840:
                    bimg[to + 0xBC] = (bimg[to + 0xBC] & 0xF8) | rng.choice((0, 1, 1, 2, 4, 5))
    # the bag: eight (id, count) pairs, sixteen slots
    caster_item = struct.unpack_from("<i", bimg, o1 + 0x46C if struct.unpack_from("<i", bimg, o1 + 0x468)[0] in (2, 3, 4)
                                     else o1 + 0x470)[0]
    ids = [caster_item if 0 <= caster_item < 0x280 else 1] + [rng.choice(c.item_ids) for _ in range(7)]
    items_out[:] = [(i, rng.choice((0, 0, 1, 5, 99))) for i in ids]
    order_out[:] = [rng.choice(ids + [0, 0, 0]) for _ in range(16)]
    if op in (84, 92) and rng.random() < 0.4:  # +0xb4 bit 3 (the school-bit test)
        bimg[o1 + 0xB4] = (bimg[o1 + 0xB4] | 8) & rng.choice((0xFF, 0xDF))
    if op == 93 and rng.random() < 0.5:  # fallen enemies (+0xb4 bit 7) the +0x34 == 12 form revives (+0xbf bit 2)
        for k in range(5, 13):
            if rng.random() < 0.5:
                to = act_off(k)
                bimg[to] = 1
                bimg[to + 0xB4] |= 0x80
                bimg[to + 0xBF] |= rng.choice((4, 4, 0))
    a3 = a4 = a5 = 0
    if op in (84, 85, 91):
        a3 = mid if mid > 0 else rng.randrange(1, n_magic)
        if op != 91 and mover[0] != a3 and rng.random() < 0.5:
            mover = (a3, synth_magic(c, c.recs[a3]))
    if op == 86:
        a3 = rng.choice(list(c.item_ids[:40]) + list(c.kind19[:4]) + [ids[0]] * 6)
        a4 = rng.choice((-1, -1, 1, 1, -5, 50, 99, -99, 200, 0))
        items_out[0] = (a3 if 0 <= a3 < 0x280 else 1, rng.choice((0, 0, 1, 5, 98, 99)))
        if rng.random() < 0.3:
            order_out[:] = [rng.choice(ids) or 1 for _ in range(16)]
    if op in (87, 88):
        a4 = rng.randrange(13)
        a5 = rng.randrange(2)
        if rng.random() < 0.5:  # opposite sides (the hit roll runs)
            struct.pack_into("<i", bimg, act_off(a4) + 0x14, 1 - min(1, struct.unpack_from("<i", bimg, o1 + 0x14)[0]))
    if op in (92, 93) and rng.random() < 0.3:  # the caster's hands hold its item
        m = bytearray(roster[a1 % 24])
        m[0x4E:0x50] = struct.pack("<h", caster_item if rng.random() < 0.5 else 0)
        roster[a1 % 24] = bytes(m)
    return a3, a4, a5, mover
