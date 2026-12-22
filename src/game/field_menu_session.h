// field_menu_session.h -- the state behind the main menu's pages that run on the verified MenuClass::MenuFunc
// (field_menu_pages.cpp: Job / Ability / Magic; field_menu_more.cpp: Item / Quick Save / Help / World map).
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>

#include "game/game_core.h"
#include "game/live_dialog.h"
#include "game/menu_class.h"
#include "game/menu_page.h"
#include "game/menu_view_live.h"
#include "game/menu_worldmap.h"

namespace ffd::game {

// The menu's images from MenuInit to MenuEnd, the dialog over them and the pad's own places.
struct PageSession {
    menucls::Menu menu;
    std::unique_ptr<ability::GameState> g;
    std::array<int32_t, ability::kMaxItems> counts{};  // the bag counts last synced to the script state
    LiveDialog dialog;       // GameClass::StartDialog / DialogExec
    int32_t event = -1;    // FieldClass::CallItemEvent (a field spell's item event)
    bool failed = false;   // ReserveSE(3) this tick
    bool op_logged = false;  // FFD_MENU_OPS: this tick's action already logged by a host call (Milestone 167)
    int32_t sort_ab = 0, sort_eq = 0, models = 0;  // (models: +0x5f0, ToggleModels' look)  // FFD_MENU_OPS: MenuClass +0x2d0 / +0x2d4 (the Ability / Equipment lists' sort) last seen (Milestone 168)
    bool full_dialog = false;  // FFD_MENU_OPS: EquipFunc's FullDialog (system message 50) this tick (Milestone 168)
    std::array<int32_t, 16> user{};  // GameClass+0x4df80 (SetUserValue): the dialogs' <usvN>
    // Milestone 109.
    menucls::WorldMap world;
    menucls::HelpText help;
    int32_t widgets = 0, anms = 0;  // MenuInit's new MenuWidget / MtxAnmCtrl ids
    bool to_title = false;    // SetWipe(1, 0, 0): GameClass's title scene
    bool in_suspend = false;  // T38 (Milestone 169): the host calls come from SuspendFunc (the menu's Quick Save)
    bool holding = false;     // Item: an item is being moved (the pad's way to drag it)
    int32_t drop = 0;         // ... to this place in the bag
    bool list_pick = false;   // the d-pad moves a list this tick: the page gets the row as a touch pick, not the key
    // T103 (Milestone 181): the Item page's hand on its commands (Use / Discard / Sort: 0 / 1 / 2, the verified tabs 0x93 / 0x95 / 0x94);
    // keys_off: no key reaches the page this tick (only the command's touch pick); sorted: ItemFunc's sub mode 12 back to the list next tick
    bool item_cmds = false;
    int32_t item_cmd = 0;
    bool world_back = false;  // (T72, Milestone 184: the world map page's hand on Back)
    int32_t world_top = 0;    // (T72 (d): the place list's first shown row)
    int32_t party_top = 0;    // (T120 (5): the party window's first shown member, more than five members)
    int32_t party_hand = -1;  // (T120 (5): the member row the hand stood on last frame)
    int32_t magic_cmd_top = 0;  // (Milestone 188, the scroll rule: the Magic page's command window's first shown row)
    int32_t job_top = 0;        // (Milestone 188, the scroll rule: the Job page's list's first shown row)
    bool item_seen = false;   // the page was open last tick (a new opening starts on the commands)
    bool keys_off = false;
    int32_t item_pending = 0;  // a command picked in sub mode 12 (the sorted list): its touch once the page is back in sub mode 0
    // Milestone 112.
    int32_t shown = -1;       // the page the log named last
    int32_t shown_member = -1;  // ... and its member (+0x38)
    int32_t shown_sub = -1;     // ... and its sub mode (+0x40)
    bool named = false;       // NameInputFunc took the name this tick
    bool save = false;        // GameClass::StartSaveScene(0): the save list opens over the menu
    int32_t bar = 0;          // the top page's bottom buttons under the hand: 10 Change, 11 Back (0: a command)
    int32_t bar_from = 0;     // T100 (Milestone 183): the command the hand left for the buttons (Right from Back comes back to it)
    struct Letters {          // the name's text field (MtxTextInputControl's stand-in: a letter grid, and the keyboard)
        std::string text;
        int row = 0, col = 0, age = 0;
        int page = 0;         // the letters shown (Milestone 221: katakana, hiragana, ABC in Japanese)
        bool end = false;     // IsEndInput
        int32_t pick = 0;     // the button picked with it: 0x163 OK, 0x162 Default
    } letters;
};

// The name input's text field (field_menu_name.cpp): StartInput and Update.
void StartLetters(PageSession &s);
void TickLetters(GameCore &game, PageSession &s);

// Text at (x, centre y) of the view, shrunk to fit w; an icon beside it; a text in one line.
void PutText(GameCore &game, const std::string &s, float x, float cy, float w, const render::Color &c, bool right = false);
// The same in i-mode's way (game/imode_window.h): one drawString in the colour set, no shadow (the pages with their i-mode look).
void PutPlain(GameCore &game, const std::string &s, float x, float cy, float w, const render::Color &c, bool right = false);
void PutIcon(GameCore &game, int32_t icon, float x, float cy);
std::string OneLine(const std::string &s);

// MenuClass::DrawHelp's view of the image: the help's list or page.
void HelpScrollKeys(GameCore &game, const menucls::Menu &menu);  // (M155: the help page's own scroll)
void DrawHelpView(GameCore &game, const menucls::Menu &image, ability::GameState &g, const menucls::HelpText &help, int age);

void LogMenuView(const MenuView &v, int32_t page, int32_t sub);  // FFD_MENU_VIEW=1 (tests)

// What a live MenuClass host does with a call it has no case for: 0 for the ones known to be presentation of the Android
// widgets / models (PresentationCall); any other is printed ("menu host: unhandled call", run_tests.sh fails on it).
bool PresentationCall(menucls::Fn f);
int32_t UnhandledCall(const char *host, menucls::Fn f);

// GameClass::KeyTrigger / KeyRepeat masks (0x20000 up, 0x80000 down, 0x10000 left, 0x40000 right, 0x100000 confirm,
// 0x400000 back, 0x200000 the Save key, 0x82 / 0x208 the member strip) on the pad.
bool MenuPad(PadInput &in, int32_t mask, bool repeat);

// system_message.dat table 13's rows on table 2's lines (GameClass::LoadHelp, VERIFIED) and one line's text.
menucls::HelpText LoadHelpLive(GameCore &game);
std::string HelpLine(GameCore &game, int32_t line);

}  // namespace ffd::game
