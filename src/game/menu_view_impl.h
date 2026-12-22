// menu_view_impl.h -- what menu_view.cpp and menu_view_pages.cpp share (the helpers are defined, VERIFIED, in menu_view.cpp).
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <string>
#include <vector>

#include "game/menu_view.h"

namespace ffd::game::menucls::view {

constexpr int32_t kWhite = -1, kGrey = static_cast<int32_t>(0x808080ffu), kGold = static_cast<int32_t>(0xffcc00ffu),
                  kRed = static_cast<int32_t>(0xff0000ffu), kOrange = static_cast<int32_t>(0xf26522ffu),
                  kYellow = static_cast<int32_t>(0xffff00ffu), kGreen = 0x00ff00ff, kCyan = 0x00e9ffff;
constexpr int32_t kTint = -0x100;

struct Box {
    int32_t x, y, w, h;
};

int32_t S32(const uint8_t *p);
int32_t S16(const uint8_t *p);
int32_t S8(const uint8_t *p);
int32_t Div(int32_t a, int32_t b);      // sdiv
int32_t Partial(int32_t n, int32_t d);  // what is left of the scroll's last whole row: n / d * d - n
std::string Num(int32_t v);
int32_t P(const View &v, int32_t id, int32_t k);
Box Rect(const View &v, int32_t id);
Image &M(View &v);
int32_t W(View &v, size_t off);
int32_t Sub(View &v);
int32_t Anm(View &v, int32_t i);
void Color(View &v, int32_t c);
void Font(View &v, int32_t n);
void Message(View &v, const std::string &s);
std::string System(View &v, int32_t n);
void Background(View &v);
void WidgetLayer(View &v);
void Border(View &v, int32_t x, int32_t y, int32_t w, int32_t h, int32_t lit = 0, int32_t style = 0);
void Border(View &v, const Box &b);
void Window(View &v, int32_t x, int32_t y, int32_t w, int32_t h);
void Icon(View &v, int32_t icon, int32_t x, int32_t y, int32_t anchor);
void Layout(View &v, int32_t id, int32_t dx = 0, int32_t dy = 0);
const uint8_t *Job(View &v, int32_t id);
const uint8_t *Passive(View &v, int32_t id);
const uint8_t *Item(View &v, int32_t id);
const uint8_t *Magic(View &v, int32_t id);
int32_t BagCount(View &v, int32_t id);
const uint8_t *PartyMember(View &v, int32_t slot);
int32_t KindIcon(int32_t kind);
int32_t HpColor(const uint8_t *m);  // red at 0, orange up to an eighth
int32_t CursorBob(int32_t ticks);

struct RowMark {  // what a list row's commands belong to (the port's own note for the pages)
    View &v;
    RowMark(View &view, int32_t kind, int32_t i) : v(view) { v.o.Row(kind, i); }
    ~RowMark() { v.o.Row(kRowNone, -1); }
    RowMark(const RowMark &) = delete;
    RowMark &operator=(const RowMark &) = delete;
};

}  // namespace ffd::game::menucls::view
