"""btlact_m63.py -- Milestone 63 case generators for emu_btlact.py (ops 122..126).

The battle script's attack callees (BattleScriptExec op 110 subs 0..3):
  122 BattleClass::CalcNormalMagicAttackDmg(BTLACT &, BTLACT &, bool, int) @ 0x39f9d0
      (GetCharacterParam / CalcElementPoint / CalcRevisionDmg real)
  123 BattleClass::SetNormalMagicAttack(BTLACT &, BTLACT &, bool, bool, int) @ 0x39fd44
  124 BattleClass::SetTargetNormalPhysicAttack(BTLACT &, bool)               @ 0x39f85c
      (SetNormalPhysicAttack and its callees real)
  125 BattleClass::SetTargetNormalMagicAttack(BTLACT &, bool, bool, int)     @ 0x39ff5c
  126 BattleClass::SetActionMagicAttack(BTLACT &)                            @ 0x3a1ad8
      (IsMagicHit / SetMagicDamage real)

The scene is the Milestone 45 attack scene with Milestone 51's spell fields (btlact_m51.magic_scene,
as op 87 for the two-actor ops, op 90 for the list ops); `scene` then sets the fields these functions
test. Arguments: a1 the caster (image actor), a4 the target (image actor, ops 122 / 123), a5 bit 0 /
bit 1 the two bools, a3 the power. Drawn from an eighth seeded stream (rng63).

Not generated: magic ids outside 1..510 for op 126 (GetMgcData has no bounds check; magic_scene keeps
them inside), target pointers that are not image actors (the original stores through them).
"""
import struct

import btlact_m51 as m51

OPS63 = [122] * 30 + [123] * 30 + [124] * 20 + [125] * 25 + [126] * 25
NAMES63 = {122: "CalcNormalMagicAttackDmg", 123: "SetNormalMagicAttack", 124: "SetTargetNormalPhysicAttack",
           125: "SetTargetNormalMagicAttack", 126: "SetActionMagicAttack"}
SYM63 = {122: "_ZN11BattleClass24CalcNormalMagicAttackDmgER6BTLACTS1_bi",
         123: "_ZN11BattleClass20SetNormalMagicAttackER6BTLACTS1_bbi",
         124: "_ZN11BattleClass27SetTargetNormalPhysicAttackER6BTLACTb",
         125: "_ZN11BattleClass26SetTargetNormalMagicAttackER6BTLACTbbi",
         126: "_ZN11BattleClass20SetActionMagicAttackER6BTLACT"}
RANGES63 = {"CalcNormalMagicAttackDmg": (0x39F9D0, 0x39FC94), "SetNormalMagicAttack": (0x39FD44, 0x39FF5C),
            "SetTargetNormalPhysicAttack": (0x39F85C, 0x39F99C), "SetTargetNormalMagicAttack": (0x39FF5C, 0x3A00B4),
            "SetActionMagicAttack": (0x3A1AD8, 0x3A1C4C)}
POWERS = (0, 1, 10, 50, 80, 100, 100, 150, 200, 500, 1000, 3000)


def act_off(k):
    return 0x1A8 + k * 0x840


def scene(c, op, bimg, roster, a1, items_out, order_out):
    """Ops 122..126 on the attack scene. Returns (a3, a4, a5, mover)."""
    rng, B = c.rng, c.B
    a3, a4, a5, mover = m51.magic_scene(c, 87 if op in (122, 123) else 90, bimg, roster, a1, items_out, order_out)
    a3 = rng.choice(POWERS) if rng.random() < 0.85 else rng.choice((rng.getrandbits(16), -5, 0x7FFF))
    a5 = rng.randrange(4)
    if op in (122, 123):
        a4 = rng.randrange(13)
        if rng.random() < 0.6:  # opposite sides (the target's cuts run)
            struct.pack_into("<i", bimg, act_off(a4) + 0x14, 1 - min(1, struct.unpack_from("<i", bimg, act_off(a1) + 0x14)[0]))
    for k in range(13):
        o = act_off(k)
        bimg[o + 0x630] = rng.choice((0, 0, 1))
        bimg[o + 0x631] = 1 if rng.random() < 0.05 else 0
        bimg[o + 0x154] = 1 if rng.random() < 0.05 else 0
        struct.pack_into("<i", bimg, o + 0x158, rng.choice((0, 100, -300, 9999)))
        struct.pack_into("<i", bimg, o + 0x28, rng.choice((1, 10, 50, 99)))
        struct.pack_into("<ii", bimg, o + 0x44, rng.choice((0, 5, 30, 99, 200)), rng.choice((0, 5, 30, 99, 200)))
        struct.pack_into("<i", bimg, o + 0x60, rng.choice((0, 10, 100, 254, 255, 400, -3)))
        struct.pack_into("<i", bimg, o + 0xA8, rng.choice((100, 100, 100, 0, 50, 200)))
        el = rng.choice((0, 0, 1 << rng.randrange(9), 0x100, 0x101, rng.getrandbits(9)))
        struct.pack_into("<ii", bimg, o + 0xAC, el, rng.choice((0, 0, 1 << rng.randrange(8), rng.getrandbits(8))))
        struct.pack_into("<ii", bimg, o + 0x84, rng.choice((0, 0, 0x80, 1, 2, rng.getrandbits(8))),
                         rng.choice((0, 0, 1, 2, rng.getrandbits(8))))
        for off in (0x70, 0x74, 0x78, 0x7C):  # weak / resist / immune / absorb
            struct.pack_into("<I", bimg, o + off, rng.getrandbits(9) if rng.random() < 0.2 else 0)
        struct.pack_into("<ii", bimg, o + 0x14C, rng.choice((0x20, 0x20, 0x10, 0x40, 0x65, 0x80)),
                         rng.choice((100, 100, 50, 200, 0)))
        bimg[o + 0xB9] = rng.choice((0, 0, 0, 4, 8, 0x40, bimg[o + 0xB9]))
        bimg[o + 0xBA] = rng.choice((0, 0, 8, bimg[o + 0xBA]))
        bimg[o + 0xC3] = rng.choice((0, 0, 2, bimg[o + 0xC3]))
        c0 = struct.unpack_from("<I", bimg, o + 0xC0)[0]
        c0 |= rng.choice((0, 0, 0, 0x40, 0x2000, 0x4000))
        struct.pack_into("<I", bimg, o + 0xC0, c0)
        struct.pack_into("<i", bimg, o + 0xC8, rng.choice((0, 0, -5000, 9000, -1, 400, 60000)))
        struct.pack_into("<i", bimg, o + 0x200, rng.choice((0, 50, 100, 150)))
        struct.pack_into("<I", bimg, o + 0x1A4, rng.choice((0, 0, 1, 0x80, rng.getrandbits(16))))
    bimg[0x7DF2] = rng.choice((0, 1, 1, 3, bimg[0x7DF2]))
    if op in (124, 125, 126) and rng.random() < 0.15:
        struct.pack_into("<i", bimg, 0x7F08, rng.choice((0, -1)))  # no targets
    return a3, a4, a5, mover


def call(e, op, B, ACT, a1, extra):
    a3, a4, a5 = extra
    src = B + 0x1A8 + a1 * ACT
    if op == 122:
        return e.call(SYM63[op], B, src, B + 0x1A8 + a4 * ACT, a5 & 1, a3 & 0xFFFFFFFF) & 0xFFFFFFFF
    if op == 123:
        e.call(SYM63[op], B, src, B + 0x1A8 + a4 * ACT, a5 & 1, (a5 >> 1) & 1, a3 & 0xFFFFFFFF)
    elif op == 124:
        e.call(SYM63[op], B, src, a5 & 1)
    elif op == 125:
        e.call(SYM63[op], B, src, a5 & 1, (a5 >> 1) & 1, a3 & 0xFFFFFFFF)
    else:
        e.call(SYM63[op], B, src)
    return 0
