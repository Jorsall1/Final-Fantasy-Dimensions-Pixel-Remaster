// all_jobs.cpp -- see all_jobs.h (PHASE2.md T150, Milestone 212).
//
// This software may be modified and distributed under the terms of the MIT license.
#include "game/all_jobs.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace ffd::game::alljobs {

// PARITY: ENHANCEMENT (T150) a main member: +0xbc bit 0 and the side 1 / 2
bool MainMember(const uint8_t *member) { return member && (member[0xbc] & 1) && (member[0x32] == 1 || member[0x32] == 2); }

// PARITY: ENHANCEMENT (T150) the member's job is the other side's only
bool OtherSide(const ability::GameState &g, const uint8_t *member) {
    if (!MainMember(member) || !g.t) return false;
    const size_t job = member[0x34];
    if (job >= static_cast<size_t>(g.t->job_count) || (job + 1) * 0x98 > g.t->jobs.size()) return false;
    const uint8_t side = g.t->jobs[job * 0x98 + 0x10];
    return (side == 1 || side == 2) && !(side & member[0x32]);
}

// PARITY: ENHANCEMENT (T150) the members OtherSide finds, by roster index
std::vector<int32_t> OtherSideMembers(const ability::GameState &g) {
    static const bool ref = [] { const char *e = std::getenv("FFD_T150_REF"); return e && *e == '1'; }();  // PARITY: ENHANCEMENT test switch
    std::vector<int32_t> out;
    for (int32_t k = 0; k < ability::kRosterSize; ++k) {
        const uint8_t *m = g.roster[static_cast<size_t>(k)].data();
        if (ref ? MainMember(m) && m[0x34] > kJobless : OtherSide(g, m)) out.push_back(k);
    }
    return out;
}

// PARITY: ENHANCEMENT (T157, T185) the story's skills a recoloured job still lacks (the member's learnt bits +0x5c..)
std::vector<Starter> MissingStarters(const ability::GameState &g, const PartyMagic &bags) {
    struct Named {
        uint8_t job, skill;
    };
    static constexpr Named kNamed[] = {{9, 101},  {10, 147}, {11, 117}, {12, 95}, {14, 127}, {14, 135}, {14, 136},
                                       {15, 220}, {16, 67},  {16, 68},  {16, 69}, {17, 23},  {17, 240}, {18, 47},  {18, 250}};
    static const std::string canary = [] { const char *e = std::getenv("FFD_T157_CANARY"); return std::string(e ? e : ""); }();
    std::vector<Starter> out;
    if (canary == "nostarter") return out;
    const auto knows = [](const uint8_t *m, uint8_t skill) { return (m[0x5c + (skill >> 3)] >> (skill & 7) & 1) != 0; };
    for (const Named &n : kNamed) {
        if ((static_cast<size_t>(n.job) + 1) * 0x98 > (g.t ? g.t->jobs.size() : 0)) continue;
        const uint8_t side = g.t->jobs[static_cast<size_t>(n.job) * 0x98 + 0x10];
        const bool party = std::any_of(bags.begin(), bags.end(), [&](const auto &b) { return (b[n.skill >> 3] >> (n.skill & 7) & 1) != 0; });
        const bool given = canary == "early" || (party && canary != "noparty") || std::any_of(g.roster.begin(), g.roster.end(), [&](const ability::MemberImage &m) {
            return MainMember(m.data()) && m[0x32] == side && knows(m.data(), n.skill);
        });
        if (!given) continue;
        for (int32_t k = 0; k < ability::kRosterSize; ++k) {
            const uint8_t *m = g.roster[static_cast<size_t>(k)].data();
            if (OtherSide(g, m) && m[0x34] == n.job && !knows(m, n.skill)) out.push_back({k, n.skill});
        }
    }
    return out;
}

// PARITY: ENHANCEMENT (T157) log line
void LogStarter(const char *when, const Starter &s) {
    std::printf("all jobs: member %d learns %d (%s)\n", static_cast<int>(s.member), static_cast<int>(s.skill), when);
}

// PARITY: ENHANCEMENT (T150) the main members' side mask 3 for one verified call (CreateJobList / CreateMemberMenuCommand)
Widen::Widen(ability::GameState &g, bool on) {
    was_.fill(-1);
    if (!on || Canary("ignored")) return;
    g_ = &g;
    for (size_t k = 0; k < g.roster.size(); ++k) {
        uint8_t *m = g.roster[k].data();
        if (!MainMember(m)) continue;
        was_[k] = m[0x32];
        m[0x32] = 3;
    }
}

// PARITY: ENHANCEMENT (T150) the members' own masks back
Widen::~Widen() {
    if (!g_) return;
    for (size_t k = 0; k < g_->roster.size(); ++k)
        if (was_[k] >= 0) g_->roster[k][0x32] = static_cast<uint8_t>(was_[k]);
}

// PARITY: ENHANCEMENT test log
void LogRecord(const char *when, int32_t id, const uint8_t *record) {
    static const bool on = [] { const char *e = std::getenv("FFD_T150_LOG"); return e && *e == '1'; }();
    if (!on) return;
    std::string hex;
    static const char kHex[] = "0123456789abcdef";
    for (size_t i = 0; i < ability::kMemberSize; ++i) hex += kHex[record[i] >> 4], hex += kHex[record[i] & 15];
    std::printf("t150: %s %d %s\n", when, id, hex.c_str());
}

// PARITY: ENHANCEMENT test canary switch
bool Canary(const char *what) {
    const char *c = std::getenv("FFD_T150_CANARY");
    return c && std::strcmp(c, what) == 0;
}

}  // namespace ffd::game::alljobs
