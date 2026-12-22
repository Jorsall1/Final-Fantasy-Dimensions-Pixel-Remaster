// field_eventvm.h -- FieldClass's event VM tick and event boot checks (Milestone 71): the per-event info stacks
// (PushEventInfo / PopEventInfo), the state machine that runs a script line by line (MoveEvent / MoveEventScript),
// the wait blocks, the boot conditions (CheckStartEvent, IsAppearEvent*), the chara appear sync
// (UpdateEventAppear), GetEventActiveState and the player-cell range triggers (CheckRangeEvent).
//
// Verified 1:1 against libjniproxy.so under unicorn (tools/parity/emu_event.py):
//   FieldClass::CheckRangeEvent()                 @ 0x3b528c..0x3b54d4
//   FieldClass::GetCommonEventCount()             @ 0x3bba6c..0x3bba78
//   FieldClass::InitWaitInfo()                    @ 0x3bbd58..0x3bbdc4
//   FieldClass::GetWaitInfo(int)                  @ 0x3c206c..0x3c207c
//   FieldClass::CheckEventWait()                  @ 0x3c207c..0x3c20ec
//   FieldClass::IsWaitActive(int *)               @ 0x3c20ec..0x3c20fc
//   FieldClass::SetWait(int *, int, int)          @ 0x3c20fc..0x3c2104
//   FieldClass::EndWait(int *)                    @ 0x3c2104..0x3c210c
//   FieldClass::GetEventActiveState(int)          @ 0x3c2f74..0x3c314c
//   FieldClass::GetEventID(int)                   @ 0x3c2f5c..0x3c2f74
//   FieldClass::GetEventID(char *)                @ 0x3b8920..0x3b892c
//   FieldClass::GetEventBootCondition(int)        @ 0x3c10d4..0x3c10ec
//   FieldClass::EventIDToIndex(int)               @ 0x3cf778..0x3cf800
//   FieldClass::GetEventData(int)                 @ 0x3cf800..0x3cf810
//   FieldClass::IsPlayerMoveEnd()                 @ 0x3d0438..0x3d0444
//   FieldClass::CheckSyncEventActive()            @ 0x3d051c..0x3d05bc
//   FieldClass::CheckEventAppear(int)             @ 0x3d07d8..0x3d07e8
//   FieldClass::IsUpdateEventAppear(int)          @ 0x3d0fe4..0x3d1094
//   FieldClass::IsEventAppearObserved(int)        @ 0x3d1094..0x3d10a8
//   FieldClass::UpdateEventAppear()               @ 0x3d10a8..0x3d1190
//   FieldClass::GetTotalEventCount()              @ 0x3d1190..0x3d11b8
//   FieldClass::UpdateEventAppear(int, bool)      @ 0x3d11b8..0x3d1254
//   FieldClass::IsAppearEvent(int)                @ 0x3d1254..0x3d12f8
//   FieldClass::IsAppearEventCallOnly(char *)     @ 0x3d12f8..0x3d1300
//   FieldClass::IsAppearEventSelect(char *)       @ 0x3d1300..0x3d132c   (trigger 0x1e)
//   FieldClass::IsAppearEventActiveHit(char *)    @ 0x3d132c..0x3d1358   (trigger 0x19)
//   FieldClass::IsAppearEventPassiveHit(char *)   @ 0x3d1358..0x3d1384   (trigger 0x1a)
//   FieldClass::IsAppearEventAuto(char *)         @ 0x3d1384..0x3d1430
//   FieldClass::IsAppearEventParallel(char *)     @ 0x3d1430..0x3d14dc
//   FieldClass::IsAppearEventRangeInAlways(char *) @ 0x3d1508..0x3d1534  (trigger 0x1c)
//   FieldClass::IsAppearEventRangeInSelect(char *) @ 0x3d1534..0x3d1560  (trigger 0x1d)
//   FieldClass::GetEventCount()                   @ 0x3d1580..0x3d158c
//   FieldClass::GetEventInfoStackCount(int)       @ 0x3d1630..0x3d1640
//   FieldClass::InitEvent()                       @ 0x3d1768..0x3d17d0
//   FieldClass::InitEventInfo()                   @ 0x3d17f0..0x3d18fc
//   FieldClass::PushEventInfo(int *)              @ 0x3d1968..0x3d197c
//   FieldClass::PushEventInfo(int, int, int, int, int) @ 0x3d197c..0x3d1aa4
//   FieldClass::PushEventInfo(int, int, int)      @ 0x3d1aa4..0x3d1abc
//   FieldClass::PushEventInfo(int, int, int, int) @ 0x3d1abc..0x3d1ad4
//   FieldClass::PopEventInfo(int)                 @ 0x3d1ad4..0x3d1b14
//   FieldClass::CheckStartEvent(int)              @ 0x3d1b14..0x3d1d34
//   FieldClass::IsRootEventActive(int)            @ 0x3d1d34..0x3d1d54
//   FieldClass::StartEvent(int)                   @ 0x3d1d54..0x3d1d94
//   FieldClass::CallCommonEvent(int)              @ 0x3d1f88..0x3d2034   (Milestone 75)
//   FieldClass::MoveEventSingle(int)              @ 0x3d2034..0x3d203c
//   FieldClass::GetResultCommonEvent(int)         @ 0x3d203c..0x3d20e0   (Milestone 75)
//   FieldClass::CheckEventActive(int)             @ 0x3d20e0..0x3d21b8
//   FieldClass::SetEventState(int *, int)         @ 0x3d2274..0x3d227c
//   FieldClass::SetEventWait(int *, int, int)     @ 0x3d227c..0x3d2290
//   FieldClass::MoveEvent()                       @ 0x3d2344..0x3d23d8
//   FieldClass::MoveEvent(int, bool)              @ 0x3d23d8..0x3d2608
//   FieldClass::MoveEventScript(int *)            @ 0x3d2608..0x3d287c (+ the inlined IsUpdateEventAppear tails
//                                                    @ 0x3d287c..0x3d28a4)
//   FieldClass::MoveEventWait(int *)              @ 0x3d28a4..0x3d292c
//
// Layout (FieldClass+): 0xf3d0 wait block pointers (one {event index, kind, counter} per event), 0xf3d8 map event
// count, 0xf3e0 event data pointers, 0xf3e8 line counts, 0xf3f0 line pointer arrays, 0xf3f8 common event count,
// 0xf418 info stack pointers (10 info pointers per event), 0xf420 stack counts, 0xf428..0xf46c the MoveScript
// result block, 0xf494 the appear-observe bits. Event index i < map count is map event i, else common event
// i - map count. An info is 7 ints {active, owner (= the stack's index), common, state, parallel, script, line}.
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "game/field_trigger.h"

namespace ffd::game::fieldev {

constexpr int32_t kStackMax = 10;

struct Info {
    int32_t active = 0;    // +0x00 1 while pushed
    int32_t owner = 0;     // +0x04 the event index whose stack holds it (the wait block's owner)
    int32_t common = 0;    // +0x08 map count <= script
    int32_t state = 0;     // +0x0c 0 boot, 1 run, 2 wait set, 3 waiting, 4 called, 5 end
    int32_t parallel = 0;  // +0x10 boot condition 5
    int32_t script = 0;    // +0x14 the event index whose lines run
    int32_t line = 0;      // +0x18
};

// FieldClass+0xf428..0xf46c: what MoveScript reports for the line it ran (MoveEventScript reads it); MoveWait
// gets it as its registry (SetRegistryPositive: mode 1, goto = value, if 0).
struct Result {
    int32_t script = -1;     // +0xf428
    int32_t owner = -1;      // +0xf42c
    int32_t event_id = 0;    // +0xf430
    int32_t line = 0;        // +0xf434
    int32_t mode = 0;        // +0xf438 0 IF target, 1 GOTO target, 2 stay, 3 next line, 4 end
    int32_t goto_line = 0;   // +0xf43c
    int32_t if_line = 0;     // +0xf440
    int32_t call = 0;        // +0xf444
    int32_t call_script = 0; // +0xf448 (EventIDToIndex of the CALL target)
    int32_t call_line = 0;   // +0xf44c
    int32_t r450 = 0;        // +0xf450
    int32_t wait = 0;        // +0xf454
    int32_t wait_kind = 0;   // +0xf458
    int32_t wait_counter = 0;  // +0xf45c
    int32_t next = 0;        // +0xf460 SetNextMode request
    int32_t next_mode = 0;   // +0xf464
    int32_t next_force = 0;  // +0xf468 (also from a parallel event)
};
static_assert(sizeof(Result) == 0x44, "FieldClass+0xf428..0xf46c");

struct State {
    int32_t map_count = 0;     // +0xf3d8
    int32_t common_count = 0;  // +0xf3f8
    std::vector<fieldtrig::Wait> waits;              // +0xf3d0
    std::vector<std::array<Info, kStackMax>> stacks;  // +0xf418
    std::vector<int32_t> counts;                     // +0xf420
    Result r;                                        // +0xf428
    std::array<int32_t, 6> f400{};                   // +0xf400..0xf418 (InitEvent clears them)
    std::array<int32_t, 11> f46c{};                  // +0xf46c..0xf498; [10] = +0xf494 the appear-observe bits
    // The six pointers InitEvent clears (+0xf3d0, +0xf3e0, +0xf3e8, +0xf3f0, +0xf418, +0xf420).
    bool ptrs = true;
    int32_t observe() const { return f46c[10]; }
};

// A field chara (FieldClass+0xc68 + 0xc8 k; the player is [FieldClass+0x9a68]): the words these functions read.
struct Chara {
    int32_t id = 0;     // +0x00
    int32_t layer = 0;  // +0x08
    int32_t cx = 0;     // +0x0c
    int32_t cy = 0;     // +0x10
    int32_t w44 = 0;    // +0x44 move step
    int32_t w50 = 0;    // +0x50 the actor_move_end param
    int32_t w68 = 0;    // +0x68 move length
};
constexpr int32_t kCharaMax = 64;

class Host {
public:
    virtual ~Host() = default;
    virtual const uint8_t *EventData(int32_t i) = 0;            // [FieldClass+0xf3e0][i]
    virtual int32_t LineCount(int32_t i) = 0;                   // [FieldClass+0xf3e8][i]
    virtual const uint8_t *Line(int32_t i, int32_t line) = 0;   // [[FieldClass+0xf3f0][i]][line]
    virtual void MoveScript(const uint8_t *line, Result &r) = 0;  // FieldClass::MoveScript(line, &+0xf428)
    virtual bool MoveWait(fieldtrig::Wait &w, Result &r) = 0;   // FieldClass::MoveWait(w, &+0xf428)
    virtual bool CheckEventAppear(const uint8_t *data) = 0;     // FieldClass::CheckEventAppear(char *)
    virtual fieldtrig::State &Triggers() = 0;                   // FieldClass+0xf2cc (CheckTrigger, AddTrigger)
    virtual bool IsUpdateNextMainMode() = 0;
    virtual bool IsUpdateNextSceneChange() = 0;
    virtual void SetNextMode(int32_t mode, int32_t owner) = 0;
    // GameClass::_sprintf(fmt, ...): the %d arguments in order and the %s one.
    virtual void Sprintf(const char *fmt, const std::vector<int32_t> &ints, const char *str) = 0;
    virtual int32_t CharaOfEventID(int32_t id) = 0;             // GetCharaOfEventID: a handle, -1 = NULL
    virtual bool IsCharaFlags(int32_t chara, int32_t mask) = 0;
    virtual void SetCharaAppear(int32_t chara) = 0;
    virtual void SetCharaHide(int32_t chara) = 0;
    virtual bool KeyTrigger(int32_t mask) = 0;                  // GameClass::KeyTrigger
    virtual bool BootLocked() = 0;                              // byte FieldClass+0xdc35
    virtual int32_t PlayerCharaID() = 0;                        // u8 [GameClass+0x44c90] +0xb (field_constant)
    virtual Chara *PlayerChara() = 0;                           // [FieldClass+0x9a68]
    virtual Chara *CharaAt(int32_t k) = 0;                      // FieldClass+0xc68 + 0xc8 k
    virtual int32_t ResultVariable() = 0;                       // FieldClass+0xe9ac (work variable 0)
};

// Counts and lookups.
int32_t GetEventCount(const State &s);
int32_t GetCommonEventCount(const State &s);
int32_t GetTotalEventCount(const State &s);
int32_t GetEventInfoStackCount(const State &s, int32_t i);
const uint8_t *GetEventData(Host &h, int32_t i);
int32_t GetEventID(const uint8_t *data);
int32_t GetEventID(Host &h, int32_t i);
int32_t GetEventBootCondition(Host &h, int32_t i);
int32_t EventIDToIndex(Host &h, const State &s, int32_t id);

// Info stacks.
void InitEvent(State &s);
void InitEventInfo(State &s);
void InitEventObserveTarget(State &s, const uint8_t *event);  // @ 0x3d6264 (emu_load)
void InitEventObserveTarget(Host &h, State &s);               // @ 0x3d61f4 (emu_load)
void PushEventInfo(Host &h, State &s, int32_t owner, int32_t state, int32_t parallel, int32_t script, int32_t line);
void PushEventInfo(Host &h, State &s, const Info &in);
void PushEventInfo(Host &h, State &s, int32_t owner, int32_t parallel, int32_t script);
void PushEventInfo(Host &h, State &s, int32_t owner, int32_t parallel, int32_t script, int32_t line);
Info *PopEventInfo(State &s, int32_t i);
bool IsRootEventActive(const State &s, int32_t i);
bool CheckEventActive(Host &h, const State &s, int32_t id);
bool CheckSyncEventActive(const State &s);
void SetEventState(Info &in, int32_t state);

// Wait blocks.
void InitWaitInfo(State &s);
fieldtrig::Wait &GetWaitInfo(State &s, int32_t i);
bool CheckEventWait(const State &s);
bool IsWaitActive(const fieldtrig::Wait &w);
void SetWait(fieldtrig::Wait &w, int32_t kind, int32_t counter);
void EndWait(fieldtrig::Wait &w);
void SetEventWait(State &s, const Info &in, int32_t kind, int32_t counter);

// Appear / boot checks.
bool CheckEventAppear(Host &h, int32_t i);
bool IsUpdateEventAppear(const State &s, int32_t op);
bool IsEventAppearObserved(const State &s, int32_t mask);
void UpdateEventAppear(Host &h, const State &s);
void UpdateEventAppear(Host &h, int32_t i, bool appear);
bool IsAppearEvent(Host &h, const State &s, int32_t id);
bool IsAppearEventCallOnly(const uint8_t *data);
bool IsAppearEventSelect(Host &h, const uint8_t *data);
bool IsAppearEventActiveHit(Host &h, const uint8_t *data);
bool IsAppearEventPassiveHit(Host &h, const uint8_t *data);
bool IsAppearEventAuto(Host &h, const State &s, const uint8_t *data);
bool IsAppearEventParallel(Host &h, const State &s, const uint8_t *data);
bool IsAppearEventRangeInAlways(Host &h, const uint8_t *data);
bool IsAppearEventRangeInSelect(Host &h, const uint8_t *data);
bool CheckStartEvent(Host &h, const State &s, int32_t i);
bool IsPlayerMoveEnd(Host &h);
int32_t GetEventActiveState(Host &h, const State &s, int32_t id);
void CheckRangeEvent(Host &h, const State &s);

// The tick.
void StartEvent(Host &h, State &s, int32_t i);
int32_t MoveEventScript(Host &h, State &s, Info &in);
bool MoveEventWait(Host &h, State &s, Info &in);
bool MoveEvent(Host &h, State &s, int32_t i, bool go);
bool MoveEventSingle(Host &h, State &s, int32_t i);
void MoveEvent(Host &h, State &s);
void CallCommonEvent(Host &h, State &s, int32_t id);
int32_t GetResultCommonEvent(Host &h, State &s, int32_t id);

// The canary (tools/parity): MoveEventScript's mode 3 advances two lines.
extern bool g_canary;

}  // namespace ffd::game::fieldev
