// boot_live.cpp -- GameCore::LoadBoot: what the calls of the VERIFIED gmain::LoadBootData / SettingMessageData (game/game_run.h)
// reach in the port. It runs once, before the boot logos (the original: in the boot scene); a file that is missing shows the
// error screen from there.
//
// This software may be modified and distributed under the terms of the MIT license.
#include <cstdio>

#include "game/field_scene.h"
#include "game/game_core.h"
#include "game/lang.h"
#include "game/main_live.h"
#include "fs/rom_loaders.h"
#include "game/scenario_data.h"

namespace ffd::game {

// PARITY: GLUE-ADAPTER
std::string CharaFile(const GameAssets &a, int32_t image, int32_t palette) {
    struct Files final : gmain::FileHost {
        const fs::ObbArchive *obb;
        explicit Files(const fs::ObbArchive *o) : obb(o) {}
        bool Exists(const std::string &n) override { return obb->Find(n) != nullptr; }
    } files(a.obb);
    return gmain::CharaImageFile(files, image, palette, false);
}

// PARITY: GLUE-ADAPTER
void InitMembers(ability::GameState &g) {
    struct Host final : gmain::InitHost {
        ability::GameState &g;
        explicit Host(ability::GameState &x) : g(x) {}
        void Create(Pool, int32_t) override {}  // (the effect stores make their own pools, FieldEffects and the battle's hooks)
        void MemberNo(int32_t member, int32_t no) override { g.roster[static_cast<size_t>(member)][0x30] = static_cast<uint8_t>(no); }
    } h(g);
    gmain::InitWords w;
    gmain::Init(h, w);
}

// PARITY: GLUE-ADAPTER
void GameCore::LoadBoot() {
    GameAssets &a = assets_;
    struct Boot final : gmain::BootHost {
        GameAssets &a;
        std::vector<uint8_t> data;
        std::shared_ptr<ability::Tables> t = std::make_shared<ability::Tables>();
        scen::ScenarioData scen;
        explicit Boot(GameAssets &x) : a(x) {}
        uint32_t At(int32_t section) const {  // boot_data.dat's offset table
            const size_t o = static_cast<size_t>(section) * 4;
            return o + 4 > data.size() ? 0u
                                       : static_cast<uint32_t>(data[o]) | static_cast<uint32_t>(data[o + 1]) << 8 |
                                             static_cast<uint32_t>(data[o + 2]) << 16 | static_cast<uint32_t>(data[o + 3]) << 24;
        }
        // PARITY: GLUE-ADAPTER
        int32_t Call(gmain::BootFn fn, std::initializer_list<int32_t> args) override {
            const int32_t n = args.size() ? *args.begin() : 0;
            switch (fn) {
                case gmain::kBootLoad: {
                    const char *name = gmain::kBootFiles[static_cast<size_t>(n)];
                    const bool ok = n == gmain::kFileBoot ? a.obb->Read(name, &data) : a.obb->Find(name) != nullptr;
                    if (!ok) std::printf("boot: %s is missing\n", name);
                    return ok ? 1 : 0;
                }
                case gmain::kBootTable: {
                    std::string why;
                    if (n == 0 && !t->Parse(data, &why)) std::printf("boot: boot_data.dat: %s\n", why.c_str());  // (all eight at once)
                    if (n == 6 && data.size() > 0x40) scen::LoadScenarioData(scen, data.data());
                    return 0;
                }
                case gmain::kBootSection: {
                    const size_t lo = At(n), hi = At(n + 1);
                    if (lo > hi || hi > data.size()) return 0;
                    if (n == 12) a.weapon_fx.assign(data.begin() + static_cast<std::ptrdiff_t>(lo), data.begin() + static_cast<std::ptrdiff_t>(hi));
                    return 1;
                }
                // The memory lists, the sound bank, the shop, the level table (Tables::Parse has it), the packs (read where they are
                // used), and the game's and the field's first state (FieldScene::Enter makes them).
                case gmain::kBootMemoryRelease: case gmain::kBootMemoryList: case gmain::kBootLevels: case gmain::kBootPurchaseSet:
                case gmain::kBootInitGame: case gmain::kBootFieldDispose: case gmain::kBootPack: return 0;
                case gmain::kBootSound: case gmain::kBootPurchase: case gmain::kBootStory: case gmain::kBootStart: case gmain::kBootField:
                    return 1;
            }
            return 0;
        }
    } boot(a);
    const bool ok = gmain::LoadBootData(boot, boot_, true);
    a.tables = boot.t;
    scenario_count_ = boot.scen.count();
    SettingNames();
    std::printf("boot: %s, %d spells, %d jobs, %d monsters, %d scenarios\n", ok ? "data loaded" : "DATA MISSING", a.tables->magic_count, a.tables->job_count,
                a.tables->monster_count, scenario_count_);
}

// PARITY: GLUE-ADAPTER GameClass::LoadMessageData's table 13 and the VERIFIED SettingMessageData in the language's texts
void GameCore::SettingNames() {
    GameAssets &a = assets_;
    std::vector<uint8_t> bytes;
    if (fs::SystemMessages sm; a.ReadTexts("system_message.dat", &bytes) &&
                               fs::LoadMessageData(bytes.data(), bytes.size(), static_cast<int32_t>(a.language), &sm))
        a.help_rows = sm.help;
    // PARITY: GLUE-ADAPTER the records' name pointers -> the texts
    struct Names final : gmain::NameHost {
        GameAssets &a;
        explicit Names(GameAssets &x) : a(x) {}
        void Set(gmain::NameOf of, int32_t record, int32_t field, int32_t text) override {
            static constexpr struct {
                int table, fields;
            } kTable[7] = {{6, 2}, {8, 2}, {7, 2}, {5, 2}, {9, 2}, {12, 1}, {11, 3}};
            if (of == gmain::kOfPurchase) return;  // (no shop on PC)
            const auto [table, fields] = kTable[of];
            auto &v = a.names[static_cast<size_t>(of)];
            if (static_cast<size_t>(record) >= v.size()) v.resize(static_cast<size_t>(record) + 1);
            v[static_cast<size_t>(record)][static_cast<size_t>(field)] =
                std::string(a.messages.GetField(static_cast<size_t>(table), text / fields, a.language, fields, text % fields));
        }
        void LoadHelp() override {}  // (GameAssets::help_rows)
    } names(a);
    const ability::Tables &t = *a.tables;
    gmain::SettingMessageData(names, {t.magic_count, t.job_count, t.command_count, t.passive_count, t.monster_count, scenario_count_, 0});
}

// PARITY: ENHANCEMENT (PHASE4.md) a text file as the language in use has it
bool GameAssets::ReadTexts(const std::string &file, std::vector<uint8_t> *bytes) const {
    if (!obb->Read(file, bytes)) return false;
    if (lang::Spanish()) lang::ToSpanish(file, bytes);
    return true;
}

// PARITY: ENHANCEMENT (Milestone 221, PHASE3.md) the language of every text, changed while the game runs
void GameCore::SetLanguage(fs::Language l) {
    const fs::Language before = lang::Current();
    assets_.language = lang::Column(l);
    lang::Use(l);
    if (l == before) return;
    if ((l == fs::Language::Spanish) != (before == fs::Language::Spanish)) {  // (PHASE4.md: the English column's texts change)
        std::vector<uint8_t> bytes;
        std::string why;
        if (!assets_.ReadTexts("system_message.dat", &bytes) || !assets_.messages.Parse(bytes, &why)) std::printf("text check: %s\n", why.c_str());
    }
    if (assets_.tables) SettingNames();
    if (field_) field_->LanguageChanged(*this);
    if (main_live_) main_live_->LanguageChanged();
    std::printf("game: language %d -> %d\n", static_cast<int>(before), static_cast<int>(l));
}

}  // namespace ffd::game
