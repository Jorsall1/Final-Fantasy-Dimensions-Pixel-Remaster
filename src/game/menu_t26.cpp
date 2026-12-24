// menu_t26.cpp -- see menu_t26.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: ENHANCEMENT THE T26 STYLE's drawing pieces (PHASE2.md section 3): the port's menu look, no game logic

#include "game/menu_t26.h"
#include "game/text_room.h"

#include <algorithm>
#include <utility>
#include <set>
#include <cstdio>
#include <cmath>

#include <cstdlib>
#include <cstring>
#include <string>

#include "game/hand_cursor.h"
#include "game/imode_sys.h"
#include "game/imode_window.h"
#include "game/lang.h"
#include "game/menu_place_log.h"
#include "game/menu_view_live.h"

namespace ffd::game::t26 {

namespace {
constexpr int kScale = 2;  // the pixel font's scale: one font pixel = one i-mode pixel
const render::Color kShadow{0.f, 0.f, 0.f, 1.f}, kBlack{0.f, 0.f, 0.f, 1.f}, kYellow{248.f / 255.f, 248.f / 255.f, 0.f, 1.f};
const render::Color kNone{0.f, 0.f, 0.f, 0.f};
}  // namespace

// PARITY: ENHANCEMENT test switch
bool Canary(const char *name) {
    static const char *c = std::getenv("FFD_T26_CANARY");
    return c && !std::strcmp(c, name);
}

// PARITY: ENHANCEMENT colours (i-mode's: tools/imode_menu/README.md "Text colours")
render::Color White() { return imode::Argb(imode::kTextWhite); }
render::Color Grey() { return imode::Argb(imode::kTextGrey); }

// PARITY: ENHANCEMENT i-mode's window box (game/imode_window.h)
void Paint::Box(float ix, float iy, float iw, float ih) const {
    placelog::Win(X(ix), Y(iy), 2.f * iw, 2.f * ih);
    imode::DrawBox(game_, X(ix), Y(iy), 2.f * iw, 2.f * ih);
    int bx = 0, by = 0, bw = 0, bh = 0;
    imode::BoxRect(X(ix), Y(iy), 2.f * iw, 2.f * ih, &bx, &by, &bw, &bh);
    bar_top_ = imode::IsTopBar(by, bh) ? iy + 4.f : -1e9f;  // (the hand cell draws one row above its place)
}

// PARITY: ENHANCEMENT the port's pixel font at its size, i-mode's colour
void Paint::Text(const std::string &t, float ix, float iy, const render::Color &c) const {
    if (!t.empty()) game_.assets().font.Draw(t, X(ix), Y(iy), kScale, c, kShadow);
}

// PARITY: ENHANCEMENT (Milestone 181, T105) THE ONE RULE for a text too long for its room
void Paint::Fit(const std::string &t, float ix, float iy, float iw, const render::Color &c) const {
    if (t.empty()) return;
    const double seconds = (static_cast<double>(age_) + game_.clock().fraction()) / 30.0;
    textroom::FitLine(game_.assets().font, game_.window_height(), game_.view(), t, X(ix), Y(iy), 2.f * iw, kScale, c, kShadow, seconds);
}

// PARITY: ENHANCEMENT
void Paint::Right(const std::string &t, float ixr, float iy, const render::Color &c) const { Text(t, ixr - W(t), iy, c); }

// PARITY: ENHANCEMENT THE T26 STYLE's chosen row
void Paint::Chosen(const std::string &t, float ix, float iy, float hand_ix) const {
    const render::BitmapFont &font = game_.assets().font;
    font.Draw(t, X(ix), Y(iy), kScale, kBlack, kNone);
    if (!Canary("yellow")) font.Draw(t, X(ix) - 2.f, Y(iy) - (flat ? 0.f : 2.f), kScale, kYellow, kNone);
    Hand(hand_ix >= 0.f ? hand_ix : ix, iy);
}

// PARITY: ENHANCEMENT the i-mode hand (verified bob / blink: game/hand_cursor)
void Paint::Hand(float ix, float iy, int32_t alpha) const {
    const float hy = std::max(iy - 5.f, bar_top_);  // (T34, Milestone 154: never on a top bar's frame)
    placelog::Hand(X(ix - 17.f), Y(hy));
    static const bool barlog = std::getenv("FFD_TOPBAR_LOG") != nullptr;
    if (barlog && bar_top_ > -1e8f) {  // the hand's cell with its bob (check_topbars.py skips it), once per place
        static std::set<std::pair<int, int>> seen;
        const int hx = static_cast<int>(std::floor(X(ix - 17.f) * 0.5f)), hyi = static_cast<int>(std::floor(Y(hy) * 0.5f));
        if (seen.insert({hx, hyi}).second) std::printf("imodebar-hand: %d %d 22 18\n", hx - 2, hyi - 1);
    }
    cursor::DrawListHand(game_, X(ix - 17.f), Y(hy), age_, alpha == 0xff, alpha);
}

// PARITY: ENHANCEMENT
void Paint::Row(const std::string &t, float ix, float iy, const render::Color &c, int32_t cursor, float hand_ix) const {
    if (cursor == 1) return Chosen(t, ix, iy, hand_ix);
    Text(t, ix, iy, c);
    if (cursor > 1) Hand(hand_ix >= 0.f ? hand_ix : ix, iy, cursor);
}

// PARITY: ENHANCEMENT (Milestone 184, T105's rule on the list rows) a row too long for its room: clipped, the chosen one scrolled
void Paint::RowFit(const std::string &t, float ix, float iy, float iw, const render::Color &c, int32_t cursor, float hand_ix) const {
    const float w = W(t) + 1.f;  // (the shadow's column)
    static const bool frozen = [] { const char *e = std::getenv("FFD_T105_CANARY"); return e && std::string(e) == "rows"; }();
    if (w <= iw || iw <= 0.f || frozen) return Row(t, ix, iy, c, cursor, hand_ix);
    const double seconds = (static_cast<double>(age_) + game_.clock().fraction()) / 30.0;
    const float off = cursor == 1 ? std::floor(textroom::Marquee(2.f * w, 2.f * iw, textroom::Since(t, ix, iy, seconds)) * 0.5f) : 0.f;  // (T138)
    textroom::ClipBegin(game_.window_height(), game_.view(), X(ix) - 2.f, Y(iy), 2.f * iw + 2.f);  // (the yellow copy's column)
    if (cursor == 1) {
        const render::BitmapFont &font = game_.assets().font;
        font.Draw(t, X(ix - off), Y(iy), kScale, kBlack, kNone);
        if (!Canary("yellow")) font.Draw(t, X(ix - off) - 2.f, Y(iy) - (flat ? 0.f : 2.f), kScale, kYellow, kNone);
    } else {
        Text(t, ix, iy, c);
    }
    textroom::ClipEnd();
    if (cursor >= 1) Hand(hand_ix >= 0.f ? hand_ix : ix, iy, cursor == 1 ? 0xff : cursor);
}

// PARITY: ENHANCEMENT i-mode's grey line between the rows (class c's battle window)
void Paint::Line(float ix0, float iy, float ix1) const {
    placelog::Line(X(ix0), Y(iy), X(ix1), Y(iy));
    render::FillRect(X(ix0), Y(iy), 2.f * (ix1 - ix0 + 1.f), 2.f, Grey());
}

// PARITY: ENHANCEMENT i-mode's picture of a Japanese heading (FFD_JA_ART_CANARY=1, tests: shown in the other languages instead -> block ja_art)
void Paint::AbilityHead(const std::string &t, float ix, float iy, const render::Color &c) const {
    static const bool canary = std::getenv("FFD_JA_ART_CANARY") != nullptr, log = std::getenv("FFD_CARD_LOG") != nullptr;
    const GameAssets &a = game_.assets();
    const render::Texture *art = a.imode_art && (a.language == fs::Language::Japanese) != canary ? syspic::SheetArt(a, 0) : nullptr;
    const bool job = t == a.messages.Get(0, 466, a.language), set = t == a.messages.Get(0, 24, a.language);
    if (!art || (!job && !set)) return Text(t, ix, iy, c);
    render::DrawSpriteRegion(*art, job ? render::Rect{96, 40, 62, 8} : render::Rect{96, 48, 40, 8}, X(ix), Y(iy), 2.f);
    textroom::Icon(X(ix), Y(iy), job ? 124.f : 80.f, 16.f);
    if (log) syspic::CardLog(job ? "icon_all job" : "icon_all ability");
}

// PARITY: ENHANCEMENT
void Paint::Icon(int32_t icon, float ix, float iy) const { DrawMenuIcon(game_, icon, X(ix), Y(iy - 1.f)); }

// PARITY: ENHANCEMENT (T168) (FFD_T168_CANARY=off, tests: no list has arrows, the pages as before T168 -> the English lock compares them)
bool Paint::Arrows(int entries, int shown) {
    static const bool off = [] { const char *c = std::getenv("FFD_T168_CANARY"); return c && std::string(c) == "off"; }();
    return entries > shown && !off;
}

// T168 (user 2026-12-23): i-mode's arrows as the battle's bar lists draw them (BattleSystem::DrawBarList: icons 6 / 7 up, 4 / 5 down, white / black,
// 8 ticks each). FFD_T168_LOG=1 (tests): a line per change; FFD_T168_CANARY=both: both always drawn.
// PARITY: ENHANCEMENT (T168) drawing only
void Paint::ListArrows(bool up, bool down, float y0, float y1) const {
    static const bool log = std::getenv("FFD_T168_LOG") != nullptr;
    static const bool both = [] { const char *c = std::getenv("FFD_T168_CANARY"); return c && std::string(c) == "both"; }();
    if (both) up = down = true;
    const bool lit = ((age_ >> 3) & 1) == 0;
    if (up) Icon(lit ? 6 : 7, 301.f, y0 + 2.f);
    if (down) Icon(lit ? 4 : 5, 301.f, y1 + 2.f);
    if (log) {
        static int last = -1;
        const int now = (up ? 1 : 0) + (down ? 2 : 0) + (lit ? 4 : 0);
        if (now != last) std::printf("t168: up %d down %d lit %d\n", up ? 1 : 0, down ? 1 : 0, lit ? 1 : 0), last = now;
    }
}

// PARITY: ENHANCEMENT
float Paint::W(const std::string &t) { return static_cast<float>(render::BitmapFont::TextWidth(t, kScale)) * 0.5f; }

// PARITY: ENHANCEMENT
float Paint::Step(const std::string &t) {
    int l = 0, top = 0, r = 0, b = 0;
    return render::BitmapFont::InkBox(t, &l, &top, &r, &b) && b > 6 ? 11.f : 9.f;
}

// PARITY: ENHANCEMENT the port's line breaking of a long help text (no text is cut or shrunk)
std::vector<std::string> Paint::Wrap(const std::string &t, float width) {
    if (lang::BreakAnywhere()) return t.empty() ? std::vector<std::string>{} : lang::Wrap(t, 2.f * width);
    std::vector<std::string> out;
    std::string line, word;
    const auto flush_word = [&] {
        if (word.empty()) return;
        const std::string joined = line.empty() ? word : line + " " + word;
        if (!line.empty() && W(joined) > width) out.push_back(line), line = word;
        else line = joined;
        word.clear();
    };
    for (const char ch : lang::Glue(t)) {
        if (ch == ' ' || ch == '\n') {
            flush_word();
            if (ch == '\n' && !line.empty()) out.push_back(line), line.clear();
        } else {
            word += ch;
        }
    }
    flush_word();
    if (!line.empty()) out.push_back(line);
    return out;
}

}  // namespace ffd::game::t26
