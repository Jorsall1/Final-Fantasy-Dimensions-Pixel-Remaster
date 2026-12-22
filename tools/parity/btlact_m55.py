"""btlact_m55.py -- Milestone 55 case generators and hooks for emu_btlact.py (ops 114..121).

The menu pages' per-frame logic:
  114 BattleClass::SetBtlPlayerCommand()         @ 0x393e9c (widgets / list store hooks)
  115 BattleClass::BattleMenuMain()              @ 0x39410c (StartSelectCommand / EndBattleMenu /
                                                             StartBattleMenu / AddMenuQueue real)
  116 BattleClass::BattleMenuSkill()             @ 0x3949d8 (CheckBattleMenuSkill / StartSelectTarget real)
  117 BattleClass::BattleMenuItem()              @ 0x394f34 (SelectItem / StartBattleMenuEquipChange real)
  118 BattleClass::BattleMenuEquipChange()       @ 0x3954bc (MenuClass::Equip / SetMemberEquipStatus /
                                                             StartBattleMenuSkill real)
  119 BattleClass::IsMenuQueueSetting(BTLACT &)  @ 0x395cb0
  120 BattleClass::SelectItem(BTLACT &, int, b)  @ 0x395efc
  121 MenuClass::Equip(int, int, int)            @ 0x404c94

The ops run on the Milestone 54 menu scene (btlact_m54.scene: the menu actor, the windows'
item store, operator new's slots) and its widget hooks. New hooks (codes as in
btlact_cases.cpp): 9530 + k then idx MenuWidget::GetItem (the list window k for idx 3 / 4, the
scroll bar object for idx 8; 0 when the case's `gi` is set), 9424 MtxTouchPanel::
GetStartPosition (x / 2, y / 2 from the effect list), 9453 then an argument hash the
JobsMenuMoveButton constructor. The ext adds s32 gi, u64 the scroll bar object, s32 MenuClass
+0x2b4 (compared after the op). Drawn from a seventh seeded stream (rng55).
"""
import struct

from unicorn import UC_HOOK_CODE
from unicorn.arm64_const import UC_ARM64_REG_S0, UC_ARM64_REG_S1

import btlact_m54 as m54

OPS55 = [114] * 15 + [115] * 90 + [116] * 55 + [117] * 60 + [118] * 70 + [119] * 10 + [120] * 35 + [121] * 35
NAMES55 = {114: "SetBtlPlayerCommand", 115: "BattleMenuMain", 116: "BattleMenuSkill", 117: "BattleMenuItem",
           118: "BattleMenuEquipChange", 119: "IsMenuQueueSetting", 120: "SelectItem", 121: "MenuEquip"}
SYM55 = {114: "_ZN11BattleClass19SetBtlPlayerCommandEv", 115: "_ZN11BattleClass14BattleMenuMainEv",
         116: "_ZN11BattleClass15BattleMenuSkillEv", 117: "_ZN11BattleClass14BattleMenuItemEv",
         118: "_ZN11BattleClass21BattleMenuEquipChangeEv", 119: "_ZN11BattleClass18IsMenuQueueSettingER6BTLACT",
         120: "_ZN11BattleClass10SelectItemER6BTLACTib", 121: "_ZN9MenuClass5EquipEiii"}
RANGES55 = {"SetBtlPlayerCommand": (0x393E9C, 0x3940E8), "BattleMenuMain": (0x39410C, 0x3949D8),
            "BattleMenuSkill": (0x3949D8, 0x394F34), "BattleMenuItem": (0x394F34, 0x3954BC),
            "BattleMenuEquipChange": (0x3954BC, 0x3959A4), "IsMenuQueueSetting": (0x395CB0, 0x395E2C),
            "SelectItem": (0x395EFC, 0x396040), "MenuEquip": (0x404C94, 0x404E94)}
MENU = 0x34460      # MenuClass inside GameClass
BAGFULL = 0x2B4     # MenuClass +0x2b4
SLOT_EQ, SLOT_L, SLOT_R = 13, 14, 15  # operator new slots the pre-set objects use
DRAG = (0, 30, -30, 41, -41, 50, -50, 80, -80, 200, -200, 39, 40, -40, 42, -42)


class Ctx:
    """What the generators need from emu_btlact (set by emu_btlact.run / install)."""
    rng = None
    B = 0
    G = 0
    win_base = 0
    sb_obj = 0
    c24 = ()
    c1e = ()
    party_slots = 5
    obj_p = 0
    OBJ = 0x200


def act_off(k):
    return 0x1A8 + k * 0x840


def f32(v):
    return struct.unpack("<f", struct.pack("<f", v))[0]


def trunc(v):
    """fcvtzs w, s (the values stay far from the saturation)."""
    return int(v)


def actor_rect(objs, k, OBJ, flip):
    """BattleMenuMain's touch rect of party actor k (0x3945a0..0x394618)."""
    ob = k * OBJ
    w0, h0, x0, y0 = struct.unpack_from("<ffff", objs, ob + 0xB0)
    ox, oy = struct.unpack_from("<ff", objs, ob + 0xC4)
    x = trunc(f32(x0 + ox))
    w = trunc(f32(w0 + 40.0))
    h = trunc(f32(h0 + 0.0))
    y = trunc(f32(y0 + oy))
    cx = (0x1EA - x) if flip else x
    left = cx - ((w + (1 if w < 0 else 0)) >> 1)
    top = y - ((h + (1 if h < 0 else 0)) >> 1)
    return left, top, left + w, top + h


def drag(rng):
    return [rng.choice((0, 40, 48, 49, 50, 100, 200, 30)), rng.choice(DRAG), rng.choice(DRAG)]


def store_ids(c54, rng, bimg, kind, bag):
    """The page's +0x6fcc ids / +0x79cc bytes for the kind (spells or items, as btlact_m54)."""
    for j in range(m54.CAP):
        if kind not in (3, 4, 5):
            v = rng.choice(c54.magic_ids) if rng.random() < 0.85 else rng.choice((0, -1))
        else:
            v = rng.choice(bag + [m54.item_pick(c54)]) if rng.random() < 0.85 else rng.choice((0, -1, 0))
        struct.pack_into("<i", bimg, 0x6FCC + 4 * j, v)
        bimg[0x79CC + j] = rng.choice((0, 1, 1, 1))


def set_obj(x54, slot, off, fmt, *vals):
    struct.pack_into(fmt, x54["newobj"], slot * 0xC0 + off, *vals)


def scene(c, c54, op, bimg, wins, roster, items, order, objs):
    """Ops 114..121 on the Milestone 49 / 54 menu scene. Returns (a1, a3, a4, a5, efc, x54, x55)."""
    rng, B = c.rng, c.B
    if op == 121:
        a1, a3, a4, a5, x54 = m54.scene(c54, 112, bimg, wins, roster, items, order)
        who = a5 if 0 <= a5 < 24 else rng.randrange(24)
        m = bytearray(roster[who])
        a4 = rng.choice((0, 0, 1, 1, 2, 3, 4)) if rng.random() < 0.95 else rng.choice((5, -1))
        if rng.random() < 0.4:  # a hand holding a two-handed / dual item beside the other
            m[0x4E:0x50] = m54.s16(rng.choice(c54.two_hand + c54.weapons))
            m[0x50:0x52] = m54.s16(rng.choice(c54.shields + c54.weapons + [0]))
            m[0x12C] = (m[0x12C] & ~6) | rng.choice((0, 2, 4, 6))
        struct.pack_into("<I", m, 0x58, struct.unpack_from("<I", m, 0x58)[0] & rng.choice((0, 0, 0xFFFFFFFF)))
        struct.pack_into("<I", m, 0x128, 0xFFFFFFFF if rng.random() < 0.7 else struct.unpack_from("<I", m, 0x128)[0])
        roster[who] = bytes(m)
        bag = [a3]
        for o in (0x4E, 0x50):
            hv = struct.unpack_from("<h", m, o)[0]
            if hv > 0:
                bag.append(hv)
        bag += [m54.item_pick(c54) for _ in range(8 - len(bag))]
        for j in range(8):
            cnt = rng.choice((1, 1, 2, 5, 98, 99, 99, 0))
            items[j] = (bag[j] if 0 <= bag[j] < 0x280 else 1, cnt)
        for j in range(16):
            order[j] = rng.choice(bag[:3] + [0, 0, rng.randrange(1, 0x280)])
        x55 = {"gi": 0, "bagfull": rng.choice((0, 0, 1, 7)), "lang": 0}
        return 0, a3, a4, who, [], x54, x55
    base = 112 if op == 119 else 110
    a1, a3, a4, a5, x54 = m54.scene(c54, base, bimg, wins, roster, items, order)
    x55 = {"gi": 1 if rng.random() < 0.1 else 0, "bagfull": rng.choice((0, 0, 1)),
           "lang": rng.choice((0, 0, 0, 1, 2, 3, 5, 9))}
    efc = []
    if op == 119:  # IsMenuQueueSetting(actor a1)
        a1 = rng.randrange(13)
        for j in range(13):
            struct.pack_into("<i", bimg, act_off(j) + 4, j)
        hit = rng.randrange(14)  # the first matching slot (13: none)
        for j in range(13):
            if j == hit:
                q = a1
            elif j < hit:
                q = rng.choice([x for x in range(13) if x != a1] + [-1])
            else:
                q = rng.choice((a1, -1, rng.randrange(13)))
            struct.pack_into("<Q", bimg, 0x7FF0 + 8 * j, B + act_off(q) if q >= 0 else 0)
        return a1, 0, 0, 0, efc, x54, x55
    mo = struct.unpack_from("<Q", bimg, 0x6E20)[0] - B
    mk = (mo - 0x1A8) // 0x840
    for j in [x for x in range(13) if x != mk]:  # (InitTargetCursor names the actors: valid roster / monster ids per side)
        o = act_off(j)
        side = struct.unpack_from("<i", bimg, o + 0x14)[0]
        if side == 1:
            struct.pack_into("<i", bimg, o + 0x10, rng.randrange(c54.n_mon))
        elif side == 0 or rng.random() < 0.5:
            struct.pack_into("<ii", bimg, o + 0x10, rng.randrange(24), 0)
        else:
            struct.pack_into("<ii", bimg, o + 0x10, rng.randrange(c54.n_mon), 1)
    who = struct.unpack_from("<i", bimg, mo + 0x10)[0]
    k = struct.unpack_from("<i", bimg, mo + 0x478)[0]
    m = bytearray(roster[who])
    bag = [it[0] for it in items if it[0] > 0]
    # the command: one whose list fits the store (StartBattleMenuSkill runs on cancel / equip)
    pool = c.cmd_items if op in (117, 120) and rng.random() < 0.8 else c54.cmd_ok
    struct.pack_into("<i", bimg, 0x6E28, rng.choice(pool))
    pair = None
    if op in (117, 118, 120) and rng.random() < 0.75:  # a (command, item) pair SelectItem accepts
        grp = rng.choice(c.sel_groups if op != 118 else c.sel_groups_ok)
        pair = rng.choice(grp)
        struct.pack_into("<i", bimg, 0x6E28, pair[0])
        if pair[1] not in [it[0] for it in items]:
            items[rng.randrange(8)] = (pair[1], rng.choice((1, 2, 5)))
    elif op == 116 and c.cmd_b3 and rng.random() < 0.3:  # +0x24 bit 3: the command's own target kind
        struct.pack_into("<i", bimg, 0x6E28, rng.choice(c.cmd_b3))
    bimg[0x6E0D] = 1 if op != 114 or rng.random() < 0.85 else 0
    if op == 114 and rng.random() < 0.08:
        struct.pack_into("<Q", bimg, 0x6E20, 0)
        x55["lang"] = 1
        return 0, 0, 0, 0, efc, x54, x55
    struct.pack_into("<i", bimg, 0x6DFC, 2)
    bimg[0x6E2C] = rng.choice((0, 1, 1))
    bimg[mo + 0xBB] = (bimg[mo + 0xBB] & ~2) | rng.choice((0, 2))
    struct.pack_into("<i", bimg, 0x6E80, rng.choice((1, 2, 3, 4, 5, 6)))
    n80 = struct.unpack_from("<i", bimg, 0x6E80)[0]
    for j in range(8):
        struct.pack_into("<i", bimg, 0x6E84 + 4 * j, rng.randrange(1, 20))
    if op == 120:  # SelectItem(a3, a4)
        a1 = mk
        a3 = pair[1] if pair else rng.choice(bag) if rng.random() < 0.85 else rng.choice((0, -1, rng.randrange(1, 0x280)))
        a4 = rng.randrange(2)
        roster[who] = bytes(m)
        return a1, a3, a4, a5, efc, x54, x55
    # the widget, the inputs, the windows
    page = {114: 0, 115: 1, 116: 2, 117: 3, 118: 4}[op]
    wk = 0 if page <= 1 else 5 if page == 4 else k + 1
    kind = {0: 2, 1: 2, 2: rng.choice((2, 2, 2, 1, 6)), 3: 3, 4: rng.choice((4, 5))}[page]
    struct.pack_into("<i", bimg, 0x6E18, kind)
    store_ids(c54, rng, bimg, kind, bag)
    if page == 4:  # the equipment list's ids: the bag items the hand takes, the "remove" 0
        for j in range(m54.CAP):
            if rng.random() < 0.7:
                struct.pack_into("<i", bimg, 0x6FCC + 4 * j, rng.choice(bag + [0, 0]))
    cnt_w = rng.choice((1, 2, 3, 4, 6, 8, 9, 12))
    wb = 0x120 * wk
    struct.pack_into("<i", wins, wb + 0xC0, n80 if wk == 0 and rng.random() < 0.8 else cnt_w)
    cnt_w = struct.unpack_from("<i", wins, wb + 0xC0)[0]
    struct.pack_into("<i", wins, wb + 0xF8, rng.choice((-1, 0, 0, 1, 2, 3, 5, cnt_w - 1, cnt_w)))
    if wk:
        struct.pack_into("<ii", wins, wb + 0xA4, rng.choice((1, 2, 3, 4, 6)), rng.choice((1, 2, 2, 2, 3)))
        wins[wb + 0xB8] = rng.choice((0, 0, 1))
        struct.pack_into("<Q", wins, wb + 0xC8, c54.items_p + wk * m54.CAP * 0x18)
        struct.pack_into("<ff", wins, wb + 0x50, rng.choice((0.0, 12.5, -3.0)), rng.choice((0.0, 40.0, 7.25)))
        for j in range(m54.CAP):  # the list items' ids (the item page's -2 equipment row)
            v = rng.choice((-2, -2, 0, 1, 5, -1, rng.randrange(0x280))) if rng.random() < 0.4 else \
                struct.unpack_from("<i", x54["items"], (wk * m54.CAP + j) * 0x18 + 0x10)[0]
            struct.pack_into("<i", x54["items"], (wk * m54.CAP + j) * 0x18 + 0x10, v)
    W = m54.WIDGETS + 0x50 * wk
    btns = {0: (3,), 1: (3, 3, 3, 7, 7, 0, 5), 2: (4, 4, 4, 2, 2, 0, 6), 3: (4, 4, 4, 2, 2, 0, 6),
            4: (4, 4, 4, 6, 6, 6, 2, 0, 5)}[page]
    res = rng.choice((1, 1, 1, 0, 0, 2))
    struct.pack_into("<iii", wins, W + 0x40, res, rng.choice(btns),
                     rng.choice((0, 0, 1, 1, 2, 3, rng.randrange(max(1, cnt_w)), cnt_w)))
    wins[W + 0x18] = rng.choice((0, 0, 0, 1))
    # the equipment list object [+0x6e68] (its +0xb0 hand) and the pass buttons [+0x6e58] / [+0x6e60]
    for s, f in ((SLOT_EQ, 0x6E68), (SLOT_L, 0x6E58), (SLOT_R, 0x6E60)):
        struct.pack_into("<Q", bimg, f, c54.newobj_p + s * 0xC0)
    set_obj(x54, SLOT_EQ, 0xB0, "<i", rng.choice((0, 0, 1, 1, 2, -1)) if page == 4 else rng.randrange(2))
    hand = struct.unpack_from("<i", x54["newobj"], SLOT_EQ * 0xC0 + 0xB0)[0]
    for o in (0x164, 0x168):  # the hands' items (SelectItem from the equipment page)
        struct.pack_into("<i", bimg, mo + o, pair[1] if pair and rng.random() < 0.7 else
                         rng.choice(bag + [0, rng.randrange(1, 0x280)]))
    if pair and page == 3:  # the item page's pick: the pair's item at the picked / selected row
        hdr = wins[wb + 0xB8] and struct.unpack_from("<i", wins, wb + 0xA8)[0] or 0
        for row in (struct.unpack_from("<i", wins, W + 0x48)[0], struct.unpack_from("<i", wins, wb + 0xF8)[0]):
            x = row - hdr
            if 0 <= x < m54.CAP:
                struct.pack_into("<i", bimg, 0x6FCC + 4 * x, pair[1])
                bimg[0x79CC + x] = 1
            if 0 <= row < m54.CAP and rng.random() < 0.8:
                struct.pack_into("<i", x54["items"], (wk * m54.CAP + row) * 0x18 + 0x10, pair[1])
    if page == 4 and rng.random() < 0.5:  # the hand not locked, the entry equippable or the remove 0
        struct.pack_into("<I", m, 0x58, struct.unpack_from("<I", m, 0x58)[0] & ~3 & 0xFFFFFFFF)
        struct.pack_into("<I", m, 0x128, 0xFFFFFFFF)
        it = struct.unpack_from("<i", wins, W + 0x48)[0]
        if 0 <= it < m54.CAP:
            pick = rng.choice([b for b in bag if b in c54.weapons or b in c54.shields or b in c54.two_hand] + [0, 0])
            struct.pack_into("<i", bimg, 0x6FCC + 4 * it, pick)
            if pick:
                for j in range(8):
                    if items[j][0] == pick:
                        items[j] = (pick, rng.choice((1, 2, 5, 99)))
        if rng.random() < 0.5 and 0 <= hand <= 1:
            m[0x4E + 2 * hand:0x50 + 2 * hand] = m54.s16(rng.choice(bag + [0]))
    if page == 1 and rng.random() < 0.5:  # the remembered command (MEMBER_STATUS +0x494)
        row = struct.unpack_from("<i", wins, W + 0x48)[0] if rng.random() < 0.5 else struct.unpack_from("<i", wins, wb + 0xF8)[0]
        if 0 <= row < 8:
            m[0x494:0x496] = m54.s16(struct.unpack_from("<i", bimg, 0x6E84 + 4 * row)[0])
    if page == 3 and rng.random() < 0.25:  # the equipment row (-2) at the picked entry
        row = struct.unpack_from("<i", wins, W + 0x48)[0] - (struct.unpack_from("<i", wins, wb + 0xA8)[0] if wins[wb + 0xB8] else 0)
        if 0 <= row < m54.CAP:
            struct.pack_into("<i", bimg, 0x6FCC + 4 * row, -2)
    if page == 1 and rng.random() < 0.5:  # the queue's head ready to open its menu (the pass paths)
        head = struct.unpack_from("<i", bimg, 0x7FE8)[0]
        hp = struct.unpack_from("<Q", bimg, 0x7FF0 + 8 * head)[0] if 0 <= head < 13 else 0
        if hp and (hp - B - 0x1A8) % 0x840 == 0 and hp - B - 0x1A8 != mo - 0x1A8:
            ho = hp - B
            struct.pack_into("<I", bimg, ho + 0xB4, 0)
            bimg[ho + 0xB8] &= ~2
            struct.pack_into("<i", bimg, ho + 0x1B0, 0)
            bimg[ho + 0xBE] |= 8
    m[0x30] = who
    roster[who] = bytes(m)
    # the input bytes and the touch
    bimg[0x6E78] = bimg[0x6E79] = bimg[0x6E7A] = 0
    r = rng.random()
    a4 = rng.choice((0, 0, 1, 2, 8, 9, 3, 10, 11))
    a5 = (rng.choice((0, 10, 11, 12, 13, 15, 16, 21, 26, 100)) << 1) | rng.randrange(2)
    key = [rng.choice((0, 0, 0, 0, 1))] if page >= 2 else []
    if r < 0.4:  # the widget's result (the tail of the effect list unused)
        efc = key + drag(rng)
        if page == 4 and rng.random() < 0.3:
            x55["gi"] = 1
    elif r < 0.7:  # a drag
        if rng.random() < 0.15:
            x55["gi"] = 1
        wins[W + 0x18] = 0
        struct.pack_into("<i", wins, W + 0x40, 0)
        bimg[0x6E79] = rng.choice((1, 1, 1, 0))
        a4 |= rng.choice((8, 8, 0, 2))
        efc = key + drag(rng)
    else:  # a tap
        wins[W + 0x18] = 0
        struct.pack_into("<i", wins, W + 0x40, 0)
        bimg[0x6E78 + 2 * rng.randrange(2)] = 1
        if rng.random() < 0.3:
            bimg[0x6E7A] = 1
        a4 |= rng.choice((1, 1, 0))
        efc = key[:]
        if page == 4 and rng.random() < 0.08:  # (the tap path's own null test)
            struct.pack_into("<Q", bimg, 0x6E68, 0)
        if page == 1 and bimg[0x6E7A]:
            efc += tap_actors(c, rng, bimg, objs)
        efc += [rng.choice((-1, 10000, 3))]
    efc += [rng.choice((-1, 0, 1)) for _ in range(8)]
    return a1, a3, a4, a5, efc, x54, x55


def tap_actors(c, rng, bimg, objs):
    """BattleMenuMain's tap on the party: the actors' sprite rects, a start point in / out of one,
    the queue holding it or not. Returns the GetStartPosition pair (x2, y2)."""
    B, OBJ = c.B, c.OBJ
    bimg[0x6E34] = rng.choice((1, 1, 1, 0))
    flip = rng.random() < 0.3
    bimg[0x7DE8] = (bimg[0x7DE8] & ~4) | (4 if flip else 0)
    n = c.party_slots
    for j in range(min(n, 13)):
        o = act_off(j)
        bimg[o] = 1 if rng.random() < 0.9 else 0
        ob = j * OBJ
        objs[ob + 0x8E] = 1 if rng.random() < 0.85 else 0
        struct.pack_into("<ffff", objs, ob + 0xB0, float(rng.choice((16, 24, 32, 48, 7, 0))) + rng.choice((0.0, 0.5)),
                         float(rng.choice((16, 32, 48, 64, 9))) + rng.choice((0.0, 0.5)),
                         float(rng.randrange(380, 480)), float(rng.randrange(60, 300)))
        struct.pack_into("<ff", objs, ob + 0xC4, rng.choice((0.0, 0.0, 4.5, -3.0)), rng.choice((0.0, 0.0, -6.0, 2.5)))
        struct.pack_into("<i", bimg, o + 4, j)
    tgt = rng.randrange(min(n, 13))
    left, top, right, bottom = actor_rect(objs, tgt, OBJ, flip)
    if rng.random() < 0.75:
        x = rng.choice((left, right, (left + right) // 2, left + 1, right - 1))
        y = rng.choice((top, bottom, (top + bottom) // 2, top + 1))
    else:
        x = rng.choice((left - 1, right + 1, rng.randrange(0, 640)))
        y = rng.choice((top - 1, bottom + 1, rng.randrange(0, 384)))
    x2 = 2 * x + rng.choice((0, 0, 1, -1))
    y2 = 2 * y + rng.choice((0, 0, 1, -1))
    # the queue: the target queued (or not), the head / tail apart
    head = rng.randrange(13)
    tail = (head + rng.choice((1, 2, 3, 5, 12))) % 13
    struct.pack_into("<ii", bimg, 0x7FE8, head, tail)
    for j in range(13):
        q = rng.choice((tgt, rng.randrange(13), rng.randrange(13)))
        struct.pack_into("<Q", bimg, 0x7FF0 + 8 * j, B + act_off(q) if rng.random() < 0.8 else 0)
    if rng.random() < 0.3:  # the target not queued
        for j in range(13):
            if struct.unpack_from("<Q", bimg, 0x7FF0 + 8 * j)[0] == B + act_off(tgt):
                struct.pack_into("<Q", bimg, 0x7FF0 + 8 * j, 0)
    ob = act_off(tgt)
    struct.pack_into("<I", bimg, ob + 0xB4, rng.choice((0, 0, 0, 0x40)))
    bimg[ob + 0xBE] = rng.choice((8, 8, 0))
    struct.pack_into("<i", bimg, ob + 0x1B0, rng.choice((0, 0, 1)))
    return [x2, y2]


def prepare(c, c54):
    """The commands whose items SelectItem takes (+0x1e bits 8 / 10..12)."""
    c.cmd_items = [i for i in c54.cmd_ok if c.c1e[i] & 0x1D00] or c54.cmd_ok


def call(e, c, op, a1, extra):
    """The emulator side of ops 114..121."""
    B, ACT = c.B, 0x840
    if op <= 118:
        e.call(SYM55[op], B)
        return 0
    if op == 119:
        return e.call(SYM55[op], B, B + 0x1A8 + a1 * ACT) & 0xFF
    if op == 120:
        return e.call(SYM55[op], B, B + 0x1A8 + a1 * ACT, extra[0] & 0xFFFFFFFF, extra[1] & 1) & 0xFF
    return e.call(SYM55[op], c.G + MENU, extra[0] & 0xFFFFFFFF, extra[1] & 0xFFFFFFFF, extra[2] & 0xFFFFFFFF) & 0xFF


def install(e, c, c54, state, next_v):
    """The hooks only ops 114..121 use (else the real code / the older hooks)."""
    B = c.B

    def cond(addr, fn):
        def cb(uc, address, size, _):
            if state.get("op", 0) in NAMES55:
                e._ret(fn(e))
        e.uc.hook_add(UC_HOOK_CODE, cb, begin=addr, end=addr)
        e.uc.ctl_remove_cache(addr, addr + 4)

    def widx(p):
        return (p - e.r64(B + 0x6E70)) // 0x50

    def h_item(emu):
        k, idx = widx(emu.arg(0)), emu.arg(1) & 0xFFFFFFFF
        state["calls"].extend([9530 + k, idx])
        if state.get("gi"):
            return 0
        return c.sb_obj if idx == 8 else c.win_base + 0x120 * k
    cond(e.syms["_ZN10MenuWidget7GetItemEi"], h_item)

    def h_start(emu):
        state["calls"].append(9424)
        x, y = next_v() / 2.0, next_v() / 2.0
        e.uc.reg_write(UC_ARM64_REG_S0, struct.unpack("<I", struct.pack("<f", x))[0])
        e.uc.reg_write(UC_ARM64_REG_S1, struct.unpack("<I", struct.pack("<f", y))[0])
        return 0
    cond(e.syms["_ZN13MtxTouchPanel16GetStartPositionEi"], h_start)

    def h_move(emu):
        state["calls"].extend([9453, m54.H(emu.arg(1), emu.arg(2), emu.arg(3), emu.arg(4), emu.arg(5))])
        return 0
    cond(e.syms["_ZN18JobsMenuMoveButtonC1ENS_16MOVE_BUTTON_TYPEEiiii"], h_move)
    # SelectItem's (command, item) pairs by branch: +0x24 bit 8 (the item's +0x22 spell), bit 9
    # (+0x24 spell), else the item's +0x1f kind (non-zero / zero), and +0x24 bit 3 (the command's kind)
    G = c.G
    recs = [bytes(e.uc.mem_read(G + 0x25380 + i * 0x60, 0x60)) for i in range(0x280)]
    mtab = e.r64(G + 0x343C0)

    def u16(b, o):
        return struct.unpack_from("<H", b, o)[0]

    def sel_ok(ci, it):  # GameClass::IsItemSelectForCommand(cmd, item, false)
        f, i20 = c.c1e[ci], u16(it, 0x20)
        return bool(((f & 0x100) and (i20 & 4)) or ((f & 0x400) and (i20 & 0x40)) or
                    ((f & 0x800) and (i20 & 0x80)) or ((f & 0x1000) and (i20 & 0x100)))
    groups = {}
    for ci in range(len(c.c24)):
        for i in range(1, 0x280):
            if not sel_ok(ci, recs[i]):
                continue
            f = c.c24[ci]
            if f & 0x100:
                g = "b8"
            elif f & 0x200:
                g = "b9"
            else:
                g = "k1" if recs[i][0x1F] else "k0"
            if f & 8:
                g += "c"
            groups.setdefault(g, []).append((ci, i))
    c.sel_groups = [v for v in groups.values() if v] or [[(0, 1)]]
    ok = set(c54.cmd_ok)
    c.sel_groups_ok = [[p for p in v if p[0] in ok] for v in groups.values()]
    c.sel_groups_ok = [v for v in c.sel_groups_ok if v] or c.sel_groups
    c.cmd_b3 = [i for i in range(len(c.c24)) if c.c24[i] & 8]
    print("emu_btlact: m55 SelectItem pairs %s, +0x24 bit 3 commands %d, magic table %#x" % (
        {k: len(v) for k, v in groups.items()}, len(c.cmd_b3), mtab))
    # the scroll bar object GetItem(8) hands out: the Milestone 54 scroll bar vtable (+0x58 Update)
    c.sb_obj = e.alloc(0x40, bytes(0x40))
    e.w64(c.sb_obj, c54.sb_vt)
