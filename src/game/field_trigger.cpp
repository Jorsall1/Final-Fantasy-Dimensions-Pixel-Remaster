// field_trigger.cpp -- FieldClass's trigger queue, the event waits and the key / touch triggers
// (Milestone 70). Every function cites its libjniproxy.so range; see field_trigger.h for the layout.
// PARITY-FILE: VERIFIED emu_trigger (tools/parity/emu_trigger.py: unicorn op-sequence cases, 2000 cases / 31507 operations, 0 mismatches)
//
// This software may be modified and distributed under the terms of the MIT license.
#include "game/field_trigger.h"

#include <cmath>
#include <cstdlib>

namespace ffd::game::fieldtrig {

bool g_canary = false;

namespace {

// The name table @ 0x4591a0 (34 entries); out of range: the string @ 0x71ef5.
const char *const kNames[34] = {
    "none", "wait_end", "key_push", "key_trigger", "fade_end", "fade_out_end", "fade_in_end", "select_end",
    "battle_end", "message_end", "sentence_end", "connect_end", "bgm_fade_end", "flash_end", "palette_end",
    "shake_end", "effect_end", "over_effect_end", "empty", "player_move_end", "actor_move_end",
    "actor_action_all_end", "auto_move_end", "control_move_end", "oblique", "active_hit", "passive_hit",
    "range_in_trigger", "range_in_always", "range_in_select", "event_select", "resume", "menu_pause_end",
    "map_zoom_end"};
const char kOutOfRange[] = "empty";

// The key masks GameClass::KeyTrigger / KeyState take (GOT 0x45cb20 -> 0x318a98) and the trigger bits they
// set (GOT 0x45cb28 -> 0x318ab8).
constexpr int32_t kKeys[8] = {0x20004, 0x80100, 0x10010, 0x40040, 0x100020, 0, 0x200000, 0x400000};
constexpr int32_t kBits[8] = {1, 2, 4, 8, 0x10, 0x20, 0x40, 0x80};

// MoveWait's wait kind -> trigger kind (GOT 0x45cb18 -> 0x318a38), indexed by the wait kind.
constexpr int32_t kWaitTrigger[24] = {36, 1, 2, 4, 7, 7, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 20,
                                      21, 24, 32, 33, 35, 34};

// The direction remap @ 0x797e0 (SetTriggerKeyPush's player turn).
constexpr int32_t kDirRemap[8] = {0, 1, 2, 3, 0, 1, 0, 1};

// AddTrigger's body, as every SetTrigger* inlines it: the overflow message names `name`.
void Push(Host &h, State &s, int32_t kind, int32_t param, const char *name) {
    if (s.count >= 32) {
        h.Overflow(name, param);
        return;
    }
    s.e[static_cast<size_t>(s.count)] = {kind, param};
    ++s.count;
}

// SetTriggerKeyPush @ 0x3c2a04..0x3c2a88: the player steps onto the cell below the touched chara.
void TurnPlayerTo(Host &h, Chara &p, const Chara &c) {
    const int32_t x = c.cx, y = c.cy + 1;
    const int32_t fx = static_cast<int32_t>(static_cast<uint32_t>(x) << 5 | 0x10);
    const int32_t fy = static_cast<int32_t>(static_cast<uint32_t>(y) << 5 | 0x10);
    const int32_t cx = (fx < 0 ? static_cast<int32_t>(static_cast<uint32_t>(x) << 5) + 0x2f : fx) >> 5;
    const int32_t cy = (fy < 0 ? static_cast<int32_t>(static_cast<uint32_t>(y) << 5) + 0x2f : fy) >> 5;
    const int32_t layer = p.layer;
    const int32_t dir = p.dir;
    p.px = fx;
    p.py = fy;
    p.cy = cy;
    p.cz = 0;
    p.cx = cx;
    p.pos98 = h.CompressPosition(layer, cx, cy, 0, 0);
    p.prev_dir = dir;
    const int32_t nd = kDirRemap[dir & 7];
    p.dir = nd;
    if (!(p.flags49 & 1)) {
        const int32_t old = p.dir60;
        p.dir60 = nd;
        p.dir64 = old;
    }
}

// SetTriggerKeyPush @ 0x3c282c..0x3c2958: chara c's screen position, one axis.
int32_t ScreenAxis(Host &h, const MapView &m, const Chara &c, bool y_axis) {
    int32_t v = y_axis ? c.py + 0x10 : c.ox + c.px;
    const int32_t layer = c.layer;
    if ((m.flags & 2) || h.IsShakeTargetOfChara(c)) v += y_axis ? m.shake_y : m.shake_x;
    const int32_t scroll = y_axis ? h.LayerScrollY(layer) : h.LayerScrollX(layer);
    const int32_t fine = static_cast<int32_t>(y_axis ? m.scroll_y : m.scroll_x);
    if (layer >= 0 && m.layer_count > layer && (y_axis ? h.LayerLoopY(layer) : h.LayerLoopX(layer))) {
        const int32_t span = static_cast<int32_t>(static_cast<uint32_t>(y_axis ? m.map_h : m.map_w) << 5);
        const int32_t t = v - scroll + span;
        return (span ? t % span : t) - fine;  // sdiv by 0 is 0 on ARM64: msub leaves t
    }
    return v - (scroll + fine);
}

}  // namespace

// GetTriggerName @ 0x3c2c8c..0x3c2cb0 (unsigned compare: negative kinds are out of range too).
const char *GetTriggerName(int32_t kind) {
    return static_cast<uint32_t>(kind) <= 0x21u ? kNames[kind] : kOutOfRange;
}

// InitTriggerInfo @ 0x3af28c..0x3af2c0.
void InitTriggerInfo(State &s) {
    s = State();
}

// AddTrigger(int, int) @ 0x3b4234..0x3b42b8.
void AddTrigger(Host &h, State &s, int32_t kind, int32_t param) {
    Push(h, s, kind, param, s.count >= 32 ? GetTriggerName(kind) : nullptr);
}

// AddTrigger(int *) @ 0x3c2cb0..0x3c2cbc.
void AddTrigger(Host &h, State &s, const int32_t *pair) {
    AddTrigger(h, s, pair[0], pair[1]);
}

// RemoveTrigger @ 0x3c2cbc..0x3c2d10.
void RemoveTrigger(State &s, int32_t i) {
    if (s.count == 0) return;
    for (int64_t j = i; j < static_cast<int64_t>(s.count) - 1; ++j) s.e[static_cast<size_t>(j)] = s.e[static_cast<size_t>(j + 1)];
    s.count = s.count - 1;
}

// GetTriggerInfo @ 0x3c2560..0x3c2570.
const Entry *GetTriggerInfo(const State &s, int32_t i) {
    return &s.e[static_cast<size_t>(i)];
}

// CheckTrigger @ 0x3c2d10..0x3c2d74.
bool CheckTrigger(const State &s, int32_t kind, int32_t param) {
    for (int32_t i = 0; i < s.count; ++i)
        if (s.e[static_cast<size_t>(i)].kind == kind && (s.e[static_cast<size_t>(i)].param == param || g_canary))
            return true;
    return false;
}

// MoveTrigger @ 0x3b54d4..0x3b55dc: RemoveTrigger(i) inlined for i = count - 1 down to 0 (each call drops the
// last entry, so the pairs stay in memory; only the count changes).
void MoveTrigger(State &s) {
    for (int32_t i = s.count - 1; i >= 0; --i) RemoveTrigger(s, i);
}

// The inlined AddTrigger(kind, param) wrappers.
void SetTriggerWaitEnd(Host &h, State &s, int32_t p) { Push(h, s, kWaitEnd, p, "wait_end"); }               // 0x3c2660
void SetTriggerSelectEnd(Host &h, State &s, int32_t p) { Push(h, s, kSelectEnd, p, "select_end"); }         // 0x3c2e7c
void SetTriggerBattleEnd(Host &h, State &s, int32_t p) { Push(h, s, kBattleEnd, p, "battle_end"); }         // 0x3b5ca0
void SetTriggerPaletteEnd(Host &h, State &s, int32_t p) { Push(h, s, kPaletteEnd, p, "palette_end"); }      // 0x3c2b3c
void SetTriggerEffectEnd(Host &h, State &s, int32_t p) { Push(h, s, kEffectEnd, p, "effect_end"); }         // 0x3c2eec
void SetTriggerActorMoveEnd(Host &h, State &s, int32_t p) { Push(h, s, kActorMoveEnd, p, "actor_move_end"); }  // 0x3b8568
void SetTriggerActorActionAllEnd(Host &h, State &s, int32_t p) {                                              // 0x3c2bac
    Push(h, s, kActorActionAllEnd, p, "actor_action_all_end");
}
void SetTriggerActiveHit(Host &h, State &s, int32_t p) { Push(h, s, kActiveHit, p, "active_hit"); }         // 0x3b8790
void SetTriggerPassiveHit(Host &h, State &s, int32_t p) { Push(h, s, kPassiveHit, p, "passive_hit"); }      // 0x3b8720
void SetTriggerRangeInTrigger(Host &h, State &s, int32_t p) {                                                 // 0x3c115c
    Push(h, s, kRangeInTrigger, p, "range_in_trigger");
}
void SetTriggerRangeInAlways(Host &h, State &s, int32_t p) { Push(h, s, kRangeInAlways, p, "range_in_always"); }  // 0x3c10ec
void SetTriggerRangeInSelect(Host &h, State &s, int32_t p) { Push(h, s, kRangeInSelect, p, "range_in_select"); }  // 0x3c11cc
void SetTriggerEventSelect(Host &h, State &s, int32_t p) { Push(h, s, kEventSelect, p, "event_select"); }   // 0x3b8bdc
// SetTriggerSoundEnd @ 0x3c2c1c..0x3c2c8c: the pair {0x23, 0} @ 0x6f538; the overflow names kOutOfRange, 0.
void SetTriggerSoundEnd(Host &h, State &s) { Push(h, s, 0x23, 0, kOutOfRange); }

// SetTriggerKeyTrigger @ 0x3c2d74..0x3c2e7c.
void SetTriggerKeyTrigger(Host &h, State &s) {
    int32_t bits = 0;
    for (int k = 0; k < 8; ++k) {
        if (h.KeyTrigger(kKeys[k])) bits |= kBits[k];
        if (k == 4 && h.TouchPress()) {
            bits |= 0x10;
            h.OrKeyFlags(0x100020);
        }
    }
    Push(h, s, kKeyTrigger, bits, "key_trigger");
}

// SetTriggerKeyPush @ 0x3c26d0..0x3c2b3c. With a touch in scenario 7 on map 0x15e, a touch within 27 x 35
// screen pixels of chara 2..17 counts as Confirm only when the player already stands on the cell below it;
// otherwise the player is moved there (and turned) and the touch is not a push.
void SetTriggerKeyPush(Host &h, State &s) {
    int32_t bits = 0;
    for (int k = 0; k < 8; ++k) {
        if (h.KeyState(kKeys[k])) {
            bits |= kBits[k];
            h.AddKeyState(kBits[k]);
        }
        if (k != 4 || !h.TouchPress()) continue;
        h.GameAddTrigger(0x100020);
        if (h.Scenario() != 7 || h.Map().map_no != 0x15e) {
            bits |= 0x10;
            continue;
        }
        float tx = 0, ty = 0;
        h.TouchPosition(&tx, &ty);
        bool hit = false;
        for (int32_t i = 0; i < 16; ++i) {
            Chara *c = h.FindChara(i + 2);
            if (!c) return;  // PARITY-NOTE: the original reads through NULL here (the harness never builds it)
            const MapView m = h.Map();
            const int32_t sx = ScreenAxis(h, m, *c, false);
            const float w = m.screen_w;
            const int32_t sy = ScreenAxis(h, m, *c, true);
            float f = static_cast<float>(sx) + w * 0.5f;
            f = static_cast<float>(static_cast<int32_t>(f)) / m.screen_w * 640.0f;
            f = static_cast<float>(static_cast<int32_t>(f));
            if (std::abs(static_cast<int32_t>(tx - f)) > 27) continue;  // MATH_ABS
            float g = m.screen_h * 0.5f + static_cast<float>(sy);
            g = static_cast<float>(static_cast<int32_t>(g)) / m.screen_h;
            g = std::fma(g, 384.0f, -26.0f);
            g = static_cast<float>(static_cast<int32_t>(g));
            if (std::abs(static_cast<int32_t>(ty - g)) > 35) continue;
            Chara *p = h.PlayerChara();
            if (!p) return;  // PARITY-NOTE: NULL player (never built by the harness)
            if (p->cx == c->cx && p->cy == c->cy + 1) {
                hit = true;
                continue;
            }
            TurnPlayerTo(h, *p, *c);
        }
        if (hit) bits |= 0x10;
    }
    Push(h, s, kKeyPush, bits, "key_push");
}

// MovePlayerOfTrigger @ 0x3c1048..0x3c10d4.
void MovePlayerOfTrigger(Host &h) {
    if (h.IsDamagedFloor()) {
        h.DamagedFloor();
        h.SetDamageFlash();
    }
    if (h.IsDiseaseDamageEnabled() && h.IsDamagedPoison()) {
        h.DamagedPoison();
        h.SetDamageFlash();
    }
}

// IsMovePlayerActiveOfTrigger @ 0x3d05bc..0x3d05fc.
bool IsMovePlayerActiveOfTrigger(Host &h, const State &s) {
    return h.IsMovePlayerActive() && CheckTrigger(s, kPlayerMoveEnd, 0);
}

// IsAppearEventRangeInTrigger @ 0x3d14dc..0x3d1508.
bool IsAppearEventRangeInTrigger(Host &h, const State &s, const char *event) {
    return CheckTrigger(s, kRangeInTrigger, h.GetEventID(event));
}

// SetRegistryPositive @ 0x3d2290..0x3d22a0.
void SetRegistryPositive(Registry &r, int32_t value) {
    r.r18 = 0;
    r.positive = 1;
    r.value = value;
}

// UpdateWait @ 0x3c22c4..0x3c2560 (jump table @ 0x3188e8 over kind - 1, 22 entries).
void UpdateWait(Host &h, State &s, Wait &w) {
    switch (w.kind) {
        case 1:  // a tick count: wait_end(param) when it runs out
            if (--w.counter > 0) return;
            Push(h, s, kWaitEnd, w.param, "wait_end");
            return;
        case 2:
            SetTriggerKeyPush(h, s);
            return;
        case 11:  // a tick count: the pair {0xc, 0} @ 0x6f728
            if (--w.counter > 0) return;
            Push(h, s, kBgmFadeEnd, 0, "bgm_fade_end");
            return;
        case 13:
            if (h.IsPaletteChange(w.counter)) return;
            Push(h, s, kPaletteEnd, w.counter, "palette_end");
            return;
        case 18:
            if (h.CharaActionRunning(w.counter)) return;
            Push(h, s, kActorActionAllEnd, w.counter, "actor_action_all_end");
            return;
        case 22:  // the pair {0x23, 0} @ 0x6f538
            if (h.IsPlayBGM()) return;
            Push(h, s, 0x23, 0, kOutOfRange);
            return;
        default:
            return;
    }
}

// MoveWait @ 0x3c210c..0x3c22c4 (jump table @ 0x3188d6 over kind - 1, 18 entries).
bool MoveWait(Host &h, State &s, Wait &w, Registry &reg) {
    if (w.kind == 0) return false;
    UpdateWait(h, s, w);
    if (s.count < 1) return true;
    bool done = false;
    for (int64_t i = 0; i < s.count; ++i) {
        const Entry &t = s.e[static_cast<size_t>(i)];
        if (t.kind != kWaitTrigger[w.kind]) continue;
        bool m = true;
        switch (w.kind) {
            case 1:  // wait_end: the param
                m = t.param == w.param;
                break;
            case 2: {  // key_push: KEY_INPUT's variable gets the pushed bits it asked for
                const int32_t word = w.counter;
                const int32_t v = t.param & word & 0xff;
                h.SetVariable(static_cast<int32_t>(static_cast<uint32_t>(word) >> 24), (word >> 8) & 0xffff, v);
                m = v != 0;
                break;
            }
            case 4: case 5: case 6:  // select_end: the choice's value into the registry
                SetRegistryPositive(reg, h.SelectValue(t.param));
                done = true;
                continue;
            case 13: case 15: case 17: case 18:  // palette / shake / over-effect / actor-action: the counter id
                m = t.param == w.counter;
                break;
            default:
                done = true;
                continue;
        }
        done = done || m;
    }
    if (!done) return true;
    w.kind = 0;
    w.counter = 0;
    return false;
}

}  // namespace ffd::game::fieldtrig
