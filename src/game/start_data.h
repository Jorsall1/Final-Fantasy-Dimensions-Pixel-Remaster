// start_data.h -- the MEMBER_STATUS records of a new game (Milestone 89): GameClass::ReadStartData (chara_set.dat) and
// the member slices of GameClass::InitGameData, ported 1-to-1 on the GameClass image (ability::GameState) and verified
// under unicorn (tools/parity/emu_start.py).
//
//   MEMBER_STATUS::Init()             @ 0x3ad0f0..0x3ad168
//   GameClass::InitGameData()         @ 0x3dfc50..0x3dffac: the roster loops 0x3dfd3c..0x3dfdbc (Init, then
//                                     +0xd8..+0xeb = the job-level cap byte GameClass+0x1a0c8) and 0x3dff20..0x3dff8c
//                                     (+0x494..+0x4c3: the field-model ids); FieldClass::SetPartyMember(0, start
//                                     member) at 0x3dfef0 (VERIFIED, game/field_party.cpp)
//   GameClass::ReadStartData()        @ 0x3dffac..0x3e0710
//   GameClass::AddJp(int, int)        @ 0x3e7024..0x3e708c
//
// chara_set.dat (MtxFileManager::LoadFile(GameClass+0x173a8) = "chara_set.dat"): the s32 LE at +4 is section 0's
// offset, the s32 LE at +8 section 1's. Section 0: s16 BE member count (-> GameClass+0x1a17c), then per
// member: u8 n + n skipped bytes (s8 n), u8 +0x31, u8 +0x32, u8 job (+0x34), u8 level (+0x114 = MIN(cap, MAX(1, b) - 1),
// +0x38 EXP = the level table's BE32), 7 x u8 (+0x40..+0x4c s16), [SetJobStatus(m, true)] u8 hand (+0x33), 5 x BE16
// equipment (+0x4e..), u8 (+0x58 s32), 6 x BE16 set abilities (AddMemberSlotAbility), u8 (+0xb6 s16), 4 x u8
// (+0xb8..+0xbb), u8 (+0xbc s32; +0xac = 0). Section 1: u8 count, then per member (count / 2 of them at most): u8 n +
// n BE16 abilities (id <= 0x7f: +0x9c bit, InitMemberAbilitySlot(m, false), SetJobStatus(m, false)), u8 n + n BE16
// spells (id <= 0xff: +0x5c bit). Then GameClass+0x21524 |= 2 and every member: SetJobStatus(m, false), +0x120 = 0,
// HP / MP = their maximums.
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "game/field_party.h"
#include "game/member_ability.h"

namespace ffd::game::start {

// The GameClass words these functions read besides ability::GameState (the scenario start data
// GameClass::LoadScenarioData leaves, game/scenario_data.h).
struct StartWords {
    int32_t level_cap = 99;     // GameClass+0x1a0c0 (s32)
    uint8_t job_level_cap = 0;  // GameClass+0x1a0c8 (u8)
    int32_t start_member = 0;   // GameClass+0x1a0d4 (InitGameData's SetPartyMember(0, it), party 0 slot 0)
    int32_t party1_member = -1;  // GameClass+0x1a0d8 (party 1 slot 0)
    int32_t party = 0;          // GameClass+0x1a0dc (the party in use)
    int32_t bag = 0;            // GameClass+0x1a0e0 (the bag in use)
};
// The words a new game starts with: what LoadScenarioData (scenario 0: LoadBootData @ 0x3dd2d0, before InitGameData) put there.
template <class Scenario>
StartWords WordsOf(const Scenario &s) {
    StartWords w;
    w.level_cap = s.Word(0x1a0c0);
    w.job_level_cap = static_cast<uint8_t>(s.Word(0x1a0c8));
    w.start_member = s.Word(0x1a0d4);
    w.party1_member = s.Word(0x1a0d8);
    w.party = s.Word(0x1a0dc);
    w.bag = s.Word(0x1a0e0);
    return w;
}

// Milestone 90: the GameClass words InitGameData writes outside ability::GameState, as a byte image of GameClass+0x16000
// ..+0x4c000 (FieldClass is GameClass+0x350d0). The item-bag pointers [GameClass+0x25338] / [+0x25340] hold GameClass
// offsets (the original's addresses minus GameClass).
struct GameWords {
    static constexpr uint32_t kBase = 0x16000, kEnd = 0x4c000, kField = 0x350d0;
    std::vector<uint8_t> b = std::vector<uint8_t>(kEnd - kBase);
    uint8_t *At(uint32_t off) { return b.data() + (off - kBase); }
    const uint8_t *At(uint32_t off) const { return b.data() + (off - kBase); }
    int32_t I32(uint32_t off) const;
    void SetI32(uint32_t off, int32_t v);
    int64_t I64(uint32_t off) const;
    void SetI64(uint32_t off, int64_t v);
};

// InitGameData's outside calls: SoundCtrlClass::SetVolume([GameClass]+0xb0, v) and SetFixScreen(on).
struct NewGameHost {
    std::function<void(int32_t)> set_volume;
    std::function<void(bool)> set_fix_screen;
};

// GameClass::InitGameData @ 0x3dfc50..0x3dffac, the GameWords part (the config block +0x1a130..+0x1a15f and the sound
// volumes, +0x169cc from field_constant.dat +0x11e, the entry bits +0x2172c, flag type 5 +0x1a174, +0x1a170 / +0x1a178,
// the item list sort +0x21420, the three item bags +0x21734 (0x3c00 bytes) and the bag pointers, +0x25348, MENU_FLAGS
// +0x3447c, +0x34730, +0x42ce0, +0x43534, +0x4bbb5, FieldClass +0 / +0xc70..+0xc83). FieldClass::InitFlagAndVariableOfStart
// (0x3dfe54) is the caller's (fieldvar::InitFlagAndVariableOfStart).
void InitGameDataWords(GameWords &gw, const StartWords &w, uint8_t field_constant_11e, const NewGameHost &h);

// The MEMBER_STATUS fields game/field_party.cpp's functions touch, on the roster records themselves (+0x134 row,
// +0x120 condition, +0x118 HP). SetControlMember (the field sprite reload) goes to `control` when set.
class RosterMembers : public party::Members {
public:
    explicit RosterMembers(ability::GameState &g) : g_(g) {}
    int32_t Row(int32_t id) const override { return Word(id, 0x134); }
    void SetRow(int32_t id, int32_t v) override { SetWord(id, 0x134, v); }
    uint32_t Cond(int32_t id) const override { return static_cast<uint32_t>(Word(id, 0x120)); }
    void SetCond(int32_t id, uint32_t v) override { SetWord(id, 0x120, static_cast<int32_t>(v)); }
    int32_t Hp(int32_t id) const override { return Word(id, 0x118); }
    void SetHp(int32_t id, int32_t v) override { SetWord(id, 0x118, v); }
    void SetControlMember(int32_t pos) override {
        if (control) control(pos);
    }
    std::function<void(int32_t)> control;

private:
    int32_t Word(int32_t id, size_t off) const;
    void SetWord(int32_t id, size_t off, int32_t v);
    ability::GameState &g_;
};

// MEMBER_STATUS::Init @ 0x3ad0f0: zero +0x40..+0x114, +0x118..+0x1b7, +0x1d4..+0x223 and +0x4ac..+0x4bb;
// +0x494 = 0xffff, +0x49c = -1.
void MemberInit(ability::MemberImage &m);
// InitGameData's first roster loop (0x3dfd3c..0x3dfdbc): for k < GameClass+0x1a17c, Init, then +0xd8..+0xeb = the
// cap byte. The roster is GameClass+0x1a180 laid out flat (a count above 24 runs past it: the caller keeps it <= 24).
void InitGameDataMembers(ability::GameState &g, uint8_t job_level_cap);
// GameClass::InitGameData's ability::GameState part, in the original's order: the party slots = -1 (0x3dfcc8), the
// fixed stats = 10 (0x3dfd2c), the party-wide learned magic / abilities and jobs = 0 (0x3dfd64), InitGameDataMembers,
// the party in use / money / bag (0x3dfe9c..0x3dfed0), SetPartyMember(0, start member) (0x3dfef0), party 0 / party 1
// slot 0 (0x3dff14 / 0x3dff1c), InitGameDataModels. (The config / sound / flag / FieldClass / item-bag words between
// stay with EventSystem::NewGame.)
void InitGameData(ability::GameState &g, const StartWords &w, party::Members &m);
// InitGameData's last roster loop (0x3dff20..0x3dff8c): +0x494..+0x4c3 of each of the GameClass+0x1a17c members.
void InitGameDataModels(ability::GameState &g);
// GameClass::ReadStartData on the loaded chara_set.dat (`file` may be null: LoadFile failed, nothing but the
// +0x21524 bit and the last loop). `names` stands for the Java side's member name table ([GameClass+0x213e0][k]).
// Returns the original's bool (the file loaded).
bool ReadStartData(ability::GameState &g, const StartWords &w, const uint8_t *file, size_t size,
                   const std::vector<std::string> &names);

// GameClass::AddJp(member, jp) @ 0x3e7024..0x3e708c: when MEMBER_STATUS +0xbc bit 0 is set, +0xc0 = MATH_MAX(0,
// MATH_MIN(0xff, +0xc0 + jp)). Returns true (the original's `mov w0, #1`).
bool AddJp(ability::GameState &g, int32_t member, int32_t jp);

extern bool g_start_canary;  // emu_start's canary: section 1's ability bit lands one byte off

}  // namespace ffd::game::start
