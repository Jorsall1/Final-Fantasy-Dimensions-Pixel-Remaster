// field_mode.h -- FieldClass's mode machine (Milestone 81): the mode words FieldClass+0xc18..+0xc64, the per-tick
// dispatch (SceneMain), the mode change (UpdateMode, the Init* hooks, InitInit), the map load mode (ModeInit), the main
// mode (ModeMain, IsRootEventWait), the menu pause (ModeMenuPause), the soft keys (UpdateSoftkey, IsMenuChangeVisible,
// IsSaveMenuVisible) and the script buttons (SyncScriptButton).
//
// Verified 1:1 against libjniproxy.so under unicorn (tools/parity/emu_mode.py, tools/parity/mode_cases.cpp):
//   FieldClass::SceneMain()                       @ 0x3b01f8..0x3b0324
//   FieldClass::GetMode()                         @ 0x3b2828..0x3b2830
//   FieldClass::GetPrevMode()                     @ 0x3b2830..0x3b2838
//   FieldClass::GetMainMode()                     @ 0x3b2838..0x3b2844
//   FieldClass::GetSubMode()                      @ 0x3b2844..0x3b284c
//   FieldClass::GetSubMode(int)                   @ 0x3b284c..0x3b2854
//   FieldClass::IsUpdateNextMainMode()            @ 0x3b2868..0x3b2884
//   FieldClass::IsUpdateMainMode(int, int)        @ 0x3b2884..0x3b2898
//   FieldClass::IsUpdateNextSceneChange()         @ 0x3b2898..0x3b28dc
//   FieldClass::UpdateMode()                      @ 0x3b28dc..0x3b29fc (InitMain / InitMenuPause / InitBattlePause
//                                                    inlined)
//   FieldClass::InitInit()                        @ 0x3b29fc..0x3b2bc0
//   FieldClass::InitMain()                        @ 0x3b2bc0..0x3b2bc4
//   FieldClass::InitMenuPause()                   @ 0x3b2bc4..0x3b2bf0
//   FieldClass::InitBattlePause()                 @ 0x3b2bf0..0x3b2bfc
//   FieldClass::InitConnectPause()                @ 0x3b2bfc..0x3b2c00
//   FieldClass::InitScenePause()                  @ 0x3b2c00..0x3b2c04
//   FieldClass::InitEnd()                         @ 0x3b2c04..0x3b2c08
//   FieldClass::UpdateSoftkey()                   @ 0x3b2c08..0x3b2d00
//   FieldClass::IsUpdateSoftkeyOfModeMain()       @ 0x3b2d00..0x3b2d10
//   FieldClass::ModeInit()                        @ 0x3b2d10..0x3b2fd4 (AddTrigger(31 "resume") inlined)
//   FieldClass::ModeMain()                        @ 0x3b2fd4..0x3b3170 (SetNextMode inlined twice)
//   FieldClass::ModeMenuPause()                   @ 0x3b3170..0x3b34cc (AddTrigger(32 "menu_pause_end") inlined)
//   FieldClass::IsSaveMenuVisible()               @ 0x3d0624..0x3d0688
//   FieldClass::IsMenuChangeVisible()             @ 0x3d06ac..0x3d0788 (CheckSyncEventActive's loop inlined)
//   FieldClass::IsRootEventWait(int)              @ 0x3d2218..0x3d2258
//   FieldClass::SyncScriptButton()                @ 0x3d63e0..0x3d652c (the same loop inlined)
//
// Mode words (FieldClass+): 0xc18 the mode (high half the main mode: 1 init, 2 main, 3 menu pause, 4 battle pause, 5
// connect pause, 6 scene pause, 0x10 end), 0xc1c the previous mode, 0xc20 the next mode (a request while it differs),
// 0xc24 ticks in the mode, 0xc28 / 0xc2c the mode's / next mode's param (ModeMain's root event index), 0xc30 ticks
// since the map's init, 0xc34 ModeMain ticks (the soft keys show from 1), 0xc38 / 0xc3c the menu pause phase (0 fade
// out, 1 run the menu, 2 fade in) and its tick counter (7 ticks per fade), 0xc40 / 0xc44 / 0xc48 the system menu
// button's fade (on, ticks, length 7), 0xc4c, 0xc50..0xc60 LoadMap's map / layer / x / y / dir, 0xc64 its keep (1).
// SceneMain runs UpdateMode when a request is pending, then the main mode's Mode* function, the mini map toggle
// (+0xaf0 / +0xaf4) and the counters. The menu pause (from MovePlayer's 0x30000 / 0x30005 requests) fades out for 7
// ticks, opens the menu page s_MenuIDs[sub] (MenuClass::MenuInit, the field stops while GameClass runs the menu) or
// the save scene, goes to 0x31000 menu_pause_end (SetFlag(0, field_constant +0x24), trigger 32, SetControlMember),
// fades in for 7 ticks and returns to main_main.
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <array>
#include <cstdint>
#include <initializer_list>
#include <vector>

#include "game/field_chara.h"
#include "game/field_eventvm.h"
#include "game/field_trigger.h"

namespace ffd::game::fieldmode {

// A script button's MenuWidget words (FieldClass+0xfc30 + 8 i): +0xc / +0xd (visible / enabled), +0x74, +0xb0.
struct Button {
    uint8_t c = 0;
    uint8_t d = 0;
    int32_t w74 = 0;
    int32_t wb0 = 0;
};

constexpr int32_t kF8acWords = (0xfa28 - 0xf8ac) / 4;

struct State {
    int32_t c1c = 0;  // +0xc1c the previous mode
    int32_t c24 = 0;  // +0xc24
    int32_t c30 = 0;  // +0xc30
    int32_t c34 = 0;  // +0xc34
    int32_t c38 = 0;  // +0xc38 the menu pause phase
    int32_t c3c = 0;  // +0xc3c its tick counter
    uint8_t c40 = 0;  // +0xc40
    int32_t c44 = 0;  // +0xc44
    int32_t c48 = 0;  // +0xc48
    int32_t c4c = 0;  // +0xc4c
    std::array<int32_t, 5> c50{};  // +0xc50..+0xc60 LoadMap's map, layer, x, y, dir
    int32_t c64 = 0;  // +0xc64 LoadMap's keep (== 1)
    int32_t af0 = 0;  // +0xaf0 the mini map shown
    int32_t af4 = 0;  // +0xaf4 the mini map requested
    // InitInit's words.
    std::array<int32_t, 16> w340{};      // +0x340..+0x380
    uint8_t b5b0 = 0;                    // +0x5b0
    std::array<int32_t, 16> wb24{};      // +0xb24 + 0x10 i (the first word of each)
    std::array<int32_t, kF8acWords> f8ac{};  // +0xf8ac..+0xfa28
    int32_t fba8 = 0;  // +0xfba8 (InitBattlePause clears both words)
    int32_t fbac = 0;
    uint8_t fc22 = 0;  // +0xfc22 ([+0xfbd8] + 0x4a)
    int32_t dc14 = 0;  // +0xdc14
    bool menu_widget = false;  // [FieldClass+0xfbd8] != NULL (the system menu buttons)
    uint8_t touch14 = 0;       // GetTouchInfo() +0x14
    // The script buttons (SyncScriptButton).
    std::array<bool, 8> btn_present{};  // [FieldClass+0xfc30 + 8 i] != NULL
    std::array<Button, 8> btn{};
    std::array<int32_t, 8> btn_id{};    // +0xfc70 + 4 i (< 0: unused)
    std::array<uint8_t, 8> btn_sync{};  // +0xfc98 + i (copy the source's look)
    Button src;                          // [FieldClass+0xfbe8]
    // Milestone 82 (game/field_tick.cpp): MoveMainProcess / the system menu buttons / ModeBattlePause.
    Button btn_f0;                       // [FieldClass+0xfbf0] (the second system menu button)
    int32_t widget_item = 0;             // [[FieldClass+0xfbd8]] the active item: 0 none, 1 [+0xfbe8], 2 [+0xfbf0],
                                         // 3 the slide pad [+0xfbe0], 4 another item
    int32_t widget40 = 0;                // [+0xfbd8] +0x40 (1: an item was picked)
    int32_t widget44 = 0;                // [+0xfbd8] +0x44 (the picked item's id; bit 16: a script button id)
    uint8_t touch10 = 0;                 // GetTouchInfo() +0x10
    std::array<uint32_t, 2> pad_ac{};    // the slide pad's +0xac vector2 (float bits)
    uint8_t fbf8 = 0;                    // +0xfbf8 (no touch went to the field this tick)
    int32_t fc10 = 0;                    // +0xfc10 (ticks until the buttons show)
    std::array<uint32_t, 3> fc14{};      // +0xfc14..+0xfc1c (float bits: the 2D view's centre, 0)
    uint8_t fc23 = 0;                    // +0xfc23 (the suspend data was saved)
    std::array<uint8_t, 8> btn_push{};   // +0xfc90 + i (the script button may be pushed)
    uint8_t b5b1 = 0;                    // +0x5b1 (the map name wait)
    std::array<uint32_t, 3> fdim{};      // FieldClass+0xc / +0x10 / +0x14 (float bits: screen w, h, the 2D depth)
    std::array<uint32_t, 3> dbb8{};      // +0xdbb8..+0xdbc0 (float bits)
    std::array<uint32_t, 16> dbd0{};     // +0xdbd0..+0xdc0f (the transposed matrix, float bits)
    int32_t view_chara = 0;              // +0x9d78 (the chara the oblique view follows)
    uint32_t app2c = 0;                  // App+0x2c (the held keys the touch UI adds)
    uint32_t app30 = 0;                  // App+0x30 (the pushed keys the touch UI adds)
    int32_t chapter = 0;                 // GameClass+0x19fe0
    uint8_t no_suspend = 0;              // the byte [GOT 0x45cae8] (suspend saving off)
    // ModeBattlePause: +0xfb8c the encounter effect kind, +0xfb90 / +0xfb94 its tick / length, the effect
    // [+0xfba8] (fba8 / fbac != 0) with its +0x18 / +0x19 bytes, +0x50 length, +0x128 event ctrl and the effect
    // manager list (links as node ids: 0 NULL, 1 the effect, 2 / 3 two other nodes, 4 the manager's own).
    int32_t fb8c = 0;
    int32_t fb90 = 0;
    int32_t fb94 = 0;
    uint8_t eff18 = 0;
    uint8_t eff19 = 0;
    int32_t eff50 = 0;
    uint8_t eff128 = 0;                  // +0x128 set (to the stack MtxEfcEventCtrl)
    std::array<std::array<int32_t, 2>, 4> node{};  // nodes 1..3 (index 0 unused): +8, +0x10
    std::array<int32_t, 3> mgr{};        // GetEfcManager() +0, +8, +0x10
    uint8_t g169c8 = 0;                  // GameClass+0x169c8
    int32_t g17608 = 0;                  // GameClass+0x17608
    // FieldSceneInit: FieldClass+0x40..+0x60, the slide pad's +8 word / +0xa0 byte.
    std::array<int32_t, 9> f40{};
    int32_t pad08 = 0;
    uint8_t pad_a0 = 0;
    // Milestone 107 (game/field_pause.cpp).
    int32_t connect = 0;                 // +0xfbb0 the connect dialog's step
    int32_t connect_next = 0;            // +0xfbb4
    int32_t fca8 = 0;                    // +0xfca8 ticks SOUND_WAIT has waited
};

// GameClass::LoadStoryGameData's view: GameClass+0x19fe0 (the scenario) / +0x19fe8, the scenario -> group table
// [GameClass+0x1a050] (unchecked) and FieldClass+0xe470 / +0xe474.
struct Story {
    int32_t chapter = 0;
    int32_t g19fe8 = 0;
    const int32_t *groups = nullptr;
    int32_t e470 = 0;
    int32_t e474 = 0;
};

// The outside calls (the numbers are emu_mode.py's log kinds).
enum Fn : int32_t {
    kSetVariable = 2,            // FieldClass::SetVariable(type, index, value)
    kSetFlag = 3,                // FieldClass::SetFlag(type, index, on)
    kOfSelect = 4,               // FieldClass::InitFlagAndVariableOfSelect
    kOfLoad = 5,
    kOfContinue = 6,
    kOfReload = 7,
    kReleaseProcess = 8,
    kDisposeImage = 9,           // PaletteCtrlClass::DisposeImage(GameClass+0x180, id)
    kGetColor = 10,              // GameClass::GetColor(r, g, b, a)
    kInitMiniMap = 12,
    kInitFar = 13,
    kInitBGLayerAnime = 14,
    kInitScrollInfo = 15,
    kInitScreenFilter = 16,
    kInitSelectInfo = 17,
    kInitSentence = 18,
    kInitSentenceInfo = 19,
    kInitEffect = 20,
    kInitShakeInfo = 21,
    kLoadShadow = 22,
    kModeCheck = 23,             // GameClass::ModeCheck(m)
    kIsSelectReturnEnabled = 24,
    kReserveSoft = 25,           // GameClass::ReserveSoft(left, right)
    kIsSaveEnabled = 26,
    kIsMovePlayerActive = 27,
    kReleaseScriptButton = 28,
    kReleaseMemoryList = 29,     // App::releaseMemoryList(4)
    kSetMemoryListType = 30,     // App::setMemoryListType(4)
    kResetMemoryListType = 31,
    kLoadMap = 32,               // FieldClass::LoadMap(map, layer, x, y, dir, keep)
    kInitFadeInfo = 33,
    kResetActiveItem = 35,       // MenuWidget::ResetActiveItem([FieldClass+0xfbd8])
    kResetSelectState = 36,
    kBgmFadeInit = 37,           // SoundCtrlClass::BGMFadeInit
    kResetSystemMenuButtonState = 38,
    kMoveMainProcess = 39,
    kMovePlayer = 40,
    kMoveMessageSelect = 41,
    kMenuInit = 42,              // MenuClass::MenuInit(GameClass+0x34460, id, true)
    kMenuFunc = 43,
    kStartSaveScene = 44,        // GameClass::StartSaveScene(n)
    kGetControlMemberPos = 45,
    kSetControlMember = 46,
    kSetNextMode = 47,           // FieldClass::SetNextMode(int)
    kModeBattlePause = 48,
    kModeScenePause = 49,
    kModeEnd = 50,
    kModeConnectPause = 51,
    kLoadMiniMap = 52,
    kReleaseMiniMap = 53,
    kInitInit = 54,              // UpdateMode's InitInit (not logged: the harness host runs fieldmode::InitInit)
    // Milestone 82 (emu_tick.py's log kinds).
    kCheckRangeEvent = 55,
    kMoveEvent = 56,
    kMoveChara = 57,
    kMoveMessage = 58,
    kMoveSentence = 59,
    kKeyTrigger = 60,            // GameClass::KeyTrigger(k)
    kIsPlayerMoveEnd = 61,
    kGetReferenceVariable = 62,  // (type, index, n)
    kMoveShake = 63,
    kMoveTimer = 64,
    kMoveScroll = 65,
    kMoveFar = 66,
    kMoveBGLayerAnime = 67,
    kPushMatrix = 68,
    kSet3DMode = 69,
    kSetMatrixMode = 70,         // (mode)
    kLoadIdentity = 71,
    kOrtho = 72,                 // (6 float bits)
    kCalcTransposeMatrix = 73,   // returns the first word; Next() the other 15
    kPopMatrix = 74,
    kMoveFade = 75,
    kMoveEffect = 76,
    kPaletteExec = 77,
    kMoveOblique = 78,
    kMoveMapZoom = 79,
    kMoveMiniMap = 80,
    kWidgetUpdate = 81,          // MenuWidget::Update([+0xfbd8])
    kCheckSyncEventActive = 82,
    kIsMenuChangeEnabled = 83,
    kSaveSuspendData = 84,
    kIsSaveMenuEnabled = 85,
    kGetPosition = 86,           // MtxTouchPanel::GetPosition(0): x (Next(): y), float bits
    kGetPadSize = 87,            // float bits
    kLength = 88,                // vector2::Length (x, y float bits) -> float bits
    kSetActiveItem = 89,         // MenuWidget::SetActiveItem([+0xfbe0])
    kCalcDir = 90,               // JobsMenuSlidePad::CalcDir: the dir (Next(): the strength, float bits)
    kIsIPad = 91,
    kCalcSubDir = 92,
    kKeyState = 93,              // GameClass::KeyState(k)
    kEffectPlay = 94,            // BattleClass::EffectPlay(6, id, NULL, NULL, -1): bit 0 = an effect
    kGetVariable = 95,           // FieldClass::GetVariable(type, index)
    kReserveSE2 = 96,            // SoundCtrlClass::ReserveSE2(n)
    kEfcEventInit = 97,          // MtxEfcEventCtrl::Initialize (the stack one)
    kEfcExec = 98,               // MtxEfcCtrl::Exec
    kGetEfcManager = 99,
    kEfcFinalize = 100,
    kEfcInitialize = 101,
    kSetWipe = 102,              // GameClass::SetWipe(a, b, c)
    kSetMapChange = 103,         // (not logged in emu_tick: SetMapChange runs for real)
    kModeChange = 104,           // GameClass::ModeChange(n)
    kNew = 105,                  // operator new(n) (FieldSceneInit)
    kWidgetCtor = 106,           // MenuWidget::MenuWidget
    kWidgetInitialize = 107,     // MenuWidget::Initialize
    kSlidePadCtor = 108,         // JobsMenuSlidePad(x, y, w, h)
    kAddItem = 109,              // MenuWidget::AddItem(item id: 1 the pad, 2 [+0xfbf0], 3 [+0xfbe8])
    kGetSystemMessage = 110,     // GameClass::GetSystemMessage(id)
    kGetStringWidth = 111,       // MtxGraphics3D::GetStringWidth(the message id)
    kButtonCtor = 112,           // JobsMenuButton(a, b, c, msg id, x, y, w, h)
    kMalloc = 113,               // _MALLOC(n)
    kPrimitiveInit = 114,        // MtxPrimitive::Init(slot, 4, 1, 0xccc)
    kLoadFile = 115,             // MtxFileManager::LoadFile("mpkh%d.dat" chapter): bit 0 = loaded
    kInitMapDataInfo = 116,
    kBytearrayFree = 117,
    kBufferInit = 118,           // BufferControl::Init(GameClass+0x7c008)
    kReadStoryMessageData = 119,
    kSetFlagGroup = 120,         // FieldClass::SetFlag(1, 0, false) with the group word +0xe474 (logged)
    // Milestone 107 (game/field_pause.cpp).
    kMoveConnectCertify = 121,
    kIsPlayBGM = 122,            // SoundCtrlClass::IsPlayBGM
    kIsMessageActive = 123,
};

class Host {
public:
    virtual ~Host() = default;
    virtual int32_t Call(Fn f, std::initializer_list<int32_t> args) = 0;
    // The next value of the last call (GetPosition's y, CalcDir's strength, the matrix words); not logged.
    virtual int32_t Next() { return 0; }
    // GameClass::_sprintf(fmt, ...): the %d and %s arguments in order.
    virtual void Sprintf(const char *fmt, std::initializer_list<int32_t> ints,
                         std::initializer_list<const char *> strs) = 0;
};

// Everything the mode functions read and write.
struct Field {
    State &m;
    fieldchr::State &s;            // the mode words +0xc18 / +0xc20 / +0xc28 / +0xc2c (s.ctl), the charas, the image
                                   // infos, the player, field_constant, the pad / touch bytes, +0xdc31 / +0xdc36
    fieldtrig::State &trig;        // FieldClass+0xf2cc
    const fieldev::State &ev;      // FieldClass+0xf3d8.. (the event stacks)
    uint32_t menu_flags = 0;       // GameClass+0x3447c
};

int32_t GetMode(const Field &f);
int32_t GetPrevMode(const Field &f);
int32_t GetMainMode(const Field &f);
int32_t GetSubMode(const Field &f);
int32_t GetSubMode(int32_t mode);
bool IsUpdateNextMainMode(const Field &f);
bool IsUpdateMainMode(int32_t a, int32_t b);
bool IsUpdateNextSceneChange(const Field &f);
void UpdateMode(Host &h, Field &f);
void InitInit(Host &h, Field &f);
void InitMain(Field &f);
void InitMenuPause(Host &h, Field &f);
void InitBattlePause(Field &f);
void InitConnectPause(Field &f);
void InitScenePause(Field &f);
void InitEnd(Field &f);
void UpdateSoftkey(Host &h, Field &f);
bool IsUpdateSoftkeyOfModeMain(const Field &f);
void ModeInit(Host &h, Field &f);
void ModeMain(Host &h, Field &f);
void ModeMenuPause(Host &h, Field &f);
bool IsRootEventWait(const Field &f, int32_t i);
bool IsSaveMenuVisible(Host &h, const Field &f);
bool IsMenuChangeVisible(Host &h, const Field &f);
void SyncScriptButton(Host &h, Field &f);
void SceneMain(Host &h, Field &f);
void FieldScene(Host &h, Field &f);  // 0x3b01f4: a jump to SceneMain

// Milestone 82 (game/field_tick.cpp, tools/parity/emu_tick.py).
void MoveMainProcess(Host &h, Field &f);
void ResetSystemMenuState(Host &h, Field &f);
void ResetSystemMenuButtonState(Host &h, Field &f, int32_t a, int32_t b);
bool IsScriptButtonSelectPushEnable(const Field &f);
void ModeBattlePause(Host &h, Field &f);
void SetMapChange(Host &h, Field &f, int32_t type, int32_t map, int32_t layer, int32_t x, int32_t y, int32_t dir,
                  int32_t keep, int32_t wipe);
void FieldSceneInit(Host &h, Field &f);
bool LoadStoryGameData(Host &h, Story &g);
// Milestone 107 (game/field_pause.cpp, tools/parity/emu_scene.py):
//   FieldClass::ModeConnectPause()    @ 0x3b3adc..0x3b3d50   FieldClass::ModeScenePause()      @ 0x3b3d50..0x3b3fec
//   FieldClass::ModeEnd()             @ 0x3b3fec..0x3b40f0   FieldClass::MoveConnect()         @ 0x3b5d24..0x3b5db8
//   FieldClass::ConnectResultToMode() @ 0x3b5db8..0x3b5dd4   FieldClass::MoveScenePause()      @ 0x3b5ef0..0x3b5f7c
//   FieldClass::IsSoundPlay()         @ 0x3b5f7c..0x3b5f94
void ModeConnectPause(Host &h, Field &f);
void ModeScenePause(Host &h, Field &f);
void ModeEnd(Host &h, Field &f);
bool MoveConnect(Host &h, Field &f);
int32_t ConnectResultToMode(const Field &f);
bool MoveScenePause(Host &h, Field &f);
bool IsSoundPlay(Host &h);
// The emu_tick canary: MoveMainProcess's button fade-in step is 0x1f instead of 0x20.
extern bool g_tick_canary;

// The canary (tools/parity): ModeMenuPause's fades end at 6 ticks instead of 7.
extern bool g_canary;

}  // namespace ffd::game::fieldmode
