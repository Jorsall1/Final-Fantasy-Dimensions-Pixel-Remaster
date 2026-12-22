// fusion_cases.cpp -- the C++ side of tools/parity/emu_fusion.py (Milestone 95): runs the port's
// btl::CheckInvokeFusion (game/battle_core.cpp) on cases the emulator also runs.
//
//   fusion_cases [--canary] <boot_data.dat> <cases.bin> <out.bin>
//   Each case (little endian): s32 actor, kind, id, bag; u64 battle_base, roster_base; s32 fusion_index (-1 none),
//   u8 fusion_record[12] (written over that record for the case, restored after); u8 party_magic[3][0x20];
//   s32 n_rand, u32 rand[n]; u8 roster[24][0x4c4]; u8 battle[kBattleSize].
//   Out per case: s32 result, s32 n_bounds, s32 bounds[n].
//   actor -1: GameClass::LearnMagic(int member = kind, int magic = id) (btl::LearnMagicIdx) instead; the out record is
//   then s32 0, s32 0 and the roster (24 x 0x4c4) afterwards.
//   --canary: Rand answers one more (mod n): the harness must report mismatches.
//
// This software may be modified and distributed under the terms of the MIT license.
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "game/battle_core.h"
#include "game/member_ability.h"

namespace btl = ffd::game::btl;
namespace ab = ffd::game::ability;

namespace {

bool g_canary = false;

bool ReadFile(const char *path, std::vector<uint8_t> *out) {
    std::FILE *f = std::fopen(path, "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    const long n = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    out->resize(n > 0 ? static_cast<size_t>(n) : 0);
    const bool ok = out->empty() || std::fread(out->data(), 1, out->size(), f) == out->size();
    std::fclose(f);
    return ok;
}

struct Reader {
    const std::vector<uint8_t> &b;
    size_t p = 0;
    bool ok(size_t n) const { return p + n <= b.size(); }
    void Bytes(void *dst, size_t n) {
        if (ok(n)) std::memcpy(dst, &b[p], n);
        p += n;
    }
    int32_t I32() {
        int32_t v = 0;
        Bytes(&v, 4);
        return v;
    }
    uint64_t U64() {
        uint64_t v = 0;
        Bytes(&v, 8);
        return v;
    }
};

struct CaseHooks : btl::Hooks {
    std::vector<uint32_t> rolls;
    std::vector<int32_t> bounds;
    size_t used = 0;
    uint64_t roster_base = 0;
    ab::GameState *g = nullptr;
    int Rand(int n) override {
        const uint32_t r = used < rolls.size() ? rolls[used] : 0;
        ++used;
        bounds.push_back(n);
        const int v = n > 0 ? static_cast<int>(r % static_cast<uint32_t>(n)) : 0;
        return g_canary && n > 1 ? (v + 1) % n : v;
    }
    const ab::MemberImage *Member(uint64_t ptr) override {
        if (ptr < roster_base) return nullptr;
        const uint64_t d = ptr - roster_base;
        if (d % ab::kMemberSize || d / ab::kMemberSize >= static_cast<uint64_t>(ab::kRosterSize)) return nullptr;
        return &g->roster[static_cast<size_t>(d / ab::kMemberSize)];
    }
    std::string SystemMessage(int) override { return std::string(); }
};

}  // namespace

int main(int argc, char **argv) {
    if (argc > 1 && std::strcmp(argv[1], "--canary") == 0) {
        g_canary = true;
        --argc;
        ++argv;
    }
    if (argc < 4) {
        std::fprintf(stderr, "usage: fusion_cases [--canary] boot_data.dat cases.bin out.bin\n");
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
    // <out>.tab: the parsed fusion table (GameClass::LoadFusionData's records), compared with the original's.
    if (std::FILE *tab = std::fopen((std::string(argv[3]) + ".tab").c_str(), "wb")) {
        std::fwrite(&t->fusion_count, 4, 1, tab);
        std::fwrite(t->fusion.data(), 1, t->fusion.size(), tab);
        std::fclose(tab);
    }
    Reader r{in};
    auto g = std::make_unique<ab::GameState>();
    g->t = t.get();
    auto bt = std::make_unique<btl::Battle>();
    while (r.ok(4)) {
        const int32_t actor = r.I32(), kind = r.I32(), id = r.I32();
        g->bag = r.I32();
        CaseHooks h;
        h.g = g.get();
        bt->base = r.U64();
        h.roster_base = r.U64();
        bt->roster_base = h.roster_base;
        const int32_t fi = r.I32();
        uint8_t frec[12], fsave[12] = {};
        r.Bytes(frec, sizeof frec);
        const bool fov = actor >= 0 && fi >= 0 && static_cast<size_t>(fi + 1) * 12 <= t->fusion.size();
        if (fov) {
            std::memcpy(fsave, t->fusion.data() + static_cast<size_t>(fi) * 12, 12);
            std::memcpy(t->fusion.data() + static_cast<size_t>(fi) * 12, frec, 12);
        }
        for (auto &pm : g->party_magic) r.Bytes(pm.data(), pm.size());
        const int32_t nr = r.I32();
        for (int32_t i = 0; i < nr; ++i) h.rolls.push_back(static_cast<uint32_t>(r.I32()));
        for (auto &m : g->roster) r.Bytes(m.data(), m.size());
        r.Bytes(bt->b.data(), bt->b.size());
        bt->g = g.get();
        bt->h = &h;
        if (actor < 0) {
            btl::LearnMagicIdx(*g, kind, g_canary ? id + 1 : id);
            const int32_t z[2] = {0, 0};
            std::fwrite(z, 4, 2, out);
            for (const auto &m : g->roster) std::fwrite(m.data(), 1, m.size(), out);
            bt->h = nullptr;
            if (fov) std::memcpy(t->fusion.data() + static_cast<size_t>(fi) * 12, fsave, 12);
            continue;
        }
        const int32_t ret = btl::CheckInvokeFusion(*bt, bt->Act(actor), kind, id);
        const int32_t nb = static_cast<int32_t>(h.bounds.size());
        std::fwrite(&ret, 4, 1, out);
        std::fwrite(&nb, 4, 1, out);
        std::fwrite(h.bounds.data(), 4, h.bounds.size(), out);
        bt->h = nullptr;
        if (fov) std::memcpy(t->fusion.data() + static_cast<size_t>(fi) * 12, fsave, 12);
    }
    std::fclose(out);
    return 0;
}
