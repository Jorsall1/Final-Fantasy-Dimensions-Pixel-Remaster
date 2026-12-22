// auto_plan.cpp -- the auto-player's look ahead (PHASE2.md STEP 6 (b), Milestone 219).
//
// PARITY-FILE: ENHANCEMENT test driver. A small reader of the event scripts (flags, variables, items, IF, GOTO, the questions, CALL, the
// map changes) that plays "what if" over the scenario's own maps: which event, answered how, brings a story flag or variable to a value it
// never had. It searches from where the player stands, cheapest way first (a puzzle's steps on one map, the maps between), and returns the
// first event of the best way. It only advises game/auto_play.cpp which event to walk to and what to answer: the game's own scripts run as
// always, and a guess that was wrong costs a walk. What it cannot know (who leads the party, where a chara looks, a random number) goes both ways.
//
// This software may be modified and distributed under the terms of the MIT license.
#include "game/auto_plan.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <queue>

#include "game/field_event.h"

namespace ffd::game::autoplan {

namespace {

using Line = std::vector<uint8_t>;
constexpr int kUnknown = INT32_MIN, kOpened = 98;  // (kOpened: a flag type of the search's own: a door this visit opened)

int W(const Line &l, size_t i) { return i + 1 < l.size() ? static_cast<int16_t>(l[i] << 8 | l[i + 1]) : 0; }
int L(const Line &l, size_t i) { return i + 3 < l.size() ? fs::ReadS32Be(&l[i]) : 0; }

// The story's own flags and variables (type 1) lie in the group of the scenario whose maps are walked: a word's number says which.
constexpr int kGroup = 100000;
Word Own(int group, int kind, int type, int index) { return {kind, type, type == 1 ? group * kGroup + index : index}; }

struct Sim {  // a "what if" state
    std::map<Word, int> set;   // the words that differ from the live ones
    std::vector<int> answers;  // the answers given since the first event
    int map = 0, x = -1, y = -1, next = -1, group = 0, ship = -1;  // (ship: the event of the ship he stands on; next: the scenario whose maps come next; group: whose story words are read)
    bool moved = false, fought = false, end = false, ride = false;  // (ride: put on a chocobo, a ship)
};

struct Reads {  // which words anything reads: only those are worth keeping
    std::set<Word> story;                 // (types 1 and 4, items)
    std::map<int, std::set<Word>> local;  // (types 2 and 3: a map's own)
    std::map<int, std::vector<const fs::EventData *>> autos;
    std::map<std::pair<int, int>, bool> idle;  // (map, event): nothing it does matters here
    std::map<Word, int> writers;  // how many events write it: one that every door writes tells nothing
    bool Scratch(const Word &k) const {
        const auto it = writers.find(k);
        return k[0] != 2 && it != writers.end() && it->second > 12;
    }
    // (what a map clears at its door is no goal, but it may be a lever's word: two states that differ in it are two states)
    bool Same(const Word &k) const {
        const auto it = writers.find(k);
        return k[0] != 2 && it != writers.end() && it->second % 100 > 30;
    }
};

class Runner {
public:
    Runner(const World &w, Reads &r) : w_(w), r_(r) {}

    int Get(const Sim &s, const Word &k) const {
        const auto it = s.set.find(k);
        return it != s.set.end() ? it->second : w_.word(k);
    }
    void Put(Sim &s, const Word &k, int v) {
        if (v != kUnknown && k[0] != 2 && !s.set.count(k) && w_.word(k) == v) return;
        s.set[k] = v;
    }

    // CheckEventAppear's conditions over the "what if" state (the member and timer ones as they are now).
    bool Appears(const Sim &s, const fs::EventData &e) const {
        const uint8_t *h = e.hdr.data();
        for (const int o : {9, 14})
            if (h[o]) {
                const int v = Get(s, Own(s.group, 0, h[o + 1], fs::ReadS16Be(h + o + 2)));
                if (v != kUnknown && (v != 0) != (h[o + 4] != 0)) return false;
            }
        if (h[19]) {
            const int v = Get(s, Own(s.group, 1, h[20], fs::ReadS16Be(h + 21)));
            if (v != kUnknown && !Compare(v, h[27], fs::ReadS32Be(h + 23))) return false;
        }
        if (h[28]) {
            const int v = Get(s, {2, 0, fs::ReadS16Be(h + 29)});
            if (v != kUnknown && v <= 0) return false;
        }
        return !(h[31] || h[34]) || w_.other_appears(e);
    }

    const fs::EventData *Find(int map, int id) const {
        for (const fs::EventData &e : w_.events(map))
            if (e.id() == id) return &e;
        return nullptr;
    }

    // Does nothing the event does matter to the search: no word anything reads, no fight, no other map?
    bool Idle(int map, const fs::EventData &e, int depth = 0) {
        if (const auto it = r_.idle.find({map, e.id()}); it != r_.idle.end()) return it->second;
        r_.idle[{map, e.id()}] = true;  // (one that calls itself: what the rest of it does)
        bool idle = true;
        for (const Line &l : e.lines) {
            if (!idle) break;
            if (l.empty()) continue;
            if (l[0] == kOpFlag) idle = !(l[1] & 3) && !Matters(map, {0, W(l, 2), W(l, 4)});
            else if (l[0] == kOpVariable && W(l, 3) == 5 && W(l, 5) == 0) idle = false;
            else if (l[0] == kOpVariable) idle = !(l[2] & 3) && (W(l, 3) == 2 || !Matters(map, {1, W(l, 3), W(l, 5)}));
            else if (l[0] == kOpVariableSetList && l[1] != 2)
                for (size_t i = 0; i < l[2]; ++i) idle = idle && !Matters(map, {1, l[1], W(l, 3 + 6 * i)});
            else if (l[0] == kOpItemAdd) idle = !(l[1] & 1) && !r_.story.count({2, 0, W(l, 2)});
            else if (l[0] == kOpCall && W(l, 3) == 269) idle = false;
            else if (l[0] == kOpMapChange || l[0] == kOpQuitTitle || l[0] == kOpGameClear) idle = false;
            else if (l[0] == kOpCall) {
                const int to = W(l, 3);
                if ((l[2] & 1) || to == 260 || to == 257) idle = false;
                else if (to == 259) idle = depth == 0 && e.boot() != 4 && Chest(e);
                else if (const fs::EventData *x = to < 256 ? Find(map, to) : nullptr) idle = Idle(map, *x, depth + 1);
            }
        }
        r_.idle[{map, e.id()}] = idle;
        return idle;
    }

    // A door: a chara spoken to that stands on another event's way out, or that rewrites the map.
    bool Opens(int map, const fs::EventData &e) const {
        if (e.boot() != 1) return false;
        for (const Line &l : e.lines)
            if (!l.empty() && (l[0] == kOpMapWrite || l[0] == kOpCharaHitChange)) return true;
        for (const fs::EventData &o : w_.events(map))
            if (o.id() != e.id() && (o.boot() == 6 || o.boot() == 7) && o.x() <= e.x() && e.x() < o.x() + std::max(1, o.w()) && o.y() <= e.y() && e.y() < o.y() + std::max(1, o.h())) return true;
        return false;
    }

    // Everything the event can come to from this state.
    std::vector<Sim> Run(const Sim &from, const fs::EventData &e, int line = 0) {
        std::vector<Sim> out;
        budget_ = 1;
        if (spent[{from.map, e.id()}] > 60000) return out;  // (a shop, a machine: it has said what it can do)
        budget_ = 2000, forks_.clear(), lines += 50;
        std::vector<Frame> stack{{&e, static_cast<size_t>(line)}};
        const long before = lines;
        Step(from, stack, out);
        spent[{from.map, e.id()}] += lines - before;
        return out;
    }

    // The map is entered (or entered again after a fight): its own events run by themselves, with those the player stands in.
    std::vector<Sim> Settle(Sim s, bool entry, int depth = 0) {
        std::vector<Sim> done;
        if (depth == 0) settles_ = 0;
        if (depth > 14 || s.end || ++settles_ > 60 || lines > most_lines) return {s};
        if (entry) {
            s.set[{0, 0, 0}] = 0;
            if (s.moved) {
                for (auto it = s.set.begin(); it != s.set.end();)
                    it = (it->first[0] == 0 && (it->first[1] == 2 || it->first[1] == kOpened)) || (it->first[0] == 1 && it->first[1] == 3) ? s.set.erase(it) : std::next(it);
                for (const Word &k : r_.local[s.map]) s.set[k] = 0;
            }
        }
        s.moved = s.fought = false;
        std::vector<std::pair<Sim, std::set<int>>> todo{{s, {}}};
        for (int turns = 0; lines < most_lines && !todo.empty() && done.size() < 12 && turns < 120; ++turns) {
            auto [t, ran] = todo.back();
            todo.pop_back();
            const fs::EventData *next = nullptr;
            for (const fs::EventData *e : Autos(s.map)) {
                if (ran.count(e->id())) continue;
                if (e->boot() == 7 && !(s.x >= e->x() && s.x < e->x() + std::max(1, e->w()) && s.y >= e->y() && s.y < e->y() + std::max(1, e->h()))) continue;
                if (Appears(t, *e)) {
                    next = e;
                    break;
                }
            }
            if (!next) {
                if (entry && Get(t, {0, 0, 0}) == 0) {  // (the entry is over: common event 261)
                    t.set[{0, 0, 0}] = 1, t.set[{0, 0, 1}] = 0;
                    todo.push_back({t, ran});
                    continue;
                }
                t.moved = t.fought = false;
                done.push_back(t);
                continue;
            }
            ran.insert(next->id());
            std::vector<Sim> r = Run(t, *next);
            if (r.empty()) todo.push_back({t, ran});
            if (r.empty() && budget_ < 0 && lines < most_lines) r_.autos[s.map].erase(std::remove(r_.autos[s.map].begin(), r_.autos[s.map].end(), next), r_.autos[s.map].end());  // (it goes round for ever: scenery)
            for (Sim &x : r) {
                if (x.end) done.push_back(x);
                else if (x.moved || x.fought) {
                    for (Sim &y : Settle(x, true, depth + 1)) done.push_back(std::move(y));
                } else {
                    todo.push_back({std::move(x), ran});
                }
                if (todo.size() > 24) break;
            }
        }
        return done;
    }

    long most_lines = 1500000;  // (the open world of scenario 11 is a dozen scenarios wide)
    long lines = 0;  // read so far by this search
    std::map<std::pair<int, int>, long> spent;  // ... by event

private:
    bool Matters(int map, const Word &k) {
        if ((k[0] == 0 && k[1] == 2) || (k[0] == 1 && k[1] == 3)) return r_.local[map].count(k) > 0;
        if (k[1] == 1 && k[0] != 2) return r_.story.count(Own(GroupOf(map / kScenario), k[0], 1, k[2])) > 0 || r_.story.count(Own(GroupOf(w_.story), k[0], 1, k[2])) > 0;
        return r_.story.count(k) > 0;
    }
    // A chest whose item nothing asks for.
    bool Chest(const fs::EventData &e) const {
        for (const Line &l : e.lines)
            if (!l.empty() && l[0] == kOpVariableSetList && l[1] == 2)
                for (size_t i = 0; i < l[2]; ++i)
                    if (W(l, 3 + 6 * i) == 8 && L(l, 5 + 6 * i) > 0 && r_.story.count({2, 0, L(l, 5 + 6 * i)})) return false;
        return true;
    }

    struct Frame {
        const fs::EventData *e;
        size_t line;
    };
    const World &w_;
    Reads &r_;
    int budget_ = 0, settles_ = 0;
    std::set<std::pair<std::array<int, 3>, std::map<Word, int>>> forks_;  // (event, line, calls deep), the words: a fork taken before leads nowhere new
    bool Fork(const Sim &s, const std::vector<Frame> &st) {
        return forks_.insert({{st.back().e->id(), static_cast<int>(st.back().line), static_cast<int>(st.size())}, s.set}).second;
    }

    static bool Compare(int a, int op, int b) {
        switch (op) {
            case 0: return a == b;
            case 1: return a != b;
            case 2: return a > b;
            case 3: return a < b;
            case 4: return a >= b;
            case 5: return a <= b;
            case 6: return (a & b) != 0;
            case 7: return (a | b) != 0;
            default: return a != b;
        }
    }

    const std::vector<const fs::EventData *> &Autos(int map) {
        const auto it = r_.autos.find(map);
        if (it != r_.autos.end()) return it->second;
        std::vector<const fs::EventData *> &v = r_.autos[map];
        for (const fs::EventData &e : w_.events(map))
            if ((e.boot() == 4 || e.boot() == 5 || e.boot() == 7) && !e.lines.empty() && !Idle(map, e)) v.push_back(&e);
        return v;
    }

    int Reg(const Sim &s, int i) const {
        const auto it = s.set.find({1, 2, i});
        return it == s.set.end() ? kUnknown : it->second;
    }

    // One side of an IF, or VARIABLE's source: (kind, a, b, c).
    int Value(const Sim &s, int kind, int a, int b, int c, int mask) const {
        if (mask & 4) c = Reg(s, c);
        if ((mask & 3) || c == kUnknown) return kUnknown;
        switch (kind) {
            case 1: return Get(s, Own(s.group, 0, b, c));
            case 2: return c != 0;
            case 3: return b == 2 ? Reg(s, c) : Get(s, Own(s.group, 1, b, c));
            case 4: return b == 0 && c == 0 ? a : kUnknown;  // (a member's own number)
            case 5: return b == 1 && c == 5 ? s.map % kScenario : b == 2 || b == 3 ? w_.party(b, c) : kUnknown;  // (who leads, how many, the gil: as they are now)
            case 7: return Get(s, {2, 0, a});
            case 9: case 10: return c;
            default: return kUnknown;
        }
    }

    void Write(Sim &s, const Word &k, int v) {
        if (k[0] == 1 && k[1] == 2) {
            s.set[k] = v;
            return;
        }
        const bool local = (k[0] == 0 && k[1] == 2) || (k[0] == 1 && k[1] == 3), system = k[1] == 0 && k[0] != 2;
        if (local ? r_.local[s.map].count(k) > 0 : system || r_.story.count(k)) Put(s, k, v);
    }

    void Leave(Sim s, std::vector<Sim> &out) {
        for (auto it = s.set.begin(); it != s.set.end();) it = it->first[0] == 1 && it->first[1] == 2 ? s.set.erase(it) : std::next(it);
        if (out.size() < 48) out.push_back(std::move(s));
    }

    void Step(Sim s, std::vector<Frame> st, std::vector<Sim> &out) {
        while (!st.empty()) {
            Frame &f = st.back();
            if (f.line >= f.e->lines.size()) {
                st.pop_back();
                continue;
            }
            if (--budget_ < 0 || ++lines > most_lines) return;
            const Line &l = f.e->lines[f.line++];
            if (l.empty()) continue;
            switch (l[0]) {
                case kOpExit: st.pop_back(); break;
                case kOpGoto: f.line = static_cast<size_t>(std::max(0, W(l, 1))); break;
                case kOpFlag: {
                    int w[3];
                    for (int i = 0; i < 3; ++i) w[i] = (l[1] >> i) & 1 ? Reg(s, W(l, 2 + 2 * static_cast<size_t>(i))) : W(l, 2 + 2 * static_cast<size_t>(i));
                    if (w[0] == kUnknown || w[1] == kUnknown) break;
                    const Word k = Own(s.group, 0, w[0], w[1]);
                    const int old = w[2] == 2 ? Get(s, k) : 0;
                    Write(s, k, w[2] == kUnknown || old == kUnknown ? kUnknown : w[2] == 2 ? !old : w[2] != 0);
                    break;
                }
                case kOpVariable: {
                    const int m = l[2], op = m & 4 ? kUnknown : W(l, 7);
                    const int idx = m & 2 ? Reg(s, W(l, 5)) : W(l, 5);
                    if ((m & 1) || idx == kUnknown) break;
                    const Word k = Own(s.group, 1, W(l, 3), idx);
                    const int64_t v = Value(s, l[1], W(l, 9), W(l, 11), L(l, 13), m >> 3);
                    if (k[1] == 5 && idx == 0 && v != kUnknown && v > w_.story) s.end = true;  // (on to the next scenario)
                    if (k[1] == 5 && idx == 3 && v != kUnknown) s.next = static_cast<int>(v);
                    if (k[1] == 5 && idx == 2 && v != kUnknown) s.group = v > 0xfe ? GroupOf(s.map / kScenario) : static_cast<int>(v);
                    const int64_t o = op == 0 ? 0 : k[1] == 2 ? Reg(s, idx) : Get(s, k);
                    int64_t r = kUnknown;
                    if (v != kUnknown && o != kUnknown && op != kUnknown)
                        r = op == 0 ? v : op == 1 ? o + v : op == 2 ? o - v : op == 3 ? o * v : op == 4 ? (v ? o / v : 0) : op == 5 ? (v ? o % v : 0) : op == 6 ? (o & v) : op == 7 ? (o | v) : (o ^ v);
                    Write(s, k, static_cast<int>(r));
                    break;
                }
                case kOpVariableSetList:
                    for (size_t i = 0; i < l[2]; ++i) Write(s, Own(s.group, 1, l[1], W(l, 3 + 6 * i)), L(l, 5 + 6 * i));
                    break;
                case kOpItemAdd: {
                    const int id = l[1] & 1 ? Reg(s, W(l, 2)) : W(l, 2), n = l[1] & 2 ? Reg(s, W(l, 4)) : W(l, 4);
                    if (id == kUnknown || id <= 0 || !r_.story.count({2, 0, id})) break;
                    const int o = Get(s, {2, 0, id});
                    s.set[{2, 0, id}] = n == kUnknown || o == kUnknown ? kUnknown : std::clamp(o + n, 0, 99);
                    break;
                }
                case kOpIf: {
                    const int m = l[1];
                    const int a = Value(s, l[3], W(l, 4), W(l, 6), L(l, 8), m & 7), b = Value(s, l[0xd], W(l, 0xe), W(l, 0x10), L(l, 0x12), (m >> 3) & 7);
                    const size_t other = static_cast<size_t>(std::max(0, W(l, 0x18)));
                    // (does he stand on event n's cell? asked by the map's own event of a ship: only when he got on it)
                    const auto spot = [&](size_t i, int kind) { return l[i] == kind && W(l, i + 3) == 1 && L(l, i + 5) == 0; };
                    if (f.e->boot() == 4 && ((spot(3, 6) && spot(0xd, 5)) || (spot(3, 5) && spot(0xd, 6))) && W(l, 0x16) <= 1) {
                        const bool on = s.ship >= 0 && s.ship == (l[3] == 6 ? W(l, 4) : W(l, 0xe));
                        if (on != (W(l, 0x16) == 0)) f.line = other;
                        break;
                    }
                    if (a == kUnknown || b == kUnknown) {
                        if (!Fork(s, st)) return;
                        std::vector<Frame> t = st;
                        t.back().line = other;
                        Step(s, std::move(t), out);
                    } else if (!Compare(a, W(l, 0x16), b)) {
                        f.line = other;
                    }
                    break;
                }
                case kOpGotoRandom:  // (no script of the game has one)
                    break;
                case kOpYesNo: {
                    if (!Fork(s, st)) return;
                    std::vector<Frame> t = st;
                    t.back().line = static_cast<size_t>(std::max(0, W(l, 4)));
                    Sim no = s;
                    no.answers.push_back(1);
                    s.answers.push_back(0);
                    Step(std::move(no), std::move(t), out);
                    break;
                }
                case kOpDiverge:
                    if (!Fork(s, st)) return;
                    for (size_t i = 0; i < l[2]; ++i) {
                        std::vector<Frame> t = st;
                        t.back().line = static_cast<size_t>(std::max(0, W(l, 5 + 4 * i)));
                        Sim x = s;
                        x.answers.push_back(static_cast<int>(i));
                        Step(std::move(x), std::move(t), out);
                    }
                    return;
                case kOpMapChange: {
                    int w[4];
                    for (int i = 0; i < 4; ++i) w[i] = (l[1] >> i) & 1 ? Reg(s, W(l, 2 + 2 * static_cast<size_t>(i))) : W(l, 2 + 2 * static_cast<size_t>(i));
                    if (w[0] == kUnknown) return;
                    s.moved = true, s.ride = false, s.map = (s.next >= 0 ? s.next : s.map / kScenario) * kScenario + w[0], s.group = s.next >= 0 ? GroupOf(s.next) : s.group, s.next = s.ship = -1, s.x = w[2], s.y = w[3];
                    Leave(std::move(s), out);
                    return;
                }
                case kOpQuitTitle: case kOpGameClear:
                    s.end = true;
                    Leave(std::move(s), out);
                    return;
                case kOpCall: {
                    const int to = l[2] & 1 ? Reg(s, W(l, 3)) : W(l, 3), at = l[2] & 2 ? Reg(s, W(l, 5)) : W(l, 5);
                    if (to == kUnknown || at == kUnknown) break;
                    if (to == 260) {
                        if (Reg(s, 0) == kUnknown) return;
                        s.moved = true, s.ride = false, s.map = (s.next >= 0 ? s.next : s.map / kScenario) * kScenario + Reg(s, 0), s.group = s.next >= 0 ? GroupOf(s.next) : s.group, s.next = s.ship = -1, s.x = Reg(s, 2), s.y = Reg(s, 3);
                        Leave(std::move(s), out);
                        return;
                    }
                    if (to == 257) {
                        Put(s, {0, 0, 1}, 1);
                        s.fought = true;
                        Leave(std::move(s), out);
                        return;
                    }
                    if (to == 259) {  // (a chest: its flag, its item)
                        const int flag = Reg(s, 12), item = Reg(s, 8), n = Reg(s, 9);
                        if (flag != kUnknown) Write(s, {0, 3, flag}, 1);
                        if (item != kUnknown && item > 0 && r_.story.count({2, 0, item}) && Get(s, {2, 0, item}) != kUnknown) s.set[{2, 0, item}] = Get(s, {2, 0, item}) + std::max(1, n);
                        break;
                    }
                    if (to == 269 && Reg(s, 4) == 1 && !(w_.story >= 11 && Reg(s, 0) == 1)) s.ride = true;  // (a vehicle placed under the party; the open world's chocobo: no more than on foot)
                    if (to >= 256 || st.size() > 8) break;
                    if (const fs::EventData *e = Find(s.map, to)) st.push_back({e, static_cast<size_t>(std::max(0, at))});
                    break;
                }
                default: break;
            }
        }
        Leave(std::move(s), out);
    }
};

void Collect(const std::vector<fs::EventData> &evs, int map, int story, Reads &r) {
    const auto add = [&](const Word &k) {
        if (k[0] != 2 && k[1] == 1) r.story.insert(Own(GroupOf(map / kScenario), k[0], 1, k[2])), r.story.insert(Own(GroupOf(story), k[0], 1, k[2]));
        else if (k[0] == 2 || k[1] == 4) r.story.insert(k);
        else if ((k[0] == 0 && k[1] == 2) || (k[0] == 1 && k[1] == 3)) r.local[map].insert(k);
    };
    for (const fs::EventData &e : evs) {
        const uint8_t *h = e.hdr.data();
        for (const int o : {9, 14})
            if (h[o]) add({0, h[o + 1], fs::ReadS16Be(h + o + 2)});
        if (h[19]) add({1, h[20], fs::ReadS16Be(h + 21)});
        if (h[28]) add({2, 0, fs::ReadS16Be(h + 29)});
        std::set<Word> wrote;
        if (e.boot() == 4)  // (what every entry of the map clears first only says by which way he left it: no story)
            for (const Line &l : e.lines) {
                if (!l.empty() && l[0] == kOpIf) break;
                if (l.size() > 7 && l[0] == kOpFlag && l[1] == 0 && W(l, 2) == 1 && W(l, 6) == 0) r.writers[Own(GroupOf(map / kScenario), 0, 1, W(l, 4))] += 100;
            }
        for (const Line &l : e.lines) {
            if (l.empty()) continue;
            if (l[0] == kOpFlag && l[1] == 0 && wrote.insert({0, W(l, 2), W(l, 4)}).second) ++r.writers[Own(GroupOf(map / kScenario), 0, W(l, 2), W(l, 4))];
            if (l[0] == kOpIf)
                for (const size_t s : {size_t{3}, size_t{0xd}}) {
                    if (s + 8 >= l.size()) continue;
                    if (l[s] == 1) add({0, W(l, s + 3), L(l, s + 5)});
                    if (l[s] == 3) add({1, W(l, s + 3), L(l, s + 5)});
                    if (l[s] == 7) add({2, 0, W(l, s + 1)});
                }
            if (l[0] == kOpVariable && l[1] == 3) add({1, W(l, 11), L(l, 13)});  // (a counter copied before it is compared)
            if (l[0] == kOpVariable && l[1] == 1) add({0, W(l, 11), L(l, 13)});
        }
    }
}

}  // namespace

// GameClass's story data of a scenario (the log's "story data of scenario N (group G)").
// PARITY: ENHANCEMENT test tool
int GroupOf(int scenario) {
    static constexpr int kOf[16] = {0, 0, 1, 2, 1, 2, 1, 2, 1, 2, 3, 4, 4, 0, 4, 4};
    return kOf[scenario & 15];
}

// The way back into another scenario (it appears once that scenario was played: flag type 5).
// PARITY: ENHANCEMENT test tool
bool Portal(const fs::EventData &e) {
    if (!(e.hdr[9] && e.hdr[10] == 5) && !(e.hdr[14] && e.hdr[15] == 5)) return false;
    for (const std::vector<uint8_t> &l : e.lines)
        if (l.size() > 8 && l[0] == kOpVariable && W(l, 3) == 5 && W(l, 5) == 0) return true;
    return false;
}

// PARITY: ENHANCEMENT test tool
Plan Search(const World &w, int most_nodes) {
    static std::map<int, Reads> all;  // (one per scenario played)
    Reads &r = all[w.story];
    if (r.story.empty())
        for (int s = w.story < 11 ? w.map / kScenario : 0; s <= (w.story < 11 ? w.map / kScenario : 15); ++s)
            for (int m = 0; m < 10000; ++m)
                if (const auto &evs = w.events(s * kScenario + m); !evs.empty()) Collect(evs, s * kScenario + m, w.story, r);
    Runner run(w, r);
    if (w.story >= 11) run.most_lines *= 8, most_nodes *= 5;
    const bool aimed = !w.guide.empty() || !w.want.empty();
    if (w.story >= 11 && aimed) run.most_lines *= 4, most_nodes *= 5;

    struct Node {
        Sim s;
        int region = -1, cost = 0, steps = 0, first = -1, event = -1;
        std::vector<int> answers;
        Word goal{-9, 0, 0};
        int value = 0, from = -1;
    };
    std::vector<Node> pool;
    using Key = std::pair<int, int>;  // (cost, node)
    std::priority_queue<Key, std::vector<Key>, std::greater<Key>> open;
    std::set<std::pair<std::pair<int, int>, std::map<Word, int>>> been;

    // (two states are the same place in the story when only the system's words or what every door writes tell them apart)
    const auto key_of = [&](const Sim &s, int region) {
        std::map<Word, int> k;
        for (const auto &[word, v] : s.set)
            if (word[0] == 2 || (region == -2 && word[0] == 0 && word[1] == 2) || (word[1] != 0 && !r.Same(word))) k.emplace(word, word[0] == 2 && v != kUnknown ? v > 0 : v);  // (an item: had or not, not how many; here, on this visit, a map's own flag 2:n is a lever, whatever other maps do with that number)
        k[{9, 0, 0}] = s.group;
        return k;
    };
    Node start;
    start.s.map = w.map, start.s.group = w.group, start.region = -2;
    pool.push_back(start);
    open.push({0, 0});
    Plan p;
    std::map<std::pair<int, int>, int> here;  // states looked at per place
    int nodes = 0;
    static const bool trace = std::getenv("FFD_AUTO_TRACE") != nullptr;
    // (several ways at once, tools/playthrough.py: another order of what costs about the same)
    static const int mix = std::getenv("FFD_AUTO_MIX") ? std::atoi(std::getenv("FFD_AUTO_MIX")) : 0;
    while (!open.empty() && nodes < most_nodes && run.lines < run.most_lines) {
        const auto [cost, at] = open.top();
        open.pop();
        const Node n = pool[static_cast<size_t>(at)];
        if (n.goal[0] != -9) {
            p.event = n.first, p.answers = n.answers, p.goal = n.goal, p.value = n.value, p.cost = n.cost, p.steps = n.steps, p.goal_map = n.s.map, p.goal_event = n.event;
            for (int i = at; i >= 0 && pool[static_cast<size_t>(i)].from >= 0; i = pool[static_cast<size_t>(i)].from) {
                const Node &f = pool[static_cast<size_t>(pool[static_cast<size_t>(i)].from)];
                p.way.insert(p.way.begin(), {f.s.map, f.region, pool[static_cast<size_t>(i)].event});
            }
            break;
        }
        // (by the guide in the open world: the way there matters, not every order of what lies beside it)
        if (int &n_here = here[{n.s.map, n.region}]; w.story >= 11 && aimed && n_here++ >= (n.s.map == w.map ? 60 : 6)) continue;
        if (!been.insert({{n.s.map, n.region}, key_of(n.s, n.region)}).second) continue;
        ++nodes;
        if (trace) {
            std::printf("auto: node %d from %d cost %d map %d.%d event %d:", at, n.from, cost, n.s.map, n.region, n.event);
            for (const auto &[k, v] : n.s.set) std::printf(" %d.%d.%d=%d", k[0], k[1], k[2], v == kUnknown ? -999 : v);
            std::printf("\n");
        }
        const bool changed = std::any_of(n.s.set.begin(), n.s.set.end(), [&](const auto &x) { return x.first[1] == kOpened || (x.first[1] == 1 && x.first[0] != 2 && !r.Same(x.first)); });
        for (const fs::EventData &e : w.events(n.s.map)) {
            const int b = e.boot();
            if (const int by = w.board(n.s.map, n.region, e.id()); by >= 0 && !n.s.set.count({0, kOpened, 1000})) {
                Sim on = n.s;  // (a ship with a deck: the map's own event takes him inside)
                on.answers.clear(), on.ship = e.id(), on.set[{0, kOpened, 1000}] = 1;
                std::vector<Sim> decks = run.Settle(on, false);
                decks.erase(std::remove_if(decks.begin(), decks.end(), [&](const Sim &d) { return d.map == n.s.map; }), decks.end());
                if (decks.empty()) decks.push_back(on);
                for (Sim &d : decks) {
                    Node t;
                    t.from = at, d.ship = -1;
                    t.region = d.map == n.s.map ? -3 : w.region_of(d.map, d.x, d.y);
                    t.cost = cost + 3 + by, t.steps = n.steps + 1, t.event = e.id();
                    t.first = n.first < 0 ? e.id() : n.first, t.answers = n.answers;
                    t.s = std::move(d), t.s.x = t.s.y = -1;
                    pool.push_back(std::move(t));
                    open.push({pool.back().cost, static_cast<int>(pool.size()) - 1});
                }
                continue;
            }
            if (e.lines.empty() || Portal(e) || !(b == 1 || b == 2 || b == 3 || b == 6 || b == 7 || b == 8)) continue;
            const int hop = w.hop(n.s.map, e.id());
            const bool opens = run.Opens(n.s.map, e) && !n.s.set.count({0, kOpened, e.id()});
            const bool wanted = w.want.count({n.s.map, e.id()}) > 0;
            if (n.steps == 0 && w.again(n.s.map, e.id()) >= 8) continue;  // (planned for eight times and nothing new came of it: something else first)
            if ((hop < 0 && hop != kSomewhere && !opens && !wanted && run.Idle(n.s.map, e)) || !run.Appears(n.s, e)) continue;
            if (trace && n.steps > 0 && n.region == -2) std::printf("auto: then (%d steps, %zu words) event %d: walk %d, idle %d\n", n.steps, n.s.set.size(), e.id(), w.reach(n.s.map, n.region, e.id(), changed), run.Idle(n.s.map, e));
            int walk = w.reach(n.s.map, n.region, e.id(), changed);
            if (walk < 0 && n.region == -2 && n.steps > 0 && !w.tried(e.id(), [&](const Word &k) { return run.Get(n.s, Own(n.s.group, k[0], k[1], k[2])); })) walk = 6;  // (something was done here: the way may be open now)
            if (walk < 0) continue;
            if (mix) walk += static_cast<int>((static_cast<uint32_t>(n.s.map * 131 + e.id()) * 2654435761u ^ static_cast<uint32_t>(mix) * 40503u) >> 7) % (mix % 3 ? 12 : 40);
            walk += (opens ? 12 : 6) * std::min(opens ? 1000 : 4, w.again(n.s.map, e.id()));
            if (wanted) {  // (what it does then is the game's business: to get there is the goal)
                Node t;
                t.from = at, t.region = n.region, t.steps = n.steps + 1, t.event = e.id(), t.s = n.s;
                t.goal = {-3, 0, n.s.map}, t.value = e.id();
                t.cost = cost + 1 + walk + 5 * w.hoped(t.goal, t.value, n.s.map * 1000 + e.id());
                t.first = n.first < 0 ? e.id() : n.first;
                if (n.first >= 0) t.answers = n.answers;
                pool.push_back(std::move(t));
                open.push({pool.back().cost, static_cast<int>(pool.size()) - 1});
            }
            Sim before = n.s;
            before.answers.clear();
            before.x = before.y = -1;
            if (run.lines > run.most_lines) break;
            for (Sim &a : run.Run(before, e)) {
                const bool left = a.moved || a.fought, moved = a.moved;
                const int to = a.map;
                if (run.lines > run.most_lines) break;
                for (Sim &o : run.Settle(std::move(a), left)) {
                    if (opens && !left) o.set[{0, kOpened, e.id()}] = 1;
                    if (trace && n.steps == 0) {
                        std::printf("auto: what if event %d:", e.id());
                        for (const auto &[k, v] : o.set) std::printf(" %d.%d.%d=%d", k[0], k[1], k[2], v == kUnknown ? -999 : v);
                        std::printf(" map %d%s\n", o.map, left ? " (left)" : "");
                    }
                    Node t;
                    t.from = at;
                    t.region = !moved && o.map == n.s.map ? n.region : w.region_of(o.map, o.x, o.y);
                    if (!moved && o.map != n.s.map) t.region = w.region_of(o.map, o.x, o.y);
                    if (t.region == -1 && moved) t.region = w.arrives(n.s.map, e.id(), o.map);
                    if (hop >= 0 && !left && o.map == n.s.map) t.region = hop;
                    if (hop == kSomewhere && !left && o.map == n.s.map) t.region = -1;
                    if (o.ride) t.region = -3, o.ride = false;
                    const int extra = moved ? 3 * w.turned(n.s.map, e.id(), to) : 0;
                    t.cost = cost + 1 + walk + extra, t.steps = n.steps + 1;
                    t.first = n.first < 0 ? e.id() : n.first;
                    t.answers = n.first < 0 ? o.answers : n.answers;
                    t.event = e.id();
                    if (!w.want.empty()) {
                        if (o.end) continue;
                        if (!w.visited->count(o.map) && w.want.count({o.map, -1})) {
                            t.goal = {-1, 0, o.map}, t.value = o.map;
                            t.cost += 5 * w.hoped(t.goal, o.map, n.s.map * 1000 + e.id());
                        }
                    } else if (o.end && w.guide.empty()) {
                        t.goal = {-2, 0, 0};
                        t.cost += 5 * w.hoped(t.goal, 0, n.s.map * 1000 + e.id());
                    } else {
                        int best = 1 << 30;
                        for (const auto &[k, v] : o.set) {
                            if (v == kUnknown || !((k[0] != 2 && (k[1] == 1 || k[1] == 4)) || (k[0] == 2 && v > 0))) continue;
                            const int val = k[0] == 2 ? 1 : v;
                            if (w.guide.empty() ? r.Scratch(k) || w.seen->count({k, val}) != 0 : !w.guide.count({k, val})) continue;
                            int many = 0;  // (a counter with many values seen is no story)
                            for (auto s = w.seen->lower_bound({k, INT32_MIN}); w.guide.empty() && k[0] == 1 && s != w.seen->end() && s->first == k; ++s) ++many;
                            if (const int c = 5 * w.hoped(k, val, n.s.map * 1000 + e.id()) + 8 * std::max(0, many - 2); c < best) best = c, t.goal = k, t.value = val;
                        }
                        if (t.goal[0] != -9) {
                            t.cost += best;
                        } else if (w.guide.empty() && !w.visited->count(o.map)) {
                            t.goal = {-1, 0, o.map}, t.value = o.map;
                            t.cost += 12 + 5 * w.hoped(t.goal, o.map, n.s.map * 1000 + e.id());
                        }
                    }
                    if (t.goal[0] != -9) {  // (the goal may be a dear one: the search also goes on through it)
                        t.s.map = n.s.map;
                        pool.push_back(t);
                        open.push({t.cost, static_cast<int>(pool.size()) - 1});
                        if (t.goal[0] != -1) continue;
                        t.goal = {-9, 0, 0}, t.cost = cost + 1 + walk + extra;
                    }
                    o.answers.clear(), o.x = o.y = -1;
                    t.s = std::move(o);
                    if (been.count({{t.s.map, t.region}, key_of(t.s, t.region)})) continue;
                    pool.push_back(std::move(t));
                    open.push({pool.back().cost, static_cast<int>(pool.size()) - 1});
                }
            }
        }
    }
    p.nodes = nodes, p.lines = run.lines;
    for (const auto &[k, v] : run.spent)
        if (v > p.dear_lines) p.dear_lines = v, p.dear = k;
    for (const auto &x : been) p.places.insert(x.first);
    return p;
}

}  // namespace ffd::game::autoplan
