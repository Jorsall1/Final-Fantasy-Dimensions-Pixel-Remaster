// field_name_input.h -- the NAME_INPUT opcode's set-up (Milestone 69): FieldClass::SetMenuNameInput and the
// MenuClass fields it fills.
//
// Verified 1:1 against libjniproxy.so under unicorn (tools/parity/emu_fieldsent.py op 10):
//   FieldClass::SetMenuNameInput(int, int, int, int)          @ 0x3be0d0..0x3be204
//   MenuClass::Set_NameInputData(char const *, char const *, int, int, char const *) @ 0x409c30..0x409c50
//
// SetMenuNameInput(prompt, text, member, flag): s1 = StrParseMessageOneLine(msg[prompt]), s2 =
// StrParseMessageOneLine(msg[text]) -- before the member's name is reset, so a <chaN> token there reads the
// name the member has now --, then the name (GameClass + member * 0x4c4 + 0x1a180, 0x30 bytes) = the default
// name table's ([GameClass+0x213e0][member]), s3 = StrParseMessageOneLine(msg[text]) again (now the
// default), a strcpy of the name buffer onto itself (no effect), and Set_NameInputData(s2, s3, member, flag,
// s1): MenuClass+0x5b0 = a copy of s2 (0x25 bytes: the text being edited), +0x5d8 = s3 (the "Default"
// text), +0x5e0 member, +0x5e4 flag, +0x5e8 = s1 (the prompt). msg = [FieldClass+0x380] (no bounds check).
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace ffd::game::nameinput {

using Line = std::optional<std::string>;

// MenuClass+0x5b0..0x5f0.
struct Data {
    std::string text;    // +0x5b0 char[0x25]
    Line dflt;           // +0x5d8 char *
    int32_t member = 0;  // +0x5e0
    int32_t flag = 0;    // +0x5e4
    Line prompt;         // +0x5e8 char *
};

class Host {
public:
    virtual ~Host() = default;
    virtual Line Message(int32_t n) = 0;                     // [FieldClass+0x380][n]
    virtual std::string ParseOneLine(const Line &s) = 0;     // GameClass::StrParseMessageOneLine (M66)
    virtual void ResetMemberName(int32_t member) = 0;        // strcpy(name[member], [GameClass+0x213e0][member])
};

void Set_NameInputData(Data &d, const std::string &text, const Line &dflt, int32_t member, int32_t flag,
                       const Line &prompt);
void SetMenuNameInput(Host &h, Data &d, int32_t prompt, int32_t text, int32_t member, int32_t flag);

}  // namespace ffd::game::nameinput
