// lang_font.h -- the fonts of the languages beside English (PHASE3.md THE FONT, Milestone 221): Fusion Pixel Font 10px (French, Milestone
// 222: the English font's letters and the port's accents, tools/lang/latin.py), only the used
// characters (src/render/lang_font_<name>.inc, made by tools/lang/make_font.py). The English font (bitmap_font.cpp) stays as it is:
// BitmapFont asks here only while another language is on, or for a character the English font does not have (a name typed in Japanese, the
// languages' own names in Settings).
//
// This software may be modified and distributed under the terms of the MIT license.

#pragma once

#include <cstdint>

#include "render/gles1_renderer.h"

namespace ffd::render::langfont {

struct Glyph {
    uint32_t code;
    uint8_t advance;     // font pixels to the next character (its 1-px gap included)
    uint16_t rows[10];   // bit 0 = the left column
};

// The language of the texts (fs::Language's index); 1 = English: the English font draws.
void SetLanguage(int language);
// Another language than English with a font of its own is on.
bool Active();
// Its full-height characters fill 9 rows of the 10 (Japanese, Chinese, Korean): the pages' branches for them. Not French: the English cell.
bool Tall();
// The character's glyph in the language's font (`any`: in whichever font has it); nullptr: none.
const Glyph *Find(uint32_t code, bool any);
// Draws one glyph with its cell's top left at (x, y).
void Draw(const Glyph &g, float x, float y, int scale, const Color &color);
void Shutdown();  // the atlases

}  // namespace ffd::render::langfont
