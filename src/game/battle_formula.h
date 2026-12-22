// battle_formula.h -- BattleClass arithmetic with no engine dependencies, so
// the parity test (tools/parity/emu_battle.py) can compare it with the
// original ARM64 code run under emulation, input for input.
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <cstdint>

namespace ffd::game {

// CalcPhysicAttackDmg @ 0x39eb9c..0x39f150, the plain path (no statuses,
// elements, killer bits or field revisions: their factors are neutral).
struct PhysicalInput {
    bool src_party = true;
    int src_attack = 0;     // BTLACT +0x4c
    int src_mult = 64;      // w21: party max(64, 4 * (3 STR' + Lv)), monster byte * 64
    bool src_back_row = false;
    bool dst_party = false;
    int dst_defence = 0;    // +0x58
    int dst_vitality = 0;   // +0x40 (party targets)
    int dst_phys_pct = 100; // +0x148
    bool dst_back_row = false;
    bool dst_defending = false;  // +0xb8 bit 20
    bool ranged = false;    // !IsAtkRangeBack
};
// The bound passed to GameClass::Rand for the damage roll.
int PhysicalRandBound(int attack);
// The damage for a Rand() result `roll` in [0, PhysicalRandBound(attack)).
int CalcPhysicalDamage(const PhysicalInput &in, int roll);
// Party attacker multiplier (0x39eecc..0x39f06c): max(64, 4 * (3 STR' + Lv)).
int PartyAttackMult(int str_adjusted, int level);
// IsPhysicAttackHit @ 0x39eac4: hit when Rand(10000) <= this.
int PhysicalHitChance(int accuracy, int evasion);
// CalcMyTimer @ 0x38a830 (statuses neutral).
int CalcMyTimer(int speed, int base, int agility);
// GameClass::CalcParamLimitAdjust @ 0x3e6718.
int LimitAdjust(int v);
// BattleClass::InitBtl @ 0x383f60..0x383f74: BattleClass+0x7de0 (the ATB
// speed CalcMyTimer multiplies by) = s32 table 0x318780 = {60, 76, 90, 100,
// 112, 124} indexed by the config battle speed (GameClass+0x1a150, 0..5; the
// menu shows 1..6, InitGameData default 2). Verified under unicorn with a
// write-watch on +0x7de0 (tools/parity/emu_speed.py).
int AtbSpeed(int battle_speed);


// ---------------------------------------------------------------------------
// BattleClass::CalcMagicDmg @ 0x3a03c4..0x3a0a4c, instruction for
// instruction. The callees are separate functions, passed in through
// MagicHooks so the parity test can feed the original's own results:
//   GetCharacterParam(act, 4, k) @ 0x38bd94, CalcElementPoint(dst, element,
//   true), CalcRevisionDmg(src, dmg, false), GameClass::Rand, and formula 8's
//   SetUseWeaponParam(src, src+0x174) + CalcPhysicAttackDmg(src, dst, power).
// The return value is negative for damage, positive for healing (the element
// point's sign: an absorbing target heals).
struct MagicRecord {  // GameClass::GetMgcData (0x58-byte records, LoadMagicData)
    int school = 0;   // u8 +0x10
    int kind = 0;     // u16 +0x24 (3: no magic-defence step)
    int source = 0;   // u16 +0x26 (2: formulas 3..5 read the target)
    int formula = 0;  // s16 +0x28 (1..8)
    int power = 0;    // s16 +0x2a
    int mult = 0;     // s16 +0x2c
    int element = 0;  // u8 +0x3d
    int flags = 0;    // u16 +0x42
};
struct MagicAct {     // the BTLACT fields CalcMagicDmg reads
    int exists = 1;       // u8 +0x0
    int side = 0;         // +0x14 (0 party)
    int level = 1;        // +0x28
    int max_hp = 0;       // +0x2c
    int hp = 0;           // +0x30
    int mdef = 0;         // +0x60
    uint32_t b4 = 0;      // +0xb4
    uint32_t b8 = 0;      // +0xb8 (written: |= 0x8000 / 0x4000)
    uint32_t c0 = 0;      // +0xc0 (written: |= 0x2000000)
    int fixed = 0;        // u8 +0x154 -> +0x158 is the damage
    int fixed_dmg = 0;    // +0x158
    int act_type = 0;     // +0x468 (2: an item)
    int item = 0;         // +0x470
    int last_stand = 0;   // u8 +0x631: damage = 1 - target HP
    int elem_pct = 32;    // +0x14c (BTLACT::Init: 32 = x1)
    int dmg_pct = 100;    // +0x150
    int magic_boost = 0;  // MEMBER_STATUS (+0x8) +0x198
};
struct MagicTarget {      // BattleClass+0x7f10 target list entries
    bool present = false;
    uint32_t b4 = 0, b8 = 0;
};
struct MagicBattle {
    int field_rev = 0;                 // BattleClass+0x11c
    int target_count = 0;              // BattleClass+0x7f08
    MagicTarget targets[16];
};
struct MagicHooks {
    virtual ~MagicHooks() = default;
    virtual int CharParam(bool of_src, int k) = 0;  // GetCharacterParam(act, 4, k)
    virtual int ElementPoint(int element) = 0;      // CalcElementPoint(dst, element, true)
    virtual int Revision(int dmg) = 0;              // CalcRevisionDmg(src, dmg, false)
    virtual int Rand(int n) = 0;                    // GameClass::Rand
    virtual int Physical(int power) = 0;            // formula 8
    virtual int ItemPower(int item) = 0;            // GetItemData(item) u8 +0x1e
};
int CalcMagicDamage(const MagicRecord &m, MagicAct &src, const MagicAct &dst, const MagicBattle &b, MagicHooks &h);

// BattleClass status / element terms, ported on raw images: `act` is a
// BTLACT (0x840 bytes; little-endian s32 fields), `battle` the BattleClass
// bytes these read (+0x11c s32[?][6] party parameter percentages indexed by
// BTLACT+0x14 * 6 + index, +0x154 / +0x158 / +0x15c the battle-wide
// element boost), `member` the MEMBER_STATUS a party BTLACT points at (+8).
struct BtlImage {
    uint8_t *act = nullptr;           // BTLACT, writable (+0xbc / +0xc0 flags)
    const uint8_t *battle = nullptr;  // BattleClass (at least 0x1e0 bytes)
    const uint8_t *member = nullptr;  // [BTLACT+8] (party actors), or nullptr
};
// BattleClass::CalcElementPoint(BTLACT &, int, bool) @ 0x39e54c..0x39e6ac:
// the element multiplier in 16ths (16 = x1, 24 weak, 8 resist, 0 immune,
// negative = absorb); with `reflect` and BTLACT+0xb8 bit 22 the matching
// +0x220 mode (1 weak .. 4 absorb) forces that step and sets +0xbc 0x1000.
int CalcElementPoint(BtlImage b, int element, bool reflect);
// BattleClass::CalcRevisionDmg(BTLACT &, int, bool) @ 0x39e6d4..0x39e7f4:
// the target's damage revisions (physical: +0xb4 bit 9 x1.5, bit 14 /2,
// 0x30 -> 0; magic: bit 3 /2, bit 14 /2, 0x20 -> 0), a party member's
// MEMBER_STATUS +0x184 / +0x188 % (clamped 0..200), +0xba bit 3 (+0x200 %,
// sets +0xc0 bit 31) and the +0xa8 %.
int CalcRevisionDmg(BtlImage b, int dmg, bool physical);
// BattleClass::GetCharacterParam(BTLACT &, int, int) @ 0x38a908..0x38aaa0
// (jump table 0x318118): k 0 +0x28, 1 +0x3c, 2 +0x4c, 3 +0x44, 4 +0x48,
// 5 +0x138, 6 +0x68, 7 +0x40, with the status percentage boosts
// (+0xb8 bit 26 / +0xc0 bits 2..4) and, for index >= 0, the BattleClass
// +0x11c percentage; never below 0.
int GetCharacterParam(BtlImage b, int index, int k);

// FieldClass::SetMemberCondition(MEMBER_STATUS *, int, bool, bool)
// @ 0x3d5a24..0x3d5a80: +0x120 |= bits (set) or &= ~bits; with `fix`, a KO
// (0x80) or stone (0x40) member loses bits 0x203d and a KO member's HP
// (+0x118) becomes 0, else HP 0 becomes 1.
inline void SetMemberCondition(uint32_t &cond, int &hp, uint32_t bits, bool set, bool fix) {
    cond = set ? (cond | bits) : (cond & ~bits);
    if (!fix) return;
    if (cond & 0xc0) {
        const uint32_t before = cond;
        cond &= ~0x203du;
        if (before & 0x80) hp = 0;
    } else if (hp == 0) {
        hp = 1;
    }
}

}  // namespace ffd::game
