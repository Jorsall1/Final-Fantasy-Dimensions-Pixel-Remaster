// menu_setup.cpp -- MenuClass's page setup and the member strip (Milestone 86): InitMenuMode (every page's entry),
// GameClass::CreateMemberMenuCommand (the member's spell / skill pages), SetEquipStrong / SetEquipStrongForAbility
// (the Equip page's optimum button) and the touch member strip (MoveSlide, CalcPlayerIconTapIndex,
// ChangeCurrentMember). See menu_class.h; verified by tools/parity/emu_menu.py (ops 56..62, tools/parity/menu_m86.py).
//
// PARITY-FILE: VERIFIED emu_menu (tools/parity/emu_menu.py ops 56..62: unicorn op-sequence cases)
//
// This software may be modified and distributed under the terms of the MIT license.
#include <cmath>
#include <cstring>

#include "game/battle_core.h"
#include "game/field_party.h"
#include "game/menu_class.h"

namespace ffd::game::menucls {

bool g_setup_canary = false;

namespace {

using ability::GameState;

int32_t Add(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) + static_cast<uint32_t>(b)); }
int32_t Sub(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) - static_cast<uint32_t>(b)); }
int32_t Mul(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) * static_cast<uint32_t>(b)); }
int32_t Max(int32_t a, int32_t b) { return a > b ? a : b; }  // MATH_MAX
int32_t Min(int32_t a, int32_t b) { return a < b ? a : b; }  // MATH_MIN
int32_t Abs(int32_t a) { return a < 0 ? Sub(0, a) : a; }    // MATH_ABS (cneg: INT_MIN stays)

party::Table Party(GameState &g) { return party::Table{&g.party, g.party_slots.data(), nullptr}; }
int32_t MemberID(GameState &g, int32_t slot) { return party::GetPartyMemberID(Party(g), slot); }      // @ 0x3e20e8
int32_t MemberData(GameState &g, int32_t slot) { return party::GetPartyMemberData(Party(g), slot); }  // @ 0x3e3710

// MEMBER_STATUS bytes of roster record `id`.
// PARITY: GLUE-ADAPTER the roster image's extent (the callers' ids stay 0..23)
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
void W32(uint8_t *p, size_t o, int32_t v) { std::memcpy(p + o, &v, 4); }
uint16_t RU16(const uint8_t *p, size_t o) { return static_cast<uint16_t>(p[o] | p[o + 1] << 8); }
int16_t RS16(const uint8_t *p, size_t o) { return static_cast<int16_t>(RU16(p, o)); }
void W16(uint8_t *p, size_t o, uint16_t v) {
    p[o] = static_cast<uint8_t>(v);
    p[o + 1] = static_cast<uint8_t>(v >> 8);
}
int64_t P64(const Image &m, size_t o) {
    uint64_t v = 0;
    for (int i = 7; i >= 0; --i) v = v << 8 | m[o + static_cast<size_t>(i)];
    return static_cast<int64_t>(v);
}
void SetI64(Image &m, size_t o, int64_t v) {
    for (int i = 0; i < 8; ++i) m[o + static_cast<size_t>(i)] = static_cast<uint8_t>(static_cast<uint64_t>(v) >> (8 * i));
}

// A record of a GameClass table image (ability::Tables).
// PARITY: GLUE-ADAPTER the table image's extent (records past it read as zeros; the game's ids stay inside)
const uint8_t *Rec(const std::vector<uint8_t> &t, size_t stride, int64_t i) {
    static const std::array<uint8_t, 0x60> kZero{};
    if (i < 0 || static_cast<size_t>(i + 1) * stride > t.size()) return kZero.data();
    return t.data() + static_cast<size_t>(i) * stride;
}

// GameClass+0x17650.. (the list).
// PARITY: GLUE-ADAPTER the list image's extent (offsets outside it read 0 / are dropped)
int32_t L(const GameState &g, int64_t off) {
    if (off < 0 || off + 4 > static_cast<int64_t>(g.list.size())) return 0;
    return R32(g.list.data(), static_cast<size_t>(off));
}
constexpr int64_t kLCount = 4, kLIds = 0x1c;

// [GameClass+0x34440][i] / [GameClass+0x34438][i].
// PARITY: GLUE-ADAPTER the lists' extent (the command table is smaller)
int32_t &CmdId(Menu &mn, int64_t i) {
    static int32_t dummy;
    dummy = 0;
    return i >= 0 && i < static_cast<int64_t>(mn.cmd_list.size()) ? mn.cmd_list[static_cast<size_t>(i)] : dummy;
}
uint8_t &CmdFlag(Menu &mn, int64_t i) {
    static uint8_t dummy;
    dummy = 0;
    return i >= 0 && i < static_cast<int64_t>(mn.cmd_flags.size()) ? mn.cmd_flags[static_cast<size_t>(i)] : dummy;
}

void SE(Ctx &c, int32_t n) { c.h.Call(kReserveSE, {n}); }
void Reset(Ctx &c) { c.h.Call(kResetWidget, {1, 1}); }
// GameClass::StartDialog(0, NULL, system message n, 0x65, b, true).
void Dialog(Ctx &c, int32_t n, int32_t b) { c.h.Call(kStartDialog, {n, 0, 0x65, b, 1}); }
// GameClass::SetMemberEquipStatus(int) @ 0x3e6764 (the member's 5 equip words logged).
void EquipStatusId(Ctx &c, int32_t id) {
    const uint8_t *p = Mem(c.g, id);
    c.h.Call(kSetMemberEquipStatusId, {id, RS16(p, 0x4e), RS16(p, 0x50), RS16(p, 0x52), RS16(p, 0x54), RS16(p, 0x56)});
}
// The preview copy (SetAfterEquipStatus's body, inlined at 0x3f7444..0x3f7490 / 0x3f77ac..0x3f7818): +0x33c + 4 k =
// the member's +0x1f0 + 4 k (k < 13), +0x358 = CalcViewAtc; then +0x308.. = +0x33c.. (0x34 bytes).
void PreviewAndShown(Ctx &c, int32_t id) {
    const uint8_t *p = Mem(c.g, id);
    for (size_t k = 0; k < 0x34; k += 4) {
        if (k == 0x1c) SetI32(c.menu.m, 0x358, c.h.Call(kCalcViewAtc, {id}));
        else SetI32(c.menu.m, 0x33c + k, R32(p, 0x1f0 + k));
    }
    std::memmove(c.menu.m.data() + 0x308, c.menu.m.data() + 0x33c, 0x34);
}
// The member model reload of slot i: ReadPlayerJobModel(member, anm, i + 0xb, +0x808 + 4 i, 1, flag, member +0x120 &
// 0x80, true), SetAnimeID(anm, 0), +0x808 + 4 i = the model, +0x54 + 4 i = i.
void ReloadModel(Ctx &c, int32_t i, int32_t flag) {
    Image &m = c.menu.m;
    const int32_t id = MemberID(c.g, i);
    const int32_t anm = static_cast<int32_t>(P64(m, 0x748 + 8 * static_cast<size_t>(i)));
    const int32_t cond = R32(Mem(c.g, id), 0x120);
    const int32_t r = c.h.Call(kReadPlayerJobModel, {id, anm, i + 0xb, I32(m, 0x808 + 4 * static_cast<size_t>(i)), 1,
                                                     flag, cond & 0x80, 1});
    c.h.Call(kSetAnimeID, {anm, 0});
    SetI32(m, 0x808 + 4 * static_cast<size_t>(i), r);
    SetI32(m, 0x54 + 4 * static_cast<size_t>(i), i);
}

// MenuClass::Equip(item, part, member) @ 0x404c94: IsEquip's argument log, then the verified MenuEquip (the bag-full
// flag is MenuClass+0x2b4).
bool Equip(Ctx &c, int32_t item, int32_t part, int32_t member) {
    if (static_cast<uint32_t>(Sub(item, 0x280)) <= static_cast<uint32_t>(-0x280)) {
        c.h.Sprintf("IsEquip  item err  item =%d", {item});
    } else if (static_cast<uint32_t>(part) >= 5u) {
        c.h.Sprintf("IsEquip  parts err  parts =%d", {part});
    } else if (static_cast<uint32_t>(member) >= 0x18u) {
        c.h.Sprintf("IsEquip  chara err  chara =%d", {member});
    }
    c.g.menu_bag_full = I32(c.menu.m, 0x2b4);
    const bool ok = btl::MenuEquip(c.g, item, part, member);
    SetI32(c.menu.m, 0x2b4, c.g.menu_bag_full);
    return ok;
}

// fcvtzs w, s (saturating, NaN -> 0).
int32_t Cvt(float f) {
    if (std::isnan(f)) return 0;
    if (f >= 2147483648.f) return 0x7fffffff;
    if (f < -2147483648.f) return static_cast<int32_t>(0x80000000u);
    return static_cast<int32_t>(f);
}
float F(const Image &m, size_t o) {
    float f;
    std::memcpy(&f, m.data() + o, 4);
    return f;
}
void SetF(Image &m, size_t o, float f) { std::memcpy(m.data() + o, &f, 4); }
int32_t Bits(float f) {
    int32_t v;
    std::memcpy(&v, &f, 4);
    return v;
}

}  // namespace

// PARITY: VERIFIED the member model reload inlined in InitMenuMode @ 0x3f7064.. / MenuSelectFunc @ 0x3fc904..; emu_menu
void ReloadMemberModel(Ctx &c, int32_t i, int32_t flag) { ReloadModel(c, i, flag); }

// PARITY: VERIFIED GameClass::CreateMemberMenuCommand @ 0x3e51ac..0x3e5950 (IsMagicLearn / QuickSort real); emu_menu
void CreateMemberMenuCommand(Ctx &c, int32_t member) {
    GameState &g = c.g;
    Menu &mn = c.menu;
    const ability::Tables &t = *g.t;
    const uint8_t *m = Mem(g, member);
    const auto pas = [&t](int64_t i) { return Rec(t.passive, 0x30, i); };   // [GameClass+0x34410] + i * 0x30
    const auto cmd = [&t](int64_t i) { return Rec(t.command, 0x30, i); };   // [GameClass+0x343e8] + i * 0x30
    for (int64_t i = 0; i < t.command_count; ++i) {  // (0x3e520c: the count re-read each step)
        CmdId(mn, i) = 0;
        CmdFlag(mn, i) = 0;
    }
    uint32_t a = 0, b = 0;  // w27 (the commands a page may show), w28 (the commands marked)
    // 0x3e5224: the job's commands (+0x2f4 count, +0x2f6 s16 passive ids).
    for (int32_t i = 0; i < RS16(m, 0x2f4); ++i) {
        const uint8_t *p = pas(RS16(m, 0x2f6 + 2 * static_cast<size_t>(i)));
        if (p[0x16] != 0 && RU16(p, 0x18) != 0) {
            const uint32_t v = static_cast<uint32_t>(R32(cmd(p[0x16]), 0x20));
            a |= v;
            b |= v;
        }
    }
    // 0x3e5324: the set abilities (+0x302 count, +0x304 s16 ids >= 1).
    for (int32_t i = 0; i < RS16(m, 0x302); ++i) {
        const int16_t id = RS16(m, 0x304 + 2 * static_cast<size_t>(i));
        if (id < 1) continue;
        const uint8_t *p = pas(static_cast<uint16_t>(id));
        if (p[0x16] != 0 && RU16(p, 0x18) != 0) {
            const uint32_t v = static_cast<uint32_t>(R32(cmd(p[0x16]), 0x20));
            a |= v;
            b |= v;
        }
    }
    // 0x3e54d4: the learned abilities (the bag's party-wide bits GameClass+0x214f4 + bag * 16, the learner's +0x9c).
    const int32_t learner = static_cast<int8_t>(m[0x30]);
    const uint8_t *lm = Mem(g, learner);
    for (int64_t j = 0; j < t.passive_count; ++j) {
        if (j > 0x7f) continue;
        const uint8_t bit = static_cast<uint8_t>(1u << (j & 7));
        const size_t byte = static_cast<size_t>(j >> 3);
        const int32_t bag = g.bag;
        const uint8_t party_bits = bag >= 0 && bag < 3 ? g.party_ability[static_cast<size_t>(bag)][byte] : 0;
        if (!(party_bits & bit) && !(lm[0x9c + byte] & bit)) continue;
        const uint8_t *p = pas(j);
        if (p[0x24] & 0xc) continue;
        if (p[0x16] == 0) continue;
        a |= static_cast<uint32_t>(R32(cmd(p[0x16]), 0x20));
    }
    // 0x3e5764: the learned spells' schools.
    uint32_t spells = 0;
    for (int32_t k = 0; k < t.magic_count; ++k) {
        if (ability::IsMagicLearn(g, g.roster[static_cast<size_t>(learner >= 0 && learner < 24 ? learner : 0)], k))
            spells |= 1u << (Rec(t.magic, 0x58, k)[0x10] & 31u);
    }
    // 0x3e5868: the commands, keyed by +0x2b.
    static int64_t key[256];
    int32_t n = 0;
    for (int64_t i = 0; i < t.command_count; ++i) {
        const uint8_t *r = cmd(i);
        const uint8_t f = r[0x2c];
        if (!(f & 1)) continue;
        if (r[0x2a] != 0 && !(m[0x32] & r[0x2a])) continue;
        const uint32_t w = static_cast<uint32_t>(R32(r, 0x20));
        const bool ok = ((f & 2) && (w & a)) || ((f & 4) && (w & spells));
        if (!ok) continue;
        if (w & b) CmdFlag(mn, i) = 1;
        CmdId(mn, n) = static_cast<int32_t>(i);
        if (n >= 0 && n < 256) key[n] = r[0x2b];
        ++n;
    }
    btl::QuickSort(key, mn.cmd_list.data(), 0, n - 1, static_cast<int>(mn.cmd_list.size()));
    mn.cmd_count = n;
}

// PARITY: VERIFIED MenuClass::InitMenuMode @ 0x3f6fa8..0x3f79f8 (jump table 0x319d54); emu_menu
bool InitMenuMode(Ctx &c, int32_t page, bool a, bool b) {
    Image &m = c.menu.m;
    GameState &g = c.g;
    c.h.Call(kSetMemoryListType, {6});
    SetI64(m, 0xc04, 0);
    SetI64(m, 0xbe4, 0);
    int32_t sub = 0;  // w8: the new sub mode +0x40
    switch (static_cast<uint32_t>(page)) {
        case 0:
        case 7: {  // 0x3f7028: the top / formation: every member's model
            if (a) {
                SetI32(m, 0x5f0, 0);
                SetI32(m, 0x20, 2);
                c.h.Call(kInitMenuItemCtrl, {0});
            }
            const int32_t mode = I32(m, 0x5f0);
            for (int32_t i = 0; i < 8; ++i)
                if (GetPartyMemberIDList(g, i) != -1) ReloadModel(c, i, mode == 1 ? 1 : 0);
            if (page == 7) {
                SetI32(m, 0x24, c.h.Call(kGetNextMemberPos, {0, 1}));
                SetI32(m, 0x28, -1);
            }
            if (I32(m, 0xc) == 13) {
                c.h.Call(kInitMenuItemCtrl, {0});
                SetI32(m, 0x20, 4);
                sub = 1;
            }
            SetI32(m, 0xbd8, 0);
            SetI64(m, 0xbd0, 0);
            break;
        }
        case 1: {  // 0x3f7168: job
            SetI32(m, 0x24, 0);
            SetI32(m, 0x28, 0);
            c.h.Call(kCreateJobList, {MemberData(g, I32(m, 0x38))});
            goto L9ac;
        }
        case 2: {  // 0x3f718c: ability (+0x44 == 2: the job change)
            const int32_t d = MemberData(g, I32(m, 0x38));
            c.menu.g4deb0 &= ~1;
            if (I32(m, 0x44) == 2) {
                c.h.Call(kChangeJob, {d, I32(m, 0x370 + 4 * static_cast<size_t>(static_cast<int64_t>(I32(m, 0x28))))});
                c.menu.g4deb0 |= 1;
                const int32_t slot = I32(m, 0x38);
                if (GetPartyMemberIDList(g, slot) != -1) ReloadModel(c, slot, 1);
                for (int32_t k = 0; k < 14; ++k) {
                    c.h.Call(kDisposeImage, {k + 0x13});
                    SetI32(m, 0x828 + 4 * static_cast<size_t>(k), -1);
                    const int32_t anm = static_cast<int32_t>(P64(m, 0x788 + 8 * static_cast<size_t>(k)));
                    if (anm != 0) c.h.Call(kAnmRelease, {anm});
                }
                c.h.Call(kAnmRelease, {static_cast<int32_t>(P64(m, 0x7f8))});
                Dialog(c, 0x2b, 0);
                SetI32(m, 0x44, 0);
            }
            c.h.Call(kCreateSelectAbilityList, {d});
            const uint8_t *p = Mem(g, d);
            SetI32(m, 0x28, RS16(p, 0x302) >= 1 ? RS16(p, 0x2f4) : 0);
            break;
        }
        case 3: {  // 0x3f72dc: item
            SetI64(m, 0x2c, 0);
            SetI64(m, 0x24, 0);
            MakeList(g, 4, 0, true);
            SetI32(m, 0x2bc, 0);
            m[0x2c4] = 0;
            c.menu.g21420 = 0;
            SetI32(m, 0x2c8, 2);
            SetI32(m, 0x2cc, 0);
            int32_t n = 2;
            for (int32_t k = 0; k < 0x280; ++k)
                if (g.item_order[static_cast<size_t>(k)] != 0) {
                    n = k + 1;
                    SetI32(m, 0x2c8, n);
                }
            if ((static_cast<uint32_t>(n) & 0x80000001u) == 1) SetI32(m, 0x2c8, ++n);
            n = Max(n, 2);
            SetI32(m, 0x2c8, n);
            if (I32(m, 0x28) >= Sub(n, 1)) SetI32(m, 0x28, Sub(n, 1));
            SetI32(m, 0xbe8, n % 2 + n / 2);
            break;
        }
        case 4: {  // 0x3f7354: magic
            const int32_t d = MemberData(g, I32(m, 0x38));
            EquipStatusId(c, MemberID(g, I32(m, 0x38)));
            SetI32(m, 0x28, 0);
            CreateMemberMenuCommand(c, d);
            InitTempList(g);
            if (c.menu.cmd_count >= 1)
                ability::MakeList_Mgc(g, *reinterpret_cast<const ability::MemberImage *>(Mem(g, d)),
                                      CmdId(c.menu, I32(m, 0x28)), false);
            SetI32(m, 0xbe8, c.menu.cmd_count);
            goto L9ac;
        }
        case 5: {  // 0x3f73fc: equip (+0x44 == 3: the optimum after a job change)
            SetI32(m, 0x28, 0);
            EquipStatusId(c, MemberID(g, I32(m, 0x38)));
            SetI32(m, 0x40, 1);
            Reset(c);
            PreviewAndShown(c, MemberID(g, I32(m, 0x38)));
            const int32_t w9 = c.menu.g4deb0;
            const int32_t next = I32(m, 0x44);
            c.menu.g4deb0 = w9 & ~2;
            if (next == 3) {
                c.menu.g4deb0 = w9 | 2;
                SetEquipStrong(c, MemberData(g, I32(m, 0x38)));
                PreviewAndShown(c, MemberID(g, I32(m, 0x38)));
                Dialog(c, 0x2e, 0);
                SetI32(m, 0x44, 0);
            }
            break;
        }
        case 6:  // 0x3f74b4: status
            EquipStatusId(c, MemberID(g, I32(m, 0x38)));
            SetI32(m, 0x3ec, 0);
            goto L9ac;
        case 8:  // 0x3f74e0: config
            SetI32(m, 0x24, 0);
            SetI32(m, 0x28, 0);
            goto L9ac;
        case 9:  // 0x3f74ec: suspend
            SetI32(m, 0x34, 1);
            goto L9ac;
        case 10:  // 0x3f74fc: close (no ResetWidget)
            c.h.Call(kStartSaveScene, {0});
            SetI32(m, 0x14, 0);
            goto L9c0;
        case 12: {  // 0x3f7514: back from the help to page +0x898
            const int32_t back = I32(m, 0x898);
            SetI32(m, 0x14, back);
            SetI32(m, 0x18, 0);
            SetI32(m, 0x10, back);
            InitMenuMode(c, back, false, false);
            const int32_t next = I32(m, 0x44);
            if (next >= 0) {
                SetI32(m, 0x40, next);
                Reset(c);
            }
            SetI32(m, 0x44, -1);
            c.h.Call(kSetRemainDialog, {0});
            if (I32(m, 0x898) == 8) SetI32(m, 0x28, 2);
            goto L9ac;
        }
        case 13: {  // 0x3f7584: the shop
            for (int32_t i = 0; i < 8; ++i)
                if (GetPartyMemberIDList(g, i) != -1) ReloadModel(c, i, 1);
            W16(m.data(), 0x300, 0);
            SetI64(m, 0x2c, 0);
            SetI64(m, 0x24, 0);
            if (MakeList(g, 4, 0, true) >= 1) m[0x300] = 1;
            for (int32_t k = 0; k < g.shop[1]; ++k) {  // (GameClass+0x19ec8 count, the ids +0x19ed8)
                const int32_t id = k + 5 < static_cast<int32_t>(g.shop.size()) ? g.shop[static_cast<size_t>(k + 5)] : 0;
                if (id == 0) continue;
                const uint32_t kind = Rec(g.t->items, 0x60, id)[0x10];
                if (kind != 15 && kind - 1u < 23u) {
                    m[0x301] = 1;
                    break;
                }
            }
            ShopInitInternal(c, false);
            break;
        }
        case 15: {  // 0x3f7648: name input (the member +0x5e0's model on anm 0)
            const int32_t id = I32(m, 0x5e0);
            const int32_t anm = static_cast<int32_t>(P64(m, 0x748));
            const int32_t r = c.h.Call(kReadPlayerJobModel, {id, anm, 0xb, I32(m, 0x808), 1, 0, 0, 1});
            c.h.Call(kSetAnimeID, {anm, 0x10});
            SetI32(m, 0x808, r);
            SetI32(m, 0x54, 0);
            SetI32(m, 0x2c, 8);
            SetI32(m, 0x30, 9);
            goto L9ac;
        }
        case 16: {  // 0x3f76b4: the world map (+0xc28..+0xc5f zero, +0xc60 = {1.0f, 1.0f, 0, 0})
            std::memset(m.data() + 0xc28, 0, 0x38);
            SetF(m, 0xc60, 1.f);
            SetF(m, 0xc64, 1.f);
            SetI64(m, 0xc68, 0);
            c.h.Call(kSetWorldMapParam, {});
            goto L9ac;
        }
        default:  // 11, 14, > 16: 0x3f79a4
            break;
    }
    // 0x3f79a4
    if (page == 10) goto L9c0;
L9ac:
    SetI32(m, 0x40, sub);
    Reset(c);
L9c0:
    c.h.Call(kResetMemoryListType, {});
    if (b) {
        SetI32(m, 4, 0);
        SetI32(m, 8, 0);
    }
    SetI32(m, 0x18, 0);
    return true;
}

// PARITY: VERIFIED MenuClass::SetEquipStrong @ 0x3f96a8..0x3fa000 (MakeSort / Equip / AddItem real); emu_menu
bool SetEquipStrong(Ctx &c, int32_t member) {
    GameState &g = c.g;
    uint8_t *p = Mem(g, member);
    const int32_t self = static_cast<int8_t>(p[0x30]);
    c.h.Sprintf("SetEquipStrong(%d)", {self});
    const int32_t hp = R32(p, 0x118), mp = R32(p, 0x11c);
    // 0x3f96f8: the bag must take every worn piece back.
    for (int k = 0; k < 5; ++k) {
        const int16_t id = RS16(p, 0x4e + 2 * static_cast<size_t>(k));
        if (id != 0 && (id < 0 || id >= ability::kMaxItems ? 0 : g.item_count[static_cast<size_t>(id)]) > 0x62)
            return false;
    }
    // 0x3f97d4: take off what is not locked (+0x58 bit per part).
    for (int k = 0; k < 5; ++k) {
        if (R32(p, 0x58) & (1 << k)) continue;
        const int16_t id = RS16(p, 0x4e + 2 * static_cast<size_t>(k));
        if (id == 0) continue;
        W16(p, 0x4e + 2 * static_cast<size_t>(k), 0);
        btl::AddItem(g, id, 1);
    }
    c.h.Call(kSetMemberEquipStatus, {member});
    const auto sort_equip_first = [&](int32_t part, int32_t mode) {  // MakeSort, then the list's first entry
        MakeSort(c, part, static_cast<int8_t>(p[0x30]), false, mode);
        if (L(g, kLCount) >= 1) Equip(c, L(g, kLIds), part, static_cast<int8_t>(p[0x30]));
    };
    // MenuClass::g_EquipStrongSortValList @ 0x319fa0 = {0, 0, 1, ...}: the hands' sort modes.
    const auto mode_of = [](int32_t part) { return part == 0 ? 0 : 0; };
    const auto hand = [&](int32_t bit, bool first) {  // part (+0x33 == 1) or its other hand
        if (p[0x58] & bit) return;
        const int32_t part = ((p[0x33] == 1) == first) ? 1 : 0;
        if (RU16(p, 0x4e + 2 * static_cast<size_t>(part)) != 0) return;
        sort_equip_first(part, mode_of(part));
    };
    const auto armour = [&](int32_t part) {
        if (p[0x58] & (1 << part)) return;
        if (RU16(p, 0x4e + 2 * static_cast<size_t>(part)) != 0) return;
        sort_equip_first(part, 1);
    };
    if (!(p[0x12c] & 4)) {
        // 0x3f989c
        hand(1, true);
        hand(2, false);
    } else {
        // 0x3f9a70: two weapons allowed: also try the best weapon pair against one weapon.
        hand(1, true);
        hand(2, false);
        const auto attack = [&](int32_t *count) {
            int32_t s = 0;
            *count = 0;
            for (int k = 0; k < 2; ++k) {
                const int16_t id = RS16(p, 0x4e + 2 * static_cast<size_t>(k));
                if (id == 0) continue;
                const uint8_t *it = GetItemData(c, id);
                s = Add(s, RS16(it ? it : Rec(g.t->items, 0x60, -1), 0x38));
                ++*count;
            }
            return s;
        };
        int32_t cnt = 0;
        const int32_t one = attack(&cnt);  // w28
        if (cnt == 1) {
            // 0x3f9b90: take both hands off, refill each from its list's first item without +0x26 bit 0.
            const int16_t old0 = RS16(p, 0x4e);
            if (!(R32(p, 0x58) & 1) && old0 != 0) {
                W16(p, 0x4e, 0);
                btl::AddItem(g, old0, 1);
            }
            const int16_t old1 = RS16(p, 0x50);
            if (!(R32(p, 0x58) & 2) && old1 != 0) {
                W16(p, 0x50, 0);
                btl::AddItem(g, old1, 1);
            }
            const auto pick = [&](int32_t bit, bool first) {
                if (p[0x58] & bit) return;
                const int32_t part = ((p[0x33] == 1) == first) ? 1 : 0;
                if (RU16(p, 0x4e + 2 * static_cast<size_t>(part)) != 0) return;
                MakeSort(c, part, static_cast<int8_t>(p[0x30]), false, mode_of(part));
                for (int64_t j = 0; j < L(g, kLCount); ++j) {
                    const int32_t id = L(g, kLIds + 4 * j);
                    if (id == 0) continue;
                    const uint8_t *it = GetItemData(c, id);
                    if (RU16(it ? it : Rec(g.t->items, 0x60, -1), 0x26) & 1) continue;
                    Equip(c, L(g, kLIds + 4 * j), part, static_cast<int8_t>(p[0x30]));
                    break;
                }
            };
            pick(1, true);
            pick(2, false);
            int32_t cnt2 = 0;
            const int32_t two = attack(&cnt2);  // w23
            bool keep = false;
            if (cnt2 != 1) {
                const int32_t x3 = Mul(two, 3);
                keep = one <= (x3 < 0 ? Add(x3, 3) : x3) >> 2;
            }
            if (!keep) {
                // 0x3f9cb8: back to the single weapon.
                if (!(R32(p, 0x58) & 1)) {
                    const int16_t id = RS16(p, 0x4e);
                    if (id != 0) {
                        W16(p, 0x4e, 0);
                        btl::AddItem(g, id, 1);
                    }
                }
                if (!(R32(p, 0x58) & 2)) {
                    const int16_t id = RS16(p, 0x50);
                    if (id != 0) {
                        W16(p, 0x50, 0);
                        btl::AddItem(g, id, 1);
                    }
                }
                if (!(R32(p, 0x58) & 1) && old0 != 0) Equip(c, old0, 0, static_cast<int8_t>(p[0x30]));
                if (!(R32(p, 0x58) & 2) && old1 != 0) Equip(c, old1, 1, static_cast<int8_t>(p[0x30]));
            }
        }
    }
    // 0x3f9978 / 0x3f9d4c: head, body, accessory.
    armour(2);
    armour(3);
    armour(4);
    c.h.Call(kSetMemberEquipStatus, {member});
    W32(p, 0x118, Min(hp, R32(p, 0x1f0)));
    W32(p, 0x11c, Min(mp, R32(p, 0x1f4)));
    return true;
}

// PARITY: VERIFIED MenuClass::SetEquipStrongForAbility @ 0x40305c..0x403140; emu_menu
bool SetEquipStrongForAbility(Ctx &c, int32_t member) {
    const bool full = EquipTakeOffAll(c, I32(c.menu.m, 0x38));
    if (full) {
        SE(c, 3);
        Dialog(c, 0x32, 2);
    } else {
        SetEquipStrong(c, member);
        Dialog(c, 0x2f, 0);
        c.h.Call(kSetRemainDialog, {1});
    }
    return !full;
}

// PARITY: VERIFIED MenuClass::MoveSlide @ 0x403140..0x403328 (jump table 0x319e87); emu_menu
void MoveSlide(Ctx &c) {
    Image &m = c.menu.m;
    const bool down = c.menu.touch6 != 0;  // GetTouchInfo() +6
    float y = 0.f;
    switch (static_cast<uint32_t>(I32(m, 0xbd0))) {
        case 0:  // 0x403194: a touch starts the slide
            if (!down) return;
            {
                const float x = c.h.CallF(kGetTouchPosition, {0}, &y);
                SetF(m, 0xbdc, x);
                SetF(m, 0xbe0, y);
            }
            SetI32(m, 0xbd0, 1);
            return;
        case 1: {  // 0x403250: horizontal (2) or vertical (6) once it moved 8
            if (!down) {
                SetI32(m, 0xbd0, 0);
                return;
            }
            const float x = c.h.CallF(kGetTouchPosition, {0}, &y);
            const int32_t dx = Abs(Cvt(x - F(m, 0xbdc)));
            const int32_t dy = Abs(Cvt(y - F(m, 0xbe0)));
            if (dx <= 7 && dy < 8) return;
            SetI32(m, 0xbd0, dx >= dy ? 2 : 6);
            return;
        }
        case 2: {  // 0x4031d4: the drag; released past 0x50: slide out
            const float x = c.h.CallF(kGetTouchPosition, {0}, &y);
            SetI32(m, 0xbd4, Cvt(x - F(m, 0xbdc)));
            if (down) return;
            if (Abs(I32(m, 0xbd4)) < 0x51) {
                SetI64(m, 0xbd0, 0);
                return;
            }
            SetI32(m, 0xbd8, I32(m, 0xbd4) >= 1 ? 1 : -1);
            SetI32(m, 0xbd0, 3);
            return;
        }
        case 3: {  // 0x403224: slide out by 0xa0 a tick up to 0x280
            const int32_t dir = I32(m, 0xbd8);
            if (Abs(I32(m, 0xbd4)) < 0x280) {
                SetI32(m, 0xbd4, Add(Mul(dir, 0xa0), I32(m, 0xbd4)));
                return;
            }
            SetI32(m, 0xbd4, Mul(dir, 0x280));
            SetI32(m, 0xbd0, 4);
            return;
        }
        case 4:  // 0x4031c4: wrap to the other side
            SetI32(m, 0xbd4, Sub(0, I32(m, 0xbd4)));
            SetI32(m, 0xbd0, 5);
            return;
        case 5: {  // 0x4032ac: slide in to 0
            const int32_t v = Add(Mul(I32(m, 0xbd8), 0xa0), I32(m, 0xbd4));
            SetI32(m, 0xbd4, g_setup_canary ? Add(v, 1) : v);
            if (I32(m, 0xbd4) == 0) SetI32(m, 0xbd0, 0);
            return;
        }
        case 6:  // 0x4032c8: a vertical drag waits for the release
            if (!down) SetI32(m, 0xbd0, 0);
            return;
        default: return;
    }
}

// PARITY: VERIFIED MenuClass::CalcPlayerIconTapIndex @ 0x403328..0x403454; emu_menu
int32_t CalcPlayerIconTapIndex(Ctx &c) {
    GameState &g = c.g;
    if (c.menu.touch10 == 0) return -1;
    if (c.h.CallF(kCalcMoveLength, {0}) >= 5.f) return -1;
    int32_t n = c.menu.active_party_count;  // g_ActivePartyCount
    if (n <= 7)
        for (int32_t i = n; i < 8; ++i)
            if (MemberID(g, i) != -1) n = i + 1;
    c.h.Call(kStartTouchRectCheck, {});
    int32_t x = Sub(0x280, Mul(n, 0x2c));
    for (int32_t i = 0; i < n; ++i, x = Add(x, 0x2c)) {
        if (MemberID(g, i) == -1) continue;
        c.h.Call(kSetTouchRect, {Bits(static_cast<float>(x)), Bits(0.f), Bits(44.f), Bits(24.f), i});
    }
    return c.h.Call(kGetHitStartTouchRectID, {0});
}

// PARITY: VERIFIED MenuClass::ChangeCurrentMember @ 0x403454..0x4035c4; emu_menu
int32_t ChangeCurrentMember(Ctx &c, int32_t id) {
    if (GetMemberNum(c.g) < 2) return 0;
    if (c.menu.touch10 == 0) return 0;
    if (!(c.h.CallF(kCalcMoveLength, {0}) < 5.f)) return 0;
    float sy = 0.f;
    const float sx = c.h.CallF(kGetStartPosition, {0}, &sy);
    const int32_t x = c.h.Call(kGetLayoutDataParam, {id, 2});
    const int32_t w = c.h.Call(kGetLayoutDataParam, {id, 6});
    const int32_t y = c.h.Call(kGetLayoutDataParam, {id, 3});
    const int32_t h = c.h.Call(kGetLayoutDataParam, {id, 7});
    const int32_t mid = Add(y, (h < 0 ? Add(h, 1) : h) >> 1);
    if (!(sy > static_cast<float>(Sub(mid, 0xc)))) return 0;
    if (!(sy < static_cast<float>(Add(mid, 0xc)))) return 0;
    if (sx > static_cast<float>(Add(x, 2)) && sx < static_cast<float>(Add(x, 0x1a))) return -1;
    const int32_t r = Add(w, Add(x, 2));
    if (!(sx > static_cast<float>(Sub(r, 0x1c)))) return 0;
    if (!(sx < static_cast<float>(Sub(r, 4)))) return 0;
    return 1;
}

}  // namespace ffd::game::menucls
