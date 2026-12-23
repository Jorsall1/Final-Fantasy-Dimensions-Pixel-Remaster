// asset_override.h -- external pixel-art replacements for main.obb textures.
//
// Two sources, checked in order:
//   1. assets/override/<obb name without .dat>.png  -- any user PNG (always on)
//   2. --imode-art: the original i-mode (FF Legends, DoJa) art extracted by
//      tools/extract_imode.py into assets/imode/<build>/sp/...
//      The Android sheets are re-drawn i-mode sheets at a larger cell size
//      with the *same grid layout*, so an override only needs a cell size:
//        mc<N>_0.dat      (32 px chips, 16 x 16 grid) <- sp/tilesets/z1x_*.png
//                         (16 px chips, same grid; 37 pairs chosen per chip,
//                          see kChipPairs in asset_override.cpp)
//        fldchr<K>_<P>.dat (50 px cells, 5 x 6 grid) <- sp/field_sprites/
//                          z11_<KKK>.png / z11_<KKK>_pal<P>.png (16 x 24 cells);
//                          verified for K = 2 (frog) and K = 4 (Sol).
//                          Townspeople use 48 x 72 / 64 x 72 sheets: rows
//                          down, up, left (right = mirrored), 3 walk frames
//                          with the standing pose in column 0 (T65, M174).
//                          Any other z11 size is not a walking sheet and is
//                          rejected (portraits / effects share the prefix).
// Chip sheets then take every chip resolved in assets/imode_chips/ (built by
// tools/build_imode_chips.py from the i-mode map renders in
// assets/imode_extract/): mc<N>_<P>.png (16 px chips) + mc<N>_<P>.txt (per
// chip '1' read off a render, '2' from the twin i-mode tileset, '0' none).
// Those are exact i-mode chips for every palette, including sheets with no
// kChipPairs entry; unresolved chips keep the merge / main.obb result.
// Every override is drawn with GL_NEAREST at an integer multiple.
// Chip sheets are merged per chip: the i-mode chip doubled (nearest) unless
// it clearly differs from the Android chip in coverage or colour (the two
// games re-used a few slots for other tiles, or left them blank), in which
// case that one chip comes from main.obb; the result is a 32 px-chip atlas.
//
// This software may be modified and distributed under the terms of the MIT license.

#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "game/game_core.h"
#include "render/gles1_renderer.h"

namespace ffd::game {

enum class OverrideKind : uint8_t { None, User, Imode };

// How the pixels of an i-mode picture lie against Android's (game/imode_battle.h draws the known ones).
enum class ArtLayout : uint8_t {
    Region,  // Android's own layout (or a user's picture): a region at the two sizes' ratio
    Half,    // at Android's places, one i-mode pixel = 2 x 2 (battle monsters)
    Walk,    // the 80 x 144 walking sheet with the battle poses
    Job,     // the 112 x 48 battle poses of a job
    Weapon,  // efcimg0_<sheet>
    Small,   // efcimg1_<sheet>
    Effect,  // efcimg2_<n>: several sheets, piece by piece (game/imode_effects.h); `tex` is Android's own
    Field,   // fldchr<sheet>: i-mode's own animes (game/imode_field.h)
    Pose,    // fldchr<k>_<p>_1: five poses out of the sheet of fldchr<k>_<p>; `sheet` its kind (0 and 3 walking, 1 job, 2 wolf)
    Sky,     // feimg3 / feimg4: the sky as i-mode draws it (iart::DrawSky)
};

namespace iart {
struct EffectArt;
}

struct LoadedTexture {
    render::Texture tex;
    std::string name;  // the main.obb picture it stands for
    ArtLayout layout = ArtLayout::Region;
    int sheet = -1;                 // Weapon / Small: the sheet number
    int logic_w = 0, logic_h = 0;   // Android's size (Half, Weapon, Small)
    int box_x = 0, box_y = 0;       // Half: where the drawing's own top-left pixel lies
    std::shared_ptr<const iart::EffectArt> effect;  // Effect
    OverrideKind kind = OverrideKind::None;
    std::string source;  // obb entry or PNG path, for logs
    int fallback_chips = 0;  // i-mode chip sheets: chips taken from main.obb
    int render_chips = 0;    // chips taken from assets/imode_chips/ (the i-mode map renders)
    int rejected_chips = 0;  // i-mode chips replaced by main.obb's (shape / colour check)
    std::vector<bool> chip_android;  // i-mode chip sheets: which chips are main.obb's
    std::vector<bool> chip_empty;  // (T167: chips with nothing drawn, tools/empty_chips.py)
    int draw_scale = 1;      // i-mode field objects: half the Android size, drawn at 2x
};

// Where the i-mode picture of fldchr<image>_<palette> may lie, the genuine files first.
std::vector<std::string> CharaCandidates(const GameAssets &a, int image, int palette);
// T30 (Milestone 154): the i-mode sheet of Android's job picture fldchr<image>_<palette> (the women's own sheets), and a build to skip
// (its file is not the majority's). Non-job pictures: {image, nullptr}.
struct JobSheet {
    int sheet;
    const char *skip_build;
};
JobSheet ImodeJobSheet(int image, int palette);
std::vector<std::string> JobCandidates(const GameAssets &a, int image, int palette);
// T150 (Milestone 212): the all-jobs recolour of job picture `image` in colour set `palette` (a main character in the other group's job):
// its path; AllJobsName the port's texture name for it (empty without the i-mode art or the file), IsAllJobsName such a name.
std::string AllJobsRecolour(const GameAssets &a, int image, int palette);
std::string AllJobsName(const GameAssets &a, int image, int palette, bool poses);
bool IsAllJobsName(const std::string &name);

// The hybrid i-mode chip atlas for a chip sheet ("mc<N>_<P>.dat"), as RGBA
// at the Android sheet's size. False when no i-mode chip applies.
struct ChipAtlas {
    std::vector<uint8_t> rgba;
    int width = 0, height = 0;
    std::string source;
    int fallback_chips = 0, render_chips = 0;
    int rejected_chips = 0;          // i-mode chips that failed the shape / colour check
    std::vector<bool> from_android;  // per chip: kept from main.obb
    std::vector<bool> empty;
};
// maps: the map set whose rows of the chip table (imode_chip_table.inc) the sheet shows too, 0 = none.
bool BuildChipAtlas(const GameAssets &a, const std::string &obb_name, ChipAtlas *out, int maps = 0);
// The map set with rows of its own for this sheet on this map (0 = none), and its name ("3_500+3_505"; null past the last one).
int ChipMapSet(const std::string &obb_name, int scenario, int map);
const char *ChipMapSetName(int maps);
// Single cells that show another chip of their sheet (kChipCells): whether the map has any; the chip (the frame) that is drawn for `chip`.
bool HasChipCells(int scenario, int map);
int ShownChip(int scenario, int map, int x, int y, int image, int chip);

// Load `obb_name` (e.g. "mc0_0.dat"), preferring an override when present.
bool LoadTextureWithOverride(const GameAssets &a, const std::string &obb_name, LoadedTexture *out,
                             std::string *error, int maps = 0);

// The i-mode sheet for field chara image `image`, palette `palette`: the
// first z11_<k> in any build (then the extract's <k>_<pp>) that fits the
// Android sheet's size (walker 250 x 300 or unknown 0 x 0: a walking sheet;
// anything else: the same picture at half size). "" if none.
std::string ImodeCharaPath(const GameAssets &a, int image, int palette, int android_w, int android_h);

// A PNG of the i-mode files (assets/imode/<build>/<name>, the first build that has it).
bool LoadImodePng(const GameAssets &a, const std::string &name, render::Texture *out, std::string *error);

// Path of the i-mode equivalent of an obb texture ("" if none / not found).
std::string ImodeOverridePath(const GameAssets &a, const std::string &obb_name);
// i-mode backdrop stem ("btlbgN_P") standing in for Android btlbg<android_bg>_<palette>.dat,
// "" when i-mode has no counterpart (asset_override.cpp lists the exceptions).
std::string ImodeBattleBgStem(int android_bg, int palette);

}  // namespace ffd::game
