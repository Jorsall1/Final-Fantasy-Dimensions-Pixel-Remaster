// pad_reach.cpp -- see pad_reach.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: ENHANCEMENT test log of T121's reach gate (tools/pad_reach.py)

#include "game/pad_reach.h"

#include <cstdio>
#include <cstdlib>
#include <unordered_set>

#include "game/pad_crawl.h"

namespace ffd::game::reach {

namespace {

void Put(const std::string &line) {
    static std::unordered_set<std::string> seen;
    if (seen.insert(line).second) std::printf("reach: %s\n", line.c_str());
}

}  // namespace

bool On() { return crawl::On(); }

void List(const char *name, int32_t index, int32_t n) {
    if (!On() || n <= 0) return;
    Put(std::string("list ") + name + " " + std::to_string(n) + " " + std::to_string(index));
}

void View(const std::string &page, int32_t kind, int32_t index, bool hand) {
    if (!On()) return;
    Put("view " + page + " " + std::to_string(kind) + " " + std::to_string(index) + " " + (hand ? "1" : "0"));
}

void Id(int32_t page, int32_t off, int32_t value) {
    if (!On() || value == 0) return;
    char b[64];
    std::snprintf(b, sizeof b, "id %d %x %x", page, static_cast<unsigned>(off), static_cast<unsigned>(value));
    Put(b);
}

void KeyHit(int32_t page, int32_t mask) {
    if (!On()) return;
    char b[48];
    std::snprintf(b, sizeof b, "key %d %x", page, static_cast<unsigned>(mask));
    Put(b);
}

void Skip(const char *name, int32_t index) {
    if (On()) Put(std::string("skip ") + name + " " + std::to_string(index));
}

}  // namespace ffd::game::reach
