// frame_prof.h -- T62 (d) (Milestone 175): named time marks inside one frame's draw, printed with the hitch line (main.cpp) so a slow
// frame on the PC tells which part of the draw took the time. Presentation diagnostics only.
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "platform/platform.h"

namespace ffd::game::prof {

inline std::vector<std::pair<const char *, double>> &Marks() {
    static std::vector<std::pair<const char *, double>> m;
    return m;
}
// PARITY: ENHANCEMENT diagnostics
inline void Begin() { Marks().clear(), Marks().emplace_back("begin", platform::NowSeconds()); }
inline void Mark(const char *name) {
    if (Marks().size() < 64) Marks().emplace_back(name, platform::NowSeconds());
}
// " name 1.2" for every part of at least `min_ms`
inline std::string Parts(double min_ms) {
    std::string out;
    const auto &m = Marks();
    for (size_t i = 1; i < m.size(); ++i)
        if (const double ms = (m[i].second - m[i - 1].second) * 1e3; ms >= min_ms) {
            char b[64];
            std::snprintf(b, sizeof b, " %s %.1f", m[i].first, ms);
            out += b;
        }
    return out;
}

}  // namespace ffd::game::prof
