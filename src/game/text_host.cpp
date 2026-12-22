// text_host.cpp -- the live game's TextHost (see text_host.h).
//
// This software may be modified and distributed under the terms of the MIT license.
#include "game/text_host.h"

#include "game/game_core.h"

namespace ffd::game {

// PARITY: GLUE-ADAPTER FieldClass::GetVariable through the field's event system
int32_t LiveTextHost::GetVariable(int32_t type, int32_t index) {
    return variable ? variable(type, index) : 0;
}

// PARITY: GLUE-ADAPTER BSC_GetValue on the live battle; no field text has a <blvN> / <bsvN> tag (the shipped msg*.dat)
int32_t LiveTextHost::BscGetValue(int32_t type, int32_t index) {
    return bsc ? bsc(type, index) : 0;
}

// PARITY: GLUE-ADAPTER the roster name (the port keeps names outside the MEMBER_STATUS images)
text::CStr LiveTextHost::MemberName(int64_t index) {
    if (!member_name || index < 0 || index >= 24) return std::string();
    return member_name(static_cast<int32_t>(index));
}

// PARITY: GLUE-ADAPTER the current party table's slot
int32_t LiveTextHost::PartySlotWord(int32_t index) {
    return party_slot ? party_slot(index) : -1;
}

// PARITY: GLUE-ADAPTER the records' names (SettingMessageData, VERIFIED)
text::CStr LiveTextHost::Pair(size_t table, int32_t index) const {
    if (!game || index < 0) return std::string();
    return std::string(game->assets().PairName(table, index));
}

// PARITY: GLUE-ADAPTER name table lookups (items 6, jobs 7, commands 5, passives 9, magic 8)
text::CStr LiveTextHost::ItemName(uint32_t index) { return Pair(6, static_cast<int32_t>(index)); }
// PARITY: GLUE-ADAPTER name table lookup
text::CStr LiveTextHost::JobName(int32_t index) { return Pair(7, index); }
// PARITY: GLUE-ADAPTER name table lookup
text::CStr LiveTextHost::CommandName(int32_t index) { return Pair(5, index); }
// PARITY: GLUE-ADAPTER name table lookup
text::CStr LiveTextHost::PassiveName(int32_t index) { return Pair(9, index); }
// PARITY: GLUE-ADAPTER name table lookup
text::CStr LiveTextHost::MagicName(int32_t index) { return Pair(8, index); }

// PARITY: GLUE-ADAPTER GameClass+0x4df80: the menus and dialogs give theirs; no field or battle text has a <usvN> tag (the shipped msg*.dat)
int32_t LiveTextHost::UserValue(int32_t index) { return user_value ? user_value(index) : 0; }

// PARITY: GLUE-ADAPTER GameClass+0x4dfc0: as UserValue (<usmN>)
text::CStr LiveTextHost::UserMessage(int32_t index) { return user_message ? user_message(index) : text::CStr(); }

}  // namespace ffd::game
