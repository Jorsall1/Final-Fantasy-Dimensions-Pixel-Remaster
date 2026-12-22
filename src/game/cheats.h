// cheats.h -- the Cheat tab of the Config (PHASE2.md T50, Milestone 161; the user's own ENHANCEMENT, beside the verified code).
//
//   Random Encounters On / Off: Off reads the map's live encounter ratio as 0 (the seam --no-encounters uses: EventSystem::
//     encounter_ratio), so common event 262 -- the original's random-encounter check -- leaves at its line 8 and never reaches its
//     roll and line 64's CALL 257 (SE 8, ENCOUNT). Every event / boss battle CALLs 257 from its own event: untouched.
//   EXP / AP / Gil Multiplier: the battle's drop totals (BattleClass +0x7e04 EXP, +0x7e08 gil, +0x7e0c AP: what the verified
//     AddEnemyDropData summed) scaled once, when the battle's win is first seen (BattleScadule +0x6dfc = 3), before the verified
//     WinRewardStep (BattleScaduleWin state 1) adds the passive bonuses, hands the gil out and shares the EXP; the result lines and
//     the level-ups then follow from the scaled totals. The original's caps of those totals apply (9999999 / 9999999 / 999).
//   JP Multiplier: MEMBER_JOB_POINT_CONTROL's (event op 0x73) amount at its host call, before the verified GameClass::AddJp
//     (which keeps its 0..255 clamp). A negative amount (a script taking JP) is not scaled.
//   0.5x rounds down; 0x gives 0; 1x is the original's number; 8x / 16x (T90) clamp at the same caps. FFD_ORIGINAL=1 (harnesses, replays, sweeps): all defaults.
//
// This software may be modified and distributed under the terms of the MIT license.

#pragma once

#include <cstdint>
#include <string>

namespace ffd::game::cheats {

constexpr int kMults = 7;       // 0x, 0.5x, 1x, 2x, 4x, 8x, 16x (T90, Milestone 179: 8x and 16x)
constexpr int kMultOne = 2;     // the default: 1x
extern const char *const kMultName[kMults];

// v scaled by multiplier index `m` (0..6), at most `cap`; v < 1 stays as it is.
int32_t Scale(int32_t v, int m, int32_t cap);
// config.ini's word -> the index (unknown: -1).
int MultFromWord(const std::string &w);
// FFD_CHEAT_CANARY=<mult|encounters> (tests): the multipliers ignored / encounters not gated -> the T50 checks must fail.
bool Canary(const char *what);

}  // namespace ffd::game::cheats
