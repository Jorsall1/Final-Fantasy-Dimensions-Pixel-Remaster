// efc_cases.cpp -- the port side of tools/parity/emu_efc.py (Milestone 93): runs game/mtx_efc.cpp's effect player and
// BattleClass effect starters on the cases' arena and writes, per op, the return value and the outside-call log,
// then the arena bytes.
//
//   efc_cases [--canary] <cases.bin> <out.bin>
//
// cases.bin: "EFC1", u32 data size, the data area's bytes (at kData), u32 case count; per case: the arena (kArena
// bytes), s32 language, s32 active party count, u32 op count, (u32 op, u64 args[8]) x count.
// out.bin per case: per op u64 ret, u32 log count, (u32 kind, u64 a[4]) x count; the arena.
#include <cstdio>
#include <cstring>
#include <vector>

#include "game/mtx_efc.h"

using namespace ffd::mtx;

namespace {
constexpr uint64_t kBase = 0x60000000, kData = 0x61000000;
constexpr size_t kArena = 0x40000;
// The arena layout (emu_efc.py).
constexpr uint64_t kEfcMgr = kBase + 0x9000, kAnmMgr = kBase + 0x9030, kTex = kBase + 0x9400, kTm = kBase + 0x9800,
                   kRef = kBase + 0x9840, kItem = kBase + 0x9a00, kBAddr = kBase + 0xa000 - 0x7d80,
                   kHeap = kBase + 0x10000, kHeapEnd = kBase + 0x40000;
// Milestone 94: the object / particle managers and the magic records (emu_efc.py OBJ_MGR / PAR_MGR / MGC).
constexpr uint64_t kObjMgr = kBase + 0x9060, kParMgr = kBase + 0x9090, kMgc = kBase + 0xb400;
uint64_t g_efc_pack = 0, g_anm_pack = 0;

// Milestone 97: the graphics object (its +0x4ac / +0x5bc stores), the sprite manager and the float block of op 74
// (emu_efc.py G3D / SPR / FLT).
constexpr uint64_t kG3d = kBase + 0xc000, kFlt = kBase + 0xc700;

struct World : BtlEfcHost {
    bool real = false;  // op 60: the texture manager's reference work and the image loaders run the port
    static uint64_t P2(uint32_t lo, uint32_t hi) { return lo | static_cast<uint64_t>(hi) << 32; }
    std::vector<uint8_t> arena = std::vector<uint8_t>(kArena, 0);
    std::vector<uint8_t> *data = nullptr;
    uint64_t heap = kHeap;
    int32_t lang = 1, party = 0;
    std::vector<std::vector<uint64_t>> log;
    void Log(std::vector<uint64_t> v) {
        v.resize(5, 0);
        log.push_back(std::move(v));
    }
    uint8_t *At(uint64_t a, size_t n) {
        if (a >= kBase && a + n <= kBase + kArena) return &arena[a - kBase];
        if (a >= kData && a + n <= kData + data->size()) return &(*data)[a - kData];
        return nullptr;
    }
    const uint8_t *Read(uint64_t a, size_t n) override { return At(a, n); }
    uint8_t *Write(uint64_t a, size_t n) override { return a >= kBase && a + n <= kBase + kArena ? At(a, n) : nullptr; }
    uint64_t Malloc(int32_t n) override {  // the harness's zeroing bump heap (emu_efc.py's _MALLOC)
        const uint64_t size = n < 1 ? 1 : static_cast<uint64_t>(n);
        uint64_t a = 0;
        if (n >= 0 && heap + ((size + 15) & ~uint64_t{15}) <= kHeapEnd) {
            a = heap;
            heap += (size + 15) & ~uint64_t{15};
            std::memset(&arena[a - kBase], 0, size);
        }
        Log({1, static_cast<uint64_t>(static_cast<int64_t>(n)), a});
        return a;
    }
    void Free(uint64_t p) override { Log({2, p}); }
    void FreeReferenceWork(uint64_t mgr, uint64_t tex) override {
        if (real) return TexMgrFreeRef(*this, mgr, tex);
        Log({3, mgr, tex});
    }
    uint64_t EfcManager() override { return kEfcMgr; }
    uint64_t AnmManager() override { return kAnmMgr; }
    uint64_t EfcPack() override { return g_efc_pack; }
    uint64_t AnmPack() override { return g_anm_pack; }
    static uint64_t S(int32_t v) { return static_cast<uint64_t>(static_cast<int64_t>(v)); }
    uint64_t GetTexture(int32_t i) override {
        Log({4, S(i)});
        if (real) return TexMgrGet(*this, kTm, i);  // GetTexture @ 0x3d6674 (GLUE: Get on the game's manager)
        return i >= 0 && i < 8 ? kTex + 0x80 * static_cast<uint64_t>(i) : 0;
    }
    uint64_t TextureManager() override { return kTm; }
    void TexRelease(uint64_t t) override { Log({17, t}); }
    void ReadResourceImage(const char *name, int32_t slot) override {
        int a = 0, b = 0, c = 0;
        std::sscanf(name, "efcimg%d_%d_%d.dat", &a, &b, &c);
        Log({18, S(a), S(b), S(c), S(slot)});
    }
    int32_t ReadPackBufferImage(int32_t a, int32_t b, int32_t c) override {
        if (real) return BtlReadPackBufferImage(*this, a, b, c);
        Log({5, S(a), S(b), S(c)});
        const int32_t r = static_cast<int32_t>((static_cast<uint32_t>(a) * 3u + static_cast<uint32_t>(b)) & 0xffu) % 10;
        return r >= 8 ? -1 : r;
    }
    uint64_t ItemData(int32_t id) override {
        Log({6, S(id)});
        return id >= 1 && id <= 4 ? kItem + 0x60 * static_cast<uint64_t>(id - 1) : 0;
    }
    bool IsWeaponAnimeSetOK(int32_t a, int32_t b) override {
        Log({7, S(a), S(b)});
        return ((static_cast<uint32_t>(a) + static_cast<uint32_t>(b)) & 3u) != 0;
    }
    int32_t ReadWeaponImage(int32_t a, int32_t b) override {
        if (real) return BtlReadWeaponImage(*this, a, b);
        Log({8, S(a), S(b)});
        const uint32_t r = (static_cast<uint32_t>(a) + 2u * static_cast<uint32_t>(b)) & 7u;
        return r == 7 ? -1 : static_cast<int32_t>(r);
    }
    uint64_t TexRefGet(int32_t id) override {
        if (real) return TexMgrGetRef(*this, kTm, id);
        Log({9, S(id)});
        return (id & 3) == 0 ? 0 : kRef + 0x60 * static_cast<uint64_t>(id & 3);
    }
    uint64_t TexRefAlloc(int32_t id) override {
        if (real) return TexMgrAllocRef(*this, kTm, id);
        Log({10, S(id)});
        return (id & 4) ? kRef : 0;
    }
    void LoadCharaImage(int32_t slot, int32_t image) override { Log({11, S(slot), S(image)}); }
    void ReadResourceImageForICP(int32_t mon, int32_t slot) override { Log({12, S(mon), S(slot)}); }
    int32_t Language() override { return lang; }
    int32_t ActivePartyCount() override { return party; }
    uint8_t B8(uint32_t off) override {
        const uint8_t *p = At(kBAddr + off, 1);
        return p ? *p : 0;
    }
    int32_t B32(uint32_t off) override {
        int32_t v = 0;
        if (const uint8_t *p = At(kBAddr + off, 4)) std::memcpy(&v, p, 4);
        return v;
    }
    uint64_t B64(uint32_t off) override {
        uint64_t v = 0;
        if (const uint8_t *p = At(kBAddr + off, 8)) std::memcpy(&v, p, 8);
        return v;
    }
    uint64_t ObjManager() override { return kObjMgr; }
    uint64_t ParticleManager() override { return kParMgr; }
    void InitReferenceWork(int32_t n, int32_t m) override {
        if (real) return TexMgrInitRef(*this, kTm, n, m);
        Log({16, S(n), S(m)});
    }
    uint64_t MgcData(int32_t id) override {
        Log({13, S(id)});
        return kMgc + 0x58 * static_cast<uint64_t>(id & 7);
    }
    void CreatePaletteFade(int32_t pal, int32_t a, int32_t c, int32_t b) override { Log({14, S(pal), S(a), S(c), S(b)}); }
    static uint64_t P2(int32_t lo, int32_t hi) { return static_cast<uint32_t>(lo) | static_cast<uint64_t>(static_cast<uint32_t>(hi)) << 32; }
    void SetPaletteEvent(int32_t pal, int32_t mode, int32_t c, int32_t a, int32_t b, bool flag, int32_t delay) override {
        Log({15, P2(pal, mode), P2(c, a), P2(b, flag ? 1 : 0), S(delay)});
    }
};

template <typename T> bool Get(FILE *f, T *v) { return std::fread(v, sizeof(T), 1, f) == 1; }
uint32_t FBits(float f) {
    uint32_t v;
    std::memcpy(&v, &f, 4);
    return v;
}

// Milestone 97: MtxGraphics3D's calls as the emulator's hooks log them (emu_efc.py gfx_hooks).
struct LogGfx final : EfcGfx {
    World &w;
    explicit LogGfx(World &world) : w(world) {}
    static uint64_t S(int32_t v) { return static_cast<uint64_t>(static_cast<int64_t>(v)); }
    static uint64_t F2(float a, float b) { return FBits(a) | static_cast<uint64_t>(FBits(b)) << 32; }
    static uint64_t I2(int32_t a, int32_t b) { return static_cast<uint32_t>(a) | static_cast<uint64_t>(static_cast<uint32_t>(b)) << 32; }
    void PushMatrix() override { w.Log({30}); }
    void PopMatrix() override { w.Log({31}); }
    void Translate(float x, float y, float z) override { w.Log({32, FBits(x), FBits(y), FBits(z)}); }
    void Flip(int32_t f) override { w.Log({33, S(f)}); }
    void RotateRad(float r) override { w.Log({34, FBits(r)}); }
    void Scale(float x, float y, float z, float a) override { w.Log({35, F2(x, y), F2(z, a)}); }
    void SetBlendMode(int32_t b) override { w.Log({36, S(b)}); }
    void SetTransposeMatrix(float x, float y, float z, uint64_t mat) override {
        w.Log({37, FBits(x), FBits(y), FBits(z), mat});
    }
    void FillRect(int32_t x, int32_t y, int32_t ww, int32_t h) override { w.Log({38, S(x), S(y), S(ww), S(h)}); }
    void DrawRect(int32_t x, int32_t y, int32_t ww, int32_t h) override { w.Log({39, S(x), S(y), S(ww), S(h)}); }
    void FillCircle(int32_t x, int32_t y, float r, uint32_t c1, uint32_t c2, int32_t n) override {
        w.Log({40, I2(x, y), FBits(r), I2(static_cast<int32_t>(c1), static_cast<int32_t>(c2)), S(n)});
    }
    void DrawCircle(int32_t x, int32_t y, float r, int32_t n) override { w.Log({41, I2(x, y), FBits(r), S(n)}); }
    void ResetEnvColorMode() override { w.Log({42}); }
    void DrawImageEx(uint64_t tex, float x, float y, float ww, float h, float u, float v, float uw, float vh,
                     int32_t flip, uint32_t color, int32_t mode) override {
        w.Log({43, tex, F2(x, y), F2(ww, h), F2(u, v)});
        w.Log({44, F2(uw, vh), S(flip), color, S(mode)});
    }
    void SetColor(uint32_t c) override { std::memcpy(w.At(kG3d + 0x4ac, 4), &c, 4); }
    void SetEnvColor(const uint8_t *rec) override { std::memcpy(w.At(kG3d + 0x5bc, 0x24), rec, 0x24); }
};
float BitsF(uint64_t u) {
    const uint32_t v = static_cast<uint32_t>(u);
    float f;
    std::memcpy(&f, &v, 4);
    return f;
}
int32_t I(uint64_t v) { return static_cast<int32_t>(static_cast<uint32_t>(v)); }

// The harness-side pool set-up (op 50): the allocator's Create (Initialize each element, push it on the free list).
void PoolInit(World &w, uint64_t mgr, uint64_t base, int n, uint64_t stride, int kind) {
    std::memset(w.At(mgr, 0x20), 0, 0x18);
    for (int i = 0; i < n; ++i) {
        const uint64_t e = base + stride * static_cast<uint64_t>(i);
        uint8_t *p = w.At(e, stride);
        p[0] = 0;
        p[0x18] = 1;
        p[0x19] = 1;
        if (kind == 0)
            EfcInitialize(p);
        else
            AnmInitialize(p);
    }
    for (int i = 0; i < n; ++i) {
        const uint64_t e = base + stride * static_cast<uint64_t>(i);
        uint8_t *p = w.At(e, stride);
        uint64_t fr;
        std::memcpy(&fr, w.At(mgr + 0x10, 8), 8);
        std::memcpy(p + 8, &fr, 8);
        std::memset(p + 0x10, 0, 8);
        std::memcpy(w.At(mgr + 0x10, 8), &e, 8);
    }
}

uint64_t Run(World &w, uint32_t op, const uint64_t *g) {
    switch (op) {
        case 0: EfcEventInitialize(w.At(g[0], kEfcEventSize)); return 0;
        case 1: KfpInitialize(w.At(g[0], kKfpSize)); return 0;
        case 2: KfpCopy(w.At(g[0], kKfpSize), w.At(g[1], kKfpSize)); return 0;
        case 3: EfcDataInitialize(w.At(g[0], 0xc0)); return 0;
        case 4: EfcDataSetData(w.At(g[0], 0xc0), w, g[1], I(g[2])); return 0;
        case 5: EfcDataRelease(w, w.At(g[0], 0xc0)); return 0;
        case 6: return static_cast<uint32_t>(EfcDataCalcLoopFrame(w, g[0], I(g[1]), I(g[2])));
        case 7: return static_cast<uint32_t>(EfcDataCalcKeyIndex(w, g[0], I(g[1]), I(g[2])));
        case 8: {
            float x = 0, y = 0;
            EfcDataCalcAnchorPosition(w, g[0], static_cast<uint32_t>(g[1]), &x, &y);
            return FBits(x) | static_cast<uint64_t>(FBits(y)) << 32;
        }
        case 9: EfcDataSetKeyViewParam(w, g[0], g[1], I(g[2]), I(g[3]), I(g[4])); return 0;
        case 10: EfcDataSetKeyViewInterpolateParam(w, g[0], g[1], g[2], I(g[3]), I(g[4]), I(g[5])); return 0;
        case 11: EfcDataSetViewParam(w, g[0], g[1], I(g[2]), g[3], g[4], (g[5] & 1) != 0); return 0;
        case 12: EfcInitialize(w.At(g[0], kEfcSize)); return 0;
        case 13: EfcFinalize(w, g[0]); return 0;
        case 14: EfcRelease(w, g[0]); return 0;
        case 15: EfcSetEffectData(w, g[0], g[1], I(g[2])); return 0;
        case 16: EfcSetEffectDataD(w, g[0], g[1]); return 0;
        case 17: case 18: case 19: case 20: EfcSetSlot(w, g[0], I(g[1]), static_cast<int32_t>(op - 17), g[2]); return 0;
        case 21: EfcSetBaseObj(w, g[0], g[1]); return 0;
        case 22: EfcSetTargetObj(w, g[0], g[1]); return 0;
        case 23: EfcExec(w, g[0]); return 0;
        case 24: EfcManagerExec(w, g[0], g[1]); return 0;
        case 25: return EfcManagerIsPlaying(w, g[0]) ? 1 : 0;
        case 26: return EfcManagerIsNotCheckPlaying(w, g[0]) ? 1 : 0;
        case 27: return BtlEffectPlay(w, I(g[0]), I(g[1]), g[2], g[3], I(g[4]), I(g[5]), I(g[6]));
        case 28: return BtlEffectPlayAct(w, I(g[0]), I(g[1]), g[2], g[3], -1, I(g[4]));
        case 29: return BtlEffectPlayAct(w, I(g[0]), I(g[1]), g[2], g[3], I(g[4]), I(g[5]));
        case 30: BtlFreeEfcCtrl(w, g[0]); return 0;
        case 31: BtlSetEfcData(w, g[0], I(g[1]), I(g[2])); return 0;
        case 32: BtlEfcCtrlWorkExec(w, g[0]); return 0;
        case 33: return BtlPlayDamageEfc(w, g[0], (g[1] & 1) != 0);
        case 34: return BtlPlayMissEfc(w, g[0]);
        case 35: return BtlPlayStanEfc(w, g[0]);
        case 36: BtlPlayAttackMotion(w, g[0]); return 0;
        case 37: BtlPlayAttackEffect(w, g[0], (g[1] & 1) != 0); return 0;
        case 38: return FBits(SinToDeg(BitsF(g[0])));
        case 39: return FBits(CosToDeg(BitsF(g[0])));
        case 40: {
            float c[4];
            Color4fFromRGBA(c, static_cast<uint32_t>(g[1]));
            std::memcpy(w.At(g[0], 16), c, 16);
            return 0;
        }
        case 41: BtlPlayMagicStartEffect(w, g[0], I(g[1])); return 0;
        case 42: BtlPlayTargetMagicEffect(w, g[0], g[1], (g[2] & 1) != 0); return 0;
        case 43: BtlPlayActionEffect(w, I(g[0]), g[1], g[2], I(g[3])); return 0;
        case 44: BtlSetTargetPalRotate(w, I(g[0])); return 0;
        case 45: BtlInitEffectWork(w, I(g[0])); return 0;
        case 46: BtlReleaseEffectWork(w); return 0;
        case 47: case 48: ParticleInitialize(w.At(g[0], kParticleSize)); return 0;
        case 49: ObjFinalize(w, w.At(g[0], kObjSize)); return 0;
        case 50: PoolInit(w, g[0], g[1], I(g[2]), g[3], I(g[4])); return 0;
        case 51: std::memcpy(w.At(g[0], 4), &g[1], 4); return 0;  // a word poke
        // Milestone 97
        case 60: w.real = true; return 0;
        case 61: return TexMgrGet(w, g[0], I(g[1]));
        case 62: return TexMgrAllocRef(w, g[0], I(g[1]));
        case 63: return TexMgrGetRef(w, g[0], I(g[1]));
        case 64: TexMgrFreeRef(w, g[0], g[1]); return 0;
        case 65: TexMgrInitRef(w, g[0], I(g[1]), I(g[2])); return 0;
        case 66: TexInitRef(w, g[0]); return 0;
        case 67: return static_cast<uint32_t>(BtlReadPackBufferImage(w, I(g[0]), I(g[1]), I(g[2])));
        case 68: return static_cast<uint32_t>(BtlReadWeaponImage(w, I(g[0]), I(g[1])));
        case 69: { LogGfx lg(w); EfcDraw(w, lg, g[0], g[2]); return 0; }
        case 70: { LogGfx lg(w); EfcManagerDraw(w, lg, g[0], g[2]); return 0; }
        case 71: { LogGfx lg(w); EfcManagerDraw(w, lg, kEfcMgr, g[1]); return 0; }  // BattleClass::EfcCtrlWorkDraw
        case 72: SprReset(w, g[0]); return 0;
        case 73: SprSort(w, g[0]); return 0;
        case 74: {
            float f[8];
            std::memcpy(f, w.At(kFlt, 32), 32);
            return SprSetTexture(w, g[0], g[1], f, I(g[2]), I(g[3]), I(g[4]), I(g[5])) ? 1 : 0;
        }
        case 75: case 76: case 77: return SprSetNode(w, g[0], static_cast<int32_t>(op - 73), g[1], I(g[2])) ? 1 : 0;
        case 78: SprSetManager(w, g[0], I(g[1]), g[2]); return 0;
        case 79: { LogGfx lg(w); SprDefaultSink sk(w, lg); SprDraw(w, sk, g[0]); return 0; }
        default: return 0;
    }
}
}  // namespace

int main(int argc, char **argv) {
    int a = 1;
    if (a < argc && !std::strcmp(argv[a], "--canary")) {
        g_efc_canary = true;
        ++a;
    } else if (a < argc && !std::strcmp(argv[a], "--canary-draw")) {  // Milestone 97
        g_efcdraw_canary = true;
        ++a;
    }
    if (argc - a != 2) {
        std::fprintf(stderr, "usage: efc_cases [--canary] cases.bin out.bin\n");
        return 2;
    }
    FILE *in = std::fopen(argv[a], "rb"), *out = std::fopen(argv[a + 1], "wb");
    if (!in || !out) return 2;
    char magic[4];
    uint32_t dsize = 0, ncases = 0;
    uint64_t packs[2];
    if (std::fread(magic, 1, 4, in) != 4 || std::memcmp(magic, "EFC1", 4) || !Get(in, &dsize)) return 3;
    std::vector<uint8_t> data(dsize);
    if (std::fread(data.data(), 1, dsize, in) != dsize || std::fread(packs, 8, 2, in) != 2 || !Get(in, &ncases))
        return 3;
    g_efc_pack = packs[0];
    g_anm_pack = packs[1];
    for (uint32_t c = 0; c < ncases; ++c) {
        World w;
        w.data = &data;
        uint32_t nops = 0;
        if (std::fread(w.arena.data(), 1, kArena, in) != kArena || !Get(in, &w.lang) || !Get(in, &w.party) ||
            !Get(in, &nops))
            return 4;
        for (uint32_t i = 0; i < nops; ++i) {
            uint32_t op = 0;
            uint64_t g[8];
            if (!Get(in, &op) || std::fread(g, 8, 8, in) != 8) return 4;
            w.log.clear();
            const uint64_t ret = Run(w, op, g);
            const uint32_t n = static_cast<uint32_t>(w.log.size());
            std::fwrite(&ret, 8, 1, out);
            std::fwrite(&n, 4, 1, out);
            for (const auto &l : w.log) {
                const uint32_t kind = static_cast<uint32_t>(l[0]);
                std::fwrite(&kind, 4, 1, out);
                std::fwrite(&l[1], 8, 4, out);
            }
        }
        std::fwrite(w.arena.data(), 1, kArena, out);
    }
    return 0;
}
