// bsc_cases.cpp -- the C++ side of tools/parity/emu_bsc.py: runs the port's battle-script helpers
// (game/battle_script.cpp, Milestone 60) on cases the emulator also runs.
//
//   bsc_cases [--canary] <boot_data.dat> <bsc.dat> <cases.bin> <out.bin>
//   cases.bin (little endian): header u64 battle_base, roster_base, bsc_addr; u8 roster[24][0x4c4];
//   then per case: s32 op, a1, a2, a3, a4, party_slots, bag, money[3], flag_ret, rand_val;
//     s32 counts[0x280], order[0x280]; u8 battle[0x8bd0]
//   Output per case: u64 ret, s32 n_calls, s32 calls[24], u8 battle[0x8bd0], s32 counts[0x280],
//     s32 order[0x280], s32 money[3].
//   Calls: 1 n GameClass::Rand (answers rand_val % n), 2 kind idx FieldClass::IsFlagEnabled (answers
//     flag_ret), 3 kind idx v FieldClass::SetFlag, 4 actor SetChrWaitAnim, 5 actor SetPlayerBasePos,
//     6 BufferControl::Load (answers a1 & 1).
//   --canary: a deliberately broken port (StartBattleScript's id ^ 1, SetParamValue's value + 1).
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "game/battle_core.h"
#include "game/battle_script.h"
#include "game/member_ability.h"

namespace ab = ffd::game::ability;
namespace btl = ffd::game::btl;

namespace {

constexpr int kCalls = 24;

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
    uint64_t roster_base = 0;
    int32_t flag_ret = 0, rand_val = 0, load = 0;
    ab::GameState *g = nullptr;
    btl::Battle *bt = nullptr;
    std::vector<int32_t> calls;
    void Call(std::initializer_list<int32_t> v) { calls.insert(calls.end(), v.begin(), v.end()); }
    int Rand(int n) override {
        Call({1, n});
        return n > 0 ? rand_val % n : 0;
    }
    const ab::MemberImage *Member(uint64_t ptr) override {
        if (ptr < roster_base) return nullptr;
        const uint64_t d = ptr - roster_base;
        if (d % ab::kMemberSize || d / ab::kMemberSize >= static_cast<uint64_t>(ab::kRosterSize)) return nullptr;
        return &g->roster[static_cast<size_t>(d / ab::kMemberSize)];
    }
    std::string SystemMessage(int id) override { return "S" + std::to_string(id); }
    bool FieldFlag(int kind, int32_t idx) override {
        Call({2, kind, idx});
        return flag_ret != 0;
    }
    void SetFieldFlag(int kind, int32_t idx, bool v) override { Call({3, kind, idx, v ? 1 : 0}); }
    bool ScriptCalleeOverride(int which, uint8_t *act) override {
        Call({4 + which, static_cast<int32_t>((act - bt->Act(0)) / static_cast<ptrdiff_t>(btl::kActSize))});
        return true;
    }
    bool ScriptBufferLoad() override {
        Call({6});
        return load != 0;
    }
};

}  // namespace

int main(int argc, char **argv) {
    int ai = 1;
    const bool canary = argc > 1 && std::strcmp(argv[1], "--canary") == 0;
    if (canary) ++ai;
    if (argc - ai < 4) {
        std::fprintf(stderr, "usage: bsc_cases [--canary] boot_data.dat bsc.dat cases.bin out.bin\n");
        return 2;
    }
    std::vector<uint8_t> boot, bsc, in;
    if (!ReadFile(argv[ai], &boot) || !ReadFile(argv[ai + 1], &bsc) || !ReadFile(argv[ai + 2], &in)) return 2;
    auto t = std::make_unique<ab::Tables>();
    std::string err;
    if (!t->Parse(boot, &err)) {
        std::fprintf(stderr, "parse: %s\n", err.c_str());
        return 3;
    }
    std::FILE *out = std::fopen(argv[ai + 3], "wb");
    if (!out) return 2;
    Reader r{in};
    auto g = std::make_unique<ab::GameState>();
    g->t = t.get();
    auto bt = std::make_unique<btl::Battle>();
    bt->base = r.U64();
    const uint64_t roster_base = r.U64();
    bt->bsc_addr = r.U64();
    bt->bsc = bsc.data();
    bt->bsc_size = bsc.size();
    for (auto &m : g->roster) r.Bytes(m.data(), m.size());
    int cases = 0;
    while (r.ok(4)) {
        CaseHooks h;
        h.roster_base = roster_base;
        const int op = r.I32();
        const int32_t a1 = r.I32(), a2 = r.I32(), a3 = r.I32(), a4 = r.I32();
        bt->party_slots = r.I32();
        g->bag = r.I32();
        for (auto &v : g->money) v = r.I32();
        h.flag_ret = r.I32();
        h.rand_val = r.I32();
        h.load = a1 & 1;
        for (auto &v : g->item_count) v = r.I32();
        for (auto &v : g->item_order) v = r.I32();
        r.Bytes(bt->b.data(), bt->b.size());
        if (!r.ok(0)) break;
        h.g = g.get();
        h.bt = bt.get();
        bt->g = g.get();
        bt->h = &h;
        bt->roster_base = roster_base;
        uint64_t ret = 0;
        const auto act = [&](int32_t i) { return bt->Act(i); };
        switch (op) {
            case 1: ret = btl::StartBattleScript(*bt, a1, act(a2), a3, canary ? (a4 ^ 1) : a4); break;
            case 2: ret = btl::IsBattleScriptEnable(*bt, a1, a2, a3); break;
            case 3: ret = btl::InitBattleScript(*bt); break;
            case 4: btl::InitActionActWork(*bt); break;
            case 5: ret = btl::CheckBattleScriptState(*bt); break;
            case 6: ret = btl::SearchCharacter(*bt, a1, a2); break;
            case 7: btl::EndBattleScript(*bt); break;
            case 8: ret = btl::GetBscCharacter(*bt); break;
            case 9: ret = btl::BscGetFlag(*bt, a1, a2); break;
            case 10: btl::BscSetFlag(*bt, a1, a2, (a3 & 1) != 0); break;
            case 11: ret = static_cast<uint32_t>(btl::BscGetValue(*bt, a1, a2)); break;
            case 12: btl::BscSetValue(*bt, a1, a2, a3); break;
            case 13: ret = static_cast<uint32_t>(btl::BscGetStatus(*bt, a1)); break;
            case 14: btl::BscSetStatus(*bt, a1, a2); break;
            case 15: ret = btl::BscSearchCharacter(*bt, a1, a2); break;
            case 16: btl::BscTargetSave(*bt, a1); break;
            case 17: btl::BscTargetLoad(*bt, a1); break;
            case 18: btl::BscSetCharacter(*bt, a1, a2); break;
            case 19: btl::BscSetAttackStatus(act(a1), a2); break;
            case 20: btl::BscClearAttackStatus(act(a1)); break;
            case 21: btl::BscSetParamValue(*bt, a1, canary ? a2 + 1 : a2); break;
            case 22: btl::BscSetItemParam(*bt, a1, a2, a3); break;
            case 23: btl::BscSetOtherValue(*bt, a1, a2); break;
            case 24: ret = static_cast<uint32_t>(btl::BscGetItemParam(*bt, a1, a2)); break;
            case 25: ret = static_cast<uint32_t>(btl::BscGetOtherValue(*bt, a1)); break;
            case 26: ret = static_cast<uint32_t>(btl::BscGetParamValue(*bt, act(a1), a2)); break;
            case 27: ret = static_cast<uint32_t>(btl::GetMoney(*g)); break;
            case 28: btl::SetMoney(*g, a1); break;
            default: return 4;
        }
        const int32_t nc = static_cast<int32_t>(h.calls.size());
        std::fwrite(&ret, 8, 1, out);
        std::fwrite(&nc, 4, 1, out);
        for (int i = 0; i < kCalls; ++i) {
            const int32_t v = i < nc ? h.calls[static_cast<size_t>(i)] : 0;
            std::fwrite(&v, 4, 1, out);
        }
        std::fwrite(bt->b.data(), 1, bt->b.size(), out);
        std::fwrite(g->item_count.data(), 4, g->item_count.size(), out);
        std::fwrite(g->item_order.data(), 4, g->item_order.size(), out);
        std::fwrite(g->money.data(), 4, g->money.size(), out);
        ++cases;
    }
    std::fclose(out);
    std::printf("bsc_cases: %d cases\n", cases);
    return r.p == in.size() ? 0 : 5;
}
