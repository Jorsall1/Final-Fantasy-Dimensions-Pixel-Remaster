// field_trigger.h -- FieldClass's trigger queue (Milestone 70): the one-frame list of "something finished"
// notes (a wait ran out, a message closed, a key was pushed, the player stepped on a cell) that the event
// VM's waits (MoveWait) and the event boot checks (CheckTrigger) read.
//
// Verified 1:1 against libjniproxy.so under unicorn (tools/parity/emu_trigger.py):
//   FieldClass::InitTriggerInfo()                 @ 0x3af28c..0x3af2c0
//   FieldClass::AddTrigger(int, int)              @ 0x3b4234..0x3b42b8
//   FieldClass::MoveTrigger()                     @ 0x3b54d4..0x3b55dc (also inlined in MoveMainProcess
//                                                    @ 0x3b4414..0x3b4514, right after MoveEvent)
//   FieldClass::SetTriggerBattleEnd(int)          @ 0x3b5ca0..0x3b5d10   (kind 8)
//   FieldClass::SetTriggerActorMoveEnd(int)       @ 0x3b8568..0x3b85d8   (kind 0x14)
//   FieldClass::SetTriggerPassiveHit(int)         @ 0x3b8720..0x3b8790   (kind 0x1a)
//   FieldClass::SetTriggerActiveHit(int)          @ 0x3b8790..0x3b8800   (kind 0x19)
//   FieldClass::SetTriggerEventSelect(int)        @ 0x3b8bdc..0x3b8c4c   (kind 0x1e)
//   FieldClass::MovePlayerOfTrigger()             @ 0x3c1048..0x3c10d4
//   FieldClass::SetTriggerRangeInAlways(int)      @ 0x3c10ec..0x3c115c   (kind 0x1c)
//   FieldClass::SetTriggerRangeInTrigger(int)     @ 0x3c115c..0x3c11cc   (kind 0x1b)
//   FieldClass::SetTriggerRangeInSelect(int)      @ 0x3c11cc..0x3c123c   (kind 0x1d)
//   FieldClass::MoveWait(int *, int *)            @ 0x3c210c..0x3c22c4
//   FieldClass::UpdateWait(int *)                 @ 0x3c22c4..0x3c2560
//   FieldClass::GetTriggerInfo(int)               @ 0x3c2560..0x3c2570
//   FieldClass::SetTriggerWaitEnd(int)            @ 0x3c2660..0x3c26d0   (kind 1)
//   FieldClass::SetTriggerKeyPush()               @ 0x3c26d0..0x3c2b3c   (kind 2)
//   FieldClass::SetTriggerPaletteEnd(int)         @ 0x3c2b3c..0x3c2bac   (kind 0xe)
//   FieldClass::SetTriggerActorActionAllEnd(int)  @ 0x3c2bac..0x3c2c1c   (kind 0x15)
//   FieldClass::SetTriggerSoundEnd()              @ 0x3c2c1c..0x3c2c8c   (kind 0x23, the pair @ 0x6f538)
//   FieldClass::GetTriggerName(int)               @ 0x3c2c8c..0x3c2cb0
//   FieldClass::AddTrigger(int *)                 @ 0x3c2cb0..0x3c2cbc
//   FieldClass::RemoveTrigger(int)                @ 0x3c2cbc..0x3c2d10
//   FieldClass::CheckTrigger(int, int)            @ 0x3c2d10..0x3c2d74
//   FieldClass::SetTriggerKeyTrigger()            @ 0x3c2d74..0x3c2e7c   (kind 3)
//   FieldClass::SetTriggerSelectEnd(int)          @ 0x3c2e7c..0x3c2eec   (kind 7)
//   FieldClass::SetTriggerEffectEnd(int)          @ 0x3c2eec..0x3c2f5c   (kind 0x10)
//   FieldClass::IsMovePlayerActiveOfTrigger()     @ 0x3d05bc..0x3d05fc   (kind 0x13)
//   FieldClass::IsAppearEventRangeInTrigger(char*) @ 0x3d14dc..0x3d1508  (kind 0x1b)
//   FieldClass::SetRegistryPositive(int *, int)   @ 0x3d2290..0x3d22a0
//
// Layout: FieldClass+0xf2cc = count, +0xf2d0 = 32 {kind, param} pairs. A full queue drops the new entry and
// logs "AddTrigger() overflow type=%s param=%d" (GameClass::_sprintf). An event's wait block is three ints
// {param, kind, counter}; its "registry" (SetRegistryPositive) gets {+0x10 = 1, +0x14 = value, +0x18 = 0}.
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <array>
#include <cstdint>

namespace ffd::game::fieldtrig {

// The kinds (names: the table @ 0x4591a0, GetTriggerName).
enum Kind : int32_t {
    kNone = 0, kWaitEnd = 1, kKeyPush = 2, kKeyTrigger = 3, kFadeEnd = 4, kFadeOutEnd = 5, kFadeInEnd = 6,
    kSelectEnd = 7, kBattleEnd = 8, kMessageEnd = 9, kSentenceEnd = 0xa, kConnectEnd = 0xb, kBgmFadeEnd = 0xc,
    kFlashEnd = 0xd, kPaletteEnd = 0xe, kShakeEnd = 0xf, kEffectEnd = 0x10, kOverEffectEnd = 0x11,
    kEmpty = 0x12, kPlayerMoveEnd = 0x13, kActorMoveEnd = 0x14, kActorActionAllEnd = 0x15,
    kAutoMoveEnd = 0x16, kControlMoveEnd = 0x17, kOblique = 0x18, kActiveHit = 0x19, kPassiveHit = 0x1a,
    kRangeInTrigger = 0x1b, kRangeInAlways = 0x1c, kRangeInSelect = 0x1d, kEventSelect = 0x1e, kResume = 0x1f,
    kMenuPauseEnd = 0x20, kMapZoomEnd = 0x21,
};

struct Entry {
    int32_t kind = 0;
    int32_t param = 0;
};

struct State {
    int32_t count = 0;              // FieldClass+0xf2cc
    std::array<Entry, 32> e{};      // FieldClass+0xf2d0
};

// An event's wait block (the int * MoveWait / UpdateWait take).
struct Wait {
    int32_t param = 0;    // +0
    int32_t kind = 0;     // +4 (0: not waiting)
    int32_t counter = 0;  // +8 (a tick count, a palette / owner id, or the KEY_INPUT variable / mask word)
};

// The registry words SetRegistryPositive writes (+0x10, +0x14, +0x18 of the int * it takes).
struct Registry {
    int32_t positive = 0;  // +0x10
    int32_t value = 0;     // +0x14
    int32_t r18 = 0;       // +0x18
};

// A field chara (FieldClass+0xc68 + 0xc8 k, 64 of them; the player is [FieldClass+0x9a68]), the words
// SetTriggerKeyPush's touch path reads and writes.
struct Chara {
    int32_t id = 0;        // +0x00
    int32_t layer = 0;     // +0x08
    int32_t cx = 0;        // +0x0c
    int32_t cy = 0;        // +0x10
    int32_t cz = 0;        // +0x14
    int32_t dir = 0;       // +0x18
    int32_t ox = 0;        // +0x34
    uint8_t flags49 = 0;   // +0x49
    int32_t px = 0;        // +0x54
    int32_t py = 0;        // +0x58
    int32_t prev_dir = 0;  // +0x5c
    int32_t dir60 = 0;     // +0x60
    int32_t dir64 = 0;     // +0x64
    int32_t pos98 = 0;     // +0x98 CompressPosition
};

// The map words the touch path reads (FieldClass+0xda78 = FL).
struct MapView {
    float screen_w = 0, screen_h = 0;  // FieldClass+0xc, +0x10
    uint8_t flags = 0;                 // FL+0x00 (bit 1: shake every chara)
    int32_t shake_x = 0, shake_y = 0;  // FL+0x10, +0x14
    int32_t map_no = 0;                // FL+0x198 (FieldClass+0xdc10)
    int32_t map_w = 0, map_h = 0;      // FL+0x1a0, +0x1a4 (cells)
    int32_t layer_count = 0;           // FL+0x1c0
    float scroll_x = 0, scroll_y = 0;  // FL+0x219c, +0x21a0
};

class Host {
public:
    virtual ~Host() = default;
    // GameClass::_sprintf("AddTrigger() overflow type=%s param=%d", name, param) when the queue is full.
    virtual void Overflow(const char * /*name*/, int32_t /*param*/) {}
    // SetTriggerKeyTrigger / SetTriggerKeyPush.
    virtual bool KeyTrigger(int32_t key) = 0;       // GameClass::KeyTrigger
    virtual bool KeyState(int32_t key) = 0;         // GameClass::KeyState
    virtual void AddKeyState(int32_t /*mask*/) {}   // GameClass::AddKeyState
    virtual bool TouchPress() = 0;                  // GetTouchInfo() +0x10
    virtual void OrKeyFlags(int32_t /*bits*/) {}    // App+0x30 |= bits ([GOT 0x45ca58] = App, App+0 = GameClass *)
    virtual void GameAddTrigger(int32_t /*bits*/) {}  // GameClass::AddTrigger
    virtual int32_t Scenario() = 0;                 // GameClass+0x19fe0
    // The touch path (scenario 7, map 0x15e): touch position, the map words, the charas.
    virtual void TouchPosition(float *x, float *y) { *x = *y = 0; }  // MtxTouchPanel::GetPosition(touch, 0)
    virtual MapView Map() { return MapView(); }
    virtual Chara *FindChara(int32_t /*id*/) { return nullptr; }  // the first of the 64 with +0 == id
    virtual Chara *PlayerChara() { return nullptr; }              // [FieldClass+0x9a68]
    virtual bool IsShakeTargetOfChara(const Chara &) { return false; }
    virtual int32_t LayerScrollX(int32_t /*layer*/) { return 0; }  // [[FL+0x130] + 0x30 layer]
    virtual int32_t LayerScrollY(int32_t /*layer*/) { return 0; }  // [[FL+0x130] + 0x30 layer + 4]
    virtual bool LayerLoopX(int32_t /*layer*/) { return false; }   // byte [[FL+0x1c8] + 0x28 layer + 3]
    virtual bool LayerLoopY(int32_t /*layer*/) { return false; }   // byte [[FL+0x1c8] + 0x28 layer + 4]
    virtual int32_t CompressPosition(int32_t, int32_t, int32_t, int32_t, int32_t) { return 0; }
    // UpdateWait.
    virtual bool IsPaletteChange(int32_t id) = 0;   // PaletteCtrlClass::IsPaletteChange ([GameClass]+0x180)
    virtual bool IsPlayBGM() = 0;                   // SoundCtrlClass::IsPlayBGM ([GameClass]+0xb0)
    // OR over the 64 charas at FieldClass+0xc68: +0x49 bit 3 set, +0x70 == owner and +0x74 == 4.
    virtual bool CharaActionRunning(int32_t owner) = 0;
    // MoveWait.
    virtual int32_t SelectValue(int32_t i) = 0;     // FieldClass+0x3ac + 8 i
    virtual void SetVariable(int32_t type, int32_t index, int32_t value) = 0;  // FieldClass::SetVariable
    // MovePlayerOfTrigger.
    virtual bool IsDamagedFloor() { return false; }
    virtual void DamagedFloor() {}
    virtual bool IsDiseaseDamageEnabled() { return false; }
    virtual bool IsDamagedPoison() { return false; }
    virtual void DamagedPoison() {}
    virtual void SetDamageFlash() {}                // byte GameClass+0x169c8 = 1
    // IsMovePlayerActiveOfTrigger / IsAppearEventRangeInTrigger.
    virtual bool IsMovePlayerActive() { return false; }
    virtual int32_t GetEventID(const char * /*event*/) { return 0; }
};

const char *GetTriggerName(int32_t kind);
void InitTriggerInfo(State &s);
void AddTrigger(Host &h, State &s, int32_t kind, int32_t param);
void AddTrigger(Host &h, State &s, const int32_t *pair);
void RemoveTrigger(State &s, int32_t i);
const Entry *GetTriggerInfo(const State &s, int32_t i);
bool CheckTrigger(const State &s, int32_t kind, int32_t param);
void MoveTrigger(State &s);

void SetTriggerWaitEnd(Host &h, State &s, int32_t param);
void SetTriggerSelectEnd(Host &h, State &s, int32_t param);
void SetTriggerBattleEnd(Host &h, State &s, int32_t param);
void SetTriggerPaletteEnd(Host &h, State &s, int32_t param);
void SetTriggerEffectEnd(Host &h, State &s, int32_t param);
void SetTriggerActorMoveEnd(Host &h, State &s, int32_t param);
void SetTriggerActorActionAllEnd(Host &h, State &s, int32_t param);
void SetTriggerActiveHit(Host &h, State &s, int32_t param);
void SetTriggerPassiveHit(Host &h, State &s, int32_t param);
void SetTriggerRangeInTrigger(Host &h, State &s, int32_t param);
void SetTriggerRangeInAlways(Host &h, State &s, int32_t param);
void SetTriggerRangeInSelect(Host &h, State &s, int32_t param);
void SetTriggerEventSelect(Host &h, State &s, int32_t param);
void SetTriggerSoundEnd(Host &h, State &s);
void SetTriggerKeyTrigger(Host &h, State &s);
void SetTriggerKeyPush(Host &h, State &s);

void MovePlayerOfTrigger(Host &h);
bool IsMovePlayerActiveOfTrigger(Host &h, const State &s);
bool IsAppearEventRangeInTrigger(Host &h, const State &s, const char *event);

void SetRegistryPositive(Registry &r, int32_t value);
void UpdateWait(Host &h, State &s, Wait &w);
// Returns true while the event still waits (false: no wait, or a matching trigger ended it: kind / counter 0).
bool MoveWait(Host &h, State &s, Wait &w, Registry &reg);

// The canary (tools/parity): CheckTrigger ignores the param of kind 9 (message_end).
extern bool g_canary;

}  // namespace ffd::game::fieldtrig
