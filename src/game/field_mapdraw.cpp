// field_mapdraw.cpp -- how FieldClass draws a map (Milestone 106); see field_mapdraw.h.
//
// This software may be modified and distributed under the terms of the MIT license.
// PARITY-FILE: VERIFIED emu_mapdraw (helpers)
#include "game/field_mapdraw.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "game/mtx_efc.h"

namespace ffd::game::fielddraw {

namespace {

int32_t Add(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) + static_cast<uint32_t>(b)); }
int32_t Sub(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) - static_cast<uint32_t>(b)); }
int32_t Mul(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) * static_cast<uint32_t>(b)); }
int32_t SDiv(int32_t a, int32_t d) { return d == 0 ? 0 : d == -1 ? Sub(0, a) : a / d; }
int32_t SMod(int32_t a, int32_t d) { return Sub(a, Mul(SDiv(a, d), d)); }
float F(int32_t v) { return static_cast<float>(v); }
int32_t I(float v) {  // fcvtzs
    if (v != v) return 0;
    if (v >= 2147483648.f) return 0x7fffffff;
    if (v <= -2147483648.f) return static_cast<int32_t>(0x80000000u);
    return static_cast<int32_t>(v);
}
// TanToDeg @ 0x368280: tanf of the degrees.
float TanToDeg(float deg) {
    const uint32_t k = 0x3c8efa35u;  // pi / 180
    float f;
    std::memcpy(&f, &k, 4);
    return std::tan(deg * f);
}

const fieldchr::Layer *LayerOf(const fieldchr::State &s, int32_t layer) {
    return layer >= 0 && layer < s.map.layer_count ? &s.map.layers[layer] : nullptr;
}
// GetChipIDOfPosition as these functions inline it: 0 outside the map, the layers or on a layer without chips.
int32_t ChipAt(const fieldchr::State &s, int32_t layer, int32_t x, int32_t y) {
    const fieldchr::Layer *l = LayerOf(s, layer);
    if (!l || x < 0 || y < 0 || x >= s.map.width || y >= s.map.height || !l->has_chips) return 0;
    return l->chips[Add(Mul(s.map.width, y), x)];
}
const ChipRec &RecOf(ChipView &v, int32_t chip) { return v.chips.Rec(chip >> 8, chip & 0xff); }

// The 2D camera of Set2DMode / DrawMapField: the view centred on the origin, the fine scroll its half.
void Ortho2D(CameraGfx &g, Camera &c) {
    c.scale[0] = c.scale[1] = c.scale[2] = c.scale2d;
    g.SetMatrixMode(1);
    g.LoadIdentity();
    g.Ortho(c.w * -0.5f, c.w * 0.5f, c.h * 0.5f, c.h * -0.5f, 0.f, 1024.f);
    g.SetMatrixMode(0);
    g.LoadIdentity();
    c.fine[2] = 0.f;
    c.fine[0] = c.w * 0.5f;
    c.fine[1] = c.h * 0.5f;
    g.CalcTransposeMatrix(c.billboard);
}

}  // namespace

// PARITY: VERIFIED FieldClass::IsCurrentChipAnime @ 0x3be8d8 (emu_mapdraw)
bool IsCurrentChipAnime(const ChipRec &r) { return r[3] == 1; }

// PARITY: VERIFIED FieldClass::IsCurrentChipAnimeOfChipID @ 0x3be7d4..0x3be7fc (emu_mapdraw)
bool IsCurrentChipAnimeOfChipID(ChipView &v, int32_t chip) { return IsCurrentChipAnime(RecOf(v, chip)); }

// PARITY: VERIFIED FieldClass::IsCurrentChipAnimeOfPosition @ 0x3be630..0x3be6c8 (emu_mapdraw)
bool IsCurrentChipAnimeOfPosition(ChipView &v, int32_t layer, int32_t x, int32_t y) {
    return IsCurrentChipAnimeOfChipID(v, ChipAt(v.s, layer, x, y));
}

// PARITY: VERIFIED FieldClass::IsCurrentChipPaletteAnime @ 0x3be910 (emu_mapdraw)
bool IsCurrentChipPaletteAnime(const ChipRec &r) { return r[10] == 1; }

// PARITY: VERIFIED FieldClass::IsCurrentChipPaletteAnimeOfChipID @ 0x3be8e8..0x3be910 (emu_mapdraw)
bool IsCurrentChipPaletteAnimeOfChipID(ChipView &v, int32_t chip) { return IsCurrentChipPaletteAnime(RecOf(v, chip)); }

// PARITY: VERIFIED FieldClass::IsCurrentChipPaletteAnimeOfPosition @ 0x3be920..0x3be9b8 (emu_mapdraw)
bool IsCurrentChipPaletteAnimeOfPosition(ChipView &v, int32_t layer, int32_t x, int32_t y) {
    return IsCurrentChipPaletteAnimeOfChipID(v, ChipAt(v.s, layer, x, y));
}

// PARITY: VERIFIED FieldClass::GetCurrentChipAnime @ 0x3be9b8..0x3bea3c (emu_mapdraw): the frame of the tick, round
// (0) or back and forth (1), as a chip id
int32_t GetCurrentChipAnime(const ChipView &v, const ChipRec &r) {
    const int32_t step = SDiv(v.ticks, v.s.fconst[0x91 + r[6]]), n = r[5];
    int32_t f = 0;
    if (r[4] == 0) {
        f = SMod(step, n);
    } else if (r[4] == 1) {
        const int32_t m = Sub(n, 1), d = Sub(SMod(step, Mul(m, 2)), m);
        f = Sub(m, d < 0 ? Sub(0, d) : d);
    }
    return Add(r[0], f);
}

// PARITY: VERIFIED FieldClass::GetCurrentChipAnimeOfChipID @ 0x3be7fc..0x3be898 (emu_mapdraw)
int32_t GetCurrentChipAnimeOfChipID(ChipView &v, int32_t chip) { return GetCurrentChipAnime(v, RecOf(v, chip)); }

// PARITY: VERIFIED FieldClass::GetCurrentChipAnimeOfPosition @ 0x3be6c8..0x3be7d4 (emu_mapdraw)
int32_t GetCurrentChipAnimeOfPosition(ChipView &v, int32_t layer, int32_t x, int32_t y) {
    return GetCurrentChipAnimeOfChipID(v, ChipAt(v.s, layer, x, y));
}

// PARITY: VERIFIED FieldClass::GetClearChipID @ 0x3be568..0x3be630 (emu_mapdraw)
int32_t GetClearChipID(ChipView &v) {
    if (v.clear == 0) return -2;
    return IsCurrentChipAnimeOfChipID(v, v.clear) ? GetCurrentChipAnimeOfChipID(v, v.clear) : v.clear;
}

// PARITY: VERIFIED FieldClass::ScrollToOffsetCellX / CellY @ 0x3be898..0x3be8d8 (emu_mapdraw): the pixel's cell
// (rounded down below 0 too)
int32_t ScrollToOffsetCell(int32_t scroll) {
    const int32_t v = scroll < 0 ? Sub(scroll, 0x1f) : scroll;
    return (v < 0 ? Add(v, 0x1f) : v) >> 5;
}

// PARITY: VERIFIED FieldClass::GetScrollCellX @ 0x3be4a8..0x3be508 (emu_mapdraw)
int32_t GetScrollCellX(const fieldchr::State &s, int32_t layer, int32_t scroll, int32_t x) {
    const int32_t c = Add(x, ScrollToOffsetCell(scroll));
    const fieldchr::Layer *l = LayerOf(s, layer);
    return l && l->loop_x ? SMod(Add(s.map.width, c), s.map.width) : c;
}

// PARITY: VERIFIED FieldClass::GetScrollCellY @ 0x3be508..0x3be568 (emu_mapdraw)
int32_t GetScrollCellY(const fieldchr::State &s, int32_t layer, int32_t scroll, int32_t y) {
    const int32_t c = Add(y, ScrollToOffsetCell(scroll));
    const fieldchr::Layer *l = LayerOf(s, layer);
    return l && l->loop_y ? SMod(Add(s.map.height, c), s.map.height) : c;
}

// PARITY: VERIFIED FieldClass::GetUpdateChipIDOfPosition @ 0x3be308..0x3be4a8 (emu_mapdraw): the chip drawn at a cell:
// its animation's frame, off the map layer 0's clear chip, else nothing (-2)
int32_t GetUpdateChipIDOfPosition(ChipView &v, int32_t layer, int32_t x, int32_t y) {
    if (x < 0 || y < 0 || x >= v.s.map.width || y >= v.s.map.height) return layer == 0 ? GetClearChipID(v) : -2;
    if (IsCurrentChipAnimeOfPosition(v, layer, x, y)) return GetCurrentChipAnimeOfPosition(v, layer, x, y);
    return ChipAt(v.s, layer, x, y);
}

// PARITY: VERIFIED FieldClass::GetUpdateChipID @ 0x3be250..0x3be308 (emu_mapdraw)
int32_t GetUpdateChipID(ChipView &v, int32_t layer, int32_t x, int32_t y, int32_t scroll_x, int32_t scroll_y) {
    return GetUpdateChipIDOfPosition(v, layer, GetScrollCellX(v.s, layer, scroll_x, x),
                                     GetScrollCellY(v.s, layer, scroll_y, y));
}

// PARITY: VERIFIED FieldClass::DrawMapChips @ 0x3bf1dc..0x3bf93c (emu_mapdraw): the layer's rows from 96 px above the
// view to 32 px below it, each clipped to the view and its columns taken from where the view's two edges meet it (3D:
// more of them far away); neighbours that continue each other in the chip image's row are one quad, its texels inset by
// half of one.
void DrawMapChips(ChipGfx &g, ChipView &v, const ChipCamera &cam, int32_t layer, int32_t x, int32_t y) {
    const fieldchr::Map &m = v.s.map;
    const float sx = cam.fine_x + F(x), sy = cam.fine_y + F(y);
    float inv_w[2], inv_h[2];
    bool used[2] = {false, false};
    for (int32_t i = 0; i < 2; ++i) {
        const ChipGfx::Tex t = g.Texture(i);
        g.BeginPrimitive(i);
        inv_w[i] = 1.f / F(t.w);
        inv_h[i] = 1.f / F(t.h);
        if (!t.name) continue;
        g.BindTexture(i);
        g.SetFilter(i, t.smooth && cam.mode3d == 1 ? 0x2600 : 0x2601);
    }
    const int32_t r0 = I((sy - (cam.h * 0.5f + 96.f)) * 0.03125f), r1 = I((sy + (cam.h * 0.5f + 32.f)) * 0.03125f);
    const fieldchr::Layer *l = LayerOf(v.s, layer);
    for (int32_t r = r0; r < r1; ++r) {
        const float y0 = F(static_cast<int32_t>(static_cast<uint32_t>(r) << 5)) - sy, y1 = y0 + 32.f;
        const float top = g.UnProjectY(y0), bottom = g.UnProjectY(y1);
        if (top < 0.f || bottom > F(g.DestinationHeight())) continue;
        float ratio[4];
        g.UnProjectRatio(y0, ratio);
        const float left = g.ProjectX(0.f, top, ratio), right = g.ProjectX(cam.w, top, ratio);
        const int32_t c0 = I((sx + left + -32.f) * 0.03125f), c1 = I((sx + right + 32.f) * 0.03125f);
        if (c0 > c1) continue;
        const int32_t n = std::min(Add(Sub(c1, c0), 1), 256);  // (256: the original's row buffers)
        std::array<int32_t, 256> image, col, row;
        for (int32_t i = 0; i < n; ++i) {
            const size_t k = static_cast<size_t>(i);
            image[k] = -1;
            const int32_t cx = l && l->loop_x ? SMod(Add(Add(c0, m.width), i), m.width) : Add(c0, i);
            const int32_t cy = l && l->loop_y ? SMod(Add(m.height, r), m.height) : r;
            const int32_t chip = GetUpdateChipIDOfPosition(v, layer, cx, cy);
            if (chip == -2 || ((chip & 0xff) | (chip >> 8)) == 0) continue;
            if (chip >> 8 > 1) continue;  // (a third image: the original reads past its two primitives; no such chip)
            image[k] = chip >> 8;
            col[k] = chip & 0xf;
            row[k] = (chip & 0xff) >> 4;
        }
        for (int32_t i = 0; i < n;) {
            const size_t k = static_cast<size_t>(i);
            const int32_t t = image[k];
            if (t < 0) {
                ++i;
                continue;
            }
            int32_t run = 1;
            while (i + run < n) {
                const size_t q = static_cast<size_t>(i + run);
                if (image[q] != t || row[q] != row[k] || col[k] + run != col[q]) break;
                ++run;
            }
            const size_t ti = static_cast<size_t>(t);
            const float u0 = (F(col[k] << 5) + 0.5f) * inv_w[ti], u1 = (F((run + col[k]) << 5) + -0.5f) * inv_w[ti];
            const float v0 = (F(row[k] << 5) + 0.5f) * inv_h[ti], v1 = (F((row[k] << 5) + 0x20) + -0.5f) * inv_h[ti];
            const float x0 = F(Mul(Add(c0, i), 32)) - sx, x1 = std::fmaf(F(run), 32.f, x0);
            used[ti] = true;
            const float q[6][4] = {{x0, y0, u0, v0}, {x1, y0, u1, v0}, {x0, y1, u0, v1},
                                   {x1, y0, u1, v0}, {x1, y1, u1, v1}, {x0, y1, u0, v1}};
            for (const auto &p : q) {
                g.Vertex(t, p[0], p[1], 0.f);
                g.TexCoord(t, p[2], p[3]);
            }
            i += run;
        }
    }
    for (int32_t i = 0; i < 2; ++i)
        if (used[i]) g.DrawPrimitive(i);
}

// PARITY: VERIFIED FieldClass::DrawMapChipBgColor @ 0x3bf93c..0x3bf95c (emu_mapdraw): a 32 x 32 cell in a colour
void DrawMapChipBgColor(FillGfx &g, int32_t x, int32_t y, int32_t color) {
    g.SetColorWord(color);
    g.FillRect(x, y, 0x20, 0x20);
}

// PARITY: VERIFIED FieldClass::Set2DMode @ 0x3b5a58..0x3b5b58 (emu_mapdraw)
void Set2DMode(CameraGfx &g, Camera &c) { Ortho2D(g, c); }

// PARITY: VERIFIED FieldClass::Set3DMode @ 0x3b5774..0x3b5a58 (emu_mapdraw): the scale 1.125 * 4096 / zoom; the eye at
// the distance where 45 degrees show the view's height, tilted 90 - 0.75 * oblique degrees; the far plane at the depth
// of the ground 64 px beyond the view's upper half
void Set3DMode(CameraGfx &g, Camera &c) {
    const float aspect = c.w / c.h, pitch = F(c.oblique) * -0.75f, z = F(c.look_z);
    const float k = 1.f / (F(c.zoom) * (1.f / 4096.f));
    for (float &s : c.scale) s = c.scale3d * k;
    const float d = c.w * 0.5f / TanToDeg(22.5f) / aspect;
    c.distance = d;
    const float a = pitch + 90.f;
    const float ey = d * mtx::CosToDeg(a), ez = std::fmaf(-mtx::SinToDeg(a), d, -z);
    float cam[9] = {0.f, ey, ez, 0.f, 0.f, -z, 0.f, 0.f, -1.f};
    g.BuildUpVector(cam, 180.f);
    g.SetMatrixMode(1);
    g.LoadIdentity();
    g.Perspective(45.f, c.w / c.h, 1.f, 1024.f);
    g.SetMatrixMode(0);
    g.LoadIdentity();
    g.LookAt(cam);
    float p[3] = {0.f, c.scale[1] * -(c.h * 0.5f + 64.f), 0.f}, far_point[4];
    g.UnProjectRatio1(p, far_point);
    g.SetMatrixMode(1);
    g.LoadIdentity();
    g.Perspective(45.f, c.w / c.h, 1.f, far_point[3]);
    g.SetMatrixMode(0);
    p[1] = c.scale[1] * -(c.h * 0.5f + 64.f);
    g.UnProjectRatio1(p, c.far_point);
    g.CalcTransposeMatrix(c.billboard);
    g.MulFlip(c.billboard, 2);
}

// PARITY: VERIFIED FieldClass::SetFieldInvertMatrix @ 0x3bea3c..0x3beb1c (emu_mapdraw)
void SetFieldInvertMatrix(CameraGfx &g, Camera &c) {
    g.ViewPort(c.w, c.h, c.viewport);
    g.Invert(c.viewport);
    g.GetMatrix(1, c.proj);
    g.Invert(c.proj);
    g.GetMatrix(0, c.model);
    g.Invert(c.model);
}

// PARITY: VERIFIED FieldClass::DrawMapField @ 0x3beb1c..0x3bede4 (emu_mapdraw): the far backdrop in the 2D camera, the
// 3D camera and its fog (or none), the background layer anime, the layers / charas, the effects, the screen filter
void DrawMapField(CameraGfx &g, Camera &c, float zoom) {
    if (!c.loaded) return;
    g.PushMatrix();
    Ortho2D(g, c);
    g.SetDepthTest(false);
    g.DrawFar();
    if (c.mode3d == 1) {
        Set3DMode(g, c);
        g.Set3DFog();
    } else {
        g.SetFogEnable(false);
    }
    g.SetDepthTest(false);
    for (int i = 0; i < 3; ++i) {
        c.save[i] = c.scale[i];
        c.scale[i] = 1.f;
    }
    g.Scale(c.save[0], c.save[1], c.save[2], 1.f);
    g.Scale(zoom, zoom, zoom, 1.f);
    SetFieldInvertMatrix(g, c);
    g.DrawBGLayerAnime();
    g.DrawMapAll();
    g.SetFogEnable(false);
    g.SetDepthTest(false);
    g.DrawEffect();
    for (int i = 0; i < 3; ++i) c.scale[i] = c.save[i];
    g.PopMatrix();
    g.DrawScreenFilter();
}

// PARITY: VERIFIED GameClass::MesCut @ 0x3eb678..0x3eb80c (emu_mapdraw): the text without every `cut`
std::string MesCut(const std::string &text, const std::string &cut) {
    std::string out;
    size_t from = 0;
    for (size_t at; (at = text.find(cut, from)) != std::string::npos; from = at + 1) out += text.substr(from, at - from);
    return out + text.substr(from);
}

// PARITY: VERIFIED GameClass::GetMapName @ 0x3e7b1c..0x3e7b50 (emu_mapdraw): "" outside 1..count - 1
std::string GetMapName(NameGfx &g, int32_t id) { return id < 1 || id >= g.MapNameCount() ? std::string() : g.MapName(id); }

// PARITY: VERIFIED FieldClass::DrawMapName @ 0x3bf080..0x3bf164 (emu_mapdraw): the window across the top, the name
// centred in it at size 20
void DrawMapName(NameGfx &g, bool shown, int32_t name_id) {
    if (!shown || name_id < 1) return;
    if (g.HasFont()) g.SetFontSize(0x14);
    g.DrawWindow(0, 8, 0x280, 0x24, 0xc8);
    g.SetColorWord(-1);
    g.DrawString(MesCut(GetMapName(g, name_id), "\n"), 0x140, 0x1a, 0x12);
    if (g.HasFont()) g.SetFontSize(0x10);
}

// PARITY: VERIFIED FieldClass::DrawMoveTriggerDamage @ 0x3bf164..0x3bf1dc (emu_mapdraw): the green flash of a step in
// poison or on a damage floor
void DrawMoveTriggerDamage(MainGfx &g) {
    if (!g.IsMovePlayerActiveOfTrigger()) return;
    if ((g.IsDiseaseDamageEnabled() && g.IsDamagedPoison()) || g.IsDamagedFloor()) g.FillScreen(0x00800040);
}

// PARITY: VERIFIED FieldClass::DrawMainProcess @ 0x3b5124..0x3b528c (emu_mapdraw): the order of a field frame
void DrawMainProcess(MainGfx &g, const MainWords &w) {
    if (!w.loaded) return;
    g.DrawMapField(1.f);
    g.DrawTimer();
    g.DrawMiniMap();
    g.DrawMapName();
    g.DrawSentence();
    g.DrawMoneyWindow();
    DrawMoveTriggerDamage(g);
    if (!g.CheckSyncEventActive() && (static_cast<uint32_t>(w.mode) & 0xffff0000u) != 0x30000u &&
        (static_cast<uint32_t>(w.next ^ w.mode) >> 16) == 0 && w.e46c <= 0)
        g.DrawMenuButtons();
    g.DrawFade();
    g.DrawMessage();
    g.DrawMessageSelect();
    g.KeepFade();
    g.SetDepthTest(true);
}

}  // namespace ffd::game::fielddraw
