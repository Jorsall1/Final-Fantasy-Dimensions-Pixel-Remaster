// field_ref.cpp -- see field_ref.h (Milestone 102).
// PARITY-FILE: VERIFIED emu_ref (tools/parity/emu_ref.py: unicorn ops on a generated world, every shipped appear block
// and reference operand set, 0 mismatches, full instruction coverage)
//
// This software may be modified and distributed under the terms of the MIT license.
#include "game/field_ref.h"

#include <cstring>

#include "game/field_chartick.h"

namespace ffd::game::fieldref {

bool g_canary = false;

namespace {

namespace fc = fieldchr;

constexpr const char *kCharaMember = "GetCharaData() invalid member. charaID=%d type=%d";                    // 0x70be4
constexpr const char *kCharaInvalid = "GetReferenceChara() invalid param. target=%d type=%d index=%d";        // 0x7004b
constexpr const char *kPartyInvalid = "GetReferenceParty() invalid param. target=%d type=%d index=%d";        // 0x70c3a
constexpr const char *kEventInvalid = "GetReferenceEvent() invalid param. target=%d type=%d index=%d";        // 0x71157
constexpr const char *kItemInvalid = "GetReferenceItem() invalid param. target=%d type=%d index=%d";          // 0x70505
constexpr const char *kBattleInvalid = "GetReferenceBattle() invalid param. target=%d type=%d index=%d";      // 0x70c78
constexpr const char *kEtcInvalid = "GetReferenceEtc() invalid param. target=%d type=%d index=%d";            // 0x716f5
constexpr const char *kMapPosInvalid = "GetReferenceMapPosition() invalid param. target=%d type=%d index=%d"; // 0x7269f
constexpr const char *kMapInvalid = "GetReferenceMap() invalid param. target=%d type=%d index=%d";            // 0x73365
constexpr const char *kFlagOut = "GetFlag() array index out. type=%d index=%d";                               // 0x730fd
constexpr const char *kCheckInvalid = "CheckCondition() invalid param. left=%d %s right=%d";                 // 0x72971

// FieldClass::s_MoveDirToMoves @ 0x318900 (dx at [d], dy at [8 + d]).
constexpr int32_t kMoveDirToMoves[16] = {0, 0, -1, 1, -1, -1, 1, 1, -1, 1, 0, 0, -1, 1, -1, 1};
// FieldClass::s_ObservedKeyStates @ 0x318a98 / s_IndexToScriptKeyStates @ 0x318ab8.
constexpr int32_t kObservedKeyStates[8] = {0x20004, 0x80100, 0x10010, 0x40040, 0x100020, 0, 0x200000, 0x400000};
constexpr int32_t kIndexToScriptKeyStates[8] = {1, 2, 4, 8, 16, 32, 64, 128};
// The platform constants @ 0x319598 (GetReferenceEtc type 3).
constexpr int32_t kEtcConstants[10] = {1, 0, 0, 0, 0, 0, 0, 0, 640, 384};
// FieldClass::s_AppearIndexMaxs @ 0x318ad8 (the appear slot sizes) and s_AttributeEffectToFlags @ 0x318954.
constexpr int32_t kAppearIndexMaxs[6] = {4, 4, 8, 2, 2, 5};
constexpr int32_t kAttributeEffectToFlags[19] = {0, 1, 2, 8, 4, 64, 128, 16, 32, 1280, 256, 512, 0, 0, 1024, 0, 2048,
                                                 4096, 8192};

int32_t Add(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) + static_cast<uint32_t>(b)); }
int32_t Sub(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) - static_cast<uint32_t>(b)); }
int32_t Mul(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) * static_cast<uint32_t>(b)); }
int32_t Shl(int32_t a, int32_t n) { return static_cast<int32_t>(static_cast<uint32_t>(a) << n); }

// ARM sdiv / msub: a % b with b == 0 -> a, INT_MIN % -1 -> 0.
int32_t ArmMod(int32_t a, int32_t b) {
    if (b == 0) return a;
    if (b == -1) return 0;
    return a % b;
}

int32_t S8(const uint8_t *p) { return static_cast<int8_t>(p[0]); }
int32_t S16(const uint8_t *p) {
    int16_t v;
    std::memcpy(&v, p, 2);
    return v;
}
int32_t S32(const uint8_t *p) {
    int32_t v;
    std::memcpy(&v, p, 4);
    return v;
}

// GameClass + 0x1a180 + member * 0x4c4 + off (the unchecked reads stay inside the roster or count as oob).
const uint8_t *Rec(Host &h, int32_t member, int64_t off, int64_t size) {
    const int64_t at = static_cast<int64_t>(member) * kMemberSize + off;
    if (at < 0 || at + size > static_cast<int64_t>(kRoster) * kMemberSize) {
        ++h.oob;
        static const uint8_t zero[4] = {};
        return zero;
    }
    return h.Roster() + at;
}

// An event data byte (nullptr: oob, 0).
int32_t D(Host &h, const uint8_t *d, int32_t off) {
    if (!d) {
        ++h.oob;
        return 0;
    }
    return d[off];
}

// A chara word (-1 = NULL: oob, 0).
int32_t CW(Host &h, int32_t k, int32_t off) {
    if (k < 0 || k >= fc::kCharaMax) {
        ++h.oob;
        return 0;
    }
    return h.Charas().c[static_cast<size_t>(k)].at(off);
}

// FieldClass::GetEventID(int): GetBuffToWord(GetEventData(i), 0).
int32_t EventIDOf(Host &h, int32_t i) {
    const uint8_t *d = h.EventData(i);
    if (!d) {
        ++h.oob;
        return 0;
    }
    return fieldev::GetEventID(d);
}

// The info [[FieldClass+0xf418][k]][d] (d >= 0 after MATH_MAX).
const fieldev::Info *InfoAt(Host &h, int32_t k, int32_t d) {
    const fieldev::State &e = h.Events();
    if (k < 0 || static_cast<size_t>(k) >= e.stacks.size() || d < 0 || d >= fieldev::kStackMax) {
        ++h.oob;
        return nullptr;
    }
    return &e.stacks[static_cast<size_t>(k)][static_cast<size_t>(d)];
}

int32_t CountOf(Host &h, int32_t k) {
    const fieldev::State &e = h.Events();
    if (k < 0 || static_cast<size_t>(k) >= e.counts.size()) {
        ++h.oob;
        return 0;
    }
    return e.counts[static_cast<size_t>(k)];
}

// The stack slot GetCurrent / Prev / Root read: the running event (+0xf428 == i) reads its owner's (+0xf42c) stack
// at count + cur, any other event its own stack at count + other.
const fieldev::Info *InfoOf(Host &h, int32_t i, int32_t cur, int32_t other) {
    const fieldev::State &e = h.Events();
    int32_t k, d;
    if (e.r.script == i) {
        k = e.r.owner;
        d = Add(CountOf(h, k), cur);
    } else {
        k = i;
        d = Add(CountOf(h, i), other);
    }
    return InfoAt(h, k, MathMax(d, 0));
}

int32_t InfoLine(const fieldev::Info *in) { return in ? in->line : 0; }
int32_t InfoID(Host &h, const fieldev::Info *in) { return in ? EventIDOf(h, in->script) : 0; }

// The flag word CheckEventAppear / CheckEventAppearFlag read (IsFlagEnabled's word, inlined): type 0 system,
// 1 local (+0x40 group), 2 map local, 3 treasure (+0x40 group), 4 global (+4 group), 5 GameClass+0x1a174; any other
// type logs and reads 0.
uint32_t FlagWord(Host &h, int32_t type, int32_t index) {
    const fieldvar::State &v = h.Vars();
    const int32_t w = (index < 0 ? Add(index, 31) : index) >> 5;
    const int64_t g = v.Word(fieldvar::kGroup);
    switch (type) {
        case 0: return static_cast<uint32_t>(v.Word(fieldvar::kFlag0 + 4 * static_cast<int64_t>(w)));
        case 1: return static_cast<uint32_t>(v.Word(fieldvar::kFlag1 + g * 64 + 4 * static_cast<int64_t>(w)));
        case 2: return static_cast<uint32_t>(v.Word(fieldvar::kFlag2 + 4 * static_cast<int64_t>(w)));
        case 3: return static_cast<uint32_t>(v.Word(fieldvar::kFlag3 + g * 64 + 4 * static_cast<int64_t>(w)));
        case 4: return static_cast<uint32_t>(v.Word(fieldvar::kFlag4 + g * 4 + 4 * static_cast<int64_t>(w)));
        case 5: return v.sys_flags;
        default: break;
    }
    h.Sprintf(kFlagOut, {type, w}, nullptr);
    return 0;
}

// The flag test: the bit equals (want != 0).
bool FlagMatch(uint32_t word, int32_t index, int32_t want) {
    const uint32_t bit = (word >> (static_cast<uint32_t>(index) & 31)) & 1;
    return ((want == 0 ? 1u : 0u) ^ bit) & 1;
}

// The variable comparison (CheckEventAppearVariable's switch, inlined in CheckEventAppear); a bad operator logs.
bool Compare(Host &h, int32_t v, int32_t value, int32_t op) {
    switch (op) {
        case 0: return v == value;
        case 1:
        case 8: return v != value;
        case 2: return v > value;
        case 3: return v < value;
        case 4: return v >= value;
        case 5: return v <= value;
        case 6: return (v & value) != 0;
        case 7: return (v | value) != 0;
        default: break;
    }
    h.Sprintf(kCheckInvalid, {v, value}, fieldvar::GetOperatorName(op));
    return false;
}

// The timer window test (t .. t + 15 against FieldClass+4).
bool TimerMatch(int32_t now, int32_t t, int32_t mode, bool *valid) {
    const int32_t end = Add(t, 15);
    *valid = true;
    switch (mode) {
        case 0: return now >= t && now < end;
        case 1: return now < t || now >= end;
        case 2: return now >= end;
        case 3: return now < t;
        case 4: return now >= t;
        case 5: return now <= end;
        default: *valid = false; return false;
    }
}

}  // namespace

// ---------------------------------------------------------------------------------------------------------------
// Small helpers

// PARITY: VERIFIED MATH_MAX @ 0x380670..0x38067c (emu_ref op 0)
int32_t MathMax(int32_t a, int32_t b) { return a > b ? a : b; }

// PARITY: VERIFIED GameClass::GetMemory @ 0x3e3b5c..0x3e3b70 (emu_ref op 1): GameClass+0x4deb4 + 4 i
int32_t GetMemory(Host &h, int32_t i) { return h.MemoryWord(i); }

// PARITY: VERIFIED GameClass::KeyRepeat @ 0x3ec800..0x3ec818 (emu_ref op 2): GameClass+0x1754c & mask
bool KeyRepeat(Host &h, int32_t mask) { return (h.RepeatKeys() & mask) != 0; }

// PARITY: VERIFIED GameClass::GetSaveSceneResultCode @ 0x3ed944..0x3ed954 (emu_ref op 3): GameClass+0x4e100
int32_t GetSaveSceneResultCode(Host &h) { return h.SaveResultWord(); }

// PARITY: VERIFIED FieldClass::ToMoveCellX @ 0x3b6210..0x3b625c (emu_ref op 4): a looping layer wraps
// ((x + dx + w) % w), else x + dx
int32_t ToMoveCellX(const fieldchr::State &s, int32_t layer, int32_t x, int32_t dx) {
    const fc::Map &m = s.map;
    if (layer >= 0 && m.layer_count > layer && m.layers[static_cast<size_t>(layer)].loop_x)
        return ArmMod(Add(Add(dx, x), m.width), m.width);
    return Add(dx, x);
}

// PARITY: VERIFIED FieldClass::ToMoveCellY @ 0x3b625c..0x3b62a8 (emu_ref op 5)
int32_t ToMoveCellY(const fieldchr::State &s, int32_t layer, int32_t y, int32_t dy) {
    const fc::Map &m = s.map;
    if (layer >= 0 && m.layer_count > layer && m.layers[static_cast<size_t>(layer)].loop_y)
        return ArmMod(Add(Add(dy, y), m.height), m.height);
    return Add(dy, y);
}

namespace {
// The chip under (layer, x, y): 0 off the map or on a layer without chips.
uint16_t ChipAt(const fc::Map &m, int32_t layer, int32_t x, int32_t y) {
    if (layer < 0 || x < 0 || m.layer_count <= layer || y < 0 || m.width <= x || m.height <= y) return 0;
    const fc::Layer &l = m.layers[static_cast<size_t>(layer)];
    if (!l.has_chips) return 0;
    return l.chips[static_cast<size_t>(Add(Mul(m.width, y), x))];
}
}  // namespace

// PARITY: VERIFIED FieldClass::GetChipIDOfPosition @ 0x3bbecc..0x3bbf48 (emu_ref op 6)
int32_t GetChipIDOfPosition(const fieldchr::State &s, int32_t layer, int32_t x, int32_t y) {
    return ChipAt(s.map, layer, x, y);
}

// PARITY: VERIFIED FieldClass::GetChipAttributeInfoOfPosition @ 0x3baf70..0x3baffc (emu_ref op 7): the record of
// the chip under the cell (chip 0 off the map) -- returned as the chip; Host::ChipWord reads the record
uint16_t GetChipAttributeInfoOfPosition(const fieldchr::State &s, int32_t layer, int32_t x, int32_t y) {
    return ChipAt(s.map, layer, x, y);
}

// PARITY: VERIFIED FieldClass::GetFloorAttributeOfPosition @ 0x3b8800..0x3b8914 (emu_ref op 8): 1 off the map; else
// the layer's attribute effect, or the chip's own flags (record +8) when that is 0
int32_t GetFloorAttributeOfPosition(Host &h, const fieldchr::State &s, int32_t layer, int32_t x, int32_t y) {
    const fc::Map &m = s.map;
    int32_t f = 1;
    uint16_t chip = 0;
    if (layer >= 0 && x >= 0 && m.layer_count > layer && y >= 0 && m.width > x && m.height > y) {
        const fc::Layer &l = m.layers[static_cast<size_t>(layer)];
        const size_t idx = static_cast<size_t>(Add(Mul(m.width, y), x));
        f = l.has_attr ? kAttributeEffectToFlags[l.attr[idx]] : 0;
        chip = l.has_chips ? l.chips[idx] : 0;
    }
    const int32_t own = h.ChipWord(chip, 8);
    return f == 0 ? own : f;
}

// ---------------------------------------------------------------------------------------------------------------
// Event info readers

// PARITY: VERIFIED FieldClass::GetCurrentEventInfoLine @ 0x3cf810..0x3cf878 (emu_ref op 9)
int32_t GetCurrentEventInfoLine(Host &h, int32_t i) { return InfoLine(InfoOf(h, i, 0, -1)); }

// PARITY: VERIFIED FieldClass::GetPrevEventInfoID @ 0x3cf878..0x3cf904 (emu_ref op 10)
int32_t GetPrevEventInfoID(Host &h, int32_t i) { return InfoID(h, InfoOf(h, i, -1, -2)); }

// PARITY: VERIFIED FieldClass::GetPrevEventInfoLine @ 0x3cf904..0x3cf978 (emu_ref op 11)
int32_t GetPrevEventInfoLine(Host &h, int32_t i) { return InfoLine(InfoOf(h, i, -1, -2)); }

// PARITY: VERIFIED FieldClass::GetRootEventInfoID @ 0x3cf978..0x3cfa04 (emu_ref op 12)
int32_t GetRootEventInfoID(Host &h, int32_t i) { return InfoID(h, InfoOf(h, i, -10, -11)); }

// PARITY: VERIFIED FieldClass::GetRootEventInfoLine @ 0x3cfa04..0x3cfa78 (emu_ref op 13)
int32_t GetRootEventInfoLine(Host &h, int32_t i) { return InfoLine(InfoOf(h, i, -10, -11)); }

// ---------------------------------------------------------------------------------------------------------------
// Reference kinds

// PARITY: VERIFIED FieldClass::GetReferenceChara @ 0x3cdb28..0x3ce5c8 (emu_ref op 14, type table 0x31929c): the
// MEMBER_STATUS words of member `target` (< 0x18, else "invalid member" with a code)
int32_t GetReferenceChara(Host &h, int32_t target, int32_t type, int32_t index) {
    const bool ok = static_cast<uint32_t>(target) < static_cast<uint32_t>(kRoster);
    const auto member_err = [&](int32_t code) {
        h.Sprintf(kCharaMember, {target, code}, nullptr);
        return 0;
    };
    const auto invalid = [&]() {
        h.Sprintf(kCharaInvalid, {index, target, type}, nullptr);
        return 0;
    };
    const auto job = [&]() { return static_cast<int32_t>(*Rec(h, target, 0x34, 1)); };
    switch (type) {
        case 0:
            if (index == 1) return ok ? 0 : member_err(1);
            if (index != 0) return invalid();
            return ok ? S8(Rec(h, target, 0x30, 1)) : member_err(0);
        case 1:
            if (index == 2) return ok ? S16(Rec(h, target, 0xec + 2 * static_cast<int64_t>(job()), 2)) : member_err(0x15);
            if (index == 1) return ok ? job() : member_err(0x14);
            if (index != 0) return invalid();
            return ok ? S8(Rec(h, target, 0xc4 + static_cast<int64_t>(job()), 1)) : member_err(0x13);
        case 2: {
            // u16 table 0x3192ae: 0 level (+0x114, + 1), then the s32 words; code = index + 2.
            static constexpr int32_t kOff[17] = {0x114, 0x1f0, 0x1f4, 0x118, 0x11c, 0x20c, 0x210, 0x214, 0x218,
                                                 0x21c, 0x220, 0x1f8, 0x200, 0x208, 0x204, 0x1fc, 0x120};
            if (static_cast<uint32_t>(index) > 16) return invalid();
            if (!ok) return member_err(index + 2);
            if (index == 0) return Add(S8(Rec(h, target, 0x114, 1)), 1);
            int32_t off = kOff[index];
            if (g_canary && index == 3) off = 0x11c;
            return S32(Rec(h, target, off, 4));
        }
        case 3:  // s16 +0x304 + 2 index (the index unchecked)
            return ok ? S16(Rec(h, target, 0x304 + 2 * static_cast<int64_t>(index), 2)) : member_err(0x1d);
        case 4:  // the equipment, s16 +0x4e + 2 index
            if (static_cast<uint32_t>(index) > 4) return invalid();
            return ok ? S16(Rec(h, target, 0x4e + 2 * static_cast<int64_t>(index), 2)) : member_err(0x16 + index);
        case 5: return h.IsAbilityLearn(target, index) ? 1 : 0;
        case 6:
            if (index == 1) return ok ? S32(Rec(h, target, 0x134, 4)) : member_err(0x1b);
            if (index != 0) return invalid();
            return ok ? h.GetMemberNo(target) : member_err(0x1c);
        case 7:  // the +0x58 bits 0..4
            if (static_cast<uint32_t>(index) > 4) return invalid();
            if (!ok) return member_err(0x1e + index);
            return static_cast<int32_t>((static_cast<uint32_t>(S32(Rec(h, target, 0x58, 4))) >> index) & 1);
        default: return invalid();
    }
}

// PARITY: VERIFIED FieldClass::GetReferenceParty @ 0x3ce5c8..0x3ce7dc (emu_ref op 15, tables 0x3192d0 / 0x3192d8)
int32_t GetReferenceParty(Host &h, int32_t target, int32_t type, int32_t index) {
    const auto invalid = [&]() {
        h.Sprintf(kPartyInvalid, {index, target, type}, nullptr);
        return 0;
    };
    switch (type) {
        case 0: return index == 0 ? target : invalid();
        case 1: {  // the player chara [FieldClass+0x9a68]
            if (static_cast<uint32_t>(index) > 5) return invalid();
            const fc::State &s = h.Charas();
            const int32_t p = s.player;
            switch (index) {
                case 0:
                    return static_cast<int32_t>(static_cast<uint32_t>(CW(h, p, fc::kCx)) |
                                                static_cast<uint32_t>(Shl(CW(h, p, fc::kLayer), 20)) |
                                                static_cast<uint32_t>(Shl(CW(h, p, fc::kCy), 8)));
                case 1: return CW(h, p, fc::kCx);
                case 2: return CW(h, p, fc::kCy);
                case 3: return CW(h, p, fc::kLayer);
                case 4: return CW(h, p, fc::kAnimDir);
                default: return s.dc10;  // FieldClass+0xdc10
            }
        }
        case 2:
            if (static_cast<uint32_t>(index) < 5) return h.GetPartyMemberID(index);
            if (index == 5) return h.GetPartyMemberID(h.GetControlMemberPos());
            if (index == 6) return h.GetMemberNum();
            return invalid();
        case 3: return h.GetMoney();
        case 4:
            if (static_cast<uint32_t>(index) > 3) return invalid();
            return h.DungeonWord(index);
        case 5: return h.IsLearnJob(index) ? 1 : 0;
        case 6: return h.IsLearnMagicGlobal(index) ? 1 : 0;
        case 7: return GetMemory(h, index);
        default: return invalid();
    }
}

// PARITY: VERIFIED FieldClass::GetReferenceEvent @ 0x3ce7dc..0x3ced34 (emu_ref op 16, tables 0x3192de / 0x3192fe /
// 0x3192e3 / 0x3192e7): the event whose ID is `target` (the player, field_constant +0xb, has no event data)
int32_t GetReferenceEvent(Host &h, int32_t target, int32_t type, int32_t index) {
    const fieldev::State &e = h.Events();
    int32_t idx = -1;
    for (int32_t i = 0; i < Add(e.map_count, e.common_count); ++i) {
        if (EventIDOf(h, i) == target) {
            idx = i;
            break;
        }
    }
    const bool player = h.FieldConstant()[0xb] == static_cast<uint32_t>(target);
    const uint8_t *d = player ? nullptr : h.EventData(idx);
    const fc::State &s = h.Charas();
    const auto invalid = [&]() {
        h.Sprintf(kEventInvalid, {index, target, type}, nullptr);
        return 0;
    };
    if (static_cast<uint32_t>(type) > 4) return invalid();
    switch (type) {
        case 0:
            if (static_cast<uint32_t>(index) > 11) return invalid();
            switch (index) {
                case 0: return target;
                case 1: return player ? invalid() : D(h, d, 4);
                case 2: return player ? invalid() : D(h, d, 5);
                case 3: return player ? invalid() : GetCurrentEventInfoLine(h, idx);
                case 4: return h.GetEventActiveState(target);
                case 5: return player ? invalid() : GetPrevEventInfoID(h, idx);
                case 6: return player ? invalid() : GetPrevEventInfoLine(h, idx);
                case 7: return player ? invalid() : GetRootEventInfoID(h, idx);
                case 8: return player ? invalid() : GetRootEventInfoLine(h, idx);
                case 9:
                    if (!player && D(h, d, 7) != 0) return fc::EventOptionToCharaFlags(D(h, d, 6));
                    return CW(h, fc::GetCharaOfEventID(s, target), fc::kFlags);
                case 10: return player ? invalid() : D(h, h.EventData(idx), 8);  // GetEventBootCondition
                default: return player ? 1 : D(h, d, 0x2f);
            }
        case 1: {
            int32_t x, y, layer, dir;
            if (player || D(h, d, 7) == 0) {
                const int32_t k = fc::GetCharaOfEventID(s, target);
                x = CW(h, k, fc::kCx);
                y = CW(h, k, fc::kCy);
                layer = CW(h, k, fc::kLayer);
                dir = CW(h, k, fc::kAnimDir);
            } else {
                x = D(h, d, 2);
                y = D(h, d, 3);
                layer = D(h, d, 0x2e);
                dir = 0;
            }
            const auto pack = [&](int32_t cx, int32_t cy) {
                return static_cast<int32_t>(static_cast<uint32_t>(cx) | static_cast<uint32_t>(Shl(layer, 20)) |
                                            static_cast<uint32_t>(Shl(cy, 8)));
            };
            if (static_cast<uint32_t>(index) > 22) return invalid();
            if (index == 0) return pack(x, y);
            if (index == 1) return x;
            if (index == 2) return y;
            if (index == 3) return layer;
            if (index == 4) return dir;
            if (index <= 8) {  // 5 left, 6 up, 7 right, 8 down
                const int32_t w8 = index - 5, k = Sub(w8 & 0xfe, 1);
                const int32_t dx = Mul(k, index & 1), dy = Mul(k, w8 & 1);
                const int32_t cx = ToMoveCellX(s, layer, x, dx);
                return pack(cx, ToMoveCellY(s, layer, y, dy));
            }
            if (index <= 12) {
                const int32_t dd = index - 9;
                const int32_t cx = ToMoveCellX(s, layer, x, kMoveDirToMoves[dd]);
                return pack(cx, ToMoveCellY(s, layer, y, kMoveDirToMoves[8 + dd]));
            }
            if (index <= 16) return ToMoveCellX(s, layer, x, kMoveDirToMoves[index - 13]);
            if (index <= 20) return ToMoveCellY(s, layer, y, kMoveDirToMoves[8 + index - 17]);
            if (index == 21) return layer == 0 ? 1 : 0;
            return dir ^ 1;
        }
        case 2: return player ? 0 : D(h, d, 7);
        case 3: {
            const int32_t k = fc::GetCharaOfEventID(s, target);
            if (k < 0) return invalid();
            if (static_cast<uint32_t>(index) > 3) return invalid();
            const int32_t img = CW(h, k, 4);  // GetCharaImageInfo(+4)
            const auto info = [&]() -> const fc::ImageInfo * {
                if (img < 0 || img >= fc::kCharaMax) {
                    ++h.oob;
                    return nullptr;
                }
                return &s.img[static_cast<size_t>(img)];
            };
            switch (index) {
                case 0: return CW(h, k, 0xac);
                case 1: return info() ? info()->image : 0;
                case 2: return info() ? info()->palette : 0;
                default: return CW(h, k, 0x1c);
            }
        }
        default: {  // 4: the free directions around the chara (GetPassFlags)
            const int32_t k = fc::GetCharaOfEventID(s, target);
            if (k < 0) return invalid();
            int32_t x = CW(h, k, fc::kCx), y = CW(h, k, fc::kCy), layer;
            const int32_t w8 = Sub(index, 3);
            if (static_cast<uint32_t>(w8) < 8) {
                const int32_t dd = w8 & 3;
                layer = static_cast<int32_t>(static_cast<uint32_t>(w8) >> 2);
                x = Add(kMoveDirToMoves[dd], x);
                y = Add(kMoveDirToMoves[8 + dd], y);
            } else if (static_cast<uint32_t>(Sub(index, 1)) <= 1) {
                layer = Sub(index, 1);
            } else {
                layer = CW(h, k, fc::kLayer);
            }
            const int32_t p = h.GetPassFlags(k, layer, x, y, 0xf);
            const int32_t q = p < 0 ? Add(p, 0xf) : p;
            return static_cast<int32_t>(static_cast<uint32_t>(p) & ~(static_cast<uint32_t>(q) >> 4) & 0xfu);
        }
    }
}

// PARITY: VERIFIED FieldClass::GetReferenceItem @ 0x3ced34..0x3ceec4 (emu_ref op 17, tables 0x31930a / 0x319311)
int32_t GetReferenceItem(Host &h, int32_t target, int32_t type, int32_t index) {
    const uint8_t *d = h.GetItemData(target);
    const auto invalid = [&]() {
        h.Sprintf(kItemInvalid, {target, type, index}, nullptr);
        return 0;
    };
    const auto rd = [&](int32_t off, int32_t size) -> int32_t {
        if (!d) {
            ++h.oob;
            return 0;
        }
        return size == 1 ? d[off] : size == 2 ? S16(d + off) : S32(d + off);
    };
    switch (type) {
        case 0:
            if (index == 0) return target;
            if (index == 1) return 0;
            return invalid();
        case 1: return rd(0x10, 1);
        case 2:
            if (index == 2) return rd(0x31, 1);
            if (index == 1) return rd(0x14, 4);
            if (index == 0) return rd(0x18, 1);
            return invalid();
        case 3: return h.BagSlot(target) == -1 ? 0 : h.BagCount(target);
        case 4:
            if (static_cast<uint32_t>(index) > 3) return invalid();
            return rd(0x28 + index, 1);
        case 5:
            if (static_cast<uint32_t>(index) > 8) return invalid();
            return rd(0x38 + 2 * index, 2);
        case 6: return rd(0x5c, 4);
        default: return invalid();
    }
}

// PARITY: VERIFIED FieldClass::GetReferenceBattle @ 0x3ceec4..0x3cf0c8 (emu_ref op 18, tables 0x31931a / 0x31931e):
// the system variables field_constant +0x29..+0x2e name, and the last battle's result (GameClass+0x4cb6c)
int32_t GetReferenceBattle(Host &h, int32_t target, int32_t type, int32_t index) {
    const uint8_t *fk = h.FieldConstant();
    const fieldvar::State &v = h.Vars();
    const auto var = [&](int32_t at) { return v.Word(fieldvar::kVar0 + 4 * static_cast<int64_t>(fk[at])); };
    const auto invalid = [&]() {
        h.Sprintf(kBattleInvalid, {target, type, index}, nullptr);
        return 0;
    };
    switch (type) {
        case 0:
            if (index == 2) return var(0x2c);
            if (index == 1) return var(0x2d);
            if (index == 0) return var(0x2e);
            return invalid();
        case 1:
            if (static_cast<uint32_t>(index) > 3) return invalid();
            if (index == 0) {
                const int32_t layer = var(0x2b), x = var(0x29), y = var(0x2a);
                return static_cast<int32_t>(static_cast<uint32_t>(x) | static_cast<uint32_t>(Shl(layer, 20)) |
                                            static_cast<uint32_t>(Shl(y, 8)));
            }
            return var(0x28 + index);
        case 2: return var(0x2c);
        case 3: {
            const uint32_t w = static_cast<uint32_t>(h.BattleResultWord());
            if (w & 0x400) return 2;
            return static_cast<int32_t>(1u & ~(w >> 9));
        }
        default: return invalid();
    }
}

// PARITY: VERIFIED FieldClass::GetReferenceEtc @ 0x3cf0d8..0x3cf424 (emu_ref op 19, tables 0x319322 / 0x31932d /
// 0x319327): the field timer (FieldClass+4), the play time (GameClass+0x1a130), the chapter, the platform constants,
// the script keys, the save result, the scene effects and the pressed script button
int32_t GetReferenceEtc(Host &h, int32_t target, int32_t type, int32_t index) {
    const auto invalid = [&]() {
        h.Sprintf(kEtcInvalid, {target, type, index}, nullptr);
        return 0;
    };
    switch (type) {
        case 0: {
            if (static_cast<uint32_t>(index) > 5) return 0;
            if (index <= 2) {
                const int32_t t = h.TimerWord();
                if (index == 0) return t;
                if (index == 1) return t / 900;
                return (t / 15) % 60;
            }
            const int64_t p = h.PlayTime();
            if (index == 3) return static_cast<int32_t>(p / 54000);
            if (index == 4) return static_cast<int32_t>((p / 900) % 60);
            return static_cast<int32_t>((p / 15) % 60);
        }
        case 1: return 0;
        case 2: return h.Vars().chapter;  // GameClass+0x19fe0
        case 3:
            if (static_cast<uint32_t>(index) >= 10) return invalid();
            return kEtcConstants[index];
        case 4:
            if (static_cast<uint32_t>(index) > 5) return invalid();
            if (index <= 2) {
                uint32_t r = 0;
                for (int k = 0; k < 8; ++k) {
                    bool on = false;
                    if (index == 0) on = h.KeyState(kObservedKeyStates[k]);
                    else if (index == 2) on = KeyRepeat(h, kObservedKeyStates[k]);
                    else on = h.KeyTrigger(kObservedKeyStates[k]);
                    if (on) r |= static_cast<uint32_t>(kIndexToScriptKeyStates[k]);
                }
                return static_cast<int32_t>(r);
            }
            if (index == 3) return GetSaveSceneResultCode(h);
            if (index == 4) return h.GetSceneEffectActive();
            if (h.ScriptButton(0x40) == 1) {
                const int32_t b = h.ScriptButton(0x44);
                if (b & 0x10000) return b & 0xffff;
            }
            return -1;
        default: return invalid();
    }
}

// PARITY: VERIFIED FieldClass::GetReferenceMapPosition @ 0x3cf424..0x3cf524 (emu_ref op 20, table 0x319333): index =
// layer << 20 | y << 8 | x
int32_t GetReferenceMapPosition(Host &h, int32_t target, int32_t type, int32_t index) {
    if (static_cast<uint32_t>(type) > 6) {
        h.Sprintf(kMapPosInvalid, {target, type, index}, nullptr);
        return 0;
    }
    const fc::State &s = h.Charas();
    const int32_t layer = (index >> 20) & 0xf, x = index & 0xff, y = (index >> 8) & 0xff;
    switch (type) {
        case 0: return GetChipIDOfPosition(s, layer, x, y);
        case 1: {
            const uint8_t *d = h.GetAppearEventDataOfPosition(layer, x, y);
            return d ? fieldev::GetEventID(d) : -1;
        }
        case 2: return h.ChipWord(GetChipAttributeInfoOfPosition(s, layer, x, y), 4);
        case 3: return GetFloorAttributeOfPosition(h, s, layer, x, y);
        case 4: return h.ChipWord(GetChipAttributeInfoOfPosition(s, layer, x, y), 0x1c);
        case 5: return h.ChipWord(GetChipAttributeInfoOfPosition(s, layer, x, y), 0x20);
        default: return h.ChipWord(GetChipAttributeInfoOfPosition(s, layer, x, y), 0x24);
    }
}

// PARITY: VERIFIED FieldClass::GetReferencePosition @ 0x3cf57c..0x3cf588 (emu_ref op 21)
int32_t GetReferencePosition(int32_t a, int32_t b, int32_t c) {
    return static_cast<int32_t>(static_cast<uint32_t>(b) | static_cast<uint32_t>(a) << 20 |
                                static_cast<uint32_t>(c) << 8);
}

// PARITY: VERIFIED FieldClass::GetReferenceMap @ 0x3cf588..0x3cf764 (emu_ref op 22, table 0x31933a): type 0 the map's
// encount / battle words, type 1 the teleport (+0xdc30) / save (+0xdc31) bytes
int32_t GetReferenceMap(Host &h, int32_t target, int32_t type, int32_t index) {
    const fc::State &s = h.Charas();
    if (type == 1) {
        if (index == 1) return s.dc30;
        if (index == 0) return s.dc31;
    } else if (type == 0 && static_cast<uint32_t>(index) <= 11) {
        static constexpr int32_t kOff[12] = {0xad0, 0xac0, 0xad8, 0xae0, 0xdc58, 0xae8, 0, 0xadc, 0xae4, 0xad4,
                                             0xdc5c, 0xaec};
        if (index != 6) return h.MapWord(kOff[index]);
        const int32_t n = h.MapWord(0xac0);  // the sum of the encount records' word 1
        int32_t sum = 0;
        for (int32_t i = 0; i < n; ++i) sum = Add(h.EncountWord(Add(Mul(i, 6), 1)), sum);
        return sum;
    }
    h.Sprintf(kMapInvalid, {target, type, index}, nullptr);
    return 0;
}

// ---------------------------------------------------------------------------------------------------------------
// Event appear conditions

// PARITY: VERIFIED FieldClass::CheckEventAppear(char*) @ 0x3d07e8..0x3d0bfc (emu_ref op 23, tables 0x319346 /
// 0x31935b / 0x319352 / 0x31934c): the six appear slots from data +9 (an enable byte, then s_AppearIndexMaxs bytes):
// two flags, a variable condition, an item held, a member in the party, the field timer window
bool CheckEventAppear(Host &h, const uint8_t *data) {
    int32_t off = 9;
    for (int k = 0; k < 6; ++k) {
        const int32_t body = Add(off, 1);
        if (data[off] != 0) {
            switch (k) {
                case 0:
                case 1: {
                    const int32_t type = data[body];
                    const int32_t idx = fc::GetBuffToWord(data, Add(off, 2));
                    const int32_t want = data[off + 4];
                    if (!FlagMatch(FlagWord(h, type, idx), idx, want)) return false;
                    break;
                }
                case 2: {
                    const int32_t type = data[body];
                    const int32_t idx = fc::GetBuffToWord(data, Add(off, 2));
                    const int32_t value = fieldvar::GetBuffToLong(data, Add(off, 4));
                    const int32_t op = data[off + 8];
                    const int32_t v = h.GetVariable(type, idx);
                    if (!Compare(h, v, value, op)) return false;
                    break;
                }
                case 3: {
                    const int32_t id = fc::GetBuffToWord(data, body);
                    h.GetItemData(id);
                    if (h.BagSlot(id) == -1) return false;
                    if (h.BagCount(id) <= 0) return false;
                    break;
                }
                case 4:
                    if (!CheckEventAppearMember(h, fc::GetBuffToWord(data, body))) return false;
                    break;
                default: {
                    const int32_t t = fieldvar::GetBuffToLong(data, body);
                    bool valid;
                    if (!TimerMatch(h.TimerWord(), t, data[off + 5], &valid)) return false;
                    break;
                }
            }
        }
        off = Add(kAppearIndexMaxs[k], body);
    }
    return true;
}

// PARITY: VERIFIED FieldClass::CheckEventAppearFlag @ 0x3d0bfc..0x3d0d04 (emu_ref op 24, table 0x319360)
bool CheckEventAppearFlag(Host &h, int32_t type, int32_t index, int32_t want) {
    return FlagMatch(FlagWord(h, type, index), index, want);
}

// PARITY: VERIFIED FieldClass::CheckEventAppearVariable @ 0x3d0d04..0x3d0dfc (emu_ref op 25, table 0x319365)
bool CheckEventAppearVariable(Host &h, int32_t type, int32_t index, int32_t value, int32_t op) {
    const int32_t v = h.GetVariable(type, index);
    return Compare(h, v, value, op);
}

// PARITY: VERIFIED FieldClass::CheckEventAppearItem @ 0x3d0dfc..0x3d0e70 (emu_ref op 26)
bool CheckEventAppearItem(Host &h, int32_t id) {
    h.GetItemData(id);
    if (h.BagSlot(id) == -1) return false;
    return h.BagCount(id) > 0;
}

// PARITY: VERIFIED FieldClass::CheckEventAppearMember @ 0x3d0e70..0x3d0f50 (emu_ref op 27): GetReferenceParty type 2
// inlined for indexes 0..7 -- party slots 0..4, the control member, the member count, and index 7's invalid-param log
// with 0 (so member 0 always matches at the end)
bool CheckEventAppearMember(Host &h, int32_t member) {
    for (int32_t i = 0; i < 8; ++i) {
        int32_t id;
        if (i < 5) id = h.GetPartyMemberID(i);
        else if (i == 5) id = h.GetPartyMemberID(h.GetControlMemberPos());
        else if (i == 6) id = h.GetMemberNum();
        else {
            h.Sprintf(kPartyInvalid, {i, 0, 2}, nullptr);
            id = 0;
        }
        if (id == member) return true;
    }
    return false;
}

// PARITY: VERIFIED FieldClass::CheckEventAppearTimer @ 0x3d0f50..0x3d0fe4 (emu_ref op 28, table 0x31936e)
bool CheckEventAppearTimer(Host &h, int32_t t, int32_t mode) {
    bool valid;
    return TimerMatch(h.TimerWord(), t, mode, &valid);
}

}  // namespace ffd::game::fieldref
