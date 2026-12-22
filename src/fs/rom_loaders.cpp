// rom_loaders.cpp -- see rom_loaders.h.
//
// PARITY-FILE: VERIFIED emu_load (tools/parity/emu_load.py: every shipped text / map / event file, unicorn)
//
// This software may be modified and distributed under the terms of the MIT license.

#include "fs/rom_loaders.h"

#include <cstring>

namespace ffd::fs {

bool g_load_canary = false;

namespace {

// GameClass's read cursor (+0x34448 data, +0x34450 position). A read past the end marks it bad and gives 0.
struct Cursor {
    const uint8_t *d;
    size_t size;
    size_t pos;
    bool ok = true;
    bool Need(size_t n) {
        if (pos > size || n > size - pos) ok = false;
        return ok;
    }
    uint32_t Be(size_t n) {
        if (!Need(n)) return 0;
        uint32_t v = 0;
        for (size_t i = 0; i < n; ++i) v = v << 8 | d[pos + i];
        pos += n;
        return v;
    }
    int32_t S8() { return static_cast<int8_t>(Be(1)); }
    int32_t S16() { return static_cast<int16_t>(Be(2)); }
    // InitMapDataInfo's field of `width` bytes: 1 signed, 2 signed, 4; any other width reads nothing and gives 0.
    int32_t Field(int32_t width) {
        return width == 1 ? S8() : width == 2 ? S16() : width == 4 ? static_cast<int32_t>(Be(4)) : 0;
    }
};

uint32_t U32Le(const uint8_t *d, size_t o) {
    return static_cast<uint32_t>(d[o]) | static_cast<uint32_t>(d[o + 1]) << 8 | static_cast<uint32_t>(d[o + 2]) << 16 |
           static_cast<uint32_t>(d[o + 3]) << 24;
}

}  // namespace

// GameClass::LoadMessageData_UTF8 @ 0x3dd804..0x3dd954
bool LoadMessageData_UTF8(const uint8_t *d, size_t size, int32_t off, int32_t lang, int32_t fields, int32_t langs,
                          std::vector<std::string_view> *out) {
    out->clear();
    Cursor c{d, size, static_cast<size_t>(off)};
    const int32_t count = c.S16();
    if (g_load_canary) lang = (lang + 1) % langs;
    for (int32_t i = 0; i < count; ++i)
        for (int32_t l = 0; l < langs; ++l)
            for (int32_t f = 0; f < fields; ++f) {
                const int32_t len = c.S16();
                if (len < 0 || !c.Need(static_cast<size_t>(len) + 1)) return false;
                if (l == lang) out->emplace_back(reinterpret_cast<const char *>(d + c.pos), std::strlen(reinterpret_cast<const char *>(d + c.pos)));
                c.pos += static_cast<size_t>(len) + 1;
            }
    return c.ok;
}

// GameClass::LoadMessageData @ 0x3dcc58..0x3dd0b8: the calls in order (file offset slot = 4 + 4 * table).
const std::array<SystemTable, kSystemTables> kSystemTable{{{0, 1, 0x4de00},
                                                          {3, 1, 0x44d88},
                                                          {4, 1, 0x213e0},
                                                          {6, 2, 0x34380},
                                                          {8, 2, 0x343c8},
                                                          {7, 2, 0x4ddd8},
                                                          {5, 2, 0x343f0},
                                                          {9, 2, 0x34418},
                                                          {12, 1, 0x343a0},
                                                          {11, 3, 0x1a008},
                                                          {10, 1, 0x1a020},
                                                          {2, 1, 0x4de18},
                                                          {14, 1, 0x1a038}}};

bool LoadMessageData(const uint8_t *d, size_t size, int32_t lang, SystemMessages *out) {
    *out = SystemMessages{};
    if (size < 4 + 4 * 15) return false;
    const auto at = [&](int32_t table) { return static_cast<int32_t>(U32Le(d, 4 + 4 * static_cast<size_t>(table))); };
    bool ok = true;
    for (size_t i = 0; i < kSystemTables; ++i) {
        if (i + 1 == kSystemTables) {  // 0x3dcf80..0x3dd050: table 13, pairs of s16 BE
            Cursor c{d, size, static_cast<size_t>(at(13))};
            out->help_count = c.S16();
            out->help_last = out->help_count - 1;
            for (int32_t k = 0; k < out->help_count && c.ok; ++k) {
                const int16_t a = static_cast<int16_t>(c.S16());
                out->help.emplace_back(a, static_cast<int16_t>(c.S16()));
            }
            ok = ok && c.ok;
        }
        const SystemTable &t = kSystemTable[i];
        ok = LoadMessageData_UTF8(d, size, at(t.table), lang, t.fields, kTextLanguages, &out->text[i]) && ok;
    }
    return ok;
}

// GameClass::ReadStoryMessageData @ 0x3e07d4..0x3e098c
bool ReadStoryMessageData(const uint8_t *d, size_t size, int32_t lang, StoryMessages *out) {
    out->text.clear();
    out->speaker.clear();
    if (size < 2) return false;
    const int32_t count = static_cast<int16_t>(static_cast<uint16_t>(d[0] << 8 | d[1]));
    std::vector<std::string_view> all;
    if (!LoadMessageData_UTF8(d, size, 0, lang, 2, kTextLanguages, &all)) return false;
    for (int32_t i = 0; i < count; ++i) {
        out->text.push_back(all[2 * static_cast<size_t>(i)]);
        out->speaker.push_back(all[2 * static_cast<size_t>(i) + 1]);
    }
    return true;
}

// GameClass::InitMapDataInfo @ 0x3f22a4..0x3f2644 (the first four bytes of the file are skipped)
bool InitMapDataInfo(const uint8_t *d, size_t size, int32_t off, MapDataInfo *out) {
    *out = MapDataInfo{};
    Cursor c{d, size, static_cast<size_t>(off) + 4};
    out->count_width = c.S8();
    out->id_width = c.S8();
    out->size_width = c.S8();
    out->packs = c.S8();
    for (int32_t p = 0; p < out->packs && c.ok; ++p) {
        out->entry.emplace_back();
        const int32_t n = c.Field(out->count_width);
        int32_t at = 0;
        for (int32_t i = 0; i < n && c.ok; ++i) {
            MapDataEntry e{p, 0, 0, at};
            e.id = c.Field(out->id_width);
            e.size = c.Field(out->size_width);
            at = static_cast<int32_t>(static_cast<uint32_t>(at) + static_cast<uint32_t>(e.size));
            out->entry.back().push_back(e);
        }
    }
    return c.ok;
}

// GameClass::ReadBuffPackAndHeaderMap @ 0x3f2864..0x3f29c4: the search (the pack "mpk<scenario>_<pack>.dat" is loaded
// and `size` bytes from `offset` are the map).
const MapDataEntry *FindMapData(const MapDataInfo &info, int32_t id) {
    for (const auto &pack : info.entry)
        for (const MapDataEntry &e : pack)
            if (e.id == id) return &e;
    return nullptr;
}

// FieldClass::LoadEventData @ 0x3bba78..0x3bbc84
bool LoadEventData(const uint8_t *d, size_t size, int32_t off, int32_t count, std::vector<RomEvent> *out) {
    out->clear();
    Cursor c{d, size, static_cast<size_t>(off)};
    for (int32_t i = 0; i < count; ++i) {
        if (!c.Need(0x41)) return false;
        RomEvent e;
        e.header = d + c.pos;
        c.pos += 0x3f;
        const int32_t lines = c.S16();
        for (int32_t k = 0; k < lines; ++k) {
            const uint8_t len = static_cast<uint8_t>(c.Be(1));
            if (!c.Need(len)) return false;
            e.line.emplace_back(d + c.pos, len);
            c.pos += len;
        }
        out->push_back(std::move(e));
    }
    return c.ok;
}

// FieldClass::LoadCommonEvent @ 0x3af2c0..0x3af3e8 (LoadMap @ 0x3b1bd4 reads a map's block the same way)
bool LoadMapEvents(const uint8_t *d, size_t size, std::vector<RomEvent> *out, size_t *end) {
    out->clear();
    Cursor c{d, size, 0};
    const uint32_t info = c.Be(4);
    c.pos += info;
    const int32_t count = static_cast<int32_t>(c.Be(1));
    if (!c.ok || !LoadEventData(d, size, static_cast<int32_t>(c.pos), count, out)) return false;
    *end = c.pos;
    for (const RomEvent &e : *out) {
        *end += 0x41;
        for (const auto &l : e.line) *end += 1u + l.second;
    }
    return true;
}

}  // namespace ffd::fs
