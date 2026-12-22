// menu_class.h -- MenuClass (GameClass+0x34460): the menu's entry / per-tick dispatch, the item page, the status and
// shop dispatch, the field use of items and spells, and the GameClass HP / MP helpers they call (Milestone 83).
//
// Verified 1:1 against libjniproxy.so under unicorn (tools/parity/emu_menu.py, tools/parity/menu_cases.cpp):
//   MenuClass::MenuInit(int, bool)                @ 0x3f6df8..0x3f6f94
//   MenuClass::MenuFunc()                         @ 0x3fa684..0x3fa968
//   MenuClass::UpdateMode()                       @ 0x3fa968..0x3fa9d4
//   MenuClass::ItemFunc()                         @ 0x3fe0c0..0x3ff258
//   MenuClass::StatusFunc()                       @ 0x400b7c..0x400c74
//   MenuClass::ShopFunc()                         @ 0x401b70..0x401c50
//   MenuClass::UseItem(int)                       @ 0x403e0c..0x404038
//   MenuClass::ItemEffect(ITEM_DATA *, int, int)  @ 0x404038..0x4041e0
//   MenuClass::UseMagic(int, bool)                @ 0x4041e0..0x404b38
//   GameClass::AddHitPoint(int, int)              @ 0x3e3694..0x3e3710
//   GameClass::AddMagicPoint(int, int)            @ 0x3e375c..0x3e37d8
//   GameClass::AddMaxHitPoint(int, int)           @ 0x3e37d8..0x3e3880
//   GameClass::AddMaxMagicPoint(int, int)         @ 0x3e3880..0x3e3928
//   GameClass::SetPartyMemberJobStatus(int)       @ 0x3e6778..0x3e67b0
//   GameClass::GetPartyMemberIDList()             @ 0x3e33b4..0x3e33d0
//   BattleClass::CalcTargetDivDamage(int, int, int) @ 0x39e0e8..0x39e154
//   GameClass::GetItemData(int)                   @ 0x3e78a0..0x3e78f0
//   GameClass::GetMgcData(int)                    @ 0x3e27c8..0x3e27e4
// Milestone 84 (game/menu_shop.cpp): the shop.
//   MenuClass::ShopInitInternal(bool)             @ 0x3fa000..0x3fa200
//   MenuClass::GetItemSealPrice(ITEM_DATA *)      @ 0x4066d8..0x4066fc
//   MenuClass::IsShopProcessBuy() / IsShopProcessSeal() @ 0x4066fc..0x406720
//   MenuClass::UpdateShopMemberAnimeOfItem(int, int) @ 0x406720..0x406b64
//   MenuClass::UpdateShopMemberAnimeOfMagic(int)  @ 0x406b64..0x406c50
//   MenuClass::ShopFuncItemBuySelect()            @ 0x406c50..0x407118
//   MenuClass::ShopFuncItemBuyItem()              @ 0x407118..0x407320
//   MenuClass::ShopFuncItemBuyMagic()             @ 0x407320..0x407414
//   MenuClass::ShopFuncItemBuyComplete()          @ 0x407414..0x407478
//   MenuClass::ShopFuncItemSealSelect()           @ 0x407478..0x4077d8
//   MenuClass::ShopFuncItemSealItem()             @ 0x4077d8..0x4079a8
//   MenuClass::ShopFuncItemSealComplete()         @ 0x4079a8..0x407b94
//   MenuClass::SetDialogMessage(int)              @ 0x407b94..0x407bcc
//   MenuClass::ShopItemNum(int, int)              @ 0x407bcc..0x407ca8
//   GameClass::AddMoney(int)                      @ 0x3e3334..0x3e3390
//   GameClass::IsLearnMagicGlobal(int) / LearnMagicGlobal(int) @ 0x3ea8d4..0x3ea974
//   GameClass::GetListPageItemNum_01(int, int)    @ 0x3e2ac8..0x3e2ad4
//   GameClass::MakeList(int, int, bool)           @ 0x3e210c..0x3e2224
// Milestone 85 (game/menu_equip.cpp): the Equip / Magic pages.
//   MenuClass::EquipFunc()                        @ 0x3ffec8..0x400b7c
//   MenuClass::EquipTakeOffAll(int)               @ 0x402ddc..0x403018
//   MenuClass::IsEquipTakeOffAll(int)             @ 0x4035c4..0x403720
//   MenuClass::UnEquip(int, int)                  @ 0x404bdc..0x404c94
//   MenuClass::MakeSort(int, int, bool, int)      @ 0x40507c..0x4053ac
//   MenuClass::CalcAfterEquipStatus(int, int, int) @ 0x404e94..0x40507c
//   MenuClass::SetAfterEquipStatus(int)           @ 0x3f9610..0x3f96a8
//   MenuClass::MagicFunc()                        @ 0x3ff258..0x3ffec8
//   MenuClass::IsPotencialMagic(MEMBER_STATUS *, MGC_DATA *) @ 0x411624..0x411644
//   MenuClass::SelectMember(int, int)             @ 0x402b8c..0x402ddc
//   MenuClass::IsItemSelect(int)                  @ 0x403c5c..0x403d28
//   MenuClass::IsItemDelete(int, bool)            @ 0x403d28..0x403e0c
//   MenuClass::CalcItemListSelectCount()          @ 0x3f9548..0x3f95fc
//   GameClass::GetMemberNum()                     @ 0x3ea7d0..0x3ea880
//   GameClass::IsListSelect(int) / InitTempList() @ 0x3e2af4..0x3e2b20 / 0x3e1db4..0x3e1dc4
//   GameClass::GetNextMemberPos(int, int)         @ 0x3e708c..0x3e7270
// Milestone 86 (game/menu_setup.cpp): the page setup, the optimum equipment and the touch member strip.
//   MenuClass::InitMenuMode(int, bool, bool)      @ 0x3f6fa8..0x3f79f8
//   GameClass::CreateMemberMenuCommand(MEMBER_STATUS &) @ 0x3e51ac..0x3e5950
//   MenuClass::SetEquipStrong(MEMBER_STATUS *)    @ 0x3f96a8..0x3fa000
//   MenuClass::SetEquipStrongForAbility(MEMBER_STATUS *) @ 0x40305c..0x403140
//   MenuClass::MoveSlide()                        @ 0x403140..0x403328
//   MenuClass::CalcPlayerIconTapIndex()           @ 0x403328..0x403454
//   MenuClass::ChangeCurrentMember(int)           @ 0x403454..0x4035c4
// Milestone 87 (game/menu_job.cpp): the Job and Ability pages, the top menu.
//   MenuClass::MenuSelectFunc()                   @ 0x3fc4e8..0x3fcc5c
//   MenuClass::JobFunc()                          @ 0x3fcc5c..0x3fd5b8
//   MenuClass::AbilityFunc()                      @ 0x3fd5b8..0x3fe0c0
//   MenuClass::CreateJobList(MEMBER_STATUS *)     @ 0x3f907c..0x3f92f8
//   MenuClass::CreateSelectAbilityList(MEMBER_STATUS *) @ 0x3f93f8..0x3f952c
//   MenuClass::keep_jobStatus / back_jobStatus    @ 0x402750..0x4027a8 / 0x4027a8..0x4028b4
//   MenuClass::GetMemberJobLvMax(int)             @ 0x402a38..0x402b8c
//   GameClass::ChangeJob(MEMBER_STATUS &, int) / (.., int, bool) @ 0x3e0f74..0x3e0f90 / 0x3e394c..0x3e3a6c
//   GameClass::IsJobAllMaster(MEMBER_STATUS &)    @ 0x3e3a6c..0x3e3af8
//   GameClass::IsLearnJob(int)                    @ 0x3e3dcc..0x3e3e00
//   GameClass::SetMemberSlotAbility(MEMBER_STATUS &, int, int) @ 0x3e1528..0x3e1680
//
// MenuClass is kept as a byte image of the original object (Image, 0xc70 bytes: +0xc28..+0xc6f the world map page's words). Its pointer slots hold small ids
// instead of addresses (0 = NULL): +0x748 + 8 i (i < 24) the MtxAnmCtrl objects (ids 1..24), +0xc10 / +0xc18 / +0xc20
// the three MenuWidgets (ids 1..3). Fields (MenuClass+):
//   +0 open, +1 MenuInit's flag, +2 closing (MenuFunc's result), +4 / +8 the open phase (0 fade in, 1 run, 2 fade out)
//   and its ticks, +0xc / +0x10 / +0x14 the first / current / requested page (0 the top, 1 job, 2 ability, 3 item,
//   4 magic, 5 equip, 6 status, 7 formation, 8 config, 9 suspend, 10 close, 11 help, 13 shop, 15 name input, 16 world
//   map), +0x18 ticks on the page, +0x28 / +0x2c the item cursor / the swap source, +0x30 the target slot, +0x38 the
//   caster slot, +0x40 the page's sub mode, +0x44 the next sub mode (-1 none), +0x48 / +0x50 the "used up" notice
//   timer / item, +0x54 + 4 i the model slot, +0x2b4 target all, +0x2bc the item list tab (0 use, 1, 2 discard),
//   +0x2c4 the item targets all, (the shop: +0x20 the sell side, +0x24 the list cursor, +0x28 / +0x2c / +0x30 the
//   quantity / the item or spell / the total, +0x2dc + 4 i the members' equip preview (0 none, 1 same, 2 better,
//   3 worse, 4 worn), +0x2fc the members wearing it, +0x300 something to sell, +0x302 the preview shown, +0x33c +
//   4 k the preview stats (the member's +0x1f0 + 4 k, +0x358 its CalcViewAtc), +0xbfc the list's columns), +0x2c8 the bag's row count (even, >= 2), +0x2cc the old sort order, +0x303 a dialog
//   is up, +0x304, +0x3c8 the shop's timer, +0x3ec the status page, +0x5f0 the model mode, +0x808 + 4 i the model ids,
//   +0x868 / +0x86c / +0x870 + 4 k / +0x884 the memory edit (state, slots, values, total), +0xba4 / +0xba8 / +0xbb0 /
//   +0xbb4 / +0xbb8 the touch picks (0x4e20 + n: list entry n), +0xbcc, +0xbe4 the list scroll, +0xbe8 the row count,
//   +0xbf4 / +0xbf8 the row height / the view height.
//
// GameClass is the verified ability::GameState (party / roster images / bag / tables): GetItemData, GetMgcData,
// GetPartyMemberID / Data, AddItem and the HP / MP helpers run on it.
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <array>
#include <cstdint>
#include <initializer_list>
#include <string>

#include "game/member_ability.h"

namespace ffd::game::menucls {

constexpr size_t kMenuSize = 0xc70;
using Image = std::array<uint8_t, kMenuSize>;

// A MenuWidget object's words the item page reads ([MenuClass+0xc18]: +0x40 picked, +0x44 the picked button,
// +0x48 its index) and its GetItem(0)'s +0xb0 entry table / +0xe0 the selected entry (entries as ids, 0 NULL).
struct Widget {
    int32_t w40 = 0;
    int32_t w44 = 0;
    int32_t w48 = 0;
    int32_t w4c = 0;  // Milestone 112 (FormationFunc): the row a drag started on
};
struct WidgetItem {
    std::array<int32_t, 8> b0{};
    int32_t e0 = 0;
    // Milestone 87 (MenuSelectFunc): +0xac the entry count, +0xf a flag byte, +0xd8 the forced entry (an id, 0 NULL).
    int32_t ac = 0;
    uint8_t f = 0;
    int32_t d8 = 0;
    // Milestone 112: +0xd0 the dragged row, +0xc8 a flag byte, +0x50 (a pointer, as an id).
    int32_t d0 = -1;
    uint8_t c8 = 0;
    int32_t p50 = 0;
};
// A widget item entry's bytes MenuSelectFunc reads / writes (+0xf, +0xb4, +0xb8), by entry id (1..8 the first item's
// table, 9..16 the second's).
struct WidgetEntry {
    uint8_t f = 0;
    uint8_t b4 = 0;
    uint8_t b8 = 0;
    // Milestone 110 (DrawUseSelectChar): +0x14 the member can be picked, +0xb9 the whole party is the target.
    uint8_t b14 = 1;
    uint8_t b9 = 0;
    uint8_t bb = 0;  // Milestone 112 (InitMenuItemCtrlSelectParam): the row exists
};

struct Menu {
    Image m{};
    std::array<Widget, 4> widget{};  // by widget id (index 0 unused)
    WidgetItem item;                 // [[MenuClass+0xc18]]->GetItem(0)
    std::array<uint32_t, 25> anm88{};  // MtxAnmCtrl +0x88 (the frame, float bits) by id
    std::array<int32_t, 25> anm84{};   // MtxAnmCtrl +0x84 (the current anime id) by id
    uint8_t touch10 = 0;             // GetTouchInfo() +0x10 (a tap this tick)
    int32_t g21420 = 0;              // GameClass+0x21420 (the bag's sort order, 0..2)
    // Milestone 85: GameClass fields the Equip / Magic pages read.
    int32_t cmd_count = 0;                // GameClass+0x34430: the member's spell pages (CreateMemberMenuCommand)
    std::array<int32_t, 256> cmd_list{};  // [GameClass+0x34440]: their command ids (one word per command record)
    std::array<uint8_t, 256> cmd_flags{}; // [GameClass+0x34438]: per command record, 1 = a job / set ability's command
    int32_t g4deb0 = 0;                   // GameClass+0x4deb0 (bit 1: no member change on the Equip page)
    uint8_t g4def0 = 0;                   // GameClass+0x4def0 (GameClass::IsDialogExec)
    uint8_t g42d01 = 0;                   // GameClass+0x42d01 (IsItemSelect: items with +0x20 bit 1 unusable)
    // Milestone 86.
    uint8_t touch6 = 0;                   // GetTouchInfo() +6 (a finger is down)
    int32_t active_party_count = 5;       // g_ActivePartyCount @ 0x4649fc (data: 5)
    // Milestone 87.
    WidgetItem item1;                     // [[MenuClass+0xc10]]->GetItem(1) (GetItem(0) is `item`)
    std::array<WidgetEntry, 17> entry{};  // the items' entries by id
    uint8_t e3_mode = 0;                  // g_IsE3Mode
    // Milestone 90.
    uint8_t g4dee8 = 0;                   // [GameClass+0x4dee8] (the dialog's MenuWidget) is not NULL
    // Milestone 109 (game/menu_page.cpp): the Config page's widget items (ids 0x1b4..0x1d2) and the words it sets.
    std::array<int32_t, 10> config{};     // GameClass+0x1a138..+0x1a15c (config_word() names them)
    struct Choice {
        uint8_t on = 0;                   // the widget has the item
        uint8_t b12 = 0;                  // +0x12 (picked)
        int32_t w74 = 0;                  // +0x74 (its text colour)
        int32_t wa8 = 0;                  // +0xa8 (a slider's value)
    };
    std::array<Choice, 0x1d3 - 0x1b4> choice{};
    int32_t g104 = 0;                     // SoundCtrlClass's current tune (GameClass+0x104)
    int32_t help_columns = 0;             // GameClass+0x7bfd0
    std::array<int32_t, 16> help_lines{}; // [GameClass+0x7bfd8]
    // Milestone 112: the name input's default text ([+0x5d8]) and its MtxTextInputControl (the global 0x465280 set); the
    // Config page's buttons 0x1a7..0x1b2 ([+0xc20]: there, +0xb4 lit) and its active item (+8; -1 none).
    std::string name_default;
    bool text_input = false;
    struct ConfigButton {
        uint8_t on = 0;
        uint8_t b4 = 0;
    };
    std::array<ConfigButton, 0x1b3 - 0x1a7> config_button{};
    int32_t config_active = -1;
};

// The outside calls (emu_menu.py's log kinds).
enum Fn : int32_t {
    kReserveSoft = 2,          // GameClass::ReserveSoft(left, right)
    kKeyTrigger = 3,           // GameClass::KeyTrigger(mask)
    kKeyRepeat = 4,            // GameClass::KeyRepeat(mask)
    kReserveSE = 6,            // SoundCtrlClass::ReserveSE(n)
    kReserveSE2 = 7,           // SoundCtrlClass::ReserveSE2(n)
    kGetDialogResult = 8,
    kSetRemainDialog = 9,      // GameClass::SetRemainDialog(on)
    kRand = 10,                // GameClass::Rand(n)
    kResetWidget = 11,         // MenuClass::ResetWidget(a, b)
    kInitMenuMode = 12,        // MenuClass::InitMenuMode(page, a, b)
    kMoveWidget = 13,
    kWidgetUpdate = 14,        // MenuWidget::Update(widget id)
    kMenuSelectFunc = 15,      // the pages' functions not ported (bit 0 of the result: close)
    kJobFunc = 16,
    kAbilityFunc = 17,
    kMagicFunc = 18,
    kEquipFunc = 19,
    kFormationFunc = 20,
    kConfigFunc = 21,
    kSuspendFunc = 22,
    kHelpFunc = 23,
    kNameInputFunc = 24,
    kExecWorldMap = 25,
    kAnmExec = 26,             // MtxAnmCtrl::Exec(anm id) (after +0x88 = the page ticks)
    kSelectMember = 27,        // MenuClass::SelectMember(a, b)
    kShopBuySelect = 28,       // MenuClass::ShopFuncItemBuySelect (the result is returned)
    kShopBuyItem = 29,
    kShopBuyMagic = 30,
    kShopSealSelect = 31,      // (the result is returned)
    kShopSealItem = 32,
    kShopSealComplete = 33,
    kSetMemoryListType = 34,   // App::setMemoryListType(n)
    kResetMemoryListType = 35,
    kWidgetFinalize = 36,      // MenuWidget::Finalize(id)
    kWidgetDtor = 37,          // MenuWidget::~MenuWidget(id)
    kDelete = 38,              // operator delete(id)
    kNew = 39,                 // operator new(n): a widget id
    kWidgetCtor = 40,
    kWidgetInitialize = 41,
    kMalloc = 42,              // _MALLOC(n): an anm id
    kAnmInitialize = 43,       // MtxAnmCtrl::Initialize(id)
    kAnmRelease = 44,          // MtxAnmCtrl::Release(id)
    kSetAnimeID = 45,          // MtxAnmCtrl::SetAnimeID(id, n)
    kGetItem = 46,             // MenuWidget::GetItem(widget id, n) (the result is Menu::item)
    kGetNextMemberPos = 47,    // GameClass::GetNextMemberPos(pos, dir)
    kReadPlayerJobModel = 49,  // (member, anm id, a, b, c, d, e, f) -> the model id
    kSetMemberEquipStatus = 50,  // (member)
    kSetJobStatus = 51,        // GameClass::SetJobStatus(member, reset)
    kCallItemEvent = 52,       // FieldClass::CallItemEvent(id)
    kCreateMemoryList = 53,
    kUpdateMemoryParam = 54,
    kSetMemoryEditDialogConfirm = 55,
    kIsItemSelect = 56,        // (cursor)
    kIsItemDelete = 57,        // (cursor, flag)
    kCalcItemListSelectCount = 58,
    kSortItem = 59,
    kReadMenuImageAll = 60,    // MenuClass::ReadMenuImage_All(the party list (its first flat slot), n, flag)
    kDisposeImage = 61,        // PaletteCtrlClass::DisposeImage(id)
    kGetMemory = 62,           // GameClass::GetMemory(k)
    // Milestone 84 (the shop).
    kShopItemDetailFunc = 63,  // MenuClass::ShopItemDetailFunc(id) (bit 0: the detail window has the input)
    kStartDialog = 66,         // GameClass::StartDialog(a, NULL, system message n, 0x65, 0, 1): (n, a, 0x65, 0, 1)
    kIsEquip = 67,             // MenuClass::IsEquip(item, part, member, flag)
    kSetMemberEquipStatusId = 68,  // GameClass::SetMemberEquipStatus(int member): (member, its 5 equip words)
    kCalcViewAtc = 69,         // GameClass::CalcViewAtc(member) -> the attack shown
    // Milestone 85 (the Equip / Magic pages).
    kMoveSlide = 70,           // MenuClass::MoveSlide()
    kCalcPlayerIconTapIndex = 71,  // MenuClass::CalcPlayerIconTapIndex() -> a party slot or < 0
    kChangeCurrentMember = 72,  // MenuClass::ChangeCurrentMember(id) -> a step or 0
    kSetEquipStrong = 73,      // MenuClass::SetEquipStrong(member) (bit 0: something was equipped)
    kCreateMemberMenuCommand = 74,  // GameClass::CreateMemberMenuCommand(member)
    kMakeListMgc = 75,         // GameClass::MakeList_Mgc(member, command, flag)
    kIsSaveEnabled = 76,       // FieldClass::IsSaveEnabled()
    kSetUserValue = 77,        // GameClass::SetUserValue(k, v)
    kGetSystemMessage = 78,    // GameClass::GetSystemMessage(n)
    // Milestone 86 (the page setup, the member strip).
    kInitMenuItemCtrl = 79,    // MenuClass::InitMenuItemCtrl(n)
    kCreateJobList = 80,       // MenuClass::CreateJobList(member)
    kChangeJob = 81,           // GameClass::ChangeJob(member, job)
    kCreateSelectAbilityList = 82,  // MenuClass::CreateSelectAbilityList(member)
    kStartSaveScene = 83,      // GameClass::StartSaveScene(n)
    kSetWorldMapParam = 84,    // MenuClass::SetWorldMapParam()
    kGetTouchPosition = 85,    // MtxTouchPanel::GetPosition(n) -> (x, y) (CallF)
    kCalcMoveLength = 86,      // MtxTouchPanel::CalcMoveLength(n) -> float (CallF)
    kGetStartPosition = 87,    // MtxTouchPanel::GetStartPosition(n) -> (x, y) (CallF)
    kStartTouchRectCheck = 88,  // MtxTouchPanel::StartTouchRectCheck()
    kSetTouchRect = 89,        // MtxTouchPanel::SetTouchRect(x, y, w, h, id) (the floats' bits)
    kGetHitStartTouchRectID = 90,  // MtxTouchPanel::GetHitStartTouchRectID(n)
    kGetLayoutDataParam = 91,  // GameClass::GetLayoutDataParam(id, k)
    // Milestone 87 (the Job / Ability pages, the top menu).
    kSetParentData = 92,       // MtxAnmCtrl::SetParentData(anm id, parent anm id)
    kSortMemberSelectAbilityList = 93,  // GameClass::SortMemberSelectAbilityList(member, mode)
    kMakeListAbilitySetCheck = 94,      // GameClass::MakeList_AbilitySetCheck(member)
    kIsAbilitySetCheck = 95,   // GameClass::IsAbilitySetCheck(id)
    kIsEquipChangeAbility = 96,  // GameClass::IsEquipChangeAbility(id)
    kReleaseMemberSlotAbility = 97,  // GameClass::ReleaseMemberSlotAbility(member, slot)
    kIsSetMemberSlotAbility = 98,    // GameClass::IsSetMemberSlotAbility(member, slot, id)
    kCheckRemoveAbilityEquipChange = 99,  // GameClass::CheckRemoveAbilityEquipChange(member, slot, id)
    kIsSetMemberSlotAbilityToUpper = 100,  // GameClass::IsSetMemberSlotAbilityToUpper(member, slot, id)
    kMenuKeySelect = 101,      // MenuClass::MenuKeySelect(cur, a, rows, flag)
    kSetDialogSelectSE = 102,  // GameClass::SetDialogSelectSE(n)
    // Milestone 109 (game/menu_page.cpp, menu_worldmap.cpp).
    kReserveBGM = 103,         // SoundCtrlClass::ReserveBGM(id, flag)
    kSetWipe = 104,            // GameClass::SetWipe(a, b, c)
    kSetBGMVolume = 105,
    kSetSEVolume = 106,
    kIsReserveTrack = 107,     // SoundCtrlClass::IsReserveTrack(n)
    kGetReserveSoundID = 108,
    kIsPaymentItemEnable = 109,  // (n) (1.2.0: always 1)
    kIsNoPaymentUseChipTuneBGM = 110,  // (tune)
    kSetFixScreen = 111,       // (on)
    kSaveSuspendData = 112,    // GameClass::SaveSuspendData (bit 0: written)
    kLoadSaveInfo = 113,
    kCheckMemory = 114,        // GameClass::CheckMemory(k): the party stat can still grow
    kSetMemory = 115,          // GameClass::SetMemory(k, v)
    kWebTo = 116,              // the help's row 14: the Java side opens the privacy page
    kAddWidget = 117,          // MenuClass::AddWidget(id, kind)
    kUpdateWidgetId = 118,     // MenuWidget::Update of the world map's widget 0 ([+0xc28]) / 1 ([+0xc30])
    kGetBeforePosition = 119,  // MtxTouchPanel::GetBeforePosition(n) (CallF)
    kSetViewEnableItemID = 120,  // JobsMenuListControl::SetViewEnableItemID(n)
    kWorldButton = 121,        // a JobsMenuButton for the world map's widget: (widget, style, id, n, message, x, y, w, h)
    kWorldWidgetNew = 122,     // (widget): a new MenuWidget
    kWorldWidgetDelete = 123,  // (widget)
    kWorldPlacesDelete = 124,  // operator delete of [+0xc40]
    kWorldListNew = 125,       // JobsMenuListControl::Create(n)
    kWorldListItem = 126,      // JobsMenuListItem::SetMessage: (row, the place, its message)
    kWorldListSelect = 127,    // JobsMenuListControl::SetFirstSelectID(n)
    kWorldScrollBar = 128,     // the list's JobsMenuScrollBar (rows' height, view height, x, y, w, h)
    kReadWorldImage = 129,     // "sys_etc_img0_0.dat" into texture slot 11
    // Milestone 112 (game/menu_flow.cpp).
    kResetActiveItem = 130,    // MenuWidget::ResetActiveItem(widget id)
    kSyncScroll = 131,         // JobsMenuItemListControl::SyncScroll of the widget's item 0
    kReleaseMemoryList = 132,  // App::releaseMemoryList(n)
    kCalcTouchMove = 133,      // MenuItem::CalcTouchMove() of the widget's item 0 (CallF)
    kSwapPartyMember = 134,    // FieldClass::SwapPartyMember(a, b): party slots
    kTextStart = 135,          // a new MtxTextInputControl: StartInput(the name +0x5b0, n)
    kTextUpdate = 136,
    kTextIsEnd = 137,          // IsEndInput (bit 0); then Host::InputText
    kTextEnd = 138,            // EndInput, Finalize, operator delete
    kSaveMemberWord = 139,     // a save slot's MEMBER_STATUS ([GameClass+0x4e584] + slot * 0x2620 + i * 0x4c4) +n: (slot, i, n)
};

class Host {
public:
    virtual ~Host() = default;
    virtual int32_t Call(Fn f, std::initializer_list<int32_t> args) = 0;
    // The float-returning calls (s0, and s1 into *y for the vector2 ones).
    virtual float CallF(Fn f, std::initializer_list<int32_t> args, float *y = nullptr) {
        if (y) *y = 0.f;
        return static_cast<float>(Call(f, args));
    }
    virtual std::string InputText() { return {}; }  // MtxTextInputControl::GetText
    // GameClass::_sprintf(fmt, ...) (the %d arguments).
    virtual void Sprintf(const char *fmt, std::initializer_list<int32_t> ints) = 0;
};

struct Ctx {
    Menu &menu;
    ability::GameState &g;
    Host &h;
};

// GameClass.
void AddHitPoint(ability::GameState &g, int32_t slot, int32_t v);
void AddMagicPoint(ability::GameState &g, int32_t slot, int32_t v);
void AddMaxHitPoint(Ctx &c, int32_t slot, int32_t v);
void AddMaxMagicPoint(Ctx &c, int32_t slot, int32_t v);
void SetPartyMemberJobStatus(Ctx &c, int32_t slot);
int32_t GetPartyMemberIDList(const ability::GameState &g, int32_t i);  // the list's entry i (party * 8 + i)
// GameClass::GetItemData(int) @ 0x3e78a0..0x3e78f0 (NULL for id >= 0x280 after the _sprintf) and GetMgcData(int)
// @ 0x3e27c8..0x3e27e4 (no bounds check in the original; the port reads zeros past the table).
const uint8_t *GetItemData(Ctx &c, int32_t id);
const uint8_t *GetMgcData(Ctx &c, int32_t id);
// BattleClass.
int32_t CalcTargetDivDamage(int32_t kind, int32_t v, int32_t n);
// MenuClass.
void MenuInit(Ctx &c, int32_t page, bool flag);
bool MenuFunc(Ctx &c);
void UpdateMode(Ctx &c);
bool ItemFunc(Ctx &c);
void StatusFunc(Ctx &c);
bool ShopFunc(Ctx &c);
bool UseItem(Ctx &c, int32_t unused);
bool ItemEffect(Ctx &c, const uint8_t *item, int32_t slot, int32_t bag_id);  // item: the ITEM_DATA record
bool UseMagic(Ctx &c, int32_t magic, bool consume);

// Milestone 84: the shop (game/menu_shop.cpp).
void ShopInitInternal(Ctx &c, bool sell);
int32_t GetItemSealPrice(const uint8_t *item);
bool IsShopProcessBuy(const Ctx &c);
bool IsShopProcessSeal(const Ctx &c);
void UpdateShopMemberAnimeOfItem(Ctx &c, int32_t item, int32_t mode);
void UpdateShopMemberAnimeOfMagic(Ctx &c, int32_t magic);
bool ShopFuncItemBuySelect(Ctx &c);
bool ShopFuncItemBuyItem(Ctx &c);
bool ShopFuncItemBuyMagic(Ctx &c);
bool ShopFuncItemBuyComplete(Ctx &c);
bool ShopFuncItemSealSelect(Ctx &c);
bool ShopFuncItemSealItem(Ctx &c);
bool ShopFuncItemSealComplete(Ctx &c);
void SetDialogMessage(Ctx &c, int32_t n);
int32_t ShopItemNum(Ctx &c, int32_t cur, int32_t max);
int32_t GetMoney(const ability::GameState &g);  // GameClass::GetMoney @ 0x3e32c4..0x3e32e4
bool IsLearnMagicGlobal(const ability::GameState &g, int32_t magic);
void LearnMagicGlobal(ability::GameState &g, int32_t magic);
int32_t GetListPageItemNum01(int32_t a, int32_t b);
int32_t MakeList(ability::GameState &g, int32_t kind, int32_t flag, bool skip_empty);

// Milestone 85: the Equip and Magic pages, the member pick and the item gates (game/menu_equip.cpp).
void EquipFunc(Ctx &c);
bool EquipTakeOffAll(Ctx &c, int32_t slot);      // true: the bag cannot take everything (nothing removed)
bool IsEquipTakeOffAll(Ctx &c, int32_t member);
bool UnEquip(Ctx &c, int32_t part, int32_t member);
void MakeSort(Ctx &c, int32_t part, int32_t member, bool remove_entry, int32_t mode);
void CalcAfterEquipStatus(Ctx &c, int32_t member, int32_t part, int32_t item);
void SetAfterEquipStatus(Ctx &c, int32_t member);
bool MagicFunc(Ctx &c);
bool IsPotencialMagic(const uint8_t *member, const uint8_t *mgc);  // MEMBER_STATUS / MGC_DATA bytes
bool SelectMember(Ctx &c, int32_t keys, int32_t lr_id);
bool IsItemSelect(Ctx &c, int32_t cursor);
bool IsItemDelete(Ctx &c, int32_t cursor, bool ask);
void CalcItemListSelectCount(Ctx &c);
// MenuClass::IsEquip with its argument _sprintf (what the callers outside this file reach through kIsEquip).
bool IsEquipChecked(Ctx &c, int32_t item, int32_t part, int32_t member, bool flag);
int32_t GetMemberNum(const ability::GameState &g);
int32_t GetNextMemberPos(const ability::GameState &g, int32_t pos, int32_t dir);
bool IsListSelect(const ability::GameState &g, int32_t i);
void InitTempList(ability::GameState &g);

// Milestone 86: the page setup, the optimum equipment and the touch member strip (game/menu_setup.cpp).
bool InitMenuMode(Ctx &c, int32_t page, bool a, bool b);
void CreateMemberMenuCommand(Ctx &c, int32_t member);  // member: a roster index (the MEMBER_STATUS)
bool SetEquipStrong(Ctx &c, int32_t member);
bool SetEquipStrongForAbility(Ctx &c, int32_t member);
void MoveSlide(Ctx &c);
int32_t CalcPlayerIconTapIndex(Ctx &c);
int32_t ChangeCurrentMember(Ctx &c, int32_t id);
// InitMenuMode's / MenuSelectFunc's member model reload of party slot i (ReadPlayerJobModel, SetAnimeID, +0x808 / +0x54).
void ReloadMemberModel(Ctx &c, int32_t i, int32_t flag);

// Milestone 87: the Job and Ability pages and the top menu (game/menu_job.cpp).
bool MenuSelectFunc(Ctx &c);
bool JobFunc(Ctx &c);
bool AbilityFunc(Ctx &c);
void CreateJobList(Ctx &c, int32_t member);            // member: a roster index (the MEMBER_STATUS)
void CreateSelectAbilityList(Ctx &c, int32_t member);
bool ChangeJob(Ctx &c, int32_t member, int32_t job, bool unequip);  // GameClass::ChangeJob(MEMBER_STATUS &, int, bool)
bool ChangeJob(Ctx &c, int32_t member, int32_t job);                // GameClass::ChangeJob(MEMBER_STATUS &, int)
bool IsLearnJob(const ability::GameState &g, int32_t job);
bool IsJobAllMaster(Ctx &c, int32_t member);
int32_t GetMemberJobLvMax(Ctx &c, int32_t job);
void KeepJobStatus(Ctx &c, int32_t member);  // MenuClass::keep_jobStatus
void BackJobStatus(Ctx &c, int32_t member);  // MenuClass::back_jobStatus
bool SetMemberSlotAbility(Ctx &c, int32_t member, int32_t slot, int32_t id);

// Image access (little-endian words at MenuClass + off).
int32_t I32(const Image &m, size_t off);
void SetI32(Image &m, size_t off, int32_t v);

// The emu_menu canary: UseMagic's random heal spread is w24 * 3 / 99 instead of / 100.
extern bool g_menu_canary;
// The emu_menu shop canary (Milestone 84): ShopFuncItemSealItem's unit price is price / 3.
extern bool g_shop_canary;
// The emu_menu equip canary (Milestone 85): MakeSort's ascending flag is flipped.
extern bool g_equip_canary;
// The emu_menu setup canary (Milestone 86): MoveSlide's slide-in step is one off.
extern bool g_setup_canary;
// The emu_menu job canary (Milestone 87): JobFunc's cursor-right step wraps one short.
extern bool g_job_canary;

}  // namespace ffd::game::menucls
