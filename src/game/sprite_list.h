// sprite_list.h -- SpriteClass, the list of one step's extra pictures, texts and boxes drawn over the scene (GameClass+0x11180),
// and the UI cells of sysanm.dat (MtxAnmData's second half) with the icons drawn from them (Milestone 114).
//
// Verified 1:1 against libjniproxy.so under unicorn (tools/parity/emu_lib.py, lib_cases.cpp):
//   SpriteClass: Init 0x41ae18, Reset 0x41adc0, Draw 0x41aa74..0x41adc0, AllocItem 0x41ae64, StrBreakSet (2) 0x41ae98 / 0x41aedc,
//     StrSet (2) 0x41af20 / 0x41afcc, ImgSet (2) 0x41b074 / 0x41b0bc, ImgUVSet (2) 0x41b100 / 0x41b170, BoxSet 0x41b1e8,
//     BoxFSet 0x41b244, GetRegistry 0x41ae54, GetFontH 0x41ae5c
//   MtxAnmData::GetUVDataSize @ 0x36952c..0x369580, MtxAnmData::DrawUVData @ 0x369580..0x369684
//   GameClass: GetIconSize 0x3e1774, GetIconRect 0x3f3918, DrawIcon 0x3e17d4, DrawIconAnime 0x3f398c, DrawBtlIconAnime 0x3f3a04,
//     DrawBtlStatusAnime 0x3f3a78
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace ffd::game::sprites {

struct Item {
    int32_t kind = 0;              // +0 (the names below)
    float x = 0.f, y = 0.f;        // +4
    float u = 0.f, v = 0.f;        // +0x10
    int32_t layer = 0;             // +0x1c 0..11, the lowest first
    int32_t color = 0;             // +0x20
    float w = 0.f, h = 0.f;        // +0x24
    int32_t texture = 0;           // +0x34
    int32_t flip = 0, alpha = 0;   // +0x38 (a text's anchor), +0x3c
    std::string text;              // +0x48
};
enum Kind : int32_t { kImage = 2, kImageUV = 3, kBox = 4, kBoxFill = 5, kText = 7, kTextBreak = 12 };

class Gfx {
public:
    virtual ~Gfx() = default;
    virtual bool TextureSize(int32_t texture, int32_t *w, int32_t *h) = 0;  // false: not loaded, nothing is drawn
    virtual void Image(int32_t texture, float x, float y, float w, float h, float u, float v, float uw, float vh, int32_t flip, int32_t alpha) = 0;
    virtual void Color(int32_t rgba) = 0;
    virtual void Rect(int32_t x, int32_t y, int32_t w, int32_t h) = 0;
    virtual void FillRect(int32_t x, int32_t y, int32_t w, int32_t h) = 0;
    virtual void Text(const std::string &s, int32_t x, int32_t y, int32_t anchor) = 0;
    virtual void TextBreak(const std::string &s, int32_t x, int32_t y, int32_t anchor) = 0;  // DrawStringMultiLine, no width
};

class List {
public:
    static constexpr int32_t kMax = 256, kLayers = 12, kFontH = 12;
    void Init() { item_.clear(); }
    void Reset() { item_.clear(); }
    int32_t last() const { return static_cast<int32_t>(item_.size()) - 1; }  // GetRegistry
    void StrBreakSet(const std::string &s, int32_t x, int32_t y, int32_t layer, int32_t color, int32_t anchor = 9);
    void StrSet(const std::string &s, int32_t x, int32_t y, int32_t layer, int32_t color, int32_t anchor = 9);
    void ImgSet(int32_t texture, int32_t x, int32_t y, int32_t layer, int32_t flip = 0, int32_t alpha = 0xff);
    void ImgUVSet(int32_t texture, int32_t x, int32_t y, int32_t u, int32_t v, int32_t w, int32_t h, int32_t layer, int32_t flip = 0,
                  int32_t alpha = 0xff);
    void BoxSet(int32_t x, int32_t y, int32_t w, int32_t h, int32_t layer, int32_t color);
    void BoxFSet(int32_t x, int32_t y, int32_t w, int32_t h, int32_t layer, int32_t color);
    // Every item by its layer, then in the order it came; the list is empty then.
    void Draw(Gfx &g);
    const std::vector<Item> &items() const { return item_; }

private:
    Item *Alloc(int32_t kind, int32_t x, int32_t y, int32_t layer);
    std::vector<Item> item_;
};

// A UI cell: its image and its place in it.
struct Cell {
    int16_t image = 0, x = 0, y = 0, w = 0, h = 0;
};
bool GetUVDataSize(const std::vector<Cell> &cells, int32_t cell, int32_t out[4]);
// DrawUVData: PushMatrix, Translate(x, y, z), DrawImageEx(image, 0, 0, w, h, u, v, w, h, anchor, flip, colour), PopMatrix.
struct CellDraw {
    int32_t image = 0;
    float x = 0.f, y = 0.f, w = 0.f, h = 0.f, u = 0.f, v = 0.f;
    int32_t anchor = 0, flip = 0, color = 0;
};
// false: no such cell, or its image is not there.
bool DrawUVData(const std::vector<Cell> &cells, const std::vector<uint8_t> &loaded, int32_t cell, float x, float y, int32_t color,
                int32_t anchor, int32_t flip, CellDraw *out);

// The icon calls: which of sysanm.dat's blocks (0 the menus' cells, 1 the battle's marks, 3 the status marks), the colour word.
struct IconCall {
    int32_t block = 0, id = 0, time = 0;
    float x = 0.f, y = 0.f;
    int32_t flip = 0, anchor = 0, color = 0;
};
IconCall DrawIcon(int32_t icon, float x, float y, int32_t anchor, int32_t flip, int32_t alpha, int32_t color);
IconCall DrawIconAnime(int32_t anime, int32_t time, float x, float y, int32_t flip, int32_t alpha, int32_t color);
IconCall DrawBtlIconAnime(int32_t anime, int32_t time, float x, float y, int32_t flip, int32_t alpha);
IconCall DrawBtlStatusAnime(int32_t anime, int32_t time, float x, float y, int32_t flip, int32_t alpha);

extern bool g_canary;  // tools/parity: the layers are drawn from the highest

}  // namespace ffd::game::sprites
