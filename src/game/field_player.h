// field_player.h -- FieldClass's player tick and its predicates (Milestone 79): MovePlayer (the confirm select, the
// save / main menu requests, the floor and poison step damage), the field mode request words (SetNextMode,
// GetModeName, IsUpdateMode), the menu / save gates (IsMenuChangeEnabled, IsSaveMenuEnabled, IsSaveEnabled,
// IsDiseaseDamageEnabled) and the control member look on the player record (SetControlMember,
// InitControlMember, IsControlMemberChanged).
//
// Verified 1:1 against libjniproxy.so under unicorn (tools/parity/emu_charact.py ops 100..120,
// tools/parity/player_m79.py):
//   FieldClass::SetNextMode(int)                  @ 0x3b1a84..0x3b1b3c
//   FieldClass::GetModeName(int)                  @ 0x3b2408..0x3b276c
//   FieldClass::SetNextMode(int, int)             @ 0x3b276c..0x3b2828
//   FieldClass::IsUpdateMode()                    @ 0x3b2854..0x3b2868
//   FieldClass::MovePlayer()                      @ 0x3b4eb8..0x3b5090
//   FieldClass::InitControlMember()               @ 0x3b5bdc..0x3b5c14
//   FieldClass::IsAttributeEffect(int, int)       @ 0x3b8914..0x3b8920
//   FieldClass::GetFloorAttributeOfChara(int*)    @ 0x3bbfd8..0x3bc0c4
//   FieldClass::SetControlMember(int)             @ 0x3bd944..0x3bdaac
//   FieldClass::InitControlMember(char*)          @ 0x3bdaac..0x3bdc2c
//   FieldClass::IsControlMemberChanged(int)       @ 0x3bdc2c..0x3bdc98
//   FieldClass::IsSaveEnabled()                   @ 0x3cfbfc..0x3cfce0 (GetResultCommonEvent inlined)
//   FieldClass::IsDiseaseDamageEnabled()          @ 0x3cfd8c..0x3cfe70 (GetResultCommonEvent inlined)
//   FieldClass::IsDamagedPoison()                 @ 0x3cfe70..0x3d0014
//   FieldClass::IsDamagedFloor()                  @ 0x3d0024..0x3d01ac
//   FieldClass::DamagedPoison()                   @ 0x3d01ac..0x3d02b8
//   FieldClass::DamagedFloor()                    @ 0x3d0330..0x3d0438
//   FieldClass::IsMovePlayerActive()              @ 0x3d0444..0x3d051c (CheckSyncEventActive's loop inlined)
//   FieldClass::IsSaveMenuEnabled()               @ 0x3d05fc..0x3d0624
//   FieldClass::IsMenuChangeEnabled()             @ 0x3d0688..0x3d06ac
//   GameClass::KeyTrigger(int)                    @ 0x3dd0b8..0x3dd0d0
//
// Mode words (FieldClass+): 0xc18 the mode running, 0xc20 the next mode (a request while they differ), 0xc28 /
// 0xc2c their params. MovePlayer runs from ModeMain @ 0x3b2fd4 after MoveMainProcess in mode 0x20000 (main_main);
// it requests 0x30005 (menu_pause_save) on key 0x200000 and 0x30000 (menu_pause_select) on key 0x400000.
// Step damage: on player_move_end, a floor whose attribute effect has 0x10 takes HP / field_constant +0x84 (>= 1)
// from every member not 0x20c0 (SE 12 via ReserveSE2); every field_constant +0x85 steps (global variable
// field_constant +0x2f) a poisoned member (condition & 0xc1 == 1) loses max HP / field_constant +0x83 (>= 1; SE
// 12 via ReserveSE) when the disease common event (field_constant word +0xc | byte +0x21) answers 1. HP stays >= 1
// unless the member has condition 0x80 (then 0 is allowed and HP >= 1 clears 0x80). Either sets the damage
// flash byte GameClass+0x169c8.
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <cstdint>

#include "game/field_charscript.h"
#include "game/field_eventvm.h"

namespace ffd::game::fieldchr {

// The host of the player tick: the script host plus the GameClass / FieldClass words below.
class PlayerHost : public ScriptHost {
public:
    // GameClass::GetPartyMemberData(slot): the MEMBER_STATUS record index, -1 = NULL.
    virtual int32_t PartyMember(int32_t slot) = 0;
    virtual int32_t MemberWord(int32_t m, int32_t off) = 0;             // MEMBER_STATUS +off (s32)
    virtual void SetMemberWord(int32_t m, int32_t off, int32_t v) = 0;
    virtual bool HasAnimeData() = 0;                                    // [GameClass+0x4de70] != NULL
    virtual void ReserveSE(int32_t id) = 0;                             // SoundCtrlClass::ReserveSE (GameClass+0xb0)
    virtual void ReserveSE2(int32_t id) = 0;                            // SoundCtrlClass::ReserveSE2
    virtual void SetDamageFlash() = 0;                                  // byte GameClass+0x169c8 = 1
    virtual int32_t GlobalVariable(int32_t i) = 0;                      // FieldClass+0xe7ac + 4 i (unchecked)
    virtual int32_t MenuChangeWord() = 0;                               // GameClass+0x3447c
    virtual const fieldev::State &Events() = 0;                         // FieldClass+0xf3d8.. (the event stacks)
    virtual void SprintfStr(const char *fmt, const char *s1, const char *s2) = 0;  // _sprintf(fmt, %s[, %s])
};

// MEMBER_STATUS words.
enum MemberOff : int32_t {
    kMemberHp = 0x118,
    kMemberCond = 0x120,
    kMemberMaxHp = 0x1f0,
};

bool KeyTrigger(const State &s, int32_t mask);  // GameClass::KeyTrigger: GameClass+0x17548 & mask
const char *GetModeName(int32_t mode);
void SetNextMode(PlayerHost &h, State &s, int32_t mode);
void SetNextMode(PlayerHost &h, State &s, int32_t mode, int32_t param);
bool IsUpdateMode(const State &s);

bool IsAttributeEffect(int32_t attr, int32_t mask);
int32_t AttributeEffectToFlags(int32_t i);  // s_AttributeEffectToFlags @ 0x318954 [i] (0 <= i < 19)
int32_t GetFloorAttributeOfChara(Host &h, const State &s, int32_t k);

bool IsMenuChangeEnabled(PlayerHost &h);
bool IsSaveEnabled(PlayerHost &h, const State &s);
bool IsSaveMenuEnabled(PlayerHost &h, const State &s);
bool IsDiseaseDamageEnabled(PlayerHost &h, const State &s);
bool IsDamagedFloor(PlayerHost &h, const State &s);
void DamagedFloor(PlayerHost &h, const State &s);
bool IsDamagedPoison(PlayerHost &h, const State &s);
void DamagedPoison(PlayerHost &h, const State &s);
bool IsMovePlayerActive(PlayerHost &h, const State &s);
void MovePlayer(PlayerHost &h, State &s);

// The player record (s.player; < 0 = NULL) takes the look of party slot `pos`.
void SetControlMember(PlayerHost &h, State &s, int32_t pos);
void InitControlMember(PlayerHost &h, State &s);
void InitControlMemberOfData(PlayerHost &h, State &s);  // InitControlMember(char*) (the argument is unused)
bool IsControlMemberChanged(PlayerHost &h, const State &s, int32_t pos);

// The canary (tools/parity): DamagedFloor divides by field_constant +0x83 (the poison divisor) instead of +0x84.
extern bool g_player_canary;

}  // namespace ffd::game::fieldchr
