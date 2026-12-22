// field_scroll.h -- FieldClass's map scroll (the field camera per layer), the 3D view's oblique / zoom / view mode
// state, the MoveScript opcodes that drive them, and the map flag readers IsTeleportEnabled / IsMiniMapVisible
// (Milestone 100).
//
// Verified 1:1 against libjniproxy.so under unicorn (tools/parity/emu_scroll.py: op-sequence cases on a FieldClass
// image + every shipped MAP_SCROLL / VIEW_MODE_CHANGE / OBLIQUE / MAP_ZOOM line):
//   FieldClass::InitScrollInfo           @ 0x3c8ac0..0x3c8af0
//   FieldClass::GetScrollPosX(int)       @ 0x3c8af0..0x3c8be8
//   FieldClass::GetScrollPosition(5 int) @ 0x3c8be8..0x3c8c6c (no caller in 1.2.0)
//   FieldClass::GetScrollPosY(int)       @ 0x3c8c6c..0x3c8d64
//   FieldClass::GetScrollPosZ            @ 0x3c8d64..0x3c8d7c
//   FieldClass::GetCurrentScrollX(int)   @ 0x3c8d7c..0x3c8e14
//   FieldClass::IsAddScroll(int)         @ 0x3c8e14..0x3c8e54
//   FieldClass::GetCurrentScrollY(int)   @ 0x3c8e54..0x3c8eec
//   FieldClass::GetScrollDistanceX(int)  @ 0x3c8eec..0x3c8f44
//   FieldClass::GetScrollDistanceY(int)  @ 0x3c8f78..0x3c8fd0
//   FieldClass::InitScroll               @ 0x3c8fd0..0x3c908c
//   FieldClass::MoveScroll               @ 0x3c908c..0x3c923c
//   FieldClass::IsViewMode3D             @ 0x3aea60..0x3aea70
//   FieldClass::IsUpdateViewMode         @ 0x3b40f0..0x3b4104
//   FieldClass::UpdateViewMode           @ 0x3b4104..0x3b4124
//   FieldClass::IsObliqueActive          @ 0x3c1018..0x3c1030
//   FieldClass::IsMapZoomActive          @ 0x3c1030..0x3c1048
//   FieldClass::InitObliqueInfo          @ 0x3c3480..0x3c34bc
//   FieldClass::InitMapZoomInfo          @ 0x3c34bc..0x3c34fc
//   FieldClass::MoveOblique              @ 0x3c3590..0x3c3680
//   FieldClass::MoveMapZoom              @ 0x3c3680..0x3c3770
//   FieldClass::ChangeViewMode           @ 0x3c3770..0x3c3784
//   FieldClass::SetNextViewMode(int)     @ 0x3c3784..0x3c378c
//   FieldClass::SetOblique(int, int)     @ 0x3c378c..0x3c3814
//   FieldClass::SetMapZoom(int, int)     @ 0x3c3814..0x3c38a0
//   FieldClass::GetFogAlpha              @ 0x3c38a0..0x3c38dc
//   FieldClass::IsMiniMapVisible         @ 0x3caefc..0x3caf38
//   FieldClass::IsTeleportEnabled        @ 0x3cfbc8..0x3cfbfc
//   GameClass::IsMapDataEnabled(int)     @ 0x3f27f4..0x3f2864
//   MoveScript MAP_SCROLL (0x2e)         @ 0x3d38dc..0x3d3914
//   MoveScript VIEW_MODE_CHANGE (0x42)   @ 0x3d3dd4..0x3d3dfc
//   MoveScript OBLIQUE (0x43)            @ 0x3d3dfc..0x3d3e40 (+ the wait stores 0x3d46d8..0x3d46e0, 0x3d4b90..)
//   MoveScript MAP_ZOOM (0x72)           @ 0x3d4694..0x3d46e0
//
// Layout: a 0x30-byte scroll record per map layer at [FieldClass+0xdba8] (FL = FieldClass+0xda78, FL+0x130):
// +0x00 / +0x04 the layer's scroll position (GetScrollPosX / Y), +0x08 / +0x0c the previous tick's, +0x10 / +0x14
// the auto-scroll velocity (MAP_SCROLL, 1/4096 px per tick), +0x18 / +0x1c the auto-scroll accumulator (modulo the
// map size << 17), +0x20 / +0x24 the previous tick's drawn scroll, +0x28 / +0x2c the drawn scroll (position - shake
// + accumulator >> 12, modulo the map's pixel size while auto-scrolling). The camera centres the look chara's pixel
// (+0x54 / +0x58, plus its offset +0x34 / +0x38 when +0xdc34 is set) in the field view (FieldClass+0xc / +0x10,
// floats), clamped to the map when +0xdc32 is set, scaled by the layer's rate (+0x08 / +0x0c of its 0x28-byte map
// record, 16 = 1:1; 0 = fixed at the centre of the range). The oblique / zoom tweens: {cur, start, target, age,
// frames} at +0xfa00 / +0xfa14; their end adds the trigger 24 "oblique" / 33 "map_zoom_end", which OBLIQUE /
// MAP_ZOOM's wait (kinds 19 / 21) waits for. View mode +0xaf0 (1 = 3D) / +0xaf4 (the next, applied by
// UpdateViewMode, which loads / releases the mini map).
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <cstdint>
#include <vector>

#include "game/field_chara.h"
#include "game/field_trigger.h"

namespace ffd::game::fieldscr {

struct Rec {
    int32_t pos_x = 0, pos_y = 0;          // +0x00
    int32_t old_pos_x = 0, old_pos_y = 0;  // +0x08
    int32_t vel_x = 0, vel_y = 0;          // +0x10 (MAP_SCROLL)
    int32_t acc_x = 0, acc_y = 0;          // +0x18
    int32_t old_x = 0, old_y = 0;          // +0x20
    int32_t cur_x = 0, cur_y = 0;          // +0x28
};
static_assert(sizeof(Rec) == 0x30, "the scroll record stride");

// The oblique (FieldClass+0xfa00) / map zoom (+0xfa14) block: five words.
enum TweenWord : int32_t { kCur = 0, kStart = 1, kTarget = 2, kAge = 3, kFrames = 4 };

struct State {
    float screen_w = 640.f, screen_h = 384.f;  // FieldClass+0xc / +0x10 (the field view)
    uint8_t fl0 = 0;                           // FL+0x00 (bit 0: the shake moves the scroll)
    int32_t shake_x = 0, shake_y = 0;          // FL+0x10 / +0x14
    bool allocated = false;                    // [FieldClass+0xdba8] != NULL
    std::vector<Rec> rec;                      // [FieldClass+0xdba8]
    // +0xaf0 / +0xaf4 and the two five-word blocks: the live game points them at the verified field mode state
    // (fieldmode::State af0 / af4 / f8ac, which InitInit and SceneMain use too); by default at `own`.
    int32_t *view = &own[0], *next_view = &own[1];
    int32_t *obl = &own[2], *zoom = &own[7];
    int32_t own[12] = {};
    State() = default;
    State(const State &) = delete;
    State &operator=(const State &) = delete;
};

// The map header list GameClass::IsMapDataEnabled scans (GameClass+0x7bff4: a count, +0x7bff8 the per-group counts,
// +0x7c000 the per-group arrays of map data pointers whose [0] + 4 word is the map number).
struct MapDataList {
    std::vector<std::vector<int32_t>> groups;  // the map numbers of each group (an empty group = count 0)
};

class Host {
public:
    virtual ~Host() = default;
    virtual fieldtrig::Host &TrigHost() = 0;  // AddTrigger's overflow log
    virtual fieldtrig::State &Triggers() = 0; // FieldClass+0xf2cc
    virtual void LoadMiniMap() {}             // FieldClass::LoadMiniMap
    virtual void ReleaseMiniMap() {}          // FieldClass::ReleaseMiniMap
    virtual int32_t DungeonMap() = 0;         // GameClass+0x25348 (DegeonReset's map)
    virtual int32_t MiniMapConfig() = 0;      // GameClass+0x1a15c
    virtual const MapDataList &MapData() = 0; // GameClass+0x7bff4
};

void InitScrollInfo(const fieldchr::State &c, State &s);
int32_t GetScrollPosX(const fieldchr::State &c, const State &s, int32_t layer);
int32_t GetScrollPosY(const fieldchr::State &c, const State &s, int32_t layer);
int32_t GetScrollPosZ(const fieldchr::State &c);
int32_t GetScrollPosition(const fieldchr::State &c, int32_t rate, int32_t unused, int32_t range, int32_t pos,
                          int32_t half);
int32_t GetCurrentScrollX(const fieldchr::State &c, const State &s, int32_t layer);
int32_t GetCurrentScrollY(const fieldchr::State &c, const State &s, int32_t layer);
bool IsAddScroll(const State &s, int32_t layer);
int32_t GetScrollDistanceX(const fieldchr::State &c, const State &s, int32_t layer);
int32_t GetScrollDistanceY(const fieldchr::State &c, const State &s, int32_t layer);
void InitScroll(const fieldchr::State &c, State &s);
void MoveScroll(const fieldchr::State &c, State &s);

bool IsViewMode3D(const State &s);
bool IsUpdateViewMode(const State &s);
void UpdateViewMode(Host &h, State &s);
void InitViewMode(State &s);
void ChangeViewMode(State &s);
void SetNextViewMode(State &s, int32_t mode);
bool IsObliqueActive(const State &s);
bool IsMapZoomActive(const State &s);
void InitObliqueInfo(const uint8_t *fconst, State &s);
void InitMapZoomInfo(const uint8_t *fconst, State &s);
void SetOblique(const uint8_t *fconst, State &s, int32_t angle, int32_t frames);
void SetMapZoom(const uint8_t *fconst, State &s, int32_t zoom, int32_t frames);
void MoveOblique(Host &h, State &s);
void MoveMapZoom(Host &h, State &s);
int32_t GetFogAlpha(const uint8_t *fconst, const State &s);

bool IsMiniMapVisible(Host &h, const fieldchr::State &c);
bool IsMapDataEnabled(const MapDataList &l, int32_t map);
bool IsTeleportEnabled(Host &h, const fieldchr::State &c);

enum ScriptOp : int32_t {
    kOpMapScroll = 0x2e,
    kOpViewModeChange = 0x42,
    kOpOblique = 0x43,
    kOpMapZoom = 0x72,
};
// One MoveScript line of these opcodes. `result` = the result block's +0x2c..+0x40 (wait, wait kind, wait counter,
// next, next mode, next force). Returns false when line[0] is not one of them.
bool MoveScriptScroll(const uint8_t *fconst, State &s, const uint8_t *line, int32_t *result);

// The port's sub-tick interpolation (B6): the value MoveOblique / MoveMapZoom would give on the next tick (cur when
// the tween is idle), without its trigger.
int32_t NextTweenValue(const int32_t *t);

extern bool g_scroll_canary;  // MoveScroll drops the accumulator's modulo (tools/parity canary)

}  // namespace ffd::game::fieldscr
