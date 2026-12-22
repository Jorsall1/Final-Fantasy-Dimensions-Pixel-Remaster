// field_charact.h -- FieldClass's chara command / action core (Milestone 73): the command table lookups
// (CommandTo*), the after-position math (GetAfterPosition*, GetLayerOfPosition), SetCharaAction / SetCharaCommand /
// SetNextCharaCommand / IsValidCharaCommand, the chara states (SetCharaState, SetCharaAppear / Hide,
// InitCharaState*) and the per-frame action step (MoveCharaAction and its walk / jump / fly parts).
//
// Verified 1:1 against libjniproxy.so under unicorn (tools/parity/emu_charact.py):
//   FieldClass::SetCharaState(int*, int)                 @ 0x3b6704..0x3b67dc
//   FieldClass::SetCharaAppear(int*)                     @ 0x3b7034..0x3b70c4
//   FieldClass::SetCharaHide(int*)                       @ 0x3b70c4..0x3b7118
//   FieldClass::EndCharaStateEvent(int*)                 @ 0x3b7118..0x3b7128
//   FieldClass::InitCharaStateWait / Auto / Control / Event / Hide(int*) @ 0x3b7128..0x3b71a4
//   FieldClass::SetCharaEventActionStart(int*, int, int, int, int) @ 0x3b71a4..0x3b71d8
//   FieldClass::SetCharaCommand(int*, int, bool)         @ 0x3b71f0..0x3b73b4
//   FieldClass::PatternToWaitCommandOfAuto(int)          @ 0x3b73b4..0x3b73c8
//   FieldClass::SetNextCharaCommand(int*)                @ 0x3b73c8..0x3b75d8
//   FieldClass::IsCharaActionActive(int*)                @ 0x3b7d7c..0x3b7d90
//   FieldClass::MoveCharaAction(int*)                    @ 0x3b7d90..0x3b7ecc
//   FieldClass::MoveCharaActionBefore(int*)              @ 0x3b8cac..0x3b8cbc
//   FieldClass::MoveCharaActionOfWalk(int*)              @ 0x3b8cbc..0x3b8e74
//   FieldClass::MoveCharaActionOfJump(int*)              @ 0x3b8e74..0x3b9124
//   FieldClass::MoveCharaActionOfFly(int*)               @ 0x3b9124..0x3b9198
//   FieldClass::MoveCharaActionAfter(int*)               @ 0x3b9198..0x3b922c
//   FieldClass::GetLayerOfPosition(int, int, int)        @ 0x3b922c..0x3b9330
//   FieldClass::UpdateCharaAnimeDir(int*)                @ 0x3b9330..0x3b9428
//   FieldClass::IsCharaFrequencyMax(int*)                @ 0x3b94b4..0x3b94e8
//   FieldClass::IsCharaCommandSync(int*, int)            @ 0x3b97a8..0x3b97e8
//   FieldClass::IsValidCharaCommand(int*, int)           @ 0x3b97e8..0x3b99c0
//   FieldClass::CommandToAction(int*, int)               @ 0x3b99c0..0x3b99fc
//   FieldClass::WalkCommandToDirCommand(int*, int)       @ 0x3b99fc..0x3b9a30
//   FieldClass::CommandToMoveDir(int*, int)              @ 0x3b9a30..0x3b9a44
//   FieldClass::GetAfterPosition(int*, int, int, int, int, int, int, int) @ 0x3b9a60..0x3b9b4c
//   FieldClass::CommandToMoveDirOfLook / CommandToPose / CommandToFrequency / CommandToAlpha / CommandToFlags
//     (int*, int)                                        @ 0x3b9b4c..0x3b9c34
//   FieldClass::CommandToSpeed(int, int, int)            @ 0x3b9c34..0x3b9d30
//   FieldClass::SetCharaAction(int*, int x6, int, int)   @ 0x3b9d30..0x3ba08c (MtxAnmCtrl::SetAnimeID inlined)
//   FieldClass::GetAfterPosition(int*)                   @ 0x3ba08c..0x3ba190
//   FieldClass::CalcCharaAnimeSpeed(int)                 @ 0x3ba3f0..0x3ba4dc
//   FieldClass::GetCommandFlags(int)                     @ 0x3ba4dc..0x3ba514
//   FieldClass::CommandToAction(int, int)                @ 0x3ba514..0x3ba550
//   FieldClass::CommandToMoveDir(int, int, int, int)     @ 0x3ba550..0x3ba75c
//   FieldClass::GetDirOfRelative(int, int, int, int)     @ 0x3ba75c..0x3ba7b4
//   FieldClass::GetDirOfRandom(int)                      @ 0x3ba7b4..0x3ba818
//   FieldClass::CommandToPose(int, int)                  @ 0x3ba818..0x3ba860
//   FieldClass::CommandToFrequency(int, int, int)        @ 0x3ba860..0x3ba95c
//   FieldClass::CommandToSpeed(int*, int)                @ 0x3ba95c..0x3ba970
//   FieldClass::CommandToAlpha(int, int)                 @ 0x3ba970..0x3baa5c
//   FieldClass::CommandToFlags(int, int)                 @ 0x3baa5c..0x3baacc
//   FieldClass::GetAfterPositionOfWalk(int, int, int, int) @ 0x3baacc..0x3babfc
//   FieldClass::GetAfterPositionOfJump(int*, int x7)     @ 0x3babfc..0x3bae1c
//   FieldClass::GetCommandTurnCount(int)                 @ 0x3bae1c..0x3bae40
//   FieldClass::CompressPosition(int, int, int) / (int x5) / (int x4) @ 0x3cc72c..0x3cc75c
//   GameClass::GetParabolaY(int, int, int)               @ 0x3ead34..0x3ead5c
//
// Tables: s_CharaCommandTable @ 0x318d40 (68 {command, word} pairs; word bits 0-3 action, 4-11 move dir kind,
// 12-15 pose, 16-19 frequency kind, 20-23 speed kind, 24-27 alpha kind, 28 clear, 29-31 flag index),
// 0x318f60 (the 7 command flags), 0x318f7c (turn counts of commands 0x14..0x19), 0x318d18 (action -> anime type),
// 0x797e0 (move dir -> 4-way dir), 0x798c0 (4-way dir -> the two turn neighbours).
// Chara words used here: +0x14 z (1/32 cell), +0x1c anime id, +0x20 / +0x8c / +0x90 / +0x94 jump dz / dx / dy /
// turns, +0x24 jump height, +0x2c anime speed index, +0x30 speed, +0x3c auto pattern, +0x40 frequency,
// +0x50 slot (command list / anime control), +0x54 / +0x58 pixel x / y (1/32 cell), +0x6c alpha, +0x70 event
// action owner, +0x7c previous action, +0x80 pose, +0x98 the action's start position, +0x9c anime set,
// +0xa0 anime base, +0xa4 / +0xa8 default speed / frequency, +0xb0 / +0xb4 anime ids, +0xb8 speed fallback.
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <cstdint>

#include "game/field_chara.h"

namespace ffd::game::fieldchr {

// The host of the action core: the M72 Host (map events, triggers, chip attributes) plus GameClass::Rand and
// MtxAnmCtrl::Exec. The M72 command hooks run the verified functions below on St().
class ActHost : public Host {
public:
    virtual int32_t Rand(int32_t n) = 0;             // GameClass::Rand @ 0x3ec754
    virtual void AnimeExec(int32_t slot) = 0;        // MtxAnmCtrl::Exec on FieldClass+0x3e68 + slot * 0xf0
    virtual State &St() = 0;
    int32_t GetAfterPosition(int32_t chara) override;
    void SetNextCharaCommand(int32_t chara) override;
    void SetCharaState(int32_t chara, int32_t state) override;
    void MoveCharaAction(int32_t chara) override;
};

// Pure helpers.
int32_t CompressPosition(int32_t layer, int32_t x, int32_t y);
int32_t CompressPosition(int32_t layer, int32_t x, int32_t y, int32_t z, int32_t turn);
int32_t CompressPosition(int32_t layer, int32_t x, int32_t y, int32_t turn);
int32_t GetParabolaY(int32_t h, int32_t t, int32_t len);
int32_t GetCommandFlags(int32_t cmd);
int32_t CommandToAction(int32_t cmd);
bool IsCharaCommandSync(int32_t cmd);
int32_t CommandToPose(int32_t cmd);
int32_t CommandToFrequency(const State &s, int32_t freq, int32_t def, int32_t cmd);
int32_t CommandToAlpha(const State &s, int32_t alpha, int32_t cmd);
int32_t CommandToFlags(int32_t flags, int32_t cmd);
int32_t CommandToSpeed(const State &s, int32_t speed, int32_t def, int32_t cmd);
int32_t CommandToMoveDir(ActHost &h, const State &s, int32_t dir, int32_t x, int32_t y, int32_t cmd);
int32_t GetDirOfRelative(int32_t x0, int32_t y0, int32_t x1, int32_t y1);
int32_t GetDirOfRandom(ActHost &h, int32_t dir);
int32_t GetCommandTurnCount(int32_t cmd);
int32_t CalcCharaAnimeSpeed(const State &s, int32_t speed);
int32_t PatternToWaitCommandOfAuto(int32_t pattern);

// Per chara (k = chara index).
int32_t CommandToAction(const State &s, int32_t k, int32_t cmd);
int32_t CommandToMoveDir(ActHost &h, const State &s, int32_t k, int32_t cmd);
int32_t CommandToMoveDirOfLook(ActHost &h, const State &s, int32_t k, int32_t cmd);
int32_t WalkCommandToDirCommand(ActHost &h, const State &s, int32_t k, int32_t cmd);
int32_t CommandToPose(const State &s, int32_t k, int32_t cmd);
int32_t CommandToFrequency(const State &s, int32_t k, int32_t cmd);
int32_t CommandToAlpha(const State &s, const Chara &c, int32_t cmd);
int32_t CommandToFlags(const State &s, int32_t k, int32_t cmd);
int32_t CommandToSpeed(const State &s, int32_t k, int32_t cmd);
bool IsCharaFrequencyMax(const State &s, int32_t k);
bool IsCharaActionActive(const State &s, int32_t k);

int32_t GetLayerOfPosition(Host &h, const State &s, int32_t layer, int32_t x, int32_t y);
int32_t GetAfterPositionOfWalk(Host &h, const State &s, int32_t layer, int32_t x, int32_t y, int32_t dir);
int32_t GetAfterPositionOfJump(ActHost &h, const State &s, int32_t k, int32_t layer, int32_t x, int32_t y, int32_t z,
                               int32_t dir, int32_t start);
int32_t GetAfterPosition(ActHost &h, const State &s, int32_t k, int32_t action, int32_t layer, int32_t x, int32_t y,
                         int32_t z, int32_t dir, int32_t start);
int32_t GetAfterPosition(ActHost &h, const State &s, int32_t k);

void SetCharaAction(ActHost &h, State &s, int32_t k, int32_t action, int32_t movedir, int32_t pose, int32_t freq,
                    int32_t speed, int32_t alpha, int32_t flags, int32_t cmd);
void SetCharaCommand(ActHost &h, State &s, int32_t k, int32_t cmd, bool keep_speed);
void SetNextCharaCommand(ActHost &h, State &s, int32_t k);
bool IsValidCharaCommand(ActHost &h, State &s, int32_t k, int32_t cmd);

void SetCharaState(ActHost &h, State &s, int32_t k, int32_t state);
void SetCharaAppear(ActHost &h, State &s, int32_t k);
void SetCharaHide(ActHost &h, State &s, int32_t k);
void EndCharaStateEvent(State &s, int32_t k);
void InitCharaStateWait(ActHost &h, State &s, int32_t k);
void InitCharaStateAuto(ActHost &h, State &s, int32_t k);
void InitCharaStateControl(ActHost &h, State &s, int32_t k);
void InitCharaStateEvent(ActHost &h, State &s, int32_t k);
void InitCharaStateHide(ActHost &h, State &s, int32_t k);
void SetCharaEventActionStart(ActHost &h, State &s, int32_t k, int32_t owner, int32_t freq, int32_t flags,
                              int32_t count);

void UpdateCharaAnimeDir(State &s, int32_t k);
bool MoveCharaAction(ActHost &h, State &s, int32_t k);
void MoveCharaActionBefore(State &s, int32_t k);
void MoveCharaActionOfWalk(State &s, int32_t k);
void MoveCharaActionOfJump(State &s, int32_t k);
void MoveCharaActionOfFly(State &s, int32_t k);
void MoveCharaActionAfter(ActHost &h, State &s, int32_t k);

// The canary (tools/parity): MoveCharaActionOfWalk skips the loop-layer wrap on x.
extern bool g_act_canary;
// The second canary: SetNextCharaCommand ignores flag 0x2000 (an invalid walk always skips).
extern bool g_act_canary2;

}  // namespace ffd::game::fieldchr
