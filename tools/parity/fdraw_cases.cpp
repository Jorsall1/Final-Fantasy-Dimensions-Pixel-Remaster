// fdraw_cases.cpp -- the port side of tools/parity/emu_fdraw.py (Milestone 92): runs game/field_drawchara.cpp
// (FieldClass::DrawChara, both; Get3DAnimeAlphaOfPosition; DrawCharaShadow; IsShakeTargetOfChara;
// MtxAnmData::GetAnimeRect) on each case and writes, per op, the return words and the MtxGraphics3D call log,
// then the chara's two animators.
//
//   fdraw_cases [--canary] <cases.bin> <out.bin>
//
// cases.bin: "FDR1", u32 data size, the data area (at kData), 19 u32 (s_AttributeEffectToFlags), u32 case count;
// per case: the View words (see Read), the record (0xc8), u32 slot, the animators (2 x 0xf0), the arena (kArena
// bytes at kArena0), UnProject's 3 / UnProjectRatio1's 4 result floats, the gfx words +0x4cc / +0x5b4 / +0x5b8,
// u32 op count, (u32 op, u32 args[6]) x count.
// out.bin per case: per op 4 u32 ret, u32 log count, (u32 kind, u32 w[12]) x count; the two animators.
//
// Canary (--canary): the inner DrawChara's mode-1 half alpha is dropped (the full alpha both times).
#include <cstdio>
#include <cstring>
#include <vector>

#include "game/field_drawchara.h"

using namespace ffd;
using namespace ffd::game;

namespace {
constexpr uint64_t kF = 0x60000000, kArena0 = 0x60010000, kData = 0x61000000, kGfx = 0x20000000;
constexpr size_t kArena = 0x3460;
constexpr uint64_t kScroll = kArena0 + 0x230, kLayers = kArena0 + 0x100, kChipTop = kArena0 + 0x1000;
bool g_canary = false;

uint32_t FB(float f) {
    uint32_t v;
    std::memcpy(&v, &f, 4);
    return v;
}
int32_t S32(const uint8_t *p) {
    int32_t v;
    std::memcpy(&v, p, 4);
    return v;
}
uint64_t U64(const uint8_t *p) {
    uint64_t v;
    std::memcpy(&v, p, 8);
    return v;
}

struct World final : mtx::Host {
    std::vector<uint8_t> arena = std::vector<uint8_t>(kArena, 0);
    const std::vector<uint8_t> *data = nullptr;
    uint8_t anm[0xf0] = {}, anm2[0xf0] = {};
    int32_t slot = 0;
    uint8_t *At(uint64_t a, size_t n) {
        if (a >= kArena0 && a + n <= kArena0 + kArena) return &arena[a - kArena0];
        if (a >= kData && a + n <= kData + data->size()) return const_cast<uint8_t *>(data->data()) + (a - kData);
        const uint64_t m = kF + 0x3e68 + static_cast<uint64_t>(slot) * 0xf0, s = kF + 0x9d80 + static_cast<uint64_t>(slot) * 0xf0;
        if (a >= m && a + n <= m + 0xf0) return anm + (a - m);
        if (a >= s && a + n <= s + 0xf0) return anm2 + (a - s);
        return nullptr;
    }
    const uint8_t *Read(uint64_t a, size_t n) override { return At(a, n); }
    uint8_t *Write(uint64_t a, size_t n) override { return At(a, n); }
    uint64_t Malloc(int32_t) override { return 0; }
    void Free(uint64_t) override {}
};

struct Case final : fielddraw::Host {
    World w;
    uint32_t effect[19] = {};
    std::vector<fieldchr::Layer> layers = std::vector<fieldchr::Layer>(8);
    mtx::Host &Mem() override { return w; }
    int32_t LayerScroll(int32_t layer, int32_t axis) override {
        const uint8_t *p = w.At(kScroll + static_cast<uint64_t>(static_cast<int64_t>(layer) * 0x30 + 4 * axis), 4);
        return p ? S32(p) : 0;
    }
    const fieldchr::Layer &LayerAt(int32_t layer) override {
        fieldchr::Layer &l = layers[static_cast<size_t>(layer) & 7];
        const uint8_t *r = w.At(kLayers + static_cast<uint64_t>(layer) * 0x28, 0x28);
        l = fieldchr::Layer{};
        if (!r) return l;
        l.has_chips = r[0];
        l.has_attr = r[2];
        l.loop_x = r[3];
        l.loop_y = r[4];
        // (the Layer view's pointers are mutable since Milestone 98's MAP_WRITE; the draw path only reads them)
        l.chips = const_cast<uint16_t *>(reinterpret_cast<const uint16_t *>(w.At(U64(r + 0x10), 2)));
        l.attr = const_cast<uint8_t *>(w.At(U64(r + 0x20), 1));
        return l;
    }
    uint32_t ChipFlags(uint32_t hi, uint32_t lo) override {
        const uint8_t *t = w.At(kChipTop + 8 * static_cast<uint64_t>(hi), 8);
        const uint8_t *s = t ? w.At(U64(t) + 8 * static_cast<uint64_t>(lo), 8) : nullptr;
        const uint8_t *r = s ? w.At(U64(s) + 8, 4) : nullptr;
        return r ? static_cast<uint32_t>(S32(r)) : 0;
    }
    uint32_t AttrEffect(uint8_t a) override { return a < 19 ? effect[a] : 0; }
    uint8_t *Anm(int32_t) override { return w.anm; }
    uint8_t *Anm2(int32_t) override { return w.anm2; }
    uint64_t AnmAddr(int32_t s) override { return kF + 0x3e68 + static_cast<uint64_t>(s) * 0xf0; }
    uint64_t Anm2Addr(int32_t s) override { return kF + 0x9d80 + static_cast<uint64_t>(s) * 0xf0; }
    int32_t Sin(int32_t a) override {
        log->push_back({16, static_cast<uint32_t>(a), 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0});
        return static_cast<int32_t>((static_cast<uint32_t>(a) * 2654435761u) >> 19) - 4096;
    }
    std::vector<std::vector<uint32_t>> *log = nullptr;
};

struct Log final : fielddraw::Gfx {
    Case *c = nullptr;
    float u3[3] = {}, u4[4] = {}, words[3] = {};
    std::vector<std::vector<uint32_t>> calls;
    void Add(std::vector<uint32_t> v) {
        v.resize(13, 0);
        calls.push_back(std::move(v));
    }
    void PushMatrix() override { Add({1}); }
    void PopMatrix() override { Add({2}); }
    void Translate(float x, float y, float z) override { Add({3, FB(x), FB(y), FB(z)}); }
    void Scale(float x, float y, float z, float w) override { Add({6, FB(x), FB(y), FB(z), FB(w)}); }
    void SetTransposeMatrix(float x, float y, float z, uint64_t m) override {
        Add({8, FB(x), FB(y), FB(z), static_cast<uint32_t>(m), static_cast<uint32_t>(m >> 32)});
    }
    void BindTexture(uint64_t t) override { Add({9, static_cast<uint32_t>(t), static_cast<uint32_t>(t >> 32)}); }
    void SetInterpolateFilter(uint64_t t, int32_t a, int32_t b) override {
        Add({10, static_cast<uint32_t>(t), static_cast<uint32_t>(t >> 32), static_cast<uint32_t>(a), static_cast<uint32_t>(b)});
    }
    void UnProject(const float in[3], float out[3]) override {
        Add({11, FB(in[0]), FB(in[1]), FB(in[2])});
        std::memcpy(out, u3, sizeof u3);
    }
    void UnProjectRatio1(const float in[3], float out[4]) override {
        Add({12, FB(in[0]), FB(in[1]), FB(in[2])});
        std::memcpy(out, u4, sizeof u4);
    }
    void SetScissor(int32_t x, int32_t y, int32_t w, int32_t h) override {
        Add({13, static_cast<uint32_t>(x), static_cast<uint32_t>(y), static_cast<uint32_t>(w), static_cast<uint32_t>(h)});
    }
    void ResetScissor() override { Add({14}); }
    void AnmDraw(uint64_t a) override {
        const uint8_t *p = c->w.At(a, 0xf0);
        uint32_t col = p ? static_cast<uint32_t>(S32(p + 0x64)) : 0;
        if (g_canary && calls.size() >= 2 && calls.back()[0] == 13 && calls.back()[2] != 0) col |= 0xff;
        Add({15, static_cast<uint32_t>(a), static_cast<uint32_t>(a >> 32), p ? static_cast<uint32_t>(S32(p + 0x48)) : 0,
             p ? static_cast<uint32_t>(S32(p + 0x4c)) : 0, p ? static_cast<uint32_t>(S32(p + 0x50)) : 0, col});
    }
    float Word(int32_t off) override { return off == 0x4cc ? words[0] : off == 0x5b4 ? words[1] : words[2]; }
};

template <typename T> bool Get(FILE *f, T *v) { return std::fread(v, sizeof(T), 1, f) == 1; }
template <typename T> void Put(FILE *f, T v) { std::fwrite(&v, sizeof(T), 1, f); }
}  // namespace

int main(int argc, char **argv) {
    int a = 1;
    if (a < argc && !std::strcmp(argv[a], "--canary")) {
        g_canary = true;
        ++a;
    }
    if (argc - a != 2) {
        std::fprintf(stderr, "usage: fdraw_cases [--canary] cases.bin out.bin\n");
        return 2;
    }
    FILE *in = std::fopen(argv[a], "rb"), *out = std::fopen(argv[a + 1], "wb");
    if (!in || !out) return 2;
    char magic[4];
    uint32_t dsize = 0, ncases = 0;
    if (std::fread(magic, 1, 4, in) != 4 || std::memcmp(magic, "FDR1", 4) || !Get(in, &dsize)) return 3;
    std::vector<uint8_t> data(dsize);
    uint32_t effect[19];
    if (std::fread(data.data(), 1, dsize, in) != dsize || std::fread(effect, 4, 19, in) != 19 || !Get(in, &ncases))
        return 3;
    for (uint32_t ci = 0; ci < ncases; ++ci) {
        Case c;
        c.w.data = &data;
        std::memcpy(c.effect, effect, sizeof effect);
        fielddraw::View v;
        uint32_t u[2];
        bool ok = Get(in, &v.screen_w) && Get(in, &v.screen_h) && Get(in, &v.mode3d) && Get(in, &v.fl_flags) &&
                  Get(in, &v.shake_x) && Get(in, &v.shake_y) && Get(in, &u[0]) && Get(in, &u[1]) && Get(in, &v.map_w) &&
                  Get(in, &v.map_h) && Get(in, &v.layer_count) && Get(in, &v.fine_x) && Get(in, &v.fine_y) &&
                  Get(in, &v.scale[0]) && Get(in, &v.scale[1]) && Get(in, &v.scale[2]) && Get(in, &v.f8ac) &&
                  Get(in, &v.f8bc) && Get(in, &v.f9d4) && Get(in, &v.f8c8) && Get(in, &v.fa00) && Get(in, &v.fa14) &&
                  Get(in, &v.fconst58);
        v.shake_bits[0] = u[0];
        v.shake_bits[1] = u[1];
        fieldchr::Chara rec;
        ok = ok && std::fread(rec.w.data(), 4, rec.w.size(), in) == rec.w.size() && Get(in, &c.w.slot) &&
             std::fread(c.w.anm, 1, 0xf0, in) == 0xf0 && std::fread(c.w.anm2, 1, 0xf0, in) == 0xf0 &&
             std::fread(c.w.arena.data(), 1, kArena, in) == kArena;
        Log g;
        g.c = &c;
        c.log = &g.calls;
        uint32_t nops = 0;
        ok = ok && std::fread(g.u3, 4, 3, in) == 3 && std::fread(g.u4, 4, 4, in) == 4 && std::fread(g.words, 4, 3, in) == 3 &&
             Get(in, &nops);
        if (!ok) return 4;
        for (uint32_t k = 0; k < nops; ++k) {
            uint32_t op = 0;
            int32_t ar[6];
            if (!Get(in, &op) || std::fread(ar, 4, 6, in) != 6) return 5;
            g.calls.clear();
            uint32_t ret[4] = {0, 0, 0, 0};
            switch (op) {
            case 0: {
                float r[4];
                fielddraw::GetAnimeRect(c.w, c.w.anm + 0xa0, ar[0], r);
                for (int i = 0; i < 4; ++i) ret[i] = FB(r[i]);
                break;
            }
            case 1: ret[0] = fielddraw::IsShakeTargetOfChara(v, rec) ? 1 : 0; break;
            case 2: ret[0] = static_cast<uint32_t>(fielddraw::Get3DAnimeAlphaOfPosition(c, v, ar[0], ar[1])); break;
            case 3:
                fielddraw::DrawCharaAt(c, g, v, rec, ar[0], ar[1], ar[2], ar[3],
                                       static_cast<uint64_t>(static_cast<uint32_t>(ar[4])) |
                                           static_cast<uint64_t>(static_cast<uint32_t>(ar[5])) << 32);
                break;
            case 4: fielddraw::DrawCharaShadow(c, g, rec, ar[0], ar[1], ar[2]); break;
            case 5:
                fielddraw::DrawChara(c, g, v, rec, static_cast<uint64_t>(static_cast<uint32_t>(ar[4])) |
                                                       static_cast<uint64_t>(static_cast<uint32_t>(ar[5])) << 32);
                break;
            default: return 6;
            }
            std::fwrite(ret, 4, 4, out);
            Put<uint32_t>(out, static_cast<uint32_t>(g.calls.size()));
            for (const auto &e : g.calls) std::fwrite(e.data(), 4, 13, out);
        }
        std::fwrite(c.w.anm, 1, 0xf0, out);
        std::fwrite(c.w.anm2, 1, 0xf0, out);
    }
    std::fclose(out);
    return 0;
}
