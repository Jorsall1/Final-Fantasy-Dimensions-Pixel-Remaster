// pad_list.cpp -- see pad_list.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: ENHANCEMENT the pad UI (it only feeds the verified functions' own touch input)

#include "game/pad_list.h"

#include "game/pad_crawl.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace ffd::game::padlist {

int Canary() {
    static const int v = std::getenv("FFD_PAD_CANARY") ? std::atoi(std::getenv("FFD_PAD_CANARY")) : 0;
    return v;
}

Dir DirOf(bool up, bool down, bool left, bool right) {
    return up ? Dir::Up : down ? Dir::Down : left ? Dir::Left : right ? Dir::Right : Dir::None;
}

bool NoWrapCanary() {
    static const bool v = [] { const char *c = std::getenv("FFD_C3_CANARY"); return c && std::string(c) == "nowrap"; }();
    return v;
}

int32_t Step(int32_t cur, int32_t n, int32_t cols, Dir d, bool wrap) {
    if (n < 1 || cur < 0) return cur;
    cols = std::max(1, cols);
    if (Canary() == 1) {
        const int32_t by = d == Dir::Up ? -2 : d == Dir::Down ? 2 : d == Dir::Left ? -1 : d == Dir::Right ? 1 : 0;
        return std::clamp(cur + by, 0, n - 1);
    }
    const int32_t last = n - 1;
    // C3 rule (a) "wrap" (Milestone 188, PHASE2.md C3; T95's rule made general): Up on the first row goes to the last row of the column,
    // Down on the last row to the first. FFD_C3_CANARY=nowrap: the lists stop at their ends again (the crawler's "nowrap" must fire).
    wrap = wrap && n > cols && !NoWrapCanary();
    if (d == Dir::Up) return cur >= cols ? std::min(cur - cols, last) : wrap ? (crawl::Wrapped(), cur + (last - cur) / cols * cols) : cur;
    if (d == Dir::Down) return cur + cols <= last ? cur + cols : cur / cols < last / cols ? last : wrap ? (crawl::Wrapped(), cur % cols) : cur;
    if (cols == 1) return cur;
    if (d == Dir::Left) return cur > 0 ? std::min(cur - 1, last) : cur;
    return d == Dir::Right && cur < last ? cur + 1 : cur;
}

int32_t ViewTop(int32_t top, int32_t row, int32_t shown, int32_t n) {
    static const int canary = [] {
        const char *c = std::getenv("FFD_C3_CANARY");
        return !c ? 0 : std::string(c) == "upmargin" ? 1 : std::string(c) == "downmargin" ? 2 : 0;
    }();
    const int32_t most = std::max(0, n - shown);
    if (shown < 1 || row < 0) return std::clamp(top, 0, most);
    const int32_t low = row - shown + (canary == 2 ? 2 : 1), high = canary == 1 ? row : row - 1;
    return std::clamp(std::clamp(top, low, std::max(low, high)), 0, most);
}

int32_t TargetButton(const Targets &t, Dir d, bool all_key) {
    const int32_t toggle = t.one && t.all ? kToggle : kRefused;
    if (all_key) return toggle;
    if (d != Dir::Left && d != Dir::Right) return kNothing;
    const bool enemies = t.kind == 4 || t.kind == 5, party = t.kind == 0 || t.kind == 1;
    if (!enemies && !party) return kRefused;
    const bool to_enemies = (d == Dir::Left) != t.mirrored;
    if (to_enemies == enemies) return t.on_all ? kNothing : toggle;  // outwards: all of that side
    if (t.on_all && t.one) return kToggle;                            // back to the one target
    if (!(t.flags & (to_enemies ? 4 : 1)) || Canary() == 2) return kRefused;
    return to_enemies ? kToEnemies : kToParty;
}

void Log(const std::string &list, Dir d, int32_t n, int32_t cols, int32_t from, int32_t to) {
    static const char *const path = std::getenv("FFD_PAD_LOG");
    static std::FILE *const f = path ? std::fopen(path, "w") : nullptr;
    if (!f || d == Dir::None) return;
    std::fprintf(f, "%s %c %d %d %d %d\n", list.c_str(), "-UDLR"[static_cast<size_t>(d)], n, cols, from, to);
    std::fflush(f);
}

int Probe() {
    for (int32_t cols = 1; cols <= 4; ++cols)
        for (int32_t n = 1; n <= 30; ++n)
            for (int32_t cur = 0; cur < n; ++cur)
                for (const Dir d : {Dir::Up, Dir::Down, Dir::Left, Dir::Right})
                    std::printf("step %c %d %d %d %d\n", "-UDLR"[static_cast<size_t>(d)], n, cols, cur, Step(cur, n, cols, d));
    return 0;
}

}  // namespace ffd::game::padlist
