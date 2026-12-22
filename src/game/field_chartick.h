// field_chartick.h -- FieldClass's per-state chara ticks (Milestone 74): MoveCharaWait / MoveCharaAuto /
// MoveCharaHide / MoveCharaControl, the pass-flag helpers they call (GetPassFlags, GetPassFlagsOfAuto,
// GetPassFlagsOfControl, KeyStateToMoveFlag, PassFlagsToCharaCommand, SetMoveCharaControlParam) and the small
// GameClass / free helpers (KeyState, GetBuffToWord).
//
// Verified 1:1 against libjniproxy.so under unicorn (tools/parity/emu_charact.py, ops 56..71):
//   FieldClass::MoveChara()                                 @ 0x3b55dc..0x3b56c4 (Milestone 75, op 70)
//   FieldClass::MoveCharaWait(int*)                         @ 0x3b75d8..0x3b7630
//   FieldClass::MoveCharaAuto(int*)                         @ 0x3b7630..0x3b780c
//   FieldClass::MoveCharaControl(int*)                      @ 0x3b780c..0x3b7c84 (AddTrigger inlined: player_move_end)
//   FieldClass::MoveCharaHide(int*)                         @ 0x3b7d78..0x3b7d7c
//   FieldClass::GetPassFlagsOfAuto(int*)                    @ 0x3b7ecc..0x3b7f44
//   FieldClass::PassFlagsToCharaCommand(int, bool)          @ 0x3b7f44..0x3b8000
//   FieldClass::SetMoveCharaControlParam(int*, int)         @ 0x3b8028..0x3b80f8
//   FieldClass::GetPassFlagsOfControl(int*, int)            @ 0x3b80f8..0x3b820c
//   FieldClass::GetPassFlags(int*, int)                     @ 0x3b94e8..0x3b94f8
//   FieldClass::KeyStateToMoveFlag(int)                     @ 0x3b94f8..0x3b95a0
//   FieldClass::GetPassFlags(int*, int, int, int, int)      @ 0x3b95a0..0x3b9784
//   GetBuffToWord(char*, int)                               @ 0x382128..0x38213c
//   GameClass::GetBuffToWord(char*, int)                    @ 0x3e1cb4..0x3e1cc8
//   GameClass::KeyState(int)                                @ 0x3ec7e8..0x3ec800
//
// Pass flags: bit d (d = move dir 0..3) the direction was asked for, bit 4 + d CheckMovePass blocked it (the
// common event GetResultCommonEvent(field_constant big-endian word +0xc | byte +0x1c) can clear blocked bits for
// the player). A pass-flag word turns into a command by GameClass::Rand over the asked directions: the walk command d
// when free, the turn command 0x10 + d when blocked, 0xb (wait) when nothing was asked.
// Chara words used here: +0x18 move dir, +0x30 speed (-1: the default), +0x3c auto pattern (2 / 3 wander, 2
// inside its map event's rectangle; 1 waits with command 0x45), +0x40 frequency, +0x44 / +0x68 action counter /
// length, +0x4c map event index, +0x5c look dir, +0x78 action, +0xb8 the speed to restore.
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <cstdint>

#include "game/field_charact.h"

namespace ffd::game::fieldchr {

// The host of the chara ticks: the M73 ActHost plus the event VM / pad / common event calls.
class TickHost : public ActHost {
public:
    virtual bool CheckEventActive(int32_t id) = 0;          // FieldClass::CheckEventActive(int) @ 0x3d20e0
    virtual bool CheckSyncEventActive() = 0;                // FieldClass::CheckSyncEventActive() @ 0x3d051c
    virtual int32_t PadCalcDir(float *len) = 0;             // JobsMenuSlidePad::CalcDir(float*) @ 0x419010
    virtual int32_t PadCalcSubDir() = 0;                    // JobsMenuSlidePad::CalcSubDir() @ 0x4199bc
    virtual int32_t GetResultCommonEvent(int32_t id) = 0;   // FieldClass::GetResultCommonEvent(int) @ 0x3d203c
};

bool KeyState(const State &s, int32_t mask);
int32_t GetBuffToWord(const uint8_t *buf, int32_t off);
int32_t KeyStateToMoveFlag(const State &s, int32_t flag);
int32_t PassFlagsToCharaCommand(ActHost &h, int32_t flags, bool turn);

int32_t GetPassFlags(TickHost &h, const State &s, int32_t k, int32_t layer, int32_t x, int32_t y, int32_t mask);
int32_t GetPassFlags(TickHost &h, const State &s, int32_t k, int32_t mask);
int32_t GetPassFlagsOfAuto(TickHost &h, const State &s, int32_t k);
int32_t GetPassFlagsOfControl(TickHost &h, const State &s, int32_t k, int32_t flag);
int32_t SetMoveCharaControlParam(TickHost &h, const State &s, int32_t k, int32_t flag);

void MoveCharaWait(TickHost &h, State &s, int32_t k);
void MoveCharaAuto(TickHost &h, State &s, int32_t k);
void MoveCharaHide(TickHost &h, State &s, int32_t k);
void MoveCharaControl(TickHost &h, State &s, int32_t k);
void MoveChara(TickHost &h, State &s);

// The canaries (tools/parity): g_act_canary2 makes SetNextCharaCommand ignore flag 0x2000 (field_charact.cpp);
// g_tick_canary makes GetPassFlags skip the map event rectangle's bottom edge and MoveChara skip hidden charas.
extern bool g_act_canary2;
extern bool g_tick_canary;

}  // namespace ffd::game::fieldchr
