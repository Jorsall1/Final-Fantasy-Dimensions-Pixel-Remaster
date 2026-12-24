// menu_t26.h -- THE T26 STYLE's drawing pieces (PHASE2.md section 3; the field menu's top page, Milestone 151, is the guide), shared by
// every menu page redrawn in it (Milestone 152: Item, Magic/Skills, Ability, Job, Equipment, the formation, Status). Places are in i-mode
// pixels on the 320 x 192 screen (one i-mode pixel = 2 x 2 layout pixels) from the page's origin:
//   Box      the jar's window box (game/imode_window.h) on black
//   Text     the port's pixel font, its 1-px black shadow, i-mode's colours (the verified view's)
//   Chosen   the chosen row: its text in black at (x, y), in yellow 248,248,0 at (x - 1, y - 1), the i-mode hand at (x - 17, y - 5)
//            (in a top bar, T34: the hand's top never above the bar's fill -- it never stands on the frame)
//   Line     a 1-px grey 808080 line between the rows of different members / records
// FFD_T26_CANARY=yellow: the chosen rows without their yellow (tools/imode_menu/check_t26.py and check_pages.py must fail).
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <string>
#include <vector>

#include "game/game_core.h"
#include "render/gles1_renderer.h"

namespace ffd::game::t26 {

bool Canary(const char *name);  // FFD_T26_CANARY == name

class Paint {
public:
    Paint(GameCore &game, float ox, float oy, int32_t age) : game_(game), ox_(ox), oy_(oy), age_(age) {}
    mutable bool flat = false;  // the chosen copy one px left only, not up (Milestone 221: rows without a free line; T57 (a))
    float X(float ix) const { return ox_ + 2.f * ix; }
    float Y(float iy) const { return oy_ + 2.f * iy; }
    GameCore &game() const { return game_; }
    void Box(float ix, float iy, float iw, float ih) const;
    void Text(const std::string &t, float ix, float iy, const render::Color &c) const;
    // T105 (Milestone 181): one line in `iw` i-mode px of room -- as it is when it fits, else clipped and scrolled (game/text_room FitLine)
    void Fit(const std::string &t, float ix, float iy, float iw, const render::Color &c) const;
    // Milestone 221 (PHASE3.md JAPANESE'S OWN PICTURES): the heading of the job's abilities / the set ones: in Japanese i-mode's own picture of
    // the word (icon_all; its menu code o.a(m, int, int, int) draws them over these two lists), else the text.
    void AbilityHead(const std::string &t, float ix, float iy, const render::Color &c) const;
    void Right(const std::string &t, float ixr, float iy, const render::Color &c) const;  // right-aligned at ixr
    // Black + yellow + the hand; hand_ix: the row's start when an icon stands before the text (the hand at hand_ix - 17).
    void Chosen(const std::string &t, float ix, float iy, float hand_ix = -1.f) const;
    void Hand(float ix, float iy, int32_t alpha = 0xff) const;                            // the hand of a text at (ix, iy)
    void Line(float ix0, float iy, float ix1) const;
    void Icon(int32_t icon, float ix, float iy) const;  // a system icon, its top left one i-mode pixel above the text's
    // A text, chosen (cursor 1), with a dimmed hand (cursor > 1: the hand's alpha) or plain.
    void Row(const std::string &t, float ix, float iy, const render::Color &c, int32_t cursor, float hand_ix = -1.f) const;
    // T105 (Milestone 184): the same in `iw` i-mode px of room -- a longer text clipped there, the chosen row's scrolled (textroom::Marquee)
    void RowFit(const std::string &t, float ix, float iy, float iw, const render::Color &c, int32_t cursor, float hand_ix = -1.f) const;
    static float W(const std::string &t);  // the text's width in i-mode pixels
    // T168: a list longer than its window -- the battle lists' arrows in a column of their own at the window's right end: up on the first
    // row (y0) while entries are hidden above, down on the last (y1) while some are hidden below. kArrowCol: how far what stands there moves left.
    static constexpr float kArrowCol = 9.f;
    static bool Arrows(int entries, int shown);  // whether a list of `entries` with `shown` in view has the column
    void ListArrows(bool up, bool down, float y0, float y1) const;
    // TEXT ROOM (PHASE2.md section 3, M156): the step to the next line -- 11 i-mode px after a line with a descender, 9 after one
    // without (the ink of two lines never touches: 1 free px between them, shadows included).
    static float Step(const std::string &t);
    // The text in lines of at most `width` i-mode pixels, broken at spaces (a word longer than the line stands alone).
    static std::vector<std::string> Wrap(const std::string &t, float width);

private:
    GameCore &game_;
    float ox_, oy_;
    int32_t age_;
    mutable float bar_top_ = -1e9f;  // T34: the fill's top of the last box when it was a top bar (the hand stays inside it)
};

// i-mode's white (most texts) and grey 808080 (what cannot be chosen; the port's own hint lines).
render::Color White();
render::Color Grey();

}  // namespace ffd::game::t26
