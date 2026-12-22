// field_charscript.h -- FieldClass's chara record writers and the MoveScript chara opcodes (Milestone 76):
// SetCharaPosition (both), SetCharaLookDir (both), SetLookChara, InitCharaCommands / GetCharaCommands,
// IsEventActorActionActive, and the MoveScript handlers that write the chara records (LOOK_CHARA_CHANGE,
// CHARA_SPEED_CHANGE, CHARA_POSITION_CHANGE, CHARA_VISIBLE_CHANGE, CHARA_OFFSET_X / Y, CHARA_HIT_CHANGE,
// CHARA_ACTION, CHARA_PARAM_CHANGE).
//
// Verified 1:1 against libjniproxy.so under unicorn (tools/parity/emu_charact.py, ops 74..81; op 81 runs the real
// FieldClass::MoveScript on a generated line):
//   FieldClass::GetCharaCommands(int*)                    @ 0x3b1788..0x3b179c
//   FieldClass::SetCharaPosition(int*, int, int, int, int) @ 0x3b6508..0x3b65a8
//   FieldClass::SetCharaPosition(int*, int, int, int, int, int) @ 0x3b6f38..0x3b6fdc
//   FieldClass::SetCharaLookDir(int*, int)                @ 0x3b7004..0x3b7018
//   FieldClass::SetCharaLookDir(int*, int, bool)          @ 0x3b7018..0x3b7034
//   FieldClass::InitCharaCommands(int*)                   @ 0x3bae5c..0x3bae84
//   FieldClass::SetLookChara(int*)                        @ 0x3bb8d8..0x3bb8e8
//   FieldClass::IsEventActorActionActive(int)             @ 0x3c1ff4..0x3c2044
//   MoveScript LOOK_CHARA_CHANGE (0x1b)                   @ 0x3d3370..0x3d33d8
//   MoveScript CHARA_SPEED_CHANGE (0x1f)                  @ 0x3d33d8..0x3d3474, 0x3d553c..0x3d55ac, 0x3d5280
//   MoveScript CHARA_POSITION_CHANGE (0x20)               @ 0x3d3474..0x3d35e8, 0x3d4d4c..0x3d4d68
//   MoveScript CHARA_VISIBLE_CHANGE (0x21)                @ 0x3d35e8..0x3d3618, 0x3d5290
//   MoveScript CHARA_OFFSET_X / Y (0x22 / 0x23)           @ 0x3d2af4..0x3d2b28, 0x3d4d94..0x3d4dac
//   MoveScript CHARA_HIT_CHANGE (0x24)                    @ 0x3d3618..0x3d3668, 0x3d52a0..0x3d52c4
//   MoveScript CHARA_ACTION (0x68)                        @ 0x3d4308..0x3d43ac
//   MoveScript CHARA_PARAM_CHANGE (0x7a)                  @ 0x3d48c8..0x3d4968, 0x3d4dac..0x3d4db8, 0x3d52c4,
//                                                           0x3d52fc..0x3d53a0
// Milestone 78 (emu_charact op 81 lines 0x54 / 0x55 / 0x5a):
//   FieldClass::ReadScriptVariableParamsOfShort(char*, int, int, int*) @ 0x3d5944..0x3d59d4
//   MoveScript QUIT_TITLE (0x54)                          @ 0x3d3edc..0x3d3ef4: next = 1, mode 0x100000, force 1
//   MoveScript GAME_CLEAR (0x55)                          @ 0x3d3ef4..0x3d3f5c, 0x3d4b90..0x3d4b9c: +0xdc10 = p0,
//     the player to (p1 layer, p2 x, p3 y, p4 dir), wait kind 20, next mode 0x30006 (GetModeName:
//     "menu_pause_clear" -- the clear screen)
//   MoveScript EVENT_ANIME_CHANGE (0x5a)                  @ 0x3d3f70..0x3d404c, 0x3d55ac..0x3d5728 (jump table
//     0x31951a): [1] mode, [2] take-mask, [3] variable bits, [4..8] chara, source, image, palette, anime type
//
// The handlers that take script variables first clear the ten parameter words FieldClass+0xf46c (fieldev::State
// f46c[0..9]) and keep their parameters there. A variable byte reads work variable FieldClass+0xe9ac + 4 * byte.
// CHARA_POSITION_CHANGE's mask bits 0..4 (layer, x, y, dir, z) take the script's value, a clear bit keeps the
// chara's own (layer +0x08, cell +0x0c / +0x10, look +0x5c, z +0x14 / 32 toward zero); x / y clamp to the map.
// Chara words written: +0x14 z (1/32 cell), +0x18 4-way dir, +0x28 / +0x2c anime words, +0x30 speed, +0x34 / +0x38
// pixel offsets, +0x3c auto pattern, +0x40 frequency, +0x54 / +0x58 pixel centre (cell * 32 + 16), +0x5c look,
// +0x60 / +0x64 anime dir / previous, +0x6c alpha, +0x98 position, +0x9c anime set; the look index +0x9d78 is the
// chara's slot (+0x50).
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <cstdint>

#include "game/field_charanim.h"

namespace ffd::game::fieldchr {

// The host of the script ops: the setup host plus the work variables.
class ScriptHost : public AnimHost {
public:
    virtual int32_t WorkVariable(int32_t i) = 0;  // FieldClass+0xe9ac + 4 * i
};

// The MoveScript chara opcodes.
enum ScriptOp : int32_t {
    kOpLookChara = 0x1b,
    kOpCharaSpeed = 0x1f,
    kOpCharaPosition = 0x20,
    kOpCharaVisible = 0x21,
    kOpCharaOffsetX = 0x22,
    kOpCharaOffsetY = 0x23,
    kOpCharaHit = 0x24,
    kOpCharaAction = 0x68,
    kOpCharaParam = 0x7a,
    kOpQuitTitle = 0x54,    // Milestone 78
    kOpGameClear = 0x55,    // Milestone 78
    kOpEventAnime = 0x5a,   // Milestone 78: EVENT_ANIME_CHANGE
    kOpMapWrite = 0x2f,     // Milestone 98: MAP_WRITE
    kOpMapFlags = 0x64,     // Milestone 98: MAP_FLAGS_CHANGE
};

void SetCharaPosition(State &s, int32_t k, int32_t layer, int32_t x, int32_t y, int32_t dir);
void SetCharaPosition(State &s, int32_t k, int32_t layer, int32_t x, int32_t y, int32_t dir, int32_t z);
void SetCharaLookDir(Chara &c, int32_t dir);
void SetCharaLookDir(Chara &c, int32_t dir, bool force);
void SetLookChara(State &s, int32_t k);
void InitCharaCommands(State &s, int32_t k);
// The command list of chara k's slot (+0x50) as a flat pointer into FieldClass+0x7a68 (32 words per slot; a list
// longer than 32 runs into the next slot, as in the original).
int32_t *GetCharaCommands(State &s, int32_t k);
bool IsEventActorActionActive(const State &s, int32_t id);

// FieldClass::ReadScriptVariableParamsOfShort(char*, int, int, int*) @ 0x3d5944..0x3d59d4: `count` big-endian
// shorts from line[start + 1]; bit i of line[start] makes short i a work variable index.
void ReadScriptVariableParamsOfShort(ScriptHost &h, const uint8_t *line, int32_t start, int32_t count, int32_t *out);

// One MoveScript chara line. `params` = FieldClass+0xf46c (10 words), `event_id` = the result block's +8
// (+0xf430, the running event's ID), `result` = the result block's +0x2c..+0x40 (FieldClass+0xf454..0xf468: wait,
// wait kind, wait counter, next, next mode, next force; QUIT_TITLE / GAME_CLEAR write them). Returns false when
// line[0] is not one of these opcodes (nothing done).
bool MoveScriptChara(ScriptHost &h, State &s, const uint8_t *line, int32_t event_id, int32_t *params,
                     int32_t *result);

// Milestone 98 (tools/parity/emu_mapchg.py): the map flag / layer readers MAP_WRITE and MAP_FLAGS_CHANGE use.
//   FieldClass::IsMapFlags(int)              @ 0x3b63d8..0x3b63ec
//   FieldClass::IsLayerEnable(int)           @ 0x3b63ec..0x3b6428
//   FieldClass::IsLayerAttributeEnable(int)  @ 0x3b6428..0x3b6464
//   FieldClass::IsEventStartEnabled          @ 0x3d2260..0x3d2274
//   MoveScript MAP_WRITE (0x2f)              @ 0x3d3914..0x3d3a48
//   MoveScript MAP_FLAGS_CHANGE (0x64)       @ 0x3d40e4..0x3d429c
bool IsMapFlags(const State &s, int32_t mask);
bool IsLayerEnable(const State &s, int32_t layer);
bool IsLayerAttributeEnable(const State &s, int32_t layer);
bool IsEventStartEnabled(const State &s);
extern bool g_mapchg_canary;  // MAP_WRITE writes one row lower
// The canary (tools/parity): CHARA_POSITION_CHANGE skips the y clamp.
extern bool g_script_canary;

}  // namespace ffd::game::fieldchr
