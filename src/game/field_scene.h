// field_scene.h -- FieldClass: the field (map) scene.
//
// Reconstructed from libjniproxy.so v1.2.0:
//   Title "New Game" (GameClass::TitleScene 0x3db154..0x3db590): StopBGM,
//     InitGameData, ReadStartData (chara_set.dat party), e3_param.dat, then
//     FieldClass::FieldMapStart(GameClass+0x1a0ac, true) @ 0x3afd10 ->
//     SetMapChange(0, map, -1, 0, 0, 0, false, wipe). InitGameData zeroes the
//     start map, so New Game opens map 0 of chapter 0: its range_in_always
//     event plays the opening story crawl (SENTENCE, msg0 #53) and warps on
//     through the opening events (map 101 ...).
//   FieldClass::SetMapChange @ 0x3afde4: stores (map, layer, x, y, dir) at
//     +0xc50..+0xc60 and switches the field mode; layer -1 means the map's
//     own start position (LoadMap @ 0x3b1bd4 -> InitPlayer(+0x198..+0x1a4)).
//     Scripts reach it through MAP_CHANGE (opcode 0x41) ->
//     SetMapChangeSelect(map, layer, x, y, dir). Town and castle entrances
//     on the world map are range_in_trigger events: VARIABLE_SET_LIST fills
//     work variables 0..8 (map, layer, x, y, dir, ...) and CALL common event
//     260, which ends in MAP_CHANGE with those variables.
//   FieldClass::LoadMap / LoadMapInfo -> fs/map_data.h; the event block that
//     follows -> fs/event_data.h; scripts -> game/field_event.h.
//   FieldClass::LoadChipImage @ 0x3bb5e0: "mc%d_%d.dat" (chip id, palette),
//     falling back to "mc%d_0.dat"; textures 108 / 109.
//   FieldClass::DrawMapChips @ 0x3bf1dc: 32 x 32 world pixels per cell; chip
//     column (id & 15), row (id >> 4) of a 16-wide grid.
//   FieldClass::CheckMovePass @ 0x3b6a14 -- VERIFIED in game/field_chara.cpp (M72; CheckMovePass() adapts it):
//     returns 0 pass, 1 blocked (terrain / static event), 2 blocked (chara).
//     Direction d = 0 up, 1 down, 2 left, 3 right. Leaving a cell needs bit d
//     of its chip pass mask (all directions if the cell flags have 0x2);
//     entering needs bit d ^ 1 of the destination chip's mask. Destination
//     flags (layer attr_b via s_AttributeEffectToFlags, else the chip's)
//     override: 0x2 always passes (bridges / stairs), 0x1 always blocks;
//     otherwise a static hit event (option bit 0) blocks. 0x200 blocks
//     everyone but the player. Finally any hit chara standing on (or walking
//     into) the destination cell on the same layer blocks with 2.
//     Loop layers (IsLayerLoopX/YEnable) wrap the destination.
//   FieldClass::GetLayerOfPosition @ 0x3b922c: on arrival the hero's height
//     layer follows the cell flags: 0x4 -> layer 0, 0x8 -> layer 1,
//     0x800 -> layer 2 (stairs and bridges between floor layers).
//   FieldClass::GetAppearEventDataOfPosition @ 0x3cfaa4: an event covers
//     [x, x+w) x [y, y+h) on its layer (+0x2e) when CheckEventAppear passes.
//   Message window (FieldClass::SetMessage / DrawMessage*): speaker name
//     (msg<N>.dat speaker record) and text, closed with Confirm.
//
//   Charas (FieldClass chara records, 64 x 0xc8 bytes at +0xc68): the hero
//     (id 0x7d = field_constant.dat[0x0b]) plus one per type-0 event.
//     CHARA_ACTION -> SetCharaEventActionStart @ 0x3b71a4 stores the command
//     bytes; SetNextCharaCommand @ 0x3b73c8 / SetCharaCommand @ 0x3b71f0 look
//     each up in the command table at 0x318d40 (0x44 x {cmd, info}):
//       info & 0xf         action: 0 params only, 1 turn, 2 walk one cell,
//                          4 hop, 5 wait ((info >> 12) & 0xf = length), ...
//       (info >> 4) & 0xff direction (CommandToMoveDir @ 0x3ba550): 0-3 up,
//                          down, left, right; 4-7 diagonals; 8 + n relative:
//                          turn left / right (table 0x798c0), back, forward,
//                          random, toward / away from the hero
//       (info >> 16) & 0xf speed change (5 = keep), cmds 0x80-0x8d set (even)
//                          or clear (odd) chara flags (0x318f60; 0x40 = hit).
//     CHARA_ACTION_WAIT -> IsEventActorActionActive(event); LOOK_CHARA_CHANGE
//     -> SetLookChara (camera target); CHARA_POSITION_CHANGE ->
//     SetCharaPosition; CHARA_SPEED_CHANGE (0xff = default),
//     CHARA_OFFSET_X / Y (pixels), CHARA_HIT_CHANGE.
//   YES_NO / DIVERGE (SetMessageYesNo / SetMessageDiverge +
//     StartMessageSelect): a choice window, Up / Down + Confirm, Cancel picks
//     the cancel entry.
//
// Port differences: native D-pad / stick movement (PadInput) instead of the
// touch "virtual pad"; walk speed 4 px per 30 Hz tick for every chara,
// rendered with sub-tick interpolation; the camera follows the look chara and
// snaps to *window* pixels. The field picks a zoom where every i-mode texel
// (16 px chips on 32 px cells) is a whole number of window pixels (view scale
// k/2, k = floor(2 * min(window_w / 640, window_h / 384))), on every map, which
// also shows ~15 rows like the i-mode phones instead of a cropped 12. Script-driven
// walks pass through obstacles (the original validates each step and skips
// blocked ones); PALETTE / FLASH / EFFECT are screen-space approximations of
// the palette and effect systems (SHAKE follows MoveShake). The map-change
// wipe (GameClass::SetWipe) is a short fade. Menu (Y / Tab) opens the main
// menu (game/field_menu.h); Start pauses the field.
//
// Random encounters are the original's script: common event 262 (auto)
// runs after each step the player walks (trigger 0x13 -> GetEventActiveState
// 3), counts steps, doubles the map's encounter ratio past 255 / ratio steps
// and rolls; on a hit it picks an encounter area that covers the hero by
// weight (map encount data, GetReference kind 18), the background from the
// cell's chip attribute and calls event 257 (SE 8, ENCOUNT). ENCOUNT plays
// the encounter effect (opcode 0x74; DrawEncountEffect) before the battle.
//
// This software may be modified and distributed under the terms of the MIT license.

#pragma once

#include "game/original_fixes.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "game/field_effect_live.h"
#include "game/field_load.h"
#include "game/field_mapdraw.h"
#include "game/field_minimap.h"
#include "fs/event_data.h"
#include "fs/field_constant.h"
#include "fs/map_data.h"
#include "game/asset_override.h"
#include "game/battle_system.h"
#include "game/field_menu.h"
#include "game/live_dialog.h"
#include "game/field_button.h"
#include "game/field_mapload.h"
#include "game/field_mode.h"
#include "game/field_chara.h"
#include "game/field_charact.h"
#include "game/field_charscript.h"
#include "game/field_scroll.h"
#include "game/field_event.h"
#include "game/field_fx.h"
#include "game/field_msg.h"
#include "game/field_name_input.h"
#include "game/field_sentence.h"
#include "game/field_trigger.h"
#include "game/event_sweep.h"
#include "game/field_view3d.h"
#include "game/field_window.h"
#include "game/game_core.h"
#include "game/mtx_anm.h"
#include "game/scenario_data.h"

namespace ffd::game {

constexpr int kPrologueChapter = 0;
constexpr int kPrologueWorldMap = 1;
constexpr int kCellPx = 32;          // DrawMapChips: lsl #5
constexpr int kChipGrid = 16;        // inner id & 15 / >> 4
constexpr int kHeroChara = 13;       // fldchr13_*: Sol (chara_set.dat member 0)

enum class Dir : uint8_t { Up = 0, Down = 1, Left = 2, Right = 3 };

// Chara command table entry (0x318d40).
struct CharaCommandInfo {
    int cmd;
    uint32_t info;
};

// CheckMovePass results.
enum MovePass : int { kMovePass = 0, kMoveBlocked = 1, kMoveBlockedChara = 2 };

// The port's per-chara presentation (Milestone 77: a per-tick view of FieldClass's chara records, written by
// FieldScene::SyncCharas; only anim_clock is the port's own).
struct Chara {
    int id = 0;               // event id; kPlayerCharaId for the hero
    bool player = false;
    int rec = -1;             // the chara record (FieldClass+0xc68 slot), -1: none
    // Flags +0x48: shown = 0xc00 (in use + drawn; SetCharaHide clears 0x400, CHARA_VISIBLE_CHANGE / commands
    // 0x88 / 0x89 drive it), hit = 0x40.
    bool visible = true;
    bool drawn = true;
    bool hit = true;
    int layer = 0, cx = 0, cy = 0;
    int px = 0, py = 0, prev_px = 0, prev_py = 0;  // world pixels, top-left of cell (+0x54 / +0x58 - 16)
    bool moving = false;      // IsCharaActionMove (walk / jump / fly action)
    Dir dir = Dir::Down;      // +0x60 (the anime dir)
    int hop = 0;              // +0x14: height in pixels (jump parabola)
    int ox = 0, oy = 0;       // +0x34 / +0x38: CHARA_OFFSET_X / Y
    int prev_hop = 0, prev_ox = 0, prev_oy = 0;  // the previous tick's (render interpolation, B6)
    int image = -1, palette = 0;  // the record's image info (+0x04 -> FieldClass+0x9a78; LoadCharaImage)
    int anim_id = -1;         // +0x1c: the anime id (SetCharaAction / UpdateCharaAnimeDir / EVENT_ANIME_CHANGE)
};

class FieldScene final : public Scene, private EventHost {
public:
    void Enter(GameCore &game) override;
    SceneId Tick(GameCore &game) override;
    void Restart() override { menu_.CloseSave(); }
    void LanguageChanged(GameCore &game) override;  // Milestone 221
    bool paused() const override { return paused_; }
    void Draw(GameCore &game, float alpha) override;
    SceneId id() const override { return SceneId::Field; }
    ~FieldScene() override;
    std::string CoverState() const override;
    // (T89 (b), Milestone 180; FFD_FLASH_LOG) this frame's full-screen fills: kind, colour, the alpha drawn and the frame's mean before /
    // after it (render::FrameCover), appended to CoverState's line and cleared there and at each Draw.
    mutable std::string fill_log_;
    float FillMean();
    void LogFill(const char *kind, uint32_t colour, float a, float before);

    int cell_x() const { return hero().cx; }
    int cell_y() const { return hero().cy; }
    float ViewScale(int width, int height) const override;
    bool loaded() const { return loaded_; }

    // FieldClass::CheckMovePass(chara, layer, x, y, dx, dy) for the player.
    void PassReport() const;
    void TextProbe(GameCore &game, const char *path);  // tests (text_probe.cpp)
    void DrawMapName(GameCore &game);
    int CheckMovePass(int layer, int x, int y, int dx, int dy) const;

private:
    struct PendingMap {
        bool active = false;
        game::fieldload::MapChange change;  // F+0xc20 / +0xc50.. (SetMapChange)
    };

    bool LoadChapter(GameCore &game, int chapter, std::string *error);
    // GameClass::LoadStoryGameData (VERIFIED) on the port's chapter data / event VM; false when the data does not load.
    bool LoadStoryLive(GameCore &game, std::string *error);
    // Milestone 109 (game/field_mapload.h): FieldClass::Initialize / LoadMap / ReleaseProcess on the live parts.
    struct MapHost;
    bool LoadFieldFiles(GameCore &game, std::string *error);
    void InitializeLive(GameCore &game);
    void FieldSceneInitLive(GameCore &game);
    void ReleaseProcessLive(GameCore &game);
    bool LoadMapInfoLive(const std::vector<uint8_t> &pack, game::fieldmap::Words &w, std::string *error);
    bool map_info_ok_ = false;
    bool LoadMap(GameCore &game, int map_id, int layer, int x, int y, int dir, bool keep, std::string *error);
    bool SaveAnywhere(GameCore &game) const;  // T18 (ENHANCEMENT): the setting answers IsSaveEnabled
    bool SaveKeyRefused(GameCore &game);       // T94 (ENHANCEMENT): X this tick, the verified MovePlayer will refuse, Save Anywhere offers it
    void SaveKeyAnywhere();                     // T94: then X opens the save screen as the original's accepted X does
    // T3 (ENHANCEMENT, Milestone 146): the dash. DashSpeed = the speed this tick's control walk may start with (-1: walk).
    int32_t DashSpeed(GameCore &game) const;
    float DashAnimeScale(int32_t slot);
    // T5 (f) (Milestone 147): LT / RT the mini map's size (field_scene.cpp; T126 removed T5 (d)'s LB / RB lead look)
    void PadLooks(GameCore &game);
    void DeckLog();                   // (T120, Milestone 187: a test log)
    bool NextLinesOpenMessage() const;  // (T83, Milestone 178)
    game::fixes::WalkSpeedKeep walk_keep_;  // (T85, Milestone 178: game/original_fixes.h)
    int32_t dash_now_ = -1, dash_walk_ = 0;  // this tick's lent speed and the walk's own ticks a cell
    int32_t dash_len_ = 0;                  // the ticks a cell of the player's walk started under the dash (0: none)
    float dash_scale_ = 1.f;                // its animator step factor (walk ticks / dash ticks)
    int dash_cells_ = 0;                    // cells walked at dash speed (the log)
    // T47 (ENHANCEMENT, Milestone 158): A pressed while a direction is held waits (t47_wait_ ticks left) for the player to stand at a
    // cell's end; that tick (t47_now_) the pad feeds "A pressed, no direction" (KeyWord, the control keys, the trigger word).
    int t47_wait_ = 0;
    bool t47_now_ = false;
    void TalkWhileWalking(GameCore &game);
    // T17 (ENHANCEMENT, Milestone 146): the dialogue typed out -- drawing only: the verified window shows its page at once (every
    // script message has the instant speed), the port reveals the page's letters one a tick; while it does, the keys go to it.
    int msg_serial_ = 0;                                // ScriptMessage calls
    int reveal_serial_ = -1, reveal_page_ = -1, reveal_ = 0, reveal_total_ = 0;
    // one tick; true: this tick's key press completed the page; keys false (T155: the scene pause): no key read
    bool RevealTick(GameCore &game, bool keys);
    bool msg_ticked_ = false;                           // TickMessage ran in this SceneMain
    bool RevealOn(const GameCore &game) const;
    int RevealBudget() const;                           // letters of the page to draw (-1: all)
    int PageLetters() const;
    // Milestone 107: the pause modes (battle, connect, scene).
    void RunMode(game::fieldmode::Host &h, void (*fn)(game::fieldmode::Host &, game::fieldmode::Field &));
    bool AskPlayBgm();
    bool InBattlePause() const;
    void StartEncounterBattle(GameCore &game);
    void TraceRand() const;
    bool battle_wipe_ = false;  // ModeBattlePause asked for the wipe to the battle this tick
    const fs::ChipAttribute *Attr(uint16_t chip) const;
    int LayerOfPosition(int layer, int x, int y) const;
    // The select / active-hit producers (PARITY-TODO(FieldClass::MoveCharaControl / MoveCharaActiveHit)): the
    // event at (x, y) with one of `boots` gets its trigger (SetTriggerEventSelect / SetTriggerActiveHit).
    struct CharaHost;
    // FieldClass+0xc68.. (the chara records), +0xdaf0 (the map block) and the control words: set up at LoadMap by
    // the verified InitChara -> InitPlayer -> InitEventDataOfChara (game/field_charinit.cpp), run every tick by
    // the verified MoveChara (game/field_chartick.cpp, Milestone 77). charas_ is drawn from them (SyncCharas).
    mutable game::fieldchr::State chr_;
    void SetCharaMap();       // chr_.map / chr_layers_ from map_
    void MoveMainProcessLive(GameCore &game, game::fieldmode::Host &host);
    void SyncCharas();
    // The record words the logs watch (state 4 entered / left, a walk ended, an action pose).
    struct RecLog {
        int32_t state = 0, action = 0, w44 = 0, owner = -1, cmd_i = 0;
    };
    std::array<RecLog, game::fieldchr::kCharaMax> rec_log_{};
    bool HeroMoving() const;
    bool HeroBusy() const;
    std::vector<uint8_t> boot_data_;  // boot_data.dat (section 13: the chara anime type table, [FieldClass+0xfbc8])
    // Milestone 81 (game/field_mode.cpp): the field mode machine. mode_ holds FieldClass+0xc1c..+0xc64 (the mode /
    // next mode / params are chr_.ctl.c18 / c20 / c28 / c2c); SceneMainLive runs the verified SceneMain each field
    // tick, RunModeInit the verified UpdateMode + ModeInit for a map load (mode 0x10000 select, 0x10001 load,
    // 0x10002 continue, 0x10003 reload).
    struct ModeHost;
    game::fieldmode::State mode_;
    bool mode_load_ok_ = false;
    void SceneMainLive(GameCore &game);
    bool RunModeInit(GameCore &game, int32_t mode, int map, int layer, int x, int y, int dir, bool keep);
    void ApplyControlMember(int pos);
    void ActiveHit();
    void TickMessage(GameCore &game);
    void TickSentence(GameCore &game);
    // Where a chara's feet (map pixels) land on screen, and its sprite scale.
    struct CharaSpot {
        float sx = 0.f, sy = 0.f, scale = 1.f;
        float fog = 0.f;  // 3D view: share of the fog colour (FieldView3D::FogAmount)
        // Scale for map structures (castle, town icons): they lie in the map's
        // pixel grid, so they grow with the map (3D: billboard scale * map
        // scale; flat: 1), where walkers keep their native size.
        float map_scale = 1.f;
        float px = 0.f, py = 0.f;  // 3D: its place before the snap (ProbeSprite)
    };
    void ProbeSprite(const Chara &c, const CharaSpot &spot);
    using CharaProject = std::function<bool(float fx, float fy, float lift, CharaSpot *out)>;
    // Milestone 106 (game/field_map_live.cpp): the live frame through the verified game/field_mapdraw.h.
    void BuildChipRecords();
    void LogChipAnime();
    void DrawLayer(size_t layer, float cam_x, float cam_y, const render::Camera3D *cam);
    bool map_carry_ = false;  // T181
    int32_t staff_side_ = 0, staff_map_ = -1;  // (T181: the side of the staff roll page's dark half: -1 left, 1 right, 0 none; its map)
    float staff_edge_ = 0.f;
    bool DrawStaffNames(GameCore &game);
    const std::array<int32_t, 4> &MapEnds(fielddraw::ChipView &v);  // T165
    void LogHoles(fielddraw::ChipView &v);  // T167
    int map_ends_at_ = -1;
    std::array<int32_t, 4> map_ends_{};
    std::array<std::map<int32_t, int32_t>, 4> map_next_;  // by side: layer << 16 | chip -> the chip beside it
    void Draw3D(GameCore &game, float alpha, float look_x, float look_y);
    void DrawFlat(GameCore &game, float alpha, const Chara *look);
    void DrawFarLive(GameCore &game);
    void DrawMapFieldLive(GameCore &game, float alpha, float zoom);
    bool StepDamage(int which) const;         // DrawMoveTriggerDamage's tests (field_player / field_trigger, VERIFIED)
    int32_t AfterPositionOf(int32_t k) const;  // FieldClass::GetAfterPosition
    std::array<fielddraw::ChipRec, 512> chip_rec_{};
    uint64_t chip_anime_hash_ = 0;
    int chip_anime_changes_ = 0, chip_anime_logged_ = 0;
    fieldmini::MiniMap mini_;
    // A single still image wider than a cell (castle 64 x 64): a map
    // structure that covers the cells right of / above its event cell.
    static bool IsStructureImage(const LoadedTexture &tex);
    void DrawMapAndCharas(float alpha, const CharaProject &project, const std::function<void(size_t)> &draw_layer);
    void DrawChoice(GameCore &game);
    std::string DefaultName(int member) const;
    bool IsDefaultName(int member, const std::string &name) const;  // in any language
    std::string MemberDisplayName(int member) const;
    void BuildCharas();
    Chara &hero() { return charas_.front(); }
    const Chara &hero() const { return charas_.front(); }
    const Chara &LookChara() const;
    struct GameRegion {  // (the field trace: a piece of GameClass)
        const char *name;
        uint32_t off;
        std::vector<uint8_t> data;
    };
    std::vector<GameRegion> GameRegions() const;
    void TraceHandOver(char tag = 'D') const;
    std::string trace_regions_;
    Chara *FindChara(int id);
    const Chara *FindChara(int id) const;
    void TickChoice(GameCore &game);
    std::string ExpandTokens(std::string_view text) const;
    void DrawMessage(GameCore &game);
    void DrawSentence(GameCore &game);
    // T176 (user 2026-12-24, from a mock-up): Android's see-through corner panel (Coins, FP, the race's start lights, a banner) as i-mode windows.
    bool PanelSeen();
    struct PanelLine {
        std::string text;
        int x = 0, y = 0, align = 0, color = 0;
    };
    void DrawCounter(GameCore &game, const std::vector<PanelLine> &lines);
    bool panel_seen_ = false;
    void DrawError(GameCore &game);
    const LoadedTexture *CharaTexture(int image, int palette);

    // EventHost.
    void ScriptMessage(const MessageArgs &a) override;
    void ScriptWindowClose() override;
    bool ScriptSentence(const uint8_t *line) override;
    void ScriptFx(const uint8_t *line, int32_t wait[6]) override;
    void ScriptMapChange(int map_id, int layer, int x, int y, int dir) override;
    void ScriptSound(int op, int id, int arg = 0) override;
    bool CharaActionBusy(int owner) const override;
    void ScriptCharaRecords(const uint8_t *line, int32_t event_id, int32_t *params, int32_t *result) override;
    int32_t CharaRecordOfEventID(int32_t id) const override;
    bool CharaRecordFlags(int32_t k, int32_t mask) const override;
    void CharaRecordAppear(int32_t k, bool appear) override;
    void ScriptYesNo(int src, int id, int pos, int init, int ret, const std::vector<int> &lines) override;
    void ScriptDiverge(int pos, int ret, const std::vector<int> &labels, const std::vector<int> &lines) override;
    void StartChoice();
    void ScriptNameInput(int prompt_msg, int msg2, int member, int flag) override;
    void ScriptEncount(const uint8_t *line) override;
    bool BattleBusy() const override { return battle_.active() || InBattlePause(); }
    int32_t NextMainMode() const override {
        return (chr_.ctl.c20 ^ chr_.ctl.c18) >> 16 ? chr_.ctl.c20 >> 16 : 0;
    }
    bool ScriptReference(int kind, int a, int b, int c, int *out) const override;
    void ScriptEncountEffect(int type, int param) override;
    std::string MessageText(int id) const override;
    std::string SystemText(int id) const override;
    bool MessageBusy() const override { return game::fieldmsg::IsMessageActive(msg_); }
    bool MsgShown() const { return msg_.state != 0; }  // DrawMessage draws while +0x340 != 0
    // The MESSAGE / SENTENCE / WAIT waits run the verified MoveWait on trig_ (MoveMessage adds trigger 9,
    // MoveSentence trigger 0xa when it clears FieldClass+0x5b8, UpdateWait wait_end).
    bool MoveWait(game::fieldtrig::Wait &w, game::fieldtrig::Registry &reg) override;
    game::fieldtrig::State &TriggerQueue() override { return trig_; }
    game::fieldev::Chara RangePlayer() const override;
    game::fieldev::Chara RangeChara(int k) const override;
    bool ConfirmTrigger() const override;
    void ScriptEffect(const uint8_t *line, int32_t wait[6]) override;
    bool OpenEffects();
    void SyncEffects();
    void LoadMapLayers();
    bool LoadChipTexture(size_t slot, const std::string &name, std::string *error);
    void ScriptFogColor(uint32_t word) override;
    party::Members &PartyMembers() override { return party_members_; }
    // The MEMBER_STATUS fields of game/field_party.h on the records.
    struct FieldPartyMembers final : party::Members {
        FieldScene *f;
        explicit FieldPartyMembers(FieldScene *s) : f(s) {}
        int32_t Row(int32_t id) const override { return f->battle_.MemberWord(id, 0x134); }
        void SetRow(int32_t id, int32_t v) override { f->battle_.SetMemberWord(id, 0x134, v); }
        uint32_t Cond(int32_t id) const override { return static_cast<uint32_t>(f->battle_.MemberWord(id, 0x120)); }
        void SetCond(int32_t id, uint32_t v) override { f->battle_.SetMemberWord(id, 0x120, static_cast<int32_t>(v)); }
        int32_t Hp(int32_t id) const override { return f->battle_.MemberWord(id, 0x118); }
        void SetHp(int32_t id, int32_t v) override { f->battle_.SetMemberWord(id, 0x118, v); }
        void EntryError(int32_t member, bool entry) override {
            std::printf("event: SetEntryPartyMember() invalid param. charaID=%d isEntry=%s\n", member, entry ? "o" : "x");
        }
        // FieldClass::SetControlMember @ 0x3bd944 (VERIFIED, game/field_player.cpp) on the player record.
        void SetControlMember(int32_t pos) override { f->ApplyControlMember(pos); }
    };
    FieldPartyMembers party_members_{this};
    uint8_t *MemberRecord(int member) override { return battle_.Record(member).data(); }
    int MemberCount() const override { return battle_.member_count(); }
    const uint8_t *ItemRecord(int item) const override { return battle_.ItemRecord(item); }
    const uint8_t *LevelRecords() const override { return battle_.LevelRecords(); }
    int32_t PaletteCharaWord(int32_t k, int32_t off) const override;
    int32_t PaletteChipImage(int32_t k) const override { return chip_slot_[static_cast<size_t>(k)].image; }
    int32_t ScriptGameCall(fieldscript::Fn f, const std::array<int32_t, 9> &a) override;
    void ScriptSetNextMode(int32_t mode, int32_t param) override;
    void LogPalette(const uint8_t *line) const override;
    void ScriptRecover(int member) override {
        std::array<int, 8> party{};  // (members a scene put aside sit in the places 5..7)
        for (int c = 0; c < 8; ++c) party[static_cast<size_t>(c)] = events_vm_.PartySlot(c);
        battle_.EventRecover(member, party);
    }
    void ScriptScroll(const uint8_t *line, int32_t *result) override;
    // DrawFar @ 0x3c97dc: the world maps' far backdrop (feanm.dat entry
    // MapInfo::far_anime over feimg<n>_<far_palette>.dat), behind the 3D view.
    void DrawFar3D(GameCore &game);
    void SkyShot(float line, float end) const;
    float sky_end_ = -1.f;  // the row the i-mode sky ends at and the ground begins (DrawFar3D -> Draw3D, the same frame); < 0: none
    // Mini map (FieldClass::CreateMiniMapImage @ 0x3c314c / DrawMiniMap
    // @ 0x3caf38): one texel per layer-0 cell, coloured by terrain kind
    // through field_constant; drawn top right on the world maps.
    void BuildMiniMap();
    void DrawMiniMap(GameCore &game);
    render::Texture minimap_tex_;
    bool minimap_seen_ = false;
    long long test_battle_at_ = -1;  // (FFD_BATTLE_AT: --battle's tick)
    int test_battle_next_ = -1;  // (FFD_BATTLE_AT's second tick)
    void StartTestBattle(GameCore &game);  // (FFD_SETTING_LOG: the mini map drawn last frame)

    GameCore *game_ = nullptr;
    bool loaded_ = false;
    std::string error_;
    int chapter_ = -1;
    // GameClass::LoadScenarioData's tables (boot_data.dat; +0x1a050 the scenario -> group table) and the scenario
    // words GameClass+0x19fe4 / +0x19fe8 (+0x19fe0 is the event VM's variable 5:0).
    scen::ScenarioData scen_;
    bool scen_loaded_ = false;
    scen::StoryWords story_;
    fs::MapPackIndex index_;
    fs::MapInfo map_;
    std::vector<fs::EventData> events_;
    std::vector<fs::EventData> common_;
    std::string deck_log_;  // (T120: DeckLog's last line)
    bool map_party_edit_ = false;  // (T84: the map's own events hold PARTY_EDIT -- a party-change place)
    fs::ScriptMessages messages_;
    fs::ChipAttributeTable attrs_;
    std::array<const LoadedTexture *, 2> chips_{};  // GetTexture(108 / 109), from chip_cache_
    // Every chip sheet built so far, by obb name: hybrid i-mode atlases take
    // tens of ms to build, and the Prologue goes back and forth between the
    // same maps (101 <-> 1 <-> 300), so each sheet is built once.
    std::map<std::string, LoadedTexture> chip_cache_;
    render::SpriteBatch chip_batch_[2];  // DrawLayer scratch (one per chip image)
    std::array<game::fieldload::ChipImage, 2> chip_slot_{{{-1, 0, 0, 0}, {-1, 0, 0, 0}}};  // F+0xdab0
    std::array<int, 2> chip_tile_px_{{0, 0}};
    std::vector<uint8_t> anm_file_;  // field_anm.dat ([GameClass+0x4de70]: SetCharaAnimeControl's block table)
    // Milestone 92: the address space of the chara animators (chr_.anim, game/mtx_anm.h images): field_anm.dat, the
    // texture records GetTexture(0x2c + i) hands out (+4: loaded, the image info's fldchr image / palette for the
    // renderer), the image lists _MALLOC allocates, the animators themselves (FieldClass+0x3e68 + slot * 0xf0) and
    // the flag-0x8 ones (FieldClass+0x9d80 + slot * 0xf0); field_chara_draw.cpp.
    struct AnmMem final : mtx::Host {
        static constexpr uint64_t kFile = 0x70000000, kTex = 0x71000000, kTexRec = 0x80, kHeap = 0x72000000,
                                  kAnm = 0x73000000, kAnm2 = 0x74000000, kUi = 0x75000000;
        static constexpr int kTexSlots = 0x100;
        FieldScene *f = nullptr;
        std::vector<uint8_t> tex = std::vector<uint8_t>(kTexSlots * kTexRec, 0);
        std::array<std::pair<int, int>, kTexSlots> tex_image{};  // (fldchr image, palette); image -1: none
        std::map<uint64_t, std::vector<uint8_t>> heap;
        uint64_t next = kHeap;
        std::array<std::array<uint8_t, 0xf0>, game::fieldchr::kCharaMax> anm2{};
        std::array<uint8_t, 0x48 + 8> ui{};  // the name-input portrait's MtxAnmData record and image list
        void Reset();
        uint8_t *At(uint64_t a, size_t n);
        const uint8_t *Read(uint64_t a, size_t n) override { return At(a, n); }
        uint8_t *Write(uint64_t a, size_t n) override { return At(a, n); }
        uint64_t Malloc(int32_t n) override;
        void Free(uint64_t p) override;
    };
    AnmMem anm_mem_;
    // FFD_FIELD_ANM_TRACE=<file> (Milestone 95, test hook): every chara animator step (MtxAnmCtrl::Exec from
    // MoveCharaAction) with the field_anm.dat offset its data came from; tools/parity/emu_ticks.py --field replays them
    // on the original.
    std::FILE *anm_trace_ = nullptr;
    std::array<int32_t, game::fieldchr::kCharaMax> anm_off_{};
    // The draw-state check of the verified chara draws (field_chara_draw.cpp) and its log line.
    struct CharaDrawCheck {
        uint64_t frames = 0, mirrored = 0, bad = 0, hidden = 0, half = 0, android = 0, missing = 0;
    };
    mutable CharaDrawCheck draw_check_;
    std::map<std::pair<int, int>, LoadedTexture> android_tex_;  // (image, palette): Android art (the fallback)
    const LoadedTexture *AndroidCharaTexture(int image, int palette);
    // Draws record `rec` through the verified FieldClass::DrawChara with its feet at the port's `spot`; `check`
    // runs the draw-state check (the first pass of a chara per frame). False when the record draws nothing.
    bool DrawCharaVerified(int rec, const CharaSpot &spot, float scale, bool check);
    void DrawCharaPortrait(int image, float x, float y);  // the name input's member (field_anm block 1, anime 2)
    void LogDrawCheck() const;
    void SpriteLogFrame() const;  // FFD_SPRITE_LOG's frame line (tests)
    // Party leader's field sheet (chara_set.dat image of party slot 0).
    int HeroImage() const;  // fldchr image of the party leader (the player record's look when it has none)
    std::map<std::pair<int, int>, LoadedTexture> chara_tex_;  // (image, palette)
    EventSystem events_vm_;
    std::vector<int> auto_queue_;  // --start-event, still to start after the load
    PendingMap pending_;
    int map_id_ = 0;
    // FieldClass+0x5b1: the map-name banner (LoadMap sets it from the map
    // info; MoveMapName clears it on a key press or once the hero walks).
    int maps_loaded_ = 0;
    int control_logged_map_ = -1;  // maps_loaded_ when the control probe last printed

    // charas_[0] is the hero (FieldClass chara records, simplified).
    std::vector<Chara> charas_ = std::vector<Chara>(1);
    int anim_time_ = 0;
    int sync_tick_ = -1;
    int steps_ = 0;
    bool block_logged_ = false;  // one "blocked" line per push against a wall

    // Message window / story crawl / fade.
    // FieldClass+0x340..0x3d8 (game/field_msg.h, verified) and its live host.
    game::fieldmsg::State msg_;
    game::fieldmsg::State held_msg_;  // (T83: the last drawn window, held over a one-tick gap)
    uint64_t held_tick_ = ~0ull - 1;
    bool held_logged_ = false;
    bool held_now_ = false;  // (T83: this frame drew the held window; the cover log's "w")
    // T113 (a) (M182): the dialogue as last drawn with its choice (the message state, the tick), held after the pick (ChoiceHeld)
    game::fieldmsg::State choice_msg_;
    uint64_t choice_tick_ = ~0ull - 1, choice_hold_tick_ = ~0ull - 1;
    bool ChoiceHeld(uint64_t now);
    struct MsgHost;
    game::fieldmsg::Const MsgConst() const;
    // FieldClass+0x5b8..0xac0: the SENTENCE blocks (game/field_sentence.h, verified) and their live host.
    game::fieldsent::State sent_;
    struct SentHost;
    bool SentenceShown() const;
    bool KeyInputWaiting() const;
    // Choice window (YES_NO / DIVERGE).
    game::nameinput::Data name_data_;  // MenuClass+0x5b0..0x5f0 (SetMenuNameInput)
    bool choice_active_ = false;
    game::fieldmsg::SelectList choice_list_;  // StartMessageSelect's list
    std::vector<std::string> choice_labels_;
    int choice_cursor_ = 0, choice_cancel_ = 0;
    int choice_top_ = 0;  // (Milestone 188: the first row shown of a choice longer than its window -- the scroll rule)
    // Screen effects.
    // SHAKE state (FieldClass+0xda70) and this tick's offset.
    // Milestone 103: FieldClass's shake record (+0xda70) and fade / flash block (+0x1c), verified (game/field_fx.cpp);
    // fx_fade_prev_ = the block at the previous tick (the draw interpolates the fill's alpha between the two).
    game::fieldfx::Shake fx_shake_{};
    // fx_kept_ = FieldClass+0x40 (DrawMainProcess's KeepFade): the block a map load's tick draws, alone (Milestone 129, P9).
    // fx_hold_: ticks for which a new map stays under the black it was loaded in, until the script's fade starts (kFadeHold).
    game::fieldfx::Fade fx_fade_{}, fx_fade_prev_{}, fx_kept_{};
    static constexpr int kFadeHold = 4;
    int fx_hold_ = 0;
    int test_load_ = -1;                // the map load the event sweep asked for itself (CoverState's t)
    bool FadeKept() const;              // fx_kept_ covers the whole screen
    void StepFadeHold(bool load);
    render::Texture view_kept_;         // the last picture before a map load without a fade
    struct FxHost;
    void SyncShake();
    // The shake as the last two MoveScrolls saw it (P12, Milestone 132): the drawn scroll is interpolated between these two ticks, so the
    // charas' own part and the tilted view's ground are too (field_chara_draw.cpp).
    struct ShakeStep {
        int32_t x = 0, y = 0;             // FL+0x10 / +0x14
        uint8_t fl0 = 0;                  // FL+0x00: bit 0 the ground, bit 1 every chara
        uint32_t bits[2] = {0, 0};        // F+0xdaa4: the line's own charas
    };
    std::array<ShakeStep, 2> shake_steps_{};  // the tick before, this one
    void StepShake(bool restart);
    static bool ShakeCanary();
    static int OwnShake(const ShakeStep &s, const game::fieldchr::Chara &c);
    std::array<float, 2> GroundShake(float alpha) const;
    std::array<float, 2> CharaShake(int rec, float alpha) const;  // (less the ground's)
    void LogShakeFrame(const CharaProject *plane, float look_x, float look_y, float alpha);
    void LogShakeChara(const Chara &c, const CharaSpot &spot);
    uint64_t shake_log_tick_ = ~0ull;
    void DrawFadeVerified(const game::fieldfx::Fade &now, const game::fieldfx::Fade &before, float full_w, float full_h, float alpha);
    bool EventStartEnabled() override;
    void ResetMapFlags();  // LoadMapInfo's +0xdc28..+0xdc35
    void ScriptInitControlMember() override;
    // MEMBER_ANIME_CHANGE (game/field_var.cpp): GameClass + member * 0x4c4 + 0x1a239 / 0x1a236.
    void ScriptSetMemberLook(int member, uint8_t b9, int16_t b6) override {
        if (member < 0 || member >= ability::kRosterSize) return;
        ability::MemberImage &m = battle_.Record(member);
        m[0xb6] = static_cast<uint8_t>(b6), m[0xb7] = static_cast<uint8_t>(b6 >> 8);
        m[0xb9] = b9;
    }
    int ScriptControlMemberPos() const override { return ControlMemberPos(); }
    void DrawMoneyWindow(GameCore &game) const;
    struct WinGfx;  // Milestone 107: game/field_window.h on the renderer
    void DrawFilterLive(GameCore &game) const;
    void MoveTimerLive();
    void DrawTimerLive(GameCore &game) const;
    fieldwin::TimerConst TimerConst() const;
    // GetReference helpers (FieldScene::ScriptReference).
    int ControlMemberPos() const;
    // A member's field look: MEMBER_STATUS +0xb6 (s16 image), +0xb8 (palette), +0xb9 (anime data block), as ReadStartData filled
    // them and MEMBER_ANIME_CHANGE changes them. {-1} outside the roster.
    game::fieldchr::MemberLook MemberLook(int32_t member) const;
    // Milestone 102 (game/field_ref.cpp): the verified reference kinds / CheckEventAppear on the live state.
    struct RefHost;
    bool ScriptCheckEventAppear(const uint8_t *data) const override;
    int32_t KeyWord(int mode) const;              // GameClass+0x17544 / +0x17548 / +0x1754c from the port's keys
    mutable std::set<std::string> ref_logged_;    // GameClass::_sprintf lines already printed (reference kinds)
    int SceneEffectActive() const;
    // Milestone 100 (game/field_scroll.cpp): FieldClass's scroll records ([+0xdba8], the camera of each layer: the
    // 2D view draws layer l at its drawn scroll +0x28 / +0x2c, interpolated from the previous tick's +0x20 / +0x24),
    // the field view size and the view mode / oblique / zoom words (pointed at mode_'s +0xaf0 / +0xaf4 / +0xfa00 /
    // +0xfa14, which the verified InitInit / SceneMain use too).
    // THE CAMERA (Milestone 204): scr_ is the logic's, at the original's field view 640 x 384 always (FieldClass::Initialize
    // @ 0x3aee54..0x3aee60 stores the constant (640.0, 384.0) from 0x6f458 into +0xc / +0x10; nothing else writes them), so
    // the traced records are the original's at every window size. scr_draw_ is the renderer's: the same verified records widened to
    // the port's virtual view (vw x vh) through the verified GetScrollPosX / Y and GetCurrentScrollX / Y, after every step that moves
    // the logic's (SyncDrawScroll). Every drawing reads scr_draw_; only the trace and the verified steps read scr_.
    game::fieldscr::State scr_draw_;
    enum class DrawScroll { kMove, kInit, kRaw, kKeep };
    void SyncDrawScroll(DrawScroll step);
    void LogicView();
    game::fieldscr::State scr_;
    struct ScrollHost;
    void BindScroll();
    void InitScrollLive();
    // ENCOUNT battles (game/battle_system.h).
    BattleSystem battle_;
    // Encounter transition (FieldClass::SetEncountEffect @ 0x3c1264 /
    // MoveEncountEffect / DrawEncountEffect @ 0x3c13fc): ENCOUNT first plays
    // it, then the battle starts. Type (script opcode 0x74; 0 White, 1 Rotate,
    // 2 Thunder, 3 Blur) picks s_EncountEffectTimes {15,15,30,15} (the
    // effect runs times * 3 / 2 ticks), s_EncountEffectFlags {8,15,15,15}
    // (1 screen capture, 2 player on top, 8 white fade) and fade start 0.
    // Android draws the map at 1 + 0.6 k + 0.8 |sin(360 k deg)| (k = age /
    // length); the port follows the i-mode game instead: a steady 1 + 0.6 k
    // zoom blur about the hero, the hero unscaled on top, fading to white
    // (see DrawEncountEffect).
    int encount_fx_age_ = -1;  // -1 = idle
    bool encount_scene_ = false;  // (T140: SceneDraw's DrawEncountEffect call is drawing: the only place the effect is drawn)
    bool EncountDrawn() const;
    game::fieldfx::Encount encount_blk_{};  // FieldClass+0xfb8c (Milestone 103, verified SetEncountEffect / Move)
    BattleSetup encount_setup_;
    render::Texture encount_capture_;  // the field as it was when the battle triggered
    bool encount_captured_ = false;
    float hero_screen_x_ = -1.f, hero_screen_y_ = -1.f;  // last drawn hero (zoom centre)
    struct EncountHero {  // the hero, drawn over the zooming map
        int rec = -1;  // the chara record (-1: none)
        CharaSpot spot;
    };
    EncountHero encount_hero_;
    void DrawEncountEffect(GameCore &game, float alpha);
    void DrawEncountEffectAndroid(GameCore &game, float alpha);
    // The i-mode encounter look (zoom blur, hero on top) goes with the
    // i-mode art; the Android look with --android-art.
    bool EncountImodeStyle() const;
    // Config "Control": touch / mouse walking (see TouchDirection).
    bool TouchDirection(GameCore &game, int *dx, int *dy);
    void DrawFixedPad(GameCore &game) const;
    static constexpr float kFixedPadX = 70.f, kFixedPadY = 310.f, kFixedPadR = 48.f;
    bool touch_anchor_ = false;
    float touch_ax_ = 0.f, touch_ay_ = 0.f;
    // FieldClass's trigger queue (FieldClass+0xf2cc, game/field_trigger.cpp): MoveTrigger empties it right after
    // the event tick (MoveMainProcess @ 0x3b4414). Trigger 0x13 (IsPlayerMoveEnd @ 0x3b?: CheckTrigger(0x13, 0)):
    // the player-controlled hero finished a step this tick; GetEventActiveState(0x7d) then answers 3, which lets
    // common event 262 (the random-encounter check) count it.
    game::fieldtrig::State trig_;
    // chr_.map's layer records (pointers into map_.layers).
    mutable std::vector<game::fieldchr::Layer> chr_layers_;
    struct TrigHost;
    void AddTrigger(int32_t kind, int32_t param);
    // Start pauses the field (FieldClass::ModeScenePause stand-in).
    bool paused_ = false;
    // In-game menu (Menu button while the player is free; game/field_menu.h).
    FieldMenu menu_;
    LiveDialog jobs_note_;  // (T150: who became Jobless when a save was loaded with the all-jobs option off)
    std::string jobs_note_text_;  // (T150: shown once the player can move)
    int jobs_note_wait_ = 0;      // (T150: ticks the player has waited for a key; the note after 30, once the map's fade-in is over)
    void OpenMenu(GameCore &game, int32_t page);
    std::vector<FieldMenuMember> MenuMembers();
    void ScriptHelp(int column, int page, bool list) override;
    void ScriptHelpSkipped() override;
    // The script's buttons (game/field_button.h, Milestone 109; both at once since Milestone 162, T53): Select presses the World Map
    // button (id 1) when shown, else the one shown; A presses Embark / Disembark (id 0) when nothing stands in front; a click either.
    fieldbtn::Buttons buttons_;
    struct ButtonHost;
    void ScriptButtonSet(int id, int source, int msg, std::array<int32_t, 4> rect, bool push, bool sync) override;
    void ScriptButtonErase(int id) override;
    void ReleaseButtons();
    void SyncButtons();
    std::vector<int> ShownButtons() const;  // the slots shown, in slot order
    int ShownButtonOfId(int id) const;
    int SetButtonOfId(int id) const;
    bool OnVehicle() const;
    bool VehicleWithin(int32_t reach, bool any_flag = false) const;  // (T139)  // (T125)      // -1: not shown
    struct ButtonBox { int slot; float x, y, w, h; std::string text; };
    bool AirshipButtonsHidden() const;  // T58: on the airship / flying, no script button drawn
    std::vector<ButtonBox> ButtonBoxes(GameCore &game) const;  // what DrawButtons draws (and a click hits)
    bool SelectTargetFree() const;          // no appearing event in front of the waiting player (A has nothing to check)
    void PickButton(GameCore &game);
    void DrawButtons(GameCore &game) const;
    bool a_button_ = false;                 // T53: this tick's A presses button id 0 (the key word's A is dropped)
    bool a_drop_ = false;                   // T125: this tick's A kept for the vehicle button (the key word's A is dropped)
    int a_hold_ = 0;                        // T125: ticks the kept A still waits for the button
    bool t142_a_ = false;                   // T142: T47's kept A reached its cell's end on a vehicle cell: the vehicle key A this tick
    int b_hold_ = 0;                        // T139 (2): ticks the kept B still waits for the Embark button
    bool b_inside_ = false;                 // T87: this tick's B standing on a vehicle = the confirm press (trigger + key word)
    struct WorldMapHost;                        // the menu's world map page asks the field (Milestone 109)
    std::shared_ptr<WorldMapHost> world_host_;
    // Save / load (field_save_live.cpp on game/save_live.h): save.bin's slots 0..14, 15 the suspend image.
    bool SaveTo(GameCore &game, int slot, std::string *error);
    bool LoadFrom(GameCore &game, int slot);
    void DropOtherSideJobs(GameCore &game);  // (T150, after a load)
    void GiveStarterSkills(const char *when);  // (T157: the story's named skills for the recoloured jobs)
    void TraceSaveImage(int slot);
    int32_t w1a170_ = 0, w1a178_ = 0;  // GameClass+0x1a170 / +0x1a178 (InitGameData: 0)
    bool game_over_ = false;
    // Milestone 104: the field effects, the background layer anime and the far backdrop (game/field_effect.h, VERIFIED)
    // on their own memory (game/field_effect_live.h).
    std::unique_ptr<FieldEffects> efx_;
    bool efx_failed_ = false;
    float look3d_x_ = 0.f, look3d_y_ = 0.f;  // the 3D view's look point (map pixels)
    long bg_images_ = 0, far_images_ = 0;    // images drawn (the replays' check)
    long efc_checks_ = 0, efc_bad_ = 0;      // anchors on their chara / off it
    long billboard_checks_ = 0, billboard_bad_ = 0;  // T70 (a): 3D-view effects' shown layers drawn from their own place / not
    void CheckBillboard(uint64_t e, const std::vector<std::array<float, 2>> &roots);
    long efc_shaken_ = 0;                    // ... while the chara shakes
    int bg_frame_ = -1, bg_frames_logged_ = 0;
    void CheckEffects();
    void LogBackgroundFrame();
    std::vector<uint8_t> form_;              // form.bin
    std::array<int32_t, 9> encount_work_{};  // F+0xf46c (ScriptEncount)
    // Milestone 106: PaletteCtrlClass's work on the field's texture slots (0x2c + chara image info, 0x6c / 0x6d the chip
    // images, 0x6f.. the effect images): the PALETTE script's changes, PaletteExec / PaletteSync.
    PaletteLive pal_;
    // FFD_FIELD_TRACE=<file> (Milestone 105): the per-tick state and call counts for tools/parity/emu_fieldtick.py.
    void TraceFieldTick();
    void CheckStuck();
    // FFD_EVT_SWEEP=<plan> (Milestone 117): every map's events one after the other (event_sweep.cpp).
    std::unique_ptr<EventSweep> sweep_;
    void SweepBefore(GameCore &game);
    void AutoLend(int m);
    void NoRide(AutoPlay &a, int id);
    uint64_t AutoLevers(const std::function<int(const std::array<int, 3> &)> &word) const;
    int RideNear(const AutoPlay &a, int id) const;
    void AutoBegin();
    bool AutoIce(const fs::EventData &e, bool now = true);
    bool AutoVehicle(int id);
    int AutoStory() const;
    static std::array<int, 8> AutoJumps(const fs::EventData &e);
    bool AutoWantsMenu();
    bool AutoJob();
    bool AutoChore(PadInput &in, bool busy);
    void AutoPlan(GameCore &game, int region, const std::function<int(int)> &walk);
    void AutoStep(GameCore &game);            // (auto_play.cpp, Milestone 218)
    bool AutoKeys(PadInput &in, bool busy);
    bool AutoSave(PadInput &in);              // (the part is over: Quick Save by the pad)
    void AutoState(const char *when);
    const std::vector<fs::EventData> &AutoEvents(GameCore &game, const std::pair<int, int> &m);
    bool SweepBattle();
    int SweepDirTo(int gx, int gy) const;
    uint64_t stuck_hash_ = 0;
    int stuck_age_ = 0;
    std::FILE *field_trace_ = nullptr;
    std::vector<std::array<int, 3>> trace_snd_;  // T102 (a) (Milestone 185): the tick's sound orders -> the trace's U lines
    void TraceSounds();
    int field_trace_tick_ = 0, anime_execs_ = 0;
    std::array<int, 256> call_count_{};
    float draw_alpha_ = 0.f;  // tick interpolation of the frame being drawn
    float map_alpha_ = 0.f;   // the map's own (1 under the battle pause: no field tick runs; T118, Milestone 203)
    // B7 screen probe (--interp-check, 2D view only): the snapped camera, its per-tick delta and the window scale.
    struct ScreenProbe {
        bool on = false, cut = false;
        float cam_x = 0.f, cam_y = 0.f, cam_dx = 0.f, cam_dy = 0.f, scale = 1.f;
    } probe_;
    std::vector<ScreenProbe> chara_cams_;  // the flat view's, for the charas of each layer
    void CharaCam(int rec);
    // What the drawn sprites measure in the window (tests). The flat view's scroll less its snapped one: what the effects add, so they
    // stand on the map's pixels too.
    float cam_rest_x_ = 0.f, cam_rest_y_ = 0.f;
    struct SpriteProbe {
        bool any = false;                          // the chara being drawn has put a picture
        float dx = 0.f, dy = 0.f;                  // ... and moved it by this from its snapped place
        float ax = 0.f, ay = 0.f;                  // where DrawChara put its animator, less its spot (0: the spot is the whole truth)
        float box[4] = {};                         // its window rectangle
        bool android = false;                      // a picture of Android's among them
        uint64_t tilted = 0, tilted_bad = 0;       // 3D view: sprites, those over a window pixel from their place
        float tilted_max = 0.f;
        uint64_t pixels = 0, floor_bad = 0, texel_bad = 0, sprites = 0;  // FFD_FLOOR_CHECK
    };
    SpriteProbe spr_;
    // FFD_GRID_SHOTS=<folder>:<every>: the flat view's map and charas without the windows, every so many frames, and a line
    // "<file> <window pixels per i-mode pixel> <scroll x y in window pixels> layer,<x>,<y>... <rectangles that may lie on another grid>...".
    std::vector<std::array<float, 4>> grid_skip_;
    std::vector<std::array<float, 2>> grid_layers_;
    std::FILE *grid_log_ = nullptr;
    int grid_frame_ = 0;
    void GridShot(float scale);
    // 3D world-map view (game/field_view3d.h).
    fs::FieldConstant field_const_;
    FieldView3D view3d_;
};

}  // namespace ffd::game
