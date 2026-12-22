// menu_equip.cpp -- MenuClass's Equip and Magic pages (Milestone 85): EquipFunc and its helpers (EquipTakeOffAll,
// IsEquipTakeOffAll, UnEquip, MakeSort, CalcAfterEquipStatus, SetAfterEquipStatus), MagicFunc, IsPotencialMagic, the
// member pick SelectMember, the item page gates (IsItemSelect, IsItemDelete, CalcItemListSelectCount) and the
// GameClass helpers they read (GetMemberNum, IsDialogExec, IsListSelect, InitTempList).
// See menu_class.h; verified by tools/parity/emu_menu.py (ops 39..56, tools/parity/menu_m85.py).
//
// The functions with shared tails (EquipFunc, MagicFunc) keep the original's block structure: each label is the
// address of the block it stands for.
//
// PARITY-FILE: VERIFIED emu_menu (tools/parity/emu_menu.py ops 39..56: unicorn op-sequence cases)
//
// This software may be modified and distributed under the terms of the MIT license.
#include <cstring>

#include "game/battle_core.h"
#include "game/field_party.h"
#include "game/menu_class.h"

namespace ffd::game::menucls {

bool g_equip_canary = false;

namespace {

using ability::GameState;

int32_t Add(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) + static_cast<uint32_t>(b)); }
int32_t Sub(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) - static_cast<uint32_t>(b)); }
int32_t Mul(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) * static_cast<uint32_t>(b)); }
int32_t Max(int32_t a, int32_t b) { return a > b ? a : b; }  // MATH_MAX(a, b)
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
int32_t MemberID(GameState &g, int32_t slot) { return party::GetPartyMemberID(Party(g), slot); }      // @ 0x3e20e8
int32_t MemberData(GameState &g, int32_t slot) { return party::GetPartyMemberData(Party(g), slot); }  // @ 0x3e3710

// MEMBER_STATUS bytes of roster record `id`.
// PARITY: GLUE-ADAPTER the roster image's extent (the party slots hold -1 / 0..23)
uint8_t *Mem(GameState &g, int64_t id) {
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
int16_t RS16(const uint8_t *p, size_t o) { return static_cast<int16_t>(RU16(p, o)); }
void W16(uint8_t *p, size_t o, uint16_t v) {
    p[o] = static_cast<uint8_t>(v);
    p[o + 1] = static_cast<uint8_t>(v >> 8);
}

// An ITEM_DATA record (GameClass+0x25380 + id * 0x60).
// PARITY: GLUE-ADAPTER the table image's extent (records past it read as zeros; the game's ids stay inside)
const uint8_t *Rec(const std::vector<uint8_t> &t, size_t stride, int64_t i) {
    static const std::array<uint8_t, 0x60> kZero{};
    if (i < 0 || static_cast<size_t>(i + 1) * stride > t.size()) return kZero.data();
    return t.data() + static_cast<size_t>(i) * stride;
}
const uint8_t *Item(const GameState &g, int64_t id) { return Rec(g.t->items, 0x60, id); }

// GameClass+0x17650.. (the list): +4 count, +8 cursor, +0xc, +0x10 the top row, +0x18, +0x1c + 4 k the ids,
// +0xf1c the enabled bits.
// PARITY: GLUE-ADAPTER the list image's extent (offsets outside it read 0 / are dropped)
int32_t L(const GameState &g, int64_t off) {
    if (off < 0 || off + 4 > static_cast<int64_t>(g.list.size())) return 0;
    return R32(g.list.data(), static_cast<size_t>(off));
}
void SetL(GameState &g, int64_t off, int32_t v) {
    if (off < 0 || off + 4 > static_cast<int64_t>(g.list.size())) return;
    std::memcpy(g.list.data() + off, &v, 4);
}
constexpr int64_t kLCols = 0, kLCount = 4, kLCursor = 8, kLC = 0xc, kLTop = 0x10, kL14 = 0x14, kLIds = 0x1c,
                  kLBits = 0x1856c - 0x17650;
int32_t LId(const GameState &g, int64_t k) { return L(g, kLIds + 4 * k); }

int32_t Bag(const GameState &g, int64_t i) {  // [GameClass+0x25340][i]
    if (i < 0 || i >= ability::kMaxItems) return 0;  // PARITY: GLUE-ADAPTER the bag's extent (the cursors stay inside)
    return g.item_order[static_cast<size_t>(i)];
}
int32_t Count(const GameState &g, int64_t id) {  // [GameClass+0x25338][id]
    if (id < 0 || id >= ability::kMaxItems) return 0;  // PARITY: GLUE-ADAPTER the count table's extent
    return g.item_count[static_cast<size_t>(id)];
}
int32_t Cmd(const Menu &mn, int64_t i) {  // [GameClass+0x34440][i]
    if (i < 0 || i >= static_cast<int64_t>(mn.cmd_list.size())) return 0;  // PARITY: GLUE-ADAPTER the list's extent
    return mn.cmd_list[static_cast<size_t>(i)];
}

void SE(Ctx &c, int32_t n) { c.h.Call(kReserveSE, {n}); }
void Reset(Ctx &c, int32_t a = 1) { c.h.Call(kResetWidget, {a, 1}); }
bool KT(Ctx &c, int32_t mask) { return c.h.Call(kKeyTrigger, {mask}) & 1; }
bool KR(Ctx &c, int32_t mask) { return c.h.Call(kKeyRepeat, {mask}) & 1; }
void Soft(Ctx &c, int32_t a, int32_t b) { c.h.Call(kReserveSoft, {a, b}); }
int32_t NextPos(Ctx &c, int32_t pos, int32_t dir) { return c.h.Call(kGetNextMemberPos, {pos, dir}); }
// GameClass::StartDialog(0, NULL, [GameClass+0x4de00] + 0x190 (system message 0x32), 0x65, 2, true).
void FullDialog(Ctx &c) { c.h.Call(kStartDialog, {0x32, 0, 0x65, 2, 1}); }
// GameClass::SetMemberEquipStatus(int) @ 0x3e6764 (the member's 5 equip words logged).
void EquipStatusId(Ctx &c, int32_t id) {
    const uint8_t *p = Mem(c.g, id);
    c.h.Call(kSetMemberEquipStatusId, {id, RS16(p, 0x4e), RS16(p, 0x50), RS16(p, 0x52), RS16(p, 0x54), RS16(p, 0x56)});
}
// The preview copy SetAfterEquipStatus @ 0x3f965c..0x3f9690 (inlined in SelectMember / EquipFunc /
// CalcAfterEquipStatus): +0x33c + 4 k = the member's +0x1f0 + 4 k (k < 13), +0x358 = CalcViewAtc.
void PreviewCopy(Ctx &c, int32_t id) {
    const uint8_t *p = Mem(c.g, id);
    for (size_t k = 0; k < 0x34; k += 4) {
        if (k == 0x1c) SetI32(c.menu.m, 0x358, c.h.Call(kCalcViewAtc, {id}));
        else SetI32(c.menu.m, 0x33c + k, R32(p, 0x1f0 + k));
    }
}
// +0x308..+0x33b = +0x33c..+0x36f (the shown stats).
void ShownCopy(Image &m) { std::memmove(m.data() + 0x308, m.data() + 0x33c, 0x34); }
// The list scroll (+0xbe4) kept around row `row`: rows of +0xbf4, the view +0xbf8 high.
void Scroll(Image &m, int32_t row) {
    const int32_t h = I32(m, 0xbf4), s = I32(m, 0xbe4);
    int32_t v = Mul(h, row);
    if (s <= v) {
        v = Sub(Add(Mul(h, row), h), I32(m, 0xbf8));
        if (s >= v) return;
    }
    SetI32(m, 0xbe4, v);
}
// The member change SelectMember @ 0x402cbc..0x402da4 / EquipFunc @ 0x400828..0x400910: false when `pos` is the
// current member.
bool ChangeMember(Ctx &c, int32_t pos) {
    Image &m = c.menu.m;
    if (pos == I32(m, 0x38)) return false;
    SE(c, 1);
    EquipStatusId(c, MemberID(c.g, pos));
    SetI32(m, 0x38, pos);
    PreviewCopy(c, MemberID(c.g, pos));
    ShownCopy(m);
    Reset(c);
    return true;
}

// MenuClass::IsEquip's argument checks @ 0x4111dc..0x411248 (its _sprintf), then the verified MenuIsEquip.
void IsEquipLog(Ctx &c, int32_t item, int32_t part, int32_t member) {
    if (static_cast<uint32_t>(Sub(item, 0x280)) <= static_cast<uint32_t>(-0x280)) {
        c.h.Sprintf("IsEquip  item err  item =%d", {item});
    } else if (static_cast<uint32_t>(part) >= 5u) {
        c.h.Sprintf("IsEquip  parts err  parts =%d", {part});
    } else if (static_cast<uint32_t>(member) >= 0x18u) {
        c.h.Sprintf("IsEquip  chara err  chara =%d", {member});
    }
}
bool IsEquip(Ctx &c, int32_t item, int32_t part, int32_t member, bool flag) {
    IsEquipLog(c, item, part, member);
    return btl::MenuIsEquip(c.g, item, part, member, flag);
}

}  // namespace

// MenuClass::IsEquip(int, int, int, bool) @ 0x4111bc: the argument log, then the verified MenuIsEquip.
// PARITY: VERIFIED MenuClass::IsEquip @ 0x4111bc..0x411564 (the argument checks; BattleClass MenuIsEquip M54); emu_menu
bool IsEquipChecked(Ctx &c, int32_t item, int32_t part, int32_t member, bool flag) {
    return IsEquip(c, item, part, member, flag);
}

// PARITY: VERIFIED GameClass::GetMemberNum @ 0x3ea7d0..0x3ea880; emu_menu
int32_t GetMemberNum(const ability::GameState &g) {
    int32_t n = 0;
    for (int i = 0; i < 8; ++i) {
        const int64_t k = static_cast<int64_t>(g.party) * 8 + i;
        // (party 2's 8 words; GameState holds 3 parties: words past them are the gil, -1 only for an empty bag 0)
        const int32_t v = k >= 0 && k < 24 ? g.party_slots[static_cast<size_t>(k)] : k == 24 ? g.money[0] : 0;
        n += v != -1;
    }
    return n;
}

// GameClass::GetNextMemberPos(int pos, int dir) @ 0x3e708c..0x3e7270: the first filled party slot from pos (mod 8,
// C remainder) stepping by dir, 8 tries; the ninth position unchecked.
namespace {
int32_t Mod8(int32_t x) {
    const int32_t a = Add(x, 8);
    return Sub(a, (a < 0 ? Add(x, 15) : a) & ~7);
}
int32_t SlotWord(const ability::GameState &g, int64_t k) {
    if (k >= 0 && k < 24) return g.party_slots[static_cast<size_t>(k)];
    return k == 24 ? g.money[0] : 0;  // PARITY: GLUE-ADAPTER (GameClass+0x21488; positions stay -8..7)
}
}  // namespace
// PARITY: VERIFIED GameClass::GetNextMemberPos @ 0x3e708c..0x3e7270; emu_menu
int32_t GetNextMemberPos(const ability::GameState &g, int32_t pos, int32_t dir) {
    int32_t p = Mod8(pos);
    for (int i = 0; i < 8; ++i) {
        if (SlotWord(g, static_cast<int64_t>(g.party) * 8 + p) != -1) return p;
        p = Mod8(Add(p, dir));
    }
    return p;
}

// PARITY: VERIFIED GameClass::IsListSelect @ 0x3e2af4..0x3e2b20 / InitTempList @ 0x3e1db4..0x3e1dc4; emu_menu
bool IsListSelect(const ability::GameState &g, int32_t i) {
    const int32_t w = (i < 0 ? Add(i, 31) : i) >> 5;
    return (static_cast<uint32_t>(L(g, kLBits + 4 * static_cast<int64_t>(w))) >> (static_cast<uint32_t>(i) & 31u)) & 1u;
}
void InitTempList(ability::GameState &g) { SetL(g, kLCount, 0); }

// PARITY: VERIFIED MenuClass::IsPotencialMagic @ 0x411624..0x411644; emu_menu
bool IsPotencialMagic(const uint8_t *member, const uint8_t *mgc) {
    const int32_t w = RS16(member, 0x28c + 2 * static_cast<size_t>(mgc[0x10]));
    return (static_cast<uint32_t>(w) >> (static_cast<uint32_t>(mgc[0x11] - 1) & 31u)) & 1u;
}

// PARITY: VERIFIED MenuClass::SetAfterEquipStatus @ 0x3f9610..0x3f96a8; emu_menu
void SetAfterEquipStatus(Ctx &c, int32_t member) { PreviewCopy(c, member); }

// PARITY: VERIFIED MenuClass::UnEquip @ 0x404bdc..0x404c94; emu_menu
bool UnEquip(Ctx &c, int32_t part, int32_t member) {
    if (static_cast<uint32_t>(part) >= 5u) {
        c.h.Sprintf("UnEquip  parts err  parts =%d", {part});
        return false;
    }
    uint8_t *p = Mem(c.g, member);
    const int16_t id = RS16(p, 0x4e + 2 * static_cast<size_t>(part));
    if (id == 0) return false;
    if (btl::AddItem(c.g, id, 1) != 0) return false;
    W16(p, 0x4e + 2 * static_cast<size_t>(part), 0);
    return true;
}

// The bag-full checks EquipTakeOffAll @ 0x402e34..0x402f0c / IsEquipTakeOffAll @ 0x4035fc..0x403714: true when a
// worn piece (> 0) has 99 or more in the bag (98 for a weapon worn in both hands).
namespace {
bool TakeOffFull(const GameState &g, const uint8_t *p) {
    const int16_t h0 = RS16(p, 0x4e);
    const uint16_t h1 = RU16(p, 0x50);
    if (h0 >= 1) {
        const int32_t n = Count(g, static_cast<uint16_t>(h0));
        if (static_cast<uint16_t>(h0) == h1) {
            if (n > 0x61) return true;
        } else if (n > 0x62) {
            return true;
        }
    }
    for (size_t o = 0x50; o <= 0x56; o += 2) {
        const int16_t v = RS16(p, o);
        if (v >= 1 && Count(g, static_cast<uint16_t>(v)) > 0x62) return true;
    }
    return false;
}
}  // namespace

// PARITY: VERIFIED MenuClass::EquipTakeOffAll @ 0x402ddc..0x403018; emu_menu
bool EquipTakeOffAll(Ctx &c, int32_t slot) {
    GameState &g = c.g;
    const int32_t d = MemberData(g, slot);
    uint8_t *p = Mem(g, d);
    const int8_t self = static_cast<int8_t>(p[0x30]);
    if (TakeOffFull(g, Mem(g, self))) {
        SE(c, 3);
        return true;
    }
    for (int32_t k = 0; k < 5; ++k) {
        if ((static_cast<uint32_t>(R32(p, 0x58)) >> k) & 1u) continue;
        const int16_t v = RS16(p, 0x4e + 2 * static_cast<size_t>(k));
        if (v < 1) continue;
        W16(p, 0x4e + 2 * static_cast<size_t>(k), 0);
        btl::AddItem(g, static_cast<uint16_t>(v), 1);
    }
    EquipStatusId(c, static_cast<int8_t>(p[0x30]));
    return false;
}

// PARITY: VERIFIED MenuClass::IsEquipTakeOffAll @ 0x4035c4..0x403720; emu_menu
bool IsEquipTakeOffAll(Ctx &c, int32_t member) { return !TakeOffFull(c.g, Mem(c.g, member)); }

// PARITY: VERIFIED MenuClass::CalcAfterEquipStatus @ 0x404e94..0x40507c; emu_menu
void CalcAfterEquipStatus(Ctx &c, int32_t member, int32_t part, int32_t item) {
    GameState &g = c.g;
    uint8_t *p = Mem(g, member);
    bool cleared = false;
    int32_t other = 0;
    uint16_t old_other = 0;
    if (static_cast<uint32_t>(part) <= 1u) {
        const uint16_t f = RU16(Item(g, item), 0x26);
        if ((f & 1) || ((p[0x12c] & 2) && (f & 2))) {  // 0x404f2c: the other hand comes off for the preview
            other = part == 0 ? 1 : 0;
            old_other = RU16(p, 0x4e + 2 * static_cast<size_t>(other));
            if (old_other != 0) {
                cleared = true;
                W16(p, 0x4e + 2 * static_cast<size_t>(other), 0);
            }
        }
    }
    const size_t eo = 0x4e + 2 * static_cast<size_t>(static_cast<int64_t>(part));
    const uint16_t old = RU16(p, eo);
    W16(p, eo, static_cast<uint16_t>(item));
    c.h.Call(kSetMemberEquipStatus, {member});
    PreviewCopy(c, member);
    W16(p, eo, old);
    if (cleared) W16(p, 0x4e + 2 * static_cast<size_t>(other), old_other);
    c.h.Call(kSetMemberEquipStatus, {member});
}

// PARITY: VERIFIED MenuClass::MakeSort @ 0x40507c..0x4053ac (g_EquipSortValList modes; GameClass::QuickSort real);
// emu_menu
void MakeSort(Ctx &c, int32_t part, int32_t member, bool remove_entry, int32_t mode) {
    GameState &g = c.g;
    SetL(g, kLCount, 0);
    if (remove_entry) {
        SetL(g, kLIds, 0);
        SetL(g, kLCount, 1);
        SetL(g, kLBits, L(g, kLBits) | 1);
    }
    for (int32_t i = 0; i < ability::kMaxItems; ++i) {
        const int32_t id = g.item_order[static_cast<size_t>(i)];
        if (id == 0 || !IsEquip(c, id, part, member, false)) continue;
        const int32_t n = L(g, kLCount);
        SetL(g, kLIds + 4 * static_cast<int64_t>(n), id);
        const int64_t w = kLBits + 4 * static_cast<int64_t>((n < 0 ? Add(n, 31) : n) >> 5);
        SetL(g, w, static_cast<int32_t>(static_cast<uint32_t>(L(g, w)) | (1u << (static_cast<uint32_t>(n) & 31u))));
        SetL(g, kLCount, Add(L(g, kLCount), 1));
    }
    // GameClass+0x185c0: the s64 sort keys (GameClass memory, not part of GameState: the function builds them).
    static int64_t key[ability::kMaxItems];
    static int32_t ids[ability::kMaxItems];
    std::memset(key, 0, sizeof key);
    const int32_t asc = (mode & 1) ^ (g_equip_canary ? 1 : 0);  // (the canary flips the order)
    for (int32_t pass = 0; pass < 3; ++pass) {
        const int32_t n = L(g, kLCount);
        const int32_t stat38 = (pass != 2) ^ ((mode & 4) >> 2);
        int64_t prev = 0;
        int32_t group = 0;
        for (int32_t i = 0; i < n && i < ability::kMaxItems; ++i) {
            const int32_t id = LId(g, i);
            if (id == 0) {
                key[i] = 0;
                continue;
            }
            const uint8_t *it = Item(g, id);
            int64_t hi = 0;
            int32_t w16;
            if (pass == 0) {
                const uint32_t kind = it[0x10];
                const int32_t not_weapon = (kind - 16u) + 15u < 15u ? 0 : 1;  // cmn w16, #0xf; cset lo
                const int32_t t = (asc ^ not_weapon) << 8;
                w16 = (mode & 2) ? (t | static_cast<int32_t>(kind)) : t;
            } else {
                const int64_t k10 = key[i] >> 10;
                if (prev < k10) {
                    ++group;
                    prev = k10;
                }
                hi = static_cast<int64_t>(static_cast<uint64_t>(static_cast<uint32_t>(group)) << 32);
                const int32_t a = stat38 ? RS16(it, 0x38) : RS16(it, 0x3c);
                const int32_t b = stat38 ? RS16(it, 0x3a) : RS16(it, 0x3e);
                w16 = Sub(0xffff, Add(b, static_cast<int32_t>(static_cast<uint32_t>(a) << 8)));
            }
            const int32_t sh = static_cast<int32_t>(static_cast<uint32_t>(w16) << 10);
            key[i] = static_cast<int64_t>(static_cast<uint64_t>(hi) + static_cast<uint64_t>(static_cast<int64_t>(id)) +
                                          static_cast<uint64_t>(static_cast<int64_t>(sh)));
        }
        for (int32_t i = 0; i < ability::kMaxItems; ++i) ids[i] = LId(g, i);
        btl::QuickSort(key, ids, remove_entry ? 1 : 0, Sub(n, 1), ability::kMaxItems);
        for (int32_t i = 0; i < ability::kMaxItems; ++i) SetL(g, kLIds + 4 * static_cast<int64_t>(i), ids[i]);
    }
    SetL(g, kLCols, 5);
    SetL(g, kLCursor, 0);
    SetL(g, kLC, 0);
    SetL(g, kLTop, 0);
    SetL(g, kLTop + 4, -1);  // q0 @ 0x6fc00 = {0, 0, 0, -1}
}

// PARITY: VERIFIED MenuClass::SelectMember @ 0x402b8c..0x402ddc; emu_menu
bool SelectMember(Ctx &c, int32_t keys, int32_t lr_id) {
    Image &m = c.menu.m;
    const int32_t cur = I32(m, 0x38);
    if (GetMemberNum(c.g) >= 2) c.h.Call(kMoveSlide, {});
    if (KT(c, 0x100020)) return true;
    if (KT(c, 0x400000) || I32(m, 0xba8) == 0x186) {
        SE(c, 1);
        SetI32(m, 0x14, 0);
        return false;
    }
    if (keys != 1) return false;
    int32_t pos;
    if (KR(c, 0x82)) {
        pos = NextPos(c, Sub(cur, 1), -1);
    } else if (KR(c, 0x208)) {
        pos = NextPos(c, Add(cur, 1), 1);
    } else if (I32(m, 0xbd0) == 4) {
        const int32_t d = I32(m, 0xbd8);
        pos = NextPos(c, Sub(cur, d), Sub(0, d));
    } else {
        pos = c.h.Call(kCalcPlayerIconTapIndex, {});
        if (pos < 0) {
            const int32_t d = c.h.Call(kChangeCurrentMember, {lr_id});
            pos = d != 0 ? NextPos(c, Add(d, cur), d) : cur;
        }
    }
    ChangeMember(c, pos);
    return false;
}

// PARITY: VERIFIED MenuClass::IsItemSelect @ 0x403c5c..0x403d28; emu_menu
bool IsItemSelect(Ctx &c, int32_t cursor) {
    const int32_t id = Bag(c.g, cursor);
    if (id == 0) return false;
    const uint8_t *it = GetItemData(c, id);
    if (!it) it = Item(c.g, -1);  // PARITY: GLUE-ADAPTER (the bag holds ids < 0x280: GetItemData is never NULL here)
    uint16_t f = RU16(it, 0x20);
    if ((f & 8) && (c.menu.m[0x1d] & 4)) {
        if (c.h.Call(kIsSaveEnabled, {}) & 1) return true;
        f = RU16(it, 0x20);
    }
    if ((f & 2) && c.menu.g42d01) return false;
    if (f & 1) return true;
    const uint32_t kind = it[0x10];
    return kind != 0xf && kind - 1u < 0x17u;
}

// PARITY: VERIFIED MenuClass::IsItemDelete @ 0x403d28..0x403e0c; emu_menu
bool IsItemDelete(Ctx &c, int32_t cursor, bool ask) {
    const int32_t id = Bag(c.g, cursor);
    if (id <= 0) {
        SE(c, 3);
        return id > 0;
    }
    const uint8_t *it = GetItemData(c, id);
    if (!it) it = Item(c.g, -1);  // PARITY: GLUE-ADAPTER (ids < 0x280 in the bag)
    if (RU16(it, 0x26) & 8) {
        SE(c, 3);
    } else if (ask) {
        SE(c, 1);
        c.h.Call(kSetUserValue, {0xf, id});
        c.h.Call(kGetSystemMessage, {0x30});
        c.h.Call(kStartDialog, {0x30, 1, 0x65, 2, 1});
    } else {
        btl::AddItem(c.g, id, -1);
    }
    return id > 0;
}

// PARITY: VERIFIED MenuClass::CalcItemListSelectCount @ 0x3f9548..0x3f95fc; emu_menu
void CalcItemListSelectCount(Ctx &c) {
    Image &m = c.menu.m;
    int32_t n = 2;
    SetI32(m, 0x2c8, 2);
    for (int32_t i = 0; i < ability::kMaxItems; ++i) {
        if (c.g.item_order[static_cast<size_t>(i)] == 0) continue;
        n = i + 1;
        SetI32(m, 0x2c8, n);
    }
    if ((static_cast<uint32_t>(n) & 0x80000001u) == 1u) {
        n = Add(n, 1);
        SetI32(m, 0x2c8, n);
    }
    n = Max(n, 2);
    SetI32(m, 0x2c8, n);
    if (I32(m, 0x28) >= Sub(n, 1)) SetI32(m, 0x28, Sub(n, 1));
    const int32_t h = n < 0 ? Add(n, 1) : n;
    SetI32(m, 0xbe8, Add(Sub(n, h & ~1), h >> 1));
}

// PARITY: VERIFIED MenuClass::EquipFunc @ 0x3ffec8..0x400b7c (jump table 0x319e16); emu_menu
void EquipFunc(Ctx &c) {
    Image &m = c.menu.m;
    GameState &g = c.g;
    int32_t w20, w21, w22 = -1, w24 = 0, w8 = 0;
    const int32_t entry_slot = I32(m, 0x38);
    const int32_t member = MemberID(g, entry_slot);
    const int32_t mdata = MemberData(g, entry_slot);
    w20 = member;
    w21 = entry_slot;
    if (c.menu.g4def0 & 1) return;  // GameClass::IsDialogExec @ 0x3d9b98
    const int32_t sub = I32(m, 0x40);
    if (static_cast<uint32_t>(sub) > 11u) return;
    switch (sub) {
        case 0:
            w24 = 0;
            w8 = 1;
            SetI32(m, 0x2c, 0);
            goto L150;
        case 10:
            Soft(c, 0x12, 1);
            if (!KT(c, 0x7f03fe) && !c.menu.touch10) return;
            goto S1;
        case 1: goto S1;
        case 11:
            Soft(c, 0x12, 1);
            if (!KT(c, 0x7f03fe) && !c.menu.touch10) return;
            goto S2;
        case 2: goto S2;
        default: return;
    }
S1:
    Soft(c, 0x12, 1);
    if (GetMemberNum(g) >= 2 && !(c.menu.g4deb0 & 2)) c.h.Call(kMoveSlide, {});
    if (!KT(c, 0x100020) && I32(m, 0xba8) != Add(I32(m, 0x2c), 0x2710)) goto L25c;
    // 0x40000c: the slot is picked.
    if (I32(m, 0x28) != 0) goto L050;
    {
        const uint8_t *self = Mem(g, static_cast<int8_t>(Mem(g, mdata)[0x30]));
        const int32_t part = I32(m, 0x2c);
        if ((static_cast<uint32_t>(R32(self, 0x58)) >> (static_cast<uint32_t>(part) & 31u)) & 1u) goto L044;
        if (static_cast<uint32_t>(part) <= 1u) {
            const int16_t oh = RS16(self, 0x4e + 2 * static_cast<size_t>(part == 0 ? 1 : 0));
            if (oh != 0) {
                const uint16_t f = RU16(Item(g, oh), 0x26);
                if (f & 1) goto L044;
                if ((self[0x12c] & 2) && (f & 2)) goto L044;
            }
        }
        SE(c, 1);
        w24 = 1;
        SetI32(m, 0x40, 2);
        Reset(c);
        w20 = 1;
        goto L058;
    }
L044:
    SE(c, 3);
L050:
    w24 = 0;
    w20 = 0;
L058:
    w21 = w20 != 0;
    w22 = -1;
    if (I32(m, 0x40) != 10 || I32(m, 0x14) != 5) goto L7dc;
    SetI32(m, 0x40, 1);
    Reset(c);
    if (w20 != 0) goto L164;
    return;
S2:
    Soft(c, 0x12, 1);
    if (KT(c, 0x200000) || I32(m, 0xba8) == 0x18a) {
        SetI32(m, 0x2d4, Add(I32(m, 0x2d4), 1) % 3);
        w24 = 1;
        SE(c, 1);
        w8 = 11;
        goto L150;
    }
    goto L2dc;
L150:
    SetI32(m, 0x40, w8);
    Reset(c);
L164:
    w22 = -1;
L168: {
    const int32_t part = I32(m, 0x2c);
    const int32_t id = MemberID(g, I32(m, 0x38));
    const int32_t k = Add(Max(0, I32(m, 0x2d4)), Mul(I32(m, 0x2c), 3));
    // MenuClass::g_EquipSortValList @ 0x319f28 (15 entries: part * 3 + the sort order +0x2d4).
    static constexpr int32_t kSortVal[15] = {0, 1, 2, 0, 1, 2, 1, 5, 2, 1, 5, 2, 1, 5, 2};
    const int32_t mode = k >= 0 && k < 15 ? kSortVal[k] : 0;  // PARITY: GLUE-ADAPTER the table's extent (+0x2c < 5)
    MakeSort(c, part, id, true, mode);
    SetI32(m, 0x30, 0);
    SetI32(m, 0xbe4, 0);
    const int32_t n = L(g, kLCount);
    SetI32(m, 0xbe8, n);
    if (n >= 2) {
        SetI32(m, 0x30, 1);
        SetL(g, kL14 + 4, 1);  // GameClass+0x17668
        SetL(g, kLCursor, 1);
        SetL(g, kLC, 1);
    }
    if (w22 >= 0 && w22 < L(g, kLCount)) {
        SetI32(m, 0x30, w22);
        SetL(g, kL14 + 4, w22);
        SetL(g, kLCursor, w22);
    }
    if (w24 == 0) return;
    return CalcAfterEquipStatus(c, MemberID(g, I32(m, 0x38)), I32(m, 0x2c), LId(g, I32(m, 0x30)));
}
L25c:
    if (KT(c, 0x200000) || I32(m, 0xba8) == 0x18a) {
        SetI32(m, 0x2d4, Add(I32(m, 0x2d4), 1) % 3);
        SE(c, 1);
        w24 = 0;
        w8 = 10;
        goto L150;
    }
    if (KT(c, 0x400000) || I32(m, 0xba8) == 0x186) {
        SE(c, 1);
        w24 = 0;
        w20 = 0;
        SetI32(m, 0x14, 0);
        goto L058;
    }
    if (c.menu.g4deb0 & 2) goto L91c;
    if (KR(c, 0x82)) {
        w20 = NextPos(c, Sub(w21, 1), -1);
        goto L828;
    }
    if (KR(c, 0x208)) {
        w20 = NextPos(c, Add(w21, 1), 1);
        goto L828;
    }
    if (I32(m, 0xbd0) != 4) goto L91c;
    {
        const int32_t d = I32(m, 0xbd8);
        w20 = NextPos(c, Sub(w21, d), Sub(0, d));
        goto L828;
    }
L91c: {
    if (KR(c, 0x20004)) {
        w21 = -1;
        goto L974;
    }
    if (KR(c, 0x80100)) {
        w21 = 1;
        goto L974;
    }
    const int32_t pick = I32(m, 0xba8);
    const int32_t t = Sub(pick, 0x2710);
    if (static_cast<uint32_t>(t) < 5u) {
        w21 = Sub(t, I32(m, 0x2c));
        if (w21 == 0) goto L050;
        goto L974;
    }
    if (pick == 0xa9) {  // 0x4009fc: remove all
        if (!EquipTakeOffAll(c, I32(m, 0x38))) {
            SE(c, 1);
            EquipStatusId(c, MemberID(g, w21));
            w20 = 1;
            SetAfterEquipStatus(c, MemberID(g, I32(m, 0x38)));
            w24 = 0;
            ShownCopy(m);
            goto L058;
        }
        SE(c, 3);
        FullDialog(c);
        w21 = 1;
        w24 = 0;
        w20 = 0;
        SetI32(m, 0x50, w21);
        goto L058;
    }
    if (pick == 0xa8) {  // 0x4009d4: optimum
        if (c.h.Call(kSetEquipStrong, {mdata}) & 1) {
            w21 = 1;
            SE(c, 1);
        } else {
            FullDialog(c);
            w21 = 0;
            SE(c, 3);
        }
        SetAfterEquipStatus(c, w20);
        w24 = 0;
        w20 = w21;
        ShownCopy(m);
        goto L058;
    }
    if (c.menu.g4deb0 & 2) goto L050;
    w20 = c.h.Call(kCalcPlayerIconTapIndex, {});
    if (w20 >= 0) goto L828;
    const int32_t d = c.h.Call(kChangeCurrentMember, {0xa4});
    if (d == 0) goto L050;
    w20 = NextPos(c, Add(d, w21), d);
    goto L828;
}
L974:
    SE(c, 1);
    w20 = 1;
    w24 = 0;
    SetI32(m, 0x2c, Add(Add(w21, I32(m, 0x2c)), 5) % 5);
    goto L058;
L828:
    if (!ChangeMember(c, w20)) goto L050;
    w20 = 1;
    w24 = 0;
    goto L058;
L2dc: {
    w24 = L(g, kLCursor);
    if (KT(c, 0x100020) || I32(m, 0xba8) == Add(L(g, kLCursor), 0x4e20)) {
        SE(c, 1);
        w22 = L(g, kLCursor);
        w21 = LId(g, w22);
        goto L4ec;
    }
    if (KR(c, 0x20004)) {
        w24 = Sub(w24, 1);
    } else if (KR(c, 0x80100)) {
        w24 = Add(w24, 1);
    } else {
        const int32_t pick = I32(m, 0xba8);
        if (pick > 0x4e1f) w24 = Sub(pick, 0x4e20);
    }
    w22 = -1;
    w21 = -1;
}
L4ec:
    if (w24 >= 0 && w24 != L(g, kLCursor) && w24 < I32(m, 0xbe8)) {
        SE(c, 1);
        SetL(g, kLCursor, w24);
        SetL(g, kLC, w24);
        Scroll(m, w24);
    }
    if (w21 == -1) {  // 0x4005d0
        if (KT(c, 0x400000) || I32(m, 0xba8) == 0x186) {
            SE(c, 1);
            w21 = 1;
            goto L66c;
        }
        const int32_t t = Sub(I32(m, 0xba8), 0x2710);
        if ((static_cast<uint32_t>(t) >> 4) > 0x270u) goto L738;
        SetI32(m, 0x2c, t);
        SE(c, 1);
        w21 = 1;
        goto L66c;
    }
    if (w21 == 0) {  // 0x400570: the remove entry
        if (UnEquip(c, I32(m, 0x2c), w20)) {
            SE(c, 1);
            w21 = 1;
            EquipStatusId(c, w20);
            ShownCopy(m);
            goto L73c;
        }
        SE(c, 3);
        if (RU16(Mem(g, w20), 0x4e + 2 * static_cast<size_t>(static_cast<int64_t>(I32(m, 0x2c)))) != 0) goto L6d0;
        goto L738;
    }
    // 0x400604: equip the picked piece (MenuClass::Equip sets +0x2b4 when the bag cannot take the old one).
    SetI32(m, 0x2b4, 0);
    g.menu_bag_full = 0;
    {
        IsEquipLog(c, w21, I32(m, 0x2c), w20);  // (MenuClass::Equip @ 0x404c94 starts with IsEquip)
        const bool ok = btl::MenuEquip(g, w21, I32(m, 0x2c), w20);
        if (g.menu_bag_full) SetI32(m, 0x2b4, g.menu_bag_full);
        if (ok) {
            SE(c, 1);
            w21 = 1;
            EquipStatusId(c, w20);
            ShownCopy(m);
            goto L66c;
        }
    }
    SE(c, 3);
    if (I32(m, 0x2b4) == 0) goto L738;
L6d0:
    FullDialog(c);
    w21 = 1;
    EquipStatusId(c, w20);
    goto L73c;
L66c:
    SetI32(m, 0x40, w21);
    Reset(c);
    goto L73c;
L738:
    w21 = 0;
L73c: {
    const int32_t at = Add(L(g, kLCursor), L(g, kLTop));
    if (I32(m, 0x30) != at) {
        SetI32(m, 0x30, at);
        CalcAfterEquipStatus(c, MemberID(g, I32(m, 0x38)), I32(m, 0x2c), LId(g, I32(m, 0x30)));
    }
    w24 = 0;
    if (I32(m, 0x40) == 11 && I32(m, 0x14) == 5) {
        SetI32(m, 0x40, 2);
        Reset(c);
        if (!(w21 & 1)) return;
        w24 = 0;
        goto L168;
    }
}
L7dc:
    if (w21 & 1) goto L168;
}

// PARITY: VERIFIED MenuClass::MagicFunc @ 0x3ff258..0x3ffec8 (jump table 0x319e12); emu_menu
bool MagicFunc(Ctx &c) {
    Image &m = c.menu.m;
    GameState &g = c.g;
    Menu &mn = c.menu;
    const int32_t w20 = I32(m, 0x38);
    const int32_t caster = MemberData(g, w20);
    int32_t w21 = 0, w22 = 0;
    const int32_t sub = I32(m, 0x40);
    if (static_cast<uint32_t>(sub) > 3u) return false;
    const auto list_mgc = [&](int32_t mem) {  // InitTempList + MakeList_Mgc(member, the page's command, false)
        InitTempList(g);
        if (mn.cmd_count >= 1) c.h.Call(kMakeListMgc, {mem, Cmd(mn, I32(m, 0x28)), 0});
    };
    if (sub == 0) {
        Soft(c, 0, 1);
        const int32_t ncmd = mn.cmd_count;
        const int32_t w24 = I32(m, 0x28);
        if (SelectMember(c, 1, 0x9a) || I32(m, 0xba8) == Add(w24, 0x4e20)) {
            if (ncmd >= 1) {
                SE(c, 1);
                SetI32(m, 0x40, 1);
                SetL(g, kLC + 0xc, 0);  // GameClass+0x17668
                SetL(g, kLC, 0);
                Reset(c);
                SetI32(m, 0x2c, 0);
                SetI32(m, 0x2b4, 0);
                const int32_t rows = SDiv(L(g, kLCount), I32(m, 0xbfc));
                const int32_t s = I32(m, 0xbe4);
                SetI32(m, 0xbe4, 0);
                SetI32(m, 0xc04, s);
                SetI32(m, 0xbe8, rows);
            }
        } else if (ncmd >= 1) {
            int32_t d = KR(c, 0x20004) ? -1 : (KR(c, 0x80100) ? 1 : 0);
            int32_t v = Add(w24, d);
            v = v < 0 ? 0 : (static_cast<uint32_t>(v) < static_cast<uint32_t>(ncmd) ? v : Sub(ncmd, 1));
            const int32_t pick = I32(m, 0xba8);
            SetI32(m, 0x28, v);
            if (pick >= 0x4e20 && static_cast<uint32_t>(Sub(pick, 0x4e20)) < static_cast<uint32_t>(ncmd)) {
                v = Sub(pick, 0x4e20);
                SetI32(m, 0x28, v);
            }
            if (w24 != v) {
                SE(c, 1);
                Scroll(m, I32(m, 0x28));
                const int32_t cmd = Cmd(mn, I32(m, 0x28));
                InitTempList(g);
                if (mn.cmd_count >= 1) c.h.Call(kMakeListMgc, {caster, cmd, 0});
            }
        }
        // 0x3ff38c
        if (w20 == I32(m, 0x38)) return false;
        const int32_t d = MemberData(g, I32(m, 0x38));
        c.h.Call(kCreateMemberMenuCommand, {d});
        int32_t cur = I32(m, 0x28);
        if (cur >= mn.cmd_count) {
            cur = Max(0, Sub(mn.cmd_count, 1));
            SetI32(m, 0x28, cur);
        }
        SetI32(m, 0xbe8, mn.cmd_count);
        Scroll(m, cur);
        list_mgc(d);
        return false;
    }
    if (sub == 1) {
        Soft(c, 0, 1);
        if (GetMemberNum(g) >= 2) c.h.Call(kMoveSlide, {});
        if (KT(c, 0x400000) || I32(m, 0xba8) == 0x186) {
            SE(c, 1);
            SetI32(m, 0x40, 0);
            Reset(c);
            SetI32(m, 0xbe4, I32(m, 0xc04));
            SetL(g, kLTop, 0);
            SetL(g, kLCursor, 0);
            SetI32(m, 0xbe8, mn.cmd_count);
            return false;
        }
        if (KR(c, 0x82)) {
            w21 = NextPos(c, Sub(w20, 1), -1);
        } else if (KR(c, 0x208)) {
            w21 = NextPos(c, Add(w20, 1), 1);
        } else if (I32(m, 0xbd0) == 4) {
            const int32_t d = I32(m, 0xbd8);
            w21 = NextPos(c, Sub(w20, d), Sub(0, d));
        } else {
            w21 = c.h.Call(kCalcPlayerIconTapIndex, {});
            if (w21 < 0) {
                const int32_t d = c.h.Call(kChangeCurrentMember, {0x9a});
                if (d != 0) {
                    w21 = NextPos(c, Add(d, w20), d);
                } else {
                    // 0x3ffba8: the spell list.
                    w21 = L(g, kLCursor);
                    if (KT(c, 0x100020) || I32(m, 0xba8) == Add(w21, 0x4e20)) {
                        if (IsListSelect(g, w21)) {
                            SE(c, 1);
                            w22 = 1;
                        } else {
                            SE(c, 3);
                            w22 = 0;
                        }
                    } else if (KR(c, 0x10010)) {
                        w22 = 0;
                        w21 = Sub(w21, 1);
                    } else if (KR(c, 0x40040)) {
                        w22 = 0;
                        w21 = Add(w21, 1);
                    } else if (KR(c, 0x20004)) {
                        w22 = 0;
                        w21 = Sub(w21, I32(m, 0xbfc));
                    } else if (KR(c, 0x80100)) {
                        w22 = 0;
                        w21 = Add(I32(m, 0xbfc), w21);
                    } else {
                        w22 = 0;
                        const int32_t pick = I32(m, 0xba8);
                        if (pick > 0x4e1f) w21 = Sub(pick, 0x4e20);
                    }
                    int32_t w1 = L(g, kLCursor);
                    if (w21 >= 0 && w21 != w1 && w21 < L(g, kLCount)) {
                        SE(c, 1);
                        const int32_t row = SDiv(w21, I32(m, 0xbfc));
                        SetL(g, kLCursor, w21);
                        Scroll(m, row);
                        w1 = w21;
                    }
                    if (w22 != 0) {
                        if (IsListSelect(g, w1)) {
                            SE(c, 1);
                            const uint8_t *mg = GetMgcData(c, LId(g, L(g, kLCursor)));
                            if (mg[0x3c] != 0) {  // a field spell (Teleport ...): its item event
                                const int32_t d = MemberData(g, I32(m, 0x38));
                                if (R32(Mem(g, d), 0x11c) < mg[0x19]) {
                                    SE(c, 3);
                                    return false;
                                }
                                c.h.Call(kCallItemEvent, {mg[0x3c] - 1});
                                AddMagicPoint(g, I32(m, 0x38), -static_cast<int32_t>(mg[0x19]));
                                return (mg[0x20] >> 4) & 1;
                            }
                            SetI32(m, 0x40, 2);
                            Reset(c);
                            SetI32(m, 0x30, NextPos(c, 0, 1));
                            c.h.Call(kReadMenuImageAll, {g.party * 8, 8, I32(m, 0x5f0) == 1 ? 1 : 0});
                        } else {
                            SE(c, 3);
                        }
                    }
                    w21 = w20;
                }
            }
        }
        // 0x3ff938
        if (w21 == I32(m, 0x38)) return false;
        SE(c, 1);
        SetI32(m, 0x38, w21);
        const int32_t d = MemberData(g, w21);
        c.h.Call(kCreateMemberMenuCommand, {d});
        SetI32(m, 0x28, 0);
        SetI32(m, 0xbe4, 0);
        SetI32(m, 0xbe8, mn.cmd_count);
        SetL(g, kLTop, 0);
        SetL(g, kLCursor, 0);
        list_mgc(d);
        SetI32(m, 0x40, 0);
        Reset(c);
        return false;
    }
    if (sub == 2) {
        const int32_t wid = static_cast<int32_t>(P(m, 0xc18));
        c.h.Call(kGetItem, {wid, 0});
        if (P(m, 0xc18)) c.h.Call(kWidgetUpdate, {static_cast<int32_t>(P(m, 0xc18))});
        {
            const uint8_t *mg = GetMgcData(c, LId(g, L(g, kLCursor)));
            Soft(c, (mg[0x44] & 2) ? Add(I32(m, 0x2b4), 0xf) : 0, 1);
        }
        const Widget &wd = mn.widget[static_cast<size_t>(wid) & 3];
        if (wd.w40 == 1) {
            if (wd.w44 == 1) {
                if (I32(m, 0x2b4) == 0) {
                    mn.item.e0 = 0;
                    SetI32(m, 0x2b4, 1);
                    return false;
                }
                mn.item.e0 = 0;
                goto Cast;
            }
            if (wd.w44 != 0) return false;
            const int32_t k = wd.w48;
            const int32_t entry = mn.item.b0[static_cast<size_t>(k) & 7];
            if (MemberID(g, k) == -1) return false;
            if (mn.item.e0 == entry) {
                SetI32(m, 0x30, k);
                SetI32(m, 0x2b4, 0);
                goto Cast;
            }
            mn.item.e0 = entry;
            SetI32(m, 0x2b4, 0);
            return false;
        }
        if (KT(c, 0x100020)) goto Cast;
        if (I32(m, 0xba8) == (I32(m, 0x2b4) == 0 ? Add(I32(m, 0x30), 0x4e20) : 0x192)) goto Cast;
        if (KT(c, 0x400000) || I32(m, 0xba8) == 0x186) {
            SE(c, 1);
            SetI32(m, 0x40, 1);
            Reset(c);
            SetI32(m, 0x2b4, 0);
            return false;
        }
        if (KT(c, 0x250050) || (I32(m, 0x2b4) == 1 && KR(c, 0xa0104)) || I32(m, 0xba8) == 0x192) {
            // 0x3ff9f4: one / all (the spell's +0x44 bit 1)
            const uint8_t *mg = GetMgcData(c, LId(g, L(g, kLCursor)));
            if (!(mg[0x44] & 2)) return false;
            SE(c, 1);
            SetI32(m, 0x2b4, I32(m, 0x2b4) ^ 1);
            return false;
        }
        int32_t pos;
        if (KR(c, 0x20004) && I32(m, 0x2b4) == 0) {
            SE(c, 1);
            pos = NextPos(c, Sub(I32(m, 0x30), 1), -1);
        } else if (KR(c, 0x80100) && I32(m, 0x2b4) == 0) {
            SE(c, 1);
            pos = NextPos(c, Add(I32(m, 0x30), 1), 1);
        } else {
            const int32_t pick = I32(m, 0xba8);
            if ((static_cast<uint32_t>(pick) >> 3) != 0x9c4u) return false;
            SE(c, 1);
            SetI32(m, 0x2b4, 0);
            SetI32(m, 0x30, Sub(I32(m, 0xba8), 0x4e20));
            return false;
        }
        if (pos == I32(m, 0x30)) return false;
        SetI32(m, 0x30, pos);
        return false;
    Cast: {
        const int32_t cur = L(g, kLCursor), top = L(g, kLTop);
        if (!UseMagic(c, LId(g, cur), true)) {
            SE(c, 3);
            return false;
        }
        SetI32(m, 0x40, 3);
        Reset(c);
        c.h.Call(kMakeListMgc, {caster, Cmd(mn, I32(m, 0x28)), 0});
        SetL(g, kLTop, top);
        SetL(g, kLCursor, cur);
        return false;
    }
    }
    // sub 3: after a cast, back to the target pick while the caster's MP lasts.
    const uint8_t *mg = GetMgcData(c, LId(g, L(g, kLCursor)));
    const int32_t d = MemberData(g, I32(m, 0x38));
    if (R32(Mem(g, d), 0x11c) >= mg[0x19]) {
        SetI32(m, 0x40, 2);
        Reset(c, 0);
        return false;
    }
    SetI32(m, 0x40, 1);
    Reset(c);
    SetI32(m, 0x2b4, 0);
    return false;
}

}  // namespace ffd::game::menucls
