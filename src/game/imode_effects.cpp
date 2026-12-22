// imode_effects.cpp -- see imode_effects.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: ENHANCEMENT the i-mode pictures of the verified effect draws

#include "game/imode_effects.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "fs/raw_resource.h"
#include "game/imode_battle.h"
#include "platform/platform.h"
#include "render/icp_image.h"

namespace ffd::game::iart {
namespace {

struct ESheet {
    const char *file;
    int16_t number;
};
struct EPiece {
    int16_t sx, sy, sw, sh;
    float x, y;
    int16_t flip, alpha;
    int32_t rgb;
};
struct Frame {
    int16_t first, count;
};
struct ECell {
    int16_t image, u, v, w, h, sheet;
    float spot_x, spot_y;
    int16_t wide, mode, turn, first, frames;
};
enum Mode : int16_t { kFree, kTime, kSize, kTile };
#include "game/imode_effect_table.inc"

// FFD_ART_CANARY: "effect-cell" = the next frame of every drawing, "effect-colour" = always the first palette, "effect-size" = zoomed into
// Android's width.
bool Canary(const char *what) {
    static const char *const c = std::getenv("FFD_ART_CANARY");
    return c && !std::strcmp(c, what);
}

// The hue of a picture: the mean of its opaque pixels, the coloured ones counted by how coloured they are; the strongest part 1.
struct HueSum {
    double sum[3] = {0, 0, 0}, colour = 0, all = 0;
    void Add(const uint8_t *p) {
        const double s = std::max({p[0], p[1], p[2]}) - std::min({p[0], p[1], p[2]}), w = p[3] * s;
        for (int k = 0; k < 3; ++k) sum[k] += w * p[k];
        colour += w / 255.0;
        all += p[3];
    }
    // (a picture in greys counts as white: a few stray coloured pixels do not matter)
    void Get(float out[3]) const {
        const double top = std::max({sum[0], sum[1], sum[2]});
        const bool grey = all <= 0 || colour / all < 0.06 || top <= 0;
        for (int k = 0; k < 3; ++k) out[k] = grey ? 1.f : static_cast<float>(sum[k] / top);
    }
};

bool ReadPng(const std::string &path, std::vector<uint8_t> *rgba, int *w, int *h) {
    std::vector<uint8_t> bytes;
    std::string why;
    return platform::FileExists(path) && fs::ReadWholeFile(path, &bytes) && render::DecodeTextureRgba(bytes.data(), bytes.size(), rgba, w, h, &why);
}

constexpr const char *kChapters[] = {"Postgame", "Chapter_5", "Chapter_4", "Chapter_3", "Chapter_1"};  // the newest build first

bool LoadSheet(const GameAssets &a, int index, EffectArt::Sheet *s, std::vector<std::vector<uint8_t>> *pixels) {
    const ESheet &e = kESheets[index];
    s->index = index;
    std::vector<uint8_t> rgba;
    int w = 0, h = 0;
    const bool ship = e.number < 0;  // (the field's airship: one genuine sheet, coloured like a genuine effect sheet)
    s->own = !*e.file || ship;
    if (*e.file) {
        EffectArt::Colours c;
        const std::string path = a.assets_root + e.file;
        if (!ReadPng(path, &rgba, &w, &h) || !render::UploadRgba(rgba.data(), w, h, &c.tex)) return false;
        s->file = path;
        s->colours.push_back(c);
        pixels->push_back(rgba);
    }
    for (int p = 0; p < 16 && !*e.file; ++p)
        for (const char *chapter : kChapters) {
            char name[64];
            std::snprintf(name, sizeof name, "/g2_%03d_%02d.png", e.number, p);
            const std::string path = a.imode_extract_dir + "sprites/battle_effects/" + chapter + name;
            std::vector<uint8_t> px;
            EffectArt::Colours c;
            if (!ReadPng(path, &px, &w, &h)) continue;
            if (!render::UploadRgba(px.data(), w, h, &c.tex)) return false;
            c.palette = p;
            if (s->colours.empty()) rgba = px, s->file = path;
            s->colours.push_back(c);
            pixels->push_back(std::move(px));
            break;
        }
    if (s->colours.empty()) return false;
    if (!s->own) return true;
    for (size_t i = 0; i + 3 < rgba.size(); i += 4) {
        const uint8_t v = std::max({rgba[i], rgba[i + 1], rgba[i + 2]});
        rgba[i] = rgba[i + 1] = rgba[i + 2] = v;
    }
    int gw = 0, gh = 0;
    gw = s->colours[0].tex.width, gh = s->colours[0].tex.height;
    return render::UploadRgba(rgba.data(), gw, gh, &s->grey);
}

// The colour the verified draw gives a white texel of Android's picture's hue (BindTexture @ 0x3723ac: the draw's, the variant's).
void Asked(const EffectArt::Hue3 &android, const Call &c, float out[3]) {
    for (int k = 0; k < 3; ++k) {
        float v = android.c[k] * c.tint[k];
        if (c.env && c.env_mode == 1) v = v * (1.f - c.env[3]) + c.env[k] * c.env[3];
        if (c.env && c.env_mode == 2) v += c.env[k] * c.env[3];
        if (c.env && c.env_mode) v += c.env[4 + k];
        out[k] = std::clamp(v, 0.f, 1.f);
    }
}

}  // namespace

EffectArt::~EffectArt() {
    for (Sheet &s : sheets) {
        for (Colours &c : s.colours) render::DestroyTexture(&c.tex);
        if (s.own) render::DestroyTexture(&s.grey);
    }
    if (white.id) render::DestroyTexture(&white);
}

const EffectArt::Sheet *EffectArt::Find(int index) const {
    for (const Sheet &s : sheets)
        if (s.index == index) return &s;
    return nullptr;
}

std::string EffectArt::Name(const render::Texture *t) const {
    if (t == &white) return "plain#-2";
    for (const Sheet &s : sheets) {
        const std::string stem = s.file.substr(s.file.rfind('/') + 1);
        if (t == &s.grey) return stem + "#-1";
        for (const Colours &c : s.colours)
            if (t == &c.tex) return stem + "#" + std::to_string(c.palette);
    }
    return "";
}

bool HalfEffect(const GameAssets &a, int n, std::string *path) {
    if (std::find(std::begin(kEHalf), std::end(kEHalf), n) == std::end(kEHalf)) return false;
    *path = a.assets_root + "imode_effects/efcimg2_" + std::to_string(n) + "_0.png";
    return platform::FileExists(*path);
}

std::shared_ptr<EffectArt> LoadEffectArt(const GameAssets &a, int n, const std::vector<uint8_t> &android_rgba, int android_w, std::string *error) {
    std::shared_ptr<EffectArt> art;
    std::map<int, std::vector<std::vector<uint8_t>>> pixels;  // sheet -> per palette
    for (int row = 0; row < static_cast<int>(std::size(kECells)); ++row) {
        const ECell &e = kECells[row];
        if (e.image != n) continue;
        if (!art) {
            art = std::make_shared<EffectArt>();
            art->number = n;
            const uint8_t white[16] = {255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255};
            if (!render::UploadRgba(white, 2, 2, &art->white)) return nullptr;
        }
        if (e.sheet < 0) continue;
        if (!art->Find(e.sheet)) {
            art->sheets.emplace_back();
            if (!LoadSheet(a, e.sheet, &art->sheets.back(), &pixels[e.sheet])) {
                *error = "no sheet g2_" + std::to_string(kESheets[e.sheet].number) + " " + kESheets[e.sheet].file;
                return nullptr;
            }
        }
        HueSum own;
        for (int y = e.v; y < e.v + e.h; ++y)
            for (int x = e.u; x < e.u + e.w && x < android_w; ++x) {
                const size_t at = (static_cast<size_t>(y) * static_cast<size_t>(android_w) + static_cast<size_t>(x)) * 4;
                if (at + 3 < android_rgba.size()) own.Add(&android_rgba[at]);
            }
        own.Get(art->android[row].c);
        const EffectArt::Sheet &s = *art->Find(e.sheet);
        for (size_t p = 0; p < s.colours.size(); ++p) {
            const size_t width = static_cast<size_t>(s.colours[p].tex.width);
            const std::vector<uint8_t> &px = pixels[e.sheet][p];
            HueSum sum;
            for (int f = 0; f < e.frames; ++f)
                for (int k = 0; k < kEFrames[e.first + f].count; ++k) {
                    const EPiece &q = kEPieces[kEFrames[e.first + f].first + k];
                    for (int y = q.sy; y < q.sy + q.sh && q.rgb < 0; ++y)
                        for (int x = q.sx; x < q.sx + q.sw; ++x) {
                            const size_t at = (static_cast<size_t>(y) * width + static_cast<size_t>(x)) * 4;
                            if (at + 3 < px.size()) sum.Add(&px[at]);
                        }
                }
            EffectArt::Hue3 hue;
            sum.Get(hue.c);
            art->hues[row].push_back(hue);
        }
    }
    return art;
}

bool PlaceEffect(const EffectArt &art, const Call &c, const Affine &m, std::vector<Quad> *out, bool *android) {
    *android = false;
    const ECell *e = nullptr;
    for (const ECell &k : kECells)
        if (k.image == art.number && std::fabs(c.u - k.u) < 1.f && std::fabs(c.v - k.v) < 1.f && std::fabs(c.uw - k.w) < 1.5f && std::fabs(c.vh - k.h) < 1.5f) {
            e = &k;
            break;
        }
    if (!e) return false;
    *android = e->sheet == -1;
    if (e->sheet < 0) return true;
    const EffectArt::Sheet *s = art.Find(e->sheet);
    if (!s) return false;

    // The colours: a sheet made in Android's colours takes the verified colour as Android's does. A genuine one is shown in the one of its
    // own palettes whose hue is the asked one's; without such a palette its drawing takes the asked hue.
    const std::vector<EffectArt::Hue3> &hues = art.hues.at(static_cast<int>(e - kECells));
    size_t chosen = 0;
    const EffectArt::Colours *pal = &s->colours[0];
    const render::Texture *tex = &pal->tex;
    float paint[3] = {1.f, 1.f, 1.f};
    bool painted = false;
    if (s->own) {
        float ask[3];
        Asked(art.android.at(static_cast<int>(e - kECells)), c, ask);
        const float top = std::max({ask[0], ask[1], ask[2]});
        float best = 1e9f;
        for (size_t p = 0; p < s->colours.size(); ++p) {
            float d = 0.f;
            for (int k = 0; k < 3; ++k) {
                const float x = (top > 0.f ? ask[k] / top : 1.f) - hues[p].c[k];
                d += x * x;
            }
            if (d < best) best = d, chosen = p, pal = &s->colours[p];
        }
        painted = true;
        if (Canary("effect-colour")) pal = &s->colours[0], chosen = 0, best = 0.f;
        if (best < 0.4f * 0.4f) {
            tex = &pal->tex;
            paint[0] = paint[1] = paint[2] = top;
        } else {
            tex = &s->grey;
            std::copy(ask, ask + 3, paint);
        }
    }

    const float kx = c.w / c.uw, ky = c.h / c.vh;
    float px = e->spot_x * kx, py = e->spot_y * ky;
    if (c.flip & 1) px = c.w - px;
    if (c.flip & 2) py = c.h - py;
    const float lx = c.x + px, ly = c.y + py;
    // (i-mode pixels from the spot, the drawing's own turn first, then the call's flip and the verified matrix)
    const float sx = (c.flip & 1 ? -2.f : 2.f) * kx, sy = (c.flip & 2 ? -2.f : 2.f) * ky, t = static_cast<float>(e->turn) * 0.0174532925f;
    const float cs = std::cos(t), sn = std::sin(t);
    Affine w{m.a * sx * cs + m.b * sy * sn, -m.a * sx * sn + m.b * sy * cs, m.a * lx + m.b * ly + m.c,
             m.d * sx * cs + m.e * sy * sn, -m.d * sx * sn + m.e * sy * cs, m.d * lx + m.e * ly + m.f};
    int frame = 0;
    const auto extent = [&](int f, float *lo, float *hi) {
        const Frame &fr = kEFrames[e->first + f];
        *lo = 1e9f, *hi = -1e9f;
        for (int k = 0; k < fr.count; ++k) {
            const EPiece &p = kEPieces[fr.first + k];
            *lo = std::min(*lo, p.x), *hi = std::max(*hi, p.x + static_cast<float>(p.flip & 4 ? p.sh : p.sw));
        }
    };
    if (e->mode == kTime) frame = std::max(0, c.tick) / 2 % e->frames;
    if (e->mode == kSize) {
        const float zoom = std::hypot(m.a, m.d) * kx, want = static_cast<float>(e->wide) * zoom;
        float best = 1e9f, got = 1.f;
        for (int f = 0; f < e->frames; ++f) {
            float lo, hi;
            extent(f, &lo, &hi);
            const float off = std::fabs(2.f * (hi - lo) - want);
            if (off < best) best = off, frame = f, got = 2.f * (hi - lo);
        }
        // one i-mode pixel 2 x 2; only past the largest drawing it grows with the draw
        const float k = want > 1.2f * got && zoom > 0.f ? want / got / zoom : zoom > 0.f ? 1.f / zoom : 0.f;
        w.a *= k, w.b *= k, w.d *= k, w.e *= k;
    }
    if (Canary("effect-cell")) frame = (frame + 1) % e->frames;
    if (Canary("effect-size")) {
        float lo, hi;
        extent(frame, &lo, &hi);
        const float k = static_cast<float>(e->wide) / std::max(1.f, 2.f * (hi - lo));
        w.a *= k, w.b *= k, w.d *= k, w.e *= k;
    }
    const Frame &fr = kEFrames[e->first + frame];
    const auto piece = [&](const EPiece &p, const Affine &at) {
        const bool plain = p.rgb >= 0;
        const render::Texture *from = plain ? &art.white : tex;
        const float s4[4] = {plain ? 0.f : static_cast<float>(p.sx), plain ? 0.f : static_cast<float>(p.sy), plain ? 2.f : static_cast<float>(p.sw),
                             plain ? 2.f : static_cast<float>(p.sh)};
        Quad q = MakeQuad(*from, s4, p.x, p.y, static_cast<float>(p.flip & 4 ? p.sh : p.sw), static_cast<float>(p.flip & 4 ? p.sw : p.sh), p.flip, at,
                          static_cast<float>(p.alpha) / 255.f);
        q.tex = from;
        q.painted = painted || plain;
        std::copy(paint, paint + 3, q.paint);
        if (plain) {  // a rectangle's colour: its own with the first palette, else its brightness in the palette's hue
            const float rgb[3] = {static_cast<float>(p.rgb >> 16 & 255) / 255.f, static_cast<float>(p.rgb >> 8 & 255) / 255.f, static_cast<float>(p.rgb & 255) / 255.f};
            const float v = std::max({rgb[0], rgb[1], rgb[2]});
            const bool first = s->own && pal == &s->colours[0] && tex == &pal->tex, grey = tex == &s->grey;
            for (int k = 0; k < 3; ++k) q.paint[k] *= first ? rgb[k] : grey ? v : v * hues[chosen].c[k];
        }
        out->push_back(q);
    };
    if (e->mode == kTile) {  // copies side by side from the rectangle's left end to its right, each 2 x 2 on the screen across
        float lo, hi;
        extent(frame, &lo, &hi);
        const float across = std::hypot(m.a, m.d) * std::fabs(kx), one = hi - lo, all = across > 0.f ? static_cast<float>(e->w) * across * 0.5f : 0.f;
        w.a /= across > 0.f ? across : 1.f, w.d /= across > 0.f ? across : 1.f;
        for (float at = -0.5f * all; one > 0.f && at < 0.5f * all; at += one) {
            const float shift = at - lo;
            const Affine v{w.a, w.b, w.c + w.a * shift, w.d, w.e, w.f + w.d * shift};
            for (int k = 0; k < fr.count; ++k) {  // (nothing past the rectangle's right end: whole columns of the last copy stay out)
                EPiece p = kEPieces[fr.first + k];
                const int room = static_cast<int>(std::ceil(0.5f * all - shift - p.x));
                if (room <= 0) continue;
                if (room < p.sw && !(p.flip & 5)) p.sw = static_cast<int16_t>(room);
                piece(p, v);
            }
        }
        return true;
    }
    for (int k = 0; k < fr.count; ++k) piece(kEPieces[fr.first + k], w);
    return true;
}

}  // namespace ffd::game::iart
