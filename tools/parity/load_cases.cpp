// load_cases.cpp -- the port side of tools/parity/emu_load.py (Milestone 105): the file loaders of fs/rom_loaders.cpp
// and the raw boot_data.dat tables (ability::Tables) on the files the harness hands over.
//
// usage: load_cases [--canary] <requests.bin> <out.bin>
// Request: s32 op, 4 x s32 args, s32 size, the file. Answer: s32 size, the bytes (strings as s32 length + bytes).
//
// This software may be modified and distributed under the terms of the MIT license.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "fs/map_data.h"
#include "fs/rom_loaders.h"
#include "game/field_eventvm.h"
#include "game/member_ability.h"

namespace fs = ffd::fs;

namespace {

struct Out {
    std::vector<uint8_t> b;
    void Raw(const void *d, size_t n) {
        const uint8_t *p = static_cast<const uint8_t *>(d);
        b.insert(b.end(), p, p + n);
    }
    void I(int32_t v) { Raw(&v, 4); }
    void S(std::string_view s) {
        I(static_cast<int32_t>(s.size()));
        Raw(s.data(), s.size());
    }
    void List(const std::vector<std::string_view> &v) {
        I(static_cast<int32_t>(v.size()));
        for (const auto &s : v) S(s);
    }
};

void Events(Out &o, const std::vector<fs::RomEvent> &ev) {
    o.I(static_cast<int32_t>(ev.size()));
    for (const fs::RomEvent &e : ev) {
        o.Raw(e.header, 0x3f);
        o.I(static_cast<int32_t>(e.line.size()));
        for (const auto &l : e.line) {
            o.I(l.second);
            o.Raw(l.first, l.second);
        }
    }
}

void Map(Out &o, const fs::MapDataInfo &m) {
    o.I(m.count_width), o.I(m.id_width), o.I(m.size_width), o.I(m.packs);
    for (const auto &p : m.entry) {
        o.I(static_cast<int32_t>(p.size()));
        for (const fs::MapDataEntry &e : p) o.Raw(&e, sizeof e);
    }
}

}  // namespace

int main(int argc, char **argv) {
    int a = 1;
    if (argc > a && !std::strcmp(argv[a], "--canary")) {
        fs::g_load_canary = true;
        ++a;
    }
    if (argc - a != 2) return 2;
    FILE *f = std::fopen(argv[a], "rb");
    FILE *g = std::fopen(argv[a + 1], "wb");
    if (!f || !g) return 2;
    int32_t h[6];
    std::vector<uint8_t> d;
    fs::MapDataInfo map;
    while (std::fread(h, 4, 6, f) == 6) {
        d.resize(static_cast<size_t>(h[5]));
        if (!d.empty() && std::fread(d.data(), 1, d.size(), f) != d.size()) return 2;
        Out o;
        switch (h[0]) {
            case 1: {  // LoadMessageData(file), language h[1]
                fs::SystemMessages m;
                fs::LoadMessageData(d.data(), d.size(), h[1], &m);  // (tables the file leaves empty read past it)
                for (size_t i = 0; i < fs::kSystemTables; ++i) {
                    o.I(static_cast<int32_t>(fs::kSystemTable[i].dest));
                    o.List(m.text[i]);
                }
                o.I(m.help_count), o.I(m.help_last);
                for (const auto &p : m.help) o.I(p.first), o.I(p.second);
                break;
            }
            case 2: {  // ReadStoryMessageData(file), language h[1]
                fs::StoryMessages m;
                o.I(fs::ReadStoryMessageData(d.data(), d.size(), h[1], &m) ? 1 : 0);
                o.List(m.text);
                o.List(m.speaker);
                break;
            }
            case 3:  // InitMapDataInfo(file, h[1])
                o.I(fs::InitMapDataInfo(d.data(), d.size(), h[1], &map) ? 1 : 0);
                Map(o, map);
                break;
            case 4: {  // LoadCommonEvent on a map's bytes
                std::vector<fs::RomEvent> ev;
                size_t end = 0;
                o.I(fs::LoadMapEvents(d.data(), d.size(), &ev, &end) && end == d.size() ? 1 : 0);
                Events(o, ev);
                ffd::game::fieldev::State s;  // InitEventObserveTarget over the block
                for (const fs::RomEvent &e : ev) ffd::game::fieldev::InitEventObserveTarget(s, e.header);
                o.I(s.observe());
                break;
            }
            case 5: {  // LoadMessageData_UTF8(file, off, lang, fields, langs)
                std::vector<std::string_view> v;
                o.I(fs::LoadMessageData_UTF8(d.data(), d.size(), h[1], h[2], h[3], h[4], &v) ? 1 : 0);
                o.List(v);
                break;
            }
            case 6: {  // boot_data.dat: the item table
                ffd::game::ability::Tables t;
                std::string why;
                if (!t.Parse(d, &why)) return 4;
                o.Raw(t.items.data(), t.items.size());
                break;
            }
            case 7: {  // ReadBuffPackAndHeaderMap's entry for map h[1] (the directory of the last op 3)
                const fs::MapDataEntry *e = fs::FindMapData(map, h[1]);
                o.I(e ? 1 : 0);
                if (e) o.Raw(e, sizeof *e);
                break;
            }
            case 8:  // s_AttributeEffectToFlags, 0x13 words
                for (int32_t i = 0; i < 0x13; ++i) o.I(static_cast<int32_t>(fs::AttributeEffectToFlags(static_cast<uint8_t>(i))));
                break;
            default: return 3;
        }
        const int32_t n = static_cast<int32_t>(o.b.size());
        std::fwrite(&n, 4, 1, g);
        std::fwrite(o.b.data(), 1, o.b.size(), g);
    }
    std::fclose(f);
    std::fclose(g);
    return 0;
}
