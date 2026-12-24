// field_chara_draw.cpp -- Milestone 92: the field charas drawn from the verified state. Each chara record goes
// through the VERIFIED FieldClass::DrawChara (game/field_drawchara.cpp: chip-flag hiding, the mode-1 half-alpha
// passes, alpha, offsets) and its MtxAnmCtrl (chr_.anim, run by the verified chara code and mtx::AnmExec) is drawn
// by the VERIFIED MtxAnmCtrl::Draw / MtxAnmData::Draw (game/mtx_anm.cpp): the anime block (+0xac), anime id, frame
// and part flips are the original's. The renderer below maps each DrawImageEx region to the port's art.
//
// This software may be modified and distributed under the terms of the MIT license.
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "game/field_drawchara.h"
#include "game/field_player.h"
#include "game/field_scene.h"
#include "game/imode_battle.h"
#include "game/imode_field.h"
#include "render/gles1_renderer.h"
#include "render/icp_image.h"

namespace ffd::game {

namespace {

constexpr int kGridPx = 50;                 // Android chara sheets: 5 x 6 cells on a 50 px grid (48 px used)
constexpr int kImodeW = 16, kImodeH = 24;   // i-mode walking-sheet cell

// PARITY: GLUE-ADAPTER (see above)
int32_t S32(const uint8_t *p) {
    int32_t v;
    std::memcpy(&v, p, 4);
    return v;
}
// PARITY: GLUE-ADAPTER (see above)
int16_t S16(const uint8_t *p) {
    int16_t v;
    std::memcpy(&v, p, 2);
    return v;
}
// PARITY: GLUE-ADAPTER (see above)
uint64_t U64(const uint8_t *p) {
    uint64_t v;
    std::memcpy(&v, p, 8);
    return v;
}

// PARITY: ENHANCEMENT the Android cell (column, row on the 50 px grid) -> the i-mode townspeople sheet (48 / 64 x 72:
// rows down, up, left; columns 0 1 2). From field_anm.dat block 1: Android's stand = column 0, walk = columns 1 0 2 0. i-mode's sheets
// have the same order (T65, Milestone 174: in every row column 0 is the stand, columns 1 and 2 the two steps -- their lower bodies
// mirror each other in the front / back rows, and the side row's column 0 has the narrowest feet: tools/imode_art/t65_poses.py), so
// the column stays; before M174 the stand was taken for the middle column and every standing townsman showed a step (sideways a
// stride). Column 3's poses: a 64-wide sheet's fourth column, the same row (T31, Milestone 172: in every sheet where Android has a
// pose in column 3, i-mode's 64-wide sheet has it in the same row; tools/imode_art/sprite_identity.py --poses). Other poses (column 4 /
// rows >= 3, a 48-wide sheet's column 3) have no townspeople cell: the front stand (0, 0). FFD_T65_CANARY=middle: the old mapping.
void TownspeopleCell(int col, int row, int sheet_w, int *ic, int *ir) {
    static const bool middle = [] { const char *e = std::getenv("FFD_T65_CANARY"); return e && !std::strcmp(e, "middle"); }();
    static constexpr int kOld[3] = {1, 0, 2};
    if (row < 3 && col < 3) {
        *ic = middle ? kOld[col] : col;
        *ir = row;
    } else if (row < 3 && col == 3 && sheet_w >= 64) {
        *ic = 3;
        *ir = row;
    } else {
        *ic = middle ? 1 : 0;
        *ir = 0;
    }
}

// MtxGraphics3D's calls from the verified MtxAnmCtrl::Draw / MtxAnmData::Draw, drawn: a 2D affine matrix stack in
// the original's screen space (x' = a x + b y + c, y' = d x + e y + f); each DrawImageEx's region is mapped to the
// port's art and placed relative to the chara's anchor (the port's spot).
// PARITY: ENHANCEMENT the renderer of the verified draw decisions
struct CharaGfx final : mtx::AnmGfx {
    using M = iart::Affine;
    M m;
    std::vector<M> st;
    // The region (u, v, w, h) into the rectangle (x, y, w, h) under `at`, mirrored by flip's bits 0 (left-right) and 1 (top-bottom).
    std::function<void(uint64_t tex, const M &at, float x, float y, int u, int v, int w, int h, int flip, uint32_t color)> draw;
    bool drop_flip = false;  // FFD_DRAW_CANARY: the part flip is dropped
    void PushMatrix() override { st.push_back(m); }
    void PopMatrix() override {
        if (!st.empty()) {
            m = st.back();
            st.pop_back();
        }
    }
    void Translate(float x, float y, float) override {
        m.c += m.a * x + m.b * y;
        m.f += m.d * x + m.e * y;
    }
    void Flip(int32_t f) override {
        if (f & 1) m.a = -m.a, m.d = -m.d;
        if (f & 2) m.b = -m.b, m.e = -m.e;
    }
    void RotateRad(float r) override {  // (field_anm.dat's block 55)
        if (r == 0.f) return;
        const float c = std::cos(r), n = std::sin(r), ma = m.a, md = m.d;
        m.a = ma * c + m.b * n, m.b = m.b * c - ma * n;
        m.d = md * c + m.e * n, m.e = m.e * c - md * n;
    }
    void Scale(float x, float y, float, float) override {
        m.a *= x, m.d *= x;
        m.b *= y, m.e *= y;
    }
    void DrawImageEx(uint64_t tex, float x, float y, float w, float, float uu, float vv, float uw, float vh,
                     int32_t flip, uint32_t color, int32_t) override {
        if (uw <= 0.f || vh <= 0.f) return;
        M at = m;
        if (drop_flip) flip = 0;
        // MtxGraphics3D::DrawImageEx @ 0x373aa4, its corners by flip 1..7 (table 0x3180a7): bit 0 mirrors, bit 1 turns upside down, then
        // bit 2 turns the picture a quarter to the left, inside the box (x, y, h, w).
        if (flip & 4) {
            at = {-m.b, m.a, m.a * x + m.b * (y + w) + m.c, -m.e, m.d, m.d * x + m.e * (y + w) + m.f};
            x = y = 0.f;
        }
        draw(tex, at, x, y, static_cast<int>(uu), static_cast<int>(vv), static_cast<int>(uw), static_cast<int>(vh), flip & 3, color);
    }
};

// FFD_FLOOR_CHECK (B4): draws one sprite quad and compares the window before and after: every pixel outside its opaque texels is the
// floor's, every one inside has the texel's colour. Upright quads in the sheet's own colours only.
// PARITY: ENHANCEMENT test tool
void CheckFloor(GameCore &game, const render::Texture &tx, const float *xy, const float *uv, const render::Color &c, uint64_t *sprites, uint64_t *pixels,
                uint64_t *floor_bad, uint64_t *texel_bad) {
    const bool plain = c.r == 1.f && c.g == 1.f && c.b == 1.f && c.a == 1.f && xy[1] == xy[3] && xy[0] == xy[4] && uv[1] == uv[3] && render::PlainTexColors();
    if (!plain) return render::DrawTexturedQuadXY(tx, xy, uv, c);
    const int w = game.view().w, h = game.window_height();
    const float k = game.view().scale;
    std::vector<uint8_t> before, after, sheet;
    render::ReadPixels(h, 0, 0, w, h, &before);
    render::DrawTexturedQuadXY(tx, xy, uv, c);
    render::ReadPixels(h, 0, 0, w, h, &after);
    if (!render::ReadTexture(tx, &sheet)) return;
    ++*sprites;
    const double x0 = std::lround(xy[0] * k * 2.f) * 0.5, y0 = std::lround(xy[1] * k * 2.f) * 0.5;  // (window pixels, halves at half scales)
    const double x1 = std::lround(xy[6] * k * 2.f) * 0.5, y1 = std::lround(xy[7] * k * 2.f) * 0.5;
    const double u0 = std::lround(uv[0] * static_cast<float>(tx.tex_w)), v0 = std::lround(uv[1] * static_cast<float>(tx.tex_h));
    const double u1 = std::lround(uv[6] * static_cast<float>(tx.tex_w)), v1 = std::lround(uv[7] * static_cast<float>(tx.tex_h));
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const double fx = (x + 0.51 - x0) / (x1 - x0), fy = (y + 0.51 - y0) / (y1 - y0);  // (a centre on an edge: the right / lower side's)
            const size_t i = static_cast<size_t>(y * w + x) * 4;
            const uint8_t *want = &before[i];
            bool inside = false;
            if (fx >= 0. && fx < 1. && fy >= 0. && fy < 1.) {
                const int u = static_cast<int>(std::floor(u0 + (u1 - u0) * fx)), v = static_cast<int>(std::floor(v0 + (v1 - v0) * fy));
                const uint8_t *t = &sheet[static_cast<size_t>(v * tx.tex_w + u) * 4];
                if (t[3] > 0 && t[3] < 255) continue;
                if (t[3] == 255) want = t, inside = true;
            }
            ++*pixels;
            if (!std::memcmp(want, &after[i], 3)) continue;
            if (++*(inside ? texel_bad : floor_bad) <= 4)
                std::printf("field: floor check: %s pixel (%d,%d) of a sprite at (%.1f,%.1f) to (%.1f,%.1f), texels %.0f,%.0f to %.0f,%.0f, is (%d,%d,%d), not (%d,%d,%d)\n", inside ? "sprite" : "floor", x, y, x0, y0, x1, y1, u0, v0, u1, v1,
                            after[i], after[i + 1], after[i + 2], want[0], want[1], want[2]);
        }
}

}  // namespace

// PARITY: GLUE-ADAPTER the animators' address space (InitCharaRecords: FieldClass::Initialize / InitCharaAnime's
// Release of the 64 animators on a new FieldClass state)
void FieldScene::AnmMem::Reset() {
    heap.clear();
    next = kHeap;
    std::fill(tex.begin(), tex.end(), 0);
    tex_image.fill({-1, 0});
    for (auto &a : anm2) mtx::AnmInitialize(a.data());
}

// PARITY: GLUE-ADAPTER
uint8_t *FieldScene::AnmMem::At(uint64_t a, size_t n) {
    if (a >= kFile && f && a - kFile + n <= f->anm_file_.size()) return f->anm_file_.data() + (a - kFile);
    if (a >= kTex && a - kTex + n <= tex.size()) return tex.data() + (a - kTex);
    if (a >= kAnm && f && a - kAnm + n <= f->chr_.anim.size() * 0xf0) {
        const uint64_t o = a - kAnm;
        if (o % 0xf0 + n > 0xf0) return nullptr;
        return f->chr_.anim[o / 0xf0].b.data() + o % 0xf0;
    }
    if (a >= kAnm2 && a - kAnm2 + n <= anm2.size() * 0xf0) {
        const uint64_t o = a - kAnm2;
        if (o % 0xf0 + n > 0xf0) return nullptr;
        return anm2[o / 0xf0].data() + o % 0xf0;
    }
    if (a >= kUi && a - kUi + n <= ui.size()) return ui.data() + (a - kUi);
    if (a >= kHeap && a < kAnm) {
        auto it = heap.upper_bound(a);
        if (it == heap.begin()) return nullptr;
        --it;
        if (a - it->first + n <= it->second.size()) return it->second.data() + (a - it->first);
    }
    return nullptr;
}

// PARITY: GLUE-ADAPTER _MALLOC (zeroed blocks at increasing addresses) / _FREE
uint64_t FieldScene::AnmMem::Malloc(int32_t n) {
    if (n < 0) return 0;
    const uint64_t a = next;
    heap[a].assign(static_cast<size_t>(n < 1 ? 1 : n), 0);
    next += (static_cast<uint64_t>(n < 1 ? 1 : n) + 15) & ~uint64_t{15};
    return a;
}
// PARITY: GLUE-ADAPTER
void FieldScene::AnmMem::Free(uint64_t p) { heap.erase(p); }

// PARITY: GLUE-ADAPTER the Android sheet (the fallback for i-mode art without a matching layout)
const LoadedTexture *FieldScene::AndroidCharaTexture(int image, int palette) {
    if (image < 0 || !game_) return nullptr;
    const auto key = std::make_pair(image, palette);
    auto it = android_tex_.find(key);
    if (it != android_tex_.end()) return it->second.tex.id ? &it->second : nullptr;
    LoadedTexture &t = android_tex_[key];
    const GameAssets &a = game_->assets();
    const std::string name = CharaFile(a, image, palette);
    std::vector<uint8_t> b, rgba;
    int w = 0, h = 0;
    std::string why;
    if (a.obb->Read(name, &b) && render::DecodeTextureRgba(b.data(), b.size(), &rgba, &w, &h, &why) &&
        render::UploadRgba(rgba.data(), w, h, &t.tex)) {
        t.source = name;
        return &t;
    }
    std::printf("field: android chara %s: %s\n", name.c_str(), why.c_str());
    return nullptr;
}

namespace {
// PARITY: ENHANCEMENT test tool
std::FILE *ShakeLog() {
    static std::FILE *const f = std::getenv("FFD_SHAKE_LOG") ? std::fopen(std::getenv("FFD_SHAKE_LOG"), "w") : nullptr;
    return f;
}
// FFD_SPRITE_LOG=<file> (STEP 5 "Sprites", Milestone 173; tools/imode_art/check_sprites.py): per frame "F <n>", per drawn quad of a chara
// "S <frame> <rec> <picture> <I|A> <side 0-1 / its texels> <side 0-2 / its texels> <zoom x> <zoom y> <scale> <u0> <v0> <u1> <v1> <w> <h> <cut>
// <x0> <y0>": the picture's kind (I = i-mode's own pixels, A = Android's) from the loader, the verified matrix's zoom and the view's scale,
// the source rectangle in texels and the picture's size; "M <frame> <rec> <image> <palette>": a chara whose picture is not loaded.
// FFD_SPRITE_CANARY=scale: the player's i-mode cells at 3 x 3 Android pixels (the check must fail).
// PARITY: ENHANCEMENT test tool
std::FILE *SpriteLog() {
    static std::FILE *const f = std::getenv("FFD_SPRITE_LOG") ? std::fopen(std::getenv("FFD_SPRITE_LOG"), "w") : nullptr;
    return f;
}
unsigned long long g_sprite_frame = 0;
// FFD_T64_LOG=<file> (T64, Milestone 174; tools/check_t64.py): per drawn quad of a chara cut by the mode-1 scissor (forest / water:
// DrawCharaAt's two passes) "C <frame> <rec> <alpha> <top> <bottom> <scissor top> <scissor bottom> <scale>" in the port's rows; frames
// counted by FFD_SPRITE_LOG's "F" (FFD_T64_LOG alone counts them too).
// PARITY: ENHANCEMENT test tool
std::FILE *T64Log() {
    static std::FILE *const f = std::getenv("FFD_T64_LOG") ? std::fopen(std::getenv("FFD_T64_LOG"), "w") : nullptr;
    return f;
}
}  // namespace

// PARITY: ENHANCEMENT test tool
void FieldScene::SpriteLogFrame() const {
    // (T118, Milestone 203: the field trace's tick this frame draws and the interpolation between it and the tick before)
    // (M204: "V <frame>" after it when the frame is drawn in the 3D / tilted view -- tools/t118/draw_check.py counts its charas as 3D
    //  even where a sprite's zoom happens to be 1, e.g. 12:1698's player at the look point)
    if (std::FILE *const f = SpriteLog()) {
        std::fprintf(f, "F %llu %d %.4f\n", ++g_sprite_frame, field_trace_tick_, static_cast<double>(map_alpha_));
        if (view3d_.is_3d()) std::fprintf(f, "V %llu\n", g_sprite_frame);
        // (M206: "W <frame> <map w> <map h> <loop x, y of each layer>" -- the verified Axis wraps a looping layer's charas by the map's
        //  size (field_drawchara.cpp: Srem(p - scroll + span, span)); draw_check.py wraps its anchor the same way, 9:450)
        std::fprintf(f, "W %llu %d %d", g_sprite_frame, chr_.map.width, chr_.map.height);
        for (int32_t l = 0; chr_.map.layers && l < chr_.map.layer_count; ++l)
            std::fprintf(f, " %d,%d", chr_.map.layers[l].loop_x, chr_.map.layers[l].loop_y);
        std::fprintf(f, "\n");
    } else if (T64Log()) ++g_sprite_frame;
}

// FFD_SHAKE_CANARY=1 (tests): the drawing before Milestone 132, the shake twice and in whole ticks.
// PARITY: ENHANCEMENT test tool
bool FieldScene::ShakeCanary() {
    static const bool on = std::getenv("FFD_SHAKE_CANARY") != nullptr;
    return on;
}
// PARITY: GLUE-ADAPTER the verified shake record's words as this tick's MoveScroll read them
void FieldScene::StepShake(bool restart) {
    const auto &w = fx_shake_.w;
    shake_steps_[0] = shake_steps_[1];
    shake_steps_[1] = {w[6], w[7], static_cast<uint8_t>(w[2]), {static_cast<uint32_t>(w[13]), static_cast<uint32_t>(w[14])}};
    if (restart) shake_steps_[0] = shake_steps_[1];
}
// PARITY: GLUE-ADAPTER DrawChara's condition @ 0x3bff2c (FL+0 bit 1, or the VERIFIED IsShakeTargetOfChara)
int FieldScene::OwnShake(const ShakeStep &s, const game::fieldchr::Chara &c) {
    fielddraw::View v;
    v.shake_bits[0] = s.bits[0], v.shake_bits[1] = s.bits[1];
    return (s.fl0 & 2) || fielddraw::IsShakeTargetOfChara(v, c) ? 1 : 0;
}
// The ground's shake between the last two ticks (FL+0 bit 0: the scroll +0x28 = +0x00 - the shake, in both views).
// PARITY: ENHANCEMENT render interpolation
std::array<float, 2> FieldScene::GroundShake(float alpha) const {
    const ShakeStep &a = shake_steps_[0], &b = shake_steps_[1];
    const auto mix = [&](int p, int q) { return static_cast<float>((a.fl0 & 1) * p) * (1.f - alpha) + static_cast<float>((b.fl0 & 1) * q) * alpha; };
    return {mix(a.x, b.x), mix(a.y, b.y)};
}
// What a chara moves against the ground: its own shake less the ground's. DrawChara adds the first and takes off the scroll without the
// shake (+0x00), the chips take off the scroll with it (+0x28): nothing when both shake.
// PARITY: ENHANCEMENT render interpolation
std::array<float, 2> FieldScene::CharaShake(int rec, float alpha) const {
    if (rec < 0 || rec >= fieldchr::kCharaMax || ShakeCanary()) return {0.f, 0.f};
    if (probe_.on && probe_.cut) alpha = 1.f;  // (the flat view's ground stands at this tick's place)
    const fieldchr::Chara &c = chr_.c[static_cast<size_t>(rec)];
    const ShakeStep &a = shake_steps_[0], &b = shake_steps_[1];
    const float p = static_cast<float>(OwnShake(a, c)) * (1.f - alpha), q = static_cast<float>(OwnShake(b, c)) * alpha;
    const std::array<float, 2> g = GroundShake(alpha);
    return {static_cast<float>(a.x) * p + static_cast<float>(b.x) * q - g[0], static_cast<float>(a.y) * p + static_cast<float>(b.y) * q - g[1]};
}

// FFD_SHAKE_LOG=<file> (tools/parity/check_shake.py). T: a tick's raw records, as the original's DrawChara and chips read them. F: a frame,
// the ground as drawn (the flat view's snapped scroll; the tilted view's look point and where four points of the plane lie). C: a chara as drawn.
// PARITY: ENHANCEMENT test tool
void FieldScene::LogShakeFrame(const CharaProject *plane, float look_x, float look_y, float alpha) {
    std::FILE *const f = ShakeLog();
    if (!f || !game_ || !chr_.fconst) return;
    const Chara &look = LookChara();
    const fieldchr::Chara &lc = chr_.c[static_cast<size_t>(look.rec >= 0 ? look.rec : chr_.player)];
    if (shake_log_tick_ != game_->ticks()) {
        shake_log_tick_ = game_->ticks();
        const int32_t n = static_cast<int32_t>(scr_draw_.rec.size()), l = std::clamp(lc.at(0x08), 0, std::max(0, n - 1));
        const game::fieldscr::Rec r = l < n ? scr_draw_.rec[static_cast<size_t>(l)] : game::fieldscr::Rec{};
        const auto &w = fx_shake_.w;
        std::fprintf(f, "T %llu %d %d %d %d %d %d %d %u %u %d %d", static_cast<unsigned long long>(shake_log_tick_), map_id_, maps_loaded_, plane ? 1 : 0, w[0], w[2], w[6], w[7],
                     static_cast<unsigned>(w[13]), static_cast<unsigned>(w[14]), r.pos_x, r.pos_y);
        const bool add = l < n && game::fieldscr::IsAddScroll(scr_draw_, l);
        std::fprintf(f, " %d,%d,%d,%d %d %d", add ? r.acc_x >> 12 : 0, add ? r.acc_y >> 12 : 0, add ? chr_.map.width * 32 : 0, add ? chr_.map.height * 32 : 0, lc.at(0x54), lc.at(0x58));
        for (const Chara &c : charas_) {
            if (c.rec < 0 || !c.drawn) continue;
            const fieldchr::Chara &q = chr_.c[static_cast<size_t>(c.rec)];
            const int32_t cl = std::clamp(q.at(0x08), 0, std::max(0, n - 1));
            const game::fieldscr::Rec s = cl < n ? scr_draw_.rec[static_cast<size_t>(cl)] : game::fieldscr::Rec{};
            std::fprintf(f, " %d:%d:%d:%d:%d:%d:%d:%d:%d:%d", c.rec, q.at(0x50), q.at(0x54), q.at(0x58), q.at(0x34), q.at(0x38), q.at(0x14), s.pos_x, s.pos_y, cl);
        }
        std::fprintf(f, "\n");
    }
    std::fprintf(f, "F %.5f %.5f %.4f %.4f", static_cast<double>(alpha), static_cast<double>(game_->view().scale), static_cast<double>(look_x), static_cast<double>(look_y));
    if (plane)
        for (int i = 0; i < 4; ++i) {
            const float x = i & 1 ? 100.f : -100.f, y = i & 2 ? 60.f : -60.f;
            CharaSpot s;
            (*plane)(look_x + x, look_y + y, 0.f, &s);
            std::fprintf(f, " %.4f %.4f", static_cast<double>(s.px), static_cast<double>(s.py));
        }
    std::fprintf(f, "\n");
}
// PARITY: ENHANCEMENT test tool
void FieldScene::LogShakeChara(const Chara &c, const CharaSpot &spot) {
    if (std::FILE *const f = ShakeLog())
        std::fprintf(f, "C %d %d %.4f %.4f\n", c.rec, c.player ? -1 : c.id, static_cast<double>(spot.sx + spr_.dx + spr_.ax), static_cast<double>(spot.sy + spr_.dy + spr_.ay));
}

// PARITY: GLUE-ADAPTER the chara record `rec` through the VERIFIED FieldClass::DrawChara (game/field_drawchara.cpp) and the
// VERIFIED MtxAnmCtrl::Draw (game/mtx_anm.cpp). Live inputs (GLUE-ADAPTER): the layer scroll is a reference camera
// (the original's 640 x 384 screen: its columns round the look chara, its rows round the record itself, T177: the mode-1 scissor line is screen space), the cull
// extents are open (the port's widescreen view culls), the shake is the spot's (P12), MtxGraphics3D's
// words 384 / 1 / 1, UnProjectRatio1 answers 0 (no 3D depth fade: the port's fog stands in;
// PARITY-TODO(MtxGraphics3D::UnProjectRatio1: the world map's depth fade)). The renderer (ENHANCEMENT) places each
// image relative to the record's anchor at the port's interpolated `spot`.
bool FieldScene::DrawCharaVerified(int rec, const CharaSpot &spot, float scale, bool check) {
    namespace fd = fielddraw;
    namespace fc = fieldchr;
    if (rec < 0 || rec >= fc::kCharaMax || !chr_.fconst) return false;
    const fc::Chara &c = chr_.c[static_cast<size_t>(rec)];
    const Chara &look = LookChara();
    const fc::Chara &lr = chr_.c[static_cast<size_t>(look.rec >= 0 ? look.rec : chr_.player)];
    // T177 (user 2026-12-24): the mode-1 scissor's rows end with the original's 384-row screen. Round the look chara they cut a chara in grass or
    // water that only the port's taller view (or a camera at rest elsewhere) shows: its whole part was missing from the head down. So every
    // chara has the screen round itself, its feet at row 296: the drawing is relative to the record's anchor, nothing else depends on it.
    // FFD_T177_CANARY=1: round the look chara (block t177 must fail).
    static const bool t177_canary = std::getenv("FFD_T177_CANARY") != nullptr;
    const int32_t cam_x = lr.at(0x54) - 320, cam_y = t177_canary ? lr.at(0x58) - 192 : c.at(0x58) - 280;
    const bool is3d = view3d_.is_3d();
    struct Host final : fd::Host {
        FieldScene &f;
        int32_t cx, cy;
        Host(FieldScene &s, int32_t x, int32_t y) : f(s), cx(x), cy(y) {}
        mtx::Host &Mem() override { return f.anm_mem_; }
        int32_t LayerScroll(int32_t, int32_t axis) override { return axis ? cy : cx; }
        const fc::Layer &LayerAt(int32_t layer) override { return f.chr_.map.layers[layer]; }
        uint32_t ChipFlags(uint32_t hi, uint32_t lo) override {
            const fs::ChipAttribute *at = f.Attr(static_cast<uint16_t>(hi << 8 | lo));
            return at ? at->flags : 0;
        }
        uint32_t AttrEffect(uint8_t a) override { return static_cast<uint32_t>(fc::AttributeEffectToFlags(a)); }
        uint8_t *Anm(int32_t slot) override { return f.chr_.anim[static_cast<size_t>(slot) & 63].b.data(); }
        uint8_t *Anm2(int32_t slot) override { return f.anm_mem_.anm2[static_cast<size_t>(slot) & 63].data(); }
        uint64_t AnmAddr(int32_t slot) override { return AnmMem::kAnm + 0xf0 * (static_cast<uint64_t>(slot) & 63); }
        uint64_t Anm2Addr(int32_t slot) override { return AnmMem::kAnm2 + 0xf0 * (static_cast<uint64_t>(slot) & 63); }
        int32_t Sin(int32_t) override { return 0; }  // Get3DAnimeAlphaOfPosition's result is unused
    } h(*this, cam_x, cam_y);
    fd::View v;
    v.screen_w = v.screen_h = 1e9f;
    v.mode3d = is3d ? 1 : 0;
    v.map_w = chr_.map.width;
    v.map_h = chr_.map.height;
    v.layer_count = chr_.map.layer_count;
    v.f8ac = 0.f;
    v.f8bc = v.f9d4 = 2.f;
    v.fconst58 = chr_.fconst[0x58];
    // The shake (DrawChara's own: FL+0 bit 1 or the line's charas) is in `spot` already, interpolated like the ground's (CharaShake, P12):
    // here it would be added a second time, in steps of a tick. FFD_SHAKE_CANARY = that.
    if (ShakeCanary()) {
        v.fl_flags = static_cast<uint8_t>(fx_shake_.w[2]);
        v.shake_x = fx_shake_.w[6], v.shake_y = fx_shake_.w[7];
        for (size_t i = 0; i < 2; ++i) v.shake_bits[i] = static_cast<uint32_t>(fx_shake_.w[13 + i]);
    }
    // The anchor: the record's feet in the original's screen (the point the port's spot stands for).
    const float ax = static_cast<float>(c.at(0x54) + c.at(0x34) - cam_x);
    const float ay = static_cast<float>(c.at(0x58) + 0x10 + c.at(0x38) - (is3d ? 0 : c.at(0x14)) - cam_y);
    const float span = static_cast<float>(chr_.map.width * 32);
    struct Live final : fd::Gfx {
        CharaGfx::M m;
        std::vector<CharaGfx::M> st;
        bool clip = false;
        float clip_top = 0.f, clip_bot = 0.f;  // the scissor's rows in the original's screen (top origin)
        std::function<void(uint64_t, const CharaGfx::M &)> anm;
        void PushMatrix() override { st.push_back(m); }
        void PopMatrix() override {
            if (!st.empty()) {
                m = st.back();
                st.pop_back();
            }
        }
        void Translate(float x, float y, float) override {
            m.c += m.a * x + m.b * y;
            m.f += m.d * x + m.e * y;
        }
        void Scale(float x, float y, float, float) override {
            m.a *= x, m.d *= x;
            m.b *= y, m.e *= y;
        }
        void SetTransposeMatrix(float x, float y, float z, uint64_t) override { Translate(x, y, z); }
        void BindTexture(uint64_t) override {}
        void SetInterpolateFilter(uint64_t, int32_t, int32_t) override {}  // GL_NEAREST always (port)
        void UnProject(const float in[3], float out[3]) override {
            out[0] = m.a * in[0] + m.b * in[1] + m.c;
            out[1] = 384.f - (m.d * in[0] + m.e * in[1] + m.f);  // GL window rows (bottom origin)
            out[2] = 0.f;
        }
        void UnProjectRatio1(const float[3], float out[4]) override { out[0] = out[1] = out[2] = out[3] = 0.f; }
        void SetScissor(int32_t, int32_t y, int32_t, int32_t hh) override {
            clip = true;
            // T64 (Milestone 174): MtxGraphics3D::SetScissor @ 0x370fa8 takes TOP-origin rows and turns them into glScissor's bottom-origin
            // ones itself (glScissor y = H - (y + h)); the adapter turned them over a second time before (the top half see-through).
            // FFD_T64_CANARY=swap: that old conversion (block t64 must fail).
            static const bool swap = [] { const char *e = std::getenv("FFD_T64_CANARY"); return e && !std::strcmp(e, "swap"); }();
            clip_top = swap ? 384.f - static_cast<float>(y + hh) : static_cast<float>(y);
            clip_bot = swap ? 384.f - static_cast<float>(y) : static_cast<float>(y + hh);
        }
        void ResetScissor() override { clip = false; }
        void AnmDraw(uint64_t a) override { anm(a, m); }
        float Word(int32_t off) override { return off == 0x4cc ? 384.f : 1.f; }
    } g;
    spr_.any = false;
    spr_.ax = spr_.ay = 0.f;
    bool drew = false;
    int first_u = -1, first_v = -1;
    bool first_mirror = false;
    std::array<int, 4> first_way{};  // where the first picture's own right and down point on the screen (x, y each: -1, 0, 1)
    uint32_t first_color = 0;
    const bool canary = std::getenv("FFD_DRAW_CANARY") != nullptr;
    static const bool scale_canary = [] {
        const char *c = std::getenv("FFD_SPRITE_CANARY");
        return c && std::strcmp(c, "scale") == 0;
    }();
    static const bool t126_canary = [] { const char *e = std::getenv("FFD_T126_CANARY"); return e && !std::strcmp(e, "lead"); }();
    const int t126_lead = t126_canary && events_vm_.PartySlot(1) >= 0 ? MemberLook(events_vm_.PartySlot(1)).image : -1;
    const int own_look = t126_canary ? MemberLook(events_vm_.PartySlot(ControlMemberPos())).image : -1;
    // Original screen -> the port: relative to the anchor, the nearest loop copy (a looping layer wraps x).
    const auto to_port_x = [&](float x) {
        if (span > 0.f) x += std::round((ax - x) / span) * span;
        return spot.sx + (x - ax) * scale;
    };
    const auto to_port_y = [&](float y) { return spot.sy + (y - ay) * scale; };
    g.anm = [&](uint64_t addr, const CharaGfx::M &base) {
        const uint8_t *a = anm_mem_.At(addr, mtx::kAnmSize);
        if (!a) return;
        CharaGfx sub;
        if (addr < AnmMem::kAnm2) spr_.ax = to_port_x(base.c) - spot.sx, spr_.ay = to_port_y(base.f) - spot.sy;  // (not the shadow's)
        sub.m = base;
        sub.drop_flip = canary;
        const bool clip = g.clip;
        const float ct = g.clip_top, cb = g.clip_bot;
        bool framed = false;  // i-mode's own frame stands for all parts of Android's
        sub.draw = [&](uint64_t tex, const CharaGfx::M &at, float x, float y, int u, int vv, int w, int hh, int flip, uint32_t color) {
            const bool mir = (at.a * at.e - at.b * at.d < 0.f) != ((flip & 1) != 0);
            if (!drew) first_u = u, first_v = vv, first_mirror = mir != ((S32(a + 0x60) & 2) != 0), first_color = color;
            if (!drew) {
                const auto sign = [](float f) { return f > 0.01f ? 1 : f < -0.01f ? -1 : 0; };
                const float ku = flip & 1 ? -1.f : 1.f, kv = flip & 2 ? -1.f : 1.f;
                first_way = {sign(at.a * ku), sign(at.d * ku), sign(at.b * kv), sign(at.e * kv)};
            }
            drew = true;
            if (tex < AnmMem::kTex || tex >= AnmMem::kTex + AnmMem::kTexRec * AnmMem::kTexSlots) return;
            auto [image, pal] = anm_mem_.tex_image[static_cast<size_t>((tex - AnmMem::kTex) / AnmMem::kTexRec)];
            // T126 (Milestone 192): no lead look any more (the walker = the original's control member). FFD_T126_CANARY=lead draws
            // an old-style lead (slot 1's member) over the player's own look: block t126 must fail.
            if (t126_lead >= 0 && rec == chr_.player && image == own_look) image = t126_lead;
            const LoadedTexture *t = image >= 0 ? CharaTexture(image, pal) : nullptr;
            if (!t || !t->tex.id) {
                if (std::FILE *const f = check && image >= 0 ? SpriteLog() : nullptr) std::fprintf(f, "M %llu %d %d %d\n", g_sprite_frame, rec, image, pal);
                return;
            }
            float zoom[2] = {std::hypot(at.a, at.d), std::hypot(at.b, at.e)};  // (the verified matrix's own; FFD_SPRITE_LOG)
            const render::Color tint{static_cast<float>(color >> 24 & 0xff) / 255.f,
                                     static_cast<float>(color >> 16 & 0xff) / 255.f,
                                     static_cast<float>(color >> 8 & 0xff) / 255.f,
                                     static_cast<float>(color & 0xff) / 255.f};
            // The original's screen -> the port's, and the scissor's rows there.
            const auto port = [&](const CharaGfx::M &m, float cx, float cy) {  // (cx, cy: the point whose nearest loop copy counts)
                const float gx = m.a * cx + m.b * cy + m.c, shift = to_port_x(gx) - gx * scale;
                return CharaGfx::M{m.a * scale, m.b * scale, m.c * scale + shift, m.d * scale, m.e * scale, to_port_y(m.f)};
            };
            const float cty = clip ? to_port_y(ct) : -1e9f, cby = clip ? to_port_y(cb) : 1e9f;
            // One quad moved by (dx, dy), cut to the scissor's rows (whole rows of the picture, as it always was).
            // The spot lies on a window pixel and everything else keeps its distance from it: no picture is snapped alone (P3: whole virtual
            // pixels here made every standing sprite step against the ground; FFD_SNAP_CANARY does it again).
            const auto put = [&](const render::Texture &tx, iart::Quad q, int cols, int rows, float dx, float dy) {
                if (!render::SnapCanary()) dx = dy = 0.f;
                // (T118, Milestone 203: FFD_T118_CANARY=off -- every other chara drawn one cell (32 px) right; the sweep's place rule must fail)
                static const bool t118_off = [] { const char *e = std::getenv("FFD_T118_CANARY"); return e && !std::strcmp(e, "off"); }();
                if (t118_off && rec != chr_.player) dx += 32.f;
                for (int i = 0; i < 8; i += 2) q.xy[i] += dx, q.xy[i + 1] += dy;
                const float wk = game_->view().scale;
                const float box[4] = {wk * std::min(q.xy[0], q.xy[6]), wk * std::min(q.xy[1], q.xy[7]), wk * std::max(q.xy[0], q.xy[6]), wk * std::max(q.xy[1], q.xy[7])};
                if (!spr_.any) {
                    spr_.any = true, spr_.dx = dx, spr_.dy = dy, spr_.android = false;
                    std::copy(box, box + 4, spr_.box);
                }
                for (int i = 0; i < 2; ++i) spr_.box[i] = std::min(spr_.box[i], box[i]), spr_.box[i + 2] = std::max(spr_.box[i + 2], box[i + 2]);
                const float ay = q.xy[3] - q.xy[1], by = q.xy[5] - q.xy[1];
                if (clip && (ay == 0.f) != (by == 0.f)) {
                    const float n = static_cast<float>(by != 0.f ? rows : cols), d = by != 0.f ? by : ay;
                    float f0 = (cty - q.xy[1]) / d, f1 = (cby - q.xy[1]) / d;
                    if (f0 > f1) std::swap(f0, f1);
                    f0 = std::max(0.f, std::floor(f0 * n + 0.001f) / n), f1 = std::min(1.f, std::ceil(f1 * n - 0.001f) / n);
                    if (f1 <= f0) return;
                    const int lo[2] = {0, by != 0.f ? 2 : 4}, step = by != 0.f ? 4 : 2;  // (the corners on either side of the cut)
                    for (const int c : lo)
                        for (float *const v : {q.xy, q.uv})
                            for (int i = 0; i < 2; ++i) {
                                const float p0 = v[c + i], p1 = v[c + step + i];
                                v[c + i] = p0 + (p1 - p0) * f0, v[c + step + i] = p0 + (p1 - p0) * f1;
                            }
                }
                if (std::FILE *const f = check ? SpriteLog() : nullptr) {
                    const bool own = &tx == &t->tex;
                    const float tw = static_cast<float>(tx.tex_w), th = static_cast<float>(tx.tex_h);
                    const auto side = [&](int k, float *drawn, float *texels) {
                        *drawn = std::hypot(q.xy[2 * k] - q.xy[0], q.xy[2 * k + 1] - q.xy[1]);
                        *texels = std::hypot((q.uv[2 * k] - q.uv[0]) * tw, (q.uv[2 * k + 1] - q.uv[1]) * th);
                    };
                    float d1, t1, d2, t2;
                    side(1, &d1, &t1), side(2, &d2, &t2);
                    float u0 = 1e9f, v0 = 1e9f, u1 = -1e9f, v1 = -1e9f;
                    for (int i = 0; i < 4; ++i)
                        u0 = std::min(u0, q.uv[2 * i] * tw), u1 = std::max(u1, q.uv[2 * i] * tw), v0 = std::min(v0, q.uv[2 * i + 1] * th), v1 = std::max(v1, q.uv[2 * i + 1] * th);
                    std::fprintf(f, "S %llu %d fldchr%d_%d %c %.4f %.4f %.4f %.4f %.4f %.2f %.2f %.2f %.2f %d %d %d %.2f %.2f\n", g_sprite_frame, rec, image, pal,
                                 own && t->kind == OverrideKind::Imode ? 'I' : 'A', static_cast<double>(t1 > 0.f ? d1 / t1 : 0.f), static_cast<double>(t2 > 0.f ? d2 / t2 : 0.f),
                                 static_cast<double>(zoom[0]), static_cast<double>(zoom[1]), static_cast<double>(scale), static_cast<double>(u0), static_cast<double>(v0),
                                 static_cast<double>(u1), static_cast<double>(v1), tx.width, tx.height, clip ? 1 : 0, static_cast<double>(q.xy[0]), static_cast<double>(q.xy[1]));
                    // (T118, Milestone 203: the quad's box in the view's pixels -- tools/t118/draw_check.py's anchor)
                    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
                    for (int i = 0; i < 8; i += 2)
                        x0 = std::min(x0, q.xy[i]), x1 = std::max(x1, q.xy[i]), y0 = std::min(y0, q.xy[i + 1]), y1 = std::max(y1, q.xy[i + 1]);
                    // (+ the verified anime's own cell box -- MtxAnmCtrl::Draw's place and size before the matrix -- and the mirror)
                    std::fprintf(f, "Q %llu %d %.2f %.2f %.2f %.2f %.2f %.2f %d %d %d %.2f %.2f\n", g_sprite_frame, rec, static_cast<double>(x0),
                                 static_cast<double>(y0), static_cast<double>(x1), static_cast<double>(y1), static_cast<double>(x), static_cast<double>(y),
                                 w, hh, mir ? 1 : 0, static_cast<double>(at.c), static_cast<double>(at.f));
                }
                const render::Color c{tint.r, tint.g, tint.b, tint.a * q.alpha};
                if (std::FILE *const f = clip && check ? T64Log() : nullptr)  // (T64: the cut quads, their alpha and the pass's rows)
                    std::fprintf(f, "C %llu %d %.3f %.2f %.2f %.2f %.2f %.3f\n", g_sprite_frame, rec, static_cast<double>(c.a),
                                 static_cast<double>(std::min(q.xy[1], q.xy[7])), static_cast<double>(std::max(q.xy[1], q.xy[7])),
                                 static_cast<double>(cty), static_cast<double>(cby), static_cast<double>(scale));
                static const bool floor_check = std::getenv("FFD_FLOOR_CHECK") != nullptr;
                if (floor_check && check && !is3d) CheckFloor(*game_, tx, q.xy, q.uv, c, &spr_.sprites, &spr_.pixels, &spr_.floor_bad, &spr_.texel_bad);
                else render::DrawTexturedQuadXY(tx, q.xy, q.uv, c);
            };
            // `src` of `tex` at (px, py) in Android pixels, one texel `k` of them; its top-left corner on a whole pixel of the view.
            const auto region = [&](const render::Texture &tx, render::Rect src, float px, float py, float k) {
                const int x1 = std::min(src.x + src.w, tx.width), y1 = std::min(src.y + src.h, tx.height);
                if (src.x < 0 || src.y < 0 || x1 <= src.x || y1 <= src.y) return;
                const float s[4] = {static_cast<float>(src.x), static_cast<float>(src.y), static_cast<float>(x1 - src.x), static_cast<float>(y1 - src.y)};
                const CharaGfx::M p = port(at, x + static_cast<float>(w) * 0.5f, y + static_cast<float>(hh) * 0.5f);
                const iart::Quad q = iart::MakeQuad(tx, s, px, py, s[2] * k, s[3] * k, flip, p, 1.f);
                const bool turned = p.a * p.b != 0.f;
                const float qx = std::min(q.xy[0], q.xy[6]), qy = std::min(q.xy[1], q.xy[7]);
                put(tx, q, x1 - src.x, y1 - src.y, turned ? 0.f : std::floor(qx) - qx, turned ? 0.f : std::floor(qy) - qy);
            };
            if (t->layout == ArtLayout::Field) {
                if (framed) return;
                const mtx::AnmShown shown = mtx::AnmShownState(anm_mem_, a);
                int block = -1, count = 0;
                for (int32_t i = 0, n = S32(anm_file_.data()); i < n && block < 0; ++i)
                    if (AnmMem::kFile + static_cast<uint64_t>(S32(anm_file_.data() + 4 + 4 * i)) == U64(a + 0xa0)) block = i;
                if (const iart::FieldPart *const parts = iart::FieldFrame(image, block, shown.anime, shown.time, &count)) {
                    framed = true;
                    CharaGfx::M m = base;  // (as MtxAnmData::Draw: the animator's place and flip)
                    m.c += m.a * shown.x + m.b * shown.y, m.f += m.d * shown.x + m.e * shown.y;
                    if (shown.flip & 1) m.a = -m.a, m.d = -m.d;
                    if (shown.flip & 2) m.b = -m.b, m.e = -m.e;
                    const CharaGfx::M p = port(m, 0.f, 0.f);
                    zoom[0] = std::hypot(m.a, m.d), zoom[1] = std::hypot(m.b, m.e);
                    for (int i = 0; i < count; ++i)
                        put(t->tex, iart::FieldQuad(*t, parts[i], p), parts[i].flip & 4 ? parts[i].sh : parts[i].sw, parts[i].flip & 4 ? parts[i].sw : parts[i].sh,
                            std::floor(p.c) - p.c, std::floor(p.f) - p.f);
                    return;
                }
                if (draw_check_.missing++ < 8) std::printf("field: art-check MISSING fldchr%d_%d block %d anime %d\n", image, pal, block, shown.anime);
            }
            const int tw = t->tex.width, th = t->tex.height;
            const bool grid = u % kGridPx <= 1 && vv % kGridPx <= 1 && w <= kGridPx && hh <= kGridPx &&
                              u / kGridPx < 5 && vv / kGridPx < 6;
            // (T118, Milestone 203: FFD_T118_CANARY=stand -- every other chara's walk rows drawn in the stand column; the sweep's pose rule
            // must fail)
            static const bool t118_stand = [] { const char *e = std::getenv("FFD_T118_CANARY"); return e && !std::strcmp(e, "stand"); }();
            const int col = t118_stand && rec != chr_.player && vv / kGridPx < 3 ? 0 : u / kGridPx, row = vv / kGridPx;
            // (i-mode cells: one pixel = 2 x 2; the middle of the box, its bottom row on the box's)
            const auto cell_at = [&](const int c[4]) {
                const float k = scale_canary && rec == chr_.player ? 3.f : 2.f;  // (FFD_SPRITE_CANARY=scale)
                region(t->tex, {c[0], c[1], c[2], c[3]}, x + static_cast<float>(w) * 0.5f - static_cast<float>(c[2]) * k * 0.5f,
                       flip & 2 ? y : y + static_cast<float>(hh) - static_cast<float>(kImodeH) * k, k);
            };
            if (t->kind == OverrideKind::Imode && grid && tw == 5 * kImodeW && (th == 6 * kImodeH || th == 3 * kImodeH)) {
                int cell[4] = {col * kImodeW, row * kImodeH, kImodeW, kImodeH};
                float from[2];
                if (th == 3 * kImodeH && row >= 3) cell[0] = cell[1] = 0;  // three-row sheets: poses show the front stand
                else if (th == 6 * kImodeH)  // (the last row has i-mode's own columns)
                    iart::BodyCell(t->layout, static_cast<float>(u), static_cast<float>(vv), static_cast<float>(w), static_cast<float>(hh), cell, from);
                // (T80, Milestone 177: FFD_T80_CANARY=hero -- the walk rows' stand and first step swapped on these sheets; t65_poses.py --log fails)
                static const bool hero_canary = [] { const char *e = std::getenv("FFD_T80_CANARY"); return e && !std::strcmp(e, "hero"); }();
                if (hero_canary && row < 3 && cell[0] < 2 * kImodeW && cell[1] < 3 * kImodeH) cell[0] = kImodeW - cell[0];
                if (std::FILE *const f = check ? SpriteLog() : nullptr)  // (T80: the Android cell and the i-mode cell drawn for it, every sheet kind)
                    std::fprintf(f, "T %llu %d fldchr%d_%d %d %d %d %d %d\n", g_sprite_frame, rec, image, pal, col, row, cell[0] / kImodeW, cell[1] / kImodeH, tw);
                cell_at(cell);
                return;
            }
            if (t->kind == OverrideKind::Imode && grid && th == 3 * kImodeH && (tw == 48 || tw == 64)) {
                int c2 = 0, r2 = 0;
                TownspeopleCell(col, row, tw, &c2, &r2);
                const int cell[4] = {c2 * kImodeW, r2 * kImodeH, kImodeW, kImodeH};
                if (std::FILE *const f = check ? SpriteLog() : nullptr)  // (T65: the Android cell and the i-mode cell drawn for it)
                    std::fprintf(f, "T %llu %d fldchr%d_%d %d %d %d %d %d\n", g_sprite_frame, rec, image, pal, col, row, c2, r2, tw);
                cell_at(cell);
                return;
            }
            spr_.android = spr_.android || t->kind != OverrideKind::Imode;
            if (t->kind != OverrideKind::Imode) {  // Android (or a user PNG of the same layout): the region itself
                region(t->tex, {u, vv, w, hh}, x, y, 1.f);
                return;
            }
            // i-mode objects at half size (draw_scale 2) with the Android layout: the region / 2.
            const LoadedTexture *an = AndroidCharaTexture(image, pal);
            const int ds = std::max(1, t->draw_scale);
            if (an && t->layout != ArtLayout::Field && std::abs(tw * ds - an->tex.width) < ds && std::abs(th * ds - an->tex.height) < ds) {
// (a region of an odd size or place, fldchr150's 31 x 64: the whole i-mode pixels it touches, each 2 x 2 and on the map's grid)
                const int su = u / ds, sv = vv / ds, eu = std::min(tw, (u + w + ds - 1) / ds), ev = std::min(th, (vv + hh + ds - 1) / ds);
                const int before_x = flip & 1 ? eu * ds - u - w : u - su * ds, before_y = flip & 2 ? ev * ds - vv - hh : vv - sv * ds;
                region(t->tex, {su, sv, eu - su, ev - sv}, x - static_cast<float>(before_x / ds * ds), y - static_cast<float>(before_y / ds * ds), static_cast<float>(ds));
                return;
            }
            if (an) {  // no i-mode layout match: the Android art
                ++draw_check_.android;
                spr_.android = true;
                region(an->tex, {u, vv, w, hh}, x, y, 1.f);
            }
        };
        mtx::AnmDraw(anm_mem_, sub, a);
    };
    fd::DrawChara(h, g, v, c, 0);
    if (check) {
        // The draw-state check: the frame MtxAnmData::Draw's walk picks for the animator (anime id, frame) and its
        // first part's cell / flip against what the renderer was handed.
        const uint8_t *an = chr_.anim[static_cast<size_t>(c.at(0x50)) & 63].b.data();
        const mtx::AnmShown shown = mtx::AnmShownState(anm_mem_, an);
        if (drew && shown.visible && shown.frame >= 0) {
            const uint8_t *fr = anm_mem_.At(U64(an + 0xa0 + 0x38) + 8 * static_cast<uint64_t>(shown.frame), 8);
            const uint8_t *pt = fr && S16(fr + 2) >= 1 ? anm_mem_.At(U64(an + 0xa0 + 0x40) + 20 * static_cast<uint64_t>(S32(fr + 4)), 20) : nullptr;
            const int cell = pt ? S16(pt) : -1;
            const uint8_t *cl = cell >= 0 && cell < S32(an + 0xa0 + 0xc) ? anm_mem_.At(U64(an + 0xa0 + 0x20) + 10 * static_cast<uint64_t>(cell), 10) : nullptr;
            if (cl) {
                const bool want_mirror = ((S32(an + 0x60) & 1) != 0) != ((S16(pt + 0xa) & 1) != 0);
                // DrawImageEx's corners by the part's flip (its table at 0x3180a7), then the animator's own flip.
                static constexpr int kWay[8][4] = {{1, 0, 0, 1}, {-1, 0, 0, 1}, {1, 0, 0, -1}, {-1, 0, 0, -1}, {0, -1, 1, 0}, {0, 1, 1, 0}, {0, -1, -1, 0}, {0, 1, -1, 0}};
                std::array<int, 4> way{};
                for (size_t i = 0; i < 4; ++i) way[i] = kWay[S16(pt + 0xa) & 7][i] * (S32(an + 0x60) & (i % 2 ? 2 : 1) ? -1 : 1);
                float turned;
                std::memcpy(&turned, pt + 0x10, 4);
                if (turned == 0.f && first_way != way && draw_check_.bad++ < 8)
                    std::printf("field: draw-check MISMATCH chara %d anime %d frame %d: the picture lies (%d,%d / %d,%d), by the data (%d,%d / %d,%d)\n", rec, shown.anime, shown.frame,
                                first_way[0], first_way[1], first_way[2], first_way[3], way[0], way[1], way[2], way[3]);
                ++draw_check_.frames;
                if (want_mirror) ++draw_check_.mirrored;
                if ((first_color & 0xff) < 0xff) ++draw_check_.half;
                if (first_u != S16(cl + 2) || first_v != S16(cl + 4) || first_mirror != want_mirror) {
                    if (draw_check_.bad++ < 8)
                        std::printf("field: draw-check MISMATCH chara %d anime %d frame %d: drew (%d,%d)%s, state (%d,%d)%s\n",
                                    rec, shown.anime, shown.frame, first_u, first_v, first_mirror ? " mirrored" : "",
                                    S16(cl + 2), S16(cl + 4), want_mirror ? " mirrored" : "");
                }
            }
        } else if (!drew && shown.visible && shown.frame >= 0) {
            ++draw_check_.hidden;  // DrawChara drew nothing (the chip flag 0x40 / no image)
        }
    }
    return drew;
}

// PARITY: ENHANCEMENT the name input's member portrait (UI): field_anm.dat block 1's anime 2 (the front stand),
// frame 0, drawn by the VERIFIED MtxAnmData::Draw through the same renderer.
void FieldScene::DrawCharaPortrait(int image, float x, float y) {
    if (anm_file_.size() < 12) return;
    int32_t off = 0;
    std::memcpy(&off, anm_file_.data() + 8, 4);  // the block table's word 2: block 1
    mtx::AnmDataSetData(anm_mem_, anm_mem_.ui.data(), AnmMem::kFile, off);
    // The image list: one texture record past the chara slots (0xff), the member's sheet.
    const uint64_t tex = AnmMem::kTex + AnmMem::kTexRec * 0xff;
    std::memcpy(anm_mem_.ui.data() + 0x48, &tex, 8);
    const int32_t loaded = 1;
    std::memcpy(anm_mem_.tex.data() + AnmMem::kTexRec * 0xff + 4, &loaded, 4);
    anm_mem_.tex_image[0xff] = {image, 0};
    const LoadedTexture *t = CharaTexture(image, 0);
    if (!t || !t->tex.id) return;
    CharaGfx g;
    g.draw = [&](uint64_t, const CharaGfx::M &at, float lx, float ly, int u, int v, int w, int h, int flip, uint32_t) {
        const int col = u / kGridPx, row = v / kGridPx;
        const float x0 = at.c + at.a * lx, x1 = x0 + at.a * static_cast<float>(w), y1 = at.f + ly + static_cast<float>(h);
        const bool mir = (flip & 1) != 0;
        if (t->kind == OverrideKind::Imode && t->tex.width == 5 * kImodeW) {
            render::DrawSpriteRegion(t->tex, {col * kImodeW, row * kImodeH, kImodeW, kImodeH},
                                     std::floor((x0 + x1) * 0.5f - kImodeW), std::floor(y1 - 2 * kImodeH), 2.f, mir);
        } else if (t->kind == OverrideKind::Imode && t->tex.height == 3 * kImodeH) {
            int c2 = 0, r2 = 0;
            TownspeopleCell(col, row, t->tex.width, &c2, &r2);
            render::DrawSpriteRegion(t->tex, {c2 * kImodeW, r2 * kImodeH, kImodeW, kImodeH},
                                     std::floor((x0 + x1) * 0.5f - kImodeW), std::floor(y1 - 2 * kImodeH), 2.f, mir);
        } else {
            render::DrawSpriteRegion(t->tex, {u, v, w, h}, std::floor(x0), std::floor(y1 - static_cast<float>(h)), 1.f, mir);
        }
    };
    g.m.c = x;
    g.m.f = y;
    mtx::AnmDataDraw(anm_mem_, g, anm_mem_.ui.data(), AnmMem::kUi + 0x48, 2, 0, 0.f, 0.f, 0.f, 0, 0xffffffffu);
}

// PARITY: ENHANCEMENT test output: the draw-state check
void FieldScene::LogDrawCheck() const {
    if (spr_.tilted)
        std::printf("field: tilted view: %llu sprites, at most %.2f window pixels from their place, %llu over 1\n", static_cast<unsigned long long>(spr_.tilted),
                    static_cast<double>(spr_.tilted_max), static_cast<unsigned long long>(spr_.tilted_bad));
    if (spr_.sprites)
        std::printf("field: floor check %llu sprites, %llu pixels: %llu of the floor changed, %llu of the sprite wrong\n", static_cast<unsigned long long>(spr_.sprites),
                    static_cast<unsigned long long>(spr_.pixels), static_cast<unsigned long long>(spr_.floor_bad), static_cast<unsigned long long>(spr_.texel_bad));
    if (!draw_check_.frames && !draw_check_.hidden) return;
    std::printf("field: draw-check %llu chara frames (%llu mirrored), %llu hidden, %llu half-alpha, %llu android-art, "
                "%llu mismatches, %llu i-mode frames missing\n",
                static_cast<unsigned long long>(draw_check_.frames), static_cast<unsigned long long>(draw_check_.mirrored),
                static_cast<unsigned long long>(draw_check_.hidden), static_cast<unsigned long long>(draw_check_.half),
                static_cast<unsigned long long>(draw_check_.android), static_cast<unsigned long long>(draw_check_.bad),
                static_cast<unsigned long long>(draw_check_.missing));
    draw_check_ = {};
}

}  // namespace ffd::game
