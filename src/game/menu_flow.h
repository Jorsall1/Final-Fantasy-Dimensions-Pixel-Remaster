// menu_flow.h -- MenuClass's formation page, the name input, the menu's end and the small helpers around the pages
// (Milestone 112; the entry and the dispatch: game/menu_class.h).
//
// Verified 1:1 against libjniproxy.so under unicorn (tools/parity/emu_flow.py, tools/parity/flow_cases.cpp):
//   MenuClass::FormationFunc()                   @ 0x400c74..0x4013d0
//   MenuClass::NameInputFunc()                   @ 0x401c50..0x401dec
//   MenuClass::MenuEnd()                         @ 0x3f79f8..0x3f7b80
//   MenuClass::InitMenuItemCtrlSelectParam(int) / UpdateMenuItemCtrl(int) / GetMenuItemCtrl(int)
//                                                @ 0x3f8b5c..0x3f8d10 / 0x3f8d10 / 0x3f7c68..0x3f7c84
//   MenuClass::ReadMenuImage_All(int *, int, bool) / ReadMenuImage(int, int, bool, int, bool, bool)
//                                                @ 0x3f8f74..0x3f907c / 0x3f92f8..0x3f93f8
//   MenuClass::ReadMenuImage2(MEMBER_STATUS *, int, int, bool) / ReadPartyEditImage() / ReleaseMenuImage(int)
//                                                @ 0x3fa200..0x3fa280 / 0x411568..0x411624 / 0x3f7c00..0x3f7c60
//   MenuClass::set_windowListData(int *, int) / set_jobStatusList(MEMBER_STATUS *, int) / set_equipAbility(MEMBER_STATUS *)
//                                                @ 0x3f8ac0..0x3f8b5c / 0x4028b4..0x40290c / 0x403018
//   MenuClass::IsSelect(int, bool)               @ 0x4026c4..0x402750
//   MenuClass::ScrollTo(int) / InitHelpInfo() / GetFreeSlotTop(MEMBER_STATUS *) / SetProcess(int, bool) / ChangeMode(int) /
//     SetNameInputSelectStr(int) / Set_MenuAnimation(int, int)
//                                                @ 0x4037e8 / 0x4053ac / 0x3f952c / 0x3f95fc / 0x3f7c60 / 0x3fa280 / 0x4110e4
//   MenuClass::GetFusionInfo(int, int)           @ 0x410ffc..0x411064
//   MenuClass::Draw_MenuAnimation(int, int, int, int) @ 0x409c00..0x409c30
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <string>

#include "game/menu_class.h"

namespace ffd::game::menucls {

void FormationFunc(Ctx &c);
bool NameInputFunc(Ctx &c);  // true: the name is taken (the page closes the menu)
void MenuEnd(Ctx &c);

void InitMenuItemCtrlSelectParam(Ctx &c, int32_t k);
void UpdateMenuItemCtrl(Ctx &c, int32_t k);
int32_t GetMenuItemCtrl(const Ctx &c, int32_t k);  // the MenuWidget's id, 0 NULL

// The members' models: animator i, texture slot i + 11.
void ReadMenuImageAll(Ctx &c, const int32_t *list, int32_t n, bool flag);
void ReadMenuImage(Ctx &c, int32_t member, int32_t i, bool party, int32_t save, bool a, bool b);
void ReadMenuImage2(Ctx &c, int32_t member, int32_t texture, int32_t i);
void ReadPartyEditImage(Ctx &c);
void ReleaseMenuImage(Ctx &c, int32_t i);
// ReadPlayerJobModel's member argument for a save slot's record (ReadMenuImage with party off).
constexpr int32_t kSaveMemberBase = 0x10000;

std::array<int32_t, 4> WindowListData(Ctx &c, int32_t record);  // a layout record's x, y, w, h
void SetJobStatusList(Ctx &c, const uint8_t *member, int32_t which);  // 0: +0x308, else +0x33c
uint32_t EquipAbilityBits(const uint8_t *member);
bool IsSelect(Ctx &c, int32_t command, bool now);  // 1..10 the top page's commands
void ScrollTo(Ctx &c, int32_t row);
void InitHelpInfo(Ctx &c);
int32_t GetFreeSlotTop(const uint8_t *member);
void SetProcess(Ctx &c, int32_t sub, bool a);
void ChangeMode(Ctx &c, int32_t page);
bool SetNameInputSelectStr(int32_t n);
void SetMenuAnimation(Ctx &c, int32_t i, int32_t anime);
// A fusion's part: kind 1 a command, 2 a spell, else "". `name(kind, id)`: its record's name.
std::string GetFusionInfo(int32_t kind, int32_t id, const std::function<std::string(int32_t, int32_t)> &name);
// The animator's place (+0x48 / +0x4c); GameClass::DrawAnime draws it there.
std::array<float, 2> MenuAnimationPlace(int32_t x, int32_t y);

extern bool g_flow_canary;  // tools/parity: the formation's swap keeps each place's row

}  // namespace ffd::game::menucls
