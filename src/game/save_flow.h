// save_flow.h -- the save / load scene's logic: GameClass's save scene states, its dialogs and its exit (Milestone 108).
//
//   GameClass::SaveSceneExec()                 @ 0x3d9d1c..0x3da824
//   GameClass::EndSaveScene()                  @ 0x3dc9dc..0x3dcad4
//   GameClass::StartSaveScene(int) / (int, int) @ 0x3e1680..0x3e16ec / 0x3ec8c8..0x3ec934
//   GameClass::InitSaveScene()                 @ 0x3ec934..0x3ecc00
//   GameClass::UpdateSaveSceneMode()           @ 0x3ecc00..0x3ecfb8
//   GameClass::SetSaveSceneStartClearSave()    @ 0x3ed7e4..0x3ed854
//   GameClass::StartEndSaveScene()             @ 0x3ed854..0x3ed8c0
//   GameClass::ReleaseSaveSceneImage()         @ 0x3ed8c0..0x3ed944
//   GameClass::IsSaveSceneExec / GetSaveSceneSelectSlot @ 0x3d9d0c..0x3d9d1c / 0x3ed954..0x3ed964
//   GameClass::StartDialog(int, char const*, char const*, int, int, bool) @ 0x3edbd0..0x3eddd4
//   GameClass::DialogExec()                    @ 0x3d9ba8..0x3d9d0c
//   GameClass::EndDialog()                     @ 0x3f2ad8..0x3f2b24
//
// Modes: 0 save, 1 load, 3 the suspend image (the title's Resume), 5 save after a story (the clear save). States: 0 start,
// 1 the list, 2 / 3 / 4 delete (the file, the question, done), 5 a slot is dragged, 0xa the chosen file with Yes / No,
// 0x14 / 0x15 saved or failed, 0x1e loaded (the field's map change), 0x32 the story title's question, 0x34 the "leave
// without saving" question.
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <array>
#include <cstdint>
#include <initializer_list>

namespace ffd::game::saveflow {

struct State {
    // GameClass+0x4e0c8 ..
    uint8_t exec = 0;         // +0x4e0c8 IsSaveSceneExec
    int32_t menu_mode = 0;    // +0x4e0cc (GameClass+0x175f8 when it opened)
    int32_t mode = 0;         // +0x4e0d0
    int32_t arg = 0;          // +0x4e0d4
    int32_t w0dc = 0;         // +0x4e0dc
    int32_t fade = 0;         // +0x4e0e0: 0 opening, 1 open, 2 closing
    int32_t fade_tick = 0;    // +0x4e0e4
    int32_t next = 0;         // +0x4e0e8
    int32_t state = 0;        // +0x4e0ec
    int32_t slot = 0;         // +0x4e0f0
    int32_t drag = 0;         // +0x4e0f4
    int32_t no = 0;           // +0x4e0f8: the Yes (0) / No (1) cursor
    uint8_t ok = 0;           // +0x4e0fc
    int32_t result = 0;       // +0x4e100 GetSaveSceneResultCode (1 left without saving)
    // The dialog: GameClass+0x4def0 ..
    uint8_t dlg = 0, dlg_remain = 0;  // +0x4def0 IsDialogExec, +0x4def1
    int32_t dlg_type = 0;     // +0x4def4: 0 a notice, 1 Yes / No
    int32_t dlg_tick = 0;     // +0x4def8
    int32_t dlg_result = 0;   // +0x4df10: 0x64 / 0x65
    uint8_t dlg_b = 0;        // +0x4df14
    // Soft keys, GameClass+0xa4 / +0xa8
    int32_t soft0 = 0, soft1 = 0;
    // The wipe, GameClass+0x17604, +0x17618 .. +0x17630
    uint8_t w17604 = 0, wipe = 0;
    std::array<int32_t, 4> wipe_w{};  // +0x1761c
    std::array<int32_t, 2> wipe_f{};  // +0x1762c
    // Keys, GameClass+0x17544: {held, trigger, repeat, +0x17550}
    std::array<int32_t, 4> key{};
    int32_t menu_mode_now = 0;  // +0x175f8
    int32_t scenario = 0;       // +0x19fe0
    // MenuClass (GameClass+0x34460): its first byte (the menu runs) and the touched widget's words
    uint8_t menu_on = 0;
    int32_t w_down = 0;       // +0x35004
    int32_t w_hit = 0;        // +0x35008 the widget chosen this tick
    int32_t w_long = 0;       // +0x35014 ticks held
    int32_t w_over = 0;       // +0x35018
    uint8_t w_touch = 0;      // +0x3502c
    int32_t scroll = 0, rows = 0, scroll_keep = 0;  // +0x35044, +0x35048, +0x35064
};

enum Fn : int32_t {
    kReserveSE = 1,        // (n)
    kSoundStop,            // (a, b) SoundCtrlClass::Stop
    kInitWidget,           // (1) MenuClass::InitWidget
    kMoveWidget,           // MenuClass::MoveWidget
    kAddWidget,            // (id, flags)
    kAddWidgetRect,        // (id, x, y, w, h, flags)
    kSetScroll,            // (a, b, c, d)
    kScrollTo,             // (row)
    kInfoWidgetUpdate,     // MenuWidget::Update of the file's panel -> its +0x18 byte (0 without one)
    kUpdateInfoWidget,     // (slot) UpdateSaveInfoWidget: the file's panel
    kReadSlotImage,        // (slot, a, b, c) ReadSaveSceneSlotImage: the members' pictures
    kReleaseImage,         // (i) one of the 120 pictures: DisposeImage, MtxAnmCtrl::Release
    kNewWidgets,           // InitSaveScene's two MenuWidgets
    kFreeWidgets,          // EndSaveScene's
    kClearImageSlots,      // InitSaveScene's picture table
    kDialogText,           // (which 0 title / 1 text, system message, 1 = parsed on one line) the dialog's strings
    kDialogButtons,        // StartDialog type 1: the Yes / No widget
    kStoryTitle,           // (scenario) CreateStoryTitleAll -> GameClass+0x4dfc0, the name message 419 shows
    kSaveGameData,         // (slot)
    kLoadGameData,         // (slot)
    kLoadSuspendData,
    kDeleteSaveData,       // (slot)
    kSwapSaveData,         // (a, b)
    kSlotUsed,             // (slot) GameClass+0x4e104 + slot * 0x28
    kInitSystemSave,       // InitSystemSaveBuffer -> the last slot (system byte 0xd)
    kFieldMapLoad,
    kFieldMapContinue,
    kDialogWidget,         // the Yes / No widget's MenuWidget::Update: -1 no widget, 0 nothing chosen, else its item
    kDialogWidgetReset,    // MenuWidget::ResetSelectState
    kDialogWidgetFree,     // (with one) Finalize and delete
    kTouched,              // GetTouchInfo() +0x10: the screen was tapped
};

class Host {
public:
    virtual ~Host() = default;
    virtual int32_t Call(Fn fn, std::initializer_list<int32_t> args) = 0;
};

// System messages (GameClass+0x4de00): the dialogs' texts.
enum Msg : int32_t {
    kMsgSaved = 0x36,
    kMsgSaveFailed = 0x37,
    kMsgLoaded = 0x39,
    kMsgStoryTitle = 0x1a3,
    kMsgLeave = 0x1a4,
    kMsgLoadFailed = 0x1a5,
    kMsgDeleteAsk = 0x1db,
    kMsgDeleted = 0x1dc,
};

void SaveSceneExec(Host &h, State &s);
void EndSaveScene(Host &h, State &s);
bool StartSaveScene(Host &h, State &s, int32_t mode, int32_t arg = 0);
void InitSaveScene(Host &h, State &s);
// `rect` = [GameClass+0x4de60], the window table the list's rows sit in (nullptr: a short one).
void UpdateSaveSceneMode(Host &h, State &s, const uint8_t *rect);
void SetSaveSceneStartClearSave(Host &h, State &s);
void StartEndSaveScene(Host &h, State &s);
void ReleaseSaveSceneImage(Host &h);
// `title` / `text`: system messages (-1: NULL); `one_line`: StrParseMessageOneLine's result of the text.
void StartDialog(Host &h, State &s, int32_t type, int32_t title, int32_t text, bool one_line, bool b);
// One tick of an open dialog (GameClass::MainFunc runs it instead of the save scene while +0x4def0 is set).
void DialogExec(Host &h, State &s);
void EndDialog(Host &h, State &s);
inline bool IsSaveSceneExec(const State &s) { return s.exec != 0; }
inline int32_t GetSaveSceneSelectSlot(const State &s) { return s.slot; }

extern const uint8_t *g_rect;  // [GameClass+0x4de60] for SaveSceneExec / StartSaveScene
extern bool g_canary;          // tools/parity: the list wraps one row early

}  // namespace ffd::game::saveflow
