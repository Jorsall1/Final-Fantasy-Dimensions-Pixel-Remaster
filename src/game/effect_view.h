// effect_view.h -- how the port shows the VERIFIED effect player (game/mtx_efc.h), shared by the battle (Milestone 97)
// and the field (Milestone 104): the renderer of MtxEfcData::Draw's calls, the draw-state check's independent
// expectation, and the interpolation of the effects between two ticks (B6).
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <tuple>
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "game/asset_override.h"
#include "game/imode_battle.h"
#include "game/imode_sys.h"
#include "game/interp_probe.h"
#include "game/mtx_efc.h"
#include "game/mtx_particle.h"
#include "render/gles1_renderer.h"

namespace ffd::game {

// Milestone 97: MtxGraphics3D's calls from the VERIFIED mtx::EfcDraw / AnmDraw (the effects), drawn: a 2D affine
// matrix stack with rotation; DrawImageEx's region of the effect image (Android art, or a replacement scaled by its
// size over the Android size) into the transformed quad; rectangles / circles as coloured geometry; the blend mode.
// PARITY: ENHANCEMENT the renderer of the verified effect draw decisions
struct EffectGfx final : mtx::EfcGfx {
    struct Mx {
        float a = 1, b = 0, c = 0, d = 0, e = 1, f = 0;
        float z = 0;  // (the translation's depth: the 3D view's billboards, SetTransposeMatrix)
    };
    Mx m;
    std::vector<Mx> st;
    std::function<const LoadedTexture *(uint64_t)> texture;
    std::function<std::pair<int, int>(uint64_t)> logic;
    float alpha = 1.f;
    uint32_t colour = 0xffffffffu;  // MtxGraphics3D +0x4ac
    int shapes = 0;                // rectangles / circles drawn
    int drawn = 0, miss = 0, bad = 0;  // images drawn / without a loaded picture / failing the draw-state check
    bool drop_flip = false;            // FFD_EFCDRAW_CANARY: the layer flip dropped (the check must catch it)
    // PHASE2.md T36 (game/party_right.h): the x shift of one drawn shape by its screen centre (null: none); every quad / shape of one
    // image moves together.
    std::function<float(float)> shift;
    // T63 (M174): the shift of the held weapon's piece (iart::Hold: placed from the holder's matrix, not the shape's): the holder's
    // own (null: the shape's). quad_log: each drawn effect quad's first x (party_right.h Quad; null: none).
    std::function<float(float)> hold_shift;
    std::function<void(bool, float, int)> quad_log;  // (held, x, the effect 2:n)
    // T184 (user 2026-12-24): a long BEAM (efcimg2_20's cell 352,0 80x304: effects 1:42, 1:50, 4:63, 4:189, 4:191, 4:210, 4:224, 5:11, 5:17) reaches from
    // its caster over the whole screen: moved as one piece by its centre it stood away from the caster. Each END gets its own shift instead (the
    // piece is stretched between them). {the near and the far end's x} -> their shifts; null: as every other piece. beam_log: (tests) a beam's two ends
    // as drawn and whether each lay off the original's screen, or (star) the centre of a flash of the same sheet.
    // FFD_BEAM_CANARY=1: as before.
    // PARITY: ENHANCEMENT presentation only
    std::function<std::array<float, 2>(float, float)> beam;
    std::function<void(bool, float, float, float, float)> beam_log;
    void Shift(float *xy, int n) const {
        if (!shift || n <= 0) return;
        float cx = 0.f;
        for (int i = 0; i < n; ++i) cx += xy[2 * i];
        const float d = shift(cx / static_cast<float>(n));
        if (d != 0.f)
            for (int i = 0; i < n; ++i) xy[2 * i] += d;
    }
    // T166 (user 2026-12-22, the flashback of Barbara's story): a picture or fill that covers the original's whole 640 x 384 screen (a tint, a flash)
    // covers the port's whole, larger view too -- it ended as a box inside it. {the screen's centre in the view, the view's size}; 0: off.
    // FFD_SCREEN_EFC_CANARY=1: as before.
    // PARITY: ENHANCEMENT the port's larger view, drawing only
    std::array<float, 4> screen{};
    std::function<bool()> panel;  // (T176: the corner panel of the Coins / FP counters, efcimg3_37: true = the caller draws an i-mode window for it)
    int covered = 0;
    std::function<void(float, float, float, float)> screen_log;  // (tests: the first one of a frame as drawn: left, top, right, bottom)
    std::function<void(const float *, float)> shape_log;  // (tests: a filled rectangle before Cover, its alpha)
    // T180 (user 2026-12-24, a boss's death at 21:9): the battle's flashes the same way (fills, and the hard-edged gradient efcimg2_76). Its rings and
    // glows fade out by themselves and keep their size (soft_images). A whole-screen flash is not moved by T36's shift.
    bool soft_images = false;
    bool fill_view = false;  // (battle and field: the flashes wherever they stand, the gradient, the walls)
    // The walls of flames / ice, the clouds and the water are pieces side by side over the original's width: the same pieces go on to the left and right
    // (the row's own spacing; 0: four pieces wide) as far as the view goes. Extra drawing only: no count or check sees the added pieces.
    const char *wall = nullptr;
    float wall_period = 0.f;
    bool wall_copy = false;
    bool wall_joined = false;  // (the clouds' and the water's pieces meet edge to edge: not snapped one by one, or a bright line stands where two overlap)
    int wall_drawn = 0;  // (tests)
    bool Whole(const float *xy, bool wide = false) const {  // (wide: the width alone -- the gradient is drawn in two halves)
        if (screen[2] <= 0.f) return false;
        const auto [x0, x1] = std::minmax({xy[0], xy[2], xy[4], xy[6]});
        const auto [y0, y1] = std::minmax({xy[1], xy[3], xy[5], xy[7]});
        const float l = screen[0] - 320.f, t = screen[1] - 192.f;
        return x0 <= l + 8.f && x1 >= l + 632.f && (wide || (y0 <= t + 8.f && y1 >= t + 376.f));
    }
    // (the gradient's pieces, all in [x0, x1]: spread over the view's width)
    void Spread(float *xy, float x0, float x1) const {
        static const bool canary = std::getenv("FFD_SCREEN_EFC_CANARY") != nullptr;
        if (canary || hidden || x1 - x0 < 1.f) return;
        const float l = std::min(x0, -2.f), r = std::max(x1, screen[2] + 2.f);  // (2: a snapped edge)
        for (int i = 0; i < 8; i += 2) xy[i] = l + (xy[i] - x0) * (r - l) / (x1 - x0);
    }
    // (a fill as large as the original's screen, wherever it stands: some flashes are centred on their target, not on the screen)
    bool Flash(const float *xy) const {
        return fill_view && screen[2] > 0.f && std::fabs(xy[1] - xy[3]) < 0.01f && std::fabs(xy[0] - xy[4]) < 0.01f && std::fabs(xy[2] - xy[0]) >= 639.f &&
               std::fabs(xy[5] - xy[1]) >= 383.f;
    }
    void CoverFlash(float *xy) {
        static const bool canary = std::getenv("FFD_SCREEN_EFC_CANARY") != nullptr;
        if (hidden) return;
        const auto [x0, x1] = std::minmax(xy[0], xy[2]);
        const auto [y0, y1] = std::minmax(xy[1], xy[5]);
        std::array<float, 4> b{x0, y0, x1, y1};
        if (!canary) b = {std::min(x0, 0.f), std::min(y0, 0.f), std::max(x1, screen[2]), std::max(y1, screen[3])};
        const float q[8] = {b[0], b[1], b[2], b[1], b[0], b[3], b[2], b[3]};
        std::copy(q, q + 8, xy);
        if (++covered == 1 && screen_log) screen_log(b[0], b[1], b[2], b[3]);
    }
    void Cover(float *xy) {
        static const bool canary = std::getenv("FFD_SCREEN_EFC_CANARY") != nullptr;
        if (screen[2] <= 0.f || hidden) return;
        const auto [x0, x1] = std::minmax({xy[0], xy[2], xy[4], xy[6]});
        const auto [y0, y1] = std::minmax({xy[1], xy[3], xy[5], xy[7]});
        const float l = screen[0] - 320.f, t = screen[1] - 192.f;
        if (x0 > l + 8.f || x1 < l + 632.f || y0 > t + 8.f || y1 < t + 376.f) return;  // (not the whole screen; 8: a shaken one)
        if (x0 <= 0.f && y0 <= 0.f && x1 >= screen[2] && y1 >= screen[3]) return;      // (covers the view already)
        const float kx = canary ? 1.f : std::max(1.f, screen[2] / 640.f), ky = canary ? 1.f : std::max(1.f, screen[3] / 384.f);
        for (int i = 0; i < 8; i += 2) xy[i] = screen[0] + (xy[i] - screen[0]) * kx, xy[i + 1] = screen[1] + (xy[i + 1] - screen[1]) * ky;
        if (++covered == 1 && screen_log) screen_log(std::min({xy[0], xy[2], xy[4], xy[6]}), std::min({xy[1], xy[3], xy[5], xy[7]}), std::max({xy[0], xy[2], xy[4], xy[6]}), std::max({xy[1], xy[3], xy[5], xy[7]}));
    }
    void PushMatrix() override { st.push_back(m); }
    void PopMatrix() override {
        if (!st.empty()) m = st.back(), st.pop_back();
    }
    void Translate(float x, float y, float z) override {
        m.c += m.a * x + m.b * y;
        m.f += m.d * x + m.e * y;
        m.z += z;
    }
    void Flip(int32_t f) override {
        if (!drop_flip) {
            if (f & 1) m.a = -m.a, m.d = -m.d;
            if (f & 2) m.b = -m.b, m.e = -m.e;
        }
        if (std::exchange(hold_next, false)) hold.at = {m.a, m.b, m.c, m.d, m.e, m.f};  // (the layer's first: before its own place)
    }
    std::vector<int> mirrors;  // per image drawn: 1 mirrored, 0 not, 2 degenerate
    void RotateRad(float r) override {
        const float cs = std::cos(r), sn = std::sin(r);
        const Mx o = m;
        m.a = o.a * cs + o.b * sn, m.b = -o.a * sn + o.b * cs;
        m.d = o.d * cs + o.e * sn, m.e = -o.d * sn + o.e * cs;
    }
    void Scale(float x, float y, float, float) override {
        m.a *= x, m.d *= x;
        m.b *= y, m.e *= y;
    }
    void SetTransposeMatrix(float x, float y, float z, uint64_t mat) override {
        float sx = 0.f, sy = 0.f, k = 1.f;
        if (!mat || !project) return Translate(x, y, z);
        // T70 (a): the original's SetTransposeMatrix @ 0x371518 multiplies T(x, y, z) x the billboard ONTO the current matrix
        // (glLoadMatrixf of the product): the point is the current translation (the effect's anchor, MtxEfcData::Draw's
        // Translate) plus (x, y, z) through the current axes -- not (x, y, z) alone. `origin`: the view point's place in m.
        const float wx = m.a * x + m.b * y + m.c - origin_x, wy = m.d * x + m.e * y + m.f - origin_y;
        hidden = g_t70_canary ? !project(x, y, z, &sx, &sy, &k) : !project(wx, wy, m.z + z, &sx, &sy, &k);
        // (the draw-check's record: the anchor the point was placed from = the point less its own key term)
        const float ux = g_t70_canary ? x : wx, uy = g_t70_canary ? y : wy;
        roots.push_back({ux - (m.a * x + m.b * y), uy - (m.d * x + m.e * y)});
        m = Mx{k, 0, sx, 0, k, sy};
    }
    void SetBlendMode(int32_t mode) override {
        render::SetBlendMode(mode);
        blend = mode;
        ++blend_n;  // (MtxEfcData::Draw's first call for each layer)
        hold_next = true;
    }
    // Which effect is drawn (the i-mode weapon pictures need it: game/imode_battle.h): btlefc_sp.dat's entry 2:<n>, its layers in
    // Draw's order and the frame each one shows (KeyFrameParam +0x90). An effect with sub-effects: its own time for all.
    iart::Hold hold;
    std::vector<std::pair<int, int>> layers;  // layer, frame
    int blend_n = 0, efc_tick = 0, blend = 1;
    std::function<void(const LoadedTexture &, const iart::Call &, uint32_t, int, bool)> observe;  // (effect_player.h: each picture, its colour, layer, i-mode or not)
    bool hold_next = false;
    void Enter(mtx::EfcHost &h, uint64_t e, uint64_t pack) {
        Leave();
        const uint8_t *p = h.Read(e, mtx::kEfcSize);
        if (!p) return;
        const auto p64 = [](const uint8_t *q) { uint64_t v; std::memcpy(&v, q, 8); return v; };
        const auto s32 = [](const uint8_t *q) { int32_t v; std::memcpy(&v, q, 4); return v; };
        const auto word = [&](uint64_t a) { const uint8_t *q = h.Read(a, 4); return q ? static_cast<uint64_t>(static_cast<int64_t>(s32(q))) : 0; };
        float time;
        std::memcpy(&time, p + 0x34, 4);
        efc_tick = static_cast<int>(time);
        const uint64_t blk = p64(p + 0x48), recs = p64(p + 0x58), keys = p64(p + 0x108);
        const int n = s32(p + 0x54);
        bool sub = false;
        for (int i = 0; i < n; ++i) {
            const uint8_t *l = h.Read(recs + 16 * static_cast<uint64_t>(i), 16);
            if (!l || l[0] || l[1]) continue;
            sub = sub || l[2] == 4;
            const uint8_t *k = h.Read(keys + mtx::kKfpSize * static_cast<uint64_t>(i), mtx::kKfpSize);
            float f = 0.f;
            if (k) std::memcpy(&f, k + 0x90, 4);
            layers.emplace_back(i, static_cast<int>(f));
        }
        if (fill_view && pack) {  // (T180: one of the walls below?)
            struct Wall {
                int type, id;
                const char *picture;
                float period;
            };
            static constexpr Wall kWalls[] = {{4, 90, "efcimg2_35_", 617.f},  {4, 91, "efcimg2_35_", 617.f},  {4, 111, "efcimg2_35_", 617.f}, {4, 127, "efcimg2_35_", 617.f},
                                              {4, 179, "efcimg2_35_", 617.f}, {4, 274, "efcimg2_35_", 617.f}, {6, 47, "efcimg2_150_", 768.f}, {6, 53, "efcimg2_151_", 0.f}};
            for (const Wall &w : kWalls) {
                const uint64_t t = pack + word(pack + 4 + 4 * static_cast<uint64_t>(w.type));
                if (static_cast<int>(word(t)) > w.id && t + word(t + 4 + 4 * static_cast<uint64_t>(w.id)) == blk) wall = w.picture, wall_period = w.period * std::fabs(m.a), wall_joined = w.type == 6;
            }
        }
        if (sub) return layers.clear();
        if (!pack) return;
        const uint64_t table = pack + word(pack + 4 + 4 * 2);
        const int count = static_cast<int>(word(table));
        for (int i = 0; i < count && i < 64; ++i)
            if (table + word(table + 4 + 4 * static_cast<uint64_t>(i)) == blk) hold.effect = i;
    }
    void Leave() {
        hold = {};
        wall = nullptr, wall_period = 0.f, wall_joined = false;
        layers.clear();
        blend_n = efc_tick = 0;
        hold_next = false;
    }
    void SetColor(uint32_t c) override { colour = c; }
    // Milestone 112: an effect's colour variant (MtxGraphics3D +0x5bc..+0x5df: the mode, the colour with its share, the colour
    // of the dark texels), used by BindTexture @ 0x3723ac.
    int32_t env_mode = 0;
    std::array<float, 8> env{};
    void SetEnvColor(const uint8_t *rec) override {
        std::memcpy(&env_mode, rec, 4);
        std::memcpy(env.data(), rec + 4, 32);
        ++variants;
    }
    void ResetEnvColorMode() override { env_mode = 0; }
    // BindTexture's two colours from the slot's (+0x18 / +0x28), the draw's and the variant's; the draw's goes in here.
    render::TexColors Bound(render::TexColors c, render::Color *tint_colour) const {
        if (env_mode != 1 && env_mode != 2) return c;
        const auto part = [&](float tex, float draw, float e) {
            const float v = tex * draw;
            return std::clamp(env_mode == 1 ? v * (1.f - env[3]) + e * env[3] : v + e * env[3], 0.f, 1.f);
        };
        c.a.r = part(c.a.r, tint_colour->r, env[0]), c.a.g = part(c.a.g, tint_colour->g, env[1]), c.a.b = part(c.a.b, tint_colour->b, env[2]);
        c.b.r = std::min(1.f, c.b.r + env[4]), c.b.g = std::min(1.f, c.b.g + env[5]), c.b.b = std::min(1.f, c.b.b + env[6]);
        *tint_colour = {1.f, 1.f, 1.f, tint_colour->a};
        return c;
    }
    long variants = 0;
    void P(float x, float y, float *out) const {
        out[0] = m.a * x + m.b * y + m.c;
        out[1] = m.d * x + m.e * y + m.f;
    }
    render::Color Col(uint32_t c) const {
        return {static_cast<float>(c >> 24 & 0xff) / 255.f, static_cast<float>(c >> 16 & 0xff) / 255.f,
                static_cast<float>(c >> 8 & 0xff) / 255.f, alpha * static_cast<float>(c & 0xff) / 255.f};
    }
    // Milestone 104 (the field): `project` places a billboard (MtxGraphics3D::SetTransposeMatrix with a matrix: the 3D
    // view) -- the position -> the view point and the scale; `tint` the colours PaletteCtrlClass gave an image slot
    // (Milestone 106); `snap` off inside a 3D camera.
    std::function<bool(float, float, float, float *, float *, float *)> project;
    float origin_x = 0.f, origin_y = 0.f;  // (with `project`: m's place of the view point)
    std::vector<std::array<float, 2>> roots;  // (each billboard's anchor, view-point relative: field_scene's T70 draw-check)
    static inline bool g_t70_canary = false;  // (FFD_T70_CANARY: the anchor dropped -- every billboard at the view point)
    std::function<render::TexColors(uint64_t)> tint;
    bool snap = true, hidden = false;
    // The system sheets' pictures in i-mode's drawing (game/imode_sys.h: the digits, MISS / STUN, the status marks); null: Android's.
    const GameAssets *sys_assets = nullptr;
    void DrawImageEx(uint64_t tex, float x, float y, float w, float h, float u, float v, float uw, float vh,
                     int32_t flip, uint32_t color, int32_t) override {
        if (hidden) return;
        if (flip & 4) {  // (a quarter turn to the left inside the box h x w, after the mirrors: the original's DrawImageEx @ 0x373aa4)
            const Mx was = m;
            m.a = -was.b, m.b = was.a, m.c = was.a * x + was.b * (y + w) + was.c;
            m.d = -was.e, m.e = was.d, m.f = was.d * x + was.e * (y + w) + was.f;
            DrawImageEx(tex, 0.f, 0.f, w, h, u, v, uw, vh, flip & 3, color, 0);
            m = was;
            return;
        }
        const LoadedTexture *t = texture ? texture(tex) : nullptr;
        const bool in_wall = wall && t && t->name.compare(0, std::strlen(wall), wall) == 0;
        const bool joined = in_wall && wall_joined;
        const bool snap_one = snap && !joined;
        const auto grid = [](float *q) {  // (1/16 px: two pieces' shared edge is the same number)
            for (int i = 0; i < 8; ++i) q[i] = std::round(q[i] * 16.f) / 16.f;
        };
        if (in_wall && !wall_copy && t->tex.id && (color & 0xffu) != 0) {
            static const bool canary = std::getenv("FFD_SCREEN_EFC_CANARY") != nullptr;
            const float ax = m.a * x + m.b * y + m.c, bx = m.a * (x + w) + m.b * (y + h) + m.c, span = std::fabs(m.a * w), rise = wall_period > 0.f || m.a * w == 0.f ? 0.f : m.d / m.a;
            const float step = wall_period > 0.f ? wall_period : 4.f * span;
            const auto was = std::make_tuple(drawn, miss, bad, mirrors.size());
            const float at = m.c, at_y = m.f;
            const auto look = observe;
            const auto quads = quad_log;
            observe = nullptr, quad_log = nullptr, wall_copy = true;
            for (int n = 1; step > 32.f && n <= 8 && !canary; ++n)
                for (const float d : {-step * static_cast<float>(n), step * static_cast<float>(n)}) {
                    if (std::max(ax, bx) + d <= 0.f || std::min(ax, bx) + d >= screen[2]) continue;
                    m.c = at + d, m.f = at_y + d * rise;  // (a slanted row goes on slanted)
                    DrawImageEx(tex, x, y, w, h, u, v, uw, vh, flip, color, 0);
                    ++wall_drawn;
                }
            m.c = at, m.f = at_y, observe = look, quad_log = quads, wall_copy = false;
            drawn = std::get<0>(was), miss = std::get<1>(was), bad = std::get<2>(was);
            mirrors.resize(std::get<3>(was));
        }
        if (!t || !t->tex.id || t->tex.tex_w <= 0 || t->tex.tex_h <= 0) {
            ++miss;
            mirrors.push_back(2);
            return;
        }
        const std::pair<int, int> lg = logic ? logic(tex) : std::pair<int, int>{0, 0};
        const float rx = lg.first > 0 ? static_cast<float>(t->tex.width) / static_cast<float>(lg.first) : 1.f;
        const float ry = lg.second > 0 ? static_cast<float>(t->tex.height) / static_cast<float>(lg.second) : 1.f;
        const float tw = static_cast<float>(t->tex.tex_w), th = static_cast<float>(t->tex.tex_h);
        float u0 = u * rx / tw, u1 = (u + uw) * rx / tw, v0 = v * ry / th, v1 = (v + vh) * ry / th;
        if (flip & 1) std::swap(u0, u1);
        if (flip & 2) std::swap(v0, v1);
        float xy[8];
        P(x, y, xy);
        P(x + w, y, xy + 2);
        P(x, y + h, xy + 4);
        P(x + w, y + h, xy + 6);
        float sdx = 0.f;  // (T36: the shift by the box's centre, the i-mode quads moved with it)
        const bool gradient = fill_view && t->name.compare(0, 11, "efcimg2_76_") == 0 && Whole(xy, true);
        const bool sheet20 = t->name.compare(0, 11, "efcimg2_20_") == 0;
        const bool is_beam = beam && sheet20 && u == 352.f && v == 0.f && uw == 80.f && vh == 304.f;
        std::array<float, 2> ends{};  // (T184: the shifts of the beam's two ends)
        const float bx = (xy[0] + xy[2]) * 0.5f, by = (xy[1] + xy[3]) * 0.5f, ex = (xy[4] + xy[6]) * 0.5f - bx, ey = (xy[5] + xy[7]) * 0.5f - by;
        const auto stretch = [&](float *q) {
            const float len = ex * ex + ey * ey;
            for (int i = 0; i < 8; i += 2) q[i] += ends[0] + (len > 0.f ? (ends[1] - ends[0]) * ((q[i] - bx) * ex + (q[i + 1] - by) * ey) / len : 0.f);
        };
        if (is_beam) {
            ends = beam(bx, bx + ex);
            stretch(xy);
            if (beam_log && (color & 0xffu) != 0) beam_log(false, bx, bx + ends[0], bx + ex, bx + ex + ends[1]);
        } else if (shift && !gradient && !in_wall) {
            const float was = xy[0];
            Shift(xy, 4);
            sdx = xy[0] - was;
        }
        if (beam_log && sheet20 && !is_beam && (color & 0xffu) != 0) beam_log(true, 0.f, (xy[0] + xy[2] + xy[4] + xy[6]) * 0.25f, 0.f, 0.f);
        const auto [gx0, gx1] = std::minmax({xy[0], xy[2], xy[4], xy[6]});
        const float gl = gx0, gr = gx1;
        if (gradient) Spread(xy, gl, gr);
        else if (!soft_images) Cover(xy);
        if (panel && t->name.compare(0, 11, "efcimg3_37_") == 0 && panel()) return;
        if (t->name.compare(0, 8, "efcimg3_") == 0 && (color & 0xffu) != 0) syspic::CardLog(t->name);  // (tests: the card seen)
        std::vector<iart::Quad> qs;
        const bool art = iart::Knows(*t);
        if (art) {
            const bool in = blend_n > 0 && static_cast<size_t>(blend_n) <= layers.size();
            iart::Hold at = hold;
            if (shift) at.at.c += hold_shift ? hold_shift(sdx) : sdx;  // (T63: the held piece moves with its holder)
            at.layer = in ? layers[static_cast<size_t>(blend_n) - 1].first : -1;
            at.tick = in ? layers[static_cast<size_t>(blend_n) - 1].second : efc_tick;
            iart::Call call{x, y, w, h, u, v, uw, vh, flip, at.tick};
            const render::Color tc = Col(color);
            call.tint[0] = tc.r, call.tint[1] = tc.g, call.tint[2] = tc.b;
            call.env_mode = env_mode == 1 || env_mode == 2 ? env_mode : 0;
            call.env = env.data();
            bool held = false;
            iart::Place(*t, call, {m.a, m.b, m.c + sdx, m.d, m.e, m.f}, at, snap_one, &qs, &held);
            if (joined)
                for (iart::Quad &q : qs) grid(&q.xy[0]);
            if (is_beam)
                for (iart::Quad &q : qs) stretch(&q.xy[0]);  // (T184: its i-mode picture the same)
            if (gradient)
                for (iart::Quad &q : qs) Spread(&q.xy[0], gl, gr);  // (T180: its i-mode picture the same)
            if (quad_log && !qs.empty()) quad_log(held, qs.front().xy[0], hold.effect);
        }
        syspic::Hit sys;
        const int sheet = art || !sys_assets ? -1 : syspic::SheetOf(*t);
        const bool sys_art = sheet >= 0 && syspic::Find(*sys_assets, sheet, u, v, uw, vh, &sys);
        if (sys_art) {  // PARITY: ENHANCEMENT the picture in i-mode's drawing: in the verified box, its flip and matrix
            // (mirrored by the flip: the drawing's place mirrored inside the box; the matrix mirrors box and drawing together)
            const float bx = flip & 1 ? w - sys.box[0] - sys.box[2] : sys.box[0], by = flip & 2 ? h - sys.box[1] - sys.box[3] : sys.box[1];
            qs.push_back(iart::MakeQuad(*sys.tex, sys.src, x + bx, y + by, sys.box[2], sys.box[3], flip & 3, {m.a, m.b, m.c + sdx, m.d, m.e, m.f}, 1.f));
            qs.back().tex = sys.tex;
            if (snap) {
                const float sx = render::SnapPx(qs.back().xy[0]) - qs.back().xy[0], sy = render::SnapPx(qs.back().xy[1]) - qs.back().xy[1];
                for (int i = 0; i < 8; i += 2) qs.back().xy[i] += sx, qs.back().xy[i + 1] += sy;
            }
        }
        const bool own_picture = !art && !sys_art;
        if (observe)
            observe(*t, {x, y, w, h, u, v, uw, vh, flip, efc_tick}, color,
                    blend_n > 0 && static_cast<size_t>(blend_n) <= layers.size() ? layers[static_cast<size_t>(blend_n) - 1].first : -1, art);
        if (joined) grid(xy);
        if (snap_one) {  // B7: the shared snapping rule, on the quad's first corner (the shape is kept)
            const float sx = render::SnapPx(xy[0]) - xy[0], sy = render::SnapPx(xy[1]) - xy[1];
            for (int i = 0; i < 8; i += 2) xy[i] += sx, xy[i + 1] += sy;
        }
        const float uv[8] = {u0, v0, u1, v0, u0, v1, u1, v1};
        render::Color own = Col(color);
        render::SetTexColors(Bound(tint ? tint(tex) : render::TexColors{}, &own));
        for (const iart::Quad &q : qs) {
            render::Color c = own;
            if (q.painted) {  // (its palette is the colour: the slot's palette effects stay, the draw's colour and variant are in it)
                render::SetTexColors(tint ? tint(tex) : render::TexColors{});
                c = {q.paint[0], q.paint[1], q.paint[2], Col(color).a};
            }
            c.a *= q.alpha;
            render::DrawTexturedQuadXY(q.tex ? *q.tex : t->tex, q.xy, q.uv, c);
        }
        if (own_picture) {
            if (quad_log) quad_log(false, xy[0], hold.effect);
            render::DrawTexturedQuadXY(t->tex, xy, uv, own);
        }
        render::SetTexColors({});
        ++drawn;
        // The draw-state check (Milestone 97): the region lies inside the image the slot holds (its Android size),
        // and the drawn mirror is the call's flip under the matrix's handedness.
        const float wa = static_cast<float>(lg.first > 0 ? lg.first : t->tex.width);
        const float ha = static_cast<float>(lg.second > 0 ? lg.second : t->tex.height);
        // (Milestone 216: a character's i-mode sheet in an effect -- Saber Dance's after-images -- has no Android size: there the cell table
        // must have placed the region)
        if (art && lg.first <= 0 ? qs.empty() : u < 0.f || v < 0.f || u + uw > wa + 0.5f || v + vh > ha + 0.5f) ++bad;
        const float area = (xy[2] - xy[0]) * (xy[5] - xy[1]) - (xy[3] - xy[1]) * (xy[4] - xy[0]);
        const bool drawn_mirror = (area < 0.f) != ((u1 < u0) != (v1 < v0));
        mirrors.push_back(w * h != 0.f && area != 0.f ? (drawn_mirror ? 1 : 0) : 2);  // (M216: a matrix scaled to 0 for a tick has no handedness)
    }
    // A quad of a dying monster (MtxParticle::Draw's call), moved by (dx, dy). A strip of the whole picture's width is snapped as the
    // whole picture is, not by its own corner: neighbouring strips share an edge, no row is drawn twice or left out (P2).
    void DrawStrip(const mtx::ParticleQuad &strip, float dx, float dy) {
        static const bool canary = std::getenv("FFD_STRIP_CANARY") != nullptr;  // (each strip snapped alone)
        // (heights like 274 / 34: in 1/256 pixels every sum below is exact, so one strip's last edge and the next one's first are the same number)
        const auto fine = [](float v) { return std::round(v * 256.f) / 256.f; };
        mtx::ParticleQuad q = strip;
        q.y = fine(strip.y - strip.v) + fine(strip.v);
        q.v = fine(strip.v), q.h = fine(strip.v + strip.h) - q.v;
        const std::pair<int, int> lg = logic ? logic(q.tex) : std::pair<int, int>{0, 0};
        if (canary || !snap || q.u != 0.f || lg.first <= 0 || q.w != static_cast<float>(lg.first))
            return DrawImageEx(q.tex, q.x + dx, q.y + dy, q.w, q.h, q.u, q.v, q.w, q.h, 0, q.rgba, 9);
        float a[2], b[2];
        P(q.x + dx, q.y + dy - q.v, a);
        P(q.x + dx + q.w, q.y + dy - q.v + static_cast<float>(lg.second), b);
        const float x = std::min(a[0], b[0]), y = std::min(a[1], b[1]);
        const Mx was = m;
        m.c += render::SnapPx(x) - x, m.f += render::SnapPx(y) - y;
        snap = false;
        DrawImageEx(q.tex, q.x + dx, q.y + dy, q.w, q.h, q.u, q.v, q.w, q.h, 0, q.rgba, 9);
        snap = true;
        m = was;
    }
    void Rect(int32_t x, int32_t y, int32_t w, int32_t h, bool fill) {
        if (hidden) return;
        ++shapes;
        float xy[8];
        const float fx = static_cast<float>(x), fy = static_cast<float>(y), fw = static_cast<float>(w), fh = static_cast<float>(h);
        const render::Color c = Col(colour);
        if (fill) {
            P(fx, fy, xy), P(fx + fw, fy, xy + 2), P(fx, fy + fh, xy + 4), P(fx + fw, fy + fh, xy + 6);
        } else {
            P(fx, fy, xy), P(fx + fw, fy, xy + 2), P(fx + fw, fy + fh, xy + 4), P(fx, fy + fh, xy + 6);
        }
        const float rgba[16] = {c.r, c.g, c.b, c.a, c.r, c.g, c.b, c.a, c.r, c.g, c.b, c.a, c.r, c.g, c.b, c.a};
        const bool flash = fill && Flash(xy);
        static const bool canary = std::getenv("FFD_SCREEN_EFC_CANARY") != nullptr;  // (as before: moved with the party)
        if (!flash || canary) Shift(xy, 4);
        if (shape_log && fill) shape_log(xy, c.a);
        if (flash) CoverFlash(xy);
        else if (fill && !soft_images) Cover(xy);
        render::DrawColoredVerts(xy, rgba, 4, false, !fill);
    }
    void FillRect(int32_t x, int32_t y, int32_t w, int32_t h) override { Rect(x, y, w, h, true); }
    void DrawRect(int32_t x, int32_t y, int32_t w, int32_t h) override { Rect(x, y, w, h, false); }
    void Circle(int32_t cx, int32_t cy, float r, uint32_t c1, uint32_t c2, int32_t n, bool fill) {
        if (hidden) return;
        ++shapes;
        const int seg = std::clamp(n > 2 ? n : 24, 3, 128);
        std::vector<float> xy, rgba;
        const render::Color a = Col(c1), b = Col(c2);
        if (fill) {
            xy.resize(2);
            P(static_cast<float>(cx), static_cast<float>(cy), xy.data());
            rgba = {a.r, a.g, a.b, a.a};
        }
        for (int i = 0; i <= (fill ? seg : seg - 1); ++i) {
            const float t = 6.2831853f * static_cast<float>(i) / static_cast<float>(seg);
            float q[2];
            P(static_cast<float>(cx) + r * std::cos(t), static_cast<float>(cy) + r * std::sin(t), q);
            xy.push_back(q[0]), xy.push_back(q[1]);
            const render::Color &e = fill ? b : a;
            rgba.insert(rgba.end(), {e.r, e.g, e.b, e.a});
        }
        Shift(xy.data(), static_cast<int>(xy.size() / 2));
        render::DrawColoredVerts(xy.data(), rgba.data(), static_cast<int>(xy.size() / 2), true, !fill);
    }
    void FillCircle(int32_t x, int32_t y, float r, uint32_t c1, uint32_t c2, int32_t n) override {
        Circle(x, y, r, c1, c2, n, true);
    }
    void DrawCircle(int32_t x, int32_t y, float r, int32_t n) override { Circle(x, y, r, colour, colour, n, false); }
};
// The effect draw-state check's expectation: the handedness of each DrawImageEx from the verified call stream alone
// (the matrix's sign through Flip / Scale, the call's flip bits and the quad's own sign), independent of EffectGfx.
// PARITY: ENHANCEMENT draw-state check (observer)
struct MirrorTrack final : mtx::EfcGfx {
    bool neg = false;
    std::vector<bool> st;
    std::vector<int> mirrors;
    void PushMatrix() override { st.push_back(neg); }
    void PopMatrix() override {
        if (!st.empty()) neg = st.back(), st.pop_back();
    }
    void Flip(int32_t f) override { neg ^= ((f & 1) != 0) != ((f & 2) != 0); }
    void Scale(float x, float y, float, float) override { neg ^= x * y < 0.f; }
    void DrawImageEx(uint64_t, float, float, float w, float h, float, float, float, float, int32_t flip, uint32_t,
                     int32_t) override {
        const bool fl = ((flip & 1) != 0) != ((flip & 2) != 0);
        mirrors.push_back(w * h != 0.f ? ((neg != (w * h < 0.f)) != fl ? 1 : 0) : 2);
    }
};

// B6 (Milestone 99): the effects drawn between two ticks. Per listed effect, the words MtxEfcData::Draw places
// it by: the position (+0x20 / +0x24 / +0x28) and each layer's key-frame rotation, scale, colour and the two
// translations (KeyFrameParam +0x5c..+0x78, +0x98..+0xac). Captured at the start of each tick; a pixel frame
// draws the mix of those and the current words (then restored: Snap / Restore). A layer's image region and
// shown flag are never mixed (the cell keeps the original cadence); a jump over 64 px or 90 degrees is a cut.
// PARITY: ENHANCEMENT render interpolation of the verified effect state (pixel frames only)
struct EfcLerp {
    std::function<uint8_t *(uint64_t, size_t)> at;  // the effects' address space
    uint64_t mgr;                                   // GetEfcManager()
    EfcLerp(std::function<uint8_t *(uint64_t, size_t)> memory, uint64_t manager) : at(std::move(memory)), mgr(manager) {}
    static uint64_t Rd64(const uint8_t *p) {
        uint64_t v;
        std::memcpy(&v, p, 8);
        return v;
    }
    static int32_t Rd32(const uint8_t *p) {
        int32_t v;
        std::memcpy(&v, p, 4);
        return v;
    }
    uint64_t Head() const {
        const uint8_t *p = at(mgr, 8);
        return p ? Rd64(p) : 0;
    }
    struct EfcWords {
        uint64_t data = 0, kfps = 0;
        int32_t layers = 0;
        std::vector<float> v;    // pos x / y / z, then per layer kLerpOffs
        std::vector<int32_t> shown;  // per layer KeyFrameParam +0 == 1
    };
    static constexpr uint32_t kLerpOffs[] = {0x5c, 0x60, 0x64, 0x68, 0x6c, 0x70, 0x74, 0x78,
                                             0x98, 0x9c, 0xa0, 0xa4, 0xa8, 0xac};
    static constexpr size_t kNLerp = sizeof(kLerpOffs) / sizeof(kLerpOffs[0]);
    std::map<uint64_t, EfcWords> efc_prev;
    bool ReadEfcWords(uint64_t e, EfcWords *w) {
        const uint8_t *p = at(e, mtx::kEfcSize);
        if (!p || !Rd64(p + 0x48)) return false;
        w->data = Rd64(p + 0x48);
        w->kfps = Rd64(p + 0x108);
        w->layers = std::clamp(Rd32(p + 0x54), 0, 64);
        w->v.assign(3 + kNLerp * static_cast<size_t>(w->layers), 0.f);
        w->shown.assign(static_cast<size_t>(w->layers), 0);
        std::memcpy(w->v.data(), p + 0x20, 12);
        for (int32_t i = 0; i < w->layers; ++i) {
            const uint8_t *k = at(w->kfps + static_cast<uint64_t>(i) * mtx::kKfpSize, mtx::kKfpSize);
            if (!k) return false;
            w->shown[static_cast<size_t>(i)] = Rd32(k) == 1;
            for (size_t j = 0; j < kNLerp; ++j) std::memcpy(&w->v[3 + kNLerp * static_cast<size_t>(i) + j], k + kLerpOffs[j], 4);
        }
        return true;
    }
    void Capture() {
        efc_prev.clear();
        int guard = 0;
        for (uint64_t e = Head(); e && guard < 4096; ++guard) {
            EfcWords w;
            if (ReadEfcWords(e, &w)) efc_prev[e] = std::move(w);
            const uint8_t *p = at(e, 16);
            e = p ? Rd64(p + 8) : 0;
        }
    }
    void Apply(float alpha) {
        int guard = 0;
        for (uint64_t e = Head(); e && guard < 4096; ++guard) {
            const uint8_t *link = at(e, 16);
            const uint64_t next = link ? Rd64(link + 8) : 0;
            EfcWords c;
            const auto it = efc_prev.find(e);
            if (it != efc_prev.end() && ReadEfcWords(e, &c) && c.data == it->second.data && c.kfps == it->second.kfps &&
                c.layers == it->second.layers) {
                const EfcWords &pw = it->second;
                const auto mix = [&](size_t i, float cut) {
                    const float a = pw.v[i], b = c.v[i];
                    return std::fabs(b - a) > cut ? b : a + (b - a) * alpha;
                };
                uint8_t *p = at(e, mtx::kEfcSize);
                for (size_t i = 0; i < 3; ++i) {
                    const float x = mix(i, 64.f);
                    std::memcpy(p + 0x20 + 4 * i, &x, 4);
                    if (i < 2 && interp::Enabled() && std::fabs(c.v[i] - pw.v[i]) <= 64.f)
                        interp::Sample("effect#" + std::to_string(e) + (i ? ".y" : ".x"), x, pw.v[i], c.v[i]);
                }
                for (int32_t l = 0; l < c.layers; ++l) {
                    if (!c.shown[static_cast<size_t>(l)] || !pw.shown[static_cast<size_t>(l)]) continue;
                    uint8_t *k = at(c.kfps + static_cast<uint64_t>(l) * mtx::kKfpSize, mtx::kKfpSize);
                    for (size_t j = 0; j < kNLerp; ++j) {
                        const size_t i = 3 + kNLerp * static_cast<size_t>(l) + j;
                        const float x = mix(i, kLerpOffs[j] == 0x5c ? 90.f : kLerpOffs[j] >= 0x98 ? 64.f : 1e9f);
                        std::memcpy(k + kLerpOffs[j], &x, 4);
                    }
                    if (interp::Enabled()) {
                        const size_t i = 3 + kNLerp * static_cast<size_t>(l) + 11;  // +0xa4: the layer's x
                        const float x = pw.v[i] + (c.v[i] - pw.v[i]) * alpha;
                        if (std::fabs(c.v[i] - pw.v[i]) <= 64.f)
                            interp::Sample("effect_layer#" + std::to_string(e) + "." + std::to_string(l), x, pw.v[i], c.v[i]);
                    }
                }
            }
            e = next;
        }
    }
};

}  // namespace ffd::game
