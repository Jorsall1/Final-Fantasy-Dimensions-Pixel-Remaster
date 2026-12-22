// save_data.h -- the save files of the port's earlier builds (up to Milestone 107), read only: game/save_live.cpp turns
// them into files of the original's save.bin once.
//
//   file01.dat .. file16.dat (slots 0..15) and quick.dat (slot 100): "FFDS", u32 version (4 .. 10), little-endian fields
//   (see save_data.cpp); older still, save.dat = file01.dat.
//
// This software may be modified and distributed under the terms of the MIT license.

#pragma once

#include <array>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

#include "game/battle_system.h"
#include "game/field_event.h"

namespace ffd::game {

constexpr int kSaveFiles = 16;    // File 1..16 = slots 0..15
constexpr int kQuickSlot = 100;   // the quick save

struct SaveGame {
    int chapter = 0;
    int map = 0, layer = 0, x = 0, y = 0, dir = 1;
    uint64_t play_ticks = 0;
    bool battle_wait = false;
    int encount_effect = 0;
    bool view_3d = false;  // FieldClass view mode (+0xaf0) with its tilt / zoom
    int oblique = 40, zoom = 3072;
    EventSystem::Snapshot script;
    // The members decoded (the file list's leader numbers; saves before version 10: the only member data).
    std::deque<PartyMemberState> members;
    // Version 10: the MEMBER_STATUS records (BattleSystem::records) and GameClass+0x1a17c.
    bool has_records = false;
    int32_t member_count = 0;
    std::array<ability::MemberImage, ability::kRosterSize> records{};
    // Field chara image of each party slot (-1 empty): the file list's
    // portraits (version 5).
    std::array<int, 5> party_images{{-1, -1, -1, -1, -1}};
    std::string leader_name;  // the first party member's display name (version 5)
};

std::string OldSavePath(int slot);
std::vector<int> OldSaves();                // the ones that exist
bool ReadOldSave(int slot, SaveGame *out, std::string *error);
void RetireOldSave(int slot);               // renames it to <name>.old

}  // namespace ffd::game
