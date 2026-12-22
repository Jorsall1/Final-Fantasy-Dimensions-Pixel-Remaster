// field_menu_name.cpp -- the name input's text field and page (MenuClass::NameInputFunc, VERIFIED in emu_flow, decides; its
// prompt and name: DrawNameInput's view). Android opens the system keyboard for the name (MtxTextInputControl); here a letter
// grid for the pad and the PC's keyboard stand for it: up to six characters, as StartInput asks.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: ENHANCEMENT the pad's letter grid (the name's rules are the verified page's)

#include <algorithm>
#include <cmath>
#include <string>

#include "audio/sound_system.h"
#include "game/field_menu.h"
#include "game/field_menu_session.h"
#include "game/imode_window.h"
#include "game/menu_draw.h"
#include "platform/platform.h"
#include "render/bitmap_font.h"

namespace ffd::game {

namespace {

using platform::Key;

constexpr int kCols = 13;
constexpr const char *kGrid[] = {"ABCDEFGHIJKLM", "NOPQRSTUVWXYZ", "abcdefghijklm", "nopqrstuvwxyz", "0123456789.-'"};
constexpr int kRows = static_cast<int>(sizeof(kGrid) / sizeof(kGrid[0]));
constexpr const char *kCmds[] = {"Space", "Delete", "Default", "OK"};
constexpr int kCmdCount = 4;
constexpr size_t kMax = 6;  // StartInput(the name, 6)
const render::Color kChosenYellow{248.f / 255.f, 248.f / 255.f, 0.f, 1.f};  // (THE T26 STYLE's chosen yellow)

}  // namespace

// MtxTextInputControl::StartInput(+0x5b0, 6): the hand starts at OK.
void StartLetters(PageSession &s) {
    s.letters.text = reinterpret_cast<const char *>(s.menu.m.data() + 0x5b0);
    s.letters.end = false;
    s.letters.row = kRows, s.letters.col = kCmdCount - 1;
    platform::SetTextInput(true);
}

// MtxTextInputControl::Update: the keys.
void TickLetters(GameCore &game, PageSession &s) {
    PageSession::Letters &l = s.letters;
    PadInput &in = game.input();
    const auto add = [&](char c) {
        if (l.text.size() >= kMax) return game.PlayUi(audio::UiSound::Failed);
        if (c == ' ' && l.text.empty()) return;  // no leading space
        l.text += c;
        game.PlayUi(audio::UiSound::Select);
    };
    const auto erase = [&] {
        if (l.text.empty()) return game.PlayUi(audio::UiSound::Failed);
        l.text.pop_back();
        game.PlayUi(audio::UiSound::Cancel);
    };
    const auto leave = [&](int32_t pick) {
        while (!l.text.empty() && l.text.back() == ' ') l.text.pop_back();
        l.end = true;
        l.pick = pick;
    };
    for (const char c : in.typed()) add(c);  // (Enter = OK, Backspace = Delete)
    const bool left = in.Repeat(Key::Left);
    if (in.Repeat(Key::Up) || in.Repeat(Key::Down)) {
        l.row = (l.row + (in.Repeat(Key::Up) ? kRows : 1)) % (kRows + 1);
        if (l.row == kRows) l.col = std::min(l.col, kCmdCount - 1);
        game.PlayUi(audio::UiSound::Select);
    } else if (left || in.Repeat(Key::Right)) {
        const int n = l.row == kRows ? kCmdCount : kCols;
        l.col = (l.col + (left ? n - 1 : 1)) % n;
        game.PlayUi(audio::UiSound::Select);
    }
    if (in.Repeat(Key::Cancel)) erase();
    if (in.Pressed(Key::Menu)) return leave(0x162);
    if (in.Pressed(Key::Start)) return leave(0x163);
    if (!in.Pressed(Key::Confirm)) return;
    if (l.row < kRows) return add(kGrid[l.row][l.col]);
    switch (l.col) {
        case 0: return add(' ');
        case 1: return erase();
        case 2: return leave(0x162);
        default: return leave(0x163);
    }
}

void FieldMenu::DrawNamePage(GameCore &game, const MenuView &v, float ox, float oy) const {
    const PageSession::Letters &l = pages_->letters;
    render::BitmapFont::CountCursors(false);  // (the keyboard's letters stand alone)
    const render::BitmapFont &font = game.assets().font;
    const bool open = Word(0x40) == 1;
    const std::string name = open ? l.text : std::string(reinterpret_cast<const char *>(pages_->menu.m.data() + 0x5b0));
    const imode::FrameScreen screen("name");
    menu::Clear(game);
    // (M155, TEXT ROOM AND ONE FONT: the question's lines 22 apart from 14 under the box's top -- 6 i-mode px from the side frames --,
    //  the name's row under them, the box as tall as its lines; the letters' grid under it, the keys' hint in two lines below)
    std::string words;  // the question, its lines broken for the port's font
    for (const int32_t id : {0x15d, 0x15e})
        if (const MenuView::Entry *e = v.Find(id))
            for (const std::string &t : e->text) words += OneLine(t) + " ";
    std::vector<std::string> lines{""};
    for (size_t at = 0; at < words.size();) {
        const size_t end = std::min(words.find(' ', at), words.size());
        const std::string word = words.substr(at, end - at);
        if (!lines.back().empty() && menu::TextW(lines.back() + " " + word) > 560.f) lines.emplace_back();
        if (!word.empty()) lines.back() += (lines.back().empty() ? "" : " ") + word;
        at = end + 1;
    }
    // (T77, Milestone 176: the member's picture at the i-mode size -- 24 i-mode px tall -- beside the name's row, under the question's
    //  last line with 2 free i-mode px; the box grown to hold it with 3 free px over its frame. M155's box was name_top + 34 with the
    //  picture at 0.6.)
    const float name_top = 14.f + 22.f * static_cast<float>(lines.size()) + 4.f + 14.f, box_h = name_top + 46.f;
    DrawBox(game, ox + 20.f, oy, 600.f, box_h);
    float ly = oy + 24.f;
    for (const std::string &t : lines) PutText(game, t, ox + 38.f, ly, 564.f, menu::kWhite), ly += 22.f;
    for (const FieldMenuMember &m : members_)
        if (m.member == Word(0x5e0) && portrait_) portrait_(m.image, ox + 180.f, oy + name_top + 14.f, 1.f, 0);
    constexpr float kSlot = 26.f, kCell = 38.f, kLine = 30.f;
    const size_t slots = std::max(kMax, name.size());  // (a default name may be longer)
    const float nx = ox + 220.f;
    for (size_t i = 0; i < slots; ++i) {  // one box a letter, the next one blinking
        const float sx = nx + kSlot * static_cast<float>(i);
        const bool next = open && i == name.size() && (l.age / 8) % 2 == 0;
        render::FillRect(sx + 3.f, oy + name_top + 20.f, kSlot - 6.f, 2.f, next ? kChosenYellow : menu::kGrey);
        if (i >= name.size()) continue;
        const std::string ch(1, name[i]);
        font.Draw(ch, std::floor(sx + (kSlot - menu::TextW(ch)) * 0.5f), oy + name_top, menu::kFont, menu::kWhite, menu::kShadow);
    }
    // (C3, Milestone 185: the hand never disappears -- on a letter row it stands in the grid's left margin pointing at the row, the
    //  chosen letter yellow; the grid 40 layout px in from the box so the hand clears the frame and the first letter)
    const float gx = ox + 80.f;
    float y = oy + box_h + 10.f;
    const float grid_h = kLine * static_cast<float>(kRows) + 20.f + 28.f;
    DrawBox(game, ox + 40.f, y - 6.f, 560.f, grid_h);
    // (THE T26 STYLE, M153: the chosen letter / command black + yellow one i-mode pixel up-left; a letter's own hand would cover its
    //  neighbour in the 19 i-mode px grid: its row's hand stands in the margin (M185); the commands below have theirs)
    const auto cell = [&](const std::string &t, float x, float w, bool sel, bool hand) {
        const float tx = std::floor((x + (w - menu::TextW(t)) * 0.5f) * 0.5f) * 2.f, ty = y + 8.f;
        if (!sel) return font.Draw(t, tx, ty, menu::kFont, menu::kWhite, menu::kShadow);
        font.Draw(t, tx, ty, menu::kFont, {0.f, 0.f, 0.f, 1.f}, {0.f, 0.f, 0.f, 0.f});
        font.Draw(t, tx - 2.f, ty - 2.f, menu::kFont, kChosenYellow, {0.f, 0.f, 0.f, 0.f});
        if (hand) DrawHand(game, tx - 3.f, ty + 6.f, 1);
    };
    for (int r = 0; r < kRows; ++r, y += kLine) {
        for (int c = 0; c < kCols; ++c)
            cell(std::string(1, kGrid[r][c]), gx + kCell * static_cast<float>(c), kCell, open && l.row == r && l.col == c, false);
        if (open && l.row == r) DrawHand(game, gx - 2.f, y + 14.f, 1);
    }
    constexpr float kCmdW = kCell * kCols / kCmdCount;
    for (int c = 0; c < kCmdCount; ++c) cell(kCmds[c], gx + kCmdW * static_cast<float>(c), kCmdW, open && l.row == kRows && l.col == c, true);
    PutText(game, "Type, or pick letters.", ox + 56.f, oy + box_h + 4.f + grid_h + 16.f, 528.f, menu::kGrey);
    // (T106, Milestone 181: no key-hint line -- the keys are the Controls page's; the grid's commands do the same)
    render::BitmapFont::CountCursors(true);
}

}  // namespace ffd::game
