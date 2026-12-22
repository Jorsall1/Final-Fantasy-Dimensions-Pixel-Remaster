// map_data.cpp -- see map_data.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: GLUE storage around the verified loaders (fs/rom_loaders.cpp, game/field_load.cpp)

#include "fs/map_data.h"

#include "fs/rom_loaders.h"
#include "fs/rom_reader.h"

#include "game/field_load.h"

#include <algorithm>

#include <cstring>

namespace ffd::fs {

namespace {

// PARITY: GLUE-ADAPTER error text
bool Fail(std::string *error, const std::string &why) {
    if (error) *error = why;
    return false;
}

constexpr int kMaxMapSide = 4096;
constexpr size_t kMaxLayers = 16;

}  // namespace

// ---------------------------------------------------------------------------

// PARITY: GLUE-ADAPTER LoadMapHeader's file name around the VERIFIED InitMapDataInfo (emu_load)
bool MapPackIndex::Load(const ObbArchive &obb, int chapter, std::string *error) {
    entries_.clear();
    chapter_ = chapter;
    const std::string name = "mpkh" + std::to_string(chapter) + ".dat";
    std::vector<uint8_t> b;
    if (!obb.Read(name, &b)) return Fail(error, "main.obb: missing " + name);
    MapDataInfo info;
    if (!InitMapDataInfo(b.data(), b.size(), 0, &info)) return Fail(error, name + ": truncated");
    for (const auto &pack : info.entry)
        for (const MapDataEntry &d : pack) {
            MapPackEntry e;
            e.map_id = d.id;
            e.size = static_cast<uint32_t>(d.size);
            e.pack = d.pack;
            e.offset = static_cast<uint32_t>(d.offset);
            entries_.push_back(e);
        }
    return true;
}

// PARITY: GLUE-ADAPTER the search of the VERIFIED ReadBuffPackAndHeaderMap (FindMapData, emu_load) on the flat list
const MapPackEntry *MapPackIndex::Find(int map_id) const {
    for (const MapPackEntry &e : entries_)
        if (e.map_id == map_id) return &e;
    return nullptr;
}

// PARITY: GLUE-ADAPTER the pack file of the VERIFIED ReadBuffPackAndHeaderMap (emu_load), bounds-checked
bool MapPackIndex::ReadMap(const ObbArchive &obb, int map_id, std::vector<uint8_t> *out, std::string *error) const {
    const MapPackEntry *e = Find(map_id);
    if (!e) return Fail(error, "map " + std::to_string(map_id) + " not in chapter " + std::to_string(chapter_));
    const std::string name = "mpk" + std::to_string(chapter_) + "_" + std::to_string(e->pack) + ".dat";
    std::vector<uint8_t> pack;
    if (!obb.Read(name, &pack)) return Fail(error, "main.obb: missing " + name);
    if (e->offset > pack.size() || e->size > pack.size() - e->offset) return Fail(error, name + ": map out of range");
    out->assign(pack.begin() + e->offset, pack.begin() + e->offset + e->size);
    return true;
}

// ---------------------------------------------------------------------------

// PARITY: VERIFIED FieldClass::LoadMapInfo @ 0x3bb03c; emu_fieldefc: every field of all 1679 maps; --verify-obb: their exact length
bool ParseMapInfo(const std::vector<uint8_t> &map, MapInfo *out, std::string *error) {
    *out = MapInfo{};
    if (map.size() < 4) return Fail(error, "map too small");
    RomReader head(map.data(), 4);
    const uint32_t info_len = head.U32();
    if (info_len > map.size() - 4) return Fail(error, "map info length out of range");
    RomReader r(map.data() + 4, info_len);
    MapInfo &m = *out;

    r.U8();
    // +0x5b2 / +0x5b4: LoadMap shows the map's name on entry when set
    // (FieldClass::DrawMapName @ 0x3bf080: system_message table 10).
    m.show_name = r.Bool();
    m.name_id = r.S16();
    m.width = r.S16();
    m.height = r.S16();
    m.clear_chip = r.S16();
    const uint32_t c = r.U32();
    m.bg_r = static_cast<uint8_t>(c >> 24);
    m.bg_g = static_cast<uint8_t>(c >> 16);
    m.bg_b = static_cast<uint8_t>(c >> 8);
    m.bg_a = static_cast<uint8_t>(c);
    m.bgm = r.U8();
    m.battle_bgm = r.U8();
    m.battle_bg = r.U8();
    m.battle_bg_water = r.U8();
    m.battle_bg_type = r.U8();        // +0xadc
    m.battle_bg_type_water = r.U8();  // +0xae4
    m.encounter_ratio = r.U8();
    if (!r.ok() || m.width <= 0 || m.height <= 0 || m.width > kMaxMapSide || m.height > kMaxMapSide)
        return Fail(error, "bad map size");

    const size_t layer_count = r.U8();
    if (layer_count > kMaxLayers) return Fail(error, "too many layers");
    m.layers.resize(layer_count);
    for (MapLayer &l : m.layers) {
        l.has_chips = r.Bool();
        l.has_attr_b = r.Bool();  // record +2
        l.has_attr_a = r.Bool();  // record +1
        l.param8 = r.U8();
        l.param12 = r.U8();
        l.loop_x = r.Bool();
        l.loop_y = r.Bool();
    }
    const size_t cells = static_cast<size_t>(m.width) * static_cast<size_t>(m.height);
    for (MapLayer &l : m.layers) {
        // 0x3bb2e8: ldrb [layer]; cbz -> next layer. A layer without chips
        // stores no attribute arrays either, whatever its flags say.
        if (!l.has_chips) continue;
        {
            l.chips.resize(cells);
            std::vector<uint8_t> raw(cells * 2);
            if (!r.Bytes(raw.data(), raw.size())) break;
            for (size_t i = 0; i < cells; ++i)  // native (little-endian) u16
                l.chips[i] = static_cast<uint16_t>(raw[i * 2] | (raw[i * 2 + 1] << 8));
        }
        if (l.has_attr_a) {
            l.attr_a.resize(cells);
            if (!r.Bytes(l.attr_a.data(), cells)) break;
        }
        if (l.has_attr_b) {
            l.attr_b.resize(cells);
            if (!r.Bytes(l.attr_b.data(), cells)) break;
        }
    }
    m.start_layer = r.U8();
    m.start_x = r.S16();
    m.start_y = r.S16();
    m.start_dir = r.U8();
    for (int i = 0; i < 2; ++i) {
        m.chip_image[i] = r.S8();
        m.chip_palette[i] = r.U8();
    }
    m.far = r.Bool();
    m.far_anime = r.U8();    // LoadFar(anime, palette)
    m.far_palette = r.U8();
    m.bg_anime = r.Bool();
    m.bg_anime_id = r.U8();
    m.bg_palette = r.U8();
    m.bg_dx = r.S16();
    m.bg_dy = r.S16();
    m.dc2c = r.U8();                // +0xdc2c
    m.teleport_enabled = r.Bool();  // +0xdc30 IsTeleportEnabled
    m.save_enabled = r.Bool();      // +0xdc31 IsSaveMenuEnabled (world maps)
    m.dc32 = r.Bool();              // +0xdc32
    const size_t encounters = r.U8();
    m.encounter_count = static_cast<int>(encounters);  // +0xac0
    // LoadEncountData @ 0x3bb768 (from the map's event block offset): s16
    // formation group, u8 weight, u8 x, u8 y, u8 w, u8 h; the rectangle is
    // clamped to the map (MATH_MAX / MATH_MIN against +0xdc18 / +0xdc1c).
    const size_t areas = r.pos();
    r.Skip(7 * encounters);
    if (r.ok()) {  // Milestone 104: the verified LoadEncountData
        std::vector<std::array<int32_t, 6>> v;
        game::fieldload::LoadEncountData(map.data() + 4, static_cast<int32_t>(areas), static_cast<int32_t>(encounters),
                                         m.width, m.height, v);
        for (const auto &a : v) m.encounters.push_back({a[0], a[1], a[2], a[3], a[4], a[5]});
    }
    if (!r.ok()) return Fail(error, "map info truncated");
    m.info_size = r.pos();
    if (m.info_size != info_len)
        return Fail(error, "map info length mismatch: read " + std::to_string(m.info_size) + " of " +
                               std::to_string(info_len));
    return true;
}

// ---------------------------------------------------------------------------

// PARITY: GLUE-ADAPTER capk.dat's blocks through the VERIFIED game::fieldload::LoadChipAttribute (Milestone 104)
bool ChipAttributeTable::Load(const ObbArchive &obb, std::string *error) {
    blocks_.clear();
    std::vector<uint8_t> b;
    if (!obb.Read("capk.dat", &b)) return Fail(error, "main.obb: missing capk.dat");
    if (b.size() < 4) return Fail(error, "capk.dat: too small");
    auto le32 = [&](size_t o) {
        return static_cast<uint32_t>(b[o] | (b[o + 1] << 8) | (b[o + 2] << 16) | (static_cast<uint32_t>(b[o + 3]) << 24));
    };
    const uint32_t n = le32(0);
    if (n > 4096 || 4 + static_cast<size_t>(n) * 4 > b.size()) return Fail(error, "capk.dat: bad block count");
    blocks_.resize(n);
    for (uint32_t i = 0; i < n; ++i) {
        const uint32_t off = le32(4 + static_cast<size_t>(i) * 4);
        if (off >= b.size()) return Fail(error, "capk.dat: block offset out of range");
        RomReader r(b.data() + off, b.size() - off);
        r.Skip(7 * static_cast<size_t>(r.Be(2)) + 2);
        if (!r.ok()) return Fail(error, "capk.dat: block " + std::to_string(i) + " truncated");
        std::vector<game::fieldload::ChipAttr> recs;
        std::array<int32_t, 4> tail{};
        game::fieldload::LoadChipAttribute(b.data(), 0, static_cast<int32_t>(i), recs, tail);
        for (const game::fieldload::ChipAttr &c : recs) {
            ChipAttribute a;
            a.pass = static_cast<uint8_t>(c.w[1]);
            a.flags = static_cast<uint32_t>(c.w[2]);
            a.kind = static_cast<uint8_t>(c.w[9]);
            a.battle_bg = c.w[7];
            a.battle_bg_type = c.w[8];
            a.words = c.w;
            blocks_[i].push_back(a);
        }
    }
    return true;
}

// PARITY: VERIFIED s_AttributeEffectToFlags @ 0x318954 (emu_load: the table's 19 words)
uint32_t AttributeEffectToFlags(uint8_t effect) {
    static constexpr uint32_t kTable[] = {0, 1, 2, 8, 4, 64, 128, 16, 32, 1280, 256, 512, 0, 0, 1024, 0, 2048, 4096, 8192};
    return effect < sizeof(kTable) / sizeof(kTable[0]) ? kTable[effect] : 0;
}

// PARITY: GLUE-ADAPTER record lookup
const ChipAttribute *ChipAttributeTable::Get(int image, int inner) const {
    if (image < 0 || static_cast<size_t>(image) >= blocks_.size()) return nullptr;
    const auto &blk = blocks_[static_cast<size_t>(image)];
    if (inner < 0 || static_cast<size_t>(inner) >= blk.size()) return nullptr;
    return &blk[static_cast<size_t>(inner)];
}

}  // namespace ffd::fs
