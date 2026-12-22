// field_mode.cpp -- FieldClass's mode machine (Milestone 81); see field_mode.h for the addresses and the mode words.
// PARITY-FILE: VERIFIED emu_mode (tools/parity/emu_mode.py ops 1..26: unicorn op-sequence cases)
//
// This software may be modified and distributed under the terms of the MIT license.
#include "game/field_mode.h"

#include "game/field_chartick.h"
#include "game/field_player.h"

namespace ffd::game::fieldmode {

bool g_canary = false;

namespace {

constexpr const char *kFmtUpdate = "UpdateMode() mode=%s->%s";      // 0x71593
constexpr const char *kFmtWait = " waitParam=%d->%d\n";             // 0x732f9
constexpr const char *kFmtMode = "SetNextMode() mode=%s";           // 0x7233a
constexpr const char *kFmtNext = " next-mode=%s->%s";               // 0x71581
constexpr const char *kFmtParam = " param=%d next-param=%d->%d\n";  // 0x716ac
constexpr const char *kFmtOverflow = "AddTrigger() overflow type=%s param=%d";  // 0x704d4

// s_MenuIDs @ 0x318d04 (the menu page of sub modes 0..4: select, edit, shop, name input, help).
constexpr int32_t kMenuIds[5] = {0, 7, 13, 15, 11};

constexpr int32_t kMainMain = 0x20000;
constexpr int32_t kMenuPauseEnd = 0x31000;

uint32_t U(int32_t v) { return static_cast<uint32_t>(v); }
int32_t Add(int32_t a, int32_t b) { return static_cast<int32_t>(U(a) + U(b)); }
int32_t Sub(int32_t a, int32_t b) { return static_cast<int32_t>(U(a) - U(b)); }

const char *Name(int32_t mode) { return fieldchr::GetModeName(mode); }
const fieldchr::Chara &Player(const Field &f) { return f.s.c[static_cast<size_t>(f.s.player)]; }
int32_t Fc(const Field &f, int32_t off) { return f.s.fconst[off]; }

// SetNextMode(mode) inlined: the three log lines (the current mode's name from `cur`), next = mode, param 0.
void SetNext(Host &h, Field &f, int32_t cur, int32_t mode, const char *name) {
    fieldchr::State::Ctl &t = f.s.ctl;
    h.Sprintf(kFmtMode, {}, {Name(cur)});
    h.Sprintf(kFmtNext, {}, {Name(t.c20), name});
    h.Sprintf(kFmtParam, {t.c28, t.c2c, 0}, {});
    t.c2c = 0;
    t.c20 = mode;
}

// AddTrigger(kind, 0) inlined (ModeInit / ModeMenuPause): the queue +0xf2cc holds 32.
void AddTrigger(Host &h, Field &f, int32_t kind, const char *name) {
    fieldtrig::State &t = f.trig;
    if (t.count >= 0x20) {
        h.Sprintf(kFmtOverflow, {0}, {name});
        return;
    }
    t.e[static_cast<size_t>(t.count)] = {kind, 0};
    t.count = t.count + 1;
}

// The system menu buttons' reset (ModeInit, ModeMenuPause): [FieldClass+0xfbd8] NULL skips it.
void ResetMenuWidget(Host &h, Field &f) {
    h.Call(kResetActiveItem, {});
    h.Call(kResetSelectState, {});
    f.s.ctl.pad_a2 = 0;
    f.s.ctl.pad_a4 = 0;
    f.m.touch14 = 0;
}

// CheckSyncEventActive's loop (IsMenuChangeVisible, SyncScriptButton): an event whose root info is active and not
// parallel.
bool SyncEventActive(const fieldev::State &ev) {
    if (Add(fieldev::GetCommonEventCount(ev), ev.map_count) < 1) return false;
    for (int64_t i = 0;;) {
        if (ev.counts[static_cast<size_t>(i)] >= 1) {
            const fieldev::Info &in = ev.stacks[static_cast<size_t>(i)][0];
            if (in.parallel == 0 && in.active == 1) return true;
        }
        ++i;
        if (i >= static_cast<int64_t>(ev.map_count) + fieldev::GetCommonEventCount(ev)) return false;
    }
}

int32_t Fade() { return g_canary ? 6 : 7; }

}  // namespace

// PARITY: VERIFIED FieldClass::GetMode @ 0x3b2828..0x3b2830 (emu_mode op 1)
int32_t GetMode(const Field &f) { return f.s.ctl.c18; }

// PARITY: VERIFIED FieldClass::GetPrevMode @ 0x3b2830..0x3b2838 (emu_mode op 2)
int32_t GetPrevMode(const Field &f) { return f.m.c1c; }

// PARITY: VERIFIED FieldClass::GetMainMode @ 0x3b2838..0x3b2844 (emu_mode op 3)
int32_t GetMainMode(const Field &f) { return static_cast<int32_t>(U(f.s.ctl.c18) & 0xffff0000u); }

// PARITY: VERIFIED FieldClass::GetSubMode() @ 0x3b2844..0x3b284c (emu_mode op 4)
int32_t GetSubMode(const Field &f) { return f.s.ctl.c18 & 0xffff; }

// PARITY: VERIFIED FieldClass::GetSubMode(int) @ 0x3b284c..0x3b2854 (emu_mode op 5)
int32_t GetSubMode(int32_t mode) { return mode & 0xffff; }

// PARITY: VERIFIED FieldClass::IsUpdateNextMainMode @ 0x3b2868..0x3b2884 (emu_mode op 6)
bool IsUpdateNextMainMode(const Field &f) { return ((U(f.s.ctl.c20) ^ U(f.s.ctl.c18)) >> 16) != 0; }

// PARITY: VERIFIED FieldClass::IsUpdateMainMode @ 0x3b2884..0x3b2898 (emu_mode op 7)
bool IsUpdateMainMode(int32_t a, int32_t b) { return ((U(b) ^ U(a)) >> 16) != 0; }

// PARITY: VERIFIED FieldClass::IsUpdateNextSceneChange @ 0x3b2898..0x3b28dc (emu_mode op 8): the request changes the
// main mode to one that is not a menu / connect / scene pause.
bool IsUpdateNextSceneChange(const Field &f) {
    const uint32_t next = U(f.s.ctl.c20);
    if ((next ^ U(f.s.ctl.c18)) < 0x10000u) return false;
    const uint32_t main = next & 0xffff0000u;
    return !(main == 0x30000u || main == 0x50000u || main == 0x60000u);
}

// PARITY: VERIFIED FieldClass::UpdateMode @ 0x3b28dc..0x3b29fc (emu_mode op 9): logs, moves the request in (+0xc1c the
// old mode, +0xc28 the next param, +0xc24 = 0); a main mode change clears +0xc38 / +0xc3c and runs the new main
// mode's Init (InitInit for 1, InitMenuPause's SetVariable for 3, InitBattlePause's +0xfba8 for 4); a change into
// main mode 1 also clears +0xc30 / +0xc34.
void UpdateMode(Host &h, Field &f) {
    fieldchr::State::Ctl &t = f.s.ctl;
    State &m = f.m;
    h.Sprintf(kFmtUpdate, {}, {Name(t.c18), Name(t.c20)});
    h.Sprintf(kFmtWait, {t.c28, t.c2c}, {});
    const int32_t old = t.c18;
    const int32_t next = t.c20;
    m.c24 = 0;
    m.c1c = old;
    t.c18 = next;
    t.c28 = t.c2c;
    if ((U(next) ^ U(old)) < 0x10000u) return;
    m.c38 = 0;
    m.c3c = 0;
    const uint32_t k = U(Sub(next, 0x10000)) >> 16;
    if (k == 3) {
        m.fba8 = 0;  // InitBattlePause
        m.fbac = 0;
    } else if (k == 2) {
        h.Call(kSetVariable, {0, Fc(f, 0x28), next & 0xffff});  // InitMenuPause
    } else if (k == 0) {
        h.Call(kInitInit, {});
    }
    if ((U(t.c18) & 0xffff0000u) == 0x10000u) {
        m.c30 = 0;
        m.c34 = 0;
    }
}

// PARITY: VERIFIED FieldClass::InitInit @ 0x3b29fc..0x3b2bc0 (emu_mode op 10): ReleaseProcess; the 64 chara image
// infos (DisposeImage 0x2c + i, image -1, the chara's +4 = -1 and +0x48 bit 0x8000 cleared) and the 16 resource
// images +0xb24 (DisposeImage 0x6f + i when loaded); the +0xf8ac block (386.0f twice, the field_constant +0xa5..a7
// colour, +0x154 = field_constant +0x9c, +0x168 = its big-endian word 0xa3); the Init* resets, +0x340.. (+0x34c = 6), then
// LoadShadow.
void InitInit(Host &h, Field &f) {
    State &m = f.m;
    fieldchr::State &s = f.s;
    h.Call(kReleaseProcess, {});
    for (int32_t k = 0; k < 64; ++k) {
        h.Call(kDisposeImage, {k + 0x2c});
        s.img[static_cast<size_t>(k)].image = -1;
        fieldchr::Chara &c = s.c[static_cast<size_t>(k)];
        c.at(0x04) = -1;
        c.at(0x48) = static_cast<int32_t>(U(c.at(0x48)) & 0xffff7fffu);
    }
    for (int32_t i = 0; i < 16; ++i) {
        if (m.wb24[static_cast<size_t>(i)] < 1) continue;
        h.Call(kDisposeImage, {0x6f + i});
        m.wb24[static_cast<size_t>(i)] = 0;
    }
    auto w = [&m](int32_t off) -> int32_t & { return m.f8ac[static_cast<size_t>(off / 4)]; };
    w(0x18) = 0;
    w(0x1c) = 0;
    w(0x14) = 0x43c10000;  // 386.0f
    w(0x00) = 0x43c10000;
    w(0x124) = h.Call(kGetColor, {Fc(f, 0xa5), Fc(f, 0xa6), Fc(f, 0xa7), 0xff});
    for (int32_t off = 0x128; off < 0x168; off += 4) w(off) = 0;
    const int32_t b9c = Fc(f, 0x9c);
    for (int32_t off = 0x168; off <= 0x178; off += 4) w(off) = 0;
    w(0x154) = b9c;
    w(0x168) = fieldchr::GetBuffToWord(f.s.fconst, 0xa3);  // [FieldClass+0xfbc0] is field_constant.dat
    h.Call(kInitMiniMap, {});
    h.Call(kInitFar, {});
    h.Call(kInitBGLayerAnime, {});
    h.Call(kInitScrollInfo, {});
    h.Call(kInitScreenFilter, {});
    m.b5b0 = 0;
    m.w340.fill(0);
    m.w340[3] = 6;  // +0x34c
    h.Call(kInitSelectInfo, {});
    h.Call(kInitSentence, {});
    h.Call(kInitSentenceInfo, {});
    h.Call(kInitEffect, {});
    h.Call(kInitShakeInfo, {});
    h.Call(kLoadShadow, {});
}

// PARITY: VERIFIED FieldClass::InitMain @ 0x3b2bc0..0x3b2bc4 (emu_mode op 11)
void InitMain(Field &) {}

// PARITY: VERIFIED FieldClass::InitMenuPause @ 0x3b2bc4..0x3b2bf0 (emu_mode op 12): SetVariable(0, field_constant
// +0x28, sub mode)
void InitMenuPause(Host &h, Field &f) { h.Call(kSetVariable, {0, Fc(f, 0x28), f.s.ctl.c18 & 0xffff}); }

// PARITY: VERIFIED FieldClass::InitBattlePause @ 0x3b2bf0..0x3b2bfc (emu_mode op 13)
void InitBattlePause(Field &f) {
    f.m.fba8 = 0;
    f.m.fbac = 0;
}

// PARITY: VERIFIED FieldClass::InitConnectPause @ 0x3b2bfc..0x3b2c00 (emu_mode op 14)
void InitConnectPause(Field &) {}
// PARITY: VERIFIED FieldClass::InitScenePause @ 0x3b2c00..0x3b2c04 (emu_mode op 15)
void InitScenePause(Field &) {}
// PARITY: VERIFIED FieldClass::InitEnd @ 0x3b2c04..0x3b2c08 (emu_mode op 16)
void InitEnd(Field &) {}

// PARITY: VERIFIED FieldClass::UpdateSoftkey @ 0x3b2c08..0x3b2d00 (emu_mode op 17): with GameClass::ModeCheck(3),
// outside the menu pause, ReserveSoft(left, right): main_main (from its first tick) left 0x11 with the save menu
// visible, right 4 with the menu visible; main_select right IsSelectReturnEnabled; main_item_select right 1; 0 / 0
// otherwise.
void UpdateSoftkey(Host &h, Field &f) {
    if (!(h.Call(kModeCheck, {3}) & 1)) return;
    const int32_t mode = f.s.ctl.c18;
    const uint32_t main = U(mode) & 0xffff0000u;
    if (main == 0x30000u) return;
    int32_t left = 0, right = 0;
    if (main == 0x20000u && f.m.c34 >= 1) {
        if (mode == 0x20101) {
            right = h.Call(kIsSelectReturnEnabled, {}) & 1;
        } else if (mode == 0x20000) {
            right = IsMenuChangeVisible(h, f) ? 4 : 0;
            left = IsSaveMenuVisible(h, f) ? 0x11 : 0;
        } else {
            right = mode == 0x20102 ? 1 : 0;
        }
    }
    h.Call(kReserveSoft, {left, right});
}

// PARITY: VERIFIED FieldClass::IsUpdateSoftkeyOfModeMain @ 0x3b2d00..0x3b2d10 (emu_mode op 18)
bool IsUpdateSoftkeyOfModeMain(const Field &f) { return f.m.c34 > 0; }

// PARITY: VERIFIED FieldClass::ModeInit @ 0x3b2d10..0x3b2fd4 (emu_mode op 19): for modes 0x10000..0x10003 the flag /
// variable reset (OfSelect / OfLoad / OfContinue / OfReload) and LoadMap(+0xc50..+0xc60, keep = +0xc64 == 1) inside
// the map memory list (continue then adds trigger 31 "resume"); then +0xfc22 = 0, SetVariable(0, field_constant
// +0x27, sub mode), InitFadeInfo, the system menu buttons' reset (no touch down), BGMFadeInit, +0xdc14 = -1,
// ResetSystemMenuButtonState(5, true) and the request main_main (logged as SetNextMode).
void ModeInit(Host &h, Field &f) {
    State &m = f.m;
    fieldchr::State::Ctl &t = f.s.ctl;
    h.Call(kReleaseScriptButton, {});
    const uint32_t k = U(Sub(t.c18, 0x10000));
    if (k <= 3) {
        static constexpr Fn kReset[4] = {kOfSelect, kOfLoad, kOfContinue, kOfReload};
        h.Call(kReset[k], {});
        const int32_t keep = m.c64 == 1 ? 1 : 0;
        h.Call(kReleaseMemoryList, {4});
        h.Call(kSetMemoryListType, {4});
        h.Call(kLoadMap, {m.c50[0], m.c50[1], m.c50[2], m.c50[3], m.c50[4], keep});
        h.Call(kResetMemoryListType, {});
        if (k == 2) AddTrigger(h, f, 31, "resume");
    }
    m.fc22 = 0;
    h.Call(kSetVariable, {0, Fc(f, 0x27), t.c18 & 0xffff});
    h.Call(kInitFadeInfo, {});
    if (!t.touch6 && m.menu_widget) ResetMenuWidget(h, f);
    h.Call(kBgmFadeInit, {});
    m.dc14 = -1;
    h.Call(kResetSystemMenuButtonState, {5, 1});
    SetNext(h, f, t.c18, kMainMain, "main_main");
}

// PARITY: VERIFIED FieldClass::ModeMain @ 0x3b2fd4..0x3b3170 (emu_mode op 20): MoveMainProcess, then main_end requests
// end_to_title, main_select runs MoveMessageSelect (main_main when it ends), main_main runs MovePlayer, and the other
// sub modes return to main_main unless a main mode change is pending or the root event +0xc28 waits; +0xc34 counts.
void ModeMain(Host &h, Field &f) {
    fieldchr::State::Ctl &t = f.s.ctl;
    h.Call(kMoveMainProcess, {});
    const int32_t mode = t.c18;
    bool to_main = false;
    if (mode == 0x21000) {
        SetNext(h, f, 0x21000, 0x100000, "end_to_title");
    } else if (mode == 0x20101) {
        to_main = !(h.Call(kMoveMessageSelect, {}) & 1);
    } else if (mode == kMainMain) {
        h.Call(kMovePlayer, {});
    } else if (((U(t.c20) ^ U(mode)) >> 16) == 0) {
        to_main = !IsRootEventWait(f, t.c28);
    }
    if (to_main) SetNext(h, f, t.c18, kMainMain, "main_main");
    f.m.c34 = Add(f.m.c34, 1);
}

// PARITY: VERIFIED FieldClass::ModeMenuPause @ 0x3b3170..0x3b34cc (emu_mode op 21): phase 0 waits 7 ticks; phase 1
// opens sub modes 0..4's menu page (MenuInit(s_MenuIDs[sub], true)), the save scene (5: StartSaveScene(0), 6:
// StartSaveScene(5)) or page 0x10 (7) and requests menu_pause_end; menu_pause_main runs MenuFunc (SetNextMode(
// menu_pause_end) when it ends); menu_pause_end sets phase 2, SetFlag(0, field_constant +0x24, true), trigger 32,
// SetControlMember(GetControlMemberPos()), the system menu button fade (+0xc40 = 1, +0xc44 / +0xc48 = 0 / 7), the
// buttons' reset and requests main_main; phase 2 requests main_main after 7 ticks.
void ModeMenuPause(Host &h, Field &f) {
    State &m = f.m;
    fieldchr::State::Ctl &t = f.s.ctl;
    if (m.c38 == 0) {
        if (m.c3c >= Fade()) {
            m.c38 = 1;
            m.c3c = 0;
        }
        return;
    }
    if (m.c38 == 2) {
        if (m.c3c >= Fade()) SetNext(h, f, t.c18, kMainMain, "main_main");
        return;
    }
    if (m.c38 != 1) return;
    const int32_t mode = t.c18;
    const uint32_t k = U(Sub(mode, 0x30000));
    if (k <= 7) {
        if (k <= 4) h.Call(kMenuInit, {kMenuIds[mode & 0xffff], 1});
        else if (k == 5) h.Call(kStartSaveScene, {0});
        else if (k == 6) h.Call(kStartSaveScene, {5});
        else h.Call(kMenuInit, {0x10, 1});
        SetNext(h, f, t.c18, kMenuPauseEnd, "menu_pause_end");
        return;
    }
    if (mode == 0x30100) {
        if (h.Call(kMenuFunc, {}) & 1) h.Call(kSetNextMode, {kMenuPauseEnd});
        return;
    }
    if (mode != kMenuPauseEnd) return;
    m.c38 = 2;
    m.c3c = 0;
    h.Call(kSetFlag, {0, Fc(f, 0x24), 1});
    AddTrigger(h, f, 32, "menu_pause_end");
    const int32_t pos = h.Call(kGetControlMemberPos, {});
    h.Call(kSetControlMember, {pos});
    m.c4c = 0;
    m.c40 = 1;
    m.c44 = 0;
    m.c48 = 7;
    if (m.menu_widget) ResetMenuWidget(h, f);
    SetNext(h, f, t.c18, kMainMain, "main_main");
}

// PARITY: VERIFIED FieldClass::IsRootEventWait @ 0x3d2218..0x3d2258 (emu_mode op 22): event i's root info waits
// (state 3) or it has called another event.
bool IsRootEventWait(const Field &f, int32_t i) {
    if (f.ev.stacks[static_cast<size_t>(i)][0].state == 3) return true;
    return f.ev.counts[static_cast<size_t>(i)] > 1;
}

// PARITY: VERIFIED FieldClass::IsSaveMenuVisible @ 0x3d0624..0x3d0688 (emu_mode op 24): not with both +0xdc36 and
// +0xdc31 set; IsSaveEnabled and the player waiting (IsCharaActionWait).
bool IsSaveMenuVisible(Host &h, const Field &f) {
    if (f.s.dc36 != 0 && f.s.dc31 != 0) return false;
    if (!(h.Call(kIsSaveEnabled, {}) & 1)) return false;
    return fieldchr::IsCharaActionWait(Player(f));
}

// PARITY: VERIFIED FieldClass::IsMenuChangeVisible @ 0x3d06ac..0x3d0788 (emu_mode op 23): GameClass+0x3447c bit 0, the
// player not in an event and no synchronous event running.
bool IsMenuChangeVisible(Host &, const Field &f) {
    if (!(f.menu_flags & 1)) return false;
    if (fieldchr::IsCharaStateEvent(Player(f))) return false;
    return !SyncEventActive(f.ev);
}

// PARITY: VERIFIED FieldClass::SyncScriptButton @ 0x3d63e0..0x3d652c (emu_mode op 25): the script buttons are
// enabled (+0xc / +0xd) while no synchronous event runs, no main mode change is pending, the player may move and
// GameClass+0x3447c bit 0 is set; a button with its sync byte takes the source widget's +0xc / +0xd, +0xb0 and +0x74.
// (GetChara(0) is called and its result unused.)
void SyncScriptButton(Host &h, Field &f) {
    uint8_t on = 0;
    if (!SyncEventActive(f.ev) && !IsUpdateNextMainMode(f))
        on = (h.Call(kIsMovePlayerActive, {}) & 1) ? static_cast<uint8_t>(f.menu_flags & 1) : 0;
    State &m = f.m;
    for (size_t i = 0; i < 8; ++i) {
        if (!m.btn_present[i] || m.btn_id[i] < 0) continue;
        Button &b = m.btn[i];
        b.c = on;
        b.d = on;
        if (!m.btn_sync[i]) continue;
        b.c = m.src.c;
        b.d = m.src.d;
        b.wb0 = m.src.wb0;
        b.w74 = m.src.w74;
    }
}

// PARITY: VERIFIED FieldClass::SceneMain @ 0x3b01f8..0x3b0324 (emu_mode op 26): UpdateMode (a pending request),
// UpdateSoftkey, the main mode's Mode* (1 ModeInit, 2 ModeMain, 3 ModeMenuPause, 4 ModeBattlePause, 5
// ModeConnectPause, 6 ModeScenePause, 0x10 ModeEnd), the mini map toggle (+0xaf4: 0 ReleaseMiniMap, 1 LoadMiniMap),
// +0xc24 / +0xc30 / +0xc3c count and the system menu button fade +0xc44 counts down (+0xc40 off at the end).
void SceneMain(Host &h, Field &f) {
    State &m = f.m;
    if (f.s.ctl.c18 != f.s.ctl.c20) UpdateMode(h, f);
    UpdateSoftkey(h, f);
    switch (U(Sub(f.s.ctl.c18, 0x10000)) >> 16) {
        case 0: ModeInit(h, f); break;
        case 1: ModeMain(h, f); break;
        case 2: ModeMenuPause(h, f); break;
        case 3: h.Call(kModeBattlePause, {}); break;
        case 4: h.Call(kModeConnectPause, {}); break;
        case 5: h.Call(kModeScenePause, {}); break;
        case 15: h.Call(kModeEnd, {}); break;
        default: break;
    }
    if (m.af0 != m.af4) {
        m.af0 = m.af4;
        if (m.af4 == 0) h.Call(kReleaseMiniMap, {});
        else if (m.af4 == 1) h.Call(kLoadMiniMap, {});
    }
    m.c24 = Add(m.c24, 1);
    m.c30 = Add(m.c30, 1);
    m.c3c = Add(m.c3c, 1);
    if (m.c40) {
        const int32_t old = m.c44;
        m.c44 = Sub(old, 1);
        if (old <= 1) m.c40 = 0;
    }
}

// PARITY: VERIFIED FieldClass::FieldScene @ 0x3b01f4..0x3b01f8 (emu_mode op 26: every second case enters here)
void FieldScene(Host &h, Field &f) { SceneMain(h, f); }

}  // namespace ffd::game::fieldmode
