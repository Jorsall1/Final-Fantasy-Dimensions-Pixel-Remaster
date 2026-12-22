// btltrans_cases.cpp -- the port side of tools/parity/emu_btltrans.py (Milestone 110): game/battle_transform.cpp.
//
// usage: btltrans_cases --counts <boot_data.dat>
//        btltrans_cases [--canary] <boot_data.dat> <btlanm_sp.dat> <weapon table> <cases.bin> <out.bin>
//
// This software may be modified and distributed under the terms of the MIT license.
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "game/battle_transform.h"

namespace ab = ffd::game::ability;
namespace btl = ffd::game::btl;

namespace {

constexpr uint64_t kBase = 0x10044d90, kRoster = 0x1001a180, kObj = 0x50000000, kTex = 0x51000000, kAnm = 0x52000000;
std::vector<int32_t> out;

std::vector<uint8_t> Read(const char *path) {
    std::vector<uint8_t> b;
    if (std::FILE *f = std::fopen(path, "rb")) {
        uint8_t t[65536];
        for (size_t n; (n = std::fread(t, 1, sizeof t, f)) > 0;) b.insert(b.end(), t, t + n);
        std::fclose(f);
    }
    return b;
}
int32_t Hash(const std::string &s) {
    uint32_t h = 5381;
    for (char c : s) h = h * 33u + static_cast<uint8_t>(c);
    return static_cast<int32_t>(h);
}

constexpr uint64_t kEfc = 0x64000000, kMgr = 0x64001000;
constexpr size_t kSpan = 0x1020;

struct H final : btl::Hooks, btl::ActivateHost, btl::EffectHost {
    btl::Battle *bt = nullptr;
    std::vector<uint8_t> efc = std::vector<uint8_t>(kSpan);
    uint64_t res[4] = {};
    size_t n = 0;
    uint8_t *At(uint64_t a, size_t z) override {
        if (a >= kEfc && a - kEfc + z <= efc.size()) return &efc[a - kEfc];
        if (a >= kBase && a - kBase + z <= bt->b.size()) return &bt->b[a - kBase];
        return nullptr;
    }
    uint64_t Manager() override { return kMgr; }
    uint64_t EffectPlay(int32_t type, int32_t id, uint64_t base, uint64_t target, int32_t variant, int32_t layer,
                        int32_t item) override {
        L({11, type, id, static_cast<int32_t>(base), static_cast<int32_t>(target), variant, layer, item});
        return res[n++ % 4];
    }
    void Finalize(uint64_t e) override { L({12, static_cast<int32_t>(e)}); }
    void Initialize(uint64_t e) override { L({13, static_cast<int32_t>(e)}); }
    bool tex = false;
    void L(std::initializer_list<int32_t> v) { out.insert(out.end(), v); }
    int Rand(int) override { return 0; }
    const ab::MemberImage *Member(uint64_t) override { return nullptr; }
    std::string SystemMessage(int) override { return {}; }
    void ReserveSE2(int n) override { L({1, n}); }
    bool LoadCharaImage(int32_t slot, int32_t image, int32_t pal) override {
        L({2, slot, image, pal});
        return true;
    }
    void ReadResourceImageForICP(const std::string &name, int32_t slot) override { L({3, Hash(name), slot}); }
    void PaletteResetEvent(int32_t slot) override { L({4, slot}); }
    void PaletteDisposeImage(int32_t slot) override { L({5, slot}); }
    void AnmInitialize(uint64_t) override { L({7}); }
    void AnmSetAnimeData(uint64_t, uint64_t, int32_t word) override { L({8, word}); }
    void AnmSetImageList(uint64_t, int32_t i, uint64_t) override { L({9, i}); }
    uint64_t GetTexture(int32_t slot) override {
        L({10, slot});
        return tex ? kTex : 0;
    }
    bool BackgroundLoaded() override { return GetTexture(12) != 0; }
    void SetPaletteEvent(int32_t id, int32_t mode, int32_t colour, int32_t level, int32_t len, bool back, int32_t delay) override {
        L({6, id, mode, colour, level, len, back, delay});
    }
};

}  // namespace

int main(int argc, char **argv) {
    auto t = std::make_unique<ab::Tables>();
    std::string err;
    if (argc == 3 && !std::strcmp(argv[1], "--counts")) {
        if (!t->Parse(Read(argv[2]), &err)) return 2;
        std::printf("%d %d\n", t->magic_count, t->monster_count);
        return 0;
    }
    int i = 1;
    if (argc > 1 && !std::strcmp(argv[1], "--canary")) btl::g_trans_canary = true, ++i;
    if (argc - i < 5 || !t->Parse(Read(argv[i]), &err)) return 2;
    const std::vector<uint8_t> anm = Read(argv[i + 1]), table = Read(argv[i + 2]), in = Read(argv[i + 3]);
    std::FILE *fo = std::fopen(argv[i + 4], "wb");
    if (!fo) return 2;
    size_t p = 0;
    const auto word = [&] {
        int32_t v = 0;
        if (p + 4 <= in.size()) std::memcpy(&v, &in[p], 4);
        p += 4;
        return v;
    };
    auto g = std::make_unique<ab::GameState>();
    g->t = t.get();
    // (the booted roster: emu_core's start data; the models read it)
    auto bt = std::make_unique<btl::Battle>();
    std::vector<uint8_t> obj(0x200), tex(0x60);
    ab::W32Le(&tex[0x38], 48);
    ab::W32Le(&tex[0x3c], 64);
    ab::W32Le(&tex[4], 1);
    for (int32_t n = word(); n > 0; --n) {
        int32_t xs[4];
        for (int32_t &x : xs) x = word();
        H h;
        std::memcpy(h.res, &in[p], sizeof h.res);
        std::memcpy(h.efc.data(), &in[p + sizeof h.res], kSpan);
        p += sizeof h.res + kSpan;
        const int32_t op = word(), k = word(), on = word(), a0 = word(), a1 = word();
        out.clear();
        h.bt = bt.get();
        h.tex = on != 0;
        std::fill(bt->b.begin(), bt->b.end(), 0);
        std::fill(obj.begin(), obj.end(), 0);
        for (int32_t w = word(); w > 0; --w) {
            const int32_t off = word(), v = word();
            ab::W32Le(&bt->b[static_cast<size_t>(off)], static_cast<uint32_t>(v));
        }
        bt->base = kBase, bt->roster_base = kRoster, bt->g = g.get(), bt->h = &h;
        bt->app_188 = 0x1122334455667788ull;
        bt->btlanm = anm.data(), bt->btlanm_size = anm.size(), bt->btlanm_addr = kAnm;
        bt->mem.clear();
        bt->mem.push_back({kObj, obj.data(), obj.size()});
        bt->mem.push_back({kTex, tex.data(), tex.size()});
        uint8_t *a = bt->Act(k);
        uint64_t own;
        std::memcpy(&own, a + 0x648, 8);
        const uint64_t o = kObj;
        if (op < 4) std::memcpy(a + 0x648, &o, 8);
        int32_t ret = 0;
        switch (op) {
            case 0: btl::SetPlayerTransform(*bt, a); break;
            case 1: btl::SetEnemyTransformStatus(*bt, a, a0 & 1); break;
            case 2: btl::CalcActivateParam(*bt, h, a0 & 1); break;
            case 4: ret = btl::SetBtlBgEffect(*bt, h, xs[0], xs[1], xs[2], xs[3]); break;
            case 5: btl::PlayThrowItemEffect(*bt, h, a); break;
            default: ret = btl::IsWeaponAnimeSetOK(table.data(), table.size(), a0, a1);
        }
        std::memcpy(a + 0x648, &own, 8);
        const int32_t m = static_cast<int32_t>(out.size());
        std::fwrite(&m, 4, 1, fo);
        std::fwrite(out.data(), 4, out.size(), fo);
        std::fwrite(&ret, 4, 1, fo);
        std::fwrite(bt->b.data(), 1, btl::kBattleSize, fo);
        std::fwrite(obj.data(), 1, obj.size(), fo);
        std::fwrite(h.efc.data(), 1, h.efc.size(), fo);
    }
    return std::fclose(fo) ? 2 : 0;
}
