// battle_data.h -- enemy formations and monster records for BattleClass.
//
// form.bin (BattleClass::LoadFormation @ 0x3aba3c; the BufferControl at
// GameClass+0x4df58): u32le count, u32le chapter_offset[count]. Chapter
// block: u16be formation_offset[] (from the chapter block, 0 = none).
// Formation:
//   u8 no_escape, s16be battle_script (bsc.dat id, 0 none), u8 n,
//   n x {s16be monster, s16be x, s16be y, u8 flags}   (BattleClass+0x6cf0)
//   u8 m, m x {u8, u8, s16be}                          (party layout, unused)
//
// boot_data.dat monster table (GameClass::LoadMonsterData @ 0x3df604): s32le
// at +0x24 -> s16be count, then per monster: u8 name_length (0xff = empty
// record, 1 byte), name, 64 bytes:
//   +0 u8 level  +1 u8  +2 u32be hp  +6 u32be exp  +10 u32be gil  +14 u8
//   +15 u8 stats[18]: [0] attack [1] hits [2] accuracy [3] defence
//       [4] magic defence ... [9] agility [10] magic
//   ... +56 s16be image (>= 0x200: party chara image - 0x200), +59 u8 palette
// (field use verified: 1 Goblin -> mon0_0.dat, 48 "???" (Glaive, the
// Prologue sparring match) -> chara image 20).
// Names: system_message.dat table 12, message = monster id.
//
// This software may be modified and distributed under the terms of the MIT license.

#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ffd::fs {

struct FormationEnemy {
    int monster = 0, x = 0, y = 0, flags = 0;
};

struct MonsterData {
    bool valid = false;
    int level = 1;
    int hp = 1, gil = 0, exp = 0;
    // Battle stats (GameClass::GetEnemyData record +0x19.., copied into
    // BTLACT by BattleClass::SetBtlEnemyParam @ 0x39b1ac): ATK (+0x4c),
    // attack multiplier (+0x50: CalcPhysicAttackDmg scales by mult * 64 /
    // 4096), ACC (+0x54), DEF (+0x58), EVA (+0x5c), MDEF (+0x60), MEVA
    // (+0x64), physical damage taken % (+0x148), AGI (+0x68).
    int attack = 1, attack_mult = 1, accuracy = 90, defence = 0, evasion = 0, magic_defence = 0, magic_evasion = 0;
    // AGI (+0x68) = agility + Rand(agility_max - agility + 1) when max > min;
    // magic power (+0x44 / +0x48).
    int physical_pct = 100, agility = 5, agility_max = 5, magic = 0;
    // Record +0x21 -> BTLACT +0x150 (magic damage taken %, SetBtlEnemyParam
    // @ 0x39b2e0); `magic` (+0x24) -> BTLACT +0x44 and +0x48 (the INT / MND
    // GetCharacterParam reads), magic_defence (+0x1e) -> +0x60.
    int magic_pct = 100;
    int image = 0, palette = 0;  // image >= 0x200: party chara (fldchr<n>_0_1)
};

// GameClass::ReadLevelData @ 0x3ddb18: boot_data.dat section [0x20] ..
// [0x24] (u16 count, then 9-byte records). GetLvParam @ 0x3e35d0 reads
// record (level - 1): +2 s16 HP, +4 s16 MP, +6 u8 stat, +7 u32 total EXP
// (all big-endian). AddExp @ 0x3e6930 caps EXP at level 99's.
struct LevelRecord {
    int hp = 0, mp = 0, stat = 0;
    int64_t exp = 0;  // total EXP to reach this level
};

class LevelTable {
public:
    void Load(const std::vector<uint8_t> &levels);
    // Record for `level` (1-based, clamped to the table).
    const LevelRecord &Get(int level) const;
    int max_level() const { return static_cast<int>(levels_.size()); }
    bool empty() const { return levels_.empty(); }

private:
    std::vector<LevelRecord> levels_;
};

class MonsterTable {
public:
    void Load(const std::vector<uint8_t> &monsters);
    const MonsterData *Get(int id) const;
    size_t size() const { return monsters_.size(); }

private:
    std::vector<MonsterData> monsters_;
};

}  // namespace ffd::fs
