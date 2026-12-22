// field_party.h -- the party table (Milestone 59): GameClass's party slots /
// entry bits and the FieldClass functions that edit them, ported from
// libjniproxy.so and verified under unicorn (tools/parity/emu_party.py).
//
// GameClass layout (the state these functions read and write):
//   +0x21424 s32       the party in use (GetUsePartyNumber / SetUsePartyNumber)
//   +0x21428 s32[3][8] the parties' slots: roster indices, -1 = empty
//   +0x2172c u8[3]     the entry bits (24 members; InitEntryPartyMember ...)
//   +0x1a180 MEMBER_STATUS[24] (0x4c4 each): +0x118 HP, +0x120 condition,
//                      +0x134 row (the menu Row: 1 = back)
#pragma once

#include <array>
#include <cstdint>

namespace ffd::game::party {

constexpr int kSlots = 8;     // slots per party (GameClass+0x21428 + party * 0x20)
constexpr int kParties = 3;   // GameClass+0x21428 .. +0x21488 (the money words follow)
constexpr int kMembers = 24;  // MEMBER_STATUS records

// Views of the GameClass party fields (the storage belongs to the caller).
struct Table {
    int32_t *party = nullptr;  // +0x21424
    int32_t *slots = nullptr;  // +0x21428, kParties * kSlots
    uint8_t *entry = nullptr;  // +0x2172c, 3 bytes
};

// The MEMBER_STATUS fields the party functions touch. A "member data" value
// is the roster index GetPartyMemberData's pointer addresses (-1 = nullptr).
struct Members {
    virtual ~Members() = default;
    virtual int32_t Row(int32_t id) const = 0;   // +0x134
    virtual void SetRow(int32_t id, int32_t v) = 0;
    virtual uint32_t Cond(int32_t id) const = 0;  // +0x120
    virtual void SetCond(int32_t id, uint32_t v) = 0;
    virtual int32_t Hp(int32_t id) const = 0;     // +0x118
    virtual void SetHp(int32_t id, int32_t v) = 0;
    // FieldClass::SetControlMember(pos) @ 0x3bd944..0x3bdaac: reloads the
    // controlled member's field sprite (LoadCharaImage / MtxAnmCtrl):
    // presentation, a hook. PARITY-TODO(FieldClass::SetControlMember @ 0x3bd944)
    virtual void SetControlMember(int32_t /*pos*/) {}
    // GameClass::_sprintf("SetEntryPartyMember() invalid param. charaID=%d
    // isEntry=%s", member, entry ? "○" : "Ｘ") (fmt 0x7078c, 0x704b6 / 0x70352).
    virtual void EntryError(int32_t /*member*/, bool /*entry*/) {}
};

// GameClass.
int32_t GetPartyMemberID(const Table &t, int32_t slot);             // @ 0x3e20e8
void SetPartyMemberID(const Table &t, int32_t slot, int32_t id);    // @ 0x3e3390
int32_t GetUsePartyNumber(const Table &t);                          // @ 0x3e32a4
void SetUsePartyNumber(const Table &t, int32_t n);                  // @ 0x3e32b4
int32_t GetPartyMemberData(const Table &t, int32_t slot);           // @ 0x3e3710 (-1 = nullptr)
int32_t GetControlMemberPos(const Table &t);                        // @ 0x3f3314
int32_t GetMemberNo(const Table &t, int32_t member);                // @ 0x3ea6d4

// FieldClass.
void InitEntryPartyMember(const Table &t);                                        // @ 0x3bd00c
void AddEntryPartyMember(const Table &t, Members &m, int32_t member);             // @ 0x3bd04c
void SetEntryPartyMember(const Table &t, Members &m, int32_t member, bool entry);  // @ 0x3bd0c4
void SwapPartyMember(const Table &t, Members &m, int32_t a, int32_t b);           // @ 0x3bd15c
void RemovePartyMember(const Table &t, Members &m, int32_t slot);                 // @ 0x3bd278
void SetPartyMember(const Table &t, Members &m, int32_t slot, int32_t member);    // @ 0x3bd284
void SetPartyMember(const Table &t, Members &m, int32_t slot, int32_t member, int32_t row);  // @ 0x3bd2f4
int32_t GetPartyMemberFormation(const Table &t, const Members &m, int32_t slot);  // @ 0x3bd3c8
bool IsMemberExist(const Table &t, int32_t member);                               // @ 0x3bd41c
int32_t GetMemberPosition(const Table &t, int32_t member);                        // @ 0x3bd438
int32_t GetPartyEmptyPosition(const Table &t);                                    // @ 0x3bd558
void PartyMemberAway(const Table &t, Members &m);                                 // @ 0x3bd660
bool IsMemberCondition(const Members &m, int32_t id, uint32_t bits);              // @ 0x3d0014
void SetMemberCondition(Members &m, int32_t id, uint32_t bits, bool set);         // @ 0x3d5a84

}  // namespace ffd::game::party
