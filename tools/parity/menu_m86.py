"""menu_m86.py -- Milestone 86 ops for emu_menu.py: MenuClass's page setup and the member strip (game/menu_setup.cpp):
InitMenuMode, GameClass::CreateMemberMenuCommand, SetEquipStrong, SetEquipStrongForAbility, MoveSlide,
CalcPlayerIconTapIndex and ChangeCurrentMember.

The M86 cases come from their own seeded stream (a Milestone 85 base case drawn with another seed, then the M86 fields
and ops) and are appended after the M83 / M84 / M85 cases (which replay unchanged). Each case also carries the M86 state
(the older cases carry its zero defaults): the spell link table ([GameClass+0x4de68], NLINK bytes), the table counts (GameClass+0x343e0 spells, +0x343e4 commands, +0x34408
passives), the command table ([GameClass+0x343e8], 16 records of 0x30) and the passive table ([GameClass+0x34410],
0x90 records of 0x30), the roster's +0x32 / +0x33 bytes and +0x5c..+0xab (learned spells / abilities) and +0x2f4..+0x30f
(job commands / set abilities), the party-wide abilities (GameClass+0x214f4, 3 x 16 bytes), GameClass+0x175f8 (the menu
mode), FieldClass::IsTeleportEnabled's answer, GetTouchInfo() +6 and g_ActivePartyCount (0x4649fc).

Hooked (and logged; each answers the op's next scripted value): MenuClass::InitMenuItemCtrl (79), CreateJobList (80:
member), GameClass::ChangeJob (81: member, job), MenuClass::CreateSelectAbilityList (82: member), GameClass::
StartSaveScene (83), MenuClass::SetWorldMapParam (84), MtxTouchPanel::GetPosition (85: s0 / s1 = two scripted values as
floats), CalcMoveLength (86: s0), GetStartPosition (87: s0 / s1), StartTouchRectCheck (88), SetTouchRect (89: the four
floats' bits, id), GetHitStartTouchRectID (90), GameClass::GetLayoutDataParam (91: id, k). FieldClass::IsTeleportEnabled
answers the case's flag (unlogged: the port reads GameState::teleport_enabled). Run for real during M86 ops (their
M83 / M84 / M85 hooks only answer outside them): InitMenuMode (12), IsEquip (67), MoveSlide (70), CalcPlayerIconTapIndex (71),
ChangeCurrentMember (72), SetEquipStrong (73), CreateMemberMenuCommand (74), MakeList_Mgc (75); and always: MakeList,
ShopInitInternal, MakeSort, Equip, EquipTakeOffAll, IsMagicLearn, QuickSort, AddItem, GetItemData, InitTempList,
GetMemberNum, GetPartyMemberID / Data / IDList, MATH_MAX / MIN / ABS, vector2::operator=.

Generator constraints (both sides): the current member +0x38 is a filled party slot (pages 2 / 4 / 5 / 6 and
SetEquipStrongForAbility read its MEMBER_STATUS; a NULL one is read at address 0); the help's return page +0x898 is never
12 (InitMenuMode(12) would call itself forever); the name page's member +0x5e0 stays 0..23; the members' +0x30 stay
0..23 (the learner's roster record); the job / set ability counts stay -2..8 and their ids 0..0x8f (inside the passive
table); passive records' command ids (+0x16) stay inside the command table (0..15) and the command records' ids
inside the 16-word command list; equipment ids stay 0..0x1ff (GetItemData's NULL is read at address 0x38); the bag
index stays 0..2.
"""
import random
import struct

MC = "_ZN9MenuClass"
GC = "_ZN9GameClass"
OPS = [  # (op, name, symbol, return kind, this)
    (56, "CreateMemberMenuCommand", GC + "23CreateMemberMenuCommandER13MEMBER_STATUS", "v", "G"),
    (57, "InitMenuMode", MC + "12InitMenuModeEibb", "b", "M"),
    (58, "SetEquipStrong", MC + "14SetEquipStrongEP13MEMBER_STATUS", "b", "M"),
    (59, "SetEquipStrongForAbility", MC + "24SetEquipStrongForAbilityEP13MEMBER_STATUS", "b", "M"),
    (60, "MoveSlide", MC + "9MoveSlideEv", "v", "M"),
    (61, "CalcPlayerIconTapIndex", MC + "22CalcPlayerIconTapIndexEv", "i", "M"),
    (62, "ChangeCurrentMember", MC + "19ChangeCurrentMemberEi", "i", "M"),
]
M86_OPS = tuple(o[0] for o in OPS)
MEMBER_ARG_OPS = (56, 58, 59)  # (the first argument is a MEMBER_STATUS *)
RANGES = {
    "CreateMemberMenuCommand": (0x3E51AC, 0x3E5950),
    "InitMenuMode": (0x3F6FA8, 0x3F79F8),
    "SetEquipStrong": (0x3F96A8, 0x3FA000),
    "SetEquipStrongForAbility": (0x40305C, 0x403140),
    "MoveSlide": (0x403140, 0x403328),
    "CalcPlayerIconTapIndex": (0x403328, 0x403454),
    "ChangeCurrentMember": (0x403454, 0x4035C4),
}
# Proven dead:
# - MoveSlide's __stack_chk_fail call 0x403324 (the canary word [TPIDR_EL0 + 0x28] is read at entry and again at
#   0x4032f4 with nothing in between writing it: the hooked / real callees never touch TLS).
# - InitMenuMode 0x3f7724 (page 3's cursor clamp `str w8, [x19, #0x28]`): 0x3f72e4 `stur xzr, [x19, #0x24]` zeroes
#   +0x24..+0x2b first and nothing before 0x3f7710 writes MenuClass+0x28 again (MakeList / MATH_MAX touch GameClass
#   only), while the row count is MATH_MAX(n, 2) >= 2: `cmp w9 (0), w8 (n - 1 >= 1); b.lt` always skips it.
DEAD = {0x403324, 0x3F7724}
# The M83 / M85 hooks that run for real during M86 ops.
REAL_KINDS = (12, 67, 70, 71, 72, 73, 74, 75)
SIMPLE = [(79, MC + "16InitMenuItemCtrlEi", 1), (83, GC + "14StartSaveSceneEi", 1), (84, MC + "16SetWorldMapParamEv", 0),
          (88, "_ZN13MtxTouchPanel19StartTouchRectCheckEv", 0), (90, "_ZN13MtxTouchPanel22GetHitStartTouchRectIDEi", 1),
          (91, GC + "18GetLayoutDataParamEii", 2)]
MEMBER_HOOKS = [(80, MC + "13CreateJobListEP13MEMBER_STATUS", 0), (81, GC + "9ChangeJobER13MEMBER_STATUSi", 1),
                (82, MC + "23CreateSelectAbilityListEP13MEMBER_STATUS", 0)]
# Path counters (address -> name).
AT = {
    0x3E5288: "cmd_job_pair", 0x3E5384: "cmd_job_one", 0x3E53B4: "cmd_set_pair", 0x3E5550: "cmd_set_one",
    0x3E5744: "cmd_learn_pair", 0x3E5854: "cmd_learn_one", 0x3E57BC: "cmd_spell", 0x3E5908: "cmd_flag",
    0x3E589C: "cmd_add", 0x3E58DC: "cmd_job_mask",
    0x3F7048: "imm_itemctrl", 0x3F7134: "imm_formation", 0x3F7158: "imm_shop_top", 0x3F7184: "imm_job",
    0x3F71DC: "imm_change_job", 0x3F72D4: "imm_release", 0x3F7930: "imm_set_ability", 0x3F7350: "imm_item_row",
    0x3F7700: "imm_item_odd", 0x3F73D8: "imm_magic_list", 0x3F74A8: "imm_equip_atc",
    0x3F77A8: "imm_equip_strong", 0x3F74D8: "imm_status", 0x3F7508: "imm_close", 0x3F752C: "imm_help_back",
    0x3F7548: "imm_help_next", 0x3F757C: "imm_help_cfg", 0x3F784C: "imm_shop_list", 0x3F78B8: "imm_shop_sell",
    0x3F7684: "imm_name", 0x3F76D8: "imm_worldmap",
    0x3F97B0: "str_full", 0x3F97EC: "str_off0", 0x3F98D4: "str_sort0", 0x3F9904: "str_equip0", 0x3F9A4C: "str_sort4",
    0x3F9A70: "str_dual", 0x3F9B90: "str_one_weapon", 0x3F9F0C: "str_pick", 0x3F9FCC: "str_pick_equip",
    0x3F9CB8: "str_revert", 0x3F9D4C: "str_armour", 0x3F9D48: "str_revert_equip1", 0x3F9D28: "str_revert_equip0",
    0x3F9CA0: "str_two", 0x3F9E8C: "str_done",
    0x403084: "esa_full", 0x4030D4: "esa_strong",
    0x4031B8: "ms_start", 0x4032A4: "ms_vertical", 0x40331C: "ms_horizontal", 0x403218: "ms_release",
    0x4032EC: "ms_cancel", 0x403238: "ms_out", 0x4031C4: "ms_wrap", 0x4032C0: "ms_in", 0x4032D0: "ms_stop",
    0x4032D8: "ms_step",
    0x403380: "tap_scan", 0x403400: "tap_rect", 0x403450: "tap_hit", 0x403420: "tap_none",
    0x403574: "ccm_left", 0x4035A0: "ccm_right", 0x40357C: "ccm_right_test", 0x4034B4: "ccm_start",
}
NCMDTAB = 16
NLINK = 28  # the link table bytes (2 + 6 * 4, padded)
NPAS = 0x90
RBLOB = ((0x32, 2), (0x5C, 0x50), (0x2F4, 0x1C))  # roster byte ranges the state carries


def s32(v):
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v >> 31 else v


def default_state():
    return None  # (the older cases: zero tables / roster bytes, counts 0, touch6 0, g_ActivePartyCount 5)


def write_state(w, st):
    if st is None:
        w.append(struct.pack("<i", 0))
        return
    w.append(struct.pack("<i", 1))
    w.append(struct.pack("<3i", st["nmagic"], st["ncmd"], st["npas"]))
    w.append(st["cmdtab"])
    w.append(st["pastab"])
    for r in st["roster"]:
        w.append(r)
    w.append(st["pability"])
    w.append(struct.pack("<4i", st["menu_mode"], st["teleport"], st["touch6"], st["active"]))
    w.append(st["link"])


def gen_cases(n_cases, seed, msize, nitems, nmagic, bagsnap, nrv, npoke, narg, m84, m85):
    base = m85.gen_cases(n_cases, seed + 8611, msize, nitems, nmagic, bagsnap, nrv, npoke, narg, m84)
    rng = random.Random(seed * 1013 + 86)

    def small(lo, hi):
        return rng.randrange(lo, hi + 1)

    def word():
        return rng.choice((0, 1, small(0, 31), small(-50, 50), rng.getrandbits(32) - (1 << 31), -1))

    def fbits(v):
        return struct.unpack("<i", struct.pack("<f", float(v)))[0]

    for c in base:
        party, slots = c["party"], c["slots"]
        filled = [i for i in range(8) if slots[party * 8 + i] != -1]
        # The command / passive tables.
        cmdtab = bytearray(NCMDTAB * 0x30)
        for i in range(NCMDTAB):
            r = memoryview(cmdtab)[i * 0x30:(i + 1) * 0x30]
            struct.pack_into("<H", r, 0x1E, rng.choice((0, 2, 4, 0x2000, rng.getrandbits(16))))
            struct.pack_into("<I", r, 0x20, rng.choice((1 << small(0, 19), 1 << small(0, 19), 1 << small(1, 12), 0,
                                                        rng.getrandbits(20), 1)))
            r[0x2A] = rng.choice((0, 0, 0, 1, 2, 4, small(0, 255)))
            r[0x2B] = small(0, 255)
            r[0x2C] = rng.choice((1, 3, 5, 7, 7, 0, 2, 4, small(0, 255)))
        pastab = bytearray(NPAS * 0x30)
        for i in range(NPAS):
            r = memoryview(pastab)[i * 0x30:(i + 1) * 0x30]
            r[0x16] = rng.choice((0, small(1, NCMDTAB - 1), small(1, NCMDTAB - 1), small(0, NCMDTAB - 1)))
            struct.pack_into("<H", r, 0x18, rng.choice((0, 1, 1, 2, rng.getrandbits(16))))
            r[0x24] = rng.choice((0, 0, 0, 4, 8, 1, 2, small(0, 255)))
        roster = []
        for mi in range(24):
            b = bytearray(2 + 0x50 + 0x1C)
            b[0] = rng.choice((0, 1, 2, 4, 0xFF, small(0, 255)))
            b[1] = rng.choice((0, 1, 1, 2))
            for k in range(0x50):
                b[2 + k] = rng.choice((0, 0, 0xFF, rng.getrandbits(8), 1 << small(0, 7)))
            t = memoryview(b)[2 + 0x50:]

            def ids(off):
                n = rng.choice((0, 1, 2, 3, 4, 5, 6, 6, -1, small(-2, 6) if off == 0 else small(-2, 8)))
                struct.pack_into("<h", t, off, n)
                for k in range(6):
                    struct.pack_into("<h", t, off + 2 + 2 * k, rng.choice((0, small(1, NPAS - 1), small(1, NPAS - 1),
                                                                           small(0, 0x7F), -1, -small(1, 300))
                                                                          if off == 0xE else
                                                                          (0, small(1, NPAS - 1), small(0, 0x7F))))
            ids(0)       # +0x2f4 count, +0x2f6 ids (>= 0: the original indexes the table with them)
            ids(0xE)     # +0x302 count, +0x304 ids (< 1 skipped)
            roster.append(bytes(b))
        st = {"nmagic": rng.choice((0, 8, 40, 64, small(0, 64))), "ncmd": rng.choice((NCMDTAB, NCMDTAB, 0, small(1, 16))),
              "npas": rng.choice((NPAS, NPAS, 0x84, 0x81, small(0, NPAS), 40)),
              "cmdtab": bytes(cmdtab), "pastab": bytes(pastab), "roster": roster,
              "pability": bytes(rng.choice((0, 0, 0xFF, rng.getrandbits(8))) for _ in range(48)),
              "menu_mode": rng.choice((3, 3, 0, 1)), "teleport": rng.choice((0, 1)), "touch6": rng.choice((0, 1, 1)),
              "active": rng.choice((5, 5, 5, 0, 3, 7, 8, small(0, 8)))}
        # The spell link table ([GameClass+0x4de68]: s16be count, then {s16be spell, s16be implied}; implied < spell:
        # no cycle).
        links = []
        for _k in range(rng.choice((0, 0, 1, 3, 6))):
            a = small(1, 63)
            links.append((a, small(0, a - 1)))
        lk = struct.pack(">h", len(links)) + b"".join(struct.pack(">hh", a, b) for a, b in links)
        st["link"] = lk + bytes(NLINK - len(lk))
        c["m86"] = st
        # The shop block for page 13 (kind, count, ids from the case's items).
        s4 = c["m84"]
        cnt = rng.choice((0, 1, 3, 6, small(0, 10)))
        s4["shop"] = [0, cnt, 0, 0, 0] + [rng.choice((0,) + tuple(c["item_ids"])) if k < cnt else 0 for k in range(64)]
        # The M86 image fields.
        img = bytearray(c["img"])

        def put(off, v):
            img[off:off + 4] = struct.pack("<i", s32(v))

        def field(kind):
            if kind == "c0c":
                return rng.choice((13, 0, 3, 13))
            if kind == "next":
                return rng.choice((-1, -1, 2, 3, 3, 0, 1, small(0, 13)))
            if kind == "cur":  # (page 2 reads the job list word +0x370 + 4 * +0x28)
                return rng.choice((0, 0, 1, 2, small(0, 10), 64, small(40, 100)))
            if kind == "b01":
                return rng.choice((0, 0, 1, 1, 2))
            if kind == "back":
                return rng.choice((0, 3, 4, 5, 6, 8, 8, 13, 2, 1, 7, 9, 10, 11, 14, 15, 16, 17))
            if kind == "name":
                return small(0, 23)
            if kind == "slide":
                return rng.choice((0, 1, 2, 3, 4, 5, 6, 0, 1, 2, 3, 5, 5, 7, -1))
            if kind == "bd4":
                return rng.choice((0, 0x50, 0x51, -0x51, 0x27F, 0x280, -0x280, -0xA0, 0xA0, -0x140, small(-700, 700),
                                   word()))
            if kind == "bd8":
                return rng.choice((1, -1, 1, -1, 0, 2, small(-3, 3)))
            if kind == "fpos":
                return fbits(small(-50, 700)) if rng.random() < 0.95 else rng.getrandbits(32)
            if kind == "pick":
                return small(0, 23)
            return word()

        F86 = [(0xC, "c0c"), (0x44, "next"), (0x28, "cur"), (0x5F0, "b01"), (0x898, "back"), (0x5E0, "name"),
               (0xBD0, "slide"), (0xBD4, "bd4"), (0xBD8, "bd8"), (0xBDC, "fpos"), (0xBE0, "fpos"), (0x2B4, "b01")] + [
            (0x370 + 4 * k, "pick") for k in range(11)]
        for off, kind in F86:
            put(off, field(kind))
        c["img"] = bytes(img)
        # The ops.
        weights = [56] * 6 + [57] * 14 + [58] * 6 + [59] * 3 + [60] * 6 + [61] * 3 + [62] * 4
        ops = []
        for _o in range(small(1, 14)):
            op = rng.choice(weights)
            a = [0] * narg
            if op in MEMBER_ARG_OPS:
                a[0] = rng.choice([slots[party * 8 + i] for i in filled] + [small(0, 23)])
            elif op == 57:
                a = [rng.choice((0, 1, 2, 2, 3, 4, 4, 4, 5, 5, 5, 6, 7, 8, 9, 10, 11, 12, 12, 13, 13, 14, 15, 16, 17, -1)),
                     rng.choice((0, 1)), rng.choice((0, 1)), 0]
            elif op == 62:
                a[0] = rng.choice((0x9A, 0xA4, 0x41, small(0, 0x100)))
            pokes = []
            for _p in range(rng.choice((0, 0, 1, 2, 3))):
                r = rng.random()
                if r < 0.6:
                    off, kind = rng.choice(F86)
                    pokes.append((off, field(kind)))
                elif r < 0.75:
                    pokes.append((13 << 16 | small(0, 1), rng.choice((0, 1)) if True else 0))
                elif r < 0.85:
                    pokes.append((3 << 16, rng.choice((0, 1, 1))))
                elif r < 0.92:
                    pokes.append((7 << 16 | small(0, nitems), rng.choice((0, 1, 97, 98, 99, 100))))
                else:
                    pokes.append((12 << 16 | (small(0, 23) * 5 + small(0, 4)), rng.choice((0,) + tuple(c["item_ids"]))))
            pokes = [(f, (v if f != (13 << 16 | 1) else rng.choice((5, 0, 3, 8)))) for f, v in pokes]
            rv = [rng.choice((0, 0, 0, 1, 1, small(0, 9), small(-3, 3), 0xC0C, word() if rng.random() < 0.1 else 2))
                  for _ in range(nrv)]
            if op == 60:  # GetPosition (x, y) near the start point
                x0 = struct.unpack("<f", struct.pack("<i", s32(struct.unpack_from("<i", img, 0xBDC)[0])))[0]
                y0 = struct.unpack("<f", struct.pack("<i", s32(struct.unpack_from("<i", img, 0xBE0)[0])))[0]
                bx = int(x0) if x0 == x0 and abs(x0) < 1e6 else 0
                by = int(y0) if y0 == y0 and abs(y0) < 1e6 else 0
                rv[0] = bx + rng.choice((0, 3, -3, 7, 8, -8, 0x50, 0x51, -0x51, 200, small(-300, 300)))
                rv[1] = by + rng.choice((0, 3, 7, 8, -8, 20, small(-300, 300)))
            elif op == 61:
                rv[0] = rng.choice((0, 1, 4, 5, 6, small(0, 10)))
                rv[1] = rng.choice((-1, 0, 1, small(0, 7)))
            elif op == 62:
                x, w, y, h = small(0, 600), small(0, 200), small(0, 400), small(-50, 100)
                mid = y + (abs(h) // 2) * (1 if h >= 0 else -1)
                rv[0] = rng.choice((0, 1, 4, 5, 6, small(0, 10)))
                rv[1] = rng.choice((x + small(0, 28), x + small(0, 28), x + w + small(-30, 0), x + w + small(-30, 0),
                                    small(0, 800)))
                rv[2] = rng.choice((mid + small(-11, 11), mid + small(-11, 11), mid + small(-14, 14), small(0, 500)))
                rv[3], rv[4], rv[5], rv[6] = x, w, y, h
            ops.append({"op": op, "a": a, "pokes": pokes[:npoke], "rv": rv})
        c["ops"] = ops
    return base
