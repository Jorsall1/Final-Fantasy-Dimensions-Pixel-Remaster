// config_screen.cpp -- see config_screen.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: GLUE the pad and the settings on the verified MenuClass::ConfigFunc / HelpFunc; the drawing ENHANCEMENT (T10: THE T26
// STYLE with i-mode's window box; Android's DrawConfig layout is out of scope)

#include "game/pad_layout.h"
#include "game/config_screen.h"
#include "game/cheats.h"
#include "game/lang.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "audio/sound_system.h"
#include "game/field_menu_session.h"
#include "game/live_dialog.h"
#include "game/menu_draw.h"
#include "game/menu_page.h"
#include "game/hand_cursor.h"
#include "game/imode_window.h"

namespace ffd::game {

namespace {

using platform::Key;

// system_message.dat table 0.
constexpr int kMsgBattleMode = 154, kMsgBattleSpeed = 155, kMsgBattleMessages = 156, kMsgCursor = 157;
constexpr int kMsgMinimap = 158, kMsgHelp = 159, kMsgReturnTitle = 160;
constexpr int kMsgWait = 169, kMsgActive = 170, kMsgFast = 171, kMsgSlow = 172, kMsgReturn = 173;
constexpr int kMsgRemember = 174, kMsgOn = 175, kMsgOff = 176;
constexpr int kMsgBgm = 504, kMsgSe = 505, kMsgControl = 506, kMsgBgmMode = 508;
constexpr int kMsgDefault = 509, kMsgSlide = 510, kMsgFix = 511, kMsgOriginal = 512, kMsgArrange = 513;

// The page's places (layout pixels from the safe area's corner; THE T26 STYLE: ROOM 12 = 6 i-mode px, the hand 34 left of its text).
constexpr float kBoxX = 8.f, kBoxW = 624.f;
// (the tab bar: 23 i-mode px from 0, TEXT ROOM: the chosen tab's yellow copy 1 px up-left keeps 6 free px from the frame; kTabText its y)
// (TEXT ROOM, Milestone 154: the rows 24 apart -- 10 i-mode px of ink, the chosen copy 1 px higher, 1 free --; the rows box 24..137, the help box
// 137..192 right under it (the two frames meet: no room for a gap) with its 3 lines and the keys line 22 apart)
// (T106, Milestone 181: the help box is gone -- its descriptions are the Help row's "Settings" page -- and the rows' window reaches the
//  bottom margin: 48..384; Help / Back to defaults / Return to title stand at its foot, the setting rows from its top, 24 apart)
constexpr float kTabY = 0.f, kTabH = 46.f, kTabText = kTabY + 14.f, kRowsY = 48.f, kRowsH = 336.f;
// (TEXT ROOM, Milestone 154: kSide = the box's 3-line frame + 6 free i-mode px + 1 for the chosen copy's step up-left; kRoom = the frame +
// 3 free i-mode px above / below)
constexpr float kRoom = 12.f, kSide = 20.f, kHandRoom = 34.f, kLabelX = kBoxX + kSide + kHandRoom, kValueX = 316.f;
constexpr float kRow0 = 62.f, kStep = 24.f, kFooterY = kRowsY + kRowsH - kRoom - 3.f * kStep + 4.f, kLineY = kFooterY - 10.f;
// (the Back to defaults question's box over the rows, T106: the help box that held it is gone)
constexpr float kAskY = 150.f, kAskH = 84.f, kAskX = 40.f, kAskW = 560.f;
// T11's pages: 11 rows a page. (TEXT ROOM: the title bar 0..22 i-mode px, the rows 22..166 at 24, the help 166..192 with one line)
constexpr float kRemapTabH = 44.f, kRemapRowsY = 44.f, kRemapRow0 = 58.f, kRemapStep = 24.f, kRemapRowsH = 288.f, kRemapHelpY = 332.f,
                kRemapHelpH = 52.f, kRemapValueX = 400.f;
constexpr int kScale = 2;
const render::Color kBlack{0.f, 0.f, 0.f, 1.f};
const render::Color kChosen{248.f / 255.f, 248.f / 255.f, 0.f, 1.f};    // THE T26 STYLE's yellow
const render::Color kImodeGrey{128.f / 255.f, 128.f / 255.f, 128.f / 255.f, 1.f};
const render::Color kImodeWhite{1.f, 1.f, 1.f, 1.f};
constexpr int kCaptureTicks = 150;  // T11: 5 seconds for the new button

// T11: the ten buttons of the remap pages, with the words of what they do (game/pad_layout's rows name each action).
constexpr Key kRemapKeys[] = {Key::Confirm, Key::Cancel, Key::Menu, Key::X, Key::Start, Key::Select, Key::L, Key::R, Key::LT, Key::RT};
constexpr int kRemapRows = 10;
// PARITY: ENHANCEMENT (Milestone 149, T11) the remap pages' row names
const char *RemapRole(Key k) {
    switch (k) {
        case Key::Confirm: return "Choose / talk";
        case Key::Cancel: return "Back / dash";
        case Key::Menu: return "Menu / next chara";
        case Key::X: return "Save / auto battle";
        case Key::Start: return "Pause";
        case Key::Select: return "World map / help";
        case Key::L: return "Page back";
        case Key::R: return "Page on";
        case Key::LT: return "Mini map / one-all, L";
        case Key::RT: return "Mini map / one-all, R";
        default: return "";
    }
}

// PARITY: ENHANCEMENT a tab's name as drawn
std::string TabText(int tab) { return lang::Tr(ConfigScreen::TabName(tab)); }

// Lines of at most `w` layout pixels (the font's widths), broken at spaces.
// PARITY: ENHANCEMENT the help window's lines
std::vector<std::string> Wrap(const std::string &whole, float w) {
    if (lang::BreakAnywhere()) return lang::Wrap(whole, w);
    const std::string text = lang::Glue(whole);
    std::vector<std::string> out;
    size_t pos = 0;
    while (pos <= text.size()) {
        size_t nl = text.find('\n', pos);
        if (nl == std::string::npos) nl = text.size();
        std::string para = text.substr(pos, nl - pos), line;
        size_t i = 0;
        while (i < para.size()) {
            size_t j = para.find(' ', i);
            if (j == std::string::npos) j = para.size();
            const std::string word = para.substr(i, j - i);
            const std::string tryline = line.empty() ? word : line + " " + word;
            if (!line.empty() && static_cast<float>(render::BitmapFont::TextWidth(tryline, kScale)) > w) {
                out.push_back(line);
                line = word;
            } else {
                line = tryline;
            }
            i = j + 1;
        }
        if (!line.empty()) out.push_back(line);
        pos = nl + 1;
    }
    return out;
}

}  // namespace

struct ConfigScreen::Session {
    menucls::Menu menu;
    ability::GameState g;
    menucls::HelpText help;
    LiveDialog dialog;
    bool to_title = false;
};

// PARITY: GLUE-ADAPTER ConfigFunc's / HelpFunc's outside calls
struct ConfigScreen::Host final : menucls::Host {
    GameCore &game;
    Session &s;
    bool back;
    bool keys = true;  // (false: no key reaches the page -- the help underneath the controls page, T7)
    Host(GameCore &gc, Session &x, bool b) : game(gc), s(x), back(b) {}
    int32_t Call(menucls::Fn f, std::initializer_list<int32_t> args) override {
        const int32_t a0 = args.size() ? *args.begin() : 0;
        switch (f) {
            case menucls::kKeyTrigger: return a0 == 0x400000 ? back : keys && MenuPad(game.input(), a0, false);
            case menucls::kKeyRepeat: return keys && MenuPad(game.input(), a0, true);
            case menucls::kReserveSE: game.PlaySe(a0); return 0;
            case menucls::kStartDialog:
                s.dialog.Start(game, *(args.begin() + 1), menu::Msg(game, a0, "..."), *(args.begin() + 4) != 0);
                return 0;
            case menucls::kGetDialogResult: return s.dialog.result();
            case menucls::kIsPaymentItemEnable: return 1;  // (GameClass::IsPaymentItemEnable @ 0x3eaebc: always)
            case menucls::kReserveBGM:  // (the tune again in its other version: ApplySettings)
                if (*(args.begin() + 1) == 0) game.PlayBgm(0);  // (0, 0): silence before the title
                return 0;
            case menucls::kSetWipe: s.to_title = true; return 0;
            case menucls::kWebTo: std::printf("config: the privacy page opens in Android's browser (not on PC)\n"); return 0;
            case menucls::kInitMenuMode: return 0;  // (the config pages have nothing to set up)
            // The rest: presentation (field_menu_session.h), the volumes (ApplySettings).
            default: return UnhandledCall("config", f);
        }
    }
    void Sprintf(const char *, std::initializer_list<int32_t>) override {}
};

// PARITY: GLUE-ADAPTER GameSettings <-> the config words GameClass+0x1a138..+0x1a15c (as game/save_live.cpp)
bool ConfigScreen::Run(GameCore &game, int32_t pick, bool back) {
    GameSettings &st = game.assets().settings;
    menucls::Menu &m = s_->menu;
    const std::array<int32_t, 10> was{st.bgm_volume, st.se_volume, st.control, st.bgm_original ? 1 : 0, m.config[4],
                                      st.battle_wait ? 0 : 1, st.battle_speed - 1, st.message_speed - 1,
                                      st.cursor_remember ? 1 : 0, st.minimap ? 1 : 0};
    m.config = was;
    m.widget[3] = {pick != 0 ? 1 : 0, pick, 0};
    Host h(game, *s_, back);
    menucls::Ctx c{m, s_->g, h};
    menucls::ConfigFunc(c);
    const auto &w = m.config;
    if (w == was) return false;
    st.bgm_volume = w[menucls::kCfgBgmVolume];
    st.se_volume = w[menucls::kCfgSeVolume];
    st.control = w[menucls::kCfgPad];
    st.bgm_original = w[menucls::kCfgTunes] == 1;
    st.battle_wait = w[menucls::kCfgBattleMode] == 0;
    st.battle_speed = w[menucls::kCfgBattleSpeed] + 1;
    st.message_speed = w[menucls::kCfgMessage] + 1;
    st.cursor_remember = w[menucls::kCfgCursor] == 1;
    st.minimap = w[menucls::kCfgMinimap] != 0;
    return true;
}


// PARITY: ENHANCEMENT (Milestone 149, T10) the tabs and their rows
const char *ConfigScreen::TabName(int tab) {
    static const char *const kNames[kTabs] = {"Battle", "Field", "Sound", "Display", "Controls", "Cheat"};
    return tab >= 0 && tab < kTabs ? kNames[tab] : "";
}

// The room between two tab names: 24 units, less when the six names (T50's Cheat the sixth) and the page key at the bar's right
// would not fit -- the names end at least 16 units (8 i-mode px, TEXT ROOM) before the key.
// PARITY: ENHANCEMENT (Milestone 161, T50) the tab bar
float ConfigScreen::TabGap() {
    float names = 0.f;
    for (int t = 0; t < kTabs; ++t) names += static_cast<float>(render::BitmapFont::TextWidth(TabText(t), kScale));
    const std::string turn = pad::PadLabel(pad::Of(pad::Act::MenuPage), platform::CurrentPad());
    const float room = kBoxW - 2.f * kSide - static_cast<float>(render::BitmapFont::TextWidth(turn, kScale)) - 16.f - names;
    return std::clamp(std::floor(room / static_cast<float>(kTabs - 1)), 8.f, 24.f);
}

// T107 (Milestone 181): the tab's rows as drawn, for the tests ("config: rows <tab>: <label> | ...")
// PARITY: ENHANCEMENT test log
void ConfigScreen::LogRows(GameCore &game) const {
    std::string line;
    for (const Row row : TabRows(tab_)) line += (line.empty() ? "" : " | ") + Label(game, row);
    std::printf("config: rows %s: %s\n", TabName(tab_), line.c_str());
}

// PARITY: ENHANCEMENT (Milestone 149, T10) the tabs and their rows
std::vector<ConfigScreen::Row> ConfigScreen::TabRows(int tab) {
    std::vector<Row> r;
    // (FFD_T107_CANARY=display: Party Position on the Display tab again -> block t106 fails)
    static const bool t107_canary = [] { const char *c = std::getenv("FFD_T107_CANARY"); return c && std::string(c) == "display"; }();
    switch (tab) {
        // (T107, Milestone 181: Party Position moves here from Display, the Battle tab's last setting row -- T106 took the help box away, so
        //  the sixth row has its room)
        case 0:
            r = {Row::BattleMode, Row::Speed, Row::Messages, Row::Cursor, Row::Transition};
            if (!t107_canary) r.push_back(Row::PartyPosition);
            break;
        case 1: r = {Row::AlwaysDash, Row::MessageText, Row::Minimap}; break;  // (T45, M158: Autosave in Load always on, its row gone; T92, M179: Save Anywhere / Quick Save always on, their rows gone)
        case 2: r = {Row::Bgm, Row::Se, Row::BgmMode}; break;
        case 3:
            r = {Row::Screen, Row::WindowSize, Row::ScreenShape, Row::FpsCap, Row::Vsync, Row::Language};  // (Language: Milestone 221, PHASE3.md THE SETTING)
            if (platform::PhoneRows()) r = {Row::ScreenShape, Row::FpsCap, Row::Vsync, Row::Language};  // (Android: no window, no monitor)
            if (t107_canary) r.push_back(Row::PartyPosition);
            break;
        // (T35, Milestone 170: the touch d-pad's "Control" row (506, Default / Slide / Fix) is gone -- the PC has no touch screen; the
        //  stored word stays the verified ConfigFunc's / the save's, the mouse keeps walking by it)
        case 4:
            r = {Row::PadButtons, Row::KeyButtons};
            if (platform::PhoneRows()) r = {Row::PadButtons, Row::TouchButtons, Row::TouchLayout, Row::TouchOpacity, Row::TouchVibration};  // (Android: no keyboard)
            break;
        case 5: r = {Row::RandomEncounters, Row::ExpMult, Row::ApMult, Row::JpMult, Row::GilMult, Row::AllJobs}; break;  // (T50, the user's order; T150)
        default: break;
    }
    r.insert(r.end(), {Row::Help, Row::Defaults, Row::Quit});
    return r;
}

// PARITY: GLUE-ADAPTER the help pages' rows (the VERIFIED LoadHelp) in the language's texts
void ConfigScreen::LoadHelp(GameCore &game) {
    s_->help = LoadHelpLive(game);
    s_->menu.help_columns = static_cast<int32_t>(s_->help.size());
    for (size_t i = 0; i < s_->help.size() && i < s_->menu.help_lines.size(); ++i)
        s_->menu.help_lines[i] = static_cast<int32_t>(s_->help[i].size());
}

// PARITY: ENHANCEMENT the pad UI of the config page: every value changes through the VERIFIED ConfigFunc / HelpFunc
void ConfigScreen::Open(GameCore &game, bool can_quit) {
    s_ = std::make_shared<Session>();
    menucls::Image &im = s_->menu.m;
    menucls::SetI32(im, 0x10, 8);
    menucls::SetI32(im, 0x14, 8);
    menucls::SetI32(im, 0x44, -1);
    menucls::SetI32(im, 0xc20, 3);  // (the page's widget)
    for (auto &x : s_->menu.choice) x.on = 1;
    s_->menu.choice[0x1d1 - 0x1b4].wa8 = game.assets().settings.bgm_volume;
    s_->menu.choice[0x1d2 - 0x1b4].wa8 = game.assets().settings.se_volume;
    LoadHelp(game);
    pc_keys_ = false;
    active_ = true;
    can_quit_ = can_quit;
    dirty_ = false;
    mode_ = Mode::Rows;
    tab_ = 0;
    row_ = 0;
    age_ = 0;
    remap_note_.clear();
    std::printf("config: open%s\n", can_quit ? "" : " (title)");
    LogRows(game);
}

// The window sizes that fit the monitor (all when its size is unknown).
// PARITY: ENHANCEMENT (Milestone 149, T10) the Window size row
std::vector<std::pair<int, int>> ConfigScreen::WindowSizes() const {
    static constexpr std::pair<int, int> kSizes[] = {{960, 540}, {1280, 720}, {1600, 900}, {1920, 1080}, {2560, 1440}, {3200, 1800}, {3840, 2160}};
    int dw = 0, dh = 0;
    platform::GetDisplaySize(&dw, &dh);
    std::vector<std::pair<int, int>> out;
    for (const auto &s : kSizes)
        if (dw <= 0 || dh <= 0 || (s.first <= dw && s.second <= dh)) out.push_back(s);
    if (out.empty()) out.push_back(kSizes[0]);
    return out;
}

// PARITY: ENHANCEMENT (Milestone 149, T10) the rows that cannot be changed now (grey)
bool ConfigScreen::Enabled(GameCore &game, Row row) const {
    if (row == Row::Quit) return can_quit_;
    if (row == Row::WindowSize) return game.assets().settings.windowed;
    return true;
}

// A row's value `d` steps on: the widget item of the new value is picked (a slider: its value moved).
// PARITY: ENHANCEMENT the pad UI of the config page: every value changes through the VERIFIED ConfigFunc / HelpFunc
bool ConfigScreen::Step(GameCore &game, Row row, int d) {
    GameSettings &st = game.assets().settings;
    const auto slide = [&](size_t item, int v) {
        s_->menu.choice[item - 0x1b4].wa8 = std::clamp(v + 5 * d, 0, 100);
        return 0;
    };
    int32_t pick = 0;
    switch (row) {
        case Row::Bgm: pick = slide(0x1d1, st.bgm_volume); break;
        case Row::Se: pick = slide(0x1d2, st.se_volume); break;
        case Row::Control: pick = 0x1b4 + std::clamp(st.control + d, 0, 2); break;
        case Row::Minimap: pick = d < 0 ? 0x1b8 : 0x1b7; break;        // On | Off
        case Row::BattleMode: pick = d < 0 ? 0x1ba : 0x1b9; break;     // Active | Wait
        case Row::Cursor: pick = d < 0 ? 0x1bb : 0x1bc; break;         // Return | Remember
        case Row::Speed: pick = 0x1bd + std::clamp(st.battle_speed - 1 + d, 0, 5); break;
        case Row::Messages: pick = 0x1c3 + std::clamp(st.message_speed - 1 + d, 0, 5); break;
        case Row::BgmMode: pick = d < 0 ? 0x1d0 : 0x1cf; break;        // Original | Arrange
        default: return StepPort(game, row, d);
    }
    if (!Run(game, pick)) return false;
    dirty_ = true;
    game.ApplySettings(false);
    std::printf("config: bgm %d se %d control %d minimap %s mode %s cursor %s speed %d messages %d bgm %s\n",
                st.bgm_volume, st.se_volume, st.control, st.minimap ? "on" : "off",
                st.battle_wait ? "wait" : "active", st.cursor_remember ? "remember" : "return", st.battle_speed,
                st.message_speed, st.bgm_original ? "original" : "arrange");
    return true;
}

// The port's own rows (not in the original's config words).
// PARITY: ENHANCEMENT (Milestone 149, T10) the port's rows: GameSettings, applied by their users (main.cpp the Display rows)
bool ConfigScreen::StepPort(GameCore &game, Row row, int d) {
    GameSettings &st = game.assets().settings;
    const auto flag = [&](bool &b, bool want, const char *what, const char *on, const char *off) {
        if (b == want) return false;
        b = want;
        std::printf("config: %s %s\n", what, b ? on : off);
        return true;
    };
    bool changed = false, display = false;
    switch (row) {
        case Row::Transition: changed = flag(st.battle_classic, d > 0, "battle transition", "classic", "new"); break;
        case Row::PartyPosition: changed = flag(st.party_original, d > 0, "party position", "original", "new"); break;  // (T49)
        case Row::AlwaysDash: changed = flag(st.always_dash, d < 0, "always dash", "on", "off"); break;
        case Row::MessageText: changed = flag(st.message_typing, d < 0, "message text", "fast", "instant"); break;  // (T44: "Typed" -> "Fast")
        case Row::RandomEncounters: {  // (T50; T183: On / Half / Off)
            const int next = std::clamp(st.random_encounters - d, 0, 2);
            if (next == st.random_encounters) break;
            st.random_encounters = next, changed = true;
            std::printf("config: random encounters %s\n", next == 2 ? "on" : next ? "half" : "off");
            break;
        }
        case Row::AllJobs: changed = flag(st.all_jobs, d < 0, "all jobs", "on", "off"); break;  // (T150)
        case Row::ExpMult: case Row::ApMult: case Row::JpMult: case Row::GilMult: {  // (T50)
            int &m = row == Row::ExpMult ? st.exp_mult : row == Row::ApMult ? st.ap_mult : row == Row::JpMult ? st.jp_mult : st.gil_mult;
            const int next = std::clamp(m + d, 0, cheats::kMults - 1);
            if (next == m) break;
            m = next;
            changed = true;
            std::printf("config: %s multiplier %s\n", row == Row::ExpMult ? "exp" : row == Row::ApMult ? "ap" : row == Row::JpMult ? "jp" : "gil",
                        cheats::kMultName[m]);
            break;
        }
        case Row::Language: {  // (Milestone 221, PHASE3.md: at once; the page's help rows are the language's)
            const auto &all = lang::List();
            int at = 0;
            while (at + 1 < static_cast<int>(all.size()) && all[static_cast<size_t>(at)].id != lang::Current()) ++at;
            const int next = std::clamp(at + d, 0, static_cast<int>(all.size()) - 1);
            if (next == at) break;
            game.SetLanguage(all[static_cast<size_t>(next)].id);
            st.language = lang::KeyOf(lang::Current());
            LoadHelp(game);
            changed = true;
            std::printf("config: language %s\n", st.language.c_str());
            break;
        }
        case Row::Screen: changed = display = flag(st.windowed, d > 0, "screen", "windowed", "borderless"); break;
        case Row::ScreenShape: changed = display = flag(st.wide_169, d > 0, "screen shape", "16:9", "full"); break;
        case Row::TouchButtons: changed = display = flag(st.touch_off, d > 0, "touch buttons", "off", "auto"); break;
        case Row::TouchVibration: changed = display = flag(st.touch_vibration, d < 0, "touch vibration", "on", "off"); break;
        case Row::TouchOpacity: {
            const int next = std::clamp(st.touch_opacity + 10 * d, 10, 100);
            if (next == st.touch_opacity) break;
            st.touch_opacity = next, changed = display = true;
            std::printf("config: touch opacity %d\n", next);
            break;
        }
        case Row::Vsync: changed = display = flag(st.vsync, d < 0, "vsync", "on", "off"); break;
        case Row::FpsCap: {
            static constexpr int kCaps[] = {60, 120, 0};
            int at = 0;
            while (at < 2 && kCaps[at] != st.fps_cap) ++at;
            const int next = std::clamp(at + d, 0, 2);
            if (next == at) break;
            st.fps_cap = kCaps[next];
            changed = display = true;
            std::printf("config: fps cap %s\n", st.fps_cap ? std::to_string(st.fps_cap).c_str() : "uncapped");
            break;
        }
        case Row::WindowSize: {
            if (!st.windowed) break;
            const auto sizes = WindowSizes();
            int at = 0;
            for (size_t i = 0; i < sizes.size(); ++i)
                if (sizes[i].first <= st.window_w) at = static_cast<int>(i);
            const bool exact = sizes[static_cast<size_t>(at)].first == st.window_w && sizes[static_cast<size_t>(at)].second == st.window_h;
            const int next = std::clamp(exact || d < 0 ? at + d : at + 1, 0, static_cast<int>(sizes.size()) - 1);
            if (exact && next == at) break;
            st.window_w = sizes[static_cast<size_t>(next)].first, st.window_h = sizes[static_cast<size_t>(next)].second;
            changed = display = true;
            std::printf("config: window size %dx%d\n", st.window_w, st.window_h);
            break;
        }
        default: break;
    }
    if (!changed) return false;
    dirty_ = true;
    if (display) st.port_rows_changed = true;
    return true;
}

// Back to defaults: every row (not the language): the original's through ConfigFunc, the port's in GameSettings, both pages of buttons.
// PARITY: ENHANCEMENT (Milestone 149, T10) the pad UI's Back to defaults: the original's rows through the VERIFIED ConfigFunc
void ConfigScreen::Defaults(GameCore &game) {
    GameSettings &st = game.assets().settings;
    const GameSettings d;
    s_->menu.choice[0x1d1 - 0x1b4].wa8 = d.bgm_volume;
    s_->menu.choice[0x1d2 - 0x1b4].wa8 = d.se_volume;
    for (const int32_t pick : {0, 0x1b4 + d.control, d.minimap ? 0x1b8 : 0x1b7, d.battle_wait ? 0x1b9 : 0x1ba, d.cursor_remember ? 0x1bc : 0x1bb,
                               0x1bd + d.battle_speed - 1, 0x1c3 + d.message_speed - 1, d.bgm_original ? 0x1d0 : 0x1cf})
        Run(game, pick);
    st.battle_classic = d.battle_classic, st.party_original = d.party_original, st.always_dash = d.always_dash, st.message_typing = d.message_typing;
    st.random_encounters = d.random_encounters, st.exp_mult = d.exp_mult, st.ap_mult = d.ap_mult, st.jp_mult = d.jp_mult,
    st.gil_mult = d.gil_mult;  // (T50)
    st.all_jobs = d.all_jobs;  // (T150)
    st.touch_off = d.touch_off, st.touch_opacity = d.touch_opacity, st.touch_vibration = d.touch_vibration, st.touch_layout = d.touch_layout;
    st.windowed = d.windowed, st.wide_169 = d.wide_169, st.window_w = d.window_w, st.window_h = d.window_h, st.fps_cap = d.fps_cap, st.vsync = d.vsync;
    platform::ResetBindings(true, true);
    ReadBindings(&st);
    st.port_rows_changed = true;
    dirty_ = true;
    game.ApplySettings(false);
    std::printf("config: back to defaults\n");
}

// T11's pages.
// PARITY: ENHANCEMENT (Milestone 149, T11) the remap pages
ConfigScreen::Result ConfigScreen::TickRemap(GameCore &game) {
    PadInput &in = game.input();
    GameSettings &st = game.assets().settings;
    const char *page = remap_pad_ ? "pad" : "key";
    if (mode_ == Mode::Capture) {
        std::string name;
        if (platform::TakeCapture(&name)) {
            const Key k = kRemapKeys[remap_row_];
            Key had = Key::Count;
            for (const Key j : kRemapKeys)
                if ((remap_pad_ ? platform::PadBinding(j) : platform::KeyBinding(j)) == name) had = j;
            const bool ok = remap_pad_ ? platform::SetPadBinding(k, name) : platform::SetKeyBinding(k, name);
            if (ok) {
                ReadBindings(&st);
                st.port_rows_changed = true;
                dirty_ = true;
                remap_note_ = had != Key::Count && had != k ? lang::Tr("{} and {} swapped", {lang::Tr(RemapRole(k)), lang::Tr(RemapRole(had))}) : "";
                std::printf("config: %s %s = %s%s%s\n", page, platform::KeyName(k), name.c_str(), had != Key::Count && had != k ? " (swapped with " : "",
                            had != Key::Count && had != k ? (std::string(platform::KeyName(had)) + ")").c_str() : "");
                game.PlayUi(audio::UiSound::Ok);
            } else {
                remap_note_ = lang::Tr("That one stays with the menus.");
                std::printf("config: %s %s refused (%s)\n", page, platform::KeyName(k), name.c_str());
                game.PlayUi(audio::UiSound::Failed);
            }
            mode_ = Mode::Remap;
        } else if (--capture_left_ <= 0) {
            platform::EndCapture();
            remap_note_ = lang::Tr("No button came: nothing changed.");
            std::printf("config: %s remap cancelled\n", page);
            mode_ = Mode::Remap;
        }
        return Result::Running;
    }
    const int n = kRemapRows + 1;
    if (in.Repeat(Key::Up)) {
        remap_row_ = (remap_row_ + n - 1) % n;
        game.PlayUi(audio::UiSound::Select);
    } else if (in.Repeat(Key::Down)) {
        remap_row_ = (remap_row_ + 1) % n;
        game.PlayUi(audio::UiSound::Select);
    } else if (in.Pressed(Key::Cancel) || in.Pressed(Key::Menu)) {
        mode_ = Mode::Rows;
        game.PlayUi(audio::UiSound::Select);
        std::printf("config: %s page closed\n", page);
    } else if (in.Pressed(Key::Confirm)) {
        game.PlayUi(audio::UiSound::Ok);
        if (remap_row_ < kRemapRows) {
            platform::BeginCapture(remap_pad_);
            capture_left_ = kCaptureTicks;
            remap_note_.clear();
            mode_ = Mode::Capture;
            std::printf("config: %s %s waits for a button\n", page, platform::KeyName(kRemapKeys[remap_row_]));
        } else {
            platform::ResetBindings(remap_pad_, !remap_pad_);
            ReadBindings(&st);
            st.port_rows_changed = true;
            dirty_ = true;
            remap_note_ = lang::Tr("Every button back to its first place.");
            std::printf("config: %s buttons back to defaults\n", page);
        }
    }
    return Result::Running;
}

// PARITY: ENHANCEMENT the pad UI of the config page: every value changes through the VERIFIED ConfigFunc / HelpFunc
ConfigScreen::Result ConfigScreen::Tick(GameCore &game) {
    if (!active_) return Result::Back;
    PadInput &in = game.input();
    ++age_;
    const bool back = in.Pressed(Key::Cancel) || in.Pressed(Key::Menu);
    const bool tap = in.TouchPressed();
    const auto close = [&](Result r) {
        active_ = false;
        platform::EndCapture();
        if (dirty_) game.ApplySettings(true);
        std::printf("config: close\n");
        return r;
    };
    menucls::Image &im = s_->menu.m;
    if (mode_ == Mode::Help) {
        // PARITY: ENHANCEMENT (Milestone 147, T7) the controls page first (game/pad_layout's table), Select the game's own help
        // pages and back; LB / RB (Left / Right) its groups; B on it closes the help as the game's own page does.
        bool close_help = false;
        if (in.Pressed(pad::KeyOf(pad::Act::HelpPages))) {
            pc_keys_ = !pc_keys_;
            game.PlayUi(audio::UiSound::Select);
            std::printf("config: help %s\n", pc_keys_ ? "controls" : "pages");
            return Result::Running;
        }
        if (pc_keys_) {
            const pad::Row &pg = pad::Of(pad::Act::MenuPage);
            const int step = in.Pressed(pg.key) || in.Pressed(Key::Left) ? 2 : in.Pressed(pg.key2) || in.Pressed(Key::Right) ? 1 : 0;
            if (const int most = ControlsMost(PageLines(game));
                in.Repeat(Key::Up) || in.Repeat(Key::Down)) {  // (M155: the page's own scroll)
                const int to = std::clamp(keys_scroll_ + (in.Repeat(Key::Down) ? 1 : 0) - (in.Repeat(Key::Up) ? 1 : 0), 0, most);
                if (to != keys_scroll_) keys_scroll_ = to, game.PlayUi(audio::UiSound::Select), std::printf("config: controls scroll %d / %d\n", to, most);
            }
            if (step) {
                keys_scroll_ = 0;
                keys_page_ = (keys_page_ + (step == 2 ? kKeyPages - 1 : 1)) % kKeyPages;
                game.PlayUi(audio::UiSound::Select);
                std::printf("config: controls %s\n", keys_page_ == 3 ? "Settings" : pad::GroupName(static_cast<pad::Group>(keys_page_)));
            }
            if (back) pc_keys_ = false, close_help = true;
        }
        // (the game's help runs underneath without keys while the controls page shows, so B closes it as from its own page)
        if (!pc_keys_) HelpScrollKeys(game, s_->menu);  // (M155: the help page's own scroll)
        Host h(game, *s_, back || tap || close_help);
        h.keys = !pc_keys_;
        if (pc_keys_) h.back = false;
        menucls::Ctx c{s_->menu, s_->g, h};
        menucls::HelpFunc(c);
        if (menucls::I32(im, 0x14) == 12) {  // (page 12: back to the page the help was opened from)
            menucls::InitHelpReturn(c);
            mode_ = Mode::Rows;
        }
        return Result::Running;
    }
    if (mode_ == Mode::ConfirmQuit) {
        if (s_->dialog.Tick(game)) return Result::Running;
        Run(game, 0);  // (the dialog's answer)
        mode_ = Mode::Rows;
        if (s_->to_title) {
            std::printf("config: return to title\n");
            return close(Result::ReturnToTitle);
        }
        return Result::Running;
    }
    if (mode_ == Mode::ConfirmDefaults) {
        if (in.Repeat(Key::Left) || in.Repeat(Key::Right) || in.Repeat(Key::Up) || in.Repeat(Key::Down)) {
            yes_ ^= 1;
            game.PlayUi(audio::UiSound::Select);
        } else if (in.Pressed(Key::Confirm)) {
            game.PlayUi(audio::UiSound::Ok);
            if (yes_ == 0) Defaults(game);
            else std::printf("config: defaults kept\n");
            mode_ = Mode::Rows;
        } else if (back) {
            game.PlayUi(audio::UiSound::Select);
            std::printf("config: defaults kept\n");
            mode_ = Mode::Rows;
        }
        return Result::Running;
    }
    if (mode_ == Mode::Remap || mode_ == Mode::Capture) return TickRemap(game);
    if (mode_ == Mode::TouchEdit) return TickTouch(game);

    const std::vector<Row> rows = TabRows(tab_);
    const int n = static_cast<int>(rows.size());
    row_ = std::clamp(row_, 0, n - 1);
    const pad::Row &pg = pad::Of(pad::Act::MenuPage);
    int tab_step = in.Repeat(pg.key) ? -1 : in.Repeat(pg.key2) || in.Pressed(Key::Select) ? 1 : 0;
    if (tap) {  // (the mouse: a tab, or a row: picked, then Confirm)
        const float tx = static_cast<float>(in.touch_x()), ty = static_cast<float>(in.touch_y());  // (T175: the page's places already, GameCore::OnEvent)
        if (ty >= kTabY && ty < kTabY + kTabH) {
            float x = kBoxX + kSide;
            const float gap = TabGap();
            for (int t = 0; t < kTabs; ++t) {
                const float w = static_cast<float>(render::BitmapFont::TextWidth(TabText(t), kScale));
                if (tx >= x - gap / 2.f && tx < x + w + gap / 2.f && t != tab_) tab_step = t - tab_;
                x += w + gap;
            }
        }
        for (int r = 0; r < n; ++r) {
            const float y = r < n - 3 ? kRow0 + kStep * static_cast<float>(r) : kFooterY + kStep * static_cast<float>(r - (n - 3));
            if (ty >= y - 2.f && ty < y + kStep - 2.f && tx >= kBoxX && tx < kBoxX + kBoxW) row_ = r;
        }
    }
    if (tab_step) {
        tab_ = (tab_ + kTabs + tab_step) % kTabs;
        row_ = 0;
        game.PlayUi(audio::UiSound::Select);
        std::printf("config: tab %s\n", TabName(tab_));
        LogRows(game);
        return Result::Running;
    }
    const Row row = rows[static_cast<size_t>(row_)];
    if (in.Repeat(Key::Up)) {
        row_ = (row_ + n - 1) % n;
        game.PlayUi(audio::UiSound::Select);
    } else if (in.Repeat(Key::Down)) {
        row_ = (row_ + 1) % n;
        game.PlayUi(audio::UiSound::Select);
    } else if (in.Repeat(Key::Left) || in.Repeat(Key::Right)) {
        if (Enabled(game, row) && Step(game, row, in.Repeat(Key::Left) ? -1 : 1)) game.PlayUi(audio::UiSound::Select);
    } else if (back) {
        Run(game, 0, true);
        if (menucls::I32(im, 0x14) == 0) return close(Result::Back);
    } else if (in.Pressed(Key::Confirm) || tap) {
        if (row == Row::Help) {
            game.PlayUi(audio::UiSound::Ok);
            Run(game, 0x1b1);
            if (menucls::I32(im, 0x14) == 11) {
                mode_ = Mode::Help;
                pc_keys_ = true, keys_page_ = 0, keys_scroll_ = 0;
                std::printf("config: help controls\n");
            }
        } else if (row == Row::Quit) {
            if (!can_quit_) {
                game.PlayUi(audio::UiSound::Failed);
            } else {
                game.PlayUi(audio::UiSound::Ok);
                Run(game, 0x1b2);
                if (menucls::I32(im, 0x40) == 1) mode_ = Mode::ConfirmQuit;
            }
        } else if (row == Row::Defaults) {
            game.PlayUi(audio::UiSound::Ok);
            mode_ = Mode::ConfirmDefaults;
            yes_ = 1;
            std::printf("config: back to defaults?\n");
        } else if (row == Row::PadButtons || row == Row::KeyButtons) {
            game.PlayUi(audio::UiSound::Ok);
            remap_pad_ = row == Row::PadButtons;
            remap_row_ = 0;
            remap_note_.clear();
            mode_ = Mode::Remap;
            std::printf("config: %s page\n", remap_pad_ ? "pad" : "key");
        } else if (row == Row::TouchLayout) {
            game.PlayUi(audio::UiSound::Ok);
            mode_ = Mode::TouchEdit;
            touch_was_ = game.assets().settings.touch_layout;
            platform::TouchEdit(true);
            std::printf("config: touch layout\n");
        } else if (!Enabled(game, row)) {
            game.PlayUi(audio::UiSound::Failed);
        } else if (Step(game, row, 1) || Step(game, row, -1)) {
            // Confirm on a two-way choice toggles it.
            game.PlayUi(audio::UiSound::Select);
        }
    }
    return Result::Running;
}

// The help of the row under the hand: the original's rows DrawConfig's view (VERIFIED, emu_view) with the row's button as the
// active item; the port's rows their own line.
// PARITY: GLUE-ADAPTER
std::string ConfigScreen::Description(GameCore &game, Row row) const {
    static constexpr int32_t kButton[] = {0x1a7, 0x1a8, 0x1a9, 0x1aa, 0x1ab, 0x1ac, 0x1ad, 0x1ae, 0x1b0, 0x1b1, 0x1b2};  // by Row
    static constexpr int32_t kPage[] = {0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2};
    const GameSettings &st = game.assets().settings;
    switch (row) {
        case Row::None: return {};
        case Row::TouchButtons: return lang::PhoneText(lang::kTouchButtonsHelp);
        case Row::TouchLayout: return lang::PhoneText(lang::kTouchLayoutHelp);
        case Row::TouchOpacity: return lang::PhoneText(lang::kTouchOpacityHelp);
        case Row::TouchVibration: return lang::PhoneText(lang::kTouchVibrationHelp);
        case Row::PartyPosition: return lang::Tr("Where the party stands. New: further right. Original: Android's places.");
        case Row::Transition: return lang::Tr("How battles begin. New: a ring or lightning. Classic: a zoom and a white flash.");
        case Row::AlwaysDash: return lang::Tr("On: walk at dash speed in towns and dungeons; holding {} then walks.", {pad::Label(pad::Act::Dash)});
        case Row::MessageText: return lang::Tr("Fast: the dialogue appears letter by letter (a key shows the rest). Instant: the whole page at once.");
        case Row::Screen: return lang::Tr("Borderless: the whole monitor at its own resolution. Windowed: a window of the size below. Esc switches too.");
        case Row::WindowSize: return lang::Tr(st.windowed ? "The window's size: the sizes that fit this monitor." : "The window's size (with Screen: Windowed).");
        case Row::ScreenShape: return lang::Tr("Full screen: the picture fills the screen. 16:9: a 16:9 picture in the middle, black around it.");
        case Row::FpsCap: return lang::Tr("Pictures drawn a second. The game itself always runs 30 steps a second.");
        case Row::Vsync: {
            if (platform::PhoneRows()) return lang::PhoneText(lang::kVsyncHelp);
            std::string t = lang::Tr("On: each picture waits for the monitor (no tearing). Off: no waiting.");
            if (!st.vsync && platform::GetSwapInterval() != 0) t += lang::Tr(" Your graphics driver keeps it on.");
            return t;
        }
        case Row::Language: return lang::Tr("The language of every text. It changes at once.");
        case Row::PadButtons: return lang::Tr("Give the controller's actions other buttons.");
        case Row::KeyButtons: return lang::Tr("Give the keyboard's actions other keys.");
        case Row::Defaults: return lang::Tr("Every setting back to its first value (the language stays).");
        case Row::RandomEncounters: return lang::Tr("Half: half as many random battles. Off: none. Story and boss battles still happen.");
        case Row::ExpMult: return lang::Tr("The EXP a won battle gives, times this. 1x: the game's own.");
        case Row::ApMult: return lang::Tr("The AP (job points) a won battle gives, times this. 1x: the game's own.");
        case Row::JpMult: return lang::Tr("The JP the story gives (to raise a job's highest level), times this. 1x: the game's own.");
        case Row::GilMult: return lang::Tr("The gil a won battle gives, times this (not shops, chests or events). 1x: the game's own.");
        case Row::AllJobs: return lang::Tr("On: every main character may also take the other side's jobs. Off: anyone in one becomes Jobless.");
        default: break;
    }
    menucls::Menu menu = s_->menu;
    menucls::SetI32(menu.m, 0x10, 8);
    menucls::SetI32(menu.m, 0x28, kPage[static_cast<size_t>(row)]);
    for (auto &b : menu.config_button) b.on = 1;
    menu.config_active = kButton[static_cast<size_t>(row)];
    MenuViewSource none;
    return RecordMenu(game, menu, s_->g, none).Text(0x1a1);
}

// A row's label is its own; its value: one text, or the choices with the one in force.
// PARITY: ENHANCEMENT (Milestone 149, T10) the rows' values (the original's words: system_message table 0)
std::string ConfigScreen::Value(GameCore &game, Row row, std::vector<std::string> *choices, int *chosen) const {
    const GameSettings &st = game.assets().settings;
    const auto m = [&](int id, const char *fb) { return menu::Msg(game, id, fb); };
    const auto two = [&](std::string a, std::string b, bool second) {
        *choices = {std::move(a), std::move(b)};
        *chosen = second ? 1 : 0;
        return std::string();
    };
    switch (row) {
        case Row::Bgm: return std::to_string(st.bgm_volume);
        case Row::Se: return std::to_string(st.se_volume);
        case Row::Control:
            *choices = {m(kMsgDefault, "Default"), m(kMsgSlide, "Slide"), m(kMsgFix, "Fix")};
            *chosen = st.control;
            return {};
        case Row::Minimap: return two(m(kMsgOn, "On"), m(kMsgOff, "Off"), !st.minimap);
        case Row::BattleMode: return two(m(kMsgActive, "Active"), m(kMsgWait, "Wait"), st.battle_wait);
        case Row::Cursor: return two(m(kMsgReturn, "Return"), m(kMsgRemember, "Remember"), st.cursor_remember);
        case Row::Speed:
        case Row::Messages:
            *choices = {"1", "2", "3", "4", "5", "6"};
            *chosen = (row == Row::Speed ? st.battle_speed : st.message_speed) - 1;
            return {};
        case Row::BgmMode: return two(m(kMsgOriginal, "Original"), m(kMsgArrange, "Arrange"), !st.bgm_original);
        case Row::Transition: return two(lang::Tr("New"), lang::Tr("Classic"), st.battle_classic);
        case Row::PartyPosition: return two(lang::Tr("New"), lang::Tr("Original"), st.party_original);
        case Row::AlwaysDash: return two(m(kMsgOn, "On"), m(kMsgOff, "Off"), !st.always_dash);
        case Row::MessageText: return two(lang::Tr("Fast"), lang::Tr("Instant"), !st.message_typing);
        case Row::TouchButtons: return two(lang::PhoneText(lang::kTouchAuto), m(kMsgOff, "Off"), st.touch_off);
        case Row::TouchLayout: return lang::PhoneText(lang::kTouchEdit);
        case Row::TouchOpacity: return std::to_string(st.touch_opacity) + "%";
        case Row::TouchVibration: return two(m(kMsgOn, "On"), m(kMsgOff, "Off"), !st.touch_vibration);
        case Row::Screen: return two(lang::Tr("Borderless"), lang::Tr("Windowed"), st.windowed);
        case Row::ScreenShape: return two(lang::Tr("Full screen"), "16:9", st.wide_169);
        case Row::WindowSize: return std::to_string(st.window_w) + " x " + std::to_string(st.window_h);
        case Row::FpsCap:
            *choices = {"60", "120", lang::Tr("Uncapped")};
            *chosen = st.fps_cap == 60 ? 0 : st.fps_cap == 120 ? 1 : 2;
            return {};
        case Row::Language:  // (each in its own name; Milestone 223: the six do not fit beside each other -- the current one alone, as Window size)
            for (const lang::Offered &o : lang::List())
                if (o.id == lang::Current()) return o.name;
            return {};
        case Row::Vsync: return two(m(kMsgOn, "On"), m(kMsgOff, "Off"), !st.vsync);
        case Row::RandomEncounters:  // (T50; T183)
            *choices = {m(kMsgOn, "On"), lang::Tr("Half"), m(kMsgOff, "Off")};
            *chosen = 2 - st.random_encounters;
            return {};
        case Row::AllJobs: return two(m(kMsgOn, "On"), m(kMsgOff, "Off"), !st.all_jobs);  // (T150)
        case Row::ExpMult: case Row::ApMult: case Row::JpMult: case Row::GilMult:
            *choices = {cheats::kMultName, cheats::kMultName + cheats::kMults};
            *chosen = row == Row::ExpMult ? st.exp_mult : row == Row::ApMult ? st.ap_mult : row == Row::JpMult ? st.jp_mult : st.gil_mult;
            return {};
        default: return {};
    }
}

// A row's label (system_message table 0 for the original's rows; the port's rows their own words).
// PARITY: ENHANCEMENT (Milestone 149, T10; Milestone 181 a function of its own for T106's Settings page)
std::string ConfigScreen::Label(GameCore &game, Row row) {
    switch (row) {
        case Row::Bgm: return menu::Msg(game, kMsgBgm, "BGM");
        case Row::Se: return menu::Msg(game, kMsgSe, "SE");
        case Row::Control: return menu::Msg(game, kMsgControl, "Control");
        case Row::Minimap: return menu::Msg(game, kMsgMinimap, "Display minimap");
        case Row::BattleMode: return menu::Msg(game, kMsgBattleMode, "Battle mode");
        case Row::Cursor: return menu::Msg(game, kMsgCursor, "Cursor location");
        case Row::Speed: return menu::Msg(game, kMsgBattleSpeed, "Battle speed");
        case Row::Messages: return menu::Msg(game, kMsgBattleMessages, "Battle messages");
        case Row::BgmMode: return menu::Msg(game, kMsgBgmMode, "BGM Mode");
        case Row::Help: return menu::Msg(game, kMsgHelp, "Help");
        case Row::Quit: return menu::Msg(game, kMsgReturnTitle, "Return to title");
        case Row::Transition: return lang::Tr("Battle Transition");
        case Row::PartyPosition: return lang::Tr("Party Position");
        case Row::AlwaysDash: return lang::Tr("Always Dash");
        case Row::MessageText: return lang::Tr("Message Text");
        case Row::Screen: return lang::Tr("Screen");
        case Row::WindowSize: return lang::Tr("Window size");
        case Row::ScreenShape: return lang::Tr("Screen Shape");
        case Row::FpsCap: return lang::Tr("FPS Cap");
        case Row::Vsync: return lang::Tr("VSync");
        case Row::Language: return lang::Tr("Language");
        case Row::PadButtons: return lang::Tr("Controller buttons");
        case Row::KeyButtons: return lang::Tr("Keyboard keys");
        case Row::TouchButtons: return lang::PhoneText(lang::kTouchButtons);
        case Row::TouchLayout: return lang::PhoneText(lang::kTouchLayout);
        case Row::TouchOpacity: return lang::PhoneText(lang::kTouchOpacity);
        case Row::TouchVibration: return lang::PhoneText(lang::kTouchVibration);
        case Row::Defaults: return lang::Tr("Back to defaults");
        case Row::RandomEncounters: return lang::Tr("Random Encounters");  // (T50)
        case Row::ExpMult: return lang::Tr("EXP Multiplier");
        case Row::ApMult: return lang::Tr("AP Multiplier");
        case Row::JpMult: return lang::Tr("JP Multiplier");
        case Row::GilMult: return lang::Tr("Gil Multiplier");
        case Row::AllJobs: return lang::Tr("Characters Can Use All Jobs");  // (T150: the user's words)
        case Row::None: break;
    }
    return {};
}

// PARITY: ENHANCEMENT (Milestone 149, T10) the page in THE T26 STYLE: i-mode's box (game/imode_window) on black, plain lists, the
// chosen row black + yellow 1 up-left + the hand 34 left (17 i-mode px), the rows that cannot be chosen grey
void ConfigScreen::DrawRows(GameCore &game) const {
    const render::Viewport &v = game.view();
    const float ox = std::floor(v.safe_x), oy = std::floor(v.safe_y);
    const render::BitmapFont &font = game.assets().font;
    const auto text = [&](const std::string &t, float x, float y, const render::Color &c) { font.Draw(t, ox + x, oy + y, kScale, c, menu::kShadow); };
    const auto chosen = [&](const std::string &t, float x, float y) {
        cursor::DrawListHand(game, ox + x - kHandRoom, oy + y - 8.f, age_);
        font.Draw(t, ox + x, oy + y, kScale, kBlack, menu::kShadow);
        font.Draw(t, ox + x - 1.f, oy + y - 1.f, kScale, kChosen, menu::kShadow);
    };
    const auto width = [](const std::string &t) { return static_cast<float>(render::BitmapFont::TextWidth(t, kScale)); };
    // Tabs.
    imode::DrawBox(game, ox + kBoxX, oy + kTabY, kBoxW, kTabH);
    float x = kBoxX + kSide;
    for (int t = 0; t < kTabs; ++t) {
        if (t == tab_) {
            font.Draw(TabText(t), ox + x, oy + kTabText, kScale, kBlack, menu::kShadow);
            font.Draw(TabText(t), ox + x - 1.f, oy + kTabText - 1.f, kScale, kChosen, menu::kShadow);
        } else {
            text(TabText(t), x, kTabText, kImodeGrey);
        }
        x += width(TabText(t)) + TabGap();
    }
    // (T106, Milestone 181: no key hint at the bar's right -- the keys are the Controls page's)
    // Rows.
    imode::DrawBox(game, ox + kBoxX, oy + kRowsY, kBoxW, kRowsH);
    const std::vector<Row> rows = TabRows(tab_);
    const int n = static_cast<int>(rows.size());
    render::FillRect(ox + kBoxX + kSide, oy + kLineY, kBoxW - 2.f * kSide, 2.f, kImodeGrey);  // (1 i-mode px: the line between)
    for (int r = 0; r < n; ++r) {
        const Row row = rows[static_cast<size_t>(r)];
        const float y = r < n - 3 ? kRow0 + kStep * static_cast<float>(r) : kFooterY + kStep * static_cast<float>(r - (n - 3));
        const std::string label = Label(game, row);
        const bool on = Enabled(game, row);
        if (r == row_ && (mode_ == Mode::Rows || mode_ == Mode::ConfirmDefaults || mode_ == Mode::ConfirmQuit)) chosen(label, kLabelX, y);
        else text(label, kLabelX, y, on ? kImodeWhite : kImodeGrey);
        std::vector<std::string> choices;
        int pick = -1;
        const std::string one = Value(game, row, &choices, &pick);
        // (T150, Milestone 212: a label longer than the value column -- "Characters Can Use All Jobs" -- has its choices after it, the
        //  rows' 24 px apart as the choices are; every other label ends before kValueX: unchanged)
        float vx = std::max(kValueX, kLabelX + width(label) + 24.f);
        if (row == Row::Speed || row == Row::Messages) {
            text(menu::Msg(game, kMsgFast, "Fast"), vx, y, kImodeGrey);
            vx += width(menu::Msg(game, kMsgFast, "Fast")) + 16.f;
        }
        if (!one.empty()) text(one, vx, y, on ? kImodeWhite : kImodeGrey);
        for (size_t i = 0; i < choices.size(); ++i) {
            text(choices[i], vx, y, on && static_cast<int>(i) == pick ? kImodeWhite : kImodeGrey);
            vx += width(choices[i]) + (choices.size() > 3 ? 12.f : 24.f);
        }
        if (row == Row::Speed || row == Row::Messages) text(menu::Msg(game, kMsgSlow, "Slow"), vx + 4.f, y, kImodeGrey);
    }
    // (T106, Milestone 181: no help box and no key line -- each row's description is the Help row's "Settings" page; Back to defaults'
    //  question in a box of its own over the rows. FFD_T106_CANARY=config: the old box and its key line over the rows' foot -> fails)
    if (const char *c = std::getenv("FFD_T106_CANARY"); c && std::string(c) == "config") {
        imode::DrawBox(game, ox + kBoxX, oy + 274.f, kBoxW, 110.f);
        text(pad::Label(pad::Act::MenuChoose) + ": choose   " + pad::Label(pad::Act::MenuBack) + ": back", kBoxX + kSide, 274.f + 110.f - kRoom - 20.f, kImodeGrey);
    }
    if (mode_ == Mode::ConfirmDefaults) {
        imode::DrawBox(game, ox + kAskX, oy + kAskY, kAskW, kAskH);
        text(lang::Tr("Set every setting back to its first value?"), kAskX + kSide, kAskY + kRoom + 2.f, kImodeWhite);
        const float qy = kAskY + kRoom + 2.f + 34.f;
        const std::string yn[2] = {lang::Tr("Yes"), lang::Tr("No")};
        float qx = kAskX + kSide + kHandRoom;
        for (int i = 0; i < 2; ++i) {
            if (i == yes_) chosen(yn[i], qx, qy);
            else text(yn[i], qx, qy, kImodeWhite);
            qx += width(yn[i]) + 24.f + kHandRoom;
        }
    }
}

// PARITY: ENHANCEMENT (Milestone 149, T11) the remap pages in THE T26 STYLE
void ConfigScreen::DrawRemap(GameCore &game) const {
    const render::Viewport &v = game.view();
    const float ox = std::floor(v.safe_x), oy = std::floor(v.safe_y);
    const render::BitmapFont &font = game.assets().font;
    const platform::PadKind kind = platform::CurrentPad();
    const auto text = [&](const std::string &t, float x, float y, const render::Color &c) { font.Draw(t, ox + x, oy + y, kScale, c, menu::kShadow); };
    imode::DrawBox(game, ox + kBoxX, oy + kTabY, kBoxW, kRemapTabH);
    const char *pad_name = kind == platform::PadKind::PlayStation ? "PlayStation" : kind == platform::PadKind::Switch ? "Switch" : "Controller";
    text(remap_pad_ ? lang::Tr("{} buttons", {pad_name == std::string("Controller") ? lang::Tr(pad_name) : std::string(pad_name)}) : lang::Tr("Keyboard keys"), kBoxX + kSide, kTabY + kRoom, kImodeWhite);
    // (T106, Milestone 181: no "B: back" hint at the bar's right -- the keys are the Controls page's)
    imode::DrawBox(game, ox + kBoxX, oy + kRemapRowsY, kBoxW, kRemapRowsH);
    for (int r = 0; r <= kRemapRows; ++r) {
        const float y = kRemapRow0 + kRemapStep * static_cast<float>(r);
        const std::string label = lang::Tr(r < kRemapRows ? RemapRole(kRemapKeys[r]) : "Back to defaults");
        if (r == remap_row_) {
            cursor::DrawListHand(game, ox + kLabelX - kHandRoom, oy + y - 8.f, age_);
            font.Draw(label, ox + kLabelX, oy + y, kScale, kBlack, menu::kShadow);
            font.Draw(label, ox + kLabelX - 1.f, oy + y - 1.f, kScale, kChosen, menu::kShadow);
        } else {
            text(label, kLabelX, y, kImodeWhite);
        }
        if (r == kRemapRows) continue;
        const Key k = kRemapKeys[r];
        std::string val = remap_pad_ ? pad::SourceName(platform::OnTouchPad() ? platform::DefaultPadBinding(k) : platform::PadBinding(k), kind) : platform::KeyBinding(k);
        if (mode_ == Mode::Capture && r == remap_row_) val = "...";
        text(val, kRemapValueX, y, kImodeWhite);
    }
    imode::DrawBox(game, ox + kBoxX, oy + kRemapHelpY, kBoxW, kRemapHelpH);
    std::string line;
    if (mode_ == Mode::Capture) {
        line = lang::Tr(remap_pad_ ? "Press the new button ({})" : "Press the new key ({})", {std::to_string((capture_left_ + 29) / 30)});
    } else if (!remap_note_.empty()) {
        line = remap_note_;
    } else if (remap_row_ < kRemapRows) {
        const Key k = kRemapKeys[remap_row_];
        for (const pad::Row &r : pad::Rows())
            if (r.key == k || r.key2 == k) line += (line.empty() ? "" : lang::BreakAnywhere() ? "、" : ", ") + lang::Tr(r.what);
    } else {
        line = lang::Tr("Every button of this page back to its first place.");
    }
    const auto ls = Wrap(line, kBoxW - 2.f * kSide);
    if (!ls.empty()) text(ls[0], kBoxX + kSide, kRemapHelpY + kRoom, kImodeWhite);
    // (TEXT ROOM, Milestone 154: one line here; the menu keys that stay are the Controls page's Menus rows)
}

// The on-screen buttons' editor (the Android version, user 2026-12-23, from a mock-up): a window between the two thumbs' buttons.
namespace {
constexpr float kTouchX = 150.f, kTouchY = 60.f, kTouchW = 340.f, kTouchH = 200.f;
constexpr float kTouchSizeY = kTouchY + 62.f, kTouchOpY = kTouchSizeY + 40.f, kTouchFootY = kTouchOpY + 38.f;
constexpr float kTouchMinus = kTouchX + 168.f, kTouchBar = kTouchMinus + 34.f, kTouchPlus = kTouchBar + 88.f, kTouchKey = 28.f;
constexpr float kTouchFootH = 40.f, kTouchFootW = 146.f, kTouchResetX = kTouchX + 16.f, kTouchDoneX = kTouchX + kTouchW - 16.f - kTouchFootW;
}  // namespace

// PARITY: ENHANCEMENT the on-screen buttons' editor
ConfigScreen::Result ConfigScreen::TickTouch(GameCore &game) {
    PadInput &in = game.input();
    GameSettings &st = game.assets().settings;
    const auto done = [&] {
        st.touch_layout = platform::TouchLayout();
        if (st.touch_layout != touch_was_) st.port_rows_changed = dirty_ = true;
        platform::TouchEdit(false);
        mode_ = Mode::Rows;
        game.PlayUi(audio::UiSound::Ok);
        std::printf("config: touch layout done \"%s\"\n", st.touch_layout.c_str());
        return Result::Running;
    };
    if (in.Pressed(Key::Cancel) || in.Pressed(Key::Confirm) || in.Pressed(Key::Menu)) return done();  // (a pad connected meanwhile)
    if (!in.TouchPressed()) return Result::Running;
    const float x = static_cast<float>(in.touch_x()), y = static_cast<float>(in.touch_y());  // (the page's own places: GameCore::OnEvent)
    const auto on = [&](float bx, float by, float w, float h) { return x >= bx - 6.f && x < bx + w + 6.f && y >= by - 5.f && y < by + h + 5.f; };
    const float key = kTouchKey, up = -6.f;
    if (on(kTouchDoneX, kTouchFootY, kTouchFootW, kTouchFootH)) return done();
    if (on(kTouchResetX, kTouchFootY, kTouchFootW, kTouchFootH)) {
        platform::TouchReset();
        game.PlayUi(audio::UiSound::Ok);
        std::printf("config: touch layout reset\n");
    } else if (int d = on(kTouchMinus, kTouchSizeY + up, key, key) ? -1 : on(kTouchPlus, kTouchSizeY + up, key, key) ? 1 : 0; d) {
        int k = 0, step = 0;
        const bool ok = platform::TouchPicked(&k, &step) && step + d >= 1 && step + d <= 10;
        if (ok) platform::TouchSize(d);
        game.PlayUi(ok ? audio::UiSound::Select : audio::UiSound::Failed);
    } else if (d = on(kTouchMinus, kTouchOpY + up, key, key) ? -1 : on(kTouchPlus, kTouchOpY + up, key, key) ? 1 : 0; d) {
        game.PlayUi(Step(game, Row::TouchOpacity, d) ? audio::UiSound::Select : audio::UiSound::Failed);
    }
    return Result::Running;
}

// PARITY: ENHANCEMENT the on-screen buttons' editor
void ConfigScreen::DrawTouch(GameCore &game) const {
    const render::Viewport &v = game.view();
    const float ox = std::floor(v.safe_x), oy = std::floor(v.safe_y);
    const render::BitmapFont &font = game.assets().font;
    const auto text = [&](const std::string &t, float x, float y, const render::Color &c) { font.Draw(t, ox + x, oy + y, kScale, c, menu::kShadow); };
    const auto width = [](const std::string &t) { return static_cast<float>(render::BitmapFont::TextWidth(t, kScale)); };
    // Where the battle's windows lie, the places to keep free: outlines (the battle's view is 384 high, the menus' another).
    const float whole = static_cast<float>(v.vh), wide = static_cast<float>(v.vw), k384 = whole / 384.f;
    const float top = std::floor(whole * 0.6875f), split = std::floor(wide - 268.f * k384);
    const auto outline = [&](float x0, float x1) {
        render::FillRect(x0, top, x1 - x0, whole - top, {0.05f, 0.05f, 0.2f, 1.f});
        for (const float yy : {top, whole - 2.f}) render::FillRect(x0, yy, x1 - x0, 2.f, kImodeGrey);
        for (const float xx : {x0, x1 - 2.f}) render::FillRect(xx, top, 2.f, whole - top, kImodeGrey);
    };
    outline(0.f, split), outline(split, wide);
    imode::DrawBox(game, ox + kTouchX, oy + kTouchY, kTouchW, kTouchH);
    text(lang::PhoneText(lang::kTouchDrag), kTouchX + kSide, kTouchY + kRoom + 8.f, kImodeWhite);
    int k = 0, step = 0;
    const bool picked = platform::TouchPicked(&k, &step);
    std::string size = lang::PhoneText(lang::kTouchSize);
    if (picked) size += " " + (k < 0 ? std::string("+") : pad::PadName(static_cast<Key>(k), platform::PadKind::Xbox));
    const auto row = [&](const std::string &label, float y, int value, bool on) {
        text(label, kTouchX + kSide, y, on ? kChosen : kImodeGrey);
        const render::Color c = on ? kImodeWhite : kImodeGrey;
        for (const float bx : {kTouchMinus, kTouchPlus}) {
            const float x0 = ox + bx, y0 = oy + y - 6.f, e = kTouchKey;
            render::FillRect(x0, y0, e, 2.f, c), render::FillRect(x0, y0 + e - 2.f, e, 2.f, c);
            render::FillRect(x0, y0, 2.f, e, c), render::FillRect(x0 + e - 2.f, y0, 2.f, e, c);
            render::FillRect(x0 + 8.f, y0 + 13.f, e - 16.f, 2.f, c);
            if (bx == kTouchPlus) render::FillRect(x0 + 13.f, y0 + 8.f, 2.f, e - 16.f, c);
        }
        for (int i = 0; i < 10; ++i) render::FillRect(ox + kTouchBar + 8.f * static_cast<float>(i), oy + y, 6.f, 16.f, on && i < value ? kImodeWhite : render::Color{0.28f, 0.28f, 0.53f, 1.f});
    };
    row(size, kTouchSizeY, step, picked);
    row(lang::PhoneText(lang::kTouchOp), kTouchOpY, game.assets().settings.touch_opacity / 10, true);
    const auto foot = [&](const std::string &t, float x) {
        imode::DrawBox(game, ox + x, oy + kTouchFootY, kTouchFootW, kTouchFootH);
        text(t, x + std::floor((kTouchFootW - width(t)) * 0.25f) * 2.f, kTouchFootY + 13.f, kImodeWhite);
    };
    foot(lang::PhoneText(lang::kTouchReset), kTouchResetX);
    foot(lang::PhoneText(lang::kTouchDone), kTouchDoneX);
}

// PARITY: ENHANCEMENT (Milestone 149, T10) the page's drawing
void ConfigScreen::Draw(GameCore &game, bool held) const {
    if (!active_ && !held) return;
    const imode::FrameScreen screen("config");
    if (mode_ == Mode::Help && !pc_keys_) {
        DrawHelpView(game, s_->menu, s_->g, s_->help, age_);  // (T106, Milestone 181: no key hint under it)
        return;
    }
    if (mode_ == Mode::Help) {
        DrawControls(game);
        return;
    }
    const render::Viewport &v = game.view();
    render::FillRect(0.f, 0.f, static_cast<float>(v.vw), static_cast<float>(v.vh), kBlack);
    if (mode_ == Mode::TouchEdit) return DrawTouch(game);
    if (mode_ == Mode::Remap || mode_ == Mode::Capture) return DrawRemap(game);
    DrawRows(game);
    if (mode_ == Mode::ConfirmQuit) s_->dialog.Draw(game);
}

// PARITY: ENHANCEMENT (M155) the controls page's lines: each row's three columns (what, the pad's key, the keyboard's) wrapped in their
// widths at the one font size, a row as many lines as its longest column
std::vector<ConfigScreen::ControlsLine> ConfigScreen::ControlsLines(int group, int pad_kind) {
    const pad::Group grp = static_cast<pad::Group>(group);
    const platform::PadKind kind = static_cast<platform::PadKind>(pad_kind);
    std::vector<ControlsLine> out;
    for (const pad::Row &r : pad::Rows()) {
        if (r.group != grp || (r.act == pad::Act::FullScreen && platform::PhoneRows())) continue;
        const std::vector<std::string> col[3] = {menu::WrapText(lang::Tr(r.what), kControlsW[0]), menu::WrapText(pad::PadLabel(r, kind), kControlsW[1]),
                                                 menu::WrapText(pad::KeyboardLabel(r), kControlsW[2])};
        const size_t n = std::max({col[0].size(), col[1].size(), col[2].size()});
        for (size_t i = 0; i < n; ++i) {
            ControlsLine l;
            l.first = i == 0;
            for (int c = 0; c < 3; ++c) l.col[c] = i < col[c].size() ? col[c][i] : std::string();
            out.push_back(l);
        }
    }
    return out;
}

// PARITY: ENHANCEMENT (Milestone 181, T106) the Help pages' lines: a controls group, or (page 4) the tab's settings, each row's label and
// its description (the text the help box under the rows showed before T106) wrapped in the two key columns' width
std::vector<ConfigScreen::ControlsLine> ConfigScreen::PageLines(GameCore &game) const {
    if (keys_page_ != 3) return ControlsLines(keys_page_, static_cast<int>(platform::CurrentPad()));
    std::vector<ControlsLine> out;
    for (const Row row : TabRows(tab_)) {
        if (row == Row::Help) continue;
        const std::vector<std::string> what = menu::WrapText(Label(game, row), kControlsW[0]);
        const std::vector<std::string> desc = menu::WrapText(Description(game, row), kControlsX[2] + kControlsW[2] - kControlsX[1]);
        const size_t n = std::max(what.size(), desc.size());
        for (size_t i = 0; i < n; ++i) {
            ControlsLine l;
            l.first = i == 0;
            l.col[0] = i < what.size() ? what[i] : std::string();
            l.col[1] = i < desc.size() ? desc[i] : std::string();
            out.push_back(l);
        }
    }
    return out;
}

// PARITY: ENHANCEMENT (M155) how many lines from `top` fit the page's area (a row's first line after another row: kControlsRowGap more)
int ConfigScreen::ControlsFit(const std::vector<ControlsLine> &lines, int top) {
    float h = 0.f;
    int n = 0;
    for (size_t i = static_cast<size_t>(std::max(0, top)); i < lines.size(); ++i, ++n) {
        h += (lines[i].first && n > 0 ? kControlsRowGap : 0.f) + 22.f;
        if (h - 2.f > kControlsH) break;
    }
    return n;
}

// PARITY: ENHANCEMENT (M155) the last first line the scroll goes to: the one from which every line fits
int ConfigScreen::ControlsMost(const std::vector<ControlsLine> &lines) {
    int top = 0;
    while (top < static_cast<int>(lines.size()) && top + ControlsFit(lines, top) < static_cast<int>(lines.size())) ++top;
    return top;
}

// PARITY: ENHANCEMENT (Milestone 147, T7) the controls page: one group of game/pad_layout's rows, pad and keyboard side by side
// (the pad's names follow the pad in use), the keys that turn it and close it from the same table
void ConfigScreen::DrawControls(GameCore &game) const {
    const pad::Group grp = static_cast<pad::Group>(keys_page_);
    const platform::PadKind kind = platform::CurrentPad();
    const char *pad_name = kind == platform::PadKind::PlayStation ? "PlayStation" : kind == platform::PadKind::Switch ? "Switch" : "Controller";
    const imode::FrameScreen screen("controls");
    menu::Clear(game);
    menu::Box(game, 0.f, 0.f, 640.f, 384.f);  // (T106: to the bottom margin, no navigation lines under it)
    const std::string page = " (" + std::to_string(keys_page_ + 1) + "/" + std::to_string(kKeyPages) + ")";
    menu::Header(game, keys_page_ == 3 ? lang::Tr("Settings: ") + TabText(tab_) + page : lang::Tr("Controls: ") + lang::Tr(pad::GroupName(grp)) + page, false);
    // (M155, TEXT ROOM AND ONE FONT: the one font size; each column wraps in its width, the rows split by grey lines; the page scrolls
    //  with Up / Down when its lines do not fit)
    float y = menu::kBodyY - 30.f;
    if (keys_page_ == 3) {
        menu::Text(game, lang::Tr("What it does"), kControlsX[1], y, menu::kYellow);
    } else {
        menu::Text(game, pad_name == std::string("Controller") ? lang::Tr(pad_name) : std::string(pad_name), kControlsX[1], y, menu::kYellow);
        if (!platform::PhoneRows()) menu::Text(game, lang::Tr("Keyboard"), kControlsX[2], y, menu::kYellow);
    }
    y += 26.f;
    // (FFD_HELP_DUMP=1, tests: each group's lines once, as drawn -- T11's labels after a remap)
    static int dumped = -1;
    const bool dump = std::getenv("FFD_HELP_DUMP") && dumped != keys_page_;
    if (dump) dumped = keys_page_;
    for (const pad::Row &r : pad::Rows())
        if (r.group == grp && dump && keys_page_ != 3) std::printf("controls: %s = %s / %s\n", r.what, pad::PadLabel(r, kind).c_str(), pad::KeyboardLabel(r).c_str());
    const std::vector<ControlsLine> lines = PageLines(game);
    const int n = static_cast<int>(lines.size()), top = std::clamp(keys_scroll_, 0, ControlsMost(lines)), shown = ControlsFit(lines, top);
    for (int i = top; i < top + shown; ++i) {
        const ControlsLine &l = lines[static_cast<size_t>(i)];
        if (l.first && i > top) y += kControlsRowGap, menu::Line(16.f, y - kControlsRowGap * 0.5f - 3.f, 588.f);
        for (int c = 0; c < 3; ++c)
            if (!l.col[c].empty()) menu::Text(game, l.col[c], kControlsX[c], y, menu::kWhite);
        y += 22.f;
    }
    if (shown < n) menu::ScrollBar(606.f, menu::kBodyY - 6.f, 24.f, kControlsH + 4.f, n, shown, top);
    // (T106, Milestone 181: no navigation lines under the window -- it reaches the bottom margin; the key table is the page's content)
}

}  // namespace ffd::game
