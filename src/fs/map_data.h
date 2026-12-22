// map_data.h -- field map containers in main.obb: map pack index (mpkh),
// map packs (mpk), per-map layout (LoadMapInfo) and chip attributes (capk).
//
// Sources (libjniproxy.so v1.2.0):
//   GameClass::LoadMapHeader @ 0x3e0710 reads "mpkh%d.dat" % chapter
//     (GameClass+0x19fe0) and hands it to InitMapDataInfo @ 0x3f22a4:
//       +0 u32 (unused), +4 u8 count_width, +5 u8 id_width, +6 u8 size_width,
//       +7 u8 pack_count; then per pack: count (count_width bytes, BE) and
//       per map {id (id_width), size (size_width)} big-endian; each map's
//       offset inside "mpk%d_%d.dat" % (chapter, pack) is the running sum.
//   GameClass::ReadBuffPackAndHeaderMap @ 0x3f2864 finds the map id and
//     copies its bytes out of the pack.
//   FieldClass::LoadMap(int, ...) @ 0x3b1bd4: u32 BE = byte length of the
//     map info, then LoadMapInfo(buf + 4) @ 0x3bb03c (the event data
//     follows; not parsed yet). Layout read by LoadMapInfo (BE):
//       u8 ?; bool show name (+0x5b2); s16 name id (+0x5b4, system_message
//       table 10); s16 width; s16 height; s16 clear chip;
//       u32 bg colour (r,g,b,a bytes, GameClass::GetColor);
//       u8 bgm (+0xdc5c, "bgm=%d"), u8 battle bgm (+0xaec), u8 battle bg
//       (+0xad8), u8 battle bg water (+0xae0), u8 (+0xadc), u8 (+0xae4),
//       u8 encounter ratio (+0xad4);
//       u8 layer_count, per layer 7 bytes {bool chips, bool attr_b,
//         bool attr_a, u8, u8, bool loop_x, bool loop_y} (40-byte layer
//         records; loop flags read by IsLayerLoopXEnable / YEnable);
//       per layer *with chips* (others store nothing): chips u16[w*h] *native order* (RomRead memcpy, i.e. LE:
//         image = id >> 8 (ChipIDToImageID), inner = id & 0xff
//         (ChipIDToInnerChipID)), then u8[w*h] if attr_a, u8[w*h] if attr_b;
//       u8, s16 x, s16 y, u8 (+0x150..+0x15c);
//       s8 chip image 0 id, u8 palette -> LoadChipImage(0) "mc%d_%d.dat";
//       s8 chip image 1 id, u8 palette -> LoadChipImage(1) (-1 = unused);
//       bool far, u8, u8 (LoadFar); bool bg anime, u8, u8, s16, s16;
//       u8, bool teleport, bool save, bool; u8 encounter count, 7 bytes each.
//   FieldClass::LoadChipAttribute @ 0x3bb8e8, from "capk.dat":
//       u32 LE block count, u32 LE offsets[count] (block = chip image id);
//       block: u16 BE count, then per chip u32 BE word + u24 BE.
//       Unpacked into 0x2c-byte records: +4 = word & 0xff, the pass mask
//       (bit d open toward direction d: 0 up, 1 down, 2 left, 3 right),
//       +8 = u24 & 0x7fffff, the chip flags, +0x24 = word >> 28 terrain kind
//       (0 plain, 2 forest, 3 water, 4 peak ...).
//   Chip / cell flags (FieldClass::CheckMovePass @ 0x3b6a14):
//       0x001 always blocked, 0x002 always passable (bridges, stairs: also
//       lets the hero leave the cell in any direction), 0x200 blocks NPCs.
//       A layer's attr_b byte, when present and non-zero, replaces the chip
//       flags through s_AttributeEffectToFlags.
//
// This software may be modified and distributed under the terms of the MIT license.

#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "fs/obb_archive.h"

namespace ffd::fs {

struct MapPackEntry {
    int map_id = 0;
    int pack = 0;       // mpk<chapter>_<pack>.dat
    uint32_t offset = 0;
    uint32_t size = 0;
};

class MapPackIndex {
public:
    bool Load(const ObbArchive &obb, int chapter, std::string *error);
    const MapPackEntry *Find(int map_id) const;
    // ReadBuffPackAndHeaderMap: the map's bytes from its pack.
    bool ReadMap(const ObbArchive &obb, int map_id, std::vector<uint8_t> *out, std::string *error) const;
    const std::vector<MapPackEntry> &entries() const { return entries_; }
    int chapter() const { return chapter_; }

private:
    int chapter_ = 0;
    std::vector<MapPackEntry> entries_;
};

struct MapLayer {
    bool has_chips = false, has_attr_a = false, has_attr_b = false;
    int32_t param8 = 0, param12 = 0;  // layer record +0x08 / +0x0c (scroll rates; MAP_FLAGS_CHANGE)
    bool loop_x = false, loop_y = false;
    std::vector<uint16_t> chips;  // w*h, 0 = empty
    std::vector<uint8_t> attr_a, attr_b;
};

// One random-encounter area (FieldClass+0xac8, 6 ints per area; read by
// script reference kind 18 = GetReferenceEncount(area, field)).
struct EncounterArea {
    int formation = 0;  // field 0: form.bin group
    int weight = 0;     // field 1
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;  // fields 2..5, inclusive cells
    int Field(int i) const {
        switch (i) {
            case 0: return formation;
            case 1: return weight;
            case 2: return x0;
            case 3: return y0;
            case 4: return x1;
            case 5: return y1;
            default: return 0;
        }
    }
};

struct MapInfo {
    int width = 0, height = 0;
    int clear_chip = 0;
    uint8_t bg_r = 0, bg_g = 0, bg_b = 0, bg_a = 255;
    int bgm = 0, battle_bgm = 0, battle_bg = 0, battle_bg_water = 0, encounter_ratio = 0;
    // ENCOUNT p2 (BattleClass+0x7dcc) on land / water: GetReferenceMap 7 / 8.
    int battle_bg_type = 0, battle_bg_type_water = 0;
    std::vector<MapLayer> layers;
    // InitPlayer defaults when SetMapChange passes layer -1 (+0x150..+0x15c).
    int start_layer = 0, start_x = 0, start_y = 0, start_dir = 0;
    int chip_image[2] = {-1, -1};           // mc<id>_<palette>.dat
    int chip_palette[2] = {0, 0};
    bool far = false;
    bool show_name = false;  // banner with system_message table 10 [name_id] on entry
    int name_id = 0;
    int far_anime = 0, far_palette = 0;  // LoadFar(anime, palette): feanm.dat entry, feimg palette
    // The background layer anime (FieldClass+0xdb48..+0xdb58: LoadBGLayerAnime(id, palette), its scroll speed).
    bool bg_anime = false;
    int bg_anime_id = 0, bg_palette = 0, bg_dx = 0, bg_dy = 0;
    // Trailing flags (FieldClass+0xdc30 / +0xdc31, GetReferenceMap type 1).
    // Saving anywhere marks a world map: common event 261 enters the 3D view
    // there.
    bool teleport_enabled = false, save_enabled = false;
    int dc2c = 0;       // FieldClass+0xdc2c (the map's u8; MAP_FLAGS_CHANGE 0x4)
    bool dc32 = false;  // FieldClass+0xdc32 (GetScrollPosition; MAP_FLAGS_CHANGE 0x80)
    int encounter_count = 0;  // encounter table entries (FieldClass+0xac0)
    std::vector<EncounterArea> encounters;
    size_t info_size = 0;                   // bytes LoadMapInfo consumed

    // FieldClass::GetChipIDOfPosition: 0 outside the map / empty layer.
};

// LoadMap + LoadMapInfo over the bytes ReadMap returned.
bool ParseMapInfo(const std::vector<uint8_t> &map, MapInfo *out, std::string *error);

constexpr int ChipImageId(uint16_t chip) { return chip >> 8; }
constexpr int ChipInnerId(uint16_t chip) { return chip & 0xff; }

struct ChipAttribute {
    uint8_t pass = 15;   // low byte of the attribute word (+4)
    uint8_t kind = 0;    // word >> 28 (+0x24)
    uint32_t flags = 0;  // extra & 0x7fffff (+8)
    // LoadChipAttribute @ 0x3bb8e8 record +0x1c / +0x20 (GetReferenceMapPosition
    // 4 / 5): the cell's battle background and its variant (15 = the map's).
    int battle_bg = 0, battle_bg_type = 0;
    std::array<int32_t, 11> words{};  // the whole record (its chip animation: game/field_mapdraw.h ChipRec)
};

constexpr uint32_t kChipFlagBlock = 0x001;
constexpr uint32_t kChipFlagPass = 0x002;
constexpr uint32_t kChipFlagNpcBlock = 0x200;

// FieldClass::s_AttributeEffectToFlags @ 0x318954 (19 entries): a layer
// attr_b byte -> chip flags.
uint32_t AttributeEffectToFlags(uint8_t effect);

class ChipAttributeTable {
public:
    bool Load(const ObbArchive &obb, std::string *error);
    // Attributes of chip `inner` of chip image `image` (capk block = image id).
    const ChipAttribute *Get(int image, int inner) const;
    size_t block_count() const { return blocks_.size(); }

private:
    std::vector<std::vector<ChipAttribute>> blocks_;
};

}  // namespace ffd::fs
