// field_menu_view.cpp -- the main menu's pages drawn from the view model (game/menu_view_live.h): every text, number, icon,
// colour and cursor place comes from the verified MenuClass / GameClass draw functions; the placing is the port's.
//   the top page    DrawMainMenu (the buttons, the help, time, gil, the map's name) and DrawMemberInfo (the party)
//   Status          DrawStatus (two pages: the stats; the equipment, abilities and battle commands)
//   Item            DrawItem (the bag, the tabs, the description, who can wear it, the memory editor)
//   Magic/Skills    DrawMagic (the commands, the spells, the help)
//   Ability         DrawAbility (the job's and the set abilities, the list, the help)
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: ENHANCEMENT the port's placing of the verified view model (game/menu_view.cpp, emu_view)

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <tuple>

#include "game/pad_reach.h"
#include "game/field_menu.h"
#include "game/field_menu_session.h"
#include "game/imode_window.h"
#include "game/menu_draw.h"
#include "game/menu_t26.h"

namespace ffd::game {

namespace {

namespace mc = menucls;
using Line = MenuView::Line;

constexpr float kRowH = 26.f, kSmallH = 22.f;
constexpr int kShown = 8;  // a list's rows (StartPage's +0xbf8)

std::string Joined(const std::string &s) { return OneLine(s); }

}  // namespace

// Text at (x, centre y) in the absolute view, shrunk to fit w.
static void PutWith(GameCore &game, const std::string &s, float x, float cy, float w, const render::Color &c, bool right,
                    const render::Color &shadow) {
    if (s.empty() || w <= 0.f) return;
    const float tw = menu::TextW(s), k = tw > w ? w / tw : 1.f;
    if (right) x -= std::min(tw, w);
    if (k < 1.f) render::PushScaleAbout(x, cy, k);
    game.assets().font.Draw(s, std::floor(x), std::floor(cy - 8.f), menu::kFont, c, shadow);
    if (k < 1.f) render::PopTransform();
}
void PutText(GameCore &game, const std::string &s, float x, float cy, float w, const render::Color &c, bool right) {
    PutWith(game, s, x, cy, w, c, right, menu::kShadow);
}
// PARITY: ENHANCEMENT i-mode's text drawing (j.a(String, x, y, flags): one drawString, no shadow)
void PutPlain(GameCore &game, const std::string &s, float x, float cy, float w, const render::Color &c, bool right) {
    PutWith(game, s, x, cy, w, c, right, render::Color{0.f, 0.f, 0.f, 0.f});
}
std::string OneLine(const std::string &s) {
    std::string t = s;
    std::replace(t.begin(), t.end(), '\n', ' ');
    return t;
}
void PutIcon(GameCore &game, int32_t icon, float x, float cy) { DrawMenuIcon(game, icon, std::floor(x), std::floor(cy - 8.f)); }


// FFD_MENU_VIEW=1: the content of a page's view, once for each page and sub mode (run_tests' menu_view).
// PARITY: ENHANCEMENT test log
void LogMenuView(const MenuView &v, int32_t page, int32_t sub) {
    if (reach::On()) {  // (T121, M189: every row the verified view draws, and the one under the hand)
        const std::string tag = std::to_string(page) + "." + std::to_string(sub);
        for (const MenuView::Line &r : v.rows())  // (rows with a text: the empty cells that fill a list's last row are no entries)
            if (!r.text.empty() && !r.text[0].empty()) reach::View(tag, r.kind, r.index, r.cursor == 1);
    }
    static const char *env = std::getenv("FFD_MENU_VIEW");
    // (Milestone 163: FFD_MENU_VIEW=all logs every new content of a page, e.g. a row turned grey after a buy)
    static const bool all = env && !std::strcmp(env, "all");
    static std::set<std::pair<int32_t, int32_t>> seen;
    static std::set<std::string> seen_text;
    // (Milestone 217, T154: FFD_MENU_VIEW=each logs a page's content each time it changes, also one that was seen before)
    static const bool each = env && !std::strcmp(env, "each");
    static std::string last_text;
    if (!env || (!all && !each && !seen.insert({page, sub}).second)) return;
    std::string s;
    const auto put = [&s](const std::string &name, const std::string &text, const std::vector<int32_t> &icon, int32_t color) {
        s += " [" + name + " " + Joined(text);
        for (const int32_t i : icon) s += " #" + std::to_string(i);
        if (color != -1) {
            char b[16];
            std::snprintf(b, sizeof b, " %08x", static_cast<unsigned>(color));
            s += b;
        }
        s += "]";
    };
    for (const auto &[id, e] : v.records())
        if (!v.Text(id).empty() || !e.icon.empty()) put("L" + std::to_string(id), v.Text(id), e.icon, e.color);
    for (const Line &r : v.rows()) {
        std::string t;
        for (const std::string &x : r.text) t += (t.empty() ? "" : " | ") + x;
        if (!t.empty()) put("R" + std::to_string(r.kind) + "." + std::to_string(r.index) + (r.cursor ? "*" : ""), t, r.icon, r.color[0]);
    }
    if (all && !seen_text.insert(std::to_string(page) + "." + std::to_string(sub) + s).second) return;
    if (each) {
        const std::string t = std::to_string(page) + "." + std::to_string(sub) + s;
        if (t == last_text) return;
        last_text = t;
    }
    std::printf("menu: view %d.%d:%s\n", page, sub, s.c_str());
}

// PARITY: GLUE-ADAPTER the page's words for the view model
MenuViewSource FieldMenu::ViewSource(int32_t extra_rows) const {
    MenuViewSource s;
    s.member_name = [this](int32_t id) {
        for (const FieldMenuMember &m : members_)
            if (m.member == id) return m.name;
        return std::string();
    };
    s.story = [this](int32_t n) { return place_name_ ? place_name_(n) : std::string(); };
    s.map_name = map_name_;
    s.play_seconds = play_seconds_;
    s.ticks = age_;
    s.save_enabled = save_allowed_;
    s.extra_rows = extra_rows;
    s.name_prompt = name_input_.prompt;
    return s;
}

// The top page's (and the formation's) view of this tick.
// PARITY: GLUE-ADAPTER
const FieldMenu::TopViews &FieldMenu::Top(GameCore &game) const {
    if (top_) return *top_;
    top_ = std::make_unique<TopViews>();
    const MenuViewSource src = ViewSource(0);
    if (Word(0x10) == 7 && (!TwoColumnForm() || T120Canary("row6"))) {  // (T98, Milestone 183: the Row drawn on the top page -- its view is DrawMainMenu's, page 0)
        menucls::Menu top = pages_->menu;
        menucls::SetI32(top.m, 0x10, 0);
        menucls::SetI32(top.m, 0x40, 0);
        top_->menu = RecordMenu(game, top, *pages_->g, src);
    } else {
        top_->menu = RecordMenu(game, pages_->menu, *pages_->g, src);
    }
    LogMenuView(top_->menu, Word(0x10), Word(0x40));
    // T129 (Milestone 192, the user's photos: "When clicking magic/skills bottom box disappears"; ENHANCEMENT, drawing only): while the
    // top page picks a member (+0x40 != 0) the verified DrawMainMenu draws no place, Time or Gil; the place window keeps the top page's --
    // the same view recorded at sub mode 0 this frame (the play time keeps counting, the gil and the place's name live). Replaces T97 (a)'s
    // hiding. FFD_T129_CANARY=hide: not recorded (the window goes, as M190's) / =empty: the window drawn without its texts.
    static const char *t129 = std::getenv("FFD_T129_CANARY");
    if (Word(0x10) == 0 && Word(0x40) != 0 && !(t129 && !std::strcmp(t129, "hide"))) {
        menucls::Menu top = pages_->menu;
        menucls::SetI32(top.m, 0x40, 0);
        top_->place = std::make_unique<MenuView>(RecordMenu(game, top, *pages_->g, src));
    }
    // T99 (Milestone 190): after the top page's Change (+0x5f0 = 1) the member rows are the verified DrawMemberInfo's kind 1 (the job's
    // name, LV, JLV, AP -- "--" / "----" for none or a mastered job), as Android's top page after Change; kind 0 (HP / MP) otherwise.
    // FFD_T99_CANARY=rows: kind 0 always (Change flips the pictures only) -> block t99 fails.
    static const bool t99_canary = [] { const char *c = std::getenv("FFD_T99_CANARY"); return c && std::string(c) == "rows"; }();
    const int32_t kind = Word(0x5f0) == 1 && !t99_canary ? 1 : 0;
    for (const FieldMenuMember &x : members_) top_->member.push_back(RecordMember(game, pages_->menu, *pages_->g, src, x.member, kind));
    if (static bool dump = std::getenv("FFD_T99_DUMP") != nullptr; dump && kind == 1 && !top_->member.empty()) {
        dump = false;
        for (const auto &[id, e] : top_->member.front().records())
            for (const std::string &t : e.text) std::printf("t99 dump kind %d record 0x%x '%s'\n", kind, id, t.c_str());
    }
    return *top_;
}

// DrawItemDetail: the item's name and the jobs that can wear it (the shop's pop-up, THE T26 STYLE: one box over the page, i-mode px).
// PARITY: ENHANCEMENT the port's placing of the verified view (DrawItemDetail @ menu_view.cpp)
void FieldMenu::DrawItemDetail(GameCore &game, const MenuView &v, float ox, float oy) const {
    const Line *r = v.FindRow(mc::kRowHelp, 1);
    if (!r || r->text.size() < 2) return;
    const imode::FrameScreen screen("itemdetail");
    const t26::Paint P(game, ox, oy, age_);
    P.Box(40.f, 46.f, 240.f, 110.f);
    P.Text(r->text[0], 50.f, 54.f, ViewColor(static_cast<int32_t>(0xffcc00ffu)));
    P.Text(r->text[1], 50.f, 66.f, t26::Grey());
    for (size_t i = 2; i < r->text.size(); ++i)
        P.Text(r->text[i], 50.f + 72.f * static_cast<float>((i - 2) % 3), 78.f + 11.f * static_cast<float>((i - 2) / 3), ViewColor(r->color[i]));
}

}  // namespace ffd::game
