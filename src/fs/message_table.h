// message_table.h -- the engine's localized string tables (main.obb
// system_message.dat, msg<N>.dat).
//
// system_message.dat layout (verified against v1.2.0):
//   u32le table_count, u32le offsets[table_count]   absolute, ascending
//   table t spans [offsets[t], offsets[t+1]) (last table runs to EOF):
//     u16be message_count
//     message_count * kLanguages records, message-major:
//       u16be length, char utf8[length], '\0'
// Record m * kLanguages + lang is message m in language `lang`. Language
// order: 0 Japanese, 1 English, 2 French, 3 Simplified Chinese,
// 4 Traditional Chinese, 5 Korean (from the records themselves, e.g. table 0
// message 375 = "New Game" in slot 1). res/raw/language.dat holds the
// device language index (0x01 = English in the Google Play dump).
//
// Known table-0 ids used by the title scene: kMsgTouchToStart and the three
// title menu entries; see game/game_main.cpp.
//
// This software may be modified and distributed under the terms of the MIT license.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace ffd::fs {

constexpr int kLanguages = 6;

enum class Language : uint8_t { Japanese = 0, English = 1, French = 2, ChineseS = 3, ChineseT = 4, Korean = 5 };

// Table 0 message ids (system_message.dat).
constexpr int kMsgTouchToStart = 38;
constexpr int kMsgNewGame = 375;
constexpr int kMsgLoadGame = 376;
constexpr int kMsgResume = 377;
constexpr int kMsgResumeAsk = 58;  // "Quicksave data will be deleted upon resuming. Resume game?"

// PHASE2.md T6 (user): nothing is deleted when a quick save is resumed, so the page asks only the question: the text's last line
// (Japanese, Chinese, Korean), else what follows its first sentence. FFD_RESUME_CANARY (tests): the whole text.
std::string_view ResumeQuestion(std::string_view text);

class MessageTables {
public:
    // Parse a whole system_message.dat. Tables that are empty or malformed
    // are kept as empty tables (the file has two zero-length tail tables).
    bool Parse(const std::vector<uint8_t> &data, std::string *error);

    size_t table_count() const { return tables_.size(); }
    size_t message_count(size_t table) const;

    // UTF-8 text, or an empty view if out of range.
    std::string_view Get(size_t table, int message, Language lang) const;
    // Tables 5..9 store {name, description} per language (12 records per
    // message): table 6 = items (GameClass::GetItemName), 9 = magic.
    std::string_view GetPair(size_t table, int message, Language lang, int field) const;
    // A text of a table with `fields` texts an entry (table 11: the scenarios' {chapter, title, subtitle}).
    std::string_view GetField(size_t table, int message, Language lang, int fields, int field) const;

private:
    struct Table {
        std::vector<std::string> records;  // message-major, kLanguages per message
    };
    std::vector<Table> tables_;
};

// res/raw/language.dat: one byte, the language index. Out-of-range or empty
// input yields English, the language the Play dump ships with.
Language LanguageFromDat(const std::vector<uint8_t> &data);

}  // namespace ffd::fs
