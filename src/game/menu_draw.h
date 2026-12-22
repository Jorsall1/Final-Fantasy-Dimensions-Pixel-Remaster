// menu_draw.h -- shared drawing for the MenuClass-style screens (file list,
// Config pages, name entry, help): i-mode's box (Milestone 153), the hand cursor and
// the page header box, in the 640 x 384 layout (measured on Android v1.2.0
// screenshots: header y 0..24, info box y 25..69, body y 71..335, bottom
// buttons y 342..380 at x 8..160 / 480..632).
//
// This software may be modified and distributed under the terms of the MIT license.

#pragma once

#include <string>
#include <vector>

#include "game/game_core.h"
#include "render/gles1_renderer.h"

namespace ffd::game::menu {

constexpr int kFont = 2;  // bitmap font scale for menu text
constexpr float kHeaderH = 24.f;
constexpr float kInfoY = 25.f, kInfoH = 44.f;
constexpr float kBodyY = 71.f, kBodyBottom = 335.f;
constexpr float kButtonY = 336.f, kButtonH = 44.f, kButtonW = 152.f;  // (M155: 22 i-mode px, the text room)
constexpr float kLeftButtonX = 8.f, kRightButtonX = 480.f;

extern const render::Color kWhite, kGrey, kShadow, kCyan, kYellow;

// i-mode's window box (game/imode_window.h) at a rectangle from the origin (Milestone 153: the old gradient Panel / Pill are gone).
void Box(GameCore &game, float x, float y, float w, float h);
// THE T26 STYLE: a 1-px grey line between records; the chosen row (black + yellow + the hand).
void Line(float x0, float y, float x1);
void Chosen(GameCore &game, const std::string &s, float x, float y, int age, int scale = kFont, bool hand = true);
void ChosenAt(GameCore &game, const std::string &s, float x, float y, int age, int scale = kFont, bool hand = true,
              float hand_min_x = -1e9f);  // (absolute)
// The screen cleared black (i-mode's menus) and the origin set; the page's title on the first line of its window (the box from y 0).
void Clear(GameCore &game);
void Origin(GameCore &game);  // the origin only (a window over another screen)
void Header(GameCore &game, const std::string &title, bool centred);
// The hand (game/hand_cursor.h) pointing right at (x, cy), bobbing with `age`.
void Hand(GameCore &game, float x, float cy, int age);
// Text helpers at kFont: left, right-aligned and centred (shrunk to fit).
float TextW(const std::string &s, int scale = kFont);
void Text(GameCore &game, const std::string &s, float x, float y, const render::Color &c = kWhite, int scale = kFont);
void TextRight(GameCore &game, const std::string &s, float right, float y, const render::Color &c = kWhite);
void TextCentre(GameCore &game, const std::string &s, float cx, float cy, float max_w,
                const render::Color &c = kWhite);
// A text in lines of at most `w`, at its own breaks and at spaces.
std::vector<std::string> WrapText(const std::string &s, float w);
// Scroll bar (track with arrows) for `total` rows showing `shown` from `top`.
void ScrollBar(float x, float y, float w, float h, int total, int shown, int top);
// "Back" (system_message 440) in its box, bottom right.
void BackButton(GameCore &game);
// (T72, Milestone 184) the same with the hand on it: its text drawn as THE T26 STYLE's chosen row
void BackButton(GameCore &game, bool chosen, int age);
void Button(GameCore &game, float x, const std::string &t, bool chosen, int age);  // (T111: a bottom-row button, the hand when chosen)
// Is the touch (layout coordinates) inside the rectangle?
bool Hit(const PadInput &in, float x, float y, float w, float h);
std::string Msg(GameCore &game, int id, const char *fallback);

}  // namespace ffd::game::menu
