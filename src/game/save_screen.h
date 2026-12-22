// save_screen.h -- the save / load screen: GameClass's save scene (the verified states and dialogs of game/save_flow.h)
// with the pad as its input and the port's own layout. Used by the field menu's Save, the save points, the save after a cleared
// scenario (GAME_CLEAR, Milestone 113) and the title's Load Game / Resume.
//
// Layout (Android v1.2.0, 640 x 384): header "Save" / "Load" (system_message 177 / 178), an info box, a list of 15
// files, three rows visible with a scroll bar. Every text, number and picture comes from the verified draw functions
// (SaveSceneDraw, game/save_view.h; the members' pictures: ReadSaveSceneSlotImage, game/save_images.h); the placing is the port's. Bottom: Delete (227) and Back (440). Then the chosen file with the question of the
// state (DrawSaveSlotInfo's table @ 0x319d20: 53, 56, 58; 474 for Delete) and Yes / No.
//
// Pad: Up / Down pick a file, Confirm saves / loads, Select (or X) is the Delete button, Cancel backs out. Mouse /
// touch: tap a file, Delete, Back, Yes, No. (Dragging a file onto another, the original's swap, has no pad key.)
//
// This software may be modified and distributed under the terms of the MIT license.

#pragma once

#include <array>
#include <functional>
#include <string>
#include <utility>

#include "game/job_looks.h"
#include "game/game_core.h"
#include "game/menu_view_live.h"
#include "game/save_flow.h"
#include "game/save_images.h"

namespace ffd::game {

class SaveScreen {
public:
    enum class Purpose : uint8_t { Save = 0, Load = 1, Resume = 3, Clear = 5 };  // GameClass::StartSaveScene's mode
    enum class Result : uint8_t { Running, Back, Saved, Load };
    using PortraitFn = std::function<void(int image, float cx, float cy, float scale, int palette)>;  // a fldchr<image> picture
    using WriteFn = std::function<bool(int slot)>;  // GameClass::SaveGameData

    // `write` (Save) stores the game in a slot; `portrait` draws a party member's look (nullptr: none). `from_menu`: the
    // in-game menu runs (MenuClass's first byte): no opening / closing ticks. `scenario`: the one that was just cleared (Clear).
    void Open(GameCore &game, Purpose purpose, PortraitFn portrait, WriteFn write, bool from_menu, int32_t scenario = 0);
    void Close();
    bool active() const { return active_; }
    // Load: the file was read and the scene's wipe to the field has begun (the screen stays until Close). A Clear that is left
    // without saving wipes to the title the same way.
    Result Tick(GameCore &game);
    void Draw(GameCore &game, bool held = false) const;  // held: the last picture once more after the close (T108)
    int chosen() const { return flow_.slot; }           // Result::Load: the slot to load (15: the suspend image)
    int32_t result_code() const { return flow_.result; }  // GetSaveSceneResultCode: 1 left without saving

private:
    struct Host;
    MenuView View(GameCore &game) const;  // SaveSceneDraw (VERIFIED, game/save_view.h) on this screen's words
    void DrawRow(GameCore &game, const MenuView &v, int slot, float y, bool lit) const;
    void DrawAutoRow(GameCore &game, float y, bool lit) const;
    looks::Pic PageLook(GameCore &game, int slot, int j, looks::Pic verified, const char *page) const;  // (T66)
    void DrawMembers(GameCore &game, const MenuView &v) const;
    void Pictures(GameCore &game, int slot, bool one, bool load, bool own = false) const;
    void Show(int row);       // the list's view keeps this row (0..: the Autosave entry first when it is offered)
    bool AutoKeys(GameCore &game);  // T6's entry on the pad / touch; true: the tick is used up
    void DrawYesNo(GameCore &game, float bx, float by, float bw, int cursor) const;

    static constexpr int kVisible = 2, kRows = 15;  // (M155, TEXT ROOM: two files of four lines in view)
    bool active_ = false;
    Purpose purpose_ = Purpose::Save;
    saveflow::State flow_;
    int top_ = 0, age_ = 0;
    int members_top_ = 0;  // (T66 (b): the file page's first member row shown)
    int MembersCount(GameCore &game) const;
    static bool T78Canary();  // (FFD_T78_CANARY=scroll: T66 (b)'s LB / RB scroll and bar)
    int message_ = -1;          // the open dialog's system message
    bool yes_no_ = false;       // it asks (type 1)
    int dialog_cursor_ = 0;     // 0 Yes, 1 No
    bool load_ = false, saved_ = false;
    std::string story_;         // CreateStoryTitleAll: the cleared scenario's title
    std::string text_;          // the dialog's text
    mutable saveimg::State pictures_;                     // the rows' pictures
    mutable std::array<std::pair<int, int>, 120> look_{};  // ... their image and palette
    PortraitFn portrait_;
    WriteFn write_;
    // PARITY: ENHANCEMENT (Milestone 145, PHASE2.md T6) the "Autosave" entry first in the title's Load list: offered when the setting is
    // on and slot 15 holds a valid image (IsSusupendSaveEnable and LoadSuspendData's checks); picking it opens the original's Resume page
    // (StartSaveScene mode 3: LoadSuspendData + FieldMapContinue), whose No / Back returns to this list. The verified flow keeps its 15 files.
    bool auto_ok_ = false;    // offered
    bool auto_row_ = false;   // the hand is on it
    bool auto_back_ = false;  // this Resume page came from the entry
    // T111 (Milestone 190, ENHANCEMENT: the pad layer): on the file list Left / Right bring up a second hand on the buttons (-1 none,
    // 0 Delete, 1 Back); the first stays on its file. Confirm on Delete = the verified Delete (0x191) of that file; Back / B: the hand goes.
    int button_ = -1;
    int ButtonKeys(GameCore &game);  // 0: not the buttons' key, 1: used, 2: the verified Delete fed
    int Off() const { return auto_ok_ ? 1 : 0; }
    mutable saveimg::State auto_pictures_;
    mutable std::array<std::pair<int, int>, 120> auto_look_{};
};

}  // namespace ffd::game
