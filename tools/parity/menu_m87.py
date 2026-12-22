"""menu_m87.py -- Milestone 87 ops for emu_menu.py: MenuClass's top menu (MenuSelectFunc), the Job page (JobFunc,
CreateJobList, keep_jobStatus, back_jobStatus, GetMemberJobLvMax), the Ability page (AbilityFunc,
CreateSelectAbilityList) and GameClass::ChangeJob (both), IsJobAllMaster, IsLearnJob, SetMemberSlotAbility
(game/menu_job.cpp).

The M87 cases come from their own seeded stream (a Milestone 86 base case drawn with another seed, then the M87 fields
and ops) and are appended after the M83 .. M86 cases (which replay unchanged). Each case also carries the M87 state (the
older cases carry its zero defaults): the job table (GameClass+0x4ddc8 count, [GameClass+0x4ddd0] NJOB records of
0x98), the jobs the party has (GameClass+0x21524, 4 bytes), the roster's +0x34 (job), +0xbc..+0xef (the job flags,
job points +0xc0, job levels +0xc4 + j, job masters +0xd8 + j) and +0x1d4..+0x1ef (the job stats), g_IsE3Mode, and the
top menu widget's two items (GetItem(0) / GetItem(1) of [MenuClass+0xc10]: +0xac count, +0xf flag, +0xd8 forced entry,
+0xb0 table of 8 entries (ids 1..8 / 9..16), +0xe0 current) with their entries' +0xf / +0xb4 / +0xb8 bytes.

Hooked (and logged; each answers the op's next scripted value): MtxAnmCtrl::SetParentData (92: anm, parent). Since
Milestone 90 the Milestone 88 helpers (kinds 93..102: SortMemberSelectAbilityList, MakeList_AbilitySetCheck,
IsAbilitySetCheck, IsEquipChangeAbility, ReleaseMemberSlotAbility, IsSetMemberSlotAbility, CheckRemoveAbilityEquipChange,
IsSetMemberSlotAbilityToUpper, MenuKeySelect, SetDialogSelectSE) run for real on both sides. During M87 ops ReadPlayerJobModel's log (49) also
carries the member's job byte +0x34 at the call, and MenuWidget::GetItem(w, n) answers the second item for n != 0.
Run for real during M87 ops (their older hooks only answer outside them): MenuSelectFunc (15), JobFunc (16),
AbilityFunc (17), SelectMember (27), IsEquip (67), SetEquipStrong (73), CreateJobList (80), ChangeJob (81),
CreateSelectAbilityList (82); and always: IsJobAllMaster, IsLearnJob, GetJobData, GetMemberJobLvMax, keep_jobStatus /
back_jobStatus, SetMemberSlotAbility, CreateMemberSelectAbilityList, EquipTakeOffAll, IsEquipTakeOffAll,
SetEquipStrongForAbility, GetMemberNum, IsDialogExec, GetPartyMemberID / Data / IDList, MATH_MIN / MAX.

Generator constraints (both sides): the current member +0x38 and the ability page's next member +0x3c are filled
party slots (the original reads their MEMBER_STATUS; a NULL one is read at address 0); the job count stays <= 15 (at
most 14 jobs listed: the job models use the anm slots 8..21) and the job list words +0x370.. stay 0..23 (inside the
NJOB records); the item tables' first +0xac entries are never NULL and +0xac stays 0..8; the ability page's cursors
+0x28 / +0x2c stay 0..20 (inside the member's set slots / the select list); the scripted answers stay small (a
SetMemberSlotAbility slot from IsSetMemberSlotAbilityToUpper or a MenuKeySelect cursor of 0xc0c would index outside
the member / the list); passive ids stay inside the 0x90-record table.
"""
import random
import struct

MC = "_ZN9MenuClass"
GC = "_ZN9GameClass"
MS = "ER13MEMBER_STATUS"
OPS = [  # (op, name, symbol, return kind, this)
    (63, "MenuSelectFunc", MC + "14MenuSelectFuncEv", "b", "M"),
    (64, "JobFunc", MC + "7JobFuncEv", "b", "M"),
    (65, "AbilityFunc", MC + "11AbilityFuncEv", "b", "M"),
    (66, "CreateJobList", MC + "13CreateJobListEP13MEMBER_STATUS", "v", "M"),
    (67, "CreateSelectAbilityList", MC + "23CreateSelectAbilityListEP13MEMBER_STATUS", "v", "M"),
    (68, "ChangeJob3", GC + "9ChangeJob" + MS + "ib", "b", "G"),
    (69, "ChangeJob", GC + "9ChangeJob" + MS + "i", "b", "G"),
    (70, "IsJobAllMaster", GC + "14IsJobAllMaster" + MS, "b", "G"),
    (71, "IsLearnJob", GC + "10IsLearnJobEi", "b", "G"),
    (72, "GetMemberJobLvMax", MC + "17GetMemberJobLvMaxEi", "i", "M"),
    (73, "keep_jobStatus", MC + "14keep_jobStatusEP13MEMBER_STATUS", "v", "M"),
    (74, "back_jobStatus", MC + "14back_jobStatusEP13MEMBER_STATUS", "v", "M"),
    (75, "SetMemberSlotAbility", GC + "20SetMemberSlotAbility" + MS + "ii", "b", "G"),
]
M87_OPS = tuple(o[0] for o in OPS)
MEMBER_ARG_OPS = (66, 67, 68, 69, 70, 73, 74, 75)  # (the first argument is a MEMBER_STATUS *, then a[1], a[2])
RANGES = {
    "MenuSelectFunc": (0x3FC4E8, 0x3FCC5C),
    "JobFunc": (0x3FCC5C, 0x3FD5B8),
    "AbilityFunc": (0x3FD5B8, 0x3FE0C0),
    "CreateJobList": (0x3F907C, 0x3F92F8),
    "CreateSelectAbilityList": (0x3F93F8, 0x3F952C),
    "ChangeJob3": (0x3E394C, 0x3E3A6C),
    "ChangeJob": (0x3E0F74, 0x3E0F90),
    "IsJobAllMaster": (0x3E3A6C, 0x3E3AF8),
    "IsLearnJob": (0x3E3DCC, 0x3E3E00),
    "GetMemberJobLvMax": (0x402A38, 0x402B8C),
    "keep_jobStatus": (0x402750, 0x4027A8),
    "back_jobStatus": (0x4027A8, 0x4028B4),
    "SetMemberSlotAbility": (0x3E1528, 0x3E1680),
}
# Proven dead:
# - MenuSelectFunc 0x3fc780 / 0x3fc784 (`str w23, [x20]` at the pick): on that path w23 was loaded from [x20]
#   (MenuClass+0x38) at 0x3fc6e8 / 0x3fc71c and nothing in between writes +0x38 (KeyTrigger / ReserveSE are hooked,
#   GetPartyMemberID only reads), so `cmp w23, w8; b.eq` at 0x3fc778 always branches past it.
DEAD = {0x3FC780, 0x3FC784}
REAL_KINDS = (15, 16, 17, 27, 67, 73, 80, 81, 82)
# Milestone 90: the Milestone 88 helpers (GameClass::SortMemberSelectAbilityList, MakeList_AbilitySetCheck,
# IsAbilitySetCheck, IsEquipChangeAbility, ReleaseMemberSlotAbility, IsSetMemberSlotAbility,
# CheckRemoveAbilityEquipChange, IsSetMemberSlotAbilityToUpper, MenuClass::MenuKeySelect, GameClass::SetDialogSelectSE;
# log kinds 93..102) run for real on both sides (VERIFIED in emu_abil); [GameClass+0x4dee8] (the dialog widget) is
# NULL (StartDialog is hooked: no dialog exists).
SIMPLE = []
MEMBER_HOOKS = []
# Path counters (address -> name).
AT = {
    # MenuSelectFunc
    0x3FC5A0: "top_page_member", 0x3FCBC4: "top_open", 0x3FCB08: "top_cmd_ng", 0x3FCAF4: "top_save_q", 0x3FC8C0: "top_toggle0",
    0x3FCA90: "top_close", 0x3FCB60: "top_cmd_move", 0x3FCC04: "top_cmd_tap", 0x3FC674: "top_item_cur", 0x3FC684: "top_item1_cur",
    0x3FC690: "top_item_d8", 0x3FC6D4: "top_marks", 0x3FC708: "top_widget_pick",
    0x3FC9A0: "top_toggle1", 0x3FCAC0: "top_back_top", 0x3FCB9C: "top_back_page", 0x3FC884: "top_prev", 0x3FCB90: "top_next",
    0x3FCC54: "top_tap_member",
    # JobFunc
    0x3FCD1C: "jb_cmd_ok", 0x3FCEE4: "jb_cmd_tap", 0x3FCFE4: "jb_release", 0x3FD428: "jb_member_list",
    0x3FD2E8: "jb_cmd_lr", 0x3FD218: "jb_all_master", 0x3FCFA8: "jb_all_master_slide", 0x3FCD74: "jb_list_back",
    0x3FD154: "jb_preview", 0x3FD20C: "jb_preview_other", 0x3FD084: "jb_anime0", 0x3FD380: "jb_master_ask",
    0x3FD3E4: "jb_right", 0x3FD474: "jb_left", 0x3FD4F0: "jb_up_down", 0x3FD500: "jb_row_mid", 0x3FD57C: "jb_row_low",
    0x3FD590: "jb_row_low2", 0x3FD568: "jb_down_mid", 0x3FD548: "jb_tap", 0x3FD5B0: "jb_move",
    0x3FCDC8: "jb_ng", 0x3FCEB4: "jb_change_full", 0x3FCFBC: "jb_change_ok", 0x3FCF6C: "jb_detail",
    0x3FD08C: "jb_preview_back", 0x3FCE1C: "jb_master_yes", 0x3FCE30: "jb_master_no", 0x3FD40C: "jb_member_ng",
    # AbilityFunc
    0x3FD6B4: "ab_sort0", 0x3FD774: "ab_sort1", 0x3FD7CC: "ab_reenter", 0x3FD810: "ab_locked", 0x3FD914: "ab_free",
    0x3FD930: "ab_slide", 0x3FD9A8: "ab_member", 0x3FDBB8: "ab_member_strong", 0x3FDA18: "ab_release",
    0x3FDAE4: "ab_set", 0x3FDC98: "ab_set_upper", 0x3FDB54: "ab_busy", 0x3FDCD4: "ab_ng", 0x3FDD24: "ab_slot_tap",
    0x3FDF2C: "ab_key_select", 0x3FDF98: "ab_scroll", 0x3FDC54: "ab_back_full", 0x3FDFD4: "ab_back_ok",
    0x3FDD64: "ab_back_free", 0x3FE008: "ab_back_strong", 0x3FDBAC: "ab_prev", 0x3FDFFC: "ab_next",
    0x3FE078: "ab_slide4", 0x3FE088: "ab_icon", 0x3FE0AC: "ab_swipe", 0x3FDE20: "ab_open_list", 0x3FDDF4: "ab_job_slot",
    0x3FDF10: "ab_cursor", 0x3FDEC4: "ab_skip", 0x3FDD08: "ab_list_page1",
    # the rest
    0x3F9150: "cjl_add", 0x3F91CC: "cjl_swap", 0x3F92B4: "cjl_own", 0x3F92BC: "cjl_none", 0x3F94F8: "csal_tail",
    0x3F94D0: "csal_vec", 0x3E3998: "cj_unbag", 0x3E399C: "cj_bag", 0x3E39C8: "cj_key", 0x3E3AE4: "jam_no",
    0x3E3AEC: "jam_end", 0x402B78: "lvmax", 0x4027F8: "back_slot0", 0x402884: "back_slot5", 0x3E15C8: "sma_clear",
    0x3E1604: "sma_one", 0x3E1664: "sma_wide", 0x3E15A0: "sma_head", 0x3E1638: "sma_vec",
}
NJOB = 32
RBLOB87 = ((0x34, 1), (0xBC, 0x34), (0x1D4, 0x1C))  # roster byte ranges the state carries
POKE87 = ((0x34, 1), (0xBC, 1), (0xC0, 4), (0xC5, 1), (0x12C, 1), (0x302, 2), (0x304, 2), (0x306, 2), (0x308, 2),
          (0x30A, 2), (0x2F4, 2))


def s32(v):
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v >> 31 else v


def write_state(w, st):
    if st is None:
        w.append(struct.pack("<i", 0))
        return
    w.append(struct.pack("<i", 1))
    w.append(struct.pack("<i", st["njob"]))
    w.append(st["jobs"])
    w.append(st["open"])
    for r in st["roster"]:
        w.append(r)
    w.append(struct.pack("<i", st["e3"]))
    for it in st["items"]:
        w.append(struct.pack("<3i", it["ac"], it["f"], it["d8"]))
    w.append(struct.pack("<8i", *st["b1"]))
    w.append(struct.pack("<i", st["e1"]))
    for e in st["ent"]:
        w.append(struct.pack("<3i", *e))


def gen_cases(n_cases, seed, msize, nitems, nmagic, bagsnap, nrv, npoke, narg, m84, m85, m86):
    base = m86.gen_cases(n_cases, seed + 8711, msize, nitems, nmagic, bagsnap, nrv, npoke, narg, m84, m85)
    rng = random.Random(seed * 1013 + 87)

    def small(lo, hi):
        return rng.randrange(lo, hi + 1)

    def word():
        return rng.choice((0, 1, small(0, 31), small(-50, 50), rng.getrandbits(32) - (1 << 31), -1))

    for c in base:
        party, slots = c["party"], c["slots"]
        filled = [i for i in range(8) if slots[party * 8 + i] != -1]
        s6 = c["m86"]
        # The passive records' slot sizes (+0x10) and groups (+0x14 / +0x15) (SetMemberSlotAbility,
        # CreateMemberSelectAbilityList).
        pas = bytearray(s6["pastab"])
        for i in range(m86.NPAS):
            r = memoryview(pas)[i * 0x30:(i + 1) * 0x30]
            r[0x10] = rng.choice((0, 1, 1, 1, 2, 2, 3, small(0, 6)))
            r[0x14] = rng.choice((0, 0, 0, small(1, 4)))
            r[0x15] = small(0, 9)
        wide = rng.sample(range(1, m86.NPAS), 3)  # (abilities wider than 16 slots: the vector fill)
        for i in wide:
            pas[i * 0x30 + 0x10] = small(17, 24)
        s6["pastab"] = bytes(pas)
        # The job table.
        njob = rng.choice((15, 15, 12, 8, 1, 0, small(0, 15)))
        jobs = bytearray(NJOB * 0x98)
        for j in range(NJOB):
            r = memoryview(jobs)[j * 0x98:(j + 1) * 0x98]
            r[0x10] = rng.choice((0xFF, 0xFF, 1, 2, 4, 0, small(0, 255)))
            r[0x90] = rng.choice((small(0, 20), small(0, 20), 5, 255, small(0, 255)))
            r[0x91] = rng.choice((1, 1, 0, 3, small(0, 255)))
        jopen = bytes(rng.choice((0xFF, 0xFF, 0, small(0, 255))) for _ in range(3)) + b"\0"
        roster = []
        for _m in range(24):
            b = bytearray(1 + 0x34 + 0x1C)
            b[0] = rng.choice((1, 2, small(0, 14), small(0, 23)))
            t = memoryview(b)[1:1 + 0x34]  # +0xbc..
            t[0] = rng.choice((1, 1, 1, 0, 3, small(0, 255)))
            t[4:8] = struct.pack("<i", rng.choice((0, 1, 2, 5, -1, small(-3, 50))))
            for k in range(20):
                t[8 + k] = rng.choice((0, 1, 5, 19, 20, 20, 20, 0x80, small(0, 255)))   # +0xc4 + j (levels)
                t[0x1C + k] = rng.choice((0, 1, 19, 20, 0x13, 0x14, small(0, 255)))   # +0xd8 + j
            t[9] = rng.choice((0, 0, 20, small(0, 255)))  # +0xc5 (the all-master notice shown)
            for k in range(7):
                b[1 + 0x34 + 4 * k:1 + 0x34 + 4 * k + 4] = struct.pack("<i", rng.choice((0, 10, 99, small(0, 999))))
            roster.append(bytes(b))
        items = []
        for _k in range(2):
            items.append({"ac": rng.choice((0, 1, 3, 5, 8, small(0, 8))), "f": rng.choice((0, 1, 1, small(0, 255))),
                          "d8": rng.choice((0, 0, 0, small(1, 8)))})
        items[1]["d8"] = rng.choice((0, 0, 0, small(9, 16)))
        b1 = [small(9, 16) for _ in range(8)]
        ent = [[rng.choice((0, 1, 1, small(0, 255))), small(0, 2), small(0, 2)] for _ in range(16)]
        st = {"njob": njob, "jobs": bytes(jobs), "open": jopen, "roster": roster, "e3": rng.choice((0, 0, 0, 1)),
              "items": items, "b1": b1, "e1": rng.choice((0, small(9, 16))), "ent": ent}
        c["m87"] = st
        c["b0"] = [small(1, 8) for _ in range(8)]
        # The image fields.
        img = bytearray(c["img"])

        def put(off, v):
            img[off:off + 4] = struct.pack("<i", s32(v))

        def field(kind):
            if kind == "sub_m":
                return rng.choice((0, 0, 1, 1, 2))
            if kind == "sub_j":
                return rng.choice((0, 0, 1, 1, 1, 2, 2, 10, 10, 3, 11, -1))
            if kind == "sub_a":
                return rng.choice((0, 0, 0, 1, 1, 1, 20, 21, 22, 23, 2, 24, -1))
            if kind == "cmd":
                return rng.choice((0, 1, 2, 3, 4, 5, 6, 7, 8, 9, small(0, 11), -1))
            if kind == "bits":
                return rng.choice((-1, -1, 0x3FF, 0x2FE, rng.getrandbits(16), word()))
            if kind == "pick":
                return rng.choice((0, 0x33 + small(0, 10), 0x45, 0x46, 0x47, 0x186, 0x187, 0x188, 0x189, 0x18A,
                                   0x4E20 + small(0, 15), 0x4E20 + small(0, 7), 0x2710 + small(0, 12), 0x2710 + 0x2710,
                                   0x4E1F, small(0, 0x200)))
            if kind == "cur":
                return small(0, 20) if rng.random() < 0.9 else rng.choice((0, 1, 2))
            if kind == "cur24":
                return rng.choice((0, 0, 1, small(0, 13)))
            if kind == "slot":
                return rng.choice(filled)
            if kind == "jl":
                return rng.choice((1, 2, small(0, 14), small(0, 23)))
            if kind == "n":
                return rng.choice((0, 1, 2, 3, 4, 5, 8, 9, 12, 14, small(0, 14)))
            if kind == "b01":
                return rng.choice((0, 0, 1, 1, 2))
            if kind == "bd0":
                return rng.choice((0, 0, 4, 1))
            if kind == "rowh":
                return rng.choice((0x30, 40, small(1, 80)))
            if kind == "wid":
                return rng.choice((1, 1, 1, 0))
            if kind == "eq":
                return rng.choice((0, 0) + tuple(c["item_ids"]) + (small(0, 0x1FF),))
            if kind == "pid":  # (a passive id inside the table, or none)
                return rng.choice((0, 0, small(1, m86.NPAS - 1), small(1, m86.NPAS - 1), -1, small(-300, 0)))
            return word()

        F87 = [(0x40, "sub_j"), (0x20, "cmd"), (0x1C, "bits"), (0xBA8, "pick"), (0xBAC, "pick"), (0x24, "cur24"),
               (0x28, "cur"), (0x2C, "cur"), (0x38, "slot"), (0x3C, "slot"), (0x3C0, "n"), (0x2D0, "n"), (0x3D0, "n"),
               (0x5F0, "b01"), (0xC, "cmd"), (0x14, "cmd"), (0xBD0, "bd0"), (0xBD8, "b01"), (0xBE4, "rowh"),
               (0xBE8, "n"), (0xBF4, "rowh"), (0xBF8, "rowh")] + \
              [(0x370 + 4 * k, "jl") for k in range(20)] + [(0x694 + 4 * k, "eq") for k in range(5)] + \
              [(0x6A8 + 4 * k, "pid") for k in range(6)] + [(0x6C0, "w"), (0x6C4, "w")]
        for off, kind in F87 + [(0xC10, "wid")]:  # (the widget slot +0xc10 is an object id: set here, never poked)
            put(off, field(kind))
        c["img"] = bytes(img)
        # (the widget's picked index stays 0..7)
        c["widgets"] = [[x[0], x[1], x[2] & 7] for x in c["widgets"]]
        weights = [63] * 10 + [64] * 16 + [65] * 16 + [66] * 3 + [67] * 6 + [68] * 2 + [69] + [70] * 2 + [71] + \
            [72] * 2 + [73] + [74] * 2 + [75] * 4
        ops = []
        for _o in range(small(1, 16)):
            op = rng.choice(weights)
            a = [0] * narg
            sub = None
            if op in MEMBER_ARG_OPS:
                a[0] = rng.choice([slots[party * 8 + i] for i in filled] + [small(0, 23)])
                if op in (68, 69):
                    a[1], a[2] = rng.choice((1, 2, small(0, 23))), rng.choice((0, 1, 1))
                elif op == 75:
                    a[1] = rng.choice((0, 1, 2, small(0, 8), -1))
                    a[2] = rng.choice((1, small(1, m86.NPAS - 1), small(1, m86.NPAS - 1), 0, -1))
                    if rng.random() < 0.2:  # (a wide ability on a long slot row)
                        a[1], a[2] = small(0, 3), rng.choice(wide)
            elif op == 71:
                a[0] = rng.choice((small(0, 0x13), small(0, 0x13), 0x14, -1, small(0, 40)))
            elif op == 72:
                a[0] = small(0, 23)
            elif op == 63:
                sub = field("sub_m")
            elif op == 64:
                sub = field("sub_j")
            elif op == 65:
                sub = field("sub_a")
            forced = None
            pokes = []
            if sub is not None:
                pokes.append((0x40, sub))
            if op == 64 and rng.random() < 0.4:  # (the job list's cursor)
                pokes += [(0x40, 1), (0x3C0, small(2, 14)), (0x28, small(0, 13)), (0xBA8, 0), (0xBD0, 0)]
            if op == 65 and rng.random() < 0.4:  # (the set slots, members may change)
                pokes += [(11 << 16 | 1, 0), (0x40, 0), (0xBA8, rng.choice((0, 0, 0x2710 + small(0, 8))))]
            elif op == 65 and rng.random() < 0.3:  # (the list, a pick; the member has 8 set slots)
                fs = rng.choice(filled)
                pokes += [(0x40, 1), (0x2C, small(1, 3)), (0xBA8, 0), (0x38, fs),
                          (15 << 16 | (slots[party * 8 + fs] * 64 + 5), 8)]
                if rng.random() < 0.5:  # (its select list first; then confirm)
                    ops.append({"op": 67, "a": [slots[party * 8 + fs], 0, 0, 0], "pokes": [], "rv": [0] * nrv})
                    upper = [0, 0, 1, 0, 0, 0, 0, 0, small(0, 3)]
                    forced = upper + [0] * (nrv - len(upper))
            if op == 65 and rng.random() < 0.1:  # (a key on the waiting sub 20 with the job page asked for)
                pokes += [(0x40, 20), (0x14, 2), (3 << 16, 1)]
            if op == 64 and rng.random() < 0.3:  # (a job tap off the cursor)
                pokes += [(0x40, 1), (0x3C0, 14), (0x28, 0), (0xBA8, 0x4E21 + small(0, 12)), (0xBD0, 0)]
            if op == 63 and rng.random() < 0.3:  # (a member tap)
                pokes += [(0x40, 1), (0xBAC, 0x4E20 + small(0, 7))]
            if op == 64 and rng.random() < 0.15:  # (a command tap)
                pokes += [(0x40, 0), (0xBA8, 0x45 + small(0, 1)), (0x24, small(0, 1))]
            if op == 75 and a[2] in wide:
                pokes.append((15 << 16 | (a[0] * 64 + 5), small(24, 40)))
            if op in (68, 69) and rng.random() < 0.3:  # (a negative count: the item leaves the bag)
                pokes.append((7 << 16 | small(1, nitems), rng.choice((-1, -1, -5, 0))))
            if op in (68, 69) and rng.random() < 0.05:  # (a full bag)
                pokes.append((16 << 16 | 1, rng.choice(c["item_ids"])))
            for _p in range(rng.choice((0, 1, 2, 3))):
                r = rng.random()
                if r < 0.55:
                    off, kind = rng.choice(F87)
                    pokes.append((off, field(kind)))
                elif r < 0.7:
                    k = small(0, len(POKE87) - 1)
                    off, size = POKE87[k]
                    v = rng.choice((0, 1, 2, 5, 0x14, -1, small(0, 23)))
                    if off == 0x302:
                        v = small(-2, 8)
                    pokes.append((15 << 16 | (rng.choice(([slots[party * 8 + i] for i in filled])) * 64 + k), v))
                elif r < 0.8:
                    pokes.append((14 << 16 | small(0, 3), rng.choice((0, 1, 0xFF, small(0, 255)))))
                elif r < 0.88:
                    pokes.append((11 << 16 | rng.choice((1, 2)), rng.choice((0, 0, 1, 2, 3))))
                elif r < 0.94:
                    pokes.append((3 << 16, rng.choice((0, 1))))
                else:
                    pokes.append((2 << 16 | (small(0, 2) * 3 + rng.choice((0, 2))), rng.choice((0, 1, small(0, 7)))))
            # (the widget's picked index stays 0..7)
            pokes = [(f, (v & 7) if (f >> 16 == 2 and (f & 0xFFFF) % 3 == 2) else v) for f, v in pokes]
            neg = (-1, -1, -2) if op == 65 else ()
            rv = [rng.choice((0, 0, 0, 1, 1, small(0, 9), small(-3, 3), -1, 0x64, 0x65, 0x67, small(0, 20)) + neg)
                  for _ in range(nrv)]
            if forced is not None:
                rv = forced
            ops.append({"op": op, "a": a, "pokes": pokes[:npoke], "rv": rv})
        c["ops"] = ops
    return base


# Milestone 91 (CLAUDE.md "Rare-path test cases"): AbilityFunc's rare paths as fixed, hand-built directed cases, outside
# the random streams (their count never depends on the random mix). Each block takes template cases (an unchanged M87
# case drawn with a fixed seed of its own, DIRECTED_SEED; only its tables / roster are used) and replaces the ops and
# the passive table's equipment bits with a fixed recipe; the variants are enumerated, never drawn.
DIRECTED_SEED = 9191
DIRECTED = (  # (name, count): the path each block forces
    ("set_upper", 160),  # a list pick on the last of 8 set slots, no job commands -> IsSetMemberSlotAbilityToUpper
    ("busy_release", 40),  # the remove entry on an equipment-changing set ability: bag full -> dialog / else release
    ("busy_pick", 60),  # a list pick of an equipment-changing ability: bag full -> dialog / else set
    ("busy_cover", 60),  # a 2-slot pick covering an equipment-changing ability (CheckRemoveAbilityEquipChange)
    ("back_ok", 20),  # back with no member change (+0x4deb0 bit 0, no dialog)
    ("slot_tap", 10),  # a set slot's tap from the list (no key)
    ("sort_ab", 10),  # the sort key with the Ability page asked for
    ("list_page1", 10),  # the sorted list (sub 21) with no key and the Ability page asked for -> sub 1
    ("job_empty", 12),  # (M158, T40) the Job list with NO job (+0x3c0 = 0), Confirm fed: the original picks row 0 too
)


def directed_cases(msize, nitems, nmagic, bagsnap, nrv, npoke, narg, m84, m85, m86):
    total = sum(n for _k, n in DIRECTED)
    tmpl = gen_cases(total, DIRECTED_SEED, msize, nitems, nmagic, bagsnap, nrv, npoke, narg, m84, m85, m86)
    out = []
    t = 0

    def rv(*v):
        return list(v) + [0] * (nrv - len(v))

    def op(o, a=None, pokes=(), answers=()):
        a = list(a or [])
        return {"op": o, "a": a + [0] * (narg - len(a)), "pokes": list(pokes)[:npoke],
                "rv": rv(*answers)}

    for name, n in DIRECTED:
        for i in range(n):
            c = tmpl[t]
            t += 1
            party, slots = c["party"], c["slots"]
            filled = [k for k in range(8) if slots[party * 8 + k] != -1]
            fs = filled[i % len(filled)]
            m = slots[party * 8 + fs]
            ro = lambda k, v: (15 << 16 | (m * 64 + k), v)  # noqa: E731 (a roster field, POKE87 index k)
            pas = bytearray(c["m86"]["pastab"])
            npas = m86.NPAS
            base = [(0x40, 1), (0xBA8, 0), (0x38, fs), (11 << 16 | 2, 0)]  # (the list, no pick, no dialog up)
            ops = []
            if name == "set_upper":
                for k in range(1, npas):  # (two-slot abilities: they do not fit the last slot)
                    pas[k * 0x30 + 0x10] = 2
                ops.append(op(72, [m], pokes=[ro(5, 8), ro(10, 0)]))
                ops.append(op(67, [m]))
                ops.append(op(65, pokes=base + [(0x2C, 1 + i % 3), (0x28, 7)],
                              answers=(0, 0, 1, 0, 0, 0, 0, 0, i % 4)))
            elif name.startswith("busy"):
                full = i % 2 == 0  # (the member's weapon already 99 in the bag: IsEquipTakeOffAll fails)
                eq = [(12 << 16 | (m * 5), c["item_ids"][0]), (7 << 16 | 1, 99 if full else 1)]
                for k in range(1, npas):
                    pas[k * 0x30 + 0x22] = 0
                    pas[k * 0x30 + 0x23] = 0
                    if name == "busy_cover":
                        pas[k * 0x30 + 0x10] = 2
                q = 1 + (i // 2) % (npas - 1)  # (the equipment-changing ability)
                if name == "busy_release":
                    pas[q * 0x30 + 0x22] = 1 + i % 7
                    s = (i // 2) % 4
                    ops.append(op(72, [m], pokes=[ro(10, 0), ro(5, 8), ro(6 + s, q)] + eq))
                    ops.append(op(65, pokes=base + [(0x2C, 0), (0x28, s)], answers=(0, 0, 1)))
                elif name == "busy_pick":
                    for k in range(1, npas):
                        pas[k * 0x30 + 0x22] = 1 + (k + i) % 7
                    s = (i // 2) % 4
                    ops.append(op(72, [m], pokes=[ro(10, 0), ro(5, 8), ro(6 + s, 0)] + eq))
                    ops.append(op(67, [m]))
                    ops.append(op(65, pokes=base + [(0x2C, 1 + (i // 8) % 3), (0x28, s)], answers=(0, 0, 1)))
                else:
                    pas[q * 0x30 + 0x22] = 1 + i % 7
                    other = 1 + (q % (npas - 1))  # (a different, plain ability in slot s; q in slot s + 1)
                    s = (i // 2) % 3
                    ops.append(op(72, [m], pokes=[ro(10, 0), ro(5, 8), ro(6 + s, other), ro(7 + s, q)] + eq))
                    ops.append(op(67, [m]))
                    ops.append(op(65, pokes=base + [(0x2C, 1 + (i // 6) % 3), (0x28, s)], answers=(0, 0, 1)))
            elif name == "back_ok":  # (the member's equipment: one weapon, 1 in the bag; EquipTakeOffAll succeeds)
                ops.append(op(72, [m], pokes=[(12 << 16 | (m * 5 + k), 0) for k in range(1, 5)] +
                              [(12 << 16 | (m * 5), c["item_ids"][0]), (7 << 16 | 1, 1)]))
                ops.append(op(65, pokes=[(0x40, 0), (11 << 16 | 1, 1), (11 << 16 | 2, 0), (0xBA8, 0), (0x38, fs)],
                              answers=(0, 0, 0, 1)))
            elif name == "slot_tap":
                ops.append(op(65, pokes=[(0x40, 1), (0xBA8, 0x2710 + i % 8), (11 << 16 | 2, 0), (0x38, fs)]))
            elif name == "job_empty":  # (one host answer = 1 at position i % 6: one of them is KeyTrigger(0x100020))
                one = [0] * 6
                one[i % 6] = 1
                ops.append(op(64, pokes=[(0x40, 1), (0x3C0, 0), (0x28, 0), (0x370, 0 if i < 6 else 1), (0xBA8, 0),
                                         (0xBD0, 0), (0x24, 0), (0x38, fs), ro(1, 1), ro(3, 1)], answers=tuple(one)))
            elif name == "list_page1":
                ops.append(op(65, pokes=[(0x40, 21), (0x14, 2), (0xBA8, 0), (11 << 16 | 2, 0), (0x38, fs)],
                              answers=(1, 0, 0, 0, 0)))
            else:  # sort_ab
                ops.append(op(65, pokes=[(0x40, 1), (0x14, 2), (0xBA8, 0), (11 << 16 | 2, 0), (0x38, fs)],
                              answers=(0, 1)))
            c["m86"]["pastab"] = bytes(pas)
            c["ops"] = ops
            out.append(c)
    return out
