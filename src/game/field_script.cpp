// field_script.cpp -- see field_script.h.
//
// PARITY-FILE: VERIFIED emu_script (tools/parity/emu_script.py: every shipped line + random / directed lines, unicorn)
//
// This software may be modified and distributed under the terms of the MIT license.

#include "game/field_script.h"

#include <algorithm>
#include <cstring>

#include "game/battle_core.h"  // GameClass::QuickSort
#include "game/game_run.h"     // FieldClass::GetCharaData

namespace ffd::game::fieldscript {

bool g_canary = false;

namespace {

// Result block words (F+0xf428 + 4 * k).
enum : size_t { kEvent = 2, kLine = 3, kMode = 4, kGoto = 5, kIf = 6, kCall = 7, kCallScript = 8, kCallLine = 9,
                kR450 = 10, kWait = 11, kKind = 12, kCounter = 13, kNext = 14, kNextMode = 15, kForce = 16 };

// GetBuffToWord @ 0x382128 / GetBuffToLong: big-endian.
int32_t S16(const uint8_t *p, size_t o) { return static_cast<int16_t>(static_cast<uint16_t>((p[o] << 8) | p[o + 1])); }
int32_t S32(const uint8_t *p, size_t o) {
    return static_cast<int32_t>(static_cast<uint32_t>(p[o]) << 24 | static_cast<uint32_t>(p[o + 1]) << 16 |
                                static_cast<uint32_t>(p[o + 2]) << 8 | p[o + 3]);
}
// The two's complement word arithmetic of the original.
int32_t Add(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) + static_cast<uint32_t>(b)); }
int32_t Sub(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) - static_cast<uint32_t>(b)); }
// MEMBER_STATUS words (little-endian memory).
int32_t W(const uint8_t *m, size_t o) {
    int32_t v;
    std::memcpy(&v, m + o, 4);
    return v;
}
void SetW(uint8_t *m, size_t o, int32_t v) { std::memcpy(m + o, &v, 4); }
uint32_t U16(const uint8_t *m, size_t o) { return static_cast<uint32_t>(m[o] | (m[o + 1] << 8)); }
int32_t I16(const uint8_t *m, size_t o) { return static_cast<int16_t>(U16(m, o)); }

// {wait 1, kind, counter, next 1} at +0x2c and {next mode, force} at +0x3c (0x3d4b90 / 0x3d589c).
void Wait(int32_t *r, int32_t kind, int32_t counter, int32_t mode, int32_t force) {
    r[kWait] = 1;
    r[kKind] = kind;
    r[kCounter] = counter;
    r[kNext] = 1;
    r[kNextMode] = mode;
    r[kForce] = force;
}

// FieldClass::ReadScriptVariableParamsOfShort @ 0x3d5944 on the cleared words F+0xf46c: bit i of line[start] makes
// short i a work variable index.
void Params(Ctx &c, const uint8_t *l, size_t start, int32_t count) {
    c.w.param.fill(0);
    for (int32_t i = 0; i < count; ++i) {
        const int32_t v = S16(l, start + 1 + 2 * static_cast<size_t>(i));
        c.w.param[static_cast<size_t>(i)] = (l[start] >> i) & 1 ? c.h.Var(v) : v;
    }
}

// An id's byte in a bit table: (id + 7 if negative) >> 3, bit id & 7 (ids from the scripts are bytes / shorts).
ptrdiff_t BitByte(int32_t id) { return (id < 0 ? id + 7 : id) >> 3; }
uint8_t BitMask(int32_t id) { return static_cast<uint8_t>(1u << (id & 7)); }

uint8_t *PartyMember(Ctx &c, int32_t slot) {  // GameClass::GetPartyMemberData @ 0x3e3710
    const int32_t id = party::GetPartyMemberData(c.h.Party(), slot);
    return id < 0 ? nullptr : c.h.Member(id);
}

// One bag slot edit shared by AddItem and MargeItem: the count becomes `n`; a new item takes the first empty slot
// of the order list, an item that ran out leaves its slot empty.
void StoreCount(std::array<int32_t, kItems> &count, std::array<int32_t, kItems> &order, int32_t id, int32_t old,
                int32_t n) {
    count[static_cast<size_t>(id)] = n;
    const int32_t find = n == 0 ? id : 0, put = n == 0 ? 0 : id;
    if (n != 0 && old != 0) return;
    for (int32_t &s : order)
        if (s == find) {
            s = put;
            return;
        }
}

}  // namespace

// ---------------------------------------------------------------------------
// The members

// FieldClass::SetMemberHp(MEMBER_STATUS *, int, bool) @ 0x3d02b8..0x3d0330: nothing for a stoned member (+0x120 bit 6);
// a KO'd member (bit 7) may stay at 0 and loses the KO when the value is 1 or more.
void SetMemberHp(uint8_t *m, int32_t v, bool absolute) {
    if (!m) return;
    const int32_t cond = W(m, 0x120);
    if (cond & 0x40) return;
    if (!absolute || g_canary) v = Add(W(m, 0x118), v);
    v = std::min(std::max(v, cond & 0x80 ? 0 : 1), W(m, 0x1f0));
    SetW(m, 0x118, v);
    if (v >= 1 && (cond & 0x80)) SetW(m, 0x120, cond & ~0x80);
}

// FieldClass::SetMemberMp @ 0x3d59d4..0x3d5a24: nothing for a KO'd / stoned member.
void SetMemberMp(uint8_t *m, int32_t v, bool absolute) {
    if (!m || (m[0x120] & 0xc0)) return;
    if (!absolute) v = Add(W(m, 0x11c), v);
    SetW(m, 0x11c, std::min(std::max(v, 0), W(m, 0x1f4)));
}

// FieldClass::SetMemberCondition(MEMBER_STATUS *, int, bool, bool) @ 0x3d5a24..0x3d5a84: `fix` clears the other
// states under KO / stone (KO: HP 0) and gives a living member at least 1 HP.
void SetMemberCondition(uint8_t *m, int32_t bits, bool set, bool fix) {
    if (!m) return;
    const int32_t cond = set ? W(m, 0x120) | bits : W(m, 0x120) & ~bits;
    SetW(m, 0x120, cond);
    if (!fix) return;
    if (cond & 0xc0) {
        SetW(m, 0x120, cond & -0x203e);
        if (cond & 0x80) SetW(m, 0x118, 0);
    } else if (W(m, 0x118) == 0) {
        SetW(m, 0x118, 1);
    }
}

// GameClass::SetLV @ 0x3e34cc..0x3e35d0: the level byte +0x114 (level - 1, at least 0) and the level's EXP +0x38, then
// SetJobStatus and HP / MP down to the new maximums.
void SetLV(Ctx &c, int32_t member, int32_t level) {
    uint8_t *m = c.h.Member(member);
    if (Sub(level, 1) != static_cast<int8_t>(m[0x114])) {
        m[0x114] = static_cast<uint8_t>(std::max(Sub(level, 1), 0));
        SetW(m, 0x38, S32(c.h.Levels() + static_cast<int8_t>(m[0x114]) * 9, 7));
    }
    c.h.Call(kSetJobStatus, {member, 0});
    SetW(m, 0x118, std::min(W(m, 0x1f0), W(m, 0x118)));
    SetW(m, 0x11c, std::min(W(m, 0x1f4), W(m, 0x11c)));
}

// FieldClass::SetMemberLevel @ 0x3d5c08..0x3d5c54: roster members only; relative = the shown level + v.
void SetMemberLevel(Ctx &c, int32_t member, int32_t v, bool absolute) {
    if (static_cast<uint32_t>(member) > 0x17) return;
    SetLV(c, member, absolute ? v : Add(Add(v, static_cast<int8_t>(c.h.Member(member)[0x114])), 1));
}

// GameClass::LearnAbility(MEMBER_STATUS &, int) @ 0x3e3e6c / (int, int) @ 0x3e6f5c: the learned bit +0x9c, then the
// slots and the stats again.
void LearnAbility(Ctx &c, int32_t member, int32_t id) {
    if (id > 0x7f) return;
    uint8_t *m = c.h.Member(member);
    m[0x9c + BitByte(id)] |= BitMask(id);
    c.h.Call(kInitAbilitySlot, {member, 0});
    c.h.Call(kSetJobStatus, {member, 0});
}

// GameClass::ForgetAbility(int, int) @ 0x3eacb4..0x3ead34
void ForgetAbility(Ctx &c, int32_t member, int32_t id) {
    if (id > 0x7f) return;
    uint8_t *m = c.h.Member(member);
    m[0x9c + BitByte(id)] &= static_cast<uint8_t>(~BitMask(id));
    c.h.Call(kInitAbilitySlot, {member, 0});
    c.h.Call(kSetJobStatus, {member, 0});
}

// GameClass::ForgetMagic(int, int) @ 0x3ea9c4..0x3eaa0c: the learned bit +0x5c.
void ForgetMagic(Ctx &c, int32_t member, int32_t id) {
    if (id > 0xff) return;
    c.h.Member(member)[0x5c + BitByte(id)] &= static_cast<uint8_t>(~BitMask(id));
}

// ---------------------------------------------------------------------------
// The party-wide tables

// GameClass::IsLearnAbilityGlobal @ 0x3eaa60..0x3eaab0
bool IsLearnAbilityGlobal(const Inventory &inv, int32_t id) {
    if (id > 0x7f) return false;
    return (inv.ability[static_cast<size_t>(inv.bag)][static_cast<size_t>(BitByte(id))] >> (id & 7)) & 1;
}

// GameClass::LearnAbilityGlobal @ 0x3eaab0..0x3eab64: the bag's bit, then SetJobStatus for every member.
void LearnAbilityGlobal(Ctx &c, int32_t id) {
    if (id > 0x7f) return;
    c.inv.ability[static_cast<size_t>(c.inv.bag)][static_cast<size_t>(BitByte(id))] |= BitMask(id);
    for (int32_t m = 0; m < c.h.MemberCount(); ++m) c.h.Call(kSetJobStatus, {m, 0});
}

// GameClass::ForgetAbilityGlobal @ 0x3eabcc..0x3eac80
void ForgetAbilityGlobal(Ctx &c, int32_t id) {
    if (id > 0x7f) return;
    c.inv.ability[static_cast<size_t>(c.inv.bag)][static_cast<size_t>(BitByte(id))] &= static_cast<uint8_t>(~BitMask(id));
    for (int32_t m = 0; m < c.h.MemberCount(); ++m) c.h.Call(kSetJobStatus, {m, 0});
}

// GameClass::SetMemory @ 0x3e3b14..0x3e3b5c: the party's fixed stat, 10..255.
void SetMemory(Inventory &inv, int32_t slot, int32_t d) {
    int32_t &v = inv.memory[static_cast<size_t>(slot)];
    v = std::max(std::min(Add(v, d), 0xff), 10);
}

// FieldClass::SetPartyMemoryParam @ 0x3d5b30..0x3d5c08
void SetPartyMemoryParam(Ctx &c, int32_t slot, int32_t v, bool absolute) {
    SetMemory(c.inv, slot, Sub(v, absolute ? c.inv.memory[static_cast<size_t>(slot)] : 0));
    for (int32_t m = 0; m < 8; ++m) c.h.Call(kSetMemberEquipStatus, {m});
}

// GameClass::AddMoney @ 0x3e3334..0x3e3390: the bag in use's gil, 0..99999999.
void AddMoney(Inventory &inv, int32_t v) {
    int32_t &g = inv.money[static_cast<size_t>(inv.bag)];
    g = std::min(std::max(Add(g, v), 0), kMoneyMax);
}

// GameClass::SetUseItemBagNo @ 0x3e1d54..0x3e1d84 (the count / order pointers +0x25338 / +0x25340 follow the bag)
void SetUseItemBagNo(Inventory &inv, int32_t n) { inv.bag = n; }

// GameClass::DegeonReset @ 0x3e1da0..0x3e1db4
void DegeonReset(Inventory &inv, int32_t map, int32_t x, int32_t y, int32_t dir) { inv.degeon = {{map, x, y, dir}}; }

// GameClass::AddItem @ 0x3e3188..0x3e3268: 0..99 in the bag in use; returns what did not fit. An unused record
// (kind 0x19) takes nothing and returns n.
int32_t AddItem(Host &h, Inventory &inv, int32_t id, int32_t n) {
    if (h.Item(id)[0x10] == 0x19) return n;
    const size_t b = static_cast<size_t>(inv.bag);
    const int32_t old = inv.count[b][static_cast<size_t>(id)], want = Add(old, n);
    const int32_t v = std::max(std::min(want, 99), 0);
    StoreCount(inv.count[b], inv.order[b], id, old, v);
    return Sub(want, v);
}

// MenuClass::CalcSortValue @ 0x4110f4..0x4111bc
int32_t CalcSortValue(const uint8_t *item, int32_t flags, int32_t mode) {
    // 0x464a04: the use type (+0x18) -> the order of the items that are not equipment.
    static constexpr int32_t kUse[18] = {0xff, 0, 1, 2, 3, 4, 5, 100, 100, 100, 6, 7, 100, 100, 100, 100, 100, 8};
    const int32_t kind = item[0x10];
    if (mode == 1 || mode == 2) {
        const bool second = (mode != 2 ? 1 : 0) == ((flags & 4) >> 2);
        const size_t o = second ? 0x3c : 0x38;
        return Sub(0xffff, Add(I16(item, o + 2), I16(item, o) * 256));
    }
    if (mode == 0x64) {
        if (kind >= 1 && kind <= 0x17) return Add(I16(item, 0x3a), I16(item, 0x38) * 256);
        return item[0x18] > 0x11 ? 0xffff : kUse[item[0x18]] * 256;
    }
    if (mode != 0) return 0;
    const int32_t v = ((flags & 1) ^ (kind < 1 || kind > 0xf ? 1 : 0)) << 8;
    return flags & 2 ? v | kind : v;
}

// GameClass::SortItem(int) @ 0x3e2b20..0x3e2d48: rebuilds the bag's order list: the category +0x21420 first, then the
// kind, the value and the id. A counted item that is not a usable record (kind > 0x18) leaves the bag.
void SortItem(Host &h, Inventory &inv, int32_t bag) {
    auto &count = inv.count[static_cast<size_t>(bag)];
    auto &order = inv.order[static_cast<size_t>(bag)];
    std::array<int64_t, kItems> key;  // GameClass+0x185c0
    key.fill(0x7fffffff);
    int32_t n = 0;
    for (int32_t id = 0; id < kItems; ++id) {
        int32_t &cnt = count[static_cast<size_t>(id)];
        if (cnt < 1) continue;
        const uint8_t *it = h.Item(id);
        const int32_t kind = it[0x10];
        if (kind > 0x18) {
            cnt = 0;
            continue;
        }
        int64_t sub = 0;
        if (kind == 0) {  // +0x20: a key item last, then battle-only, ...
            const uint32_t f = U16(it, 0x20);
            sub = f & 0x200 ? int64_t{2} << 40 : f & 1 ? 0 : f & 8 ? int64_t{1} << 40 : int64_t{3} << 40;
        }
        const int64_t cat = (kind >= 1 && kind <= 0xe ? 4 : (kind & 0xf8) == 0x10 ? 5 : 3) - static_cast<int64_t>(inv.sort_mode);
        const int32_t rem = static_cast<int32_t>(cat % 3);
        const uint64_t v = (static_cast<uint64_t>(id) | static_cast<uint64_t>(kind) << 52) + static_cast<uint64_t>(sub) +
                           (static_cast<uint64_t>(static_cast<uint32_t>(rem)) << 60) +
                           (static_cast<uint64_t>(static_cast<int64_t>(CalcSortValue(it, 0, 0x64))) << 10);
        key[static_cast<size_t>(n)] = static_cast<int64_t>(v);
        order[static_cast<size_t>(n)] = id;
        ++n;
    }
    btl::QuickSort(key.data(), order.data(), 0, n - 1, kItems);
    for (int32_t k = n; k < kItems; ++k) order[static_cast<size_t>(k)] = 0;
}

// GameClass::SortItemBagAll @ 0x3e2f40..0x3e2f78
void SortItemBagAll(Host &h, Inventory &inv) {
    for (int32_t b = 0; b < kBags; ++b) SortItem(h, inv, b);
}

// GameClass::MargeItem @ 0x3e2f78..0x3e3188: bags 1 and 2 go into bag 0 (0..99 each; unused records are dropped).
void MargeItem(Host &h, Inventory &inv) {
    SetUseItemBagNo(inv, 0);
    for (size_t b = 1; b < kBags; ++b)
        for (int32_t id = 0; id < kItems; ++id) {
            int32_t &from = inv.count[b][static_cast<size_t>(id)];
            if (from < 1) continue;
            if (h.Item(id)[0x10] != 0x19) {
                const int32_t old = inv.count[0][static_cast<size_t>(id)];
                StoreCount(inv.count[0], inv.order[0], id, old, std::max(std::min(Add(old, from), 99), 0));
            }
            from = 0;
        }
    SortItemBagAll(h, inv);
}

// GameClass::MargeLearnAbility @ 0x3e34a4..0x3e34cc
void MargeLearnAbility(Inventory &inv) {
    for (size_t b = 1; b < kBags; ++b)
        for (size_t i = 0; i < inv.ability[0].size(); ++i) {
            inv.ability[0][i] |= inv.ability[b][i];
            inv.ability[b][i] = 0;
        }
}

// GameClass::MargePartyData @ 0x3e33d0..0x3e346c: the gil (no lower clamp), the bags, the learned spells / abilities.
void MargePartyData(Host &h, Inventory &inv) {
    inv.money[0] = std::min(Add(Add(inv.money[0], inv.money[1]), inv.money[2]), kMoneyMax);
    inv.money[1] = inv.money[2] = 0;
    MargeItem(h, inv);
    for (size_t b = 1; b < kBags; ++b)
        for (size_t i = 0; i < inv.magic[0].size(); ++i) {
            inv.magic[0][i] |= inv.magic[b][i];
            inv.magic[b][i] = 0;
        }
    MargeLearnAbility(inv);
}

// ---------------------------------------------------------------------------
// The shop block and the palette targets

// FieldClass::ScriptShop @ 0x3bcc70..0x3bcd6c
void ScriptShop(Words &w, const uint8_t *l) {
    w.shop[0] = l[1];
    w.shop[1] = l[9];
    w.shop[2] = S16(l, 2);
    w.shop[3] = S16(l, 6);
    w.shop[4] = l[8];
    for (size_t i = 0; i < 64; ++i)
        w.shop[5 + i] = static_cast<int32_t>(i) < w.shop[1] ? S16(l, 10 + 2 * i) : 0;
}

// FieldClass::InitPaletteChangeTarget @ 0x3aef08..0x3aef54
void InitPaletteChangeTarget(Words &w) { w.palette.fill(0); }

// FieldClass::IsPaletteChangeTargetEnabled @ 0x3c098c..0x3c09d8 (IndexToOffset @ 0x3cc3a8 / IndexToBit @ 0x3cc39c)
bool IsPaletteChangeTargetEnabled(const Words &w, int32_t i) {
    return (w.palette[static_cast<size_t>(i >> 5)] >> (i & 31)) & 1;
}

// FieldClass::GetPaletteChangeControlID @ 0x3c09d8..0x3c0a4c: the first target's image id, -1 without one.
int32_t GetPaletteChangeControlID(const Words &w) {
    for (int32_t id = 0x2c; id < 0x200; ++id)
        if (IsPaletteChangeTargetEnabled(w, id - 0x2c)) return id;
    return -1;
}

// FieldClass::SetPaletteChangeTarget @ 0x3c0b64..0x3c0e58: kind 0: a mask (2 every chara's image, 1 the map chips'
// two images, 4 the effect images: the 16 field ones and the battle's loaded ones), kind 1: the chara of event
// `target` (the original runs past the table for an event without a chara; the port stops at the 64th record).
void SetPaletteChangeTarget(Ctx &c, int32_t kind, int32_t target) {
    InitPaletteChangeTarget(c.w);
    const auto set = [&](int32_t i, bool on) {
        uint32_t &b = c.w.palette[static_cast<size_t>(i >> 5)];
        b = on ? b | (1u << (i & 31)) : b & ~(1u << (i & 31));
    };
    const auto chara = [&](int32_t k) {
        if (!(c.h.CharaWord(k, 0x48) & 0x800)) return;
        const int32_t image = c.h.CharaWord(k, 4);
        if (image != -1) set(image, true);
    };
    if (kind == 1) {
        for (int32_t k = 0; k < 64; ++k)
            if (c.h.CharaWord(k, 0) == target) {
                chara(k);
                return;
            }
        return;
    }
    if (kind != 0) return;
    if (target & 2)
        for (int32_t k = 0; k < 64; ++k) chara(k);
    if (target & 1)
        for (int32_t k = 0; k < 2; ++k) set(0x40 + k, c.h.ChipImage(k) != -1);
    if (target & 4) {
        for (int32_t i = 0x43; i < 0x53; ++i) set(i, true);
        for (int32_t id = 0x7f; id < 0x200; ++id) set(id - 0x2c, c.h.Call(kIsImgWorkSet, {id}) & 1);
    }
}

// FieldClass::SetPaletteChange @ 0x3c0a4c..0x3c0b64: the change on every target; returns the first one's image id.
int32_t SetPaletteChange(Ctx &c, int32_t mode, int32_t rgba, int32_t ticks, int32_t loop, int32_t kind, int32_t target) {
    SetPaletteChangeTarget(c, kind, target);
    for (int32_t id = 0x2c; id < 0x200; ++id)
        if (IsPaletteChangeTargetEnabled(c.w, id - 0x2c)) c.h.Call(kPalChange, {id, mode, rgba, ticks, loop, 1});
    return GetPaletteChangeControlID(c.w);
}

// FieldClass::InitPaletteChange @ 0x3bbd38..0x3bbd58: the original colours everywhere.
void InitPaletteChange(Ctx &c) { SetPaletteChange(c, -1, 0xff, 0, 1, 0, 7); }

// FieldClass::UpdatePaletteChange @ 0x3c0e58..0x3c0f64: op 0 pause / go on, 1 the original colours, 2 reset.
void UpdatePaletteChange(Ctx &c, int32_t op, int32_t kind, int32_t target) {
    SetPaletteChangeTarget(c, kind, target);
    for (int32_t id = 0x2c; id < 0x200; ++id) {
        if (!IsPaletteChangeTargetEnabled(c.w, id - 0x2c)) continue;
        if (op == 0) c.h.Call(c.h.Call(kPalIsChange, {id}) & 1 ? kPalPause : kPalRestart, {id});
        else if (op == 1) c.h.Call(kPalOriginal, {id});
        else if (op == 2) c.h.Call(kPalReset, {id});
    }
}

// ---------------------------------------------------------------------------
// MoveScript

namespace {

// Opcode 6 @ 0x3d2e40..0x3d2eb4, 0x3d53cc..0x3d53e8, 0x3d577c..0x3d57cc: the field timer (no shipped line).
void Timer(Ctx &c, const uint8_t *l) {
    Params(c, l, 4, 2);
    uint8_t &f = c.w.timer;
    if (l[1] == 2) {
        f |= 1;
    } else if (l[1] == 1) {
        f &= 0xfe;
    } else if (l[1] == 0) {
        c.w.timer_len = Add(static_cast<int32_t>(static_cast<uint32_t>(c.w.param[0]) * 900u),
                            static_cast<int32_t>(static_cast<uint32_t>(c.w.param[1]) * 15u));
        if (f & 1) {
            f |= 1;
        } else {
            f |= 8;
            c.w.timer_count = 0;
        }
        f = static_cast<uint8_t>((f & ~4) | (l[3] ? 4 : 0));
    }
    if (l[2]) f |= 2;
    else f = static_cast<uint8_t>((f & 8 ? (f & 0xf4) | 1 : f) & ~2);
}

// EQUIP @ 0x3d2f54..0x3d2fa4, 0x3d4e1c..0x3d4efc, 0x3d5728..0x3d5758, 0x3d58cc..0x3d5944: MenuClass::Equip first; when
// it refuses and the line says so ([1]), the item leaves the bag and goes into the slot anyway, and a two-handed
// weapon (+0x26 bit 0) on either hand empties the other one.
void Equip(Ctx &c, const uint8_t *l) {
    Params(c, l, 3, 2);
    const bool force = l[1] != 0;
    const int32_t part = l[2], member = c.w.param[0], item = c.w.param[1];
    if (static_cast<uint32_t>(member) >= 0x18) {
        c.h.Call(kSprintf, {1, member, 0});
        return;
    }
    uint8_t *m = c.h.Member(member);
    const auto put = [&](int32_t p, int32_t id) {
        m[0x4e + 2 * p] = static_cast<uint8_t>(id);
        m[0x4f + 2 * p] = static_cast<uint8_t>(id >> 8);
    };
    if (item == 0) {
        if (!(c.h.Call(kUnEquip, {part, member}) & 1) && force) put(part, 0);
        return;
    }
    if ((c.h.Call(kEquip, {item, part, member}) & 1) || !force) return;
    AddItem(c.h, c.inv, item, -1);
    put(part, item);
    if (part > 1) return;
    const int32_t other = 1 - part;
    if (!(c.h.Item(item)[0x26] & 1) && !(c.h.Item(I16(m, 0x4e + 2 * static_cast<size_t>(other)))[0x26] & 1)) return;
    if (!(c.h.Call(kUnEquip, {other, member}) & 1)) put(other, 0);
}

// MEMBER_ENTRY @ 0x3d3208..0x3d32b4, 0x3d4fb8..0x3d4ff4, 0x3d53e8..0x3d5488: [1] mode, [2] variable bits, [3] member,
// [4] join, [5] row, [6] slot.
void MemberEntry(Ctx &c, const uint8_t *l) {
    const party::Table t = c.h.Party();
    c.w.param.fill(0);
    for (size_t i = 0; i < 4; ++i) c.w.param[i] = (l[2] >> i) & 1 ? c.h.Var(l[3 + i]) : l[3 + i];
    const int32_t member = c.w.param[0], join = c.w.param[1];
    int32_t row = c.w.param[2], slot = c.w.param[3];
    const bool roster = static_cast<uint32_t>(member) < 0x18;
    if (!(l[1] & 1)) {  // GetCharaData(member, 0x1b): +0x134
        int32_t bad = -1;
        row = gmain::GetCharaData(roster ? c.h.Member(member) : nullptr, member, 0x1b, 0, 0, &bad);
        if (bad == 0) c.h.Call(kSprintf, {3, member, 0x1b});
    }
    if (!(l[1] & 2)) {
        if (party::IsMemberExist(t, member)) {  // GetCharaData(member, 0x1c): GetMemberNo
            int32_t bad = -1;
            slot = gmain::GetCharaData(roster ? c.h.Member(member) : nullptr, member, 0x1c, 0, roster ? party::GetMemberNo(t, member) : 0, &bad);
            if (bad == 0) c.h.Call(kSprintf, {3, member, 0x1c});
        } else {
            slot = party::GetPartyEmptyPosition(t);
        }
    } else if (!(l[1] & 4) && party::GetPartyMemberID(t, slot) != -1) {
        slot = party::GetPartyEmptyPosition(t);
    }
    if (join) c.h.Call(kSetPartyMember, {slot, member, row});
    else c.h.Call(kRemovePartyMember, {party::GetMemberPosition(t, member)});
    c.h.Call(kPartyMemberAway, {});
}

// PALETTE @ 0x3d377c..0x3d3804: [1] mode, [2..4] rgb, s16 ticks [5], [7] loop, [8] kind, [9] target, [10] wait.
void Palette(Ctx &c, const uint8_t *l, int32_t *r) {
    static constexpr int32_t kModes[7] = {-1, 0, 1, 2, 3, 4, 7};  // s_PalatteModes @ 0x318af0
    const int32_t rgba = static_cast<int32_t>(static_cast<uint32_t>(l[2]) << 24 | static_cast<uint32_t>(l[3]) << 16 |
                                              static_cast<uint32_t>(l[4]) << 8 | 0xffu);
    const int32_t id = SetPaletteChange(c, l[1] < 7 ? kModes[l[1]] : -1, rgba, S16(l, 5), l[7], l[8], l[9]);
    if (l[7] && l[10] && id != -1) Wait(r, 13, id, 0x20100, 0);
}

// SCREEN_FILTER @ 0x3d4a20..0x3d4aa8
void ScreenFilter(Words &w, const uint8_t *l) {
    w.filter_mode = l[1];
    w.filter_color = S32(l, 2);
    w.filter_alpha = S32(l, 6);  // GetBuffToFloat: the big-endian word's bits
    w.filter_f4 = l[0xa] ? 1 : 0;
    w.filter_f5 = l[0xb] ? 1 : 0;
    w.filter_f8 = S16(l, 0xc) ? 1 : 0;
    w.filter_color2 = S32(l, 0xe);
    w.filter_alpha2 = S32(l, 0x12);
}

// A member byte that bit `bit` of `flags` makes a work variable index.
int32_t ByteOrVar(Ctx &c, uint8_t v, int32_t flags, int32_t bit) { return (flags >> bit) & 1 ? c.h.Var(v) : v; }

}  // namespace

// FieldClass::MoveScript @ 0x3d292c: the opcodes of this module (the jump table 0x3193b4).
bool MoveScriptMain(Ctx &c, const uint8_t *l, int32_t *r) {
    Host &h = c.h;
    Words &w = c.w;
    const auto &p = w.param;
    switch (l[0]) {
        case 0x00: {  // MESSAGE @ 0x3d2bb8
            const int32_t f = l[6];
            h.Call(kSetMessage, {1 & ~(f >> 4), S16(l, 1), ~(f >> 3) & 1, S16(l, 4), l[3] >> 1,
                                 (1 << (l[7] / 3)) | (0x10 << (l[7] % 3)), ((f >> 3) & 4) | (f & 3), l[3] == 0 ? 1 : 0,
                                 (f >> 2) & 1});
            if (f & 0x40) Wait(r, 8, 0, 0x20100, 1);
            return true;
        }
        case 0x01:  // SENTENCE @ 0x3d2c64
            if (const int32_t f = h.Call(kScriptSentence, {}); f != -1 && (f & 1)) Wait(r, 9, 0, 0x20100, 0);
            return true;
        case 0x02:  // MAP_NAME @ 0x3d2c8c
            if (l[1]) w.map_name_id = S16(l, 2);
            w.map_name = 1;
            return true;
        case 0x06: Timer(c, l); return true;
        case 0x07: {  // MONEY_ADD @ 0x3d2eb4
            const int32_t v = S32(l, 2);
            AddMoney(c.inv, l[1] ? h.Var(v) : v);
            return true;
        }
        case 0x08:  // ITEM_ADD @ 0x3d2f0c
            Params(c, l, 1, 2);
            AddItem(h, c.inv, p[0], p[1]);
            return true;
        case 0x09: Equip(c, l); return true;
        case 0x0b:  // JOB_CHANGE @ 0x3d2fa4, 0x3d4efc..0x3d4f34, 0x3d54ac
            Params(c, l, 1, 2);
            if (static_cast<uint32_t>(p[0]) >= 0x18) h.Call(kSprintf, {2, p[0], 0});
            else if (h.Call(kIsLearnJob, {p[1]}) & 1) h.Call(kChangeJob, {p[0], p[1]});
            else h.Call(kSprintf, {4, p[1], 0});
            return true;
        case 0x0d:  // ABILITY_CONTROL @ 0x3d2b60..0x3d2bb8, 0x3d53a0, 0x3d5758, 0x3d57cc
            if (l[3] & 2) (l[3] & 1 ? LearnAbilityGlobal : ForgetAbilityGlobal)(c, l[2]);
            else (l[3] & 1 ? LearnAbility : ForgetAbility)(c, l[1], l[2]);
            return true;
        case 0x0e: {  // MAGIC_CONTROL @ 0x3d2990..0x3d29f0, 0x3d4d68, 0x3d519c, 0x3d52d8
            const int32_t id = S16(l, 2);
            if (l[4] & 2) h.Call(l[4] & 1 ? kLearnMagicGlobal : kForgetMagicGlobal, {id});
            else if (l[4] & 1) h.Call(kLearnMagic, {l[1], id});
            else ForgetMagic(c, l[1], id);
            return true;
        }
        case 0x6d: h.Call(l[3] & 1 ? kLearnJob : kForgetJob, {l[2]}); return true;  // JOB_CONTROL @ 0x3d4de0
        case 0x10:    // MEMBER_HP_CONTROL @ 0x3d2a54..0x3d2af4, 0x3d4c78..0x3d4d4c
        case 0x11: {  // MEMBER_MP_CONTROL
            const auto set = l[0] == 0x10 ? SetMemberHp : SetMemberMp;
            int32_t v = S16(l, 3);
            if (l[1] & 8) v = h.Var(v);
            if (l[1] & 1) {
                for (int32_t k = 0; k < 8; ++k) set(PartyMember(c, k), v, l[1] & 2);
            } else {
                const int32_t id = ByteOrVar(c, l[2], l[1], 2);
                set(PartyMember(c, party::GetMemberPosition(h.Party(), id)), v, l[1] & 2);
            }
            return true;
        }
        case 0x12: {  // MEMBER_CONDITION_CHANGE @ 0x3d2ff8..0x3d3088, 0x3d4f34..0x3d4fb8
            const int32_t bits = S16(l, 3);
            const bool set = l[1] & 4, fix = l[1] & 8;
            if (l[1] & 1) {
                for (int32_t k = 0; k < 8; ++k) SetMemberCondition(PartyMember(c, k), bits, set, fix);
            } else {
                const int32_t id = ByteOrVar(c, l[2], l[1], 1);
                SetMemberCondition(PartyMember(c, party::GetMemberPosition(h.Party(), id)), bits, set, fix);
            }
            return true;
        }
        case 0x14:  // ENTRY_SET @ 0x3d3104
            h.Call(kInitEntryPartyMember, {});
            for (size_t i = 0; i < l[1]; ++i) h.Call(kAddEntryPartyMember, {l[2 + i]});
            return true;
        case 0x16: Wait(r, 20, 0, 0x30001, 1); return true;  // PARTY_EDIT @ 0x3d3130
        case 0x17:  // PARTY_SET @ 0x3d3144
            for (int32_t i = 0; i < 8; ++i) h.Call(kRemovePartyMember, {i});
            for (int32_t i = 0; i < 5; ++i)
                h.Call(kSetPartyMember, {i, static_cast<int8_t>(l[1 + 2 * i]), l[2 + 2 * i]});
            h.Call(kPartyMemberAway, {});
            return true;
        case 0x18: MemberEntry(c, l); return true;
        case 0x27: Palette(c, l, r); return true;
        case 0x28:  // PALETTE_STOP / 0x29 PALETTE_SET @ 0x3d2b28
        case 0x29: UpdatePaletteChange(c, l[0] != 0x28, l[1], l[2]); return true;
        case 0x30: w.money_window = l[1] != 0; return true;  // EXTRA_OBJ @ 0x3d3a48
        case 0x31:  // WINDOW_CLOSE @ 0x3d3a5c
            w.money_window = w.map_name = 0;
            h.Call(kSetMessageNextMode, {0});
            return true;
        case 0x32: Wait(r, 1, S16(l, 1), 0x20100, 0); return true;  // WAIT @ 0x3d3a8c
        case 0x34: {  // BGM_FADE @ 0x3d3aa8
            const int32_t ticks = S16(l, 3);
            h.Call(kBGMFadeSet, {l[1], ticks});
            if (l[2]) Wait(r, 11, ticks, 0x20100, 0);
            return true;
        }
        case 0x35:    // BGM_PLAY @ 0x3d29f0..0x3d2a54
        case 0x36:    // SE_PLAY @ 0x3d4c3c
        case 0x75: {  // JINGLE_PLAY @ 0x3d4c00
            int32_t id = S16(l, 2);
            if (l[1]) id = h.Var(id);
            if (l[0] == 0x75) {
                h.Call(kReserveJINGLE, {id});
            } else if (l[0] == 0x36) {
                h.Call(kReserveSE, {id});
            } else if (id <= 0x63) {
                h.Call(kReserveBGM, {id, 0});
                w.bgm = id;
            }
            return true;
        }
        case 0x37:  // BGM_STOP @ 0x3d3afc
            w.bgm = 0;
            h.Call(kReserveBGM, {0, 0});
            return true;
        case 0x38: h.Call(kReserveSE, {0}); return true;   // SE_STOP @ 0x3d3b40
        case 0x39: w.encount_bgm = l[1]; return true;      // ENCOUNT_BGM_CHANGE @ 0x3d3b4c
        case 0x3a: w.encount_ratio = l[1]; return true;    // ENCOUNT_RATIO_CHANGE @ 0x3d3b58
        case 0x3b: {  // YES_NO @ 0x3d3b64: yes = the next line; no / cancel = the line @4
            const int32_t no = S16(l, 4);
            h.Call(kSetMessageYesNo, {l[3] & 1, S16(l, 1), (l[3] >> 2) & 1});
            h.Call(kSetDivergeInfo, {0, (l[3] >> 1) & 1, 2, (l[3] >> 3) & 1});
            h.Call(kSetDivergeParam, {0, 0, Add(r[kLine], 1)});
            h.Call(kSetDivergeParam, {1, 0, no});
            h.Call(kSetDivergeParam, {2, 0, no});
            h.Call(kStartMessageSelect, {});
            w.key_trigger = 0;
            Wait(r, 4, 0, 0x20101, 1);
            return true;
        }
        case 0x3c: {  // DIVERGE @ 0x3d3c30
            const int32_t n = l[2];
            h.Call(kSetMessageDiverge, {l[1] & 1});
            h.Call(kSetDivergeInfo, {1, 0, n, (l[1] >> 1) & 1});
            for (int32_t i = 0; i < n; ++i) {
                const size_t o = 3 + 4 * static_cast<size_t>(i);
                h.Call(kSetDivergeParam, {i, S16(l, o), S16(l, o + 2)});
            }
            h.Call(kSetDivergeParam, {n, -1, Add(r[kLine], 1)});
            h.Call(kStartMessageSelect, {});
            w.key_trigger = 0;
            Wait(r, 5, 0, 0x20101, 1);
            return true;
        }
        case 0x3f:    // GOTO @ 0x3d3d28
        case 0x40: {  // GOTO_RANDOM @ 0x3d3d40
            const int32_t k = l[0] == 0x3f ? 1 : 2 * h.Call(kRand, {l[1]}) + 2;
            r[kMode] = 1;
            r[kGoto] = S16(l, static_cast<size_t>(k));
            r[kIf] = 0;
            return true;
        }
        case 0x41:  // MAP_CHANGE @ 0x3d3d78
            Params(c, l, 1, 5);
            h.Call(kSetMapChangeSelect, {p[0], p[1], p[2], p[3], p[4]});
            if (w.fc21) w.fc22 = 1;
            w.fc21 = 0;
            return true;
        case 0x4f: ScriptShop(w, l); Wait(r, 20, 0, 0x30002, 1); return true;  // SHOP @ 0x3d3e40
        case 0x50:  // ENCOUNT @ 0x3d3e60
            h.Call(kScriptEncount, {});
            Wait(r, 7, 0, 0x40000, 1);
            w.battle_request = 1;
            return true;
        case 0x51: Wait(r, 20, 0, 0x30005, 1); return true;       // SAVE @ 0x3d3ea8
        case 0x52: h.Call(kReadString, {1}); return true;         // 0x3d3ebc
        case 0x53:  // 0x3d3ed0
            h.Call(kSetConnectCertify, {});
            Wait(r, 10, 0, 0x50000, 1);
            return true;
        case 0x57:  // EXIT @ 0x3d3f5c
            r[kMode] = 4;
            r[kGoto] = r[kIf] = 0;
            return true;
        case 0x5e:  // TELEPORT @ 0x3d404c: (map, dir, x, y)
            Params(c, l, 1, 4);
            DegeonReset(c.inv, p[0], p[2], p[3], p[1]);
            return true;
        case 0x61:  // DOWNLOAD @ 0x3d40b8
            w.fca0 = l[1];
            w.fca4 = l[2];
            h.Call(kSetConnect, {l[2], l[1]});
            Wait(r, 10, 0, 0x50000, 1);
            return true;
        case 0x66:  // CALL @ 0x3d429c
            Params(c, l, 2, 2);
            r[kCallScript] = h.Call(kEventIDToIndex, {p[0]});
            r[kCall] = 1;
            r[kCallLine] = p[1];
            r[kR450] = 0;
            return true;
        case 0x67: Wait(r, 2, S32(l, 1), 0x20100, 0); return true;  // KEY_INPUT @ 0x3d42e4
        case 0x69:  // CHARA_ACTION_WAIT @ 0x3d43ac
            if (h.Call(kIsEventActorActionActive, {r[kEvent]}) & 1) Wait(r, 18, r[kEvent], 0x20100, 0);
            return true;
        case 0x6c:  // NAME_INPUT @ 0x3d4520
            h.Call(kSetMenuNameInput, {S16(l, 1), S16(l, 3), l[5], l[6]});
            Wait(r, 20, 0, 0x30003, 1);
            return true;
        case 0x6e: w.fog = S32(l, 1); return true;                // FOG_CONTROL @ 0x3d4568
        case 0x6f: MargePartyData(h, c.inv); return true;         // PARTY_MERGE @ 0x3d457c
        case 0x71:  // PARTY_INFO_SWAP @ 0x3d462c
            if (l[1] & 1) {
                h.Call(kSetUsePartyNumber, {l[2]});
                h.Call(kInitControlMember, {});
            }
            if (l[1] & 2) SetUseItemBagNo(c.inv, l[3]);
            return true;
        case 0x73: {  // MEMBER_JOB_POINT_CONTROL @ 0x3d46e0, 0x3d5080
            const int32_t jp = ByteOrVar(c, l[3], l[1], 3);
            if (l[1] & 1) {
                for (int32_t m = 0; m < 0x18; ++m) h.Call(kAddJp, {m, jp});
            } else {
                h.Call(kAddJp, {ByteOrVar(c, l[2], l[1], 2), jp});
            }
            return true;
        }
        case 0x74: h.Call(kSetEncountEffect, {l[1], S16(l, 2)}); return true;  // 0x3d472c
        case 0x76:  // HELP @ 0x3d476c
            h.Call(kSetHelpDialog, {l[2], l[3], l[1] != 0});
            Wait(r, 20, 0, 0x30004, 1);
            return true;
        case 0x77:  // SOUND_WAIT @ 0x3d47b0
            w.fca8 = 0;
            Wait(r, l[1] ? 0x17 : 0x16, 0, l[1] ? 0x60000 : 0x20100, 1);
            return true;
        case 0x78:  // MESSAGE_WAIT @ 0x3d47f0
            if (h.Call(kIsMessageActive, {}) & 1) Wait(r, l[1] ? 0x17 : 8, 0, l[1] ? 0x60001 : 0x20100, 1);
            return true;
        case 0x79: h.Call(kMemberName, {l[1], S16(l, 2)}); return true;  // MEMBER_NAME_CHANGE @ 0x3d4840
        case 0x7b: {  // PARTY_MEMORY_PARAM_CONTROL @ 0x3d4968, 0x3d50b0
            int32_t v = S16(l, 3);
            if (l[1] & 8) v = h.Var(v);
            if (l[1] & 1) {
                for (int32_t k = 0; k < 5; ++k) SetPartyMemoryParam(c, k, v, l[1] & 2);
            } else {
                SetPartyMemoryParam(c, ByteOrVar(c, l[2], l[1], 2), v, l[1] & 2);
            }
            return true;
        }
        case 0x7c: {  // MEMBER_LEVEL_CONTROL @ 0x3d49b4, 0x3d5124
            int32_t v = S16(l, 3);
            if (l[1] & 8) v = h.Var(v);
            if (l[1] & 1) {
                for (int32_t k = 0; k < 8; ++k) SetMemberLevel(c, party::GetPartyMemberID(h.Party(), k), v, l[1] & 2);
            } else {
                SetMemberLevel(c, ByteOrVar(c, l[2], l[1], 2), v, l[1] & 2);
            }
            return true;
        }
        case 0x96: ScreenFilter(w, l); return true;
        case 0xa0:  // SCRIPT_SYSTEM_BUTTON_SET @ 0x3d4aa8
            h.Call(kAddScriptButton, {l[1], l[2], S16(l, 3), S16(l, 5), S16(l, 7), S16(l, 9), S16(l, 0xb), l[0xd] != 0,
                                      l[0xe] != 0});
            return true;
        case 0xa1: h.Call(kRemoveScriptButton, {l[1]}); return true;  // 0x3d4b54
        case 0xaa: Wait(r, 20, 0, 0x30007, 1); return true;           // VIEW_WORLD_MAP @ 0x3d4b80
        case 0xab:  // 0x3d4b9c: MEMBER_STATUS +0x58
            Params(c, l, 1, 1);
            SetW(h.Member(p[0]), 0x58, S16(l, 4));
            return true;
        // The other modules' opcodes: field_var, field_charscript, field_scroll, field_fx, field_effect, RECOVER.
        case 0x03: case 0x04: case 0x13: case 0x1a: case 0x1b: case 0x1f: case 0x20: case 0x21: case 0x22: case 0x23:
        case 0x24: case 0x25: case 0x26: case 0x2a: case 0x2b: case 0x2c: case 0x2e: case 0x2f: case 0x3d: case 0x42:
        case 0x43: case 0x54: case 0x55: case 0x5a: case 0x64: case 0x68: case 0x6b: case 0x70: case 0x72: case 0x7a:
            return false;
        default:  // 0x3d2e2c: the debug log ("invalid param"); COMMENT, LABEL, IF_END ... do nothing
            h.Call(kSprintf, {0, l[0], 0});
            return true;
    }
}

}  // namespace ffd::game::fieldscript
