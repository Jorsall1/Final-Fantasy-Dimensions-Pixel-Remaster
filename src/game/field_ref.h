// field_ref.h -- the script reference kinds GetReference hands on (chara, party, event, item, battle, etc, map
// position, map), the event info readers, the map position readers and the event appear conditions
// (Milestone 102, the "After B6" story-path verification).
//
// Verified 1:1 against libjniproxy.so under unicorn (tools/parity/emu_ref.py):
//   FieldClass::ToMoveCellX(int, int, int)                      @ 0x3b6210..0x3b625c
//   FieldClass::ToMoveCellY(int, int, int)                      @ 0x3b625c..0x3b62a8
//   FieldClass::GetFloorAttributeOfPosition(int, int, int)      @ 0x3b8800..0x3b8914
//   FieldClass::GetChipAttributeInfoOfPosition(int, int, int)   @ 0x3baf70..0x3baffc
//   FieldClass::GetChipIDOfPosition(int, int, int)              @ 0x3bbecc..0x3bbf48
//   FieldClass::GetReferenceChara(int, int, int)                @ 0x3cdb28..0x3ce5c8
//   FieldClass::GetReferenceParty(int, int, int)                @ 0x3ce5c8..0x3ce7dc
//   FieldClass::GetReferenceEvent(int, int, int)                @ 0x3ce7dc..0x3ced34
//   FieldClass::GetReferenceItem(int, int, int)                 @ 0x3ced34..0x3ceec4
//   FieldClass::GetReferenceBattle(int, int, int)               @ 0x3ceec4..0x3cf000 (+ 0x3cf000..0x3cf0c8)
//   FieldClass::GetReferenceEtc(int, int, int)                  @ 0x3cf0d8..0x3cf424
//   FieldClass::GetReferenceMapPosition(int, int, int)          @ 0x3cf424..0x3cf524
//   FieldClass::GetReferencePosition(int, int, int)             @ 0x3cf57c..0x3cf588
//   FieldClass::GetReferenceMap(int, int, int)                  @ 0x3cf588..0x3cf764
//   FieldClass::GetCurrentEventInfoLine(int)                    @ 0x3cf810..0x3cf878
//   FieldClass::GetPrevEventInfoID(int)                         @ 0x3cf878..0x3cf904
//   FieldClass::GetPrevEventInfoLine(int)                       @ 0x3cf904..0x3cf978
//   FieldClass::GetRootEventInfoID(int)                         @ 0x3cf978..0x3cfa04
//   FieldClass::GetRootEventInfoLine(int)                       @ 0x3cfa04..0x3cfa78
//   FieldClass::CheckEventAppear(char*)                         @ 0x3d07e8..0x3d0bfc
//   FieldClass::CheckEventAppearFlag(int, int, int)             @ 0x3d0bfc..0x3d0d04
//   FieldClass::CheckEventAppearVariable(int, int, int, int)    @ 0x3d0d04..0x3d0dfc
//   FieldClass::CheckEventAppearItem(int)                       @ 0x3d0dfc..0x3d0e70
//   FieldClass::CheckEventAppearMember(int)                     @ 0x3d0e70..0x3d0f50
//   FieldClass::CheckEventAppearTimer(int, int)                 @ 0x3d0f50..0x3d0fe4
//   GameClass::GetMemory(int)                                   @ 0x3e3b5c..0x3e3b70
//   GameClass::KeyRepeat(int)                                   @ 0x3ec800..0x3ec818
//   GameClass::GetSaveSceneResultCode()                         @ 0x3ed944..0x3ed954
//   MATH_MAX(int, int)                                          @ 0x380670..0x38067c
//
// The original's log lines keep its argument order: GetReferenceChara / Party / Event print (index, target, type)
// under "target=%d type=%d index=%d"; Item / Battle / Etc / MapPosition / Map print (target, type, index).
// Unchecked reads (a member record index, an event index of -1, a missing chara, an info slot past the stack) are
// counted in Host::oob and read 0; the harness requires them to stay where the original's memory is defined.
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once
#include <cstdint>
#include <vector>

#include "game/field_chara.h"
#include "game/field_eventvm.h"
#include "game/field_var.h"

namespace ffd::game::fieldref {

extern bool g_canary;  // the harness's mutation canary (GetReferenceChara type 2 index 3 reads +0x11c)

constexpr int32_t kMemberSize = 0x4c4;
constexpr int32_t kRoster = 0x18;

class Host {
public:
    virtual ~Host() = default;
    mutable int32_t oob = 0;  // port only: unchecked reads outside the modelled memory (must stay 0)
    // GameClass::_sprintf(fmt, ...): the %d arguments in order and the %s one (nullptr: none).
    virtual void Sprintf(const char *fmt, const std::vector<int32_t> &ints, const char *str) = 0;
    // State the functions read directly.
    virtual const fieldvar::State &Vars() = 0;     // FieldClass+0xe464.. (flags, variables, the group)
    virtual const fieldchr::State &Charas() = 0;   // FieldClass+0xc68.. (charas, player, images, map, +0xdc30..)
    virtual const fieldev::State &Events() = 0;    // FieldClass+0xf3d8.. (counts, info stacks, +0xf428 / +0xf42c)
    virtual const uint8_t *EventData(int32_t i) = 0;  // [FieldClass+0xf3e0][i] (i may be -1; nullptr: none)
    virtual const uint8_t *FieldConstant() = 0;       // [GameClass+0x44c90] (field_constant.dat)
    virtual const uint8_t *Roster() = 0;              // GameClass+0x1a180 (kRoster MEMBER_STATUS records)
    virtual int32_t ChipWord(uint16_t chip, int32_t off) = 0;  // [[FieldClass+0xdaf0][chip >> 8]][chip & 0xff] +off
    virtual int32_t MapWord(int32_t off) = 0;      // FieldClass+off: 0xac0..0xaec, 0xdc58, 0xdc5c
    virtual int32_t EncountWord(int32_t i) = 0;    // [FieldClass+0xac8] + 4 i
    virtual int32_t TimerWord() = 0;               // FieldClass+4
    virtual int32_t ScriptButton(int32_t off) = 0;  // [FieldClass+0xfbd8] + off (0x40 / 0x44)
    virtual int32_t DungeonWord(int32_t i) = 0;    // GameClass+0x25348 + 4 i (i 0..3)
    virtual int32_t MemoryWord(int32_t i) = 0;     // GameClass+0x4deb4 + 4 i (unchecked)
    virtual int32_t BattleResultWord() = 0;        // GameClass+0x4cb6c
    virtual int64_t PlayTime() = 0;                // GameClass+0x1a130 (s64)
    virtual int32_t RepeatKeys() = 0;              // GameClass+0x1754c
    virtual int32_t SaveResultWord() = 0;          // GameClass+0x4e100
    virtual int32_t BagSlot(int32_t id) = 0;       // [GameClass+0x25340][id] (unchecked)
    virtual int32_t BagCount(int32_t id) = 0;      // [GameClass+0x25338][id] (unchecked)
    virtual const uint8_t *GetItemData(int32_t id) = 0;  // GameClass::GetItemData (0x60 bytes read)
    // Verified functions of other modules (called, not inlined).
    virtual int32_t GetMemberNo(int32_t member) = 0;
    virtual bool IsAbilityLearn(int32_t member, int32_t ability) = 0;
    virtual int32_t GetPartyMemberID(int32_t pos) = 0;
    virtual int32_t GetControlMemberPos() = 0;
    virtual int32_t GetMemberNum() = 0;
    virtual int32_t GetMoney() = 0;
    virtual bool IsLearnJob(int32_t job) = 0;
    virtual bool IsLearnMagicGlobal(int32_t magic) = 0;
    virtual bool KeyState(int32_t mask) = 0;
    virtual bool KeyTrigger(int32_t mask) = 0;
    virtual int32_t GetVariable(int32_t type, int32_t index) = 0;
    virtual int32_t GetEventActiveState(int32_t id) = 0;
    virtual int32_t GetPassFlags(int32_t chara, int32_t layer, int32_t x, int32_t y, int32_t mask) = 0;
    virtual const uint8_t *GetAppearEventDataOfPosition(int32_t layer, int32_t x, int32_t y) = 0;
    // FieldClass::GetSceneEffectActive @ 0x3c0f64 (VERIFIED, game/field_fx.cpp; live through FieldScene::SceneEffectActive).
    virtual int32_t GetSceneEffectActive() = 0;
};

// Small helpers.
int32_t MathMax(int32_t a, int32_t b);
int32_t GetMemory(Host &h, int32_t i);
bool KeyRepeat(Host &h, int32_t mask);
int32_t GetSaveSceneResultCode(Host &h);
int32_t ToMoveCellX(const fieldchr::State &s, int32_t layer, int32_t x, int32_t dx);
int32_t ToMoveCellY(const fieldchr::State &s, int32_t layer, int32_t y, int32_t dy);
int32_t GetChipIDOfPosition(const fieldchr::State &s, int32_t layer, int32_t x, int32_t y);
// The chip whose attribute record GetChipAttributeInfoOfPosition returns (0 off the map / without chips).
uint16_t GetChipAttributeInfoOfPosition(const fieldchr::State &s, int32_t layer, int32_t x, int32_t y);
int32_t GetFloorAttributeOfPosition(Host &h, const fieldchr::State &s, int32_t layer, int32_t x, int32_t y);

// Event info readers (i = an event index).
int32_t GetCurrentEventInfoLine(Host &h, int32_t i);
int32_t GetPrevEventInfoID(Host &h, int32_t i);
int32_t GetPrevEventInfoLine(Host &h, int32_t i);
int32_t GetRootEventInfoID(Host &h, int32_t i);
int32_t GetRootEventInfoLine(Host &h, int32_t i);

// The reference kinds.
int32_t GetReferenceChara(Host &h, int32_t target, int32_t type, int32_t index);
int32_t GetReferenceParty(Host &h, int32_t target, int32_t type, int32_t index);
int32_t GetReferenceEvent(Host &h, int32_t target, int32_t type, int32_t index);
int32_t GetReferenceItem(Host &h, int32_t target, int32_t type, int32_t index);
int32_t GetReferenceBattle(Host &h, int32_t target, int32_t type, int32_t index);
int32_t GetReferenceEtc(Host &h, int32_t target, int32_t type, int32_t index);
int32_t GetReferenceMapPosition(Host &h, int32_t target, int32_t type, int32_t index);
int32_t GetReferencePosition(int32_t a, int32_t b, int32_t c);
int32_t GetReferenceMap(Host &h, int32_t target, int32_t type, int32_t index);

// Event appear conditions.
bool CheckEventAppear(Host &h, const uint8_t *data);
bool CheckEventAppearFlag(Host &h, int32_t type, int32_t index, int32_t want);
bool CheckEventAppearVariable(Host &h, int32_t type, int32_t index, int32_t value, int32_t op);
bool CheckEventAppearItem(Host &h, int32_t id);
bool CheckEventAppearMember(Host &h, int32_t member);
bool CheckEventAppearTimer(Host &h, int32_t t, int32_t mode);

}  // namespace ffd::game::fieldref
