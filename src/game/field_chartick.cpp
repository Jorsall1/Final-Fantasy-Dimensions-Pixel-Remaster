// field_chartick.cpp -- FieldClass's per-state chara ticks and the pass-flag helpers (Milestone 74); see
// field_chartick.h for the address list.
// PARITY-FILE: VERIFIED emu_charact (tools/parity/emu_charact.py ops 56..69: unicorn op-sequence cases, 0 mismatches)
//
// This software may be modified and distributed under the terms of the MIT license.
#include "game/field_chartick.h"

namespace ffd::game::fieldchr {

bool g_tick_canary = false;

namespace {

int32_t Add(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) + static_cast<uint32_t>(b)); }
int32_t Sub(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) - static_cast<uint32_t>(b)); }
int32_t Mul(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) * static_cast<uint32_t>(b)); }
// AArch64 sdiv / msub: x / 0 = 0, INT_MIN / -1 = INT_MIN.
int32_t Mod(int32_t a, int32_t b) {
    int32_t q = 0;
    if (b != 0) q = (a == INT32_MIN && b == -1) ? INT32_MIN : a / b;
    return Sub(a, Mul(q, b));
}

// Chara words.
constexpr int32_t kSpeed = 0x30, kPattern = 0x3c, kFreq = 0x40, kEvent = 0x4c, kSpeedSave = 0xb8;

// Actions 1, 2, 4, 7, 8 (mask 0x196, `cmp #8; b.hi` unsigned).
bool IsTimedAction(int32_t act) { return static_cast<uint32_t>(act) <= 8 && ((1u << act) & 0x196u) != 0; }

// The Rand pick over the asked directions MoveCharaAuto / PassFlagsToCharaCommand / SetMoveCharaControlParam
// inline: Rand(bits 0..3 set), then the running sum r + 1 - b0 - b1 - b2 hitting 0 picks dir 0 / 1 / 2, equal to
// b3 picks 3; anything else is -1 (the caller's 0xb).
int32_t PickDir(ActHost &h, int32_t p) {
    const int32_t b0 = p & 1, b1 = (p >> 1) & 1, b2 = (p >> 2) & 1, b3 = (p >> 3) & 1;
    const int32_t r = h.Rand(Add(Add(Add(b1, b0), b2), b3));
    int32_t w = Add(b0 ^ 1, r);
    if (w == 0) return 0;
    w = Sub(w, b1);
    if (w == 0) return 1;
    w = Sub(w, b2);
    if (w == 0) return 2;
    return w == b3 ? 3 : -1;
}

// Walk (bit 4 + d clear) or turn (0x10 | d) for the picked dir d.
int32_t DirCommand(int32_t p, int32_t d) {
    return ((static_cast<uint32_t>(p) >> d) & 0x10u) ? (d | 0x10) : d;
}

// GameClass+0x17544 tests in the KeyStateToMoveFlag / GetPassFlagsOfControl order: up 0x20004, down 0x80100,
// left 0x10010, right 0x40040.
int32_t KeyDirFlag(const State &s) {
    if (KeyState(s, 0x20004)) return 1;
    if (KeyState(s, 0x80100)) return 2;
    if (KeyState(s, 0x10010)) return 4;
    return KeyState(s, 0x40040) ? 8 : 0;
}

// The speed save MoveCharaControl inlines before a control walk: +0x30 (unless -1 / -2) -> +0xb8, +0x30 = -1.
void SaveSpeed(Chara &c) {
    if (static_cast<uint32_t>(c.at(kSpeed)) <= 0xfffffffdu) c.at(kSpeedSave) = c.at(kSpeed);
    c.at(kSpeed) = -1;
}
// ... and the restore: +0x30 of -1 / -2 -> +0xb8.
void RestoreSpeed(Chara &c) {
    if (static_cast<uint32_t>(c.at(kSpeed)) >= 0xfffffffeu) c.at(kSpeed) = c.at(kSpeedSave);
}

}  // namespace

// PARITY: VERIFIED GameClass::KeyState @ 0x3ec7e8..0x3ec800 (emu_charact)
bool KeyState(const State &s, int32_t mask) { return (s.ctl.keys & mask) != 0; }

// PARITY: VERIFIED GetBuffToWord @ 0x382128..0x38213c / GameClass::GetBuffToWord @ 0x3e1cb4..0x3e1cc8 (emu_charact):
// a big-endian s16 high byte (sign-extended) and u8 low byte.
int32_t GetBuffToWord(const uint8_t *buf, int32_t off) {
    const int32_t hi = static_cast<int8_t>(buf[off]);
    return static_cast<int32_t>(static_cast<uint32_t>(hi) << 8) | buf[off + 1];
}

// PARITY: VERIFIED FieldClass::KeyStateToMoveFlag @ 0x3b94f8..0x3b95a0 (emu_charact)
int32_t KeyStateToMoveFlag(const State &s, int32_t flag) { return flag != 0 ? flag : KeyDirFlag(s); }

// PARITY: VERIFIED FieldClass::PassFlagsToCharaCommand @ 0x3b7f44..0x3b8000 (emu_charact): 0xb when no dir was
// asked; else the picked dir's walk command when free and `turn` is set, its turn command otherwise.
int32_t PassFlagsToCharaCommand(ActHost &h, int32_t flags, bool turn) {
    if (flags == 0) return 0xb;
    const int32_t d = PickDir(h, flags);
    if (d < 0) return 0xb;
    const bool free = ((static_cast<uint32_t>(flags) >> d) & 0x10u) == 0;
    return (free && turn) ? d : (d | 0x10);
}

// PARITY: VERIFIED FieldClass::GetPassFlags(int*, int, int, int, int) @ 0x3b95a0..0x3b9784 (emu_charact): for each
// asked move dir 0..3, CheckMovePass from (layer, x, y): free -> bit d, blocked -> bits d and 4 + d. A pattern-2
// chara skips the dirs whose target cell (wrapped on loop layers) leaves its map event's rectangle (bytes 2..5).
int32_t GetPassFlags(TickHost &h, const State &s, int32_t k, int32_t layer, int32_t x, int32_t y, int32_t mask) {
    const Chara &c = s.c[static_cast<size_t>(k)];
    const Map &m = s.map;
    int32_t res = 0;
    for (int32_t i = 0; i < 4; ++i) {
        const int32_t bit = 1 << i;
        if (!(bit & mask)) continue;
        const int32_t dx = MoveDirX(i), dy = MoveDirY(i);
        if (c.at(kPattern) == 2) {
            int32_t tx = Add(dx, x), ty = Add(dy, y);
            if (layer >= 0 && m.layer_count > layer) {
                const Layer &l = m.layers[layer];
                if (l.loop_x) tx = Mod(Add(Add(dx, x), m.width), m.width);
                if (l.loop_y) ty = Mod(Add(Add(dy, y), m.height), m.height);
            }
            const uint8_t *d = h.MapEventData(c.at(kEvent));  // FieldClass::GetEventData(int) @ 0x3cf800
            if (tx < d[2]) continue;
            if (tx >= d[2] + d[4]) continue;
            if (ty < d[3]) continue;
            if (ty >= d[3] + d[5] && !g_tick_canary) continue;
        }
        const int32_t r = CheckMovePass(h, s, k, layer, x, y, dx, dy);
        res |= r == 0 ? bit : (0x11 << i);
    }
    return res;
}

// PARITY: VERIFIED FieldClass::GetPassFlags(int*, int) @ 0x3b94e8..0x3b94f8 (emu_charact)
int32_t GetPassFlags(TickHost &h, const State &s, int32_t k, int32_t mask) {
    const Chara &c = s.c[static_cast<size_t>(k)];
    return GetPassFlags(h, s, k, c.at(kLayer), c.at(kCx), c.at(kCy), mask);
}

// PARITY: VERIFIED FieldClass::GetPassFlagsOfAuto @ 0x3b7ecc..0x3b7f44 (emu_charact): 0 while a timed action runs
// below the top frequency or for a non-wandering pattern; else the 4-dir pass flags.
int32_t GetPassFlagsOfAuto(TickHost &h, const State &s, int32_t k) {
    const Chara &c = s.c[static_cast<size_t>(k)];
    if (IsTimedAction(c.at(kAction)) && c.at(kFreq) != Sub(s.fconst[0x40], 1)) return 0;
    if ((c.at(kPattern) & ~1) != 2) return 0;
    return GetPassFlags(h, s, k, c.at(kLayer), c.at(kCx), c.at(kCy), 0xf);
}

// PARITY: VERIFIED FieldClass::GetPassFlagsOfControl @ 0x3b80f8..0x3b820c (emu_charact): the held direction's pass
// flags; the common event field_constant word +0xc (big-endian) | byte +0x1c clears blocked bits (its result's
// low 4 bits pass those dirs).
int32_t GetPassFlagsOfControl(TickHost &h, const State &s, int32_t k, int32_t flag) {
    const int32_t f = flag != 0 ? flag : KeyDirFlag(s);
    const Chara &c = s.c[static_cast<size_t>(k)];
    const int32_t p = GetPassFlags(h, s, k, c.at(kLayer), c.at(kCx), c.at(kCy), f);
    // [FieldClass+0xfbc0] is GameClass+0x44c90 (FieldClass sits at GameClass+0x350d0): field_constant.dat.
    const int32_t id = GetBuffToWord(s.fconst, 0xc) | s.fconst[0x1c];
    const int32_t r = h.GetResultCommonEvent(id);
    return p | static_cast<int32_t>((static_cast<uint32_t>(p & ~r) & 0xfu) << 4);
}

// PARITY: VERIFIED FieldClass::SetMoveCharaControlParam @ 0x3b8028..0x3b80f8 (emu_charact): the control command
// for a held direction: walk d / turn 0x10 + d, -1 when the chara already faces a blocked dir, 0xb for none.
int32_t SetMoveCharaControlParam(TickHost &h, const State &s, int32_t k, int32_t flag) {
    const int32_t p = GetPassFlagsOfControl(h, s, k, flag);
    if (p == 0) return 0xb;
    const int32_t d = PickDir(h, p);
    if (d < 0) return 0xb;
    const int32_t cmd = DirCommand(p, d);
    if ((cmd & 0x10) && s.c[static_cast<size_t>(k)].at(kDir) == cmd - 0x10) return -1;
    return cmd;
}

// PARITY: VERIFIED FieldClass::MoveCharaWait @ 0x3b75d8..0x3b7630 (emu_charact): when the action ends the chara goes
// back to its own state (control for the player, auto otherwise); then the action step.
void MoveCharaWait(TickHost &h, State &s, int32_t k) {
    const Chara &c = s.c[static_cast<size_t>(k)];
    if (!(c.at(kW44) < c.at(kW68))) SetCharaState(h, s, k, s.player == k ? 3 : 2);
    MoveCharaAction(h, s, k);
}

// PARITY: VERIFIED FieldClass::MoveCharaAuto @ 0x3b7630..0x3b780c (emu_charact): an auto chara whose own event runs
// stops (command 0x90) once its timed action ends; otherwise, at each action end, a wandering pattern (2 / 3) picks
// a dir from the pass flags (walk or turn, passive_hit toward it), pattern 1 waits with 0x45, others with 0xb.
void MoveCharaAuto(TickHost &h, State &s, int32_t k) {
    Chara &c = s.c[static_cast<size_t>(k)];
    if (h.CheckEventActive(c.at(kId))) {
        if (!(IsTimedAction(c.at(kAction)) && c.at(kW44) < c.at(kW68))) SetCharaCommand(h, s, k, 0x90, false);
        MoveCharaAction(h, s, k);
        return;
    }
    if (c.at(kW44) < c.at(kW68)) {
        MoveCharaAction(h, s, k);
        return;
    }
    bool wander = true;
    if (IsTimedAction(c.at(kAction)) && c.at(kFreq) != Sub(s.fconst[0x40], 1)) wander = false;
    if (wander && (c.at(kPattern) & ~1) != 2) wander = false;
    int32_t p = 0;
    if (wander) p = GetPassFlags(h, s, k, c.at(kLayer), c.at(kCx), c.at(kCy), 0xf);
    if (p == 0) {
        SetCharaCommand(h, s, k, c.at(kPattern) == 1 ? 0x45 : 0xb, false);
        MoveCharaAction(h, s, k);
        return;
    }
    const int32_t d = PickDir(h, p);
    SetCharaCommand(h, s, k, d < 0 ? 0xb : DirCommand(p, d), false);
    MoveCharaPassiveHit(h, s, k, c.at(kDir));
    MoveCharaAction(h, s, k);
}

// PARITY: VERIFIED FieldClass::MoveCharaHide @ 0x3b7d78 (emu_charact)
void MoveCharaHide(TickHost &h, State &s, int32_t k) { MoveCharaAction(h, s, k); }

// PARITY: VERIFIED FieldClass::MoveCharaControl @ 0x3b780c..0x3b7c84 (emu_charact): the player's tick. While the
// action runs (or +0xe468 > 0) it only restores the speed and steps. Otherwise, with no sync event, control on
// (+0xfbd0 >= 0x10, +0xc18 / +0xc20 high halves equal) and no +7 touch: the slide pad (CalcDir past the dead
// zone; a pure 4-way sub dir retries a blocked or selectable dir) or the d-pad picks the walk / turn command, a
// d-pad press also runs MoveCharaActiveHit; no input stops the chara (0x90). A walk that just ended adds
// player_move_end and sets +0xfc21.
void MoveCharaControl(TickHost &h, State &s, int32_t k) {
    Chara &c = s.c[static_cast<size_t>(k)];
    State::Ctl &t = s.ctl;
    // 0x3b7918 / 0x3b7860: the pad's +0xa2 / +0xa4 clear with +0xe46c > 0, or +0xe468 >= 1 and no touch +6.
    if (t.e46c > 0 || (t.e468 >= 1 && t.touch6 == 0)) {
        t.pad_a2 = 0;
        t.pad_a4 = 0;
    }
    t.pad_b8 = t.g184;
    constexpr bool kIsIPad = false;  // IsIPad() @ 0x37ff54 returns 0
    const bool small = kIsIPad || t.config == 1;
    const float s8 = small ? 0.075f : 0.15f;   // 0x3d99999a / 0x3e19999a
    const float s9 = small ? 0.005f : 0.05f;   // 0x3ba3d70a / 0x3d4ccccd
    enum { kStep, kStop, kStopCmd } next = kStep;
    if (c.at(kW44) < c.at(kW68) || t.e468 > 0) {
        RestoreSpeed(c);
    } else if (h.CheckSyncEventActive() ||
               ((static_cast<uint32_t>(t.c18 ^ t.c20) >> 16) != 0) || t.fbd0 < 0x10 || t.touch7 != 0) {
        next = kStop;
    } else {
        float len = 0.f;
        const int32_t pd = h.PadCalcDir(&len);
        if (pd != 0 && len >= s9) {  // fcmp; b.lt (unordered skips too)
            const int32_t sub = h.PadCalcSubDir() & ~pd;
            static constexpr int32_t kPadFlags[8] = {1, 2, 0, 4, 0, 0, 0, 8};  // 0x798a0
            static constexpr int32_t kSubFlags[8] = {1, 2, 1, 4, 1, 1, 1, 8};  // 0x79840
            const int32_t f = static_cast<uint32_t>(pd - 1) <= 7 ? kPadFlags[pd - 1] : 0;
            const int32_t sd = Sub(sub, 1);
            int32_t cmd;
            if (static_cast<uint32_t>(sd) < 8 && ((0x8bu >> sd) & 1)) {
                cmd = SetMoveCharaControlParam(h, s, k, f);
                if (static_cast<uint32_t>(cmd) >= 8) {
                    const int32_t dir = cmd >= 0 ? cmd - 0x10 : c.at(kLook);
                    if (!IsSelectedEvent(h, s, k, dir)) {
                        const int32_t c2 = SetMoveCharaControlParam(h, s, k, kSubFlags[sd]);
                        if (static_cast<uint32_t>(c2) < 8) cmd = c2;
                    }
                }
            } else {
                cmd = SetMoveCharaControlParam(h, s, k, f);
            }
            if (len <= s8 * 0.5f) {  // fcmp; b.ls
                next = kStop;
            } else {
                if (len <= s8 && static_cast<uint32_t>(cmd) < 4) cmd += 0x10;
                if (cmd < 0) {
                    next = kStopCmd;
                } else {
                    SaveSpeed(c);
                    SetCharaCommand(h, s, k, cmd, true);
                    if (static_cast<uint32_t>(cmd) <= 3) t.pad_a4 = 1;
                }
            }
        } else if (!KeyState(s, 0xf0000)) {
            next = kStop;
        } else {
            int32_t f;
            if (KeyState(s, 0x20000)) f = 1;
            else if (KeyState(s, 0x80000)) f = 2;
            else if (KeyState(s, 0x10000)) f = 4;
            else f = KeyState(s, 0x40000) ? 8 : 0;
            const int32_t cmd = SetMoveCharaControlParam(h, s, k, f);
            if (cmd >= 0) {
                SaveSpeed(c);
                SetCharaCommand(h, s, k, cmd, false);
                if (static_cast<uint32_t>(cmd) <= 3) t.pad_a4 = 1;
            }
            MoveCharaActiveHit(h, s, k);
            t.fc20 = 1;
        }
    }
    if (next == kStop) {
        const int32_t n = t.fc24;
        t.fc20 = 0;
        t.fc24 = Add(n, 1);
        RestoreSpeed(c);
    }
    if (next != kStep) SetCharaCommand(h, s, k, 0x90, false);
    MoveCharaAction(h, s, k);
    if (c.at(kAction) == 2 && c.at(kW44) == c.at(kW68)) {
        fieldtrig::State &q = h.Triggers();
        if (q.count >= 32) {
            h.Sprintf("AddTrigger() overflow type=%s param=%d", 0, "player_move_end");
        } else {
            q.e[static_cast<size_t>(q.count)] = {fieldtrig::kPlayerMoveEnd, 0};
            q.count = q.count + 1;
        }
        t.fc21 = 1;
    }
}

// PARITY: VERIFIED FieldClass::MoveChara @ 0x3b55dc..0x3b56c4 (emu_charact op 70)
// Every in-use chara (flag 0x800, +0x49 bit 3) in slot order runs its state's tick through the jump table at
// 0x31889e: 1 MoveCharaWait (inlined), 2 MoveCharaAuto, 3 MoveCharaControl, 4 MoveCharaEvent, 5 MoveCharaHide (the
// table sends it straight to MoveCharaAction, which is all MoveCharaHide does); any other state does nothing.
void MoveChara(TickHost &h, State &s) {
    for (int32_t k = 0; k < kCharaMax; ++k) {
        const Chara &c = s.c[static_cast<size_t>(k)];
        if (!(c.at(kFlags) & 0x800)) continue;
        switch (c.at(kState)) {
            case 1: MoveCharaWait(h, s, k); break;
            case 2: MoveCharaAuto(h, s, k); break;
            case 3: MoveCharaControl(h, s, k); break;
            case 4: MoveCharaEvent(h, s, k); break;
            case 5:
                if (!g_tick_canary) MoveCharaHide(h, s, k);  // canary 2: hidden charas skip their step
                break;
            default: break;
        }
    }
}

}  // namespace ffd::game::fieldchr
