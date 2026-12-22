// auto_play.h -- the auto-player of the continuous playthrough (PHASE2.md STEP 6 (b), Milestone 218; auto_play.cpp says how it chooses).
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <tuple>
#include <vector>

#include "fs/event_data.h"
#include "fs/map_data.h"
#include "platform/platform.h"

namespace ffd::game {

struct AutoPlay {
    using Map = std::pair<int, int>;  // (scenario, map)
    struct Known {                    // what a script line reads and where the event leads, read once from its lines
        std::set<std::array<int, 3>> reads;  // (0 flag / 1 variable / 2 item, type, index)
        std::set<std::array<int, 3>> local;  // (the same, those that last only as long as the map)
        std::set<int> dests;                 // maps it can go to
        bool battle = false;
    };
    struct Done {
        int runs = 0, fails = 0;
        uint64_t hash = 0;       // the words it reads as they were after its last run
        uint64_t local = 0;      // ... with the words of the map's own
        uint64_t fail_hash = 0;  // the story words when it could not be reached
    };
    std::map<std::array<int, 3>, Known> known;
    std::map<std::array<int, 3>, Done> done;
    std::map<int, fs::MapPackIndex> packs;                // the scenarios' map packs
    std::map<Map, std::vector<fs::EventData>> seen_maps;  // the events of every map entered
    struct Region {  // what can be walked to without leaving the map
        std::set<int> ways, events;
    };
    std::map<Map, std::vector<Region>> regions;
    std::map<std::array<int, 3>, std::array<int, 3>> edges;  // (scenario, map, way out) -> (scenario, map, region) it led to
    std::array<int, 3> came{-1, -1, -1};                     // the way out just taken
    std::set<int> ran;                                    // the events that ran on this map since the last choice
    int target = -1, age = 0, face = 0, round = 0, map_load = -1, counted = -1, idle = 0;
    Map last{-1, -1};
    long ticks = 0, limit = 0, fresh_at = 0;
    size_t fresh_n = 0;
    std::array<int, 3> at{};  // where the player stands (layer, x, y) and for how many ticks a direction has been held there
    int held = 0;
    bool sailed = false;  // (the ship, the chocobo has moved since he got on; the direction held on the tick before)
    int goal_was = -1;
    std::set<int> now;                         // the events that ran on this visit of the map
    int fight = 0;                             // ticks in this battle
    bool saving = false, menu_mine = false, first_seen = false;
    bool look = false;
    std::map<int, std::array<int, 2>> balk_at;  // ... and where he stood the last time: a floor that hurts on every cell balks nobody
    std::map<int, int> balked;                 // the events that ran on the way to the target, how often each
    int ride = 0;                              // ticks on a chocobo
    std::map<std::array<int, 3>, int> misses;  // an event not reached / a way that did not lead out, in this round
    std::map<std::array<int, 3>, int> tries;   // an event's runs in this round
    std::set<std::array<int, 6>> walls;  // (scenario, map, layer, x, y, direction): steps the game refused (a chara, a script)
    int choice_want = -1, choices = 0, asked = 0;
    std::set<int> raised;  // members given their level (the listed exception)
    int level = 0;
    // The visits to the menu (auto_menu.cpp): 1 Optimum, 2 a Phoenix Down, 3 a Megalixir
    int chore = 0, chore_at = 0, down = -1, no_menu = -1, visits = 0, ride_for = -1, last_ride = -1, grind = 0, floor = -1, drawn = -1, held_up = 0, sign = 0, signs = -1, potion = 0, shift = 0, stock = 0, refused = 0;
    std::set<std::array<int, 4>> no_land;      // (scenario, map, x, y): the ground refused
    std::set<std::array<int, 3>> no_ride;     // (scenario, map, event): the open world's airship does not get there
    std::map<std::array<int, 3>, int> path;   // (layer, x, y) -> the direction there: the way found, its next cells
    std::array<int, 2> path_of{-1, -1};       // (map load, target)
    bool guide_only = false, want_only = false;
    std::map<std::array<int, 3>, int> want;   // (scenario, map, event or -1) still wanted (FFD_AUTO_WANT) -> the event's runs when this part began
    std::map<std::array<int, 3>, int> want_tries;  // ... planned for so often in this part, in vain
    std::map<std::array<int, 3>, int> want_steps;  // ... the fewest steps left so far
    bool want_read = false;
    int no_save = -1, save_map = -1, save_tries = 0;  // (the map load that lets nobody save; ticks tried on this one)
    std::map<std::array<int, 4>, int> shut;    // (scenario, map, region, event) -> visits on which it could not be walked to
    int shut_at = -1, stairs = -1, climb = 0, climb_map = -1, climb_dir = -1;  // (stairs: the map load whose stairs led nowhere)
    std::set<std::tuple<int, int, int, uint64_t>> tried;  // (scenario, map, event, how the levers stood): out of reach then
    long menu_next = 0;
    int healed = 0, waste = 0, raise = 0, other = 0;
    int job_tries = 0, job_slot = -1, job_right = 0, job_new = 0;  // (tools/optional.py: a member takes the job that shows what is hidden; the party place, the steps to the right on the Job page)
    int rows = 0, swaps = 0, sorted = 0;  // (visits to the Row page: to the front, a bench member in)  // (battle: ticks until the next healing item; ticks since the enemies last lost HP)
    int64_t foes = 0, foes_last = 0, ours = 0;
    bool hurt = false;  // (they did lose HP in this fight)
    bool equip_due = false;
    std::vector<platform::Key> chore_keys;
    size_t chore_key = 0;
    // What the look ahead (auto_plan.h) needs and leaves behind:
    std::set<std::pair<std::array<int, 3>, int>> seen;             // the story words' values met so far
    std::map<std::pair<std::array<int, 3>, std::pair<int, int>>, int> hoped;  // (word, (value, by which event)) aimed at in vain since the last new one, how often
    std::map<std::array<int, 3>, int> again;                       // (scenario, map, event) visited for a plan since then
    std::map<std::array<int, 4>, uint64_t> no_way;                 // (scenario, map, region or -1, event): could be asked, not walked to; the story then
    std::map<std::array<int, 4>, int> land;                        // (scenario, map, x, y) -> the region
    std::map<std::array<int, 3>, int> hops;                        // (scenario, map, event) -> the region of the same map it carries the player to
    std::array<int, 4> stood{-1, -1, -1, -1};                      // (map load, region) of the last look, the last event run since
    std::map<std::array<int, 6>, int> pushed;                      // steps an event undid, how often
    std::array<int, 6> step{-1, -1, -1, -1, -1, -1};
    std::set<std::array<int, 3>> leave;                            // (scenario, map, event) the party was beaten at twice (tools/playthrough.py): not now
    std::map<std::array<int, 4>, long> no_want;                    // (the same for the wanted places)
    std::map<std::array<int, 4>, long> no_plan;                    // (scenario, map, region, how much was seen) -> when the look ahead found nothing
    std::map<Map, std::pair<int, int>> vehicles;                   // where a ship / an airship was last seen: its event, the region
    std::set<std::array<int, 3>> no_ship;                          // (scenario, map, region) looked over: it does not stand there
    std::set<int> visited;                                         // maps of this scenario entered
    std::array<int, 2> arrived{-1, -1}, entry{-1, -1};             // where the player could first walk; where the way in led
    int entry_load = -1, entry_seen = -1;
    std::vector<int> answers;                                      // for the target's questions
    size_t answered = 0;
    std::pair<std::array<int, 3>, std::pair<int, int>> aim{{-9, 0, 0}, {0, 0}};
    int aim_steps = 0, seen_in = -1;
    std::map<std::array<int, 3>, int> used;                        // ways out taken without a plan since something new was seen: two doors are no way on
    uint64_t story_now = 0;                                       // the story words (AutoStep's hash) as they are now
    std::vector<int8_t> pass;                                     // a world map's steps (CheckMovePass, -1 not asked yet), kept for a while
    std::array<long, 4> pass_of{-1, -1, -1, -1};                  // (map load, vehicle or -1, when made, held then)
    int resume = -1, resumed = 0;                                  // a battle on the way: the target again afterwards; so often in a row on this map
    bool fought = false;
    bool planned = false;                                          // the target is a plan's

    void NextRound();
    void Save(const std::string &path) const;
    bool Load(const std::string &path);
};

}  // namespace ffd::game
