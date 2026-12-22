// field_mapdraw.h -- how FieldClass draws a map (Milestone 106): the frame's order (DrawMainProcess, DrawMapField), the
// 2D and 3D cameras (Set2DMode, Set3DMode), the chips (DrawMapChips: which cells, their animation, the runs of equal
// rows drawn as one quad) and the map name's banner.
//
// Verified 1:1 against libjniproxy.so under unicorn (tools/parity/emu_mapdraw.py):
//   DrawMainProcess(gfx)                                 @ 0x3b5124..0x3b528c
//   Set3DMode(gfx) / Set2DMode(gfx)                      @ 0x3b5774..0x3b5a58 / 0x3b5a58..0x3b5b58
//   GetUpdateChipID(int x 5) / GetUpdateChipIDOfPosition @ 0x3be250..0x3be308 / 0x3be308..0x3be4a8
//   GetScrollCellX / CellY                               @ 0x3be4a8..0x3be508 / 0x3be508..0x3be568
//   GetClearChipID                                       @ 0x3be568..0x3be630
//   IsCurrentChipAnimeOfPosition / GetCurrentChipAnimeOfPosition @ 0x3be630..0x3be6c8 / 0x3be6c8..0x3be7d4
//   IsCurrentChipAnimeOfChipID / GetCurrentChipAnimeOfChipID     @ 0x3be7d4..0x3be7fc / 0x3be7fc..0x3be898
//   ScrollToOffsetCellX / CellY                          @ 0x3be898..0x3be8d8
//   IsCurrentChipAnime / IsCurrentChipPaletteAnime(OfChipID / OfPosition) / GetCurrentChipAnime @ 0x3be8d8..0x3bea3c
//   SetFieldInvertMatrix / DrawMapField(gfx, float)      @ 0x3bea3c..0x3beb1c / 0x3beb1c..0x3bede4
//   DrawMapName / DrawMoveTriggerDamage                  @ 0x3bf080..0x3bf164 / 0x3bf164..0x3bf1dc
//   DrawMapChips(gfx, int x 3) / DrawMapChipBgColor      @ 0x3bf1dc..0x3bf93c / 0x3bf93c..0x3bf95c
//   GameClass::GetMapName(int) / MesCut                  @ 0x3e7b1c..0x3e7b50 / 0x3eb678..0x3eb80c
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <array>
#include <cstdint>
#include <string>

#include "game/field_chara.h"

namespace ffd::game::fielddraw {

// A chip attribute record's words (game/field_load.h ChipAttr): [0] the chip id, [3] animated, [4] 0 round / 1 back and
// forth, [5] its frames, [6] its speed (field_constant +0x91 + i: ticks per frame), [10] palette animated.
using ChipRec = std::array<int32_t, 11>;
class Chips {
public:
    virtual ~Chips() = default;
    virtual const ChipRec &Rec(int32_t hi, int32_t lo) = 0;  // [[[F+0xdaf0]][hi]][lo]
};
struct ChipView {
    const fieldchr::State &s;
    Chips &chips;
    int32_t ticks = 0;  // F+0xc34
    int32_t clear = 0;  // F+0xdc20: the chip outside the map on layer 0
};

bool IsCurrentChipAnime(const ChipRec &r);
bool IsCurrentChipAnimeOfChipID(ChipView &v, int32_t chip);
bool IsCurrentChipAnimeOfPosition(ChipView &v, int32_t layer, int32_t x, int32_t y);
bool IsCurrentChipPaletteAnime(const ChipRec &r);
bool IsCurrentChipPaletteAnimeOfChipID(ChipView &v, int32_t chip);
bool IsCurrentChipPaletteAnimeOfPosition(ChipView &v, int32_t layer, int32_t x, int32_t y);
int32_t GetCurrentChipAnime(const ChipView &v, const ChipRec &r);
int32_t GetCurrentChipAnimeOfChipID(ChipView &v, int32_t chip);
int32_t GetCurrentChipAnimeOfPosition(ChipView &v, int32_t layer, int32_t x, int32_t y);
int32_t GetClearChipID(ChipView &v);
int32_t ScrollToOffsetCell(int32_t scroll);  // ScrollToOffsetCellX and CellY (the same body)
int32_t GetScrollCellX(const fieldchr::State &s, int32_t layer, int32_t scroll, int32_t x);
int32_t GetScrollCellY(const fieldchr::State &s, int32_t layer, int32_t scroll, int32_t y);
int32_t GetUpdateChipIDOfPosition(ChipView &v, int32_t layer, int32_t x, int32_t y);  // -2: nothing there
int32_t GetUpdateChipID(ChipView &v, int32_t layer, int32_t x, int32_t y, int32_t scroll_x, int32_t scroll_y);

// DrawMapChips' calls. `slot`: 0 / 1 = GetTexture(0x6c / 0x6d) and the layer's primitive of it.
class ChipGfx {
public:
    struct Tex {
        int32_t name = 0, w = 1, h = 1;  // +4, +0x40, +0x44
        uint8_t smooth = 0;              // +0x64
    };
    virtual ~ChipGfx() = default;
    virtual Tex Texture(int32_t slot) = 0;
    virtual void BeginPrimitive(int32_t slot) = 0;                  // InitPrimitiveCount, +0 the texture, +0xc = 0x10
    virtual void BindTexture(int32_t slot) = 0;
    virtual void SetFilter(int32_t slot, int32_t filter) = 0;       // SetInterpolateFilter: 0x2600 / 0x2601
    virtual float UnProjectY(float y) = 0;                          // UnProject({0, y, 0}).y: the row in the view
    virtual int32_t DestinationHeight() = 0;
    virtual void UnProjectRatio(float y, float out[4]) = 0;         // UnProjectRatio({0, y, 0})
    virtual float ProjectX(float vx, float vy, const float ratio[4]) = 0;  // Project({vx, vy}, ratio, the 3 matrices).x
    virtual void Vertex(int32_t slot, float x, float y, float z) = 0;
    virtual void TexCoord(int32_t slot, float u, float v) = 0;
    virtual void DrawPrimitive(int32_t slot) = 0;
};
struct ChipCamera {
    float w = 640.f, h = 384.f;        // F+0xc / +0x10
    float fine_x = 0.f, fine_y = 0.f;  // F+0xfc14 / +0xfc18
    int32_t mode3d = 0;                // F+0xaf0
};
void DrawMapChips(ChipGfx &g, ChipView &v, const ChipCamera &cam, int32_t layer, int32_t x, int32_t y);

class FillGfx {
public:
    virtual ~FillGfx() = default;
    virtual void SetColorWord(int32_t c) = 0;                                      // gfx +0x4ac
    virtual void FillRect(int32_t x, int32_t y, int32_t w, int32_t h) = 0;         // MtxGraphics3D::FillRect
};
void DrawMapChipBgColor(FillGfx &g, int32_t x, int32_t y, int32_t color);

// FieldClass's camera words.
struct Camera {
    float w = 640.f, h = 384.f;              // F+0xc / +0x10
    float scale2d = 1.f, scale3d = 1.125f;   // F+0x14 / +0x18 (SceneDraw)
    int32_t mode3d = 0;                      // F+0xaf0
    int32_t oblique = 0, zoom = 0x1000;      // F+0xfa00 / +0xfa14
    int32_t look_z = 0;                      // the look chara's height +0x14
    bool loaded = true;                      // [F+0xdc40] != NULL
    float scale[3] = {1.f, 1.f, 1.f};        // F+0xdbb8
    float save[3] = {1.f, 1.f, 1.f};         // F+0xdbc4
    float billboard[16] = {};                // F+0xdbd0
    float fine[3] = {};                      // F+0xfc14
    float distance = 386.f;                  // F+0xf8ac: the eye to the look point (the fog's start)
    float far_point[4] = {};                 // F+0xf8b0: the projected far edge of the ground
    float viewport[16] = {}, proj[16] = {}, model[16] = {};  // F+0xf8cc / +0xf90c / +0xf94c (inverted)
};
class CameraGfx {
public:
    virtual ~CameraGfx() = default;
    virtual void PushMatrix() = 0;
    virtual void PopMatrix() = 0;
    virtual void SetMatrixMode(int32_t m) = 0;
    virtual void LoadIdentity() = 0;
    virtual void Ortho(float l, float r, float b, float t, float n, float f) = 0;
    virtual void Perspective(float fovy, float aspect, float n, float f) = 0;
    // camera3D::BuildUpVector(angle) on {eye, target, up}
    virtual void BuildUpVector(float cam[9], float angle) = 0;
    virtual void LookAt(const float cam[9]) = 0;
    virtual void UnProjectRatio1(const float in[3], float out[4]) = 0;
    virtual void CalcTransposeMatrix(float out[16]) = 0;
    virtual void MulFlip(float m[16], int32_t flip) = 0;   // m *= CalcFlipMatrix(flip)
    virtual void SetDepthTest(bool on) = 0;
    virtual void SetFogEnable(bool on) = 0;
    virtual void Scale(float x, float y, float z, float w) = 0;
    virtual void ViewPort(float w, float h, float out[16]) = 0;  // matrix44::ViewPort(0, 0, w, h)
    virtual void GetMatrix(int32_t i, float out[16]) = 0;
    virtual void Invert(float m[16]) = 0;
    virtual void DrawFar() = 0;
    virtual void Set3DFog() = 0;
    virtual void DrawBGLayerAnime() = 0;
    virtual void DrawMapAll() = 0;
    virtual void DrawEffect() = 0;
    virtual void DrawScreenFilter() = 0;
};
void Set2DMode(CameraGfx &g, Camera &c);
void Set3DMode(CameraGfx &g, Camera &c);
void SetFieldInvertMatrix(CameraGfx &g, Camera &c);
void DrawMapField(CameraGfx &g, Camera &c, float zoom);

// The banner's text: the name without its line breaks.
std::string MesCut(const std::string &text, const std::string &cut);
class NameGfx {
public:
    virtual ~NameGfx() = default;
    virtual bool HasFont() = 0;                    // gfx +0x4b0
    virtual void SetFontSize(int32_t size) = 0;    // MtxFont::SetSize(size, false)
    virtual void DrawWindow(int32_t x, int32_t y, int32_t w, int32_t h, int32_t alpha) = 0;
    virtual void SetColorWord(int32_t c) = 0;
    virtual int32_t MapNameCount() = 0;            // GameClass+0x1a030
    virtual std::string MapName(int32_t id) = 0;   // [GameClass+0x1a020][id]
    virtual void DrawString(const std::string &s, int32_t x, int32_t y, int32_t align) = 0;
};
std::string GetMapName(NameGfx &g, int32_t id);
void DrawMapName(NameGfx &g, bool shown, int32_t name_id);  // F+0x5b1 / +0x5b4

// DrawMainProcess' parts.
class MainGfx {
public:
    virtual ~MainGfx() = default;
    virtual void DrawMapField(float zoom) = 0;
    virtual void DrawTimer() = 0;
    virtual void DrawMiniMap() = 0;
    virtual void DrawMapName() = 0;
    virtual void DrawSentence() = 0;
    virtual void DrawMoneyWindow() = 0;
    virtual bool IsMovePlayerActiveOfTrigger() = 0;
    virtual bool IsDiseaseDamageEnabled() = 0;
    virtual bool IsDamagedPoison() = 0;
    virtual bool IsDamagedFloor() = 0;
    virtual void FillScreen(int32_t color) = 0;    // gfx +0x4ac, FillRect(0, 0, 640, 384)
    virtual bool CheckSyncEventActive() = 0;
    virtual void DrawMenuButtons() = 0;            // MenuWidget::Draw on [F+0xfbd8]
    virtual void DrawFade() = 0;                   // the block F+0x1c
    virtual void DrawMessage() = 0;
    virtual void DrawMessageSelect() = 0;
    virtual void KeepFade() = 0;                   // F+0x40..+0x64 = F+0x1c..+0x40 (DrawFade of a map change)
    virtual void SetDepthTest(bool on) = 0;
};
struct MainWords {
    bool loaded = true;             // [F+0xdc40] != NULL
    int32_t mode = 0, next = 0;     // F+0xc18 / +0xc20
    int32_t e46c = 0;               // F+0xe46c
};
void DrawMoveTriggerDamage(MainGfx &g);
void DrawMainProcess(MainGfx &g, const MainWords &w);

}  // namespace ffd::game::fielddraw
