// field_effect.h -- the field's effects, background layer anime and far backdrop (Milestone 104), on byte images of the
// original's objects like the effect player they run on (game/mtx_efc.h): FieldClass at Host::Field(), BattleClass at
// Host::Btl() (the field borrows BattleClass's 13 BTLACT records as effect anchors), the effect / animator / object
// pools and managers behind the mtx::BtlEfcHost calls.
//
// Verified 1:1 against libjniproxy.so under unicorn (tools/parity/emu_fieldefc.py):
//   FieldClass::GetEffectActor(int)                              @ 0x3c75e8..0x3c7620
//   FieldClass::InitEffect() / InitEffectInfos() / ReleaseEffect() @ 0x3c7620..0x3c76b0 / 0x3c76b0 / 0x3c76f4..0x3c7754
//   FieldClass::MoveEffect() / MoveEffects() / UpdateEffectsActive() @ 0x3c7754 / 0x3c7858 / 0x3c7980..0x3c7a14
//   FieldClass::DrawEffect(MtxGraphics3D*) / MoveEffect(int*)    @ 0x3c7a14..0x3c7a30 / 0x3c7a30..0x3c7c3c
//   FieldClass::GetEffectState(int*) / RemoveEffect(int*)        @ 0x3c7c3c..0x3c7d88 / 0x3c7d88..0x3c7f40
//   FieldClass::GetEffectActorState(BTLACT*)                     @ 0x3c7f40..0x3c7fac
//   FieldClass::AddEffect x 6                                    @ 0x3c7fac..0x3c8528
//   FieldClass::GetEmptyEffectActorIndex() / (int)               @ 0x3c8528..0x3c8640 / 0x3c8640..0x3c8690
//   FieldClass::SetEffect(int*, int x8)                          @ 0x3c8690..0x3c88e4
//   FieldClass::ReleaseEffectActor / GetEffectInfoOfObserveID    @ 0x3c88e4..0x3c8980 / 0x3c8980..0x3c89c8
//   FieldClass::GetEmptyEffectActorObject / SetEffectActor       @ 0x3c89c8..0x3c89e4 / 0x3c89e4..0x3c8a64
//   FieldClass::IsEffectObjectActorActive                        @ 0x3c8a64..0x3c8ac0
//   FieldClass::ToScreenX / ToScreenY, GetCharaAnimePositionX / Y @ 0x3b5f94 / 0x3b6064, 0x3b9428 / 0x3b9470
//   BattleClass::InitBtlAct / AllocObjCtrl / FreeObjCtrl         @ 0x3835c0 / 0x398bc0 / 0x398c20
//   BattleClass::ObjCtrlWorkExec / ObjCtrlWorkDraw               @ 0x386b08 / 0x398ccc (MtxObjManager::Exec / Draw)
//   MoveScript EFFECT / EFFECT_STOP (0x25 / 0x26)                @ 0x3d3668..0x3d377c (+ 0x3d4ff4, 0x3d54bc, 0x3d57f0)
//   FieldClass::InitBGLayerAnime / ReleaseBGLayerAnime / LoadBGLayerImage / SetBGLayerAnime / LoadBGLayerAnime /
//     MoveBGLayerAnime / DrawBGLayerAnime                        @ 0x3c9cb0..0x3ca2dc
//   FieldClass::InitFar / ReleaseFar / GetFarAnime / GetFarAnimeLayerCount / LoadFar / LoadFarImage / SetFarAnime /
//     MoveFar / MoveFarScroll / MoveFarAnime / DrawFar / DrawFarOfBack / DrawFarOfFore @ 0x3c923c..0x3c9cb0
//   FieldClass::LoadResourceImage(int, int)                      @ 0x3bc9ac..0x3bcc58 (the 16 image slots F+0xb18)
//   FieldClass::InitResourceInfo / LoadResource / ReleaseResource @ 0x3aefbc..0x3af28c / 0x3b0708..0x3b07d8 (feanm.dat's
//     animators [F+0xb00], count +0xaf8; feefc.dat's effects [F+0xb10], count +0xb08)
//
// FieldClass words: +0x64 the effect infos (13 x 12 words: [0] state 0 free / 1 added / 2 playing, [1] index, [2] flags,
// [3] / [4] the anchors' chara slots, [5] / [6] their BTLACT indices, [7] observe id, [8..11] the anchors' positions),
// +0x2d8 the infos' MtxEfcCtrl pointers, +0xdc60 / +0xe460 the playing effects (the draw order's list),
// +0xdaf8 far on, +0xdb00 its 3 animators, +0xdb18 the scroll, +0xdb20 the anime's rectangle, +0xdb30 / +0xdb3c the
// layers' offsets; +0xdb48 the background anime (u8 on, +4 anime, +8 palette, +0xc / +0x10 its speed, +0x18 the
// animator, +0x28 the rectangle, +0x38 / +0x3c the scroll).
// Info flags: 1 the script waits, 2 released at its end (else it stays until EFFECT_STOP), 4 / 8 an anchor is tracked,
// 0x10 / 0x20 which one follows its chara, 0x100 / 0x200 the positions are cells, 0x1000 / 0x2000 screen positions.
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <cstdint>

#include "game/mtx_efc.h"

namespace ffd::game::fieldefc {

constexpr int32_t kInfos = 13;
constexpr uint64_t kActBase = 0x1a8, kActSize = 0x840;  // BattleClass+0x1a8: the BTLACT array

// The parity canary (fieldefc_cases --canary): a tracked anchor drawn 16 rows low, the far layers' parallax not halved,
// the background anime's loop one tile short.
extern bool g_canary;

struct Host : mtx::BtlEfcHost {
    virtual uint64_t Field() = 0;  // FieldClass
    virtual uint64_t Btl() = 0;    // BattleClass (GameClass+0x44d80)
    virtual const uint8_t *FieldConstant() = 0;             // [GameClass+0x44c90]
    virtual uint64_t FieldAnimeFile() = 0;                  // [GameClass+0x4de78] (feanm.dat)
    virtual uint64_t FieldEffectFile() = 0;                 // [GameClass+0x4de80] (feefc.dat)
    virtual void SetTriggerEffectEnd(int32_t index) = 0;    // FieldClass::SetTriggerEffectEnd (VERIFIED)
    virtual uint64_t CharaOfEventID(int32_t id) = 0;        // FieldClass::GetCharaOfEventID's record, 0 none
    // PaletteCtrlClass::ReadResourceImageForICP([GameClass+0x180], "feimg<image>_<palette>.dat", slot).
    virtual void ReadFieldImage(int32_t image, int32_t palette, int32_t slot) = 0;
};

// The draws' MtxGraphics3D calls besides the animators'.
struct Gfx : mtx::EfcGfx {
    virtual void SetDepthTest(bool) {}
    virtual void UnProject(float *v) = 0;                    // MtxGraphics3D::UnProject(vector3&) -> vector3
    virtual void UnProjectRatio(const float *v, float *out) = 0;  // -> vector4
    virtual int32_t GetDestinationHeight() = 0;
    // MtxGraphics3D::Project(vector2&, vector4&, matrix44& x 3): the result's x.
    virtual float ProjectX(const float *p, const float *ratio) = 0;
    virtual void DrawAnime(uint64_t anm) = 0;                // MtxAnmCtrl::Draw
    virtual void DrawObj(uint64_t obj) = 0;                  // MtxObjCtrl::Draw
};

// ---- effects
uint64_t GetEffectActor(Host &h, int32_t i);
void InitEffectInfos(Host &h);
void InitEffect(Host &h);
void ReleaseEffect(Host &h);
void MoveEffect(Host &h);
void MoveEffects(Host &h);
void MoveEffectInfo(Host &h, uint64_t info);  // MoveEffect(int*)
void UpdateEffectsActive(Host &h);
void DrawEffect(Host &h, Gfx &g);
int32_t GetEffectState(Host &h, uint64_t info);
int32_t GetEffectActorState(Host &h, uint64_t act);
void RemoveEffect(Host &h, uint64_t info);
// The 12-argument AddEffect; the overloads' argument shuffles are the MoveScript ones' below. 0: no free info / actors.
uint64_t AddEffect(Host &h, int32_t type, int32_t id, int32_t flags, int32_t variant, int32_t layer, int32_t chara_a,
                   int32_t chara_b, int32_t xa, int32_t ya, int32_t xb, int32_t yb, int32_t observe);
uint64_t AddEffect5(Host &h, int32_t type, int32_t id, int32_t x, int32_t y, int32_t observe);
uint64_t AddEffectCC(Host &h, int32_t type, int32_t id, int32_t flags, int32_t variant, int32_t layer, uint64_t a,
                     uint64_t b, int32_t observe);
uint64_t AddEffectCP(Host &h, int32_t type, int32_t id, int32_t flags, int32_t variant, int32_t layer, uint64_t a,
                     int32_t xb, int32_t yb, int32_t observe);
uint64_t AddEffectPC(Host &h, int32_t type, int32_t id, int32_t flags, int32_t variant, int32_t layer, int32_t xa,
                     int32_t ya, uint64_t b, int32_t observe);
uint64_t AddEffectPP(Host &h, int32_t type, int32_t id, int32_t flags, int32_t variant, int32_t layer, int32_t xa,
                     int32_t ya, int32_t xb, int32_t yb, int32_t observe);
int32_t GetEmptyEffectActorIndex(Host &h);
int32_t GetEmptyEffectActorIndex(Host &h, int32_t from);
void SetEffect(Host &h, uint64_t info, int32_t type, int32_t id, int32_t variant, int32_t layer, int32_t xa, int32_t ya,
               int32_t xb, int32_t yb);
void ReleaseEffectActor(Host &h, uint64_t efc, uint64_t act);
uint64_t GetEffectInfoOfObserveID(Host &h, int32_t id);
void SetEffectActor(Host &h, uint64_t act, int32_t x, int32_t y);
bool IsEffectObjectActorActive(Host &h, uint64_t efc, uint64_t obj);
int32_t ToScreenX(Host &h, int32_t layer, int32_t x, float fine);
int32_t ToScreenY(Host &h, int32_t layer, int32_t y, float fine);
int32_t GetCharaAnimePositionX(Host &h, uint64_t chara);
int32_t GetCharaAnimePositionY(Host &h, uint64_t chara);
// MoveScript EFFECT / EFFECT_STOP: wait = the result's words +0xf454..+0xf468, written only when the script waits
// ({1, 4, info index, 1, 0x20100, 0}). False for another opcode.
bool MoveScriptEffect(Host &h, const uint8_t *line, int32_t wait[6]);

// ---- BattleClass's object work
void InitBtlAct(Host &h);
uint64_t AllocObjCtrl(Host &h);
void FreeObjCtrl(Host &h, uint64_t obj);
void ObjCtrlWorkExec(Host &h);
void ObjCtrlWorkDraw(Host &h, Gfx &g);

// ---- the field images, the background layer anime and the far backdrop
void InitResourceInfo(Host &h);
void LoadResource(Host &h);
void ReleaseResource(Host &h);
int32_t LoadResourceImage(Host &h, int32_t image, int32_t palette);
void InitBGLayerAnime(Host &h);
void ReleaseBGLayerAnime(Host &h);
void LoadAnimeImages(Host &h, int32_t anime, int32_t palette);  // LoadBGLayerImage = LoadFarImage
void SetBGLayerAnime(Host &h, int32_t i, int32_t anime);
void LoadBGLayerAnime(Host &h, int32_t anime, int32_t palette);
void MoveBGLayerAnime(Host &h);
void DrawBGLayerAnime(Host &h, Gfx &g);
void InitFar(Host &h);
void ReleaseFar(Host &h);
uint64_t GetFarAnime(Host &h, int32_t i);
int32_t GetFarAnimeLayerCount(Host &h);
void LoadFar(Host &h, int32_t anime, int32_t palette);
void SetFarAnime(Host &h, int32_t i, int32_t anime);
void MoveFar(Host &h);
void MoveFarScroll(Host &h);
void MoveFarAnime(Host &h);
void DrawFar(Host &h, Gfx &g);
void DrawFarOfBack(Host &h, Gfx &g, uint64_t anm);
void DrawFarOfFore(Host &h, Gfx &g, uint64_t anm, int32_t x, int32_t y, int32_t k);

}  // namespace ffd::game::fieldefc
