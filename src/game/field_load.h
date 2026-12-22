// field_load.h -- FieldClass's map loading records, ENCOUNT and the map change request (Milestone 104).
//
// Verified 1:1 against libjniproxy.so under unicorn (tools/parity/emu_fieldefc.py):
//   FieldClass::LoadChipImage(int, int, int)          @ 0x3bb5e0..0x3bb768 (the chip image slots F+0xdab0)
//   FieldClass::LoadChipAttribute(char*, int, int)    @ 0x3bb8e8..0x3bba68 (capk.dat: the records [F+0xdaf0][slot])
//   FieldClass::LoadEncountData(char*, int, int)      @ 0x3bb768..0x3bb8d8 (the areas [F+0xac8])
//   FieldClass::ScriptEncount(char*)                  @ 0x3bcd6c..0x3bd00c
//   BattleClass::InitDropData() / InitAppearEnemy()   @ 0x39c920..0x39c950 / 0x382418..0x382448
//   BattleClass::LoadFormation(int)                   @ 0x3aba3c..0x3abcd0 (form.bin)
//   FieldClass::SetMapChange(int x6, bool x2)         @ 0x3afde4..0x3aff88
//   FieldClass::FieldMapStart / SetMapChangeSelect x 2 / FieldMapLoad / FieldMapContinue / SetMapChangeLoad /
//     SetMapChangeContinue / SetMapChangeReload       @ 0x3afd10..0x3afdd4, 0x3aff88..0x3affcc, 0x3b1994..0x3b1a84
// FieldClass::LoadMapInfo @ 0x3bb03c's fields are compared on every shipped map with fs::ParseMapInfo's.
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace ffd::game::fieldload {

// The parity canary: the encounter areas one cell wide of the clamp, ENCOUNT's flag bit 2 lost, SetMapChange's reload
// flag inverted.
extern bool g_canary;

// F+0xdab0 + 0x10 * slot: the chip image a slot holds.
struct ChipImage {
    int32_t image = 0, palette = 0, w8 = 0, disposed = 0;
};
struct ChipHost {
    virtual ~ChipHost() = default;
    virtual bool FileExists(int32_t image, int32_t palette) = 0;  // GameClass::isFileExist("mc<image>_<palette>.dat")
    // MtxTexture::LoadTextureFromICPFile into GetTexture(slot + 0x6c) ("mc<image>_0.dat" when `plain`).
    virtual void LoadTexture(int32_t slot, int32_t image, int32_t palette, bool plain) = 0;
};
void LoadChipImage(ChipHost &h, ChipImage &c, int32_t slot, int32_t image, int32_t palette);

// A chip attribute record (0x2c bytes) and the block's tail words (F+0xdad0 + 0x10 * slot; [3] the record count).
struct ChipAttr {
    std::array<int32_t, 11> w{};
};
void LoadChipAttribute(const uint8_t *capk, int32_t slot, int32_t block, std::vector<ChipAttr> &out,
                       std::array<int32_t, 4> &tail);

// Six words per area: formation, weight, x0, y0, x1, y1 (clamped to the map).
void LoadEncountData(const uint8_t *map, int32_t off, int32_t count, int32_t map_w, int32_t map_h,
                     std::vector<std::array<int32_t, 6>> &out);

// What LoadFormation and ScriptEncount leave in BattleClass.
struct Encount {
    std::array<int32_t, 10> w{};       // +0x7dc4..+0x7de8: [0] formation, [1] / [2] the background image / palette,
                                       // [3] the battle BGM, [4] flags (2 losing is no game over, 4 the BGM keeps,
                                       // 8 a battle in a battle), [5] / [6] 0, [9] flags (1 / 2 / 4 preemptive / sneak
                                       // / back attack, 8, 0x10 no surprise rolls)
    int32_t count = 0;                 // +0x6cec
    std::array<std::array<int32_t, 4>, 8> enemy{};  // +0x6cf0: monster, x, y, flags (-1: none)
    bool auto_off = false;             // +0x6e35 is cleared (the auto battle button)
    int32_t script = 0;                // +0x8bc0
    int32_t formation = 0;             // +0x8bc4
    bool guests = false;               // [+0x8bb8] != NULL: g_ActivePartyCount entries {member (-1 none), word}
    std::vector<std::array<int32_t, 2>> guest;
};
void InitAppearEnemy(Encount &e);
// form.bin, the scenario [GameClass+0x19fe0]; a formation without data leaves script / guests as they are.
void LoadFormation(Encount &e, const uint8_t *form, int32_t scenario, int32_t id, int32_t party_count);

struct EncountHost {
    virtual ~EncountHost() = default;
    virtual int32_t ReferenceIndex(bool var, int32_t v) = 0;  // FieldClass::GetReferenceIndex (VERIFIED)
    virtual int32_t ReferenceBattle(int32_t a, int32_t b, int32_t c) = 0;  // FieldClass::GetReferenceBattle (VERIFIED)
    virtual void LoadFormation(Encount &e, int32_t id) = 0;
};
// line: {op, 7 x {u8 variable, s16 value}}; work = F+0xf46c (9 words).
void ScriptEncount(EncountHost &h, const uint8_t *line, Encount &e, std::array<int32_t, 9> &work);

// F+0xc50..+0xc64 (map, layer, x, y, dir, keep), +0xc20 (the requested mode) and +0xc2c (its parameter).
struct MapChange {
    std::array<int32_t, 6> w{};
    int32_t mode = 0, param = 0;
};
struct MapChangeHost {
    virtual ~MapChangeHost() = default;
    virtual bool ModeCheck(int32_t mode) = 0;                       // GameClass::ModeCheck
    virtual void ModeChange(int32_t mode) = 0;                      // GameClass::ModeChange
    virtual void SetWipe(int32_t a, int32_t b, int32_t c) = 0;      // GameClass::SetWipe
};
void SetMapChange(MapChangeHost &h, MapChange &m, int32_t kind, int32_t map, int32_t layer, int32_t x, int32_t y,
                  int32_t dir, bool keep, bool wipe);
void SetMapChangeSelect(MapChangeHost &h, MapChange &m, int32_t map, bool wipe);  // = FieldMapStart
void SetMapChangeSelect(MapChangeHost &h, MapChange &m, int32_t map, int32_t layer, int32_t x, int32_t y, int32_t dir);
void SetMapChangeLoad(MapChangeHost &h, MapChange &m, int32_t map, int32_t layer, int32_t x, int32_t y, int32_t dir);
void SetMapChangeContinue(MapChangeHost &h, MapChange &m, int32_t map, int32_t layer, int32_t x, int32_t y, int32_t dir);
void SetMapChangeReload(MapChangeHost &h, MapChange &m, int32_t map);
// player = F+0xc68's words +8 / +0xc / +0x10 / +0x18 (layer, x, y, dir), map = F+0xdc10.
void FieldMapLoad(MapChangeHost &h, MapChange &m, int32_t map, const int32_t player[4]);
void FieldMapContinue(MapChangeHost &h, MapChange &m, int32_t map, const int32_t player[4]);

}  // namespace ffd::game::fieldload
