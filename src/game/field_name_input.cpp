// field_name_input.cpp -- FieldClass::SetMenuNameInput / MenuClass::Set_NameInputData (Milestone 69). See
// field_name_input.h.
//
// This software may be modified and distributed under the terms of the MIT license.
// PARITY-FILE: VERIFIED emu_fieldsent (tools/parity/emu_fieldsent.py op 10: unicorn, 0 mismatches)
#include "game/field_name_input.h"

namespace ffd::game::nameinput {

// MenuClass::Set_NameInputData @ 0x409c30..0x409c50 (the strcpy is __strcpy_chk(+0x5b0, text, 0x25)).
void Set_NameInputData(Data &d, const std::string &text, const Line &dflt, int32_t member, int32_t flag,
                       const Line &prompt) {
    d.dflt = dflt;
    d.member = member;
    d.flag = flag;
    d.prompt = prompt;
    d.text = text.substr(0, 0x24);  // (a longer string aborts in __strcpy_chk)
}

// FieldClass::SetMenuNameInput @ 0x3be0d0..0x3be204.
void SetMenuNameInput(Host &h, Data &d, int32_t prompt, int32_t text, int32_t member, int32_t flag) {
    const std::string s1 = h.ParseOneLine(h.Message(prompt));
    const std::string s2 = h.ParseOneLine(h.Message(text));
    h.ResetMemberName(member);
    const std::string s3 = h.ParseOneLine(h.Message(text));
    // (strcpy(name[member], name[member]): the same buffer.)
    Set_NameInputData(d, s2, s3, member, flag, s1);
}

}  // namespace ffd::game::nameinput
