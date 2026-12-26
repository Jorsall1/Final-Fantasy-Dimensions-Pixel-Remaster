// field_save_live.cpp -- saving and loading the live field (Milestone 108): the verified save functions
// (game/save_bin.h) through game/save_live.h, and the map load of a resumed game.
//
// This software may be modified and distributed under the terms of the MIT license.

#include <algorithm>
#include <array>
#include <cstdio>
#include <string>
#include <cstdlib>
#include <cstring>

#include "game/all_jobs.h"
#include "game/field_charanim.h"
#include "game/field_charinit.h"
#include "game/field_load.h"
#include "game/field_player.h"
#include "game/field_scene.h"
#include "game/game_core.h"
#include "game/save_live.h"

namespace ffd::game {

// GameClass::SaveGameData(slot) / SaveSuspendData() (slot 15) on the live state.
// PARITY: GLUE-ADAPTER the field's words of the images
bool FieldScene::SaveTo(GameCore &game, int slot, std::string *error) {
    SaveStore &store = game.saves();
    if (!store.Prepare(game)) {
        if (error) *error = "no boot data";
        return false;
    }
    LiveSave l;
    savebin::Game &s = l.s;
    GatherSave(events_vm_, battle_, game.assets().settings, [this](int k) { return MemberDisplayName(k); }, l);
    s.w19fdc = scen_.count();
    s.scenario_flags = scen_.t[11].data();
    s.w19fe4 = story_.g19fe4;
    s.w19fe8 = story_.g19fe8;
    s.play_ms = game.run().play_ms;
    s.w1a170 = w1a170_;
    s.w1a178 = w1a178_;
    s.map = chr_.dc10;  // (GAME_CLEAR sets the next scenario's map there)
    for (size_t k = 0; k < 64; ++k) {
        std::copy(chr_.c[k].w.begin(), chr_.c[k].w.end(), s.chara.begin() + static_cast<std::ptrdiff_t>(k * 50));
        std::copy(chr_.cmds[k].begin(), chr_.cmds[k].end(), s.commands.begin() + static_cast<std::ptrdiff_t>(k * 32));
    }
    s.look = chr_.look;
    const bool quick = slot == savebin::kSuspendSlot;
    // (Milestone 145, T6's canary FFD_AUTOSAVE_CANARY=stale: every autosave after the first is dropped, its line still printed -> run_tests.sh's
    // block autosave must find the resumed place differ from the last "suspend save" line)
    static const bool stale = [] { const char *c = std::getenv("FFD_AUTOSAVE_CANARY"); return c && !std::strcmp(c, "stale"); }();
    static int written = 0;
    if (quick && stale && written++ > 0) {
        std::printf("field: suspend save map %d (%d,%d) layer %d\n", s.map, s.chara[3], s.chara[4], s.chara[2]);
        return true;
    }
    const bool ok = quick ? savebin::SaveSuspendData(store.file, s) : savebin::SaveGameData(store.file, s, store.slots, slot);
    savebin::FlushSystemSave(store.file, store.slots.sys);
    w1a170_ = s.w1a170;
    w1a178_ = s.w1a178;
    if (!ok) {
        if (error) *error = "cannot write " + SaveStore::Path();
        return false;
    }
    std::printf("field: %s map %d (%d,%d) layer %d\n", quick ? "suspend save" : "save", s.map, s.chara[3], s.chara[4], s.chara[2]);
    if (!quick) game.assets().has_save = true;
    return true;
}

// SaveSceneExec's LoadGameData + FieldMapLoad, or LoadSuspendData + FieldMapContinue (slot 15): SetMapChange(1 / 2, the
// map, the hero's layer, cell and direction, keep only for the suspend image), run as the first ModeInit.
// PARITY: GLUE-ADAPTER
bool FieldScene::LoadFrom(GameCore &game, int slot) {
    SaveStore &store = game.saves();
    if (!store.Prepare(game)) return false;
    LiveSave l;
    savebin::Game &s = l.s;
    GatherSave(events_vm_, battle_, game.assets().settings, [this](int k) { return MemberDisplayName(k); }, l);
    s.w19fdc = scen_.count();
    s.scenario_flags = scen_.t[11].data();
    s.w19fe4 = story_.g19fe4;
    s.w19fe8 = story_.g19fe8;
    const bool quick = slot == savebin::kSuspendSlot;
    bool story_ok = true;
    store.file.story = [&](savebin::Game &g) {  // LoadStoryGameData, between the members and the flags
        events_vm_.RestoreVars(g.v, static_cast<uint32_t>(g.w1a174));
        events_vm_.set_chapter(g.w19fe0);
        story_.g19fe0 = g.w19fe0;
        story_ok = LoadStoryLive(game, &error_);
        g.v.m = events_vm_.vars().m;
        g.w19fe8 = story_.g19fe8;
    };
    const bool ok = quick ? savebin::LoadSuspendData(store.file, s) : savebin::LoadGameData(store.file, s, store.slots, slot);
    store.file.story = nullptr;
    savebin::FlushSystemSave(store.file, store.slots.sys);
    if (!ok || !story_ok) {
        std::printf("field: load failed: %s\n", ok ? error_.c_str() : "the file's checksum is wrong");
        return false;
    }
    const GameSettings before = game.assets().settings;  // (T54: the player's rows before the save's words come in)
    ApplySave(l, events_vm_, battle_, game.assets().settings,
              [this](int k, const std::string &n) { return IsDefaultName(k, n) ? std::string() : n; });
    PutTitleRowsOnTop(&game.assets().settings);  // PARITY: ENHANCEMENT (T10) the rows changed on the title's Settings in this run
    KeepRowsOverSave(&game.assets().settings, before);  // PARITY: ENHANCEMENT (T54) the player's own rows stay
    game.ApplySettings(false);
    story_.g19fe0 = s.w19fe0;
    story_.g19fe4 = s.w19fe4;
    story_.g19fe8 = s.w19fe8;
    game.run().play_ms = s.play_ms;
    w1a170_ = s.w1a170;
    w1a178_ = s.w1a178;
    if (quick) {
        // (LoadResumeData put the charas into the field: LoadMap with keep leaves them, InitInit forgets their pictures
        // and InitEventData reads them again)
        for (size_t k = 0; k < 64; ++k) {
            std::copy_n(s.chara.begin() + static_cast<std::ptrdiff_t>(k * 50), 50, chr_.c[k].w.begin());
            std::copy_n(s.commands.begin() + static_cast<std::ptrdiff_t>(k * 32), 32, chr_.cmds[k].begin());
        }
        chr_.look = s.look;
        events_vm_.words().encount_ratio = s.ad0;
        events_vm_.words().encount_bgm = s.ae8;
        events_vm_.SetCurrentBgm(s.bgm);
    }
    struct MainMode final : game::fieldload::MapChangeHost {  // (the scene change is the port's: the field is already open)
        bool ModeCheck(int32_t) override { return true; }
        void ModeChange(int32_t) override {}
        void SetWipe(int32_t, int32_t, int32_t) override {}
    } main_mode;
    const int32_t at[4] = {s.chara[2], s.chara[3], s.chara[4], s.chara[6]};
    const int layer = at[0], x = at[1], y = at[2];
    game::fieldload::MapChange m;
    (quick ? game::fieldload::FieldMapContinue : game::fieldload::FieldMapLoad)(main_mode, m, s.map, at);
    const bool loaded = RunModeInit(game, m.mode, m.w[0], m.w[1], m.w[2], m.w[3], m.w[4], m.w[5] != 0);
    if (!loaded) return false;
    std::printf("field: loaded %s: map %d (%d,%d) layer %d, %d gil, play %lld s\n", quick ? "quick save" : "save", s.map, x, y,
                layer, events_vm_.money(), static_cast<long long>(s.play_ms / 1000));
    int global = 0, member_magic = 0;
    for (int id = 0; id <= 0xff; ++id) global += events_vm_.MagicGlobal(id) ? 1 : 0;
    for (const auto &rec : battle_.records())
        for (size_t k = 0; k < 32; ++k) member_magic += __builtin_popcount(rec[0x5c + k]);
    std::printf("field: loaded learned magic: %d party-wide, %d member\n", global, member_magic);
    // FFD_T120_CANARY=load (tests): the loaded table's places 0 and 7 swapped back -- a swap lost on Save / Load (block party8_save fails)
    if (const char *c = std::getenv("FFD_T120_CANARY"); c && !std::strcmp(c, "load")) {  // PARITY: ENHANCEMENT test canary
        const int a = events_vm_.PartySlot(0), b = events_vm_.PartySlot(7);
        events_vm_.SetPartySlot(0, b);
        events_vm_.SetPartySlot(7, a);
    }
    std::string order;  // (T120 (7), Milestone 187: the loaded party table and each member's row word +0x134; block party8_save)
    for (int i = 0; i < 8; ++i)
        if (const int id = events_vm_.PartySlot(i); id >= 0 && static_cast<size_t>(id) < battle_.records().size())
            order += " " + std::to_string(id) + (battle_.records()[static_cast<size_t>(id)][0x134] ? "b" : "");
    std::printf("field: loaded party%s\n", order.c_str());
    DropOtherSideJobs(game);
    GiveStarterSkills("load");
    return true;
}

// T150 (Milestone 212): a save loaded with the all-jobs option off -- every main member in an other-side job becomes Jobless through the
// verified GameClass::ChangeJob(m, 1) (the script's / Job page's change on the live records and the bag: MenuMemberCall); a message
// names them (OK). The option on, or FFD_ORIGINAL (all_jobs_drop off): nothing.
// PARITY: ENHANCEMENT (FFD_T150_CANARY=kept: nothing changed -> block t150 fails)
void FieldScene::DropOtherSideJobs(GameCore &game) {
    const GameSettings &st = game.assets().settings;
    const ability::GameState *g = battle_.LiveState();
    if (st.all_jobs || !st.all_jobs_drop || !g) return;
    std::string text;
    for (const int32_t id : alljobs::OtherSideMembers(*g)) {
        const int job = g->roster[static_cast<size_t>(id)][0x34];
        const auto job_name = [&game](int j) {
            const std::string n(game.assets().PairName(7, j));
            return n.empty() ? "#" + std::to_string(j) : n;
        };
        const std::string line = MemberDisplayName(id) + ": " + job_name(job) + " -> " + job_name(alljobs::kJobless);
        std::printf("field: all jobs off: %s\n", line.c_str());
        alljobs::LogRecord("before", id, g->roster[static_cast<size_t>(id)].data());
        if (!alljobs::Canary("kept")) {  // (the Job page's change: ChangeJob, then SetEquipStrong's optimal equipment)
            std::array<int, 8> party{};
            for (int i = 0; i < 8; ++i) party[static_cast<size_t>(i)] = events_vm_.PartySlot(i);
            battle_.MenuMemberCall(fieldscript::kChangeJob, id, alljobs::kJobless, 0, party, events_vm_.inventory(), true);
        }
        alljobs::LogRecord("after", id, battle_.LiveState()->roster[static_cast<size_t>(id)].data());
        text += (text.empty() ? "" : "\n") + line;
    }
    jobs_note_text_ = text;  // (shown when the player first waits for a key: FieldScene::Tick)
}

// T157 (Milestone 218): the option on -- the skills the story gave by name to the other side's heroes, for the members in their jobs
// (game/all_jobs.h MissingStarters): after a script's LearnMagic / ChangeJob and after a load; the Job page does the same on its image.
// PARITY: ENHANCEMENT (off: nothing)
void FieldScene::GiveStarterSkills(const char *when) {
    const ability::GameState *g = battle_.LiveState();
    if (!game_ || !game_->assets().settings.all_jobs || !g) return;
    for (const alljobs::Starter &s : alljobs::MissingStarters(*g, events_vm_.inventory().magic)) {
        MemberRecord(s.member)[0x5c + (s.skill >> 3)] |= static_cast<uint8_t>(1u << (s.skill & 7));
        alljobs::LogStarter(when, s);
    }
}

// PARITY: ENHANCEMENT test trace (the G line)
void FieldScene::TraceSaveImage(int slot) {
    if (!field_trace_ || !game_) return;
    const std::vector<uint8_t> f = game_->saves().file.LoadFile();
    const size_t at = static_cast<size_t>(savebin::kSlotBase + slot * savebin::kSlotSize);
    const size_t n = static_cast<size_t>(slot == savebin::kSuspendSlot ? savebin::kSuspendSize : savebin::kSlotSize);
    std::fprintf(field_trace_, "G %d ", slot);
    for (size_t i = 0; i < n; ++i) std::fprintf(field_trace_, "%02x", f[at + i]);
    std::fprintf(field_trace_, "\n");
}

}  // namespace ffd::game
