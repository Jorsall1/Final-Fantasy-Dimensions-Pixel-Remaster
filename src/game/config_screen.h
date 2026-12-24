// config_screen.h -- the one Config of the game's menu and the title (PHASE2.md T10 / T11, Milestone 149).
//
// The page (THE T26 STYLE, i-mode's window box on black, the port's own pad UI; ENHANCEMENT):
//   a tab window on top: Battle, Field, Sound, Display, Controls, Cheat (LB / RB turn them; Select the next one);
//   the rows window: the tab's rows, labels in one column, values in another (the value in force white, the others grey; the
//     chosen row black with its yellow copy and the i-mode hand), under a grey line the three rows of every tab: Help, Back to
//     defaults (asks first; not the language), Return to title (greyed on the title);
//   the help window: one or more lines about the chosen row and the page's keys.
//   Battle:   Battle mode (154), Battle speed (155), Battle messages (156), Cursor location (157), Battle Transition (T1)
//   Field:    Always Dash (T3), Message Text (T17), Display minimap (158), Save Anywhere (T18), Autosave in Load (T6)
//   Sound:    BGM (504), SE (505), BGM Mode (508)
//   Display:  Screen (Borderless / Windowed), Window size (only Windowed; sizes that fit the monitor), FPS Cap (60 / 120 /
//             Uncapped), VSync (On / Off), Language (Milestone 221)
//   Controls: Controller buttons, Keyboard keys (T11: their own pages), Control (506: Default / Slide / Fix)
//   Cheat:    Random Encounters (On / Off), EXP / AP / JP / Gil Multiplier (0x / 0.5x / 1x / 2x / 4x) (T50, Milestone 161; game/cheats.h)
// The original's rows still change through the VERIFIED MenuClass::ConfigFunc / HelpFunc (game/menu_page.h, Milestone 109): the
// pad's rows pick its widget items; the settings are its config words. Its info text (DrawConfig's view) explains them. The port's
// rows write GameSettings; main.cpp applies the Display rows at once (game/frame_cap.h the cap). config.ini is written when the
// page closes.
// T11's pages: one row per remappable button (platform.h) with its present button; Confirm waits for the new button (5 seconds,
// else cancelled), a button another one had is swapped with it; Back to defaults per page.
//
// This software may be modified and distributed under the terms of the MIT license.

#pragma once

#include <memory>
#include <string>
#include <vector>

#include "game/game_core.h"

namespace ffd::game {

class ConfigScreen {
public:
    enum class Result : uint8_t { Running, Back, ReturnToTitle };
    // `can_quit`: the "Return to title" row works (it is greyed on the title).
    void Open(GameCore &game, bool can_quit);
    bool active() const { return active_; }
    Result Tick(GameCore &game);
    void Draw(GameCore &game, bool held = false) const;  // held: the last picture once more after the close (T108)
    void DrawControls(GameCore &game) const;

    enum class Row : uint8_t {
        Bgm, Se, Control, Minimap, BattleMode, Cursor, Speed, Messages, BgmMode, Help, Quit, Transition,
        PartyPosition, AlwaysDash, MessageText, Screen, WindowSize, ScreenShape, FpsCap, Vsync, PadButtons, KeyButtons, Defaults,
        RandomEncounters, ExpMult, ApMult, JpMult, GilMult,  // (T50, Milestone 161: the Cheat tab)
        AllJobs,  // (T150, Milestone 212)
        Language,  // (Milestone 221, PHASE3.md)
        TouchButtons, TouchLayout, TouchOpacity, TouchVibration,  // (the Android version, user 2026-12-23)
        None
    };
    static constexpr int kTabs = 6;
    static const char *TabName(int tab);
    static float TabGap();  // T50: the room between two tab names (six fit beside the page key)
    static std::vector<Row> TabRows(int tab);  // the tab's own rows, then Help, Back to defaults, Return to title

private:
    enum class Mode : uint8_t { Rows, Help, ConfirmQuit, ConfirmDefaults, Remap, Capture, TouchEdit };
    struct Session;
    struct Host;
    // One tick of ConfigFunc with the widget item `pick` (0: none) picked; true when a setting changed.
    bool Run(GameCore &game, int32_t pick, bool back = false);
    std::shared_ptr<Session> s_;
    bool pc_keys_ = false;  // Help: the port's own controls page (T7: first)
    int keys_page_ = 0;     // its group: Field, Battle, Menus; 3 = the tab's settings (T106)
    int keys_scroll_ = 0;
    struct ControlsLine {
        bool first = false;  // a row's first line
        std::string col[3];
    };
    static constexpr float kControlsH = 294.f, kControlsRowGap = 12.f;  // the lines' area, the room around a row's grey line
    static constexpr float kControlsX[3] = {24.f, 286.f, 446.f}, kControlsW[3] = {238.f, 148.f, 156.f};
    static int ControlsFit(const std::vector<ControlsLine> &lines, int top);
    static int ControlsMost(const std::vector<ControlsLine> &lines);
    // T106 (Milestone 181): the Help pages' fourth group, "Settings": the tab's rows and their descriptions (the help box's text before)
    static constexpr int kKeyPages = 4;
    std::vector<ControlsLine> PageLines(GameCore &game) const;
    static std::vector<ControlsLine> ControlsLines(int group, int pad_kind);  // (pad::Group, platform::PadKind)   // its first line in view (M155: Up / Down)
    // Step a row's value by `d` (-1 / +1); false when it does not change.
    bool Step(GameCore &game, Row row, int d);
    bool StepPort(GameCore &game, Row row, int d);
    void Defaults(GameCore &game);
    void LoadHelp(GameCore &game);
    std::string Description(GameCore &game, Row row) const;
    static std::string Label(GameCore &game, Row row);
    void LogRows(GameCore &game) const;
    std::string Value(GameCore &game, Row row, std::vector<std::string> *choices, int *chosen) const;
    bool Enabled(GameCore &game, Row row) const;
    void DrawRows(GameCore &game) const;
    void DrawRemap(GameCore &game) const;
    std::vector<std::pair<int, int>> WindowSizes() const;
    Result TickRemap(GameCore &game);
    // The on-screen buttons' editor: a small window (size, opacity, Reset, Done); the buttons themselves are Android's (TouchPad.java).
    Result TickTouch(GameCore &game);
    void DrawTouch(GameCore &game) const;
    std::string touch_was_;

    bool active_ = false, can_quit_ = true, dirty_ = false;
    Mode mode_ = Mode::Rows;
    int tab_ = 0, row_ = 0, age_ = 0;
    // T11's pages: pad (true) or keyboard; the row; the capture's ticks left; the last change ("Confirm and Cancel swapped").
    bool remap_pad_ = true;
    int remap_row_ = 0, capture_left_ = 0;
    std::string remap_note_;
    int yes_ = 1;  // Back to defaults' question: 0 Yes, 1 No
};

}  // namespace ffd::game
