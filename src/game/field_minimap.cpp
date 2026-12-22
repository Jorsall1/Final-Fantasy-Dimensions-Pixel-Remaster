// field_minimap.cpp -- FieldClass's mini map (Milestone 106); see field_minimap.h.
//
// This software may be modified and distributed under the terms of the MIT license.
// PARITY-FILE: VERIFIED emu_mapdraw (helpers)
#include "game/field_minimap.h"

#include <algorithm>
#include <cmath>

#include "game/field_chartick.h"
#include "game/field_fx.h"

namespace ffd::game::fieldmini {

namespace {

int32_t Add(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) + static_cast<uint32_t>(b)); }
int32_t Sub(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) - static_cast<uint32_t>(b)); }
int32_t Mul(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) * static_cast<uint32_t>(b)); }
int32_t SDiv(int32_t a, int32_t d) { return d == 0 ? 0 : d == -1 ? Sub(0, a) : a / d; }
int32_t SMod(int32_t a, int32_t d) { return Sub(a, Mul(SDiv(a, d), d)); }
float F(int32_t v) { return static_cast<float>(v); }
// fcvtzs of a value in range
int32_t I(float v) { return static_cast<int32_t>(v); }

// IsLayerLoopXEnable / YEnable(0) @ 0x3b6028 / 0x3b60d4
bool LoopX(const View &v) { return v.s.map.layer_count > 0 && v.s.map.layers[0].loop_x != 0; }
bool LoopY(const View &v) { return v.s.map.layer_count > 0 && v.s.map.layers[0].loop_y != 0; }

// The size of the first piece along an axis (the window a..b on a map of n cells): what lies before 0, or up to the
// map's end.
int32_t First(int32_t a, int32_t b, int32_t n) {
    if (a < 0) return Sub(0, a);
    return b < n ? Sub(b, a) : Sub(b, Add(a, SMod(b, n)));
}
// The size of the second piece.
int32_t Second(int32_t a, int32_t b, int32_t n) {
    const int32_t t = a < 0 ? a : b >= n ? Sub(a, Mul(SDiv(b, n), n)) : Sub(a, b);
    return Add(Sub(b, a), t);
}
// The first piece's map cell.
int32_t Start(int32_t a, int32_t n) { return Add(a < 0 ? n : 0, a); }
// A map cell in window cells along an axis.
int32_t Distance(bool loop, int32_t a, int32_t b, int32_t n, int32_t p) {
    if (!loop) return Sub(p, std::max(a, Sub(a, b)));
    const int32_t r = SMod(Sub(Add(n, p), SMod(Add(n, a), n)), n);
    return r > Sub(b, a) ? Sub(r, n) : r;
}
int32_t Alpha(const MiniMap &m) { return Mul(m.level, 255) / 100; }

}  // namespace

// PARITY: VERIFIED FieldClass::CreateMiniMapImage @ 0x3c314c..0x3c3418 (emu_mapdraw): texel (x, y) of the texture (its
// size is the map's raised to the texture's own) = the colour field_constant +0xb8 gives the terrain of layer 0's chip
// at (x mod width, y mod height); colour 0 is transparent
int32_t CreateMiniMapImage(ImageHost &h, const fieldchr::State &s) {
    const uint8_t *fc = s.fconst;
    const fieldchr::Map &m = s.map;
    std::vector<std::array<uint8_t, 4>> colour(256);
    for (size_t i = 0; i < fc[0xab]; ++i)
        colour[i] = {fc[0xac + 3 * i], fc[0xad + 3 * i], fc[0xae + 3 * i], static_cast<uint8_t>(i ? 0xff : 0)};
    int32_t tw = 0, th = 0;
    const bool has = m.layer_count >= 1;
    h.Create(m.width, m.height, has && m.layers[0].loop_x, has && m.layers[0].loop_y, &tw, &th);
    tw = std::max(m.width, tw);
    th = std::max(m.height, th);
    std::vector<uint8_t> px(static_cast<size_t>(std::max(0, tw)) * static_cast<size_t>(std::max(0, th)) * 4);
    size_t at = 0;
    for (int32_t y = 0; y < th; ++y)
        for (int32_t x = 0; x < tw; ++x, at += 4) {
            uint32_t chip = 0;
            if (has && m.width >= 0 && m.height >= 0 && m.layers[0].has_chips)
                chip = m.layers[0].chips[Add(Mul(SMod(y, m.height), m.width), SMod(x, m.width))];
            const std::array<uint8_t, 4> &c = colour[fc[0xb8 + h.Terrain(chip >> 8, chip & 0xff)]];
            std::copy(c.begin(), c.end(), px.begin() + static_cast<std::ptrdiff_t>(at));
        }
    h.SetImage(px, tw, th);
    return kTexture;
}

// PARITY: VERIFIED FieldClass::InitMiniMap @ 0x3caa60..0x3caa90 (emu_mapdraw): 62 % opacity, the window's left edge 0,
// the pieces and the texture cleared
void InitMiniMap(MiniMap &m) {
    m.level = 62;
    m.x0 = 0;
    m.piece = {};
    m.texture = 0;
}

// PARITY: VERIFIED FieldClass::LoadMiniMap @ 0x3caa90..0x3caab8 (emu_mapdraw)
void LoadMiniMap(ImageHost &h, const fieldchr::State &s, MiniMap &m) { m.texture = CreateMiniMapImage(h, s); }

// PARITY: VERIFIED FieldClass::ReleaseMiniMap @ 0x3caab8 (emu_mapdraw): a bare `ret`
void ReleaseMiniMap(MiniMap &) {}

// PARITY: VERIFIED FieldClass::GetMiniMapStartX @ 0x3caabc..0x3cab20 (emu_mapdraw): a map under 60 cells is centred
int32_t GetMiniMapStartX(const View &v) {
    return I((v.corner == 0 ? 6.f : 514.f) + F(std::max(Sub(kCells, v.s.map.width), 0) >> 1));
}

// PARITY: VERIFIED FieldClass::GetMiniMapStartY @ 0x3cab20..0x3cab70 (emu_mapdraw)
int32_t GetMiniMapStartY(const View &v) {
    return Add(v.corner == 0 ? 6 : 52, std::max(Sub(kCells, v.s.map.height), 0) >> 1);
}

// PARITY: VERIFIED FieldClass::GetMiniMapRangeX @ 0x3cab70..0x3cab80 (emu_mapdraw)
int32_t GetMiniMapRangeX(const View &v) { return std::min(kCells, v.s.map.width); }

// PARITY: VERIFIED FieldClass::GetMiniMapRangeY @ 0x3cab80..0x3cab90 (emu_mapdraw)
int32_t GetMiniMapRangeY(const View &v) { return std::min(kCells, v.s.map.height); }

// PARITY: VERIFIED FieldClass::MoveMiniMap @ 0x3cab90..0x3cac84 (emu_mapdraw): the window around the look chara, the
// whole map where it has under 60 cells and does not loop
void MoveMiniMap(const fieldchr::State &s, MiniMap &m) {
    const View v{s};
    const fieldchr::Chara &c = s.c[static_cast<size_t>(s.look)];
    const int32_t rx = GetMiniMapRangeX(v), ry = GetMiniMapRangeY(v);
    const bool all_x = !LoopX(v) && rx <= kCells - 1, all_y = !LoopY(v) && ry <= kCells - 1;
    m.x0 = all_x ? 0 : Sub(c.at(fieldchr::kCx), rx >> 1);
    m.x1 = all_x ? rx : Add(rx >> 1, c.at(fieldchr::kCx));
    m.y0 = all_y ? 0 : Sub(c.at(fieldchr::kCy), ry >> 1);
    m.y1 = all_y ? ry : Add(ry >> 1, c.at(fieldchr::kCy));
}

// PARITY: VERIFIED FieldClass::GetMiniMapDistanceX @ 0x3caddc..0x3cae6c (emu_mapdraw)
int32_t GetMiniMapDistanceX(const View &v, const MiniMap &m, int32_t x) {
    return Distance(LoopX(v), m.x0, m.x1, v.s.map.width, x);
}

// PARITY: VERIFIED FieldClass::GetMiniMapDistanceY @ 0x3cae6c..0x3caefc (emu_mapdraw)
int32_t GetMiniMapDistanceY(const View &v, const MiniMap &m, int32_t y) {
    return Distance(LoopY(v), m.y0, m.y1, v.s.map.height, y);
}

// PARITY: VERIFIED FieldClass::IsValidMiniMapRange @ 0x3cac84..0x3caddc (emu_mapdraw): the cells touch the window
bool IsValidMiniMapRange(const View &v, const MiniMap &m, int32_t x, int32_t y, int32_t w, int32_t h) {
    const int32_t dx = GetMiniMapDistanceX(v, m, x), dy = GetMiniMapDistanceY(v, m, y);
    return Add(dx, w) >= 1 && dx < Sub(m.x1, m.x0) && Add(dy, h) >= 1 && dy < Sub(m.y1, m.y0);
}

// PARITY: VERIFIED FieldClass::GetMiniMapFloorX1 .. V2 @ 0x3cbba4..0x3cbd54 (X1, Y1, W1, H1, U1, V1, X2, Y2, W2, H2, U2,
// V2), CulcMiniMapFloorW1 / H1 / X2 / Y2 / W2 / H2 @ 0x3cbf80..0x3cc0e0 (emu_mapdraw)
int32_t GetMiniMapFloor(const View &v, const MiniMap &m, int32_t which) {
    const int32_t w = v.s.map.width, h = v.s.map.height;
    switch (which) {
        case 2: case 6: return First(m.x0, m.x1, w);
        case 3: case 7: return First(m.y0, m.y1, h);
        case 4: return Start(m.x0, w);
        case 5: return Start(m.y0, h);
        case 8: return Second(m.x0, m.x1, w);
        case 9: return Second(m.y0, m.y1, h);
        default: return 0;
    }
}

// PARITY: VERIFIED FieldClass::SetMiniMapFloorPositionOutRange @ 0x3cc0e0 (emu_mapdraw): the piece is not drawn
void SetMiniMapFloorPositionOutRange(Piece &p) { p.w = p.h = 0; }

// PARITY: VERIFIED FieldClass::SetMiniMapFloorPositionOutRangeFaceLT @ 0x3cbd54..0x3cbdbc (emu_mapdraw): a window that
// begins before the map needs a looping layer
void SetMiniMapFloorPositionOutRangeFaceLT(const View &v, const MiniMap &m, Piece &p) {
    if ((m.x0 < 0 && !LoopX(v)) || (m.y0 < 0 && !LoopY(v))) SetMiniMapFloorPositionOutRange(p);
}

// PARITY: VERIFIED FieldClass::SetMiniMapFloorPositionOutRangeFaceRT @ 0x3cbdbc..0x3cbe3c (emu_mapdraw)
void SetMiniMapFloorPositionOutRangeFaceRT(const View &v, const MiniMap &m, Piece &p) {
    const bool corner = m.x0 < 0 && m.y0 < 0;
    if (!corner && m.x1 < v.s.map.width) return;
    if ((!corner && !LoopX(v)) || (m.y0 < 0 && !LoopY(v))) SetMiniMapFloorPositionOutRange(p);
}

// PARITY: VERIFIED FieldClass::SetMiniMapFloorPositionOutRangeFaceLB @ 0x3cbe3c..0x3cbedc (emu_mapdraw)
void SetMiniMapFloorPositionOutRangeFaceLB(const View &v, const MiniMap &m, Piece &p) {
    const bool below = m.y1 >= v.s.map.height;
    bool ok = true;
    if (m.x0 < 0 && m.y0 < 0) ok = LoopX(v);
    else if (m.x0 < 0 && below) ok = LoopX(v) && LoopY(v);
    else if (below) ok = LoopY(v);
    if (!ok) SetMiniMapFloorPositionOutRange(p);
}

// PARITY: VERIFIED FieldClass::SetMiniMapFloorPositionOutRangeFaceRB @ 0x3cbedc..0x3cbf80 (emu_mapdraw)
void SetMiniMapFloorPositionOutRangeFaceRB(const View &v, const MiniMap &m, Piece &p) {
    const bool right = m.x1 >= v.s.map.width, below = m.y1 >= v.s.map.height;
    bool ok = true;
    if (right && below) ok = LoopX(v) && LoopY(v);
    else if (right && m.y0 < 0) ok = LoopX(v);
    else if (m.x0 < 0 && below) ok = LoopY(v);
    if (!ok) SetMiniMapFloorPositionOutRange(p);
}

// PARITY: VERIFIED FieldClass::GetMiniMapFloorPositions @ 0x3cb880..0x3cbba4 (emu_mapdraw): the window's four pieces
// (left top, right top, left bottom, right bottom: the parts on either side of the map's edge)
void GetMiniMapFloorPositions(const View &v, MiniMap &m) {
    const auto g = [&](int32_t which) { return GetMiniMapFloor(v, m, which); };
    m.piece[0] = {0, 0, g(2), g(3), g(4), g(5)};
    m.piece[1] = {g(6), 0, g(8), g(3), 0, g(5)};
    m.piece[2] = {0, g(7), g(2), g(9), g(4), 0};
    m.piece[3] = {g(6), g(7), g(8), g(9), 0, 0};
    SetMiniMapFloorPositionOutRangeFaceLT(v, m, m.piece[0]);
    SetMiniMapFloorPositionOutRangeFaceRT(v, m, m.piece[1]);
    SetMiniMapFloorPositionOutRangeFaceLB(v, m, m.piece[2]);
    SetMiniMapFloorPositionOutRangeFaceRB(v, m, m.piece[3]);
}

// PARITY: VERIFIED FieldClass::GetEventPosition @ 0x3d15a4..0x3d160c (emu_mapdraw): CompressPosition of an event: its
// cell and layer, or (a chara, +7 = 0) where its chara will be
int32_t GetEventPosition(Host &h, const uint8_t *d) {
    if (d[7]) return d[2] | d[3] << 8 | d[0x2e] << 20;
    const int32_t p = h.GetAfterPosition(h.GetCharaOfEventID(fieldchr::GetBuffToWord(d, 0)));
    return p & 0xf0ffff;
}

// PARITY: VERIFIED FieldClass::DrawMiniMap @ 0x3caf38..0x3cb000 (emu_mapdraw)
void DrawMiniMap(Host &h, const View &v, MiniMap &m) {
    if (!h.Shown()) return;
    DrawMiniMapOfFloor(h, v, m);
    DrawMiniMapOfEvent(h, v, m);
    DrawMiniMapOfPlayer(h, v, m);
}

// PARITY: VERIFIED FieldClass::DrawMiniMapOfFloor @ 0x3cb000..0x3cb21c (emu_mapdraw): the 120 x 120 box in black at
// 0.7 of the opacity, the pieces at two pixels a cell
void DrawMiniMapOfFloor(Host &h, const View &v, MiniMap &m) {
    h.SetColor(fieldfx::GetColor(0, 0, 0, I(F(Alpha(m)) * 0.7f)));
    h.FillRect(v.corner == 0 ? 6 : 514, v.corner == 0 ? 6 : 52, 0x78, 0x78);
    if (!h.Texture(m.texture)) return;
    const float ox = F(GetMiniMapStartX(v)), oy = F(GetMiniMapStartY(v));
    GetMiniMapFloorPositions(v, m);
    for (const Piece &p : m.piece) {
        if (p.w == 0 || p.h == 0) continue;
        h.DrawImage(std::fmaf(F(p.x), 2.f, ox), std::fmaf(F(p.y), 2.f, oy), F(p.w) + F(p.w), F(p.h) + F(p.h), F(p.u),
                    F(p.v), F(p.w), F(p.h), Alpha(m));
    }
}

// PARITY: VERIFIED FieldClass::DrawMiniMapOfEvent @ 0x3cb21c..0x3cb4ac (emu_mapdraw): a marker of type +0x2f at every
// event that is there; then, blinking (3 of 4 times 8 ticks), the five vehicles (field_constant +0x125..+0x131: a type,
// a flag, an event id each) that are shown, without the one the player rides
void DrawMiniMapOfEvent(Host &h, const View &v, const MiniMap &m) {
    for (int32_t i = 0; i < h.GetEventCount(); ++i) {
        const uint8_t *d = h.GetEventData(i);
        if (!h.CheckEventAppear(i) || !d[0x2f]) continue;
        const int32_t pos = GetEventPosition(h, d);
        const int32_t x = fieldchr::CompressToCellX(pos), y = fieldchr::CompressToCellY(pos);
        const int32_t w = d[7] ? d[4] : 1, ch = d[7] ? d[5] : 1;
        if (IsValidMiniMapRange(v, m, x, y, w, ch)) DrawMiniMapOfPoint(h, v, m, d[0x2f], x, y, w, ch);
    }
    if (h.Blink() / 8 % 4 >= 3) return;
    const uint8_t *fc = v.s.fconst;
    const int32_t rides = h.Variable(fc[0x30]);
    for (int32_t i = 0; i < 5; ++i) {
        if (!fc[0x128 + i] || !h.Flag(i + fc[0x126])) continue;
        const int32_t k = h.GetCharaOfEventID(i + fc[0x127]);
        if (k < 0) continue;
        const fieldchr::Chara &c = v.s.c[static_cast<size_t>(k)];
        if ((c.at(fieldchr::kFlags) & 0xc00) != 0xc00) continue;  // IsCharaShow @ 0x3bfebc
        if (!fieldchr::IsCharaFlags(v.s.c[static_cast<size_t>(v.s.player)], 0x800)) continue;
        if (!IsValidMiniMapRange(v, m, c.at(fieldchr::kCx), c.at(fieldchr::kCy), 1, 1)) continue;
        const bool riding = h.Flag(fc[0x125]);
        if (Sub(rides, fc[0x127]) == i && riding) continue;
        DrawMiniMapOfPoint(h, v, m, fc[0x12d + i], c.at(fieldchr::kCx), c.at(fieldchr::kCy), 1, 1);
    }
}

// PARITY: VERIFIED FieldClass::DrawMiniMapOfPlayer @ 0x3cb4ac..0x3cb534 (emu_mapdraw): type 1 at the hero
void DrawMiniMapOfPlayer(Host &h, const View &v, const MiniMap &m) {
    const fieldchr::Chara &c = v.s.c[static_cast<size_t>(v.s.player)];
    if (!fieldchr::IsCharaFlags(c, 0x800)) return;
    const int32_t x = c.at(fieldchr::kCx), y = c.at(fieldchr::kCy);
    if (IsValidMiniMapRange(v, m, x, y, 1, 1)) DrawMiniMapOfPoint(h, v, m, 1, x, y, 1, 1);
}

// PARITY: VERIFIED FieldClass::DrawMiniMapOfPoint @ 0x3cb534..0x3cb880 (emu_mapdraw): the cells and one more on every
// side, clipped to the window, in field_constant's colour of the type (+0xbf + 3 type) at the opacity
void DrawMiniMapOfPoint(Host &h, const View &v, const MiniMap &m, int32_t type, int32_t x, int32_t y, int32_t w,
                        int32_t ch) {
    const int32_t dx = GetMiniMapDistanceX(v, m, x), dy = GetMiniMapDistanceY(v, m, y);
    const float ox = F(GetMiniMapStartX(v)), oy = F(GetMiniMapStartY(v));
    const auto clip = [](int32_t p, int32_t range) { return std::min(std::max(p, 0), range); };
    const int32_t rx = GetMiniMapRangeX(v), ry = GetMiniMapRangeY(v);
    const int32_t x0 = clip(Sub(dx, 1), rx), y0 = clip(Sub(dy, 1), ry), x1 = clip(Add(dx, w), rx), y1 = clip(Add(dy, ch), ry);
    const uint8_t *c = v.s.fconst + 0xbf + 3 * type;
    const uint32_t rgb = static_cast<uint32_t>(fieldfx::GetColor(c[0], c[1], c[2], 0xff));
    h.SetColor(fieldfx::GetColor(static_cast<int32_t>(rgb >> 24), static_cast<int32_t>(rgb >> 16 & 0xff),
                                 static_cast<int32_t>(rgb >> 8 & 0xff), Alpha(m)));
    const float fw = F(Sub(x1, x0)), fh = F(Sub(y1, y0));
    h.FillRect(I(std::fmaf(F(x0), 2.f, ox)), I(std::fmaf(F(y0), 2.f, oy)), I(fw + fw), I(fh + fh));
}

}  // namespace ffd::game::fieldmini
