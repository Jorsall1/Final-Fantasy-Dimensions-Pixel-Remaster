// field_msg.h -- FieldClass's message window state machine (Milestone 68): the text window a MESSAGE
// opcode opens, its page / key / auto-close logic, and the YES_NO / DIVERGE choice list built on it.
//
// Verified 1:1 against libjniproxy.so under unicorn (tools/parity/emu_fieldmsg.py):
//   FieldClass::InitMessage()                       @ 0x3af710..0x3af71c
//   FieldClass::InitMessageInfo()                   @ 0x3af71c..0x3af760
//   FieldClass::ReleaseMessage()                    @ 0x3b0a5c..0x3b0af0
//   FieldClass::SetMessageFlags(int, bool)          @ 0x3bdd74..0x3bdd98
//   FieldClass::SetMessageNextMode(int)             @ 0x3bdd98..0x3bdda0
//   FieldClass::IsMessageFlags(int)                 @ 0x3bdda0..0x3bddb0
//   FieldClass::InitSelectInfo()                    @ 0x3c44f8..0x3c450c
//   FieldClass::SetDivergeInfo(int, int, int, int)  @ 0x3c450c..0x3c4520
//   FieldClass::SetDivergeParam(int, int, int)      @ 0x3c4520..0x3c4530
//   FieldClass::SetDivergeInfoItem(int, int)        @ 0x3c4530..0x3c453c
//   FieldClass::SetMessageDiverge(int)              @ 0x3c453c..0x3c4550
//   FieldClass::SetMessageYesNo(int, int, int)      @ 0x3c4550..0x3c45bc
//   FieldClass::SetMessage(int x7, bool, bool)      @ 0x3c45bc..0x3c490c
//   FieldClass::StartMessageSelect()                @ 0x3c490c..0x3c4c2c (the list's layout and rows; the
//                                                    MenuWidget / JobsMenuListControl objects are the host's)
//   FieldClass::IsMessageActive()                   @ 0x3c4c2c..0x3c4c3c
//   FieldClass::MoveMessage()                       @ 0x3c4c3c..0x3c5168
//   FieldClass::GetMessageWindowStartY()            @ 0x3c5168..0x3c5184
//   FieldClass::DrawMessage(MtxGraphics3D *)        @ 0x3c5184..0x3c52ac (which parts are drawn where; the
//                                                    parts themselves are the host's)
//   FieldClass::IsSelectReturnEnabled()             @ 0x3c5828..0x3c5834
//   FieldClass::MoveMessageSelect()                 @ 0x3c5834..0x3c58b0
//
// The window constants are field_constant.dat bytes read through GameClass+0x44c90 (1.2.0 data:
// +0x6b 8, +0x6c 2, +0x6d 12, +0x6e 0, +0x70 3).
//
// States (+0x340): 0 closed, 1 typing (a line at a time; only reached after a scroll: SetMessage always
// starts at 3 or 2), 2 scrolling to the next page (+0x6d ticks), 3 waiting for a key, 4 closed but still
// drawn (until WINDOW_CLOSE or the next message), 5 auto-close countdown (+0x364 ticks).
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "game/font_wrap.h"

namespace ffd::game::fieldmsg {

// field_constant.dat at [GameClass+0x44c90].
struct Const {
    uint8_t blink_mask = 8;     // +0x6b: the page arrow bobs while (timer & mask) == 0
    uint8_t key_delay = 2;      // +0x6c: ticks before a key turns the page
    uint8_t scroll_ticks = 12;  // +0x6d: state 2's length
    uint8_t instant = 0;        // +0x6e: the speed value meaning "whole page at once"
    uint8_t page_lines = 3;     // +0x70: lines per page
};

using Line = std::optional<std::string>;  // a char * slot of the lines array (nullopt: never written)

// FieldClass+0x340..0x3d8.
struct State {
    int32_t state = 0;       // +0x340
    int32_t next = 0;        // +0x344 SetMessageNextMode
    int32_t speed = 0;       // +0x348
    int32_t flags = 0;       // +0x34c: 1 auto-advance pages, 2 last page closes (0, not 4), 4 wait for a
                             //         key, 8 a choice list follows
    int32_t align = 0;       // +0x350: text alignment bits (DrawMessageText)
    int32_t page = 0;        // +0x354
    int32_t shown = 0;       // +0x358 lines of the page completed
    int32_t chars = 0;       // +0x35c bytes typed of the current line
    int32_t timer = 0;       // +0x360 ticks in this state
    int32_t auto_ticks = 0;  // +0x364
    int32_t pos = 0;         // +0x368 window position: 1 bottom (y 0x124), else top (y 0)
    int32_t count = 0;       // +0x36c lines
    bool array = false;      // +0x370 != NULL
    std::vector<Line> lines;    // +0x370
    std::optional<std::string> name;  // +0x378 (the speaker; a _FREEd copy)
    int32_t sel_type = 0;    // +0x390: 0 Yes / No (system messages 1, 2), else rows = messages
    int32_t sel_return = 0;  // +0x394: bit 0 = Cancel picks the cancel row
    int32_t sel_result = 0;  // +0x398
    int32_t sel_count = 0;   // +0x39c rows
    int32_t sel_item_a = 0, sel_item_b = 0;  // +0x3a0 / +0x3a4 SetDivergeInfoItem
    // +0x3a8 + 8 i (up to +0x5a8): {message id, script line} per row, then the cancel row. InitSelectInfo clears six of them.
    std::array<std::array<int32_t, 2>, 64> diverge{};  // (the largest shipped choice: 26 rows, scenario 11's jukebox)
};

// GetTouchInfo()'s bytes MoveMessage reads (+0x4, +0x10, +0x14) and clears (+0x14).
struct Touch {
    uint8_t down = 0;     // +0x4
    uint8_t press = 0;    // +0x10
    uint8_t release = 0;  // +0x14
};

// The StartMessageSelect list (JobsMenuListControl fields set after Create).
struct SelectList {
    int32_t mode = 2;          // +0x18
    float x = 0, y = 0, w = 0, h = 0;  // +0x28..+0x34
    int32_t enabled = 1;       // +0x8
    int32_t rows = 0;          // +0xa4
    int32_t columns = 1;       // +0xa8
    uint8_t b1 = 1, f5 = 0;    // +0xb1 / +0xf5
    float list_w = 0;          // +0xd0
    float cell_a = 48.f, cell_b = 32.f, cell_h = 24.f;  // +0xd4 / +0xd8 / +0xdc
    int32_t font = 0x11;       // +0xe0
    int32_t f8 = 0;            // +0xf8
    std::vector<Line> labels;  // JobsMenuListItem::SetMessage per row (each row's +0 byte set to 1)
};

class Host {
public:
    virtual ~Host() = default;
    // FieldClass::GetMessageData(src, id) / GetMessageNameData(src, id) (text_parse; src != 0: system).
    virtual std::string MessageData(int32_t src, int32_t id) = 0;
    virtual std::string MessageNameData(int32_t src, int32_t id) = 0;
    virtual std::string MessageData(int32_t id) = 0;      // FieldClass::GetMessageData(int)
    virtual std::string SystemMessage(int32_t id) = 0;    // GameClass::GetSystemMessage
    virtual font::Font &Font() = 0;                       // [App+8]
    virtual void SetFontSize(int32_t size) = 0;           // MtxFont::SetSize(size, false) on [App+8]
    virtual int32_t Language() = 0;                       // GameClass+0xc
    virtual bool KeyTrigger(int32_t mask) = 0;            // GameClass::KeyTrigger
    virtual Touch &TouchInfo() = 0;                       // GetTouchInfo()
    virtual void OrAppFlags(uint32_t bits) = 0;           // App+0x30 |= bits
    virtual void AddTrigger(int32_t kind, int32_t value) = 0;  // FieldClass::AddTrigger
    virtual int32_t StringWidth(const Line &s) = 0;       // GameClass::GetStringWidth
    // StartMessageSelect's widget calls, in order.
    virtual void SelectRelease() {}                       // JobsMenuListControl::Release (a list existed)
    virtual bool SelectExists() { return false; }         // [FieldClass+0xfc08] != NULL
    virtual void ResetSystemMenuButtonState(int32_t, bool) {}
    virtual void SelectClear() {}                         // MenuWidget::Clear + Initialize
    virtual void SelectBuild(const SelectList &) {}       // new JobsMenuListControl ... MenuWidget::AddItem
    // MoveMessageSelect: MenuWidget::Update, then its +0x40 / +0x44 / +0x48.
    struct Update {
        int32_t r40 = 0, r44 = 0, r48 = 0;
    };
    virtual Update SelectUpdate() { return {}; }
    virtual void SetTriggerSelectEnd(int32_t) {}
    virtual void ResetSystemMenuState() {}
    // DrawMessage's parts.
    virtual void DrawMessageName(int32_t, int32_t) {}
    virtual void DrawMessageText(int32_t, int32_t) {}
    virtual void GetIconSize(int32_t) {}
    virtual void DrawIcon(int32_t, float, float, int32_t, int32_t, int32_t, int32_t) {}
};

void InitMessage(State &s);
void InitMessageInfo(State &s);
void ReleaseMessage(State &s);
void SetMessageFlags(State &s, int32_t f, bool on);
void SetMessageNextMode(State &s, int32_t mode);
bool IsMessageFlags(const State &s, int32_t f);
void InitSelectInfo(State &s);
void SetDivergeInfo(State &s, int32_t type, int32_t result, int32_t count, int32_t ret);
void SetDivergeParam(State &s, int32_t i, int32_t message, int32_t line);
void SetDivergeInfoItem(State &s, int32_t a, int32_t b);
void SetMessageDiverge(State &s, int32_t pos);
void SetMessage(Host &h, const Const &k, State &s, int32_t src, int32_t id, int32_t pos, int32_t auto_ticks,
                int32_t speed, int32_t align, int32_t flags, bool speed_const, bool keep);
void SetMessageYesNo(Host &h, const Const &k, State &s, int32_t src, int32_t id, int32_t pos);
// Returns false where the original returns at once (flag 8 clear).
bool StartMessageSelect(Host &h, State &s, SelectList *out);
bool IsMessageActive(const State &s);
void MoveMessage(Host &h, const Const &k, State &s);
int32_t GetMessageWindowStartY(const State &s);
// hide_name: the FieldClass+0x5b0 byte.
void DrawMessage(Host &h, const Const &k, const State &s, bool hide_name);
bool IsSelectReturnEnabled(const State &s);
// Returns true while the list is still open.
bool MoveMessageSelect(Host &h, State &s);

}  // namespace ffd::game::fieldmsg
