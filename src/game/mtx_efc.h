// mtx_efc.h -- the engine's effect player (Milestone 93): MtxEfcCtrl (0x168 bytes), the MtxEfcData record it holds at
// +0x40, the per-layer key-frame parameters (MtxEfcData::KeyFrameParam, 0xb4 bytes), MtxEfcManager's Exec /
// IsPlaying / IsNotCheckPlaying and the effect event record (MtxEfcEventCtrl, 0x38 bytes), plus the BattleClass
// callers that start effects (EffectPlay, the damage / miss / stun / attack / spell effects), on byte images of the
// original's objects (libjniproxy.so v1.2.0).
//
// An effect's length is its data's frame count (+0x50); MtxEfcManager::Exec advances the time (+0x34) by the speed
// (+0x38) once per logic tick and returns an auto-release effect (+0x18) to the pool when the time reaches the
// length. The battle waits on MtxEfcManager::IsPlaying (IsBtlWait flag 8) and on the frame waits the damage / miss /
// stun effects' lengths set (DamageActionExec), so these lengths pace every battle action. Milestone 94 adds the
// spell / item / ability starters (PlayMagicStartEffect, PlayTargetMagicEffect, PlayActionEffect, SetTargetPalRotate)
// and the battle's pool reset / release (InitEffectWork, ReleaseEffectWork, MtxParticle / MtxObjCtrl's).
//
// MtxEfcCtrl (offsets): +0 u8 allocated, +8 next, +0x10 prev (the manager's list), +0x18 u8 auto-release,
//   +0x19 u8 active, +0x1a u8 playing, +0x1b u8 no-anchor flag, +0x1c u8 held, +0x2c s32 flags, +0x30 s32 (-1),
//   +0x34 f32 time, +0x38 f32 speed, +0x3c u32 (bit 0: not checked by IsPlaying), +0x40 MtxEfcData (to +0x100),
//   +0x100 the layer slots (32 bytes each: +0 MtxTexture *, +8 MtxAnmCtrl *, +0x10 MtxEfcCtrl *, +0x18 MtxObjCtrl *),
//   +0x108 the key-frame parameters (0xb4 each), +0x110 s32[2] screen size, +0x118 s32 variant, +0x11c s32 layer,
//   +0x120 MtxEfcManager * (owner), +0x128 MtxEfcEventCtrl *, +0x130 base MtxObjCtrl *, +0x138 target MtxObjCtrl *,
//   +0x140 vector3 base position, +0x14c vector3 target position.
// MtxEfcData (offsets from its own start): +0 u8 owned, +8 block, +0x10 s32 frames, +0x14 s32 layers, +0x18 layers
//   (16 bytes), +0x20 tracks (10 bytes), +0x28 keys (6 bytes), +0x30 loops (6 bytes), +0x38 anchors (u32), +0x40
//   positions (vector3), +0x48 polar (f32 + vector2), +0x50 rotations (f32), +0x58 scales (vector3), +0x60 colours
//   (color4f), +0x68 u32 values, +0x70 events (u32 kind, u32 rgba), +0x78 sounds (s16), +0x80 s32 count, +0x88 ptr,
//   +0x90 base obj, +0x98 target obj, +0xa0 / +0xac the vector3 positions, +0xb8 s32[2] screen size.
// MtxEfcManager / MtxObjectAllocater: +0 head, +8 tail, +0x10 free list, +0x18 s32 count, +0x20 the array.
//
// This software may be modified and distributed under the terms of the MIT license.

#pragma once

#include <cstddef>
#include <cstdint>

#include "game/mtx_anm.h"

namespace ffd::mtx {

constexpr size_t kEfcSize = 0x168, kKfpSize = 0xb4, kEfcEventSize = 0x38;

// The parity canary (tools/parity/efc_cases --canary): MtxEfcManager::Exec never releases a finished effect (its
// time keeps running), the "effects last forever / never" mutation the harness must catch; since Milestone 94 it also
// drops PlayTargetMagicEffect's 3-frame stagger (+0x34 = -n).
extern bool g_efc_canary;
// Milestone 97's canary (efc_cases --canary-draw): MtxEfcData::Draw drops a layer's own Flip(flip).
extern bool g_efcdraw_canary;

// The outside calls the effect code makes besides _MALLOC / _FREE.
struct EfcHost : Host {
    // MtxTextureManager::FreeReferenceWork(mgr, tex) (Finalize on a layer image / an image list entry).
    virtual void FreeReferenceWork(uint64_t /*mgr*/, uint64_t /*tex*/) {}
};
// Milestone 97: MtxTextureManager::FreeReferenceWork / InitReferenceWork's outside call.
struct EfcDrawHost : EfcHost {
    virtual void TexRelease(uint64_t /*tex*/) {}  // MtxTexture::Release (the GL texture)
};

// Leaf math (CosToDeg @ 0x3681c0, SinToDeg @ 0x368120: the 1/8-degree table at 0x317480; color4f::FromRGBA @ 0x367664).
float SinToDeg(float deg);
float CosToDeg(float deg);
void Color4fFromRGBA(float *c, uint32_t rgba);

void EfcEventInitialize(uint8_t *ev);                    // MtxEfcEventCtrl::Initialize @ 0x36b0b0
void KfpInitialize(uint8_t *k);                          // KeyFrameParam::Initialize @ 0x36b0d8
void KfpCopy(uint8_t *k, const uint8_t *src);            // KeyFrameParam::Copy @ 0x36b160
void EfcDataInitialize(uint8_t *d);                      // MtxEfcData::Initialize @ 0x36b19c
void EfcDataSetData(uint8_t *d, Host &h, uint64_t buf, int32_t off);  // MtxEfcData::SetData(char *, int) @ 0x36b1c8
void EfcDataRelease(Host &h, uint8_t *d);                // MtxEfcData::Release @ 0x36b380
// The MtxEfcData functions below take the record's address (an effect's is its +0x40).
int32_t EfcDataCalcLoopFrame(Host &h, uint64_t d, int32_t track, int32_t time);  // @ 0x36b3d8
int32_t EfcDataCalcKeyIndex(Host &h, uint64_t d, int32_t track, int32_t time);   // @ 0x36b474
void EfcDataCalcAnchorPosition(Host &h, uint64_t d, uint32_t anchor, float *x, float *y);  // @ 0x36b500
void EfcDataSetKeyViewParam(Host &h, uint64_t d, uint64_t k, int32_t kind, int32_t track, int32_t key);  // @ 0x36b670
// @ 0x36b8f8; `stale` stands for the four floats of the original's uninitialised stack slots, stored when the key's
// interpolation mode is not 1 (no such key in the shipped data: the harness keeps the mode 0 / 1).
void EfcDataSetKeyViewInterpolateParam(Host &h, uint64_t d, uint64_t k, uint64_t layer, int32_t track, int32_t key,
                                       int32_t time);
void EfcDataSetViewParam(EfcHost &h, uint64_t d, uint64_t kfps, int32_t time, uint64_t efc, uint64_t ev,
                         bool flag);  // @ 0x36bc78

void EfcInitialize(uint8_t *e);                                         // MtxEfcCtrl::Initialize @ 0x36cd90
void EfcFinalize(EfcHost &h, uint64_t e);                               // MtxEfcCtrl::Finalize @ 0x36ce00
void EfcRelease(EfcHost &h, uint64_t e);                                // MtxEfcCtrl::Release @ 0x36d114
void EfcSetEffectData(EfcHost &h, uint64_t e, uint64_t buf, int32_t off);  // SetEffectData(char *, int) @ 0x36d1ec
void EfcSetEffectDataD(EfcHost &h, uint64_t e, uint64_t data);          // SetEffectData(MtxEfcData *) @ 0x36d508
void EfcSetSlot(Host &h, uint64_t e, int32_t layer, int32_t which, uint64_t p);  // SetImage / SetAnmCtrl /
                                                                        // SetEfcCtrl / SetObjCtrl (which 0..3)
void EfcSetBaseObj(Host &h, uint64_t e, uint64_t obj);                  // @ 0x36d744
void EfcSetTargetObj(Host &h, uint64_t e, uint64_t obj);                // @ 0x36d770
void EfcExec(EfcHost &h, uint64_t e);                                   // MtxEfcCtrl::Exec @ 0x36ccec
void EfcManagerExec(EfcHost &h, uint64_t mgr, uint64_t ev);             // MtxEfcManager::Exec @ 0x36d79c
bool EfcManagerIsPlaying(Host &h, uint64_t mgr);                        // @ 0x36d9b4
bool EfcManagerIsNotCheckPlaying(Host &h, uint64_t mgr);                // @ 0x36d9ec

// ---------------------------------------------------------------------------------------------------------------
// The BattleClass side (Battle::b is not needed: the callers' BattleClass words come through the host).
struct BtlEfcHost : EfcDrawHost {
    // Milestone 97 (ReadPackBufferImage / ReadWeaponImage): GetTextureManager() and
    // PaletteCtrlClass::ReadResourceImageForICP([GameClass+0x180], name, slot).
    virtual uint64_t TextureManager() { return 0; }
    virtual void ReadResourceImage(const char * /*name*/, int32_t /*slot*/) {}
    virtual uint64_t EfcManager() = 0;     // GetEfcManager()
    virtual uint64_t AnmManager() = 0;     // GetAnmManager()
    virtual uint64_t EfcPack() = 0;        // [GameClass+0x4dea8] (btlefc_sp.dat)
    virtual uint64_t AnmPack() = 0;        // [GameClass+0x4dea0] (btlanm_sp.dat)
    virtual uint64_t GetTexture(int32_t /*slot*/) { return 0; }
    virtual int32_t ReadPackBufferImage(int32_t /*a*/, int32_t /*b*/, int32_t /*c*/) { return -1; }
    virtual uint64_t ItemData(int32_t /*id*/) { return 0; }   // GameClass::GetItemData (the record's address)
    virtual bool IsWeaponAnimeSetOK(int32_t /*a*/, int32_t /*b*/) { return false; }
    virtual int32_t ReadWeaponImage(int32_t /*a*/, int32_t /*b*/) { return -1; }
    virtual uint64_t TexRefGet(int32_t /*id*/) { return 0; }     // MtxTextureManager::GetReferenceWork
    virtual uint64_t TexRefAlloc(int32_t /*id*/) { return 0; }   // MtxTextureManager::AllocReferenceWork
    virtual void LoadCharaImage(int32_t /*slot*/, int32_t /*image*/) {}  // GameClass::LoadCharaImage(s, i, 0, false)
    virtual void ReadResourceImageForICP(int32_t /*monster*/, int32_t /*slot*/) {}  // "mon%d_%d.dat" (m, 0)
    virtual int32_t Language() { return 1; }                     // s32 GameClass+0xc
    virtual int32_t ActivePartyCount() { return 0; }             // g_ActivePartyCount
    // BattleClass words: u8 +0x7db3, u8 +0x7de8, s32 +0x7e9c (the target count), BTLACT *+0x7ea0[] (the targets),
    // u8 +0x81a8, s32 +0x81ac / +0x81b0 / +0x81b4 (the attack effect override).
    virtual uint8_t B8(uint32_t /*off*/) { return 0; }
    virtual int32_t B32(uint32_t /*off*/) { return 0; }
    virtual uint64_t B64(uint32_t /*off*/) { return 0; }
    // Milestone 94: the remaining starters' outside calls.
    virtual uint64_t ObjManager() { return 0; }        // GetObjManager()
    virtual uint64_t ParticleManager() { return 0; }   // GetParticleManager()
    virtual void InitReferenceWork(int32_t /*n*/, int32_t /*m*/) {}  // MtxTextureManager::InitReferenceWork(tm, n, m)
    virtual uint64_t MgcData(int32_t /*id*/) { return 0; }           // GameClass::GetMgcData (the record's address)
    // PaletteCtrlClass::CreatePaletteFade(pal, a, colour, b) / SetPaletteEvent(pal, mode, colour, a, b, flag, delay)
    // on GameClass+0x180.
    virtual void CreatePaletteFade(int32_t /*pal*/, int32_t /*a*/, int32_t /*colour*/, int32_t /*b*/) {}
    virtual void SetPaletteEvent(int32_t /*pal*/, int32_t /*mode*/, int32_t /*colour*/, int32_t /*a*/, int32_t /*b*/,
                                 bool /*flag*/, int32_t /*delay*/) {}
};

// ---------------------------------------------------------------------------------------------------------------
// Milestone 97: the effect pictures (mtx_efcdraw.cpp). MtxTextureManager: +0 MtxTexture array (0x78 bytes each),
// +8 s32 count, +0xc / +0x10 s32 the reference-work range (first / last index). MtxTexture: +4 GL name,
// +0x38 / +0x3c s32 width / height, +0x58 s32 own index, +0x5c s32 reference id, +0x60 s32 reference count,
// +0x70 MtxTextureManager * (set by Get / the reference calls).
// MtxSpriteManager: +0 head, +8 tail, +0x10 free list, +0x18 s32 count, +0x20 the node array (0x60 bytes each:
// +0 u8 used, +8 next, +0x10 prev, +0x18 u16 0x101, +0x1c s32 type (1 an image, 2 an animator, 3 an object, 4 an
// effect), +0x20 the pointer, +0x28.. the image's floats / ints (SetTexture), +0x58 s32 priority (Sort: ascending)).
constexpr size_t kTexSize = 0x78, kSprNodeSize = 0x60;

// MtxGraphics3D's calls (and two stores into it) the effect draw makes, besides MtxAnmCtrl::Draw's.
struct EfcGfx : AnmGfx {
    virtual void SetBlendMode(int32_t) {}
    virtual void SetTransposeMatrix(float, float, float, uint64_t /*matrix44 **/) {}
    virtual void FillRect(int32_t, int32_t, int32_t, int32_t) {}
    virtual void DrawRect(int32_t, int32_t, int32_t, int32_t) {}
    virtual void FillCircle(int32_t, int32_t, float, uint32_t, uint32_t, int32_t) {}
    virtual void DrawCircle(int32_t, int32_t, float, int32_t) {}
    virtual void ResetEnvColorMode() {}
    virtual void SetColor(uint32_t) {}                  // the store to MtxGraphics3D +0x4ac
    virtual void SetEnvColor(const uint8_t * /*rec*/) {}  // the 0x24-byte copy to MtxGraphics3D +0x5bc..+0x5e0
};
// What the sprite manager's Draw does per node (the verified dispatch: SprDraw); the live renderer may draw an
// object its own way (the i-mode actors) while the order stays the verified one.
struct SprSink {
    virtual ~SprSink() = default;
    virtual void Image(uint64_t tex, const float *f, int32_t flip, uint32_t colour, int32_t mode) = 0;
    virtual void Anime(uint64_t anm) = 0;
    virtual void Obj(uint64_t obj) = 0;
    virtual void Effect(uint64_t efc) = 0;
};

void EfcDataDraw(EfcHost &h, EfcGfx &g, uint64_t d, uint64_t refs, uint64_t kfps, uint64_t pos, uint64_t matrix,
                 int32_t flip, uint32_t colour, bool flag, int32_t variant);   // MtxEfcData::Draw @ 0x36c5a4
void EfcDraw(EfcHost &h, EfcGfx &g, uint64_t e, uint64_t matrix);              // MtxEfcCtrl::Draw @ 0x36cd44
void EfcManagerDraw(EfcHost &h, EfcGfx &g, uint64_t mgr, uint64_t matrix);     // MtxEfcManager::Draw @ 0x36d930

uint64_t TexMgrGet(Host &h, uint64_t tm, int32_t i);                  // MtxTextureManager::Get @ 0x37f1e0
uint64_t TexMgrAllocRef(Host &h, uint64_t tm, int32_t id);            // AllocReferenceWork @ 0x37f29c
uint64_t TexMgrGetRef(Host &h, uint64_t tm, int32_t id);              // GetReferenceWork @ 0x37f340
void TexMgrFreeRef(EfcDrawHost &h, uint64_t tm, uint64_t tex);        // FreeReferenceWork @ 0x37f2fc
void TexMgrInitRef(EfcDrawHost &h, uint64_t tm, int32_t n, int32_t m);  // InitReferenceWork(int, int) @ 0x37f20c
void TexInitRef(Host &h, uint64_t tex);                               // MtxTexture::InitReferenceWork @ 0x37e070

void SprReset(Host &h, uint64_t s);                                   // MtxSpriteManager::Reset @ 0x37b60c
void SprSort(Host &h, uint64_t s);                                    // Sort @ 0x37b658
// SetTexture @ 0x37b704 (f: the eight floats), SetAnime @ 0x37b78c, SetObj @ 0x37b7f4, SetEffect @ 0x37b85c.
bool SprSetTexture(Host &h, uint64_t s, uint64_t tex, const float *f, int32_t prio, int32_t a, int32_t b, int32_t c);
bool SprSetNode(Host &h, uint64_t s, int32_t type, uint64_t p, int32_t prio);  // type 2 / 3 / 4
// SetAnimeManager @ 0x37b8c4 (type 2, priority +0x98), SetObjctManager @ 0x37b940 (3, +0x160), SetEffectManager
// @ 0x37b9bc (4, +0x11c): every linked element with +0x19 set.
void SprSetManager(Host &h, uint64_t s, int32_t type, uint64_t mgr);
void SprDraw(Host &h, SprSink &sink, uint64_t s);                     // Draw @ 0x37ba38
// The verified per-node calls (MtxGraphics3D::DrawImageEx, MtxAnmCtrl::Draw, MtxObjCtrl::Draw, MtxEfcCtrl::Draw).
struct SprDefaultSink : SprSink {
    EfcHost &h;
    EfcGfx &g;
    SprDefaultSink(EfcHost &host, EfcGfx &gfx) : h(host), g(gfx) {}
    void Image(uint64_t tex, const float *f, int32_t flip, uint32_t colour, int32_t mode) override;
    void Anime(uint64_t anm) override;
    void Obj(uint64_t obj) override;
    void Effect(uint64_t efc) override;
};

// BattleClass::EffectPlay(int, int, MtxObjCtrl *, MtxObjCtrl *, int, int, int) @ 0x3980a0: the effect or 0.
uint64_t BtlEffectPlay(BtlEfcHost &h, int32_t type, int32_t id, uint64_t base, uint64_t target, int32_t variant,
                       int32_t layer, int32_t item);
// EffectPlay(int, int, BTLACT *, BTLACT *, int) @ 0x398edc and (..., int, int) @ 0x398f44 (the actors' objects).
uint64_t BtlEffectPlayAct(BtlEfcHost &h, int32_t type, int32_t id, uint64_t act, uint64_t target, int32_t variant,
                          int32_t layer);
void BtlFreeEfcCtrl(BtlEfcHost &h, uint64_t e);                            // @ 0x3988f4
void BtlSetEfcData(BtlEfcHost &h, uint64_t e, int32_t type, int32_t id);   // @ 0x398e80
void BtlEfcCtrlWorkExec(BtlEfcHost &h, uint64_t ev);                       // @ 0x386b1c
uint64_t BtlPlayDamageEfc(BtlEfcHost &h, uint64_t act, bool first);        // @ 0x3a22d0
uint64_t BtlPlayMissEfc(BtlEfcHost &h, uint64_t act);                      // @ 0x3a2574
uint64_t BtlPlayStanEfc(BtlEfcHost &h, uint64_t act);                      // @ 0x3a273c
void BtlPlayAttackMotion(BtlEfcHost &h, uint64_t act);                     // @ 0x3a3c58
void BtlPlayAttackEffect(BtlEfcHost &h, uint64_t act, bool all);           // @ 0x3a3de8

// Milestone 94: the remaining effect starters and the battle's effect-pool reset / release.
constexpr size_t kParticleSize = 0x1d0;
void ParticleInitialize(uint8_t *p);                // MtxParticle::Initialize @ 0x376f04 (Finalize @ 0x377030: the same)
void ObjFinalize(Host &h, uint8_t *o);              // MtxObjCtrl::Finalize @ 0x3767dc
// The original's are void; these return the started effect (0: none) for the live hooks.
uint64_t BtlPlayMagicStartEffect(BtlEfcHost &h, uint64_t act, int32_t id);                // @ 0x3a4304
uint64_t BtlPlayActionEffect(BtlEfcHost &h, int32_t id, uint64_t act, uint64_t other, int32_t layer);  // @ 0x399574
void BtlPlayTargetMagicEffect(BtlEfcHost &h, uint64_t mgc, uint64_t caster, bool flag);   // @ 0x3a4414
void BtlSetTargetPalRotate(BtlEfcHost &h, int32_t colour);                                // @ 0x3a4874
uint32_t ColorTblWord(uint32_t i);   // [GameClass::_color_tbl @ 0x319a50 + 4 i], i < 255
void BtlInitEffectWork(BtlEfcHost &h, int32_t n);    // @ 0x382e18
void BtlReleaseEffectWork(BtlEfcHost &h);            // @ 0x383398

// Milestone 97: the effect images (BattleClass::ReadPackBufferImage @ 0x398fa0, ReadWeaponImage @ 0x3993d0: the
// texture slot or -1) and EfcCtrlWorkDraw @ 0x398d64 (MtxEfcManager::Draw on GetEfcManager()).
int32_t BtlReadPackBufferImage(BtlEfcHost &h, int32_t a, int32_t b, int32_t c);
int32_t BtlReadWeaponImage(BtlEfcHost &h, int32_t a, int32_t b);

}  // namespace ffd::mtx
