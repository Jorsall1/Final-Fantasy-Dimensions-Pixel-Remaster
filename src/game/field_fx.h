// field_fx.h -- FieldClass's scene presentation state (Milestone 103): the screen shake (FieldClass+0xda70..0xdab0),
// the fade / flash block (+0x1c..+0x40) and its draw decisions, GetSceneEffectActive, the draw order of the map
// layers, charas and field effects (SortIndexOfChara / GameClass::IndexSort / DrawMapAll) and CallItemEvent (a field
// spell's item event, the menu's Teleport).
//
// Verified 1:1 against libjniproxy.so under unicorn (tools/parity/emu_fieldfx.py):
//   FieldClass::InitShakeInfo()                             @ 0x3c58c8..0x3c58ec
//   FieldClass::ScriptShake(char*)                          @ 0x3c5940..0x3c5a80
//   FieldClass::MoveShake()                                 @ 0x3c5a80..0x3c5e30
//   FieldClass::InitFadeInfo()                              @ 0x3c5e30..0x3c5e44
//   FieldClass::SetFade(int, int, int, int)                 @ 0x3c5e44..0x3c5e70
//   FieldClass::MoveFade()                                  @ 0x3c5e70..0x3c5f60
//   FieldClass::DrawFade(MtxGraphics3D*, int*)              @ 0x3c5f60..0x3c608c
//   FieldClass::GetSceneEffectActive()                      @ 0x3c0f64..0x3c1018
//   FieldClass::SortIndexOfChara(MtxGraphics3D*, intarray)  @ 0x3bf95c..0x3bfebc
//   FieldClass::DrawMapAll(MtxGraphics3D*, matrix44*)       @ 0x3bef08..0x3bf080
//   GameClass::IndexSort(intarray, intarray, bool)          @ 0x3eaef8..0x3eafa4
//   FieldClass::CallItemEvent(int)                          @ 0x3d1d94..0x3d1ef0
//   FieldClass::SetEncountEffect(int) / (int, int)          @ 0x3c1264..0x3c12bc / 0x3c12bc..0x3c1314
//   FieldClass::MoveEncountEffect()                         @ 0x3b5c5c..0x3b5c70
//   FieldClass::DrawEncountEffect(MtxGraphics3D*)           @ 0x3b5d10..0x3b5d24
//   FieldClass::DrawEncountEffect(MtxGraphics3D*, int x5)   @ 0x3c13fc..0x3c16ec
//   MATH_ABSF(float)                                        @ 0x3806a0..0x3806b0
//   GameClass::DrawWipe(MtxGraphics3D*, int, int, int, bool) @ 0x3dc248..0x3dc444
//   FieldClass::InitFog()                                   @ 0x3c3418..0x3c3480
//   FieldClass::Set3DFog(MtxGraphics3D&, bool)              @ 0x3bede4..0x3bef08
//   Micro3DApp_sin(int)                                     @ 0x3ad088..0x3ad0b4
//   MATH_MIN(int, int)                                      @ 0x380664..0x380670
//   GameClass::setColor(int) / fillRect(int, int, int, int)  @ 0x3ad5b4..0x3ad5cc / 0x3ad5e0..0x3ad5fc
//   MoveScript FADE / FLASH / SHAKE (0x2a..0x2c)            @ 0x3d3804..0x3d38dc (+ the wait tails 0x3d46d8,
//                                                             0x3d4b90)
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <array>
#include <cstdint>

#include "game/field_chara.h"

namespace ffd::game::fieldfx {

// FieldClass+0xda70..0xdab0 (16 words): [0] mode (-1 off, 0 grow, 1 constant, 2 shrink), [1] wave (0 triangle,
// 1 sine, 2 parabola, 3 random), [2] the line's byte 0xc (FL+0x00: bit 0 the scroll shakes, bit 1 every chara),
// [3] the tick counter (mod 0x7fffffff), [4] age, [5] length, [6] / [7] the offsets (FL+0x10 / +0x14), [8] / [9] the
// amplitudes, [10] / [11] the periods, [12] wait for the end, [13] / [14] the chara bits (F+0xdaa4), [15] unused.
struct Shake {
    std::array<int32_t, 16> w{};
    Shake() { w[0] = -1; }
};

// FieldClass+0x1c..+0x40 (9 words): [0] state, [1] next state, [2] type (0 in, 1 out), [3] mode (0 fill, else a
// wipe: DrawWipe mode - 1), [4] colour (GameClass::GetColor r<<24|g<<16|b<<8|a), [5] counter, [6] length, [7] the
// flash colour (FLASH), [8] the flash counter.
struct Fade {
    std::array<int32_t, 9> w{};
};

class Host {
public:
    virtual ~Host() = default;
    virtual void AddTrigger(int32_t kind, int32_t param) = 0;  // FieldClass::AddTrigger
    virtual int32_t Rand(int32_t n) = 0;                       // GameClass::Rand
    // FieldClass::GetCharaOfEventID(id): false for NULL, else the chara's slot word +0x50.
    virtual bool CharaSlotOfEventID(int32_t id, int32_t *slot) = 0;
};

void InitShakeInfo(Shake &s);
void ScriptShake(Host &h, Shake &s, const uint8_t *line);
void MoveShake(Host &h, Shake &s);

void InitFadeInfo(Fade &f);
void SetFade(Fade &f, int32_t type, int32_t mode, int32_t color, int32_t length);
void MoveFade(Host &h, Fade &f);
// MoveScript FLASH (0x2b): +0x38 = GetColor(line[1..3], 0xff), +0x3c = 2 * (s8) line[4].
void ScriptFlash(Fade &f, const uint8_t *line);

// DrawFade's calls on MtxGraphics3D / GameClass (fc69 = field_constant.dat byte 0x69, the flash blink mask).
class FadeGfx {
public:
    virtual ~FadeGfx() = default;
    virtual void DrawWipe(int32_t mode, int32_t counter, int32_t length, bool in) = 0;  // GameClass::DrawWipe
    virtual void SetColor(int32_t color) = 0;                                           // GameClass::SetColor
    virtual void FillRect(int32_t x, int32_t y, int32_t w, int32_t h) = 0;              // GameClass::FillRect
};
void DrawFade(FadeGfx &g, const Fade &f, uint8_t fc69);

// GameClass::DrawWipe's calls: setColor (GameClass+0x10 and MtxGraphics3D+0x4ac), fillRect (MtxGraphics3D::FillRect
// with the colour word) and MtxGraphics3D::FillRect's 8-argument form (four corner RGBA words: top-left, top-right,
// bottom-left, bottom-right).
class WipeGfx {
public:
    virtual ~WipeGfx() = default;
    virtual void SetColor(int32_t c) = 0;
    virtual void FillRect(int32_t x, int32_t y, int32_t w, int32_t h) = 0;
    virtual void FillRect4(int32_t x, int32_t y, int32_t w, int32_t h, int32_t tl, int32_t tr, int32_t bl,
                           int32_t br) = 0;
};
void DrawWipe(WipeGfx &g, int32_t mode, int32_t counter, int32_t length, bool in);
int32_t GetColor(int32_t r, int32_t g, int32_t b, int32_t a);  // GameClass::GetColor (as DrawFade unpacks it)

// MoveScript FADE (0x2a), FLASH (0x2b) and SHAKE (0x2c): `wait` = the result words +0xf454..+0xf468 (wait, kind,
// counter, next, next mode, next force), written only when the line waits (FADE with byte 9, FLASH always, SHAKE
// with its wait flag): {1, 3 / 12 / 14, 0, 1, 0x20100, 0}. Returns false for another opcode.
bool MoveScriptFx(Host &h, Shake &s, Fade &f, const uint8_t *line, int32_t wait[6]);

// GetSceneEffectActive's words.
struct SceneWords {
    int32_t msg_state = 0;   // F+0x340
    int32_t msg_flags = 0;   // F+0x34c
    int32_t fade_state = 0;  // F+0x1c
    int32_t shake_mode = -1; // F+0xda70
    int32_t obl_age = 0, obl_frames = 0;    // F+0xfa0c / +0xfa10
    int32_t zoom_age = 0, zoom_frames = 0;  // F+0xfa20 / +0xfa24
    bool sentence = false;   // FieldClass::IsSentenceActive()
};
int32_t GetSceneEffectActive(const SceneWords &w);

// SortIndexOfChara's inputs (FL = F+0xda78).
struct SortView {
    int32_t mode3d = 0;                 // F+0xaf0
    int32_t effect_count = 0;           // F+0xe460 (the MtxEfcCtrl list at F+0xdc60)
    uint8_t fl0 = 0;                    // FL+0x00
    int32_t shake_x = 0, shake_y = 0;   // FL+0x10 / +0x14
    uint32_t shake_bits[2] = {0, 0};    // F+0xdaa4
    int32_t map_w = 0, map_h = 0;       // FL+0x1a0 / +0x1a4
    int32_t split = 0;                  // FL+0x1b4 = F+0xdc2c (layers above it sort with the charas)
    int32_t layer_count = 0;            // FL+0x1c0
    float scale_x = 1.f, scale_y = 1.f; // FL+0x140 / +0x144
    float fine_x = 0.f, fine_y = 0.f;   // FL+0x219c / +0x21a0
    int32_t g8 = 0;                     // GameClass+8
};

constexpr int32_t kSortMax = 0x144;
constexpr int32_t kSortChara = 0x1000000, kSortLayer = 0x2000000, kSortEffect = 0x4000000;

class SortHost {
public:
    virtual ~SortHost() = default;
    virtual int32_t EffectKey(int32_t i) = 0;                 // [F+0xdc60 + 8 i] +0x11c
    virtual const fieldchr::Layer &LayerAt(int32_t j) = 0;    // [FL+0x1c8] + j * 0x28 (j < the layer count)
    virtual int32_t LayerScroll(int32_t layer, int32_t axis) = 0;  // [[FL+0x130] + layer * 0x30 + 4 axis] (unchecked)
    virtual uint32_t ChipFlags(uint32_t hi, uint32_t lo) = 0; // [[[FL+0x78]][hi]][lo] +8
    virtual uint32_t AttrEffect(uint8_t a) = 0;               // s_AttributeEffectToFlags[a]
    virtual const fieldchr::Chara &CharaAt(int32_t k) = 0;    // F+0xc68 + 0xc8 k
    virtual int8_t ConstByte(int32_t off) = 0;                // [FL+0x2148] (field_constant.dat) + off, signed
    virtual void UnProjectRatio(const float in[3], float out[4]) = 0;  // MtxGraphics3D::UnProjectRatio
};
void IndexSort(int32_t *keys, int32_t n, int32_t *idx, bool ascending);
void SortIndexOfChara(SortHost &h, const SortView &v, int32_t idx[kSortMax]);

// DrawMapAll's calls (in the original's order).
class MapAllGfx {
public:
    virtual ~MapAllGfx() = default;
    virtual void SetDepthTest(bool on) = 0;
    virtual void DrawEffect(int32_t i) = 0;                         // MtxEfcCtrl::Draw on [F+0xdc60 + 8 i]
    virtual void DrawChara(int32_t k) = 0;                          // FieldClass::DrawChara(gfx, F+0xc68 + 0xc8 k, m)
    virtual void DrawMapChips(int32_t j, int32_t x, int32_t y) = 0; // FieldClass::DrawMapChips(gfx, j, x, y)
    virtual int32_t ScrollCur(int32_t j, int32_t axis) = 0;         // [F+0xdba8] + j * 0x30 + 0x28 + 4 axis
};
void DrawMapAll(SortHost &h, MapAllGfx &g, const SortView &v);

// CallItemEvent's calls (the verified event VM on the live game).
class ItemEventHost {
public:
    virtual ~ItemEventHost() = default;
    virtual void OrFlagWord(int32_t i, uint32_t bits) = 0;  // FieldClass+0xe478 + 4 i |= bits (the system flags)
    virtual void CallCommonEvent(int32_t id) = 0;
    virtual int32_t GetCommonEventCount() = 0;
    virtual int32_t MapEventCount() = 0;         // FieldClass+0xf3d8
    virtual int32_t GetEventID(int32_t i) = 0;
    virtual void MoveEvent(int32_t i, bool go) = 0;
};
void CallItemEvent(ItemEventHost &h, const uint8_t *fconst, int32_t item);

// FieldClass+0xfb8c..0xfba4 (the encounter transition): [0] type, [1] counter, [2] length (times * 3 / 2), [3] the
// white fade's start, [4] flags (bit 1: the hero drawn unzoomed on top, bit 3: the white fade), [5] 0.
struct Encount {
    std::array<int32_t, 6> w{};
};
// s_EncountEffectFadeStarts @ 0x318b0c, s_EncountEffectFlags @ 0x318b1c, s_EncountEffectTimes @ 0x318b2c (4 words
// each, contiguous; the 16 words from 0x318b0c).
extern const int32_t kEncountTables[16];
void SetEncountEffect(Encount &e, int32_t type);
void MoveEncountEffect(Encount &e);
float MathAbsF(float v);

// DrawEncountEffect's FieldClass words.
struct EncountView {
    float w = 640.f, h = 384.f, s14 = 1.f;  // F+0xc, F+0x10, F+0x14
    int32_t mode3d = 0;                     // F+0xaf0
    int32_t fb9c = 0;                       // F+0xfb9c (the flags word [4])
    int32_t player_flags = 0;               // [F+0x9a68] +0x48 (the 0xc00 draw bits are hidden around DrawMapField)
    float scale[3] = {1.f, 1.f, 1.f};       // F+0xdbb8
    float save[3] = {1.f, 1.f, 1.f};        // F+0xdbc4
    float mtx[16] = {};                     // F+0xdbd0 (CalcTransposeMatrix's result)
    float fine[3] = {};                     // F+0xfc14 / +0xfc18 / +0xfc1c
    bool efc = false;                       // [F+0xfba8] != NULL
};
class EncountGfx {
public:
    virtual ~EncountGfx() = default;
    virtual void SetDepthTest(bool on) = 0;
    virtual void DrawMapField(float zoom) = 0;   // FieldClass::DrawMapField(gfx, zoom)
    virtual void PushMatrix() = 0;
    virtual void PopMatrix() = 0;
    virtual void Set3DMode() = 0;                // FieldClass::Set3DMode(gfx)
    virtual void SetMatrixMode(int32_t m) = 0;
    virtual void LoadIdentity() = 0;
    virtual void Ortho(float l, float r, float b, float t, float n, float f) = 0;
    virtual void CalcTransposeMatrix(float out[16]) = 0;
    virtual void Scale(float x, float y, float z, float w) = 0;
    virtual void DrawPlayer() = 0;               // FieldClass::DrawChara(gfx, [F+0x9a68], F+0xdbd0)
    virtual void DrawFade() = 0;                 // FieldClass::DrawFade(gfx, F+0x1c)
    virtual void DrawEfc() = 0;                  // MtxEfcCtrl::Draw([F+0xfba8], gfx, NULL)
    virtual void SetColorWord(int32_t c) = 0;    // gfx +0x4ac
    virtual void FillRect(int32_t x, int32_t y, int32_t w, int32_t h) = 0;  // MtxGraphics3D::FillRect
};
void DrawEncountEffect(EncountGfx &g, EncountView &v, int32_t counter, int32_t length, int32_t flags, int32_t fade);
void DrawEncountEffect(EncountGfx &g, EncountView &v, const Encount &e);

// The 3D field's fog (FieldClass+0xf9d0: the colour GetColor(fc[0xa5], fc[0xa6], fc[0xa7], 0xff); +0xf9d4..+0xfa00:
// [0] the fog end (float bits), the rest cleared by InitFog).
struct Fog {
    int32_t color = 0;
    std::array<int32_t, 11> w{};
};
void InitFog(Fog &f, const uint8_t *fconst);
int32_t Micro3DSin(int32_t a);  // Micro3DApp_sin: (int) (sinf(a * 0.0174533) * 4096)
int32_t MathMin(int32_t a, int32_t b);
class FogGfx {
public:
    virtual ~FogGfx() = default;
    virtual void SetFogEnable(bool on) = 0;
    virtual void SetFogLinear(float start, float end) = 0;
    virtual void SetFogColor(float r, float g, float b, float a) = 0;
};
// start = F+0xf8ac, field_h = F+0x10, oblique = F+0xfa00 (the oblique tween's current value).
void Set3DFog(FogGfx &g, Fog &f, const uint8_t *fconst, float start, float field_h, int32_t oblique);

}  // namespace ffd::game::fieldfx
