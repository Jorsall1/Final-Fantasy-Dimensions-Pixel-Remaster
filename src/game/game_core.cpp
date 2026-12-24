// game_core.cpp -- see game_core.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: PLATFORM SDL main loop around GameClass::run

#include "game/event_sweep.h"
#include "game/original_fixes.h"
#include "game/pad_crawl.h"
#include "game/game_core.h"
#include "game/lang.h"
#include "game/frame_prof.h"
#include "game/cheats.h"

#include "game/text_room.h"

#include "fs/rom_loaders.h"

#include <cstdlib>
#include <cstring>

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "game/field_scene.h"
#include "game/hand_cursor.h"
#include "game/interp_probe.h"
#include "game/main_live.h"
#include "game/save_live.h"

namespace ffd::game {

namespace {

bool LoadObbTexture(const fs::ObbArchive &obb, const char *name, render::Texture *out, std::string *error) {
    std::vector<uint8_t> bytes;
    if (!obb.Read(name, &bytes)) {
        if (error) *error = std::string("main.obb: missing ") + name;
        return false;
    }
    std::string why;
    if (!render::LoadTexture(bytes.data(), bytes.size(), out, &why)) {
        if (error) *error = std::string(name) + ": " + why;
        return false;
    }
    return true;
}

}  // namespace

const char *SceneName(SceneId id) {
    switch (id) {
        case SceneId::Boot: return "Boot";
        case SceneId::Title: return "Title";
        case SceneId::Field: return "Field";
        case SceneId::Battle: return "Battle";
        case SceneId::Error: return "Error";
    }
    return "?";
}

GameCore::GameCore() : saves_(std::make_unique<SaveStore>()) {}
GameCore::~GameCore() = default;

// PARITY: PLATFORM the pictures, the messages and the options the program starts with (what BootSceneInit, VERIFIED in
// game/game_main.cpp, asks for is loaded here)
bool GameCore::Init(const fs::ObbArchive &obb, const fs::DataRoot &, const Options &opt, std::string *error) {
    GameAssets &a = assets_;
    a.obb = &obb;
    a.imode_dir = opt.imode_dir;
    a.imode_chips_dir = opt.imode_chips_dir;
    a.imode_battle_dir = opt.imode_battle_dir;
    a.imode_extract_dir = opt.imode_extract_dir;
    a.assets_root = opt.assets_root;
    a.override_dir = opt.override_dir;
    a.imode_art = opt.imode_art;
    a.sound = opt.sound;
    integer_scale_ = opt.integer_scale;
    // BootSceneInit @ 0x3dc4cc: ReadResourceImageForPNG(name, slot). The
    // border slots 7-10 (left/right/top/bottom.png) are skipped: the port's
    // view always covers the whole window.
    static constexpr struct {
        const char *name;
        int slot;
    } kSlots[] = {
        {"SQUAREENIX.png", kSlotSquareEnix},
        {"MATRIX.png", kSlotMatrix},
    };
    for (const auto &s : kSlots) {
        if (!LoadObbTexture(obb, s.name, &a.slots[s.slot], error)) return false;
    }
    if (!LoadObbTexture(obb, "sysimg0_0.dat", &a.sysimg0, error)) return false;  // INP container
    if (!a.font.Init()) {
        if (error) *error = "bitmap font init failed";
        return false;
    }

    // GameClass::LoadMessageData / SettingMessageData.
    std::vector<uint8_t> bytes;
    if (!a.ReadTexts("system_message.dat", &bytes) || !a.messages.Parse(bytes, error)) {
        if (error && error->empty()) *error = "main.obb: system_message.dat";
        return false;
    }
    a.has_save = false;  // the title checks the save files
    LoadBoot();
    a.settings.port_rows = opt.port_rows;
    if (std::getenv("FFD_DEFAULT_SETTINGS") == nullptr && LoadSettings(&a.settings))
        std::printf("game: config.ini loaded\n");
    // Milestone 221 (PHASE3.md THE SETTING): the language is the player's (config.ini, default English), not the phone's res/raw/language.dat.
    fs::Language language = lang::FromKey(a.settings.language);
    if (const char *t = std::getenv("FFD_LANGUAGE"))  // PARITY: ENHANCEMENT tests (game/text_probe.cpp): the texts of language 0..5; 6: Spanish
        if (*t >= '0' && *t <= '6' && !t[1]) language = static_cast<fs::Language>(*t - '0');
    SetLanguage(language);
    if (a.settings.port_rows) ApplyBindings(&a.settings);  // (T11; a replay's run keeps the default buttons)
    if (const char *o = std::getenv("FFD_ORIGINAL"); o && *o) {  // PARITY: ENHANCEMENT switch: the original's behaviour (tests, sweeps)
        a.settings.autosave_entry = a.settings.save_anywhere = a.settings.dash = a.settings.always_dash = a.settings.message_typing = a.settings.pad_looks = a.settings.talk_walking = a.settings.quick_save_keep = a.settings.keep_settings_on_load = a.settings.ride_speed_fix = a.settings.status_cycle = a.settings.float_shown = a.settings.vehicle_keys = a.settings.deck_hand = a.settings.encounter_sound_once = a.settings.imode_encounter_sound = a.settings.declick = false;
        a.settings.menu_looks_original = true;  // (T66 / T73: Android's member pictures, the Change of +0x5f0)
        a.settings.random_encounters = 2;  // (T50: the Cheat tab's defaults = the original)
        a.settings.all_jobs = a.settings.all_jobs_drop = false;  // (T150)
        a.settings.exp_mult = a.settings.ap_mult = a.settings.jp_mult = a.settings.gil_mult = 2;
        std::printf("game: the port's behaviour features off (FFD_ORIGINAL)\n");
    }
    if (const char *e = std::getenv("FFD_ALL_JOBS"); e && *e) a.settings.all_jobs = *e == '1';  // PARITY: ENHANCEMENT test switch (T150: block t150)
    if (std::getenv("FFD_VEHICLE_KEYS")) a.settings.vehicle_keys = true;  // PARITY: ENHANCEMENT test switch (T87: the vehicle keys alone, block t87's traces)
    if (std::getenv("FFD_MESSAGE_TYPING")) a.settings.message_typing = true;  // PARITY: ENHANCEMENT test switch (T155: T17's typing alone, block t155's trace)
    if (std::getenv("FFD_TALK_WALKING")) a.settings.talk_walking = true;  // PARITY: ENHANCEMENT test switch (T142: T47's feed with the vehicle keys, block t142's traces)
    if (a.settings.all_jobs) std::printf("cheat: all jobs on\n");  // PARITY: ENHANCEMENT T150's log
    if (const GameSettings &c = a.settings; c.random_encounters != 2 || c.exp_mult != cheats::kMultOne || c.ap_mult != cheats::kMultOne ||
                                             c.jp_mult != cheats::kMultOne || c.gil_mult != cheats::kMultOne)  // PARITY: ENHANCEMENT T50's log
        std::printf("cheat: rows encounters %s, exp %s, ap %s, jp %s, gil %s\n", c.random_encounters == 2 ? "on" : c.random_encounters ? "half" : "off", cheats::kMultName[c.exp_mult],
                    cheats::kMultName[c.ap_mult], cheats::kMultName[c.jp_mult], cheats::kMultName[c.gil_mult]);
    ApplySettings(false);
    std::printf("game: %zu message tables, %zu system messages, language %d\n", a.messages.table_count(),
                a.messages.message_count(0), static_cast<int>(lang::Current()));

    field_start_map_ = opt.field_map;
    field_start_chapter_ = opt.field_chapter;
    field_start_event_ = opt.field_event;
    field_start_battle_ = opt.field_battle;
    field_oblique_ = opt.field_oblique;
    field_x_ = opt.field_x;
    field_y_ = opt.field_y;
    no_encounters_ = opt.no_encounters;
    start_gil_ = opt.start_gil;
    start_flags_ = opt.start_flags;
    start_vars_ = opt.start_vars;
    start_items_ = opt.start_items;
    start_magic_ = opt.start_magic;
    start_jobs_ = opt.start_jobs;
    start_hp_ = opt.start_hp;
    start_word_ = opt.start_word;
    start_row_ = opt.start_row;
    start_name_ = opt.start_name;
    start_job_ = opt.start_job;
    start_ability_ = opt.start_ability;
    start_party_ = opt.start_party;
    start_groups_ = opt.start_groups;
    main_live_ = std::make_unique<MainLive>(*this, main_);
    main_live_->StartAt(static_cast<int32_t>(opt.first_scene));
    return true;
}

void GameCore::Shutdown() {
    main_live_.reset();
    field_.reset();
    for (render::Texture &t : assets_.slots) render::DestroyTexture(&t);
    render::DestroyTexture(&assets_.sysimg0);
    assets_.font.Shutdown();
}

SceneId GameCore::scene() const { return static_cast<SceneId>(main_.mode); }

void GameCore::OpenField() {
    field_ = std::make_unique<FieldScene>();
    field_->Enter(*this);
}

// PARITY: ENHANCEMENT test log (observer; FFD_COVER_LOG)
std::string GameCore::CoverState() const { return std::to_string(main_.mode) + (field_ ? " " + field_->CoverState() : ""); }

void GameCore::CloseField() { field_.reset(); }

void GameCore::OnEvent(const platform::Event &ev) {
    platform::Event e = ev;
    if (e.type == platform::EventType::TouchDown || e.type == platform::EventType::TouchMove ||
        e.type == platform::EventType::TouchUp) {
        // Window pixels -> the base 640x384 layout (the engine's touch
        // scale), i.e. view coordinates minus the safe-area offset.
        const render::Viewport &vp = viewport_;
        if (vp.w > 0 && vp.h > 0 && vp.scale > 0.f) {
            e.x = static_cast<int>(std::floor(static_cast<float>(e.x - vp.x) / vp.scale - vp.safe_x));
            e.y = static_cast<int>(std::floor(static_cast<float>(e.y - vp.y) / vp.scale - vp.safe_y));
        }
    }
    input_.OnEvent(e);
}

// PARITY: ENHANCEMENT fixed 30 Hz logic tick decoupled from rendering (MainScene::Run @ 0x3f678c locks 30 FPS)
void GameCore::Tick() {
    // GameClass::run inner loop: input sample, MainFunc, ChangeMainFunc.
    input_.BeginTick();
    ++ticks_;
    if (main_live_) main_live_->Step();
    if (assets_.sound) assets_.sound->Sync();  // SoundCtrlClass::SyncUpdate ends GameClass::run @ 0x3d7c74
}

// PARITY: ENHANCEMENT fixed 30 Hz logic tick decoupled from rendering (B7: game/present_clock.h)
int GameCore::Advance(double dt_seconds) {
    // The tick-rate canary (tools/run_tests.sh): FFD_TICK_CANARY=1 doubles the logic step rate, which the
    // real-time pacing check must reject.
    static const bool canary = std::getenv("FFD_TICK_CANARY") != nullptr;
    clock_.set_rate_scale(canary ? 2 : 1);
    const int n = clock_.Feed(dt_seconds);
    for (int i = 0; i < n; ++i) Tick();
    return n;
}

void GameCore::BeginView(int width, int height) {
    int in_x = 0, in_y = 0, corner = 0;  // (0 on the PC)
    platform::ScreenInsets(&in_x, &in_y, &corner);
    const int side = std::max(in_x, corner);  // (a window in the screen's corner: clear of the round part from its radius on)
    if (corner > 0) {  // the 640 x 384 layout's own corner cut off by the screen's: 0.293 of the radius in from both sides frees it
        const render::Viewport p = render::ComputeView(width, height, kScreenW, kScreenH, false);
        const float r = static_cast<float>(corner), dx = r - p.safe_x * p.scale, dy = r - p.safe_y * p.scale;
        if (dx > 0.f && dy > 0.f && dx * dx + dy * dy > r * r) {
            const int in = static_cast<int>(std::ceil(r * 0.293f));
            in_x = std::max(in_x, in), in_y = std::max(in_y, in);
        }
    }
    const float scene_scale = field_ && main_.mode == gmain::kField && !integer_scale_ ? field_->ViewScale(width - 2 * in_x, height - 2 * in_y) : 0.f;
    viewport_ = scene_scale > 0.f ? render::ComputeViewAtScale(width, height, kScreenW, kScreenH, scene_scale)
                  : in_x || in_y  ? render::ComputeViewInside(width, height, kScreenW, kScreenH, in_x, in_y)
                                  : render::ComputeView(width, height, kScreenW, kScreenH, integer_scale_);
    if (side || in_y) {  // (whole i-mode pixels, as the windows)
        viewport_.edge_x = std::ceil(static_cast<float>(side) / viewport_.scale * 0.5f) * 2.f;
        viewport_.edge_y = std::ceil(static_cast<float>(in_y) / viewport_.scale * 0.5f) * 2.f;
    }
    window_h_ = height, window_w_ = width;
    render::Begin2D(width, height);
    render::Clear({0.f, 0.f, 0.f, 1.f});
    render::BeginVirtual(height, viewport_);
}

void GameCore::Render(int width, int height) {
    prof::Begin();  // (T62 (d): the hitch line's parts of the draw)
    BeginView(width, height);
    prof::Mark("begin_view");
    // (C1, M208: the frame FFD_C1_SHOTS takes is drawn at alpha 1 -- exactly the last tick's state, positions and poses alike --
    // as tools/c1/field_frame.py's original draw after that tick; PARITY: ENHANCEMENT test tool)
    const float alpha = C1ShotPending() ? 1.f : static_cast<float>(clock_.fraction());
    interp::BeginFrame(ticks_, alpha);
    if (main_live_) main_live_->Draw(alpha);
    prof::Mark("scene");
    cursor::EndFrame(ticks_);
    crawl::EndFrame();
    textroom::EndFrame(ticks_);
    prof::Mark("checks");
}

// PARITY: GLUE-ADAPTER the game's SoundCtrlClass::Reserve* calls -> the verified sound control (audio/sound_ctrl.h)
void GameCore::PlayBgm(int id) {
    Order(0, id);
    if (assets_.sound) assets_.sound->ReserveBgm(id);
}

// PARITY: GLUE-ADAPTER SoundCtrlClass::ReserveSE
void GameCore::PlaySe(int id) {
    static const bool se_log = std::getenv("FFD_SE_LOG") != nullptr;  // (T41: the SE ids played, for the sound-log checks)
    if (se_log) std::printf("se: %d\n", id);
    // (FFD_C3_CANARY=wrongse, Milestone 188, C3 rule (b)'s canary: the pad's cursor sound swapped -- SE 2, the heal / save sound)
    static const bool wrongse = [] { const char *c = std::getenv("FFD_C3_CANARY"); return c && std::string(c) == "wrongse"; }();
    if (wrongse && id == 1) id = 2;
    crawl::Se(id);
    Order(1, id);
    // (FFD_T102_CANARY=menuvol, T102 (c)'s canary: SE 1 -- the menus' sound -- puts the SE volume back to 100: it ignores the SE row)
    static const bool menuvol = [] { const char *c = std::getenv("FFD_T102_CANARY"); return c && std::string(c) == "menuvol"; }();
    if (menuvol && id == 1 && assets_.sound) assets_.sound->SetVolumes(assets_.settings.bgm_volume, 100);
    if (assets_.sound) assets_.sound->ReserveSe(id);
    se_last_ = id;
    if (id == 8) se8_tick_ = ticks_;
}

// PARITY: GLUE-ADAPTER SoundCtrlClass::ReserveSE2
void GameCore::PlaySe2(int id) {
    Order(2, id);
    if (assets_.sound) assets_.sound->ReserveSe2(id);
}

// PARITY: ENHANCEMENT T145 (Milestone 205, game/original_fixes.h): the field script's ReserveSE
void GameCore::PlayScriptSe(int id, int event_id, bool pause_plays) {
    const GameSettings &st = assets_.settings;
    if (id == 8 && event_id >= 256 &&  // (a common event: 262 calls 257, the only script with SE 8)
        fixes::ImodeEncounterSound(st.imode_encounter_sound, st.battle_classic, assets_.sound && assets_.sound->has_imode_se())) {
        Order(1, id);  // (the verified logic ordered it: the trace keeps it)
        se_last_ = id;
        se8_tick_ = ticks_;
        if (pause_plays) {
            std::printf("audio: se 8 dropped (T145: i-mode's sound plays at the battle pause)\n");
        } else {
            std::printf("audio: se 8 dropped (T145: i-mode's sound now: no pause sound follows)\n");
            assets_.sound->PlayImodeSe();
        }
        return;
    }
    PlaySe(id);
}

// PARITY: ENHANCEMENT T143 (Milestone 204, game/original_fixes.h): ModeBattlePause's ReserveSE2(8) after the script's SE 8
void GameCore::PlayEncounterSe2(int id) {
    const GameSettings &st = assets_.settings;
    if (id == 8 &&
        fixes::ImodeEncounterSound(st.imode_encounter_sound, st.battle_classic, assets_.sound && assets_.sound->has_imode_se())) {
        Order(2, id);  // (traced as ordered)
        std::printf("audio: se2 8 -> i-mode's encounter sound (T145)\n");
        assets_.sound->PlayImodeSe();
        return;
    }
    if (fixes::EncounterSoundOnce(assets_.settings.encounter_sound_once, id, se_last_, ticks_ - se8_tick_, se8_tick_ != 0)) {
        Order(2, id);  // (the verified logic ordered it: the trace keeps it)
        std::printf("audio: se2 %d dropped (T143: the SE channel started it %llu ticks ago)\n", id,
                    static_cast<unsigned long long>(ticks_ - se8_tick_));
        return;
    }
    PlaySe2(id);
}

// PARITY: GLUE-ADAPTER SoundCtrlClass::ReserveJINGLE
void GameCore::PlayJingle(int id) {
    Order(4, id);
    if (assets_.sound) assets_.sound->ReserveJingle(id);
}

// PARITY: GLUE-ADAPTER SoundCtrlClass::Stop
void GameCore::StopSound(int channel, bool forget) {
    Order(3, channel, forget ? 1 : 0);
    if (assets_.sound) assets_.sound->Stop(channel, forget);
}

// PARITY: GLUE-ADAPTER SoundCtrlClass::BGMFadeSet
void GameCore::FadeBgm(int mode, int ticks) {
    Order(5, mode, ticks);
    if (assets_.sound) assets_.sound->FadeBgm(mode, ticks);
}

// PARITY: GLUE-ADAPTER SoundCtrlClass::BGMFadeInit
void GameCore::FadeInit() {
    Order(6, 0);
    if (assets_.sound) assets_.sound->FadeInit();
}

// PARITY: GLUE-ADAPTER SoundCtrlClass::IsPlayBGM (no sound system: nothing plays)
bool GameCore::IsPlayBgm() const { return assets_.sound && assets_.sound->IsPlayBgm(); }

// PARITY: ENHANCEMENT the pad UI's own sounds. T102 (b) (Milestone 184): the original's menus play the game's own sound bank for every
// touch -- MenuClass / BattleClass / GameClass::TitleScene: SE 1 for a pick, a list step and a close, SE 3 for a refusal; res/raw's
// ok / cancel / select / failed.ogg are the dead Java playSound route (no native caller, FUNCTION_MAP). So the pad's moves, picks and
// closes play SE 1 and its refusals SE 3, through the verified sound control (the SE volume, the SE channel). FFD_T102_CANARY=ui: the
// old res/raw sounds (tools/pad_crawl.py must fail: no SE on the moves); =double: each twice.
void GameCore::PlayUi(audio::UiSound s) {
    static const std::string canary = [] { const char *c = std::getenv("FFD_T102_CANARY"); return std::string(c ? c : ""); }();
    if (canary == "ui") {
        if (assets_.sound) assets_.sound->PlayUi(s);
        return;
    }
    pad_sound_ = true;
    PlaySe(s == audio::UiSound::Failed ? 3 : 1);
    if (canary == "double") PlaySe(s == audio::UiSound::Failed ? 3 : 1);  // (FFD_T102_CANARY=double: every pad sound twice)
    pad_sound_ = false;
}

// PARITY: ENHANCEMENT test canary (Milestone 150, T10)
bool SettingCanary(const char *group) {
    static const char *const c = std::getenv("FFD_SETTING_CANARY");
    return c && std::strcmp(c, group) == 0;
}

void GameCore::ApplySettings(bool persist) {
    GameSettings &st = assets_.settings;
    st.Clamp();
    if (assets_.sound && !SettingCanary("sound")) {
        assets_.sound->SetVolumes(st.bgm_volume, st.se_volume);
        assets_.sound->SetBgmOriginal(st.bgm_original);
        assets_.sound->SetDeclick(st.declick);  // (T156)
    }
    if (persist) {
        if (SaveSettings(st)) std::printf("game: config.ini saved\n");
        else std::printf("game: config.ini could not be written\n");
    }
}

}  // namespace ffd::game
