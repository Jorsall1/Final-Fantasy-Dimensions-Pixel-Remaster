// field_map_live.cpp -- the live field frame (Milestone 106): FieldScene's renderer side of the verified
// game/field_mapdraw.h (the order of a frame, the chips with their animation, the cameras) and game/field_minimap.h.
//
// This software may be modified and distributed under the terms of the MIT license.
// PARITY-FILE: GLUE-ADAPTER the verified draw functions' calls -> the port's renderer
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <cstdlib>
#include <cstring>
#include <set>

#include "game/field_mapdraw.h"
#include "game/field_minimap.h"
#include "game/field_scene.h"
#include "game/text_room.h"
#include "game/frame_prof.h"
#include "game/imode_window.h"
#include "game/interp_probe.h"
#include "render/gles1_renderer.h"
#include "render/lang_font.h"

namespace ffd::game {

namespace {

namespace fd = fielddraw;
namespace fm = fieldmini;

constexpr render::Color kWhite{1.f, 1.f, 1.f, 1.f}, kShadow{0.f, 0.f, 0.f, 0.8f};

render::Color Rgba(int32_t c) {
    const uint32_t v = static_cast<uint32_t>(c);
    return {static_cast<float>(v >> 24) / 255.f, static_cast<float>(v >> 16 & 0xff) / 255.f,
            static_cast<float>(v >> 8 & 0xff) / 255.f, static_cast<float>(v & 0xff) / 255.f};
}

}  // namespace

// ---------------------------------------------------------------------------
// The chips

// The two chip images' attribute records with their own ids (LoadChipAttribute's word 0 = slot << 8 | i).
void FieldScene::BuildChipRecords() {
    for (int32_t i = 0; i < 512; ++i) {
        fd::ChipRec r{};
        if (const fs::ChipAttribute *a = Attr(static_cast<uint16_t>(i))) r = a->words;
        r[0] = i;
        chip_rec_[static_cast<size_t>(i)] = r;
    }
}

// T167 (tests, FFD_HOLES_LOG=1; tools/empty_chips.py): once a map, the cells where every layer's chip has nothing drawn, by the first layer's chip, and
// the gaps -- up to six cells without any chip inside the map, closed in by drawn ones.
// PARITY: ENHANCEMENT test log
void FieldScene::LogHoles(fielddraw::ChipView &v) {
    static int logged = -1;
    if (logged == maps_loaded_) return;
    logged = maps_loaded_;
    const auto &m = chr_.map;
    std::map<int32_t, std::array<int32_t, 3>> holes;
    std::vector<uint8_t> none(static_cast<size_t>(m.width * m.height), 0);
    for (int32_t y = 0; y < m.height; ++y)
        for (int32_t x = 0; x < m.width; ++x) {
            int32_t first = 0;
            bool drawn = false;
            for (int32_t l = 0; l < m.layer_count; ++l) {
                const int32_t c = std::max(0, fd::GetUpdateChipIDOfPosition(v, l, x, y));
                if (!c || c >> 8 > 1 || !chips_[static_cast<size_t>(c >> 8)]) continue;
                if (!first) first = c;
                const auto &e = chips_[static_cast<size_t>(c >> 8)]->chip_empty;
                drawn = drawn || e.empty() || !e[static_cast<size_t>(c & 0xff)];
            }
            if (first && !drawn) {
                auto &h = holes[first];
                if (h[0]++ == 0) h[1] = x, h[2] = y;
            }
            none[static_cast<size_t>(y * m.width + x)] = first == 0;
        }
    for (const auto &[c, h] : holes) std::printf("holes: map %d:%d %s chip %d: %d cells, first %d,%d\n", chapter_, map_id_, chips_[static_cast<size_t>(c >> 8)]->name.c_str(), c & 0xff, h[0], h[1], h[2]);
    for (int32_t i = 0; i < m.width * m.height; ++i) {
        if (none[static_cast<size_t>(i)] != 1) continue;
        std::vector<int32_t> q{i};
        bool edge = false;
        none[static_cast<size_t>(i)] = 2;
        for (size_t k = 0; k < q.size(); ++k) {
            const int32_t x = q[k] % m.width, y = q[k] / m.width;
            if (x == 0 || y == 0 || x == m.width - 1 || y == m.height - 1) edge = true;
            for (const auto &[dx, dy] : {std::pair{1, 0}, std::pair{-1, 0}, std::pair{0, 1}, std::pair{0, -1}}) {
                const int32_t a = x + dx, b = y + dy;
                if (a < 0 || b < 0 || a >= m.width || b >= m.height || none[static_cast<size_t>(b * m.width + a)] != 1) continue;
                none[static_cast<size_t>(b * m.width + a)] = 2, q.push_back(b * m.width + a);
            }
        }
        if (!edge && q.size() <= 6) std::printf("holes: map %d:%d gap: %d cells, first %d,%d\n", chapter_, map_id_, static_cast<int>(q.size()), i % m.width, i / m.width);
    }
}

// T165: the sides of a flat map (left, right, top, bottom) that end in a repeating surface, each with the length it repeats in (1 .. 4 cells; 0: it does
// not): nine tenths of the side's rows (columns) hold something, and 85 % of those have, on every layer, their last cells the same as the ones
// before them: forests, water, the staff roll's panel; never a room or a castle. Found once a map.
// PARITY: ENHANCEMENT widescreen, drawing only
const std::array<int32_t, 4> &FieldScene::MapEnds(fielddraw::ChipView &v) {
    if (map_ends_at_ == maps_loaded_) return map_ends_;
    map_ends_at_ = maps_loaded_, map_ends_ = {};
    const auto &m = chr_.map;
    // (only maps looked at one by one, user 2026-12-22: "indoor areas are fine to have black gaps ... just errors": the forests and the staff roll's pages)
    static const std::set<std::pair<int, int>> kLooked = {
        {0, 100}, {0, 300}, {0, 800}, {0, 801}, {0, 802}, {0, 803}, {1, 600}, {1, 900}, {2, 600}, {2, 601}, {2, 900}, {3, 100}, {3, 101}, {3, 102}, {3, 103},
        {3, 104}, {3, 105}, {3, 106}, {3, 110}, {3, 111}, {3, 112}, {3, 113}, {3, 114}, {3, 115}, {3, 116}, {3, 117}, {3, 120}, {3, 130}, {3, 150}, {3, 151},
        {3, 152}, {3, 153}, {3, 154}, {3, 155}, {3, 156}, {3, 160}, {3, 161}, {3, 162}, {3, 163}, {3, 164}, {3, 165}, {3, 166}, {3, 167}, {3, 180}, {3, 800},
        {3, 1110}, {3, 1600}, {3, 1601}, {3, 1602}, {3, 1603}, {3, 1605}, {3, 1606}, {4, 800}, {4, 801}, {4, 802}, {4, 803}, {4, 810}, {4, 811}, {4, 812},
        {4, 813}, {5, 200}, {5, 201}, {5, 202}, {5, 203}, {5, 205}, {5, 206}, {5, 207}, {5, 208}, {5, 210}, {5, 211}, {5, 212}, {5, 213}, {5, 215}, {5, 216},
        {5, 217}, {5, 218}, {6, 400}, {6, 601}, {6, 621}, {6, 1505}, {6, 1515}, {8, 1600}, {8, 1610}, {8, 1611}, {8, 1612}, {8, 1615}, {8, 1620}, {8, 1650},
        {8, 1660}, {8, 1661}, {8, 1662}, {8, 1665}, {8, 1670}, {9, 300}, {9, 400}, {9, 403}, {9, 404}, {9, 410}, {9, 413}, {9, 414}, {10, 1000}, {11, 200},
        {11, 1800}, {11, 1950}, {11, 2150}, {11, 2300}, {12, 1102}, {12, 1103}, {12, 1104}, {14, 1412}, {14, 1413}, {14, 1420}, {14, 1422}, {14, 1426},
        {14, 1427}};
    const std::pair<int, int> here{chapter_, map_id_};
    const bool mine = map_id_ == 405 && (chapter_ == 1 || chapter_ == 2);  // (DrawLayer)
    const bool cut = map_id_ == 1031 && (chapter_ == 1 || chapter_ == 2);  // (Barbara's flashback: its grass wraps, a tree at its side is cut: finished)
    // T181 (user 2026-12-24, eight outdoor maps narrower than a 21:9 view): the sides (left, right) and how many of their last cells go on, whatever they are:
    // `carry`.
    // kMirror: the map's picture mirrored past that side. Each one looked at.
    constexpr int32_t kMirror = 9;
    struct Side {
        int32_t left, right;
        bool carry;
    };
    static const std::map<std::pair<int, int>, Side> kSides = {{{0, 200}, {kMirror, kMirror, false}}, {{0, 400}, {1, 1, false}}, {{0, 450}, {1, 1, false}}, {{0, 1400}, {kMirror, kMirror, false}},
                                                               {{5, 813}, {kMirror, kMirror, false}}, {{6, 1200}, {kMirror, 1, true}}, {{6, 2009}, {2, 2, false}}, {{14, 1300}, {1, 1, true}},
        {{2, 1400}, {kMirror, kMirror, false}}, {{0, 1853}, {kMirror, kMirror, false}}, {{0, 1803}, {kMirror, kMirror, false}}, {{0, 2600}, {1, 1, true}}, {{4, 500}, {0, kMirror, false}}, {{8, 105}, {0, kMirror, false}}, {{6, 2011}, {2, 2, false}}, {{10, 811}, {kMirror, kMirror, false}}, {{6, 1601}, {1, 1, true}}, {{6, 1611}, {1, 1, true}}, {{3, 1302}, {kMirror, kMirror, false}}};
    map_carry_ = false;
    if (const auto it = kSides.find(here); it != kSides.end()) map_ends_ = {it->second.left, it->second.right, 0, 0}, map_carry_ = it->second.carry;
    const bool tried = map_ends_ != std::array<int32_t, 4>{};
    if (!mine && !cut && !tried && !kLooked.count(here)) return map_ends_;
    const bool known = here == std::pair{0, 100} || here == std::pair{0, 300} || here == std::pair{3, 120};  // (the prologue's forest, the camp: less clear ends)
    const auto side = [&](int32_t len, int32_t deep, const std::function<int32_t(int32_t, int32_t, int32_t)> &at) {
        for (int32_t p = 1; p <= 4 && 2 * p <= deep; ++p) {
            int32_t held = 0, same = 0;
            for (int32_t i = 0; i < len; ++i) {
                bool any = false, eq = true;
                for (int32_t l = 0; l < m.layer_count; ++l)
                    for (int32_t k = 0; k < p; ++k) {
                        const int32_t a = std::max(0, at(l, i, k));
                        any = any || a > 0;
                        eq = eq && a == std::max(0, at(l, i, k + p));
                    }
                held += any, same += any && eq;
            }
            if (held > 0 && 10 * held >= 9 * len && 100 * same >= (known ? 30 : 85) * held) return p;
        }
        return 0;
    };
    const auto chip = [&](int32_t l, int32_t x, int32_t y) { return fd::GetUpdateChipIDOfPosition(v, l, x, y); };
    if (!tried)
      map_ends_ = {side(m.height, m.width, [&](int32_t l, int32_t i, int32_t k) { return chip(l, k, i); }),
                 side(m.height, m.width, [&](int32_t l, int32_t i, int32_t k) { return chip(l, m.width - 1 - k, i); }),
                 side(m.width, m.height, [&](int32_t l, int32_t i, int32_t k) { return chip(l, i, k); }),
                 side(m.width, m.height, [&](int32_t l, int32_t i, int32_t k) { return chip(l, i, m.height - 1 - k); })};
    if (here == std::pair{0, 100}) map_ends_[2] = map_ends_[3] = 0;  // (its scenes never reach them)
    if (mine) map_ends_ = {2, 2, 0, 0};
    if (cut) map_ends_ = {1, 1, 1, 1};
    // (what stands beside a chip on this map nearly always: the missing half of a tree the map's end cuts)
    for (auto &t : map_next_) t.clear();
    if (map_ends_ != std::array<int32_t, 4>{}) {
        std::map<std::array<int32_t, 4>, int32_t> n;  // {layer, direction, chip, its neighbour} -> times
        for (int32_t l = 0; l < m.layer_count; ++l)
            for (int32_t y = 0; y < m.height; ++y)
                for (int32_t x = 0; x < m.width; ++x) {
                    const int32_t c = std::max(0, chip(l, x, y));
                    if (!c) continue;
                    if (x > 0) ++n[{l, 0, c, std::max(0, chip(l, x - 1, y))}];
                    if (x + 1 < m.width) ++n[{l, 1, c, std::max(0, chip(l, x + 1, y))}];
                    if (y > 0) ++n[{l, 2, c, std::max(0, chip(l, x, y - 1))}];
                    if (y + 1 < m.height) ++n[{l, 3, c, std::max(0, chip(l, x, y + 1))}];
                }
        std::map<std::array<int32_t, 3>, int32_t> all;
        for (const auto &[k, times] : n) all[{k[0], k[1], k[2]}] += times;
        for (const auto &[k, times] : n)  // (more often than not)
            if (2 * times > all[{k[0], k[1], k[2]}]) map_next_[static_cast<size_t>(k[1])][k[0] << 16 | k[2]] = k[3];
    }
    if (map_ends_ != std::array<int32_t, 4>{}) std::printf("field: map %d goes on past its sides: %d %d %d %d\n", map_id_, map_ends_[0], map_ends_[1], map_ends_[2], map_ends_[3]);
    return map_ends_;
}

// FieldClass::DrawMapChips (VERIFIED) of one layer into the port's batches. (cam_x, cam_y): the map pixel at the view's
// top left corner (flat) / at its centre (3D: `cam` and the map scale `s` project the rows).
void FieldScene::DrawLayer(size_t layer, float cam_x, float cam_y, const render::Camera3D *cam) {
    const float vw = static_cast<float>(game_->view().vw), vh = static_cast<float>(game_->view().vh);
    static const render::Texture kNoTexture{};
    for (size_t i = 0; i < 2; ++i) chip_batch_[i].Begin(chips_[i] ? chips_[i]->tex : kNoTexture);
    struct Chips final : fd::Chips {
        const std::array<fd::ChipRec, 512> &r;
        fd::ChipRec none{};
        explicit Chips(const std::array<fd::ChipRec, 512> &x) : r(x) {}
        const fd::ChipRec &Rec(int32_t hi, int32_t lo) override {
            return hi == 0 || hi == 1 ? r[static_cast<size_t>(hi * 256 + lo)] : none;
        }
    } chips(chip_rec_);
    struct Gfx final : fd::ChipGfx {
        FieldScene &f;
        const render::Camera3D *cam;
        const FieldView3D::Plane *plane;
        float sx = 0.f, sy = 0.f;  // DrawMapChips' own origin: a cell's corner is 32 k - sx
        float vw, vh, fx = 0.f, fy = 0.f;  // fx, fy: the part of a pixel the integer scroll leaves out
        float v[6][4] = {};
        int n = 0;
        int only_w = 0;                // (T165: > 0: nothing outside the columns 0 .. only_w - 1)
        int show_from = -(1 << 20), show_to = 1 << 20;  // (T181: only the columns show_from .. show_to - 1)
        bool flip = false;  // (T181: the cell mirrored)
        int cell_x = -1, cell_y = -1;  // (T165: a cell past the map's end: the one it repeats)
        Gfx(FieldScene &x, const render::Camera3D *c, float w, float h) : f(x), cam(c), plane(c ? &x.view3d_.plane() : nullptr), vw(w), vh(h) {}
        Tex Texture(int32_t i) override { return {f.chips_[static_cast<size_t>(i)] ? 1 : 0, 512, 512, 0}; }
        void BeginPrimitive(int32_t) override {}
        void BindTexture(int32_t) override {}
        void SetFilter(int32_t, int32_t) override {}  // GL_NEAREST always (port)
        // The flat view: the plane's pixels are the view's. 3D: the VERIFIED projections (game/mtx_math.h) of the port's camera; a row
        // behind it lies past the edge it is on.
        float UnProjectY(float y) override {
            if (!plane) return vh * 0.5f - (y - fy);
            const float p[3] = {0.f, y - fy, 0.f};
            float o[4];
            plane->g.UnProjectRatio(p, o);
            if (o[3] <= 1e-4f) return y < 0.f ? 1e6f : -1e6f;
            plane->g.UnProject(p, o);
            return o[1];
        }
        int32_t DestinationHeight() override { return static_cast<int32_t>(std::ceil(vh)); }
        void UnProjectRatio(float y, float o[4]) override {
            const float p[3] = {0.f, y - fy, 0.f};
            if (plane) plane->g.UnProjectRatio(p, o);
            else std::fill(o, o + 4, 0.f);
        }
        float ProjectX(float vx, float vy, const float r[4]) override {
            if (!plane) return vx - vw * 0.5f + fx;
            const float p[2] = {vx, vy};
            float o[4];
            mtx::Project(p, r, plane->c.viewport, plane->c.proj, plane->c.model, o);
            return o[0] + fx;
        }
        void Vertex(int32_t, float x, float y, float) override { v[n][0] = x, v[n][1] = y; }
        void TexCoord(int32_t i, float u, float t) override {
            v[n][2] = u, v[n][3] = t;
            if (++n < 6) return;
            n = 0;
            // The quad's texels (inset by half of one) back to whole cells of the port's sheet.
            const int px = f.chip_tile_px_[static_cast<size_t>(i)];
            const auto cell = [](float a) { return static_cast<int>(std::lround(a * 512.f / 32.f)); };
            const int c0 = cell(v[0][2]), c1 = cell(v[1][2]), r0 = cell(v[0][3]);
            if (px <= 0 || c1 <= c0) return;
            // Whole cells, every edge from its place on the map: neighbours share it exactly, and in the flat view it lies on a window pixel
            // (SHARP: no inset that would stretch the rest; the gutters take what rounds over an edge in the tilted view).
            const float ox = cam ? -fx : vw * 0.5f - fx, oy = cam ? -fy : vh * 0.5f - fy;
            const int mx = static_cast<int>(std::lround((v[0][0] + sx) / kCellPx)), my = static_cast<int>(std::lround((v[0][1] + sy) / kCellPx));
            const auto edge = [this](int k, float s, float o) {
                const float p = static_cast<float>(k) * kCellPx - s + o;
                return cam || render::SnapCanary() ? p : render::RoundPx(p);
            };
            if (f.grid_log_ && !cam)
                for (int k = 0; k < c1 - c0; ++k) {
                    const auto &sheet = *f.chips_[static_cast<size_t>(i)];
                    if (sheet.kind == OverrideKind::Imode && !sheet.chip_android[static_cast<size_t>(r0 * 16 + c0 + k)]) continue;
                    const float w = f.game_->view().scale, x = w * edge(mx + k, sx, ox), y = w * edge(my, sy, oy);
                    f.grid_skip_.push_back({x, y, x + w * kCellPx, y + w * kCellPx});
                }
            const float inset = render::SnapCanary() ? 0.5f * static_cast<float>(px) / kCellPx : 0.f;
            const auto &shown = *f.chips_[static_cast<size_t>(i)];
            const bool single = shown.kind == OverrideKind::Imode && HasChipCells(f.chapter_, f.map_id_);
            int image = -1;
            if (single && std::sscanf(shown.name.c_str(), "mc%d", &image) != 1) image = -1;
            for (int k = 0; k < c1 - c0; ++k) {
                if (only_w > 0 && (mx + k < 0 || mx + k >= only_w)) continue;
                if (mx + k < show_from || mx + k >= show_to) continue;
                int chip = r0 * 16 + c0 + k;
                if (single) {  // (i-mode's picture has another tile in this cell)
                    const int was = chip;
                    chip = ShownChip(f.chapter_, f.map_id_, cell_x >= 0 ? cell_x : mx + k, cell_x >= 0 ? cell_y : my, image, chip);
                    static int logged = -1;  // (once a map: what block drift_maps looks for)
                    if (chip != was && logged != f.chapter_ * 10000 + f.map_id_) {
                        logged = f.chapter_ * 10000 + f.map_id_;
                        std::fprintf(stderr, "chip cells: map %d:%d cell %d,%d draws chip %d of mc%d for %d (chip_table.txt)\n", f.chapter_, f.map_id_, mx + k, my, chip, image, was);
                    }
                }
                f.chip_batch_[i].AddEdges({chip % 16 * (px + 2) + 1, chip / 16 * (px + 2) + 1, px, px}, edge(mx + k + (flip ? 1 : 0), sx, ox), edge(my, sy, oy), edge(mx + k + (flip ? 0 : 1), sx, ox),
                                          edge(my + 1, sy, oy), inset, cam ? 1 : 0);
            }
        }
        void DrawPrimitive(int32_t) override {}
    } g(*this, cam, vw, vh);
    const float ix = std::floor(cam_x), iy = std::floor(cam_y);
    g.fx = cam_x - ix, g.fy = cam_y - iy;
    fd::ChipCamera c;
    c.w = vw, c.h = vh;
    if (!cam) c.fine_x = vw * 0.5f, c.fine_y = vh * 0.5f;
    c.mode3d = cam ? 1 : 0;
    g.sx = c.fine_x + ix, g.sy = c.fine_y + iy;
    static const bool still = std::getenv("FFD_CHIP_ANIME_CANARY") != nullptr;  // (run_tests: the chips stand still)
    fd::ChipView v{chr_, chips, still ? 0 : mode_.c34, map_.clear_chip};
    // (T165: 1:405 / 2:405, outside the mine: its layers wrap, and left of the map a wider view than the original's shows the roof tiles kept at its far
    //  end. There the layers stop at the map's sides, and the cliff, the earth and the grass go on as on a map that does not wrap)
    const bool mine = !cam && std::getenv("FFD_WEDGE_CANARY") == nullptr && map_id_ == 405 && (chapter_ == 1 || chapter_ == 2);
    const bool cut = !cam && map_id_ == 1031 && (chapter_ == 1 || chapter_ == 2);  // (MapEnds)
    if (mine) g.only_w = chr_.map.width;
    static const bool holes_log = std::getenv("FFD_HOLES_LOG") != nullptr;
    if (holes_log) LogHoles(v);
    // T181 (user 2026-12-24: "extend the dark half"): the staff roll's pages (14:1411 .. 1441) are a scene and a dark half for the names, side by side at the
    // screen's middle; the half is one chip on the top layer, ten cells wide, and past it a wider view showed the scene's map again. It goes on to the view's side;
    // on the scene's side the half that comes round again is left out where the scene has its ground there. Only cells outside the original's 640.
    // FFD_STAFF_CANARY=1: as before.
    // PARITY: ENHANCEMENT widescreen, drawing only
    static const bool staff_canary = std::getenv("FFD_STAFF_CANARY") != nullptr;
    int32_t half_chip = 0, half_side = 0;
    std::vector<std::pair<int32_t, int32_t>> scene_on;  // (a column of the view, the scene's column it shows)
    if (!cam && !staff_canary && chapter_ == 14 && map_id_ >= 1411 && map_id_ <= 1441 && chr_.map.layer_count > 2) {
        const int32_t w = chr_.map.width, h = chr_.map.height, mid = static_cast<int32_t>(std::lround((ix + vw * 0.5f) / kCellPx));
        const auto col = [&](int32_t k) { return ((k % w) + w) % w; };
        const auto chip_of = [&](int32_t k) {  // (the one chip of a column of the top layer -- 14:1433's lacks its first row; 0: none)
            const int32_t a = std::max(0, fd::GetUpdateChipIDOfPosition(v, 2, col(k), h / 2));
            int32_t n = 0;
            for (int32_t y = 0; a && y < h; ++y) n += std::max(0, fd::GetUpdateChipIDOfPosition(v, 2, col(k), y)) == a;
            return a && 10 * n >= 9 * h ? a : 0;
        };
        for (const int32_t side : {-1, 1}) {
            const int32_t a = chip_of(mid + side * 5);
            if (a && a == chip_of(mid + side * 3) && a == chip_of(mid + side * 8) && !chip_of(mid - side * 5)) half_chip = a, half_side = side;
        }
        staff_side_ = half_side, staff_map_ = map_id_;  // (DrawStaffNames)
        if (half_chip) {  // (the half's edge beside the scene, in the view)
            int32_t k = mid + half_side * 3;
            while (chip_of(k - half_side) == half_chip && std::abs(k - mid) < 12) k -= half_side;
            staff_edge_ = static_cast<float>(half_side > 0 ? k : k + 1) * kCellPx - ix;
        }
        if (vw <= 640.f) half_chip = 0;
        if (half_chip) {
            int32_t k = mid - half_side * 11;  // (the scene's side, past the original's screen)
            const int32_t end = mid - half_side * (static_cast<int32_t>(vw * 0.5f / kCellPx) + 3);
            const auto ground = [&](int32_t x) {
                int32_t n = 0;
                for (int32_t y = 0; y < h; ++y) n += fd::GetUpdateChipIDOfPosition(v, 0, col(x), y) > 0;
                return 2 * n > h;
            };
            while (k != end && chip_of(k) != half_chip) k -= half_side;
            const int32_t last = k + half_side;  // (the scene's last column: it goes on where nothing else lies under the half)
            const bool plain = map_id_ == 1430 || map_id_ == 1432 || map_id_ == 1433;  // (its last column is plain ground; the others' has a wall's line: they keep the dark)
            for (; plain && k != end; k -= half_side)
                if (chip_of(k) == half_chip && !ground(k)) scene_on.push_back({k, col(last)});
            k = last - half_side;
            while (!plain && k != end && !(chip_of(k) == half_chip && ground(k))) k -= half_side;
            if (layer == 2 && half_side > 0) g.show_from = k + 1;
            else if (layer == 2) g.show_to = k;
        }
    }
    fd::DrawMapChips(g, v, c, static_cast<int32_t>(layer), static_cast<int32_t>(ix), static_cast<int32_t>(iy));
    g.only_w = 0;
    g.show_from = -(1 << 20), g.show_to = 1 << 20;
    if (half_chip) {
        const int32_t w = chr_.map.width, h = chr_.map.height, mid = static_cast<int32_t>(std::lround((ix + vw * 0.5f) / kCellPx)), far = static_cast<int32_t>(vw * 0.5f / kCellPx) + 3;
        const auto cell = [&](int32_t k, int32_t q, int32_t chip, int32_t at_x, int32_t at_y) {
            if (chip <= 0 || chip >> 8 > 1) return;
            const float u0 = static_cast<float>(chip & 0xf) / 16.f, v0 = static_cast<float>((chip & 0xff) >> 4) / 16.f, d = 1.f / 16.f;
            const float x0 = static_cast<float>(k) * kCellPx - g.sx, y0 = static_cast<float>(q) * kCellPx - g.sy, x1 = x0 + kCellPx, y1 = y0 + kCellPx;
            const float t[6][4] = {{x0, y0, u0, v0}, {x1, y0, u0 + d, v0}, {x0, y1, u0, v0 + d}, {x1, y0, u0 + d, v0}, {x1, y1, u0 + d, v0 + d}, {x0, y1, u0, v0 + d}};
            g.cell_x = at_x, g.cell_y = at_y;
            for (const auto &e : t) g.Vertex(chip >> 8, e[0], e[1], 0.f), g.TexCoord(chip >> 8, e[2], e[3]);
        };
        for (int32_t q = static_cast<int32_t>(std::floor(iy / kCellPx)) - 1; q <= static_cast<int32_t>(std::floor((iy + vh) / kCellPx)) + 1; ++q) {
            const int32_t y = ((q % h) + h) % h;
            for (const auto &[k, x] : scene_on) {  // (14:1430: the plain colour of its first row, not its room's wall)
                const int32_t from = map_id_ == 1430 ? 0 : y;
                cell(k, q, std::max(0, fd::GetUpdateChipIDOfPosition(v, static_cast<int32_t>(layer), x % w, from)), x, from);
            }
            for (int32_t n = 10; layer == 2 && n <= far; ++n) cell(half_side > 0 ? mid + n : mid - n - 1, q, half_chip, 1 << 20, 0);
        }
        g.cell_x = g.cell_y = -1;
        static int logged = -1;
        if (logged != map_id_) logged = map_id_, std::printf("field: staff roll page %d: its dark half goes on to the %s\n", map_id_, half_side > 0 ? "right" : "left");
    }
    // T165 (user 2026-12-22, a player's report on a 21:9 screen; "just fill in any missing gaps"): the port's view shows more than the original's 640 x 384, so
    // it reaches past the ends of a map that does not wrap: black there (wedges beside the ground in the 3D view). The map goes on past its ends:
    // 3D: its columns mirrored; flat: its last columns / rows again and again, only on a side where the map ends in such a pattern already (a forest,
    // rock, the staff roll's dark panel: MapEnds) -- a room with its walls keeps the dark around it. Only cells outside the map: nothing the original draws changes, nor the camera. FFD_WEDGE_CANARY=1: the gaps.
    // PARITY: ENHANCEMENT widescreen, drawing only
    static const bool wedge_canary = std::getenv("FFD_WEDGE_CANARY") != nullptr;
    const auto &m = chr_.map;
    if (!wedge_canary && static_cast<int32_t>(layer) < m.layer_count && m.width > 1 && m.height > 1) {
                const bool loop_x = m.layers[layer].loop_x && !mine, loop_y = m.layers[layer].loop_y || mine;
        const std::array<int32_t, 4> ends = cam ? std::array<int32_t, 4>{} : MapEnds(v);
        const int32_t lay = static_cast<int32_t>(layer);
        const auto chip_at = [&](int32_t x, int32_t y) { return std::max(0, fd::GetUpdateChipIDOfPosition(v, lay, x, y)); };
        // The cell `out` (1, 2, ...) places past the end `side`, of the line whose cells inward from that end are at(0), at(1), ...: a line that
        // repeats there goes on; else what the end cuts is finished (its usual neighbour), then nothing -- the ground: `ground`, a line that does.
        // Gives the chip; *from = the inward cell it repeats, -1 none.
        const auto past = [&](size_t side, int32_t out, const std::function<int32_t(int32_t)> &at, const std::function<int32_t(int32_t)> &ground, int32_t *from) {
            const int32_t p = ends[side], k = p - 1 - (out - 1) % p;
            bool same = true;
            for (int32_t i = 0; i < p; ++i) same = same && at(i) == at(i + p);
            if (mine && lay != 0) return *from = -1, 0;  // (its ground alone: what the row holds most near its end)
            if (mine && !same) {
                int32_t best = 0, most = 0;
                for (int32_t i = 0; i < 8; ++i) {
                    int32_t n = 0;
                    for (int32_t a = 0; a < 8; ++a) n += at(a) == at(i);
                    if (n > most) most = n, best = i;
                }
                return *from = best, at(best);
            }
            if (cut) same = false;
            if (map_carry_) same = true;
            *from = same ? k : -1;
            if (same) return at(k);
            if (out == 1) {
                const auto &t = map_next_[side];
                const auto it = t.find(lay << 16 | at(0));
                if (it != t.end()) return it->second;
            }
            return lay == 0 ? ground(k) : 0;
        };
        const auto down = [](float a) { return static_cast<int32_t>(std::floor(a / kCellPx)); };
        const float half = c.h * 0.5f;
        int32_t r0 = cam ? down(g.sy - (half + 96.f)) : down(iy) - 1, r1 = cam ? down(g.sy + half + 32.f) : down(iy + vh) + 2;
        if (cam || loop_y) r0 = std::max(0, r0), r1 = std::min(m.height, r1);
        for (int32_t r = r0; r < r1; ++r) {
            if (!cam && ((r < 0 && !ends[2]) || (r >= m.height && !ends[3]))) continue;
            const float y0 = static_cast<float>(r) * kCellPx - g.sy, y1 = y0 + kCellPx;
            int32_t c0 = down(ix) - 1, c1 = down(ix + vw) + 1;
            if (cam) {
                const float top = g.UnProjectY(y0);
                if (top < 0.f || g.UnProjectY(y1) > static_cast<float>(g.DestinationHeight())) continue;
                float ratio[4];
                g.UnProjectRatio(y0, ratio);
                c0 = std::max(-m.width, down(g.sx + g.ProjectX(0.f, top, ratio)) - 1), c1 = std::min(2 * m.width - 1, down(g.sx + g.ProjectX(vw, top, ratio)) + 1);
            }
            const bool row_in = r >= 0 && r < m.height;
            for (int32_t k = c0; k <= c1; ++k) {
                if (row_in && (loop_x || (k >= 0 && k < m.width))) continue;  // (the map's own: drawn above)
                if (!cam && !loop_x && ((k < 0 && !ends[0]) || (k >= m.width && !ends[1]))) continue;
                int32_t sx = k, sy = r, chip = 0;
                if (cam) {
                    sx = k < 0 ? -1 - k : 2 * m.width - 1 - k;
                    chip = chip_at(sx, r);
                } else if (row_in && !loop_x && (k < 0 ? ends[0] : ends[1]) == 9) {  // (T181: mirrored)
                    sx = k < 0 ? -1 - k : 2 * m.width - 1 - k;
                    chip = sx >= 0 && sx < m.width ? chip_at(sx, r) : 0;
                    g.flip = true;
                } else {
                    // (a line's nearest one that repeats at the end: the ground's)
                    const auto column = [&](int32_t x, int32_t *from_y) {  // the cell x of the map's columns at this row (past the top / bottom too)
                        if (row_in) return *from_y = r, chip_at(x, r);
                        const bool up = r < 0;
                        const auto at = [&](int32_t i) { return chip_at(x, up ? i : m.height - 1 - i); };
                        const auto ground = [&](int32_t i) {
                            for (int32_t d = 1; d < m.width; ++d)
                                for (const int32_t q : {x - d, x + d}) {
                                    if (q < 0 || q >= m.width) continue;
                                    bool same = true;
                                    const int32_t p = ends[up ? 2 : 3];
                                    for (int32_t a = 0; a < p; ++a) same = same && chip_at(q, up ? a : m.height - 1 - a) == chip_at(q, up ? a + p : m.height - 1 - a - p);
                                    if (same) return chip_at(q, up ? i : m.height - 1 - i);
                                }
                            return 0;
                        };
                        int32_t from = -1;
                        const int32_t c = past(up ? 2 : 3, up ? -r : r - m.height + 1, at, ground, &from);
                        *from_y = from < 0 ? -1 : up ? from : m.height - 1 - from;
                        return c;
                    };
                    if (loop_x || (k >= 0 && k < m.width)) {
                        sx = ((k % m.width) + m.width) % m.width;
                        chip = column(sx, &sy);
                    } else {
                        const bool left = k < 0;
                        int32_t from = -1, unused = 0;
                        const auto at = [&](int32_t i) { return column(left ? i : m.width - 1 - i, &unused); };
                        const auto ground = [&](int32_t i) {
                            for (int32_t d = 1; d < m.height; ++d)
                                for (const int32_t q : {r - d, r + d}) {
                                    if (q < 0 || q >= m.height) continue;
                                    bool same = true;
                                    const int32_t p = ends[left ? 0 : 1];
                                    for (int32_t a = 0; a < p; ++a) same = same && chip_at(left ? a : m.width - 1 - a, q) == chip_at(left ? a + p : m.width - 1 - a - p, q);
                                    if (same) return chip_at(left ? i : m.width - 1 - i, q);
                                }
                            return 0;
                        };
                        chip = past(left ? 0 : 1, left ? -k : k - m.width + 1, at, ground, &from);
                        sx = from < 0 ? -1 : left ? from : m.width - 1 - from;
                        if (sx >= 0) column(sx, &sy);
                    }
                }
                if (chip <= 0 || chip >> 8 > 1) {
                    g.flip = false;
                    continue;
                }
                const float x0 = static_cast<float>(k) * kCellPx - g.sx, x1 = x0 + kCellPx;
                const float u0 = static_cast<float>(chip & 0xf) / 16.f, v0 = static_cast<float>((chip & 0xff) >> 4) / 16.f, d = 1.f / 16.f;
                const float q[6][4] = {{x0, y0, u0, v0}, {x1, y0, u0 + d, v0}, {x0, y1, u0, v0 + d}, {x1, y0, u0 + d, v0}, {x1, y1, u0 + d, v0 + d}, {x0, y1, u0, v0 + d}};
                g.cell_x = sx >= 0 && sy >= 0 ? sx : 1 << 20, g.cell_y = sy;  // (none: no place of the chip table)
                for (const auto &e : q) g.Vertex(chip >> 8, e[0], e[1], 0.f), g.TexCoord(chip >> 8, e[2], e[3]);
                g.flip = false;
            }
        }
        g.cell_x = g.cell_y = -1;
    }
    for (int32_t i = 0; i < 2; ++i) {
        const TexColorScope colours(pal_.At(0x6c + i, draw_alpha_));
        chip_batch_[i].Draw();
        chip_batch_[i].Clear();
    }
}

// ENHANCEMENT the replays' log: how many animated chips the view holds and how often their frame changed.
void FieldScene::LogChipAnime() {
    if (!chr_.fconst || chr_.map.layer_count < 1 || chip_anime_logged_ == maps_loaded_) return;
    int32_t animated = 0, n = 0;
    uint64_t h = 1469598103934665603ull;
    struct Chips final : fd::Chips {
        const std::array<fd::ChipRec, 512> &r;
        explicit Chips(const std::array<fd::ChipRec, 512> &x) : r(x) {}
        const fd::ChipRec &Rec(int32_t hi, int32_t lo) override { return r[static_cast<size_t>((hi & 1) * 256 + lo)]; }
    } chips(chip_rec_);
    static const bool still = std::getenv("FFD_CHIP_ANIME_CANARY") != nullptr;
    fd::ChipView v{chr_, chips, still ? 0 : mode_.c34, map_.clear_chip};
    for (const fd::ChipRec &r : chip_rec_) n += fd::IsCurrentChipAnime(r) ? 1 : 0;
    if (n == 0) return;
    for (int32_t l = 0; l < chr_.map.layer_count; ++l)
        for (int32_t y = 0; y < map_.height; ++y)
            for (int32_t x = 0; x < map_.width; ++x)
                if (fd::IsCurrentChipAnimeOfPosition(v, l, x, y)) {
                    ++animated;
                    h = (h ^ static_cast<uint64_t>(fd::GetUpdateChipIDOfPosition(v, l, x, y))) * 1099511628211ull;
                }
    if (animated == 0) {
        chip_anime_logged_ = maps_loaded_;
        return;
    }
    if (h != chip_anime_hash_) {
        chip_anime_hash_ = h;
        if (++chip_anime_changes_ == 8) {
            std::printf("field: map %d: %d animated chips, 8 frames shown\n", map_id_, animated);
            chip_anime_changes_ = 0;
            chip_anime_logged_ = maps_loaded_;
        }
    }
}

// ---------------------------------------------------------------------------
// The 3D view

void FieldScene::Draw3D(GameCore &game, float alpha, float look_x, float look_y) {
    // DrawMapField's 3D branch: the port's camera is the verified Set3DMode's (game/field_view3d.h), chips on the plane
    // z = 0 around the look point, charas as billboards. World maps loop, so the camera is not clamped.
    const render::Viewport &v = game.view();
    const int vw = v.vw, vh = v.vh, win_h = game.window_height();
    const render::Camera3D &cam = view3d_.camera();
    const float s = view3d_.MapScale();
    const auto plane = [&](const std::function<void()> &draw) {
        if (sky_end_ > 0.f) render::ClipRows(win_h, v, sky_end_, static_cast<float>(vh));  // (T2: above it the sky, over ground the fog hides whole)
        render::Begin3D(win_h, v, cam);
        render::PushScaleAbout(0.f, 0.f, s);  // map pixels around the look point -> world units
        view3d_.ApplyFog(alpha);
        draw();
        render::SetFog(false);
        render::PopTransform();
        render::BeginVirtual(win_h, v);
        render::ClipOff();
    };
    if (efx_ && map_.bg_anime) {
        // Milestone 104: the background layer anime (the world maps' sea) through the verified DrawBGLayerAnime: its
        // tiles on the plane around the look point, under every layer, fogged like the chips.
        efx_->SetDrawView(static_cast<float>(vw), std::max(384.f, 2.f * view3d_.FarReach(vh)), look_x, look_y, true);
        FieldLayerGfx g(*efx_, static_cast<float>(vw), static_cast<float>(vh));
        g.eg.m = {};
        g.eg.snap = false;
        g.focal = 1.f / (FieldView3D::EyeDistance() * s);
        g.project = [&](float x, float y, float *sx, float *sy, float *w) { return cam.Project(x * s, y * s, 0.f, sx, sy, w); };
        plane([&] { game::fieldefc::DrawBGLayerAnime(*efx_, g); });
        bg_images_ += g.eg.drawn;
    }
    // The shake moves the chips (their scroll +0x28 has it, FL+0 bit 0) and not the sea under them; the charas and the effects carry their own
    // (CharaShake; GetCharaAnimePositionX / Y), from this same look point.
    const std::array<float, 2> shake = GroundShake(alpha);
    look_x -= shake[0], look_y -= shake[1];
    look3d_x_ = look_x, look3d_y_ = look_y;
    const auto layer_3d = [&](size_t l) {
        // The layer's MAP_SCROLL auto-scroll (the verified record's accumulator +0x18 / +0x1c, 1/4096 px), advanced by
        // its velocity within the tick (the camera itself is the look chara).
        float ox = 0.f, oy = 0.f;
        if (l < scr_draw_.rec.size() && game::fieldscr::IsAddScroll(scr_draw_, static_cast<int32_t>(l))) {
            const game::fieldscr::Rec &r = scr_draw_.rec[l];
            ox = (static_cast<float>(r.acc_x) + static_cast<float>(r.vel_x) * alpha) / 4096.f;
            oy = (static_cast<float>(r.acc_y) + static_cast<float>(r.vel_y) * alpha) / 4096.f;
        }
        plane([&] { DrawLayer(l, look_x - ox, look_y - oy, &cam); });
    };
    // T178 (user 2026-12-24: the big tree and the crashed airship vanished near the view's edge): a billboard is left out only when nothing of it
    // can show. The margin was a person's (64 px at the sides, 96 under the view); the biggest pictures of the 3D maps are 352 x 300 px round or
    // over their feet. And over the seam of a looping map the nearest copy is drawn, as the original's DrawChara does (its msub by the map's
    // width / height). FFD_T178_CANARY=1: the old margin and no copy (block t178 must fail).
    static const bool t178_canary = std::getenv("FFD_T178_CANARY") != nullptr;
    const bool any_layer = chr_.map.layer_count > 0;
    const float span_x = !t178_canary && any_layer && chr_.map.layers[0].loop_x ? static_cast<float>(chr_.map.width) * kCellPx : 0.f;
    const float span_y = !t178_canary && any_layer && chr_.map.layers[0].loop_y ? static_cast<float>(chr_.map.height) * kCellPx : 0.f;
    const float side = t178_canary ? 64.f : 384.f, under = t178_canary ? 96.f : 384.f;
    const CharaProject billboard = [&](float fx, float fy, float lift, CharaSpot *out) {
        float sx = 0.f, sy = 0.f, w = 0.f, dx = fx - look_x, dy = fy - look_y;
        if (span_x > 0.f) dx -= std::round(dx / span_x) * span_x;
        if (span_y > 0.f) dy -= std::round(dy / span_y) * span_y;
        if (!cam.Project(dx * s, dy * s, -lift * s, &sx, &sy, &w)) return false;
        const float k = FieldView3D::EyeDistance() / w;
        if (sx < -side * k || sx > static_cast<float>(vw) + side * k || sy < (t178_canary ? -8.f : -side * k) || sy > static_cast<float>(vh) + under * k)
            return false;
        *out = {render::SnapPx(sx), render::SnapPx(sy), k, view3d_.FogAmount(w), k * s, sx, sy};  // (the rule of every sprite: whole window pixels)
        return true;
    };
    LogShakeFrame(&billboard, look_x, look_y, alpha);
    DrawMapAndCharas(alpha, billboard, layer_3d);
}

// ---------------------------------------------------------------------------
// The flat view

// PARITY: GLUE-ADAPTER the flat view's scroll for a chara: its own layer's (record +0x08)
void FieldScene::CharaCam(int rec) {
    if (chara_cams_.empty()) return;  // (the tilted view: one camera)
    const int32_t l = rec >= 0 && rec < game::fieldchr::kCharaMax ? chr_.c[static_cast<size_t>(rec)].at(0x08) : 0;
    probe_ = chara_cams_[static_cast<size_t>(std::clamp(l, 0, static_cast<int32_t>(chara_cams_.size()) - 1))];
}

void FieldScene::DrawFlat(GameCore &game, float alpha, const Chara *look) {
    // Milestone 100: the camera is the verified scroll record of each layer (fieldscr::MoveScroll: the look chara
    // centred in the field view, clamped to the map when +0xdc32 is set, the layer's rate, the MAP_SCROLL
    // accumulator), interpolated between the drawn scroll of the last two ticks (+0x20 / +0x24 -> +0x28 / +0x2c;
    // B6). A jump over a cell (a map load, a look switch, an auto-scroll wrap) is a cut. The charas use the record
    // of the look chara's layer. Snapped to window pixels (B7: the shared rule).
    GridShot(0.f);
    const float vw = static_cast<float>(game.view().vw), vh = static_cast<float>(game.view().vh);
    const float scale = game.view().scale > 0.f ? game.view().scale : 1.f;
    const auto snap = [](float p) { return render::SnapPx(p); };
    struct At {
        float x, y, px, py, cx, cy;
        bool cut;
    };
    const auto scroll_at = [&](size_t l) {
        const game::fieldscr::Rec r = l < scr_draw_.rec.size() ? scr_draw_.rec[l] : game::fieldscr::Rec{};
        At a{0.f, 0.f, static_cast<float>(r.old_x), static_cast<float>(r.old_y), static_cast<float>(r.cur_x),
             static_cast<float>(r.cur_y), false};
        a.cut = std::fabs(a.cx - a.px) > kCellPx || std::fabs(a.cy - a.py) > kCellPx;
        if (a.cut) a.px = a.cx, a.py = a.cy;
        const float ca = interp::CameraCanary() ? 1.f : alpha;  // FFD_INTERP_CANARY: no camera interpolation
        a.x = a.px + (a.cx - a.px) * ca;
        a.y = a.py + (a.cy - a.py) * ca;
        return a;
    };
    const int32_t n = static_cast<int32_t>(scr_draw_.rec.size());
    const int32_t lr = look && look->rec >= 0 ? chr_.c[static_cast<size_t>(look->rec)].at(0x08) : 0;
    const At c = scroll_at(static_cast<size_t>(n > 0 ? std::clamp(lr, 0, n - 1) : 0));
    interp::Sample("camera.x", c.x, c.px, c.cx, c.cut);
    interp::Sample("camera.y", c.y, c.py, c.cy, c.cut);
    const float cam_x = snap(c.x), cam_y = snap(c.y);
    if (efx_ && map_.bg_anime && !grid_log_) {  // Milestone 104: the verified DrawBGLayerAnime, centred on the view
        efx_->SetDrawView(vw, vh, vw * 0.5f, vh * 0.5f, true);
        FieldLayerGfx g(*efx_, vw, vh);
        game::fieldefc::DrawBGLayerAnime(*efx_, g);
        bg_images_ += g.eg.drawn;
    }
    const auto layer_at = [&](size_t l) {
        const At a = scroll_at(l);  // (the scroll records include the shake: MoveScroll)
        if (grid_log_) grid_layers_.push_back({snap(a.x) * scale, snap(a.y) * scale});
        DrawLayer(l, snap(a.x), snap(a.y), nullptr);
    };
    // DrawChara @ 0x3bff2c takes off the scroll +0x00 of the chara's own layer: without the MAP_SCROLL accumulator (a ship's crew does not
    // drift away with the clouds whose layer it is on: Milestone 132) and without the shake (here with the ground's: CharaShake is the rest).
    // Where a layer does not scroll by itself this is the ground's scroll, to the same window pixel. FFD_DRIFT_CANARY = the ground's always.
    static const bool drift_canary = std::getenv("FFD_DRIFT_CANARY") != nullptr;
    chara_cams_.clear();
    for (size_t l = 0; l < std::max<size_t>(1, scr_draw_.rec.size()); ++l) {
        At a = scroll_at(drift_canary ? static_cast<size_t>(n > 0 ? std::clamp(lr, 0, n - 1) : 0) : l);
        if (!drift_canary && l < scr_draw_.rec.size() && game::fieldscr::IsAddScroll(scr_draw_, static_cast<int32_t>(l))) {
            const game::fieldscr::Rec &r = scr_draw_.rec[l];
            const std::array<float, 2> g0 = GroundShake(0.f), g1 = GroundShake(1.f);
            a.px = static_cast<float>(r.old_pos_x) - g0[0], a.py = static_cast<float>(r.old_pos_y) - g0[1];
            a.cx = static_cast<float>(r.pos_x) - g1[0], a.cy = static_cast<float>(r.pos_y) - g1[1];
            a.cut = std::fabs(a.cx - a.px) > kCellPx || std::fabs(a.cy - a.py) > kCellPx;
            if (a.cut) a.px = a.cx, a.py = a.cy;
            const float ca = interp::CameraCanary() ? 1.f : alpha;
            a.x = a.px + (a.cx - a.px) * ca, a.y = a.py + (a.cy - a.py) * ca;
        }
        chara_cams_.push_back({true, a.cut, snap(a.x), snap(a.y), a.cx - a.px, a.cy - a.py, scale});
        if (static_cast<int32_t>(l) == lr || l == 0)
            cam_rest_x_ = render::SnapCanary() ? 0.f : a.x - snap(a.x), cam_rest_y_ = render::SnapCanary() ? 0.f : a.y - snap(a.y);
    }
    const CharaProject flat = [&](float fx, float fy, float lift, CharaSpot *out) {  // (probe_: the chara's own layer, CharaCam)
        *out = {snap(fx - probe_.cam_x), snap(fy - lift - probe_.cam_y), 1.f};
        return true;
    };
    CharaCam(look ? look->rec : -1);
    LogShakeFrame(nullptr, cam_x, cam_y, alpha);
    DrawMapAndCharas(alpha, flat, layer_at);
    probe_.on = false;
    chara_cams_.clear();
    cam_rest_x_ = cam_rest_y_ = 0.f;
    GridShot(scale);
}

// FFD_GRID_SHOTS (tests): scale 0 = the frame begins, else the picture and its line (tools/imode_art/check_grid.py).
// PARITY: ENHANCEMENT test tool
void FieldScene::GridShot(float scale) {
    static const char *const to = std::getenv("FFD_GRID_SHOTS");
    const char *colon = to ? std::strrchr(to, ':') : nullptr;
    if (!colon) return;
    const std::string folder(to, colon);
    if (scale == 0.f) {
        grid_skip_.clear();
        grid_layers_.clear();
        if (!grid_log_) grid_log_ = std::fopen((folder + "/grid.log").c_str(), "w");
        return;
    }
    if (!grid_log_ || grid_frame_++ % std::max(1, std::atoi(colon + 1)) != 0) return;
    char name[32];
    std::snprintf(name, sizeof name, "g%05d.png", grid_frame_ - 1);
    std::string why;
    if (!render::WriteScreenshot(folder + "/" + name, game_->view().w, game_->window_height(), &why)) std::printf("field: grid shot: %s\n", why.c_str());
    std::fprintf(grid_log_, "%s %g %g %g", name, static_cast<double>(2.f * scale), static_cast<double>(probe_.cam_x * scale), static_cast<double>(probe_.cam_y * scale));
    for (const auto &l : grid_layers_) std::fprintf(grid_log_, " layer,%g,%g", static_cast<double>(l[0]), static_cast<double>(l[1]));
    for (const auto &r : grid_skip_)
        std::fprintf(grid_log_, " %g,%g,%g,%g", static_cast<double>(r[0]), static_cast<double>(r[1]), static_cast<double>(r[2]), static_cast<double>(r[3]));
    std::fprintf(grid_log_, "\n");
    std::fflush(grid_log_);
}

// ---------------------------------------------------------------------------
// The far backdrop

// DrawFar (VERIFIED, Milestone 104): without a backdrop the map's colour, over the port's whole view.
void FieldScene::DrawFarLive(GameCore &game) {
    const render::Viewport &v = game.view();
    if (map_.far && efx_) return;  // (the far image: DrawFar3D, with the port's placement)
    render::FillRect(0.f, 0.f, static_cast<float>(v.vw), static_cast<float>(v.vh),
                     {map_.bg_r / 255.f, map_.bg_g / 255.f, map_.bg_b / 255.f, 1.f});
}

// ---------------------------------------------------------------------------
// The mini map

// CreateMiniMapImage (VERIFIED) into the texture 0x6e.
void FieldScene::BuildMiniMap() {
    if (!chr_.fconst) return;
    struct H final : fm::ImageHost {
        FieldScene &f;
        explicit H(FieldScene &s) : f(s) {}
        int32_t Terrain(uint32_t hi, uint32_t lo) override {
            return hi < 2 ? f.chip_rec_[hi * 256 + lo][9] : 0;
        }
        void Create(int32_t w, int32_t h, bool, bool, int32_t *tw, int32_t *th) override {
            render::DestroyTexture(&f.minimap_tex_);
            *tw = w, *th = h;  // (the port's texture is the map's size; the pieces never wrap)
        }
        void SetImage(const std::vector<uint8_t> &px, int32_t w, int32_t h) override {
            if (w <= 0 || h <= 0 || !render::UploadRgba(px.data(), w, h, &f.minimap_tex_))
                std::printf("field: mini map texture upload failed\n");
        }
    } h(*this);
    fm::LoadMiniMap(h, chr_, mini_);
}

// DrawMiniMap (VERIFIED) at the original's place in the 640 x 384 layout.
// PARITY: ENHANCEMENT (Milestone 147, T5 (f)) LT / RT's size: large = 1.5 x about the box's own top-right corner (DrawMiniMapOfFloor's
// 120 x 120 box at (514, 52) with g_FiledMiniMapPosition's top right), off = not drawn
void FieldScene::DrawMiniMap(GameCore &game) {
    if (!chr_.fconst || chr_.map.layer_count < 1) return;
    const GameSettings &st = game.assets().settings;
    const int size = st.pad_looks ? st.minimap_size : 0;
    if (size == 2) return;
    struct H final : fm::Host {
        FieldScene &f;
        float ox, oy;
        float k = 1.f;
        const float kRight = 514.f + 120.f, kTop = 52.f;  // (the box's corner)
        float X(float x) const { return ox + kRight - (kRight - x) * k; }
        float Y(float y) const { return oy + kTop + (y - kTop) * k; }
        bool config;
        render::Color c;
        H(FieldScene &s, float x, float y, bool on) : f(s), ox(x), oy(y), config(on) {}
        int32_t GetEventCount() override { return static_cast<int32_t>(f.events_.size()); }
        const uint8_t *GetEventData(int32_t i) override { return f.events_[static_cast<size_t>(i)].hdr.data(); }
        bool CheckEventAppear(int32_t i) override { return f.events_vm_.CheckAppear(f.events_[static_cast<size_t>(i)]); }
        int32_t GetCharaOfEventID(int32_t id) override { return f.CharaRecordOfEventID(id); }
        int32_t GetAfterPosition(int32_t k) override { return f.AfterPositionOf(k); }
        int32_t Variable(int32_t i) override { return f.events_vm_.GetVariable(0, i); }
        bool Flag(int32_t i) override { return f.events_vm_.GetFlag(0, i); }
        int32_t Blink() override { return f.mode_.c24; }
        bool Shown() override { return f.chr_.dc33 != 0 && config; }
        void SetColor(int32_t v) override { c = Rgba(v); }
        int parts = 0;  // (T10's check: the pieces drawn this frame)
        void FillRect(int32_t x, int32_t y, int32_t w, int32_t h) override {
            if (w <= 0 || h <= 0) return;
            ++parts;
            render::FillRect(X(static_cast<float>(x)), Y(static_cast<float>(y)), static_cast<float>(w) * k,
                             static_cast<float>(h) * k, c);
        }
        bool Texture(int32_t id) override { return id == fm::kTexture && f.minimap_tex_.id; }
        void DrawImage(float x, float y, float w, float h, float u, float v, float uw, float vh, int32_t a) override {
            render::DrawSpriteStretched(f.minimap_tex_,
                                        {static_cast<int>(u), static_cast<int>(v), static_cast<int>(uw), static_cast<int>(vh)},
                                        X(x), Y(y), w * k, h * k, {1.f, 1.f, 1.f, static_cast<float>(a) / 255.f});
            ++parts;
        }
    } h(*this, std::floor(game.view().safe_x), std::floor(game.view().safe_y), st.minimap || SettingCanary("field"));  // (the canary: the row ignored, the default On)
    if (size == 1) h.k = 1.5f;
    fm::DrawMiniMap(h, fm::View{chr_, 1}, mini_);
    // PARITY: ENHANCEMENT test log (Milestone 150, T10): FFD_SETTING_LOG=1 names each change between a drawn and a hidden mini map
    if (std::getenv("FFD_SETTING_LOG") && (h.parts > 0) != minimap_seen_) {
        minimap_seen_ = h.parts > 0;
        std::printf("setting: minimap %s (%d parts, tick %llu)\n", minimap_seen_ ? "shown" : "gone", h.parts,
                    static_cast<unsigned long long>(game.ticks()));
    }
}

// ---------------------------------------------------------------------------
// The map name

// DrawMapName (VERIFIED): the window across the top and the name in it. The look (M153, PHASE2.md B3 "THE PLACE-NAME BANNER"): i-mode's box
// over the port's width (the safe area, centred across the view as before) at the verified alpha (0xc8), the name's letters centred in the
// box's inside BOTH ways (the room left / right and above / below the inked pixels equal, +-1 i-mode px; the port's font, 1-px black shadow).
// The verified call order, rectangle height, text and timing are unchanged. Each different banner prints "field: banner box ix iy iw ih
// ink l t r b view w h" (i-mode px) once: tools/imode_menu/check_banner.py checks the room.
// PARITY: ENHANCEMENT the banner's look (game/imode_window, THE T26 STYLE)
void FieldScene::DrawMapName(GameCore &game) {
    struct G final : fd::NameGfx {
        GameCore &game;
        int box[4] = {0, 0, 0, 0};
        explicit G(GameCore &g) : game(g) {}
        bool HasFont() override { return false; }  // (one size: the port's pixel font)
        void SetFontSize(int32_t) override {}
        void DrawWindow(int32_t, int32_t y0, int32_t, int32_t h0, int32_t alpha) override {
            const render::Viewport &v = game.view();
            const float x = std::floor(v.safe_x), w = std::floor(static_cast<float>(v.vw) - 2.f * v.safe_x);
            // (TEXT ROOM, Milestone 154: the bar is as tall as a line's whole ink -- 10 i-mode px with descenders and shadow -- plus 3 free
            // px and the 3-line frame above and below: 22 i-mode px; the verified 0x24 (18) is grown downwards, its top stays)
            constexpr int32_t kOneLineBar = 44;
            const float y = std::floor(v.safe_y) + static_cast<float>(y0), h = static_cast<float>(std::max(h0, kOneLineBar));
            imode::BoxRect(x, y, w, h, &box[0], &box[1], &box[2], &box[3]);
            const imode::FrameScreen screen("banner");
            imode::DrawBox(game, x, y, w, h, static_cast<float>(alpha) / 255.f);
        }
        void SetColorWord(int32_t) override {}
        int32_t MapNameCount() override { return 0x7fffffff; }  // (the message table answers "" past its end)
        std::string MapName(int32_t id) override {
            return std::string(game.assets().messages.Get(10, id, game.assets().language));
        }
        void DrawString(const std::string &s, int32_t, int32_t, int32_t) override {  // (centred in the window drawn before it)
            constexpr int kScale = 2;  // (one font pixel = one i-mode pixel)
            int l = 0, t = 0, r = 0, b = 0;
            if (!render::BitmapFont::InkBox(s, &l, &t, &r, &b)) return;
            const int in_x = box[0] + 3, in_y = box[1] + 3, in_w = box[2] - 6, in_h = box[3] - 6;  // (inside the 3-line frame)
            static const bool canary = std::getenv("FFD_BANNER_CANARY") != nullptr;  // (tests: the name 2 i-mode px low -> check_frames.py banner fails)
            const int ink_x = in_x + (in_w - (r - l + 1)) / 2, ink_y = in_y + (in_h - (b - t + 1)) / 2 + (canary ? 2 : 0);
            game.assets().font.Draw(s, 2.f * static_cast<float>(ink_x - l), 2.f * static_cast<float>(ink_y - t), kScale, kWhite, kShadow);
            static std::set<std::string> seen;
            char line[200];
            std::snprintf(line, sizeof line, "field: banner box %d %d %d %d ink %d %d %d %d view %d %d \"%s\"\n", box[0], box[1], box[2], box[3], ink_x,
                          ink_y, ink_x + r - l, ink_y + b - t, game.view().vw, game.view().vh, s.c_str());
            if (seen.insert(line).second) std::fputs(line, stdout);
        }
    } g(game);
    if (menu_.active() || battle_.active()) return;
    fd::DrawMapName(g, events_vm_.words().map_name != 0, events_vm_.words().map_name_id);
}

// ---------------------------------------------------------------------------
// The frame

// DrawMapField (VERIFIED): the order of the map's parts; the 3D camera comes from the same verified Set3DMode
// (FieldView3D::Update), blended between two ticks.
void FieldScene::DrawMapFieldLive(GameCore &game, float alpha, float zoom) {
    map_alpha_ = alpha;  // (FFD_SPRITE_LOG's frame line: the alpha the map's charas are drawn with)
    const Chara *look = &LookChara();
    struct G final : CameraNull {
        std::function<void()> far, map, effect, filter;
        void DrawFar() override { far(); }
        void DrawMapAll() override { map(); }
        void DrawEffect() override { effect(); }
        void DrawScreenFilter() override { filter(); }
    } g;
    fd::Camera c;
    c.mode3d = view3d_.is_3d() ? 1 : 0;
    c.oblique = view3d_.oblique(), c.zoom = view3d_.zoom();
    g.far = [&] {
        if (c.mode3d == 1) view3d_.Update(game.view().vw, game.view().vh, alpha, look->prev_hop, look->hop);
        DrawFarLive(game);
        if (c.mode3d == 1) DrawFar3D(game);
        prof::Mark("far");
    };
    g.map = [&] {  // (with DrawBGLayerAnime, which the port draws in the same camera pass)
        if (c.mode3d != 1) return DrawFlat(game, alpha, look), prof::Mark("flat");
        // (the 3D view's camera looks at the interpolated look chara; FFD_INTERP_CANARY: at the latest tick's)
        const float ca = interp::CameraCanary() ? 1.f : alpha;
        const float cx = static_cast<float>(look->prev_px) + static_cast<float>(look->px - look->prev_px) * ca;
        const float cy = static_cast<float>(look->prev_py) + static_cast<float>(look->py - look->prev_py) * ca;
        interp::Sample("camera3d.x", cx, static_cast<float>(look->prev_px), static_cast<float>(look->px));
        interp::Sample("camera3d.y", cy, static_cast<float>(look->prev_py), static_cast<float>(look->py));
        Draw3D(game, alpha, cx + kCellPx * 0.5f, cy + kCellPx * 0.5f);
        prof::Mark("map3d");
    };
    g.effect = [&] {  // (the event effects' anchor objects: they carry no anime of their own)
        if (!efx_) return;
        FieldLayerGfx lg(*efx_, static_cast<float>(game.view().vw), static_cast<float>(game.view().vh));
        game::fieldefc::DrawEffect(*efx_, lg);
        prof::Mark("effect");
    };
    g.filter = [&] { DrawFilterLive(game); };
    fd::DrawMapField(g, c, zoom);
}

namespace {
// FFD_FADE_CANARY=1 (tests): the drawing before Milestone 129, the new map on its load's tick.
bool FadeCanary() {
    static const bool on = std::getenv("FFD_FADE_CANARY") != nullptr;
    return on;
}
}  // namespace

void FieldScene::Draw(GameCore &game, float alpha) {
    game_ = &game;
    fill_log_.clear();
    if (paused_) alpha = 1.f;  // (no tick runs: what moved or shook stands where the last one left it)
    draw_alpha_ = alpha;
    if (efx_) efx_->draw_alpha = alpha;
    if (!loaded_) {
        DrawError(game);
        return;
    }
    const float full_w = static_cast<float>(game.view().vw), full_h = static_cast<float>(game.view().vh);
    // DrawMainProcess (VERIFIED): the order of a frame.
    struct G final : fd::MainGfx {
        FieldScene &f;
        GameCore &game;
        float w, h, alpha;
        G(FieldScene &s, GameCore &g, float a, float b, float c) : f(s), game(g), w(a), h(b), alpha(c) {}
        // (T118, Milestone 203: under the battle pause no field tick runs -- the frozen map, its charas and its scroll stand where the
        // last tick left them, as the original draws them; interpolated, a chara that had just stepped shook between two places at 60 Hz
        // under the encounter's effect, which keeps its own alpha)
        void DrawMapField(float zoom) override { f.DrawMapFieldLive(game, f.InBattlePause() ? 1.f : alpha, zoom), prof::Mark("map"); }
        // T179 (user 2026-12-24: a dark strip at the right edge as a battle starts on the world map): the original's DrawEncountEffect zooms the map
        // alone (DrawMapField). The port zooms a capture of the frame, and what lies over the map (the mini map, whose rest was the strip, the
        // timer, the name, the windows) was caught in it. FFD_T179_CANARY=1: caught again (block t179 must fail).
        bool MapAlone() const {
            static const bool canary = std::getenv("FFD_T179_CANARY") != nullptr;
            return f.EncountDrawn() && !canary;
        }
        void DrawTimer() override {
            if (!MapAlone()) f.DrawTimerLive(game), prof::Mark("timer");
        }
        void DrawMiniMap() override {
            if (!MapAlone()) f.DrawMiniMap(game), prof::Mark("minimap");
        }
        void DrawMapName() override {
            if (MapAlone()) return;
            f.DrawMapName(game);
            f.DrawButtons(game);
            prof::Mark("name");
        }
        void DrawSentence() override {
            if (!MapAlone()) f.DrawSentence(game), prof::Mark("sentence");
        }
        void DrawMoneyWindow() override {
            if (!MapAlone()) f.DrawMoneyWindow(game);
        }
        bool IsMovePlayerActiveOfTrigger() override { return f.StepDamage(0); }
        bool IsDiseaseDamageEnabled() override { return f.StepDamage(1); }
        bool IsDamagedPoison() override { return f.StepDamage(2); }
        bool IsDamagedFloor() override { return f.StepDamage(3); }
        void FillScreen(int32_t c) override {
            // (T89, Milestone 179: FFD_FLASH_LOG=1 names each drawn frame of the step's flash with its tick -- block t89)
            static const bool log = std::getenv("FFD_FLASH_LOG") != nullptr;
            if (log) std::printf("field: step flash %08x tick %llu\n", static_cast<unsigned>(c), static_cast<unsigned long long>(game.ticks()));
            const float before = f.FillMean();
            render::FillRect(0.f, 0.f, w, h, Rgba(c));
            f.LogFill("step", static_cast<uint32_t>(c), static_cast<float>(static_cast<uint32_t>(c) & 0xff) / 255.f, before);
        }
        bool CheckSyncEventActive() override { return game::fieldev::CheckSyncEventActive(f.events_vm_.VmState()); }
        void DrawMenuButtons() override {
            if (!f.menu_.active()) f.DrawFixedPad(game);
        }
        void DrawFade() override {
            if (f.fx_hold_ > 0 && !FadeCanary()) f.DrawFadeVerified(f.fx_kept_, f.fx_kept_, w, h, 1.f);
            else f.DrawFadeVerified(f.fx_fade_, f.fx_fade_prev_, w, h, alpha);
            if (f.EncountDrawn()) f.DrawEncountEffect(game, alpha);  // (its own scene in the original; T140: SceneDraw's 0x40002 only)
        }
        void DrawMessage() override { f.DrawMessage(game); }
        void DrawMessageSelect() override { f.DrawChoice(game); }
        void KeepFade() override {}  // (the block a map change draws: the port's wipe)
        void SetDepthTest(bool) override {}
    } g(*this, game, full_w, full_h, alpha);
    fd::MainWords w;
    w.mode = chr_.ctl.c18, w.next = chr_.ctl.c20, w.e46c = chr_.ctl.e46c;
    // SceneDraw (VERIFIED, Milestone 107): what the field's main mode shows.
    struct SG final : fieldwin::SceneGfx {
        G &g;
        const fd::MainWords &w;
        float fade_step = 0.f;  // the menu pause's fade between two ticks (B6)
        SG(G &gg, const fd::MainWords &ww) : g(gg), w(ww) {}
        void DrawMainProcess() override { fd::DrawMainProcess(g, w); }
        // A map load's tick (P9, Milestone 129): the original clears the screen and draws the kept fade block alone. Without a fade
        // the port keeps the old map's last picture for it: neither a black frame nor the new map a tick before its fade-in.
        void DrawFade() override {
            if (FadeCanary()) return fd::DrawMainProcess(g, w);
            if (g.f.fx_kept_.w[0] == 0 && g.f.view_kept_.id) render::DrawCapture(g.f.view_kept_, 0.f, 0.f, g.w, g.h, {1.f, 1.f, 1.f, 1.f});
            g.f.DrawFadeVerified(g.f.fx_kept_, g.f.fx_kept_, g.w, g.h, 1.f);
        }
        void DrawEncountEffect(int32_t, int32_t, int32_t, int32_t) override {  // (with DrawFade)
            g.f.encount_scene_ = true;
            fd::DrawMainProcess(g, w);
            g.f.encount_scene_ = false;
        }
        void DrawConnectCertify() override {}  // (DOWNLOAD's dialog: not on PC)
        void FillBlack(int32_t a) override {
            const float v = std::clamp(static_cast<float>(a) + fade_step, 0.f, 255.f);
            render::FillRect(0.f, 0.f, g.w, g.h, {0.f, 0.f, 0.f, v / 255.f});
        }
    } sg(g, w);
    fieldwin::SceneWords sw;
    sw.mode = chr_.ctl.c18, sw.c38 = mode_.c38, sw.c3c = mode_.c3c;
    sw.c40 = mode_.c40, sw.c44 = mode_.c44, sw.c48 = mode_.c48;
    sw.fb90 = encount_blk_.w[1], sw.fb94 = encount_blk_.w[2], sw.fb98 = encount_blk_.w[3], sw.fb9c = encount_blk_.w[4];
    // (P9: a script's menu closes: its own fade may start on the next tick, so the first step of the way back stays black)
    const bool shut = (sw.mode >> 16) == 3 && sw.c38 == 2 && events_vm_.Running() && !FadeCanary();
    if (shut) sg.fade_step = 255.f;
    else if ((sw.mode >> 16) == 3 && sw.c38 != 1) sg.fade_step = (sw.c38 == 0 ? 1.f : -1.f) * alpha * 255.f / 7.f;
    if ((sw.mode >> 16) == 0) sw.mode = 0x20000;  // (--battle's first frame)
    fieldwin::SceneDraw(sg, sw);
    prof::Mark("field");
    battle_.Draw(game, alpha);
    prof::Mark("battle");
    menu_.Draw(game, alpha);
    if (jobs_note_.open()) jobs_note_.Draw(game);  // (T150)
    prof::Mark("menu");
    if ((chr_.ctl.c20 >> 16) == 1 && chr_.ctl.c18 != chr_.ctl.c20 && fx_fade_.w[0] == 0) render::CaptureView(game.window_height(), game.view(), &view_kept_);
    if (paused_) {
        // The frozen field dimmed with a centred PAUSE window (as in battle).
        const render::BitmapFont &font = game.assets().font;
        render::FillRect(0.f, 0.f, full_w, full_h, {0.f, 0.f, 0.f, 0.45f});
        const std::string text = "PAUSE";  // (in every language: user 2026-12-22, "don't translate pause")
        // PARITY: ENHANCEMENT (M155, TEXT ROOM AND ONE FONT) the one font size (2 layout px a font px, as the banner); the box holds the
        // capitals (7 rows) and the shadow with 6 i-mode px at the sides and 3 above / below inside its 3-px frame.
        const float tw = static_cast<float>(render::BitmapFont::TextWidth(text, 2));
        const float cx = std::floor(full_w * 0.5f), cy = std::floor(full_h * 0.5f);
        const imode::FrameScreen screen("pause");
        const float bw = tw + 2.f + 2.f * 22.f, bh = 16.f + 2.f * 12.f + 4.f;
        imode::DrawBox(game, std::floor(cx - bw * 0.5f), std::floor(cy - bh * 0.5f), bw, bh);  // (M153: i-mode's box)
        // (T109, M182: 14 = the INK level: "PAUSE"'s capitals and shadow 4 / 4 i-mode px inside the frame -- was 12 (T39's cell rule, the
        //  capitals 1 i-mode px high: the user's photo t109_pause_box.jpg); FFD_TEXTROOM_CANARY=level: 12 again -> text_room's "level" fails)
        const float ty = textroom::Canary("level") || render::langfont::Tall() ? 12.f : 14.f;  // (the full-height fonts sit 1 i-mode px lower)
        font.Draw(text, std::floor(cx - bw * 0.5f) + 22.f, std::floor(cy - bh * 0.5f) + ty, 2, kWhite, kShadow);
    }
}

}  // namespace ffd::game
