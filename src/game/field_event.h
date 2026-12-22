// field_event.h -- FieldClass event script interpreter (MoveEvent /
// MoveEventScript / MoveScript) and the game variables and flags it reads.
//
// Reconstructed from libjniproxy.so v1.2.0:
//   FieldClass::MoveScript @ 0x3d292c (12,312 bytes): one script line per
//     call, dispatched on line[0] through the u16 table at 0x3193b4. Opcode
//     names: GetScriptCodeName @ 0x3d07b0 (table 0x3195e4, 0xac entries).
//   FieldClass::MoveEventScript @ 0x3d2608: after MoveScript the line
//     advances by "mode" (+0xf438): 3 = next line, 1 = GOTO target (+0xf43c),
//     0 = IF jump target (+0xf440), 2 = end (EXIT). CALL (+0xf444 == 1)
//     pushes the event stack (PushEventInfo) and starts the callee at its
//     parameter line; a wait (+0xf454 == 1) parks the event (SetWait).
//   Script parameters with a "variable flag" bit read their value from the
//     work variables (type 2, FieldClass+0xe9ac) instead of the literal
//     (ReadScriptVariableParamsOfShort @ 0x3d5944).
//   Variables (GetVariable @ 0x3cc3bc / SetReferenceVariable @ 0x3cd798):
//     type 0 global (+0xe7ac, 128), 1 per-member (+0xea2c), 2 work (+0xe9ac,
//     32), 3 (+0xf1ac, 24), 4 (+0xf20c), 5 system (index 0 = chapter).
//     Calc ops: 0 set, 1 add, 2 sub, 3 mul, 4 div, 5 mod, 6 and, 7 or, 8 xor.
//   Flags (GetReference kind 1 / SetReferenceFlag @ 0x3cd37c): bit arrays
//     per type; control 0 clear, 1 set, 2 toggle.
//   References (GetReference @ 0x3ccf6c, kind = byte):
//     0 s_Operators[c] (identity), 1 flag(b, c), 2 bool(c != 0),
//     3 variable(b, c), 9/10 literal c, 15 random in [b, c),
//     16 (a << 20) | b | (c << 8); party / chara / item / map / battle /
//     event references (4-8, 11, 14, 17, 18) are not modelled (0).
//   IF (ScriptIf @ 0x3ccd10): left/right references + s16 operator +
//     s16 line; jumps to the line when the condition FAILS. Operators
//     (table 0x31923e): 0 ==, 1 !=, 2 >, 3 <, 4 >=, 5 <=, 6 any bits (&),
//     7 either non-zero (|), 8 !=.
//   CheckEventAppear @ 0x3d07e8: six slots (event_data.h); flag and
//     variable slots are exact; item / member slots fail until the party and
//     inventory are reconstructed; timer slots pass.
//
// Port scope: the interpreter runs one event stack at a time (no parallel
// events); opcodes that drive systems not reconstructed yet (chara move
// routes, effects, palettes, shops, battles, yes/no menus) are logged once and
// skipped, so every script still runs to its end.
//
// This software may be modified and distributed under the terms of the MIT license.

#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "fs/event_data.h"
#include "game/field_eventvm.h"
#include "game/field_var.h"
#include "game/field_trigger.h"
#include "fs/map_data.h"
#include "game/field_party.h"
#include "game/field_script.h"
#include "game/game_run.h"
#include "game/start_data.h"

namespace ffd::game {

// Script opcodes used by the port (GetScriptCodeName).
enum ScriptOp : uint8_t {
    kOpMessage = 0x00,
    kOpSentence = 0x01,
    kOpMapName = 0x02,
    kOpVariable = 0x03,
    kOpFlag = 0x04,
    kOpMemberAnimeChange = 0x1a,
    kOpMoneyAdd = 0x07,
    kOpItemAdd = 0x08,
    kOpRecover = 0x13,
    kOpPartySet = 0x17,
    kOpMemberEntry = 0x18,
    kOpLookCharaChange = 0x1b,
    kOpCharaSpeedChange = 0x1f,
    kOpCharaPositionChange = 0x20,
    kOpCharaVisibleChange = 0x21,
    kOpCharaOffsetX = 0x22,
    kOpCharaOffsetY = 0x23,
    kOpCharaHitChange = 0x24,
    kOpEffect = 0x25,
    kOpEffectStop = 0x26,
    kOpPalette = 0x27,
    kOpPaletteStop = 0x28,
    kOpPaletteSet = 0x29,
    kOpFade = 0x2a,
    kOpFlash = 0x2b,
    kOpShake = 0x2c,
    kOpMapScroll = 0x2e,
    kOpMapWrite = 0x2f,
    kOpWindowClose = 0x31,
    kOpWait = 0x32,
    kOpBgmFade = 0x34,
    kOpBgmPlay = 0x35,
    kOpSePlay = 0x36,
    kOpBgmStop = 0x37,
    kOpSeStop = 0x38,
    kOpEquip = 0x09,
    kOpAbilityControl = 0x0d,
    kOpMagicControl = 0x0e,
    kOpPartyEdit = 0x16,
    kOpExtraObj = 0x30,
    kOpDownload = 0x61,
    kOpJobControl = 0x6d,
    kOpMemberJobPointControl = 0x73,
    kOpMemberNameChange = 0x79,
    kOpViewWorldMap = 0xaa,
    kOpMemberHpControl = 0x10,
    kOpMemberMpControl = 0x11,
    kOpMemberConditionChange = 0x12,
    kOpSave = 0x51,
    kOpShop = 0x4f,
    kOpQuitTitle = 0x54,
    kOpGameClear = 0x55,
    kOpEncountBgmChange = 0x39,
    kOpEncountRatioChange = 0x3a,
    kOpEncountEffect = 0x74,  // unnamed in GetScriptCodeName: SetEncountEffect(u8 type, s16 param)
    kOpYesNo = 0x3b,
    kOpDiverge = 0x3c,
    kOpIf = 0x3d,
    kOpGoto = 0x3f,
    kOpGotoRandom = 0x40,
    kOpMapChange = 0x41,
    kOpViewModeChange = 0x42,
    kOpOblique = 0x43,
    kOpEncount = 0x50,
    kOpComment = 0x56,
    kOpEventAnimeChange = 0x5a,
    kOpExit = 0x57,
    kOpTeleport = 0x5e,
    kOpMapFlagsChange = 0x64,
    kOpIfEnd = 0x65,
    kOpCall = 0x66,
    kOpKeyInput = 0x67,
    kOpCharaAction = 0x68,
    kOpCharaActionWait = 0x69,
    kOpLabel = 0x6a,
    kOpVariableSetList = 0x6b,
    kOpNameInput = 0x6c,
    kOpMapZoom = 0x72,
    kOpJinglePlay = 0x75,
    kOpSoundWait = 0x77,
    kOpMessageWait = 0x78,
    kOpMenuFlagsControl = 0x70,
    kOpPartyInfoSwap = 0x71,
    kOpHelp = 0x76,
    kOpCharaParamChange = 0x7a,
    kOpScreenFilter = 0x96,
    // Milestone 27 (MoveScript @ 0x3d292c, table 0x3193b4):
    kOpJobChange = 0x0b,               // 0x3d2fa4
    kOpEntrySet = 0x14,                // 0x3d3104
    kOpFogControl = 0x6e,              // 0x3d4568
    kOpPartyMerge = 0x6f,              // 0x3d457c
    kOpPartyMemoryParamControl = 0x7b, // 0x3d4968
    kOpMemberLevelControl = 0x7c,      // 0x3d49b4
};

const char *ScriptOpName(int op);

constexpr int kPlayerCharaId = 0x7d;  // CHARA_* target meaning the player

// What a script asks of the field scene. The scene answers "busy" queries
// so the interpreter knows when a wait is over.
class EventHost {
public:
    virtual ~EventHost() = default;
    // MESSAGE (MoveScript @ 0x3d2bb8): FieldClass::SetMessage's arguments, decoded from the line as the
    // original does (see EventSystem::Exec).
    struct MessageArgs {
        int src = 0, id = 0, pos = 0, auto_ticks = 0, speed = 0, align = 0, flags = 0;
        bool speed_const = false, keep = false;
    };
    virtual void ScriptMessage(const MessageArgs &a) = 0;
    // WINDOW_CLOSE (MoveScript @ 0x3d3a5c): FieldClass+0x5b0 (u16) = 0, SetMessageNextMode(0).
    virtual void ScriptWindowClose() = 0;
    // SENTENCE (MoveScript @ 0x3d2c64): FieldClass::ScriptSentence(line) (game/field_sentence.cpp, verified)
    // with the 25-byte line; returns true when the script waits (a slot started with flag 1, b18 != 0).
    virtual bool ScriptSentence(const uint8_t *line) = 0;
    virtual void ScriptMapChange(int map_id, int layer, int x, int y, int dir) = 0;
    virtual void ScriptSound(int op, int id, int arg = 0) = 0;  // kOpBgmPlay/SePlay/SeStop/JinglePlay/BgmStop/BgmFade (id = mode, arg = ticks)
    // CHARA_ACTION_WAIT: FieldClass::IsEventActorActionActive(owner) @ 0x3c1ff4 on the chara records.
    virtual bool CharaActionBusy(int owner) const = 0;
    // The verified MoveScript chara opcode handlers (fieldchr::MoveScriptChara, Milestone 76) on FieldClass's chara
    // records: the zero-padded line, the result block's event ID (+0xf430), the parameter words +0xf46c and the
    // result block's +0x2c..+0x40 (wait, wait kind, wait counter, next, next mode, next force; Milestone 78).
    virtual void ScriptCharaRecords(const uint8_t *line, int32_t event_id, int32_t *params, int32_t *result) = 0;
    // UpdateEventAppear's chara calls on the records (Milestone 77): GetCharaOfEventID (-1 = NULL), IsCharaFlags,
    // SetCharaAppear / SetCharaHide.
    virtual int32_t CharaRecordOfEventID(int32_t id) const = 0;
    virtual bool CharaRecordFlags(int32_t k, int32_t mask) const = 0;
    virtual void CharaRecordAppear(int32_t k, bool appear) = 0;
    // MAP_SCROLL (0x2e), VIEW_MODE_CHANGE (0x42), OBLIQUE (0x43), MAP_ZOOM (0x72): the verified handlers
    // (game/field_scroll.cpp, Milestone 100) on the scene's FieldClass scroll / view state. `result` = the result
    // block's +0x2c..+0x40 (wait, wait kind, wait counter, next, next mode, next force).
    virtual void ScriptScroll(const uint8_t *line, int32_t *result) = 0;
    // YES_NO (MoveScript @ 0x3d3b64): SetMessageYesNo(src, id, pos), SetDivergeInfo(0, init, 2, ret), the
    // three SetDivergeParam rows, StartMessageSelect. DIVERGE (@ 0x3d3c30): SetMessageDiverge(pos),
    // SetDivergeInfo(1, 0, n, ret), {label message, line} rows plus the cancel row, StartMessageSelect.
    virtual void ScriptYesNo(int src, int id, int pos, int init, int ret, const std::vector<int> &lines) = 0;
    virtual void ScriptDiverge(int pos, int ret, const std::vector<int> &labels, const std::vector<int> &lines) = 0;
    // ENCOUNT (the verified fieldload::ScriptEncount on the line). The scene runs the battle; the event waits for it.
    virtual void ScriptEncount(const uint8_t *line) = 0;
    virtual bool BattleBusy() const = 0;
    virtual int32_t NextMainMode() const = 0;  // the main mode a request changes to, 0 without one
    virtual std::string MessageText(int id) const = 0;
    virtual std::string SystemText(int id) const = 0;
    virtual bool MessageBusy() const = 0;
    // FieldClass::MoveWait @ 0x3c210c (VERIFIED, game/field_trigger.cpp) on the field's trigger queue: true
    // while the event still waits.
    virtual bool MoveWait(fieldtrig::Wait &w, fieldtrig::Registry &reg) = 0;
    // FieldClass+0xf2cc, the trigger queue CheckStartEvent / CheckRangeEvent read and write.
    virtual fieldtrig::State &TriggerQueue() = 0;
    // CheckRangeEvent's player chara words (layer, cell) and GameClass::KeyTrigger(0x100020) (confirm).
    virtual fieldev::Chara RangePlayer() const = 0;
    virtual game::fieldev::Chara RangeChara(int k) const = 0;  // chara record k
    virtual bool ConfirmTrigger() const = 0;
    // EFFECT / EFFECT_STOP (the verified fieldefc::MoveScriptEffect on the line); wait[0] == 1: the script waits (kind
    // wait[1], counter wait[2]).
    virtual void ScriptEffect(const uint8_t *line, int32_t wait[6]) = 0;
    // KEY_INPUT (SetTriggerKeyTrigger @ 0x3c2d98) and GetReferenceEtc type 4
    // (0x3cf190): FieldClass::s_ObservedKeyStates @ 0x318a98 = {0x20004,
    // 0x80100, 0x10010, 0x40040, 0x100020, 0, 0x200000, 0x400000} mapped to
    // s_IndexToScriptKeyStates @ 0x318ab8 = 1 << index: 1 up, 2 down, 4 left,
    // 8 right (MoveCharaControl: 0x20000 / 0x80000 / 0x10000 / 0x40000 =
    // direction codes 1 / 2 / 4 / 8), 0x10 confirm, 0x20 never (key 0), 0x40
    // the 0x200000 key, 0x80 BACK (0x400000). `mode`: 0 held (KeyState),
    // 1 newly pressed (KeyTrigger), 2 pressed or auto-repeating (KeyRepeat).
    // FOG_CONTROL (0x3d4568): FieldClass+0xf9d0 <- GetBuffToLong(line, 1),
    // the colour word Set3DFog @ 0x3bede4 reads (bits 16..23 / 8..15 / 0..7
    // = GL fog R / G / B). Every map change (SetMapChange -> mode 0x1xxxx ->
    // InitInit @ 0x3b2a0c) resets it to GetColor(field_constant +0xa5,
    // +0xa6, +0xa7, 0xff).
    virtual void ScriptFogColor(uint32_t word) = 0;
    // FieldClass::InitControlMember @ 0x3b5bdc (PARTY_INFO_SWAP @ 0x3d4654): the player record takes the controlled
    // member's look (game/field_player.cpp).
    virtual void ScriptInitControlMember() {}
    // MEMBER_ANIME_CHANGE (0x3d32b4, game/field_var.cpp): the member's +0xb9 / +0xb6 (GameClass + member * 0x4c4 +
    // 0x1a239 / 0x1a236) and GameClass::GetControlMemberPos.
    virtual void ScriptSetMemberLook(int member, uint8_t b9, int16_t b6) { (void)member, (void)b9, (void)b6; }
    virtual int ScriptControlMemberPos() const { return 0; }
    // The MEMBER_STATUS fields the party functions read and write (+0x118 HP,
    // +0x120 condition, +0x134 row) and FieldClass::SetControlMember.
    virtual party::Members &PartyMembers() = 0;
    // RECOVER (opcode 0x13, s8 member: -1 the whole party): statuses cleared,
    // HP / MP refilled (MoveScript @ 0x3d3088 / 0x3d51c0).
    virtual void ScriptRecover(int member) = 0;
    // MoveScriptMain's live data (game/field_script.h): the MEMBER_STATUS records (GameClass+0x1a180) and their count,
    // the ITEM_DATA records, the level table, the chara records' words and the chip images the palette targets read,
    // and the GameClass / MenuClass / PaletteCtrlClass calls.
    virtual uint8_t *MemberRecord(int member) = 0;
    virtual int MemberCount() const = 0;
    virtual const uint8_t *ItemRecord(int item) const = 0;
    virtual const uint8_t *LevelRecords() const = 0;
    virtual int32_t PaletteCharaWord(int32_t k, int32_t off) const = 0;
    virtual int32_t PaletteChipImage(int32_t k) const = 0;
    virtual void ScriptSetNextMode(int32_t mode, int32_t param) = 0;  // FieldClass::SetNextMode(int, int) @ 0x3b276c
    virtual void LogPalette(const uint8_t *line) const = 0;
    virtual int32_t ScriptGameCall(fieldscript::Fn f, const std::array<int32_t, 9> &a) = 0;
    // NAME_INPUT (0x3d4520 -> FieldClass::SetMenuNameInput @ 0x3be0d0):
    // [1..2] prompt message, [3..4] second message, [5] party member, [6]
    // flag. The member's name is reset to its default (system_message table
    // 4) and MenuClass::Set_NameInputData opens the name entry; the event
    // waits until it closes.
    virtual void ScriptNameInput(int prompt_msg, int msg2, int member, int flag) = 0;
    // GetReference kinds that read field state (FieldClass::GetReference
    // @ 0x3ccf6c, jump table 0x319247): 4 chara, 5 party (GetReferenceParty
    // @ 0x3ce5c8), 6 event (GetReferenceEvent @ 0x3ce7dc), 8 battle, 11 etc,
    // 14 map position (GetReferenceMapPosition @ 0x3cf424), 18 encounter
    // area (GetReferenceEncount @ 0x3cf764). false = not modelled.
    virtual bool ScriptReference(int kind, int a, int b, int c, int *out) const = 0;
    // FieldClass::CheckEventAppear(char *) @ 0x3d07e8 (VERIFIED, game/field_ref.cpp) on the field's state.
    virtual bool ScriptCheckEventAppear(const uint8_t *data) const = 0;
    // Opcode 0x74 (MoveScript @ 0x3d472c -> SetEncountEffect(type, param)):
    // the transition the next battle opens with (0 White, 1 Rotate,
    // 2 Thunder, 3 Blur).
    virtual void ScriptEncountEffect(int type, int param) = 0;
    // FADE (0x2a) / FLASH (0x2b) / SHAKE (0x2c): the verified fieldfx::MoveScriptFx (game/field_fx.cpp) on the
    // scene's fade block (FieldClass+0x1c) and shake record (+0xda70); `wait` gets the result's wait words
    // (+0xf454..+0xf468) when the line waits (wait[0] == 1).
    virtual void ScriptFx(const uint8_t *line, int32_t wait[6]) = 0;
    // FieldClass::IsEventStartEnabled @ 0x3d2260: byte +0xdc35 clear (MAP_FLAGS_CHANGE 0x2000 sets it).
    virtual bool EventStartEnabled() = 0;
    // HELP: MenuClass::SetHelpDialog(column, page, list); the menu scene 0x30004 follows.
    virtual void ScriptHelp(int, int, bool) {}
    // A script's "How to play" page that never opens (T15): what the closed page leaves behind.
    virtual void ScriptHelpSkipped() {}
    // SCRIPT_SYSTEM_BUTTON_SET / ERACE (FieldClass::AddScriptButton / RemoveScriptButton): source 1 a system message, 0 the
    // scenario's; rect x, y, w, h in the 640 x 384 layout.
    virtual void ScriptButtonSet(int, int, int, std::array<int32_t, 4>, bool, bool) {}
    virtual void ScriptButtonErase(int) {}
};

class EventSystem {
public:
    EventSystem();
    // Event tables for the current map (ids 0..) and the chapter's common
    // events (ids 256..). Stops any running event.
    void SetEvents(const std::vector<fs::EventData> *map_events, const std::vector<fs::EventData> *common);
    // The loaded map's header, for GetReference kind 17 (GetReferenceMap).
    // LoadMap also resets the live encounter ratio (+0xad0 <- +0xad4) and
    // battle BGM (+0xae8 <- +0xaec); ENCOUNT_RATIO_CHANGE / ENCOUNT_BGM_CHANGE
    // overwrite them until the next map.
    void InitPaletteChange();  // a map load: the original colours on every image
    // Milestone 109: the verified setup functions Initialize / LoadMap call.
    void InitEventInfo();
    void InitEventObserveTarget();
    void InitEvent();
    void InitFlags();
    void InitVariables();
    void SetMapInfo(const fs::MapInfo *map) {
        map_info_ = map;
        words_.encount_ratio = map ? map->encounter_ratio : 0;
        words_.encount_bgm = map ? map->battle_bgm : 0;
    }
    int encounter_ratio() const { return no_encounters_ || cheat_no_random_ ? 0 : words_.encount_ratio; }
    int encounter_bgm() const { return words_.encount_bgm; }     // FieldClass+0xae8
    const fs::MapInfo *map_info() const { return map_info_; }
    // The scene that answers GetReference kinds 4..8 / 11 / 14 / 17 and CheckEventAppear (FieldScene).
    void BindHost(EventHost &h) { host_ = &h; }
    // [FieldClass+0xf3e0][i] (nullptr outside the event index).
    const fs::EventData *EventAt(int i) const { return index_[static_cast<size_t>(i)]; }
    const uint8_t *EventDataAt(int i) const {
        return i >= 0 && static_cast<size_t>(i) < index_.size() ? index_[static_cast<size_t>(i)]->hdr.data() : nullptr;
    }
    int EventActiveState(EventHost &host, int id);  // FieldClass::GetEventActiveState @ 0x3c2f74 (VERIFIED)
    // --no-encounters: the live ratio stays 0 (common event 262 line 7 exits).
    void set_no_encounters(bool off) { no_encounters_ = off; }
    // T50 (Milestone 161) the Cheat tab's "Random Encounters: Off" the same way (game/cheats.h; ENHANCEMENT): set each field tick.
    void set_cheat_no_random(bool off) { cheat_no_random_ = off; }
    // The port's old save files (game/save_data.h, read only): the whole persistent script state.
    struct Snapshot {
        // Save formats <= 8 (and the legacy section of 9): the variables / flags of types 0..4 by index (the
        // current group's banks), flag type 5 in flags[5][0].
        std::array<std::array<int, 512>, 5> vars{};
        std::array<std::array<uint32_t, 4096 / 32>, 6> flags{};
        // Save format 9: FieldClass+0xe464..+0xf2cc as is (every group's banks), GameClass+0x1a174, +0xdc36.
        std::array<uint8_t, fieldvar::kEnd - fieldvar::kBase> region{};
        uint32_t sys_flags = 0;
        uint8_t dc36 = 0;
        bool has_region = false;
        std::array<int, 5> party{};
        std::array<std::string, 32> names;
        std::array<int, 1024> items{};
        int money = 0;
        std::array<int, 4> dungeon_return{};
        int current_bgm = 0;
        std::array<uint8_t, 32> global_magic{};    // GameClass+0x21494 (+ slot * 32)
        std::array<uint8_t, 16> global_ability{};  // GameClass+0x214f4 (+ slot * 16)
        std::array<uint8_t, 3> jobs{};             // GameClass+0x21524 (ids 0..19)
        // Save format 7: the three item bags (money / items / party-wide magic
        // and abilities) and rosters; the fields above are the current ones.
        struct Bag {
            std::array<int, 1024> items{};
            int money = 0;
            std::array<uint8_t, 32> global_magic{};
            std::array<uint8_t, 16> global_ability{};
        };
        std::array<Bag, 3> bags{};
        std::array<std::array<int, 5>, 3> rosters{{{{0, -1, -1, -1, -1}}, {{-1, -1, -1, -1, -1}}, {{-1, -1, -1, -1, -1}}}};
        int bag_no = 0, party_no = 0;
        uint32_t entry_mask = 0;                    // GameClass+0x2172c (24 bits)
        std::array<int, 5> memory{{10, 10, 10, 10, 10}};  // GameClass+0x4deb4
        bool has_bags = false;                      // false: a format <= 6 save
    };
    // GameClass::IsLearnMagicGlobal @ 0x3ea8d4 / IsLearnAbilityGlobal /
    // IsLearnJob (party-wide tables, chapter slot 0).
    bool MagicGlobal(int id) const { return id >= 0 && id <= 0xff && (global_magic()[static_cast<size_t>(id) >> 3] >> (id & 7)) & 1; }
    const std::array<uint8_t, 32> &global_magic() const { return inv_.magic[static_cast<size_t>(inv_.bag)]; }
    void LearnMagicGlobal(int id) {  // MAGIC_CONTROL flags 3 (learn, party-wide)
        if (id >= 0 && id <= 0xff) inv_.magic[static_cast<size_t>(inv_.bag)][static_cast<size_t>(id) >> 3] |= static_cast<uint8_t>(1u << (id & 7));
    }
    void LearnJob(int id) {  // JOB_CONTROL flags 1 (GameClass::LearnJob @ 0x3e0f14)
        gmain::LearnJob(inv_.jobs.data(), id);
    }
    void ForgetJob(int id) {  // JOB_CONTROL's forget (GameClass::ForgetJob @ 0x3ea880; tests: --jobs -ID)
        if (id >= 0 && id <= 0x13) gmain::ForgetJob(inv_.jobs.data(), id);
    }
    const std::array<uint8_t, 16> &global_ability() const { return inv_.ability[static_cast<size_t>(inv_.bag)]; }
    bool AbilityGlobal(int id) const { return id >= 0 && id <= 0x7f && (global_ability()[static_cast<size_t>(id) >> 3] >> (id & 7)) & 1; }
    const std::array<uint8_t, 3> &jobs() const { return inv_.jobs; }  // GameClass+0x21524
    const std::array<int, 5> &memory() const { return inv_.memory; }   // GameClass+0x4deb4
    bool JobLearned(int id) const { return id >= 0 && id <= 0x13 && (inv_.jobs[static_cast<size_t>(id) >> 3] >> (id & 7)) & 1; }
    void Load(const Snapshot &in);
    // FieldClass::LoadData's region (VERIFIED, game/save_bin.cpp) and flag type 5 (GameClass+0x1a174).
    void RestoreVars(const fieldvar::State &v, uint32_t sys_flags) {
        vs_.m = v.m;
        vs_.sys_flags = sys_flags;
        booted_.clear();
    }
    // FieldClass+0xdc58, GetReferenceMap type 0 index 4: the field's current
    // BGM. LoadMap copies the map's bgm (+0xdc5c) into it; BGM_PLAY stores
    // the id it plays (0x3d2a4c), BGM_STOP clears it (0x3d3b0c). Common
    // event 261 replays it after every map load.
    void SetCurrentBgm(int id) { words_.bgm = id; }
    int current_bgm() const { return words_.bgm; }

    // Global state (survives map changes): FieldClass::GetVariable / SetVariable / IsFlagEnabled / SetFlag /
    // SetReferenceFlag / GetReference (VERIFIED, game/field_var.cpp) on the FieldClass flag / variable region.
    int GetVariable(int type, int index) const;
    void SetVariable(int type, int index, int value);
    bool GetFlag(int type, int index) const;                 // IsFlagEnabled
    void SetFlagBit(int type, int index, bool on);           // SetFlag(int, int, bool)
    const fieldvar::State &vars() const { return vs_; }

    bool CheckAppear(const fs::EventData &e) const;

    // Party roster and inventory (GameClass::GetPartyMemberID / GetItemData),
    // as the appear conditions and party / item opcodes use them. New Game
    // (GameClass::InitGameData + ReadStartData) starts with chara_set.dat
    // member 0, Sol, in the lead slot and an empty bag.
    static constexpr int kPartySlots = 5;
    // --audit-events: how far each script opcode is reconstructed.
    enum class OpSupport : uint8_t { Handled, Stub, Missing };
    static OpSupport Support(int op);
    // --audit-events: does the port reproduce GetReference(kind, type, index)
    // -- the value or the original's error path (log, 0)? A type or index
    // read from a work variable (`*_var`) counts only when every value of it
    // is modelled.
    static bool ReferenceModelled(int kind, int type, int index, bool type_var, bool index_var);
    // New Game: GameClass::InitGameData's words (start::InitGameDataWords, VERIFIED) for the scenario start's party /
    // bag, then ReadStartData's job bit.
    void NewGame(const start::StartWords &w = {});
    // Map change (ModeInit mode 0x10000): FieldClass::InitFlagAndVariableOfSelect (flag type 2, variable types 3, 2).
    void ResetMapLocals() { fieldvar::InitFlagAndVariableOfSelect(vs_); }
    // The battle return (ModeInit mode 0x10003): FieldClass::InitFlagAndVariableOfReload (variable type 2).
    void ResetReloadLocals() { fieldvar::InitFlagAndVariableOfReload(vs_); }
    void ResetLoadLocals() { fieldvar::InitFlagAndVariableOfLoad(vs_); }
    void ResetContinueLocals() { fieldvar::InitFlagAndVariableOfContinue(vs_); }
    // FieldClass+0xe464..+0xf2cc words (+0xe464 variable 5:3, +0xe470 / +0xe474 the group registers).
    int32_t VarWord(int32_t off) const { return vs_.Word(off); }
    void SetVarWord(int32_t off, int32_t v) { vs_.SetWord(off, v); }
    // FieldClass+0xe468 / +0xe46c (variables 5:5 / 5:7): the player control lock and the field UI suspension, in
    // ticks; MoveMainProcess @ 0x3b4520 decrements both after MoveChara.
    int32_t ControlLock() const { return vs_.Word(fieldvar::kE468); }
    int32_t UiSuspend() const { return vs_.Word(fieldvar::kE46c); }
    void SetControlLock(int32_t v) { vs_.SetWord(fieldvar::kE468, v); }
    void SetUiSuspend(int32_t v) { vs_.SetWord(fieldvar::kE46c, v); }
    void ResetWords(uint32_t menu_flags) { vs_.menu_flags = menu_flags, vs_.sys_flags = 0, vs_.dc36 = 0; }  // (the event sweep)
    uint32_t MenuFlags() const { return vs_.menu_flags; }  // GameClass+0x3447c (MENU_FLAGS_CONTROL)
    uint8_t SaveDisabled() const { return vs_.dc36; }      // FieldClass+0xdc36 (variable 5:6)
    void SetPartySlot(int slot, int member);
    int PartySlot(int slot) const;  // GameClass::GetPartyMemberID (slots 0..7)
    int ItemCount(int item) const;
    // PARITY: GLUE-ADAPTER GameClass::AddItem (VERIFIED, fieldscript::AddItem) on the bag in use
    void AddItem(int item, int count);
    int money() const { return inv_.money[static_cast<size_t>(inv_.bag)]; }
    // Party member names (GameClass + member * 0x4c4 + 0x1a180, 0x30 bytes).
    // Empty = the default name (system_message.dat table 4).
    static constexpr int kMaxMembers = 32;
    const std::string &MemberName(int member) const;
    void SetMemberName(int member, const std::string &name);
    // GameClass::DegeonReset target {map, x, y, dir} (script "TELEPORT").
    const std::array<int, 4> &dungeon_return() const { return inv_.degeon; }
    // PARITY: ENHANCEMENT test set-up (STEP 4, Milestone 168: FFD_DUNGEON_RETURN, the way out a dungeon entered from the world map leaves)
    void SetDungeonReturnForTest(const std::array<int, 4> &r) { inv_.degeon = r; }
    // GameClass::AddMoney @ 0x3e3334: clamp(money + gil, 0, 99999999) in the
    // current bag (GameClass+0x21488 + bag * 4).
    static constexpr int kMoneyMax = 99999999;
    void AddMoney(int gil) { fieldscript::AddMoney(inv_, gil); }
    // Party groups (FFD's split parties). PARTY_INFO_SWAP (0x3d462c): bit 0
    // GameClass::SetUsePartyNumber([2]) @ 0x3e32b4 (GameClass+0x21424: the
    // roster at +0x21428 + n * 32) + InitControlMember; bit 1
    // SetUseItemBagNo([3]) @ 0x3e1d54 (GameClass+0x21730: the bag of money
    // +0x21488[n], items +0x21734 + n * 0xa00, party-wide magic +0x21494 +
    // n * 32 and abilities +0x214f4 + n * 16).
    static constexpr int kGroups = 3;
    int party_no() const { return party_no_; }
    // PARITY: GLUE-ADAPTER --party-group (tests, M189): the verified SetUsePartyNumber on the party table
    void SetUseParty(int n) {
        if (n >= 0 && n < kGroups) party::SetUsePartyNumber(PartyTable(), n);
    }
    int bag_no() const { return inv_.bag; }
    void StartBags(const char *ops);  // (T154, tests: FFD_START_BAGS)
    // The party-wide tables / FieldClass words the verified MoveScriptMain works on (game/field_script.h).
    fieldscript::Inventory &inventory() { return inv_; }
    const fieldscript::Inventory &inventory() const { return inv_; }
    const fieldscript::Words &words() const { return words_; }
    fieldscript::Words &words() { return words_; }
    // PARTY_MERGE (0x3d457c) -> GameClass::MargePartyData @ 0x3e33d0.
    // GameClass::GetMemory @ 0x3e3b5c / SetMemory @ 0x3e3b14 (index 0..4,
    // InitGameData: 10 each; SetMemory clamps to 10..255). GetReferenceParty
    // type 7; the item menu's capacity (MenuClass::DrawItem / ItemFunc).
    int Memory(int i) const { return i >= 0 && i < 5 ? inv_.memory[static_cast<size_t>(i)] : 0; }
    // ENTRY_SET (0x3d3104): InitEntryPartyMember @ 0x3bd00c clears the
    // 24-bit mask GameClass+0x2172c, AddEntryPartyMember @ 0x3bd04c sets a
    // member's bit (ids >= 0x18 rejected). Read by GameClass::MakeEntryList
    // (the party formation screen's candidates).
    uint32_t entry_mask() const {
        return static_cast<uint32_t>(entry_[0]) | static_cast<uint32_t>(entry_[1]) << 8 | static_cast<uint32_t>(entry_[2]) << 16;
    }
    // The GameClass party fields as the verified party functions see them.
    party::Table PartyTable() const {
        auto *self = const_cast<EventSystem *>(this);
        return {&self->party_no_, self->party_slots_.data(), self->entry_.data()};
    }
    const fs::EventData *FindEvent(int id) const;

    // Start event `id` at `line` in its own context (no-op if that event is
    // already running). `async`: a parallel event, which never blocks the
    // player or other events.
    bool Start(int id, int line, const char *why, bool async = false, bool quiet = false);
    // A synchronous (non-parallel) event is running: the player waits.
    bool Running() const;
    int running_id() const;  // the first such event, or -1
    // FieldClass::GetCurrentEventInfoLine @ 0x3cf810 (which 3), GetPrevEvent
    // InfoID / Line @ 0x3cf878 / 0x3cf904 (5 / 6), GetRootEventInfoID / Line
    // @ 0x3cf978 / 0x3cf9f4 (7 / 8) of event `id`'s info stack: depth d ->
    // frame max(d - 1, 0) / max(d - 2, 0) / max(d - 11, 0) (the running
    // event's count excludes its live frame, a parked one's includes it, so
    // both reduce to these indices).
    // GetEventBootCondition @ 0x3c10d4 / header bytes, by event id.
    void Stop();

    // One 30 Hz tick, FieldClass::MoveEvent() @ 0x3d2344: every event in
    // index order (map events, then the chapter's common events) first
    // boots if it is auto / parallel, idle and its appear conditions hold
    // (CheckStartEvent @ 0x3d1b14), then runs until a wait, its end or a map
    // change (MoveEvent(int, bool) @ 0x3d23d8). A synchronous event that is
    // still running holds every later synchronous one; parallel ones always
    // run.
    void Tick(EventHost &host);
    // FieldClass::CheckRangeEvent @ 0x3b528c (VERIFIED, game/field_eventvm.cpp): the player-cell range
    // triggers, MoveMainProcess's step right before MoveEvent.
    void CheckRangeEvent(EventHost &host);
    bool EventActive(EventHost &host, int id);  // FieldClass::CheckEventActive(int) @ 0x3d20e0
    const fieldev::State &VmState() const { return ev_; }
    // FieldClass::CallItemEvent (VERIFIED, game/field_fx.cpp) on the event VM: a field spell's item event.
    void CallItemEvent(EventHost &host, const uint8_t *fconst, int32_t item);  // FieldClass+0xf3d0.. (IsMovePlayerActive's stacks)
    int ResultCommonEvent(EventHost &host, int id);  // FieldClass::GetResultCommonEvent(int) @ 0x3d203c
    // The same answer with the event VM's and the variables' state put back afterwards (Milestone 145: the menu's Save at its opening;
    // the original asks from its draw, which the logic tick does not see -- the field tick trace's 0xe9ac).
    int PeekCommonEvent(EventHost &host, int id);

    uint64_t lines_executed() const { return lines_executed_; }
    // Every script line run: its event's index, id, the line (the event sweep's coverage).
    void set_line_observer(std::function<void(int32_t, int32_t, int32_t)> f) { on_line_ = std::move(f); }
    void set_chapter(int chapter) { vs_.chapter = chapter; }  // GameClass+0x19fe0
    int chapter() const { return vs_.chapter; }
    void set_language(int language) { vs_.language = language; }  // GameClass+0xc
    int Rand(int n);

private:
    // The event VM (FieldClass+0xf3d0..+0xf498, game/field_eventvm.h) and its event index -> data table (map
    // events, then the chapter's common events).
    fieldev::State ev_;
    std::vector<const fs::EventData *> index_;
    fieldev::Result *res_ = nullptr;  // the block Exec fills (MoveScript's int *)
    // Log bookkeeping per event index ("event: start / end" lines).
    struct Track {
        bool running = false, quiet = false;
        uint64_t lines = 0;
        std::string why;
    };
    std::vector<Track> track_;
    struct VmHost;
    void TriggerWait(int32_t kind, int32_t counter);
    int EventIndex(int id) const;
    void LogEnds();
    std::set<int> booted_;  // auto / parallel events already logged on this map
    // One MoveScript line: fills *res_ (mode / goto / if / call / wait). Returns false when it waits.
    bool Exec(EventHost &host, const std::vector<uint8_t> &l);
    void LogScript(EventHost &host, const uint8_t *line);
    bool ExecVar(const std::vector<uint8_t> &l, fieldev::Result &r);  // game/field_var.cpp's opcodes
    void Unsupported(int op);

    const std::vector<fs::EventData> *map_events_ = nullptr;
    const std::vector<fs::EventData> *common_ = nullptr;
    const fs::MapInfo *map_info_ = nullptr;
    bool no_encounters_ = false;
    bool cheat_no_random_ = false;  // (T50)
    EventHost *host_ = nullptr;  // for GetReference kinds the field answers
    int SubReference(int kind, int a, int b, int c) const;  // the reference kinds GetReference tail-calls
    mutable std::set<std::string> logged_lines_;            // GameClass::_sprintf messages already printed
    bool halt_ = false;  // MAP_CHANGE: stop all scripts this tick

    // FieldClass+0xe464..+0xf2cc (the pseudo variable words, the six-group flag / variable banks), +0xdc36,
    // GameClass+0x19fe0 / +0xc / +0x1a174 / +0x3447c (game/field_var.h).
    mutable fieldvar::State vs_;
    struct VarHost;
    mutable std::set<int> unsupported_logged_;
    bool trace_ = false;
    // GameClass+0x21424 / +0x21428 / +0x2172c: the party in use, the 3 x 8
    // party slots and the entry bits (game/field_party.h; Milestone 59).
    int32_t party_no_ = 0;
    std::array<int32_t, party::kParties * party::kSlots> party_slots_{};
    std::array<uint8_t, 3> entry_{};
    std::array<std::string, kMaxMembers> names_;
    fieldscript::Inventory inv_;  // GameClass+0x21420..0x25358 / +0x4deb4: the bags, gil, learned tables
    fieldscript::Words words_;    // the FieldClass words MoveScript stores
    struct ScriptHost;
    uint64_t lines_executed_ = 0;
    std::function<void(int32_t, int32_t, int32_t)> on_line_;
};

}  // namespace ffd::game
