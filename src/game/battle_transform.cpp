// battle_transform.cpp -- see battle_transform.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: VERIFIED emu_btltrans (tools/parity/emu_btltrans.py: unicorn)

#include "game/battle_transform.h"

#include <algorithm>
#include <cstring>

namespace ffd::game::btl {

bool g_trans_canary = false;

namespace {

int32_t I32(const uint8_t *p) { return ability::S32(p); }
void Set(uint8_t *p, int32_t v) { ability::W32Le(p, static_cast<uint32_t>(v)); }
constexpr int32_t kChanged = 0x4000;  // BTLACT +0xbc: the statuses changed the looks

}  // namespace

void SetPlayerTransform(Battle &bt, uint8_t *a) {
    if (!a[0] || I32(a + 0x14) != 0 || !(a[0xbd] & 0x40)) return;
    bt.h->ReserveSE2(0x2d);
    SetBtlPlayerModel(bt, a);
    Set(a + 0xbc, I32(a + 0xbc) & ~kChanged);
}

void SetEnemyTransformStatus(Battle &bt, uint8_t *a, bool now) {
    if (!a[0] || I32(a + 0x14) != 1 || !(a[0xbd] & 0x40)) return;
    int32_t image = 0, pal = 0;
    if (a[0xba] & 1) {
        image = 0x42;
    } else if (a[0xb4] & 0x20) {
        image = 0x52;
    } else if (a[0xb4] & 0x10) {
        image = 0x53;
    } else {  // GetEnemyData(+0x10): its own picture
        const std::vector<uint8_t> &t = bt.g->t->monsters;
        const int64_t at = static_cast<int64_t>(I32(a + 0x10)) * 0x50;
        if (at >= 0 && at + 0x50 <= static_cast<int64_t>(t.size())) {
            const uint8_t *r = t.data() + at;
            image = ability::S16(r + 0x46), pal = static_cast<int8_t>(r[0x48]);
        }
    }
    SetBtlEnemyModel(bt, a, image, pal, true);
    if (I32(a + 0x608) > 0) SetPlayAction(bt, a, 0x15);
    else SetStartAction(bt, a, 0x15, false);
    Set(a + 0x510 + 32 * static_cast<int64_t>(I32(a + 0x608)), now ? 0 : 0x64);
    Set(a + 0xbc, I32(a + 0xbc) & ~kChanged);
}

void CalcActivateParam(Battle &bt, ActivateHost &h, bool wait) {
    uint8_t *B = bt.b.data();
    const int32_t magic = I32(B + 0x7db8);
    if (magic < 1) return;
    static constexpr uint32_t kColour[8] = {0xff0000ff, 0x0000ffff, 0xffff00ff, 0x000000ff,
                                            0xffffffff, 0x00ff00ff, 0x965042ff, 0x00ffffff};  // _color_tbl at 0x79820's indices
    const std::vector<uint8_t> &t = bt.g->t->magic;
    const size_t at = static_cast<size_t>(magic) * 0x58;
    if (at + 0x58 > t.size()) return;  // PARITY: GLUE-ADAPTER (the original has no bounds check)
    const uint8_t *r = t.data() + at;
    Set(B + 0x154, r[0x3d]);
    Set(B + 0x158, ability::S16(r + 0x2a));
    const uint32_t time = static_cast<uint32_t>(ability::S16(r + 0x2c)) * static_cast<uint32_t>(I32(B + 0x7de0));
    Set(B + 0x15c, static_cast<int32_t>(g_trans_canary ? time << 3 : time << 4));
    for (int i = 0; i < 8; ++i) {
        if (!(I32(B + 0x154) >> i & 1)) continue;
        if (h.BackgroundLoaded()) h.SetPaletteEvent(12, 1, static_cast<int32_t>(kColour[i]), 0x80, 10, false, 0);
        B[0x20] = 1;
    }
    if (wait) {
        Set(B + 0x7df8, std::max(I32(B + 0x7df8), 10));
        Set(B + 0x7df4, I32(B + 0x7df4) | 2);
    }
    Set(B + 0x7db8, 0);
}

bool IsWeaponAnimeSetOK(const uint8_t *table, size_t size, int32_t row, int32_t anime) {
    if (row < 0 || size < 2) return false;
    if (static_cast<int8_t>(table[0]) * 256 + table[1] <= row) return false;  // GetBuffToWord
    const size_t at = 2 + 16 * static_cast<size_t>(row);
    for (size_t i = 0; i < 16 && at + i < size; ++i) {
        if (table[at + i] == 0) return false;
        if (table[at + i] - 1 == anime) return true;
    }
    return false;
}

namespace {

uint64_t Get(EffectHost &h, uint64_t a) {
    uint64_t v = 0;
    if (const uint8_t *p = h.At(a, 8)) std::memcpy(&v, p, 8);
    return v;
}
void Put(EffectHost &h, uint64_t a, uint64_t v) {
    if (uint8_t *p = h.At(a, 8)) std::memcpy(p, &v, 8);
}
uint64_t Word64(const uint8_t *p) {
    uint64_t v;
    std::memcpy(&v, p, 8);
    return v;
}

}  // namespace

bool SetBtlBgEffect(Battle &bt, EffectHost &h, int32_t slot, int32_t type, int32_t id, int32_t variant) {
    uint8_t *at = bt.b.data() + 0x28 + 8 * static_cast<size_t>(slot);
    if (const uint64_t e = Word64(at)) {
        if (uint8_t *p = h.At(e + 0x1c, 1)) *p = 0;
        const uint64_t m = h.Manager();
        const uint8_t *used = h.At(e + 0x18, 1);
        if (used && *used) {  // out of the manager's list, onto its free list
            const uint64_t prev = Get(h, e + 8), next = Get(h, e + 0x10);
            if (Get(h, m + 8) == e) Put(h, m + 8, next);
            if (Get(h, m) == e) Put(h, m, prev);
            if (next) Put(h, next + 8, prev);
            if (prev) Put(h, prev + 0x10, next);
            h.Finalize(e);
            h.Initialize(e);
            Put(h, e + 8, Get(h, m + 0x10));
            Put(h, e + 0x10, 0);
            Put(h, m + 0x10, e);
        }
        std::memset(at, 0, 8);
    }
    const uint64_t e = h.EffectPlay(type, id, 0, 0, variant, slot == 0 ? 0 : 7, -1);
    if (!e) return false;
    if (uint8_t *p = h.At(e + 0x18, 8)) p[1] = 0, p[4] = 1;
    std::memcpy(at, &e, 8);
    return true;
}

void PlayThrowItemEffect(Battle &bt, EffectHost &h, uint8_t *a) {
    const int32_t item = I32(a + 0x470);
    Set(a + 0x17c, item);
    if (static_cast<uint32_t>(item) >= 0x280u) return;  // GetItemData: NULL
    const uint8_t *r = bt.g->t->items.data() + static_cast<size_t>(item) * 0x60;
    const uint8_t *B = bt.b.data();
    for (int32_t i = 0; i < I32(B + 0x7e9c); ++i) {
        const uint64_t t = Word64(B + 0x7ea0 + 8 * static_cast<size_t>(i));
        const uint8_t *f = h.At(t + 0xbc, 2);
        if (!f || !((f[0] | f[1] << 8) & 0x3f0)) continue;
        const auto play = [&](int32_t id, int32_t variant) {
            const uint64_t e = h.EffectPlay(1, id, Word64(a + 0x648), Get(h, t + 0x648), variant, 7, I32(a + 0x17c));
            if (uint8_t *p = e && a[0x83c] ? h.At(e + 0x2c, 4) : nullptr) Set(p, 1);
            return e != 0;
        };
        if (!play(ability::S16(r + 0x52), ability::S16(r + 0x50)) || !play(ability::S16(r + 0x54), 0)) return;
    }
}

}  // namespace ffd::game::btl
