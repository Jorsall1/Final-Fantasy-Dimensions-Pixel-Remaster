// rom_loaders.h -- GameClass's / FieldClass's loaders of the text, map pack and event files (Milestone 105).
//
// Verified 1:1 against libjniproxy.so under unicorn on every shipped file (tools/parity/emu_load.py):
//   FieldClass::LoadCommonEvent()                        @ 0x3af2c0..0x3af3e8
//   FieldClass::LoadEventData(char *, int, ...)          @ 0x3bba78..0x3bbc84
//   GameClass::LoadMessageData()                         @ 0x3dcc58..0x3dd0b8  (system_message.dat)
//   GameClass::LoadMessageData_UTF8(char *, int, int, int, int) @ 0x3dd804..0x3dd954
//   GameClass::LoadMapHeader()                           @ 0x3e0710..0x3e07d4  (mpkh<scenario>.dat)
//   GameClass::ReadStoryMessageData()                    @ 0x3e07d4..0x3e098c  (msg<scenario>.dat)
//   GameClass::InitMapDataInfo(char *, int)              @ 0x3f22a4..0x3f2644
//   GameClass::ReadBuffPackAndHeaderMap(int)             @ 0x3f2864..0x3f29c4
//
// The functions read the raw file like the original (no bounds checks): the live callers check the sizes first
// (`end`: a read past it stops the walk and returns false).
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <utility>
#include <vector>

namespace ffd::fs {

constexpr int32_t kTextLanguages = 6;

// One text table: s16 BE count, then count x 6 languages x `fields` records {u16 BE length, UTF-8, 0}; returns the
// count * fields strings of `lang`, count-major. False (out cut short) when the table leaves [d, d + size).
bool LoadMessageData_UTF8(const uint8_t *d, size_t size, int32_t off, int32_t lang, int32_t fields, int32_t langs,
                          std::vector<std::string_view> *out);

// LoadMessageData's tables: the u32 LE offset table of system_message.dat starts at +4 (table 0).
struct SystemTable {
    int32_t table;   // index into the offset table
    int32_t fields;  // 1 text, 2 {name, description}, 3
    uint32_t dest;   // GameClass offset of the string array
};
constexpr size_t kSystemTables = 13;
extern const std::array<SystemTable, kSystemTables> kSystemTable;
struct SystemMessages {
    std::array<std::vector<std::string_view>, kSystemTables> text;  // in kSystemTable order
    int32_t help_count = 0, help_last = 0;                          // GameClass+0x4de30 / +0x4de34
    std::vector<std::pair<int16_t, int16_t>> help;                  // [GameClass+0x4de38]: table 13
};
bool LoadMessageData(const uint8_t *d, size_t size, int32_t lang, SystemMessages *out);

// ReadStoryMessageData: msg<N>.dat is one table of {text, speaker}.
struct StoryMessages {
    std::vector<std::string_view> text, speaker;  // GameClass+0x25370 / +0x25378
};
bool ReadStoryMessageData(const uint8_t *d, size_t size, int32_t lang, StoryMessages *out);

// GameClass+0x7bfe8: the scenario's map directory (the widths of the count / id / size fields, the packs' entries).
struct MapDataEntry {
    int32_t pack, id, size, offset;
};
struct MapDataInfo {
    int32_t count_width = 0, id_width = 0, size_width = 0, packs = 0;  // +0x7bfe8 .. +0x7bff4
    std::vector<std::vector<MapDataEntry>> entry;                     // [+0x7bff8] counts / [+0x7c000]
};
bool InitMapDataInfo(const uint8_t *d, size_t size, int32_t off, MapDataInfo *out);
// ReadBuffPackAndHeaderMap's search: the first entry with the map's id, or nullptr.
const MapDataEntry *FindMapData(const MapDataInfo &info, int32_t id);

// LoadEventData: `count` events from `off`: a 0x3f-byte header, s16 BE line count, the lines {u8 length, bytes}.
struct RomEvent {
    const uint8_t *header;                                  // 0x3f bytes (the original copies them into 0x40)
    std::vector<std::pair<const uint8_t *, uint8_t>> line;  // the bytes after the length
};
bool LoadEventData(const uint8_t *d, size_t size, int32_t off, int32_t count, std::vector<RomEvent> *out);
// LoadCommonEvent / LoadMap's event block: u32 BE length of the map info, the info, u8 count, the events. `end` gets
// the offset after the last line.
bool LoadMapEvents(const uint8_t *d, size_t size, std::vector<RomEvent> *out, size_t *end);

extern bool g_load_canary;  // tools/parity: LoadMessageData_UTF8 reads the next language

}  // namespace ffd::fs
