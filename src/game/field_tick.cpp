// field_tick.cpp -- FieldClass's field tick body (MoveMainProcess), the system menu buttons' resets, the battle pause
// mode (ModeBattlePause), SetMapChange, FieldSceneInit and GameClass::LoadStoryGameData (Milestone 82).
// PARITY-FILE: VERIFIED emu_tick (tools/parity/emu_tick.py ops 1..8: unicorn op-sequence cases)
//
// Verified 1:1 against libjniproxy.so under unicorn (tools/parity/emu_tick.py, tools/parity/tick_cases.cpp):
//   FieldClass::MoveMainProcess()                 @ 0x3b43c4..0x3b4eb8 (MoveTrigger inlined)
//   FieldClass::ResetSystemMenuState()            @ 0x3b42b8..0x3b4300
//   FieldClass::ResetSystemMenuButtonState(int, bool) @ 0x3b4300..0x3b43c4
//   FieldClass::IsScriptButtonSelectPushEnable()  @ 0x3d652c..0x3d663c
//   FieldClass::ModeBattlePause()                 @ 0x3b34cc..0x3b3adc (SetNextMode / AddTrigger(8) inlined)
//   FieldClass::SetMapChange(int x6, bool, bool)  @ 0x3afde4..0x3aff88
//   FieldClass::FieldSceneInit()                  @ 0x3af8e4..0x3afba4
//   GameClass::LoadStoryGameData()                @ 0x3dfa2c..0x3dfc50
//
// This software may be modified and distributed under the terms of the MIT license.
#include <algorithm>
#include <cstring>

#include "game/field_chartick.h"
#include "game/field_load.h"
#include "game/field_mode.h"
#include "game/field_player.h"

namespace ffd::game::fieldmode {

bool g_tick_canary = false;

namespace {

constexpr const char *kFmtMode = "SetNextMode() mode=%s";           // 0x7233a
constexpr const char *kFmtNext = " next-mode=%s->%s";               // 0x71581
constexpr const char *kFmtParam = " param=%d next-param=%d->%d\n";  // 0x716ac
constexpr const char *kFmtOverflow = "AddTrigger() overflow type=%s param=%d";  // 0x704d4
constexpr const char *kFmtMapChange = " type=%d mapID=%d";                       // 0x7075b
constexpr const char *kFmtMapPos = " layer=%d x=%d y=%d dir=%d";                 // 0x718ce
constexpr const char *kFmtMapKeep = " reload=%s\n";                              // 0x72914
constexpr const char *kYes = "\xe2\x97\x8b";  // 0x704b6 (U+25CB)
constexpr const char *kNo = "\xef\xbc\xb8";   // 0x70352 (U+FF38)

uint32_t U(int32_t v) { return static_cast<uint32_t>(v); }
int32_t Add(int32_t a, int32_t b) { return static_cast<int32_t>(U(a) + U(b)); }
int32_t Sub(int32_t a, int32_t b) { return static_cast<int32_t>(U(a) - U(b)); }
float F32(uint32_t b) {
    float v;
    std::memcpy(&v, &b, 4);
    return v;
}
int32_t Bits(float v) {
    int32_t b;
    std::memcpy(&b, &v, 4);
    return b;
}
const char *Name(int32_t mode) { return fieldchr::GetModeName(mode); }
bool ModeChangePending(const Field &f) { return ((U(f.s.ctl.c20) ^ U(f.s.ctl.c18)) >> 16) != 0; }

void SetNext(Host &h, Field &f, int32_t mode, const char *name) {
    fieldchr::State::Ctl &t = f.s.ctl;
    h.Sprintf(kFmtMode, {}, {Name(t.c18)});
    h.Sprintf(kFmtNext, {}, {Name(t.c20), name});
    h.Sprintf(kFmtParam, {t.c28, t.c2c, 0}, {});
    t.c20 = mode;
    t.c2c = 0;
}

// A system menu button's hide: +0xc / +0xd and +0xb0 cleared, +0x74 = GetColor(255, 255, 255, 0).
void HideButton(Host &h, Button &b) {
    b.c = 0;
    b.d = 0;
    b.wb0 = 0;
    b.w74 = h.Call(kGetColor, {0xff, 0xff, 0xff, 0});
}

// A shown button fades in: +0xb0 = MATH_MIN(+0xb0 + 0x20, 200), alpha +0xb0 * 255 / 200.
void FadeButton(Host &h, Button &b) {
    const int32_t v = std::min(Add(b.wb0, g_tick_canary ? 0x1f : 0x20), 0xc8);
    b.wb0 = v;
    const int64_t p = static_cast<int64_t>(Sub(static_cast<int32_t>(U(v) << 8), v)) * 0x51eb851fLL;
    const int32_t alpha = Add(static_cast<int32_t>(p >> 38), static_cast<int32_t>(static_cast<uint64_t>(p) >> 63));
    b.w74 = h.Call(kGetColor, {0xff, 0xff, 0xff, alpha});
}

// The touch moved off the slide pad: |GetPosition(0) - pad +0xac| against the pad's size.
float PadDistance(Host &h, Field &f, float *size) {
    const float x = F32(U(h.Call(kGetPosition, {0})));
    const float y = F32(U(h.Next()));
    const float vx = x - F32(f.m.pad_ac[0]);
    const float vy = y - F32(f.m.pad_ac[1]);
    *size = F32(U(h.Call(kGetPadSize, {})));
    return F32(U(h.Call(kLength, {Bits(vx), Bits(vy)})));
}

}  // namespace

// PARITY: VERIFIED FieldClass::ResetSystemMenuState @ 0x3b42b8..0x3b4300 (emu_tick op 2): with the widget, its active
// item and select state reset, the slide pad's +0xa2 / +0xa4 and the touch's +0x14 cleared.
void ResetSystemMenuState(Host &h, Field &f) {
    if (!f.m.menu_widget) return;
    h.Call(kResetActiveItem, {});
    h.Call(kResetSelectState, {});
    f.s.ctl.pad_a2 = 0;
    f.s.ctl.pad_a4 = 0;
    f.m.touch14 = 0;
}

// PARITY: VERIFIED FieldClass::ResetSystemMenuButtonState @ 0x3b4300..0x3b43c4 (emu_tick op 3): with the widget, both
// buttons hide (the select state resets when [+0xfbe8] is active), +0xfc10 = a + 5, b clears the touch's +0x14.
void ResetSystemMenuButtonState(Host &h, Field &f, int32_t a, int32_t b) {
    State &m = f.m;
    if (!m.menu_widget) return;
    if (m.widget_item == 1) h.Call(kResetSelectState, {});
    HideButton(h, m.src);
    HideButton(h, m.btn_f0);
    m.fc10 = Add(a, 5);
    if (b & 1) m.touch14 = 0;
}

// PARITY: VERIFIED FieldClass::IsScriptButtonSelectPushEnable @ 0x3d652c..0x3d663c (emu_tick op 4): a script button
// with an id >= 0 and its push byte.
bool IsScriptButtonSelectPushEnable(const Field &f) {
    for (size_t i = 0; i < 8; ++i)
        if (f.m.btn_present[i] && f.m.btn_id[i] >= 0 && f.m.btn_push[i]) return true;
    return false;
}

// PARITY: VERIFIED FieldClass::MoveMainProcess @ 0x3b43c4..0x3b4eb8 (emu_tick op 1): CheckRangeEvent, MoveEvent, the
// triggers' end of life (MoveTrigger inlined), +0xfc21 = 0, MoveChara, the +0xe468 / +0xe46c countdowns (+0xfbd0 = 0
// while +0xe46c was > 1), MoveMessage, MoveSentence, the map name wait +0x5b1 (KeyTrigger(0xdf0174) or the player's
// step end with variable field_constant +0x2f == field_constant +0x87), MoveShake .. MoveBGLayerAnime, the view
// matrices (Set3DMode in the oblique view, else the 2D ortho and its transposed matrix +0xdbd0), MoveFade,
// MoveEffect, PaletteExec, the oblique view's MoveOblique / MoveMapZoom / MoveMiniMap, the widget update,
// SyncScriptButton, then the touch UI (the system menu buttons' show / fade, the picked item -> App+0x2c / +0x30 key
// bits, the slide pad -> the d-pad bits) and +0xfbd0 counts.
void MoveMainProcess(Host &h, Field &f) {
    State &m = f.m;
    fieldchr::State::Ctl &t = f.s.ctl;
    h.Call(kCheckRangeEvent, {});
    h.Call(kMoveEvent, {});
    fieldtrig::MoveTrigger(f.trig);  // 0x3b4414..0x3b4514
    t.fc21 = 0;
    h.Call(kMoveChara, {});
    const int32_t old46c = t.e46c;
    t.e468 = Sub(t.e468, 1);
    t.e46c = Sub(old46c, 1);
    if (!(old46c <= 1)) t.fbd0 = 0;
    h.Call(kMoveMessage, {});
    h.Call(kMoveSentence, {});
    if (m.b5b1) {
        int32_t w20 = h.Call(kKeyTrigger, {0xdf0174});
        const int32_t want = f.s.fconst[0x87];
        if (h.Call(kIsPlayerMoveEnd, {}) & 1) {
            const int32_t v = h.Call(kGetReferenceVariable, {0, 0, f.s.fconst[0x2f]});
            w20 |= v == want ? 1 : 0;
        }
        m.b5b1 = static_cast<uint8_t>(~U(w20) & 1u);
    }
    h.Call(kMoveShake, {});
    h.Call(kMoveTimer, {});
    h.Call(kMoveScroll, {});
    h.Call(kMoveFar, {});
    h.Call(kMoveBGLayerAnime, {});
    h.Call(kPushMatrix, {});
    if (m.af0 == 1) {
        h.Call(kSet3DMode, {});
    } else {
        const uint32_t z = m.fdim[2];
        m.dbb8 = {z, z, z};
        h.Call(kSetMatrixMode, {1});
        h.Call(kLoadIdentity, {});
        const float w = F32(m.fdim[0]), hh = F32(m.fdim[1]);
        h.Call(kOrtho, {Bits(w * -0.5f), Bits(w * 0.5f), Bits(hh * 0.5f), Bits(hh * -0.5f), Bits(0.0f), Bits(1024.0f)});
        h.Call(kSetMatrixMode, {0});
        h.Call(kLoadIdentity, {});
        m.fc14[2] = 0;
        m.fc14[0] = U(Bits(w * 0.5f));
        m.fc14[1] = U(Bits(hh * 0.5f));
        m.dbd0[0] = U(h.Call(kCalcTransposeMatrix, {}));
        for (size_t i = 1; i < 16; ++i) m.dbd0[i] = U(h.Next());
    }
    h.Call(kPopMatrix, {});
    h.Call(kMoveFade, {});
    h.Call(kMoveEffect, {});
    h.Call(kPaletteExec, {});
    if (m.af0 == 1) {
        m.f8ac[(0xf8c4 - 0xf8ac) / 4] = f.s.c[static_cast<size_t>(m.view_chara)].at(0x14);
        h.Call(kMoveOblique, {});
        h.Call(kMoveMapZoom, {});
        h.Call(kMoveMiniMap, {});
    }
    h.Call(kWidgetUpdate, {});
    SyncScriptButton(h, f);

    // 0x3b4744: the touch UI.
    enum { kTouch, kCheck } at;
    if (h.Call(kCheckSyncEventActive, {}) & 1) {
        at = kTouch;
    } else if (ModeChangePending(f) || t.e46c > 0) {
        at = kTouch;
    } else if (t.fbd0 < 0x10) {
        at = kCheck;
    } else {
        at = kCheck;
        if (m.widget40 != 1) {
            // 0x3b4bac: the slide pad's direction.
            int32_t dir = h.Call(kCalcDir, {});
            const float power = F32(U(h.Next()));
            const int32_t ipad = h.Call(kIsIPad, {});
            const bool small = ((ipad | (t.config == 1 ? 1 : 0)) & 1) != 0;
            const float thr = small ? F32(0x3ba3d70au) : F32(0x3d4ccccdu);
            if (power >= thr) {
                uint32_t keys = 0, sub = 0;
                bool none = true;
                if (dir == 0) {
                    sub = 0;
                } else {
                    sub = U(h.Call(kCalcSubDir, {})) & ~U(dir);
                    switch (dir) {
                        case 1: keys = 0x20000; none = false; break;
                        case 2: keys = 0x80000; none = false; break;
                        case 4: keys = 0x10000; none = false; break;
                        case 8: keys = 0x40000; none = false; break;
                        default: break;
                    }
                }
                static constexpr uint32_t kSubKeys[8] = {0x20000, 0x80000, 0x20000, 0x10000,
                                                         0x20000, 0x20000, 0x20000, 0x40000};  // 0x79860
                const uint32_t k = sub - 1u;
                bool go = !none;
                if (k <= 7 && ((0x8bu >> k) & 1u)) {
                    keys |= kSubKeys[k];
                    go = true;
                }
                if (go) {
                    if (!((U(t.trig) | U(t.keys)) & keys) && !(h.Call(kKeyState, {static_cast<int32_t>(keys)}) & 1) &&
                        m.touch14)
                        m.app30 |= keys;
                    m.app2c |= keys;
                }
            }
        } else if (m.widget44 & 0x10000) {
            // 0x3b4c84: a script button by id.
            const int32_t id = m.widget44 & 0xffff;
            for (size_t i = 0; i < 8; ++i) {
                if (!m.btn_present[i] || m.btn_id[i] != id) continue;
                if (m.btn_push[i]) m.app30 |= 0x100020u;
                break;
            }
        } else if (m.widget44 == 3) {
            m.app30 |= 0x200000u;
        } else if (m.widget44 == 2) {
            m.app30 |= 0x400000u;
        } else if (m.widget44 == 1) {
            if (!IsScriptButtonSelectPushEnable(f) && m.touch14) {
                m.app2c |= 0x100020u;
                m.app30 |= 0x100020u;
            }
        }
    }
    if (at == kTouch) {
        // 0x3b4750: a tap goes to the field (Confirm); a drag off the slide pad drops the active item.
        if (m.touch10 && m.touch14) {
            m.app30 |= 0x100020u;
            m.touch14 = 0;
            if (m.widget_item == 0) {
                if (t.pad_a2) {
                    float size;
                    const float len = PadDistance(h, f, &size);
                    if (len >= size && m.menu_widget) {
                        h.Call(kResetActiveItem, {});
                        h.Call(kResetSelectState, {});
                        t.pad_a2 = 0;
                        t.pad_a4 = 0;
                        m.touch14 = 0;
                    }
                }
            }
        }
        m.fbf8 = 0;
    }
    // 0x3b4798: the system menu buttons.
    bool hide_f0 = true;  // 0x3b4a24 (else 0x3b4c74 shows it)
    if (h.Call(kCheckSyncEventActive, {}) & 1 || ModeChangePending(f)) {
        ResetSystemMenuButtonState(h, f, 0, 1);
        t.fbd0 = Add(t.fbd0, 1);
        return;
    }
    if (h.Call(kIsMovePlayerActive, {}) & 1) {
        if (h.Call(kIsMenuChangeEnabled, {}) & 1) {
            if (!m.b5b1 && t.fbd0 >= 0x10) {
                const int32_t old = m.fc10;
                m.fc10 = Sub(old, 1);
                if (old < 0) {
                    m.src.c = 1;
                    m.src.d = 1;
                }
            }
            if (!m.fc23 && m.chapter != 0xe) {
                if (!m.no_suspend) h.Call(kSaveSuspendData, {});
                m.fc23 = 1;
            }
        } else if (m.menu_widget) {
            if (m.widget_item == 1) h.Call(kResetSelectState, {});
            m.src.c = 0;
            m.src.d = 0;
            m.src.wb0 = 0;
            m.src.w74 = h.Call(kGetColor, {0xff, 0xff, 0xff, 0});
            m.btn_f0.c = 0;
            m.btn_f0.d = 0;
            m.btn_f0.wb0 = 0;
            m.btn_f0.w74 = h.Call(kGetColor, {0xff, 0xff, 0xff, 0});
            m.fc10 = 5;
        }
        if (!m.b5b1 && (h.Call(kIsSaveMenuEnabled, {}) & 1) && !m.no_suspend) {
            m.btn_f0.c = 1;
            m.btn_f0.d = 1;
            hide_f0 = false;
        }
    } else {
        const int32_t sync = h.Call(kCheckSyncEventActive, {});
        ResetSystemMenuButtonState(h, f, 0, (sync | (ModeChangePending(f) ? 1 : 0)) & 1);
    }
    if (hide_f0) {
        if (m.widget_item == 2) h.Call(kResetSelectState, {});
        HideButton(h, m.btn_f0);
    }
    if (m.src.c) FadeButton(h, m.src);  // 0x3b4a6c
    if (m.btn_f0.c) FadeButton(h, m.btn_f0);
    // 0x3b4b34: a touch on the slide pad makes it the active item.
    if (!m.fbf8 && m.widget_item == 0 && t.touch6) {
        bool reset = true;
        if (t.pad_a2) {
            float size;
            const float len = PadDistance(h, f, &size);
            if (len < size) {
                h.Call(kSetActiveItem, {});
                reset = false;
            }
        }
        if (reset) ResetSystemMenuState(h, f);
    }
    m.fbf8 = 1;
    t.fbd0 = Add(t.fbd0, 1);
}

// PARITY: VERIFIED FieldClass::ModeBattlePause @ 0x3b34cc..0x3b3adc (emu_tick op 5): battle_pause_init (0x40000) ->
// battle_pause_init2 with GameClass+0x169c8 = 1 and the encounter effect (+0xfb8c 3: 0x2d, 2: 0x2c) played; init2
// (the effect's SE 8 unless variable 5:1 > 1) -> battle_pause_fade, which runs the effect for +0xfb94 ticks ->
// battle_pause_to_battle (0x40004: the effect released, SetWipe(4, 3, 3), GameClass+0x17608 = 3, +0xdc14 = +0xdc10)
// -> battle_pause_main (0x40100) waits for GameClass::ModeCheck(4) to end -> battle_pause_end (0x41000):
// SetMapChange(3, +0xdc14, -1, 0, 0, 0, keep, no wipe) and trigger 8 "battle_end".
void ModeBattlePause(Host &h, Field &f) {
    State &m = f.m;
    fieldchr::State::Ctl &t = f.s.ctl;
    const int32_t mode = t.c18;
    const uint32_t k = U(Sub(mode, 0x40000));
    if (k <= 4) {
        switch (k) {
            case 0: {
                m.fb90 = 0;
                h.Sprintf(kFmtMode, {}, {Name(0x40000)});
                h.Sprintf(kFmtNext, {}, {Name(t.c20), "battle_pause_init2"});
                h.Sprintf(kFmtParam, {t.c28, t.c2c, 0}, {});
                t.c2c = 0;
                t.c20 = 0x40001;
                m.g169c8 = 1;
                if (m.fb90 >= m.fb94) return;
                int32_t id;
                if (m.fb8c == 3) id = 0x2d;
                else if (m.fb8c == 2) id = 0x2c;
                else return;
                if (!(h.Call(kEffectPlay, {6, id, -1}) & 1)) return;
                m.eff19 = 0;
                m.fba8 = 1;
                m.fbac = 0;
                m.fb94 = m.eff50;
                return;
            }
            case 1:
                if (m.fb90 < m.fb94) {
                    if (U(h.Call(kGetVariable, {5, 1})) <= 1) h.Call(kReserveSE2, {8});
                    SetNext(h, f, 0x40002, "battle_pause_fade");
                } else {
                    SetNext(h, f, 0x40004, "battle_pause_to_battle");
                }
                return;
            case 2: {
                h.Call(kEfcEventInit, {});
                m.fb90 = Add(m.fb90, 1);
                if (m.fba8 || m.fbac) {
                    m.eff128 = 1;
                    h.Call(kEfcExec, {});
                }
                if (m.fb90 >= m.fb94) SetNext(h, f, 0x40004, "battle_pause_to_battle");
                return;
            }
            case 3: return;
            default: {
                if (m.fba8 || m.fbac) {
                    h.Call(kGetEfcManager, {});
                    if (m.eff18) {
                        // The effect leaves the manager's list (node ids: 1 the effect).
                        auto &e = m.node[1];
                        if (m.mgr[1] == 1) m.mgr[1] = e[1];
                        if (m.mgr[0] == 1) m.mgr[0] = e[0];
                        const int32_t nx = e[1];
                        if (nx) {
                            if (nx == 4) m.mgr[1] = e[0];  // (node 4 is the manager: its +8)
                            else m.node[static_cast<size_t>(nx)][0] = e[0];
                        }
                        if (e[0]) {
                            if (e[0] == 4) m.mgr[2] = nx;  // (the manager's +0x10)
                            else m.node[static_cast<size_t>(e[0])][1] = nx;
                        }
                        h.Call(kEfcFinalize, {});
                        h.Call(kEfcInitialize, {});
                        e[1] = 0;
                        e[0] = m.mgr[2];
                        m.mgr[2] = 1;
                    }
                    m.fba8 = 0;
                    m.fbac = 0;
                }
                h.Call(kSetWipe, {4, 3, 3});
                m.g17608 = 3;
                m.dc14 = f.s.dc10;
                SetNext(h, f, 0x40100, "battle_pause_main");
                return;
            }
        }
    }
    if (mode == 0x40100) {
        if (h.Call(kModeCheck, {4}) & 1) return;
        SetNext(h, f, 0x41000, "battle_pause_end");
        return;
    }
    if (mode != 0x41000) return;
    SetMapChange(h, f, 3, m.dc14, -1, 0, 0, 0, 1, 0);
    fieldtrig::State &q = f.trig;
    if (q.count >= 0x20) {
        h.Sprintf(kFmtOverflow, {0}, {"battle_end"});
        return;
    }
    q.e[static_cast<size_t>(q.count)] = {8, 0};
    q.count = q.count + 1;
}

// PARITY: VERIFIED FieldClass::SetMapChange @ 0x3afde4..0x3aff88 (emu_tick op 6): logs, LoadMap's words +0xc50..+0xc64
// (keep & 1), the change wipe (unless GameClass::ModeCheck(3): SetWipe(3, 0, 3) with `wipe`, else ModeChange(3)) and
// the request 0x10000 + type.
void SetMapChange(Host &h, Field &f, int32_t type, int32_t map, int32_t layer, int32_t x, int32_t y, int32_t dir,
                  int32_t keep, int32_t wipe) {
    State &m = f.m;
    fieldchr::State::Ctl &t = f.s.ctl;
    h.Sprintf(kFmtMapChange, {type, map}, {});
    h.Sprintf(kFmtMapPos, {layer, x, y, dir}, {});
    const int32_t kp = keep & 1;
    h.Sprintf(kFmtMapKeep, {}, {kp ? kYes : kNo});
    struct Main final : fieldload::MapChangeHost {  // (Milestone 104: one body, game/field_load.cpp)
        Host &h;
        explicit Main(Host &host) : h(host) {}
        bool ModeCheck(int32_t mode) override { return (h.Call(kModeCheck, {mode}) & 1) != 0; }
        void ModeChange(int32_t mode) override { h.Call(kModeChange, {mode}); }
        void SetWipe(int32_t a, int32_t b, int32_t c) override { h.Call(kSetWipe, {a, b, c}); }
    } g(h);
    fieldload::MapChange c;
    fieldload::SetMapChange(g, c, type, map, layer, x, y, dir, kp != 0, (wipe & 1) != 0);
    m.c50 = {c.w[0], c.w[1], c.w[2], c.w[3], c.w[4]};
    m.c64 = c.w[5];
    const int32_t next = c.mode;
    h.Sprintf(kFmtMode, {}, {Name(t.c18)});
    h.Sprintf(kFmtNext, {}, {Name(t.c20), Name(next)});
    h.Sprintf(kFmtParam, {t.c28, t.c2c, 0}, {});
    t.c20 = next;
    t.c2c = c.param;
}

// PARITY: VERIFIED FieldClass::FieldSceneInit @ 0x3af8e4..0x3afba4 (emu_tick op 7): the system menu widget [+0xfbd8]
// with the slide pad [+0xfbe0] (0, 0, 640, 384; +8 = 1, +0xa0 = 1), the button [+0xfbf0] (system message 0x20; x
// 0x204 - width, w width + 16 when the text is wider than 0x54, else 0x1b4 / 0x60) and [+0xfbe8] (message 0x1bb at
// 0x21c), both hidden with +0xb0 = 200; +0xfbf8 = 1, +0xfc10 = 5, the script button widget [+0xfc00], the 8
// primitives [+0xdbb0] (in memory list 8), +0x40..+0x60 and +0xfbd0 cleared.
void FieldSceneInit(Host &h, Field &f) {
    State &m = f.m;
    h.Call(kNew, {0x50});
    h.Call(kWidgetCtor, {});
    m.menu_widget = true;
    h.Call(kWidgetInitialize, {});
    h.Call(kNew, {0xc0});
    h.Call(kSlidePadCtor, {0, 0, 0x280, 0x180});
    m.pad08 = 1;
    m.pad_a0 = 1;
    h.Call(kAddItem, {1});
    h.Call(kGetSystemMessage, {0x20});
    const int32_t w = h.Call(kGetStringWidth, {0x20});
    h.Call(kNew, {0xc0});
    h.Call(kGetSystemMessage, {0x20});
    const bool wide = w > 0x54;
    h.Call(kButtonCtor, {3, 3, -1, 0x20, wide ? Sub(0x204, w) : 0x1b4, 6, wide ? Add(w, 0x10) : 0x60, 0x28});
    m.btn_f0.c = 0;
    m.btn_f0.d = 0;
    m.btn_f0.wb0 = 0xc8;
    h.Call(kAddItem, {2});
    h.Call(kNew, {0xc0});
    h.Call(kGetSystemMessage, {0x1bb});
    h.Call(kButtonCtor, {3, 2, -1, 0x1bb, 0x21c, 6, 0x60, 0x28});
    m.src.c = 0;
    m.src.d = 0;
    m.src.wb0 = 0xc8;
    h.Call(kAddItem, {3});
    m.fc10 = 5;
    m.fbf8 = 1;
    h.Call(kNew, {0x50});
    h.Call(kWidgetCtor, {});
    h.Call(kWidgetInitialize, {});
    h.Call(kSetMemoryListType, {8});
    h.Call(kMalloc, {0x300});
    for (int32_t i = 0; i < 8; ++i) h.Call(kPrimitiveInit, {i, 4, 1, 0xccc});
    m.f40[8] = 0;
    f.s.ctl.fbd0 = 0;
    for (size_t i = 0; i < 8; ++i) m.f40[i] = 0;
    h.Call(kResetMemoryListType, {});
}

// PARITY: VERIFIED GameClass::LoadStoryGameData @ 0x3dfa2c..0x3dfc50 (emu_tick op 8): loads "mpkh%d.dat" (the
// scenario), InitMapDataInfo, frees it, BufferControl::Init, ReadStoryMessageData; then OfSelect / OfLoad, clears
// local flag 0 of groups 0..5 (SetFlag(1, 0, false) with +0xe474 = g), restores +0xe474, +0x19fe8 = the scenario and
// +0xe470 = +0xe474 = the scenario's group. False when the file or the messages do not load.
bool LoadStoryGameData(Host &h, Story &g) {
    if (!(h.Call(kLoadFile, {g.chapter}) & 1)) return false;
    h.Call(kInitMapDataInfo, {0});
    h.Call(kBytearrayFree, {});
    h.Call(kBufferInit, {});
    if (!(h.Call(kReadStoryMessageData, {}) & 1)) return false;
    h.Call(kOfSelect, {});
    h.Call(kOfLoad, {});
    const int32_t saved = g.e474;
    for (int32_t i = 0; i < 6; ++i) {
        g.e474 = i;
        h.Call(kSetFlagGroup, {1, 0, 0, g.e474});
    }
    g.e474 = saved;
    const int32_t c = g.chapter;
    g.g19fe8 = c;
    g.e470 = g.groups[c];
    g.e474 = g.groups[c];
    return true;
}

}  // namespace ffd::game::fieldmode
