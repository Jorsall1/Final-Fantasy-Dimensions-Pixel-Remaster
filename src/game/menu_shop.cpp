// menu_shop.cpp -- MenuClass's shop (Milestone 84): ShopInitInternal, the buy side (ShopFuncItemBuySelect / BuyItem /
// BuyMagic / BuyComplete), the sell side (ShopFuncItemSealSelect / SealItem / SealComplete), the quantity input
// (ShopItemNum), the sell price, the members' equip / spell preview poses (UpdateShopMemberAnimeOfItem / OfMagic) and
// the GameClass helpers they call (AddMoney, IsLearnMagicGlobal, LearnMagicGlobal, GetListPageItemNum_01, MakeList).
// See menu_class.h; verified by tools/parity/emu_menu.py (ops 19..38, tools/parity/menu_m84.py).
//
// PARITY-FILE: VERIFIED emu_menu (tools/parity/emu_menu.py ops 19..38: unicorn op-sequence cases)
//
// This software may be modified and distributed under the terms of the MIT license.
#include <cstring>

#include "game/battle_core.h"
#include "game/field_party.h"
#include "game/menu_class.h"

namespace ffd::game::menucls {

bool g_shop_canary = false;

namespace {

using ability::GameState;

int32_t Add(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) + static_cast<uint32_t>(b)); }
int32_t Sub(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) - static_cast<uint32_t>(b)); }
int32_t Mul(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) * static_cast<uint32_t>(b)); }
int32_t Max(int32_t a, int32_t b) { return a > b ? a : b; }  // MATH_MAX(a, b)
int32_t Min(int32_t a, int32_t b) { return a < b ? a : b; }  // MATH_MIN(a, b)
// sdiv: x / 0 is 0, INT_MIN / -1 is INT_MIN.
int32_t SDiv(int32_t a, int32_t d) {
    if (d == 0) return 0;
    if (d == -1) return Sub(0, a);
    return a / d;
}
int64_t P(const Image &m, size_t o) {
    uint64_t v = 0;
    for (int i = 7; i >= 0; --i) v = v << 8 | m[o + static_cast<size_t>(i)];
    return static_cast<int64_t>(v);
}

party::Table Party(GameState &g) { return party::Table{&g.party, g.party_slots.data(), nullptr}; }
int32_t MemberID(GameState &g, int32_t slot) { return party::GetPartyMemberID(Party(g), slot); }  // @ 0x3e20e8

// MEMBER_STATUS bytes of roster record `id`.
// PARITY: GLUE-ADAPTER the roster image's extent (the party slots hold -1 / 0..23)
uint8_t *Mem(GameState &g, int32_t id) {
    static ability::MemberImage scratch{};
    if (id < 0 || id >= ability::kRosterSize) {
        scratch.fill(0);
        return scratch.data();
    }
    return g.roster[static_cast<size_t>(id)].data();
}
int32_t R32(const uint8_t *p, size_t o) {
    int32_t v;
    std::memcpy(&v, p + o, 4);
    return v;
}
uint16_t RU16(const uint8_t *p, size_t o) { return static_cast<uint16_t>(p[o] | p[o + 1] << 8); }
void W16(uint8_t *p, size_t o, uint16_t v) {
    p[o] = static_cast<uint8_t>(v);
    p[o + 1] = static_cast<uint8_t>(v >> 8);
}

// An ITEM_DATA record (GameClass+0x25380 + id * 0x60) / MAGIC_DATA record ([GameClass+0x343c0] + id * 0x58).
// PARITY: GLUE-ADAPTER the table image's extent (records past it read as zeros; the game's ids stay inside)
const uint8_t *Rec(const std::vector<uint8_t> &t, size_t stride, int64_t i) {
    static const std::array<uint8_t, 0x60> kZero{};
    if (i < 0 || static_cast<size_t>(i + 1) * stride > t.size()) return kZero.data();
    return t.data() + static_cast<size_t>(i) * stride;
}
const uint8_t *Item(const GameState &g, int32_t id) { return Rec(g.t->items, 0x60, id); }
const uint8_t *Mgc(const GameState &g, int32_t id) { return Rec(g.t->magic, 0x58, id); }

// GameClass+0x17650.. (the list MakeList builds): +4 count, +8 cursor, +0x10 the top row, +0x1c + 4 k the ids.
// PARITY: GLUE-ADAPTER the list image's extent (offsets outside it read 0 / are dropped)
int32_t L(const GameState &g, int64_t off) {
    if (off < 0 || off + 4 > static_cast<int64_t>(g.list.size())) return 0;
    return R32(g.list.data(), static_cast<size_t>(off));
}
void SetL(GameState &g, int64_t off, int32_t v) {
    if (off < 0 || off + 4 > static_cast<int64_t>(g.list.size())) return;
    std::memcpy(g.list.data() + off, &v, 4);
}
constexpr int64_t kLCount = 4, kLCursor = 8, kLTop = 0x10, kLIds = 0x1c, kLIcons = 0x1806c - 0x17650,
                  kLBits = 0x1856c - 0x17650;
int32_t LId(const GameState &g, int32_t k) { return L(g, kLIds + 4 * static_cast<int64_t>(k)); }

// The shop block GameClass+0x19ec4 (+0 kind, +4 count, +0x14 + 4 i the ids).
// PARITY: GLUE-ADAPTER the shop block's extent (the cursors stay inside its 64 ids)
int32_t ShopW(const GameState &g, int64_t word) {
    if (word < 0 || word >= static_cast<int64_t>(g.shop.size())) return 0;
    return g.shop[static_cast<size_t>(word)];
}
int32_t ShopKind(const GameState &g) { return ShopW(g, 0); }
int32_t ShopCount(const GameState &g) { return ShopW(g, 1); }
int32_t ShopId(const GameState &g, int32_t i) { return ShopW(g, 5 + static_cast<int64_t>(i)); }

int32_t &Count(GameState &g, int32_t id) {  // [GameClass+0x25338][id]
    static int32_t scratch = 0;
    if (id < 0 || id >= ability::kMaxItems) return scratch = 0;
    return g.item_count[static_cast<size_t>(id)];
}

// The model slot +0x54 + 4 i's MtxAnmCtrl (+0x748 + 8 slot) as an object id.
int32_t Anm(const Image &m, int32_t i) {
    const int32_t slot = I32(m, 0x54 + 4 * static_cast<size_t>(i));
    const int64_t off = 0x748 + 8 * static_cast<int64_t>(slot);
    if (off < 0 || off + 8 > static_cast<int64_t>(kMenuSize)) return 0;  // PARITY: GLUE-ADAPTER the image's extent
    return static_cast<int32_t>(P(m, static_cast<size_t>(off)));
}
int32_t Anm84(const Menu &menu, int32_t id) {
    return id >= 0 && id < static_cast<int32_t>(menu.anm84.size()) ? menu.anm84[static_cast<size_t>(id)] : 0;
}

void SE(Ctx &c, int32_t n) { c.h.Call(kReserveSE, {n}); }
void Reset(Ctx &c) { c.h.Call(kResetWidget, {1, 1}); }
bool KT(Ctx &c, int32_t mask) { return c.h.Call(kKeyTrigger, {mask}) & 1; }
bool KR(Ctx &c, int32_t mask) { return c.h.Call(kKeyRepeat, {mask}) & 1; }
void Soft(Ctx &c, int32_t a, int32_t b) { c.h.Call(kReserveSoft, {a, b}); }
bool Detail(Ctx &c, int32_t id) { return c.h.Call(kShopItemDetailFunc, {id}) & 1; }
// GameClass::StartDialog(0, NULL, [GameClass+0x4de00][n], 0x65, 0, true).
void Dialog(Ctx &c, int32_t n) { c.h.Call(kStartDialog, {n, 0, 0x65, 0, 1}); }

// The spell preview loop UpdateShopMemberAnimeOfMagic @ 0x406b90..0x406c30 (inlined at ShopInitInternal @
// 0x3fa128..0x3fa1c8 and ShopFuncItemBuySelect @ 0x406e60..0x406f00): each party member who knows the spell (the
// MEMBER_STATUS +0x28c + 2 * rec[0x10] word's bit rec[0x11] - 1) takes pose 0xe (unless it already has it), the others
// pose 0; +0x2dc + 4 i = 0.
void MagicAnime(Ctx &c, int32_t magic) {
    Image &m = c.menu.m;
    for (int32_t i = 0; i < 8; ++i) {
        SetI32(m, 0x2dc + 4 * static_cast<size_t>(i), 0);
        const int32_t id = MemberID(c.g, i);
        if (id == -1) continue;
        const uint8_t *rec = Mgc(c.g, magic);
        const int16_t bits = static_cast<int16_t>(RU16(Mem(c.g, id), 0x28c + 2 * static_cast<size_t>(rec[0x10])));
        const int32_t anm = Anm(m, i);
        const uint32_t sh = static_cast<uint32_t>(rec[0x11] - 1) & 31u;
        if ((static_cast<uint32_t>(static_cast<int32_t>(bits)) >> sh) & 1u) {
            if (Anm84(c.menu, anm) == 0xe) continue;
            c.h.Call(kSetAnimeID, {anm, 0xe});
        } else {
            c.h.Call(kSetAnimeID, {anm, 0});
        }
    }
}

// The list scroll (+0xbe4) that keeps row `row` in view: rows +0xbf4 high, view +0xbf8 high. Returns whether it moved.
// (ShopFuncItemBuySelect @ 0x406f14..0x406f44, ShopFuncItemSealSelect @ 0x40763c..0x407664.)
bool ScrollTo(Image &m, int32_t row) {
    const int32_t h = I32(m, 0xbf4), cur = I32(m, 0xbe4);
    int32_t v = Mul(h, row);
    if (cur <= v) {
        v = Sub(Add(Mul(h, row), h), I32(m, 0xbf8));
        if (cur >= v) return false;
    }
    SetI32(m, 0xbe4, v);
    return true;
}

}  // namespace

// PARITY: VERIFIED GameClass::GetMoney @ 0x3e32c4..0x3e32e4 (money[GameClass+0x21730]); emu_bsc
int32_t GetMoney(const GameState &g) {
    if (g.bag < 0 || g.bag > 2) return 0;  // PARITY: GLUE-ADAPTER the bag index stays 0..2
    return g.money[static_cast<size_t>(g.bag)];
}

// PARITY: VERIFIED GameClass::IsLearnMagicGlobal @ 0x3ea8d4..0x3ea924 (GameClass+0x21494 + bag * 0x20); emu_menu
bool IsLearnMagicGlobal(const GameState &g, int32_t magic) {
    if (magic > 0xff) return false;
    const int32_t byte = (magic < 0 ? magic + 7 : magic) >> 3;
    if (g.bag < 0 || g.bag > 2 || byte < 0) return false;  // PARITY: GLUE-ADAPTER the bag / spell ids stay inside the table
    return (g.party_magic[static_cast<size_t>(g.bag)][static_cast<size_t>(byte)] >> (magic & 7)) & 1;
}

// PARITY: VERIFIED GameClass::LearnMagicGlobal @ 0x3ea924..0x3ea974; emu_menu
void LearnMagicGlobal(GameState &g, int32_t magic) {
    if (magic > 0xff) return;
    const int32_t byte = (magic < 0 ? magic + 7 : magic) >> 3;
    if (g.bag < 0 || g.bag > 2 || byte < 0) return;  // PARITY: GLUE-ADAPTER the bag / spell ids stay inside the table
    uint8_t &b = g.party_magic[static_cast<size_t>(g.bag)][static_cast<size_t>(byte)];
    b = static_cast<uint8_t>(b | 1u << (magic & 7));
}

// PARITY: VERIFIED GameClass::GetListPageItemNum_01 @ 0x3e2ac8..0x3e2ad4; emu_menu
int32_t GetListPageItemNum01(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(SDiv(a, b)) << 1); }

// Kind 4 lists the bag (skip_empty: without the empty slots): the ids, their icons (GameClass::icontbl @ 0x319abc by
// the item's kind) and the enabled bits (items without +0x26 bit 3). Other kinds only clear the list.
// PARITY: VERIFIED GameClass::MakeList @ 0x3e210c..0x3e2224; emu_menu
int32_t MakeList(GameState &g, int32_t kind, int32_t flag, bool skip_empty) {
    static constexpr uint8_t kIcon[26] = {58, 60, 62, 64, 66, 68, 70, 72, 74, 76, 78, 80, 82,
                                          84, 86, 88, 90, 92, 94, 96, 98, 100, 102, 104, 110, 0};
    SetL(g, 0x14, -1);
    SetL(g, 0, kind);
    SetL(g, 0xc, 0);
    SetL(g, 0x10, 0);
    g.list_flag = flag;
    SetL(g, kLCount, 0);
    SetL(g, kLCursor, 0);
    for (int64_t k = 0; k < 0x50; k += 4) SetL(g, kLBits + k, 0);
    if (kind != 4) return 0;
    int32_t n = 0;
    for (int32_t k = 0; k < 0x280; ++k) {
        const int32_t v = g.item_order[static_cast<size_t>(k)];
        if (skip_empty && v == 0) continue;
        SetL(g, kLIds + 4 * static_cast<int64_t>(n), v);
        n = L(g, kLCount);
        const uint8_t *it = Item(g, LId(g, n));
        const uint8_t kd = it[0x10];
        // PARITY: GLUE-ADAPTER icontbl's extent (item kinds stay 0..25)
        const uint16_t icon = kd < sizeof kIcon ? kIcon[kd] : 0;
        const int64_t io = kLIcons + 2 * static_cast<int64_t>(n);
        if (io >= 0 && io + 2 <= static_cast<int64_t>(g.list.size())) W16(g.list.data(), static_cast<size_t>(io), icon);
        if (!(it[0x26] & 8)) {
            const int64_t wo = kLBits + 4 * static_cast<int64_t>((n < 0 ? n + 31 : n) >> 5);
            SetL(g, wo, static_cast<int32_t>(static_cast<uint32_t>(L(g, wo)) | 1u << (n & 31)));
            n = L(g, kLCount);
        }
        n = Add(n, 1);
        SetL(g, kLCount, n);
    }
    return n;
}

// PARITY: VERIFIED MenuClass::GetItemSealPrice @ 0x4066d8..0x4066fc; emu_menu
int32_t GetItemSealPrice(const uint8_t *item) {
    if (RU16(item, 0x26) & 0x10) return 1;
    return R32(item, 0x14) / 2;
}

// PARITY: VERIFIED MenuClass::IsShopProcessBuy @ 0x4066fc..0x40670c; emu_menu
bool IsShopProcessBuy(const Ctx &c) { return static_cast<uint32_t>(I32(c.menu.m, 0x40)) < 6u; }
// PARITY: VERIFIED MenuClass::IsShopProcessSeal @ 0x40670c..0x406720; emu_menu
bool IsShopProcessSeal(const Ctx &c) { return static_cast<uint32_t>(I32(c.menu.m, 0x40) - 6) < 3u; }

// For each party member and each equip part the item fits (IsEquip): mode 1 only counts the members already wearing
// it (+0x2fc); otherwise the item is put on (a two-handed weapon empties the other hand), the member's stats are
// copied to +0x33c.. (+0x358 = CalcViewAtc), the old equipment goes back, and the attack (weapons, kinds 1..14) or
// defence +0x214 (armour, kinds 0x10..0x17) is compared: 2 better, 1 same, 3 worse, 4 worn, 0 neither. +0x2dc + 4 i
// keeps the best by the order 0x31a08c {4, 2, 0, 1, 3}; the pose is 0 without a result, 0xe when a result appears.
// +0x302 = 0x31a0e4[kind - 1] (0 for kind 15 and above 23).
// PARITY: VERIFIED MenuClass::UpdateShopMemberAnimeOfItem @ 0x406720..0x406b64 (tables 0x31a08c / 0x31a0e4); emu_menu
void UpdateShopMemberAnimeOfItem(Ctx &c, int32_t item, int32_t mode) {
    static constexpr int32_t kOrder[5] = {4, 2, 0, 1, 3};
    static constexpr uint8_t kShown[23] = {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 1, 1, 1, 1, 1, 1, 1, 1};
    Image &m = c.menu.m;
    GameState &g = c.g;
    int32_t other = 0;  // [sp+0x24]
    SetI32(m, 0x2fc, 0);
    const uint32_t kindm1 = static_cast<uint32_t>(Item(g, item)[0x10]) - 1u;
    const uint32_t armour = Item(g, item)[0x10] & 0xf8u;
    for (int32_t i = 0; i < 8; ++i) {
        const size_t po = 0x2dc + 4 * static_cast<size_t>(i);
        const int32_t prev = I32(m, po);
        SetI32(m, po, 0);
        const int32_t id = MemberID(g, i);
        if (id == -1) continue;
        for (int32_t slot = 0; slot < 5; ++slot) {
            if (!(c.h.Call(kIsEquip, {item, slot, id, 0}) & 1)) continue;
            uint8_t *mem = Mem(g, id);
            const size_t eo = 0x4e + 2 * static_cast<size_t>(slot);
            int32_t r;
            const auto equip_log = [&c, &g, id]() {
                const uint8_t *p = Mem(g, id);
                c.h.Call(kSetMemberEquipStatusId,
                         {id, static_cast<int16_t>(RU16(p, 0x4e)), static_cast<int16_t>(RU16(p, 0x50)),
                          static_cast<int16_t>(RU16(p, 0x52)), static_cast<int16_t>(RU16(p, 0x54)),
                          static_cast<int16_t>(RU16(p, 0x56))});
            };
            if (static_cast<int16_t>(RU16(mem, eo)) == item) {
                SetI32(m, 0x2fc, Add(I32(m, 0x2fc), 1));
                if (mode == 1) continue;
                r = 4;
            } else {
                if (mode == 1) continue;
                equip_log();
                const uint16_t old = RU16(mem, eo);
                uint16_t other_old = 0;
                bool two_hand = false;
                W16(mem, eo, static_cast<uint16_t>(item));
                if ((kindm1 & 0xff) <= 0xd && slot <= 1) {
                    other = slot ^ 1;
                    const uint8_t *rec = GetItemData(c, item);
                    if (RU16(rec ? rec : Item(g, item), 0x26) & 1) {  // (a NULL record is not reached: ids < 0x280)
                        two_hand = true;
                        other_old = RU16(mem, 0x4e + 2 * static_cast<size_t>(other));
                        W16(mem, 0x4e + 2 * static_cast<size_t>(other), 0);
                    }
                }
                equip_log();
                for (size_t k = 0; k < 0x34; k += 4) {
                    if (k == 0x1c)
                        SetI32(m, 0x358, c.h.Call(kCalcViewAtc, {id}));
                    else
                        SetI32(m, 0x33c + k, R32(mem, 0x1f0 + k));
                }
                W16(mem, eo, old);
                if (two_hand) W16(mem, 0x4e + 2 * static_cast<size_t>(other), other_old);
                equip_log();
                if ((kindm1 & 0xff) <= 0xd) {
                    const int32_t v = c.h.Call(kCalcViewAtc, {id}), n = I32(m, 0x358);
                    r = v < n ? 2 : v == n ? 1 : 3;
                } else if (armour == 0x10) {
                    const int32_t v = R32(mem, 0x214), n = I32(m, 0x360);
                    r = v < n ? 2 : v == n ? 1 : 3;
                } else {
                    r = 0;
                }
            }
            const int32_t cur = I32(m, po);
            // (+0x2dc + 4 i only ever holds 0..4 here: zeroed above, written with r)
            if (kOrder[r] < kOrder[cur >= 0 && cur < 5 ? cur : 0]) SetI32(m, po, r);
        }
        const int32_t anm = Anm(m, i);
        if (I32(m, po) == 0)
            c.h.Call(kSetAnimeID, {anm, 0});
        else if (prev == 0)
            c.h.Call(kSetAnimeID, {anm, 0xe});
    }
    m[0x302] = kindm1 <= 0x16 ? kShown[kindm1] : 0;
}

// PARITY: VERIFIED MenuClass::UpdateShopMemberAnimeOfMagic @ 0x406b64..0x406c50; emu_menu
void UpdateShopMemberAnimeOfMagic(Ctx &c, int32_t magic) { MagicAnime(c, magic); }

// sell: the bag list (MakeList(4, 0, true), sub mode 6, +0x20 = 1); otherwise the shop's list (sub mode 0, +0x20 = 0).
// PARITY: VERIFIED MenuClass::ShopInitInternal @ 0x3fa000..0x3fa200; emu_menu
void ShopInitInternal(Ctx &c, bool sell) {
    Image &m = c.menu.m;
    GameState &g = c.g;
    SetI32(m, 0x2c, 0);
    SetI32(m, 0x30, 0);
    SetI32(m, 0x24, 0);
    SetI32(m, 0x28, 0);
    for (size_t k = 0; k < 0x20; k += 4) SetI32(m, 0x2dc + k, 0);
    const int32_t s = I32(m, 0xbe4);
    if (s > 0) {
        SetI32(m, 0xbe4, 0);
    } else {
        const int32_t lo = Sub(I32(m, 0xbf4), I32(m, 0xbf8));
        if (s < lo) SetI32(m, 0xbe4, lo);
    }
    if (sell) {
        SetI32(m, 0x40, 6);
        Reset(c);
        MakeList(g, 4, 0, true);
        const int32_t first = LId(g, 0);
        SetI32(m, 0xbe4, 0);
        SetI32(m, 0x2c, first);
        const int32_t cols = I32(m, 0xbfc);
        SetI32(m, 0xbe8, SDiv(Sub(Add(L(g, kLCount), cols), 1), cols));
        UpdateShopMemberAnimeOfItem(c, first, 1);
        SetI32(m, 0x20, 1);
        return;
    }
    SetI32(m, 0x40, 0);
    Reset(c);
    const int32_t first = ShopId(g, 0);
    SetI32(m, 0xbe4, 0);
    SetI32(m, 0x2c, first);
    SetI32(m, 0xbe8, ShopCount(g));
    if (ShopKind(g) != 0)
        MagicAnime(c, first);
    else
        UpdateShopMemberAnimeOfItem(c, first, 0);
    SetI32(m, 0x20, 0);
}

// The shop's list: up / down move the cursor +0x24 (or a tap on row 0x4e20 + n); confirm (or a tap on the cursor's
// row) checks the spell is not known / the bag holds 98 or fewer / the gil suffices (else the system message 0xc6 /
// 0xc3 / 0xc2) and opens the quantity page (sub mode 2) or the spell confirm (3). Returns true to close the shop (the
// back key, button 0x186); 0x2711 switches to selling (when +0x300), 0x18c returns to the top page.
// PARITY: VERIFIED MenuClass::ShopFuncItemBuySelect @ 0x406c50..0x407118; emu_menu
bool ShopFuncItemBuySelect(Ctx &c) {
    Image &m = c.menu.m;
    GameState &g = c.g;
    Soft(c, 0, 1);
    if (Detail(c, ShopId(g, I32(m, 0x24)))) return false;
    const int32_t cur = I32(m, 0x24), n = ShopCount(g);
    const int32_t d = KR(c, 0x20004) ? -1 : (KR(c, 0x80100) ? 1 : 0);
    const int32_t t = Add(cur, d);
    int32_t next = t < 0 ? 0 : (t < n ? t : Sub(n, 1));
    const int32_t pick = I32(m, 0xba8);
    if (pick >= 0x4e20 && pick < Add(ShopCount(g), 0x4e20))
        next = pick == Add(I32(m, 0x24), 0x4e20) ? next : Sub(pick, 0x4e20);
    if (cur != next) {
        SE(c, 1);
        SetI32(m, 0x24, next);
        const int32_t id = ShopId(g, next);
        SetI32(m, 0x2c, id);
        if (ShopKind(g) != 0)
            MagicAnime(c, id);
        else
            UpdateShopMemberAnimeOfItem(c, id, 0);
        ScrollTo(m, next);
        return false;
    }
    if (KT(c, 0x100020) || I32(m, 0xba8) == Add(I32(m, 0x24), 0x4e20)) {
        const int32_t id = ShopId(g, cur);
        int32_t price, money;
        if (ShopKind(g) != 0) {
            price = R32(GetMgcData(c, id), 0x14);
            const bool known = IsLearnMagicGlobal(g, id);
            money = GetMoney(g);
            if (known) {
                SE(c, 3);
                Dialog(c, 0x630 / 8);
                return false;
            }
        } else {
            const int32_t have = Count(g, id);
            price = R32(Item(g, id), 0x14);
            money = GetMoney(g);
            if (have > 0x62) {
                SE(c, 3);
                Dialog(c, 0x618 / 8);
                return false;
            }
        }
        if (money < price) {
            SE(c, 3);
            Dialog(c, 0x610 / 8);
            return false;
        }
        SE(c, 1);
        SetI32(m, 0x28, 1);
        SetI32(m, 0x2c, id);
        SetI32(m, 0x30, price);
        SetI32(m, 0x40, ShopKind(g) != 0 ? 3 : 2);
        Reset(c);
        return false;
    }
    if (KT(c, 0x400000)) {
        SE(c, 1);
        return true;
    }
    switch (I32(m, 0xba8)) {
        case 0x2711:
            if (m[0x300]) {
                SE(c, 1);
                ShopInitInternal(c, true);
            } else {
                SE(c, 3);
            }
            return false;
        case 0x18c:
            SetI32(m, 0x14, 0);
            SE(c, 1);
            return false;
        case 0x186:
            SE(c, 1);
            return true;
        default: return false;
    }
}

// The quantity page: any direction (or the -/+ buttons 0x193 / 0x194 on +0xbb0) runs ShopItemNum against 99 minus the
// bag's count, capped by the gil; confirm (button 0x195) pays, adds the items and shows the done page (sub mode 4).
// PARITY: VERIFIED MenuClass::ShopFuncItemBuyItem @ 0x407118..0x407320; emu_menu
bool ShopFuncItemBuyItem(Ctx &c) {
    Image &m = c.menu.m;
    GameState &g = c.g;
    Soft(c, 0, 1);
    const int32_t qty = I32(m, 0x28), id = I32(m, 0x2c);
    int32_t total = I32(m, 0x30);
    if (Detail(c, id)) return false;
    if (KR(c, 0xf0154) || static_cast<uint32_t>(I32(m, 0xbb0) - 0x193) <= 1u) {
        int32_t q = ShopItemNum(c, qty, Sub(0x63, Count(g, id)));
        const int32_t price = R32(Item(g, id), 0x14);
        total = Mul(price, q);
        if (q >= 2 && GetMoney(g) < total) {
            const int32_t can = SDiv(GetMoney(g), price);
            q = can > 1 ? can : 1;
            total = Mul(q, price);
        }
        if (qty == q) return false;
        SE(c, 1);
        SetI32(m, 0x28, q);
        SetI32(m, 0x30, total);
        return false;
    }
    if (KT(c, 0x100020) || I32(m, 0xba8) == 0x195) {
        SE(c, 4);
        ability::AddMoney(g, Sub(0, total));
        btl::AddItem(g, id, qty);
        SetI32(m, 0x40, 4);
        Reset(c);
        m[0x300] = 1;
        SetI32(m, 0x3c8, 0);
        return false;
    }
    if (KT(c, 0x400000) || I32(m, 0xba8) == 0x186) {
        SE(c, 1);
        SetI32(m, 0x40, 0);
        Reset(c);
    }
    return false;
}

// The spell confirm: confirm pays +0x30 and teaches the party the spell +0x2c (sub mode 5); back returns to the list.
// PARITY: VERIFIED MenuClass::ShopFuncItemBuyMagic @ 0x407320..0x407414; emu_menu
bool ShopFuncItemBuyMagic(Ctx &c) {
    Image &m = c.menu.m;
    if (KT(c, 0x100020) || I32(m, 0xba8) == 0x195) {
        SE(c, 4);
        const int32_t id = I32(m, 0x2c), total = I32(m, 0x30);
        ability::AddMoney(c.g, Sub(0, total));
        LearnMagicGlobal(c.g, id);
        SetI32(m, 0x40, 5);
        Reset(c);
        SetI32(m, 0x3c8, 0);
        return false;
    }
    if (KT(c, 0x400000) || I32(m, 0xba8) == 0x186) {
        SE(c, 1);
        SetI32(m, 0x40, 0);
        Reset(c);
    }
    return false;
}

// PARITY: VERIFIED MenuClass::ShopFuncItemBuyComplete @ 0x407414..0x407478; emu_menu
bool ShopFuncItemBuyComplete(Ctx &c) {
    Image &m = c.menu.m;
    Soft(c, 0, 0);
    const int32_t t = I32(m, 0x3c8);
    SetI32(m, 0x3c8, Add(t, 1));
    if (t >= 0) {
        SetI32(m, 0x40, 0);
        Reset(c);
        SetI32(m, 0x28, 0);
    }
    return false;
}

// The bag list: confirm (or a tap on the cursor's row) on a sellable item (+0x26 bit 3 clear, id >= 1) opens the
// quantity page (sub mode 7) at the sell price; the four directions move the list cursor GameClass+0x17658 (by one or
// by a row of +0xbfc), a tap picks row n. Returns true to close the shop (back, button 0x186); 0x2710 switches to
// buying.
// PARITY: VERIFIED MenuClass::ShopFuncItemSealSelect @ 0x407478..0x4077d8; emu_menu
bool ShopFuncItemSealSelect(Ctx &c) {
    Image &m = c.menu.m;
    GameState &g = c.g;
    Soft(c, 0, 1);
    const int32_t item = I32(m, 0x2c);
    if (Detail(c, item)) return false;
    const int32_t old = I32(m, 0x24);
    int32_t want = L(g, kLCursor);
    int32_t picked;
    if (KT(c, 0x100020) || I32(m, 0xba8) == Add(want, 0x4e20)) {
        SE(c, 1);
        picked = LId(g, want);
    } else {
        if (KR(c, 0x10010))
            want = Sub(want, 1);
        else if (KR(c, 0x40040))
            want = Add(want, 1);
        else if (KR(c, 0x20004))
            want = Sub(want, I32(m, 0xbfc));
        else if (KR(c, 0x80100))
            want = Add(I32(m, 0xbfc), want);
        else if (I32(m, 0xba8) > 0x4e1f)
            want = Sub(I32(m, 0xba8), 0x4e20);
        picked = -1;
    }
    int32_t cur = L(g, kLCursor);
    if (want >= 0 && want != cur && want < L(g, kLCount)) {
        SE(c, 1);
        const int32_t row = SDiv(want, I32(m, 0xbfc));
        SetL(g, kLCursor, want);
        ScrollTo(m, row);
        cur = want;
    }
    if (old != cur) {
        SetI32(m, 0x24, cur);
        const int32_t id = LId(g, cur);
        SetI32(m, 0x2c, id);
        UpdateShopMemberAnimeOfItem(c, id, 1);
        return false;
    }
    if (picked == -1) {
        if (KT(c, 0x400000)) {
            SE(c, 1);
            return true;
        }
        const int32_t pick = I32(m, 0xba8);
        if (pick == 0x2710) {
            SE(c, 1);
            ShopInitInternal(c, false);
            return false;
        }
        if (pick == 0x186) {
            SE(c, 1);
            return true;
        }
        return false;
    }
    // (the item sold is +0x2c, not the list entry read above)
    if (RU16(Item(g, item), 0x26) & 8) {
        SE(c, 3);
        return false;
    }
    if (item < 1) return false;
    SE(c, 1);
    SetI32(m, 0x40, 7);
    Reset(c);
    UpdateShopMemberAnimeOfItem(c, item, 1);
    const int32_t price = (RU16(Item(g, item), 0x26) & 0x10) ? 1 : R32(Item(g, item), 0x14) / 2;
    SetI32(m, 0x28, 1);
    SetI32(m, 0x2c, item);
    SetI32(m, 0x30, price);
    return false;
}

// The sell quantity page: ShopItemNum against the bag's count, +0x30 = quantity x the sell price; confirm (0x195) goes
// to the done page (sub mode 8), back (0x186) to the list (6).
// PARITY: VERIFIED MenuClass::ShopFuncItemSealItem @ 0x4077d8..0x4079a8; emu_menu
bool ShopFuncItemSealItem(Ctx &c) {
    Image &m = c.menu.m;
    GameState &g = c.g;
    Soft(c, 0, 1);
    const int32_t id = I32(m, 0x2c);
    if (Detail(c, id)) return false;
    if (KR(c, 0xf0154) || static_cast<uint32_t>(I32(m, 0xbb0) - 0x193) <= 1u) {
        const int32_t qty = I32(m, 0x28);
        const int32_t q = ShopItemNum(c, qty, Count(g, id));
        if (qty == q) return false;
        SE(c, 1);
        const int32_t unit = (RU16(Item(g, id), 0x26) & 0x10) ? 1 : R32(Item(g, id), 0x14) / (g_shop_canary ? 3 : 2);
        SetI32(m, 0x28, q);
        SetI32(m, 0x30, Mul(unit, q));
        return false;
    }
    if (KT(c, 0x100020) || I32(m, 0xba8) == 0x195) {
        SE(c, 4);
        SetI32(m, 0x40, 8);
        Reset(c);
        SetI32(m, 0x3c8, 0);
        return false;
    }
    if (KT(c, 0x400000) || I32(m, 0xba8) == 0x186) {
        SE(c, 1);
        SetI32(m, 0x40, 6);
        Reset(c);
    }
    return false;
}

// The sale: gil += +0x30, the bag loses +0x28 of +0x2c; when the item is gone the bag list is rebuilt (the cursor and
// the top row clamped into it); back to the bag list (sub mode 6), or to the shop's list when the bag is empty.
// PARITY: VERIFIED MenuClass::ShopFuncItemSealComplete @ 0x4079a8..0x407b94; emu_menu
bool ShopFuncItemSealComplete(Ctx &c) {
    Image &m = c.menu.m;
    GameState &g = c.g;
    Soft(c, 0, 0);
    const int32_t t = I32(m, 0x3c8);
    SetI32(m, 0x3c8, Add(t, 1));
    if (t < 0) return false;
    const int32_t gil = I32(m, 0x30), qty = I32(m, 0x28), id = I32(m, 0x2c);
    ability::AddMoney(g, gil);
    btl::AddItem(g, id, Sub(0, qty));
    if (Count(g, id) == 0) {
        const int32_t cur = I32(m, 0x24), top = L(g, kLTop);
        const int32_t n = MakeList(g, 4, 0, true);
        m[0x300] = n > 0 ? 1 : 0;
        const int32_t page = GetListPageItemNum01(0xb0, 0x2c);
        const int32_t c2 = Min(Max(Sub(L(g, kLCount), 1), 0), cur);
        const int32_t t2 = Min(Max(top, Add(Sub(c2, page), 1)), c2);
        const int32_t over = Max(Sub(Add(t2, page), L(g, kLCount)), 0);
        const int32_t top2 = Max(Sub(t2, static_cast<int32_t>(static_cast<uint32_t>(Add(over, over < 0 ? 1 : 0)) & ~1u)), 0);
        SetL(g, kLCursor, c2);
        SetL(g, kLTop, top2);
        if (m[0x300]) {
            SetI32(m, 0x24, c2);
            const int32_t first = LId(g, c2);
            SetI32(m, 0x2c, first);
            UpdateShopMemberAnimeOfItem(c, first, 1);
        }
    }
    if (L(g, kLCount) != 0) {
        SetI32(m, 0x40, 6);
        Reset(c);
    } else {
        ShopInitInternal(c, false);
    }
    return false;
}

// PARITY: VERIFIED MenuClass::SetDialogMessage @ 0x407b94..0x407bcc; emu_menu
void SetDialogMessage(Ctx &c, int32_t n) { Dialog(c, n); }

// Left (or button 0x194) -1, right (0x193) +1, up +10, down -10; then MATH_MIN with `max` and at least 1.
// PARITY: VERIFIED MenuClass::ShopItemNum @ 0x407bcc..0x407ca8; emu_menu
int32_t ShopItemNum(Ctx &c, int32_t cur, int32_t max) {
    const Image &m = c.menu.m;
    int32_t v;
    if (KR(c, 0x10010) || I32(m, 0xbb0) == 0x194)
        v = Sub(cur, 1);
    else if (KR(c, 0x40040) || I32(m, 0xbb0) == 0x193)
        v = Add(cur, 1);
    else if (KR(c, 0x20004))
        v = Add(cur, 10);
    else
        v = KR(c, 0x80100) ? Sub(cur, 10) : cur;
    v = v < max ? v : max;
    return v > 1 ? v : 1;
}

}  // namespace ffd::game::menucls
