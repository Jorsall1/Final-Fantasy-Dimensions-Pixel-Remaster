"""charanim_m78.py -- Milestone 78 ops for emu_charact.py: FieldClass's chara anime / image helpers
(game/field_charanim.cpp) and the MoveScript lines QUIT_TITLE (0x54), GAME_CLEAR (0x55) and EVENT_ANIME_CHANGE (0x5a)
run through op 81 (the real FieldClass::MoveScript).

Case state added (its own seeded stream, so the M73..M76 ops replay unchanged): the 64 chara image infos
FieldClass+0x9a78 ({image, palette, refs}; at least 16 free), the anime data [GameClass+0x4de70] (word 0 the block
count, words 1.. the block offsets) and the 24 members' looks (GameClass+0x1a180 + m * 0x4c4: +0xb6 s16 image, +0xb8
palette, +0xb9 anime block).

Hooked (and logged): MtxAnmCtrl::SetAnimeData (15: slot, offset), GetTexture (16: slot), MtxAnmCtrl::SetImageList
(17: slot, index, texture slot), PaletteCtrlClass::DisposeImage (18: slot), FieldClass::LoadCharaImage(int, int, int)
(19: index, image, palette), GameClass::GetPartyMemberData (20: slot; answers member slot % 24's record),
GameClass::GetControlMemberPos (21: answers x[26]). FieldClass::LoadCharaImage(int*, int, int) runs for real (it stays
hooked for op 73 only), and so do SetAnimeID, GetCharaOfEventID, EventIDToIndex, GetEventData, SetCharaCommand and
App::set / resetMemoryListType.

About 8% of the cases start with a full image info table and run only ops that cannot add a pair (GetEmpty /
AddCharaImageInfo answer -1 there): LoadCharaImage on a full table writes info -1, i.e. over the player pointers
FieldClass+0x9a6c..0x9a78, so the other cases keep at least 16 infos free and at most 8 Milestone 78 ops.

Generator constraints (both sides, applied before the op by fix_pokes): the original indexes without checks, so the
op's charas keep +0x78 in 0..9 (0x318d18), +0x9c in 0..7 and +0x60 in 0..3 (anime type table rows), +0x2c / +0xac in
0..255 (field_constant / anime data words), +0x50 in 0..63 (anime control) and +0x04 in 0..63 (-1 also for
LoadCharaImage, which checks it); EVENT_ANIME_CHANGE's chara and mode-3 source IDs are loaded (the handler reads
through a NULL chara) and a non-player chara's ID names a map event (UpdateCharaAnimeChanged reads GetEventData of
EventIDToIndex unchecked); mode 1's member index is 0..23; GAME_CLEAR's dir is 0..7 (0x797e0) and its variable indexes
0..255. a[8] = 1 points a chara op (or EVENT_ANIME_CHANGE) at the player record at run time.
"""
import random
import struct

S = "_ZN10FieldClass"
OPS = [
    (82, "CharaAnimeTypeToDir", S + "19CharaAnimeTypeToDirEi", "i"),
    (83, "CharaAnimeTypeToTop", S + "19CharaAnimeTypeToTopEi", "i"),
    (84, "GetCharaImageInfo", S + "17GetCharaImageInfoEi", "i"),
    (85, "GetCharaAnimeTypeTop(c)", S + "20GetCharaAnimeTypeTopEPi", "k"),
    (86, "GetCharaAnimeTypeOffset(c)", S + "23GetCharaAnimeTypeOffsetEPi", "k"),
    (87, "SetCharaAnime", S + "13SetCharaAnimeEPiii", "kii"),
    (88, "CharaActionToAnimeAction", S + "24CharaActionToAnimeActionEi", "i"),
    (89, "GetCharaAnimeTypeTop(ii)", S + "20GetCharaAnimeTypeTopEii", "ii"),
    (90, "GetCharaAnimeTypeOffset(ii)", S + "23GetCharaAnimeTypeOffsetEii", "ii"),
    (91, "SetCharaAnimeControl", S + "20SetCharaAnimeControlEPi", "k"),
    (92, "UpdateCharaAnimeChanged", S + "23UpdateCharaAnimeChangedEPi", "k"),
    (93, "LoadCharaImage(c,i,i)", S + "14LoadCharaImageEPiii", "kii"),
    (94, "GetCharaImageInfoID", S + "19GetCharaImageInfoIDEii", "ii"),
    (95, "GetEmptyCharaImageInfoID", S + "24GetEmptyCharaImageInfoIDEv", ""),
    (96, "AddCharaImageInfo", S + "17AddCharaImageInfoEii", "ii"),
    (97, "RemoveCharaImageInfo", S + "20RemoveCharaImageInfoEPi", "k"),
    (98, "ReleaseCharaImage", S + "17ReleaseCharaImageEv", ""),
    (99, "ReloadEventDataOfChara", S + "22ReloadEventDataOfCharaEPc", "d"),
    # Milestone 92: LoadMap's chara animator loop (run from 0x3b2244 to 0x3b2328 with x19 = FieldClass).
    (121, "LoadMap chara animators", S + "7LoadMapEiiiiib", ""),
]
LOADMAP_LOOP = (0x3B2244, 0x3B2328)
M78_OPS = tuple(o for o, _, _, _ in OPS)
RET_VOID = (87, 91, 92, 93, 97, 98, 99, 121)
RET_PTR = (84,)  # the image info pointer: compared as its offset from FieldClass+0x9a78
RANGES = {
    "ReleaseCharaImage": (0x3B0118, 0x3B018C),
    "CharaAnimeTypeToDir..GetCharaImageInfo": (0x3B6464, 0x3B64E8),
    "GetCharaAnimeTypeTop(c)..GetCharaAnimeTypeOffset(ii)": (0x3BA1F4, 0x3BA3F0),
    "SetCharaAnimeControl": (0x3BAE84, 0x3BAF70),
    "LoadCharaImage(c,i,i)": (0x3BC3DC, 0x3BC644),
    "ReloadEventDataOfChara..RemoveCharaImageInfo": (0x3BC64C, 0x3BC8E4),
    "UpdateCharaAnimeChanged": (0x3BDC98, 0x3BDD74),
    "MoveScript QUIT_TITLE / GAME_CLEAR": (0x3D3EDC, 0x3D3F5C),
    "MoveScript EVENT_ANIME_CHANGE": (0x3D3F70, 0x3D404C),
    "MoveScript GAME_CLEAR tail": (0x3D4B90, 0x3D4B9C),
    "MoveScript EVENT_ANIME_CHANGE modes": (0x3D55AC, 0x3D5728),
    "ReadScriptVariableParamsOfShort": (0x3D5944, 0x3D59D4),
    "LoadMap chara animators": LOADMAP_LOOP,
}
N_ADATA = 260
SANE = ((0x78, 0, 9), (0x9C, 0, 7), (0x60, 0, 3), (0x2C, 0, 255), (0x50, 0, 63), (0xAC, 0, 255))


def gen_state(seed, ci):
    """The case's image infos, anime data words and member looks (their own stream)."""
    rng = random.Random((seed * 1000003 + ci) * 78 + 13)
    img = []
    for _ in range(64):
        if rng.random() < 0.45:
            img.append((-1, rng.choice((0, 0, rng.randrange(4))), rng.choice((0, 0, 1, rng.randrange(5)))))
        else:
            img.append((rng.choice((rng.randrange(30), rng.randrange(8))), rng.choice((0, 0, 1, 2, 3)),
                        rng.choice((1, 1, 2, 3, 0, rng.randrange(6)))))
    full = rng.random() < 0.08  # a full table: only the ops that cannot load a new pair (GetEmpty / Add -> -1)
    if full:
        img = [(t[0] if t[0] != -1 else rng.randrange(30), t[1], t[2]) for t in img]
    else:
        for i in rng.sample(range(64), 16):
            img[i] = (-1, img[i][1], img[i][2])
    adata = [rng.choice((1, 2, 3, 8, 300, 0))] + [rng.getrandbits(16) for _ in range(N_ADATA - 1)]
    members = [(rng.choice((rng.randrange(30), rng.randrange(-40, 40), rng.getrandbits(16) - 0x8000)),
                rng.choice((0, 0, 1, rng.randrange(256))), rng.choice((1, 1, 0, 2, rng.randrange(256))))
               for _ in range(24)]
    return {"img": img, "adata": adata, "members": members, "full": full}


def gen_m78(seed, ci, ops, x0, nargs, m78, ids, w, h):
    """Appends the Milestone 78 ops to a case (their own stream; the M73..M76 ops stay the same)."""
    rng = random.Random((seed * 1000003 + ci) * 78 + 17)

    def small(lo, hi):
        return rng.randrange(lo, hi + 1)

    pairs = [(im, pa) for im, pa, _ in m78["img"] if im != -1]

    def pair():
        if pairs and rng.random() < 0.6:
            return rng.choice(pairs)
        return rng.choice((small(0, 30), small(-2, 5))), rng.choice((0, 1, small(0, 4)))

    for _ in range(rng.choice((1, 2, 3, 4, 6, 8))):
        o = {"op": 81, "a": [0] * nargs, "rs": [rng.getrandbits(31) for _ in range(16)], "x": list(x0)}
        x = o["x"]
        for i in range(16):  # the work variables (m76_vars): mostly small, some event IDs
            x[i] = rng.choice((small(0, 7), small(0, 23), rng.choice(ids) if ids else small(0, 7),
                               rng.getrandbits(32) - (1 << 31)))
        pos = rng.choice((0, 1, 2, small(0, 7), small(-3, 30)))  # GetControlMemberPos: x[26] (line bytes 40..43)
        r = rng.random()
        k = small(0, 63)
        player = rng.random() < 0.3
        if m78["full"]:
            r = 1.0
        if r < 0.40:
            line = bytearray(48)
            line[0] = 0x5A
            mode = rng.choice((0, 0, 1, 2, 3, 3, small(4, 6)))
            line[1] = mode
            line[2] = rng.choice((0xF, 0xF, 0, small(0, 15), small(0, 255)))
            vf = 0
            small_idx = [i for i in range(16) if 0 <= x[i] <= 7]
            m_idx = [i for i in range(16) if 0 <= x[i] <= 23]
            id_idx = [i for i in range(16) if x[i] in ids]

            def var_or(val, idx, p=0.25):
                if idx and rng.random() < p:
                    return rng.choice(idx) + 16 * small(0, 15), 1
                return val & 0xFF, 0
            if not ids:
                player = True
            o["a"][8] = 1 if player else 0
            b, v = var_or(rng.choice(ids) if ids else 0, id_idx)
            line[4] = b
            vf |= v
            if mode == 1:
                b, v = var_or(small(0, 23), m_idx)
            elif mode == 3:
                b, v = var_or(rng.choice(ids) if ids and rng.random() < 0.8 else small(0, 14),
                              id_idx if ids else [])
            elif mode == 0:
                b, v = var_or(rng.choice((1, 1, 0, 2, small(0, 9), 255)), small_idx)
            else:
                b, v = (small(0, 30), 0) if rng.random() < 0.8 else var_or(0, list(range(16)), 1.0)
            line[5] = b
            vf |= v << 1
            im, pa = pair()
            line[6], line[7] = im & 0xFF, pa & 0xFF
            line[8] = rng.choice((small(0, 40), small(1, 8), 0, 255))
            if rng.random() < 0.2:
                vf |= 4 << rng.randrange(3)  # image / palette / type from a variable (any value)
                line[6 + rng.randrange(3)] = small(0, 255)
            line[3] = vf | rng.choice((0, 0, 0x20, 0x80))
            x[16:28] = list(struct.unpack("<12i", bytes(line)))
            o["a"][0] = small(0, 40)
        elif r < 0.48:
            line = bytearray(48)
            line[0] = 0x55
            vf = 0
            words = []
            small_idx = [i for i in range(16) if 0 <= x[i] <= 7]
            for i, val in enumerate((rng.choice((small(0, 400), rng.getrandbits(16))),
                                     rng.choice((0, 1, 2, small(-1, 3))), small(-2, w + 1), small(-2, h + 1),
                                     small(0, 7))):
                if rng.random() < 0.2 and (i != 4 or small_idx):
                    words.append(rng.choice(small_idx) if i == 4 else small(0, 255))
                    vf |= 1 << i
                else:
                    words.append(val)
            line[1] = vf | rng.choice((0, 0, 0x20, 0xC0))
            line[2:12] = struct.pack(">5H", *[wd & 0xFFFF for wd in words])
            x[16:28] = list(struct.unpack("<12i", bytes(line)))
        elif r < 0.51:
            line = bytearray(48)
            line[0] = 0x54
            line[1:8] = bytes(rng.randrange(256) for _ in range(7))
            x[16:28] = list(struct.unpack("<12i", bytes(line)))
        else:
            op = rng.choice((82, 83, 84, 85, 86, 87, 87, 88, 89, 90, 91, 91, 92, 92, 93, 93, 93, 94, 95, 96, 96, 97,
                             98, 99, 99))
            if m78["full"]:
                op = rng.choice((94, 95, 95, 96, 96, 96, 85, 86))
            o["op"] = op
            a = o["a"]
            a[0] = k
            if op in (85, 86, 87, 91, 92, 93, 97):
                a[8] = 1 if player else 0
            if op in (82, 83):
                a[0] = rng.choice((small(-3, 40), small(0, 12), -(1 << 31), (1 << 31) - 1, 0, 1))
            elif op == 84:
                a[0] = rng.choice((small(-2, 70), rng.getrandbits(32) - (1 << 31)))
            elif op == 87:
                a[1], a[2] = rng.choice((small(0, 40), small(-5, 5))), rng.choice((small(0, 8), small(-3, 3)))
            elif op == 88:
                a[0] = small(0, 9)
            elif op in (89, 90):
                a[0], a[1] = small(0, 7), small(0, 8)
            elif op in (93, 94, 96):
                im, pa = pair()
                if op == 93:
                    a[1], a[2] = im, pa
                else:
                    a[0], a[1] = im, pa
            elif op == 99:
                a[1] = rng.getrandbits(31)
                a[2] = rng.choice(ids) if ids and rng.random() < 0.7 else small(0, 20)
            if op == 92 and not ids:
                a[8] = 1
        x[26] = pos
        ops.append(o)


def fix_pokes(op, a, line, read, player, event_ids, fc_b, vars_):
    """The generator constraints applied before op (both sides): returns (pokes, the patched line or None).
    read(k, off) reads a record word; the pokes [(k, off, value)] are applied in order."""
    pokes = []
    cur = {}

    def rd(k, off):
        return cur.get((k, off), read(k, off))

    def poke(k, off, v):
        pokes.append((k, off, v))
        cur[(k, off)] = v

    def find(t):
        for j in range(64):
            if rd(j, 0) == t:
                return j
        return -1

    def sane(k, allow_none):
        for off, lo, hi in SANE:
            v = rd(k, off)
            if not lo <= v <= hi:
                poke(k, off, (v % (hi + 1)) if off == 0x78 else (v & hi))
        v = rd(k, 0x04)
        if not (-1 if allow_none else 0) <= v <= 63:
            poke(k, 0x04, v & 63)

    if op == 81 and line is not None and line[0] == 0x5A:
        line = bytearray(line)
        t = vars_[line[4]] if line[3] & 1 else line[4]
        if (a[8] & 1) or t not in event_ids:
            t = rd(player, 0)
            if not 0 <= t <= 255:
                t = fc_b
                poke(player, 0, t)
            for j in range(player):
                if rd(j, 0) == t:
                    poke(j, 0, -1)
            line[4] = t
            line[3] &= 0xFE
            k = player
        else:
            k = find(t)
            if k < 0:
                k = t & 63
                poke(k, 0, t)
        targets = [k]
        if line[1] == 3:
            s = vars_[line[5]] if line[3] & 2 else line[5]
            k2 = find(s)
            if k2 < 0:
                k2 = (s & 63) ^ (1 if (s & 63) == k else 0)
                poke(k2, 0, s)
            targets.append(k2)
        for kk in targets:
            sane(kk, False)
        return pokes, bytes(line)
    if op in (85, 86, 87, 91, 92, 93, 97):
        k = player if a[8] & 1 else a[0]
        sane(k, op == 93)
        if op == 92 and k != player and rd(k, 0) not in event_ids:
            poke(k, 0, event_ids[k % len(event_ids)] if event_ids else fc_b)
        return pokes, None
    if op == 121:  # every chara in use: +0xac / +0x2c (anime data / field_constant words), +0x50, +0x04
        for k in range(64):
            if rd(k, 0) != -1:
                sane(k, False)
        return pokes, None
    if op == 99:
        t = a[2]
        k = find(t)
        if k < 0:
            k = t & 63
            poke(k, 0, t)
        sane(k, True)
    return pokes, None


def gen_m92(seed, ci, ops, x0, nargs):
    """Milestone 92: LoadMap's chara animator loop (op 121), appended to some cases (its own stream)."""
    rng = random.Random((seed * 1000003 + ci) * 92 + 7)
    if rng.random() < 0.3:
        ops.append({"op": 121, "a": [0] * nargs, "rs": [rng.getrandbits(31) for _ in range(16)], "x": list(x0)})
