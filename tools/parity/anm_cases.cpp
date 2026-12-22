// anm_cases.cpp -- the port side of tools/parity/emu_anm.py (Milestone 91): runs game/mtx_anm.cpp's MtxAnmCtrl /
// MtxAnmData / MtxObjCtrl / manager ports on the cases' arena and writes, per op, the return value and the
// MtxGraphics3D call log, then the arena bytes and the _MALLOC / _FREE log.
//
//   anm_cases [--canary] <cases.bin> <out.bin>
//
// cases.bin: "ANM1", u32 data size, the data area's bytes (at kData), u32 case count; per case: u32 write count,
// (u32 arena offset, u32 n, n bytes) x count, u32 op count, (u32 op, u64 args[8]) x count.
// out.bin per case: per op u64 ret, u32 log count, (u32 kind, u32 w[12]) x count; u32 heap-log count, (u32 kind,
// u64 v) x count; the arena (kArena bytes).
#include <cstdio>
#include <cstring>
#include <vector>

#include "game/mtx_anm.h"

using namespace ffd::mtx;

namespace {
constexpr uint64_t kBase = 0x60000000, kData = 0x61000000;
constexpr size_t kArena = 0x3000;
constexpr uint64_t kHeap = kBase + 0x1000, kHeapEnd = kBase + 0x2000;

struct World : Host {
    std::vector<uint8_t> arena = std::vector<uint8_t>(kArena, 0);
    std::vector<uint8_t> data;
    uint64_t heap = kHeap;
    std::vector<std::pair<uint32_t, uint64_t>> heap_log;
    uint8_t *At(uint64_t a, size_t n) {
        if (a >= kBase && a + n <= kBase + kArena) return &arena[a - kBase];
        if (a >= kData && a + n <= kData + data.size()) return &data[a - kData];
        return nullptr;
    }
    const uint8_t *Read(uint64_t a, size_t n) override { return At(a, n); }
    uint8_t *Write(uint64_t a, size_t n) override { return a >= kBase && a + n <= kBase + kArena ? At(a, n) : nullptr; }
    uint64_t Malloc(int32_t n) override {  // the harness's bump heap (emu_anm.py's _MALLOC)
        const uint64_t size = n < 1 ? 1 : static_cast<uint64_t>(n);
        uint64_t a = 0;
        if (n >= 0 && heap + ((size + 15) & ~uint64_t{15}) <= kHeapEnd) {
            a = heap;
            heap += (size + 15) & ~uint64_t{15};
        }
        heap_log.emplace_back(1, a);
        return a;
    }
    void Free(uint64_t p) override { heap_log.emplace_back(2, p); }
};

struct Log : AnmGfx {
    std::vector<std::vector<uint32_t>> calls;
    static uint32_t F(float f) {
        uint32_t v;
        std::memcpy(&v, &f, 4);
        return v;
    }
    void Add(std::vector<uint32_t> v) {
        v.resize(13, 0);
        calls.push_back(std::move(v));
    }
    void PushMatrix() override { Add({1}); }
    void PopMatrix() override { Add({2}); }
    void Translate(float x, float y, float z) override { Add({3, F(x), F(y), F(z)}); }
    void Flip(int32_t f) override { Add({4, static_cast<uint32_t>(f)}); }
    void RotateRad(float r) override { Add({5, F(r)}); }
    void Scale(float x, float y, float z, float w) override { Add({6, F(x), F(y), F(z), F(w)}); }
    void DrawImageEx(uint64_t tex, float x, float y, float w, float h, float u, float v, float uw, float vh,
                     int32_t flip, uint32_t color, int32_t mode) override {
        Add({7, static_cast<uint32_t>(tex), F(x), F(y), F(w), F(h), F(u), F(v), F(uw), F(vh), static_cast<uint32_t>(flip),
             color, static_cast<uint32_t>(mode)});
    }
};

template <typename T> bool Get(FILE *f, T *v) { return std::fread(v, sizeof(T), 1, f) == 1; }

float FAt(World &w, uint64_t a) {
    float v = 0;
    if (const uint8_t *p = w.Read(a, 4)) std::memcpy(&v, p, 4);
    return v;
}
uint64_t PAt(World &w, uint64_t a) {
    uint64_t v = 0;
    if (const uint8_t *p = w.Read(a, 8)) std::memcpy(&v, p, 8);
    return v;
}
// The manager's linked list (head [mgr], next [x + 8]), at most 16 entries.
std::vector<uint8_t *> List(World &w, uint64_t mgr) {
    std::vector<uint8_t *> out;
    for (uint64_t p = PAt(w, mgr); p && out.size() < 16; p = PAt(w, p + 8)) {
        uint8_t *q = w.At(p, kObjSize);
        if (!q) q = w.At(p, kAnmSize);
        if (!q) break;
        out.push_back(q);
    }
    return out;
}
}  // namespace

int main(int argc, char **argv) {
    int a = 1;
    if (a < argc && !std::strcmp(argv[a], "--canary")) {
        g_anm_canary = true;
        ++a;
    }
    if (argc - a != 2) {
        std::fprintf(stderr, "usage: anm_cases [--canary] cases.bin out.bin\n");
        return 2;
    }
    FILE *in = std::fopen(argv[a], "rb"), *out = std::fopen(argv[a + 1], "wb");
    if (!in || !out) return 2;
    char magic[4];
    uint32_t dsize = 0, ncases = 0;
    if (std::fread(magic, 1, 4, in) != 4 || std::memcmp(magic, "ANM1", 4) || !Get(in, &dsize)) return 3;
    std::vector<uint8_t> data(dsize);
    if (std::fread(data.data(), 1, dsize, in) != dsize || !Get(in, &ncases)) return 3;
    for (uint32_t c = 0; c < ncases; ++c) {
        World w;
        w.data = data;
        uint32_t nw = 0;
        if (!Get(in, &nw)) return 4;
        for (uint32_t i = 0; i < nw; ++i) {
            uint32_t off = 0, n = 0;
            if (!Get(in, &off) || !Get(in, &n) || off + n > kArena) return 4;
            if (std::fread(&w.arena[off], 1, n, in) != n) return 4;
        }
        uint32_t nops = 0;
        if (!Get(in, &nops)) return 4;
        for (uint32_t i = 0; i < nops; ++i) {
            uint32_t op = 0;
            uint64_t g[8];
            if (!Get(in, &op) || std::fread(g, 8, 8, in) != 8) return 4;
            Log lg;
            uint64_t ret = 0;
            uint8_t *x0 = w.At(g[0], 0x10);
            auto P = [&](uint64_t p, size_t n) -> uint8_t * { return p ? w.At(p, n) : nullptr; };
            const int32_t i1 = static_cast<int32_t>(g[1]), i2 = static_cast<int32_t>(g[2]);
            switch (op) {
            case 0: AnmInitialize(x0); break;
            case 1: AnmFinalize(w, x0); break;
            case 2: AnmRelease(w, x0); break;
            case 3: AnmSetAnimeData(w, x0, g[1], i2); break;
            case 4: AnmSetAnimeDataD(w, x0, P(g[1], kAnmDataSize)); break;
            case 5: AnmCopyAnimeData(w, x0, P(g[1], kAnmSize)); break;
            case 6: AnmSetParentData(w, x0, P(g[1], kAnmSize)); break;
            case 7: AnmSetImageList(w, x0, i1, g[2]); break;
            case 8: AnmSetAnimeID(x0, i1); break;
            case 9: AnmExec(x0); break;
            case 10: AnmDraw(w, lg, x0); break;
            case 11: AnmManagerExec(List(w, g[0])); break;
            case 12: ObjInitialize(x0); break;
            case 13: ObjUpdateParam(x0); break;
            case 14: ObjExec(x0); break;
            case 15: ObjDraw(w, lg, x0); break;
            case 16: ObjManagerExec(List(w, g[0])); break;
            case 17: {
                std::vector<const uint8_t *> l;
                for (uint8_t *q : List(w, g[0])) l.push_back(q);
                ret = ObjManagerIsMoving(l) ? 1 : 0;
                break;
            }
            case 18: AnmDataInitialize(x0); break;
            case 19: AnmDataSetData(w, x0, g[1], i2); break;
            case 20: AnmDataSetDataRef(x0, P(g[1], kAnmDataSize)); break;
            case 21: ret = static_cast<uint32_t>(AnmDataCalcLoopFrame(w, x0, i1, i2)); break;
            case 22: ret = static_cast<uint32_t>(AnmDataCalcFrameIndex(w, x0, i1, i2)); break;
            case 23:
                AnmDataDraw(w, lg, x0, g[1], i2, static_cast<int32_t>(g[3]), FAt(w, g[4]), FAt(w, g[4] + 4),
                            FAt(w, g[4] + 8), static_cast<int32_t>(g[5]), static_cast<uint32_t>(g[6]));
                break;
            case 24: ret = Color4fToRGBA(x0); break;
            case 25: Color4bMul(x0, P(g[1], 4)); break;
            case 26: Vector3Add(x0, P(g[1], 12)); break;
            default: return 5;
            }
            std::fwrite(&ret, 8, 1, out);
            const uint32_t n = static_cast<uint32_t>(lg.calls.size());
            std::fwrite(&n, 4, 1, out);
            for (const auto &v : lg.calls) std::fwrite(v.data(), 4, 13, out);
        }
        const uint32_t nh = static_cast<uint32_t>(w.heap_log.size());
        std::fwrite(&nh, 4, 1, out);
        for (const auto &[k, v] : w.heap_log) {
            std::fwrite(&k, 4, 1, out);
            std::fwrite(&v, 8, 1, out);
        }
        std::fwrite(w.arena.data(), 1, kArena, out);
    }
    std::fclose(out);
    return 0;
}
