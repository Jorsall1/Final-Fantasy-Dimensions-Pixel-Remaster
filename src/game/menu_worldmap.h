// menu_worldmap.h -- the menu's world map page (MenuClass page 16, the script's SCRIPT_SYSTEM_VIEW_WORLD_MAP): the map
// picture, its places (the map's events with byte 0x2f) on two lists, the scroll and the zoom (Milestone 109).
//
// Verified 1:1 against libjniproxy.so under unicorn (tools/parity/emu_page.py):
//   MenuClass::ExecWorldMap()               @ 0x401f10..0x4026c4
//   MenuClass::SetWorldMapParam()           @ 0x3fa330..0x3fa684
//   MenuClass::CreateWorldMapPlaceList(int) @ 0x411810..0x411c60
//   MenuClass::InitWorldMap() / ReleaseWorldMap() @ 0x3fa30c..0x3fa330 / 0x3f7b80..0x3f7c00
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "game/menu_class.h"

namespace ffd::game::menucls {

// [MenuClass+0xc40] + 32 i
struct Place {
    int32_t on = 0;
    int32_t kind = 0;     // the event's byte 0x2f (2 towns, 3 the other list)
    int32_t message = 0;  // its name (the story messages)
    int32_t x = 0, y = 0;  // the cell
    int32_t w = 0, h = 0;
    int32_t order = 0;    // the list's sort key
};

struct WorldMap {                   // MenuClass+0xc28..
    bool widget = false;            // +0xc28: the two tabs' widget
    bool list_widget = false;       // +0xc30: the list, its scroll bar, the Back button
    bool list = false;              // +0xc38
    bool places_made = false;       // +0xc40
    std::vector<Place> places;
    int32_t tab = 0;                // +0xc48
    int32_t count = 0;              // +0xc4c
    std::array<int32_t, 2> map{};   // +0xc50 / +0xc54: the map's cells
    float pos[2] = {0.f, 0.f};      // +0xc58: the picture's top left corner in the 384 x 384 view
    float zoom[2] = {1.f, 1.f};     // +0xc60
    float target[2] = {0.f, 0.f};   // +0xc68: where the picture moves
    // The widgets' words: [0] the tabs, [1] the list.
    struct W {
        int32_t w40 = 0, w44 = 0, w48 = 0;  // an item was picked, its id, the list's row
        uint8_t b18 = 0;                    // a finger is on it
    } w[2];
    // The list's (JobsMenuListControl): its rows' places, +0xe8 / +0xf8 the first selected / the picked row, +0xec and
    // +0x50 its scroll.
    std::vector<int32_t> rows;
    int32_t le8 = 0, lf8 = 0;
    float lec[2] = {0.f, 0.f}, l50[2] = {0.f, 0.f};
};

// What the page asks the field and the engine for (besides Ctx's host).
class WorldHost {
public:
    virtual ~WorldHost() = default;
    virtual bool ImageSize(int32_t *w, int32_t *h) = 0;          // GetTexture(11): false = not there
    virtual int32_t EventCount() = 0;                            // FieldClass::GetEventCount
    virtual const uint8_t *EventData(int32_t i) = 0;             // FieldClass::GetEventData
    virtual bool EventAppears(int32_t i) = 0;                    // FieldClass::CheckEventAppear(int)
    virtual void EventCell(const uint8_t *d, int32_t *x, int32_t *y) = 0;  // GetEventPosition, CompressToCellX / Y
    virtual void MapSize(int32_t *w, int32_t *h) = 0;            // FieldClass+0xdc18 / +0xdc1c
    // GetTouchInfo(): +0 the fingers, +4, +5, +6, +0x10, +0x14
    struct Touch {
        int32_t n = 0;
        uint8_t b4 = 0, b5 = 0, b6 = 0, b10 = 0, b14 = 0;
    };
    virtual Touch GetTouch() = 0;
};

void InitWorldMap(WorldMap &w);
void ReleaseWorldMap(Ctx &c, WorldMap &w);
void SetWorldMapParam(Ctx &c, WorldHost &h, WorldMap &w);
void CreateWorldMapPlaceList(Ctx &c, WorldMap &w, int32_t tab);
bool ExecWorldMap(Ctx &c, WorldHost &h, WorldMap &w);  // true: the page closes

extern bool g_world_canary;  // tools/parity: a picked place is centred one step off

}  // namespace ffd::game::menucls
