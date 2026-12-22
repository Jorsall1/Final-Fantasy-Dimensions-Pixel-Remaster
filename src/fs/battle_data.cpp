// battle_data.cpp -- see battle_data.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: GLUE views of the verified tables

#include "fs/battle_data.h"

#include <algorithm>

#include <cstring>

namespace ffd::fs {

namespace {

// PARITY: GLUE-ADAPTER byte reader
int S16Be(const std::vector<uint8_t> &b, size_t o) {
    return o + 2 <= b.size() ? static_cast<int16_t>((b[o] << 8) | b[o + 1]) : 0;
}

}  // namespace

// PARITY: GLUE-ADAPTER the fields of ReadLevelData's records (ability::ReadLevelData, VERIFIED; emu_leaf compares every field)
void LevelTable::Load(const std::vector<uint8_t> &levels) {
    levels_.clear();
    const int count = std::min<int>(99, S16Be(levels, 0));
    for (int i = 0; i < count; ++i) {
        const size_t r = static_cast<size_t>(i) * 9;
        if (r + 11 > levels.size()) break;
        LevelRecord l;
        l.hp = S16Be(levels, r + 2);
        l.mp = S16Be(levels, r + 4);
        l.stat = levels[r + 6];
        l.exp = (static_cast<int64_t>(levels[r + 7]) << 24) | (levels[r + 8] << 16) | (levels[r + 9] << 8) | levels[r + 10];
        levels_.push_back(l);
    }
}

// PARITY: GLUE-ADAPTER record lookup
const LevelRecord &LevelTable::Get(int level) const {
    static const LevelRecord kNone;
    if (levels_.empty()) return kNone;
    return levels_[static_cast<size_t>(std::clamp(level, 1, max_level()) - 1)];
}

// The port's view of the verified monster records (ability::Tables: [GameClass+..], 0x50 bytes each; an empty record is
// all zero).
// PARITY: GLUE-ADAPTER record fields of the VERIFIED LoadMonsterData table (emu_btlcmd)
void MonsterTable::Load(const std::vector<uint8_t> &monsters) {
    monsters_.clear();
    const auto u16 = [](const uint8_t *p) { return p[0] | (p[1] << 8); };
    const auto s32 = [&u16](const uint8_t *p) {
        return static_cast<int>(static_cast<uint32_t>(u16(p)) | static_cast<uint32_t>(u16(p + 2)) << 16);
    };
    for (size_t i = 0; (i + 1) * 0x50 <= monsters.size(); ++i) {
        const uint8_t *r = &monsters[i * 0x50];
        MonsterData m;
        m.valid = std::any_of(r, r + 0x50, [](uint8_t b) { return b != 0; });
        if (m.valid) {
            m.level = r[0x08];
            m.hp = s32(r + 0x0c);
            m.exp = s32(r + 0x10);
            m.gil = s32(r + 0x14);
            m.attack = r[0x19];
            m.attack_mult = r[0x1a];
            m.accuracy = r[0x1b];
            m.defence = r[0x1c];
            m.evasion = r[0x1d];
            m.magic_defence = r[0x1e];
            m.magic_evasion = r[0x1f];
            m.physical_pct = r[0x20];
            m.magic_pct = r[0x21];
            m.agility = r[0x22];
            m.agility_max = r[0x23];
            m.magic = r[0x24];
            m.image = u16(r + 0x46);
            m.palette = r[0x49];
        }
        monsters_.push_back(m);
    }
}

// PARITY: GLUE-ADAPTER record lookup
const MonsterData *MonsterTable::Get(int id) const {
    if (id < 0 || static_cast<size_t>(id) >= monsters_.size() || !monsters_[static_cast<size_t>(id)].valid) return nullptr;
    return &monsters_[static_cast<size_t>(id)];
}

}  // namespace ffd::fs
