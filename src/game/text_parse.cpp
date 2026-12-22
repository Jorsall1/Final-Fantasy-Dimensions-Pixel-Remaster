// text_parse.cpp -- GameClass's message text parser (Milestone 66). See text_parse.h.
//
// Every function here is a 1-to-1 port of the cited libjniproxy.so range, checked under unicorn by
// tools/parity/emu_text.py (text_cases.cpp) on generated and real system_message.dat / msg*.dat
// strings. The callees the original reaches through the C runtime are modelled on std::string:
// strlen / strchr / strstr (no embedded NULs), _MALLOC + memcpy + the terminator store (a
// substring), _STRDUP / _STRDUP_TMP (a copy), and GameClass::_sprintf @ 0x3d978c
// (__vsprintf_chk into the 0x200-byte buffer at GameClass+0x7c030: "%s%s" / "%d", NULL as
// "(null)"; a result of 0x200 bytes or more aborts the original, here it is cut to 0x1ff).
//
// This software may be modified and distributed under the terms of the MIT license.
#include "game/text_parse.h"

#include <algorithm>
#include <cstdio>

namespace ffd::game::text {

namespace {

constexpr size_t kSprintfMax = 0x1ff;

// .rodata 0x319cbe: the regular names, 4-byte slots. Slot -1 (0x319cba) is "\xff".
const char *const kRegularNames[12] = {"tmp", "cha", "par", "ite", "job", "abc",
                                       "abp", "mag", "blv", "bsv", "usv", "usm"};

// PARITY: VERIFIED strlen of a regular-name slot (type -1 reads the 1-byte string before the table); emu_text
int32_t RegularNameLen(int32_t type) {
    return type < 0 || type >= 12 ? 1 : 3;
}

// PARITY: GLUE-ADAPTER strlen
int32_t Len(const std::string &s) {
    return static_cast<int32_t>(s.size());
}

// PARITY: GLUE-ADAPTER strchr(str + pos, c) -> pos + (hit - (str + pos)) or -1 (the original's csinv pattern)
int32_t FindFrom(const std::string &s, int32_t pos, char c) {
    if (pos < 0 || static_cast<size_t>(pos) >= s.size()) return -1;
    const size_t at = s.find(c, static_cast<size_t>(pos));
    return at == std::string::npos ? -1 : static_cast<int32_t>(at);
}

// PARITY: GLUE-ADAPTER _MALLOC(n + 1) + memcpy(buf, str + pos, n + 1) + buf[n] = 0
std::string Sub(const std::string &s, int32_t pos, int64_t n) {
    if (n <= 0 || pos < 0 || static_cast<size_t>(pos) >= s.size()) return std::string();
    return s.substr(static_cast<size_t>(pos), static_cast<size_t>(n));
}

// PARITY: GLUE-ADAPTER GameClass::_sprintf("%s%s", a, b) (bionic prints NULL as "(null)")
CStr Cat(const CStr &a, const CStr &b) {
    std::string out = (a ? *a : std::string("(null)")) + (b ? *b : std::string("(null)"));
    if (out.size() > kSprintfMax) out.resize(kSprintfMax);
    return out;
}

// PARITY: GLUE-ADAPTER GameClass::_sprintf("%d", v)
CStr Dec(int32_t v) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "%d", v);
    return std::string(buf);
}

// PARITY: GLUE-ADAPTER MATH_MIN (signed, csel lt)
int32_t MathMin(int32_t a, int32_t b) { return a < b ? a : b; }
// PARITY: GLUE-ADAPTER MATH_MAX (signed, csel gt)
int32_t MathMax(int32_t a, int32_t b) { return a > b ? a : b; }

// PARITY: VERIFIED the shared body of StrParseMessageOneLine @ 0x3e79ec..0x3e7af8 and StrParseLine
// @ 0x3ec60c..0x3ec714 (end = strlen / the line end); emu_text ops 1 / 4
std::string ParseSpan(TextHost &h, const std::string &str, int32_t pos, int32_t end) {
    CStr res = std::string();  // _STRDUP_TMP("")
    if (end <= pos) return *res;
    do {
        const int32_t lt = FindFrom(str, pos, '<');
        if (pos == lt) {
            res = Cat(res, StrParseWords(h, str, pos + 1));
            pos = StrGetTagEnd(str, pos + 1) + 1;
            if (pos >= end) break;
            continue;
        }
        int32_t e = end;
        if (lt != -1) e = MathMin(lt, end);
        res = Cat(res, Sub(str, pos, static_cast<int64_t>(e) - static_cast<int64_t>(pos)));
        pos = e;
    } while (pos < end);
    return *res;  // _STRDUP (never null: every step is a _sprintf result)
}

}  // namespace

// PARITY: VERIFIED ATOI @ 0x382328..0x382370 (unsigned digits only, 32-bit wrap); emu_text op 14
int32_t Atoi(const CStr &s) {
    if (!s) return 0;
    const std::string &t = *s;
    size_t i = 0;
    uint32_t c = i < t.size() ? static_cast<uint8_t>(t[i]) : 0u;
    if (c - 0x30u > 9u) return 0;
    uint32_t v = 0;
    do {
        v = v * 10u + c - 0x30u;
        ++i;
        c = i < t.size() ? static_cast<uint8_t>(t[i]) : 0u;
    } while (c - 0x30u < 10u);
    return static_cast<int32_t>(v);
}

// PARITY: VERIFIED GameClass::StrRegularToType @ 0x3ebb50..0x3ebd48 (strstr in table order, -1 none);
// emu_text op 8
int32_t StrRegularToType(const std::string &word) {
    for (int32_t k = 0; k < 12; ++k)
        if (word.find(kRegularNames[k]) != std::string::npos) return k;
    return -1;
}

// PARITY: VERIFIED GameClass::StrRegularToIndex @ 0x3ebd48..0x3ebdd8; emu_text op 9
int32_t StrRegularToIndex(const std::string &word, int32_t type) {
    const int32_t n = Len(word) - RegularNameLen(type);
    // n == -1 (an empty word with type -1): the original's ATOI reads the uninitialised 0-byte
    // _MALLOC block; the harness never draws it (no caller passes it).
    return Atoi(n >= 0 ? Sub(word, RegularNameLen(type), n) : std::string());
}

// PARITY: VERIFIED GameClass::StrGetRegularName @ 0x3ebdd8..0x3ebf9c (the jump table at 0x319a1c);
// emu_text op 10
CStr StrGetRegularName(TextHost &h, int32_t type, int32_t index) {
    switch (type) {
    case 0: return Dec(h.GetVariable(2, index));  // GetReferenceVariable(0, 2, n) on GameClass+0x350d0
    case 1: return h.MemberName(static_cast<int64_t>(index));
    case 2: return h.MemberName(static_cast<int64_t>(h.PartySlotWord(index)));
    case 3:
        // n >= 0x280 (unsigned): the inlined GetItemData's error, _sprintf("GetItemData Err!  IndexOver :
        // %d", n) at 0x3ebf98, after which the original runs on into CalcStrLineCount (undefined). No data
        // string has an <ite> tag; the harness draws n < 0x280.
        if (static_cast<uint32_t>(index) >= 0x280u) return CStr();
        return h.ItemName(static_cast<uint32_t>(index));
    case 4: return h.JobName(index);
    case 5: return h.CommandName(index);
    case 6: return h.PassiveName(index);
    case 7: return h.MagicName(index);
    case 8: return Dec(h.BscGetValue(3, index));
    case 9: return Dec(h.BscGetValue(6, index));
    case 10: return Dec(h.UserValue(index));
    case 11: return h.UserMessage(index);
    default: return std::string();  // _STRDUP_TMP("")
    }
}

// PARITY: VERIFIED GameClass::StrParseRegular @ 0x3eba9c..0x3ebb50; emu_text op 7
CStr StrParseRegular(TextHost &h, const std::string &word) {
    const int32_t type = StrRegularToType(word);
    const int32_t plen = RegularNameLen(type);
    const int32_t n = Len(word) - plen;
    // n == -1 only for an empty word (type -1, slot "\xff"): ATOI then reads the uninitialised block,
    // and StrGetRegularName(-1, any) is "" whatever it returns.
    const std::string num = n >= 0 ? Sub(word, plen, n) : std::string();
    return StrGetRegularName(h, type, Atoi(num));
}

// PARITY: VERIFIED GameClass::StrGetTagEnd @ 0x3ec460..0x3ec588 (the '<' / '>' depth from 1; the index of
// the closing '>', else strlen; clamped to [start, strlen]); emu_text op 6
int32_t StrGetTagEnd(const std::string &str, int32_t start) {
    const int32_t len = Len(str);
    int32_t at = start;
    if (len > start) {
        int32_t depth = 1;
        for (;;) {
            const char c = str[static_cast<size_t>(at)];
            if (c == '<') {
                ++depth;
                if (depth == 0) break;
            } else if (c == '>') {
                --depth;
                if (depth == 0) break;
            }
            ++at;
            if (len == at) break;
        }
    }
    return MathMin(MathMax(at, start), len);
}

// PARITY: VERIFIED GameClass::StrParseWords @ 0x3ec304..0x3ec460 (recursive on a '<' before the tag's end);
// emu_text op 5
CStr StrParseWords(TextHost &h, const std::string &str, int32_t start) {
    const int32_t lt = FindFrom(str, start, '<');
    const int32_t end = StrGetTagEnd(str, start);
    std::string word;
    if (lt >= 0 && lt < end) {
        const CStr inner = StrParseWords(h, str, lt + 1);
        word = *Cat(Sub(str, start, static_cast<int64_t>(lt) - start), inner);
    } else {
        const int32_t gt = FindFrom(str, start, '>');
        // gt == -1 (no '>' after the tag): the original copies (size_t)(-1 - start + 1) bytes and faults
        // (start >= 1 from every caller); no data string has an unclosed tag. The rest of the string here.
        word = Sub(str, start, gt < 0 ? static_cast<int64_t>(Len(str)) - start : static_cast<int64_t>(gt) - start);
    }
    return StrParseRegular(h, word);
}

// PARITY: VERIFIED GameClass::StrParseMessageOneLine @ 0x3e79a8..0x3e7b1c (the whole string, tags
// substituted); emu_text op 1
std::string StrParseMessageOneLine(TextHost &h, const std::string &str) {
    return ParseSpan(h, str, 0, Len(str));
}

// PARITY: VERIFIED GameClass::StrParseLine @ 0x3ec588..0x3ec754 (from `start` to the next "\n" or the end);
// emu_text op 4
std::string StrParseLine(TextHost &h, const std::string &str, int32_t start) {
    int32_t end = FindFrom(str, start, '\n');
    if (end == -1) end = Len(str);
    return ParseSpan(h, str, start, end);
}

// PARITY: VERIFIED GameClass::StrGetLineCount(char const *, int) @ 0x3ec08c..0x3ec10c (1 when a step
// reaches the end: a string ending in "\n" counts 1); emu_text op 12
int32_t StrGetLineCount(const std::string &str, int32_t start) {
    const int32_t len = Len(str);
    int32_t count = 0, pos = start;
    for (;;) {
        if (pos >= len) return 1;
        const int32_t nl = FindFrom(str, pos, '\n');
        ++count;
        if (nl == -1) return count;  // adds w20, w8, #1 carries only for -1
        pos = nl + 1;
    }
}

// PARITY: VERIFIED GameClass::StrGetLineCount(char const *) @ 0x3ec00c..0x3ec08c; emu_text op 11
int32_t StrGetLineCount(const std::string &str) {
    return StrGetLineCount(str, 0);
}

// PARITY: VERIFIED GameClass::StrGetLineBreak @ 0x3ec10c..0x3ec1d0 (the first character of `set`, in set
// order, found from `start`; else strlen); emu_text op 13
int32_t StrGetLineBreak(const std::string &str, int32_t start, const std::string &set) {
    if (Len(set) < 1) return Len(str);
    for (int64_t k = 0;;) {
        const int32_t at = FindFrom(str, start, set[static_cast<size_t>(k)]);
        if (at != -1) return at;
        ++k;
        if (k >= static_cast<int64_t>(Len(set))) break;
    }
    return Len(str);
}

// PARITY: VERIFIED GameClass::StrParseMessage(char const *, int, char const **) @ 0x3ec1dc..0x3ec304;
// emu_text op 2
void StrParseMessage(TextHost &h, const std::string &str, int32_t start, std::vector<std::string> *out) {
    const int32_t count = StrGetLineCount(str, start);  // (inlined at 0x3ec21c..0x3ec268)
    int32_t pos = start;
    for (uint64_t k = static_cast<uint32_t>(count); k != 0; --k) {
        out->push_back(StrParseLine(h, str, pos));
        int32_t nl = FindFrom(str, pos, '\n');  // strstr(str + pos, "\n")
        if (nl == -1) nl = Len(str);
        pos = nl + 1;
    }
}

// PARITY: VERIFIED GameClass::StrParseMessage(char const *, char const **) @ 0x3ec1d0..0x3ec1dc; emu_text op 3
void StrParseMessage(TextHost &h, const std::string &str, std::vector<std::string> *out) {
    StrParseMessage(h, str, 0, out);
}

// PARITY: VERIFIED GameClass::GetSystemMessage @ 0x3e0f00..0x3e0f14 ([GameClass+0x4de00][n]); emu_text op 15
std::string GetSystemMessage(TextHost &h, const std::string &raw) {
    return StrParseMessageOneLine(h, raw);
}

// PARITY: VERIFIED FieldClass::GetMessageData(int) @ 0x3bddbc..0x3bddd8 ([FieldClass+0x380][n]); emu_text op 16
std::string GetMessageData(TextHost &h, const std::string &raw) {
    return StrParseMessageOneLine(h, raw);
}

// PARITY: VERIFIED FieldClass::GetMessageData(int, int) @ 0x3bddd8..0x3bde04; emu_text op 17
std::string GetMessageData(TextHost &h, int32_t sys, const std::string &field_raw, const std::string &system_raw) {
    if (sys != 0) return GetSystemMessage(h, system_raw);
    return StrParseMessageOneLine(h, field_raw);
}

// PARITY: VERIFIED FieldClass::GetMessageNameData @ 0x3bde04..0x3bde30 ([FieldClass+0x388][n]); emu_text op 18
std::string GetMessageNameData(TextHost &h, int32_t sys, const std::string &raw) {
    if (sys != 0) return std::string();  // _STRDUP("")
    return StrParseMessageOneLine(h, raw);
}

}  // namespace ffd::game::text
