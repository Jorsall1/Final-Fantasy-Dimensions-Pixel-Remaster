// save_live.cpp -- see save_live.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: GLUE-ADAPTER the verified save functions (game/save_bin.cpp) on the port's state and the PC's file system

#include "game/save_live.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>

#include "fs/obb_archive.h"
#include "game/battle_system.h"
#include "game/field_event.h"
#include "game/game_core.h"
#include "game/save_data.h"
#include "game/start_data.h"
#include "platform/platform.h"

namespace ffd::game {

// PARITY: PLATFORM save folder
std::string SaveStore::Path() { return platform::GetSaveDir() + "save.bin"; }

// makeSaveFile("save.bin", 260000) and the "FJ00" mark (GameClass::Initialize, steps 1 and 5) on the first use. A file
// of another size is kept beside the new one (the original overwrites it with zeros).
// PARITY: PLATFORM file access (loadSaveFile @ 0x38123c, makeSaveFile @ 0x381134)
std::vector<uint8_t> SaveStore::File::LoadFile() {
    std::vector<uint8_t> b;
    if (platform::ReadFileBytes(Path(), &b) && b.size() == static_cast<size_t>(savebin::kFileSize)) return b;
    if (!b.empty()) {
        std::printf("save: save.bin has %zu bytes instead of %d: kept as save.bin.bad\n", b.size(), savebin::kFileSize);
        platform::WriteFileBytes(Path() + ".bad", b);
    }
    b.assign(static_cast<size_t>(savebin::kFileSize), 0);
    std::memcpy(b.data(), "FJ00", 4);
    platform::MakeDirs(platform::GetSaveDir());
    platform::WriteFileBytes(Path(), b);
    return b;
}

// PARITY: PLATFORM file access (GameClass::saveData @ 0x3ad700 / saveFile @ 0x381778; here the file is replaced whole)
bool SaveStore::File::WriteFile(int32_t off, const uint8_t *data, int32_t len) {
    std::vector<uint8_t> b = LoadFile();
    if (off < 0 || len < 0 || static_cast<size_t>(off) + static_cast<size_t>(len) > b.size()) return false;
    std::copy_n(data, len, b.begin() + off);
    const bool ok = platform::WriteFileBytes(Path(), b);
    if (!ok) std::printf("save: cannot write %s\n", Path().c_str());
    return ok;
}

// PARITY: PLATFORM time / gmtime
void SaveStore::File::Time(int32_t out[6]) {
    const std::time_t now = std::time(nullptr);
    const std::tm *t = std::gmtime(&now);
    const int32_t v[6] = {t->tm_year, t->tm_mon, t->tm_mday, t->tm_hour, t->tm_min, t->tm_sec};
    std::copy_n(v, 6, out);
}

void SaveStore::File::LoadStoryGameData(savebin::Game &s) {
    s.w19fe8 = s.w19fe0;
    if (story) story(s);
}

bool SaveStore::Prepare(GameCore &game) {
    if (base_) return true;
    const fs::ObbArchive *obb = game.assets().obb;
    std::vector<uint8_t> boot, cs;
    if (!obb || !obb->Read("boot_data.dat", &boot) || !obb->Read("chara_set.dat", &cs) || !game.assets().tables) {
        std::printf("save: no boot data\n");
        return false;
    }
    scen::LoadScenarioData(scen_, boot.data());
    base_ = std::make_unique<LiveSave>();
    ability::GameState &g = *base_->g;
    tables_ = game.assets().tables;
    g.t = tables_.get();
    InitMembers(g);
    g.member_count = 21;
    const start::StartWords w = start::WordsOf(scen_);
    start::RosterMembers mem(g);
    start::InitGameData(g, w, mem);
    std::vector<std::string> names;
    for (int k = 0; k < ability::kRosterSize; ++k)
        names.emplace_back(game.assets().messages.Get(4, k, game.assets().language).substr(0, 0x2f));
    start::ReadStartData(g, w, cs.data(), cs.size(), names);
    base_->s.w19fdc = scen_.count();
    base_->s.scenario_flags = scen_.t[11].data();  // [GameClass+0x1a108]
    return true;
}

void SaveStore::Refresh(GameCore &game) {
    if (!Prepare(game)) return;
    ConvertOldSaves(game);
    savebin::LoadSaveInfo(file, base_->s, slots);
    savebin::FlushSystemSave(file, slots.sys);
    int used = 0;
    for (size_t i = 0; i < 15; ++i) used += slots.info[i].used ? 1 : 0;
    std::printf("save: save.bin: %d files%s\n", used, savebin::IsSusupendSaveEnable(slots) ? " and the quick save" : "");
}

bool SaveStore::Check(GameCore &game, int slot) {
    if (!Prepare(game)) return false;
    LiveSave l;
    *l.g = *base_->g;
    File f;  // (no story data: only the checks count)
    if (slot == savebin::kSuspendSlot) return savebin::LoadSuspendData(f, l.s);
    return savebin::LoadGameData(f, l.s, slots, slot);
}

void GatherSave(const EventSystem &ev, const BattleSystem &bt, const GameSettings &st,
                const std::function<std::string(int)> &name, LiveSave &l) {
    ability::GameState &g = *l.g;
    savebin::Game &s = l.s;
    g.roster = bt.records();
    g.member_count = bt.member_count();
    g.t = bt.tables();
    for (int k = 0; k < ability::kRosterSize; ++k) {
        ability::MemberImage &m = g.roster[static_cast<size_t>(k)];
        const std::string n = name(k).substr(0, 0x2f);
        std::fill_n(m.begin(), 0x30, uint8_t{0});
        std::copy(n.begin(), n.end(), m.begin());
    }
    const fieldscript::Inventory &inv = ev.inventory();
    const fieldscript::Words &w = ev.words();
    for (size_t b = 0; b < 3; ++b) {
        g.money[b] = inv.money[b];
        g.party_magic[b] = inv.magic[b];
        g.party_ability[b] = inv.ability[b];
        std::copy_n(inv.count[b].begin(), savebin::kItems, s.count[b].begin());
        std::copy_n(inv.order[b].begin(), savebin::kItems, s.order[b].begin());
        g.job_open[b] = inv.jobs[b];
    }
    g.bag = inv.bag;
    std::copy(inv.memory.begin(), inv.memory.end(), g.fixed_stats.begin());
    std::copy(inv.degeon.begin(), inv.degeon.end(), s.degeon.begin());
    const party::Table t = ev.PartyTable();
    g.party = *t.party;
    std::copy_n(t.slots, 24, g.party_slots.begin());
    std::copy_n(t.entry, 3, s.entry.begin());
    *l.v = ev.vars();
    s.w19fe0 = ev.chapter();
    s.w1a174 = static_cast<int32_t>(l.v->sys_flags);
    s.timer_flags = w.timer;
    s.timer = w.timer_len;
    s.map_name = w.map_name_id;
    s.ad0 = w.encount_ratio;
    s.ae8 = w.encount_bgm;
    s.bgm = w.bgm;
    s.bgm_volume = st.bgm_volume;
    s.se_volume = st.se_volume;
    s.w1a140 = st.control;
    s.w1a144 = st.bgm_original ? 1 : 0;
    s.fix_screen = 0;
    s.config = {{st.battle_wait ? 0 : 1, st.battle_speed - 1, st.message_speed - 1, st.cursor_remember ? 1 : 0,
                 st.minimap ? 1 : 0}};
}

void ApplySave(const LiveSave &l, EventSystem &ev, BattleSystem &bt, GameSettings &st,
               const std::function<std::string(int, const std::string &)> &custom) {
    const ability::GameState &g = *l.g;
    const savebin::Game &s = l.s;
    // (Saves of the builds before Milestone 116 hold job-level caps below the 3 every member starts with: raised to it. The
    // original only ever raises a cap, so its own saves stay as they are.)
    auto roster = g.roster;
    for (size_t i = 0; i < roster.size() && static_cast<int32_t>(i) < g.member_count; ++i)
        for (size_t k = 0xd8; k < 0xec; ++k) roster[i][k] = std::max<uint8_t>(roster[i][k], 3);
    bt.SetRecords(roster, g.member_count);
    for (int k = 0; k < ability::kRosterSize; ++k) {
        const char *n = reinterpret_cast<const char *>(g.roster[static_cast<size_t>(k)].data());
        ev.SetMemberName(k, custom(k, std::string(n, strnlen(n, 0x2f))));
    }
    fieldscript::Inventory &inv = ev.inventory();
    fieldscript::Words &w = ev.words();
    for (size_t b = 0; b < 3; ++b) {
        inv.money[b] = g.money[b];
        inv.magic[b] = g.party_magic[b];
        inv.ability[b] = g.party_ability[b];
        std::copy(s.count[b].begin(), s.count[b].end(), inv.count[b].begin());
        std::copy(s.order[b].begin(), s.order[b].end(), inv.order[b].begin());
        inv.jobs[b] = g.job_open[b];
    }
    inv.bag = std::clamp(g.bag, 0, 2);
    std::copy(g.fixed_stats.begin(), g.fixed_stats.end(), inv.memory.begin());
    std::copy(s.degeon.begin(), s.degeon.end(), inv.degeon.begin());
    const party::Table t = ev.PartyTable();
    *t.party = std::clamp(g.party, 0, 2);
    std::copy_n(g.party_slots.begin(), 24, t.slots);
    std::copy_n(s.entry.begin(), 3, t.entry);
    ev.RestoreVars(*l.v, static_cast<uint32_t>(s.w1a174));
    ev.set_chapter(s.w19fe0);
    w.timer = s.timer_flags;
    w.timer_len = s.timer;
    w.map_name_id = s.map_name;
    w.encount_ratio = s.ad0;
    w.encount_bgm = s.ae8;
    w.bgm = s.bgm;
    st.bgm_volume = s.bgm_volume;
    st.se_volume = s.se_volume;
    st.control = s.w1a140;
    st.bgm_original = s.w1a144 == 1;
    st.battle_wait = s.config[0] == 0;
    st.battle_speed = s.config[1] + 1;
    st.message_speed = s.config[2] + 1;
    st.cursor_remember = s.config[3] == 1;
    st.minimap = s.config[4] != 0;
    st.Clamp();
}

// The port's own files of earlier builds (file01.dat .. file16.dat, quick.dat: game/save_data.h) go into free slots of
// save.bin, then get ".old" added to their names.
// PARITY: ENHANCEMENT conversion of the port's old saves
void SaveStore::ConvertOldSaves(GameCore &game) {
    for (const int old : OldSaves()) {
        std::string why;
        SaveGame o;
        if (!ReadOldSave(old, &o, &why)) {
            std::printf("save: %s: %s (left as it is)\n", OldSavePath(old).c_str(), why.c_str());
            continue;
        }
        savebin::LoadSaveInfo(file, base_->s, slots);
        int slot = old >= 0 && old < 15 && !slots.info[static_cast<size_t>(old)].used ? old : 0;
        while (slot < 15 && slots.info[static_cast<size_t>(slot)].used) ++slot;
        if (slot == 15) {
            std::printf("save: no free file for %s\n", OldSavePath(old).c_str());
            return;
        }
        EventSystem ev;
        ev.NewGame();
        ev.set_language(static_cast<int>(game.assets().language));
        ev.Load(o.script);
        ev.set_chapter(o.chapter);
        ev.SetVarWord(fieldvar::kE464, o.chapter);
        BattleSystem bt;
        bt.SetBag(&ev);
        std::vector<std::string> names;
        for (int k = 0; k < ability::kRosterSize; ++k)
            names.emplace_back(game.assets().messages.Get(4, k, game.assets().language).substr(0, 0x2f));
        bt.NewGameRecords(game, start::WordsOf(scen_), names);
        if (o.has_records) bt.SetRecords(o.records, o.member_count);
        else bt.MigrateMembers(o.members);
        LiveSave l;
        GatherSave(ev, bt, game.assets().settings, [&](int k) {
            const std::string &n = ev.MemberName(k);
            return n.empty() ? names[static_cast<size_t>(k)] : n;
        }, l);
        l.s.w19fdc = base_->s.w19fdc;
        l.s.scenario_flags = base_->s.scenario_flags;
        l.s.w19fe4 = l.s.w19fe8 = o.chapter;
        l.s.play_ms = static_cast<int64_t>(o.play_ticks) * 1000 / 30;
        l.s.map = o.map;
        l.s.chara[2] = o.layer, l.s.chara[3] = o.x, l.s.chara[4] = o.y, l.s.chara[6] = o.dir;
        if (!savebin::SaveGameData(file, l.s, slots, slot)) return;
        savebin::FlushSystemSave(file, slots.sys);
        RetireOldSave(old);
        std::printf("save: %s is now File %d of save.bin (map %d (%d,%d))\n", OldSavePath(old).c_str(), slot + 1, o.map, o.x, o.y);
    }
}

}  // namespace ffd::game
