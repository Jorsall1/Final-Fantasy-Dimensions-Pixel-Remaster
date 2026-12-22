// bitmap_font.cpp -- see bitmap_font.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: PLATFORM text rendering (Android: MtxFont over Java Paint)

#include "render/bitmap_font.h"
#include "render/lang_font.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <set>
#include <string>
#include <vector>

namespace ffd::render {

namespace {

unsigned g_cursor_glyphs = 0;
bool g_count_cursors = true;
BitmapFont::DrawHook g_draw_hook = nullptr;
BitmapFont::DrawHook g_check_hook = nullptr;
BitmapFont::DrawHook g_crawl_hook = nullptr;

constexpr int kFirst = 32;
constexpr int kLast = 126;
constexpr int kAscii = kLast - kFirst + 1;  // 95
constexpr int kGlyphs = kAscii + 3;        // (c), Omega, the note: signs of the English texts (the staff roll, Omega Weapon)
constexpr int kAtlasCols = 16;
constexpr int kRows = 7;
constexpr int kCols = 5;
// Atlas cells are padded so no glyph's texels sit next to another's: at a
// non-integer window scale GL_NEAREST can sample one texel past the source
// rect, which used to pull the top row of '0' (the cell below ' ') into
// every space and show it as an underscore after each word.
constexpr int kPad = 2;
constexpr int kStrideW = BitmapFont::kCellW + kPad;
constexpr int kStrideH = BitmapFont::kCellH + kPad;
constexpr int kDescRows = 9;  // descender glyphs: 7 rows + 2 below the baseline

// Glyphs with descenders (replace the 7-row forms above).
struct Descender {
    char ch;
    const char *rows;  // 9 rows of 5
};
constexpr Descender kDescenders[] = {
    {'g', "..... ..... .#### #...# #...# #...# .#### ....# .###."},
    {'j', "...#. ..... ..##. ...#. ...#. ...#. ...#. #..#. .##.."},
    {'p', "..... ..... ####. #...# #...# #...# ####. #.... #...."},
    {'q', "..... ..... .#### #...# #...# #...# .#### ....# ....#"},
    {'y', "..... ..... #...# #...# #...# #...# .#### ....# .###."},
    {',', "..... ..... ..... ..... ..... .##.. .##.. ..#.. .#..."},
    {';', "..... ..... .##.. .##.. ..... .##.. .##.. ..#.. .#..."},
};

// One glyph per entry, ASCII 32..126 in order: 7 rows of 5 columns,
// '#' = set. Rows are separated by spaces.
constexpr const char *kGlyphRows[kGlyphs] = {
    "..... ..... ..... ..... ..... ..... .....",  // ' '
    "..#.. ..#.. ..#.. ..#.. ..#.. ..... ..#..",  // !
    ".#.#. .#.#. ..... ..... ..... ..... .....",  // "
    ".#.#. .#.#. ##### .#.#. ##### .#.#. .#.#.",  // #
    "..#.. .#### #.#.. .###. ..#.# ####. ..#..",  // $
    "##... ##..# ...#. ..#.. .#... #..## ...##",  // %
    ".##.. #..#. #.#.. .#... #.#.# #..#. .##.#",  // &
    "..#.. ..#.. ..... ..... ..... ..... .....",  // '
    "...#. ..#.. .#... .#... .#... ..#.. ...#.",  // (
    ".#... ..#.. ...#. ...#. ...#. ..#.. .#...",  // )
    "..... ..#.. #.#.# .###. #.#.# ..#.. .....",  // *
    "..... ..#.. ..#.. ##### ..#.. ..#.. .....",  // +
    "..... ..... ..... ..... .##.. ..#.. .#...",  // ,
    "..... ..... ..... ##### ..... ..... .....",  // -
    "..... ..... ..... ..... ..... .##.. .##..",  // .
    "..... ....# ...#. ..#.. .#... #.... .....",  // /
    ".###. #...# #..## #.#.# ##..# #...# .###.",  // 0
    "..#.. .##.. ..#.. ..#.. ..#.. ..#.. .###.",  // 1
    ".###. #...# ....# ...#. ..#.. .#... #####",  // 2
    "##### ...#. ..#.. ...#. ....# #...# .###.",  // 3
    "...#. ..##. .#.#. #..#. ##### ...#. ...#.",  // 4
    "##### #.... ####. ....# ....# #...# .###.",  // 5
    "..##. .#... #.... ####. #...# #...# .###.",  // 6
    "##### ....# ...#. ..#.. .#... .#... .#...",  // 7
    ".###. #...# #...# .###. #...# #...# .###.",  // 8
    ".###. #...# #...# .#### ....# ...#. .##..",  // 9
    "..... .##.. .##.. ..... .##.. .##.. .....",  // :
    "..... .##.. .##.. ..... .##.. ..#.. .#...",  // ;
    "...#. ..#.. .#... #.... .#... ..#.. ...#.",  // <
    "..... ..... ##### ..... ##### ..... .....",  // =
    ".#... ..#.. ...#. ....# ...#. ..#.. .#...",  // >
    ".###. #...# ....# ...#. ..#.. ..... ..#..",  // ?
    ".###. #...# ....# .##.# #.#.# #.#.# .###.",  // @
    ".###. #...# #...# ##### #...# #...# #...#",  // A
    "####. #...# #...# ####. #...# #...# ####.",  // B
    ".###. #...# #.... #.... #.... #...# .###.",  // C
    "###.. #..#. #...# #...# #...# #..#. ###..",  // D
    "##### #.... #.... ####. #.... #.... #####",  // E
    "##### #.... #.... ####. #.... #.... #....",  // F
    ".###. #...# #.... #.### #...# #...# .####",  // G
    "#...# #...# #...# ##### #...# #...# #...#",  // H
    ".###. ..#.. ..#.. ..#.. ..#.. ..#.. .###.",  // I
    "..### ...#. ...#. ...#. ...#. #..#. .##..",  // J
    "#...# #..#. #.#.. ##... #.#.. #..#. #...#",  // K
    "#.... #.... #.... #.... #.... #.... #####",  // L
    "#...# ##.## #.#.# #.#.# #...# #...# #...#",  // M
    "#...# #...# ##..# #.#.# #..## #...# #...#",  // N
    ".###. #...# #...# #...# #...# #...# .###.",  // O
    "####. #...# #...# ####. #.... #.... #....",  // P
    ".###. #...# #...# #...# #.#.# #..#. .##.#",  // Q
    "####. #...# #...# ####. #.#.. #..#. #...#",  // R
    ".#### #.... #.... .###. ....# ....# ####.",  // S
    "##### ..#.. ..#.. ..#.. ..#.. ..#.. ..#..",  // T
    "#...# #...# #...# #...# #...# #...# .###.",  // U
    "#...# #...# #...# #...# #...# .#.#. ..#..",  // V
    "#...# #...# #...# #.#.# #.#.# #.#.# .#.#.",  // W
    "#...# #...# .#.#. ..#.. .#.#. #...# #...#",  // X
    "#...# #...# .#.#. ..#.. ..#.. ..#.. ..#..",  // Y
    "##### ....# ...#. ..#.. .#... #.... #####",  // Z
    ".###. .#... .#... .#... .#... .#... .###.",  // [
    "..... #.... .#... ..#.. ...#. ....# .....",  // backslash
    ".###. ...#. ...#. ...#. ...#. ...#. .###.",  // ]
    "..#.. .#.#. #...# ..... ..... ..... .....",  // ^
    "..... ..... ..... ..... ..... ..... #####",  // _
    ".#... ..#.. ..... ..... ..... ..... .....",  // `
    "..... ..... .###. ....# .#### #...# .####",  // a
    "#.... #.... #.##. ##..# #...# #...# ####.",  // b
    "..... ..... .###. #.... #.... #...# .###.",  // c
    "....# ....# .##.# #..## #...# #...# .####",  // d
    "..... ..... .###. #...# ##### #.... .###.",  // e
    "..##. .#..# .#... ###.. .#... .#... .#...",  // f
    "..... .#### #...# #...# .#### ....# .###.",  // g
    "#.... #.... #.##. ##..# #...# #...# #...#",  // h
    "..#.. ..... .##.. ..#.. ..#.. ..#.. .###.",  // i
    "...#. ..... ..##. ...#. ...#. #..#. .##..",  // j
    "#.... #.... #..#. #.#.. ##... #.#.. #..#.",  // k
    ".##.. ..#.. ..#.. ..#.. ..#.. ..#.. .###.",  // l
    "..... ..... ##.#. #.#.# #.#.# #...# #...#",  // m
    "..... ..... #.##. ##..# #...# #...# #...#",  // n
    "..... ..... .###. #...# #...# #...# .###.",  // o
    "..... ..... ####. #...# ####. #.... #....",  // p
    "..... ..... .##.# #..## .#### ....# ....#",  // q
    "..... ..... #.##. ##..# #.... #.... #....",  // r
    "..... ..... .###. #.... .###. ....# ####.",  // s
    ".#... .#... ###.. .#... .#... .#..# ..##.",  // t
    "..... ..... #...# #...# #...# #..## .##.#",  // u
    "..... ..... #...# #...# #...# .#.#. ..#..",  // v
    "..... ..... #...# #...# #.#.# #.#.# .#.#.",  // w
    "..... ..... #...# .#.#. ..#.. .#.#. #...#",  // x
    "..... ..... #...# #...# .#### ....# .###.",  // y
    "..... ..... ##### ...#. ..#.. .#... #####",  // z
    "...#. ..#.. ..#.. .#... ..#.. ..#.. ...#.",  // {
    "..#.. ..#.. ..#.. ..#.. ..#.. ..#.. ..#..",  // |
    ".#... ..#.. ..#.. ...#. ..#.. ..#.. .#...",  // }
    "..... ..... .#... #.#.# ...#. ..... .....",  // ~
    ".###. #...# #.### ##..# #.### #...# .###.",  // U+00A9
    ".###. #...# #...# #...# #...# .#.#. ##.##",  // U+03A9
    "..##. ..#.# ..#.. ..#.. ###.. ###.. .#...",  // U+266A
};

// PARITY: PLATFORM the PC font
// The glyph of the next character (UTF-8; `i` moves past it). Accented letters show their letter, what has no glyph a '?'.
int NextGlyph(std::string_view s, size_t &i) {
    const auto c = static_cast<unsigned char>(s[i]);
    const auto tail = [&](size_t k) { return i + k < s.size() ? static_cast<uint32_t>(static_cast<unsigned char>(s[i + k]) & 0x3f) : 0u; };
    uint32_t cp = c;
    size_t n = 1;
    if (c >= 0xf0) cp = (c & 7u) << 18 | tail(1) << 12 | tail(2) << 6 | tail(3), n = 4;
    else if (c >= 0xe0) cp = (c & 15u) << 12 | tail(1) << 6 | tail(2), n = 3;
    else if (c >= 0xc0) cp = (c & 31u) << 6 | tail(1), n = 2;
    i += n;
    switch (cp) {
        case 0xa9: return kAscii;
        case 0x3a9: return kAscii + 1;
        case 0x266a: return kAscii + 2;
        case 0xe0: case 0xe1: case 0xe2: case 0xe4: return 'a' - kFirst;
        case 0xe7: return 'c' - kFirst;
        case 0xe8: case 0xe9: case 0xea: case 0xeb: return 'e' - kFirst;
        case 0xee: case 0xef: return 'i' - kFirst;
        case 0xf4: case 0xf6: return 'o' - kFirst;
        case 0xf9: case 0xfb: case 0xfc: return 'u' - kFirst;
        default: return cp >= kFirst && cp <= kLast ? static_cast<int>(cp) - kFirst : '?' - kFirst;
    }
}

// One step through a text (Milestone 221, PHASE3.md): the next character is the English font's glyph `g`, or -- while another language is on,
// or when the English font has no such character -- the glyph `other` of game text's own font (render/lang_font). An English text takes the
// first branch only.
struct Step {
    int g = 0;
    const langfont::Glyph *other = nullptr;
    int advance = BitmapFont::kCellW;
};
// PARITY: PLATFORM the PC font
Step NextStep(std::string_view s, size_t &i) {
    Step st;
    const size_t at = i;
    st.g = NextGlyph(s, i);
    const bool active = langfont::Active();
    if (!active && static_cast<unsigned char>(s[at]) < 0x80) return st;
    uint32_t cp = static_cast<unsigned char>(s[at]);
    if (cp >= 0x80) {
        cp &= i - at == 4 ? 7u : i - at == 3 ? 15u : 31u;
        for (size_t k = at + 1; k < i && k < s.size(); ++k) cp = cp << 6 | (static_cast<unsigned char>(s[k]) & 0x3fu);
    }
    // (English's own texts have three accented letters -- Aulë, Valaskjálf, Geneviève -- and show the plain one: locked. Any other is a
    //  name typed in French or "Français" in Settings: Milestone 222)
    if (!active && (cp == 0xeb || cp == 0xe1 || cp == 0xe8 || cp == 0xa9 || cp == 0x3a9 || cp == 0x266a)) return st;
    if (active && i > s.size()) return st.g = 0, st.advance = 0, st;  // (a text cut inside a character: the verified letter-by-letter message counts bytes)
    if (active && cp == '\r') return st.g = 0, st.advance = 0, st;  // (the data's line ends; nothing to draw)
    if (const langfont::Glyph *o = langfont::Find(cp, true)) return st.other = o, st.advance = o->advance, st;
    if (active) {  // (tests: run_tests.sh's run() fails on this line)
        static std::set<uint32_t> said;
        if (said.insert(cp).second) std::printf("text check: no glyph U+%04X in '%.*s'\n", cp, static_cast<int>(s.size()), s.data());
    }
    return st;
}

}  // namespace

bool BitmapFont::Init() {
    constexpr int kAtlasRows = (kGlyphs + kAtlasCols - 1) / kAtlasCols;
    constexpr int w = kAtlasCols * kStrideW, h = kAtlasRows * kStrideH;
    static_assert(kDescRows < kCellH, "descenders fit the cell");
    std::vector<uint8_t> rgba(static_cast<size_t>(w) * h * 4, 0);
    for (int g = 0; g < kGlyphs; ++g) {
        const char *rows = kGlyphRows[g];
        int nrows = kRows;
        for (const Descender &d : kDescenders)
            if (d.ch == static_cast<char>(kFirst + g)) {
                rows = d.rows;
                nrows = kDescRows;
            }
        if (std::strlen(rows) != static_cast<size_t>(nrows * (kCols + 1) - 1)) return false;  // table integrity
        const int ox = (g % kAtlasCols) * kStrideW, oy = (g / kAtlasCols) * kStrideH;
        for (int r = 0; r < nrows; ++r) {
            for (int c = 0; c < kCols; ++c) {
                if (rows[r * (kCols + 1) + c] != '#') continue;
                uint8_t *px = &rgba[(static_cast<size_t>(oy + r) * w + (ox + c)) * 4];
                px[0] = px[1] = px[2] = px[3] = 0xFF;  // white; tinted by glColor (MODULATE)
            }
        }
    }
    // (FFD_ENGLISH_CANARY, tests: one pixel of the "e"'s bar gone -> block english_lock must fail)
    if (std::getenv("FFD_ENGLISH_CANARY")) rgba[(static_cast<size_t>(('e' - kFirst) / kAtlasCols * kStrideH + 4) * w + ('e' - kFirst) % kAtlasCols * kStrideW + 2) * 4 + 3] = 0;
    return UploadRgba(rgba.data(), w, h, &atlas_);
}

void BitmapFont::Shutdown() {
    DestroyTexture(&atlas_);
    langfont::Shutdown();
}

// The box the letters of one line cover (Milestone 153: the place-name banner centred on its letters), in font pixels from the text's
// top left (0 = the cell's top row / the first glyph's first column; inclusive); false for a text without ink.
bool BitmapFont::InkBox(std::string_view text, int *left, int *top, int *right, int *bottom) {
    int l = 1 << 20, t = kCellH, rr = -1, b = -1, pen = 0;
    // (the callers' "Ag" asks for a line's cell, capital top .. descender bottom: in another language's font a full-height character's rows)
    const bool cell = text == "Ag" && langfont::Tall();
    for (size_t i = 0; i < text.size();) {
        if (text[i] == '\n') return false;  // (one line only)
        const Step st = NextStep(text, i);
        const int g = st.g;
        if (st.other || st.advance == 0) {
            for (int r = 0; st.other && r < kCellH; ++r)
                for (int c = 0; c < 10; ++c)
                    if (st.other->rows[r] >> c & 1) {
                        t = r < t ? r : t, b = r > b ? r : b;
                        l = pen + c < l ? pen + c : l, rr = pen + c > rr ? pen + c : rr;
                    }
            pen += st.advance;
            continue;
        }
        const char *rows = kGlyphRows[g];
        int nrows = kRows;
        for (const Descender &d : kDescenders)
            if (d.ch == static_cast<char>(kFirst + g)) rows = d.rows, nrows = kDescRows;
        for (int r = 0; r < nrows; ++r)
            for (int c = 0; c < kCols; ++c)
                if (rows[r * (kCols + 1) + c] == '#') {
                    t = r < t ? r : t, b = r > b ? r : b;
                    l = pen + c < l ? pen + c : l, rr = pen + c > rr ? pen + c : rr;
                }
        pen += kCellW;
    }
    if (b < 0) return false;
    if (cell) t = 0, b = kDescRows - 1;
    *left = l, *top = t, *right = rr, *bottom = b;
    return true;
}

int BitmapFont::TextWidth(std::string_view text, int scale) {
    int best = 0, cur = 0;
    for (size_t i = 0; i < text.size();) {
        if (text[i] == '\n') {
            best = cur > best ? cur : best;
            cur = 0;
            ++i;
        } else {
            cur += NextStep(text, i).advance;
        }
    }
    best = cur > best ? cur : best;
    return best > 0 ? (best - 1) * scale : 0;
}

void BitmapFont::DrawRun(std::string_view text, float x, float y, int scale, const Color &color) const {
    float pen_x = x, pen_y = y;
    for (size_t i = 0; i < text.size();) {
        if (text[i] == '\n') {
            pen_x = x;
            pen_y += static_cast<float>(kCellH * scale);
            ++i;
            continue;
        }
        const Step st = NextStep(text, i);
        if (st.other || st.advance == 0) {
            if (st.other) langfont::Draw(*st.other, pen_x, pen_y, scale, color);
            pen_x += static_cast<float>(st.advance * scale);
            continue;
        }
        const int g = st.g;
        const Rect src{(g % kAtlasCols) * kStrideW, (g / kAtlasCols) * kStrideH, kCellW, kCellH};
        DrawSpriteRegion(atlas_, src, pen_x, pen_y, static_cast<float>(scale), false, color);
        pen_x += static_cast<float>(kCellW * scale);
    }
}

unsigned BitmapFont::cursor_glyphs() { return g_cursor_glyphs; }
void BitmapFont::CountCursors(bool on) { g_count_cursors = on; }
void BitmapFont::SetDrawHook(DrawHook hook) { g_draw_hook = hook; }
void BitmapFont::SetCheckHook(DrawHook hook) { g_check_hook = hook; }
void BitmapFont::SetCrawlHook(DrawHook hook) { g_crawl_hook = hook; }

// Tests (Milestone 128): a drawn text must not hold a message tag (game/text_parse.cpp's twelve names); FFD_TEXT_LOG=1 prints
// every different text that is drawn.
static const bool kTextLog = std::getenv("FFD_TEXT_LOG") != nullptr;
static void CheckText(std::string_view text) {
    static std::set<std::string, std::less<>> seen;
    if (seen.find(text) != seen.end()) return;
    seen.emplace(text);
    if (kTextLog) std::printf("drawn: %.*s\n", static_cast<int>(text.size()), text.data());
    for (size_t i = text.find('<'); i != std::string_view::npos; i = text.find('<', i + 1))
        for (const char *name : {"tmp", "cha", "par", "ite", "job", "abc", "abp", "mag", "blv", "bsv", "usv", "usm"})
            if (text.substr(i + 1, 3) == name) {
                std::printf("text check: a tag is drawn: %.*s\n", static_cast<int>(text.size()), text.data());
                return;
            }
}

void BitmapFont::Draw(std::string_view text, float x, float y, int scale, const Color &color,
                      const Color &shadow) const {
    if (!atlas_.id || scale <= 0) return;
    if (kTextLog || text.find('<') != std::string_view::npos) CheckText(text);
    if (g_count_cursors && (text == ">" || text == "<" || text == "v")) ++g_cursor_glyphs;
    if (g_draw_hook) g_draw_hook(text, x, y, scale, color, shadow.a > 0.f);
    if (g_check_hook) g_check_hook(text, x, y, scale, color, shadow.a > 0.f);
    if (g_crawl_hook) g_crawl_hook(text, x, y, scale, color, shadow.a > 0.f);
    if (shadow.a > 0.f) DrawRun(text, x + static_cast<float>(scale), y + static_cast<float>(scale), scale, shadow);
    DrawRun(text, x, y, scale, color);
}

}  // namespace ffd::render
