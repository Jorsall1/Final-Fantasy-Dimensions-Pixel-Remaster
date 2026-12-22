// game_main.h -- GameClass's scene machine (Milestone 113): the main function with its wipe, the scene change, the boot logos,
// the title screen and the error screen.
//
// Verified 1:1 against libjniproxy.so under unicorn (tools/parity/emu_title.py, title_cases.cpp):
//   GameClass::MainFunc()                @ 0x3d8218..0x3d8454   GameClass::ChangeMainFunc()     @ 0x3d8458..0x3d8590
//   GameClass::EndScene(int)             @ 0x3d7214..0x3d732c   GameClass::MainDraw(gfx)        @ 0x3d8b78..0x3d8d3c
//   GameClass::draw(gfx, bool)           @ 0x3d8600..0x3d86f4   GameClass::ErrorScene()         @ 0x3db5a0..0x3db678
//   GameClass::SetWipe(int, int, int)    @ 0x3dd0d0..0x3dd110   GameClass::ModeChange (2)       @ 0x3e1b40..0x3e1b68
//   GameClass::BootSceneInit()           @ 0x3dc4cc..0x3dc898   GameClass::BootScene()          @ 0x3da824..0x3daaf0
//   GameClass::BootSceneDraw(gfx)        @ 0x3db7a0..0x3db8f4
//   GameClass::TitleSceneInit()          @ 0x3dc898..0x3dc9c8   GameClass::TitleSceneEnd()      @ 0x3dcb04..0x3dcb8c
//   GameClass::TitleScene()              @ 0x3daaf0..0x3db5a0 (without item 14's branch: see Title)
//   GameClass::SetTitleSceneSelectMode() @ 0x3e098c..0x3e0c04   GameClass::TitleSceneDraw(gfx)  @ 0x3db8f4..0x3dc004
//
// Main modes (GameClass+0x175f8): 0 boot, 1 title, 3 field, 4 battle, 6 error. A wipe (SetWipe) holds the main function: kind[0]
// closes the screen for kWipe[kind] steps, then the mode changes, kind[1] opens it (3: no second half).
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <array>
#include <cstdint>
#include <initializer_list>

namespace ffd::game::gmain {

enum Mode : int32_t { kBoot = 0, kTitle = 1, kField = 3, kBattle = 4, kError = 6 };

// The title's states (GameClass+0x17634).
enum TitleState : int32_t {
    kTitleStart = 0, kTitleTouch = 1, kTitleSlide = 2, kTitleMenu = 3, kTitleQuit = 4, kTitleOpen = 0xa, kTitleLoad = 0xb,
    kTitleBack = 0x64, kTitleFailed = 0x3e9, kTitleBack2 = 0x3eb, kTitleCloud = 0x5dc, kTitleWeb = 0x7d0,
};
// Its menu's items: the ids of the buttons (texts: system messages 375 + id).
enum TitleItem : int32_t { kItemNew = 0, kItemLoad = 1, kItemResume = 2, kItemHelp = 6 };

struct State {
    int32_t half_rate = 0;    // GameClass+0x8 (ver.txt "FF5": the half-size data)
    int32_t language = 0;     // +0xc
    uint8_t ready = 0;        // +0x15 Initialize is done
    int32_t step = 0;         // +0x18 its step
    int32_t soft0 = 0, soft1 = 0;  // +0xa4 / +0xa8
    uint8_t redraw = 0;       // +0x169c8
    int32_t title_ticks = 0;  // +0x169e4
    uint8_t has_widget = 0;   // [+0x169e8]
    uint8_t has_effect = 0;   // [+0x169f0] the logo's effect
    std::array<float, 3> logo{};  // +0x169f8 .. +0x16a00 its offset
    int32_t slide = 0;        // +0x16a04
    int32_t menu_ticks = 0;   // +0x16a08
    int32_t selected = -1;    // +0x16a0c the marked item
    uint8_t has_web = 0;      // [+0x16a10] the web question's widget
    int32_t ticks = 0;        // +0x17540
    int32_t held = 0, trig = 0;  // +0x17544 / +0x17548
    int32_t steps = 0;        // +0x17568
    uint8_t has_sys = 0;      // [+0x17570] the system save's buffer
    int32_t sys_size = 0;     // +0x17578
    uint8_t sys_dirty = 0;    // +0x17580
    uint8_t blank = 0;        // +0x175f0
    int32_t mode = 0, prev_mode = 0, next_mode = 0;  // +0x175f8 .. +0x17600
    uint8_t force = 0;        // +0x17604
    int32_t error_text = 0;   // [+0x17610]: 0 none, 1 "could not initialize"
    uint8_t wipe = 0;         // +0x17618
    int32_t wipe_half = 0, wipe_done = 0;  // +0x1761c / +0x17620
    std::array<int32_t, 2> wipe_kind{};    // +0x17624
    int32_t wipe_tick = 0, wipe_next = 0;  // +0x1762c / +0x17630
    int32_t state = 0, timer = 0;          // +0x17634 / +0x17638 (boot, title)
    int32_t item_index = 0;   // +0x1763c
    int32_t fade = 0;         // +0x17644
    int32_t picked = 0, picked_tick = 0;   // +0x17648 / +0x1764c
    int32_t items = 0;        // +0x17654
    std::array<int32_t, 4> item{};         // +0x1766c
    int32_t chapter_max = 0;  // +0x19fe4
    int32_t start_map = 0;    // +0x1a0ac
    uint8_t menu_on = 0, menu_done = 0;    // +0x34460 / +0x34462
    int32_t story = 0;        // +0x43534 (FieldClass+0xe464)
    uint8_t purchase = 0;     // +0x4d968
    uint8_t dlg = 0, dlg_remain = 0;       // +0x4def0 / +0x4def1
    int32_t dlg_result = 0;   // +0x4df10
    uint8_t save_exec = 0;    // +0x4e0c8
    int32_t party_max = 0;    // [GOT 0x45ca60]
    uint8_t no_suspend = 0;   // the byte [GOT 0x45cae8]
};

enum Fn : int32_t {
    // The main function.
    kDialogExec = 1, kPurchaseExec, kPurchaseEnd, kSaveSceneExec, kMenuFunc, kMenuEnd, kFieldScene, kBattleScene,
    kSE, kSE2, kBGMFadeInit, kEndSaveScene, kFieldSceneEnd, kBattleSceneEnd, kFieldSceneInit, kBattleSceneInit,
    kDisposeImage,          // (slot)
    kTerminate, kSaveSystem,  // GameClass::saveData("save.bin", 0, the system buffer, size): written?
    // The title.
    kReserveBGM,            // (n, b)
    kSoundStop,             // (channel, b)
    kEffectExec,            // MtxEfcCtrl::Exec of the logo's effect
    kEffectSkip,            // its position (+0x34) goes to its length (+0x50) unless it is past it; +0x18 = 1
    kEffectPlay,            // (kind, id) EffectPlay(kind, id, NULL, NULL, 0), +0x18 = 0: was it made?
    kEffectPos,             // (x, y, z: float bits)
    kEffectPlaying,         // +0x34 < +0x50
    kEffectDraw,
    kInitEffectWork, kReleaseEffectWork,
    kTouched, kTapped,      // GetTouchInfo() +4 / +0x10
    kCloudTapped,           // a tap (moved at most 6) inside the cloud button: x 572 .. 640, y 0 .. 68
    kStartCloud, kCloudActive, kWebTo,  // JNI
    kStartSaveScene,        // (mode)
    kLoadSaveInfo,
    kSlotUsed,              // (slot)
    kSaveEnabled,           // IsSaveEnable
    kHelpDialog, kMenuInit,  // SetHelpDialog; (page, b)
    kPurchaseStart,
    kFieldMapStart,         // (map, wipe)
    kInitGameData, kReadStartData,
    kReadPNG, kReadICP,     // (name, slot): 0 cloud.png, 1 left, 2 right, 3 top, 4 bottom, 5 SQUAREENIX, 6 MATRIX / sysimg<n>_0.dat
    kWidgetNew, kWidgetFree,  // (n) the menu (0) / the web question (1)
    kWidgetInit, kWidgetFinal, kWidgetUpdate, kWidgetReset,  // (n)
    kWidgetResult,          // (n, 0: +0x40 / 1: +0x44)
    kWidgetButton,          // (item id, system message, x, y, w, h, colour, w18)
    // Boot.
    kMemoryList,            // (n) setMemoryListType, -1 resetMemoryListType
    kVersion,               // ver.txt: 0 none, 1 "FFL", 2 "FF5", 3 other
    kBlankTexture,          // (slot, w, h) if the slot exists
    kLoadAnime,             // sysanm.dat: its count
    kSetAnime,              // (i): animation i's data; its images' count
    kAnimeImage,            // (i, k): the image of k
    kSetAnimeImage,         // (i, k, texture)
    kLoadMessages, kLoadBootData, kSettingMessageData,
    // Drawing (floats as their bits).
    kClear, kPurchaseDraw, kSaveSceneDraw, kDrawMenu, kFieldDraw, kBattleDraw, kDownloadDraw, kDialogDraw,
    kSprites, kSpritesDraw, kSpritesReset,
    kDrawWipe,              // (kind, tick, length, closing)
    kFill,                  // (rgba, x, y, w, h)
    kGradient,              // (x, y, w, h, 4 x rgba)
    kEllipse,               // (x, y, radius, n, from, to, rgba, rgba, steps)
    kCell, kColor,          // (cell, x, y, anchor, flip, rgba) / (rgba)
    kText, kTextW, kTextGfxW, kFontSize,  // (message, x, y) / (message); the messages below 0: -1 the notice, -2 "could not read"
    kTextBox,               // (message, x, y, anchor, w) DrawStringMultiLine
    kFontEdge,              // (on) MtxFont+0xec
    kCellW,                 // (cell)
    kWidgetDraw,            // (n)
    kWidgetItem,            // (id, 0 exists / 1 x / 2 y)
    kWindow,                // (x, y, w, h, alpha)
    kImage, kImageW, kImageH,  // (texture, x, y, w, h, u, v, uw, vh, flip, alpha) / (texture)
    kErrorFill, kErrorText,  // SpriteClass::BoxFSet(...) / StrBreakSet(text, ...)
};
enum Png : int32_t { kPngCloud, kPngLeft, kPngRight, kPngTop, kPngBottom, kPngSquareEnix, kPngMatrix };
constexpr int32_t kNotice = -1, kReadFailed = -2;

class Host {
public:
    virtual ~Host() = default;
    virtual int32_t Call(Fn fn, std::initializer_list<int32_t> args) = 0;
};

constexpr std::array<int32_t, 4> kWipe{16, 12, 12, 1};  // 0x6fa30: the wipe kinds' steps

void SetWipe(State &s, int32_t next, int32_t close, int32_t open);
void ModeChange(State &s, int32_t next, bool force = false);
// The wipe's step: true when the scene does not run in it.
bool StepWipe(State &s);
void MainFunc(Host &h, State &s);
void ChangeMainFunc(Host &h, State &s);
void EndScene(Host &h, State &s, int32_t mode);
void MainDraw(Host &h, const State &s);
bool Draw(Host &h, const State &s, bool force);
void ErrorScene(Host &h, State &s);

void BootSceneInit(Host &h, State &s);
void BootScene(Host &h, State &s);
void BootSceneDraw(Host &h, const State &s);

void TitleSceneInit(Host &h, State &s);
void TitleSceneEnd(Host &h, State &s);
void TitleScene(Host &h, State &s);
void SetTitleSceneSelectMode(Host &h, State &s);
void TitleSceneDraw(Host &h, State &s);

extern bool g_canary;  // tools/parity: the logo slides one step short

}  // namespace ffd::game::gmain
