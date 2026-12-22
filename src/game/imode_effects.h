// imode_effects.h -- the i-mode drawings of Android's spell / hit effect pictures (efcimg2_<n>; PHASE2.md STEP 2). The verified effect
// code decides picture, region, place, turn, zoom, flip, colour and time of every draw; this names the i-mode pixels for it. Table:
// imode_effect_table.inc, made by tools/imode_art/effect_table.py (its rules, both games' anime data); judged by
// tools/imode_art/check_effect_art.py. A piece without an i-mode drawing of the same thing keeps Android's picture.
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "render/gles1_renderer.h"

namespace ffd::game {
struct GameAssets;
}

namespace ffd::game::iart {

struct Affine;
struct Call;
struct Quad;

// The loaded sheets of one Android picture.
struct EffectArt {
    struct Colours {
        render::Texture tex;
        int palette = 0;
    };
    struct Sheet {
        int index = -1;                // in the table
        bool own = false;              // a genuine i-mode sheet (`colours`: all it has); else one made in Android's colours
        std::vector<Colours> colours;
        render::Texture grey;          // genuine: the same pixels without their hue, for a colour i-mode has no palette of
        std::string file;
    };
    int number = -1;
    std::vector<Sheet> sheets;
    struct Hue3 {
        float c[3];
    };
    std::map<int, Hue3> android;            // table row -> the hue of Android's piece (grey: white), the strongest part 1
    std::map<int, std::vector<Hue3>> hues;  // table row -> per palette the hue of the drawing's own pixels
    render::Texture white;
    EffectArt() = default;
    EffectArt(const EffectArt &) = delete;
    EffectArt &operator=(const EffectArt &) = delete;
    ~EffectArt();
    const Sheet *Find(int index) const;
    std::string Name(const render::Texture *t) const;  // "<file>#<palette>" of a quad's texture ("" none of these)
};

// True: efcimg2_<n>_0 has Android's layout at half size in `path` (assets/imode_effects).
bool HalfEffect(const GameAssets &a, int n, std::string *path);
// The sheets for efcimg2_<n>_<p>; null: no table entry or a file is missing (named in `error`).
std::shared_ptr<EffectArt> LoadEffectArt(const GameAssets &a, int n, const std::vector<uint8_t> &android_rgba, int android_w, std::string *error);

// The quads of a call; `android`: the region keeps Android's picture (`out` empty). False: the region is not in the table.
bool PlaceEffect(const EffectArt &art, const Call &c, const Affine &m, std::vector<Quad> *out, bool *android);

}  // namespace ffd::game::iart
