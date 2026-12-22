// game_main.cpp -- see game_main.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: VERIFIED emu_title (tools/parity/emu_title.py: unicorn, every call in order and the words)

#include "game/game_main.h"

#include <algorithm>
#include <cstring>

namespace ffd::game::gmain {

bool g_canary = false;

namespace {

constexpr int32_t kConfirm = 0x100020;
constexpr int32_t kClearWhite = -0x100;  // white, alpha 0

int32_t Bits(float f) {
    int32_t v;
    std::memcpy(&v, &f, 4);
    return v;
}
float Float(int32_t v) {
    float f;
    std::memcpy(&f, &v, 4);
    return f;
}
int32_t Half(int32_t v) { return (v < 0 ? v + 1 : v) >> 1; }
int32_t Rgba(uint32_t v) { return static_cast<int32_t>(v); }
int32_t Grey(int32_t v) {
    const uint32_t c = static_cast<uint32_t>(v);
    return Rgba(c << 24 | c << 16 | c << 8 | 0xffu);
}

// FlushSystemSave, inlined by its callers here.
void FlushSystem(Host &h, State &s) {
    if (s.sys_dirty && s.has_sys && (h.Call(kSaveSystem, {s.sys_size}) & 1)) s.sys_dirty = 0;
}

// The next scene through the wipe: closes over 12 steps, opens over 12.
void WipeTo(State &s, int32_t next) {
    s.wipe = 1;
    s.wipe_half = s.wipe_done = 0;
    s.wipe_kind = {1, 1};
    s.wipe_tick = 0;
    s.wipe_next = next;
}

void SetState(State &s, int32_t state, int32_t timer) { s.state = state, s.timer = timer; }

}  // namespace

void SetWipe(State &s, int32_t next, int32_t close, int32_t open) {
    if (close == 3 && open == 3) return ModeChange(s, next, true);
    s.wipe = 1;
    s.wipe_half = s.wipe_done = 0;
    s.wipe_kind = {close, open};
    s.wipe_tick = 0;
    s.wipe_next = next;
}

void ModeChange(State &s, int32_t next, bool force) {
    s.next_mode = next;
    s.force = force ? 1 : 0;
}

bool StepWipe(State &s) {
    if (!s.wipe) return false;
    if (s.wipe_done == 1) {
        if (s.wipe_half > 0 || s.wipe_kind[static_cast<size_t>(s.wipe_half + 1)] == 3) {
            s.wipe = 0;
            return false;
        }
        ++s.wipe_half;
        s.wipe_tick = s.wipe_done = 0;
        return true;
    }
    if (s.wipe_done != 0) return true;
    ++s.wipe_tick;
    if (s.wipe_tick >= kWipe[static_cast<size_t>(s.wipe_kind[static_cast<size_t>(s.wipe_half)])]) {
        s.wipe_done = 1;
        s.next_mode = s.wipe_next;
    }
    return true;
}

void MainFunc(Host &h, State &s) {
    if (StepWipe(s)) return;
    ++s.steps;
    if (s.dlg) {
        h.Call(kDialogExec, {});
        return;
    }
    if (s.purchase) {
        if (!(h.Call(kPurchaseExec, {}) & 1)) h.Call(kPurchaseEnd, {});
        return;
    }
    if (s.save_exec) {
        h.Call(kSaveSceneExec, {});
        if (!s.save_exec && s.menu_on && !s.menu_done) h.Call(kMenuFunc, {});
        return;
    }
    if (s.menu_on) {
        if (!s.menu_done) {
            h.Call(kMenuFunc, {});
            return;
        }
        h.Call(kMenuEnd, {});
    }
    switch (s.mode) {
        case kBoot:
            BootScene(h, s);
            s.redraw = 1;
            break;
        case kTitle:
            TitleScene(h, s);
            s.redraw = 1;
            break;
        case kField: h.Call(kFieldScene, {}); break;
        case kBattle: h.Call(kBattleScene, {}); break;
        case kError: ErrorScene(h, s); break;
        default: break;  // (2, 5: the original has no scene there)
    }
}

void ChangeMainFunc(Host &h, State &s) {
    if (s.mode == s.next_mode && !s.force) return;
    const bool leave_error = s.next_mode != kTitle && s.mode > 5;  // (the error screen only leads to the title)
    if (s.next_mode < 6 || s.force) {
        h.Call(kSE, {0});
        h.Call(kSE2, {0});
        EndScene(h, s, s.mode);
    }
    if (!leave_error || s.force) {
        switch (s.next_mode) {
            case kBoot: BootSceneInit(h, s); break;
            case kTitle: TitleSceneInit(h, s); break;
            case kField: h.Call(kFieldSceneInit, {}); break;
            case kBattle: h.Call(kBattleSceneInit, {}); break;
            default: break;  // (2 and from 5 on: nothing to set up)
        }
    }
    s.prev_mode = s.mode;
    s.mode = s.next_mode;
    s.force = 0;
}

void EndScene(Host &h, State &s, int32_t mode) {
    s.dlg_remain = 0;
    h.Call(kBGMFadeInit, {});
    if (s.menu_on) h.Call(kMenuEnd, {});
    if (s.save_exec) h.Call(kEndSaveScene, {});
    switch (mode) {
        case kBoot:
            h.Call(kDisposeImage, {11});
            h.Call(kDisposeImage, {13});
            break;
        case kTitle: TitleSceneEnd(h, s); break;
        case kField: h.Call(kFieldSceneEnd, {}); break;
        case kBattle: h.Call(kBattleSceneEnd, {}); break;
        default: break;  // (2, 5, 6: nothing to release)
    }
}

void MainDraw(Host &h, const State &s) {
    if (s.purchase) {
        h.Call(kPurchaseDraw, {});
    } else if (s.save_exec) {
        h.Call(kSaveSceneDraw, {});
    } else if (s.menu_on) {
        h.Call(kDrawMenu, {});
    } else {
        switch (s.mode) {
            case kBoot: BootSceneDraw(h, s); break;
            case kTitle: TitleSceneDraw(h, const_cast<State &>(s)); break;  // (writes nothing of it)
            case kField: h.Call(kFieldDraw, {}); break;
            case kBattle: h.Call(kBattleDraw, {}); break;
            default: break;  // (the error screen's text is in the sprite list)
        }
    }
    if (h.Call(kSprites, {}) != -1) h.Call(kSpritesDraw, {});
    h.Call(kSpritesReset, {});
    if (s.dlg || s.dlg_remain) h.Call(kDialogDraw, {});
    if (s.wipe) {
        const int32_t kind = s.wipe_kind[static_cast<size_t>(s.wipe_half)];
        h.Call(kDrawWipe, {kind, s.wipe_tick, kWipe[static_cast<size_t>(kind)], s.wipe_half == 0});
    }
}

bool Draw(Host &h, const State &s, bool force) {
    if (s.blank) {
        h.Call(kClear, {0xff});
        h.Call(kFill, {0xff, 0, 0, 640, 384});
        return true;
    }
    if (s.ready) {
        if (!force && !s.redraw) return false;
        h.Call(kClear, {0xff});
        MainDraw(h, s);
        return true;
    }
    h.Call(kClear, {0xff});
    h.Call(kFill, {-1, 0, 0, 640, 384});
    if (s.step != 6) return false;
    h.Call(kDownloadDraw, {});
    return true;
}

void ErrorScene(Host &h, State &s) {
    s.soft0 = 0, s.soft1 = 3;
    if (s.trig & 0x400000) {
        FlushSystem(h, s);
        h.Call(kTerminate, {});
    }
    h.Call(kErrorFill, {0, 0, 640, 384, 0, 0xff});
    h.Call(kErrorText, {s.error_text, 0xe4, 0x120, 1, -1});
}

// ---- The boot logos -------------------------------------------------------------------------------------------------------

void BootSceneInit(Host &h, State &s) {
    s.soft0 = s.soft1 = 0;
    h.Call(kMemoryList, {1});
    s.half_rate = 0;
    if (h.Call(kVersion, {}) == 2) {
        s.half_rate = 1;
        s.party_max = 4;
    }
    h.Call(kBlankTexture, {0, 64, 64});
    for (int32_t i = 0; i < 4; ++i) h.Call(kReadICP, {i, i + 1});
    for (int32_t i = 0; i < 4; ++i) h.Call(kReadPNG, {kPngLeft + i, 7 + i});
    h.Call(kReadPNG, {kPngSquareEnix, 11});
    h.Call(kReadPNG, {kPngMatrix, 13});
    const int32_t n = h.Call(kLoadAnime, {});
    for (int32_t i = 0; i < n; ++i) {
        const int32_t images = h.Call(kSetAnime, {i});
        for (int32_t k = 0; k < images; ++k) {
            const int32_t image = h.Call(kAnimeImage, {i, k});
            if (image >= 0) h.Call(kSetAnimeImage, {i, k, image + 1});
        }
    }
    h.Call(kLoadMessages, {});
    h.Call(kMemoryList, {-1});
    s.state = s.timer = 0;
}

void BootScene(Host &h, State &s) {
    const bool skip = (s.trig & kConfirm) || h.Call(kTouched, {});
    if (skip && s.state >= 7) WipeTo(s, kTitle);
    const auto step = [&s](int32_t by) {
        s.timer += by;
        s.fade = s.timer * 17;
    };
    switch (s.state) {
        case 0:
            s.fade = 0;
            s.state = 1;
            break;
        case 1:  // the minors' notice: Japanese only
            s.fade = 0;
            s.state = s.language == 0 ? 2 : 5;
            break;
        case 2:
            step(1);
            if (skip) SetState(s, 4, 15);
            else if (s.timer >= 15) SetState(s, 3, 0);
            break;
        case 3:
            ++s.timer;
            if (s.timer >= 60 || skip) SetState(s, 4, 15);
            break;
        case 4:
            step(-1);
            if (s.timer <= 0) s.state = 5;
            break;
        case 5:
            step(1);
            if (!skip) {
                if (s.timer >= 15) s.state = 6;
                break;
            }
            SetState(s, 6, 15);
            [[fallthrough]];
        case 6:
            if (!(h.Call(kLoadBootData, {}) & 1)) {
                s.wipe_next = kError;
                s.error_text = 1;
                s.next_mode = kError;
                s.mode = kError;
                break;
            }
            h.Call(kSettingMessageData, {});
            if (skip) {
                s.state = 12;
                WipeTo(s, kTitle);
            } else {
                SetState(s, 7, 0);
            }
            break;
        case 7:
            ++s.timer;
            if (s.timer >= 30) SetState(s, 8, 15);
            break;
        case 8:
            step(-1);
            if (s.timer <= 0) s.state = 9;
            break;
        case 9:
            step(1);
            if (s.timer >= 15) SetState(s, 10, 0);
            break;
        case 10:
            ++s.timer;
            if (s.timer >= 30) SetState(s, 11, 15);
            break;
        case 11:
            step(-1);
            if (s.timer <= 0) s.state = 12;
            break;
        case 12: WipeTo(s, kTitle); break;
        default: break;  // (no other state)
    }
}

void BootSceneDraw(Host &h, const State &s) {
    h.Call(kFill, {-1, 0, 0, 640, 384});
    if (s.state >= 2 && s.state <= 4) {
        h.Call(kColor, {s.fade});
        h.Call(kTextBox, {kNotice, 320, 192, 0x12, -1});
        return;
    }
    if (s.state == 12 || s.state < 5) return;
    const int32_t tex = s.state > 8 ? 13 : 11;
    const int32_t w = h.Call(kImageW, {tex}), t = h.Call(kImageH, {tex});
    const int32_t fw = Bits(static_cast<float>(w)), fh = Bits(static_cast<float>(t));
    h.Call(kImage, {tex, Bits(static_cast<float>(Half(640 - w))), Bits(static_cast<float>(Half(384 - t))), fw, fh, 0, 0, fw, fh, 0, s.fade});
}

// ---- The title -------------------------------------------------------------------------------------------------------------

void TitleSceneInit(Host &h, State &s) {
    h.Call(kReserveBGM, {0, 0});
    h.Call(kWidgetNew, {0});
    s.has_widget = 1;
    h.Call(kWidgetInit, {0});
    s.has_web = 0;
    h.Call(kReadPNG, {kPngCloud, 4});
    h.Call(kInitEffectWork, {0x23});
    s.logo.fill(0.f);
    s.slide = s.menu_ticks = 0;
    s.selected = -1;
    s.title_ticks = 0;
    s.has_effect = h.Call(kEffectPlay, {7, s.language == 0 ? 0x47 : 0x4b}) != 0;
    if (s.has_effect) h.Call(kEffectPos, {Bits(s.logo[0]), Bits(s.logo[1]), Bits(s.logo[2])});
    SetTitleSceneSelectMode(h, s);
    s.state = kTitleStart;
    h.Call(kInitGameData, {});
    h.Call(kReadStartData, {});
    s.no_suspend = 0;
}

void TitleSceneEnd(Host &h, State &s) {
    h.Call(kReleaseEffectWork, {});
    h.Call(kWidgetFinal, {0});
    if (s.has_widget) h.Call(kWidgetFree, {0});
    s.has_widget = 0;
    if (s.has_web) {
        h.Call(kWidgetFinal, {1});
        h.Call(kWidgetFree, {1});
        s.has_web = 0;
    }
}

void SetTitleSceneSelectMode(Host &h, State &s) {
    s.items = 0;
    h.Call(kLoadSaveInfo, {});
    const auto add = [&s](int32_t id) {
        s.item_index = s.items;
        s.item[static_cast<size_t>(s.items++)] = id;
    };
    if (h.Call(kSlotUsed, {15})) add(kItemResume);
    for (int32_t i = 0; i < 15; ++i)
        if (h.Call(kSlotUsed, {i})) {
            add(kItemLoad);
            break;
        }
    add(kItemNew);
    s.item[static_cast<size_t>(s.items++)] = kItemHelp;
    if (!s.has_widget) return;
    const int32_t step = 20 / std::max(Half(s.items), 1) + 28;
    int32_t y = 336 - s.items * step;
    h.Call(kWidgetFinal, {0});
    h.Call(kWidgetInit, {0});
    for (int32_t i = 0; i < s.items; ++i, y += step) {
        const int32_t id = s.item[static_cast<size_t>(i)];
        h.Call(kWidgetButton, {id, 375 + id, 448, y, 144, 40, 0x404040ff, 1});
    }
}

// Item 14 (the trade show's demo start with e3_param.dat's party, 0x3db130..0x3db58c) is not ported: the id comes from the widget's
// buttons, and SetTitleSceneSelectMode, the only AddItem on this widget, makes none with it.
void TitleScene(Host &h, State &s) {
    ++s.title_ticks;
    if (s.state >= 0 && s.has_effect) h.Call(kEffectExec, {});
    ++s.menu_ticks;
    switch (s.state) {
        case kTitleStart:
            h.Call(kReserveBGM, {1, 0});
            s.title_ticks = 0;
            s.state = kTitleTouch;
            return;
        case kTitleTouch:
            s.soft0 = s.soft1 = 0;
            if (!(static_cast<uint32_t>(s.trig) & 0xff9fffffu) && !h.Call(kTouched, {})) return;
            h.Call(kSE, {1});
            if (s.has_effect) h.Call(kEffectSkip, {});
            s.slide = s.menu_ticks = 0;
            s.state = kTitleSlide;
            return;
        case kTitleSlide: {
            const int32_t n = s.slide++;
            if (n > (g_canary ? 0x11 : 0x12) || h.Call(kTouched, {})) {
                s.slide = 20;
                s.state = kTitleMenu;
            }
            s.logo[0] = static_cast<float>(-4 * std::min(s.slide, 20));
            s.logo[1] = 0.f;
            return;
        }
        case kTitleMenu:
            break;
        case kTitleQuit:
            if (s.dlg_result == 0x64) {
                FlushSystem(h, s);
                h.Call(kTerminate, {});
            } else {
                s.dlg_remain = 0;
                s.state = kTitleTouch;
            }
            return;
        case kTitleOpen:
            if (s.picked_tick++ < 7) return;
            if (s.picked == kItemLoad) h.Call(kStartSaveScene, {1});
            else if (s.picked == kItemResume) h.Call(kStartSaveScene, {3});
            s.picked_tick = 0;
            s.state = kTitleLoad;
            return;
        case kTitleLoad:
            if (s.picked_tick++ >= 6) s.state = kTitleMenu;
            return;
        case kTitleBack:
        case kTitleBack2:
            s.soft0 = s.soft1 = 0;
            s.state = kTitleMenu;
            return;
        case kTitleFailed:
            s.soft0 = s.soft1 = 0;
            if (!(s.trig & kConfirm)) return;
            h.Call(kSE, {1});
            s.state = kTitleMenu;
            return;
        case kTitleCloud:
            if (h.Call(kCloudActive, {}) & 0xff) return;
            h.Call(kLoadSaveInfo, {});
            SetTitleSceneSelectMode(h, s);
            s.state = kTitleMenu;
            return;
        case kTitleWeb: {
            h.Call(kWidgetUpdate, {1});
            if (h.Call(kWidgetResult, {1, 0}) != 1) return;
            const int32_t id = h.Call(kWidgetResult, {1, 1});
            if (id == 2) s.state = kTitleMenu;
            else if (id == 0 || id == 1) h.Call(kWebTo, {id});
            h.Call(kWidgetReset, {1});
            return;
        }
        default: return;  // (no other state)
    }
    s.soft0 = 0, s.soft1 = 1;
    if (!s.has_widget) return;
    h.Call(kWidgetUpdate, {0});
    if (h.Call(kWidgetResult, {0, 0}) != 1) {
        if (!h.Call(kTapped, {}) || !h.Call(kCloudTapped, {})) return;
        h.Call(kSE, {1});
        h.Call(kStartCloud, {});
        s.state = kTitleCloud;
        return;
    }
    const int32_t id = h.Call(kWidgetResult, {0, 1});
    if (id != 5 && id != s.selected) {  // the first tap marks the item
        s.selected = id;
        h.Call(kWidgetReset, {0});
        return;
    }
    if (id != 5) {
        s.picked = id, s.picked_tick = 0;
        switch (id) {
            case kItemNew:
                h.Call(kSoundStop, {0, 0});
                s.chapter_max = 0;
                s.story = 0;
                h.Call(kFieldMapStart, {s.start_map, 1});
                break;
            case kItemLoad:
                if (h.Call(kSaveEnabled, {}) & 1) s.state = kTitleOpen;
                break;
            case kItemResume: s.state = kTitleOpen; break;
            case kItemHelp:
                h.Call(kHelpDialog, {});
                h.Call(kMenuInit, {0xb, 1});
                break;
            case 13: h.Call(kPurchaseStart, {}); break;
            default: break;  // (the original does nothing for the others either)
        }
    }
    h.Call(kWidgetReset, {0});
}

void TitleSceneDraw(Host &h, State &s) {
    const int32_t grey = std::min(s.menu_ticks, 20) * 255 / 20;
    h.Call(kFill, {s.state < 2 ? 0xff : Grey(grey), 0, 0, 640, 384});
    h.Call(kEffectPos, {Bits(s.logo[0]), Bits(s.logo[1]), Bits(s.logo[2])});
    h.Call(kEffectDraw, {});
    // The copyright line on its soft white plate, under the logo.
    const int32_t cell = h.Call(kCellW, {0xa8}), tw = h.Call(kTextGfxW, {37}), w = tw + cell;
    const float fx = s.logo[0] + static_cast<float>(Half(638 - w));
    const int32_t x = static_cast<int32_t>(fx), right = w + x;
    const int32_t alpha = std::min(s.title_ticks, 30) * 255 / 30;
    const int32_t lit = Rgba(static_cast<uint32_t>(alpha * 240 / 255) | 0xffffff00u);
    h.Call(kGradient, {x + 8, 358, w - 14, 12, kClearWhite, kClearWhite, lit, lit});
    h.Call(kGradient, {x + 8, 370, w - 14, 12, lit, lit, kClearWhite, kClearWhite});
    h.Call(kEllipse, {x + 8, 370, Bits(24.f), 12, 90, 270, lit, kClearWhite, 8});
    h.Call(kEllipse, {right - 6, 370, Bits(24.f), 12, 270, 450, lit, kClearWhite, 8});
    h.Call(kCell, {0xa8, Bits(static_cast<float>(x)), Bits(370.f), 0x11, 0, -1});
    h.Call(kFontEdge, {0});
    h.Call(kColor, {alpha});
    const int32_t size = h.Call(kFontSize, {});
    h.Call(kText, {37, x + cell + 2, 370 - Half(size)});
    h.Call(kFontEdge, {1});
    const auto shade = [&h](int32_t n) {
        const int32_t c = n * 255;
        if (c >= 7) h.Call(kFill, {c / 7, 0, 0, 640, 384});
    };
    switch (s.state) {
        case kTitleTouch:
        case kTitleQuit: {
            if (s.has_effect && h.Call(kEffectPlaying, {})) return;
            if (s.state != kTitleTouch || s.ticks % 30 > 19) return;
            h.Call(kColor, {-1});
            const int32_t tx = 320 - (h.Call(kTextW, {38}) >> 1);
            const int32_t n = h.Call(kFontSize, {});
            h.Call(kText, {38, tx, 332 - Half(n)});
            return;
        }
        case kTitleMenu:
        case kTitleOpen:
        case kTitleLoad:
        case kTitleWeb: {
            if (s.has_widget) {
                h.Call(kFontEdge, {0});
                h.Call(kWidgetDraw, {0});
                if (s.selected >= 0 && h.Call(kWidgetItem, {s.selected, 0})) {
                    const int32_t ix = static_cast<int32_t>(Float(h.Call(kWidgetItem, {s.selected, 1})) - 16.f);
                    const int32_t iy = static_cast<int32_t>(Float(h.Call(kWidgetItem, {s.selected, 2})));
                    const int32_t bob = (3 - s.ticks % 16 / 4) & 0xff;
                    h.Call(kCell, {0, Bits(static_cast<float>(ix + bob)), Bits(static_cast<float>(iy)), 9, 0, -1});
                }
                h.Call(kFontEdge, {1});
            }
            if (s.state == kTitleWeb) {
                h.Call(kFill, {0x80, 0, 0, 640, 384});
                h.Call(kWindow, {196, 106, 248, 172, 0xff});
                h.Call(kWidgetDraw, {1});
            }
            const int32_t n64 = Bits(64.f);
            h.Call(kImage, {4, Bits(572.f), Bits(4.f), n64, n64, 0, 0, n64, n64, 0, 0xff});
            if (s.state == kTitleOpen) shade(std::min(7, s.picked_tick));
            else if (s.state == kTitleLoad) shade(std::max(0, 7 - s.picked_tick));
            return;
        }
        case kTitleFailed: {
            h.Call(kWindow, {4, 0, 632, 56, 0xff});
            h.Call(kColor, {-1});
            h.Call(kText, {kReadFailed, 12, 8});
            const int32_t y = Rgba(static_cast<uint32_t>(s.ticks) >> 2 | 0xfffffffdu) + 50;
            const int32_t w12 = Bits(12.f), h7 = Bits(7.f);
            h.Call(kImage, {1, Bits(623.f), Bits(static_cast<float>(y)), w12, h7, Bits(26.f), Bits(49.f), w12, h7, 0, 0xff});
            return;
        }
        default: return;  // (nothing more is drawn in the others)
    }
}

}  // namespace ffd::game::gmain
