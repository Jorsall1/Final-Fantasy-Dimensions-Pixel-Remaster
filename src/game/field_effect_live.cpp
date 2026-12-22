// field_effect_live.cpp -- see field_effect_live.h.
//
// This software may be modified and distributed under the terms of the MIT license.
#include "game/field_effect_live.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "game/battle_system.h"
#include "game/game_core.h"

namespace ffd::game {

// PARITY: GLUE-ADAPTER the memory behind the verified code
FieldEffects::FieldEffects()
    : game_img_(kGameEnd - kField, 0),
      pools_(kPoolsEnd - kPools, 0),
      heap_(kHeapSize, 0),
      lerp_([this](uint64_t a, size_t n) { return At(a, n); }, kEfcMgr) {}

// PARITY: PLATFORM the pictures' GL textures
FieldEffects::~FieldEffects() {
    for (auto &kv : images_) render::DestroyTexture(&kv.second->tex);
    for (auto &kv : android_) render::DestroyTexture(&kv.second->tex);
}

// PARITY: GLUE-ADAPTER the address space
uint8_t *FieldEffects::At(uint64_t a, size_t n) {
    if (a >= kField && a + n <= kGameEnd) return &game_img_[a - kField];
    if (a >= kPools && a + n <= kPoolsEnd) return &pools_[a - kPools];
    if (a >= kHeap && a + n <= kHeap + kHeapSize) return &heap_[a - kHeap];
    if (a >= kFiles && a < kFiles + files_.size() * kFileGap) {
        std::vector<uint8_t> &f = files_[(a - kFiles) / kFileGap];
        const uint64_t off = (a - kFiles) % kFileGap;
        if (off + n <= f.size()) return &f[off];
    }
    return nullptr;
}

// PARITY: GLUE-ADAPTER _MALLOC (a zeroing first-fit heap)
uint64_t FieldEffects::Malloc(int32_t n) {
    if (n < 0) return 0;
    const uint64_t size = (static_cast<uint64_t>(std::max(n, 1)) + 15) & ~uint64_t{15};
    for (auto it = free_.begin(); it != free_.end(); ++it) {
        if (it->second < size) continue;
        const uint64_t a = it->first, rest = it->second - size;
        free_.erase(it);
        if (rest) free_[a + size] = rest;
        used_[a] = size;
        std::memset(&heap_[a - kHeap], 0, size);
        return a;
    }
    return 0;
}
// PARITY: GLUE-ADAPTER _FREE
void FieldEffects::Free(uint64_t p) {
    const auto u = used_.find(p);
    if (u == used_.end()) return;
    uint64_t n = u->second;
    used_.erase(u);
    const auto nx = free_.find(p + n);
    if (nx != free_.end()) {
        n += nx->second;
        free_.erase(nx);
    }
    auto pv = free_.lower_bound(p);
    if (pv != free_.begin() && (--pv)->first + pv->second == p) {
        pv->second += n;
        return;
    }
    free_[p] = n;
}

// PARITY: GLUE-ADAPTER GameClass::init's pools (MtxObjectAllocater::Create @ 0x3d69c0..0x3d69f0 on the verified
// Initialize functions) and the files LoadBootData / LoadResource read
bool FieldEffects::Open(GameCore &game, std::string *error) {
    game_ = &game;
    static constexpr const char *kNames[4] = {"btlefc_sp.dat", "btlanm_sp.dat", "feanm.dat", "feefc.dat"};
    for (size_t i = 0; i < 4; ++i)
        if (!game.assets().obb->Read(kNames[i], &files_[i])) {
            *error = std::string("main.obb: missing ") + kNames[i];
            return false;
        }
    free_ = {{kHeap, kHeapSize}};
    used_.clear();
    const auto pool = [&](uint64_t mgr, uint64_t base, int32_t n, uint64_t size, auto init) {
        for (int32_t i = 0; i < n; ++i) {
            const uint64_t a = base + size * static_cast<uint64_t>(i);
            uint8_t *p = At(a, size);
            p[0x18] = p[0x19] = 1;
            init(p);
            Set(a + 8, Get<uint64_t>(mgr + 0x10));
            Set<uint64_t>(a + 0x10, 0);
            Set(mgr + 0x10, a);
        }
        Set(mgr + 0x18, n);
        Set(mgr + 0x20, base);
    };
    pool(kEfcMgr, kEfcs, kEfcN, mtx::kEfcSize, mtx::EfcInitialize);
    pool(kAnmMgr, kAnms, kAnmN, mtx::kAnmSize, mtx::AnmInitialize);
    pool(kObjMgr, kObjs, kObjN, mtx::kObjSize, mtx::ObjInitialize);
    Set(kTexMgr, kTexs);
    Set(kTexMgr + 8, kTexN);
    for (int32_t i = 0; i < kTexN; ++i) {
        const uint64_t t = kTexs + mtx::kTexSize * static_cast<uint64_t>(i);
        Set(t + 0x58, i);
        mtx::TexInitRef(*this, t);
    }
    fieldefc::InitResourceInfo(*this);
    fieldefc::LoadResource(*this);
    return true;
}

// PARITY: GLUE-ADAPTER the live owners' words in their FieldClass places. The logic sees the original 640 x 384 view:
// the scroll records, centred on the port's view, are moved by half the difference (a looping map's stay in range).
void FieldEffects::SyncIn(const Words &w) {
    Set(kField + 0xc, 640.f);
    Set(kField + 0x10, 384.f);
    Set(kField + 0x14, 1.f);
    Set(kField + 0xaf0, w.mode3d);
    Set(kField + 0xda78, w.fl0);
    Set(kField + 0xda88, w.shake_x);
    Set(kField + 0xda8c, w.shake_y);
    Set(kField + 0xdaa4, w.shake_bits[0]);
    Set(kField + 0xdaa8, w.shake_bits[1]);
    Set(kField + 0xdba8, kScroll);
    for (uint64_t i = 0; i < 3; ++i) Set(kField + 0xdbb8 + 4 * i, 1.f);
    Set(kField + 0xdc24, w.colour);
    Set(kField + 0xdc40, kLayers);
    Set(kField + 0xfc14, 320.f);
    Set(kField + 0xfc18, 192.f);
    int32_t layers = 0;
    if (w.map) {
        layers = std::min(w.map->layer_count, 32);
        Set(kField + 0xdc18, w.map->width);
        Set(kField + 0xdc1c, w.map->height);
        for (int32_t i = 0; w.map->layers && i < layers; ++i) {
            const uint64_t l = kLayers + 0x28 * static_cast<uint64_t>(i);
            Set(l + 3, w.map->layers[i].loop_x);
            Set(l + 4, w.map->layers[i].loop_y);
        }
    }
    Set(kField + 0xdc38, layers);
    if (w.rec) {
        const int32_t dx = static_cast<int32_t>((w.view_w - 640.f) * 0.5f), dy = static_cast<int32_t>((w.view_h - 384.f) * 0.5f);
        for (size_t i = 0; i < w.rec->size() && i < 32; ++i) {
            fieldscr::Rec r = (*w.rec)[i];
            const auto move = [&](int32_t v, int32_t d, int32_t size, bool loop) {
                v += d;
                const int32_t span = size * 32;
                return loop && span > 0 && v >= span ? v - span : v;
            };
            const bool lx = w.map && w.map->layers && static_cast<int32_t>(i) < layers && w.map->layers[i].loop_x;
            const bool ly = w.map && w.map->layers && static_cast<int32_t>(i) < layers && w.map->layers[i].loop_y;
            const int32_t mw = w.map ? w.map->width : 0, mh = w.map ? w.map->height : 0;
            r.pos_x = move(r.pos_x, dx, mw, lx), r.pos_y = move(r.pos_y, dy, mh, ly);
            r.old_x = move(r.old_x, dx, mw, lx), r.old_y = move(r.old_y, dy, mh, ly);
            std::memcpy(At(kScroll + 0x30 * i, 0x30), &r, 0x30);
        }
    }
    if (w.charas) std::memcpy(At(kField + 0xc68, sizeof(*w.charas)), w.charas->data(), sizeof(*w.charas));
}

// PARITY: GLUE-ADAPTER [GameClass+0x44c90] = field_constant.dat (all zero before it is loaded)
const uint8_t *FieldEffects::FieldConstant() {
    static const std::array<uint8_t, 0x200> kNone{};
    const uint8_t *p = constants ? constants() : nullptr;
    return p ? p : kNone.data();
}

// PARITY: GLUE-ADAPTER FieldClass::GetCharaOfEventID (VERIFIED) as the record's address; an event without a chara (the original
// would read through NULL) gives the player's
uint64_t FieldEffects::CharaOfEventID(int32_t id) {
    const int32_t k = chara_record ? chara_record(id) : -1;
    if (k < 0) std::printf("effect: event %d has no chara\n", id);
    return kField + 0xc68 + 0xc8 * static_cast<uint64_t>(std::max(k, 0));
}

// PARITY: GLUE-ADAPTER PaletteCtrlClass::ReadResourceImageForICP(name, slot): the slot's image for the renderer and its
// Android size (the cells' coordinates)
void FieldEffects::LoadImage(const std::string &name, int32_t slot) {
    if (!game_ || slot < 0 || slot >= kTexN) return;
    const size_t s = static_cast<size_t>(slot);
    slot_[s] = nullptr;
    size_[s] = {0, 0};
    std::unique_ptr<LoadedTexture> &t = images_[name];
    if (!t) {
        t = std::make_unique<LoadedTexture>();
        std::string why;
        if (!game_->assets().obb->Find(name) || !LoadTextureWithOverride(game_->assets(), name, t.get(), &why))
            std::printf("field: %s: %s\n", name.c_str(), why.empty() ? "not in main.obb" : why.c_str());
    }
    if (!t->tex.id) return;
    slot_[s] = t.get();
    if (opening_) AndroidImage(*t);
    if (palette) palette->Loaded(slot);
    int w = 0, h = 0;
    if (BattleSystem::AndroidImageSize(*game_, name, &w, &h)) size_[s] = {w, h};
}
// PARITY: GLUE-ADAPTER "feimg%d_%d.dat"
void FieldEffects::ReadFieldImage(int32_t image, int32_t palette, int32_t slot) {
    LoadImage("feimg" + std::to_string(image) + "_" + std::to_string(palette) + ".dat", slot);
}
// PARITY: GLUE-ADAPTER reads of the far backdrop's verified state (its back animator's image list [F+0xdb00]+0x28, the camera's steps +0xdb18)
int FieldEffects::FarSlot(int i) {
    const uint64_t a = Get<uint64_t>(kField + 0xdb00), list = a ? Get<uint64_t>(a + 0x28) : 0;
    const uint64_t tex = list ? Get<uint64_t>(list + 8 * static_cast<uint64_t>(i)) : 0;
    return tex < kTexs || tex >= kTexs + kTexN * mtx::kTexSize ? -1 : static_cast<int>((tex - kTexs) / mtx::kTexSize);
}
// PARITY: GLUE-ADAPTER
const LoadedTexture *FieldEffects::FarImage(int i) {
    const int s = FarSlot(i);
    return s < 0 ? nullptr : slot_[static_cast<size_t>(s)];
}
// PARITY: GLUE-ADAPTER
render::TexColors FieldEffects::FarTint(int i) {
    const int s = FarSlot(i);
    return palette && s >= 0 ? palette->At(s, draw_alpha) : render::TexColors{};
}
// PARITY: GLUE-ADAPTER
int32_t FieldEffects::FarStep(int axis) { return S32(kField + 0xdb18 + 4 * static_cast<uint64_t>(axis)); }
// PARITY: GLUE-ADAPTER MtxTexture::Release: the slot's image dropped (the cache keeps the picture)
void FieldEffects::TexRelease(uint64_t tex) {
    if (tex < kTexs || tex >= kTexs + kTexN * mtx::kTexSize) return;
    const int32_t s = static_cast<int32_t>((tex - kTexs) / mtx::kTexSize);
    slot_[static_cast<size_t>(s)] = nullptr;
    size_[static_cast<size_t>(s)] = {0, 0};
    if (palette) palette->TexRelease(s);
}

// PARITY: GLUE-ADAPTER PaletteCtrlClass::DisposeImage of resource image i (slot 0x6f + i), its word [+0xb24 + 16 i] = 0
void FieldEffects::DisposeFieldImage(int32_t i) {
    TexRelease(kTexs + static_cast<uint64_t>(0x6f + i) * mtx::kTexSize);
    if (palette) palette->Dispose(0x6f + i);
    Set<int32_t>(kField + 0xb24 + 0x10 * static_cast<uint64_t>(i), 0);
}
// FieldClass::LoadShadow @ 0x3b4124 takes the first two slots for the shadow's images (the shadow itself is never drawn:
// DrawCharaShadow has no caller in 1.2.0).
// PARITY: GLUE-ADAPTER
void FieldEffects::LoadShadow(const uint8_t *field_constant) {
    struct Host final : gmain::ShadowHost {
        FieldEffects &f;
        explicit Host(FieldEffects &x) : f(x) {}
        int32_t LoadResourceImage(int32_t image, int32_t palette) override { return fieldefc::LoadResourceImage(f, image, palette); }
        void Animator(int32_t, int32_t, int32_t, int32_t) override {}
    } h(*this);
    gmain::LoadShadow(h, field_constant);
}

// PARITY: GLUE-ADAPTER MoveScript EFFECT / EFFECT_STOP (VERIFIED fieldefc::MoveScriptEffect)
bool FieldEffects::Script(const uint8_t *line, int32_t wait[6]) {
    std::array<int32_t, fieldefc::kInfos> before{};
    const auto state = [this](int32_t i) { return S32(kField + 0x64 + 0x30 * static_cast<uint64_t>(i)); };
    for (int32_t i = 0; i < fieldefc::kInfos; ++i) before[static_cast<size_t>(i)] = state(i);
    const bool ok = fieldefc::MoveScriptEffect(*this, line, wait);
    last_info = -1;
    for (int32_t i = 0; i < fieldefc::kInfos; ++i)
        if (state(i) != before[static_cast<size_t>(i)]) last_info = i;
    return ok;
}

// PARITY: ENHANCEMENT log text
void FieldEffects::Describe(int32_t info, int32_t *frames, int32_t *layers) {
    const uint64_t e = info < 0 ? 0 : Get<uint64_t>(kField + 0x2d8 + 8 * static_cast<uint64_t>(info));
    *frames = e ? S32(e + 0x50) : 0;
    *layers = e ? S32(e + 0x54) : 0;
}

// PARITY: GLUE-ADAPTER FieldClass::MoveEffect (VERIFIED), then MtxEfcData::Draw's state writes once per tick (as the battle's
// StepDraw: a sub-effect's time, an anime layer's animator)
void FieldEffects::Tick() {
    static const bool canary = std::getenv("FFD_FIELD_EFC_CANARY") != nullptr;  // (run_tests: the anchors 16 px low)
    fieldefc::g_canary = canary;
    fieldefc::MoveEffect(*this);
    struct Null final : mtx::EfcGfx {
    } g;
    for (int32_t i = 0; i < Count(); ++i) mtx::EfcDraw(*this, g, Efc(i), 0);
}
// PARITY: ENHANCEMENT render interpolation (B6)
void FieldEffects::StepPrev() { lerp_.Capture(); }

// PARITY: ENHANCEMENT render-frame snapshot: the draw writes state the original writes once per tick (Tick)
void FieldEffects::BeginFrame(float alpha) {
    snap_.blocks.clear();
    if (Count() <= 0 && !encount_) return;
    snap_.pools = pools_;
    for (const auto &u : used_) {
        const uint8_t *p = &heap_[u.first - kHeap];
        snap_.blocks.emplace_back(u.first, std::vector<uint8_t>(p, p + u.second));
    }
    lerp_.Apply(alpha);
}
// PARITY: ENHANCEMENT render-frame snapshot
void FieldEffects::EndFrame() {
    if (snap_.blocks.empty()) return;
    pools_ = snap_.pools;
    for (const auto &b : snap_.blocks) std::memcpy(&heap_[b.first - kHeap], b.second.data(), b.second.size());
    snap_.blocks.clear();
}

// PARITY: GLUE-ADAPTER the texture slots' pictures for the renderer
void FieldEffects::Bind(EffectGfx &g) {
    const auto slot = [](uint64_t t) -> size_t {
        return t < kTexs || t >= kTexs + kTexN * mtx::kTexSize ? kTexN : static_cast<size_t>((t - kTexs) / mtx::kTexSize);
    };
    g.texture = [this, slot](uint64_t t) -> const LoadedTexture * {
        const size_t s = slot(t);
        return s < kTexN ? slot_[s] : nullptr;
    };
    g.logic = [this, slot](uint64_t t) -> std::pair<int, int> {
        const size_t s = slot(t);
        return s < kTexN ? size_[s] : std::pair<int, int>{0, 0};
    };
    g.tint = [this, slot](uint64_t t) {
        return palette ? palette->At(static_cast<int32_t>(slot(t)), draw_alpha) : render::TexColors{};
    };
}

// PARITY: GLUE-ADAPTER MtxEfcCtrl::Draw (VERIFIED) on the i-th listed effect; `billboard`: DrawMapAll's matrix (the 3D view)
void FieldEffects::DrawListed(int32_t i, EffectGfx &g, bool billboard) {
    if (i >= 0 && i < Count()) DrawOne(Efc(i), g, billboard);
}
// PARITY: GLUE-ADAPTER MtxEfcCtrl::Draw (VERIFIED) on one effect, with the replays' counts
void FieldEffects::DrawOne(uint64_t e, EffectGfx &g, bool billboard) {
    const int d0 = g.drawn, m0 = g.miss, s0 = g.shapes;
    g.hidden = false;
    g.Enter(*this, e, EfcPack());
    mtx::EfcDraw(*this, g, e, billboard ? 1 : 0);
    g.Leave();
    render::SetBlendMode(1);
    draws += g.drawn - d0;
    miss += g.miss - m0;
    shapes += g.shapes - s0;
}

// PARITY: GLUE-ADAPTER ModeBattlePause's call of the VERIFIED BattleClass::EffectPlay(int, int, BTLACT*, BTLACT*, int); +0x19 = 0
// (0x3b3ac8: the effect manager leaves it alone)
uint64_t FieldEffects::PlayEncount(int32_t id, int32_t type, int32_t variant) {
    FreeEncount();
    opening_ = true;
    encount_ = mtx::BtlEffectPlayAct(*this, type, id, 0, 0, variant, -1);
    opening_ = false;
    if (!encount_) return 0;
    Set<uint8_t>(encount_ + 0x19, 0);
    encount_ev_ = Malloc(static_cast<int32_t>(mtx::kEfcEventSize));
    return encount_;
}
// PARITY: GLUE-ADAPTER MtxEfcEventCtrl::Initialize, MtxEfcCtrl::Exec (VERIFIED) with +0x128 = the record; then MtxEfcCtrl::Draw's
// state writes once a tick (FieldEffects::Tick)
void FieldEffects::ExecEncount() {
    if (!encount_) return;
    if (uint8_t *ev = At(encount_ev_, mtx::kEfcEventSize)) mtx::EfcEventInitialize(ev);
    Set(encount_ + 0x128, encount_ev_);
    mtx::EfcExec(*this, encount_);
    struct Null final : mtx::EfcGfx {
    } g;
    mtx::EfcDraw(*this, g, encount_, 0);
}
// PARITY: GLUE-ADAPTER ModeBattlePause @ 0x3b3674..0x3b36ec: the unlink, Finalize, Initialize and the free list's push are
// BattleClass::FreeEfcCtrl's (VERIFIED)
void FieldEffects::FreeEncount() {
    if (!encount_) return;
    mtx::BtlFreeEfcCtrl(*this, encount_);
    Free(encount_ev_);
    encount_ = encount_ev_ = 0;
}
// T1 (user): the New transition is Android's to the pixel: its effect's pictures too, also when the i-mode art is on.
// PARITY: ENHANCEMENT
const LoadedTexture *FieldEffects::AndroidImage(const LoadedTexture &t) {
    if (t.kind != OverrideKind::Imode) return &t;
    std::unique_ptr<LoadedTexture> &a = android_[t.name];
    if (!a) {
        a = std::make_unique<LoadedTexture>();
        std::vector<uint8_t> b;
        std::string why;
        a->name = t.name;
        a->source = t.name + ".dat";
        if (!game_->assets().obb->Read(a->source, &b) || !render::LoadTexture(b.data(), b.size(), &a->tex, &why))
            std::printf("field: transition picture %s: %s\n", a->source.c_str(), why.c_str());
    }
    return a.get();
}
// PARITY: GLUE-ADAPTER DrawEncountEffect's MtxEfcCtrl::Draw (VERIFIED)
void FieldEffects::DrawEncount(EffectGfx &g, bool android) {
    if (android) g.texture = [this, bound = g.texture](uint64_t tex) {
        const LoadedTexture *const t = bound(tex);
        return t ? AndroidImage(*t) : nullptr;
    };
    if (encount_) DrawOne(encount_, g, false);
}

// PARITY: GLUE-ADAPTER the words the layer draws read (the background's reach is the port's whole view)
void FieldEffects::SetDrawView(float w, float h, float fine_x, float fine_y, bool bg) {
    Set(kField + 0xc, w);
    Set(kField + 0x10, h);
    Set(kField + 0xfc14, fine_x);
    Set(kField + 0xfc18, fine_y);
    Set<uint8_t>(kField + 0xdb48, bg ? 1 : 0);
}

// PARITY: ENHANCEMENT the layer draws' renderer
FieldLayerGfx::FieldLayerGfx(FieldEffects &f, float w, float h) : fx(f), view_w(w), view_h(h) {
    fx.Bind(eg);
    eg.m.c = w * 0.5f;
    eg.m.f = h * 0.5f;
}
// PARITY: GLUE-ADAPTER MtxGraphics3D::UnProject: a plane point's view position (y up from the bottom row, as GL's
// window); behind the camera: past the edge it lies beyond
void FieldLayerGfx::UnProject(float *v) {
    float sx = v[0] + view_w * 0.5f, sy = v[1] + view_h * 0.5f, w = 1.f;
    if (project && !project(v[0], v[1], &sx, &sy, &w)) sy = v[1] < 0.f ? -1e6f : 1e6f;
    v[0] = sx;
    v[1] = view_h - sy;
    v[2] = 0.f;
}
// PARITY: GLUE-ADAPTER MtxGraphics3D::UnProjectRatio: the point's depth, kept in w
void FieldLayerGfx::UnProjectRatio(const float *v, float *out) {
    float sx = 0.f, sy = 0.f, w = 1.f;
    if (project) project(v[0], v[1], &sx, &sy, &w);
    out[0] = out[1] = out[2] = 0.f;
    out[3] = w;
}
// PARITY: GLUE-ADAPTER MtxGraphics3D::Project: the plane's x under a view x at that depth
float FieldLayerGfx::ProjectX(const float *p, const float *ratio) {
    const float x = p[0] - view_w * 0.5f;
    return project ? x * ratio[3] * focal : x;
}
// PARITY: GLUE-ADAPTER MtxAnmCtrl::Draw (VERIFIED)
void FieldLayerGfx::DrawAnime(uint64_t a) {
    if (const uint8_t *p = fx.Read(a, mtx::kAnmSize)) mtx::AnmDraw(fx, eg, p);
}

}  // namespace ffd::game
