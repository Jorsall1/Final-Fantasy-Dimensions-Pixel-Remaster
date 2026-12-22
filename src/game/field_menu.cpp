// field_menu.cpp -- see field_menu.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: ENHANCEMENT the port's placing and drawing of the menu's top pages (their logic and content: the verified
// MenuClass functions behind field_menu_pages.cpp and game/menu_view.cpp)

#include "game/pad_crawl.h"
#include "game/field_menu.h"
#include "game/job_looks.h"

#include "game/game_run.h"

#include <algorithm>
#include <cstring>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "audio/sound_system.h"
#include "game/field_menu_session.h"
#include "game/game_rand.h"
#include "game/hand_cursor.h"
#include "game/menu_draw.h"
#include "game/imode_window.h"
#include "game/menu_place_log.h"
#include "game/menu_page.h"
#include "game/menu_t26.h"
#include "game/save_live.h"

namespace ffd::game {

namespace {

constexpr int kScale = 2;  // bitmap font scale
constexpr int kCommands = 10;
constexpr int kColumns = 2;
// system_message.dat table 0.
constexpr int kMsgCommand0 = 23;  // Job .. Save = 23 .. 32
constexpr int kMsgBack = 440, kMsgChange = 448;
const char *const kCommandFallback[kCommands] = {"Job", "Ability", "Item", "Magic/Skills", "Equipment",
                                                 "Status", "Row", "Config", "Quick Save", "Save"};

constexpr int kPartyRows = 5;  // (T26: rows of 33 i-mode px, the fifth one the last inside the party window)

const render::Color kWhite{1.f, 1.f, 1.f, 1.f};
const render::Color kNoShadow{0.f, 0.f, 0.f, 0.f};  // (i-mode's texts: one drawString, no shadow)
const render::Color kText = imode::Argb(imode::kTextWhite);

// PARITY: GLUE-ADAPTER message lookup
std::string Msg(const GameAssets &a, int id, const char *fallback) {
    std::string s(a.Msg(id));
    return s.empty() ? std::string(fallback) : s;
}

}  // namespace

// PARITY: GLUE-ADAPTER the field's words -> the verified MenuClass::MenuInit (StartMenu)
void FieldMenu::Open(GameCore &game, int32_t page, std::vector<FieldMenuMember> members, int play_seconds, PortraitFn portrait,
                     SwapFn swap, SaveFn save, bool save_allowed) {
    save_ = std::move(save);
    save_allowed_ = save_allowed;
    quit_to_title_ = save_only_ = false;
    members_ = std::move(members);
    play_seconds_ = play_seconds;
    portrait_ = std::move(portrait);
    assets_ = &game.assets();
    if (static const char *const c = std::getenv("FFD_T73_CANARY"); c && std::string(c) == "reset")
        game.assets().settings.menu_job_looks = true;  // (T73's canary: the choice not kept over an opening)
    swap_ = std::move(swap);
    active_ = true;
    age_ = 0;
    top_.reset();
    std::printf("menu: open (%zu members, %d gil)\n", members_.size(), vm_ ? vm_->money() : 0);
    if (std::getenv("FFD_MENU_OPS")) {  // (STEP 4, Milestone 167: the visit's random() state for tools/parity/ability_expect.py's Q op)
        int32_t r[31];
        int front = 0, rear = 0;
        if (GameRandState(r, &front, &rear)) {
            std::printf("menuop: Q%d:%d", front, rear);
            for (const int32_t v : r) std::printf(":%d", v);
            std::printf("\n");
        }
    }
    open_page_ = page;
    if (page >= 0) StartMenu(game, page);
}

// PARITY: ENHANCEMENT test switch (block party8's canaries)
bool FieldMenu::T120Canary(const char *what) {
    static const char *const c = std::getenv("FFD_T120_CANARY");
    return c && !std::strcmp(c, what);
}

// PARITY: ENHANCEMENT test switch (block t98's canaries)
bool FieldMenu::T98Canary(const char *what) {
    static const char *const c = std::getenv("FFD_T98_CANARY");
    return c && !std::strcmp(c, what);
}

// GameClass::SaveGameData behind the save screen; the rows show the party members' looks.
// PARITY: GLUE-ADAPTER
void FieldMenu::OpenSaveScreen(GameCore &game, bool from_menu, bool clear) {
    save_screen_.Open(
        game, clear ? SaveScreen::Purpose::Clear : SaveScreen::Purpose::Save,
        [this](int image, float cx, float cy, float scale, int palette) {
            if (portrait_) portrait_(image, cx, cy, scale, palette);
        },
        [this](int slot) {
            std::string why;
            return save_ && save_(slot, &why);
        },
        from_menu, vm_ ? vm_->chapter() : 0);
}

// PARITY: GLUE-ADAPTER ModeMenuPause's StartSaveScene (VERIFIED, game/save_flow.cpp): 0 a save point, 5 a cleared scenario
void FieldMenu::OpenSaveWindow(GameCore &game, int32_t mode) {
    save_allowed_ = true;
    save_only_ = true;
    OpenSaveScreen(game, false, mode == 5);
}

// One tick: the save list and the config pages over the menu have the input while they are up, else MenuFunc runs.
// PARITY: GLUE-ADAPTER GameClass::MainFunc's order (the overlays, then MenuClass::MenuFunc)
bool FieldMenu::Tick(GameCore &game) {
    if (!active_) return false;
    ++age_;
    struct Fresh {  // (the views of the last tick are gone before and after this one)
        FieldMenu &m;
        explicit Fresh(FieldMenu &x) : m(x) { m.top_.reset(); }
        ~Fresh() { m.top_.reset(); }
    } fresh(*this);
    if (save_screen_.active()) {
        const SaveScreen::Result r = save_screen_.Tick(game);
        if (r != SaveScreen::Result::Running && save_only_) active_ = false;  // save point: back to the field
        static const bool t108_canary = std::getenv("FFD_T108_CANARY") != nullptr;
        if (r != SaveScreen::Result::Running && !save_only_ && !save_screen_.active()) save_held_ = !t108_canary;
        if (r == SaveScreen::Result::Saved) std::printf("menu: saved\n");
        return active_;
    }
    if (config_screen_.active()) {
        const bool all_jobs = game.assets().settings.all_jobs;
        const ConfigScreen::Result r = config_screen_.Tick(game);
        // T150 (ENHANCEMENT): the all-jobs row turned off -> whoever wears an other-side job becomes Jobless (TickPage, the Job page's change)
        if (all_jobs && !game.assets().settings.all_jobs && game.assets().settings.all_jobs_drop) alljobs_drop_ = true;
        if (r == ConfigScreen::Result::ReturnToTitle) quit_to_title_ = true, CloseMenu();
        else if (r == ConfigScreen::Result::Back && pages_) {
            menucls::SetI32(pages_->menu.m, 0x14, 0);  // (ConfigFunc's back)
            static const bool t108_canary = std::getenv("FFD_T108_CANARY") != nullptr;  // (the hold dropped: the black frame back)
            config_held_ = !t108_canary;
        }
        return active_;
    }
    TickPage(game);
    config_held_ = save_held_ = false;
    return active_;
}


// PARITY: ENHANCEMENT i-mode's window box (game/imode_window.h) at the port's rectangle
void FieldMenu::DrawBox(GameCore &game, float x, float y, float w, float h) const {
    placelog::Win(x, y, w, h);
    imode::DrawBox(game, x, y, w, h);
}

// PARITY: ENHANCEMENT the port's menu drawing
void FieldMenu::DrawHand(GameCore &game, float x, float cy, int32_t cursor) const {
    // (a view row's cursor: 1 the hand, else the dimmed one's alpha)
    placelog::Hand(x, cy);
    cursor::DrawListHand(game, x - 31.f, cy - 16.f, age_, cursor == 1, cursor == 1 ? 0xff : cursor);
}

// PARITY: ENHANCEMENT test log (observer; FFD_COVER_LOG, T108): "save" / "config" / "page<N>" and DrawMenu's fade level (Draw's `a`)
std::string FieldMenu::CoverText() const {
    if (!active_) return "-";
    if (save_screen_.active() || save_held_) return "save:0";
    if (config_screen_.active() || config_held_) return "config:0";
    if (!pages_) return "none:0";
    const int32_t phase = Word(4), t = Word(8);
    const int32_t a = phase == 2 ? std::min(5, t) : phase == 0 ? std::max(0, 5 - t) : 0;
    return "page" + std::to_string(Word(0x10)) + ":" + std::to_string(a);
}

// PARITY: ENHANCEMENT the port's placing
void FieldMenu::Draw(GameCore &game, float alpha) const {
    (void)alpha;
    if (!active_) return;
    const imode::FrameScreen screen("menu");
    if (save_screen_.active() || save_held_) return save_screen_.Draw(game, save_held_);
    if (config_screen_.active() || config_held_) return config_screen_.Draw(game, config_held_);
    if (!pages_) return;
    const render::Viewport &v = game.view();
    const float vw = static_cast<float>(v.vw), vh = static_cast<float>(v.vh);
    const int32_t page = Word(0x10);
    // (every page in i-mode's look, M153: its origin on the i-mode pixel grid, so its texts keep their distance to the snapped windows)
    const float ox = std::floor(v.safe_x * 0.5f) * 2.f, oy = std::floor(v.safe_y * 0.5f) * 2.f;
    // (i-mode clears the screen black under its menu windows: o.b(Graphics), setColor(FF000000), fillRect(0, 0, 240, 320); M153: every page)
    render::FillRect(0.f, 0.f, vw, vh, {0.f, 0.f, 0.f, 1.f});
    crawl::Page(std::to_string(page) + "." + std::to_string(Word(page == 6 ? 0x3ec : 0x40)));
    placelog::Begin(std::to_string(page) + "." + std::to_string(Word(page == 6 ? 0x3ec : 0x40)), ox, oy);
    DrawPage(game, ox, oy);
    // FFD_OLD_FRAME_CANARY=1 (tests, M153): one window in the old gradient look over the page -> tools/imode_menu/check_frames.py must fail
    static const bool old_frame_canary = std::getenv("FFD_OLD_FRAME_CANARY") != nullptr;
    if (old_frame_canary) render::FillGradient(ox + 40.f, oy + 40.f, 200.f, 60.f, {0.24f, 0.27f, 0.62f, 1.f}, {0.13f, 0.15f, 0.42f, 1.f});
    placelog::End();
    // (the page's dialog over it, outside the page's place log: the pop-ups are B3's, PHASE2.md)
    if (pages_->dialog.open()) pages_->dialog.Draw(game);
    // DrawMenu's fade (VERIFIED, game/menu_view.cpp): +4 the phase, +8 its ticks.
    const int32_t phase = Word(4), t = Word(8);
    const int32_t a = phase == 2 ? std::min(5, t) : phase == 0 ? std::max(0, 5 - t) : 0;
    if (a >= 1) render::FillRect(0.f, 0.f, vw, vh, {0.f, 0.f, 0.f, static_cast<float>(a) * 0.2f});
}

// The top page (DrawMainMenu's / DrawMemberInfo's view) in THE T26 STYLE (PHASE2.md T26, Milestone 151; the user's picture
// summary/design-top-menu/top_menu_chosen_jobs.png). Places in i-mode pixels on the 320 x 192 screen (x 2 = layout pixels), every box the
// jar's j.a (game/imode_window). Milestone 156 (TEXT ROOM AND ONE FONT, PHASE2.md section 3: 6 free i-mode px inside the side frames, 3 at
// top / bottom, lines never touching): ONE party window 0,0,192,167 (member i's row top y0 = 2 + 31 i, a 1-px grey 808080 line (3, y0 + 2)-
// (188, y0 + 2) between members; the portrait = the member's current job's side profile at 1:1 i-mode size, its centre (18, y0 + 16), the
// back row 5 to the right; the row's other columns: field_menu_t26.cpp EvenCols, T60); ONE command window 194,0,126,131 (one column at
// x 214, y = 7 + 12 k, the old 2 x 5 grid read row by row: the same order); the place window 194,133,126,59 (T48: the place's
// name, Time, Gil; texts from 203, numbers to 310); Change 0,169,90,23 and Back 92,169,90,23 (T48; their texts at y 176).
// The chosen row: its text in black at (x, y) and in yellow 248,248,0 at (x - 1, y - 1), the i-mode hand at (x - 17, y - 5): both, always.
// Texts: the port's pixel font with its 1-px black shadow, i-mode's colours (the verified view's). The content: the verified views.
// FFD_T26_CANARY= move (the Time window 1 i-mode px right) / scale (the portraits at the old 0.72) / yellow (the chosen row without its
// yellow) -> tools/imode_menu/check_t26.py fails.
// PARITY: ENHANCEMENT the port's placing of DrawMainMenu's / DrawMemberInfo's view (game/menu_view.cpp, emu_view), THE T26 STYLE
void FieldMenu::DrawTop(GameCore &game, float ox, float oy) const {
    const GameAssets &a = game.assets();
    const render::BitmapFont &font = a.font;
    // (T98, Milestone 183: the Row command = FormationFunc on the top page -- the hand on the party window's member at +0x24, the first pick +0x28)
    const bool form = Word(0x10) == 7;
    const bool members = (Word(0x10) == 0 && Word(0x40) == 1) || form;
    const int32_t command = Word(0x20), bar = pages_->bar;
    const TopViews &top = Top(game);
    static const char *canary = std::getenv("FFD_T26_CANARY");
    const auto is = [](const char *c) { return canary && !std::strcmp(canary, c); };
    const render::Color shadow{0.f, 0.f, 0.f, 1.f}, black{0.f, 0.f, 0.f, 1.f}, yellow{248.f / 255.f, 248.f / 255.f, 0.f, 1.f};
    const auto X = [ox](float ix) { return ox + 2.f * ix; };
    const auto Y = [oy](float iy) { return oy + 2.f * iy; };
    const auto box = [&](float ix, float iy, float iw, float ih) { DrawBox(game, X(ix), Y(iy), 2.f * iw, 2.f * ih); };
    const auto text = [&](const std::string &t, float ix, float iy, const render::Color &c) { font.Draw(t, X(ix), Y(iy), kScale, c, shadow); };
    const auto right = [&](const std::string &t, float ixr, float iy, const render::Color &c) {
        font.Draw(t, X(ixr) - static_cast<float>(render::BitmapFont::TextWidth(t, kScale)), Y(iy), kScale, c, shadow);
    };
    const auto hand = [&](float ix, float iy) {  // the hand's top left (x - 17, y - 5) of the chosen text at (ix, iy)
        placelog::Hand(X(ix - 17.f), Y(iy - 5.f));
        cursor::DrawListHand(game, X(ix - 17.f), Y(iy - 5.f), age_, true, 0xff);
    };
    const auto chosen = [&](const std::string &t, float ix, float iy) {
        font.Draw(t, X(ix), Y(iy), kScale, black, kNoShadow);
        if (!is("yellow")) font.Draw(t, X(ix) - 2.f, Y(iy) - 2.f, kScale, yellow, kNoShadow);
        hand(ix, iy);
    };

    // The party window (field_menu_t26.cpp T26Party: the rows shared with the item / spell targets).
    T26Party(t26::Paint(game, ox, oy, age_), top.member,
             [&](const FieldMenuMember &m) { return members && m.slot == Word(form ? 0x24 : 0x38); });
    if (form && Word(0x40) == 1 && Word(0x28) != Word(0x24))  // the first pick: a dimmed hand on its row (as the Row page's)
        for (int32_t r = 0; r < 5; ++r)  // (T120: the rows shown, scrolled)
            if (const size_t k = static_cast<size_t>(PartyTop() + r); k < members_.size() && members_[k].slot == Word(0x28))
                t26::Paint(game, ox, oy, age_).Hand(38.f, 7.f + 31.f * static_cast<float>(r), 0x80);

    // The command window: one column, the old grid row by row.
    box(194.f, 0.f, 126.f, 131.f);
    for (int i = 0; i < kCommands; ++i) {
        const float iy = 7.f + 12.f * static_cast<float>(i);
        const std::string name = top.menu.RowText(menucls::kRowButton, i);
        const MenuView::Line *b = top.menu.FindRow(menucls::kRowButton, i);
        const std::string t = name.empty() ? Msg(a, kMsgCommand0 + i, kCommandFallback[i]) : name;
        if (i == command && bar == 0 && !members) chosen(t, 214.f, iy);
        else text(t, 214.f, iy, b && !b->color.empty() ? imode::TextColor(b->color[0]) : kText);
    }
    // T48 (Milestone 169): the place window 194,133,126,59 down to the screen's bottom (was Time / Gil 194,133,126,34) -- the place's name
    // (DrawMainMenu's MapName, the view's loose text: the banner's names) wrapped at the window's room (107 i-mode px: 18 letters; 105 of
    // the 325 English names are longer, at most 28 letters = two lines), then Time and Gil, lines 11 apart, the block centred up and down.
    // Back moved to the bottom row beside Change (92,169) to give the window its height: two name lines, Time and Gil need 56 i-mode px,
    // and the commands keep their 12 (at 11 the chosen row's yellow copy touches a descender above). FFD_T26_CANARY=noplace: the place's
    // line left out.
    // T129 (Milestone 192): while a member is picked the texts come from the top page's own view at sub mode 0 (Top(): top.place);
    // T97 (a)'s hiding (M190) is replaced. FFD_T129_CANARY=empty: the window without its texts (C2's "empty" rule must find it).
    static const char *t129 = std::getenv("FFD_T129_CANARY");
    const bool t129_empty = t129 && !std::strcmp(t129, "empty");
    const MenuView &pv = top.place && top.menu.Text(0x29).empty() ? *top.place : top.menu;
    std::vector<std::string> lines = is("noplace") || t129_empty ? std::vector<std::string>{} : t26::Paint::Wrap(pv.loose_text(), 107.f);
    const auto tx = [&](int32_t id) { return t129_empty ? std::string() : pv.Text(id); };
    if (lines.empty() && tx(0x27).empty() && tx(0x29).empty() && tx(0x25).empty() && tx(0x26).empty() && !t129_empty && !is("noplace")) {
        DrawTopButtons(game, ox, oy, members);
        return;
    }
    if (&pv != &top.menu) {  // (a test log line when the kept texts change: block t129)
        static std::string last;
        const std::string now = "menu: place box kept (" + (lines.empty() ? std::string() : lines.front()) + " | " + tx(0x27) + " " +
                                tx(0x29) + " | " + tx(0x25) + " " + tx(0x26) + ")";
        if (now != last) std::printf("%s\n", (last = now).c_str());
    }
    box(is("move") ? 195.f : 194.f, 133.f, 126.f, 59.f);
    const int n = static_cast<int>(lines.size()) + 2;
    float ly = 139.f + std::floor((36.f - 11.f * static_cast<float>(n - 1)) * 0.5f);
    for (const std::string &l : lines) text(l, 203.f, ly, kText), ly += 11.f;
    // (T104, Milestone 181: each value on its label's line -- Time's hh:mm (the view's ":" blinks: DrawMainMenu's, the original's) and the
    //  gil; the user's photo was taken at a slant. FFD_T26_CANARY=valuesup: both values one line up -> check_t26.py fails)
    const float vy = is("valuesup") ? ly - 11.f : ly;
    text(tx(0x27), 203.f, ly, kText);
    right(tx(0x29), 310.f, vy, kText);
    text(tx(0x25), 203.f, ly + 11.f, kText);
    right(tx(0x26), 310.f, vy + 11.f, kText);
    DrawTopButtons(game, ox, oy, members);
}

// Change / Back. T88 (Milestone 179, the user's wish "even spaced"): the row under the party window (0..192) -- two buttons equally
// wide, 2 i-mode px apart, its outer edges the window's, each label centred (game/text_room's "buttons" rule).
// PARITY: ENHANCEMENT (the top page's drawing)
void FieldMenu::DrawTopButtons(GameCore &game, float ox, float oy, bool members) const {
    const GameAssets &a = game.assets();
    const render::BitmapFont &font = a.font;
    const int32_t bar = pages_->bar;
    const render::Color shadow{0.f, 0.f, 0.f, 1.f}, black{0.f, 0.f, 0.f, 1.f}, yellow{248.f / 255.f, 248.f / 255.f, 0.f, 1.f};
    static const char *canary = std::getenv("FFD_T26_CANARY");
    const auto is = [](const char *c) { return canary && !std::strcmp(canary, c); };
    const auto X = [ox](float ix) { return ox + 2.f * ix; };
    const auto Y = [oy](float iy) { return oy + 2.f * iy; };
    const auto box = [&](float ix, float iy, float iw, float ih) { DrawBox(game, X(ix), Y(iy), 2.f * iw, 2.f * ih); };
    const auto text = [&](const std::string &t, float ix, float iy, const render::Color &c) { font.Draw(t, X(ix), Y(iy), kScale, c, shadow); };
    const auto chosen = [&](const std::string &t, float ix, float iy) {
        font.Draw(t, X(ix), Y(iy), kScale, black, kNoShadow);
        if (!is("yellow")) font.Draw(t, X(ix) - 2.f, Y(iy) - 2.f, kScale, yellow, kNoShadow);
        placelog::Hand(X(ix - 17.f), Y(iy - 5.f));
        cursor::DrawListHand(game, X(ix - 17.f), Y(iy - 5.f), age_, true, 0xff);
    };
    const float bw = (192.f - 2.f) * 0.5f;
    const auto button = [&](const std::string &t, float bx, bool on) {
        box(bx, 169.f, bw, 23.f);
        // (the text's advance holds one free px after its last letter's shadow: the ink is 1 px narrower)
        const float ix = bx + std::floor((bw - static_cast<float>(render::BitmapFont::TextWidth(t, kScale)) * 0.5f + 1.f) * 0.5f);
        if (on) chosen(t, ix, 176.f);
        else text(t, ix, 176.f, kText);
    };
    button(Msg(a, kMsgChange, "Change"), 0.f, bar == 10 && !members);
    button(Msg(a, kMsgBack, "Back"), bw + 2.f, bar == 11 && !members);
}

// A member's picture: the walking looks, or the job's with the top page's Change (+0x5f0), by the VERIFIED ReadPlayerJobModel's
// CalcPlayerJobModelPattern; T66 / T73 (Milestone 175, config.ini menu_job_looks, default on; Change flips and keeps it): the job's
// look or the walking one (game/job_looks.h). The palette is the look's own (M154's pages passed 0: every hero's job picture in Sol's colours).
// PARITY: GLUE-ADAPTER
looks::Pic FieldMenu::Looks(const FieldMenuMember &m, const char *page) const {
    if (!pages_ || !assets_ || m.member < 0 || m.member >= ability::kRosterSize) return {m.image, 0};
    const uint8_t *rec = pages_->g->roster[static_cast<size_t>(m.member)].data();
    const looks::Pic p = looks::PageLook(*assets_, rec, pages_->g->t->jobs.data(), Word(0x5f0) == 1);
    if (looks::LogOn()) looks::Log((std::string(page) + (Word(0x5f0) == 1 ? "_change" : "")).c_str(), m.member, p, {});
    return p;
}

int32_t FieldMenu::Word(size_t off) const { return pages_ ? menucls::I32(pages_->menu.m, off) : 0; }

// PARITY: GLUE-ADAPTER record view
PartyMemberState FieldMenu::StateOf(const FieldMenuMember &m) const {
    return battle_ ? battle_->View(m.member) : PartyMemberState{};
}

}  // namespace ffd::game
