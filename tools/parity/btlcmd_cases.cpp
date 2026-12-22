// btlcmd_cases.cpp -- the C++ side of tools/parity/emu_btlcmd.py: runs the
// port's game/battle_core.cpp on cases the emulator also runs.
//
//   btlcmd_cases <boot_data.dat> <cases.bin> <out.bin>
//   Each case (little endian):
//     s32 op, a1, a2, bag; s32 rates[3]; s32 money[3]; u8 party_ability[3][16];
//     u8 select_list[0x204]; u64 battle_base, roster_base;
//     s32 n_rand, u32 rand[n_rand]; s32 n_members, {s32 index, u8 member[0x4c4]} x n;
//     u8 act[0x840]; u8 battle[0x8bd0]
//   op 1 SetBtlPlayerAbility(act)   2 IsAtkRangeBack(act)   3 CheckCounter()
//      4 AddEnemyDropData(battle actor a1)   5 AddDropItem(a1)
//      6 AddDropExp / Gil / AP (a1 = 0 / 1 / 2, a2 = value)   7 InitDropData
//      8 BattleScaduleWin reward step (state 1)
//   Output per case: s32 ret, s32 rand_used, s32 n_actions, {s32 actor, s32 action, s32 flag} x 4,
//     s32 money[3], u8 select_list[0x204], u8 act[0x840], u8 battle[0x8bd0].
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "game/battle_core.h"
#include "game/member_ability.h"

namespace ab = ffd::game::ability;
namespace btl = ffd::game::btl;

namespace {

bool ReadFile(const char *path, std::vector<uint8_t> *out) {
    std::FILE *f = std::fopen(path, "rb");
    if (!f) return false;
    out->clear();
    uint8_t buf[65536];
    for (size_t n; (n = std::fread(buf, 1, sizeof buf, f)) > 0;) out->insert(out->end(), buf, buf + n);
    std::fclose(f);
    return true;
}

struct Reader {
    const std::vector<uint8_t> &b;
    size_t p = 0;
    bool ok(size_t n) const { return p + n <= b.size(); }
    int32_t I32() {
        int32_t v = 0;
        if (ok(4)) std::memcpy(&v, &b[p], 4);
        p += 4;
        return v;
    }
    uint64_t U64() {
        uint64_t v = 0;
        if (ok(8)) std::memcpy(&v, &b[p], 8);
        p += 8;
        return v;
    }
    void Bytes(void *dst, size_t n) {
        if (ok(n)) std::memcpy(dst, &b[p], n);
        p += n;
    }
};

struct CaseHooks : btl::Hooks {
    std::vector<uint32_t> rolls;
    size_t used = 0;
    uint64_t roster_base = 0, battle_base = 0;
    ab::GameState *g = nullptr;
    struct Act {
        int32_t actor, action, flag;
    };
    std::vector<Act> actions;
    int Rand(int n) override {
        const uint32_t r = used < rolls.size() ? rolls[used] : 0;
        ++used;
        return n > 0 ? static_cast<int>(r % static_cast<uint32_t>(n)) : 0;
    }
    const ab::MemberImage *Member(uint64_t ptr) override {
        if (ptr < roster_base) return nullptr;
        const uint64_t d = ptr - roster_base;
        if (d % ab::kMemberSize || d / ab::kMemberSize >= static_cast<uint64_t>(ab::kRosterSize)) return nullptr;
        return &g->roster[static_cast<size_t>(d / ab::kMemberSize)];
    }
    void SetStartAction(int actor, int action, bool flag) override { actions.push_back({actor, action, flag ? 1 : 0}); }
    std::string SystemMessage(int id) override { return id == 0x13a ? "Counter" : "?"; }
};

}  // namespace

int main(int argc, char **argv) {
    if (argc < 4) {
        std::fprintf(stderr, "usage: btlcmd_cases boot_data.dat cases.bin out.bin\n");
        return 2;
    }
    std::vector<uint8_t> boot, in;
    const bool monsters = !std::strcmp(argv[1], "--monsters");  // --monsters boot out: the raw monster table
    if (!ReadFile(argv[monsters ? 2 : 1], &boot)) return 2;
    auto t = std::make_unique<ab::Tables>();
    std::string err;
    if (!t->Parse(boot, &err)) {
        std::fprintf(stderr, "parse: %s\n", err.c_str());
        return 3;
    }
    if (monsters) {
        std::FILE *f = std::fopen(argv[3], "wb");
        if (!f) return 2;
        std::fwrite(t->monsters.data(), 1, t->monsters.size(), f);
        std::fclose(f);
        return 0;
    }
    if (!ReadFile(argv[2], &in)) return 2;
    std::FILE *out = std::fopen(argv[3], "wb");
    if (!out) return 2;
    Reader r{in};
    auto g = std::make_unique<ab::GameState>();
    g->t = t.get();
    auto bt = std::make_unique<btl::Battle>();
    std::vector<uint8_t> act(btl::kActSize);
    int cases = 0;
    while (r.ok(4)) {
        const int op = r.I32(), a1 = r.I32(), a2 = r.I32();
        g->bag = r.I32();
        for (auto &v : g->drop_rate) v = r.I32();
        for (auto &v : g->money) v = r.I32();
        for (auto &pa : g->party_ability) r.Bytes(pa.data(), pa.size());
        r.Bytes(g->select_list.data(), g->select_list.size());
        CaseHooks h;
        h.g = g.get();
        h.battle_base = r.U64();
        h.roster_base = r.U64();
        const int nr = r.I32();
        for (int i = 0; i < nr; ++i) h.rolls.push_back(static_cast<uint32_t>(r.I32()));
        for (auto &m : g->roster) m.fill(0);
        const int nm = r.I32();
        for (int i = 0; i < nm; ++i) {
            const int idx = r.I32();
            ab::MemberImage m{};
            r.Bytes(m.data(), m.size());
            if (idx >= 0 && idx < ab::kRosterSize) g->roster[static_cast<size_t>(idx)] = m;
        }
        r.Bytes(act.data(), act.size());
        r.Bytes(bt->b.data(), bt->b.size());
        if (!r.ok(0)) break;
        bt->base = h.battle_base;
        bt->g = g.get();
        bt->h = &h;
        int32_t ret = 0;
        switch (op) {
            case 1: btl::SetBtlPlayerAbility(*g, h, act.data()); break;
            case 2: ret = btl::IsAtkRangeBack(*g, h, act.data()) ? 1 : 0; break;
            case 3: ret = btl::CheckCounter(*bt) ? 1 : 0; break;
            case 4: btl::AddEnemyDropData(*bt, bt->Act(a1)); break;
            case 5: btl::AddDropItem(*bt, a1); break;
            case 6:
                if (a1 == 0) btl::AddDropExp(*bt, a2);
                else if (a1 == 1) btl::AddDropGil(*bt, a2);
                else btl::AddDropAP(*bt, a2);
                break;
            case 7: btl::InitDropData(*bt); break;
            case 8: btl::WinRewardStep(*bt); break;
            default: return 4;
        }
        const int32_t used = static_cast<int32_t>(h.used), na = static_cast<int32_t>(h.actions.size());
        std::fwrite(&ret, 4, 1, out);
        std::fwrite(&used, 4, 1, out);
        std::fwrite(&na, 4, 1, out);
        for (size_t i = 0; i < 4; ++i) {
            const CaseHooks::Act a = i < h.actions.size() ? h.actions[i] : CaseHooks::Act{-1, -1, -1};
            std::fwrite(&a, 4, 3, out);
        }
        std::fwrite(g->money.data(), 4, 3, out);
        std::fwrite(g->select_list.data(), 1, g->select_list.size(), out);
        std::fwrite(act.data(), 1, act.size(), out);
        std::fwrite(bt->b.data(), 1, bt->b.size(), out);
        ++cases;
    }
    std::fclose(out);
    std::printf("btlcmd_cases: %d cases\n", cases);
    return r.p == in.size() ? 0 : 5;
}
