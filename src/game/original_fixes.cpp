// game/original_fixes.cpp -- see original_fixes.h.
#include "game/original_fixes.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "game/field_charscript.h"

namespace ffd::game::fixes {

namespace fc = ffd::game::fieldchr;

namespace {
// PARITY: ENHANCEMENT (T85) helper: the player's record when `line` names the player (the opcode's own test: l[1] == field_constant +0xb), else nullptr.
const fc::Chara *PlayerOf(const fc::State &s, const uint8_t *line) {
    if (!s.fconst || line[0] != fc::kOpCharaSpeed || line[1] != s.fconst[0xb]) return nullptr;
    if (s.player < 0 || s.player >= fc::kCharaMax) return nullptr;
    return &s.c[static_cast<size_t>(s.player)];
}
// PARITY: ENHANCEMENT (T85) test switch
bool Canary() {
    static const bool off = [] { const char *e = std::getenv("FFD_T85_CANARY"); return e && !std::strcmp(e, "off"); }();
    return off;
}
// PARITY: ENHANCEMENT (T137) test switch: M178's boarding-only fix, whole (the walk from +0xb8 too)
bool BoardingOnly() {
    static const bool on = [] { const char *e = std::getenv("FFD_T85_CANARY"); return e && !std::strcmp(e, "boarding"); }();
    return on;
}
// PARITY: ENHANCEMENT (T159) test switch: the walk taken from +0xb8 at the boarding (the way before M219)
bool StepFoot() {
    static const bool on = [] { const char *e = std::getenv("FFD_T85_CANARY"); return e && !std::strcmp(e, "stepfoot"); }();
    return on;
}
}  // namespace

// PARITY: ENHANCEMENT (Milestone 197, T137; Milestone 219, T159) see the header.
void WalkSpeedKeep::Armed(int32_t walk) {
    pending = !BoardingOnly();
    foot = map_walk = walk;
}

// PARITY: ENHANCEMENT (Milestone 178, T85) see the header.
void WalkSpeedKeep::Before(const fc::State &s, const uint8_t *line) {
    const fc::Chara *p = PlayerOf(s, line);
    if (!p || line[2] == 0xff || pending) return;
    // (T159: neither +0x30 nor +0xb8 is safe here -- the take-off's action list sets its own speeds into +0x30, and a direction held at its
    // end makes one control step whose SaveSpeed copies that speed into +0xb8 before this line. The map's own walk, from InitPlayer, is.)
    foot = map_walk > 0 && !StepFoot() && !BoardingOnly() ? map_walk : p->at(0xb8);
    pending = true;
    std::printf("fix: walk speed %d kept at the player's speed change to %d (T85)\n", foot, line[2]);
}

// PARITY: ENHANCEMENT (Milestone 178, T85) see the header.
void WalkSpeedKeep::After(fc::State &s, const uint8_t *line) {
    const fc::Chara *p = PlayerOf(s, line);
    if (!p || line[2] != 0xff || !pending) return;
    pending = false;
    fc::Chara &c = s.c[static_cast<size_t>(s.player)];
    if (Canary() || c.at(0xb8) == foot) return;
    std::printf("fix: walk speed %d back after the ride's %d (T85)\n", foot, c.at(0xb8));
    c.at(0xb8) = foot;
}

// PARITY: ENHANCEMENT T143 (Milestone 204): see original_fixes.h
bool EncounterSoundOnce(bool on, int id, int se_last, uint64_t since_se8, bool se8_seen) {
    static const bool canary = [] { const char *c = std::getenv("FFD_T143_CANARY"); return c && *c == '1'; }();
    return on && !canary && id == 8 && se8_seen && se_last == 8 && since_se8 <= kEncounterWindow;
}

// PARITY: ENHANCEMENT T145 (Milestone 205): see original_fixes.h
bool ImodeEncounterSound(bool on, bool classic, bool loaded) {
    static const bool canary = [] { const char *c = std::getenv("FFD_T145_CANARY"); return c && *c == '1'; }();
    return on && classic && loaded && !canary;
}

}  // namespace ffd::game::fixes
