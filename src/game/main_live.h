// main_live.h -- GameClass's scene machine (game/game_main.h, VERIFIED) on the port: what its calls reach. The boot logos and the
// title are drawn from the verified draw calls at the original's places (the boot and the title stay the Android version); the
// field is the FieldScene; the title's file list is the SaveScreen, its help the field menu's help page.
//
// The title on the pad: Up / Down mark an item, Confirm / Start take it (the original: the first tap marks, the second takes;
// so do the mouse and touch). Not on PC: the cloud button (top right) and the trade show's items.
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <array>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "game/config_screen.h"
#include "game/battle_system.h"
#include "game/effect_view.h"
#include "game/field_effect_live.h"
#include "game/field_event.h"
#include "game/field_menu.h"
#include "game/game_core.h"
#include "game/game_main.h"
#include "game/save_screen.h"
#include "game/sprite_list.h"

namespace ffd::game {

// The pad's keys as GameClass's key bits (0 held, 1 pressed, 2 repeating): 4 up, 0x100 down, 0x10 left, 0x40 right, 0x20 confirm
// (or a touch), 0x200000 menu, 0x400000 back.
int32_t PadWord(const PadInput &in, int mode);
// A sprite list on the 640 x 384 layout at (ox, oy).
void DrawSprites(GameCore &game, sprites::List &list, float ox, float oy);

class MainLive final : public gmain::Host, public gmain::RunHost {
public:
    MainLive(GameCore &game, gmain::State &state) : game_(game), s_(state) {}
    // One call of GameClass::run (VERIFIED gmain::RunStep): a step of the keys, MainFunc, ChangeMainFunc and the clocks.
    void Step();
    void LanguageChanged();  // Milestone 221: the title's logo in the language
    // GameClass::draw.
    void Draw(float alpha);
    // --scene field: the field without the boot and the title.
    void StartAt(int32_t mode);
    int32_t Call(gmain::Fn fn, std::initializer_list<int32_t> args) override;
    int32_t Call(gmain::RunFn fn, std::initializer_list<int32_t> args) override;
    int64_t Now() override;

private:
    void MainStep();
    struct Button {
        int32_t id = 0, message = 0, y = 0;
    };
    int32_t DrawCall(gmain::Fn fn, const int32_t *a);
    void PickItem();        // MenuWidget::Update of the title's menu
    void AddSettingsItem(); // T10: Settings under Help
    void OpenHelp();
    void DrawWipe(int32_t kind, int32_t tick, int32_t length, bool closing);
    const Button *Item(int32_t id) const;
    render::Color Faded(int32_t rgba);
    bool AutosaveOffered();  // T6: the setting on and slot 15 holds a valid image

    GameCore &game_;
    gmain::State &s_;
    uint64_t clock_ = 0;            // the steps the play clock has seen (not the port's own pause)
    // The title.
    std::unique_ptr<FieldEffects> logo_;
    uint64_t effect_ = 0;
    std::vector<Button> buttons_;
    int32_t pick_ = -1;             // the widget's result: the item taken this step
    SaveScreen files_;
    BattleSystem portraits_;        // the file list's pictures
    struct Help {
        EventSystem vm;
        BattleSystem battle;
        FieldMenu menu;
    };
    std::unique_ptr<Help> help_;
    // T10 (Milestone 149): the title's "Settings" entry under Help (the port's own row: kSettingsItem, an id the original does not
    // use) and the Config it opens ("Return to title" greyed).
    static constexpr int32_t kSettingsItem = 30;
    ConfigScreen settings_;
    GameSettings settings_before_;
    sprites::List sprites_;         // GameClass+0x11180: the error screen's box and text
    // Drawing: the colour, the small font of the copyright line, the fills of this step and the last one (the fades between them).
    float alpha_ = 1.f;
    int32_t color_ = -1;
    bool small_ = false;
    uint64_t fill_tick_ = 0;
    size_t fill_ = 0;
    std::vector<int32_t> fills_, fills_prev_;
};

}  // namespace ffd::game
