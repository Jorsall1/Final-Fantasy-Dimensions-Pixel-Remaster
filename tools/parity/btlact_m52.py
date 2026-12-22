"""btlact_m52.py -- Milestone 52 case generators for emu_btlact.py (ops 94..104).

The remaining ChrActionExec handlers (Hooks::ChrAction retired):
   94 BattleClass::ChrActionPlayMagicEffect @ 0x3a7018 (PlayTargetMagicEffect / SetStatusPal hooks)
   95 BattleClass::ChrActionProtection      @ 0x3a7358
   96 BattleClass::ChrActionRibra           @ 0x3a7538 (GetSystemMessage "M<id>", the "%d/%d" _sprintf)
   97 BattleClass::EneActionTransform       @ 0x3a7d4c (palette / CopyAnimeData hooks)
   98 BattleClass::EneActionReturn          @ 0x3a7f38
   99 BattleClass::EneActionDead            @ 0x3a806c (part palettes / particles / sound)
  100 BattleClass::EneActionBossDead        @ 0x3a83d8 (EffectPlay, Rand in the particle loop)
  101 BattleClass::EneActionZanntetuDead    @ 0x3a8964
  102 BattleClass::EneActionSwap            @ 0x3a8c2c
  103 BattleClass::ActionMyExprosion        @ 0x3a9000 (SetAtkTargetBuf real)
  104 BattleClass::ActionChainExprosion     @ 0x3a91b4 (SetPlayAction / SetStartAction on the stack copy)

The scene is the Milestone 45 attack scene (13 image battlers) built by emu_btlact;
`scene` then sets the handler's fields, the sprite objects' parts (+0x98 / +0xa0)
and BossDead's effect object. Drawn from a fourth seeded stream (rng52).
"""
import struct

OPS52 = [94] * 30 + [95] * 20 + [96] * 25 + [97] * 25 + [98] * 15 + [99] * 20 + [100] * 45 + [101] * 15 + \
    [102] * 30 + [103] * 20 + [104] * 25
NAMES52 = {94: "ChrActionPlayMagicEffect", 95: "ChrActionProtection", 96: "ChrActionRibra",
           97: "EneActionTransform", 98: "EneActionReturn", 99: "EneActionDead", 100: "EneActionBossDead",
           101: "EneActionZanntetuDead", 102: "EneActionSwap", 103: "ActionMyExprosion",
           104: "ActionChainExprosion"}
SYM52 = {op: "_ZN11BattleClass%d%sER6BTLACT" % (len(n), n) for op, n in NAMES52.items()}
RANGES52 = {"ChrActionPlayMagicEffect": (0x3A7018, 0x3A7358), "ChrActionProtection": (0x3A7358, 0x3A7538),
            "ChrActionRibra": (0x3A7538, 0x3A7888), "EneActionTransform": (0x3A7D4C, 0x3A7F38),
            "EneActionReturn": (0x3A7F38, 0x3A806C), "EneActionDead": (0x3A806C, 0x3A83D8),
            "EneActionBossDead": (0x3A83D8, 0x3A8964), "EneActionZanntetuDead": (0x3A8964, 0x3A8C2C),
            "EneActionSwap": (0x3A8C2C, 0x3A9000), "ActionMyExprosion": (0x3A9000, 0x3A91B4),
            "ActionChainExprosion": (0x3A91B4, 0x3A9584)}
# The handler's step (+0x510 of the current entry), per op.
STEPS = {94: (0, 0, 0, 0, 1, 1, 1, 100, 100, 100, 101, 7),
         95: (0, 0, 0, 1, 1, 2, 2, 5),
         96: (0, 0, 0, 0, 1, 1, 1, 1, 1, 3),
         97: (0, 0, 1, 1, 1, 1, 1, 100, 100, 7),
         98: (0, 0, 1, 1, 2, 2, 4),
         99: (0, 0, 0, 0, 100, 100, 3),
         100: (0, 0, 1, 1, 1, 2, 2, 2, 2, 2, 2, 3, 3, 3, 4, 4, 4, 5),
         101: (0, 0, 0, 1, 1, 2),
         102: (0, 1, 1, 1, 1, 1, 100, 100, 100, 2),
         103: (0, 0, 0, 1, 1, 2),
         104: (0, 0, 1, 1, 1, 1, 2)}
OBJ = 0x200
PSIZE = 0x1A0  # the sprite parts: four pointers, then four 0x60-byte part records
PARTS = ((3, 32, 48), (7, 16, 40), (11, 8, 8), (19, 64, 24))  # (palette +0x58, texture +0x38, +0x3c)


def parts_blob(base):
    """The parts region at `base`: [k] -> base + 0x20 + k * 0x60."""
    b = bytearray(PSIZE)
    for k, (pal, w, h) in enumerate(PARTS):
        p = 0x20 + k * 0x60
        struct.pack_into("<Q", b, 8 * k, base + p)
        struct.pack_into("<ii", b, p + 0x38, w, h)
        struct.pack_into("<i", b, p + 0x58, pal)
    return bytes(b)


class Ctx:
    """What the generators need from emu_btlact (set by emu_btlact.run)."""
    rng = None
    n_magic = 0
    recs = ()
    B = 0
    ACT = 0x840
    parts_p = 0
    boss_efc = 0


def act_off(k):
    return 0x1A8 + k * 0x840


def synth_magic(c, base):
    """A magic record with the flash / effect forms ChrActionPlayMagicEffect tests."""
    rng = c.rng
    m = bytearray(base)
    m[0x10] = rng.choice((3, 3, 1, 2, 0x11, m[0x10]))
    m[0x52] = rng.choice((0, 0, 1, 5, 27))
    m[0x53] = rng.choice((0, 1, 9, 27, rng.randrange(1, 28)))
    m[0x54] = rng.choice((0, 1, 2, 2, 3))
    m[0x55] = rng.choice((0, 1, 5, 30))
    struct.pack_into("<H", m, 0x56, rng.choice((0, 1, 0x200, 0x201, 0x200, rng.randrange(0x10000) & 0x3FF)))
    return bytes(m)


def scene(c, op, bimg, objs, roster, a1, party_slots):
    """The handler's fields on the attack scene. Returns (a1, mover, efc_list, boss_frame)."""
    rng, B, ACT = c.rng, c.B, c.ACT
    mover = (-1, bytes(0x58))
    if op in (97, 98, 99, 100, 101) and rng.random() < 0.8:  # the enemy handlers: an enemy actor
        a1 = rng.randrange(5, 13)
    o1 = act_off(a1)
    bimg[o1] = 1
    j = struct.unpack_from("<i", bimg, o1 + 0x608)[0]
    eo = o1 + 32 * j
    struct.pack_into("<i", bimg, eo + 0x510, rng.choice(STEPS[op]))
    for f in (0x514, 0x518, 0x51C, 0x520):
        struct.pack_into("<i", bimg, eo + f, rng.choice((0, 0, 1, 1, 2, 3, -1, rng.randrange(-3, 12))))
    for k in range(13):
        o = act_off(k)
        bimg[o + 0x628] = rng.randrange(2)
        bimg[o + 0x83C] = rng.randrange(2)
        struct.pack_into("<i", bimg, o + 0x46C, rng.randrange(1, c.n_magic))
        struct.pack_into("<i", bimg, o + 0x830, rng.choice((0, 1, 1, -1, 2)))
        struct.pack_into("<Q", bimg, o + 0x188, 0)
    # the sprite objects: parts, home / position floats
    for k in range(13):
        b = k * OBJ
        struct.pack_into("<Q", objs, b + 0x98, c.parts_p)
        struct.pack_into("<i", objs, b + 0xA0, rng.choice((0, 0, 1, 2, 4)))
        struct.pack_into("<ff", objs, b + 0x1C, float(rng.randrange(-50, 700)) + rng.choice((0.0, 0.5, -0.25)),
                         float(rng.randrange(-50, 400)))
        objs[b + 0x8E] = rng.randrange(2)
    # the +0x7ea0 list (ChrActionPlayMagicEffect, Ribra)
    n = rng.choice((0, 1, 1, 2, 3))
    struct.pack_into("<i", bimg, 0x7E9C, n)
    for k in range(max(1, n)):  # (+0x7ea0[0] valid: Ribra's step 1 reads it whatever the count)
        struct.pack_into("<Q", bimg, 0x7EA0 + 8 * k, B + 0x1A8 + rng.randrange(13) * ACT)
    for k in range(13):
        o = act_off(k)
        struct.pack_into("<I", bimg, o + 0xBC, rng.choice((0, 0, 1, 1, 0x10, 0x200, 0x11, 0x4000001, 0x40000,
                                                           struct.unpack_from("<I", bimg, o + 0xBC)[0])))
    efc_list = [rng.choice((-1, 0, 1, 1, 1)) for _ in range(40)]
    frame = 0.0
    if op == 94:
        mid = struct.unpack_from("<i", bimg, o1 + 0x46C)[0]
        if rng.random() < 0.8:
            mover = (mid, synth_magic(c, c.recs[mid]))
        if rng.random() < 0.15:
            struct.pack_into("<I", bimg, o1 + 0xB8, struct.unpack_from("<I", bimg, o1 + 0xB8)[0] | 0x80000000)
        struct.pack_into("<I", bimg, 0x50, rng.choice((0, 2, 3, 0x33, rng.getrandbits(32))))
        struct.pack_into("<iiii", bimg, 0x5C, rng.choice((0, 5, 200)), rng.choice((0, 7, 300)),
                         rng.choice((0, 9)), rng.choice((0, 4, 100)))
        for f in range(0xE4, 0x11C, 4):
            struct.pack_into("<I", bimg, f, rng.choice((0, 0, 1, rng.getrandbits(32))))
    elif op == 95:
        struct.pack_into("<Q", bimg, o1 + 0x4E8, B + 0x1A8 + rng.randrange(13) * ACT)
        struct.pack_into("<Q", bimg, o1 + 0x4E0, 0 if rng.random() < 0.4 else B + 0x1A8 + rng.randrange(13) * ACT)
        struct.pack_into("<i", bimg, o1 + 0xA0, rng.choice((0, 1, 2)))
        bimg[o1 + 0x506] = rng.randrange(2)
    elif op == 96:
        for k in range(13):
            o = act_off(k)
            struct.pack_into("<i", bimg, o + 0xA4, rng.choice((0, 0, 0, 1, 4)))
            struct.pack_into("<ii", bimg, o + 0x2C, rng.choice((1, 99, 9999, 120000)), rng.choice((0, 1, 50, 9999, -3)))
            struct.pack_into("<I", bimg, o + 0x70, rng.choice((0, 0, 1, 0x100, 0x1FF, 0x24, rng.getrandbits(9))))
        struct.pack_into("<i", bimg, eo + 0x514, rng.choice((0, 0, 1, 3, 5, 8, 9, 10, -2)))
        struct.pack_into("<i", bimg, 0x7DE4, rng.choice((1, 2, 4, 16, -3)))
    elif op == 97:
        struct.pack_into("<i", bimg, o1 + 0xA4, rng.choice((0, 0, 4)))
    elif op in (99, 100, 101):
        bimg[o1 + 0xBE] = rng.choice((0, 4, 4, 0xFF, 0))
        if op == 100:
            struct.pack_into("<Q", bimg, 0x48, 0 if rng.random() < 0.3 else c.boss_efc)
            frame = rng.choice((0.0, 50.0, 119.5, 120.0, 121.0, 300.0))
            b = a1 * OBJ
            struct.pack_into("<ff", objs, b + 0x64, rng.choice((0.0, 40.0, 100.0, 333.0, 1000.0)), 64.0)
            struct.pack_into("<ffff", objs, b + 0xAC, rng.choice((0.0, 4.0, 10.5)),
                             rng.choice((0.0, -5.0, 16.0, 47.0, 100.0)), rng.choice((0.0, 3.0, 8.0, 70.5)),
                             rng.choice((0.0, 1.0)))
            struct.pack_into("<f", objs, b + 0xC4, rng.choice((0.0, 2.0, -7.0)))
            struct.pack_into("<i", bimg, eo + 0x514, rng.choice((0, 0, 1, 2, 4, 8, 9, -1, 12, 61)))
    elif op == 102:
        side_bit = rng.randrange(2)
        struct.pack_into("<I", bimg, o1 + 0xBC, (struct.unpack_from("<I", bimg, o1 + 0xBC)[0] & ~0x4000000)
                         | (side_bit << 26))
        for k in range(5, 13):
            o = act_off(k)
            bimg[o] = 0 if rng.random() < 0.15 else 1
            bc = struct.unpack_from("<I", bimg, o + 0xBC)[0] & ~0x4000000
            struct.pack_into("<I", bimg, o + 0xBC, bc | (rng.randrange(2) << 26))
            bimg[o + 0xB4] = rng.choice((0, 0x80, 0x80, 0x40))
            struct.pack_into("<i", bimg, o + 0x14, rng.choice((1, 1, 1, 0)))
            struct.pack_into("<ii", bimg, o + 0x2C, rng.choice((1, 8, 80, 999)), rng.choice((0, 1, 9, 500)))
        struct.pack_into("<i", bimg, 0x7E00, rng.choice((0, 1, 3, 8)))
    elif op == 104:
        for k in range(13):
            o = act_off(k)
            bimg[o + 0x504] = rng.randrange(2)
            bimg[o + 0x506] = rng.randrange(2)
            bimg[o + 0xB4] = rng.choice((0, 0, 0x80, bimg[o + 0xB4]))
            bimg[o + 0xE0] = rng.choice((0, 0, 0x80, bimg[o + 0xE0]))
            if k != a1:  # (a1's entry already holds the step)
                struct.pack_into("<i", bimg, o + 0x608, rng.choice((0, 0, 1, 2)))
        for k in range(13):
            struct.pack_into("<i", bimg, 0x8138 + 4 * k, -1 if rng.random() < 0.6 else rng.randrange(13))
        if rng.random() < 0.1:  # a full queue
            for k in range(13):
                struct.pack_into("<i", bimg, 0x8138 + 4 * k, 20 + k)
    return a1, mover, efc_list, frame
