// battle_windows.h -- what the battle draws outside its sprites: the background, the status marks, the windows and their
// blinking icons, the full-screen tints; the target cursor's steps and the target lists (Milestone 112).
//
// Verified 1:1 against libjniproxy.so under unicorn (tools/parity/emu_btlwin.py, tools/parity/btlwin_cases.cpp: every
// draw call in order with its arguments, and the BattleClass image):
//   BattleClass::DrawBtlBg(MtxGraphics3D *)                @ 0x386d64..0x386f18
//   BattleClass::ScreenEffectExec(int *)                   @ 0x386cd0..0x386d64
//   BattleClass::ScreenEffectDraw(MtxGraphics3D *, int *, int, int, int, int) @ 0x387204..0x387360
//   BattleClass::StatusDispDraw(MtxGraphics3D *)           @ 0x386f3c..0x387204
//   BattleClass::TopMessageDraw(MtxGraphics3D *)           @ 0x387360..0x3874cc
//   BattleClass::DrawPlayerParamWindowTargetMode / DrawSkillInfoWindow / DrawPlayerParamWindow @ 0x38778c / 0x387bc0 /
//                                                            0x387f48..0x388654
//   BattleClass::DrawEnemyParamWindow(MtxGraphics3D *) / CalcEnemyGroup() @ 0x388654..0x388740 / 0x39e274..0x39e418
//   BattleClass::BattleScaduleWinDraw(MtxGraphics3D *)     @ 0x3888a8..0x388d48
//   BattleClass::DrawPlayerMagicStatusIcon / IsMagicStatusIconDraw / DrawPlayerErrorStatusIcon / DrawPlayerErrorStatus2Msg
//                                                          @ 0x3968cc / 0x396d14 / 0x396d38 / 0x396de4..0x396ee4
//   BattleClass::GetCursorMove()                           @ 0x3959a4..0x395ad8
//   BattleClass::MovePlayerTargetCursor(int) / MoveEnemyTargetCursor(int) @ 0x397450 / 0x3976c0..0x397850
//   BattleClass::IsTargetModeEnable(int)                   @ 0x397a04..0x397a70
//   BattleClass::SetTargetBuf_Atk / SetTargetBuf_Refrec / SetTargetBuf_Last / CalcYuukouTarget @ 0x39de80 / 0x39df18 /
//                                                            0x39dff0 / 0x39e154..0x39e274
//   BattleClass::BSC_SetDrawFlag(int, bool) / (BTLACT &, bool) @ 0x3aacdc..0x3aadf4 / 0x3ab968..0x3ab980
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <cstdint>
#include <vector>

#include "game/battle_core.h"

namespace ffd::game::btl {

void DrawBtlBg(const Battle &bt, Gfx &g);
void StatusDispDraw(const Battle &bt, Gfx &g);
void TopMessageDraw(const Battle &bt, Gfx &g);
void DrawPlayerParamWindowTargetMode(const Battle &bt, Gfx &g);
void DrawSkillInfoWindow(const Battle &bt, Gfx &g);
void DrawPlayerParamWindow(const Battle &bt, Gfx &g);
void DrawEnemyParamWindow(Battle &bt, Gfx &g);  // (CalcEnemyGroup writes the groups +0x816c and the enemies' +0xa0)
void BattleScaduleWinDraw(const Battle &bt, Gfx &g);
void DrawPlayerMagicStatusIcon(const Battle &bt, Gfx &g, const uint8_t *act, int32_t x, int32_t y);
void DrawPlayerErrorStatusIcon(Gfx &g, const uint8_t *act, int32_t x, int32_t y);
void DrawPlayerErrorStatus2Msg(Gfx &g, const uint8_t *act, int32_t x, int32_t y);
// T130 (Milestone 192, read only): the bad status icons DrawPlayerErrorStatusIcon draws for +0xb4, in its order (the table @ 0x318740),
// and the messages DrawPlayerErrorStatus2Msg's chain names (every one the actor has, in the chain's order; KO's 0x11f left out: KO keeps
// the red HP). The battle bar's gauge cell shows them in turns (BattleSystem's view adapter).
std::vector<int32_t> ErrorStatusIcons(const uint8_t *act);
std::vector<int32_t> ErrorStatusMessages(const uint8_t *act);
// T141 (Milestone 201, read only): every mark DrawPlayerMagicStatusIcon's seven slots stand for that the actor HOLDS (by its state, not by
// this frame's blink), in the slots' order -- slot 7: EVERY set element bar (the original draws the lowest one only) -- each with
// `shown` = the verified routine's own blink test this frame (IsMagicStatusIconDraw; the bars: always).
struct MagicMark {
    int32_t icon;
    bool shown;
};
std::vector<MagicMark> MagicStatusMarks(const Battle &bt, const uint8_t *act);
const uint8_t *PartyActAt(const Battle &bt, int32_t row);  // (the party window's row i actor, as MemberRow reads it; nullptr: none)
bool IsMagicStatusIconDraw(const Battle &bt, int32_t time);

// The enemies' names window: up to five groups {monster id, count} at +0x816c (-1 none; 0xdf the hidden ones).
void CalcEnemyGroup(Battle &bt);

// p: one screen effect's eleven words (BattleClass+0x50 behind the actors, +0x7c, +0xa8).
void ScreenEffectExec(uint8_t *p);
void ScreenEffectDraw(Gfx &g, const uint8_t *p, int32_t x, int32_t y, int32_t w, int32_t h);

// The target pick by key. 1.2.0 has no caller for these: the target widgets replaced them (BattleMenuTargetSelect).
int32_t GetCursorMove(const Battle &bt, bool (*key)(void *, int32_t mask, bool repeat), void *ctx, bool *se);
bool MovePlayerTargetCursor(Battle &bt, int32_t dir);  // 1 up, 2 down; +0x7c60 moves; false: nobody there
bool MoveEnemyTargetCursor(Battle &bt, int32_t dir);   // 1 up, 2 down, 4 left, 8 right
bool IsTargetModeEnable(const Battle &bt, int32_t kind);

// The target lists +0x7e9c (count, the BTLACT pointers): from +0x7f08 / +0x7f10 and the covers +0x7f80. (Their only
// callers in 1.2.0 hold inlined copies, ported with them in battle_core.cpp.)
void SetTargetBufAtk(Battle &bt);
void SetTargetBufRefrec(Battle &bt);
void SetTargetBufLast(Battle &bt, uint64_t act);
int32_t CalcYuukouTarget(const Battle &bt);  // the picked targets still standing and in the field

// Whether the actors' sprites show (+0x8e): 0 the script's actor, 1 the party, 2 the enemies, 3 the targets, else all.
void BscSetDrawFlag(Battle &bt, int32_t who, bool on);
void BscSetDrawFlagOf(Battle &bt, const uint8_t *act, bool on);

extern bool g_windows_canary;  // emu_btlwin's canary: the gauges' length rounds up

}  // namespace ffd::game::btl
