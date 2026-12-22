// font_wrap.h -- MtxFont's string measure / word wrap and the UTF-8 "_MLS" helpers (Milestone 67).
//
// Verified 1:1 against libjniproxy.so under unicorn (tools/parity/emu_font.py):
//   GetUTF8Size(char const *)                       @ 0x37baf0..0x37bb6c
//   GetUTF8Char(char const *)                       @ 0x37bb6c..0x37bc28
//   Length_MLS(char const *)                        @ 0x37bc50..0x37bcf0
//   PointerOfIndex_MLS(char *, int)                 @ 0x37bcf0..0x37bd94
//   CharAt_MLS(char *, int)                         @ 0x37bee0..0x37c028
//   CalcWordEnd(char const *, int)                  @ 0x36e7f0..0x36e9b8
//   MtxFont::GetUniCharWidth(int)                   @ 0x36efcc..0x36efe8
//   MtxFont::GetStringWidth(char const *)           @ 0x36f104..0x36f118
//   MtxFont::DrawString(char const *, int, int, int, bool) @ 0x36f118..0x36f57c (the width; the
//                                                    vertex arrays / GL calls of the draw path are the
//                                                    Font::Draw hook: presentation)
//   MtxFont::GetStringSizeR(...)                    @ 0x36f57c..0x36f5c4
//   MtxFont::DrawStringR(...)                       @ 0x36f5c4..0x36f938
//   GameClass::CalcStrLineCount(MtxFont &, char const *, int)       @ 0x3ebf9c..0x3ec00c
//   GameClass::CreateStrParseMessage(MtxFont &, char const *, int, char const **) @ 0x3e95bc..0x3e9628
//
// GetUTF8Char is not a code point: it is the sequence's 1..5 bytes copied into a zeroed little-endian
// int (so "«" = c2 ab reads 0xabc2), -1 for a NULL pointer or a lead byte above 0xfb. It reads that many
// bytes whatever they are (a truncated sequence reads past its NUL: callers keep strings padded).
// MtxFont::CheckStringGlyphEnable(str, n, true) @ 0x3704bc always returns 1 (it creates the missing
// glyphs, then returns 1; 0 only with the flag false), so DrawString / DrawStringR never take their
// early exits on it; the glyph creation itself (JNI text rendering into the atlas) is the platform's.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ffd::game::font {

// The MtxFont fields the measure reads, and its glyph cache.
struct Font {
    float line_height = 0.f;  // +0x10
    float scale = 1.f;        // +0xe8 (the atlas' oversampling: a glyph advances ceil(width / scale))
    int32_t language = 0;     // +0xa0 (SetLanguageType): CalcWordEnd's break rules; 8 = no leading-space skip
    virtual ~Font() = default;
    // MtxFont::GetUniCharGlyph(c) @ 0x36f04c: the glyph's +0x8 (its width in atlas pixels), or null
    // (no glyph: DrawString stops there and returns the width so far).
    virtual const int32_t *Glyph(int32_t c) = 0;
    // DrawString's draw path (the quads, glColor4f / glDrawArrays): called when `draw` is set and every
    // glyph was found, with the string and the position / colour the original draws at.
    virtual void Draw(const char * /*str*/, int32_t /*x*/, int32_t /*y*/, int32_t /*color*/) {}
    // An observer of every DrawString call (the parity harness); no state.
    virtual void Trace(const char * /*str*/, int32_t /*x*/, int32_t /*y*/, int32_t /*color*/, bool /*draw*/) {}
};

int32_t GetUTF8Size(const char *s);
int32_t GetUTF8Char(const char *s);
int32_t Length_MLS(const char *s);
const char *PointerOfIndex_MLS(const char *s, int32_t n);
int32_t CharAt_MLS(const char *s, int32_t n);
const char *CalcWordEnd(const char *s, int32_t language);

int32_t GetUniCharWidth(Font &f, int32_t c);
int32_t DrawString(Font &f, const char *s, int32_t x, int32_t y, int32_t color, bool draw);
int32_t GetStringWidth(Font &f, const char *s);
// DrawStringR: `s` in lines no wider than `max_width` (< 0: no limit; the words still split at '\n').
// `out` (may be null) receives each line, as the original's char *[] of _STRDUPs. Returns false where
// the original never returns or aborts (a word wider than max_width at a line start: the same empty
// line forever; a line of more than 0x400 bytes or a negative length: __memcpy_chk; a '\n' followed by
// a 0xfe / 0xff byte: a load through NULL at 0x36f890) -- the port stops there instead.
bool DrawStringR(Font &f, const char *s, int32_t x, int32_t y, int32_t color, bool draw, int32_t &w, int32_t &h,
                 int32_t max_width, int32_t *lines, std::vector<std::string> *out);
bool GetStringSizeR(Font &f, const char *s, int32_t &w, int32_t &h, int32_t max_width, int32_t *lines,
                    std::vector<std::string> *out);
int32_t CalcStrLineCount(Font &f, const char *s, int32_t max_width);
void CreateStrParseMessage(Font &f, const char *s, int32_t max_width, std::vector<std::string> *out);

}  // namespace ffd::game::font
