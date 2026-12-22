// save_view.h -- what the save scene and the dialogs show (Milestone 113), as the menu pages' draw commands (game/menu_view.h).
//
// Verified 1:1 against libjniproxy.so under unicorn (tools/parity/emu_view.py):
//   GameClass::SaveSceneDraw(gfx)              @ 0x3db678..0x3db7a0   GameClass::DrawSaveSlotList()   @ 0x3ee314..0x3ee738
//   GameClass::DrawSaveSlotInfo(gfx, int)      @ 0x3ee738..0x3eeb7c   GameClass::DrawSaveSlot(int, bool) @ 0x3eeb7c..0x3ef3ec
//   GameClass::DialogDraw(gfx)                 @ 0x3dc084..0x3dc248   GameClass::DrawMemberInfoSub2(...) @ 0x3efb64..0x3efe9c
//   GameClass::CreateStoryTitleAll(int)        @ 0x3ed9fc..0x3edbd0
//   GameClass::SplitString(char const*, char const*, int&) / GetTokenCount @ 0x3eb4ac..0x3eb644 / 0x3eb300..0x3eb3f8
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "game/menu_view.h"
#include "game/save_bin.h"
#include "game/save_flow.h"

namespace ffd::game::menucls {

// The names the save scene reads beside ViewTexts.
class SaveTexts {
public:
    virtual ~SaveTexts() = default;
    enum Table : int32_t { kTitle, kSubtitle, kChapter };  // GameClass+0x19ff0 / +0x19ff8 / +0x1a000, by scenario
    virtual std::optional<std::string> Scenario(Table t, int32_t n) = 0;  // (nullopt: NULL)
    virtual int32_t Places() = 0;                // +0x1a030
    virtual std::string Place(int32_t n) = 0;    // [+0x1a020][n]
};

constexpr int32_t kSaveAnm = 100;  // the animator id of place 0 (GameClass+0x74f08)

struct SaveView {
    View &v;
    const saveflow::State &flow;
    const savebin::Slots &slots;
    SaveTexts &t;
    std::array<bool, 120> picture{};    // the places' animators that have their data (+0xb0)
    bool panel = false;                 // [GameClass+0x7bf90] the file page's member list
    int32_t steps = 0;                  // +0x17568
    int32_t scenarios = 0;              // +0x19fdc
    int32_t scenario_flags = 0;         // +0x1a0ec
    int32_t clip_y = 0, clip_h = 0;     // +0x35050 / +0x35058
    int32_t text_width = 640;           // +0x17584
    // ReadSaveSceneSlotImage(slot, false, true, load): the pictures still missing (it may change `picture`).
    std::function<bool(SaveView &, int32_t slot, bool load)> read;
};

void SaveSceneDraw(SaveView &s);
void DrawSaveSlotList(SaveView &s);
void DrawSaveSlotInfo(SaveView &s, int32_t slot);
bool DrawSaveSlot(SaveView &s, int32_t slot, bool load);
std::string CreateStoryTitleAll(SaveView &s, int32_t scenario);
std::vector<std::string> SplitString(ViewTexts &t, const std::string &s, int32_t width);

// The dialog (GameClass+0x4def0..): its title / text (nullopt: NULL).
struct Dialog {
    int32_t type = 0;       // +0x4def4: 1 Yes / No
    bool dim = false;       // +0x4df14: darkens the screen
    bool widget = false;    // [+0x4dee8]
    std::optional<std::string> title;
    std::string text;
};
void DialogDraw(View &v, const Dialog &d);
void DrawMemberInfoSub2(View &v, const uint8_t *member, int32_t anm, int32_t x, int32_t y);

extern bool g_save_canary;  // tools/parity: the next chapter's name on a cleared file is missing

}  // namespace ffd::game::menucls
