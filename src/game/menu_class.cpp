// menu_class.cpp -- MenuClass's entry / dispatch, the item page, the status / shop dispatch, the field use of items
// and spells and the GameClass HP / MP helpers (Milestone 83). See menu_class.h; verified by tools/parity/emu_menu.py.
//
// The functions with shared tails (ItemFunc, UseMagic) keep the original's block structure: each label is the
// address of the block it stands for.
//
// PARITY-FILE: VERIFIED emu_menu (tools/parity/emu_menu.py ops 1..18: unicorn op-sequence cases)
//
// This software may be modified and distributed under the terms of the MIT license.
#include "game/menu_class.h"

#include <cstring>

#include "game/battle_core.h"
#include "game/field_party.h"

namespace ffd::game::menucls {

bool g_menu_canary = false;

namespace {

using ability::GameState;

uint8_t U8(const Image &m, size_t o) { return m[o]; }
void SetU8(Image &m, size_t o, uint8_t v) { m[o] = v; }
int64_t P(const Image &m, size_t o) {
    uint64_t v = 0;
    for (int i = 7; i >= 0; --i) v = v << 8 | m[o + static_cast<size_t>(i)];
    return static_cast<int64_t>(v);
}
void SetI64(Image &m, size_t o, int64_t v) {
    for (int i = 0; i < 8; ++i) m[o + static_cast<size_t>(i)] = static_cast<uint8_t>(static_cast<uint64_t>(v) >> (8 * i));
}
int32_t Add(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) + static_cast<uint32_t>(b)); }
int32_t Sub(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) - static_cast<uint32_t>(b)); }
int32_t Mul(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) * static_cast<uint32_t>(b)); }
int32_t Max(int32_t a, int32_t b) { return a > b ? a : b; }  // MATH_MAX(a, b)
int32_t Min(int32_t a, int32_t b) { return a < b ? a : b; }  // MATH_MIN(a, b)
// The signed divides the compiler emits as multiply-high (smull + asr): truncating C division.
int32_t Div(int32_t a, int32_t d) { return static_cast<int32_t>(static_cast<int64_t>(a) / d); }

party::Table Party(GameState &g) { return party::Table{&g.party, g.party_slots.data(), nullptr}; }
int32_t MemberID(GameState &g, int32_t slot) { return party::GetPartyMemberID(Party(g), slot); }      // @ 0x3e20e8
int32_t MemberData(GameState &g, int32_t slot) { return party::GetPartyMemberData(Party(g), slot); }  // @ 0x3e3710

// MEMBER_STATUS words of roster record `id` (GameClass+0x1a180 + id * 0x4c4).
// PARITY: GLUE-ADAPTER the roster image's extent (ids outside 0..23 are not reached: the party slots hold -1 / 0..23)
uint8_t *Mem(GameState &g, int32_t id) {
    static ability::MemberImage scratch{};
    if (id < 0 || id >= ability::kRosterSize) {
        scratch.fill(0);
        return scratch.data();
    }
    return g.roster[static_cast<size_t>(id)].data();
}
int32_t MI32(GameState &g, int32_t id, size_t o) {
    int32_t v;
    std::memcpy(&v, Mem(g, id) + o, 4);
    return v;
}
void SetMI32(GameState &g, int32_t id, size_t o, int32_t v) { std::memcpy(Mem(g, id) + o, &v, 4); }
int16_t MS16(GameState &g, int32_t id, size_t o) {
    int16_t v;
    std::memcpy(&v, Mem(g, id) + o, 2);
    return v;
}

// A record of a GameClass table image (ability::Tables).
// PARITY: GLUE-ADAPTER the table image's extent (records past it read as zeros; the game's ids stay inside)
const uint8_t *TableRec(const std::vector<uint8_t> &t, size_t stride, int64_t i) {
    static const std::array<uint8_t, 0x60> kZero{};
    if (i < 0 || static_cast<size_t>(i + 1) * stride > t.size()) return kZero.data();
    return t.data() + static_cast<size_t>(i) * stride;
}

uint16_t RU16(const uint8_t *p, size_t o) { return static_cast<uint16_t>(p[o] | p[o + 1] << 8); }
int16_t RS16(const uint8_t *p, size_t o) { return static_cast<int16_t>(RU16(p, o)); }

// (the callers dereference GetItemData's NULL in the original; the port reads a zero record there)
// PARITY: GLUE-ADAPTER NULL record stand-in
const uint8_t *ItemOrZero(const uint8_t *it) {
    static const std::array<uint8_t, 0x60> kZero{};
    return it ? it : kZero.data();
}
int32_t &Bag(GameState &g, int64_t i) { return g.item_order[static_cast<size_t>(i)]; }    // [GameClass+0x25340][i]
int32_t &Count(GameState &g, int64_t i) { return g.item_count[static_cast<size_t>(i)]; }  // [GameClass+0x25338][i]

// The party model refresh UseItem @ 0x403ee8..0x403fac and UseMagic @ 0x40453c..0x404600 inline: every slot of
// GetPartyMemberIDList with a member reloads its menu model (ReadPlayerJobModel(member, anm, slot + 0xb, +0x808 + 4
// slot, 1, +0x5f0 == 1, member +0x120 & 0x80, true), SetAnimeID(anm, 0)) into +0x808 + 4 slot, +0x54 + 4 slot = slot.
void RefreshModels(Ctx &c) {
    Image &m = c.menu.m;
    const int32_t mode = I32(m, 0x5f0);
    for (int32_t i = 0; i < 8; ++i) {
        if (GetPartyMemberIDList(c.g, i) == -1) continue;
        const int32_t id = MemberID(c.g, i);
        const int32_t anm = static_cast<int32_t>(P(m, 0x748 + 8 * static_cast<size_t>(i)));
        const int32_t cond = MI32(c.g, id, 0x120);
        const int32_t r = c.h.Call(kReadPlayerJobModel, {id, anm, i + 0xb, I32(m, 0x808 + 4 * static_cast<size_t>(i)),
                                                         1, mode == 1 ? 1 : 0, cond & 0x80, 1});
        c.h.Call(kSetAnimeID, {anm, 0});
        SetI32(m, 0x808 + 4 * static_cast<size_t>(i), r);
        SetI32(m, 0x54 + 4 * static_cast<size_t>(i), i);
    }
}

// ItemFunc's bag row count (0x3fe8e8..0x3fe974, 0x3fee38..0x3feebc, 0x3fe464..0x3fe668): +0x2c8 = the last used bag
// slot + 1 rounded up to even (at least 2), the cursor +0x28 clamped below it, +0xbe8 = the row count.
void RowCount(Ctx &c) {
    Image &m = c.menu.m;
    int32_t n = 2;
    SetI32(m, 0x2c8, n);
    for (int32_t k = 0; k < 0x280; ++k)
        if (Bag(c.g, k) != 0) {
            n = k + 1;
            SetI32(m, 0x2c8, n);
        }
    if ((static_cast<uint32_t>(n) & 0x80000001u) == 1) SetI32(m, 0x2c8, ++n);
    n = Max(n, 2);
    SetI32(m, 0x2c8, n);
    if (I32(m, 0x28) >= n - 1) SetI32(m, 0x28, n - 1);
    SetI32(m, 0xbe8, n % 2 + n / 2);
}

void SE(Ctx &c, int32_t n) { c.h.Call(kReserveSE, {n}); }
void Reset(Ctx &c) { c.h.Call(kResetWidget, {1, 1}); }
bool KT(Ctx &c, int32_t mask) { return c.h.Call(kKeyTrigger, {mask}) & 1; }
bool KR(Ctx &c, int32_t mask) { return c.h.Call(kKeyRepeat, {mask}) & 1; }
void Soft(Ctx &c, int32_t a, int32_t b) { c.h.Call(kReserveSoft, {a, b}); }

}  // namespace

int32_t I32(const Image &m, size_t off) {
    int32_t v;
    std::memcpy(&v, m.data() + off, 4);
    return v;
}
void SetI32(Image &m, size_t off, int32_t v) { std::memcpy(m.data() + off, &v, 4); }

// GameClass::GetItemData(int) @ 0x3e78a0..0x3e78f0: the record (GameClass+0x25380 + id * 0x60) for id < 0x280
// (unsigned), else _sprintf("GetItemData Err!  IndexOver : %d") and NULL.
// PARITY: VERIFIED GameClass::GetItemData @ 0x3e78a0..0x3e78f0; emu_menu
const uint8_t *GetItemData(Ctx &c, int32_t id) {
    if (static_cast<uint32_t>(id) >= 0x280u) {
        c.h.Sprintf("GetItemData Err!  IndexOver : %d", {id});
        return nullptr;
    }
    return TableRec(c.g.t->items, 0x60, id);
}
// GameClass::GetMgcData(int) @ 0x3e27c8..0x3e27e4: [GameClass+0x343c0] + id * 0x58 (no bounds check).
// PARITY: VERIFIED GameClass::GetMgcData @ 0x3e27c8..0x3e27e4; emu_menu
const uint8_t *GetMgcData(Ctx &c, int32_t id) { return TableRec(c.g.t->magic, 0x58, id); }


// PARITY: VERIFIED GameClass::GetPartyMemberIDList @ 0x3e33b4..0x3e33d0 (GameClass+0x21428 + party * 0x20); emu_menu
int32_t GetPartyMemberIDList(const ability::GameState &g, int32_t i) {
    const int64_t fi = static_cast<int64_t>(g.party) * 8 + i;
    return fi >= 0 && fi < static_cast<int64_t>(g.party_slots.size()) ? g.party_slots[static_cast<size_t>(fi)] : -1;
}

// PARITY: VERIFIED GameClass::AddHitPoint @ 0x3e3694..0x3e3710; emu_menu
void AddHitPoint(ability::GameState &g, int32_t slot, int32_t v) {
    if (static_cast<uint32_t>(slot) > 7u) return;
    const int32_t id = MemberID(g, slot);
    if (id == -1) return;
    SetMI32(g, id, 0x118, Min(Max(Add(MI32(g, id, 0x118), v), 0), MI32(g, id, 0x1f0)));
}

// PARITY: VERIFIED GameClass::AddMagicPoint @ 0x3e375c..0x3e37d8; emu_menu
void AddMagicPoint(ability::GameState &g, int32_t slot, int32_t v) {
    if (static_cast<uint32_t>(slot) > 7u) return;
    const int32_t id = MemberID(g, slot);
    if (id == -1) return;
    SetMI32(g, id, 0x11c, Min(Max(Add(MI32(g, id, 0x11c), v), 0), MI32(g, id, 0x1f4)));
}

// The base max HP / MP (+0x3c / +0x3e, s16) += v clamped to 0..9999 / 0..999, then SetJobStatus(member, false).
// PARITY: VERIFIED GameClass::AddMaxHitPoint @ 0x3e37d8..0x3e3880; emu_menu
void AddMaxHitPoint(Ctx &c, int32_t slot, int32_t v) {
    if (static_cast<uint32_t>(slot) > 7u) return;
    const int32_t id = MemberID(c.g, slot);
    if (id == -1) return;
    const int32_t nv = Min(Max(Add(MS16(c.g, id, 0x3c), v), 0), 9999);
    const int16_t s = static_cast<int16_t>(nv);
    std::memcpy(Mem(c.g, id) + 0x3c, &s, 2);
    c.h.Call(kSetJobStatus, {id, 0});
}

// PARITY: VERIFIED GameClass::AddMaxMagicPoint @ 0x3e3880..0x3e3928; emu_menu
void AddMaxMagicPoint(Ctx &c, int32_t slot, int32_t v) {
    if (static_cast<uint32_t>(slot) > 7u) return;
    const int32_t id = MemberID(c.g, slot);
    if (id == -1) return;
    const int32_t nv = Min(Max(Add(MS16(c.g, id, 0x3e), v), 0), 999);
    const int16_t s = static_cast<int16_t>(nv);
    std::memcpy(Mem(c.g, id) + 0x3e, &s, 2);
    c.h.Call(kSetJobStatus, {id, 0});
}

// (no checks: an empty slot passes the record before the roster, logged as member -1)
// PARITY: VERIFIED GameClass::SetPartyMemberJobStatus @ 0x3e6778..0x3e67b0; emu_menu
void SetPartyMemberJobStatus(Ctx &c, int32_t slot) { c.h.Call(kSetJobStatus, {MemberID(c.g, slot), 0}); }

// n >= 2 targets: v * (kind ? 700 / n + 300 : 500) / 1000 (the udiv uses n itself, MATH_MAX(1, n)'s result is
// dropped).
// PARITY: VERIFIED BattleClass::CalcTargetDivDamage @ 0x39e0e8..0x39e154; emu_menu
int32_t CalcTargetDivDamage(int32_t kind, int32_t v, int32_t n) {
    if (n < 2) return v;
    const int32_t f = kind ? static_cast<int32_t>(700u / static_cast<uint32_t>(n)) + 300 : 500;
    return Div(Mul(f, v), 1000);
}

// PARITY: VERIFIED MenuClass::MenuInit @ 0x3f6df8..0x3f6f94; emu_menu
void MenuInit(Ctx &c, int32_t page, bool flag) {
    Image &m = c.menu.m;
    Host &h = c.h;
    h.Call(kSetMemoryListType, {6});
    for (size_t off : {size_t{0xc10}, size_t{0xc18}, size_t{0xc20}}) {
        if (P(m, off)) {
            h.Call(kWidgetFinalize, {static_cast<int32_t>(P(m, off))});
            if (const int32_t w = static_cast<int32_t>(P(m, off))) {
                h.Call(kWidgetDtor, {w});
                h.Call(kDelete, {w});
            }
            SetI64(m, off, 0);
        }
        const int32_t w = h.Call(kNew, {0x50});
        h.Call(kWidgetCtor, {w});
        SetI64(m, off, w);
        h.Call(kWidgetInitialize, {w});
    }
    SetU8(m, 2, 0);
    SetU8(m, 1, flag ? 1 : 0);
    SetI64(m, 0x28, 0);
    SetI64(m, 0x30, 0);
    SetU8(m, 0, 1);
    SetI64(m, 0x20, 0);
    SetI32(m, 0x40, 0);
    SetI32(m, 0x44, -1);
    SetI32(m, 0xbd8, 0);
    SetI64(m, 0xbd0, 0);
    for (size_t i = 0; i < 24; ++i) {
        const int32_t a = h.Call(kMalloc, {0xf0});
        SetI64(m, 0x748 + 8 * i, a);
        h.Call(kAnmInitialize, {a});
        SetI32(m, 0x808 + 4 * i, -1);
    }
    SetU8(m, 0x303, 0);
    SetI32(m, 0x304, 0);
    SetI32(m, 0x10, page);
    SetI32(m, 0x14, page);
    SetI32(m, 0xc, page);
    h.Call(kInitMenuMode, {page, 1, 1});
    h.Call(kResetMemoryListType, {});
}

// PARITY: VERIFIED MenuClass::UpdateMode @ 0x3fa968..0x3fa9d4; emu_menu
void UpdateMode(Ctx &c) {
    Image &m = c.menu.m;
    const int32_t page = I32(m, 0x14);
    SetI32(m, 0x18, 0);
    SetI32(m, 0x10, page);
    c.h.Call(kInitMenuMode, {page, 0, 0});
    const int32_t next = I32(m, 0x44);
    if (next >= 0) {
        SetI32(m, 0x40, next);
        Reset(c);
    }
    SetI32(m, 0x44, -1);
    c.h.Call(kSetRemainDialog, {0});
}

// PARITY: VERIFIED MenuClass::MenuFunc @ 0x3fa684..0x3fa968 (jump table 0x319d76; UpdateMode inlined); emu_menu
bool MenuFunc(Ctx &c) {
    Image &m = c.menu.m;
    Host &h = c.h;
    SetU8(m, 2, 0);
    if (I32(m, 0x14) != I32(m, 0x10)) UpdateMode(c);
    const int32_t phase = I32(m, 4);
    if (phase == 2) {
        if (I32(m, 8) >= 5) SetU8(m, 2, 1);
    } else if (phase == 1) {
        h.Call(kMoveWidget, {});
        if (U8(m, 0x303)) {
            Soft(c, 0, 1);
            if (KT(c, 0x400000) || c.menu.touch10 || KT(c, -1)) {
                SE(c, 1);
                Reset(c);
                SetU8(m, 0x303, 0);
            }
            return false;
        }
        int32_t r = 0;
        const auto update = [&](size_t off) {
            if (P(m, off)) h.Call(kWidgetUpdate, {static_cast<int32_t>(P(m, off))});
        };
        switch (I32(m, 0x10)) {
            case 0: update(0xc10); r = h.Call(kMenuSelectFunc, {}); break;
            case 1: h.Call(kJobFunc, {}); break;
            case 2: h.Call(kAbilityFunc, {}); break;
            case 3: r = ItemFunc(c) ? 1 : 0; break;
            case 4: r = h.Call(kMagicFunc, {}); break;
            case 5: h.Call(kEquipFunc, {}); break;
            case 6: StatusFunc(c); break;
            case 7: update(0xc10); h.Call(kFormationFunc, {}); break;
            case 8: h.Call(kConfigFunc, {}); break;
            case 9: h.Call(kSuspendFunc, {}); break;
            case 10: SetI32(m, 0x14, 0); break;
            case 11: r = h.Call(kHelpFunc, {}); break;
            case 13: r = ShopFunc(c); break;
            case 15: r = h.Call(kNameInputFunc, {}); break;
            case 16: r = h.Call(kExecWorldMap, {}); break;
            default: break;  // 12, 14 and above 16: nothing
        }
        for (size_t k = 0; k < 24; ++k) {
            const int32_t a = static_cast<int32_t>(P(m, 0x748 + 8 * k));
            if (!a) continue;
            const float f = static_cast<float>(I32(m, 0x18));
            uint32_t bits;
            std::memcpy(&bits, &f, 4);
            if (a > 0 && a < static_cast<int32_t>(c.menu.anm88.size())) c.menu.anm88[static_cast<size_t>(a)] = bits;
            h.Call(kAnmExec, {a});
        }
        if (r & 1) {
            SetI32(m, 4, 2);
            SetI32(m, 8, 0);
        }
    } else if (phase == 0) {
        const int32_t t = I32(m, 8);
        if (t >= 5) {
            SetI32(m, 4, 1);
            SetI32(m, 8, Add(t, 1));
        }
    }
    const bool ret = U8(m, 2) != 0;
    SetI32(m, 0x18, Add(I32(m, 0x18), 1));
    SetI32(m, 8, Add(I32(m, 8), 1));
    return ret;
}

// PARITY: VERIFIED MenuClass::StatusFunc @ 0x400b7c..0x400c74; emu_menu
void StatusFunc(Ctx &c) {
    Image &m = c.menu.m;
    Soft(c, 0, 1);
    if (I32(m, 0x40) != 0) return;
    c.h.Call(kSelectMember, {1, 0xd0});
    int32_t d = 1;
    if (KT(c, 0x10010)) {
    } else if (KT(c, 0x40040)) {
        d = 3;
    } else {
        d = 3;
        const int32_t pick = I32(m, 0xba8);
        if (pick != 0x190 && pick != 0x188) return;
    }
    SE(c, 1);
    SetI32(m, 0x3ec, Add(d, I32(m, 0x3ec)) % 2);
    Reset(c);
}

// Returns w0 (the buy / seal select pages' own result is passed through).
// PARITY: VERIFIED MenuClass::ShopFunc @ 0x401b70..0x401c50 (jump table 0x319e74); emu_menu
bool ShopFunc(Ctx &c) {
    Image &m = c.menu.m;
    Host &h = c.h;
    const int32_t sub = I32(m, 0x40);
    switch (sub) {
        case 0: return h.Call(kShopBuySelect, {}) & 1;
        case 2: h.Call(kShopBuyItem, {}); return false;
        case 3: h.Call(kShopBuyMagic, {}); return false;
        case 4:
        case 5: {
            Soft(c, 0, 0);
            const int32_t t = I32(m, 0x3c8);
            SetI32(m, 0x3c8, Add(t, 1));
            if (t < 0) return false;
            SetI32(m, 0x40, 0);
            Reset(c);
            SetI32(m, 0x28, 0);
            return false;
        }
        case 6: return h.Call(kShopSealSelect, {}) & 1;
        case 7: h.Call(kShopSealItem, {}); return false;
        case 8: h.Call(kShopSealComplete, {}); return false;
        default: return true;  // 1 and above 8 (unsigned)
    }
}

// The argument is not read: the item is the bag slot under the cursor +0x28.
// PARITY: VERIFIED MenuClass::UseItem @ 0x403e0c..0x404038; emu_menu
bool UseItem(Ctx &c, int32_t /*unused*/) {
    Image &m = c.menu.m;
    ability::GameState &g = c.g;
    const int32_t id = Bag(g, I32(m, 0x28));
    const uint8_t *found = GetItemData(c, id);
    if (found) {
        const uint8_t k = found[0x10];
        if (k != 0xf && static_cast<uint32_t>(k - 0x18) >= static_cast<uint32_t>(-0x17)) {  // equipment (1..23)
            SetI32(m, 0x40, 4);
            Reset(c);
            return false;
        }
    }
    const uint8_t *it = ItemOrZero(found);
    if (const uint16_t ev = RU16(it, 0x1a)) {
        c.h.Sprintf("SetItemEvent:%d", {ev - 1});
        c.h.Call(kCallItemEvent, {ev - 1});
    }
    const uint16_t f = RU16(it, 0x20);
    if (f & 0x20) {
        if (f & 0x10) btl::AddItem(g, id, -1);
        return true;
    }
    const uint8_t k = it[0x18];
    if (k > 8) {
        if (k != 0x11) return false;
        SetI32(m, 0x30, 0);
        c.h.Call(kCreateMemoryList, {});
        SetI32(m, 0x40, 6);
        Reset(c);
        return false;
    }
    SetU8(m, 0x2c4, k == 4 ? 1 : 0);
    SetI32(m, 0x30, c.h.Call(kGetNextMemberPos, {0, 1}));
    RefreshModels(c);
    SetI32(m, 0x40, 5);
    Reset(c);
    return false;
}

// PARITY: VERIFIED MenuClass::ItemEffect @ 0x404038..0x4041e0; emu_menu
bool ItemEffect(Ctx &c, const uint8_t *item, int32_t slot, int32_t bag_id) {
    ability::GameState &g = c.g;
    if (static_cast<uint32_t>(slot) > 8u) return false;
    if (MemberID(g, slot) == -1) return false;
    MemberID(g, slot);
    const uint8_t k = item[0x18];
    if (k == 8 || k == 7) {
        const int32_t d = MemberData(g, slot);
        if (MI32(g, d, 0x120) & 0xc0) return false;
        if (k == 8) {
            if (MI32(g, d, 0x1f4) > 998) return false;
            SE(c, 2);
            AddMaxMagicPoint(c, slot, RS16(item, 0x38));
        } else {
            if (MI32(g, d, 0x1f0) > 9998) return false;
            SE(c, 2);
            AddMaxHitPoint(c, slot, RS16(item, 0x38));
        }
        SetPartyMemberJobStatus(c, slot);
    } else {
        const uint16_t mg = RU16(item, 0x1c);
        if (!mg) return false;
        if (!UseMagic(c, mg, false)) return false;
    }
    if (RU16(item, 0x20) & 0x10) btl::AddItem(g, bag_id, -1);
    return true;
}

// The targets are slot +0x30 (or all 8 with +0x2b4 == 1), the caster slot +0x38. The record's +0x22 1 HP / 2 MP,
// +0x24 2 restore, +0x26 2 the percentage of the target's own HP, +0x28 the formula (3 max HP, 4 HP, 5 lost HP %
// +0x2a; 6 +0x2a * +0x2c; 7 Rand(+0x2a) + +0x2c; else the caster's level / INT / MND power), +0x34 1 HP full / 2
// MP full / 3 both, +0x3e 1 toggle / 2 cure the +0x40 status bits (+0x40 bit 7 revives with 1/16 max HP + Rand),
// +0x42 bit 5 no random spread, +0x19 the MP cost.
// PARITY: VERIFIED MenuClass::UseMagic @ 0x4041e0..0x404b38 (jump table 0x319e8e); emu_menu
bool UseMagic(Ctx &c, int32_t magic, bool consume) {
    Image &m = c.menu.m;
    ability::GameState &g = c.g;
    Host &h = c.h;
    const uint8_t *mg = GetMgcData(c, magic);
    const int32_t all = I32(m, 0x2b4), tgt = I32(m, 0x30);
    const int32_t end = all == 1 ? 8 : Add(tgt, 1);  // w21
    int32_t start = all == 1 ? 0 : tgt;               // w22
    int32_t caster = -1;                              // x23 (NULL)
    bool res = false;                                 // [x29 - 0xc]
    int32_t w24 = 0, w25 = 0, w28 = 0, f = 0, spread = 0;
    if (MemberID(g, I32(m, 0x38)) != -1) {
        caster = MemberID(g, I32(m, 0x38));
        h.Call(kSetMemberEquipStatus, {caster});
    }
    if (!(static_cast<uint32_t>(RU16(mg, 0x22) - 1) <= 1u && RU16(mg, 0x24) == 2)) {
        w25 = 0;
        goto L_42e0;
    }
    f = RS16(mg, 0x28);
    if (f != 6) goto L_44f4;
    res = false;
    w24 = Mul(RS16(mg, 0x2c), RS16(mg, 0x2a));
    if (start < end) goto L_48d4;
L_42d8:
    w25 = 0;
L_42dc:
    w25 &= 1;
L_42e0: {
    const uint8_t kind = mg[0x3e];
    if (kind == 1) goto L_4414;
    res = w25 != 0;
    w28 = 0;
    if (kind == 2 && start < end) {
        for (int32_t i = start; i != end; i = Add(i, 1)) {
            if (MemberID(g, i) == -1) continue;
            const int32_t d = MemberData(g, i);
            uint32_t cond = static_cast<uint32_t>(MI32(g, d, 0x120));
            if (cond & 0x80) {
                if (!(RU16(mg, 0x40) & 0x80)) continue;
                const int32_t q = MI32(g, d, 0x1f0) / 16;
                const int32_t r = h.Call(kRand, {Max(0, q)});
                AddHitPoint(g, i, Max(Add(r, q), 1));
                cond = static_cast<uint32_t>(MI32(g, d, 0x120));
            } else if (cond & 0x40) {
                if (!(RU16(mg, 0x40) & 0x40)) continue;
            }
            const uint16_t bits = RU16(mg, 0x40);
            const uint32_t nc = cond & static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(~bits)));
            SetMI32(g, d, 0x120, static_cast<int32_t>(nc));
            if (nc == cond) continue;
            SE(c, (bits & 0x80) ? 0x3c : 2);
            w28 = 1;
            res = true;
        }
    }
}
    // L_4408
    if (start < end) goto L_46ac;
    goto L_4528;
L_4414:
    w24 = 0;
    if (start < end) {
        for (int32_t i = start; i != end; i = Add(i, 1)) {
            if (MemberID(g, i) == -1) continue;
            if (MI32(g, MemberData(g, i), 0x120) & 0xc0) continue;
            const int32_t d = MemberData(g, i);
            const int32_t w8 = RS16(mg, 0x40);
            const uint32_t old = static_cast<uint32_t>(MI32(g, d, 0x120));
            const uint32_t flip = static_cast<uint32_t>(w8) & 0x30u, set = static_cast<uint32_t>(w8) & ~0x30u;
            const uint32_t nc = (old ^ flip) | set;
            SetMI32(g, d, 0x120, static_cast<int32_t>(nc));
            if (nc == old) continue;
            if (static_cast<uint32_t>(w8) & 0x2000u) h.Call(kReserveSE2, {0x37});
            if (flip) h.Call(kReserveSE2, {0x2d});
            w24 = 1;
            w25 = 1;
        }
    }
    // L_4518
    res = w25 != 0;
    w28 = w24 & 1;
    if (start < end) goto L_46ac;
L_4528:
    if (w28 & 1) RefreshModels(c);
    // L_4604
    if (consume && res) AddMagicPoint(g, I32(m, 0x38), -static_cast<int32_t>(mg[0x19]));
    return res;
L_46ac:
    for (; start != end; start = Add(start, 1)) {
        if (MemberID(g, start) == -1) continue;
        if (MI32(g, MemberData(g, start), 0x120) & 0xc0) continue;
        const int32_t d = MemberData(g, start);
        const int16_t full = RS16(mg, 0x34);
        bool hp = false, mp = false;
        if (full == 3) {
            if (MI32(g, d, 0x118) == MI32(g, d, 0x1f0) && MI32(g, d, 0x11c) == MI32(g, d, 0x1f4)) continue;
            hp = mp = true;
        } else if (full == 2) {
            if (MI32(g, d, 0x11c) == MI32(g, d, 0x1f4)) continue;
            mp = true;
        } else if (full == 1) {
            if (MI32(g, d, 0x118) == MI32(g, d, 0x1f0)) continue;
            AddHitPoint(g, start, 9999);
            SE(c, (RU16(mg, 0x40) & 0x80) ? 0x3c : 2);
            res = true;
            continue;
        } else {
            continue;
        }
        if (hp) AddHitPoint(g, start, 9999);
        if (mp) AddMagicPoint(g, start, 999);
        SE(c, 2);
        res = true;
    }
    goto L_4528;
L_44f4: {
    // (the caster's record: a NULL caster here reads address 0 in the original; not reached by the game's data)
    const int32_t w19 = static_cast<int8_t>(Mem(g, caster)[0x114]) + 1;
    int32_t w8;
    if (f == 2) w8 = static_cast<int32_t>(static_cast<uint32_t>(btl::CalcParamLimitAdjust(MI32(g, caster, 0x208))) << 1);
    else if (f == 1) w8 = static_cast<int32_t>(static_cast<uint32_t>(btl::CalcParamLimitAdjust(MI32(g, caster, 0x204))) << 1);
    else w8 = 2;
    w8 = Add(w19, w8);
    int32_t mult = RS16(mg, 0x2c);
    const int32_t pow = RS16(mg, 0x2a);
    mult = mult > 1 ? mult : 1;
    const int32_t q = Add(Div(static_cast<int32_t>(static_cast<uint32_t>(w8) << 8), 9), 0x100);
    w24 = Mul(Mul(mult, pow), q) >> 8;
    res = (mg[0x42] & 0x20) == 0;
    if (I32(m, 0x2b4) != 1) {
        if (start < end) goto L_48d4;
        goto L_42d8;
    }
    if (start < end) {
        int32_t n = 0;
        for (int32_t i = start; i != end; i = Add(i, 1)) {
            if (MemberID(g, i) == -1) continue;
            if (MI32(g, MemberData(g, i), 0x120) & 0xc0) continue;
            const int32_t hp = MI32(g, MemberData(g, i), 0x118);
            if (hp != MI32(g, MemberData(g, i), 0x1f0)) ++n;
        }
        if (n >= 2) w24 = CalcTargetDivDamage(0, w24, n);
    }
    if (start >= end) goto L_42d8;
}
L_48d4:
    spread = Div(Mul(w24, 3), g_menu_canary ? 99 : 100);
    w25 = 0;
    for (int32_t i = start; i != end; i = Add(i, 1)) {
        if (MemberID(g, i) == -1) continue;
        if (MI32(g, MemberData(g, i), 0x120) & 0xc0) continue;
        const int32_t formula = RS16(mg, 0x28);
        const int32_t pct = RS16(mg, 0x2a), add = RS16(mg, 0x2c);
        const int32_t who = RU16(mg, 0x26) == 2 ? MemberData(g, i) : caster;
        int32_t amt = w24, base = 0;
        switch (formula) {
            case 3: base = MI32(g, who, 0x1f0); amt = Div(Mul(base, pct), 100); break;
            case 4: base = MI32(g, who, 0x118); amt = Div(Mul(base, pct), 100); break;
            case 5:
                base = Sub(MI32(g, who, 0x1f0), MI32(g, who, 0x118));
                amt = Div(Mul(base, pct), 100);
                break;
            case 7: amt = Add(h.Call(kRand, {Max(pct, 0)}), add); break;
            default: break;  // 6 and the rest: the power w24
        }
        if (res) amt = Add(h.Call(kRand, {Max(2, spread)}), amt);
        const uint16_t stat = RU16(mg, 0x22);
        if (stat == 2) {
            if (MI32(g, MemberData(g, i), 0x11c) == MI32(g, MemberData(g, i), 0x1f4)) continue;
            AddMagicPoint(g, i, amt);
        } else if (stat == 1) {
            if (MI32(g, MemberData(g, i), 0x118) == MI32(g, MemberData(g, i), 0x1f0)) continue;
            AddHitPoint(g, i, amt);
        } else {
            continue;
        }
        SE(c, 2);
        w25 = 1;
    }
    goto L_42dc;
}

// PARITY: VERIFIED MenuClass::ItemFunc @ 0x3fe0c0..0x3ff258 (jump table 0x319df6); emu_menu
bool ItemFunc(Ctx &c) {
    Image &m = c.menu.m;
    ability::GameState &g = c.g;
    Host &h = c.h;
    Menu &mn = c.menu;
    int32_t w8 = 0, w20 = 0, w21 = 0, w25 = 0, w1 = 0, w2 = 0, r = 0;
    int64_t x24 = 0;
    const uint8_t *it = nullptr;
    Soft(c, 0, 1);
    switch (I32(m, 0x40)) {
        case 0: case 1: goto A_124;
        case 2: goto A_1c4;
        case 3: goto A_348;
        case 4: goto A_3b8;
        case 5: goto A_23c;
        case 6: goto A_2ec;
        case 10: goto A_334;
        case 12: goto A_418;
        case 13: goto A_4a8;
        default: return false;  // 7, 8, 9, 11 and above 13
    }
A_124:
    Soft(c, 0, 1);
    w8 = I32(m, 0x40);
    if (w8 == 0) goto A_4e0;
    w20 = 0;
    if (w8 != 1) goto A_784;
A_14c:
    w8 = I32(m, 0xbb8);
    SetI32(m, 0x28, w8 > 0x4e1f ? Sub(w8, 0x4e20) : I32(m, 0x2c));
    if (U8(m, 0xbcc)) return false;
    SE(c, 1);
    if (I32(m, 0x28) == I32(m, 0x2c)) goto A_978;
    {
        const int64_t a = I32(m, 0x28), b = I32(m, 0x2c);
        const int32_t vb = Bag(g, b), va = Bag(g, a);
        Bag(g, a) = vb;
        Bag(g, I32(m, 0x2c)) = va;
    }
A_768:
    h.Call(kCalcItemListSelectCount, {});
A_978:
    SetI32(m, 0x40, 0);
A_97c:
    Reset(c);
    return false;
A_1c4:
    Soft(c, 0, 1);
    if (!KT(c, 0x100020)) goto A_578;
    SE(c, 1);
    if ((I32(m, 0x2bc) | 2) != 2) goto A_cf4;
    SetI32(m, 0x40, 0);
    Reset(c);
    SetI64(m, 0x28, 0);
    SetI32(m, 0x30, 0);
    SetI32(m, 0xbe4, 0);
    goto A_aec;
A_578:
    if (KT(c, 0x400000) || I32(m, 0xba8) == 0x186) {
        SE(c, 1);
        SetI32(m, 0x14, 0);
        goto A_aec;
    }
    if (KR(c, 0x40040)) {
        w20 = 4;
    } else {
        if (!KR(c, 0x10010)) goto A_aec;
        w20 = 2;
    }
    SE(c, 1);
    SetI32(m, 0x2bc, Add(w20, I32(m, 0x2bc)) % 3);
A_aec:
    if (I32(m, 0x40) != 12) return false;
    if (I32(m, 0x14) != 3) return false;
    SetI32(m, 0x40, 2);
    goto A_97c;
A_23c: {
    const int32_t wid = static_cast<int32_t>(P(m, 0xc18));
    h.Call(kGetItem, {wid, 0});
    if (P(m, 0xc18)) h.Call(kWidgetUpdate, {static_cast<int32_t>(P(m, 0xc18))});
    Soft(c, 0, 1);
    w25 = I32(m, 0x30);
    w20 = Bag(g, I32(m, 0x28));
    x24 = w20;
    const Widget &wd = mn.widget[static_cast<size_t>(wid) & 3];
    if (wd.w40 != 1) goto A_53c;
    if (wd.w44 == 1) goto A_9ac;
    if (wd.w44 != 0) goto A_53c;
    w21 = wd.w48;
    const int32_t entry = mn.item.b0[static_cast<size_t>(w21) & 7];
    if (MemberID(g, w21) == -1) goto A_53c;
    if (mn.item.e0 == entry) goto A_da8;
    w21 = w25;
    mn.item.e0 = entry;
    SetI32(m, 0x2b4, 0);
    goto A_540;
}
A_53c:
    w21 = w25;
A_540:
    if (KR(c, 0x20004) && !U8(m, 0x2c4)) {
        w1 = Sub(w21, 1);
        w2 = -1;
        goto A_5e0;
    }
    if (KR(c, 0x80100) && !U8(m, 0x2c4)) {
        w1 = Add(w21, 1);
        w2 = 1;
        goto A_5e0;
    }
    if (KT(c, 0x400000) || I32(m, 0xba8) == 0x186) {
        SE(c, 1);
        SetI32(m, 0x40, 0);
        Reset(c);
        SetU8(m, 0x2c4, 0);
        return false;
    }
    if (KT(c, 0x100020)) {
        w8 = U8(m, 0x2c4);
        goto A_f98;
    }
    {
        w8 = U8(m, 0x2c4);
        const int32_t pick = I32(m, 0xba8);
        if (pick == (w8 == 0 ? Add(I32(m, 0x30), 0x4e20) : 0x192)) goto A_f98;
        if ((static_cast<uint32_t>(pick) >> 3) != 0x9c4) return false;
        if (w8 != 0) return false;
        if (MemberID(g, Sub(pick, 0x4e20)) == -1) return false;
        SE(c, 1);
        SetI32(m, 0x30, Sub(I32(m, 0xba8), 0x4e20));
        return false;
    }
A_5e0:
    r = h.Call(kGetNextMemberPos, {w1, w2});
    if (r == I32(m, 0x30)) return false;
    SE(c, 1);
    SetI32(m, 0x30, r);
    return false;
A_f98:
    SetI32(m, 0x2b4, w8);
    it = GetItemData(c, w20);
    if (!ItemEffect(c, ItemOrZero(it), I32(m, 0x30), w20)) SE(c, 3);
    if (Count(g, x24) <= 0) {
        SetI32(m, 0x50, w20);
        SetI32(m, 0x48, 6);
        SetI32(m, 0x40, 10);
        Reset(c);
    }
    h.Call(kCalcItemListSelectCount, {});
    return false;
A_9ac:
    w21 = w25;
    mn.item.e0 = 0;
    if (U8(m, 0x2c4) == 0) goto A_540;
    SetI32(m, 0x2b4, 1);
    goto A_db8;
A_da8:
    SetI32(m, 0x30, w21);
    SetI32(m, 0x2b4, 0);
A_db8:
    it = GetItemData(c, w20);
    if (!ItemEffect(c, ItemOrZero(it), I32(m, 0x30), w20)) SE(c, 3);
    if (Count(g, x24) <= 0) {
        SetI32(m, 0x50, w20);
        SetI32(m, 0x48, 6);
        SetI32(m, 0x40, 10);
        Reset(c);
    }
    RowCount(c);
    goto A_540;
A_2ec:
    w8 = I32(m, 0x868);
    if (w8 == 1) goto A_6cc;
    if (w8 != 0) return false;
    Soft(c, 0, 1);
    w20 = I32(m, 0x30);
    w8 = KR(c, 0x20004) ? -1 : (KR(c, 0x80100) ? 1 : 0);
    w8 = Add(w20, w8);
    {
        const int32_t old = I32(m, 0x30);
        const int32_t w10 = static_cast<uint32_t>(w8) < 6u ? w8 : 0;
        w20 = w8 < 0 ? 5 : w10;
        if (w20 != old) {
            SE(c, 1);
            SetI32(m, 0x30, w20);
        }
    }
    if (KT(c, 0x100020) || I32(m, 0xba8) == 0x170) {
        if (I32(m, 0x884) < 1) {
            SE(c, 3);
            return false;
        }
        SE(c, 1);
        h.Call(kSetMemoryEditDialogConfirm, {});
        h.Call(kSetRemainDialog, {1});
        SetI32(m, 0x868, 1);
        return false;
    }
    w8 = I32(m, 0xbb0);
    if (static_cast<uint32_t>(Sub(w8, 0x4e20)) > 9u) {
        if (KT(c, 0x400000) || I32(m, 0xba8) == 0x186) {
            SE(c, 1);
            goto A_6f8;
        }
        return false;
    }
    {
        const int64_t cur = I32(m, 0x28);
        const int32_t total = I32(m, 0x884);
        const int32_t id = Bag(g, cur);
        const size_t k = (static_cast<uint32_t>(Add(w8, 0xe0)) >> 1) & 0x7f;
        const int32_t dir = (w8 & 1) ? 1 : -1;
        const int32_t have = Count(g, id);
        const uint8_t *rec = ItemOrZero(GetItemData(c, id));
        const size_t vo = 0x870 + 4 * k;
        const int32_t step = Mul(dir, RS16(rec, 0x38));
        int32_t sum = Add(step, I32(m, vo));
        sum = Add(sum, h.Call(kGetMemory, {static_cast<int32_t>(k)}));
        if (sum < h.Call(kGetMemory, {static_cast<int32_t>(k)})) {
            SE(c, 3);
            return false;
        }
        const int32_t want = Add(total, dir);
        rec = ItemOrZero(GetItemData(c, id));
        if (have < want || Sub(sum, 0xff) >= RS16(rec, 0x38)) {
            SE(c, 3);
            return false;
        }
        SetI32(m, vo, Add(I32(m, vo), step));
        SetI32(m, 0x884, Add(I32(m, 0x884), dir));
        h.Call(kResetWidget, {1, 0});
        SE(c, 1);
        return false;
    }
A_6cc:
    h.Call(kSetRemainDialog, {0});
    if (h.Call(kGetDialogResult, {}) != 0x64) {
        SetI32(m, 0x868, 0);
        return false;
    }
    h.Call(kUpdateMemoryParam, {});
A_6f8:
    SetI32(m, 0x40, 0);
    Reset(c);
    if (I32(m, 0x86c) < 1) return false;
    for (int64_t i = 0;;) {
        h.Call(kDisposeImage, {static_cast<int32_t>(i) + 0x13});
        SetI32(m, 0x828 + 4 * static_cast<size_t>(i), -1);
        if (const int64_t a = P(m, 0x788 + 8 * static_cast<size_t>(i))) h.Call(kAnmRelease, {static_cast<int32_t>(a)});
        ++i;
        if (i >= I32(m, 0x86c)) return false;
    }
A_334:
    w8 = Sub(I32(m, 0x48), 1);
    SetI32(m, 0x48, w8);
    if (w8 > 0) return false;
    SetI32(m, 0x40, 0);
    Reset(c);
    SetU8(m, 0x2c4, 0);
    return false;
A_348:
    r = h.Call(kGetDialogResult, {});
    if (r == 0x67 || r == 0x65) goto A_978;
    if (r != 0x64) return false;
    w20 = Bag(g, I32(m, 0x28));
    if (w20 > 0 && !(RU16(ItemOrZero(GetItemData(c, w20)), 0x26) & 8)) {
        btl::AddItem(g, w20, -1);
    } else {
        SE(c, 3);
    }
    RowCount(c);
    goto A_978;
A_3b8:
    Soft(c, 0, 1);
    if (KT(c, 0x400000) || mn.touch10 || KT(c, -1)) {
        SE(c, 1);
        goto A_978;
    }
    return false;
A_418:
    Soft(c, 0, 1);
    if (I32(m, 0xba8) == 0x94) {
        SE(c, 1);
        SetI64(m, 0x28, 0);
        SetI32(m, 0x30, 0);
        SetI32(m, 0xbe4, 0);
        h.Call(kSortItem, {});
        RowCount(c);
        const int32_t old = mn.g21420;
        SetI32(m, 0x2cc, old);
        mn.g21420 = Add(old, 1) % 3;
        return false;
    }
    if (KT(c, 0x7f03fe) || mn.touch10) goto A_978;
    return false;
A_4a8:
    r = h.Call(kGetDialogResult, {});
    if (r == 0x67 || r == 0x65) goto A_978;
    if (r != 0x64) return false;
    if (UseItem(c, 0)) return true;
    goto A_768;
A_4e0:
    it = GetItemData(c, Bag(g, I32(m, 0x28)));
    w20 = 0;
    if (it) {
        const uint8_t k = it[0x10];
        if (k != 0xf && static_cast<uint32_t>(k - 0x18) >= static_cast<uint32_t>(-0x17)) {
            Soft(c, 0xc, 1);
            w20 = 1;
        }
    }
    if (I32(m, 0x40) == 1) goto A_14c;
A_784:
    if (KT(c, 0x100020) || I32(m, 0xba8) == Add(I32(m, 0x28), 0x4e20)) {
        SE(c, 1);
        if (I32(m, 0x40) != 0) goto A_c80;
        w8 = I32(m, 0x2bc);
        if (w8 == 2) {
            if (h.Call(kIsItemDelete, {I32(m, 0x28), 1}) & 1) {
                w8 = 3;
                goto A_b64;
            }
            goto A_c6c;
        }
        if (w8 != 0) goto A_c80;
        if (!(h.Call(kIsItemSelect, {I32(m, 0x28)}) & 1)) {
            SE(c, 3);
            goto A_c80;
        }
        w20 = Bag(g, I32(m, 0x28));
        it = GetItemData(c, w20);
        if (it && it[0x10] != 0xf && static_cast<uint32_t>(it[0x10] - 0x18) >= static_cast<uint32_t>(-0x17)) {
            SetI32(m, 0x40, 4);
            goto A_97c;
        }
        goto A_ec4;
    }
    if ((w20 & h.Call(kKeyTrigger, {0x200000})) == 1) {
        SE(c, 1);
        w8 = 4;
        goto A_b64;
    }
    if (KT(c, 0x400000) || I32(m, 0xba8) == 0x186) {
        SE(c, 1);
        w8 = I32(m, 0x40);
        if (w8 == 1) goto A_c6c;
        if (w8 == 0) SetI32(m, 0x14, 0);
        goto A_c80;
    }
    if (KR(c, 0x10010)) {
        w20 = -1;
    } else if (KR(c, 0x40040)) {
        w20 = 1;
    } else if (KR(c, 0x20004)) {
        w20 = -2;
    } else if (KR(c, 0x80100)) {
        w20 = 2;
    } else {
        w8 = I32(m, 0xba8);
        if (w8 <= 0x4e1f) {
            if (I32(m, 0xbb4) < 0x1e || I32(m, 0x40) != 0 || I32(m, 0xba4) < 0x4e20) goto A_c80;
            SE(c, 1);
            w8 = Sub(I32(m, 0xba4), 0x4e20);
            SetI32(m, 0x40, 1);
            SetI32(m, 0x28, w8);
            SetI32(m, 0x2c, w8);
            goto A_c70;
        }
        w20 = Sub(Sub(w8, I32(m, 0x28)), 0x4e20);
        if (w20 == 0) goto A_c80;
    }
    // A_188
    w8 = Add(I32(m, 0x28), w20);
    if (w8 < 0) return false;
    if (w8 >= I32(m, 0x2c8)) return false;
    SE(c, 1);
    {
        const int32_t h10 = I32(m, 0xbf4), top = I32(m, 0xbe4);
        const int32_t cur = Add(I32(m, 0x28), w20);
        const int32_t row = cur / 2;
        SetI32(m, 0x28, cur);
        w8 = Mul(h10, row);
        if (top > w8) {
            SetI32(m, 0xbe4, w8);
            return false;
        }
        w8 = Sub(Add(Mul(h10, row), h10), I32(m, 0xbf8));
        if (top >= w8) return false;
        SetI32(m, 0xbe4, w8);
        return false;
    }
A_b64:
    SetI32(m, 0x40, w8);
    goto A_c70;
A_c6c:
    SetI32(m, 0x40, 0);
A_c70:
    Reset(c);
A_c80:
    w8 = I32(m, 0xba8);
    if (w8 == 0x93) {
        SE(c, 1);
        SetI32(m, 0x2bc, 0);
        return false;
    }
    if (w8 == 0x94) {
        SE(c, 1);
        goto A_cf4;
    }
    if (w8 == 0x95) {
        SE(c, 1);
        SetI32(m, 0x2bc, 2);
    }
    return false;
A_cf4: {
    SetI64(m, 0x28, 0);
    SetI32(m, 0x30, 0);
    SetI32(m, 0xbe4, 0);
    h.Call(kSortItem, {});
    h.Call(kCalcItemListSelectCount, {});
    const int32_t old = mn.g21420;
    SetI32(m, 0x2cc, old);
    mn.g21420 = Add(old, 1) % 3;
    SetI32(m, 0x40, 12);
    goto A_97c;
}
A_ec4: {
    const uint8_t *rec = ItemOrZero(it);
    if (const uint16_t ev = RU16(rec, 0x1a)) h.Call(kCallItemEvent, {ev - 1});
    const uint16_t fl = RU16(rec, 0x20);
    if (fl & 0x20) {
        if (fl & 0x10) btl::AddItem(g, w20, -1);
        return true;
    }
    const uint8_t k = rec[0x18];
    if (k > 8) {
        if (k != 0x11) goto A_c80;
        SetI32(m, 0x30, 0);
        h.Call(kCreateMemoryList, {});
        w8 = 6;
        goto A_b64;
    }
    SetU8(m, 0x2c4, k == 4 ? 1 : 0);
    SetI32(m, 0x30, h.Call(kGetNextMemberPos, {0, 1}));
    h.Call(kReadMenuImageAll, {g.party * 8, 8, I32(m, 0x5f0) == 1 ? 1 : 0});
    w8 = 5;
    goto A_b64;
}
}

}  // namespace ffd::game::menucls
