// btlinit_cases.cpp -- the C++ side of tools/parity/emu_btlinit.py: runs the port's battle
// setup chain (game/battle_core.cpp, Milestone 56) on cases the emulator also runs.
//
//   btlinit_cases <boot_data.dat> <cases.bin> <out.bin>
//   Each case (little endian):
//     s32 op, game_mode, party_slots, speed_idx, config_154, party, party_slots[24];
//     u64 battle_base, roster_base, obj_base, guest_base;
//     s32 script_word, s32 start_script_mask (bit k: StartBattleScript on actor k returns true);
//     s32 n_rand, u32 rand[n]; u8 roster[24][0x4c4]; u8 objs[16][0x200]; u8 guest[0x80];
//     u8 battle[0x8bd0]
//   op 1 InitBtl  2 InitBtlPlayerParam  3 InitBtlEnemyParam  4 InitBtlStatus  5 AppearBtlCharacter
//      6 SetStartATB  7 InitBaseTimer  8 CheckEnemyPosition  9 CalcBattleFieldParam
//   Output per case: s32 ret, s32 rand_used, s32 rand_bounds[16], s32 n_calls, s32 calls[96],
//     u8 roster[24][0x4c4], u8 objs[16][0x200], u8 guest[0x80], u8 battle[0x8bd0], s32 stat_base[8].
//   Calls (codes as emu_btlinit records them): 1 a SetStatusPal(actor), 2 PlayWaitEfc,
//     3 a b the background palette load, 4 id ReserveBGM, 5 a k id StartBattleScript, 6 BattleScriptExec,
//     7 id the opening script word, 8 slot member FieldClass::SetPartyMember, 9 MtxAnmManager::Exec,
//     10 MtxObjManager::Exec.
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

constexpr int kObjs = 16;
constexpr size_t kObjSize = 0x200, kGuestSize = 0x80;
constexpr int kBounds = 16, kCalls = 96;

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
    std::vector<int32_t> bounds;
    size_t used = 0;
    uint64_t roster_base = 0, obj_base = 0;
    int next_obj = 0;
    int32_t script_word = -1, start_mask = 0;
    ab::GameState *g = nullptr;
    btl::Battle *bt = nullptr;
    std::vector<int32_t> calls;
    int ActIndex(const uint8_t *a) const {
        const ptrdiff_t d = a - bt->Act(0);
        return d >= 0 && d % static_cast<ptrdiff_t>(btl::kActSize) == 0 && d / static_cast<ptrdiff_t>(btl::kActSize) < btl::kActors
                   ? static_cast<int>(d / static_cast<ptrdiff_t>(btl::kActSize))
                   : -2;
    }
    void Call(std::initializer_list<int32_t> v) { calls.insert(calls.end(), v.begin(), v.end()); }
    // Milestone 65: SetBtlEnemyModel / SetBtlPlayerModel are stubbed in the original here (VERIFIED in
    // emu_btlmodel): the port skips them too.
    bool ExecCalleeOverride(int which, uint8_t *, int32_t, int32_t, uint64_t) override { return which == 20 || which == 21; }
    int Rand(int n) override {
        const uint32_t r = used < rolls.size() ? rolls[used] : 0;
        ++used;
        bounds.push_back(n);
        return n > 0 ? static_cast<int>(r % static_cast<uint32_t>(n)) : 0;
    }
    const ab::MemberImage *Member(uint64_t ptr) override {
        if (ptr < roster_base) return nullptr;
        const uint64_t d = ptr - roster_base;
        if (d % ab::kMemberSize || d / ab::kMemberSize >= static_cast<uint64_t>(ab::kRosterSize)) return nullptr;
        return &g->roster[static_cast<size_t>(d / ab::kMemberSize)];
    }
    std::string SystemMessage(int) override { return "?"; }
    uint64_t NewObject() override {
        if (next_obj >= kObjs) return 0;
        return obj_base + kObjSize * static_cast<uint64_t>(next_obj++);
    }
    void SetStatusPal(uint8_t *a) override { Call({1, ActIndex(a)}); }
    uint64_t PlayWaitEfc(uint8_t *, int32_t, int32_t, int32_t, int32_t) override {
        Call({2});
        return 0;
    }
    void ReadBtlBgImage(int32_t a, int32_t b) override { Call({3, a, b}); }
    void ReserveBGM(int id) override { Call({4, id}); }
    bool StartScript(uint8_t *a, int kind, int arg) override {
        const int k = ActIndex(a);
        Call({5, k, kind, arg});
        return k >= 0 && ((start_mask >> k) & 1);
    }
    bool BattleScriptExec() override {
        Call({6});
        return false;
    }
    int32_t InitScriptWord(int32_t id) override {
        Call({7, id});
        return script_word;
    }
    void SetPartyMember(int32_t slot, int32_t member) override { Call({8, slot, member}); }
    void AnmManagerExec() override { Call({9}); }
    void ObjManagerExec() override { Call({10}); }
};

}  // namespace

int main(int argc, char **argv) {
    if (argc < 4) {
        std::fprintf(stderr, "usage: btlinit_cases boot_data.dat cases.bin out.bin\n");
        return 2;
    }
    std::vector<uint8_t> boot, in;
    if (!ReadFile(argv[1], &boot) || !ReadFile(argv[2], &in)) return 2;
    auto t = std::make_unique<ab::Tables>();
    std::string err;
    if (!t->Parse(boot, &err)) {
        std::fprintf(stderr, "parse: %s\n", err.c_str());
        return 3;
    }
    std::FILE *out = std::fopen(argv[3], "wb");
    if (!out) return 2;
    Reader r{in};
    auto g = std::make_unique<ab::GameState>();
    g->t = t.get();
    g->fixed_stats.fill(10);  // InitGameData @ 0x3dfd2c (the emulator's boot value)
    g->job_open[0] = 2;       // ReadStartData @ 0x3e0688
    auto bt = std::make_unique<btl::Battle>();
    std::vector<uint8_t> objs(kObjs * kObjSize), guest(kGuestSize);
    int cases = 0;
    while (r.ok(4)) {
        CaseHooks h;
        const int op = r.I32();
        bt->game_mode = r.I32();
        bt->party_slots = r.I32();
        bt->speed_idx = r.I32();
        bt->config_154 = r.I32();
        g->party = r.I32();
        for (auto &v : g->party_slots) v = r.I32();
        bt->base = r.U64();
        h.roster_base = r.U64();
        h.obj_base = r.U64();
        const uint64_t guest_base = r.U64();
        h.script_word = r.I32();
        h.start_mask = r.I32();
        const int nr = r.I32();
        for (int i = 0; i < nr; ++i) h.rolls.push_back(static_cast<uint32_t>(r.I32()));
        for (auto &m : g->roster) r.Bytes(m.data(), m.size());
        r.Bytes(objs.data(), objs.size());
        r.Bytes(guest.data(), guest.size());
        r.Bytes(bt->b.data(), bt->b.size());
        if (!r.ok(0)) break;
        g->stat_base.fill(0);
        g->select_list.fill(0);
        h.g = g.get();
        h.bt = bt.get();
        bt->g = g.get();
        bt->h = &h;
        bt->roster_base = h.roster_base;
        bt->mem.clear();
        bt->mem.push_back({h.obj_base, objs.data(), objs.size()});
        bt->mem.push_back({guest_base, guest.data(), guest.size()});
        int32_t ret = 0;
        switch (op) {
            case 1: ret = btl::InitBtl(*bt) ? 1 : 0; break;
            case 2: btl::InitBtlPlayerParam(*bt); break;
            case 3: btl::InitBtlEnemyParam(*bt); break;
            case 4: btl::InitBtlStatus(*bt); break;
            case 5: btl::AppearBtlCharacter(*bt); break;
            case 6: btl::SetStartATB(*bt); break;
            case 7: btl::InitBaseTimer(*bt); break;
            case 8: btl::CheckEnemyPosition(*bt); break;
            case 9: btl::CalcBattleFieldParam(*bt); break;
            default: return 4;
        }
        const int32_t used = static_cast<int32_t>(h.used), nc = static_cast<int32_t>(h.calls.size());
        std::fwrite(&ret, 4, 1, out);
        std::fwrite(&used, 4, 1, out);
        for (int i = 0; i < kBounds; ++i) {
            const int32_t v = i < static_cast<int>(h.bounds.size()) ? h.bounds[static_cast<size_t>(i)] : 0;
            std::fwrite(&v, 4, 1, out);
        }
        std::fwrite(&nc, 4, 1, out);
        for (int i = 0; i < kCalls; ++i) {
            const int32_t v = i < nc ? h.calls[static_cast<size_t>(i)] : 0;
            std::fwrite(&v, 4, 1, out);
        }
        for (const auto &m : g->roster) std::fwrite(m.data(), 1, m.size(), out);
        std::fwrite(objs.data(), 1, objs.size(), out);
        std::fwrite(guest.data(), 1, guest.size(), out);
        std::fwrite(bt->b.data(), 1, bt->b.size(), out);
        std::fwrite(g->stat_base.data(), 4, g->stat_base.size(), out);
        ++cases;
    }
    std::fclose(out);
    std::printf("btlinit_cases: %d cases\n", cases);
    return r.p == in.size() ? 0 : 5;
}
