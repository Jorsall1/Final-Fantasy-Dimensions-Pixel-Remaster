// battle_palette.cpp -- BattleClass's users of PaletteCtrlClass (Milestone 106); see battle_palette.h.
//
// This software may be modified and distributed under the terms of the MIT license.
// PARITY-FILE: VERIFIED emu_palette (helpers)
#include "game/battle_palette.h"

#include <cstring>

namespace ffd::game::btl {

namespace {

int32_t S32(const uint8_t *p) {
    int32_t v;
    std::memcpy(&v, p, 4);
    return v;
}
uint64_t U64(const uint8_t *p) {
    uint64_t v;
    std::memcpy(&v, p, 8);
    return v;
}
int32_t Add(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) + static_cast<uint32_t>(b)); }
int32_t Sub(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) - static_cast<uint32_t>(b)); }
int32_t Mul(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) * static_cast<uint32_t>(b)); }
constexpr int32_t C(uint32_t v) { return static_cast<int32_t>(v); }

// fn(the palette) of every image of the actor's object ([+0x648]: the list +0x98, its count +0xa0 read again each time).
template <typename Fn>
void Parts(const Battle &bt, const uint8_t *act, Fn &&fn) {
    const uint8_t *o = bt.Mem(U64(act + 0x648), 0xa4);
    if (!o) return;
    for (int64_t k = 0; k < S32(o + 0xa0); ++k) {
        const uint8_t *slot = bt.Mem(U64(o + 0x98) + static_cast<uint64_t>(8 * k), 8);
        const uint8_t *part = slot ? bt.Mem(U64(slot), 0x60) : nullptr;
        if (part) fn(S32(part + 0x58));
    }
}
// The battle script's current character (the frame +0x81c0's +0x81dc), nullptr outside the 13 actors.
uint8_t *ScriptActor(Battle &bt) {
    const int64_t at = 0x81dc + 0x2c * static_cast<int64_t>(S32(&bt.b[0x81c0]));
    if (at < 0 || at + 4 > static_cast<int64_t>(bt.b.size())) return nullptr;
    const uint32_t i = static_cast<uint32_t>(S32(&bt.b[static_cast<size_t>(at)]));
    return i > 12 ? nullptr : bt.Act(static_cast<int>(i));
}
// The target list (+0x7ea0, its count +0x7e9c read again each time).
template <typename Fn>
void Targets(Battle &bt, Fn &&fn) {
    for (int64_t i = 0; i < S32(&bt.b[0x7e9c]); ++i) {
        const int a = bt.ActorOf(U64(&bt.b[static_cast<size_t>(0x7ea0 + 8 * i)]));
        if (a >= 0) fn(bt.Act(a));
    }
}

// SetStatusPal's fade colour (0x39ae84..0x39aec0): the first of the status bits +0xb4; false for none.
bool StatusFade(uint32_t st, int32_t *colour) {
    static constexpr struct {
        uint32_t bits, colour;
    } kTable[] = {{0x1000, 0x804000ff}, {0x800, 0x008080ff}, {0x200, 0xff0000ff}, {8, 0x808000ff},
                  {4, 0x000000ff},      {0x4000, 0x800080ff}, {3, 0x008000ff}};
    for (const auto &e : kTable)
        if (st & e.bits) {
            *colour = C(e.colour);
            return true;
        }
    return false;
}

// SetStatusPal's flash (0x39afcc..0x39b0f0): the effect words +0xb8 / +0xc0 (level 0x60), else the side effects
// +0x138.. (level 0xa0); false for none.
bool StatusFlash(const uint8_t *a, int32_t *colour, int32_t *level) {
    const uint32_t b8 = static_cast<uint32_t>(S32(a + 0xb8));
    const auto is = [&](uint32_t c, int32_t l) {
        *colour = C(c);
        *level = l;
        return true;
    };
    if (b8 & 0x4000000) return is(0xff00ffff, 0x60);
    if (a[0xc0] & 4) return is(0x00ffffff, 0x60);
    if (b8 & 8) return is(0xffff00ff, 0x60);
    if (b8 & 0x20) return is(0x00ff00ff, 0x60);
    if (b8 & 0x40) return is(0x008000ff, 0x60);
    if (b8 & 0x80) return is(0xff0000ff, 0x60);
    const int32_t v138 = S32(a + 0x138), v140 = S32(a + 0x140), v144 = S32(a + 0x144), v14c = S32(a + 0x14c);
    if (v138 > 0x10) return is(0xff0000ff, 0xa0);
    if (v138 != 0x10) return is(0xffffffff, 0xa0);
    if (v140 > 0x20) return is(0x00ffffff, 0xa0);
    if (v144 < 0x20) return is(0x00ff80ff, 0xa0);
    if (v14c < 0x20) return is(0xffff00ff, 0xa0);
    if (v140 < 0x20) return is(0x008080ff, 0xa0);
    if (v144 > 0x20) return is(0x008000ff, 0xa0);
    if (v14c > 0x20) return is(0x808000ff, 0xa0);
    return false;
}

}  // namespace

// PARITY: VERIFIED BattleClass::SetStatusPal @ 0x39ad48..0x39b114 (emu_palette): +0x62a cleared; every image back to
// its own colours, then: dead (+0xb4 bit 7) nothing; stone (bit 6) grey; +0xb8 bit 1 light; slow stone (bit 8) the grey
// its counter +0x1f8 has reached; else (an enemy without +0x628, another status) the status fade; then the flash.
void SetStatusPal(PalCtx &p, uint8_t *act) {
    if (!act || !act[0]) return;
    act[0x62a] = 0;
    const bool no_fade = S32(act + 0x14) == 0 || act[0x628] != 0;
    Parts(p.bt, act, [&](int32_t id) {
        pal::ResetPaletteEvent(p.c, id);
        pal::SetOriginalPalette(p.c, p.h, id);
        const uint32_t st = static_cast<uint32_t>(S32(act + 0xb4));
        if (st & 0x80) return pal::FlushPalette(p.c, id);
        if (st & 0x40) return pal::SetPaletteColor(p.c, p.h, id, 0, 0x707070ff, 0xff, C(0x9a9a9aff), 0xff);
        if (act[0xb8] & 2) return pal::SetPaletteColor(p.c, p.h, id, 0, -1, 0xff, C(0x808080ff), 0xff);
        int32_t colour = 0, level = 0;
        if (st & 0x100) {
            const int32_t n = Mul(S32(act + 0x1f8), 96) / 20;
            const int32_t lo = Add(Mul(Sub(0xbf, n), 0x8f) / 255, 0x70), hi = Add(0x2680, Mul(n, 0x9a)) / 255;
            const auto grey = [](int32_t v) {
                const uint32_t g = static_cast<uint32_t>(v);
                return C(g << 24 | g << 16 | g << 8 | 0xff);
            };
            pal::SetPaletteColor(p.c, p.h, id, 0, grey(lo), 0xff, grey(hi), 0xff);
        } else if (!no_fade && (st & ~0x2030u) && StatusFade(st, &colour)) {
            pal::CreatePaletteFade(p.h, id, 0, colour, 0x40);
        }
        if (StatusFlash(act, &colour, &level)) pal::SetPaletteEvent(p.c, id, 2, colour, level, 6, false, 0);
        pal::FlushPalette(p.c, id);
    });
}

// PARITY: VERIFIED BattleClass::SetPalRotate @ 0x3a4984..0x3a4a4c (emu_palette)
void SetPalRotate(PalCtx &p, uint8_t *act, int32_t colour, int32_t delay) {
    Parts(p.bt, act, [&](int32_t id) {
        pal::CreatePaletteFade(p.h, id, 0, colour, 0xff);
        pal::SetPaletteEvent(p.c, id, 2, colour, 0xff, 8, true, delay);
        act[0x62a] = 1;
    });
}

// PARITY: VERIFIED BattleClass::SetTargetPalNormal @ 0x3a4a4c..0x3a4ab4 (emu_palette): the hit targets (+0xbc bit 0)
void SetTargetPalNormal(PalCtx &p) {
    Targets(p.bt, [&](uint8_t *a) {
        if (a[0xbc] & 1) SetStatusPal(p, a);
    });
}

// PARITY: VERIFIED BattleClass::SetPaletteFade @ 0x3a4ab4..0x3a4b60 (emu_palette)
void SetPaletteFade(PalCtx &p, uint8_t *act, int32_t colour) {
    Parts(p.bt, act, [&](int32_t id) {
        pal::CreatePaletteFade(p.h, id, 0, colour, 0x80);
        pal::FlushPalette(p.c, id);
        act[0x62a] = 1;
    });
}

// PARITY: VERIFIED BattleClass::SetTargetPalFade @ 0x3a4b60..0x3a4c54 (emu_palette): SetPaletteFade on the hit targets
void SetTargetPalFade(PalCtx &p, int32_t colour) {
    Targets(p.bt, [&](uint8_t *a) {
        if (a[0xbc] & 1) SetPaletteFade(p, a, colour);
    });
}

// PARITY: VERIFIED BattleClass::StartFlushPalette @ 0x3a4c54..0x3a4ce4 (emu_palette): the caster's white flash
void StartFlushPalette(PalCtx &p, const uint8_t *act) {
    Parts(p.bt, act, [&](int32_t id) { pal::SetPaletteEventAll(p.c, id, 2, -1, 0xff, -1, 0xff, 1, false, 0); });
}

// PARITY: VERIFIED BattleClass::BSC_SetPaletteNormal @ 0x3aa95c..0x3aaa70 (table 0x3185b0; emu_palette): SetStatusPal
// on the script's character (0), the slots 0..party (1), the enemies (2), the targets (3), everyone
void BscSetPaletteNormal(PalCtx &p, int32_t who, int32_t party) {
    if (who == 0) return SetStatusPal(p, ScriptActor(p.bt));
    if (who == 3) return Targets(p.bt, [&](uint8_t *a) { SetStatusPal(p, a); });
    const int first = who == 2 ? 5 : 0, last = who == 1 ? party : 12;
    for (int i = first; i <= last; ++i) SetStatusPal(p, p.bt.Act(i));
}

// PARITY: VERIFIED BattleClass::BSC_SetPaletteFade(BTLACT &, int, int, int, bool) @ 0x3ab8c0..0x3ab968 (emu_palette)
void BscSetPaletteFade(PalCtx &p, const uint8_t *act, int32_t colour, int32_t level, int32_t len, bool back) {
    if (!act || !act[0]) return;
    Parts(p.bt, act, [&](int32_t id) { pal::SetPaletteEvent(p.c, id, 1, colour, level, len, back, 0); });
}

// PARITY: VERIFIED BattleClass::BSC_SetPaletteFade(int, int, int, int, bool) @ 0x3aaa70..0x3aacdc (table 0x3185b4;
// emu_palette): the same characters as BSC_SetPaletteNormal, the party without the slot `party`
void BscSetPaletteFade(PalCtx &p, int32_t who, int32_t colour, int32_t level, int32_t len, bool back, int32_t party) {
    if (who == 0) return BscSetPaletteFade(p, ScriptActor(p.bt), colour, level, len, back);
    if (who == 3) return Targets(p.bt, [&](uint8_t *a) { BscSetPaletteFade(p, a, colour, level, len, back); });
    const int first = who == 2 ? 5 : 0, end = who == 1 ? party : 13;
    for (int i = first; i < end; ++i) BscSetPaletteFade(p, p.bt.Act(i), colour, level, len, back);
}

// PARITY: VERIFIED BattleClass::SetBtlBgFadeEvent @ 0x389c74..0x389d00 (emu_palette): the background (slot 12), and
// +0x20 = 1
void SetBtlBgFadeEvent(PalCtx &p, int32_t colour, int32_t level, int32_t len, bool back) {
    const pal::Tex *t = p.h.GetTexture(12);
    if (t && t->name) pal::SetPaletteEvent(p.c, 12, 1, colour, level, len, back, 0);
    p.bt.b[0x20] = 1;
}

// PARITY: VERIFIED the palette calls of EneActionReturn @ 0x3a7fa0, EneActionDead @ 0x3a8180 / 0x3a81b8,
// EneActionBossDead @ 0x3a84c8 (the length: the action frame's +0x514) and EneActionZanntetuDead @ 0x3a89d4 (emu_palette)
void PartPalette(PalCtx &p, const uint8_t *act, int32_t form, int32_t id) {
    switch (form) {
        case 1: return pal::SetPaletteEventAll(p.c, id, 1, C(0xffffff00), 0xff, 0xff, 0xff, 0x14, true, 0);
        case 2: return pal::SetPaletteColor(p.c, p.h, id, 0, C(0xff40ffff), 0xff, 0x402040ff, 0xff);
        case 3: return pal::SetPaletteEventAll(p.c, id, 1, C(0xff00ff00), 0xff, C(0xff00ffff), 0xff, 0x14, false, 0);
        case 4: {
            const uint8_t *frame = act + 32 * static_cast<int64_t>(S32(act + 0x608));
            return pal::SetPaletteEvent(p.c, id, 1, C(0xff000080), 0xc0, S32(frame + 0x514), false, 0);
        }
        case 5: return pal::SetPaletteEvent(p.c, id, 1, 0, 0xa0, 0x3c, false, 0);
        default: return;
    }
}

// PARITY: VERIFIED CheckChrStatusInterval's palette flash @ 0x3893b4..0x389440 (the colours GameClass::_color_tbl @
// 0x319a50 at the indices 0x79820; emu_palette)
void BgStatusFlash(PalCtx &p) {
    static constexpr uint32_t kColour[8] = {0xff0000ff, 0x0000ffff, 0xffff00ff, 0x000000ff,
                                            0xffffffff, 0x00ff00ff, 0x965042ff, 0x00ffffff};
    const uint32_t bits = static_cast<uint32_t>(S32(&p.bt.b[0x154]));
    for (int i = 0; i < 8; ++i) {
        const pal::Tex *t = p.h.GetTexture(12);
        if ((bits >> i & 1) && t && t->name) pal::SetPaletteEvent(p.c, 12, 1, C(kColour[i]), 0x80, 8, true, 0);
    }
}

}  // namespace ffd::game::btl
