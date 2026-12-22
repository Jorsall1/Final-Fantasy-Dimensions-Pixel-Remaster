// field_minimap.h -- FieldClass's mini map (Milestone 106): the window over the map (MoveMiniMap), the image
// (CreateMiniMapImage), and what is drawn where (the floor's four pieces, the event / vehicle / player markers).
//
// Verified 1:1 against libjniproxy.so under unicorn (tools/parity/emu_mapdraw.py):
//   CreateMiniMapImage                                  @ 0x3c314c..0x3c3418
//   InitMiniMap / LoadMiniMap / ReleaseMiniMap          @ 0x3caa60 / 0x3caa90 / 0x3caab8
//   GetMiniMapStartX / StartY / RangeX / RangeY         @ 0x3caabc / 0x3cab20 / 0x3cab70 / 0x3cab80
//   MoveMiniMap                                         @ 0x3cab90..0x3cac84
//   IsValidMiniMapRange(int x 4)                        @ 0x3cac84..0x3caddc
//   GetMiniMapDistanceX / DistanceY(int *, int)         @ 0x3caddc..0x3cae6c / 0x3cae6c..0x3caefc
//   DrawMiniMap / DrawMiniMapOfFloor                    @ 0x3caf38..0x3cb000 / 0x3cb000..0x3cb21c
//   DrawMiniMapOfEvent / OfPlayer                       @ 0x3cb21c..0x3cb4ac / 0x3cb4ac..0x3cb534
//   DrawMiniMapOfPoint(gfx, int x 5)                    @ 0x3cb534..0x3cb880
//   GetMiniMapFloorPositions                            @ 0x3cb880..0x3cbba4
//   GetMiniMapFloorX1 .. V2, CulcMiniMapFloorW1 .. H2   @ 0x3cbba4..0x3cbd54, 0x3cbf80..0x3cc0e0
//   SetMiniMapFloorPositionOutRange(FaceLT / RT / LB / RB) @ 0x3cbd54..0x3cbf80, 0x3cc0e0
//   GetEventPosition(char *)                            @ 0x3d15a4..0x3d160c
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "game/field_chara.h"

namespace ffd::game::fieldmini {

constexpr int32_t kCells = 60;        // the window's cells
constexpr int32_t kTexture = 0x6e;    // GetTexture(0x6e)

// One piece of the floor: the window cell, the size in cells, the map cell (the texel).
struct Piece {
    int32_t x = 0, y = 0, w = 0, h = 0, u = 0, v = 0;
};
// FieldClass+0xfa28..+0xfaa0.
struct MiniMap {
    int32_t level = 0;                        // +0xfa28: the opacity in %
    int32_t x0 = 0, y0 = 0, x1 = 0, y1 = 0;   // +0xfa2c..+0xfa38: the window on the map
    std::array<Piece, 4> piece{};             // +0xfa3c
    int32_t texture = 0;                      // +0xfa9c
};

// What the functions read: the map and the charas, field_constant.dat (through them), the window's corner
// (g_FiledMiniMapPosition @ 0x4649f8: 0 top left, else top right).
struct View {
    const fieldchr::State &s;
    int32_t corner = 1;
};

class Host {
public:
    virtual ~Host() = default;
    virtual int32_t GetEventCount() = 0;
    virtual const uint8_t *GetEventData(int32_t i) = 0;
    virtual bool CheckEventAppear(int32_t i) = 0;
    virtual int32_t GetCharaOfEventID(int32_t id) = 0;            // the chara's index, -1 NULL
    virtual int32_t GetAfterPosition(int32_t k) = 0;              // FieldClass::GetAfterPosition(int *) (-1: NULL)
    virtual int32_t Variable(int32_t i) = 0;                      // GetReferenceVariable(0, 0, i)
    virtual bool Flag(int32_t i) = 0;                             // IsFlagEnabled(0, i)
    virtual int32_t Blink() = 0;                                  // FieldClass+0xc24
    virtual bool Shown() = 0;                                     // +0xdc33 and GameClass+0x1a15c
    virtual void SetColor(int32_t rgba) = 0;
    virtual void FillRect(int32_t x, int32_t y, int32_t w, int32_t h) = 0;
    virtual bool Texture(int32_t id) = 0;                         // GetTexture(id) is there
    // MtxGraphics3D::DrawImage(tex, x, y, w, h, u, v, uw, vh, flip 0, alpha)
    virtual void DrawImage(float x, float y, float w, float h, float u, float v, float uw, float vh, int32_t alpha) = 0;
};

// CreateMiniMapImage's outside work: the chip records (+0x24 the terrain) and the texture 0x6e.
class ImageHost {
public:
    virtual ~ImageHost() = default;
    virtual int32_t Terrain(uint32_t hi, uint32_t lo) = 0;        // [[[F+0xdaf0]][hi]][lo] +0x24
    // Release, Initialize, CreateTexture(w, h), SetWrapMode; answers the texture's size (+0x40 / +0x44).
    virtual void Create(int32_t w, int32_t h, bool repeat_x, bool repeat_y, int32_t *tw, int32_t *th) = 0;
    virtual void SetImage(const std::vector<uint8_t> &rgba, int32_t w, int32_t h) = 0;
};
int32_t CreateMiniMapImage(ImageHost &h, const fieldchr::State &s);
void InitMiniMap(MiniMap &m);
void LoadMiniMap(ImageHost &h, const fieldchr::State &s, MiniMap &m);
void ReleaseMiniMap(MiniMap &m);

int32_t GetMiniMapStartX(const View &v);
int32_t GetMiniMapStartY(const View &v);
int32_t GetMiniMapRangeX(const View &v);
int32_t GetMiniMapRangeY(const View &v);
void MoveMiniMap(const fieldchr::State &s, MiniMap &m);
bool IsValidMiniMapRange(const View &v, const MiniMap &m, int32_t x, int32_t y, int32_t w, int32_t h);
int32_t GetMiniMapDistanceX(const View &v, const MiniMap &m, int32_t x);
int32_t GetMiniMapDistanceY(const View &v, const MiniMap &m, int32_t y);
void GetMiniMapFloorPositions(const View &v, MiniMap &m);
// The single getters of the pieces (which: 0 X1, 1 Y1, 2 W1, 3 H1, 4 U1, 5 V1, 6 X2, 7 Y2, 8 W2, 9 H2, 10 U2, 11 V2;
// CulcMiniMapFloorW1 / H1 / X2 / Y2 / W2 / H2 are 2, 3, 6, 7, 8, 9 again).
int32_t GetMiniMapFloor(const View &v, const MiniMap &m, int32_t which);
void SetMiniMapFloorPositionOutRange(Piece &p);
void SetMiniMapFloorPositionOutRangeFaceLT(const View &v, const MiniMap &m, Piece &p);
void SetMiniMapFloorPositionOutRangeFaceRT(const View &v, const MiniMap &m, Piece &p);
void SetMiniMapFloorPositionOutRangeFaceLB(const View &v, const MiniMap &m, Piece &p);
void SetMiniMapFloorPositionOutRangeFaceRB(const View &v, const MiniMap &m, Piece &p);
int32_t GetEventPosition(Host &h, const uint8_t *data);
void DrawMiniMap(Host &h, const View &v, MiniMap &m);
void DrawMiniMapOfFloor(Host &h, const View &v, MiniMap &m);
void DrawMiniMapOfEvent(Host &h, const View &v, const MiniMap &m);
void DrawMiniMapOfPlayer(Host &h, const View &v, const MiniMap &m);
void DrawMiniMapOfPoint(Host &h, const View &v, const MiniMap &m, int32_t type, int32_t x, int32_t y, int32_t w,
                        int32_t ch);

}  // namespace ffd::game::fieldmini
