// menu_worldmap.cpp -- see menu_worldmap.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: VERIFIED emu_page (tools/parity/emu_page.py: unicorn; the floats bit for bit)

#include "game/menu_worldmap.h"

#include <algorithm>
#include <cmath>

#include "game/battle_core.h"

namespace ffd::game::menucls {

bool g_world_canary = false;

namespace {

constexpr float kView = 384.f;   // the picture's view, and the picture's size at zoom 1
constexpr float kMargin = 18.f;  // the picture's border, in its texels
constexpr float kZoomMax = 3.5f;

float MinF(float a, float b) { return a < b ? a : b; }  // MATH_MINF
float MaxF(float a, float b) { return a > b ? a : b; }  // MATH_MAXF

// MoveValue(float, float, float) @ 0x3680bc
float MoveValue(float v, float to, float step) {
    const float d = to - v, s = std::fabs(step);
    if (std::fabs(d) < s) return to;
    return d < 0.f ? v - s : d > 0.f ? s + v : to;
}

// The picture covers the view: from 384 - 384 zoom to 0.
float Clamp(float v, float zoom) { return MinF(0.f, MaxF(v, std::fma(-zoom, kView, kView))); }
float ClampZoom(float z) { return MaxF(1.f, MinF(z, kZoomMax)); }

int32_t Be16(const uint8_t *d, size_t at) { return static_cast<int16_t>(d[at] << 8 | d[at + 1]); }
int32_t KindOfTab(int32_t tab) { return tab == 0 ? 2 : tab == 1 ? 3 : -1; }

void SetTarget(WorldMap &w) {
    w.target[0] = w.pos[0];
    w.target[1] = w.pos[1];
}

}  // namespace

// PARITY: VERIFIED MenuClass::InitWorldMap @ 0x3fa30c..0x3fa330; emu_page
void InitWorldMap(WorldMap &w) {
    w.widget = w.list_widget = w.list = w.places_made = false;
    w.tab = w.count = 0;
    w.map = {0, 0};
    w.pos[0] = w.pos[1] = 0.f;
    w.zoom[0] = w.zoom[1] = 1.f;
    w.target[0] = w.target[1] = 0.f;
}

// PARITY: VERIFIED MenuClass::ReleaseWorldMap @ 0x3f7b80..0x3f7c00; emu_page
void ReleaseWorldMap(Ctx &c, WorldMap &w) {
    if (w.places_made) c.h.Call(kWorldPlacesDelete, {});
    if (w.list_widget) c.h.Call(kWorldWidgetDelete, {1});
    if (w.widget) c.h.Call(kWorldWidgetDelete, {0});
    InitWorldMap(w);
}

// PARITY: VERIFIED MenuClass::CreateWorldMapPlaceList @ 0x411810..0x411c60; emu_page: the places of the tab's kind by
// their order key (the place number breaks ties). A second list takes the first one's scroll words crosswise (+0x50 from
// +0xec and back), as the original does.
void CreateWorldMapPlaceList(Ctx &c, WorldMap &w, int32_t tab) {
    Host &h = c.h;
    int32_t first = -1, pick = -1;
    float ec[2] = {0.f, 0.f}, s50[2] = {0.f, 0.f};
    if (w.list_widget) {
        first = w.le8;
        pick = w.lf8;
        std::copy_n(w.lec, 2, ec);
        std::copy_n(w.l50, 2, s50);
        h.Call(kWorldWidgetDelete, {1});
    }
    w.tab = tab;
    const int32_t kind = KindOfTab(tab);
    std::vector<int32_t> ids;
    std::vector<int64_t> key;
    for (int32_t i = 0; i < w.count; ++i) {
        const Place &p = w.places[static_cast<size_t>(i)];
        if (!p.on || p.kind != kind) continue;
        ids.push_back(i);
        key.push_back(static_cast<int32_t>(static_cast<uint32_t>(i) | static_cast<uint32_t>(p.order) << 8));
    }
    const int32_t n = static_cast<int32_t>(ids.size());
    if (n > 0) btl::QuickSort(key.data(), ids.data(), 0, n - 1, n);
    h.Call(kWorldWidgetNew, {1});
    w.list_widget = true;
    h.Call(kWorldListNew, {n});
    w.rows = ids;
    w.le8 = w.lf8 = 0;
    w.l50[0] = w.l50[1] = w.lec[0] = w.lec[1] = 0.f;
    for (int32_t i = 0; i < n; ++i) {
        const int32_t k = ids[static_cast<size_t>(i)];
        h.Call(kWorldListItem, {i, k, w.places[static_cast<size_t>(k)].message});
    }
    if (first >= 0) {
        h.Call(kWorldListSelect, {first});
        std::copy_n(ec, 2, w.l50);
    } else {
        w.lf8 = -1;
    }
    w.le8 = pick;
    std::copy_n(s50, 2, w.lec);
    w.list = true;
    h.Call(kWorldScrollBar, {std::max(0, n * 32 + 4), 292, 0x260, 0x34, 0x18, 0x114});
    h.Call(kWorldButton, {1, 3, 1, 1, 0x1b8, 0x200, 0x158, 0x80, 0x28});
}

// PARITY: VERIFIED MenuClass::SetWorldMapParam @ 0x3fa330..0x3fa684; emu_page: every event of the map that appears and has
// byte 0x2f is a place
void SetWorldMapParam(Ctx &c, WorldHost &h, WorldMap &w) {
    const int32_t events = h.EventCount();
    w.places.assign(static_cast<size_t>(std::max(events, 0)), Place{});
    w.places_made = true;
    int32_t n = 0;
    for (int32_t i = 0; i < events; ++i) {
        const uint8_t *d = h.EventData(i);
        if (!h.EventAppears(i) || d[0x2f] == 0) continue;
        Place &p = w.places[static_cast<size_t>(n++)];
        p.on = 1;
        p.kind = d[0x2f];
        p.message = Be16(d, 0x30);
        h.EventCell(d, &p.x, &p.y);
        p.order = Be16(d, 0x32) & 0xffff;
        p.w = d[7] ? d[4] : 1;
        p.h = d[7] ? d[5] : 1;
    }
    w.count = n;
    h.MapSize(&w.map[0], &w.map[1]);
    c.h.Call(kWorldWidgetNew, {0});
    w.widget = true;
    c.h.Call(kWorldButton, {0, 5, 1, -1, 0x1ea, 0x184, 2, 0x7e, 0x28});
    c.h.Call(kWorldButton, {0, 5, 2, -1, 0x1eb, 0x202, 2, 0x7e, 0x28});
    CreateWorldMapPlaceList(c, w, 0);
    c.h.Call(kReadWorldImage, {});
}

// PARITY: VERIFIED MenuClass::ExecWorldMap @ 0x401f10..0x4026c4; emu_page. A picked row centres its place; one finger
// drags, two zoom, a tap picks the place under it. The vertical step is taken from the horizontal target's distance, as
// in the original.
bool ExecWorldMap(Ctx &c, WorldHost &h, WorldMap &w) {
    int32_t iw = 0, ih = 0;
    if (!w.widget || !h.ImageSize(&iw, &ih)) return true;
    c.h.Call(kUpdateWidgetId, {0});
    c.h.Call(kUpdateWidgetId, {1});
    if (w.w[0].w40 == 1) {  // a tab
        const int32_t id = w.w[0].w44;
        if ((id == 1 || id == 2) && w.tab != id - 1) CreateWorldMapPlaceList(c, w, id - 1);
        return false;
    }
    const float fit[2] = {kView / static_cast<float>(iw), kView / static_cast<float>(ih)};
    const float cell[2] = {static_cast<float>(iw - 36) / static_cast<float>(w.map[0]),
                           static_cast<float>(ih - 36) / static_cast<float>(w.map[1])};
    const float scale[2] = {fit[0] * w.zoom[0], fit[1] * w.zoom[1]};
    if (w.w[1].w40 == 1) {  // the list: 1 Back, 2 a row
        if (w.w[1].w44 == 1) return true;
        if (w.w[1].w44 != 2) return false;
        const Place &p = w.places[static_cast<size_t>(w.rows[static_cast<size_t>(w.w[1].w48)])];
        const int32_t at[2] = {p.x, g_world_canary ? p.y + 1 : p.y};
        float move[2];
        for (size_t k = 0; k < 2; ++k) {
            const float t = std::fma(static_cast<float>(at[k]), cell[k], kMargin);
            move[k] = kView * 0.5f - std::fma(t, scale[k], w.pos[k]);
        }
        for (size_t k = 0; k < 2; ++k) w.target[k] = Clamp(move[k] + w.pos[k], w.zoom[k]);
        return false;
    }
    if (c.h.Call(kKeyTrigger, {0x400000}) & 1) {
        c.h.Call(kReserveSE, {1});
        return true;
    }
    if (w.w[0].b18 || w.w[1].b18) {
        SetTarget(w);
        return false;
    }
    const WorldHost::Touch t = h.GetTouch();
    const bool tap = t.n == 0 && t.b10 && t.b14 && c.h.CallF(kCalcMoveLength, {0}) <= 5.f;
    const auto point = [&c](Fn f, int32_t n, float (&v)[2]) { v[0] = c.h.CallF(f, {n}, &v[1]); };
    const auto length = [](const float (&a)[2], const float (&b)[2]) {
        const float x = a[0] - b[0], y = a[1] - b[1];
        return std::sqrt(std::fma(x, x, y * y));
    };
    if (!t.b4 && t.b6) {
        float now[2], was[2];
        point(kGetTouchPosition, 0, now);
        if (t.n < 2 || t.b5) {  // drag
            point(kGetBeforePosition, 0, was);
            for (size_t k = 0; k < 2; ++k) w.pos[k] = w.pos[k] + (now[k] - was[k]);
        } else {  // pinch
            float was2[2], p0[2], p1[2];
            point(kGetBeforePosition, 0, was);
            point(kGetBeforePosition, 1, was2);
            const float before = length(was, was2);
            point(kGetTouchPosition, 0, p0);
            point(kGetTouchPosition, 1, p1);
            const float dz = (length(p0, p1) - before) * 0.01f;
            if (dz != 0.f) {
                float mid[2], rel[2];
                for (size_t k = 0; k < 2; ++k) {
                    mid[k] = (p0[k] + p1[k]) * 0.5f;
                    rel[k] = (MaxF(0.f, MinF(mid[k], kView)) - w.pos[k]) / scale[k];
                }
                for (size_t k = 0; k < 2; ++k) w.zoom[k] = ClampZoom(dz + w.zoom[k]);
                for (size_t k = 0; k < 2; ++k) w.pos[k] = -std::fma(fit[k] * w.zoom[k], rel[k], -mid[k]);
            }
        }
        SetTarget(w);
    } else if (tap && w.list) {
        float s[2];
        point(kGetStartPosition, 0, s);
        const int32_t kind = KindOfTab(w.tab);
        for (int32_t i = 0; i < w.count; ++i) {
            const Place &p = w.places[static_cast<size_t>(i)];
            if (!p.on || p.kind != kind) continue;
            const float px = std::fma(std::fma(static_cast<float>(p.x), cell[0], kMargin), scale[0], w.pos[0]);
            const float py = std::fma(std::fma(static_cast<float>(p.y), cell[1], kMargin), scale[1], w.pos[1]);
            if (!(s[0] >= px - 10.f && s[0] <= px + (w.zoom[0] + w.zoom[0]) + 10.f && s[1] >= py - 10.f &&
                  s[1] <= w.zoom[1] + w.zoom[1] + py + 10.f))
                continue;
            for (size_t r = 0; r < w.rows.size(); ++r)
                if (w.rows[r] == i) {
                    w.lf8 = static_cast<int32_t>(r);
                    c.h.Call(kSetViewEnableItemID, {static_cast<int32_t>(r)});
                    c.h.Call(kReserveSE, {1});
                    break;
                }
            break;
        }
    }
    for (float &z : w.zoom) z = ClampZoom(z);
    for (size_t k = 0; k < 2; ++k) w.target[k] = Clamp(w.target[k], w.zoom[k]);
    for (size_t k = 0; k < 2; ++k) {
        if (w.target[k] == w.pos[k]) continue;
        const float d = std::fabs(w.target[0] - w.pos[k]) * 0.25f;  // (the x target for both)
        w.pos[k] = MoveValue(w.pos[k], w.target[k], MaxF(8.f, MinF(d, 32.f)) * w.zoom[k]);
    }
    for (size_t k = 0; k < 2; ++k) w.pos[k] = Clamp(w.pos[k], w.zoom[k]);
    return false;
}

}  // namespace ffd::game::menucls
