// font_wrap.cpp -- MtxFont's string measure / word wrap and the UTF-8 "_MLS" helpers (Milestone 67).
// See font_wrap.h for the address ranges; tools/parity/emu_font.py checks every function under unicorn.
#include "game/font_wrap.h"

#include <cmath>
#include <cstring>

namespace ffd::game::font {
namespace {

// PARITY: VERIFIED fcvtzs / fcvtps (DrawString / DrawStringR); emu_font
// fcvtzs / fcvtps (single -> int32): NaN 0, saturating.
int32_t Fcvt(float v, bool ceil_mode) {
    if (std::isnan(v)) return 0;
    const float r = ceil_mode ? std::ceil(v) : std::trunc(v);
    if (r >= 2147483648.f) return INT32_MAX;
    if (r < -2147483648.f) return INT32_MIN;
    return static_cast<int32_t>(r);
}
// PARITY: VERIFIED MATH_MAX(int, int) @ 0x380670..0x38067c; emu_font (inside DrawStringR)
int32_t MathMax(int32_t a, int32_t b) { return a > b ? a : b; }
// PARITY: GLUE-ADAPTER 32-bit wrap helper
int32_t Wrap(int64_t v) { return static_cast<int32_t>(static_cast<uint32_t>(static_cast<uint64_t>(v))); }

// PARITY: VERIFIED the UTF-8 size ladder GetUTF8Size / Length_MLS / PointerOfIndex_MLS / CharAt_MLS share; emu_font
// The byte length the size ladder gives (GetUTF8Size's, but 0 / -1 per caller below).
int32_t SeqLen(uint8_t b) {
    if (b < 0x80) return 1;
    if (static_cast<uint8_t>(b + 0x3e) < 0x1e) return 2;  // 0xc2..0xdf
    if ((b & 0xf0) == 0xe0) return 3;
    if (b < 0xf8) return 4;  // 0x80..0xc1 and 0xf0..0xf7
    if (b < 0xfc) return 5;
    if (b < 0xfe) return 6;
    return 0;
}

// PARITY: VERIFIED GetUTF8Char / CharAt_MLS's memcpy into a zeroed int; emu_font
// memcpy(&int, s, n) into a zeroed int, n = 1..4 (5: see GetUTF8Char).
int32_t Pack(const char *s, int32_t n) {
    uint32_t v = 0;
    for (int32_t i = 0; i < n && i < 4; ++i) v |= static_cast<uint32_t>(static_cast<uint8_t>(s[i])) << (8 * i);
    return static_cast<int32_t>(v);
}

}  // namespace

// PARITY: VERIFIED GetUTF8Size @ 0x37baf0..0x37bb6c; emu_font
int32_t GetUTF8Size(const char *s) {
    if (!s) return -1;
    return SeqLen(static_cast<uint8_t>(*s));
}

// PARITY: VERIFIED GetUTF8Char @ 0x37bb6c..0x37bc28; emu_font
int32_t GetUTF8Char(const char *s) {
    // A 0xf8..0xfb lead copies 5 bytes into the 4-byte int: the fifth lands on the stack guard
    // (__stack_chk_fail); the port returns the first four.
    if (!s) return -1;
    const uint8_t b = static_cast<uint8_t>(*s);
    if (b >= 0xfc) return -1;
    return Pack(s, SeqLen(b));
}

// PARITY: VERIFIED Length_MLS @ 0x37bc50..0x37bcf0; emu_font
int32_t Length_MLS(const char *s) {
    if (!s || !*s) return 0;
    int32_t n = 0;
    for (;;) {
        const uint8_t b = static_cast<uint8_t>(*s);
        if (b > 0xfd) return n;
        s += SeqLen(b);
        n = Wrap(static_cast<int64_t>(n) + 1);
        if (!*s) return n;
    }
}

// PARITY: VERIFIED PointerOfIndex_MLS @ 0x37bcf0..0x37bd94; emu_font
const char *PointerOfIndex_MLS(const char *s, int32_t n) {
    if (!s) return nullptr;
    for (;;) {
        const uint8_t b = static_cast<uint8_t>(*s);
        if (b > 0xfd) return nullptr;
        if (n == 0) return s;
        s += SeqLen(b);
        n = Wrap(static_cast<int64_t>(n) - 1);
    }
}

// PARITY: VERIFIED CharAt_MLS @ 0x37bee0..0x37c028; emu_font
int32_t CharAt_MLS(const char *s, int32_t n) {
    if (!s) return -1;
    for (;;) {
        const uint8_t b = static_cast<uint8_t>(*s);
        if (b < 0x80) {
            if (n == 0) return Pack(s, 1);
        } else {
            if (b > 0xfd) return -1;
            if (n == 0) return b > 0xfb ? -1 : Pack(s, SeqLen(b));
        }
        s += SeqLen(b);
        n = Wrap(static_cast<int64_t>(n) - 1);
    }
}

// PARITY: VERIFIED CalcWordEnd @ 0x36e7f0..0x36e9b8; emu_font
const char *CalcWordEnd(const char *s, int32_t language) {
    if (!s) return nullptr;
    if (!*s) return nullptr;
    // Languages 0 / 6 / 7 / 8 (unsigned <= 8, not 1..5): one character per word.
    if (static_cast<uint32_t>(language) <= 8 && static_cast<uint64_t>(static_cast<int64_t>(language) - 1) > 4)
        return PointerOfIndex_MLS(s, 1);
    constexpr int32_t kSpace = 0x20, kNl = 0xa, kHyphen = 0x2d, kLaquo = 0xabc2, kRaquo = 0xbbc2;
    // French (2): "« " keeps its space.
    if (language == 2 && CharAt_MLS(s, 1) == kSpace && GetUTF8Char(s) == kLaquo) s = PointerOfIndex_MLS(s, 2);
    if (GetUTF8Char(s) == kNl || GetUTF8Char(s) == kSpace) return PointerOfIndex_MLS(s, 1);
    s = PointerOfIndex_MLS(s, 1);
    for (;;) {
        // 0x36e8e8 (GetUTF8Char's value unused there)
        for (;;) {
            const int32_t c = GetUTF8Char(s);
            if (c == -1 || c == 0 || c == kSpace || c == kNl) break;
            s = PointerOfIndex_MLS(s, 1);
            if (GetUTF8Char(s) == kHyphen) return PointerOfIndex_MLS(s, 1);
        }
        // 0x36e94c: French keeps " !", " %", " :", " ;", " ?" and " »" with the word.
        if (language != 2) return s;
        if (GetUTF8Char(s) != kSpace) return s;
        if (CharAt_MLS(s, 1) == 0) return s;
        const int32_t c = CharAt_MLS(s, 1);
        const uint32_t u = static_cast<uint32_t>(c);
        const bool punct = u <= 0x3f && ((uint64_t{1} << u) & 0x8c00002200000000ull) != 0;
        if (!punct && c != kRaquo) return s;
        s = PointerOfIndex_MLS(s, 2);
    }
}

// PARITY: VERIFIED MtxFont::GetUniCharWidth @ 0x36efcc..0x36efe8; emu_font
int32_t GetUniCharWidth(Font &f, int32_t c) {
    const int32_t *g = f.Glyph(c);
    return g ? *g : 0;
}

// PARITY: VERIFIED MtxFont::DrawString @ 0x36f118..0x36f57c (the returned width; the draw path's quads are Font::Draw); emu_font
int32_t DrawString(Font &f, const char *s, int32_t x, int32_t y, int32_t color, bool draw) {
    f.Trace(s, x, y, color, draw);
    // CheckStringGlyphEnable(s, strlen(s), true) @ 0x3704bc is always 1.
    if (!*s) return 0;
    const int64_t n = static_cast<int64_t>(std::strlen(s));
    const char *p = s;
    int32_t width = 0;
    while (p - s < n) {
        const int32_t size = GetUTF8Size(p);
        const int32_t c = GetUTF8Char(p);
        const int32_t *g = f.Glyph(c);
        if (!g) return width;  // 0x36f4d0: the arrays are freed, nothing is drawn
        const float adv = static_cast<float>(*g) / f.scale;
        p += size;
        width = Wrap(static_cast<int64_t>(width) + Fcvt(adv, true));
        if (!*p) break;
    }
    if (draw) f.Draw(s, x, y, color);
    return width;
}

// PARITY: VERIFIED MtxFont::GetStringWidth @ 0x36f104..0x36f118; emu_font
int32_t GetStringWidth(Font &f, const char *s) { return DrawString(f, s, 0, 0, 0, false); }

// PARITY: VERIFIED MtxFont::DrawStringR @ 0x36f5c4..0x36f938; emu_font
bool DrawStringR(Font &f, const char *s, int32_t x, int32_t y, int32_t color, bool draw, int32_t &w, int32_t &h,
                 int32_t max_width, int32_t *lines, std::vector<std::string> *out) {
    w = 0;
    h = 0;
    if (lines) *lines = 0;
    if (!s || !*s) return true;
    // CheckStringGlyphEnable(s, strlen(s), true): always 1.
    constexpr int32_t kBuf = 0x400;  // the stack buffer (__memcpy_chk bound)
    constexpr int32_t kSpace = 0x20, kNl = 0xa;
    const bool skip_spaces = max_width >= 0 && f.language != 8;
    const float step = f.scale * static_cast<float>(Fcvt(f.line_height, false));
    const float top = static_cast<float>(y);
    int32_t line = 0;
    const char *start = s;  // x26: the line's start
    const char *pos = s;    // x25: after the words already on the line
    bool ok = true;
    std::string buf;
    for (;;) {
        const char *word = pos;  // x28
        if (start == pos && skip_spaces) {
            start = pos;
            word = pos;
            if (GetUTF8Char(pos) == kSpace) {
                do {
                    start = PointerOfIndex_MLS(start, 1);
                    word = start;
                } while (GetUTF8Char(start) == kSpace);
            }
        }
        const char *end = CalcWordEnd(word, f.language);  // x27
        if (!end || word == end) break;
        int32_t len = Wrap(end - start);
        if (len < 1) break;
        if (GetUTF8Char(start) == kNl) {
            end = PointerOfIndex_MLS(start, 1);
        } else {
            bool cut = false;
            if (max_width >= 1) {
                if (len > kBuf) {  // __memcpy_chk aborts
                    ok = false;
                    break;
                }
                buf.assign(start, static_cast<size_t>(len));
                if (DrawString(f, buf.c_str(), 0, 0, 0, false) > max_width) {
                    len = Wrap(pos - start);
                    end = pos;
                    cut = true;
                }
            }
            if (!cut) {
                if (GetUTF8Char(end) == kNl) {
                    end = PointerOfIndex_MLS(end, 1);
                } else if (GetUTF8Char(end) != 0) {
                    pos = end;  // 0x36f890: the next word joins the line
                    if (!*start) break;
                    continue;
                }
            }
        }
        // 0x36f7f8: the line [start, start + len).
        if (len < 0 || len > kBuf) {  // __memcpy_chk aborts ((size_t)len)
            ok = false;
            break;
        }
        if (len == 0 && end == start && start == pos) {  // the same empty line forever
            ok = false;
            break;
        }
        buf.assign(start, static_cast<size_t>(len));
        const float row = std::fmaf(static_cast<float>(line), step, top);
        const int32_t gap = Wrap(static_cast<int64_t>(MathMax(0, Wrap(static_cast<int64_t>(line) - 1))) * 2);
        const int32_t ly = Fcvt(row + static_cast<float>(gap), false);
        const int32_t lw = DrawString(f, buf.c_str(), x, ly, color, draw);
        if (out) out->emplace_back(buf.c_str());  // _STRDUP(buf)
        if (lw > w) w = lw;
        line = Wrap(static_cast<int64_t>(line) + 1);
        if (!end) {  // '\n' then a 0xfe / 0xff byte: PointerOfIndex_MLS gave NULL; 0x36f890 loads from it (fault)
            ok = false;
            break;
        }
        start = end;
        pos = end;
        if (!*start) break;
    }
    // 0x36f8c0
    const int32_t lh = Fcvt(f.line_height, false);
    h = Wrap(static_cast<int64_t>(Wrap(static_cast<int64_t>(line) * lh)) +
             static_cast<int64_t>(Wrap(static_cast<int64_t>(MathMax(0, Wrap(static_cast<int64_t>(line) - 1))) * 2)));
    if (lines) *lines = line;
    return ok;
}

// PARITY: VERIFIED MtxFont::GetStringSizeR @ 0x36f57c..0x36f5c4; emu_font
bool GetStringSizeR(Font &f, const char *s, int32_t &w, int32_t &h, int32_t max_width, int32_t *lines,
                    std::vector<std::string> *out) {
    return DrawStringR(f, s, 0, 0, 0, false, w, h, max_width, lines, out);
}

// PARITY: VERIFIED GameClass::CalcStrLineCount @ 0x3ebf9c..0x3ec00c; emu_font
int32_t CalcStrLineCount(Font &f, const char *s, int32_t max_width) {
    int32_t w = 0, h = 0, lines = 0;
    GetStringSizeR(f, s, w, h, max_width, &lines, nullptr);
    return lines;
}

// PARITY: VERIFIED GameClass::CreateStrParseMessage @ 0x3e95bc..0x3e9628; emu_font
void CreateStrParseMessage(Font &f, const char *s, int32_t max_width, std::vector<std::string> *out) {
    int32_t w = 0, h = 0, lines = 0;
    GetStringSizeR(f, s, w, h, max_width, &lines, out);
}

}  // namespace ffd::game::font
