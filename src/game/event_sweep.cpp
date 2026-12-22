// event_sweep.cpp -- every event of every map from a plan file, for tools/parity/event_sweep.py (CLAUDE.md item (11)): the live
// field runs them one after the other, FFD_FIELD_TRACE records it and emu_fieldtick.py runs the same on the original.
//
// PARITY-FILE: ENHANCEMENT test driver. Between two ticks of the live field it asks for a map, writes script flags / variables,
// starts an event and presses keys; everything it writes is a line of the trace (Z, D, R, K, F, Q, E), so that the original gets
// the same at the same tick. It decides nothing else: the field, its menus and its map loads run as in the game. A battle is
// answered with the plan's result word instead of being fought (battle_sweep.py fights them), unless the plan says "fight".
//
// The plan (FFD_EVT_SWEEP=<file>, with --scene field): one step per line. FFD_EVT_COVER=<file> gets "item <n> <ticks> <how>"
// and the script lines each item ran first ("c <scenario> <map> <event> <line>"; map 10000: the common events).
//   item <n>                             a new item (the report's unit)
//   map <scenario> <map> <layer> <x> <y> <dir> <seed>   SetMapChangeSelect (layer -1: the map's own start); the driver's random seed
//   zero                                 a new game: every flag and variable 0, its party, bags and records; before a map
//   party <5 or 8 members>               (-1: an empty slot), before a map
//   flag <type> <index> <0/1>            FieldClass::SetFlag
//   var <type> <index> <value>           FieldClass::SetVariable
//   gil <n> / add <item> <n>             GameClass::AddMoney / AddItem
//   auto <ticks> <level> <story ticks>   the auto-player (auto_play.cpp) plays on by itself for so long; level: a joining member's (0: his own);
//                                        no script line run for the first time in <story ticks>: it ends
//   learn <job>                          GameClass::LearnJob
//   equip <member> <5 items>, level <member> <n>   a strong party (the stats and the full HP / MP)
//   hp <member> <n>                      the member's HP
//   save <slot>                          FieldScene::SaveTo
//   start <event>                        StartEvent(EventIDToIndex(event)), unless it runs already
//   run <most ticks>                     until nothing holds the player any more
//   walk <ticks>                         the player walks about (random directions, Confirm now and then)
//   result <word>                        BattleClass +0x7dec after the next battles (0 won, 0x200 lost, 0x400 fled)
//   goal <x> <y>                         the player walks to that cell (the game's own collision), or until the map changes
//   manual <0/1>                         from here on only the plan's own keys (no Confirm by itself), until manual 0
//   press <key> <ticks> <wait>           platform::Key's number held for `ticks`, then `wait` ticks (after manual 1)
//   shot <path>                          (after manual 1, with FFD_EVT_SHOTS set) a screenshot of the next drawn frame
//   fight <0/1> [hp] [party hp]          the battles are fought for real; with hp no monster keeps more from step 40 on; with party hp
//                                        the party is kept up and the monsters come down to hp by a quarter every 80 steps
//
// This software may be modified and distributed under the terms of the MIT license.

#include "game/event_sweep.h"

#include <algorithm>
#include <cstdlib>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <utility>

#include "game/field_scene.h"
#include "game/interp_probe.h"

namespace ffd::game {

using platform::Event;
using platform::EventType;
using platform::Key;

namespace {
std::string g_sweep_shot;  // (the plan's "shot" step, taken by main.cpp)
std::string g_c1_shot;     // (C1's frame after a traced field tick, taken by main.cpp)
std::string g_c1_known;    // (C1, M208: the regions that frame draws by an approved change, written beside it)
}  // namespace

// PARITY: ENHANCEMENT test tool (C1, Milestone 207: tools/c1/field_frame.py)
void RequestC1Shot(std::string path) { g_c1_shot = std::move(path); }
// PARITY: ENHANCEMENT test tool (C1, Milestone 208): a C1 frame is wanted this frame (GameCore::Render draws it at alpha 1)
bool C1ShotPending() { return !g_c1_shot.empty(); }
// PARITY: ENHANCEMENT test tool (C1, Milestone 208): a region of the pending C1 frame drawn by a user-approved change (the T2 /
// M104 fitted sky, ...), in the view's pixels of a vw x vh view; field_frame.py counts its pixels as known, never as a finding
void AddC1Known(const char *tag, float x0, float y0, float x1, float y1, int vw, int vh) {
    if (g_c1_shot.empty()) return;
    char line[160];
    std::snprintf(line, sizeof line, "%s %.1f %.1f %.1f %.1f %d %d\n", tag, static_cast<double>(x0), static_cast<double>(y0),
                  static_cast<double>(x1), static_cast<double>(y1), vw, vh);
    g_c1_known += line;
}
// PARITY: ENHANCEMENT test tool (C1, Milestone 207; M208: <shot>.known beside it, always written -- empty when nothing is known)
std::string TakeC1Shot() {
    std::string p = std::exchange(g_c1_shot, std::string());
    if (!p.empty()) {
        const std::string known = std::exchange(g_c1_known, std::string());
        if (std::FILE *f = std::fopen((p.substr(0, p.size() - 4) + ".known").c_str(), "w")) {
            std::fputs(known.c_str(), f);
            std::fclose(f);
        }
    }
    return p;
}

// PARITY: ENHANCEMENT test tool (the plan's "shot" step, Milestone 164)
std::string TakeSweepShot() { return std::exchange(g_sweep_shot, std::string()); }

bool EventSweep::Load(const char *path) {
    std::ifstream f(path);
    for (std::string line; std::getline(f, line);) {
        std::istringstream in(line);
        Step s;
        if (!(in >> s.op)) continue;
        if (s.op == "shot") in >> s.text;
        for (long v = 0; in >> v;) s.a.push_back(static_cast<int>(v));
        s.a.resize(8, 0);
        steps.push_back(s);
    }
    if (const char *c = std::getenv("FFD_EVT_COVER")) cover = std::fopen(c, "w");
    return !steps.empty();
}

void EventSweep::Line(int scenario, int map, int event, int line) {
    if (n != line_tick) line_tick = n, tick_lines = 0;
    if (++tick_lines > 300000) Finish("endless loop");  // (a script started without what it expects; the original hangs too)
    if (play && map != 10000) play->ran.insert(event);
    if (!cover) return;
    const std::array<int, 4> k{scenario, map, event, line};
    if (mine.insert(k).second) where = std::to_string(map) + ":" + std::to_string(event) + ":" + std::to_string(line);
    if (seen.insert(k).second) fresh.push_back(k);
}

void EventSweep::EndItem(const char *how) {
    if (cover && item >= 0) {
        for (const auto &k : fresh) std::fprintf(cover, "c %d %d %d %d\n", k[0], k[1], k[2], k[3]);
        std::fprintf(cover, "item %d %d %s\n", item, item_ticks, how);
        std::fflush(cover);
    }
    if (item < 0) seen.clear();  // (Milestone 218: what the process's own first map ran belongs to no item -- the first item that runs it gets it)
    fresh.clear();
    mine.clear();
    item_ticks = 0;
}

void EventSweep::Finish(const char *how) {
    if (const char *f = std::getenv("FFD_AUTO_STATE"); f && play) play->Save(f);
    EndItem(how);
    std::printf("event sweep: %s at item %d (step %zu of %zu)\n", how, item, at, steps.size());
    interp::Report();  // (--interp-check: the process ends here)
    std::fflush(nullptr);
    std::_Exit(0);  // (a test process: nothing to tear down)
}

uint32_t EventSweep::Rand(uint32_t n) {
    rng = rng * 1664525u + 1013904223u;
    return n ? (rng >> 12) % n : 0;
}

void EventSweep::Press(PadInput &in, Key k, int ticks) {
    static const bool log = std::getenv("FFD_EVT_KEYS") != nullptr;  // (a run's keys, to play them again by hand)
    if (log) std::printf("event sweep: key %d at tick %ld\n", static_cast<int>(k), n);
    Event e;
    e.type = EventType::KeyDown;
    e.key = k;
    in.OnEvent(e);
    down.push_back({k, ticks});
}

void EventSweep::ReleaseDue(PadInput &in, bool all) {
    for (size_t i = 0; i < down.size();) {
        if (!all && --down[i].second > 0) {
            ++i;
            continue;
        }
        Event e;
        e.type = EventType::KeyUp;
        e.key = down[i].first;
        in.OnEvent(e);
        down.erase(down.begin() + static_cast<std::ptrdiff_t>(i));
    }
}

// The next step from the hero's cell to (gx, gy): a breadth-first search on the game's own collision check (PassReport's).
int FieldScene::SweepDirTo(int gx, int gy) const {
    const Chara &h = const_cast<FieldScene *>(this)->hero();
    const int w = map_.width, ht = map_.height, layers = static_cast<int>(std::max<size_t>(1, map_.layers.size()));
    const auto idx = [&](int l, int x, int y) { return static_cast<size_t>((l * ht + y) * w + x); };
    if (h.cx < 0 || h.cy < 0 || h.cx >= w || h.cy >= ht || h.layer < 0 || h.layer >= layers) return -1;
    std::vector<int8_t> first(static_cast<size_t>(w * ht * layers), -1);
    std::vector<std::array<int, 3>> q{{h.layer, h.cx, h.cy}};
    first[idx(h.layer, h.cx, h.cy)] = 4;
    static constexpr int kD[4][2] = {{0, -1}, {0, 1}, {-1, 0}, {1, 0}};
    for (size_t i = 0; i < q.size(); ++i) {
        const auto [l, x, y] = q[i];
        if (x == gx && y == gy) return first[idx(l, x, y)];
        for (int d = 0; d < 4; ++d) {
            const int nx = x + kD[d][0], ny = y + kD[d][1];
            if (nx < 0 || ny < 0 || nx >= w || ny >= ht || CheckMovePass(l, x, y, kD[d][0], kD[d][1]) != kMovePass) continue;
            const int nl = std::clamp(LayerOfPosition(l, nx, ny), 0, layers - 1);
            if (first[idx(nl, nx, ny)] >= 0) continue;
            first[idx(nl, nx, ny)] = static_cast<int8_t>(i == 0 ? d : first[idx(l, x, y)]);
            q.push_back({nl, nx, ny});
        }
    }
    return -1;
}

// Before a tick: the keys of the next one, then the plan's steps that are due.
void FieldScene::SweepBefore(GameCore &game) {
    EventSweep &s = *sweep_;
    if (s.n == 0) {
        const party::Table t = events_vm_.PartyTable();
        s.start.inv = events_vm_.inventory();
        s.start.party = *t.party;
        std::copy(t.slots, t.slots + s.start.slots.size(), s.start.slots.begin());
        std::copy(t.entry, t.entry + s.start.entry.size(), s.start.entry.begin());
        s.start.menu_flags = events_vm_.MenuFlags();
        s.start.members.assign(battle_.records().begin(), battle_.records().end());
    }
    PadInput &in = game.input();
    ++s.item_ticks;
    ++s.n;
    s.ReleaseDue(in, false);
    if (!loaded_) s.Finish("load failed");
    if (s.manual) {  // the plan's own keys, in the menu and the battle too
        if (s.pause > 0 && --s.pause > 0) return;
        while (s.at < s.steps.size() && s.manual) {
            const EventSweep::Step &p = s.steps[s.at];
            if (p.op != "press" && p.op != "manual" && p.op != "shot") break;
            ++s.at;
            if (p.op == "shot") {
                g_sweep_shot = p.text;
                continue;
            }
            if (p.op == "manual") {
                s.manual = p.a[0] != 0;
                continue;
            }
            s.Press(in, static_cast<Key>(p.a[0]), p.a[1]);
            s.pause = p.a[1] + p.a[2];
            return;
        }
        if (s.manual) s.Finish("manual: a step that is no key");
        return;
    }
    if (s.play) {
        AutoPlay &a = *s.play;
        if (!std::exchange(a.first_seen, true)) AutoBegin();
        ++a.ticks, ++a.held_up;
        if (a.ticks < a.shift) return;  // (once more from the save after a defeat: the same fight never falls twice alike)
        if (std::exchange(a.entry_seen, maps_loaded_) != maps_loaded_) a.entry = {hero().cx, hero().cy}, a.entry_load = maps_loaded_;
        if (s.seen.size() != a.fresh_n) a.fresh_n = s.seen.size(), a.fresh_at = a.ticks;
        if (s.wait > 0 && a.ticks - a.fresh_at > s.wait) {
            std::printf("auto: held by: battle %d script %d (event %d) message %d sentence %d lock %d menu %d (tick %ld, the last new thing at %ld)\n", battle_.active(), events_vm_.Running(), events_vm_.running_id(), MessageBusy(),
                        SentenceShown(), events_vm_.ControlLock(), menu_.active(), a.ticks, a.fresh_at);
            s.Finish("auto: nothing new");
        }
        const bool away = battle_.active() || pending_.active || InBattlePause() || (chr_.ctl.c18 >> 16) != 2 || (chr_.ctl.c20 >> 16) != 2;
        // (a sign that stays on the screen while the player walks about -- the casino's coins -- is no scene)
        const bool acts = events_vm_.Running() || MessageBusy() || events_vm_.ControlLock() > 0;
        a.sign = SentenceShown() && !acts ? a.sign + 1 : 0;
        if (a.sign > 40) a.signs = maps_loaded_;
        bool busy = away || acts || (SentenceShown() && a.signs != maps_loaded_);
        // (a floor whose own event runs for as long as the player stands on it and moves him by the keys he holds: he goes on)
        const bool held = !away && !MessageBusy() && !choice_active_ && !SentenceShown() && !menu_.active();
        a.grind = held ? a.grind + 1 : 0;
        if (held && a.grind > (a.floor == maps_loaded_ ? 1 : 200) && (a.floor == maps_loaded_ || a.ticks - a.fresh_at > 100)) {
            bool own = false;
            for (const fs::EventData &e : events_)
                own |= hero().cx >= e.x() && hero().cx < e.x() + e.w() && hero().cy >= e.y() && hero().cy < e.y() + e.h() &&
                       (AutoIce(e) || AutoJumps(e)[0] || AutoJumps(e)[1]);
            if (own) busy = false, s.quiet = 2, a.floor = maps_loaded_;
        }
        if (std::getenv("FFD_AUTO_DEBUG") && a.ticks - a.fresh_at > 500 && a.ticks % 2000 == 0)
            std::printf("auto: idle at tick %ld: busy %d (away %d: battle %d pending %d pause %d modes %x %x; acts %d, sentence %d) chore %d at %d\n", a.ticks, busy, away, battle_.active(), pending_.active, InBattlePause(),
                        chr_.ctl.c18, chr_.ctl.c20, acts, SentenceShown(), a.chore, a.chore_at);
        if (busy) s.quiet = 0, s.goal_dir = -1;
        if (busy && !s.down.empty() && s.down.back().second > 1000) s.ReleaseDue(in, true);
        if (a.ticks > a.limit && (!busy || (a.menu_mine && menu_.active())) && AutoSave(in)) return;
        if (a.ticks > a.limit + 80000) s.Finish("auto: not saved");
        if (a.chore && AutoChore(in, battle_.active() || pending_.active || InBattlePause() || events_vm_.Running() || MessageBusy())) return;
        if (AutoKeys(in, busy)) return;
        if (std::getenv("FFD_AUTO_DEBUG") && a.ticks % 1000 == 0)
            std::printf("auto: free at tick %ld: quiet %d target %d goal %d keys %zu hero (%d,%d) layer %d moving %d riding %d\n", a.ticks, s.quiet, a.target, s.goal_dir, s.down.size(), hero().cx, hero().cy, hero().layer,
                        hero().moving ? 1 : 0, events_vm_.GetFlag(0, 14) ? 1 : 0);
        if (++s.quiet >= 2) a.grind = 0, AutoStep(game);
        return;
    }
    const bool walking = s.walk > 0;
    if (menu_.active()) {
        // Any key for a while (the pages change the records: handed over with D), then Cancel (a notice wants Confirm), in turn
        // with Confirm and Start (an empty name takes a letter), until it closes.
        static constexpr Key kAny[] = {Key::Confirm, Key::Confirm, Key::Down, Key::Up, Key::Cancel, Key::Start, Key::Left, Key::Right};
        ++s.menu_ticks;
        if (s.n % 5 == 0) s.Press(in, s.menu_ticks < 260 ? kAny[s.Rand(8)]
                                        : s.menu_ticks / 100 % 2 ? (s.menu_ticks / 5 % 3 ? Key::Cancel : Key::Confirm) : s.menu_ticks % 100 < 50 ? Key::Confirm : Key::Start, 2);
        if (s.menu_ticks > 6000) s.Finish("menu stuck");
        return;
    }
    s.menu_ticks = 0;
    if (choice_active_ && !s.chose && !choice_labels_.empty())
        choice_cursor_ = static_cast<int>(s.Rand(static_cast<uint32_t>(choice_labels_.size())));
    s.chose = choice_active_;
    if (walking && !events_vm_.Running() && s.n % 12 == 0) {
        static constexpr Key kDirs[] = {Key::Up, Key::Down, Key::Left, Key::Right};
        s.ReleaseDue(in, true);
        s.Press(in, kDirs[s.Rand(4)], 11);
    }
    if (s.n % 6 == 0 && s.goal_map < 0 && (!walking || s.Rand(3) == 0)) s.Press(in, Key::Confirm, 2);
    if (battle_.active() || pending_.active || InBattlePause() || (chr_.ctl.c18 >> 16) != 2 || (chr_.ctl.c20 >> 16) != 2) {
        s.quiet = 0;
        if (++s.away > 40000) s.Finish("away too long");
        return;
    }
    s.away = 0;
    const bool busy = events_vm_.Running() || MessageBusy() || SentenceShown() || choice_active_;
    s.quiet = busy ? 0 : s.quiet + 1;
    if (s.walk > 0 && --s.walk > 0) return;
    if (s.goal_map >= 0) {  // "goal": a held direction, cell by cell, until the cell or another map is reached
        const int d = s.goal_map == maps_loaded_ ? SweepDirTo(s.goal[0], s.goal[1]) : 4;
        if (d >= 0 && d < 4 && ++s.goal_ticks < 6000) {
            if (s.goal_dir != d || s.down.empty()) {
                s.ReleaseDue(in, true);
                s.Press(in, static_cast<Key>(d), 1000000);
                s.goal_dir = d;
            }
            if (busy) s.ReleaseDue(in, true), s.goal_dir = -1;
            return;
        }
        s.ReleaseDue(in, true);
        if (d != 4) std::printf("event sweep: goal (%d,%d) on map %d not reached: hero at (%d,%d)\n", s.goal[0], s.goal[1], map_id_, hero().cx, hero().cy);
        s.goal_map = s.goal_dir = -1;
    }
    if (s.wait > 0) {
        // No script line the item has not run yet for 1000 ticks (the staff roll's end waits 900): it waits for good, or goes round.
        s.same = s.mine.size() == s.mine_before ? s.same + 1 : 0;
        s.mine_before = s.mine.size();
        if (s.quiet < 4 && --s.wait > 0 && s.same < 1000) return;
        if (s.quiet < 4) s.late = true;
        s.wait = 0;
    }
    for (; s.at < s.steps.size(); ) {
        const EventSweep::Step &p = s.steps[s.at++];
        const auto &a = p.a;
        if (p.op == "item") {
            s.EndItem(s.late ? ("stuck " + s.where).c_str() : "ok");
            s.late = false;
            s.item = a[0];
            std::printf("event sweep: item %d\n", s.item);
        } else if (p.op == "map") {
            s.rng = static_cast<uint32_t>(a[6]);
            trig_ = {};  // (an item cut off in the middle of a wait)
            if (field_trace_) {
                // The state the original goes on from: a difference stays in its own item.
                std::fprintf(field_trace_, "Z %d ", s.item);
                for (uint8_t b : events_vm_.vars().m) std::fprintf(field_trace_, "%02x", b);
                std::fprintf(field_trace_, "\n");
                TraceHandOver();
                TraceRand();
                // The words outside them: MENU_FLAGS_CONTROL's, the system flags (flag type 5), variable 5:6, the save's result, the way out of a dungeon.
                std::fprintf(field_trace_, "D 0x3447c %08x\nD 0x1a174 %08x\nD 0x42d06 %02x\nD 0x4e100 %02x000000\n",
                             __builtin_bswap32(events_vm_.MenuFlags()), __builtin_bswap32(events_vm_.vars().sys_flags),
                             events_vm_.SaveDisabled(), static_cast<unsigned>(menu_.save_result()) & 0xffu);
                const auto &ret = events_vm_.dungeon_return();  // (TELEPORT's four words, which "zero" took back)
                std::fprintf(field_trace_, "D 0x25348 %08x%08x%08x%08x\n", __builtin_bswap32(static_cast<uint32_t>(ret[0])),
                             __builtin_bswap32(static_cast<uint32_t>(ret[1])), __builtin_bswap32(static_cast<uint32_t>(ret[2])),
                             __builtin_bswap32(static_cast<uint32_t>(ret[3])));
                std::fprintf(field_trace_, "K %d %d %d %d %d %d\n", a[0], a[1], a[2], a[3], a[4], a[5]);
            }
            events_vm_.SetVarWord(fieldvar::kE464, a[0]);
            test_load_ = maps_loaded_ + 1;
            ScriptMapChange(a[1], a[2], a[3], a[4], a[5]);
            return;
        } else if (p.op == "zero") {
            for (int32_t o = fieldvar::kFlag0; o < fieldvar::kEnd; o += 4) events_vm_.SetVarWord(o, 0);
            const party::Table t = events_vm_.PartyTable();
            events_vm_.inventory() = s.start.inv;
            *t.party = s.start.party;
            std::copy(s.start.slots.begin(), s.start.slots.end(), t.slots);
            std::copy(s.start.entry.begin(), s.start.entry.end(), t.entry);
            for (int k = 0; k < ability::kRosterSize; ++k) battle_.Record(k) = s.start.members[static_cast<size_t>(k)];
            events_vm_.ResetWords(s.start.menu_flags);
        } else if (p.op == "party") {
            for (int k = 0; k < (a[7] ? 8 : 5); ++k) events_vm_.SetPartySlot(k, a[static_cast<size_t>(k)]);
        } else if (p.op == "flag") {
            events_vm_.SetFlagBit(a[0], a[1], a[2] != 0);
            if (field_trace_) std::fprintf(field_trace_, "F %d %d %d\n", a[0], a[1], a[2] != 0 ? 1 : 0);
        } else if (p.op == "var") {
            events_vm_.SetVariable(a[0], a[1], a[2]);
            if (field_trace_) std::fprintf(field_trace_, "Q %d %d %d\n", a[0], a[1], a[2]);
        } else if (p.op == "gil") {
            events_vm_.AddMoney(a[0]);
            TraceHandOver();
        } else if (p.op == "add") {
            events_vm_.AddItem(a[0], a[1]);
            TraceHandOver();
        } else if (p.op == "learn") {  // (Milestone 218: GameClass::LearnJob)
            events_vm_.LearnJob(a[0]);
            TraceHandOver();
        } else if (p.op == "level") {  // (GameClass::SetLV's level byte and EXP, then the stats and the full HP / MP)
            battle_.Record(a[0])[0x114] = static_cast<uint8_t>(a[1] - 1);
            const uint8_t *e = battle_.LevelRecords() + (a[1] - 1) * 9 + 7;
            battle_.SetMemberWord(a[0], 0x38, e[0] << 24 | e[1] << 16 | e[2] << 8 | e[3]);
            battle_.RecalcStats(a[0]);
            battle_.SetMemberWord(a[0], 0x118, battle_.MemberWord(a[0], 0x1f0));
            battle_.SetMemberWord(a[0], 0x11c, battle_.MemberWord(a[0], 0x1f4));
            TraceHandOver();
        } else if (p.op == "equip") {  // (MEMBER_STATUS +0x4e..; before "level", which makes the stats)
            for (size_t k = 0; k < 5; ++k) {
                battle_.Record(a[0])[0x4e + 2 * k] = static_cast<uint8_t>(a[1 + k]);
                battle_.Record(a[0])[0x4f + 2 * k] = static_cast<uint8_t>(a[1 + k] >> 8);
            }
        } else if (p.op == "hp") {
            battle_.SetMemberWord(a[0], 0x118, a[1]);
            TraceHandOver();
        } else if (p.op == "save") {
            std::string why;
            if (!SaveTo(game, a[0], &why)) std::printf("event sweep: not saved: %s\n", why.c_str());
        } else if (p.op == "start") {
            if (events_vm_.Start(a[0], 0, "sweep") && field_trace_) std::fprintf(field_trace_, "E %d\n", a[0]);
        } else if (p.op == "run") {
            s.wait = a[0], s.quiet = s.same = 0, s.late = false;
            return;
        } else if (p.op == "walk") {
            s.walk = a[0];
            return;
        } else if (p.op == "goal") {
            s.goal = {a[0], a[1]};
            s.goal_map = maps_loaded_;
            s.goal_ticks = 0;
            return;
        } else if (p.op == "auto") {
            s.play = std::make_unique<AutoPlay>();
            s.play->limit = a[0], s.play->level = a[1], s.wait = a[2];
            if (const char *f = std::getenv("FFD_AUTO_SHIFT")) s.play->shift = std::atoi(f);
            if (const char *f = std::getenv("FFD_AUTO_STATE")) std::printf("auto: %s\n", s.play->Load(f) ? "goes on" : "begins");
            return;
        } else if (p.op == "manual") {
            s.manual = a[0] != 0;
            s.ReleaseDue(in, true);
            return;
        } else if (p.op == "result") {
            s.result = a[0];
        } else if (p.op == "fight") {
            s.fight = a[0] != 0;
            battle_.WeakenEnemies(a[1], a[2]);
        } else {
            std::printf("event sweep: unknown step %s\n", p.op.c_str());
        }
    }
    s.Finish(s.late ? ("stuck " + s.where).c_str() : "ok");
}

// ModeBattlePause's battle, answered: the result word its scripts read; nothing else changes.
bool FieldScene::SweepBattle() {
    if (!sweep_ || sweep_->fight) return false;
    battle_.SetEndWord(static_cast<uint32_t>(sweep_->result));
    TraceRand();
    return true;
}

}  // namespace ffd::game
