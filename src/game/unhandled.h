// unhandled.h -- a live host's answer to a call it has no case for: 0, and once a line that fails every replay (run_tests.sh),
// so no value can be dropped without a word (tools/silent_scan.py; CLAUDE.md "Silent-default search").
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <cstdint>
#include <cstdio>
#include <set>
#include <string>
#include <utility>

namespace ffd::game {

// PARITY: GLUE-ADAPTER
inline int32_t Unhandled(const char *host, int32_t n) {
    static std::set<std::pair<std::string, int32_t>> seen;
    if (seen.insert({host, n}).second) std::printf("unhandled call %d (%s)\n", n, host);
    return 0;
}

}  // namespace ffd::game
