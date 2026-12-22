// sprite_list.cpp -- see sprite_list.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: VERIFIED (emu_lib)
#include "game/sprite_list.h"

#include "game/mtx_efc.h"

namespace ffd::game::sprites {

bool g_canary = false;

// PARITY: VERIFIED SpriteClass::AllocItem @ 0x41ae64..0x41ae98 (emu_lib): 256 items, none after them
Item *List::Alloc(int32_t kind, int32_t x, int32_t y, int32_t layer) {
    if (item_.size() >= static_cast<size_t>(kMax)) return nullptr;
    Item &i = item_.emplace_back();
    i.kind = kind, i.layer = layer;
    i.x = static_cast<float>(x), i.y = static_cast<float>(y);
    return &i;
}
// PARITY: VERIFIED SpriteClass::StrBreakSet @ 0x41ae98..0x41af20 (emu_lib)
void List::StrBreakSet(const std::string &s, int32_t x, int32_t y, int32_t layer, int32_t color, int32_t anchor) {
    if (Item *i = Alloc(kTextBreak, x, y, layer)) i->text = s, i->color = color, i->flip = anchor;
}
// PARITY: VERIFIED SpriteClass::StrSet @ 0x41af20..0x41b074 (emu_lib)
void List::StrSet(const std::string &s, int32_t x, int32_t y, int32_t layer, int32_t color, int32_t anchor) {
    if (Item *i = Alloc(kText, x, y, layer)) i->text = s, i->color = color, i->flip = anchor;
}
// PARITY: VERIFIED SpriteClass::ImgSet @ 0x41b074..0x41b100 (emu_lib)
void List::ImgSet(int32_t texture, int32_t x, int32_t y, int32_t layer, int32_t flip, int32_t alpha) {
    if (Item *i = Alloc(kImage, x, y, layer)) i->texture = texture, i->flip = flip, i->alpha = alpha;
}
// PARITY: VERIFIED SpriteClass::ImgUVSet @ 0x41b100..0x41b1e8 (emu_lib)
void List::ImgUVSet(int32_t texture, int32_t x, int32_t y, int32_t u, int32_t v, int32_t w, int32_t h, int32_t layer, int32_t flip,
                    int32_t alpha) {
    if (w < 1 || h < 1) return;
    Item *i = Alloc(kImageUV, x, y, layer);
    if (!i) return;
    i->texture = texture, i->flip = flip, i->alpha = alpha;
    i->u = static_cast<float>(u), i->v = static_cast<float>(v), i->w = static_cast<float>(w), i->h = static_cast<float>(h);
}
// PARITY: VERIFIED SpriteClass::BoxSet @ 0x41b1e8..0x41b244 (emu_lib)
void List::BoxSet(int32_t x, int32_t y, int32_t w, int32_t h, int32_t layer, int32_t color) {
    if (w < 1 || h < 1) return;
    if (Item *i = Alloc(kBox, x, y, layer)) i->w = static_cast<float>(w - 1), i->h = static_cast<float>(h - 1), i->color = color;
}
// PARITY: VERIFIED SpriteClass::BoxFSet @ 0x41b244..0x41b2a0 (emu_lib)
void List::BoxFSet(int32_t x, int32_t y, int32_t w, int32_t h, int32_t layer, int32_t color) {
    if (w < 1 || h < 1) return;
    if (Item *i = Alloc(kBoxFill, x, y, layer)) i->w = static_cast<float>(w), i->h = static_cast<float>(h), i->color = color;
}

// PARITY: VERIFIED SpriteClass::Draw @ 0x41aa74..0x41adc0 (emu_lib; the kinds no caller of 1.2.0 makes -- a line, a window, an
// animator, a layout record -- have no item here)
void List::Draw(Gfx &g) {
    const auto n = [](float f) { return static_cast<int32_t>(f); };
    for (int32_t k = 0; k < kLayers; ++k)
        for (const Item &i : item_) {
            if (i.layer != (g_canary ? kLayers - 1 - k : k)) continue;
            int32_t w = 0, h = 0;
            switch (i.kind) {
                case kImage:
                    if (g.TextureSize(i.texture, &w, &h))
                        g.Image(i.texture, i.x, i.y, static_cast<float>(w), static_cast<float>(h), 0.f, 0.f, static_cast<float>(w),
                                static_cast<float>(h), i.flip, i.alpha);
                    break;
                case kImageUV:
                    if (g.TextureSize(i.texture, &w, &h)) g.Image(i.texture, i.x, i.y, i.w, i.h, i.u, i.v, i.w, i.h, i.flip, i.alpha);
                    break;
                case kBox: g.Color(i.color), g.Rect(n(i.x), n(i.y), n(i.w), n(i.h)); break;
                case kBoxFill: g.Color(i.color), g.FillRect(n(i.x), n(i.y), n(i.w), n(i.h)); break;
                case kText: g.Color(i.color), g.Text(i.text, n(i.x), n(i.y), i.flip); break;
                case kTextBreak: g.Color(i.color), g.TextBreak(i.text, n(i.x), n(i.y), i.flip); break;
                default: break;
            }
        }
    item_.clear();
}

// PARITY: VERIFIED MtxAnmData::GetUVDataSize @ 0x36952c..0x369580 (emu_lib): x, y, w, h; nothing is written for no cell
bool GetUVDataSize(const std::vector<Cell> &cells, int32_t cell, int32_t out[4]) {
    if (cell < 0 || cell >= static_cast<int32_t>(cells.size())) return false;
    const Cell &c = cells[static_cast<size_t>(cell)];
    out[0] = c.x, out[1] = c.y, out[2] = c.w, out[3] = c.h;
    return true;
}
// PARITY: VERIFIED MtxAnmData::DrawUVData @ 0x369580..0x369684 (emu_lib)
bool DrawUVData(const std::vector<Cell> &cells, const std::vector<uint8_t> &loaded, int32_t cell, float x, float y, int32_t color,
                int32_t anchor, int32_t flip, CellDraw *out) {
    int32_t r[4];
    if (!GetUVDataSize(cells, cell, r)) return false;
    const int16_t image = cells[static_cast<size_t>(cell)].image;
    if (image < 0 || static_cast<size_t>(image) >= loaded.size() || !loaded[static_cast<size_t>(image)]) return false;
    *out = {image, x, y, static_cast<float>(r[2]), static_cast<float>(r[3]), static_cast<float>(r[0]), static_cast<float>(r[1]),
            anchor, flip, color};
    return true;
}

namespace {
// PARITY: VERIFIED the icons' colour word: the colour's upper bytes over the alpha (emu_lib)
int32_t Word(int32_t color, int32_t alpha) { return (color & ~0xff) | alpha; }
}  // namespace

// PARITY: VERIFIED GameClass::DrawIcon @ 0x3e17d4..0x3e1850 (emu_lib)
IconCall DrawIcon(int32_t icon, float x, float y, int32_t anchor, int32_t flip, int32_t alpha, int32_t color) {
    return {0, icon, 0, x, y, flip, anchor, Word(color, alpha)};
}
// PARITY: VERIFIED GameClass::DrawIconAnime @ 0x3f398c..0x3f3a04 (emu_lib)
IconCall DrawIconAnime(int32_t anime, int32_t time, float x, float y, int32_t flip, int32_t alpha, int32_t color) {
    return {0, anime, time, x, y, flip, 0, Word(color, alpha)};
}
// PARITY: VERIFIED GameClass::DrawBtlIconAnime @ 0x3f3a04..0x3f3a78 (emu_lib)
IconCall DrawBtlIconAnime(int32_t anime, int32_t time, float x, float y, int32_t flip, int32_t alpha) {
    return {1, anime, time, x, y, flip, 0, -256 | alpha};
}
// PARITY: VERIFIED GameClass::DrawBtlStatusAnime @ 0x3f3a78..0x3f3aec (emu_lib)
IconCall DrawBtlStatusAnime(int32_t anime, int32_t time, float x, float y, int32_t flip, int32_t alpha) {
    return {3, anime, time, x, y, flip, 0, -256 | alpha};
}

}  // namespace ffd::game::sprites
