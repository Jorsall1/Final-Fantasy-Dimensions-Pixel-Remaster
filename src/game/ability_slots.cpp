// ability_slots.cpp -- the Ability page's GameClass helpers and two MenuClass helpers (Milestone 88), verified under
// unicorn by tools/parity/emu_abil.py:
//
//   GameClass::SortMemberSelectAbilityList(MEMBER_STATUS&, int)       @ 0x3e4ec8..0x3e50c4
//   GameClass::MakeList_AbilitySetCheck(MEMBER_STATUS&)               @ 0x3e2294..0x3e245c
//   GameClass::IsAbilitySetCheck(int)                                 @ 0x3e2478..0x3e24a8
//   GameClass::IsSetMemberSlotAbility(MEMBER_STATUS&, int, int)       @ 0x3e5950..0x3e5980
//   GameClass::IsSetMemberSlotAbilityToUpper(MEMBER_STATUS&, int, int) @ 0x3e5980..0x3e5d24
//   GameClass::ReleaseMemberSlotAbility(MEMBER_STATUS&, int)          @ 0x3e5d24..0x3e5d70
//   GameClass::IsEquipChangeAbility(int)                              @ 0x3e5d70..0x3e5da8
//   GameClass::CheckRemoveAbilityEquipChange(MEMBER_STATUS&, int, int) @ 0x3e5da8..0x3e5e34
//   MenuClass::MenuKeySelect(int, bool, int, bool)                    @ 0x403720..0x4037e8
//   GameClass::SetDialogSelectSE(int)                                 @ 0x3f2a80..0x3f2abc
//
// PARITY-FILE: VERIFIED emu_abil (tools/parity/emu_abil.py: the inlined slot release / put-back and the record readers run inside the verified functions)
//
// This software may be modified and distributed under the terms of the MIT license.
#include <algorithm>
#include <array>
#include <functional>

#include "game/battle_core.h"
#include "game/member_ability.h"

namespace ffd::game::ability {

bool g_slots_canary = false;

namespace {

constexpr size_t kPasRec = 0x30, kJobRec = 0x98;
constexpr uint32_t kSetCheck = 0x1856c;  // GameClass+0x1856c: the 20 set-check words (inside GameState::list)

const uint8_t *PasRec(const GameState &g, int64_t i) {
    static const std::array<uint8_t, kPasRec> kZero{};
    const std::vector<uint8_t> &t = g.t->passive;
    if (i < 0 || static_cast<size_t>(i + 1) * kPasRec > t.size()) return kZero.data();
    return t.data() + static_cast<size_t>(i) * kPasRec;
}
const uint8_t *JobRec(const GameState &g, int64_t i) {
    static const std::array<uint8_t, kJobRec> kZero{};
    const std::vector<uint8_t> &t = g.t->jobs;
    if (i < 0 || static_cast<size_t>(i + 1) * kJobRec > t.size()) return kZero.data();
    return t.data() + static_cast<size_t>(i) * kJobRec;
}
int32_t Slot(const MemberImage &m, int64_t i) { return S16(&m[static_cast<size_t>(0x304 + 2 * i)]); }
uint16_t SlotU(const MemberImage &m, int64_t i) { return static_cast<uint16_t>(Slot(m, i)); }
void SetSlot(MemberImage &m, int64_t i, int32_t v) {
    m[static_cast<size_t>(0x304 + 2 * i)] = static_cast<uint8_t>(v);
    m[static_cast<size_t>(0x305 + 2 * i)] = static_cast<uint8_t>(static_cast<uint32_t>(v) >> 8);
}
int32_t SlotCount(const MemberImage &m) { return S16(&m[0x302]); }
uint8_t *ListAt(GameState &g, uint32_t off) { return g.list.data() + (off - GameState::kListBase); }
int32_t SelectCount(const GameState &g) { return S32(g.select_list.data()); }
int32_t SelectId(const GameState &g, int64_t i) { return S32(g.select_list.data() + 4 + 4 * i); }

// The inlined release of the ability covering slot `s` (the head's id, its -1, -2 .. markers).
void ReleaseAt(MemberImage &m, int32_t s) {
    const int32_t v = Slot(m, s);
    // `and w, v, v, lsr #15; add w, s, w, sxth`: a negative v (a marker) is the offset back to the head.
    int32_t i = s + static_cast<int16_t>(static_cast<uint32_t>(v) & (static_cast<uint32_t>(v) >> 15));
    SetSlot(m, i, 0);
    for (++i; i < SlotCount(m) && Slot(m, i) < 0; ++i) SetSlot(m, i, 0);
}

// The head `id` at slot `s` and its markers -1 .. -(n - 1).
void PutAt(MemberImage &m, int32_t s, int32_t id, uint32_t n) {
    SetSlot(m, s, id);
    for (uint32_t k = 1; k < n; ++k) SetSlot(m, s + static_cast<int32_t>(k), -static_cast<int32_t>(k));
}

}  // namespace

// PARITY: VERIFIED GameClass::IsAbilitySetCheck @ 0x3e2478..0x3e24a8 (emu_abil): bit id - 1 of the set-check words.
bool IsAbilitySetCheck(const GameState &g, int32_t id) {
    const int32_t i = id - 1;
    const int32_t w = (i < 0 ? id + 30 : i) >> 5;
    const uint32_t word = static_cast<uint32_t>(S32(g.list.data() + (kSetCheck - GameState::kListBase) + 4 * w));
    return (word >> (static_cast<uint32_t>(i) & 31)) & 1;
}

// PARITY: VERIFIED GameClass::IsSetMemberSlotAbility @ 0x3e5950..0x3e5980 (emu_abil): the ability's slot size from
// slot `s` fits in +0x302.
bool IsSetMemberSlotAbility(const GameState &g, const MemberImage &m, int32_t s, int32_t id) {
    return PasRec(g, id)[0x10] + s <= SlotCount(m);
}

// PARITY: VERIFIED GameClass::ReleaseMemberSlotAbility @ 0x3e5d24..0x3e5d70 (emu_abil)
bool ReleaseMemberSlotAbility(const GameState &, MemberImage &m, int32_t s) {
    ReleaseAt(m, s);
    return true;
}

// PARITY: VERIFIED GameClass::IsEquipChangeAbility @ 0x3e5d70..0x3e5da8 (emu_abil): passive +0x22 & 7.
bool IsEquipChangeAbility(const GameState &g, int32_t id) {
    if (id < 1) return false;
    const uint8_t *r = PasRec(g, static_cast<uint32_t>(id));
    return (r[0x22] | r[0x23] << 8) & 7;
}

// PARITY: VERIFIED GameClass::CheckRemoveAbilityEquipChange @ 0x3e5da8..0x3e5e34 (emu_abil): does an ability the
// span of `id` from slot `s` would replace change the equipment (IsEquipChangeAbility inlined)?
bool CheckRemoveAbilityEquipChange(const GameState &g, const MemberImage &m, int32_t s, int32_t id) {
    if (s < 0 || id < 1) return false;
    const uint32_t n = PasRec(g, static_cast<uint32_t>(id))[0x10];
    if (!(static_cast<int32_t>(n) + s <= SlotCount(m) && n != 0)) return false;
    for (uint32_t k = 0; k < n; ++k) {
        const int32_t v = Slot(m, static_cast<int64_t>(static_cast<uint32_t>(s)) + k);
        if (v < 1) continue;
        const uint8_t *r = PasRec(g, static_cast<uint16_t>(v));
        if ((r[0x22] | r[0x23] << 8) & 7) return true;
    }
    return false;
}

// PARITY: VERIFIED GameClass::MakeList_AbilitySetCheck @ 0x3e2294..0x3e245c (emu_abil): the set-check words (cleared)
// get bit id - 1 for each select-list ability the member already has (a job command +0x2f6 or a set slot +0x304 with
// the same id, or one of its group +0x14 at a higher rank +0x15).
void MakeList_AbilitySetCheck(GameState &g, const MemberImage &m) {
    uint8_t *bits = ListAt(g, kSetCheck);
    std::fill(bits, bits + 0x50, 0);
    const int32_t ncmd = S16(&m[0x2f4]);
    const int32_t nslot = SlotCount(m);
    const auto covers = [&g](int32_t id, const uint8_t *rec, int32_t a) {
        if (a < 1) return false;
        const uint32_t u = static_cast<uint16_t>(a);
        if (static_cast<uint32_t>(id) == u) return true;
        if (rec[0x14] == 0) return false;
        const uint8_t *o = PasRec(g, u);
        return o[0x14] == rec[0x14] && rec[0x15] < o[0x15];
    };
    for (int64_t i = 0; i < SelectCount(g); ++i) {
        const int32_t id = SelectId(g, i);
        if (id < 1) continue;
        const uint8_t *rec = PasRec(g, static_cast<uint32_t>(id));
        bool set = false;
        for (int32_t k = 0; k < ncmd && !set; ++k) set = covers(id, rec, S16(&m[static_cast<size_t>(0x2f6 + 2 * k)]));
        for (int32_t k = 0; k < nslot && !set; ++k) set = covers(id, rec, Slot(m, k));
        if (!set) continue;
        const int32_t b = id - 1;
        uint8_t *w = bits + 4 * static_cast<uint32_t>(b >> 5);
        W32Le(w, static_cast<uint32_t>(S32(w)) | 1u << (static_cast<uint32_t>(b) & 31));
    }
}

// PARITY: VERIFIED GameClass::SortMemberSelectAbilityList @ 0x3e4ec8..0x3e50c4 (emu_abil): a key per select-list
// ability (GameClass+0x185c0: mode >= 2 the slot size << 28 + 1 << 28; mode != 0 the passive's +0x29 order << 16 +
// 0x10000 and bit 24 / 25 for +0x2a bit 0; the id + 1; modes other than 1 / 2: (the first job j / reward k whose
// kind-1 reward +0x54 + k is the ability or one of its group, j * 21 + k + 1) << 16), then GameClass::QuickSort
// (VERIFIED) of the list by key.
void SortMemberSelectAbilityList(GameState &g, const MemberImage &, int32_t mode) {
    const int32_t n = SelectCount(g);
    for (int32_t i = 0; i < n; ++i) {
        const int32_t id = SelectId(g, i);
        const uint8_t *rec = PasRec(g, id);
        uint32_t key = static_cast<uint32_t>(mode) < 2 ? 0u : 0x10000000u + (static_cast<uint32_t>(rec[0x10]) << 28);
        if (mode != 0) {
            key |= (static_cast<uint32_t>(rec[0x29]) << 16) + 0x10000u;
            key |= (rec[0x2a] & 1) == 0 ? 0x2000000u : 0x1000000u;
        }
        key |= static_cast<uint32_t>(id + 1);
        if (static_cast<uint32_t>(mode - 1) >= 2) {
            const uint8_t grp = rec[0x14];
            uint32_t job = 0, at = 0;
            for (uint32_t j = 0; j < 0x14 && !at; ++j) {
                const uint8_t *jr = JobRec(g, j);
                for (uint32_t k = 0x34; k < 0x48; ++k) {
                    if (jr[0x20 + k] != 1) continue;
                    const int32_t a = static_cast<int16_t>(jr[2 * k] | jr[2 * k + 1] << 8);
                    const uint8_t ga = PasRec(g, a)[0x14];
                    if (ga == 0 ? id == a : ga == grp) {
                        job = j;
                        at = k - 0x33;  // (k - 0x34) + 1: never 0, ends the search
                        break;
                    }
                }
            }
            const uint32_t w6 = at ? job * 0x15 + (at - 1) : 0;
            key |= (w6 << 16) + 0x10000u;
        }
        g.select_keys[static_cast<size_t>(i)] = static_cast<int32_t>(key);
    }
    std::array<int32_t, 0x80> ids{};
    for (size_t i = 0; i < ids.size(); ++i) ids[i] = SelectId(g, static_cast<int64_t>(i));
    btl::QuickSort(g.select_keys.data(), ids.data(), 0, n - 1, 0x80);
    for (size_t i = 0; i < ids.size(); ++i) W32Le(g.select_list.data() + 4 + 4 * i, static_cast<uint32_t>(ids[i]));
}

// PARITY: VERIFIED GameClass::IsSetMemberSlotAbilityToUpper @ 0x3e5980..0x3e5d24 (emu_abil): with the ability at slot
// `s` released, the first slot (from MATH_MAX(0, MATH_MIN(+0x302 - 1 - t, s - t)), t = 0, 1, ..) where `id`'s span
// fits and is empty; the released ability is put back (its span released first). Returns the slot or -1.
int32_t IsSetMemberSlotAbilityToUpper(const GameState &g, MemberImage &m, int32_t s, int32_t id) {
    const int32_t old = Slot(m, s);
    if (old != 0) ReleaseAt(m, s);
    const uint32_t n = PasRec(g, id)[0x10];
    int32_t found = -1;
    for (uint32_t t = 0; n != 0 && t < n; ++t) {
        const int32_t p = std::max(0, std::min(SlotCount(m) + static_cast<int32_t>(~t), s - static_cast<int32_t>(t)));
        if (p + static_cast<int32_t>(n) > SlotCount(m)) continue;
        bool empty = true;
        for (uint32_t k = 0; k < n && empty; ++k) empty = SlotU(m, p + static_cast<int64_t>(k)) == 0;
        if (empty) {
            found = p;
            break;
        }
    }
    if (old == 0 || s < 0 || old < 1) return found;
    const uint32_t w = PasRec(g, static_cast<uint32_t>(old))[0x10];
    if (static_cast<int32_t>(w) + s > SlotCount(m)) return found;
    for (uint32_t k = 0; k < w; ++k)
        if (Slot(m, static_cast<int64_t>(k) + s) != 0) ReleaseAt(m, static_cast<int32_t>(k) + s);
    PutAt(m, s, old, g_slots_canary && w > 2 ? w - 1 : w);
    return found;
}

// PARITY: VERIFIED MenuClass::MenuKeySelect @ 0x403720..0x4037e8 (emu_abil): KeyRepeat(0x20004 / 0x10010) moves
// back, else KeyRepeat(0x80100 / 0x40040) forward (vertical / horizontal); `wrap` wraps around n, else clamps.
int32_t MenuKeySelect(const std::function<int32_t(int32_t)> &key_repeat, int32_t cur, int32_t vertical, int32_t n,
                      int32_t wrap) {
    int32_t v;
    if (key_repeat(vertical != 0 ? 0x20004 : 0x10010) & 1)
        v = cur - 1;
    else
        v = (key_repeat(vertical != 0 ? 0x80100 : 0x40040) & 1) + cur;
    if (wrap & 1) return v < 0 ? n - 1 : (v < n ? v : 0);
    return v < 0 ? 0 : (v < n ? v : n - 1);
}

// PARITY: VERIFIED GameClass::SetDialogSelectSE @ 0x3f2a80..0x3f2abc (emu_abil): [GameClass+0x4dee8]'s GetItem(1)
// +0xac = n (both may be NULL).
void SetDialogSelectSE(bool has_widget, const std::function<int32_t *()> &get_item1, int32_t n) {
    if (!has_widget) return;
    if (int32_t *ac = get_item1()) *ac = n;
}

}  // namespace ffd::game::ability
