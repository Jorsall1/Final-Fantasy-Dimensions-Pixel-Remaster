// field_event.cpp -- see field_event.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: GLUE the event VM's live state around the VERIFIED MoveScript modules (field_script, field_var,
// field_charscript, field_scroll, field_fx, field_effect)

#include "game/field_event.h"
#include "game/field_fx.h"
#include "game/start_data.h"
#include "game/game_rand.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace ffd::game {

namespace {

// GetScriptCodeName @ 0x3d07b0 (table 0x3195e4).
constexpr const char *kOpNames[] = {
    "MESSAGE", "SENTENCE", "MAP_NAME", "VARIABLE", "FLAG", "empty",
    "TIMER", "MONEY_ADD", "ITEM_ADD", "EQUIP", "empty", "JOB_CHANGE",
    "empty", "ABILITY_CONTROL", "MAGIC_CONTROL", "empty", "MEMBER_HP_CONTROL", "MEMBER_MP_CONTROL",
    "MEMBER_CONDITION_CHANGE", "RECOVER", "ENTRY_SET", "empty", "PARTY_EDIT", "PARTY_SET",
    "MEMBER_ENTRY", "empty", "MEMBER_ANIME_CHANGE", "LOOK_CHARA_CHANGE", "empty", "empty",
    "empty", "CHARA_SPEED_CHANGE", "CHARA_POSITION_CHANGE", "CHARA_VISIBLE_CHANGE", "CHARA_OFFSET_X", "CHARA_OFFSET_Y",
    "CHARA_HIT_CHANGE", "EFFECT", "EFFECT_STOP", "PALETTE", "PALETTE_STOP", "PALETTE_SET",
    "FADE", "FLASH", "SHAKE", "empty", "MAP_SCROLL", "MAP_WRITE",
    "EXTRA_OBJ", "WINDOW_CLOSE", "WAIT", "empty", "BGM_FADE", "BGM_PLAY",
    "SE_PLAY", "BGM_STOP", "SE_STOP", "ENCOUNT_BGM_CHANGE", "ENCOUNT_RATIO_CHANGE", "YES_NO",
    "DIVERGE", "IF", "empty", "GOTO", "GOTO_RANDOM", "MAP_CHANGE",
    "VIEW_MODE_CHANGE", "OBLIQUE", "empty", "empty", "empty", "empty",
    "empty", "empty", "empty", "empty", "empty", "empty",
    "empty", "SHOP", "ENCOUNT", "SAVE", "WEB_CONNECT", "CERTIFY",
    "QUIT_TITLE", "GAME_CLEAR", "COMMENT", "EXIT", "empty", "empty",
    "EVENT_ANIME_CHANGE", "empty", "empty", "empty", "TELEPORT", "empty",
    "empty", "DOWNLOAD", "empty", "empty", "MAP_FLAGS_CHANGE", "IF_END",
    "CALL", "KEY_INPUT", "CHARA_ACTION", "CHARA_ACTION_WAIT", "LABEL", "VARIABLE_SET_LIST",
    "NAME_INPUT", "JOB_CONTROL", "FOG_CONTROL", "PARTY_MERGE", "MENU_FLAGS_CONTROL", "PARTY_INFO_SWAP",
    "MAP_ZOOM", "MEMBER_JOB_POINT_CONTROL", "empty", "JINGLE_PLAY", "HELP", "SOUND_WAIT",
    "MESSAGE_WAIT", "MEMBER_NAME_CHANGE", "CHARA_PARAM_CHANGE", "PARTY_MEMORY_PARAM_CONTROL", "MEMBER_LEVEL_CONTROL", "empty",
    "empty", "empty", "empty", "empty", "empty", "empty",
    "empty", "empty", "empty", "empty", "empty", "empty",
    "empty", "empty", "empty", "empty", "empty", "empty",
    "empty", "empty", "empty", "empty", "empty", "empty",
    "SCREEN_FILTER", "empty", "empty", "empty", "empty", "empty",
    "empty", "empty", "empty", "empty", "SCRIPT_SYSTEM_BUTTON_SET", "SCRIPT_SYSTEM_BUTTON_ERACE",
    "empty", "empty", "empty", "empty", "empty", "empty",
    "empty", "empty", "SCRIPT_SYSTEM_VIEW_WORLD_MAP", "SCRIPT_EQUIP_DISABLE_FLAG_SET"
};
constexpr int kOpCount = static_cast<int>(sizeof(kOpNames) / sizeof(kOpNames[0]));
static_assert(kOpCount == 0xac, "GetScriptCodeName has 0xac entries");


}  // namespace

// PARITY: ENHANCEMENT log text
const char *ScriptOpName(int op) { return op >= 0 && op < kOpCount ? kOpNames[op] : "empty"; }

// PARITY: GLUE-ADAPTER constructor
EventSystem::EventSystem() : trace_(std::getenv("FFD_TRACE_EVENTS") != nullptr) {}

// PARITY: GLUE-ADAPTER setter: the event tables and the VM's allocation (FieldClass::LoadMap's event setup: the map's events, then
// the common ones); LoadMap then runs InitEventInfo / InitEventObserveTarget.
void EventSystem::SetEvents(const std::vector<fs::EventData> *map_events, const std::vector<fs::EventData> *common) {
    map_events_ = map_events;
    common_ = common;
    index_.clear();
    if (map_events)
        for (const fs::EventData &e : *map_events) index_.push_back(&e);
    const size_t n_map = index_.size();
    if (common)
        for (const fs::EventData &e : *common) index_.push_back(&e);
    const int32_t observe = ev_.f46c[10];  // (+0xf494 is never cleared: the bits of every map so far stay)
    ev_ = fieldev::State{};
    ev_.f46c[10] = observe;
    ev_.map_count = static_cast<int32_t>(n_map);
    ev_.common_count = static_cast<int32_t>(index_.size() - n_map);
    ev_.stacks.assign(index_.size(), {});
    ev_.counts.assign(index_.size(), 0);
    ev_.waits.assign(index_.size(), {});
    fieldev::InitWaitInfo(ev_);
    track_.assign(index_.size(), {});
    booted_.clear();
}

// PARITY: GLUE-ADAPTER FieldClass::InitEventInfo (VERIFIED)
void EventSystem::InitEventInfo() { fieldev::InitEventInfo(ev_); }
// PARITY: GLUE-ADAPTER FieldClass::InitEventObserveTarget (VERIFIED) over the port's event index
void EventSystem::InitEventObserveTarget() {
    for (const fs::EventData *e : index_) fieldev::InitEventObserveTarget(ev_, e->hdr.data());
}
// PARITY: GLUE-ADAPTER FieldClass::InitEvent (VERIFIED)
void EventSystem::InitEvent() {
    map_events_ = common_ = nullptr;
    index_.clear();
    fieldev::InitEvent(ev_);
}
// PARITY: GLUE-ADAPTER FieldClass::InitFlags / InitVariables (VERIFIED)
void EventSystem::InitFlags() { fieldvar::InitFlags(vs_); }
// PARITY: GLUE-ADAPTER the VERIFIED fieldvar::InitVariables
void EventSystem::InitVariables() { fieldvar::InitVariables(vs_); }

// PARITY: GLUE-ADAPTER every stack emptied (a map change stops all scripts)
void EventSystem::Stop() {
    fieldev::InitEventInfo(ev_);
    fieldev::InitWaitInfo(ev_);
    for (Track &t : track_) t = Track{};
}

// PARITY: GLUE-ADAPTER lookup (FieldClass::EventIDToIndex @ 0x3cf778 over the port's table)
int EventSystem::EventIndex(int id) const {
    for (size_t i = 0; i < index_.size(); ++i)
        if (index_[i]->id() == id) return static_cast<int>(i);
    return -1;
}

// PARITY: GLUE-ADAPTER lookup
const fs::EventData *EventSystem::FindEvent(int id) const {
    for (const auto *list : {map_events_, common_}) {
        if (!list) continue;
        for (const fs::EventData &e : *list)
            if (e.id() == id) return &e;
    }
    return nullptr;
}

// PARITY: GLUE-ADAPTER accessor (logs)
int EventSystem::running_id() const {
    for (size_t i = 0; i < index_.size(); ++i) {
        if (ev_.counts[i] < 1) continue;
        const fieldev::Info &root = ev_.stacks[i][0];
        if (root.parallel == 0 && root.active == 1) return index_[i]->id();
    }
    return -1;
}

// The host of the verified flag / variable / reference functions (game/field_var.cpp): GameClass::_sprintf prints
// each distinct message once, GameClass::Rand, the reference kinds the port answers elsewhere (EventSystem's
// GetReference* helpers, then FieldScene::ScriptReference), the encount table and MEMBER_ANIME_CHANGE's calls.
// PARITY: GLUE-ADAPTER adapter
struct EventSystem::VarHost : fieldvar::Host {
    const EventSystem &e;
    explicit VarHost(const EventSystem &es) : e(es) {}
    EventSystem &M() const { return const_cast<EventSystem &>(e); }
    void Sprintf(const char *fmt, const std::vector<int32_t> &ints, const char *str) override {
        // GameClass::_sprintf: the debug log (each distinct message once).
        std::string out;
        size_t k = 0;
        for (const char *p = fmt; *p; ++p) {
            if (p[0] == '%' && (p[1] == 'd' || p[1] == 's')) {
                out += p[1] == 'd' ? (k < ints.size() ? std::to_string(ints[k++]) : std::string("?"))
                                   : std::string(str ? str : "(null)");
                ++p;
            } else if (*p != '\n') {
                out += *p;
            }
        }
        if (e.logged_lines_.insert(out).second) std::printf("event: %s\n", out.c_str());
    }
    int32_t Rand(int32_t n) override { return GameRand(n); }
    int32_t Sub(int kind, int32_t a, int32_t b, int32_t c) const { return e.SubReference(kind, a, b, c); }
    int32_t GetReferenceChara(int32_t a, int32_t b, int32_t c) override { return Sub(4, a, b, c); }
    int32_t GetReferenceParty(int32_t a, int32_t b, int32_t c) override { return Sub(5, a, b, c); }
    int32_t GetReferenceEvent(int32_t a, int32_t b, int32_t c) override { return Sub(6, a, b, c); }
    int32_t GetReferenceItem(int32_t a, int32_t b, int32_t c) override { return Sub(7, a, b, c); }
    int32_t GetReferenceBattle(int32_t a, int32_t b, int32_t c) override { return Sub(8, a, b, c); }
    int32_t GetReferenceEtc(int32_t a, int32_t b, int32_t c) override { return Sub(11, a, b, c); }
    int32_t GetReferenceMapPosition(int32_t a, int32_t b, int32_t c) override { return Sub(14, a, b, c); }
    int32_t GetReferenceMap(int32_t a, int32_t b, int32_t c) override { return Sub(17, a, b, c); }
    // [FieldClass+0xac8] + 4 i: the map's encount records, 6 words each (FieldScene::ScriptReference kind 18).
    int32_t EncountWord(int32_t i) override {
        int v = 0;
        if (i >= 0 && e.host_) e.host_->ScriptReference(18, i / 6, i % 6, 0, &v);
        return v;
    }
    void SetMemberLook(int32_t member, uint8_t b9, int16_t b6) override {
        if (e.host_) e.host_->ScriptSetMemberLook(member, b9, b6);
    }
    int32_t GetMemberNo(int32_t member) override { return party::GetMemberNo(e.PartyTable(), member); }
    int32_t GetControlMemberPos() override { return e.host_ ? e.host_->ScriptControlMemberPos() : 0; }
    int32_t GetPartyMemberID(int32_t pos) override { return party::GetPartyMemberID(e.PartyTable(), pos); }
    void InitControlMember() override {
        if (e.host_) e.host_->ScriptInitControlMember();
    }
};

// PARITY: GLUE-ADAPTER GameClass::Rand @ 0x3ec754 forwarder
int EventSystem::Rand(int n) {
    // GameClass::Rand @ 0x3ec754 (shared with the battle, game_rand.h).
    return GameRand(n);
}

// PARITY: GLUE-ADAPTER forwarder to the verified fieldvar::GetVariable @ 0x3cc3bc (game/field_var.cpp)
int EventSystem::GetVariable(int type, int index) const {
    VarHost h(*this);
    return fieldvar::GetVariable(h, vs_, type, index);
}

// PARITY: GLUE-ADAPTER forwarder to the verified fieldvar::SetVariable @ 0x3cc524 (game/field_var.cpp)
void EventSystem::SetVariable(int type, int index, int value) { fieldvar::SetVariable(vs_, type, index, value); }

// PARITY: GLUE-ADAPTER forwarder to the verified fieldvar::IsFlagEnabled @ 0x3cc634 (game/field_var.cpp)
bool EventSystem::GetFlag(int type, int index) const {
    VarHost h(*this);
    return fieldvar::IsFlagEnabled(h, vs_, type, index);
}

// PARITY: GLUE-ADAPTER forwarder to the verified fieldvar::SetFlag @ 0x3cc284 (game/field_var.cpp)
void EventSystem::SetFlagBit(int type, int index, bool on) { fieldvar::SetFlag(vs_, type, index, on); }

// PARITY: GLUE-ADAPTER forwarder: the reference kinds GetReference tail-calls (4 chara, 5 party, 6 event, 7 item, 8 battle,
// 11 etc, 14 map position, 17 map) -- VERIFIED in game/field_ref.cpp (Milestone 102), answered by the field scene
// (FieldScene::ScriptReference) on its live state.
int EventSystem::SubReference(int kind, int a, int b, int c) const {
    int v = 0;
    if (host_ && host_->ScriptReference(kind, a, b, c, &v)) return v;
    if (unsupported_logged_.insert(0x1000 + kind * 64 + (b & 63)).second)
        std::printf("event: GetReference kind %d (target %d type %d index %d) without a field scene -> 0\n", kind, a, b, c);
    return 0;
}

// PARITY: ENHANCEMENT --audit-events tooling: every kind GetReference reaches is ported (Milestone 102: the
// tail-called kinds are VERIFIED, game/field_ref.cpp); the others are GetReference's own range error (log, 0).
bool EventSystem::ReferenceModelled(int kind, int type, int index, bool type_var, bool index_var) {
    (void)kind;
    (void)type;
    (void)index;
    (void)type_var;
    (void)index_var;
    return true;
}

// PARITY: GLUE-ADAPTER forwarder to the verified FieldClass::CheckEventAppear(char *) @ 0x3d07e8 (game/field_ref.cpp), run by
// the field scene on its live state.
bool EventSystem::CheckAppear(const fs::EventData &e) const {
    return host_ ? host_->ScriptCheckEventAppear(e.hdr.data()) : false;
}

// PARITY: ENHANCEMENT the port's old save files (game/save_live.cpp ConvertOldSaves)
void EventSystem::Load(const Snapshot &in) {
    if (in.has_region) {
        std::copy(in.region.begin(), in.region.end(), vs_.m.begin());
        vs_.sys_flags = in.sys_flags;
        vs_.dc36 = in.dc36;
    } else {  // format <= 8: the by-index view into the current group's banks
        for (int t = 0; t <= 4; ++t) {
            for (int i = 0; i < fieldvar::GetVariableSize(t); ++i)
                fieldvar::SetVariable(vs_, t, i, in.vars[static_cast<size_t>(t)][static_cast<size_t>(i)]);
            for (int w = 0; w < fieldvar::GetFlagSize(t); ++w)
                fieldvar::SetFlagValue(vs_, t, w, static_cast<int32_t>(in.flags[static_cast<size_t>(t)][static_cast<size_t>(w)]));
        }
        vs_.sys_flags = in.flags[5][0];
    }
    names_ = in.names;
    inv_.degeon = in.dungeon_return;
    words_.bgm = in.current_bgm;
    inv_.jobs = in.jobs;
    inv_.bag = in.has_bags ? std::clamp(in.bag_no, 0, kGroups - 1) : 0;
    for (size_t b = 0; b < in.bags.size(); ++b) {
        const bool cur = static_cast<int>(b) == inv_.bag;  // (the bag in use has its own copy in the format)
        const Snapshot::Bag none;
        const Snapshot::Bag &g = in.has_bags ? in.bags[b] : none;
        const auto &items = cur ? in.items : g.items;
        inv_.money[b] = cur ? in.money : g.money;
        inv_.magic[b] = cur ? in.global_magic : g.global_magic;
        inv_.ability[b] = cur ? in.global_ability : g.global_ability;
        std::copy(items.begin(), items.begin() + fieldscript::kItems, inv_.count[b].begin());
        inv_.order[b].fill(0);  // (the order lists are not in the port's format: by id)
        size_t n = 0;
        for (int32_t id = 1; id < fieldscript::kItems; ++id)
            if (inv_.count[b][static_cast<size_t>(id)] > 0) inv_.order[b][n++] = id;
    }
    if (in.has_bags) {
        party_slots_.fill(-1);
        for (int g = 0; g < kGroups; ++g)
            for (int i = 0; i < kPartySlots; ++i)
                party_slots_[static_cast<size_t>(g * party::kSlots + i)] = in.rosters[static_cast<size_t>(g)][static_cast<size_t>(i)];
        party_no_ = std::clamp(in.party_no, 0, kGroups - 1);
        for (size_t k = 0; k < entry_.size(); ++k) entry_[k] = static_cast<uint8_t>(in.entry_mask >> (8 * k));
        inv_.memory = in.memory;
    } else {  // format <= 6: one bag / roster (the current one)
        party_slots_.fill(-1);
        party_no_ = 0;
        entry_.fill(0);
        inv_.memory = {{10, 10, 10, 10, 10}};
    }
    for (int i = 0; i < kPartySlots; ++i) SetPartySlot(i, in.party[static_cast<size_t>(i)]);
    Stop();
    booted_.clear();
}

// PARITY: GLUE-ADAPTER start::InitGameDataWords (VERIFIED, emu_start) -> the event system's state; the GameState words (party
// table, money, the party-wide bits, the fixed stats) are start::InitGameData's (VERIFIED) on the records
void EventSystem::NewGame(const start::StartWords &w) {
    start::GameWords gw;
    // (+0x169cc, field_constant.dat +0x11e, is the field's own: FieldClass::SetCharaScript reads it there)
    start::InitGameDataWords(gw, w, 0, start::NewGameHost{});
    // GameState part (InitGameData @ 0x3dfc94..0x3dfd78 / 0x3dfe9c / 0x3dfef0..0x3dff1c): party slots -1, party 0 slot 0
    // = the start member, party 1 slot 0 = the second party's, bag / party in use, money 0, the party-wide bits 0, the fixed stats 10.
    party_slots_.fill(-1);
    party_slots_[0] = w.start_member;
    party_slots_[party::kSlots] = w.party1_member;
    inv_ = {};
    words_ = {};
    inv_.bag = std::clamp(w.bag, 0, kGroups - 1);
    party_no_ = w.party;
    // GameWords: the three bags' counts (+0x21734 + k * 0xa00, by item id), the entry bits +0x2172c, flag type 5
    // +0x1a174, MENU_FLAGS +0x3447c.
    for (size_t k = 0; k < inv_.count.size(); ++k)
        for (size_t id = 0; id < fieldscript::kItems; ++id) {
            inv_.count[k][id] = gw.I32(0x21734 + static_cast<uint32_t>(k * 0xa00 + 4 * id));
            inv_.order[k][id] = gw.I32(0x23534 + static_cast<uint32_t>(k * 0xa00 + 4 * id));
        }
    for (size_t k = 0; k < 3; ++k) entry_[k] = gw.At(0x2172c)[k];
    for (auto &n : names_) n.clear();
    // InitGameData @ 0x3dfe54: FieldClass::InitFlagAndVariableOfStart (every group).
    fieldvar::InitFlagAndVariableOfStart(vs_);
    vs_.sys_flags = static_cast<uint32_t>(gw.I32(0x1a174));
    vs_.menu_flags = static_cast<uint32_t>(gw.I32(0x3447c));
    // ReadStartData @ 0x3e0680..0x3e0690: GameClass+0x21524 |= 2 (job 1 learned).
    inv_.jobs[0] = 2;
}

// PARITY: GLUE-ADAPTER accessor
const std::string &EventSystem::MemberName(int member) const {
    static const std::string kNone;
    return member >= 0 && member < kMaxMembers ? names_[static_cast<size_t>(member)] : kNone;
}

// PARITY: GLUE-ADAPTER accessor
void EventSystem::SetMemberName(int member, const std::string &name) {
    if (member >= 0 && member < kMaxMembers) names_[static_cast<size_t>(member)] = name.substr(0, 0x2f);
}

// PARITY: GLUE-ADAPTER accessor
void EventSystem::SetPartySlot(int slot, int member) {
    if (slot >= 0 && slot < party::kSlots) party::SetPartyMemberID(PartyTable(), slot, member);
}

// PARITY: GLUE-ADAPTER accessor
int EventSystem::PartySlot(int slot) const {
    return slot >= 0 && slot < party::kSlots ? party::GetPartyMemberID(PartyTable(), slot) : -1;
}

// PARITY: GLUE-ADAPTER accessor
int EventSystem::ItemCount(int item) const {
    return item >= 0 && item < fieldscript::kItems ? inv_.count[static_cast<size_t>(inv_.bag)][static_cast<size_t>(item)] : 0;
}

// PARITY: ENHANCEMENT --start-event (tests)
bool EventSystem::Start(int id, int line, const char *why, bool async, bool quiet) {
    const int i = EventIndex(id);
    if (i < 0) {
        std::printf("event: start %d (%s): no such event\n", id, why);
        return false;
    }
    if (ev_.counts[static_cast<size_t>(i)] > 0) return false;
    (void)async;  // StartEvent: parallel = boot condition 5
    const int32_t parallel = index_[static_cast<size_t>(i)]->boot() == static_cast<int>(fs::BootCondition::Parallel) ? 1 : 0;
    // PushEventInfo(i, 0, parallel, i, line) onto the empty stack (StartEvent's push with the port's start line).
    ev_.stacks[static_cast<size_t>(i)][0] = {1, i, ev_.map_count <= i ? 1 : 0, 0, parallel, i, line};
    ev_.counts[static_cast<size_t>(i)] = 1;
    Track &t = track_[static_cast<size_t>(i)];
    t.why = why;
    t.quiet = quiet;
    return true;
}

// PARITY: VERIFIED FieldClass::CheckSyncEventActive @ 0x3d051c (game/field_eventvm.cpp)
bool EventSystem::Running() const { return fieldev::CheckSyncEventActive(ev_); }

// PARITY: ENHANCEMENT --audit-events tooling
EventSystem::OpSupport EventSystem::Support(int op) {
    // tools/check_op_support.py: every case of MoveScriptMain / the other modules is in one table. Stub = handled, but
    // the live call it makes has no effect yet (logged "accepted (...)").
    static constexpr uint8_t kHandled[] = {0x00, 0x01, 0x02, 0x03, 0x04, 0x06, 0x07, 0x08, 0x09, 0x0b, 0x0d, 0x0e, 0x10, 0x11, 0x12, 0x13, 0x14, 0x16, 0x17, 0x18, 0x1a, 0x1b, 0x1f, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x2b, 0x2c, 0x2e, 0x2f, 0x30, 0x31, 0x32, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x3b, 0x3c, 0x3d, 0x3f, 0x40, 0x41, 0x42, 0x43, 0x4f, 0x50, 0x51, 0x54, 0x55, 0x56, 0x57, 0x5a, 0x5e, 0x61, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6a, 0x6b, 0x6c, 0x6d, 0x6e, 0x6f, 0x70, 0x71, 0x72, 0x73, 0x74, 0x75, 0x78, 0x79, 0x7a, 0x7b, 0x7c, 0x96, 0xaa, 0xab};
    static constexpr uint8_t kStub[] = {0x52, 0x53, 0x76, 0x77, 0xa0, 0xa1};
    for (uint8_t h : kHandled)
        if (h == op) return OpSupport::Handled;
    for (uint8_t h : kStub)
        if (h == op) return OpSupport::Stub;
    return OpSupport::Missing;
}

// PARITY: ENHANCEMENT --audit-events tooling
void EventSystem::Unsupported(int op) {
    if (unsupported_logged_.insert(op).second)
        std::printf("event: opcode 0x%02x %s not reconstructed yet (skipped)\n", op, ScriptOpName(op));
}

// PARITY: GLUE-ADAPTER adapter: MoveScript VARIABLE / FLAG / MEMBER_ANIME_CHANGE / IF / VARIABLE_SET_LIST /
// MENU_FLAGS_CONTROL run the verified fieldvar::MoveScriptVar (game/field_var.cpp) on the flag / variable region, the
// +0xf46c words and the result block (the line is zero-padded: the port's lines end at their last byte).
bool EventSystem::ExecVar(const std::vector<uint8_t> &l, fieldev::Result &r) {
    std::vector<uint8_t> line(l);
    line.resize(l.size() + 64, 0);
    int32_t reg[17] = {r.script, r.owner, r.event_id, r.line, r.mode, r.goto_line, r.if_line, r.call,
                       r.call_script, r.call_line, r.r450, r.wait, r.wait_kind, r.wait_counter, r.next,
                       r.next_mode, r.next_force};
    VarHost h(*this);
    fieldvar::MoveScriptVar(h, vs_, line.data(), reg, ev_.f46c.data());
    r.mode = reg[4];
    r.goto_line = reg[5];
    r.if_line = reg[6];
    return true;
}

namespace {
// Wait kind 20 (the menu scenes, trigger 0x20100): what the port's own pages wait for, by opcode.
constexpr int kMenuWait = 20;
}  // namespace

// The host of the verified MoveScriptMain (game/field_script.cpp): the message / choice / sound / party / member /
// palette calls on the event system, the verified party functions and the field scene.
// PARITY: GLUE-ADAPTER
struct EventSystem::ScriptHost final : fieldscript::Host {
    EventSystem &e;
    EventHost &host;
    const uint8_t *line;
    fieldev::Result &r;
    ScriptHost(EventSystem &es, EventHost &h, const uint8_t *l, fieldev::Result &res) : e(es), host(h), line(l), r(res) {}
    // YES_NO / DIVERGE: the calls up to StartMessageSelect, handed to the scene as one question.
    bool yes_no = false;
    int q_src = 0, q_id = 0, q_pos = 0, q_init = 0, q_ret = 0;
    std::vector<int> labels, lines;

    int32_t Var(int32_t i) override { return e.GetVariable(2, i); }
    uint8_t *Member(int32_t m) override { return host.MemberRecord(m); }
    int32_t MemberCount() override { return host.MemberCount(); }
    party::Table Party() override { return e.PartyTable(); }
    const uint8_t *Item(int32_t id) override { return host.ItemRecord(id); }
    const uint8_t *Levels() override { return host.LevelRecords(); }
    int32_t CharaWord(int32_t k, int32_t off) override { return host.PaletteCharaWord(k, off); }
    int32_t ChipImage(int32_t k) override { return host.PaletteChipImage(k); }

    int32_t Call(fieldscript::Fn f, std::initializer_list<int32_t> args) override {
        namespace fs_ = fieldscript;
        std::array<int32_t, 9> a{};
        std::copy(args.begin(), args.end(), a.begin());
        party::Members &pm = host.PartyMembers();
        const party::Table t = e.PartyTable();
        switch (f) {
            case fs_::kSprintf: {  // GameClass::_sprintf: the debug log (each distinct message once)
                static constexpr const char *kText[5] = {
                    "MoveScript() invalid param. code=%d", "MoveScript() error equip. member-_id=%d",
                    "MoveScript() error job-change. member-_id=%d", "GetCharaData() invalid member. charaID=%d type=%d",
                    "MoveScript() error job-change. job-_id=%d"};
                char buf[96];
                std::snprintf(buf, sizeof buf, kText[a[0]], a[1], a[2]);
                if (e.logged_lines_.insert(buf).second) std::printf("event: %s\n", buf);
                if (a[0] == 4) std::printf("event: JOB_CHANGE job %d not learned\n", a[1]);
                return 0;
            }
            case fs_::kRand: return e.Rand(a[0]);
            case fs_::kReserveBGM: host.ScriptSound(a[0] == 0 ? kOpBgmStop : kOpBgmPlay, a[0]); return 0;
            case fs_::kReserveJINGLE: host.ScriptSound(kOpJinglePlay, a[0]); return 0;
            case fs_::kReserveSE: host.ScriptSound(a[0] == 0 ? kOpSeStop : kOpSePlay, a[0]); return 0;
            case fs_::kBGMFadeSet: host.ScriptSound(kOpBgmFade, a[0], a[1]); return 0;
            case fs_::kSetMessage: {
                EventHost::MessageArgs m;
                m.src = a[0], m.id = a[1], m.pos = a[2], m.auto_ticks = a[3], m.speed = a[4], m.align = a[5];
                m.flags = a[6];
                m.speed_const = a[7] != 0, m.keep = a[8] != 0;
                host.ScriptMessage(m);
                return 0;
            }
            case fs_::kScriptSentence: return host.ScriptSentence(line) ? 1 : 0;
            case fs_::kSetMessageYesNo: yes_no = true, q_src = a[0], q_id = a[1], q_pos = a[2]; return 0;
            case fs_::kSetMessageDiverge: q_pos = a[0]; return 0;
            case fs_::kSetDivergeInfo: q_init = a[1], q_ret = a[3]; return 0;
            case fs_::kSetDivergeParam:
                if (a[1] != -1 && !yes_no) labels.push_back(a[1]);
                lines.push_back(a[2]);
                return 0;
            case fs_::kStartMessageSelect:
                if (yes_no) host.ScriptYesNo(q_src, q_id, q_pos, q_init, q_ret, lines);
                else host.ScriptDiverge(q_pos, q_ret, labels, lines);
                return 0;
            case fs_::kIsMessageActive: return host.MessageBusy() ? 1 : 0;
            case fs_::kSetMessageNextMode: host.ScriptWindowClose(); return 0;
            case fs_::kSetMapChangeSelect:
                host.ScriptMapChange(a[0], a[1], a[2], a[3], a[4]);
                e.halt_ = true;
                return 0;
            case fs_::kEventIDToIndex: {
                const int i = e.EventIndex(a[0]);
                if (i < 0) std::printf("event: CALL %d: no such event\n", a[0]);
                return i;
            }
            case fs_::kIsEventActorActionActive: return host.CharaActionBusy(a[0]) ? 1 : 0;
            case fs_::kScriptEncount: host.ScriptEncount(line); return 0;
            case fs_::kSetMenuNameInput: host.ScriptNameInput(a[0], a[1], a[2], a[3]); return 0;
            case fs_::kSetEncountEffect: host.ScriptEncountEffect(a[0], a[1]); return 0;
            case fs_::kMemberName: {  // GetMessageData + __strcpy_chk(member + 0, text, 0x30)
                if (a[0] >= 0 && a[0] < kMaxMembers) {
                    std::string name = host.MessageText(a[1]);
                    if (name.size() > 0x2f) name.resize(0x2f);
                    e.names_[static_cast<size_t>(a[0])] = name;
                }
                return 0;
            }
            case fs_::kInitEntryPartyMember: party::InitEntryPartyMember(t); return 0;
            case fs_::kAddEntryPartyMember: party::AddEntryPartyMember(t, pm, a[0]); return 0;
            case fs_::kRemovePartyMember: party::RemovePartyMember(t, pm, a[0]); return 0;
            case fs_::kSetPartyMember: party::SetPartyMember(t, pm, a[0], a[1], a[2]); return 0;
            case fs_::kPartyMemberAway: party::PartyMemberAway(t, pm); return 0;
            case fs_::kSetUsePartyNumber:
                // (n >= 3 addresses the money words as a party in the original; no shipped line does)
                if (a[0] >= 0 && a[0] < kGroups) party::SetUsePartyNumber(t, a[0]);
                return 0;
            case fs_::kInitControlMember: host.ScriptInitControlMember(); return 0;
            case fs_::kLearnMagicGlobal: e.LearnMagicGlobal(a[0]); return host.ScriptGameCall(f, a);  // (T185: the scene's ENHANCEMENT after it)
            case fs_::kForgetMagicGlobal:
                if (a[0] >= 0) gmain::ForgetMagicGlobal(e.inv_.magic[0].data(), e.inv_.bag, a[0]);
                return 0;
            case fs_::kLearnJob: {
                // (Milestone 164: tools/t33_learn.py's canary -- the jobs a script gives are dropped; the trace and the Job page must see it)
                static const bool canary = std::getenv("FFD_LEARN_CANARY") != nullptr;
                if (!canary) e.LearnJob(a[0]);
                return 0;
            }
            case fs_::kForgetJob:
                if (a[0] >= 0 && a[0] <= 0x13) gmain::ForgetJob(e.inv_.jobs.data(), a[0]);
                return 0;
            case fs_::kIsLearnJob: return e.JobLearned(a[0]) ? 1 : 0;
            // The member / menu / palette functions run in the field scene on the live records.
            case fs_::kAddJp: case fs_::kLearnMagic: case fs_::kChangeJob: case fs_::kEquip: case fs_::kUnEquip:
            case fs_::kSetJobStatus: case fs_::kInitAbilitySlot: case fs_::kSetMemberEquipStatus: case fs_::kIsImgWorkSet:
            case fs_::kPalChange: case fs_::kPalIsChange: case fs_::kPalPause: case fs_::kPalRestart:
            case fs_::kPalOriginal: case fs_::kPalReset: return host.ScriptGameCall(f, a);
            // ReadString / SetConnect / SetConnectCertify: WEB_CONNECT, CERTIFY and DOWNLOAD are the Android side's (every
            // chapter ships in the local main.obb).
            case fs_::kAddScriptButton:
                host.ScriptButtonSet(a[0], a[1], a[2], {a[3], a[4], a[5], a[6]}, a[7] != 0, a[8] != 0);
                return 0;
            case fs_::kRemoveScriptButton: host.ScriptButtonErase(a[0]); return 0;
            case fs_::kSetHelpDialog: host.ScriptHelp(a[0], a[1], a[2] != 0); return 0;
            case fs_::kReadString: case fs_::kSetConnect: case fs_::kSetConnectCertify:
                if (e.unsupported_logged_.insert(0x2000 + line[0]).second)
                    std::printf("event: opcode 0x%02x %s accepted (no field effect yet)\n", line[0], ScriptOpName(line[0]));
                return 0;
        }
        return 0;
    }
};

// PARITY: GLUE-ADAPTER the verified fieldscript::AddItem on the bag in use (an id outside the table does nothing)
void EventSystem::AddItem(int item, int count) {
    if (item < 0 || item >= fieldscript::kItems || !host_) return;
    fieldev::Result none;
    ScriptHost h(*this, *host_, nullptr, none);
    fieldscript::AddItem(h, inv_, item, count);
}

// T154 (Milestone 217, tests: FFD_START_BAGS) "b<n>" SetUseItemBagNo, "m<id>" the bag in use learns a skill, "g" PARTY_MERGE's
// MargePartyData, space-separated, in order: each party's own learnt list, and the merged one.
// PARITY: GLUE-ADAPTER the verified fieldscript calls for a test's start
void EventSystem::StartBags(const char *ops) {
    if (!host_) return;
    fieldev::Result none{};
    ScriptHost h(*this, *host_, nullptr, none);
    for (const char *p = ops; *p; ++p) {
        if (*p == 'b') fieldscript::SetUseItemBagNo(inv_, std::clamp(std::atoi(p + 1), 0, kGroups - 1));
        else if (*p == 'm') LearnMagicGlobal(std::atoi(p + 1));
        else if (*p == 'g') fieldscript::MargePartyData(h, inv_);
    }
    std::printf("event: test bags: bag %d in use\n", inv_.bag);
}

// PARITY: GLUE-ADAPTER LoadMap @ 0x3b2348: FieldClass::InitPaletteChange (VERIFIED, emu_script) on the live targets
void EventSystem::InitPaletteChange() {
    if (!host_) return;
    fieldev::Result none{};
    ScriptHost h(*this, *host_, nullptr, none);
    fieldscript::Ctx c{h, words_, inv_};
    fieldscript::InitPaletteChange(c);
}

// One line of the current script: the opcode families' verified handlers, then the port's waits for the wait kinds
// whose triggers its scenes do not add yet.
// PARITY: GLUE-ADAPTER dispatch to the VERIFIED MoveScript modules
bool EventSystem::Exec(EventHost &host, const std::vector<uint8_t> &l) {
    fieldev::Result &r = *res_;  // MoveEventScript set mode 3 (next line)
    std::array<uint8_t, 0x200> line{};
    std::copy(l.begin(), l.begin() + static_cast<std::ptrdiff_t>(std::min(l.size(), line.size())), line.begin());
    const int op = line[0];
    // The wait / next-mode words a handler leaves (+0xf454..+0xf468). The next-mode request goes to SetNextMode: main_wait /
    // main_select (0x201xx), the battle pause (ENCOUNT), the scene pause (SOUND_WAIT 0x60000, MESSAGE_WAIT 1 0x60001: a chest's message), the menu pause's pages (PARTY_EDIT, SHOP,
    // NAME_INPUT, HELP, SAVE, GAME_CLEAR's save, VIEW_WORLD_MAP: 0x30001..7; Milestones 112 / 113), the end (QUIT_TITLE). The connect
    // pause (DOWNLOAD 0x50000) asks whether the next scenario is owned: here it always is (MoveConnectCertify's live answer).
    const auto next = [&](const int32_t *w) {
        const bool menu = (static_cast<uint32_t>(w[1]) >> 4) == 0x3000;
        const bool ours = menu || (w[1] == 0x40000 && op == kOpEncount) || (static_cast<uint32_t>(w[1]) >> 4) == 0x6000 || w[1] == 0x50000 ||
                          (w[1] == 0x100000 && op == kOpQuitTitle);
        if (w[0] != 1 || (!ours && (static_cast<uint32_t>(w[1]) >> 8) != 0x201)) return;
        r.next = 1;
        r.next_mode = w[1];
        r.next_force = w[2];
    };
    const auto take = [&](const int32_t *rw) {
        if (rw[0] == 1) TriggerWait(rw[1], rw[2]);
        next(rw + 3);
        return rw[0] != 1;
    };
    int32_t rw[6] = {0, 0, 0, 0, 0, 0};
    switch (op) {
        case kOpVariable: case kOpFlag: case kOpMemberAnimeChange: case kOpIf: case kOpVariableSetList:
        case kOpMenuFlagsControl: return ExecVar(l, r);
        case kOpLookCharaChange: case kOpCharaSpeedChange: case kOpCharaPositionChange: case kOpCharaVisibleChange:
        case kOpCharaOffsetX: case kOpCharaOffsetY: case kOpCharaHitChange: case kOpCharaAction: case kOpCharaParamChange:
        case kOpEventAnimeChange: case kOpMapWrite: case kOpMapFlagsChange: case kOpQuitTitle: case kOpGameClear:
            host.ScriptCharaRecords(line.data(), r.event_id, ev_.f46c.data(), rw);
            if (op != kOpQuitTitle && op != kOpGameClear) return true;
            std::printf("event: %s\n", op == kOpGameClear ? "GAME_CLEAR (the cleared scenario's save)" : "QUIT_TITLE");
            return take(rw);
        case kOpMapScroll: case kOpViewModeChange: case kOpOblique: case kOpMapZoom:
            host.ScriptScroll(line.data(), rw);
            return rw[1] == 19 || rw[1] == 21 ? take(rw) : true;
        case kOpFade: case kOpFlash: case kOpShake: host.ScriptFx(line.data(), rw); return take(rw);
        case kOpEffect: case kOpEffectStop: host.ScriptEffect(line.data(), rw); return take(rw);
        case kOpRecover: host.ScriptRecover(static_cast<int8_t>(line[1])); return true;  // ldrsb [x20, #1]
        default: break;
    }
    if (Support(op) == OpSupport::Missing) Unsupported(op);
    ScriptHost sh(*this, host, line.data(), r);
    std::copy(ev_.f46c.begin(), ev_.f46c.begin() + 10, words_.param.begin());
    int32_t res[17];
    std::memcpy(res, &r, sizeof res);
    res[11] = res[14] = 0;
    const fieldscript::Words before = words_;
    fieldscript::Ctx c{sh, words_, inv_};
    fieldscript::MoveScriptMain(c, line.data(), res);
    std::copy(words_.param.begin(), words_.param.end(), ev_.f46c.begin());
    const int32_t wait[3] = {res[11], res[12], res[13]};
    next(res + 14);
    r.mode = res[4], r.goto_line = res[5], r.if_line = res[6];
    r.call = res[7], r.call_script = res[8], r.call_line = res[9], r.r450 = res[10];
    if (r.call == 1 && r.call_script < 0) r.call = 0;  // GLUE: the original would run index -1's (unallocated) table
    if (words_.fog != before.fog || op == kOpFogControl) host.ScriptFogColor(static_cast<uint32_t>(words_.fog));
    if (op == kOpScreenFilter)  // (drawn from the words: DrawScreenFilter)
        std::printf("event: screen filter %d colour %08x\n", words_.filter_mode, static_cast<unsigned>(words_.filter_color));
    LogScript(host, line.data());
    if (wait[0] != 1) return true;
    if (op == kOpDownload) std::printf("event: DOWNLOAD (the scenario is here: chapter data in main.obb)\n");
    TriggerWait(wait[1], wait[2]);  // (Milestone 116: every wait is the verified MoveWait's, the choices and MESSAGE_WAIT too)
    return false;
}

// The log lines of the lines that change the party, the bags or the members (the replays read them).
// PARITY: ENHANCEMENT log lines (observer)
void EventSystem::LogScript(EventHost &host, const uint8_t *l) {
    const int op = l[0];
    const auto name = [&] { return ScriptOpName(op); };
    switch (op) {
        case kOpMagicControl: case kOpAbilityControl: case kOpJobControl: {
            const int id = op == kOpMagicControl ? static_cast<int16_t>((l[2] << 8) | l[3]) : l[2];
            const int flags = op == kOpMagicControl ? l[4] : l[3];
            if (op != kOpJobControl && !(flags & 2))
                std::printf("event: member %d %s %s %d\n", l[1], flags & 1 ? "learns" : "forgets",
                            op == kOpMagicControl ? "magic" : "ability", id);
            std::printf("event: %s %s %d%s\n", name(), flags & 1 ? "learn" : "forget", id,
                        op == kOpJobControl ? "" : (flags & 2) ? " (party-wide)" : "");
            return;
        }
        case kOpMemberEntry: {
            const int m = words_.param[0];
            const bool ok = static_cast<unsigned>(m) < 0x18;
            std::printf("event: member %d %s (party %d %d %d %d %d), row %d\n", m, words_.param[1] ? "joins" : "leaves",
                        PartySlot(0), PartySlot(1), PartySlot(2), PartySlot(3), PartySlot(4), ok ? host.PartyMembers().Row(m) : 0);
            return;
        }
        case kOpMemberLevelControl:
            for (int s = 0; s < 8; ++s) {
                const int m = l[1] & 1 ? PartySlot(s) : l[1] & 4 ? GetVariable(2, l[2]) : l[2];
                if (static_cast<unsigned>(m) < 0x18)
                    std::printf("event: member %d level -> %d\n", m, static_cast<int8_t>(host.MemberRecord(m)[0x114]) + 1);
                if (!(l[1] & 1)) return;
            }
            return;
        case kOpMemberConditionChange:
        case kOpMemberHpControl:
        case kOpMemberMpControl:
            for (int s = 0; s < 8; ++s) {
                const int m = PartySlot(s);
                if (m < 0 || (!(l[1] & 1) && m != l[2])) continue;
                const uint8_t *p = host.MemberRecord(m);
                const auto w = [p](size_t o) { int32_t v; std::memcpy(&v, p + o, 4); return v; };
                std::printf("event: %s member %d: HP %d MP %d condition 0x%x\n", name(), m, w(0x118), w(0x11c),
                            static_cast<unsigned>(w(0x120)));
            }
            return;
        case kOpPartyMemoryParamControl:
            for (int s = 0; s < 5; ++s)
                if ((l[1] & 1) || s == (l[1] & 4 ? GetVariable(2, l[2]) : l[2]))
                    std::printf("event: memory %d = %d\n", s, inv_.memory[static_cast<size_t>(s)]);
            return;
        case kOpPartyMerge: std::printf("event: PARTY_MERGE -> bag 0, %d gil\n", money()); return;
        case kOpPartyInfoSwap:
            std::printf("event: PARTY_INFO_SWAP party %d bag %d (party %d %d %d %d %d, %d gil)\n", party_no_, inv_.bag,
                        PartySlot(0), PartySlot(1), PartySlot(2), PartySlot(3), PartySlot(4), money());
            return;
        case kOpJobChange: {
            const int m = words_.param[0], j = words_.param[1];
            if (static_cast<unsigned>(m) < 0x18 && JobLearned(j)) std::printf("event: JOB_CHANGE member %d -> job %d\n", m, j);
            return;
        }
        case kOpEquip:
            if (const int m = words_.param[0]; static_cast<unsigned>(m) < 0x18) {
                const uint8_t *p = host.MemberRecord(m);
                std::printf("event: EQUIP member %d slot %d item %d%s -> %d %d %d %d %d\n", m, l[2], words_.param[1],
                            l[1] ? " (forced)" : "", p[0x4e] | p[0x4f] << 8, p[0x50] | p[0x51] << 8, p[0x52] | p[0x53] << 8,
                            p[0x54] | p[0x55] << 8, p[0x56] | p[0x57] << 8);
            }
            return;
        case kOpPalette: host.LogPalette(l); return;
        case kOpExtraObj: std::printf("field: gil window %s\n", l[1] ? "shown" : "hidden"); return;
        default: return;
    }
}

// PARITY: ENHANCEMENT T15 (user, 2026-12-16): the touch controls' page ("How to play", page 0) a script opens after its scene
// stays away: the HELP line with row 0 page 0, and what stands round it only for the page (its sound SE 2, the WAITs next to it).
// 2 = the HELP line itself, 1 = a line round it, 0 = any other line. FFD_SCRIPT_HELP=1 (tests: the field trace, the event sweep,
// the canary) keeps the original's page.
static int SkippedHelp(const fs::EventData &e, size_t line) {
    static const bool keep = std::getenv("FFD_SCRIPT_HELP") != nullptr;
    const auto &ls = e.lines;
    const auto op = [&](size_t k) { return k < ls.size() && !ls[k].empty() ? ls[k][0] : 0; };
    const auto help = [&](size_t k) {
        return op(k) == kOpHelp && ls[k].size() > 3 && ls[k][1] == 0 && ls[k][2] == 0 && ls[k][3] == 0;
    };
    const auto sound = [&](size_t k) { return op(k) == kOpSePlay && ls[k].size() > 3 && ls[k][2] == 0 && ls[k][3] == 2; };
    if (keep) return 0;
    if (help(line)) return 2;
    if (sound(line)) return help(line + 1) ? 1 : 0;
    if (op(line) != kOpWait) return 0;
    return (line > 0 && help(line - 1)) || help(line + 1) || (sound(line + 1) && help(line + 2)) ? 1 : 0;
}

// PARITY: GLUE-ADAPTER the event VM's host: the port's event tables as FieldClass+0xf3e0 / +0xf3e8 / +0xf3f0, Exec as
// MoveScript, the port's waits ahead of the verified MoveWait, CheckAppear as CheckEventAppear. The chara appear
// sync (GetCharaOfEventID / IsCharaFlags / SetCharaAppear / SetCharaHide) runs the verified record functions on
// FieldClass's chara records (Milestone 77).
struct EventSystem::VmHost : fieldev::Host {
    EventSystem &vm;
    EventHost &host;
    VmHost(EventSystem &v, EventHost &h) : vm(v), host(h) {}
    const fs::EventData &At(int32_t i) const { return *vm.index_[static_cast<size_t>(i)]; }
    const uint8_t *EventData(int32_t i) override { return At(i).hdr.data(); }
    int32_t LineCount(int32_t i) override {
        return i >= 0 && static_cast<size_t>(i) < vm.index_.size() ? static_cast<int32_t>(At(i).lines.size()) : 0;
    }
    const uint8_t *Line(int32_t i, int32_t line) override {
        return At(i).lines[static_cast<size_t>(line)].data();
    }
    void MoveScript(const uint8_t *, fieldev::Result &r) override {
        const fs::EventData &e = At(r.script);
        const auto &l = e.lines[static_cast<size_t>(r.line)];
        Track &t = vm.track_[static_cast<size_t>(r.owner)];
        if (!t.running) {
            t.running = true;
            t.lines = 0;
            const fs::EventData &root = At(r.owner);
            if (t.why.empty()) {
                const int boot = root.boot();
                const bool polled = boot == static_cast<int>(fs::BootCondition::Auto) ||
                                    boot == static_cast<int>(fs::BootCondition::Parallel);
                t.quiet = polled && !vm.booted_.insert(root.id()).second;  // polling events: log the first boot
                const fieldev::Chara p = host.RangePlayer();
                char buf[96];
                if (boot >= static_cast<int>(fs::BootCondition::RangeInTrigger) &&
                    boot <= static_cast<int>(fs::BootCondition::RangeInSelect))
                    std::snprintf(buf, sizeof buf, "range at (%d,%d)", p.cx, p.cy);
                else
                    std::snprintf(buf, sizeof buf, "%s", polled ? (boot == static_cast<int>(fs::BootCondition::Auto) ? "auto" : "parallel") : "trigger");
                t.why = buf;
            }
            if (!t.quiet)
                std::printf("event: start %d (%s, %s, %zu lines)\n", root.id(), t.why.c_str(),
                            fs::BootConditionName(root.boot()), root.lines.size());
        }
        ++t.lines;
        ++vm.lines_executed_;
        if (vm.on_line_) vm.on_line_(r.script, e.id(), r.line);
        if (vm.trace_) {
            std::printf("trace: ev %d line %d %s:", e.id(), r.line, ScriptOpName(l.empty() ? 0 : l[0]));
            for (size_t k = 1; k < l.size(); ++k) std::printf(" %02x", l[k]);
            std::printf("\n");
        }
        if (const int skip = SkippedHelp(e, static_cast<size_t>(r.line)); skip != 0) {
            if (skip == 2) host.ScriptHelpSkipped();
            return;  // (mode 3: the next line)
        }
        vm.res_ = &r;
        vm.Exec(host, l);
    }
    bool MoveWait(fieldtrig::Wait &w, fieldev::Result &r) override {
        fieldtrig::Registry reg{r.mode, r.goto_line, r.if_line};
        const bool busy = host.MoveWait(w, reg);
        r.mode = reg.positive;
        r.goto_line = reg.value;
        r.if_line = reg.r18;
        return busy;
    }
    bool CheckEventAppear(const uint8_t *data) override {
        for (const fs::EventData *e : vm.index_)
            if (e->hdr.data() == data) return vm.CheckAppear(*e);
        return false;
    }
    fieldtrig::State &Triggers() override { return host.TriggerQueue(); }
    // A battle switches the main func (nothing else in the field runs until it returns); MAP_CHANGE / QUIT_TITLE
    // switch the field mode.
    // FieldClass::IsUpdateNextMainMode / IsUpdateNextSceneChange (VERIFIED in game/field_mode.cpp) on the requested main
    // mode: a menu / connect / scene pause (3, 5, 6) keeps the running event, the battle pause drops it.
    bool IsUpdateNextMainMode() override { return vm.halt_ || host.NextMainMode() != 0; }
    bool IsUpdateNextSceneChange() override {
        const int32_t m = host.NextMainMode();
        return vm.halt_ || (m != 0 && m != 3 && m != 5 && m != 6);
    }
    void SetNextMode(int32_t mode, int32_t param) override { host.ScriptSetNextMode(mode, param); }
    void Sprintf(const char *fmt, const std::vector<int32_t> &ints, const char *str) override {
        std::printf("event: ");
        if (str) std::printf(fmt, str);
        else if (ints.size() == 1) std::printf(fmt, ints[0]);
        else if (ints.size() == 4) std::printf(fmt, ints[0], ints[1], ints[2], ints[3]);
        std::printf("\n");
    }
    int32_t CharaOfEventID(int32_t id) override { return host.CharaRecordOfEventID(id); }
    bool IsCharaFlags(int32_t k, int32_t mask) override { return host.CharaRecordFlags(k, mask); }
    void SetCharaAppear(int32_t k) override { host.CharaRecordAppear(k, true); }
    void SetCharaHide(int32_t k) override { host.CharaRecordAppear(k, false); }
    bool KeyTrigger(int32_t) override { return host.ConfirmTrigger(); }
    bool BootLocked() override { return !host.EventStartEnabled(); }  // byte FieldClass+0xdc35 (Milestone 98)
    int32_t PlayerCharaID() override { return kPlayerCharaId; }
    fieldev::Chara *PlayerChara() override {
        player = host.RangePlayer();
        return &player;
    }
    fieldev::Chara *CharaAt(int32_t k) override {
        chara = host.RangeChara(k);
        return &chara;
    }
    int32_t ResultVariable() override { return vm.GetVariable(2, 0); }  // FieldClass+0xe9ac
    fieldev::Chara player, chara;
};

// PARITY: GLUE-ADAPTER MoveScript's wait fields (+0xf454 wait, +0xf458 kind, +0xf45c counter)
void EventSystem::TriggerWait(int32_t kind, int32_t counter) {
    res_->wait = 1;
    res_->wait_kind = kind;
    res_->wait_counter = counter;
}

// PARITY: GLUE-ADAPTER the verified fieldfx::CallItemEvent @ 0x3d1d94 (game/field_fx.cpp) on the event VM: the system
// flag words (FieldClass+0xe478), the verified CallCommonEvent / GetCommonEventCount / GetEventID / MoveEvent.
void EventSystem::CallItemEvent(EventHost &host, const uint8_t *fconst, int32_t item) {
    if (!fconst) return;
    halt_ = false;
    host_ = &host;
    VmHost h(*this, host);
    struct ItemHost final : fieldfx::ItemEventHost {
        EventSystem &e;
        VmHost &h;
        ItemHost(EventSystem &es, VmHost &vh) : e(es), h(vh) {}
        void OrFlagWord(int32_t i, uint32_t bits) override {
            const int64_t off = fieldvar::kFlag0 + 4 * static_cast<int64_t>(i);
            e.vs_.SetWord(off, static_cast<int32_t>(static_cast<uint32_t>(e.vs_.Word(off)) | bits));
        }
        void CallCommonEvent(int32_t id) override { fieldev::CallCommonEvent(h, e.ev_, id); }
        int32_t GetCommonEventCount() override { return fieldev::GetCommonEventCount(e.ev_); }
        int32_t MapEventCount() override { return e.ev_.map_count; }
        int32_t GetEventID(int32_t i) override { return fieldev::GetEventID(h, i); }
        void MoveEvent(int32_t i, bool go) override { fieldev::MoveEvent(h, e.ev_, i, go); }
    } ih(*this, h);
    std::printf("event: item event %d\n", item);
    fieldfx::CallItemEvent(ih, fconst, item);
    res_ = nullptr;
    if (halt_) {
        LogEnds();
        Stop();
        return;
    }
    LogEnds();
}

// PARITY: ENHANCEMENT log lines (observer)
void EventSystem::LogEnds() {
    for (size_t i = 0; i < track_.size(); ++i) {
        Track &t = track_[i];
        if (!t.running || ev_.counts[i] > 0) continue;
        if (!t.quiet) std::printf("event: end %d (%llu lines run)\n", index_[i]->id(), static_cast<unsigned long long>(t.lines));
        t = Track{};
    }
}

// PARITY: GLUE-ADAPTER adapter: FieldClass::MoveEvent() @ 0x3d2344 (VERIFIED, game/field_eventvm.cpp) on the port's events.
void EventSystem::Tick(EventHost &host) {
    halt_ = false;
    host_ = &host;
    VmHost h(*this, host);
    fieldev::MoveEvent(h, ev_);
    res_ = nullptr;
    // (MAP_CHANGE / QUIT_TITLE: nothing runs after this tick; the stacks stay until LoadMap builds the new map's: SetEvents)
    LogEnds();
}

// PARITY: GLUE-ADAPTER adapter to the verified FieldClass::GetEventActiveState @ 0x3c2f74 (game/field_eventvm.cpp)
int EventSystem::EventActiveState(EventHost &host, int id) {
    VmHost h(*this, host);
    return fieldev::GetEventActiveState(h, ev_, id);
}

// PARITY: GLUE-ADAPTER adapter to the verified FieldClass::CheckRangeEvent @ 0x3b528c
void EventSystem::CheckRangeEvent(EventHost &host) {
    VmHost h(*this, host);
    fieldev::CheckRangeEvent(h, ev_);
}

// PARITY: GLUE-ADAPTER adapter to the verified FieldClass::GetResultCommonEvent @ 0x3d203c (the chara tick's pass common
// event runs to its first wait at once; the MoveScript result pointer of a running event tick is kept).
int EventSystem::ResultCommonEvent(EventHost &host, int id) {
    fieldev::Result *saved = res_;
    EventHost *saved_host = host_;
    host_ = &host;
    VmHost h(*this, host);
    const int v = fieldev::GetResultCommonEvent(h, ev_, id);
    res_ = saved;
    host_ = saved_host ? saved_host : &host;
    LogEnds();
    return v;
}

// PARITY: GLUE-ADAPTER the verified GetResultCommonEvent's answer, the VM and variables restored (a draw-time question)
int EventSystem::PeekCommonEvent(EventHost &host, int id) {
    const fieldev::State ev = ev_;
    const fieldvar::State vs = vs_;
    const int v = ResultCommonEvent(host, id);
    ev_ = ev;
    vs_ = vs;
    return v;
}

// PARITY: GLUE-ADAPTER adapter to the verified FieldClass::CheckEventActive(int) @ 0x3d20e0
bool EventSystem::EventActive(EventHost &host, int id) {
    VmHost h(*this, host);
    return fieldev::CheckEventActive(h, ev_, id);
}

}  // namespace ffd::game
