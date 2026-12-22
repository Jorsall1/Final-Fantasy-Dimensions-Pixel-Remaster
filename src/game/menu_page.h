// menu_page.h -- MenuClass's small pages (Milestone 109): Config, Quick Save, Help, the memory edit's list and the
// shop's item detail, on the MenuClass image of game/menu_class.h.
//
// Verified 1:1 against libjniproxy.so under unicorn (tools/parity/emu_page.py):
//   MenuClass::ConfigFunc()                    @ 0x4013d0..0x401968
//   MenuClass::SuspendFunc()                   @ 0x401968..0x401b70
//   MenuClass::HelpFunc() / HelpFuncStart()    @ 0x401dec..0x401f10 / 0x4056a4..0x405744
//   MenuClass::HelpFuncColumn() / HelpFuncPage() / HelpFuncPageReturn() @ 0x405744 / 0x405928 / 0x405a58..0x405aa0
//   MenuClass::SetHelp() / (int, int, int, bool), SetHelpDialog() / (int, int, bool) @ 0x4053cc..0x4056a4
//   MenuClass::InitHelpReturn()                @ 0x3fa288..0x3fa30c
//   GameClass::GetHelpPageCount(int)           @ 0x3f3440..0x3f3470
//   MenuClass::CreateMemoryList() / UpdateMemoryParam() / InitMemoryEditInfo() / SetMemoryEditDialogConfirm() /
//     GetItemMemoryParam(int)                  @ 0x403a14 / 0x4038b0 / 0x403818 / 0x403828 / 0x403888
//   MenuClass::ShopItemDetailFunc(int) / IsItemDetailEnable(ITEM_DATA *) @ 0x406344..0x406520 / 0x403c30..0x403c5c
//   MenuClass::InitWidget(bool) / SetScroll(int, int, int, int) / SetScrollPotision(int) @ 0x406520 / 0x406650 / 0x411688
//   MenuClass::check_jobMaster / check_jobAllMaster / check_equipAbility / IsAbilityChangeEnable
//                                              @ 0x40290c / 0x402968 / 0x403024 / 0x40303c..0x40305c
//   GameClass::GetUserMemberString(int)        @ 0x3e7b88..0x3e7f7c (the texts of a member the pages show)
//   GameClass::LoadHelp() / GetHelpMessageColumn(int) / GetHelpMessageLine(int, int, int) @ 0x3dd9b4 / 0x3f34c0 / 0x3f34ec
//   GameClass::GetLvParam(int, int)            @ 0x3e35d0..0x3e3694
//
// MenuClass words: +0x888 the help's level (0 off, 1 the list, 2 a page), +0x88c the next one, +0x890 the list's row,
// +0x894 the page, +0x898 the menu page to go back to (-1: the help closes), +0x89c started on the list, +0x8a0 the
// list's first row.
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "game/menu_class.h"

namespace ffd::game::menucls {

// Menu::config's words.
enum ConfigWord : size_t {
    kCfgBgmVolume = 0,    // +0x1a138
    kCfgSeVolume = 1,     // +0x1a13c
    kCfgPad = 2,          // +0x1a140: the touch control (3 choices, items 0x1b4..)
    kCfgTunes = 3,        // +0x1a144: the tunes (items 0x1cf / 0x1d0: 1 = the old sound)
    kCfgScreen = 4,       // +0x1a148: the fixed screen (items 0x1cd / 0x1ce)
    kCfgBattleMode = 5,   // +0x1a14c: items 0x1b9 / 0x1ba
    kCfgBattleSpeed = 6,  // +0x1a150: 0..5 (items 0x1bd..)
    kCfgMessage = 7,      // +0x1a154: 0..5 (items 0x1c3..)
    kCfgCursor = 8,       // +0x1a158: items 0x1bb / 0x1bc
    kCfgMinimap = 9,      // +0x1a15c: items 0x1b7 (off) / 0x1b8 (on)
};

void ConfigFunc(Ctx &c);
void SuspendFunc(Ctx &c);

bool HelpFunc(Ctx &c);  // true: the help is over
bool HelpFuncColumn(Ctx &c);
bool HelpFuncPage(Ctx &c);
bool HelpFuncPageReturn(Ctx &c);
bool HelpFuncStart(Ctx &c);
void SetHelp(Ctx &c, int32_t column, int32_t page, int32_t back, bool list);
void SetHelp(Ctx &c);                                                // the list, back to Config (8)
void SetHelpDialog(Ctx &c, int32_t column, int32_t page, bool list);  // back: -1
void SetHelpDialog(Ctx &c);
void InitHelpReturn(Ctx &c);
int32_t GetHelpPageCount(const Ctx &c, int32_t column);
// GameClass+0x7bfd0: the help's rows (system_message.dat table 13: the first and the last line of table 2), as line
// numbers of that table; the last entry of a row is an empty line (-1).
using HelpText = std::vector<std::vector<int32_t>>;
HelpText LoadHelp(const std::vector<std::pair<int16_t, int16_t>> &rows, const std::function<bool(int32_t)> &empty);
int32_t GetHelpMessageColumn(const HelpText &t, int32_t column);  // its title's line, -2: no such row
int32_t GetHelpMessageLine(const HelpText &t, int32_t column, int32_t page, int32_t line);  // -2: past the end

void CreateMemoryList(Ctx &c);
void UpdateMemoryParam(Ctx &c);
void InitMemoryEditInfo(Ctx &c);
void SetMemoryEditDialogConfirm(Ctx &c);
int32_t GetItemMemoryParam(Ctx &c, int32_t item);

bool ShopItemDetailFunc(Ctx &c, int32_t item);
bool IsItemDetailEnable(const uint8_t *item);  // nullptr: false
void InitWidget(Ctx &c, bool state);
void SetScroll(Ctx &c, int32_t layout, int32_t row_h, int32_t columns, int32_t w);
void SetScrollPotision(Ctx &c, int32_t v);

bool CheckJobMaster(const uint8_t *member, int32_t job);  // nullptr: false
bool CheckJobAllMaster(Ctx &c, const uint8_t *member);
bool CheckEquipAbility(const Ctx &c, const uint8_t *member);
bool IsAbilityChangeEnable(const uint8_t *member);

// The level table's record (GameClass+0x213f8 + 9 * level): 0 HP, 1 MP (8.8 fixed point), 2 the stat, 3 the total EXP.
int32_t GetLvParam(const ability::GameState &g, int32_t level, int32_t kind);

// The member texts (GameClass::SetUserMember's member; the layout data name them by these numbers).
enum MemberText : int32_t {
    kTextName = 0, kTextJob = 1, kTextLevel = 2, kTextJobLevel = 3, kTextHp = 4, kTextMaxHp = 5, kTextMp = 6, kTextMaxMp = 7,
    kTextJobPoints = 8,       // the job's points so far / kTextJobNeeds: the next job level's / kTextJobToNext: what is missing
    kTextJobNeeds = 9,
    kTextJobPair = 13,        // "points / needed"
    kTextExp = 15, kTextExpToNext = 16, kTextJobOf20 = 17,
    kTextStat0 = 19,          // member +0x1f0 + 4 n: max HP, max MP, strength, agility, vitality, intelligence, mind
    kTextAttack = 26,         // the attack shown
    kTextStat8 = 27,          // member +0x210..+0x220
    kTextMasterPoints = 32, kTextJobLevelMax = 33, kTextJobToNext = 35,
};                            // 10..12, 14, 18, 34: the same for the job picked on the Job page (GameClass+0x4df80)
class MemberNames {
public:
    virtual ~MemberNames() = default;
    virtual std::string Name() = 0;                  // the member's
    virtual std::string JobName(int32_t job) = 0;
    virtual std::string System(int32_t message) = 0;  // GameClass::GetSystemMessage
};
// member: the MEMBER_STATUS bytes (nullptr: ""); picked_job: GameClass+0x4df80.
std::string GetUserMemberString(const ability::GameState &g, const uint8_t *member, int32_t picked_job, int32_t k,
                                MemberNames &names);

extern bool g_page_canary;  // tools/parity: the help's list wraps one row late; the page count rounds down

}  // namespace ffd::game::menucls
