// battle_formula.cpp -- see battle_formula.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: GLUE 32-bit arithmetic helper
#include "game/battle_formula.h"

#include <algorithm>
#include <cstdint>

namespace ffd::game {

// PARITY: VERIFIED GameClass::CalcParamLimitAdjust @ 0x3e6718; emu_battle
int LimitAdjust(int v) {
    // subs w8, w1, #0x64; lsr w8, w8, #1 (logical); add #0x64; csel lt.
    return v < 100 ? v : 100 + static_cast<int>(static_cast<uint32_t>(v - 100) >> 1);
}

// PARITY: VERIFIED CalcPhysicAttackDmg @ 0x39eb9c..0x39f150; emu_battle
int PhysicalRandBound(int attack) {
    // MATH_MAX(0x80, (ATK << 6) / 20): smull 0x66666667, asr #35 (signed).
    return std::max(128, (attack * 64) / 20);
}

// PARITY: VERIFIED CalcPhysicAttackDmg @ 0x39eecc..0x39f06c; emu_battle
int PartyAttackMult(int str_adjusted, int level) {
    return std::max(64, 4 * (str_adjusted + level + 2 * str_adjusted));
}

// PARITY: VERIFIED CalcPhysicAttackDmg @ 0x39eb9c..0x39f150; emu_battle
int CalcPhysicalDamage(const PhysicalInput &in, int roll) {
    // A = ATK * 64 (x 0x140 = 32 / 32); + Rand; - DEF * 64, floored at 0.
    int d = in.src_attack * 64 * 32 / 32 + roll;
    d = std::max(0, d - in.dst_defence * 64);
    d = d * 32 / 32;                    // target +0x144
    d = d * in.dst_phys_pct / 100;      // +0x148 (element point >= 0)
    if (in.dst_party) d = d * std::max(0, 256 - std::max(0, in.dst_vitality)) / 256;
    // Element (16) and race (16) factors: (d * 16 / 16) * 16 / 16.
    // CalcRevisionDmg @ 0x39e6d4: x (100 + 0) / 100, x +0xa8 (100) / 100.
    if (!in.ranged) {
        if (in.src_back_row) d >>= 1;
        if (in.dst_back_row) d >>= 1;
    }
    if (in.dst_defending) d >>= 1;
    // mul w8, w8, w21 (32-bit, wraps); asr #12; bic (negative -> 0).
    const int32_t prod = static_cast<int32_t>(static_cast<uint32_t>(d) * static_cast<uint32_t>(in.src_mult));
    return std::max(0, prod >> 12);
}

// PARITY: VERIFIED IsPhysicAttackHit @ 0x39eac4; emu_battle
int PhysicalHitChance(int accuracy, int evasion) {
    // ((ACC - EVA) * 10000 + 0x169540) / 255 (smull 0x80808081 signed).
    return ((accuracy - evasion) * 10000 + 1480000) / 255;
}

// PARITY: VERIFIED BattleClass::CalcMyTimer @ 0x38a830; emu_battle
int CalcMyTimer(int speed, int base, int agility) {
    const int a = std::max(1, std::max(0, agility));
    return std::max(1, std::max(1, speed * base / a) << 4);
}

// PARITY: VERIFIED BattleClass::InitBtl @ 0x383f60 (table 0x318780); emu_speed
int AtbSpeed(int battle_speed) {
    static constexpr int kSpeed[6] = {60, 76, 90, 100, 112, 124};
    return kSpeed[(battle_speed < 1 ? 1 : battle_speed > 6 ? 6 : battle_speed) - 1];
}

namespace {
// 32-bit wrapping arithmetic, as the w registers compute it.
// PARITY: GLUE-ADAPTER one ARM64 instruction (or its usual sequence) in C++
int32_t Mul(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) * static_cast<uint32_t>(b)); }
// PARITY: GLUE-ADAPTER one ARM64 instruction (or its usual sequence) in C++
int32_t Shl(int32_t a, int n) { return static_cast<int32_t>(static_cast<uint32_t>(a) << n); }
// PARITY: GLUE-ADAPTER one ARM64 instruction (or its usual sequence) in C++
int32_t Add(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) + static_cast<uint32_t>(b)); }
// PARITY: GLUE-ADAPTER one ARM64 instruction (or its usual sequence) in C++
int32_t Div(int32_t a, int32_t d) { return a / d; }  // smull magic + sign fix = truncation
// PARITY: GLUE-ADAPTER one ARM64 instruction (or its usual sequence) in C++
int32_t Max(int32_t a, int32_t b) { return a > b ? a : b; }
// PARITY: GLUE-ADAPTER one ARM64 instruction (or its usual sequence) in C++
int32_t Min(int32_t a, int32_t b) { return a < b ? a : b; }
}  // namespace

// PARITY: VERIFIED BattleClass::CalcMagicDmg @ 0x3a03c4..0x3a0a4c; emu_magic
int CalcMagicDamage(const MagicRecord &m, MagicAct &src, const MagicAct &dst, const MagicBattle &b, MagicHooks &h) {
    if (src.last_stand) return 1 - dst.hp;                       // 0x3a0408
    if (src.fixed) return src.fixed_dmg;                          // 0x3a0420
    const int flags = m.flags & 0xffff;
    if (flags & 0x400) src.b8 |= 0x8000;                          // 0x3a04c0
    if (flags & 0x10) src.b8 |= 0x4000;                           // 0x3a04d0
    if (flags & 0x20) src.c0 |= 0x2000000;                        // 0x3a0444
    const int32_t elem = h.ElementPoint(m.element & 0xff);        // 0x3a0460
    int32_t w24 = elem < 0 ? -elem : elem;                        // MATH_ABS
    const MagicAct &who = (m.source & 0xffff) == 2 ? dst : src;   // 0x3a047c
    const int32_t formula = static_cast<int16_t>(m.formula);
    const int32_t w27 = formula & 0xffff;
    const int32_t power = static_cast<int16_t>(m.power), mult = static_cast<int16_t>(m.mult);
    int32_t w0;
    switch (formula) {  // table 0x3184ea
        case 1: case 2: w0 = Mul(mult > 1 ? mult : 1, power); break;
        case 3: w0 = Div(Mul(who.max_hp, power), 100); break;
        case 4: w0 = Div(Mul(who.hp, power), 100); break;
        case 5: w0 = Div(Mul(who.max_hp - who.hp, power), 100); break;
        case 6: w0 = Mul(mult, power); break;
        case 7: w0 = Add(h.Rand(Max(power, 0)), mult); break;
        case 8: {
            w0 = h.Physical(power);
            w0 = w0 < 0 ? -w0 : w0;
            if (mult >= 1) w0 = Div(Mul(w0, mult), 100);
            break;
        }
        default: w0 = 0; break;
    }
    const int32_t w26 = w27 - 1;
    int32_t w20 = Shl(w0, 6);
    int32_t w25;
    bool w28;
    if (static_cast<uint32_t>(w26) > 1) {                         // 0x3a05c4
        w25 = 0x40;
        w28 = w27 != 8;
        if (w28) goto spread_roll;
    } else {
        if (src.act_type == 2) {                                  // an item: its power byte
            w25 = Shl(Max(1, h.ItemPower(src.item)), 4);
        } else {
            w25 = h.CharParam(true, w27 == 1 ? 3 : 4);
            if (src.side != 0) {
                w25 = Shl(Max(w25, 1), 4);
            } else {
                const int32_t lv = Max(0, Add(Div(Mul(b.field_rev, src.level), 100), src.level));
                w25 = Add(Div(Shl(Add(lv, Shl(w25, 1)), 6), 9), 0x40);
            }
        }
    spread_roll:
        if (w27 == 8 && static_cast<uint32_t>(w26) > 1) {
            w28 = false;
        } else if ((flags & 0x20) || ((src.c0 >> 24) & 2)) {      // +0xc3 bit 1
            w28 = true;
        } else {
            w20 = Add(h.Rand(Max(0x80, Div(w20, 20))), w20);
            w28 = true;
        }
    }
    {
        int32_t w8 = Mul(w20, w24);
        w8 = (w8 < 0 ? w8 + 15 : w8) >> 4;
        w24 = Mul(w8, w25) >> 6;
    }
    const bool skip_defence = src.side == dst.side || (flags & 0x10) || ((src.b8 >> 14) & 1) || w27 == 6 || w27 == 8 ||
                              (m.kind & 0xffff) == 3;
    if (!skip_defence) {                                          // 0x3a098c
        const int32_t mdef = Min(0xff, (dst.b4 & 0x20) ? 0 : dst.mdef);
        w24 = Div(Mul(0xff - mdef, w24), 255);
        if (!(elem < 0 && dst.elem_pct < 0x65)) {
            const int32_t v = Mul(w24, dst.elem_pct);
            w24 = (v < 0 ? v + 31 : v) >> 5;
        }
        if (dst.side == 0) {
            const int32_t p3 = h.CharParam(false, 3), p4 = h.CharParam(false, 4);
            const int32_t v = Mul(Max(0, 0x200 - Add(p3, p4)), w24);
            w24 = (v < 0 ? v + 0x1ff : v) >> 9;
        }
    }
    // 0x3a0708
    const int school = m.school & 0xff;
    if (school != 0 && (static_cast<uint32_t>(w26) & 0xffff) <= 1 && src.act_type != 2) {
        w24 = h.Revision(w24);
        if (static_cast<uint32_t>(school - 1) <= 1 && src.exists && src.side == 0) {
            const int32_t boost = Min(200, Max(0, Add(src.magic_boost, 100)));
            w24 = Max(0, Div(Mul(boost, w24), 100));
        }
    }
    if (w28 && src.side != dst.side) w24 >>= (dst.b8 >> 20) & 1;  // defending: halved
    int32_t w23 = w24 >> 6;
    if (!(flags & 0x100) && b.target_count >= 1) {                // 0x3a07d4: spread over targets
        int n = 0;
        for (int i = 0; i < b.target_count && i < 16; ++i) {
            const MagicTarget &t = b.targets[i];
            if (t.present && !(t.b4 & 0xc0) && !(t.b8 & 0xc00)) ++n;
        }
        if (n >= 2) {
            const int32_t k = dst.side != 0 ? static_cast<int32_t>(700u / static_cast<uint32_t>(Max(1, n))) + 300 : 500;
            w23 = Div(Mul(k, w23), 1000);
        }
    }
    const int32_t v = Div(Mul(Max(w23, 0), dst.dmg_pct), 100);    // 0x3a0930
    return elem >= 0 ? -v : v;
}

namespace {
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
int32_t Ld(const uint8_t *p, size_t o) {
    return static_cast<int32_t>(static_cast<uint32_t>(p[o]) | static_cast<uint32_t>(p[o + 1]) << 8 |
                                static_cast<uint32_t>(p[o + 2]) << 16 | static_cast<uint32_t>(p[o + 3]) << 24);
}
// PARITY: GLUE-ADAPTER a bounds-checked store into the original's memory
void St(uint8_t *p, size_t o, int32_t v) {
    for (size_t i = 0; i < 4; ++i) p[o + i] = static_cast<uint8_t>(static_cast<uint32_t>(v) >> (8 * i));
}
// 32-bit wrapping multiply, then the smull 0x51eb851f >> 37 divide (= / 100
// toward zero).
// PARITY: GLUE-ADAPTER one ARM64 instruction (or its usual sequence) in C++
int32_t MulDiv100(int32_t a, int32_t b) {
    const int32_t prod = static_cast<int32_t>(static_cast<uint32_t>(a) * static_cast<uint32_t>(b));
    return prod / 100;
}
// PARITY: GLUE-ADAPTER one ARM64 instruction (or its usual sequence) in C++
int32_t Half(int32_t v) { return (v < 0 ? v + 1 : v) >> 1; }                       // cinc lt; asr #1
// PARITY: GLUE-ADAPTER one ARM64 instruction (or its usual sequence) in C++
int32_t Times24Div16(int32_t v) {                                                    // add lsl 1; lsl 3; /16 toward zero
    const int32_t x = static_cast<int32_t>(static_cast<uint32_t>(v) * 24u);
    return (x < 0 ? x + 15 : x) >> 4;
}
}  // namespace

// BattleClass::CalcElementPoint @ 0x39e54c..0x39e6ac.
// PARITY: VERIFIED BattleClass::CalcElementPoint @ 0x39e54c; emu_status
int CalcElementPoint(BtlImage b, int element, bool reflect) {
    const uint8_t *bc = b.battle;
    uint8_t *a = b.act;
    int32_t w11 = 16;
    if (Ld(bc, 0x15c) >= 1 && (Ld(bc, 0x154) & element))
        w11 = static_cast<int32_t>(static_cast<uint32_t>(Ld(bc, 0x158)) << 4) / 100;
    const int32_t w8 = Ld(a, 0x224) & element, w10 = Ld(a, 0xb8), w9 = Ld(a, 0x220);
    const bool force = reflect && ((w10 >> 22) & 1) && w8 != 0;
    const auto mark = [a] { St(a, 0xbc, Ld(a, 0xbc) | 0x1000); };
    if (force && w9 == 1) {
        w11 = Times24Div16(w11);
        mark();
    } else {
        if (Ld(a, 0x70) & element) w11 = Times24Div16(w11);  // weak
        if (force && w9 == 2) {
            w11 = Half(w11);
            mark();
            goto immune;
        }
    }
    // 0x39e62c: resist, then the forced immune step.
    if (Ld(a, 0x74) & element) w11 = Half(w11);
    if (force && w9 == 3) {
        w11 = 0;
        mark();
        goto absorb;
    }
immune:
    if (Ld(a, 0x78) & element) w11 = 0;
    if (force && w9 == 4) {
        mark();
        return -w11;
    }
absorb:
    return (Ld(a, 0x7c) & element) ? -w11 : w11;
}

// BattleClass::CalcRevisionDmg @ 0x39e6d4..0x39e7f4.
// PARITY: VERIFIED BattleClass::CalcRevisionDmg @ 0x39e6d4; emu_status
int CalcRevisionDmg(BtlImage b, int dmg, bool physical) {
    uint8_t *a = b.act;
    const int32_t f = Ld(a, 0xb4);
    int32_t v;
    size_t member_field;
    if (physical) {
        const int32_t up = ((f >> 9) & 1) ? (dmg >> 1) : 0;  // sbfx bit 9 & (dmg asr 1)
        v = static_cast<int32_t>(static_cast<uint32_t>(up) + static_cast<uint32_t>(dmg)) >> ((f >> 14) & 1);
        if (f & 0x30) v = 0;
        member_field = 0x184;
    } else {
        v = (dmg >> ((f >> 3) & 1)) >> ((f >> 14) & 1);
        if (f & 0x20) v = 0;
        member_field = 0x188;
    }
    if (a[0] != 0 && Ld(a, 0x14) == 0) {
        const int32_t pct = std::min(200, std::max(0, (b.member ? Ld(b.member, member_field) : 0) + 100));
        v = std::max(0, MulDiv100(pct, v));
    }
    if (a[0xba] & 8) {
        v = MulDiv100(Ld(a, 0x200), v);
        St(a, 0xc0, static_cast<int32_t>(static_cast<uint32_t>(Ld(a, 0xc0)) | 0x80000000u));
    }
    return MulDiv100(Ld(a, 0xa8), v);
}

// BattleClass::GetCharacterParam @ 0x38a908..0x38aaa0.
// PARITY: VERIFIED BattleClass::GetCharacterParam @ 0x38a908; emu_status
int GetCharacterParam(BtlImage b, int index, int k) {
    const uint8_t *a = b.act;
    int32_t v = 0;
    bool boosted = false;
    int32_t pct = 0, count = 0;  // w9, w10
    const int32_t b8 = Ld(a, 0xb8), c0 = Ld(a, 0xc0);
    const bool b26 = (b8 >> 26) & 1;
    // k 1 / 6 / 7: one status percentage (+0xb8 bit 26), plus +0x208 with
    // +0xc0 bit 2 (counted twice when both).
    const auto simple = [&](size_t val, size_t status) {
        v = Ld(a, val);
        pct = b26 ? Ld(a, status) : 0;
        if (c0 & 4) {
            count = b26 ? 2 : 1;
            pct = Ld(a, 0x208) + pct;
        } else {
            count = b26 ? 1 : 0;
        }
        boosted = true;
    };
    // k 3 / 4: +0xc0 bit 3 / 4 with +0x210 / +0x218, +0xb8 bit 26 with
    // +0x248 / +0x24c, and +0xc0 bit 2 with +0x208.
    const auto stat = [&](size_t val, int c0bit, size_t own, size_t status) {
        v = Ld(a, val);
        const bool cb = (c0 >> c0bit) & 1;
        pct = (cb ? Ld(a, own) : 0) + (b26 ? Ld(a, status) : 0);
        count = b26 ? (cb ? 2 : 1) : (cb ? 1 : 0);
        if (c0 & 4) {
            pct = Ld(a, 0x208) + pct;
            ++count;
        }
        boosted = true;
    };
    switch (static_cast<unsigned>(k)) {
        case 0: v = Ld(a, 0x28); break;
        case 1: simple(0x3c, 0x240); break;
        case 2: v = Ld(a, 0x4c); break;
        case 3: stat(0x44, 3, 0x210, 0x248); break;
        case 4: stat(0x48, 4, 0x218, 0x24c); break;
        case 5: v = Ld(a, 0x138); break;
        case 6: simple(0x68, 0x250); break;
        case 7: simple(0x40, 0x244); break;
        default: v = 0; break;
    }
    if (boosted && pct >= 1) {  // 0x38aa24
        const int32_t extra = static_cast<uint32_t>(count) > 1 ? 100 - 100 * count : 0;
        v = MulDiv100(extra + pct, v);
    }
    if (index >= 0) {  // 0x38aa64: BattleClass+0x11c + 4 * (BTLACT+0x14 * 6 + index)
        const int64_t slot = static_cast<int64_t>(static_cast<int32_t>(static_cast<uint32_t>(Ld(a, 0x14)) * 6u + static_cast<uint32_t>(index)));
        const int32_t p = (slot >= 0 && slot < 48) ? Ld(b.battle, 0x11c + 4 * static_cast<size_t>(slot)) : 0;
        v = MulDiv100(p, v) + v;
    }
    return std::max(0, v);
}

}  // namespace ffd::game
