// lang_font.cpp -- see lang_font.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: PLATFORM the other languages' text rendering (Android: MtxFont over Java Paint)

#include "render/lang_font.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <vector>

namespace ffd::render::langfont {

namespace {

// PARITY: ENHANCEMENT test switch
bool Canary(const char *name) {
    static const char *c = std::getenv("FFD_LANG_CANARY");
    return c && !std::strcmp(c, name);
}

const Glyph kFr[] = {
#include "render/lang_font_fr.inc"
};
const Glyph kEs[] = {
#include "render/lang_font_es.inc"
};
const Glyph kJa[] = {
#include "render/lang_font_ja.inc"
};
const Glyph kZhs[] = {
#include "render/lang_font_zhs.inc"
};
const Glyph kZht[] = {
#include "render/lang_font_zht.inc"
};
const Glyph kKo[] = {
#include "render/lang_font_ko.inc"
};

struct Font {
    const Glyph *glyph;
    size_t count;
    Texture atlas;
};
// (French and Spanish first: a letter English lacks is looked for in order, and French's stand on the English font's line)
Font g_fonts[] = {{kFr, std::size(kFr), {}}, {kEs, std::size(kEs), {}}, {kJa, std::size(kJa), {}}, {kZhs, std::size(kZhs), {}}, {kZht, std::size(kZht), {}}, {kKo, std::size(kKo), {}}};
constexpr int kFrench = 0, kSpanish = 1;
constexpr int kOfLanguage[7] = {2, -1, kFrench, 3, 4, 5, kSpanish};  // fs::Language -> g_fonts (-1: the English font)
int g_font = -1;

// The atlas: 12 x 12 texels a glyph (10 + 2 blank, so no texel of a neighbour is ever sampled), 85 columns.
constexpr int kStride = 12, kCols = 85, kAtlasW = 1024;

// PARITY: PLATFORM the atlas, made at the font's first use (it needs the GL context)
bool Upload(Font *f) {
    if (f->atlas.id) return true;
    const int lines = (static_cast<int>(f->count) + kCols - 1) / kCols;
    int h = 64;
    while (h < lines * kStride) h *= 2;
    std::vector<uint8_t> rgba(static_cast<size_t>(kAtlasW) * static_cast<size_t>(h) * 4, 0);
    for (size_t i = 0; i < f->count; ++i) {
        const int ox = static_cast<int>(i) % kCols * kStride, oy = static_cast<int>(i) / kCols * kStride;
        for (int r = 0; r < 10; ++r)
            for (int c = 0; c < 10; ++c)
                if (f->glyph[i].rows[r] >> c & 1) std::memset(&rgba[(static_cast<size_t>(oy + r) * kAtlasW + static_cast<size_t>(ox + c)) * 4], 0xff, 4);
    }
    return UploadRgba(rgba.data(), kAtlasW, h, &f->atlas);
}

// PARITY: PLATFORM lookup in one font (sorted by character)
const Glyph *In(const Font &f, uint32_t code) {
    const Glyph *end = f.glyph + f.count, *g = std::lower_bound(f.glyph, end, code, [](const Glyph &a, uint32_t c) { return a.code < c; });
    return g != end && g->code == code ? g : nullptr;
}

}  // namespace

// PARITY: PLATFORM the language's font
void SetLanguage(int language) { g_font = language >= 0 && language < 7 ? kOfLanguage[language] : -1; }
// PARITY: PLATFORM accessor
bool Active() { return g_font >= 0; }
// PARITY: PLATFORM accessor
bool Tall() { return g_font > kSpanish; }

// PARITY: PLATFORM glyph lookup (tests: FFD_LANG_CANARY=glyph, the hiragana "no" / the e acute taken out -> "text check: no glyph"; =wide,
// the katakana long mark / the e acute 90 px wide -> TEXT ROOM: both must fail; Milestone 223: Chinese "de", Korean "i" for both)
const Glyph *Find(uint32_t code, bool any) {
    const bool common = code == 0xe9 || code == 0x7684 || code == 0xc774;
    if ((code == 0x306e || common) && Canary("glyph")) return nullptr;
    if ((code == 0x30fc || common) && Canary("wide")) {
        static const Glyph wide{0x30fc, 90, {0, 0, 0, 0, 0x3ff, 0, 0, 0, 0, 0}};
        return &wide;
    }
    if (g_font >= 0)
        if (const Glyph *g = In(g_fonts[g_font], code)) return g;
    if (any)
        for (const Font &f : g_fonts)
            if (const Glyph *g = In(f, code)) return g;
    return nullptr;
}

// PARITY: PLATFORM glyph drawing
void Draw(const Glyph &g, float x, float y, int scale, const Color &color) {
    for (Font &f : g_fonts) {
        if (&g < f.glyph || &g >= f.glyph + f.count) continue;
        if (!Upload(&f)) return;
        const int i = static_cast<int>(&g - f.glyph);
        DrawSpriteRegion(f.atlas, {i % kCols * kStride, i / kCols * kStride, 10, 10}, x, y, static_cast<float>(scale), false, color);
        return;
    }
}

// PARITY: PLATFORM the atlases' end
void Shutdown() {
    for (Font &f : g_fonts) DestroyTexture(&f.atlas);
}

}  // namespace ffd::render::langfont
