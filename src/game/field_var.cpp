// field_var.cpp -- FieldClass's script flags / variables, references, conditions and resets (Milestone 80; see
// field_var.h for the verified address ranges and the layout).
//
// This software may be modified and distributed under the terms of the MIT license.
// PARITY-FILE: VERIFIED emu_var (tools/parity/emu_var.py: unicorn op-sequence cases; the helpers below are parts of
// the verified functions)
#include "game/field_var.h"

#include <climits>
#include <cstring>

namespace ffd::game::fieldvar {

bool g_canary = false;

namespace {

// s_FlagSizes @ 0x3189b8, s_VariableSizes @ 0x3189d0 and s_Operators @ 0x3189e8 lie back to back: GetFlagSize /
// GetVariableSize / the operator reference index them unchecked, so one table answers each read of the 22 words.
constexpr int32_t kSizeTable[22] = {4, 16, 3, 16, 1, 1, 128, 80, 32, 24, 8, 8, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9};
constexpr int32_t kVarSizesAt = 6;
constexpr int32_t kOperatorsAt = 12;

int32_t SizeTable(const State *s, int64_t i) {
    if (i >= 0 && i < 22) return kSizeTable[i];
    if (s) ++s->oob;
    return 0;
}

// 0x31915c / 0x319170 / 0x319184 / 0x3191ac / 0x31954c (offset tables of C strings); "empty" @ 0x71ef5.
constexpr const char *kEmpty = "empty";
constexpr const char *kFlagNames[5] = {"system", "local", "map_local", "treasure", "global"};
constexpr const char *kVariableNames[5] = {"system", "local", "temporary", "map_local", "global"};
constexpr const char *kOperatorNames[10] = {"==", "!=", ">", "<", ">=", "<=", "&=", "|=", "^=", "!="};
constexpr const char *kCalcOperatorNames[12] = {"=", "+=", "-=", "*=", "/=", "%=", "&", "|", "^", "!", "<<", ">>"};
constexpr const char *kReferenceNames[19] = {"operator", "flag", "flag_state", "variable", "chara", "party", "event",
                                             "item", "battle", "constant", "input", "etc", "empty", "empty",
                                             "map_position", "random", "position", "map", "encount"};

constexpr const char *kGetFlagOut = "GetFlag() array index out. type=%d index=%d";                 // 0x730fd
constexpr const char *kGetVariableOut = "GetVariable() array index out. type=%d index=%d";         // 0x7081a
constexpr const char *kCheckInvalid = "CheckCondition() invalid param. left=%d %s right=%d";       // 0x72971
constexpr const char *kSetFlagInvalid = "SetReferenceFlag() invalid param. type=%s(%d) control=%d";  // 0x70977
constexpr const char *kCalcInvalid = "CalculateVariable() invalid param. left=%d operate=%s right=%d";  // 0x724f6
constexpr const char *kRefInvalid = "GetReference() invalid param. referenceType=%s";             // 0x7237f
constexpr const char *kRefInvalid2 = " target=%d type=%d index=%d\n";                              // 0x70e83

int32_t Add(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) + static_cast<uint32_t>(b)); }
int32_t Sub(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) - static_cast<uint32_t>(b)); }
int32_t Mul(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) * static_cast<uint32_t>(b)); }
// sdiv: INT_MIN / -1 = INT_MIN; msub keeps the remainder 0 there.
int32_t SDiv(int32_t a, int32_t b) { return (a == INT_MIN && b == -1) ? INT_MIN : a / b; }
int32_t SMod(int32_t a, int32_t b) { return Sub(a, Mul(SDiv(a, b), b)); }
uint32_t Bit(int32_t i) { return 1u << (static_cast<uint32_t>(i) & 31); }

// GetBuffToWord @ 0x382128: a big-endian s16 (the high byte sign-extended).
int32_t Word16(const uint8_t *l, int32_t off) {
    return static_cast<int32_t>(static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(l[off]))) << 8) |
           l[off + 1];
}

// The flag word `word` of types 0..4 / the variable `index` of types 0..4 (FieldClass+ offsets, 64-bit math).
int64_t FlagOff(const State &s, int32_t type, int64_t word) {
    const int64_t g = s.group();
    switch (type) {
        case 0: return kFlag0 + 4 * word;
        case 1: return kFlag1 + 64 * g + 4 * word;
        case 2: return kFlag2 + 4 * word;
        case 3: return kFlag3 + 64 * g + 4 * word;
        default: return kFlag4 + 4 * g + 4 * word;
    }
}

int64_t VarOff(const State &s, int32_t type, int64_t index) {
    const int64_t g = s.group();
    switch (type) {
        case 0: return kVar0 + 4 * index;
        case 1: return kVar1 + 0x140 * g + 4 * index;
        case 2: return kVar2 + 4 * index;
        case 3: return kVar3 + 4 * index;
        default: return kVar4 + 0x20 * g + 4 * index;
    }
}

// A work variable (type 2, FieldClass+0xe9ac + 4 v, unchecked).
int32_t Work(const State &s, int32_t v) { return s.Word(kVar2 + 4 * static_cast<int64_t>(v)); }

bool IsArrayType(int32_t type) { return static_cast<uint32_t>(type) <= 4; }

// CalculateVariable's operator switch (SetReferenceVariable inlines the same one).
int32_t Calc(Host &h, int32_t left, int32_t op, int32_t right) {
    switch (op) {
        case 0: return right;
        case 1: return Add(right, left);
        case 2: return g_canary ? Sub(right, left) : Sub(left, right);
        case 3: return Mul(right, left);
        case 4:
            if (right != 0) return SDiv(left, right);
            break;
        case 5:
            if (right != 0) return SMod(left, right);
            break;
        case 6: return right & left;
        case 7: return right | left;
        case 8: return right ^ left;
        default: break;
    }
    h.Sprintf(kCalcInvalid, {left, right}, GetCalcOperatorName(op));
    return 0;
}

}  // namespace

int32_t State::Word(int64_t off) const {
    const int64_t i = off - kBase;
    if (i < 0 || i + 4 > static_cast<int64_t>(m.size())) {
        ++oob;
        return 0;
    }
    int32_t v;
    std::memcpy(&v, m.data() + i, 4);
    return v;
}

void State::SetWord(int64_t off, int32_t v) {
    const int64_t i = off - kBase;
    if (i < 0 || i + 4 > static_cast<int64_t>(m.size())) {
        ++oob;
        return;
    }
    std::memcpy(m.data() + i, &v, 4);
}

// ---------------------------------------------------------------------------------------------------------------
// Sizes, names, small helpers

// PARITY: VERIFIED FieldClass::GetFlagSize @ 0x3cc0e8..0x3cc0f8 (emu_var): s_FlagSizes[type], unchecked
int32_t GetFlagSize(int32_t type) { return SizeTable(nullptr, type); }

// PARITY: VERIFIED FieldClass::GetVariableSize @ 0x3cc0f8..0x3cc108 (emu_var): s_VariableSizes[type], unchecked
int32_t GetVariableSize(int32_t type) { return SizeTable(nullptr, static_cast<int64_t>(type) + kVarSizesAt); }

// PARITY: VERIFIED FieldClass::IndexToBit @ 0x3cc39c..0x3cc3a8 (emu_var)
int32_t IndexToBit(int32_t i) { return static_cast<int32_t>(Bit(i)); }

// PARITY: VERIFIED FieldClass::IndexToOffset @ 0x3cc3a8..0x3cc3bc (emu_var): i / 32 rounded toward zero
int32_t IndexToOffset(int32_t i) { return (i < 0 ? i + 31 : i) >> 5; }

// PARITY: VERIFIED FieldClass::GetFlagName @ 0x3c3a98..0x3c3ac0 (emu_var)
const char *GetFlagName(int32_t type) { return static_cast<uint32_t>(type) <= 4 ? kFlagNames[type] : kEmpty; }

// PARITY: VERIFIED FieldClass::GetVariableName @ 0x3c3ac0..0x3c3ae8 (emu_var)
const char *GetVariableName(int32_t type) { return static_cast<uint32_t>(type) <= 4 ? kVariableNames[type] : kEmpty; }

// PARITY: VERIFIED FieldClass::GetOperatorName @ 0x3c3ae8..0x3c3b10 (emu_var)
const char *GetOperatorName(int32_t op) { return static_cast<uint32_t>(op) <= 9 ? kOperatorNames[op] : kEmpty; }

// PARITY: VERIFIED FieldClass::GetCalcOperatorName @ 0x3c3b10..0x3c3b38 (emu_var)
const char *GetCalcOperatorName(int32_t op) {
    return static_cast<uint32_t>(op) <= 0xb ? kCalcOperatorNames[op] : kEmpty;
}

// PARITY: VERIFIED FieldClass::GetReferenceName @ 0x3cdae4..0x3cdb0c (emu_var)
const char *GetReferenceName(int32_t kind) {
    return static_cast<uint32_t>(kind) <= 0x12 ? kReferenceNames[kind] : kEmpty;
}

// PARITY: VERIFIED FieldClass::KeyWaitParamToKeyFlags @ 0x3c25f4..0x3c25fc (emu_var)
int32_t KeyWaitParamToKeyFlags(int32_t p) { return p & 0xff; }

// PARITY: VERIFIED FieldClass::KeyWaitParamToVariableType @ 0x3c2650..0x3c2658 (emu_var)
int32_t KeyWaitParamToVariableType(int32_t p) { return static_cast<int32_t>(static_cast<uint32_t>(p) >> 24); }

// PARITY: VERIFIED FieldClass::KeyWaitParamToVariableIndex @ 0x3c2658..0x3c2660 (emu_var)
int32_t KeyWaitParamToVariableIndex(int32_t p) { return (p >> 8) & 0xffff; }

// PARITY: VERIFIED FieldClass::GetInputKeys @ 0x3c25fc..0x3c2650 (emu_var): the two NEON lane masks 0x6f7f0
// {0x10, 0x20, 0x40, 0x80} / 0x6f9b0 {1, 2, 4, 8}: each bit of `keys` that `want` also has.
int32_t GetInputKeys(int32_t want, int32_t keys) {
    static constexpr int32_t kMasks[8] = {0x10, 0x20, 0x40, 0x80, 1, 2, 4, 8};
    int32_t r = 0;
    for (int32_t m : kMasks) r |= (want & m) != 0 ? (keys & m) : 0;
    return r;
}

// PARITY: VERIFIED GetBuffToLong @ 0x38219c..0x3821c4 (emu_var): big-endian u32
int32_t GetBuffToLong(const uint8_t *buf, int32_t off) {
    const uint8_t *p = buf + off;
    return static_cast<int32_t>(static_cast<uint32_t>(p[0]) << 24 | static_cast<uint32_t>(p[1]) << 16 |
                                static_cast<uint32_t>(p[2]) << 8 | p[3]);
}

// ---------------------------------------------------------------------------------------------------------------
// Flags

// PARITY: VERIFIED FieldClass::GetFlagValue @ 0x3cc108..0x3cc1e8 (emu_var, jump table 0x3191dc): word `word` of
// types 0..4; type 5 is the one word GameClass+0x1a174 whatever the index.
int32_t GetFlagValue(Host &h, const State &s, int32_t type, int32_t word) {
    if (IsArrayType(type)) return s.Word(FlagOff(s, type, word));
    if (type == 5) return static_cast<int32_t>(s.sys_flags);
    h.Sprintf(kGetFlagOut, {type, word}, nullptr);
    return 0;
}

// PARITY: VERIFIED FieldClass::SetFlagValue @ 0x3cc1e8..0x3cc284 (emu_var, jump table 0x3191e1)
void SetFlagValue(State &s, int32_t type, int32_t word, int32_t v) {
    if (IsArrayType(type)) s.SetWord(FlagOff(s, type, word), v);
    else if (type == 5) s.sys_flags = static_cast<uint32_t>(v);
}

// PARITY: VERIFIED FieldClass::SetFlag @ 0x3cc284..0x3cc39c (emu_var, jump table 0x3191e6): type 5 sets bit
// (index & 31) of GameClass+0x1a174; other types outside 0..5 do nothing.
void SetFlag(State &s, int32_t type, int32_t index, bool on) {
    const uint32_t bit = Bit(index);
    if (IsArrayType(type)) {
        const int64_t off = FlagOff(s, type, IndexToOffset(index));
        const uint32_t w = static_cast<uint32_t>(s.Word(off));
        s.SetWord(off, static_cast<int32_t>(on ? (w | bit) : (w & ~bit)));
    } else if (type == 5) {
        s.sys_flags = on ? (s.sys_flags | bit) : (s.sys_flags & ~bit);
    }
}

// PARITY: VERIFIED FieldClass::IsFlagEnabled @ 0x3cc634..0x3cc72c (emu_var, jump table 0x319206)
bool IsFlagEnabled(Host &h, const State &s, int32_t type, int32_t index) {
    const int32_t word = IndexToOffset(index);
    uint32_t v = 0;
    if (IsArrayType(type)) v = static_cast<uint32_t>(s.Word(FlagOff(s, type, word)));
    else if (type == 5) v = s.sys_flags;
    else h.Sprintf(kGetFlagOut, {type, word}, nullptr);
    return ((v >> (static_cast<uint32_t>(index) & 31)) & 1) != 0;
}

// PARITY: VERIFIED FieldClass::SetReferenceFlag @ 0x3cd37c..0x3cd6a4 (emu_var, jump tables 0x31926d clear /
// 0x319272 set / 0x319268 toggle): control 0 clear, 1 set, 2 toggle (a type outside 0..5 logs GetFlag's message
// there; clear / set ignore it), anything else logs its own message.
void SetReferenceFlag(Host &h, State &s, int32_t type, int32_t index, int32_t control) {
    const uint32_t bit = Bit(index);
    if (control != 0 && control != 1 && control != 2) {
        h.Sprintf(kSetFlagInvalid, {index, control}, GetFlagName(type));
        return;
    }
    if (IsArrayType(type)) {
        const int64_t off = FlagOff(s, type, IndexToOffset(index));
        const uint32_t w = static_cast<uint32_t>(s.Word(off));
        s.SetWord(off, static_cast<int32_t>(control == 0 ? (w & ~bit) : control == 1 ? (w | bit) : (w ^ bit)));
    } else if (type == 5) {
        s.sys_flags = control == 0 ? (s.sys_flags & ~bit) : control == 1 ? (s.sys_flags | bit) : (s.sys_flags ^ bit);
    } else if (control == 2) {
        h.Sprintf(kGetFlagOut, {type, IndexToOffset(index)}, nullptr);
    }
}

// PARITY: VERIFIED FieldClass::GetReferenceFlag @ 0x3cd6a4..0x3cd798 (emu_var, jump table 0x319277)
int32_t GetReferenceFlag(Host &h, const State &s, int32_t a, int32_t type, int32_t index) {
    (void)a;
    return IsFlagEnabled(h, s, type, index) ? 1 : 0;
}

// ---------------------------------------------------------------------------------------------------------------
// Variables

// PARITY: VERIFIED FieldClass::GetVariable @ 0x3cc3bc..0x3cc524 (emu_var, jump tables 0x3191f4 / 0x3191eb): 5:1 and
// indices above 8 log like a bad type.
int32_t GetVariable(Host &h, const State &s, int32_t type, int32_t index) {
    if (IsArrayType(type)) return s.Word(VarOff(s, type, index));
    if (type == 5 && static_cast<uint32_t>(index) <= 8) {
        switch (index) {
            case 0: return s.chapter;
            case 2: return s.Word(kGroup);
            case 3: return s.Word(kE464);
            case 4: return s.language == 5 ? 1 : s.language;
            case 5: return s.Word(kE468);
            case 6: return s.dc36;
            case 7: return s.Word(kE46c);
            case 8: return 1;
            default: break;  // 1
        }
    }
    h.Sprintf(kGetVariableOut, {type, index}, nullptr);
    return 0;
}

// PARITY: VERIFIED FieldClass::SetVariable @ 0x3cc524..0x3cc634 (emu_var, jump tables 0x319201 / 0x3191f9): 5:2 above
// 0xfe restores the scenario's group (+0xe470); 5:1, 5:4 and other types do nothing.
void SetVariable(State &s, int32_t type, int32_t index, int32_t v) {
    if (IsArrayType(type)) {
        s.SetWord(VarOff(s, type, index), v);
        return;
    }
    if (type != 5 || static_cast<uint32_t>(index) > 7) return;
    switch (index) {
        case 0: s.chapter = v; break;
        case 2: s.SetWord(kGroup, v > 0xfe ? s.Word(kGroupDefault) : v); break;
        case 3: s.SetWord(kE464, v); break;
        case 5: s.SetWord(kE468, v); break;
        case 6: s.dc36 = v != 0 ? 1 : 0; break;
        case 7: s.SetWord(kE46c, v); break;
        default: break;  // 1, 4
    }
}

// PARITY: VERIFIED FieldClass::GetReferenceVariable @ 0x3cda04..0x3cda10 (emu_var)
int32_t GetReferenceVariable(Host &h, const State &s, int32_t a, int32_t type, int32_t index) {
    (void)a;
    return GetVariable(h, s, type, index);
}

// PARITY: VERIFIED FieldClass::SetReferenceVariable @ 0x3cd798..0x3cda04 (emu_var, jump tables 0x31927c / 0x31928d /
// 0x319285): GetVariable (its log first), GetReference, the operator (a bad one or a zero divisor logs and stores 0),
// then SetVariable's stores inlined.
void SetReferenceVariable(Host &h, State &s, int32_t type, int32_t index, int32_t calc, int32_t kind, int32_t a,
                          int32_t b, int32_t c) {
    const int32_t left = GetVariable(h, s, type, index);
    const int32_t right = GetReference(h, s, kind, a, b, c);
    SetVariable(s, type, index, Calc(h, left, calc, right));
}

// PARITY: VERIFIED FieldClass::CalculateVariable @ 0x3cda10..0x3cdae4 (emu_var, jump table 0x319292)
int32_t CalculateVariable(Host &h, int32_t left, int32_t op, int32_t right) { return Calc(h, left, op, right); }

// ---------------------------------------------------------------------------------------------------------------
// Resets

// PARITY: VERIFIED FieldClass::InitFlags @ 0x3c3b38..0x3c3ca4 (emu_var): types 0..4 of the current group
void InitFlags(State &s) {
    for (int32_t t = 0; t <= 4; ++t)
        for (int32_t i = 0; i < GetFlagSize(t); ++i) SetFlagValue(s, t, i, 0);
}

// PARITY: VERIFIED FieldClass::InitFlags(int) @ 0x3c3ca4..0x3c3d08 (emu_var)
void InitFlags(State &s, int32_t type) {
    for (int32_t i = 0; i < SizeTable(&s, type); ++i) SetFlagValue(s, type, i, 0);
}

// PARITY: VERIFIED FieldClass::InitVariables @ 0x3c3d08..0x3c3e74 (emu_var): types 0..4 of the current group
void InitVariables(State &s) {
    for (int32_t t = 0; t <= 4; ++t)
        for (int32_t i = 0; i < GetVariableSize(t); ++i) SetVariable(s, t, i, 0);
}

// PARITY: VERIFIED FieldClass::InitVariables(int) @ 0x3c3e74..0x3c3ed8 (emu_var)
void InitVariables(State &s, int32_t type) {
    for (int32_t i = 0; i < SizeTable(&s, static_cast<int64_t>(type) + kVarSizesAt); ++i) SetVariable(s, type, i, 0);
}

// PARITY: VERIFIED FieldClass::InitFlagAndVariableOfStart @ 0x3c3ed8..0x3c3f90 (emu_var): InitFlags + InitVariables
// in each group 0..5, the group word restored.
void InitFlagAndVariableOfStart(State &s) {
    const int32_t saved = s.Word(kGroup);
    for (int32_t g = 0; g < kGroups; ++g) {
        s.SetWord(kGroup, g);
        InitFlags(s);
        InitVariables(s);
    }
    s.SetWord(kGroup, saved);
}

namespace {

// The per-group loop OfSelect / OfLoad / OfContinue share: one flag type, then two variable types.
void ClearInGroups(State &s, int32_t flag_type, int32_t var_a, int32_t var_b) {
    const int32_t saved = s.Word(kGroup);
    for (int32_t g = 0; g < kGroups; ++g) {
        s.SetWord(kGroup, g);
        for (int32_t i = 0; i < GetFlagSize(flag_type); ++i) SetFlagValue(s, flag_type, i, 0);
        for (int32_t i = 0; i < GetVariableSize(var_a); ++i) SetVariable(s, var_a, i, 0);
        for (int32_t i = 0; i < GetVariableSize(var_b); ++i) SetVariable(s, var_b, i, 0);
    }
    s.SetWord(kGroup, saved);
}

}  // namespace

// PARITY: VERIFIED FieldClass::InitFlagAndVariableOfSelect @ 0x3c3f90..0x3c40b4 (emu_var): flag type 2, variable types
// 3 and 2 (ModeInit mode 0x10000, LoadStoryGameData)
void InitFlagAndVariableOfSelect(State &s) { ClearInGroups(s, 2, 3, 2); }

// PARITY: VERIFIED FieldClass::InitFlagAndVariableOfLoad @ 0x3c40b4..0x3c41d8 (emu_var): flag type 0, variable types
// 0 and 2 (ModeInit mode 0x10001, LoadStoryGameData)
void InitFlagAndVariableOfLoad(State &s) { ClearInGroups(s, 0, 0, 2); }

// PARITY: VERIFIED FieldClass::InitFlagAndVariableOfContinue @ 0x3c41d8..0x3c42fc (emu_var): as OfLoad (ModeInit mode
// 0x10002)
void InitFlagAndVariableOfContinue(State &s) { ClearInGroups(s, 0, 0, 2); }

// PARITY: VERIFIED FieldClass::InitFlagAndVariableOfReload @ 0x3c42fc..0x3c44f4 (emu_var): variable type 2 in each
// group (ModeInit mode 0x10003, the battle return)
void InitFlagAndVariableOfReload(State &s) {
    const int32_t saved = s.Word(kGroup);
    for (int32_t g = 0; g < kGroups; ++g) {
        s.SetWord(kGroup, g);
        for (int32_t i = 0; i < GetVariableSize(2); ++i) SetVariable(s, 2, i, 0);
    }
    s.SetWord(kGroup, saved);
}

// ---------------------------------------------------------------------------------------------------------------
// References and conditions

// PARITY: VERIFIED FieldClass::GetReference @ 0x3ccf6c..0x3cd290 (emu_var, jump table 0x319247): kinds 0 operator
// (s_Operators[c]), 1 flag (IsFlagEnabled inlined), 2 flag state, 3 variable, 9 / 10 constant / input (c), 15 random,
// 16 position, 18 encount (inlined) here; 4..8, 11, 14 and 17 are the host's tail calls; 12, 13 and out-of-range
// kinds log twice and answer 0.
int32_t GetReference(Host &h, const State &s, int32_t kind, int32_t a, int32_t b, int32_t c) {
    switch (kind) {
        case 0: return SizeTable(&s, static_cast<int64_t>(c) + kOperatorsAt);
        case 1: {
            const int32_t word = IndexToOffset(c);
            uint32_t v = 0;
            if (IsArrayType(b)) v = static_cast<uint32_t>(s.Word(FlagOff(s, b, word)));
            else if (b == 5) v = s.sys_flags;
            else h.Sprintf(kGetFlagOut, {b, word}, nullptr);
            return static_cast<int32_t>((v >> (static_cast<uint32_t>(c) & 31)) & 1);
        }
        case 2: return c != 0 ? 1 : 0;
        case 3: return GetVariable(h, s, b, c);
        case 4: return h.GetReferenceChara(a, b, c);
        case 5: return h.GetReferenceParty(a, b, c);
        case 6: return h.GetReferenceEvent(a, b, c);
        case 7: return h.GetReferenceItem(a, b, c);
        case 8: return h.GetReferenceBattle(a, b, c);
        case 9:
        case 10: return c;
        case 11: return h.GetReferenceEtc(a, b, c);
        case 14: return h.GetReferenceMapPosition(a, b, c);
        case 15: return GetReferenceRandom(h, a, b, c);
        case 16:
            return static_cast<int32_t>(static_cast<uint32_t>(b) | static_cast<uint32_t>(a) << 20 |
                                        static_cast<uint32_t>(c) << 8);
        case 17: return h.GetReferenceMap(a, b, c);
        case 18: return GetReferenceEncount(h, a, b, c);
        default: break;  // 12, 13, out of range
    }
    h.Sprintf(kRefInvalid, {}, kEmpty);
    h.Sprintf(kRefInvalid2, {kind, a, b}, nullptr);
    return 0;
}

// PARITY: VERIFIED FieldClass::GetReferenceIndex @ 0x3ccf54..0x3ccf6c (emu_var)
int32_t GetReferenceIndex(const State &s, bool var, int32_t v) { return var ? Work(s, v) : v; }

// PARITY: VERIFIED FieldClass::GetReferenceOperator @ 0x3cdb0c..0x3cdb1c (emu_var): s_Operators[c], unchecked
int32_t GetReferenceOperator(int32_t a, int32_t b, int32_t c) {
    (void)a;
    (void)b;
    return SizeTable(nullptr, static_cast<int64_t>(c) + kOperatorsAt);
}

// PARITY: VERIFIED FieldClass::GetReferenceFlagState @ 0x3cdb1c..0x3cdb28 (emu_var)
int32_t GetReferenceFlagState(int32_t a, int32_t b, int32_t c) {
    (void)a;
    (void)b;
    return c != 0 ? 1 : 0;
}

// PARITY: VERIFIED FieldClass::GetReferenceConstant @ 0x3cf0c8..0x3cf0d0 (emu_var)
int32_t GetReferenceConstant(int32_t a, int32_t b, int32_t c) {
    (void)a;
    (void)b;
    return c;
}

// PARITY: VERIFIED FieldClass::GetReferenceInput @ 0x3cf0d0..0x3cf0d8 (emu_var)
int32_t GetReferenceInput(int32_t a, int32_t b, int32_t c) {
    (void)a;
    (void)b;
    return c;
}

// PARITY: VERIFIED FieldClass::GetReferenceRandom @ 0x3cf524..0x3cf57c (emu_var): b + Rand((c - b) * 10) / 10
int32_t GetReferenceRandom(Host &h, int32_t a, int32_t b, int32_t c) {
    (void)a;
    return Add(h.Rand(Mul(Sub(c, b), 10)) / 10, b);
}

// PARITY: VERIFIED FieldClass::GetReferenceEncount @ 0x3cf764..0x3cf778 (emu_var): [+0xac8][a * 6 + b]
int32_t GetReferenceEncount(Host &h, int32_t a, int32_t b, int32_t c) {
    (void)c;
    return h.EncountWord(Add(Mul(a, 6), b));
}

// PARITY: VERIFIED FieldClass::CheckCondition @ 0x3cd290..0x3cd370 (emu_var, jump table 0x31925f): 0 ==, 1 / 8 !=,
// 2 >, 3 <, 4 >=, 5 <=, 6 any common bit, 7 either non-zero; another operator logs and fails.
bool CheckCondition(Host &h, int32_t left, int32_t op, int32_t right) {
    switch (op) {
        case 0: return left == right;
        case 1:
        case 8: return left != right;
        case 2: return left > right;
        case 3: return left < right;
        case 4: return left >= right;
        case 5: return left <= right;
        case 6: return (left & right) != 0;
        case 7: return (left | right) != 0;
        default: break;
    }
    h.Sprintf(kCheckInvalid, {left, right}, GetOperatorName(op));
    return false;
}

// PARITY: VERIFIED FieldClass::SetRegistryNegative @ 0x3cd370..0x3cd37c (emu_var): mode 0 (the IF jump), goto 0
void SetRegistryNegative(int32_t *reg, int32_t line) {
    reg[4] = 0;
    reg[5] = 0;
    reg[6] = line;
}

// PARITY: VERIFIED FieldClass::ScriptIf @ 0x3ccd10..0x3ccf54 (emu_var, jump table 0x31923e): the ten parameter words
// at +0xf46c ({b2, kind, a, b, c} per side, mask bits 0..5 make a / b / c work variable indices), the operator (mask
// bit 6) and the line; the script jumps (SetRegistryNegative inlined) when the condition fails or the operator is bad.
void ScriptIf(Host &h, const State &s, const uint8_t *l, int32_t *reg, int32_t *p) {
    const uint32_t mask = l[1];
    const auto var = [&](int32_t v, int bit) { return ((mask >> bit) & 1) ? Work(s, v) : v; };
    p[0] = l[2];
    p[1] = l[3];
    p[2] = var(Word16(l, 4), 0);
    p[3] = var(Word16(l, 6), 1);
    p[4] = var(GetBuffToLong(l, 8), 2);
    p[5] = l[0xc];
    p[6] = l[0xd];
    p[7] = var(Word16(l, 0xe), 3);
    p[8] = var(Word16(l, 0x10), 4);
    p[9] = var(GetBuffToLong(l, 0x12), 5);
    const int32_t left = GetReference(h, s, p[1], p[2], p[3], p[4]);
    const int32_t right = GetReference(h, s, p[6], p[7], p[8], p[9]);
    const int32_t op = var(Word16(l, 0x16), 6);
    const int32_t target = Word16(l, 0x18);
    bool jump;
    switch (op) {
        case 0: jump = left != right; break;
        case 1:
        case 8: jump = left == right; break;
        case 2: jump = left <= right; break;
        case 3: jump = left >= right; break;
        case 4: jump = left < right; break;
        case 5: jump = left > right; break;
        case 6: jump = (right & left) == 0; break;
        case 7: jump = (right | left) == 0; break;
        default:
            h.Sprintf(kCheckInvalid, {left, right}, GetOperatorName(op));
            jump = true;
            break;
    }
    if (jump) SetRegistryNegative(reg, target);
}

// ---------------------------------------------------------------------------------------------------------------
// Script parameters

// PARITY: VERIFIED FieldClass::ReadScriptVariableParamsOfShort @ 0x3d5944..0x3d59d4 (emu_charact op 81, emu_var): the
// same function as fieldchr::ReadScriptVariableParamsOfShort, on this module's work variables.
void ReadScriptVariableParamsOfShort(const State &s, const uint8_t *l, int32_t start, int32_t count, int32_t *out) {
    if (count < 1) return;
    const uint32_t bits = l[start];
    for (int32_t i = 0; i < count; ++i) {
        const int32_t v = Word16(l, Add(start, Add(1, 2 * i)));
        out[i] = ((bits >> (static_cast<uint32_t>(i) & 31)) & 1) ? Work(s, v) : v;
    }
}

// PARITY: VERIFIED FieldClass::ReadScriptVariableParamsOfByte @ 0x3d5adc..0x3d5b30 (emu_var): `count` bytes from
// line[start + 1]
void ReadScriptVariableParamsOfByte(const State &s, const uint8_t *l, int32_t start, int32_t count, int32_t *out) {
    if (count < 1) return;
    const uint32_t bits = l[start];
    for (int32_t i = 0; i < count; ++i) {
        const int32_t v = l[start + 1 + i];
        out[i] = ((bits >> (static_cast<uint32_t>(i) & 31)) & 1) ? Work(s, v) : v;
    }
}

// PARITY: VERIFIED FieldClass::ReadScriptVariableParams @ 0x3d6138..0x3d61f4 (emu_var): bytes when size == 1, else
// big-endian shorts
void ReadScriptVariableParams(const State &s, const uint8_t *l, int32_t start, int32_t count, int32_t *out,
                              int32_t size) {
    if (count < 1) return;
    const uint32_t bits = l[start];
    int32_t pos = Add(start, 1);
    for (int32_t i = 0; i < count; ++i) {
        int32_t v;
        if (size == 1) {
            v = l[pos];
            pos = Add(pos, 1);
        } else {
            v = Word16(l, pos);
            pos = Add(pos, 2);
        }
        out[i] = ((bits >> (static_cast<uint32_t>(i) & 31)) & 1) ? Work(s, v) : v;
    }
}

// ---------------------------------------------------------------------------------------------------------------
// MoveScript

// PARITY: VERIFIED MoveScript @ 0x3d2cb0..0x3d2e2c, 0x3d32b4..0x3d3370, 0x3d3cf8..0x3d3d28, 0x3d43d0..0x3d4520,
// 0x3d45b0..0x3d462c (emu_var op 49): VARIABLE / FLAG / MEMBER_ANIME_CHANGE / IF / VARIABLE_SET_LIST /
// MENU_FLAGS_CONTROL
bool MoveScriptVar(Host &h, State &s, const uint8_t *l, int32_t *reg, int32_t *p) {
    const auto clear = [&] {
        for (int i = 0; i < 10; ++i) p[i] = 0;
    };
    switch (l[0]) {
        case kOpVariable: {  // 0x3d2cb0: {kind, mask, s16 type, index, calc, a, b, s32 c}
            clear();
            const int32_t kind = l[1];
            const uint32_t mask = l[2];
            const auto var = [&](int32_t v, int bit) { return ((mask >> bit) & 1) ? Work(s, v) : v; };
            p[0] = var(Word16(l, 3), 0);
            p[1] = var(Word16(l, 5), 1);
            p[2] = var(Word16(l, 7), 2);
            p[3] = var(Word16(l, 9), 3);
            p[4] = var(Word16(l, 0xb), 4);
            const int32_t c = var(GetBuffToLong(l, 0xd), 5);
            p[5] = c;
            SetReferenceVariable(h, s, p[0], p[1], p[2], kind, p[3], p[4], c);
            return true;
        }
        case kOpFlag:  // 0x3d2dd0: {mask, s16 type, index, control}
            clear();
            ReadScriptVariableParamsOfShort(s, l, 1, 3, p);
            SetReferenceFlag(h, s, p[0], p[1], p[2]);
            return true;
        case kOpMemberAnime: {  // 0x3d32b4: {mask, s16 member, +0xb9, +0xb6 (its low byte, sign-extended)}
            clear();
            ReadScriptVariableParamsOfShort(s, l, 1, 3, p);
            const int32_t member = p[0];
            h.SetMemberLook(member, static_cast<uint8_t>(p[1]), static_cast<int16_t>(static_cast<int8_t>(p[2])));
            const int32_t no = h.GetMemberNo(member);
            if (no == h.GetPartyMemberID(h.GetControlMemberPos())) h.InitControlMember();
            return true;
        }
        case kOpIf:  // 0x3d3cf8
            ScriptIf(h, s, l, reg, p);
            return true;
        case kOpVariableSetList: {  // 0x3d43d0: {type, n, n x {s16 index, s32 value}} (SetVariable inlined)
            const int32_t n = l[2];
            const int32_t type = l[1];
            for (int32_t i = 0; i < n; ++i) SetVariable(s, type, Word16(l, 3 + 6 * i), GetBuffToLong(l, 5 + 6 * i));
            return true;
        }
        case kOpMenuFlags: {  // 0x3d45b0: {s16 values, s16 mask}: bits 0..10 of GameClass+0x3447c
            const int32_t on = Word16(l, 1);
            const int32_t mask = Word16(l, 3);
            for (int32_t i = 0; i < 0xb; ++i) {
                const uint32_t bit = 1u << i;
                if (!(bit & static_cast<uint32_t>(mask))) continue;
                s.menu_flags = (bit & static_cast<uint32_t>(on)) ? (s.menu_flags | bit) : (s.menu_flags & ~bit);
            }
            return true;
        }
        default: return false;
    }
}

}  // namespace ffd::game::fieldvar
