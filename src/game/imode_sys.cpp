// imode_sys.cpp -- see imode_sys.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: ENHANCEMENT the system sheets' pictures in i-mode's drawing (the art table; the verified draws pick the cells)
#include "game/imode_sys.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <tuple>
#include <vector>

#include "fs/raw_resource.h"
#include "game/game_core.h"
#include "platform/platform.h"

namespace ffd::game::syspic {

namespace {

struct Entry {
    int16_t sheet, x, y, w, h;   // the Android region
    int16_t art, ix, iy, iw, ih;  // the i-mode drawing (0 icon_all, 1 btl_system, 2 the stand-in)
    int16_t dx, dy;               // its place in the Android box
};
constexpr Entry kTable[] = {
#include "game/imode_sys_table.inc"
};

// The newest build first (the same pictures in each).
constexpr const char *kBuilds[] = {"gladiators_hall_v1.7.0", "chapter5_v1.3.0", "chapter4_v1.3.0", "chapter3_v1.3.0", "chapter1_v1.0.0"};

int EnvInt(const char *name) {
    const char *s = std::getenv(name);
    return s ? std::atoi(s) : 0;
}

// PARITY: GLUE-ADAPTER the i-mode pictures' files, loaded once
const render::Texture *Art(const GameAssets &a, int art) {
    static std::array<render::Texture, 4> tex;
    static std::array<bool, 4> tried{};
    const size_t k = static_cast<size_t>(art);
    if (k >= tex.size()) return nullptr;
    if (!tried[k]) {
        tried[k] = true;
        std::string path;
        if (art == 2 || art == 3) {  // (3: the ATB gauge's frame, T117's recreation: tools/imode_art/make_atb_frame.py)
            const std::string f = a.assets_root + (art == 2 ? "imode_effects/sys_standin.png" : "imode_effects/sys_atb_frame.png");
            if (!a.assets_root.empty() && platform::FileExists(f)) path = f;
        } else if (!a.imode_dir.empty()) {
            for (const char *b : kBuilds) {
                const std::string p = a.imode_dir + b + (art == 0 ? "/icon_all.png" : "/btl_system.png");
                if (platform::FileExists(p)) {
                    path = p;
                    break;
                }
            }
        }
        std::vector<uint8_t> bytes;
        std::string why;
        if (path.empty() || !fs::ReadWholeFile(path, &bytes) || !render::LoadTexture(bytes.data(), bytes.size(), &tex[k], &why))
            std::printf("syscell: no i-mode picture %d (%s): Android's\n", art, path.empty() ? "not found" : why.c_str());
    }
    return tex[k].id ? &tex[k] : nullptr;
}

}  // namespace

// PARITY: GLUE-ADAPTER the i-mode sheet's texture (game/imode_window: the window corners of icon_all)
const render::Texture *SheetArt(const GameAssets &a, int art) { return Art(a, art); }

// PARITY: GLUE-ADAPTER the picture's name
int SheetOf(const LoadedTexture &t) { return t.name == "sysimg0_0" ? 0 : t.name == "sysimg1_0" ? 1 : -1; }

// PARITY: ENHANCEMENT test log
void CardLog(const std::string &what) {
    static const char *path = std::getenv("FFD_CARD_LOG");
    static std::set<std::string> seen;
    if (!path || !seen.insert(what).second) return;
    if (std::FILE *f = std::fopen(path, "a")) std::fprintf(f, "%s\n", what.c_str()), std::fclose(f);
}

// PARITY: GLUE-ADAPTER the log line (FFD_SYSCELL_LOG), once per picture and sheet
void Note(int sheet, const render::Rect &src, bool imode, const float *drawn) {
    static const bool log = EnvInt("FFD_SYSCELL_LOG") != 0;
    static std::set<std::tuple<int, int, int, int, int, bool, int, int>> seen;
    const int ix = drawn ? static_cast<int>(drawn[0]) : -1, iy = drawn ? static_cast<int>(drawn[1]) : -1;
    if (!log || !seen.insert({sheet, src.x, src.y, src.w, src.h, imode, ix, iy}).second) return;
    if (drawn)
        std::printf("syscell: sysimg%d %d %d %d %d imode %d %d %d %d\n", sheet, src.x, src.y, src.w, src.h, ix, iy, static_cast<int>(drawn[2]),
                    static_cast<int>(drawn[3]));
    else
        std::printf("syscell: sysimg%d %d %d %d %d %s\n", sheet, src.x, src.y, src.w, src.h, imode ? "imode" : "android");
}

// PARITY: ENHANCEMENT the table's entry for the verified draw's region
bool Find(const GameAssets &a, int sheet, float u, float v, float w, float h, Hit *hit) {
    if (sheet < 0) return false;
    const render::Rect src{static_cast<int>(u), static_cast<int>(v), static_cast<int>(w), static_cast<int>(h)};
    const Entry *e = nullptr;
    if (static_cast<float>(src.x) == u && static_cast<float>(src.y) == v && static_cast<float>(src.w) == w && static_cast<float>(src.h) == h)
        for (const Entry &t : kTable)
            if (t.sheet == sheet && t.x == src.x && t.y == src.y && t.w == src.w && t.h == src.h) e = &t;
    if (sheet == 1 && src.y >= 160 && (src.x == 8 || src.x == 80) && src.h == 16)  // (the words' rows: by language, PlayMissEfc / PlayStanEfc)
        CardLog((src.x == 8 ? "miss row " : "stun row ") + std::to_string((src.y - 160) / 16) + (e && a.imode_art ? " imode" : " android"));
    static const int canary = EnvInt("FFD_SYSCELL_CANARY");
    const render::Texture *tex = e && a.imode_art && canary != 1 ? Art(a, e->art) : nullptr;
    if (!tex) {
        Note(sheet, src, false);
        return false;
    }
    int ix = e->ix;
    static const int digit_canary = EnvInt("FFD_DIGIT_CANARY");  // the next digit's drawing (check_digits.py must fail)
    if (digit_canary == 1 && e->art == 1 && e->iy >= 16 && e->iy < 48 && e->sheet == 1) ix = ix / 8 % 10 == 9 ? ix - 72 : ix + 8;
    hit->tex = tex;
    hit->src[0] = static_cast<float>(ix), hit->src[1] = e->iy, hit->src[2] = e->iw, hit->src[3] = e->ih;
    Note(sheet, src, true, hit->src);
    hit->box[0] = e->dx, hit->box[1] = e->dy, hit->box[2] = static_cast<float>(e->iw * 2), hit->box[3] = static_cast<float>(e->ih * 2);
    return true;
}

namespace {
std::array<float, 4> g_last{};  // (C2: x, y, w, h in layout px)
}  // namespace

// PARITY: ENHANCEMENT i-mode's drawing at the verified place, else Android's region as before
bool DrawRegion(const GameAssets &a, int sheet, const render::Texture &android, const render::Rect &src, float x, float y, bool mirror,
                const render::Color &c) {
    Hit hit;
    if (Find(a, sheet, static_cast<float>(src.x), static_cast<float>(src.y), static_cast<float>(src.w), static_cast<float>(src.h), &hit)) {
        // (mirrored: the drawing's place mirrored inside the Android box)
        const float bx = mirror ? static_cast<float>(src.w) - hit.box[0] - hit.box[2] : hit.box[0];
        render::DrawSpriteRegion(*hit.tex,
                                 {static_cast<int>(hit.src[0]), static_cast<int>(hit.src[1]), static_cast<int>(hit.src[2]), static_cast<int>(hit.src[3])},
                                 render::SnapPx(x + bx), render::SnapPx(y + hit.box[1]), 2.f, mirror, c);
        g_last = {render::SnapPx(x + bx), render::SnapPx(y + hit.box[1]), hit.src[2] * 2.f, hit.src[3] * 2.f};
        return true;
    }
    if (android.id) render::DrawSpriteRegion(android, src, x, y, 1.f, mirror, c);
    g_last = {x, y, static_cast<float>(src.w), static_cast<float>(src.h)};
    return false;
}

// PARITY: ENHANCEMENT test log (C2, Milestone 190): the last DrawRegion's drawn box
std::array<float, 4> LastBox() { return g_last; }

}  // namespace ffd::game::syspic
