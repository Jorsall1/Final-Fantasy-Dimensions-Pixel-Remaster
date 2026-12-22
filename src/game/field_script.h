// field_script.h -- the rest of FieldClass::MoveScript @ 0x3d292c (Milestone 105): every opcode the earlier modules
// (field_var, field_charscript, field_scroll, field_fx, field_effect) do not handle, and the FieldClass / GameClass
// functions they call: the member writers, the party-wide tables, the bags, the shop block, the palette targets.
//
// Verified 1:1 against libjniproxy.so under unicorn (tools/parity/emu_script.py: every shipped line of these opcodes,
// 5,700 distinct ones, plus random / directed lines on a generated world):
//   FieldClass::MoveScript                        @ 0x3d292c (the handlers listed at MoveScriptMain)
//   FieldClass::InitPaletteChangeTarget()         @ 0x3aef08..0x3aef54
//   FieldClass::InitPaletteChange()               @ 0x3bbd38..0x3bbd58
//   FieldClass::ScriptShop(char *)                @ 0x3bcc70..0x3bcd6c
//   FieldClass::IsPaletteChangeTargetEnabled(int) @ 0x3c098c..0x3c09d8
//   FieldClass::GetPaletteChangeControlID()       @ 0x3c09d8..0x3c0a4c
//   FieldClass::SetPaletteChange(..)              @ 0x3c0a4c..0x3c0b64
//   FieldClass::SetPaletteChangeTarget(int, int)  @ 0x3c0b64..0x3c0e58
//   FieldClass::UpdatePaletteChange(int, int, int) @ 0x3c0e58..0x3c0f64
//   FieldClass::SetMemberHp(MEMBER_STATUS *, int, bool) @ 0x3d02b8..0x3d0330
//   FieldClass::SetMemberMp(MEMBER_STATUS *, int, bool) @ 0x3d59d4..0x3d5a24
//   FieldClass::SetMemberCondition(MEMBER_STATUS *, int, bool, bool) @ 0x3d5a24..0x3d5a84
//   FieldClass::SetPartyMemoryParam(int, int, bool) @ 0x3d5b30..0x3d5c08
//   FieldClass::SetMemberLevel(int, int, bool)    @ 0x3d5c08..0x3d5c54
//   GameClass::SetUseItemBagNo(int)               @ 0x3e1d54..0x3e1d84
//   GameClass::DegeonReset(int, int, int, int)    @ 0x3e1da0..0x3e1db4
//   GameClass::SortItem(int) / SortItem() / SortItemBagAll() @ 0x3e2b20..0x3e2d48 / 0x3e2f30 / 0x3e2f40..0x3e2f78
//   GameClass::MargeItem()                        @ 0x3e2f78..0x3e3188
//   GameClass::AddItem(int, int)                  @ 0x3e3188..0x3e3268
//   GameClass::AddMoney(int)                      @ 0x3e3334..0x3e3390
//   GameClass::MargePartyData()                   @ 0x3e33d0..0x3e346c
//   GameClass::MargeLearnAbility()                @ 0x3e34a4..0x3e34cc
//   GameClass::SetLV(int, int)                    @ 0x3e34cc..0x3e35d0
//   GameClass::SetMemory(int, int)                @ 0x3e3b14..0x3e3b5c
//   GameClass::LearnAbility(MEMBER_STATUS &, int) / (int, int) @ 0x3e3e6c..0x3e3ed8 / 0x3e6f5c..0x3e6fdc
//   GameClass::ForgetMagic(int, int)              @ 0x3ea9c4..0x3eaa0c
//   GameClass::IsLearnAbilityGlobal(int)          @ 0x3eaa60..0x3eaab0
//   GameClass::LearnAbilityGlobal(int) / ForgetAbilityGlobal(int) @ 0x3eaab0..0x3eab64 / 0x3eabcc..0x3eac80
//   GameClass::ForgetAbility(int, int)            @ 0x3eacb4..0x3ead34
//   MenuClass::CalcSortValue(ITEM_DATA *, int, int) @ 0x4110f4..0x4111bc
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <array>
#include <cstdint>
#include <initializer_list>

#include "game/field_party.h"

namespace ffd::game::fieldscript {

constexpr int kBags = 3;
constexpr int kItems = 0x280;        // ids per bag
constexpr uint32_t kItemRec = 0x60;  // an ITEM_DATA record (GameClass+0x25380)
constexpr int kMoneyMax = 99999999;

// GameClass's party-wide tables.
struct Inventory {
    int32_t sort_mode = 0;                                         // +0x21420 (the item page's category in front)
    std::array<int32_t, kBags> money{};                            // +0x21488
    std::array<std::array<uint8_t, 32>, kBags> magic{};            // +0x21494
    std::array<std::array<uint8_t, 16>, kBags> ability{};          // +0x214f4
    std::array<uint8_t, 3> jobs{};                                 // +0x21524
    int32_t bag = 0;                                               // +0x21730
    std::array<std::array<int32_t, kItems>, kBags> count{};        // +0x21734
    std::array<std::array<int32_t, kItems>, kBags> order{};        // +0x23534: the item page's slots (0 = empty)
    std::array<int32_t, 5> memory{{10, 10, 10, 10, 10}};           // +0x4deb4
    std::array<int32_t, 4> degeon{{-1, 0, 0, 0}};                  // +0x25348: the dungeon exit (map, x, y, dir)
};

// FieldClass / GameClass words MoveScript stores.
struct Words {
    uint8_t timer = 0;                       // F+0x00: 1 stopped, 2 hidden .., 4, 8 (opcode 6: no shipped line)
    int32_t timer_len = 0, timer_count = 0;  // F+0x04 / +0x08
    uint8_t money_window = 0;                // F+0x5b0: DrawMoneyWindow
    uint8_t map_name = 0;                    // F+0x5b1: DrawMapName
    int32_t map_name_id = 0;                 // F+0x5b4
    int32_t encount_ratio = 0;               // F+0xad0
    int32_t encount_bgm = 0;                 // F+0xae8
    int32_t bgm = 0;                         // F+0xdc58
    // F+0xdb88: the screen filter: mode, colour, alpha (float bits), two bytes, a flag word, colour 2, alpha 2.
    int32_t filter_mode = 0, filter_color = 0, filter_alpha = 0;
    uint8_t filter_f4 = 0, filter_f5 = 0;
    int32_t filter_f8 = 0, filter_color2 = 0, filter_alpha2 = 0;
    int32_t fog = 0;                         // F+0xf9d0
    uint8_t fc21 = 0, fc22 = 0;              // F+0xfc21 / +0xfc22
    int32_t fca0 = 0, fca4 = 0, fca8 = 0;    // F+0xfca0 / +0xfca4 (DOWNLOAD's bytes) / +0xfca8
    uint8_t battle_request = 0;              // GameClass+0x169c8
    uint32_t key_trigger = 0;                // GameClass+0x17548 (DelTrigger)
    std::array<int32_t, 5 + 64> shop{};      // GameClass+0x19ec4: kind, count, +8, +0xc, +0x10, the 64 ids
    std::array<uint32_t, 59> palette{};      // F+0xfaa0: the palette change targets, one bit per image id - 0x2c
    std::array<int32_t, 10> param{};         // F+0xf46c
};

// The functions MoveScriptMain calls that other modules own (verified there, or presentation).
enum Fn : int32_t {
    kSprintf = 1,          // (message 0..4: invalid param / equip / job-change member / GetCharaData / job-change job, a, b)
    kRand,                 // GameClass::Rand(n)
    kReserveBGM,           // (id, force)
    kReserveJINGLE,        // (id)
    kReserveSE,            // (id)
    kBGMFadeSet,           // (mode, ticks)
    kSetMessage,           // (src, id, pos, auto, speed, align, flags, speed_const, keep)
    kScriptSentence,       // (): the slot's +0x44 flags, -1 without a free slot
    kSetMessageYesNo,      // (src, id, pos)
    kSetMessageDiverge,    // (pos)
    kSetDivergeInfo,       // (kind, init, count, ret)
    kSetDivergeParam,      // (row, label, line)
    kStartMessageSelect,   // ()
    kIsMessageActive,      // ()
    kSetMessageNextMode,   // (mode)
    kSetMapChangeSelect,   // (map, layer, x, y, dir)
    kEventIDToIndex,       // (id)
    kIsEventActorActionActive,  // (event id)
    kScriptEncount,        // ()
    kReadString,           // (pos)
    kSetConnect,           // (a, b)
    kSetConnectCertify,    // ()
    kSetHelpDialog,        // (a, b, flag)
    kSetMenuNameInput,     // (prompt, text, member, flag)
    kSetEncountEffect,     // (type, param)
    kMemberName,           // (member, message): strcpy(MEMBER_STATUS +0, GetMessageData(message), 0x30)
    kAddScriptButton,      // (id, message kind, message, x, y, w, h, flag, flag)
    kRemoveScriptButton,   // (id)
    kInitEntryPartyMember, // ()
    kAddEntryPartyMember,  // (member)
    kRemovePartyMember,    // (slot)
    kSetPartyMember,       // (slot, member, row)
    kPartyMemberAway,      // ()
    kSetUsePartyNumber,    // (party)
    kInitControlMember,    // ()
    kAddJp,                // (member, jp)
    kLearnMagic,           // (member, id)
    kLearnMagicGlobal,     // (id)
    kForgetMagicGlobal,    // (id)
    kLearnJob,             // (id)
    kForgetJob,            // (id)
    kIsLearnJob,           // (id)
    kChangeJob,            // (member, job)
    kEquip,                // MenuClass::Equip(item, part, member)
    kUnEquip,              // MenuClass::UnEquip(part, member)
    kSetJobStatus,         // (member, reset)
    kInitAbilitySlot,      // (member, reset)
    kSetMemberEquipStatus, // (member)
    kIsImgWorkSet,         // BattleClass::IsImgWorkSet(image id)
    kPalChange,            // PaletteCtrlClass::SetPaletteChange(id, mode, rgba, ticks, loop, force)
    kPalIsChange,          // IsPaletteChange(id)
    kPalPause,             // PausePaletteChange(id)
    kPalRestart,           // RestartPaletteChange(id)
    kPalOriginal,          // ChangeOriginalPalette(id)
    kPalReset,             // ResetPaletteChange(id)
};

class Host {
public:
    virtual ~Host() = default;
    virtual int32_t Call(Fn f, std::initializer_list<int32_t> args) = 0;
    virtual int32_t Var(int32_t i) = 0;                // F+0xe9ac + 4 i: work variable i
    virtual uint8_t *Member(int32_t m) = 0;            // MEMBER_STATUS GameClass+0x1a180 + m * 0x4c4
    virtual int32_t MemberCount() = 0;                 // GameClass+0x1a17c
    virtual party::Table Party() = 0;                  // GameClass+0x21424 ..
    virtual const uint8_t *Item(int32_t id) = 0;       // ITEM_DATA GameClass+0x25380 + id * 0x60
    virtual const uint8_t *Levels() = 0;               // [GameClass+0x213f8]: 9-byte records from +2
    virtual int32_t CharaWord(int32_t k, int32_t off) = 0;  // F+0xc68 + k * 0xc8 + off (64 records)
    virtual int32_t ChipImage(int32_t k) = 0;          // F+0xdab0 + k * 0x10: -1 none
};

struct Ctx {
    Host &h;
    Words &w;
    Inventory &inv;
};

// --- the members
void SetMemberHp(uint8_t *m, int32_t v, bool absolute);
void SetMemberMp(uint8_t *m, int32_t v, bool absolute);
void SetMemberCondition(uint8_t *m, int32_t bits, bool set, bool fix);
void SetMemberLevel(Ctx &c, int32_t member, int32_t v, bool absolute);
void SetLV(Ctx &c, int32_t member, int32_t level);
void LearnAbility(Ctx &c, int32_t member, int32_t id);
void ForgetAbility(Ctx &c, int32_t member, int32_t id);
void ForgetMagic(Ctx &c, int32_t member, int32_t id);
// --- the party-wide tables
bool IsLearnAbilityGlobal(const Inventory &inv, int32_t id);
void LearnAbilityGlobal(Ctx &c, int32_t id);
void ForgetAbilityGlobal(Ctx &c, int32_t id);
void SetMemory(Inventory &inv, int32_t slot, int32_t d);
void SetPartyMemoryParam(Ctx &c, int32_t slot, int32_t v, bool absolute);
void AddMoney(Inventory &inv, int32_t v);
void SetUseItemBagNo(Inventory &inv, int32_t n);
void DegeonReset(Inventory &inv, int32_t map, int32_t x, int32_t y, int32_t dir);
int32_t AddItem(Host &h, Inventory &inv, int32_t id, int32_t n);
int32_t CalcSortValue(const uint8_t *item, int32_t flags, int32_t mode);
void SortItem(Host &h, Inventory &inv, int32_t bag);
void SortItemBagAll(Host &h, Inventory &inv);
void MargeItem(Host &h, Inventory &inv);
void MargeLearnAbility(Inventory &inv);
void MargePartyData(Host &h, Inventory &inv);
// --- the field
void ScriptShop(Words &w, const uint8_t *line);
void InitPaletteChangeTarget(Words &w);
bool IsPaletteChangeTargetEnabled(const Words &w, int32_t i);
int32_t GetPaletteChangeControlID(const Words &w);
void SetPaletteChangeTarget(Ctx &c, int32_t kind, int32_t target);
int32_t SetPaletteChange(Ctx &c, int32_t mode, int32_t rgba, int32_t ticks, int32_t loop, int32_t kind, int32_t target);
void InitPaletteChange(Ctx &c);
void UpdatePaletteChange(Ctx &c, int32_t op, int32_t kind, int32_t target);

// One MoveScript line. `line` is zero-padded (the longest record read: ScriptShop's 64 ids); `result` is the block
// F+0xf428 (17 words, fieldev::Result). Returns false for the opcodes the other modules own.
bool MoveScriptMain(Ctx &c, const uint8_t *line, int32_t *result);

extern bool g_canary;  // tools/parity: SetMemberHp ignores the "absolute" bit

}  // namespace ffd::game::fieldscript
