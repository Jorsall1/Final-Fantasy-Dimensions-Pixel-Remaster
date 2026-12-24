// lang.cpp -- see lang.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: ENHANCEMENT the languages of the port's own texts

#include "game/lang.h"

#include <cstdio>
#include <map>
#include <set>

#include "render/bitmap_font.h"
#include "render/lang_font.h"

namespace ffd::game::lang {

namespace {

using fs::Language;
using Table = std::map<std::string_view, const char *, std::less<>>;
struct Line {
    int line;
    const char *text;
};

const Table kJa = {
#include "game/lang_ja.inc"
};
constexpr Line kJaHelp[] = {
#include "game/lang_ja_help.inc"
};
const Table kFr = {
#include "game/lang_fr.inc"
};
constexpr Line kFrHelp[] = {
#include "game/lang_fr_help.inc"
};
const Table kEs = {
#include "game/lang_es.inc"
};
constexpr Line kEsHelp[] = {
#include "game/lang_es_help.inc"
};
const Table kZhs = {
#include "game/lang_zhs.inc"
};
constexpr Line kZhsHelp[] = {
#include "game/lang_zhs_help.inc"
};
const Table kZht = {
#include "game/lang_zht.inc"
};
constexpr Line kZhtHelp[] = {
#include "game/lang_zht_help.inc"
};
const Table kKo = {
#include "game/lang_ko.inc"
};
constexpr Line kKoHelp[] = {
#include "game/lang_ko_help.inc"
};

Language g_now = Language::English;

const Table *TableOf(Language l) {
    switch (l) {
        case Language::Japanese: return &kJa;
        case Language::French: return &kFr;
        case Language::Spanish: return &kEs;
        case Language::ChineseS: return &kZhs;
        case Language::ChineseT: return &kZht;
        case Language::Korean: return &kKo;
        case Language::English: default: return nullptr;
    }
}

// PARITY: ENHANCEMENT one UTF-8 character at `i` (moves past it)
std::string_view Next(std::string_view s, size_t &i) {
    const size_t at = i++;
    while (i < s.size() && (static_cast<unsigned char>(s[i]) & 0xc0) == 0x80) ++i;
    return s.substr(at, i - at);
}
// PARITY: ENHANCEMENT line-breaking marks
bool In(std::string_view set, std::string_view c) {
    for (size_t i = 0; i < set.size();)
        if (Next(set, i) == c) return true;
    return false;
}

}  // namespace

// PARITY: ENHANCEMENT the languages offered
const std::vector<Offered> &List() {
    static const std::vector<Offered> kList = {{Language::English, "english", "English"},
                                               {Language::Japanese, "japanese", "日本語"},
                                               {Language::French, "french", "Français"},
                                               {Language::Spanish, "spanish", "Español"},
                                               {Language::ChineseS, "simplified_chinese", "简体中文"},
                                               {Language::ChineseT, "traditional_chinese", "繁體中文"},
                                               {Language::Korean, "korean", "한국어"}};
    return kList;
}
// PARITY: ENHANCEMENT config.ini's word
Language FromKey(const std::string &key) {
    for (const Offered &o : List())
        if (key == o.key) return o.id;
    return Language::English;
}
// PARITY: ENHANCEMENT config.ini's word
const char *KeyOf(Language l) {
    for (const Offered &o : List())
        if (l == o.id) return o.key;
    return "english";
}

// PARITY: ENHANCEMENT the language in use
void Use(Language l) {
    g_now = l;
    render::langfont::SetLanguage(static_cast<int>(l));
}
// PARITY: ENHANCEMENT accessor
Language Current() { return g_now; }

// PARITY: ENHANCEMENT the port's own text
std::string Tr(std::string_view en) {
    if (en.empty() || English()) return std::string(en);
    const Table *t = TableOf(g_now);
    if (!t) return std::string(en);
    if (const auto it = t->find(en); it != t->end()) return it->second;
    static std::set<std::string, std::less<>> said;
    if (said.emplace(en).second) std::printf("text check: no translation of '%.*s'\n", static_cast<int>(en.size()), en.data());
    return std::string(en);
}
// PARITY: ENHANCEMENT the port's own text with values
std::string Tr(std::string_view en, std::initializer_list<std::string> args) {
    std::string s = Tr(en);
    size_t at = 0;
    for (const std::string &a : args) {
        at = s.find("{}", at);
        if (at == std::string::npos) break;
        s.replace(at, 2, a);
        at += a.size();
    }
    return s;
}

// PARITY: ENHANCEMENT the port's wrapping
bool BreakAnywhere() { return g_now == Language::Japanese || g_now == Language::ChineseS || g_now == Language::ChineseT; }

// PARITY: ENHANCEMENT the port's wrapping
std::vector<std::string> Wrap(std::string_view s, float w) {
    static constexpr std::string_view kNoStart = "、。，．・·：；！？」』）】〕〉》”’ー－…％ぁぃぅぇぉっゃゅょゎァィゥェォッャュョヮヵヶ／)],.!?:;%/";
    static constexpr std::string_view kNoEnd = "「『（【〔〈《＜“‘([";
    std::vector<std::string> out{""};
    std::vector<std::string_view> line;  // the open line's units: a character, or a run of ASCII letters (a word stays whole)
    const auto width = [](const std::string &t) { return static_cast<float>(render::BitmapFont::TextWidth(t, 2)); };
    const auto join = [&] {
        std::string t;
        for (const std::string_view u : line) t += u;
        return t;
    };
    for (size_t i = 0; i < s.size();) {
        if (s[i] == '\n') {
            out.back() = join(), out.emplace_back(), line.clear(), ++i;
            continue;
        }
        const size_t at = i;
        Next(s, i);
        const auto word = [&](size_t k) { return static_cast<unsigned char>(s[k]) > 0x20 && static_cast<unsigned char>(s[k]) < 0x80; };
        if (word(at))
            while (i < s.size() && word(i)) ++i;
        const std::string_view unit = s.substr(at, i - at);
        if (!line.empty() && width(join() + std::string(unit)) > w) {
            std::vector<std::string_view> down;
            size_t keep = line.size();
            std::string_view first = unit;
            // (the character before goes down with a mark that may not begin a line, and with one that may not end one)
            while (keep > 1 && line.size() - keep < 3 && (In(kNoStart, first) || In(kNoEnd, line[keep - 1]))) first = line[--keep];
            down.assign(line.begin() + static_cast<std::ptrdiff_t>(keep), line.end());
            line.resize(keep);
            out.back() = join(), out.emplace_back();
            line = down;
            if (line.empty() && unit == " ") continue;
        }
        line.push_back(unit);
    }
    out.back() = join();
    return out;
}

// PARITY: ENHANCEMENT French's longer label
std::string Level(std::string_view label, std::string_view value) { return std::string(label.substr(0, label.find(' '))) + std::string(value); }

// PARITY: ENHANCEMENT the port's wrapping
std::string Glue(std::string_view s) {
    std::string out;
    if (g_now != Language::French) return std::string(s);
    static constexpr std::string_view kSpace = "\u00a0", kOpen = "«", kClose = "»";
    for (size_t i = 0; i < s.size(); ++i) {
        const std::string_view next = s.substr(i + 1);
        const bool mark = !next.empty() && (std::string_view("?!:;").find(next[0]) != std::string_view::npos || next.substr(0, 2) == kClose);
        const bool open = i >= 2 && s.substr(i - 2, 2) == kOpen;
        if (s[i] == ' ' && i > 0 && (mark || open)) out += kSpace;
        else out += s[i];
    }
    return out;
}

// PARITY: ENHANCEMENT the help lines of the touch screen
const char *HelpLine(int line) {
    const auto in = [line](const auto &lines) -> const char * {
        for (const Line &l : lines)
            if (l.line == line) return l.text;
        return nullptr;
    };
    switch (g_now) {
        case Language::Japanese: return in(kJaHelp);
        case Language::French: return in(kFrHelp);
        case Language::Spanish: return in(kEsHelp);
        case Language::ChineseS: return in(kZhsHelp);
        case Language::ChineseT: return in(kZhtHelp);
        case Language::Korean: return in(kKoHelp);
        case Language::English: default: return nullptr;
    }
}

}  // namespace ffd::game::lang
