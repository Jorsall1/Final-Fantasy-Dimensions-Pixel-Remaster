// cheats.cpp -- the Cheat tab's numbers (PHASE2.md T50, Milestone 161); see cheats.h.
//
// This software may be modified and distributed under the terms of the MIT license.

#include "game/cheats.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace ffd::game::cheats {

const char *const kMultName[kMults] = {"0x", "0.5x", "1x", "2x", "4x", "8x", "16x"};

// PARITY: ENHANCEMENT (Milestone 161, T50) a reward times the Cheat tab's multiplier
int32_t Scale(int32_t v, int m, int32_t cap) {
    if (v < 1 || m == kMultOne || m < 0 || m >= kMults) return v;
    static constexpr int64_t kNum[kMults] = {0, 1, 1, 2, 4, 8, 16}, kDen[kMults] = {1, 2, 1, 1, 1, 1, 1};  // (0.5x: rounds down)
    const int64_t x = static_cast<int64_t>(v) * kNum[m] / kDen[m];
    return static_cast<int32_t>(std::min<int64_t>(x, cap));
}

// PARITY: ENHANCEMENT (Milestone 161, T50) config.ini's multiplier words
int MultFromWord(const std::string &w) {
    for (int i = 0; i < kMults; ++i)
        if (w == kMultName[i]) return i;
    static const char *const kBare[kMults] = {"0", "0.5", "1", "2", "4", "8", "16"};
    for (int i = 0; i < kMults; ++i)
        if (w == kBare[i]) return i;
    return -1;
}

// PARITY: ENHANCEMENT test canary switch
bool Canary(const char *what) {
    const char *c = std::getenv("FFD_CHEAT_CANARY");
    return c && std::strcmp(c, what) == 0;
}

}  // namespace ffd::game::cheats
