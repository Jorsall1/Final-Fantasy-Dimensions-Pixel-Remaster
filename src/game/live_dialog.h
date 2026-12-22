// live_dialog.h -- GameClass's dialog on the port (Milestone 113): the verified StartDialog / DialogExec (game/save_flow.h) and
// DialogDraw's content (game/save_view.h) with the pad's Yes / No and the port's placing. The menus, Config and the save scene
// use it.
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <cstdint>
#include <string>

#include "game/game_core.h"
#include "game/save_flow.h"

namespace ffd::game {

// The Yes / No buttons' MenuWidget::Update: 0 nothing, 1 Yes, 2 No (Left / Right / Up / Down move `cursor`, Confirm or a tap takes).
int32_t DialogPick(GameCore &game, const std::string &text, int *cursor);
void DrawLiveDialog(GameCore &game, const saveflow::State &flow, const std::string &text, int cursor, int age);

class LiveDialog {
public:
    void Start(GameCore &game, int32_t type, std::string text, bool dim);  // GameClass::StartDialog
    bool Tick(GameCore &game);                                             // DialogExec; false once it has closed
    void Draw(GameCore &game) const { DrawLiveDialog(game, flow_, text_, cursor_, age_); }
    bool open() const { return flow_.dlg != 0; }
    int32_t result() const { return flow_.dlg_result; }  // GetDialogResult: 0x64 Yes / OK, 0x65 No / back
    void set_select_se(int32_t se) { select_se_ = se; }  // SetDialogSelectSE: the Yes button's sound

private:
    struct Host;
    saveflow::State flow_;
    std::string text_;
    int cursor_ = 0, age_ = 0;
    int32_t select_se_ = 0;
};

}  // namespace ffd::game
