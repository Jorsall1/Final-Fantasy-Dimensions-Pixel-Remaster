// imode_field.h -- the i-mode pixels for the field sheets (fldchr<k>) whose i-mode sheet has another layout than Android's, and the
// i-mode sky (PHASE2.md STEP 2). The verified animator decides anime, time, place and flip; this names i-mode's own drawings of that anime.
// Table: imode_field_table.inc, made by tools/imode_art/field_table.py from both games' animes; judged by check_field_art.py.
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "game/asset_override.h"
#include "game/imode_battle.h"

namespace ffd::game::iart {

struct FieldSheet {
    int16_t image, palette, from, w, h;
    uint8_t recolour, grey;
};
struct FieldAnime {
    int16_t image, block, anime, start, loop, first, count;
};
struct FieldStep {
    int16_t until, first, count;
};
struct FieldPart {
    int16_t sx, sy, sw, sh, x, y, flip, alpha;
};

// The table's sheet for an Android picture; null: none.
const FieldSheet *FindFieldSheet(int image, int palette);
// The i-mode sheet of fldchr<image>_<palette> into `out` (layout Field; Android's size in logic_w / logic_h). False: not in the table, or
// `why`: a file is missing.
bool LoadFieldSheet(const GameAssets &a, int image, int palette, int android_w, int android_h, LoadedTexture *out, std::string *why);

// The parts i-mode draws for an anime (field_anm.dat's block and number) at `time` ticks; null: no table entry (counted). `count` 0: nothing.
const FieldPart *FieldFrame(int image, int block, int anime, int time, int *count);
// One part as a quad; `m`: from the chara's point, in Android pixels.
Quad FieldQuad(const LoadedTexture &t, const FieldPart &p, const Affine &m);

struct FieldCount {
    long frames = 0, parts = 0, missing = 0;
};
const FieldCount &FieldDrawn();

struct PoseCell {
    int16_t kind, pose, x, y, w, h;
};
// The i-mode cell of picture `pose` (0..4) of a battle pose sheet fldchr<k>_<p>_1 (layout Pose); false: i-mode has none.
bool PoseOf(const LoadedTexture &t, int pose, int cell[4]);

// The sky behind the world maps as i-mode draws it (jar 1.7.0, class i, method c(Graphics)): its picture (feimg3_<p>), over it the cloud
// strips (feimg4_<p>) on the picture's 240 x 160 grid; 2 x 2 Android pixels each. `bottom`: the horizon's view row, where the picture ends unmoved. `x`, `y`: the camera's steps so far in
// Android pixels (FieldClass +0xdb18 / +0xdb1c), `k`: field_constant[0x98]. `tint` colours layer 0 / 1 (the palette slots). The quads drawn.
// T2 (Milestone 125): the picture moves down by the rows hidden above the view, kSkyDown at most, so that its deep colours show; where it ends
// above `end` its last row goes on, and the clouds too.
constexpr int kSkyDown = 50;
int DrawSky(const LoadedTexture &sky, const LoadedTexture &clouds, const render::TexColors tint[2], int x, int y, int k, float vw, float bottom, float end);
// The haze over it: from nothing at `from` to the fog's colour at `to` (smoothstep), where the ground begins.
void DrawSkyHaze(float vw, float from, float to, const render::Color &fog);

// --field-probe <out>: every row of the table at every tick of two loops: the parts and their quads, for check_field_art.py.
bool FieldProbe(const GameAssets &a, const std::string &out);

}  // namespace ffd::game::iart
