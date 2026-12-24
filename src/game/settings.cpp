// settings.cpp -- GameSettings persistence (config.ini in the save folder).
//
// The Android build keeps its options in the system save (GameClass
// FlushSystemSave); the port writes a small "key = value" text file beside
// its save files so the options survive between runs and stay hand-editable.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: PLATFORM PC settings file

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "game/cheats.h"
#include "game/lang.h"
#include "game/game_core.h"
#include "platform/platform.h"

namespace ffd::game {

namespace {

std::string SettingsPath() { return platform::GetSaveDir() + "config.ini"; }

struct Field {
    const char *key;
    int GameSettings::*i;
    bool GameSettings::*b;
};

const Field kFields[] = {
    {"bgm_volume", &GameSettings::bgm_volume, nullptr},
    {"se_volume", &GameSettings::se_volume, nullptr},
    {"control", &GameSettings::control, nullptr},
    {"minimap", nullptr, &GameSettings::minimap},
    {"battle_wait", nullptr, &GameSettings::battle_wait},
    {"cursor_remember", nullptr, &GameSettings::cursor_remember},
    {"battle_speed", &GameSettings::battle_speed, nullptr},
    {"message_speed", &GameSettings::message_speed, nullptr},
    {"bgm_original", nullptr, &GameSettings::bgm_original},
    {"battle_transition", nullptr, &GameSettings::battle_classic},  // (written as a word: new / classic)
    {"party_position", nullptr, &GameSettings::party_original},     // (T49, written as a word: new / original)
    {"menu_job_looks", nullptr, &GameSettings::menu_job_looks},     // (T66 / T73)
    // (T45, M158: autosave_in_load is no longer read or written: the Autosave entry is always on; an old file's row is ignored)
    // (T92, M179: save_anywhere / quick_save_keep are no longer read or written: both always on for the player; an old file's rows are ignored)
    {"keep_settings_on_load", nullptr, &GameSettings::keep_settings_on_load},  // (T54, M170)
    {"ride_speed_fix", nullptr, &GameSettings::ride_speed_fix},  // (T85, M178)
    {"status_cycle", nullptr, &GameSettings::status_cycle},      // (T130, M192)
    {"float_shown", nullptr, &GameSettings::float_shown},        // (T146, M209)
    {"declick", nullptr, &GameSettings::declick},                // (T156, M217, written as a word: on / off)
    // (T120, M186: party_bench_limit is no longer read or written: the bench limit is deleted; an old file's row is ignored)
    {"debug_log", nullptr, &GameSettings::debug_log},  // (T56, M170)
    {"always_dash", nullptr, &GameSettings::always_dash},
    {"message_typing", nullptr, &GameSettings::message_typing},  // (written as a word: fast / instant; T44: old files' "typed" read too)
    {"minimap_size", &GameSettings::minimap_size, nullptr},
    // (T126, M192: lead_member is no longer read or written: the LB / RB lead look is removed; an old file's row is ignored)
};

std::string Trim(const std::string &s) {
    const size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return {};
    const size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

}  // namespace

void GameSettings::Clamp() {
    bgm_volume = std::clamp(bgm_volume, 0, 100);
    se_volume = std::clamp(se_volume, 0, 100);
    control = std::clamp(control, 0, 2);
    battle_speed = std::clamp(battle_speed, 1, 6);
    message_speed = std::clamp(message_speed, 1, 6);
    minimap_size = std::clamp(minimap_size, 0, 2);
    for (int *m : {&exp_mult, &ap_mult, &jp_mult, &gil_mult})
        if (*m < 0 || *m >= cheats::kMults) *m = cheats::kMultOne;
    if (fps_cap != 0 && fps_cap != 60 && fps_cap != 120) fps_cap = 60;  // (a broken value: the default)
    if (window_w < 640 || window_w > 16384 || window_h < 360 || window_h > 16384) window_w = 1280, window_h = 720;
}

namespace {

// T10 / T11 (Milestone 149): the port's own rows that replays ignore (GameSettings::port_rows).
// PARITY: PLATFORM the rows' names in config.ini
bool PortRow(const std::string &key) {
    return key == "screen" || key == "screen_shape" || key == "window_size" || key == "fps_cap" || key == "vsync" || key.rfind("touch_", 0) == 0 || key.rfind("pad_", 0) == 0 ||
           key.rfind("key_", 0) == 0;
}

// PARITY: PLATFORM a remappable button by its config.ini name (pad_confirm, key_lt, ...)
bool BindKey(const std::string &name, platform::Key *k) {
    return platform::KeyFromName(name, k) && platform::IsRemappable(*k);
}

// PARITY: PLATFORM one port row from config.ini (a broken value: the default stays)
void ReadPortRow(GameSettings *out, const std::string &key, const std::string &value) {
    platform::Key k = platform::Key::Count;
    if (key == "screen") {
        if (value == "windowed" || value == "borderless") out->windowed = value == "windowed";
    } else if (key == "window_size") {
        int w = 0, h = 0;
        if (std::sscanf(value.c_str(), "%dx%d", &w, &h) == 2) out->window_w = w, out->window_h = h;
    } else if (key == "fps_cap") {
        out->fps_cap = value == "uncapped" ? 0 : std::atoi(value.c_str());
    } else if (key == "screen_shape") {
        out->wide_169 = value == "16:9";
    } else if (key == "vsync") {
        if (value == "on" || value == "off" || value == "1" || value == "0") out->vsync = value == "on" || value == "1";
    } else if (key == "touch_buttons") {
        out->touch_off = value == "off";
    } else if (key == "touch_opacity") {
        if (const int v = std::atoi(value.c_str()) / 10 * 10; v >= 10 && v <= 100) out->touch_opacity = v;
    } else if (key == "touch_vibration") {
        out->touch_vibration = value != "off";
    } else if (key == "touch_layout") {
        out->touch_layout = value;
    } else if (key.rfind("pad_", 0) == 0 && BindKey(key.substr(4), &k)) {
        out->pad_bind[static_cast<size_t>(k)] = value;
    } else if (key.rfind("key_", 0) == 0 && BindKey(key.substr(4), &k)) {
        out->key_bind[static_cast<size_t>(k)] = value;
    }
}

// T50 (Milestone 161) the Cheat tab's rows: random_encounters = on / off, <exp|ap|jp|gil>_multiplier = 0x / 0.5x / 1x / 2x / 4x; a
// value it does not know: the default (On / 1x).
// PARITY: ENHANCEMENT (Milestone 161, T50) the Cheat tab's rows in config.ini
int *CheatMult(GameSettings *s, const std::string &key) {
    if (key == "exp_multiplier") return &s->exp_mult;
    if (key == "ap_multiplier") return &s->ap_mult;
    if (key == "jp_multiplier") return &s->jp_mult;
    if (key == "gil_multiplier") return &s->gil_mult;
    return nullptr;
}

// PARITY: ENHANCEMENT (Milestone 161, T50) the Cheat tab's rows in config.ini
bool ReadCheatRow(GameSettings *out, const std::string &key, const std::string &value) {
    if (key == "random_encounters") {
        out->random_encounters = value == "off" || value == "0" || value == "false" ? 0 : value == "half" ? 1 : 2;
        return true;
    }
    if (key == "all_jobs") {  // (T150, Milestone 212)
        out->all_jobs = value == "on" || value == "1" || value == "true";
        return true;
    }
    if (int *m = CheatMult(out, key)) {
        const int v = cheats::MultFromWord(value);
        *m = v >= 0 ? v : cheats::kMultOne;
        return true;
    }
    return false;
}

}  // namespace

bool LoadSettings(GameSettings *out) {
    std::vector<uint8_t> bytes;
    if (!platform::ReadFileBytes(SettingsPath(), &bytes)) return false;
    const std::string text(bytes.begin(), bytes.end());
    size_t pos = 0;
    while (pos < text.size()) {
        size_t end = text.find('\n', pos);
        if (end == std::string::npos) end = text.size();
        const std::string line = Trim(text.substr(pos, end - pos));
        pos = end + 1;
        if (line.empty() || line[0] == '#' || line[0] == ';') continue;
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = Trim(line.substr(0, eq)), value = Trim(line.substr(eq + 1));
        if (key == "language") {  // (Milestone 221; an unknown word: English)
            out->language = lang::KeyOf(lang::FromKey(value));
            continue;
        }
        if (PortRow(key)) {
            if (out->port_rows) ReadPortRow(out, key, value);
            else out->port_rows_text += line + "\n";
            continue;
        }
        if (ReadCheatRow(out, key, value)) continue;  // (T50)
        // (T92's canary, FFD_T92_CANARY=read: an old file's save_anywhere / quick_save_keep honoured again -> block sw_e's t92 check fails)
        if (static const bool t92 = std::getenv("FFD_T92_CANARY") != nullptr; t92 && (key == "save_anywhere" || key == "quick_save_keep"))
            (key == "save_anywhere" ? out->save_anywhere : out->quick_save_keep) = std::atoi(value.c_str()) != 0;
        for (const Field &f : kFields) {
            if (key != f.key) continue;
            const int v = std::atoi(value.c_str());
            if (f.i) out->*(f.i) = v;
            else out->*(f.b) = v != 0 || value == "true" || value == "on" || value == "classic" || value == "original" || value == "typed" || value == "fast";
        }
    }
    out->Clamp();
    return true;
}

bool SaveSettings(const GameSettings &s) {
    std::string text = "# Final Fantasy Dimensions (PC port) options -- the in-game Config menu writes this file.\n";
    for (const Field &f : kFields) {
        text += f.key;
        text += " = ";
        if (f.b == &GameSettings::battle_classic) text += s.battle_classic ? "classic" : "new";
        else if (f.b == &GameSettings::party_original) text += s.party_original ? "original" : "new";
        else if (f.b == &GameSettings::message_typing) text += s.message_typing ? "fast" : "instant";
        else if (f.b == &GameSettings::declick) text += s.declick ? "on" : "off";
        else text += std::to_string(f.i ? s.*(f.i) : (s.*(f.b) ? 1 : 0));
        text += '\n';
    }
    text += "language = " + s.language + "\n";  // (Milestone 221)
    text += std::string("random_encounters = ") + (s.random_encounters == 2 ? "on" : s.random_encounters ? "half" : "off") + "\n";  // (T50)
    text += std::string("all_jobs = ") + (s.all_jobs ? "on" : "off") + "\n";  // (T150)
    for (const auto &[key, m] : {std::pair<const char *, int>{"exp_multiplier", s.exp_mult}, {"ap_multiplier", s.ap_mult},
                                 {"jp_multiplier", s.jp_mult}, {"gil_multiplier", s.gil_mult}})
        text += std::string(key) + " = " + cheats::kMultName[std::clamp(m, 0, cheats::kMults - 1)] + "\n";
    if (!s.port_rows && !s.port_rows_changed) {
        text += s.port_rows_text;  // (a replay's run: the file's own rows stay as they were)
    } else {
        text += std::string("screen = ") + (s.windowed ? "windowed" : "borderless") + "\n";
        text += std::string("screen_shape = ") + (s.wide_169 ? "16:9" : "full") + "\n";
        text += "window_size = " + std::to_string(s.window_w) + "x" + std::to_string(s.window_h) + "\n";
        text += "fps_cap = " + (s.fps_cap == 0 ? std::string("uncapped") : std::to_string(s.fps_cap)) + "\n";
        // (FFD_CONFIG_CANARY=write, tests: the VSync row not written -> block settings must fail)
        static const bool skip = std::getenv("FFD_CONFIG_CANARY") && std::string(std::getenv("FFD_CONFIG_CANARY")) == "write";
        if (!skip) text += std::string("vsync = ") + (s.vsync ? "on" : "off") + "\n";
        if (platform::PhoneRows()) {
            text += std::string("touch_buttons = ") + (s.touch_off ? "off" : "auto") + "\ntouch_opacity = " + std::to_string(s.touch_opacity) +
                    "\ntouch_vibration = " + (s.touch_vibration ? "on" : "off") + "\n";
            if (!s.touch_layout.empty()) text += "touch_layout = " + s.touch_layout + "\n";
        }
        for (size_t i = 0; i < static_cast<size_t>(platform::Key::Count); ++i) {
            const auto k = static_cast<platform::Key>(i);
            if (!platform::IsRemappable(k)) continue;
            if (!s.pad_bind[i].empty()) text += std::string("pad_") + platform::KeyName(k) + " = " + s.pad_bind[i] + "\n";
            if (!s.key_bind[i].empty()) text += std::string("key_") + platform::KeyName(k) + " = " + s.key_bind[i] + "\n";
        }
    }
    const std::string dir = platform::GetSaveDir();
    if (!platform::MakeDirs(dir)) return false;
    return platform::WriteFileBytes(SettingsPath(), std::vector<uint8_t>(text.begin(), text.end()));
}

// T11: config.ini's buttons into the platform's tables, in the file's order (swaps as on the page); a name the platform does
// not know: that button's default, said in the log.
// PARITY: PLATFORM the buttons' rows
void ApplyBindings(GameSettings *s) {
    platform::ResetBindings(true, true);
    for (size_t i = 0; i < static_cast<size_t>(platform::Key::Count); ++i) {
        const auto k = static_cast<platform::Key>(i);
        if (!s->pad_bind[i].empty() && !platform::SetPadBinding(k, s->pad_bind[i])) {
            std::printf("game: config.ini pad_%s = %s unknown: the default\n", platform::KeyName(k), s->pad_bind[i].c_str());
            s->pad_bind[i].clear();
        }
        if (!s->key_bind[i].empty() && !platform::SetKeyBinding(k, s->key_bind[i])) {
            std::printf("game: config.ini key_%s = %s unknown: the default\n", platform::KeyName(k), s->key_bind[i].c_str());
            s->key_bind[i].clear();
        }
    }
    ReadBindings(s);
}

// T11: the platform's tables into the rows (a default one is written as "", so the file keeps only the changed buttons).
// PARITY: PLATFORM the buttons' rows
void ReadBindings(GameSettings *s) {
    for (size_t i = 0; i < static_cast<size_t>(platform::Key::Count); ++i) {
        const auto k = static_cast<platform::Key>(i);
        if (!platform::IsRemappable(k)) continue;
        const std::string p = platform::PadBinding(k), kb = platform::KeyBinding(k);
        s->pad_bind[i] = p == platform::DefaultPadBinding(k) ? "" : p;
        s->key_bind[i] = kb == platform::DefaultKeyBinding(k) ? "" : kb;
    }
}

namespace {
// PARITY: PLATFORM the nine rows of the original's config words, as ints
std::array<int, 9> OrigRows(const GameSettings &s) {
    return {s.bgm_volume, s.se_volume, s.control, s.minimap ? 1 : 0, s.battle_wait ? 1 : 0, s.cursor_remember ? 1 : 0,
            s.battle_speed, s.message_speed, s.bgm_original ? 1 : 0};
}
}  // namespace

// PARITY: ENHANCEMENT (Milestone 149, T10) the rows changed on the title
void NoteTitleRows(GameSettings *s, const GameSettings &before) {
    const auto a = OrigRows(before), b = OrigRows(*s);
    for (size_t i = 0; i < a.size(); ++i)
        if (a[i] != b[i]) s->title_mask |= 1u << i, s->title_vals[i] = b[i];
}

// PARITY: ENHANCEMENT (Milestone 149, T10) the title's rows over a loaded save's config words
void PutTitleRowsOnTop(GameSettings *s) {
    if (!s->title_mask) return;
    const auto on = [&](int i) { return (s->title_mask >> i) & 1u; };
    const auto &v = s->title_vals;
    if (on(0)) s->bgm_volume = v[0];
    if (on(1)) s->se_volume = v[1];
    if (on(2)) s->control = v[2];
    if (on(3)) s->minimap = v[3] != 0;
    if (on(4)) s->battle_wait = v[4] != 0;
    if (on(5)) s->cursor_remember = v[5] != 0;
    if (on(6)) s->battle_speed = v[6];
    if (on(7)) s->message_speed = v[7];
    if (on(8)) s->bgm_original = v[8] != 0;
    std::printf("game: the title's Config rows (mask %03x) over the save's\n", s->title_mask);
}

// PARITY: ENHANCEMENT (Milestone 170, T54) the player's nine Config rows over a loaded save's config words (keep_settings_on_load;
// FFD_ORIGINAL=1 clears it: the save's words, as the original). The save file is not rewritten until the next save.
// FFD_T54_CANARY=1: the save's words win with the setting on -> block t54 must fail.
void KeepRowsOverSave(GameSettings *s, const GameSettings &before) {
    static const bool canary = std::getenv("FFD_T54_CANARY") != nullptr;
    if (s->keep_settings_on_load && !canary) {
        s->bgm_volume = before.bgm_volume, s->se_volume = before.se_volume, s->control = before.control;
        s->minimap = before.minimap, s->battle_wait = before.battle_wait, s->cursor_remember = before.cursor_remember;
        s->battle_speed = before.battle_speed, s->message_speed = before.message_speed, s->bgm_original = before.bgm_original;
    }
    const auto r = OrigRows(*s);
    std::printf("game: Config rows after the load (%s): %d %d %d %d %d %d %d %d %d\n", s->keep_settings_on_load ? "kept" : "the save's",
                r[0], r[1], r[2], r[3], r[4], r[5], r[6], r[7], r[8]);
}

}  // namespace ffd::game
