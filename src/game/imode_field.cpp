// imode_field.cpp -- see imode_field.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: ENHANCEMENT the i-mode pictures of the verified field animes

#include "game/imode_field.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "fs/raw_resource.h"
#include "platform/platform.h"
#include "render/gles1_renderer.h"
#include "render/icp_image.h"

namespace ffd::game::iart {

namespace {
#include "game/imode_field_table.inc"

FieldCount g_count;

// The test canaries (FFD_ART_CANARY): "field-frame" = the anime's first drawing only, "field-place" = every part 2 i-mode pixels to the right.
bool Canary(const char *what) {
    static const char *const c = std::getenv("FFD_ART_CANARY");
    return c && !std::strcmp(c, what);
}

// A picture in another palette than i-mode's files have: each colour moves as Android's nearest colour does between its two pictures.
void Recolour(std::vector<uint8_t> *px, const std::vector<uint8_t> &from, const std::vector<uint8_t> &to) {
    std::vector<std::array<int, 6>> pairs;
    for (size_t i = 0; i + 3 < std::min(from.size(), to.size()); i += 4) {
        if (from[i + 3] < 128 || to[i + 3] < 128) continue;
        const std::array<int, 6> p{from[i], from[i + 1], from[i + 2], to[i], to[i + 1], to[i + 2]};
        if (std::find(pairs.begin(), pairs.end(), p) == pairs.end()) pairs.push_back(p);
    }
    for (size_t i = 0; i + 3 < px->size() && !pairs.empty(); i += 4) {
        uint8_t *c = px->data() + i;
        const auto far = [&](const std::array<int, 6> &p) {
            return (p[0] - c[0]) * (p[0] - c[0]) + (p[1] - c[1]) * (p[1] - c[1]) + (p[2] - c[2]) * (p[2] - c[2]);
        };
        const std::array<int, 6> &n = *std::min_element(pairs.begin(), pairs.end(), [&](const auto &a, const auto &b) { return far(a) < far(b); });
        for (size_t k = 0; k < 3; ++k) c[k] = static_cast<uint8_t>(std::clamp(c[k] + n[3 + k] - n[k], 0, 255));
    }
}

bool ReadPicture(const std::string &path, std::vector<uint8_t> *rgba, int *w, int *h) {
    std::vector<uint8_t> b;
    std::string why;
    return fs::ReadWholeFile(path, &b) && render::DecodeTextureRgba(b.data(), b.size(), rgba, w, h, &why);
}
}  // namespace

const FieldSheet *FindFieldSheet(int image, int palette) {
    for (const FieldSheet &s : kFieldSheets)
        if (s.image == image && (s.palette < 0 || s.palette == palette)) return &s;
    return nullptr;
}

bool LoadFieldSheet(const GameAssets &a, int image, int palette, int android_w, int android_h, LoadedTexture *out, std::string *why) {
    const FieldSheet *const s = FindFieldSheet(image, palette);
    if (!s) return false;
    for (const std::string &path : CharaCandidates(a, image, s->from >= 0 ? s->from : palette)) {
        std::vector<uint8_t> px;
        int w = 0, h = 0;
        if (!platform::FileExists(path) || !ReadPicture(path, &px, &w, &h) || w != s->w || h != s->h) continue;
        if (s->recolour) {
            std::vector<uint8_t> b[2], c[2];
            int cw = 0, ch = 0;
            for (int i = 0; i < 2; ++i) {
                const std::string n = "fldchr" + std::to_string(image) + "_" + std::to_string(i ? palette : s->from) + ".dat";
                if (!a.obb || !a.obb->Read(n, &b[i]) || !render::DecodeTextureRgba(b[i].data(), b[i].size(), &c[i], &cw, &ch, why)) return false;
            }
            Recolour(&px, c[0], c[1]);
        }
        if (s->grey) {
            const size_t n = px.size();
            px.resize(2 * n);
            for (size_t i = 0; i < n; i += 4) {
                const int v = (30 * px[i] + 59 * px[i + 1] + 11 * px[i + 2]) / 100;
                px[n + i] = px[n + i + 1] = px[n + i + 2] = static_cast<uint8_t>(v);
                px[n + i + 3] = px[i + 3];
            }
            h *= 2;
        }
        if (!render::UploadRgba(px.data(), w, h, &out->tex)) return false;
        out->kind = OverrideKind::Imode;
        out->layout = ArtLayout::Field;
        out->sheet = image;
        out->source = path;
        out->draw_scale = 2;
        out->logic_w = android_w, out->logic_h = android_h;
        return true;
    }
    *why = "no i-mode sheet of " + std::to_string(s->w) + " x " + std::to_string(s->h);
    return false;
}

const FieldPart *FieldFrame(int image, int block, int anime, int time, int *count) {
    *count = 0;
    for (const FieldAnime &e : kFieldAnimes) {
        if (e.image != image || e.block != block || e.anime != anime) continue;
        int t = std::max(0, time);
        if (e.loop > 0 && t >= e.start) t = e.start + (t - e.start) % e.loop;
        int i = 0;
        while (i + 1 < e.count && t >= kFieldSteps[e.first + i].until) ++i;
        if (Canary("field-frame")) i = 0;
        const FieldStep &s = kFieldSteps[e.first + i];
        ++g_count.frames, g_count.parts += s.count;
        *count = s.count;
        return &kFieldParts[s.first];
    }
    ++g_count.missing;
    return nullptr;
}

Quad FieldQuad(const LoadedTexture &t, const FieldPart &p, const Affine &m) {
    const float s[4] = {static_cast<float>(p.sx), static_cast<float>(p.sy), static_cast<float>(p.sw), static_cast<float>(p.sh)};
    const float w = 2.f * (p.flip & 4 ? s[3] : s[2]), h = 2.f * (p.flip & 4 ? s[2] : s[3]);
    const float x = static_cast<float>(p.x) + (Canary("field-place") ? 2.f : 0.f);
    return MakeQuad(t.tex, s, 2.f * x, 2.f * static_cast<float>(p.y), w, h, p.flip, m, static_cast<float>(p.alpha) / 255.f);
}

const FieldCount &FieldDrawn() { return g_count; }

bool PoseOf(const LoadedTexture &t, int pose, int cell[4]) {
    for (const PoseCell &p : kPoses)
        if (p.kind == t.sheet && p.pose == pose) {
            cell[0] = p.x, cell[1] = p.y, cell[2] = p.w, cell[3] = p.h;
            return true;
        }
    return false;
}

int DrawSky(const LoadedTexture &sky, const LoadedTexture &clouds, const render::TexColors tint[2], int x, int y, int k, float vw, float bottom, float end) {
    constexpr int kW = 240, kH = 160;  // the back picture: the strips' grid
    const float left = std::floor(vw * 0.5f) - static_cast<float>(kW), unmoved = std::floor(bottom) - 2.f * static_cast<float>(kH);
    static const bool no_clouds = std::getenv("FFD_SKY_EMPTY") != nullptr;  // (tests: the empty sky, for check_sky.py)
    const float top = unmoved + 2.f * std::clamp(std::floor(-unmoved * 0.5f), 0.f, static_cast<float>(kSkyDown));
    const float last = top + 2.f * static_cast<float>(kH);
    const auto mod = [](int a, int n) { return (a % n + n) % n; };
    int drawn = 0;
    const auto put = [&](const LoadedTexture &t, const FieldPart &p, float px, float py) {
        const Quad q = FieldQuad(t, p, {1.f, 0.f, px, 0.f, 1.f, py});
        if (std::max(q.xy[2], q.xy[0]) <= 0.f || std::min(q.xy[2], q.xy[0]) >= vw || q.xy[5] <= 0.f || q.xy[1] >= end) return;
        render::DrawTexturedQuadXY(t.tex, q.xy, q.uv, {1.f, 1.f, 1.f, q.alpha});
        ++drawn;
    };
    const int c0 = -static_cast<int>(std::ceil(left / (2.f * kW))), c1 = static_cast<int>(std::ceil((vw - left) / (2.f * kW)));
    const int layers = static_cast<int>(sizeof kSkyLayers / sizeof kSkyLayers[0]);
    int step = k * layers;
    // One row of the picture over the view's width, its first or last going on past it.
    const float tu = static_cast<float>(sky.tex.tex_w), tv = static_cast<float>(sky.tex.tex_h);
    const auto row_on = [&](int row, float y0, float y1) {
        for (int c = c0; c <= c1; ++c) {
            const float x0 = left + 2.f * static_cast<float>(c * kW), x1 = x0 + 2.f * static_cast<float>(kW);
            const float u = static_cast<float>(kW) / tu, v0 = static_cast<float>(row) / tv, v1 = static_cast<float>(row + 1) / tv;
            const float xy[8] = {x0, y0, x1, y0, x0, y1, x1, y1}, uv[8] = {0.f, v0, u, v0, 0.f, v1, u, v1};
            render::DrawTexturedQuadXY(sky.tex, xy, uv, {});
            ++drawn;
        }
    };
    for (int l = 0; l < (no_clouds ? 1 : layers); ++l, step /= 2) {
        const FieldStep &s = kSkyLayers[l];
        render::SetTexColors(tint[l ? 1 : 0]);
        for (int c = l ? c0 - 1 : c0; c <= c1; ++c) {
            const float px = left + 2.f * static_cast<float>(c * kW - (l && step ? mod(x / 2 / step, kW) : 0));
            for (int r = l ? -1 : 0; r < (l ? 2 : 1); ++r) {  // (i-mode repeats the strips down to its screen's end)
                const float py = top + 2.f * static_cast<float>(r * kH + (l && step ? mod(y / 2 / (2 * step), kH) : 0));
                for (int i = 0; i < s.count; ++i) put(l ? clouds : sky, kFieldParts[s.first + i], px, py);
            }
        }
        if (!l && top > 0.f) row_on(0, 0.f, top);          // (a view taller than i-mode's)
        if (!l && last < end) row_on(kH - 1, last, end);
    }
    render::SetTexColors({});
    return drawn;
}

void DrawSkyHaze(float vw, float from, float to, const render::Color &fog) {
    constexpr int kSteps = 32;
    float y0 = render::RoundPx(from);
    render::Color c0 = fog;
    c0.a = 0.f;
    for (int i = 1; i <= kSteps; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(kSteps), y1 = render::RoundPx(from + (to - from) * t);
        render::Color c1 = fog;
        c1.a = t * t * (3.f - 2.f * t);
        const render::GradientTag tag("sky");
        if (y1 > y0) render::FillGradient(0.f, y0, vw, y1 - y0, c0, c1);
        y0 = y1, c0 = c1;
    }
}

bool FieldProbe(const GameAssets &a, const std::string &out) {
    std::FILE *const f = std::fopen(out.c_str(), "w");
    if (!f) return false;
    bool ok = true;
    for (const FieldAnime &e : kFieldAnimes) {
        for (int pal = 0; pal < 8; ++pal) {
            const std::string name = "fldchr" + std::to_string(e.image) + "_" + std::to_string(pal) + ".dat";
            if (!FindFieldSheet(e.image, pal) || !a.obb->Find(name)) continue;
            LoadedTexture t;
            std::string why;
            if (!LoadTextureWithOverride(a, name, &t, &why) || t.layout != ArtLayout::Field) {
                std::fprintf(stderr, "field probe: %s: %s\n", name.c_str(), why.c_str());
                ok = false;
                continue;
            }
            const int last = e.loop > 0 ? e.start + 2 * e.loop : kFieldSteps[e.first + e.count - 1].until + 3;
            for (int tick = 0; tick < last; ++tick) {
                int n = 0;
                const FieldPart *const p = FieldFrame(e.image, e.block, e.anime, tick, &n);
                std::fprintf(f, "%s %s %d %d %d :", name.c_str(), t.source.substr(t.source.rfind('/') + 1).c_str(), e.block, e.anime, tick);
                for (int i = 0; i < n; ++i) {
                    const Quad q = FieldQuad(t, p[i], Affine{});
                    for (int k = 0; k < 8; k += 2)
                        std::fprintf(f, " %g,%g,%g,%g", static_cast<double>(q.uv[k] * static_cast<float>(t.tex.tex_w)), static_cast<double>(q.uv[k + 1] * static_cast<float>(t.tex.tex_h)),
                                     static_cast<double>(q.xy[k]), static_cast<double>(q.xy[k + 1]));
                    std::fprintf(f, " %.3f ;", static_cast<double>(q.alpha));
                }
                std::fprintf(f, "\n");
            }
            render::DestroyTexture(&t.tex);
        }
    }
    return std::fclose(f) == 0 && ok;
}

}  // namespace ffd::game::iart
