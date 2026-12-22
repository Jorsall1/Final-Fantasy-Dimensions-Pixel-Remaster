// field_mapload.h -- FieldClass's setup, map load and release functions (Milestone 109).
//
// Verified 1:1 against libjniproxy.so under unicorn (tools/parity/emu_mapload.py):
//   FieldClass::LoadMap(int, int, int, int, int, bool) @ 0x3b1bd4..0x3b2408
//   FieldClass::InitEventData(int, bool)               @ 0x3bbc84..0x3bbd38
//   FieldClass::ReloadEventData(char*)                 @ 0x3bc144..0x3bc1d0
//   FieldClass::Initialize()                           @ 0x3aeae4..0x3aee74
//   FieldClass::InitMapInfo()                          @ 0x3af3e8..0x3af458
//   FieldClass::Init3DData()                           @ 0x3af458..0x3af514
//   FieldClass::InitCharaAnime() / InitShadow()        @ 0x3af514..0x3af570 / 0x3aef54..0x3aefbc
//   FieldClass::ReleaseProcess()                       @ 0x3b0608..0x3b0708
//   FieldClass::ReleaseMap()                           @ 0x3b08d0..0x3b0a24
//   FieldClass::ReleaseEvent() / ReleaseCommonEvent()  @ 0x3d1640..0x3d1768 / 0x3b0824..0x3b08d0
//   FieldClass::ReleaseOfInit()                        @ 0x3b0af0..0x3b0bac
//   FieldClass::FieldSceneEnd() / ReleaseOfEnd()       @ 0x3afbc8..0x3afc68 / 0x3afc68..0x3afd10
//
// The words are FieldClass's (F+) or GameClass's (G+). Memory blocks are the host's: the functions here say which
// tables exist (Tables) and in which order the owners are asked.
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <array>
#include <cstdint>
#include <initializer_list>
#include <vector>

namespace ffd::game::fieldmap {

// One event's tables: [F+0xf3e0] its 0x3f bytes, [F+0xf3f0] its lines, [F+0xf3e8] the line count. `common` >= 0: the
// entries are the common event's ([F+0xf408] / +0xf410 / +0xf400); -1: the map's own.
struct Event {
    int32_t common = -1;
    std::array<int32_t, 3> wait{-1, -1, -1};   // [F+0xf3d0][i]
    std::array<int32_t, 70> stack{};           // [F+0xf418][i]: 10 stack entries of 7 words
    int32_t count = -1;                        // [F+0xf420][i]
};

// Which memory blocks exist (the original's non-NULL pointers), as ReleaseMap / ReleaseEvent / ReleaseMessage see them.
enum Block : int32_t {
    kLayerCells = 0,   // [F+0xdc40][i] +0x10 / +0x18 / +0x20 (i * 3 + which)
    kLayers,           // [F+0xdc40]
    kChipTable,        // [F+0xdaf0][i]
    kChipTables,       // [F+0xdaf0]
    kMapHeader,        // [F+0xac8]
    kMessageLine,      // [F+0x370][i]
    kMessageLines,     // [F+0x370]
    kMessageName,      // [F+0x378]
    kEventStack,       // [F+0xf418][i]
    kEventStacks,      // [F+0xf418]
    kEventCounts,      // [F+0xf420]
    kEventWaits,       // [F+0xf3d0]
    kEventLines,       // [F+0xf3f0][i]
    kEventLineLists,   // [F+0xf3f0]
    kEventLineCounts,  // [F+0xf3e8]
    kEventHeaders,     // [F+0xf3e0]
    kCommonLines,      // [F+0xf410][i]
    kCommonHeader,     // [F+0xf408][i]
    kCommonLineCounts, // [F+0xf400]
    kCommonLineLists,  // [F+0xf410]
    kCommonHeaders,    // [F+0xf408]
    kPrimitives,       // [F+0xdbb0]
    kSystemMenu,       // [F+0xfbd8]
    kButtons,          // [F+0xfc00]
    kListControl,      // [F+0xfc08]
    kBlocks
};
using Blocks = std::array<std::vector<uint8_t>, kBlocks>;  // a single pointer: one entry

constexpr size_t kViewWords = (0xfa28 - 0xf8ac) / 4;

struct Words {
    uint8_t b5b0 = 0;                   // the gil window
    uint8_t b5b1 = 0, b5b2 = 0;         // the map name banner is on / the map shows one
    int32_t b5b4 = 0;                   // the map name
    int32_t ac0 = 0;
    std::array<int32_t, 10> ad0{};      // +0xad0..+0xaf4: the encounter ratio, the map's (+0xad4), the battle
                                        // backgrounds (+0xad8 land, +0xae0 water), the battles' tune +0xae8, the map's
                                        // +0xaec, the view mode +0xaf0 / +0xaf4
    std::array<int32_t, 16> dab0{};     // +0xdab0: the chip images ([0] and [4]: -1 none)
    std::array<int32_t, 7> dc10{};      // the map number, +0xdc14, width, height, the clear chip, +0xdc24, the map flags
    int32_t layers = 0;                 // +0xdc38
    std::array<int32_t, 4> dc48{};      // the map's start layer, x, y, direction
    int32_t dc58 = 0, dc5c = 0;         // the tune / the map's
    int32_t d9d78 = 0;                  // +0x9d78: the animator the view follows
    int32_t fbd0 = 0;                   // the ticks since the load (control after 16)
    uint8_t fc23 = 0;                   // the suspend data was saved
    int32_t e464 = 0;                   // variable 5:3, the scenario asked for
    int32_t e468 = 0, e46c = 0;         // variables 5:5 / 5:7
    std::array<int32_t, 65> trigger{};  // F+0xf2cc: the trigger queue
    std::array<int32_t, 12> msg{};      // +0x340..+0x36c
    std::array<int32_t, kViewWords> f8ac{};  // +0xf8ac..+0xfa24: the view block (fieldmode::State::f8ac)
    // Initialize.
    std::array<int32_t, 2> size{};      // +0xc / +0x10 (float bits): 640 x 384
    std::array<int32_t, 8> mode{};      // +0xc18..+0xc34
    uint8_t c40 = 0;
    std::array<int32_t, 9> c44{};       // +0xc44..+0xc64
    std::array<int32_t, 4> fbb0{};
    std::array<int32_t, 59> faa0{};     // +0xfaa0..+0xfb88
    std::array<int32_t, 6> fb8c{};      // +0xfb8c..+0xfba0: the encounter effect's block
    int32_t event_count = 0;            // +0xf3d8
    int32_t common_count = 0;           // +0xf3f8
    std::vector<Event> event;           // the map's events, then the common ones
    Blocks block;
    // GameClass.
    int32_t g19fe0 = 0, g19fe4 = 0, g19fe8 = 0;
};

enum Fn : int32_t {
    kReadMap = 1,        // GameClass::ReadBuffPackAndHeaderMap(map): 0 = not found
    kLoadStory = 2,      // GameClass::LoadStoryGameData (sets g19fe8)
    kMapInfoSize = 3,    // GameClass::SetRomRead(pack, 0), RomReadIntBig: the map block's bytes
    kLoadMapInfo = 4,    // LoadMapInfo(pack + 4, 0)
    kEventCount = 5,     // the byte after the map block
    kInitChara = 6,
    kInitPlayer = 7,     // (layer, x, y, dir)
    kPlayerAnimator = 8,  // [[F+0x9a68] + 0x50]
    kInitScroll = 9,
    kLoadChipAttribute = 10,  // (slot, image) from capk.dat
    kLoadEventData = 11,  // (offset of the first event, count)
    kInitEventData = 12,  // (event, keep)
    kGetControlMemberPos = 13,
    kSetControlMember = 14,  // (position)
    kCharaAnime = 15,    // the charas' animators: fieldchr::LoadMapCharaAnime
    kSetPaletteChange = 16,  // (target, frames, kind, id, a, b, c)
    kInitEventInfo = 17,
    kInitEventObserveTarget = 18,
    kLoadCharaImage = 19,  // (the chara's index, -1 none; image, palette)
    kInitEventDataOfChara = 20,  // (event)
    kGetEventData = 21,  // (event) -> a handle for EventByte / EventWord
    kDisposeImage = 22,  // PaletteCtrlClass::DisposeImage(slot)
    kReleaseImageInfo = 23,  // (k): image info k = -1, chara k's +4 = -1 and flag 0x8000 cleared
    kResourceImage = 24,  // (i): [F+0xb24 + 16 i]
    kClearResourceImage = 25,  // (i)
    kReleaseScriptButton = 26,
    kReleaseMap = 27,
    kReleaseEvent = 28,
    kAnmRelease = 29,    // MtxAnmCtrl::Release of the chara animator i
    kReleaseFar = 30,
    kReleaseBGLayerAnime = 31,
    kReleaseScreenFilter = 32,
    kFree = 33,          // _FREE: (Block, entry)
    kReleaseSentence = 34,
    kReleaseMemoryList = 35,  // (4)
    kReleaseProcess = 41,
    kReleaseOfEnd = 42,
    kReleaseEffect = 43,
    kFieldImageDispose = 44,
    kReleasePrimitive = 45,  // MtxPrimitive::Release of [F+0xdbb0]'s i
    kWidgetClear = 46,   // (Block) MenuWidget::Clear
    kWidgetDelete = 47,  // (Block) MenuWidget::Finalize, its destructor, operator delete
    kListRelease = 48,   // JobsMenuListControl::Release of [F+0xfc08]
    // Initialize.
    kInitFlags = 60,
    kInitVariables = 61,
    kInitEffectInfos = 62,
    kInitTimerInfo = 63,
    kInitFadeInfo = 64,
    kInitShakeInfo = 65,
    kSetMemoryListType = 66,
    kResetMemoryListType = 67,
    kShadowInit = 68,    // MtxAnmCtrl::Initialize of the shadow animator i (64: the last one)
    kInitResourceInfo = 69,
    kLoadResource = 70,
    kInitEvent = 71,
    kLoadCommonEvent = 72,
    kGetColor = 73,
    kInitMiniMap = 74,
    kInitFar = 75,
    kInitBGLayerAnime = 76,
    kInitScrollInfo = 77,
    kInitScreenFilter = 78,
    kInitSelectInfo = 79,
    kInitSentence = 80,
    kInitSentenceInfo = 81,
    kInitScriptButton = 82,
};

class Host {
public:
    virtual ~Host() = default;
    virtual int32_t Call(Fn f, std::initializer_list<int32_t> args) = 0;
    virtual uint8_t EventByte(int32_t event, int32_t off) = 0;  // FieldClass::GetEventData(event)[off]
    virtual int32_t CharaId(int32_t k) = 0;                     // chara record k's +0
    virtual void Sprintf(const char *fmt, std::initializer_list<int32_t> ints) = 0;
};

struct Ctx {
    Host &h;
    Words &w;
    const uint8_t *fconst;  // field_constant.dat ([F+0xfbc0], [G+0x44c90])
};

// The map number must lie in field_constant's range +0x89..+0x8b (big-endian). False: outside it, or not in the packs.
bool LoadMap(Ctx &c, int32_t map, int32_t layer, int32_t x, int32_t y, int32_t dir, bool keep);
void InitEventData(Ctx &c, int32_t event, bool keep);
void ReloadEventData(Ctx &c, int32_t event);
void Initialize(Ctx &c);
void InitMapInfo(Ctx &c);
void Init3DData(Ctx &c);
void InitCharaAnime(Ctx &c);
void InitShadow(Ctx &c);
void ReleaseProcess(Ctx &c);
void ReleaseMap(Ctx &c);
void ReleaseEvent(Ctx &c);
void ReleaseCommonEvent(Ctx &c);
void ReleaseOfInit(Ctx &c);
void FieldSceneEnd(Ctx &c);
void ReleaseOfEnd(Ctx &c);

extern bool g_canary;  // tools/parity: a kept load still takes the map's encounter ratio; the common events one early

}  // namespace ffd::game::fieldmap
