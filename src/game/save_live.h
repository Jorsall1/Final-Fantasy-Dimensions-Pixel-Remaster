// save_live.h -- the live save.bin (Milestone 108): the verified save functions (game/save_bin.h) on the port's state.
//
// SaveStore owns the file (GetSaveDir() + "save.bin", the original's format: an Android save.bin can be copied in) and
// the slot summaries the title and the save screen show. LiveSave is the bridge: the GameClass / FieldClass words the
// images hold, gathered from / put back into the event VM, the battle system's records and the settings.
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <functional>
#include <memory>
#include <string>

#include "game/save_bin.h"
#include "game/scenario_data.h"

namespace ffd::game {

class BattleSystem;
class EventSystem;
class GameCore;
struct GameSettings;

// The images' state in one block (savebin::Game refers to the two others).
struct LiveSave {
    std::unique_ptr<ability::GameState> g = std::make_unique<ability::GameState>();
    std::unique_ptr<fieldvar::State> v = std::make_unique<fieldvar::State>();
    savebin::Game s{*g, *v};
};

// The event VM / records / settings part of the words; the field adds its own (position, play time, charas).
void GatherSave(const EventSystem &ev, const BattleSystem &bt, const GameSettings &st,
                const std::function<std::string(int)> &name, LiveSave &l);
// `custom(k, name)`: the name to keep for member k ("" = the language's default name).
void ApplySave(const LiveSave &l, EventSystem &ev, BattleSystem &bt, GameSettings &st,
               const std::function<std::string(int, const std::string &)> &custom);

class SaveStore {
public:
    class File final : public savebin::Host {
    public:
        std::vector<uint8_t> LoadFile() override;
        bool WriteFile(int32_t off, const uint8_t *data, int32_t len) override;
        void Time(int32_t out[6]) override;
        void LoadStoryGameData(savebin::Game &s) override;
        void SetVolumes(int32_t, int32_t, bool) override {}  // (ApplySave hands the settings over)
        std::function<void(savebin::Game &)> story;
    };
    static std::string Path();
    // The tables and a new game's members (the summaries' fixed member data); false without boot data.
    bool Prepare(GameCore &game);
    // GameClass::LoadSaveInfo, after the port's old save files went into free slots (once).
    void Refresh(GameCore &game);
    // LoadGameData / LoadSuspendData on a scratch state: is the slot loadable?
    bool Check(GameCore &game, int slot);
    savebin::Game &base() { return base_->s; }
    const scen::ScenarioData &scenarios() const { return scen_; }
    File file;
    savebin::Slots slots;

private:
    void ConvertOldSaves(GameCore &game);
    std::shared_ptr<const ability::Tables> tables_;
    scen::ScenarioData scen_;
    std::unique_ptr<LiveSave> base_;
};

}  // namespace ffd::game
