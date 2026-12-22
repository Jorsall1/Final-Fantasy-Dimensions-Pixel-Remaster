// item_data.h -- items (boot_data.dat) and their field / battle effects.
//
// GameClass::LoadItemData @ 0x3ddbf4 reads boot_data.dat section [0x14] ..
// [0x18]: u16 BE count (640), then per item two length-prefixed Shift-JIS
// strings (debug names) and 0x36 fixed bytes, unpacked into 0x60-byte
// records. Fields used here (offsets into the fixed bytes):
//   +0     u8  kind: 0 consumable, 1..15 weapons (1 dagger, 2 sword, ...),
//              16 shield, 17..19 headgear, 20..22 body armour, 23 accessory,
//              25 key item
//   +1     u32 price (BE)
//   +10    u8  consumables: the magic record they cast, 256 + this
//   +32    u8  weapon ATK / armour DEF       +33 u8 weapon accuracy / EVA
//   +34    u8  armour magic defence          +35 u8 armour magic evasion
//   +36..+40 s8 STR AGI VIT INT MND bonus (record +0x30.., added by
//              GameClass::SetMemberEquipStatus @ 0x3e4040; Battle Boots +2)
// (unpacked record +0x28.. as s16; SetMemberEquipStatus adds a weapon's
// +0x28 / +0x2a to its hand's ATK / ACC and armour's four to DEF / EVA /
// MDEF / MEVA).
// Names: system_message.dat table 6, {name, description} per language.
// The cast magic (boot_data.dat section [0x08], 512 records, same layout
// with 54 fixed bytes): +15 target stat (1 HP, 2 MP), +18 formula,
// +19 power, +20 multiplier; formula 6 restores power * multiplier
// (Potion 2 x 50 = 100 HP, Hi-Potion 500, X-Potion 2000, Ether 50 MP,
// Dry Ether 150), +27 = 3 restores everything (Elixir), +34 bit 7 revives
// (Phoenix Down).
//
// This software may be modified and distributed under the terms of the MIT license.

#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace ffd::fs {

enum class EquipSlot : uint8_t { Weapon = 0, Shield = 1, Head = 2, Body = 3, Accessory = 4 };
constexpr int kEquipSlots = 5;

struct ItemEffect {
    int hp = 0, mp = 0;     // amount restored
    bool full = false;      // Elixir: HP and MP to the maximum
    bool revive = false;    // Phoenix Down
};

struct ItemData {
    int id = 0;
    int kind = -1;          // -1 = no such item
    int price = 0;
    int power = 0;          // weapon ATK / armour DEF
    int accuracy = 0;       // weapon accuracy / shield evasion
    int magic_def = 0;
    int magic_eva = 0;
    int stat_bonus[5] = {0, 0, 0, 0, 0};  // STR AGI VIT INT MND
    int magic = -1;         // consumables: magic record cast
    ItemEffect effect;
    bool consumable() const { return kind == 0; }
    bool key_item() const { return kind == 25; }
    // Equipment slot, or -1.
    int slot() const {
        if (kind >= 1 && kind <= 15) return 0;
        if (kind == 16) return 1;
        if (kind >= 17 && kind <= 19) return 2;
        if (kind >= 20 && kind <= 22) return 3;
        if (kind == 23) return 4;
        return -1;
    }
};

// Magic records (boot_data.dat section [0x08]..[0x0c], 54 fixed bytes; ids
// 0..255 spells, 256.. item effects; names in system_message table 8).
// Fields used: +0 school (1 white, 2 black), +1 level, +7 MP cost, +15 1
// HP effect / 2 MP, +16 2 restore / 1 damage, +18 formula (CalcMagicDmg
// @ 0x3a03c4: 1 INT-scaled, 2 MND-scaled, 6 fixed +19 * +20), +19 power,
// +31 element bits (1 fire, 2 ice, 4 lightning). Cure: white Lv1 4 MP
// restore power 20 (MND); Fire: black Lv1 5 MP damage power 14 (INT).
struct MagicData {
    int id = 0;
    int school = 0, level = 0, mp = 0;
    int effect = 0;    // 1 HP, 2 MP, 0 status only (Libra, Poisona, ...)
    bool restore = false;
    int formula = 0;   // 1 INT, 2 MND, 6 fixed
    int power = 0, power2 = 0, element = 0;
    // The GetMgcData record fields CalcMagicDmg reads (LoadMagicData @
    // 0x3de088; offsets checked for all 512 records against the emulated
    // table, tools/parity/emu_magic.py): +0x10 school = fixed[0], +0x24 kind
    // = [16], +0x26 source = [17], +0x28 formula = [18], +0x2a power = [19],
    // +0x2c mult = [20] (`power2`), +0x3d element = [31], +0x42 flags = u16
    // big-endian [35..36].
    int kind = 0, source = 0, flags = 0;
};

class MagicTable {
public:
    bool Parse(const std::vector<uint8_t> &boot_data, std::string *error);
    const MagicData *Get(int id) const {
        return id > 0 && static_cast<size_t>(id) < magic_.size() ? &magic_[static_cast<size_t>(id)] : nullptr;
    }
    size_t size() const { return magic_.size(); }
    // boot_data.dat section [0x28]..[0x2c] (GameClass+0x4de68, read by
    // IsMagicLearn @ 0x3e3f9c): s16be count, then {s16be magic, s16be
    // grants} -- a magic counts as learned when `grants` is.
    const std::vector<std::pair<int, int>> &links() const { return links_; }

private:
    std::vector<MagicData> magic_;
    std::vector<std::pair<int, int>> links_;
};

class ItemTable {
public:
    void Load(const std::vector<uint8_t> &items, const std::vector<uint8_t> &magic);
    const ItemData *Get(int id) const;
    size_t size() const { return items_.size(); }

private:
    std::vector<ItemData> items_;
};

}  // namespace ffd::fs
