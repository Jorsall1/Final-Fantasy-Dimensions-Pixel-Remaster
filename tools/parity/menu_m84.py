"""menu_m84.py -- Milestone 84 ops for emu_menu.py: MenuClass's shop (game/menu_shop.cpp): ShopInitInternal, the buy
side (ShopFuncItemBuySelect / BuyItem / BuyMagic / BuyComplete), the sell side (ShopFuncItemSealSelect / SealItem /
SealComplete), ShopItemNum, GetItemSealPrice, IsShopProcessBuy / Seal, SetDialogMessage, the equip / spell preview
(UpdateShopMemberAnimeOfItem / OfMagic) and GameClass::AddMoney / IsLearnMagicGlobal / LearnMagicGlobal /
GetListPageItemNum_01 / MakeList.

The M84 cases come from their own seeded stream and are appended after the M83 cases (which replay unchanged). Each
case also carries the M84 state (the M83 cases carry its defaults): the roster's equipment (+0x4e, 5 u16), stats
(+0x1f8 / +0x1fc / +0x200 / +0x20c..+0x220) and learned-spell words (+0x28c, 32 u16), the shop block
(GameClass+0x19ec4: kind, count, +8 / +0xc / +0x10, 64 ids), the list (GameClass+0x17650: +4 count, +8 cursor, +0x10
top, 64 ids), the gil (GameClass+0x21488, 3 bags), the bag index (+0x21730), the party-wide spells (+0x21494, 3 x 0x20
bytes) and the 24 MtxAnmCtrls' +0x84 (the current anime).

Hooked (and logged; each answers the op's next scripted value): MenuClass::ShopItemDetailFunc (63: id), MenuClass::
IsEquip (67: item, part, member, flag), GameClass::StartDialog (66: system message index (x3 = [GameClass+0x4de00][n]),
w1, w4, w5, w6), GameClass::SetMemberEquipStatus(int) (68: member, its 5 equip words), GameClass::CalcViewAtc (69:
member). Run for real: every function under test, GetMoney, AddItem, GetItemData / GetMgcData, GetPartyMemberID,
MATH_MAX / MIN. The M83 hooks on the shop pages (log kinds 28..33) only answer during M83 ops.

Generator constraints (both sides): the shop / list cursors (+0x24, GameClass+0x17658) stay 0..63 and every id in the
shop block / list / +0x2c is 0 or one of the case's item / spell ids (no NULL / negative record: the original reads
the neighbouring GameClass fields there); the model slots +0x54 + 4 i stay 0..23 and the 24 anm pointers are set (the
spell preview reads anm +0x84); item kinds stay 0..25 (GameClass::icontbl's 26 entries); spell records' +0x10 stays
0..31; the bag index stays 0..2; IsLearnMagicGlobal / LearnMagicGlobal ids stay 0..300.
"""
import random
import struct

MC = "_ZN9MenuClass"
GC = "_ZN9GameClass"
OPS = [  # (op, name, symbol, return kind, this)
    (19, "ShopInitInternal", MC + "16ShopInitInternalEb", "v", "M"),
    (20, "GetItemSealPrice", MC + "16GetItemSealPriceEP9ITEM_DATA", "i", "M"),
    (21, "IsShopProcessBuy", MC + "16IsShopProcessBuyEv", "b", "M"),
    (22, "IsShopProcessSeal", MC + "17IsShopProcessSealEv", "b", "M"),
    (23, "UpdateShopMemberAnimeOfItem", MC + "27UpdateShopMemberAnimeOfItemEii", "v", "M"),
    (24, "UpdateShopMemberAnimeOfMagic", MC + "28UpdateShopMemberAnimeOfMagicEi", "v", "M"),
    (25, "ShopFuncItemBuySelect", MC + "21ShopFuncItemBuySelectEv", "b", "M"),
    (26, "ShopFuncItemBuyItem", MC + "19ShopFuncItemBuyItemEv", "b", "M"),
    (27, "ShopFuncItemBuyMagic", MC + "20ShopFuncItemBuyMagicEv", "b", "M"),
    (28, "ShopFuncItemBuyComplete", MC + "23ShopFuncItemBuyCompleteEv", "b", "M"),
    (29, "ShopFuncItemSealSelect", MC + "22ShopFuncItemSealSelectEv", "b", "M"),
    (30, "ShopFuncItemSealItem", MC + "20ShopFuncItemSealItemEv", "b", "M"),
    (31, "ShopFuncItemSealComplete", MC + "24ShopFuncItemSealCompleteEv", "b", "M"),
    (32, "SetDialogMessage", MC + "16SetDialogMessageEi", "v", "M"),
    (33, "ShopItemNum", MC + "11ShopItemNumEii", "i", "M"),
    (34, "AddMoney", GC + "8AddMoneyEi", "v", "G"),
    (35, "IsLearnMagicGlobal", GC + "18IsLearnMagicGlobalEi", "b", "G"),
    (36, "LearnMagicGlobal", GC + "16LearnMagicGlobalEi", "v", "G"),
    (37, "GetListPageItemNum_01", GC + "21GetListPageItemNum_01Eii", "i", "G"),
    (38, "MakeList", GC + "8MakeListEiib", "i", "G"),
]
M84_OPS = tuple(o[0] for o in OPS)
RANGES = {
    "ShopInitInternal": (0x3FA000, 0x3FA200),
    "GetItemSealPrice": (0x4066D8, 0x4066FC),
    "IsShopProcessBuy": (0x4066FC, 0x40670C),
    "IsShopProcessSeal": (0x40670C, 0x406720),
    "UpdateShopMemberAnimeOfItem": (0x406720, 0x406B64),
    "UpdateShopMemberAnimeOfMagic": (0x406B64, 0x406C50),
    "ShopFuncItemBuySelect": (0x406C50, 0x407118),
    "ShopFuncItemBuyItem": (0x407118, 0x407320),
    "ShopFuncItemBuyMagic": (0x407320, 0x407414),
    "ShopFuncItemBuyComplete": (0x407414, 0x407478),
    "ShopFuncItemSealSelect": (0x407478, 0x4077D8),
    "ShopFuncItemSealItem": (0x4077D8, 0x4079A8),
    "ShopFuncItemSealComplete": (0x4079A8, 0x407B94),
    "SetDialogMessage": (0x407B94, 0x407BCC),
    "ShopItemNum": (0x407BCC, 0x407CA8),
    "AddMoney": (0x3E3334, 0x3E3390),
    "IsLearnMagicGlobal+LearnMagicGlobal": (0x3EA8D4, 0x3EA974),
    "GetListPageItemNum_01": (0x3E2AC8, 0x3E2AD4),
    "MakeList": (0x3E210C, 0x3E2224),
}
# The shop pages M83 hooks (emu_menu SIMPLE kinds 28..33) run for real during M84 ops.
PAGE_KINDS = (28, 29, 30, 31, 32, 33)
SIMPLE = [(63, MC + "18ShopItemDetailFuncEi", 1), (67, MC + "7IsEquipEiiib", 4)]
# Path counters (address -> name).
AT = {
    0x407040: "buy_ok", 0x406E04: "msg_known", 0x406F8C: "msg_full", 0x406FC4: "msg_gil", 0x407284: "bought",
    0x407394: "learned", 0x4076C0: "sell_pick", 0x407A50: "relist", 0x407B70: "sold_out", 0x406A04: "better",
    0x406A54: "same", 0x406AA4: "worse", 0x406AB4: "armour_worse", 0x406A38: "armour_better", 0x4068EC: "two_hand",
    0x407210: "gil_cap", 0x3E21F4: "list_bit", 0x406874: "worn", 0x4070EC: "to_sell", 0x4077C8: "to_buy",
    0x407230: "qty", 0x4078E0: "sell_qty", 0x407738: "sell_close",
}
NROST = 46   # per member: 5 equip, 9 stats, 32 learned words
STATOFF = (0x1F8, 0x1FC, 0x200, 0x20C, 0x210, 0x214, 0x218, 0x21C, 0x220)
NSHOP = 69
NLIST = 64
RESET12 = 0xC0C


def s32(v):
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v >> 31 else v


def default_state():
    return {"roster": [[0] * NROST for _ in range(24)], "shop": [0] * NSHOP, "list": [0, 0, 0] + [0] * NLIST,
            "money": [-1, 0, 0], "bag": 0, "pmagic": bytes(96), "anm84": [0] * 24}


def write_state(w, st):
    for r in st["roster"]:
        w.append(struct.pack("<%di" % NROST, *[s32(x) for x in r]))
    w.append(struct.pack("<%di" % NSHOP, *[s32(x) for x in st["shop"]]))
    w.append(struct.pack("<%di" % (3 + NLIST), *[s32(x) for x in st["list"]]))
    w.append(struct.pack("<3i", *[s32(x) for x in st["money"]]))
    w.append(struct.pack("<i", st["bag"]))
    w.append(st["pmagic"])
    w.append(struct.pack("<24i", *[s32(x) for x in st["anm84"]]))


def gen_cases(n_cases, seed, msize, nitems, nmagic, bagsnap, nrv, npoke, narg):
    rng = random.Random(seed * 1009 + 84)

    def small(lo, hi):
        return rng.randrange(lo, hi + 1)

    def word():
        return rng.choice((0, 1, small(0, 31), small(-50, 50), rng.getrandbits(32) - (1 << 31), -1))

    cases = []
    for _ in range(n_cases):
        party = rng.choice((0, 0, 1, 2))
        slots = [rng.choice((-1, small(0, 23), small(0, 23), small(0, 23))) for _ in range(24)]
        item_ids = rng.sample(range(1, 0x280), nitems)
        magic_ids = rng.sample(range(1, 300), nmagic)
        if rng.random() < 0.8:
            magic_ids[0] = small(1, 255)
        irecs = []
        for _i in range(nitems):
            r = bytearray(0x60)
            r[0x10] = rng.choice((1, 2, 5, 13, 14, 15, 0x10, 0x11, 0x17, 0, 0x18, small(0, 25)))
            struct.pack_into("<i", r, 0x14, rng.choice((0, 1, 10, 100, 500, 5000, 120000, small(-5, 300),
                                                        small(1, 2000))))
            struct.pack_into("<H", r, 0x26, rng.choice((0, 0, 0, 1, 8, 0x10, 0x11, 0x18, rng.getrandbits(16))))
            irecs.append(bytes(r))
        mrecs = []
        for _i in range(nmagic):
            r = bytearray(0x58)
            r[0x10] = small(0, 31)
            r[0x11] = rng.choice((1, 2, 3, 8, 16, 0, small(0, 40)))
            struct.pack_into("<i", r, 0x14, rng.choice((0, 50, 100, 1000, 30000, small(-5, 3000))))
            mrecs.append(bytes(r))
        roster = []
        for _m in range(24):
            mh = rng.choice((100, 999, small(1, 9999)))
            roster.append([small(0, 40), small(0, 40), small(0, 98), mh, small(0, 99), 0, mh, small(0, 99),
                           small(0, 99), small(0, 99)])
        pool = tuple(item_ids) + tuple(magic_ids)
        bag = [rng.choice((0, 0) + tuple(item_ids)) if i < rng.choice((48, 64, small(0, 12))) else 0
               for i in range(bagsnap)]
        counts = [rng.choice((0, 1, 5, 99))] + [rng.choice((0, 1, 1, 2, 5, 98, 99, 100, small(0, 120)))
                                                for _ in range(nitems)]
        # The menu image: zeros, the anm pointers, the widgets and the shop's fields.
        img = bytearray(msize)
        perm = list(range(1, 25))
        if rng.random() < 0.3:
            rng.shuffle(perm)
        for i in range(24):
            struct.pack_into("<Q", img, 0x748 + 8 * i, perm[i])
        for i, off in enumerate((0xC10, 0xC18, 0xC20)):
            struct.pack_into("<Q", img, off, i + 1)

        shop_kind = rng.choice((0, 0, 1, 1, 2))
        shop_count = rng.choice((1, 2, 3, 5, 8, 12, small(0, 20), 64))
        spool = tuple(magic_ids) if shop_kind else tuple(item_ids)
        shop = [shop_kind, shop_count] + [rng.choice(spool + (0,)) for _ in range(3)] + \
               [rng.choice(spool + (0,) if rng.random() < 0.1 else spool) for _ in range(64)]
        lcount = rng.choice((0, 1, 2, 5, 10, small(0, 64)))
        lst = [lcount, small(0, max(lcount - 1, 0)) if rng.random() < 0.8 else small(0, 63), small(0, 10)] + \
              [rng.choice(tuple(item_ids) + (0,)) for _ in range(NLIST)]

        def field(kind):
            if kind == "scur":
                return small(0, max(shop_count - 1, 0)) if rng.random() < 0.8 else small(0, 63)
            if kind == "id":
                return rng.choice(pool + (0,))
            if kind == "qty":
                return rng.choice((0, 1, 1, 2, 5, 10, 98, 99, small(-3, 120)))
            if kind == "total":
                return rng.choice((0, 100, small(0, 5000), word()))
            if kind == "sub84":
                return rng.choice((0, 2, 3, 4, 5, 6, 7, 8, small(0, 9), small(-2, 12)))
            if kind == "pick84":
                return rng.choice((0x2710, 0x2711, 0x18C, 0x186, 0x195, 0x4E20 + small(0, 12), 0x4E20 + small(0, 3),
                                   0x4E20 + small(0, 64), 0x4E1F, 0, small(0, 0x200)))
            if kind == "bb0":
                return rng.choice((0x193, 0x194, 0x195, 0, 0x192, small(0, 0x200)))
            if kind == "scroll":
                return rng.choice((0, 0, 1, -1, small(-200, 400)))
            if kind == "rowh":
                return rng.choice((0x2C, 0x2C, 0x30, 0, small(0, 80)))
            if kind == "viewh":
                return rng.choice((0xB0, 0xB0, 0x100, small(0, 400)))
            if kind == "cols":
                return rng.choice((2, 2, 2, 1, 3, 0))
            if kind == "res":
                return rng.choice((0, 0, 1, 2, 3, 4))
            if kind == "mslot":
                return small(0, 23)
            if kind == "timer":
                return rng.choice((0, 1, -1, -2, small(-3, 10)))
            if kind == "byte01":
                return rng.choice((0, 1, 1, small(0, 255)))
            if kind == "byte":
                return small(0, 255)
            if kind == "b01":
                return rng.choice((0, 1))
            if kind == "page":
                return rng.choice((13, 13, 0, small(0, 16)))
            if kind == "stat":
                return rng.choice((0, 10, 50, small(0, 999)))
            return word()

        F84 = [(0x14, 4, "page"), (0x20, 4, "b01"), (0x24, 4, "scur"), (0x28, 4, "qty"), (0x2C, 4, "id"),
               (0x30, 4, "total"), (0x40, 4, "sub84"), (0x2FC, 4, "w"), (0x300, 1, "byte01"), (0x302, 1, "byte"),
               (0x3C8, 4, "timer"), (0xBA8, 4, "pick84"), (0xBB0, 4, "bb0"), (0xBE4, 4, "scroll"), (0xBE8, 4, "w"),
               (0xBF4, 4, "rowh"), (0xBF8, 4, "viewh"), (0xBFC, 4, "cols")] + \
              [(0x2DC + 4 * i, 4, "res") for i in range(8)] + [(0x33C + 4 * k, 4, "stat") for k in range(13)] + \
              [(0x54 + 4 * i, 4, "mslot") for i in range(8)]
        for off, size, kind in F84:
            v = field(kind)
            img[off:off + size] = struct.pack("<i", s32(v))[:size] if size == 4 else bytes([v & 0xFF])

        st = default_state()
        for mi in range(24):
            r = st["roster"][mi]
            for k in range(5):
                r[k] = rng.choice((0, 0) + tuple(item_ids)) if rng.random() < 0.85 else small(0, 0x27F)
            for k in range(9):
                r[5 + k] = rng.choice((0, 10, 50, small(0, 999)))
            for k in range(32):
                r[14 + k] = rng.choice((0, 0, 0xFFFF, rng.getrandbits(16)))
        st["shop"] = shop
        st["list"] = lst
        st["bag"] = rng.choice((0, 1, 2))
        st["money"] = [rng.choice((0, 50, 100, 1000, 99999999, 99999990, small(0, 20000), small(0, 500)))
                       for _ in range(3)]
        st["pmagic"] = bytes(rng.choice((0, 0xFF, small(0, 255))) for _ in range(96))
        st["anm84"] = [rng.choice((0, 0xE, 0xE, small(0, 20))) for _ in range(24)]

        c = {"party": party, "slots": slots, "roster": roster, "item_ids": item_ids, "irecs": irecs,
             "magic_ids": magic_ids, "mrecs": mrecs, "bag": bag, "counts": counts, "img": bytes(img),
             "widgets": [[1, 0, 0], [1, 0, 0], [1, 0, 0]], "b0": [i + 1 for i in range(8)], "e0": 0,
             "anm88": [0] * 24, "touch": 0, "g21420": 0, "m84": st}
        ops = []
        weights = ([19] * 3 + [20, 21, 22] + [23] * 5 + [24] * 2 + [25] * 9 + [26] * 6 + [27] * 3 + [28] * 2 +
                   [29] * 9 + [30] * 5 + [31] * 5 + [32, 33, 33, 34, 35, 36, 37, 38, 38])
        for _o in range(small(1, 25)):
            op = rng.choice(weights)
            a = [0] * narg
            if op == 19:
                a[0] = rng.choice((0, 1))
            elif op == 20:
                a[0] = rng.choice(tuple(item_ids) + (0,))
            elif op == 23:
                a[0] = rng.choice(tuple(item_ids) + (0,))
                a[1] = rng.choice((0, 0, 1, 1, 2))
            elif op == 24:
                a[0] = rng.choice(tuple(magic_ids))
            elif op == 32:
                a[0] = small(0, 511)
            elif op == 33:
                a[0] = rng.choice((0, 1, 2, 5, 50, 98, 99, small(-5, 120)))
                a[1] = rng.choice((0, 1, 5, 99, small(-5, 120)))
            elif op == 34:
                a[0] = rng.choice((100, -100, 99999999, -99999999, small(-5000, 5000), word()))
            elif op in (35, 36):
                a[0] = rng.choice(tuple(magic_ids) + (small(0, 300), small(0, 255), 255, 256))
            elif op == 37:
                a[0] = rng.choice((0xB0, small(-100, 400), word()))
                a[1] = rng.choice((0x2C, 0x2C, small(-5, 60), 0, -1))
                if rng.random() < 0.02:
                    a = [-(1 << 31), -1, 0, 0]
            elif op == 38:
                a = [rng.choice((4, 4, 4, 0, 1, 5)), rng.choice((0, 1, small(0, 9))), rng.choice((0, 1)), 0]
            pokes = []
            for _p in range(rng.choice((0, 0, 1, 2, 3))):
                r = rng.random()
                if r < 0.55:
                    off, size, kind = rng.choice(F84)
                    pokes.append(((0 if size == 4 else 1) << 16 | off, field(kind)))
                elif r < 0.65:
                    k = small(0, 2)
                    v = (rng.choice((0, 1, 2, 5, 10, small(0, 64))) if k == 0 else
                         small(0, 63) if k == 1 else small(0, 10))
                    pokes.append((8 << 16 | k, v))
                elif r < 0.75:
                    pokes.append((9 << 16, rng.choice((0, 50, 1000, 99999999, small(0, 20000)))))
                elif r < 0.85:
                    pokes.append((7 << 16 | small(0, nitems), rng.choice((0, 1, 98, 99, 100))))
                elif r < 0.92:
                    pokes.append((6 << 16 | small(0, bagsnap - 1), rng.choice((0,) + tuple(item_ids))))
                else:
                    pokes.append((10 << 16 | small(0, 1), rng.choice((0, 1, 2, 3, 8, 12, 64)) if True else 0))
            # (the shop kind decides the id pool: a kind poke keeps the ids valid only for its own kind)
            pokes = [(f, v) for f, v in pokes if not (f == (10 << 16) and (v != 0) != (shop_kind != 0))]
            rv = [rng.choice((0, 0, 0, 0, 0, 1, 1, 1, small(0, 9), small(0, 40), small(0, 3), small(0, 3),
                              RESET12 if rng.random() < 0.1 else 0, word() if rng.random() < 0.2 else 2))
                  for _ in range(nrv)]
            ops.append({"op": op, "a": a, "pokes": pokes[:npoke], "rv": rv})
        c["ops"] = ops
        cases.append(c)
    return cases
