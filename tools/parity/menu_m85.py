"""menu_m85.py -- Milestone 85 ops for emu_menu.py: MenuClass's Equip and Magic pages (game/menu_equip.cpp): EquipFunc,
EquipTakeOffAll, IsEquipTakeOffAll, UnEquip, MakeSort, CalcAfterEquipStatus, SetAfterEquipStatus, MagicFunc,
IsPotencialMagic, SelectMember, IsItemSelect, IsItemDelete, CalcItemListSelectCount and GameClass::GetMemberNum /
IsListSelect / InitTempList.

The M85 cases come from their own seeded stream and are appended after the M83 / M84 cases (which replay unchanged).
Each case also carries the M85 state (the older cases carry its zero defaults): the roster's +0x30 (own index), +0x58
(locked equip parts), +0x128 (equippable kinds) and +0x12c bytes, the member's spell pages (GameClass+0x34430 count,
[GameClass+0x34440] 16 command ids), GameClass+0x4deb0 / +0x4def0 (IsDialogExec) / +0x42d01 and the list's enabled
bits (GameClass+0x1856c, 2 words).

Hooked (and logged; each answers the op's next scripted value): MenuClass::MoveSlide (70), CalcPlayerIconTapIndex (71;
a non-negative answer is mapped onto a filled party slot), ChangeCurrentMember (72: id), SetEquipStrong (73: member),
GameClass::CreateMemberMenuCommand (74: member), MakeList_Mgc (75: member, command, flag), FieldClass::IsSaveEnabled
(76), GameClass::SetUserValue (77: k, v), GetSystemMessage (78: n; returns system message n). During M85 ops other than its own (55)
GameClass::GetNextMemberPos (47) answers a filled party slot (the scripted value picks it) instead of value mod 8.
Run for real during M85 ops (their M83 / M84 hooks only answer outside them): MagicFunc (18), EquipFunc (19),
SelectMember (27), IsItemSelect (56), IsItemDelete (57), CalcItemListSelectCount (58), IsEquip (67); and always:
MenuClass::Equip, UseMagic, GameClass::QuickSort, AddItem, AddMagicPoint, GetItemData / GetMgcData, GetPartyMemberID /
Data / IDList, MATH_MAX.

Generator constraints (both sides): the current member +0x38 is always a filled party slot (the original reads the
MEMBER_STATUS through GetPartyMemberData), and the member changes land on filled slots (the hooks above); the target
+0x30 stays 0..7 (UseMagic; a case runs either the Equip page or the Magic page: EquipFunc leaves a list row
there) and the equip part +0x2c 0..4 (the touch pick +0xba8 is never 0x2715..0x4e1f: the list
page stores it - 0x2710 as the part); bag 0's gil (GameClass+0x21488) is -1 (party 2's slot 8); the widget
[+0xc18] exists; ids in the list / bag / equipment stay < 0x200 (inside both the item and the magic tables: the
Magic page reads the list ids as spells); item records' +0x5c (the job mask) stays 0 (the job table is not loaded).
"""
import random
import struct

MC = "_ZN9MenuClass"
GC = "_ZN9GameClass"
OPS = [  # (op, name, symbol, return kind, this)
    (39, "EquipFunc", MC + "9EquipFuncEv", "v", "M"),
    (40, "EquipTakeOffAll", MC + "15EquipTakeOffAllEi", "b", "M"),
    (41, "IsEquipTakeOffAll", MC + "17IsEquipTakeOffAllEi", "b", "M"),
    (42, "UnEquip", MC + "7UnEquipEii", "b", "M"),
    (43, "MakeSort", MC + "8MakeSortEiibi", "v", "M"),
    (44, "CalcAfterEquipStatus", MC + "20CalcAfterEquipStatusEiii", "v", "M"),
    (45, "SetAfterEquipStatus", MC + "19SetAfterEquipStatusEi", "v", "M"),
    (46, "MagicFunc", MC + "9MagicFuncEv", "b", "M"),
    (47, "IsPotencialMagic", MC + "16IsPotencialMagicEP13MEMBER_STATUSP8MGC_DATA", "b", "M"),
    (48, "SelectMember", MC + "12SelectMemberEii", "b", "M"),
    (49, "IsItemSelect", MC + "12IsItemSelectEi", "b", "M"),
    (50, "IsItemDelete", MC + "12IsItemDeleteEib", "b", "M"),
    (51, "CalcItemListSelectCount", MC + "23CalcItemListSelectCountEv", "v", "M"),
    (52, "GetMemberNum", GC + "12GetMemberNumEv", "i", "G"),
    (53, "IsListSelect", GC + "12IsListSelectEi", "b", "G"),
    (54, "InitTempList", GC + "12InitTempListEv", "v", "G"),
    (55, "GetNextMemberPos", GC + "16GetNextMemberPosEii", "i", "G"),
]
M85_OPS = tuple(o[0] for o in OPS)
RANGES = {
    "EquipFunc": (0x3FFEC8, 0x400B7C),
    "EquipTakeOffAll": (0x402DDC, 0x403018),
    "IsEquipTakeOffAll": (0x4035C4, 0x403720),
    "UnEquip": (0x404BDC, 0x404C94),
    "MakeSort": (0x40507C, 0x4053AC),
    "CalcAfterEquipStatus": (0x404E94, 0x40507C),
    "SetAfterEquipStatus": (0x3F9610, 0x3F96A8),
    "MagicFunc": (0x3FF258, 0x3FFEC8),
    "IsPotencialMagic": (0x411624, 0x411644),
    "SelectMember": (0x402B8C, 0x402DDC),
    "IsItemSelect": (0x403C5C, 0x403D28),
    "IsItemDelete": (0x403D28, 0x403E0C),
    "CalcItemListSelectCount": (0x3F9548, 0x3F95FC),
    "GetMemberNum": (0x3EA7D0, 0x3EA880),
    "IsListSelect": (0x3E2AF4, 0x3E2B20),
    "InitTempList": (0x3E1DB4, 0x3E1DC4),
    "GetNextMemberPos": (0x3E708C, 0x3E7270),
}
# Proven dead: MakeSort's key for passes other than 0..2 (0x4052ec..0x405330, 0x405348..0x405368). The pass counter
# w21 runs 0, 1, 2 (0x4051f8..0x405208); pass 0 branches away at 0x4052a8 (cbz w21) and `sub w16, w21, #1; cmp w16,
# #2; b.hs` at 0x4052b0..0x4052cc is taken only for w21 - 1 >= 2 unsigned, i.e. w21 = 0 or >= 3: never there.
# - MagicFunc 0x3ffe58..0x3ffe60 (the spell list's second IsListSelect failing): w22 = 1 only at 0x3ffc00, after
#   IsListSelect(w21) returned true for w21 = the cursor [GameClass+0x17658] (0x3ffbb8); the cursor move at
#   0x3ffd20..0x3ffd28 is skipped for w21 == the cursor, so 0x3ffda4 asks IsListSelect for the same index with the same
#   bits (only ReserveSE ran in between): always true.
DEAD = set(range(0x4052EC, 0x405334, 4)) | set(range(0x405348, 0x40536C, 4)) | {0x3FFE58, 0x3FFE5C, 0x3FFE60}
# The M83 / M84 hooks that run for real during M85 ops.
REAL_KINDS = (18, 19, 27, 56, 57, 58, 67)
SIMPLE = [(70, MC + "9MoveSlideEv", 0), (72, MC + "19ChangeCurrentMemberEi", 1),
          (76, "_ZN10FieldClass13IsSaveEnabledEv", 0), (77, GC + "12SetUserValueEii", 2)]
# Path counters (address -> name).
AT = {
    0x400414: "eq_pick_part", 0x400044: "eq_locked", 0x40010C: "eq_row2", 0x400310: "eq_row1",
    0x400444: "eq_back", 0x400974: "eq_part_move", 0x4009FC: "eq_takeoff", 0x400A1C: "eq_takeoff_full",
    0x4009D4: "eq_strong", 0x400AAC: "eq_strong_none", 0x400834: "eq_member", 0x400380: "eq_confirm",
    0x400590: "eq_unequip", 0x400684: "eq_unequip_fail", 0x400630: "eq_equip", 0x4006B8: "eq_equip_fail",
    0x4006D0: "eq_full_dialog", 0x400518: "eq_cursor", 0x4005E8: "eq_list_back", 0x400724: "eq_list_part",
    0x400764: "eq_preview", 0x4001E4: "eq_list2", 0x400204: "eq_keep_cursor", 0x4007B8: "eq_back11",
    0x40007C: "eq_back10", 0x3FF314: "mg_open_list", 0x3FF854: "mg_cmd_move", 0x3FF398: "mg_member0",
    0x3FF4BC: "mg_list_back", 0x3FF944: "mg_member1", 0x3FFBFC: "mg_list_ok", 0x3FFC4C: "mg_list_ng",
    0x3FFD40: "mg_list_move", 0x3FFE20: "mg_field_spell", 0x3FFE64: "mg_target", 0x3FFA84: "mg_cast",
    0x3FFA8C: "mg_cast_ok", 0x3FFAEC: "mg_cast_fail", 0x3FFA38: "mg_toggle", 0x3FF8FC: "mg_all_tap",
    0x3FFA4C: "mg_tap_cast", 0x3FF5D8: "mg_tap_pick", 0x3FFB98: "mg_target_move", 0x3FFC1C: "mg_target_tap",
    0x3FF754: "mg_mp_left", 0x3FF634: "mg_mp_out", 0x3FF8E4: "mg_target_back", 0x402CC8: "sel_change",
    0x402C44: "sel_back", 0x403D80: "del_ask", 0x403DFC: "del_now", 0x403CC0: "isel_save", 0x403CE8: "isel_no",
    0x3F95B0: "cnt_odd", 0x405250: "sort_key0", 0x4051F0: "sort_qs", 0x404F58: "after_other",
    0x402F10: "takeoff_full", 0x402F48: "takeoff_part",
}
NROST = 4    # per member: +0x30, +0x58, +0x128, +0x12c
NCMD = 16


def s32(v):
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v >> 31 else v


def default_state():
    return {"roster": [[0] * NROST for _ in range(24)], "cmd_count": 0, "cmds": [0] * NCMD, "g4deb0": 0, "g4def0": 0,
            "g42d01": 0, "bits": [0, 0]}


def write_state(w, st):
    for r in st["roster"]:
        w.append(struct.pack("<%di" % NROST, *[s32(x) for x in r]))
    w.append(struct.pack("<i", st["cmd_count"]))
    w.append(struct.pack("<%di" % NCMD, *[s32(x) for x in st["cmds"]]))
    w.append(struct.pack("<3i", st["g4deb0"], st["g4def0"], st["g42d01"]))
    w.append(struct.pack("<2i", *[s32(x) for x in st["bits"]]))


def gen_cases(n_cases, seed, msize, nitems, nmagic, bagsnap, nrv, npoke, narg, m84):
    rng = random.Random(seed * 1013 + 85)

    def small(lo, hi):
        return rng.randrange(lo, hi + 1)

    def word():
        return rng.choice((0, 1, small(0, 31), small(-50, 50), rng.getrandbits(32) - (1 << 31), -1))

    cases = []
    for _ in range(n_cases):
        party = rng.choice((0, 0, 1, 2))
        slots = [rng.choice((-1, small(0, 23), small(0, 23), small(0, 23))) for _ in range(24)]
        if rng.random() < 0.15:  # (one member: no MoveSlide)
            for i in range(8):
                slots[party * 8 + i] = -1
        filled = [i for i in range(8) if slots[party * 8 + i] != -1]
        if not filled:
            k = small(0, 7)
            slots[party * 8 + k] = small(0, 23)
            filled = [k]
        item_ids = rng.sample(range(1, 0x200), nitems)
        magic_ids = rng.sample(range(1, 0x200), nmagic)
        irecs = []
        for _i in range(nitems):
            r = bytearray(0x60)
            r[0x10] = rng.choice((1, 2, 5, 13, 14, 15, 16, 16, 17, 19, 20, 22, 23, 0, 24, small(0, 25)))
            struct.pack_into("<H", r, 0x20, rng.choice((0, 0, 1, 2, 8, 9, 0xA, 0x10, rng.getrandbits(16))))
            struct.pack_into("<H", r, 0x26, rng.choice((0, 0, 0, 1, 2, 3, 4, 8, rng.getrandbits(16))))
            for off in (0x38, 0x3A, 0x3C, 0x3E):
                struct.pack_into("<h", r, off, rng.choice((0, 1, 5, 20, 100, small(-300, 300),
                                                           small(-32768, 32767))))
            irecs.append(bytes(r))
        mrecs = []
        for _i in range(nmagic):
            r = bytearray(0x58)
            r[0x10] = small(0, 31)
            r[0x11] = rng.choice((1, 2, 3, 8, 16, 0, small(0, 40)))
            r[0x19] = rng.choice((0, 3, 5, 12, small(0, 255)))
            struct.pack_into("<H", r, 0x20, rng.choice((0, 0x10, 0, rng.getrandbits(16))))
            struct.pack_into("<H", r, 0x22, rng.choice((1, 1, 2, 2, 0, 3)))
            struct.pack_into("<H", r, 0x24, rng.choice((2, 2, 2, 1, 0)))
            struct.pack_into("<H", r, 0x26, rng.choice((2, 0, 1)))
            struct.pack_into("<h", r, 0x28, rng.choice((6, 6, 1, 2, 3, 4, 5, 7, 0, 8)))
            struct.pack_into("<h", r, 0x2A, rng.choice((2, 20, 50, 100, small(-5, 300))))
            struct.pack_into("<h", r, 0x2C, rng.choice((1, 2, 50, small(-3, 100))))
            struct.pack_into("<h", r, 0x34, rng.choice((0, 0, 0, 1, 2, 3)))
            r[0x3C] = rng.choice((0, 0, 0, 1, small(1, 9)))
            r[0x3E] = rng.choice((0, 0, 1, 2, 2, 3))
            struct.pack_into("<H", r, 0x40, rng.choice((0, 0x80, 0x40, 0x30, rng.getrandbits(16))))
            r[0x42] = rng.choice((0, 0x20, small(0, 255)))
            r[0x44] = rng.choice((0, 2, 2, 3, small(0, 255)))
            mrecs.append(bytes(r))
        roster = []
        for _m in range(24):
            mh = rng.choice((100, 999, small(1, 9999)))
            mm = rng.choice((10, 999, small(0, 999)))
            roster.append([small(-40, 40), small(-40, 40), small(-128, 127), rng.choice((mh, 0, small(0, mh))),
                           rng.choice((mm, 0, small(0, 30), small(0, mm))),
                           rng.choice((0, 0, 0x80, 0x40, 0x30, rng.getrandbits(32) - (1 << 31))), mh, mm,
                           rng.choice((10, 99, small(0, 255))), rng.choice((10, 99, small(0, 255)))])
        top = rng.choice((48, 64, small(0, 12)))
        bag = [rng.choice((0, 0) + tuple(item_ids)) if i < top else 0 for i in range(bagsnap)]
        counts = [rng.choice((0, 1, 5, 99))] + [rng.choice((0, 1, 1, 2, 5, 97, 98, 99, 99, 100, 100, small(0, 120)))
                                                for _ in range(nitems)]
        img = bytearray(msize)
        for i in range(24):
            struct.pack_into("<Q", img, 0x748 + 8 * i, i + 1)
        for i, off in enumerate((0xC10, 0xC18, 0xC20)):
            struct.pack_into("<Q", img, off, i + 1)

        def field(kind):
            if kind == "sub_e":
                return rng.choice((0, 1, 1, 1, 1, 2, 2, 2, 2, 10, 10, 11, 11, small(3, 9), 12, -1))
            if kind == "sub_m":
                return rng.choice((0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 2, 3, 3, 4, -1))
            if kind == "page":
                return rng.choice((5, 5, 5, 4, 0, small(0, 16)))
            if kind == "cur":
                return rng.choice((0, 0, 1, 2, small(0, 5), small(0, 63)))
            if kind == "part":
                return small(0, 4)
            if kind == "tgt":
                return small(0, 7)
            if kind == "slot":
                return rng.choice(filled)
            if kind == "b01":
                return rng.choice((0, 0, 1))
            if kind == "row":
                return rng.choice((0, 1, 2, -1, -2, small(-5, 5)))
            if kind == "pick":
                return rng.choice((0, 0, 0x186, 0x18A, 0x192, 0xA8, 0xA9, 0x2710 + small(0, 4), 0x2710 + small(0, 4),
                                   0x4E20 + small(0, 7), 0x4E20 + small(0, 3), 0x4E20 + small(0, 40), 0x2715,
                                   0x4E30, small(0, 0x200)))
            if kind == "bd0":
                return rng.choice((0, 0, 4, 4, small(0, 6)))
            if kind == "bd8":
                return rng.choice((1, -1, 2, 0, small(-3, 3)))
            if kind == "scroll":
                return rng.choice((0, 0, 30, small(-100, 400)))
            if kind == "rowh":
                return rng.choice((0x2C, 0x30, 0, small(0, 80)))
            if kind == "viewh":
                return rng.choice((0xB0, 0x100, small(0, 400)))
            if kind == "cols":
                return rng.choice((1, 2, 2, 3, 0))
            if kind == "stat":
                return rng.choice((0, 10, small(0, 999)))
            if kind == "byte":
                return small(0, 255)
            return word()

        F85 = [(0x14, 4, "page"), (0x1D, 1, "byte"), (0x28, 4, "cur"), (0x2C, 4, "part"), (0x30, 4, "tgt"),
               (0x38, 4, "slot"), (0x40, 4, "sub_e"), (0x50, 4, "w"), (0x2B4, 4, "b01"), (0x2D4, 4, "row"),
               (0x5F0, 4, "b01"), (0xBA8, 4, "pick"), (0xBD0, 4, "bd0"), (0xBD8, 4, "bd8"), (0xBE4, 4, "scroll"),
               (0xBE8, 4, "w"), (0xBF4, 4, "rowh"), (0xBF8, 4, "viewh"), (0xBFC, 4, "cols"), (0xC04, 4, "w"),
               (0x2C8, 4, "w")] + [(0x308 + 4 * k, 4, "stat") for k in range(26)]
        magic_page = rng.random() < 0.45
        for off, size, kind in F85:
            v = field("sub_m" if (kind == "sub_e" and magic_page) else kind)
            img[off:off + size] = struct.pack("<i", s32(v))[:size] if size == 4 else bytes([v & 0xFF])

        s4 = m84.default_state()
        for mi in range(24):
            r = s4["roster"][mi]
            for k in range(5):
                r[k] = rng.choice((0, 0) + tuple(item_ids)) if rng.random() < 0.9 else small(0, 0x1FF)
            for k in range(9):
                r[5 + k] = rng.choice((0, 10, 50, small(0, 999)))
            for k in range(32):
                r[14 + k] = rng.choice((0, 0, 0xFFFF, rng.getrandbits(16)))
        lcount = rng.choice((0, 1, 2, 5, 10, small(0, 64)))
        pool = tuple(magic_ids) if magic_page else tuple(item_ids)
        s4["list"] = [lcount, rng.choice((0, 0, 1, small(0, max(lcount - 1, 0)), small(0, 63))),
                      rng.choice((0, 0, small(0, 10)))] + [rng.choice(pool + (0,)) for _ in range(64)]
        s4["bag"] = rng.choice((0, 1, 2))
        s4["money"] = [-1, small(0, 20000), small(0, 20000)]  # (party 2's slot 8 reads gil 0: -1, no member)
        s4["pmagic"] = bytes(rng.choice((0, 0xFF, small(0, 255))) for _ in range(96))
        s5 = default_state()
        for mi in range(24):
            s5["roster"][mi] = [mi if rng.random() < 0.95 else small(0, 23),
                                rng.choice((0, 0, 0, 1, 2, 4, 0x10, small(0, 31))),
                                rng.choice((0xFFFFFFFF, 0xFFFFFFFF, 0, rng.getrandbits(32))),
                                rng.choice((0, 0, 2, 4, 6, small(0, 255)))]
        s5["cmd_count"] = rng.choice((0, 1, 2, 3, 4, small(0, 16)))
        s5["cmds"] = [small(0, 40) for _ in range(NCMD)]
        s5["g4deb0"] = rng.choice((0, 0, 0, 2, small(0, 7)))
        s5["g4def0"] = rng.choice((0, 0, 0, 0, 1))
        s5["g42d01"] = rng.choice((0, 0, 1))
        s5["bits"] = [rng.choice((0xFFFFFFFF, rng.getrandbits(32), 0)), rng.choice((0xFFFFFFFF, rng.getrandbits(32)))]

        c = {"party": party, "slots": slots, "roster": roster, "item_ids": item_ids, "irecs": irecs,
             "magic_ids": magic_ids, "mrecs": mrecs, "bag": bag, "counts": counts, "img": bytes(img),
             "widgets": [[rng.choice((0, 0, 1)), rng.choice((0, 0, 1, 2)), small(0, 7)] for _ in range(3)],
             "b0": [i + 1 for i in range(8)], "e0": rng.choice((0, small(1, 8))),
             "anm88": [0] * 24, "touch": rng.choice((0, 0, 1)), "g21420": 0, "m84": s4, "m85": s5}
        ops = []
        if magic_page:
            weights = [46] * 30 + [48] * 3 + [47, 49, 50, 51, 52, 53, 54, 41, 45, 55, 55, 55]
        else:  # (no MagicFunc: EquipFunc leaves a list row in +0x30, MagicFunc's cast reads it as the target slot)
            weights = [39] * 30 + [40] * 2 + [41, 42, 42, 43, 43, 44, 44, 45, 47, 48, 48, 49, 49, 50, 50, 51, 51, 52, 53,
                                              54, 55, 55, 55]
        for _o in range(small(1, 25)):
            op = rng.choice(weights)
            a = [0] * narg
            if op == 40:
                a[0] = rng.choice(filled)
            elif op in (41, 45):
                a[0] = small(0, 23)
            elif op == 42:
                a = [rng.choice((0, 1, 2, 3, 4, 4, 5, -1, 9)), small(0, 23), 0, 0]
            elif op == 43:
                a = [small(0, 4), small(0, 23), rng.choice((0, 1, 1)), rng.choice((0, 1, 2, 5, 5, small(0, 7)))]
            elif op == 44:
                a = [small(0, 23), small(0, 4), rng.choice(tuple(item_ids) + (0,)), 0]
            elif op == 47:
                a = [small(0, 23), rng.choice(magic_ids), 0, 0]
            elif op == 48:
                a = [rng.choice((1, 1, 1, 0, 2)), rng.choice((0x9A, 0xD0, 0x41)), 0, 0]
            elif op in (49, 50):
                a = [small(0, 63), rng.choice((0, 1)), 0, 0]
            elif op == 53:
                a[0] = rng.choice((0, 1, small(0, 63), small(-64, 70)))
            elif op == 55:  # (positions -8..16: the callers step +-1 / +-[+0xbd8] from a slot)
                a = [small(-8, 16), rng.choice((1, -1, 1, -1, 2, -2, 0, 3, -3)), 0, 0]
            pokes = []
            for _p in range(rng.choice((0, 0, 1, 2, 3))):
                r = rng.random()
                if r < 0.55:
                    off, size, kind = rng.choice(F85)
                    v = field("sub_m" if (kind == "sub_e" and magic_page) else kind)
                    pokes.append(((0 if size == 4 else 1) << 16 | off, v))
                elif r < 0.65:
                    k = small(0, 2)
                    pokes.append((8 << 16 | k, rng.choice((0, 1, 2, 5, small(0, 64))) if k == 0 else
                                  small(0, 63) if k == 1 else small(0, 10)))
                elif r < 0.72:
                    pokes.append((7 << 16 | small(0, nitems), rng.choice((0, 1, 97, 98, 99, 100))))
                elif r < 0.8:
                    pokes.append((6 << 16 | small(0, bagsnap - 1), rng.choice((0,) + tuple(item_ids))))
                elif r < 0.88:
                    k = small(0, 3)
                    pokes.append((11 << 16 | k, (rng.choice((0, 1, 2, 4)), rng.choice((0, 2)), rng.choice((0, 1)),
                                                 rng.choice((0, 1)))[k]))
                elif r < 0.94:
                    pokes.append((12 << 16 | (small(0, 23) * 5 + small(0, 4)), rng.choice((0,) + tuple(item_ids))))
                else:
                    pokes.append((2 << 16 | small(0, 8), rng.choice((0, 1, 1, 2))))
            # (a widget's picked index stays 0..7)
            pokes = [(f, (v & 7) if (f >> 16 == 2 and (f & 0xFFFF) % 3 == 2) else v) for f, v in pokes]
            if magic_page and rng.random() < 0.15:
                # The spell list of sub mode 1: ReserveSoft, (MoveSlide), KT(back), KR(0x82), KR(0x208) "no", the icon
                # tap -2 (none), ChangeCurrentMember 0, then confirm or one of the four list keys.
                k = rng.choice((4, 5))
                rv = [0] * nrv
                rv[k] = -2
                rv[k + 2 + rng.choice((0, 0, 0, 1, 2, 3, 4))] = 1
            elif rng.random() < 0.45:  # (mostly "no": the deep fall-through paths; -2 is a "no" key and no icon tap)
                rv = [rng.choice((0,) * 6 + (-2,) * 6 + (1, -1, small(1, 3))) for _ in range(nrv)]
            else:
                rv = [rng.choice((0, 0, 0, 0, 0, 1, 1, 1, small(0, 9), small(0, 3), -1, -1, rng.choice((1, -1, 2)),
                                  word() if rng.random() < 0.1 else 0))
                      for _ in range(nrv)]
            ops.append({"op": op, "a": a, "pokes": pokes[:npoke], "rv": rv})
        c["ops"] = ops
        cases.append(c)
    return cases
