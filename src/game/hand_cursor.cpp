// hand_cursor.cpp -- see hand_cursor.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: ENHANCEMENT the cursor's i-mode picture and its test check (the state drawn is the verified code's)

#include "game/pad_crawl.h"
#include "game/hand_cursor.h"

#include "game/sprite_list.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "game/asset_override.h"
#include "game/imode_sys.h"
#include "game/menu_view_impl.h"
#include "game/menu_view_live.h"
#include "game/text_room.h"
#include "game/mtx_anm.h"
#include "render/bitmap_font.h"
#include "render/gles1_renderer.h"

namespace ffd::game::cursor {

namespace {

struct Art {
    render::Rect src;    // icon_all.png
    int32_t w, h;        // the Android cell's box
};
constexpr int32_t kArtScale = 2;
constexpr render::Rect kHandCell{161, 113, 30, 30};  // sysanm.dat block 0, cell 0
constexpr Art kArt[2] = {{{8, 40, 16, 16}, 30, 30}, {{26, 49, 12, 7}, 24, 14}};

struct State {
    int32_t cell;
    float x, y;
    int32_t flip, alpha;
    bool operator<(const State &o) const {
        return std::tie(cell, x, y, flip, alpha) < std::tie(o.cell, o.x, o.y, o.flip, o.alpha);
    }
    bool operator==(const State &o) const { return !(*this < o) && !(o < *this); }
};
std::vector<State> g_want, g_drawn;
uint64_t g_frames = 0, g_cursors = 0;
bool g_bobbed = false;  // (the crawl log notes a list hand's place before its bob)
int g_bad = 0;

int EnvInt(const char *name) {
    const char *s = std::getenv(name);
    return s ? std::atoi(s) : 0;
}
int Canary() {
    static const int v = EnvInt("FFD_CURSOR_CANARY");
    return v;
}

const render::Texture &ImodeIcons(GameCore &game) {  // icon_all.png (the same cursor pixels in every chapter)
    static render::Texture t;
    static bool tried = false;
    if (!tried) {
        tried = true;
        std::string why;
        if (!LoadImodePng(game.assets(), "icon_all.png", &t, &why))
            std::printf("cursor: no i-mode icon_all.png (%s): the Android hand\n", why.c_str());
    }
    return t;
}

// One cursor cell: its top left corner, the flip inside its own box.
void Put(GameCore &game, Cell cell, const render::Texture &android, const render::Rect &cell_src, float x, float y, int32_t flip,
         int32_t alpha) {
    const Art &art = kArt[cell];
    if (Canary() == 2) flip = 0;
    if (Checking()) g_drawn.push_back({cell, x, y, flip, alpha});
    if (!g_bobbed) crawl::Hand(x, y);
    const render::Color c{1.f, 1.f, 1.f, static_cast<float>(std::clamp(alpha, 0, 255)) / 255.f};
    syspic::Note(cell == kHand ? 0 : 1, cell_src, game.assets().imode_art && ImodeIcons(game).id);  // (the system pictures' check: game/imode_sys.h)
    if (game.assets().imode_art && ImodeIcons(game).id) {
        const int32_t w = art.src.w * kArtScale, h = art.src.h * kArtScale;
        if (cell == kHand && !g_bobbed) textroom::Hand(x + static_cast<float>(art.w - w) * 0.5f, y + static_cast<float>(art.h - h) * 0.5f, static_cast<float>(w), static_cast<float>(h));
        render::DrawSpriteRegion(ImodeIcons(game), art.src, x + static_cast<float>(art.w - w) * 0.5f,
                                 y + static_cast<float>(art.h - h) * 0.5f, static_cast<float>(kArtScale), (flip & 1) != 0, c);
    } else if (android.id) {
        render::DrawSpriteRegion(android, cell_src, x, y, 1.f, (flip & 1) != 0, c);
    }
}

// sysanm.dat for the verified animation player (block 1: the battle's icons).
// PARITY: GLUE-ADAPTER sysanm.dat's bytes for the VERIFIED animation player
struct AnmFile final : mtx::Host {
    static constexpr uint64_t kBase = 0x1000, kImages = 0x100000, kTex = 0x200000;
    std::vector<uint8_t> d;
    std::array<uint8_t, 8> image{0, 0, 0x20, 0, 0, 0, 0, 0};
    std::array<uint8_t, mtx::kAnmDataSize> data{};
    const uint8_t *Read(uint64_t a, size_t n) override {
        if (a >= kImages && a + n <= kImages + 8) return image.data() + (a - kImages);
        return a >= kBase && a + n <= kBase + d.size() ? d.data() + (a - kBase) : nullptr;
    }
    uint8_t *Write(uint64_t, size_t) override { return nullptr; }
    uint64_t Malloc(int32_t) override { return 0; }
    void Free(uint64_t) override {}
    AnmFile(GameCore &game, size_t block) {
        if (!game.assets().obb || !game.assets().obb->Read("sysanm.dat", &d) || d.size() < 16) return;
        mtx::AnmDataSetData(*this, data.data(), kBase, ability::S32(&d[4 + 4 * block]));
    }
};

// PARITY: GLUE-ADAPTER the renderer of the VERIFIED MtxAnmCtrl::Draw
struct MarkerGfx final : mtx::AnmGfx {
    GameCore &game;
    int32_t alpha;
    float x = 0.f, y = 0.f;
    int32_t flip = 0;
    std::optional<std::pair<float, float>> *place;  // only where, nothing drawn
    MarkerGfx(GameCore &g, int32_t a, std::optional<std::pair<float, float>> *p) : game(g), alpha(a), place(p) {}
    void Translate(float dx, float dy, float) override { x += flip & 1 ? -dx : dx, y += dy; }
    void Flip(int32_t f) override { flip ^= f; }
    float turn = 0.f;
    void RotateRad(float r) override { turn += flip & 1 ? -r : r; }  // (the marker's cells are turned by 270 degrees)
    void DrawImageEx(uint64_t, float, float, float w, float h, float u, float v, float, float, int32_t f, uint32_t, int32_t) override {
        const float left = flip & 1 ? x - w : x;
        if (place) {
            *place = std::pair(left, y);
            return;
        }
        static LoadedTexture icons;
        static bool tried = false;
        if (!tried) {
            tried = true;
            std::string why;
            if (!LoadTextureWithOverride(game.assets(), "sysimg1_0.dat", &icons, &why))
                std::printf("cursor: sysimg1_0.dat: %s\n", why.c_str());
        }
        const render::Rect src{static_cast<int>(u), static_cast<int>(v), static_cast<int>(w), static_cast<int>(h)};
        render::PushRotateAbout(x, y, turn);
        Put(game, kMarker, icons.tex, src, left, y, (flip ^ f) & 1, alpha);
        render::PopTransform();
    }
};

}  // namespace

void DrawListHand(GameCore &game, float x, float y, int32_t ticks, bool bob, int32_t alpha) {
    const float d = bob ? static_cast<float>(menucls::view::CursorBob(ticks)) : 0.f;  // GameClass::DrawCursor's (VERIFIED)
    Expect(kHand, std::floor(x) + d, std::floor(y), 0, alpha);
    crawl::Hand(std::floor(x), std::floor(y));
    if (game.assets().imode_art) {  // (C2: the hand's place at rest, before the verified bob)
        const Art &art = kArt[kHand];
        textroom::Hand(std::floor(x) + static_cast<float>(art.w - art.src.w * kArtScale) * 0.5f, std::floor(y) + static_cast<float>(art.h - art.src.h * kArtScale) * 0.5f,
                       static_cast<float>(art.src.w * kArtScale), static_cast<float>(art.src.h * kArtScale));
    }
    g_bobbed = true;
    DrawHand(game, std::floor(x) + (Canary() == 1 ? 0.f : d), std::floor(y), 0, alpha);
    g_bobbed = false;
}

void DrawHand(GameCore &game, float x, float y, int32_t flip, int32_t alpha) {
    Put(game, kHand, game.assets().sysimg0, kHandCell, x, y, flip, alpha);
}

namespace {
// PARITY: GLUE-ADAPTER the icon calls (VERIFIED, game/sprite_list.h) on their block of sysanm.dat
void DrawCall(AnmFile &file, mtx::AnmGfx &g, const sprites::IconCall &c) {
    mtx::AnmDataDraw(file, g, file.data.data(), AnmFile::kImages, c.id, c.time, c.x, c.y, 0.f, c.flip, static_cast<uint32_t>(c.color));
}
void Marker(GameCore &game, int32_t time, int32_t flip, float x, float y, int32_t alpha, std::optional<std::pair<float, float>> *place) {
    static AnmFile file(game, 1);
    if (file.d.empty()) return;
    MarkerGfx g(game, alpha, place);
    DrawCall(file, g, sprites::DrawBtlIconAnime(1, time, x, y, flip, alpha));
}
}  // namespace

void DrawMarker(GameCore &game, int32_t time, int32_t flip, float x, float y, int32_t alpha) {
    Marker(game, time, flip, x, y, alpha, nullptr);
}
std::optional<std::pair<float, float>> MarkerPlace(GameCore &game, int32_t time, int32_t flip, float x, float y) {
    std::optional<std::pair<float, float>> at;
    Marker(game, time, flip, x, y, 0xff, &at);
    return at;
}

void DrawIconAnime(GameCore &game, int32_t anime, int32_t time, float x, float y) {
    struct Gfx final : mtx::AnmGfx {
        GameCore &game;
        float x = 0.f, y = 0.f;
        explicit Gfx(GameCore &g) : game(g) {}
        void Translate(float dx, float dy, float) override { x += dx, y += dy; }
        void DrawImageEx(uint64_t, float, float, float w, float h, float u, float v, float, float, int32_t f, uint32_t, int32_t) override {
            const render::Rect src{static_cast<int>(u), static_cast<int>(v), static_cast<int>(w), static_cast<int>(h)};
            if (src.x == kHandCell.x && src.y == kHandCell.y) {  // (anime 1: the hand, its bob in the frames)
                Expect(kHand, std::floor(x), std::floor(y), f & 1, 0xff);
                return DrawHand(game, std::floor(x), std::floor(y), f & 1, 0xff);
            }
            syspic::DrawRegion(game.assets(), 0, game.assets().sysimg0, src, std::floor(x), std::floor(y), (f & 1) != 0, {1.f, 1.f, 1.f, 1.f});
        }
    } g(game);
    static AnmFile file(game, 0);
    if (!file.d.empty()) DrawCall(file, g, sprites::DrawIconAnime(anime, time, x, y, 0, 0xff, -1));
}

void DrawStatusAnime(GameCore &game, int32_t anime, int32_t time, int32_t flip, float x, float y, int32_t alpha) {
    struct Gfx final : mtx::AnmGfx {
        GameCore &game;
        float x = 0.f, y = 0.f, a;
        int32_t flip = 0;
        Gfx(GameCore &g, float al) : game(g), a(al) {}
        std::vector<std::array<float, 3>> kept;  // T171: each piece of a mark starts from the mark's place, not from the piece before it
        void PushMatrix() override { kept.push_back({x, y, static_cast<float>(flip)}); }
        void PopMatrix() override {
            static const bool canary = std::getenv("FFD_T171_CANARY") != nullptr;  // (as before T171: block t171 must fail)
            if (!canary) x = kept.back()[0], y = kept.back()[1], flip = static_cast<int32_t>(kept.back()[2]);
            kept.pop_back();
        }
        void Translate(float dx, float dy, float) override { x += flip & 1 ? -dx : dx, y += dy; }
        void Flip(int32_t f) override { flip ^= f; }
        void DrawImageEx(uint64_t, float, float, float w, float h, float u, float v, float, float, int32_t f, uint32_t, int32_t) override {
            static LoadedTexture sheet;
            static bool tried = false;
            std::string why;
            if (!std::exchange(tried, true) && !LoadTextureWithOverride(game.assets(), "sysimg1_0.dat", &sheet, &why))
                std::printf("battle: sysimg1_0.dat: %s\n", why.c_str());
            syspic::DrawRegion(game.assets(), 1, sheet.tex, {static_cast<int>(u), static_cast<int>(v), static_cast<int>(w), static_cast<int>(h)},
                               flip & 1 ? x - w : x, y, ((flip ^ f) & 1) != 0, {1.f, 1.f, 1.f, a});
        }
    } g(game, static_cast<float>(alpha) / 255.f);
    static AnmFile file(game, 3);
    if (!file.d.empty()) DrawCall(file, g, sprites::DrawBtlStatusAnime(anime, time, x, y, flip, alpha));
}

bool Checking() {
    static const bool on = EnvInt("FFD_CURSOR_CHECK") != 0;
    return on;
}

void Expect(Cell cell, float x, float y, int32_t flip, int32_t alpha) {
    if (Checking()) g_want.push_back({cell, x, y, flip, alpha});
}

void EndFrame(uint64_t tick) {
    if (!Checking()) return;
    ++g_frames;
    g_cursors += g_drawn.size();
    std::sort(g_want.begin(), g_want.end());
    std::sort(g_drawn.begin(), g_drawn.end());
    if (!(g_want == g_drawn) && ++g_bad <= 5) {
        const auto list = [](const std::vector<State> &v) {
            std::string s;
            for (const State &c : v)
                s += " " + std::to_string(c.cell) + ":" + std::to_string(c.x) + "," + std::to_string(c.y) + "," + std::to_string(c.flip) +
                     "," + std::to_string(c.alpha);
            return s;
        };
        std::printf("cursor check: tick %llu want%s drawn%s\n", static_cast<unsigned long long>(tick), list(g_want).c_str(),
                    list(g_drawn).c_str());
    }
    g_want.clear();
    g_drawn.clear();
}

int Report() {
    if (!Checking()) return 0;
    const unsigned glyphs = render::BitmapFont::cursor_glyphs();
    const int bad = g_bad + static_cast<int>(glyphs);
    std::printf("cursor check: %llu frames, %llu cursors, %d frames differ, %u pixel-font cursors: %s\n",
                static_cast<unsigned long long>(g_frames), static_cast<unsigned long long>(g_cursors), g_bad, glyphs,
                bad ? "FAILED" : "passed");
    return bad;
}

}  // namespace ffd::game::cursor
