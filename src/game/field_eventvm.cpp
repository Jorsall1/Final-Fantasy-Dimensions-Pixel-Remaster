// field_eventvm.cpp -- FieldClass's event VM tick and event boot checks (Milestone 71). Addresses per function
// below and in field_eventvm.h.
// PARITY-FILE: VERIFIED emu_event (tools/parity/emu_event.py: unicorn op-sequence cases, 0 mismatches)
//
// This software may be modified and distributed under the terms of the MIT license.
#include "game/field_eventvm.h"

namespace ffd::game::fieldev {

bool g_canary = false;

namespace {

// GetBuffToWord @ 0x382128: a signed big-endian s16.
int32_t BuffToWord(const uint8_t *p) {
    return static_cast<int32_t>(static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(p[0]))) << 8 | p[1]);
}

Info &At(State &s, int32_t i, int32_t k) {
    return s.stacks[static_cast<size_t>(i)][static_cast<size_t>(k)];
}
const Info &At(const State &s, int32_t i, int32_t k) {
    return s.stacks[static_cast<size_t>(i)][static_cast<size_t>(k)];
}
int32_t &Count(State &s, int32_t i) { return s.counts[static_cast<size_t>(i)]; }
int32_t Count(const State &s, int32_t i) { return s.counts[static_cast<size_t>(i)]; }

// The first index whose event ID is `id` (IsAppearEvent / IsAppearEventAuto / CheckStartEvent boots 4, 5 and
// EventIDToIndex all inline this scan), or -1.
int32_t FirstIndexOf(Host &h, const State &s, int32_t id) {
    for (int32_t i = 0; i < GetTotalEventCount(s); ++i)
        if (GetEventID(h, i) == id) return i;
    return -1;
}

// The trigger queue append CheckRangeEvent inlines (AddTrigger @ 0x3b4234's body).
void AddRangeTrigger(Host &h, int32_t kind, int32_t param, const char *name) {
    fieldtrig::State &t = h.Triggers();
    if (t.count >= 32) {
        h.Sprintf("AddTrigger() overflow type=%s param=%d", {param}, name);
        return;
    }
    t.e[static_cast<size_t>(t.count)] = {kind, param};
    t.count = t.count + 1;
}

// MoveEvent / MoveEventScript / MoveEventWait clear +0xf430..+0xf46c and set +0xf428 / +0xf42c to -1.
void ClearResult(Result &r) {
    r = Result{};
}

}  // namespace

// PARITY: VERIFIED FieldClass::GetEventCount @ 0x3d1580 (emu_event)
int32_t GetEventCount(const State &s) { return s.map_count; }

// PARITY: VERIFIED FieldClass::GetCommonEventCount @ 0x3bba6c (emu_event)
int32_t GetCommonEventCount(const State &s) { return s.common_count; }

// PARITY: VERIFIED FieldClass::GetTotalEventCount @ 0x3d1190 (emu_event)
int32_t GetTotalEventCount(const State &s) { return s.common_count + s.map_count; }

// PARITY: VERIFIED FieldClass::GetEventInfoStackCount @ 0x3d1630 (emu_event)
int32_t GetEventInfoStackCount(const State &s, int32_t i) { return Count(s, i); }

// PARITY: VERIFIED FieldClass::GetEventData @ 0x3cf800 (emu_event)
const uint8_t *GetEventData(Host &h, int32_t i) { return h.EventData(i); }

// PARITY: VERIFIED FieldClass::GetEventID(char *) @ 0x3b8920 (emu_event)
int32_t GetEventID(const uint8_t *data) { return BuffToWord(data); }

// PARITY: VERIFIED FieldClass::GetEventID(int) @ 0x3c2f5c (emu_event)
int32_t GetEventID(Host &h, int32_t i) { return BuffToWord(GetEventData(h, i)); }

// PARITY: VERIFIED FieldClass::GetEventBootCondition @ 0x3c10d4 (emu_event)
int32_t GetEventBootCondition(Host &h, int32_t i) { return GetEventData(h, i)[8]; }

// PARITY: VERIFIED FieldClass::EventIDToIndex @ 0x3cf778 (emu_event)
int32_t EventIDToIndex(Host &h, const State &s, int32_t id) { return FirstIndexOf(h, s, id); }

// PARITY: VERIFIED FieldClass::InitEvent @ 0x3d1768 (emu_event)
void InitEvent(State &s) {
    s.map_count = 0;
    s.common_count = 0;
    s.waits.clear();
    s.stacks.clear();
    s.counts.clear();
    s.ptrs = false;
    s.f400.fill(0);
    s.f46c.fill(0);
    ClearResult(s.r);
}

// PARITY: VERIFIED FieldClass::InitEventInfo @ 0x3d17f0 (emu_event)
void InitEventInfo(State &s) {
    for (int32_t i = 0; i < GetTotalEventCount(s); ++i) {
        Count(s, i) = 0;
        for (int32_t k = 0; k < kStackMax; ++k) At(s, i, k) = Info{};
    }
}

// PARITY: VERIFIED FieldClass::PushEventInfo(int, int, int, int, int) @ 0x3d197c (emu_event)
void PushEventInfo(Host &h, State &s, int32_t owner, int32_t state, int32_t parallel, int32_t script, int32_t line) {
    const int32_t c = Count(s, owner);
    if (c == kStackMax) {
        h.Sprintf("PushEventInfo() overflow root=%d", {owner}, nullptr);
        h.Sprintf(" index=%d/%d state=%d line=%d", {script, GetEventID(h, script), state, line}, nullptr);
        // "○" (0x704b6) for a synchronous event, "Ｘ" (0x70352) for a parallel one.
        h.Sprintf(" serial=%s\n", {}, parallel == 0 ? "\xe2\x97\x8b" : "\xef\xbc\xb8");
        return;
    }
    Info &in = At(s, owner, c);
    in.active = 1;
    in.owner = owner;
    in.parallel = parallel;
    in.script = script;
    in.line = line;
    in.common = s.map_count <= script ? 1 : 0;
    in.state = state;
    Count(s, owner) = Count(s, owner) + 1;
}

// PARITY: VERIFIED FieldClass::PushEventInfo(int *) @ 0x3d1968 (emu_event)
void PushEventInfo(Host &h, State &s, const Info &in) {
    PushEventInfo(h, s, in.owner, in.state, in.parallel, in.script, in.line);
}

// PARITY: VERIFIED FieldClass::PushEventInfo(int, int, int) @ 0x3d1aa4 (emu_event)
void PushEventInfo(Host &h, State &s, int32_t owner, int32_t parallel, int32_t script) {
    PushEventInfo(h, s, owner, 0, parallel, script, 0);
}

// PARITY: VERIFIED FieldClass::PushEventInfo(int, int, int, int) @ 0x3d1abc (emu_event)
void PushEventInfo(Host &h, State &s, int32_t owner, int32_t parallel, int32_t script, int32_t line) {
    PushEventInfo(h, s, owner, 0, parallel, script, line);
}

// PARITY: VERIFIED FieldClass::PopEventInfo @ 0x3d1ad4 (emu_event)
Info *PopEventInfo(State &s, int32_t i) {
    int32_t c = Count(s, i);
    if (c == 0) return nullptr;
    c -= 1;
    Count(s, i) = c;
    Info &in = At(s, i, c);
    in.active = 0;
    return &in;
}

// PARITY: VERIFIED FieldClass::IsRootEventActive @ 0x3d1d34 (emu_event)
bool IsRootEventActive(const State &s, int32_t i) { return At(s, i, 0).active == 1; }

// PARITY: VERIFIED FieldClass::CheckEventActive @ 0x3d20e0 (emu_event)
bool CheckEventActive(Host &h, const State &s, int32_t id) {
    for (int32_t i = 0; i < GetTotalEventCount(s); ++i) {
        if (Count(s, i) < 1) continue;
        for (int32_t k = 0; k < Count(s, i); ++k) {
            const Info &in = At(s, i, k);
            if (in.active == 1 && GetEventID(h, in.script) == id) return true;
        }
    }
    return false;
}

// PARITY: VERIFIED FieldClass::CheckSyncEventActive @ 0x3d051c (emu_event)
bool CheckSyncEventActive(const State &s) {
    for (int32_t i = 0; i < GetTotalEventCount(s); ++i) {
        if (Count(s, i) < 1) continue;
        const Info &in = At(s, i, 0);
        if (in.parallel == 0 && in.active == 1) return true;
    }
    return false;
}

// PARITY: VERIFIED FieldClass::SetEventState @ 0x3d2274 (emu_event)
void SetEventState(Info &in, int32_t state) { in.state = state; }

// PARITY: VERIFIED FieldClass::InitWaitInfo @ 0x3bbd58 (emu_event)
void InitWaitInfo(State &s) {
    if (!s.ptrs) return;  // [FieldClass+0xf3e0] == NULL
    for (int32_t i = 0; i < GetTotalEventCount(s); ++i) {
        fieldtrig::Wait &w = s.waits[static_cast<size_t>(i)];
        w.param = i;
        w.kind = 0;
        w.counter = 0;
    }
}

// PARITY: VERIFIED FieldClass::GetWaitInfo @ 0x3c206c (emu_event)
fieldtrig::Wait &GetWaitInfo(State &s, int32_t i) { return s.waits[static_cast<size_t>(i)]; }

// PARITY: VERIFIED FieldClass::CheckEventWait @ 0x3c207c (emu_event)
bool CheckEventWait(const State &s) {
    if (GetTotalEventCount(s) < 1) return false;
    int32_t kind = 0;
    for (int32_t i = 0; i < GetTotalEventCount(s); ++i) {
        kind = s.waits[static_cast<size_t>(i)].kind;
        if (kind != 0) break;
    }
    return kind != 0;
}

// PARITY: VERIFIED FieldClass::IsWaitActive @ 0x3c20ec (emu_event)
bool IsWaitActive(const fieldtrig::Wait &w) { return w.kind != 0; }

// PARITY: VERIFIED FieldClass::SetWait @ 0x3c20fc (emu_event)
void SetWait(fieldtrig::Wait &w, int32_t kind, int32_t counter) {
    w.kind = kind;
    w.counter = counter;
}

// PARITY: VERIFIED FieldClass::EndWait @ 0x3c2104 (emu_event)
void EndWait(fieldtrig::Wait &w) {
    w.kind = 0;
    w.counter = 0;
}

// PARITY: VERIFIED FieldClass::SetEventWait @ 0x3d227c (emu_event)
void SetEventWait(State &s, const Info &in, int32_t kind, int32_t counter) {
    SetWait(GetWaitInfo(s, in.owner), kind, counter);
}

// PARITY: VERIFIED FieldClass::CheckEventAppear(int) @ 0x3d07d8 (emu_event)
bool CheckEventAppear(Host &h, int32_t i) { return h.CheckEventAppear(h.EventData(i)); }

// PARITY: VERIFIED FieldClass::IsUpdateEventAppear @ 0x3d0fe4 (emu_event)
bool IsUpdateEventAppear(const State &s, int32_t op) {
    // Jump table @ 0x319374 over op - 3 (22 entries): VARIABLE (3) bit 2, FLAG (4) bits 0 / 1, op 6 bit 5,
    // ITEM_ADD (8) bit 3, PARTY_SET / MEMBER_ENTRY (0x17, 0x18) bit 4; then VARIABLE_SET_LIST (0x6b) bit 2,
    // PARTY_MERGE / PARTY_INFO_SWAP (0x6f, 0x71) bits 3 / 4.
    const uint32_t b = static_cast<uint8_t>(s.observe());
    if (op > 0x6a) {
        if (op == 0x71 || op == 0x6f) return (b & 0x18) != 0;
        if (op == 0x6b) return (b >> 2) & 1;
        return false;
    }
    switch (static_cast<uint32_t>(op - 3)) {
        case 0: return (b >> 2) & 1;
        case 1: return (b & 3) != 0;
        case 3: return (b >> 5) & 1;
        case 5: return (b >> 3) & 1;
        case 0x14:
        case 0x15: return (b >> 4) & 1;
        default: return false;
    }
}

// PARITY: VERIFIED FieldClass::InitEventObserveTarget(char *) @ 0x3d6264..0x3d6334 (emu_load): which kinds of change an
// event's appear block (slot sizes s_EventAppearSizes @ 0x318ad8 {4, 4, 8, 2, 2, 5}) depends on: 1 / 2 the flags, 4 the
// variable, 8 the item, 0x10 the member, 0x20 the timer slot in use.
void InitEventObserveTarget(State &s, const uint8_t *event) {
    static constexpr size_t kUse[6] = {0x09, 0x0e, 0x13, 0x1c, 0x1f, 0x22};
    for (size_t i = 0; i < 6; ++i)
        if (event[kUse[i]]) s.f46c[10] |= 1 << i;
}

// PARITY: VERIFIED FieldClass::InitEventObserveTarget() @ 0x3d61f4..0x3d6264 (emu_load): every event of the map
// LoadMap built (+0xf494 is never cleared: the bits add up over the maps). MoveEventScript's IsUpdateEventAppear reads the bits.
void InitEventObserveTarget(Host &h, State &s) {
    for (int32_t i = 0; i < GetTotalEventCount(s); ++i) InitEventObserveTarget(s, h.EventData(i));
}

// PARITY: VERIFIED FieldClass::IsEventAppearObserved @ 0x3d1094 (emu_event)
bool IsEventAppearObserved(const State &s, int32_t mask) { return (s.observe() & mask) != 0; }

// PARITY: VERIFIED FieldClass::UpdateEventAppear() @ 0x3d10a8 (emu_event)
void UpdateEventAppear(Host &h, const State &s) {
    for (int32_t i = 0; i < GetTotalEventCount(s); ++i) {
        const bool ok = h.CheckEventAppear(h.EventData(i));
        const uint8_t *d = h.EventData(i);
        if (d[7] != 0) continue;
        const int32_t chara = h.CharaOfEventID(GetEventID(d));
        const bool shown = h.IsCharaFlags(chara, 0x4000);
        if (ok) {
            if (!shown) h.SetCharaAppear(chara);
        } else if (shown) {
            h.SetCharaHide(chara);
        }
    }
}

// PARITY: VERIFIED FieldClass::UpdateEventAppear(int, bool) @ 0x3d11b8 (emu_event)
void UpdateEventAppear(Host &h, int32_t i, bool appear) {
    const uint8_t *d = h.EventData(i);
    if (d[7] != 0) return;
    const int32_t chara = h.CharaOfEventID(GetEventID(d));
    const bool shown = h.IsCharaFlags(chara, 0x4000);
    if (appear) {
        if (!shown) h.SetCharaAppear(chara);
    } else if (shown) {
        h.SetCharaHide(chara);
    }
}

// PARITY: VERIFIED FieldClass::IsAppearEvent @ 0x3d1254 (emu_event)
bool IsAppearEvent(Host &h, const State &s, int32_t id) {
    const int32_t i = FirstIndexOf(h, s, id);
    return i >= 0 && h.CheckEventAppear(h.EventData(i));
}

// PARITY: VERIFIED FieldClass::IsAppearEventCallOnly @ 0x3d12f8 (emu_event)
bool IsAppearEventCallOnly(const uint8_t *) { return false; }

// PARITY: VERIFIED FieldClass::IsAppearEventSelect @ 0x3d1300 (emu_event)
bool IsAppearEventSelect(Host &h, const uint8_t *data) {
    return fieldtrig::CheckTrigger(h.Triggers(), fieldtrig::kEventSelect, GetEventID(data));
}

// PARITY: VERIFIED FieldClass::IsAppearEventActiveHit @ 0x3d132c (emu_event)
bool IsAppearEventActiveHit(Host &h, const uint8_t *data) {
    return fieldtrig::CheckTrigger(h.Triggers(), fieldtrig::kActiveHit, GetEventID(data));
}

// PARITY: VERIFIED FieldClass::IsAppearEventPassiveHit @ 0x3d1358 (emu_event)
bool IsAppearEventPassiveHit(Host &h, const uint8_t *data) {
    return fieldtrig::CheckTrigger(h.Triggers(), fieldtrig::kPassiveHit, GetEventID(data));
}

// PARITY: VERIFIED FieldClass::IsAppearEventAuto @ 0x3d1384 (emu_event)
bool IsAppearEventAuto(Host &h, const State &s, const uint8_t *data) {
    return IsAppearEvent(h, s, GetEventID(data));
}

// PARITY: VERIFIED FieldClass::IsAppearEventParallel @ 0x3d1430 (emu_event)
bool IsAppearEventParallel(Host &h, const State &s, const uint8_t *data) {
    return IsAppearEvent(h, s, GetEventID(data));
}

// PARITY: VERIFIED FieldClass::IsAppearEventRangeInAlways @ 0x3d1508 (emu_event)
bool IsAppearEventRangeInAlways(Host &h, const uint8_t *data) {
    return fieldtrig::CheckTrigger(h.Triggers(), fieldtrig::kRangeInAlways, GetEventID(data));
}

// PARITY: VERIFIED FieldClass::IsAppearEventRangeInSelect @ 0x3d1534 (emu_event)
bool IsAppearEventRangeInSelect(Host &h, const uint8_t *data) {
    return fieldtrig::CheckTrigger(h.Triggers(), fieldtrig::kRangeInSelect, GetEventID(data));
}

// PARITY: VERIFIED FieldClass::CheckStartEvent @ 0x3d1b14 (emu_event)
bool CheckStartEvent(Host &h, const State &s, int32_t i) {
    if (At(s, i, 0).active == 1) return false;  // already running
    const uint8_t *d = h.EventData(i);
    // Jump table @ 0x31938a over boot - 1 (8 entries).
    switch (GetEventBootCondition(h, i)) {
        case 1: return IsAppearEventSelect(h, d);
        case 2: return IsAppearEventActiveHit(h, d);
        case 3: return IsAppearEventPassiveHit(h, d);
        case 4:
        case 5: return IsAppearEvent(h, s, GetEventID(d));
        case 6: return fieldtrig::CheckTrigger(h.Triggers(), fieldtrig::kRangeInTrigger, GetEventID(d));
        case 7: return IsAppearEventRangeInAlways(h, d);
        case 8: return IsAppearEventRangeInSelect(h, d);
        default: return false;
    }
}

// PARITY: VERIFIED FieldClass::IsPlayerMoveEnd @ 0x3d0438 (emu_event)
bool IsPlayerMoveEnd(Host &h) { return fieldtrig::CheckTrigger(h.Triggers(), fieldtrig::kPlayerMoveEnd, 0); }

// PARITY: VERIFIED FieldClass::GetEventActiveState @ 0x3c2f74 (emu_event)
// 0 not shown, 1 idle, 2 a chara walking, 3 a chara whose move just ended, 4 its event running.
int32_t GetEventActiveState(Host &h, const State &s, int32_t id) {
    const fieldtrig::State &t = h.Triggers();
    auto ended = [&t](int32_t kind, int32_t param) {
        for (int32_t k = 0; k < t.count; ++k)
            if (t.e[static_cast<size_t>(k)].kind == kind && t.e[static_cast<size_t>(k)].param == param) return true;
        return false;
    };
    if (h.PlayerCharaID() == id) {
        const Chara *p = h.PlayerChara();
        if (p->w44 < p->w68) return 2;
        return ended(fieldtrig::kPlayerMoveEnd, 0) ? 3 : 1;
    }
    const uint8_t *d = h.EventData(EventIDToIndex(h, s, id));
    if (!h.CheckEventAppear(d)) return 0;
    if (CheckEventActive(h, s, id)) return 4;
    if (d[7] != 0) return 1;
    // The original scans FieldClass+0xc68 without a bound: an event with d[7] == 0 has a chara with its ID
    // (LoadMap places one per such event), so the scan stops inside the 64 slots.
    int32_t k = 0;
    while (k < kCharaMax - 1 && h.CharaAt(k)->id != id) ++k;
    const Chara *c = h.CharaAt(k);
    if (c->w44 < c->w68) return 2;
    return ended(fieldtrig::kActorMoveEnd, c->w50) ? 3 : 1;
}

// PARITY: VERIFIED FieldClass::CheckRangeEvent @ 0x3b528c (emu_event)
// Every map event with a range boot (6..8) on the player's layer that appears and covers the player's cell adds
// range_in_always; on the step's last tick also range_in_trigger, on a confirm press also range_in_select.
void CheckRangeEvent(Host &h, const State &s) {
    const Chara *p = h.PlayerChara();
    const int32_t px = p->cx, py = p->cy;
    const bool move_end = IsPlayerMoveEnd(h);
    const bool key = h.KeyTrigger(0x100020);
    for (int32_t i = 0; i < GetEventCount(s); ++i) {
        if (static_cast<uint32_t>(GetEventData(h, i)[8] - 6) > 2) continue;
        const uint8_t *d = GetEventData(h, i);
        if (h.PlayerChara()->layer != d[0x2e]) continue;
        if (!CheckEventAppear(h, i)) continue;
        if (px < d[2] || px >= d[4] + d[2]) continue;
        if (py < d[3] || py >= d[5] + d[3]) continue;
        AddRangeTrigger(h, fieldtrig::kRangeInAlways, BuffToWord(d), "range_in_always");
        if (move_end) AddRangeTrigger(h, fieldtrig::kRangeInTrigger, BuffToWord(d), "range_in_trigger");
        if (key) AddRangeTrigger(h, fieldtrig::kRangeInSelect, BuffToWord(d), "range_in_select");
    }
}

// PARITY: VERIFIED FieldClass::StartEvent @ 0x3d1d54 (emu_event)
void StartEvent(Host &h, State &s, int32_t i) {
    PushEventInfo(h, s, i, 0, GetEventBootCondition(h, i) == 5 ? 1 : 0, i, 0);
}

// PARITY: VERIFIED FieldClass::MoveEventScript @ 0x3d2608 (emu_event)
// Runs one line of `in`'s script; returns the next state (1 run on, 2 wait set, 4 called, 5 end).
int32_t MoveEventScript(Host &h, State &s, Info &in) {
    if (in.line >= h.LineCount(in.script)) return 5;
    Result &r = s.r;
    ClearResult(r);
    r.mode = 3;
    r.script = in.script;
    r.owner = in.owner;
    r.event_id = GetEventID(h.EventData(in.script));
    r.line = in.line;
    const uint8_t *line = h.Line(in.script, in.line);
    h.MoveScript(line, r);
    if (IsUpdateEventAppear(s, line[0])) UpdateEventAppear(h, s);
    // Jump table @ 0x3193ae over the mode (5 entries).
    switch (static_cast<uint32_t>(r.mode)) {
        case 0: in.line = r.if_line; break;
        case 1: in.line = r.goto_line; break;
        case 2: break;
        case 3: in.line = in.line + (g_canary ? 2 : 1); break;
        case 4: in.line = h.LineCount(in.script); break;
        default: break;
    }
    if (r.next == 1 && (r.next_force == 1 || in.parallel == 0))
        h.SetNextMode(r.next_mode, r.wait == 1 ? in.owner : 0);
    int32_t ret;
    if (r.call == 1) {
        PushEventInfo(h, s, in.owner, in.state, in.parallel, in.script, in.line);  // the caller resumes here
        PushEventInfo(h, s, in.owner, 0, in.parallel, r.call_script, r.call_line);
        ret = 4;
    } else if (r.wait == 1) {
        SetWait(GetWaitInfo(s, in.owner), r.wait_kind, r.wait_counter);
        ret = 2;
    } else {
        ret = in.line >= h.LineCount(in.script) ? 5 : 1;
    }
    ClearResult(r);
    return ret;
}

// PARITY: VERIFIED FieldClass::MoveEventWait @ 0x3d28a4 (emu_event)
bool MoveEventWait(Host &h, State &s, Info &in) {
    fieldtrig::Wait &w = GetWaitInfo(s, in.owner);
    Result &r = s.r;
    ClearResult(r);
    r.mode = 2;
    const bool busy = h.MoveWait(w, r);
    if (!busy && r.mode == 1) in.line = r.goto_line;
    return busy;
}

// PARITY: VERIFIED FieldClass::MoveEvent(int, bool) @ 0x3d23d8 (emu_event)
// Boots event `i` when its condition holds, then runs its top info until it waits, ends or the scene changes.
// `go` false: an earlier synchronous event still runs, so only a parallel one may continue. Returns `go` for the
// next event (false once a synchronous event is running).
bool MoveEvent(Host &h, State &s, int32_t i, bool go) {
    if (!h.BootLocked() && CheckStartEvent(h, s, i))
        PushEventInfo(h, s, i, 0, GetEventBootCondition(h, i) == 5 ? 1 : 0, i, 0);
    {
        const int32_t n = Count(s, i) - 1;
        if (n < 0) return go;
        Count(s, i) = n;
    }
    Info *in = &At(s, i, Count(s, i));
    in->active = 0;
    if (!go && in->parallel == 0) return false;
    if (h.IsUpdateNextSceneChange()) return go;
    for (;;) {
        // Jump table @ 0x319392 over the state (6 entries); any other state spins until the scene changes.
        switch (in->state) {
            case 0: in->state = 1; break;
            case 1: in->state = MoveEventScript(h, s, *in); break;
            case 2:
                in->state = 3;
                PushEventInfo(h, s, in->owner, 3, in->parallel, in->script, in->line);
                return in->parallel != 0 && go;
            case 3: {
                fieldtrig::Wait &w = GetWaitInfo(s, in->owner);
                ClearResult(s.r);
                s.r.mode = 2;
                const bool busy = h.MoveWait(w, s.r);
                if (!busy && s.r.mode == 1) in->line = s.r.goto_line;
                if (busy) {
                    PushEventInfo(h, s, in->owner, in->state, in->parallel, in->script, in->line);
                    return in->parallel != 0 && go;
                }
                in->state = 1;
                break;
            }
            case 4:
            case 5: {
                if (in->state == 5) {
                    if (Count(s, in->owner) < 1) return go;  // the root script ended
                } else {
                    in->state = 1;  // state 4 (a CALL pushed the caller and the callee)
                }
                // Back to the next info down (the caller, or the callee a CALL just pushed). A CALL pushes two
                // infos onto a stack it popped one from and state 5 needs a count >= 1, so the original's
                // "count == 0 -> NULL" branch (0x3d2590) is unreachable: owner is always the stack's index i.
                const int32_t c = Count(s, i);
                if (c == 0) return go;
                Count(s, i) = c - 1;
                in = &At(s, i, c - 1);
                in->active = 0;
                break;
            }
            default: break;
        }
        if (h.IsUpdateNextSceneChange()) return go;
    }
}

// PARITY: VERIFIED FieldClass::MoveEventSingle @ 0x3d2034 (emu_event)
bool MoveEventSingle(Host &h, State &s, int32_t i) { return MoveEvent(h, s, i, true); }

// PARITY: VERIFIED FieldClass::CallCommonEvent @ 0x3d1f88 (emu_event)
// Pushes a fresh root info for the first event with ID `id` (the scan re-reads the counts each step): parallel
// when its boot condition is 5, the event index as owner and script, line 0.
void CallCommonEvent(Host &h, State &s, int32_t id) {
    int32_t i = 0;
    if (GetCommonEventCount(s) + s.map_count < 1) {
        i = -1;
    } else {
        while (GetEventID(h, i) != id) {
            ++i;
            if (i >= GetCommonEventCount(s) + s.map_count) {
                i = -1;
                break;
            }
        }
    }
    PushEventInfo(h, s, i, 0, GetEventBootCondition(h, i) == 5 ? 1 : 0, i, 0);
}

// PARITY: VERIFIED FieldClass::GetResultCommonEvent @ 0x3d203c (emu_event)
// Calls event `id` and runs it at once (MoveEvent(index, true)); the answer is work variable 0
// (FieldClass+0xe9ac) as the script left it.
int32_t GetResultCommonEvent(Host &h, State &s, int32_t id) {
    CallCommonEvent(h, s, id);
    int32_t i = 0;
    if (GetCommonEventCount(s) + s.map_count < 1) {
        i = -1;
    } else {
        while (GetEventID(h, i) != id) {
            ++i;
            if (i >= GetCommonEventCount(s) + s.map_count) {
                i = -1;
                break;
            }
        }
    }
    MoveEvent(h, s, i, true);
    return h.ResultVariable();
}

// PARITY: VERIFIED FieldClass::MoveEvent() @ 0x3d2344 (emu_event)
void MoveEvent(Host &h, State &s) {
    UpdateEventAppear(h, s);
    bool go = true;
    for (int32_t i = 0; i < GetTotalEventCount(s); ++i) {
        if (h.IsUpdateNextMainMode()) break;
        go = MoveEvent(h, s, i, go);
    }
}

}  // namespace ffd::game::fieldev
