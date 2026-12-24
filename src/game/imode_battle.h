// imode_battle.h -- which i-mode drawing stands for a region of an Android battle picture, and where (PHASE2.md STEP 2: P1 and the
// default size). The verified draw decides picture, region, place, turn, flip and time; this names the i-mode pixels for it: one
// i-mode pixel = 2 x 2 Android pixels, times the zoom of the verified draw. Tables: imode_battle_table.inc, made by
// tools/imode_art/battle_table.py from the two games' own anime data; checked by tools/imode_art/check_battle_art.py.
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <string>
#include <vector>

#include "game/asset_override.h"

namespace ffd::game::iart {

// x' = a x + b y + c, y' = d x + e y + f
struct Affine {
    float a = 1, b = 0, c = 0, d = 0, e = 1, f = 0;
};
// The weapon effect a draw belongs to: btlefc_sp.dat 2:<effect>, its layer and tick, and the layer's matrix before its own place
// (the attacker's middle). effect -1: none.
struct Hold {
    int effect = -1, layer = -1, tick = 0;
    Affine at;
};
// The call of the verified draw: the region (u, v, uw, vh) of the picture into the rectangle (x, y, w, h) under `m`.
struct Call {
    float x = 0, y = 0, w = 0, h = 0, u = 0, v = 0, uw = 0, vh = 0;
    int flip = 0;
    int tick = 0;  // the effect's time: the frame of a drawing that moves by itself
    // The verified draw's colour and the effect's colour variant (MtxGraphics3D +0x5bc.., null: none): an effect sheet's palette.
    float tint[3] = {1.f, 1.f, 1.f};
    int env_mode = 0;
    const float *env = nullptr;
};
// One quad to draw: corners (top left, top right, bottom left, bottom right of the rectangle), texture coordinates, alpha.
struct Quad {
    float xy[8], uv[8];
    float alpha = 1.f;
    const render::Texture *tex = nullptr;  // null: the picture's own texture
    bool painted = false;                  // `paint` instead of the draw's colour and variant (only its alpha stays)
    float paint[3] = {1.f, 1.f, 1.f};
};
// `s` = the texture's pixels, into (x, y, w, h) under `m`; `flip` as the i-mode data has it: bit 0 left-right, bit 1 top-bottom, then bit 2 a
// quarter turn to the left.
Quad MakeQuad(const render::Texture &t, const float s[4], float x, float y, float w, float h, int flip, const Affine &m, float alpha);

// The quads for `call`, in order; nothing for a blank picture. False: no table entry for this region (counted, named in the log;
// `out` then holds the region itself at the picture's own ratio). `held`: the weapon was placed in the hand (by `hold`).
bool Place(const LoadedTexture &t, const Call &call, const Affine &m, const Hold &hold, bool snap, std::vector<Quad> *out, bool *held = nullptr);

// T173 / T174: a person's sheet without battle poses (the first three rows of the walking sheet, its first 3, 4 or 5 columns), as a battle's enemy: Cid, the Devoted Wife.
inline bool ShortWalk(const LoadedTexture &t) {
    return t.kind == OverrideKind::Imode && t.layout == ArtLayout::Region && (t.tex.width == 48 || t.tex.width == 64 || t.tex.width == 80) && t.tex.height == 72 && t.name.rfind("fldchr", 0) == 0;
}
// True when Place knows the picture's layout (an i-mode battle picture).
inline bool Knows(const LoadedTexture &t) { return (t.layout != ArtLayout::Region && t.layout < ArtLayout::Field) || ShortWalk(t); }

// T174: an i-mode picture drawn without a table (the region at the two pictures' ratio), into FFD_ART_LOG too: tools/imode_art/check_blank.py.
void NoteRegion(const LoadedTexture &t, const Call &c, const float px[4]);

// The i-mode cell (x, y, w, h) that shows the grid cell an Android body region lies in, and the Android place of its top-left
// corner in the sheet; false: none.
bool BodyCell(ArtLayout layout, float u, float v, float uw, float vh, int cell[4], float at[2]);

// Pictures drawn through a table / regions without an entry, since the last call.
struct Count {
    long drawn = 0, weapons = 0, small = 0, missing = 0, effects = 0, stays = 0;  // (stays: efcimg2 pieces that keep Android's picture)
};
Count TakeCount();
const Count &Drawn();  // (so far)
// (Milestone 214, T150 WEAPONS) FFD_ART_LOG: a "# <mark>" line and each draw logged again after it (one battle's own draws).
void ArtLogMark(const std::string &mark);
long WeaponDraws();  // (every weapon draw so far, never reset)

// --art-probe <in> <out>: each line "<picture> <x y w h> <u v uw vh> <flip> <a b d e> <effect> <layer> <tick>" through Place, unsnapped.
bool Probe(const GameAssets &a, const std::string &in, const std::string &out);

}  // namespace ffd::game::iart
