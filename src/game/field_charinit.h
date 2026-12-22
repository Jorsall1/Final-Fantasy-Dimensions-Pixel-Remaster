// field_charinit.h -- FieldClass's chara record setup at map load (Milestone 75): InitChara clears all 64 records
// (FieldClass+0xc68) and their command lists, InitEventDataOfChara places a map event's chara in the first free
// record, InitPlayer puts the player record on its start cell in the control state.
//
// Verified 1:1 against libjniproxy.so under unicorn (tools/parity/emu_charact.py, ops 71..73):
//   FieldClass::InitChara()                        @ 0x3af570..0x3af6fc
//   FieldClass::InitPlayer(int, int, int, int)     @ 0x3b65c0..0x3b6704
//   FieldClass::InitEventDataOfChara(char*)        @ 0x3bc1d0..0x3bc3dc
//
// field_constant.dat bytes ([GameClass+0x44c90]): +0xb the player's event ID, +0x35 / +0x36 the default speed of a
// chara / of the player (also FieldClass+0xfc28), +0x41 frequency, +0x49 / +0x51 / +0x59 the +0x2c / +0x28 / +0x6c
// words. Event data bytes: 0..1 ID (big-endian), 2 / 3 x / y (+ 0x39 / 0x3a), 6 option (bits 0-1 -> flags 0x40 /
// 0x80), 0x28..0x2a anime words, 0x2b..0x2c image, 0x2d palette, 0x2e layer, 0x33 / 0x34 / 0x35 / 0x38 / 0x3b /
// 0x3c chara words, 0x36 dir (0x797e0 -> the 4-way look), 0x37 flags (bit 2: 0xc00 at once).
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <cstdint>

#include "game/field_chartick.h"

namespace ffd::game::fieldchr {

// The host of the setup: the tick host plus the map event table lookups, the image loader and the overflow log.
class InitHost : public TickHost {
public:
    virtual int32_t EventIDToIndex(int32_t id) = 0;                               // FieldClass::EventIDToIndex @ 0x3cf778
    virtual void LoadCharaImage(int32_t k, int32_t image, int32_t palette) = 0;  // FieldClass::LoadCharaImage(int*, int, int)
    virtual void SprintfId(const char *fmt, int32_t id) = 0;                      // GameClass::_sprintf(fmt, id)
};

void InitChara(State &s);
void InitPlayer(InitHost &h, State &s, int32_t layer, int32_t x, int32_t y, int32_t dir);
// Returns the record used, -1 when all 64 are taken (the overflow log).
int32_t InitEventDataOfChara(InitHost &h, State &s, const uint8_t *data);

}  // namespace ffd::game::fieldchr
