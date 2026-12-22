// field_drawchara.h -- FieldClass::DrawChara (Milestone 92): the field chara's draw decisions -- its screen
// position (the record's cell centre +0x54 / +0x58, offsets +0x34 / +0x38, height +0x14, the shake and the layer's
// loop wrap), the off-screen cull, the chip flags that hide it (0x40) or draw it half-transparent above a line
// (0x100 with a height below 16: the two scissored passes), its alpha (+0x6c * 255 / field_constant +0x58), the
// 1 / map-scale scale (unless flag 0x20), the second animator of flag 0x8, the texture filters, and the MtxAnmCtrl
// it draws (FieldClass+0x3e68 + slot * 0xf0, slot = +0x50: the anime block +0xac / id / frame the chara code set).
//
// Verified 1:1 against libjniproxy.so under unicorn (tools/parity/emu_fdraw.py):
//   FieldClass::DrawChara(MtxGraphics3D*, int*, matrix44*)                       @ 0x3bfed0..0x3c0340
//   FieldClass::DrawChara(MtxGraphics3D*, int*, int, int, int, int, int, matrix44*) @ 0x3c0340..0x3c0770
//   FieldClass::Get3DAnimeAlphaOfPosition(int, int, int)                          @ 0x3c0770..0x3c08cc
//   FieldClass::DrawCharaShadow(MtxGraphics3D*, int*, int, int, int)              @ 0x3c08cc..0x3c091c
//   FieldClass::IsShakeTargetOfChara(int*)                                        @ 0x3c58ec..0x3c5940
//   MtxAnmData::GetAnimeRect(int)                                                 @ 0x369324..0x36952c
//
// The FieldClass words (View), the layer records / scroll table / chip attributes (Host) and MtxGraphics3D's calls
// (Gfx, in the original's order) are inputs; the animators are byte images (game/mtx_anm.h) the Host hands out.
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <cstdint>

#include "game/field_chara.h"
#include "game/mtx_anm.h"

namespace ffd::game::fielddraw {

// The FieldClass words DrawChara reads (F = FieldClass, FL = F+0xda78).
struct View {
    float screen_w = 0.f, screen_h = 0.f;  // F+0xc, F+0x10 (the cull extents)
    int32_t mode3d = 0;                    // F+0xaf0 (1: the 3D field)
    uint8_t fl_flags = 0;                  // FL+0x00 (bit 1: every chara shakes)
    int32_t shake_x = 0, shake_y = 0;      // FL+0x10, FL+0x14
    uint32_t shake_bits[2] = {0, 0};       // F+0xdaa4 (IndexToOffset / IndexToBit of the slot)
    int32_t map_w = 0, map_h = 0;          // FL+0x1a0, FL+0x1a4 (cells)
    int32_t layer_count = 0;               // FL+0x1c0
    float fine_x = 0.f, fine_y = 0.f;      // FL+0x219c, FL+0x21a0
    float scale[3] = {1.f, 1.f, 1.f};      // F+0xdbc4 (the map scale vector)
    float f8ac = 0.f, f8bc = 0.f, f9d4 = 0.f;  // F+0xf8ac, F+0xf8bc, F+0xf9d4 (the 3D depth range)
    int32_t f8c8 = 0, fa00 = 0, fa14 = 0;      // F+0xf8c8, F+0xfa00, F+0xfa14 (Get3DAnimeAlphaOfPosition)
    uint8_t fconst58 = 0;                  // [GameClass+0x44c90] +0x58 (field_constant.dat: the alpha scale)
};

struct Host {
    virtual ~Host() = default;
    virtual mtx::Host &Mem() = 0;  // the anime data / image lists / textures the animators point at
    // [[FL+0x130] + layer * 0x30 + 4 * axis] (unchecked layer).
    virtual int32_t LayerScroll(int32_t layer, int32_t axis) = 0;
    // FL+0x1c8 + layer * 0x28 (only for 0 <= layer < the layer count).
    virtual const fieldchr::Layer &LayerAt(int32_t layer) = 0;
    // [[[FL+0x78]][chip >> 8]][chip & 0xff] +8 (the chip attribute's flags).
    virtual uint32_t ChipFlags(uint32_t hi, uint32_t lo) = 0;
    // [0x45caf8] (s_AttributeEffectToFlags) [attribute byte].
    virtual uint32_t AttrEffect(uint8_t a) = 0;
    // The animators: F+0x3e68 + slot * 0xf0 (main) and F+0x9d80 + slot * 0xf0 (flag 0x8's), and their addresses.
    virtual uint8_t *Anm(int32_t slot) = 0;
    virtual uint8_t *Anm2(int32_t slot) = 0;
    virtual uint64_t AnmAddr(int32_t slot) = 0;
    virtual uint64_t Anm2Addr(int32_t slot) = 0;
    virtual int32_t Sin(int32_t a) = 0;  // Micro3DApp_sin
};

// MtxGraphics3D's calls (and its words +0x4cc / +0x5b4 / +0x5b8).
struct Gfx {
    virtual ~Gfx() = default;
    virtual void PushMatrix() = 0;
    virtual void PopMatrix() = 0;
    virtual void Translate(float x, float y, float z) = 0;
    virtual void Scale(float x, float y, float z, float w) = 0;
    virtual void SetTransposeMatrix(float x, float y, float z, uint64_t matrix) = 0;
    virtual void BindTexture(uint64_t tex) = 0;
    virtual void SetInterpolateFilter(uint64_t tex, int32_t min, int32_t mag) = 0;
    virtual void UnProject(const float in[3], float out[3]) = 0;
    virtual void UnProjectRatio1(const float in[3], float out[4]) = 0;
    virtual void SetScissor(int32_t x, int32_t y, int32_t w, int32_t h) = 0;
    virtual void ResetScissor() = 0;
    virtual void AnmDraw(uint64_t anm) = 0;  // MtxAnmCtrl::Draw on the animator at that address
    virtual float Word(int32_t off) = 0;     // [gfx + off] (0x4cc, 0x5b4, 0x5b8)
};

// MtxAnmData::GetAnimeRect: x, y, w, h.
void GetAnimeRect(mtx::Host &h, const uint8_t *d, int32_t anim, float out[4]);
bool IsShakeTargetOfChara(const View &v, const fieldchr::Chara &c);
int32_t Get3DAnimeAlphaOfPosition(Host &h, const View &v, int32_t layer, int32_t y);
// The inner DrawChara: (x, y) the screen position, alpha 0..255, mode 1 the half-transparent upper part.
void DrawCharaAt(Host &h, Gfx &g, const View &v, const fieldchr::Chara &c, int32_t x, int32_t y, int32_t alpha,
                 int32_t mode, uint64_t matrix);
void DrawCharaShadow(Host &h, Gfx &g, const fieldchr::Chara &c, int32_t x, int32_t y, int32_t alpha);
// The outer DrawChara: position, cull, chip flags, alpha -> DrawCharaAt.
void DrawChara(Host &h, Gfx &g, const View &v, const fieldchr::Chara &c, uint64_t matrix);

}  // namespace ffd::game::fielddraw
