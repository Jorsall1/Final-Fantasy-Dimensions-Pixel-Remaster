// menu_draw.cpp -- see menu_draw.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: ENHANCEMENT the port's menu widgets in i-mode's look (windows = i-mode's box, THE T26 STYLE; CLAUDE.md UI: the layout is the port's)

#include "game/menu_draw.h"
#include "game/lang.h"

#include "game/hand_cursor.h"
#include "game/imode_window.h"
#include "game/menu_place_log.h"

#include <algorithm>
#include <cmath>

namespace ffd::game::menu {

// i-mode's text colours (tools/imode_menu/README.md "Text colours"; colors.py: FFFFFFFF, FF808080, FFFFCC00, FF00E9FF) and THE T26 STYLE's
// 1-px black shadow of the port's font (M153: the port's own colours and its half-black shadow retired).
const render::Color kWhite{1.f, 1.f, 1.f, 1.f};
const render::Color kGrey{128.f / 255.f, 128.f / 255.f, 128.f / 255.f, 1.f};
const render::Color kShadow{0.f, 0.f, 0.f, 1.f};
const render::Color kCyan{0.f, 233.f / 255.f, 1.f, 1.f};
const render::Color kYellow{1.f, 204.f / 255.f, 0.f, 1.f};

namespace {
float g_ox = 0.f, g_oy = 0.f;  // layout origin in the virtual view (Clear), on the i-mode pixel grid
}  // namespace

// PARITY: ENHANCEMENT i-mode's window box (game/imode_window.h) at the port's rectangle (Milestone 153: replaces the old Panel / Pill)
void Box(GameCore &game, float x, float y, float w, float h) {
    placelog::Win(g_ox + x, g_oy + y, w, h);
    imode::DrawBox(game, g_ox + x, g_oy + y, w, h);
}

// PARITY: ENHANCEMENT THE T26 STYLE's 1-px grey 808080 line between the rows of different records (one i-mode pixel = 2 x 2)
void Line(float x0, float y, float x1) {
    const float ax = std::floor((g_ox + x0) * 0.5f) * 2.f, ay = std::floor((g_oy + y) * 0.5f) * 2.f;
    placelog::Line(ax, ay, g_ox + x1, ay);
    render::FillRect(ax, ay, g_ox + x1 - ax, 2.f, kGrey);
}

// PARITY: ENHANCEMENT THE T26 STYLE's chosen row: the text in black at (x, y), in yellow 248,248,0 one i-mode pixel up-left, the hand 17 / 5 i-mode px before it
void Chosen(GameCore &game, const std::string &s, float x, float y, int age, int scale, bool hand) {
    ChosenAt(game, s, g_ox + x, g_oy + y, age, scale, hand, g_ox + 8.f);  // (the hand never over the left frame of a window at the origin)
}

// PARITY: ENHANCEMENT the same at an absolute place of the view
void ChosenAt(GameCore &game, const std::string &s, float x, float y, int age, int scale, bool hand, float hand_min_x) {
    const render::Color black{0.f, 0.f, 0.f, 1.f}, yellow{248.f / 255.f, 248.f / 255.f, 0.f, 1.f}, none{0.f, 0.f, 0.f, 0.f};
    const float ax = std::floor(x), ay = std::floor(y);
    game.assets().font.Draw(s, ax, ay, scale, black, none);
    game.assets().font.Draw(s, ax - 2.f, ay - 2.f, scale, yellow, none);
    if (!hand) return;
    const float hx = std::max(ax - 34.f, hand_min_x);  // (the save list's names stand 40 from the window's left frame)
    placelog::Hand(hx, ay - 10.f);
    cursor::DrawListHand(game, hx, ay - 10.f, age, true, 0xff);
}

// PARITY: ENHANCEMENT the origin of a window drawn over another screen (a dialog): the safe area on the i-mode pixel grid
void Origin(GameCore &game) {
    const render::Viewport &v = game.view();
    g_ox = std::floor(v.safe_x * 0.5f) * 2.f;
    g_oy = std::floor(v.safe_y * 0.5f) * 2.f;
}

// PARITY: ENHANCEMENT i-mode clears the screen black under its menu windows (o.b(Graphics): setColor(FF000000), fillRect)
void Clear(GameCore &game) {
    Origin(game);
    const render::Viewport &v = game.view();
    render::FillRect(0.f, 0.f, static_cast<float>(v.vw), static_cast<float>(v.vh), {0.f, 0.f, 0.f, 1.f});
}

// PARITY: ENHANCEMENT the page's title on the first line of the page's window (its box from y 0: THE T26 STYLE, fewer windows)
void Header(GameCore &game, const std::string &title, bool centred) {
    if (centred) TextCentre(game, title, 320.f, 18.f, 600.f);
    else Text(game, title, 18.f, 12.f);  // (M155: 6 i-mode px from the side frame, 3 under the top one)
}

void Hand(GameCore &game, float x, float cy, int age) {
    cursor::DrawListHand(game, g_ox + x - 31.f, g_oy + cy - 16.f, age);
}

// PARITY: ENHANCEMENT font helper
float TextW(const std::string &s, int scale) { return static_cast<float>(render::BitmapFont::TextWidth(s, scale)); }

// PARITY: ENHANCEMENT font helper
void Text(GameCore &game, const std::string &s, float x, float y, const render::Color &c, int scale) {
    game.assets().font.Draw(s, std::floor(g_ox + x), std::floor(g_oy + y), scale, c, kShadow);
}

// PARITY: ENHANCEMENT font helper
void TextRight(GameCore &game, const std::string &s, float right, float y, const render::Color &c) {
    Text(game, s, right - TextW(s), y, c);
}

// PARITY: ENHANCEMENT font helper
void TextCentre(GameCore &game, const std::string &s, float cx, float cy, float max_w, const render::Color &c) {
    const float w = TextW(s);
    float h = static_cast<float>(render::BitmapFont::kCellH * kFont);
    for (char ch : s) h += ch == '\n' ? static_cast<float>(render::BitmapFont::kCellH * kFont) : 0.f;
    const float k = w > max_w && w > 0.f ? max_w / w : 1.f;
    if (k < 1.f) render::PushScaleAbout(g_ox + cx, g_oy + cy, k);
    Text(game, s, cx - w * 0.5f, cy - h * 0.5f, c);
    if (k < 1.f) render::PopTransform();
}

// PARITY: ENHANCEMENT the list's position inside its window (no box of its own: THE T26 STYLE, no box in a box): grey 808080 arrows,
// a white thumb (i-mode's text colours)
void ScrollBar(float x, float y, float w, float h, int total, int shown, int top) {
    const float ax = std::floor((g_ox + x + w * 0.5f) * 0.5f) * 2.f;
    for (int i = 0; i < 4; ++i) {  // (arrows of whole i-mode pixels)
        const float fi = 2.f * static_cast<float>(i);
        render::FillRect(ax - fi, g_oy + y + 10.f + fi, 2.f * fi + 2.f, 2.f, kGrey);
        render::FillRect(ax - fi, g_oy + y + h - 12.f - fi, 2.f * fi + 2.f, 2.f, kGrey);
    }
    const float ty = y + 22.f, th = h - 44.f;
    const int n = std::max(total, 1);
    const float thumb = std::floor(std::max(12.f, th * static_cast<float>(std::min(shown, n)) / static_cast<float>(n)) * 0.5f) * 2.f;
    const float pos = n > shown ? std::floor((th - thumb) * static_cast<float>(top) / static_cast<float>(n - shown) * 0.5f) * 2.f : 0.f;
    render::FillRect(ax - 4.f, std::floor((g_oy + ty) * 0.5f) * 2.f + pos, 10.f, thumb, kWhite);
}

// PARITY: ENHANCEMENT "Back" (system_message 440) in its own box, bottom right (as T26's Back)
void BackButton(GameCore &game) { BackButton(game, false, 0); }

// PARITY: ENHANCEMENT (T72) the Back button with the hand on it
void BackButton(GameCore &game, bool chosen, int age) { Button(game, kRightButtonX, Msg(game, 440, "Back"), chosen, age); }

// PARITY: ENHANCEMENT (T72 / T111) a bottom-row button at `x`, its label centred, with the hand when chosen
void Button(GameCore &game, float x, const std::string &t, bool chosen, int age) {
    if (!lang::English() && TextW(t) + 54.f > kButtonW) {  // (Milestone 222: "Supprimer": as wide as the hand, the word and its room)
        const float w = std::ceil((TextW(t) + 54.f) * 0.5f) * 2.f, ty = std::floor((kButtonY + kButtonH * 0.5f - static_cast<float>(render::BitmapFont::kCellH * kFont) * 0.5f) * 0.5f) * 2.f;
        Box(game, x, kButtonY, w, kButtonH);
        return chosen ? Chosen(game, t, x + 34.f, ty + 2.f, age, kFont, true) : Text(game, t, x + 34.f, ty, kWhite);
    }
    Box(game, x, kButtonY, kButtonW, kButtonH);
    if (!chosen) return TextCentre(game, t, x + kButtonW * 0.5f, kButtonY + kButtonH * 0.5f, kButtonW - 24.f);
    const float h = static_cast<float>(render::BitmapFont::kCellH * kFont);
    Chosen(game, t, std::floor((x + kButtonW * 0.5f - TextW(t) * 0.5f) * 0.5f) * 2.f, std::floor((kButtonY + kButtonH * 0.5f - h * 0.5f) * 0.5f) * 2.f + 2.f,  // (the yellow copy 1 px up: TEXT ROOM)
           age, kFont, true);
}

// PARITY: ENHANCEMENT rect test
bool Hit(const PadInput &in, float x, float y, float w, float h) {
    const float tx = static_cast<float>(in.touch_x()), ty = static_cast<float>(in.touch_y());
    return tx >= x && tx < x + w && ty >= y && ty < y + h;
}

// PARITY: ENHANCEMENT message lookup
std::string Msg(GameCore &game, int id, const char *fallback) {
    std::string s(game.assets().Msg(id));
    return s.empty() ? std::string(fallback) : s;
}

// A text in lines of at most `w` (pixel font), at its own breaks and at spaces.
// PARITY: ENHANCEMENT font helper
std::vector<std::string> WrapText(const std::string &s, float w) {
    if (lang::BreakAnywhere()) return lang::Wrap(s, w);
    std::vector<std::string> out{""};
    std::string word;
    const auto put = [&] {
        if (word.empty()) return;
        const std::string line = out.back().empty() ? word : out.back() + " " + word;
        if (!out.back().empty() && TextW(line) > w) out.push_back(word);
        else out.back() = line;
        word.clear();
    };
    for (const char c : lang::Glue(s)) {
        if (c == ' ' || c == '\n') put();
        if (c == '\n') out.emplace_back();
        else if (c != ' ') word += c;
    }
    put();
    return out;
}

}  // namespace ffd::game::menu
