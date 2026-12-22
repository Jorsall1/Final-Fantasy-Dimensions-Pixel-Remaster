// field_scroll.cpp -- see field_scroll.h.
//
// PARITY-FILE: VERIFIED emu_scroll (tools/parity/emu_scroll.py: unicorn op-sequence cases and every shipped
// MAP_SCROLL / VIEW_MODE_CHANGE / OBLIQUE / MAP_ZOOM line, 0 mismatches, full instruction coverage)
//
// This software may be modified and distributed under the terms of the MIT license.

#include "game/field_scroll.h"

namespace ffd::game::fieldscr {

bool g_scroll_canary = false;

namespace {
// The ARM64 integer ops: wrapping add / sub / mul / shift, sdiv (x / 0 = 0, INT_MIN / -1 = INT_MIN), msub.
// PARITY: VERIFIED helper (emu_scroll)
int32_t Add(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) + static_cast<uint32_t>(b)); }
// PARITY: VERIFIED helper (emu_scroll)
int32_t Sub(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) - static_cast<uint32_t>(b)); }
// PARITY: VERIFIED helper (emu_scroll)
int32_t Mul(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) * static_cast<uint32_t>(b)); }
// PARITY: VERIFIED helper (emu_scroll)
int32_t Lsl(int32_t a, int n) { return static_cast<int32_t>(static_cast<uint32_t>(a) << n); }
// PARITY: VERIFIED helper (emu_scroll)
int32_t SDiv(int32_t a, int32_t b) {
    if (b == 0) return 0;
    if (a == INT32_MIN && b == -1) return INT32_MIN;
    return a / b;
}
// PARITY: VERIFIED helper (emu_scroll)
int32_t SMod(int32_t a, int32_t b) { return Sub(a, Mul(SDiv(a, b), b)); }  // sdiv + msub
// PARITY: VERIFIED helper (emu_scroll)
int32_t Max(int32_t a, int32_t b) { return a > b ? a : b; }                 // MATH_MAX
// PARITY: VERIFIED helper (emu_scroll)
int32_t Min(int32_t a, int32_t b) { return a < b ? a : b; }                 // MATH_MIN
// (x * rate) / 16 toward zero: mul, add 0xf when negative, asr 4.
// PARITY: VERIFIED helper (emu_scroll)
int32_t Rate16(int32_t v, int32_t rate) {
    const int32_t m = Mul(v, rate);
    return (m < 0 ? Add(m, 0xf) : m) >> 4;
}
// neg w8, x; neg w0, w8, lsr #1: half of a negative range, toward zero.
// PARITY: VERIFIED helper (emu_scroll)
int32_t NegHalf(int32_t x) { return Sub(0, static_cast<int32_t>(static_cast<uint32_t>(Sub(0, x)) >> 1)); }

// PARITY: VERIFIED helper (emu_scroll)
const fieldchr::Chara &Look(const fieldchr::State &c) { return c.c[static_cast<size_t>(c.look) & 63]; }
// PARITY: VERIFIED helper (emu_scroll)
const fieldchr::Layer &LayerOf(const fieldchr::State &c, int32_t layer) { return c.map.layers[layer]; }
// PARITY: VERIFIED helper (emu_scroll)
int32_t ShakeX(const State &s) { return (s.fl0 & 1) ? s.shake_x : 0; }  // sbfx bit 0 & FL+0x10
// PARITY: VERIFIED helper (emu_scroll)
int32_t ShakeY(const State &s) { return (s.fl0 & 1) ? s.shake_y : 0; }
// PARITY: VERIFIED helper (emu_scroll)
bool Moving(const Rec &r) { return r.vel_x != 0 || r.vel_y != 0; }

// GetScrollPosX / Y's body on one axis.
// PARITY: VERIFIED helper (emu_scroll)
int32_t ScrollPos(const fieldchr::State &c, float screen, int32_t map_cells, int32_t look_px, int32_t look_off,
                  int32_t rate) {
    const int32_t pos0 = c.dc34 ? look_off : 0;
    const int32_t cells = static_cast<int32_t>(screen * 0.03125f);  // fmul by 1/32, fcvtzs
    const int32_t range = Sub(map_cells, cells);
    if (rate == 0) return Lsl(range, 4);
    const int32_t half = static_cast<int32_t>(screen * 0.5f);
    const int32_t pos = Add(pos0, look_px);
    int32_t v;
    if (!c.dc32) {
        v = Sub(pos, half);
    } else {
        const int32_t span = Lsl(range, 5);
        v = range < 1 ? NegHalf(span) : Min(Max(Sub(pos, half), 0), span);
    }
    return Rate16(v, rate);
}
}  // namespace

// PARITY: VERIFIED FieldClass::InitScrollInfo @ 0x3c8ac0..0x3c8af0 (emu_scroll): memset of the layer count's records.
void InitScrollInfo(const fieldchr::State &c, State &s) {
    if (c.map.layer_count < 1) return;
    for (size_t i = 0; i < s.rec.size() && i < static_cast<size_t>(c.map.layer_count); ++i) s.rec[i] = Rec{};
}

// PARITY: VERIFIED FieldClass::GetScrollPosX(int) @ 0x3c8af0..0x3c8be8 (emu_scroll)
int32_t GetScrollPosX(const fieldchr::State &c, const State &s, int32_t layer) {
    const fieldchr::Chara &l = Look(c);
    return ScrollPos(c, s.screen_w, c.map.width, l.at(0x54), l.at(0x34), LayerOf(c, layer).rate_x);
}

// PARITY: VERIFIED FieldClass::GetScrollPosY(int) @ 0x3c8c6c..0x3c8d64 (emu_scroll)
int32_t GetScrollPosY(const fieldchr::State &c, const State &s, int32_t layer) {
    const fieldchr::Chara &l = Look(c);
    return ScrollPos(c, s.screen_h, c.map.height, l.at(0x58), l.at(0x38), LayerOf(c, layer).rate_y);
}

// PARITY: VERIFIED FieldClass::GetScrollPosZ @ 0x3c8d64..0x3c8d7c (emu_scroll): the look chara's +0x14.
int32_t GetScrollPosZ(const fieldchr::State &c) { return Look(c).at(0x14); }

// PARITY: VERIFIED FieldClass::GetScrollPosition(int, int, int, int, int) @ 0x3c8be8..0x3c8c6c (emu_scroll; no caller
// in 1.2.0): rate 0 -> range / 2; else (+0xdc32 ? clamp(pos - half, 0, range) : pos - half) * rate / 16.
int32_t GetScrollPosition(const fieldchr::State &c, int32_t rate, int32_t, int32_t range, int32_t pos, int32_t half) {
    if (rate == 0) return (range < 0 ? Add(range, 1) : range) >> 1;
    int32_t v;
    if (!c.dc32) v = Sub(pos, half);
    else if (range < 1) v = NegHalf(range);
    else v = Min(Max(Sub(pos, half), 0), range);
    return Rate16(v, rate);
}

// PARITY: VERIFIED FieldClass::GetCurrentScrollX(int) @ 0x3c8d7c..0x3c8e14 (emu_scroll)
int32_t GetCurrentScrollX(const fieldchr::State &c, const State &s, int32_t layer) {
    int32_t v = Sub(GetScrollPosX(c, s, layer), ShakeX(s));
    const Rec &r = s.rec[static_cast<size_t>(layer)];
    if (Moving(r)) v = SMod(Add(v, r.acc_x >> 12), Lsl(c.map.width, 5));
    return v;
}

// PARITY: VERIFIED FieldClass::GetCurrentScrollY(int) @ 0x3c8e54..0x3c8eec (emu_scroll)
int32_t GetCurrentScrollY(const fieldchr::State &c, const State &s, int32_t layer) {
    int32_t v = Sub(GetScrollPosY(c, s, layer), ShakeY(s));
    const Rec &r = s.rec[static_cast<size_t>(layer)];
    if (Moving(r)) v = SMod(Add(v, r.acc_y >> 12), Lsl(c.map.height, 5));
    return v;
}

// PARITY: VERIFIED FieldClass::IsAddScroll(int) @ 0x3c8e14..0x3c8e54 (emu_scroll)
bool IsAddScroll(const State &s, int32_t layer) { return Moving(s.rec[static_cast<size_t>(layer)]); }

namespace {
// GetScrollDistanceX / Y: the position minus the previous drawn scroll, unwrapped over the map's pixel size.
// PARITY: VERIFIED helper (emu_scroll)
int32_t Distance(int32_t a, int32_t b, int32_t map_cells) {
    const int32_t w = Lsl(map_cells, 5);
    const int32_t d = Sub(a, b);
    const int32_t ad = d < 0 ? Sub(0, d) : d;  // cneg (INT_MIN stays)
    if (ad <= Sub(w, 0x20)) return d;
    return b >= 0 ? Sub(Add(w, a), b) : Sub(a, Add(w, b));
}
}  // namespace

// PARITY: VERIFIED FieldClass::GetScrollDistanceX(int) @ 0x3c8eec..0x3c8f44 (emu_scroll): +0x00 vs +0x20
int32_t GetScrollDistanceX(const fieldchr::State &c, const State &s, int32_t layer) {
    const Rec &r = s.rec[static_cast<size_t>(layer)];
    return Distance(r.pos_x, r.old_x, c.map.width);
}

// PARITY: VERIFIED FieldClass::GetScrollDistanceY(int) @ 0x3c8f78..0x3c8fd0 (emu_scroll): +0x04 vs +0x24
int32_t GetScrollDistanceY(const fieldchr::State &c, const State &s, int32_t layer) {
    const Rec &r = s.rec[static_cast<size_t>(layer)];
    return Distance(r.pos_y, r.old_y, c.map.height);
}

// PARITY: VERIFIED FieldClass::InitScroll @ 0x3c8fd0..0x3c908c (emu_scroll): a fresh zeroed record per layer
// (_MALLOC: NULL for a size < 1), MoveScroll, then every record's drawn scroll is its previous one too.
void InitScroll(const fieldchr::State &c, State &s) {
    const int32_t n = c.map.layer_count;
    if (n == 0) return;
    const int32_t bytes = Mul(Add(n, Lsl(n, 1)), 16);
    s.allocated = bytes >= 1;
    s.rec.assign(s.allocated ? static_cast<size_t>(n) : 0, Rec{});
    MoveScroll(c, s);
    for (int32_t i = 0; i < c.map.layer_count && static_cast<size_t>(i) < s.rec.size(); ++i) {
        Rec &r = s.rec[static_cast<size_t>(i)];
        r.old_x = r.cur_x;
        r.old_y = r.cur_y;
    }
}

// PARITY: VERIFIED FieldClass::MoveScroll @ 0x3c908c..0x3c923c (emu_scroll)
void MoveScroll(const fieldchr::State &c, State &s) {
    if (c.map.layer_count < 1) return;
    for (int32_t i = 0; i < c.map.layer_count; ++i) {
        Rec &r = s.rec[static_cast<size_t>(i)];
        r.old_pos_x = r.pos_x;
        r.old_pos_y = r.pos_y;
        r.pos_x = GetScrollPosX(c, s, i);
        r.pos_y = GetScrollPosY(c, s, i);
        if (Moving(r)) {
            const int32_t w = Lsl(c.map.width, 17), h = Lsl(c.map.height, 17);
            r.acc_x = Add(Add(r.acc_x, w), r.vel_x);
            r.acc_y = Add(Add(r.acc_y, h), r.vel_y);
            if (!g_scroll_canary) {
                r.acc_x = SMod(r.acc_x, w);
                r.acc_y = SMod(r.acc_y, h);
            }
        }
        r.old_x = r.cur_x;
        r.old_y = r.cur_y;
        int32_t x = Sub(GetScrollPosX(c, s, i), ShakeX(s));
        if (Moving(r)) x = SMod(Add(x, r.acc_x >> 12), Lsl(c.map.width, 5));
        r.cur_x = x;
        int32_t y = Sub(GetScrollPosY(c, s, i), ShakeY(s));
        if (Moving(r)) y = SMod(Add(y, r.acc_y >> 12), Lsl(c.map.height, 5));
        r.cur_y = y;
    }
}

// PARITY: VERIFIED FieldClass::IsViewMode3D @ 0x3aea60..0x3aea70 (emu_scroll)
bool IsViewMode3D(const State &s) { return *s.view == 1; }

// PARITY: VERIFIED FieldClass::IsUpdateViewMode @ 0x3b40f0..0x3b4104 (emu_scroll)
bool IsUpdateViewMode(const State &s) { return *s.view != *s.next_view; }

// PARITY: VERIFIED FieldClass::UpdateViewMode @ 0x3b4104..0x3b4124 (emu_scroll): 0 releases, 1 loads the mini map.
void UpdateViewMode(Host &h, State &s) {
    *s.view = *s.next_view;
    if (*s.view == 0) h.ReleaseMiniMap();
    else if (*s.view == 1) h.LoadMiniMap();
}

// PARITY: VERIFIED FieldClass::InitViewMode @ 0x3baffc (emu_scroll): +0xaf0 / +0xaf4 = 0
void InitViewMode(State &s) { *s.view = *s.next_view = 0; }

// PARITY: VERIFIED FieldClass::ChangeViewMode @ 0x3c3770..0x3c3784 (emu_scroll)
void ChangeViewMode(State &s) { *s.next_view = *s.view != 1 ? 1 : 0; }

// PARITY: VERIFIED FieldClass::SetNextViewMode(int) @ 0x3c3784..0x3c378c (emu_scroll)
void SetNextViewMode(State &s, int32_t mode) { *s.next_view = mode; }

// PARITY: VERIFIED FieldClass::IsObliqueActive @ 0x3c1018..0x3c1030 (emu_scroll)
bool IsObliqueActive(const State &s) { return s.obl[kAge] < s.obl[kFrames]; }

// PARITY: VERIFIED FieldClass::IsMapZoomActive @ 0x3c1030..0x3c1048 (emu_scroll)
bool IsMapZoomActive(const State &s) { return s.zoom[kAge] < s.zoom[kFrames]; }

// PARITY: VERIFIED FieldClass::InitObliqueInfo @ 0x3c3480..0x3c34bc (emu_scroll): field_constant +0x9c
void InitObliqueInfo(const uint8_t *fconst, State &s) {
    for (int i = 0; i < 5; ++i) s.obl[i] = 0;
    s.obl[kCur] = fconst[0x9c];
}

// PARITY: VERIFIED FieldClass::InitMapZoomInfo @ 0x3c34bc..0x3c34fc (emu_scroll): GetBuffToWord(field_constant, 0xa3)
void InitMapZoomInfo(const uint8_t *fconst, State &s) {
    for (int i = 0; i < 5; ++i) s.zoom[i] = 0;
    s.zoom[kCur] = static_cast<int32_t>(static_cast<uint32_t>(static_cast<int8_t>(fconst[0xa3])) << 8) |
                 fconst[0xa4];
}

namespace {
// PARITY: VERIFIED helper (emu_scroll)
void SetTween(int32_t *t, int32_t target, int32_t frames) {
    t[kStart] = t[kCur];  // stp w(cur), w0, [+4]
    t[kTarget] = target;
    t[kAge] = 0;          // stp wzr, w19, [+0xc]
    t[kFrames] = frames;
    if (frames == 0) t[kCur] = target;
}

// MoveOblique / MoveMapZoom: one step; the last one adds the end trigger (AddTrigger inlined: a full queue logs).
// PARITY: VERIFIED helper (emu_scroll)
void StepTween(Host &h, int32_t *t, int32_t kind) {
    if (t[kAge] >= t[kFrames]) return;
    const int32_t a1 = Add(t[kAge], 1);
    const int32_t a0 = Min(Max(t[kAge], 0), Sub(t[kFrames], 1));
    t[kAge] = a1;
    const int32_t d = Sub(t[kTarget], t[kStart]);
    t[kCur] = Add(Sub(SDiv(Mul(d, a1), t[kFrames]), SDiv(Mul(d, a0), t[kFrames])), t[kCur]);
    if (t[kAge] != t[kFrames]) return;
    fieldtrig::AddTrigger(h.TrigHost(), h.Triggers(), kind, 0);
}

// PARITY: VERIFIED helper (emu_scroll)
int32_t Word(const uint8_t *b, int32_t off) {  // GetBuffToWord
    return static_cast<int32_t>(static_cast<uint32_t>(static_cast<int8_t>(b[off])) << 8) | b[off + 1];
}
}  // namespace

// PARITY: ENHANCEMENT the render interpolation's look-ahead: StepTween's arithmetic on a copy, no trigger
int32_t NextTweenValue(const int32_t *t) {
    if (t[kAge] >= t[kFrames]) return t[kCur];
    const int32_t a1 = Add(t[kAge], 1);
    const int32_t a0 = Min(Max(t[kAge], 0), Sub(t[kFrames], 1));
    const int32_t d = Sub(t[kTarget], t[kStart]);
    return Add(Sub(SDiv(Mul(d, a1), t[kFrames]), SDiv(Mul(d, a0), t[kFrames])), t[kCur]);
}

// PARITY: VERIFIED FieldClass::SetOblique(int, int) @ 0x3c378c..0x3c3814 (emu_scroll): MATH_MIN(MATH_MAX(angle,
// +0x9a), +0x9b); frames 0 jumps (a negative frame count never moves).
void SetOblique(const uint8_t *fconst, State &s, int32_t angle, int32_t frames) {
    SetTween(s.obl, Min(Max(angle, fconst[0x9a]), fconst[0x9b]), frames);
}

// PARITY: VERIFIED FieldClass::SetMapZoom(int, int) @ 0x3c3814..0x3c38a0 (emu_scroll): words +0x9f / +0xa1
void SetMapZoom(const uint8_t *fconst, State &s, int32_t zoom, int32_t frames) {
    SetTween(s.zoom, Min(Max(zoom, Word(fconst, 0x9f)), Word(fconst, 0xa1)), frames);
}

// PARITY: VERIFIED FieldClass::MoveOblique @ 0x3c3590..0x3c3680 (emu_scroll): the end adds trigger 24 "oblique"
void MoveOblique(Host &h, State &s) { StepTween(h, s.obl, fieldtrig::kOblique); }

// PARITY: VERIFIED FieldClass::MoveMapZoom @ 0x3c3680..0x3c3770 (emu_scroll): the end adds trigger 33 "map_zoom_end"
void MoveMapZoom(Host &h, State &s) { StepTween(h, s.zoom, fieldtrig::kMapZoomEnd); }

// PARITY: VERIFIED FieldClass::GetFogAlpha @ 0x3c38a0..0x3c38dc (emu_scroll): MATH_MIN(oblique * 254 / +0x9e, 254)
int32_t GetFogAlpha(const uint8_t *fconst, const State &s) {
    return Min(SDiv(Mul(s.obl[kCur], 0xfe), fconst[0x9e]), 0xfe);
}

// PARITY: VERIFIED FieldClass::IsMiniMapVisible @ 0x3caefc..0x3caf38 (emu_scroll): +0xdc33 and GameClass+0x1a15c
bool IsMiniMapVisible(Host &h, const fieldchr::State &c) { return c.dc33 != 0 && h.MiniMapConfig() != 0; }

// PARITY: VERIFIED GameClass::IsMapDataEnabled(int) @ 0x3f27f4..0x3f2864 (emu_scroll)
bool IsMapDataEnabled(const MapDataList &l, int32_t map) {
    for (const std::vector<int32_t> &g : l.groups)
        for (int32_t id : g)
            if (id == map) return true;
    return false;
}

// PARITY: VERIFIED FieldClass::IsTeleportEnabled @ 0x3cfbc8..0x3cfbfc (emu_scroll): +0xdc30 and the dungeon return
// map (GameClass+0x25348) among the scenario's map headers
bool IsTeleportEnabled(Host &h, const fieldchr::State &c) {
    if (c.dc30 == 0) return false;
    return IsMapDataEnabled(h.MapData(), h.DungeonMap());
}

// PARITY: VERIFIED MoveScript MAP_SCROLL / VIEW_MODE_CHANGE / OBLIQUE / MAP_ZOOM @ 0x3d38dc, 0x3d3dd4, 0x3d3dfc,
// 0x3d4694 (emu_scroll)
bool MoveScriptScroll(const uint8_t *fconst, State &s, const uint8_t *l, int32_t *result) {
    switch (l[0]) {
        case kOpMapScroll: {  // [1] layer; s8 [2] << 12 | [3] << 4, s8 [4] << 12 | [5] << 4 at +0x10 / +0x14
            const size_t layer = l[1];
            const int32_t vx = Lsl(static_cast<int8_t>(l[2]), 12) | (static_cast<int32_t>(l[3]) << 4);
            const int32_t vy = Lsl(static_cast<int8_t>(l[4]), 12) | (static_cast<int32_t>(l[5]) << 4);
            // (the original has no bound check: a layer past the records writes beyond them; the port skips it)
            if (layer < s.rec.size()) {
                s.rec[layer].vel_x = vx;
                s.rec[layer].vel_y = vy;
            }
            return true;
        }
        case kOpViewModeChange:
            ChangeViewMode(s);
            return true;
        case kOpOblique:
        case kOpMapZoom: {
            const int32_t frames = Word(l, 2);
            const bool wait = l[4] != 0;
            if (l[0] == kOpOblique) SetOblique(fconst, s, l[1], frames);
            else SetMapZoom(fconst, s, Add(Lsl(l[1], 4), 0x800), frames);
            if (!wait || !(l[0] == kOpOblique ? IsObliqueActive(s) : IsMapZoomActive(s))) return true;
            // q0 0x6f8e0 = {1, 19, 0, 1} / 0x6f860 = {1, 21, 0, 1} at +0x2c, d1 0x6f540 = {0x20100, 0} at +0x3c.
            result[0] = 1;
            result[1] = l[0] == kOpOblique ? 19 : 21;
            result[2] = 0;
            result[3] = 1;
            result[4] = 0x20100;
            result[5] = 0;
            return true;
        }
        default:
            return false;
    }
}

}  // namespace ffd::game::fieldscr
