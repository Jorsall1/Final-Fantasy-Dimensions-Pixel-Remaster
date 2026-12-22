// battle_sweep.cpp -- whole battles from a plan file, without drawing, for tools/parity/battle_sweep.py (CLAUDE.md (16)): every
// battle is traced step by step (FFD_BTL_TRACE's format) and emu_ticks.py runs the same battle on the original.
//
// PARITY-FILE: ENHANCEMENT test driver. It never decides anything in the battle: between two BattleScene steps it writes words
// the trace records (X lines: the original gets the same words at the same step), and the battle's own auto mode
// (VERIFIED btl::SetAutoModeCommand) turns a member's remembered command (MEMBER_STATUS +0x494..) into its action.
//
// The plan (FFD_BTL_SWEEP=<file>, with --scene field --chapter <c> --battle <any>), one battle per block:
//   battle <scenario> <formation> <random seed> <most steps> <trace file>
//   enc <i> <v>                      ENCOUNT's word i (Encount::w: 1 / 2 background, 4 flags, 9 surprise)
//   party <5 members>                (-1: an empty slot)
//   member <m> <level> <job> <job level> <row>
//   slots <m> <6 abilities>          (-1: as it is)
//   equip <m> <5 items>              (-1: as it is)
//   cmds <slot> <command>...         the member's command list (MEMBER_STATUS +0x412 / +0x414)
//   job <slot> <command> <type> <n> {<id> <target kind> <target> <all> <in hand>} x max(n, 1)    the next command of the slot
//   php <hp>                         the party's HP / MP are kept up (max = hp)
//   ehp <step> <permille>            the monsters' HP cut to at most this share of their maximum
//   floor <from> <to step> <permille>   between them no monster's HP stays under this share (a kill in one blow still kills)
//                                    (a job's spell over 255, a monster's own: spell 1 is remembered, the real one written once it is chosen)
//   poke <step> <slot> <offset> <hex>   bytes of an actor's BTLACT
//   jobcap <m> <n>                   the highest level the member's job can reach (a job level up: PHASE2.md P8)
//   mword <m> <offset> <value>       a 16-bit word of the member's record (Milestone 216: the job's JP, +0xec + 2 x job)
//   status <from> <to> <slot> <mask, hex>   the actor's status bits (BTLACT +0xb4) held between the steps, then taken off (Milestone 216, T153
//                                    (d)); mini / toad (0x30) with +0xbc's "looks changed" bit; the art log is marked "status <mask>"
//   down <step> <slot>               from this step the slot's HP is not kept up and is 1 at that step: the next hit is its KO
//   confirm <n>                      Confirm is pressed every n ticks (the lines of the victory wait for it)
//   end
//
// This software may be modified and distributed under the terms of the MIT license.

#include "game/battle_core.h"
#include "game/battle_system.h"
#include "game/game_rand.h"
#include "game/imode_battle.h"
#include "game/text_room.h"
#include "render/gles1_renderer.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <utility>

namespace ffd::game {

namespace {

struct Job {
    int cmd = 0, type = 0, n = 0;
    struct One {
        int id = -1, kind = 4, target = -1, all = 0, hand = 0;
    };
    std::vector<One> one;
};
struct Plan {
    int scenario = 0, formation = 0, steps = 0;
    uint32_t seed = 1;
    std::string trace;
    std::vector<std::array<int, 2>> enc;
    std::array<int, 5> party{{0, -1, -1, -1, -1}};
    std::vector<std::array<int, 5>> member;
    std::vector<std::array<int, 2>> jobcap;
    std::vector<std::array<int, 3>> mword;
    std::vector<std::array<int, 7>> slots;
    std::vector<std::array<int, 6>> equip;
    std::array<std::vector<int>, 5> cmds;
    std::array<std::vector<Job>, 5> jobs;
    struct Poke {
        int step, slot, off;
        std::vector<uint8_t> bytes;
    };
    std::vector<Poke> pokes;
    struct Status {
        int from, to, slot;
        uint32_t mask;
    };
    std::vector<Status> status;
    std::array<int, 5> down{{-1, -1, -1, -1, -1}};
    int php = 0, confirm = 0;
    std::vector<std::array<int, 2>> ehp;
    std::vector<std::array<int, 3>> floors;
};

template <size_t N>
std::array<int, N> Ints(std::istringstream &in) {
    std::array<int, N> a{};
    for (int &v : a) in >> v;
    return a;
}

std::vector<Plan> ReadPlans(const char *path) {
    std::vector<Plan> out;
    std::ifstream f(path);
    Plan p;
    for (std::string line; std::getline(f, line);) {
        std::istringstream in(line);
        std::string k;
        if (!(in >> k)) continue;
        if (k == "battle") {
            p = Plan{};
            in >> p.scenario >> p.formation >> p.seed >> p.steps >> p.trace;
        } else if (k == "enc") {
            p.enc.push_back(Ints<2>(in));
        } else if (k == "party") {
            p.party = Ints<5>(in);
        } else if (k == "member") {
            p.member.push_back(Ints<5>(in));
        } else if (k == "jobcap") {
            p.jobcap.push_back(Ints<2>(in));
        } else if (k == "mword") {
            p.mword.push_back(Ints<3>(in));
        } else if (k == "slots") {
            p.slots.push_back(Ints<7>(in));
        } else if (k == "equip") {
            p.equip.push_back(Ints<6>(in));
        } else if (k == "cmds") {
            size_t s = 0;
            in >> s;
            for (int c = 0; s < 5 && in >> c;) p.cmds[s].push_back(c);
        } else if (k == "job") {
            size_t s = 0;
            Job j;
            in >> s >> j.cmd >> j.type >> j.n;
            for (Job::One o; in >> o.id >> o.kind >> o.target >> o.all >> o.hand;) j.one.push_back(o);
            if (s < 5) p.jobs[s].push_back(j);
        } else if (k == "poke") {
            Plan::Poke q{};
            std::string hex;
            in >> q.step >> q.slot >> std::setbase(0) >> q.off >> hex;
            for (size_t i = 0; i + 1 < hex.size(); i += 2)
                q.bytes.push_back(static_cast<uint8_t>(std::stoi(hex.substr(i, 2), nullptr, 16)));
            p.pokes.push_back(q);
        } else if (k == "status") {
            Plan::Status q{};
            in >> q.from >> q.to >> q.slot >> std::hex >> q.mask;
            p.status.push_back(q);
        } else if (k == "down") {
            const auto q = Ints<2>(in);
            if (q[1] >= 0 && q[1] < 5) p.down[static_cast<size_t>(q[1])] = q[0];
        } else if (k == "php") {
            in >> p.php;
        } else if (k == "confirm") {
            in >> p.confirm;
        } else if (k == "ehp") {
            p.ehp.push_back(Ints<2>(in));
        } else if (k == "floor") {
            p.floors.push_back(Ints<3>(in));
        } else if (k == "end") {
            out.push_back(p);
        } else {
            std::printf("sweep: unknown plan line: %s\n", line.c_str());
        }
    }
    return out;
}

void Put16(uint8_t *p, int v) {
    p[0] = static_cast<uint8_t>(v);
    p[1] = static_cast<uint8_t>(static_cast<unsigned>(v) >> 8);
}

}  // namespace

// The words written before a step: into the live image and the trace's X line (only when they change something).
struct BattleSweep {
    btl::Battle &bt;
    ability::GameState &g;
    const Plan &p;
    std::FILE *f = nullptr;
    int step = 0;
    std::array<size_t, 5> at{};     // the next job per slot
    std::array<bool, 5> busy{};     // the slot's command is chosen (until its action ends)

    void Hex(const char *tag, size_t off, const uint8_t *v, size_t n) {
        if (!f) return;
        std::fprintf(f, "X %d %s %#zx ", step, tag, off);
        for (size_t i = 0; i < n; ++i) std::fprintf(f, "%02x", v[i]);
        std::fprintf(f, "\n");
    }
    void Act(int k, size_t off, const uint8_t *v, size_t n) {
        uint8_t *a = bt.Act(k) + off;
        if (off + n > btl::kActSize || !std::memcmp(a, v, n)) return;
        std::memcpy(a, v, n);
        Hex("B", 0x1a8 + static_cast<size_t>(k) * btl::kActSize + off, v, n);
    }
    void Act32(int k, size_t off, int32_t v) {
        uint8_t w[4];
        ability::W32Le(w, static_cast<uint32_t>(v));
        Act(k, off, w, 4);
    }
    void Member(int m, size_t off, const uint8_t *v, size_t n) {
        uint8_t *r = &g.roster[static_cast<size_t>(m)][off];
        if (!std::memcmp(r, v, n)) return;
        std::memcpy(r, v, n);
        Hex("G", 0x1a180 + static_cast<size_t>(m) * ability::kMemberSize + off, v, n);
    }
    void Before() {
        for (int k = 0; k < btl::kPartySlots; ++k) {
            const uint8_t *a = bt.Act(k);
            if (!a[0] || ability::S32(a + 0x14) != 0) continue;
            const size_t s = static_cast<size_t>(k);
            const int m = ability::S32(a + 0x10);
            if (m < 0 || m >= ability::kRosterSize) continue;
            if (p.down[s] >= 0 && step >= p.down[s]) {
                if (step == p.down[s] && ability::S32(a + 0x30) > 1) Act32(k, 0x30, 1), iart::ArtLogMark("status down");
            } else if (p.php > 0 && ability::S32(a + 0x30) > 0) {
                Act32(k, 0x2c, p.php);
                if (ability::S32(a + 0x30) < p.php * 2 / 3) Act32(k, 0x30, p.php);
                if (ability::S32(a + 0x38) < 500) Act32(k, 0x34, 999), Act32(k, 0x38, 999);
            }
            std::array<uint8_t, 32> all;
            all.fill(0xff);
            if (!p.cmds[s].empty()) {
                Member(m, 0x2b4, all.data(), all.size());  // every spell castable (IsUseMagic's bits)
                std::array<uint8_t, 34> c{};
                Put16(&c[0], static_cast<int>(std::min<size_t>(p.cmds[s].size(), 16)));
                for (size_t i = 0; i < 16 && i < p.cmds[s].size(); ++i) Put16(&c[2 + 2 * i], p.cmds[s][i]);
                Member(m, 0x412, c.data(), 2 + 2 * std::min<size_t>(p.cmds[s].size(), 16));
            }
            const bool chosen = (ability::S32(a + 0xbc) & 0x300000) != 0;
            if (chosen && !busy[s] && at[s] < p.jobs[s].size()) {
                const Job &j = p.jobs[s][at[s]++];
                std::printf("sweep: step %d slot %d command %d (wanted %d, %d)%s\n", step, k, ability::S32(a + 0x474), j.cmd,
                            j.one.empty() ? -1 : j.one[0].id, ability::S32(a + 0x474) == j.cmd ? "" : " REFUSED");
                for (size_t i = 0; i < j.one.size() && i < 4; ++i)
                    if (j.type == 1 && j.one[i].id > 255 && ability::S32(a + 0x474) == j.cmd) Act32(k, 0x47c + 4 * i, j.one[i].id);
            }
            busy[s] = chosen;
            if (at[s] < p.jobs[s].size()) {  // the remembered command (EndBattleMenu's words)
                const Job &j = p.jobs[s][at[s]];
                std::array<uint8_t, 0x30> w;
                w.fill(0xff);
                Put16(&w[0], j.cmd);
                std::memcpy(&w[2], &g.roster[static_cast<size_t>(m)][0x496], 2);
                ability::W32Le(&w[4], static_cast<uint32_t>(j.type));
                ability::W32Le(&w[8], static_cast<uint32_t>(std::max<size_t>(j.one.size(), 1)));
                for (size_t i = 0; i < 4; ++i) {
                    const Job::One o = i < j.one.size() ? j.one[i] : Job::One{};
                    Put16(&w[0xc + 2 * i], j.type == 1 && o.id > 255 ? 1 : o.id);
                    w[0x14 + i] = static_cast<uint8_t>(o.hand);
                    Put16(&w[0x18 + 2 * i], o.kind);
                    Put16(&w[0x20 + 2 * i], o.target);
                    Put16(&w[0x28 + 2 * i], o.all);
                }
                Member(m, 0x494, w.data(), w.size());
            }
        }
        for (int k = btl::kPartySlots; k < btl::kActors; ++k) {
            const uint8_t *a = bt.Act(k);
            const int32_t hp = ability::S32(a + 0x30);
            const int64_t mx = ability::S32(a + 0x2c);
            if (!a[0] || ability::S32(a + 0x14) != 1 || hp <= 0) continue;
            for (const auto &fl : p.floors) {
                const int32_t low = static_cast<int32_t>(mx * fl[2] / 1000);
                if (step >= fl[0] && step < fl[1] && hp < low) Act32(k, 0x30, low);
            }
            for (const auto &e : p.ehp) {
                const int32_t cut = std::max<int32_t>(1, static_cast<int32_t>(mx * e[1] / 1000));
                if (e[0] == step && hp > cut) Act32(k, 0x30, cut);
            }
        }
        for (const Plan::Status &q : p.status) {
            if (q.slot < 0 || q.slot >= btl::kPartySlots || step < q.from || step > q.to || !bt.Act(q.slot)[0]) continue;
            const uint8_t *a = bt.Act(q.slot);
            const uint32_t was = static_cast<uint32_t>(ability::S32(a + 0xb4)), now = step < q.to ? was | q.mask : was & ~q.mask;
            if (step == q.from || step == q.to) {
                char name[32];
                std::snprintf(name, sizeof name, "status %x", step < q.to ? q.mask : 0u);
                iart::ArtLogMark(name);
            }
            if (was == now) continue;
            Act32(q.slot, 0xb4, static_cast<int32_t>(now));
            if (q.mask & 0x30) Act32(q.slot, 0xbc, ability::S32(a + 0xbc) | 0x4000);
        }
        for (const Plan::Poke &q : p.pokes)
            if (q.step == step && q.slot >= 0 && q.slot < btl::kActors)
                Act(q.slot, static_cast<size_t>(q.off), q.bytes.data(), q.bytes.size());
        for (int i = 1; i < ability::kMaxItems; ++i)  // the bag never runs out
            if (int32_t &n = g.item_count[static_cast<size_t>(i)]; !p.cmds[0].empty() && n < 20) {
                n = 50;
                uint8_t w[4];
                ability::W32Le(w, 50);
                Hex("I", static_cast<size_t>(i) * 4, w, 4);
            }
    }
};

void BattleSystem::RunSweep(GameCore &game, const char *path, const std::vector<uint8_t> &form) {
    const auto roster = live_g_->roster;
    for (const Plan &p : ReadPlans(path)) {
        live_g_->roster = roster;
        BattleSetup setup;
        setup.scenario = p.scenario;
        setup.party = p.party;
        setup.enc.w[0] = p.formation;
        setup.enc.w[1] = 1;
        fieldload::LoadFormation(setup.enc, form.data(), p.scenario, p.formation, 5);
        for (const auto &e : p.enc)
            if (e[0] >= 0 && e[0] < 10) setup.enc.w[static_cast<size_t>(e[0])] = e[1];
        for (const auto &m : p.member) {
            ability::MemberImage &r = Record(m[0]);
            r[0x114] = static_cast<uint8_t>(m[1] - 1);
            ability::W32Le(&r[0x38], static_cast<uint32_t>(levels_.Get(m[1]).exp));  // (SetJobStatus takes the level from the EXP)
            r[0x34] = static_cast<uint8_t>(m[2]);
            r[0xc4 + static_cast<size_t>(m[2])] = r[0xd8 + static_cast<size_t>(m[2])] = static_cast<uint8_t>(m[3]);
            ability::W32Le(&r[0x134], static_cast<uint32_t>(m[4]));
            std::memset(&r[0x5c], 0xff, 0x30);  // every spell / ability learned
        }
        for (const auto &c : p.jobcap) {
            ability::MemberImage &r = Record(c[0]);
            r[0xd8 + static_cast<size_t>(r[0x34])] = static_cast<uint8_t>(c[1]);
        }
        for (const auto &w : p.mword)
            if (w[1] >= 0 && static_cast<size_t>(w[1]) + 2 <= ability::kMemberSize) Put16(&Record(w[0])[static_cast<size_t>(w[1])], w[2]);
        for (const auto &s : p.slots) {
            Put16(&Record(s[0])[0x302], 6);
            for (size_t i = 0; i < 6; ++i)
                if (s[i + 1] >= 0) Put16(&Record(s[0])[0x304 + 2 * i], s[i + 1]);
        }
        for (const auto &e : p.equip)
            for (size_t i = 0; i < 5; ++i)
                if (e[i + 1] >= 0) Put16(&Record(e[0])[0x4e + 2 * i], e[i + 1]);
        for (const int m : p.party) {
            if (m < 0) continue;
            RecalcStats(m);
            SetMemberWord(m, 0x118, MemberWord(m, 0x1f0));
            SetMemberWord(m, 0x11c, MemberWord(m, 0x1f4));
        }
        SeedGameRand(p.seed);
        sweep_trace_ = p.trace;
        std::string why;
        std::printf("sweep: battle %d/%d\n", p.scenario, p.formation);
        iart::ArtLogMark("battle " + std::to_string(p.scenario) + "/" + std::to_string(p.formation) + " seed " + std::to_string(p.seed));
        if (!Start(game, setup, &why)) {
            std::printf("sweep: battle %d/%d does not start: %s\n", p.scenario, p.formation, why.c_str());
            sweep_trace_.clear();
            continue;
        }
        BattleSweep s{*btl_, *btl_g_, p};
        sweep_step_ = [&s](std::FILE *f, int n) {
            s.f = f;
            s.step = n;
            s.Before();
            return 1;  // (the auto button)
        };
        int n = 0;
        bool on = true;
        // FFD_SWEEP_DRAW=1 | <folder>: each tick drawn as the game draws it, at 640 x 384 (tools/imode_art/weapon_battles.py: the
        // draw-state check and FFD_ART_LOG see it); a folder gets a picture of every third tick with a
        // weapon or an effect in it.
        static const char *const draw = std::getenv("FFD_SWEEP_DRAW");
        long seen = 0;
        const long weapons0 = iart::WeaponDraws();  // (Milestone 214, T150 WEAPONS: the battle's own weapon draws, on its "over" line)
        while (on && s.step + 1 < p.steps) {
            sweep_confirm_ = p.confirm > 0 && n % p.confirm == p.confirm - 1;
            on = TickLive(game), ++n;
            sweep_confirm_ = false;
            if (n == 1 && sweep_probe_) sweep_probe_();
            if (!draw || !on) continue;
            game.BeginView(640, 384);
            Draw(game, 1.f);
            textroom::EndFrame(static_cast<uint64_t>(n));  // (M194, T122: one text-room frame per drawn tick -- the windows of many ticks piled up)
            const long now = iart::Drawn().weapons + iart::Drawn().small + iart::Drawn().effects;
            const bool art = std::exchange(seen, now) != now;
            if (draw[0] != '/' || n % 3 != 0) continue;
            const std::string name = "/" + std::to_string(p.scenario) + "_" + std::to_string(p.formation) + "_" + std::to_string(p.seed) + "_" +
                                     std::to_string(n) + ".png";
            // (FFD_SWEEP_LIKE=<folder>: the same pictures as another run's, for --android-art)
            static const char *const like = std::getenv("FFD_SWEEP_LIKE");
            if (like ? static_cast<bool>(std::ifstream(like + name)) : art || (p.confirm > 0 && btl_->b[0x7c6c])) render::WriteScreenshot(draw + name, 640, 384, &why);
        }
        if (on) FinishLive();
        sweep_step_ = nullptr;
        sweep_trace_.clear();
        std::printf("sweep: battle %d/%d over: %d ticks, %d steps, %s, %ld weapon draws\n", p.scenario, p.formation, n, s.step,
                    on ? "cut" : "ended", iart::WeaponDraws() - weapons0);
        std::fflush(stdout);
    }
    live_g_->roster = roster;
}

void BattleSystem::WeakenEnemies(int hp, int party_hp) {
    sweep_step_ = nullptr;
    if (hp <= 0) return;
    sweep_step_ = [this, hp, party_hp](std::FILE *f, int n) {
        const auto put = [&](int k, size_t off, int32_t v) {
            uint8_t *a = btl_->Act(k) + off;
            if (ability::S32(a) == v) return;
            ability::W32Le(a, static_cast<uint32_t>(v));
            if (f)
                std::fprintf(f, "X %d B %#zx %02x%02x%02x%02x\n", n, 0x1a8 + static_cast<size_t>(k) * btl::kActSize + off, a[0], a[1], a[2], a[3]);
        };
        for (int k = 0; k < btl::kActors; ++k) {
            const uint8_t *a = btl_->Act(k);
            const int32_t now = ability::S32(a + 0x30);
            if (!a[0] || now <= 0) continue;
            if (k < btl::kPartySlots) {
                if (party_hp > 0 && ability::S32(a + 0x14) == 0) {  // (the party holds out)
                    put(k, 0x2c, party_hp);
                    if (now < party_hp / 4 * 3) put(k, 0x30, party_hp);
                }
            } else if (ability::S32(a + 0x14) == 1 && now > hp) {
                // With a party that holds out: a quarter less every 80 steps, so that each phase's script runs. Else at once, from step 40 on.
                if (party_hp <= 0 ? n >= 40 : n % 80 == 79) put(k, 0x30, party_hp <= 0 ? hp : std::max(hp, now / 4 * 3));
            }
        }
        return 0;  // (the auto button stays up)
    };
}

}  // namespace ffd::game
