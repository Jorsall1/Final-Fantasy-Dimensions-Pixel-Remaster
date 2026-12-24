// game_core.h -- reconstruction of the engine's top-level loop and scene
// switching (App / MainScene / GameClass), driven natively instead of by the
// JNI render() callback.
//
// Original call chain (libjniproxy.so v1.2.0):
//   Java_..._MainActivity_render   @ 0x41b50c  lazily new MtxView (0x6c8) +
//                                              MainScene (0x10); per frame:
//                                              ReSizeGLScene, touch scale
//                                              640/w, 384/h, MtxView::Run
//   MtxView::Run                   @ 0x37fea0  scene->Run (vtbl+0x10), then
//                                              scene->Paint (vtbl+0x18), Flush
//   MainScene::Initialize          @ 0x3f65a4  new App (0x190), App::initApp
//                                              -> _MALLOC(0x7c780) GameClass,
//                                              GameClass::init
//   MainScene::Run                 @ 0x3f678c  30 FPS gate: skip unless
//                                              now >= next (33.333 ms step,
//                                              8.333 ms slack); getKeyEvent;
//                                              MtxTouchPanel::Update; App::run
//   GameClass::run                 @ 0x3d7830  tick accumulator (+0x24, step
//                                              30): MainFunc, PaletteSync,
//                                              ChangeMainFunc per tick
//   GameClass::MainFunc            @ 0x3d8218  dialog / purchase / save
//                                              overlays first, then a jump table on
//                                              the scene id (GameClass+0x175f8):
//                                              0 Boot, 1 Title, 3 Field,
//                                              4 Battle, 6 Error (2, 5 no-op)
//   GameClass::ChangeMainFunc      @ 0x3d8458  EndScene(old), then
//                                              BootSceneInit / TitleSceneInit /
//                                              FieldSceneInit / BattleSceneInit
//
// Port differences (CLAUDE.md enhancements):
//   * Logic keeps the original fixed 30 Hz tick (all scene timers are in
//     ticks), but rendering runs every display frame. Draw() receives the
//     fraction of the next tick that has elapsed, so fades interpolate
//     smoothly at 60+ FPS instead of stepping at 30.
//   * Input is native (PadInput), not spoofed touches.
//   * No bars: the virtual screen grows to the window's aspect ratio
//     (render::ComputeView). The original 640x384 layout is a centred safe
//     area; Scene::Draw gets the full view (GameCore::view()). The Android
//     border art (left/right/top/bottom.png, slots 7-10) is not loaded.
//
// This software may be modified and distributed under the terms of the MIT license.

#pragma once

#include <array>
#include <vector>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

#include "audio/sound_system.h"
#include "fs/message_table.h"
#include "fs/obb_archive.h"
#include "fs/raw_resource.h"
#include "game/game_main.h"
#include "game/game_run.h"
#include "game/lang.h"
#include "game/member_ability.h"
#include "game/pad_input.h"
#include "game/present_clock.h"
#include "platform/platform.h"
#include "render/bitmap_font.h"
#include "render/gles1_renderer.h"

namespace ffd::game {

// GameClass+0x175f8 scene ids (MainFunc jump table at 0x3198b3).
enum class SceneId : uint8_t {
    Boot = 0,
    Title = 1,
    Field = 3,
    Battle = 4,
    Error = 6,
};

const char *SceneName(SceneId id);

// Base virtual screen (Java_..._render touch scale, 0x6f458 = {640.0, 384.0}).
// The live view is at least this big and matches the window aspect ratio.
constexpr int kScreenW = 640;
constexpr int kScreenH = 384;

// MainScene::Run frame step (0x6f520 = 33.333 ms) == GameClass::run tick.
constexpr double kTickSeconds = 1.0 / 30.0;

// MtxTextureManager slots used by the boot / title scenes
// (GameClass::BootSceneInit @ 0x3dc4cc: ReadResourceImageForPNG(name, slot)).
// Slots 7-10 hold the left/right/top/bottom.png border art on Android; the
// port fills the whole window instead and never loads them.
enum TextureSlot : int {
    kSlotSquareEnix = 11,
    kSlotMatrix = 13,
    kSlotCount = 16,
};

// Config menu settings (GameClass config block; MenuClass Config page).
// Config pages 1..3 (MenuClass config; system_message table 0 ids 154..176,
// 504..519), kept in config.ini beside the saves (game/settings.cpp).
struct GameSettings {
    // Config 1.
    int bgm_volume = 100;   // 0..100: BGM / jingle channel volume
    int se_volume = 100;    // 0..100: SE and UI sounds
    int control = 0;        // field touch control: 0 Default, 1 Slide, 2 Fix
    bool minimap = true;    // Display minimap (world maps)
    // Config 2.
    // Battle mode: Active (false) lets enemies act while a command window is
    // open; Wait (true) freezes the ATB gauges until the command is chosen.
    bool battle_wait = true;   // config +0xa14c == 0 (zero-initialised default): Wait
    bool cursor_remember = false;  // Cursor location: Return (false) / Remember
    int battle_speed = 3;          // 1 (fast) .. 6 (slow): ATB fill time
    int message_speed = 3;         // 1 (fast) .. 6 (slow): battle message time
    // Config 3.
    bool bgm_original = false;     // BGM Mode: Original (sndc chiptune) / Arrange (snd)

    // The port's own (T1): how a battle begins: New (false) = Android's transition, Classic (true) = the i-mode zoom and white flash.
    bool battle_classic = false;
    // T49 (Milestone 160) "Party Position" (config.ini party_position = new / original, default New): New = T36's party drawn on the right
    // (game/party_right.h), Original = Android's own places (T36's shift off). Presentation only; FFD_ORIGINAL leaves it as it is.
    bool party_original = false;
    // T66 / T73 (Milestone 175) config.ini menu_job_looks = on (default) / off, no Config row; presentation: the member pictures of the menu
    // pages and the Load / Save / Resume pages in the CURRENT job's look (the picture the verified battle draws, ReadBtlPlayerModel job on)
    // or the walking looks; the top page's Change flips it and it is written at once (kept over closing, Load, battles). menu_looks_original
    // (FFD_ORIGINAL=1 only, not in config.ini): Android's pages -- the walking looks, Change (+0x5f0, reset at every opening) the job's.
    bool menu_job_looks = true;
    bool menu_looks_original = false;
    // The port's own behaviour features (CLAUDE.md "ENHANCEMENT"; FFD_ORIGINAL=1, set by run_tests.sh and the sweeps, turns them all off):
    // T6 (Milestone 145) the "Autosave" entry first in the title's Load list (always on since T45, M158: no config.ini row; FFD_ORIGINAL clears it);
    // T18 (Milestone 145) Save in towns and dungeons where the original allows the quick save (T92, M179: always on for the player, no
    // Config row, config.ini's save_anywhere no longer read; FFD_ORIGINAL clears it).
    bool autosave_entry = true;
    bool save_anywhere = true;
    // T3 (Milestone 146) the dash: B held in towns and dungeons (FFD_ORIGINAL=1 clears `dash`, not in config.ini);
    // "Always Dash" (config.ini always_dash, default Off): he dashes without B, holding B walks.
    bool dash = true;
    bool always_dash = false;
    // The language of the texts (Milestone 221, PHASE3.md): lang::Offered's word; English whatever Windows' language is.
    std::string language = "english";
    // T47 (Milestone 158) A while a direction is held: the press is kept to the cell's end and fed there as "A, no direction" (the
    // pad adapter; no config.ini row; FFD_ORIGINAL=1 clears it).
    bool talk_walking = true;
    // T85 (Milestone 178) the original's fault fixed: after getting off a vehicle the party walks at its walk speed again, not the
    // ride's (game/original_fixes.h; config.ini ride_speed_fix, default on, no Config row; FFD_ORIGINAL=1 clears it).
    bool ride_speed_fix = true;
    // T143 (Milestone 204) the original's fault fixed: the encounter's sound 8 plays once, not twice (game/original_fixes.h
    // EncounterSoundOnce; no config.ini row, user 2026-12-20; FFD_ORIGINAL=1 clears it).
    bool encounter_sound_once = true;
    // T145 (Milestone 205): with battle_classic the encounter plays i-mode's own transition sound (snd.dat 2:8, audio/mfi.h) once,
    // in place of both Android plays (game/original_fixes.h ImodeEncounterSound; no row: it follows Battle Transition; FFD_ORIGINAL=1
    // clears it).
    bool imode_encounter_sound = true;
    // T130 (Milestone 192, the user's pick 2026-12-19) a member's bad statuses take turns with its ATB gauge in the battle bar's gauge
    // cell (presentation only; config.ini status_cycle, default on, no Config row; FFD_ORIGINAL=1 clears it: the gauge only).
    bool status_cycle = true;
    // T146 (Milestone 209, the user's pick 2026-12-20, panel B) Float is shown in battle: a floating party member is drawn 4 i-mode px higher
    // with i-mode's strip (btl_system 16,51) on the ground below, and i-mode's wing (icon_all 48,0) takes its turn among the buffs
    // (presentation only; config.ini float_shown, default on, no Config row; FFD_ORIGINAL=1 clears it: nothing shown, as the original).
    bool float_shown = true;
    // T156 (Milestone 217, the user's decision 2026-12-20) no pop when a sound is cut: its last samples ramp to 0 over 5 ms (the audio
    // backend's output only; config.ini declick = on / off, default on, no Config row; FFD_ORIGINAL=1 clears it: the instant cut).
    bool declick = true;
    // (T120 (8)'s bench_row_lock DELETED in Milestone 192, T127: the bench's rows change as the original's FormationFunc allows; that
    // FormationFunc keeps each member's own row through a swap already.)
    // T120 (2) (Milestone 186) the airship deck's party page (PARTY_EDIT opened by a hero's event) starts with the hand on the hero talked
    // to (the page's hover touch, the pad adapter); no config.ini row; FFD_ORIGINAL=1 clears it (the original's hand on place 0).
    bool deck_hand = true;
    // T87 (Milestone 179) on a vehicle (its Embark / Disembark button id 0 shown, the player waiting) the keys go by WHERE he stands, not by
    // what is in front: A = the button's tap (set off / land), B = the original's confirm key (0x100020) where an appearing range_in_select
    // event covers his cell (the airship's: its inside), else B does nothing new. The pad adapter only; no config.ini row; FFD_ORIGINAL=1
    // clears it (T53's rule: A = the button only when nothing stands in front).
    bool vehicle_keys = true;
    // T38 (Milestone 169) Quick Save = Keep Playing (T92, M179: always for the player, no Config row, config.ini's quick_save_keep no
    // longer read; FFD_ORIGINAL clears it = the original's title): after the menu's Quick
    // Save the menu goes back to its top page (the field, its music and the party stay); To Title = the original (SuspendFunc's title).
    bool quick_save_keep = true;
    // T54 (Milestone 170) "your settings stay when you load" (config.ini keep_settings_on_load, default on, no Config row): after a Load /
    // Resume the original's nine Config rows keep the player's current values instead of the save's (FFD_ORIGINAL=1 clears it).
    bool keep_settings_on_load = true;
    // T56 (Milestone 170) config.ini debug_log (default 0, no Config row): 1 = the full log in play too (game/log_mode.h).
    bool debug_log = false;
    // T17 (Milestone 146) "Message Text: Typed / Instant" (config.ini message_typing, default Typed): the field's dialogue pages
    // appear letter by letter (drawing only), Confirm shows the rest.
    bool message_typing = true;
    // T5 (Milestone 147) LT / RT on the field: the mini map's size 0 normal, 1 large, 2 off (config.ini minimap_size; the original's
    // "Display minimap" Off stays off). Looks only; FFD_ORIGINAL=1 clears `pad_looks` (size normal).
    // (T126, M192: LB / RB's lead look and its config.ini key are removed: the walker is the original's control member.)
    int minimap_size = 0;
    bool pad_looks = true;
    // T50 (Milestone 161) the Cheat tab (game/cheats.h; ENHANCEMENT, the user's explicit exception to T8's "no balance setting"):
    // config.ini random_encounters (on / half / off, default On) and exp_ / ap_ / jp_ / gil_multiplier (0x / 0.5x / 1x / 2x / 4x, default 1x;
    // stored as the index 0..4 of cheats::kMultName). FFD_ORIGINAL=1 puts them all back to the defaults (the original bit for bit).
    int random_encounters = 2;  // 0 off, 1 half (T183: user 2026-12-24), 2 on
    int exp_mult = 2, ap_mult = 2, jp_mult = 2, gil_mult = 2;
    // T150 (Milestone 212) config.ini all_jobs (on / off, default Off): the main characters may take the other side's jobs too
    // (game/all_jobs.h). FFD_ORIGINAL=1: off, and all_jobs_drop off (a loaded other-side job is not changed: the harnesses' own runs).
    bool all_jobs = false;
    bool all_jobs_drop = true;

    // T10 (Milestone 149) the Display rows (config.ini screen / window_size / fps_cap / vsync): borderless at the monitor's
    // resolution or a window of window_w x window_h; the frame cap 60 / 120 / 0 = uncapped (DEFAULT 60); vsync (DEFAULT On).
    // T11 (Milestone 149) the buttons (config.ini pad_<button> / key_<button>: platform.h's names; "" = the default).
    // Replays, harnesses and --auto-quit runs ignore these rows (port_rows false: the run's own defaults; SaveSettings then writes
    // the file's own lines back unless a row was changed in the run); FFD_PORT_ROWS=1 reads them there too (tests).
    // The Android version's on-screen buttons (user 2026-12-23; config.ini touch_buttons = auto / off, touch_opacity, touch_vibration, touch_layout).
    bool touch_off = false, touch_vibration = true;
    int touch_opacity = 60;
    std::string touch_layout;  // (TouchPad.java writes and reads it)
    bool wide_169 = false;  // "Screen Shape" (config.ini screen_shape = full / 16:9; user 2026-12-22): the 16:9 picture in the middle
    bool windowed = false;
    int window_w = 1280, window_h = 720;
    int fps_cap = 60;
    bool vsync = true;
    std::array<std::string, static_cast<size_t>(platform::Key::Count)> pad_bind{}, key_bind{};
    bool port_rows = true;
    bool port_rows_changed = false;
    std::string port_rows_text;  // (port_rows false: the file's own lines of those rows)
    // T10: the original's rows changed on the title's Settings in this run (bits: BGM, SE, Control, minimap, battle mode, cursor,
    // speed, messages, BGM Mode), put back over a loaded save's own config words (a choice: the last word the user gave wins).
    uint32_t title_mask = 0;
    std::array<int, 9> title_vals{};

    // Speed 1..6 -> time factor: 3 = the base timing, each step 25 %.
    static float SpeedFactor(int speed) { return 0.5f + 0.25f * static_cast<float>(speed - 1); }
    void Clamp();
};
// T10 (Milestone 150) test canary: FFD_SETTING_CANARY=<group> (battle | sound | field): that group's row is saved but not applied
// (block settings_work must fail).
bool SettingCanary(const char *group);
bool LoadSettings(GameSettings *out);   // config.ini; false (defaults kept) if absent / unreadable
bool SaveSettings(const GameSettings &s);
void ApplyBindings(GameSettings *s);  // T11: config.ini's buttons -> platform (unknown names: the default)
void ReadBindings(GameSettings *s);   // T11: platform -> the rows
void NoteTitleRows(GameSettings *s, const GameSettings &before);  // T10: the title's Config changed these rows
void PutTitleRowsOnTop(GameSettings *s);                          // T10: after a Load / Resume
void KeepRowsOverSave(GameSettings *s, const GameSettings &before);  // T54: after a Load / Resume (keep_settings_on_load)

// Shared resources (the parts of GameClass the boot / title scenes touch).
struct GameAssets {
    render::Texture slots[kSlotCount];
    render::Texture sysimg0;     // sysimg0_0.dat: UI icons, button plates, hand cursor
    render::BitmapFont font;
    fs::MessageTables messages;  // system_message.dat
    std::vector<std::pair<int16_t, int16_t>> help_rows;  // its table 13: the help's rows on table 2 (LoadMessageData)
    fs::Language language = fs::Language::English;
    bool has_save = false;       // GameClass::IsSaveEnable: Load Game is on
    const fs::ObbArchive *obb = nullptr;
    std::string imode_dir;       // assets/imode/ ("" if absent)
    std::string imode_chips_dir; // assets/imode_chips/ (tools/build_imode_chips.py; "" if absent)
    std::string imode_battle_dir; // assets/imode_battle/ (tools/build_imode_battle.py; "" if absent)
    std::string imode_extract_dir; // assets/imode_extract/ (the user's i-mode extract; "" if absent)
    std::string assets_root;       // the folder holding assets/imode_effects/ and the rest ("" = none)
    std::string override_dir;    // assets/override/ ("" if absent)
    bool imode_art = false;      // --imode-art: prefer i-mode pixel art
    audio::SoundSystem *sound = nullptr;
    GameSettings settings;

    // The boot data (GameCore::LoadBoot, the VERIFIED gmain::LoadBootData / SettingMessageData): the records and their names.
    std::shared_ptr<const ability::Tables> tables;
    std::vector<uint8_t> weapon_fx;  // [GameClass+0x4df78] (section 12)
    std::array<std::vector<std::array<std::string, 3>>, 8> names;  // by gmain::NameOf: name, description (a scenario's three texts)
    const std::string &RecordName(gmain::NameOf of, int id, int field = 0) const {
        static const std::string none;
        const auto &v = names[static_cast<size_t>(of)];
        return id < 0 || static_cast<size_t>(id) >= v.size() ? none : v[static_cast<size_t>(id)][static_cast<size_t>(field)];
    }
    // The same by system_message.dat's table (5 commands, 6 items, 7 jobs, 8 magic, 9 passives).
    const std::string &PairName(size_t table, int id, int field = 0) const {
        static constexpr gmain::NameOf kOf[5] = {gmain::kOfCommand, gmain::kOfItem, gmain::kOfJob, gmain::kOfMagic, gmain::kOfPassive};
        return RecordName(table >= 5 && table <= 9 ? kOf[table - 5] : gmain::kOfPurchase, table >= 5 && table <= 9 ? id : -1, field);
    }

    // system_message.dat / msg<n>.dat for the language in use (Spanish: PHASE4.md).
    bool ReadTexts(const std::string &file, std::vector<uint8_t> *bytes) const;

    // (Milestone 221) Is `name` the member's default name (message table 4) in any language? A save keeps names as text: one made in another
    // language has that language's default there, which nobody typed.
    bool IsDefaultName(int member, std::string_view name) const {
        for (int l = 0; l < fs::kLanguages; ++l)
            if (const std::string_view n = messages.Get(4, member, static_cast<fs::Language>(l)).substr(0, 0x2f); !n.empty() && n == name) return true;
        const char *es = lang::SpanishName(member);
        return es && name == std::string_view(es).substr(0, 0x2f);
    }
    // A save's name of a member as the file pages show it: a default name in the language in use, a typed one as it is.
    std::string SavedName(int member, std::string_view name) const {
        return std::string(IsDefaultName(member, name) ? messages.Get(4, member, language).substr(0, 0x2f) : name);
    }

    std::string_view Msg(int id) const {
        const std::string_view s = messages.Get(0, id, language);
        return id == fs::kMsgResumeAsk ? fs::ResumeQuestion(s) : s;
    }
};

// GameClass::LoadCharaImage's file of a chara's picture (VERIFIED gmain::CharaImageFile): the palette's, else palette 0's.
std::string CharaFile(const GameAssets &a, int32_t image, int32_t palette);

// GameClass::init's numbers of the members (VERIFIED gmain::Init): MEMBER_STATUS +0x30.
void InitMembers(ability::GameState &g);

class GameCore;
class MainLive;
class SaveStore;

class Scene {
public:
    virtual ~Scene() = default;
    // XxxSceneInit.
    virtual void Enter(GameCore &game) = 0;
    // One 30 Hz logic tick (XxxScene). Return the next scene id; returning
    // id() stays.
    virtual SceneId Tick(GameCore &game) = 0;
    // XxxSceneDraw in virtual coordinates: GameCore::view() is vw x vh, with
    // the original 640x384 layout at (safe_x, safe_y). `alpha` in [0, 1) is
    // the fraction of the next tick already elapsed (render interpolation).
    virtual void Draw(GameCore &game, float alpha) = 0;
    virtual SceneId id() const = 0;
    // Window pixels per virtual pixel this scene wants for a window, or 0 for
    // the default 640x384-based view (render::ComputeView).
    virtual bool paused() const { return false; }  // the port's own pause: the play time stands still
    virtual std::string CoverState() const { return {}; }  // (tests: FFD_COVER_LOG, what the scene shows this tick)
    virtual void LanguageChanged(GameCore &) {}  // GameCore::SetLanguage: the texts the scene holds
    virtual void Restart() {}  // ChangeMainFunc forced to the running scene: EndScene's EndSaveScene / MenuEnd, the scene itself stays
    virtual float ViewScale(int width, int height) const { (void)width; (void)height; return 0.f; }
};

class GameCore {
public:
    GameCore();
    ~GameCore();
    GameCore(const GameCore &) = delete;
    GameCore &operator=(const GameCore &) = delete;

    struct Options {
        std::string imode_dir;     // "" = none
        std::string imode_chips_dir;  // "" = none
        std::string imode_battle_dir; // "" = none
        std::string imode_extract_dir; // "" = none
        std::string override_dir;  // "" = none
        std::string assets_root;   // folder holding assets/<lang>/ ("" = none)
        bool imode_art = false;
        bool integer_scale = false;
        bool port_rows = true;     // T10 / T11: read config.ini's Display and button rows (false: replays, --auto-quit)
        audio::SoundSystem *sound = nullptr;  // optional
        SceneId first_scene = SceneId::Boot;
        int field_map = 1;  // --scene field: the Prologue world map
        int field_chapter = 0;  // --chapter
        int field_event = -1;  // --start-event: run this event after the map loads (tests)
        int field_battle = -1; // --battle: start this formation after the map loads (tests)
        int field_x = -1, field_y = -1;  // --pos: start cell on field_map (tests)
        int field_oblique = -1; // --oblique: 3D view tilt once a world map enters 3D (tests; airship view)
        bool no_encounters = false;  // --no-encounters: random battles off (walking tests)
        int start_gil = 0;           // --gil: gil for a --scene field start (shop tests)
        std::vector<std::array<int, 3>> start_flags;  // --flag T:I=V (story-state tests)
        std::vector<std::array<int, 3>> start_vars;   // --var T:I=V (Milestone 162)
        std::vector<std::pair<int, int>> start_items;  // --item ID[:N] (item tests)
        std::vector<int> start_magic;  // --magic ID,...: party-wide learned spells (tests)
        std::vector<int> start_jobs;   // --jobs ID,...: jobs the party has (JOB_CONTROL, tests)
        std::vector<std::pair<int, int>> start_hp;     // --hp MEMBER:HP (item / spell tests)
        std::vector<std::array<int, 3>> start_word;    // --member-word MEMBER:OFFSET:VALUE (T33 (c) tests)
        std::vector<std::pair<int, std::string>> start_name;  // --name MEMBER:NAME (a typed name)
        std::vector<std::pair<int, int>> start_row;    // --row MEMBER:ROW (MEMBER_STATUS +0x134)
        std::vector<std::array<int, 4>> start_job;      // --job MEMBER:JOB:LEVEL[:CURRENT] (tests)
        std::vector<std::array<int, 3>> start_ability;  // --ability MEMBER:SLOT:ID (tests)
        std::vector<int> start_party;                  // --party M0,M1,... (battle row tests)
        std::vector<std::vector<int>> start_groups;    // --party-group G:M0,...,M7 (M189, T120 (6): {G, M0..M7}; the last is in use)
    };
    // GameClass::init + BootSceneInit asset loads. Needs a GL context.
    bool Init(const fs::ObbArchive &obb, const fs::DataRoot &root, const Options &opt, std::string *error);
    void Shutdown();

    // Platform input; window coordinates are mapped to virtual space here.
    void OnEvent(const platform::Event &ev);
    // Advance wall-clock time; runs as many 30 Hz ticks as are due.
    int Advance(double dt_seconds);  // returns the ticks run
    void BeginView(int width, int height);  // the frame's viewport, cleared (Render's first step; the tests' own frames)
    void Render(int width, int height);

    SceneId scene() const;
    // GameClass's scene machine (game/game_main.h, run by MainLive): the wipe and the mode change.
    gmain::State &main() { return main_; }
    // GameClass::run's own words (game/game_run.h): the keys' repeat, the play time.
    gmain::Run &run() { return run_; }
    bool boot_ok() const { return boot_.loaded != 0; }
    Scene *field() { return field_.get(); }
    std::string CoverState() const;  // (tests: FFD_COVER_LOG)
    void OpenField();  // FieldSceneInit
    void CloseField();  // FieldSceneEnd
    uint64_t ticks() const { return ticks_; }
    // B7: the interpolation fraction the next Render draws at, and the clock (frame log / gate canary).
    double fraction() const { return clock_.fraction(); }
    const PresentClock &clock() const { return clock_; }
    PadInput &input() { return input_; }
    GameAssets &assets() { return assets_; }
    SaveStore &saves() { return *saves_; }  // save.bin (game/save_live.h)
    const GameAssets &assets() const { return assets_; }
    const render::Viewport &view() const { return viewport_; }
    int window_height() const { return window_h_; }  // drawable pixels (GL viewport flips)
    int window_width() const { return window_w_; }    // (T89 (b): the fill log's whole-frame measure)
    // Sound helpers (no-ops without a SoundSystem).
    void PlayBgm(int id);
    void PlaySe(int id);
    void PlayJingle(int id);
    void PlaySe2(int id);
    // T143: ModeBattlePause's ReserveSE2 -- dropped (still traced as ordered) when fixes::EncounterSoundOnce says the SE channel already
    // started this encounter's sound 8.
    void PlayEncounterSe2(int id);
    // T145 (ENHANCEMENT): the field script's SE order; with Classic's i-mode sound on, the random battle's SE 8 (common event 257,
    // the only script that plays sound 8; the running id is its caller 262: any common event, >= 256) is dropped (still traced as ordered) and i-mode's sound plays at ModeBattlePause's SE2
    // tick -- or at once when ModeBattlePause will not play one (variable 5,1 > 1: `pause_plays` false).
    void PlayScriptSe(int id, int event_id, bool pause_plays);
    void StopSound(int channel, bool forget);
    void FadeBgm(int mode, int ticks);  // SoundCtrlClass::BGMFadeSet
    void FadeInit();                    // SoundCtrlClass::BGMFadeInit
    bool IsPlayBgm() const;
    // PARITY: ENHANCEMENT test hook (T102 (a), Milestone 185): while set, every SoundCtrlClass order above is also appended here
    // as {what, a, b} (0 ReserveBGM id,force; 1 ReserveSE; 2 ReserveSE2; 3 Stop ch,forget; 4 ReserveJINGLE; 5 BGMFadeSet
    // mode,ticks; 6 BGMFadeInit; 7 the pad UI's own SE, PlayUi: not the original's, not compared): the field trace's U lines, compared with the original's calls by emu_fieldtick.py.
    void SetSoundOrders(std::vector<std::array<int, 3>> *out) { snd_orders_ = out; }
    void PlayUi(audio::UiSound s);
    // Push the Config settings into the subsystems that read them live
    // (volumes, BGM mode); `persist` also writes config.ini.
    void ApplySettings(bool persist);
    // Milestone 221: every text in language `l` from the next frame on -- the tables' names, the help rows, an open field's and the title's.
    void SetLanguage(fs::Language l);

    // FieldMapStart(map id): the map the next Field scene opens.
    void set_field_start_map(int map_id) { field_start_map_ = map_id; }
    // Title Load Game / Resume: the save.bin slot the field opens from (0..14, 15 the suspend image; -1 = New Game).
    void set_load_slot(int slot) { load_slot_ = slot; }
    int load_slot() const { return load_slot_; }
    int field_start_map() const { return field_start_map_; }
    int field_start_chapter() const { return field_start_chapter_; }
    int field_start_event() const { return field_start_event_; }
    int field_start_battle() const { return field_start_battle_; }
    int field_oblique() const { return field_oblique_; }
    int field_x() const { return field_x_; }
    int field_y() const { return field_y_; }
    bool no_encounters() const { return no_encounters_; }
    int start_gil() const { return start_gil_; }
    const std::vector<std::array<int, 3>> &start_flags() const { return start_flags_; }
    const std::vector<std::array<int, 3>> &start_vars() const { return start_vars_; }
    const std::vector<std::pair<int, int>> &start_items() const { return start_items_; }
    const std::vector<int> &start_magic() const { return start_magic_; }
    const std::vector<int> &start_jobs() const { return start_jobs_; }
    const std::vector<std::pair<int, int>> &start_hp() const { return start_hp_; }
    const std::vector<std::array<int, 3>> &start_word() const { return start_word_; }
    const std::vector<std::pair<int, int>> &start_row() const { return start_row_; }
    const std::vector<std::pair<int, std::string>> &start_name() const { return start_name_; }
    const std::vector<std::array<int, 4>> &start_job() const { return start_job_; }
    const std::vector<std::array<int, 3>> &start_ability() const { return start_ability_; }
    const std::vector<int> &start_party() const { return start_party_; }
    const std::vector<std::vector<int>> &start_groups() const { return start_groups_; }

private:
    std::vector<std::array<int, 3>> *snd_orders_ = nullptr;  // (SetSoundOrders)
    uint64_t se8_tick_ = 0;  // (T143: the tick of the last SE-channel order of sound 8; se_last_ the last SE ordered)
    int se_last_ = -1;
    bool pad_sound_ = false;  // (PlayUi: the pad UI's own sound -- ENHANCEMENT, T102 (b) -- traced as what 7)
    void Order(int what, int a, int b = 0) {
        if (snd_orders_) snd_orders_->push_back({pad_sound_ ? 7 : what, a, b});
    }
    void Tick();
    void LoadBoot();
    int32_t scenario_count_ = 0;
    void SettingNames();  // the records' names and the help's rows in the language

    GameAssets assets_;
    std::unique_ptr<SaveStore> saves_;
    PadInput input_;
    gmain::State main_;
    gmain::Run run_;
    gmain::BootWords boot_;
    std::unique_ptr<MainLive> main_live_;
    std::unique_ptr<Scene> field_;
    PresentClock clock_;  // B7: the fixed-step presentation clock
    uint64_t ticks_ = 0;
    int window_h_ = 0;
    int window_w_ = 0;
    render::Viewport viewport_;  // last frame's view, for touch mapping
    bool integer_scale_ = false;
    int field_start_map_ = 1;
    int field_start_chapter_ = 0;
    int load_slot_ = -1;
    int field_start_event_ = -1;
    int field_start_battle_ = -1;
    int field_oblique_ = -1;
    int field_x_ = -1, field_y_ = -1;
    bool no_encounters_ = false;
    int start_gil_ = 0;
    std::vector<std::array<int, 3>> start_flags_;
    std::vector<std::array<int, 3>> start_vars_;
    std::vector<std::pair<int, int>> start_items_;
    std::vector<std::pair<int, int>> start_hp_;
    std::vector<std::array<int, 3>> start_word_;
    std::vector<std::pair<int, int>> start_row_;
    std::vector<std::pair<int, std::string>> start_name_;
    std::vector<std::array<int, 4>> start_job_;
    std::vector<std::array<int, 3>> start_ability_;
    std::vector<int> start_magic_;
    std::vector<int> start_jobs_;
    std::vector<int> start_party_;
    std::vector<std::vector<int>> start_groups_;
};

}  // namespace ffd::game
