// lang.h -- the port's own texts in the other languages (PHASE3.md, Milestone 221): the Settings, the controls page, the help lines the
// port replaces, notices. The original's texts come from the data (fs/message_table.h). English is the key and is given back unchanged.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: ENHANCEMENT the languages of the port's own texts

#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "fs/message_table.h"

namespace ffd::game::lang {

// The languages offered in Settings, in the user's order (PHASE3.md THE SETTING); each once its milestone is finished.
struct Offered {
    fs::Language id;
    const char *key;   // config.ini's word
    const char *name;  // in its own language
};
const std::vector<Offered> &List();
// config.ini's word -> the language; an unknown or not offered one: English.
fs::Language FromKey(const std::string &key);
const char *KeyOf(fs::Language l);

// The language the texts are drawn in from here on (the font too: render/lang_font.h). GameCore::SetLanguage calls it.
void Use(fs::Language l);
fs::Language Current();
inline bool English() { return Current() == fs::Language::English; }

inline bool French() { return Current() == fs::Language::French; }
inline bool Spanish() { return Current() == fs::Language::Spanish; }
// The column of the original's data a language is read from: its own; Spanish, which the original does not have: English's (GameAssets::language).
inline fs::Language Column(fs::Language l) { return l == fs::Language::Spanish ? fs::Language::English : l; }
// A text file of main.obb (system_message.dat, msg<n>.dat) with the Spanish texts in the English column (game/lang_es.cpp).
void ToSpanish(const std::string &file, std::vector<uint8_t> *bytes);
// A member's Spanish name where it differs from the English one, else nullptr.
const char *SpanishName(int member);
// A level's label and value as one word where French's "Niv. " has no room beside it: "Niv.99".
std::string Level(std::string_view label, std::string_view value);

// The port's text `en` in the current language. One without a translation: English, and "text check: no translation" (a test run fails on it).
std::string Tr(std::string_view en);
// The same with each "{}" replaced by the next argument.
std::string Tr(std::string_view en, std::initializer_list<std::string> args);

// The Android version's own rows (platform::PhoneRows), src/game/lang_android.cpp: in the current language, English too.
enum PhoneMsg { kShape, kFullScreen, kShapeHelp, kVsyncHelp,
                kTouchButtons, kTouchAuto, kTouchLayout, kTouchEdit, kTouchOpacity, kTouchVibration, kTouchButtonsHelp, kTouchLayoutHelp, kTouchOpacityHelp, kTouchVibrationHelp, kTouchDrag, kTouchSize, kTouchOp, kTouchReset, kTouchDone, kTouchDpad, kTouchHint, kPhoneMsgs };
std::string PhoneText(PhoneMsg id);
// ... and its lines of the Help pages (a controller only: no keyboard, no mouse); null = the PC's line stays.
const char *PhoneHelp(int line);

// Lines break between any two characters (Japanese, Chinese), not only at spaces.
bool BreakAnywhere();
// `s` in lines of at most `w` layout pixels at the menus' font size, for a BreakAnywhere language: no line begins with a closing mark or a
// small kana, none ends with an opening one.
std::vector<std::string> Wrap(std::string_view s, float w);

// `s` for the port's wrapping at spaces: in French the space before "?", "!", ":", ";", a closing quote and after an opening one is a no-break one
// (U+00A0), so no line begins with the mark. Any other language: as it is.
std::string Glue(std::string_view s);

// The game's help pages (message table 2) in the current language where a line speaks of the touch screen: the pad's / keyboard's way
// ("{talk}", "{menu}", ... = the buttons, game/pad_layout.cpp). nullptr: the data's own line. Not for English (pad::HelpPadLine).
const char *HelpLine(int line);

}  // namespace ffd::game::lang
