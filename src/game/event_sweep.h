// event_sweep.h -- the state of the event sweep's driver (event_sweep.cpp has the plan's format).
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <array>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "game/auto_play.h"
#include "game/field_script.h"
#include "game/member_ability.h"
#include "game/pad_input.h"

namespace ffd::game {

// Milestone 164: the plan's "shot <path>" (manual mode): the picture main.cpp takes after the next drawn frame (FFD_EVT_SHOTS set:
// the sweep draws its frames); empty when none is due. PARITY: ENHANCEMENT test tool
std::string TakeSweepShot();
void RequestC1Shot(std::string path);  // (C1: FFD_C1_SHOTS, field_scene.cpp)
std::string TakeC1Shot();
bool C1ShotPending();  // (C1, M208)
void AddC1Known(const char *tag, float x0, float y0, float x1, float y1, int vw, int vh);  // (C1, M208)

struct EventSweep {
    struct Step {
        std::string op;
        std::vector<int> a;
        std::string text;  // (Milestone 164: "shot <path>")
    };
    std::vector<Step> steps;
    size_t at = 0;
    int item = -1, item_ticks = 0;
    long n = 0, line_tick = -1, tick_lines = 0;
    int wait = 0, walk = 0, quiet = 0, menu_ticks = 0, away = 0;
    bool late = false, chose = false, fight = false, manual = false;
    int pause = 0, goal_map = -1, goal_dir = -1, goal_ticks = 0;
    std::array<int, 2> goal{};
    int result = 0, same = 0;
    size_t mine_before = 0;
    std::string where;  // the last script line the item ran for the first time ("map:event:line")
    uint32_t rng = 1;
    std::vector<std::pair<platform::Key, int>> down;
    struct {  // the new game's records ("zero")
        fieldscript::Inventory inv{};
        int32_t party = 0;
        uint32_t menu_flags = 0;
        std::array<int32_t, 24> slots{};
        std::array<uint8_t, 3> entry{};
        std::vector<ability::MemberImage> members;
    } start;
    std::unique_ptr<AutoPlay> play;  // ("auto", Milestone 218)
    std::FILE *cover = nullptr;
    std::set<std::array<int, 4>> seen, mine;  // (the process's, the item's)
    std::vector<std::array<int, 4>> fresh;

    bool Load(const char *path);
    void Line(int scenario, int map, int event, int line);
    void EndItem(const char *how);
    [[noreturn]] void Finish(const char *how);
    uint32_t Rand(uint32_t n);
    void Press(PadInput &in, platform::Key k, int ticks);
    void ReleaseDue(PadInput &in, bool all);
};

}  // namespace ffd::game
