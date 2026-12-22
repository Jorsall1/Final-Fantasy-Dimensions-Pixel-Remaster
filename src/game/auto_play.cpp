// auto_play.cpp -- the auto-player of the continuous playthrough (PHASE2.md STEP 6 (b), Milestone 218; tools/playthrough.py).
//
// PARITY-FILE: ENHANCEMENT test driver (the plan step "auto <ticks> <level>" of game/event_sweep.cpp). It plays the live field with
// the pad's keys only and sets no story flag, variable, place or item. How it finds the story without a route written down:
//   - it reads each event's own script: which flags, variables and items its IF lines ask for, and to which maps it leads;
//   - an event is worth a visit when it has never run, or when a word it reads has changed since its last run (nobody is asked the
//     same thing twice for nothing); the nearest one goes first;
//   - when nothing is left within reach it takes the way out that leads, over the regions it knows, to the nearest place that has one or to a
//     way out never taken (a region: what can be walked to without leaving the map; where a way led is remembered);
//   - when no map has one, everybody is asked again, and the choices (Yes / No, lists) take the next answer.
// The one thing set from outside: a member's level when he joins (the listed exception; <level> 0: never).
//
// This software may be modified and distributed under the terms of the MIT license.
#include "game/auto_play.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <fstream>
#include <sstream>

#include "game/auto_plan.h"
#include "game/event_sweep.h"
#include "game/field_scene.h"

namespace ffd::game {

using platform::Key;

namespace {

constexpr int kSelect = 1, kActiveHit = 2, kPassiveHit = 3, kRangeTrigger = 6, kRangeAlways = 7, kRangeSelect = 8;
constexpr int kDx[4] = {0, 0, -1, 1}, kDy[4] = {-1, 1, 0, 0};  // (platform::Key's order: up, down, left, right)

int S16(const std::vector<uint8_t> &l, size_t i) { return i + 1 < l.size() ? static_cast<int16_t>(l[i] << 8 | l[i + 1]) : 0; }
int S32(const std::vector<uint8_t> &l, size_t i) {
    return i + 3 < l.size() ? static_cast<int32_t>(static_cast<uint32_t>(l[i]) << 24 | static_cast<uint32_t>(l[i + 1]) << 16 | static_cast<uint32_t>(l[i + 2]) << 8 | l[i + 3]) : 0;
}
// The casino's machines and tables (scenario 7's maps 320 / 390: they go on for as long as somebody plays) are left to the optional part.
bool AutoLeft(int scenario, int map, int event) { return scenario == 7 && (map == 320 || map == 390) && ((event >= 13 && event <= 18) || event == 24 || event == 25 || event == 32 || event == 33 || event == 30); }

uint64_t Mix(uint64_t h, int64_t v) { return (h ^ static_cast<uint64_t>(v)) * 1099511628211ull + 0x9e3779b97f4a7c15ull; }

// What the event's lines read and where they lead, with the map's events it calls (EVENTS.md / TRIGGERS.md: IF, VARIABLE, VARIABLE_SET_LIST,
// CALL 260 = go to map [2:0], CALL 257 = a battle).
void Read(const std::vector<fs::EventData> &evs, int id, AutoPlay::Known &k, std::set<int> &in) {
    if (!in.insert(id).second) return;
    for (const fs::EventData &e : evs) {
        if (e.id() != id) continue;
        int r0 = -1;
        for (const std::vector<uint8_t> &l : e.lines) {
            if (l.empty()) continue;
            if (l[0] == kOpIf && l.size() > 0x17) {
                for (const size_t s : {size_t{3}, size_t{0xd}}) {
                    const int kind = l[s], type = S16(l, s + 3), index = S32(l, s + 5);
                    if (kind == 1 && (type == 1 || type == 4 || type == 5)) k.reads.insert({0, type, index});
                    if (kind == 3 && (type == 1 || type == 4)) k.reads.insert({1, type, index});
                    if ((kind == 1 && type == 2) || (kind == 3 && type == 3)) k.local.insert({kind == 1 ? 0 : 1, type, index});
                    if (kind == 7) k.reads.insert({2, 0, S16(l, s + 1)});
                }
            } else if (l[0] == kOpVariableSetList && l.size() > 8 && l[1] == 2 && S16(l, 3) == 0) {
                r0 = S32(l, 5);
            } else if (l[0] == kOpVariable && l.size() > 16 && l[1] >= 9 && l[1] <= 10 && S16(l, 3) == 2 && S16(l, 5) == 0 && S16(l, 7) == 0) {
                r0 = S32(l, l.size() - 4);
            } else if (l[0] == kOpCall && l.size() > 6 && !(l[2] & 1)) {
                const int to = S16(l, 3);
                if (to == 260 && r0 >= 0) k.dests.insert(r0);
                else if (to == 257) k.battle = true;
                else if (to < 256) Read(evs, to, k, in);
            }
        }
    }
}

}  // namespace

// PARITY: ENHANCEMENT test tool: what the auto-player remembers, for the part that goes on from the save
void AutoPlay::Save(const std::string &path) const {
    std::ofstream f(path);
    for (const auto &[k, d] : done) f << "done " << k[0] << ' ' << k[1] << ' ' << k[2] << ' ' << d.runs << ' ' << d.fails << ' ' << d.hash << ' ' << d.fail_hash << '\n';
    for (const auto &[m, rs] : regions)
        for (size_t r = 0; r < rs.size(); ++r) {
            for (const int x : rs[r].ways) f << "region " << m.first << ' ' << m.second << ' ' << r << " 1 " << x << '\n';
            for (const int x : rs[r].events) f << "region " << m.first << ' ' << m.second << ' ' << r << " 0 " << x << '\n';
        }
    for (const auto &[k, to] : edges) f << "edge " << k[0] << ' ' << k[1] << ' ' << k[2] << ' ' << to[0] << ' ' << to[1] << ' ' << to[2] << '\n';
    for (const int m : raised) f << "raised " << m << '\n';
    for (const auto &[w, v] : seen) f << "seen " << w[0] << ' ' << w[1] << ' ' << w[2] << ' ' << v << '\n';
    for (const auto &[k, r] : land) f << "land " << k[0] << ' ' << k[1] << ' ' << k[2] << ' ' << k[3] << ' ' << r << '\n';
    for (const auto &[m, v] : vehicles) f << "vehicle " << m.first << ' ' << m.second << ' ' << v.first << ' ' << v.second << '\n';
    for (const auto &k : leave) f << "leave " << k[0] << ' ' << k[1] << ' ' << k[2] << '\n';
    for (const auto &[k, r] : hops) f << "hop " << k[0] << ' ' << k[1] << ' ' << k[2] << ' ' << r << '\n';
    for (const auto &[k, n] : hoped) f << "hoped " << k.first[0] << ' ' << k.first[1] << ' ' << k.first[2] << ' ' << k.second.first << ' ' << k.second.second << ' ' << n << '\n';
    for (const auto &[k, n] : again) f << "again " << k[0] << ' ' << k[1] << ' ' << k[2] << ' ' << n << '\n';
    for (const auto &k : no_ride) f << "noride " << k[0] << ' ' << k[1] << ' ' << k[2] << '\n';
    f << "chapter " << seen_in << '\n';
    f << "round " << round << ' ' << choices << '\n';
}

// PARITY: ENHANCEMENT test tool
bool AutoPlay::Load(const std::string &path) {
    std::ifstream f(path);
    for (std::string line; std::getline(f, line);) {
        std::istringstream in(line);
        std::string op;
        int a = 0, b = 0, c = 0, n = 0;
        in >> op;
        if (op == "done") {
            Done d;
            in >> a >> b >> c >> d.runs >> d.fails >> d.hash >> d.fail_hash;
            done[{a, b, c}] = d;
        } else if (int e = 0; op == "region" && in >> a >> b >> c >> n >> e) {
            std::vector<Region> &rs = regions[{a, b}];
            if (rs.size() <= static_cast<size_t>(c)) rs.resize(static_cast<size_t>(c) + 1);
            (n ? rs[static_cast<size_t>(c)].ways : rs[static_cast<size_t>(c)].events).insert(e);
        } else if (std::array<int, 3> to{}; op == "edge" && in >> a >> b >> c >> to[0] >> to[1] >> to[2]) {
            edges[{a, b, c}] = to;
        } else if (op == "raised" && in >> a) {
            raised.insert(a);
        } else if (op == "seen" && in >> a >> b >> c >> n) {
            seen.insert({{a, b, c}, n});
        } else if (int r = 0; op == "land" && in >> a >> b >> c >> n >> r) {
            land[{a, b, c, n}] = r;
        } else if (int v = 0, place = 0; op == "hoped" && in >> a >> b >> c >> v >> place >> n) {
            hoped[{{a, b, c}, {v, place}}] = n;
        } else if (op == "vehicle" && in >> a >> b >> c >> n) {
            vehicles[{a, b}] = {c, n};
        } else if (op == "noride" && in >> a >> b >> c) {
            no_ride.insert({a, b, c});
        } else if (op == "leave" && in >> a >> b >> c) {
            leave.insert({a, b, c});
        } else if (op == "hop" && in >> a >> b >> c >> n) {
            hops[{a, b, c}] = n;
        } else if (op == "again" && in >> a >> b >> c >> n) {
            again[{a, b, c}] = n;
        } else if (op == "chapter") {
            in >> seen_in;
        } else if (op == "round") {
            in >> round >> choices;
        }
    }
    return !done.empty();
}

// Nothing new anywhere: everybody may be asked again, every way tried again.
// PARITY: ENHANCEMENT test tool
void AutoPlay::NextRound() {
    if (++round % 40 == 0) leave.clear();
    used.clear(), again.clear(), idle = 0, tries.clear(), misses.clear(), walls.clear(); }

// The events of a map of the scenario being played (the pack's, read once).
// PARITY: ENHANCEMENT test tool
const std::vector<fs::EventData> &FieldScene::AutoEvents(GameCore &game, const std::pair<int, int> &m) {
    auto &maps = sweep_->play->seen_maps;
    const auto it = maps.find(m);
    if (it != maps.end()) return it->second;
    std::vector<fs::EventData> &out = maps[m];
    std::vector<uint8_t> bytes;
    std::string err;
    // (from scenario 11 on the maps of the earlier ones are walked again: each one's pack is opened when it is asked for)
    auto &packs = sweep_->play->packs;
    auto pack = packs.find(m.first);
    if (pack == packs.end()) {
        pack = packs.emplace(m.first, fs::MapPackIndex{}).first;
        if (m.first < 0 || m.first > 15 || m.first == 13 || !pack->second.Load(*game.assets().obb, m.first, &err)) pack->second = {};
    }
    if (!pack->second.ReadMap(*game.assets().obb, m.second, &bytes, &err) || !fs::ParseMapEvents(bytes, &out, &err)) out.clear();
    return out;
}

// The keys while a script, a message, a choice, a menu page or a battle has the screen; false: the player can walk.
// PARITY: ENHANCEMENT test tool
bool FieldScene::AutoKeys(PadInput &in, bool busy) {
    EventSweep &s = *sweep_;
    AutoPlay &a = *s.play;
    const auto tap = [&](Key k) { s.Press(in, k, 2); };
    if (menu_.active()) {
        ++s.menu_ticks;
        if (s.n % 8 == 0) {
            if (menu_.save_open()) tap(s.menu_ticks > 200 && s.menu_ticks / 8 % 6 == 0 ? Key::Up : Key::Confirm);  // (the clear save asks, saves; over an old file: Yes)
            else if (menu_.open_page() == 15) {  // (the name offered is taken; without one, two letters are typed)
                static constexpr Key kName[] = {Key::Start, Key::Start, Key::Up, Key::Confirm, Key::Confirm, Key::Start, Key::Start, Key::Confirm};
                tap(kName[s.menu_ticks / 8 % 8]);
            }
            else tap(s.menu_ticks < 60 ? Key::Cancel : s.menu_ticks / 8 % 5 == 0 ? Key::Start : s.menu_ticks / 8 % 5 < 3 ? Key::Cancel : Key::Confirm);
        }
        if (s.menu_ticks > 6000) s.Finish("auto: menu stuck");
        return true;
    }
    s.menu_ticks = 0;
    a.fight = battle_.active() ? a.fight + 1 : 0;
    a.fought |= a.fight > 0;
    if (!battle_.active()) a.healed = a.waste = 0, a.foes = 0, a.hurt = false;
    if (battle_.active()) {
        if (a.healed > 0) --a.healed;
        if (const int64_t ours = battle_.AutoParty(); std::exchange(a.ours, ours) + (a.raise ? 0 : 400) < ours && a.healed > 20) a.healed = 20;  // (it has come: look again)
        const int64_t hp = battle_.AutoFoes();
        if (hp < std::exchange(a.foes_last, hp)) a.fresh_at = a.ticks;  // (a long fight that goes on is progress)
        // (fewer HP than ever: Attack works. In a second form with new HP it counts on, and the targets change now and then)
        if (hp < a.foes || a.fight <= 1) a.hurt = a.fight > 1, a.waste = 0, a.foes = hp;
        else ++a.waste;
    }
    if (!battle_.active()) a.potion = 0;
    if (a.potion && s.n % 5 != 0) return true;  // (on the way through the lists: no other key between)
    if (battle_.active() && a.level > 0 && s.n % (a.potion ? 5 : 8) == 0) {  // (somebody is low: a Megalixir for the party from the acting member's Item list)
        // (first whoever is down: a Phoenix Down on him; then the Megalixir)
        static const char *const tune = std::getenv("FFD_AUTO_LOW");
        const int low = tune ? std::atoi(tune) : 70;
        static const char *const tune2 = std::getenv("FFD_AUTO_WAIT");
        const int wait = tune2 ? std::atoi(tune2) : 300;
        const int down = battle_.AutoDown();
        if (!a.potion) a.raise = down >= 0 && events_vm_.ItemCount(426) > 0 && !battle_.AutoLow(low);
        const int item = a.raise ? 426 : 504;
        const int k = (((battle_.AutoLow(low) || a.raise) && !a.healed) || a.potion) && events_vm_.ItemCount(item) > 0 ? battle_.AutoItemKey(item, a.raise ? down : -1) : -1;
        if (k < 0 && a.potion) a.healed = 120;  // (ordered: it takes a while to come; nobody else spends one meanwhile)
        a.potion = k >= 0 ? a.potion + 1 : 0;
        if (a.potion >= 90) {  // (he cannot: silenced hands, a list without it; somebody else, later)
            std::printf("auto: tick %ld no way to item %d in the battle\n", a.ticks, item);
            a.potion = 0, a.healed = 600;
            tap(Key::Cancel);
            return true;
        }
        if (std::getenv("FFD_AUTO_DEBUG") && k >= 0) std::printf("auto: fight %d item %d key %d step %d\n", a.fight, item, k, a.potion);
        if (k >= 0) {
            tap(static_cast<Key>(k));
            // (the order is given: the next member's menu opens at once, he does not order the same again)
            if (battle_.AutoTargets() && battle_.AutoPage() == 3 && k == static_cast<int>(Key::Confirm)) a.potion = 0, a.healed = wait;  // (until it has come)
            return true;
        }
    }
    if (battle_.active() && a.waste > 500 && !a.potion && battle_.AutoTargets()) {  // (nobody loses HP: the next enemy instead)
        if (s.n % 8 == 0) tap(++a.other % 2 ? Key::Down : Key::Confirm);
        return true;
    }
    if (a.fight > 1500 && a.waste > (a.hurt && battle_.AutoBoss() ? 20000 : 1200)) {  // (Attack does not hurt them: L + R held = Run; then, where nobody can run, the other commands in turn)
        const int t = a.fight % 1500;
        if (t > 1440 && t % 10 == 0) tap(Key::Cancel);  // (an open list holds the fight in Wait mode: out of it first)
        if (t == 0) {
            s.Press(in, Key::L, 500), s.Press(in, Key::R, 500);
            std::printf("auto: tick %ld runs from the battle (%d ticks)\n", a.ticks, a.fight);
        }
        if (t > 520 && t <= 1440 && s.n % 8 == 0) {
            const int k = static_cast<int>(s.n / 8) % 5, turn = a.fight / 1500 % 3;
            tap(k < turn ? Key::Down : Key::Confirm);
        }
        return true;
    }
    if (choice_active_ && !choice_labels_.empty()) {
        const int n = static_cast<int>(choice_labels_.size());
        if (a.choice_want < 0) {  // (the first answer first; the next one when the same event asks again)
            const auto d = a.done.find({chapter_, map_id_, events_vm_.running_id()});
            a.choice_want = a.answered < a.answers.size() ? std::min(a.answers[a.answered++], n - 1) : ((d == a.done.end() ? 0 : d->second.runs) + a.round + a.asked) % n;
            if (++a.asked > 12) a.choice_want = a.asked % 16 < 12 ? n - 1 : a.asked / 16 % n;  // (some ask again until they like the answer; a shop's list: its last line leaves)
            ++a.choices;
        }
        if (s.n % 8 == 0) tap(choice_cursor_ == a.choice_want ? Key::Confirm : Key::Down);
        return true;
    }
    if (a.choice_want >= 0) a.choice_want = -1;
    if (busy && !battle_.active() && !MessageBusy() && !SentenceShown() && a.held_up < 200) return true;  // (nothing to answer: a tap now would pull the lever he stands at once more)
    if (busy && s.n % (a.held_up > 600 && a.held_up % 2000 < 1000 ? 100 : 6) == 0) tap(Key::Confirm);  // (the tap that ends a talk may begin it again: slower after a while)
    return busy;
}

// What a save must bring back: the story's flags and variables, the gil and the bags, the party, every member's record (printed at the save
// and after the load: tools/playthrough.py compares the two lines).
// PARITY: ENHANCEMENT test tool
void FieldScene::AutoState(const char *when) {
    uint64_t flags = 1, vars = 1, bag = 1, party = 1, member = 1;
    // (what the map's own start writes on every entry -- "where the party came in" -- is no part of the save: left out on both sides, and named)
    std::set<std::array<int, 3>> own;
    for (const fs::EventData &e : events_)
        if (e.boot() == 4 || e.boot() == 5 || e.boot() == kRangeAlways)
            for (const std::vector<uint8_t> &l : e.lines)
                if (l.size() > 8 && l[0] == kOpVariable && !(l[2] & 3) && (S16(l, 3) == 1 || S16(l, 3) == 4)) own.insert({1, S16(l, 3), S16(l, 5)});
    for (const int t : {1, 4}) {
        for (int i = 0; i < fieldvar::GetFlagSize(t) * 32 && i < 4096; ++i) flags = Mix(flags, events_vm_.GetFlag(t, i));
        for (int i = 0; i < fieldvar::GetVariableSize(t); ++i) vars = Mix(vars, own.count({1, t, i}) ? 0 : events_vm_.GetVariable(t, i));
    }
    if (!own.empty()) {
        std::printf("auto: not compared on this map:");
        for (const auto &k : own) std::printf(" variable %d:%d", k[1], k[2]);
        std::printf("\n");
    }
    const auto &inv = events_vm_.inventory();
    for (size_t b = 0; b < inv.count.size(); ++b)
        for (size_t i = 0; i < inv.count[b].size(); ++i) bag = Mix(Mix(bag, inv.count[b][i]), inv.order[b][i]);
    for (const auto &m : inv.magic)
        for (const uint8_t v : m) bag = Mix(bag, v);
    for (const uint8_t v : inv.jobs) bag = Mix(bag, v);
    for (int i = 0; i < 8; ++i) party = Mix(party, events_vm_.PartySlot(i));
    for (const auto &r : battle_.records())
        for (const size_t o : {size_t{0x34}, size_t{0x38}, size_t{0x4e}, size_t{0x50}, size_t{0x52}, size_t{0x54}, size_t{0x56}, size_t{0x5c}, size_t{0x64}, size_t{0xc0}, size_t{0x114}, size_t{0x118}, size_t{0x11c}, size_t{0x134}})
            member = Mix(member, r[o] | r[o + 1] << 8);
    std::printf("auto: state %s: map %d:%d (%d,%d) gil %d flags %016llx vars %016llx bag %016llx party %016llx members %016llx\n", when, chapter_, map_id_, hero().cx,
                hero().cy, events_vm_.money(), static_cast<unsigned long long>(flags), static_cast<unsigned long long>(vars),
                static_cast<unsigned long long>(bag), static_cast<unsigned long long>(party), static_cast<unsigned long long>(member));
    std::printf("auto: flags %s:", when);  // (for the reader: where the story stands)
    for (int i = 0; i < fieldvar::GetFlagSize(1) * 32 && i < 4096; ++i)
        if (events_vm_.GetFlag(1, i)) std::printf(" %d", i);
    std::printf("\nauto: variables %s:", when);
    for (int i = 0; i < fieldvar::GetVariableSize(1); ++i)
        if (const int v = events_vm_.GetVariable(1, i)) std::printf(" %d=%d", i, v);
    std::printf("\nauto: party %s:", when);
    for (int i = 0; i < 8; ++i)
        if (const int m = events_vm_.PartySlot(i); m >= 0) std::printf(" %d(%d/%d)", m, battle_.MemberWord(m, 0x118), battle_.MemberWord(m, 0x1f0));
    std::printf("\n");
}

// The part begins: the state the save brought back (or, for the canaries, one that is not it).
// PARITY: ENHANCEMENT test tool
void FieldScene::AutoBegin() {
    {  // (FFD_AUTO_CANARY=flag / item: a story flag dropped, an item lost in the save -> playthrough.py's state check fails)
        const char *canary = std::getenv("FFD_AUTO_CANARY");
        bool drop = canary && *canary == 'f';
        for (int i = 0; drop && i < 4096; ++i)
            if (events_vm_.GetFlag(1, i)) events_vm_.SetFlagBit(1, i, false), drop = false;
        if (drop) events_vm_.SetFlagBit(1, 1, true);  // (none set yet: one too many)
        int lost = canary && *canary == 'i' ? 1 : 0;
        for (int i = 1; lost && i < 0x280; ++i)
            if (events_vm_.ItemCount(i) > 0) events_vm_.AddItem(i, -1), lost = 0;
        if (lost) events_vm_.AddMoney(-1);  // (an empty bag: a gil)
    }
    AutoState("begun");
}

// The part's ticks are over and the player is free: the menu's Quick Save, by the pad (it leaves to the title, where the next part resumes).
// PARITY: ENHANCEMENT test tool
bool FieldScene::AutoSave(PadInput &in) {
    EventSweep &s = *sweep_;
    AutoPlay &a = *s.play;
    if (events_vm_.GetFlag(0, 14)) return false;  // (not from a vehicle: the auto-player gets off first)
    if (a.no_save == maps_loaded_) return false;
    if (std::exchange(a.save_map, maps_loaded_) != maps_loaded_) a.save_tries = 0;
    if (++a.save_tries > 1500) {  // (no saving here -- a scene's map, the escape at the end: on with the story, on the next map again)
        std::printf("auto: tick %ld map %d:%d no save here\n", a.ticks, chapter_, map_id_);
        a.no_save = maps_loaded_, a.saving = false;
        return false;
    }
    if (s.n % 10 != 0) return true;
    if (!menu_.active()) {
        s.ReleaseDue(in, true);
        s.Press(in, Key::Menu, 2);
        a.menu_mine = true;
        return true;
    }
    if (const int hand = menu_.top_hand(); hand >= 0 && hand != 8 && !a.saving) {
        s.Press(in, hand < 8 ? Key::Down : Key::Up, 2);
        return true;
    }
    if (!std::exchange(a.saving, true)) AutoState("saved");
    s.Press(in, Key::Confirm, 2);  // (Quick Save, the question's Yes, "saved")
    return true;
}

// The main story's words of a scenario (FFD_AUTO_GUIDE: tools/playthrough_guide.txt, what a player reads in a guide book): "<scenario>
// <stage> <0 flag / 1 variable> <type> <group * 100000 + index> <value>" a line; a stage once the ones before it are complete. They only say what to look for first; nothing is set.
// PARITY: ENHANCEMENT test tool
struct Hint {
    int stage;
    autoplan::Word word;
    int value;
};
static const std::vector<Hint> &Guide(int story) {
    static std::map<int, std::vector<Hint>> all;
    static const bool read = [] {
        const char *f = std::getenv("FFD_AUTO_GUIDE");
        std::ifstream in(f ? f : "");
        for (std::string l; std::getline(in, l);) {
            int s, g, k, t, i, v;
            if (std::sscanf(l.c_str(), "%d %d %d %d %d %d", &s, &g, &k, &t, &i, &v) == 6) all[s].push_back({g, {k, t, i}, v});
        }
        return true;
    }();
    (void)read;
    return all[story];
}

// The airship cannot land beside that event: another one of the same valley or island (what was walked to together) where it may.
// PARITY: ENHANCEMENT test tool
int FieldScene::RideNear(const AutoPlay &a, int id) const {
    const auto rs = a.regions.find({11, 1});
    if (rs == a.regions.end() || !a.no_ride.count({11, 1, id})) return -1;
    for (const AutoPlay::Region &r : rs->second)
        if (r.ways.count(id))
            for (const int x : r.ways)
                if (x != id && !a.no_ride.count({11, 1, x})) return x;
    return -1;
}

// How the levers of this map stand: the flags (types 1 and 2) that what one speaks to here writes, with their values by `word`.
// PARITY: ENHANCEMENT test tool
uint64_t FieldScene::AutoLevers(const std::function<int(const std::array<int, 3> &)> &word) const {
    std::set<std::array<int, 3>> words;
    for (const fs::EventData &e : events_)
        if (e.boot() >= 1 && e.boot() <= 3)
            for (const std::vector<uint8_t> &l : e.lines)
                if (l.size() > 7 && l[0] == kOpFlag && l[1] == 0 && (S16(l, 2) == 1 || S16(l, 2) == 2)) words.insert({0, S16(l, 2), S16(l, 4)});
    uint64_t h = 1469598103934665603ull;
    for (const auto &k : words) h = Mix(h, word(k));
    return h;
}

// A ride does not get to that event: not in this state of the story; the open world's airship never.
// PARITY: ENHANCEMENT test tool
void FieldScene::NoRide(AutoPlay &a, int id) {
    a.no_way[{chapter_, map_id_, -3, id}] = a.seen.size();
    if (chapter_ == 11 && map_id_ == 1 && events_vm_.GetVariable(0, 4) == 2) a.no_ride.insert({chapter_, map_id_, id});
}

// Which event brings the story on, as far as the scripts tell (auto_plan.cpp): the target and what to answer there.
// PARITY: ENHANCEMENT test tool
void FieldScene::AutoPlan(GameCore &game, int region, const std::function<int(int)> &walk) {
    AutoPlay &a = *sweep_->play;
    autoplan::World w;
    constexpr int kS = autoplan::kScenario;  // (a map's number for the search: its scenario's maps after another's)
    w.map = chapter_ * kS + map_id_, w.story = AutoStory(), w.group = events_vm_.GetVariable(5, 2);
    w.word = [&](const autoplan::Word &k) {
        if (k[0] == 2) return static_cast<int>(events_vm_.ItemCount(k[2]));
        const int g = k[1] == 1 ? k[2] / 100000 : w.group, index = k[1] == 1 ? k[2] % 100000 : k[2];
        if (g != w.group) events_vm_.SetVariable(5, 2, g);  // (another scenario's words: its group for this one look)
        const int v = k[0] == 0 ? static_cast<int>(events_vm_.GetFlag(k[1], index)) : events_vm_.GetVariable(k[1], index);
        if (g != w.group) events_vm_.SetVariable(5, 2, w.group);
        return v;
    };
    w.events = [&](int m) -> const std::vector<fs::EventData> & { return AutoEvents(game, {m / kS, m % kS}); };
    w.other_appears = [&](const fs::EventData &e) {
        fs::EventData x = e;
        x.hdr[9] = x.hdr[14] = x.hdr[19] = x.hdr[28] = 0;
        return events_vm_.CheckAppear(x);
    };
    w.reach = [&](int m, int r, int id, bool changed) {
        // (it turned the player back three times as the story stands: shut, until something else was done)
        // (never led out, eight times over: one more try each time the story has changed, whatever the search hopes to do before)
        if (const auto d = a.done.find({m / kS, m % kS, id}); d != a.done.end() && d->second.fails >= 8 && d->second.fail_hash == a.story_now && !a.edges.count({m / kS, m % kS, id})) return -1;
        if (const std::array<int, 3> k{m / kS, m % kS, id}; !changed)
            if (const auto n = a.misses.find(k); n != a.misses.end() && n->second >= 3)
                if (const auto d = a.done.find(k); d != a.done.end() && d->second.fail_hash == a.story_now) return -1;
        if (AutoLeft(m / kS, m % kS, id) || a.leave.count({m / kS, m % kS, id})) return -1;
        if (r != -2)  // (parked on the map's top row or in its corner: a script's helper, nobody walks there)
            for (const fs::EventData &e : AutoEvents(game, {m / kS, m % kS}))
                if (e.id() == id && (e.y() == 0 || (e.x() <= 4 && e.y() <= 5 && e.boot() >= kRangeTrigger) || (e.x() <= 2 && e.y() <= 2)) && e.w() < 3) {
                    const auto rs = a.regions.find({m / kS, m % kS});
                    if (rs == a.regions.end() || std::none_of(rs->second.begin(), rs->second.end(), [&](const AutoPlay::Region &g) { return g.ways.count(id) || g.events.count(id); })) return -1;
                }
        if (r == -2) {
            const int d = walk(id);
            return d < 0 ? -1 : d / 16;
        }
        if (r == -3) {  // (a ride gets nearly everywhere, until it was seen that it does not)
            const auto n = a.no_way.find({m / kS, m % kS, -3, id});
            for (const fs::EventData &e : AutoEvents(game, {m / kS, m % kS}))
                if (e.id() == id) return e.boot() == kRangeSelect || (e.x() <= 4 && e.y() <= 4) || (n != a.no_way.end() && n->second == a.seen.size() && RideNear(a, id) < 0) ? -1 : a.no_ride.count({m / kS, m % kS, id}) ? (m == w.map || m == 11 * kS + 1) && RideNear(a, id) >= 0 ? 7 : -1 : 5;
            return -1;
        }
        const auto rs = a.regions.find({m / kS, m % kS});
        if (rs == a.regions.end()) {  // (never seen: whatever is not parked in the corner)
            for (const fs::EventData &e : AutoEvents(game, {m / kS, m % kS}))
                if (e.id() == id) return e.x() <= 2 && e.y() <= 2 && e.boot() >= kRangeTrigger ? -1 : 2;
            return -1;
        }
        const auto in = [&](const AutoPlay::Region &g) { return g.ways.count(id) || g.events.count(id); };
        if (r >= 0 && r < static_cast<int>(rs->second.size()) && in(rs->second[static_cast<size_t>(r)])) return 1;
        if (r < 0 && std::any_of(rs->second.begin(), rs->second.end(), in)) return m == 11 * kS + 1 ? 40 : 2;  // (the open world: set down anywhere, it is far)
        if (r < 0) return m == 11 * kS + 1 ? 40 : 3;  // (come in by a cell not known yet: perhaps)
        // (the open world's valleys and islands: walked over once, they are what they are)
        if (m == 11 * kS + 1 && r < static_cast<int>(rs->second.size())) return -1;
        const auto n = a.no_way.find({m / kS, m % kS, r, id});
        if (n != a.no_way.end()) return n->second == a.seen.size() && !changed ? -1 : 8 + 8 * std::min(a.shut[{m / kS, m % kS, r, id}], 20);
        return std::any_of(rs->second.begin(), rs->second.end(), in) ? 6 : 4;
    };
    w.region_of = [&](int m, int x, int y) {
        if (m == w.map && x < 0) return region;
        const auto l = a.land.find({m / kS, m % kS, x, y});
        if (l != a.land.end() || m != 11 * kS + 1 || x < 0) return l == a.land.end() ? -1 : l->second;
        for (int d = 1; d <= 3; ++d)  // (the open world: where one comes out of a cave is where one went in)
            for (int k = -d; k <= d; ++k)
                for (const auto &[cx, cy] : {std::pair{x + k, y - d}, std::pair{x + k, y + d}, std::pair{x - d, y + k}, std::pair{x + d, y + k}})
                    if (const auto near = a.land.find({m / kS, m % kS, cx, cy}); near != a.land.end()) return near->second;
        if (const auto rs = a.regions.find({m / kS, m % kS}); rs != a.regions.end())
            for (const fs::EventData &e : AutoEvents(game, {m / kS, m % kS}))
                if (std::abs(e.x() - x) <= 2 && std::abs(e.y() - y) <= 2)
                    for (size_t i = 0; i < rs->second.size(); ++i)
                        if (rs->second[i].ways.count(e.id())) return static_cast<int>(i);
        return -1;
    };
    w.again = [&](int m, int id) {
        const auto x = a.again.find({m / kS, m % kS, id});
        return x == a.again.end() ? 0 : x->second;
    };
    w.hoped = [&](const autoplan::Word &k, int v, int place) {
        const auto x = a.hoped.find({k, {v, place}});
        int all = 0;  // (a counter that forty statues turn: hoped for at each of them in turn is in vain too)
        for (auto i = a.hoped.lower_bound({k, {v, INT32_MIN}}); i != a.hoped.end() && i->first.first == k && i->first.second.first == v && all < 40; ++i) all += i->second;
        return (x == a.hoped.end() ? 0 : std::min(x->second, 14)) + std::max(0, all - 8) / 2;
    };
    w.party = [&](int type, int index) {
        int n = 0;
        for (int i = 0; i < 8; ++i) n += events_vm_.PartySlot(i) >= 0;
        if (type == 3) return static_cast<int>(events_vm_.money());
        return index < 5 ? events_vm_.PartySlot(index) : index == 5 ? events_vm_.PartySlot(ScriptControlMemberPos()) : n;
    };
    w.board = [&](int m, int r, int id) {
        if (r == -2) return m == w.map && AutoVehicle(id) ? walk(id) < 0 ? -1 : walk(id) / 16 : -1;
        const auto v = a.vehicles.find({m / kS, m % kS});
        if (r == -3) return v != a.vehicles.end() && v->second.first == id && w.map / kS >= 11 ? 5 : -1;  // (off a chocobo beside it)
        if (v != a.vehicles.end() && v->second == std::make_pair(id, -5)) return a.no_ship.count({m / kS, m % kS, r}) ? -1 : 8;  // (somebody flew it elsewhere: it may stand anywhere)
        return v != a.vehicles.end() && v->second == std::make_pair(id, r) ? 1 : -1;
    };
    w.hop = [&](int m, int id) {
        const auto x = a.hops.find({m / kS, m % kS, id});
        if (x != a.hops.end()) return x->second;
        const auto d = a.done.find({m / kS, m % kS, id});
        if (d != a.done.end() && d->second.runs > 0) return -1;
        for (const fs::EventData &e : AutoEvents(game, {m / kS, m % kS}))  // (a jump never tried: the script moves the player many cells)
            if (e.id() == id && (e.boot() == kRangeTrigger || e.boot() == kRangeSelect || e.boot() == kSelect))
                for (const std::vector<uint8_t> &l : e.lines)
                    if (l.size() > 11 && l[0] == kOpCharaAction && l[1] == 0x7d) return autoplan::kSomewhere;
        return -1;
    };
    w.arrives = [&](int m, int id, int to) {
        const auto x = a.edges.find({m / kS, m % kS, id});
        return x == a.edges.end() || x->second[0] * kS + x->second[1] != to ? -1 : x->second[2];
    };
    w.tried = [&](int id, const std::function<int(const autoplan::Word &)> &word) { return a.tried.count({chapter_, map_id_, id, AutoLevers(word)}) > 0; };
    w.turned = [&](int m, int id, int to) {  // (it led to another map than this when it was taken)
        const auto x = a.edges.find({m / kS, m % kS, id});
        const auto d = a.done.find({m / kS, m % kS, id});
        return x == a.edges.end() || x->second[0] * kS + x->second[1] == to || d == a.done.end() ? 0 : std::min(d->second.runs, 40);
    };
    w.seen = &a.seen, w.visited = &a.visited;
    const std::array<int, 4> asked{chapter_, map_id_, region, static_cast<int>(a.seen.size())};
    if (const auto no = a.no_want.find(asked); a.want_only && no != a.no_want.end() && a.ticks < no->second + 3000) return;
    if (const auto no = a.no_plan.find(asked); no != a.no_plan.end() && !a.want_only && a.ticks < no->second + 3000) return;  // (nothing, a moment ago)
    const auto t0 = std::chrono::steady_clock::now();
    // (the story's next words by the guide first; not there, or hoped for in vain a few times: whatever else is new)
    int stage = -1;
    if (a.want_only) {
        for (const auto &[k, runs] : a.want) {
            if (const auto t = a.want_tries.find(k); t != a.want_tries.end() && t->second >= 8) continue;  // (it does not get there now)
            const auto d = a.done.find(k);
            if (k[2] < 0 ? !a.visited.count(k[0] * kS + k[1]) : (d == a.done.end() ? 0 : d->second.runs) < runs + 3) w.want.insert({k[0] * kS + k[1], k[2]});
        }
        if (w.want.empty()) return;
    }
    for (const Hint &g : a.want_only ? std::vector<Hint>{} : Guide(w.story))
        if ((stage < 0 || g.stage == stage) && w.word(g.word) != g.value) stage = g.stage, w.guide.insert({g.word, g.value});
    autoplan::Plan p;
    if (!w.guide.empty() || !w.want.empty()) p = autoplan::Search(w, 3000);
    if (std::getenv("FFD_AUTO_DEBUG") && !w.guide.empty()) {
        std::printf("auto: guide stage %d, %zu words: event %d cost %d (%d states):", stage, w.guide.size(), p.event, p.cost, p.nodes);
        for (const auto &[m, r] : p.places) std::printf(" %d.%d", m, r);
        std::printf("\n");
    }
    if (a.want_only && p.event >= 0) {
        std::printf("auto: wanted:\n");
        const std::array<int, 3> k = p.goal[0] == -3 ? std::array<int, 3>{p.goal[2] / kS, p.goal[2] % kS, p.value} : std::array<int, 3>{p.goal[2] / kS, p.goal[2] % kS, -1};
        // (a long way is planned anew on every map: only a plan that gets no nearer counts)
        if (const auto [best, first] = a.want_steps.try_emplace(k, p.steps); !first) p.steps >= best->second ? static_cast<void>(++a.want_tries[k]) : static_cast<void>(best->second = p.steps);
    }
    if (a.want_only && p.event < 0) a.no_want[asked] = a.ticks;
    if ((a.guide_only || a.want_only) && p.event < 0) return;
    if (!a.want_only && (p.event < 0 || p.cost > (w.story >= 11 ? 500 : 150))) w.guide.clear(), p = autoplan::Search(w, 3000);
    else if (!a.want_only) std::printf("auto: by the guide:\n");
    if (const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count(); ms > 300)
        std::printf("auto: a plan took %d ms (%d states, %ld lines, %ld by %d:%d)\n", static_cast<int>(ms), p.nodes, p.lines, p.dear_lines, p.dear.first, p.dear.second);
    static const bool debug = std::getenv("FFD_AUTO_DEBUG") != nullptr;
    if (p.event >= 0 && p.cost > 200 && debug) {
        std::printf("auto: a dear plan (%ld lines):", p.lines);
        for (const auto &[m, r] : p.places) std::printf(" %d.%d", m, r);
        std::printf("\n");
    }
    if (p.event < 0 && debug) {  // (what the known maps hold that leads to a map never entered, and why not)
        std::printf("auto: no plan (%d states, %ld lines, %ld by %d:%d):", p.nodes, p.lines, p.dear_lines, p.dear.first, p.dear.second);
        for (const auto &[m, r] : p.places) std::printf(" %d.%d", m, r);
        std::printf("\n");
        for (const int m : a.visited)
            for (const fs::EventData &e : AutoEvents(game, {m / kS, m % kS})) {
                AutoPlay::Known k;
                std::set<int> in;
                Read(AutoEvents(game, {m / kS, m % kS}), e.id(), k, in);
                for (const int d : k.dests)
                    if (!a.visited.count(m / kS * kS + d)) {
                        std::printf("auto: frontier %d:%d at (%d,%d) boot %d -> %d appears %d reach", m, e.id(), e.x(), e.y(), e.boot(), d, events_vm_.CheckAppear(e));
                        for (int r = -1; r < static_cast<int>(a.regions[{m / kS, m % kS}].size()); ++r) std::printf(" %d", w.reach(m, r, e.id(), false));
                        std::printf("\n");
                    }
            }
    }
    if (p.event < 0) {
        for (auto &[where, v] : a.vehicles)  // (nothing left to do from here: perhaps the ship is not where it was seen last)
            if (AutoStory() >= 11 && std::exchange(v.second, -5) != -5) a.no_ship.clear();
        a.no_plan[asked] = a.ticks;
        return;
    }
    const std::pair<std::array<int, 3>, std::pair<int, int>> aim{p.goal, {p.value, p.goal_map * 1000 + p.goal_event}};
    if (a.aim != aim || p.steps >= a.aim_steps) ++a.hoped[aim], ++a.again[{chapter_, map_id_, p.event}];
    a.aim = aim, a.aim_steps = p.steps;
    a.target = p.event, a.answers = p.answers, a.answered = 0, a.planned = true;
    std::printf("auto: tick %ld map %d:%d plan: event %d", a.ticks, chapter_, map_id_, p.event);
    for (const int x : p.answers) std::printf(" answer %d", x);
    std::printf(" -> %s %d:%d = %d by event %d of map %d (%d steps, cost %d, %d states)\n",
                p.goal[0] == -2 ? "the scenario's end" : p.goal[0] == -1 ? "a new map" : p.goal[0] == -3 ? "wanted" : p.goal[0] == 0 ? "flag" : p.goal[0] == 1 ? "variable" : "item", p.goal[1], p.goal[2],
                p.value, p.goal_event, p.goal_map, p.steps, p.cost, p.nodes);
    if (debug) {
        std::printf("auto: the way:");
        for (const auto &x : p.way) std::printf(" %d.%d:%d", x[0], x[1], x[2]);
        std::printf("\n");
    }
}

// The scenario the story is in: from 11 on (system flag 5:10) the maps and the words of all the others come and go under it.
// PARITY: ENHANCEMENT test tool
int FieldScene::AutoStory() const { return events_vm_.GetFlag(5, 10) ? std::clamp(events_vm_.GetVariable(5, 0), 11, 15) : chapter_; }

// A ship, an airship or a chocobo that stands on this map: one of the world map's own charas (they appear by the vehicle's flag).
// PARITY: ENHANCEMENT test tool
bool FieldScene::AutoVehicle(int id) {
    if (events_vm_.GetFlag(0, 14) && id == events_vm_.GetVariable(0, 4)) return false;  // (he sits in it)
    for (const fs::EventData &e : events_)
        if (e.id() == id) return e.is_chara() && e.hdr[9] && e.hdr[10] == 0 && fs::ReadS16Be(&e.hdr[11]) >= 15 && fs::ReadS16Be(&e.hdr[11]) <= 19 && events_vm_.CheckAppear(e) && FindChara(id);
    return false;
}

// Ice: an event the player stands in all the time that moves him on by the key he holds.
// PARITY: ENHANCEMENT test tool
bool FieldScene::AutoIce(const fs::EventData &e, bool now) {
    if (e.boot() != kRangeAlways || e.w() * e.h() < 4 || (now && !events_vm_.CheckAppear(e))) return false;
    bool keys = false, moves = false;
    for (const std::vector<uint8_t> &l : e.lines) {
        keys |= l.size() > 16 && l[0] == kOpVariable && l[1] == 11 && S16(l, 9) == 0 && S16(l, 11) == 4;  // (etc(0,4,0): the keys)
        moves |= l.size() > 2 && l[0] == kOpCharaAction;
    }
    return keys && moves && AutoJumps(e)[0] == 0 && AutoJumps(e)[1] == 0;
}

// Stepping plates: an event that reads the key held, one direction a flag of the plate allows, and carries the player some cells that way:
// (cells per jump, the four flags' numbers) in the order up, down, left, right; {0, ...}: not such an event.
// PARITY: ENHANCEMENT test tool
std::array<int, 8> FieldScene::AutoJumps(const fs::EventData &e) {
    std::array<int, 8> j{};
    if (e.boot() != kRangeAlways || e.w() * e.h() < 4) return j;
    int flag = -1, dir = -1;
    for (const std::vector<uint8_t> &l : e.lines) {
        if (l.size() > 0x17 && l[0] == kOpIf && l[3] == 1 && S16(l, 6) == 2) flag = S32(l, 8), dir = -1;  // (IF flag 2:n)
        if (l.size() > 0x17 && l[0] == kOpIf && l[3] == 11 && S16(l, 4) == 0 && S16(l, 6) == 4) {              // (IF the keys == a direction's bit)
            const int bit = S32(l, 0x12);
            dir = bit == 1 ? 0 : bit == 2 ? 1 : bit == 4 ? 2 : bit == 8 ? 3 : -1;
        }
        if (l.size() > 5 && l[0] == kOpCharaAction && l[1] == 0x7d && flag >= 0 && dir >= 0) {
            int n = 0;
            for (size_t i = 5; i < l.size(); ++i) n += l[i] == dir;
            if (n > 1) j[static_cast<size_t>(dir)] = n, j[static_cast<size_t>(dir) + 4] = flag;
        }
    }
    return j;
}

// One tick with the player free: the next key of the way to the target, or the choice of the next target.
// PARITY: ENHANCEMENT test tool
void FieldScene::AutoStep(GameCore &game) {
    EventSweep &s = *sweep_;
    AutoPlay &a = *s.play;
    PadInput &in = game.input();
    a.asked = a.held_up = 0;
    const AutoPlay::Map here{chapter_, map_id_};
    const auto key = [&](int id) { return std::array<int, 3>{chapter_, map_id_, id}; };
    const auto word = [&](const std::array<int, 3> &w) {
        return w[0] == 0 ? static_cast<int>(events_vm_.GetFlag(w[1], w[2])) : w[0] == 1 ? events_vm_.GetVariable(w[1], w[2]) : events_vm_.ItemCount(w[2]);
    };
    const auto read = [&](const AutoPlay::Map &m, int id) -> const AutoPlay::Known & {
        const std::array<int, 3> k{m.first, m.second, id};
        auto it = a.known.find(k);
        if (it == a.known.end()) {
            AutoPlay::Known v;
            std::set<int> in_;
            Read(AutoEvents(game, m), id, v, in_);
            it = a.known.emplace(k, v).first;
        }
        return it->second;
    };
    const auto hash = [&](const AutoPlay::Map &m, int id) {
        uint64_t h = 1469598103934665603ull + static_cast<uint64_t>(a.round);
        for (const auto &w : read(m, id).reads) h = Mix(h, word(w));
        return h;
    };
    const auto local_hash = [&](int id) {  // (the words that last as long as the map: a puzzle's steps)
        uint64_t h = hash(here, id);
        for (const auto &w : read(here, id).local) h = Mix(h, word(w));
        return h;
    };
    const auto story = [&] {  // (all story flags and variables: something may be reachable now)
        uint64_t h = static_cast<uint64_t>(a.round) + 7;
        for (int i = 0; i < fieldvar::GetFlagSize(1) * 32 && i < 4096; ++i) h = Mix(h, events_vm_.GetFlag(1, i) ? i : -1);
        for (int i = 0; i < fieldvar::GetVariableSize(1); ++i) h = Mix(h, events_vm_.GetVariable(1, i));
        return h;
    };
    const auto release = [&] { s.ReleaseDue(in, true); };

    if (a.map_load != maps_loaded_) {
        if (a.last.first >= 0 && a.last.first != chapter_) std::printf("auto: scenario %d begins\n", chapter_);
        if (a.last != here) a.came = {-1, -1, -1};  // (a scene that went on to another map: its way in is not this map's)
        if (a.target >= 0 && a.last.first >= 0 && a.last != here) {  // (the way out taken: it ran)
            AutoPlay::Done &d = a.done[{a.last.first, a.last.second, a.target}];
            ++d.runs;
            if (!read(a.last, a.target).dests.empty()) a.came = {a.last.first, a.last.second, a.target};
        }
        if (a.visited.empty())
            for (const auto &x : a.regions) a.visited.insert(x.first.first * autoplan::kScenario + x.first.second);
        a.visited.insert(chapter_ * autoplan::kScenario + map_id_);
        a.arrived = {hero().cx, hero().cy};
        // (a battle on the way says nothing about the way: the same target again, not a plan that failed)
        a.resumed = a.last == here ? a.resumed : 0;
        a.resume = std::exchange(a.fought, false) && a.last == here && a.resumed < 40 ? a.target : -1;
        a.map_load = maps_loaded_, a.last = here, a.target = -1, a.age = 0;
        a.ran.clear();
        a.now.clear();
        release();
        std::printf("auto: tick %ld map %d:%d (%d,%d)\n", a.ticks, chapter_, map_id_, hero().cx, hero().cy);
    }
    for (int i = 0; i < 5 && a.level > 0; ++i) {  // (the listed exception)
        const int m = events_vm_.PartySlot(i);
        if (m < 0 || !a.raised.insert(m).second) continue;
        std::printf("auto: EXCEPTION level %d for member %d (map %d:%d)\n", a.level, m, chapter_, map_id_);
        battle_.Record(m)[0x114] = static_cast<uint8_t>(a.level - 1);
        const uint8_t *e = battle_.LevelRecords() + (a.level - 1) * 9 + 7;
        battle_.SetMemberWord(m, 0x38, e[0] << 24 | e[1] << 16 | e[2] << 8 | e[3]);
        battle_.RecalcStats(m);
        battle_.SetMemberWord(m, 0x118, battle_.MemberWord(m, 0x1f0));
        battle_.SetMemberWord(m, 0x11c, battle_.MemberWord(m, 0x1f4));
        AutoLend(m), a.equip_due = true;
        TraceHandOver();
    }
    for (const fs::EventData &e : events_)  // (a map's own auto / parallel events go on all the time; called ones are their caller's)
        if (e.boot() == 0 || e.boot() == 4 || e.boot() == 5) a.ran.erase(e.id());
    const bool plates = std::any_of(events_.begin(), events_.end(), [](const fs::EventData &e) { const auto j = AutoJumps(e); return j[0] || j[1] || j[2] || j[3]; });
    if (plates)  // (stepping plates run on every tick: only the one he is on his way to counts)
        for (const fs::EventData &e : events_)
            if (e.boot() == kRangeAlways && a.ran.count(e.id()) && !(e.id() == a.target && e.w() * e.h() == 1 && hero().cx == e.x() && hero().cy == e.y())) a.ran.erase(e.id());
    if (std::any_of(events_.begin(), events_.end(), [&](const fs::EventData &e) { return AutoIce(e, false); }))  // (ice: what runs under him there tells nothing)
        for (const fs::EventData &e : events_)
            if (e.id() != a.target && (e.boot() == kRangeAlways || e.boot() == kRangeTrigger) && read(here, e.id()).dests.empty()) a.ran.erase(e.id());
    int again = 0;
    if (a.target >= 0)
        for (const int id : a.ran) {
            const std::array<int, 2> cell{hero().cx, hero().cy};
            if (const auto at = a.balk_at.find(id); at == a.balk_at.end() || at->second != cell) a.balked[id] = 0;
            a.balk_at[id] = cell;
            again = std::max(again, ++a.balked[id]);
        }
    if (a.target >= 0 && !a.ran.empty() && !read(here, a.target).dests.empty() && (a.ran.count(a.target) || again >= 3)) {
        // (a way out that did not lead out: a script turned the player back; not again until the story's words change)
        AutoPlay::Done &d = a.done[key(a.target)];
        d.fail_hash = story(), ++d.fails, ++a.misses[key(a.target)];
        std::printf("auto: tick %ld map %d:%d event %d does not lead out\n", a.ticks, chapter_, map_id_, a.target);
        a.target = -1;
    }
    for (const int id : a.ran) {
        AutoPlay::Done &d = a.done[key(id)];
        ++d.runs, d.hash = hash(here, id), d.local = local_hash(id);
        a.now.insert(id);
        ++a.tries[key(id)];
        a.stood[2] = id;
        if (id == a.target) a.target = -1;
    }
    if (a.floor != maps_loaded_ && !a.ran.empty() && a.step == std::array<int, 6>{chapter_, map_id_, hero().layer, hero().cx, hero().cy, a.step[5]} && ++a.pushed[a.step] >= 2 && a.walls.insert(a.step).second)
        std::printf("auto: tick %ld map %d:%d (%d,%d) pushed back from %d\n", a.ticks, chapter_, map_id_, hero().cx, hero().cy, a.step[5]);
    a.ran.clear();

    if (AutoWantsMenu()) {
        release();
        return;
    }

    // The cells the player can walk to, with the first step of the way (the game's own collision).
    const int w = map_.width, ht = map_.height, layers = static_cast<int>(std::max<size_t>(1, map_.layers.size()));
    const auto idx = [&](int l, int x, int y) { return static_cast<size_t>((l * ht + y) * w + x); };
    const Chara &h = hero();
    if (h.cx < 0 || h.cy < 0 || h.cx >= w || h.cy >= ht || h.layer < 0 || h.layer >= layers) return;
    if (const std::array<int, 3> p{h.layer, h.cx, h.cy}; p != a.at || s.goal_dir < 0) a.at = p, a.held = 0, a.look = true;
    // (on a ship the coast refuses, which CheckMovePass does not say: found out quickly, and kept apart from what refuses on foot)
    const int deck = events_vm_.GetFlag(0, 14) ? 100 : 0;
    if (!deck) a.sailed = false;
    if (deck && a.held == 0 && a.goal_was >= 0) a.sailed = true;  // (it moved: from now on a cell takes a few ticks; getting on takes longer)
    a.goal_was = s.goal_dir;
    if (++a.held > (deck && a.sailed ? 14 : 40)) {
        a.walls.insert({chapter_, map_id_, h.layer + deck, h.cx, h.cy, s.goal_dir});
        std::printf("auto: tick %ld map %d:%d (%d,%d) no step to %d\n", a.ticks, chapter_, map_id_, h.cx, h.cy, s.goal_dir);
        a.held = 0, s.goal_dir = -1;
        release();
        return;
    }
    // (pushing on against somebody in the way: the ways are looked over again now and then, not on every tick)
    if (a.held > 1 && (deck || a.held % 8) && a.target >= 0 && s.goal_dir >= 0 && !s.down.empty() && a.ride == 0 && !h.moving) return;
    // Off the chocobo / the ship, as a player would: A, elsewhere if the ground is refused. Before the ways are looked at: this lasts.
    const bool riding = events_vm_.GetFlag(0, 14);
    const auto get_off = [&](bool here_only) {
        release();
        s.goal_dir = -1;
        if (h.moving) return;
        const int t = ++a.ride % 90;
        if (a.ride % 900 == 0)  // (nowhere to get off and nowhere to go: what was taken for a coast may be none)
            for (auto it = a.walls.begin(); it != a.walls.end();) it = (*it)[2] >= 100 ? a.walls.erase(it) : std::next(it);
        if (t < 30 && t % 10 == 1) s.Press(in, Key::Confirm, 2);
        if (here_only && a.ride > 30) {  // (refused: the next cell of those near the place)
            a.no_land.insert({chapter_, map_id_, h.cx, h.cy});
            a.ride = 0;
            if (++a.refused > 16) NoRide(a, a.target), a.refused = 0, a.target = -1;
        }
        if (!here_only && t == 45)
            for (int d = static_cast<int>(Mix(static_cast<uint64_t>(a.ticks), a.ride) >> 20 & 3), n = 0; n < 4; ++n, d = (d + 1) % 4)  // (any way: four in turn lead back)
                if (CheckMovePass(h.layer, h.cx, h.cy, kDx[d], kDy[d]) == kMovePass && !a.walls.count({chapter_, map_id_, h.layer + deck, h.cx, h.cy, d})) {
                    s.Press(in, static_cast<Key>(d), 5 + a.ride / 30);
                    break;
                }
    };
    if (riding && (a.ride > 0 || a.ticks > a.limit)) return get_off(a.target >= 0 && a.ticks <= a.limit);
    if (!riding) a.refused = 0;
    if (h.moving && !std::exchange(a.look, false)) return;  // (a new cell: the next direction at once, before the held key pushes on)
    // (a big map: the next cells of the way found a moment ago, without looking over the whole map again)
    if (a.target < 0 || a.path_of != std::array<int, 2>{maps_loaded_, a.target} || a.held > 12) a.path.clear();
    if (const auto on = a.path.find({h.layer, h.cx, h.cy}); on != a.path.end()) {
        const int d = on->second;
        a.path.erase(on);
        ++a.age;
        if (s.goal_dir != d || s.down.empty()) {
            release();
            s.Press(in, static_cast<Key>(d), 1000000);
            s.goal_dir = d;
        }
        a.step = {chapter_, map_id_, h.layer, h.cx, h.cy, d};
        return;
    }
    a.path.clear();
    for (const fs::EventData &e : events_)  // (still sliding, or the pits not back yet: its words are not those of one who stands)
        if (h.cx >= e.x() && h.cx < e.x() + e.w() && h.cy >= e.y() && h.cy < e.y() + e.h() && AutoIce(e, false) && (!events_vm_.CheckAppear(e) || std::any_of(events_.begin(), events_.end(), [&](const fs::EventData &p) { return p.boot() == kRangeAlways && p.w() * p.h() == 1 && p.hdr[9] && p.hdr[10] == 2 && !read(here, p.id()).dests.empty() && !events_vm_.CheckAppear(p); }))) return;
    std::vector<int32_t> dist(static_cast<size_t>(w * ht * layers), -1);
    std::vector<int32_t> prev(dist.size(), -1);
    std::vector<int8_t> first(dist.size(), -1);
    std::vector<std::array<int, 3>> q{{h.layer, h.cx, h.cy}};
    dist[idx(h.layer, h.cx, h.cy)] = 0;
    // (a way out in the middle of the way is no floor: only the target's own cells may be stepped on)
    std::vector<uint8_t> door(static_cast<size_t>(w * ht), 0);
    for (const fs::EventData &e : events_)
        if ((e.boot() == kRangeTrigger || e.boot() == kRangeAlways) && (riding || e.id() != a.target) && !read(here, e.id()).dests.empty() && events_vm_.CheckAppear(e))
            for (int y = e.y(); y < std::min(ht, e.y() + std::max(1, e.h())); ++y)
                for (int x = e.x(); x < std::min(w, e.x() + std::max(1, e.w())); ++x) door[static_cast<size_t>(y * w + x)] = 1;
    // (ice: an event of its own moves the player on by the key held until something stops him)
    std::vector<uint8_t> ice(static_cast<size_t>(w * ht), 0);
    for (const fs::EventData &e : events_) {
        if (AutoIce(e))
            for (int y = e.y(); y < std::min(ht, e.y() + e.h()); ++y)
                for (int x = e.x(); x < std::min(w, e.x() + e.w()); ++x) ice[static_cast<size_t>(y * w + x)] = 1;
    }
    if (std::find(ice.begin(), ice.end(), 1) != ice.end())  // (its edge: a strip with an event of its own, where he stands and walks as elsewhere)
        for (const fs::EventData &e : events_)
            if (e.boot() == kRangeAlways && !AutoIce(e, false) && (e.w() == 1 || e.h() == 1) && read(here, e.id()).dests.empty())
                for (int y = e.y(); y < std::min(ht, e.y() + std::max(1, e.h())); ++y)
                    for (int x = e.x(); x < std::min(w, e.x() + std::max(1, e.w())); ++x) ice[static_cast<size_t>(y * w + x)] = 0;
    std::map<std::pair<int, int>, int> floor;  // (a cell whose own event puts him on a layer: the way onto the ice and off it)
    if (std::find(ice.begin(), ice.end(), 1) != ice.end())
        for (const fs::EventData &e : events_)
            if ((e.boot() == kRangeAlways || e.boot() == kRangeTrigger) && e.w() * e.h() < 20)
                for (const std::vector<uint8_t> &l : e.lines)
                    if (l.size() > 4 && l[0] == kOpCharaPositionChange && l[1] == 1 && l[3] == 0x7d && l[4] < layers)
                        for (int y = e.y(); y < std::min(ht, e.y() + std::max(1, e.h())); ++y)
                            for (int x = e.x(); x < std::min(w, e.x() + std::max(1, e.w())); ++x) floor[{x, y}] = l[4];
    for (const fs::EventData &e : events_)  // (just come off the ice: its edge has not put him down yet)
        if (e.boot() == kRangeAlways && h.cx >= e.x() && h.cx < e.x() + std::max(1, e.w()) && h.cy >= e.y() && h.cy < e.y() + std::max(1, e.h()) && a.held < 30)
            if (const auto f = floor.find({h.cx, h.cy}); f != floor.end() && f->second != h.layer) return;
    const auto on_floor = [&](int l, int x, int y) {
        const auto f = floor.find({x, y});
        return f == floor.end() ? l : f->second;
    };
    std::map<std::pair<int, int>, std::vector<std::array<int, 3>>> jumps;  // (a plate's cell -> direction, cell)
    for (const fs::EventData &e : events_) {
        const std::array<int, 8> j = AutoJumps(e);
        if (!j[0] && !j[1] && !j[2] && !j[3]) continue;
        for (const fs::EventData &p : events_) {
            if (p.boot() != kRangeAlways || p.w() > 1 || p.h() > 1 || p.id() == e.id()) continue;
            for (size_t i = 0; i < p.lines.size(); ++i) {
                const std::vector<uint8_t> &l = p.lines[i];
                if (l.size() > 0x19 && l[0] == kOpIf && l[3] == 1 && S16(l, 6) == 1 && static_cast<int>(events_vm_.GetFlag(1, S32(l, 8))) != (S32(l, 0x12) != 0)) {
                    i = static_cast<size_t>(std::max(static_cast<int>(i) + 1, S16(l, 0x18))) - 1;
                    continue;
                }
                if (l.size() > 7 && l[0] == kOpFlag && S16(l, 2) == 2 && S16(l, 6) == 1)
                    for (int d = 0; d < 4; ++d)
                        if (j[static_cast<size_t>(d)] && j[static_cast<size_t>(d) + 4] == S16(l, 4))
                            jumps[{p.x(), p.y()}].push_back({d, p.x() + kDx[d] * j[static_cast<size_t>(d)], p.y() + kDy[d] * j[static_cast<size_t>(d)]});
            }
        }
    }
    // (a world map has 65,000 cells and the way is looked for again on every new one: what a step meets there is kept for some seconds)
    const bool wide = w * ht > 10000;
    if (const std::array<long, 4> of{maps_loaded_, riding ? events_vm_.GetVariable(0, 4) : -1, 0, 0}; wide && (a.pass_of[0] != of[0] || a.pass_of[1] != of[1] || a.ticks > a.pass_of[2] + 900 || (a.held > 12 && !riding)))
        a.pass.assign(dist.size() * 4, -1), a.pass_of = {of[0], of[1], a.ticks, 0};
    const auto step_ok = [&](int l, int x, int y, int d) {
        if (!wide) return CheckMovePass(l, x, y, kDx[d], kDy[d]) == kMovePass;
        int8_t &p = a.pass[idx(l, x, y) * 4 + static_cast<size_t>(d)];
        if (p < 0) p = CheckMovePass(l, x, y, kDx[d], kDy[d]) == kMovePass;
        return p == 1;
    };
    std::vector<int32_t> over(dist.size(), -1);  // (cells he slides over)
    std::vector<int8_t> over_first(dist.size(), -1);
    for (size_t i = 0; i < q.size(); ++i) {
        const auto [l, x, y] = q[i];
        if (const auto at = jumps.find({x, y}); at != jumps.end())
            for (const auto &[d, nx, ny] : at->second) {
                if (nx < 0 || ny < 0 || nx >= w || ny >= ht || dist[idx(l, nx, ny)] >= 0 || a.walls.count({chapter_, map_id_, l + deck, x, y, d})) continue;
                dist[idx(l, nx, ny)] = dist[idx(l, x, y)] + 3;
                first[idx(l, nx, ny)] = static_cast<int8_t>(i == 0 ? d : first[idx(l, x, y)]);
                q.push_back({l, nx, ny});
            }
        if (i && door[static_cast<size_t>(y * w + x)]) continue;  // (reached, not crossed)
        for (int d = 0; d < 4; ++d) {
            int nx = x + kDx[d], ny = y + kDy[d];
            if (nx < 0 || ny < 0 || nx >= w || ny >= ht || !step_ok(l, x, y, d)) continue;
            if (a.walls.count({chapter_, map_id_, l + deck, x, y, d})) continue;
            int nl = on_floor(std::clamp(LayerOfPosition(l, nx, ny), 0, layers - 1), nx, ny);
            // (a pit or a door on the way ends the slide)
            while (ice[static_cast<size_t>(ny * w + nx)] && !door[static_cast<size_t>(ny * w + nx)] && CheckMovePass(nl, nx, ny, kDx[d], kDy[d]) == kMovePass && nx + kDx[d] >= 0 && ny + kDy[d] >= 0 && nx + kDx[d] < w && ny + kDy[d] < ht) {
                if (size_t o = idx(nl, nx, ny); over[o] < 0) over[o] = dist[idx(l, x, y)] + 1, over_first[o] = static_cast<int8_t>(i == 0 ? d : first[idx(l, x, y)]);
                nx += kDx[d], ny += kDy[d], nl = std::clamp(LayerOfPosition(nl, nx, ny), 0, layers - 1);
            }
            nl = on_floor(nl, nx, ny);
            if (dist[idx(nl, nx, ny)] >= 0) continue;
            dist[idx(nl, nx, ny)] = dist[idx(l, x, y)] + 1;
            first[idx(nl, nx, ny)] = static_cast<int8_t>(i == 0 ? d : first[idx(l, x, y)]);
            prev[idx(nl, nx, ny)] = static_cast<int32_t>(idx(l, x, y)) * 4 + d;
            q.push_back({nl, nx, ny});
        }
    }
    for (size_t i = 0; i < over.size(); ++i)
        if (dist[i] < 0 && over[i] >= 0) dist[i] = over[i], first[i] = over_first[i];
    struct Goal {
        int d = -1, l = 0, x = 0, y = 0, face = -1;
    };
    const auto goal_of = [&](const fs::EventData &e) {
        Goal g;
        const bool vehicle = AutoVehicle(e.id());
        int own = -1;
        const auto take = [&](int x, int y, int face, int extra) {
            if (x < 0 || y < 0 || x >= w || y >= ht || (riding && a.no_land.count({chapter_, map_id_, x, y}))) return;
            if (own >= 0) {  // (on the event's own layer: under a bridge nothing of what lies on it starts)
                if (const int d = dist[idx(own, x, y)]; d >= 0 && (g.d < 0 || d + extra < g.d)) g = {d + extra, own, x, y, face};
                return;
            }
            for (int l = 0; l < layers; ++l)
                if (const int d = dist[idx(l, x, y)]; d >= 0 && (g.d < 0 || d + extra < g.d)) g = {d + extra, l, x, y, face};
        };
        int ex = e.x(), ey = e.y(), ew = std::max(1, e.w()), eh = std::max(1, e.h());
        if (e.is_chara()) {  // (one cell, where the chara stands now: its w x h is where it may stroll)
            const Chara *c = FindChara(e.id());
            ex = c ? c->cx : e.chara_x(), ey = c ? c->cy : e.chara_y(), ew = eh = 1;
        }
        const int b = e.boot();
        if (vehicle && !riding) {  // (it is stepped on)
            take(ex, ey, -1, 0);
        } else if (!riding && (b == kSelect || b == kActiveHit || b == kPassiveHit)) {
            // (asked before: from another side this time -- some only answer in front, or behind)
            std::vector<int> sides;
            if (const auto dn = a.done.find(key(e.id())); ew * eh == 1 && dn != a.done.end() && dn->second.runs > 0) {
                for (int d = 0; d < 4; ++d)
                    for (int l = 0, x = ex - kDx[d], y = ey - kDy[d]; l < layers && x >= 0 && y >= 0 && x < w && y < ht; ++l)
                        if (dist[idx(l, x, y)] >= 0) {
                            sides.push_back(d);
                            break;
                        }
                if (sides.size() > 1) {
                    const int d = sides[static_cast<size_t>(dn->second.runs) % sides.size()];
                    take(ex - kDx[d], ey - kDy[d], d, 0);
                    return g;
                }
            }
            for (int y = ey; y < ey + eh; ++y)
                for (int x = ex; x < ex + ew; ++x) {
                    for (int d = 0; d < 4; ++d) {
                        take(x - kDx[d], y - kDy[d], d, 0);
                        take(x - 2 * kDx[d], y - 2 * kDy[d], d, 300);  // (over a counter, where there is no way beside it)
                    }
                    if (!e.hit()) take(x, y, -1, 1);
                }
        } else {
            const bool layered = !riding && (b == kRangeTrigger || b == kRangeAlways) && e.layer() >= 0 && e.layer() < layers;
            for (int pass = layered ? 0 : 1; pass < 2 && g.d < 0; ++pass) {
                own = pass ? -1 : e.layer();
                for (int y = ey; y < ey + eh; ++y)
                    for (int x = ex; x < ex + ew; ++x)
                        for (int r = riding ? 3 : 0, v = -r; v <= r; ++v)
                            for (int u = -r; u <= r; ++u) take(x + u, y + v, -1, 40 * (std::abs(u) + std::abs(v)));
            }
        }
        return g;
    };
    const auto pickable = [&](const fs::EventData &e) {
        const int b = e.boot();
        if (plates && b == kRangeAlways && read(here, e.id()).dests.empty() && !read(here, e.id()).battle) return false;
        return !e.lines.empty() && !autoplan::Portal(e) && !AutoLeft(chapter_, map_id_, e.id()) && !a.leave.count(key(e.id())) && (b == kSelect || b == kActiveHit || b == kPassiveHit || b == kRangeTrigger || b == kRangeAlways || b == kRangeSelect) && events_vm_.CheckAppear(e);
    };
    const uint64_t now = a.story_now = story();
    const auto worth = [&](const AutoPlay::Map &m, const fs::EventData &e) {
        const auto it = a.done.find({m.first, m.second, e.id()});
        if (it == a.done.end()) return true;
        if (const auto t = a.misses.find({m.first, m.second, e.id()}); t != a.misses.end() && t->second >= 3) return false;  // (this round)
        if (it->second.fail_hash == now && it->second.fails) return false;
        const auto t = a.tries.find({m.first, m.second, e.id()});
        if (t != a.tries.end() && t->second >= (m == here && !read(m, e.id()).local.empty() ? 12 : 3)) return false;  // (he counts how often he is asked: enough for this round)
        if (m == here && !read(m, e.id()).local.empty() && a.now.count(e.id()) && it->second.local != local_hash(e.id())) return true;
        return it->second.runs == 0 || it->second.hash != hash(m, e.id());
    };

    // (stairs that count the steps up, by an event that watches where he looks -- scenario 11's last hall: no door, only on and on)
    if (!riding && a.stairs != maps_loaded_ && std::any_of(events_.begin(), events_.end(), [](const fs::EventData &e) {
            return e.boot() == 5 && !e.lines.empty() && e.lines[0].size() > 0x17 && e.lines[0][0] == kOpIf && e.lines[0][3] == 6 && S16(e.lines[0], 4) == 0x7d && S16(e.lines[0], 6) == 1 && S32(e.lines[0], 8) == 4;
        })) {
        size_t far = 0;
        for (size_t i = 0; i < dist.size(); ++i)
            if (dist[i] > std::max(0, dist[far]) && !door[i % static_cast<size_t>(w * ht)]) far = i;
        if (std::exchange(a.climb_map, maps_loaded_) != maps_loaded_) a.climb = 0, a.climb_dir = dist[far] > 0 ? first[far] : -1;
        const int d = a.climb_dir >= 0 && CheckMovePass(h.layer, h.cx, h.cy, kDx[a.climb_dir], kDy[a.climb_dir]) == kMovePass ? a.climb_dir : -1;  // (always on the same way)
        if (++a.climb > 6000 || d < 0) a.stairs = maps_loaded_;
        if (d >= 0) {
            if (s.goal_dir != d || s.down.empty()) release(), s.Press(in, static_cast<Key>(d), 1000000), s.goal_dir = d;
            return;
        }
    }
    if (riding) {  // (no town can be entered from a chocobo or a ship: near the place the plan wants, then off it)
        if (a.target < 0) {
            release();
            const auto near = [&](int id) {
                if (const int x = chapter_ == 11 && map_id_ == 1 ? RideNear(a, id) : -1; x >= 0) id = x;
                const auto e = std::find_if(events_.begin(), events_.end(), [&](const fs::EventData &x) { return x.id() == id; });
                const auto n = a.no_way.find({chapter_, map_id_, -3, id});
                return e == events_.end() || (e->boot() == kRangeSelect && !AutoVehicle(id)) || (n != a.no_way.end() && n->second == a.seen.size()) || a.no_ride.count({chapter_, map_id_, id}) ? -1 : goal_of(*e).d;
            };
            a.want_only = !a.want.empty();
            if (a.want_only) AutoPlan(game, -1, near);
            a.want_only = false;
            if (a.target < 0) AutoPlan(game, -1, near);
            if (const int x = a.target >= 0 && chapter_ == 11 && map_id_ == 1 ? RideNear(a, a.target) : -1; x >= 0) a.target = x;  // (the rest on foot)
            for (const fs::EventData &e : events_)
                if (e.boot() != kRangeSelect && goal_of(e).d < 0) NoRide(a, e.id());
            if (std::getenv("FFD_AUTO_DEBUG")) {
                std::printf("auto: ride reaches");
                for (const fs::EventData &e : events_)
                    if (e.boot() == kRangeTrigger || e.boot() == kRangeAlways) std::printf(" %d:%d", e.id(), goal_of(e).d);
                std::printf("\n");
            }
            a.age = 0, a.balked.clear();
            std::printf("auto: tick %ld map %d:%d (%d,%d) rides (vehicle %d) near event %d\n", a.ticks, chapter_, map_id_, h.cx, h.cy, events_vm_.GetVariable(0, 4), a.target);
            a.ride_for = a.target;
            if (a.target < 0) get_off(false);
            return;
        }
    } else {
        a.ride = 0;
    }
    if (!riding && a.ride_for >= 0) {  // (off it: can the place be walked to from here?)
        const auto e = std::find_if(events_.begin(), events_.end(), [&](const fs::EventData &x) { return x.id() == a.ride_for; });
        if (a.last_ride == maps_loaded_ && e != events_.end() && goal_of(*e).d < 0) {
            NoRide(a, a.ride_for);
            std::printf("auto: tick %ld map %d:%d (%d,%d) the ride did not help to event %d\n", a.ticks, chapter_, map_id_, h.cx, h.cy, a.ride_for);
            a.target = -1;
        }
        if (a.last_ride == maps_loaded_) a.target = -1;  // (look round first: where the ship stands now is the way back)
        a.ride_for = -1;
    }
    if (riding) a.last_ride = maps_loaded_;
    if (a.target < 0) {
        release();
        // (2) over the regions known. A region = what can be walked to without leaving a map (a river, a wall or two floors part one map
        // into several): its ways out and its events; where a way out really led is known once it was taken.
        if (static const char *look = std::getenv("FFD_AUTO_MAP"); look && std::atoi(look) == map_id_ && a.drawn != maps_loaded_) {  // (the map as the player finds it)
            a.drawn = maps_loaded_;
            for (int y = 0; y < ht; ++y) {
                std::string row;
                for (int x = 0; x < w; ++x) {
                    char c = ' ';
                    for (int l = 0; l < layers; ++l)
                        if (dist[idx(l, x, y)] >= 0) c = l ? '=' : '.';
                    for (const fs::EventData &e : events_)
                        if (const Chara *k = e.is_chara() ? FindChara(e.id()) : nullptr; pickable(e) && e.w() * e.h() < 5 && (k ? k->cx == x && k->cy == y : x >= e.x() && y >= e.y() && x < e.x() + e.w() && y < e.y() + e.h())) c = static_cast<char>(e.id() < 26 ? 'a' + e.id() : e.id() < 52 ? 'A' + e.id() - 26 : '#');
                    row += x == h.cx && y == h.cy ? '@' : c;
                }
                std::printf("auto: |%s|\n", row.c_str());
            }
        }
        AutoPlay::Region now_here;
        std::map<int, int> steps;  // a way out that can be reached -> its distance
        bool shut = false;
        std::vector<int> bare;  // not to be walked to
        for (const fs::EventData &e : events_) {
            if (!pickable(e)) continue;
            const Goal g = goal_of(e);
            const bool out = !read(here, e.id()).dests.empty();
            static const bool debug = std::getenv("FFD_AUTO_DEBUG") != nullptr;
            if (debug && out) std::printf("auto: way event %d at (%d,%d) layer %d: %d steps\n", e.id(), e.x(), e.y(), e.layer(), g.d);
            if (g.d < 0) {
                shut |= out;
                bare.push_back(e.id());
                continue;
            }
            (out ? now_here.ways : now_here.events).insert(e.id());
            const auto t = a.misses.find(key(e.id()));
            if (out && (t == a.misses.end() || t->second < 4)) steps[e.id()] = g.d;
        }
        std::vector<AutoPlay::Region> &rs = a.regions[here];
        // (the same region as before: a cell the player once came in by can be walked to; of several the one whose ways are most like these)
        size_t r = rs.size();
        int like = -1000000;
        for (auto l = a.land.lower_bound({chapter_, map_id_, -1000, -1000}); l != a.land.end() && l->first[0] == chapter_ && l->first[1] == map_id_; ++l) {
            const int cx = l->first[2], cy = l->first[3];
            const size_t x = static_cast<size_t>(l->second);
            if (cx < 0 || cy < 0 || cx >= w || cy >= ht || x >= rs.size()) continue;
            bool there = false;
            for (int k = 0; k < layers; ++k) there |= dist[idx(k, cx, cy)] >= 0;
            if (!there) continue;
            int same = 0;
            for (const int id : rs[x].ways) same += now_here.ways.count(id) ? 1 : -1;
            for (const int id : now_here.ways) same -= !rs[x].ways.count(id);
            if (same > like) like = same, r = x;
        }
        if (r < rs.size() && std::any_of(bare.begin(), bare.end(), [&](int id) { return rs[r].ways.count(id) > 0; })) {
            // (some of its ways cannot be walked to: two regions taken for one, or one that fell apart -- this part gets a number of its own)
            std::vector<std::array<int, 4>> mine;
            bool other = false;
            for (auto l = a.land.lower_bound({chapter_, map_id_, -1000, -1000}); l != a.land.end() && l->first[0] == chapter_ && l->first[1] == map_id_; ++l) {
                if (l->second != static_cast<int>(r) || l->first[2] < 0 || l->first[3] < 0 || l->first[2] >= w || l->first[3] >= ht) continue;
                bool there = false;
                for (int k = 0; k < layers; ++k) there |= dist[idx(k, l->first[2], l->first[3])] >= 0;
                if (there) mine.push_back(l->first);
                else other = true;
            }
            if (other) {
                for (const int id : now_here.ways) rs[r].ways.erase(id);
                r = rs.size();
                for (const auto &c : mine) a.land[c] = static_cast<int>(r);
            }
        }
        if (r == rs.size()) rs.push_back({});
        if (a.counted != maps_loaded_) {  // (known here, but out of reach on this visit: not worth coming back for more than three times a round)
            a.counted = maps_loaded_;
            for (const int id : rs[r].ways)
                if (!now_here.ways.count(id)) ++a.misses[key(id)];
            for (const int id : rs[r].events)
                if (!now_here.events.count(id)) ++a.misses[key(id)];
        }
        rs[r].ways.insert(now_here.ways.begin(), now_here.ways.end());
        rs[r].events.insert(now_here.events.begin(), now_here.events.end());
        if (a.came[0] >= 0) {  // (a pit on the way took him elsewhere: that says nothing about the door he was going to)
            const auto &to = read({a.came[0], a.came[1]}, a.came[2]).dests;
            if (to.empty() || std::find(to.begin(), to.end(), map_id_) != to.end()) a.edges[a.came] = {chapter_, map_id_, static_cast<int>(r)};
        }
        a.came = {-1, -1, -1};
        if (a.stood[0] == maps_loaded_ && a.stood[1] != static_cast<int>(r) && a.stood[2] >= 0) {
            a.hops[key(a.stood[2])] = static_cast<int>(r);
            std::printf("auto: tick %ld map %d:%d event %d carries from region %d to %d\n", a.ticks, chapter_, map_id_, a.stood[2], a.stood[1], static_cast<int>(r));
        }
        a.stood = {maps_loaded_, static_cast<int>(r), -1, -1};
        for (const int id : bare) rs[r].ways.erase(id), rs[r].events.erase(id);
        for (const int id : bare) a.no_way[{chapter_, map_id_, static_cast<int>(r), id}] = a.seen.size();
        for (const int id : bare) a.tried.insert({chapter_, map_id_, id, AutoLevers(word)});
        if (std::exchange(a.shut_at, maps_loaded_) != maps_loaded_)  // (come in once more and it is still shut)
            for (const int id : bare) ++a.shut[{chapter_, map_id_, static_cast<int>(r), id}];
        for (const int id : now_here.events) a.no_way.erase({chapter_, map_id_, static_cast<int>(r), id});
        for (const int id : now_here.ways) a.no_way.erase({chapter_, map_id_, static_cast<int>(r), id});
        a.land[{chapter_, map_id_, h.cx, h.cy}] = static_cast<int>(r);
        if (a.arrived[0] >= 0) a.land[{chapter_, map_id_, a.arrived[0], a.arrived[1]}] = static_cast<int>(r);
        a.arrived = {-1, -1};
        if (a.entry_load == maps_loaded_) a.land[{chapter_, map_id_, a.entry[0], a.entry[1]}] = static_cast<int>(r), a.entry_load = -1;
        if (const int story = AutoStory(); std::exchange(a.seen_in, story) != story) a.seen.clear();  // (each scenario has its own story)
        for (const fs::EventData &e : events_)
            if (AutoVehicle(e.id()) && goal_of(e).d >= 0) a.vehicles[here] = {e.id(), static_cast<int>(r)}, a.no_ship.clear();
        if (const auto v = a.vehicles.find(here); v != a.vehicles.end() && v->second.second == -5) a.no_ship.insert({chapter_, map_id_, static_cast<int>(r)});
        const size_t known_words = a.seen.size();
        const int group = events_vm_.GetVariable(5, 2);
        for (const int g : std::set<int>{group, autoplan::GroupOf(AutoStory())}) {  // (the words of the maps' own scenario, and the story's)
            if (g != group) events_vm_.SetVariable(5, 2, g);
            for (int i = 0; i < fieldvar::GetFlagSize(1) * 32 && i < 4096; ++i) a.seen.insert({{0, 1, g * 100000 + i}, static_cast<int>(events_vm_.GetFlag(1, i))});
            for (int i = 0; i < fieldvar::GetVariableSize(1); ++i) a.seen.insert({{1, 1, g * 100000 + i}, events_vm_.GetVariable(1, i)});
            if (g != group) events_vm_.SetVariable(5, 2, group);
        }
        for (int i = 0; i < fieldvar::GetFlagSize(4) * 32 && i < 4096; ++i) a.seen.insert({{0, 4, i}, static_cast<int>(events_vm_.GetFlag(4, i))});
        for (int i = 0; i < fieldvar::GetVariableSize(4); ++i) a.seen.insert({{1, 4, i}, events_vm_.GetVariable(4, i)});
        for (int i = 1; i < 0x280; ++i)
            if (events_vm_.ItemCount(i) > 0) a.seen.insert({{2, 0, i}, 1});
        if (a.seen.size() != known_words) a.hoped.clear(), a.again.clear(), a.used.clear();
        if (const int id = std::exchange(a.resume, -1); id >= 0)
            if (const auto e = std::find_if(events_.begin(), events_.end(), [&](const fs::EventData &x) { return x.id() == id; }); e != events_.end() && pickable(*e) && goal_of(*e).d > 0) {
                a.target = id, a.age = 0, ++a.resumed, a.balked.clear();
                std::printf("auto: tick %ld map %d:%d (%d,%d) on to event %d after the battle\n", a.ticks, chapter_, map_id_, h.cx, h.cy, id);
                return;
            }
        a.planned = false, a.answers.clear(), a.answered = 0;
        // (1) the nearest event of this map never asked that does not leave it; (2) the look ahead's next step (auto_plan.cpp); (3) an event of this
        // map worth another visit, or the way to the nearest map that has one.
        const auto nearest = [&](bool only_new) {
            Goal best;
            for (const fs::EventData &e : events_) {
                if (!pickable(e) || !read(here, e.id()).dests.empty() || !worth(here, e)) continue;
                if (const auto d = a.done.find(key(e.id())); only_new && d != a.done.end() && d->second.runs > 0) continue;
                const Goal g = goal_of(e);
                if (g.d < 0) {
                    AutoPlay::Done &d = a.done[key(e.id())];
                    d.fail_hash = now, ++d.fails, ++a.misses[key(e.id())];
                    continue;
                }
                if (g.d == 0 && e.boot() != kSelect && e.boot() != kRangeSelect && e.boot() != kActiveHit && e.boot() != kPassiveHit) continue;  // (stands in it: step on it later)
                if (best.d < 0 || g.d < best.d) best = g, a.target = e.id();
            }
        };
        const auto steps_to = [&](int id) {
            const auto e = std::find_if(events_.begin(), events_.end(), [&](const fs::EventData &x) { return x.id() == id; });
            const int d = e == events_.end() ? -1 : goal_of(*e).d;
            return d >= 300 ? d - 299 : d;  // (over a counter)
        };
        // (the open world's scenarios: the guide's way before whatever lies beside it -- a lever pulled for nothing may shut it)
        if (!std::exchange(a.want_read, true))
            if (const char *f = std::getenv("FFD_AUTO_WANT")) {
                std::ifstream list(f);
                for (std::array<int, 3> k; list >> k[0] >> k[1] >> k[2];) {
                    const auto d = a.done.find(k);
                    a.want[k] = d == a.done.end() ? 0 : d->second.runs;
                }
            }
        a.want_only = !a.want.empty();
        if (a.want_only) AutoPlan(game, static_cast<int>(r), steps_to);
        a.want_only = false;
        a.guide_only = AutoStory() >= 11 && a.target < 0;
        if (a.guide_only) AutoPlan(game, static_cast<int>(r), steps_to);
        a.guide_only = false;
        if (a.target < 0) nearest(true);
        if (a.target < 0) AutoPlan(game, static_cast<int>(r), steps_to);
        if (a.target < 0) nearest(false);
        if (a.target < 0) {
            // (a way out is shut: somebody may stand in it and step aside when spoken to, on every visit)
            if (shut) {
                Goal near;
                for (const fs::EventData &e : events_) {
                    if (e.boot() != kSelect || !pickable(e) || a.now.count(e.id()) || !FindChara(e.id())) continue;
                    const Goal g = goal_of(e);
                    if (g.d >= 0 && (near.d < 0 || g.d < near.d)) near = g, a.target = e.id();
                }
                if (a.target >= 0) {
                    a.now.insert(a.target);
                    a.age = 0, a.balked.clear();
                    std::printf("auto: tick %ld map %d:%d (%d,%d) a way is shut -> event %d\n", a.ticks, chapter_, map_id_, h.cx, h.cy, a.target);
                    return;
                }
            }
            using Node = std::array<int, 3>;  // (scenario, map, region)
            bool fresh = true;  // (first only the way to something never seen or asked; without one, to somebody worth asking again)
            const auto event_of = [&](const AutoPlay::Map &m, int id) -> const fs::EventData * {
                for (const fs::EventData &e : AutoEvents(game, m))
                    if (e.id() == id) return &e;
                return nullptr;
            };
            const auto missed = [&](const AutoPlay::Map &m, int id) {
                const auto t = a.misses.find({m.first, m.second, id});
                return t != a.misses.end() && t->second >= 3;
            };
            const auto wanted = [&](const Node &n) {
                const AutoPlay::Map m{n[0], n[1]};
                if (n[2] >= static_cast<int>(a.regions[m].size())) return false;
                const AutoPlay::Region &g = a.regions[m][static_cast<size_t>(n[2])];
                for (const int id : g.events) {
                    const fs::EventData *e = event_of(m, id);
                    const auto d = a.done.find({m.first, m.second, id});
                    if (e && pickable(*e) && worth(m, *e) && (!fresh || d == a.done.end() || d->second.runs == 0)) return true;
                }
                for (const int id : g.ways) {
                    const fs::EventData *e = event_of(m, id);
                    if (e && !a.edges.count({m.first, m.second, id}) && !missed(m, id) && pickable(*e)) return true;
                }
                return false;
            };
            int pick = -1, cost = 1 << 30;
            for (int pass = 0; pass < 2 && pick < 0; ++pass, fresh = false)
                for (const auto &[ev, d] : steps) {
                    const auto edge = a.edges.find(key(ev));
                    int c = -1;
                    if (edge == a.edges.end()) c = missed(here, ev) ? -1 : 0;  // (never taken)
                    else {
                        std::map<Node, int> hop{{edge->second, 1}, {{chapter_, map_id_, static_cast<int>(r)}, 0}};
                        std::deque<Node> todo{edge->second};
                        while (!todo.empty() && c < 0) {
                            const Node n = todo.front();
                            todo.pop_front();
                            if ((n[0] == chapter_ && n[1] == map_id_ && n[2] == static_cast<int>(r))) continue;
                            if (wanted(n)) {
                                c = hop[n];
                                break;
                            }
                            if (n[2] >= static_cast<int>(a.regions[{n[0], n[1]}].size())) continue;
                            for (const int id : a.regions[{n[0], n[1]}][static_cast<size_t>(n[2])].ways) {
                                const auto x = a.edges.find({n[0], n[1], id});
                                if (x != a.edges.end() && !hop.count(x->second) && !missed({n[0], n[1]}, id)) hop[x->second] = hop[n] + 1, todo.push_back(x->second);
                            }
                        }
                    }
                    const int used = a.used[key(ev)];
                    if (c < 0 || used > 10) continue;
                    const int k = (c + std::max(0, used - 1)) * 2000 + d;  // (a way of this map first, however far)
                    if (k < cost) cost = k, pick = ev;
                }
            if (pick < 0 && !steps.empty() && ++a.idle > 1) {  // (nothing anywhere: ask everybody again, take the way used least)
                a.NextRound();
                std::printf("auto: tick %ld round %d\n", a.ticks, a.round);
                for (const auto &[ev, d] : steps) {
                    const auto t = a.done.find(key(ev));
                    const int k = (t == a.done.end() ? 0 : t->second.runs) * 1000 + d;
                    if (k < cost) cost = k, pick = ev;
                }
            } else if (pick < 0 && steps.empty() && ++a.idle > 60) {
                a.NextRound();
                std::printf("auto: tick %ld round %d (no way out)\n", a.ticks, a.round);
            }
            if (a.target = pick; pick >= 0) ++a.used[key(pick)];
        }
        a.age = 0, a.balked.clear();
        if (a.target < 0) return;
        std::printf("auto: tick %ld map %d:%d (%d,%d) -> event %d%s\n", a.ticks, chapter_, map_id_, h.cx, h.cy, a.target,
                    read(here, a.target).dests.empty() ? "" : " (a way out)");
        return;  // (the ways are made again with the target's own cells open)
    }
    const auto it = std::find_if(events_.begin(), events_.end(), [&](const fs::EventData &e) { return e.id() == a.target; });
    const Goal g = it == events_.end() || !(pickable(*it) || AutoVehicle(a.target)) ? Goal{} : goal_of(*it);
    if (g.d < 0 && std::getenv("FFD_AUTO_MAP")) {
        std::printf("auto: lost the way to %d (known %d) at (%d,%d) layer %d ice %d door %d:", a.target, it != events_.end(), h.cx, h.cy, h.layer, ice[static_cast<size_t>(h.cy * w + h.cx)], door[static_cast<size_t>(h.cy * w + h.cx)]);
        for (size_t k = 0; k < std::min<size_t>(q.size(), 12); ++k) std::printf(" %d,%d,%d", q[k][0], q[k][1], q[k][2]);
        std::printf("\n");
    }
    if (g.d < 0 || ++a.age > 3000) {
        AutoPlay::Done &d = a.done[key(a.target)];
        d.fail_hash = now, ++d.fails, ++a.misses[key(a.target)];
        a.target = -1;
        release();
        return;
    }
    const int d0 = dist[idx(g.l, g.x, g.y)];
    if (d0 == 0 && riding) return get_off(true);
    if (d0 == 0 && AutoVehicle(a.target)) {  // (on board: A)
        release();
        s.goal_dir = -1;
        if (++a.face % 20 == 1) s.Press(in, Key::Confirm, 2);
        if (a.face > 300) a.age = 3000, a.face = 0;
        return;
    }
    if (static const char *look = std::getenv("FFD_AUTO_MAP"); look && std::atoi(look) == map_id_ && s.goal_dir < 0) {
        std::printf("auto: path to %d at (%d,%d), backwards:", a.target, g.x, g.y);
        for (int32_t c = static_cast<int32_t>(idx(g.l, g.x, g.y)); prev[static_cast<size_t>(c)] >= 0; c = prev[static_cast<size_t>(c)] / 4)
            std::printf(" %d,%d<%c", c % w, c / w % ht, "UDLR"[prev[static_cast<size_t>(c)] % 4]);
        std::printf("\n");
    }
    if (d0 > 12 && w * ht > 10000) {
        a.path_of = {maps_loaded_, a.target};
        int left = d0;
        for (int32_t c = static_cast<int32_t>(idx(g.l, g.x, g.y)); prev[static_cast<size_t>(c)] >= 0;) {
            const int32_t p = prev[static_cast<size_t>(c)];
            c = p / 4;
            if (--left > 0 && left <= 24)
                for (int l = 0; l < layers; ++l)
                    if (const int32_t at = c - static_cast<int32_t>(idx(l, 0, 0)); at >= 0 && at < w * ht && idx(l, at % w, at / w) == static_cast<size_t>(c)) a.path[{l, at % w, at / w}] = p % 4;
        }
    }
    if (d0 > 0) {
        const int d = first[idx(g.l, g.x, g.y)];
        if (d >= 0) {
            if (s.goal_dir != d || s.down.empty()) {
                release();
                s.Press(in, static_cast<Key>(d), 1000000);
                s.goal_dir = d;
                a.step = {chapter_, map_id_, h.layer, h.cx, h.cy, d};
            }
        }
        return;
    }
    release();
    s.goal_dir = -1;
    const int b = it->boot();
    ++a.face;
    if (b == kRangeTrigger || b == kRangeAlways) {  // (inside it: one step out, so that it is entered again)
        if (a.face % 12 == 1)
            for (int d = 0; d < 4; ++d)
                if (CheckMovePass(h.layer, h.cx, h.cy, kDx[d], kDy[d]) == kMovePass) {
                    s.Press(in, static_cast<Key>(d), 6);
                    break;
                }
        if (a.face > 150) a.age = 3000, a.face = 0;
        return;
    }
    if (b == kRangeSelect && a.face % 16 == 1) {  // (asked while standing on it: the script may want the player to look a certain way -- a wall first)
        static constexpr int kOrder[] = {0, 2, 3, 1};
        const int turn = a.done[key(a.target)].runs + a.face / 16;
        for (int n = 0; n < 4; ++n)
            if (const int d = kOrder[(turn + n) % 4]; CheckMovePass(h.layer, h.cx, h.cy, kDx[d], kDy[d]) != kMovePass) {
                s.Press(in, static_cast<Key>(d), 3);
                break;
            }
    } else if (a.face % 16 == 1 && g.face >= 0) {
        s.Press(in, static_cast<Key>(g.face), 3);
    }
    if (a.face % 16 == 9) s.Press(in, Key::Confirm, 2);
    if (a.face > 100) a.age = 3000, a.face = 0;
}

}  // namespace ffd::game
