// mtx_anm.h -- the engine's animation player (Milestone 91): MtxAnmCtrl (0xf0 bytes), the MtxAnmData record it
// holds at +0xa0 (0x48 bytes), MtxObjCtrl (0x1b8 bytes, its animator at +0x70) and the two managers' Exec /
// IsObjMoving, on byte images of the original's objects (libjniproxy.so v1.2.0).
//
// MtxAnmCtrl (offsets):
//   +0x19 u8 linked / active (the managers skip 0)    +0x1a u8 playing (Exec adds +0x94 to +0x88)
//   +0x1e u8 visible (Draw)                           +0x20 s8 type (0 an anime, 1 one image)
//   +0x28 MtxTexture ** image list (_MALLOC)          +0x30 s32 its count
//   +0x38 Rectf (type 1: u, v, w, h)                  +0x48 vector3 position, +0x54 vector3 offset
//   +0x60 s32 flip   +0x64 u32 colour (r << 24 | g << 16 | b << 8 | a)
//   +0x68 vector3 scale, +0x74 f32 rotation (degrees), +0x78 vector3 scale 2
//   +0x84 s32 anime id   +0x88 f32 frame (time)   +0x8c s32 forced anime id (-1 none)
//   +0x90 f32 (-1.0)     +0x94 f32 speed (1.0)    +0x98 s32
//   +0xa0 MtxAnmData (0x48): +0 block, +8 s32 anime count, +0xc s32 cell count, +0x10 s32 image max,
//         +0x14 u8 half-texel flag, +0x18 header + 8, +0x20 cells (10 bytes), +0x28 animes (16 bytes),
//         +0x30 loops (6 bytes), +0x38 frames (8 bytes), +0x40 parts (20 bytes)
// MtxObjCtrl: +0x19 active, +0x1a playing, +0x28 vector3 position, +0x34 vector3 offset, +0x40 s32 facing,
//   +0x44 color4f, +0x54 f32 rotation, +0x58 vector3 scale, +0x70 MtxAnmCtrl, +0x174 s32 after-images (& 3),
//   +0x178 u8 moving, +0x17c s32 step, +0x180 s32 steps, +0x184 vector3 from, +0x190 vector3 to,
//   +0x19c s32 anime id after the move (-1 none), +0x1b0 s32 tick counter.
//
// Pointers are stored as 64-bit addresses; Host::Read resolves them (anime data, image lists, textures) and
// Host::Malloc / Free stand for _MALLOC / _FREE (setMemoryListType(10) around them is platform book-keeping).
// Draw decisions go to AnmGfx (MtxGraphics3D's calls in order); the renderer or the parity harness implements it.
//
// This software may be modified and distributed under the terms of the MIT license.

#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace ffd::mtx {

constexpr size_t kAnmSize = 0xf0, kAnmDataSize = 0x48, kObjSize = 0x1b8;

// The parity canary (tools/parity/anm_cases --canary): MtxObjCtrl's facing (+0x40) is not copied to the animator's
// flip (+0xd0), the "drop the flip" mutation the harnesses must catch.
extern bool g_anm_canary;

float MathMinF(float a, float b);  // MATH_MINF @ 0x380688: a when a < b, else b (equal, a NaN: b)
float MathMaxF(float a, float b);  // MATH_MAXF @ 0x380694: a when a > b, else b

struct Host {
    virtual ~Host() = default;
    // The bytes at `addr` (n of them), or nullptr when unmapped (read as zeros).
    virtual const uint8_t *Read(uint64_t addr, size_t n) = 0;
    virtual uint8_t *Write(uint64_t addr, size_t n) = 0;
    virtual uint64_t Malloc(int32_t n) = 0;  // _MALLOC (memory list type 10)
    virtual void Free(uint64_t p) = 0;       // _FREE
};

// MtxGraphics3D's calls, in the order the original makes them.
struct AnmGfx {
    virtual ~AnmGfx() = default;
    virtual void PushMatrix() {}
    virtual void PopMatrix() {}
    virtual void Translate(float, float, float) {}
    virtual void Flip(int32_t) {}
    virtual void RotateRad(float) {}  // about the axis at 0x318034
    virtual void Scale(float, float, float, float) {}
    virtual void DrawImageEx(uint64_t /*tex*/, float /*x*/, float /*y*/, float /*w*/, float /*h*/, float /*u*/,
                             float /*v*/, float /*uw*/, float /*vh*/, int32_t /*flip*/, uint32_t /*color*/,
                             int32_t /*mode*/) {}
};

// Leaf helpers.
uint32_t Color4fToRGBA(const uint8_t *c);                   // color4f::ToRGBA @ 0x3676b8
void Color4bMul(uint8_t *c, const uint8_t *o);              // color4b::Mul @ 0x3672ec
void Vector3Add(uint8_t *v, const uint8_t *o);              // vector3::Add @ 0x363d58

// MtxAnmData (an image of 0x48 bytes).
void AnmDataInitialize(uint8_t *d);
void AnmDataSetData(Host &h, uint8_t *d, uint64_t buf, int32_t off);
void AnmDataSetDataRef(uint8_t *d, const uint8_t *src);
int32_t AnmDataCalcLoopFrame(Host &h, const uint8_t *d, int32_t anim, int32_t time);
int32_t AnmDataCalcFrameIndex(Host &h, const uint8_t *d, int32_t anim, int32_t time);
void AnmDataDraw(Host &h, AnmGfx &g, const uint8_t *d, uint64_t images, int32_t anim, int32_t time, float px,
                 float py, float pz, int32_t flip, uint32_t color);

// MtxAnmCtrl (an image of 0xf0 bytes).
void AnmInitialize(uint8_t *a);
void AnmFinalize(Host &h, uint8_t *a);
void AnmRelease(Host &h, uint8_t *a);
void AnmSetAnimeData(Host &h, uint8_t *a, uint64_t buf, int32_t off);
void AnmSetAnimeDataD(Host &h, uint8_t *a, const uint8_t *data);
void AnmCopyAnimeData(Host &h, uint8_t *a, const uint8_t *src);
void AnmSetParentData(Host &h, uint8_t *a, const uint8_t *src);
void AnmSetImageList(Host &h, uint8_t *a, int32_t i, uint64_t tex);
void AnmSetAnimeID(uint8_t *a, int32_t id);
void AnmExec(uint8_t *a);
void AnmDraw(Host &h, AnmGfx &g, const uint8_t *a);
void AnmManagerExec(const std::vector<uint8_t *> &list);  // the manager's linked list, in order

// MtxObjCtrl (an image of 0x1b8 bytes).
void ObjInitialize(uint8_t *o);
void ObjUpdateParam(uint8_t *o);
void ObjExec(uint8_t *o);
void ObjDraw(Host &h, AnmGfx &g, uint8_t *o);
void ObjManagerExec(const std::vector<uint8_t *> &list);
bool ObjManagerIsMoving(const std::vector<const uint8_t *> &list);

// What a drawn animator shows (the renderer's inputs, read from the verified state): the anime id Draw picks,
// the frame index MtxAnmData::Draw's walk lands on (-1: nothing drawn: hidden, no data, or no such anime),
// the flip (+0x60) and the position Draw translates to.
struct AnmShown {
    bool visible = false;
    int32_t anime = -1, time = 0, frame = -1, flip = 0;
    float x = 0.f, y = 0.f;
};
AnmShown AnmShownState(Host &h, const uint8_t *a);

}  // namespace ffd::mtx
