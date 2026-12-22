// menu_place_log.h -- tests (Milestone 138, PHASE2.md section 3 "LAYOUT STAYS, LOOK CHANGES"): FFD_MENU_PLACE=1 prints, once each, every
// window, text and hand a menu page draws, relative to the page's origin (layout pixels):
//   place: <page> win  x y w h               a window (its look: game/imode_window.h)
//   place: <page> hand x y                   the hand's place (before its bob)
//   place: <page> text x y RRGGBB s|p <text>  a text's top left corner, its colour, s = with a drop shadow, p = plain
// tools/imode_menu/check_place.py compares a page's places before / after its i-mode look (equal; windows within one i-mode pixel) and
// checks its texts' colours against the i-mode code's (no shadow).
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <string>

namespace ffd::game::placelog {

bool On();
// From here to End(): the page's tag (e.g. "0.0": MenuClass +0x10 and its sub mode) and origin; the texts drawn are logged.
void Begin(const std::string &page, float ox, float oy);
void End();
void Win(float x, float y, float w, float h);
void Hand(float x, float y);
// (Milestone 151, T26) a portrait ("pic <image> x y <scale>": its centre) and a 1-px line ("line x0 y0 x1 y1").
void Pic(int image, float x, float y, float scale);
void Line(float x0, float y0, float x1, float y1);

}  // namespace ffd::game::placelog
