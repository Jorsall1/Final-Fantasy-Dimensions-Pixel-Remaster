// text_parse.h -- GameClass's message text parser (Milestone 66): the <tag> substitution every field,
// battle and system message goes through (GameClass::StrParseMessageOneLine and its helpers), the line
// split (StrParseMessage / StrParseLine / StrGetLineCount) and the message table accessors that call it
// (GameClass::GetSystemMessage, FieldClass::GetMessageData / GetMessageNameData).
//
// A tag is "<" name number ">": the name picks a source by the first of the 12 names in .rodata
// 0x319cbe (4-byte slots) that occurs anywhere in the word (strstr, table order), the number is
// ATOI(word + strlen(name)):
//   0 tmp  FieldClass::GetVariable(2, n) as "%d"     6 abp  [GameClass+0x34410] + n * 0x30 (char *)
//   1 cha  GameClass+0x1a180 + n * 0x4c4 (the name)  7 mag  [GameClass+0x343c0] + n * 0x58 (char *)
//   2 par  cha of the current party's slot n         8 blv  BattleClass::BSC_GetValue(3, n) as "%d"
//   3 ite  GameClass+0x25380 + n * 0x60 (char *)     9 bsv  BattleClass::BSC_GetValue(6, n) as "%d"
//   4 job  [GameClass+0x4ddd0] + n * 0x98 (char *)  10 usv  s32 GameClass+0x4df80 + n * 4 as "%d"
//   5 abc  [GameClass+0x343e8] + n * 0x30 (char *)  11 usm  char * GameClass+0x4dfc0 + n * 8
// Any other word (no name in it) gives "". A '<' inside a tag nests (StrParseWords).
//
// Strings are std::string here; a null char * (an unset usm slot, a null table name) is CStr's
// nullopt, and the original's _sprintf (bionic vsprintf) prints it as "(null)".
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace ffd::game::text {

using CStr = std::optional<std::string>;  // a char *: nullopt = NULL

// The GameClass state StrGetRegularName reads. Every index is passed as the original computes it.
class TextHost {
public:
    virtual ~TextHost() = default;
    // FieldClass::GetReferenceVariable(0, 2, n) @ 0x3cda04 = FieldClass::GetVariable(2, n).
    virtual int32_t GetVariable(int32_t type, int32_t index) = 0;
    // BattleClass::BSC_GetValue(type, n) on GameClass+0x44d80.
    virtual int32_t BscGetValue(int32_t type, int32_t index) = 0;
    // (char *)(GameClass+0x1a180 + n * 0x4c4): the MEMBER_STATUS +0 name.
    virtual CStr MemberName(int64_t index) = 0;
    // s32 at GameClass+0x21428 + s32[GameClass+0x21424] * 32 + n * 4 (the party table's slot n).
    virtual int32_t PartySlotWord(int32_t index) = 0;
    // *(char **)(GameClass+0x25380 + n * 0x60), n < 0x280.
    virtual CStr ItemName(uint32_t index) = 0;
    // *(char **)(table + n * stride): jobs [+0x4ddd0] 0x98, commands [+0x343e8] 0x30, passives
    // [+0x34410] 0x30, magic [+0x343c0] 0x58.
    virtual CStr JobName(int32_t index) = 0;
    virtual CStr CommandName(int32_t index) = 0;
    virtual CStr PassiveName(int32_t index) = 0;
    virtual CStr MagicName(int32_t index) = 0;
    // GameClass+0x4df80 s32[n] (SetUserValue) and GameClass+0x4dfc0 char *[n] (SetUserMessage).
    virtual int32_t UserValue(int32_t index) = 0;
    virtual CStr UserMessage(int32_t index) = 0;
};

int32_t Atoi(const CStr &s);                                     // ATOI @ 0x382328
int32_t StrRegularToType(const std::string &word);               // @ 0x3ebb50
int32_t StrRegularToIndex(const std::string &word, int32_t type);  // @ 0x3ebd48
CStr StrGetRegularName(TextHost &h, int32_t type, int32_t index);  // @ 0x3ebdd8
CStr StrParseRegular(TextHost &h, const std::string &word);      // @ 0x3eba9c
int32_t StrGetTagEnd(const std::string &str, int32_t start);     // @ 0x3ec460
CStr StrParseWords(TextHost &h, const std::string &str, int32_t start);  // @ 0x3ec304
std::string StrParseMessageOneLine(TextHost &h, const std::string &str);  // @ 0x3e79a8
std::string StrParseLine(TextHost &h, const std::string &str, int32_t start);  // @ 0x3ec588
int32_t StrGetLineCount(const std::string &str);                 // @ 0x3ec00c
int32_t StrGetLineCount(const std::string &str, int32_t start);  // @ 0x3ec08c
int32_t StrGetLineBreak(const std::string &str, int32_t start, const std::string &set);  // @ 0x3ec10c
// GameClass::StrParseMessage(str, start, out) @ 0x3ec1dc (and (str, out) @ 0x3ec1d0 = start 0): the
// lines StrParseLine gives, StrGetLineCount(str, start) of them, appended to *out.
void StrParseMessage(TextHost &h, const std::string &str, int32_t start, std::vector<std::string> *out);
void StrParseMessage(TextHost &h, const std::string &str, std::vector<std::string> *out);

// The table accessors: GameClass::GetSystemMessage(n) @ 0x3e0f00 parses [GameClass+0x4de00][n];
// FieldClass::GetMessageData(n) @ 0x3bddbc parses [FieldClass+0x380][n]; GetMessageData(sys, n)
// @ 0x3bddd8 is GetSystemMessage(n) for sys != 0; GetMessageNameData(sys, n) @ 0x3bde04 parses
// [FieldClass+0x388][n], or gives "" for sys != 0. `raw` is the stored (unparsed) string.
std::string GetSystemMessage(TextHost &h, const std::string &raw);
std::string GetMessageData(TextHost &h, const std::string &raw);
std::string GetMessageData(TextHost &h, int32_t sys, const std::string &field_raw, const std::string &system_raw);
std::string GetMessageNameData(TextHost &h, int32_t sys, const std::string &raw);

}  // namespace ffd::game::text
