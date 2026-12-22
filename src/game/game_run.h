// game_run.h -- GameClass::run and the boot data (Milestone 114): the step loop with the keys' repeat and the play time's clock,
// the order boot_data.dat and the system files are read in, the records' names, the members' looks.
//
// Verified 1:1 against libjniproxy.so under unicorn (tools/parity/emu_run.py, run_cases.cpp):
//   GameClass::run(MtxGraphics3D*)        @ 0x3d7830..0x3d7cfc   GameClass::init()             @ 0x3d6818..0x3d6b3c
//   GameClass::LoadBootData(bool)         @ 0x3dd110..0x3dd598   GameClass::SettingMessageData() @ 0x3dd5bc..0x3dd7d0
//   GameClass::LoadMonsterData(char*)     @ 0x3df604..0x3df9d4 (game/member_ability.h)
//   GameClass::ReadPlayerJobModel(...)    @ 0x3f3724..0x3f3918   GameClass::LoadCharaImage     @ 0x3f3544..0x3f3644
//   GameClass::CalcPlayerJobModelPattern  @ 0x3f013c..0x3f0218   FieldClass::GetCharaData (2)  @ 0x3cc784..0x3ccb04
//   FieldClass::LoadShadow()             @ 0x3b4124..0x3b4234
//   GameClass: LearnJob 0x3e0f14, ForgetJob 0x3ea880, ForgetMagicGlobal 0x3ea974, ModeCheck 0x3e1b68, CheckMemory 0x3e3af8
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <array>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

#include "game/game_main.h"

namespace ffd::game::gmain {

// The words of run beside the scene machine's (State: ready, redraw, ticks, held, trig, has_sys, sys_size, sys_dirty, blank,
// mode). The pad's words are the App object's (GameClass+0).
struct Run {
    int32_t pad_held = 0, pad_trig = 0;  // App +0x24 / +0x28
    int32_t new_held = 0, new_trig = 0;  // App +0x2c / +0x30: what came in since the last step
    int32_t count = 1;                   // GameClass+0x1c: the next step's runs of the main function
    int32_t pace = 30, due = 30;         // +0x20 what a call adds, +0x24 what is due: a step takes 30
    int64_t last_ms = 0;                 // +0x17538
    int32_t repeat = 0;                  // +0x1754c the pressed keys, or the held ones again
    int32_t repeat_key = 0, repeat_wait = 0;  // +0x17550 / +0x17554
    int32_t second = 0, last_second = 0, second_steps = 0, fps = 0;  // +0x1755c / +0x17560 / +0x17564 / +0x175bc
    uint8_t fast = 0;                    // +0x17588: every call runs a step
    int32_t textures = 0;                // +0x175f4: the textures made again after a pause
    int64_t play_ms = 0;                 // +0x1a130
};
constexpr int32_t kStepDue = 30, kRepeatSteps = 4;
constexpr int64_t kPlayMax = 3599940000;  // 999 h 59 min

enum RunFn : int32_t {
    kRunTouchClear = 1, kRunRecreate,  // MtxTouchPanel::Clear; (from) MtxTextureManager::ReCreate: how far it came
    kRunTextureCount,       // the manager's size
    kRunHasFont, kRunTextureOn, kRunFontResume, kRunInitFont, kRunPurchaseResume, kRunSoundResume, kRunBattleResume,
    kRunInitialize, kRunRecreateCheck,
    kRunFontTexture,        // 0 none, 1 alive, 2 lost (glIsTexture)
    kRunCheckFont, kRunTouchUpdate, kRunMainFunc, kRunPaletteSync, kRunChangeMainFunc,
    kRunFontSync, kRunSoundSync,
    kRunSaveSystem,         // (size): written?
};
class RunHost {
public:
    virtual ~RunHost() = default;
    virtual int32_t Call(RunFn fn, std::initializer_list<int32_t> args) = 0;
    virtual int64_t Now() = 0;  // GetCurrentTimeMillis
};
bool RunStep(RunHost &h, State &s, Run &r);

// GameClass::init: each member's roster number (+0x30), the start values, the pools it makes.
struct InitHost {
    virtual ~InitHost() = default;
    enum Pool : int32_t { kTextures, kAnimes, kObjects, kEffects, kParticles, kSprites };
    virtual void Create(Pool pool, int32_t count) = 0;
    virtual void MemberNo(int32_t member, int32_t no) = 0;
};
struct InitWords {
    int32_t width = 0;                        // +0x17584
    int32_t dialog = -1;                      // +0x4deb0
    uint8_t b1a160 = 1, b1a1b0 = 1;           // +0x1a160 (and member 0's own number)
    std::array<int32_t, 24> party{};          // +0x21428: -1
    int32_t count = 0;                        // +0x1c
    uint8_t b17520 = 1, ba0 = 1, b175f0 = 1;  // +0x17520 / +0xa0 / +0x175f0
    int32_t i17568 = 1, i175f4 = 1;
};
void Init(InitHost &h, InitWords &w);

// ---- The boot data.
enum BootFile : int32_t { kFileBoot, kFileLayout, kFileFieldConstant, kFileFieldAnime, kFileFieldEffAnime, kFileFieldEffect, kFileBattleAnime, kFileBattleEffect };
extern const std::array<const char *, 8> kBootFiles;
extern const std::array<const char *, 3> kBootPacks;  // the packs the buffer controls keep the names of
enum BootFn : int32_t {
    kBootMemoryRelease = 1, kBootMemoryList,  // (2) / (n, -1 back)
    kBootSound,             // SoundCtrlClass::ReadResourceSound
    kBootLoad,              // (file): read?
    kBootLevels,            // boot_data.dat's section 8 (the level table), also given to the Java side
    kBootTable,             // (n): 0 items, 1 magic, 2 jobs, 3 commands, 4 passives, 5 fusions, 6 scenarios, 7 monsters
    kBootSection,           // (n): section 10, 12 or 14 copied: made?
    kBootPurchase, kBootPurchaseSet,  // PurchaseScene::LoadItemData / SetItemData
    kBootStory,             // LoadStoryGameData
    kBootInitGame, kBootStart,  // InitGameData / ReadStartData
    kBootField, kBootFieldDispose,  // FieldSceneBoot / FieldImageDispose
    kBootPack,              // (n) BufferControl::Set(kBootPacks[n])
};
struct BootWords {
    uint8_t loaded = 0;                        // +0x19fd8
    int32_t scenario = 0;                      // +0x19fe0
    int32_t story = 0;                         // +0x43534
    std::array<int32_t, 4> rate{};             // +0x169d0: 1, then the EXP / gil / AP percentages
};
class BootHost {
public:
    virtual ~BootHost() = default;
    virtual int32_t Call(BootFn fn, std::initializer_list<int32_t> args) = 0;
};
bool LoadBootData(BootHost &h, BootWords &w, bool again);

// Which text each record's name and description point at (texts of the tables LoadMessageData reads).
enum NameOf : int32_t { kOfItem, kOfMagic, kOfJob, kOfCommand, kOfPassive, kOfMonster, kOfScenario, kOfPurchase };
struct NameCounts {
    int32_t magic = 0, jobs = 0, commands = 0, passives = 0, monsters = 0, scenarios = 0, purchases = 0;
};
class NameHost {
public:
    virtual ~NameHost() = default;
    virtual void Set(NameOf of, int32_t record, int32_t field, int32_t text) = 0;  // the `text`th string of the table
    virtual void LoadHelp() = 0;
};
void SettingMessageData(NameHost &h, const NameCounts &n);

// ---- The members' looks. `m` is a MEMBER_STATUS, `jobs` the job records (0x98 bytes each).
struct Look {
    int32_t pattern = 0;   // the animation of chara_anm.dat (9: the dead / away look)
    int32_t image = 0;     // fldchr<image>
    int32_t palette = 0;
    int32_t Key() const { return static_cast<int32_t>(static_cast<uint32_t>(image) | static_cast<uint32_t>(pattern) << 24 | static_cast<uint32_t>(palette) << 16); }
};
enum LookFlag : int32_t { kLookFrog = 0x20, kLookMini = 0x10, kLookField = 0x80 };
Look CalcPlayerJobModelPattern(const uint8_t *m, const uint8_t *jobs, bool walk, bool job, int32_t flags, bool fallen);
class LookHost {
public:
    virtual ~LookHost() = default;
    virtual void ResetPalette(int32_t slot) = 0;
    virtual void DisposeImage(int32_t slot) = 0;
    virtual bool LoadCharaImage(int32_t slot, int32_t image, int32_t palette, bool second) = 0;  // (the slot has a texture then)
    virtual bool SetAnime(int32_t pattern) = 0;  // chara_anm.dat's block, if it has the pattern
    virtual void SetSize() = 0;                  // the animator's scale
    virtual void SetImage(int32_t slot) = 0;
};
// The look of `m` in the picture slot, read again only when it is not `now`; its key.
int32_t ReadPlayerJobModel(LookHost &h, const uint8_t *m, const uint8_t *jobs, int32_t slot, int32_t now, bool walk, bool job, int32_t flags,
                           bool fallen);
// The file of a chara's picture: fldchr<image>_<palette>.dat, without it palette 0's; `second`: the _1 sheet.
class FileHost {
public:
    virtual ~FileHost() = default;
    virtual bool Exists(const std::string &name) = 0;
};
std::string CharaImageFile(FileHost &h, int32_t image, int32_t palette, bool second);

// FieldClass::GetCharaData: a member's word by its number (0..34). `bad`: -1, else the message (0 no such member, 1 no such word).
int32_t GetCharaData(const uint8_t *m, int32_t member, int32_t kind, int32_t index, int32_t member_no, int32_t *bad);

// FieldClass::LoadShadow: the pictures of the charas' shadows and of the far one (field_constant +7 / +8, animation record +9), and
// the 65 animators that show them (64: the far one).
class ShadowHost {
public:
    virtual ~ShadowHost() = default;
    virtual int32_t LoadResourceImage(int32_t image, int32_t palette) = 0;
    virtual void Animator(int32_t i, int32_t record, int32_t texture, int32_t anime) = 0;
};
void LoadShadow(ShadowHost &h, const uint8_t *field_constant);

// ---- Small state functions.
void LearnJob(uint8_t *jobs, int32_t job);
void ForgetJob(uint8_t *jobs, int32_t job);
void ForgetMagicGlobal(uint8_t *magic, int32_t bag, int32_t id);  // 32 bytes a bag
bool ModeCheck(const State &s, int32_t mode);
bool CheckMemory(const int32_t *memory, int32_t k);

extern bool g_run_canary;  // tools/parity: the play time also counts on the title

}  // namespace ffd::game::gmain
