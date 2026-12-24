// save_screen.cpp -- see save_screen.h.
//
// This software may be modified and distributed under the terms of the MIT license.

#include "game/save_screen.h"
#include "game/lang.h"
#include "game/text_room.h"
#include "render/lang_font.h"
#include "game/pad_list.h"
#include "game/pad_reach.h"
#include "game/job_looks.h"
#include "game/pad_layout.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <tuple>
#include <vector>

#include "audio/sound_system.h"
#include "game/field_menu_session.h"
#include "game/live_dialog.h"
#include "game/imode_window.h"
#include "game/menu_draw.h"
#include "game/save_live.h"
#include "game/text_host.h"
#include "game/unhandled.h"

namespace ffd::game {

namespace {

using platform::Key;
namespace sf = saveflow;

// system_message.dat table 0: the buttons (every other text: the verified draw's).
constexpr int kMsgDelete = 227, kMsgYes = 1, kMsgNo = 2;

// Rows in the body box (layout units).
constexpr float kListX = 2.f, kListW = 594.f, kRowH = 130.f;  // (M155: four lines 22 apart and their room)
constexpr float kListY = menu::kBodyY + 2.f;
constexpr float kBarX = 600.f, kBarW = 36.f;
constexpr float kMembersW = 400.f;  // the file page's members' window (M155)
// The question's Yes / No (state 0xa / 2).
constexpr float kAskX = 402.f, kAskY = 110.f, kAskW = 236.f;  // (M155: the file page's right column)
constexpr int32_t kParty = 5;  // g_ActivePartyCount

// PARITY: GLUE-ADAPTER the states that show one file with Yes / No (UpdateSaveSceneMode's widgets 0x142 / 0x143)
bool AsksFile(int32_t state) { return state == 0xa || state == 2 || state == 3; }

// T79 (Milestone 176, the user's wish): a save file's name with one space before its number -- "File 3", not the
// message data's "File3" (the data stays untouched; the space is put in where the port draws it). A word of three or more letters
// directly followed by a digit gets the space. FFD_T79_CANARY=nospace: the data's text (TEXT ROOM's "nospace" finds it).
// PARITY: ENHANCEMENT
std::string FileSpaced(std::string t) {
    static const bool canary = [] {
        const char *c = std::getenv("FFD_T79_CANARY");
        return c && std::string(c) == "nospace";
    }();
    if (canary) return t;
    const auto letter = [](char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); };
    for (size_t i = 3; i < t.size(); ++i)
        if (t[i] >= '0' && t[i] <= '9' && letter(t[i - 1]) && letter(t[i - 2]) && letter(t[i - 3])) t.insert(i, 1, ' '), ++i;
    return t;
}

}  // namespace

// The scene's outside calls: the sounds, save.bin (game/save_live.h), the list's scroll and the dialog's Yes / No.
// PARITY: GLUE-ADAPTER the verified save scene's host on the pad screen
struct SaveScreen::Host final : sf::Host {
    SaveScreen &s;
    GameCore &game;
    Host(SaveScreen &screen, GameCore &g) : s(screen), game(g) {}
    int32_t Call(sf::Fn fn, std::initializer_list<int32_t> args) override {
        const int32_t *a = args.begin();
        SaveStore &store = game.saves();
        switch (fn) {
            case sf::kReserveSE: game.PlaySe(a[0]); return 0;
            case sf::kSoundStop: game.StopSound(a[0], a[1] != 0); return 0;
            case sf::kScrollTo: s.Show(a[0] + s.Off()); return 0;
            case sf::kSlotUsed: return store.slots.info[static_cast<size_t>(a[0]) & 15].used;
            case sf::kInitSystemSave:
                savebin::InitSystemSaveBuffer(store.file, store.slots.sys);
                return std::min<int32_t>(savebin::GetSystemSave(store.slots.sys, 0xd), kRows - 1);
            case sf::kSaveGameData: {
                const bool ok = s.write_ && s.write_(a[0]);
                std::printf("save screen: %s file %d\n", ok ? "saved" : "could not save", a[0] + 1);
                s.saved_ = ok;
                return ok ? 1 : 0;
            }
            case sf::kLoadGameData: {  // (the field reads it for real when it opens: FieldScene::LoadFrom)
                const bool ok = store.Check(game, a[0]);
                std::printf("save screen: load file %d%s\n", a[0] + 1, ok ? "" : ": failed");
                return ok ? 1 : 0;
            }
            case sf::kLoadSuspendData: {
                const bool ok = store.Check(game, savebin::kSuspendSlot);
                std::printf("save screen: load the quick save%s\n", ok ? "" : ": failed");
                return ok ? 1 : 0;
            }
            case sf::kDeleteSaveData:
                std::printf("save screen: deleted file %d\n", a[0] + 1);
                return savebin::DeleteSaveData(store.file, store.slots, a[0]) ? 1 : 0;
            case sf::kSwapSaveData:
                return savebin::SwapSaveData(store.file, store.base(), store.slots, a[0], a[1]) ? 1 : 0;
            case sf::kFieldMapLoad:
            case sf::kFieldMapContinue: s.load_ = true; return 0;
            case sf::kStoryTitle:  // (message 419 names it)
                RecordSave(game, s.flow_, [&](menucls::SaveView &v) { s.story_ = menucls::CreateStoryTitleAll(v, a[0]); });
                return 0;
            case sf::kDialogText:
                if (a[0] == 1) {
                    s.message_ = a[1];
                    s.yes_no_ = false;
                    LiveTextHost h;
                    h.game = &game;
                    h.user_message = [this](int32_t i) { return i == 0 ? text::CStr(s.story_) : text::CStr(); };
                    std::string raw = menu::Msg(game, a[1], "");
                    // (Milestone 223: the Korean data has no text 419, "Cleared ...: would you like to save?": its own shorter question, 249)
                    if (raw.empty() && a[1] == 0x1a3) raw = menu::Msg(game, 0xf9, "");
                    s.text_ = FileSpaced(a[2] ? text::StrParseMessageOneLine(h, raw) : raw);  // (T79)
                    std::printf("save screen: %s\n", s.text_.c_str());
                }
                return 0;
            case sf::kDialogButtons:
                s.yes_no_ = true;
                s.dialog_cursor_ = s.message_ == sf::kMsgDeleteAsk ? 1 : 0;
                return 0;
            case sf::kDialogWidget: return s.yes_no_ ? DialogPick(game, s.text_, &s.dialog_cursor_) : -1;
            case sf::kDialogWidgetFree: s.message_ = -1; return 0;
            case sf::kTouched: return game.input().TouchPressed() ? 1 : 0;
            case sf::kReadSlotImage: s.Pictures(game, a[0], a[2] != 0, a[3] != 0); return 0;
            case sf::kReleaseImage: case sf::kClearImageSlots:
                s.pictures_.id.fill(-1), s.pictures_.uses.fill(0), s.pictures_.key.fill(0), s.pictures_.at.fill(-1);
                return 0;
            case sf::kInitWidget: case sf::kMoveWidget: case sf::kAddWidget: case sf::kAddWidgetRect: case sf::kSetScroll:
            case sf::kInfoWidgetUpdate: case sf::kUpdateInfoWidget: case sf::kNewWidgets: case sf::kFreeWidgets:
            case sf::kDialogWidgetReset: return 0;  // (the touch widgets: the port's rows and buttons)
            default: return Unhandled("SaveScreen", fn);
        }
    }
};

// PARITY: ENHANCEMENT the list's view (rows of the port's list: the Autosave entry, then the files)
// (Milestone 188: THE SCROLL RULE -- the row above the hand stays in view on the way up; Down has no margin: padlist::ViewTop)
void SaveScreen::Show(int row) {
    reach::List("save", row, kRows + Off());  // (T121, M189: the rows -- the Autosave entry, the files)
    top_ = padlist::ViewTop(top_, row, kVisible, kRows + Off());
    top_ = std::clamp(top_, 0, kRows + Off() - kVisible);
}

// PARITY: GLUE-ADAPTER LoadSaveInfo and the verified StartSaveScene
void SaveScreen::Open(GameCore &game, Purpose purpose, PortraitFn portrait, WriteFn write, bool from_menu, int32_t scenario) {
    purpose_ = purpose;
    portrait_ = std::move(portrait);
    write_ = std::move(write);
    active_ = true;
    load_ = saved_ = yes_no_ = false;
    message_ = -1;
    top_ = age_ = members_top_ = 0;
    game.saves().Refresh(game);
    auto_row_ = auto_back_ = false;
    auto_pictures_.id.fill(-1), auto_pictures_.uses.fill(0), auto_pictures_.key.fill(0), auto_pictures_.at.fill(-1);
    // (T6: only the title's Load list; a damaged image is not offered)
    static const bool canary = [] { const char *c = std::getenv("FFD_AUTOSAVE_CANARY"); return c && !std::strcmp(c, "save"); }();
    auto_ok_ = (purpose == Purpose::Load || (canary && purpose == Purpose::Save)) && (!from_menu || canary) && game.assets().settings.autosave_entry &&
               savebin::IsSusupendSaveEnable(game.saves().slots) && game.saves().Check(game, savebin::kSuspendSlot);
    flow_ = {};
    flow_.menu_on = from_menu ? 1 : 0;
    flow_.scenario = scenario;
    flow_.menu_mode_now = game.main().mode;
    Host h(*this, game);
    sf::StartSaveScene(h, flow_, static_cast<int32_t>(purpose));
    std::printf("save screen: open (%s)%s\n", purpose == Purpose::Save ? "save" : purpose == Purpose::Load ? "load" : purpose == Purpose::Clear ? "clear" : "resume",
                auto_ok_ ? " with the Autosave entry" : "");
    if (purpose == Purpose::Resume)  // (all six, for run_tests: no language threatens to delete)
        for (int l = 0; l < 6; ++l) {
            const std::string_view whole = game.assets().messages.Get(0, fs::kMsgResumeAsk, static_cast<fs::Language>(l));
            std::printf("save screen: asks [%d] %s\n", l, std::string(fs::ResumeQuestion(whole)).c_str());
        }
}

// PARITY: GLUE-ADAPTER GameClass::EndScene's EndSaveScene
void SaveScreen::Close() { active_ = false; }

// ReadSaveSceneSlotImage (VERIFIED, game/save_images.h): which picture each member of a file shows. `now`: the running game's
// records (the original takes their look over into the file's: a new game's on the title).
// PARITY: GLUE-ADAPTER
void SaveScreen::Pictures(GameCore &game, int slot, bool one, bool load, bool own) const {
    struct H final : saveimg::Host {
        std::array<std::pair<int, int>, 120> &look;
        explicit H(std::array<std::pair<int, int>, 120> &l) : look(l) {}
        int32_t Call(saveimg::Fn fn, std::initializer_list<int32_t> args) override {
            const int32_t *a = args.begin();
            if (fn == saveimg::kLoad) look[static_cast<size_t>(a[2] - saveimg::kFirstSlot)] = {a[0], a[1]};
            return 1;  // (the portrait cache of the battle art reads the files)
        }
    } h(own ? auto_look_ : look_);
    SaveStore &store = game.saves();
    savebin::SlotInfo &f = store.slots.info[static_cast<size_t>(slot) & 15];
    saveimg::Slot in;
    const auto look = [](const ability::MemberImage &m) {
        const auto u16 = [&m](size_t o) { return static_cast<int32_t>(static_cast<int16_t>(m[o] | m[o + 1] << 8)); };
        return saveimg::Look{m[0x31], m[0xb0], u16(0xb2), m[0xb4], u16(0xb6), m[0xb8], m[0xbb]};
    };
    for (size_t i = 0; i < 8; ++i) {
        in.member[i] = f.used ? static_cast<int8_t>(f.status[i][0x30]) : -1;
        in.look[i] = look(f.status[i]);
        const int32_t k = in.member[i];
        in.now[i] = k >= 0 && k < ability::kRosterSize ? look(store.base().g.roster[static_cast<size_t>(k)]) : in.look[i];
    }
    saveimg::ReadSaveSceneSlotImage(h, own ? auto_pictures_ : pictures_, in, slot, one, load);
}

// One tick: the pad's key words and the tapped widget, then GameClass::MainFunc's order (the dialog, else the scene).
// PARITY: GLUE-ADAPTER the verified DialogExec / SaveSceneExec on the pad
SaveScreen::Result SaveScreen::Tick(GameCore &game) {
    if (!active_) return Result::Back;
    PadInput &in = game.input();
    ++age_;
    const auto held = [&](Key k, int32_t bit) { return in.Repeat(k) ? bit : 0; };
    flow_.key[1] = (in.Pressed(Key::Confirm) ? 0x100020 : 0) | (in.Pressed(Key::Cancel) || in.Pressed(Key::Menu) ? 0x400000 : 0);
    flow_.key[2] = held(Key::Up, 0x20004) | held(Key::Down, 0x80100);
    flow_.w_hit = 0;
    const bool asks = AsksFile(flow_.state);
    if (flow_.state == 1 && in.Pressed(Key::Select)) flow_.w_hit = 0x191;
    if (asks) flow_.key[2] |= held(Key::Left, 0x20004) | held(Key::Right, 0x80100);
    // T78 (Milestone 176; replaces T66 (b)'s LB / RB scroll, the user's wish): the file page shows the first five members only; LB / RB do
    // nothing here. FFD_T78_CANARY=scroll: T66 (b)'s scroll and its bar back (block t66's check finds more than five members drawn).
    if (T78Canary() && flow_.state != 1) {
        const pad::Row &pg = pad::Of(pad::Act::MenuPage);
        const int n = MembersCount(game);
        if (in.Pressed(pg.key)) --members_top_;
        if (in.Pressed(pg.key2)) ++members_top_;
        members_top_ = std::clamp(members_top_, 0, std::max(0, n - kParty));
    } else {
        members_top_ = 0;
    }
    const int buttons = ButtonKeys(game);
    if (buttons == 1) return Result::Running;
    if (buttons == 0 && auto_ok_ && AutoKeys(game)) return Result::Running;
    if (in.TouchPressed() && !flow_.dlg) {
        if (menu::Hit(in, menu::kRightButtonX, menu::kButtonY, menu::kButtonW, menu::kButtonH)) flow_.w_hit = 0x186;
        if (asks) {
            if (menu::Hit(in, kAskX + kAskW * 0.5f - 130.f, kAskY + 50.f, 120.f, 34.f)) flow_.w_hit = 0x142;
            if (menu::Hit(in, kAskX + kAskW * 0.5f + 10.f, kAskY + 50.f, 120.f, 34.f)) flow_.w_hit = 0x143;
        } else if (flow_.state == 1) {
            if (menu::Hit(in, menu::kLeftButtonX, menu::kButtonY, menu::kButtonW, menu::kButtonH)) flow_.w_hit = 0x191;
            for (int r = 0; r < kVisible; ++r)
                if (menu::Hit(in, kListX, kListY + static_cast<float>(r) * kRowH, kListW, kRowH) && top_ + r - Off() >= 0)
                    flow_.w_hit = 0x4e20 + top_ + r - Off();
        }
    }
    Host h(*this, game);
    if (flow_.dlg) sf::DialogExec(h, flow_);
    else sf::SaveSceneExec(h, flow_);
    savebin::FlushSystemSave(game.saves().file, game.saves().slots.sys);  // (GameClass::run, after every step)
    if (flow_.wipe) {  // the scene's wipe (GameClass+0x17618..): to the field, or a Clear's back to the title
        gmain::State &m = game.main();
        m.wipe = 1;
        m.wipe_half = flow_.wipe_w[0], m.wipe_done = flow_.wipe_w[1];
        m.wipe_kind = {flow_.wipe_w[2], flow_.wipe_w[3]};
        m.wipe_tick = flow_.wipe_f[0], m.wipe_next = flow_.wipe_f[1];
        if (flow_.w17604) m.force = 1;
        flow_.wipe = flow_.w17604 = 0;
        if (!load_) std::printf("save screen: left without saving -> title\n");
        return load_ ? Result::Load : Result::Running;
    }
    if (flow_.exec) return Result::Running;
    if (auto_back_ && !load_) {  // (T6: the Resume page's No / Back -> the Load list, the hand on the entry)
        PortraitFn p = portrait_;
        Open(game, Purpose::Load, std::move(p), nullptr, false);
        if (auto_ok_) auto_row_ = true, Show(0);
        return Result::Running;
    }
    active_ = false;
    if (!saved_) std::printf("save screen: back\n");
    return saved_ ? Result::Saved : Result::Back;
}

// PARITY: ENHANCEMENT (Milestone 190, PHASE2.md T111) the second hand on Delete / Back (the pad layer; the actions are the verified
// flow's: Delete = its 0x191 on the file the first hand is on -- its own "Delete?" Yes / No, its refusal of an empty file --, Back = the
// second hand gone, the page kept). FFD_T111_CANARY=back: Confirm on Back leaves the page; =move: Up / Down move the first hand while
// the second is up; =slot: Delete acts on the next file -> block t111 fails.
int SaveScreen::ButtonKeys(GameCore &game) {
    if (flow_.state != 1 || flow_.next != 1 || flow_.dlg || flow_.fade == 2) {
        button_ = -1;
        return 0;
    }
    static const char *canary = std::getenv("FFD_T111_CANARY");
    const auto is = [](const char *c) { return canary && !std::strcmp(canary, c); };
    PadInput &in = game.input();
    const bool left = in.Repeat(Key::Left), right = in.Repeat(Key::Right);
    const char *kName[2] = {"Delete", "Back"};
    if (button_ < 0) {
        if (!left && !right) return 0;
        button_ = left ? 0 : 1;
        game.PlaySe(1);
        std::printf("save screen: second hand on %s (file %d)\n", kName[button_], auto_row_ ? 0 : flow_.slot + 1);
        return 1;
    }
    if (left || right) {  // (two buttons: Left / Right go to the other one)
        button_ ^= 1;
        game.PlaySe(1);
        std::printf("save screen: second hand on %s (file %d)\n", kName[button_], auto_row_ ? 0 : flow_.slot + 1);
        return 1;
    }
    const bool cancel = in.Pressed(Key::Cancel) || in.Pressed(Key::Menu), confirm = in.Pressed(Key::Confirm);
    if (cancel || (confirm && button_ == 1)) {
        if (confirm && is("back")) {
            button_ = -1;
            flow_.key[1] = 0, flow_.key[2] = 0, flow_.w_hit = 0x186;
            return 2;
        }
        button_ = -1;
        game.PlaySe(1);
        std::printf("save screen: second hand gone (file %d)\n", auto_row_ ? 0 : flow_.slot + 1);
        return 1;
    }
    if (confirm) {
        button_ = -1;
        if (auto_row_) {  // (the Autosave entry: Delete does nothing on it, T6 -- the refusal's sound)
            game.PlaySe(3);
            std::printf("save screen: second hand Delete on the Autosave entry: refused\n");
            return 1;
        }
        if (is("slot")) flow_.slot = (flow_.slot + 1) % kRows;
        std::printf("save screen: second hand Delete -> file %d\n", flow_.slot + 1);
        flow_.key[1] = 0, flow_.key[2] = 0, flow_.w_hit = 0x191;
        return 2;
    }
    if (is("move") && (in.Repeat(Key::Up) || in.Repeat(Key::Down))) return 0;
    flow_.key[1] = 0, flow_.key[2] = 0;
    return 1;  // (Up / Down and the rest: nothing while the second hand is up; the first stays on its file)
}

// PARITY: ENHANCEMENT (Milestone 145, PHASE2.md T6) the Autosave entry in the list (state 1): Up from file 1 / Down from file 15 reach it,
// Down / Up leave it; Confirm (or a tap on it while it is chosen) opens the original's Resume page (mode 3). Delete does nothing on it,
// Back leaves the list as from a file. The verified flow sees no key while the hand is on the entry (its own cursor stays on file 1).
bool SaveScreen::AutoKeys(GameCore &game) {
    if (flow_.state != 1 || flow_.next != 1 || flow_.dlg || flow_.fade == 2) return false;
    PadInput &in = game.input();
    int tapped = -2;  // the list row tapped (-1 the entry), -2 none
    if (in.TouchPressed())
        for (int r = 0; r < kVisible; ++r)
            if (menu::Hit(in, kListX, kListY + static_cast<float>(r) * kRowH, kListW, kRowH)) tapped = top_ + r - 1;
    const bool confirm = in.Pressed(Key::Confirm), up = in.Repeat(Key::Up), down = in.Repeat(Key::Down);
    const auto open = [&] {
        game.PlaySe(1);
        std::printf("save screen: the Autosave entry -> the resume page\n");
        PortraitFn p = portrait_;
        Open(game, Purpose::Resume, std::move(p), nullptr, false);
        auto_back_ = true;
    };
    if (auto_row_) {
        if (confirm || tapped == -1) return open(), true;
        if (in.Pressed(Key::Cancel) || in.Pressed(Key::Menu)) return false;  // (Back: the flow's own)
        if (tapped >= 0) {  // another row: the hand goes there (the flow's tap on a file)
            auto_row_ = false;
            if (tapped == flow_.slot) return game.PlaySe(1), Show(tapped + 1), true;
            return false;
        }
        if (down) return auto_row_ = false, game.PlaySe(1), Show(flow_.slot + 1), true;
        if (up) {  // (to file 15: the flow's own wrap from file 1)
            auto_row_ = false;
            return false;
        }
        return true;  // (Confirm on nothing else, Delete: nothing)
    }
    if (tapped == -1) return auto_row_ = true, game.PlaySe(1), Show(0), true;
    if (up && flow_.slot == 0 && !down) return auto_row_ = true, game.PlaySe(1), Show(0), true;
    if (down && flow_.slot == kRows - 1 && !up) {  // (the flow wraps to file 1; the hand goes to the entry above it)
        flow_.key[1] = 0, flow_.key[2] = 0x80100, flow_.w_hit = 0;
        Host h(*this, game);
        sf::SaveSceneExec(h, flow_);
        auto_row_ = true;
        Show(0);
        return true;
    }
    return false;
}

// PARITY: ENHANCEMENT (T6) the entry's row: the VERIFIED DrawSaveSlot of slot 15 (place, play time, party, chapter), its own pictures
void SaveScreen::DrawAutoRow(GameCore &game, float y, bool lit) const {
    saveflow::State flow = flow_;
    flow.scroll = 0x58 * savebin::kSuspendSlot;
    const MenuView v = RecordSave(game, flow, [&](menucls::SaveView &s) {
        s.clip_h = 0x58;
        const auto sync = [this](menucls::SaveView &x) {
            for (size_t k = 0; k < x.picture.size(); ++k) x.picture[k] = auto_pictures_.at[k] >= 0;
        };
        sync(s);
        s.read = [&](menucls::SaveView &x, int32_t slot, bool load) {
            Pictures(game, slot, true, load, true);
            sync(x);
            return false;
        };
        menucls::DrawSaveSlot(s, savebin::kSuspendSlot, true);
    });
    DrawRow(game, v, savebin::kSuspendSlot, y, lit);
}

// PARITY: GLUE-ADAPTER SaveSceneDraw (VERIFIED) on the screen's words: the rows in view, the pictures as they come
MenuView SaveScreen::View(GameCore &game) const {
    saveflow::State flow = flow_;
    flow.scroll = 0x58 * std::max(0, top_ - Off());
    return RecordSave(game, flow, [&](menucls::SaveView &v) {
        v.clip_h = 0x58 * kVisible;
        const auto sync = [this](menucls::SaveView &x) {
            for (size_t k = 0; k < x.picture.size(); ++k) x.picture[k] = pictures_.at[k] >= 0;
        };
        sync(v);
        v.read = [&](menucls::SaveView &x, int32_t slot, bool load) {
            Pictures(game, slot, true, load);
            sync(x);
            return false;  // (no file is read here: every row's pictures at once)
        };
        menucls::SaveSceneDraw(v);
    });
}

// T66 (Milestone 175, game/job_looks.h): a file's member picture -- the verified ReadSaveSceneSlotImage's walking look (`verified`), or with
// config.ini menu_job_looks = on (the default; T73: Change flips it) the job's look battle shows, from the file's own record (MEMBER_STATUS of slot `slot`, place j).
// PARITY: ENHANCEMENT
looks::Pic SaveScreen::PageLook(GameCore &game, int slot, int j, looks::Pic verified, const char *page) const {
    const savebin::SlotInfo &f = game.saves().slots.info[static_cast<size_t>(slot) & 15];
    const ability::GameState &g = game.saves().base().g;
    if (j < 0 || j >= 8 || !f.used || !g.t) return verified;
    // (the file keeps no +0x31 / +0xb6 / +0xb8 / +0xbb: ReadSaveSceneSlotImage takes them from the running game's record of the member)
    ability::MemberImage m = f.status[static_cast<size_t>(j)];
    if (const int k = static_cast<int8_t>(m[0x30]); k >= 0 && k < ability::kRosterSize) {
        const ability::MemberImage &now = g.roster[static_cast<size_t>(k)];
        for (const size_t o : {size_t{0x31}, size_t{0xb6}, size_t{0xb7}, size_t{0xb8}, size_t{0xbb}}) m[o] = now[o];
    }
    const looks::Pic p = game.assets().settings.menu_looks_original ? verified : looks::PageLook(game.assets(), m.data(), g.t->jobs.data(), false);
    if (looks::LogOn()) looks::Log(page, static_cast<int8_t>(m[0x30]), p, {});
    return p;
}

// PARITY: ENHANCEMENT the port's placing of a file's row
void SaveScreen::DrawRow(GameCore &game, const MenuView &v, int slot, float y, bool lit) const {
    // (THE T26 STYLE, M153: the files share the list's one window, split by grey lines (Draw); the chosen file's name black + yellow + the hand)
    const MenuView::Line *r = v.FindRow(menucls::kRowSave, slot);
    const bool hand = lit && !flow_.dlg && flow_.state != 0;
    if (!r) {
        if (hand) menu::Hand(game, 46.f, y + 24.f, age_);
        return;
    }
    bool named = false;
    // The records' places in layout.dat, from the row's top (their x shifted by the port's left edge); their four lines (layout.dat's
    // 18 apart) 22 apart from 14 under the row's top (M155, TEXT ROOM AND ONE FONT).
    const int32_t first = LayoutParam(game, 0x120, 3);
    const auto line_y = [&](int32_t ly) { return y + 14.f + 22.f * static_cast<float>(std::max(0, (ly - first + 9) / 18)); };
    float label_end = 0.f;  // (the chapter starts after the file's name, whichever record comes first: M155)
    for (size_t i = 0; i < r->text.size(); ++i)
        if (r->record[i] == 0x120)
            label_end = static_cast<float>(LayoutParam(game, 0x120, 2)) + 20.f +
                        menu::TextW(slot == savebin::kSuspendSlot ? lang::Tr("Autosave") : FileSpaced(r->text[i])) + 16.f;  // (T67: 6 i-mode px free; T79)
    float mark_left = kBarX - 12.f;  // (0x137, the file's place: right-aligned at the line's end, the chapter before it: M155)
    for (size_t i = 0; i < r->text.size(); ++i)
        if (r->record[i] == 0x137 && !r->text[i].empty()) mark_left = kBarX - 12.f - menu::TextW(r->text[i]) - 16.f;
    // T67 (Milestone 175, TEXT ROOM): a chapter and a place too long for one line at the one font size with 6 free i-mode px between them
    // ('Ch. 2: The Dragoon' + 'End of "The Dragoon"') -- the place goes to the second line's end, the faces 8 px lower under it.
    bool place_low = false;
    {
        const int32_t lang = static_cast<int32_t>(game.assets().language), shift = lang == 1 ? -24 : lang == 2 ? -12 : lang > 2 ? 2 : 0;
        for (size_t i = 0; i < r->text.size(); ++i)
            if (r->record[i] == 0x123 && mark_left < kBarX - 12.f &&
                std::max(static_cast<float>(LayoutParam(game, 0x123, 2) + shift), label_end) + menu::TextW(r->text[i]) > mark_left)
                place_low = true;
        static const bool canary = [] {
            const char *c = std::getenv("FFD_T67_CANARY");
            return c && std::string(c) == "slash";
        }();
        if (canary) place_low = false;
        if (place_low) mark_left = kBarX - 12.f;
    }
    // T67 (Milestone 175; TEXT ROOM, T60's rule): HP / MP as one text -- the current value right-aligned to the "/", the maximum straight
    // after it -- the "/" where the longest current value (9999 HP, 999 MP) ends 6 i-mode px after its label; "Mastered!" (0x135) at its
    // record's place or 6 i-mode px after the job's name, whichever is further right (layout.dat's places put the "/" over four digits and
    // "Mastered!" against a long job). FFD_T67_CANARY=slash: layout.dat's places.
    static const bool t67_canary = [] {
        const char *c = std::getenv("FFD_T67_CANARY");
        return c && std::string(c) == "slash";
    }();
    const auto slash_at = [&](int32_t label, const char *longest) {
        return static_cast<float>(LayoutParam(game, label, 2)) + menu::TextW(label == 0x127 ? "HP" : "MP") + 16.f + menu::TextW(longest);
    };
    const float hp_slash = slash_at(0x127, "9999"), mp_slash = slash_at(0x128, "999"), slash_w = menu::TextW("/");
    // (PHASE4.md: "Tiempo" 4 i-mode px further left, "NVT" 6 free ones after a long job: Spanish's longer words)
    const float time_x = static_cast<float>(LayoutParam(game, 0x129, 2)) - (lang::Spanish() ? 8.f : 0.f);
    float job_end = 0.f;
    for (size_t i = 0; i < r->text.size(); ++i)
        if (r->record[i] == 0x12b) job_end = static_cast<float>(LayoutParam(game, 0x12b, 2)) + menu::TextW(r->text[i]);
    const float jlv_x = std::max(static_cast<float>(LayoutParam(game, 0x133, 2)), lang::Spanish() ? job_end + 14.f : 0.f);
    float time_end = 0.f;  // (where a long place's name on the second line may begin)
    for (size_t i = 0; i < r->text.size(); ++i)
        if (r->record[i] == 0x129) time_end = time_x + menu::TextW(r->text[i]) + 16.f + menu::TextW(v.RowRecord(menucls::kRowSave, slot, 0x138)) + 14.f;
    for (size_t i = 0; i < r->text.size(); ++i) {
        const int32_t id = r->record[i];
        if (id == 0x138) continue;
        if (!t67_canary && id >= 0x12d && id <= 0x132) {
            const float at = id <= 0x12f ? hp_slash : mp_slash, ty = line_y(LayoutParam(game, id, 3));
            const int32_t k = (id - 0x12d) % 3;  // (the current value, the "/", the maximum)
            const render::Color c = ViewColor(r->color[i]);
            if (k == 0) menu::TextRight(game, r->text[i], at - 2.f, ty, c);  // (one free i-mode px each side of the "/", as T60's rows)
            else menu::Text(game, r->text[i], k == 1 ? at : at + slash_w + 2.f, ty, c);
            continue;
        }
        if (lang::French() && (id == 0x126 || id == 0x12c)) {  // (Milestone 222: "Niv.99", one word: the job follows)
            if (id == 0x126)
                for (size_t j = 0; j < r->text.size(); ++j)
                    if (r->record[j] == 0x12c) menu::Text(game, lang::Level(r->text[i], r->text[j]), static_cast<float>(LayoutParam(game, id, 2)), line_y(LayoutParam(game, id, 3)), ViewColor(r->color[i]));
            continue;
        }
        if (!t67_canary && id == 0x134 && (LayoutParam(game, id, 8) & 4)) {  // (T67: the job level 6 i-mode px after "JLV", 0x133)
            float at = static_cast<float>(LayoutParam(game, id, 2));
            for (size_t j = 0; j < r->text.size(); ++j)
                if (r->record[j] == 0x133)
                    at = std::max(at, jlv_x + menu::TextW(r->text[j]) + 16.f + menu::TextW(r->text[i]));
            menu::TextRight(game, r->text[i], at, line_y(LayoutParam(game, id, 3)), ViewColor(r->color[i]));
            continue;
        }
        if (!t67_canary && id == 0x135) {
            const float w = menu::TextW(r->text[i]), left = std::max(static_cast<float>(LayoutParam(game, id, 2)) - w, job_end + 16.f);
            menu::Text(game, r->text[i], left, line_y(LayoutParam(game, id, 3)), ViewColor(r->color[i]));
            continue;
        }
        if (id == 0x137 && !lang::English() && place_low && kBarX - 12.f - menu::TextW(r->text[i]) < time_end) {
            // (PHASE4.md, T105's rule: a place longer than the second line's room is clipped and scrolls)
            const render::Viewport &vp = game.view();
            textroom::FitLine(game.assets().font, game.window_height(), vp, r->text[i], std::floor(vp.safe_x) + time_end, std::floor(vp.safe_y) + y + 36.f, kBarX - 12.f - time_end,
                              menu::kFont, ViewColor(r->color[i]), menu::kShadow, (static_cast<double>(age_) + game.clock().fraction()) / 30.0);
            continue;
        }
        if (id == 0x137) {
            menu::TextRight(game, r->text[i], kBarX - 12.f, place_low ? y + 36.f : line_y(LayoutParam(game, id, 3)), ViewColor(r->color[i]));
            continue;
        }
        const float x = id == 0x129 ? time_x : id == 0x133 ? jlv_x : static_cast<float>(LayoutParam(game, id, 2)), ty = line_y(LayoutParam(game, id, 3));
        const render::Color c = ViewColor(r->color[i]);
        if (id == 0x120) {  // (the file's name; T6's entry: the port's text "Autosave", PARITY: ENHANCEMENT)
            const float x = static_cast<float>(LayoutParam(game, id, 2)) + 20.f;  // (M155: the hand inside the window's frame)
            const std::string name = slot == savebin::kSuspendSlot ? lang::Tr("Autosave") : FileSpaced(r->text[i]);  // (T79)
            if (lit) menu::Chosen(game, name, x, ty, age_, menu::kFont, hand);
            else menu::Text(game, name, x, ty, c);
            named = true;
            continue;
        }
        if (id == 0x123) {  // (the chapter, moved left in English and French, ends before the place's name; Milestone 223: after the short Chinese and
                            //  Korean words for "File" at its record's place, 1 i-mode px right of the job's column)
            const int32_t lang = static_cast<int32_t>(game.assets().language), shift = lang == 1 ? -24 : lang == 2 ? -12 : lang > 2 ? 2 : 0;
            const float left = std::max(x + static_cast<float>(shift), label_end), w = mark_left - left;  // (M155: the line is its own)
            PutText(game, r->text[i], std::floor(game.view().safe_x) + left, std::floor(game.view().safe_y) + ty + 8.f, w, c);
            continue;
        }
        if (id == 0x122) menu::TextCentre(game, r->text[i], 295.f, y + 64.f, 200.f);
        else if (LayoutParam(game, id, 8) & 4) menu::TextRight(game, r->text[i], x, ty, c);
        else menu::Text(game, r->text[i], x, ty, c);
    }
    if (hand && !named) menu::Hand(game, 46.f, y + 24.f, age_);
    if (const std::string t = v.RowRecord(menucls::kRowSave, slot, 0x138); !t.empty()) {
        // (T67: the time right-aligned at its record's place, or 6 i-mode px after "Time" (0x129) when it is longer: "26:07")
        float tx = static_cast<float>(LayoutParam(game, 0x138, 2));
        if (!t67_canary)
            for (size_t i = 0; i < r->text.size(); ++i)
                if (r->record[i] == 0x129) tx = std::max(lang::Spanish() ? 0.f : tx, time_x + menu::TextW(r->text[i]) + 16.f + menu::TextW(t));
        menu::TextRight(game, t, tx, line_y(LayoutParam(game, 0x138, 3)));
    }
    if (!portrait_) return;
    const render::Viewport &vp = game.view();
    static const bool t77_canary = [] {  // (FFD_T77_CANARY=small: the slot rows' faces at M175's 0.62 -> TEXT ROOM's "picscale")
        const char *c = std::getenv("FFD_T77_CANARY");
        return c && std::string(c) == "small";
    }();
    for (const int32_t anm : r->anm) {
        const bool own = slot == savebin::kSuspendSlot;
        const int32_t place = anm - menucls::kSaveAnm, tex = (own ? auto_pictures_ : pictures_).at[static_cast<size_t>(place)];
        if (tex < 0) continue;
        const auto &lk = (own ? auto_look_ : look_)[static_cast<size_t>(tex)];
        const looks::Pic pic = PageLook(game, slot, place % 8, {lk.first, lk.second}, "save_row");
        // (T67: the faces from x 384, 38 apart -- six end before the scroll bar -- after the longest job + "Mastered!")
        const float fx = t67_canary ? 352.f + 48.f * static_cast<float>(place % 8) : 384.f + 38.f * static_cast<float>(place % 8);
        portrait_(pic.image, std::floor(vp.safe_x) + fx, std::floor(vp.safe_y) + y + (place_low ? 74.f : 66.f), t77_canary ? 0.62f : 1.f, pic.palette);  // (T77: the i-mode size; canary: M175's 0.62)
    }
}

// T66 (b): the file's member rows (UpdateSaveInfoWidget's count)
// PARITY: ENHANCEMENT
int SaveScreen::MembersCount(GameCore &game) const {
    const savebin::SlotInfo &f = game.saves().slots.info[static_cast<size_t>(flow_.slot) & 15];
    std::array<uint8_t, 8> ids{};
    for (size_t i = 0; i < 8; ++i) ids[i] = f.used ? f.status[i][0x30] : 0xff;
    const int32_t box[4] = {0, 0, 375, 336};
    return std::min(saveimg::UpdateSaveInfoWidget(ids, box, kParty).count, 8);
}

// PARITY: ENHANCEMENT test switch (T78's canary)
bool SaveScreen::T78Canary() {
    static const bool on = [] {
        const char *c = std::getenv("FFD_T78_CANARY");
        return c && std::string(c) == "scroll";
    }();
    return on;
}

// The file page's member list (UpdateSaveInfoWidget, VERIFIED: the rows; DrawMemberInfoSub2, VERIFIED: their content).
// PARITY: ENHANCEMENT the port's placing
void SaveScreen::DrawMembers(GameCore &game, const MenuView &v) const {
    (void)v;
    const savebin::SlotInfo &f = game.saves().slots.info[static_cast<size_t>(flow_.slot) & 15];
    std::array<uint8_t, 8> ids{};
    for (size_t i = 0; i < 8; ++i) ids[i] = f.used ? f.status[i][0x30] : 0xff;
    const int32_t box[4] = {0, 0, 375, 336};  // layout record 0x2a
    const saveimg::Panel p = saveimg::UpdateSaveInfoWidget(ids, box, kParty);
    const float ox = std::floor(game.view().safe_x), oy = std::floor(game.view().safe_y);
    // T66 (b) (Milestone 175): the original's widget is a scroll list of p.count rows of h / 5 (JobsMenuItemListControl @ 0x3ed634; a
    // sixth member stood below the window); the port shows its five rows inside the window from members_top_ (LB / RB), with "first-last /
    // count" and the keys in a box under it. FFD_T66_CANARY=rows: every row drawn (the old page).
    static const bool rows_canary = [] {
        const char *c = std::getenv("FFD_T66_CANARY");
        return c && std::string(c) == "rows";
    }();
    static const bool t67_canary = [] {
        const char *c = std::getenv("FFD_T67_CANARY");
        return c && std::string(c) == "slash";
    }();
    const bool french = lang::French(), wide = render::langfont::Tall() || french;  // (Milestone 221: five-character names and jobs are wider: they and the picture 6 i-mode px further left)
    const int32_t count = std::min(p.count, 8), first = rows_canary ? 0 : std::clamp(members_top_, 0, std::max(0, count - kParty));
    const int32_t last = rows_canary ? count : std::min(count, first + kParty);
    if (count > kParty && !rows_canary && T78Canary()) {  // (T78: no bar; the canary draws T66 (b)'s)
        menu::Box(game, 0.f, 338.f, kMembersW, 44.f);
        const std::string t = std::to_string(first + 1) + "-" + std::to_string(last) + " / " + std::to_string(count) + "   " +
                              pad::Label(pad::Act::MenuPage);
        menu::TextCentre(game, t, kMembersW * 0.5f, 360.f, kMembersW - 24.f);
    }
    for (int32_t i = first; i < last; ++i) {
        const saveimg::Panel::Row &row = p.row[static_cast<size_t>(i)];
        const float y = static_cast<float>(p.y + (i - first) * p.row_h), h = static_cast<float>(p.row_h);
        if (i > first) menu::Line(static_cast<float>(p.x) + 6.f, y - 2.f, kMembersW - 8.f);  // (one window, grey lines: T26)
        if (!row.picture) continue;
        const ability::MemberImage &m = f.status[static_cast<size_t>(row.member)];
        const MenuView r = RecordSave(game, flow_, [&](menucls::SaveView &s) { menucls::DrawMemberInfoSub2(s.v, m.data(), 1, 0, 0); });
        for (const auto &[id, e] : r.records()) {
            std::string t;
            for (const std::string &part : e.text) t += part;
            if (t.empty()) continue;
            // (the records' columns, moved into the port's narrower row: name, level, HP / MP)
            // (M155, TEXT ROOM: the window 400 wide; HP / MP 9999 / 9999 end 6 i-mode px inside its frame; the two lines 22 apart)
            const int32_t lx = LayoutParam(game, id, 2);
            const int32_t col = lx == 168 ? 74 : lx == 280 ? 172 : lx == 340 ? 220 : lx == 360 ? 236 : lx == 444 ? 316 : lx == 448 ? 318 : lx == 508 ? 378 : lx - 130;
            float x = static_cast<float>(p.x + col);
            const float ty = y + (LayoutParam(game, id, 3) > 20 ? 34.f : 12.f);
            if (wide && lx == 168) {  // (the name, the job: up to LV's place, a longer one clipped and scrolled -- T105)
                const render::Viewport &vp = game.view();
                x -= 12.f;
                // (Milestone 222: French: "Niv.99" is one word; the job, on the second line, has the room up to "PM")
                const float level = french ? (ty > y + 20.f ? 0.f : menu::TextW("Niv.99") + 14.f) : 0.f;
                const float room = french ? static_cast<float>(p.x) + 378.f - 2.f * menu::TextW("9999") - 4.f - menu::TextW("/") - 14.f - menu::TextW("PV") - 14.f - level - x : static_cast<float>(p.x) + 378.f - 2.f * menu::TextW("9999") - 4.f - menu::TextW("/") - 42.f - menu::TextW("HP") - menu::TextW("99") - menu::TextW("LV") - 12.f - x;
                textroom::FitLine(game.assets().font, game.window_height(), vp, t, ox + x, oy + ty, room, menu::kFont, ViewColor(e.color), menu::kShadow,
                                  (static_cast<double>(age_) + game.clock().fraction()) / 30.0);
                continue;
            }
            // T67 (Milestone 175; TEXT ROOM, T60's rule): from the row's right end -- the maximum ends where it did (378), the "/" one free
            // i-mode px before it and after the current value (the longest: 9999), HP / MP 7 i-mode px before that, the level and LV likewise
            // (DrawMemberInfoSub2's records 0x19 LV, 0x1a the level, 0x1b / 0x1f HP / MP, 0x1c..0x1e / 0x20..0x22 the values and "/";
            // their layout.dat places put the "/" over four digits). FFD_T67_CANARY=slash: layout.dat's places.
            if (!t67_canary && id >= 0x19 && id <= 0x22) {
                const float sw = menu::TextW("/"), d4 = menu::TextW("9999"), gap = 14.f;
                const float slash = static_cast<float>(p.x) + 378.f - d4 - 2.f - sw, cur_r = slash - 2.f;
                const float label = cur_r - d4 - gap - menu::TextW("HP"), lv_r = label - gap, lv = lv_r - menu::TextW("99") - gap - menu::TextW("LV");
                if (french && id <= 0x1a) {
                    const MenuView::Entry *n = r.Find(0x1a);
                    if (id == 0x19 && n && !n->text.empty()) menu::TextRight(game, lang::Level(t, n->text[0]), lv_r, ty, ViewColor(e.color));
                    continue;
                }
                const int32_t k = id == 0x19 ? 0 : id == 0x1a ? 1 : id == 0x1b || id == 0x1f ? 2 : (id - 0x1c) % 4 == 0 ? 3 : id == 0x1d || id == 0x21 ? 4 : 5;
                const float at[6] = {lv, lv_r, label, cur_r, slash, slash + sw + 2.f};
                const render::Color c = ViewColor(e.color);
                if (k == 1 || k == 3) menu::TextRight(game, t, at[k], ty, c);
                else menu::Text(game, t, at[k], ty, c);
                continue;
            }
            if (LayoutParam(game, id, 8) & 4) menu::TextRight(game, t, x, ty, ViewColor(e.color));
            else menu::Text(game, t, x, ty, ViewColor(e.color));
        }
        float ix = ox + kMembersW - 24.f;
        for (const int32_t icon : r.loose_icons()) DrawMenuIcon(game, icon, ix, oy + y + 8.f), ix -= 18.f;
        const size_t place = static_cast<size_t>(flow_.slot % 15 * 8 + row.member);
        if (const int32_t tex = pictures_.at[place]; portrait_ && tex >= 0) {
            const auto &lk = look_[static_cast<size_t>(tex)];
            const looks::Pic pic = PageLook(game, flow_.slot, row.member, {lk.first, lk.second}, "save_file");
            portrait_(pic.image, ox + static_cast<float>(p.x) + (wide ? 30.f : 42.f), oy + y + h * 0.5f, 1.f, pic.palette);  // (T77: the i-mode size)
        }
    }
}

// PARITY: ENHANCEMENT the pad's Yes / No
void SaveScreen::DrawYesNo(GameCore &game, float bx, float by, float bw, int cursor) const {
    // (THE T26 STYLE: plain text; the chosen one black + yellow + the hand)
    const auto choice = [&](int msg, const char *text, float cx, bool on) {
        const std::string t = menu::Msg(game, msg, text);
        const float x = std::floor((cx - menu::TextW(t) * 0.5f) * 0.5f) * 2.f, y = by + 8.f;
        if (on) menu::Chosen(game, t, x, y, age_);
        else menu::Text(game, t, x, y, menu::kWhite);
    };
    const float yes = bx + bw * 0.5f - 50.f, no = bx + bw * 0.5f + 60.f;  // (M155: the hand off the frame)
    choice(kMsgYes, "Yes", yes, cursor == 0);
    choice(kMsgNo, "No", no, cursor == 1);
}

// PARITY: ENHANCEMENT the port's layout of the verified content
void SaveScreen::Draw(GameCore &game, bool held) const {
    if (!active_ && !held) return;
    const imode::FrameScreen screen("save");
    const MenuView v = View(game);
    const bool list = v.Find(0x11e) != nullptr;
    menu::Clear(game);
    if (list) {
        // (THE T26 STYLE, M153: the title and its hint in one box; the files in one window, split by grey lines; Delete / Back in their boxes)
        menu::Box(game, 0.f, 0.f, 640.f, menu::kBodyY - 2.f);
        menu::TextCentre(game, v.Text(0x11e), 320.f, 22.f, 600.f);  // (M155: 3 i-mode px under the frame)
        menu::TextCentre(game, v.Text(0x11f), 320.f, menu::kInfoY + menu::kInfoH * 0.5f, 600.f);
        menu::Box(game, 0.f, menu::kBodyY, 640.f, menu::kBodyBottom - menu::kBodyY);
        for (int r = 0; r < kVisible; ++r) {
            const int slot = top_ + r - Off();
            const float y = kListY + static_cast<float>(r) * kRowH;
            if (r > 0) menu::Line(kListX + 10.f, y - 2.f, kBarX - 6.f);
            if (slot < 0) DrawAutoRow(game, y, auto_row_);
            else DrawRow(game, v, slot, y, !auto_row_ && slot == flow_.slot);
        }
        menu::ScrollBar(kBarX, menu::kBodyY + 4.f, kBarW, menu::kBodyBottom - menu::kBodyY - 8.f, kRows + Off(), kVisible, top_);
        menu::Button(game, menu::kLeftButtonX, menu::Msg(game, kMsgDelete, "Delete"), button_ == 0 && !flow_.dlg, age_);  // (T111's second hand)
    } else {
        // (M155, TEXT ROOM AND ONE FONT: the members' window 400 wide, the right column's texts 22 apart with their room; the place,
        // Time and Gil in a box of three lines)
        menu::Box(game, 0.f, 0.f, kMembersW, 336.f);
        DrawMembers(game, v);
        menu::Box(game, kAskX, 0.f, 640.f - kAskX, 48.f);
        std::string file = FileSpaced(v.Text(0x13f));
        if ((lang::French() || lang::Spanish()) && menu::TextW(file) > 640.f - kAskX - 40.f) file = menu::Msg(game, 31, "");  // (Milestone 222: the game's short word: "Sauv. rapide")
        menu::TextCentre(game, file, kAskX + (640.f - kAskX) * 0.5f, 24.f, 640.f - kAskX - 40.f);  // (T79)
        menu::Box(game, kAskX, 50.f, 640.f - kAskX, 150.f);
        std::string ask = v.Text(0x141);
        std::replace(ask.begin(), ask.end(), '\n', ' ');
        float y = 64.f;
        for (const std::string &line : menu::WrapText(ask, 640.f - kAskX - 40.f)) menu::Text(game, line, kAskX + 18.f, y, ViewColor(v.Color(0x141))), y += 22.f;
        menu::Box(game, kAskX, 202.f, 640.f - kAskX, 134.f);
        y = 216.f;
        for (const std::string &line : menu::WrapText(v.loose_text(), 640.f - kAskX - 40.f))  // the place (two lines at most before Time)
            menu::Text(game, line, std::floor((kAskX + (640.f - kAskX) * 0.5f - menu::TextW(line) * 0.5f) * 0.5f) * 2.f, y), y += 22.f;
        for (const auto &[label, value, ty] : {std::tuple{0x14d, 0x14e, 272.f}, std::tuple{0x14b, 0x14c, 294.f}}) {
            menu::Text(game, v.Text(label), kAskX + 18.f, ty);
            std::string t;
            if (const MenuView::Entry *e = v.Find(value))
                for (const std::string &part : e->text) t = value == 0x14e ? part + t : t + part;
            menu::TextRight(game, t, 620.f, ty);
        }
        if (AsksFile(flow_.state) && !flow_.dlg) DrawYesNo(game, kAskX, kAskY + 50.f, kAskW, flow_.state == 0xa ? flow_.no : 0);
    }
    menu::BackButton(game, list && button_ == 1 && !flow_.dlg, age_);
    if (flow_.dlg && message_ >= 0) DrawLiveDialog(game, flow_, text_, dialog_cursor_, age_);
}

}  // namespace ffd::game
