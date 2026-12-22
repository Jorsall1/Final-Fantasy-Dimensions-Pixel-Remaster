// save_bin.h -- the original's save.bin: the slot image, the suspend (quick save) image, the slot summaries and the
// system block (Milestone 108).
//
//   FieldClass::SaveData(char*, int)                  @ 0x3b0bac..0x3b1060
//   FieldClass::LoadData(char*, int)                  @ 0x3b1060..0x3b15bc
//   FieldClass::SaveResumeData(char*, int)            @ 0x3b15bc..0x3b1788
//   FieldClass::LoadResumeData(char*, int)            @ 0x3b179c..0x3b1994
//   GameClass::GetMemberDataSavePos(int)          @ 0x3f0268..0x3f0274 (kMemberStep)
//   GameClass::ReadMemberData(MEMBER_STATUS&, char*, int) @ 0x3f0274..0x3f08ac
//   GameClass::SetMemberData(MEMBER_STATUS&, char*, int)  @ 0x3f08ac..0x3f0d20
//   GameClass::SetGameData(char*)                     @ 0x3f0d20..0x3f149c
//   GameClass::GetGameData(char*)                     @ 0x3f149c..0x3f1c8c   (LoadGameData(char*) @ 0x3f1ea4 jumps to it)
//   GameClass::SaveGameData(int)                      @ 0x3eddd4..0x3edef0
//   GameClass::SwapSaveData(int, int)                 @ 0x3edef0..0x3ee09c
//   GameClass::LoadGameData(int)                      @ 0x3ee09c..0x3ee190
//   GameClass::LoadSuspendData()                      @ 0x3ee190..0x3ee270
//   GameClass::DeleteSaveData(int)                    @ 0x3ee270..0x3ee314
//   GameClass::SaveSuspendData()                      @ 0x3f1c8c..0x3f1db0
//   GameClass::LoadSaveSlotInfo(int) / (int, char*)   @ 0x3f1db0..0x3f1ea4 / 0x3f1ea8..0x3f21a4
//   GameClass::LoadSaveInfo()                         @ 0x3e0c3c..0x3e0df0
//   GameClass::IsSusupendSaveEnable / IsSaveEnable()  @ 0x3e0df0..0x3e0e08 / 0x3e0e08..0x3e0f00
//   GameClass::InitSystemSaveBuffer / FlushSystemSave @ 0x3d9864..0x3d9934 / 0x3d8590..0x3d8600
//   GameClass::Save(int, int) / GetSystemSave(int)    @ 0x3d9a04..0x3d9a9c / 0x3eaea8..0x3eaebc
//
// save.bin is 260,000 bytes: the system block (0x40 bytes: [0..3] "FJ00", [5] 3 = the slots are valid, [0xd] the last
// slot used), 0x80 + n * 0x3b5c the slots 0..14, 0x37ae4 the suspend image (slot 15, 0x5a9d bytes: a slot image, then
// the 64 charas). Everything is big endian. Byte 0 of a slot: 3 used, 0 empty; byte 0x3b5b: the sum of the bytes before.
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "game/field_var.h"
#include "game/member_ability.h"

namespace ffd::game::savebin {

constexpr int32_t kFileSize = 260000;   // makeSaveFile("save.bin", 260000) (GameClass::Initialize, step 1)
constexpr int32_t kSlotBase = 0x80;
constexpr int32_t kSlotSize = 0x3b5c;
constexpr int32_t kSuspendSlot = 15;
constexpr int32_t kSuspendSize = 0x5a9d;
constexpr int32_t kSlots = 16;
constexpr int32_t kMemberStep = 0xd1;   // GetMemberDataSavePos @ 0x3f0268..0x3f0274
constexpr int32_t kItems = 0x280;

// The GameClass / FieldClass words the images hold. `g` (the records, money, parties, party-wide tables, job bits,
// memory words) and `v` (the flag / variable region) are the shared verified states.
struct Game {
    ability::GameState &g;
    fieldvar::State &v;
    // GameClass+
    int32_t w19fdc = 0;        // the number of scenarios
    const int32_t *scenario_flags = nullptr;  // [+0x1a108], one word per scenario
    int32_t w19fe0 = 0, w19fe4 = 0, w19fe8 = 0;  // the scenario, the highest one, the loaded one
    int64_t play_ms = 0;       // +0x1a130
    int32_t bgm_volume = 0, se_volume = 0, w1a140 = 0, w1a144 = 0, fix_screen = 0;  // +0x1a138 .. +0x1a148
    std::array<int32_t, 5> config{};  // +0x1a14c .. +0x1a15c (battle mode, speed, ...)
    int32_t w1a170 = 0, w1a174 = 0, w1a178 = 0;
    std::array<std::array<int32_t, kItems>, 3> count{};  // +0x21734 + bag * 0xa00
    std::array<std::array<int32_t, kItems>, 3> order{};  // +0x23534 + bag * 0xa00
    std::array<uint8_t, 3> entry{};                      // +0x2172c
    std::array<int32_t, 4> degeon{};                     // +0x25348 map, +0x2534c x, +0x25350 y, +0x25354 layer / dir
    // FieldClass+
    uint8_t timer_flags = 0;   // +0
    int32_t timer = 0;         // +4
    int32_t map_name = 0;      // +0x5b4
    int32_t ad0 = 0;           // the live encounter ratio
    int32_t ae8 = 0;           // the encounter effect's kind
    int32_t map = 0;           // +0xdc10
    int32_t bgm = 0;           // +0xdc58
    std::array<int32_t, 64 * 50> chara{};     // +0xc68: 64 records of 0xc8 bytes
    std::array<int32_t, 64 * 32> commands{};  // +0x7a68: 64 command lists of 32 words
    int32_t look = 0;          // +0x9d78
};

// One slot of the file list (GameClass+0x4e104 + n * 0x28, +0x4e384 + n * 0x20, +0x4e584 + n * 0x2620).
struct SlotInfo {
    int32_t used = 0;       // +0
    int32_t seconds = 0;    // +4
    int32_t money = 0;      // +8
    int32_t wc = 0;         // +0xc (never written)
    int32_t map_name = 0;   // +0x10
    int32_t scenario = 0;   // +0x14: the title's scenario (the last one open before the slot's)
    int32_t scenario_max = 0;  // +0x18
    int32_t flags = 0;      // +0x1c
    int32_t w20 = 0;        // +0x20
    int32_t w24 = 0;        // +0x24
    std::array<int32_t, 8> member{};
    std::array<ability::MemberImage, 8> status{};
};

// The cached system block (GameClass+0x17570 pointer, +0x17580 dirty).
struct System {
    bool loaded = false;
    std::array<uint8_t, 0x40> b{};
    uint8_t dirty = 0;
};

class Host {
public:
    virtual ~Host() = default;
    virtual std::vector<uint8_t> LoadFile() = 0;                                // loadSaveFile("save.bin")
    virtual bool WriteFile(int32_t off, const uint8_t *data, int32_t len) = 0;  // GameClass::saveData("save.bin", ...)
    virtual void Time(int32_t out[6]) = 0;                                      // gmtime(time()): year, month, day, h, m, s
    virtual void LoadStoryGameData(Game &s) = 0;                                // GameClass::LoadStoryGameData
    virtual void SetVolumes(int32_t bgm, int32_t se, bool fix) = 0;             // SetBGMVolume / SetSEVolume / SetFixScreen
};

struct Slots {
    std::array<SlotInfo, kSlots> info{};
    System sys;
};

void SaveData(const Game &s, uint8_t *buf, int32_t pos);
void LoadData(Host &h, Game &s, const uint8_t *buf, int32_t pos);
void SaveResumeData(const Game &s, uint8_t *buf, int32_t pos);
void LoadResumeData(Game &s, const uint8_t *buf, int32_t pos);
void SetMemberData(const ability::MemberImage &m, uint8_t *buf, int32_t pos);
void ReadMemberData(ability::GameState &g, ability::MemberImage &m, const uint8_t *buf, int32_t pos);
void SetGameData(Host &h, const Game &s, uint8_t *buf);
bool GetGameData(Host &h, Game &s, const uint8_t *buf);

bool LoadSaveSlotInfo(Game &s, Slots &t, int32_t slot, const uint8_t *buf);
bool LoadSaveSlotInfo(Host &h, Game &s, Slots &t, int32_t slot);
bool LoadSaveInfo(Host &h, Game &s, Slots &t);
bool IsSaveEnable(const Slots &t);
bool IsSusupendSaveEnable(const Slots &t);
bool SaveGameData(Host &h, Game &s, Slots &t, int32_t slot);
bool SwapSaveData(Host &h, Game &s, Slots &t, int32_t a, int32_t b);
bool LoadGameData(Host &h, Game &s, Slots &t, int32_t slot);
bool SaveSuspendData(Host &h, Game &s);
bool LoadSuspendData(Host &h, Game &s);
bool DeleteSaveData(Host &h, Slots &t, int32_t slot);

void InitSystemSaveBuffer(Host &h, System &y);
bool FlushSystemSave(Host &h, System &y);
bool Save(Host &h, System &y, int32_t pos, int32_t value);
int32_t GetSystemSave(const System &y, int32_t pos);

extern bool g_canary;  // tools/parity: a member's job points are read little endian

}  // namespace ffd::game::savebin
