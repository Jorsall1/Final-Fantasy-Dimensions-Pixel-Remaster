// field_effect_live.h -- the live field's memory for the verified field effects / background layer anime / far backdrop
// (game/field_effect.h, Milestone 104): the images of FieldClass's words and BattleClass's BTLACT records they use, the
// effect / animator / object pools as GameClass::init makes them, the texture slots, btlefc_sp.dat / btlanm_sp.dat /
// feanm.dat / feefc.dat, and the renderer of their draws.
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "game/effect_view.h"
#include "game/palette_live.h"
#include "game/field_chara.h"
#include "game/field_effect.h"
#include "game/field_scroll.h"

namespace ffd::game {

class GameCore;

class FieldEffects final : public fieldefc::Host {
public:
    // What SyncIn copies into the FieldClass image before the verified code runs (the live owners keep them).
    struct Words {
        int32_t mode3d = 0;
        uint8_t fl0 = 0;
        int32_t shake_x = 0, shake_y = 0;
        uint32_t shake_bits[2] = {0, 0};
        const fieldchr::Map *map = nullptr;
        const std::vector<fieldscr::Rec> *rec = nullptr;
        float view_w = 640.f, view_h = 384.f;  // the port's field view (the records are centred on it)
        const std::array<fieldchr::Chara, fieldchr::kCharaMax> *charas = nullptr;
        uint32_t colour = 0;                   // +0xdc24
    };
    std::function<void(int32_t)> on_trigger;        // FieldClass::SetTriggerEffectEnd
    std::function<int32_t(int32_t)> chara_record;   // FieldClass::GetCharaOfEventID's record, -1 none
    std::function<const uint8_t *()> constants;     // field_constant.dat
    int32_t language = 1;

    FieldEffects();
    ~FieldEffects() override;
    FieldEffects(const FieldEffects &) = delete;
    FieldEffects &operator=(const FieldEffects &) = delete;
    bool Open(GameCore &game, std::string *error);  // the packs, the pools, InitResourceInfo + LoadResource
    void SyncIn(const Words &w);
    void Tick();       // MoveEffect, then the draw's state writes once (MtxEfcCtrl::Draw)
    void StepPrev();   // the words the last tick showed (before the tick's MoveEffect)
    bool Script(const uint8_t *line, int32_t wait[6]);
    int32_t Count() { return S32(kField + 0xe460); }
    int32_t Key(int32_t i) { return S32(Efc(i) + 0x11c); }
    // The frames and layers of the effect an info plays (logs).
    void Describe(int32_t info, int32_t *frames, int32_t *layers);
    int32_t last_info = -1;

    // Pixel frames: Begin snapshots and interpolates, Draw(i) draws listed effect i, End restores.
    void BeginFrame(float alpha);
    // The far backdrop (map words +0xdaf8..): image i of its block, that slot's colours, the camera's steps so far (axis 0 / 1).
    const LoadedTexture *FarImage(int i);
    render::TexColors FarTint(int i);
    int32_t FarStep(int axis);
    int FarSlot(int i);
    void DrawListed(int32_t i, EffectGfx &g, bool billboard);
    void EndFrame();
    // The encounter transition's effect ([FieldClass+0xfba8], ModeBattlePause): BattleClass::EffectPlay(6, id, null, null, -1), its
    // step (MtxEfcCtrl::Exec with the pause's event record, then the draw's state writes), its way back to the pool.
    uint64_t PlayEncount(int32_t id, int32_t type = 6, int32_t variant = -1);  // (another type: the test tool effect_player.h)
    void ExecEncount();
    void FreeEncount();
    void DrawEncount(EffectGfx &g, bool android);  // android: with Android's own pictures (the New transition)
    uint64_t encount() const { return encount_; }
    void Bind(EffectGfx &g);  // the image callbacks
    // PARITY: GLUE-ADAPTER BattleClass::IsImgWorkSet @ 0x3989f4: the texture record's +0x60 (its reference count) above 1
    bool ImgWorkSet(int32_t id) { return id >= 0 && id < kTexN && S32(kTexs + mtx::kTexSize * static_cast<uint64_t>(id) + 0x60) > 1; }
    void DisposeFieldImage(int32_t i);  // PaletteCtrlClass::DisposeImage(0x6f + i) and its word +0xb24
    void LoadShadow(const uint8_t *field_constant);
    PaletteLive *palette = nullptr;  // the texture slots' colours (the field's PaletteCtrlClass, Milestone 106)
    float draw_alpha = 1.f;          // the render frame's place between two ticks
    // The background layer anime / the far backdrop through `g`, with the words the draw reads (F+0xc.. / +0xfc14..).
    void SetDrawView(float w, float h, float fine_x, float fine_y, bool bg);
    int draws = 0, shapes = 0, miss = 0;  // images / shapes drawn, images without a picture (the replays' check)

    template <class T> T Get(uint64_t a) {
        T v{};
        if (const uint8_t *p = At(a, sizeof(T))) std::memcpy(&v, p, sizeof(T));
        return v;
    }
    template <class T> void Set(uint64_t a, T v) {
        if (uint8_t *p = At(a, sizeof(T))) std::memcpy(p, &v, sizeof(T));
    }
    int32_t S32(uint64_t a) { return Get<int32_t>(a); }
    uint64_t Efc(int32_t i) { return Get<uint64_t>(kField + 0xdc60 + 8 * static_cast<uint64_t>(i)); }

    static constexpr uint64_t kGame = 0x10000000, kField = kGame + 0x350d0, kBattle = kGame + 0x44d80,
                              kGameEnd = kGame + 0x4e000;

    // mtx::Host
    uint8_t *At(uint64_t a, size_t n);
    const uint8_t *Read(uint64_t a, size_t n) override { return At(a, n); }
    uint8_t *Write(uint64_t a, size_t n) override { return At(a, n); }
    uint64_t Malloc(int32_t n) override;
    void Free(uint64_t p) override;
    // mtx::BtlEfcHost
    uint64_t EfcManager() override { return kEfcMgr; }
    uint64_t AnmManager() override { return kAnmMgr; }
    uint64_t ObjManager() override { return kObjMgr; }
    uint64_t ParticleManager() override { return kParMgr; }
    uint64_t EfcPack() override { return kFiles; }
    uint64_t AnmPack() override { return kFiles + kFileGap; }
    uint64_t TextureManager() override { return kTexMgr; }
    uint64_t GetTexture(int32_t slot) override { return mtx::TexMgrGet(*this, kTexMgr, slot); }
    void FreeReferenceWork(uint64_t mgr, uint64_t tex) override { mtx::TexMgrFreeRef(*this, mgr, tex); }
    uint64_t TexRefGet(int32_t id) override { return mtx::TexMgrGetRef(*this, kTexMgr, id); }
    uint64_t TexRefAlloc(int32_t id) override { return mtx::TexMgrAllocRef(*this, kTexMgr, id); }
    void InitReferenceWork(int32_t n, int32_t m) override { mtx::TexMgrInitRef(*this, kTexMgr, n, m); }
    int32_t ReadPackBufferImage(int32_t a, int32_t b, int32_t c) override {
        return mtx::BtlReadPackBufferImage(*this, a, b, c);
    }
    void TexRelease(uint64_t tex) override;
    void ReadResourceImage(const char *name, int32_t slot) override { LoadImage(name, slot); }
    int32_t Language() override { return language; }
    int32_t ActivePartyCount() override { return 5; }  // g_ActivePartyCount @ 0x4649fc
    // fieldefc::Host
    uint64_t Field() override { return kField; }
    uint64_t Btl() override { return kBattle; }
    const uint8_t *FieldConstant() override;
    uint64_t FieldAnimeFile() override { return kFiles + 2 * kFileGap; }
    uint64_t FieldEffectFile() override { return kFiles + 3 * kFileGap; }
    void SetTriggerEffectEnd(int32_t i) override {
        if (on_trigger) on_trigger(i);
    }
    uint64_t CharaOfEventID(int32_t id) override;
    void ReadFieldImage(int32_t image, int32_t palette, int32_t slot) override;

private:
    static constexpr uint64_t kPools = 0x60000000, kHeap = 0x68000000, kFiles = 0x70000000, kFileGap = 0x1000000;
    static constexpr int32_t kEfcN = 0x100, kAnmN = 0x400, kObjN = 0x20, kTexN = 0x200;  // GameClass::init @ 0x3d69a4
    static constexpr uint64_t kEfcs = kPools, kAnms = kEfcs + kEfcN * mtx::kEfcSize, kObjs = kAnms + kAnmN * mtx::kAnmSize,
                              kEfcMgr = kObjs + kObjN * mtx::kObjSize, kAnmMgr = kEfcMgr + 0x30, kObjMgr = kAnmMgr + 0x30,
                              kParMgr = kObjMgr + 0x30, kTexMgr = kParMgr + 0x30, kTexs = kTexMgr + 0x20,
                              kScroll = kTexs + kTexN * mtx::kTexSize, kLayers = kScroll + 0x30 * 32,
                              kPoolsEnd = kLayers + 0x28 * 32;
    static constexpr uint64_t kHeapSize = 0x400000;
    void LoadImage(const std::string &name, int32_t slot);

    GameCore *game_ = nullptr;
    std::vector<uint8_t> game_img_, pools_, heap_;
    std::array<std::vector<uint8_t>, 4> files_;
    std::map<uint64_t, uint64_t> free_, used_;  // address -> size
    std::map<std::string, std::unique_ptr<LoadedTexture>> images_;
    std::array<const LoadedTexture *, kTexN> slot_{};
    std::array<std::pair<int, int>, kTexN> size_{};
    EfcLerp lerp_;
    struct Snapshot {
        std::vector<uint8_t> pools;
        std::vector<std::pair<uint64_t, std::vector<uint8_t>>> blocks;
    } snap_;
    std::map<std::string, std::unique_ptr<LoadedTexture>> android_;  // Android's own pictures of the transition's effect, by name
    const LoadedTexture *AndroidImage(const LoadedTexture &t);
    bool opening_ = false;  // PlayEncount is loading its pictures
    uint64_t encount_ = 0, encount_ev_ = 0;  // the effect, its event record
    void DrawOne(uint64_t e, EffectGfx &g, bool billboard);
};

// The verified background / far draws' MtxGraphics3D in the port's view: 2D (the view's centre the origin) or the 3D
// camera's plane (`project` / `unproject` of the caller).
struct FieldLayerGfx final : fieldefc::Gfx {
    FieldEffects &fx;
    EffectGfx eg;
    float view_w, view_h;
    // plane point (map pixels from the look point) -> the view point and the depth (false: behind the camera).
    std::function<bool(float, float, float *, float *, float *)> project;
    float focal = 1.f;  // 3D: depth -> plane pixels per view pixel (the map scale included)
    FieldLayerGfx(FieldEffects &f, float w, float h);
    void UnProject(float *v) override;
    void UnProjectRatio(const float *v, float *out) override;
    int32_t GetDestinationHeight() override { return static_cast<int32_t>(view_h); }
    float ProjectX(const float *p, const float *ratio) override;
    void PushMatrix() override { eg.PushMatrix(); }
    void PopMatrix() override { eg.PopMatrix(); }
    void Translate(float x, float y, float z) override { eg.Translate(x, y, z); }
    void Scale(float x, float y, float z, float w) override { eg.Scale(x, y, z, w); }
    void SetColor(uint32_t c) override { eg.SetColor(c); }
    void FillRect(int32_t x, int32_t y, int32_t w, int32_t h) override { eg.FillRect(x, y, w, h); }
    void DrawAnime(uint64_t anm) override;
    void DrawObj(uint64_t) override {}  // the anchors: no anime
};

}  // namespace ffd::game
