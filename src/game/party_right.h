// party_right.h -- PHASE2.md T36 (Milestone 157): the party drawn further right (presentation only).
//
// The Android build kept the right part of the battlefield free for its touch buttons; the port has none there, so the party is
// drawn one x offset further right, as the classic games stand it (the user's guide: summary/design-battle-triangle/party_right_guide.png,
// 1280 x 800, a scratch build that moved the homes 128 units). The game's logic, hooks, harnesses and traces keep the original
// places (BTLACT +0x63c / +0x640, SetPlayerBasePos, BaseX, MoveBasePos, the scripts' moves: VERIFIED, unchanged); only the renderer
// adds one shift by place:
//   dx(x) = off * clamp((x - x0) / (x1 - x0), 0, 1)
// x is the draw's anchor in the 640 x 384 frame: for a draw with a known owner its OWNER'S drawn place (the actor's sprite in every pose /
// step / walk; an effect whose objects are one side's only -- MtxEfcData +0x90 / +0x98 --; status marks, digits, the hand and the acting
// marker: the nearest actor), else the image's own centre (an effect from a member to an enemy or back -- a projectile, a cast -- and
// screen-anchored ones). So everything at the party's homes (x >= x1) moves by the whole offset, everything at the enemies' (x <= x0)
// not at all, and what travels between them (a projectile; a member a story script walks up to an enemy, e.g. Gawain to Shango) crosses
// the band [x0, x1] smoothly and arrives where the original puts it. x1 = 325 (every member's draw at home measured right of it: a cast in
// front of its caster reaches 329, summary 157), x0 right of the battle's furthest enemy home. off: 128 at 640 units wide (the guide); a
// wider view keeps the guide's room between the party and the view's right edge (off grows by the view's room right of the 640 frame).
// A back attack (the party mirrored to the left edge, where the original puts it) keeps the original places: off = 0.
//
// The draw-state check (every frame, FFD_T36_CHECK=1 prints each mismatch): each owned draw names its owner, and a member's draw at the
// homes (anchor >= x1) must have the whole offset, an enemy's at its place (anchor <= x0) none (the ones between are counted apart). Canaries (FFD_T36_CANARY): "efc" draws members' effects (the damage
// numbers among them) without the offset, "enemy" gives the enemies' sprites the offset; both must fail. FFD_T36=0 turns the
// shift off (the twice-run proof's first run: tools/check_party_right.py).
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace ffd::game::t36 {

inline constexpr float kGuideOff = 128.f;  // the guide's offset at 640 units wide (1280 x 800)
// The band [x0, x1]: x1 = kX1; x0 the battle's own: right of its furthest enemy home (+ kEnemyRoom), at least kX0Min, at most kX1 - kBandMin.
inline constexpr float kX0Min = 264.f, kX1 = 325.f, kBandMin = 16.f, kEnemyRoom = 4.f;
// T63 (M174): a member's half width (an i-mode sprite is 16 i-mode px = 32 units wide): an effect piece within it sits on the member.
inline constexpr float kMemberHalf = 16.f;

enum Owner { kNone = 0, kParty = 1, kEnemy = 2 };
enum Kind { kSprite = 0, kEffect = 1, kCursor = 2 };  // (what the canaries touch: effects / sprites; never the cursors, FFD_CURSOR_CHECK's)

// PARITY: ENHANCEMENT (Milestone 157, PHASE2.md T36) the party's draw shift, its per-frame draw-state check and its canaries
struct Shift {
    float off = 0.f, x0 = kX0Min, x1 = kX1;
    float snap = 1.f;  // window pixels per virtual pixel (the shift is a whole number of window pixels)
    long party = 0, enemy = 0, between = 0, bad = 0;  // draws checked (whole battle); `between`: owned draws inside the band
    float party_min = 1e9f, enemy_max = -1e9f;  // the anchors seen (FFD_T36_CHECK: the band's measurement)
    long frame = 0;
    float vw = 640.f, ox = 0.f;
    // FFD_T36_LOG=<file>: "f <frame> <off> <vw> <ox> <back> <x0> <x1>" per frame, then "d <owner> <effect> <anchor> <shift>" per draw
    // (check_party_right.py)
    static std::FILE *Log() {
        static std::FILE *const f = [] { const char *e = std::getenv("FFD_T36_LOG"); return e && *e ? std::fopen(e, "w") : nullptr; }();
        return f;
    }
    static int Canary() {
        static const int c = [] {
            const char *e = std::getenv("FFD_T36_CANARY");
            return !e ? 0 : !std::strcmp(e, "efc") ? 1 : !std::strcmp(e, "enemy") ? 2 : !std::strcmp(e, "hold") ? 3 : !std::strcmp(e, "mixed") ? 4 : 0;
        }();
        return c;
    }
    static bool Enabled() {
        static const bool on = [] { const char *e = std::getenv("FFD_T36"); return !e || std::strcmp(e, "0") != 0; }();
        return on;
    }
    // The frame's offset: vw the view's width, safe_x the 640 frame's place in it, scale window px per virtual px; enemy_home the
    // furthest enemy home's x (the band starts right of it).
    // on: T49's Party Position (New = true; Original = false: no shift).
    void Frame(float vw, float safe_x, float scale, bool back_attack, float enemy_home, bool on = true, float edge = 0.f) {  // (edge: the view's right part a cutout takes, Android)
        x0 = std::clamp(enemy_home + kEnemyRoom, kX0Min, kX1 - kBandMin), x1 = kX1;
        snap = scale > 0.f ? scale : 1.f;
        off = (!on || !Enabled() || back_attack) ? 0.f : std::round((kGuideOff + std::max(0.f, vw - edge - 640.f - safe_x)) * snap) / snap;
        this->vw = vw, ox = safe_x;
        if (std::FILE *f = Log()) std::fflush(f), std::fprintf(f, "f %ld %.2f %.0f %.0f %d %.2f %.2f\n", ++frame, off, vw, safe_x, back_attack ? 1 : 0, x0, x1);
    }
    float Raw(float x) const {
        if (off == 0.f) return 0.f;
        const float w = std::clamp((x - x0) / (x1 - x0), 0.f, 1.f);
        return std::round(off * w * snap) / snap;
    }
    // T63 (Milestone 174): one piece of an effect whose objects are one member (drawn at xm) and one enemy (at xe, its picture he units
    // either side): on the enemy (x <= xe + he) the enemy's place, on the member (x >= xm - kMemberHalf) the member's, between them it
    // crosses linearly (a projectile, a cast flying): continuous, so nothing jumps. Not a share by the piece's own x in the fixed band.
    float Mixed(float x, float xm, float xe, float he) {
        const float de = Raw(xe), dm = Raw(xm), lo = xe + he, hi = xm - kMemberHalf;
        float d;
        if (hi <= lo)
            d = std::fabs(x - xe) <= std::fabs(x - xm) ? de : dm;
        else
            d = std::round((de + (dm - de) * std::clamp((x - lo) / (hi - lo), 0.f, 1.f)) * snap) / snap;
        if (Canary() == 4) d = Raw(x);  // (the old rule: the piece's own x in the fixed band)
        if (std::FILE *f = Log()) std::fprintf(f, "d 0 1 %.2f %.2f\n", x, d);
        ++mixed;
        if (x <= lo) ++mixed_enemy, mixed_enemy_bad += d != de;
        if (x >= hi) ++mixed_member, mixed_member_bad += d != dm;
        if ((x <= lo && d != de) || (x >= hi && d != dm)) {
            if (bad++ < 8 && std::getenv("FFD_T36_CHECK"))
                std::printf("battle: t36 MISMATCH mixed effect piece at x %.1f (member %.1f, enemy %.1f +- %.1f): shift %.1f\n", x, xm, xe, he, d);
        }
        return d;
    }
    long mixed = 0, mixed_enemy = 0, mixed_member = 0, mixed_enemy_bad = 0, mixed_member_bad = 0;
    // T63: the drawn quad of an effect piece (its first corner's x in window units), after the shift: "q <held> <x> <effect>" -- the checker
    // compares it between the runs with the shift off and on (the DRAWN place, not the computed shift: M173's check let the held
    // weapon through because it read only the computed one).
    static void Quad(bool held, float x, int effect) {
        if (std::FILE *f = Log()) std::fprintf(f, "q %d %.3f %d\n", held ? 1 : 0, x, effect);
    }
    // The shift of one draw anchored at x (the 640 frame; an owned draw: its owner's place), owned by `who`; checked against the owner.
    float Dx(float x, Owner who, Kind kind = kSprite) {
        const bool efc = kind == kEffect;
        float d = Raw(x);
        if (Canary() == 1 && efc && who == kParty) d = 0.f;
        if (Canary() == 2 && kind == kSprite && who == kEnemy) d = off;
        if (std::FILE *f = Log()) std::fprintf(f, "d %d %d %.2f %.2f\n", static_cast<int>(who), efc ? 1 : 0, x, d);
        if (who == kParty) party_min = std::min(party_min, x);
        if (who == kEnemy) enemy_max = std::max(enemy_max, x);
        if (off != 0.f && who != kNone) {
            const bool home = who == kParty ? x >= x1 : x <= x0;
            if (!home) {
                ++between;
            } else {
                const float want = who == kParty ? off : 0.f;
                ++(who == kParty ? party : enemy);
                if (d != want && bad++ < 8 && std::getenv("FFD_T36_CHECK"))
                    std::printf("battle: t36 MISMATCH %s draw at x %.1f%s: shift %.1f, want %.1f\n", who == kParty ? "member" : "enemy", x,
                                efc ? " (effect)" : "", d, want);
            }
        }
        return d;
    }
};

}  // namespace ffd::game::t36
