// auto_plan.h -- the auto-player's look ahead (PHASE2.md STEP 6 (b), Milestone 219; auto_plan.cpp says how it searches).
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <utility>
#include <vector>

#include "fs/event_data.h"

namespace ffd::game::autoplan {

constexpr int kSomewhere = -4;     // hop: it carries the player off, nobody knows where to
constexpr int kScenario = 100000;  // a map's number here: its scenario * kScenario + its number there

using Word = std::array<int, 3>;  // (0 flag / 1 variable / 2 item, type, index)

struct World {
    int map = 0;                                                    // where the player stands
    int group = 0;                                                  // the group of story words read now
    int story = 0;                                                  // the scenario being played (its maps may be another's: scenario 11)
    std::function<int(const Word &)> word;                          // the live value
    std::function<const std::vector<fs::EventData> &(int)> events;  // a map's events
    std::function<bool(const fs::EventData &)> other_appears;       // the conditions the search does not model (member, timer), now
    std::function<int(int, int, int, bool)> reach; // (map, region, event, the story has changed since) -> the cost of walking there, < 0: not there. region -2: here and now, -3: riding
    std::function<int(int, int, int)> region_of;   // (map, x, y) -> the region that cell is known to lie in, -1: not known
    std::function<int(int, int)> again;            // (map, event) -> how often it was asked for nothing since the story last went on
    std::function<int(const Word &, int, int)> hoped;  // (word, value, map * 1000 + event) -> how often it was aimed at there in vain
    std::function<int(int, int)> party;            // GetReferenceParty(0, type, index), now
    std::function<int(int, int, int)> board;       // (map, region, event) -> the cost of getting on the ship / airship that stands there, -1: none
    std::function<int(int, int)> hop;              // (map, event) -> the region of the same map its run leaves the player in, -1: where he was
    std::function<int(int, int, int)> arrives;     // (map, event, map it leads to) -> the region it was seen to arrive in, -1: not taken yet
    std::function<bool(int, const std::function<int(const Word &)> &)> tried;  // (event of the live map, the words then) -> seen out of reach with the levers so
    std::function<int(int, int, int)> turned;      // (map, event, map it is to lead to) -> how often it led elsewhere
    const std::set<std::pair<Word, int>> *seen = nullptr;  // the story words' values met so far
    const std::set<int> *visited = nullptr;                // maps entered so far
    std::set<std::pair<int, int>> want;                    // not empty: only these count as goals, (map, event) or (map, -1) for a map never entered (tools/optional.py)
    std::set<std::pair<Word, int>> guide;                  // not empty: only these count as goals (tools/playthrough_guide.txt), and the scenario's end
};

struct Plan {
    int event = -1;            // the first event to visit (-1: nothing found)
    std::vector<int> answers;  // what to answer when it asks (the numbers of the choices, in order)
    Word goal{-1, 0, 0};       // the story word the whole way ends at (-1: a new map; -2: the scenario's end; -3: a wanted event)
    int value = 0, cost = 0, steps = 0, nodes = 0, goal_map = 0, goal_event = 0;
    long lines = 0, dear_lines = 0;  // script lines read, and by the dearest event
    std::pair<int, int> dear;
    std::vector<std::array<int, 3>> way;   // the whole way: (map, region, event)
    std::set<std::pair<int, int>> places;  // (map, region) the search got to
};

int GroupOf(int scenario);
bool Portal(const fs::EventData &e);
Plan Search(const World &w, int most_nodes);

}  // namespace ffd::game::autoplan
