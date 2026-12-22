// field_var.h -- FieldClass's script flags and variables, the script references (GetReference and the kinds it answers
// itself), the conditions and calculations the IF / VARIABLE / FLAG opcodes run, the flag / variable resets of every
// mode change, and the MoveScript opcodes built on them (Milestone 80).
//
// Verified 1:1 against libjniproxy.so under unicorn (tools/parity/emu_var.py):
//   GetBuffToLong(char*, int)                                   @ 0x38219c..0x3821c4
//   FieldClass::KeyWaitParamToKeyFlags(int)                     @ 0x3c25f4..0x3c25fc
//   FieldClass::GetInputKeys(int, int)                          @ 0x3c25fc..0x3c2650
//   FieldClass::KeyWaitParamToVariableType(int)                 @ 0x3c2650..0x3c2658
//   FieldClass::KeyWaitParamToVariableIndex(int)                @ 0x3c2658..0x3c2660
//   FieldClass::GetFlagName(int)                                @ 0x3c3a98..0x3c3ac0
//   FieldClass::GetVariableName(int)                            @ 0x3c3ac0..0x3c3ae8
//   FieldClass::GetOperatorName(int)                            @ 0x3c3ae8..0x3c3b10
//   FieldClass::GetCalcOperatorName(int)                        @ 0x3c3b10..0x3c3b38
//   FieldClass::InitFlags()                                     @ 0x3c3b38..0x3c3ca4
//   FieldClass::InitFlags(int)                                  @ 0x3c3ca4..0x3c3d08
//   FieldClass::InitVariables()                                 @ 0x3c3d08..0x3c3e74
//   FieldClass::InitVariables(int)                              @ 0x3c3e74..0x3c3ed8
//   FieldClass::InitFlagAndVariableOfStart()                    @ 0x3c3ed8..0x3c3f90
//   FieldClass::InitFlagAndVariableOfSelect()                   @ 0x3c3f90..0x3c40b4
//   FieldClass::InitFlagAndVariableOfLoad()                     @ 0x3c40b4..0x3c41d8
//   FieldClass::InitFlagAndVariableOfContinue()                 @ 0x3c41d8..0x3c42fc
//   FieldClass::InitFlagAndVariableOfReload()                   @ 0x3c42fc..0x3c44f4
//   FieldClass::GetFlagSize(int)                                @ 0x3cc0e8..0x3cc0f8
//   FieldClass::GetVariableSize(int)                            @ 0x3cc0f8..0x3cc108
//   FieldClass::GetFlagValue(int, int)                          @ 0x3cc108..0x3cc1e8
//   FieldClass::SetFlagValue(int, int, int)                     @ 0x3cc1e8..0x3cc284
//   FieldClass::SetFlag(int, int, bool)                         @ 0x3cc284..0x3cc39c
//   FieldClass::IndexToBit(int)                                 @ 0x3cc39c..0x3cc3a8
//   FieldClass::IndexToOffset(int)                              @ 0x3cc3a8..0x3cc3bc
//   FieldClass::GetVariable(int, int)                           @ 0x3cc3bc..0x3cc524
//   FieldClass::SetVariable(int, int, int)                      @ 0x3cc524..0x3cc634
//   FieldClass::IsFlagEnabled(int, int)                         @ 0x3cc634..0x3cc72c
//   FieldClass::ScriptIf(char*, int*)                           @ 0x3ccd10..0x3ccf54
//   FieldClass::GetReferenceIndex(bool, int)                    @ 0x3ccf54..0x3ccf6c
//   FieldClass::GetReference(int, int, int, int)                @ 0x3ccf6c..0x3cd290
//   FieldClass::CheckCondition(int, int, int)                   @ 0x3cd290..0x3cd370
//   FieldClass::SetRegistryNegative(int*, int)                  @ 0x3cd370..0x3cd37c
//   FieldClass::SetReferenceFlag(int, int, int)                 @ 0x3cd37c..0x3cd6a4
//   FieldClass::GetReferenceFlag(int, int, int)                 @ 0x3cd6a4..0x3cd798
//   FieldClass::SetReferenceVariable(int, int, int, int, int, int, int) @ 0x3cd798..0x3cda04
//   FieldClass::GetReferenceVariable(int, int, int)             @ 0x3cda04..0x3cda10
//   FieldClass::CalculateVariable(int, int, int)                @ 0x3cda10..0x3cdae4
//   FieldClass::GetReferenceName(int)                           @ 0x3cdae4..0x3cdb0c
//   FieldClass::GetReferenceOperator(int, int, int)             @ 0x3cdb0c..0x3cdb1c
//   FieldClass::GetReferenceFlagState(int, int, int)            @ 0x3cdb1c..0x3cdb28
//   FieldClass::GetReferenceConstant(int, int, int)             @ 0x3cf0c8..0x3cf0d0
//   FieldClass::GetReferenceInput(int, int, int)                @ 0x3cf0d0..0x3cf0d8
//   FieldClass::GetReferenceRandom(int, int, int)               @ 0x3cf524..0x3cf57c
//   FieldClass::GetReferenceEncount(int, int, int)              @ 0x3cf764..0x3cf778
//   FieldClass::ReadScriptVariableParamsOfByte(char*, int, int, int*)   @ 0x3d5adc..0x3d5b30
//   FieldClass::ReadScriptVariableParams(char*, int, int, int*, int)    @ 0x3d6138..0x3d61f4
//   MoveScript VARIABLE (0x03)                                  @ 0x3d2cb0..0x3d2dd0
//   MoveScript FLAG (0x04)                                      @ 0x3d2dd0..0x3d2e2c
//   MoveScript MEMBER_ANIME_CHANGE (0x1a)                       @ 0x3d32b4..0x3d3370
//   MoveScript IF (0x3d)                                        @ 0x3d3cf8..0x3d3d28
//   MoveScript VARIABLE_SET_LIST (0x6b, SetVariable inlined)    @ 0x3d43d0..0x3d4520
//   MoveScript MENU_FLAGS_CONTROL (0x70)                        @ 0x3d45b0..0x3d462c
//
// Layout (FieldClass+): 0xe464 variable 5:3, 0xe468 5:5 (the player control lock), 0xe46c 5:7 (the field UI
// suspension), 0xe470 the scenario's group, 0xe474 the group g (variable 5:2; 0..5); flags (bit arrays of s32 words):
// type 0 "system" 0xe478 (4 words), 2 "map_local" 0xe488 (3), 1 "local" 0xe494 + 0x40 g (16), 3 "treasure"
// 0xe614 + 0x40 g (16), 4 "global" 0xe794 + 4 g (1); variables (s32): type 0 "system" 0xe7ac (128), 2 "temporary"
// 0xe9ac (32, the script work registers), 1 "local" 0xea2c + 0x140 g (80), 3 "map_local" 0xf1ac (24), 4 "global"
// 0xf20c + 0x20 g (8); the region ends at 0xf2cc (the trigger queue). Flag type 5 is the word GameClass+0x1a174 and
// variable type 5 the pseudo variables (0 GameClass+0x19fe0 the scenario, 2 the group, 3 / 5 / 7 the words above,
// 4 the language GameClass+0xc (5 reads as 1), 6 the byte FieldClass+0xdc36, 8 the constant 1). None of the getters /
// setters bound-checks its index: State holds the whole region so an out-of-range index lands where it does in the
// original (an access outside the region is counted in State::oob, which the parity harness requires to stay 0).
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace ffd::game::fieldvar {

constexpr int32_t kBase = 0xe464;  // FieldClass+kBase .. +kEnd
constexpr int32_t kEnd = 0xf2cc;
constexpr int32_t kGroups = 6;

// FieldClass+ offsets.
enum Off : int32_t {
    kE464 = 0xe464,
    kE468 = 0xe468,
    kE46c = 0xe46c,
    kGroupDefault = 0xe470,
    kGroup = 0xe474,
    kFlag0 = 0xe478,
    kFlag2 = 0xe488,
    kFlag1 = 0xe494,
    kFlag3 = 0xe614,
    kFlag4 = 0xe794,
    kVar0 = 0xe7ac,
    kVar2 = 0xe9ac,
    kVar1 = 0xea2c,
    kVar3 = 0xf1ac,
    kVar4 = 0xf20c,
};

struct State {
    std::array<uint8_t, kEnd - kBase> m{};  // FieldClass+0xe464..+0xf2cc
    uint8_t dc36 = 0;                       // FieldClass+0xdc36 (variable 5:6)
    int32_t chapter = 0;                    // GameClass+0x19fe0 (variable 5:0)
    int32_t language = 0;                   // GameClass+0xc (variable 5:4)
    uint32_t sys_flags = 0;                 // GameClass+0x1a174 (flag type 5)
    uint32_t menu_flags = 0;                // GameClass+0x3447c (MENU_FLAGS_CONTROL)
    mutable int32_t oob = 0;                // port only: accesses outside the region / tables (must stay 0)

    // The s32 word at FieldClass+off (off inside the region; outside: oob, reads 0, writes dropped).
    int32_t Word(int64_t off) const;
    void SetWord(int64_t off, int32_t v);
    int32_t group() const { return Word(kGroup); }
};

class Host {
public:
    virtual ~Host() = default;
    // GameClass::_sprintf(fmt, ...): the %d arguments in order and the %s one (nullptr: none).
    virtual void Sprintf(const char *fmt, const std::vector<int32_t> &ints, const char *str) = 0;
    virtual int32_t Rand(int32_t n) = 0;  // GameClass::Rand
    // The reference kinds GetReference hands on (tail calls; not part of this module).
    virtual int32_t GetReferenceChara(int32_t a, int32_t b, int32_t c) = 0;        // kind 4  @ 0x3cdb28
    virtual int32_t GetReferenceParty(int32_t a, int32_t b, int32_t c) = 0;        // kind 5  @ 0x3ce5c8
    virtual int32_t GetReferenceEvent(int32_t a, int32_t b, int32_t c) = 0;        // kind 6  @ 0x3ce7dc
    virtual int32_t GetReferenceItem(int32_t a, int32_t b, int32_t c) = 0;         // kind 7  @ 0x3ced34
    virtual int32_t GetReferenceBattle(int32_t a, int32_t b, int32_t c) = 0;       // kind 8  @ 0x3ceec4
    virtual int32_t GetReferenceEtc(int32_t a, int32_t b, int32_t c) = 0;          // kind 11 @ 0x3cf0d8
    virtual int32_t GetReferenceMapPosition(int32_t a, int32_t b, int32_t c) = 0;  // kind 14 @ 0x3cf424
    virtual int32_t GetReferenceMap(int32_t a, int32_t b, int32_t c) = 0;          // kind 17 @ 0x3cf588
    virtual int32_t EncountWord(int32_t i) = 0;  // kind 18: [FieldClass+0xac8] + 4 i (6 words per area, unchecked)
    // MEMBER_ANIME_CHANGE: GameClass + member * 0x4c4 + 0x1a239 (u8) / + 0x1a236 (s16), GameClass::GetMemberNo,
    // GameClass::GetControlMemberPos / GetPartyMemberID, FieldClass::InitControlMember().
    virtual void SetMemberLook(int32_t member, uint8_t b9, int16_t b6) = 0;
    virtual int32_t GetMemberNo(int32_t member) = 0;
    virtual int32_t GetControlMemberPos() = 0;
    virtual int32_t GetPartyMemberID(int32_t pos) = 0;
    virtual void InitControlMember() = 0;
};

// Sizes, names, small helpers.
int32_t GetFlagSize(int32_t type);
int32_t GetVariableSize(int32_t type);
int32_t IndexToBit(int32_t i);
int32_t IndexToOffset(int32_t i);
const char *GetFlagName(int32_t type);
const char *GetVariableName(int32_t type);
const char *GetOperatorName(int32_t op);
const char *GetCalcOperatorName(int32_t op);
const char *GetReferenceName(int32_t kind);
int32_t KeyWaitParamToKeyFlags(int32_t p);
int32_t KeyWaitParamToVariableType(int32_t p);
int32_t KeyWaitParamToVariableIndex(int32_t p);
int32_t GetInputKeys(int32_t want, int32_t keys);
int32_t GetBuffToLong(const uint8_t *buf, int32_t off);

// Flags.
int32_t GetFlagValue(Host &h, const State &s, int32_t type, int32_t word);
void SetFlagValue(State &s, int32_t type, int32_t word, int32_t v);
void SetFlag(State &s, int32_t type, int32_t index, bool on);
bool IsFlagEnabled(Host &h, const State &s, int32_t type, int32_t index);
void SetReferenceFlag(Host &h, State &s, int32_t type, int32_t index, int32_t control);
int32_t GetReferenceFlag(Host &h, const State &s, int32_t a, int32_t type, int32_t index);

// Variables.
int32_t GetVariable(Host &h, const State &s, int32_t type, int32_t index);
void SetVariable(State &s, int32_t type, int32_t index, int32_t v);
int32_t GetReferenceVariable(Host &h, const State &s, int32_t a, int32_t type, int32_t index);
void SetReferenceVariable(Host &h, State &s, int32_t type, int32_t index, int32_t calc, int32_t kind, int32_t a,
                          int32_t b, int32_t c);
int32_t CalculateVariable(Host &h, int32_t left, int32_t op, int32_t right);

// Resets.
void InitFlags(State &s);
void InitFlags(State &s, int32_t type);
void InitVariables(State &s);
void InitVariables(State &s, int32_t type);
void InitFlagAndVariableOfStart(State &s);
void InitFlagAndVariableOfSelect(State &s);
void InitFlagAndVariableOfLoad(State &s);
void InitFlagAndVariableOfContinue(State &s);
void InitFlagAndVariableOfReload(State &s);

// References and conditions.
int32_t GetReference(Host &h, const State &s, int32_t kind, int32_t a, int32_t b, int32_t c);
int32_t GetReferenceIndex(const State &s, bool var, int32_t v);
int32_t GetReferenceOperator(int32_t a, int32_t b, int32_t c);
int32_t GetReferenceFlagState(int32_t a, int32_t b, int32_t c);
int32_t GetReferenceConstant(int32_t a, int32_t b, int32_t c);
int32_t GetReferenceInput(int32_t a, int32_t b, int32_t c);
int32_t GetReferenceRandom(Host &h, int32_t a, int32_t b, int32_t c);
int32_t GetReferenceEncount(Host &h, int32_t a, int32_t b, int32_t c);
bool CheckCondition(Host &h, int32_t left, int32_t op, int32_t right);
// The registry is MoveScript's result block (FieldClass+0xf428 as ints): [4] mode, [5] goto line, [6] if line.
void SetRegistryNegative(int32_t *reg, int32_t line);
// `params` = FieldClass+0xf46c (10 words).
void ScriptIf(Host &h, const State &s, const uint8_t *line, int32_t *reg, int32_t *params);

// Script parameters (bit i of line[start] makes value i a work variable index).
void ReadScriptVariableParamsOfShort(const State &s, const uint8_t *line, int32_t start, int32_t count, int32_t *out);
void ReadScriptVariableParamsOfByte(const State &s, const uint8_t *line, int32_t start, int32_t count, int32_t *out);
void ReadScriptVariableParams(const State &s, const uint8_t *line, int32_t start, int32_t count, int32_t *out,
                              int32_t size);

// The MoveScript opcodes of this module.
enum ScriptOp : int32_t {
    kOpVariable = 0x03,
    kOpFlag = 0x04,
    kOpMemberAnime = 0x1a,
    kOpIf = 0x3d,
    kOpVariableSetList = 0x6b,
    kOpMenuFlags = 0x70,
};
// One MoveScript line of these opcodes (false: line[0] is not one of them, nothing done). `params` = FieldClass+0xf46c
// (10 words), `reg` = the result block (FieldClass+0xf428 as ints).
bool MoveScriptVar(Host &h, State &s, const uint8_t *line, int32_t *reg, int32_t *params);

// The canary (tools/parity): CalculateVariable / SetReferenceVariable's "-=" computes right - left.
extern bool g_canary;

}  // namespace ffd::game::fieldvar
