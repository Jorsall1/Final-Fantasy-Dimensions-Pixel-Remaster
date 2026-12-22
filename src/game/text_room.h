// text_room.h -- PHASE2.md section 3, TEXT ROOM AND ONE FONT (user 2026-12-17; Milestone 154): the check of every text drawn inside an
// i-mode window, from the draw itself (a test log; it changes no drawing):
//   (1) room: the text's ink (its 1-px shadow included) at least 6 i-mode px from the side frames' inner lines and 3 from the top / bottom
//       ones: ink left >= x + 9, right <= x + w - 10, top >= y + 6, bottom <= y + h - 7 (the window x y w h in i-mode px; the frame's
//       3 lines are x .. x + 2, so 6 free px are x + 3 .. x + 8);
//   (2) no line touches another: two different texts of one window whose ink boxes overlap or touch (a chosen row's yellow copy over its
//       black one is the same text: not a pair; pieces of one line -- the same top +-1 -- may stand side by side but not overlap);
//   (3) one font, one size: every text at one font pixel = one i-mode pixel (the font's scale 2 under no shrinking transform).
// A text belongs to the last window drawn before it in the same frame that holds its ink's centre; texts outside every window (the
// battlefield's numbers, the Android screens) are not checked.
// FFD_TEXTROOM_LOG=1: each different violation once, "textroom: <screen> room|touch|scale '<text>' ink l t r b win x y w h", and at the end
// "textroom: N texts in windows, M violations" (tools/imode_menu/check_frames.py textroom: 0 violations over every run).
// Canaries (FFD_TEXTROOM_CANARY): small = the shop's help line at the small size, frame = the shop's title 1 i-mode px into the frame.
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "render/bitmap_font.h"
#include "render/gles1_renderer.h"

namespace ffd::game::textroom {

bool On();  // FFD_TEXTROOM_LOG
bool Canary(const char *name);
void NoCentreNext();
// C2 (Milestone 190): the next window may stand empty by the game's own state -- a list with no entries (an empty bag, no spells), a
// description of an empty slot, a page's stats with nothing chosen: C2's "empty" rule leaves it out (the callers name why).
void MayBeEmptyNext();  // T39: the next window's text block moves (a scroll): not checked for centring
// T77 (Milestone 176): a member picture drawn on a page (layout px, before the pushed scales; `px` = layout px per picture px; `imode`: from an
// i-mode sheet). Checked at EndFrame: "picandroid" (not an i-mode sheet), "picscale" (not one picture px = one i-mode px), "picframe" (over its
// window's frame or out of it), "picover" (over another picture of its window), "picoutside" (in no window on a menu / save page).
void Picture(float x, float y, float w, float h, float px, bool imode, std::string_view source);
// C2 (Milestone 190, PHASE2.md THE AUTOMATIC CHECKERS): the rectangle log's other boxes (layout px, before the pushed scales): a hand
// cursor's cell (game/hand_cursor) and a system icon's drawn box (DrawMenuIcon: item / spell / equipment marks). Checked at EndFrame by
// the layout rules: "handover" (a hand over a text's ink or an icon), "empty" (a window with nothing in it), "winover" (two windows that
// overlap without one holding the other), "rows" (the rows of one list column not evenly spaced). Canaries: FFD_C2_CANARY.
void Hand(float x, float y, float w, float h);
void Icon(float x, float y, float w, float h);
// An i-mode window drawn (i-mode px, absolute) on `screen`.
void Window(int x, int y, int w, int h, const char *screen);
// The end of a frame: check its texts, forget its windows.
void EndFrame(uint64_t tick);  // (the logic tick: C2's "empty" counts ticks)
// T105 (Milestone 181, PHASE2.md): THE ONE RULE for a text too long for its window's room -- one line, never wrapped out of the window,
// never squeezed: drawn clipped to [x, x + room) (layout px) and scrolled side to side by Marquee(): held 1 s at its start, then 20
// i-mode px a second to its end, held 1 s, back to the start. `seconds`: the presentation time (smooth at the display rate; the logic
// untouched). A text that fits is drawn as it is. The check (FFD_TEXTROOM_LOG) sees the clipped ink only. FFD_T105_CANARY=frozen: no
// scroll; =wrap: the old wrap (the caller's) -> block t105 fails.
float Marquee(float text_w, float room_w, double seconds);
// (Milestone 184, T72) FitLine's clip for a caller that draws the text itself (a chosen row's black and yellow copies): ClipBegin ..
// draws .. ClipEnd; the check sees the clipped ink.
void ClipBegin(int win_h, const render::Viewport &vp, float x, float y, float room_w);
void ClipEnd();
// T110 / T117 (Milestone 193, PHASE2.md "THE BAR'S LISTS"): a text cut between two WHOLE letters -- never part of a glyph at either
// edge. Glyphs(t): its letters (UTF-8 aware); Letters(t, from, n): letters from .. from + n; LetterShift(over, seconds): the scroll in
// whole letters for a text `over` letters longer than its room: held 1 s at its start, one letter each 0.3 s (12 px at T105's 40 px a
// second) to its end, held 1 s, back to the start (the presentation clock, the same at every frame rate).
int Glyphs(std::string_view t);
std::string Letters(std::string_view t, int from, int n);
int LetterShift(int over, double seconds);
// T138 (Milestone 197, PHASE2.md: "when you move the cursor over something that scrolls, it should start at the beginning of the line"):
// THE ONE CLOCK of a scrolling / paged text. `seconds` = the caller's own clock; returns the time since this text -- its words and its
// place -- began to scroll in an unbroken run of drawn frames (a frame without it, a new text or a new place starts it again at 0). Every
// Marquee / LetterShift / help-page caller asks it only while its text scrolls (the chosen row, the hovered entry, the help line).
// FFD_T138_CANARY=global: the caller's clock as it is (the old way: mid-scroll when the hand comes) -> block t138 fails.
double Since(const std::string &text, float x, float y, double seconds);
void FitLine(const render::BitmapFont &font, int win_h, const render::Viewport &vp, const std::string &text, float x, float y, float room_w,
             int scale, const render::Color &color, const render::Color &shadow, double seconds);

}  // namespace ffd::game::textroom
