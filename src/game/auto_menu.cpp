// auto_menu.cpp -- the auto-player's visits to the menu (PHASE2.md STEP 6 (b), Milestone 219; auto_play.cpp).
//
// PARITY-FILE: ENHANCEMENT test driver: the pad's keys only. The party is healed on the way (Item -> Use -> the Phoenix Down on whoever is
// down, the Remedy on whoever is ill, the Megalixir on all) and a new member puts on the best he has (Equipment -> Optimum). What the run is lent for it -- a level, a set
// of equipment, the three items -- are the listed exceptions ("auto: EXCEPTION ..."); no flag, variable or place is ever set.
//
// This software may be modified and distributed under the terms of the MIT license.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <utility>

#include "game/auto_play.h"
#include "game/event_sweep.h"
#include "game/field_scene.h"
#include "game/menu_class.h"

namespace ffd::game {

using platform::Key;

namespace {
constexpr int kMegalixir = 504, kPhoenixDown = 426, kRemedy = 434, kStock = 99, kLow = 20, kLate = 60, kUltima = 39, kBangle = 409;
}

// The strongest piece per hand / head / body / arm the member's job allows, one each into the bag; the menu puts them on.
// PARITY: ENHANCEMENT test tool (the listed exception)
void FieldScene::AutoLend(int m) {
    std::vector<int> lent;
    for (int part = 0; part < 5; ++part) {
        int best = 0, power = -1;
        for (int id = 1; id < 0x180; ++id) {
            const uint8_t *r = battle_.ItemRecord(id);
            if (!r || !btl::MenuIsEquip(*battle_.LiveState(), id, part, m, false)) continue;
            if (part == 1 && std::find(lent.begin(), lent.end(), id) != lent.end()) continue;
            const int worth = static_cast<int16_t>(r[0x38] | r[0x39] << 8);  // (a weapon's attack, armour's defence)
            if (worth > power) power = worth, best = id;
        }
        if (best) lent.push_back(best), events_vm_.AddItem(best, 1);
    }
    if (AutoStory() >= 10) {
        lent.push_back(kUltima), events_vm_.AddItem(kUltima, 1);
        for (const int id : {kBangle, kBangle + 1}) lent.push_back(id), events_vm_.AddItem(id, 1);
    }
    std::printf("auto: EXCEPTION equipment for member %d (map %d:%d):", m, chapter_, map_id_);
    for (const int id : lent) std::printf(" %d", id);
    std::printf("\n");
}

// Tools/optional.py: who sees the hidden memories and talks to dancers and bards is asked by the member's job (13 Memorist, 14 Dancer, 11 Bard):
// one of the fighters takes each on the Job page once the story has taught it. -> the first change still to make.
// PARITY: ENHANCEMENT test tool
bool FieldScene::AutoJob() {
    AutoPlay &a = *sweep_->play;
    const auto &g = *battle_.LiveState();
    if (a.want.empty() || a.job_tries >= 6) return false;
    const auto job_rec = [&](int j) { return g.t->jobs.data() + 0x98 * static_cast<size_t>(j); };
    const auto job_of = [&](int i) { const int m = events_vm_.PartySlot(i); return m < 0 ? -1 : static_cast<int>(battle_.Record(m)[0x34]); };
    for (const int job : {13, 14, 11}) {
        if (!menucls::IsLearnJob(g, job)) continue;
        bool worn = false;
        for (int i = 0; i < 5; ++i) worn |= job_of(i) == job;
        if (worn) continue;
        for (int i = 4; i >= 0; --i) {
            const int m = events_vm_.PartySlot(i), now = job_of(i);
            if (m < 0 || now == 13 || now == 14 || now == 11 || !(battle_.Record(m)[0xbc] & 1) || battle_.MemberWord(m, 0x118) <= 0) continue;
            const auto order = [&](int j) { return job_rec(j)[0x90]; };
            int at = -1, from = -1;  // (the page's list: the jobs learnt that he may take, by the record's +0x90; the hand opens on his own)
            const auto place = [&](int want) {
                int n = 0;
                for (int j = 1; j < g.t->job_count; ++j) n += j != want && menucls::IsLearnJob(g, j) && (job_rec(j)[0x10] & battle_.Record(m)[0x32]) && order(j) < order(want);
                return n;
            };
            if (!(job_rec(job)[0x10] & battle_.Record(m)[0x32])) continue;
            at = place(job), from = place(now);
            a.job_slot = i, a.job_right = at - from, a.job_new = job;
            return true;
        }
    }
    return false;
}

// Is there something to do in the menu now? The player is free.
// PARITY: ENHANCEMENT test tool
bool FieldScene::AutoWantsMenu() {
    AutoPlay &a = *sweep_->play;
    if (a.level <= 0 || a.no_menu == maps_loaded_ || a.ticks < a.menu_next || (a.ticks > a.limit && a.no_save != maps_loaded_)) return false;
    int low = 0, sick = -1;
    a.down = -1;
    for (int i = 0; i < 8; ++i) {
        const int m = events_vm_.PartySlot(i);
        if (m < 0) continue;
        const int hp = battle_.MemberWord(m, 0x118), most = battle_.MemberWord(m, 0x1f0);
        if (hp <= 0 && a.down < 0) a.down = i;
        if (hp > 0 && battle_.MemberWord(m, 0x120) != 0 && sick < 0) sick = i;  // (blind, tiny, a toad ... : it stays after the fight)
        if (hp * 5 < most * 4) ++low;
    }
    if (low || sick >= 0 || AutoStory() >= 10)  // (the late scenarios' bosses take thirty of them)
        for (const int id : {kMegalixir, kPhoenixDown, kRemedy})
            if (const int n = events_vm_.ItemCount(id); n < (AutoStory() >= 10 ? kLate : kLow)) {
                events_vm_.AddItem(id, kStock - n);
                std::printf("auto: EXCEPTION item %d to %d (map %d:%d)\n", id, kStock, chapter_, map_id_);
                TraceHandOver();
            }
    // The Row page: whoever fights stands in front (Attack is all the auto-player does); with a bench, once near the end of a part a member of
    // it takes a fighter's place, so that the fights and the save after it are the new party's (PHASE2.md: the party switching on the way).
    int members = 0, behind = 0;
    for (int i = 0; i < 8; ++i)
        if (const int m = events_vm_.PartySlot(i); m >= 0) ++members, behind += i < 5 && battle_.MemberWord(m, 0x134) != 0;
    const bool swap = members > 5 && a.swaps == 0 && a.limit > 20000 && a.ticks > a.limit - 1500;
    a.chore = a.equip_due ? 1 : a.down >= 0 ? 2 : sick >= 0 ? 4 : low ? 3 : AutoJob() ? 8 : swap ? 6 : behind && a.rows < 4 ? 5 : AutoStory() >= 10 && a.sorted < 2 && a.ticks > 60 + 6000 * a.sorted ? 7 : 0;
    if (a.chore == 4) a.down = sick;
    a.chore_at = 0, a.chore_keys.clear();
    if (!a.chore) a.visits = 0;
    return a.chore != 0;
}

// One tick of the visit; false: it is over (or the menu cannot be opened here).
// PARITY: ENHANCEMENT test tool
bool FieldScene::AutoChore(PadInput &in, bool busy) {
    EventSweep &s = *sweep_;
    AutoPlay &a = *s.play;
    ++a.chore_at;
    if (!menu_.active()) {
        const bool been = a.chore_keys.size() > 0;
        if (busy || been || a.chore_at > 60) {  // (left; a script came between; no menu on this map)
            if (!busy && !been) a.no_menu = maps_loaded_;
            if (const int left = events_vm_.ItemCount(kMegalixir) + events_vm_.ItemCount(kPhoenixDown) + events_vm_.ItemCount(kRemedy); std::exchange(a.stock, left) > left) a.visits = 0;  // (it helped)
            if (been) a.menu_next = a.ticks + (++a.visits % 8 ? 30 : 2000);  // (it did not help: later again)
            if (been && a.chore == 8) {
                const int m = events_vm_.PartySlot(a.job_slot);
                std::printf("auto: tick %ld member %d has job %d now (wanted %d)\n", a.ticks, m, m < 0 ? -1 : battle_.Record(m)[0x34], a.job_new);
                if (m >= 0 && battle_.Record(m)[0x34] == a.job_new) AutoLend(m), a.equip_due = true, TraceHandOver();
                a.menu_next = a.ticks + 30;
            }
            if (been && (a.chore == 5 || a.chore == 6)) {
                std::printf("auto: the party after the Row page:");
                for (int i = 0; i < 8; ++i)
                    if (const int m = events_vm_.PartySlot(i); m >= 0) std::printf(" %d%s", m, battle_.MemberWord(m, 0x134) ? "(back)" : "");
                std::printf("\n");
            }
            a.chore = 0;
            return false;
        }
        if (a.chore_at % 20 == 1) s.ReleaseDue(in, true), s.goal_dir = -1, s.Press(in, Key::Menu, 2);
        return true;
    }
    if (a.chore_at % 9 != 0) return true;
    if (a.chore_keys.empty()) {
        const int hand = menu_.top_hand(), want = a.chore == 1 ? 4 : a.chore == 5 || a.chore == 6 ? 6 : a.chore == 8 ? 0 : 2;  // (Equipment, Row, Job, Item)
        if (hand < 0) return true;
        if (hand != want) {
            s.Press(in, hand < want ? Key::Down : Key::Up, 2);
            return true;
        }
        std::vector<Key> &k = a.chore_keys;
        k.push_back(Key::Confirm);
        if (a.chore == 1) {
            k.push_back(Key::Confirm);
            std::set<int> back;  // (what the members put off on the way comes back into the bag)
            for (int i = 0; i < 8; ++i)
                if (const int m = events_vm_.PartySlot(i); m >= 0) {
                    k.push_back(Key::Start);
                    for (size_t o = 0x4e; o < 0x58; o += 2) back.insert(battle_.Record(m)[o] | battle_.Record(m)[o + 1] << 8);
                    const auto owned = [&](int id) { return events_vm_.ItemCount(id) > 0 || back.count(id) > 0; };
                    // (then the strongest weapon without an element by hand: the late bosses shrug one element or the other off. The page lists
                    // "nothing" first, then by attack)
                    const auto atk = [&](int id) { const uint8_t *r = battle_.ItemRecord(id); return r ? static_cast<int16_t>(r[0x38] | r[0x39] << 8) : 0; };
                    const auto by_hand = [&](int item, int slot, int part) {
                        if (AutoStory() < 10 || events_vm_.ItemCount(item) <= 0 || !btl::MenuIsEquip(*battle_.LiveState(), item, part, m, false)) return;
                        int at = 0;  // (the hand opens on the first piece)
                        for (int id = 1; id < 0x280; ++id)
                            at += id != item && owned(id) && (atk(id) > atk(item) || (atk(id) == atk(item) && id < item)) && btl::MenuIsEquip(*battle_.LiveState(), id, part, m, false);
                        for (int n = 0; n < slot; ++n) k.push_back(Key::Down);
                        k.push_back(Key::Confirm);
                        for (int n = 0; n < at; ++n) k.push_back(Key::Down);
                        k.push_back(Key::Confirm);
                        for (int n = 0; n < slot; ++n) k.push_back(Key::Up);
                    };
                    const int hand = btl::MenuIsEquip(*battle_.LiveState(), kUltima, 0, m, false) ? 0 : 1;  // (the left-handed: the other slot)
                    by_hand(kUltima, hand, hand);
                    static const char *const ring = std::getenv("FFD_AUTO_RING");
                    by_hand(ring ? std::atoi(ring) : kBangle + 1, 4, 4);  // (Auto-shell: what hits all of them at once is magic)
                    k.push_back(Key::R);
                }
            a.equip_due = false;
        } else if (a.chore == 5) {
            ++a.rows;
            for (int i = 0; i < 5; ++i) {
                const int m = events_vm_.PartySlot(i);
                if (m >= 0 && battle_.MemberWord(m, 0x134)) k.push_back(Key::Confirm), k.push_back(Key::Confirm);  // (the same place twice: the other row)
                if (m >= 0) k.push_back(Key::Down);
            }
        } else if (a.chore == 8) {
            ++a.job_tries;
            for (int i = 0; i < a.job_slot; ++i)
                if (events_vm_.PartySlot(i) >= 0) k.push_back(Key::Down);
            k.push_back(Key::Confirm), k.push_back(Key::Confirm);
            for (int i = 0; i < std::abs(a.job_right); ++i) k.push_back(a.job_right > 0 ? Key::Right : Key::Left);
            for (const Key x : {Key::Confirm, Key::Confirm, Key::Confirm, Key::Cancel, Key::Confirm}) k.push_back(x);
        } else if (a.chore == 7) {  // (the bag sorted: what the fights need stands together)
            ++a.sorted;
            k.push_back(Key::Down), k.push_back(Key::Down), k.push_back(Key::Confirm);
        } else if (a.chore == 6) {
            ++a.swaps;
            const int to = static_cast<int>(a.ticks % 4);
            for (const Key x : {Key::Right, Key::Confirm, Key::Left}) k.push_back(x);
            for (int i = 0; i < to; ++i) k.push_back(Key::Down);
            k.push_back(Key::Confirm);
        } else {
            const auto &inv = events_vm_.inventory();
            const auto &order = inv.order[static_cast<size_t>(inv.bag)];
            const int at = static_cast<int>(std::find(order.begin(), order.end(), a.chore == 2 ? kPhoenixDown : a.chore == 4 ? kRemedy : kMegalixir) - order.begin());
            k.push_back(Key::Confirm);
            for (int i = 0; i < at / 2; ++i) k.push_back(Key::Down);
            if (at % 2) k.push_back(Key::Right);
            k.push_back(Key::Confirm);
            for (int i = 0; a.chore != 3 && i < a.down; ++i)
                if (events_vm_.PartySlot(i) >= 0) k.push_back(Key::Down);
            k.push_back(Key::Confirm);
        }
        for (int i = 0; i < 8; ++i) k.push_back(Key::Cancel);
        a.chore_key = 0;
        std::printf("auto: tick %ld menu: %s\n", a.ticks, a.chore == 1 ? "Optimum for all" : a.chore == 2 ? "a Phoenix Down" : a.chore == 4 ? "a Remedy" : a.chore == 5 ? "to the front row" : a.chore == 6 ? "a bench member for a fighter" : a.chore == 7 ? "the bag sorted" : a.chore == 8 ? "a job change" : "a Megalixir");
    }
    s.Press(in, a.chore_key < a.chore_keys.size() ? a.chore_keys[a.chore_key++] : a.chore_at % 27 ? Key::Cancel : Key::Confirm, 2);
    if (a.chore_at > 4000) s.Finish("auto: menu stuck");
    return true;
}

}  // namespace ffd::game
