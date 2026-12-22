// battle_core.cpp -- see battle_core.h. Every function is checked against the
// original under unicorn by tools/parity/emu_btlcmd.py.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: GLUE BattleClass image access

#include "game/battle_core.h"

#include "game/battle_formula.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace ffd::game::btl {

namespace {

using ability::GameState;
using ability::MemberImage;

// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
int32_t S32(const uint8_t *p) { return ability::S32(p); }
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
uint32_t U32(const uint8_t *p) { return static_cast<uint32_t>(ability::S32(p)); }
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
int16_t S16(const uint8_t *p) { return ability::S16(p); }
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
uint16_t U16(const uint8_t *p) { return static_cast<uint16_t>(p[0] | p[1] << 8); }
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
uint64_t U64(const uint8_t *p) {
    uint64_t v = 0;
    for (int i = 7; i >= 0; --i) v = v << 8 | p[i];
    return v;
}
// PARITY: GLUE-ADAPTER a bounds-checked store into the original's memory
void W32(uint8_t *p, uint32_t v) {
    for (int i = 0; i < 4; ++i) p[i] = static_cast<uint8_t>(v >> (8 * i));
}
// PARITY: GLUE-ADAPTER a bounds-checked store into the original's memory
void W64(uint8_t *p, uint64_t v) {
    for (int i = 0; i < 8; ++i) p[i] = static_cast<uint8_t>(v >> (8 * i));
}
// The actor's sprite object (BTLACT +0x648) as bytes when the port maps it
// (Battle::mem), else nullptr (then the Hooks stand in for it).
// PARITY: GLUE-ADAPTER an address or a record of the original's memory
uint8_t *ObjOf(const Battle &bt, const uint8_t *act, size_t n) { return bt.Mem(U64(act + 0x648), n); }
// [+0x648] +0x8e: the object is still animating (DeadBtlCharacter @ 0x389e1c).
// PARITY: GLUE-ADAPTER one call handed on (the harness records it)
bool ObjAnimating(const Battle &bt, const uint8_t *act) {
    if (const uint8_t *o = ObjOf(bt, act, 0x8f)) return o[0x8e] != 0;
    return bt.h->ObjectAnimating(act);
}
// [+0x648] +0x8e = 0 (DeadBtlCharacter @ 0x389eb4, ChrActionExec's kind 24 inline).
// PARITY: GLUE-ADAPTER one call handed on (the harness records it)
void ObjStop(const Battle &bt, const uint8_t *act) {
    if (uint8_t *o = ObjOf(bt, act, 0x8f)) o[0x8e] = 0;
    bt.h->ObjectStop(act);
}
// CreateTargetIDList @ 0x38c118: the object exists (+0x648 != null) and its
// +0x64 / +0x68 size (floats).
// PARITY: GLUE-ADAPTER one call handed on (the harness records it)
bool ObjBox(const Battle &bt, const uint8_t *act, float *w, float *h) {
    if (const uint8_t *o = ObjOf(bt, act, 0x6c)) {
        std::memcpy(w, o + 0x64, 4);
        std::memcpy(h, o + 0x68, 4);
        return true;
    }
    return bt.h->SpriteBox(act, w, h);
}
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
float F32At(const uint8_t *p) {
    float f;
    std::memcpy(&f, p, 4);
    return f;
}
// PARITY: GLUE-ADAPTER a bounds-checked store into the original's memory
void WF32(uint8_t *p, float f) { std::memcpy(p, &f, 4); }
// PARITY: GLUE-ADAPTER one ARM64 instruction (or its usual sequence) in C++
int32_t FToI(float f);  // fcvtzs (defined with the Milestone 44 helpers)
// Milestone 48: the sprite-object stores of the action handlers, on the mapped
// object (else the Hooks stand in for it).
// PARITY: VERIFIED MtxAnmCtrl::SetAnimeID(int) @ 0x369ef0..0x369ef4 on the object's animator ([+0x648] +0x70); emu_btlact:
// `stp w1, wzr, [x0, #0x84]`.
void ObjAnime(const Battle &bt, uint8_t *act, int32_t id) {
    if (uint8_t *o = ObjOf(bt, act, 0xfc)) {
        W32(o + 0xf4, static_cast<uint32_t>(id));
        W32(o + 0xf8, 0);
        return;
    }
    bt.h->SetAnimeID(act, id);
}
// The home position ([+0x648] +0x24 = 0, +0x1c / +0x20 the floats), e.g. MoveBasePos @ 0x391e1c.
// PARITY: GLUE-ADAPTER one call handed on (the harness records it)
void ObjHome(const Battle &bt, uint8_t *act, float x, float y) {
    if (uint8_t *o = ObjOf(bt, act, 0x28)) {
        W32(o + 0x24, 0);
        WF32(o + 0x1c, x);
        WF32(o + 0x20, y);
        return;
    }
    bt.h->SetObjectHome(act, x, y);
}
// PARITY: GLUE-ADAPTER one call handed on (the harness records it)
void ObjFlip(const Battle &bt, uint8_t *act, bool flip) {  // [+0x648] +0x40
    if (uint8_t *o = ObjOf(bt, act, 0x44)) {
        W32(o + 0x40, flip ? 1u : 0u);
        return;
    }
    bt.h->SetObjectFlip(act, flip);
}
// PARITY: GLUE-ADAPTER one call handed on (the harness records it)
void ObjLayer(const Battle &bt, uint8_t *act, int32_t v) {  // [+0x648] +0x160
    if (uint8_t *o = ObjOf(bt, act, 0x164)) {
        W32(o + 0x160, static_cast<uint32_t>(v));
        return;
    }
    bt.h->SetObjectLayer(act, v);
}
// PARITY: VERIFIED MtxObjCtrl::SetMove(float x, float y, float z, int frames, int anim) @ 0x376d1c..0x376d58; emu_btlact
// (frames >= 1: +0x178 = 1, +0x184.. the current +0x28.. position, +0x190.. the
// target, +0x17c = 0, +0x180 frames, +0x19c anim).
void ObjSetMove(uint8_t *o, float x, float y, float z, int32_t frames, int32_t anim) {
    if (frames < 1) return;
    uint8_t cur[12];
    std::memcpy(cur, o + 0x28, 12);
    WF32(o + 0x190, x);
    WF32(o + 0x194, y);
    o[0x178] = 1;
    std::memcpy(o + 0x184, cur, 12);
    WF32(o + 0x198, z);
    W32(o + 0x17c, 0);
    W32(o + 0x180, static_cast<uint32_t>(frames));
    W32(o + 0x19c, static_cast<uint32_t>(anim));
}
// 32-bit wrapping product, then the smull / asr #37 division by 100 (toward zero).
// PARITY: GLUE-ADAPTER one ARM64 instruction (or its usual sequence) in C++
int32_t MulDiv100(int32_t a, int32_t b) {
    return static_cast<int32_t>(static_cast<uint32_t>(a) * static_cast<uint32_t>(b)) / 100;
}

const std::array<uint8_t, kActSize> kZeroAct{};
const MemberImage kZeroMember{};

// GameClass+0x1a180 + member * 0x4c4 + off, as one flat array (reads past
// the 24-member roster give 0).
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
uint8_t RosterByte(const GameState &g, int64_t member, int64_t off) {
    const int64_t a = member * static_cast<int64_t>(ability::kMemberSize) + off;
    if (a < 0 || a >= static_cast<int64_t>(ability::kRosterSize * ability::kMemberSize)) return 0;
    return g.roster[static_cast<size_t>(a / static_cast<int64_t>(ability::kMemberSize))]
                   [static_cast<size_t>(a % static_cast<int64_t>(ability::kMemberSize))];
}
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
int16_t RosterS16(const GameState &g, int64_t member, int64_t off) {
    return static_cast<int16_t>(RosterByte(g, member, off) | RosterByte(g, member, off + 1) << 8);
}
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
uint32_t RosterU32(const GameState &g, int64_t member, int64_t off) {
    uint32_t v = 0;
    for (int i = 3; i >= 0; --i) v = v << 8 | RosterByte(g, member, off + i);
    return v;
}

// PARITY: GLUE-ADAPTER an address or a record of the original's memory
const uint8_t *Rec(const std::vector<uint8_t> &t, size_t stride, int64_t i) {
    static const std::array<uint8_t, 0x98> kZero{};
    if (i < 0 || static_cast<size_t>(i + 1) * stride > t.size()) return kZero.data();
    return t.data() + static_cast<size_t>(i) * stride;
}
// PARITY: GLUE-ADAPTER an address or a record of the original's memory
const uint8_t *Passive(const GameState &g, int64_t i) { return Rec(g.t->passive, 0x30, i); }
// PARITY: GLUE-ADAPTER an address or a record of the original's memory
const uint8_t *ItemRec(const GameState &g, int64_t i) { return Rec(g.t->items, 0x60, i); }
// PARITY: GLUE-ADAPTER an address or a record of the original's memory
const uint8_t *Enemy(const GameState &g, int32_t i) { return ability::EnemyRecord(*g.t, i); }

// In-image byte / word stores (the original's out-of-range indices would hit
// neighbouring memory; no game data reaches them).
// PARITY: GLUE-ADAPTER a bounds-checked store into the original's memory
void ActW32(uint8_t *act, int64_t off, uint32_t v) {
    if (off >= 0 && off + 4 <= static_cast<int64_t>(kActSize)) W32(act + off, v);
}
// PARITY: GLUE-ADAPTER a bounds-checked store into the original's memory
void ActW8(uint8_t *act, int64_t off, uint8_t v) {
    if (off >= 0 && off < static_cast<int64_t>(kActSize)) act[off] = v;
}
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
int32_t ActS32(const uint8_t *act, int64_t off) {
    return off >= 0 && off + 4 <= static_cast<int64_t>(kActSize) ? S32(act + off) : 0;
}

// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
int32_t SelCount(const GameState &g) { return S32(g.select_list.data()); }
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
int32_t SelItem(const GameState &g, int64_t i) {
    return i >= 0 && i < 0x80 ? S32(g.select_list.data() + 4 + 4 * i) : 0;
}

// PARITY: GLUE-ADAPTER an address or a record of the original's memory
const MemberImage &MemberOf(Hooks &h, const uint8_t *act) {
    const MemberImage *m = h.Member(U64(act + 8));
    return m ? *m : kZeroMember;
}

// The party-passive sums AddEnemyDropData @ 0x39c560..0x39c5e4 and
// BattleScaduleWin @ 0x3909d8..0x390a60 both build: over the party slots,
// present (+0), party side (+0x14 == 0), not KO / stone (+0xb4 & 0xc0),
// +0x7e18 += MEMBER_STATUS +0x164 (EXP %), +0x7e1c += +0x160 (gil %),
// +0x7e20 += +0x168 (JP %), +0x7e24 += +0x16c (drop rate %), +0x7e28 +=
// +0x170 (rare drop %). Returns the gil and drop sums as the callers keep them in registers.
struct Sums {
    int32_t gil = 0, drop = 0;
};
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
Sums PartyPassiveSums(Battle &bt) {
    Sums s;
    int32_t e = 0, j = 0, r = 0;
    for (int64_t i = 0; i < bt.party_slots; ++i) {
        const uint8_t *a = bt.Act(static_cast<int>(i));
        if (!a[0] || S32(a + 0x14) != 0 || (a[0xb4] & 0xc0)) continue;
        const MemberImage &m = MemberOf(*bt.h, a);
        e += S32(&m[0x164]);
        W32(&bt.b[0x7e18], static_cast<uint32_t>(e));
        s.gil += S32(&m[0x160]);
        W32(&bt.b[0x7e1c], static_cast<uint32_t>(s.gil));
        j += S32(&m[0x168]);
        W32(&bt.b[0x7e20], static_cast<uint32_t>(j));
        s.drop += S32(&m[0x16c]);
        W32(&bt.b[0x7e24], static_cast<uint32_t>(s.drop));
        r += S32(&m[0x170]);
        W32(&bt.b[0x7e28], static_cast<uint32_t>(r));
    }
    return s;
}

// PARITY: GLUE-ADAPTER an address or a record of the original's memory
uint64_t SelfPtr(const Battle &bt, const uint8_t *act);  // (below, Milestone 39)

}  // namespace

// SetBtlEnemyModel / SetBtlPlayerModel (VERIFIED, emu_btlmodel) through Hooks::ExecCalleeOverride 20 / 21:
// the harnesses that stub them in the original skip them here too.
// PARITY: GLUE-ADAPTER the harness switch for SetBtlEnemyModel (Milestone 65)
void CallSetBtlEnemyModel(Battle &bt, uint8_t *act, int32_t image, int32_t pal, bool swap) {
    if (!bt.h->ExecCalleeOverride(20, act, image, pal, swap ? 1u : 0u)) SetBtlEnemyModel(bt, act, image, pal, swap);
}
// PARITY: GLUE-ADAPTER the harness switch for SetBtlPlayerModel (Milestone 65)
void CallSetBtlPlayerModel(Battle &bt, uint8_t *act) {
    if (!bt.h->ExecCalleeOverride(21, act, 0, 0, 0)) SetBtlPlayerModel(bt, act);
}

// PARITY: GLUE-ADAPTER pointer -> actor index
int Battle::ActorOf(uint64_t ptr) const {
    if (ptr < base + kActBase) return -1;
    const uint64_t d = ptr - base - kActBase;
    if (d % kActSize || d / kActSize >= static_cast<uint64_t>(kActors)) return -1;
    return static_cast<int>(d / kActSize);
}

// BattleClass::SetBtlPlayerAbility(BTLACT &) @ 0x38bb80..0x38be24: the
// member's battle command list. Normal path: +0x2b4 = the ids 1..0x3f (and
// negative ones) of MEMBER_STATUS +0x414 (count +0x412), +0x3b4[id] = 1 when
// bit i of +0xac is clear, +0x2b0 the count. With +0xc0 bit 30 (a status the
// magic code sets) the list is four random abilities from
// CreateMemberSelectAbilityList (picked once: bit 29 keeps them), then 3
// (Defend) and 4 (Change).
// PARITY: VERIFIED BattleClass::SetBtlPlayerAbility @ 0x38bb80; emu_btlcmd
void SetBtlPlayerAbility(GameState &g, Hooks &h, uint8_t *a) {
    const int32_t member = S32(a + 0x10);
    if (member < 0) return;
    for (size_t i = 0; i < 64; ++i) W32(a + 0x2b4 + 4 * i, 0xffffffffu);
    std::memset(a + 0x3b4, 0, 64);
    const uint32_t flags = U32(a + 0xc0);
    if (!(flags & (1u << 30))) {
        W32(a + 0x2b0, 0);
        const int32_t n = RosterS16(g, member, 0x412);
        if (n < 1) return;
        int32_t out = 0;  // w12
        for (uint64_t i = 0; i < static_cast<uint16_t>(n); ++i) {
            const int32_t id = RosterS16(g, member, 0x414 + 2 * static_cast<int64_t>(i));
            if (id == 0 || id > 0x3f) continue;
            ActW32(a, 0x2b4 + 4 * static_cast<int64_t>(out), static_cast<uint32_t>(id));
            const uint32_t bits = RosterU32(g, member, 0xac) >> (i & 31);
            const int32_t count = S32(a + 0x2b0) + 1;
            W32(a + 0x2b0, static_cast<uint32_t>(count));
            ActW8(a, 0x3b4 + static_cast<int64_t>(id), (bits & 1) ? 0 : 1);
            out = count;
        }
        return;
    }
    int32_t w8;
    if (!(flags & (1u << 29))) {
        MemberImage self{};
        for (size_t k = 0; k < ability::kMemberSize; ++k)
            self[k] = RosterByte(g, member, static_cast<int64_t>(k));
        ability::CreateMemberSelectAbilityList(g, self, true);
        W32(a + 0x3f4, 0);
        W64(a + 0x3f8, ~0ull);
        W64(a + 0x400, ~0ull);
        const int32_t n = std::min(SelCount(g), 4);
        if (n >= 1) {
            for (int64_t j = 0; j != n; ++j) {
                int32_t r = 0, id = 0;
                do {
                    r = h.Rand(SelCount(g));
                    id = SelItem(g, r);
                } while (id < 1);
                const uint8_t grp = Passive(g, id)[0x16];
                const int32_t cnt = S32(a + 0x3f4);
                W32(a + 0x3f8 + 4 * j, static_cast<uint32_t>(id));
                W32(a + 0x3f4, static_cast<uint32_t>(cnt + 1));
                ActW32(a, 0x2b4 + 4 * static_cast<int64_t>(cnt), grp);
                a[0x3b4 + grp] = 1;
                if (r >= 0 && r < 0x80) W32(g.select_list.data() + 4 + 4 * static_cast<size_t>(r), 0xffffffffu);
            }
        }
        W32(a + 0xc0, U32(a + 0xc0) | 0x20000000u);
        w8 = S32(a + 0x3f4);
    } else {
        w8 = S32(a + 0x3f4);
        if (w8 >= 1) {
            for (int64_t j = 0; j < S32(a + 0x3f4); ++j) {
                const uint8_t grp = Passive(g, ActS32(a, 0x3f8 + 4 * j))[0x16];
                ActW32(a, 0x2b4 + 4 * j, grp);
                a[0x3b4 + grp] = 1;
            }
            w8 = S32(a + 0x3f4);
        }
    }
    ActW32(a, 0x2b4 + 4 * static_cast<int64_t>(w8), 3);
    a[0x3b7] = 1;
    a[0x3b8] = 1;
    ActW32(a, 0x2b4 + 4 * (static_cast<int64_t>(S32(a + 0x3f4)) + 1), 4);
    W32(a + 0x2b0, U32(a + 0x3f4));
}

// BattleClass::CheckEquipFlag(BTLACT &, int) @ 0x39cfa4..0x39d10c: a present
// party actor whose equipment (MEMBER_STATUS +0x4e..+0x56, ids >= 1) has an
// item flag (+0x26) in `flag`.
// PARITY: VERIFIED BattleClass::CheckEquipFlag @ 0x39cfa4; emu_btlcmd (through IsAtkRangeBack)
bool CheckEquipFlag(const GameState &g, const uint8_t *a, uint32_t flag) {
    if (!a[0] || S32(a + 0x14) != 0) return false;
    const int64_t member = S32(a + 0x10);
    for (int64_t off = 0x4e; off <= 0x56; off += 2) {
        const int32_t id = RosterS16(g, member, off);
        if (id >= 1 && (U16(ItemRec(g, static_cast<uint16_t>(id)) + 0x26) & flag)) return true;
    }
    return false;
}

// BattleClass::IsAtkRangeBack(BTLACT &) @ 0x39e98c..0x39eac0. False (the rows
// do not matter) for: +0xbd bit 5, +0xb9 & 0x84, equipment flag 0x2000; for a
// party actor also a long-range item (+0x26 bit 5) in the action (+0x174 !=
// -1: item +0x17c) or in the hands (+0x164 / +0x168 with +0x16c / +0x170 > 0;
// dual wield +0x15c needs both), and the passive bit MEMBER_STATUS +0x12c bit 4.
// PARITY: VERIFIED BattleClass::IsAtkRangeBack @ 0x39e98c; emu_btlcmd
bool IsAtkRangeBack(const GameState &g, Hooks &h, const uint8_t *a) {
    const auto generic = [&]() {
        if (a[0xbd] & 0x20) return false;
        if (a[0xb9] & 0x84) return false;
        return !CheckEquipFlag(g, a, 0x2000);
    };
    const auto long_range = [&](int32_t id) { return (U16(ItemRec(g, static_cast<uint32_t>(id)) + 0x26) >> 5) & 1; };
    if (S32(a + 0x14) != 0) return generic();
    if (S32(a + 0x174) != -1) {
        const int32_t id = S32(a + 0x17c);
        if (id != 0 && long_range(id)) return false;
    } else {
        int32_t r = 0;
        if (S32(a + 0x164) >= 1 && S32(a + 0x16c) >= 1) r = long_range(S32(a + 0x164));
        bool dual;
        if (S32(a + 0x168) >= 1 && S32(a + 0x170) > 0) {
            r += long_range(S32(a + 0x168));
            dual = a[0x15c] != 0;
            if (dual && r == 2) return false;
        } else {
            dual = a[0x15c] != 0;
        }
        if (!dual && r) return false;
    }
    if (MemberOf(h, a)[0x12c] & 0x10) return false;
    return generic();
}

// BattleClass::CheckCounter() @ 0x38ed3c..0x38f0ec.
// PARITY: VERIFIED BattleClass::CheckCounter @ 0x38ed3c; emu_btlcmd (StartBattleScript neutral)
bool CheckCounter(Battle &bt) {
    uint8_t *B = bt.b.data();
    W32(B + 0x7df0, U32(B + 0x7df0) & ~1u);
    for (int i = 0; i < kActors; ++i) {
        uint8_t *a = bt.Act(i);
        if (!a[0]) continue;
        const uint32_t w = U32(a + 0xbc);
        if (!(w & (1u << 24))) continue;
        W32(a + 0xa8, 100);
        W32(a + 0xbc, w & ~(1u << 24));
    }
    bool ret = true;  // w21
    for (int i = 0; i < kActors; ++i) {
        uint8_t *a = bt.Act(i);
        const auto next = [&]() {
            W32(a + 0x1a4, 0);
            ret = i < 12;
        };
        if (!a[0]) { next(); continue; }
        const uint32_t w = U32(a + 0xbc);
        if (!(w & (1u << 23))) { next(); continue; }
        W32(a + 0xbc, w & ~(1u << 23));
        if (B[0x7df0] & 1) { next(); continue; }
        const uint32_t b4 = U32(a + 0xb4);
        if (b4 & 0x1cc0) { next(); continue; }
        const uint32_t b8 = U32(a + 0xb8);
        if (!(b8 & 0x10000) && ((b4 >> 9) & 1)) { next(); continue; }
        if ((b8 & 0x10002) == 2) { next(); continue; }
        uint64_t p = U64(a + 0x4f0);
        if (!p) { next(); continue; }
        int k = bt.ActorOf(p);
        const uint8_t *att = k >= 0 ? bt.Act(k) : kZeroAct.data();
        if (S32(a + 0x14) == S32(att + 0x14)) { next(); continue; }
        if (bt.h->StartBattleScript(i)) {
            W32(a + 0xbc, U32(a + 0xbc) | 0x1000000u);
            W32(B + 0x7df0, U32(B + 0x7df0) | 0x201u);
            if (bt.h->BattleScriptExec()) return ret;
            next();
            continue;
        }
        if (S32(a + 0x14) != 0) { next(); continue; }
        if (!(a[0x1a4] & 1)) { next(); continue; }
        const MemberImage &m = MemberOf(*bt.h, a);
        if (S32(&m[0x13c]) < 1) { next(); continue; }
        const int r = bt.h->Rand(100);
        if (r >= S32(&m[0x13c])) { next(); continue; }
        p = U64(a + 0x4f0);
        if (!p) { next(); continue; }
        k = bt.ActorOf(p);
        att = k >= 0 ? bt.Act(k) : kZeroAct.data();
        if (att[0xb4] & 0xc0) { next(); continue; }
        W64(a + 0x448, p);
        W32(B + 0x7df0, U32(B + 0x7df0) | 0x201u);
        W32(a + 0x434, S32(att + 0x14) == 1 ? 4u : 0u);
        W64(a + 0x418, 1);  // rodata 0x6f650 = {1, 0}
        W32(a + 0x420, 1);
        W32(a + 0xbc, U32(a + 0xbc) | 0x1000000u);
        W32(a + 0x468, 0);
        W32(a + 0xa8, 0x32);
        SetStartAction(bt, a, 10, false);  // VERIFIED (emu_btlact op 11; run for real in emu_btlcmd)
        bt.h->SetStartAction(i, 10, false);  // the port's flow is told
        const std::string msg = bt.h->SystemMessage(0x13a);  // 314 "Counter"
        const size_t n = std::min<size_t>(msg.size(), 0xff);
        std::memcpy(B + 0x7c6d, msg.data(), n);
        B[0x7c6d + n] = 0;
        B[0x7c6c] = 1;
        W64(B + 0x7d70, ~0ull);
        return ret;
    }
    for (int i = 0; i < kActors; ++i)
        if (bt.Act(i)[0]) W32(bt.Act(i) + 0x1a4, 0);
    W32(B + 0x7df0, U32(B + 0x7df0) & ~0x201u);
    return ret;
}

// PARITY: VERIFIED BattleClass::InitDropData @ 0x39c920; emu_btlcmd
void InitDropData(Battle &bt) {
    std::memset(&bt.b[0x7e04], 0, 0xc);
    std::memset(&bt.b[0x7e2c], 0, 0x54);
}

// PARITY: VERIFIED BattleClass::AddDropExp @ 0x39c950; emu_btlcmd
void AddDropExp(Battle &bt, int32_t v) {
    const int32_t x = MulDiv100(bt.g->drop_rate[0], v) + S32(&bt.b[kDropExp]);
    W32(&bt.b[kDropExp], static_cast<uint32_t>(std::min(x, 9999999)));
}
// PARITY: VERIFIED BattleClass::AddDropGil @ 0x39c9ac; emu_btlcmd
void AddDropGil(Battle &bt, int32_t v) {
    const int32_t x = MulDiv100(bt.g->drop_rate[1], v) + S32(&bt.b[kDropGil]);
    W32(&bt.b[kDropGil], static_cast<uint32_t>(std::min(x, 9999999)));
}
// PARITY: VERIFIED BattleClass::AddDropAP @ 0x39ca08; emu_btlcmd
void AddDropAP(Battle &bt, int32_t v) {
    const int32_t x = MulDiv100(bt.g->drop_rate[2], v) + S32(&bt.b[kDropAp]);
    W32(&bt.b[kDropAp], static_cast<uint32_t>(std::min(x, 999)));
}

// BattleClass::AddDropItem(int) @ 0x39ca60..0x39cbbc: up to 10 distinct items
// (+0x7e30 ids, +0x7e58 counts, +0x7e2c how many).
// PARITY: VERIFIED BattleClass::AddDropItem @ 0x39ca60; emu_btlcmd
void AddDropItem(Battle &bt, int32_t item) {
    if (item < 1) return;
    uint8_t *B = bt.b.data();
    const int32_t n = S32(B + kDropItemCount);
    const auto append = [&](size_t k) {
        W32(B + kDropItems + 4 * k, static_cast<uint32_t>(item));
        W32(B + kDropItemNums + 4 * k, U32(B + kDropItemNums + 4 * k) + 1);
        W32(B + kDropItemCount, static_cast<uint32_t>(n + 1));
    };
    const auto found = [&](size_t k) { W32(B + kDropItemNums + 4 * k, U32(B + kDropItemNums + 4 * k) + 1); };
    for (size_t k = 0; k < 10; ++k) {
        if (n == static_cast<int32_t>(k)) return append(k);
        if (S32(B + kDropItems + 4 * k) == item) return found(k);
    }
}

// BattleClass::AddEnemyDropData(BTLACT &) @ 0x39c4f8..0x39c794: a defeated
// enemy's EXP / gil / AP (GetEnemyData +0x10 / +0x14 / +0x18 scaled by
// GameClass+0x169d4.. %) and its item drop: Rand(0xff00) against
// (+0x3c << 8) * (100 + drop %) / 100, then Rand(weights + 1) picks +0x40
// (weight +0x3d) or +0x42 (weight +0x3e, raised by the rare drop %).
// PARITY: VERIFIED BattleClass::AddEnemyDropData @ 0x39c4f8; emu_btlcmd
void AddEnemyDropData(Battle &bt, const uint8_t *a) {
    if (S32(a + 0x14) != 1) return;
    uint8_t *B = bt.b.data();
    const uint8_t *e = Enemy(*bt.g, S32(a + 0x10));
    std::memset(B + 0x7e18, 0, 0x14);
    const Sums s = PartyPassiveSums(bt);
    const int32_t exp = MulDiv100(bt.g->drop_rate[0], S32(e + 0x10)) + S32(B + kDropExp);
    const int32_t gil = MulDiv100(bt.g->drop_rate[1], S32(e + 0x14)) + S32(B + kDropGil);
    const int32_t ap = MulDiv100(bt.g->drop_rate[2], e[0x18]) + S32(B + kDropAp);
    W32(B + kDropExp, static_cast<uint32_t>(std::min(exp, 9999999)));
    W32(B + kDropGil, static_cast<uint32_t>(std::min(gil, 9999999)));
    W32(B + kDropAp, static_cast<uint32_t>(std::min(ap, 999)));
    if (!e[0x3c]) return;
    const int32_t rate = static_cast<int32_t>(e[0x3c]) << 8;
    const int32_t chance = MulDiv100(s.drop, rate) + rate;
    if (chance < bt.h->Rand(0xff00)) return;
    int32_t total = e[0x3d] + e[0x3e];
    const int32_t rare = S32(B + 0x7e28);
    if (rare >= 1) total += MulDiv100(rare, e[0x3e]);
    const int32_t r = bt.h->Rand(total + 1);
    int32_t d = r - e[0x3d];
    if (d <= 0) return AddDropItem(bt, S16(e + 0x40));
    d -= e[0x3e];
    if (S32(B + 0x7e28) >= 1)
        d += -(static_cast<int32_t>(static_cast<uint32_t>(S32(B + 0x7e28)) * static_cast<uint32_t>(e[0x3e])) / 100);
    if (d < 1) AddDropItem(bt, S16(e + 0x42));
}

// BattleClass::BattleScaduleWin() state 1 (jump table 0x3183da) @ 0x390760..0x391088.
// The victory models' anime 14 (BattleClass+0x6e7b set) is drawing work and
// not modelled.
// PARITY: VERIFIED BattleClass::BattleScaduleWin state 1 @ 0x390760; emu_btlcmd
void WinRewardStep(Battle &bt) {
    uint8_t *B = bt.b.data();
    std::memset(B + 0x7e18, 0, 0x14);
    int32_t gil_pct = 0;
    if (bt.party_slots >= 1) gil_pct = PartyPassiveSums(bt).gil;
    const int32_t gil = S32(B + kDropGil);
    if (gil >= 1) {
        const int32_t v = MulDiv100(gil_pct, gil) + gil;
        W32(B + kDropGil, static_cast<uint32_t>(v));
        ability::AddMoney(*bt.g, v);
    } else {
        W32(B + kDropGil, 0);
    }
    const auto alive = [&](int i) {
        const uint8_t *a = bt.Act(i);
        return a[0] && !(a[0xb4] & 0xc0);
    };
    const int32_t exp = S32(B + kDropExp);
    if (exp >= 1) {
        const int32_t v = MulDiv100(S32(B + 0x7e18), exp) + exp;
        W32(B + kDropExp, static_cast<uint32_t>(v));
        if (bt.party_slots >= 1) {
            int32_t n = 0;
            for (int i = 0; i < bt.party_slots; ++i) n += alive(i) ? 1 : 0;
            if (n >= 1) {
                const int32_t share = v / n;
                W32(B + kDropExp, static_cast<uint32_t>(share > 1 ? share : 1));
            }
        }
    } else {
        W32(B + kDropExp, 0);
    }
    // JP (0x390e2c..0x391000): only once a member can still gain job levels.
    bool any;
    int learner = -1;
    for (int i = 0; i < bt.party_slots && learner < 0; ++i)
        if (alive(i) && ability::IsMemberAddApEnable(*bt.g, MemberOf(*bt.h, bt.Act(i)))) learner = i;
    const int32_t jp = S32(B + kDropAp);
    if (learner >= 0 && jp >= 1) {
        const int32_t v = MulDiv100(S32(B + 0x7e20), jp) + jp;
        W32(B + kDropAp, static_cast<uint32_t>(v));
        any = S32(B + kDropGil) > 0 || S32(B + kDropExp) > 0 || v > 0;
    } else {
        W32(B + kDropAp, 0);  // 0x391004
        any = S32(B + kDropGil) > 0 || S32(B + kDropExp) >= 1;
    }
    if (any) {
        W32(B + kWinState, 2);  // 0x391084
        return;
    }
    // 0x391020: nothing gained.
    const int32_t items = S32(B + kDropItemCount);
    const uint32_t w8 = items > 0 ? 8u : 0x10u;
    if (!(B[0x7ded] & 8)) {
        const uint32_t w9 = items > 0 ? 0x80u : 0xffu;
        const uint32_t a8 = U32(B + 0xa8);
        W32(B + 0xbc, w8);
        W32(B + 0xc0, w8);
        W32(B + 0xb4, 0);
        W32(B + 0xb8, w9);
        W64(B + 0xac, 0x000000ff000000ffull);
        W32(B + 0xa8, (a8 & ~0xfu) | 3u);
        W32(B + 0x7df4, U32(B + 0x7df4) | 0x20u);
    }
    W32(B + kWinState, 0x12c);
}


// PARITY: VERIFIED GameClass::CalcParamLimitAdjust @ 0x3e6718; emu_btlact
int32_t CalcParamLimitAdjust(int32_t v) {
    return v < 100 ? v : static_cast<int32_t>((static_cast<uint32_t>(v) - 100u) / 2u + 100u);
}

// PARITY: VERIFIED BattleClass::SetMemberStatus @ 0x396040..0x3961a8; emu_btlact
void SetMemberStatus(Battle &bt, uint8_t *act, int32_t member) {
    static const MemberImage kZero{};
    const MemberImage &m =
        member >= 0 && member < ability::kRosterSize ? bt.g->roster[static_cast<size_t>(member)] : kZero;
    W64(act + 0x8, bt.roster_base + static_cast<uint64_t>(static_cast<int64_t>(member) * static_cast<int64_t>(ability::kMemberSize)));
    W32(act + 0x28, static_cast<uint32_t>(static_cast<int8_t>(m[0x114]) + 1));
    W32(act + 0x2c, U32(&m[0x1f0]));
    W32(act + 0x34, U32(&m[0x1f4]));
    W32(act + 0x3c, static_cast<uint32_t>(CalcParamLimitAdjust(S32(&m[0x1f8]))));
    W32(act + 0x40, static_cast<uint32_t>(CalcParamLimitAdjust(S32(&m[0x200]))));
    W32(act + 0x44, static_cast<uint32_t>(CalcParamLimitAdjust(S32(&m[0x204]))));
    W32(act + 0x48, static_cast<uint32_t>(CalcParamLimitAdjust(S32(&m[0x208]))));
    W32(act + 0x4c, U32(&m[0x20c]));
    W32(act + 0x54, U32(&m[0x210]));
    W32(act + 0x58, U32(&m[0x214]));
    W32(act + 0x5c, U32(&m[0x218]));
    W32(act + 0x60, U32(&m[0x21c]));
    W32(act + 0x64, U32(&m[0x220]));
    W32(act + 0x68, static_cast<uint32_t>(CalcParamLimitAdjust(S32(&m[0x1fc]))));
    for (size_t k = 0; k < 8; ++k)  // sshll: the s16 words +0x244..+0x253 widened
        W32(act + 0x6c + 4 * k, static_cast<uint32_t>(static_cast<int32_t>(S16(&m[0x244 + 2 * k]))));
    std::memcpy(act + 0x8c, &m[0x254], 8);
    W32(act + 0x94, U32(&m[0x25c]));
    W32(act + 0x98, 0);
    W32(act + 0x9c, U32(&m[0x260]));
}

// PARITY: VERIFIED BattleClass::SetBtlEquipParam @ 0x3961ac..0x3962fc; emu_btlact
void SetBtlEquipParam(Battle &bt, uint8_t *act) {
    const int32_t id = S32(act + 0x10);
    int32_t h0, h1;
    if (S32(act + 0x14) != 0) {  // GetEnemyData(id) +0x4a / +0x4c
        const uint8_t *e = Enemy(*bt.g, id);
        h0 = S16(e + 0x4a);
        h1 = S16(e + 0x4c);
    } else {
        h0 = RosterS16(*bt.g, id, 0x4e);
        h1 = RosterS16(*bt.g, id, 0x50);
    }
    W32(act + 0x170, 0);
    W32(act + 0x16c, 0);
    W32(act + 0x164, static_cast<uint32_t>(h0));
    W32(act + 0x168, static_cast<uint32_t>(h1));
    // GetItemData @ 0x3e78a0; a weapon is item kind 1..15 (sub #0x10 / cmn #0xf).
    const auto weapon = [&bt](int32_t i) -> const uint8_t * {
        const uint8_t *it = ItemRec(*bt.g, static_cast<uint32_t>(i) < 0x280u ? i : -1);
        // cmn w8, #0xf sets C when (kind - 0x10) + 0xf wraps: kinds 1..15.
        return static_cast<uint32_t>(it[0x10] - 0x10) + 0xfu < 0xfu ? it : nullptr;
    };
    const uint8_t *w0 = weapon(h0);
    const uint8_t *w1 = weapon(S32(act + 0x168));
    W32(act + 0x160, 0);
    if (!w0 && !w1) {
        uint32_t mask = 1;
        if (S32(act + 0x14) == 0) {
            const MemberImage *m = bt.h->Member(U64(act + 0x8));
            mask = 1u << ((m ? (*m)[0x33] : 0) & 31);
        }
        act[0x15c] = 0;
        W32(act + 0x160, mask);
        return;
    }
    act[0x15c] = (w0 && w1) ? 1 : 0;
    if (w0) {
        W32(act + 0x16c, w0[0x10]);
        W32(act + 0x160, 1);
        if (!w1) return;
        W32(act + 0x170, w1[0x10]);
        W32(act + 0x160, 3);
        return;
    }
    W32(act + 0x170, w1[0x10]);
    W32(act + 0x160, 2);
}

// PARITY: VERIFIED BattleClass::CalcMyTimer @ 0x38a830..0x38a904; emu_btlact
int32_t CalcMyTimer(const Battle &bt, const uint8_t *act) {
    int32_t agi = S32(act + 0x68);
    const uint32_t b8 = U32(act + 0xb8), c0 = U32(act + 0xc0);
    const uint32_t haste = b8 & 0x4000000u;
    const int32_t t250 = (b8 & 0x4000000u) ? S32(act + 0x250) : 0;
    const int32_t t208 = (c0 & 4u) ? S32(act + 0x208) : 0;
    const int32_t n = (c0 & 4u) == 0 ? (haste ? 1 : 0) : (haste ? 2 : 1);
    int32_t pct = static_cast<int32_t>(static_cast<uint32_t>(t208) + static_cast<uint32_t>(t250));
    if (pct >= 1) {
        const int32_t extra = static_cast<uint32_t>(n) > 1u ? 100 - 100 * n : 0;
        pct = static_cast<int32_t>(static_cast<uint32_t>(extra) + static_cast<uint32_t>(pct));
        agi = static_cast<int32_t>(static_cast<uint32_t>(pct) * static_cast<uint32_t>(agi)) / 100;
    }
    const int32_t num = static_cast<int32_t>(U32(bt.b.data() + 0x7de0) * U32(bt.b.data() + 0x7e8c));
    const int32_t d = std::max(1, std::max(0, agi));
    const int32_t q = std::max(1, num / d);
    return std::max(1, static_cast<int32_t>(static_cast<uint32_t>(q) << 4));
}

namespace {
// The pending HP change both AddDamageHP @ 0x39e7f8 and SetNormalPhysicAttack
// @ 0x39f52c..0x39f628 (inline) make: +0xbc |= 0x19 (`neg`) or 0x11, +0xc8
// += delta, then |+0xc8| capped at 9999, or with BattleClass+0x7df2 bit 0
// at 99999 with the part above 9999 halved.
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
void AddPendingHP(const Battle &bt, uint8_t *act, int32_t delta, bool neg) {
    W32(act + 0xbc, U32(act + 0xbc) | (neg ? 0x19u : 0x11u));
    const int32_t v = static_cast<int32_t>(U32(act + 0xc8) + static_cast<uint32_t>(delta));
    W32(act + 0xc8, static_cast<uint32_t>(v));
    const int32_t a = v < 0 ? static_cast<int32_t>(0u - static_cast<uint32_t>(v)) : v;  // MATH_ABS
    const int32_t lo = a < 9999 ? a : 9999;
    int32_t hi = a > 9999 ? static_cast<int32_t>(9999u + (static_cast<uint32_t>(a - 9999) >> 1)) : a;
    hi = hi < 99999 ? hi : 99999;
    const int32_t r = (bt.b[0x7df2] & 1) ? hi : lo;
    W32(act + 0xc8, static_cast<uint32_t>(v < 0 ? -r : r));
}
}  // namespace

// PARITY: VERIFIED BattleClass::AddDamageHP @ 0x39e7f8..0x39e894; emu_btlact
void AddDamageHP(const Battle &bt, uint8_t *act, int32_t dmg) {
    if (!act) return;
    AddPendingHP(bt, act, dmg, dmg < 0);
}

// PARITY: VERIFIED BattleClass::SetBtlPlayerParam @ 0x39ab30..0x39ad44 (data part; palette / object slot PLATFORM; SetBtlPlayerModel VERIFIED in emu_btlmodel); emu_btlact
void SetBtlPlayerParam(Battle &bt, uint8_t *act, int32_t member) {
    if (member < 0) return;
    // Milestone 56: GetObjManager's free-list pop (0x39ab7c..0x39abd8): +0x648 = the object
    // (null when the list is empty), +0 = 1, +0x18 = 0x100 (the list links +8 / +0x10: PLATFORM).
    const uint64_t obj = bt.h->NewObject();
    W64(act + 0x648, obj);
    if (uint8_t *o = bt.Mem(obj, 0x1a)) {
        o[0] = 1;
        o[0x18] = 0;
        o[0x19] = 1;
    }
    W32(act + 0x10, static_cast<uint32_t>(member));
    W32(act + 0x14, 0);
    act[0] = 1;
    if (bt.game_mode == 1) {
        W32(act + 0x640, static_cast<uint32_t>(S32(act + 4) * 50 + 0x6c));
    } else if (bt.game_mode == 0) {
        const int32_t step = bt.party_slots ? 0xd2 / bt.party_slots : 0;
        W32(act + 0x640, static_cast<uint32_t>(step * S32(act + 4) + 0x50));
    }
    if (member < ability::kRosterSize) ability::SetJobStatus(*bt.g, bt.g->roster[static_cast<size_t>(member)], false);
    SetMemberStatus(bt, act, member);
    const MemberImage *mp = member < ability::kRosterSize ? &bt.g->roster[static_cast<size_t>(member)] : nullptr;
    static const MemberImage kZero{};
    const MemberImage &m = mp ? *mp : kZero;
    const int32_t max_hp = S32(act + 0x2c);
    const int32_t hp = S32(&m[0x118]);
    W32(act + 0x140, 0x20);
    W32(act + 0x144, 0x20);
    W32(act + 0x30, static_cast<uint32_t>(hp));
    W32(act + 0x38, U32(&m[0x11c]));
    W32(act + 0x138, 0x10);
    W32(act + 0x14c, 0x20);
    W32(act + 0xa0, U32(&m[0x134]));
    W32(act + 0xb4, U32(&m[0x120]));
    const int32_t eighth = (max_hp < 0 ? max_hp + 7 : max_hp) >> 3;
    W32(act + 0xb8, (U32(act + 0xb8) & ~(1u << 29)) | (hp <= eighth ? 1u << 29 : 0u));
    SetBtlPlayerAbility(*bt.g, *bt.h, act);
    CallSetBtlPlayerModel(bt, act);  // 0x39ace0 (SetStatusPal @ 0x39ad48: presentation)
    if (act[0xb4] & 1) {
        const int32_t t5 = static_cast<int32_t>(static_cast<uint32_t>(CalcMyTimer(bt, act)) * 5u);
        W32(act + 0x1d8, static_cast<uint32_t>((t5 < 0 ? t5 + 3 : t5) >> 2));
    }
    act[0x834] = 1;
    W32(act + 0x838, 0xffffffffu);
    SetBtlEquipParam(bt, act);
}


// ---------------------------------------------------------------------------
// Milestone 33: the physical swing.

namespace {

// PARITY: GLUE-ADAPTER one ARM64 instruction (or its usual sequence) in C++
uint32_t Add(int32_t a, int32_t b) { return static_cast<uint32_t>(a) + static_cast<uint32_t>(b); }
// PARITY: GLUE-ADAPTER one ARM64 instruction (or its usual sequence) in C++
int32_t AddS(int32_t a, int32_t b) { return static_cast<int32_t>(Add(a, b)); }
// PARITY: GLUE-ADAPTER one ARM64 instruction (or its usual sequence) in C++
int32_t SubS(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) - static_cast<uint32_t>(b)); }
// PARITY: GLUE-ADAPTER one ARM64 instruction (or its usual sequence) in C++
int32_t MulS(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) * static_cast<uint32_t>(b)); }
// PARITY: GLUE-ADAPTER one ARM64 instruction (or its usual sequence) in C++
int32_t NegS(int32_t a) { return static_cast<int32_t>(0u - static_cast<uint32_t>(a)); }
// PARITY: GLUE-ADAPTER one ARM64 instruction (or its usual sequence) in C++
int32_t Abs(int32_t a) { return a < 0 ? NegS(a) : a; }  // MATH_ABS @ 0x38067c: cneg mi
// PARITY: GLUE-ADAPTER one ARM64 instruction (or its usual sequence) in C++
int32_t Max(int32_t a, int32_t b) { return a > b ? a : b; }  // MATH_MAX @ 0x380670
// PARITY: GLUE-ADAPTER one ARM64 instruction (or its usual sequence) in C++
int32_t Min(int32_t a, int32_t b) { return a < b ? a : b; }  // MATH_MIN @ 0x380664
// PARITY: GLUE-ADAPTER one ARM64 instruction (or its usual sequence) in C++
int32_t Shl(int32_t a, int n) { return static_cast<int32_t>(static_cast<uint32_t>(a) << n); }
// sdiv: x / 0 = 0, INT_MIN / -1 = INT_MIN.
// PARITY: GLUE-ADAPTER one ARM64 instruction (or its usual sequence) in C++
int32_t SDiv(int32_t a, int32_t b) {
    if (b == 0) return 0;
    if (a == INT32_MIN && b == -1) return a;
    return a / b;
}
// The add-bias-then-asr signed divisions by a power of two (toward zero).
// PARITY: GLUE-ADAPTER one ARM64 instruction (or its usual sequence) in C++
int32_t DivPow2(int32_t a, int n) { return (a < 0 ? AddS(a, (1 << n) - 1) : a) >> n; }

// BattleClass+off as an s32, 0 outside the image (the computed table
// indices below stay inside it for every side value the game stores).
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
int32_t BattleS32(const Battle &bt, int64_t off) {
    return off >= 0 && off + 4 <= static_cast<int64_t>(kBattleSize) ? S32(bt.b.data() + off) : 0;
}

// The status-percentage boost CalcPhysicAttackDmg inlines twice
// (0x39eefc..0x39ef70 STR +0x3c / +0x240, 0x39f0a0..0x39f118 VIT +0x40 /
// +0x244): +0xb8 bit 26 adds `status`, +0xc0 bit 2 adds +0x208; with both
// the extra -100 (count 2).
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
int32_t StatusBoost(const uint8_t *a, size_t val, size_t status) {
    const uint32_t b8 = U32(a + 0xb8), c0 = U32(a + 0xc0);
    int32_t v = S32(a + val);
    const bool haste = (b8 & 0x4000000u) != 0;
    const int32_t t = haste ? S32(a + status) : 0;
    const int32_t pct = AddS((c0 & 4u) ? S32(a + 0x208) : 0, t);
    const int32_t n = (c0 & 4u) == 0 ? (haste ? 1 : 0) : (haste ? 2 : 1);
    if (pct >= 1) {
        const int32_t extra = static_cast<uint32_t>(n) > 1u ? AddS(MulS(n, -100), 100) : 0;
        v = MulDiv100(AddS(extra, pct), v);
    }
    return v;
}

// SetNormalPhysicAttack's MP form of the pending change (0x39f470..0x39f508,
// 0x39f69c..0x39f6c0): +0xbc |= 0x29 (`neg`) or 0x21, +0xd0 += delta, and
// +0xc8 pulled into -9999..9999.
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
void AddPendingMP(uint8_t *act, int32_t delta, bool neg) {
    const int32_t c8 = S32(act + 0xc8);
    W32(act + 0xbc, U32(act + 0xbc) | (neg ? 0x29u : 0x21u));
    W32(act + 0xd0, Add(S32(act + 0xd0), delta));
    if (c8 < -9999)
        W32(act + 0xc8, static_cast<uint32_t>(-9999));
    else if (c8 >= 10000)
        W32(act + 0xc8, 9999u);
}

// PARITY: GLUE-ADAPTER an address or a record of the original's memory
const uint8_t *MemberBytes(const Battle &bt, const uint8_t *act) { return MemberOf(*bt.h, act).data(); }

}  // namespace

// BTLACT::Init stores (derived store for store from 0x3ad3ac..0x3ad59c; the
// pre-indexed `str q0, [x19, #0xc8]!` makes x19 = this + 0xc8 for the rest).
// PARITY: VERIFIED BTLACT::Init @ 0x3ad380..0x3ad5a8 (data stores; MtxAnmCtrl::Initialize PLATFORM); emu_btlact
void InitAct(uint8_t *a) {
    const auto zero = [a](size_t from, size_t to) { std::memset(a + from, 0, to - from); };
    const auto ones = [a](size_t from, size_t to) { std::memset(a + from, 0xff, to - from); };
    a[0] = 0;
    zero(0x18, 0xc4);
    W32(a + 0x18, 0xffffffffu);
    W32(a + 0xa8, 100);  // damage taken %
    zero(0xc8, 0x155);
    // q (100, 32, 32, 100) at +0x13c, d (32, 100) at +0x14c.
    W32(a + 0x13c, 100);
    W32(a + 0x140, 0x20);
    W32(a + 0x144, 0x20);
    W32(a + 0x148, 100);
    W32(a + 0x14c, 0x20);
    W32(a + 0x150, 100);
    zero(0x158, 0x15d);
    // q (-1, -1, 0, 0) at +0x164, -1 at +0x160.
    ones(0x160, 0x16c);
    zero(0x16c, 0x174);
    zero(0x178, 0x2b0);
    ones(0x2b4, 0x3b4);  // the 64 command ids
    zero(0x3b4, 0x3f8);
    ones(0x3f8, 0x408);
    zero(0x408, 0x444);
    zero(0x448, 0x48c);
    ones(0x46c, 0x474);
    zero(0x490, 0x4c0);
    zero(0x4d0, 0x4d4);
    zero(0x4d8, 0x4e0);
    zero(0x4e8, 0x500);
    ones(0x4f8, 0x500);
    a[0x504] = 0;  // strh 0x100
    a[0x505] = 1;
    a[0x506] = 0;
    zero(0x508, 0x60c);
    zero(0x610, 0x633);
    ones(0x620, 0x628);
    // x 0x0001010100000000 at +0x628, strh 1 at +0x630.
    a[0x62c] = a[0x62d] = a[0x62e] = 1;
    a[0x630] = 1;
    zero(0x634, 0x650);
    // MtxAnmCtrl::Initialize(+0x650), (+0x740): InitAct(Battle &, ...) below.
    a[0x834] = 0;
    zero(0x838, 0x83e);
}

// PARITY: VERIFIED BTLACT::Init @ 0x3ad380..0x3ad5a8 whole: the stores (InitAct above) and its two
// MtxAnmCtrl::Initialize calls (0x3ad588 this + 0x650, 0x3ad590 this + 0x740); emu_btlact + emu_ticks
void InitAct(Battle &bt, uint8_t *a) {
    InitAct(a);
    if (!bt.h) return;
    bt.h->AnmInitialize(SelfPtr(bt, a) + 0x650);
    bt.h->AnmInitialize(SelfPtr(bt, a) + 0x740);
}

// PARITY: VERIFIED BattleClass::CalcPhysicAttackDmg @ 0x39eb9c..0x39f150 (BTLACT images); emu_btlact
int32_t CalcPhysicAttackDmg(Battle &bt, uint8_t *src, uint8_t *dst, int32_t power) {
    if (bt.phys_probe) bt.phys_probe(bt, src, dst, power);  // observer only (FFD_DUMP_PHYS)
    if (src[0x631]) return SubS(S32(dst + 0x30), 1);  // the last-stand form
    if (src[0x154]) return S32(src + 0x158);           // a fixed amount
    int32_t w24, w21;
    if (S32(src + 0x14) != 0) {  // 0x39ebf4: a monster
        const int32_t idx = AddS(MulS(S32(src + 0x14), 6), 3);
        const int32_t atk = S32(src + 0x4c);
        w24 = Max(0, AddS(MulDiv100(BattleS32(bt, 0x11c + 4 * static_cast<int64_t>(idx)), atk), atk));
        w21 = Shl(S32(src + 0x50), 6);
    } else {  // 0x39eecc: a party member
        const int32_t lv = S32(src + 0x28);
        w21 = Max(0, AddS(MulDiv100(BattleS32(bt, 0x11c), lv), lv));
        const int32_t str = StatusBoost(src, 0x3c, 0x240);
        const int64_t side = S32(src + 0x14);
        const int32_t w0 = Max(0, AddS(MulDiv100(BattleS32(bt, 0x128 + side * 0x18), str), str));
        w24 = S32(src + 0x4c);
        if (S32(src + 0x14) == 0) {
            const uint8_t *m = MemberBytes(bt, src);
            const int32_t hi = S32(m + 0x1a0);  // ATK + % at full HP
            if (hi >= 1) {
                const int32_t hp_pct = SDiv(MulS(S32(src + 0x30), 100), S32(src + 0x2c));
                w24 = AddS(MulDiv100(hp_pct, MulDiv100(hi, w24)), w24);
            }
            const int32_t lo = S32(m + 0x1a4);  // ATK + % at low HP
            if (lo >= 1) {
                const int32_t hp_pct = SDiv(MulS(S32(src + 0x30), 100), S32(src + 0x2c));
                w24 = AddS(MulDiv100(SubS(100, hp_pct), MulDiv100(lo, w24)), w24);
            }
        }
        w21 = Max(0x40, Shl(AddS(AddS(w0, w21), Shl(w0, 1)), 2));
    }
    if (power >= 1) w21 = MulDiv100(w21, power);
    // 0x39ec64: the weapon element (+0xac, else +0x6c) and killer bits (+0xb0, else +0x80).
    int32_t elem = S32(src + 0xac), killer = S32(src + 0xb0);
    if (!(src[0xc2] & 4) || S32(src + 0x14) == 1) {
        if (elem == 0) elem = S32(src + 0x6c);
        if (killer == 0) killer = S32(src + 0x80);
    }
    const int32_t w22 = ::ffd::game::CalcElementPoint({dst, bt.b.data(), MemberBytes(bt, dst)}, elem, true);
    const int32_t w23 = Abs(w22);
    int32_t w27 = Shl(w24, 6);
    const int32_t w25 = (S32(dst + 0x84) & killer) == 0 ? 0x10 : 0x18;
    const int w26 = (S32(dst + 0x88) & killer) != 0 ? 1 : 0;
    const int32_t bound = Max(0x80, w27 / 20);
    const uint32_t db4 = U32(dst + 0xb4), db8 = U32(dst + 0xb8);
    const bool shield = (db4 & 0x30) == 0;
    const int32_t w11 = shield ? w27 : Shl(w24, 7);
    const int32_t def = (Shl(S32(dst + 0x58), 6) >> ((db4 >> 14) & 1)) >> ((db8 >> 19) & 1);
    w27 = shield ? def : 0;
    const int32_t w8 = MulS(w11, S32(src + 0x140));
    w24 = (w8 < 0 ? static_cast<int32_t>(static_cast<uint32_t>(w8) | 0x1fu) : w8) >> 5;
    const uint32_t c0 = U32(src + 0xc0);
    if (c0 & (1u << 28)) w24 = MulDiv100(S32(src + 0x258), w24);
    if (!(c0 & (1u << 25))) w24 = AddS(bt.h->Rand(bound), w24);
    if (!(src[0xb9] & 0x40)) {  // 0x39ed90: the target's cuts
        w24 = DivPow2(MulS(S32(dst + 0x144), Max(0, SubS(w24, w27))), 5);
        const int32_t p148 = S32(dst + 0x148);
        if (w22 >= 0 || p148 >= 101) w24 = MulDiv100(w24, p148);
        if (S32(dst + 0x14) == 0) {  // 0x39f0a0: VIT' / 256
            const int32_t vit = Max(0, StatusBoost(dst, 0x40, 0x244));
            w24 = DivPow2(MulS(Max(0, SubS(0x100, vit)), w24), 8);
        }
        if (dst[0xc3] & 0x10) w24 = MulDiv100(S32(dst + 0x25c), w24);
    }
    // 0x39edf4
    const int32_t mult = static_cast<int32_t>(static_cast<uint32_t>(w25) >> w26);
    if (src[0xc1] & 4) w24 = MulDiv100(w24, 150);
    const int32_t w9 = DivPow2(MulS(w24, w23), 4);
    const int32_t w2 = DivPow2(MulS(w9, mult), 4);
    int32_t d = ::ffd::game::CalcRevisionDmg({src, bt.b.data(), MemberBytes(bt, src)}, w2, true);
    if (IsAtkRangeBack(*bt.g, *bt.h, src)) {
        d >>= S32(src + 0xa0) == 1 ? 1 : 0;
        d >>= S32(dst + 0xa0) == 1 ? 1 : 0;
    }
    int32_t r = MulS(d >> ((db8 >> 20) & 1), w21) >> 12;
    if (src[0xb4] & 0x20) r = 1;
    r = Max(r, 0);
    return w22 < 0 ? NegS(r) : r;
}

// PARITY: VERIFIED BattleClass::SetNormalPhysicAttack @ 0x39f1fc..0x39f858; emu_btlact
void SetNormalPhysicAttack(Battle &bt, uint8_t *src, uint8_t *dst, bool flag) {
    const auto mark = [](uint8_t *t, uint32_t bits) { W32(t + 0xbc, U32(t + 0xbc) | bits); };
    const uint32_t b8 = U32(dst + 0xb8);
    if (b8 & 0x808u) {
        mark(dst, 2);  // 0x39f228: the miss flag
        return;
    }
    if (b8 & 4u) {  // 0x39f344: +0x1dc misses left
        const int32_t left = S32(dst + 0x1dc);
        W32(dst + 0x1dc, static_cast<uint32_t>(SubS(left, 1)));
        if (!(left > 1)) W32(dst + 0xb8, b8 & 0xfffffffbu);
        mark(dst, 2);
        return;
    }
    const uint32_t sb8 = U32(src + 0xb8);
    if (sb8 & 0x400u) W32(dst + 0x1a4, U32(dst + 0x1a4) | 0x40u);
    const uint32_t sc0 = U32(src + 0xc0);
    if ((sc0 & 0x2000u) && S32(dst + 0xa4) != 0) return mark(dst, 2);
    if ((sc0 & 0x4000u) && (dst[0xb5] & 0x20)) return mark(dst, 2);
    if (!(sb8 & 0x2000u) && !(U32(dst + 0xb4) & 0x02000030u)) {  // 0x39f2a8: the hit roll
        const int32_t eva = S32(dst + 0x5c);
        const int32_t e = (U32(dst + 0xb4) & 4u) ? eva / 2 : eva;
        const int32_t q = AddS(MulS(SubS(S32(src + 0x54), e), 10000), 1480000) / 255;
        const int32_t chance = q >> ((U32(src + 0xb4) >> 2) & 1);
        if (chance < bt.h->Rand(10000)) return mark(dst, 2);
    }
    // 0x39f320: a hit.
    const uint32_t f = U32(dst + 0x1a4);
    W32(dst + 0x1a4, f | 1u);
    if (S32(src + 0x14) == 0)
        W32(dst + 0x1a4, f | 0x81u);
    else if (S32(src + 0x14) == 1)
        W32(dst + 0x1a4, f | 0x101u);
    int32_t w23 = CalcPhysicAttackDmg(bt, src, dst, 100);
    uint32_t c0 = U32(src + 0xc0);
    if ((flag || (c0 & 0x3ffc0u & 0xfffe007fu)) && !(dst[0x84] & 0x80)) w23 = NegS(w23);
    int32_t e9 = S32(src + 0xac);
    if (e9 == 0) e9 = S32(src + 0x6c);
    uint8_t *x24 = nullptr, *x25 = dst;  // x24 the drain receiver, x25 the one hurt
    if ((c0 & 0x1ff80u & 0xffff00ffu) | (static_cast<uint32_t>(e9) & 0x100u)) {
        const bool plain = !(dst[0x84] & 0x80);
        x24 = plain ? src : dst;
        x25 = plain ? dst : src;
        if (c0 & 0x20u) {  // 0x39f3ec: an MP drain takes at most the MP there is
            const int32_t m = Min(Abs(w23), Max(0, AddS(S32(x25 + 0x38), S32(x25 + 0xd4))));
            c0 = U32(src + 0xc0);
            w23 = w23 < 0 ? NegS(m) : m;
        }
    }
    const int32_t w22 = (x25[0xbb] & 1) ? 0 : w23;
    if (c0 & 0x20u) {  // 0x39f46c: MP
        if (x24) AddPendingMP(x24, w22, w22 < 0);
        AddPendingMP(x25, NegS(w22), w22 > 0);
    } else {  // 0x39f434: HP
        int32_t w0, w26;
        if (w22 < 0) {
            w0 = Max(0, Abs(w22));
            w26 = -1;
        } else {
            w0 = Min(Max(0, AddS(S32(x25 + 0x30), S32(x25 + 0xcc))), Abs(w22));
            w26 = 1;
        }
        w23 = MulS(w0, w26);
        if (x24) AddPendingHP(bt, x24, w23, w23 < 0);
        AddPendingHP(bt, x25, NegS(w22), w22 > 0);
        // 0x39f62c: the on-hit passives (not against one's own side).
        if (!(src[0xbf] & 8) && S32(src + 4) != S32(x25 + 4) && S32(src + 0x14) != S32(x25 + 0x14)) {
            if (S32(src + 0x14) == 0 && w23 != 0 && (U32(src + 0xc0) & 0x8000u)) {  // 0x39f768: HP drain
                const int32_t pct = S32(MemberBytes(bt, src) + 0x144);
                if (pct >= 1) {
                    int32_t w2 = MulS(Min(S32(x25 + 0x30), Abs(MulDiv100(pct, w22))), w26);
                    bool call = true;
                    if (x25 == src) {
                        if (x24 == src)
                            call = false;
                        else
                            w2 = NegS(w2);
                    }
                    if (call) AddDamageHP(bt, src, w2);
                }
            }
            if (S32(x25 + 0x14) == 0 && w22 >= 1) {  // 0x39f658: MP on damage taken
                const int32_t pct = S32(MemberBytes(bt, x25) + 0x148);
                if (pct >= 1) {
                    const int32_t mp = Max(1, MulDiv100(pct, w22));
                    AddPendingMP(x25, mp, mp < 0);
                }
            }
        }
    }
    // 0x39f6c4
    if ((dst[0xbc] & 0x10) && (dst[0xb5] & 0xc)) W32(dst + 0xd8, U32(dst + 0xd8) | 0xc00u);
    if (src[0xc1] & 0x10) {  // the weapon's added status
        const uint32_t db4 = U32(dst + 0xb4), st = U32(src + 0x8c);
        if (AddS(S32(dst + 0x30), S32(dst + 0xc8)) >= 1 && !(src[0xbb] & 0x40) && !(db4 & 0xc0u) &&
            !((U32(dst + 0xb8) & 0xc00u) | U32(dst + 0xa4)) && !(U32(dst + 0x94) & st) && !((db4 & st) & 0xfffffeffu)) {
            const int32_t rate = S32(src + 0x90);
            if (rate >= 1 && bt.h->Rand(99) < rate) {
                const uint32_t bc = U32(dst + 0xbc);
                if (S32(dst + 0x14) == 1 || !(bc & 0x300000u)) {
                    const uint32_t s = S32(x25 + 0x14) == 1 ? (st & 0xffffdfffu) : st;
                    W32(dst + 0xbc, bc | 0x81u);
                    W32(dst + 0xe0, s | U32(dst + 0xe0));
                    W32(src + 0xc4, U32(src + 0xc4) | s);
                }
            }
        }
    }
    if (src[0x630]) return;
    mark(x25, 0x20000000u);
    if (x24) mark(x24, 0x20000000u);
}

// PARITY: VERIFIED BattleClass::SetBtlEnemyParam @ 0x39b1ac..0x39b578 (data part in emu_btlact; the animators' Initialize / CopyAnimeData hooks, whole battles in emu_ticks (Milestone 96); SetBtlEnemyModel VERIFIED in emu_btlmodel); emu_btlact
void SetBtlEnemyParam(Battle &bt, uint8_t *a, int32_t monster, int32_t x, int32_t y, int32_t flags) {
    InitAct(bt, a);
    a[0] = 1;
    // Milestone 56: GetObjManager's free-list pop (0x39b1f0..0x39b248), as in SetBtlPlayerParam.
    const uint64_t obj = bt.h->NewObject();
    W64(a + 0x648, obj);
    uint8_t *o = bt.Mem(obj, 0x100);
    if (o) {
        o[0] = 1;
        o[0x18] = 0;
        o[0x19] = 1;
    }
    W32(a + 0x10, static_cast<uint32_t>(monster));
    W32(a + 0x14, 1);
    W32(a + 0x18, static_cast<uint32_t>(monster));
    W32(a + 0x63c, static_cast<uint32_t>(x));  // + the object's offset / 2 (PLATFORM, 0 in the port)
    W32(a + 0x640, static_cast<uint32_t>(y));
    const uint8_t *r = Enemy(*bt.g, monster);  // GameClass::GetEnemyData @ 0x3e7938
    const int32_t hp = S32(r + 0xc);
    W32(a + 0x28, r[8]);
    W32(a + 0x30, static_cast<uint32_t>(hp));
    for (int i = 0; i < 7; ++i) W32(a + 0x4c + 4 * i, r[0x19 + i]);  // ATK, mult, ACC, DEF, EVA, MDEF, MEVA
    W32(a + 0x138, 0x10);
    W32(a + 0x140, 0x20);
    W32(a + 0x144, 0x20);
    W32(a + 0x68, r[0x22]);
    W32(a + 0x14c, 0x20);
    W32(a + 0x148, r[0x20]);
    W32(a + 0x3c, r[8]);
    W32(a + 0x40, r[8]);
    W32(a + 0x150, r[0x21]);
    W32(a + 0x44, r[0x24]);
    W32(a + 0x48, r[0x24]);
    W32(a + 0x2c, static_cast<uint32_t>(hp));
    W32(a + 0x34, static_cast<uint32_t>(DivPow2(hp, 3)));
    W32(a + 0x38, static_cast<uint32_t>(DivPow2(hp, 3)));
    W32(a + 0xa4, r[0x25] & 6u);
    const int32_t range = static_cast<int32_t>(r[0x23]) - static_cast<int32_t>(r[0x22]);
    if (range >= 1) W32(a + 0x68, Add(S32(a + 0x68), bt.h->Rand(range + 1)));
    W32(a + 0x6c, 0);
    W32(a + 0x70, r[0x27]);
    W32(a + 0x74, r[0x28]);
    W32(a + 0x78, r[0x29]);
    W32(a + 0x7c, r[0x2a]);
    W32(a + 0x84, r[0x26]);
    W32(a + 0x88, 0);
    W32(a + 0x8c, static_cast<uint32_t>(static_cast<int32_t>(S16(r + 0x2c))));
    W32(a + 0x80, r[0x26]);
    W32(a + 0x90, r[0x2e]);
    W32(a + 0x94, static_cast<uint32_t>(static_cast<int32_t>(S16(r + 0x30))));
    W32(a + 0x98, U32(r + 0x34));
    W32(a + 0x9c, U32(r + 0x38));
    if (U32(r + 0x38) & 1u) W32(a + 0xb4, U32(a + 0xb4) | 0x2000u);
    if (r[0x25] & 1) W32(a + 0xbc, U32(a + 0xbc) | 0x2000u);
    if (r[0x3f] == 0 || S16(r + 0x44) <= 0) W32(a + 0xc0, U32(a + 0xc0) | 2u);
    if (S32(r + 0x14) <= 0) W32(a + 0xc0, U32(a + 0xc0) | 1u);
    // The model id / palette (s16 +0x46 / s8 +0x48, or 0x42 / 0 with flags
    // bit 1: 0x39b400..0x39b430) for SetBtlEnemyModel; bit 1 also sets +0xb8 bit 16.
    int32_t model = S16(r + 0x46), model_pal = static_cast<int8_t>(r[0x48]);
    if (flags & 2) {
        W32(a + 0xb8, U32(a + 0xb8) | 0x10000u);
        model = 0x42;
        model_pal = 0;
    }
    const int32_t parts = SubS(static_cast<int8_t>(r[0x49]), 1);
    W32(a + 0x1c, static_cast<uint32_t>(parts));
    if (parts >= 0) a[0x628] = 1;
    W32(a + 0x830, 0);
    // MtxAnmCtrl::Initialize(+0x650), (+0x740) (0x39b458 / 0x39b460), SetBtlEnemyModel @ 0x39b47c (VERIFIED,
    // emu_btlmodel), then the object's animator copies the model animator [+0x830] (0x39b480..0x39b498).
    bt.h->AnmInitialize(SelfPtr(bt, a) + 0x650);
    bt.h->AnmInitialize(SelfPtr(bt, a) + 0x740);
    CallSetBtlEnemyModel(bt, a, model, model_pal, false);
    bt.h->AnmCopyAnimeData(U64(a + 0x648) + 0x70,
                           SelfPtr(bt, a) + 0x650 + static_cast<uint64_t>(static_cast<int64_t>(S32(a + 0x830)) * 0xf0));
    // Milestone 56: the layout offset (0x39b49c..0x39b4b8): +0x63c /
    // +0x640 = fcvtzs(object +0xb0 / +0xb4 * 0.5 + scvtf(x / y)) on a mapped object.
    if (o) {
        const float fx = F32At(o + 0xb0) * 0.5f + static_cast<float>(S32(a + 0x63c));
        const float fy = F32At(o + 0xb4) * 0.5f + static_cast<float>(S32(a + 0x640));
        W32(a + 0x63c, static_cast<uint32_t>(FToI(fx)));
        W32(a + 0x640, static_cast<uint32_t>(FToI(fy)));
    }
    if (!(flags & 1)) {
        W32(&bt.b[0x7e00], Add(S32(&bt.b[0x7e00]), 1));
    } else {  // 0x39b4d4: placed dead
        W32(a + 0xbc, U32(a + 0xbc) | 0x4000000u);
        W32(a + 0x30, 0);
        if (S32(a + 0x14) == 1) {
            W32(a + 0xb4, U32(a + 0xb4) | 0x80u);
            if (o) {  // Milestone 56: the death pose (0x39b504..0x39b518) on a mapped object
                if (a[0x628]) {
                    W32(o + 0xf4, 9);  // MtxAnmCtrl::SetAnimeID(9) on +0x70
                    W32(o + 0xf8, 0);
                } else {
                    o[0x8e] = 0;
                }
            }
        }
    }
    SetBtlEquipParam(bt, a);
    for (int bit = 0; bit != 0x12; ++bit)
        if ((U32(a + 0x9c) >> bit) & 1u) SetMagicStatus(bt, a, bit, 10);
}


// ---------------------------------------------------------------------------
// Milestone 34: the action start and the damage step.

// PARITY: VERIFIED BattleClass::SetChrStatusNoDisp @ 0x3892bc..0x38936c (the effect's release a hook); emu_btlact
void SetChrStatusNoDisp(Battle &bt, uint8_t *a) {
    a[0x834] = 0;
    if (const uint64_t e = U64(a + 0x188)) bt.h->EfcRelease(e);  // back to GetEfcManager's free list
    W64(a + 0x188, 0);
    a[0x505] = 0;
}

// PARITY: VERIFIED BattleClass::SetStartAction @ 0x39ccbc..0x39cf68; emu_btlact
void SetStartAction(Battle &bt, uint8_t *a, int32_t action, bool keep) {
    uint8_t *B = bt.b.data();
    W32(B + 0x7df4, U32(B + 0x7df4) | 8u);
    const int32_t id = S32(a + 4);
    int slot = -1;
    for (int k = 0; k < kActors && slot < 0; ++k)
        if (S32(B + 0x8138 + 4 * k) == id) slot = k;
    if (slot < 0) {
        for (int k = 0; k < kActors && slot < 0; ++k)
            if (S32(B + 0x8138 + 4 * k) == -1) slot = k;
        if (slot < 0) return;  // 0x39ce68: the queue is full
        W32(B + 0x8134, Add(S32(B + 0x8134), 1));
    }
    W32(B + 0x8138 + 4 * static_cast<size_t>(slot), static_cast<uint32_t>(id));
    if (action == 10 && CheckEquipFlag(*bt.g, a, 0x8000)) W32(B + 0x7df0, U32(B + 0x7df0) | 0x10000u);
    W32(a + 0x608, 0);
    std::memset(a + 0x508, 0, 0x20);
    W32(a + 0x508, static_cast<uint32_t>(action));
    const int32_t serial = AddS(S32(B + 0x8130), 1);
    a[0x504] = 1;
    W32(B + 0x8130, static_cast<uint32_t>(serial));
    W32(a + 0x50c, static_cast<uint32_t>(serial));
    if (!keep) SetChrStatusNoDisp(bt, a);
}

// PARITY: VERIFIED BattleClass::DamageActionExec @ 0x38f0f8..0x38f650 (data part; the effect players are hooks); emu_btlact
int32_t DamageActionExec(Battle &bt) {
    uint8_t *B = bt.b.data();
    Hooks &h = *bt.h;
    if (!B[0x7db0]) return 0;
    bool show = false;  // [x29 - 4]: a party actor has a pending change to display
    if (B[0x7db1]) {
        for (int k = 0; k < kPartySlots && !show; ++k) {
            const uint8_t *a = bt.Act(k);
            if (a[0] && !(a[0xbd] & 8) && (U32(a + 0xc8) | U32(a + 0xd0))) show = true;
        }
    }
    if (B[0x6e7d]) {
        B[0x6e7d] = 0;
        show = true;
    }
    bool w25 = show;
    for (int k = 0; k < kActors; ++k) {
        uint8_t *a = bt.Act(k);
        if (!a[0]) continue;
        uint32_t bc = U32(a + 0xbc);
        if (bc & 0x800u) continue;
        bool w22 = false;
        int32_t w21 = 0, w26 = 0;
        // 0x38f38c: the stun effect, the +0x504 mark and the wait.
        const auto tail = [&]() {
            bool stan = false;
            if ((U32(a + 0xbc) & 0x60000000u) == 0x40000000u) {
                const int r = h.PlayStanEfc(k, w26);
                if (r >= 0) {
                    stan = true;
                    if (show) w21 = Max(AddS(w26, r / 2), w21);
                }
            }
            if (stan || w22) w25 = w25 || a[0x504] != 0;
            if (w21 >= 1) {
                W32(B + 0x7df8, static_cast<uint32_t>(Max(S32(B + 0x7df8), w21)));
                W32(B + 0x7df4, U32(B + 0x7df4) | 2u);
            }
        };
        // 0x38f4b4: +0xbc bit 5, the second damage effect.
        const auto second = [&]() {
            if (a[0xbc] & 0x20) {
                const int r = h.PlayDamageEfc(k, false, w26);  // (0x38f4d0: its +0x34 = -w26, behind the first)
                if (r >= 0) {
                    if (show) w21 = Max(AddS(w26, r / 2), w21);
                    w26 = AddS(r, w26);
                }
                w22 = true;
            }
            tail();
        };
        if ((bc & 8u) && (S32(a + 0xc8) < 0 || S32(a + 0xd0) < 0) && !(a[0xb8] & 2)) {  // 0x38f280: hurt
            SetChrStatusNoDisp(bt, a);
            a[0x629] = 1;
            h.PlayHurtEfc(k);
            w22 = true;
            B[0x7db6] = 1;
            bc = U32(a + 0xbc);
        }
        if (bc & 0x20000000u) {
            tail();
            continue;
        }
        if ((bc & 3u) == 0) {  // 0x38f2c0
            tail();
            continue;
        }
        if ((a[0xb4] & 0xc0) || (a[0xe0] & 0x80) || (a[0xe4] & 0x80)) {
            w21 = w26 = 0;
            tail();
            continue;
        }
        if (bc & 0x10u) {  // 0x38f42c: the damage effect
            w22 = true;
            const int r = h.PlayDamageEfc(k, true, 0);
            if (r < 0) {
                w21 = w26 = 0;
            } else {
                w26 = r;
                w21 = show ? Max(r / 2, 0) : 0;
            }
        } else if (!(bc & 2u) && (bc & 0x3f0u)) {  // 0x38f48c
            w21 = w26 = 0;
        } else {  // 0x38f2fc: the miss effect
            const int r = h.PlayMissEfc(k);
            w21 = (r >= 0 && show) ? Max(r / 2, 0) : 0;
            w26 = 0;
            w22 = true;
        }
        second();
    }
    // 0x38f520: the pending changes move on.
    const uint32_t f = U32(B + 0x7df0);
    for (int k = 0; k < kActors; ++k) {
        uint8_t *a = bt.Act(k);
        if (!a[0]) continue;
        uint32_t bc = U32(a + 0xbc);
        if (bc & 3u) {
            W32(a + 0xcc, Add(S32(a + 0xcc), S32(a + 0xc8)));
            W32(a + 0xc8, 0);
            W32(a + 0xd4, Add(S32(a + 0xd4), S32(a + 0xd0)));
            W32(a + 0xd0, 0);
            W32(a + 0xdc, U32(a + 0xdc) | U32(a + 0xd8));
            W32(a + 0xd8, 0);
            W32(a + 0xe4, U32(a + 0xe4) | U32(a + 0xe0));
            W32(a + 0xe0, 0);
            bc = (bc & 0x9ffff000u) | 0x400u;
            if ((f & 3u) == 0) bc |= 0x800000u;
            W32(a + 0xbc, bc);
        }
        uint32_t c0 = U32(a + 0xc0);
        if (c0 & 0x80000000u) {
            c0 &= 0x7fffffffu;
            W32(a + 0x1fc, 0);
            W32(a + 0xc0, c0);
            W32(a + 0xb8, U32(a + 0xb8) & 0xfff7ffffu);
        }
        if (c0 & 0x100000u) {
            if (U32(a + 0xb8) & 0x10000000u) W32(a + 0xb8, U32(a + 0xb8) & 0xefffffffu);
            W32(a + 0xc0, c0 & 0xffefffffu);
        }
    }
    W32(B + 0x7df0, f & 0xfffffffdu);
    if (w25) W32(B + 0x7df4, U32(B + 0x7df4) | 8u);
    const int32_t ret = (B[0x7db1] != 0) && w25 ? 1 : 0;
    B[0x7db0] = 0;
    B[0x7db2] = B[0x7db3] = 0;
    return ret;
}


// ---------------------------------------------------------------------------
// Milestone 35: the weapon a swing uses.

// PARITY: VERIFIED BattleClass::SetUseWeaponParam @ 0x3a0a50..0x3a0ba0; emu_btlact
void SetUseWeaponParam(Battle &bt, uint8_t *a, int32_t hand) {
    const uint32_t c0 = U32(a + 0xc0);
    const int32_t mask = S32(a + 0x160);
    W32(a + 0x174, static_cast<uint32_t>(hand));
    W32(a + 0xc0, c0 & 0xfffcffffu);
    int32_t w10 = hand;
    if (hand == -1) w10 = S32(a + 0x16c + 4 * static_cast<size_t>(mask & 1)) != 0 ? 1 : 0;
    const uint32_t used = ~static_cast<uint32_t>(AddS(mask, w10)) & 1u;
    W32(a + 0x178, used);
    bool item_set = false;
    if (!(a[0xb4] & 0x30) && S32(a + 0x16c + 4 * used) != 0) {  // 0x3a0b04
        const int32_t item = S32(a + 0x164 + 4 * used);
        W32(a + 0x17c, static_cast<uint32_t>(item));
        item_set = true;
        if (item != 0 && (c0 & 0x8000u)) {
            const uint16_t f = U16(ItemRec(*bt.g, item) + 0x26);  // GameClass::GetItemData
            if (f & 0x800u) W32(a + 0xc0, U32(a + 0xc0) | 0x20000u);
            if (f & 0x1000u) W32(a + 0xc0, U32(a + 0xc0) | 0x10000u);
        }
    }
    if (!item_set) W32(a + 0x17c, 0);
    if (S32(a + 0x14) != 0) return;
    const uint8_t *m = MemberBytes(bt, a);
    int32_t elem, status;
    if (hand != -1 && U32(a + 0x178) < 2) {  // that hand's figures (s16)
        const size_t h2 = 2 * static_cast<size_t>(U32(a + 0x178));
        W32(a + 0x4c, static_cast<uint32_t>(static_cast<int32_t>(S16(m + 0x224 + h2))));
        W32(a + 0x54, static_cast<uint32_t>(static_cast<int32_t>(S16(m + 0x228 + h2))));
        W32(a + 0x8c, static_cast<uint32_t>(static_cast<int32_t>(S16(m + 0x234 + h2))));
        W32(a + 0x90, static_cast<uint32_t>(static_cast<int32_t>(S16(m + 0x238 + h2))));
        elem = S16(m + 0x22c + h2);
        status = S16(m + 0x230 + h2);
    } else {  // 0x3a0b68: the totals
        W32(a + 0x4c, U32(m + 0x20c));
        W32(a + 0x54, U32(m + 0x210));
        elem = S16(m + 0x244);
        std::memcpy(a + 0x8c, m + 0x254, 8);
        status = S16(m + 0x24e);
    }
    W32(a + 0x6c, static_cast<uint32_t>(elem));
    W32(a + 0x80, static_cast<uint32_t>(status));
}


// ---------------------------------------------------------------------------
// Milestone 36: the pending changes land.

// PARITY: VERIFIED BattleClass::ReflectionDamageOne @ 0x3a2904..0x3a2d24 (unported callees are hooks); emu_btlact
int32_t ReflectionDamageOne(Battle &bt, uint8_t *a) {
    Hooks &h = *bt.h;
    const uint32_t b4 = U32(a + 0xb4);  // w21: the statuses before
    const int32_t hp_d = AddS(S32(a + 0xcc), S32(a + 0xc8));
    const int32_t mp_d = AddS(S32(a + 0xd4), S32(a + 0xd0));
    const uint32_t cls = U32(a + 0xdc) | U32(a + 0xd8);
    uint32_t add = U32(a + 0xe4) | U32(a + 0xe0);
    W32(a + 0xc8, 0);
    W32(a + 0xcc, static_cast<uint32_t>(hp_d));
    W32(a + 0xd0, 0);
    W32(a + 0xd4, static_cast<uint32_t>(mp_d));
    W32(a + 0xd8, 0);
    W32(a + 0xdc, cls);
    W32(a + 0xe0, 0);
    W32(a + 0xe4, add);
    if (a[0xbe] & 1) {  // 0x3a2994: +0xbc bit 16
        DeadBtlCharacter(bt, a, true);
        SetChrWaitAnim(bt, a);
        return 1;
    }
    if (hp_d != 0) {
        int32_t hp = AddS(S32(a + 0x30), hp_d);
        W32(a + 0x30, static_cast<uint32_t>(hp));
        if (a[0x632]) {
            hp = S32(a + 0x634);
            W32(a + 0x634, 0);
            W32(a + 0x30, static_cast<uint32_t>(hp));
        }
        a[0x632] = 0;
        if (hp_d < 0) {  // 0x3a29b8
            W32(a + 0x1a4, U32(a + 0x1a4) | 0x200u);
            W32(a + 0x1ac, Add(S32(a + 0x1ac), 1));
            if (hp < 1) W32(a + 0x30, 0);
        } else if (hp > S32(a + 0x2c)) {
            W32(a + 0x30, U32(a + 0x2c));
        }
    }
    if (mp_d != 0) {  // 0x3a29e0
        const int32_t mp = AddS(S32(a + 0x38), mp_d);
        W32(a + 0x38, static_cast<uint32_t>(mp));
        if (mp < 0)
            W32(a + 0x38, 0);
        else if (mp > S32(a + 0x34))
            W32(a + 0x38, U32(a + 0x34));
    }
    if (cls != 0) {
        ClsStatus(bt, a);
        add = U32(a + 0xe4);
    }
    if (add != 0 && !(a[0xb4] & 0xc0) && S32(a + 0x30) >= 1 && AddStatus(bt, a)) return 1;
    const auto quarter = [a]() {  // +0xb8 bit 29: HP <= max HP / 8
        const int32_t mx = S32(a + 0x2c);
        const bool low = S32(a + 0x30) <= DivPow2(mx, 3);
        return (U32(a + 0xb8) & ~(1u << 29)) | (low ? 1u << 29 : 0u);
    };
    if (b4 & 0x80u) {  // 0x3a2a90: was KO
        if (S32(a + 0x30) < 1) return 0;
        ReturnBtlCharacter(bt, a);
        return 1;
    }
    if (b4 & 0x40u) {  // 0x3a2ab0: was stone
        if (a[0xb4] & 0x40) return 0;
        W32(a + 0x638, 0);
        InitATBWait(bt, a);
        W32(a + 0xb8, quarter());
        SetStartAction(bt, a, 0x10, false);
        if ((a[0xbd] & 0x40) && S32(a + 0x14) == 0 && a[0]) {
            h.ReserveSE2(0x2d);
            CallSetBtlPlayerModel(bt, a);  // 0x3a2b40
            W32(a + 0xbc, U32(a + 0xbc) & 0xffffbfffu);
        }
        return 1;
    }
    for (int bit = 0; bit != 0x12; ++bit)  // 0x3a2a54: the statuses the hit adds
        if ((U32(a + 0xe8) >> bit) & 1u) SetMagicStatus(bt, a, bit, S32(a + 0xec + 4 * static_cast<size_t>(bit)));
    for (int bit = 0; bit != 0x12; ++bit)  // 0x3a2b60: the permanent ones
        if ((U32(a + 0x9c) >> bit) & 1u) SetMagicStatus(bt, a, bit, 10);
    const uint32_t bc = U32(a + 0xbc);
    if (bc & 0x1000u) {  // 0x3a2b98: the reflect count
        const int32_t left = S32(a + 0x228);
        W32(a + 0x228, static_cast<uint32_t>(SubS(left, 1)));
        if (!(left > 1)) W32(a + 0x220, 0);
        W32(a + 0xbc, bc & 0xffffefffu);
    }
    uint32_t b8 = U32(a + 0xb8);
    const int32_t mg = S32(a + 0x134);
    if (mg > 0) {  // GameClass::GetMgcData
        const uint8_t *r = Rec(bt.g->t->magic, 0x58, mg);
        const int32_t kind = S16(r + 0x24);
        if (static_cast<uint32_t>(kind - 5) <= 3u) W32(a + 0x220, static_cast<uint32_t>(kind - 4));
        b8 |= 0x400000u;
        W32(a + 0x224, r[0x3d]);
        W32(a + 0x228, static_cast<uint32_t>(static_cast<int32_t>(S16(r + 0x2a))));
    }
    {
        const int32_t mx = S32(a + 0x2c), hp = S32(a + 0x30);
        b8 = (b8 & ~(1u << 29)) | (hp <= DivPow2(mx, 3) ? 1u << 29 : 0u);
        W32(a + 0xb8, b8);
    }
    int32_t ret;
    if (S32(a + 0x30) <= 0) {  // 0x3a2c88
        DeadBtlCharacter(bt, a, true);
        ret = 1;
    } else if (!(a[0xbd] & 0x40)) {
        ret = 0;
    } else if (S32(a + 0x14) == 1) {  // 0x3a2ce8
        h.SetEnemyTransformStatus(a, true);
        ret = 1;
        if (a[0x504] && !a[0x506]) {
            a[0x506] = 1;
            W32(&bt.b[0x6ce8], Add(S32(&bt.b[0x6ce8]), 1));
        }
    } else if (S32(a + 0x14) != 0) {
        ret = 0;
    } else {
        h.SetPlayerTransform(a);
        if (a[0xb4] & 0x30) ClsChrGuard(bt, a);
        ret = 1;
    }
    if (a[0x504]) return ret;  // 0x3a2c9c
    if (a[0xb4] & 0xc0) {
        SetChrWaitAnim(bt, a);
        return 1;
    }
    SetStartAction(bt, a, 0x10, true);
    return 1;
}


// PARITY: VERIFIED BattleClass::ReflectionDamage @ 0x38f654..0x38f768 (CalcBattleFieldParam / CalcActivateParam are hooks); emu_btlact
int32_t ReflectionDamage(Battle &bt) {
    uint8_t *B = bt.b.data();
    const uint32_t serial = U32(B + 0x8130);
    bool any = false;
    for (int k = 0; k < kActors; ++k) {
        uint8_t *a = bt.Act(k);
        if (a[0] && (a[0xbd] & 4)) {
            a[0x629] = 0;
            SetChrWaitAnim(bt, a);
            any = ReflectionDamageOne(bt, a) != 0 || any;
        }
        std::memset(a + 0xc4, 0, 0x28);
        // x25 = 0x294 + k * 0x844: this actor's +0xec word number k.
        W32(B + 0x294 + static_cast<size_t>(k) * 0x844, 0);
        W32(a + 0x134, 0);
        W32(a + 0xbc, U32(a + 0xbc) & 0x5ffcf000u);
    }
    if (!bt.h->CalcBattleFieldParamOverride()) CalcBattleFieldParam(bt);
    bt.h->CalcActivateParam(true);
    W32(B + 0x8130, serial);
    if (any && B[0x7db5]) W32(B + 0x7df4, U32(B + 0x7df4) | 8u);
    B[0x7db4] = 0;
    return any ? 1 : 0;
}


// ---------------------------------------------------------------------------
// Milestone 37: the magic swing.

namespace {
// The HP clamp AddDamageHP / AddPendingHP / CalcMagicHpDamage share: |+0xc8|
// capped at 9999, or 99999 with BattleClass+0x7df2 bit 0 (above 9999 halved).
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
void ClampPendingHP(const Battle &bt, uint8_t *act) {
    const int32_t v = S32(act + 0xc8);
    const int32_t a = Abs(v);
    const int32_t lo = a < 9999 ? a : 9999;
    int32_t hi = a > 9999 ? static_cast<int32_t>(9999u + (static_cast<uint32_t>(a - 9999) >> 1)) : a;
    hi = hi < 99999 ? hi : 99999;
    const int32_t r = (bt.b[0x7df2] & 1) ? hi : lo;
    W32(act + 0xc8, static_cast<uint32_t>(v < 0 ? -r : r));
}
// CalcMagicMpDamage's +0xc8 pull into -999..999.
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
void ClampC8Mp(uint8_t *act) {
    const int32_t c8 = S32(act + 0xc8);
    if (c8 < -999)
        W32(act + 0xc8, static_cast<uint32_t>(-999));
    else if (c8 >= 1000)
        W32(act + 0xc8, 999u);
}
// PARITY: GLUE-ADAPTER an address or a record of the original's memory
const uint8_t *MagicRec(const Battle &bt, int64_t id) { return Rec(bt.g->t->magic, 0x58, id); }  // GameClass::GetMgcData
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
void Mark29(uint8_t *act) { W32(act + 0xbc, U32(act + 0xbc) | 0x20000000u); }
}  // namespace

// PARITY: VERIFIED BattleClass::CalcMagicDmg @ 0x3a03c4..0x3a0a4c on BTLACT images (CalcMagicDamage + image callees); emu_btlact
int32_t CalcMagicDmg(Battle &bt, uint8_t *src, uint8_t *dst) {
    const uint8_t *r = MagicRec(bt, S32(src + 0x46c));
    ::ffd::game::MagicRecord m;
    m.school = r[0x10];
    m.kind = U16(r + 0x24);
    m.source = U16(r + 0x26);
    m.formula = S16(r + 0x28);
    m.power = S16(r + 0x2a);
    m.mult = S16(r + 0x2c);
    m.element = r[0x3d];
    m.flags = U16(r + 0x42);
    if (!src[0x631] && !src[0x154]) {  // 0x3a0430..: the flag words first
        if (m.flags & 0x400) W32(src + 0xb8, U32(src + 0xb8) | 0x8000u);
        if (m.flags & 0x10) W32(src + 0xb8, U32(src + 0xb8) | 0x4000u);
        if (m.flags & 0x20) W32(src + 0xc0, U32(src + 0xc0) | 0x2000000u);
    }
    const auto act = [&bt](const uint8_t *a) {
        ::ffd::game::MagicAct v;
        v.exists = a[0];
        v.side = S32(a + 0x14);
        v.level = S32(a + 0x28);
        v.max_hp = S32(a + 0x2c);
        v.hp = S32(a + 0x30);
        v.mdef = S32(a + 0x60);
        v.b4 = U32(a + 0xb4);
        v.b8 = U32(a + 0xb8);
        v.c0 = U32(a + 0xc0);
        v.fixed = a[0x154];
        v.fixed_dmg = S32(a + 0x158);
        v.act_type = S32(a + 0x468);
        v.item = S32(a + 0x470);
        v.last_stand = a[0x631];
        v.elem_pct = S32(a + 0x14c);
        v.dmg_pct = S32(a + 0x150);
        v.magic_boost = S32(MemberBytes(bt, a) + 0x198);
        return v;
    };
    ::ffd::game::MagicAct s = act(src);
    const ::ffd::game::MagicAct d = act(dst);
    ::ffd::game::MagicBattle b;
    b.field_rev = BattleS32(bt, 0x11c);
    b.target_count = BattleS32(bt, 0x7f08);
    for (int i = 0; i < 16 && i < b.target_count; ++i) {
        const uint64_t p = U64(bt.b.data() + 0x7f10 + 8 * static_cast<size_t>(i));
        b.targets[i].present = p != 0;
        const int k = bt.ActorOf(p);
        const uint8_t *t = k >= 0 ? bt.b.data() + kActBase + static_cast<size_t>(k) * kActSize : kZeroAct.data();
        b.targets[i].b4 = U32(t + 0xb4);
        b.targets[i].b8 = U32(t + 0xb8);
    }
    struct H : ::ffd::game::MagicHooks {
        Battle *bt = nullptr;
        uint8_t *src = nullptr, *dst = nullptr;
        ::ffd::game::BtlImage Img(uint8_t *a) const { return {a, bt->b.data(), MemberBytes(*bt, a)}; }
        int CharParam(bool of_src, int k) override { return ::ffd::game::GetCharacterParam(Img(of_src ? src : dst), 4, k); }
        int ElementPoint(int e) override { return ::ffd::game::CalcElementPoint(Img(dst), e, true); }
        int Revision(int dmg) override { return ::ffd::game::CalcRevisionDmg(Img(src), dmg, false); }
        int Rand(int n) override { return bt->h->Rand(n); }
        int Physical(int power) override {
            SetUseWeaponParam(*bt, src, S32(src + 0x174));
            return CalcPhysicAttackDmg(*bt, src, dst, power);
        }
        int ItemPower(int item) override { return ItemRec(*bt->g, item)[0x1e]; }
    } h;
    h.bt = &bt;
    h.src = src;
    h.dst = dst;
    return ::ffd::game::CalcMagicDamage(m, s, d, b, h);
}

// PARITY: VERIFIED BattleClass::CalcMagicHpDamage @ 0x3a0ba4..0x3a0e58; emu_btlact
void CalcMagicHpDamage(Battle &bt, const uint8_t *mg, uint8_t *src, uint8_t *dst) {
    int32_t dmg = CalcMagicDmg(bt, src, dst);
    const uint16_t f42 = U16(mg + 0x42);
    uint8_t *x24 = dst, *x26 = nullptr;
    if (f42 & 2) {
        const bool plain = !(U32(dst + 0x84) & 0x80u);
        x24 = plain ? dst : src;
        x26 = plain ? src : dst;
        if (dmg < 0) dmg = Max(dmg, NegS(Max(0, AddS(S32(x24 + 0x30), S32(x24 + 0xcc)))));
    }
    uint32_t w25 = 0;
    uint8_t *x27 = nullptr, *x23 = dst;
    bool second_only = false;  // 0x3a0d9c: kind 2 without a drain pair
    switch (S16(mg + 0x24)) {   // table 0x3184f2
        case 1: w25 = 0x19; x27 = x26; break;
        case 2:
            w25 = 0x19;
            if (!x26) {
                second_only = true;
            } else {
                x27 = x24;
                x24 = x26;
            }
            break;
        case 3: {
            w25 = 0x20000019u;
            const int32_t w0 = Max(Abs(dmg), 1);
            const int32_t hp = S32(x24 + 0x30);
            if (static_cast<int64_t>(w0) >= hp) {
                dmg = 0;
                x27 = x26;
            } else {
                dmg = SubS(w0, hp);
                x27 = x26;
                x24[0x632] = 1;
                W32(x24 + 0x634, static_cast<uint32_t>(w0));
            }
            break;
        }
        case 4:
            W32(src + 0xbc, U32(src + 0xbc) | 0x801u);
            w25 = 0;
            x27 = x26 ? x26 : src;
            W32(dst + 0xbc, U32(dst + 0xbc) | 0x19u);
            break;
        default: w25 = 0; x27 = x26; break;
    }
    bool w26 = false;
    if (second_only) {
        x23 = nullptr;
        w26 = true;
    } else {
        // 0x3a0ce8: the first change.
        W32(x24 + 0xc8, Add(S32(x24 + 0xc8), dmg));
        W32(x24 + 0xbc, U32(x24 + 0xbc) | w25);
        ClampPendingHP(bt, x24);
        if (!x27) {  // 0x3a0d90
            if (!src[0x630]) Mark29(x24);
            return;
        }
        x23 = x24;
        x24 = x27;
    }
    // 0x3a0d68: the second change (the drain receiver).
    bool add;
    if (f42 & 2)
        add = false;
    else
        add = (x24[0x84] & 0x80) || U16(mg + 0x24) == 4;
    W32(x24 + 0xc8, static_cast<uint32_t>(add ? AddS(S32(x24 + 0xc8), dmg) : SubS(S32(x24 + 0xc8), dmg)));
    W32(x24 + 0xbc, U32(x24 + 0xbc) | w25);
    ClampPendingHP(bt, x24);
    if (src[0x630]) return;
    if (!w26) Mark29(x23);
    Mark29(x24);
}

// PARITY: VERIFIED BattleClass::CalcMagicMpDamage @ 0x3a0e5c..0x3a1068; emu_btlact
void CalcMagicMpDamage(Battle &bt, const uint8_t *mg, uint8_t *src, uint8_t *dst) {
    int32_t dmg = CalcMagicDmg(bt, src, dst);
    const uint16_t f42 = U16(mg + 0x42);
    uint8_t *x23 = dst, *x24 = nullptr;
    if (f42 & 2) {
        const bool plain = !(U32(dst + 0x84) & 0x80u);
        x23 = plain ? dst : src;
        x24 = plain ? src : dst;
        if (dmg < 0) dmg = Max(dmg, NegS(Max(0, AddS(S32(x23 + 0x38), S32(x23 + 0xd4)))));
    }
    uint32_t w8 = 0;
    uint8_t *x11 = nullptr, *x9 = nullptr;
    bool second_only = false;
    switch (S16(mg + 0x24)) {  // table 0x3184f6
        case 1: w8 = 0x29; x11 = x24; break;
        case 2:
            w8 = 0x29;
            if (!x24) {
                second_only = true;
            } else {
                x11 = x23;
                x23 = x24;
            }
            break;
        case 3: {
            const int32_t w0 = Max(Abs(dmg), 1);
            const int32_t mp = S32(x23 + 0x38);
            dmg = static_cast<int64_t>(w0) < mp ? SubS(w0, mp) : 0;
            w8 = 0x20000029u;
            x11 = x24;
            break;
        }
        case 4:
            W32(src + 0xbc, U32(src + 0xbc) | 1u);
            w8 = 0;
            x11 = x24 ? x24 : src;
            W32(dst + 0xbc, U32(dst + 0xbc) | 0x29u);
            break;
        default: w8 = 0; x11 = x24; break;
    }
    bool w10 = false;
    if (second_only) {
        x9 = nullptr;
        w10 = true;
    } else {
        // 0x3a0f78
        W32(x23 + 0xd0, Add(S32(x23 + 0xd0), dmg));
        W32(x23 + 0xbc, U32(x23 + 0xbc) | w8);
        ClampC8Mp(x23);
        if (!x11) {  // 0x3a0fec
            if (!src[0x630]) Mark29(x23);
            return;
        }
        x9 = x23;
        x23 = x11;
    }
    // 0x3a0fc4
    bool add;
    if (!(f42 & 2) && (x23[0x84] & 0x80))
        add = true;
    else
        add = U16(mg + 0x24) == 4;
    W32(x23 + 0xd0, static_cast<uint32_t>(add ? AddS(S32(x23 + 0xd0), dmg) : SubS(S32(x23 + 0xd0), dmg)));
    W32(x23 + 0xbc, U32(x23 + 0xbc) | w8);
    ClampC8Mp(x23);
    if (src[0x630]) return;
    if (!w10) Mark29(x9);
    Mark29(x23);
}


// PARITY: VERIFIED BattleClass::SetMagicDamage @ 0x3a1314..0x3a19f8 (SetAnimeID presentation, CalcBattleFieldParam a hook); emu_btlact
void SetMagicDamage(Battle &bt, uint8_t *src, uint8_t *dst) {
    uint8_t *B = bt.b.data();
    const uint8_t *mg = MagicRec(bt, S32(src + 0x46c));
    const uint16_t f42 = U16(mg + 0x42);
    if (f42 & 0x40) W32(B + 0x7df0, U32(B + 0x7df0) | 0x10000u);
    if (S32(src + 0x468) == 1 && (f42 & 0x200) && (dst[0xc2] & 0x10)) {  // 0x3a13c4: reflected
        W32(dst + 0xd0, mg[0x19]);
        W32(dst + 0xbc, (U32(dst + 0xbc) & 0xfffff7ffu) | 0x29u);
        ObjAnime(bt, dst, 8);  // 0x3a13ec
        W32(dst + 0xc0, U32(dst + 0xc0) | 0x100000u);
        return;
    }
    {  // 0x3a138c: the hit flags
        const uint32_t f = U32(dst + 0x1a4);
        uint32_t v = f | 2u;
        W32(dst + 0x1a4, v);
        if (mg[0x10] == 3) {
            v = f | 6u;
            W32(dst + 0x1a4, v);
        }
        if (S32(src + 0x14) == 0)
            W32(dst + 0x1a4, v | 0x80u);
        else if (S32(src + 0x14) == 1)
            W32(dst + 0x1a4, v | 0x100u);
    }
    if (U16(mg + 0x56) & 0x400) W32(dst + 0xbc, U32(dst + 0xbc) | 0x200u);
    W32(dst + 0x1a8, mg[0x3d]);
    {  // 0x3a1438: table 0x3184fa
        uint32_t bits = 0;
        bool hit = true;
        switch (S16(mg + 0x34)) {
            case 1: W32(dst + 0xc8, 9999); bits = 0x19; break;
            case 2: W32(dst + 0xd0, 999); bits = 0x29; break;
            case 3:
                W32(dst + 0xc8, 9999);
                W32(dst + 0xd0, 999);
                bits = 0x39;
                break;
            case 4: {  // 0x3a14a0: the revive reset
                const uint32_t b4 = U32(dst + 0xb4), b8 = U32(dst + 0xb8);
                std::memset(dst + 0x1c8, 0, 0x10);
                std::memset(dst + 0x1e4, 0, 8);
                W32(dst + 0x1c0, 0);
                std::memset(dst + 0x1dc, 0, 8);
                W32(dst + 0x138, 0x10);
                std::memset(dst + 0x1b8, 0, 8);
                W32(dst + 0x140, 0x20);
                W32(dst + 0x144, 0x20);
                W32(dst + 0x14c, 0x20);
                W32(dst + 0x1b4, 0);
                W32(dst + 0xb4, b4 & 0xfffffdffu);  // rodata 0x6f590 = {~0x200, ~0xbc}
                W32(dst + 0xb8, b8 & 0xffffff43u);
                bits = 0x101;
                break;
            }
            default: hit = false; break;
        }
        if (hit) W32(dst + 0xbc, U32(dst + 0xbc) | bits);
    }
    switch (S16(mg + 0x22)) {  // 0x3a14fc: table 0x3184fe
        case 1: CalcMagicHpDamage(bt, mg, src, dst); break;
        case 2: CalcMagicMpDamage(bt, mg, src, dst); break;
        case 3:  // the field effect
            W32(src + 0x500, U32(src + 0x46c));
            W32(src + 0xb8, U32(src + 0xb8) | 0x200000u);  // rodata 0x6f4b8 = {0x200000, 0x800}
            W32(src + 0xbc, U32(src + 0xbc) | 0x800u);
            if (!bt.h->CalcBattleFieldParamOverride()) CalcBattleFieldParam(bt);
            break;
        case 4: W32(dst + 0x134, U32(src + 0x46c)); break;
        case 5:
            W32(B + 0x7db8, U32(src + 0x46c));
            W32(B + 0x7df0, U32(B + 0x7df0) | 2u);
            break;
        default: break;
    }
    // 0x3a159c: the status forms.
    bool apply = false, fixed81 = false;
    uint32_t st = 0;
    const uint8_t form = mg[0x3e];
    if (form == 1) {
        st = static_cast<uint32_t>(static_cast<int32_t>(S16(mg + 0x40)));
        apply = true;
        fixed81 = U16(mg + 0x34) == 5;
    } else if (form == 2) {  // 0x3a171c: the +0xd8 clears
        W32(dst + 0xd8, U32(dst + 0xd8) | static_cast<uint32_t>(static_cast<int32_t>(S16(mg + 0x40))));
        W32(dst + 0xbc, U32(dst + 0xbc) | 0x41u);
    } else if (form == 3) {  // one random status of the mask
        const uint32_t mask = U16(mg + 0x40);
        int n = 0;
        for (int b = 0; b < 16; ++b) n += (mask >> b) & 1;
        if (n != 0) {
            int r = bt.h->Rand(n);
            for (int b = 0; b < 16; ++b) {
                if (!((mask >> b) & 1)) continue;
                if (r-- == 0) {
                    st = mask & (1u << b);
                    apply = true;
                    break;
                }
            }
            fixed81 = apply && U16(mg + 0x34) == 5;
        }
    }
    if (apply) {
        bool add81 = fixed81;
        if (!add81) {  // 0x3a17ac
            if (!(dst[0xba] & 1)) {
                uint32_t v = S32(dst + 0x14) == 1 ? (st & 0xffffdfffu) : st;
                v &= ~U32(dst + 0x94);
                if (v) {
                    st = v;
                    add81 = true;
                }
            }
        }
        if (add81) {
            W32(dst + 0xe0, U32(dst + 0xe0) | st);
            W32(dst + 0xbc, U32(dst + 0xbc) | 0x81u);
        } else {
            W32(dst + 0xbc, U32(dst + 0xbc) | 2u);
        }
    }
    // 0x3a17f8: the live targets halve the turns.
    int32_t live = 1;
    if (!(f42 & 0x100)) {
        const int32_t n = BattleS32(bt, 0x7f08);
        live = 0;
        for (int32_t i = 0; i < n; ++i) {
            const uint64_t p = U64(B + 0x7f10 + 8 * static_cast<size_t>(i));
            if (!p) continue;
            const int k = bt.ActorOf(p);
            const uint8_t *t = k >= 0 ? bt.Act(k) : kZeroAct.data();
            if ((t[0xb4] & 0xc0) || (t[0xb9] & 0xc)) continue;
            ++live;
        }
    }
    for (int bit = 0; bit != 0x12; ++bit) {
        const uint32_t m = 1u << bit;
        if (!(U32(mg + 0x38) & m)) continue;
        bool resist = (U32(dst + 0x98) & m) != 0;
        int32_t turns = 0;
        if (!resist) {
            const int32_t w28 = S16(mg + 0x32);
            turns = live > 1 ? w28 / 2 : w28;
            if (bit == 17) {
                turns = w28;
            } else if (bit == 16) {
                if (bt.h->Rand(100) > w28)
                    resist = true;
                else
                    W32(dst + 0xbc, U32(dst + 0xbc) | 0x40000000u);
            } else if (bit == 0) {
                if (S32(dst + 0x14) == 1 || (dst[0x95] & 0x20)) resist = true;
            }
        }
        if (resist) {  // 0x3a1934
            if (!(U32(dst + 0xbc) & 1u)) W32(dst + 0xbc, U32(dst + 0xbc) | 2u);
            continue;
        }
        W32(dst + 0xe8, U32(dst + 0xe8) | m);
        W32(dst + 0xec + 4 * static_cast<size_t>(bit), static_cast<uint32_t>(turns));
        W32(dst + 0xbc, (U32(dst + 0xbc) & 0xfffffffdu) | 0x101u);
    }
}


// ---------------------------------------------------------------------------
// Milestone 38: the status layer (queues, guard, ATB wait, ClsStatus,
// SetMagicStatus).

namespace {
// A queue entry (an absolute BTLACT pointer) -> its bytes in the image, or
// the zero BTLACT when it does not point at one of the 13.
// PARITY: GLUE-ADAPTER an address or a record of the original's memory
const uint8_t *EntryAct(const Battle &bt, uint64_t p) {
    const int k = bt.ActorOf(p);
    if (k < 0 && p && p == bt.ext_ptr && bt.ext_act) return bt.ext_act;
    return k >= 0 ? bt.b.data() + kActBase + static_cast<size_t>(k) * kActSize : kZeroAct.data();
}
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
int32_t Next13(int32_t i) { return AddS(i, 1) % 13; }  // the smull 0x4ec4ec4f / 13 remainder
// The two ring queues (13 BTLACT pointers): add `p` (the actor `act`) unless
// an entry already holds its slot (+0x4).
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
void QueueAdd(Battle &bt, size_t entries, size_t tail, uint64_t p, const uint8_t *act) {
    uint8_t *B = bt.b.data();
    for (int i = 0; i < 13; ++i) {
        const uint64_t e = U64(B + entries + 8 * static_cast<size_t>(i));
        if (e && S32(EntryAct(bt, e) + 4) == S32(act + 4)) return;
    }
    const int32_t t = S32(B + tail);
    const int64_t at = static_cast<int64_t>(entries) + 8 * static_cast<int64_t>(t);
    if (at >= 0 && at + 8 <= static_cast<int64_t>(kBattleSize)) W64(B + at, p);
    W32(B + tail, static_cast<uint32_t>(Next13(t)));
}
}  // namespace

// PARITY: VERIFIED BattleClass::AddMenuQueue @ 0x391c54..0x391da4; emu_btlact (through ClearCommand)
void AddMenuQueue(Battle &bt, uint64_t p) {
    const uint8_t *a = EntryAct(bt, p);
    if (S32(a + 0x14) == 1) return;
    QueueAdd(bt, 0x7ff0, 0x7fec, p, a);
}

// PARITY: VERIFIED BattleClass::AddCommandQueue @ 0x391ae4..0x391c30; emu_btlact (through ClearCommand)
void AddCommandQueue(Battle &bt, uint64_t p) { QueueAdd(bt, 0x8060, 0x805c, p, EntryAct(bt, p)); }

// PARITY: VERIFIED BattleClass::ClearCommand @ 0x39c30c..0x39c4f4; emu_btlact
void ClearCommand(Battle &bt, uint8_t *a) {
    uint8_t *B = bt.b.data();
    W32(a + 0xb0, 0);
    W32(a + 0x638, 0);
    W32(a + 0x420, 0);
    W32(a + 0xa8, 100);  // rodata 0x6f718 = {100, 0}
    W32(a + 0xac, 0);
    W32(a + 0xb8, U32(a + 0xb8) & 0x3fff0bffu);  // rodata 0x6f5c0
    W32(a + 0xbc, U32(a + 0xbc) & 0xffc7ffffu);
    W32(a + 0xc0, U32(a + 0xc0) & 0x81f8071fu);
    W32(a + 0x470, 0xffffffffu);
    std::memset(a + 0x418, 0, 8);
    W32(a + 0x468, 0);
    W32(a + 0x46c, 0xffffffffu);
    std::memset(a + 0x448, 0, 0x20);
    std::memset(a + 0x424, 0, 0x20);
    // Both queues lose this actor: drain, keep the others in the scratch
    // array at +0x80c8, add them back.
    const auto rebuild = [&](size_t head_off, size_t tail_off, size_t entries, bool menu) {
        int32_t head = S32(B + head_off);
        const int32_t tail = S32(B + tail_off);
        const int32_t me = S32(a + 4);
        int32_t n = 0;
        for (int k = 0; k < 13; ++k) {
            if (head == tail) break;
            const int64_t at = static_cast<int64_t>(entries) + 8 * static_cast<int64_t>(head);
            head = Next13(head);
            uint64_t p = 0;
            if (at >= 0 && at + 8 <= static_cast<int64_t>(kBattleSize)) {
                p = U64(B + at);
                W64(B + at, 0);
            }
            W32(B + head_off, static_cast<uint32_t>(head));
            if (!p) break;
            if (S32(EntryAct(bt, p) + 4) == me) continue;
            W64(B + 0x80c8 + 8 * static_cast<size_t>(n), p);
            ++n;
        }
        for (int32_t i = 0; i < n; ++i) {
            const uint64_t p = U64(B + 0x80c8 + 8 * static_cast<size_t>(i));
            if (menu)
                AddMenuQueue(bt, p);
            else
                AddCommandQueue(bt, p);
        }
    };
    rebuild(0x7fe8, 0x7fec, 0x7ff0, true);
    rebuild(0x8058, 0x805c, 0x8060, false);
}

// PARITY: VERIFIED BattleClass::ClsWaitEffect @ 0x39bee4..0x39bf94 (the effect's release a hook); emu_btlact
void ClsWaitEffect(Battle &bt, uint8_t *a) {
    if (const uint64_t e = U64(a + 0x188)) bt.h->EfcRelease(e);  // back to GetEfcManager's free list
    W64(a + 0x188, 0);
    W64(a + 0x190, 0);
    W32(a + 0x198, 0);
}

// PARITY: VERIFIED BattleClass::ClsChrGuard @ 0x39c0d4..0x39c190; emu_btlact
void ClsChrGuard(Battle &bt, uint8_t *a) {
    (void)bt;
    uint32_t w8 = U32(a + 0xb8);
    if (w8 & 0x3140000u) {
        if (w8 & (1u << 25)) W32(a + 0x638, 0);
        if (w8 & (1u << 18)) W64(a + 0x4d8, 0);
        w8 &= ~0x3140000u;
    }
    uint32_t w9 = w8 & 0xfff7ffffu;
    W32(a + 0x1fc, 0);
    W32(a + 0xb8, w9);
    if (w8 & (1u << 21)) {  // 0x39c144
        W32(a + 0x638, 0);
        W32(a + 0x500, 0);
        W32(a + 0xb8, w8 & ~0x280000u);
        ClsWaitEffect(bt, a);
        w9 = U32(a + 0xb8);
    }
    if (w9 & (1u << 23)) {
        w9 &= 0xff7fffffu;
        W32(a + 0xb8, w9);
    }
    uint32_t c0 = U32(a + 0xc0);
    if (c0 & 0x100u) {
        c0 &= 0xfffffeffu;
        W32(a + 0xc0, c0);
    }
    if (w9 & (1u << 28)) W32(a + 0xb8, w9 & 0xefffffffu);
    if (c0 & 0x100000u) W32(a + 0xc0, c0 & 0xffefffffu);
}

// PARITY: VERIFIED BattleClass::InitATBWait @ 0x39b884..0x39b9f4; emu_btlact
void InitATBWait(Battle &bt, uint8_t *a) {
    uint32_t bc = U32(a + 0xbc);
    if ((bc & (1u << 24)) && (bt.b[0x7df1] & 2)) return;
    const uint32_t c0 = U32(a + 0xc0);
    if (c0 & 4u) {  // the haste count +0x204
        const int32_t left = S32(a + 0x204);
        W32(a + 0x204, static_cast<uint32_t>(SubS(left, 1)));
        if (!(left > 1)) {
            W64(a + 0x204, 0);
            W32(a + 0xc0, c0 & 0xfffffffbu);
            ClsWaitEffect(bt, a);
            bc = U32(a + 0xbc);
        }
    }
    W32(a + 0x408, 0);
    W32(a + 0xbc, bc & 0xffc7ffffu);
    const int32_t t = CalcMyTimer(bt, a);
    W32(a + 0x40c, static_cast<uint32_t>(Max(1, MulDiv100(S32(a + 0x13c), t))));
    W32(a + 0x13c, 100);
    uint32_t w8 = U32(a + 0xc0);
    const auto count = [a, &w8](size_t off, uint32_t bit) {
        if (!(w8 & bit)) return;
        const int32_t left = S32(a + off);
        W32(a + off, static_cast<uint32_t>(SubS(left, 1)));
        if (!(left > 1)) {
            w8 &= ~bit;
            W64(a + off, 0);
            W32(a + 0xc0, w8);
        }
    };
    count(0x20c, 8u);
    count(0x214, 0x10u);
    uint32_t b4 = U32(a + 0xb4);
    if (b4 & 0x400u) {  // +0x238
        const int32_t left = S32(a + 0x238);
        W32(a + 0x238, static_cast<uint32_t>(SubS(left, 1)));
        if (!(left > 1)) {
            const uint32_t w9 = b4 & 0xfffffbffu;
            W32(a + 0xb4, w9);
            if (!a[0x504] && !(b4 & 0xc0u)) {
                SetStartAction(bt, a, 0x10, true);
                b4 = U32(a + 0xb4);
            } else {
                b4 = w9;
            }
        }
    }
    if (b4 & 0x200u) {  // +0x23c
        const int32_t left = S32(a + 0x23c);
        W32(a + 0x23c, static_cast<uint32_t>(SubS(left, 1)));
        if (!(left > 1)) W32(a + 0xb4, b4 & 0xfffffdffu);
    }
}

// PARITY: VERIFIED BattleClass::ClsStatus @ 0x3a2e54..0x3a2fd0; emu_btlact
void ClsStatus(Battle &bt, uint8_t *a) {
    const uint32_t b4 = U32(a + 0xb4);
    const uint32_t w21 = U32(a + 0xdc) & b4;
    if (w21 & 0x80u) {  // 0x3a2ee4: KO cured
        const int32_t mx = S32(a + 0x2c);
        if ((U32(a + 0xbc) & 0x80000000u) || S32(a + 0x14) == 1) {
            W32(a + 0x30, static_cast<uint32_t>(mx));
            return;
        }
        const int32_t q = DivPow2(mx, 4);
        const int32_t r = bt.h->Rand(Max(0, q));
        const int32_t add = Max(AddS(r, q), 1);
        const int32_t hp = AddS(S32(a + 0x30), add);
        W32(a + 0x30, static_cast<uint32_t>(hp));
        if (hp > S32(a + 0x2c)) W32(a + 0x30, U32(a + 0x2c));
        return;
    }
    uint32_t w8 = b4 & ((w21 & 0x40u) ? 0xfffffebfu : 0xffffffffu);
    const uint32_t m1 = w21 & 0x614cu;
    w8 &= ~m1;
    if (m1) W32(a + 0xb4, w8);
    if (const uint32_t m2 = w21 & 0x600u) {
        w8 &= ~m2;
        W32(a + 0xb4, w8);
        ClearCommand(bt, a);
    }
    if (w21 & 3u) W32(a + 0xb4, U32(a + 0xb4) & 0xfffffffcu);
    if (w21 & 0x1000u) {
        const uint32_t v = U32(a + 0xb4);
        W32(a + 0x1c4, 0);
        W32(a + 0x22c, 0);
        W32(a + 0xb4, v & ~0x1000u);
        ClearCommand(bt, a);
    }
    if (w21 & 0x800u) {
        const uint32_t v = U32(a + 0xb4);
        W64(a + 0x230, 0);
        W32(a + 0xb4, v & ~0x800u);
        ClearCommand(bt, a);
    }
    if (const uint32_t m3 = w21 & 0x30u) {
        W32(a + 0xb4, U32(a + 0xb4) & ~m3);
        W32(a + 0xbc, U32(a + 0xbc) | 0x4000u);
    }
}

// PARITY: VERIFIED BattleClass::SetMagicStatus @ 0x3a32c4..0x3a3774 (table 0x318503); emu_btlact
int32_t SetMagicStatus(Battle &bt, uint8_t *a, int32_t st, int32_t turns) {
    if ((U32(a + 0x98) >> (static_cast<uint32_t>(st) & 31u)) & 1u) return 0;
    if (static_cast<uint32_t>(st) > 0x11u) return 0;
    const int32_t S = S32(bt.b.data() + 0x7de0);  // the ATB speed
    const int32_t span = MulS(S, turns);
    // The +0x138 / +0x140 / +0x144 / +0x14c up / down steps: the percentage
    // to `pct`; the count `off` takes `span` when the step changed the
    // percentage the right way, else only when longer.
    const auto step = [&](size_t pct_off, int32_t pct, bool up, size_t off) -> int32_t {
        const int32_t was = S32(a + pct_off);
        const bool moved = up ? was < pct : was > pct;
        W32(a + pct_off, static_cast<uint32_t>(pct));
        if (!moved && span <= S32(a + off)) return 0;
        W32(a + off, static_cast<uint32_t>(span));
        return moved ? 1 : 0;
    };
    // The +0xb8 bit counts (13 / 14 / 15): set the bit; the count takes `span`
    // when the bit was set already or `span` is longer; returns the old bit.
    const auto flag = [&](uint32_t bit, size_t off) -> int32_t {
        const uint32_t b8 = U32(a + 0xb8);
        W32(a + 0xb8, b8 | bit);
        if (!(b8 & bit) && span <= S32(a + off)) return 0;
        W32(a + off, static_cast<uint32_t>(span));
        return (b8 & bit) ? 1 : 0;
    };
    switch (st) {
        case 0:
            if (a[0x95] & 0x20) return 0;
            W32(a + 0xb4, U32(a + 0xb4) | 0x2000u);
            return 1;
        case 1: return step(0x138, 0x18, true, 0x1b4);
        case 2: return step(0x138, 8, false, 0x1b4);
        case 3: {  // 0x3a33a4
            W32(a + 0xb8, U32(a + 0xb8) | 2u);
            if (span > S32(a + 0x1b0)) W32(a + 0x1b0, static_cast<uint32_t>(span));
            ClearCommand(bt, a);
            ClsChrGuard(bt, a);
            if (U32(a + 0xb8) & (1u << 23)) W32(a + 0xb8, U32(a + 0xb8) & 0xff7fffffu);
            if (U32(a + 0xc0) & 0x100u) W32(a + 0xc0, U32(a + 0xc0) & 0xfffffeffu);
            return 1;
        }
        case 4: {
            const uint32_t b8 = U32(a + 0xb8);
            if (!(b8 & 0x80u)) {
                W32(a + 0xb8, b8 | 0x80u);
                W32(a + 0x1c8, static_cast<uint32_t>(S));
            }
            W32(a + 0x1cc, static_cast<uint32_t>(turns));
            return (b8 & 0x80u) ? 0 : 1;
        }
        case 5: {
            const uint32_t b8 = U32(a + 0xb8);
            if (!(b8 & 0x40u)) {
                W32(a + 0xb8, b8 | 0x40u);
                W32(a + 0x1d0, static_cast<uint32_t>(Shl(S, 4) / 6));
            }
            W32(a + 0x1d4, static_cast<uint32_t>(turns));
            return (b8 & 0x40u) ? 0 : 1;
        }
        case 6: return step(0x140, 0x28, true, 0x1b8);
        case 7: return step(0x140, 0x18, false, 0x1b8);
        case 8: return step(0x144, 0x18, false, 0x1bc);
        case 9: return step(0x144, 0x28, true, 0x1bc);
        case 10: return step(0x14c, 0x18, false, 0x1c0);
        case 11: return step(0x14c, 0x28, true, 0x1c0);
        case 12: {
            const uint32_t b8 = U32(a + 0xb8);
            W32(a + 0xb8, b8 | 4u);
            W32(a + 0x1dc, static_cast<uint32_t>(Min(2, turns)));
            return (b8 >> 2) & 1;
        }
        case 13: return flag(0x20u, 0x1e0);
        case 14: return flag(0x8u, 0x1e4);
        case 15: return flag(0x10u, 0x1e8);
        case 16: {  // 0x3a353c
            ClearCommand(bt, a);
            ClsChrGuard(bt, a);
            uint32_t c0 = U32(a + 0xc0);
            if (c0 & 4u) {
                c0 &= 0xfffffffbu;
                W64(a + 0x204, 0);
                W32(a + 0xc0, c0);
                ClsWaitEffect(bt, a);
                c0 = U32(a + 0xc0);
            }
            if (c0 & 8u) {
                c0 &= 0xfffffff7u;
                W64(a + 0x20c, 0);
                W32(a + 0xc0, c0);
            }
            if (c0 & 0x10u) {
                c0 &= 0xffffffefu;
                W64(a + 0x214, 0);
                W32(a + 0xc0, c0);
            }
            InitATBWait(bt, a);
            return 1;
        }
        default: {  // 17: 0x3a36ac
            const uint32_t b8 = U32(a + 0xb8);
            if (b8 & 1u) {
                if (S32(a + 0x1f0) <= Min(99, turns)) return 1;
            } else {
                W32(a + 0xb8, b8 | 1u);
            }
            W32(a + 0x1ec, static_cast<uint32_t>(Shl(S, 5) / 5));
            W32(a + 0x1f0, static_cast<uint32_t>(Min(99, turns)));
            return 1;
        }
    }
}


// ---------------------------------------------------------------------------
// Milestone 39: adding statuses.

namespace {
// The absolute address of a BTLACT, for pointer compares (+0x4f0 == this):
// an image actor's, or a value no stored pointer equals for one outside.
// PARITY: GLUE-ADAPTER an address or a record of the original's memory
uint64_t SelfPtr(const Battle &bt, const uint8_t *act) {
    const uint8_t *b0 = bt.b.data();
    if (act >= b0 && act < b0 + kBattleSize) return bt.base + static_cast<uint64_t>(act - b0);
    if (act && act == bt.ext_act) return bt.ext_ptr;
    return ~0ull;
}
// The +0xb8 bit 21 / bit 28 and +0xc0 bit 20 clean-up AddStatus inlines twice
// (0x3a3088.. and 0x3a3228..).
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
void ClsWaitStatus(Battle &bt, uint8_t *a) {
    uint32_t b8 = U32(a + 0xb8);
    if (b8 & (1u << 21)) {
        W32(a + 0x638, 0);
        W32(a + 0x500, 0);
        W32(a + 0xb8, b8 & 0xffdfffffu);
        ClsWaitEffect(bt, a);
        b8 = U32(a + 0xb8);
    }
    if (b8 & (1u << 28)) W32(a + 0xb8, b8 & 0xefffffffu);
    if (U32(a + 0xc0) & (1u << 20)) W32(a + 0xc0, U32(a + 0xc0) & 0xffefffffu);
}
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
int32_t TimerQuarter(const Battle &bt, const uint8_t *a) { return DivPow2(CalcMyTimer(bt, a), 2); }
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
int32_t TimerFiveQuarters(const Battle &bt, const uint8_t *a) { return DivPow2(MulS(CalcMyTimer(bt, a), 5), 2); }
}  // namespace

// PARITY: VERIFIED BattleClass::ClsDeadChrStatus @ 0x39bf98..0x39c0d0; emu_btlact
void ClsDeadChrStatus(Battle &bt, uint8_t *a) {
    W32(a + 0x408, 0);
    ClsChrGuard(bt, a);
    uint32_t c0 = U32(a + 0xc0);
    if (c0 & 4u) {
        c0 &= 0xfffffffbu;
        W64(a + 0x204, 0);
        W32(a + 0xc0, c0);
        ClsWaitEffect(bt, a);
        c0 = U32(a + 0xc0);
    }
    if (c0 & 8u) {
        c0 &= 0xfffffff7u;
        W64(a + 0x20c, 0);
        W32(a + 0xc0, c0);
    }
    if (c0 & 0x10u) {
        c0 &= 0xffffffefu;
        W64(a + 0x214, 0);
        W32(a + 0xc0, c0);
    }
    const uint32_t b4 = U32(a + 0xb4), b8 = U32(a + 0xb8);
    W32(a + 0x138, 0x10);
    W32(a + 0x140, 0x20);
    W32(a + 0x144, 0x20);
    W32(a + 0xb4, b4 & 0xffff80f0u);
    W32(a + 0x14c, 0x20);
    if (S32(a + 0x14) == 1) W32(a + 0xb4, b4 & 0xffff80c0u);
    const uint32_t bc = U32(a + 0xbc);
    W32(a + 0xb0, 0);
    std::memset(a + 0x1b0, 0, 0xb0);
    W32(a + 0xa8, 100);  // rodata 0x6f718
    W32(a + 0xac, 0);
    W32(a + 0xb8, b8 & 0x430000u);
    W32(a + 0xbc, bc & 0x7ff8000u & 0xfc00ffffu);
    for (int bit = 0; bit != 0x12; ++bit)
        if ((U32(a + 0x9c) >> bit) & 1u) SetMagicStatus(bt, a, bit, 10);
}

// PARITY: VERIFIED BattleClass::AddSlowlyStone @ 0x38a760..0x38a82c (DeadBtlCharacter a hook); emu_btlact
int32_t AddSlowlyStone(Battle &bt, uint8_t *a, int32_t n) {
    const uint32_t b4 = U32(a + 0xb4);
    if (!(b4 & 0x100u)) {
        W32(a + 0x1f8, 0);
        W32(a + 0xb4, b4 | 0x100u);
    } else {
        const int32_t v = AddS(S32(a + 0x1f8), n);
        W32(a + 0x1f8, static_cast<uint32_t>(v));
        if (v >= 0x14) {  // 0x38a7a0: stone
            W32(a + 0xb4, b4 & 0xfffffeffu);
            if (S32(a + 0x14) == 1) {
                DeadBtlCharacter(bt, a, true);
                return 1;
            }
            ClsDeadChrStatus(bt, a);
            ClearCommand(bt, a);
            W32(a + 0xb4, U32(a + 0xb4) | 0x40u);
            return 1;
        }
    }
    W32(a + 0x1f4, static_cast<uint32_t>(TimerFiveQuarters(bt, a)));
    return 0;
}

// PARITY: VERIFIED BattleClass::AddStatus @ 0x3a2fd4..0x3a32c0 (CheckPlayerAutoCommand a hook); emu_btlact
int32_t AddStatus(Battle &bt, uint8_t *a) {
    uint32_t e4 = U32(a + 0xe4);
    if (e4 & 0x80u) {  // KO
        W32(a + 0x30, 0);
        return 0;
    }
    if (e4 & 0x40u) {  // stone
        if (S32(a + 0x14) == 1) {
            W32(a + 0x30, 0);
            return 0;
        }
        ClsDeadChrStatus(bt, a);
        ClearCommand(bt, a);
        W32(a + 0xb4, U32(a + 0xb4) | 0x40u);
        return 0;
    }
    if (e4 & 0x100u) {  // slow stone
        if (AddSlowlyStone(bt, a, 5)) {
            if (S32(a + 0x14) != 1) return 0;
            W32(a + 0x30, 0);
            return 1;
        }
        e4 = U32(a + 0xe4);
    }
    if (const uint32_t m = e4 & 0x600cu) {  // 0x3a306c
        W32(a + 0xb4, U32(a + 0xb4) | m);
        if (e4 & 8u) ClsWaitStatus(bt, a);
    }
    uint32_t w21 = U32(a + 0xe4);
    if (const uint32_t m = w21 & 0x600u) {  // stop / sleep
        W32(a + 0xb4, U32(a + 0xb4) | m);
        ClsChrGuard(bt, a);
        const int32_t base = U64(a + 0x4f0) == SelfPtr(bt, a) ? 9 : 8;
        if (w21 & 0x400u)
            W32(a + 0x238, static_cast<uint32_t>(SubS(AddS(base, bt.h->Rand(3)), 1)));
        else if (w21 & 0x200u)
            W32(a + 0x23c, static_cast<uint32_t>(base));
        const uint32_t conf = U32(a + 0xbc) & 0x380000u;
        ClearCommand(bt, a);
        if (conf) (void)CheckPlayerAutoCommand(bt, a);
    }
    w21 = U32(a + 0xe4);
    if (const uint32_t m = w21 & 3u) {  // 0x3a313c
        uint32_t v = U32(a + 0xb4) | m;
        if (v & 2u) v &= 0xfffffffeu;
        W32(a + 0xb4, v);
        const int32_t t = TimerFiveQuarters(bt, a);
        w21 = U32(a + 0xe4);
        W32(a + 0x1d8, static_cast<uint32_t>(t));
    }
    if (const uint32_t m = w21 & 0x1800u) {  // 0x3a317c
        ClsChrGuard(bt, a);
        if (w21 & 0x1000u) {
            const int32_t q = TimerQuarter(bt, a);
            W32(a + 0x22c, static_cast<uint32_t>(-0x6400));
            W32(a + 0x1c4, static_cast<uint32_t>(q));
        }
        if (w21 & 0x800u) {
            const int32_t q = TimerQuarter(bt, a);
            W32(a + 0x234, static_cast<uint32_t>(-0x6400));
            W32(a + 0x230, static_cast<uint32_t>(q));
        }
        W32(a + 0xb4, U32(a + 0xb4) | m);
        ClearCommand(bt, a);
        w21 = U32(a + 0xe4);
    }
    if (const uint32_t m = w21 & 0x30u) {  // 0x3a3204: toggled
        const uint32_t v = U32(a + 0xb4) ^ m;
        W32(a + 0xb4, v);
        W32(a + 0xbc, U32(a + 0xbc) | 0x4000u);
        if (v & 0x20u) ClsWaitStatus(bt, a);
    }
    return 0;
}


// PARITY: VERIFIED BattleClass::ResetAction @ 0x39c798..0x39c91c; emu_btlact
void ResetAction(Battle &bt, uint8_t *a) {
    uint8_t *B = bt.b.data();
    const int32_t id = S32(a + 4);
    int slot = -1;
    for (int k = 0; k < kActors && slot < 0; ++k)
        if (S32(B + 0x8138 + 4 * k) == id) slot = k;
    if (slot < 0) return;
    const int64_t at = 0x508 + 32 * static_cast<int64_t>(S32(a + 0x608));
    if (at >= 0 && at + 32 <= static_cast<int64_t>(kActSize)) std::memset(a + at, 0, 32);
    const int32_t n = S32(a + 0x608);
    W32(a + 0x608, static_cast<uint32_t>(SubS(n, 1)));
    if (n > 0) {
        if (a[0x504]) return;
    } else {  // 0x39c8dc
        const uint8_t pending = a[0x506];
        a[0x504] = 0;
        if (pending) {
            a[0x506] = 0;
            W32(B + 0x6ce8, static_cast<uint32_t>(SubS(S32(B + 0x6ce8), 1)));
        }
    }
    W32(B + 0x8138 + 4 * static_cast<size_t>(slot), 0xffffffffu);
    W32(B + 0x8134, static_cast<uint32_t>(SubS(S32(B + 0x8134), 1)));
    if (U32(B + 0x7df0) & 0x10000u) W32(B + 0x7df0, U32(B + 0x7df0) & 0xfffeffffu);
}

// PARITY: VERIFIED BattleClass::DeadBtlCharacter @ 0x389d34..0x389f3c (the script word / the sprite state are hooks); emu_btlact
void DeadBtlCharacter(Battle &bt, uint8_t *a, bool flag) {
    uint8_t *B = bt.b.data();
    if (a[0x62f]) return;
    if (flag && S32(a + 0x18) != -1) {  // 0x389d70: the battle script's death word
        if (bt.h->DeathScriptWord(S32(a + 0x18)) >= 0 && !(a[0xc1] & 2)) {
            W32(a + 0xbc, U32(a + 0xbc) | 0x10000000u);
            return;
        }
    }
    if (S32(a + 0x14) == 1) {  // 0x389dd4: an enemy
        if (!(a[0xbe] & 4)) {
            uint32_t c0 = U32(a + 0xc0);
            if (!(c0 & 0x80000u)) {
                if (!(a[0xb4] & 0x80)) {
                    AddEnemyDropData(bt, a);
                    c0 = U32(a + 0xc0);
                }
                W32(a + 0xc0, c0 & 0xfff7ffffu);
            }
        }
        if (ObjAnimating(bt, a)) {  // 0x389e18: the dying action
            int32_t action = 0x18;
            if (!a[0x628]) {
                const uint32_t bc = U32(a + 0xbc);
                if (bc & 0x10000u)
                    action = 0x1b;
                else if (bc & 0x20000u)
                    action = 0x17;
                else if ((a[0xa4] & 4) && !(bc & 0x40000u))
                    action = 0x19;
            }
            SetStartAction(bt, a, action, false);
        } else {
            ResetAction(bt, a);
            if (S32(a + 0x14) == 1) {  // 0x389e54
                W32(a + 0xb4, U32(a + 0xb4) | 0x80u);
                if (a[0x628])
                    ObjAnime(bt, a, 9);  // the death pose
                else
                    ObjStop(bt, a);
            }
        }
        W32(B + 0x7e00, static_cast<uint32_t>(SubS(S32(B + 0x7e00), 1)));
        W32(B + 0x7dec, U32(B + 0x7dec) | 0x4000u);
    }
    W32(a + 0x30, 0);  // 0x389ee8
    ClsDeadChrStatus(bt, a);
    W32(a + 0xb4, U32(a + 0xb4) | 0x80u);
    if (S32(a + 0x14) == 0) CallSetBtlPlayerModel(bt, a);  // 0x389f08..0x389f14
    ClearCommand(bt, a);
    InitATBWait(bt, a);
}


// ---------------------------------------------------------------------------
// Milestone 40.

// PARITY: VERIFIED BattleClass::ReturnBtlCharacter @ 0x39c23c..0x39c308 (SetBtlPlayerModel: emu_btlmodel); emu_btlact
void ReturnBtlCharacter(Battle &bt, uint8_t *a) {
    uint8_t *B = bt.b.data();
    W32(a + 0xb4, U32(a + 0xb4) & 0xffffff7fu);
    int32_t action;
    if (S32(a + 0x14) == 1) {
        W32(B + 0x7e00, Add(S32(B + 0x7e00), 1));
        W32(B + 0x7dec, U32(B + 0x7dec) | 0x4000u);
        action = 0x16;
    } else {
        W32(a + 0x638, 0);
        action = 0x10;
    }
    SetStartAction(bt, a, action, false);
    ClsDeadChrStatus(bt, a);
    const int32_t mx = S32(a + 0x2c), hp = S32(a + 0x30);
    W32(a + 0xb8, (U32(a + 0xb8) & ~(1u << 29)) | (hp <= DivPow2(mx, 3) ? 1u << 29 : 0u));
    if (S32(a + 0x14) == 0) CallSetBtlPlayerModel(bt, a);  // 0x39c2dc..0x39c2e8
    ClearCommand(bt, a);
    InitATBWait(bt, a);
}


// ---------------------------------------------------------------------------
// Milestone 41: statuses over time.

namespace {
// The damage display's target list (StartDamageAction @ 0x38ab10's loop,
// inlined by CheckMagicStatusInterval / CheckChrStatusInterval): +0x7e9c..
// +0x7f07 cleared, then +0x7ea0 + 8i = the +0x7f10 target (or its +0x7f80
// stand-in when the target has +0xbc bit 2) and +0x7e9c = the count.
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
void BuildDamageTargets(Battle &bt) {
    uint8_t *B = bt.b.data();
    std::memset(B + 0x7e9c, 0, 0x6c);
    const int32_t n = S32(B + 0x7f08);
    if (n < 1) return;
    for (int32_t i = 0; i < n; ++i) {
        const size_t o = 8 * static_cast<size_t>(i);
        if (0x7f80 + o + 8 > kBattleSize) break;
        uint64_t p = U64(B + 0x7f10 + o);
        if (EntryAct(bt, p)[0xbc] & 4) p = U64(B + 0x7f80 + o);
        W64(B + 0x7ea0 + o, p);
    }
    W32(B + 0x7e9c, static_cast<uint32_t>(n));
}
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
void ShowDamage(Battle &bt) {  // +0x7db0 = 1 (halfword), +0x7db4 = 1 when +0x6e7c is clear
    uint8_t *B = bt.b.data();
    const uint8_t flag = B[0x6e7c];
    B[0x7db0] = 1;
    B[0x7db1] = 0;
    if (!flag) {
        B[0x7db4] = 1;
        B[0x7db5] = 0;
    }
}
// The 1 / 6 / 8 / 10 counts: back to `pct` when the count runs out.
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
int32_t StepBack(uint8_t *a, size_t count, size_t pct_off, int32_t pct) {
    const int32_t c = S32(a + count);
    if (c <= 0 && S32(a + pct_off) == pct) return 0;
    W32(a + count, static_cast<uint32_t>(SubS(c, 1)));
    if (c > 1) return 0;
    W32(a + pct_off, static_cast<uint32_t>(pct));
    return 1;
}
// The 13 / 14 / 15 counts: the +0xb8 bit off at 0.
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
int32_t FlagCount(uint8_t *a, size_t count, uint32_t bit) {
    const int32_t c = S32(a + count);
    if (c < 1) return 0;
    W32(a + count, static_cast<uint32_t>(c - 1));
    if (c - 1 != 0) return 0;
    W32(a + 0xb8, U32(a + 0xb8) & ~bit);
    return 1;
}
}  // namespace

// PARITY: VERIFIED BattleClass::CheckMagicStatusInterval @ 0x38a308..0x38a75c (table 0x318107); emu_btlact
int32_t CheckMagicStatusInterval(Battle &bt, uint8_t *a, int32_t st) {
    uint8_t *B = bt.b.data();
    const int32_t speed = S32(B + 0x7de0);
    switch (st) {
        case 1: return StepBack(a, 0x1b4, 0x138, 0x10);
        case 3: {
            const uint32_t b8 = U32(a + 0xb8);
            if (!(b8 & 2u)) return 0;
            const int32_t c = S32(a + 0x1b0);
            W32(a + 0x1b0, static_cast<uint32_t>(SubS(c, 1)));
            if (c > 1) return 0;
            W32(a + 0xb8, b8 & 0xfffffffdu);
            return 1;
        }
        case 4: {  // 0x38a3a4: regen
            if (!(a[0xb8] & 0x80)) return 0;
            const int32_t c = S32(a + 0x1c8);
            W32(a + 0x1c8, static_cast<uint32_t>(SubS(c, 2)));
            if (c > 1) return 0;
            W32(a + 0xc8, static_cast<uint32_t>(Max(DivPow2(S32(a + 0x2c), 6), 1)));
            W32(a + 0xbc, U32(a + 0xbc) | 0x11u);
            BuildDamageTargets(bt);
            ShowDamage(bt);
            const int32_t left = S32(a + 0x1cc);
            W32(a + 0x1cc, static_cast<uint32_t>(SubS(left, 1)));
            if (left > 1)
                W32(a + 0x1c8, static_cast<uint32_t>(speed));
            else
                W32(a + 0xb8, U32(a + 0xb8) & 0xffffff7fu);
            return 3;
        }
        case 5: {  // 0x38a458: poison
            if (!(a[0xb8] & 0x40)) return 0;
            const int32_t c = S32(a + 0x1d0);
            W32(a + 0x1d0, static_cast<uint32_t>(SubS(c, 0x10)));
            if (c > 0x10) return 0;
            int32_t hp = SubS(S32(a + 0x30), Max(DivPow2(S32(a + 0x2c), 7), 1));
            W32(a + 0x30, static_cast<uint32_t>(hp));
            if (hp <= 0) {
                W32(a + 0x30, 0);
                hp = 0;
                if (!a[0x62f]) {  // 0x38a720: dies
                    if (S32(a + 0x14) == 1) {
                        W32(a + 0xbc, U32(a + 0xbc) | 0x20000u);
                        DeadBtlCharacter(bt, a, true);
                    } else if (S32(a + 0x14) == 0) {
                        DeadBtlCharacter(bt, a, true);
                        SetChrWaitAnim(bt, a);
                    }
                    return 2;
                }
            }
            const uint32_t b8 = U32(a + 0xb8);
            const uint32_t nb8 = (b8 & ~(1u << 29)) | (hp <= DivPow2(S32(a + 0x2c), 3) ? 1u << 29 : 0u);
            W32(a + 0xb8, nb8);
            if (nb8 != b8) SetChrWaitAnim(bt, a);
            const int32_t left = S32(a + 0x1d4);
            W32(a + 0x1d4, static_cast<uint32_t>(SubS(left, 1)));
            if (left > 1) {
                W32(a + 0x1d0, static_cast<uint32_t>(Shl(speed, 4) / 6));
                return 0;
            }
            W32(a + 0xb8, U32(a + 0xb8) & 0xffffffbfu);
            return 1;
        }
        case 6: return StepBack(a, 0x1b8, 0x140, 0x20);
        case 8: return StepBack(a, 0x1bc, 0x144, 0x20);
        case 10: return StepBack(a, 0x1c0, 0x14c, 0x20);
        case 13: return FlagCount(a, 0x1e0, 0x20u);
        case 14: return FlagCount(a, 0x1e4, 0x8u);
        case 15: return FlagCount(a, 0x1e8, 0x10u);
        case 17: {  // 0x38a60c: doom
            const uint32_t b8 = U32(a + 0xb8);
            if ((b8 & 3u) != 1u) return 0;
            const int32_t v = SubS(S32(a + 0x1ec), S32(a + 0x138));
            W32(a + 0x1ec, static_cast<uint32_t>(v));
            if (v > 0) return 0;
            const int32_t left = S32(a + 0x1f0);
            W32(a + 0x1f0, static_cast<uint32_t>(SubS(left, 1)));
            if (left <= 0) {
                W32(a + 0xb8, b8 & 0xfffffffeu);
                DeadBtlCharacter(bt, a, true);
                return 2;
            }
            W32(a + 0x1ec, static_cast<uint32_t>(Shl(speed, 5) / 5));
            return 0;
        }
        default: return 0;
    }
}

// PARITY: VERIFIED BattleClass::CheckChrStatusInterval @ 0x389370..0x389c70 (palette flashes / SetChrWaitAnim presentation); emu_btlact
int32_t CheckChrStatusInterval(Battle &bt) {
    uint8_t *B = bt.b.data();
    Hooks &h = *bt.h;
    bool any = false;
    {  // 0x389390: the field flash timer
        const int32_t t = S32(B + 0x15c);
        if (t >= 1) {
            W32(B + 0x15c, static_cast<uint32_t>(SubS(t, 0x10)));
            if (!(static_cast<uint32_t>(t) > 0x10u)) {
                W32(B + 0x15c, 0);
                h.BgStatusFlash();  // (the palette flash of every set bit: game/battle_palette.cpp)
                for (int bit = 0; bit < 8; ++bit)
                    if ((U32(B + 0x154) >> bit) & 1u) B[0x20] = 1;
                W32(B + 0x7df8, static_cast<uint32_t>(Max(S32(B + 0x7df8), 8)));
                W32(B + 0x7df4, U32(B + 0x7df4) | 2u);
                return 1;
            }
        }
    }
    const auto timer = [B](size_t off) {  // the +0x14c / +0x150 side ticks
        const int32_t t = S32(B + off);
        if (t < 1) return false;
        W32(B + off, static_cast<uint32_t>(SubS(t, 0x10)));
        if (static_cast<uint32_t>(t) > 0x10u) return false;
        W32(B + off, static_cast<uint32_t>(Shl(S32(B + 0x7de0), 2)));
        return true;
    };
    const bool hp_tick = timer(0x14c);
    const bool mp_tick = timer(0x150);
    for (int k = 0; k < kActors; ++k) {
        uint8_t *a = bt.Act(k);
        if (!a[0] || (a[0xb4] & 0xc0) || (a[0xb9] & 0xc)) continue;
        const int64_t side = S32(a + 0x14);
        if (hp_tick) {  // 0x389534
            const int32_t v = BattleS32(bt, 0x120 + side * 0x18);
            const int32_t mx = S32(a + 0x2c);
            int32_t hp;
            bool dead = false;
            if (v < 0) {
                hp = AddS(S32(a + 0x30), Min(MulS(mx, v) / 255, -1));
                W32(a + 0x30, static_cast<uint32_t>(hp));
                if (hp <= 0) {
                    W32(a + 0x30, 0);
                    hp = 0;
                    if (!a[0x62f]) {
                        DeadBtlCharacter(bt, a, true);
                        any = true;
                        if (S32(a + 0x14) == 0) SetChrWaitAnim(bt, a);
                        dead = true;
                    }
                }
            } else if (v == 0) {
                hp = S32(a + 0x30);
            } else {
                hp = AddS(S32(a + 0x30), Max(MulS(mx, v) / 255, 1));
                if (hp > mx) hp = mx;
                W32(a + 0x30, static_cast<uint32_t>(hp));
            }
            if (dead) continue;
            const uint32_t b8 = U32(a + 0xb8);
            const uint32_t nb8 = (b8 & ~(1u << 29)) | (hp <= DivPow2(S32(a + 0x2c), 3) ? 1u << 29 : 0u);
            W32(a + 0xb8, nb8);
            if (nb8 != b8) SetChrWaitAnim(bt, a);
        }
        if (mp_tick) {  // 0x389674
            const int32_t v = BattleS32(bt, 0x124 + side * 0x18);
            const int32_t mx = S32(a + 0x34);
            if (v < 0) {
                const int32_t mp = AddS(S32(a + 0x38), Min(MulS(mx, v) / 255, -1));
                W32(a + 0x38, static_cast<uint32_t>(mp < 0 ? 0 : mp));
            } else if (v > 0) {
                const int32_t mp = AddS(S32(a + 0x38), Max(MulS(mx, v) / 255, 1));
                W32(a + 0x38, static_cast<uint32_t>(mp < mx ? mp : mx));
            }
        }
        for (int bit = 0; bit != 0x12; ++bit)
            if ((U32(a + 0x9c) >> bit) & 1u) SetMagicStatus(bt, a, bit, 10);
        bool redraw = false;  // w23
        for (int st = 0; st < 0x12; ++st) {
            const int32_t r = CheckMagicStatusInterval(bt, a, st);
            if (r == 3) {
                any = true;
                B[0x7db3] = 1;
            } else if (r == 2) {
                any = true;
                redraw = true;
            } else if (r == 1) {
                redraw = true;
            }
        }
        if (!(a[0xb8] & 2)) {  // 0x3897c8
            uint32_t b4 = U32(a + 0xb4);
            if (b4 & 0x100u) {  // slow stone
                const int32_t v = SubS(S32(a + 0x1f4), S32(a + 0x138));
                W32(a + 0x1f4, static_cast<uint32_t>(v));
                if (v <= 0) {
                    if (AddSlowlyStone(bt, a, 1)) {
                        if (S32(a + 0x14) == 1) any = any || a[0x504] != 0;
                        SetChrWaitAnim(bt, a);
                        continue;
                    }
                    b4 = U32(a + 0xb4);
                    redraw = true;
                }
            }
            if (b4 & 0x1000u) {  // 0x3897f0
                const int32_t v = SubS(S32(a + 0x1c4), S32(a + 0x138));
                W32(a + 0x1c4, static_cast<uint32_t>(v));
                if (v <= 0) {
                    const int32_t r = h.Rand(10000);
                    const int32_t w9 = S32(a + 0x22c);
                    if (w9 > 0x1387f || r < DivPow2(w9, 5)) {
                        W32(a + 0x1c4, 0);
                        redraw = true;
                        W32(a + 0x22c, 0);
                        b4 = U32(a + 0xb4) & 0xffffefffu;
                        W32(a + 0xb4, b4);
                    } else {
                        W32(a + 0x1c4, static_cast<uint32_t>(DivPow2(CalcMyTimer(bt, a), 2)));
                        const int32_t w0 = Max(0, StatusBoost(a, 0x40, 0x244));
                        W32(a + 0x22c, Add(S32(a + 0x22c), DivPow2(AddS(MulS(w0, 100), 0xc800), 4)));
                        b4 = U32(a + 0xb4);
                    }
                }
            }
            if (b4 & 0x800u) {  // 0x38990c
                const int32_t v = SubS(S32(a + 0x230), S32(a + 0x138));
                W32(a + 0x230, static_cast<uint32_t>(v));
                if (v <= 0) {
                    const int32_t r = h.Rand(10000);
                    const int32_t w10 = S32(a + 0x234);
                    if (w10 > 0x13887 || r < DivPow2(w10, 5)) {
                        redraw = true;
                        W64(a + 0x230, 0);
                        b4 = U32(a + 0xb4) & 0xfffff7ffu;
                        W32(a + 0xb4, b4);
                    } else {
                        W32(a + 0x230, static_cast<uint32_t>(DivPow2(CalcMyTimer(bt, a), 2)));
                        W32(a + 0x234, Add(S32(a + 0x234), DivPow2(AddS(MulS(S32(a + 0x48), 100), 0xc800), 4)));
                        b4 = U32(a + 0xb4);
                    }
                }
            }
            if (b4 & 3u) {  // 0x389a90: the poison-style damage tick
                const int32_t v = SubS(S32(a + 0x1d8), S32(a + 0x138));
                W32(a + 0x1d8, static_cast<uint32_t>(v));
                if (v <= 0) {
                    const int32_t div = (b4 & 2u) ? 8 : 16;
                    const int32_t mx = S32(a + 0x2c);
                    const int32_t base = SDiv(mx, div);
                    const int32_t w0 = Max(0, StatusBoost(a, 0x40, 0x244));
                    const int64_t prod = static_cast<int64_t>(MulS(w0, mx)) * static_cast<int64_t>(static_cast<int32_t>(0xae147ae1u));
                    const int32_t q = (static_cast<int32_t>(static_cast<uint64_t>(prod) >> 32) >> 10) +
                                      static_cast<int32_t>(static_cast<uint64_t>(prod) >> 63);
                    const int32_t dmg = Max(AddS(q, base), 1);
                    W32(a + 0xc8, static_cast<uint32_t>(NegS(dmg)));
                    W32(a + 0xbc, U32(a + 0xbc) | 0x11u);
                    const int32_t t = CalcMyTimer(bt, a);
                    BuildDamageTargets(bt);
                    W32(a + 0x1d8, static_cast<uint32_t>(DivPow2(MulS(t, 5), 2)));
                    any = true;
                    ShowDamage(bt);
                }
            }
        }
        if (redraw) SetChrWaitAnim(bt, a);  // 0x389c1c
    }
    return any ? 1 : 0;
}


// ---------------------------------------------------------------------------
// Milestone 42: the scheduler.

// PARITY: VERIFIED BattleClass::CheckEnemyAutoAction @ 0x38c324..0x38c448 (the battle-script word a hook); emu_btlact
int32_t CheckEnemyAutoAction(Battle &bt, uint8_t *a) {
    const uint32_t b4 = U32(a + 0xb4);
    int32_t action;
    if (b4 & 0x200u) {  // 0x38c3a0
        W32(bt.b.data() + 0x81c4, 1);
        action = (b4 & 0x400u) && bt.h->Rand(9999) < 7000 ? 6 : 2;
    } else {
        if (!(b4 & 0x400u)) return 0;
        const int32_t id = S32(a + 0x18);
        if (id != -1 && bt.h->AutoActionScriptWord(id) >= 0) return 0;
        W32(bt.b.data() + 0x81c4, 1);  // 0x38c3e4
        action = bt.h->Rand(9999) < 7000 ? 6 : 2;
    }
    W32(a + 0x434, static_cast<uint32_t>(action));
    W64(a + 0x448, 0);
    W32(a + 0x41c, 0);  // rodata 0x6f3e8 = {0, 1}
    W32(a + 0x420, 1);
    return 1;
}

// PARITY: VERIFIED BattleClass::CheckBattleEnd @ 0x388ff0..0x389118 (EndBattleMenu a hook); emu_btlact
int32_t CheckBattleEnd(Battle &bt) {
    uint8_t *B = bt.b.data();
    int32_t party = 0, enemies = 0;
    for (int k = 0; k < kActors; ++k) {
        const uint8_t *a = bt.Act(k);
        if (!a[0] || (a[0xb4] & 0xc0)) continue;
        if (S32(a + 0x14) == 0)
            ++party;
        else
            ++enemies;
    }
    if (party >= 1 && enemies >= 1) return 0;
    const bool won = party >= 1;
    B[0x7c4c] = 0;
    EndBattleMenu(bt, false);
    const uint32_t f = U32(B + 0x7dec);
    B[0x6e0c] = 0;
    W32(B + 0x7dec, f | (won ? 0x100u : 0x200u));
    std::memset(B + 0x6dfc, 0, 16);  // rodata 0x6fb20 / 0x6f890 = {3 / 4, 0, 0, 0}
    W32(B + 0x6dfc, won ? 3u : 4u);
    if (won)
        for (int32_t k = 0; k < bt.party_slots && k < kActors; ++k) SetChrStatusNoDisp(bt, bt.Act(k));
    return 1;
}

// PARITY: VERIFIED BattleClass::BattleScaduleMain @ 0x38fd44..0x39055c (the battle-script VM, the menu and CheckEnemyPosition are hooks); emu_btlact
void BattleScaduleMain(Battle &bt) {
    uint8_t *B = bt.b.data();
    Hooks &h = *bt.h;
    bool hold = false;  // w23
    // 0x38fd78: the wait-mode / menu holds.
    const auto menu_check = [&]() {
        if (!B[0x6e0d] || bt.wait_mode != 0) {
            hold = false;
        } else if (B[0x7c4c]) {
            hold = true;
        } else {
            hold = S32(B + 0x6e18) > 1;
        }
    };
    if (B[0x7dec] & 1) {
        bool all_held = true;
        if (!(B[0x7de8] & 0x10) && bt.party_slots >= 1) {
            int32_t able = 0, waiting = 0;
            for (int32_t k = 0; k < bt.party_slots && k < kActors; ++k) {
                const uint8_t *a = bt.Act(k);
                if (!a[0] || (U16(a + 0xb4) & 0x1ec0u) || (a[0xb8] & 2)) continue;
                ++able;
                if (U32(a + 0xb8) & 0x20400u) ++waiting;
            }
            if (able != waiting) {
                for (int32_t k = 0; k < bt.party_slots && k < kActors; ++k) {
                    const uint8_t *a = bt.Act(k);
                    if (!a[0] || (U16(a + 0xb4) & 0x1ec0u) || (a[0xb8] & 2)) continue;
                    all_held = false;
                    break;
                }
            }
        }
        if (all_held)
            hold = true;
        else
            menu_check();
    } else {
        menu_check();
    }
    if (!B[0x8b8c]) {  // 0x38ff28: each actor's start script, once
        for (int k = 0; k < kActors; ++k) {
            if (B[0x8b8d + static_cast<size_t>(k)]) continue;
            B[0x8b8d + static_cast<size_t>(k)] = 1;
            uint8_t *a = bt.Act(k);
            if (!a[0]) continue;
            if (h.StartScript(a, 0, S32(a + 0x18))) {
                W32(B + 0x7df0, U32(B + 0x7df0) | 1u);
                return;
            }
        }
    }
    {  // 0x38ff04: the turn script
        const int32_t turn = S32(B + 0x8bc0);
        if (!(turn < 1 || hold)) {
            uint8_t *first = nullptr;
            for (int k = 0; k < kActors && !first; ++k)
                if (bt.Act(k)[0]) first = bt.Act(k);
            if (first && h.StartScript(first, 100, turn)) {
                W32(B + 0x7df0, U32(B + 0x7df0) | 4u);
                if (h.BattleScriptExec()) return;
            }
        }
    }
    W32(B + 0x7df0, U32(B + 0x7df0) & 0xfffffffbu);  // 0x390100
    if (!h.CalcBattleFieldParamOverride()) CalcBattleFieldParam(bt);
    for (int k = 0; k < kActors; ++k) {  // the +0xbc bit 28 scripts
        uint8_t *a = bt.Act(k);
        if (!a[0] || !(U32(a + 0xbc) & 0x10000000u)) continue;
        W32(a + 0xbc, U32(a + 0xbc) & 0xefffffffu);
        if (!h.StartScript(a, 3, S32(a + 0x18))) continue;
        W32(a + 0xc0, U32(a + 0xc0) | 0x200u);
        if (h.BattleScriptExec()) return;
    }
    if (CheckCounter(bt)) return;
    if (CheckBattleEnd(bt) || hold) return;
    if (CheckChrStatusInterval(bt)) return;
    // 0x3901d4: the frame count, then the command queue's head.
    W32(B + 0x7dc0, Add(S32(B + 0x7dc0), 1));
    {
        const int32_t head = S32(B + 0x8058), tail = S32(B + 0x805c);
        if (head != tail) {
            const int64_t at = 0x8060 + 8 * static_cast<int64_t>(head);
            uint64_t p = 0;
            if (at >= 0 && at + 8 <= static_cast<int64_t>(kBattleSize)) {
                p = U64(B + at);
                W64(B + at, 0);
            }
            W32(B + 0x8058, static_cast<uint32_t>(Next13(head)));
            const int k = bt.ActorOf(p);
            if (k >= 0) {
                uint8_t *a = bt.Act(k);
                if (!(U16(a + 0xb4) & 0x18c0u) && !(a[0xb8] & 2) && S32(a + 0x1b0) <= 0 && (a[0xbe] & 0x20)) {
                    W32(B + 0x7df0, U32(B + 0x7df0) & 0xfffffffeu);  // 0x390428: the action starts
                    if (S32(a + 0x14) == 1) {
                        if (CheckEnemyAutoAction(bt, a))
                            SetStartAction(bt, a, 0x12, false);
                        else
                            (void)h.StartScript(a, 4, S32(a + 0x18));
                        W32(B + 0x7e80, static_cast<uint32_t>(SubS(S32(B + 0x7e80), 1)));
                    } else if (S32(a + 0x14) == 0) {  // the chosen command becomes the action
                        uint8_t src[0x60];
                        std::memcpy(src, a + 0x474, sizeof src);  // +0x474..+0x4d3
                        const auto from = [&src](size_t off) { return src + (off - 0x474); };
                        std::memcpy(a + 0x434, from(0x490), 8);
                        std::memset(a + 0x46c, 0xff, 8);
                        std::memcpy(a + 0x424, from(0x47c), 8);
                        std::memcpy(a + 0x418, from(0x474), 4);
                        std::memcpy(a + 0x42c, from(0x484), 4);
                        std::memcpy(a + 0x43c, from(0x498), 4);
                        std::memcpy(a + 0x458, from(0x4b0), 8);
                        std::memcpy(a + 0x430, from(0x488), 4);
                        std::memcpy(a + 0x440, from(0x49c), 4);
                        std::memcpy(a + 0x448, from(0x4a0), 16);
                        std::memcpy(a + 0x460, from(0x4b8), 8);
                        W32(a + 0x41c, 0);
                        std::memcpy(a + 0x420, from(0x478), 4);
                        std::memcpy(a + 0x468, from(0x4d0), 4);
                        SetStartAction(bt, a, 10, false);
                        W32(a + 0x19c, Add(S32(a + 0x19c), 1));
                    }
                    W32(a + 0xbc, U32(a + 0xbc) | 0x2000000u);
                    if (!h.CheckEnemyPositionOverride()) CheckEnemyPosition(bt);
                    return;
                }
            }
        }
    }
    // 0x390258: the ATB counters.
    for (int k = 0; k < kActors; ++k) {
        uint8_t *a = bt.Act(k);
        if (!a[0] || (U16(a + 0xb4) & 0x18c0u) || (a[0xb8] & 2) || S32(a + 0x1b0) > 0) continue;
        const uint32_t bc = U32(a + 0xbc);
        if (bc & 0x200000u) continue;
        const int64_t side = S32(a + 0x14);
        const int32_t wait = S32(a + 0x138);
        const int32_t step = Max(0, AddS(MulDiv100(BattleS32(bt, 0x130 + side * 0x18), wait), wait));
        if (bc & 0x100000u) {  // 0x3903b0: the second count, then the command queue
            const int32_t v = AddS(S32(a + 0x410), step);
            W32(a + 0x410, static_cast<uint32_t>(v));
            if (v < S32(a + 0x414)) continue;
            W32(a + 0xbc, U32(a + 0xbc) & 0xffefffffu);
            AddCommandQueue(bt, SelfPtr(bt, a));
            W32(a + 0xbc, U32(a + 0xbc) | 0x200000u);
            continue;
        }
        if (bc & 0x80000u) continue;
        const int32_t v = AddS(S32(a + 0x408), step);
        W32(a + 0x408, static_cast<uint32_t>(v));
        if (v < S32(a + 0x40c)) continue;
        if (S32(a + 0x14) != 0) {  // 0x390274
            W32(a + 0x410, 0);
            W32(a + 0x414, static_cast<uint32_t>(DivPow2(S32(B + 0x7de0), 3)));
            W32(a + 0xbc, U32(a + 0xbc) | 0x100000u);
            continue;
        }
        if (U32(a + 0xb8) & 0x200000u) {  // 0x39035c
            W32(a + 0x638, 0);
            W32(a + 0x500, 0);
            W32(a + 0xb8, U32(a + 0xb8) & 0xffdfffffu);
            ClsWaitEffect(bt, a);
            SetChrWaitAnim(bt, a);
        }
        if (CheckPlayerAutoCommand(bt, a)) continue;
        AddMenuQueue(bt, SelfPtr(bt, a));
        W32(a + 0xbc, U32(a + 0xbc) | 0x80000u);
    }
}

}  // namespace ffd::game::btl

namespace ffd::game::btl {

// ---------------------------------------------------------------------------
// Milestone 43: the command a player (or the auto command) picks.

// PARITY: VERIFIED BattleClass::SetCommand @ 0x38b220..0x38b578 (SetChrWaitAnim a hook; the _sprintf debug line dropped); emu_btlact
void SetCommand(Battle &bt, uint8_t *a, int32_t cmd) {
    W32(a + 0xbc, U32(a + 0xbc) & 0xfff7ffffu);
    if (a[0xb4] & 0xc0) return;
    W32(a + 0x474, static_cast<uint32_t>(cmd));
    const uint8_t *rec = Rec(bt.g->t->command, 0x30, cmd);  // GameClass::GetCommandAbilityData
    int32_t t = CalcMyTimer(bt, a);
    const uint8_t f = rec[0x12];
    if (f & 1) {
    } else if (f & 2) {  // 0x38b340
        t = static_cast<int32_t>(U32(bt.b.data() + 0x7de0) << 4);
    } else if (f & 4) {  // the spells' cast time (+0x478 count, +0x47c ids)
        int32_t mx = 0;
        if (S32(a + 0x478) >= 1) {
            int64_t i = 0;
            int32_t sum = 0;
            do {
                const uint8_t *m = MagicRec(bt, S32(a + 0x47c + 4 * i));  // GameClass::GetMgcData
                const int32_t v = MulDiv100(t, static_cast<int16_t>(U16(m + 0x1c)));
                ++i;
                sum = static_cast<int32_t>(static_cast<uint32_t>(v) + static_cast<uint32_t>(sum));
                mx = v > mx ? v : mx;
            } while (i < static_cast<int64_t>(S32(a + 0x478)));
            const uint32_t n = static_cast<uint32_t>(i);
            if (n >= 2u) mx = Max(mx, MulDiv100(sum, 125) / static_cast<int32_t>(n));
        }
        t = mx;  // (GameClass::_sprintf of the value: a debug line)
    }
    int32_t v = MulDiv100(t, static_cast<int16_t>(U16(rec + 0x10)));  // 0x38b370
    if (a[0xb5] & 6) v = Max(v, t / 4);
    if (a[0] && S32(a + 0x14) == 0) {
        const int32_t p = Min(100, Max(0, static_cast<int32_t>(100u - U32(MemberBytes(bt, a) + 0x14c))));
        v = Max(0, MulDiv100(p, v));
    }
    uint32_t b8 = U32(a + 0xb8);
    W32(a + 0x414, static_cast<uint32_t>(v));
    W32(a + 0x410, 0);
    W32(a + 0x13c, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(U16(rec + 0x14)))));
    W32(a + 0xbc, U32(a + 0xbc) | 0x100000u);
    if (b8 & 0x3000000u) W32(a + 0xb8, b8 &= 0xfcffffffu);
    if ((b8 & 0x100000u) && S32(a + 0x474) != 3) W32(a + 0xb8, b8 &= 0xffefffffu);
    if (!(a[0xc0] & 4)) {
        ClsWaitEffect(bt, a);
        b8 = U32(a + 0xb8);
    }
    if (b8 & 0x200000u) {  // 0x38b4d0
        W32(a + 0x638, 0);
        W32(a + 0x500, 0);
        W32(a + 0xb8, b8 & 0xffdfffffu);
        ClsWaitEffect(bt, a);
        b8 = U32(a + 0xb8);
    }
    if (b8 & 0x800000u) W32(a + 0xb8, b8 &= 0xff7fffffu);
    uint32_t c0 = U32(a + 0xc0);
    if (c0 & 0x100u) W32(a + 0xc0, c0 &= 0xfffffeffu);
    if (b8 & 0x10000000u) W32(a + 0xb8, b8 & 0xefffffffu);
    if (c0 & 0x100000u) W32(a + 0xc0, c0 & 0xffefffffu);
    if (rec[0x16]) {  // 0x38b480
        W32(a + 0x638, static_cast<uint32_t>(rec[0x16] - 1));
        SetChrWaitAnim(bt, a);
    }
    if (U16(a + 0xb4) & 0x18c0u) return;  // 0x38b494
    if (a[0xb8] & 2) return;
    if (S32(a + 0x1b0) > 0) return;
    if (U32(a + 0xbc) & 0x200000u) return;
    if (S32(a + 0x414) > 0) return;
    W32(a + 0xbc, U32(a + 0xbc) & 0xffefffffu);
    AddCommandQueue(bt, SelfPtr(bt, a));
    W32(a + 0xbc, U32(a + 0xbc) | 0x200000u);
}

}  // namespace ffd::game::btl

namespace ffd::game::btl {

// PARITY: VERIFIED BattleClass::StartTopMessage @ 0x38b074..0x38b0e4; emu_btlact (inside BattleScadule)
void StartTopMessage(Battle &bt, const std::string &msg, int32_t frames) {
    uint8_t *B = bt.b.data();
    B[0x7c6c] = 1;
    const size_t n = std::min<size_t>(msg.size(), 0xff);  // __strcpy_chk(.., 0x100)
    std::memcpy(B + 0x7c6d, msg.data(), n);
    B[0x7c6d + n] = 0;
    W32(B + 0x7d70, static_cast<uint32_t>(frames));
    W32(B + 0x7d74, 0xffffffffu);
    if (frames >= 1) {
        const int32_t v = static_cast<int32_t>(U32(B + 0x7de4) * static_cast<uint32_t>(frames));
        W32(B + 0x7d70, static_cast<uint32_t>(Max(1, (v < 0 ? v + 15 : v) >> 4)));
    }
}

// PARITY: VERIFIED BattleClass::ChrActionExec @ 0x38f810..0x38fd40 (every handler ported; jump table 0x318396); emu_btlact
int32_t ChrActionExec(Battle &bt) {
    uint8_t *B = bt.b.data();
    Hooks &h = *bt.h;
    if (S32(B + 0x8134) < 1) return 0;
    int32_t ret = 0;
    for (int k = 0; k < kActors; ++k) {
        const int32_t s = S32(B + 0x8138 + 4 * k);
        if (s < 0) continue;
        // (the original indexes BattleClass + s * 0x840 for any s >= 0)
        if (s >= kActors) continue;
        uint8_t *a = bt.Act(s);
        uint8_t *e = a + 32 * static_cast<int64_t>(S32(a + 0x608));
        if (S32(e + 0x50c) < S32(B + 0x8130)) continue;
        W64(B + 0x6d70, bt.ActPtr(s));
        if (!a[0]) {
            ResetAction(bt, a);
            continue;
        }
        if (S32(B + 0x6ce8) >= 1 && !a[0x506]) continue;
        if (const uint64_t p = U64(a + 0x610)) {
            const int o = bt.ActorOf(p);
            if (o >= 0 && bt.Act(o)[0x504]) continue;
            W64(a + 0x610, 0);
        }
        ret = 1;
        const uint32_t kind = U32(e + 0x508);
        switch (kind) {
            case 0:  // 0x38f960
                ResetAction(bt, a);
                InitATBWait(bt, a);
                W32(a + 0x638, 0);
                SetChrWaitAnim(bt, a);
                break;
            case 3:  // 0x38f878
                ObjAnime(bt, a, 1);
                W32(B + 0x7df8, static_cast<uint32_t>(Max(S32(B + 0x7df8), 2)));
                W32(B + 0x7df4, U32(B + 0x7df4) | 2u);
                W32(a + 0xb8, U32(a + 0xb8) | 0x100000u);
                ResetAction(bt, a);
                break;
            case 4:  // 0x38f9b4: the row change
                if (U16(a + 0xb4) & 0x4c0u) break;
                if (U32(a + 0xb8) & 0x20c00u) break;
                W32(a + 0xa0, ~U32(a + 0xa0) & 1u);
                SetPlayerBasePos(bt, a);
                MoveBasePos(bt, a, 3, false);
                W32(B + 0x7df4, U32(B + 0x7df4) | 4u);
                ResetAction(bt, a);
                break;
            case 15:  // 0x38fa7c
            case 23: {  // 0x38fb7c
                // StartTopMessage(GetSystemMessage(0x10c / 0x10e), 40) inline
                // (d0 = rodata 0x6f730 {40, -1}).
                StartTopMessage(bt, h.SystemMessage(kind == 15 ? 0x10c : 0x10e), 40);
                W32(B + 0x7df4, U32(B + 0x7df4) | 0x100u);
                if (kind == 15)
                    ResetAction(bt, a);
                else
                    SetStartAction(bt, a, (a[0xa4] & 4) ? 0x19 : 0x18, false);
                break;
            }
            case 26:  // 0x38fc5c
                ResetAction(bt, a);
                AddEnemyDropData(bt, a);
                if (S32(a + 0x14) != 1) break;
                W32(a + 0xb4, U32(a + 0xb4) | 0x80u);
                if (a[0x628])
                    ObjAnime(bt, a, 9);
                else
                    ObjStop(bt, a);  // [+0x648] +0x8e = 0
                break;
            case 10:  // ChrActionStart @ 0x3a4d70
                ChrActionStart(bt, a);
                break;
            case 17:  // ChrActionEnd @ 0x3a7974
                ChrActionEnd(bt, a);
                break;
            case 18:  // EneActionStart @ 0x3a7c40
                EneActionStart(bt, a);
                break;
            case 1:  // ChrActionAttack @ 0x3a59fc
                ChrActionAttack(bt, a);
                break;
            case 16:  // ChrActionMoveBasePos @ 0x3a7888
                ChrActionMoveBasePos(bt, a);
                break;
            case 2:  // ChrActionMagic @ 0x3a62dc
                ChrActionMagic(bt, a);
                break;
            case 11:  // ChrActionMagicUse @ 0x3a6a34
                ChrActionMagicUse(bt, a);
                break;
            case 12:  // ChrActionPlayMagicEffect @ 0x3a7018
                ChrActionPlayMagicEffect(bt, a);
                break;
            case 13:  // ChrActionProtection @ 0x3a7358
                ChrActionProtection(bt, a);
                break;
            case 14:  // ChrActionRibra @ 0x3a7538
                ChrActionRibra(bt, a);
                break;
            case 21:  // EneActionTransform @ 0x3a7d4c
                EneActionTransform(bt, a);
                break;
            case 22:  // EneActionReturn @ 0x3a7f38
                EneActionReturn(bt, a);
                break;
            case 24:  // EneActionDead @ 0x3a806c
                EneActionDead(bt, a);
                break;
            case 25:  // EneActionBossDead @ 0x3a83d8
                EneActionBossDead(bt, a);
                break;
            case 27:  // EneActionZanntetuDead @ 0x3a8964
                EneActionZanntetuDead(bt, a);
                break;
            case 29:  // EneActionSwap @ 0x3a8c2c
                EneActionSwap(bt, a);
                break;
            case 32:  // ActionMyExprosion @ 0x3a9000
                ActionMyExprosion(bt, a);
                break;
            case 33:  // ActionChainExprosion @ 0x3a91b4
                ActionChainExprosion(bt, a);
                break;
            default:  // 5..9, 19, 20, 28, 30, 31, > 0x21: nothing
                break;
        }
    }
    W64(B + 0x6d70, 0);
    return ret;
}

// PARITY: VERIFIED BattleClass::BattleScadule @ 0x385c1c..0x3860ec (jump table 0x3180f4); emu_btlact
void BattleScadule(Battle &bt) {
    uint8_t *B = bt.b.data();
    Hooks &h = *bt.h;
    if (DamageActionExec(bt) & 1) return;
    if (B[0x7db4] && (ReflectionDamage(bt) & 1)) return;
    int32_t top = -1;
    bool any = false;
    for (int k = 0; k < kActors; ++k) {
        const int32_t s = S32(B + 0x8138 + 4 * k);
        if (s < 0) continue;
        // (the original reads BattleClass + s * 0x840 + .. for any s >= 0)
        const uint8_t *a = s < kActors ? bt.Act(s) : kZeroAct.data();
        const int32_t v = S32(a + 0x50c + 32 * static_cast<int64_t>(S32(a + 0x608)));
        if (top < v) top = v, any = true;
    }
    const int32_t n = S32(B + 0x81c0);
    if (n >= 0)
        for (int64_t k = 0; k <= n; ++k) {
            const size_t o = 0x81d4 + 0x2c * static_cast<size_t>(k);
            const int32_t v = o + 4 <= kBattleSize ? S32(B + o) : 0;
            if (top < v) top = v, any = true;
        }
    if (top < S32(B + 0x8130)) W32(B + 0x8130, static_cast<uint32_t>(top));
    if (any) {
        if (ChrActionExec(bt) & 1) return;
        if (h.BattleScriptExec()) return;
        const uint32_t f = U32(B + 0x7df0);
        W32(B + 0x7df0, f & 0xfffeffffu);
        if (f & 0x20000u) {
            W32(B + 0x7df0, f & 0xfffcffffu);
            CheckBattleEnd(bt);
        }
        return;
    }
    if (U32(B + 0x7dec) & 0x4000u) W32(B + 0x7dec, U32(B + 0x7dec) & 0xffffbfffu);
    const uint32_t state = U32(B + 0x6dfc);
    switch (state) {
        case 0: {  // 0x385dc8: the opening message
            const uint32_t w = U32(B + 0x7de8);
            const int id = (w & 1) ? 0x109 : (w & 2) ? 0x10a : (w & 4) ? 0x10b : 0;
            if (id) StartTopMessage(bt, h.SystemMessage(id), 0x1e);
            W32(B + 0x7df4, U32(B + 0x7df4) | 0x100u);
            if (S32(B + 0x7d70) == -1) {
                const int32_t v = static_cast<int32_t>(U32(B + 0x7de4) * 40u);
                W32(B + 0x7d70, static_cast<uint32_t>(Max(1, (v < 0 ? v + 15 : v) >> 4)));
            }
            std::memset(B + 0x6dfc, 0, 16);  // rodata 0x6f910 = {1, 0, 0, 0}
            W32(B + 0x6dfc, 1);
            break;
        }
        case 1:  // 0x385e74: every present actor takes its wait pose
            for (int k = 0; k < kActors; ++k)
                if (bt.Act(k)[0]) SetChrWaitAnim(bt, bt.Act(k));
            std::memset(B + 0x6dfc, 0, 16);  // rodata 0x6f820 = {2, 0, 0, 0}
            W32(B + 0x6dfc, 2);
            break;
        case 2:
            BattleScaduleMain(bt);
            break;
        case 3:
            BattleScaduleWin(bt);
            break;
        case 4: BattleScaduleLose(bt); break;
        case 5: BattleScaduleEscape(bt); break;
        case 6: BattleScaduleEnd(bt); break;
        case 7: BattleScaduelTelepo(bt); break;
        default:
            break;
    }
}

}  // namespace ffd::game::btl

namespace ffd::game::btl {

// ---------------------------------------------------------------------------
// Milestone 44: the action handlers (SetPlayAction, EneActionStart,
// ChrActionEnd, ChrActionStart).

namespace {
// Stores / loads at image offsets computed from the data (+0x608 / +0x41c
// indices). An offset outside the image (other memory in the original) is
// dropped / reads 0; the parity cases keep them inside.
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
int32_t IS32(const Battle &bt, int64_t o) {
    return o >= 0 && o + 4 <= static_cast<int64_t>(kBattleSize) ? S32(bt.b.data() + o) : 0;
}
// PARITY: GLUE-ADAPTER a bounds-checked store into the original's memory
void IW32(Battle &bt, int64_t o, uint32_t v) {
    if (o >= 0 && o + 4 <= static_cast<int64_t>(kBattleSize)) W32(bt.b.data() + o, v);
}
// PARITY: GLUE-ADAPTER a bounds-checked store into the original's memory
void IW64(Battle &bt, int64_t o, uint64_t v) {
    if (o >= 0 && o + 8 <= static_cast<int64_t>(kBattleSize)) W64(bt.b.data() + o, v);
}
// PARITY: GLUE-ADAPTER a bounds-checked store into the original's memory
void IZero(Battle &bt, int64_t o, int64_t n) {
    for (int64_t i = 0; i < n; ++i)
        if (o + i >= 0 && o + i < static_cast<int64_t>(kBattleSize)) bt.b[static_cast<size_t>(o + i)] = 0;
}
// PARITY: GLUE-ADAPTER an address or a record of the original's memory
int64_t Off(const Battle &bt, const uint8_t *p) { return p - bt.b.data(); }
// The unrolled scans of the action queue (+0x8138, 13 s32) for the actor's slot (+0x4).
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
bool InActionQueue(const Battle &bt, const uint8_t *a) {
    const int32_t id = S32(a + 4);
    for (int k = 0; k < kActors; ++k)
        if (S32(bt.b.data() + 0x8138 + 4 * k) == id) return true;
    return false;
}
// scvtf then fcvtzs: the int a float holds (saturating).
// PARITY: GLUE-ADAPTER one ARM64 instruction (or its usual sequence) in C++
int32_t F2I(int32_t v) {
    const float f = static_cast<float>(v);
    if (f >= 2147483648.0f) return 0x7fffffff;
    return static_cast<int32_t>(f);
}
// PARITY: GLUE-ADAPTER an address or a record of the original's memory
const uint8_t *CmdRec(const Battle &bt, int32_t id) { return ability::CommandAbilityRecord(*bt.g->t, id); }
// The top line set straight from a string (+0x7c6c = 1, __strcpy_chk into
// +0x7c6d, +0x7d70 / +0x7d74 = -1).
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
void TopText(Battle &bt, const std::string &s) {
    uint8_t *B = bt.b.data();
    B[0x7c6c] = 1;
    const size_t n = std::min<size_t>(s.size(), 0xff);
    std::memcpy(B + 0x7c6d, s.data(), n);
    B[0x7c6d + n] = 0;
    W64(B + 0x7d70, ~0ull);
}
// The walk home (ChrActionEnd @ 0x3a7a84.., ChrActionStart @ 0x3a4f88.. /
// 0x3a51d4..): x = +0x63c for an enemy; for the party, with +0xb4 bit 10
// slot * 12 + 0x178 and +0xbc bit 15 set, else +0x63c and bit 15 clear;
// y = +0x640. MovePos(act, x, y, -1, 0), then the sprite faces back with
// +0xbc bit 15 or an enemy with +0xb4 bit 10. Returns MovePos's result.
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
bool WalkHome(Battle &bt, uint8_t *a) {
    int32_t x;
    if (S32(a + 0x14) != 0) {
        x = S32(a + 0x63c);
    } else if (a[0xb5] & 4) {
        W32(a + 0xbc, U32(a + 0xbc) | 0x8000u);
        x = static_cast<int32_t>(U32(a + 4) * 12u + 0x178u);
    } else {
        W32(a + 0xbc, U32(a + 0xbc) & 0xffff7fffu);
        x = S32(a + 0x63c);
    }
    const int32_t y = S32(a + 0x640);
    ObjHome(bt, a, static_cast<float>(x), static_cast<float>(y));
    const bool moving = MovePos(bt, a, F2I(x), F2I(y), -1, 0);
    ObjFlip(bt, a, (a[0xbd] & 0x80) || (S32(a + 0x14) == 1 && (a[0xb5] & 4)));
    return moving;
}
// The action's state cleared (ChrActionEnd @ 0x3a7b6c..0x3a7c20,
// ChrActionStart @ 0x3a54ec..0x3a558c): +0xb8 / +0xc0 masks, +0x470 = -1,
// +0x630 = 1, +0xa8 = 100, +0xac / +0x154 / +0x158 / +0xb0 / +0x418..+0x423 /
// +0x424..+0x443 / +0x448..+0x46b / +0x180 = 0, +0x46c = -1; ResetAction,
// InitATBWait (with +0x62e) and SetChrWaitAnim.
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
void ClearActionState(Battle &bt, uint8_t *a) {
    W32(a + 0xb8, U32(a + 0xb8) & 0x3fff0bffu);
    W32(a + 0xc0, U32(a + 0xc0) & 0x81f8071fu);
    W32(a + 0x470, 0xffffffffu);
    a[0x630] = 1;
    a[0x631] = 0;
    W32(a + 0xa8, 100);  // rodata 0x6f718 = {100, 0}
    W32(a + 0xac, 0);
    a[0x154] = 0;
    W32(a + 0x158, 0);
    W32(a + 0xb0, 0);
    std::memset(a + 0x418, 0, 12);
    W32(a + 0x468, 0);
    W32(a + 0x46c, 0xffffffffu);
    std::memset(a + 0x448, 0, 0x20);
    std::memset(a + 0x424, 0, 0x20);
    W64(a + 0x180, 0);
    ResetAction(bt, a);
    if (a[0x62e]) InitATBWait(bt, a);
    SetChrWaitAnim(bt, a);
}
}  // namespace

// PARITY: VERIFIED BattleClass::SetPlayAction @ 0x39bb04..0x39bbec; emu_btlact
void SetPlayAction(Battle &bt, uint8_t *a, int32_t kind) {
    uint8_t *B = bt.b.data();
    if (!InActionQueue(bt, a)) {
        SetStartAction(bt, a, kind, false);
        return;
    }
    const int64_t i = static_cast<int64_t>(S32(a + 0x608)) + 1;
    W32(a + 0x608, static_cast<uint32_t>(i));
    // The new entry +0x508 + 32 * i: through the image for an image actor (it may run
    // into the next BTLACT, like the original); inside the BTLACT itself for one
    // outside it (ActionChainExprosion's by-value copy).
    const bool in_image = a >= B && a < B + kBattleSize;
    const int64_t rel = 32 * i;
    const auto w32 = [&](int64_t off, uint32_t v) {
        if (in_image)
            IW32(bt, Off(bt, a) + rel + off, v);
        else if (rel + off >= 0 && rel + off + 4 <= static_cast<int64_t>(kActSize))
            W32(a + rel + off, v);
    };
    for (int64_t o = 0; o < 32; o += 4) w32(0x508 + o, 0);
    w32(0x508, static_cast<uint32_t>(kind));
    const uint32_t s = U32(B + 0x8130) + 1u;
    W32(B + 0x8130, s);
    w32(0x50c, s);
}

// PARITY: VERIFIED BattleClass::EneActionStart @ 0x3a7c40..0x3a7d4c; emu_btlact
void EneActionStart(Battle &bt, uint8_t *a) {
    const int64_t eo = Off(bt, a) + 32 * static_cast<int64_t>(S32(a + 0x608));
    const int32_t step = IS32(bt, eo + 0x510);
    if (step == 1) {
        if (!InActionQueue(bt, a)) return;
        IZero(bt, eo + 0x508, 32);
        IW32(bt, eo + 0x508, 0x11);  // -> ChrActionEnd
        return;
    }
    if (step != 0) return;
    SetPlayAction(bt, a, S32(bt.b.data() + 0x81c4));
    IW32(bt, eo + 0x510, static_cast<uint32_t>(IS32(bt, eo + 0x510)) + 1u);  // the entry it started from
}

// PARITY: VERIFIED BattleClass::ChrActionEnd @ 0x3a7974..0x3a7c40 (table 0x318530; MovePos / the sprite a hook); emu_btlact
void ChrActionEnd(Battle &bt, uint8_t *a) {
    uint8_t *B = bt.b.data();
    const int64_t so = Off(bt, a) + 0x510 + 32 * static_cast<int64_t>(S32(a + 0x608));
    switch (static_cast<uint32_t>(IS32(bt, so))) {
        case 0:  // 0x3a79c8: the damage targets, the display
            IW32(bt, so, 1);
            BuildDamageTargets(bt);
            B[0x7db0] = 1;
            B[0x7db1] = 1;
            return;
        case 1: {  // 0x3a7a98
            IW32(bt, so, 2);
            const uint8_t flag = B[0x6e7c];
            W32(B + 0x7df4, U32(B + 0x7df4) | 8u);
            if (!flag) B[0x7db4] = B[0x7db5] = 1;
            return;
        }
        case 2:  // 0x3a7a34: the wait poses, the walk home
            IW32(bt, so, 3);
            for (int k = 0; k < kActors; ++k)
                if (bt.Act(k)[0] && !bt.Act(k)[0x504]) SetChrWaitAnim(bt, bt.Act(k));
            if (a[0x62c] && a[0x62d] && WalkHome(bt, a)) {
                W32(B + 0x7df4, U32(B + 0x7df4) | 4u);
                return;
            }
            [[fallthrough]];
        case 3:  // 0x3a7b6c
            B[0x7c6c] = 0;
            ClearActionState(bt, a);
            return;
        default:
            return;
    }
}

// PARITY: VERIFIED GameClass::LearnMagic(int, int) @ 0x3e6fdc..0x3e7024 (the MEMBER_STATUS form @ 0x3e4008 inlined:
// +0x5c + magic / 8 |= 1 << (magic & 7) for magic <= 0xff, on the flat roster GameClass+0x1a180 + member * 0x4c4);
// emu_fusion op 1
void LearnMagicIdx(ability::GameState &g, int32_t member, int32_t magic) {
    if (magic > 0xff) return;
    const int64_t at = static_cast<int64_t>(member) * static_cast<int64_t>(ability::kMemberSize) + 0x5c +
                       ((magic < 0 ? magic + 7 : magic) >> 3);  // csel + asr: the floor of the biased value
    if (at < 0 || at >= static_cast<int64_t>(ability::kMemberSize * ability::kRosterSize)) return;  // (outside the roster)
    g.roster[static_cast<size_t>(at / static_cast<int64_t>(ability::kMemberSize))]
            [static_cast<size_t>(at % static_cast<int64_t>(ability::kMemberSize))] |= static_cast<uint8_t>(1u << (magic & 7));
}

// The fusion's spell gate (0x3a21b4..0x3a21e0 and 0x3a21f0..0x3a221c, the same instructions twice): a spell of
// kind >= 0x11 always passes without +0xb4 bit 5; else bit 3 refuses a +0x20 bit 5 spell and bit 5 one without
// +0x20 bit 6.
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_fusion
static bool FusionMagicOk(const uint8_t *mg, uint32_t st) {
    if (mg[0x10] >= 0x11 && !(st & 0x20u)) return true;
    if ((st & 8u) && (mg[0x20] & 0x20)) return false;
    if ((st & 0x20u) && !(mg[0x20] & 0x40)) return false;
    return true;
}

// PARITY: VERIFIED BattleClass::CheckInvokeFusion @ 0x3a2028..0x3a2244 (GetFusionData / IsMagicLearn / Rand /
// IsAbilityUse / IsUseMagic / GetMgcData real); emu_btlact op 130, emu_ticks
int32_t CheckInvokeFusion(Battle &bt, const uint8_t *a, int32_t kind, int32_t id) {
    if (S32(a + 0x14) == 1 || !U64(a + 8)) return -1;
    const uint8_t *m = MemberBytes(bt, a);
    if (m[0xbc] & 2) return -1;
    const ability::Tables &t = *bt.g->t;
    const int32_t who = static_cast<int8_t>(m[0x30]);  // GameClass::IsMagicLearn(int, int): the roster record
    for (int32_t i = 0; i < t.fusion_count; ++i) {
        const uint8_t *f = Rec(t.fusion, 12, i);  // GameClass::GetFusionData
        const int32_t spell = S16(f);
        if (who >= 0 && who < ability::kRosterSize &&
            ability::IsMagicLearn(*bt.g, bt.g->roster[static_cast<size_t>(who)], spell))
            continue;
        if (bt.h->Rand(0x100) >= f[2]) continue;
        for (int32_t j = 0; j <= 2; j += 2) {  // the two {kind, id} pairs; the other one names the partner
            if (S16(f + 4 + 2 * j) != kind || S16(f + 6 + 2 * j) != id) continue;
            const int32_t o = j ^ 2, type = S16(f + 4 + 2 * o), v = S16(f + 6 + 2 * o);
            if (type == 2) {  // a spell the member can cast now (GameClass::IsUseMagic(MEMBER_STATUS &, int))
                const int64_t byte = 0x2b4 + ((v < 0 ? v + 7 : v) >> 3);  // csel + asr
                const uint8_t bits = byte >= 0 && byte < static_cast<int64_t>(ability::kMemberSize) ? m[byte] : 0;
                if (!((bits >> (v & 7)) & 1)) continue;
                if (!FusionMagicOk(MagicRec(bt, v), U32(a + 0xb4))) continue;
            } else if (type == 1) {  // an ability the actor holds (+0x3b4 + id) and can use
                const int64_t at = (a - bt.b.data()) + 0x3b4 + v;
                if (at < 0 || at >= static_cast<int64_t>(kBattleSize) || !bt.b[static_cast<size_t>(at)]) continue;
                if (!IsAbilityUse(bt, a, v)) continue;
            } else {
                continue;
            }
            if (!FusionMagicOk(MagicRec(bt, spell), U32(a + 0xb4))) continue;
            return spell;
        }
    }
    return -1;
}

// PARITY: VERIFIED BattleClass::ChrActionStart @ 0x3a4d70..0x3a59fc (tables 0x318516 / 0x31851e; CheckInvokeFusion / LearnMagic / SetMemberEquipStatus / StartBattleScript / MovePos / EffectPlay hooks); emu_btlact
void ChrActionStart(Battle &bt, uint8_t *a) {
    uint8_t *B = bt.b.data();
    Hooks &h = *bt.h;
    const int32_t cmd0 = S32(a + 0x418);
    const uint8_t *rec = CmdRec(bt, cmd0);  // x21
    const int64_t ao = Off(bt, a);
    const int64_t so = ao + 0x510 + 32 * static_cast<int64_t>(S32(a + 0x608));  // x24: the entry's step
    const auto step = [&] { return IS32(bt, so); };
    const auto set_step = [&](int32_t v) { IW32(bt, so, static_cast<uint32_t>(v)); };
    // The command's status gate (0x3a4ec4.., 0x3a52e0.., 0x3a5870..): in the
    // battle's state 2 without +0x7dec bit 10, true when +0xb4 has none of the
    // record's +0x18 bits; with some, +0x638 = 0.
    const auto gate_clear = [&] {
        const uint8_t *r = CmdRec(bt, S32(a + 0x418));
        if (S32(B + 0x6dfc) != 2 || (B[0x7ded] & 4)) return false;
        if (!(U32(a + 0xb4) & static_cast<uint32_t>(static_cast<int32_t>(S16(r + 0x18))))) return true;
        W32(a + 0x638, 0);
        return false;
    };
    const auto tail_50c4 = [&](int32_t v) {  // 0x3a50c4
        set_step(v);
        const uint8_t flag = B[0x6e7c];
        W32(B + 0x7df4, U32(B + 0x7df4) | 8u);
        if (!flag) B[0x7db4] = B[0x7db5] = 1;
    };
    const auto load_ability = [&] {  // the current ability (+0x424[+0x41c]) -> +0x46c / +0x470
        const int64_t i = S32(a + 0x41c);
        const int32_t v = IS32(bt, ao + 0x424 + 4 * i);
        W32(a + 0x46c, static_cast<uint32_t>(v));
        W32(a + 0x470, static_cast<uint32_t>(IS32(bt, ao + 0x424 + 4 * i)));
        return v;
    };
    const auto step2 = [&] {  // 0x3a57f8: the command's name on the top line
        int32_t ab;
        if (S32(a + 0x14) == 0 && S32(a + 0x420) > 0)
            ab = load_ability();
        else
            ab = S32(a + 0x46c);
        const uint16_t f = U16(rec + 0x24);
        if ((ab > 0 && (f & 4)) || !(f & 2)) {
            set_step(step() + 1);
            return;
        }
        TopText(bt, h.CommandName(cmd0));
        if (gate_clear()) {
            set_step(step() + 1);
            return;
        }
        W32(B + 0x7df8, static_cast<uint32_t>(Max(S32(B + 0x7df8), 10)));
        W32(B + 0x7df4, U32(B + 0x7df4) | 2u);
        set_step(0xca);
    };
    const auto step1 = [&] {  // 0x3a57dc
        set_step(step() + 1);
        if (a[0x62c] && (U16(rec + 0x24) & 1)) {  // 0x3a58f4: step out
            const int32_t x = S32(a + 0x14) ? S32(a + 0x63c)
                                            : static_cast<int32_t>(U32(a + 4) * 12u + ((a[0xbd] & 0x80) ? 0x190u : 0x178u));
            const int32_t y = S32(a + 0x640);
            ObjHome(bt, a, static_cast<float>(x), static_cast<float>(y));
            MovePos(bt, a, F2I(x), F2I(y), -1, -1);
            W32(B + 0x7df4, U32(B + 0x7df4) | 4u);
            return;
        }
        step2();
    };
    const auto fusion = [&](int32_t mg_id) {  // 0x3a53b0
        W32(a + 0xc0, U32(a + 0xc0) | 0x8000000u);
        const uint8_t *mg = MagicRec(bt, mg_id);  // GameClass::GetMgcData
        h.LearnMagic(static_cast<int8_t>(MemberBytes(bt, a)[0x30]), mg_id);
        h.SetMemberEquipStatus(U64(a + 8));
        SetBtlPlayerAbility(*bt.g, h, a);
        const uint8_t fl = mg[0x44];
        const int32_t k = (fl & 0x40) ? 8 : (fl & 8) ? 5 : (fl & 4) ? 4 : (fl & 2) ? 1 : ((fl & 0x11) == 0x10 ? 11 : 0);
        const int64_t i1 = S32(a + 0x41c);
        W32(a + 0x418, 5);
        IW32(bt, ao + 0x424 + 4 * i1, static_cast<uint32_t>(mg_id));
        IW32(bt, ao + 0x490 + 4 * static_cast<int64_t>(S32(a + 0x41c)), static_cast<uint32_t>(k));
        IW32(bt, ao + 0x47c + 4 * static_cast<int64_t>(S32(a + 0x41c)), static_cast<uint32_t>(mg_id));
        IW32(bt, ao + 0x434 + 4 * static_cast<int64_t>(S32(a + 0x41c)), static_cast<uint32_t>(k));
        TopText(bt, h.SystemMessage(0x153));
        set_step(500);
    };
    // 0x3a55c4: the cover helpers. Every other present actor on the actor's side
    // (from slot 12 down) without 0x18c0 / +0xb8 bit 1 / a +0x1b0 wait and with
    // +0xb8 bit 23 joins the attack on `t`.
    const auto cover = [&](uint64_t t) {
        bool found = false;
        uint32_t serial = U32(B + 0x8130);  // w22
        // w12 / w13 (the actor's slot and side) are reloaded at 0x3a55e0 after
        // every join (the loop re-enters at 0x3a55dc).
        const uint64_t skip = U32(a + 4);
        const uint32_t side = U32(a + 0x14);
        for (int64_t k = 12; k >= 0; --k) {
            if (static_cast<uint64_t>(k) == skip) continue;
            uint8_t *o = bt.Act(static_cast<int>(k));
            if (!o[0]) continue;
            if (side != U32(o + 0x14)) continue;
            if (U16(o + 0xb4) & 0x18c0u) continue;
            const uint32_t b8 = U32(o + 0xb8);
            if (b8 & 2) continue;
            if (S32(o + 0x1b0) > 0) continue;
            if (!(b8 & 0x800000u)) continue;
            const int64_t oo = Off(bt, o);
            IW32(bt, oo + 0x434 + 4 * static_cast<int64_t>(S32(o + 0x41c)), U32(a + 0x434));
            const int64_t i = S32(o + 0x41c);
            const uint32_t n = U32(o + 0x420);
            int32_t id = S32(o + 0x2b4);
            IW64(bt, oo + 0x448 + 8 * i, t);
            W32(o + 0x420, n + 1u);
            if (id >= 0) {
                for (int64_t j = 0;; ++j) {  // the first command with +0x26 == 1
                    const uint8_t *r = CmdRec(bt, id);
                    if (r[0x26] == 1) {
                        IW32(bt, oo + 0x434 + 4 * static_cast<int64_t>(S32(o + 0x41c)), (r[0x1c] & 8) ? 5u : 4u);
                        break;
                    }
                    id = IS32(bt, oo + 0x2b8 + 4 * j);
                    if (id < 0) break;
                }
            }
            W32(o + 0x418, 1);
            W32(o + 0x468, 0);
            W32(o + 0xa8, 50);
            SetPlayAction(bt, o, CmdRec(bt, 1)[0x26]);
            if (!found) serial = U32(B + 0x8130);
            W32(o + 0xbc, U32(o + 0xbc) | 0x8000000u);
            found = true;
        }
        if (!found) {  // 0x3a57a4
            tail_50c4(step() + 1);
            return;
        }
        TopText(bt, h.SystemMessage(0x13b));
        W32(B + 0x8130, serial);
    };
    const auto step200 = [&] {  // 0x3a506c
        set_step(0xc9);
        if (!(a[0xbf] & 1) && (U32(a + 0xc0) & 0x14000000u) == 0x4000000u && (U16(rec + 0x24) & 0x40)) {
            uint64_t t = U64(B + 0x7ea0);
            if (!t) t = U64(a + 0x448);
            if (t && S32(a + 0x14) != S32(EntryAct(bt, t) + 0x14)) {
                cover(t);
                return;
            }
        }
        tail_50c4(0xca);
    };
    const auto step203 = [&] {  // 0x3a54b0: the end
        B[0x7c6c] = 0;
        for (int k = 0; k < kActors; ++k)
            if (bt.Act(k)[0] && !bt.Act(k)[0x504]) SetChrWaitAnim(bt, bt.Act(k));
        ClearActionState(bt, a);
        if (!(a[0xbf] & 1)) W32(a + 0x638, 0);
        SetChrWaitAnim(bt, a);
    };

    const int32_t st = step();
    switch (st) {
        case 0: {  // 0x3a4e80
            W32(a + 0x178, 0);
            W32(a + 0x174, 0);
            if (CheckEquipFlag(*bt.g, a, 0x8000)) W32(B + 0x7df0, U32(B + 0x7df0) | 0x10000u);
            if (!h.CheckEnemyPositionOverride()) CheckEnemyPosition(bt);
            set_step(step() + 1);
            const uint8_t *r = CmdRec(bt, S32(a + 0x418));
            if (S32(B + 0x6dfc) != 2 || (B[0x7ded] & 4)) return;
            if (U32(a + 0xb4) & static_cast<uint32_t>(static_cast<int32_t>(S16(r + 0x18)))) {
                W32(a + 0x638, 0);
                return;
            }
            if (S32(a + 0x14) != 0 || (U32(a + 0xb4) & 0x1ef0u)) {  // 0x3a535c
                step1();
                return;
            }
            if (S32(a + 0x420) >= 1) load_ability();
            int32_t f = h.CheckInvokeFusion(a, 1, S32(a + 0x418));
            if (f <= 0) {  // 0x3a57b0
                const int32_t id = S32(a + 0x46c);
                if (id < 1 || (rec[0x20] & 1)) {
                    step1();
                    return;
                }
                f = h.CheckInvokeFusion(a, 2, id);
                if (f < 1) {
                    step1();
                    return;
                }
            }
            fusion(f);
            return;
        }
        case 1:
            step1();
            return;
        case 2:
            step2();
            return;
        case 3: {  // 0x3a5138: the command's action
            const uint16_t f = U16(rec + 0x24);
            uint32_t c0 = U32(a + 0xc0);
            if (f & 0x1000) c0 |= 0x800u;
            if (f & 0x2000) c0 |= 0x1000u;
            if (f & 0x4000) c0 |= 0x8000u;
            if (f & 0x8000) c0 |= 0x40000u;
            if (f & 0x40) c0 |= 0x4000000u;
            W32(a + 0xc0, c0);
            const int16_t sc = S16(rec + 0x28);
            if (sc >= 1)
                h.StartCommandScript(a, static_cast<int>(static_cast<uint16_t>(sc)) - 1);
            else
                SetPlayAction(bt, a, rec[0x26]);
            if (gate_clear()) {
                set_step(100);
                return;
            }
            set_step(0xca);
            return;
        }
        case 100: {  // 0x3a5038: the next of several abilities
            const int32_t n = static_cast<int32_t>(U32(a + 0x41c) + 1u);
            W32(a + 0x41c, static_cast<uint32_t>(n));
            if (S32(a + 0x420) > n) {
                W32(a + 0x418, U32(a + 0x474));
                W32(a + 0x468, U32(a + 0x4d0));
                set_step(300);
                return;
            }
            step200();
            return;
        }
        case 200:
            step200();
            return;
        case 201:
            tail_50c4(0xca);
            return;
        case 202: {  // 0x3a4e04: the helpers go home, then the actor
            set_step(0xcb);
            if (!(U16(rec + 0x24) & 0x80)) {
                W32(a + 0x1fc, 0);
                W32(a + 0xb8, U32(a + 0xb8) & 0xfff7ffffu);
            }
            for (int64_t k = 0; k < kActors; ++k) {
                if (static_cast<uint64_t>(k) == static_cast<uint64_t>(U32(a + 4))) continue;
                uint8_t *o = bt.Act(static_cast<int>(k));
                if (!o[0]) continue;
                if (S32(a + 0x14) != S32(o + 0x14)) continue;
                if (!(o[0xbf] & 8)) continue;
                SetChrWaitAnim(bt, o);
                WalkHome(bt, o);
                W32(o + 0xa8, 100);
                W32(o + 0xbc, U32(o + 0xbc) & 0xf7ffffffu);
            }
            uint32_t b4 = U32(a + 0xb4);
            if ((b4 & 0x400u) && S32(a + 0x238) <= 1) {
                W32(a + 0x238, 0);
                W32(a + 0xb4, b4 &= 0xfffffbffu);
            }
            if (a[0x62c] && a[0x62d] && WalkHome(bt, a)) {
                W32(B + 0x7df4, U32(B + 0x7df4) | 4u);
                return;
            }
            step203();
            return;
        }
        case 203:
            step203();
            return;
        case 300:  // 0x3a5188
            if (!B[0x6e7c]) B[0x7db4] = B[0x7db5] = 1;
            set_step(0x12d);
            return;
        case 301: {  // 0x3a4f04: hit again while both sides stand
            const uint32_t b4 = U32(a + 0xb4);
            if ((b4 & 0x18c0u) || (a[0xb8] & 2) || S32(a + 0x1b0) > 0 || (b4 & 0x600u)) {
                set_step(200);
                return;
            }
            int32_t party = 0, enemies = 0;
            for (int k = 0; k < kActors; ++k) {
                const uint8_t *o = bt.Act(k);
                if (!o[0] || (o[0xb4] & 0xc0)) continue;
                if (S32(o + 0x14) == 0)
                    ++party;
                else
                    ++enemies;
            }
            set_step(party < 1 || enemies < 1 || (B[0x7ded] & 4) ? 200 : 0);
            return;
        }
        case 500:  // 0x3a50e8: the fusion flash
            W32(B + 0x50, (U32(B + 0x50) & 0xfffffff0u) | 3u);
            W32(B + 0x54, 0xff);  // rodata 0x6faa0 = {0xff, 0xff, 0, 0xb0}
            W32(B + 0x58, 0xff);
            W32(B + 0x5c, 0);
            W32(B + 0x60, 0xb0);
            W32(B + 0x64, 1);
            W32(B + 0x68, 1);
            W32(B + 0x7df4, U32(B + 0x7df4) | 0x10u);
            set_step(step() + 1);
            [[fallthrough]];
        case 501:  // 0x3a5124
            h.PlayFusionEfc(a);
            W32(B + 0x7df4, U32(B + 0x7df4) | 8u);
            set_step(0x1f6);
            return;
        case 502:  // 0x3a4e54
            W32(B + 0x50, U32(B + 0x50) & 0xffffffc0u);
            set_step(1);
            return;
        default:
            return;
    }
}

// ---------------------------------------------------------------------------
// Milestone 45: the physical attack (ChrActionAttack) and its targeting
// (SetAtkTargetBuf, SetTarget, SetRandomTarget, CreateTargetIDList,
// CheckProtect, CheckClitical, MenuClass::IsBothHand).

namespace {
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
uint64_t IU64(const Battle &bt, int64_t o) {
    return o >= 0 && o + 8 <= static_cast<int64_t>(kBattleSize) ? U64(bt.b.data() + o) : 0;
}
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
uint8_t IB8(const Battle &bt, int64_t o) {
    return o >= 0 && o < static_cast<int64_t>(kBattleSize) ? bt.b[static_cast<size_t>(o)] : 0;
}
// PARITY: GLUE-ADAPTER a bounds-checked store into the original's memory
void IW8(Battle &bt, int64_t o, uint8_t v) {
    if (o >= 0 && o < static_cast<int64_t>(kBattleSize)) bt.b[static_cast<size_t>(o)] = v;
}
// A stored BTLACT pointer -> its bytes in the image (writable), or nullptr.
// PARITY: GLUE-ADAPTER an address or a record of the original's memory
uint8_t *PtrAct(Battle &bt, uint64_t p) {
    const int k = bt.ActorOf(p);
    return k >= 0 ? bt.Act(k) : nullptr;
}
// fcvtzs w, s: float -> s32, saturating (NaN 0).
// PARITY: GLUE-ADAPTER one ARM64 instruction (or its usual sequence) in C++
int32_t FToI(float f) {
    if (f != f) return 0;
    if (f >= 2147483648.0f) return 0x7fffffff;
    if (f <= -2147483648.0f) return static_cast<int32_t>(0x80000000u);
    return static_cast<int32_t>(f);
}
// The list pick SetRandomTarget ends with (0x39d7a0): +0x7ea0 = p alone.
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
void PickTarget(Battle &bt, uint64_t p) {
    uint8_t *B = bt.b.data();
    W64(B + 0x7ea0, p);
    W32(B + 0x7e9c, 1);
    std::memset(B + 0x7ea8, 0, 0x60);
}
}  // namespace
// GameClass::QuickSort(int *ids, int l, int r) @ 0x3e2d48..0x3e2f30 with the
// keys at GameClass+0x185c0 (s64) and its own stack of s16 pairs at
// GameClass+0x199c0 (depth +0x19ec0). Sorts ids[] by key, ascending.
// PARITY: VERIFIED GameClass::QuickSort @ 0x3e2d48..0x3e2f30 (through CreateTargetIDList); emu_btlact
void QuickSort(int64_t *key, int32_t *ids, int32_t l, int32_t r, int nkeys) {
    if (l >= r) return;
    const auto K = [&](int64_t i) -> int64_t & {
        static int64_t dummy;
        dummy = 0x7fffffff;
        return i >= 0 && i < nkeys ? key[i] : dummy;
    };
    const auto I = [&](int64_t i) -> int32_t & {
        static int32_t dummy;
        dummy = -1;
        return i >= 0 && i < nkeys ? ids[i] : dummy;
    };
    int16_t st[0x140][2];
    st[0][0] = static_cast<int16_t>(l);
    st[0][1] = static_cast<int16_t>(r);
    int32_t depth = 1;
    while (true) {
        depth -= 1;
        const int32_t lo = depth >= 0 && depth < 0x140 ? st[depth][0] : 0;
        const int32_t hi = depth >= 0 && depth < 0x140 ? st[depth][1] : 0;
        if (SubS(hi, lo) > 0) {
            const int32_t mid = lo + (SubS(hi, lo) >> 1);
            const int64_t sum = static_cast<int64_t>(static_cast<uint64_t>(K(lo)) + static_cast<uint64_t>(K(mid)) +
                                                     static_cast<uint64_t>(K(hi)));
            const int64_t piv = sum / 3;  // smulh 0x5555555555555556: toward zero
            int32_t i = lo, j = hi;
            int64_t ki = 0, kj = 0;
            while (true) {
                int64_t x2 = 0;
                const int32_t base = i;
                do {
                    ki = K(base + x2);
                    ++x2;
                } while (ki < piv);
                i = static_cast<int32_t>(static_cast<uint32_t>(base) - 1u + static_cast<uint32_t>(x2));
                ++j;
                do {
                    --j;
                    kj = K(j);
                } while (kj > piv);
                if (!(i < j) || ki == kj) {
                    // 0x3e2e90: push the two halves
                    if (AddS(lo, 1) >= hi || i == lo) break;
                    if (SubS(i, 1) > lo && depth >= 0 && depth < 0x140) {
                        st[depth][0] = static_cast<int16_t>(lo);
                        st[depth][1] = static_cast<int16_t>(SubS(i, 1));
                        ++depth;
                    }
                    if (i >= hi) break;
                    if (depth >= 0 && depth < 0x140) {
                        st[depth][0] = static_cast<int16_t>(i);
                        st[depth][1] = static_cast<int16_t>(hi);
                    }
                    ++depth;
                    break;
                }
                K(i) = kj;
                K(j) = ki;
                std::swap(I(i), I(j));
            }
        }
        if (depth <= 0) return;
    }
}
namespace {
}  // namespace

// PARITY: VERIFIED MenuClass::IsBothHand @ 0x411064..0x4110e4; emu_btlact
bool IsBothHand(const GameState &g, int32_t hand, int32_t member) {
    if (static_cast<uint32_t>(hand) > 1u) return false;
    const int16_t item = RosterS16(g, member, 0x4e + 2 * static_cast<int64_t>(hand));
    if (!item) return false;
    const uint16_t f = U16(ItemRec(g, item) + 0x26);
    if (f & 1) return true;
    return (RosterByte(g, member, 0x12c) & 2) && (f & 2);
}

// PARITY: VERIFIED BattleClass::CheckClitical @ 0x39e460..0x39e54c; emu_btlact
bool CheckClitical(Battle &bt, const uint8_t *a) {
    if (a[0xb4] & 0x30) return false;
    if (!(a[0xc1] & 8)) return false;
    if (a[0xbf] & 9) return false;
    int32_t rate = 500;
    if (S32(a + 0x14) == 0 && U64(a + 8) != 0) {
        rate = 300;
        if ((U32(a + 0x170) | U32(a + 0x16c)) != 0 && !a[0x15c])
            rate = IsBothHand(*bt.g, 0, S32(a + 4)) || IsBothHand(*bt.g, 1, S32(a + 4)) ? 800 : 500;
    }
    return bt.h->Rand(10000) < rate;
}

// PARITY: VERIFIED BattleClass::CheckProtect @ 0x3a1c4c..0x3a1e44; emu_btlact
bool CheckProtect(Battle &bt, const uint8_t *src, const uint8_t *dst) {
    uint8_t *B = bt.b.data();
    std::memset(B + 0x7f80, 0, 0x68);
    W32(B + 0x7f78, 0);
    const uint32_t b8 = U32(dst + 0xb8);
    if (!(b8 & 0x20000000u)) return false;
    if (S32(src + 0x14) == 0 || S32(dst + 0x14) != 0) return false;
    if ((b8 & 0xc00u) | (U32(dst + 0xb4) & 0xc0u)) return false;
    for (int64_t k = 0; k < bt.party_slots; ++k) {
        const uint8_t *c = bt.Act(static_cast<int>(k));
        if (!c[0]) continue;
        const int32_t id = S32(c + 4);
        if (id == S32(src + 4) || id == S32(dst + 4)) continue;
        if (U16(c + 0xb4) & 0x1ef0) continue;
        if (U16(c + 0xb8) & 0xc02) continue;
        if (!U64(c + 8)) continue;
        const int32_t r = bt.h->Rand(100);
        if (r >= S32(MemberOf(*bt.h, c).data() + 0x140)) continue;
        const uint64_t cp = bt.ActPtr(static_cast<int>(k));
        const int32_t n = S32(B + 0x7f08);
        bool listed = false;
        for (int32_t j = 0; j < n && !listed; ++j) listed = IU64(bt, 0x7f10 + 8 * static_cast<int64_t>(j)) == cp;
        if (listed) continue;
        const uint64_t cur = U64(B + 0x7f80);
        if (!cur) {
            W64(B + 0x7f80, cp);
            W32(B + 0x7f78, U32(B + 0x7f78) + 1u);
        } else if (S32(EntryAct(bt, cur) + 0x30) < S32(c + 0x30)) {
            W64(B + 0x7f80, cp);
        }
    }
    return S32(B + 0x7f78) > 0;
}

// PARITY: VERIFIED BattleClass::SetTarget @ 0x39d3f0..0x39d564; emu_btlact
bool SetTarget(Battle &bt, uint64_t p, int32_t flags) {
    uint8_t *B = bt.b.data();
    const uint8_t *t = EntryAct(bt, p);
    if (!t[0]) return false;
    const int32_t id = S32(t + 4);
    for (int i = 0; i < 13; ++i) {
        const uint64_t q = U64(B + 0x7ea0 + 8 * i);
        if (q && S32(EntryAct(bt, q) + 4) == id) return false;
    }
    const uint32_t b8 = U32(t + 0xb8);
    if (b8 & 0x20400u) return false;
    if (!(flags & 2) && (t[0xb4] & 0x40)) return false;
    if (!(flags & 4) && (t[0xb4] & 0x80)) return false;
    if (S32(t + 0x14) == 0 && (b8 & 0x800u)) return false;
    const int32_t n = S32(B + 0x7e9c);
    W32(B + 0x7e9c, static_cast<uint32_t>(n) + 1u);
    IW64(bt, 0x7ea0 + 8 * static_cast<int64_t>(n), p);
    return true;
}

// PARITY: VERIFIED BattleClass::SetRandomTarget @ 0x39d62c..0x39d838; emu_btlact
int32_t SetRandomTarget(Battle &bt, int32_t side, int32_t flags) {
    uint8_t *B = bt.b.data();
    Hooks &h = *bt.h;
    std::memset(B + 0x7e9c, 0, 0x6c);
    const int32_t hi = side == 0 ? bt.party_slots : 13;
    const int32_t lo = side == 0 ? 0 : 5;
    if (lo >= hi) return 0;
    int32_t w = 0;
    for (int32_t k = lo; k < hi; ++k) {
        if (k >= kActors) break;  // past the 13 BTLACTs (other memory in the original)
        const uint8_t *c = bt.Act(k);
        if (S32(c + 0x14) == 1 && (c[0xb4] & 0x80)) continue;
        if ((flags & 8) && U64(B + 0x7e90) && S32(EntryAct(bt, U64(B + 0x7e90)) + 4) == S32(c + 4)) continue;
        if (!SetTarget(bt, bt.ActPtr(k), flags)) continue;
        const uint32_t b8 = U32(c + 0xb8);
        if ((b8 & 0x2000000u) && !((b8 & 0xc02u) | (U32(c + 0xb4) & 0x1ec0u))) {
            PickTarget(bt, bt.ActPtr(k));  // the provoker (0x39d72c)
            return 1;
        }
        w += S32(c + 0xa0) == 0 ? 3 : 2;
    }
    if (S32(B + 0x7e9c) == 0) return 0;
    for (int64_t j = 0; j < S32(B + 0x7e9c); ++j) {
        const uint64_t e = IU64(bt, 0x7ea0 + 8 * j);
        if (!CheckEquipFlag(*bt.g, EntryAct(bt, e), 0x4000)) continue;
        if (h.Rand(100) <= 0x31) {
            PickTarget(bt, e);
            return 1;
        }
    }
    int32_t r = h.Rand(w);
    const int32_t n = S32(B + 0x7e9c);
    for (int64_t j = 0; j < n; ++j) {
        const uint64_t e = IU64(bt, 0x7ea0 + 8 * j);
        r = AddS(r, S32(EntryAct(bt, e) + 0xa0) != 0 ? -2 : -3);
        if (r <= 0) {
            PickTarget(bt, e);
            return 1;
        }
    }
    return 0;
}

// PARITY: VERIFIED BattleClass::CreateTargetIDList @ 0x38bfd0..0x38c324 (table 0x318120; GameClass::QuickSort @ 0x3e2d48; the sprite size a hook); emu_btlact
int32_t CreateTargetIDList(Battle &bt, uint8_t *out, int32_t kind, int32_t flags, uint64_t act_ptr) {
    int32_t ids[16];
    for (int32_t &v : ids) v = -1;
    int32_t n = 0;
    const auto alive = [&](const uint8_t *c) {  // 0x38c088 / 0x38c17c
        const int32_t sd = S32(c + 0x14);
        if (sd == 1) return !(c[0xb4] & 0xc0);
        if (sd != 0) return true;
        return !(U32(c + 0xb8) & 0x20400u);
    };
    switch (static_cast<uint32_t>(kind)) {
        case 0:
        case 1:
            if (flags & 1) {
                for (int64_t k = 0; k < bt.party_slots && k < kActors; ++k) {
                    const uint8_t *c = bt.Act(static_cast<int>(k));
                    float w, hh;
                    if (!c[0] || !ObjBox(bt, c, &w, &hh)) continue;
                    if (alive(c) && n < 16) ids[n++] = static_cast<int32_t>(k);
                }
            }
            if (flags & 2) ids[n++] = -2;
            break;
        case 4:
        case 5:
            if (flags & 4) {
                int64_t key[8];
                int32_t tmp[8] = {};
                for (int64_t &v : key) v = 0x7fffffff;
                int32_t cnt = 8;
                for (int k = 5; k < 13; ++k, --cnt) {
                    const uint8_t *c = bt.Act(k);
                    float w = 0, hh = 0;
                    if (!c[0] || !ObjBox(bt, c, &w, &hh)) continue;
                    if (!alive(c)) continue;
                    tmp[n] = k;
                    const int32_t fx = FToI(static_cast<float>(S32(c + 0x63c)) - w * 0.5f);
                    const int32_t fy = FToI(hh * 0.5f + static_cast<float>(S32(c + 0x640)));
                    key[n] = static_cast<int32_t>(static_cast<uint32_t>(cnt) | static_cast<uint32_t>(fx) << 20 |
                                                  static_cast<uint32_t>(fy) << 8);
                    ++n;
                }
                QuickSort(key, tmp, 0, n - 1, 8);
                for (int32_t k = 0; k < n; ++k) ids[k] = tmp[n - 1 - k];
            }
            if (flags & 8) ids[n++] = -4;
            break;
        case 8:
            ids[n++] = -6;
            break;
        case 9: {
            const uint64_t p = U64(bt.b.data() + 0x6e20);
            if (p) {
                ids[n++] = S32(EntryAct(bt, p) + 4);
            } else if (act_ptr) {
                ids[n++] = S32(EntryAct(bt, act_ptr) + 4);
            } else {
                return 0;
            }
            break;
        }
        case 11:
            ids[n++] = -2;
            break;
        default:  // 2, 3, 6, 7, 10, > 11
            return 0;
    }
    if (out && n >= 1)
        for (int32_t k = 0; k < n; ++k) W32(out + 4 * k, static_cast<uint32_t>(ids[k]));
    return n;
}

// PARITY: VERIFIED BattleClass::SetAtkTargetBuf @ 0x39d838..0x39de80 (table 0x3184d0); emu_btlact
void SetAtkTargetBuf(Battle &bt, int32_t kind, uint8_t *a, uint64_t tp, int32_t flags) {
    uint8_t *B = bt.b.data();
    std::memset(B + 0x7f80, 0, 0x68);
    std::memset(B + 0x7e9c, 0, 0x70);
    std::memset(B + 0x7f10, 0, 0x6c);
    const auto set_actor = [&](int k, int32_t f) { SetTarget(bt, bt.ActPtr(k), f); };
    bool have_n = false;  // the paths that reach 0x39dd6c with their own count
    int32_t n = 0;
    switch (static_cast<uint32_t>(kind)) {
        case 0:  // 0x39d8fc
            if (tp && S32(EntryAct(bt, tp) + 0x14) == 0) {
                SetTarget(bt, tp, flags);
                if (S32(B + 0x7e9c) | (flags & 1)) break;
            } else if (flags & 1) {
                break;
            }
            SetRandomTarget(bt, 0, flags);
            break;
        case 1:  // 0x39d990
            for (int64_t k = 0; k < bt.party_slots && k < kActors; ++k) set_actor(static_cast<int>(k), flags);
            break;
        case 2:
            SetRandomTarget(bt, 0, flags);
            break;
        case 3:  // 0x39d9d4: the party's KO members
            std::memset(B + 0x7e9c, 0, 0x6c);
            for (int64_t k = 0; k < bt.party_slots && k < kActors; ++k) {
                const uint8_t *c = bt.Act(static_cast<int>(k));
                if (c[0] && (c[0xb4] & 0x80)) set_actor(static_cast<int>(k), flags | 4);
            }
            break;
        case 4:  // 0x39dbac
            if (tp && S32(EntryAct(bt, tp) + 0x14) == 1) SetTarget(bt, tp, flags);
            n = S32(B + 0x7e9c);
            if (n | (flags & 1)) {
                have_n = true;
                break;
            }
            if (S32(a + 0x14) == 0) {  // 0x39de24: the front enemy
                uint8_t ids[64];
                std::memset(ids, 0xff, sizeof ids);
                const int32_t r = CreateTargetIDList(bt, ids, 4, 4, 0);
                const int32_t id0 = S32(ids);
                if (r >= 1 && id0 >= 0) {
                    const int32_t c = S32(B + 0x7e9c);
                    IW64(bt, 0x7ea0 + 8 * static_cast<int64_t>(c),
                         bt.base + kActBase + static_cast<uint64_t>(static_cast<uint32_t>(id0)) * kActSize);
                    n = AddS(c, 1);
                    have_n = true;
                    break;
                }
            }
            SetRandomTarget(bt, 1, flags);
            break;
        case 5:  // 0x39dc88
            for (int k = 5; k < 13; ++k) set_actor(k, flags);
            break;
        case 6:
            SetRandomTarget(bt, 1, flags);
            break;
        case 7:  // 0x39da44: the enemies' KO ones
            std::memset(B + 0x7e9c, 0, 0x6c);
            for (int k = 5; k < 13; ++k) {
                const uint8_t *c = bt.Act(k);
                if (c[0] && (c[0xb4] & 0x80)) set_actor(k, flags | 4);
            }
            break;
        case 8:  // 0x39dc2c
            for (int k = 0; k < 13; ++k) set_actor(k, flags);
            break;
        case 9:
            if (tp) SetTarget(bt, tp, flags);
            break;
        case 10:
            SetRandomTarget(bt, 2, flags);
            break;
        case 11: {  // 0x39d920: the other side, not the actor
            const bool enemy = S32(a + 0x14) == 1;
            const int32_t lo = enemy ? 5 : 0, hi = enemy ? 13 : bt.party_slots;
            for (int32_t k = lo; k < hi && k < kActors; ++k)
                if (S32(a + 4) != S32(bt.Act(k) + 4)) set_actor(k, flags);
            break;
        }
        case 12:  // 0x39dc08
            W64(B + 0x7e90, SelfPtr(bt, a));
            SetRandomTarget(bt, S32(a + 0x14) != 0 ? 1 : 0, flags | 8);
            W64(B + 0x7e90, 0);
            break;
        default:
            break;
    }
    if (!have_n) n = S32(B + 0x7e9c);
    W32(B + 0x7e98, static_cast<uint32_t>(flags));
    for (int64_t k = 0; k < n; ++k) IW64(bt, 0x7f10 + 8 * k, IU64(bt, 0x7ea0 + 8 * k));
    W32(B + 0x7f08, static_cast<uint32_t>(n));
    std::memset(B + 0x7e9c, 0, 0x6c);
}

// PARITY: VERIFIED BattleClass::ChrActionAttack @ 0x3a59fc..0x3a62dc (table 0x318526; the sprite / palette / effect players hooks); emu_btlact
void ChrActionAttack(Battle &bt, uint8_t *a) {
    uint8_t *B = bt.b.data();
    Hooks &h = *bt.h;
    const int64_t ao = Off(bt, a);
    const int64_t eo = ao + 32 * static_cast<int64_t>(S32(a + 0x608));  // the entry (+0x508 + 32 * i)
    const int64_t so = eo + 0x510;                                       // x22: its step
    const auto set_step = [&](int32_t v) { IW32(bt, so, static_cast<uint32_t>(v)); };
    // The cover actor's +0x506 mark (0x3a5df0.. / 0x3a5f24..): with an
    // entry +0x51c >= 0 and +0x628, that BTLACT's +0x504 set and +0x506
    // clear: +0x506 = 1, BattleClass+0x6ce8 + 1; then +0x51c = -1.
    const auto release_cover = [&]() {
        const int32_t c = IS32(bt, eo + 0x51c);
        if (c < 0 || !a[0x628]) return false;
        const int64_t co = kActBase + static_cast<int64_t>(c) * static_cast<int64_t>(kActSize);
        if (IB8(bt, co + 0x504) && !IB8(bt, co + 0x506)) {
            IW8(bt, co + 0x506, 1);
            W32(B + 0x6ce8, U32(B + 0x6ce8) + 1u);
        }
        IW32(bt, eo + 0x51c, 0xffffffffu);
        return true;
    };
    // The target's counterattack condition (0x3a5c68.. / 0x3a5ec0..): one
    // target, +0xc0 bit 8, not +0xb4 bit 5, the other side, BattleClass+0x7df0
    // bit 9 clear, not +0xbc bit 24.
    const auto can_counter = [&](const uint8_t *t) {
        return (U32(t + 0xc0) & 0x100u) && !(t[0xb4] & 0x20) && S32(a + 0x14) != S32(t + 0x14) &&
               !(B[0x7df1] & 2) && !(t[0xbf] & 1);
    };
    const auto zero_list = [&] { std::memset(B + 0x7e9c, 0, 0x6c); };
    // +0x7ea0 from +0x7f10 (or the cover +0x7f80 for a +0xbc bit 2 target).
    const auto build_list = [&](int32_t n) {
        for (int64_t k = 0; k < n; ++k) {
            const uint64_t p = IU64(bt, 0x7f10 + 8 * k);
            IW64(bt, 0x7ea0 + 8 * k, (EntryAct(bt, p)[0xbc] & 4) ? IU64(bt, 0x7f80 + 8 * k) : p);
        }
    };
    int32_t cur = IS32(bt, so);
    switch (static_cast<uint32_t>(cur)) {
        case 0:  // 0x3a5a64
            set_step(1);
            if (!a[0x628]) {
                h.AttackPalette(a);
                W32(B + 0x7df8, static_cast<uint32_t>(Max(S32(B + 0x7df8), 6)));
                W32(B + 0x7df4, U32(B + 0x7df4) | 2u);
                return;
            }
            break;
        case 1:  // 0x3a5b90
            if (!a[0x628]) h.SetStatusPal(a);
            break;
        case 2:  // 0x3a5d84
            W32(B + 0x50, U32(B + 0x50) & 0xffffffcfu);
            cur = AddS(IS32(bt, so), 1);
            set_step(cur);
            [[fallthrough]];
        case 3: {  // 0x3a5d9c: the added-status messages
            const uint32_t c4 = U32(a + 0xc4);
            if (!(a[0xbf] & 8) && c4) {
                int32_t i = IS32(bt, eo + 0x518);
                if (i <= 14) {
                    do {
                        const uint32_t bit = 1u << (static_cast<uint32_t>(i) & 31u);
                        if (bit & c4) {  // 0x3a6160
                            const std::string m = h.SystemMessage(AddS(i, 0x12b));
                            if (!m.empty()) {
                                StartTopMessage(bt, m, 0x1e);
                                W32(B + 0x7df4, U32(B + 0x7df4) | 0x100u);
                                if (S32(B + 0x7d70) == -1)
                                    W32(B + 0x7d70, static_cast<uint32_t>(Max(1, DivPow2(MulS(S32(B + 0x7de4), 40), 4))));
                            }
                            if (bit & 0xc0u)
                                set_step(5);
                            else
                                IW32(bt, eo + 0x518, static_cast<uint32_t>(IS32(bt, eo + 0x518)) + 1u);
                            return;
                        }
                        i = AddS(i, 1);
                        IW32(bt, eo + 0x518, static_cast<uint32_t>(i));
                    } while (i != 15);
                }
                W32(a + 0xc4, 0);
            }
            set_step(AddS(cur, 1));
            if (release_cover()) return;
            set_step(AddS(cur, 2));
            goto build;
        }
        case 4:  // 0x3a5df0
            if (release_cover()) return;
            set_step(5);
            goto build;
        case 5:
            goto build;
        case 500:  // 0x3a5f14
            W32(B + 0x7df4, U32(B + 0x7df4) | 8u);
            release_cover();
            set_step(AddS(IS32(bt, so), 1));
            return;
        case 501: {  // 0x3a5b08: the target counterattacks
            const uint64_t tp = U64(B + 0x7f10);
            uint8_t *t = PtrAct(bt, tp);
            if (!t) return;
            const int32_t idx = S32(t + 0x254);
            W32(t + 0xc0, U32(t + 0xc0) | 0x10000000u);
            TopText(bt, h.BattleText(idx));
            const int32_t side = S32(t + 0x14), slot = S32(t + 4);
            const uint32_t bc = U32(t + 0xbc);
            W32(t + 0xbc, bc & 0xff7fffffu);
            ObjLayer(bt, t, side == 0 && slot < bt.party_slots && slot > -1 ? slot + 2 : 1);
            const int32_t x = side != 0 ? S32(t + 0x63c)
                                        : static_cast<int32_t>(static_cast<uint32_t>(slot) * 12u + ((bc & 0x8000u) ? 0x190u : 0x178u));
            const int32_t y = S32(t + 0x640);
            ObjHome(bt, t, static_cast<float>(x), static_cast<float>(y));
            MovePos(bt, t, F2I(x), F2I(y), -1, -1);
            W32(t + 0xbc, U32(t + 0xbc) | 0x1000000u);
            W64(t + 0x448, SelfPtr(bt, a));
            W32(B + 0x7df0, U32(B + 0x7df0) | 0x200u);  // rodata 0x6f720 = {0x200, 4}
            W32(B + 0x7df4, U32(B + 0x7df4) | 4u);
            W32(t + 0x420, 1);
            W32(t + 0x468, 0);
            W32(t + 0x418, 1);  // rodata 0x6f650 = {1, 0}
            W32(t + 0x41c, 0);
            W32(t + 0x434, S32(a + 0x14) == 1 ? 4u : 0u);
            SetStartAction(bt, t, 0xa, false);
            ResetAction(bt, a);
            return;
        }
        default:
            return;
    }
    // 0x3a5ba0: the swing
    IW32(bt, eo + 0x518, 0);
    IW32(bt, eo + 0x51c, 0xffffffffu);
    if (IS32(bt, eo + 0x514) == 0) {
        const int64_t k = S32(a + 0x41c);
        SetAtkTargetBuf(bt, IS32(bt, ao + 0x434 + 4 * k), a, IU64(bt, ao + 0x448 + 8 * k), 0);
    }
    if (S32(B + 0x7f08) <= 0) {
        ResetAction(bt, a);
        return;
    }
    SetUseWeaponParam(bt, a, IS32(bt, eo + 0x514));
    if (!(a[0xbf] & 8) && CheckProtect(bt, a, EntryAct(bt, U64(B + 0x7f10)))) {  // 0x3a5c10: the cover
        const uint32_t serial = U32(B + 0x8130);
        uint8_t *cv = PtrAct(bt, U64(B + 0x7f80));
        if (cv) {
            W64(cv + 0x4e0, SelfPtr(bt, a));
            W64(cv + 0x4e8, U64(B + 0x7f10));
        }
        W64(B + 0x7f10, U64(B + 0x7f80));
        if (cv) SetStartAction(bt, cv, 0xd, false);
        const uint8_t *t = EntryAct(bt, U64(B + 0x7f10));
        if (!a[0x628]) {
            if (t[0x504] && !t[0x506] && cv) {
                cv[0x506] = 1;
                W32(B + 0x6ce8, U32(B + 0x6ce8) + 1u);
            }
        } else {
            W32(B + 0x8130, serial);
            IW32(bt, eo + 0x51c, static_cast<uint32_t>(S32(t + 4)));
        }
    }
    if (S32(B + 0x7f08) == 1) {  // 0x3a5c68: the counter-block roll
        const uint64_t tp = U64(B + 0x7f10);
        uint8_t *t = PtrAct(bt, tp);
        if (t && can_counter(t)) {
            W32(t + 0xc0, U32(t + 0xc0) | 0x10000000u);
            if (h.Rand(100) <= S32(t + 0x21c)) {  // 0x3a6238
                TopText(bt, h.BattleText(S32(t + 0x254)));
                ObjAnime(bt, a, 0);
                W32(B + 0x7e9c, 1);
                W64(B + 0x7ea0, tp);
                if (a[0x628]) h.PlayAttackMotion(a);
                h.PlayAttackEffect(a, true);
                ObjLayer(bt, t, 7);
                h.PlayActionEffect(0x15, t, nullptr, 7);
                W32(B + 0x7df4, U32(B + 0x7df4) | 8u);
                set_step(500);
                return;
            }
        }
    }
    if (CheckClitical(bt, a)) {  // 0x3a5cd4
        W32(a + 0xb8, U32(a + 0xb8) | 0x2000u);
        W32(a + 0xc0, U32(a + 0xc0) | 0x400u);
        W32(B + 0x70, 3);
        W32(B + 0x74, 3);
        W32(B + 0x6c, 0xffffffffu);  // GameClass::_color_tbl[0] @ 0x319a50
        W32(B + 0x50, U32(B + 0x50) | 0x30u);
        W32(B + 0x78, 2);
    }
    ObjAnime(bt, a, 0);
    zero_list();
    {
        const int32_t n = S32(B + 0x7f08);
        if (n >= 1) {
            build_list(n);
            W32(B + 0x7e9c, static_cast<uint32_t>(n));
            const uint32_t f = U32(B + 0x7df0);
            const uint32_t cmd = U32(a + 0x418), mg = U32(a + 0x46c);
            for (int64_t k = 0; k < n; ++k) {
                if (f & 0x200u) continue;
                uint8_t *t = PtrAct(bt, IU64(bt, 0x7ea0 + 8 * k));
                if (!t) continue;
                W64(t + 0x4f0, SelfPtr(bt, a));
                W32(t + 0x4f8, cmd);
                W32(t + 0x4fc, mg);
            }
            int64_t k = 0;
            do {
                uint8_t *t = PtrAct(bt, IU64(bt, 0x7ea0 + 8 * k));
                if (t) SetNormalPhysicAttack(bt, a, t, false);
                ++k;
            } while (k < S32(B + 0x7e9c));
        }
    }
    if (a[0x628]) h.PlayAttackMotion(a);
    h.PlayAttackEffect(a, false);
    W32(B + 0x7df4, U32(B + 0x7df4) | 8u);
    W32(a + 0xc0, U32(a + 0xc0) & 0xfffffbffu);
    set_step(AddS(IS32(bt, so), 1));
    IW32(bt, eo + 0x514, static_cast<uint32_t>(IS32(bt, eo + 0x514)) + 1u);
    return;
build:  // 0x3a5e50: the hits shown, the second hand, the counterattack check
    zero_list();
    {
        const int32_t n = S32(B + 0x7f08);
        if (n > 0) {
            build_list(n);
            W32(B + 0x7e9c, static_cast<uint32_t>(n));
        }
        B[0x7db0] = 1;
        B[0x7db1] = 1;
        if (n > 0 && S32(B + 0x7f08) == 1) {
            const uint8_t *t = EntryAct(bt, U64(B + 0x7f10));
            if (can_counter(t) && (AddS(S32(t + 0x30), S32(t + 0xc8)) > 0 || !(U16(t + 0xe0) & 0x1ee0))) {
                set_step(500);
                return;
            }
        }
    }
    if (a[0x15c] && IS32(bt, eo + 0x514) < 2) {
        set_step(0);
        return;
    }
    ResetAction(bt, a);
}

}  // namespace ffd::game::btl

namespace ffd::game::btl {

// ---------------------------------------------------------------------------
// Milestone 46: the frame driver's callees (IsBtlWait, IsChrAction,
// TopMessageExec, BtlBgExec), the auto command (CheckPlayerAutoCommand) and
// the row-change positions (SetPlayerBasePos, MoveBasePos).

// PARITY: VERIFIED BattleClass::IsBtlWait @ 0x384850..0x384a8c (GetTouchInfo / KeyRepeat / ReserveSE / IsObjMoving / MtxEfcManager::IsPlaying hooks); emu_btlact
int32_t IsBtlWait(Battle &bt) {
    uint8_t *B = bt.b.data();
    Hooks &h = *bt.h;
    uint32_t f = U32(B + 0x7df4);  // w8
    bool wait = false;            // w20
    const auto store = [&](uint32_t clear) {
        f &= ~clear;
        W32(B + 0x7df4, f);
    };
    if ((f & 1u) && B[0x38]) {  // 0x384878: a message the player taps through
        bool pressed = h.TouchByte(0x10) != 0;
        if (B[0x3f] & 1) pressed = h.TouchByte(6) != 0 ? true : h.KeyRepeat(0x100000);
        const int32_t left = S32(B + 0x40);
        if (!pressed || left >= 1) {  // 0x384a74
            f = U32(B + 0x7df4);
            wait = true;
            W32(B + 0x40, static_cast<uint32_t>(SubS(left, 1)));
        } else {  // 0x3848b8
            h.ReserveSE(1);
            f = U32(B + 0x7df4);
            B[0x38] = 0;
            store(1u);
        }
    }
    if (f & 2u) {  // 0x384914: the frame wait
        const int32_t v = S32(B + 0x7df8);
        if (v < 1) {
            store(2u);
        } else {
            wait = true;
            W32(B + 0x7df8, static_cast<uint32_t>(v - 1));
        }
    }
    if (f & 4u) {  // 0x38492c: sprites moving
        const bool moving = h.ObjMoving();
        f = U32(B + 0x7df4);
        if (moving)
            wait = true;
        else
            store(4u);
    }
    if (f & 8u) {  // 0x384954: effects playing
        const bool playing = h.EfcPlaying();
        f = U32(B + 0x7df4);
        if (playing)
            wait = true;
        else
            store(8u);
    }
    if (f & 0x10u) {  // 0x38497c: the background flash
        if (B[0x50] & 0x11)
            wait = true;
        else
            store(0x10u);
    }
    if (f & 0x20u) {  // 0x384990: the screen flash
        if (B[0xa8] & 0x11)
            wait = true;
        else
            store(0x20u);
    }
    if (f & 0x100u) {  // 0x3849a4: the top message
        if (B[0x7c6c] && S32(B + 0x7d70) != -1)
            wait = true;
        else
            store(0x100u);
    }
    if (f & 0x200u) {  // 0x3849d0
        if (B[0x7d78] && !B[0x7d79])
            wait = true;
        else
            store(0x200u);
    }
    if (f & 0x400u) {  // 0x384a28
        if (B[0x20])
            wait = true;
        else
            store(0x400u);
    }
    return wait ? 1 : 0;
}

// PARITY: VERIFIED BattleClass::IsChrAction @ 0x38ae78..0x38b074; emu_btlact
int32_t IsChrAction(const Battle &bt) {
    const uint8_t *B = bt.b.data();
    if (B[0x7db0] || B[0x7db2]) return 1;
    const int32_t turn = S32(B + 0x8bc0), serial = S32(B + 0x8130);
    if (turn > 0 ? serial > 0 : serial >= 0) return 1;
    for (int k = 0; k < kActors; ++k) {  // the action queue (13 entries, unrolled)
        const int32_t s = S32(B + 0x8138 + 4 * k);
        if (s < 0) continue;
        // (the original reads BattleClass + s * 0x840 + 0x6ac for any s >= 0)
        const int64_t o = kActBase + static_cast<int64_t>(s) * static_cast<int64_t>(kActSize) + 0x504;
        if (o < static_cast<int64_t>(kBattleSize) && B[o]) return 1;
    }
    return 0;
}

// PARITY: VERIFIED BattleClass::CheckPlayerAutoCommand @ 0x38b0e8..0x38b220 (StartBattleScript / EndBattleMenu hooks); emu_btlact
int32_t CheckPlayerAutoCommand(Battle &bt, uint8_t *a) {
    uint8_t *B = bt.b.data();
    Hooks &h = *bt.h;
    uint32_t b4 = U32(a + 0xb4);
    if (!(b4 & 0x600u))  // 0x38b12c: tail call StartBattleScript(0, act, 4, +0x18)
        return h.StartScript(a, 4, S32(a + 0x18)) ? 1 : 0;
    const uint64_t self = SelfPtr(bt, a);
    if (U64(B + 0x6e20) == self) {  // 0x38b150: the menu was open on this actor
        EndBattleMenu(bt, false);
        b4 = U32(a + 0xb4);
    }
    W64(a + 0x4a0, self);
    int32_t kind;
    if (b4 & 0x400u) {  // 0x38b168: confused
        kind = h.Rand(9999) < 7000 ? 2 : 6;
        b4 = U32(a + 0xb4);
    } else {  // 0x38b120
        kind = 4;
        W64(a + 0x4a0, 0);
    }
    W32(a + 0x490, static_cast<uint32_t>(kind));
    W32(a + 0x478, 1);
    if ((b4 & 0x200u) && kind == 6) {  // 0x38b1d4: the first attack command's reach
        int32_t id = S32(a + 0x2b4);
        for (int64_t o = 0x2b8; id >= 0;) {
            const uint8_t *rec = CmdRec(bt, id);  // GameClass::GetCommandAbilityData
            if (rec[0x26] == 1) {
                if (rec[0x1c] & 8) W32(a + 0x490, 5);
                break;
            }
            if (o + 4 > static_cast<int64_t>(kActSize)) break;  // (the original reads on past the BTLACT)
            id = S32(a + o);
            o += 4;
        }
    }
    SetCommand(bt, a, 1);
    return 1;
}

// PARITY: VERIFIED BattleClass::TopMessageExec @ 0x3868cc..0x386958 (GetTouchInfo / ReserveSE hooks); emu_btlact
void TopMessageExec(Battle &bt) {
    uint8_t *B = bt.b.data();
    const int32_t v = S32(B + 0x7d70);
    if (v == -1) return;
    if (v == -2) {  // until a tap
        if (!bt.h->TouchByte(0x10)) return;
        bt.h->ReserveSE(1);
        B[0x7c6c] = 0;
        return;
    }
    if (v <= -3) {  // 0x38692c
        W32(B + 0x7d70, static_cast<uint32_t>(v + 1));
        return;
    }
    if (v == 0) return;
    W32(B + 0x7d70, static_cast<uint32_t>(v - 1));
    if (v - 1 == 0) B[0x7c6c] = 0;
}

namespace {
// The flash / blink timer block BtlBgExec runs at +0x50 and BattleMain inlines
// at +0x7c and +0xa8 (0x3846b0.. / 0x384720..): flags at `o`, the repeating
// flash (+0x20 frames, +0x24 the period, +0x28 the repeats; bit 5 on, bit 4
// cleared on the last), the blink (+0x14 frames, +0x18 the period; bit 1 on,
// bit 2 repeating, bit 3 toggled, bit 0 cleared).
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
void FlashExec(uint8_t *B, size_t o) {
    const uint32_t w9 = U32(B + o);
    uint32_t f = w9;
    if (w9 & 0x20u) {
        const int32_t t = S32(B + o + 0x20);
        if (t >= 1) {
            W32(B + o + 0x20, static_cast<uint32_t>(t - 1));
        } else if (S32(B + o + 0x28) == 0) {
            f = w9 & 0xffffffcfu;
            W32(B + o, f);
        } else {
            const int32_t left = S32(B + o + 0x28);
            const int32_t n = SubS(left, 1);
            W32(B + o + 0x28, static_cast<uint32_t>(n));
            W32(B + o + 0x20, U32(B + o + 0x24));
            if (left <= 1) {  // subs + b.gt: the signed `left - 1 > 0` (INT_MIN wraps, not gt)
                f = w9 & 0xffffffefu;
                W32(B + o, f);
                if (n == 0) {
                    f = w9 & 0xffffffcfu;
                    W32(B + o, f);
                }
            }
        }
    }
    if (f & 2u) {
        const int32_t t = S32(B + o + 0x14);
        if (t >= 1) {
            W32(B + o + 0x14, static_cast<uint32_t>(t - 1));
        } else if (!(f & 4u)) {
            W32(B + o, f & 0xfffffffeu);
        } else {
            const uint32_t period = U32(B + o + 0x18);
            f = ((f & 8u) ? (f & 0xfffffffeu) : f) ^ 8u;
            W32(B + o + 0x14, period);
            W32(B + o, f);
        }
    }
}
}  // namespace

// PARITY: VERIFIED BattleClass::BtlBgExec @ 0x386c1c..0x386cd0; emu_btlact
void BtlBgExec(Battle &bt) {
    ShakeExec(bt, bt.b.data() + 0xe4);
    FlashExec(bt.b.data(), 0x50);
}

// PARITY: VERIFIED BattleClass::SetPlayerBasePos @ 0x39b694..0x39b708; emu_btlact
void SetPlayerBasePos(Battle &bt, uint8_t *a) {
    if (S32(a + 0x14) == 1) return;
    int32_t x;
    if (bt.game_mode == 1)
        x = static_cast<int32_t>((S32(a + 0xa0) == 0 ? 0x1b8u : 0x1ccu) + (U32(a + 4) << 3));
    else if (bt.game_mode == 0)
        x = static_cast<int32_t>(U32(a + 4) * 12u + (S32(a + 0xa0) == 0 ? 0x190u : 0x19cu));
    else
        return;
    W32(a + 0x63c, static_cast<uint32_t>(x));
}

// PARITY: VERIFIED BattleClass::MoveBasePos @ 0x391da8..0x391e78 (MovePos / the sprite object's home and facing hooks); emu_btlact
namespace {
// The base x MoveBasePos / ChrActionMoveBasePos (inlined) pick: +0x63c, or the
// back-row slot (+4 * 12 + 0x178) while +0xb5 bit 2 is set (+0xbc bit 15 tracks it;
// players only).
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
int32_t BaseX(uint8_t *a) {
    if (S32(a + 0x14) != 0) return S32(a + 0x63c);
    if (a[0xb5] & 4) {  // 0x391df4 / 0x3a78f0
        W32(a + 0xbc, U32(a + 0xbc) | 0x8000u);
        return static_cast<int32_t>(U32(a + 4) * 12u + 0x178u);
    }
    W32(a + 0xbc, U32(a + 0xbc) & 0xffff7fffu);
    return S32(a + 0x63c);
}
}  // namespace

// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
int32_t MoveBasePos(Battle &bt, uint8_t *a, int32_t frames, bool keep_flip) {
    const int32_t x = BaseX(a);
    const int32_t y = S32(a + 0x640);
    ObjHome(bt, a, static_cast<float>(x), static_cast<float>(y));
    const bool moving = MovePos(bt, a, F2I(x), F2I(y), frames, 0);
    if (!keep_flip) ObjFlip(bt, a, (a[0xbd] & 0x80) || (S32(a + 0x14) == 1 && (a[0xb5] & 4)));
    return moving ? 1 : 0;
}

// PARITY: VERIFIED BattleClass::ChrActionMoveBasePos @ 0x3a7888..0x3a7974 (action kind 16;
// MovePos / the sprite object's home hooks); emu_btlact
void ChrActionMoveBasePos(Battle &bt, uint8_t *a) {
    const int64_t so = Off(bt, a) + 0x510 + 32 * static_cast<int64_t>(S32(a + 0x608));
    const int32_t step = IS32(bt, so);
    if (step == 0) {  // 0x3a78b4: start the walk back
        IW32(bt, so, 1);
        const int32_t x = BaseX(a);
        const int32_t y = S32(a + 0x640);
        ObjHome(bt, a, static_cast<float>(x), static_cast<float>(y));
        if (MovePos(bt, a, F2I(x), F2I(y), -1, 0)) {
            W32(bt.b.data() + 0x7df4, U32(bt.b.data() + 0x7df4) | 4u);
            return;
        }
    } else if (step != 1) {
        return;
    }
    ResetAction(bt, a);  // 0x3a7954
    SetChrWaitAnim(bt, a);
}


// ---------------------------------------------------------------------------
// Milestone 47: the frame driver (BattleMain) and its callees.

namespace {
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
float RF(const uint8_t *p) {
    float f;
    std::memcpy(&f, p, 4);
    return f;
}
// PARITY: GLUE-ADAPTER a bounds-checked store into the original's memory
void WF(uint8_t *p, float f) { std::memcpy(p, &f, 4); }
// The 65-entry quarter-wave table GameClass::GetSin reads (0x319c3c, s16).
constexpr int16_t kSinTable[65] = {
    0,   6,   12,  18,  25,  31,  37,  43,  49,  56,  62,  68,  74,  80,  86,  92,  97,
    103, 109, 115, 120, 126, 131, 136, 142, 147, 152, 157, 162, 167, 171, 176, 181, 185,
    189, 193, 196, 201, 205, 209, 212, 216, 219, 222, 225, 228, 231, 234, 236, 238, 241,
    243, 244, 246, 248, 249, 251, 252, 253, 254, 254, 255, 255, 255, 256};
// [[M +0xb0] + 8 * i]: the command MenuItem list's item i (nullptr if unmapped).
// PARITY: GLUE-ADAPTER an address or a record of the original's memory
uint8_t *MenuItemAt(const Battle &bt, int i) {
    const uint8_t *M = bt.Mem(U64(bt.b.data() + 0x6e40), 0xb8);
    if (!M) return nullptr;
    const uint8_t *arr = bt.Mem(U64(M + 0xb0) + 8 * static_cast<uint64_t>(i), 8);
    return arr ? bt.Mem(U64(arr), 0xb0) : nullptr;
}
// The party's wait poses CheckEscape runs (0x38589c.. / 0x385918..): present,
// not acting (+0x504), not KO / stone (+0xb4 & 0xc0).
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
void PartyWaitAnim(Battle &bt) {
    for (int i = 0; i < bt.party_slots && i < kActors; ++i) {
        uint8_t *a = bt.Act(i);
        if (!a[0] || a[0x504] || (a[0xb4] & 0xc0)) continue;
        SetChrWaitAnim(bt, a);
    }
}
// The party count IsEscapeOK / CheckEscape (inlined) share: the members that
// can act (present, not +0xb4 & 0x1ec0, not +0xb8 bit 1) and those of them
// held (+0xb8 & 0x20400). True when someone can still run.
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
bool CanRun(const Battle &bt) {
    const uint8_t *B = bt.b.data();
    if (B[0x7de8] & 0x10) return false;
    int32_t alive = 0, held = 0;
    for (int i = 0; i < bt.party_slots && i < kActors; ++i) {
        const uint8_t *a = B + kActBase + static_cast<size_t>(i) * kActSize;
        if (!a[0] || (U16(a + 0xb4) & 0x1ec0u) || (a[0xb8] & 2)) continue;
        ++alive;
        if (U32(a + 0xb8) & 0x20400u) ++held;
    }
    return alive != held;  // then the first such member is found (0x385b3c / 0x38ade0)
}
}  // namespace

// PARITY: VERIFIED BattleClass::ShakeExec @ 0x386b60..0x386c18; emu_btlact
void ShakeExec(Battle &bt, uint8_t *s) {
    const uint32_t f = U32(s);
    if (!(f & 1u)) return;
    const int32_t c = AddS(S32(s + 0x14), 1);
    W32(s + 0x14, static_cast<uint32_t>(c));
    if (c < S32(s + 0x18)) return;
    const int32_t sign = (f & 2u) ? -1 : 1;
    if (S32(s + 0xc) >= 1) {
        const int32_t old = S32(s + 4);
        int32_t r = bt.h->Rand(S32(s + 0xc));
        if (old == 0) r = AddS(r, 1);
        W32(s + 4, static_cast<uint32_t>(r) * static_cast<uint32_t>(sign));
    }
    if (S32(s + 0x10) >= 1) {
        const int32_t old = S32(s + 8);
        int32_t r = bt.h->Rand(S32(s + 0x10));
        if (old == 0) r = AddS(r, 1);
        W32(s + 8, static_cast<uint32_t>(r) * static_cast<uint32_t>(sign));
    }
    const uint32_t f2 = U32(s);
    W32(s + 0x14, 0);
    W32(s, f2 ^ 2u);
}

// PARITY: VERIFIED GameClass::GetSin @ 0x3ead5c..0x3eada0; emu_btlact (inside StatusDispExec)
int32_t GetSin(int32_t v) {
    const int32_t w9a = AddS(v, 0x100);
    const int32_t w10a = static_cast<int32_t>(static_cast<uint32_t>(w9a < 0 ? AddS(v, 0x1ff) : w9a) & 0xffffff00u);
    const int32_t w9 = SubS(w9a, w10a);
    const int32_t w10 = w9 > 0x80 ? w9 - 0x80 : w9;
    const int32_t idx = w10 < 0x41 ? w10 : 0x80 - w10;
    // (the original indexes the table for any idx; v + 0x100 < 0 only for v < -0x100)
    const int32_t sv = (idx >= 0 && idx <= 64) ? kSinTable[idx] : 0;
    return w9 > 0x80 ? -sv : sv;
}

// PARITY: VERIFIED BattleClass::IsEscapeOK @ 0x38acb0..0x38ae24; emu_btlact
int32_t IsEscapeOK(const Battle &bt) { return CanRun(bt) ? 1 : 0; }

// PARITY: VERIFIED BattleClass::CheckEscape @ 0x385814..0x385c1c (SetChrWaitAnim a hook); emu_btlact
int32_t CheckEscape(Battle &bt) {
    uint8_t *B = bt.b.data();
    if (S32(B + 0x6dfc) != 2) return 0;
    uint8_t *it = MenuItemAt(bt, 3);  // the run button
    if (!it) return 0;                // (unmapped: the original would fault)
    if (it[0x12] && !B[0x7d78]) {     // 0x3858f0: held
        const uint32_t w22 = U32(B + 0x7dec);
        if (!(w22 & 1u)) {  // the first frame: the attempt starts
            W32(B + 0x7e84, 0);
            W32(B + 0x7dec, w22 | 1u);
            PartyWaitAnim(bt);
            return 0;
        }
        if (IsChrAction(bt)) return 0;
        if (CanRun(bt)) {  // 0x385b70
            if (S32(B + 0x7e80) > 0) return 0;
            if (B[0x7df0] & 4) return 0;
            if (bt.wait_mode == 0) {  // GameClass+0x1a14c
                if (B[0x7c4c]) return 0;
                if (B[0x6e0d] && S32(B + 0x6e18) > 1) return 0;
            }
            if (IsEscapeOK(bt)) {
                const int32_t c = AddS(S32(B + 0x7e84), 1);
                W32(B + 0x7e84, static_cast<uint32_t>(c));
                if (c < S32(B + 0x7e88)) return 0;
                W32(B + 0x6dfc, 5);  // the q-word at 0x6f880: {5, 0, 0, 0}
                W32(B + 0x6e00, 0);
                W32(B + 0x6e04, 0);
                W32(B + 0x6e08, 0);
                return 0;
            }
        }
        // 0x385a90 / 0x385bfc (IsEscapeOK false: unreachable after CanRun, the
        // same test): "cannot escape", once.
        if (B[0x7c6c]) return 0;
        if (w22 & 2u) return 0;
        W32(B + 0x7dec, w22 | 2u);
        TopText(bt, bt.h->SystemMessage(0xff));
        return 0;
    }
    const uint32_t f = U32(B + 0x7dec);
    if (!(f & 1u)) return 0;
    if (f & 2u) B[0x7c6c] = 0;  // 0x385874: released, the attempt ends
    W32(B + 0x7dec, f & 0xfffffffcu);
    it[0x12] = 0;
    PartyWaitAnim(bt);
    return 1;
}

// PARITY: VERIFIED BattleClass::StatusDispExec @ 0x386958..0x386af0 (GetSin / MATH_MIN inline); emu_btlact
void StatusDispExec(Battle &bt) {
    uint8_t *B = bt.b.data();
    for (int k = 0; k < kActors; ++k) {
        uint8_t *a = bt.Act(k);
        if (!a[0]) continue;
        uint8_t *o = bt.Mem(U64(a + 0x648), 0x178);
        if (!o) continue;  // (no sprite object mapped: the original would fault)
        const uint32_t w9 = U32(o + 0x174);
        W32(o + 0xc8, 0);
        const uint32_t b4 = U32(a + 0xb4);
        const uint32_t w10 = w9 & 0xfffffffcu;
        W32(o + 0x174, w10);
        if (b4 & 0xc0u) continue;
        const uint32_t b8 = U32(a + 0xb8);
        if (b8 & 0x400u) continue;
        const int32_t side = S32(a + 0x14);
        if (side == 0 && (b8 & 4u)) W32(o + 0x174, U32(a + 0x1dc) | w10);
        W32(o + 0xc8, 0);
        if (!(b4 & 0x2000u)) continue;
        if (!a[0x505]) continue;
        if (side == 1) {
            WF(o + 0xc8, 0.0f);
            continue;
        }
        const int32_t amp = std::min(6, FToI(RF(o + 0xb4) * 0.125f));  // MATH_MIN(6, ..)
        uint32_t w8 = U32(a + 4) * 3u + U32(B + 0x7dbc);
        {  // % 20 through smull 0x66666667, lsr #35 (logical) + the sign bit
            const uint64_t pr = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(w8)) * 0x66666667LL);
            const uint32_t q = static_cast<uint32_t>(pr >> 35) + static_cast<uint32_t>(pr >> 63);
            w8 -= q * 20u;
        }
        w8 <<= 8;
        int32_t ang;
        {  // / 20 through smull 0x66666667, asr #35 + the sign bit
            const int64_t pr = static_cast<int64_t>(static_cast<int32_t>(w8)) * 0x66666667LL;
            ang = static_cast<int32_t>(static_cast<uint32_t>(pr >> 35) + static_cast<uint32_t>(static_cast<uint64_t>(pr) >> 63));
        }
        const int32_t sn = GetSin(ang);
        int32_t v = (static_cast<int32_t>(static_cast<uint32_t>(sn) * static_cast<uint32_t>(amp)) >> 8);
        v = SubS(v, amp);
        const uint32_t s3 = static_cast<uint32_t>(sn) << 3;
        const int32_t w11 = static_cast<int32_t>(s3 + 0x800u);
        const int32_t wob = (w11 < 0 ? static_cast<int32_t>(s3 + 0xbffu) : w11) >> 10;
        if (S32(a + 0x14) == 1) v = SubS(v, 4);
        W32(a + 0x644, static_cast<uint32_t>(wob));
        WF(o + 0xc8, static_cast<float>(SubS(v, 3)));
    }
}

// PARITY: VERIFIED BattleClass::StartBattleMenu @ 0x38670c..0x386874 (ClsWaitEffect real; SetChrWaitAnim / ReserveSE / the windows' open hooks); emu_btlact
void StartBattleMenu(Battle &bt, uint8_t *a) {
    uint8_t *B = bt.b.data();
    Hooks &h = *bt.h;
    W32(B + 0x7e80, 0);
    W64(B + 0x6e10, 0);
    const uint32_t bc = U32(a + 0xbc);
    B[0x6e0d] = 1;
    W64(B + 0x6e20, SelfPtr(bt, a));
    W32(B + 0x6e30, 4);
    W32(B + 0x6e18, 0);
    W32(a + 0xbc, bc | 0x80000u);
    std::memset(B + 0x6fcc, 0xff, 0xa00);
    std::memset(B + 0x79cc, 0, 0x280);
    uint32_t b8 = U32(a + 0xb8);
    std::memset(a + 0x474, 0, 0x60);
    if (b8 & (1u << 21)) {
        b8 &= ~(1u << 21);
        W32(a + 0x638, 0);
        W32(a + 0x500, 0);
        W32(a + 0xb8, b8);
        ClsWaitEffect(bt, a);
        b8 = U32(a + 0xb8);
    }
    if (b8 & (1u << 23)) {
        b8 &= ~(1u << 23);
        W32(a + 0xb8, b8);
    }
    uint32_t c0 = U32(a + 0xc0);
    if (c0 & 0x100u) {
        c0 &= ~0x100u;
        W32(a + 0xc0, c0);
    }
    if (b8 & (1u << 28)) {
        b8 &= ~(1u << 28);
        W32(a + 0xb8, b8);
    }
    if (c0 & (1u << 20)) {
        c0 &= ~(1u << 20);
        W32(a + 0xc0, c0);
    }
    if (b8 & (1u << 24)) {
        b8 &= ~(1u << 24);
        W32(a + 0xb8, b8);
    }
    if (!(b8 & 0x3120000u)) {
        W32(a + 0x638, 0);
        SetChrWaitAnim(bt, a);
    }
    h.ReserveSE(9);
    for (int k = 0; k < 6; ++k) h.OpenMenuWindow(k);
}

// PARITY: VERIFIED BattleClass::BattleMain @ 0x384164..0x384850 (the menu widgets through Battle::Mem;
// MenuWidget::Update / CalcMoveLength / CalcTouchMove / the managers / BattleMenuExec hooks); emu_btlact
void BattleMain(Battle &bt) {
    uint8_t *B = bt.b.data();
    Hooks &h = *bt.h;
    W64(B + 0xd4, 0);
    W64(B + 0xdc, 0);
    if (S32(B + 0x6de8) >= 2) {
        W32(B + 0x6e78, U32(B + 0x6e78) & 0xff000000u);  // strh wzr +0x6e78, strb wzr +0x6e7a
        h.MenuWidgetUpdate();
        uint8_t *W = bt.Mem(U64(B + 0x6e38), 0x50);
        if (W && !W[0x18]) {  // 0x3841d4: the touch state
            B[0x6e78] = h.TouchByte(4);
            B[0x6e79] = h.TouchByte(6);
            uint8_t tap = 0;
            if (h.TouchByte(0x10) && h.TouchByte(0x14)) tap = h.CalcMoveLength() <= 5.0f ? 1 : 0;
            W = bt.Mem(U64(B + 0x6e38), 0x50);
            B[0x6e7a] = tap;
        }
        if (W && S32(W + 0x40) == 1) {  // 0x38422c: a widget result
            const int32_t kind = S32(W + 0x44);
            if (kind == 200) {
                if (uint8_t *it = MenuItemAt(bt, 1)) it[0x12] = 0;
            } else if (kind == 100) {
                uint8_t *M = bt.Mem(U64(B + 0x6e40), 0xb8);
                const int32_t sel = S32(W + 0x48);
                if (M && sel == -100) {  // 0x384260: the list dragged
                    uint8_t *it = MenuItemAt(bt, 0);
                    const float mv = h.CalcTouchMove();
                    M = bt.Mem(U64(B + 0x6e40), 0xb8);
                    if (it && M) {
                        const int32_t st = S32(it + 0xa8);
                        const float sx = RF(M + 0x28), sy = RF(M + 0x2c);
                        float x = 0.0f;
                        int32_t nst = -1;
                        if (st == 8 && mv < 0.0f) {
                            x = 480.0f;
                            nst = 10;
                        } else if (st == 10 && mv > 0.0f) {
                            x = 586.0f;  // 0x44128000
                            nst = 8;
                        }
                        if (nst >= 0) {
                            WF(M + 0x28, x);
                            W32(it + 0xa8, static_cast<uint32_t>(nst));
                            h.ReserveSE(1);
                        }
                        it[0x12] = 0;
                        if (uint8_t *W2 = bt.Mem(U64(B + 0x6e38), 0x50)) {  // MenuWidget::ResetResultParam
                            W64(W2 + 0x40, 0);
                            W32(W2 + 0x48, 0);
                        }
                        M = bt.Mem(U64(B + 0x6e40), 0xb8);
                        const float dx = sx - RF(M + 0x28), dy = sy - RF(M + 0x2c);  // vector2::operator-
                        const float nx = RF(M + 0x68) + dx, ny = RF(M + 0x6c) + dy;  // vector2::operator+
                        WF(M + 0x58, nx);                                             // vector2::operator=
                        WF(M + 0x5c, ny);
                    }
                } else if (sel == 2) {  // 0x384360: the run-away button
                    h.ReserveSE(10);
                    h.SoundStop(2);
                    W32(B + 0x6de8, 5);
                    W32(B + 0x6dec, 5);
                } else if (M && sel == 0) {  // 0x3842b4: the page toggle
                    if (uint8_t *it = MenuItemAt(bt, 0)) {
                        const int32_t st = S32(it + 0xa8);
                        if (st == 8) {
                            WF(M + 0x28, 480.0f);
                            W32(it + 0xa8, 10);
                        } else if (st == 10) {
                            WF(M + 0x28, 586.0f);
                            W32(it + 0xa8, 8);
                        }
                        it[0x12] = 0;
                    }
                }
            }
        }
        // 0x384394: the auto button (item 1 +0x12)
        if (uint8_t *it = MenuItemAt(bt, 1)) {
            const uint8_t v = it[0x12];
            B[0x6e35] = v;
            if (v) h.SetGameWord1c(2);
            if (uint8_t *P = bt.Mem(U64(B + 0x6e48), 0x10)) {
                P[0xc] = v;
                P[0xd] = v;
            }
        }
        if (!CheckEscape(bt) && !IsBtlWait(bt)) BattleScadule(bt);
        if (B[0x7db6] && !h.EfcNotCheckPlaying()) {  // 0x3843e8: the wait poses
            for (int k = 0; k < kActors; ++k) {
                uint8_t *a = bt.Act(k);
                if (a[0] && !a[0x504]) SetChrWaitAnim(bt, a);
            }
            B[0x7db6] = 0;
        }
        if (B[0x7d78]) {  // 0x384440: the tap counter
            W32(B + 0x7d9c, U32(B + 0x7d9c) + 1u);
            const int32_t t = S32(B + 0x7da4);
            W32(B + 0x7da4, static_cast<uint32_t>(SubS(t, 1)));
            if (!(static_cast<int64_t>(t) - 1 > 0) && h.TouchByte(0x10) && h.TouchByte(0x14)) {
                W32(B + 0x7d8c, U32(B + 0x7d8c) + 4u);
                h.ClearTouchByte(0x14);
                if (S32(B + 0x7d8c) >= S32(B + 0x7d88)) B[0x7d79] = 1;
            }
        } else if (B[0x6e0c] && S32(B + 0x6dfc) == 2) {  // 0x3844a4: the command menu
            if (B[0x6e0d]) {
                BattleMenuExec(bt);
            } else {
                const int32_t head = S32(B + 0x7fe8);
                if (head != S32(B + 0x7fec)) {  // the menu queue's head
                    const int64_t eo = 0x7ff0 + 8 * static_cast<int64_t>(head);
                    uint64_t p = 0;
                    if (eo >= 0 && eo + 8 <= static_cast<int64_t>(kBattleSize)) {  // (the original indexes any head)
                        p = U64(B + eo);
                        W64(B + eo, 0);
                    }
                    const int32_t n = AddS(head, 1);
                    W32(B + 0x7fe8, static_cast<uint32_t>(n % 13));
                    uint8_t *a = p ? PtrAct(bt, p) : nullptr;
                    if (a && !(U16(a + 0xb4) & 0x18c0u) && !(a[0xb8] & 2) && S32(a + 0x1b0) <= 0 && (a[0xbe] & 8))
                        StartBattleMenu(bt, a);
                }
            }
        }
        if (B[0x7c6c]) TopMessageExec(bt);  // 0x384548 (inlined)
    }
    StatusDispExec(bt);  // 0x3845b0
    if (U64(B + 0x28)) h.EfcCtrlExec(0);
    if (U64(B + 0x30)) h.EfcCtrlExec(1);
    h.AnmManagerExec();
    h.ObjManagerExec();
    uint8_t ev[0x38] = {};  // MtxEfcEventCtrl::Initialize (twice)
    for (size_t o : {size_t{0xc}, size_t{0x10}, size_t{0x14}, size_t{0x18}, size_t{0x20}, size_t{0x24}, size_t{0x28},
                     size_t{0x2c}})
        WF(ev + o, 1.0f);
    h.EfcManagerExec(ev);
    if (ev[0x30]) h.ReserveSE2(std::max(0, S32(ev + 0x34)));
    if (ev[0x1c]) std::memcpy(B + 0xd4, ev + 0x20, 16);
    h.ParticleManagerExec();
    ShakeExec(bt, B + 0x100);
    {  // 0x38463c: the sprites' shake offsets
        const float sx = static_cast<float>(S32(B + 0x104)), sy = static_cast<float>(S32(B + 0x108));
        const uint32_t fl = U32(B + 0x100);
        for (int k = 0; k < kActors; ++k) {
            uint8_t *a = bt.Act(k);
            if (!a[0]) continue;
            const bool on = (fl & 1u) && a[0x83d];
            uint8_t *o = bt.Mem(U64(a + 0x648), 0x40);
            if (!o) continue;  // (unmapped: the original would fault)
            W32(o + 0x3c, 0);
            WF(o + 0x34, on ? sx : 0.0f);
            WF(o + 0x38, on ? sy : 0.0f);
        }
    }
    BtlBgExec(bt);
    FlashExec(B, 0x7c);
    FlashExec(B, 0xa8);
    h.PaletteExec();
    W32(B, U32(B) + 1u);
}


// ---------------------------------------------------------------------------
// Milestone 48: the sprite walk, the scheduler's end states and the command
// menu's frame.

// PARITY: VERIFIED BattleClass::MovePos @ 0x391fbc..0x3920c0 (MtxObjCtrl::SetMove, MtxAnmCtrl::SetAnimeID on the mapped object); emu_btlact
int32_t MovePos(Battle &bt, uint8_t *a, int32_t x, int32_t y, int32_t frames, int32_t anim) {
    uint8_t *o = ObjOf(bt, a, 0x1a0);
    if (!o) return bt.h->MovePos(a, x, y, frames, anim) ? 1 : 0;
    const float fx = static_cast<float>(x);
    const int32_t dx = FToI(F32At(o + 0x28) - fx);
    if (dx == 0 && FToI(F32At(o + 0x2c)) == y) return 0;
    if (a[0xb9] & 4) return 0;
    if (frames == -1) {  // MATH_ABS(dx) / 6 (smull 0x2aaaaaab, toward zero)
        const int32_t ab = dx < 0 ? static_cast<int32_t>(0u - static_cast<uint32_t>(dx)) : dx;
        frames = static_cast<int32_t>((static_cast<int64_t>(ab) * 0x2aaaaaab) >> 33);
        if (ab < 0) frames += 1;
    }
    const float fy = static_cast<float>(y);
    if (frames < 1) {  // 0x39207c: placed at once
        WF32(o + 0x28, fx);
        WF32(o + 0x2c, fy);
        W32(o + 0x30, 0);
        if (anim < 0) return 1;
        ObjAnime(bt, a, anim);
        return 1;
    }
    ObjSetMove(o, fx, fy, 0.0f, frames, anim);
    if (S32(a + 0x14) == 0 || a[0x628]) W32(o + 0x40, static_cast<uint32_t>(dx) >> 31);
    ObjAnime(bt, a, 0xd);
    return 1;
}

namespace {
// The fade the end states start on the second flash timer (BattleClass+0xa8):
// +0xa8 = (+0xa8 & ~0xf) | 3, +0xac.. = {255, 255, 0, 255} (rodata 0x6f8a0),
// +0xbc / +0xc0 = frames; with BattleClass+0x7dec bit 11 clear only (and then
// +0x7df4 |= 0x20).
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
void EndFade(Battle &bt, int32_t frames, bool check) {
    uint8_t *B = bt.b.data();
    if (check && (B[0x7ded] & 8)) return;
    const uint32_t a8 = U32(B + 0xa8);
    W32(B + 0xbc, static_cast<uint32_t>(frames));
    W32(B + 0xc0, static_cast<uint32_t>(frames));
    W32(B + 0xac, 255);
    W32(B + 0xb0, 255);
    W32(B + 0xb4, 0);
    W32(B + 0xb8, 255);
    W32(B + 0xa8, (a8 & 0xfffffff0u) | 3u);
    if (check) W32(B + 0x7df4, U32(B + 0x7df4) | 0x20u);
}
// The top message set inline (+0x7c6c = 1, __strcpy_chk into +0x7c6d).
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
void TopLine(Battle &bt, const std::string &msg) {
    uint8_t *B = bt.b.data();
    B[0x7c6c] = 1;
    const size_t n = std::min<size_t>(msg.size(), 0xff);
    std::memcpy(B + 0x7c6d, msg.data(), n);
    B[0x7c6d + n] = 0;
}
}  // namespace

// PARITY: VERIFIED BattleClass::BattleScaduleLose @ 0x391168..0x391274 (GetSystemMessage a hook); emu_btlact
void BattleScaduleLose(Battle &bt) {
    uint8_t *B = bt.b.data();
    const int32_t st = S32(B + 0x6e00);
    if (st == 2) {  // 0x391250
        if (!(B[0x7dd4] & 2)) W32(B + 0x8bb0, 1);
        W32(B + 0x6dec, 4);
    } else if (st == 1) {  // 0x391208
        EndFade(bt, 30, true);
        W32(B + 0x6e00, 2);
    } else if (st == 0) {  // 0x3911a0: "annihilated" (system message 0xfd)
        TopLine(bt, bt.h->SystemMessage(0xfd));
        const uint32_t f4 = U32(B + 0x7df4);
        const int32_t s = S32(B + 0x6e00);
        B[0x38] = 1;
        W32(B + 0x7d70, 0xffffffffu);
        W32(B + 0x7d74, 0xffffffffu);
        W32(B + 0x3c, 0x1100020u);  // rodata 0x6f3f8 = {0x1100020, 10}
        W32(B + 0x40, 10);
        W32(B + 0x7df4, f4 | 1u);
        W32(B + 0x6e00, static_cast<uint32_t>(s + 1));
    }
}

// PARITY: VERIFIED BattleClass::BattleScaduleEscape @ 0x391278..0x391494 (EndBattleMenu / ReserveSE hooks; MtxObjCtrl::SetMove / SetAnimeID on the mapped objects); emu_btlact
void BattleScaduleEscape(Battle &bt) {
    uint8_t *B = bt.b.data();
    Hooks &h = *bt.h;
    const int32_t st = S32(B + 0x6e00);
    if (st == 2) {  // 0x3912fc
        B[0x7c6c] = 0;
        W32(B + 0x6dec, 4);
        return;
    }
    if (st == 1) {  // 0x39130c
        EndFade(bt, 15, true);
        W32(B + 0x6e00, 2);
        return;
    }
    if (st != 0) return;
    // 0x3912bc: the party runs off to the right.
    B[0x7c4c] = 0;
    W32(B + 0x7dec, U32(B + 0x7dec) | 0x400u);
    EndBattleMenu(bt, false);
    for (int64_t k = 0; k < bt.party_slots; ++k) {
        uint8_t *a = bt.Act(static_cast<int>(k));
        if (!a[0] || (a[0xb4] & 0xc0)) continue;
        uint8_t *o0 = ObjOf(bt, a, 0x1a0);
        SetChrStatusNoDisp(bt, a);
        uint8_t *o = ObjOf(bt, a, 0x1a0);
        if (!o || !o0) continue;  // (no object: the original's sprites are always there)
        const float x = F32At(o + 0x28) + -680.0f;
        const int32_t home_y = FToI(F32At(o0 + 0x20));
        const int32_t dx = FToI(x);
        if (dx == 0 && FToI(F32At(o + 0x2c)) == home_y) continue;
        if (a[0xb9] & 4) continue;
        const int32_t ab = dx < 0 ? static_cast<int32_t>(0u - static_cast<uint32_t>(dx)) : dx;  // MATH_ABS
        const float fy = static_cast<float>(home_y);
        if (ab < 12) {  // 0x391350
            WF32(o + 0x2c, fy);
            W32(o + 0x30, 0);
            WF32(o + 0x28, 680.0f);
            continue;
        }
        ObjSetMove(o, 680.0f, fy, 0.0f, static_cast<int32_t>(static_cast<uint32_t>(ab) / 12u), -1);
        if (S32(a + 0x14) == 0 || a[0x628]) W32(o + 0x40, static_cast<uint32_t>(dx) >> 31);
        ObjAnime(bt, a, 0xd);
    }
    W32(B + 0x7df4, U32(B + 0x7df4) | 4u);
    if (!(B[0x7de8] & 0x40)) h.ReserveSE(0xb);
    W32(B + 0x6e00, U32(B + 0x6e00) + 1u);
}

// PARITY: VERIFIED BattleClass::BattleScaduleEnd @ 0x391498..0x391504; emu_btlact
void BattleScaduleEnd(Battle &bt) {
    uint8_t *B = bt.b.data();
    const int32_t st = S32(B + 0x6e00);
    if (st == 1) {
        W32(B + 0x6dec, 4);
    } else if (st == 0) {
        EndFade(bt, 15, true);
        W32(B + 0x6e00, 1);
    }
}

// PARITY: VERIFIED BattleClass::BattleScaduelTelepo @ 0x391508..0x391724 (jump table 0x3184ac; ReserveSE2 / SpriteClass::BoxFSet hooks); emu_btlact
void BattleScaduelTelepo(Battle &bt) {
    uint8_t *B = bt.b.data();
    Hooks &h = *bt.h;
    const uint32_t st = U32(B + 0x6e00);
    switch (st) {
        case 0: {  // 0x391550: the flash on the first timer (+0x50)
            h.ReserveSE2(0x2b);
            const uint32_t f4 = U32(B + 0x7df4), w50 = U32(B + 0x50), s = U32(B + 0x6e00);
            W32(B + 0x64, 20);
            W32(B + 0x68, 20);
            W32(B + 0x7df4, f4 | 0x10u);
            W32(B + 0x54, 0xff00ffffu);  // rodata 0x6f8b0
            W32(B + 0x58, 0xff00ffffu);
            W32(B + 0x5c, 0);
            W32(B + 0x60, 0x80);
            W32(B + 0x50, (w50 & 0xfffffff0u) | 3u);
            W32(B + 0x6e00, s + 1u);
            break;
        }
        case 1:  // 0x3915ac
            EndFade(bt, 30, false);
            W32(B + 0x6e00, 2);
            break;
        case 2: {  // 0x3915dc: the black bars close in
            const int32_t n = static_cast<int32_t>(U32(B + 0x6e04) + 4u);
            W32(B + 0x6e04, static_cast<uint32_t>(n));
            h.BoxFSet(0, 0, 0x280, n, 0xb);
            const int32_t m = S32(B + 0x6e04);
            h.BoxFSet(0, static_cast<int32_t>(0x180u - static_cast<uint32_t>(m)), 0x280, m, 0xb);
            if (S32(B + 0x6e04) >= 0x78) {
                W32(B + 0x7df4, U32(B + 0x7df4) | 0x20u);
                W32(B + 0x6e00, U32(B + 0x6e00) + 1u);
            }
            break;
        }
        case 3:  // 0x3916ac
            h.BoxFSet(0, 0, 0x280, 0x180, 0xb);
            h.ReserveSE2(0);
            W32(B + 0x6dec, 4);
            break;
        default:
            break;
    }
}

namespace {
// The menu actor test StartBattleMenu's callers share (BattleMain @ 0x3844f4,
// BattleMenuExec @ 0x38651c): not +0xb4 & `mask`, not +0xb8 bit 1, no +0x1b0
// wait, +0xbc bit 19.
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
bool MenuReady(const uint8_t *p, uint32_t mask) {
    return !(U16(p + 0xb4) & mask) && !(p[0xb8] & 2) && S32(p + 0x1b0) <= 0 && (p[0xbe] & 8);
}
}  // namespace

// PARITY: VERIFIED BattleClass::BattleMenuExec @ 0x3861d8..0x386684 (jump table 0x3180fc; the menu pages real since Milestone 55; input Hooks); emu_btlact
void BattleMenuExec(Battle &bt) {
    uint8_t *B = bt.b.data();
    Hooks &h = *bt.h;
    const int32_t mode = S32(B + 0x6e18);
    W32(B + 0x6e10, U32(B + 0x6e10) + 1u);
    h.ReserveSoft(0, mode > 1);
    {
        const int32_t t = S32(B + 0x7c68);
        if (t >= 1) W32(B + 0x7c68, static_cast<uint32_t>(t - 1));
    }
    {
        const int32_t t = S32(B + 0x6e30);
        W32(B + 0x6e30, static_cast<uint32_t>(SubS(t, 1)));
        if (t > 1) return;
    }
    uint8_t *act = PtrAct(bt, U64(B + 0x6e20));
    if (S32(B + 0x6dfc) != 2 || !act || !MenuReady(act, 0x1ec0)) {  // 0x3862a0
        h.ReserveSE(1);
        EndBattleMenu(bt, false);
        return;
    }
    if (SetAutoModeCommand(bt, act)) return;  // 0x3862cc
    int32_t m = S32(B + 0x6e18);
    if (B[0x6e34] && m >= 1) {  // 0x3862ec: the cancel key passes the turn on
        if (h.KeyTrigger(0x82) && S32(B + 0x7fe8) != S32(B + 0x7fec)) {  // 0x3864b0
            h.ReserveSE(1);
            uint8_t *a = act;
            const uint64_t ap = U64(B + 0x6e20);
            EndBattleMenu(bt, false);
            const int32_t head = S32(B + 0x7fe8);
            if (head != S32(B + 0x7fec)) {
                const int64_t eo = 0x7ff0 + 8 * static_cast<int64_t>(head);
                uint64_t p = 0;
                if (eo >= 0 && eo + 8 <= static_cast<int64_t>(kBattleSize)) {
                    p = U64(B + eo);
                    W64(B + eo, 0);
                }
                W32(B + 0x7fe8, static_cast<uint32_t>((head + 1) % 13));
                if (uint8_t *q = PtrAct(bt, p))
                    if (MenuReady(q, 0x18c0)) StartBattleMenu(bt, q);
            }
            if (a[0xbb] & 2) {
                W32(a + 0x638, 1);
                SetChrWaitAnim(bt, a);
            }
            AddMenuQueue(bt, ap);
            return;
        }
        m = S32(B + 0x6e18);
    }
    if (m <= 1 ? B[0x7c4c] != 0 : static_cast<uint32_t>(m) <= 5u) {  // 0x386330: a disabled command
        if (!IB8(bt, 0x6f84 + static_cast<int64_t>(S32(B + 0x6e28)))) {
            h.ReserveSE(1);
            const uint32_t f = U32(B + 0x7dec);
            B[0x7c4c] = 0;
            W32(B + 0x6e18, 1);
            W32(B + 0x7dec, f & 0xfff0ffffu);
        }
    }
    if (B[0x7c4c]) {  // 0x386378: the target choice
        const int ov = h.SelectTargetOverride();
        if (!(ov >= 0 ? ov != 0 : SelectTargetExec(bt))) {  // 0x386454
            if (B[0x7c4c]) return;
            if ((S32(B + 0x6e18) & ~1) != 2) return;
            if (!h.StartBattleMenuSkillOverride(false, false)) StartBattleMenuSkill(bt, false, false);
            return;
        }
        if (!B[0x6e0d]) return;
        const uint16_t f24 = U16(CmdRec(bt, S32(B + 0x6e28)) + 0x24);
        int32_t n = (f24 & 0x20) ? 2 : 1;
        int32_t v = 0;  // w10: at the end the last iteration's count before its increment
        do {  // 0x3863f8: the command's targets
            const int32_t c58 = S32(B + 0x7c58);
            v = (static_cast<uint32_t>(c58) | 2u) == 0xbu ? c58 : S32(B + 0x7c54);
            --n;
            uint8_t *a = PtrAct(bt, U64(B + 0x6e20));
            int64_t i = S32(a + 0x478);
            ActW32(a, 0x490 + 4 * i, static_cast<uint32_t>(v));
            i = S32(a + 0x478);
            ActW32(a, 0x4a0 + 8 * i, static_cast<uint32_t>(U64(B + 0x7c60)));
            ActW32(a, 0x4a4 + 8 * i, static_cast<uint32_t>(U64(B + 0x7c60) >> 32));
            i = S32(a + 0x478);
            ActW32(a, 0x4c0 + 4 * i, U32(B + 0x7c5c));
            v = S32(a + 0x478);
            W32(a + 0x478, static_cast<uint32_t>(v) + 1u);
        } while (n != 0);
        B[0x7c4c] = 0;  // 0x386488
        if ((f24 & 0x10) && v <= 0)
            StartSelectCommand(bt, false);
        else
            EndBattleMenu(bt, true);
        return;
    }
    CheckBattleMenuCommand(bt, act);  // 0x386410
    switch (S32(B + 0x6e18)) {
        case 0: {  // 0x386590: the menu opens
            W32(B + 0x6e30, 2);
            W32(B + 0x6e18, 1);
            SetBtlPlayerAbility(*bt.g, h, PtrAct(bt, U64(B + 0x6e20)));
            CheckBattleMenuCommand(bt, PtrAct(bt, U64(B + 0x6e20)));
            if (!h.MenuPageOverride(0)) SetBtlPlayerCommand(bt);
            B[0x6e2c] = 0;
            B[0x6e2d] = 0;
            if (bt.cursor_memory != 1) return;  // GameClass+0x1a158 (Cursor location: Remember)
            const MemberImage *mem = h.Member(U64(PtrAct(bt, U64(B + 0x6e20)) + 8));
            if (!mem) return;
            const int16_t last = S16(mem->data() + 0x494);
            if (last < 1) return;
            const int32_t cnt = S32(B + 0x6e80);
            if (cnt >= 1)
                for (int64_t i = 0; i < cnt; ++i)
                    if (static_cast<uint32_t>(IS32(bt, 0x6e84 + 4 * i)) == static_cast<uint16_t>(last)) {
                        B[0x6e2c] = 1;
                        h.SetFirstSelectID(static_cast<int32_t>(i));
                        return;
                    }
            h.SetFirstSelectID(0);
            return;
        }
        case 1:
            if (!h.MenuPageOverride(1)) BattleMenuMain(bt);
            return;
        case 2:
            if (!h.MenuPageOverride(2)) BattleMenuSkill(bt);
            return;
        case 3:
            if (!h.MenuPageOverride(3)) BattleMenuItem(bt);
            return;
        case 4:
        case 5:
            if (!h.MenuPageOverride(5)) BattleMenuEquipChange(bt);
            return;
        default: return;
    }
}

}  // namespace ffd::game::btl

// ---------------------------------------------------------------------------
// Milestone 49: the command menu's logic layer (EndBattleMenu, the command
// availability, the target choice's start, the auto-battle command).

namespace ffd::game::btl {

namespace {
// A stored MEMBER_STATUS pointer (BTLACT +0x8) -> the roster entry (writable),
// or nullptr outside the 24-member roster.
// PARITY: GLUE-ADAPTER an address or a record of the original's memory
uint8_t *MemberMut(Battle &bt, uint64_t p) {
    if (p < bt.roster_base) return nullptr;
    const uint64_t d = p - bt.roster_base;
    if (d % ability::kMemberSize || d / ability::kMemberSize >= static_cast<uint64_t>(ability::kRosterSize)) return nullptr;
    return bt.g->roster[static_cast<size_t>(d / ability::kMemberSize)].data();
}
// GameClass::GetItemData(int) @ 0x3e78a0: the record for id < 0x280 (unsigned), else null.
// PARITY: GLUE-ADAPTER an address or a record of the original's memory
const uint8_t *ItemData(const GameState &g, int32_t id) {
    return static_cast<uint32_t>(id) < 0x280u ? ItemRec(g, id) : nullptr;
}
// MEMBER_STATUS field reads through a possibly unmapped member (0 then).
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
int16_t MS16(const uint8_t *m, int64_t off) {
    return m && off >= 0 && off + 2 <= static_cast<int64_t>(ability::kMemberSize) ? S16(m + off) : 0;
}
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
uint8_t MB8(const uint8_t *m, int64_t off) {
    return m && off >= 0 && off < static_cast<int64_t>(ability::kMemberSize) ? m[off] : 0;
}
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
int32_t MS32(const uint8_t *m, int64_t off) {
    return m && off >= 0 && off + 4 <= static_cast<int64_t>(ability::kMemberSize) ? S32(m + off) : 0;
}
// PARITY: GLUE-ADAPTER a bounds-checked store into the original's memory
void MW16(uint8_t *m, int64_t off, uint16_t v) {
    if (m && off >= 0 && off + 2 <= static_cast<int64_t>(ability::kMemberSize)) {
        m[off] = static_cast<uint8_t>(v);
        m[off + 1] = static_cast<uint8_t>(v >> 8);
    }
}
// PARITY: GLUE-ADAPTER a bounds-checked store into the original's memory
void MW8(uint8_t *m, int64_t off, uint8_t v) {
    if (m && off >= 0 && off < static_cast<int64_t>(ability::kMemberSize)) m[off] = v;
}
// PARITY: GLUE-ADAPTER a bounds-checked store into the original's memory
void MW32(uint8_t *m, int64_t off, uint32_t v) {
    if (m && off >= 0 && off + 4 <= static_cast<int64_t>(ability::kMemberSize)) W32(m + off, v);
}
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
int32_t BagCount(const GameState &g, int64_t id) {  // [GameClass+0x25338][id]
    return id >= 0 && id < ability::kMaxItems ? g.item_count[static_cast<size_t>(id)] : 0;
}
}  // namespace

// PARITY: VERIFIED BattleClass::IsAbilityUse @ 0x38be28..0x38bf0c; emu_btlact
int32_t IsAbilityUse(Battle &bt, const uint8_t *a, int32_t id) {
    const uint8_t *cmd = CmdRec(bt, id);
    if (U32(a + 0xb4) & static_cast<uint32_t>(static_cast<int32_t>(S16(cmd + 0x18)))) return 0;
    if ((U16(cmd + 0x24) & 0x800) && (a[0xba] & 8) && S32(a + 0x1fc) > 2) return 0;
    if (U16(cmd + 0x1a) == 0) return 1;
    uint32_t hands = 0;  // w22
    if (S32(a + 0x164) >= 1)
        if (const uint8_t *it = ItemData(*bt.g, S32(a + 0x164))) hands = 1u << (it[0x10] & 31);
    if (S32(a + 0x168) >= 1)
        if (const uint8_t *it = ItemData(*bt.g, S32(a + 0x168))) hands |= 1u << (it[0x10] & 31);
    return (hands & static_cast<uint32_t>(static_cast<int32_t>(S16(cmd + 0x1a)))) ? 1 : 0;
}

// PARITY: VERIFIED BattleClass::GetMagicUseLostValue @ 0x39d214..0x39d394; emu_btlact
int32_t GetMagicUseLostValue(Battle &bt, const uint8_t *a, const uint8_t *mg) {
    if (static_cast<uint32_t>(mg[0x18]) - 1u > 1u) return 0;
    const int32_t base = mg[0x19];
    int32_t v = base;
    const bool party = a[0] && S32(a + 0x14) == 0;
    if (party) {
        const int32_t pct = Min(200, Max(0, AddS(S32(MemberBytes(bt, a) + 0x190), 100)));
        v = Max(0, MulDiv100(pct, base));
    }
    if (party) {
        const int32_t pct = Min(100, Max(0, SubS(100, S32(MemberBytes(bt, a) + 0x154))));
        v = Max(0, MulDiv100(pct, v));
    }
    if (base != 0) v = Max(1, v);
    if (static_cast<uint32_t>(mg[0x10]) - 1u <= 1u && party) {
        const int32_t pct = Min(200, Max(0, AddS(S32(MemberBytes(bt, a) + 0x194), 100)));
        return Max(0, MulDiv100(pct, v));
    }
    return v;
}

// PARITY: VERIFIED GameClass::IsItemSelectForCommand @ 0x3e2224..0x3e2294; emu_btlact
bool IsItemSelectForCommand(const uint8_t *cmd, const uint8_t *it, bool flag) {
    const uint16_t f = U16(cmd + 0x1e);
    const uint16_t i20 = U16(it + 0x20);
    uint32_t r = 0;
    if ((f & 0x100) && (i20 & 4)) {
        if (!flag || !(static_cast<uint32_t>(it[0x10]) - 0x18u > 0xffffffe8u)) r = 1;
    }
    if (f & 0x400) r |= (i20 & 0x40) >> 6;
    if (f & 0x800) r |= (i20 & 0x80) >> 7;
    if (f & 0x1000) r |= (i20 & 0x100) >> 8;
    return r != 0;
}

// PARITY: VERIFIED BattleClass::EndBattleMenu @ 0x38911c..0x3892bc (JobsMenuListControl::Release a hook); emu_btlact
void EndBattleMenu(Battle &bt, bool flag) {
    uint8_t *B = bt.b.data();
    if (!B[0x6e0d] || S32(B + 0x6dfc) != 2) return;
    B[0x7c4c] = 0;
    B[0x6e0d] = 0;
    W32(B + 0x6e14, 0);
    if (flag) {
        uint8_t *a = PtrAct(bt, U64(B + 0x6e20));  // (always an image actor: the menu's)
        if (a) SetCommand(bt, a, S32(B + 0x6e28));
        if (a && bt.cursor_memory == 1) {  // GameClass+0x1a158: remember the command
            uint8_t *m = MemberMut(bt, U64(a + 8));
            MW16(m, 0x494, 0xffff);
            for (int64_t o = 0x498; o < 0x4a0; ++o) MW8(m, o, 0);
            for (int64_t o = 0x4a0; o < 0x4a8; ++o) MW8(m, o, 0xff);
            for (int64_t o = 0x4ac; o < 0x4bc; ++o) MW8(m, o, 0xff);
            if (!(a[0xc3] & 0x40)) {
                const int32_t n = S32(a + 0x478);
                MW32(m, 0x49c, static_cast<uint32_t>(n));
                MW16(m, 0x494, static_cast<uint16_t>(S32(B + 0x6e28)));
                MW32(m, 0x498, U32(a + 0x4d0));
                for (int64_t i = 0; n >= 1 && i != static_cast<int64_t>(static_cast<uint32_t>(n)); ++i) {
                    MW16(m, 0x4a0 + 2 * i, static_cast<uint16_t>(ActS32(a, 0x47c + 4 * i)));
                    const uint64_t tp = ActS32(a, 0x4a0 + 8 * i) & 0xffffffffull;
                    const uint64_t tp_hi = static_cast<uint32_t>(ActS32(a, 0x4a4 + 8 * i));
                    MW8(m, 0x4a8 + i, 0x48c + i < static_cast<int64_t>(kActSize) ? a[0x48c + i] : 0);
                    MW16(m, 0x4ac + 2 * i, static_cast<uint16_t>(ActS32(a, 0x490 + 4 * i)));
                    MW16(m, 0x4bc + 2 * i, static_cast<uint16_t>(ActS32(a, 0x4c0 + 4 * i)));
                    const uint64_t p = tp | tp_hi << 32;
                    if (p) {  // the target BTLACT's +0x4 slot
                        const uint8_t *t = PtrAct(bt, p);
                        MW16(m, 0x4b4 + 2 * i, static_cast<uint16_t>(t ? S32(t + 4) : 0));
                    }
                }
            }
        }
    }
    const uint32_t f = U32(B + 0x7dec);
    W64(B + 0x6e20, 0);
    W32(B + 0x6e28, 0xffffffffu);
    W32(B + 0x7dec, f & 0xfff0ffffu);
    for (int k = 0; k < 6; ++k) bt.h->MenuListRelease(k);
}

// PARITY: VERIFIED BattleClass::CheckBattleMenuCommand @ 0x3921f8..0x392330 (IsAbilityUse real; window 0's
// item flags through Battle::Mem); emu_btlact
void CheckBattleMenuCommand(Battle &bt, uint8_t *a) {
    uint8_t *B = bt.b.data();
    W32(B + 0x6e80, 0);
    std::memset(B + 0x6f84, 0, 0x40);
    int32_t n = 0;  // w8
    int32_t id = ActS32(a, 0x2b4);
    for (int64_t o = 0x2b8; id >= 0; o += 4) {
        IW32(bt, 0x6e84 + 4 * static_cast<int64_t>(n), static_cast<uint32_t>(id));
        if ((0x3b4 + id < static_cast<int64_t>(kActSize) && a[0x3b4 + id]) || (a[0xba] & 2))
            IW8(bt, 0x6f84 + id, IsAbilityUse(bt, a, id) & 1);
        n = AddS(S32(B + 0x6e80), 1);
        W32(B + 0x6e80, static_cast<uint32_t>(n));
        id = ActS32(a, o);
    }
    B[0x6f87] = 1;
    B[0x6f88] = 1;
    if (!B[0x6e0d] || !U64(B + 0x6e20) || n < 1) return;
    uint8_t *win = bt.Mem(U64(B + 0x6e50), 0xd0);
    if (!win || !S32(win + 0xc0)) return;
    uint64_t lp = U64(win + 0xc8);
    for (uint32_t i = 0;;) {
        const int32_t cid = IS32(bt, 0x6e84 + 4 * static_cast<int64_t>(i));
        ++i;
        if (uint8_t *e = bt.Mem(lp, 1)) *e = IB8(bt, 0x6f84 + static_cast<int64_t>(cid));
        lp += 0x18;
        if (i >= static_cast<uint32_t>(n)) return;
        if (!S32(win + 0xc0)) return;
    }
}

namespace {
// BattleClass::InitTargetCursor through the harness's override (the game runs the port).
// PARITY: GLUE-ADAPTER one call handed on (the harness records it)
void CallInitTargetCursor(Battle &bt, int32_t v) {
    if (!bt.h->InitTargetCursorOverride(v)) InitTargetCursor(bt, v);
}
}  // namespace

// PARITY: VERIFIED BattleClass::StartSelectTarget @ 0x395ad8..0x395c84 (InitTargetCursor /
// JobsMenuListControl::SetFirstSelectID hooks; the windows through Battle::Mem); emu_btlact
void StartSelectTarget(Battle &bt, int32_t kind) {
    uint8_t *B = bt.b.data();
    Hooks &h = *bt.h;
    W64(B + 0x7c60, 0);
    W32(B + 0x7c50, static_cast<uint32_t>(kind));
    B[0x7c4c] = 1;
    int32_t v;
    if (kind & 0x20) {
        W64(B + 0x7c60, U64(B + 0x6e20));
        v = 9;
        W32(B + 0x7c54, 9);
    } else if (kind & 0x40) {
        v = 8;
    } else if (kind & 0x80) {
        v = (kind & 4) ? 4 : (kind & 8) ? 5 : 0;
    } else if (kind & 1) {
        v = 0;
    } else if (kind & 2) {
        v = 1;
    } else if (kind & 4) {
        v = 4;
    } else if (kind & 8) {
        v = 5;
    } else {
        v = (kind & 0x10) ? 11 : 0;
    }
    bool plain = true;
    if (B[0x6e2d]) {  // 0x395bc0: the remembered target
        const uint8_t *a = PtrAct(bt, U64(B + 0x6e20));
        const uint8_t *m = a ? MemberMut(bt, U64(a + 8)) : nullptr;
        const int64_t i = a ? S32(a + 0x478) : 0;
        if (a && ActS32(a, 0x47c + 4 * i) == MS16(m, 0x4a0 + 2 * i)) {
            plain = false;
            const uint64_t wp = U64(B + 0x6e50) + static_cast<uint64_t>(i + 3) * 0x120;
            CallInitTargetCursor(bt, MS16(m, 0x4ac + 2 * i));
            const uint8_t *win = bt.Mem(wp, 0xd0);
            const int32_t n = win ? S32(win + 0xc0) : 0;
            if (n >= 1) {
                const int16_t key = MS16(m, 0x4bc + 2 * static_cast<int64_t>(S32(a + 0x478)));
                uint64_t lp = U64(win + 0xc8) + 0x10;
                int64_t j = 0;
                for (;;) {
                    const uint8_t *e = bt.Mem(lp, 4);
                    if ((e ? S32(e) : 0) == key) break;
                    ++j;
                    lp += 0x18;
                    if (j == static_cast<int64_t>(static_cast<uint32_t>(n))) {
                        j = 0;
                        break;
                    }
                }
                h.SetFirstSelectID(static_cast<int32_t>(j));
            }
        }
    }
    if (plain) CallInitTargetCursor(bt, v);
    W32(B + 0x7c68, 1);
}

// PARITY: VERIFIED BattleClass::StartSelectCommand @ 0x393dec..0x393e9c (the flag is unused;
// StartBattleMenuSkill a hook); emu_btlact
void StartSelectCommand(Battle &bt, bool /*flag*/) {
    uint8_t *B = bt.b.data();
    const uint8_t *cmd = CmdRec(bt, S32(B + 0x6e28));
    uint8_t *a = PtrAct(bt, U64(B + 0x6e20));
    if (!a) return;  // (the original dereferences the menu actor: always set here)
    ActW8(a, 0x48c + static_cast<int64_t>(S32(a + 0x478)), 0);
    if (cmd[0x25] & 4) {
        W32(a + 0xc0, (U32(a + 0xc0) & 0x9fffffffu) | 0x40000000u);
        StartBattleMenu(bt, a);
        return;
    }
    if (U16(cmd + 0x1e) & 1) {
        if (!bt.h->StartBattleMenuSkillOverride(true, false)) StartBattleMenuSkill(bt, true, false);
        return;
    }
    if (cmd[0x1c]) {
        StartSelectTarget(bt, cmd[0x1c]);
        return;
    }
    EndBattleMenu(bt, true);
}

namespace {
// The target pick SetAutoModeCommand repeats: ids[] (16 x -1) from CreateTargetIDList.
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
int32_t AutoTargets(Battle &bt, int32_t (&ids)[16], int32_t kind, int32_t flags, uint64_t act_ptr) {
    uint8_t buf[64];
    std::memset(buf, 0xff, sizeof buf);
    const int32_t n = CreateTargetIDList(bt, buf, kind, flags, act_ptr);
    std::memcpy(ids, buf, sizeof buf);
    return n;
}
// PARITY: GLUE-ADAPTER an address or a record of the original's memory
uint64_t ActAddr(const Battle &bt, int32_t id) {  // BattleClass + 0x1a8 + id * 0x840 (smaddl)
    return bt.base + 0x1a8 + static_cast<uint64_t>(static_cast<int64_t>(id) * 0x840);
}
}  // namespace

// PARITY: VERIFIED BattleClass::SetAutoModeCommand @ 0x38b70c..0x38bb80 (SetBtlPlayerAbility /
// IsAbilityUse / GameClass::IsUseMagic / GetMagicUseLostValue / IsItemSelectForCommand /
// CreateTargetIDList / SetCommand real); emu_btlact
int32_t SetAutoModeCommand(Battle &bt, uint8_t *a) {
    uint8_t *B = bt.b.data();
    if (!B[0x6e35]) return 0;
    const uint64_t self = SelfPtr(bt, a);
    if (U64(B + 0x6e20) == self) EndBattleMenu(bt, false);
    uint8_t *m = MemberMut(bt, U64(a + 8));
    SetBtlPlayerAbility(*bt.g, *bt.h, a);
    bool fallback = true;
    const int16_t last = MS16(m, 0x494);
    const int32_t ncmd = S32(a + 0x2b0);
    if (last >= 0 && ncmd >= 1) {
        const int32_t want = static_cast<uint16_t>(last);
        bool found = false;
        for (uint64_t o = 0; o != static_cast<uint64_t>(static_cast<uint32_t>(ncmd)) * 4; o += 4)
            if (ActS32(a, 0x2b4 + static_cast<int64_t>(o)) == want) {
                found = true;
                break;
            }
        if (found && IsAbilityUse(bt, a, want)) {
            const uint8_t *cmd = CmdRec(bt, MS16(m, 0x494));
            int32_t k27 = 0;
            bool ok = true;
            if (!(U16(cmd + 0x1e) & 1)) {
                k27 = MS32(m, 0x49c);
            } else {
                if (!(cmd[0x20] & 1)) {  // the remembered spells still castable
                    int64_t k = 0;
                    if (MS32(m, 0x49c) >= 1) {
                        for (;;) {
                            const int16_t id = MS16(m, 0x4a0 + 2 * k);
                            const uint8_t *mg = MagicRec(bt, id);
                            if (id < 1) break;
                            if (!(a[0xc3] & 0x40)) {  // GameClass::IsUseMagic(member +0x30, id)
                                const int8_t who = static_cast<int8_t>(MB8(m, 0x30));
                                const int32_t q = (id < 0 ? id + 7 : id) >> 3;
                                if (!((RosterByte(*bt.g, who, 0x2b4 + q) >> (id & 7)) & 1)) break;
                            }
                            const uint32_t b4 = U32(a + 0xb4);
                            if (!(mg[0x10] >= 0x11 && !(b4 & 0x20))) {
                                if ((b4 & 8) && (mg[0x20] & 0x20)) break;
                                if ((b4 & 0x20) && !(mg[0x20] & 0x40)) break;
                            }
                            const int32_t lost = GetMagicUseLostValue(bt, a, mg);
                            const uint8_t t = mg[0x18];
                            if (static_cast<uint32_t>(t) - 1u < 2u) {
                                if (S32(a + 0x38) < lost) break;
                            } else if (t != 0) {
                                break;
                            }
                            ++k;
                            if (k >= MS32(m, 0x49c)) break;
                        }
                    }
                    k27 = static_cast<int32_t>(k);
                } else {  // the remembered items still in the bag / in hand
                    int64_t k = 0;
                    if (MS32(m, 0x49c) >= 1) {
                        for (;;) {
                            const int16_t id = MS16(m, 0x4a0 + 2 * k);
                            if (const uint8_t *it = ItemData(*bt.g, id))
                                if (!IsItemSelectForCommand(cmd, it, false)) break;
                            if (!MB8(m, 0x4a8 + k)) {
                                if (BagCount(*bt.g, id) < 1) break;
                            } else if (static_cast<uint16_t>(MS16(m, 0x4e)) != static_cast<uint16_t>(id) &&
                                       static_cast<uint16_t>(MS16(m, 0x50)) != static_cast<uint16_t>(id)) {
                                break;  // (the hands MEMBER_STATUS +0x4e / +0x50)
                            }
                            ++k;
                            if (k >= MS32(m, 0x49c)) break;
                        }
                    }
                    k27 = static_cast<int32_t>(k);
                }
                ok = k27 == MS32(m, 0x49c);
            }
            if (ok) {  // 0x38b980: the remembered command and targets
                if (k27 >= 1) {
                    for (int64_t k = 0; k < k27;) {
                        ActW32(a, 0x47c + 4 * k, static_cast<uint32_t>(static_cast<int32_t>(MS16(m, 0x4a0 + 2 * k))));
                        ActW8(a, 0x48c + k, MB8(m, 0x4a8 + k));
                        const int32_t kind = MS16(m, 0x4ac + 2 * k);
                        ActW32(a, 0x490 + 4 * k, static_cast<uint32_t>(kind));
                        ActW32(a, 0x4c0 + 4 * k, static_cast<uint32_t>(static_cast<int32_t>(MS16(m, 0x4bc + 2 * k))));
                        int32_t ids[16];
                        const int32_t n = AutoTargets(bt, ids, kind, 5, self);
                        const int32_t want_t = MS16(m, 0x4b4 + 2 * k);
                        bool hit = false;
                        if (static_cast<uint32_t>(want_t) <= 0xcu && n >= 1)
                            for (int32_t j = 0; j < n && j < 16; ++j)
                                if (ids[j] == want_t) {
                                    hit = true;
                                    break;
                                }
                        if (hit) {
                            const uint64_t p = ActAddr(bt, want_t);
                            ActW32(a, 0x4a0 + 8 * k, static_cast<uint32_t>(p));
                            ActW32(a, 0x4a4 + 8 * k, static_cast<uint32_t>(p >> 32));
                        } else {
                            W64(a + 0x4a0, ActAddr(bt, ids[0]));  // (always slot 0: the original's store)
                        }
                        k27 = MS32(m, 0x49c);
                        ++k;
                    }
                }
                W32(a + 0x478, static_cast<uint32_t>(k27));
                W32(a + 0x4d0, static_cast<uint32_t>(MS32(m, 0x498)));
                SetCommand(bt, a, MS16(m, 0x494));
                fallback = false;
            }
        }
    }
    if (fallback) {  // 0x38ba54: the first command of kind 1 (attack), else defend
        int32_t id = ActS32(a, 0x2b4);
        const uint8_t *cmd = nullptr;
        for (int64_t o = 0x2b8; id >= 0; o += 4) {
            const uint8_t *c = CmdRec(bt, id);
            if (c[0x26] == 1) {
                cmd = c;
                break;
            }
            id = ActS32(a, o);
        }
        if (!cmd) {
            W64(a + 0x4a0, self);
            W32(a + 0x4d0, 0);
            W32(a + 0x490, 9);
            W32(a + 0x478, 1);
            SetCommand(bt, a, 3);
        } else {
            const bool b3 = cmd[0x1c] & 8;
            const int32_t kind = b3 ? 5 : 4;
            int32_t ids[16];
            const int32_t n = AutoTargets(bt, ids, kind, b3 ? 8 : 4, 0);
            W32(a + 0x490, static_cast<uint32_t>(kind));
            W32(a + 0x4d0, 0);
            W32(a + 0x478, 1);
            W64(a + 0x4a0, n > 0 ? ActAddr(bt, ids[0]) : self);
            SetCommand(bt, a, 1);
        }
    }
    return 1;
}

}  // namespace ffd::game::btl

namespace ffd::game::btl {

// ---------------------------------------------------------------------------
// Milestone 50: the victory states and the wait pose.

namespace {
// The 0x388eb8 helper: __vsprintf_chk(dst, 0, 0x100, fmt, ...). The formats
// that reach it ("%s %s%s", "%s %s %s", the menu text [GameClass+0x4de00]
// [0x150] when it holds "%s") only take string arguments: each %s takes the
// next one, %% is a '%'. The result is cut at 0xff bytes (the buffer).
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
std::string FormatS(const std::string &fmt, const std::string *args, size_t n) {
    std::string out;
    size_t k = 0;
    for (size_t i = 0; i < fmt.size(); ++i) {
        if (fmt[i] == '%' && i + 1 < fmt.size() && fmt[i + 1] == 's') {
            if (k < n) out += args[k];
            ++k;
            ++i;
        } else if (fmt[i] == '%' && i + 1 < fmt.size() && fmt[i + 1] == '%') {
            out += '%';
            ++i;
        } else {
            out += fmt[i];
        }
    }
    if (out.size() > 0xff) out.resize(0xff);
    return out;
}
// The message the victory states show (0x390880..0x3908b4 and its copies):
// the top line (+0x7c6c = 1, +0x7c6d the text), +0x38 = 1, +0x3c.. = rodata
// 0x6f5b8 {0x1100020, 6}, +0x7df4 |= 1. `wait` is the 8-byte +0x7d70 store.
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
void WinLine(Battle &bt, const std::string &msg, uint64_t wait) {
    uint8_t *B = bt.b.data();
    TopLine(bt, msg);
    B[0x38] = 1;
    W64(B + 0x7d70, wait);
    W32(B + 0x3c, 0x1100020u);
    W32(B + 0x40, 6);
    W32(B + 0x7df4, U32(B + 0x7df4) | 1u);
}
// 0x390c60: the messages are done: +0x38 = 1, +0x3c.. = rodata 0x6f6b0
// {0x1100020, 8}, +0x7df4 |= 1, the step 200.
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
void WinDone(Battle &bt) {
    uint8_t *B = bt.b.data();
    B[0x38] = 1;
    W32(B + 0x3c, 0x1100020u);
    W32(B + 0x40, 8);
    W32(B + 0x7df4, U32(B + 0x7df4) | 1u);
    W32(B + kWinState, 200);
}
// The fade of steps 200 (0x390cc8): with BattleClass+0x7ded bit 3 clear.
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
void WinFade(Battle &bt, uint32_t frames, uint32_t alpha) {
    uint8_t *B = bt.b.data();
    if (B[0x7ded] & 8) return;
    const uint32_t a8 = U32(B + 0xa8);
    W32(B + 0xb4, 0);
    W32(B + 0xb8, alpha);
    W32(B + 0xbc, frames);
    W32(B + 0xc0, frames);
    W64(B + 0xac, 0x000000ff000000ffull);
    W32(B + 0xa8, (a8 & 0xfffffff0u) | 3u);
    W32(B + 0x7df4, U32(B + 0x7df4) | 0x20u);
}
}  // namespace

// PARITY: VERIFIED BattleClass::BattleScaduleWin @ 0x390560..0x391168 (jump table 0x3183da; ReserveBGM / the name and menu texts hooks); emu_btlact
void BattleScaduleWin(Battle &bt) {
    uint8_t *B = bt.b.data();
    Hooks &h = *bt.h;
    ability::GameState &g = *bt.g;
    const int32_t st = S32(B + kWinState);
    const auto act_of = [&bt](int64_t i) -> uint8_t * {
        return i >= 0 && i < kActors ? bt.Act(static_cast<int>(i)) : nullptr;
    };
    if (st > 0xc7) {
        if (st == 200) {  // 0x390a80
            const int32_t items = S32(B + kDropItemCount);
            if (items >= 1) {
                B[0x7c6c] = 0;
                WinFade(bt, 8, 0x80);
            } else {
                WinFade(bt, 0x10, 0xff);
            }
            W32(B + kWinState, 201);
        } else if (st == 201 || st == 300) {  // 0x3905ec
            const int32_t items = S32(B + kDropItemCount);
            B[0x7c6c] = 0;
            W32(B + 0x6dec, items >= 1 ? 3u : 4u);
        }
        return;
    }
    if (static_cast<uint32_t>(st) > 0x68u) return;
    // The member steps (3 / 5 / 104 the EXP and level, 4 / 100 / 101 the JP).
    const auto member_step = [&](int32_t i) {  // 0x3907d8
        if (i >= bt.party_slots) return WinDone(bt);
        uint8_t *a = act_of(i);
        if (!a || !a[0] || (a[0xb4] & 0xc0)) {
            W32(B + kWinState, 5);
            return;
        }
        ability::AddExp(g, S32(a + 4), S32(B + kDropExp));
        if (ability::LevelUp(g, S32(a + 4))) {  // 0x39084c
            W32(B + 0x87cc, U32(a + 0x10));
            WinLine(bt, h.SystemMessage(0x103), ~0ull);
            W32(B + kWinState, 4);
            W32(B + 0x6e08, 0);
            return;
        }
        W32(B + kWinState, 100);  // 0x3908bc
        if (S32(B + kDropAp) < 1) {
            W32(B + kWinState, 5);
            return;
        }
        W32(B + kWinState, 101);
    };
    const auto jp_step = [&]() {  // 0x3908d8
        const int32_t i = S32(B + 0x6e04);
        uint8_t *a = act_of(i);
        if (!a || !a[0] || (a[0xb4] & 0xc0) || !ability::IsMemberAddApEnable(g, MemberOf(h, a)) ||
            !ability::AddAp(g, S32(a + 4), S32(B + kDropAp))) {
            W32(B + kWinState, 5);
            return;
        }
        W32(B + 0x87cc, U32(a + 0x10));
        WinLine(bt, h.SystemMessage(0x105), ~0ull);
        W32(B + 0x6e08, 0);
        W32(B + kWinState, 0x66);
    };
    switch (st) {
        case 0: {  // 0x390704
            if (!B[0x6e7b]) {
                W32(B + kWinState, 1);
                return;
            }
            if (!(B[0x7dd4] & 4) && !(B[0x7de9] & 1)) h.ReserveBGM(0x25);
            for (int64_t k = 0; k < bt.party_slots; ++k) {
                uint8_t *a = act_of(k);
                if (!a || !a[0]) continue;
                const uint32_t b4 = U32(a + 0xb4);
                if ((b4 & 0xc0) || (a[0xb9] & 0xc)) continue;
                int32_t x;
                if (S32(a + 0x14) != 0) {
                    x = S32(a + 0x63c);
                } else if (b4 & 0x400) {  // 0x390b4c: the back row
                    W32(a + 0xbc, U32(a + 0xbc) | 0x8000u);
                    x = static_cast<int32_t>(static_cast<uint32_t>(S32(a + 4)) * 12u + 0x178u);
                } else {
                    W32(a + 0xbc, U32(a + 0xbc) & 0xffff7fffu);
                    x = S32(a + 0x63c);
                }
                const float fx = static_cast<float>(x), fy = static_cast<float>(S32(a + 0x640));
                ObjHome(bt, a, fx, fy);
                MovePos(bt, a, FToI(fx), FToI(fy), -1, 0);
            }
            W32(B + 0x7df4, U32(B + 0x7df4) | 4u);
            W32(B + 0x7df8, static_cast<uint32_t>(std::max(S32(B + 0x7df8), 10)));  // MATH_MAX
            W32(B + 0x7df4, U32(B + 0x7df4) | 2u);
            W32(B + kWinState, 1);
            return;
        }
        case 1:  // 0x390760: the victory pose, then the rewards
            if (B[0x6e7b]) {
                for (int64_t k = 0; k < bt.party_slots; ++k) {
                    uint8_t *a = act_of(k);
                    if (!a || !a[0] || (a[0xb4] & 0xc0) || (a[0xb9] & 0xc)) continue;
                    if (uint8_t *o = ObjOf(bt, a, 0x44)) W32(o + 0x40, 0);
                    ObjAnime(bt, a, 0xe);
                }
            }
            WinRewardStep(bt);
            return;
        case 2:  // 0x390a64
            if (S32(B + kDropExp) >= 1) {
                W32(B + kWinState, 3);  // rodata 0x6f658 = {3, 0}
                W32(B + 0x6e04, 0);
                return;
            }
            W32(B + kWinState, 100);
            if (S32(B + kDropAp) > 0) return;
            return WinDone(bt);
        case 3:
            member_step(S32(B + 0x6e04));
            if (S32(B + kWinState) == 101) jp_step();
            return;
        case 5:
        case 104: {  // 0x3905c4
            const int32_t i = static_cast<int32_t>(U32(B + 0x6e04) + 1u);
            W32(B + 0x6e04, static_cast<uint32_t>(i));
            member_step(i);
            if (S32(B + kWinState) == 101) jp_step();
            return;
        }
        case 4:
        case 100:  // 0x3908bc / 0x3908c4
            W32(B + kWinState, 100);
            if (S32(B + kDropAp) < 1) {
                W32(B + kWinState, 5);
                return;
            }
            W32(B + kWinState, 101);
            jp_step();
            return;
        case 101:
            jp_step();
            return;
        case 102: {  // 0x390690: the job's name and the job-level text
            uint8_t *a = act_of(S32(B + 0x6e04));
            const MemberImage &m = a ? MemberOf(h, a) : kZeroMember;
            const std::string name = h.JobName(m[0x34]);  // GetJobData(job) +0
            const std::string fmt = h.MenuText(0x150);    // [GameClass+0x4de00] +0xa80
            std::string buf;
            if (fmt.find("%s") != std::string::npos) {
                buf = FormatS(fmt, &name, 1);
            } else {
                buf = (name + fmt).substr(0, 0xff);  // __strcpy_chk + __strcat_chk
            }
            WinLine(bt, buf, ~0ull);
            W32(B + kWinState, g.ListCount() > 0 ? 0x67u : 0x68u);
            return;
        }
        case 103: {  // 0x390604: one line per menu-list reward (1 ability, 2 spell, 3 slot)
            int32_t idx = S32(B + 0x6e08);
            const auto list_kind = [&g](int32_t i) {
                return S16(g.list.data() + (0x1806c - ability::GameState::kListBase) + 2 * static_cast<size_t>(i));
            };
            for (; idx < g.ListCount(); ++idx) {
                const int16_t kind = (idx >= 0 && idx < ability::kMaxItems) ? list_kind(idx) : int16_t{0};
                if (kind < 1 || kind > 3) {
                    W32(B + 0x6e08, static_cast<uint32_t>(idx + 1));
                    continue;
                }
                const int32_t id = g.ListItem(idx);
                std::string buf;
                if (kind == 3) {  // 0x390ec0
                    if (id == 1) buf = h.SystemMessage(0x151).substr(0, 0xff);
                } else {
                    std::string args[3];
                    if (kind == 2) {  // 0x390ef4: the spell's school, its name, "learned"
                        const uint8_t *mg = MagicRec(bt, id);
                        args[0] = h.SystemMessage(mg[0x10] + 0x13e);
                        args[1] = h.MagicName(id);
                        args[2] = h.SystemMessage(0x106);
                    } else {  // 0x390f48: "ability", its name, "learned"
                        args[0] = h.SystemMessage(0x13d);
                        args[1] = h.PassiveName(id);
                        args[2] = h.SystemMessage(0x107);
                    }
                    const bool tight = bt.language == 5 || bt.language == 0;
                    buf = FormatS(tight ? "%s %s%s" : "%s %s %s", args, 3);
                }
                WinLine(bt, buf, 0x00000000ffffffffull);  // 0x3910f4
                const int32_t n = static_cast<int32_t>(U32(B + 0x6e08) + 1u);
                W32(B + 0x6e08, static_cast<uint32_t>(n));
                if (n < g.ListCount()) return;
                break;
            }
            W32(B + kWinState, 0x68);  // 0x39115c
            return;
        }
        default:
            return;
    }
}

// PARITY: VERIFIED BattleClass::SetChrStatusDisp @ 0x39bd1c..0x39be38 (SetStatusPal a hook); emu_btlact
void SetChrStatusDisp(Battle &bt, uint8_t *a) {
    if (!a[0]) return;
    if (!a[0x62a]) bt.h->SetStatusPal(a);
    if (S32(a + 0x14) != 0 && !a[0x628]) return;
    const uint32_t b4 = U32(a + 0xb4), b8 = U32(a + 0xb8);
    int32_t icon = -1;
    if (!(b4 & 0x80) && !(b8 & 1)) {
        if (b4 & (1u << 12)) icon = 4;
        else if (b4 & (1u << 11)) icon = 2;
        else if (b4 & (1u << 9)) icon = 10;
        else if (b4 & (1u << 3)) icon = 1;
        else if (b4 & (1u << 14)) icon = 6;
        else if (b4 & (1u << 2)) icon = 0;
        else if (b4 & (1u << 1)) icon = 9;
        else if (b4 & 1u) icon = 8;
        else if (b8 & (1u << 29)) icon = 7;
        else if (b4 & (1u << 8)) icon = 5;
        else if (b4 & (1u << 10)) icon = 3;
    }
    if (icon >= 0 && !a[0x62b]) {
        W32(a + 0x838, static_cast<uint32_t>(icon));
        a[0x834] = 1;
    } else {
        a[0x834] = 0;
    }
    a[0x505] = 1;
}

// PARITY: VERIFIED BattleClass::SetChrWaitAnim @ 0x389f40..0x38a274 (the effect manager's unlink / EffectPlay hooks; SetAnimeID on the mapped object); emu_btlact
void SetChrWaitAnim(Battle &bt, uint8_t *a) {
    Hooks &h = *bt.h;
    const uint32_t b4 = U32(a + 0xb4), b8 = U32(a + 0xb8);
    int32_t pose = (b8 & 0x20000u) == 0 ? S32(a + 0x638) : ((b4 & 0x30u) == 0 ? 10 : 0);
    if (a[0x629]) return;
    uint8_t *o = ObjOf(bt, a, 0x178);
    uint32_t o40 = o ? U32(o + 0x40) : 0;
    uint8_t flip;
    if ((a[0xbd] & 0x80) || (S32(a + 0x14) == 1 && (b4 & 0x400u))) {
        o40 |= 1u;
        flip = 1;
    } else {
        o40 &= 0xfffffffeu;
        flip = 0;
    }
    a[0x83c] = flip;
    const bool hurt = ((b4 & 0x1ec0u) | (b8 & 2u)) != 0;
    if (o) {
        W32(o + 0x40, o40);
        o[0x170] = flip;
    }
    bool disp;  // w23: show the wait effect afterwards
    bool walk = false;
    if (a[0x504]) {
        disp = true;
    } else {
        a[0x62b] = 0;
        if (b4 & 0x80u) {
            disp = false;
            pose = 9;
        } else if ((b4 & 0x594fu) | (b8 & 0x20000001u)) {
            disp = true;
            pose = 3;
        } else if ((b8 & 0x13900000u) || (a[0xc1] & 1)) {
            disp = false;
            pose = 1;
        } else {
            disp = true;
        }
        if ((static_cast<uint32_t>(S32(a + 0x14)) | (b8 & 0x20002u)) == 0 && !hurt && !flip && (bt.b[0x7dec] & 1)) {
            walk = true;  // 0x38a138: the ready pose
        }
    }
    uint8_t busy;  // w24: the object's +0x8f
    if (walk) {
        busy = 0;
        disp = false;
        pose = 0xd;
        a[0x62b] = 1;
        if (o) W32(o + 0x40, o40 | 1u);
    } else if (!(b8 & 2u)) {
        busy = 0;
    } else {
        busy = 1;
        const uint64_t e = U64(a + 0x188);
        disp = false;  // w23 holds the effect pointer: 0 when there is none
        if (e) {
            h.EfcRelease(e);
            W64(a + 0x188, 0);
        }
    }
    ObjAnime(bt, a, pose);
    if (o) o[0x8f] = busy;
    if (a[0xc3] & 1) {  // 0x38a1dc
        SetChrStatusNoDisp(bt, a);
        return;  // (SetChrStatusNoDisp left +0x188 null: the second unlink never runs)
    }
    if (a[0x504]) return;
    SetChrStatusDisp(bt, a);
    if (!disp || U64(a + 0x188) || S32(a + 0x190) < 1) return;
    const uint64_t e = h.PlayWaitEfc(a, S32(a + 0x190), S32(a + 0x194), S32(a + 0x198), S32(a + 0x17c));
    W64(a + 0x188, e);  // (+0x2c = +0x83c, +0x18 = 0, +0x1c = 1 on the effect: presentation)
}

// ---------------------------------------------------------------------------
// Milestone 51: the spell / item action (ChrActionMagic, ChrActionMagicUse) and
// its targeting (SetMagicTarget, SetMagicHit, IsMagicHit, CheckRefrec,
// SetTargetMagicDamage), IsMagicUse, CalcMagicUseLostValue, GameClass::AddItem.

namespace {
// The +0x7e9c count and +0x7ea0 list (0x6c bytes) the action code clears with
// q-register stores before rebuilding.
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
void ZeroHitList(Battle &bt) { IZero(bt, 0x7e9c, 0x6c); }
// memmove(+0x7ea0, +0x7f10, n * 8); +0x7e9c = n (0x3a6544.. / 0x3a6e28..).
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
void CopyTargets(Battle &bt) {
    const int32_t n = IS32(bt, 0x7f08);
    if (n < 1) return;
    std::vector<uint64_t> t(static_cast<size_t>(n));
    for (int64_t k = 0; k < n; ++k) t[static_cast<size_t>(k)] = IU64(bt, 0x7f10 + 8 * k);
    for (int64_t k = 0; k < n; ++k) IW64(bt, 0x7ea0 + 8 * k, t[static_cast<size_t>(k)]);
    IW32(bt, 0x7e9c, static_cast<uint32_t>(n));
}
// +0x7ea0[k] = +0x7f10[k], or its reflected +0x7f80[k] when that target has
// +0xbc bit 2; +0x7e9c = n (0x3a6438.. / 0x3a1268..).
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
int32_t BuildHitList(Battle &bt) {
    const int32_t n = IS32(bt, 0x7f08);
    if (n < 1) return n;
    for (int64_t k = 0; k < n; ++k) {
        const uint64_t p = IU64(bt, 0x7f10 + 8 * k);
        IW64(bt, 0x7ea0 + 8 * k, (EntryAct(bt, p)[0xbc] & 4) ? IU64(bt, 0x7f80 + 8 * k) : p);
    }
    IW32(bt, 0x7e9c, static_cast<uint32_t>(n));
    return n;
}
// The targets' last attacker (+0x4f0 the BTLACT *, +0x4f8 the command, +0x4fc the
// magic) unless BattleClass+0x7df0 bit 9 (0x3a12d4.. / 0x3a6d48..).
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
void MarkAttacker(Battle &bt, uint8_t *src, int32_t n) {
    const uint32_t f = U32(bt.b.data() + 0x7df0);
    const uint32_t cmd = U32(src + 0x418), mg = U32(src + 0x46c);
    for (int64_t k = 0; k < n; ++k) {
        if (f & 0x200u) continue;
        uint8_t *t = PtrAct(bt, IU64(bt, 0x7ea0 + 8 * k));
        if (!t) continue;  // (not an image actor: the original stores through it)
        W64(t + 0x4f0, SelfPtr(bt, src));
        W32(t + 0x4f8, cmd);
        W32(t + 0x4fc, mg);
    }
}
// Every present actor not acting (+0x504) takes its wait pose (0x3a6334.. / 0x3a6bc4..),
// then the action ends.
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
void EndMagicAction(Battle &bt, uint8_t *src) {
    uint8_t *B = bt.b.data();
    for (int k = 0; k < kActors; ++k) {
        uint8_t *a = bt.Act(k);
        if (a[0] && !a[0x504]) SetChrWaitAnim(bt, a);
    }
    ResetAction(bt, src);
    if (B[0x7df2] & 2) B[0x7c6c] = 0;
}
// +0x7db0 / +0x7db1 = 1 (and +0x7db4 / +0x7db5 without +0x6e7c), +0x7df4 bit 3.
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
void StartDamageDisp(Battle &bt) {
    uint8_t *B = bt.b.data();
    B[0x7db0] = 1;
    B[0x7db1] = 1;
    if (!B[0x6e7c]) {
        B[0x7db4] = 1;
        B[0x7db5] = 1;
    }
    W32(B + 0x7df4, U32(B + 0x7df4) | 8u);
}
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
void WaitAtLeast(Battle &bt, int32_t frames) {
    uint8_t *B = bt.b.data();
    W32(B + 0x7df8, static_cast<uint32_t>(Max(S32(B + 0x7df8), frames)));
    W32(B + 0x7df4, U32(B + 0x7df4) | 2u);
}
// The name line: +0x7c6c = 1, the name into +0x7c6d (__strcpy_chk, 0x100), +0x7d74
// the icon, +0x7d70 = -1.
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
void NameLine(Battle &bt, const std::string &name, int32_t icon) {
    uint8_t *B = bt.b.data();
    B[0x7c6c] = 1;
    const size_t n = std::min<size_t>(name.size(), 0xff);
    std::memcpy(B + 0x7c6d, name.data(), n);
    B[0x7c6d + n] = 0;
    W32(B + 0x7d74, static_cast<uint32_t>(icon));
    W32(B + 0x7d70, 0xffffffffu);
}
}  // namespace

// PARITY: VERIFIED BattleClass::IsMagicUse @ 0x38bf10..0x38bf7c; emu_btlact
int32_t IsMagicUse(Battle &bt, const uint8_t *act, int32_t magic) {
    const uint8_t *mg = MagicRec(bt, magic);
    const uint32_t b4 = U32(act + 0xb4);
    if (mg[0x10] >= 0x11 && !(b4 & 0x20u)) return 1;
    if ((b4 & 8u) && (mg[0x20] & 0x20)) return 0;
    if (!(b4 & 0x20u)) return 1;
    return (mg[0x20] & 0x40) ? 1 : 0;
}

// PARITY: VERIFIED BattleClass::CalcMagicUseLostValue @ 0x39d394..0x39d3ec; emu_btlact
int32_t CalcMagicUseLostValue(Battle &bt, uint8_t *act, const uint8_t *mg) {
    const int32_t v = GetMagicUseLostValue(bt, act, mg);
    const uint8_t k = mg[0x18];
    if (static_cast<uint32_t>(k) - 1u >= 2u) return k == 0 ? 1 : 0;
    const int32_t mp = S32(act + 0x38);
    if (mp < v) return 0;  // subs / b.lt
    W32(act + 0x38, static_cast<uint32_t>(mp) - static_cast<uint32_t>(v));
    return 1;
}

// PARITY: VERIFIED GameClass::AddItem @ 0x3e3188..0x3e3264 (the bag counts [GameClass+0x25338], slots [+0x25340]); emu_btlact
int32_t AddItem(ability::GameState &g, int32_t id, int32_t n) {
    if (ItemRec(g, id)[0x10] == 0x19) return n;
    // (the original indexes the count array with any id; the port keeps 0..0x27f)
    if (id < 0 || id >= ability::kMaxItems) return n;
    const int32_t old = g.item_count[static_cast<size_t>(id)];
    const int32_t nv = AddS(old, n);
    const int32_t c = Max(std::min(nv, 99), 0);  // MATH_MIN(.., 99), MATH_MAX(.., 0)
    g.item_count[static_cast<size_t>(id)] = c;
    if (c == 0) {
        for (int i = 0; i < ability::kMaxItems; ++i)
            if (g.item_order[static_cast<size_t>(i)] == id) {
                g.item_order[static_cast<size_t>(i)] = 0;
                break;
            }
    } else if (old == 0) {
        for (int i = 0; i < ability::kMaxItems; ++i)
            if (g.item_order[static_cast<size_t>(i)] == 0) {
                g.item_order[static_cast<size_t>(i)] = id;
                break;
            }
    }
    return SubS(nv, g.item_count[static_cast<size_t>(id)]);
}

// PARITY: VERIFIED BattleClass::IsMagicHit @ 0x3a01f0..0x3a03c0 (GetCharacterParam real); emu_btlact
int32_t IsMagicHit(Battle &bt, const uint8_t *src, const uint8_t *dst, bool flag) {
    const uint32_t c0 = U32(src + 0xc0);
    if ((c0 & 0x2000u) && S32(dst + 0xa4)) return 0;
    if ((c0 & 0x4000u) && (dst[0xb5] & 0x20)) return 0;
    const uint8_t *mg = MagicRec(bt, S32(src + 0x46c));
    const uint32_t b8 = U32(dst + 0xb8);
    if ((b8 & 0xc10u) && !(U16(mg + 0x42) & 0x80u)) return 0;
    const uint32_t b4 = U32(dst + 0xb4);
    if ((b4 & 0x80u) && !(mg[0x3e] == 2 && (U16(mg + 0x40) & 0x80u))) return 0;  // 0x3a02bc
    if ((b4 & 0x40u) && !(mg[0x3e] == 2 && (U16(mg + 0x40) & 0x40u))) return 0;  // 0x3a02d4
    if (S32(dst + 0xa4) && !(mg[0x20] & 8)) return 0;
    const uint16_t f42 = U16(mg + 0x42);
    if ((f42 & 8u) && (b4 & 0x2000u)) return 0;
    if (U16(mg + 0x34) == 5) return 1;
    if (f42 & 4u) return 1;
    if (src[0xb9] & 0x20) return 1;
    const int32_t side = S32(src + 0x14);
    if (side == S32(dst + 0x14)) return 1;
    if (!flag && (b8 & 0x20u) && (f42 & 1u)) return 1;  // 0x3a0300
    const int32_t lv = S32(src + 0x28);
    int32_t acc = Max(0, AddS(MulDiv100(BattleS32(bt, 0x11c + 4 * static_cast<int64_t>(MulS(side, 6))), lv), lv));
    const int16_t f28 = S16(mg + 0x28);
    if (f28 == 1 || f28 == 2)
        acc = ::ffd::game::GetCharacterParam({const_cast<uint8_t *>(src), bt.b.data(), MemberBytes(bt, src)}, 4,
                                             f28 == 1 ? 3 : 4);
    const int32_t ev = S32(dst + 0x64) >> ((b4 >> 2) & 1u);
    const int32_t d = SubS(mg[0x1a], ev);
    const int32_t p = MulS(d, acc);
    const int32_t hit = AddS(MulS(d, 100), (p < 0 ? AddS(p, 1) : p) >> 1);
    return hit >= bt.h->Rand(9999) ? 1 : 0;
}

// PARITY: VERIFIED BattleClass::CheckRefrec @ 0x3a00b4..0x3a01ec (SetRandomTarget real); emu_btlact
int32_t CheckRefrec(Battle &bt, const uint8_t *src, uint8_t *dst) {
    const uint8_t *mg = MagicRec(bt, S32(src + 0x46c));
    if (src[0xb9] & 0x10) return 0;
    if (!(U16(mg + 0x42) & 1u)) return 0;
    if (!(dst[0xb8] & 0x20)) return 0;
    if (dst[0xb4] & 0xc0) return 0;
    uint8_t *B = bt.b.data();
    uint32_t flags = U32(B + 0x7e98);
    if (mg[0x3e] == 2) {
        const uint32_t t = static_cast<uint32_t>(U16(mg + 0x40)) >> 5;
        flags = flags | (t & 2u) | (t & 4u);
    }
    const int32_t side = S32(dst + 0x14);
    if (side == 0)
        SetRandomTarget(bt, 1, static_cast<int32_t>(flags));
    else if (side == 1)
        SetRandomTarget(bt, 0, static_cast<int32_t>(flags));
    int32_t ret = 0;
    if (S32(B + 0x7e9c) >= 1) {
        const int32_t n = S32(B + 0x7f08);
        const int32_t id = S32(dst + 4);
        for (int64_t k = 0; k < n; ++k) {
            const uint64_t p = IU64(bt, 0x7f10 + 8 * k);
            if (S32(EntryAct(bt, p) + 4) != id) continue;
            const uint32_t bc = U32(EntryAct(bt, p) + 0xbc);
            IW64(bt, 0x7f80 + 8 * k, U64(B + 0x7ea0));
            if (uint8_t *t = PtrAct(bt, p)) W32(t + 0xbc, bc | 4u);
            ret = 1;
            break;
        }
    }
    ZeroHitList(bt);
    return ret;
}

// PARITY: VERIFIED BattleClass::SetMagicHit @ 0x3a1080..0x3a1154 (IsMagicHit / CheckRefrec real); emu_btlact
void SetMagicHit(Battle &bt, uint8_t *src) {
    for (int64_t k = 0; k < IS32(bt, 0x7f08); ++k) {
        const uint64_t p = IU64(bt, 0x7f10 + 8 * k);
        uint8_t *t = PtrAct(bt, p);
        const uint8_t *tr = EntryAct(bt, p);
        if (!IsMagicHit(bt, src, tr, false)) {
            if (t) W32(t + 0xbc, U32(t + 0xbc) | 2u);
            continue;
        }
        if (!t || !CheckRefrec(bt, src, t)) {
            if (t) W32(t + 0xbc, U32(t + 0xbc) | 1u);
            continue;
        }
        const uint64_t rp = IU64(bt, 0x7f80 + 8 * k);
        uint8_t *r = PtrAct(bt, rp);
        const bool hit = IsMagicHit(bt, src, EntryAct(bt, rp), true);
        if (!r) continue;
        const uint32_t bc = U32(r + 0xbc);
        W32(r + 0xbc, hit ? (bc | 1u) : ((bc & 0xfffffff9u) | 2u));
    }
}

// PARITY: VERIFIED BattleClass::SetTargetMagicDamage @ 0x3a11b0..0x3a1310 (SetMagicDamage real); emu_btlact
void SetTargetMagicDamage(Battle &bt, uint8_t *src) {
    int32_t n = IS32(bt, 0x7f08);
    if (n < 1) {
        ZeroHitList(bt);
        return;
    }
    for (int64_t k = 0; k < n; ++k) {
        uint64_t p = IU64(bt, 0x7f10 + 8 * k);
        if (EntryAct(bt, p)[0xbc] & 4) p = IU64(bt, 0x7f80 + 8 * k);
        if (!(EntryAct(bt, p)[0xbc] & 1)) continue;
        if (uint8_t *t = PtrAct(bt, p)) SetMagicDamage(bt, src, t);
        n = IS32(bt, 0x7f08);
    }
    ZeroHitList(bt);
    if (n < 1) return;
    BuildHitList(bt);
    MarkAttacker(bt, src, n);
}

// ---------------------------------------------------------------------------
// Milestone 63: the battle script's attack callees (BattleScriptExec op 110 subs 0..3).

// PARITY: VERIFIED BattleClass::CalcNormalMagicAttackDmg @ 0x39f9d0..0x39fc94 (CalcMagicDmgPer @ 0x39fc94..0x39fd40 inlined; GetCharacterParam / CalcElementPoint / CalcRevisionDmg real); emu_btlact
// (CalcRevisionDmg gets a stale x0 for `this`; it never reads it.)
int32_t CalcNormalMagicAttackDmg(Battle &bt, const uint8_t *src, const uint8_t *dst, bool flag, int32_t power) {
    if (src[0x631]) return SubS(S32(dst + 0x30), 1);
    if (src[0x154]) return S32(src + 0x158);
    const auto img = [&bt](const uint8_t *a) {
        return ::ffd::game::BtlImage{const_cast<uint8_t *>(a), bt.b.data(), MemberBytes(bt, a)};
    };
    const int32_t mag = ::ffd::game::GetCharacterParam(img(src), 4, flag ? 3 : 4);
    int32_t w25;
    if (S32(src + 0x14) != 0) {  // 0x39fa40: a monster
        w25 = Shl(Max(mag, 1), 4);
    } else {  // 0x39fa54: (MAX(0, lv * rev / 100 + lv) + 2 * mag) * 64 / 9 + 64
        const int32_t lv = S32(src + 0x28);
        const int32_t w0 = Max(0, AddS(MulDiv100(S32(bt.b.data() + 0x11c), lv), lv));
        w25 = AddS(Shl(AddS(w0, Shl(mag, 1)), 6) / 9, 0x40);
    }
    const int32_t killer = S32(src + 0xb0);
    const int32_t w22 = ::ffd::game::CalcElementPoint(img(dst), S32(src + 0xac), true);
    const int32_t w24 = Abs(w22);
    int32_t w23 = Shl(power, 6);
    const int32_t w26 = static_cast<int32_t>(((S32(dst + 0x84) & killer) == 0 ? 0x10u : 0x18u) >>
                                             ((S32(dst + 0x88) & killer) != 0 ? 1 : 0));
    if (!(src[0xc3] & 2)) w23 = AddS(bt.h->Rand(Max(0x80, w23 / 20)), w23);  // 0x39faf4: the spread
    int32_t v = DivPow2(MulS(w23, w24), 4);
    v = DivPow2(MulS(v, w26), 4);
    w23 = MulS(v, w25) >> 6;
    if (S32(src + 0x14) != S32(dst + 0x14) && !(src[0xb9] & 0x40)) {  // 0x39fb70: the target's cuts
        const int32_t mdef = Min(0xff, (U32(dst + 0xb4) & 0x20u) ? 0 : S32(dst + 0x60));
        w23 = MulS(SubS(0xff, mdef), w23) / 255;
        const int32_t p14c = S32(dst + 0x14c);
        if (w22 >= 0 || p14c >= 101) w23 = DivPow2(MulS(w23, p14c), 5);
        if (S32(dst + 0x14) == 0) {  // 0x39fbe4
            const int32_t a = ::ffd::game::GetCharacterParam(img(dst), 4, 3);
            const int32_t b = ::ffd::game::GetCharacterParam(img(dst), 4, 4);
            w23 = DivPow2(MulS(Max(0, SubS(0x200, AddS(a, b))), w23), 9);
        }
    }
    const int32_t rv = ::ffd::game::CalcRevisionDmg(img(src), w23, false);
    const int32_t r = MulDiv100(rv < 0x40 ? 0 : rv >> 6, S32(dst + 0x150));
    return w22 >= 0 ? NegS(r) : r;
}

// PARITY: VERIFIED BattleClass::SetNormalMagicAttack @ 0x39fd44..0x39ff5c (CalcNormalMagicAttackDmg real); emu_btlact
void SetNormalMagicAttack(Battle &bt, uint8_t *src, uint8_t *dst, bool flag, bool neg, int32_t power) {
    const auto mark = [](uint8_t *t, uint32_t bits) { W32(t + 0xbc, U32(t + 0xbc) | bits); };
    const uint32_t c0 = U32(src + 0xc0);
    if (((c0 & 0x2000u) && S32(dst + 0xa4) != 0) || ((c0 & 0x4000u) && (dst[0xb5] & 0x20)) || (dst[0xb9] & 0xc)) {
        mark(dst, 2);  // 0x39fd90: the miss flag
        return;
    }
    const uint32_t f = U32(dst + 0x1a4);  // 0x39fdb4
    W32(dst + 0x1a4, f | 2u);
    if (S32(src + 0x14) == 0)
        W32(dst + 0x1a4, f | 0x82u);
    else if (S32(src + 0x14) == 1)
        W32(dst + 0x1a4, f | 0x102u);
    int32_t w22 = CalcNormalMagicAttackDmg(bt, src, dst, flag, power);
    if ((neg || (src[0xc0] & 0x40)) && !(dst[0x84] & 0x80)) w22 = NegS(w22);
    const int32_t ac = S32(src + 0xac);
    uint8_t *hurt = dst, *recv = nullptr;
    if (ac & 0x100) {  // 0x39fe28: the drain form (the target's +0x84 bit 7 swaps the two)
        const bool plain = !(dst[0x84] & 0x80);
        recv = plain ? src : dst;
        hurt = plain ? dst : src;
        AddPendingHP(bt, recv, NegS(w22), w22 > 0);
    }
    AddPendingHP(bt, hurt, w22, w22 < 0);  // 0x39feb8
    if (!src[0x630]) {  // 0x39ff34
        mark(hurt, 0x20000000u);
        if (ac & 0x100) mark(recv, 0x20000000u);
    }
}

namespace {
// The inline opening of SetTargetNormalPhysicAttack / SetTargetNormalMagicAttack /
// SetActionMagicAttack (0x39f870..0x39f948 / 0x39ff74..0x3a0050 / 0x3a1aec..0x3a1bc4):
// the +0x7e9c / +0x7ea0 list cleared and rebuilt from +0x7f10 (+0x7f80 when reflected), then
// the targets' last attacker. Returns +0x7f08.
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
int32_t RebuildHitList(Battle &bt, uint8_t *src) {
    ZeroHitList(bt);
    const int32_t n = BuildHitList(bt);
    if (n >= 1) MarkAttacker(bt, src, n);
    return n;
}
}  // namespace

// PARITY: VERIFIED BattleClass::SetTargetNormalPhysicAttack @ 0x39f85c..0x39f998 (SetNormalPhysicAttack real); emu_btlact
void SetTargetNormalPhysicAttack(Battle &bt, uint8_t *src, bool flag) {
    if (RebuildHitList(bt, src) < 1) return;
    int64_t k = 0;
    do {  // 0x39f95c: (the count is reloaded after each target)
        if (uint8_t *t = PtrAct(bt, IU64(bt, 0x7ea0 + 8 * k))) SetNormalPhysicAttack(bt, src, t, flag);
        ++k;
    } while (k < IS32(bt, 0x7e9c));
}

// PARITY: VERIFIED BattleClass::SetTargetNormalMagicAttack @ 0x39ff5c..0x3a00b0 (SetNormalMagicAttack real); emu_btlact
void SetTargetNormalMagicAttack(Battle &bt, uint8_t *src, bool flag, bool neg, int32_t power) {
    if (RebuildHitList(bt, src) < 1) return;
    int64_t k = 0;
    do {  // 0x3a0068
        if (uint8_t *t = PtrAct(bt, IU64(bt, 0x7ea0 + 8 * k))) SetNormalMagicAttack(bt, src, t, flag, neg, power);
        ++k;
    } while (k < IS32(bt, 0x7e9c));
}

// PARITY: VERIFIED BattleClass::SetActionMagicAttack @ 0x3a1ad8..0x3a1c48 (IsMagicHit / SetMagicDamage real); emu_btlact
void SetActionMagicAttack(Battle &bt, uint8_t *src) {
    if (RebuildHitList(bt, src) < 1) return;
    for (int64_t k = 0; k < IS32(bt, 0x7f08); ++k) {  // 0x3a1bfc: the +0x7f10 targets themselves
        const uint64_t p = IU64(bt, 0x7f10 + 8 * k);
        const bool hit = (IsMagicHit(bt, src, EntryAct(bt, p), false) & 1) != 0;
        uint8_t *t = PtrAct(bt, p);
        if (!t) continue;
        if (hit) {
            W32(t + 0xbc, U32(t + 0xbc) | 1u);
            SetMagicDamage(bt, src, t);
        } else {
            W32(t + 0xbc, U32(t + 0xbc) | 2u);
        }
    }
}

// PARITY: VERIFIED BattleClass::SetMagicTarget @ 0x3a4078..0x3a4300 (SetTarget / SetAtkTargetBuf real; the EffectPlay a hook); emu_btlact
void SetMagicTarget(Battle &bt, uint8_t *src, const uint8_t *mg) {
    uint8_t *B = bt.b.data();
    const int64_t i = S32(src + 0x41c);
    const int32_t kind = IS32(bt, Off(bt, src) + 0x434 + 4 * i);
    if (S32(src + 0x468) == 1 && (U16(mg + 0x42) & 0x200u)) {  // 0x3a40e4: the reflect-all form
        for (int k = 0; k < kActors; ++k) {
            uint8_t *a = bt.Act(k);
            const uint32_t b8 = U32(a + 0xb8);
            if (!(b8 & 0x10000000u) || !a[0]) continue;
            if ((b8 & 0x20400u) | (U32(a + 0xb4) & 0xc0u)) continue;
            IZero(bt, 0x7e9c, 0x7f0c - 0x7e9c);  // the q / x stores at 0x3a4154..0x3a41a4
            IZero(bt, 0x7f10, 0x6c);
            IZero(bt, 0x7f80, 0x7fe8 - 0x7f80);
            SetTarget(bt, bt.ActPtr(k), 0);
            const int32_t n = S32(B + 0x7e9c);
            W32(B + 0x7e98, 0);
            for (int64_t j = 0; j < n; ++j) IW64(bt, 0x7f10 + 8 * j, IU64(bt, 0x7ea0 + 8 * j));
            W32(B + 0x7f08, static_cast<uint32_t>(n));
            ZeroHitList(bt);
            bt.h->PlayTargetEfc(a);  // (+0x2c = +0x83c on the effect: presentation)
            W32(a + 0xbc, U32(a + 0xbc) | 0x809u);  // rodata 0x6f620 = {0x809, 0x100000}
            W32(a + 0xc0, U32(a + 0xc0) | 0x100000u);
            return;
        }
    }
    const int32_t side = S32(src + 0x14);
    uint32_t w11 = 0;
    int32_t w10 = side;
    if (mg[0x3e] == 2) {
        if (side == 0 && kind > 3) {
            w10 = 0;
            w11 = 0;
        } else {
            w11 = (static_cast<uint32_t>(U16(mg + 0x40)) >> 5) & 6u;
        }
    }
    const uint32_t flags = (w10 == 0 && kind <= 3) ? (w11 | 1u) : (w11 | ((w10 == 1 && kind > 3) ? 1u : 0u));
    SetAtkTargetBuf(bt, kind, src, IU64(bt, Off(bt, src) + 0x448 + 8 * i), static_cast<int32_t>(flags));
}

// PARITY: VERIFIED BattleClass::ChrActionMagic @ 0x3a62dc..0x3a6a30 (StartFlushPalette / SetStatusPal / PlayMagicStartEffect / StartBattleScript hooks; AddItem real); emu_btlact
void ChrActionMagic(Battle &bt, uint8_t *a) {
    uint8_t *B = bt.b.data();
    Hooks &h = *bt.h;
    const int64_t so = Off(bt, a) + 32 * static_cast<int64_t>(S32(a + 0x608)) + 0x510;  // x22: the step
    const auto set_step = [&](int32_t v) { IW32(bt, so, static_cast<uint32_t>(v)); };
    const int32_t cur = IS32(bt, so);
    switch (cur) {
        case 0x65:  // 0x3a6334
            EndMagicAction(bt, a);
            return;
        case 0x64:  // 0x3a6438
            ZeroHitList(bt);
            BuildHitList(bt);
            StartDamageDisp(bt);
            set_step(0x65);
            return;
        case 0x1f4:
            set_step(0x64);
            return;
        case 0x190: {  // 0x3a658c: not enough MP
            ObjAnime(bt, a, 8);
            StartTopMessage(bt, h.SystemMessage(0x10d), 40);
            W32(B + 0x7df4, U32(B + 0x7df4) | 0x100u);
            set_step(0x64);
            return;
        }
        case 2: {  // 0x3a6380
            const uint8_t *mg = MagicRec(bt, S32(a + 0x46c));
            if (!mg[0x10] && a[0x628]) ObjAnime(bt, a, 0);
            if (S32(a + 0x468) == 2) ObjAnime(bt, a, 0);
            SetChrWaitAnim(bt, a);
            const int16_t script = S16(mg + 0x36);
            if (script >= 1)  // (the _sprintf debug line first)
                h.StartCommandScript(a, script);
            else
                SetPlayAction(bt, a, 0xb);
            set_step(0x64);
            return;
        }
        case 0: {  // 0x3a64b8
            const int32_t id = S32(a + 0x46c);
            if (id <= 0) {
                set_step(0x64);
                return;
            }
            const uint8_t *mg = MagicRec(bt, id);
            if (S32(a + 0x468) == 1 && U16(mg + 0x34) == 5) {
                SetMagicTarget(bt, a, mg);
                if (S32(B + 0x7f08) >= 1) {
                    SetMagicHit(bt, a);
                    ZeroHitList(bt);
                    CopyTargets(bt);
                    SetTargetMagicDamage(bt, a);
                }
                set_step(0x64);
                return;
            }
            set_step(AddS(IS32(bt, so), 1));
            if (!a[0x628]) {  // 0x3a68c0
                h.StartFlushPalette(a);
                WaitAtLeast(bt, 6);
                return;
            }
            break;
        }
        case 1:  // 0x3a6578
            if (!a[0x628]) h.SetStatusPal(a);
            break;
        default:
            return;
    }
    // 0x3a66a0
    ObjAnime(bt, a, 0);
    const int32_t kind = S32(a + 0x468);
    const int32_t id = S32(a + 0x46c);
    if (static_cast<uint32_t>(kind) - 2u <= 2u) {  // the items
        W32(a + 0x470, static_cast<uint32_t>(id));
        if (static_cast<uint32_t>(id) >= static_cast<uint32_t>(ability::kMaxItems)) {  // GetItemData: null
            set_step(0x64);
            return;
        }
        const uint8_t *it = ItemRec(*bt.g, id);
        const int32_t k2 = S32(a + 0x468);
        if (k2 == 4 || k2 == 3) {
            const int32_t m = U16(it + (k2 == 4 ? 0x24 : 0x22));
            W32(a + 0x46c, static_cast<uint32_t>(m));
            NameLine(bt, h.MagicName(m), -1);
        } else if (k2 == 2) {
            W32(a + 0x46c, U16(it + 0x1c));
            if (U16(it + 0x26) & 0x40u) W32(B + 0x7df0, U32(B + 0x7df0) | 2u);
            const uint8_t ik = it[0x10];
            NameLine(bt, h.ItemName(id), ik < 0x18 ? ik * 2 + 0x3a : 0);
        }
        // 0x3a6934
        const uint8_t *c = CmdRec(bt, S32(a + 0x418));
        if (S32(B + 0x6dfc) != 2 || (B[0x7ded] & 4)) {
            set_step(0x64);
            return;
        }
        if (U32(a + 0xb4) & static_cast<uint32_t>(static_cast<int32_t>(S16(c + 0x18)))) {
            W32(a + 0x638, 0);
            set_step(0x64);
            return;
        }
        if ((U32(B + 0x81c0) & 0x80000000u) && S32(a + 0x14) == 0) {  // 0x3a698c: the item is used up
            const int32_t item = S32(a + 0x470);
            const int32_t have = (item >= 0 && item < ability::kMaxItems) ? bt.g->item_count[static_cast<size_t>(item)] : 0;
            if (have <= 0) {
                const uint8_t *m = MemberBytes(bt, a);
                if (item != S16(m + 0x4e) && item != S16(m + 0x50)) {
                    set_step(0x1f4);
                    return;
                }
            }
            if (U16(it + 0x20) & 0x10u) AddItem(*bt.g, item, -1);
        }
        if (a[0x62c]) {
            ObjAnime(bt, a, 8);
            WaitAtLeast(bt, 10);
        }
        set_step(AddS(IS32(bt, so), 1));
        return;
    }
    if (id < 1) {
        set_step(AddS(IS32(bt, so), 1));
        return;
    }
    const uint8_t *mg = MagicRec(bt, id);
    {
        const std::string name = h.MagicName(id);
        if (!name.empty()) {
            const uint8_t sk = mg[0x10];
            NameLine(bt, name, static_cast<uint32_t>(sk) - 1u < 3u ? sk * 2 + 0x68 : 0);
        }
    }
    if (U32(B + 0x81c0) & 0x80000000u) {  // 0x3a67d0
        const uint8_t *m2 = MagicRec(bt, S32(a + 0x46c));
        const uint32_t b4 = U32(a + 0xb4);
        if (!(m2[0x10] >= 0x11 && !(b4 & 0x20u))) {
            if ((b4 & 8u) && (m2[0x20] & 0x20)) {
                set_step(0x64);
                return;
            }
            if ((b4 & 0x20u) && !(m2[0x20] & 0x40)) {
                set_step(0x64);
                return;
            }
        }
        if (S32(a + 0x14) == 0 && !(a[0xc3] & 8) && !CalcMagicUseLostValue(bt, a, mg)) {
            set_step(0x190);
            return;
        }
    } else if (S32(a + 0x14) == 1 && !IsMagicUse(bt, a, S32(a + 0x46c))) {
        set_step(0x64);
        return;
    }
    // 0x3a682c
    if (a[0x62c] && a[0x628]) {
        const uint32_t k = static_cast<uint32_t>(mg[0x10]) - 1u;
        if (k <= 0xfu) {
            h.PlayMagicStartEffect(a, static_cast<int32_t>(k));
            W32(B + 0x7df4, U32(B + 0x7df4) | 8u);
        }
    }
    W32(a + 0x13c, static_cast<uint32_t>(MulDiv100(S32(a + 0x13c), S16(mg + 0x1e))));
    const uint16_t t4c = U16(mg + 0x4c);
    if (static_cast<int16_t>(t4c) >= 1) {
        W32(a + 0x190, 1);
        W32(a + 0x194, static_cast<uint32_t>(t4c) - 1u);
        W32(a + 0x198, mg[0x51]);
    }
    set_step(AddS(IS32(bt, so), 1));
}

// PARITY: VERIFIED BattleClass::ChrActionMagicUse @ 0x3a6a34..0x3a7014 (jump table 0x31852c; CalcActivateParam a hook); emu_btlact
void ChrActionMagicUse(Battle &bt, uint8_t *a) {
    uint8_t *B = bt.b.data();
    Hooks &h = *bt.h;
    const int32_t id = S32(a + 0x46c);
    if (id <= 0) {
        ResetAction(bt, a);
        return;
    }
    const uint8_t *mg = MagicRec(bt, id);
    const int64_t so = Off(bt, a) + 32 * static_cast<int64_t>(S32(a + 0x608)) + 0x510;  // x21: the step
    const auto set_step = [&](int32_t v) { IW32(bt, so, static_cast<uint32_t>(v)); };
    const int32_t cur = IS32(bt, so);
    switch (cur) {
        case 0: {  // 0x3a6bfc
            const uint32_t k = static_cast<uint32_t>(S16(mg + 0x34)) - 10u;
            switch (k) {
                case 0:  // 0x3a6c24
                    W32(B + 0x7df0, U32(B + 0x7df0) | 0x20000u);
                    SetPlayAction(bt, a, 0x20);
                    set_step(AddS(IS32(bt, so), 1));
                    return;
                case 1:  // 0x3a6ee4
                    SetPlayAction(bt, a, 0x21);
                    set_step(0xc8);
                    return;
                case 2:  // 0x3a6ef8: the fallen enemies come back
                    WaitAtLeast(bt, 10);
                    for (int e = 5; e < kActors; ++e) {  // this + 0x2ae8: actors 5..12
                        uint8_t *t = bt.Act(e);
                        if (!t[0] || !(t[0xb4] & 0x80) || !(t[0xbf] & 4)) continue;
                        W32(t + 0x30, U32(t + 0x2c));
                        ReturnBtlCharacter(bt, t);
                    }
                    set_step(0xc8);
                    return;
                case 3: {  // 0x3a6f74
                    SetMagicTarget(bt, a, mg);
                    ZeroHitList(bt);
                    const int32_t n = IS32(bt, 0x7f08);
                    CopyTargets(bt);
                    for (int64_t j = 0; j < n; ++j) {
                        uint8_t *t = PtrAct(bt, IU64(bt, 0x7ea0 + 8 * j));
                        if (!t) continue;
                        W32(t + 0xbc, U32(t + 0xbc) | 1u);
                        W32(t + 0x1a4, U32(t + 0x1a4) | 0x10u);
                    }
                    set_step(0xc8);
                    return;
                }
                default:  // 0x3a6dd0
                    set_step(1);
                    break;
            }
            [[fallthrough]];
        }
        case 1:  // 0x3a6dd8
            SetMagicTarget(bt, a, mg);
            if (S32(B + 0x7f08) <= 0) {  // 0x3a6ebc
                WaitAtLeast(bt, 8);
                set_step(0x64);
                return;
            }
            SetMagicHit(bt, a);
            ZeroHitList(bt);
            CopyTargets(bt);
            SetTargetMagicDamage(bt, a);
            h.CalcActivateParam(false);
            ZeroHitList(bt);
            CopyTargets(bt);
            SetPlayAction(bt, a, 0xc);
            set_step(AddS(IS32(bt, so), 1));
            return;
        case 2: {  // 0x3a6aac: the reflected targets, once each
            ZeroHitList(bt);
            const int32_t n = IS32(bt, 0x7f08);
            if (n < 1) {
                set_step(0x64);
                return;
            }
            int32_t cnt = 0;
            for (int64_t k = 0; k < n; ++k) {
                const uint64_t p = IU64(bt, 0x7f10 + 8 * k);
                const uint8_t *t = EntryAct(bt, p);
                if (!(t[0xbc] & 4)) continue;
                bool dup = false;
                for (int64_t j = 0; j < cnt; ++j) {
                    if (!IU64(bt, 0x7f10 + 8 * j)) continue;
                    if (S32(t + 4) == S32(EntryAct(bt, IU64(bt, 0x7ea0 + 8 * j)) + 4)) {
                        dup = true;
                        break;
                    }
                }
                if (dup) continue;
                const uint64_t r = IU64(bt, 0x7f80 + 8 * k);
                ++cnt;
                IW32(bt, 0x7e9c, static_cast<uint32_t>(cnt));
                IW64(bt, 0x7ea0 + 8 * static_cast<int64_t>(cnt - 1), r);
            }
            if (cnt >= 1) SetPlayAction(bt, a, 0xc);
            set_step(0x64);
            return;
        }
        case 0x64: {  // 0x3a6c40
            ZeroHitList(bt);
            const int32_t n = BuildHitList(bt);
            if (n >= 1) MarkAttacker(bt, a, n);
            if (U16(mg + 0x34) == 6) SetPlayAction(bt, a, 0xe);
            set_step(0xc8);
            return;
        }
        case 0xc8:  // 0x3a6ca4
            ZeroHitList(bt);
            BuildHitList(bt);
            StartDamageDisp(bt);
            set_step(0xc9);
            return;
        case 0xc9:  // 0x3a6bc4
            EndMagicAction(bt, a);
            return;
        default:
            return;
    }
}


// Milestone 52: the remaining ChrActionExec handlers (PlayMagicEffect, Protection, Ribra,
// the enemy forms / deaths / swap, the explosions). Hooks::ChrAction is retired.

namespace {
// The sprite object's fields on a mapped object (Battle::mem). The game does not map
// the presentation objects: reads give 0 / 0.0f and stores are skipped there.
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
uint8_t *ObjAt(const Battle &bt, const uint8_t *a, size_t off, size_t n) { return ObjOf(bt, a, off + n); }
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
float ObjF(const Battle &bt, const uint8_t *a, size_t off) {
    const uint8_t *o = ObjAt(bt, a, off, 4);
    return o ? F32At(o + off) : 0.0f;
}
// PARITY: GLUE-ADAPTER a bounds-checked store into the original's memory
void ObjWF(const Battle &bt, const uint8_t *a, size_t off, float v) {
    if (uint8_t *o = ObjAt(bt, a, off, 4)) WF32(o + off, v);
}
// PARITY: GLUE-ADAPTER a bounds-checked store into the original's memory
void ObjW32(const Battle &bt, const uint8_t *a, size_t off, uint32_t v) {
    if (uint8_t *o = ObjAt(bt, a, off, 4)) W32(o + off, v);
}
// PARITY: GLUE-ADAPTER a bounds-checked store into the original's memory
void ObjW8(const Battle &bt, const uint8_t *a, size_t off, uint8_t v) {
    if (uint8_t *o = ObjAt(bt, a, off, 1)) o[off] = v;
}
// The object's part count (+0xa0) and part k ([+0x98][k], a 0x60-byte record:
// +0x38 / +0x3c the texture size, +0x58 its palette).
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
int32_t ObjParts(const Battle &bt, const uint8_t *a) {
    const uint8_t *o = ObjAt(bt, a, 0xa0, 4);
    return o ? S32(o + 0xa0) : 0;
}
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
const uint8_t *ObjPart(const Battle &bt, const uint8_t *a, int64_t k) {
    const uint8_t *o = ObjAt(bt, a, 0x98, 8);
    if (!o) return nullptr;
    const uint8_t *slot = bt.Mem(U64(o + 0x98) + static_cast<uint64_t>(8 * k), 8);
    return slot ? bt.Mem(U64(slot), 0x60) : nullptr;
}
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
int32_t PartPal(const Battle &bt, const uint8_t *a, int64_t k) {
    const uint8_t *p = ObjPart(bt, a, k);
    return p ? S32(p + 0x58) : 0;
}
// Every part's palette through PaletteCtrlClass (presentation), the count re-read per
// part like the original's ldrsw.
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
void PartPalettes(Battle &bt, uint8_t *a, int form) {
    for (int64_t k = 0; k < ObjParts(bt, a); ++k) bt.h->PartPalette(a, form, PartPal(bt, a, k));
}
// The sprite layer: id + 2 for a party actor whose slot is inside g_ActivePartyCount, else 1.
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
int32_t SlotLayer(const Battle &bt, const uint8_t *t) {
    const int32_t id = S32(t + 4);
    return S32(t + 0x14) == 0 && id < bt.party_slots && id > -1 ? id + 2 : 1;
}
// GameClass::_color_tbl @ 0x319a50 (27 RGBA words).
constexpr uint32_t kColorTbl[27] = {
    0xffffffff, 0xff,       0xff0000ff, 0xff00ff,   0xffff,     0xffff00ff, 0xff00ffff, 0xffffff,   0x808080ff,
    0xff8080ff, 0x80ff80ff, 0x8080ffff, 0xffff80ff, 0xff80ffff, 0x80ffffff, 0x800000ff, 0x8000ff,   0x80ff,
    0x808000ff, 0x800080ff, 0x8080ff,   0xf18b8cff, 0xff80ff,   0xff8000ff, 0x804000ff, 0x965042ff, 0x1c222aff};
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
uint32_t ColorTbl(uint32_t i) { return i < 27 ? kColorTbl[i] : 0; }  // (game data: +0x53 / +0x52 in 1..27)
// The inline StartTopMessage (d0 = rodata 0x6f730 {40, -1}; MATH_MAX(1, ..) >= 1, so the
// cmn #1 re-check never runs) and +0x7df4 bit 8.
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
void TopMessage40(Battle &bt, const std::string &msg) {
    StartTopMessage(bt, msg, 40);
    uint8_t *B = bt.b.data();
    W32(B + 0x7df4, U32(B + 0x7df4) | 0x100u);
}
// The screen flash words +0xe4.. (q +0xe4 = {1, 0, 0, v}, +0xf4 = 0, +0xf8 = 0, +0xfc = w).
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
void FlashE4(uint8_t *B, uint32_t v, uint32_t w) {
    W32(B + 0xf4, 0);
    W32(B + 0xf8, 0);
    W32(B + 0xfc, w);
    W32(B + 0xe4, 1);
    W32(B + 0xe8, 0);
    W32(B + 0xec, 0);
    W32(B + 0xf0, v);
}
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
void ZeroE4(uint8_t *B) { std::memset(B + 0xe4, 0, 0x1c); }  // +0xe4..+0xff
// The dead pose: +0xb4 bit 7 on a monster, then anime 9 or the object's +0x8e = 0.
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
void DeadPose(Battle &bt, uint8_t *a) {
    if (S32(a + 0x14) != 1) return;
    W32(a + 0xb4, U32(a + 0xb4) | 0x80u);
    if (a[0x628])
        ObjAnime(bt, a, 9);
    else
        ObjW8(bt, a, 0x8e, 0);
}
}  // namespace

// PARITY: VERIFIED BattleClass::ChrActionPlayMagicEffect @ 0x3a7018..0x3a7354 (PlayTargetMagicEffect / SetStatusPal hooks); emu_btlact
void ChrActionPlayMagicEffect(Battle &bt, uint8_t *a) {
    uint8_t *B = bt.b.data();
    Hooks &h = *bt.h;
    const int32_t mid = S32(a + 0x46c);
    const uint8_t *mg = MagicRec(bt, mid);
    const int64_t so = Off(bt, a) + 32 * static_cast<int64_t>(S32(a + 0x608)) + 0x510;  // x22
    const auto set_step = [&](int32_t v) { IW32(bt, so, static_cast<uint32_t>(v)); };
    const auto targets = [&](auto fn) {  // the +0x7ea0 list, the count re-read each pass
        for (int64_t k = 0; k < S32(B + 0x7e9c); ++k)
            if (uint8_t *t = PtrAct(bt, IU64(bt, 0x7ea0 + 8 * k))) fn(t);
    };
    const int32_t st = IS32(bt, so);
    if (st == 0x65) {  // 0x3a7110
        W32(B + 0x50, U32(B + 0x50) & ~0x3fu);
        ResetAction(bt, a);
        return;
    }
    if (st == 0x64) {  // 0x3a7208
        uint32_t w = U32(B + 0x50);
        if (w & 2u) {
            W32(B + 0x50, (w & ~0x3fu) | 3u);
            const int32_t m = Max(S32(B + 0x5c), S32(B + 0x60));
            const uint32_t v68 = U32(B + 0x68);
            W32(B + 0x5c, static_cast<uint32_t>(m));
            W32(B + 0x60, 0);
            w = U32(B + 0x50);
            W32(B + 0x64, v68);
        } else {
            w &= 0xffffffceu;
        }
        W32(B + 0x50, w & 0xffffffcfu);
        W32(B + 0x7df4, U32(B + 0x7df4) | 0x10u);
        if (mg[0x52])
            targets([&](uint8_t *t) {
                if (t[0xbc] & 1) h.SetStatusPal(t);
            });
        if (U16(mg + 0x56) & 0x200u) {
            std::memset(B + 0x100, 0, 0x1c);  // +0x100..+0x11b
            targets([&](uint8_t *t) {
                if (U16(t + 0xbc) & 0x3f0u) t[0x83d] = 0;
            });
            ZeroE4(B);
        }
        set_step(AddS(IS32(bt, so), 1));
        return;
    }
    if (st == 1) {  // 0x3a707c
        h.PlayTargetMagicEffect(mid, a, true);
        W32(B + 0x7df4, U32(B + 0x7df4) | 8u);
        if (U16(mg + 0x56) & 0x200u) {
            W32(B + 0x110, 0);
            W32(B + 0x114, 0);
            W32(B + 0x118, 2);
            W32(B + 0x100, 1);  // q rodata 0x6fbc0 = {1, 0, 0, 4}
            W32(B + 0x104, 0);
            W32(B + 0x108, 0);
            W32(B + 0x10c, 4);
            targets([&](uint8_t *t) {
                if (U16(t + 0xbc) & 0x3f0u) t[0x83d] = 1;
            });
            FlashE4(B, 8, 3);  // rodata 0x6f8f0 = {1, 0, 0, 8}
        }
        set_step(0x64);
        return;
    }
    if (st != 0) return;
    // 0x3a7128
    if (U32(a + 0xb8) & 0x80000000u) {
        ResetAction(bt, a);
        return;
    }
    if (U16(mg + 0x56) & 1u) {
        W32(B + 0x64, 5);
        W32(B + 0x68, 5);
        W32(B + 0x54, 0);  // q rodata 0x6f900 = {0, 0, 0, 0x80}
        W32(B + 0x58, 0);
        W32(B + 0x5c, 0);
        W32(B + 0x60, 0x80);
        W32(B + 0x50, (U32(B + 0x50) & ~0xfu) | 3u);
        W32(B + 0x7df4, U32(B + 0x7df4) | 0x10u);
    }
    const uint8_t c = mg[0x53], form = mg[0x54], n = mg[0x55];
    if (c && form && n) {
        const bool three = mg[0x10] == 3;  // d2 = rodata 0x6f628 {0x68, 0xc0}, else 0x6f4c0 {0, 0x80}
        W32(B + 0x64, n);
        W32(B + 0x68, n);
        const uint32_t col = ColorTbl(static_cast<uint32_t>(c) - 1u);
        const uint32_t w = U32(B + 0x50);
        W32(B + 0x54, col);
        W32(B + 0x58, col);
        W32(B + 0x50, form == 2 ? (w | 7u) : ((w & ~0xfu) | 3u));
        W32(B + 0x5c, three ? 0x68u : 0u);
        W32(B + 0x60, three ? 0xc0u : 0x80u);
        if (form != 2) W32(B + 0x7df4, U32(B + 0x7df4) | 0x10u);
    }
    if (S32(B + 0x7e9c) > 0)
        set_step(AddS(IS32(bt, so), 1));
    else
        set_step(0x64);
}

// PARITY: VERIFIED BattleClass::ChrActionProtection @ 0x3a7358..0x3a7534; emu_btlact
void ChrActionProtection(Battle &bt, uint8_t *a) {
    uint8_t *B = bt.b.data();
    const int64_t eo = Off(bt, a) + 32 * static_cast<int64_t>(S32(a + 0x608));  // the entry; x21 = +0x510
    const int32_t st = IS32(bt, eo + 0x510);
    if (st == 2) {  // 0x3a7464
        if (a[0x506]) IW32(bt, eo + 0x510, 1);
        return;
    }
    if (st == 1) {  // 0x3a7474: back home
        const float x = static_cast<float>(IS32(bt, eo + 0x514)), y = static_cast<float>(IS32(bt, eo + 0x518));
        ObjW32(bt, a, 0x24, 0);
        ObjW32(bt, a, 0x30, 0);
        ObjWF(bt, a, 0x1c, x);
        ObjWF(bt, a, 0x20, y);
        ObjWF(bt, a, 0x28, x);
        ObjWF(bt, a, 0x2c, y);
        ObjW32(bt, a, 0x160, static_cast<uint32_t>(SlotLayer(bt, a)));
        const uint32_t row = static_cast<uint32_t>(IS32(bt, eo + 0x51c));
        std::memset(a + 0x4e0, 0, 0x10);
        W32(a + 0xa0, row);
        ResetAction(bt, a);
        SetChrWaitAnim(bt, a);
        return;
    }
    if (st != 0) return;
    // 0x3a7398: in front of the covered actor (+0x4e8)
    IW32(bt, eo + 0x514, static_cast<uint32_t>(FToI(ObjF(bt, a, 0x1c))));
    IW32(bt, eo + 0x518, static_cast<uint32_t>(FToI(ObjF(bt, a, 0x20))));
    const uint8_t *t = EntryAct(bt, U64(a + 0x4e8));
    const float tx = ObjF(bt, t, 0x28), ty = ObjF(bt, t, 0x2c);
    IW32(bt, eo + 0x51c, U32(a + 0xa0));
    ObjW32(bt, a, 0x24, 0);
    ObjWF(bt, a, 0x20, ty);
    ObjWF(bt, a, 0x2c, ty);
    W32(a + 0xa0, U32(t + 0xa0));
    ObjWF(bt, a, 0x1c, tx + -16.0f);
    ObjWF(bt, a, 0x28, tx + -16.0f);
    ObjW32(bt, a, 0x30, 0);
    ObjW32(bt, a, 0x160, static_cast<uint32_t>(SlotLayer(bt, t)));
    ObjAnime(bt, a, 1);
    const uint64_t p = U64(a + 0x4e0);
    const bool quick = p && EntryAct(bt, p)[0x628];
    W32(B + 0x7df8, static_cast<uint32_t>(Max(S32(B + 0x7df8), quick ? 5 : 15)));
    W32(B + 0x7df4, U32(B + 0x7df4) | 2u);
    IW32(bt, eo + 0x510, static_cast<uint32_t>(AddS(IS32(bt, eo + 0x510), quick ? 2 : 1)));
}

// PARITY: VERIFIED BattleClass::ChrActionRibra @ 0x3a7538..0x3a7884 (the "%d/%d" GameClass::_sprintf line formatted here); emu_btlact
void ChrActionRibra(Battle &bt, uint8_t *a) {
    uint8_t *B = bt.b.data();
    Hooks &h = *bt.h;
    const int64_t eo = Off(bt, a) + 32 * static_cast<int64_t>(S32(a + 0x608));
    const int32_t st = IS32(bt, eo + 0x510);
    if (st == 1) {  // 0x3a75f4: the weaknesses, one line per call
        const uint8_t *t = EntryAct(bt, IU64(bt, 0x7ea0));
        const uint32_t weak = U32(t + 0x70);
        if (!weak) {
            TopMessage40(bt, h.SystemMessage(0x10f));
            ResetAction(bt, a);
            return;
        }
        int32_t k = IS32(bt, eo + 0x514);
        if (k > 8) {
            ResetAction(bt, a);
            return;
        }
        for (;;) {
            if ((weak >> (static_cast<uint32_t>(k) & 31u)) & 1u) {  // 0x3a76f4
                TopMessage40(bt, h.SystemMessage(k + 0x110));
                IW32(bt, eo + 0x514, static_cast<uint32_t>(AddS(IS32(bt, eo + 0x514), 1)));
                return;
            }
            ++k;
            IW32(bt, eo + 0x514, static_cast<uint32_t>(k));
            if (k == 9) break;
        }
        ResetAction(bt, a);
        return;
    }
    if (st != 0) return;
    // 0x3a7574: the HP line
    if (S32(B + 0x7e9c) < 1) {
        ResetAction(bt, a);
        return;
    }
    uint8_t *t = PtrAct(bt, IU64(bt, 0x7ea0));
    if (!t || !(t[0xbc] & 1)) {
        ResetAction(bt, a);
        return;
    }
    W32(t + 0xbc, U32(t + 0xbc) | 0x800u);
    if (S32(t + 0xa4) != 0) {
        TopMessage40(bt, "????" "/????");  // rodata 0x732dd "????/????", copied inline
    } else {
        char line[32];
        std::snprintf(line, sizeof line, "%d/%d", S32(t + 0x30), S32(t + 0x2c));  // rodata 0x732e7
        TopMessage40(bt, line);
    }
    const int32_t step = IS32(bt, eo + 0x510);
    IW32(bt, eo + 0x514, 0);
    IW32(bt, eo + 0x510, static_cast<uint32_t>(AddS(step, 1)));
}

// PARITY: VERIFIED BattleClass::EneActionTransform @ 0x3a7d4c..0x3a7f34 (ReserveSE2 / palette / CopyAnimeData hooks); emu_btlact
void EneActionTransform(Battle &bt, uint8_t *a) {
    Hooks &h = *bt.h;
    const int64_t eo = Off(bt, a) + 32 * static_cast<int64_t>(S32(a + 0x608));
    const int32_t st = IS32(bt, eo + 0x510);
    if (st == 0x64) {  // 0x3a7e4c: the new form
        const int32_t pal = static_cast<int32_t>(U32(a + 0x830) + (U32(a + 4) << 1) + 9u);
        h.ResetPalette(pal);
        // (v + 1) - ((v + 1 < 0 ? v + 2 : v + 1) & ~1): the signed remainder by 2
        W32(a + 0x830, static_cast<uint32_t>(static_cast<int32_t>(U32(a + 0x830) + 1u) % 2));
        h.CopyAnime(a, S32(a + 0x830));
        SetChrWaitAnim(bt, a);
        h.SetStatusPal(a);
        ResetAction(bt, a);
        return;
    }
    if (st == 0) {  // 0x3a7d84
        IW32(bt, eo + 0x514, 2);  // q rodata 0x6fae0 = {2, 2, 3, 0}
        IW32(bt, eo + 0x518, 2);
        IW32(bt, eo + 0x51c, 3);
        IW32(bt, eo + 0x520, 0);
        h.ReserveSE2(S32(a + 0xa4) == 0 ? 0x2d : 0x5f);
        IW32(bt, eo + 0x510, static_cast<uint32_t>(AddS(IS32(bt, eo + 0x510), 1)));
    } else if (st != 1) {
        return;
    }
    // 0x3a7dd0
    const int32_t w = IS32(bt, eo + 0x518);
    IW32(bt, eo + 0x518, static_cast<uint32_t>(w) - 1u);
    if (w > 0) return;
    const int32_t sum = static_cast<int32_t>(U32(a + 0x830) + static_cast<uint32_t>(IS32(bt, eo + 0x520)));
    h.CopyAnime(a, sum % 2);
    const int32_t c51c = IS32(bt, eo + 0x51c);
    IW32(bt, eo + 0x51c, static_cast<uint32_t>(c51c) - 1u);  // + rodata 0x6f770 {-1, 1}
    IW32(bt, eo + 0x520, static_cast<uint32_t>(IS32(bt, eo + 0x520)) + 1u);
    if (c51c >= 1) {
        IW32(bt, eo + 0x518, static_cast<uint32_t>(IS32(bt, eo + 0x514)));
        return;
    }
    const int32_t r = IS32(bt, eo + 0x514);  // 0x3a7ef4
    IW32(bt, eo + 0x51c, 3);
    IW32(bt, eo + 0x514, static_cast<uint32_t>(r) - 1u);
    if (r > 0)
        IW32(bt, eo + 0x518, static_cast<uint32_t>(r) - 1u);
    else
        IW32(bt, eo + 0x510, 0x64);
}

// PARITY: VERIFIED BattleClass::EneActionReturn @ 0x3a7f38..0x3a8068 (SetStatusPal / the part palettes hooks); emu_btlact
void EneActionReturn(Battle &bt, uint8_t *a) {
    const int64_t eo = Off(bt, a) + 32 * static_cast<int64_t>(S32(a + 0x608));
    const int32_t st = IS32(bt, eo + 0x510);
    if (st == 2) {  // 0x3a8028
        ResetAction(bt, a);
        if (S32(a + 0x14) != 1) return;
        const uint32_t b4 = U32(a + 0xb4);
        ObjW8(bt, a, 0x8e, 1);
        W32(a + 0xb4, b4 & 0xffffff7fu);
        return;
    }
    if (st == 1) {  // 0x3a7ff0
        ObjW8(bt, a, 0x8e, 1);
        WaitAtLeast(bt, 0x14);
    } else if (st == 0) {  // 0x3a7f7c
        bt.h->SetStatusPal(a);
        PartPalettes(bt, a, 1);
    } else {
        return;
    }
    IW32(bt, eo + 0x510, static_cast<uint32_t>(AddS(IS32(bt, eo + 0x510), 1)));
}

// PARITY: VERIFIED BattleClass::EneActionDead @ 0x3a806c..0x3a83d4 (the part palettes / particles / sound hooks); emu_btlact
void EneActionDead(Battle &bt, uint8_t *a) {
    Hooks &h = *bt.h;
    const int64_t eo = Off(bt, a) + 32 * static_cast<int64_t>(S32(a + 0x608));
    const int32_t st = IS32(bt, eo + 0x510);
    if (st == 0x64) {  // 0x3a80d4
        h.SoundStop(2);
        ResetAction(bt, a);
        DeadPose(bt, a);
        return;
    }
    if (st != 0) return;
    if (a[0x628]) {
        IW32(bt, eo + 0x510, 0x64);
        return;
    }
    // 0x3a815c: the dissolve
    for (int64_t k = 0; k < ObjParts(bt, a); ++k) {
        const int32_t pal = PartPal(bt, a, k);
        h.PartPalette(a, 2, pal);  // SetPaletteColor
        h.PartPalette(a, 3, pal);  // SetPaletteEventAll
    }
    if (!a[0x628] && ObjParts(bt, a) >= 1) {  // 0x3a820c: the particles (presentation)
        const uint8_t *p0 = ObjPart(bt, a, 0);
        const float hgt = static_cast<float>(p0 ? S32(p0 + 0x3c) : 0);
        int32_t n = Max(3, FToI(hgt * 0.125f));
        if (!h.SpawnParticles(0, a, 0))
            for (; n >= 1; --n) h.NewParticle();
        ObjW8(bt, a, 0x8e, 0);
    }
    if (a[0xbe] & 4) {  // 0x3a8354
        h.ReserveSE2(0xb);
        W32(a + 0xbc, U32(a + 0xbc) & 0xfffbffffu);
    } else {
        h.ReserveSE2(0xd);
    }
    WaitAtLeast(bt, 0x14);
    IW32(bt, eo + 0x510, 0x64);
}

// PARITY: VERIFIED BattleClass::EneActionBossDead @ 0x3a83d8..0x3a8960 (jump table 0x318534; EffectPlay / palettes / particles / sound hooks, Rand real); emu_btlact
void EneActionBossDead(Battle &bt, uint8_t *a) {
    uint8_t *B = bt.b.data();
    Hooks &h = *bt.h;
    const int64_t eo = Off(bt, a) + 32 * static_cast<int64_t>(S32(a + 0x608));  // x23 = +0x510, x22 = +0x514
    const int32_t st = IS32(bt, eo + 0x510);
    const auto step_up = [&] { IW32(bt, eo + 0x510, static_cast<uint32_t>(AddS(IS32(bt, eo + 0x510), 1))); };
    switch (st) {
        case 0: {  // 0x3a843c
            const uint64_t efc = h.PlayBossDeadEfc(a);
            W64(B + 0x48, efc);
            step_up();
            return;
        }
        case 1: {  // 0x3a8480: after the effect's frame 120
            const uint64_t efc = U64(B + 0x48);
            if (efc && h.EfcFrame(efc) < 120.0f) return;
            IW32(bt, eo + 0x514, static_cast<uint32_t>(FToI(ObjF(bt, a, 0xb4))));
            for (int64_t k = 0; k < ObjParts(bt, a); ++k) h.PartPalette(a, 4, PartPal(bt, a, k));
            h.ReserveSE2(0xe);
            FlashE4(B, 4, 2);  // rodata 0x6fbc0 = {1, 0, 0, 4}
            step_up();
            return;
        }
        case 2: {  // 0x3a856c: the shake and the sinking dust
            const int32_t stride = Max(4, FToI(ObjF(bt, a, 0x64) / 20.0f * 0.25f));
            const int32_t cnt = IS32(bt, eo + 0x514);
            if (!(cnt & 3) && !a[0x628] && ObjParts(bt, a) >= 1) {
                const float b0 = ObjF(bt, a, 0xb0);
                if (b0 > 0.0f && !h.SpawnParticles(2, a, stride)) {  // 0x3a85c4
                    int32_t x = 0;
                    do {
                        if (h.NewParticle()) {  // the velocity rolls (presentation values)
                            h.Rand(200);
                            h.Rand(300);
                        }
                        x = static_cast<int32_t>(static_cast<uint32_t>(x) + static_cast<uint32_t>(stride));
                    } while (ObjF(bt, a, 0xb0) > static_cast<float>(x));
                }
                // 0x3a88ac
                const float y = ObjF(bt, a, 0x2c) + 2.0f;
                const int32_t d = FToI(ObjF(bt, a, 0xb4) + -4.0f);
                const float ac = ObjF(bt, a, 0xac) + 4.0f;
                ObjWF(bt, a, 0x2c, y);
                ObjWF(bt, a, 0xac, ac);
                ObjWF(bt, a, 0xb4, static_cast<float>(Max(0, d)));
            }
            // 0x3a88e4
            const int32_t r = h.Rand(8);
            const int32_t c = IS32(bt, eo + 0x514);
            const int32_t v = (c & 1) ? -r : r;
            ObjWF(bt, a, 0xc4, static_cast<float>(v));
            int32_t nc = c;
            if (c <= 0) {
                step_up();
                nc = 10;
            }
            IW32(bt, eo + 0x514, static_cast<uint32_t>(nc) - 1u);
            return;
        }
        case 3: {  // 0x3a879c
            const int32_t c = IS32(bt, eo + 0x514);
            IW32(bt, eo + 0x514, static_cast<uint32_t>(c) - 1u);
            if (static_cast<int64_t>(c) - 1 > 0) return;
            ZeroE4(B);
            h.ReserveSE2(0);
            IW32(bt, eo + 0x514, 0x3c);
            step_up();
            return;
        }
        case 4: {  // 0x3a87f8
            const int32_t c = IS32(bt, eo + 0x514);
            IW32(bt, eo + 0x514, static_cast<uint32_t>(c) - 1u);
            if (static_cast<int64_t>(c) - 1 > 0) return;
            if (!a[0x628] && ObjParts(bt, a) >= 1) {
                ObjW32(bt, a, 0xc4, 0);
                const float t = ObjF(bt, a, 0xb0) * -0.5f;
                const float y = ObjF(bt, a, 0x2c) + t;
                if (uint8_t *o = ObjAt(bt, a, 0x64, 8)) {
                    uint8_t d[8];
                    std::memcpy(d, o + 0x64, 8);
                    if (ObjAt(bt, a, 0xa8, 8)) std::memcpy(o + 0xa8, d, 8);
                }
                ObjWF(bt, a, 0x2c, y);
            }
            ResetAction(bt, a);
            DeadPose(bt, a);
            return;
        }
        default:
            return;
    }
}

// PARITY: VERIFIED BattleClass::EneActionZanntetuDead @ 0x3a8964..0x3a8c28 (the part palettes / particles / sound hooks); emu_btlact
void EneActionZanntetuDead(Battle &bt, uint8_t *a) {
    Hooks &h = *bt.h;
    const int64_t eo = Off(bt, a) + 32 * static_cast<int64_t>(S32(a + 0x608));
    const int32_t st = IS32(bt, eo + 0x510);
    if (st == 1) {  // 0x3a8b5c
        ResetAction(bt, a);
        DeadPose(bt, a);
        return;
    }
    if (st != 0) return;
    if (ObjParts(bt, a) >= 1) {
        PartPalettes(bt, a, 5);
        if (!a[0x628] && ObjParts(bt, a) > 0) {  // 0x3a8a28: three halves (presentation)
            if (!h.SpawnParticles(1, a, 0))
                for (int i = 0; i < 3; ++i) h.NewParticle();
            ObjW8(bt, a, 0x8e, 0);
        }
    }
    h.ReserveSE2(0x68);
    WaitAtLeast(bt, 0x3c);
    IW32(bt, eo + 0x510, static_cast<uint32_t>(AddS(IS32(bt, eo + 0x510), 1)));
}

// PARITY: VERIFIED BattleClass::EneActionSwap @ 0x3a8c2c..0x3a8ffc (ClsDeadChrStatus / ResetAction / ClearCommand / InitATBWait real); emu_btlact
void EneActionSwap(Battle &bt, uint8_t *a) {
    uint8_t *B = bt.b.data();
    const int64_t eo = Off(bt, a) + 32 * static_cast<int64_t>(S32(a + 0x608));
    const int32_t st = IS32(bt, eo + 0x510);
    // An enemy of the form being toggled: +0xbc bit 26 differs from the caster's
    // exactly when its +0xb4 bit 7 (fallen) is set.
    const auto other_form = [&](const uint8_t *e) {
        return (((U32(a + 0xbc) ^ U32(e + 0xbc)) >> 26) & 1u) == ((U32(e + 0xb4) & 0x80u) >> 7);
    };
    if (st == 0) {  // 0x3a8dc0: q rodata 0x6f850 = {1, 2, 1, 3}
        IW32(bt, eo + 0x510, 1);
        IW32(bt, eo + 0x514, 2);
        IW32(bt, eo + 0x518, 1);
        IW32(bt, eo + 0x51c, 3);
        return;
    }
    if (st == 1) {  // 0x3a8dd0: the blink
        const int32_t w = IS32(bt, eo + 0x518);
        IW32(bt, eo + 0x518, static_cast<uint32_t>(w) - 1u);
        if (w > 0) return;
        const uint32_t bc = U32(a + 0xbc);
        for (int k = 5; k < kActors; ++k) {
            const uint8_t *e = bt.Act(k);
            if (!e[0]) continue;
            if (((((bc ^ U32(e + 0xbc)) >> 26) ^ (U32(e + 0xb4) >> 7)) & 1u)) continue;
            if (uint8_t *o = ObjAt(bt, e, 0x8e, 1)) o[0x8e] ^= 1;
        }
        const int32_t c = IS32(bt, eo + 0x51c);
        IW32(bt, eo + 0x51c, static_cast<uint32_t>(c) - 1u);
        if (c >= 1) {
            IW32(bt, eo + 0x518, static_cast<uint32_t>(IS32(bt, eo + 0x514)));
            return;
        }
        const int32_t r = IS32(bt, eo + 0x514);  // 0x3a8fb0
        IW32(bt, eo + 0x51c, 3);
        IW32(bt, eo + 0x514, static_cast<uint32_t>(r) - 1u);
        if (r > 0)
            IW32(bt, eo + 0x518, static_cast<uint32_t>(r) - 1u);
        else
            IW32(bt, eo + 0x510, 0x64);
        return;
    }
    if (st != 0x64) return;
    // 0x3a8c7c: the swap
    for (int k = 5; k < kActors; ++k) {
        uint8_t *e = bt.Act(k);
        if (!e[0]) continue;
        if (!other_form(e)) continue;
        const uint32_t fallen = U32(e + 0xb4) & 0x80u;
        const uint32_t live = U32(B + 0x7e00);
        if (!fallen) {  // 0x3a8d08: hide
            W32(B + 0x7e00, live - 1u);
            W32(e + 0x30, 0);
            ClsDeadChrStatus(bt, e);
            if (S32(e + 0x14) == 1) {
                W32(e + 0xb4, U32(e + 0xb4) | 0x80u);
                if (e[0x628])
                    ObjAnime(bt, e, 9);
                else
                    ObjW8(bt, e, 0x8e, 0);
            }
        } else {  // 0x3a8d54: show
            W32(B + 0x7e00, live + 1u);
            W32(e + 0x30, U32(e + 0x2c));
            ClsDeadChrStatus(bt, e);
            const int32_t mx = S32(e + 0x2c), hp = S32(e + 0x30);
            const bool low = hp <= (mx < 0 ? mx + 7 : mx) >> 3;
            W32(e + 0xb8, (U32(e + 0xb8) & ~(1u << 29)) | (low ? 1u << 29 : 0u));
            if (S32(e + 0x14) == 1) {
                const uint32_t b4 = U32(e + 0xb4);
                ObjW8(bt, e, 0x8e, 1);
                W32(e + 0xb4, b4 & 0xffffff7fu);
            }
        }
        ResetAction(bt, e);
        ClearCommand(bt, e);
        InitATBWait(bt, e);
    }
    W32(B + 0x7dec, U32(B + 0x7dec) | 0x4000u);
}

// PARITY: VERIFIED BattleClass::ActionMyExprosion @ 0x3a9000..0x3a91b0 (SetAtkTargetBuf real; PlayTargetMagicEffect a hook); emu_btlact
void ActionMyExprosion(Battle &bt, uint8_t *a) {
    uint8_t *B = bt.b.data();
    const int32_t mid = S32(a + 0x46c);
    const int64_t eo = Off(bt, a) + 32 * static_cast<int64_t>(S32(a + 0x608));
    const int32_t st = IS32(bt, eo + 0x510);
    if (st == 1) {  // 0x3a90e0
        W32(a + 0xe0, U32(a + 0xe0) | 0x80u);
        W32(a + 0xc0, U32(a + 0xc0) | 0x80000u);
        if (S32(a + 0x14) == 1) ObjW8(bt, a, 0x8e, 1);
        ResetAction(bt, a);
        B[0x7c6c] = 0;
        return;
    }
    if (st != 0) return;
    SetAtkTargetBuf(bt, S32(a + 0x14) != 0 ? 4 : 0, a, SelfPtr(bt, a), 1);
    W32(a + 0xbc, U32(a + 0xbc) | 1u);
    ZeroHitList(bt);
    const int32_t n = BuildHitList(bt);
    if (n >= 1) MarkAttacker(bt, a, n);
    bt.h->PlayTargetMagicEffect(mid, a, false);
    W32(B + 0x7df4, U32(B + 0x7df4) | 8u);
    W32(a + 0xbc, U32(a + 0xbc) | 2u);
    IW32(bt, eo + 0x510, static_cast<uint32_t>(AddS(IS32(bt, eo + 0x510), 1)));
}

// PARITY: VERIFIED BattleClass::ActionChainExprosion @ 0x3a91b4..0x3a95b4 (SetPlayAction / SetStartAction real on the by-value copy); emu_btlact
void ActionChainExprosion(Battle &bt, uint8_t *a) {
    uint8_t *B = bt.b.data();
    const int64_t eo = Off(bt, a) + 32 * static_cast<int64_t>(S32(a + 0x608));
    const int32_t st = IS32(bt, eo + 0x510);
    if (st == 0) {  // 0x3a9240
        SetPlayAction(bt, a, 0x20);
        IW32(bt, eo + 0x510, static_cast<uint32_t>(AddS(IS32(bt, eo + 0x510), 1)));
        return;
    }
    if (st != 1) return;
    // 0x3a9264: the first other living actor of the side catches it. The original
    // copies that BTLACT onto the stack (memcpy + the MtxAnmCtrl assignments) and
    // queues the copy; only BattleClass's queue / serial / +0x6ce8 keep the result.
    const bool party = S32(a + 0x14) == 0;
    const int32_t lo = party ? 0 : 5, hi = party ? bt.party_slots : kActors;
    for (int32_t k = lo; k < hi && k < kActors; ++k) {
        std::array<uint8_t, kActSize> copy;
        std::memcpy(copy.data(), bt.Act(k), kActSize);
        uint8_t *c = copy.data();
        if (S32(a + 4) == S32(c + 4)) continue;
        if (!c[0] || (c[0xb4] & 0x80) || (c[0xe0] & 0x80)) continue;
        W32(c + 0x46c, U32(a + 0x46c));
        if (S32(c + 0x608) > 0)
            SetPlayAction(bt, c, 0x21);
        else
            SetStartAction(bt, c, 0x21, false);
        if (c[0x504] && !c[0x506]) {
            c[0x506] = 1;
            W32(B + 0x6ce8, U32(B + 0x6ce8) + 1u);
        }
        break;
    }
    ResetAction(bt, a);
}

// ---------------------------------------------------------------------------
// Milestone 53: the target window (SelectTargetExec, SetSelectTarget,
// ChangeTargetOne_or_All). The windows ([+0x6e50] + k * 0x120: +0xc0 count, +0xc8
// the item list (0x18 each, +0x10 the id), +0xe8 the remembered single entry, +0xf8
// the selection) and the target widgets ([+0x6e70] + k * 0x50: +0x18 / +0x40 the
// result state, +0x44 the button, +0x48 the item) are read through Battle::mem.
namespace {
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
int32_t MemS32(const Battle &bt, uint64_t addr) {
    const uint8_t *p = bt.Mem(addr, 4);
    return p ? S32(p) : 0;
}
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
uint64_t MemU64(const Battle &bt, uint64_t addr) {
    const uint8_t *p = bt.Mem(addr, 8);
    return p ? U64(p) : 0;
}
// PARITY: GLUE-ADAPTER a bounds-checked store into the original's memory
void MemW32(const Battle &bt, uint64_t addr, uint32_t v) {
    if (uint8_t *p = bt.Mem(addr, 4)) W32(p, v);
}
// The menu actor's window index: [+0x6e20] +0x478 + 3 (ldrsw).
// PARITY: GLUE-ADAPTER an address or a record of the original's memory
int64_t TargetWinIndex(Battle &bt) {
    const uint8_t *a = PtrAct(bt, U64(bt.b.data() + 0x6e20));
    return (a ? S32(a + 0x478) : 0) + 3;
}
// PARITY: GLUE-ADAPTER an address or a record of the original's memory
uint64_t WinAddr(const Battle &bt, int64_t k) {
    return U64(bt.b.data() + 0x6e50) + static_cast<uint64_t>(k) * 0x120;
}
// The id of item i in window wp's list ([wp + 0xc8] + i * 0x18 + 0x10).
// PARITY: GLUE-ADAPTER an address or a record of the original's memory
uint64_t ItemIdAddr(const Battle &bt, uint64_t wp, int64_t i) {
    return MemU64(bt, wp + 0xc8) + static_cast<uint64_t>(i) * 0x18 + 0x10;
}
// MATH_ABSF @ 0x3806a0: s0 > 0 ? s0 : -s0.
// PARITY: GLUE-ADAPTER one ARM64 instruction (or its usual sequence) in C++
float AbsF(float v) { return v > 0.0f ? v : -v; }
// fcvtzs x, s: float -> s64, saturating (NaN 0).
// PARITY: GLUE-ADAPTER one ARM64 instruction (or its usual sequence) in C++
int64_t FToI64(float f) {
    if (f != f) return 0;
    if (f >= 9223372036854775808.0f) return INT64_MAX;
    if (f <= -9223372036854775808.0f) return INT64_MIN;
    return static_cast<int64_t>(f);
}
// The side word (+0x14) of the BTLACT `id` points at (B + 0x1a8 + id * 0x840, signed id).
// PARITY: GLUE-ADAPTER an address or a record of the original's memory
int32_t SideOf(const Battle &bt, int32_t id) { return IS32(bt, 0x1a8 + static_cast<int64_t>(id) * 0x840 + 0x14); }
}  // namespace

// PARITY: VERIFIED BattleClass::SetSelectTarget @ 0x397a70..0x397af0; emu_btlact
bool SetSelectTarget(Battle &bt, int32_t id) {
    uint8_t *B = bt.b.data();
    W32(B + 0x7c5c, static_cast<uint32_t>(id));
    uint32_t v;
    if (id == -6) {
        v = 8;
    } else if (id == -4) {
        v = 5;
    } else if (id == -2) {
        v = S32(B + 0x7c58) == 0xb ? 0xb : 1;
    } else {
        if (static_cast<uint32_t>(id) > 12) return true;
        // umaddl: the id is unsigned here (0..12)
        W64(B + 0x7c60, bt.base + 0x1a8 + static_cast<uint64_t>(static_cast<uint32_t>(id)) * 0x840);
        v = SideOf(bt, id) != 0 ? 4 : 0;
    }
    W32(B + 0x7c54, v);
    return true;
}

// PARITY: VERIFIED BattleClass::ChangeTargetOne_or_All @ 0x397af4..0x397c44 (ReserveSE /
// MenuWidget::ResetSelectState / JobsMenuListControl::SetViewEnableItemID hooks); emu_btlact
void ChangeTargetOne_or_All(Battle &bt) {
    Hooks &h = *bt.h;
    const int64_t k = TargetWinIndex(bt);
    const uint64_t wp = WinAddr(bt, k);
    const int32_t sel = MemS32(bt, wp + 0xf8);
    if (sel < 0) return;
    const int32_t cnt = MemS32(bt, wp + 0xc0);
    if (sel > cnt) return;
    if (!h.TouchByte(0x14)) return;
    const int32_t id = MemS32(bt, ItemIdAddr(bt, wp, sel));
    int32_t to;
    if ((static_cast<uint32_t>(id) | 2u) == 0xfffffffeu) {  // -2 / -4: back to the single entry
        const int32_t e8 = MemS32(bt, wp + 0xe8);
        to = e8 < 0 ? 0 : e8;  // bic w8, w8, w8, asr #31
        if (sel == to) return;
    } else {  // 0x397b94: to the first "all" entry, remembering this one
        if (cnt < 1) return;
        int64_t j = 0;
        for (;; ++j) {
            if (j == static_cast<int64_t>(static_cast<uint32_t>(cnt))) return;
            if (static_cast<uint64_t>(static_cast<uint32_t>(sel)) == static_cast<uint64_t>(j)) continue;
            if ((static_cast<uint32_t>(MemS32(bt, ItemIdAddr(bt, wp, j))) | 2u) == 0xfffffffeu) break;
        }
        MemW32(bt, wp + 0xe8, static_cast<uint32_t>(sel));
        to = static_cast<int32_t>(j);
    }
    MemW32(bt, wp + 0xf8, static_cast<uint32_t>(to));
    h.ReserveSE(1);
    h.ResetSelectState(static_cast<int>(k));
    h.SetViewEnableItemID(static_cast<int>(k), to);
    h.ClearTouchByte(0x14);
}

// PARITY: VERIFIED BattleClass::SelectTargetExec @ 0x393434..0x393dec (jump table 0x3184b0;
// CreateTargetIDList / QuickSort / SetSelectTarget / ChangeTargetOne_or_All real; the
// widgets / touch panel / InitTargetCursor / sound hooks); emu_btlact
bool SelectTargetExec(Battle &bt) {
    uint8_t *B = bt.b.data();
    Hooks &h = *bt.h;
    const int64_t kw = TargetWinIndex(bt);  // x28
    const uint64_t wp = WinAddr(bt, kw);    // x22
    if (MemS32(bt, wp + 0xc0) != CreateTargetIDList(bt, nullptr, S32(B + 0x7c54), S32(B + 0x7c50), 0)) {
        CallInitTargetCursor(bt, S32(B + 0x7c54));  // 0x3934fc: the list changed
        W32(B + 0x7c68, 1);
        return false;
    }
    if (h.KeyTrigger(0x400000)) {  // the cancel key
        h.ReserveSE(1);
        B[0x7c4c] = 0;
        return false;
    }
    const int64_t kd = TargetWinIndex(bt);  // 0x393558: x21
    const uint64_t wd = U64(B + 0x6e70) + static_cast<uint64_t>(kd) * 0x50;
    h.TargetWidgetUpdate(static_cast<int>(kd));
    const uint8_t *W = bt.Mem(wd, 0x4c);
    const int32_t res = W ? S32(W + 0x40) : 0;
    if (res == 1) {  // 0x393598: a widget button
        bool r = false;
        switch (W ? S32(W + 0x44) : 0) {
            case -5:
                CallInitTargetCursor(bt, 4);
                W32(B + 0x7c68, 1);
                break;
            case -4:
            case -2:
                ChangeTargetOne_or_All(bt);
                break;
            case -3:
                CallInitTargetCursor(bt, 0);
                W32(B + 0x7c68, 1);
                break;
            case 2:
                h.ReserveSE(1);
                B[0x7c4c] = 0;
                break;
            case 5:
                SetSelectTarget(bt, MemS32(bt, ItemIdAddr(bt, wp, S32(W + 0x48))));
                r = true;
                break;
            default:
                break;
        }
        h.ResetSelectState(static_cast<int>(kd));
        return r;
    }
    if (W && W[0x18]) return false;
    // The pick of the selected entry (0x393a04).
    const auto pick_selected = [&]() {
        const int32_t sel = MemS32(bt, wp + 0xf8);
        if (sel < 0 || sel > MemS32(bt, wp + 0xc0)) return false;
        SetSelectTarget(bt, MemS32(bt, ItemIdAddr(bt, wp, sel)));
        h.ReserveSE(1);
        h.ResetSelectState(static_cast<int>(kd));
        return true;
    };
    if (!(B[0x6e78] | B[0x6e7a])) {  // 0x3936b8: the drag
        if (!B[0x6e79]) return false;
        if (!(h.CalcMoveLength() > 24.0f)) return false;
        float dx = 0.0f, dy = 0.0f;
        h.CalcMovePosition(&dx, &dy);
        const float ax = AbsF(dx), ay = AbsF(dy);
        if (ax > 20.0f && ax > ay) {
            ChangeTargetOne_or_All(bt);
            return false;
        }
        if (!(ay > 20.0f) || !(ay > ax)) return false;  // 0x393a78
        const int32_t sel = MemS32(bt, wp + 0xf8);
        bool ok;
        if (h.TouchByte(0x14)) {
            ok = true;
        } else if (!h.TouchByte(6)) {
            ok = false;
        } else {  // 0x393d70: every fifth held frame from the 11th
            const int32_t t = h.TouchWord(8);
            ok = t >= 0xb && static_cast<uint32_t>(t) * 0xcccccccdu + 0xccccccccu < 0x33333333u;
        }
        const int32_t step = dy < 0.0f ? -1 : 1;
        if (sel < 0) return false;
        const int32_t cnt = MemS32(bt, wp + 0xc0);
        if (!ok || sel >= cnt) return false;
        const int32_t mn = AddS(sel, step) < SubS(cnt, 1) ? AddS(sel, step) : SubS(cnt, 1);  // MATH_MIN
        const int32_t nv = 0 > mn ? 0 : mn;                                                // MATH_MAX(0, ..)
        if (sel == nv) return false;
        MemW32(bt, wp + 0xf8, static_cast<uint32_t>(nv));
        h.ReserveSE(1);
        h.ResetSelectState(static_cast<int>(kd));
        h.SetViewEnableItemID(static_cast<int>(kw), nv);
        h.ClearTouchByte(0x14);
        return false;
    }
    // 0x3935ec: touch rects on the living actors' sprites, sorted by depth.
    int32_t ids[13] = {};
    int64_t key[13] = {};
    int32_t n = 0;
    for (int k = 0; k < kActors; ++k) {
        const uint8_t *a = bt.Act(k);
        if (!a[0] || !U64(a + 0x648)) continue;
        const int32_t sd = S32(a + 0x14);
        if (sd == 1) {
            if (a[0xb4] & 0xc0) continue;
        } else if (sd == 0) {
            if (U32(a + 0xb8) & 0x20400u) continue;
        }
        const uint8_t *o = bt.Mem(U64(a + 0x648), 0x6c);
        const float y = o ? F32At(o + 0x2c) : 0.0f, hh = o ? F32At(o + 0x68) : 0.0f;
        const float half = hh * 0.5f;
        const float s1 = y + half;
        ids[n] = k;
        key[n] = FToI64(std::fma(s1, 100.0f, static_cast<float>(k)));  // fmadd
        ++n;
    }
    QuickSort(key, ids, 0, n - 1, kActors);
    h.StartTouchRectCheck();
    h.SetTouchRect(0.0f, 0.0f, 498.0f, 384.0f, 10000);
    h.SetTouchRect(498.0f, 274.0f, 142.0f, 110.0f, 10000);
    for (int32_t i = 0; i < n; ++i) {
        const uint8_t *a = bt.Act(ids[i]);
        const uint8_t *o = bt.Mem(U64(a + 0x648), 0x6c);
        const float x = o ? F32At(o + 0x28) : 0.0f, y = o ? F32At(o + 0x2c) : 0.0f;
        const float sx = (U32(B + 0x7de8) & 4) ? 490.0f - x : x;
        const float pad = S32(a + 4) < bt.party_slots ? 40.0f : 4.0f;
        const float w = (o ? F32At(o + 0x64) : 0.0f) + pad;
        const float hgt = (o ? F32At(o + 0x68) : 0.0f) + 0.0f;
        const float hw = w * 0.5f, hhh = hgt * 0.5f;
        h.SetTouchRect(sx - hw, y - hhh, w, hgt, ids[i]);
    }
    const int32_t hit = h.HitStartTouchRectID();
    if (hit == 10000) {  // the background
        if (!B[0x6e7a]) return false;
        return pick_selected();
    }
    if (hit < 0) {  // 0x3939f0: no rect
        if (!h.TouchByte(0x10) || !B[0x6e7a]) return false;
        return pick_selected();
    }
    const int32_t sel = MemS32(bt, wp + 0xf8);
    if (static_cast<uint32_t>(hit) <= 12 && sel >= 0) {  // 0x393924: the selected "all" entry covers the actor
        const uint64_t ip = ItemIdAddr(bt, wp, sel);
        const int32_t id = MemS32(bt, ip);
        const int32_t sd = SideOf(bt, hit);
        bool direct = false;
        if (id == -6)
            direct = static_cast<uint32_t>(sd) < 2;
        else if (id == -4)
            direct = sd == 1;
        else if (id == -2)
            direct = sd == 0;
        if (direct) {  // 0x393cfc
            if (!B[0x6e7a]) return false;
            W64(B + 0x7c60, bt.base + 0x1a8 + static_cast<uint64_t>(static_cast<uint32_t>(hit)) * 0x840);
            h.ReserveSE(1);
            h.ResetSelectState(static_cast<int>(kd));
            SetSelectTarget(bt, MemS32(bt, ip));
            return true;
        }
    }
    {  // 0x393970: the actor's own entry in the list
        const int32_t cnt = MemS32(bt, wp + 0xc0);
        for (int64_t j = 0; cnt >= 1 && j != static_cast<int64_t>(static_cast<uint32_t>(cnt)); ++j) {
            const uint64_t ip = ItemIdAddr(bt, wp, j);
            if (hit != MemS32(bt, ip)) continue;
            if (sel == static_cast<int32_t>(j)) {  // 0x393c20: the second tap picks it
                if (!B[0x6e7a]) break;
                W32(B + 0x7c54, SideOf(bt, hit) != 0 ? 4u : 0u);
                W64(B + 0x7c60, ActAddr(bt, hit));
                h.ReserveSE(1);
                h.ResetSelectState(static_cast<int>(kd));
                const int32_t id = MemS32(bt, ip);
                W32(B + 0x7c5c, static_cast<uint32_t>(id));
                uint32_t v;
                if (id == -6) {
                    v = 8;
                } else if (id == -4) {
                    v = 5;
                } else if (id == -2) {
                    v = S32(B + 0x7c58) == 0xb ? 0xb : 1;
                } else {
                    if (static_cast<uint32_t>(id) > 12) return true;
                    W64(B + 0x7c60, ActAddr(bt, id));
                    v = SideOf(bt, id) != 0 ? 4 : 0;
                }
                W32(B + 0x7c54, v);
                return true;
            }
            if (!B[0x6e78]) break;  // 0x393ca8: the first tap selects it
            MemW32(bt, wp + 0xf8, static_cast<uint32_t>(j));
            h.ReserveSE(1);
            h.ClearTouchByte(0x14);
            h.SetViewEnableItemID(static_cast<int>(kw), static_cast<int32_t>(j));
            return false;
        }
    }
    // 0x3939b0: an actor outside the list switches the cursor to its side.
    const int32_t kind = S32(B + 0x7c54);
    int32_t side_kind;
    int32_t flags;
    if (static_cast<uint32_t>(kind - 4) < 2u) {
        if (SideOf(bt, hit) != 0) return false;
        flags = S32(B + 0x7c50);
        if (!(flags & 1)) return false;
        side_kind = 0;
    } else {
        if (static_cast<uint32_t>(kind) > 1u) return false;
        if (SideOf(bt, hit) != 1) return false;
        flags = S32(B + 0x7c50);
        if (!(flags & 4)) return false;
        side_kind = 4;
    }
    uint8_t out[64] = {};
    const int32_t n2 = CreateTargetIDList(bt, out, side_kind, flags, 0);
    if (n2 < 1) return false;
    bool found = false;
    for (uint32_t x = 0;;) {
        if (hit == S32(out + 4 * x)) {
            CallInitTargetCursor(bt, side_kind);
            const int32_t c = MemS32(bt, wp + 0xc0);
            if (c >= 1 && !found)
                for (int64_t i = 0; i < c && !found; ++i)
                    if (hit == MemS32(bt, ItemIdAddr(bt, wp, i))) {
                        h.SetFirstSelectID(static_cast<int32_t>(i));
                        found = true;
                    }
            h.ClearTouchByte(0x14);
        }
        ++x;
        if (x >= static_cast<uint32_t>(n2) || found) return false;
    }
}

// Milestone 54: the menu pages' data (InitTargetCursor, StartBattleMenuSkill,
// CheckBattleMenuSkill, StartBattleMenuEquipChange, MenuClass::IsEquip / IsPartEquip).
// The windows ([+0x6e50] + k * 0x120: +0xa4 rows, +0xa8 columns, +0xb8 / +0xbc the
// header row, +0xc0 count, +0xc8 the 0x18-byte items {u8 enabled, s32 icon, char *text,
// s32 id, s32 count}, +0xf8 the selection), the widgets ([+0x6e70] + k * 0x50) and the
// widget items operator new hands out are read and written through Battle::mem.
namespace {
// PARITY: GLUE-ADAPTER a bounds-checked store into the original's memory
void MemW8(const Battle &bt, uint64_t addr, uint8_t v) {
    if (uint8_t *p = bt.Mem(addr, 1)) *p = v;
}
// PARITY: GLUE-ADAPTER a bounds-checked store into the original's memory
void MemW64(const Battle &bt, uint64_t addr, uint64_t v) {
    if (uint8_t *p = bt.Mem(addr, 8)) W64(p, v);
}
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
uint8_t MemU8(const Battle &bt, uint64_t addr) {
    const uint8_t *p = bt.Mem(addr, 1);
    return p ? *p : 0;
}
// PARITY: GLUE-ADAPTER one ARM64 instruction (or its usual sequence) in C++
uint32_t FBits(float f) {
    uint32_t u;
    std::memcpy(&u, &f, 4);
    return u;
}
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
float MemF32(const Battle &bt, uint64_t addr) {
    const uint32_t u = static_cast<uint32_t>(MemS32(bt, addr));
    float f;
    std::memcpy(&f, &u, 4);
    return f;
}
// PARITY: GLUE-ADAPTER a bounds-checked store into the original's memory
void MemWF(const Battle &bt, uint64_t addr, float f) { MemW32(bt, addr, FBits(f)); }
// A 16-byte literal (four floats) stored at addr (stur q0).
// PARITY: GLUE-ADAPTER a bounds-checked store into the original's memory
void MemWQ(const Battle &bt, uint64_t addr, float a, float b, float c, float d) {
    MemWF(bt, addr, a);
    MemWF(bt, addr + 4, b);
    MemWF(bt, addr + 8, c);
    MemWF(bt, addr + 12, d);
}
// The {2.0, 8.0} pair @ 0x6f600 (ldr d0) the cancel buttons' +0x38 get.
// PARITY: GLUE-ADAPTER an address or a record of the original's memory
uint64_t kButtonPad() { return static_cast<uint64_t>(FBits(8.0f)) << 32 | FBits(2.0f); }
// [GameClass+0x25338][id]: the bag count of an item id.
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
int32_t ItemCount(const GameState &g, int64_t id) {
    return id >= 0 && id < ability::kMaxItems ? g.item_count[static_cast<size_t>(id)] : 0;
}
// PARITY: GLUE-ADAPTER an address or a record of the original's memory
const uint8_t *JobRec(const GameState &g, int64_t i) { return Rec(g.t->jobs, 0x98, i); }  // GameClass::GetJobData
// The C string at GameClass+0x1a180 + who * 0x4c4 (the member's +0 name).
// PARITY: GLUE-ADAPTER a C string of the original's memory
std::string RosterName(const GameState &g, int64_t who) {
    std::string out;
    for (int64_t i = 0; i < 0x100; ++i) {
        const uint8_t c = RosterByte(g, who, i);
        if (!c) break;
        out.push_back(static_cast<char>(c));
    }
    return out;
}
// PARITY: GLUE-ADAPTER an address or a record of the original's memory
int WidgetIdx(int64_t k) { return static_cast<int>(k); }
// The cancel button every page ends with: JobsMenuButton(3, 2, 1, GetSystemMessage(0x1b8),
// 0x1f4, 8, 0x88, 0x28), +0x38 = {2, 8}; `hide` stores +0x15 = 0 first.
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
void CancelButton(Battle &bt, int k, bool hide) {
    Hooks &h = *bt.h;
    const uint64_t p = h.NewMenuObject(0xc0);
    const std::string msg = h.SystemMessage(0x1b8);
    h.MenuButton(p, 3, 2, 1, &msg, 0x1f4, 8, 0x88, 0x28);
    if (hide) MemW8(bt, p + 0x15, 0);
    MemW64(bt, p + 0x38, kButtonPad());
    h.WidgetAddItem(k, p);
}
// An item's text freed (JobsMenuListItem +8 -> _FREE, +8 = null).
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
void FreeItemText(Battle &bt, uint64_t it) {
    if (MemU64(bt, it + 8)) {
        bt.h->FreeListMessage(it);
        MemW64(bt, it + 8, 0);
    }
}
// An item row's reset: +4 = -1, +0x10 / +0x14 = -1 (str d0 of all ones).
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
void ItemReset(Battle &bt, uint64_t it) {
    MemW32(bt, it + 4, 0xffffffffu);
    MemW64(bt, it + 0x10, ~0ull);
}
// The item rows' icon: 2 * kind + base, + 1 when disabled.
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
void ItemIcon(Battle &bt, uint64_t it, uint32_t kind, uint32_t base, uint8_t en) {
    MemW32(bt, it + 4, 2 * kind + base);
    if (!en) MemW32(bt, it + 4, 2 * kind + base + 1);
}
}  // namespace

// PARITY: VERIFIED MenuClass::IsPartEquip @ 0x404b38..0x404bd8; emu_btlact
bool MenuIsPartEquip(const GameState &g, int32_t part, int32_t member) {
    if ((RosterU32(g, member, 0x58) >> (static_cast<uint32_t>(part) & 31)) & 1) return false;
    if (static_cast<uint32_t>(part) > 1u) return true;
    const int16_t oh = RosterS16(g, member, 0x4e + (part == 0 ? 2 : 0));
    if (oh == 0) return true;
    const uint32_t f = U16(ItemRec(g, oh) + 0x26);
    if (f & 1) return false;
    if ((RosterByte(g, member, 0x12c) & 2) && (f & 2)) return false;
    return true;
}

// PARITY: VERIFIED MenuClass::IsEquip @ 0x4111bc..0x411564 (jump table 0x319ee7; the
// _sprintf error paths return false); emu_btlact
bool MenuIsEquip(const GameState &g, int32_t item, int32_t part, int32_t member, bool flag) {
    if (static_cast<uint32_t>(item) - 1u >= 0x27fu) return false;  // (id - 0x280) <= -0x280 unsigned
    if (static_cast<uint32_t>(part) >= 5u) return false;
    if (static_cast<uint32_t>(member) >= 0x18u) return false;
    if ((RosterU32(g, member, 0x58) >> part) & 1) return false;
    const auto other_hand = [&]() { return RosterS16(g, member, 0x4e + (part == 0 ? 2 : 0)); };
    if (part <= 1) {
        const int16_t oh = other_hand();
        if (oh != 0) {
            const uint32_t f = U16(ItemRec(g, oh) + 0x26);
            if (f & 1) return false;
            if ((RosterByte(g, member, 0x12c) & 2) && (f & 2)) return false;
        }
    }
    const uint8_t *it = ItemRec(g, item);
    const uint32_t jm = U32(it + 0x5c);
    const auto job_ok = [&]() { return (jm >> (JobRec(g, RosterByte(g, member, 0x34))[0x1c] & 31)) & 2; };
    if (jm && !job_ok()) return false;
    const uint32_t t = it[0x10];
    if (t - 1u > 0x16u) return false;
    if (t <= 14) {  // 0x41136c: the weapons
        if (part > 1) return false;
        const int16_t oh = other_hand();
        const uint32_t f = U16(it + 0x26);
        const bool b4 = RosterByte(g, member, 0x12c) & 4;
        if (f & 1) {  // 0x4113f8: two-handed
            if (flag) {
                if (oh != 0) return false;
            } else if (oh != 0 && !b4 && ItemRec(g, oh)[0x10] != 0x10) {
                return false;
            }
        }
        if (b4) {  // 0x41141c
            if (oh != 0 && flag && static_cast<uint32_t>(ItemRec(g, oh)[0x10]) - 1u <= 0xeu && !(f & 4)) return false;
        } else if (oh != 0 && static_cast<uint32_t>(ItemRec(g, oh)[0x10]) - 1u < 0xfu) {
            return false;
        }
    } else if (t == 15) {
        return false;
    } else if (t == 16) {  // 0x4114a0: the shields
        if (part > 1) return false;
        const int16_t oh = other_hand();
        if (oh != 0 && ItemRec(g, oh)[0x10] == 0x10) return false;
    } else if (t <= 19) {
        if (part != 2) return false;
    } else if (t <= 22) {
        if (part != 3) return false;
    } else if (part != 4) {
        return false;
    }
    if (jm && job_ok()) return true;  // 0x411500
    return (RosterU32(g, member, 0x128) >> ((t - 1u) & 31)) & 1;
}

// PARITY: VERIFIED BattleClass::InitTargetCursor @ 0x396ee4..0x3973c4 (CreateTargetIDList
// real; the widgets / list store / names hooks); emu_btlact
bool InitTargetCursor(Battle &bt, int32_t kind) {
    uint8_t *B = bt.b.data();
    Hooks &h = *bt.h;
    W32(B + 0x7c54, static_cast<uint32_t>(kind));
    W32(B + 0x7c58, static_cast<uint32_t>(kind));
    uint8_t buf[64];
    std::memset(buf, 0xff, sizeof buf);
    const int32_t n = CreateTargetIDList(bt, buf, kind, S32(B + 0x7c50), 0);
    const int32_t rows = std::max(1, n);  // MATH_MAX(1, n)
    const int64_t k = TargetWinIndex(bt);
    const int kw = WidgetIdx(k);
    const uint64_t wp = WinAddr(bt, k);  // x21
    h.WidgetFinalize(kw);
    h.WidgetInitialize(kw);
    h.MenuListRelease(kw);
    h.OpenMenuWindow(kw);  // the window's virtual +0x10 (JobsMenuListControl::Initialize)
    h.ListCreate(wp, n);
    MemW32(bt, wp + 0x18, 1);
    MemW32(bt, wp + 0xa4, static_cast<uint32_t>(rows));
    MemW32(bt, wp + 0xa8, 1);
    MemW32(bt, wp + 8, 5);
    MemW32(bt, wp + 0xb4, 0xe);
    MemWF(bt, wp + 0xd0, 136.0f);  // 0x43080000
    MemWQ(bt, wp + 0x28, 498.0f, 54.0f, 140.0f, 220.0f);  // q0 @ 0x6fbb0
    const float rowh = static_cast<float>(SDiv(0xd8, bt.list_row_adj + 5));
    MemW32(bt, wp + 0xe0, 0x12);
    MemWF(bt, wp + 0xd8, 68.0f);
    MemWF(bt, wp + 0xd4, rowh);
    MemWF(bt, wp + 0xdc, rowh * 0.5f);
    const auto button = [&](int32_t id, int32_t b, int32_t x) {
        const uint64_t p = h.NewMenuObject(0xc0);
        h.MenuButton(p, 0, id, b, nullptr, x, 0xe9, 0x40, 0x28);
        MemW8(bt, p + 0xb5, 1);
        MemW32(bt, p + 0xb0, 0xa0);
        h.WidgetAddItem(kw, p);
    };
    for (int64_t i = 0; i < n; ++i) {
        const uint64_t it = MemU64(bt, wp + 0xc8) + static_cast<uint64_t>(i) * 0x18;
        const int32_t id = i < 16 ? S32(buf + 4 * i) : -1;
        std::string text;
        bool all_button = false;
        if (static_cast<uint32_t>(id) + 6u <= 5u) {
            const uint32_t bit = 1u << (static_cast<uint32_t>(id) + 6u);
            if (bit & 0xa) {  // -5 / -3
                text = h.SystemMessage(0x1c7);
            } else if (bit & 0x14) {  // -4 / -2: the "all" entries
                text = h.SystemMessage(0x1c6);
                all_button = id == -4 ? (B[0x7c50] & 4) != 0 : (B[0x7c50] & 1) != 0;
            } else {  // -6 / -1
                text = h.SystemMessage(0x70);
            }
        } else {
            const int64_t ao = 0x1a8 + static_cast<int64_t>(id) * 0x840;
            const int32_t who = IS32(bt, ao + 0x10);
            text = IS32(bt, ao + 0x14) != 0 ? h.EnemyName(who) : RosterName(*bt.g, who);
        }
        h.SetListMessage(it, text);
        MemW32(bt, it + 0x10, static_cast<uint32_t>(id));
        MemW8(bt, it, 1);
        if (all_button) button(id, 0xa1, (U32(B + 0x7de8) & 4) ? 0x15e : 0x4c);
    }
    h.WidgetAddItem(kw, wp);
    const int32_t x = (B[0x7de8] & 4) ? 0x1a6 : 4;
    const uint32_t kv = U32(B + 0x7c54), f = U32(B + 0x7c50);
    if (kv < 2u) {
        if (f & 4) button(-5, 0xa3, x);
        else if (f & 8) button(-4, 0xa3, x);
    } else if (kv - 4u < 2u) {
        if (f & 1) button(-3, 0xa3, x);
        else if (f & 2) button(-2, 0xa3, x);
    }
    CancelButton(bt, kw, false);
    return true;
}

// PARITY: VERIFIED BattleClass::CheckBattleMenuSkill @ 0x392954..0x392f5c (MenuClass::IsEquip /
// GameClass::IsUseMagic / GetMagicUseLostValue real; the item texts hooks); emu_btlact
void CheckBattleMenuSkill(Battle &bt) {
    uint8_t *B = bt.b.data();
    Hooks &h = *bt.h;
    const GameState &g = *bt.g;
    const int32_t count = S32(B + 0x6fc8);
    if (count >= 1) {
        IZero(bt, 0x79cc, count);
        if (static_cast<uint32_t>(S32(B + 0x6e18)) - 3u < 3u) {  // items / equipment
            for (int64_t i = 0; i < count; ++i) {
                const int32_t kind = S32(B + 0x6e18);
                const int32_t id = IS32(bt, 0x6fcc + 4 * i);
                bool en;
                if (id >= 1) {
                    const int32_t c = ItemCount(g, id);
                    if (kind == 3) {
                        en = c >= 1;
                    } else {
                        const uint8_t *a = PtrAct(bt, U64(B + 0x6e20));
                        en = c >= 1 && MenuIsEquip(g, id, kind != 4, a ? S32(a + 0x10) : 0, true);
                    }
                } else {
                    en = kind != 3 && id == 0;
                }
                if (en) IW8(bt, 0x79cc + i, 1);
            }
        } else {  // spells
            for (int64_t i = 0; i < count; ++i) {
                const int32_t id = IS32(bt, 0x6fcc + 4 * i);
                if (id < 1) continue;
                const uint8_t *mg = MagicRec(bt, id);
                const uint8_t *a = PtrAct(bt, U64(B + 0x6e20));
                if (!a) continue;  // (the original dereferences the menu actor: always set here)
                if (!(a[0xc3] & 0x40)) {  // GameClass::IsUseMagic(member +0x30, id)
                    const int8_t who = static_cast<int8_t>(MB8(MemberMut(bt, U64(a + 8)), 0x30));
                    const int32_t q = (id < 0 ? id + 7 : id) >> 3;
                    if (!((RosterByte(g, who, 0x2b4 + q) >> (id & 7)) & 1)) continue;
                }
                const uint32_t b4 = U32(a + 0xb4);
                if (!(mg[0x10] >= 0x11 && !(b4 & 0x20))) {
                    if ((b4 & 8) && (mg[0x20] & 0x20)) continue;
                    if ((b4 & 0x20) && !(mg[0x20] & 0x40)) continue;
                }
                const int32_t lost = GetMagicUseLostValue(bt, a, mg);
                const uint8_t t = mg[0x18];
                bool en;
                if (static_cast<uint32_t>(t) - 1u < 2u) en = S32(a + 0x38) >= lost;
                else en = t == 0;
                if (en) IW8(bt, 0x79cc + i, 1);
            }
        }
    }
    const int32_t kind = S32(B + 0x6e18);
    const uint8_t *a = PtrAct(bt, U64(B + 0x6e20));
    if (static_cast<uint32_t>(kind) - 4u < 2u) {  // 0x392c6c: window 5's equipment list
        const uint64_t w0 = U64(B + 0x6e50);
        for (int64_t j = 0; j < MemS32(bt, w0 + 0x660); ++j) {
            const uint64_t it = MemU64(bt, w0 + 0x668) + static_cast<uint64_t>(j) * 0x18;
            ItemReset(bt, it);
            const int32_t id = IS32(bt, 0x6fcc + 4 * j);
            MemW8(bt, it, 0);
            if (id >= 1) {
                const uint8_t *rec = ItemData(g, id);
                if (!rec) return;
                h.SetListMessage(it, h.ItemName(id));
                const int32_t id2 = IS32(bt, 0x6fcc + 4 * j);
                MemW32(bt, it + 0x10, static_cast<uint32_t>(id2));
                const uint8_t en = IB8(bt, 0x79cc + j);
                MemW8(bt, it, en);
                MemW32(bt, it + 0x14, static_cast<uint32_t>(ItemCount(g, id2)));
                if (rec[0x10] <= 0x17) ItemIcon(bt, it, rec[0x10], 0x3a, en);
            } else if (id == 0) {
                h.SetListMessage(it, h.SystemMessage(0x71));
                MemW8(bt, it, 1);
            } else {
                FreeItemText(bt, it);
            }
        }
    } else if (kind == 3) {  // 0x392d94: window k + 1's items (a header row first)
        const uint64_t wb = U64(B + 0x6e50) + static_cast<uint64_t>(static_cast<int64_t>(a ? S32(a + 0x478) : 0)) * 0x120;
        if (MemS32(bt, wb + 0x1e0) < 1) return;
        for (int64_t j = 0; j < MemS32(bt, wb + 0x1e0); ++j) {
            const uint64_t it = MemU64(bt, wb + 0x1e8) + static_cast<uint64_t>(j) * 0x18;
            MemW32(bt, it + 4, 0xffffffffu);
            MemW8(bt, it, 0);
            MemW64(bt, it + 0x10, ~0ull);
            const uint8_t head = MemU8(bt, wb + 0x1d8);
            const int32_t cols = MemS32(bt, wb + 0x1c8);
            if (head && j < cols) {
                h.SetListMessage(it, h.SystemMessage(0x1b));
                const int32_t bc = MemS32(bt, wb + 0x1dc);
                MemW8(bt, it, 1);
                MemW32(bt, it + 0x10, static_cast<uint32_t>(bc));
                MemW32(bt, it + 0x14, 0xffffffffu);
                continue;
            }
            const int64_t off = head ? cols : 0;  // w28
            const int64_t io = 0x6fcc - 4 * off + 4 * j;
            const int32_t id = IS32(bt, io);
            if (id >= 1) {
                const uint8_t *rec = ItemData(g, id);
                if (!rec) return;
                h.SetListMessage(it, h.ItemName(id));
                const int32_t id2 = IS32(bt, io);
                MemW32(bt, it + 0x10, static_cast<uint32_t>(id2));
                const uint8_t en = IB8(bt, 0x79cc - off + j);
                MemW8(bt, it, en);
                MemW32(bt, it + 0x14, static_cast<uint32_t>(ItemCount(g, id2)));
                if (rec[0x10] <= 0x17) ItemIcon(bt, it, rec[0x10], 0x3a, en);
            } else {
                FreeItemText(bt, it);
            }
        }
    } else if (kind == 2) {  // 0x392b78: window k + 1's spells
        if (S32(B + 0x6fc8) < 1) return;
        const uint64_t lp = U64(B + 0x6e50) + static_cast<uint64_t>(static_cast<int64_t>(a ? S32(a + 0x478) : 0)) * 0x120 + 0x1e8;
        for (int64_t j = 0; j < S32(B + 0x6fc8); ++j) {
            const uint64_t it = MemU64(bt, lp) + static_cast<uint64_t>(j) * 0x18;
            ItemReset(bt, it);
            const int32_t id = IS32(bt, 0x6fcc + 4 * j);
            MemW8(bt, it, 0);
            if (id >= 1) {
                const uint8_t *mg = MagicRec(bt, id);
                h.SetListMessage(it, h.MagicName(id));
                const uint32_t school = mg[0x10];
                const uint8_t en = IB8(bt, 0x79cc + j);
                MemW8(bt, it, en);
                MemW32(bt, it + 0x10, static_cast<uint32_t>(IS32(bt, 0x6fcc + 4 * j)));
                if (school - 1u <= 2u) ItemIcon(bt, it, school, 0x68, en);
            } else {
                FreeItemText(bt, it);
            }
        }
    }
}

// PARITY: VERIFIED BattleClass::StartBattleMenuEquipChange @ 0x392f60..0x3933a0 (the bool is
// unused; MenuClass::IsPartEquip / IsEquip / CheckBattleMenuSkill real; widgets hooks); emu_btlact
void StartBattleMenuEquipChange(Battle &bt, int32_t hand, bool /*flag*/) {
    uint8_t *B = bt.b.data();
    Hooks &h = *bt.h;
    const GameState &g = *bt.g;
    const uint8_t *a = PtrAct(bt, U64(B + 0x6e20));
    const int32_t who = a ? S32(a + 0x10) : 0;  // x23
    const int32_t mi = static_cast<int8_t>(MB8(a ? MemberMut(bt, U64(a + 8)) : nullptr, 0x30));
    int32_t side;  // w21
    int32_t kind;
    if (MenuIsPartEquip(g, hand, mi)) {
        side = hand;
        kind = hand ? 5 : 4;
    } else if (MenuIsPartEquip(g, 0, mi)) {
        side = 0;
        kind = 4;
    } else if (MenuIsPartEquip(g, 1, mi)) {
        side = 1;
        kind = 5;
    } else {
        side = hand;
        kind = hand ? 5 : 4;
    }
    W32(B + 0x6e18, static_cast<uint32_t>(kind));
    std::memset(B + 0x6fc8, 0xff, 0xa04);
    std::memset(B + 0x79cc, 0, 0x280);
    int32_t n = 0;  // w26
    for (int slot = 0; slot < 0x280; ++slot) {
        const int32_t id = g.item_order[static_cast<size_t>(slot)];
        if (id < 1 || ItemCount(g, id) < 1) continue;
        const uint8_t *a2 = PtrAct(bt, U64(B + 0x6e20));
        if (!MenuIsEquip(g, id, side, a2 ? S32(a2 + 0x10) : 0, true)) continue;
        IW32(bt, 0x6fcc + 4 * static_cast<int64_t>(n), static_cast<uint32_t>(id));
        ++n;
    }
    const int16_t cur = RosterS16(g, who, 0x4e + 2 * static_cast<int64_t>(side));
    if (cur >= 1 && ItemCount(g, static_cast<uint16_t>(cur)) <= 0x62) {  // the "remove" slot
        const int32_t idx = (~n & 1) + n;
        IW32(bt, 0x6fcc + 4 * static_cast<int64_t>(idx), 0);
        n = idx + 1;
    }
    const int32_t c2 = n > 2 ? n : 2;
    W32(B + 0x6fc8, static_cast<uint32_t>(((c2 & 1) << 1) + c2) & ~1u);
    const uint64_t W = U64(B + 0x6e70), w0 = U64(B + 0x6e50);
    const uint64_t wp = w0 + 0x5a0;  // window 5
    h.WidgetFinalize(5);
    h.WidgetInitialize(5);
    h.MenuListRelease(5);
    h.OpenMenuWindow(5);
    const uint64_t el = h.NewMenuObject(0xb8);
    h.MenuEquipList(el, U64(B + 0x6e20), side);
    W64(B + 0x6e68, el);
    MemW32(bt, el + 8, 6);
    h.WidgetAddItem(5, el);
    h.ListCreate(wp, S32(B + 0x6fc8));
    MemW32(bt, wp + 8, 4);
    MemWQ(bt, wp + 0x28, 0.0f, 95.0f, 592.0f, 173.0f);  // q0 @ 0x6f960
    MemWF(bt, wp + 0xd8, 31.0f);
    const int32_t c = S32(B + 0x6fc8);
    MemW8(bt, wp + 0xb0, 0);
    const float rowh = static_cast<float>(SDiv(0xa9, bt.list_row_adj + 4));
    MemWF(bt, wp + 0xd0, 294.0f);
    MemW64(bt, wp + 0xa8, 0x200000002ull);  // +0xa8 / +0xac = 2
    MemW32(bt, wp + 0xe0, 0x11);
    MemW32(bt, wp + 0xa4, static_cast<uint32_t>((c < 0 ? c + 1 : c) >> 1));
    MemW32(bt, wp + 0x18, static_cast<uint32_t>(bt.game_169d0));
    MemWF(bt, wp + 0xd4, rowh);
    MemWF(bt, wp + 0xdc, rowh * 0.5f);
    h.WidgetAddItem(5, wp);
    const float s0 = MemF32(bt, wp + 0xd4);
    const float s2 = static_cast<float>(MemS32(bt, wp + 0xa4));
    const float s1 = s0 * (173.0f / s0);
    const int32_t top = FToI(std::fma(s2, s0, 4.0f));  // fmadd
    const int32_t len = FToI(s1);
    const uint64_t sb = h.NewMenuObject(0xc0);
    h.MenuScrollBar(sb, wp, std::max(0, top), len, 0x25a, 0x67, 0x1a, 0x9d);
    MemW8(bt, sb + 0x15, 0);
    MemW32(bt, sb + 8, 8);
    h.WidgetAddItem(5, sb);
    CancelButton(bt, 5, true);
    MemW64(bt, W + 0x198, U64(B + 0x6e68));  // widget 5 +8
    CheckBattleMenuSkill(bt);
}

// PARITY: VERIFIED BattleClass::StartBattleMenuSkill @ 0x392344..0x392930 (GameClass::
// MakeListToCommand / CheckBattleMenuSkill / StartBattleMenuEquipChange real; widgets / list
// store hooks); emu_btlact
void StartBattleMenuSkill(Battle &bt, bool fresh, bool keep) {
    uint8_t *B = bt.b.data();
    Hooks &h = *bt.h;
    GameState &g = *bt.g;
    const uint8_t *cmd = CmdRec(bt, S32(B + 0x6e28));
    W32(B + 0x6fc4, (U16(cmd + 0x1e) & 4) ? 3 : 2);
    uint64_t sb = 0;  // x22
    bool to_items;
    if (fresh) {
        const uint8_t *a = PtrAct(bt, U64(B + 0x6e20));  // x20
        const int32_t who = a ? S32(a + 0x10) : 0;
        std::memset(B + 0x6fc8, 0xff, 0xa04);
        std::memset(B + 0x79cc, 0, 0x280);
        const int32_t f16 = S16(cmd + 0x1e);
        W32(B + 0x6e14, static_cast<uint32_t>(f16));
        const uint32_t c20 = U32(cmd + 0x20);
        const bool head = (c20 & (static_cast<uint32_t>(f16 & 2) >> 1)) != 0;  // w21
        const bool usable = a && ((U32(a + 0xc0) >> 30) & 1);
        const MemberImage &m = who >= 0 && who < ability::kRosterSize ? g.roster[static_cast<size_t>(who)] : kZeroMember;
        ability::MakeListToCommand(g, m, S32(B + 0x6e28), false, usable);
        int32_t j = 0;  // w10
        int32_t cnt = g.ListCount();
        for (int32_t i = 0; i < cnt; ++i) {
            const int32_t per = S32(B + 0x6fc4);
            const int32_t nxt = per + i;
            if (nxt < cnt && i - SDiv(i, per) * per == 0 && g.ListItem(i) == 0 && g.ListItem(i + 1) == 0 &&
                g.ListItem(i + 2) == 0) {
                i = nxt - 1;  // an empty row
                continue;
            }
            IW32(bt, 0x6fcc + 4 * static_cast<int64_t>(j), static_cast<uint32_t>(g.ListItem(i)));
            ++j;
            cnt = g.ListCount();
        }
        const int32_t per = S32(B + 0x6fc4);
        const int32_t w9 = j < per ? per : j;
        const int32_t q = SDiv(w9, per);
        const int32_t count = static_cast<int32_t>(static_cast<uint32_t>(w9 - q * per + q) * static_cast<uint32_t>(per));
        const int32_t total = count + (head ? per : 0);  // w22
        W32(B + 0x6fc8, static_cast<uint32_t>(count));
        const uint8_t *a1 = PtrAct(bt, U64(B + 0x6e20));
        const int64_t k1 = (a1 ? S32(a1 + 0x478) : 0) + 1;  // x20
        const int kw = WidgetIdx(k1);
        const uint64_t W = U64(B + 0x6e70);
        const uint64_t wp = U64(B + 0x6e50) + static_cast<uint64_t>(k1) * 0x120;  // x23
        h.WidgetFinalize(kw);
        h.WidgetInitialize(kw);
        h.OpenMenuWindow(kw);  // the window's virtual +0x10
        h.ListCreate(wp, total);
        MemW32(bt, wp + 8, 4);
        MemW32(bt, wp + 0x18, static_cast<uint32_t>(bt.game_169d0));
        const int32_t per2 = S32(B + 0x6fc4);
        MemW32(bt, wp + 0xac, 2);
        MemWQ(bt, wp + 0x28, 0.0f, 56.0f, 592.0f, 216.0f);  // q0 @ 0x6f8c0
        MemW32(bt, wp + 0xa8, static_cast<uint32_t>(per2));
        MemWF(bt, wp + 0xd0, static_cast<float>(SDiv(0x24c, per2)));
        MemW32(bt, wp + 0xa4, static_cast<uint32_t>(SDiv(total, per2)));
        MemW8(bt, wp + 0xb0, 0);
        const float rowh = static_cast<float>(SDiv(0xd4, bt.list_row_adj + 5));
        MemW32(bt, wp + 0xe0, 0x11);
        MemWF(bt, wp + 0xd8, 31.0f);
        MemWF(bt, wp + 0xd4, rowh);
        MemWF(bt, wp + 0xdc, rowh * 0.5f);
        if (head) {
            MemW8(bt, wp + 0xb8, 1);
            MemW32(bt, wp + 0xbc, static_cast<uint32_t>(-2));
            h.ListSetScroll(wp, 0.0f, -rowh);
            MemW32(bt, wp + 0xf8, static_cast<uint32_t>(MemS32(bt, wp + 0xa8)));
        } else {
            MemW8(bt, wp + 0xb8, 0);
            MemW32(bt, wp + 0xbc, 0);
        }
        h.WidgetAddItem(kw, wp);
        const float s0 = MemF32(bt, wp + 0xd4);
        const float s2 = static_cast<float>(MemS32(bt, wp + 0xa4));
        const float s1 = s0 * (216.0f / s0);
        const int32_t top = FToI(std::fma(s2, s0, 4.0f));  // fmadd
        const int32_t len = FToI(s1);
        sb = h.NewMenuObject(0xc0);
        h.MenuScrollBar(sb, wp, std::max(0, top), len, 0x25a, 0x40, 0x1a, 0xc8);
        MemW8(bt, sb + 0x15, 0);
        h.WidgetAddItem(kw, sb);
        CancelButton(bt, kw, true);
        MemW64(bt, W + static_cast<uint64_t>(k1) * 0x50 + 8, wp);  // the widget's +8 = the window
        to_items = c20 & 1;
    } else {
        to_items = S32(B + 0x6e18) == 3;
    }
    bool picked = false;  // w20
    if (to_items) {  // 0x392500
        W32(B + 0x6e18, 3);
        const uint8_t *a = PtrAct(bt, U64(B + 0x6e20));
        const uint64_t wp = U64(B + 0x6e50) + static_cast<uint64_t>((a ? S32(a + 0x478) : 0) + 1) * 0x120;
        const bool head = B[0x6e14] & 2;
        MemW8(bt, wp + 0xb8, head ? 1 : 0);
        MemW32(bt, wp + 0xbc, head ? static_cast<uint32_t>(-2) : 0u);
        picked = fresh;
    } else {
        W32(B + 0x6e18, 2);
    }
    CheckBattleMenuSkill(bt);
    if (fresh && B[0x6e2d] && !keep) {  // 0x392810: the remembered entry
        const uint8_t *a = PtrAct(bt, U64(B + 0x6e20));
        const int64_t k = a ? S32(a + 0x478) : 0;
        const uint8_t *m = a ? MemberMut(bt, U64(a + 8)) : nullptr;
        const int16_t want = MS16(m, 0x4a0 + 2 * k);
        if (MB8(m, 0x4a8 + k) == 0 || !picked) {
            const uint64_t wp = U64(B + 0x6e50) + static_cast<uint64_t>(k + 1) * 0x120;
            const int32_t n = MemS32(bt, wp + 0xc0);
            if (n >= 1) {
                const uint64_t lst = MemU64(bt, wp + 0xc8);
                for (uint64_t i = 0; i != static_cast<uint32_t>(n); ++i)
                    if (MemS32(bt, lst + i * 0x18 + 0x10) == want) {
                        h.SetFirstSelectID(static_cast<int32_t>(i));
                        h.MenuWidgetUpdate();
                        break;
                    }
            }
        } else if (static_cast<uint16_t>(MS16(m, 0x4e)) == static_cast<uint16_t>(want)) {
            StartBattleMenuEquipChange(bt, 0, false);
        } else {
            StartBattleMenuEquipChange(bt, static_cast<uint16_t>(MS16(m, 0x50)) == static_cast<uint16_t>(want), false);
        }
    }
    if (sb) h.MenuItemUpdate(sb);
}


// Milestone 55: the menu pages' per-frame logic (SetBtlPlayerCommand, BattleMenuMain,
// BattleMenuSkill, BattleMenuItem, BattleMenuEquipChange, IsMenuQueueSetting, SelectItem,
// MenuClass::Equip). The widgets' result fields (+0x18 busy, +0x40 result, +0x44 button,
// +0x48 item), the list windows (+0xa4 rows, +0xa8 columns, +0xb8 header row, +0xc0 count,
// +0xc8 items, +0xf8 selection) and the equipment list's +0xb0 hand are read and written
// through Battle::mem; MenuWidget::GetItem, the touch panel and GetTouchInfo are Hooks.
namespace {
// GameClass::IsSmallFontUseLanguage @ 0x3d67fc: language 1 / 2.
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
bool SmallFontLanguage(int32_t lang) {
    return static_cast<uint32_t>(lang) < 9u && ((6u >> (static_cast<uint32_t>(lang) & 31)) & 1u);
}
// The NZCV flags fcmp / fccmp leave, for the touch rect test's chain.
struct Nzcv {
    bool n, z, c, v;
};
// PARITY: GLUE-ADAPTER one ARM64 instruction (or its usual sequence) in C++
Nzcv FCmpFlags(float a, float b) {
    if (a != a || b != b) return {false, false, true, true};
    if (a == b) return {false, true, true, false};
    if (a < b) return {true, false, false, false};
    return {false, false, true, false};
}
// PARITY: GLUE-ADAPTER one ARM64 instruction (or its usual sequence) in C++
Nzcv FCCmp(bool cond, float a, float b, uint32_t imm) {
    if (cond) return FCmpFlags(a, b);
    return {(imm & 8) != 0, (imm & 4) != 0, (imm & 2) != 0, (imm & 1) != 0};
}
// PARITY: GLUE-ADAPTER one ARM64 instruction (or its usual sequence) in C++
bool CondPl(const Nzcv &f) { return !f.n; }
// PARITY: GLUE-ADAPTER a bounds-checked store into the original's memory
void Put16(uint8_t *p, uint16_t v) {
    p[0] = static_cast<uint8_t>(v);
    p[1] = static_cast<uint8_t>(v >> 8);
}
// PARITY: GLUE-ADAPTER one ARM64 instruction (or its usual sequence) in C++
bool CondLe(const Nzcv &f) { return f.z || f.n != f.v; }
// PARITY: GLUE-ADAPTER one ARM64 instruction (or its usual sequence) in C++
bool CondGt(const Nzcv &f) { return !f.z && f.n == f.v; }
// The drag's repeat gate the pages share: a fresh tap (+0x14), else while held (+6) every
// fifth frame from the 11th (+8: t * 0xcccccccd + 0xcccccccc < 0x33333333). -1: return.
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
int DragGate(Hooks &h) {
    if (h.TouchByte(0x14)) return 1;
    if (!h.TouchByte(6)) return -1;
    const int32_t t = h.TouchWord(8);
    if (t < 0xb) return -1;
    return static_cast<uint32_t>(t) * 0xcccccccdu + 0xccccccccu < 0x33333333u ? 1 : 0;
}
// A list item address -> its window index for the SetViewEnableItemID hook.
// PARITY: GLUE-ADAPTER an address or a record of the original's memory
int WinIndexOf(const Battle &bt, uint64_t item) {
    return static_cast<int>(static_cast<int64_t>(item - U64(bt.b.data() + 0x6e50)) / 0x120);
}
// The menu actor's command pick (BattleMenuMain 0x394224 / 0x394708): +0x474..+0x4d3
// cleared, +0x6e28 = the command, +0x6e2d = it is the remembered one, StartSelectCommand.
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
void PickCommand(Battle &bt, int64_t off) {
    uint8_t *B = bt.b.data();
    if (uint8_t *a = PtrAct(bt, U64(B + 0x6e20))) std::memset(a + 0x474, 0, 0x60);
    const int32_t cid = IS32(bt, off);
    B[0x6e2d] = 0;
    W32(B + 0x6e28, static_cast<uint32_t>(cid));
    if (B[0x6e2c]) {
        const uint8_t *a = PtrAct(bt, U64(B + 0x6e20));
        const uint8_t *m = a ? MemberMut(bt, U64(a + 8)) : nullptr;
        if (cid == MS16(m, 0x494)) B[0x6e2d] = 1;
    }
    StartSelectCommand(bt, false);
}
// The turn passed on (BattleMenuMain 0x394324 / 0x394410, as BattleMenuExec 0x3864b0): the
// menu closes, the queue's head opens its menu, the actor rejoins the queue.
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
void PassTurn(Battle &bt) {
    uint8_t *B = bt.b.data();
    const uint64_t ap = U64(B + 0x6e20);
    uint8_t *a = PtrAct(bt, ap);
    bt.h->ReserveSE(1);
    EndBattleMenu(bt, false);
    const int32_t head = S32(B + 0x7fe8);
    if (head != S32(B + 0x7fec)) {
        const int64_t eo = 0x7ff0 + 8 * static_cast<int64_t>(head);
        const uint64_t p = IU64(bt, eo);
        IW64(bt, eo, 0);
        W32(B + 0x7fe8, static_cast<uint32_t>(Next13(head)));
        if (uint8_t *q = PtrAct(bt, p))
            if (MenuReady(q, 0x18c0)) StartBattleMenu(bt, q);
    }
    if (a && (a[0xbb] & 2)) {
        W32(a + 0x638, 1);
        SetChrWaitAnim(bt, a);
    }
    AddMenuQueue(bt, ap);
}
// The page's cancel (BattleMenuSkill 0x394a38 / BattleMenuItem 0x394f78): back to page 1.
// (When +0x6e20 is null the original stores through address 0: never reached, the menu
// actor is set while a page runs.)
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
void PageCancel(Battle &bt, bool clear_item) {
    uint8_t *B = bt.b.data();
    bt.h->ReserveSE(1);
    W32(B + 0x6e18, 1);
    uint8_t *a = PtrAct(bt, U64(B + 0x6e20));
    if (clear_item && a) W32(a + 0x4d0, 0);
    if (a) CheckBattleMenuCommand(bt, a);
    W32(B + 0x7dec, U32(B + 0x7dec) & 0xfff0ffffu);
}
// The spell pick (BattleMenuSkill 0x394b90 / 0x394c7c): the entry's id into +0x47c + i * 4,
// +0x4d0 = 1, the target choice from the command (+0x24 bit 3: +0x1c) or the spell (+0x44).
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
void PickSpell(Battle &bt, const uint8_t *cmd, int64_t off) {
    uint8_t *B = bt.b.data();
    const uint8_t *mg = MagicRec(bt, IS32(bt, off));  // GameClass::GetMgcData
    uint8_t *a = PtrAct(bt, U64(B + 0x6e20));
    if (a) {
        ActW32(a, 0x47c + 4 * static_cast<int64_t>(S32(a + 0x478)), static_cast<uint32_t>(IS32(bt, off)));
        W32(a + 0x4d0, 1);
    }
    StartSelectTarget(bt, (cmd[0x24] & 8) ? cmd[0x1c] : mg[0x44]);
}
// The lists' drag step (BattleMenuSkill 0x394dec / BattleMenuItem 0x3952d0): the new
// selection from the column / row moves. header: BattleMenuItem's header-row rule.
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
int32_t DragStep(const Battle &bt, uint64_t item, float dx, float dy, float ax, float ay, int32_t sel, bool header) {
    const int32_t sx = ax > 20.0f ? (dx < 0.0f ? -1 : 1) : 0;
    const int32_t sy = ay > 20.0f ? (dy < 0.0f ? -1 : 1) : 0;
    const int32_t cols = MemS32(bt, item + 0xa8);
    const int32_t col = SubS(sel, MulS(SDiv(sel, cols), cols));
    const int32_t c = Max(0, Min(AddS(col, sx), SubS(cols, 1)));
    const int32_t rows = MemS32(bt, item + 0xa4), cols2 = MemS32(bt, item + 0xa8);
    const int32_t r = Max(0, Min(AddS(SDiv(sel, cols2), sy), SubS(rows, 1)));
    const int32_t cols3 = MemS32(bt, item + 0xa8);
    const int32_t t = AddS(MulS(cols3, r), c);
    if (!header) return t;
    const int32_t z = t < cols3 ? 0 : t;
    return MemU8(bt, item + 0xb8) == 0 ? t : z;
}
}  // namespace

// PARITY: VERIFIED BattleClass::IsMenuQueueSetting @ 0x395cb0..0x395e28 (13 unrolled slots); emu_btlact
bool IsMenuQueueSetting(const Battle &bt, const uint8_t *act) {
    const int32_t id = S32(act + 4);
    for (int i = 0; i < 13; ++i) {
        const uint64_t e = U64(bt.b.data() + 0x7ff0 + 8 * static_cast<size_t>(i));
        if (e && S32(EntryAct(bt, e) + 4) == id) return true;
    }
    return false;
}

// PARITY: VERIFIED BattleClass::SelectItem @ 0x395efc..0x39603c (IsItemSelectForCommand /
// StartSelectTarget / EndBattleMenu real; the BTLACT argument is never read); emu_btlact
bool SelectItem(Battle &bt, int32_t id, bool flag) {
    uint8_t *B = bt.b.data();
    const uint8_t *cmd = CmdRec(bt, S32(B + 0x6e28));
    if (id < 1) return false;
    const uint8_t *it = ItemRec(*bt.g, id);  // GameClass::GetItemData (ids < 0x280 here)
    if (!IsItemSelectForCommand(cmd, it, false)) return false;
    const uint16_t f = U16(cmd + 0x24);
    uint8_t *a = PtrAct(bt, U64(B + 0x6e20));
    const uint8_t *p;
    if (f & 0x100) {  // the item casts its +0x22 spell
        if (a) W32(a + 0x4d0, 3);
        p = MagicRec(bt, U16(it + 0x22)) + 0x44;
    } else if (f & 0x200) {  // its +0x24 spell
        if (a) W32(a + 0x4d0, 4);
        p = MagicRec(bt, U16(it + 0x24)) + 0x44;
    } else {
        if (a) W32(a + 0x4d0, 2);
        p = it + 0x1f;
    }
    uint8_t *a2 = PtrAct(bt, U64(B + 0x6e20));
    const uint8_t kind = *p;
    if (a2) ActW32(a2, 0x47c + 4 * static_cast<int64_t>(S32(a2 + 0x478)), static_cast<uint32_t>(id));
    if (cmd[0x24] & 8) {
        StartSelectTarget(bt, cmd[0x1c]);
    } else if (kind) {
        StartSelectTarget(bt, kind);
    } else if (flag) {
        StartSelectTarget(bt, 5);
    } else {
        EndBattleMenu(bt, true);
    }
    return true;
}

// PARITY: VERIFIED MenuClass::Equip @ 0x404c94..0x404e90 (IsEquip / GameClass::AddItem real;
// the part >= 5 _sprintf path is unreachable after IsEquip); emu_btlact
bool MenuEquip(GameState &g, int32_t item, int32_t part, int32_t member) {
    if (!MenuIsEquip(g, item, part, member, false)) return false;
    if (ItemCount(g, item) == 0) return false;
    // (IsEquip passed: 0 <= member < 24, 0 <= part < 5, 1 <= item < 0x280)
    uint8_t *m = g.roster[static_cast<size_t>(member)].data();
    if (static_cast<uint32_t>(part) <= 1u) {
        const uint32_t f = U16(ItemRec(g, item) + 0x26);
        if ((f & 1) || ((m[0x12c] & 2) && (f & 2))) {  // 0x404d38: the other hand is freed
            const int64_t other = part == 0 ? 1 : 0;
            const int16_t oh = S16(m + 0x4e + 2 * other);
            if (oh != 0) {
                if (AddItem(g, oh, 1) != 0) {
                    g.menu_bag_full = 1;
                    return false;
                }
                Put16(m + 0x4e + 2 * other, 0);
            }
        }
    }
    AddItem(g, item, -1);
    uint8_t *slot = m + 0x4e + 2 * static_cast<int64_t>(part);
    if (U16(slot) != 0) {  // 0x404dd0: the old item back into the bag
        if (AddItem(g, S16(slot), 1) != 0) {
            g.menu_bag_full = 1;
            AddItem(g, item, 1);
            return false;
        }
        Put16(slot, 0);
    }
    Put16(slot, static_cast<uint16_t>(item));
    return true;
}

// PARITY: VERIFIED BattleClass::SetBtlPlayerCommand @ 0x393e9c..0x3940e4 (the widgets / list
// store hooks; the window rect q0 @ 0x6fbb0); emu_btlact
void SetBtlPlayerCommand(Battle &bt) {
    uint8_t *B = bt.b.data();
    Hooks &h = *bt.h;
    if (!B[0x6e0d] || !U64(B + 0x6e20)) return;
    const uint64_t wp = U64(B + 0x6e50);  // window 0
    h.WidgetFinalize(0);
    h.WidgetInitialize(0);
    h.OpenMenuWindow(0);  // the window's virtual +0x10
    h.ListCreate(wp, S32(B + 0x6e80));
    MemW32(bt, wp + 8, 3);
    const int32_t rowi = SDiv(0xd8, bt.list_row_adj + 5);
    MemWQ(bt, wp + 0x28, 498.0f, 54.0f, 140.0f, 220.0f);  // q0 @ 0x6fbb0
    MemW32(bt, wp + 0xa4, U32(B + 0x6e80));
    MemW32(bt, wp + 0xa8, 1);
    const float rowh = static_cast<float>(rowi);
    MemWF(bt, wp + 0xd0, 136.0f);  // 0x43080000
    MemWF(bt, wp + 0xd8, 68.0f);   // 0x42880000
    MemW32(bt, wp + 0xe0, 0x12);
    MemWF(bt, wp + 0xd4, rowh);
    MemWF(bt, wp + 0xdc, rowh * 0.5f);
    if (SmallFontLanguage(bt.language)) MemW32(bt, wp + 0xb4, 0xe);
    for (int64_t i = 0; i < static_cast<int64_t>(S32(B + 0x6e80)); ++i) {
        const uint64_t it = MemU64(bt, wp + 0xc8) + static_cast<uint64_t>(i) * 0x18;
        h.SetListMessage(it, h.CommandName(IS32(bt, 0x6e84 + 4 * i)));
    }
    h.WidgetAddItem(0, wp);
    {  // the actor's name button (the MEMBER_STATUS +0 name)
        const uint64_t p = h.NewMenuObject(0xc0);
        const uint8_t *a = PtrAct(bt, U64(B + 0x6e20));
        const uint8_t *m = a ? MemberMut(bt, U64(a + 8)) : nullptr;
        std::string name;
        for (int64_t i = 0; m && i < static_cast<int64_t>(ability::kMemberSize) && m[i]; ++i)
            name.push_back(static_cast<char>(m[i]));
        h.MenuButton(p, 3, 7, -1, &name, 0x1f4, 8, 0x88, 0x28);
        h.WidgetAddItem(0, p);
    }
    const uint64_t l = h.NewMenuObject(0xb0);
    h.MenuMoveButton(l, 0, -1, 0x1f6, 0x1c, 0x11);
    const uint64_t r = h.NewMenuObject(0xb0);
    h.MenuMoveButton(r, 1, -1, 0x27a, 0x1c, 0x14);
    W64(B + 0x6e58, l);
    W64(B + 0x6e60, r);
    MemW8(bt, l + 0x14, 0);
    MemW8(bt, l + 0xd, 0);
    h.WidgetAddItem(0, l);
    const uint64_t r2 = U64(B + 0x6e60);
    MemW8(bt, r2 + 0x14, 0);
    MemW8(bt, r2 + 0xd, 0);
    h.WidgetAddItem(0, r2);
}

// PARITY: VERIFIED BattleClass::BattleMenuMain @ 0x39410c..0x3949d4 (StartSelectCommand /
// EndBattleMenu / StartBattleMenu / SetChrWaitAnim / AddMenuQueue / IsMenuQueueSetting real;
// widgets / touch panel / sound hooks); emu_btlact
void BattleMenuMain(Battle &bt) {
    uint8_t *B = bt.b.data();
    Hooks &h = *bt.h;
    const uint64_t W = U64(B + 0x6e70);  // widget 0
    if (B[0x6e34] && S32(B + 0x7fe8) != S32(B + 0x7fec)) {  // the pass buttons: shown when the head can open
        const uint64_t p = IU64(bt, 0x7ff0 + 8 * static_cast<int64_t>(S32(B + 0x7fe8)));
        uint8_t v = 0;
        if (p) {
            const uint8_t *q = EntryAct(bt, p);
            if (!(U16(q + 0xb4) & 0x18c0) && !(q[0xb8] & 2) && S32(q + 0x1b0) <= 0) v = (q[0xbe] >> 3) & 1;
        }
        MemW8(bt, U64(B + 0x6e58) + 0xd, v);
        MemW8(bt, U64(B + 0x6e60) + 0xd, v);
    }
    h.TargetWidgetUpdate(0);
    const int32_t res = MemS32(bt, W + 0x40);
    if (MemU8(bt, W + 0x18) || res == 1) {
        if (res != 1) return;
        const int32_t btn = MemS32(bt, W + 0x44);
        if (btn == 7) {  // 0x3943f8: pass the turn
            if (B[0x6e34] && S32(B + 0x7fe8) != S32(B + 0x7fec)) PassTurn(bt);
        } else if (btn == 3) {  // a command
            const int64_t off = 0x6e84 + 4 * static_cast<int64_t>(MemS32(bt, W + 0x48));
            W32(B + 0x6e30, 2);
            if (IB8(bt, 0x6f84 + static_cast<int64_t>(IS32(bt, off)))) PickCommand(bt, off);
        }
        h.ResetSelectState(0);
        return;
    }
    if (!B[0x6e78] && !B[0x6e7a]) {  // 0x39428c: the drag
        if (!B[0x6e79]) return;
        if (!(h.CalcMoveLength() > 24.0f)) return;
        const uint64_t item = h.WidgetGetItem(0, 3);
        float dx = 0.0f, dy = 0.0f;
        h.CalcMovePosition(&dx, &dy);
        const float ax = AbsF(dx), ay = AbsF(dy);
        const int ok = DragGate(h);
        if (ok < 0 || !item || !ok) return;
        if (ax > 20.0f && ax > ay) {  // sideways: pass the turn
            if (!B[0x6e34] || S32(B + 0x7fe8) == S32(B + 0x7fec)) return;
            PassTurn(bt);
            h.ClearTouchByte(0x14);
            return;
        }
        if (!(ay > 20.0f) || !(ay > ax)) return;
        const int32_t step = dy < 0.0f ? -1 : 1;
        const int32_t sel = MemS32(bt, item + 0xf8);
        if (sel < 0) return;
        const int32_t cnt = MemS32(bt, item + 0xc0);
        if (sel >= cnt) return;
        const int32_t nv = Max(0, Min(AddS(sel, step), SubS(cnt, 1)));
        if (sel == nv) return;
        MemW32(bt, item + 0xf8, static_cast<uint32_t>(nv));
        h.ReserveSE(1);
        h.ResetSelectState(0);
        h.SetViewEnableItemID(WinIndexOf(bt, item), nv);
        h.ClearTouchByte(0x14);
        return;
    }
    // 0x394508: a tap. On a party member's sprite whose turn is queued, that member's menu opens.
    if (B[0x6e7a] && B[0x6e34] && S32(B + 0x7fe8) != S32(B + 0x7fec)) {
        float sx = 0.0f, sy = 0.0f;
        h.TouchStartPosition(&sx, &sy);
        const int32_t n = bt.party_slots;
        if (n >= 1) {
            bool other = false;
            const uint32_t f7de8 = U32(B + 0x7de8);
            for (int32_t k = n - 1; k >= 0; --k) {
                const int64_t ao = 0x1a8 + static_cast<int64_t>(static_cast<uint32_t>(k)) * 0x840;
                if (!IB8(bt, ao)) continue;
                const uint64_t ob = IU64(bt, ao + 0x648);
                if (!MemU8(bt, ob + 0x8e)) continue;
                const int32_t x = FToI(MemF32(bt, ob + 0xb8) + MemF32(bt, ob + 0xc4));
                const int32_t w = FToI(MemF32(bt, ob + 0xb0) + 40.0f);
                const int32_t hh = FToI(MemF32(bt, ob + 0xb4) + 0.0f);
                const int32_t y = FToI(MemF32(bt, ob + 0xbc) + MemF32(bt, ob + 0xc8));
                const int32_t cx = (f7de8 & 4) ? SubS(0x1ea, x) : x;
                const int32_t left = SubS(cx, (w + (w < 0 ? 1 : 0)) >> 1);
                const int32_t top = SubS(y, (hh + (hh < 0 ? 1 : 0)) >> 1);
                const int32_t right = AddS(left, w), bottom = AddS(top, hh);
                Nzcv f = FCmpFlags(sx, static_cast<float>(left));
                f = FCCmp(CondPl(f), sx, static_cast<float>(right), 0);
                f = FCCmp(CondLe(f), sy, static_cast<float>(top), 8);
                f = FCCmp(CondPl(f), sy, static_cast<float>(bottom), 0);
                if (CondGt(f)) continue;
                uint8_t *t = B + ao;
                if (!IsMenuQueueSetting(bt, t)) {
                    other = true;
                    continue;
                }
                // 0x394858: the touched member's turn comes first; the queue is rebuilt without it.
                const uint64_t ap = U64(B + 0x6e20);
                uint8_t *a = PtrAct(bt, ap);
                h.ReserveSE(1);
                EndBattleMenu(bt, false);
                int32_t cnt = 0;
                int32_t head = S32(B + 0x7fe8);
                const int32_t tail = S32(B + 0x7fec);
                const int32_t id = S32(t + 4);
                for (int i = 13; i > 0; --i) {
                    if (head == tail) break;
                    const int64_t eo = 0x7ff0 + 8 * static_cast<int64_t>(head);
                    head = Next13(head);
                    const uint64_t e = IU64(bt, eo);
                    IW64(bt, eo, 0);
                    W32(B + 0x7fe8, static_cast<uint32_t>(head));
                    if (!e) break;
                    if (S32(EntryAct(bt, e) + 4) != id) {
                        IW64(bt, 0x80c8 + 8 * static_cast<int64_t>(cnt), e);
                        ++cnt;
                    }
                }
                for (int32_t i = 0; i < cnt; ++i) AddMenuQueue(bt, IU64(bt, 0x80c8 + 8 * static_cast<int64_t>(i)));
                if (MenuReady(t, 0x18c0)) StartBattleMenu(bt, t);
                if (a && (a[0xbb] & 2)) {
                    W32(a + 0x638, 1);
                    SetChrWaitAnim(bt, a);
                }
                AddMenuQueue(bt, ap);
                return;
            }
            if (other) return;
        }
    }
    // 0x394648: a tap on the list
    const uint64_t item = h.WidgetGetItem(0, 3);
    if (!item) return;
    h.StartTouchRectCheck();
    h.SetTouchRect(0.0f, 38.0f, 498.0f, 346.0f, 10000);
    h.SetTouchRect(498.0f, 274.0f, 142.0f, 110.0f, 10000);
    h.HitStartTouchRectID();  // (the result is not used)
    if (!B[0x6e7a]) return;
    const int32_t sel = MemS32(bt, item + 0xf8);
    if (sel < 0 || sel > MemS32(bt, item + 0xc0)) return;
    const int64_t off = 0x6e84 + 4 * static_cast<int64_t>(sel);
    W32(B + 0x6e30, 2);
    if (!IB8(bt, 0x6f84 + static_cast<int64_t>(IS32(bt, off)))) return;
    PickCommand(bt, off);
    h.ReserveSE(1);
    h.ResetSelectState(0);
}

// PARITY: VERIFIED BattleClass::BattleMenuSkill @ 0x3949d8..0x394f30 (CheckBattleMenuSkill /
// CheckBattleMenuCommand / StartSelectTarget real; widgets / touch panel / sound hooks); emu_btlact
void BattleMenuSkill(Battle &bt) {
    uint8_t *B = bt.b.data();
    Hooks &h = *bt.h;
    const uint8_t *cmd = CmdRec(bt, S32(B + 0x6e28));
    if (h.KeyTrigger(0x400000)) {
        PageCancel(bt, false);
        return;
    }
    CheckBattleMenuSkill(bt);
    const uint8_t *a0 = PtrAct(bt, U64(B + 0x6e20));
    const int64_t k = (a0 ? S32(a0 + 0x478) : 0) + 1;
    const uint64_t W = U64(B + 0x6e70) + static_cast<uint64_t>(k) * 0x50;
    h.TargetWidgetUpdate(static_cast<int>(k));
    const int32_t res = MemS32(bt, W + 0x40);
    if (MemU8(bt, W + 0x18) || res == 1) {
        if (res != 1) return;
        const int32_t btn = MemS32(bt, W + 0x44);
        if (btn == 2) {
            PageCancel(bt, false);
        } else if (btn == 4) {
            W32(B + 0x6e30, 2);
            const int64_t i = MemS32(bt, W + 0x48);
            const int64_t off = 0x6fcc + 4 * i;
            if (IS32(bt, off) >= 1 && IB8(bt, 0x79cc + i)) PickSpell(bt, cmd, off);
        }
        h.ResetSelectState(static_cast<int>(k));
        return;
    }
    if (B[0x6e78] | B[0x6e7a]) {  // 0x394bd8: a tap on the list
        const uint64_t item = h.WidgetGetItem(static_cast<int>(k), 4);
        if (!item) return;
        h.StartTouchRectCheck();
        h.SetTouchRect(0.0f, 0.0f, 640.0f, 384.0f, 10000);
        h.HitStartTouchRectID();
        if (!h.TouchByte(0x10) || !B[0x6e7a]) return;
        const int32_t sel = MemS32(bt, item + 0xf8);
        if (sel < 0 || sel > MemS32(bt, item + 0xc0)) return;
        const int64_t off = 0x6fcc + 4 * static_cast<int64_t>(sel);
        W32(B + 0x6e30, 2);
        if (IS32(bt, off) < 1 || !IB8(bt, 0x79cc + sel)) return;
        PickSpell(bt, cmd, off);
        h.ReserveSE(1);
        h.ResetSelectState(static_cast<int>(k));
        return;
    }
    if (!B[0x6e79]) return;  // 0x394d7c: the drag
    if (!(h.CalcMoveLength() > 24.0f)) return;
    const uint64_t item = h.WidgetGetItem(static_cast<int>(k), 4);
    float dx = 0.0f, dy = 0.0f;
    h.CalcMovePosition(&dx, &dy);
    const float ax = AbsF(dx), ay = AbsF(dy);
    const int ok = DragGate(h);
    if (ok < 0 || !item || !ok) return;
    const int32_t sel = MemS32(bt, item + 0xf8);
    if (sel < 0 || sel >= MemS32(bt, item + 0xc0)) return;
    const int32_t nv = DragStep(bt, item, dx, dy, ax, ay, sel, false);
    if (sel == nv || nv < 0 || nv >= MemS32(bt, item + 0xc0)) return;
    MemW32(bt, item + 0xf8, static_cast<uint32_t>(nv));
    h.ReserveSE(1);
    h.ResetSelectState(static_cast<int>(k));
    h.SetViewEnableItemID(WinIndexOf(bt, item), nv);
    h.ClearTouchByte(0x14);
}

// PARITY: VERIFIED BattleClass::BattleMenuItem @ 0x394f34..0x3954b8 (CheckBattleMenuSkill /
// CheckBattleMenuCommand / StartBattleMenuEquipChange / SelectItem real; widgets / touch panel /
// sound hooks); emu_btlact
void BattleMenuItem(Battle &bt) {
    uint8_t *B = bt.b.data();
    Hooks &h = *bt.h;
    if (h.KeyTrigger(0x400000)) {
        PageCancel(bt, true);
        return;
    }
    CheckBattleMenuSkill(bt);
    const auto hand_page = [&]() {  // the "equipment" row: the member's +0x33 hand
        const uint8_t *a = PtrAct(bt, U64(B + 0x6e20));
        const uint8_t *m = a ? MemberMut(bt, U64(a + 8)) : nullptr;
        StartBattleMenuEquipChange(bt, MB8(m, 0x33), false);
    };
    const uint8_t *a0 = PtrAct(bt, U64(B + 0x6e20));
    const int64_t k = (a0 ? S32(a0 + 0x478) : 0) + 1;
    const uint64_t W = U64(B + 0x6e70) + static_cast<uint64_t>(k) * 0x50;
    h.TargetWidgetUpdate(static_cast<int>(k));
    const int32_t res = MemS32(bt, W + 0x40);
    if (MemU8(bt, W + 0x18) || res == 1) {
        if (res != 1) return;
        const int32_t btn = MemS32(bt, W + 0x44);
        if (btn == 2) {
            PageCancel(bt, true);
        } else if (btn == 4) {  // 0x395094
            const uint8_t *a = PtrAct(bt, U64(B + 0x6e20));
            const int64_t k2 = (a ? S32(a + 0x478) : 0) + 1;
            const int64_t i = MemS32(bt, W + 0x48);
            const uint64_t wp = U64(B + 0x6e50) + static_cast<uint64_t>(k2) * 0x120;
            if (MemS32(bt, MemU64(bt, wp + 0xc8) + static_cast<uint64_t>(i) * 0x18 + 0x10) == -2) {
                hand_page();
            } else {
                const int64_t x = i - (MemU8(bt, wp + 0xb8) ? MemS32(bt, wp + 0xa8) : 0);
                if (IB8(bt, 0x79cc + x)) SelectItem(bt, IS32(bt, 0x6fcc + 4 * x), false);
            }
        }
        h.ResetSelectState(static_cast<int>(k));
        return;
    }
    if (B[0x6e78] | B[0x6e7a]) {  // 0x395100: a tap on the list
        const uint64_t item = h.WidgetGetItem(static_cast<int>(k), 4);
        if (!item) return;
        h.StartTouchRectCheck();
        h.SetTouchRect(0.0f, 0.0f, 640.0f, 384.0f, 10000);
        h.HitStartTouchRectID();
        if (!h.TouchByte(0x10) || !B[0x6e7a]) return;
        const int32_t sel = MemS32(bt, item + 0xf8);
        if (sel < 0 || sel > MemS32(bt, item + 0xc0)) return;
        if (MemS32(bt, MemU64(bt, item + 0xc8) + static_cast<uint64_t>(static_cast<uint32_t>(sel)) * 0x18 + 0x10) == -2) {
            hand_page();
            return;
        }
        const int64_t x = MemU8(bt, item + 0xb8) ? SubS(sel, MemS32(bt, item + 0xa8)) : sel;
        if (!IB8(bt, 0x79cc + x)) return;
        if (SelectItem(bt, IS32(bt, 0x6fcc + 4 * x), false)) h.ReserveSE(1);
        h.ResetSelectState(static_cast<int>(k));
        return;
    }
    if (!B[0x6e79]) return;  // 0x395260: the drag
    if (!(h.CalcMoveLength() > 24.0f)) return;
    const uint64_t item = h.WidgetGetItem(static_cast<int>(k), 4);
    float dx = 0.0f, dy = 0.0f;
    h.CalcMovePosition(&dx, &dy);
    const float ax = AbsF(dx), ay = AbsF(dy);
    const int ok = DragGate(h);
    if (ok < 0 || !item || !ok) return;
    const int32_t sel = MemS32(bt, item + 0xf8);
    if (sel < 0 || sel >= MemS32(bt, item + 0xc0)) return;
    const int32_t nv = DragStep(bt, item, dx, dy, ax, ay, sel, true);
    if (sel == nv || nv < 0 || nv >= MemS32(bt, item + 0xc0)) return;
    MemW32(bt, item + 0xf8, static_cast<uint32_t>(nv));
    h.ReserveSE(1);
    h.ResetSelectState(static_cast<int>(k));
    h.SetViewEnableItemID(WinIndexOf(bt, item), nv);
    h.ClearTouchByte(0x14);
}

// PARITY: VERIFIED BattleClass::BattleMenuEquipChange @ 0x3954bc..0x3959a4 (StartBattleMenuSkill /
// CheckBattleMenuSkill / StartBattleMenuEquipChange / SelectItem / MenuClass::Equip / AddItem /
// GameClass::SetMemberEquipStatus / SetMemberStatus / SetBtlEquipParam / SetBtlPlayerAbility /
// CheckBattleMenuCommand real; widgets / touch panel / sound hooks); emu_btlact
void BattleMenuEquipChange(Battle &bt) {
    uint8_t *B = bt.b.data();
    Hooks &h = *bt.h;
    GameState &g = *bt.g;
    if (h.KeyTrigger(0x400000)) {
        h.ReserveSE(1);
        StartBattleMenuSkill(bt, true, true);
        CheckBattleMenuSkill(bt);
        return;
    }
    CheckBattleMenuSkill(bt);
    const uint64_t W = U64(B + 0x6e70) + 0x190;  // widget 5
    h.TargetWidgetUpdate(5);
    const int32_t res = MemS32(bt, W + 0x40);
    const auto equipped_hand = [&]() {  // SelectItem's pick marks the entry (+0x48c + i)
        if (uint8_t *a = PtrAct(bt, U64(B + 0x6e20))) ActW8(a, 0x48c + static_cast<int64_t>(S32(a + 0x478)), 1);
    };
    if (MemU8(bt, W + 0x18) || res == 1) {
        if (res != 1) return;
        const int32_t btn = MemS32(bt, W + 0x44);
        if (btn == 2) {
            StartBattleMenuSkill(bt, true, true);
            CheckBattleMenuSkill(bt);
        } else if (btn == 6) {  // 0x3956d4: the hand's own buttons
            const int32_t hand = MemS32(bt, U64(B + 0x6e68) + 0xb0);
            const int32_t it = MemS32(bt, W + 0x48);
            if (it == 1) {
                const uint8_t *a = PtrAct(bt, U64(B + 0x6e20));
                if (SelectItem(bt, a ? ActS32(a, 0x164 + 4 * static_cast<int64_t>(hand)) : 0, true)) equipped_hand();
            } else if (it == 0) {
                StartBattleMenuEquipChange(bt, hand, false);
            }
        } else if (btn == 4) {  // 0x395588: equip the entry
            uint8_t *a = PtrAct(bt, U64(B + 0x6e20));
            const int32_t who = a ? S32(a + 0x10) : 0;
            const int32_t hand = MemS32(bt, U64(B + 0x6e68) + 0xb0);
            if (!((RosterU32(g, who, 0x58) >> (static_cast<uint32_t>(hand) & 31)) & 1)) {
                const int32_t id = IS32(bt, 0x6fcc + 4 * static_cast<int64_t>(MemS32(bt, W + 0x48)));
                bool ok = false;
                if (id == 0) {  // 0x39582c: take the hand's item off
                    const int64_t o = static_cast<int64_t>(who) * static_cast<int64_t>(ability::kMemberSize) + 0x4e +
                                      2 * static_cast<int64_t>(hand);
                    const auto at = [&](int64_t q) -> uint8_t * {
                        if (q < 0 || q >= static_cast<int64_t>(ability::kRosterSize * ability::kMemberSize)) return nullptr;
                        return g.roster[static_cast<size_t>(q / static_cast<int64_t>(ability::kMemberSize))].data() +
                               q % static_cast<int64_t>(ability::kMemberSize);
                    };
                    const int16_t cur = RosterS16(g, 0, o);
                    if (AddItem(g, cur, 1) == 0) {
                        if (uint8_t *p0 = at(o)) *p0 = 0;
                        if (uint8_t *p1 = at(o + 1)) *p1 = 0;
                        ok = true;
                    }
                } else if (id >= 1) {
                    ok = MenuEquip(g, id, hand, who);
                }
                if (ok) {  // 0x395854: the member's stats and the battle copies
                    const uint8_t *a1 = PtrAct(bt, U64(B + 0x6e20));
                    const int32_t w1 = a1 ? S32(a1 + 0x10) : 0;
                    if (w1 >= 0 && w1 < ability::kRosterSize) ability::SetMemberEquipStatus(g, g.roster[static_cast<size_t>(w1)]);
                    if (uint8_t *a2 = PtrAct(bt, U64(B + 0x6e20))) SetMemberStatus(bt, a2, S32(a2 + 0x10));
                    if (uint8_t *a3 = PtrAct(bt, U64(B + 0x6e20))) SetBtlEquipParam(bt, a3);
                    if (uint8_t *a4 = PtrAct(bt, U64(B + 0x6e20))) SetBtlPlayerAbility(g, h, a4);
                    if (uint8_t *a5 = PtrAct(bt, U64(B + 0x6e20))) CheckBattleMenuCommand(bt, a5);
                    StartBattleMenuSkill(bt, true, false);
                    CheckBattleMenuSkill(bt);
                    const uint64_t item = h.WidgetGetItem(5, 4);
                    if (!item) {
                        StartBattleMenuEquipChange(bt, hand, false);
                    } else {
                        const float vx = MemF32(bt, item + 0x50), vy = MemF32(bt, item + 0x54);  // vector2::operator=
                        StartBattleMenuEquipChange(bt, hand, false);
                        h.ListSetScroll(item, vx, vy);  // the list's virtual +0x70 SetScrollPosition
                        if (const uint64_t sb = h.WidgetGetItem(5, 8)) h.MenuItemUpdate(sb);  // its virtual +0x58
                    }
                }
            }
        }
        h.ResetSelectState(5);
        return;
    }
    if (B[0x6e78] | B[0x6e7a]) {  // 0x39560c: a tap
        if (!U64(B + 0x6e68)) return;
        h.StartTouchRectCheck();
        h.SetTouchRect(0.0f, 0.0f, 640.0f, 384.0f, 10000);
        h.HitStartTouchRectID();
        if (!h.TouchByte(0x10) || !B[0x6e7a]) return;
        const uint32_t hand = static_cast<uint32_t>(MemS32(bt, U64(B + 0x6e68) + 0xb0));
        if (hand > 1u) return;
        const uint8_t *a = PtrAct(bt, U64(B + 0x6e20));
        if (SelectItem(bt, a ? ActS32(a, 0x164 + 4 * static_cast<int64_t>(hand)) : 0, true)) {
            equipped_hand();
            h.ReserveSE(1);
        }
        h.ResetSelectState(5);
        return;
    }
    if (!B[0x6e79]) return;  // 0x3956fc: the drag switches the hand
    if (!(h.CalcMoveLength() > 24.0f)) return;
    const uint64_t item = h.WidgetGetItem(5, 4);
    float dx = 0.0f, dy = 0.0f;
    h.CalcMovePosition(&dx, &dy);
    const float ax = AbsF(dx), ay = AbsF(dy);
    const int ok = DragGate(h);
    if (ok < 0 || !item || !ok) return;
    if (!(ax > 20.0f) || !(ax > ay)) return;
    const uint64_t el = U64(B + 0x6e68);
    const int32_t step = dx < 0.0f ? -1 : 1;
    const int32_t nv = Max(0, Min(AddS(MemS32(bt, el + 0xb0), step), 1));
    const uint64_t el2 = U64(B + 0x6e68);
    if (MemS32(bt, el2 + 0xb0) == nv) return;
    MemW32(bt, el2 + 0xb0, static_cast<uint32_t>(nv));
    StartBattleMenuEquipChange(bt, nv, false);
    h.ReserveSE(1);
    h.ResetSelectState(5);
    h.ClearTouchByte(0x14);
}


// ---------------------------------------------------------------------------
// Milestone 56: the battle setup chain (InitBtl and its callees), CheckEnemyPosition and
// CalcBattleFieldParam.

namespace {
// The party's average of the s32 at BTLACT +off over the present actors of the first
// `party_slots` slots (the vectorised pair loops of InitBtlStatus / SetStartATB /
// InitBaseTimer): sum / count, the raw sum (0) when no actor is present, 0 for no slots.
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlinit
int32_t PartyAverage(Battle &bt, size_t off) {
    const int32_t slots = bt.party_slots;
    if (slots < 1) return 0;
    int32_t sum = 0, cnt = 0;
    for (int32_t i = 0; i < slots; ++i) {
        const uint8_t *a = bt.Act(i);
        if (!a[0]) continue;
        sum = AddS(sum, S32(a + off));
        ++cnt;
    }
    return cnt >= 1 ? SDiv(sum, cnt) : sum;
}
// MEMBER_STATUS +off through a party actor's +0x8 pointer (0 when it is not a roster entry).
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
int32_t ActMemberS32(Battle &bt, const uint8_t *a, size_t off) {
    const MemberImage *m = bt.h->Member(U64(a + 8));
    return m ? S32(m->data() + off) : 0;
}
// The InitBtlStatus surprise check (0x399e30..0x399f1c): each present party actor whose
// MEMBER_STATUS +off is >= 1 draws Rand(100); a roll under it clears `bit` of +0x7de8.
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlinit
void SurpriseCancel(Battle &bt, size_t off, uint32_t bit) {
    uint8_t *B = bt.b.data();
    for (int32_t i = 0; i < bt.party_slots; ++i) {
        const uint8_t *a = bt.Act(i);
        if (!a[0]) continue;
        if (ActMemberS32(bt, a, off) < 1) continue;
        const int32_t r = bt.h->Rand(100);
        if (r < ActMemberS32(bt, a, off)) {
            W32(B + 0x7de8, U32(B + 0x7de8) & ~bit);
            return;
        }
    }
}
// The +0x508 + 32 * (+0x608) record cleared and the +0x608 count stepped down; at <= 0 the
// action flags +0x504 / +0x506 drop (+0x506 also takes one off BattleClass+0x6ce8).
// AppearBtlCharacter @ 0x39a000..0x39a048 (party) / 0x39a204..0x39a250 (enemies).
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlinit
void AppearPopAction(Battle &bt, uint8_t *a) {
    const int32_t idx = S32(a + 0x608);
    const int64_t rec = 0x508 + 32 * static_cast<int64_t>(idx);
    // (the record sits inside the 0x840-byte actor for every index the game stores)
    if (rec >= 0 && rec + 32 <= static_cast<int64_t>(kActSize)) std::memset(a + rec, 0, 32);
    W32(a + 0x608, static_cast<uint32_t>(SubS(idx, 1)));
    if (idx > 0) return;
    const uint8_t f = a[0x506];
    a[0x504] = 0;
    if (!f) return;
    a[0x506] = 0;
    uint8_t *B = bt.b.data();
    W32(B + 0x6ce8, static_cast<uint32_t>(SubS(S32(B + 0x6ce8), 1)));
}
}  // namespace

// PARITY: VERIFIED BattleClass::InitBtlPlayerParam @ 0x399798..0x399a44 (FieldClass::SetPartyMember a hook); emu_btlinit
void InitBtlPlayerParam(Battle &bt) {
    uint8_t *B = bt.b.data();
    W32(B + 0x7dfc, 0);
    for (int32_t i = 0; i < bt.party_slots; ++i) InitAct(bt, bt.Act(i));
    const uint64_t guest = U64(B + 0x8bb8);
    // An entry of the guest list: guest[k] -> {s32 member, s32 the actor's +0x18}.
    const auto entry = [&bt](uint64_t list, int32_t k) -> uint8_t * {
        const uint8_t *p = bt.Mem(list + 8 * static_cast<uint64_t>(k), 8);
        return p ? bt.Mem(U64(p), 8) : nullptr;
    };
    const auto ent_id = [](const uint8_t *e) { return e ? S32(e) : 0; };
    if (!guest) {
        for (int32_t i = 0; i < bt.party_slots; ++i) {
            const int32_t id = ability::PartySlot(*bt.g, i);
            if (id == -1) continue;
            SetBtlPlayerParam(bt, bt.Act(i), id);
            W32(B + 0x7dfc, Add(S32(B + 0x7dfc), 1));
        }
        return;
    }
    if (bt.party_slots < 1) return;
    // Pass 1 (0x399824..0x3998f4): a guest already in the party takes its own slot.
    for (int32_t k = 0; k < bt.party_slots; ++k) {
        const int32_t gid = ent_id(entry(U64(B + 0x8bb8), k));
        if (gid == -1) continue;
        for (int32_t i = 0; i < bt.party_slots; ++i) {
            if (ability::PartySlot(*bt.g, i) == -1) continue;
            if (ability::PartySlot(*bt.g, i) != ent_id(entry(U64(B + 0x8bb8), k))) continue;
            uint8_t *a = bt.Act(i);
            SetBtlPlayerParam(bt, a, ability::PartySlot(*bt.g, i));
            uint8_t *e = entry(U64(B + 0x8bb8), k);
            W32(a + 0x18, e ? U32(e + 4) : 0);
            if (e) W32(e, 0xffffffffu);
            W32(B + 0x7de8, U32(B + 0x7de8) | 8u);
            W32(B + 0x7dfc, Add(S32(B + 0x7dfc), 1));
            break;  // 0x3998e0 falls into the outer loop's step
        }
    }
    if (bt.party_slots < 1) return;
    // Pass 2 (0x399900..0x3999c0): the others take their own slot when it is free, else the
    // first free one; the field party learns them (FieldClass::SetPartyMember).
    uint64_t list = U64(B + 0x8bb8);
    for (int32_t k = 0; k < bt.party_slots; ++k) {
        const int32_t gid = ent_id(entry(list, k));
        if (gid == -1) continue;
        uint8_t *a = nullptr;
        if (!bt.Act(k)[0]) {
            a = bt.Act(k);
        } else {
            for (int32_t i = 0; i < bt.party_slots && !a; ++i)
                if (!bt.Act(i)[0]) a = bt.Act(i);
            if (!a) continue;
        }
        bt.h->SetPartyMember(S32(a + 4), gid);
        SetBtlPlayerParam(bt, a, gid);
        list = U64(B + 0x8bb8);
        W32(B + 0x7de8, U32(B + 0x7de8) | 8u);
        W32(B + 0x7dfc, Add(S32(B + 0x7dfc), 1));
        const uint8_t *e = entry(list, k);
        W32(a + 0x18, e ? U32(e + 4) : 0);
    }
}

// PARITY: VERIFIED BattleClass::InitBtlEnemyParam @ 0x399a48..0x399ac4 (inlined in InitBtl @ 0x383f90..0x383fd8); emu_btlinit
void InitBtlEnemyParam(Battle &bt) {
    uint8_t *B = bt.b.data();
    W32(B + 0x7e00, 0);
    // The formation's records {monster, x, y, flags} at +0x6cf0 (count +0x6cec), actors 5...
    for (int32_t k = 0; k < S32(B + 0x6cec) && k < kActors - kPartySlots; ++k) {
        const uint8_t *r = B + 0x6cf0 + 16 * static_cast<size_t>(k);
        SetBtlEnemyParam(bt, bt.Act(kPartySlots + k), S32(r), S32(r + 4), S32(r + 8), S32(r + 12));
    }
}

// PARITY: VERIFIED BattleClass::InitBtlStatus @ 0x399ac8..0x399f1c; emu_btlinit
void InitBtlStatus(Battle &bt) {
    uint8_t *B = bt.b.data();
    // The enemies' average level (0x399ae0..0x399c3c): actor 5's present byte seeds the
    // count as it is; any present enemy with +0xa4 (the no-surprise bits) blocks the roll.
    const uint8_t *e5 = bt.Act(5);
    int32_t cnt = e5[0];
    int32_t sum = cnt ? S32(e5 + 0x28) : 0;
    bool block = cnt != 0 && S32(e5 + 0xa4) != 0;
    if (bt.Act(6)[0]) {
        const uint8_t *e = bt.Act(6);
        block = block || S32(e + 0xa4) != 0;
        cnt = cnt != 0 ? 2 : 1;
        sum = AddS(S32(e + 0x28), sum);
    }
    for (int k = 7; k < kActors; ++k) {
        const uint8_t *e = bt.Act(k);
        if (!e[0]) continue;
        cnt = AddS(cnt, 1);
        block = block || S32(e + 0xa4) != 0;
        sum = AddS(S32(e + 0x28), sum);
    }
    if (cnt != 0) sum = SDiv(sum, cnt);
    const int32_t enemy = Max(sum, 1);
    const int32_t party = Max(PartyAverage(bt, 0x28), 1);
    if (!block && !(B[0x7de8] & 0xf)) {
        const int32_t chance = Max(0xe1, AddS(DivPow2(SubS(party, enemy), 2), 0xef));
        const int32_t r = bt.h->Rand(0x100);
        if (r < chance) {
            if (r >= 0xe0) W32(B + 0x7de8, U32(B + 0x7de8) | 1u);  // preemptive strike
        } else {
            const int32_t r2 = bt.h->Rand(0x100);
            if (r2 >= 0xbf) {
                W32(B + 0x7de8, U32(B + 0x7de8) | 4u);  // back attack: MEMBER_STATUS +0x15c cancels
                SurpriseCancel(bt, 0x15c, 4u);
            } else {
                W32(B + 0x7de8, U32(B + 0x7de8) | 2u);  // sneak attack: +0x158 cancels
                SurpriseCancel(bt, 0x158, 2u);
            }
        }
    }
    // 0x399d2c: +0x7e88 = speed * clamp(enemy * 256 / party, 64, 512) / 256.
    const int32_t ratio = Min(Max(0x40, SDiv(Shl(enemy, 8), party)), 0x200);
    W32(B + 0x7e88, static_cast<uint32_t>(DivPow2(MulS(S32(B + 0x7de0), ratio), 8)));
}

// PARITY: VERIFIED BattleClass::AppearBtlCharacter @ 0x399f20..0x39a34c (SetStatusPal a hook; the objects mapped); emu_btlinit
void AppearBtlCharacter(Battle &bt) {
    uint8_t *B = bt.b.data();
    for (int32_t k = 0; k < bt.party_slots; ++k) {
        uint8_t *a = bt.Act(k);
        if (!a[0]) continue;
        if (B[0x7de8] & 4) W32(a + 0xa0, ~U32(a + 0xa0) & 1u);  // back attack: the rows swap
        AppearPopAction(bt, a);
        W32(a + 0x638, 0);
        SetChrWaitAnim(bt, a);
        SetChrStatusNoDisp(bt, a);
        const int32_t side = S32(a + 0x14);
        if (side != 1) {
            if (bt.game_mode == 1) {
                W32(a + 0x63c, Add(S32(a + 0xa0) == 0 ? 0x1b8 : 0x1cc, Shl(S32(a + 4), 3)));
            } else if (bt.game_mode == 0) {
                W32(a + 0x63c, Add(MulS(S32(a + 4), 12), S32(a + 0xa0) == 0 ? 0x190 : 0x19c));
            }
        }
        // 0x399f90: the home position; a party member walks in from 0x110 to the right.
        const int32_t x = S32(a + 0x63c);
        const int32_t b4 = S32(a + 0xb4);
        float fx = static_cast<float>(x);
        const float fy = static_cast<float>(S32(a + 0x640));
        ObjW32(bt, a, 0x24, 0);
        ObjWF(bt, a, 0x1c, fx);
        ObjWF(bt, a, 0x20, fy);
        const auto place = [&bt, a](float px, float py) {
            ObjWF(bt, a, 0x28, px);
            ObjWF(bt, a, 0x2c, py);
            ObjW32(bt, a, 0x30, 0);
        };
        const uint32_t sur = U32(B + 0x7de8);
        if ((b4 & 0xc0) || (sur & 0x80u)) {
            place(fx, fy);
            continue;
        }
        if (sur & 7u) {
            place(fx, fy);
            if (sur & 6u) ObjW32(bt, a, 0x40, 1);
            continue;
        }
        ObjWF(bt, a, 0x2c, fy);
        ObjW32(bt, a, 0x30, 0);
        ObjWF(bt, a, 0x28, static_cast<float>(AddS(x, 0x110)));
        if (side == 0) {
            const uint32_t bc = U32(a + 0xbc);
            if (b4 & 0x400) {
                W32(a + 0xbc, bc | 0x8000u);
                fx = static_cast<float>(AddS(MulS(S32(a + 4), 12), 0x178));
            } else {
                W32(a + 0xbc, bc & 0xffff7fffu);
            }
        }
        const float tx = static_cast<float>(FToI(fx));
        const int32_t ty = FToI(fy);
        ObjWF(bt, a, 0x1c, fx);
        ObjWF(bt, a, 0x20, fy);
        ObjW32(bt, a, 0x24, 0);
        const int32_t dx = FToI(ObjF(bt, a, 0x28) - tx);
        if (dx == 0 && FToI(ObjF(bt, a, 0x2c)) == ty) continue;
        if (a[0xb9] & 4) continue;
        if (uint8_t *o = ObjOf(bt, a, 0x1a0)) ObjSetMove(o, tx, static_cast<float>(ty), 0.0f, 12, 0);
        if (S32(a + 0x14) == 0 || a[0x628]) ObjW32(bt, a, 0x40, static_cast<uint32_t>(dx) >> 31);
        ObjAnime(bt, a, 0xd);
    }
    // The enemies (0x39a1c4..0x39a2a4): at home; +0x7de8 bit 0 (preemptive) turns the living
    // ones without parts away.
    for (int k = kPartySlots; k < kActors; ++k) {
        uint8_t *a = bt.Act(k);
        if (!a[0]) continue;
        AppearPopAction(bt, a);
        const float fx = static_cast<float>(S32(a + 0x63c)), fy = static_cast<float>(S32(a + 0x640));
        ObjW32(bt, a, 0x24, 0);
        ObjWF(bt, a, 0x1c, fx);
        ObjWF(bt, a, 0x20, fy);
        ObjWF(bt, a, 0x28, fx);
        ObjWF(bt, a, 0x2c, fy);
        ObjW32(bt, a, 0x30, 0);
        if ((a[0xb4] & 0xc0) || (a[0xba] & 1) || a[0x628]) continue;
        if (B[0x7de8] & 1) ObjW32(bt, a, 0x40, 1);
    }
    // 0x39a2a8: the starting statuses (+0x9c bits 0..17, 10 turns) and the palettes.
    for (int k = 0; k < kActors; ++k) {
        uint8_t *a = bt.Act(k);
        if (!a[0]) continue;
        for (int bit = 0; bit != 0x12; ++bit)
            if ((U32(a + 0x9c) >> bit) & 1u) SetMagicStatus(bt, a, bit, 10);
        bt.h->SetStatusPal(a);
    }
    W32(B + 0x7df8, static_cast<uint32_t>(Max(S32(B + 0x7df8), 5)));
    W32(B + 0x7df4, U32(B + 0x7df4) | 6u);
}

// PARITY: VERIFIED BattleClass::InitBaseTimer @ 0x39b758..0x39b880; emu_btlinit
void InitBaseTimer(Battle &bt) { W32(bt.b.data() + 0x7e8c, static_cast<uint32_t>(Max(1, PartyAverage(bt, 0x68)))); }

// PARITY: VERIFIED BattleClass::SetStartATB @ 0x39a350..0x39a538 (InitATBWait real); emu_btlinit
void SetStartATB(Battle &bt) {
    uint8_t *B = bt.b.data();
    W32(B + 0x7e8c, static_cast<uint32_t>(Max(1, PartyAverage(bt, 0x68))));
    for (int k = 0; k < kActors; ++k) {
        uint8_t *a = bt.Act(k);
        if (!a[0]) continue;
        InitATBWait(bt, a);
        if (a[0xb4] & 0xc0) continue;
        const uint32_t sur = U32(B + 0x7de8);
        if (sur & 1u) {  // preemptive: the party's gauges full, the enemies' waits doubled
            const int32_t w = S32(a + 0x40c);
            if (S32(a + 0x14) == 0) W32(a + 0x408, static_cast<uint32_t>(w));
            else W32(a + 0x40c, static_cast<uint32_t>(Shl(w, 1)));
        } else if (sur & 2u) {  // sneak attack: the enemies' gauges full
            if (S32(a + 0x14) == 1) W32(a + 0x408, U32(a + 0x40c));
        } else {  // 0x39a460: counter = wait * Rand(8) / 24
            const int32_t r = bt.h->Rand(8);
            W32(a + 0x408, static_cast<uint32_t>(MulS(S32(a + 0x40c), r) / 24));
        }
    }
}

// PARITY: VERIFIED BattleClass::CheckEnemyPosition @ 0x3919a4..0x391ae0 (the objects' +0xb0 / +0xb4 size); emu_btlinit
void CheckEnemyPosition(Battle &bt) {
    for (int k = kPartySlots; k < kActors; ++k) {
        uint8_t *a = bt.Act(k);
        if (!a[0] || (a[0xb4] & 0xc0)) continue;
        W32(a + 0xa0, 0);
        const float y = static_cast<float>(S32(a + 0x640)), x = static_cast<float>(S32(a + 0x63c));
        const float w = ObjF(bt, a, 0xb0), h = ObjF(bt, a, 0xb4);
        const float top_f = y - h * 0.5f;
        const int32_t right = FToI(w * 0.5f + x);
        const int32_t top = FToI(top_f);
        const int32_t bottom = FToI(h + static_cast<float>(top) + -1.0f);
        for (int j = kPartySlots; j < kActors; ++j) {
            if (j == k) continue;
            const uint8_t *b = bt.Act(j);
            if (!b[0] || (b[0xb4] & 0xc0)) continue;
            const float bx = static_cast<float>(S32(b + 0x63c)), by = static_cast<float>(S32(b + 0x640));
            const float bw = ObjF(bt, b, 0xb0) * 0.5f, bh = ObjF(bt, b, 0xb4) * 0.5f;
            const int32_t bright = FToI(bw + bx);
            const float btop_f = by - bh;
            const int32_t btop = FToI(btop_f);
            if (!(right < bright && bottom > btop)) continue;
            // (the other actor's bottom uses this actor's height, as the original does)
            const int32_t bbottom = FToI(h + static_cast<float>(btop) + -1.0f);
            if (top >= bbottom) continue;
            W32(a + 0xa0, 1);
            break;
        }
    }
}

// PARITY: VERIFIED BattleClass::CalcBattleFieldParam @ 0x391728..0x391914 (GetMgcData real); emu_btlinit
void CalcBattleFieldParam(Battle &bt) {
    uint8_t *B = bt.b.data();
    std::memset(B + 0x11c, 0, 0x30);
    std::memset(B + 0x160, 0, 0x30);
    for (int k = 0; k < kActors; ++k) {
        const uint8_t *a = bt.Act(k);
        if (!a[0] || !(a[0xba] & 0x20)) continue;
        const uint8_t *mg = MagicRec(bt, S32(a + 0x500));  // GameClass::GetMgcData
        const int32_t mask = S16(mg + 0x2e);
        const int32_t v_lo = U16(mg + 0x2a), v_hi = S16(mg + 0x2c);
        const int32_t sign = U16(mg + 0x24), kind = U16(mg + 0x26);
        for (uint32_t b = 0; b < 6; ++b) {
            if (!((static_cast<uint32_t>(mask) >> b) & 1u)) continue;
            const int32_t side = S32(a + 0x14);
            const int32_t s = kind == 2 ? static_cast<int32_t>(~static_cast<uint32_t>(side) & 1u) : side;
            const size_t base = (U16(mg + 0x42) & 0x800) ? 0x160 : 0x11c;
            const int64_t idx = static_cast<int64_t>(b) + static_cast<int64_t>(MulS(s, 6));
            const int32_t lim = static_cast<int16_t>((b - 1u < 2u && v_hi > 0) ? v_hi : v_lo);
            const int64_t off = static_cast<int64_t>(base) + 4 * idx;
            if (Abs(BattleS32(bt, off)) >= lim) continue;
            if (off >= 0 && off + 4 <= static_cast<int64_t>(kBattleSize))
                W32(B + off, static_cast<uint32_t>(sign == 1 ? NegS(lim) : lim));
        }
    }
    for (size_t i = 0; i < 12; ++i)
        W32(B + 0x11c + 4 * i, Add(S32(B + 0x11c + 4 * i), S32(B + 0x160 + 4 * i)));
    if ((U32(B + 0x120) | U32(B + 0x138)) == 0) W32(B + 0x14c, static_cast<uint32_t>(Shl(S32(B + 0x7de0), 2)));
    if ((U32(B + 0x124) | U32(B + 0x13c)) == 0) W32(B + 0x150, static_cast<uint32_t>(Shl(S32(B + 0x7de0), 2)));
}

// PARITY: VERIFIED BattleClass::InitBtl @ 0x383e2c..0x384160 (the palette load, the script data, the managers' Exec hooks); emu_btlinit
bool InitBtl(Battle &bt) {
    uint8_t *B = bt.b.data();
    // (App::setMemoryListType(5) / resetMemoryListType: the allocator's bookkeeping, PLATFORM)
    W64(B + 0x7dbc, 0);
    for (int k = 0; k < kActors; ++k) InitAct(bt, bt.Act(k));
    W32(B + 0x7f08, 0);
    W64(B + 0x7f70, 0);
    W64(B + 0x7e80, 0);
    std::memset(B + 0x7f10, 0, 0x60);
    W32(B + 0x7e88, 0);
    std::memset(B + 0x7dec, 0, 16);
    std::memset(B + 0xd4, 0, 16);
    // The config speed tables (0x318780 / 0x318798; indices unchecked in the original).
    static const int32_t kSpeed[6] = {60, 76, 90, 100, 112, 124};
    static const int32_t kTable2[6] = {16, 24, 32, 40, 48, 56};
    W32(B + 0x7de0, static_cast<uint32_t>(bt.speed_idx >= 0 && bt.speed_idx < 6 ? kSpeed[bt.speed_idx] : 0));
    W32(B + 0x7de4, static_cast<uint32_t>(bt.config_154 >= 0 && bt.config_154 < 6 ? kTable2[bt.config_154] : 0));
    InitBtlPlayerParam(bt);
    InitBtlEnemyParam(bt);  // (inlined: +0x7e00 = 0, the formation loop)
    InitBtlStatus(bt);
    if (B[0x7de8] & 6) W32(B + 0x7e80, U32(B + 0x7e00));
    bt.h->ReadBtlBgImage(S32(B + 0x7dc8), S32(B + 0x7dcc));
    const int32_t script = S32(B + 0x8bc0);
    W64(B + 0x154, 0);
    W32(B + 0x15c, 0);
    if (script >= 1 && bt.h->InitScriptWord(script) >= 0) {
        for (int k = 0; k < kActors; ++k) {
            uint8_t *a = bt.Act(k);
            if (!a[0]) continue;
            if (bt.h->StartScript(a, 0, S32(B + 0x8bc0))) bt.h->BattleScriptExec();
        }
    }
    AppearBtlCharacter(bt);
    CheckEnemyPosition(bt);
    SetStartATB(bt);
    bt.h->ReserveBGM(S32(B + 0x7dd0));
    const uint32_t sur = U32(B + 0x7de8);
    W32(B + 0x6e08, 0);
    W32(B + 0x6dec, 1);
    W64(B + 0x6e00, 0);
    W32(B + 0x6dfc, (sur & 7u) == 0 ? 1u : 0u);
    bt.h->AnmManagerExec();
    bt.h->ObjManagerExec();
    return true;
}

// ---------------------------------------------------------------------------
// Milestone 57: the battle frame's outer state machine (BattleScene), the end type, the result
// step and the exit (EndBattle).

// PARITY: VERIFIED BattleClass::GetBtlEndType @ 0x388f78..0x388fec; emu_btlend
int32_t GetBtlEndType(const Battle &bt) {
    int32_t party = 0, enemy = 0;
    for (int k = 0; k < kActors; ++k) {
        const uint8_t *a = bt.b.data() + kActBase + static_cast<size_t>(k) * kActSize;
        if (!a[0] || (a[0xb4] & 0xc0)) continue;
        if (S32(a + 0x14) == 0)
            ++party;
        else
            ++enemy;
    }
    if (party < 1) return 0x200;
    if (enemy < 1) return 0x100;
    return static_cast<int32_t>(U32(bt.b.data() + 0x7dec) & 0x400u);
}

// PARITY: VERIFIED BattleClass::BattleResult @ 0x384a8c..0x384b7c (GameClass::AddItem real); emu_btlend
void BattleResult(Battle &bt) {
    uint8_t *B = bt.b.data();
    const int32_t step = S32(B + 0x6df4);
    if (step == 0x64) {
        W32(B + 0x6dec, 4);
    } else if (step == 2) {
        const int32_t t = S32(B + 0x6df8);
        W32(B + 0x6df8, static_cast<uint32_t>(AddS(t, 0x18)));
        if (t >= 0xe8) {
            W32(B + 0x6df4, 100);  // rodata 0x6f480 = {100, 255}
            W32(B + 0x6df8, 255);
        }
    } else if (step == 0) {
        for (int i = 0; i < 10; ++i) {  // the drop items into the bag
            const int32_t id = S32(B + kDropItems + 4 * static_cast<size_t>(i));
            if (id < 1) continue;
            const int32_t n = S32(B + kDropItemNums + 4 * static_cast<size_t>(i));
            if (n < 1) continue;
            AddItem(*bt.g, id, n);
        }
        B[0x38] = 1;  // the fade: rodata 0x6f5b8 = {0x01100020, 6}
        W32(B + 0x3c, 0x01100020u);
        W32(B + 0x40, 6);
        W32(B + 0x7df4, U32(B + 0x7df4) | 1u);
        W32(B + 0x6df4, 2);
    }
}

// PARITY: VERIFIED BattleClass::BattleScene @ 0x383b08..0x383e28 (jump table 0x3180e8; InitBtl /
// BattleMain / IsBtlWait / BattleResult / EndBattle real; ReserveSoft / KeyTrigger / touch / sound
// hooks; GameClass::GetColor inlined); emu_btlend
void BattleScene(Battle &bt) {
    uint8_t *B = bt.b.data();
    Hooks &h = *bt.h;
    if (S32(B + 0x6de8) != 5) W32(B + 0x7dbc, U32(B + 0x7dbc) + 1u);
    h.ReserveSoft(0, false);
    int32_t cur = S32(B + 0x6de8);
    const int32_t next = S32(B + 0x6dec);
    if (cur != next) {
        cur = next;
        W32(B + 0x6de8, static_cast<uint32_t>(next));
        W32(B + 0x6df8, 0);
        W64(B + 0x6df0, 0);
    }
    switch (static_cast<uint32_t>(cur)) {
        case 0:
            if (h.SceneOverride(0) < 0) InitBtl(bt);
            return;
        case 1: {  // 0x383bc4: the fade-in
            const int32_t t = S32(B + 0x6df0);
            const int32_t n = AddS(t, 1);
            W32(B + 0x6df0, static_cast<uint32_t>(n));
            int32_t c;
            if (t < 9) {
                const int32_t q = MulS(n, 255) / 10;  // (n << 8) - n, smull 0x66666667 >> 34
                const float v = static_cast<float>(Min(0xff, q));
                c = static_cast<int32_t>(0.0f > v ? 0.0f : v);  // MATH_MAXF(0, v), fcvtzs
            } else {
                W32(B + 0x6dec, 2);
                c = 0xff;
            }
            const int32_t alpha = Min(AddS(c, 0x80), 0xff);
            const uint32_t enemy_col = static_cast<uint32_t>(c) << 24 | static_cast<uint32_t>(c) << 16 |
                                       static_cast<uint32_t>(c) << 8 | static_cast<uint32_t>(alpha);
            for (int k = 0; k < kActors; ++k) {
                const uint8_t *a = bt.Act(k);
                if (!a[0] || !U64(a + 0x648)) continue;
                const uint32_t col = S32(a + 0x14) != 0 ? enemy_col : 0xffffffffu;
                if (uint8_t *o = bt.Mem(U64(a + 0x648) + 0xd4, 4)) W32(o, col);
            }
            return;
        }
        case 2:  // 0x383be8
            if (h.SceneOverride(2) < 0) BattleMain(bt);
            if (h.KeyTrigger(1)) {  // the pause key
                h.ReserveSE(10);
                h.SoundStop(2);
                W32(B + 0x6de8, 5);
                W32(B + 0x6dec, 5);
            }
            return;
        case 3: {  // 0x383c3c (BattleResult inlined)
            const int32_t ov = h.SceneOverride(3);
            if (ov >= 0 ? ov != 0 : IsBtlWait(bt) != 0) return;
            BattleResult(bt);
            return;
        }
        case 4:
            if (h.SceneOverride(4) < 0) EndBattle(bt);
            return;
        case 5:  // 0x383ca4: paused; a tap resumes
            h.ReserveSoft(0, true);
            if (!h.TouchByte(0x10)) return;
            if (uint8_t *it = MenuItemAt(bt, 2)) it[0x12] = 0;
            h.ReserveSE(10);
            h.SoundStop(2);
            W32(B + 0x6de8, 2);
            W32(B + 0x6dec, 2);
            return;
        default:
            return;
    }
}

// PARITY: VERIFIED BattleClass::EndBattle @ 0x384b80..0x384fd4 (the free / animation / palette /
// sound / mode hooks; the 2x unrolled +0x17c / +0x180 sum as one loop); emu_btlend
void EndBattle(Battle &bt) {
    uint8_t *B = bt.b.data();
    Hooks &h = *bt.h;
    W32(B + 0x7de8, 0);
    B[0x7d78] = 0;
    B[0x7d79] = 1;
    for (int64_t i = 0; i < static_cast<int64_t>(S32(B + 0x7d88)); ++i) {  // the +0x7d80 list
        uint8_t *slot = bt.Mem(U64(B + 0x7d80) + 8 * static_cast<uint64_t>(i), 8);
        const uint64_t p = slot ? U64(slot) : 0;
        if (!p) continue;
        h.FreeMem(p);
        if (uint8_t *s2 = bt.Mem(U64(B + 0x7d80) + 8 * static_cast<uint64_t>(i), 8)) W64(s2, 0);
    }
    if (U64(B + 0x7d80)) h.FreeMem(U64(B + 0x7d80));
    W64(B + 0x7d80, 0);
    W64(B + 0x7d88, 0);
    const int32_t slots = bt.party_slots;
    if (slots >= 1) {
        int32_t hp_pct = 0, mp_pct = 0;  // w24 / w23: the standing members' +0x17c / +0x180
        for (int k = 0; k < slots; ++k) {
            const uint8_t *a = bt.Act(k);
            if (!a[0] || (a[0xb4] & 0xc0)) continue;
            const uint8_t *m = MemberMut(bt, U64(a + 8));
            if (!m) continue;  // (the original reads through any pointer)
            hp_pct = AddS(S32(m + 0x17c), hp_pct);
            mp_pct = AddS(S32(m + 0x180), mp_pct);
        }
        for (int k = 0; k < bt.party_slots; ++k) {  // 0x384da0
            uint8_t *a = bt.Act(k);
            if (!a[0]) continue;
            uint8_t *m = MemberMut(bt, U64(a + 8));
            if (!m) continue;  // (the original writes through any pointer)
            int32_t hp = S32(a + 0x30);
            const int32_t m178 = S32(m + 0x178);
            W32(m + 0x118, static_cast<uint32_t>(hp));
            W32(m + 0x11c, U32(a + 0x38));
            const int32_t m174 = S32(m + 0x174);
            if (!(a[0xb4] & 0xc0) && (B[0x7ded] & 1)) {  // a victory: the recovery passives
                const int32_t ph = AddS(m174, hp_pct);
                if (ph >= 1) {
                    hp = AddS(S32(m + 0x118), Max(1, MulS(S32(a + 0x2c), ph) / 100));
                    W32(m + 0x118, static_cast<uint32_t>(hp));
                }
                const int32_t pm = AddS(m178, mp_pct);
                if (pm >= 1) {
                    W32(m + 0x11c, static_cast<uint32_t>(AddS(S32(m + 0x11c), Max(1, MulS(S32(a + 0x34), pm) / 100))));
                    hp = S32(m + 0x118);
                }
            }
            W32(m + 0x118, static_cast<uint32_t>(Min(S32(m + 0x1f0), hp)));
            W32(m + 0x11c, static_cast<uint32_t>(Min(S32(m + 0x1f4), S32(m + 0x11c))));
            uint32_t st = U32(a + 0xb4);
            if (st & 2) {
                st = (st & ~3u) | 1u;
                W32(a + 0xb4, st);
            }
            m[0xb0] = 0;
            W32(m + 0x120, st & 0x20ffu);
        }
    }
    for (int k = 0; k < kActors; ++k) {  // 0x384ee4
        uint8_t *a = bt.Act(k);
        if (!a[0]) continue;
        h.AnmRelease(a, 0);
        h.AnmRelease(a, 1);
    }
    h.PaletteRelease();  // ResetPaletteEvent / DisposeImage on 12..0x1ff
    const uint32_t f = U32(B + 0x7dd4);
    W64(B + 0x6de8, 0);
    if ((f & 8) && (B[0x7ded] & 2) && (f & 2)) W32(B + 0x8bb0, 3);
    if (!(f & 4) && !(B[0x7de9] & 1)) h.ReserveBGM(0);
    h.ReleaseMemoryList(5);
    h.ModeChange(S32(B + 0x8bb0));
}


// PARITY: VERIFIED BattleClass::BattleSceneInit @ 0x382470..0x382d24 (BTLACT::Init real; the
// allocator bookkeeping App::set / resetMemoryListType PLATFORM; the effect managers, the script
// buffer and the menu objects' constructors / methods hooks; 0x382d28.. are the constructors'
// exception landing pads, never run); emu_btlend
void BattleSceneInit(Battle &bt) {
    uint8_t *B = bt.b.data();
    Hooks &h = *bt.h;
    W32(B + 0x6ce8, 0);
    W64(B + 0x7fe8, 0);
    W32(B + 0x8bb0, static_cast<uint32_t>(bt.game_17608));
    W64(B + 0x8058, 0);
    for (int k = 0; k < kActors; ++k) {
        uint8_t *a = bt.Act(k);
        InitAct(bt, a);
        W32(a + 4, static_cast<uint32_t>(k));
        W64(B + 0x7ff0 + 8 * static_cast<size_t>(k), 0);
        W64(B + 0x8060 + 8 * static_cast<size_t>(k), 0);
        W64(B + 0x80c8 + 8 * static_cast<size_t>(k), 0);
    }
    W32(B + 0x6d78, 0);
    if (bt.party_slots >= 1)  // memset(+0x6d80, 0, slots * 8) (the original sizes it by any count)
        std::memset(B + 0x6d80, 0, std::min<size_t>(static_cast<size_t>(bt.party_slots) * 8, 0x7de8 - 0x6d80));
    W64(B + 0x7fe0, 0);
    std::memset(B + 0x7f80, 0, 0x60);
    std::memset(B + 0x28, 0, 0x10);
    W64(B + 0x48, 0);
    std::memset(B + 0x7e9c, 0, 0x70);
    std::memset(B + 0x7f6c, 0, 0x10);
    std::memset(B + 0x7f10, 0, 0x60);
    h.InitEffectWork(0x23);
    W32(B + 0x6e80, 0);
    std::memset(B + 0x6e84, 0xff, 0x100);
    std::memset(B + 0x6f84, 0, 0x40);
    std::memset(B + 0x6fcc, 0xff, 0xa00);
    std::memset(B + 0x79cc, 0, 0x280);
    if (h.ScriptBufferLoad()) {  // 0x382644: the 32 damage entries and the script tables
        W32(B + 0x81c0, 0xffffffffu);
        for (int j = 0; j < 32; ++j) {
            uint8_t *e = B + 0x81cc + 0x2c * static_cast<size_t>(j);
            std::memset(e, 0xff, 0x2c);
            W32(e + 0x18, 0xff);
        }
        std::memset(B + 0x874c, 0, 0x280);
        std::memset(B + 0x8b8c, 0, 0xe);
    }
    W32(B + 0xd0, 0);  // 0x382698
    B[0x20] = 0;
    std::memset(B + 0x8138, 0xff, 0x34);
    B[0x7d78] = 0;
    B[0x7d79] = 1;
    std::memset(B + 0x50, 0, 0x60);  // +0x50..+0xaf
    B[0x6e7b] = 1;
    B[0x6e7c] = 0;
    std::memset(B + 0xb0, 0, 0x20);
    std::memset(B + 0xd4, 0, 0x8c);  // +0xd4..+0x15f
    W64(B + 0x7d80, 0);
    B[0x6e0c] = 1;
    B[0x6e0d] = 0;
    B[0x7db6] = 0;
    W32(B + 0x7db2, 0);
    B[0x6e34] = 1;
    W32(B + 0x8130, 0xffffffffu);
    W32(B + 0x8134, 0);
    W64(B + 0x6de8, 0);
    B[0x38] = 0;
    B[0x7c4c] = 0;
    B[0x6e7d] = 0;
    B[0x7c6c] = 0;
    W32(B + 0x7d88, 0);
    B[0x7db0] = 0;
    W32(B + 0x7db8, 0);
    B[0x81a8] = 0;
    const int32_t n = bt.roster_count;  // GameClass+0x1a17c
    const auto member = [&bt](int32_t i) -> uint8_t * {
        return i >= 0 && i < ability::kRosterSize ? bt.g->roster[static_cast<size_t>(i)].data() : nullptr;
    };
    if (bt.cursor_memory != 1)  // 0x38276c: no cursor memory, the remembered commands are cleared
        for (int32_t i = 0; i < n; ++i)
            if (uint8_t *m = member(i)) {
                Put16(m + 0x494, 0xffff);
                W32(m + 0x49c, 0xffffffffu);
            }
    for (int32_t i = 0; i < n; ++i) {  // 0x3827f0: the four remembered targets
        uint8_t *m = member(i);
        if (!m) continue;
        for (int j = 0; j < 4; ++j) {
            const uint16_t v = U16(m + 0x4ac + 2 * j);
            if (!v) continue;
            Put16(m + 0x4b4 + 2 * j, 0xffff);
            if (v == 4) Put16(m + 0x4bc + 2 * j, 0);
        }
    }
    const int32_t script = S32(B + 0x8bc0);  // 0x382878
    if (script >= 1 && h.SceneScriptWord(script) < 0) W32(B + 0x8bc0, 0);
    // The menu objects.
    const uint64_t W = h.NewMenuObject(0x50);
    h.MenuCtor(W, 0);
    W64(B + 0x6e38, W);
    const uint64_t M = h.NewMenuObject(0xf8);
    h.MenuCtor(M, 1);
    W64(B + 0x6e40, M);
    MemW64(bt, M, h.VTable(0));
    h.MenuItemInit(M);
    MemW32(bt, M + 8, 0x64);
    h.ItemListCreate(M, 4);
    h.ItemListSetSize(M, 0x24a, 0x113, 0xa0, 0x6d);
    MemW8(bt, M + 0xc8, 1);
    MemWF(bt, M + 0xcc, 24.0f);
    MemW32(bt, M + 0xd0, static_cast<uint32_t>(-100));
    MemW8(bt, M + 0xd4, 1);
    const uint64_t b0 = h.NewMenuObject(0xc0);
    h.MenuButton(b0, 2, 0x64, 8, nullptr, 2, 2, 0x36, 0x69);
    MemW8(bt, b0 + 0xc, 1);
    MemW64(bt, MemU64(bt, M + 0xb0), b0);
    const std::string s1 = h.SystemMessage(0x1d7), s2 = h.SystemMessage(0x1d5), s3 = h.SystemMessage(0x1d6);
    const std::string *msgs[3] = {&s1, &s2, &s3};
    for (int i = 0; i < 3; ++i) {
        const uint64_t bi = h.NewMenuObject(0xc0);
        h.MenuButton(bi, 2, 0x64, -1, msgs[i], 0x38, 2 + 0x23 * i, 0x65, 0x23);
        MemW8(bt, bi + 0xc, 1);
        MemW8(bt, bi + 0x13, 1);
        MemW64(bt, MemU64(bt, M + 0xb0) + 8 * static_cast<uint64_t>(i + 1), bi);
    }
    MemW8(bt, MemU64(bt, MemU64(bt, M + 0xb0) + 8) + 0x12, B[0x6e35]);  // the auto button keeps its state
    h.MainWidgetAddItem(M);
    const uint64_t b4 = h.NewMenuObject(0xc0);
    const std::string name = h.MenuText(0x1f6);  // [GameClass+0x4de00] +0xfb0
    h.MenuButton(b4, 3, 0xc8, -1, &name, 0x1f2, 8, 0x8c, 0x28);
    W64(B + 0x6e48, b4);
    MemW8(bt, b4 + 0xb6, 1);
    MemW8(bt, b4 + 0xc, 0);
    MemW8(bt, b4 + 0xd, 0);
    MemW32(bt, b4 + 0xb0, 0xa0);
    h.MainWidgetAddItem(b4);
    const uint64_t wa = h.NewMenuObject(0x6c8);  // new JobsMenuListControl[6]
    MemW64(bt, wa, 6);
    for (int k = 0; k < 6; ++k) {
        h.MenuCtor(wa + 8 + 0x120 * static_cast<uint64_t>(k), 1);
        MemW64(bt, wa + 8 + 0x120 * static_cast<uint64_t>(k), h.VTable(1));
    }
    W64(B + 0x6e50, wa + 8);
    for (int k = 0; k < 6; ++k) {
        h.OpenMenuWindow(k);  // the window's virtual +0x10
        MemW8(bt, wa + 8 + 0x120 * static_cast<uint64_t>(k) + 0xa1, 1);
    }
    const uint64_t ga = h.NewMenuObject(0x1e8);  // new MenuWidget[6]
    MemW64(bt, ga, 6);
    for (int k = 0; k < 6; ++k) h.MenuCtor(ga + 8 + 0x50 * static_cast<uint64_t>(k), 0);
    W64(B + 0x6e70, ga + 8);
    for (int k = 0; k < 6; ++k) h.WidgetInitialize(k);
    Put16(B + 0x6e78, 0);
    B[0x6e7a] = 0;
    W32(B + 0, 0);
}

// GameClass::_color_tbl @ 0x319a50 for the battle script's palette / background opcodes.
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
uint32_t ColorTable(uint32_t i) { return ColorTbl(i); }

// ---------------------------------------------------------------------------
// Milestone 65: the battle models (the sprite's image / animation choice and the data words they leave
// on the BTLACT and its sprite object). The image loads, the palette slots and the MtxAnmCtrl methods
// are presentation: Hooks, recorded by tools/parity/emu_btlmodel.py.

namespace {
// The BTLACT bytes at `off` (s64) when they lie inside the actor (the animators +0x650 / +0x740).
// PARITY: GLUE-ADAPTER an address or a record of the original's memory
uint8_t *ActAt(uint8_t *act, int64_t off, size_t n) {
    if (off < 0 || static_cast<uint64_t>(off) + n > kActSize) return nullptr;
    return act + off;
}
// [GameClass+0x4dea0] (btlanm_sp.dat): the table at data + s32[data + 4]; the word at table + off.
// Returns the table's address (the SetAnimeData argument); bytes past the file read as 0 (the
// original reads on; the harness keeps the indices inside).
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlmodel
uint64_t AnimeTable(const Battle &bt, int64_t off, int32_t *word) {
    *word = 0;
    if (!bt.btlanm || bt.btlanm_size < 8) return 0;
    const int64_t t = S32(bt.btlanm + 4);
    const int64_t at = t + off;
    if (at >= 0 && static_cast<uint64_t>(at) + 4 <= bt.btlanm_size) *word = S32(bt.btlanm + at);
    return bt.btlanm_addr + static_cast<uint64_t>(t);
}
// The layer word SetBtlPlayerModel / SetBtlEnemyModel store: slot + 2 for a party actor in the party
// range (0 <= +4 < [GOT 0x45ca60], +0x14 == 0), else 1.
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlmodel
uint32_t ModelLayer(const Battle &bt, const uint8_t *act) {
    const int32_t k = S32(act + 4);
    const bool party = k >= 0 && k < bt.party_slots;
    return party && S32(act + 0x14) == 0 ? static_cast<uint32_t>(k) + 2u : 1u;
}
// The .rodata pair at 0x6f450: {32.0f, 48.0f}.
constexpr float kModelW = 32.0f, kModelH = 48.0f;
}  // namespace

// PARITY: VERIFIED BattleClass::ReadBtlPlayerModel(MEMBER_STATUS, MtxAnmCtrl &, int, int, bool, bool, int) @ 0x39a6e8..0x39a89c; emu_btlmodel op 3
int32_t ReadBtlPlayerModel(Battle &bt, const MemberImage &m, uint64_t anim, int32_t slot, int32_t cur, bool b5,
                           bool b6, int32_t flags) {
    uint32_t w22 = m[0xbb], w27 = 0, w23 = 0;
    if (flags & 0x20) {  // 0x39a73c
        w27 = 3;
        w23 = 2;
    } else if (flags & 0x10) {  // 0x39a748
        w27 = 0;
        w23 = 4;
    } else if (m[0xb0] != 0) {  // 0x39a72c: the override words
        w27 = m[0xb5];
        w23 = static_cast<uint32_t>(static_cast<int32_t>(S16(&m[0xb2])));
        w22 = m[0xb4];
    } else {
        // GameClass::GetJobData(+0x34) @ 0x3e3930: jobs + id * 0x98 (never null once LoadJobData ran:
        // the null branch 0x39a898 is unreachable with boot data).
        static const std::vector<uint8_t> kNoJobs;
        const std::vector<uint8_t> &jobs = bt.g && bt.g->t ? bt.g->t->jobs : kNoJobs;
        const size_t base = static_cast<size_t>(m[0x34]) * 0x98;
        auto jb = [&](size_t o) -> uint32_t { return base + o < jobs.size() ? jobs[base + o] : 0u; };
        bool dflt = true;
        w23 = b6 ? 1u : 0u;
        if (b6) {
            const size_t lv = m[0x31];
            w23 = jb(0x11 + lv);
            if (w23 != 0) {
                w22 = m[0xbb];
                w27 = jb(0x14 + lv);
                dflt = (flags & 0x80) && b5;
            }
        }
        if (dflt) {  // 0x39a7a0
            w27 = m[0xba];
            w23 = static_cast<uint32_t>(static_cast<int32_t>(S16(&m[0xb6])));
            w22 = m[0xb8];
        }
    }
    const uint32_t model = ((w22 << 16) & 0x00ffffffu) | (w27 & 0xffu) << 24 | w23;
    if (model == static_cast<uint32_t>(cur)) return cur;
    Hooks &h = *bt.h;
    h.PaletteResetEvent(slot);
    h.PaletteDisposeImage(slot);
    if (h.LoadCharaImage(slot, static_cast<int32_t>(w23), static_cast<int32_t>(w22))) {
        int32_t word = 0;
        const uint64_t tbl = AnimeTable(bt, static_cast<int64_t>(w27 << 2) + 4, &word);
        h.AnmSetAnimeData(anim, tbl, word);
        if (uint8_t *a = bt.Mem(anim, 0x80)) {
            a[0x18] = 0;
            W64(a + 0x78, bt.app_188);
        }
    }
    h.AnmSetImageList(anim, 0, h.GetTexture(slot));
    return static_cast<int32_t>(model);
}

// PARITY: VERIFIED BattleClass::SetBtlPlayerModel(BTLACT &) @ 0x39a580..0x39a6e8; emu_btlmodel op 2
void SetBtlPlayerModel(Battle &bt, uint8_t *act) {
    if (S32(act + 0x14) != 0) return;
    act[0x628] = 1;
    const uint64_t obj = U64(act + 0x648);
    // memcpy(sp, GameClass+0x1a180 + +0x10 * 0x4c4, 0x4c4): the member's MEMBER_STATUS by value.
    static const MemberImage kZero{};
    const int32_t idx = S32(act + 0x10);
    const MemberImage &m = idx >= 0 && idx < ability::kRosterSize ? bt.g->roster[static_cast<size_t>(idx)] : kZero;
    const uint32_t cur = U32(act + 0x24) << 16 | U32(act + 0x1c) << 24 | U32(act + 0x20);
    const int32_t slot = AddS(S32(act + 4), 0xe);
    const uint32_t r = static_cast<uint32_t>(
        ReadBtlPlayerModel(bt, m, obj + 0x70, slot, static_cast<int32_t>(cur), true, true, S32(act + 0xb4)));
    if (r == cur) return;
    const uint32_t layer = ModelLayer(bt, act);
    uint8_t *o = bt.Mem(obj, 0x164);  // (null: the original stores through it; the object always exists)
    if (o) {
        W32(o + 0x160, layer);
        WF32(o + 0xb0, kModelW);  // the animator's +0x40 frame size
        WF32(o + 0xb4, kModelH);
        WF32(o + 0x64, kModelW);  // the object's size
        WF32(o + 0x68, kModelH);
    }
    W32(act + 0x1c, r >> 24);
    W32(act + 0x20, r & 0xffffu);
    W32(act + 0x24, (r >> 16) & 0xffu);
    if (o) W32(o + 0x108, ModelLayer(bt, act));
}

// PARITY: VERIFIED BattleClass::SetBtlEnemyModel(BTLACT &, int image, int pal, bool swap) @ 0x39a89c..0x39ab30; emu_btlmodel op 1
void SetBtlEnemyModel(Battle &bt, uint8_t *act, int32_t image, int32_t pal, bool swap) {
    Hooks &h = *bt.h;
    uint32_t s = U32(act + 0x830);
    if (swap) {  // the other animator: (s + 1) % 2
        const uint32_t s1 = s + 1u;
        const uint32_t t = (static_cast<int32_t>(s1) < 0 ? s + 2u : s1) & 0xfffffffeu;
        s = s1 - t;
    }
    const int64_t aoff = 0x650 + static_cast<int64_t>(static_cast<int32_t>(s)) * 0xf0;
    const uint64_t anim = SelfPtr(bt, act) + static_cast<uint64_t>(aoff);
    const int32_t slot = static_cast<int32_t>(s + (U32(act + 4) << 1) + 9u);
    if (image >= 0x200) {
        h.LoadCharaImage(slot, image - 0x200, pal);  // (the result is not used)
    } else {
        char name[0x40];
        std::snprintf(name, sizeof name, "mon%d_%d.dat", image, pal);
        h.ReadResourceImageForICP(name, slot);
    }
    W32(act + 0x20, static_cast<uint32_t>(image));
    W32(act + 0x24, static_cast<uint32_t>(pal));
    h.AnmInitialize(anim);
    float w = kModelW, hh = kModelH;
    if (act[0x628]) {  // a parted model: its animation from btlanm_sp.dat, entry +0x1c
        int32_t word = 0;
        const uint32_t off = (U32(act + 0x1c) << 2) + 4u;
        const uint64_t tbl = AnimeTable(bt, static_cast<int32_t>(off), &word);
        h.AnmSetAnimeData(anim, tbl, word);
        act[0x834] = 0;
        if (uint8_t *a = ActAt(act, aoff, 0x80)) {
            WF32(a + 0x40, kModelW);
            WF32(a + 0x44, kModelH);
        }
        W32(act + 0x838, 0xffffffffu);
        if (uint8_t *a = ActAt(act, aoff, 0x80)) W64(a + 0x78, bt.app_188);
    } else {  // a single image: its texture's size
        const uint64_t tex = h.GetTexture(slot);
        if (tex) {
            const uint8_t *t = bt.Mem(tex + 0x38, 8);
            w = t ? static_cast<float>(S32(t)) : 0.0f;
            hh = t ? static_cast<float>(S32(t + 4)) : 0.0f;
        }
        act[0x834] = 0;
        if (uint8_t *a = ActAt(act, aoff, 0x48)) {
            a[0x34] = 1;
            W64(a + 0x38, 0);
            WF32(a + 0x40, w);
            WF32(a + 0x44, hh);
        }
        W32(act + 0x838, 0xffffffffu);
    }
    if (uint8_t *a = ActAt(act, aoff, 0x19)) a[0x18] = 0;
    uint8_t *o = bt.Mem(U64(act + 0x648), 0x164);  // (null: the original stores through it)
    if (o) {
        WF32(o + 0x64, w);
        WF32(o + 0x68, hh);
    }
    h.AnmSetImageList(anim, 0, h.GetTexture(slot));
    const uint32_t layer = ModelLayer(bt, act);
    o = bt.Mem(U64(act + 0x648), 0x164);
    if (o) W32(o + 0x160, layer);
    if (uint8_t *a = ActAt(act, aoff, 0x9c)) W32(a + 0x98, layer);
    if (swap && o) {  // the new animator takes the object's playing flag and frame
        if (uint8_t *a = ActAt(act, aoff, 0x64)) {
            a[0x1e] = o[0x8e];
            W32(a + 0x60, U32(o + 0xd0));
        }
    }
}

}  // namespace ffd::game::btl
