// fieldefc_cases.cpp -- the port side of tools/parity/emu_fieldefc.py (Milestone 104): game/field_effect.cpp (the field
// effects, the background layer anime, the far backdrop) on a shared memory image, game/field_load.cpp and
// fs::ParseMapInfo on the shipped data.
//
// usage: fieldefc_cases [--canary] <data.bin> <cases.bin> <out.bin>   (layouts: emu_fieldefc.py)
//
// This software may be modified and distributed under the terms of the MIT license.
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "fs/map_data.h"
#include "game/field_effect.h"
#include "game/field_load.h"

namespace fe = ffd::game::fieldefc;
namespace fl = ffd::game::fieldload;
namespace mtx = ffd::mtx;

namespace {

constexpr uint64_t kG = 0x10000000, kF = kG + 0x350d0, kB = kG + 0x44d80, kGEnd = kG + 0x4e000;
constexpr uint64_t kBase = 0x60000000, kArena = 0x80000, kData = 0x61000000;
constexpr uint64_t kEfcMgr = kBase + 0x9000, kAnmMgr = kBase + 0x9030, kObjMgr = kBase + 0x9060, kParMgr = kBase + 0x9090,
                   kTex = kBase + 0x9400, kRef = kBase + 0x9840, kItem = kBase + 0x9a00, kFconst = kBase + 0xb000,
                   kHeap = kBase + 0x10000, kHeapEnd = kBase + 0x60000;

std::vector<uint8_t> g_data;  // the data block (DATA)
uint64_t g_addr[4];           // btlefc_sp.dat, btlanm_sp.dat, feanm.dat, feefc.dat
uint32_t g_capk, g_form, g_form2;  // capk.dat / form.bin / the synthetic form.bin's offsets in the block

std::vector<uint8_t> in;
size_t ip = 0;
std::vector<uint8_t> out;
template <class T> T Get() {
    T v;
    if (ip + sizeof(T) > in.size()) {
        std::fprintf(stderr, "fieldefc_cases: input ends early\n");
        std::exit(3);
    }
    std::memcpy(&v, &in[ip], sizeof(T));
    ip += sizeof(T);
    return v;
}
void Raw(const void *p, size_t n) {
    const auto *b = static_cast<const uint8_t *>(p);
    out.insert(out.end(), b, b + n);
}
template <class T> void Put(T v) { Raw(&v, sizeof(T)); }
void P32(int32_t v) { Put<int32_t>(v); }

int64_t FB(float f) {
    uint32_t v;
    std::memcpy(&v, &f, 4);
    return v;
}

struct World final : fe::Host, fe::Gfx {
    std::vector<uint8_t> g = std::vector<uint8_t>(kGEnd - kF, 0), a = std::vector<uint8_t>(kArena, 0);
    uint64_t heap = kHeap;
    std::vector<float> fl;
    size_t fi = 0;
    uint32_t colour = 0;
    std::vector<std::array<int64_t, 6>> log;
    void L(int64_t k, int64_t v0 = 0, int64_t v1 = 0, int64_t v2 = 0, int64_t v3 = 0, int64_t v4 = 0) {
        log.push_back({k, v0, v1, v2, v3, v4});
    }
    float Next() { return fl.empty() ? 0.f : fl[fi++ % fl.size()]; }
    uint8_t *At(uint64_t p, size_t n) {
        if (p >= kF && p + n <= kGEnd) return &g[p - kF];
        if (p >= kBase && p + n <= kBase + kArena) return &a[p - kBase];
        return nullptr;
    }
    const uint8_t *Read(uint64_t p, size_t n) override {
        if (p >= kData && p + n <= kData + g_data.size()) return &g_data[p - kData];
        return At(p, n);
    }
    uint8_t *Write(uint64_t p, size_t n) override { return At(p, n); }
    uint64_t Malloc(int32_t n) override {
        const uint64_t size = n < 1 ? 1 : static_cast<uint64_t>(n);
        uint64_t p = 0;
        if (n >= 0 && heap + ((size + 15) & ~uint64_t{15}) <= kHeapEnd) {
            p = heap;
            heap += (size + 15) & ~uint64_t{15};
            std::memset(&a[p - kBase], 0, size);
        }
        L(1, n, static_cast<int64_t>(p));
        return p;
    }
    void Free(uint64_t p) override { L(2, static_cast<int64_t>(p)); }
    void FreeReferenceWork(uint64_t mgr, uint64_t tex) override {
        L(3, static_cast<int64_t>(mgr), static_cast<int64_t>(tex));
    }
    uint64_t EfcManager() override { return kEfcMgr; }
    uint64_t AnmManager() override { return kAnmMgr; }
    uint64_t ObjManager() override { return kObjMgr; }
    uint64_t ParticleManager() override { return kParMgr; }
    uint64_t EfcPack() override { return g_addr[0]; }
    uint64_t AnmPack() override { return g_addr[1]; }
    uint64_t FieldAnimeFile() override { return g_addr[2]; }
    uint64_t FieldEffectFile() override { return g_addr[3]; }
    uint64_t GetTexture(int32_t i) override {
        L(4, i);
        return kTex + 0x80 * static_cast<uint64_t>(i & 7);
    }
    int32_t ReadPackBufferImage(int32_t x, int32_t b, int32_t c) override {
        L(5, x, b, c);
        const int32_t r = static_cast<int32_t>((static_cast<uint32_t>(x) * 3u + static_cast<uint32_t>(b)) & 0xffu) % 10;
        return r >= 8 ? -1 : r;
    }
    uint64_t ItemData(int32_t id) override {
        L(6, id);
        return id >= 1 && id <= 4 ? kItem + 0x60 * static_cast<uint64_t>(id - 1) : 0;
    }
    bool IsWeaponAnimeSetOK(int32_t x, int32_t b) override {
        L(7, x, b);
        return ((static_cast<uint32_t>(x) + static_cast<uint32_t>(b)) & 3u) != 0;
    }
    int32_t ReadWeaponImage(int32_t x, int32_t b) override {
        L(8, x, b);
        const uint32_t r = (static_cast<uint32_t>(x) + 2u * static_cast<uint32_t>(b)) & 7u;
        return r == 7 ? -1 : static_cast<int32_t>(r);
    }
    uint64_t TexRefGet(int32_t id) override {
        L(9, id);
        return (id & 3) == 0 ? 0 : kRef + 0x60 * static_cast<uint64_t>(id & 3);
    }
    uint64_t TexRefAlloc(int32_t id) override {
        L(10, id);
        return (id & 4) ? kRef : 0;
    }
    void LoadCharaImage(int32_t s, int32_t image) override { L(11, s, image); }
    void ReadResourceImageForICP(int32_t mon, int32_t s) override { L(12, mon, s); }
    void InitReferenceWork(int32_t n, int32_t m) override { L(16, n, m); }
    int32_t Language() override { return lang; }
    int32_t lang = 1;
    uint8_t B8(uint32_t off) override { return Rd<uint8_t>(kB + off); }
    int32_t B32(uint32_t off) override { return Rd<int32_t>(kB + off); }
    uint64_t B64(uint32_t off) override { return Rd<uint64_t>(kB + off); }
    template <class T> T Rd(uint64_t p) {
        T v{};
        if (const uint8_t *q = Read(p, sizeof(T))) std::memcpy(&v, q, sizeof(T));
        return v;
    }
    // fieldefc::Host
    uint64_t Field() override { return kF; }
    uint64_t Btl() override { return kB; }
    const uint8_t *FieldConstant() override { return At(kFconst, 0x200); }
    void SetTriggerEffectEnd(int32_t i) override { L(20, i); }
    uint64_t CharaOfEventID(int32_t id) override {
        L(21, id);
        return kF + 0xc68 + 0xc8 * static_cast<uint64_t>(id & 63);
    }
    void ReadFieldImage(int32_t image, int32_t palette, int32_t s) override { L(22, image, palette, s); }
    // fieldefc::Gfx
    void SetDepthTest(bool on) override { L(30, on); }
    void PushMatrix() override { L(31); }
    void PopMatrix() override { L(32); }
    void Translate(float x, float y, float z) override { L(33, FB(x), FB(y), FB(z)); }
    void Scale(float x, float y, float z, float w) override { L(34, FB(x), FB(y), FB(z), FB(w)); }
    void UnProject(float *v) override {
        L(35, FB(v[0]), FB(v[1]), FB(v[2]));
        for (int i = 0; i < 3; ++i) v[i] = Next();
    }
    void UnProjectRatio(const float *v, float *o) override {
        L(36, FB(v[0]), FB(v[1]), FB(v[2]));
        for (int i = 0; i < 4; ++i) o[i] = Next();
    }
    int32_t GetDestinationHeight() override {
        L(37);
        return 384;
    }
    float ProjectX(const float *p, const float *r) override {
        L(38, FB(p[0]) | FB(p[1]) << 32, FB(r[0]) | FB(r[1]) << 32, FB(r[2]) | FB(r[3]) << 32);
        const float x = Next();
        Next();
        return x;
    }
    void DrawAnime(uint64_t p) override {
        L(39, static_cast<int64_t>(p), Rd<uint32_t>(p + 0x48), Rd<uint32_t>(p + 0x4c), Rd<uint8_t>(p + 0xb4));
    }
    void DrawObj(uint64_t o) override { L(40, static_cast<int64_t>(o)); }
    void SetColor(uint32_t c) override { colour = c; }
    void FillRect(int32_t x, int32_t y, int32_t w, int32_t h) override { L(41, x, y, w, h, colour); }
};

void Pool(World &w, uint64_t mgr, uint64_t base, int32_t n, uint64_t stride, int kind) {
    std::memset(w.At(mgr, 0x18), 0, 0x18);
    for (int32_t i = 0; i < n; ++i) {
        const uint64_t e = base + stride * static_cast<uint64_t>(i);
        uint8_t *p = w.At(e, stride);
        p[0] = 0;
        p[0x18] = p[0x19] = 1;
        if (kind == 0) mtx::EfcInitialize(p);
        else if (kind == 1) mtx::AnmInitialize(p);
        else mtx::ObjInitialize(p);
    }
    for (int32_t i = 0; i < n; ++i) {
        const uint64_t e = base + stride * static_cast<uint64_t>(i);
        uint8_t *p = w.At(e, stride);
        std::memcpy(p + 8, w.At(mgr + 0x10, 8), 8);
        std::memset(p + 0x10, 0, 8);
        std::memcpy(w.At(mgr + 0x10, 8), &e, 8);
    }
    std::memcpy(w.At(mgr + 0x18, 4), &n, 4);
    std::memcpy(w.At(mgr + 0x20, 8), &base, 8);
}

void CaseImage() {
    World w;
    w.lang = Get<int32_t>();
    const int32_t np = Get<int32_t>();
    for (int32_t i = 0; i < np; ++i) {
        const uint64_t at = Get<uint64_t>();
        const uint32_t n = Get<uint32_t>();
        if (uint8_t *p = w.At(at, n)) std::memcpy(p, &in[ip], n);
        ip += n;
    }
    const int32_t nf = Get<int32_t>();
    for (int32_t i = 0; i < nf; ++i) w.fl.push_back(Get<float>());
    const int32_t nops = Get<int32_t>();
    for (int32_t k = 0; k < nops; ++k) {
        const int32_t op = Get<int32_t>();
        int64_t q[12];
        for (auto &x : q) x = Get<int64_t>();
        uint8_t line[24];
        for (auto &x : line) x = Get<uint8_t>();
        int32_t i[12];
        uint64_t u[12];
        for (int j = 0; j < 12; ++j) i[j] = static_cast<int32_t>(q[j]), u[j] = static_cast<uint64_t>(q[j]);
        int32_t wait[6] = {0x5a5a5a5a, 0x5a5a5a5a, 0x5a5a5a5a, 0x5a5a5a5a, 0x5a5a5a5a, 0x5a5a5a5a};
        int64_t r = 0;
        w.log.clear();
        switch (op) {
            case 0: Pool(w, u[0], u[1], i[2], u[3], i[4]); break;
            case 1: fe::InitEffect(w); break;
            case 2: fe::InitEffectInfos(w); break;
            case 3: fe::ReleaseEffect(w); break;
            case 4: fe::MoveEffect(w); break;
            case 5: fe::UpdateEffectsActive(w); break;
            case 6: fe::DrawEffect(w, w); break;
            case 7: fe::MoveScriptEffect(w, line, wait); break;
            case 8: r = static_cast<int64_t>(fe::AddEffect5(w, i[0], i[1], i[2], i[3], i[4])); break;
            case 9: r = fe::GetEmptyEffectActorIndex(w); break;
            case 10: r = fe::GetEmptyEffectActorIndex(w, i[0]); break;
            case 11: r = static_cast<int64_t>(fe::GetEffectActor(w, i[0])); break;
            case 12: r = fe::GetEffectActorState(w, u[0]); break;
            case 13: r = static_cast<int64_t>(fe::GetEffectInfoOfObserveID(w, i[0])); break;
            case 14: fe::SetEffectActor(w, u[0], i[1], i[2]); break;
            case 15:
                r = fe::IsEffectObjectActorActive(w, w.Rd<uint64_t>(u[0]), w.Rd<uint64_t>(u[1])) ? 1 : 0;
                break;
            case 16: fe::ReleaseEffectActor(w, w.Rd<uint64_t>(u[0]), u[1]); break;
            case 17: r = static_cast<int64_t>(fe::AllocObjCtrl(w)); break;
            case 18: fe::FreeObjCtrl(w, u[0]); break;
            case 20: fe::InitResourceInfo(w); break;
            case 21: fe::LoadResource(w); break;
            case 22: fe::ReleaseResource(w); break;
            case 23: r = fe::LoadResourceImage(w, i[0], i[1]); break;
            case 30: fe::InitBGLayerAnime(w); break;
            case 31: fe::ReleaseBGLayerAnime(w); break;
            case 32: case 42: fe::LoadAnimeImages(w, i[0], i[1]); break;
            case 33: fe::SetBGLayerAnime(w, i[0], i[1]); break;
            case 34: fe::LoadBGLayerAnime(w, i[0], i[1]); break;
            case 35: fe::MoveBGLayerAnime(w); break;
            case 36: fe::DrawBGLayerAnime(w, w); break;
            case 40: fe::InitFar(w); break;
            case 41: fe::ReleaseFar(w); break;
            case 43: fe::SetFarAnime(w, i[0], i[1]); break;
            case 44: fe::LoadFar(w, i[0], i[1]); break;
            case 45: fe::MoveFar(w); break;
            case 46: fe::MoveFarAnime(w); break;
            case 47: fe::DrawFar(w, w); break;
            case 48: r = static_cast<int64_t>(fe::GetFarAnime(w, i[0])); break;
            case 49: r = fe::GetFarAnimeLayerCount(w); break;
            case 50: fe::DrawFarOfFore(w, w, w.Rd<uint64_t>(kF + 0xdb08), i[0], i[1], i[2]); break;
            case 51: fe::DrawFarOfBack(w, w, w.Rd<uint64_t>(kF + 0xdb00)); break;
            case 60: std::memcpy(w.At(u[0], 4), &i[1], 4); break;
            case 61: {
                const uint64_t x = w.Rd<uint64_t>(kEfcMgr);
                if (i[0] < 0) {
                    std::memset(w.At(x + 0x54, 4), 0, 4);
                } else if (i[0] < w.Rd<int32_t>(x + 0x54)) {
                    const uint64_t o = w.Rd<uint64_t>(u[1] + 0x648);
                    std::memcpy(w.At(w.Rd<uint64_t>(x + 0x100) + 0x18 + 0x20 * u[0], 8), &o, 8);
                }
                break;
            }
            default: break;
        }
        Put<int64_t>(r);
        Raw(wait, 24);
        P32(static_cast<int32_t>(w.log.size()));
        for (const auto &e : w.log) Raw(e.data(), 48);
    }
    Raw(w.g.data(), w.g.size());
    Raw(w.a.data(), w.a.size());
}

void PutEncount(const fl::Encount &e) {
    for (int32_t v : e.w) P32(v);
    P32(e.count);
    for (const auto &r : e.enemy)
        for (int32_t v : r) P32(v);
    P32(e.auto_off);
    P32(e.script);
    P32(e.formation);
    P32(e.guests);
    P32(static_cast<int32_t>(e.guest.size()));
    for (const auto &r : e.guest) P32(r[0]), P32(r[0] == -1 ? 0 : r[1]);
}

void CaseEncount() {
    struct H final : fl::EncountHost {
        int32_t scenario = 0, party = 5, battle = 0;
        std::array<int32_t, 16> var{};
        std::vector<int32_t> log;
        int32_t ReferenceIndex(bool v, int32_t n) override { return v ? var[static_cast<size_t>(n & 15)] : n; }
        int32_t ReferenceBattle(int32_t a, int32_t b, int32_t c) override {
            log.insert(log.end(), {a, b, c});
            return battle;
        }
        void LoadFormation(fl::Encount &e, int32_t id) override {
            fl::LoadFormation(e, &g_data[scenario >= 100 ? g_form2 : g_form], scenario % 100, id, party);
        }
    } h;
    const int32_t mode = Get<int32_t>();
    h.scenario = Get<int32_t>();
    h.party = Get<int32_t>();
    h.battle = Get<int32_t>();
    for (auto &v : h.var) v = Get<int32_t>();
    uint8_t line[24];
    for (auto &x : line) x = Get<uint8_t>();
    fl::Encount e;
    e.w.fill(0x11);
    e.script = 0x77;
    std::array<int32_t, 9> work{};
    if (mode == 0) fl::ScriptEncount(h, line, e, work);
    else h.LoadFormation(e, line[0] << 8 | line[1]);
    PutEncount(e);
    for (int32_t v : work) P32(v);
    P32(static_cast<int32_t>(h.log.size()));
    for (int32_t v : h.log) P32(v);
}

void CaseMapChange() {
    struct H final : fl::MapChangeHost {
        int32_t main = 0;
        std::vector<int32_t> log;
        bool ModeCheck(int32_t m) override { return log.insert(log.end(), {1, m, 0, 0}), main == m; }
        void ModeChange(int32_t m) override { log.insert(log.end(), {2, m, 0, 0}); }
        void SetWipe(int32_t a, int32_t b, int32_t c) override { log.insert(log.end(), {3, a, b, c}); }
    } h;
    const int32_t op = Get<int32_t>();
    h.main = Get<int32_t>();
    int32_t a[5], p[4];
    for (auto &x : a) x = Get<int32_t>();
    for (auto &x : p) x = Get<int32_t>();
    const int32_t map = Get<int32_t>(), wipe = Get<int32_t>();
    fl::MapChange m;
    m.mode = m.param = 0x55;
    switch (op) {
        case 0: case 1: fl::SetMapChangeSelect(h, m, a[0], wipe != 0); break;
        case 2: fl::SetMapChangeSelect(h, m, a[0], a[1], a[2], a[3], a[4]); break;
        case 3: fl::SetMapChangeLoad(h, m, a[0], a[1], a[2], a[3], a[4]); break;
        case 4: fl::SetMapChangeContinue(h, m, a[0], a[1], a[2], a[3], a[4]); break;
        case 5: fl::SetMapChangeReload(h, m, a[0]); break;
        case 6: fl::FieldMapLoad(h, m, map, p); break;
        default: fl::FieldMapContinue(h, m, map, p); break;
    }
    for (int32_t v : m.w) P32(v);
    P32(m.mode);
    P32(m.param);
    P32(static_cast<int32_t>(h.log.size()));
    for (int32_t v : h.log) P32(v);
}

void CaseChipAttr() {
    const int32_t slot = Get<int32_t>(), block = Get<int32_t>();
    std::vector<fl::ChipAttr> v;
    std::array<int32_t, 4> t{};
    fl::LoadChipAttribute(&g_data[g_capk], slot, block, v, t);
    for (int32_t x : t) P32(x);
    for (const auto &a : v)
        for (int32_t x : a.w) P32(x);
}

void CaseChipImage() {
    struct H final : fl::ChipHost {
        int32_t exists = 0;
        std::vector<int32_t> log;
        bool FileExists(int32_t i, int32_t p) override { return log.insert(log.end(), {1, i, p, 0}), exists != 0; }
        void LoadTexture(int32_t s, int32_t i, int32_t p, bool plain) override {
            log.insert(log.end(), {2, s, i, plain ? -1 : p});
        }
    } h;
    const int32_t n = Get<int32_t>();
    fl::ChipImage c[2];
    for (auto &x : c) x.image = Get<int32_t>(), x.palette = Get<int32_t>(), x.w8 = Get<int32_t>(), x.disposed = Get<int32_t>();
    for (int32_t k = 0; k < n; ++k) {
        const int32_t s = Get<int32_t>(), i = Get<int32_t>(), p = Get<int32_t>();
        h.exists = Get<int32_t>();
        h.log.clear();
        fl::LoadChipImage(h, c[s], s, i, p);
        for (const auto &x : c) P32(x.image), P32(x.palette), P32(x.w8), P32(x.disposed);
        P32(static_cast<int32_t>(h.log.size()));
        for (int32_t v : h.log) P32(v);
    }
}

// The live parser against LoadMapInfo's stores, and LoadEncountData.
void CaseMap() {
    const uint32_t n = Get<uint32_t>();
    const std::vector<uint8_t> b(in.begin() + static_cast<std::ptrdiff_t>(ip), in.begin() + static_cast<std::ptrdiff_t>(ip + n));
    ip += n;
    ffd::fs::MapInfo m;
    std::string err;
    if (!ffd::fs::ParseMapInfo(b, &m, &err)) {
        P32(-1);
        return;
    }
    const uint32_t col = static_cast<uint32_t>(m.bg_r) << 24 | static_cast<uint32_t>(m.bg_g) << 16 |
                         static_cast<uint32_t>(m.bg_b) << 8 | m.bg_a;
    const std::vector<int32_t> v = {m.show_name, m.name_id, m.width, m.height, m.clear_chip, static_cast<int32_t>(col),
        m.bgm, m.battle_bgm, m.battle_bg, m.battle_bg_water, m.battle_bg_type, m.battle_bg_type_water, m.encounter_ratio,
        static_cast<int32_t>(m.layers.size()), m.start_layer, m.start_x, m.start_y, m.start_dir, m.chip_image[0],
        m.chip_palette[0], m.chip_image[1], m.chip_palette[1], m.far, m.far ? m.far_anime : 0, m.far ? m.far_palette : 0,
        m.bg_anime, m.bg_anime_id, m.bg_palette, m.bg_dx, m.bg_dy, m.dc2c, m.teleport_enabled, m.save_enabled, m.dc32,
        m.encounter_count};
    P32(static_cast<int32_t>(v.size()));
    for (int32_t x : v) P32(x);
    for (const auto &l : m.layers) {
        for (int32_t x : {static_cast<int32_t>(l.has_chips), static_cast<int32_t>(l.has_attr_a),
                          static_cast<int32_t>(l.has_attr_b), static_cast<int32_t>(l.loop_x),
                          static_cast<int32_t>(l.loop_y), l.param8, l.param12})
            P32(x);
        P32(static_cast<int32_t>(l.chips.size()));
        Raw(l.chips.data(), l.chips.size() * 2);
        P32(static_cast<int32_t>(l.attr_a.size()));
        Raw(l.attr_a.data(), l.attr_a.size());
        P32(static_cast<int32_t>(l.attr_b.size()));
        Raw(l.attr_b.data(), l.attr_b.size());
    }
    std::vector<std::array<int32_t, 6>> e;
    fl::LoadEncountData(b.data() + 4, static_cast<int32_t>(m.info_size) - 7 * m.encounter_count, m.encounter_count,
                        m.width, m.height, e);
    for (const auto &r : e)
        for (int32_t x : r) P32(x);
    bool same = e.size() == m.encounters.size();  // the live table is the verified loader's
    for (size_t i = 0; same && i < e.size(); ++i)
        for (int k = 0; k < 6; ++k) same = same && (fl::g_canary || e[i][static_cast<size_t>(k)] == m.encounters[i].Field(k));
    P32(same);
}

std::vector<uint8_t> ReadFile(const char *path) {
    std::vector<uint8_t> v;
    FILE *f = std::fopen(path, "rb");
    if (!f) std::exit(2);
    std::fseek(f, 0, SEEK_END);
    v.resize(static_cast<size_t>(std::ftell(f)));
    std::fseek(f, 0, SEEK_SET);
    if (std::fread(v.data(), 1, v.size(), f) != v.size()) std::exit(2);
    std::fclose(f);
    return v;
}

}  // namespace

int main(int argc, char **argv) {
    int a = 1;
    if (a < argc && !std::strcmp(argv[a], "--canary")) {
        fe::g_canary = fl::g_canary = true;
        ++a;
    }
    if (argc - a != 3) {
        std::fprintf(stderr, "usage: fieldefc_cases [--canary] data.bin cases.bin out.bin\n");
        return 2;
    }
    g_data = ReadFile(argv[a]);
    std::memcpy(g_addr, g_data.data(), 32);
    std::memcpy(&g_capk, &g_data[32], 4);
    std::memcpy(&g_form, &g_data[36], 4);
    std::memcpy(&g_form2, &g_data[40], 4);
    in = ReadFile(argv[a + 1]);
    FILE *f = std::fopen(argv[a + 2], "wb");
    if (!f) return 2;
    const int32_t n = Get<int32_t>();
    for (int32_t i = 0; i < n; ++i) {
        out.clear();
        switch (Get<int32_t>()) {
            case 1: CaseImage(); break;
            case 2: CaseEncount(); break;
            case 3: CaseMapChange(); break;
            case 4: CaseChipAttr(); break;
            case 5: CaseChipImage(); break;
            case 6: CaseMap(); break;
            default: return 4;
        }
        const uint32_t size = static_cast<uint32_t>(out.size());
        std::fwrite(&size, 4, 1, f);
        std::fwrite(out.data(), 1, out.size(), f);
    }
    std::fclose(f);
    return 0;
}
