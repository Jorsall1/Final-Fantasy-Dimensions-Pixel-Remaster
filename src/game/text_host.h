// text_host.h -- the live game's TextHost (game/text_parse.h): the sources the message tags read, on the
// port's data. The field and the battle fill the callbacks they own (the event variables, the member
// names, the party table, BSC_GetValue); the name tables come from system_message.dat (the tables the
// original's LoadMessageData points the GameClass name slots at: 5 commands, 6 items, 7 jobs, 8 magic,
// 9 passives, {name, description} pairs).
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <functional>
#include <string>

#include "game/text_parse.h"

namespace ffd::game {

class GameCore;

struct LiveTextHost : text::TextHost {
    const GameCore *game = nullptr;
    std::function<int32_t(int32_t, int32_t)> variable;  // FieldClass::GetVariable
    std::function<int32_t(int32_t, int32_t)> bsc;       // BattleClass::BSC_GetValue
    std::function<std::string(int32_t)> member_name;    // the MEMBER_STATUS +0 name of roster index n
    std::function<int32_t(int32_t)> party_slot;         // the current party's slot n
    std::function<int32_t(int32_t)> user_value;         // GameClass+0x4df80 (SetUserValue), in the menus and dialogs
    std::function<text::CStr(int32_t)> user_message;    // GameClass+0x4dfc0 (SetUserMessage)

    int32_t GetVariable(int32_t type, int32_t index) override;
    int32_t BscGetValue(int32_t type, int32_t index) override;
    text::CStr MemberName(int64_t index) override;
    int32_t PartySlotWord(int32_t index) override;
    text::CStr ItemName(uint32_t index) override;
    text::CStr JobName(int32_t index) override;
    text::CStr CommandName(int32_t index) override;
    text::CStr PassiveName(int32_t index) override;
    text::CStr MagicName(int32_t index) override;
    int32_t UserValue(int32_t index) override;
    text::CStr UserMessage(int32_t index) override;

private:
    text::CStr Pair(size_t table, int32_t index) const;
};

}  // namespace ffd::game
