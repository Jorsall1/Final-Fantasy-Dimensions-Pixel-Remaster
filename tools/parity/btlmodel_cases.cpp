// btlmodel_cases.cpp -- the C++ side of tools/parity/emu_btlmodel.py: runs the port's battle models
// (game/battle_core.cpp, Milestone 65) on cases the emulator also runs.
//
//   btlmodel_cases [--canary] <boot_data.dat> <btlanm_sp.dat> <cases.bin> <out.bin>
//   Each case (little endian):
//     s32 op, party_slots, load (LoadCharaImage's result), k (the actor's image slot);
//     u64 battle_base, act_addr, obj_addr, tex_addr (GetTexture's result, 0 = null), app_188, btlanm_addr;
//     s32 extra[6] (op 1: image, pal, swap; op 3: slot, cur, b5, b6, flags, on_obj);
//     u8 act[0x840], obj[0x200], tex[0x40], member[0x4c4] (op 2: roster entry act +0x10; op 3: the copy)
//   op 1 SetBtlEnemyModel  2 SetBtlPlayerModel  3 ReadBtlPlayerModel (anim: obj +0x70, or act +0x650)
//   Output per case: s32 ret, s32 n_calls, s32 calls[48], u8 act[0x840], u8 obj[0x200], u8 member[0x4c4].
//   Calls: 1 slot image pal 0 LoadCharaImage, 2 hash slot ReadResourceImageForICP, 3 / 4 slot
//     ResetPaletteEvent / DisposeImage, 5 anim Initialize, 6 anim table word SetAnimeData, 7 anim i tex
//     SetImageList, 8 slot GetTexture (anim: act offset, or 0x10000 + obj offset; tex: 1 + offset, 0 null).
//   --canary: LoadCharaImage records image + 1 (the harness must report mismatches).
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

constexpr size_t kObjSize = 0x200, kTexSize = 0x40;
constexpr int kCalls = 48;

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

uint32_t SHash(const std::string &str) {
    uint32_t v = 0x811c9dc5u;
    for (unsigned char ch : str) v = (v ^ ch) * 0x01000193u;
    return v & 0x7fffffffu;
}

struct CaseHooks : btl::Hooks {
    bool canary = false;
    int32_t load = 0;
    uint64_t act_addr = 0, obj_addr = 0, tex_addr = 0, btlanm_addr = 0, tex_base = 0;
    std::vector<int32_t> calls;
    void Call(std::initializer_list<int32_t> v) { calls.insert(calls.end(), v.begin(), v.end()); }
    int Rand(int) override { return 0; }
    const ab::MemberImage *Member(uint64_t) override { return nullptr; }
    std::string SystemMessage(int id) override { return "S" + std::to_string(id); }
    int32_t Anim(uint64_t p) const {
        if (p >= act_addr && p < act_addr + btl::kActSize) return static_cast<int32_t>(p - act_addr);
        if (p >= obj_addr && p < obj_addr + kObjSize) return 0x10000 + static_cast<int32_t>(p - obj_addr);
        return -2;
    }
    bool LoadCharaImage(int32_t slot, int32_t image, int32_t pal) override {
        Call({1, slot, canary ? image + 1 : image, pal, 0});
        return load != 0;
    }
    void ReadResourceImageForICP(const std::string &name, int32_t slot) override {
        Call({2, static_cast<int32_t>(SHash(name)), slot});
    }
    void PaletteResetEvent(int32_t slot) override { Call({3, slot}); }
    void PaletteDisposeImage(int32_t slot) override { Call({4, slot}); }
    void AnmInitialize(uint64_t anim) override { Call({5, Anim(anim)}); }
    void AnmSetAnimeData(uint64_t anim, uint64_t table, int32_t word) override {
        Call({6, Anim(anim), static_cast<int32_t>(table - btlanm_addr), word});
    }
    void AnmSetImageList(uint64_t anim, int32_t i, uint64_t tex) override {
        Call({7, Anim(anim), i, tex ? static_cast<int32_t>(tex - tex_base + 1) : 0});
    }
    uint64_t GetTexture(int32_t slot) override {
        Call({8, slot});
        return tex_addr;
    }
};

}  // namespace

int main(int argc, char **argv) {
    int ai = 1;
    bool canary = false;
    if (argc > 1 && std::strcmp(argv[1], "--canary") == 0) {
        canary = true;
        ++ai;
    }
    if (argc - ai < 4) {
        std::fprintf(stderr, "usage: btlmodel_cases [--canary] boot_data.dat btlanm_sp.dat cases.bin out.bin\n");
        return 2;
    }
    std::vector<uint8_t> boot, anm, in;
    if (!ReadFile(argv[ai], &boot) || !ReadFile(argv[ai + 1], &anm) || !ReadFile(argv[ai + 2], &in)) return 2;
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
    std::vector<uint8_t> obj(kObjSize), tex(kTexSize);
    ab::MemberImage member{};
    int cases = 0;
    while (r.ok(4)) {
        CaseHooks h;
        h.canary = canary;
        const int op = r.I32();
        bt->party_slots = r.I32();
        h.load = r.I32();
        const int k = r.I32();
        bt->base = r.U64();
        h.act_addr = r.U64();
        h.obj_addr = r.U64();
        h.tex_addr = r.U64();
        bt->app_188 = r.U64();
        h.btlanm_addr = r.U64();
        int32_t x[6];
        for (int32_t &v : x) v = r.I32();
        std::fill(bt->b.begin(), bt->b.end(), 0);
        uint8_t *act = bt->Act(k);
        r.Bytes(act, btl::kActSize);
        r.Bytes(obj.data(), obj.size());
        r.Bytes(tex.data(), tex.size());
        r.Bytes(member.data(), member.size());
        if (!r.ok(0)) break;
        h.tex_base = h.tex_addr;
        g->roster.fill(ab::MemberImage{});
        bt->g = g.get();
        bt->h = &h;
        bt->btlanm = anm.data();
        bt->btlanm_size = anm.size();
        bt->btlanm_addr = h.btlanm_addr;
        bt->mem.clear();
        bt->mem.push_back({h.obj_addr, obj.data(), obj.size()});
        if (h.tex_addr) bt->mem.push_back({h.tex_addr, tex.data(), tex.size()});
        int32_t ret = 0;
        int32_t idx = 0;
        std::memcpy(&idx, act + 0x10, 4);
        switch (op) {
            case 1: btl::SetBtlEnemyModel(*bt, act, x[0], x[1], x[2] != 0); break;
            case 2:
                if (idx >= 0 && idx < ab::kRosterSize) g->roster[static_cast<size_t>(idx)] = member;
                btl::SetBtlPlayerModel(*bt, act);
                if (idx >= 0 && idx < ab::kRosterSize) member = g->roster[static_cast<size_t>(idx)];
                break;
            case 3: {
                const uint64_t anim = x[5] ? h.obj_addr + 0x70 : h.act_addr + 0x650;
                // (an animator inside the BTLACT is written through Battle::mem too)
                bt->mem.push_back({h.act_addr, act, btl::kActSize});
                ret = btl::ReadBtlPlayerModel(*bt, member, anim, x[0], x[1], x[2] != 0, x[3] != 0, x[4]);
                break;
            }
            default: return 4;
        }
        const int32_t nc = static_cast<int32_t>(h.calls.size());
        std::fwrite(&ret, 4, 1, out);
        std::fwrite(&nc, 4, 1, out);
        for (int i = 0; i < kCalls; ++i) {
            const int32_t v = i < nc ? h.calls[static_cast<size_t>(i)] : 0;
            std::fwrite(&v, 4, 1, out);
        }
        std::fwrite(act, 1, btl::kActSize, out);
        std::fwrite(obj.data(), 1, obj.size(), out);
        if (op == 1) member.fill(0);
        std::fwrite(member.data(), 1, member.size(), out);
        ++cases;
    }
    std::fclose(out);
    std::printf("btlmodel_cases: %d cases\n", cases);
    return r.p == in.size() ? 0 : 5;
}
