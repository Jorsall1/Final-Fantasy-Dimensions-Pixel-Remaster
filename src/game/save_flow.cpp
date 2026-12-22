// save_flow.cpp -- see save_flow.h.
//
// This software may be modified and distributed under the terms of the MIT license.

#include "game/save_flow.h"

namespace ffd::game::saveflow {

bool g_canary = false;
const uint8_t *g_rect = nullptr;

namespace {

// Key bits (GameClass+0x17548 / +0x1754c) and widget ids.
constexpr int32_t kConfirm = 0x100020, kCancel = 0x400000, kUp = 0x20004, kUpDown = 0xa0104;
constexpr int32_t kYes = 0x142, kNo = 0x143, kBack = 0x186, kDelete = 0x191, kRow = 0x4e20;

// PARITY: GLUE-ADAPTER byte / word accessor
int32_t S16(const uint8_t *p) { return static_cast<int16_t>(p[0] << 8 | p[1]); }

// PARITY: GLUE-ADAPTER a host call
void Se(Host &h, int32_t n) { h.Call(kReserveSE, {n}); }

// SaveGameData's outcome: the sound, the file's picture / panel and the notice.
// PARITY: VERIFIED GameClass::SaveSceneExec @ 0x3d9d1c: part of its body (emu_save)
void Store(Host &h, State &s, bool panel, int32_t next) {
    s.ok = h.Call(kSaveGameData, {s.slot}) & 1;
    if (s.ok) {
        Se(h, 2);
        h.Call(kReadSlotImage, {s.slot, 0, 0, 1});
        if (panel) h.Call(kUpdateInfoWidget, {s.slot});
    } else {
        Se(h, 3);
    }
    StartDialog(h, s, 0, -1, s.ok ? kMsgSaved : kMsgSaveFailed, false, true);
    s.dlg_remain = 1;
    s.next = next;
}

// The story title's question of a clear save (mode 5).
// PARITY: VERIFIED GameClass::SaveSceneExec @ 0x3d9d1c: part of its body (emu_save)
void AskStory(Host &h, State &s) {
    h.Call(kStoryTitle, {s.scenario});
    StartDialog(h, s, 1, -1, kMsgStoryTitle, true, true);
    s.dlg_remain = 1;
    s.next = 0x32;
}

// "Leave without saving?"
// PARITY: VERIFIED GameClass::SaveSceneExec @ 0x3d9d1c: part of its body (emu_save)
void AskLeave(Host &h, State &s) {
    StartDialog(h, s, 1, -1, kMsgLeave, false, true);
    s.dlg_remain = 1;
    s.next = 0x34;
}

// State 1: the file list.
// PARITY: VERIFIED GameClass::SaveSceneExec @ 0x3d9d1c: part of its body (emu_save)
void List(Host &h, State &s) {
    s.soft0 = 0, s.soft1 = 1;
    if ((s.key[1] & kConfirm) || s.w_hit == s.slot + kRow) {  // the cursor's file
        s.scroll_keep = s.scroll;
        if (s.mode == 0 || s.mode == 5) {
            if (h.Call(kSlotUsed, {s.slot}) == 0) return Store(h, s, false, 0x15);
            Se(h, 1);
            s.no = 1;  // overwrite: No is preselected
            s.next = 0xa;
        } else if (s.mode == 1) {
            if (h.Call(kSlotUsed, {s.slot}) == 0) return Se(h, 3);
            Se(h, 1);
            s.no = 0;
            s.next = 0xa;
        }
        return;
    }
    if (s.w_hit == kDelete) {
        if (h.Call(kSlotUsed, {s.slot}) == 0) return Se(h, 3);
        Se(h, 1);
        s.next = 2;
        return;
    }
    if ((s.key[1] & kCancel) || s.w_hit == kBack) {
        Se(h, 1);
        s.result = 1;
        if (s.mode != 5) return StartEndSaveScene(h, s);
        return AskLeave(h, s);
    }
    if (s.key[2] & kUpDown) {
        Se(h, 1);
        const int32_t rows = g_canary ? 14 : 15;
        s.slot = (s.slot + ((s.key[2] & kUp) ? -1 : 1) + 15) % rows;
        h.Call(kScrollTo, {s.slot});
        return;
    }
    if (static_cast<uint32_t>(s.w_hit - kRow) <= 14) {  // another file is touched
        Se(h, 1);
        s.slot = s.w_hit - kRow;
        h.Call(kScrollTo, {s.slot});
        return;
    }
    if (s.w_long >= 30 && s.w_down >= kRow && h.Call(kSlotUsed, {s.w_down - kRow}) != 0) {  // held: drag it
        Se(h, 1);
        s.next = 5;
        s.scroll_keep = s.scroll;
        s.slot = s.drag = s.w_down - kRow;
    }
}

// State 0xa: the chosen file with Yes / No.
// PARITY: VERIFIED GameClass::SaveSceneExec @ 0x3d9d1c: part of its body (emu_save)
void Choose(Host &h, State &s) {
    const bool confirm = (s.key[1] & kConfirm) != 0;
    s.soft0 = 0, s.soft1 = 1;
    if ((confirm && s.no == 0) || s.w_hit == kYes) {
        switch (s.mode) {
            case 0:
            case 5: return Store(h, s, true, 0x14);
            case 1:
                Se(h, 1);
                s.ok = h.Call(kLoadGameData, {s.slot}) & 1;
                if (!s.ok) {
                    Se(h, 3);
                    return StartDialog(h, s, 0, -1, kMsgLoadFailed, false, true);
                }
                break;
            case 3:
                s.ok = h.Call(kLoadSuspendData, {}) & 1;
                if (!s.ok) return Se(h, 3);
                break;
            default: return;
        }
        Se(h, 2);
        s.next = 0x1e;
        StartDialog(h, s, 0, -1, kMsgLoaded, false, true);
        s.dlg_remain = 1;
        return;
    }
    if ((s.key[1] & kCancel) || (confirm && s.no == 1) || s.w_hit == kBack || s.w_hit == kNo) {
        Se(h, 1);
        if (s.mode == 3) return StartEndSaveScene(h, s);
        s.next = 1;
        return;
    }
    if (!(s.key[2] & kUpDown)) return;
    Se(h, 1);
    s.no = (s.no + 1) % 2;
}

}  // namespace

// PARITY: VERIFIED GameClass::StartDialog(int, char const *, char const *, int, int, bool) @ 0x3edbd0..0x3eddd4
// (emu_save)
void StartDialog(Host &h, State &s, int32_t type, int32_t title, int32_t text, bool one_line, bool b) {
    s.dlg = 1, s.dlg_remain = 0;
    s.dlg_type = type;
    s.dlg_tick = 0;
    if (title >= 0) h.Call(kDialogText, {0, title, 0});
    if (text >= 0) h.Call(kDialogText, {1, text, one_line ? 1 : 0});
    s.dlg_b = b ? 1 : 0;
    s.dlg_result = 0x64;
    if (type == 1) h.Call(kDialogButtons, {});
}

// PARITY: VERIFIED GameClass::EndDialog @ 0x3f2ad8..0x3f2b24 (emu_save)
void EndDialog(Host &h, State &s) {
    s.dlg = 0;
    h.Call(kDialogWidgetFree, {});
}

// PARITY: VERIFIED GameClass::DialogExec @ 0x3d9ba8..0x3d9d0c (emu_save): +0x4def8 0 just opened, 1 waits, 2 closes
void DialogExec(Host &h, State &s) {
    if (s.dlg_tick == 0) {
        s.dlg_tick = 1;
        return;
    }
    if (s.dlg_tick == 2) return EndDialog(h, s);  // (inlined)
    if (s.dlg_tick != 1) return;
    const int32_t item = h.Call(kDialogWidget, {});
    if (item > 0) {
        if (item == 1 || item == 2) s.dlg_result = item == 1 ? 0x64 : 0x65, s.dlg_tick = 2;
        h.Call(kDialogWidgetReset, {});
    } else if (item == 0 && (s.key[1] & kCancel)) {
        s.dlg_result = 0x65, s.dlg_tick = 2;
        return;
    }
    if (s.dlg_type != 0) return;
    if (!(s.key[1] & kConfirm) && h.Call(kTouched, {}) == 0) return;
    s.dlg_result = 0x64;
    Se(h, 1);
    s.dlg_tick = 2;
}

// PARITY: VERIFIED GameClass::ReleaseSaveSceneImage @ 0x3ed8c0..0x3ed944 (emu_save)
void ReleaseSaveSceneImage(Host &h) {
    for (int32_t i = 0; i < 120; ++i) h.Call(kReleaseImage, {i});
}

// PARITY: VERIFIED GameClass::EndSaveScene @ 0x3dc9dc..0x3dcad4 (emu_save)
void EndSaveScene(Host &h, State &s) {
    ReleaseSaveSceneImage(h);
    h.Call(kFreeWidgets, {});
    h.Call(kInitWidget, {1});
    s.exec = 0;
}

// PARITY: VERIFIED GameClass::StartEndSaveScene @ 0x3ed854..0x3ed8c0 (emu_save): at once from the menu, else after the fade
void StartEndSaveScene(Host &h, State &s) {
    if (s.menu_on) EndSaveScene(h, s);
    else s.fade = 2, s.fade_tick = 0;
    s.key.fill(0);
}

// PARITY: VERIFIED GameClass::SetSaveSceneStartClearSave @ 0x3ed7e4..0x3ed854 (emu_save)
void SetSaveSceneStartClearSave(Host &h, State &s) { AskStory(h, s); }

// PARITY: VERIFIED GameClass::InitSaveScene @ 0x3ec934..0x3ecc00 (emu_save)
void InitSaveScene(Host &h, State &s) {
    s.slot = 0, s.no = 0, s.ok = 0, s.result = 0;
    s.exec = 1;
    h.Call(kNewWidgets, {});
    h.Call(kInitWidget, {1});
    s.scroll_keep = 0;
    h.Call(kClearImageSlots, {});
    s.next = s.state = 0;
    if (s.mode == 0 || s.mode == 1 || s.mode == 5) {
        s.slot = h.Call(kInitSystemSave, {});
    } else if (s.mode == 3) {
        s.no = 1;
        s.next = 0xa, s.state = 0;
        s.slot = 0xf;
        h.Call(kReadSlotImage, {0xf, 1, 0, 1});
        h.Call(kUpdateInfoWidget, {0xf});
        for (const int32_t id : {kBack, kYes, kNo}) h.Call(kAddWidget, {id, 3});
    }
    if (s.mode == 5) AskStory(h, s);
}

// PARITY: VERIFIED GameClass::StartSaveScene(int) @ 0x3e1680..0x3e16ec / (int, int) @ 0x3ec8c8..0x3ec934 (emu_save)
bool StartSaveScene(Host &h, State &s, int32_t mode, int32_t arg) {
    s.mode = mode, s.arg = arg;
    s.w0dc = 0;
    s.fade = s.menu_on, s.fade_tick = 0;  // (from the menu: already open)
    s.menu_mode = s.menu_mode_now;
    InitSaveScene(h, s);
    UpdateSaveSceneMode(h, s, g_rect);
    return true;
}

// PARITY: VERIFIED GameClass::UpdateSaveSceneMode @ 0x3ecc00..0x3ecfb8 (emu_save): a new state's widgets
void UpdateSaveSceneMode(Host &h, State &s, const uint8_t *rect) {
    s.state = s.next;
    h.Call(kInitWidget, {1});
    const auto buttons = [&](int32_t flags) {
        for (const int32_t id : {kBack, kYes, kNo}) h.Call(kAddWidget, {id, flags});
    };
    switch (s.state) {
        case 0:
        case 1:
        case 4:
        case 5: {
            const bool table = rect && S16(rect) >= 0x11d;
            for (int32_t i = 0; i < 4; ++i)
                h.Call(kAddWidgetRect, {kRow + i, table ? S16(rect + 0xf8d) + 2 : 1,
                                        table ? S16(rect + 0xf8f) + 2 + 0x58 * i : 1 + 0x58 * i, 0x250, 0x58, 8});
            h.Call(kSetScroll, {0x11c, 0x58, 1, s.state == 5 ? 0x30000 : 0x10000});
            s.scroll = s.scroll_keep;
            s.rows = 15;
            h.Call(kScrollTo, {s.slot});
            h.Call(kAddWidget, {kDelete, 3});
            h.Call(kAddWidget, {kBack, 3});
            return;
        }
        case 2:
        case 0xa:
        case 0x14:
        case 0x1e:
            h.Call(kReadSlotImage, {s.slot, 0, 0, 1});
            if (s.state != 0x1e) h.Call(kUpdateInfoWidget, {s.slot});
            return buttons(3);
        case 3: return buttons(7);
        case 0x15:
            h.Call(kReadSlotImage, {s.slot, 0, 0, 1});
            h.Call(kUpdateInfoWidget, {s.slot});
            return;
        default: return;
    }
}

// PARITY: VERIFIED GameClass::SaveSceneExec @ 0x3d9d1c..0x3da824 (emu_save): one tick of the scene
void SaveSceneExec(Host &h, State &s) {
    if (s.state != s.next) UpdateSaveSceneMode(h, s, g_rect);
    const int32_t tick = s.fade_tick++;
    if (s.fade == 2) {
        if (tick >= 7) EndSaveScene(h, s);
        return;
    }
    if (s.fade == 0 && tick >= 6) s.fade = 1, s.fade_tick = 0;
    const bool panel = s.state == 2 || s.state == 3 || s.state == 0xa || s.state == 0x14 || s.state == 0x1e || s.state == 0x64;
    if (!panel || h.Call(kInfoWidgetUpdate, {}) == 0) h.Call(kMoveWidget, {});
    switch (s.state) {
        case 0:
            s.soft0 = 0;
            if (s.mode == 5) {
                s.soft1 = 0;
                return AskStory(h, s);
            }
            s.soft1 = 1;
            s.next = 1;
            return;
        case 1: return List(h, s);
        case 2:  // the file to delete
            if ((s.key[1] & kConfirm) || s.w_hit == kYes) {
                Se(h, 1);
                StartDialog(h, s, 1, -1, kMsgDeleteAsk, false, true);
                s.next = 3;
            } else if ((s.key[1] & kCancel) || s.w_hit == kBack || s.w_hit == kNo) {
                Se(h, 1);
                s.next = 1;
            }
            return;
        case 3:  // "Delete this data?"
            if (s.dlg_result == 0x67 || s.dlg_result == 0x65) {
                s.next = 1;
            } else if (s.dlg_result == 0x64) {
                h.Call(kDeleteSaveData, {s.slot});
                h.Call(kReadSlotImage, {s.slot, 0, 0, 1});
                s.next = 4;
            }
            return;
        case 4:
            StartDialog(h, s, 0, -1, kMsgDeleted, false, true);  // (inlined)
            s.next = 1;
            return;
        case 5:  // the dragged file is dropped
            s.slot = s.w_over >= kRow ? s.w_over - kRow : s.drag;
            if (s.w_touch) return;
            Se(h, 1);
            if (s.slot != s.drag) {
                h.Call(kSwapSaveData, {s.slot, s.drag});
                h.Call(kReadSlotImage, {s.slot, 0, 0, 1});
                h.Call(kReadSlotImage, {s.drag, 0, 0, 1});
            }
            s.next = 1;
            return;
        case 0xa: return Choose(h, s);
        case 0x14:
        case 0x15:
            s.dlg_remain = 0;
            return StartEndSaveScene(h, s);  // (inlined)
        case 0x1e:
            s.soft0 = s.soft1 = 0;
            h.Call(kSoundStop, {0, 0});
            h.Call(kSoundStop, {0, 0});
            h.Call(s.mode == 3 ? kFieldMapContinue : kFieldMapLoad, {});
            s.wipe = 1;
            s.wipe_w = {0, 0, 0, 3};
            s.wipe_f = {0, 3};
            return;
        case 0x32:  // "Save the cleared story?"
            if (s.dlg_result != 0x64) return AskLeave(h, s);
            s.dlg_remain = 0;
            s.next = 1;
            return;
        case 0x34:  // "Leave without saving?"
            s.soft0 = s.soft1 = 0;
            if (s.dlg_result != 0x64) {
                s.next = 0;
                return;
            }
            if (s.arg == 1 || s.mode == 5) {
                s.wipe = 1;
                s.wipe_w.fill(0);
                s.wipe_f = {0, 1};
                s.w17604 = 1;
                return;
            }
            s.dlg_remain = 0;
            return StartEndSaveScene(h, s);
        default: return;
    }
}

}  // namespace ffd::game::saveflow
