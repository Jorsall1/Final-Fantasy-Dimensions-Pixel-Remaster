// field_player.cpp -- FieldClass's player tick and its predicates (Milestone 79); see field_player.h for the address
// list.
// PARITY-FILE: VERIFIED emu_charact (tools/parity/emu_charact.py ops 100..120: unicorn op-sequence cases)
//
// This software may be modified and distributed under the terms of the MIT license.
#include "game/field_player.h"

#include <climits>

#include "game/field_charact.h"
#include "game/field_chartick.h"

namespace ffd::game::fieldchr {

bool g_player_canary = false;

namespace {

// s_AttributeEffectToFlags @ 0x318954 (19 entries; the attribute bytes index it unchecked).
constexpr int32_t kEffectFlags[19] = {0, 1, 2, 8, 4, 64, 128, 16, 32, 1280, 256, 512, 0, 0, 1024, 0, 2048, 4096, 8192};

constexpr const char *kFmtMode = "SetNextMode() mode=%s";              // 0x7233a
constexpr const char *kFmtNext = " next-mode=%s->%s";                  // 0x71581
constexpr const char *kFmtParam = " param=%d next-param=%d->%d\n";     // 0x716ac

int32_t Add(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) + static_cast<uint32_t>(b)); }
int32_t Sub(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) - static_cast<uint32_t>(b)); }
int32_t Mul(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) * static_cast<uint32_t>(b)); }
int32_t Max(int32_t a, int32_t b) { return a > b ? a : b; }  // MATH_MAX
int32_t Min(int32_t a, int32_t b) { return a < b ? a : b; }  // MATH_MIN
// AArch64 sdiv (x / 0 = 0, INT_MIN / -1 = INT_MIN).
int32_t Sdiv(int32_t a, int32_t b) {
    if (b == 0) return 0;
    if (a == INT_MIN && b == -1) return INT_MIN;
    return a / b;
}
uint32_t U(int32_t v) { return static_cast<uint32_t>(v); }

Chara &C(State &s, int32_t k) { return s.c[static_cast<size_t>(k)]; }
const Chara &C(const State &s, int32_t k) { return s.c[static_cast<size_t>(k)]; }

// The HP step both damage loops end with: HP - d, kept >= 1 unless the condition has 0x80 (then >= 0), <= max HP;
// HP >= 1 clears 0x80 (and, with 0x40, the bits 0xffffdf42 keeps).
void StepDamage(PlayerHost &h, int32_t m, int32_t d) {
    const uint32_t cond = U(h.MemberWord(m, kMemberCond));
    if (cond & 0x40) return;
    const int32_t floor = static_cast<int32_t>(1u & ~(cond >> 7));
    const int32_t hp = Min(Max(Sub(h.MemberWord(m, kMemberHp), d), floor), h.MemberWord(m, kMemberMaxHp));
    h.SetMemberWord(m, kMemberHp, hp);
    const uint32_t c2 = U(h.MemberWord(m, kMemberCond));
    if (hp < 1 || !(c2 & 0x80)) return;
    h.SetMemberWord(m, kMemberCond, static_cast<int32_t>(c2 & 0xffffff7fu));
    if (c2 & 0x40) h.SetMemberWord(m, kMemberCond, static_cast<int32_t>(c2 & 0xffffdf42u));
}

}  // namespace

// PARITY: VERIFIED GameClass::KeyTrigger @ 0x3dd0b8..0x3dd0d0 (emu_charact op 104)
bool KeyTrigger(const State &s, int32_t mask) { return (s.ctl.trig & mask) != 0; }

// PARITY: VERIFIED FieldClass::GetModeName @ 0x3b2408..0x3b276c (emu_charact op 100: the field mode's debug name;
// 0 "none", any other unnamed value "empty")
const char *GetModeName(int32_t mode) {
    switch (mode) {
        case 0x0: return "none";
        case 0x10000: return "init_select";
        case 0x10001: return "init_load";
        case 0x10002: return "init_continue";
        case 0x10003: return "init_reload";
        case 0x20000: return "main_main";
        case 0x20100: return "main_wait";
        case 0x20101: return "main_select";
        case 0x20102: return "main_item_select";
        case 0x21000: return "main_end";
        case 0x30000: return "menu_pause_select";
        case 0x30001: return "menu_pause_edit";
        case 0x30002: return "menu_pause_shop";
        case 0x30003: return "menu_pause_name_input";
        case 0x30004: return "menu_pause_help";
        case 0x30005: return "menu_pause_save";
        case 0x30006: return "menu_pause_clear";
        case 0x30100: return "menu_pause_main";
        case 0x31000: return "menu_pause_end";
        case 0x40000: return "battle_pause_init";
        case 0x40001: return "battle_pause_init2";
        case 0x40002: return "battle_pause_fade";
        case 0x40004: return "battle_pause_to_battle";
        case 0x40100: return "battle_pause_main";
        case 0x41000: return "battle_pause_end";
        case 0x50000: return "connect_pause_init";
        case 0x50001: return "connect_pause_main";
        case 0x51000: return "connect_pause_end";
        case 0x60000: return "scene_pause_sound";
        case 0x60001: return "scene_pause_message";
        case 0x60100: return "scene_pause_main";
        case 0x61000: return "scene_pause_end";
        case 0x100000: return "end_to_title";
        case 0x100001: return "end_to_web";
        case 0x100002: return "end_to_inherit";
        case 0x100003: return "end_to_inherit_to_title";
        case 0x101000: return "end_end";
        default: return "empty";
    }
}

// PARITY: VERIFIED FieldClass::SetNextMode(int) @ 0x3b1a84..0x3b1b3c (emu_charact op 101): the three log lines, then
// the next mode +0xc20 = mode and its param +0xc2c = 0.
void SetNextMode(PlayerHost &h, State &s, int32_t mode) {
    State::Ctl &t = s.ctl;
    h.SprintfStr(kFmtMode, GetModeName(t.c18), nullptr);
    h.SprintfStr(kFmtNext, GetModeName(t.c20), GetModeName(mode));
    const int32_t v[3] = {t.c28, t.c2c, 0};
    h.SprintfN(kFmtParam, v, 3);
    t.c20 = mode;
    t.c2c = 0;
}

// PARITY: VERIFIED FieldClass::SetNextMode(int, int) @ 0x3b276c..0x3b2828 (emu_charact op 102)
void SetNextMode(PlayerHost &h, State &s, int32_t mode, int32_t param) {
    State::Ctl &t = s.ctl;
    h.SprintfStr(kFmtMode, GetModeName(t.c18), nullptr);
    h.SprintfStr(kFmtNext, GetModeName(t.c20), GetModeName(mode));
    const int32_t v[3] = {t.c28, t.c2c, param};
    h.SprintfN(kFmtParam, v, 3);
    t.c20 = mode;
    t.c2c = param;
}

// PARITY: VERIFIED FieldClass::IsUpdateMode @ 0x3b2854..0x3b2868 (emu_charact op 103): a mode request is pending.
bool IsUpdateMode(const State &s) { return s.ctl.c18 != s.ctl.c20; }

// PARITY: GLUE-ADAPTER the table's entry (callers index it with a map's attribute byte, 0..18)
int32_t AttributeEffectToFlags(int32_t i) { return i >= 0 && i < 19 ? kEffectFlags[i] : 0; }

// PARITY: VERIFIED FieldClass::IsAttributeEffect @ 0x3b8914..0x3b8920 (emu_charact op 109)
bool IsAttributeEffect(int32_t attr, int32_t mask) { return (mask & attr) != 0; }

// PARITY: VERIFIED FieldClass::GetFloorAttributeOfChara @ 0x3bbfd8..0x3bc0c4 (emu_charact op 110): the flags of the
// chara's cell (the layer's attribute effect, else the chip's own; 1 off the map).
int32_t GetFloorAttributeOfChara(Host &h, const State &s, int32_t k) {
    const Chara &c = C(s, k);
    const Map &m = s.map;
    const int32_t layer = c.at(kLayer), x = c.at(kCx), y = c.at(kCy);
    int32_t f = 1;
    uint16_t chip = 0;
    if (layer >= 0 && x >= 0 && m.layer_count > layer && y >= 0 && m.width > x && m.height > y) {
        const Layer &l = m.layers[static_cast<size_t>(layer)];
        const int32_t idx = Add(Mul(m.width, y), x);
        f = l.has_attr ? kEffectFlags[l.attr[idx]] : 0;
        chip = l.has_chips ? l.chips[idx] : 0;
    }
    const int32_t own = h.ChipAttr(chip).flags;
    return f == 0 ? own : f;
}

// PARITY: VERIFIED FieldClass::IsMenuChangeEnabled @ 0x3d0688..0x3d06ac (emu_charact op 105): GameClass+0x3447c bit 0.
bool IsMenuChangeEnabled(PlayerHost &h) { return (h.MenuChangeWord() & 1) != 0; }

// PARITY: VERIFIED FieldClass::IsSaveEnabled @ 0x3cfbfc..0x3cfce0 (emu_charact op 106): the save common event
// (field_constant word +0xc | byte +0x1d) run at once (GetResultCommonEvent's body inlined) answers 1.
bool IsSaveEnabled(PlayerHost &h, const State &s) {
    const int32_t id = GetBuffToWord(s.fconst, 0xc) | s.fconst[0x1d];
    return h.GetResultCommonEvent(id) == 1;
}

// PARITY: VERIFIED FieldClass::IsSaveMenuEnabled @ 0x3d05fc..0x3d0624 (emu_charact op 107): not on a map whose
// bytes +0xdc36 and +0xdc31 are both set, then IsSaveEnabled.
bool IsSaveMenuEnabled(PlayerHost &h, const State &s) {
    if (s.dc36 != 0 && s.dc31 != 0) return false;
    return IsSaveEnabled(h, s);
}

// PARITY: VERIFIED FieldClass::IsDiseaseDamageEnabled @ 0x3cfd8c..0x3cfe70 (emu_charact op 108): the disease common
// event (field_constant word +0xc | byte +0x21) answers 1.
bool IsDiseaseDamageEnabled(PlayerHost &h, const State &s) {
    const int32_t id = GetBuffToWord(s.fconst, 0xc) | s.fconst[0x21];
    return h.GetResultCommonEvent(id) == 1;
}

// PARITY: VERIFIED FieldClass::IsDamagedFloor @ 0x3d0024..0x3d01ac (emu_charact op 111): a solid player (flag 0x40)
// on a floor with attribute effect 0x10, and a party slot 0..7 whose member is not 0x20c0 (ldrh: the low half).
bool IsDamagedFloor(PlayerHost &h, const State &s) {
    const int32_t p = s.player;
    if (!IsCharaFlags(C(s, p), 0x40)) return false;
    if (!IsAttributeEffect(GetFloorAttributeOfChara(h, s, p), 0x10)) return false;
    for (int32_t i = 0; i < 8; ++i) {
        const int32_t m = h.PartyMember(i);
        if (m >= 0 && (U(h.MemberWord(m, kMemberCond)) & 0xffffu & 0x20c0u) == 0) return true;
    }
    return false;
}

// PARITY: VERIFIED FieldClass::DamagedFloor @ 0x3d0330..0x3d0438 (emu_charact op 112): every member not 0x20c0 loses
// HP / field_constant +0x84 (at least 1; SE 12 through ReserveSE2).
void DamagedFloor(PlayerHost &h, const State &s) {
    for (int32_t i = 0; i < 8; ++i) {
        const int32_t m = h.PartyMember(i);
        if (m < 0) continue;
        if (U(h.MemberWord(m, kMemberCond)) & 0xffffu & 0x20c0u) continue;
        h.ReserveSE2(0xc);
        const int32_t d = Max(Sdiv(h.MemberWord(m, kMemberHp), s.fconst[g_player_canary ? 0x83 : 0x84]), 1);
        StepDamage(h, m, d);
    }
}

// PARITY: VERIFIED FieldClass::IsDamagedPoison @ 0x3cfe70..0x3d0014 (emu_charact op 113): the step variable
// (global variable field_constant +0x2f) is a positive multiple of field_constant +0x85 (sdiv / msub; >= the byte)
// and a party slot 0..7 holds a poisoned member (condition & 0xc1 == 1).
bool IsDamagedPoison(PlayerHost &h, const State &s) {
    const int32_t v = h.GlobalVariable(s.fconst[0x2f]);
    const int32_t n = s.fconst[0x85];
    if (v < n) return false;
    if (Sub(v, Mul(Sdiv(v, n), n)) != 0) return false;
    for (int32_t i = 0; i < 8; ++i) {
        const int32_t m = h.PartyMember(i);
        if (m >= 0 && (U(h.MemberWord(m, kMemberCond)) & 0xc1u) == 1) return true;
    }
    return false;
}

// PARITY: VERIFIED FieldClass::DamagedPoison @ 0x3d01ac..0x3d02b8 (emu_charact op 114): every poisoned member loses
// max HP / field_constant +0x83 (at least 1; SE 12 through ReserveSE).
void DamagedPoison(PlayerHost &h, const State &s) {
    for (int32_t i = 0; i < 8; ++i) {
        const int32_t m = h.PartyMember(i);
        if (m < 0) continue;
        if ((U(h.MemberWord(m, kMemberCond)) & 0xc1u) != 1) continue;
        h.ReserveSE(0xc);
        const int32_t d = Max(Sdiv(h.MemberWord(m, kMemberMaxHp), s.fconst[0x83]), 1);
        StepDamage(h, m, d);
    }
}

// PARITY: VERIFIED FieldClass::IsMovePlayerActive @ 0x3d0444..0x3d051c (emu_charact op 115): the player is not
// walking or in an event, no synchronous event is running (CheckSyncEventActive's loop inlined) and no mode request
// is pending.
bool IsMovePlayerActive(PlayerHost &h, const State &s) {
    const int32_t p = s.player;
    if (IsCharaActionActive(s, p) || IsCharaStateEvent(C(s, p))) return false;
    const fieldev::State &ev = h.Events();
    if (Add(fieldev::GetCommonEventCount(ev), ev.map_count) >= 1) {
        for (int64_t i = 0;;) {
            if (ev.counts[static_cast<size_t>(i)] >= 1) {
                const fieldev::Info &in = ev.stacks[static_cast<size_t>(i)][0];
                if (in.parallel == 0 && in.active == 1) return false;
            }
            ++i;
            if (i >= static_cast<int64_t>(ev.map_count) + fieldev::GetCommonEventCount(ev)) break;
        }
    }
    return !IsUpdateMode(s);
}

// PARITY: VERIFIED FieldClass::MovePlayer @ 0x3b4eb8..0x3b5090 (emu_charact op 116): on a step's end the floor and
// poison damage (each sets the damage flash); then, with the player waiting (action 1), confirm selects
// (SelectedEvent), key 0x200000 requests the save menu (0x30005, logged as SetNextMode does, param 0) and key
// 0x400000 the main menu (SetNextMode(0x30000)).
void MovePlayer(PlayerHost &h, State &s) {
    if (!IsMovePlayerActive(h, s)) return;
    if (fieldtrig::CheckTrigger(h.Triggers(), fieldtrig::kPlayerMoveEnd, 0)) {  // IsPlayerMoveEnd
        if (IsDamagedFloor(h, s)) {
            DamagedFloor(h, s);
            h.SetDamageFlash();
        }
        if (IsDiseaseDamageEnabled(h, s) && IsDamagedPoison(h, s)) {
            DamagedPoison(h, s);
            h.SetDamageFlash();
        }
    }
    const int32_t p = s.player;
    if (C(s, p).at(kAction) != 1) return;
    if (KeyTrigger(s, 0x100020)) {
        SelectedEvent(h, s, p);
        return;
    }
    if (KeyTrigger(s, 0x200000)) {
        if (!IsSaveMenuEnabled(h, s)) return;
        State::Ctl &t = s.ctl;
        h.SprintfStr(kFmtMode, GetModeName(t.c18), nullptr);
        h.SprintfStr(kFmtNext, GetModeName(t.c20), "menu_pause_save");
        const int32_t v[3] = {t.c28, t.c2c, 0};
        h.SprintfN(kFmtParam, v, 3);
        t.c2c = 0;
        t.c20 = 0x30005;
        return;
    }
    if (KeyTrigger(s, 0x400000) && IsMenuChangeEnabled(h)) SetNextMode(h, s, 0x30000);
}

namespace {

// SetControlMember's body after its checks (InitControlMember(char*) has a copy): the player loads member m's
// look, takes its anime data block and resets its anime control (SetCharaAnimeControl's body inlined).
void ApplyControlLook(PlayerHost &h, State &s, int32_t m) {
    const int32_t p = s.player;
    const MemberLook l = h.MemberLookAt(m);
    LoadCharaImage(h, s, p, l.image, l.palette);
    C(s, p).at(0xac) = l.set;
    SetCharaAnimeControl(h, s, p);
}

// The checks SetControlMember, InitControlMember(char*) and IsControlMemberChanged share: a member in slot `pos`,
// a player record, the anime data, and a player that does not wear another look (flag 0x8000, byte +0x49 bit 7).
bool ControlLookFree(PlayerHost &h, const State &s, int32_t pos) {
    if (h.PartyMember(pos) < 0) return false;
    if (s.player < 0) return false;
    if (!h.HasAnimeData()) return false;
    return (C(s, s.player).at(kFlags) & 0x8000) == 0;
}

}  // namespace

// PARITY: VERIFIED FieldClass::SetControlMember @ 0x3bd944..0x3bdaac (emu_charact op 117)
void SetControlMember(PlayerHost &h, State &s, int32_t pos) {
    if (!ControlLookFree(h, s, pos)) return;
    ApplyControlLook(h, s, h.PartyMember(pos));
}

// PARITY: VERIFIED FieldClass::InitControlMember() @ 0x3b5bdc..0x3b5c14 (emu_charact op 118)
void InitControlMember(PlayerHost &h, State &s) { SetControlMember(h, s, h.ControlMemberPos()); }

// PARITY: VERIFIED FieldClass::InitControlMember(char*) @ 0x3bdaac..0x3bdc2c (emu_charact op 119): SetControlMember
// of GetControlMemberPos inlined (the position is read again after the checks).
void InitControlMemberOfData(PlayerHost &h, State &s) {
    if (!ControlLookFree(h, s, h.ControlMemberPos())) return;
    ApplyControlLook(h, s, h.PartyMember(h.ControlMemberPos()));
}

// PARITY: VERIFIED FieldClass::IsControlMemberChanged @ 0x3bdc2c..0x3bdc98 (emu_charact op 120): SetControlMember
// would apply the look.
bool IsControlMemberChanged(PlayerHost &h, const State &s, int32_t pos) { return ControlLookFree(h, s, pos); }

}  // namespace ffd::game::fieldchr
