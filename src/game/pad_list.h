// pad_list.h -- the d-pad in the game's lists and on the battle's targets (PHASE2.md P10 / P11 = T5 (a), Milestone 129).
//
// Every list: Up / Down stay in the column (on to a shorter last row: its last entry), Left / Right move by one entry. The menu's verified
// pages get the row as their own touch pick, the battle's windows through MenuWidget::Update's words.
// The targets: BattleClass's touch buttons from the d-pad. The party's slots are 0..4 (cursor kinds 0 / 1, side flags 1 one / 2 all), the
// enemies' 5..12 (kinds 4 / 5, flags 4 / 8); button -5 moves the cursor to the enemies, -3 to the party, -2 / -4 switch one and all.
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <cstdint>
#include <string>

namespace ffd::game::padlist {

enum class Dir : uint8_t { None, Up, Down, Left, Right };
Dir DirOf(bool up, bool down, bool left, bool right);

// The entry the hand goes to from `cur` in a list of `n` entries drawn in `cols` columns (cur: it stays). `wrap` (C3 rule (a), Milestone
// 188): Up on the first row -> the last row of the column, Down on the last row -> the first row (the battle's target lists wrap by
// their own T95 code: they pass false).
int32_t Step(int32_t cur, int32_t n, int32_t cols, Dir d, bool wrap = true);
bool NoWrapCanary();  // FFD_C3_CANARY=nowrap

// THE SCROLL RULE (C3 rule (a)'s "margin", Milestone 188; user 2026-12-18: UP ONLY): the first row a list of `n` rows shows `shown` at a
// time when the hand is on `row` and the view's first row was `top`. Moving UP keeps the row above the hand in view (the list scrolls one
// row early; on the first place the hand reaches the top row); moving DOWN has no margin (the hand goes to the last visible row before the
// list scrolls); a wrap shows the list's end (Up on the first -> the last at the bottom row) or its start. Canaries (the crawler's
// margin_up / margin_down rules must fire): FFD_C3_CANARY=upmargin (no Up margin), =downmargin (a Down margin too, M184's T72 (d)).
int32_t ViewTop(int32_t top, int32_t row, int32_t shown, int32_t n);

// The target window as the verified state has it.
struct Targets {
    int32_t kind = 0;       // BattleClass+0x7c54: 0 / 1 the party, 4 / 5 the enemies, 8 everyone, 9 oneself, 11 the party at random
    int32_t flags = 0;      // +0x7c50
    bool on_all = false;    // the hand is on the window's "all" entry
    bool one = false, all = false;  // the window has single entries / an "all" entry
    bool mirrored = false;  // a back attack: the enemies stand on the right (+0x7de8 bit 2)
};
constexpr int32_t kNothing = 0, kRefused = 1, kToggle = -2, kToParty = -3, kToEnemies = -5;
// The touch button a direction (Left / Right) or the one / all key stands for; kRefused: the spell does not allow it.
int32_t TargetButton(const Targets &t, Dir d, bool all_key);

// FFD_PAD_CANARY=1: Up / Down by two entries, clamped to the list (before Milestone 129); 2: no button changes the side.
int Canary();

// FFD_PAD_LOG=<file> (tests, tools/parity/check_pad.py): one line for each d-pad key in a list: the list's name, the key, the entries,
// the columns, from, to.
void Log(const std::string &list, Dir d, int32_t n, int32_t cols, int32_t from, int32_t to);

// --pad-probe: every key from every entry of every list of 1..30 entries in 1..4 columns, every target window -> one line each.
int Probe();

}  // namespace ffd::game::padlist
