// scenario_data.h -- GameClass::LoadScenarioData (Milestone 88): the scenario table of boot_data.dat.
//
//   GameClass::LoadScenarioData(char*)   @ 0x3def44..0x3df604
//
// LoadBootData @ 0x3dd2d0 hands it the whole boot_data.dat; the section offset is the s32 at +4. The section: s16 BE
// count, then one record per scenario: four Pascal strings (u8 length + bytes), s16 BE x3, u8 flags (bit 7 / bit 3 also
// set bit `scenario` of GameClass+0x1a0e8 / +0x1a0ec), u8 group, u8, u32 BE x2, u8; the current scenario's record
// (GameClass+0x19fe0, zeroed first: always scenario 0) carries 0x2e more bytes, the start data (+0x1a0ac the start
// map, the colours, ...). The per-scenario values go into twelve _MALLOC'd s32 tables (the first three are allocated
// count * 8 bytes and left unwritten); GameClass+0x1a050 is the group table GameClass::LoadStoryGameData reads.
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace ffd::game::scen {

constexpr int32_t kBase = 0x19fdc;  // GameClass+kBase .. +kEnd
constexpr int32_t kEnd = 0x1a130;

// The twelve table pointer slots (GameClass+), in _MALLOC order.
constexpr std::array<int32_t, 12> kTableSlots = {0x19ff0, 0x19ff8, 0x1a000, 0x1a050, 0x1a058, 0x1a0f0,
                                                 0x1a0f8, 0x1a100, 0x1a118, 0x1a120, 0x1a128, 0x1a108};
enum Table : size_t { kGroupTable = 3 };

struct ScenarioData {
    std::array<uint8_t, kEnd - kBase> m{};  // GameClass+0x19fdc..+0x1a130 (the pointer slots stay as they were)
    std::array<std::vector<int32_t>, 12> t;  // the tables (kTableSlots order)
    // GameClass+0x34448 / +0x34450: the reader's data pointer (NULL at the end) and position (-1 at the end).
    bool reader_set = false;
    int32_t reader_pos = 0;
    int32_t field_e470 = 0;  // GameClass+0x43540 (FieldClass+0xe470: the scenario's group)
    int32_t field_e474 = 0;  // GameClass+0x43544 (FieldClass+0xe474: the group g)
    int32_t sprintf_arg = -1;  // the debug _sprintf's argument (the start data's byte +4)

    int32_t Word(int32_t off) const;  // the s32 at GameClass+off
    void SetWord(int32_t off, int32_t v);
    int32_t count() const { return Word(0x19fdc); }
    // The scenario -> group table (GameClass+0x1a050); -1 outside it.
    int32_t Group(int32_t scenario) const;
    int32_t start_map() const { return Word(0x1a0ac); }
};

// GameClass::LoadScenarioData(boot_data). `boot` must hold the section the s32 at +4 points to.
void LoadScenarioData(ScenarioData &s, const uint8_t *boot);

// The scenario words FieldClass::LoadMap / LoadData keep in step: GameClass+0x19fe0 (the scenario, variable 5:0),
// +0x19fe4 (the highest scenario reached), +0x19fe8 (the scenario whose data is loaded).
struct StoryWords {
    int32_t g19fe0 = 0;
    int32_t g19fe4 = 0;
    int32_t g19fe8 = 0;
};

class StoryHost {
public:
    virtual ~StoryHost() = default;
    virtual void Sprintf(int32_t scenario) = 0;  // GameClass::_sprintf(debug format 0x7246f, FieldClass+0xe464)
    // GameClass::LoadStoryGameData() (VERIFIED, game/field_tick.cpp): +0x19fe8 = +0x19fe0, the group registers.
    virtual void LoadStoryGameData(StoryWords &w) = 0;
};

// FieldClass::LoadData's / LoadMap's scenario check: a FieldClass+0xe464 (variable 5:3) other than +0x19fe8 becomes
// the scenario and its data is loaded; +0x19fe4 = max(+0x19fe4, max(+0x19fe0, +0x19fe8)).
void SyncStory(StoryHost &h, int32_t e464, StoryWords &w);

// The mutation canary (tools/parity/emu_scen.py): a deliberately broken port.
extern bool g_scen_canary;

}  // namespace ffd::game::scen
