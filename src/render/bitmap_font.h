// bitmap_font.h -- built-in 5x7 pixel font for UI text.
//
// The engine draws text through MtxFont, which rasterises glyphs in Java
// (MainActivity.drawFont via Android's Paint/Canvas; both reference wrappers
// reimplement that callback with a TTF renderer). The native port has no Java
// side, so labels go through this font instead: one GL_NEAREST atlas, ASCII
// 32..126, glyph cell 6x10 (5x7 + 2 descender rows + 1px spacing; cells
// padded 2 px apart in the atlas), drawn at integer scales so
// it matches the pixel-art look. Bytes outside ASCII render as '?'.
// The glyph shapes are original to this project.
//
// This software may be modified and distributed under the terms of the MIT license.

#pragma once

#include <string_view>

#include "render/gles1_renderer.h"

namespace ffd::render {

class BitmapFont {
public:
    static constexpr int kCellW = 6;
    static constexpr int kCellH = 10;  // 7 rows + 2 descender rows + 1 spacing

    bool Init();  // builds and uploads the atlas (needs a GL context)
    void Shutdown();

    // Width in pixels of `text` at `scale` (no trailing spacing column).
    static int TextWidth(std::string_view text, int scale);
    // The box (inclusive, font pixels from the text's top left) the ink of one line covers; false: no ink or several lines.
    static bool InkBox(std::string_view text, int *left, int *top, int *right, int *bottom);

    // Draw `text` with its top-left at (x, y). A 1-texel drop shadow in
    // `shadow` is drawn first when shadow.a > 0. '\n' starts a new line.
    void Draw(std::string_view text, float x, float y, int scale, const Color &color,
              const Color &shadow = {0.f, 0.f, 0.f, 0.f}) const;

    // Tests (Milestone 111): how many texts were a lone '>' / '<' / 'v' (a cursor: the hand replaces them all).
    static unsigned cursor_glyphs();
    static void CountCursors(bool on);  // off while the name input draws its letters one by one
    // Tests (Milestone 138): called with every text drawn while set (game/menu_place_log.h: where each menu text stands, its colour, shadow).
    using DrawHook = void (*)(std::string_view text, float x, float y, int scale, const Color &color, bool shadow);
    static void SetDrawHook(DrawHook hook);
    // Tests (Milestone 154, game/text_room: TEXT ROOM AND ONE FONT): a second hook, called the same way.
    static void SetCheckHook(DrawHook hook);
    // Tests (Milestone 184, game/pad_crawl: C3): a third hook, called the same way.
    static void SetCrawlHook(DrawHook hook);

private:
    void DrawRun(std::string_view text, float x, float y, int scale, const Color &color) const;
    Texture atlas_;
};

}  // namespace ffd::render
