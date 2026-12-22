// text_probe.cpp -- every text of the game that holds a message tag, through the live hosts (PHASE2.md P8; tools/parity/emu_texts.py runs
// the original's StrParseMessageOneLine on the same strings with the same values and compares).
//
// PARITY-FILE: ENHANCEMENT test driver (FFD_TEXT_PROBE=<file> with FFD_BTL_SWEEP): it runs in a battle after its first step, writes the
// battle's words the tags read and puts them back.
//
// The file, one line each, texts in hex:
//   W <kind> <index> <text | number>   what a tag's source holds from here on (the last one counts): cha par ite job abc abp mag (names;
//                                      par: the roster index), tmp blv bsv usv (numbers), usm
//   T <place> <table> <id> <field> <stored> <shown>
//       place: field (messages, sentences, the field's system messages), battle (LiveBtlHooks), menu (the menus' and dialogs' host)
//       table: 0 system messages, 3 battle messages, 100 + n = msg<n>.dat; field 1 = the speaker
//
// This software may be modified and distributed under the terms of the MIT license.

#include "game/member_ability.h"
#include "game/battle_core.h"
#include "game/field_scene.h"
#include "game/game_core.h"
#include "game/text_host.h"

#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

namespace ffd::game {

namespace {

std::string Hex(std::string_view s) {
    static constexpr char kDigit[] = "0123456789abcdef";
    std::string out = "-";
    for (const char c : s) {
        const auto b = static_cast<unsigned char>(c);
        out += kDigit[b >> 4], out += kDigit[b & 15];
    }
    return out;
}

}  // namespace

void FieldScene::TextProbe(GameCore &game, const char *path) {
    std::FILE *f = std::fopen(path, "w");
    if (!f) return;
    const GameAssets &a = game.assets();
    const fs::Language lang = a.language;
    btl::Battle &bt = *battle_.ProbeImage();
    LiveTextHost menu = battle_.TextHost(&game, &bt);  // (the menus' hosts: game/menu_view_live.cpp, field_menu_pages.cpp, save_screen.cpp)
    menu.user_value = [](int32_t i) { return i * 5 + 3; };
    menu.user_message = [](int32_t i) { return text::CStr("Story " + std::to_string(i)); };
    const auto number = [&](const char *k, int i, int32_t v) { std::fprintf(f, "W %s %d %d\n", k, i, v); };
    const auto word = [&](const char *k, int i, const text::CStr &s) { std::fprintf(f, "W %s %d %s\n", k, i, Hex(s.value_or("")).c_str()); };
    const auto line = [&](const char *place, int table, int id, int field, std::string_view raw, const std::string &shown) {
        std::fprintf(f, "T %s %d %d %d %s %s\n", place, table, id, field, Hex(raw).c_str(), Hex(shown).c_str());
    };
    for (int i = 0; i < 0x280; ++i) word("ite", i, menu.ItemName(static_cast<uint32_t>(i)));
    for (int i = 0; i < 0x14; ++i) word("job", i, menu.JobName(i));
    for (int i = 0; i < 64; ++i) word("abc", i, menu.CommandName(i)), word("abp", i, menu.PassiveName(i)), word("mag", i, menu.MagicName(i));
    for (int i = 0; i < 16; ++i) number("usv", i, menu.UserValue(i));
    for (int i = 0; i < 8; ++i) word("usm", i, menu.UserMessage(i));
    for (int i = 0; i < party::kSlots; ++i) number("par", i, menu.PartySlotWord(i));
    for (int i = 0; i < 16; ++i) number("tmp", i, menu.GetVariable(2, i));
    for (int i = 0; i < 4; ++i) number("bsv", i, menu.BscGetValue(6, i));
    const auto has = [](std::string_view s) { return s.find('<') != std::string_view::npos; };

    // The names: the default ones, typed ones, the longest the record holds (0x2f bytes).
    const int32_t word87cc = ability::S32(&bt.b[0x87cc]), w10 = ability::S32(&bt.b[0x7e10]), w14 = ability::S32(&bt.b[0x7e14]);
    for (int names = 0; names < 3; ++names) {
        for (int m = 0; m < ability::kRosterSize; ++m) {
            std::string n;
            if (names == 1) n = "Typed " + std::string(1, static_cast<char>('A' + m));
            if (names == 2) n = std::string(1, static_cast<char>('a' + m)) + std::string(0x2e, 'W');
            events_vm_.SetMemberName(m, n);
            word("cha", m, menu.MemberName(m));
        }
        // <blv0> = the member who levelled (BattleScaduleWin's +0x87cc), <bsv4> / <bsv5> = the stolen item and gil.
        for (int m = 0; m < ability::kRosterSize; ++m) {
            ability::W32Le(&bt.b[0x87cc], static_cast<uint32_t>(m));
            ability::W32Le(&bt.b[0x7e14], static_cast<uint32_t>(m + 1));
            ability::W32Le(&bt.b[0x7e10], static_cast<uint32_t>(100 * m + 7));
            number("blv", 0, menu.BscGetValue(3, 0)), number("bsv", 4, menu.BscGetValue(6, 4)), number("bsv", 5, menu.BscGetValue(6, 5));
            for (const auto &[table, id] : {std::pair<int, int>{0, 0x103}, {0, 0x105}, {3, 41}, {3, 42}})
                line("battle", table, id, 0, a.messages.Get(static_cast<size_t>(table), id, lang), battle_.ProbeText(table, id));
        }
        for (const int table : {0, 3})
            for (int id = 0; id < static_cast<int>(a.messages.message_count(static_cast<size_t>(table))); ++id) {
                const std::string_view raw = a.messages.Get(static_cast<size_t>(table), id, lang);
                if (!has(raw)) continue;
                // (The user values are the menus' and dialogs', BSC_GetValue the battle's: such a text is asked for there only.)
                const bool user = raw.find("<us") != std::string_view::npos, fight = raw.find("<blv") != std::string_view::npos;
                if (!user) line("battle", table, id, 0, raw, battle_.ProbeText(table, id));
                if (table == 0 && !user && !fight) line("field", 0, id, 0, raw, ExpandTokens(raw));
                if (table == 0 && !fight) line("menu", 0, id, 0, raw, text::GetSystemMessage(menu, std::string(raw)));
            }
        for (int c = 0; c < 16; ++c) {
            std::vector<uint8_t> bytes;
            fs::ScriptMessages m;
            std::string why;
            if (!a.obb->Read("msg" + std::to_string(c) + ".dat", &bytes) || !m.Parse(bytes, &why)) continue;
            for (int id = 0; id < static_cast<int>(m.size()); ++id)
                for (int k = 0; k < 2; ++k)
                    if (const std::string_view raw = k ? m.Speaker(id, lang) : m.Text(id, lang); has(raw))
                        line("field", 100 + c, id, k, raw, ExpandTokens(raw));
        }
    }
    for (int m = 0; m < ability::kRosterSize; ++m) events_vm_.SetMemberName(m, {});
    ability::W32Le(&bt.b[0x87cc], static_cast<uint32_t>(word87cc)), ability::W32Le(&bt.b[0x7e10], static_cast<uint32_t>(w10)), ability::W32Le(&bt.b[0x7e14], static_cast<uint32_t>(w14));
    std::fclose(f);
    std::printf("text probe: written, language %d\n", static_cast<int>(lang));
}

}  // namespace ffd::game
