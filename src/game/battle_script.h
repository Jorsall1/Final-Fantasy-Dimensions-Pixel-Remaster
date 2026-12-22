// battle_script.h -- the battle-script VM's helpers (BattleClass::StartBattleScript and the BSC_*
// accessors), ported instruction for instruction onto the BattleClass image (game/battle_core.h)
// and verified under unicorn by tools/parity/emu_bsc.py (Milestone 60).
//
// The script stack lives in the image: +0x8130 the script serial, +0x81b8 the bsc.dat buffer
// pointer (BufferControl::Get), +0x81c0 the depth (-1 = empty, at most 31 frames), +0x81c8 a word
// StartBattleScript clears, then 32 frames of 0x2c bytes at +0x81cc:
//   +0 kind (0 the actor's AI table, 1 the command table), +4 type, +8 serial, +0xc the starting
//   actor's index (BTLACT +4), +0x10 the current character (GetBscCharacter), +0x14 the script pc
//   (a bsc.dat offset), +0x18 0xff, +0x1c / +0x20 the actor again, +0x24 / +0x28 -1.
// bsc.dat: u32 LE count, then u32 LE table offsets (kind k at +4 + 4k); a table is BE32 script
// offsets (relative to the table), a script starts with four BE16 entry words (types 0..3, < 0 none)
// followed by its code (+8, types 4 and 100 start there).
//
// This software may be modified and distributed under the terms of the MIT license.

#pragma once

#include <cstdint>

#include "game/battle_core.h"

namespace ffd::game::btl {

// BattleClass::InitBattleScript() @ 0x382fac..0x38304c: BufferControl::Load, then the empty stack.
bool InitBattleScript(Battle &bt);
// BattleClass::InitActionActWork() @ 0x38304c..0x383074: +0x8134 = 0, +0x8138..+0x816b = 0xff.
void InitActionActWork(Battle &bt);
// BattleClass::IsBattleScriptEnable(kind, type, id) @ 0x383084..0x38310c: the script has an entry
// word for `type`.
bool IsBattleScriptEnable(const Battle &bt, int32_t kind, int32_t type, int32_t id);
// BattleClass::StartBattleScript(kind, BTLACT &, type, id) @ 0x38b578..0x38b70c: pushes a frame.
bool StartBattleScript(Battle &bt, int32_t kind, uint8_t *act, int32_t type, int32_t id);
// BattleClass::CheckBattleScriptState() @ 0x3a95b4: a script is running (depth >= 0).
bool CheckBattleScriptState(const Battle &bt);
// BattleClass::SearchCharacter(id, enemy) @ 0x3a95f8..0x3a9660: the present actor of that side
// whose +0x10 is `id` (its address, 0 none).
uint64_t SearchCharacter(const Battle &bt, int32_t id, int32_t enemy);
// BattleClass::EndBattleScript() @ 0x3a9660..0x3a967c: pops a frame.
void EndBattleScript(Battle &bt);
// BattleClass::GetBscCharacter() @ 0x3a99b0..0x3a99e4: the frame's current character (0 none).
uint64_t GetBscCharacter(const Battle &bt);

bool BscGetFlag(Battle &bt, int32_t kind, int32_t idx);                   // BSC_GetFlag @ 0x3a99e4
void BscSetFlag(Battle &bt, int32_t kind, int32_t idx, bool v);           // BSC_SetFlag @ 0x3a9bb4
int32_t BscGetValue(Battle &bt, int32_t kind, int32_t v);                 // BSC_GetValue @ 0x3a9dc0
void BscSetValue(Battle &bt, int32_t kind, int32_t a, int32_t v);         // BSC_SetValue @ 0x3a9f64
int32_t BscGetStatus(const Battle &bt, int32_t k);                        // BSC_GetStatus @ 0x3aa0f0
void BscSetStatus(Battle &bt, int32_t k, int32_t v);                      // BSC_SetStatus @ 0x3aa190
uint64_t BscSearchCharacter(const Battle &bt, int32_t kind, int32_t v);   // BSC_SearchCharacter @ 0x3aa228
void BscTargetSave(Battle &bt, int32_t k);                                // BSC_TargetSave @ 0x3aa61c
void BscTargetLoad(Battle &bt, int32_t k);                                // BSC_TargetLoad @ 0x3aa690
void BscSetCharacter(Battle &bt, int32_t kind, int32_t v);                // BSC_SetCharacter @ 0x3aa7e4
void BscSetAttackStatus(uint8_t *act, int32_t bits);                      // BSC_SetAttackStatus @ 0x3aa830
void BscClearAttackStatus(uint8_t *act);                                  // BSC_ClearAttackStatus @ 0x3aa938
void BscSetParamValue(Battle &bt, int32_t k, int32_t v);                  // BSC_SetParamValue @ 0x3ab008
void BscSetItemParam(Battle &bt, int32_t id, int32_t sub, int32_t v);     // BSC_SetItemParam @ 0x3ab25c
void BscSetOtherValue(Battle &bt, int32_t k, int32_t v);                  // BSC_SetOtherValue @ 0x3ab2dc
int32_t BscGetItemParam(Battle &bt, int32_t id, int32_t sub);             // BSC_GetItemParam @ 0x3ab360
int32_t BscGetOtherValue(Battle &bt, int32_t k);                          // BSC_GetOtherValue @ 0x3ab414
int32_t BscGetParamValue(Battle &bt, const uint8_t *act, int32_t k);      // BSC_GetParamValue @ 0x3ab5e8

// BattleClass::BSC_SetTarget(int) @ 0x3aa3c0..0x3aa61c: the current character's targets for a target
// kind (250..255 the special forms) into +0x7e9c / +0x7ea0 and the frame's +0x24 / +0x28.
bool BscSetTarget(Battle &bt, int32_t s);
// BattleClass::BSC_SetAction(int kind, int id) @ 0x3a967c..0x3a99b0: the current character's action
// (0 a command ability, 1 a spell, 2 an item) with its targets; true when it was queued.
bool BscSetAction(Battle &bt, int32_t kind, int32_t id);
// BattleClass::StartBottomMessage(const char *) @ 0x397c48..0x397d7c: frees the old +0x7d80 line list,
// resets the bottom-message state (+0x7d78 = 1, +0x7d90 = {0, 16}, +0x7d98 = 12, +0x7d9c..+0x7da8 = 0,
// +0x7dac = -1), then +0x7d88 = the line count, +0x7d80 = the new list, +0x7d8c = 0, +0x7da4 = 10.
void StartBottomMessage(Battle &bt, const std::string &line);

// BattleClass::BattleScriptExec() @ 0x38c4ec..0x38ed3c: runs the top frame until a wait / end
// opcode (Milestone 61: the frame loop and 30 handlers; Milestone 62: the other 40).
bool BattleScriptExec(Battle &bt);

// Milestone 62: Hooks::ScriptFx's callees (presentation, or game logic not ported yet).
enum class ScriptFxId : int {
    kPaletteNormal = 0,     // BSC_SetPaletteNormal(v0) (presentation)
    kPaletteFade = 1,       // SetPaletteFade(act, colour v0) (presentation)
    kPalRotate = 2,         // SetPalRotate(act, colour v0, v1) (presentation)
    kTargetPalFade = 3,     // SetTargetPalFade(colour v0) (presentation)
    kTargetPalRotate = 4,   // SetTargetPalRotate(colour v0) (presentation)
    kBgFadeEvent = 5,       // SetBtlBgFadeEvent(colour v0, v1, v2, v3 flag) (presentation)
    kBscPaletteFade = 6,    // BSC_SetPaletteFade(v0, colour v1, v2, v3, v4 flag) (presentation)
    kBgEffect = 7,          // SetBtlBgEffect(v0, v1, v2, v3) (presentation)
    kEnemyModel = 8,        // (Milestone 65: SetBtlEnemyModel @ 0x39a89c VERIFIED, called directly; id unused)
    kPlayerModel = 9,       // (Milestone 65: SetBtlPlayerModel @ 0x39a580 VERIFIED, called directly; id unused)
    kEffectPlay = 10,       // EffectPlay(v0 type, v1 id, act obj, p's obj, v2, v3, v4) @ 0x3980a0: the MtxEfcCtrl * or 0
    kThrowItem = 11,        // PlayThrowItemEffect(act, p) (presentation)
    kEfcFinalize = 12,      // MtxEfcCtrl::Finalize on p (presentation)
    kEfcInitialize = 13,    // MtxEfcCtrl::Initialize on p (presentation)
    // 14..16 (SetTargetNormalMagicAttack / SetTargetNormalPhysicAttack / SetActionMagicAttack) are
    // VERIFIED ports since Milestone 63 (Hooks::ExecCalleeOverride 17..19).
};
// BattleClass::ResetChrAction(BTLACT &) @ 0x39b708..0x39b758: pops the actor's action stack (+0x608).
void ResetChrAction(Battle &bt, uint8_t *act);
// BattleClass::MoveActionPos(BTLACT &, int frames) @ 0x3a3bf8..0x3a3c58: the sprite back to its action spot.
void MoveActionPos(Battle &bt, uint8_t *act, int32_t frames);
// BattleClass::BSC_SetEffect(kind, id, BTLACT &, BTLACT &target, a, b) @ 0x3aadf4..0x3aaeb8: the effect (or 0).
uint64_t BscSetEffect(Battle &bt, int32_t kind, int32_t id, uint8_t *act, uint64_t target, int32_t a, int32_t b);
// BattleClass::BSC_SetEventStartParam(BTLACT &, bool, bool) @ 0x3ab980 / (int kind, bool, bool) @ 0x3aaeb8:
// the event-start flag (+0xc0 bit 24); with `revive` a KO'd / stoned party actor comes back.
void BscSetEventStartParam(Battle &bt, uint8_t *act, bool on, bool revive);
void BscSetEventStartParam(Battle &bt, int32_t kind, bool on, bool revive);
// GameClass::IsAbilityLearn(int member, int ability) @ 0x3e4e40..0x3e4ec8 and
// GameClass::IsMagicLearn(int member, int magic) @ 0x3e27e4..0x3e27f8 (the roster forms).
bool IsAbilityLearnIdx(const ability::GameState &g, int32_t member, int32_t k);
bool IsMagicLearnIdx(const ability::GameState &g, int32_t member, int32_t j);

// GameClass::GetMoney() @ 0x3e32c4 / SetMoney(int) @ 0x3e32e4 (the current bag's gil).
int32_t GetMoney(const ability::GameState &g);
void SetMoney(ability::GameState &g, int32_t v);

}  // namespace ffd::game::btl
