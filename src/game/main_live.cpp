// main_live.cpp -- see main_live.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: GLUE-ADAPTER the verified scene machine's calls -> the port's scenes, sound, files, pad and renderer

#include "game/main_live.h"
#include "game/lang.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "game/field_fx.h"
#include "game/field_load.h"
#include "game/field_scene.h"
#include "game/hand_cursor.h"
#include "game/imode_sys.h"
#include "game/menu_view_live.h"
#include "game/save_live.h"
#include "game/unhandled.h"

namespace ffd::game {

// PARITY: ENHANCEMENT (Milestone 145, PHASE2.md T6) the Autosave entry is offered: the setting, IsSusupendSaveEnable and LoadSuspendData's checks
bool MainLive::AutosaveOffered() {
    SaveStore &store = game_.saves();
    return game_.assets().settings.autosave_entry && savebin::IsSusupendSaveEnable(store.slots) && store.Check(game_, savebin::kSuspendSlot);
}

namespace {

using platform::Key;
namespace gm = gmain;

// The minors' notice (0x319ad6: shown by the original in Japanese only): the key of its text, lang_ja.inc has the original's words.
constexpr const char *kNotice = "To minors:\nPlease obtain a guardian's consent\nbefore using this game.\n\n"
                                "Decide how to use the game (play time\netc.) together with your guardian.";
constexpr float kButtonX = 448.f, kButtonW = 144.f, kButtonH = 40.f;

float F(int32_t v) {
    float f;
    std::memcpy(&f, &v, 4);
    return f;
}
int32_t Bits(float f) {
    int32_t v;
    std::memcpy(&v, &f, 4);
    return v;
}
render::Color Rgba(int32_t v) { return ViewColor(v); }

}  // namespace

// PARITY: ENHANCEMENT the pad's keys
int32_t PadWord(const PadInput &in, int mode) {
    const auto on = [&](Key k) { return mode == 0 ? in.Held(k) : mode == 1 ? in.Pressed(k) : in.Repeat(k); };
    int32_t w = 0;
    if (on(Key::Up)) w |= 0x4;
    if (on(Key::Down)) w |= 0x100;
    if (on(Key::Left)) w |= 0x10;
    if (on(Key::Right)) w |= 0x40;
    if (on(Key::Confirm) || on(Key::Start) || (mode == 0 ? in.TouchDown() : in.TouchPressed())) w |= 0x20;
    if (on(Key::Menu)) w |= 0x200000;
    if (on(Key::Cancel)) w |= 0x400000;
    return w;
}

// PARITY: GLUE-ADAPTER the renderer of the VERIFIED sprites::List::Draw
void DrawSprites(GameCore &game, sprites::List &list, float ox, float oy) {
    struct Gfx final : sprites::Gfx {
        GameCore &g;
        float ox, oy;
        int32_t color = -1;
        Gfx(GameCore &x, float a, float b) : g(x), ox(a), oy(b) {}
        bool TextureSize(int32_t, int32_t *, int32_t *) override { return false; }  // (pictures: only the hand, hand_cursor.h)
        void Image(int32_t, float, float, float, float, float, float, float, float, int32_t, int32_t) override {}
        void Color(int32_t c) override { color = c; }
        void Rect(int32_t x, int32_t y, int32_t w, int32_t h) override {
            FillRect(x, y, w, 1), FillRect(x, y + h, w, 1), FillRect(x, y, 1, h), FillRect(x + w, y, 1, h);
        }
        void FillRect(int32_t x, int32_t y, int32_t w, int32_t h) override {
            const bool all = w >= 640;  // (a full fill covers the port's wider view)
            render::FillRect(all ? 0.f : ox + static_cast<float>(x), h >= 384 ? 0.f : oy + static_cast<float>(y),
                             all ? static_cast<float>(g.view().vw) : static_cast<float>(w),
                             h >= 384 ? static_cast<float>(g.view().vh) : static_cast<float>(h), ViewColor(color));
        }
        void Text(const std::string &s, int32_t x, int32_t y, int32_t) override {
            g.assets().font.Draw(s, ox + static_cast<float>(x), oy + static_cast<float>(y), 2, ViewColor(color));
        }
        void TextBreak(const std::string &s, int32_t x, int32_t y, int32_t a) override { Text(s, x, y, a); }
    } g(game, ox, oy);
    list.Draw(g);
}

// The title's Settings changed the language: the logo's effect again, the language's own one (TitleSceneInit's 0x47 / 0x4b), at its end as
// after the first key (kEffectSkip); its place stays the slide's.
// PARITY: ENHANCEMENT (Milestone 221, PHASE3.md JAPANESE'S TITLE)
void MainLive::LanguageChanged() {
    s_.language = static_cast<int32_t>(game_.assets().language);
    if (s_.mode != gm::kTitle || !logo_) return;
    Call(gm::kReleaseEffectWork, {});
    Call(gm::kInitEffectWork, {0x23});
    s_.has_effect = Call(gm::kEffectPlay, {7, s_.language == 0 ? 0x47 : 0x4b}) != 0;
    if (s_.has_effect) Call(gm::kEffectSkip, {});
}

void MainLive::StartAt(int32_t mode) {
    s_.mode = s_.next_mode = mode;
    s_.ready = 1;
    if (mode == gm::kField) Call(gm::kFieldSceneInit, {});
    else gm::BootSceneInit(*this, s_);
}

// PARITY: GLUE-ADAPTER the pad's keys as the App's words, then the VERIFIED GameClass::run
void MainLive::Step() {
    PadInput &in = game_.input();
    gm::Run &r = game_.run();
    s_.language = static_cast<int32_t>(game_.assets().language);
    r.pad_held = r.new_held = 0;
    if (s_.mode == gm::kField) {
        r.new_held = PadWord(in, 0);
        r.new_trig = PadWord(in, 1);
    } else {
        r.new_trig = in.AnyConfirm() ? 0x100020 : 0;
        if (s_.mode == gm::kBoot && in.Pressed(Key::Cancel)) r.new_trig |= 0x100020;
        if (s_.mode == gm::kError && in.Pressed(Key::Cancel)) r.new_trig |= 0x400000;
    }
    const Scene *f = game_.field();
    if (!f || !f->paused()) ++clock_;
    gm::RunStep(*this, s_, r);
}

// The steps' clock: 30 a second, the same in every run (the original reads the wall clock after each step).
// PARITY: GLUE-ADAPTER GetCurrentTimeMillis
int64_t MainLive::Now() { return static_cast<int64_t>(clock_) * 1000 / 30; }

// PARITY: GLUE-ADAPTER what GameClass::run calls around the main function
int32_t MainLive::Call(gm::RunFn fn, std::initializer_list<int32_t>) {
    switch (fn) {
        case gm::kRunMainFunc: MainStep(); return 0;
        case gm::kRunChangeMainFunc:
            if (s_.mode != s_.next_mode)
                std::printf("scene: %s -> %s at tick %llu\n", SceneName(static_cast<SceneId>(s_.mode)),
                            SceneName(static_cast<SceneId>(s_.next_mode)), static_cast<unsigned long long>(game_.ticks()));
            gm::ChangeMainFunc(*this, s_);
            return 0;
        case gm::kRunInitialize: return 1;
        case gm::kRunSaveSystem: savebin::FlushSystemSave(game_.saves().file, game_.saves().slots.sys); return 1;
        // Android's lost GL context, the touch panel and the font cache; the palettes step in the scenes (FieldScene::Tick), the
        // sound in GameCore::Tick.
        case gm::kRunTouchClear: case gm::kRunRecreate: case gm::kRunTextureCount: case gm::kRunHasFont: case gm::kRunTextureOn:
        case gm::kRunFontResume: case gm::kRunInitFont: case gm::kRunPurchaseResume: case gm::kRunSoundResume: case gm::kRunBattleResume:
        case gm::kRunRecreateCheck: case gm::kRunFontTexture: case gm::kRunCheckFont: case gm::kRunTouchUpdate: case gm::kRunPaletteSync:
        case gm::kRunFontSync: case gm::kRunSoundSync: return 0;
    }
    return 0;
}

// PARITY: GLUE-ADAPTER the VERIFIED MainFunc with the logo effect's once-a-step words
void MainLive::MainStep() {
    sprites_.Reset();
    if (logo_) logo_->StepPrev();
    const int32_t was = s_.state;
    gm::MainFunc(*this, s_);
    if (logo_ && effect_) {  // (MtxEfcData::Draw's state writes, once a step)
        for (uint64_t i = 0; i < 3; ++i) logo_->Set(effect_ + 0x20 + 4 * i, s_.logo[i]);
        struct Null final : mtx::EfcGfx {
        } g;
        mtx::EfcDraw(*logo_, g, effect_, 0);
    }
    if (s_.mode == gm::kTitle && s_.state == gm::kTitleSlide && was == gm::kTitleTouch) {
        // (Milestone 150: the entries offered, e.g. Load Game only with a save or, with T6's row On, an autosave)
        std::string names;
        for (const Button &b : buttons_)
            names += (names.empty() ? "" : ", ") + (b.id == kSettingsItem ? std::string("Settings") : std::string(game_.assets().Msg(375 + b.id)));
        std::printf("title: menu open at tick %llu: %s\n", static_cast<unsigned long long>(game_.ticks()), names.c_str());
    }
}

const MainLive::Button *MainLive::Item(int32_t id) const {
    for (const Button &b : buttons_)
        if (b.id == id) return &b;
    return nullptr;
}

// MenuWidget::Update on the title's buttons: the pad's mark is the original's selected item, so Confirm is its second tap.
void MainLive::PickItem() {
    PadInput &in = game_.input();
    pick_ = -1;
    if (buttons_.empty()) return;
    const int n = static_cast<int>(buttons_.size());
    int at = 0;
    while (at < n && buttons_[static_cast<size_t>(at)].id != s_.selected) ++at;
    if (at == n) at = 0, s_.selected = buttons_[0].id;
    const int before = at;
    if (in.Repeat(Key::Down)) at = (at + 1) % n;
    if (in.Repeat(Key::Up)) at = (at + n - 1) % n;
    if (at != before) {
        s_.selected = buttons_[static_cast<size_t>(at)].id;
        std::printf("title: cursor %d at tick %llu\n", at, static_cast<unsigned long long>(game_.ticks()));
        game_.PlayUi(audio::UiSound::Select);
    }
    if (in.AnyConfirm()) pick_ = s_.selected;
    if (in.TouchPressed())
        for (const Button &b : buttons_) {
            const float x = static_cast<float>(in.touch_x()) - kButtonX, y = static_cast<float>(in.touch_y() - b.y);
            if (x >= 0.f && x < kButtonW && y >= 0.f && y < kButtonH) pick_ = b.id;
        }
    if (pick_ >= 0 && pick_ == s_.selected) {
        std::printf("title: select \"%s\"\n", pick_ == kSettingsItem ? "Settings" : std::string(game_.assets().Msg(375 + pick_)).c_str());
        game_.PlayUi(audio::UiSound::Ok);  // (the widget's own tap sound)
    }
    // PARITY: ENHANCEMENT (Milestone 149, T10) the title's Settings: the port's own row, answered here; the VERIFIED TitleScene never
    // sees it taken (FFD_CONFIG_CANARY=title: not answered -> block settings must fail)
    if (pick_ == kSettingsItem && s_.selected == kSettingsItem) {
        pick_ = -1;
        const char *c = std::getenv("FFD_CONFIG_CANARY");
        if (!c || std::strcmp(c, "title") != 0) {
            settings_before_ = game_.assets().settings;
            settings_.Open(game_, false);
        }
    }
}

// PARITY: ENHANCEMENT (Milestone 149, T10) the title's buttons with Settings under Help: the five placed by the VERIFIED
// SetTitleSceneSelectMode's own rule (step 20 / (n / 2) + 28, the last ending at 336) for n + 1 items
void MainLive::AddSettingsItem() {
    const int32_t n = static_cast<int32_t>(buttons_.size()) + 1;
    buttons_.push_back({kSettingsItem, -1, 0});
    const int32_t step = 20 / std::max(n / 2, 1) + 28;
    int32_t y = 336 - n * step;
    for (Button &b : buttons_) b.y = y, y += step;
}

// MenuInit(0xb): the help page on a new game's records.
void MainLive::OpenHelp() {
    help_ = std::make_unique<Help>();
    help_->vm.NewGame();
    help_->vm.set_language(static_cast<int>(game_.assets().language));
    help_->battle.SetBag(&help_->vm);
    std::vector<std::string> names;
    for (int k = 0; k < ability::kRosterSize; ++k)
        names.emplace_back(game_.assets().messages.Get(4, k, game_.assets().language).substr(0, 0x2f));
    help_->battle.NewGameRecords(game_, {}, names);
    help_->menu.Bind(&help_->vm, &help_->battle);
    help_->menu.set_help(0, 0, true);
    help_->menu.Open(game_, 0xb, {}, 0, nullptr, nullptr, nullptr, false);
    s_.menu_on = help_->menu.active() ? 1 : 0;
    s_.menu_done = 0;
}

int32_t MainLive::Call(gm::Fn fn, std::initializer_list<int32_t> args) {
    const int32_t *a = args.begin();
    PadInput &in = game_.input();
    GameAssets &as = game_.assets();
    SaveStore &store = game_.saves();
    switch (fn) {
        // The scenes.
        case gm::kFieldScene: {
            const SceneId next = game_.field()->Tick(game_);
            if (next != SceneId::Field) gm::ModeChange(s_, static_cast<int32_t>(next));  // (EndBattle after a defeat, a failed load)
            return 0;
        }
        // (A Clear left without saving forces a change from the field to the field before its wipe to the title: the original's
        // FieldSceneEnd / FieldSceneInit then load no map, so the scene stays and only the save scene over it ends.)
        case gm::kFieldSceneInit:
            if (!game_.field()) game_.OpenField();
            return 0;
        case gm::kFieldSceneEnd:
            if (s_.next_mode == gm::kField) game_.field()->Restart();
            else game_.CloseField();
            return 0;
        case gm::kBattleScene: case gm::kBattleSceneInit: case gm::kBattleSceneEnd: return 0;  // (the battle runs inside the FieldScene)
        case gm::kSE: game_.PlaySe(a[0]); return 0;
        case gm::kSE2: game_.PlaySe2(a[0]); return 0;
        case gm::kBGMFadeInit:
            game_.FadeInit();
            return 0;
        case gm::kReserveBGM: game_.PlayBgm(a[0]); return 0;
        case gm::kSoundStop: game_.StopSound(a[0], a[1] != 0); return 0;
        // The title's file list and help.
        case gm::kStartSaveScene:
            files_.Open(game_, a[0] == 3 ? SaveScreen::Purpose::Resume : SaveScreen::Purpose::Load,
                        [this](int image, float cx, float cy, float scale, int palette) { portraits_.DrawPortrait(game_, image, cx, cy, scale, palette); }, nullptr, false);
            s_.save_exec = 1;
            return 0;
        case gm::kSaveSceneExec: {
            const SaveScreen::Result r = files_.Tick(game_);
            if (r == SaveScreen::Result::Load) game_.set_load_slot(files_.chosen());  // (FieldMapLoad / FieldMapContinue; the wipe is the scene's)
            else if (r != SaveScreen::Result::Running) s_.save_exec = 0;
            return 0;
        }
        case gm::kEndSaveScene:
            files_.Close();
            s_.save_exec = 0;
            return 0;
        case gm::kHelpDialog: return 0;  // (OpenHelp sets its first row)
        case gm::kMenuInit: OpenHelp(); return 0;
        case gm::kMenuFunc:
            if (!help_ || !help_->menu.Tick(game_)) s_.menu_done = 1;
            return 0;
        case gm::kMenuEnd:
            help_.reset();
            s_.menu_on = s_.menu_done = 0;
            return 0;
        case gm::kLoadSaveInfo: store.Refresh(game_); return 0;
        // PARITY: ENHANCEMENT (Milestone 145, PHASE2.md T6) with only an autosave the title's Load is offered too (its list then holds
        // the Autosave entry): the host's answer for file 1 / IsSaveEnable when the setting is on and slot 15 holds a valid image.
        case gm::kSlotUsed: {
            const int32_t used = store.slots.info[static_cast<size_t>(a[0]) & 15].used;
            return !used && a[0] == 0 && AutosaveOffered() ? 1 : used;
        }
        case gm::kSaveEnabled: return savebin::IsSaveEnable(store.slots) || AutosaveOffered() ? 1 : 0;
        case gm::kFieldMapStart: {
            struct Wipe final : fieldload::MapChangeHost {
                gm::State &s;
                explicit Wipe(gm::State &x) : s(x) {}
                bool ModeCheck(int32_t mode) override { return gm::ModeCheck(s, mode); }
                void ModeChange(int32_t mode) override { gm::ModeChange(s, mode); }
                void SetWipe(int32_t n, int32_t close, int32_t open) override { gm::SetWipe(s, n, close, open); }
            } h(s_);
            fieldload::MapChange m;
            fieldload::SetMapChangeSelect(h, m, a[0], a[1] != 0);
            game_.set_field_start_map(m.w[0]);
            game_.set_load_slot(-1);
            return 0;
        }
        // The logo's effect.
        case gm::kInitEffectWork: {
            logo_ = std::make_unique<FieldEffects>();
            effect_ = 0;
            std::string why;
            if (!logo_->Open(game_, &why)) {
                std::printf("title: %s\n", why.c_str());
                logo_.reset();
                return 0;
            }
            logo_->language = static_cast<int32_t>(as.language);
            mtx::BtlInitEffectWork(*logo_, a[0]);
            return 0;
        }
        case gm::kEffectPlay:
            if (!logo_) return 0;
            effect_ = mtx::BtlEffectPlay(*logo_, a[0], a[1], 0, 0, -1, 0, -1);
            if (effect_) logo_->Set<uint16_t>(effect_ + 0x18, 0);
            std::printf("title: logo effect %d: %s (%d frames, %d layers)\n", a[1], effect_ ? "made" : "missing",
                        effect_ ? logo_->S32(effect_ + 0x50) : 0, effect_ ? logo_->S32(effect_ + 0x54) : 0);
            return effect_ ? 1 : 0;
        case gm::kEffectExec: mtx::EfcExec(*logo_, effect_); return 0;
        case gm::kEffectSkip: {
            const float end = static_cast<float>(logo_->S32(effect_ + 0x50));
            if (logo_->Get<float>(effect_ + 0x34) < end) logo_->Set(effect_ + 0x34, end);
            logo_->Set<uint8_t>(effect_ + 0x18, 1);
            return 0;
        }
        case gm::kEffectPlaying: return logo_ && logo_->Get<float>(effect_ + 0x34) < static_cast<float>(logo_->S32(effect_ + 0x50));
        case gm::kEffectPos: return 0;  // (Step: the draw's is between two steps)
        case gm::kReleaseEffectWork:
            logo_.reset();
            effect_ = 0;
            return 0;
        // The title's buttons, touch.
        case gm::kTouched: return in.TouchPressed() ? 1 : 0;
        case gm::kTapped: case gm::kCloudTapped: case gm::kStartCloud: case gm::kCloudActive: case gm::kWebTo:
        case gm::kPurchaseStart: case gm::kPurchaseExec: case gm::kPurchaseEnd: return 0;  // (no cloud, shop or web page on PC)
        case gm::kWidgetNew: case gm::kWidgetFree: return 0;
        case gm::kWidgetInit: case gm::kWidgetFinal:
            if (a[0] == 0) buttons_.clear();
            return 0;
        case gm::kWidgetButton:
            buttons_.push_back({a[0], a[1], a[3]});
            if (a[0] == gm::kItemHelp) AddSettingsItem();  // (Help is always the last of the original's)
            return 0;
        case gm::kWidgetUpdate:
            if (settings_.active()) {  // (the Config over the title: the title's menu waits, its music goes on)
                pick_ = -1;
                if (settings_.Tick(game_) != ConfigScreen::Result::Running || !settings_.active()) {
                    NoteTitleRows(&as.settings, settings_before_);
                    std::printf("title: settings closed (rows changed here: %03x)\n", as.settings.title_mask);
                }
                return 0;
            }
            PickItem();
            return 0;
        case gm::kWidgetResult: return a[1] == 0 ? pick_ >= 0 : pick_;
        case gm::kWidgetReset: pick_ = -1; return 0;
        case gm::kDialogExec: return 0;  // (no dialog of the title's own: the file list keeps its, SaveScreen)
        // Boot: GameCore::Init has read the pictures, the messages and the tables already (a failure there ends the program).
        case gm::kLoadBootData: return game_.boot_ok() ? 1 : 0;
        case gm::kMemoryList: case gm::kVersion: case gm::kBlankTexture: case gm::kReadICP: case gm::kReadPNG: case gm::kLoadAnime:
        case gm::kSetAnime: case gm::kAnimeImage: case gm::kSetAnimeImage: case gm::kLoadMessages: case gm::kSettingMessageData:
        case gm::kDisposeImage: case gm::kInitGameData: case gm::kReadStartData: return 0;  // (a new game's state: FieldScene::Enter)
        case gm::kSaveSystem: savebin::FlushSystemSave(store.file, store.slots.sys); return 1;
        case gm::kTerminate: std::printf("title: quit\n"); return 0;
        case gm::kErrorFill: sprites_.BoxFSet(a[0], a[1], a[2], a[3], a[4], a[5]); return 0;
        case gm::kErrorText: sprites_.StrBreakSet(a[0] ? lang::Tr("The game could not start.\n\nCancel: quit") : std::string(), a[1], a[2], a[3], a[4]); return 0;
        default: return DrawCall(fn, a);
    }
}

// ---- Drawing ---------------------------------------------------------------------------------------------------------------

void MainLive::Draw(float alpha) {
    alpha_ = alpha;
    if (fill_tick_ != game_.ticks()) {
        fill_tick_ = game_.ticks();
        fills_prev_.swap(fills_);
        fills_.clear();
    }
    fill_ = 0;
    gm::Draw(*this, s_, true);
    if (settings_.active()) settings_.Draw(game_);  // (T10: the title's Settings over the title)
}

// A fill's colour between the last step's and this one's (the fades).
render::Color MainLive::Faded(int32_t rgba) {
    if (fill_ >= fills_.size()) fills_.push_back(rgba);
    const size_t i = fill_++;
    const render::Color c = Rgba(rgba);
    if (i >= fills_prev_.size()) return c;
    const render::Color p = Rgba(fills_prev_[i]);
    const auto mix = [this](float x, float y) { return std::fabs(y - x) > 0.2f ? y : x + (y - x) * alpha_; };
    return {mix(p.r, c.r), mix(p.g, c.g), mix(p.b, c.b), mix(p.a, c.a)};
}

void MainLive::DrawWipe(int32_t kind, int32_t tick, int32_t length, bool closing) {
    struct W final : fieldfx::WipeGfx {
        float sx, sy;
        int32_t c = 0;
        W(float x, float y) : sx(x), sy(y) {}
        void SetColor(int32_t x) override { c = x; }
        void FillRect(int32_t x, int32_t y, int32_t w, int32_t h) override { FillRect4(x, y, w, h, c, c, c, c); }
        void FillRect4(int32_t x, int32_t y, int32_t w, int32_t h, int32_t tl, int32_t, int32_t bl, int32_t) override {
            const render::GradientTag tag("wipe");
            render::FillGradient(static_cast<float>(x) * sx, static_cast<float>(y) * sy, static_cast<float>(w) * sx,
                                 static_cast<float>(h) * sy, Rgba(tl), Rgba(bl));
        }
    } w(static_cast<float>(game_.view().vw) / 640.f, static_cast<float>(game_.view().vh) / 384.f);
    fieldfx::DrawWipe(w, kind, tick, length, closing);
}

// PARITY: ENHANCEMENT test switch -- T71's canary (FFD_T71_CANARY non-empty): the (C) sign at its old size.
static bool T71Canary() {
    const char *e = std::getenv("FFD_T71_CANARY");
    return e && *e;
}

// The boot's, the title's and the error screen's own draw calls (640 x 384, at the view's safe area; full fills cover the view).
int32_t MainLive::DrawCall(gm::Fn fn, const int32_t *a) {
    GameAssets &as = game_.assets();
    const render::Viewport &v = game_.view();
    const float vw = static_cast<float>(v.vw), vh = static_cast<float>(v.vh), ox = std::floor(v.safe_x), oy = std::floor(v.safe_y);
    const auto f = [](int32_t x) { return static_cast<float>(x); };
    const int scale = small_ ? 1 : 2;
    const auto message = [&](int32_t n) {
        std::string t(n == gm::kReadFailed ? lang::Tr("Could not read the data.") : std::string(as.Msg(n)));
        if (n == 38 && (t.empty() || t.find("TOUCH") != std::string::npos || t.find("Touch") != std::string::npos)) t = "PRESS START";
        while (!t.empty() && t.front() == ' ') t.erase(t.begin());
        return t;
    };
    switch (fn) {
        case gm::kClear: case gm::kSpritesReset: case gm::kPurchaseDraw: case gm::kDownloadDraw: case gm::kDialogDraw: return 0;
        case gm::kSprites: return sprites_.last();
        case gm::kSpritesDraw: {
            sprites::List shown = sprites_;  // (a step may be drawn many times; it goes with the next step)
            DrawSprites(game_, shown, ox, oy);
            return 0;
        }
        case gm::kFieldDraw: game_.field()->Draw(game_, alpha_); return 0;
        case gm::kBattleDraw: return 0;
        case gm::kSaveSceneDraw: files_.Draw(game_); return 0;
        case gm::kDrawMenu:
            if (help_) help_->menu.Draw(game_, alpha_);
            return 0;
        case gm::kDrawWipe: DrawWipe(a[0], a[1], a[2], a[3] != 0); return 0;
        case gm::kFill: {
            const render::Color c = Faded(a[0]);
            if (a[3] >= 640) render::FillRect(0.f, 0.f, vw, vh, c);
            else render::FillRect(ox + f(a[1]), oy + f(a[2]), f(a[3]), f(a[4]), c);
            return 0;
        }
        case gm::kGradient: { const render::GradientTag tag("android"); render::FillGradient(ox + f(a[0]), oy + f(a[1]), f(a[2]), f(a[3]), Rgba(a[4]), Rgba(a[6])); return 0; }
        case gm::kEllipse: {
            const float cx = ox + f(a[0]), cy = oy + f(a[1]), rx = F(a[2]), ry = f(a[3]);
            const render::Color in = Rgba(a[6]), edge = Rgba(a[7]);
            const int n = std::clamp(a[8], 1, 64);
            std::vector<float> xy{cx, cy}, rgba{in.r, in.g, in.b, in.a};
            for (int i = 0; i <= n; ++i) {
                const float t = (f(a[4]) + f(a[5] - a[4]) * f(i) / f(n)) * 0.017453293f;
                xy.insert(xy.end(), {cx + rx * std::cos(t), cy + ry * std::sin(t)});
                rgba.insert(rgba.end(), {edge.r, edge.g, edge.b, edge.a});
            }
            render::DrawColoredVerts(xy.data(), rgba.data(), n + 2, true, false);
            return 0;
        }
        case gm::kEffectDraw: {
            if (!logo_ || !effect_) return 0;
            EffectGfx g;
            logo_->Bind(g);
            g.m.c = ox, g.m.f = oy;
            logo_->BeginFrame(alpha_);
            mtx::EfcDraw(*logo_, g, effect_, 0);
            logo_->EndFrame();
            render::SetBlendMode(1);
            return 0;
        }
        case gm::kCell:
            if (a[0] == 0) {
                cursor::Expect(cursor::kHand, ox + F(a[1]), oy + F(a[2]), a[4], a[5] & 0xff);
                cursor::DrawHand(game_, ox + F(a[1]), oy + F(a[2]), a[4], a[5] & 0xff);
            } else if (T71Canary()) {  // (canary: the (C) at its old size, i-mode's 2 x)
                int32_t w = 0, h = 0;
                MenuIconSize(game_, a[0], &w, &h);
                DrawMenuIcon(game_, a[0], ox + F(a[1]), oy + F(a[2]) - std::floor(f(h) * 0.5f));
                const auto b = syspic::LastBox();
                if (std::getenv("FFD_T71_LOG")) std::fprintf(stderr, "t71: sign %d x %d at %d,%d; capitals %d..%d\n", static_cast<int>(b[2]), static_cast<int>(b[3]), static_cast<int>(F(a[1])), static_cast<int>(b[1] - oy), static_cast<int>(F(a[2])) - render::BitmapFont::kCellH / 2, static_cast<int>(F(a[2])) - render::BitmapFont::kCellH / 2 + 6);
            } else {  // (the (C) sign: left, its middle at y; T71: at the pixel font's size, its bottom on the capitals' baseline)
                int l = 0, t = 0, r = 0, b = 0;
                render::BitmapFont::InkBox("SQUARE", &l, &t, &r, &b);  // (the capitals' rows, font px from the text's top)
                const int32_t text_top = static_cast<int32_t>(F(a[2])) - render::BitmapFont::kCellH / 2;  // (the copyright text's top: y - font size / 2)
                int32_t w = 0;
                const int32_t h = DrawMenuIconSmall(game_, a[0], 0, 0, &w, false);
                const int32_t top = text_top + b + 1 - h;
                DrawMenuIconSmall(game_, a[0], ox + F(a[1]), oy + f(top), &w);
                if (std::getenv("FFD_T71_LOG")) std::fprintf(stderr, "t71: sign %d x %d at %d,%d; capitals %d..%d\n", w, h, static_cast<int>(F(a[1])), top, text_top + t, text_top + b);
            }
            return 0;
        case gm::kCellW: {  // (T71: the sign's width + one font space before the words: the text goes at x + width + 2)
            int32_t w = 0, h = 0;
            if (T71Canary()) return MenuIconSize(game_, a[0], &w, &h), w;
            DrawMenuIconSmall(game_, a[0], 0, 0, &w, false);
            return w + render::BitmapFont::kCellW - 1;
        }
        case gm::kColor: color_ = a[0]; return 0;
        case gm::kFontEdge: small_ = a[0] == 0; return 0;
        case gm::kFontSize: return render::BitmapFont::kCellH * scale;
        case gm::kTextW: return render::BitmapFont::TextWidth(message(a[0]), 2);
        case gm::kTextGfxW: return render::BitmapFont::TextWidth(message(a[0]), 1);  // (the copyright line)
        case gm::kText: as.font.Draw(message(a[0]), ox + f(a[1]), oy + f(a[2]), scale, Rgba(color_)); return 0;
        case gm::kTextBox: {
            const std::string notice = lang::Tr(kNotice);
            const int w = render::BitmapFont::TextWidth(notice, 2);
            as.font.Draw(notice, std::floor(ox + f(a[1]) - f(w) * 0.5f), std::floor(oy + f(a[2] - 6 * render::BitmapFont::kCellH)), 2, Rgba(color_));
            return 0;
        }
        case gm::kWidgetDraw: {
            if (a[0] != 0) return 0;  // (the web question: not on PC)
            const float in = std::min(1.f, (f(s_.menu_ticks) - 1.f + alpha_) / 20.f);
            for (const Button &b : buttons_) {  // the label over a rule that fades out at both ends
                const std::string t = b.message < 0 ? lang::Tr("Settings") : lang::French() && b.message == 376 ? std::string("Charger") : message(b.message);
                // (Milestone 222: "Charger une partie" runs off the screen right of the logo: its first word)
                const int w = render::BitmapFont::TextWidth(t, 2);
                const float cx = ox + kButtonX + kButtonW * 0.5f, cy = oy + f(b.y) + kButtonH * 0.5f;
                float tx = std::floor(cx - f(w) * 0.5f);
                if (!lang::English()) tx = std::max(tx, ox + kButtonX + 24.f);  // (Milestone 221: a longer word starts right of the hand)
                if (lang::French() || lang::Spanish()) tx = std::min(tx, 640.f + 2.f * ox - 6.f - f(w));  // ("Nouvelle partie", "Cargar partida" on a 640-wide view)
                as.font.Draw(t, tx, std::floor(cy - f(render::BitmapFont::kCellH) + 2.f), 2, {0.25f, 0.25f, 0.25f, in});
                const render::Color edge{0.82f, 0.82f, 0.82f, 0.f}, mid{0.82f, 0.82f, 0.82f, in};
                const render::GradientTag tag("android");  // (the title's own rule: an Android screen)
                render::FillGradientH(ox + kButtonX, std::floor(cy + kButtonH * 0.5f) - 2.f, kButtonW * 0.5f, 1.f, edge, mid);
                render::FillGradientH(cx, std::floor(cy + kButtonH * 0.5f) - 2.f, kButtonW * 0.5f, 1.f, mid, edge);
            }
            return 0;
        }
        case gm::kWidgetItem: {
            const Button *b = Item(a[0]);
            return !b ? 0 : a[1] == 0 ? 1 : a[1] == 1 ? Bits(kButtonX) : Bits(f(b->y));
        }
        case gm::kWindow: return 0;  // (the web question, "could not read": never on PC)
        case gm::kImage: {
            if (a[0] != 11 && a[0] != 13) return 0;  // (4: the cloud button, 1: the tap mark of "could not read")
            const render::Texture &t = as.slots[a[0]];
            render::Color c = Rgba(a[10] & 0xff);
            c.r = c.g = c.b = 1.f;
            render::DrawSprite(t, std::floor(ox + F(a[1])), std::floor(oy + F(a[2])), 1.f, c);
            return 0;
        }
        case gm::kImageW: return as.slots[a[0] == 13 ? 13 : 11].width;
        case gm::kImageH: return as.slots[a[0] == 13 ? 13 : 11].height;
        default: return Unhandled("MainLive", fn);
    }
}

}  // namespace ffd::game
