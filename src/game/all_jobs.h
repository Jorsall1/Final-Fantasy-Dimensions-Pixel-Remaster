// all_jobs.h -- the Cheat tab's "Characters Can Use All Jobs" (PHASE2.md T150, Milestone 212; the user's own ENHANCEMENT, beside the
// verified code, off by default and under FFD_ORIGINAL).
//
//   The side: a job record's +0x10 (1 Light, 2 Darkness, 3 both) against the member's +0x32 (Sol, Aigis, Dusk, Sarah 1; Nacht, Alba,
//   Diana, Glaive 2). The original tests it in four places: MenuClass::CreateJobList @ 0x3f907c (the Job page's list),
//   GameClass::CreateMemberMenuCommand @ 0x3e51ac (the Magic page's commands, a command record's +0x2a), IsJobAllMaster @ 0x3e3a6c
//   and check_jobAllMaster @ 0x402968 (the all-master notice / mark). With the option on, the first two see a main member's mask as 3
//   (both sides) for the length of their call (Widen) -- the verified functions are not edited and the member's +0x32 is back the
//   moment they return, so no save, battle or other code ever reads the widened mask. The all-master tests keep the member's own
//   side (the original's 15 jobs: Choices made, summary 212). Battle reads no side.
//   Switched off (or a save loaded with it off) while a main member wears an other-side job: that member becomes Jobless (job 1) through
//   the verified GameClass::ChangeJob(m, 1) -- the Job page's own change (the equipment into the bag, SetJobStatus) -- with a message.
//   Job levels, JP and abilities are per job in the record and stay.
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "game/member_ability.h"

namespace ffd::game::alljobs {

constexpr int32_t kJobless = 1;  // the job every member starts in (job record 1: side 3, no commands)

// A main member (+0xbc bit 0, the side 1 or 2).
bool MainMember(const uint8_t *member);
// A main member in a job only the other side has (the job record's side 1 or 2, not the member's).
bool OtherSide(const ability::GameState &g, const uint8_t *member);
// The roster indices of the members OtherSide finds. (FFD_T150_REF=1, tests: every main member in a job past Jobless -- the reference: an
// official job's change to Jobless through the same calls, for tools/check_t150.py's "what the original's own change writes".)
std::vector<int32_t> OtherSideMembers(const ability::GameState &g);

// While alive (and `on`): every main member's +0x32 = 3; restored when it ends.
class Widen {
public:
    Widen(ability::GameState &g, bool on);
    ~Widen();
    Widen(const Widen &) = delete;
    Widen &operator=(const Widen &) = delete;

private:
    ability::GameState *g_ = nullptr;
    std::array<int16_t, ability::kRosterSize> was_{};
};

// T157 (Milestone 218, the user's own request): the skills the story gives BY NAME (MAGIC_CONTROL to a member, not to the party) to the four
// heroes of one side, by the job whose command lists them. The lines, every scenario: Ranger 147 (3:1327:17), Dancer 127 (7:720:10) and
// 136 (12:812:4), Ninja 67..69 (9:900:9), Magus 47 and Endark 250 (10:1025:23), Seer 23 (10:809:10) and Barlight 240 (10:1150:9), Paladin 220 (8:1500:24). (T185: 240
// and 250 belong to the lists of the abilities Seer 71 / Magus 85, commands 20 / 21, learnt at job level 2. Of the same kind but no job's skill: Magic Missile 155; 11:100:9's Dispel is a line no path reaches; map 0's lines are the test map's.)
// T185: and the skills it gives to the PARTY in play (MAGIC_CONTROL flags 3: that party's own learnt list, GameClass+0x21494 per bag, which the
// other party's heroes do not see before PARTY_MERGE, 11:402:13): Dragoon 101 (1:1012:21, 2:1012:21, 2:1062:21, 3:1327:24), Bard 117
// (4:1015:12, 4:1015:21), Dark Knight 95 (5:813:18), Dancer 135 (Dance of Veils, 9:301:13). (Bard 126, 12:1000:24, comes after the merge: everyone has it.)
struct Starter {
    int32_t member, skill;
};
// What a main member in an other-side job still lacks: each of that job's skills above that a main member of the job's own side
// or any party has learnt (never earlier than the story gives it). `bags`: every party's learnt list (EventSystem::inventory().magic -- the
// menu's and battle's GameState only hold the list in use). FFD_T157_CANARY=nostarter: nothing (block t157 fails); =noparty: the parties'
// lists not asked; =early: without asking anyone.
using PartyMagic = std::array<std::array<uint8_t, 0x20>, 3>;
std::vector<Starter> MissingStarters(const ability::GameState &g, const PartyMagic &bags);
// "all jobs: member <m> learns <skill>" (<when>: job / story / load), the log line the checks read.
void LogStarter(const char *when, const Starter &s);

// FFD_T150_CANARY=<ignored|kept|art> (tests): the option ignored (no widening) / the other-side job kept when the option goes off /
// the recolours not picked (the official fallback drawn) -> block t150 must fail.
bool Canary(const char *what);
// FFD_T150_LOG=1 (tests): "t150: <when> <id> <the record's 0x4c4 bytes in hex>" (tools/check_t150.py's state diff).
void LogRecord(const char *when, int32_t id, const uint8_t *record);

}  // namespace ffd::game::alljobs
