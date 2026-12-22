"""player_m79.py -- Milestone 79 ops for emu_charact.py: FieldClass's player tick and its predicates
(game/field_player.cpp): MovePlayer, the mode request words (SetNextMode (both), GetModeName, IsUpdateMode),
GameClass::KeyTrigger, the menu / save gates, the floor / poison step damage and the control member look.

Case state added (its own seeded stream, so the M73..M78 ops replay unchanged): the 24 members' HP (+0x118),
condition (+0x120) and max HP (+0x1f0), and one info stack per map event for IsMovePlayerActive's inlined
CheckSyncEventActive loop ([FieldClass+0xf418][i][0] -> {active, ..., parallel +0x10}, [FieldClass+0xf420][i] the
count; no common events).

Per-op inputs y[24] (both sides, applied before the op): y0 bits 0..7 GetPartyMemberData(slot) answers NULL, bit 8
the player pointer [FieldClass+0x9a68] is NULL for the op (ops 117..120), bit 9 the anime data [GameClass+0x4de70] is
NULL for the op, bit 10 appends a player_move_end trigger (0x13, 0) when the queue has room; y1 the trigger keys
GameClass+0x17548; y2 GameClass+0x3447c; y3 bytes FieldClass+0xdc31 (low) / +0xdc36 (<< 8); y4 / y5 FieldClass+0xc28
/ +0xc2c; y6 the step variable (global variable field_constant +0x2f: FieldClass+0xe7ac + 4 * byte; the other 255
words of +0xe7ac.. are 0); y7 the work variable 0 (FieldClass+0xe9ac = global 128) the hooked MoveEvent leaves;
y8..y23 eight (offset, value) pokes of the player record (offset -1: none). GameClass+0x169c8 is 0 before each op.

Hooked (and logged): FieldClass::CallCommonEvent (22: id), FieldClass::MoveEvent(int, bool) (23: index, bool;
writes y7 to FieldClass+0xe9ac), SoundCtrlClass::ReserveSE (24: id) / ReserveSE2 (25: id); GetPartyMemberData
answers member slot % 24's record (20) unless y0 makes it NULL. GetModeName's string is logged as call 26 after the
op (both sides). GetEventID, KeyTrigger, MATH_MAX / MIN, GetBuffToWord, IsCharaFlags, SelectedEvent, LoadCharaImage,
SetAnimeID and App::set / resetMemoryListType run for real.

Generator constraints (both sides, fix_pokes, applied before the op): MovePlayer's chara events (data byte 7 = 0)
each have a chara carrying their ID (GetAppearEventDataOfPosition reads GetAfterPosition(NULL) otherwise; chara
(ID & 63), or its neighbour when that is the player, takes it); the player keeps +0x5c in 0..7 (SelectedEvent's
s_MoveDirToMoves row); for the control member ops (117..119) +0x2c in 0..255, +0x50 in 0..63 and +0x04 in -1..63
(the anime speed byte, the anime control, the image info: unchecked indexes); full image info tables (charanim_m78)
run no control member op that could load a new pair (y0 bit 8 makes them return at once).
"""
import random
import struct

S = "_ZN10FieldClass"
OPS = [
    (100, "GetModeName", S + "11GetModeNameEi", "i"),
    (101, "SetNextMode(i)", S + "11SetNextModeEi", "i"),
    (102, "SetNextMode(ii)", S + "11SetNextModeEii", "ii"),
    (103, "IsUpdateMode", S + "12IsUpdateModeEv", ""),
    (104, "GameClass::KeyTrigger", "_ZN9GameClass10KeyTriggerEi", "i"),
    (105, "IsMenuChangeEnabled", S + "19IsMenuChangeEnabledEv", ""),
    (106, "IsSaveEnabled", S + "13IsSaveEnabledEv", ""),
    (107, "IsSaveMenuEnabled", S + "17IsSaveMenuEnabledEv", ""),
    (108, "IsDiseaseDamageEnabled", S + "22IsDiseaseDamageEnabledEv", ""),
    (109, "IsAttributeEffect", S + "17IsAttributeEffectEii", "ii"),
    (110, "GetFloorAttributeOfChara", S + "24GetFloorAttributeOfCharaEPi", "k"),
    (111, "IsDamagedFloor", S + "14IsDamagedFloorEv", ""),
    (112, "DamagedFloor", S + "12DamagedFloorEv", ""),
    (113, "IsDamagedPoison", S + "15IsDamagedPoisonEv", ""),
    (114, "DamagedPoison", S + "13DamagedPoisonEv", ""),
    (115, "IsMovePlayerActive", S + "18IsMovePlayerActiveEv", ""),
    (116, "MovePlayer", S + "10MovePlayerEv", ""),
    (117, "SetControlMember", S + "16SetControlMemberEi", "i"),
    (118, "InitControlMember()", S + "17InitControlMemberEv", ""),
    (119, "InitControlMember(char*)", S + "17InitControlMemberEPc", "d"),
    (120, "IsControlMemberChanged", S + "22IsControlMemberChangedEi", "i"),
]
M79_OPS = tuple(o for o, _, _, _ in OPS)
THIS_G = (104,)
RET_BOOL = (103, 104, 105, 106, 107, 108, 109, 111, 113, 115, 120)
RET_VOID = (101, 102, 112, 114, 116, 117, 118, 119)
RET_STR = (100,)
CTL_OPS = (117, 118, 119, 120)
LOAD_OPS = (117, 118, 119)
RANGES = {
    "SetNextMode(i)": (0x3B1A84, 0x3B1B3C),
    "GetModeName": (0x3B2408, 0x3B276C),
    "SetNextMode(ii)": (0x3B276C, 0x3B2828),
    "IsUpdateMode": (0x3B2854, 0x3B2868),
    "MovePlayer": (0x3B4EB8, 0x3B5090),
    "InitControlMember()": (0x3B5BDC, 0x3B5C14),
    "IsAttributeEffect": (0x3B8914, 0x3B8920),
    "GetFloorAttributeOfChara": (0x3BBFD8, 0x3BC0C4),
    "SetControlMember..IsControlMemberChanged": (0x3BD944, 0x3BDC98),
    "IsSaveEnabled": (0x3CFBFC, 0x3CFCE0),
    "IsDiseaseDamageEnabled+IsDamagedPoison": (0x3CFD8C, 0x3D0014),
    "IsDamagedFloor+DamagedPoison": (0x3D0024, 0x3D02B8),
    "DamagedFloor..IsMovePlayerActive": (0x3D0330, 0x3D051C),
    "IsSaveMenuEnabled": (0x3D05FC, 0x3D0624),
    "IsMenuChangeEnabled": (0x3D0688, 0x3D06AC),
    "GameClass::KeyTrigger": (0x3DD0B8, 0x3DD0D0),
}
NY = 24
Y0 = [0] * 8 + [-1, 0] * 8
MODES = (0, 0x10000, 0x10001, 0x10002, 0x10003, 0x20000, 0x20100, 0x20101, 0x20102, 0x21000, 0x30000, 0x30001,
         0x30002, 0x30003, 0x30004, 0x30005, 0x30006, 0x30100, 0x31000, 0x40000, 0x40001, 0x40002, 0x40004, 0x40100,
         0x41000, 0x50000, 0x50001, 0x51000, 0x60000, 0x60001, 0x60100, 0x61000, 0x100000, 0x100001, 0x100002,
         0x100003, 0x101000)
COND = (0, 0, 0, 1, 1, 0x40, 0x80, 0x81, 0x2000, 0x2001, 0xC0, 0xC1, 0x41, 0x100, 0x101, 0x10001, 0x20C0)
KEYS = (0, 0, 0x100020, 0x20, 0x100000, 0x200000, 0x400000, 0x600000, 0x300020, 0x10000)
SANE_CTL = ((0x2C, 0, 255), (0x50, 0, 63))
EFFECT = (0, 1, 2, 8, 4, 64, 128, 16, 32, 1280, 256, 512, 0, 0, 1024, 0, 2048, 4096, 8192)  # 0x318954
DX = (0, 0, -1, 1, -1, -1, 1, 1)  # s_MoveDirToMoves @ 0x318900
DY = (-1, 1, 0, 0, -1, 1, -1, 1)


def gen_state(seed, ci, n_events):
    """The members' HP / condition / max HP and the map events' info stacks (their own stream)."""
    rng = random.Random((seed * 1000003 + ci) * 79 + 7)

    def small(lo, hi):
        return rng.randrange(lo, hi + 1)
    members = []
    for _ in range(24):
        mx = rng.choice((small(1, 9999), small(1, 60), 9999, 1, small(-3, 3)))
        hp = rng.choice((mx, small(0, mx) if mx >= 0 else 0, 1, 0, small(-5, 10), small(1, 9999)))
        cond = rng.choice(COND) | (rng.getrandbits(32) if rng.random() < 0.05 else 0)
        members.append((hp, cond & 0xFFFFFFFF, mx))
    stacks = []
    for _ in range(n_events):
        stacks.append((rng.choice((0, 0, 1, 1, 2, small(-1, 3))), rng.choice((0, 1, 1, small(0, 3))),
                       rng.choice((0, 0, 1, small(0, 3)))))
    return {"members": members, "stacks": stacks}


def gen_m79(seed, ci, ops, x0, nargs, full, fc, w, h, layers, recs, data):
    """Appends the Milestone 79 ops to a case (their own stream; the earlier ops stay the same)."""
    rng = random.Random((seed * 1000003 + ci) * 79 + 11)

    def small(lo, hi):
        return rng.randrange(lo, hi + 1)
    n_load = 0
    nl = len(layers)
    hot = []  # the cells whose floor flags have 0x10 (GetFloorAttributeOfChara)
    for li, (hc, ha, _lx, _ly, chips, attr) in enumerate(layers):
        for cy in range(h):
            for cx in range(w):
                i = cy * w + cx
                f = EFFECT[attr[i]] if ha else 0
                chip = chips[i] if hc else 0
                if (f or recs[16 * (chip >> 8) + (chip & 15)][1]) & 0x10:
                    hot.append((li, cx, cy))
    for _ in range(rng.choice((2, 4, 6, 8, 10, 12))):
        op = rng.choice((100, 100, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 110, 111, 111, 112, 112, 113,
                         113, 114, 114, 115, 115, 116, 116, 116, 116, 116, 116, 117, 118, 119, 120, 120))
        o = {"op": op, "a": [0] * nargs, "rs": [rng.getrandbits(31) for _ in range(16)], "x": list(x0),
             "y": list(Y0)}
        x, y, a = o["x"], o["y"], o["a"]
        mode = rng.choice(MODES)
        x[6] = rng.choice((0x20000, 0x20000, mode, small(0, 0x110000)))
        x[7] = x[6] if rng.random() < 0.75 else rng.choice((mode, small(-5, 0x110000)))
        x[15] = rng.choice((0, 1, 1, 1, 2, small(-2, 5)))  # (GetResultCommonEvent hook of the older ops)
        x[26] = rng.choice((0, 0, 1, 2, small(0, 7), small(-3, 30)))  # GetControlMemberPos
        y[0] = rng.choice((0, 0, 0, rng.getrandbits(8), 0xFF, 0xFE, 0x7F, 0x07, 0x0F, 0x1F, 0x3F, 0x03))
        if rng.random() < 0.3:
            y[0] |= 0x400
        if op in CTL_OPS:
            if rng.random() < 0.12:
                y[0] |= 0x100
            if rng.random() < 0.12:
                y[0] |= 0x200
            if op in LOAD_OPS:
                if full or n_load >= 4:
                    y[0] |= 0x100
                else:
                    n_load += 1
        y[1] = rng.choice(KEYS) | (rng.getrandbits(23) if rng.random() < 0.1 else 0)
        y[2] = rng.choice((0, 1, 1, 2, 3, small(0, 255)))
        y[3] = rng.choice((0, 1, 0x100, 0x101, 0x101, small(0, 0xFFFF)))
        y[4], y[5] = rng.choice((0, small(0, 5), small(-9, 999))), rng.choice((0, small(0, 5), small(-9, 999)))
        n85 = fc[0x85]
        y[6] = rng.choice((0, n85, n85 * small(1, 9), n85 * small(1, 9) + small(1, 3), small(-5, 200),
                           n85 - 1 if n85 else 0))
        y[7] = rng.choice((0, 1, 1, 1, 2, small(-3, 5)))
        pokes = []
        if rng.random() < 0.7:
            pokes.append((0x78, rng.choice((1, 1, 1, 2, small(0, 9)))))
        if rng.random() < 0.6:
            v = small(0, 8)
            pokes.append((0x44, v))
            pokes.append((0x68, rng.choice((v, v, small(0, v), small(0, 9)))))
        if rng.random() < 0.5:
            pokes.append((0x74, rng.choice((3, 3, 2, 4, small(0, 5)))))
        if rng.random() < 0.5 and len(pokes) < 4:
            pokes.append((0x48, rng.choice((0xC40, 0xC40, 0x8C40, 0xC00, 0x40, small(0, 0xFFFF)))))
        if rng.random() < 0.4 and len(pokes) < 4:
            pokes.append((0x08, rng.choice((0, 0, 1, small(-1, nl)))))
        if rng.random() < 0.4 and len(pokes) < 4:
            pokes.append((0x0C, small(-1, w)))
        if rng.random() < 0.4 and len(pokes) < 4:
            pokes.append((0x10, small(-1, h)))
        if op in (110, 111, 112, 116) and hot and rng.random() < 0.4:  # the player on a damage floor
            li, cx, cy = rng.choice(hot)
            pokes = [(0x08, li), (0x0C, cx), (0x10, cy), (0x48, rng.choice((0xC40, 0x40, 0x8C40)))] + pokes[:4]
            a[8] = 1
        pos_ev = [d for d in data if d[7]]
        if op == 116 and pos_ev and rng.random() < 0.4:  # the player waits in front of a positional event
            d = rng.choice(pos_ev)
            look = small(0, 7)
            dx, dy = DX[look], DY[look]
            pokes = [(0x78, 1), (0x44, 0), (0x68, 0), (0x74, rng.choice((3, 3, 2))), (0x5C, look),
                     (0x08, d[0x2E] & 0xF), (0x0C, d[2] + small(0, max(d[4] - 1, 0)) - dx),
                     (0x10, d[3] + small(0, max(d[5] - 1, 0)) - dy)]
            y[1] = rng.choice((0x100020, 0x100020, 0x20, 0x100000))
            x[7] = x[6]
        for i, (off, v) in enumerate(pokes[:8]):
            y[8 + 2 * i], y[9 + 2 * i] = off, v
        if op in (100, 101, 102):
            a[0] = rng.choice((rng.choice(MODES), rng.choice(MODES), small(-3, 0x110000), rng.choice(MODES) + small(-2, 2),
                               rng.getrandbits(32) - (1 << 31)))
            a[1] = rng.choice((0, 1, small(-5, 300)))
        elif op == 104:
            a[0] = rng.choice((0x100020, 0x200000, 0x400000, rng.getrandbits(32) - (1 << 31), small(0, 3)))
        elif op == 109:
            a[0], a[1] = rng.choice((0x10, 0, small(0, 0x2000), rng.getrandbits(32) - (1 << 31))), \
                rng.choice((0x10, 0x10, small(0, 0xFF)))
        elif op == 110:
            a[0] = small(0, 63)
            a[8] = 1 if rng.random() < 0.5 else 0
        elif op in (117, 120):
            a[0] = rng.choice((0, 0, 1, small(0, 7), small(-3, 30)))
        elif op == 119:
            a[1], a[2] = rng.getrandbits(31), small(0, 20)
        ops.append(o)


def fix_pokes(op, read, player, data):
    """The generator constraints applied before op (both sides): [(chara, offset, value)] in order. read(k, off)
    reads a record word; data are the map events."""
    pokes = []
    if op == 116:  # GetAppearEventDataOfPosition reads GetAfterPosition(NULL) for a chara event without a chara
        ids = [read(k, 0) for k in range(64)]
        for d in data:
            if d[7]:
                continue
            ev = struct.unpack(">h", d[0:2])[0]
            if ev in ids:
                continue
            k = (ev & 63) ^ (1 if (ev & 63) == player else 0)
            pokes.append((k, 0, ev))
            ids[k] = ev
    v = read(player, 0x5C)
    if not 0 <= v <= 7:
        pokes.append((player, 0x5C, v & 7))
    if op in LOAD_OPS:
        for off, lo, hi in SANE_CTL:
            v = read(player, off)
            if not lo <= v <= hi:
                pokes.append((player, off, v & hi))
        v = read(player, 0x04)
        if not -1 <= v <= 63:
            pokes.append((player, 0x04, v & 63))
    return pokes
