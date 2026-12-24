// battle_system.h -- ENCOUNT battles (BattleClass stand-in driven by the real
// battle data).
//
// What is data-exact: the formation (form.bin via LoadFormation @ 0x3aba3c:
// monsters, their screen positions, no-escape flag, battle script id), the
// monster records (boot_data.dat via LoadMonsterData @ 0x3df604: level, HP,
// gil, EXP, attack, hits, accuracy, defence, agility, image / palette),
// enemy names (system_message.dat table 12), party names (table 4), the
// battle backgrounds (btlbg<n>_0.dat), monster sprites (mon<image>_<pal>.dat,
// ReadEnemyImage @ 0x3990a0) and character battle sheets
// (fldchr<image>_<pal>_1.dat, GameClass::LoadCharaImage: five 50 x 48 poses
// -- stand, ready, attack, down, cheer).
//
// Decompiled rules: the surprise roll (InitBtlStatus @ 0x399ac8: preemptive
// strike / back attack / sneak attack from Rand(256) against the party and
// enemy levels), the opening gauges (SetStartATB @ 0x39a350), each actor's
// wait relative to the party's average agility (InitBaseTimer / CalcMyTimer
// @ 0x38a830) and counterattacks (CheckCounter @ 0x38ed3c, banner 314).
// What is reconstructed, not decompiled: BattleClass's scheduler
// (BattleScadule*), damage formulas, the battle script VM (bsc.dat), magic,
// abilities, items and job stats. The port runs an FF-style active-time
// battle: a ready party member opens the command window (Attack / Defend /
// Run), enemies attack a random living member. Party stats are level-based placeholders until
// GameClass::SetMemberStatus / GetLvParam are decompiled. Scripted battles
// (battle_script != 0, e.g. the Prologue sparring match) cannot end the game:
// a defeat there returns to the story like a victory.
//
// This software may be modified and distributed under the terms of the MIT license.

#pragma once

#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "fs/battle_data.h"
#include "fs/item_data.h"
#include "game/field_script.h"
#include "game/asset_override.h"
#include "game/game_core.h"
#include "game/member_ability.h"
#include "game/battle_formula.h"
#include "game/battle_core.h"
#include "game/text_host.h"
#include "game/party_right.h"
#include "game/field_load.h"
#include "game/field_party.h"
#include "game/start_data.h"
#include "game/text_host.h"

namespace ffd::game {
namespace menucls {
struct Ctx;
}

class EventSystem;
struct LiveBtlHooks;

// A member's MEMBER_STATUS record decoded for display and logs (BattleSystem::View). The records themselves
// (GameClass+0x1a180, BattleSystem::Record) are the members' only state (Milestone 89).
struct PartyMemberState {
    int member = -1;
    int level = 1;
    int hp = 0, max_hp = 0;
    // ATK / DEF / ACC / EVA as GameClass::SetMemberEquipStatus @ 0x3e4040
    // keeps them (MEMBER_STATUS +0x20c / +0x214 / +0x210 / +0x218): what
    // CalcPhysicAttackDmg uses. view_attack is the menu's Attack figure
    // (CalcViewAtc @ 0x3e672c).
    int attack = 0, defence = 0, agility = 0, accuracy = 0;
    int evasion = 0, view_attack = 0;
    int mp = 0, max_mp = 0;
    // STR AGI VIT INT MND (GameClass::SetJobStatus; 0 = not computed yet).
    // `agility` above is the ATB value derived from agility_stat.
    int strength = 0, agility_stat = 0, vitality = 0, intellect = 0, spirit = 0;
    bool back_row = false;   // menu Row (GameClass member row flag)
    // CheckCounter @ 0x38ed3c: Rand(100) < MEMBER_STATUS+0x13c counters a
    // physical hit. +0x13c is passive term 1, rebuilt by RecalcStats
    // (SetMemberEquipStatus -> SetMemberPassiveAbility, member_ability.cpp).
    int counter_rate = 0;
    // MEMBER_STATUS +0x302 set-ability slot count and +0x304 s16[6] slots
    // (AddMemberSlotAbility: an ability id, later slots of a multi-slot
    // ability hold -1, -2, ...). slots_set: false until ReadStartData's
    // AddMemberSlotAbility pass ran (saves before format 8).
    // MEMBER_STATUS +0x120 condition bits (0x80 KO, 0x40 stone, ...).
    uint32_t condition = 0;
    bool slots_set = false;
    int slot_count = 0;
    std::array<int, 6> slots{};
    int exp = 0;             // total EXP (GameClass::AddExp; levels from boot_data.dat)
    // Equipped item ids (fs::EquipSlot order; 0 = none). Starting gear from
    // chara_set.dat; ATK / DEF / accuracy follow it (RecalcStats).
    std::array<int, 5> equip{{0, 0, 0, 0, 0}};
    // MEMBER_STATUS +0x5c learned magic (256 bits), +0x9c learned abilities
    // (128 bits): ReadStartData seeds them from chara_set.dat section 1
    // (LearnMagic / AddMemberSlotAbility); MAGIC_CONTROL / ABILITY_CONTROL
    // change them. +0xc0 JP (AddJp @ 0x3e7024: clamped 0..255).
    std::array<uint8_t, 32> magic_bits{};
    std::array<uint8_t, 16> ability_bits{};
    int jp = 0;
    // +0x34 job (ReadStartData from chara_set.dat; ChangeJob). -1 = not set
    // yet (the starting job from chara_set.dat).
    int job = -1;
    // +0xc4 + job: s8 job levels, +0xec + 2 job: s16 job points
    // (GetReferenceChara type 1). InitGameData leaves them 0 (checked under
    // emulation). PARITY-TODO(the job-level / job-point writers, not
    // located): they stay 0.
    std::array<int, 24> job_level{};
    std::array<int, 24> job_point{};
};

struct BattleSetup {
    // Milestone 104: BattleClass's words as the VERIFIED FieldClass::ScriptEncount / LoadFormation leave them
    // (game/field_load.h): the formation, the background image / palette, the BGM, the flags, the enemies, the script.
    fieldload::Encount enc;
    std::array<int, 5> party{{0, -1, -1, -1, -1}};
    std::array<std::string, 5> names;  // display names (NAME_INPUT), "" = default
    bool random_encounter = false;
    int32_t scenario = 0;        // GameClass+0x19fe0 (the battle trace)
    bool from_white = false;     // after the field's encounter effect (it ends on white)
};

enum class BattleResult : uint8_t { None, Victory, Escaped, Defeat };

class BattleSystem {
public:
    // The size in a main.obb image's header: the logic's (never the i-mode replacement's).
    static bool AndroidImageSize(GameCore &game, const std::string &name, int *w, int *h);
    ~BattleSystem();

    // form.bin / boot_data.dat (formations, monsters, the level table) and
    // the effect sounds, once. Start calls it; the field calls it on entry so
    // member stats come from the level table before the first battle.
    bool LoadData(GameCore &game, std::string *error);
    // The bag the battle Item command uses (the script state's inventory).
    void SetBag(EventSystem *bag) { bag_ = bag; }
    const EventSystem *bag() const { return bag_; }
    const fs::ItemTable &items() const { return items_; }
    const fs::MagicData *Magic(int id) const { return magic_.Get(id); }
    // The spells of magic command `command` (GameClass::MakeList_Mgc @
    // 0x3e2820: every magic of the command ability's schools, +0x20 mask, that
    // the member can use).
    // GameClass::SetJobStatus(m, false) (VERIFIED) on the member's record: level + equipment -> max HP / MP, stats.
    void RecalcStats(int member);
    // MoveScript's member calls (game/field_script.h kEquip / kUnEquip / kChangeJob, kInitAbilitySlot,
    // kSetMemberEquipStatus) on the records and the event system's bag.
    // (strong, T150: after kChangeJob the verified MenuClass::SetEquipStrong too -- the Job page's change, its optimal equipment)
    bool MenuMemberCall(fieldscript::Fn f, int a, int b, int c, const std::array<int, 8> &party,
                        fieldscript::Inventory &inv, bool strong = false);
    void InitAbilitySlot(int member);
    void RefreshEquipStatus(int member);
    const uint8_t *LevelRecords() const { return abil_.levels.data(); }  // [GameClass+0x213f8]
    // The member's job (+0x34).
    int JobOf(const PartyMemberState &s) const { return s.job; }
    // Load form.bin / boot_data.dat once (lazy). False = data missing.
    bool Start(GameCore &game, const BattleSetup &setup, std::string *error);
    // One 30 Hz tick; false once the battle has finished (fade-out done).
    bool Tick(GameCore &game);
    void Draw(GameCore &game, float alpha) const;

    // The battle sweep (tests; game/battle_sweep.cpp): the plan's battles, traced, without drawing.
    void RunSweep(GameCore &game, const char *plan, const std::vector<uint8_t> &form);

    bool active() const { return active_; }
    BattleResult result() const { return result_; }
    // The main mode EndBattle (VERIFIED) left the battle for (GameClass::ModeChange's argument): 1 the title (BattleScaduleLose:
    // +0x8bb0 = 1 unless ENCOUNT's flag 2 is set).
    bool game_over() const { return end_mode_ == 1; }
    // BattleClass +0x7dec (GameClass+0x4cb6c) as the last battle left it: 0x100 won, 0x200 lost, 0x400 escaped.
    void WeakenEnemies(int hp, int party_hp);  // (the scenario replays: battle_sweep.cpp; the trace records every word)
    void SetEndWord(uint32_t w);  // (the event sweep: a battle that was not fought)
    void MaxStatForTest();
    void ActWordsForTest(const char *spec);
    void EffectAtForTest(const char *spec);  // (T180 test hook: FFD_BTL_EFFECT_AT)
    void ActWordsAtForTest(const char *spec);  // (T146 test hook: FFD_BTL_ACTWORD_AT)  // (T141 test hook: FFD_BTL_ACTWORD)        // (M193's test hook: FFD_BTL_MAXSTAT)
    int32_t EndWord() const { return btl_ ? ability::S32(btl_->b.data() + 0x7dec) : 0; }

    // MoveScript opcode 0x13 RECOVER (ability::EventRecover, VERIFIED) on the
    // field party `party` (roster ids, -1 empty): `member` or -1 for all.
    void EventRecover(int member, const std::array<int, 8> &party);
    // A GameClass image for the menu's verified code (game/menu_class.h): the item / spell tables, party 0 = `party`
    // (roster ids, -1 empty) with those members' MEMBER_STATUS images (+0x1f0 / +0x1f4 max HP / MP, +0x204 / +0x208
    // INT / MND from the records). Null before the battle data is loaded.
    std::unique_ptr<ability::GameState> MenuState(const std::array<int, 8> &party);
    // A MenuState session's records back into the live ones (the members the menu changed).
    void TakeMenuRecord(const ability::GameState &g, int member) { Record(member) = g.roster[static_cast<size_t>(Clamp(member))]; }
    // The MEMBER_STATUS records (GameClass+0x1a180, 0x4c4 bytes each): the members' only state. New Game fills them
    // as the original does (NewGameRecords: InitGameData's member part, then ReadStartData on chara_set.dat).
    const ability::GameState *LiveState() const { return live_g_.get(); }  // the records and the tables (null before LoadData)
    ability::MemberImage &Record(int member) { return live_g_->roster[static_cast<size_t>(Clamp(member))]; }
    const ability::MemberImage &Record(int member) const { return live_g_->roster[static_cast<size_t>(Clamp(member))]; }
    const std::array<ability::MemberImage, ability::kRosterSize> &records() const { return live_g_->roster; }
    int32_t member_count() const { return live_g_->member_count; }
    // GameClass::GetItemData(int) @ 0x3e78a0: the 0x60-byte record for id < 0x280 (unsigned), else null.
    int AutoItemKey(int item, int who = -1) const;
    bool AutoTargets() const { return live_ && btl_ && btl_->b[0x6e0d] && btl_->b[0x7c4c]; }  // (a target is being chosen)
    int AutoPage() const { return live_ && btl_ && btl_->b[0x6e0d] ? ability::S32(btl_->b.data() + 0x6e18) : -1; }  // (1 the commands, 3 the items)
    bool AutoBoss() const { return auto_boss_; }  // (the formation switches Auto off: a boss, nobody runs)
    int64_t AutoParty() const {  // (the same: the party's HP, all together)
        int64_t n = 0;
        for (const auto &a : actors_) n += a.enemy ? 0 : std::max<int64_t>(a.hp, 0);
        return n;
    }
    int64_t AutoFoes() const {  // (the same: the enemies' HP, all together)
        int64_t n = 0;
        for (const auto &a : actors_) n += a.enemy ? std::max<int64_t>(a.hp, 0) : 0;
        return n;
    }
    bool AutoLow(int percent) const {  // (the same: a member below so much of his HP)
        return std::any_of(actors_.begin(), actors_.end(), [&](const auto &a) { return !a.enemy && a.hp > 0 && a.hp * 100 < a.max_hp * percent; });
    }
    int AutoDown() const {  // (the same: the first member who is down, -1: nobody)
        const auto it = std::find_if(actors_.begin(), actors_.end(), [](const auto &a) { return !a.enemy && a.max_hp > 0 && a.hp <= 0; });
        return it == actors_.end() ? -1 : static_cast<int>(it - actors_.begin());
    }
    const uint8_t *ItemRecord(int32_t id) const {
        return static_cast<uint32_t>(id) < 0x280u && abil_.items.size() >= (static_cast<size_t>(id) + 1) * 0x60
                   ? &abil_.items[static_cast<size_t>(id) * 0x60]
                   : nullptr;
    }
    // GameClass::IsAbilityLearn(int member, int ability) @ 0x3e4e40 (VERIFIED, battle_script.cpp) on the live records.
    bool IsAbilityLearn(int32_t member, int32_t ability);
    // An s32 of a record (0 / nothing outside the roster).
    int32_t MemberWord(int member, size_t off) const {
        return member >= 0 && member < ability::kRosterSize ? ability::S32(&Record(member)[off]) : 0;
    }
    void SetMemberWord(int member, size_t off, int32_t v) {
        if (member < 0 || member >= ability::kRosterSize) return;
        if (off & 2) {  // (an s16: --member-word's equipment slots)
            Record(member)[off] = static_cast<uint8_t>(v), Record(member)[off + 1] = static_cast<uint8_t>(v >> 8);
        } else {
            ability::W32Le(&Record(member)[off], static_cast<uint32_t>(v));
        }
    }
    // GameClass::InitGameData's member part + GameClass::ReadStartData (VERIFIED, game/start_data.cpp) on
    // chara_set.dat; `names` = the default member names (the Java side's table). False without the data.
    void SetRecordName(int member, const std::string &name);  // MEMBER_STATUS +0 (Milestone 221: a default name in the new language)
    bool NewGameRecords(GameCore &game, const start::StartWords &w, const std::vector<std::string> &names);
    // GameClass::AddJp(member, jp) @ 0x3e7024 (VERIFIED).
    void AddJp(int member, int jp);
    // A member's record decoded (read only).
    PartyMemberState View(int member) const;
    const ability::Tables *tables() const { return &abil_; }
    // Load: the saved records; for the port's oldest save files (save_data.h), records rebuilt from their member fields.
    void SetRecords(const std::array<ability::MemberImage, ability::kRosterSize> &records, int32_t count) {
        live_g_->roster = records;
        live_g_->member_count = count;
    }
    void MigrateMembers(const std::deque<PartyMemberState> &states);
    // The member's battle stand pose centred at (cx, cy) (the field menu's
    // portraits use the battle art, i-mode or Android).
    void DrawPortrait(GameCore &game, int image, float cx, float cy, float scale, int palette = 0);
    bool paused() const { return paused_; }

private:
    friend struct LiveBtlHooks;
public:
    void BindFieldParty(const party::Table &t, party::Members *m) {
        field_party_ = t;
        field_members_ = m;
    }
    // Milestone 60: the field's script flags the battle scripts read and write (BSC_GetFlag / SetFlag
    // kinds 3 / 4: FieldClass::IsFlagEnabled / SetFlag on flag types 2 / 4).
    void BindFieldFlags(std::function<bool(int, int)> get, std::function<void(int, int, bool)> set) {
        field_flag_get_ = std::move(get);
        field_flag_set_ = std::move(set);
    }
    // Milestone 66: the message tags' field sources (GameClass::StrParseMessageOneLine: <tmpN> =
    // FieldClass::GetVariable(2, N), <chaN> = the member's name).
    void BindFieldText(std::function<int32_t(int32_t, int32_t)> variable, std::function<std::string(int32_t)> name) {
        field_variable_ = std::move(variable);
        field_member_name_ = std::move(name);
    }

    LiveTextHost TextHost(const GameCore *game, btl::Battle *bt) const;
    std::string ProbeText(int table, int id);
    btl::Battle *ProbeImage() { return btl_.get(); }
    std::function<void()> sweep_probe_;  // tests: called in each battle of a sweep after its first step (game/text_probe.cpp)

private:
    friend struct BattleGfx;
    // Milestone 57: the live battle. BattleClass::BattleScene (VERIFIED) runs once per tick on
    // the image InitBtl built; LiveBtlHooks is its callee layer (the port-owned menu store, the PC
    // input, the presentation reports). TickLive mirrors the image into the display records.
    struct LiveDel {
        void operator()(LiveBtlHooks *p) const;
    };
    std::unique_ptr<LiveBtlHooks, LiveDel> live_;
    std::vector<uint8_t> btl_store_;     // the menu windows / widgets / lists / objects
    std::array<int32_t, ability::kMaxItems> bag_start_{};  // the bag when the battle began
    std::vector<int32_t> prev_hp_;       // per BTLACT slot, for the damage reports
    void CheatRewards(GameCore &game);  // T50 (Milestone 161): the Cheat tab's multipliers on the drop totals
    int32_t win_exp_total_ = -1;         // the drop EXP at +0x6dfc = 3 (before WinRewardStep)
    int32_t end_state_ = 0;              // the last +0x6dfc >= 3 (3 win, 4 lose, 5 escape)
    bool ended_ = false;                 // GameClass::ModeChange came
    bool menu_prev_ = false;
    bool active_noted_ = false;
    int32_t page_prev_ = 0;
    int last_src_ = -1;                  // the last scheduled actor (the damage reports)
    void StartLive(GameCore &game);
    bool TickLive(GameCore &game);
    void ProbeTargets(const char *path);
    void FinishLive();
    void SyncLive(GameCore &game);
    int ActorOfSlot(int slot) const;
    // Milestone 58: the presentation pieces BattleGfx (the VERIFIED btl::BattleSceneDraw's callees) draws.
    void DrawBackground(GameCore &game, float dx, float dy, float zoom, float a) const;
    // Milestone 91: an actor drawn from its sprite object's verified animator (false: no anime data).
    bool DrawActorAnime(GameCore &game, size_t i, float alpha) const;
    void DrawMenuList(GameCore &game, int k, float x, float y, float w, float h) const;
    // (Milestone 142 / 143, T22) the command window in the bottom row: its rows at the windows' own lines (y0 = the 640 x 384 frame's
    // top in the view), up to the view's bottom; need = the width its longest text asks for.
    bool auto_boss_ = false;
    void DrawCommandColumn(GameCore &game, float x, float y0, float w, float bottom) const;
    // (Milestone 195, T132) the command window's width for the acting member's turn (decided when its list opens; see the definition)
    float CommandFit(GameCore &game, float bar_h, float room) const;
    bool CommandOpen() const;
    // PARITY: ENHANCEMENT (Milestone 144, PHASE2.md T22 / T21) a list page (spells, items, the hands) inside the bottom bar
    void DrawBarList(GameCore &game, int k, float x, float top, float w, float bottom, float oy) const;

    struct Actor {
        bool enemy = false;
        // The Android monster image's logical size (MtxTexture +0x38 / +0x3c as LoadTextureFromICPBuffer stores them:
        // the ICP header's +4 / +6, an INP's PNG size): GetTexture's answer to SetBtlEnemyModel. 0: unknown.
        int android_w = 0, android_h = 0;
        int id = 0;              // monster id or party member id
        int slot = -1;           // its BTLACT (0..4 the party slots, 5..12 the monsters)
        std::string name;
        int hp = 0, max_hp = 0;
        int attack = 0, defence = 0, agility = 0, accuracy = 90;
        int level = 1;
        int gauge = 0;           // 0 .. kGaugeFull
        int prev_gauge = 0;      // at the start of the tick (drawn interpolated)
        bool defending = false;
        // ATB (BTLACT +0x408 counter, +0x40c wait, +0x13c wait percentage).
        int atb_counter = 0, atb_wait = 1, atb_pct = 100;
        bool back_row = false;   // party: menu Row (half physical damage dealt / taken)
        float x = 0.f, y = 0.f;  // layout position (sprite centre / feet)
        const LoadedTexture *tex = nullptr;
        bool chara_sheet = false;  // 5-pose 50 x 48 sheet
        // i-mode walking sheet (5 x 6 cells of 16 x 24, asset_override.h):
        // its side views face left, so the party uses them as they are and
        // human enemies on the left are mirrored.
        bool imode_sheet = false;
        // PlayAttackEffect @ 0x3a3de8: EffectPlay(4, weapon hit effect - 1):
        // the weapon item's u16 at record +0x30 (boot_data.dat item table) is
        // 5 for daggers, 3 for swords; bare hands and monsters use effect 0.
        int exp = 0, gil = 0;
        // BTLACT +0xb4 (KO 0x80, stone 0x40, ...), read back from the live
        // BattleClass image with HP / max HP (PullActors).
        uint32_t status = 0;
        // Down: no HP, or KO / stone (+0xb4 & 0xc0, as AddStatus / DeadBtlCharacter set).
        bool alive() const { return hp > 0 && !(status & 0xc0u); }
    };
    // The menu phase SyncLive reads off the live image (+0x6e0d / +0x6e18 / +0x7c4c, +0x6dfc).
    enum class Phase : uint8_t { Intro, Active, Command, Target, ItemList, MagicList, Result };

    Actor PartyActor(GameCore &game, int member, int slot, const std::string &name);
    const LoadedTexture *Texture(GameCore &game, const std::string &name);
    // A chara's battle look: the i-mode walking sheet for fldchr<image>_0
    // when i-mode art is on, else the Android 5-pose battle sheet.
    void SetCharaLook(GameCore &game, Actor &actor, int image, int palette = 0);
    static int GaugeOf(const Actor &a);
    int atb_base_ = 1, atb_speed_ = 48;  // InitBaseTimer (+0x7e8c), speed (+0x7de0)
    // InitBtlStatus @ 0x399ac8 (surprise roll) / SetStartATB @ 0x39a350 /
    // InitBaseTimer + CalcMyTimer @ 0x38a830 (wait per actor).
    // BattleClass::InitBtl @ 0x383e2c (VERIFIED, btl::InitBtl) on the live image: the formation,
    // the party slots, the ENCOUNT bits and the config go in; the actors' gauges, agility and
    // the surprise bits come back.
    void InitBattleImage(GameCore &game, const BattleSetup &setup,
                         const std::vector<fs::FormationEnemy> &placed);
    // Battle-effect sounds (btlefc_sp.dat sound tables).
    void ShowMessage(const std::string &text, int ticks);
    std::vector<size_t> Living(bool enemies) const;
    void DrawWindow(float x, float y, float w, float h) const;
    mutable GameCore *game_for_box_ = nullptr;  // (Draw's game: i-mode's box needs its icon sheet)

    // Data (loaded once).
    bool data_loaded_ = false;
    fs::MonsterTable monsters_;
    fs::LevelTable levels_;
    fs::ItemTable items_;
    fs::MagicTable magic_;
    // BattleClass images for battle_core.cpp: actors -> BTLACT slots (party
    // 0..4, enemies 5..12), MEMBER_STATUS images of the party in btl_g_.
    int BtlSlot(size_t actor) const;
    // The live battle state: BattleClass + BTLACT[13] in btl_, built once in
    // Start (PrepareBattleImage, then btl::InitBtl through InitBattleImage);
    // the actors' HP / max HP / +0xb4 / MP are read back from it (PullActors).
    void PrepareBattleImage();
    void PullActors();
    void EnemyDown(const Actor &e);  // the drop totals after DeadBtlCharacter (log)
    std::unique_ptr<ability::GameState> btl_g_;
    // The field's party table (GameClass+0x21424..; game/field_party.h) and its member fields:
    // FieldClass::SetPartyMember's guest joins write it.
    party::Table field_party_{};
    party::Members *field_members_ = nullptr;
    std::function<bool(int, int)> field_flag_get_;
    std::function<void(int, int, bool)> field_flag_set_;
    std::function<int32_t(int32_t, int32_t)> field_variable_;
    std::function<std::string(int32_t)> field_member_name_;
    std::vector<uint8_t> bsc_;  // main.obb bsc.dat (BufferControl on GameClass+0x4df38)
    // Milestone 93: the live effects' lifetimes (effect address -> ticks seen, length) and the counts the log reports.
    std::map<uint64_t, std::pair<int, int>> efc_live_;
    int efc_ended_ = 0, efc_exact_ = 0, efc_short_ = 0;
    std::vector<uint8_t> btlefc_;  // main.obb btlefc_sp.dat ([GameClass+0x4dea8]: the battle effects, Milestone 93)
    std::vector<uint8_t> btlanm_;  // main.obb btlanm_sp.dat ([GameClass+0x4dea0]: the battle models' animation table)
    std::unique_ptr<btl::Battle> btl_;
    // The sprite objects (13 x 0x200) and the menu widgets btl_->mem maps.
    std::vector<uint8_t> btl_objs_, btl_menu_;
    // Milestone 91: the objects' drawn positions (+0xb8 / +0xbc) at the start of the tick (the render interpolation),
    // BattleDraw's back-attack mirror (Flip(1), Translate(-490)) and the draw-state check's counters
    // (FFD_DRAW_CANARY=1: the renderer drops the flip; the check must fail).
    std::vector<float> obj_prev_;
    mutable bool draw_mirror_ = false;
    mutable float draw_tx_ = 0.f;
    // PHASE2.md T36 (Milestone 157): the party's draw shift this frame and its check (game/party_right.h); the owner of a sprite
    // object (a member's / an enemy's), of an effect (its base / target objects) and of a mark at (x, y) (the nearest actor's place).
    mutable t36::Shift t36_;
    // (*at: the owner's drawn x, the anchor of an owned draw)
    t36::Owner ObjOwner(uint64_t obj, float *at = nullptr, float *half = nullptr) const;
    t36::Owner NearOwner(float x, float y, float *at) const;
    // Milestone 97: the actors the verified sprite pass drew this frame (MtxSpriteManager's object nodes); DrawActors
    // draws only the rest (the port's fallback art for an actor without a verified animator).
    // B6 (Milestone 99): the full-screen fills (fades) of the last two ticks, in draw order (render interpolation)
    mutable uint64_t fills_tick_ = ~0ull;
    mutable std::vector<uint32_t> fills_cur_, fills_prev_;
    // T130 (Milestone 192): each party row's gauge cell turn (0 = the gauge; then the bad statuses' turns) and the tick (age_) it began
    struct StatusTurn {
        int turn = 0, start = 0, member = -1;
        std::vector<int32_t> icons;  // the turn's content, fixed as it begins
        int32_t msg = -1;
        std::vector<int32_t> buffs;  // (T141: a buff turn's marks, fixed as it begins)
    };
    mutable std::array<StatusTurn, 8> status_turn_{};
    mutable std::vector<int32_t> gauge_cur_, gauge_prev_;  // the gauges' lengths, this tick's and the last one's
    mutable uint64_t efc_variants_ = 0;                    // the effect layers drawn in a colour variant
    mutable uint64_t bg_effects_ = 0;                      // the frames a background effect was drawn in
    mutable size_t fills_n_ = 0;
    mutable int efc_images_ = 0;  // effect images drawn this frame (the draw-state check)
    mutable long efc_img_total_ = 0, efc_frames_ = 0, efc_miss_ = 0, efc_bad_ = 0;
    mutable long draw_checks_ = 0, draw_bad_ = 0, draw_flipped_ = 0, draw_monsters_ = 0, draw_cursors_ = 0;
    std::string SpellName(const GameCore &game, int spell) const;
    bool ChoosingCommand() const {
        return phase_ == Phase::Command || phase_ == Phase::Target || phase_ == Phase::ItemList ||
               phase_ == Phase::MagicList;
    }
    EventSystem *bag_ = nullptr;
    std::vector<size_t> Party() const;
    // GameClass tables for member_ability.cpp (boot_data.dat).
    ability::Tables abil_;
    bool sweep_confirm_ = false;  // (RunSweep: Confirm is pressed in this tick)
    std::string sweep_trace_;  // (RunSweep: the battle's trace file)
    int trace_battles_ = 0;  // (FFD_BTL_TRACE's "@")
    std::function<int(std::FILE *, int)> sweep_step_;  // (RunSweep: before step n; the auto button's state)
    int looks_step_ = 0;  // (test hook FFD_BTL_LOOKS)
    std::vector<uint8_t> weapon_fx_;  // GameClass+0x4df78 (boot_data.dat's section [0x30]): IsWeaponAnimeSetOK's table
    bool abil_ok_ = false;
    std::vector<uint8_t> chara_set_raw_;  // main.obb chara_set.dat (ReadStartData's input)
    static int Clamp(int member) { return member >= 0 && member < ability::kRosterSize ? member : 0; }
    // The GameClass state party growth reads: tables, bag, party-wide bits,
    // learned jobs, the forced stats.
    void FillGrowth(ability::GameState &g) const;
    // The live GameClass image (the records) with FillGrowth's words refreshed from the field state.
    ability::GameState &Live();
    // The member as SetMemberEquipStatus leaves it (a copy of the record, the passives / usable spells recomputed).
    std::vector<std::string> level_ups_;  // result window lines
    std::map<std::string, LoadedTexture> textures_;
    std::unique_ptr<ability::GameState> live_g_ = std::make_unique<ability::GameState>();

    // Battle state.
    bool active_ = false;
    bool scripted_ = false;
    bool lose_goes_on_ = false;  // +0x7dd4 bit 1 (ENCOUNT p6 bit 1)
    BattleResult result_ = BattleResult::None;
    int32_t end_mode_ = 0;       // EndBattle's ModeChange (0: the battle runs)
    Phase phase_ = Phase::Intro;
    int age_ = 0;              // ticks in the current phase
    const LoadedTexture *bg_ = nullptr;
    mutable int cmd_top_[2] = {0, 0};  // (Milestone 188: each command column's first shown row -- THE SCROLL RULE, padlist::ViewTop)
    mutable float row_room_ = 12.f;  // T28: this frame's room between texts and frames (BattleGfx::Layout)
    mutable float row_pad_ = 8.f, row_step_ = 20.f;  // T29: the bottom windows' first row under the border, their one step
    mutable float cmd_fit_w_ = 0.f;       // T132 (M195): the command window's width for the turn shown (0: no member's list yet)
    mutable float cmd_fit_widest_ = 0.f;  // ... the widest command's room it holds (text + shadow, + the triangle where it meets it)
    mutable int cmd_fit_actor_ = -1, cmd_fit_seq_ = 0;  // ... whose list decided it, and the turns counted (FFD_ROW_LOG "rowcmdfit")
    mutable bool cmd_fit_open_ = false;   // ... the list open on the last frame (a turn's list opens: the width is decided again)
    mutable int bar_wide_ = -1;       // T110 (M193): this battle's party window width -- 0 the guide's, 1 OPTION A (decided at its start)
    mutable float bar_elong_ = -1.f;  // ... and its longest enemy name (the merged window's count column)
    mutable std::string bar_help_;  // the VERIFIED DrawSkillInfoWindow's text this frame (the bar list's help line)
    mutable float draw_alpha_ = 1.f;  // the frame being drawn, between two ticks (the palettes' blend)
    std::vector<Actor> actors_;
    size_t cmd_actor_ = 0;
    int surprise_ = 0;               // +0x7de8 bits 1 / 2 / 4
    bool from_white_ = false;
    std::string counter_text_ = "Counter";
    std::string message_;
    int message_ticks_ = 0;
    // Config 2 at the battle's start: battle messages time factor, Cursor
    // location Remember (each member's command window reopens on its last
    // command, else on Attack).
    float message_scale_ = 1.f;
    bool remember_cursor_ = false;
    // T10 (Milestone 150): FFD_SETTING_LOG=1, what the Config's battle rows do, measured on the live image (tools/check_settings.py):
    // each party member's first full gauge, the gauges' steps while a list / target choice is open, each message's ticks.
    static bool SettingLogOn();
    void SettingLog();
    std::array<bool, 5> set_full_{};
    std::array<int, 5> set_from_{-1, -1, -1, -1, -1};
    bool set_hold_prev_ = false;
    int32_t set_page_ = 0, set_row_ = -1;
    std::vector<int32_t> set_counter_;
    int set_hold_ticks_ = 0, set_hold_moves_ = 0, set_msg_ticks_ = 0, set_msg_word_ = 0;
    int exp_won_ = 0, gil_won_ = 0;
    int exp_share_ = 0;              // EXP each standing member received
    // Sounds.
    mutable long particle_quads_ = 0, particle_miss_ = 0;  // MtxParticleManager::Draw's quads this battle
    // Start pauses (FieldClass::ModeBattlePause @ 0x3b34cc).
    bool paused_ = false;
};

}  // namespace ffd::game
