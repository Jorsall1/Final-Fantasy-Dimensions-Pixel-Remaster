// live_dialog.cpp -- see live_dialog.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: GLUE-ADAPTER the verified dialog's outside calls on the pad; the placing is the port's

#include "game/live_dialog.h"
#include "game/lang.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "game/imode_window.h"
#include "game/menu_draw.h"
#include "game/menu_view_live.h"
#include "game/unhandled.h"

namespace ffd::game {

namespace {

using platform::Key;
namespace sf = saveflow;

constexpr float kX = 120.f, kW = 400.f, kLine = 22.f;  // (M155, TEXT ROOM: 11 i-mode px a line)
constexpr int kMsgYes = 1, kMsgNo = 2;

struct Box {
    float y, h, buttons, text;
    std::vector<std::string> lines;
};

// The window's height follows its text; its middle is the original's (y 176). T39 (Milestone 158): the text block -- with the Yes / No
// row below it -- centred up and down (3 i-mode px lower: 9 / 10 px of room above / below the lines' cells); b.text = the first line's y.
Box Place(const std::string &text, bool yes_no) {
    Box b;
    b.lines = menu::WrapText(text, kW - 40.f);  // (M155: 6 i-mode px and the shadow beside the frames)
    const float t = static_cast<float>(b.lines.size()) * kLine;
    b.h = t + (yes_no ? 74.f : 36.f);
    b.y = std::max(4.f, 176.f - b.h * 0.5f);
    const float down = 6.f;
    b.text = b.y + 24.f + down;
    b.buttons = b.y + 22.f + t + down;
    return b;
}

}  // namespace

int32_t DialogPick(GameCore &game, const std::string &text, int *cursor) {
    PadInput &in = game.input();
    if (in.TouchPressed()) {
        const float y = Place(text, true).buttons;
        if (menu::Hit(in, kX + kW * 0.5f - 130.f, y, 120.f, 34.f)) return 1;
        if (menu::Hit(in, kX + kW * 0.5f + 10.f, y, 120.f, 34.f)) return 2;
    }
    if (in.Repeat(Key::Left) || in.Repeat(Key::Right) || in.Repeat(Key::Up) || in.Repeat(Key::Down)) {
        *cursor ^= 1;
        game.PlaySe(1);
    }
    return in.Pressed(Key::Confirm) ? *cursor + 1 : 0;
}

void DrawLiveDialog(GameCore &game, const sf::State &flow, const std::string &text, int cursor, int age) {
    menucls::Dialog d;
    d.type = flow.dlg_type;
    d.dim = flow.dlg_b != 0;
    d.text = text;
    const bool yes_no = d.type == 1;
    const MenuView v = RecordDialog(game, d, age);
    const render::Viewport &vp = game.view();
    if (d.dim) render::FillRect(0.f, 0.f, static_cast<float>(vp.vw), static_cast<float>(vp.vh), {0.f, 0.f, 0.f, 0.5f});
    const imode::FrameScreen screen("dialog");
    menu::Origin(game);
    // (user 2026-12-22: Japanese and Chinese break after any character, so there the text's own line ends stay -- the view has them as spaces,
    //  and a word was cut in two)
    const Box b = Place(lang::BreakAnywhere() ? text : v.loose_text(), yes_no);
    menu::Box(game, kX, b.y, kW, b.h);
    float y = b.text;
    for (const std::string &line : b.lines) menu::TextCentre(game, line, 320.f, y, kW - 20.f), y += kLine;
    if (!yes_no) return;
    // (THE T26 STYLE: the two choices as plain text in the dialog's one box; the chosen one black + yellow + the hand)
    const auto choice = [&](int msg, const char *label, float cx, bool on) {
        const std::string t = menu::Msg(game, msg, label);
        const float x = std::floor((cx - menu::TextW(t) * 0.5f) * 0.5f) * 2.f, ty = b.buttons + 8.f;
        if (on) menu::Chosen(game, t, x, ty, age);
        else menu::Text(game, t, x, ty, menu::kWhite);
    };
    choice(kMsgYes, "Yes", 250.f, cursor == 0);
    choice(kMsgNo, "No", 390.f, cursor == 1);
}

// PARITY: GLUE-ADAPTER the VERIFIED dialog flow's outside calls (the pad picks the buttons)
struct LiveDialog::Host final : sf::Host {
    LiveDialog &d;
    GameCore &game;
    Host(LiveDialog &x, GameCore &g) : d(x), game(g) {}
    int32_t Call(sf::Fn fn, std::initializer_list<int32_t> args) override {
        switch (fn) {
            case sf::kReserveSE: game.PlaySe(*args.begin()); return 0;
            case sf::kTouched: return game.input().TouchPressed() ? 1 : 0;
            case sf::kDialogWidget: {
                if (d.flow_.dlg_type != 1) return -1;
                const int32_t item = DialogPick(game, d.text_, &d.cursor_);
                if (item == 1 && d.select_se_ > 0) game.PlaySe(d.select_se_);
                return item;
            }
            case sf::kDialogText: case sf::kDialogButtons: case sf::kDialogWidgetReset: case sf::kDialogWidgetFree: return 0;
            default: return Unhandled("LiveDialog", fn);
        }
    }
};

void LiveDialog::Start(GameCore &game, int32_t type, std::string text, bool dim) {
    text_ = std::move(text);
    cursor_ = age_ = 0;
    select_se_ = 0;
    Host h(*this, game);
    sf::StartDialog(h, flow_, type, -1, -1, false, dim);
}

bool LiveDialog::Tick(GameCore &game) {
    PadInput &in = game.input();
    ++age_;
    flow_.key[1] = (in.Pressed(Key::Confirm) ? 0x100020 : 0) | (in.Pressed(Key::Cancel) || in.Pressed(Key::Menu) ? 0x400000 : 0);
    Host h(*this, game);
    sf::DialogExec(h, flow_);
    return open();
}

}  // namespace ffd::game
