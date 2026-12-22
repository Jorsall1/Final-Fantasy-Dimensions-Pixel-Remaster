// field_chara.h -- FieldClass's field chara lookups, the move-pass check and the chara event producers
// (Milestone 72): CheckMovePass (terrain, events and the other charas in the way), the chara-at-position /
// look-at lookups, GetAppearEventDataOfPosition, the select / active-hit / passive-hit / actor_move_end trigger
// producers (SelectedEvent, MoveCharaActiveHit, MoveCharaPassiveHit, MoveCharaEvent) and the small chara word
// predicates.
//
// Verified 1:1 against libjniproxy.so under unicorn (tools/parity/emu_chara.py):
//   FieldClass::SetCharaFlagsDisabled(int*, int)    @ 0x3b64e8..0x3b64f8
//   FieldClass::SetCharaFlagsEnabled(int*, int)     @ 0x3b64f8..0x3b6508
//   FieldClass::GetCharaOfLook()                    @ 0x3b67dc..0x3b67f8
//   FieldClass::GetCharaOfEmpty()                   @ 0x3b67f8..0x3b6820
//   FieldClass::GetCharaOfPosition(int, int, int)   @ 0x3b6820..0x3b6870
//   FieldClass::IsCharaFlags(int*, int)             @ 0x3b6870..0x3b6880
//   FieldClass::GetCharaOfEventID(int)              @ 0x3b6880..0x3b68a8
//   FieldClass::GetCharaOfLookAt(int*)              @ 0x3b68a8..0x3b6960
//   FieldClass::GetCharaOfMoveDirAt(int*, int)      @ 0x3b6960..0x3b6a14
//   FieldClass::CheckMovePass(int*, int, int, int, int, int) @ 0x3b6a14..0x3b6f14
//   FieldClass::SetCharaFlags(int*, int, bool)      @ 0x3b6f14..0x3b6f38
//   FieldClass::GetOwnerCharaState(int*)            @ 0x3b71d8..0x3b71f0
//   FieldClass::MoveCharaEvent(int*)                @ 0x3b7c84..0x3b7d78 (AddTrigger inlined: actor_move_end)
//   FieldClass::MoveCharaPassiveHit(int*)           @ 0x3b8000..0x3b8008
//   FieldClass::IsCharaActionMove(int*)             @ 0x3b8008..0x3b8028
//   FieldClass::IsSelectedEvent(int*, int)          @ 0x3b820c..0x3b83e0
//   FieldClass::MoveCharaActiveHit(int*)            @ 0x3b83e0..0x3b8530 (AddTrigger inlined: active_hit)
//   FieldClass::IsCharaActionWalkEnd(int*)          @ 0x3b8530..0x3b8558
//   FieldClass::HasNextCharaCommand(int*)           @ 0x3b8558..0x3b8568
//   FieldClass::MoveCharaPassiveHit(int*, int)      @ 0x3b85d8..0x3b8710 (AddTrigger inlined: passive_hit)
//   FieldClass::IsCharaActionWait(int*)             @ 0x3b8710..0x3b8720
//   FieldClass::SelectedEvent(int*)                 @ 0x3b892c..0x3b8bdc (AddTrigger inlined: event_select)
//   FieldClass::DirToMoveFlag(int)                  @ 0x3b9784..0x3b9790
//   FieldClass::DirToHitFlag(int)                   @ 0x3b9790..0x3b979c
//   FieldClass::DirToPassFlag(int)                  @ 0x3b979c..0x3b97a8
//   FieldClass::IsCharaActionSync(int*)             @ 0x3b9a44..0x3b9a54
//   FieldClass::HasNextCharaCommand(int, int)       @ 0x3b9a54..0x3b9a60
//   FieldClass::IsCharaActionSync(int)              @ 0x3bae40..0x3bae4c
//   FieldClass::IsCharaStateEvent(int*)             @ 0x3bae4c..0x3bae5c
//   FieldClass::EventOptionToCharaFlags(int)        @ 0x3bc644..0x3bc64c
//   FieldClass::CompressToCellX / CellY / Layer / TurnCount / CellZ(int) @ 0x3cc75c..0x3cc784
//   FieldClass::GetAppearEventDataOfPosition(int, int, int) @ 0x3cfaa4..0x3cfbc8
//
// Layout: 64 charas at FieldClass+0xc68 (0xc8 bytes each), the player pointer at +0x9a68, the look index at
// +0x9d78; the map block at +0xdaf0 ([+0xdaf0] the two-level chip attribute table: [chip >> 8][chip & 0xff] ->
// record, +4 pass mask, +8 flags; +0xdc18 width, +0xdc1c height, +0xdc38 layer count, +0xdc40 the 0x28-byte
// layer records: +0 has chips, +2 has attribute bytes, +3 loop x, +4 loop y, +0x10 u16 chips, +0x20 u8 attribute
// effects -> s_AttributeEffectToFlags @ 0x318954); s_MoveDirToMoves @ 0x318900 (dx[8], dy[8]).
// Chara flags (+0x48): 0x800 in use (+0x49 bit 3), 0x400 shown, 0x40 solid (all three: the chara blocks and
// moves), 0x4000 appear, 0x1 turns to face the selecting player, 0x100 never turns.
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <array>
#include <cstdint>
#include <cstring>
#include <vector>

#include "game/field_trigger.h"

namespace ffd::game::fieldchr {

constexpr int32_t kCharaMax = 64;

// Chara word offsets (bytes).
enum Off : int32_t {
    kId = 0x00,       // event ID (-1: empty slot)
    kLayer = 0x08,
    kCx = 0x0c,
    kCy = 0x10,
    kDir = 0x18,      // move direction (s_MoveDirToMoves index)
    kW44 = 0x44,      // action counter
    kFlags = 0x48,
    kW50 = 0x50,      // the actor_move_end param
    kLook = 0x5c,     // look direction
    kAnimDir = 0x60,
    kAnimPrev = 0x64,
    kW68 = 0x68,      // action length
    kState = 0x74,    // 2 auto, 3 control, 4 event, 5 hide
    kAction = 0x78,   // 1 wait, 2 walk, 4 jump, ...
    kCmdI = 0x84,
    kCmdN = 0x88,
    kPos = 0x98,      // CompressPosition
};

struct Chara {
    std::array<int32_t, 0xc8 / 4> w{};
    int32_t &at(int32_t off) { return w[static_cast<size_t>(off / 4)]; }
    int32_t at(int32_t off) const { return w[static_cast<size_t>(off / 4)]; }
};
static_assert(sizeof(Chara) == 0xc8, "FieldClass+0xc68 stride");

struct Layer {
    uint8_t has_chips = 0;            // +0x00
    uint8_t has_attr = 0;             // +0x02
    uint8_t loop_x = 0;               // +0x03
    uint8_t loop_y = 0;               // +0x04
    int32_t rate_x = 0;               // +0x08 (LoadMapInfo's layer byte 4; MAP_FLAGS_CHANGE 0x10 / 0x20 / 0x40)
    int32_t rate_y = 0;               // +0x0c (layer byte 5)
    uint16_t *chips = nullptr;        // +0x10 (MAP_WRITE writes layers 0..2)
    uint8_t *attr = nullptr;          // +0x20 (MAP_WRITE writes layer % 3 for layers > 2)
};

struct Map {
    int32_t width = 0;        // +0xdc18
    int32_t height = 0;       // +0xdc1c
    int32_t layer_count = 0;  // +0xdc38
    Layer *layers = nullptr;  // +0xdc40
};

// A chip attribute record (the +4 / +8 words).
struct Attr {
    int32_t pass = 0;
    int32_t flags = 0;
};

// A chara's MtxAnmCtrl (FieldClass+0x3e68 + slot * 0xf0, slot = chara word +0x50): the whole animator image
// (game/mtx_anm.h layout; Milestone 92) and the words the chara action code touches (Milestone 73).
struct AnimCtrl {
    std::array<uint8_t, 0xf0> b{};
    uint64_t d60() const { return Get<uint64_t>(0x60); }  // +0x60 (saved / restored around SetAnimeID)
    int32_t id() const { return Get<int32_t>(0x84); }     // +0x84 (MtxAnmCtrl::SetAnimeID: id, +0x88 = 0)
    uint32_t f88() const { return Get<uint32_t>(0x88); }  // +0x88 float bits (frame)
    uint32_t f94() const { return Get<uint32_t>(0x94); }  // +0x94 float bits (speed)
    void set_d60(uint64_t v) { Set(0x60, v); }
    void set_id(int32_t v) { Set(0x84, v); }
    void set_f88(uint32_t v) { Set(0x88, v); }
    void set_f94(uint32_t v) { Set(0x94, v); }
    template <typename T> T Get(size_t off) const {
        T v;
        std::memcpy(&v, b.data() + off, sizeof v);
        return v;
    }
    template <typename T> void Set(size_t off, T v) { std::memcpy(b.data() + off, &v, sizeof v); }
};

// A chara image info (FieldClass+0x9a78 + 12 i, 64 of them; Milestone 78, game/field_charanim.cpp): the loaded
// fldchr image / palette pair and how many charas use it (image -1: free).
struct ImageInfo {
    int32_t image = -1;   // +0
    int32_t palette = 0;  // +4
    int32_t refs = 0;     // +8
};

struct State {
    std::array<Chara, kCharaMax> c{};
    int32_t player = 0;  // [FieldClass+0x9a68] as an index
    int32_t player_anim = 0;  // [FieldClass+0x9a70] as an anime control slot (InitChara, Milestone 75)
    int32_t look = 0;    // FieldClass+0x9d78
    Map map;
    // Milestone 73 (game/field_charact.cpp): the chara command lists FieldClass+0x7a68 (32 commands per slot), the
    // anime controls, the anime type table [FieldClass+0xfbc8], field_constant.dat [GameClass+0x44c90] and
    // GameClass+0x169cc (the frames-per-step setting CalcCharaAnimeSpeed reads).
    std::array<std::array<int32_t, 32>, kCharaMax> cmds{};
    std::array<AnimCtrl, kCharaMax> anim{};
    const uint8_t *anime_tbl = nullptr;
    const uint8_t *fconst = nullptr;
    int32_t g169cc = 0;
    // Milestone 74 (game/field_chartick.cpp): the words the player control tick (MoveCharaControl) reads / writes.
    struct Ctl {
        int32_t keys = 0;          // GameClass+0x17544 (GameClass::KeyState)
        int32_t config = 0;        // GameClass+0x1a140 (1: the small slide pad thresholds)
        uint32_t g184 = 0;         // app+0x184 (float bits, copied to the pad's +0xb8; app = [GOT 0x45ca58])
        uint8_t touch6 = 0;        // GetTouchInfo() +6 (a touch is down)
        uint8_t touch7 = 0;        // GetTouchInfo() +7
        int32_t e468 = 0;          // FieldClass+0xe468
        int32_t e46c = 0;          // FieldClass+0xe46c
        int32_t c18 = 0;           // FieldClass+0xc18 (high halves compared with +0xc20)
        int32_t c20 = 0;           // FieldClass+0xc20
        int32_t c28 = 0;           // FieldClass+0xc28 (the mode param; Milestone 79, game/field_player.cpp)
        int32_t c2c = 0;           // FieldClass+0xc2c (the next mode's param)
        int32_t trig = 0;          // GameClass+0x17548 (GameClass::KeyTrigger)
        int32_t fbd0 = 0;          // FieldClass+0xfbd0 (control allowed from 0x10)
        uint8_t fc20 = 0;          // FieldClass+0xfc20 (the player walked / held a direction this tick)
        uint8_t fc21 = 0;          // FieldClass+0xfc21 (a step ended: player_move_end added)
        int32_t fc24 = 0;          // FieldClass+0xfc24 (ticks without control)
        int32_t fc28 = 0;          // FieldClass+0xfc28 (the player's default speed; InitPlayer, Milestone 75)
        uint8_t pad_a2 = 0;        // [FieldClass+0xfbe0] (JobsMenuSlidePad) +0xa2
        uint8_t pad_a4 = 0;        // pad +0xa4 (a 4-way walk started)
        uint32_t pad_b8 = 0;       // pad +0xb8 (float bits)
    } ctl;
    // Milestone 78 (game/field_charanim.cpp): the chara image infos FieldClass+0x9a78 (a chara's +4 indexes them)
    // and FieldClass+0xdc10 (GAME_CLEAR's first parameter).
    std::array<ImageInfo, kCharaMax> img{};
    int32_t dc10 = 0;
    // Milestone 79 (game/field_player.cpp): FieldClass+0xdc31 (the map's save flag) and +0xdc36 (variable 6).
    uint8_t dc31 = 0;
    uint8_t dc36 = 0;
    // Milestone 98 (game/field_charscript.cpp MAP_FLAGS_CHANGE): the map flag word +0xdc28 (IsMapFlags) and the
    // bytes it mirrors -- +0xdc2c (flag 0x4), +0xdc30 (0x100, IsTeleportEnabled), +0xdc31 above (0x800, the save
    // flag), +0xdc32 (0x80, GetScrollPosition), +0xdc33 (0x200, IsMiniMapVisible), +0xdc34 (0x1000), +0xdc35
    // (0x2000, IsEventStartEnabled == 0). LoadMapInfo sets +0xdc28 = 0, +0xdc2c / +0xdc30..+0xdc32 from the map,
    // +0xdc33..+0xdc35 = 0.
    int32_t dc28 = 0;
    int32_t dc2c = 0;
    uint8_t dc30 = 0;
    uint8_t dc32 = 0;
    uint8_t dc33 = 0;
    uint8_t dc34 = 0;
    uint8_t dc35 = 0;
};

class Host {
public:
    virtual ~Host() = default;
    virtual Attr ChipAttr(uint16_t chip) = 0;                   // [[FieldClass+0xdaf0][chip >> 8]][chip & 0xff]
    virtual int32_t GetAfterPosition(int32_t chara) = 0;        // FieldClass::GetAfterPosition(int*) (-1 = NULL)
    virtual int32_t MapEventCount() = 0;                        // FieldClass+0xf3d8
    virtual const uint8_t *MapEventData(int32_t i) = 0;         // [FieldClass+0xf3e0][i]
    virtual bool CheckEventAppear(const uint8_t *data) = 0;     // FieldClass::CheckEventAppear(char *)
    virtual fieldtrig::State &Triggers() = 0;                   // FieldClass+0xf2cc
    virtual void Sprintf(const char *fmt, int32_t param, const char *name) = 0;  // the AddTrigger overflow log
    virtual void SetNextCharaCommand(int32_t chara) = 0;
    virtual void SetCharaState(int32_t chara, int32_t state) = 0;
    virtual void MoveCharaAction(int32_t chara) = 0;
};

// Small chara words.
void SetCharaFlagsDisabled(Chara &c, int32_t mask);
void SetCharaFlagsEnabled(Chara &c, int32_t mask);
void SetCharaFlags(Chara &c, int32_t mask, bool on);
bool IsCharaFlags(const Chara &c, int32_t mask);
int32_t GetOwnerCharaState(const State &s, int32_t k);
bool IsCharaActionMove(const Chara &c);
bool IsCharaActionWalkEnd(const Chara &c);
bool HasNextCharaCommand(const Chara &c);
bool HasNextCharaCommand(int32_t i, int32_t n);
bool IsCharaActionWait(const Chara &c);
bool IsCharaActionSync(const Chara &c);
bool IsCharaActionSync(int32_t action);
bool IsCharaStateEvent(const Chara &c);
int32_t EventOptionToCharaFlags(int32_t option);
int32_t DirToMoveFlag(int32_t dir);
int32_t DirToHitFlag(int32_t dir);
int32_t DirToPassFlag(int32_t dir);
int32_t CompressToCellX(int32_t pos);
int32_t CompressToCellY(int32_t pos);
int32_t CompressToLayer(int32_t pos);
int32_t CompressToTurnCount(int32_t pos);
int32_t CompressToCellZ(int32_t pos);

// Lookups (an index, -1 = NULL).
int32_t GetCharaOfLook(const State &s);
int32_t GetCharaOfEmpty(const State &s);
int32_t GetCharaOfPosition(const State &s, int32_t layer, int32_t x, int32_t y);
int32_t GetCharaOfEventID(const State &s, int32_t id);
const uint8_t *GetAppearEventDataOfPosition(Host &h, const State &s, int32_t layer, int32_t x, int32_t y);
int32_t CheckMovePass(Host &h, const State &s, int32_t k, int32_t layer, int32_t x, int32_t y, int32_t dx,
                      int32_t dy);
int32_t GetCharaOfLookAt(Host &h, const State &s, int32_t k);
int32_t GetCharaOfMoveDirAt(Host &h, const State &s, int32_t k, int32_t dir);
bool IsSelectedEvent(Host &h, const State &s, int32_t k, int32_t dir);

// The trigger producers.
void SelectedEvent(Host &h, State &s, int32_t k);
const uint8_t *SelectedEventTarget(Host &h, const State &s, int32_t k);  // GLUE-ADAPTER (T53): what SelectedEvent would select
void MoveCharaActiveHit(Host &h, const State &s, int32_t k);
void MoveCharaPassiveHit(Host &h, const State &s, int32_t k, int32_t dir);
void MoveCharaPassiveHit(Host &h, const State &s, int32_t k);
void MoveCharaEvent(Host &h, State &s, int32_t k);

// s_MoveDirToMoves @ 0x318900.
int32_t MoveDirX(int32_t dir);
int32_t MoveDirY(int32_t dir);

// The canary (tools/parity): CheckMovePass's chara scan skips the GetAfterPosition check.
extern bool g_canary;

}  // namespace ffd::game::fieldchr
