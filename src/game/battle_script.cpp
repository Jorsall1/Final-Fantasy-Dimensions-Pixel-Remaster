// battle_script.cpp -- the battle-script VM's helpers (see battle_script.h). Each function cites its
// libjniproxy.so range; tools/parity/emu_bsc.py runs them against the original under unicorn.
//
// Out-of-image reads the original would make (a garbage depth, an unchecked index) read 0 here and
// out-of-image writes are dropped; the parity harness only generates in-image cases (documented in
// emu_bsc.py) and no game data reaches the others.
//
// This software may be modified and distributed under the terms of the MIT license.

// PARITY-FILE: GLUE the image / bsc.dat / table byte accessors (every ported function carries its own tag)

#include "game/battle_script.h"

#include <algorithm>
#include <cstring>

namespace ffd::game::btl {

namespace {

using ability::GameState;

// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
int32_t S32(const uint8_t *p) { return ability::S32(p); }
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
uint32_t U32(const uint8_t *p) { return static_cast<uint32_t>(ability::S32(p)); }
// PARITY: GLUE-ADAPTER a bounds-checked store into the original's memory
void W32(uint8_t *p, uint32_t v) { ability::W32Le(p, v); }
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
uint64_t U64(const uint8_t *p) {
    uint64_t v;
    std::memcpy(&v, p, 8);
    return v;
}
// PARITY: GLUE-ADAPTER a bounds-checked store into the original's memory
void W64(uint8_t *p, uint64_t v) { std::memcpy(p, &v, 8); }

// BattleClass image accessors by offset (the original's flat this + off).
// PARITY: GLUE-ADAPTER an address or a record of the original's memory
bool InImg(int64_t off, size_t n) { return off >= 0 && static_cast<uint64_t>(off) + n <= kBattleSize; }
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
int32_t BS32(const Battle &bt, int64_t off) { return InImg(off, 4) ? S32(&bt.b[static_cast<size_t>(off)]) : 0; }
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
uint8_t BU8(const Battle &bt, int64_t off) { return InImg(off, 1) ? bt.b[static_cast<size_t>(off)] : 0; }
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
uint64_t BU64(const Battle &bt, int64_t off) { return InImg(off, 8) ? U64(&bt.b[static_cast<size_t>(off)]) : 0; }
// PARITY: GLUE-ADAPTER a bounds-checked store into the original's memory
void BW32(Battle &bt, int64_t off, uint32_t v) {
    if (InImg(off, 4)) W32(&bt.b[static_cast<size_t>(off)], v);
}
// PARITY: GLUE-ADAPTER a bounds-checked store into the original's memory
void BW8(Battle &bt, int64_t off, uint8_t v) {
    if (InImg(off, 1)) bt.b[static_cast<size_t>(off)] = v;
}
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
uint32_t U32b(const Battle &bt, int64_t off) { return static_cast<uint32_t>(BS32(bt, off)); }
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
uint16_t BU16(const Battle &bt, int64_t off) {
    return InImg(off, 2) ? static_cast<uint16_t>(bt.b[static_cast<size_t>(off)] | bt.b[static_cast<size_t>(off) + 1] << 8) : 0;
}
// PARITY: GLUE-ADAPTER a bounds-checked store into the original's memory
void BW16(Battle &bt, int64_t off, uint16_t v) {
    if (InImg(off, 2)) {
        bt.b[static_cast<size_t>(off)] = static_cast<uint8_t>(v);
        bt.b[static_cast<size_t>(off) + 1] = static_cast<uint8_t>(v >> 8);
    }
}
// PARITY: GLUE-ADAPTER a bounds-checked store into the original's memory
void BW64(Battle &bt, int64_t off, uint64_t v) {
    if (InImg(off, 8)) W64(&bt.b[static_cast<size_t>(off)], v);
}

constexpr int64_t kDepth = 0x81c0, kFrames = 0x81cc, kFrameSize = 0x2c;
// The current frame's image offset: this + 0x81cc + (ldrsw depth) * 0x2c.
// PARITY: GLUE-ADAPTER an address or a record of the original's memory
int64_t Frame(const Battle &bt) { return kFrames + static_cast<int64_t>(BS32(bt, kDepth)) * kFrameSize; }
// The frame's +0x10 character as an actor index (ldrsw; cmp #0xc / csel hi: > 12 unsigned = none).
// PARITY: GLUE-ADAPTER an address or a record of the original's memory
int32_t CurIdx(const Battle &bt) { return BS32(bt, Frame(bt) + 0x10); }
// PARITY: GLUE-ADAPTER an address or a record of the original's memory
bool CurValid(const Battle &bt) { return static_cast<uint32_t>(CurIdx(bt)) <= 12u; }
// PARITY: GLUE-ADAPTER an address or a record of the original's memory
int64_t ActOff(int64_t i) { return static_cast<int64_t>(kActBase) + i * static_cast<int64_t>(kActSize); }

// A stored pointer's bytes (the image, the harness's free-standing actor, the mapped regions).
// PARITY: GLUE-ADAPTER an address or a record of the original's memory
const uint8_t *PtrBytes(const Battle &bt, uint64_t p, size_t n) {
    if (p >= bt.base && p - bt.base + n <= kBattleSize) return &bt.b[static_cast<size_t>(p - bt.base)];
    if (bt.ext_act && p >= bt.ext_ptr && p - bt.ext_ptr + n <= kActSize) return bt.ext_act + (p - bt.ext_ptr);
    return bt.Mem(p, n);
}
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
int32_t PtrS32(const Battle &bt, uint64_t p) {
    const uint8_t *q = PtrBytes(bt, p, 4);
    return q ? S32(q) : 0;
}

// The bsc.dat buffer reads (GetBuffToLong / GetBuffToWord: big endian; the table offsets native LE).
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
const uint8_t *Buf(const Battle &bt, int32_t off, size_t n) {
    if (!bt.bsc || off < 0 || static_cast<size_t>(off) + n > bt.bsc_size) return nullptr;
    return bt.bsc + off;
}
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
int32_t BufLE32(const Battle &bt, int32_t off) {
    const uint8_t *p = Buf(bt, off, 4);
    return p ? S32(p) : 0;
}
// GetBuffToLong(char *, int) @ 0x38219c.
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
int32_t BufBE32(const Battle &bt, int32_t off) {
    const uint8_t *p = Buf(bt, off, 4);
    return p ? static_cast<int32_t>(static_cast<uint32_t>(p[0]) << 24 | static_cast<uint32_t>(p[1]) << 16 |
                                    static_cast<uint32_t>(p[2]) << 8 | p[3])
             : 0;
}
// GetBuffToWord(char *, int) @ 0x382128.
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
int32_t BufBE16(const Battle &bt, int32_t off) {
    const uint8_t *p = Buf(bt, off, 2);
    return p ? static_cast<int16_t>(static_cast<uint16_t>(p[0] << 8 | p[1])) : 0;
}
// PARITY: GLUE-ADAPTER one ARM64 instruction (or its usual sequence) in C++
int32_t Wrap(int64_t v) { return static_cast<int32_t>(static_cast<uint32_t>(v)); }

// GameClass::GetItemData(int) @ 0x3e78a0: the 0x60-byte record for id < 0x280 (unsigned), else null.
// PARITY: GLUE-ADAPTER an address or a record of the original's memory
const uint8_t *ItemData(const GameState &g, int32_t id) {
    if (static_cast<uint32_t>(id) >= static_cast<uint32_t>(ability::kMaxItems)) return nullptr;
    const size_t o = static_cast<size_t>(id) * 0x60;
    return o + 0x60 <= g.t->items.size() ? g.t->items.data() + o : nullptr;
}
// PARITY: GLUE-ADAPTER an address or a record of the original's memory
const uint8_t *EnemyData(const GameState &g, int32_t id) { return ability::EnemyRecord(*g.t, id); }
// [GameClass+0x25338][id]: the bag count (an unchecked index in the original).
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
int32_t ItemCount(const GameState &g, int32_t id) {
    return id >= 0 && id < ability::kMaxItems ? g.item_count[static_cast<size_t>(id)] : 0;
}
// PARITY: GLUE-ADAPTER a bounds-checked store into the original's memory
void SetItemCount(GameState &g, int32_t id, int32_t v) {
    if (id >= 0 && id < ability::kMaxItems) g.item_count[static_cast<size_t>(id)] = v;
}
// ARM64 sdiv: x / 0 = 0, INT_MIN / -1 = INT_MIN.
// PARITY: GLUE-ADAPTER one ARM64 instruction (or its usual sequence) in C++
int32_t SDiv(int32_t a, int32_t b) {
    if (b == 0) return 0;
    if (b == -1) return Wrap(-static_cast<int64_t>(a));
    return a / b;
}
// A member field through BTLACT +0x8 (null: 0, where the original would fault).
// PARITY: GLUE-ADAPTER an address or a record of the original's memory
const uint8_t *MemberOf(const Battle &bt, const uint8_t *act) {
    const ability::MemberImage *m = bt.h->Member(U64(act + 8));
    return m ? m->data() : nullptr;
}
// The roster entry a stored MEMBER_STATUS pointer names (writable; null outside the 24 members).
// PARITY: GLUE-ADAPTER an address or a record of the original's memory
uint8_t *MemberMut(Battle &bt, uint64_t p) {
    if (p < bt.roster_base) return nullptr;
    const uint64_t d = p - bt.roster_base;
    if (d % ability::kMemberSize || d / ability::kMemberSize >= static_cast<uint64_t>(ability::kRosterSize)) return nullptr;
    return bt.g->roster[static_cast<size_t>(d / ability::kMemberSize)].data();
}
// The item id a BSC item access names: 0x1000 = the current character's +0x470 (the original reads it
// through a null BTLACT * when there is none: not generated, 0 here).
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_bsc
int32_t ItemIdOf(const Battle &bt, int32_t id) {
    if (id != 0x1000) return id;
    return CurValid(bt) ? BS32(bt, ActOff(CurIdx(bt)) + 0x470) : 0;
}

}  // namespace

// PARITY: VERIFIED GameClass::GetMoney @ 0x3e32c4..0x3e32e4 (money[GameClass+0x21730]); emu_bsc
int32_t GetMoney(const GameState &g) {
    return g.bag >= 0 && g.bag <= 2 ? g.money[static_cast<size_t>(g.bag)] : 0;
}

// PARITY: VERIFIED GameClass::SetMoney @ 0x3e32e4..0x3e3334 (MATH_MIN(MATH_MAX(v, 0), 99999999)); emu_bsc
void SetMoney(GameState &g, int32_t v) {
    const int32_t c = std::min(std::max(v, 0), 99999999);
    if (g.bag >= 0 && g.bag <= 2) g.money[static_cast<size_t>(g.bag)] = c;
}

// PARITY: VERIFIED BattleClass::InitBattleScript @ 0x382fac..0x38304c (BufferControl::Load hook); emu_bsc
bool InitBattleScript(Battle &bt) {
    const bool ok = bt.h->ScriptBufferLoad();
    if (!ok) return false;
    for (int j = 0; j < 32; ++j) {
        BW32(bt, kDepth, 0xffffffffu);
        const int64_t e = kFrames + kFrameSize * j;
        std::memset(&bt.b[static_cast<size_t>(e)], 0xff, 0x2c);
        BW32(bt, e + 0x18, 0xff);
    }
    std::memset(&bt.b[0x874c], 0, 0x280);
    std::memset(&bt.b[0x8b8c], 0, 0xe);
    return true;
}

// PARITY: VERIFIED BattleClass::InitActionActWork @ 0x38304c..0x383074; emu_bsc
void InitActionActWork(Battle &bt) {
    BW32(bt, 0x8134, 0);
    std::memset(&bt.b[0x8138], 0xff, 0x34);
}

// PARITY: VERIFIED BattleClass::IsBattleScriptEnable @ 0x383084..0x38310c (BufferControl::Get, GetBuffToLong / GetBuffToWord); emu_bsc
bool IsBattleScriptEnable(const Battle &bt, int32_t kind, int32_t type, int32_t id) {
    if (id == -1) return false;
    const int32_t base = BufLE32(bt, Wrap(static_cast<int64_t>(static_cast<uint32_t>(kind) << 2) + 4));
    const int32_t off = BufBE32(bt, Wrap(static_cast<int64_t>(base) + (static_cast<int64_t>(id) << 2)));
    const int32_t w = BufBE16(bt, Wrap(static_cast<int64_t>(Wrap(static_cast<int64_t>(base) + 2 * static_cast<int64_t>(type))) + off));
    return w >= 0;
}

// PARITY: VERIFIED BattleClass::StartBattleScript @ 0x38b578..0x38b70c (BufferControl::Get, GetBuffToLong / GetBuffToWord); emu_bsc
bool StartBattleScript(Battle &bt, int32_t kind, uint8_t *act, int32_t type, int32_t id) {
    if (BS32(bt, kDepth) > 0x1e) return false;
    BW64(bt, 0x81b8, bt.bsc_addr);  // BufferControl::Get() -> +0x81b8
    if (id == -1) return false;
    const int32_t base = BufLE32(bt, Wrap(static_cast<int64_t>(static_cast<uint32_t>(kind) << 2) + 4));
    const int32_t rel = BufBE32(bt, Wrap(static_cast<int64_t>(base) + (static_cast<int64_t>(id) << 2)));
    int32_t t = (act[0xb5] & 4) ? 2 : 4;  // type 4 with +0xb4 bit 10: the type-2 entry
    if (type != 4) t = type;
    int32_t pc = Wrap(static_cast<int64_t>(rel) + base);
    if (t == 100 || t == 4) {
        pc = Wrap(static_cast<int64_t>(pc) + 8);
        if (kind == 0 && t == 4) W32(act + 0x19c, static_cast<uint32_t>(S32(act + 0x19c)) + 1u);
    } else {
        const int32_t at = Wrap(static_cast<int64_t>(pc) + 2 * static_cast<int64_t>(t));
        const int32_t w = BufBE16(bt, at);
        if (w < 0) return false;
        pc = Wrap(static_cast<int64_t>(at) + w);
    }
    const int32_t d = Wrap(static_cast<int64_t>(BS32(bt, kDepth)) + 1);
    BW32(bt, kDepth, static_cast<uint32_t>(d));
    const int64_t e = kFrames + static_cast<int64_t>(d) * kFrameSize;
    BW32(bt, e + 0x14, static_cast<uint32_t>(pc));
    BW32(bt, e + 0, static_cast<uint32_t>(kind));
    BW32(bt, e + 4, static_cast<uint32_t>(type));
    BW32(bt, e + 0xc, U32(act + 4));
    BW32(bt, e + 0x18, 0xff);
    const uint32_t serial = static_cast<uint32_t>(BS32(bt, 0x8130)) + 1u;
    BW32(bt, e + 0x10, U32(act + 4));
    BW32(bt, e + 0x1c, U32(act + 4));
    BW32(bt, e + 0x20, U32(act + 4));
    BW32(bt, 0x8130, serial);
    BW64(bt, e + 0x24, ~uint64_t{0});
    BW32(bt, e + 8, serial);
    BW32(bt, 0x81c8, 0);
    W32(act + 0x174, 0xffffffffu);
    return true;
}

// PARITY: VERIFIED BattleClass::StartBottomMessage @ 0x397c48..0x397d7c (_FREE / _MALLOC, CalcStrLineCount /
// CreateStrParseMessage hooks; the d0 store is the 8 bytes at 0x6f3b8: {0, 16}); emu_bscexec op 10
void StartBottomMessage(Battle &bt, const std::string &line) {
    Hooks &h = *bt.h;
    BW16(bt, 0x7d78, 0x100);
    for (int64_t i = 0; i < static_cast<int64_t>(BS32(bt, 0x7d88)); ++i) {
        uint8_t *slot = bt.Mem(BU64(bt, 0x7d80) + 8 * static_cast<uint64_t>(i), 8);
        const uint64_t p = slot ? U64(slot) : 0;
        if (!p) continue;
        h.FreeMem(p);
        if (uint8_t *s2 = bt.Mem(BU64(bt, 0x7d80) + 8 * static_cast<uint64_t>(i), 8)) W64(s2, 0);
    }
    if (const uint64_t l = BU64(bt, 0x7d80)) h.FreeMem(l);
    std::memset(&bt.b[0x7d80], 0, 0x10);
    BW16(bt, 0x7d78, 1);
    BW32(bt, 0x7d98, 0xc);
    std::memset(&bt.b[0x7d9c], 0, 0xd);  // str xzr [+0x7d9c]; stur xzr [+0x7da1]
    BW32(bt, 0x7dac, 0xffffffffu);
    BW32(bt, 0x7d90, 0);
    BW32(bt, 0x7d94, 0x10);
    const int32_t n = h.StrLineCount(line);
    BW32(bt, 0x7d88, static_cast<uint32_t>(n));
    const uint64_t list = h.Malloc(static_cast<int32_t>(static_cast<uint32_t>(n) << 3));
    BW64(bt, 0x7d80, list);
    h.CreateStrParseMessage(line, list);
    BW32(bt, 0x7d8c, 0);
    BW32(bt, 0x7da4, 10);
}

// PARITY: VERIFIED BattleClass::CheckBattleScriptState @ 0x3a95b4..0x3a95c8; emu_bsc
bool CheckBattleScriptState(const Battle &bt) { return BS32(bt, kDepth) >= 0; }

// PARITY: VERIFIED BattleClass::SearchCharacter @ 0x3a95f8..0x3a9660 (GOT 0x45ca60 party slots); emu_bsc
uint64_t SearchCharacter(const Battle &bt, int32_t id, int32_t enemy) {
    const int32_t lo = enemy == 0 ? 0 : 5;
    const int32_t hi = enemy == 0 ? bt.party_slots : 13;
    for (int32_t i = lo; i < hi; ++i) {
        const int64_t a = ActOff(i);
        if (BU8(bt, a) != 0 && BS32(bt, a + 0x10) == id) return bt.base + static_cast<uint64_t>(a);
    }
    return 0;
}

// PARITY: VERIFIED BattleClass::EndBattleScript @ 0x3a9660..0x3a967c; emu_bsc
void EndBattleScript(Battle &bt) {
    const int32_t d = BS32(bt, kDepth);
    if (d >= 0) BW32(bt, kDepth, static_cast<uint32_t>(d - 1));
}

// PARITY: VERIFIED BattleClass::GetBscCharacter @ 0x3a99b0..0x3a99e4; emu_bsc
uint64_t GetBscCharacter(const Battle &bt) {
    return CurValid(bt) ? bt.base + static_cast<uint64_t>(ActOff(CurIdx(bt))) : 0;
}

// PARITY: VERIFIED BattleClass::BSC_GetFlag @ 0x3a99e4..0x3a9bb4 (tables 0x318539 / 0x318543 / 0x31853f; FieldClass::IsFlagEnabled hook); emu_bsc
bool BscGetFlag(Battle &bt, int32_t kind, int32_t idx) {
    const bool valid = CurValid(bt);
    const int64_t a = valid ? ActOff(CurIdx(bt)) : 0;
    switch (static_cast<uint32_t>(kind)) {
        case 0:
            return valid && BU8(bt, a + idx + 0x260) != 0;
        case 1: {
            if (!valid) return false;
            const uint32_t sub = static_cast<uint32_t>(idx) & 0xfffu;
            if (idx & 0x8000) {
                switch (sub) {
                    case 0: return BU8(bt, a + 0x62f) != 0;
                    case 1: return BU8(bt, a + 0x630) != 0;
                    case 2: return BU8(bt, a + 0x631) != 0;
                    case 3: return BU8(bt, a + 0x15c) != 0;
                    default: return false;
                }
            }
            const uint32_t bit = 1u << (sub & 31);
            switch (static_cast<uint32_t>(idx) & 0xf000u) {
                case 0x3000: return (static_cast<uint32_t>(BS32(bt, a + 0xc0)) & bit) != 0;
                case 0x2000: return (static_cast<uint32_t>(BS32(bt, a + 0xbc)) & bit) != 0;
                case 0x1000: return (static_cast<uint32_t>(BS32(bt, a + 0xb8)) & bit) != 0;
                default: return false;
            }
        }
        case 2:
            return BU8(bt, 0x874c + static_cast<int64_t>(idx)) != 0;
        case 3:
            return bt.h->FieldFlag(2, idx);
        case 4:
            return bt.h->FieldFlag(4, idx);
        case 5: {
            const uint32_t t = static_cast<uint32_t>(idx) & 0xf000u;
            if (t == 0x8000) {
                switch (static_cast<uint32_t>(idx) & 0xfffu) {
                    case 0: return BU8(bt, 0x6e0c) != 0;
                    case 1: return BU8(bt, 0x6e0c + 0x6f) != 0;
                    case 2: return BU8(bt, 0x6e0c + 0x70) != 0;
                    case 3: return BU8(bt, 0x6e0c + 0x71) != 0;
                    default: return false;
                }
            }
            const uint32_t bit = 1u << (static_cast<uint32_t>(idx) & 31);
            if (t == 0x1000) return (static_cast<uint32_t>(BS32(bt, 0x6e0c + 0xfe0)) & bit) != 0;
            if (t == 0) return (static_cast<uint32_t>(BS32(bt, 0x6e0c + 0xfdc)) & bit) != 0;
            return false;
        }
        default:
            return false;
    }
}

namespace {
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_bsc
void SetBit(Battle &bt, int64_t off, uint32_t bit, bool v) {
    const uint32_t w = static_cast<uint32_t>(BS32(bt, off));
    BW32(bt, off, v ? (w | bit) : (w & ~bit));
}
}  // namespace

// PARITY: VERIFIED BattleClass::BSC_SetFlag @ 0x3a9bb4..0x3a9dc0 (tables 0x318547 / 0x31854d; FieldClass::SetFlag hook); emu_bsc
void BscSetFlag(Battle &bt, int32_t kind, int32_t idx, bool v) {
    const bool valid = CurValid(bt);
    const int64_t a = valid ? ActOff(CurIdx(bt)) : 0;
    const uint8_t b = v ? 1 : 0;
    switch (static_cast<uint32_t>(kind)) {
        case 0:
            if (valid) BW8(bt, a + idx + 0x260, b);
            return;
        case 1: {
            if (!valid) return;
            const uint32_t sub = static_cast<uint32_t>(idx) & 0xfffu;
            if (idx & 0x8000) {
                if (sub == 2) BW8(bt, a + 0x631, b);
                else if (sub == 1) BW8(bt, a + 0x630, b);
                else if (sub == 0) BW8(bt, a + 0x62f, b);
                return;
            }
            const uint32_t bit = 1u << (sub & 31);
            switch (static_cast<uint32_t>(idx) & 0xf000u) {
                case 0x3000: SetBit(bt, a + 0xc0, bit, v); return;
                case 0x2000: SetBit(bt, a + 0xbc, bit, v); return;
                case 0x1000: SetBit(bt, a + 0xb8, bit, v); return;
                default: return;
            }
        }
        case 2:
            BW8(bt, 0x874c + static_cast<int64_t>(idx), b);
            return;
        case 3:
            bt.h->SetFieldFlag(2, idx, v);
            return;
        case 4:
            bt.h->SetFieldFlag(4, idx, v);
            return;
        case 5: {
            if (idx & 0x8000) {
                switch (static_cast<uint32_t>(idx) & 0xfffu) {
                    case 0: BW8(bt, 0x6e0c, b); return;
                    case 1: BW8(bt, 0x6e0c + 0x6f, b); return;
                    case 2: BW8(bt, 0x6e0c + 0x70, b); return;
                    case 3: BW8(bt, 0x6e0c + 0x71, b); return;
                    default: return;
                }
            }
            const uint32_t bit = 1u << (static_cast<uint32_t>(idx) & 31);
            const uint32_t t = static_cast<uint32_t>(idx) & 0xf000u;
            if (t == 0x1000) SetBit(bt, 0x6e0c + 0xfe0, bit, v);
            else if (t == 0) SetBit(bt, 0x6e0c + 0xfdc, bit, v);
            return;
        }
        default:
            return;
    }
}

// PARITY: VERIFIED BattleClass::BSC_GetValue @ 0x3a9dc0..0x3a9f64 (table 0x318551; GetItemData, GameClass::Rand, GetParamValue / GetOtherValue tails); emu_bsc
int32_t BscGetValue(Battle &bt, int32_t kind, int32_t v) {
    switch (static_cast<uint32_t>(kind)) {
        case 0:
            return v;
        case 3:
            return BS32(bt, 0x87cc + 4 * static_cast<int64_t>(v));
        case 4: {
            int32_t id = static_cast<int32_t>(static_cast<uint32_t>(v) >> 16);
            id = ItemIdOf(bt, id);
            const uint8_t *it = ItemData(*bt.g, id);
            if (!it) return 0;
            const uint32_t sub = static_cast<uint32_t>(v) & 0xffffu;
            if (sub == 1) return ability::S16(it + 0x38);
            if (sub == 0) return ItemCount(*bt.g, id);
            return 0;
        }
        case 5: {
            const int32_t lo = static_cast<int32_t>(static_cast<uint32_t>(v) >> 16);
            const int32_t d = Wrap(static_cast<int64_t>(static_cast<uint32_t>(v) & 0xffffu) - lo);
            if (d < 0) return lo;
            return Wrap(static_cast<int64_t>(bt.h->Rand(Wrap(static_cast<int64_t>(d) + 1))) + lo);
        }
        case 6:
            return BscGetOtherValue(bt, v);
        default: {  // 1, 2 and anything above 6
            if (!CurValid(bt)) return 0;
            const int64_t a = ActOff(CurIdx(bt));
            if (kind == 2) return BscGetParamValue(bt, &bt.b[static_cast<size_t>(a)], v);
            if (kind == 1) return BS32(bt, a + 4 * static_cast<int64_t>(v) + 0x270);
            return 0;
        }
    }
}

// PARITY: VERIFIED BattleClass::BSC_SetValue @ 0x3a9f64..0x3aa0f0 (tables 0x318558 / 0x31855e; SetParamValue tail, GameClass::SetMoney / AddItem); emu_bsc
void BscSetValue(Battle &bt, int32_t kind, int32_t a, int32_t v) {
    switch (static_cast<uint32_t>(kind) - 1u) {
        case 0:
            if (CurValid(bt)) BW32(bt, ActOff(CurIdx(bt)) + 4 * static_cast<int64_t>(a) + 0x270, static_cast<uint32_t>(v));
            return;
        case 1:
            BscSetParamValue(bt, a, v);
            return;
        case 2:
            BW32(bt, 0x87cc + 4 * static_cast<int64_t>(a), static_cast<uint32_t>(v));
            return;
        case 3: {
            const int32_t id = ItemIdOf(bt, static_cast<int32_t>(static_cast<uint32_t>(a) >> 16));
            if ((static_cast<uint32_t>(a) & 0xffffu) != 0) return;
            SetItemCount(*bt.g, id, v);
            AddItem(*bt.g, id, 0);
            return;
        }
        case 5:
            BscSetOtherValue(bt, a, v);
            return;
        default:
            return;
    }
}

// PARITY: VERIFIED BattleClass::BSC_GetStatus @ 0x3aa0f0..0x3aa190 (table 0x318592); emu_bsc
int32_t BscGetStatus(const Battle &bt, int32_t k) {
    if (!CurValid(bt) || static_cast<uint32_t>(k) > 9u) return 0;
    const int64_t a = ActOff(CurIdx(bt));
    switch (k) {
        case 0: return BS32(bt, a + 0xb4);
        case 1: return BS32(bt, a + 0xb8);
        case 6: return BS32(bt, a + 0x84);
        case 7: return BS32(bt, a + 0x1a4);
        case 8: return BS32(bt, a + 0x1a8);
        case 9: return BS32(bt, a + 0x94);
        default: return BS32(bt, a + 0x6c + 4 * static_cast<int64_t>(k - 1));  // 2..5: +0x70..+0x7c
    }
}

// PARITY: VERIFIED BattleClass::BSC_SetStatus @ 0x3aa190..0x3aa228 (table 0x31859c); emu_bsc
void BscSetStatus(Battle &bt, int32_t k, int32_t v) {
    if (!CurValid(bt) || static_cast<uint32_t>(k) > 9u) return;
    const int64_t a = ActOff(CurIdx(bt));
    const uint32_t u = static_cast<uint32_t>(v);
    switch (k) {
        case 0: BW32(bt, a + 0xb4, u); return;
        case 1: BW32(bt, a + 0xb8, u); return;
        case 6: BW32(bt, a + 0x84, u); return;
        case 7: BW32(bt, a + 0x1a4, u); return;
        case 8: BW32(bt, a + 0x1a8, u); return;
        case 9: BW32(bt, a + 0x94, u); return;
        default: BW32(bt, a + 0x6c + 4 * static_cast<int64_t>(k - 1), u); return;
    }
}

// PARITY: VERIFIED BattleClass::BSC_SearchCharacter @ 0x3aa228..0x3aa3c0 (table 0x3185a6; GOT 0x45ca60 party slots); emu_bsc
uint64_t BscSearchCharacter(const Battle &bt, int32_t kind, int32_t v) {
    switch (static_cast<uint32_t>(kind)) {
        case 0:  // the frame's +0xc actor, unchecked
            return bt.base + static_cast<uint64_t>(ActOff(BS32(bt, Frame(bt) + 0xc)));
        case 1:
            for (int32_t i = 0; i < bt.party_slots; ++i) {
                const int64_t a = ActOff(i);
                if (BU8(bt, a) != 0 && BS32(bt, a + 0x10) == v) return bt.base + static_cast<uint64_t>(a);
            }
            return 0;
        case 2:
            for (int32_t i = 5; i < 13; ++i) {
                const int64_t a = ActOff(i);
                if (BU8(bt, a) != 0 && BS32(bt, a + 0x10) == v) return bt.base + static_cast<uint64_t>(a);
            }
            return 0;
        case 3:
            if (v < 0 || BS32(bt, 0x7e9c) <= v) return 0;
            return BU64(bt, 0x7ea0 + 8 * static_cast<int64_t>(v));
        default:
            return 0;
    }
}

// PARITY: VERIFIED BattleClass::BSC_TargetSave @ 0x3aa61c..0x3aa690; emu_bsc
void BscTargetSave(Battle &bt, int32_t k) {
    if (static_cast<uint32_t>(k) > 8u) return;
    const int32_t n = BS32(bt, 0x7e9c);
    BW32(bt, 0x8b6c + 4 * static_cast<int64_t>(k), static_cast<uint32_t>(n));
    for (int32_t i = 0; i < n; ++i) {
        const int64_t dst = 0x89cc + 0x34 * static_cast<int64_t>(k) + 4 * static_cast<int64_t>(i);
        const uint64_t p = BU64(bt, 0x7ea0 + 8 * static_cast<int64_t>(i));
        BW32(bt, dst, 0xffffffffu);
        if (p) BW32(bt, dst, static_cast<uint32_t>(PtrS32(bt, p + 4)));
    }
}

// PARITY: VERIFIED BattleClass::BSC_TargetLoad @ 0x3aa690..0x3aa7e4 (scalar and NEON paths); emu_bsc
void BscTargetLoad(Battle &bt, int32_t k) {
    if (static_cast<uint32_t>(k) > 8u) return;
    const int32_t n = BS32(bt, 0x8b6c + 4 * static_cast<int64_t>(k));
    BW32(bt, 0x7e9c, static_cast<uint32_t>(n));
    for (int32_t i = 0; i < n; ++i) {
        const int32_t id = BS32(bt, 0x89cc + 0x34 * static_cast<int64_t>(k) + 4 * static_cast<int64_t>(i));
        const uint64_t p = id < 0 ? 0 : bt.base + kActBase + static_cast<uint64_t>(static_cast<uint32_t>(id)) * kActSize;
        BW64(bt, 0x7ea0 + 8 * static_cast<int64_t>(i), p);
    }
}

// PARITY: VERIFIED BattleClass::BSC_SetCharacter @ 0x3aa7e4..0x3aa830; emu_bsc
void BscSetCharacter(Battle &bt, int32_t kind, int32_t v) {
    const uint64_t p = BscSearchCharacter(bt, kind, v);
    const int32_t id = p ? PtrS32(bt, p + 4) : -1;
    BW32(bt, Frame(bt) + 0x10, static_cast<uint32_t>(id));
}

// PARITY: VERIFIED BattleClass::BSC_SetAttackStatus @ 0x3aa830..0x3aa938; emu_bsc
void BscSetAttackStatus(uint8_t *act, int32_t bits) {
    static const struct { int off; uint32_t mask; } kBits[12] = {
        {0xb8, 0x2000}, {0xb8, 0x4000}, {0xb8, 0x8000}, {0xc0, 0x20},  {0xc0, 0x40},   {0xc0, 0x80},
        {0xc0, 0x800},  {0xc0, 0x1000}, {0xc0, 0x2000}, {0xc0, 0x4000}, {0xc0, 0x8000}, {0xc0, 0x40000},
    };
    for (int b = 0; b < 12; ++b)
        if ((bits >> b) & 1) W32(act + kBits[b].off, U32(act + kBits[b].off) | kBits[b].mask);
    if ((bits >> 12) & 1) W32(act + 0xc0, U32(act + 0xc0) & 0xfffff7ffu);
}

// PARITY: VERIFIED BattleClass::BSC_ClearAttackStatus @ 0x3aa938..0x3aa95c; emu_bsc
void BscClearAttackStatus(uint8_t *act) {
    W32(act + 0xb8, U32(act + 0xb8) & 0xffff1fffu);
    W32(act + 0xc0, U32(act + 0xc0) & 0xfffb071fu);
}

// PARITY: VERIFIED BattleClass::BSC_SetParamValue @ 0x3ab008..0x3ab25c (table 0x3185c6; SetChrWaitAnim / SetPlayerBasePos tails); emu_bsc
void BscSetParamValue(Battle &bt, int32_t k, int32_t v) {
    if (!CurValid(bt)) return;
    uint8_t *act = bt.Act(CurIdx(bt));
    const int32_t val = (v < 0 && k < 100) ? 0 : v;
    const uint32_t u = static_cast<uint32_t>(val);
    const auto max0 = [](int32_t x) { return std::max(0, x); };  // MATH_MAX(0, x)
    switch (static_cast<uint32_t>(k)) {
        case 0: W32(act + 0x19c, u); return;
        case 1: W32(act + 0x1a0, u); return;
        case 2: W32(act + 0x28, u); return;
        case 3: W32(act + 0x2c, u); return;
        case 4: W32(act + 0x34, u); return;
        case 5: {
            W32(act + 0x30, u);
            const int32_t m = S32(act + 0x2c);
            const int32_t m8 = (m < 0 ? Wrap(static_cast<int64_t>(m) + 7) : m) >> 3;
            const uint32_t old = U32(act + 0xb8);
            const uint32_t nw = (old & ~(1u << 29)) | (val <= m8 ? 1u << 29 : 0u);
            W32(act + 0xb8, nw);
            if (old != nw && !bt.h->ScriptCalleeOverride(0, act)) SetChrWaitAnim(bt, act);
            return;
        }
        case 6: W32(act + 0x38, u); return;
        case 7: W32(act + 0x30, static_cast<uint32_t>(max0(Wrap(static_cast<int64_t>(S32(act + 0x2c)) - val)))); return;
        case 8: W32(act + 0x38, static_cast<uint32_t>(max0(Wrap(static_cast<int64_t>(S32(act + 0x34)) - val)))); return;
        case 9:
            W32(act + 0x30, static_cast<uint32_t>(max0(Wrap(static_cast<int64_t>(S32(act + 0x2c)) * val) / 100)));
            return;
        case 10:
            W32(act + 0x38, static_cast<uint32_t>(max0(Wrap(static_cast<int64_t>(S32(act + 0x34)) * val) / 100)));
            return;
        case 11: W32(act + 0x4c, u); return;
        case 12: W32(act + 0x54, u); return;
        case 13: W32(act + 0x58, u); return;
        case 14: W32(act + 0x5c, u); return;
        case 15: W32(act + 0x60, u); return;
        case 16: W32(act + 0x64, u); return;
        case 17: W32(act + 0x3c, u); return;
        case 18: W32(act + 0x40, u); return;
        case 19: W32(act + 0x48, u); return;
        case 20: W32(act + 0x44, u); return;
        case 21: W32(act + 0x68, u); return;
        case 22: W32(act + 0x148, u); return;
        case 23: W32(act + 0x150, u); return;
        case 24: W32(act + 0x138, u); return;
        case 25: W32(act + 0x140, u); return;
        case 26: W32(act + 0x144, u); return;
        case 27: W32(act + 0x14c, u); return;
        case 50:
            W32(act + 0xa0, u & 1u);
            if (!bt.h->ScriptCalleeOverride(1, act)) SetPlayerBasePos(bt, act);
            return;
        case 53: W32(act + 0x174, u); return;
        case 54: W32(act + 0xa4, u); return;
        case 100: W32(act + 0xc8, u); return;
        case 101: W32(act + 0xd0, u); return;
        case 102: W32(act + 0xcc, u); return;
        case 103: W32(act + 0xd4, u); return;
        default: {  // 0x3ab1fc: 200..243 the +0x1b0 words
            const uint32_t j = static_cast<uint32_t>(k) - 200u;
            if (j <= 0x2bu) W32(act + 0x1b0 + 4 * j, u);
            return;
        }
    }
}

// PARITY: VERIFIED BattleClass::BSC_SetItemParam @ 0x3ab25c..0x3ab2dc (GameClass::AddItem); emu_bsc
void BscSetItemParam(Battle &bt, int32_t id, int32_t sub, int32_t v) {
    id = ItemIdOf(bt, id);
    if (sub != 0) return;
    SetItemCount(*bt.g, id, v);
    AddItem(*bt.g, id, 0);
}

// PARITY: VERIFIED BattleClass::BSC_SetOtherValue @ 0x3ab2dc..0x3ab360 (table 0x31862e; GameClass::SetMoney); emu_bsc
void BscSetOtherValue(Battle &bt, int32_t k, int32_t v) {
    const uint32_t u = static_cast<uint32_t>(v);
    switch (static_cast<uint32_t>(k)) {
        case 0: SetMoney(*bt.g, v); return;
        case 1: BW32(bt, 0x7e04, u); return;
        case 2: BW32(bt, 0x7e08, u); return;
        case 3: BW32(bt, 0x7e0c, u); return;
        case 4: BW32(bt, 0x7e14, u); return;
        case 5: BW32(bt, 0x7e10, u); return;
        case 51: BW32(bt, 0x7dc0, u); return;
        case 100: BW32(bt, 0x8bc4, u); return;
        default: return;
    }
}

// PARITY: VERIFIED BattleClass::BSC_GetItemParam @ 0x3ab360..0x3ab414 (GetItemData); emu_bsc
int32_t BscGetItemParam(Battle &bt, int32_t id, int32_t sub) {
    id = ItemIdOf(bt, id);
    const uint8_t *it = ItemData(*bt.g, id);
    if (!it) return 0;
    if (sub == 1) return ability::S16(it + 0x38);
    if (sub == 0) return ItemCount(*bt.g, id);
    return 0;
}

// PARITY: VERIFIED BattleClass::BSC_GetOtherValue @ 0x3ab414..0x3ab5e8 (table 0x318662; GameClass::GetMoney; GetEnemyData's unused result); emu_bsc
int32_t BscGetOtherValue(Battle &bt, int32_t k) {
    // The level averages (102 the party side, 103 the enemies): KO / stone (+0xb4 & 0xc0) skipped;
    // the party loop walks party_slots + 1 actors (the original's inclusive bound).
    const auto average = [&](int32_t first, int32_t count) {
        int32_t n = 0, sum = 0;
        for (int32_t i = 0; i < count; ++i) {
            const int64_t a = ActOff(first + i);
            if (BU8(bt, a) == 0 || (BU8(bt, a + 0xb4) & 0xc0)) continue;
            ++n;
            sum = Wrap(static_cast<int64_t>(BS32(bt, a + 0x28)) + sum);
        }
        return n ? SDiv(sum, n) : 0;
    };
    switch (static_cast<uint32_t>(k)) {
        case 0: return GetMoney(*bt.g);
        case 1: return BS32(bt, 0x7e04);
        case 2: return BS32(bt, 0x7e08);
        case 3: return BS32(bt, 0x7e0c);
        case 4: return BS32(bt, 0x7e14);
        case 5: return BS32(bt, 0x7e10);
        case 50: return BS32(bt, 0x7de0);
        case 51: return BS32(bt, 0x7dc0);
        case 52: return SDiv(BS32(bt, 0x7dc0), BS32(bt, 0x7de0));
        case 100: return BS32(bt, 0x8bc4);
        case 101: return BS32(bt, 0x7e9c);
        case 102:
            if (bt.party_slots < 0) return 0;
            return average(0, bt.party_slots + 1);
        case 103: return average(5, 8);
        case 104: return BS32(bt, 0x7dfc);
        case 105: return BS32(bt, 0x7e00);
        default: return 0;
    }
}

// PARITY: VERIFIED BattleClass::BSC_GetParamValue @ 0x3ab5e8..0x3ab828 (table 0x3186cc; GetEnemyData, MEMBER_STATUS through +0x8); emu_bsc
int32_t BscGetParamValue(Battle &bt, const uint8_t *act, int32_t k) {
    const bool enemy = S32(act + 0x14) != 0;
    const uint8_t *rec = enemy ? EnemyData(*bt.g, S32(act + 0x10)) : nullptr;
    const uint8_t *mem = enemy ? nullptr : MemberOf(bt, act);
    switch (static_cast<uint32_t>(k)) {
        case 0: return S32(act + 0x19c);
        case 1: return S32(act + 0x1a0);
        case 2: return S32(act + 0x28);
        case 3: return S32(act + 0x2c);
        case 4: return S32(act + 0x34);
        case 5: return S32(act + 0x30);
        case 6: return S32(act + 0x38);
        case 7: return Wrap(static_cast<int64_t>(S32(act + 0x2c)) - S32(act + 0x30));
        case 8: return Wrap(static_cast<int64_t>(S32(act + 0x34)) - S32(act + 0x38));
        case 9: return SDiv(Wrap(static_cast<int64_t>(S32(act + 0x30)) * 100), S32(act + 0x2c));
        case 10: return SDiv(Wrap(static_cast<int64_t>(S32(act + 0x38)) * 100), S32(act + 0x34));
        case 11: return S32(act + 0x4c);
        case 12: return S32(act + 0x54);
        case 13: return S32(act + 0x58);
        case 14: return S32(act + 0x5c);
        case 15: return S32(act + 0x60);
        case 16: return S32(act + 0x64);
        case 17: return S32(act + 0x3c);
        case 18: return S32(act + 0x40);
        case 19: return S32(act + 0x48);
        case 20: return S32(act + 0x44);
        case 21: return S32(act + 0x68);
        case 22: return S32(act + 0x148);
        case 23: return S32(act + 0x150);
        case 24: return S32(act + 0x138);
        case 25: return S32(act + 0x140);
        case 26: return S32(act + 0x144);
        case 27: return S32(act + 0x14c);
        case 50: return S32(act + 0xa0);
        case 51: return S32(act + 0x14);
        case 52: return enemy ? rec[9] : (mem ? mem[0x31] : 0);
        case 53: return S32(act + 0x174);
        case 54: return S32(act + 0xa4);
        case 55: return S32(act + 4);
        case 56: return enemy ? S32(act + 0x10) : (mem ? static_cast<int8_t>(mem[0x30]) : 0);
        case 100: return S32(act + 0xc8);
        case 101: return S32(act + 0xd0);
        case 102: return S32(act + 0xcc);
        case 103: return S32(act + 0xd4);
        case 110: return rec ? ability::S16(rec + 0x44) : 0;
        case 111: return rec ? rec[0x3f] : 0;
        case 112: return rec ? S32(rec + 0x14) : 0;
        default: {
            const uint32_t j = static_cast<uint32_t>(k) - 200u;
            if (static_cast<uint32_t>(k) > 0x70u && j <= 0x2bu) return S32(act + 0x1b0 + 4 * j);
            const uint32_t j2 = static_cast<uint32_t>(k) - 250u;
            if (j2 <= 0x1fu && mem) return S32(mem + 0x138 + 4 * j2);
            return 0;
        }
    }
}

// ---- Milestone 61: BSC_SetTarget, BSC_SetAction, BattleScriptExec part 1 ----

namespace {

// The BattleScriptExec / BSC_SetAction / BSC_SetTarget callees (verified ports; the harness records them).
// PARITY: GLUE-ADAPTER one call handed on (the harness records it)
void CallSetCommand(Battle &bt, uint8_t *act, int32_t cmd) {
    if (!bt.h->ExecCalleeOverride(0, act, cmd, 0, 0)) SetCommand(bt, act, cmd);
}
// PARITY: GLUE-ADAPTER one call handed on (the harness records it)
void CallResetAction(Battle &bt, uint8_t *act) {
    if (!bt.h->ExecCalleeOverride(1, act, 0, 0, 0)) ResetAction(bt, act);
}
// PARITY: GLUE-ADAPTER one call handed on (the harness records it)
void CallClearCommand(Battle &bt, uint8_t *act) {
    if (!bt.h->ExecCalleeOverride(2, act, 0, 0, 0)) ClearCommand(bt, act);
}
// PARITY: GLUE-ADAPTER one call handed on (the harness records it)
void CallClsChrGuard(Battle &bt, uint8_t *act) {
    if (!bt.h->ExecCalleeOverride(3, act, 0, 0, 0)) ClsChrGuard(bt, act);
}
// PARITY: GLUE-ADAPTER one call handed on (the harness records it)
void CallClsWaitEffect(Battle &bt, uint8_t *act) {
    if (!bt.h->ExecCalleeOverride(4, act, 0, 0, 0)) ClsWaitEffect(bt, act);
}
// PARITY: GLUE-ADAPTER one call handed on (the harness records it)
void CallInitATBWait(Battle &bt, uint8_t *act) {
    if (!bt.h->ExecCalleeOverride(5, act, 0, 0, 0)) InitATBWait(bt, act);
}
// PARITY: GLUE-ADAPTER one call handed on (the harness records it)
void CallSetAtkTargetBuf(Battle &bt, int32_t kind, uint8_t *act, uint64_t target, int32_t flags) {
    if (!bt.h->ExecCalleeOverride(6, act, kind, flags, target)) SetAtkTargetBuf(bt, kind, act, target, flags);
}
// PARITY: GLUE-ADAPTER one call handed on (the harness records it)
void CallSetPlayAction(Battle &bt, uint8_t *act, int32_t kind) {
    if (!bt.h->ExecCalleeOverride(7, act, kind, 0, 0)) SetPlayAction(bt, act, kind);
}
// PARITY: GLUE-ADAPTER one call handed on (the harness records it)
void CallSetStartAction(Battle &bt, uint8_t *act, int32_t action, bool keep) {
    if (!bt.h->ExecCalleeOverride(8, act, action, keep ? 1 : 0, 0)) SetStartAction(bt, act, action, keep);
}
// PARITY: GLUE-ADAPTER one call handed on (the harness records it)
void CallCheckEnemyPosition(Battle &bt) {
    if (!bt.h->ExecCalleeOverride(9, nullptr, 0, 0, 0)) CheckEnemyPosition(bt);
}

// PARITY: GLUE-ADAPTER an address or a record of the original's memory
const uint8_t *CmdAbility(const GameState &g, int32_t id) { return ability::CommandAbilityRecord(*g.t, id); }
// GetMgcData(id) @ 0x3e27c8 ([GameClass+0x343c0] + id * 0x58, unchecked): a zero record outside the table.
// PARITY: GLUE-ADAPTER an address or a record of the original's memory
const uint8_t *MgcData(const GameState &g, int32_t id) {
    static const uint8_t kZero[0x58] = {};
    if (id < 0 || static_cast<size_t>(id + 1) * 0x58 > g.t->magic.size()) return kZero;
    return g.t->magic.data() + static_cast<size_t>(id) * 0x58;
}

// The script code: [BattleClass+0x81b8] (BufferControl::Get's pointer) + offset.
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
const uint8_t *Code(const Battle &bt, int64_t off, size_t n) {
    const uint64_t a = BU64(bt, 0x81b8) + static_cast<uint64_t>(off);
    if (bt.bsc && a >= bt.bsc_addr && a - bt.bsc_addr + n <= bt.bsc_size) return bt.bsc + (a - bt.bsc_addr);
    return bt.Mem(a, n);
}
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
int32_t CB(const Battle &bt, int64_t off) {
    const uint8_t *p = Code(bt, off, 1);
    return p ? p[0] : 0;
}
// GetBuffToWord(char *, int) @ 0x382128 / GetBuffToLong(char *, int) @ 0x38219c on the code pointer.
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
int32_t CW(const Battle &bt, int64_t off) {
    const uint8_t *p = Code(bt, off, 2);
    return p ? static_cast<int16_t>(static_cast<uint16_t>(p[0] << 8 | p[1])) : 0;
}
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
int32_t CL(const Battle &bt, int64_t off) {
    const uint8_t *p = Code(bt, off, 4);
    return p ? static_cast<int32_t>(static_cast<uint32_t>(p[0]) << 24 | static_cast<uint32_t>(p[1]) << 16 |
                                    static_cast<uint32_t>(p[2]) << 8 | p[3])
             : 0;
}
// PARITY: GLUE-ADAPTER one ARM64 instruction (or its usual sequence) in C++
int32_t Add(int32_t a, int64_t b) { return Wrap(static_cast<int64_t>(a) + b); }

// A stored pointer's 64-bit word (the image or a mapped region).
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
uint64_t PtrU64(const Battle &bt, uint64_t p) {
    const uint8_t *q = PtrBytes(bt, p, 8);
    return q ? U64(q) : 0;
}
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
uint8_t PtrU8(const Battle &bt, uint64_t p) {
    const uint8_t *q = PtrBytes(bt, p, 1);
    return q ? q[0] : 0;
}
// The actor's sprite object ([BTLACT +0x648]) bytes.
// PARITY: GLUE-ADAPTER an address or a record of the original's memory
uint8_t *Obj(const Battle &bt, int64_t act_off, uint64_t off, size_t n) {
    return bt.Mem(BU64(bt, act_off + 0x648) + off, n);
}
// PARITY: GLUE-ADAPTER a bounds-checked store into the original's memory
void ObjW8(Battle &bt, int64_t act_off, uint64_t off, uint8_t v) {
    if (uint8_t *p = Obj(bt, act_off, off, 1)) *p = v;
}
// A pointer's sprite object byte (the BTLACT * may be anywhere the image or regions hold).
// PARITY: GLUE-ADAPTER a bounds-checked store into the original's memory
void PtrObjW8(Battle &bt, uint64_t act, uint64_t off, uint8_t v) {
    if (uint8_t *p = bt.Mem(PtrU64(bt, act + 0x648) + off, 1)) *p = v;
}

// BSC_SetStatus / op 55's word by index: 0 +0xb4, 1 +0xb8, 2..5 +0x70..+0x7c, 6 +0x84, 7 +0x1a4,
// 8 +0x1a8, 9 +0x94 (tables 0x318366 / 0x31837a).
// PARITY: GLUE-ADAPTER an address or a record of the original's memory
int64_t StatusOff(int32_t k) {
    switch (k) {
        case 0: return 0xb4;
        case 1: return 0xb8;
        case 6: return 0x84;
        case 7: return 0x1a4;
        case 8: return 0x1a8;
        case 9: return 0x94;
        default: return 0x6c + 4 * static_cast<int64_t>(k - 1);
    }
}

}  // namespace

// PARITY: VERIFIED GameClass::IsAbilityLearn(int, int) @ 0x3e4e40..0x3e4ec8 (+0x214f4 + bag * 16, the member's +0x9c); emu_bscexec
bool IsAbilityLearnIdx(const GameState &g, int32_t member, int32_t k) {
    if (k > 0x7f) return false;
    const int32_t byte = (k < 0 ? k + 7 : k) >> 3;
    const uint8_t bit = static_cast<uint8_t>(1u << (k & 7));
    if (g.bag >= 0 && g.bag <= 2 && byte >= 0 && byte < 0x10 &&
        (g.party_ability[static_cast<size_t>(g.bag)][static_cast<size_t>(byte)] & bit))
        return true;
    if (member < 0 || member >= ability::kRosterSize || byte < 0) return false;
    return (g.roster[static_cast<size_t>(member)][0x9c + static_cast<size_t>(byte)] & bit) != 0;
}

// PARITY: VERIFIED GameClass::IsMagicLearn(int, int) @ 0x3e27e4..0x3e27f8 (IsMagicLearn(MEMBER_STATUS &) on the roster); emu_bscexec
bool IsMagicLearnIdx(const GameState &g, int32_t member, int32_t j) {
    if (member < 0 || member >= ability::kRosterSize) return false;
    return ability::IsMagicLearn(g, g.roster[static_cast<size_t>(member)], j);
}

// PARITY: VERIFIED BattleClass::BSC_SetTarget @ 0x3aa3c0..0x3aa61c (table 0x3185aa; SetAtkTargetBuf, memmove); emu_bscexec
bool BscSetTarget(Battle &bt, int32_t s) {
    if (!CurValid(bt)) return false;
    const int32_t idx = CurIdx(bt);
    const int64_t a = ActOff(idx);
    uint8_t *act = bt.Act(idx);
    const int64_t sel = BS32(bt, a + 0x41c);
    uint64_t target = BU64(bt, a + 0x448 + 8 * sel);
    int32_t kind = s;
    switch (static_cast<uint32_t>(s) - 250u) {
        case 0:  // [act +0x4f0]
            target = BU64(bt, a + 0x4f0);
            kind = PtrS32(bt, target + 0x14) != 0 ? 4 : 0;
            break;
        case 1:  // the selection's stored kind
            kind = BS32(bt, a + 0x434 + 4 * sel);
            break;
        case 2:
        case 5:  // the actor itself
            target = bt.base + static_cast<uint64_t>(a);
            kind = BS32(bt, a + 0x14) != 0 ? 4 : 0;
            break;
        case 3:  // [act +0x618]
            target = BU64(bt, a + 0x618);
            kind = PtrS32(bt, target + 0x14) != 0 ? 4 : 0;
            break;
        case 4: {  // 0x3aa544: every entry of the +0x6d80 list
            std::memset(&bt.b[0x7e9c], 0, 0x70);
            std::memset(&bt.b[0x7f10], 0, 0xd8);
            const int32_t n = BS32(bt, 0x6d78);
            for (int32_t j = 0; j < n; ++j) {
                const uint64_t q = BU64(bt, 0x6d80 + 8 * static_cast<int64_t>(j));
                BW64(bt, 0x7f10 + 8 * static_cast<int64_t>(j), q);
                BW64(bt, 0x7ea0 + 8 * static_cast<int64_t>(j), q);
            }
            BW32(bt, 0x7f08, static_cast<uint32_t>(n));
            BW32(bt, 0x7e9c, static_cast<uint32_t>(n));
            return true;
        }
        default:
            break;
    }
    CallSetAtkTargetBuf(bt, kind, act, target, 0);
    const int32_t n = BS32(bt, 0x7f08);
    std::memset(&bt.b[0x7e9c], 0, 0x6c);  // +0x7e9c..+0x7f07
    if (n > 0) {
        const size_t bytes = std::min<size_t>(static_cast<size_t>(n) * 8, kBattleSize - 0x7f10);
        std::memmove(&bt.b[0x7ea0], &bt.b[0x7f10], bytes);
        BW32(bt, 0x7e9c, static_cast<uint32_t>(n));
        BW32(bt, Frame(bt) + 0x24, static_cast<uint32_t>(kind));
        int32_t first = -1;
        if (const uint64_t p = BU64(bt, 0x7ea0)) first = PtrS32(bt, p + 4);
        BW32(bt, Frame(bt) + 0x28, static_cast<uint32_t>(first));
    } else {
        BW32(bt, Frame(bt) + 0x24, static_cast<uint32_t>(kind));
        BW32(bt, Frame(bt) + 0x28, 0xffffffffu);
    }
    return true;
}

// PARITY: VERIFIED BattleClass::BSC_SetAction @ 0x3a967c..0x3a99b0 (GetCommandAbilityData / GetItemData / GetMgcData; BSC_SetTarget, BSC_SetAttackStatus, SetPlayAction, SetStartAction, CheckEnemyPosition); emu_bscexec
bool BscSetAction(Battle &bt, int32_t kind, int32_t id) {
    if (kind == 3 || !CurValid(bt)) return false;
    const int64_t a = ActOff(CurIdx(bt));
    uint8_t *act = bt.Act(CurIdx(bt));
    const int32_t side = S32(act + 0x14);
    if (side != 0 && (act[0xb4] & 0x80)) return false;
    const int32_t fk = BS32(bt, Frame(bt) + 0x24);
    uint64_t target;
    if (fk != -1) {  // the frame's saved target
        W32(act + 0x434 + 4 * static_cast<int64_t>(S32(act + 0x41c)), static_cast<uint32_t>(fk));
        const int32_t t = BS32(bt, Frame(bt) + 0x28);
        target = t >= 0 ? bt.base + static_cast<uint64_t>(ActOff(t)) : 0;
        BW64(bt, a + 0x448 + 8 * static_cast<int64_t>(S32(act + 0x41c)), target);
    } else {
        int32_t s;
        const uint8_t *rec = nullptr;
        size_t at = 0;
        if (kind == 2) {
            rec = ItemData(*bt.g, id);
            at = 0x1f;
        } else if (kind == 1) {
            rec = MgcData(*bt.g, id);
            at = 0x44;
        } else if (kind == 0) {
            rec = CmdAbility(*bt.g, id);
            at = 0x1c;
        }
        const int32_t t = rec ? rec[at] : (kind >= 0 && kind <= 2 ? 0 : -1);
        if (t == 2) s = side != 0 ? 5 : 1;
        else if (t == 8) s = side == 0 ? 5 : 1;
        else s = side == 0 ? 4 : 0;
        BscSetTarget(bt, s);
        target = BU64(bt, a + 0x448 + 8 * static_cast<int64_t>(S32(act + 0x41c)));
    }
    W64(act + 0x618, target);
    W32(act + 0xb8, U32(act + 0xb8) & 0xffff1fffu);
    W32(act + 0xc0, U32(act + 0xc0) & 0xfffb071fu);
    BscSetAttackStatus(act, BS32(bt, 0x81c8));
    if (side == 0) {
        if (kind == 2 || kind == 1) {
            W32(act + 0x46c, static_cast<uint32_t>(id));
            W32(act + 0x468, static_cast<uint32_t>(kind));
            W32(act + 0x424 + 4 * static_cast<int64_t>(S32(act + 0x41c)), static_cast<uint32_t>(id));
            CallSetPlayAction(bt, act, 2);
        } else if (kind == 0) {
            W32(act + 0x418, static_cast<uint32_t>(id));
            W32(act + 0x468, 0);
            CallSetPlayAction(bt, act, CmdAbility(*bt.g, id)[0x26]);
        }
    } else {
        if (kind == 2 || kind == 1) {
            W32(act + 0x46c, static_cast<uint32_t>(id));
            W32(act + 0x468, static_cast<uint32_t>(kind));
            BW32(bt, 0x81c4, 2);
            CallSetStartAction(bt, act, 0x12, false);
        } else if (kind == 0) {
            W32(act + 0x418, static_cast<uint32_t>(id));
            W32(act + 0x468, 0);
            const uint8_t *rec = CmdAbility(*bt.g, id);
            BW32(bt, 0x81c4, rec[0x26]);
            const uint32_t f = static_cast<uint32_t>(rec[0x24] | rec[0x25] << 8);
            if (f & 0x1000) W32(act + 0xc0, U32(act + 0xc0) | 0x800u);
            if (f & 0x2000) W32(act + 0xc0, U32(act + 0xc0) | 0x1000u);
            CallSetStartAction(bt, act, 0x12, false);
        }
    }
    CallCheckEnemyPosition(bt);
    return true;
}

// ---- Milestone 62: BattleScriptExec part 2's callees ----

namespace {

// The verified callees (the harness records them: Hooks::ExecCalleeOverride 10..16).
// PARITY: GLUE-ADAPTER one call handed on (the harness records it)
void CallSetUseWeaponParam(Battle &bt, uint8_t *act, int32_t hand) {
    if (!bt.h->ExecCalleeOverride(10, act, hand, 0, 0)) SetUseWeaponParam(bt, act, hand);
}
// PARITY: GLUE-ADAPTER one call handed on (the harness records it)
void CallMoveBasePos(Battle &bt, uint8_t *act, int32_t frames, bool keep) {
    if (!bt.h->ExecCalleeOverride(11, act, frames, keep ? 1 : 0, 0)) MoveBasePos(bt, act, frames, keep);
}
// PARITY: GLUE-ADAPTER one call handed on (the harness records it)
void CallMovePos(Battle &bt, uint8_t *act, int32_t x, int32_t y, int32_t frames) {
    if (!bt.h->ExecCalleeOverride(12, act, x, y, static_cast<uint32_t>(frames))) MovePos(bt, act, x, y, frames, -1);
}
// PARITY: GLUE-ADAPTER one call handed on (the harness records it)
void CallAddMenuQueue(Battle &bt, uint8_t *act) {
    if (!bt.h->ExecCalleeOverride(13, act, 0, 0, 0))
        AddMenuQueue(bt, bt.base + static_cast<uint64_t>(act - bt.b.data()));
}
// PARITY: GLUE-ADAPTER one call handed on (the harness records it)
void CallDeadBtlCharacter(Battle &bt, uint8_t *act, bool flag) {
    if (!bt.h->ExecCalleeOverride(14, act, 0, flag ? 1 : 0, 0)) DeadBtlCharacter(bt, act, flag);
}
// PARITY: GLUE-ADAPTER one call handed on (the harness records it)
void CallSetBtlPlayerParam(Battle &bt, uint8_t *act, int32_t member) {
    if (!bt.h->ExecCalleeOverride(15, act, member, 0, 0)) SetBtlPlayerParam(bt, act, member);
}
// PARITY: GLUE-ADAPTER one call handed on (the harness records it)
void CallSetChrStatusNoDisp(Battle &bt, uint8_t *act) {
    if (!bt.h->ExecCalleeOverride(16, act, 0, 0, 0)) SetChrStatusNoDisp(bt, act);
}
// Milestone 63 (ExecCalleeOverride 17..19; VERIFIED in emu_btlact).
// PARITY: GLUE-ADAPTER one call handed on (the harness records it)
void CallSetTargetNormalPhysicAttack(Battle &bt, uint8_t *act, bool flag) {
    if (!bt.h->ExecCalleeOverride(17, act, 0, flag ? 1 : 0, 0)) SetTargetNormalPhysicAttack(bt, act, flag);
}
// PARITY: GLUE-ADAPTER one call handed on (the harness records it)
void CallSetTargetNormalMagicAttack(Battle &bt, uint8_t *act, bool flag, bool neg, int32_t power) {
    if (!bt.h->ExecCalleeOverride(18, act, power, (flag ? 1 : 0) | (neg ? 2 : 0), 0))
        SetTargetNormalMagicAttack(bt, act, flag, neg, power);
}
// PARITY: GLUE-ADAPTER one call handed on (the harness records it)
void CallSetActionMagicAttack(Battle &bt, uint8_t *act) {
    if (!bt.h->ExecCalleeOverride(19, act, 0, 0, 0)) SetActionMagicAttack(bt, act);
}
// PARITY: GLUE-ADAPTER one call handed on (the harness records it)
void CallSetChrWaitAnim(Battle &bt, uint8_t *act) {
    if (!bt.h->ScriptCalleeOverride(0, act)) SetChrWaitAnim(bt, act);
}
// PARITY: GLUE-ADAPTER one call handed on (the harness records it)
void CallSetPlayerBasePos(Battle &bt, uint8_t *act) {
    if (!bt.h->ScriptCalleeOverride(1, act)) SetPlayerBasePos(bt, act);
}
// PARITY: GLUE-ADAPTER one call handed on (the harness records it)
uint64_t Fx(Battle &bt, ScriptFxId which, uint8_t *act, uint64_t p, std::initializer_list<int32_t> v) {
    return bt.h->ScriptFx(static_cast<int>(which), act, p, v);
}
// A stored BTLACT pointer's bytes (null outside the image).
// PARITY: GLUE-ADAPTER an address or a record of the original's memory
uint8_t *ActAt(Battle &bt, uint64_t p) {
    if (p < bt.base) return nullptr;
    const uint64_t d = p - bt.base;
    return d + kActSize <= kBattleSize ? &bt.b[static_cast<size_t>(d)] : nullptr;
}

// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
float RF(const uint8_t *p) {
    float f;
    std::memcpy(&f, p, 4);
    return f;
}
// PARITY: GLUE-ADAPTER a bounds-checked store into the original's memory
void WF(uint8_t *p, float f) { std::memcpy(p, &f, 4); }
// fcvtzs w, s: toward zero, saturating, NaN -> 0.
// PARITY: GLUE-ADAPTER one ARM64 instruction (or its usual sequence) in C++
int32_t FCvt(float f) {
    if (f != f) return 0;
    if (f >= 2147483648.0f) return INT32_MAX;
    if (f <= -2147483648.0f) return INT32_MIN;
    return static_cast<int32_t>(f);
}
// The sprite object's float at +off (0 when it is not mapped).
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
float ObjF(const Battle &bt, const uint8_t *act, uint64_t off) {
    const uint8_t *o = bt.Mem(U64(act + 0x648) + off, 4);
    return o ? RF(o) : 0.0f;
}
// The sprite's home: [+0x648] +0x24 = 0, +0x1c / +0x20 the floats (Hooks::SetObjectHome when unmapped).
// PARITY: GLUE-ADAPTER one call handed on (the harness records it)
void Home(Battle &bt, uint8_t *act, float x, float y) {
    if (uint8_t *o = bt.Mem(U64(act + 0x648), 0x28)) {
        W32(o + 0x24, 0);
        WF(o + 0x1c, x);
        WF(o + 0x20, y);
        return;
    }
    bt.h->SetObjectHome(act, x, y);
}
// An image offset's 32-bit word through a BTLACT-relative index (the original's unchecked strides).
// PARITY: GLUE-ADAPTER a bounds-checked store into the original's memory
void ActW32(Battle &bt, const uint8_t *act, int64_t off, uint32_t v) { BW32(bt, (act - bt.b.data()) + off, v); }

// The op 54 / 3187c8 table: SetBtlBgEffect's kinds (game data: 0..5).
constexpr int32_t kBgEffectKind[6] = {1, 2, 3, 4, 5, 6};

}  // namespace

// PARITY: VERIFIED BattleClass::ResetChrAction @ 0x39b708..0x39b758; emu_bscexec
void ResetChrAction(Battle &bt, uint8_t *act) {
    const int64_t a = act - bt.b.data();
    const int64_t at = a + 0x508 + 32 * static_cast<int64_t>(S32(act + 0x608));
    for (int64_t i = 0; i < 32; ++i) BW8(bt, at + i, 0);
    const int32_t n = S32(act + 0x608);
    W32(act + 0x608, static_cast<uint32_t>(Wrap(static_cast<int64_t>(n) - 1)));
    if (n > 0) return;
    const uint8_t f = act[0x506];
    act[0x504] = 0;
    if (f == 0) return;
    act[0x506] = 0;
    BW32(bt, 0x6ce8, static_cast<uint32_t>(Wrap(static_cast<int64_t>(BS32(bt, 0x6ce8)) - 1)));
}

// PARITY: VERIFIED BattleClass::MoveActionPos @ 0x3a3bf8..0x3a3c58 (tail-calls MovePos); emu_bscexec
void MoveActionPos(Battle &bt, uint8_t *act, int32_t frames) {
    int32_t x;
    if (S32(act + 0x14) != 0) {
        x = S32(act + 0x63c);
    } else {
        x = Wrap(static_cast<int64_t>(S32(act + 4)) * 12);
        x = Add(x, (act[0xbd] & 0x80) ? 0x190 : 0x178);
    }
    const float fx = static_cast<float>(x), fy = static_cast<float>(S32(act + 0x640));
    Home(bt, act, fx, fy);
    CallMovePos(bt, act, FCvt(fx), FCvt(fy), frames);
}

// PARITY: VERIFIED BattleClass::BSC_SetEffect @ 0x3aadf4..0x3aaeb8 (table 0x3185bc; EffectPlay / PlayThrowItemEffect presentation); emu_bscexec
uint64_t BscSetEffect(Battle &bt, int32_t kind, int32_t id, uint8_t *act, uint64_t target, int32_t a, int32_t b) {
    int32_t type;
    switch (kind) {
        case 0: type = 1; break;
        case 1:
            if (id == 0x1000) {  // (the original leaves x2 = the id, not the target, as the second BTLACT &)
                Fx(bt, ScriptFxId::kThrowItem, act, static_cast<uint32_t>(id), {});
                return 0;
            }
            type = 2;
            break;
        case 2: type = 3; break;
        case 3: type = 4; break;
        case 4: type = 5; break;
        case 5: type = 6; break;
        default: return 0;
    }
    const uint64_t e = Fx(bt, ScriptFxId::kEffectPlay, act, target, {type, id, a, b, S32(act + 0x17c)});
    if (e && act[0x83c])
        if (uint8_t *q = bt.Mem(e + 0x2c, 4)) W32(q, 1);
    return e;
}

// PARITY: VERIFIED BattleClass::BSC_SetEventStartParam(BTLACT &, bool, bool) @ 0x3ab980..0x3aba3c (SetBtlPlayerModel VERIFIED in emu_btlmodel; SetStatusPal presentation, SetChrWaitAnim); emu_bscexec
void BscSetEventStartParam(Battle &bt, uint8_t *act, bool on, bool revive) {
    if (act[0] == 0) return;
    uint32_t f = U32(act + 0xc0);
    if (!on) {
        W32(act + 0xc0, f & 0xfeffffffu);
    } else {
        W32(act + 0xc0, f | 0x1000000u);
        if (revive && S32(act + 0x14) == 0) {
            uint32_t s = U32(act + 0xb4);
            if (s & 0x80) {  // KO: back with 1 HP
                const uint32_t lowhp = S32(act + 0x2c) > 7 ? 1u : 0u;
                W32(act + 0x30, 1);
                W32(act + 0xb4, s & ~0x80u);
                W32(act + 0xb8, (U32(act + 0xb8) & ~(1u << 29)) | lowhp << 29);
                CallSetBtlPlayerModel(bt, act);
                s = U32(act + 0xb4);
                if (s & 0x40) W32(act + 0xb4, s & ~0x40u);
                bt.h->SetStatusPal(act);
            } else if (s & 0x40) {  // stone
                W32(act + 0xb4, s & ~0x40u);
                bt.h->SetStatusPal(act);
            }
        }
    }
    CallSetChrWaitAnim(bt, act);
}

// PARITY: VERIFIED BattleClass::BSC_SetEventStartParam(int, bool, bool) @ 0x3aaeb8..0x3ab008 (table 0x3185c2); emu_bscexec
void BscSetEventStartParam(Battle &bt, int32_t kind, bool on, bool revive) {
    int32_t lo = 0, hi = 13;
    switch (kind) {
        case 0:  // the current character (the original reads a null BTLACT when there is none)
            if (CurValid(bt)) BscSetEventStartParam(bt, bt.Act(CurIdx(bt)), on, revive);
            return;
        case 1:
            if (bt.party_slots < 1) return;
            hi = bt.party_slots;
            break;
        case 2:
            lo = 5;
            break;
        case 3:
            for (int64_t i = 0; i < static_cast<int64_t>(BS32(bt, 0x7e9c)); ++i)
                if (uint8_t *t = ActAt(bt, BU64(bt, 0x7ea0 + 8 * i))) BscSetEventStartParam(bt, t, on, revive);
            return;
        default:
            break;
    }
    for (int32_t i = lo; i < hi; ++i) BscSetEventStartParam(bt, bt.Act(i), on, revive);
}

// PARITY: VERIFIED BattleClass::BattleScriptExec @ 0x38c4ec..0x38ed3c (opcode table 0x31812c; nested tables 0x318342 / 0x31833a / 0x31834e / 0x31835a / ...); emu_bscexec: Milestone 61 the frame loop, the default (pop) and 30 handlers; Milestone 62 the other 40 (1, 2-6, 12, 14, 15, 17, 21-28, 52-54, 56, 60, 61, 80, 82, 83, 110, 210, 240-242, 245, 246, 250-255). Callees not ported yet go through Hooks::ScriptFx (Milestone 65: SetBtlEnemyModel / SetBtlPlayerModel run for real, emu_btlmodel); Milestone 63's SetTargetNormalPhysicAttack / MagicAttack / SetActionMagicAttack run for real.
bool BattleScriptExec(Battle &bt) {
    int32_t d = BS32(bt, kDepth);
    if (d < 0) return false;
    if (BS32(bt, kFrames + static_cast<int64_t>(d) * kFrameSize + 8) < BS32(bt, 0x8130)) return false;
    int32_t pc = BS32(bt, kFrames + static_cast<int64_t>(d) * kFrameSize + 0x14);
    bool acc = false;
    // The handlers' shared exits: the current character (frame +0x10) as an image offset (valid: 0..12).
    const auto cur = [&](int64_t *off) {
        const int32_t i = CurIdx(bt);
        *off = ActOff(i);
        return static_cast<uint32_t>(i) <= 12u;
    };
    const auto pop = [&]() {  // 0x38eaf0 / 0x38ec40: the frame ends, 0 without storing the pc
        const int32_t dd = BS32(bt, kDepth);
        if (dd >= 0) BW32(bt, kDepth, static_cast<uint32_t>(dd - 1));
        return false;
    };
    while (pc != 0) {
        const int32_t P = pc;
        const int32_t op = CB(bt, P);
        BW32(bt, kFrames + static_cast<int64_t>(d) * kFrameSize + 0x18, static_cast<uint32_t>(op));
        pc = Add(P, 1);
        bool cont = true;
        int stop = 0;  // the step ends here: 1 returns the accumulated flag, 2 returns 1 (0x38ebc8 / 0x38ecf0)
        int64_t a = 0;
        // 0x38e8a0: the condition failed, jump by the word at `at`; it held: skip that word.
        const auto branch = [&](bool held, int32_t at) {
            pc = held ? Add(at, 2) : Add(at, CW(bt, at));
        };
        switch (op) {
            case 230: {  // 0x38c63c: the sprite's layer (0xff: 2 + the party slot, else 1)
                pc = Add(P, 2);
                if (!cur(&a)) break;
                int32_t v = CB(bt, P + 1);
                if (v == 0xff) {
                    const int32_t slot = BS32(bt, a + 4);
                    v = (BS32(bt, a + 0x14) == 0 && slot < bt.party_slots && slot > -1) ? Add(slot, 2) : 1;
                }
                if (uint8_t *o = Obj(bt, a, 0x160, 4)) W32(o, static_cast<uint32_t>(v));
                break;
            }
            case 113: {  // 0x38c6c4: +0xac / +0xb0 and the attack-status bits (+0x81c8)
                const int32_t b1 = CB(bt, P + 1), b2 = CB(bt, P + 2), w = CW(bt, P + 3);
                pc = Add(P, 5);
                if (!cur(&a)) break;
                BW32(bt, a + 0xac, static_cast<uint32_t>(b1));
                BW32(bt, a + 0xb0, static_cast<uint32_t>(b2));
                BscSetAttackStatus(&bt.b[static_cast<size_t>(a)], w);
                BW32(bt, 0x81c8, static_cast<uint32_t>(w));
                break;
            }
            case 50: {  // 0x38c82c: the screen shake (+0xe4..+0xfc)
                const int32_t b1 = CB(bt, P + 1), b2 = CB(bt, P + 2), b3 = CB(bt, P + 3);
                pc = Add(P, 4);
                BW32(bt, 0xec, 0);
                BW32(bt, 0xf0, static_cast<uint32_t>(b1));
                BW32(bt, 0xf4, static_cast<uint32_t>(b2));
                BW32(bt, 0xf8, 0);
                BW32(bt, 0xfc, static_cast<uint32_t>(b3));
                BW64(bt, 0xe4, 1);  // the 8-byte constant at 0x6f650 (1, 0)
                break;
            }
            case 51:  // 0x38c8f4
                std::memset(&bt.b[0xe4], 0, 0x1c);
                break;
            case 102: {  // 0x38c90c: the +0x81a8 message block
                const int32_t b1 = CB(bt, P + 1), w = CW(bt, P + 2);
                pc = Add(P, 5);
                const int32_t b4 = CB(bt, P + 4);
                BW8(bt, 0x81a8, 1);
                BW32(bt, 0x81ac, static_cast<uint32_t>(b1 + 1));
                BW32(bt, 0x81b0, static_cast<uint32_t>(w));
                BW32(bt, 0x81b4, static_cast<uint32_t>(b4));
                break;
            }
            case 72:  // 0x38c9cc: BSC_TargetLoad inlined (k <= 8)
                pc = Add(P, 2);
                BscTargetLoad(bt, CB(bt, P + 1));
                break;
            case 71:  // 0x38d43c: BSC_TargetSave inlined (k <= 8)
                pc = Add(P, 2);
                BscTargetSave(bt, CB(bt, P + 1));
                break;
            case 243: {  // 0x38ca88: [[[+0x6e40] +0xb0] +8] +0x12 = 0
                const uint64_t m1 = PtrU64(bt, BU64(bt, 0x6e40) + 0xb0);
                if (uint8_t *q = bt.Mem(PtrU64(bt, m1 + 8) + 0x12, 1)) *q = 0;
                break;
            }
            case 16: {  // 0x38caa0: the +0x7d80 list freed
                BW8(bt, 0x7d78, 0);
                BW8(bt, 0x7d79, 1);
                for (int64_t i = 0; i < static_cast<int64_t>(BS32(bt, 0x7d88)); ++i) {
                    uint8_t *slot = bt.Mem(BU64(bt, 0x7d80) + 8 * static_cast<uint64_t>(i), 8);
                    const uint64_t p = slot ? U64(slot) : 0;
                    if (!p) continue;
                    bt.h->FreeMem(p);
                    if (uint8_t *s2 = bt.Mem(BU64(bt, 0x7d80) + 8 * static_cast<uint64_t>(i), 8)) W64(s2, 0);
                }
                if (const uint64_t l = BU64(bt, 0x7d80)) bt.h->FreeMem(l);
                std::memset(&bt.b[0x7d80], 0, 0x10);
                break;
            }
            case 220:
            case 221: {  // 0x38d56c / 0x38cbdc: the sprites' +0x8e (220 on, 221 off)
                const uint8_t v = op == 220 ? 1 : 0;
                const int32_t s = CB(bt, P + 1);
                pc = Add(P, 2);
                int32_t lo = 0, hi = 13;
                if (s == 0) {
                    if (!cur(&a) || BU8(bt, a) == 0) break;  // (an invalid character: the original reads 0)
                    ObjW8(bt, a, 0x8e, v);
                    break;
                } else if (s == 1) {
                    if (bt.party_slots < 1) break;
                    hi = bt.party_slots;
                } else if (s == 2) {
                    lo = 5;
                } else if (s == 3) {
                    const int32_t n = BS32(bt, 0x7e9c);
                    for (int32_t i = 0; i < n; ++i) {
                        const uint64_t p = BU64(bt, 0x7ea0 + 8 * static_cast<int64_t>(i));
                        if (PtrU8(bt, p) != 0) PtrObjW8(bt, p, 0x8e, v);
                    }
                    break;
                }
                for (int32_t i = lo; i < hi; ++i)
                    if (BU8(bt, ActOff(i)) != 0) ObjW8(bt, ActOff(i), 0x8e, v);
                break;
            }
            case 13:  // 0x38cc58
                BW8(bt, 0x7c6c, 0);
                break;
            case 103:  // 0x38cd88
                BW8(bt, 0x81a8, 0);
                break;
            case 104: {  // 0x38cd98 / 0x38ebe0: the character's command, then the frame ends
                if (!cur(&a)) {
                    pc = Add(P, 2);
                    break;
                }
                const int32_t c = CB(bt, P + 1);
                BW8(bt, 0x7c6c, 0);
                uint8_t *act = &bt.b[static_cast<size_t>(a)];
                while (act[0x504] != 0) CallResetAction(bt, act);
                CallSetCommand(bt, act, c);
                W32(act + 0xbc, (U32(act + 0xbc) & 0xffcfffffu) | 0x100000u);
                return pop();
            }
            case 7: {  // 0x38cdbc: a flag set / cleared / toggled
                const int32_t k = CB(bt, P + 1), idx = CW(bt, P + 2), m = CB(bt, P + 4);
                const bool r = BscGetFlag(bt, k, idx);
                bool v = r;
                if (m == 2) v = !r;
                else if (m == 1) v = false;
                else if (m == 0) v = true;
                pc = Add(P, 5);
                BscSetFlag(bt, k, idx, v);
                break;
            }
            case 9: {  // 0x38cf2c: the conditional jumps (table 0x31834e)
                const int32_t s = CB(bt, P + 1);
                switch (s) {
                    case 0: {  // a flag (B5: the wanted value; B6: clear it after)
                        const int32_t k = CB(bt, P + 2), idx = CW(bt, P + 3);
                        const int32_t want = CB(bt, P + 5), clr = CB(bt, P + 6);
                        const bool r = BscGetFlag(bt, k, idx);
                        const bool held = (want != 0) != r;
                        if (clr) BscSetFlag(bt, k, idx, false);
                        branch(held, Add(P, 7));
                        break;
                    }
                    case 1: {  // two values compared (table 0x31835a)
                        const int32_t k1 = CB(bt, P + 2), v1 = CL(bt, P + 3);
                        const int32_t cmp = CB(bt, P + 7), k2 = CB(bt, P + 8), v2 = CL(bt, P + 9);
                        const int32_t x = BscGetValue(bt, k1, v1);
                        const int32_t y = BscGetValue(bt, k2, v2);
                        bool held = false;
                        switch (cmp) {
                            case 0: held = x == y; break;
                            case 1: held = x != y; break;
                            case 2: held = x < y; break;
                            case 3: held = x <= y; break;
                            case 4: held = x > y; break;
                            case 5: held = x >= y; break;
                            default: break;
                        }
                        branch(held, Add(P, 13));
                        break;
                    }
                    case 2: {  // status bits (0 all set, 1 any set, 2 none set; B8: clear them after)
                        const int32_t k = CB(bt, P + 2), m = CL(bt, P + 3);
                        const int32_t how = CB(bt, P + 7), clr = CB(bt, P + 8);
                        const int32_t st = BscGetStatus(bt, k);
                        const uint32_t ust = static_cast<uint32_t>(st), um = static_cast<uint32_t>(m);
                        bool held = false;
                        if (how == 2) held = (ust & um) == 0;
                        else if (how == 1) held = (ust & um) != 0;
                        else if (how == 0) held = (um & ~ust) == 0;
                        if (clr) BscSetStatus(bt, k, static_cast<int32_t>(ust & ~um));
                        branch(how <= 2 && held, Add(P, 9));
                        break;
                    }
                    case 3: {  // the character's +0x4f8 / +0x4fc
                        const int32_t how = CB(bt, P + 2), w = CW(bt, P + 3);
                        const int32_t at = Add(P, 5);
                        bool held = false;
                        if (cur(&a)) {
                            if (how == 2) held = BS32(bt, a + 0x4f8) == 2 && w == BS32(bt, a + 0x4fc);
                            else if (how == 1) held = w == BS32(bt, a + 0x4fc);
                            else if (how == 0) held = w == BS32(bt, a + 0x4f8);
                        }
                        branch(held, at);
                        break;
                    }
                    case 4: {  // a character present
                        const int32_t k = CB(bt, P + 2), ind = CB(bt, P + 3);
                        int32_t v = CW(bt, P + 4);
                        if (ind) v = BS32(bt, 0x87cc + 4 * static_cast<int64_t>(v));
                        const uint64_t p = BscSearchCharacter(bt, k, v);
                        branch(p != 0 && PtrU8(bt, p) != 0, Add(P, 6));
                        break;
                    }
                    case 5: {  // the party character knows a spell (1) / an ability (0)
                        const int32_t how = CB(bt, P + 2), w = CW(bt, P + 3);
                        const int32_t at = Add(P, 5);
                        bool held = false;
                        if (cur(&a) && BS32(bt, a + 0x14) == 0 && (how == 0 || how == 1)) {
                            const uint8_t *mem = MemberOf(bt, &bt.b[static_cast<size_t>(a)]);
                            const int32_t member = mem ? static_cast<int8_t>(mem[0x30]) : 0;
                            held = how == 1 ? IsMagicLearnIdx(*bt.g, member, w) : IsAbilityLearnIdx(*bt.g, member, w);
                        }
                        branch(held, at);
                        break;
                    }
                    default:
                        branch(false, Add(P, 2));
                        break;
                }
                break;
            }
            case 8: {  // 0x38d000: value arithmetic (table 0x318384)
                const int32_t k1 = CB(bt, P + 1), v1 = CL(bt, P + 2);
                const int32_t how = CB(bt, P + 6), k2 = CB(bt, P + 7), v2 = CL(bt, P + 8);
                const int32_t x = BscGetValue(bt, k1, v1);
                const int32_t y = BscGetValue(bt, k2, v2);
                int32_t r = x;
                switch (how) {
                    case 0: r = y; break;
                    case 1: r = Add(y, x); break;
                    case 2: r = Wrap(static_cast<int64_t>(x) - y); break;
                    case 3: r = Wrap(static_cast<int64_t>(y) * x); break;
                    case 4: r = y == 0 ? 0 : SDiv(x, y); break;
                    case 5: r = y == 0 ? 0 : Wrap(static_cast<int64_t>(x) - static_cast<int64_t>(SDiv(x, y)) * y); break;
                    case 6: r = std::min(x, y); break;  // MATH_MIN
                    case 7: r = std::max(x, y); break;  // MATH_MAX
                    case 8: r = y < 0 ? Wrap(-static_cast<int64_t>(y)) : y; break;  // MATH_ABS(y)
                    default: break;
                }
                pc = Add(P, 12);
                BscSetValue(bt, k1, v1, r);
                break;
            }
            case 10:  // 0x38d0e0
                pc = Add(P, 2);
                BscSetTarget(bt, CB(bt, P + 1));
                break;
            case 11: {  // 0x38d0f8: the current character by search (-1 none)
                const int32_t k = CB(bt, P + 1), ind = CB(bt, P + 2);
                int32_t v = CW(bt, P + 3);
                if (ind) v = BS32(bt, 0x87cc + 4 * static_cast<int64_t>(v));
                const uint64_t p = BscSearchCharacter(bt, k, v);
                const int32_t id = p ? PtrS32(bt, p + 4) : -1;
                pc = Add(P, 5);
                BW32(bt, Frame(bt) + 0x10, static_cast<uint32_t>(id));
                break;
            }
            case 112:  // 0x38d138: BTLACT +0xa8 = 100
                if (cur(&a)) BW32(bt, a + 0xa8, 100);
                break;
            case 111: {  // 0x38d21c: BTLACT +0xa8 (B1 == 1: from the +0x87cc words)
                const int32_t ind = CB(bt, P + 1);
                int32_t v = CW(bt, P + 2);
                if (ind == 1) v = BS32(bt, 0x87cc + 4 * static_cast<int64_t>(v));
                pc = Add(P, 4);
                if (cur(&a)) BW32(bt, a + 0xa8, static_cast<uint32_t>(v));
                break;
            }
            case 29: {  // 0x38d304: BTLACT +0x190 / +0x194 / +0x198
                const int32_t b1 = CB(bt, P + 1), w = CW(bt, P + 2);
                pc = Add(P, 5);
                if (!cur(&a)) break;
                const int32_t b4 = CB(bt, P + 4);
                BW32(bt, a + 0x190, static_cast<uint32_t>(b1 + 1));
                BW32(bt, a + 0x194, static_cast<uint32_t>(w));
                BW32(bt, a + 0x198, static_cast<uint32_t>(b4));
                break;
            }
            case 55: {  // 0x38d364: status bits set (0) / cleared (1) (tables 0x318366 / 0x31837a)
                const int32_t k = CB(bt, P + 1), m = CL(bt, P + 2), how = CB(bt, P + 6);
                pc = Add(P, 7);
                if (!cur(&a) || k > 9) break;
                uint32_t v = static_cast<uint32_t>(BS32(bt, a + StatusOff(k)));
                if (how == 1) v &= ~static_cast<uint32_t>(m);
                else if (how == 0) v |= static_cast<uint32_t>(m);
                BW32(bt, a + StatusOff(k), v);
                break;
            }
            case 100: {  // 0x38d40c: an action; queued: the script waits
                const int32_t k = CB(bt, P + 1), w = CW(bt, P + 2);
                pc = Add(P, 4);
                const bool r = BscSetAction(bt, k, w);
                if (r) acc = true;
                cont = !r;
                break;
            }
            case 101: {  // 0x38d5f8: a weighted random action (n entries: weight, kind, BE16 id)
                const int32_t n = CB(bt, P + 1);
                const int32_t at = Add(P, 2);
                pc = at;
                if (n == 0) break;
                uint32_t sum = 0;
                for (int32_t i = 0; i < n; ++i) sum += static_cast<uint32_t>(CB(bt, static_cast<int64_t>(at) + 4 * i));
                int32_t r = bt.h->Rand(static_cast<int32_t>(sum));
                int32_t k = -1, w = -1;
                for (int32_t i = 0; i < n; ++i) {
                    const int64_t e = static_cast<int64_t>(at) + 4 * i;
                    r = Wrap(static_cast<int64_t>(r) - CB(bt, e));
                    if (r <= 0) {
                        k = CB(bt, e + 1);
                        w = CW(bt, Add(P, 4 + 4 * static_cast<int64_t>(i)));
                        break;
                    }
                }
                pc = Add(at, 4 * static_cast<int64_t>(n));
                const bool ok = BscSetAction(bt, k, w);
                if (ok) acc = true;
                cont = !ok;
                break;
            }
            case 30: {  // 0x38d4ac: the frame's +0x1c (B1 == 0) / +0x20 actor by search
                const int32_t which = CB(bt, P + 1), k = CB(bt, P + 2), ind = CB(bt, P + 3);
                int32_t v = CW(bt, P + 4);
                if (ind) v = BS32(bt, 0x87cc + 4 * static_cast<int64_t>(v));
                if (const uint64_t p = BscSearchCharacter(bt, k, v))
                    BW32(bt, Frame(bt) + (which == 0 ? 0x1c : 0x20), static_cast<uint32_t>(PtrS32(bt, p + 4)));
                pc = Add(P, 6);
                break;
            }
            case 81:  // 0x38d5d4
                pc = Add(P, 4);
                break;
            case 105: {  // 0x38d618: the character's command / guard / waits cleared
                if (!cur(&a)) break;
                uint8_t *act = &bt.b[static_cast<size_t>(a)];
                CallClearCommand(bt, act);
                CallClsChrGuard(bt, act);
                uint32_t f = U32(act + 0xc0);
                if (f & 4) {
                    W64(act + 0x204, 0);
                    W32(act + 0xc0, f & ~4u);
                    CallClsWaitEffect(bt, act);
                    f = U32(act + 0xc0);
                }
                if (f & 8) {
                    f &= ~8u;
                    W64(act + 0x20c, 0);
                    W32(act + 0xc0, f);
                }
                if (f & 0x10) {
                    f &= ~0x10u;
                    W64(act + 0x214, 0);
                    W32(act + 0xc0, f);
                }
                CallInitATBWait(bt, act);
                break;
            }
            case 114:  // 0x38d684: BSC_ClearAttackStatus inlined with +0xac / +0xb0, then +0x81c8 = 0
                if (cur(&a)) {
                    BW32(bt, a + 0xac, 0);
                    BW32(bt, a + 0xb0, 0);
                    BscClearAttackStatus(&bt.b[static_cast<size_t>(a)]);
                }
                BW32(bt, 0x81c8, 0);
                break;
            case 247:  // 0x38d6e0
                BW8(bt, 0x7db2, 1);
                break;
            // ---- Milestone 62: the part-2 handlers ----
            case 1:  // 0x38e8a4: an unconditional jump (the word at P + 1)
                pc = Add(Add(P, 1), CW(bt, Add(P, 1)));
                break;
            case 2:  // 0x38e9e0: +0x7df8 = MATH_MAX(+0x7df8, B1), +0x7df4 bit 1; the step ends (1)
                pc = Add(P, 2);
                BW32(bt, 0x7df8, static_cast<uint32_t>(std::max(BS32(bt, 0x7df8), CB(bt, P + 1))));
                BW32(bt, 0x7df4, U32b(bt, 0x7df4) | 2u);
                stop = 2;
                break;
            case 3:  // 0x38c61c: SoundCtrlClass::ReserveBGM(B1, false)
                pc = Add(P, 2);
                bt.h->ReserveBGM(CB(bt, P + 1));
                break;
            case 4:  // 0x38cfb4
                bt.h->ReserveBGM(0);
                break;
            case 5:  // 0x38cf0c: SoundCtrlClass::ReserveSE2(B1)
                pc = Add(P, 2);
                bt.h->ReserveSE2(CB(bt, P + 1));
                break;
            case 6:  // 0x38cfdc
                bt.h->ReserveSE2(0);
                break;
            case 12: {  // 0x38d270: the top message (+0x7c6c..: the line, +0x7d70 its time, +0x7d74 = -1)
                const int32_t w = CW(bt, P + 1);
                pc = Add(P, 4);
                const int32_t keep = CB(bt, P + 3);
                const std::string line = bt.h->ScriptMessage(w);
                const int32_t t = keep == 0 ? 0x28 : -1;
                BW8(bt, 0x7c6c, 1);
                const size_t n = std::min<size_t>(line.size(), 0xff);  // __strcpy_chk(+0x7c6d, line, 0x100)
                std::memcpy(&bt.b[0x7c6d], line.data(), n);
                bt.b[0x7c6d + n] = 0;
                BW32(bt, 0x7d70, static_cast<uint32_t>(t));
                BW32(bt, 0x7d74, 0xffffffffu);
                if (keep == 0)
                    BW32(bt, 0x7d70, static_cast<uint32_t>(std::max(1, Wrap(static_cast<int64_t>(BS32(bt, 0x7de4)) * t) / 16)));
                break;
            }
            case 14:  // 0x38e97c: +0x7df4 bit 8; a top message without a time gets one; the step ends (1)
                BW32(bt, 0x7df4, U32b(bt, 0x7df4) | 0x100u);
                if (BS32(bt, 0x7d70) == -1)
                    BW32(bt, 0x7d70, static_cast<uint32_t>(std::max(1, Wrap(static_cast<int64_t>(BS32(bt, 0x7de4)) * 40) / 16)));
                stop = 2;
                break;
            case 15: {  // 0x38ce08: the bottom message
                const int32_t w = CW(bt, P + 1);
                pc = Add(P, 3);
                StartBottomMessage(bt, bt.h->ScriptMessage(w));
                break;
            }
            case 17:  // 0x38eafc: +0x7df4 bit 9; the step ends (1)
                BW32(bt, 0x7df4, U32b(bt, 0x7df4) | 0x200u);
                stop = 2;
                break;
            case 28:  // 0x38e970: bit 3
                BW32(bt, 0x7df4, U32b(bt, 0x7df4) | 8u);
                stop = 2;
                break;
            case 82:  // 0x38ebd4: bit 2
                BW32(bt, 0x7df4, U32b(bt, 0x7df4) | 4u);
                stop = 2;
                break;
            case 26: {  // 0x38eb08: bit 4 / 5 / 10 by B1; the step ends (1)
                const int32_t s = CB(bt, P + 1);
                pc = Add(P, 2);
                if (s == 0) BW32(bt, 0x7df4, U32b(bt, 0x7df4) | 0x10u);
                else if (s == 1) BW32(bt, 0x7df4, U32b(bt, 0x7df4) | 0x20u);
                else if (s == 2) BW32(bt, 0x7df4, U32b(bt, 0x7df4) | 0x400u);
                stop = 2;
                break;
            }
            case 21: {  // 0x38ce44: the character's animation (0xff: the wait animation) and facing ([+0x648] +0x40)
                pc = Add(P, 3);
                if (!cur(&a)) break;
                uint8_t *act = &bt.b[static_cast<size_t>(a)];
                const int32_t id = CB(bt, P + 1), flip = CB(bt, P + 2);
                if (id == 0xff) {
                    CallSetChrWaitAnim(bt, act);
                } else if (uint8_t *o = bt.Mem(U64(act + 0x648) + 0x70, 0x8c)) {  // MtxAnmCtrl::SetAnimeID
                    W32(o + 0x84, static_cast<uint32_t>(id));
                    W32(o + 0x88, 0);
                } else {
                    bt.h->SetAnimeID(act, id);
                }
                if (uint8_t *o = bt.Mem(U64(act + 0x648) + 0x40, 4)) W32(o, flip ? 1u : 0u);
                else bt.h->SetObjectFlip(act, flip != 0);
                break;
            }
            case 22: {  // 0x38cea4: a palette fade (B2 0) / rotate (1) on the character (B1 0) or the targets (1)
                const int32_t who = CB(bt, P + 1), how = CB(bt, P + 2);
                const int32_t c = static_cast<int32_t>(ColorTable(static_cast<uint32_t>(CB(bt, P + 3))));
                pc = Add(P, 4);
                if (how == 1) {
                    if (who == 1) Fx(bt, ScriptFxId::kTargetPalRotate, nullptr, 0, {c});
                    else if (who == 0 && cur(&a)) Fx(bt, ScriptFxId::kPalRotate, &bt.b[static_cast<size_t>(a)], 0, {c, 0});
                } else if (how == 0) {
                    if (who == 1) Fx(bt, ScriptFxId::kTargetPalFade, nullptr, 0, {c});
                    else if (who == 0 && cur(&a)) Fx(bt, ScriptFxId::kPaletteFade, &bt.b[static_cast<size_t>(a)], 0, {c});
                }
                break;
            }
            case 23:  // 0x38c9b4: BSC_SetPaletteNormal(B1)
                pc = Add(P, 2);
                Fx(bt, ScriptFxId::kPaletteNormal, nullptr, 0, {CB(bt, P + 1)});
                break;
            case 24: {  // 0x38c944: the background fade (B1 0: +0x50 block, 1: +0xa8 block, 2: SetBtlBgFadeEvent)
                const int32_t s = CB(bt, P + 1), ci = CB(bt, P + 2), b3 = CB(bt, P + 3);
                const int32_t b4 = CB(bt, P + 4), b5 = CB(bt, P + 5), b6 = CB(bt, P + 6);
                pc = Add(P, 7);
                const uint32_t c = ColorTable(static_cast<uint32_t>(ci));
                if (s == 2) {
                    Fx(bt, ScriptFxId::kBgFadeEvent, nullptr, 0, {static_cast<int32_t>(c), b4, b5, 0});
                } else if (s == 1 || s == 0) {
                    const int64_t o = s == 1 ? 0xa8 : 0x50;
                    BW32(bt, o + 0x14, static_cast<uint32_t>(b5));
                    BW32(bt, o + 0x18, static_cast<uint32_t>(b5));
                    BW32(bt, o + 0x10, static_cast<uint32_t>(b4));
                    const uint32_t f = U32b(bt, o);
                    BW32(bt, o + 8, c);
                    BW32(bt, o + 0xc, static_cast<uint32_t>(b3));
                    BW32(bt, o, b6 == 0 ? (f & 0xfffffff0u) | 3u : f | 7u);
                    BW32(bt, o + 4, c);
                }
                break;
            }
            case 25: {  // 0x38cc64: the background fade stops
                const int32_t s = CB(bt, P + 1);
                pc = Add(P, 2);
                if (s == 2) Fx(bt, ScriptFxId::kBgFadeEvent, nullptr, 0, {-1, 0, 1, 1});
                else if (s == 1) BW32(bt, 0xa8, U32b(bt, 0xa8) & 0xffffffc0u);
                else if (s == 0) BW32(bt, 0x50, U32b(bt, 0x50) & 0xffffffc0u);
                break;
            }
            case 27: {  // 0x38cc94: an effect from the frame's +0x1c actor (unchecked) on +0x20 (B1 0) / the targets (1)
                const int32_t s = CB(bt, P + 1), check = CB(bt, P + 2), kind = CB(bt, P + 3);
                const int32_t id = CW(bt, P + 4);
                pc = Add(P, 8);
                const int32_t b6 = CB(bt, P + 6), b7 = static_cast<int8_t>(CB(bt, P + 7));
                const int32_t src = BS32(bt, Frame(bt) + 0x1c);
                uint8_t *act = &bt.b[static_cast<size_t>(ActOff(src))];
                CallSetUseWeaponParam(bt, act, S32(act + 0x174));
                const int32_t layer = (b7 >= 0 ? b7 : 7) & 0xff;
                if (s == 0) {
                    const int64_t t = ActOff(BS32(bt, Frame(bt) + 0x20));
                    if (check == 0 || (BU16(bt, t + 0xbc) & 0x3f0) != 0)
                        BscSetEffect(bt, kind, id, act, bt.base + static_cast<uint64_t>(t), b6, layer);
                } else if (s == 1) {
                    for (int64_t i = 0; i < static_cast<int64_t>(BS32(bt, 0x7e9c)); ++i) {
                        const uint64_t p = BU64(bt, 0x7ea0 + 8 * i);
                        const uint8_t *t = ActAt(bt, p);
                        if (check == 0 || (t && (static_cast<uint32_t>(t[0xbc] | t[0xbd] << 8) & 0x3f0) != 0))
                            BscSetEffect(bt, kind, id, act, p, b6, layer);
                    }
                }
                break;
            }
            case 52:  // 0x38d088: the background palette ("btlbg%d_%d.dat"), +0x154..+0x15f cleared
                pc = Add(P, 3);
                bt.h->ReadBtlBgImage(CB(bt, P + 1), CB(bt, P + 2));
                BW32(bt, 0x15c, 0);
                BW64(bt, 0x154, 0);
                break;
            case 53: {  // 0x38d524: an enemy changes model (the step ends (1) once it is set)
                const int32_t w = CW(bt, P + 1);
                pc = Add(P, 5);
                if (!cur(&a) || BS32(bt, a + 0x14) != 1) break;
                uint8_t *act = &bt.b[static_cast<size_t>(a)];
                const int32_t b3 = CB(bt, P + 3), b4 = CB(bt, P + 4);
                W32(act + 0xbc, U32(act + 0xbc) | 0x4000u);
                stop = 2;
                if (act[0] == 0) break;
                CallSetBtlEnemyModel(bt, act, w, b3, true);
                if (S32(act + 0x608) > 0) CallSetPlayAction(bt, act, 0x15);
                else CallSetStartAction(bt, act, 0x15, false);
                ActW32(bt, act, 0x510 + 32 * static_cast<int64_t>(S32(act + 0x608)), b4 == 0 ? 100u : 0u);
                W32(act + 0xbc, U32(act + 0xbc) & 0xffffbfffu);
                break;
            }
            case 54: {  // 0x38d168: a background effect (B1 0) / an effect slot released (+0x28 + 8 * B2)
                const int32_t s = CB(bt, P + 1), b2 = CB(bt, P + 2), b3 = CB(bt, P + 3);
                const int32_t w = CW(bt, P + 4);
                pc = Add(P, 7);
                if (s == 0) {
                    const int32_t k = b3 < 6 ? kBgEffectKind[b3] : 0;
                    Fx(bt, ScriptFxId::kBgEffect, nullptr, 0, {b2, k, w, CB(bt, P + 6)});
                    break;
                }
                const int64_t slot = 0x28 + 8 * static_cast<int64_t>(b2);
                const uint64_t p = BU64(bt, slot);
                if (p == 0) break;
                if (uint8_t *q = bt.Mem(p + 0x1c, 1)) *q = 0;
                const uint64_t mgr = bt.h->EfcManagerAddr();
                if (PtrU8(bt, p + 0x18) != 0) {  // unlink from the manager's list, then onto its free list
                    const auto r64 = [&](uint64_t x) { return PtrU64(bt, x); };
                    const auto w64 = [&](uint64_t x, uint64_t v) {
                        if (uint8_t *q = bt.Mem(x, 8)) W64(q, v);
                    };
                    if (r64(mgr + 8) == p) w64(mgr + 8, r64(p + 0x10));
                    if (r64(mgr) == p) w64(mgr, r64(p + 8));
                    const uint64_t nx = r64(p + 0x10);
                    if (nx) w64(nx + 8, r64(p + 8));
                    if (const uint64_t pv = r64(p + 8)) w64(pv + 0x10, nx);
                    Fx(bt, ScriptFxId::kEfcFinalize, nullptr, p, {});
                    Fx(bt, ScriptFxId::kEfcInitialize, nullptr, p, {});
                    w64(p + 0x10, 0);
                    w64(p + 8, r64(mgr + 0x10));
                    w64(mgr + 0x10, p);
                }
                BW64(bt, slot, 0);
                break;
            }
            case 56: {  // 0x38c7a4: a party character's model (MEMBER_STATUS +0xb0..+0xb5)
                const int32_t w = CW(bt, P + 1);
                pc = Add(P, 5);
                if (!cur(&a) || BS32(bt, a + 0x14) != 0) break;
                uint8_t *act = &bt.b[static_cast<size_t>(a)];
                if (uint8_t *m = MemberMut(bt, U64(act + 8))) {
                    m += 0xb0;
                    m[2] = static_cast<uint8_t>(w);
                    m[3] = static_cast<uint8_t>(static_cast<uint32_t>(w) >> 8);
                    m[0] = w != 0 ? 1 : 0;
                    m[4] = static_cast<uint8_t>(CB(bt, P + 3));
                    m[5] = static_cast<uint8_t>(CB(bt, P + 4));
                }
                CallSetBtlPlayerModel(bt, act);
                CallSetChrWaitAnim(bt, act);
                break;
            }
            case 60:  // 0x38eb30: SetStartAction(0x1d); the step ends (1)
                if (cur(&a)) CallSetStartAction(bt, &bt.b[static_cast<size_t>(a)], 0x1d, false);
                stop = 2;
                break;
            case 61: {  // 0x38c860: a guest joins the battle party (the first empty party actor)
                pc = Add(P, 2);
                const int32_t n = bt.party_slots;
                if (n < 1) break;
                const int32_t m = CB(bt, P + 1);
                bool present = false;
                for (int32_t i = 0; i < n; ++i)
                    if (BU8(bt, ActOff(i)) != 0 && BS32(bt, ActOff(i) + 0x10) == m) present = true;
                if (present) break;
                for (int32_t i = 0; i < n; ++i) {
                    if (BU8(bt, ActOff(i)) != 0) continue;
                    uint8_t *act = bt.Act(i);
                    bt.h->SetPartyMember(S32(act + 4), m);  // FieldClass::SetPartyMember(int, int) on GameClass+0x350d0
                    CallSetBtlPlayerParam(bt, act, m);
                    BW32(bt, 0x7dfc, static_cast<uint32_t>(Add(BS32(bt, 0x7dfc), 1)));
                    const uint64_t obj = U64(act + 0x648);
                    ResetChrAction(bt, act);
                    W32(act + 0x638, 0);
                    CallSetChrWaitAnim(bt, act);
                    CallSetChrStatusNoDisp(bt, act);
                    CallSetPlayerBasePos(bt, act);
                    const int32_t x = S32(act + 0x63c);
                    const float y = static_cast<float>(S32(act + 0x640));
                    if (uint8_t *o = bt.Mem(obj, 0x34)) {
                        W32(o + 0x24, 0);
                        W32(o + 0x30, 0);
                        WF(o + 0x1c, static_cast<float>(x));
                        WF(o + 0x20, y);
                        WF(o + 0x2c, y);
                        WF(o + 0x28, static_cast<float>(Add(x, 0x110)));
                    } else {
                        bt.h->SetObjectHome(act, static_cast<float>(x), y);
                    }
                    CallMoveBasePos(bt, act, 0xc, true);
                    CallInitATBWait(bt, act);
                    break;
                }
                break;
            }
            case 80: {  // 0x38d3b0: the character's sprite moves (table 0x31833a)
                const int32_t s = CB(bt, P + 1), w1 = CW(bt, P + 2), w2 = CW(bt, P + 4);
                pc = Add(P, 7);
                if (!cur(&a) || static_cast<uint32_t>(s) > 3) break;
                uint8_t *act = &bt.b[static_cast<size_t>(a)];
                const int32_t frames = CB(bt, P + 6);
                if (s == 1) {
                    CallMoveBasePos(bt, act, frames, true);
                } else if (s == 2) {
                    MoveActionPos(bt, act, frames);
                } else {
                    float x = static_cast<float>(w1), y = static_cast<float>(w2);
                    if (s == 0) {
                        x = ObjF(bt, act, 0x1c) + x;
                        y = ObjF(bt, act, 0x20) + y;
                    }
                    Home(bt, act, x, y);
                    CallMovePos(bt, act, FCvt(x), FCvt(y), -1);
                    if (S32(act + 0x14) == 1) {
                        if (bt.Mem(U64(act + 0x648) + 0x1c, 8)) {
                            x = ObjF(bt, act, 0x1c);
                            y = ObjF(bt, act, 0x20);
                        }
                        W32(act + 0x63c, static_cast<uint32_t>(FCvt(x)));
                        W32(act + 0x640, static_cast<uint32_t>(FCvt(y)));
                    }
                }
                break;
            }
            case 83: {  // 0x38c728: the character's base position (+0x63c / +0x640) and the sprite's home
                const int32_t s = CB(bt, P + 1), w1 = CW(bt, P + 2), w2 = CW(bt, P + 4);
                pc = Add(P, 6);
                if (!cur(&a)) break;
                uint8_t *act = &bt.b[static_cast<size_t>(a)];
                if (s == 0) {
                    W32(act + 0x63c, static_cast<uint32_t>(FCvt(ObjF(bt, act, 0x28) + static_cast<float>(w1))));
                    W32(act + 0x640, static_cast<uint32_t>(FCvt(ObjF(bt, act, 0x2c) + static_cast<float>(w2))));
                } else if (s == 1) {
                    W32(act + 0x640, static_cast<uint32_t>(Add(Wrap(static_cast<int64_t>(S32(act + 4)) * 0x2a), 0x50)));
                    CallSetPlayerBasePos(bt, act);
                    W32(act + 0x63c, static_cast<uint32_t>(Add(S32(act + 0x63c), w1)));
                    W32(act + 0x640, static_cast<uint32_t>(Add(S32(act + 0x640), w2)));
                } else if (s == 2) {
                    W32(act + 0x63c, static_cast<uint32_t>(w1));
                    W32(act + 0x640, static_cast<uint32_t>(w2));
                }
                Home(bt, act, static_cast<float>(S32(act + 0x63c)), static_cast<float>(S32(act + 0x640)));
                break;
            }
            case 110: {  // 0x38cae8: the script's attack forms (table 0x318342)
                const int32_t s = CB(bt, P + 1), neg = CB(bt, P + 2), self = CB(bt, P + 3), ind = CB(bt, P + 4);
                int32_t pw = CW(bt, P + 5);
                if (ind == 1) pw = BS32(bt, 0x87cc + 4 * static_cast<int64_t>(pw));
                const bool ok = cur(&a);
                uint8_t *act = ok ? &bt.b[static_cast<size_t>(a)] : nullptr;
                // The shared tail: +0xb0 = 0, +0xa8 / +0xac = rodata 0x6f718 {100, 0}, the action bits cleared.
                const auto attack_end = [&]() {
                    const uint32_t b8 = U32(act + 0xb8), c0 = U32(act + 0xc0);
                    W32(act + 0xb0, 0);
                    W32(act + 0xa8, 100);
                    W32(act + 0xac, 0);
                    W32(act + 0xb8, b8 & 0xffff1fffu);
                    W32(act + 0xc0, c0 & 0xfffb071fu);
                };
                switch (s) {
                    case 0: {  // a physical attack
                        const int32_t b7 = CB(bt, P + 7), b8 = CB(bt, P + 8), w = CW(bt, P + 9);
                        pc = Add(P, 11);
                        if (!ok) break;
                        CallSetUseWeaponParam(bt, act, S32(act + 0x174));
                        W32(act + 0xb0, static_cast<uint32_t>(b8));
                        W32(act + 0xa8, static_cast<uint32_t>(pw));
                        W32(act + 0xac, static_cast<uint32_t>(b7));
                        BscSetAttackStatus(act, w);
                        CallSetTargetNormalPhysicAttack(bt, act, neg != 0);
                        attack_end();
                        break;
                    }
                    case 1:
                    case 2: {  // a magic attack (1: the other form)
                        const int32_t i7 = CB(bt, P + 7);
                        int32_t w8 = CW(bt, P + 8);
                        const int32_t b10 = CB(bt, P + 10), b11 = CB(bt, P + 11), w12 = CW(bt, P + 12);
                        if (i7 == 1) w8 = BS32(bt, 0x87cc + 4 * static_cast<int64_t>(w8));
                        pc = Add(P, 14);
                        if (!ok) break;
                        W32(act + 0xb0, static_cast<uint32_t>(b11));
                        W32(act + 0xa8, static_cast<uint32_t>(pw));
                        W32(act + 0xac, static_cast<uint32_t>(b10));
                        BscSetAttackStatus(act, w12);
                        CallSetTargetNormalMagicAttack(bt, act, s == 1, neg != 0, w8);
                        attack_end();
                        break;
                    }
                    case 3: {  // a spell action
                        const int32_t w = CW(bt, P + 7);
                        pc = Add(P, 9);
                        if (!ok || w < 1) break;
                        W32(act + 0x46c, static_cast<uint32_t>(w));
                        W32(act + 0xa8, static_cast<uint32_t>(pw));
                        CallSetActionMagicAttack(bt, act);
                        W32(act + 0xa8, 100);
                        break;
                    }
                    case 4: {  // damage (B7 0) / MP damage (1) from a value, with a random spread
                        const int32_t b7 = CB(bt, P + 7);
                        const int32_t lo = static_cast<int8_t>(CB(bt, P + 8)), hi = static_cast<int8_t>(CB(bt, P + 9));
                        const int32_t vk = CB(bt, P + 10), vv = CL(bt, P + 11);
                        pc = Add(P, 15);
                        if (BS32(bt, 0x7e9c) < 1) break;
                        const int32_t lo100 = Wrap(static_cast<int64_t>(lo) * 100);
                        const int32_t span = Wrap(static_cast<int64_t>(Wrap(static_cast<int64_t>(hi) - lo)) * 100);
                        for (int64_t i = 0; i < static_cast<int64_t>(BS32(bt, 0x7e9c)); ++i) {
                            uint8_t *t = ActAt(bt, BU64(bt, 0x7ea0 + 8 * i));
                            if (!t) continue;
                            bool skip = false;  // (no current character: every target is hit)
                            if (ok) {
                                if ((act[0xc1] & 0x20) && S32(t + 0xa4) != 0) skip = true;
                                else skip = (t[0xb9] & 0xc) != 0 || (t[0xb4] & 0xc0) != 0;
                            }
                            if (skip) {
                                W32(t + 0xbc, U32(t + 0xbc) | 2u);
                                continue;
                            }
                            const int64_t fr = Frame(bt);
                            const int32_t saved = BS32(bt, fr + 0x10);
                            BW32(bt, fr + 0x10, static_cast<uint32_t>(self == 0 ? saved : S32(t + 4)));
                            const int32_t v = BscGetValue(bt, vk, vv);
                            BW32(bt, Frame(bt) + 0x10, static_cast<uint32_t>(saved));
                            const int32_t base = SDiv(Wrap(static_cast<int64_t>(v) * pw), 100);
                            const int32_t r = bt.h->Rand(span);
                            int32_t x = Add(SDiv(Wrap(static_cast<int64_t>(Add(r, lo100)) * base), 10000), base);
                            if (b7 == 1) {
                                if (neg == 0) x = Wrap(-static_cast<int64_t>(x));
                                const int32_t d = Add(S32(t + 0xd0), x);
                                W32(t + 0xd0, static_cast<uint32_t>(d));
                                W32(t + 0xbc, U32(t + 0xbc) | 0x29u);
                                if (d <= -1000) W32(t + 0xd0, static_cast<uint32_t>(-999));
                                else if (d >= 1000) W32(t + 0xd0, 999);
                            } else if (b7 == 0) {
                                if (neg == 0) x = Wrap(-static_cast<int64_t>(x));
                                const int32_t d = Add(S32(t + 0xc8), x);
                                W32(t + 0xc8, static_cast<uint32_t>(d));
                                W32(t + 0xbc, U32(t + 0xbc) | 0x19u);
                                const int32_t m0 = d < 0 ? Wrap(-static_cast<int64_t>(d)) : d;  // MATH_ABS
                                int32_t m;
                                if (BU8(bt, 0x7df2) & 1) {  // the damage cap past 9999
                                    m = m0 > 9999 ? static_cast<int32_t>(9999u + (static_cast<uint32_t>(m0 - 9999) >> 1)) : m0;
                                    m = m < 99999 ? m : 99999;
                                } else {
                                    m = m0 < 9999 ? m0 : 9999;
                                }
                                W32(t + 0xc8, static_cast<uint32_t>(S32(t + 0xc8) < 0 ? Wrap(-static_cast<int64_t>(m)) : m));
                            }
                        }
                        break;
                    }
                    case 5: {  // the targets' drop item (2) / gil (1)
                        const int32_t w = CW(bt, P + 7);
                        pc = Add(P, 9);
                        if (!ok || w < 1) break;
                        for (int64_t i = 0; i < static_cast<int64_t>(BS32(bt, 0x7e9c)); ++i) {
                            const uint8_t *t = ActAt(bt, BU64(bt, 0x7ea0 + 8 * i));
                            if (!t) continue;
                            if (w == 2) {
                                const int32_t id = ability::S16(EnemyData(*bt.g, S32(t + 0x10)) + 0x44);
                                BW32(bt, 0x7e14, static_cast<uint32_t>(id));
                                AddItem(*bt.g, id, 1);
                            } else if (w == 1) {
                                const int32_t gil = std::max(1, S32(EnemyData(*bt.g, S32(t + 0x10)) + 0x14) / 4);
                                BW32(bt, 0x7e10, static_cast<uint32_t>(gil));
                                ability::AddMoney(*bt.g, gil);
                            }
                        }
                        break;
                    }
                    default:
                        pc = Add(P, 7);
                        break;
                }
                break;
            }
            case 210:  // 0x38c8b4: BSC_SetPaletteFade(B1, colour B2, B3, B4, B5 != 0)
                pc = Add(P, 6);
                Fx(bt, ScriptFxId::kBscPaletteFade, nullptr, 0,
                   {CB(bt, P + 1), static_cast<int32_t>(ColorTable(static_cast<uint32_t>(CB(bt, P + 2)))), CB(bt, P + 3),
                    CB(bt, P + 4), CB(bt, P + 5) != 0 ? 1 : 0});
                break;
            case 240:  // 0x38e9d0: +0x6dfc..+0x6e0b = rodata 0x6fb30 {6, 0, 0, 0}; the step ends
                BW32(bt, 0x6dfc, 6);
                BW32(bt, 0x6e00, 0);
                BW64(bt, 0x6e04, 0);
                stop = 1;
                break;
            case 241:  // 0x38ebc0
                BW32(bt, 0x6dec, 4);
                stop = 1;
                break;
            case 242:  // 0x38e9c0: rodata 0x6f880 {5, 0, 0, 0}
                BW32(bt, 0x6dfc, 5);
                BW32(bt, 0x6e00, 0);
                BW64(bt, 0x6e04, 0);
                stop = 1;
                break;
            case 245: {  // 0x38eb68: the targets from the +0x7f08 list (a covered target: its +0x70 entry); the step ends (1)
                std::memset(&bt.b[0x7e9c], 0, 0x6c);
                const int32_t n = BS32(bt, 0x7f08);
                const uint8_t f = BU8(bt, 0x6e7d);
                if (n >= 1) {
                    for (int64_t i = 0; i < n; ++i) {
                        uint64_t p = BU64(bt, 0x7f10 + 8 * i);
                        if (PtrU8(bt, p + 0xbc) & 4) p = BU64(bt, 0x7f80 + 8 * i);
                        BW64(bt, 0x7ea0 + 8 * i, p);
                    }
                    BW32(bt, 0x7e9c, static_cast<uint32_t>(n));
                }
                BW8(bt, 0x7db1, f);
                BW8(bt, 0x7db0, 1);
                stop = 2;
                break;
            }
            case 246:  // 0x38ea00: +0x7db4 = 1 unless +0x6e7c; the step ends (1)
                if (BU8(bt, 0x6e7c) == 0) BW16(bt, 0x7db4, 1);
                stop = 2;
                break;
            case 250:  // 0x38d5e0: BSC_SetEventStartParam(B1, true, false)
            case 251:  // 0x38d6f0: (B1, true, true)
            case 252:  // 0x38c6b0: (B1, false, false)
                pc = Add(P, 2);
                BscSetEventStartParam(bt, CB(bt, P + 1), op != 252, op == 251);
                break;
            case 253: {  // 0x38e93c: the frame's +0xc actor (unchecked) into the menu queue; the step ends
                uint8_t *act = &bt.b[static_cast<size_t>(ActOff(BS32(bt, Frame(bt) + 0xc)))];
                CallAddMenuQueue(bt, act);
                W32(act + 0xbc, U32(act + 0xbc) | 0x80000u);
                stop = 1;
                break;
            }
            case 254:  // 0x38ea18: the frame's +0xc actor's +0x19c = 0, then 255
                BW32(bt, ActOff(BS32(bt, Frame(bt) + 0xc)) + 0x19c, 0);
                [[fallthrough]];
            case 255: {  // 0x38ea34: the frame ends (type 100 aside: the ATB wait / the death)
                const int64_t fr = Frame(bt);
                const int32_t type = BS32(bt, fr + 4);
                if (type != 100) {
                    uint8_t *act = &bt.b[static_cast<size_t>(ActOff(BS32(bt, fr + 0xc)))];
                    int32_t t = type;
                    if (BS32(bt, fr) == 0 && static_cast<uint32_t>(t) >= 2u && !(act[0xb9] & 4) && !(BU8(bt, 0x7df1) & 2)) {
                        CallInitATBWait(bt, act);
                        t = BS32(bt, Frame(bt) + 4);
                    }
                    if (t == 3) {
                        CallDeadBtlCharacter(bt, act, false);
                        W32(act + 0xc0, U32(act + 0xc0) & 0xfffffdffu);
                    }
                }
                return pop();
            }
            default:  // 0x38eaf0: every unmapped opcode (0 included) ends the frame
                return pop();
        }
        if (stop) {
            BW32(bt, Frame(bt) + 0x14, static_cast<uint32_t>(pc));
            return stop == 2 ? true : acc;
        }
        if (!cont || pc == 0) break;
        d = BS32(bt, kDepth);
    }
    BW32(bt, Frame(bt) + 0x14, static_cast<uint32_t>(pc));
    return acc;
}

}  // namespace ffd::game::btl
