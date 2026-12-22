// start_data.cpp -- GameClass::ReadStartData and InitGameData's MEMBER_STATUS slices (Milestone 89). See start_data.h.
//
// PARITY-FILE: VERIFIED emu_start (tools/parity/emu_start.py: whole roster images, GameClass+0x1a17c / +0x21524, the
// party table and the return value against the original under unicorn)
//
// This software may be modified and distributed under the terms of the MIT license.
#include "game/start_data.h"

#include <algorithm>
#include <cstring>

namespace ffd::game::start {

bool g_start_canary = false;

namespace {

namespace ab = ability;

// MEMBER_STATUS k (GameClass+0x1a180 + k * 0x4c4). The original's loops run to GameClass+0x1a17c, which a count above
// 24 would take past the roster into the party table: chara_set.dat has 21, emu_start keeps counts <= 24, and the
// port stops at the roster's end (kRosterSize).
ab::MemberImage &Member(ab::GameState &g, int64_t k) { return g.roster[static_cast<size_t>(k)]; }
int64_t Count(const ab::GameState &g) { return std::min<int64_t>(g.member_count, ab::kRosterSize); }

void W16(uint8_t *p, uint32_t v) {
    p[0] = static_cast<uint8_t>(v);
    p[1] = static_cast<uint8_t>(v >> 8);
}
void W32(uint8_t *p, uint32_t v) { ab::W32Le(p, v); }

// GameClass+0x34448 / +0x34450: the bytearray reader (data, position).
struct Reader {
    const uint8_t *d;
    int32_t pos;
    uint8_t U8() { return d[pos++]; }
    // `ldrh; rev; lsr #16` (ReadStartData's BE16, zero-extended).
    uint32_t U16Be() {
        const uint32_t v = static_cast<uint32_t>(d[pos] << 8 | d[pos + 1]);
        pos += 2;
        return v;
    }
};

// `ldrsb; add` -- the sign of the skip count matters.
int32_t Skip(int32_t pos, uint8_t n) { return static_cast<int32_t>(static_cast<int64_t>(pos) + static_cast<int8_t>(n)); }

// 0x3e0524..0x3e0558 / 0x3e05f8..0x3e0620: `sxth; ubfx #28, #3; add; and #7; sbfx #3, #13` -- the bit of id `v` (a
// zero-extended u16) in the member's bit set at `base` (byte (s16)v / 8 rounded toward zero, bit v & 7).
void SetBit(uint8_t *m, int32_t base, uint32_t v) {
    const int32_t s = static_cast<int16_t>(v);
    const uint32_t sum = v + ((static_cast<uint32_t>(s) >> 28) & 7u);
    const int32_t byte = static_cast<int32_t>(static_cast<int16_t>(static_cast<uint16_t>(sum & 0xffffu))) >> 3;
    m[base + byte] = static_cast<uint8_t>(m[base + byte] | 1u << (v & 7u));
}

}  // namespace

// PARITY: VERIFIED MEMBER_STATUS::Init @ 0x3ad0f0..0x3ad168 (emu_start)
void MemberInit(ab::MemberImage &m) {
    uint8_t *p = m.data();
    std::memset(p + 0xc0, 0, 0x10);
    W16(p + 0x494, 0xffff);
    std::memset(p + 0x9c, 0, 0x10);
    std::memset(p + 0x80, 0, 0x20);
    W32(p + 0x49c, 0xffffffffu);
    std::memset(p + 0x60, 0, 0x20);
    std::memset(p + 0x40, 0, 0x20);
    std::memset(p + 0xd0, 0, 0x20);
    std::memset(p + 0xf0, 0, 0x20);
    std::memset(p + 0x10d, 0, 8);
    std::memset(p + 0x118, 0, 0xa0);  // ten q stores +0x118..+0x1b7
    std::memset(p + 0x204, 0, 0x20);
    std::memset(p + 0x1e4, 0, 0x20);
    std::memset(p + 0x1d4, 0, 0x10);
    std::memset(p + 0x4ac, 0, 0x10);
}

// PARITY: VERIFIED GameClass::InitGameData @ 0x3dfd3c..0x3dfdbc (emu_start)
void InitGameDataMembers(ab::GameState &g, uint8_t job_level_cap) {
    // `cmp w8, #1; b.lt`: the count is GameClass+0x1a17c, re-read after each record.
    for (int64_t k = 0; k < Count(g); ++k) {
        ab::MemberImage &ms = Member(g, k);
        uint8_t *m = ms.data();
        MemberInit(ms);
        // `mul x8, x8, #0x0101010101010101; stp x8, x8, [m, #0xd8]; str w8, [m, #0xe8]`
        std::memset(m + 0xd8, job_level_cap, 0x14);
    }
}

// PARITY: VERIFIED GameClass::InitGameData @ 0x3dff20..0x3dff8c (emu_start)
void InitGameDataModels(ab::GameState &g) {
    for (int64_t k = 0; k < Count(g); ++k) {
        uint8_t *m = Member(g, k).data();
        W16(m + 0x494, 0xffff);
        std::memset(m + 0x49c, 0xff, 8);
        W16(m + 0x4a8, 0x101);
        W16(m + 0x4ae, 0xffff);
        W32(m + 0x4a4, 0xffffffffu);
        W32(m + 0x4aa, 0xffff0101u);
        std::memset(m + 0x4b0, 0xff, 8);
        std::memset(m + 0x4b8, 0xff, 8);
        W32(m + 0x4c0, 0xffffffffu);
    }
}

// PARITY: VERIFIED GameClass::InitGameData @ 0x3dfc50..0x3dffac, the ability::GameState part (emu_start)
void InitGameData(ab::GameState &g, const StartWords &w, party::Members &m) {
    g.party_slots.fill(-1);
    g.fixed_stats.fill(10);
    for (auto &b : g.party_magic) b.fill(0);
    for (auto &b : g.party_ability) b.fill(0);
    g.job_open[0] = g.job_open[1] = g.job_open[2] = 0;  // `stur wzr, [x11, #0x8f]`: +0x21523..+0x21526
    InitGameDataMembers(g, w.job_level_cap);
    g.party = w.party;
    g.money.fill(0);
    g.bag = w.bag;
    int32_t party_word = g.party;
    party::Table t{&party_word, g.party_slots.data(), nullptr};
    party::SetPartyMember(t, m, 0, w.start_member);
    g.party = party_word;
    g.party_slots[0] = w.start_member;
    g.party_slots[8] = w.party1_member;
    InitGameDataModels(g);
}

// PARITY: GLUE-ADAPTER accessor (little-endian words of the GameClass image)
int32_t GameWords::I32(uint32_t off) const { return ab::S32(At(off)); }
// PARITY: GLUE-ADAPTER accessor
void GameWords::SetI32(uint32_t off, int32_t v) { W32(At(off), static_cast<uint32_t>(v)); }
// PARITY: GLUE-ADAPTER accessor
int64_t GameWords::I64(uint32_t off) const {
    int64_t v;
    std::memcpy(&v, At(off), 8);
    return v;
}
// PARITY: GLUE-ADAPTER accessor
void GameWords::SetI64(uint32_t off, int64_t v) { std::memcpy(At(off), &v, 8); }

// PARITY: VERIFIED GameClass::InitGameData @ 0x3dfc50..0x3dffac, the GameWords part (emu_start: the words, the bags and
// the SetVolume / SetFixScreen calls). [g_pGame] (the global GameClass, x22) is `this`.
void InitGameDataWords(GameWords &gw, const StartWords &w, uint8_t field_constant_11e, const NewGameHost &h) {
    constexpr uint32_t F = GameWords::kField;
    gw.SetI32(0x43534, 0);                                // 0x3dfcac
    gw.SetI32(0x169cc, field_constant_11e);               // 0x3dfd08: [[GameClass+0x4de88] + 0x11e] (u8)
    gw.At(0x2172c)[0] = gw.At(0x2172c)[1] = 0;            // 0x3dfd0c `strh wzr`
    gw.At(0x2172e)[0] = 0;                                // 0x3dfd14
    gw.SetI32(0x1a170, 0);
    gw.SetI32(0x1a174, 0);
    gw.SetI32(0x1a178, 0);
    // (0x3dfd7c..0x3dfdbc: the roster loop, InitGameDataMembers)
    gw.SetI32(0x1a174, 0);                                // 0x3dfdcc
    gw.SetI32(0x1a138, 100);                              // 0x3dfdd4 `str d0` {100, 100}
    gw.SetI32(0x1a13c, 100);
    if (h.set_volume) h.set_volume(100);
    if (h.set_volume) h.set_volume(gw.I32(0x1a13c));
    gw.SetI32(0x1a148, 0);
    gw.SetI32(0x1a140, 0);                                // 0x3dfe0c `str d0` (zero)
    gw.SetI32(0x1a144, 0);
    if (h.set_fix_screen) h.set_fix_screen(gw.I32(0x1a148) != 0);
    // 0x3dfe44: the q at 0x6fa20 = {0, 2, 2, 0} -> +0x1a14c..+0x1a15b, +0x1a15c = 1, +0x42ce0 = 0.
    gw.SetI32(0x1a14c, 0);
    gw.SetI32(0x1a150, 2);
    gw.SetI32(0x1a154, 2);
    gw.SetI32(0x1a158, 0);
    gw.SetI32(0x1a15c, 1);
    gw.SetI32(0x42ce0, 0);
    // (0x3dfe54: FieldClass::InitFlagAndVariableOfStart)
    gw.SetI64(F + 0xc70, 0);
    // 0x3dfe8c: the q at 0x6f8d0 = {-1, 0, 0, 0} -> +0x25348.
    gw.SetI32(0x25348, -1);
    gw.SetI32(0x2534c, 0);
    gw.SetI32(0x25350, 0);
    gw.SetI32(0x25354, 0);
    gw.SetI32(F + 0xc78, 0);
    gw.SetI32(F + 0xc80, 0);
    gw.At(F)[0] = 0;
    gw.SetI32(0x21420, 0);                                // 0x3dfe9c `stp wzr, w8, [x24]` (+0x21424: GameState::party)
    std::memset(gw.At(0x21734), 0, 0x3c00);               // 0x3dfeb4: the three bags (counts 0xa00, ids 0xa00 each)
    gw.SetI32(0x1a130, 0);                                // 0x3dfec8 `str xzr, [x25]`
    gw.SetI32(0x1a134, 0);
    // 0x3dfecc: bag * 5 << 9 = bag * 0xa00 (s32 bag, sign-extended).
    const int64_t off = static_cast<int64_t>(w.bag) * 0xa00;
    gw.SetI64(0x25338, 0x21734 + off);                    // [GameClass+0x25338]: the bag's counts
    gw.SetI64(0x25340, 0x23534 + off);                    // [GameClass+0x25340]: the bag's ids
    // (0x3dfef0: FieldClass::SetPartyMember and the party table: InitGameData)
    gw.At(0x4bbb5)[0] = g_start_canary ? 1 : 0;           // 0x3dff34
    gw.SetI32(0x3447c, -1);
    gw.SetI64(0x34730, -1);
}

// PARITY: GLUE-ADAPTER accessor (MEMBER_STATUS words of the roster)
int32_t RosterMembers::Word(int32_t id, size_t off) const {
    return id >= 0 && id < ab::kRosterSize ? ab::S32(&g_.roster[static_cast<size_t>(id)][off]) : 0;
}

// PARITY: GLUE-ADAPTER accessor
void RosterMembers::SetWord(int32_t id, size_t off, int32_t v) {
    if (id >= 0 && id < ab::kRosterSize) ab::W32Le(&g_.roster[static_cast<size_t>(id)][off], static_cast<uint32_t>(v));
}

// PARITY: VERIFIED GameClass::ReadStartData @ 0x3dffac..0x3e0710 (emu_start)
// The reader's NULL checks after 0x3e0024 never fire: [GameClass+0x34448] is set to the loaded (non-NULL) data at
// 0x3e0044 / 0x3e04b4 and nothing between them writes it (SetJobStatus / AddMemberSlotAbility / InitMemberAbilitySlot
// / strcpy / MATH_MIN / MATH_MAX do not touch it): those branches are proven dead and not ported.
bool ReadStartData(ab::GameState &g, const StartWords &w, const uint8_t *file, size_t size,
                   const std::vector<std::string> &names) {
    (void)size;
    if (file) {
        Reader r{file, 0};
        // 0x3e0034: section 0 at the s32 at +4. The count: `lsl #8; sxth; orr` (sign-extended high byte | low byte).
        r.pos = ab::S32(file + 4);
        const int32_t hi = static_cast<int16_t>(static_cast<uint16_t>(file[r.pos] << 8));
        g.member_count = hi | file[r.pos + 1];
        r.pos += 2;
        for (int64_t k = 0; k < Count(g); ++k) {
            ab::MemberImage &ms = Member(g, k);
            uint8_t *m = ms.data();
            // 0x3e0114: strcpy(m, names[k]) (__strcpy_chk, 0x30).
            const std::string &name = static_cast<size_t>(k) < names.size() ? names[static_cast<size_t>(k)] : std::string();
            std::memcpy(m, name.c_str(), name.size() + 1);
            // 0x3e013c: u8 n, skip n (s8); +0x31, +0x32, +0x34 job, the level byte.
            const uint8_t n = r.U8();
            r.pos = Skip(r.pos, n);
            m[0x31] = r.U8();
            m[0x32] = r.U8();
            m[0x34] = r.U8();
            const int32_t b = r.U8();
            // 0x3e01c0: MATH_MIN(+0x1a0c0, MATH_MAX(1, b) - 1).
            const int32_t lv = std::min(w.level_cap, std::max(1, b) - 1);
            m[0x114] = static_cast<uint8_t>(lv);
            const int64_t at = static_cast<int64_t>(static_cast<int8_t>(lv)) * 9;
            const uint8_t *rec = g.t->levels.data() + at;
            W32(m + 0x38, static_cast<uint32_t>(rec[7]) << 24 | static_cast<uint32_t>(rec[8]) << 16 |
                              static_cast<uint32_t>(rec[9]) << 8 | rec[10]);
            W32(m + 0x3c, 0);
            for (int i = 0; i < 7; ++i) W16(m + 0x40 + 2 * i, r.U8());
            // 0x3e02b4: +0x34 = +0x34 (re-stored), then SetJobStatus(m, true).
            ab::SetJobStatus(g, ms, true);
            // 0x3e02c8: the hand, five equipment ids, +0x58, six set abilities.
            const int32_t p = r.pos;
            m[0x33] = file[p];
            r.pos = p + 1;
            for (int i = 0; i < 5; ++i) W16(m + 0x4e + 2 * i, r.U16Be());
            W32(m + 0x58, file[p + 11]);
            r.pos = p + 12;
            for (int i = 0; i < 6; ++i) {
                const uint32_t id = r.U16Be();
                ab::AddMemberSlotAbility(g, ms, static_cast<int16_t>(id));
            }
            // 0x3e008c: +0xb6 (s16), +0xb8..+0xbb, +0xac = 0, +0xbc (s32).
            W16(m + 0xb6, r.U8());
            m[0xb8] = r.U8();
            m[0xb9] = r.U8();
            m[0xba] = r.U8();
            m[0xbb] = r.U8();
            const uint8_t last = r.U8();
            W32(m + 0xac, 0);
            W32(m + 0xbc, last);
        }
        // 0x3e04a8: section 1 at the s32 at +8: u8 count, then (count / 2 at most, one per member) the learned
        // abilities and spells.
        r.pos = ab::S32(file + 8);
        const uint32_t c = r.U8();
        if (c != 0 && g.member_count >= 1) {
            for (uint64_t x = 0;; x += 2) {
                ab::MemberImage &ms = Member(g, static_cast<int64_t>(x >> 1));
                uint8_t *m = ms.data();
                uint32_t n = r.U8();
                for (; n != 0; --n) {
                    const uint32_t id = r.U16Be();
                    if (static_cast<int16_t>(id) > 0x7f) continue;
                    SetBit(m, g_start_canary ? 0x9d : 0x9c, id);
                    ab::InitMemberAbilitySlot(g, ms, false);
                    ab::SetJobStatus(g, ms, false);
                }
                uint32_t n2 = r.U8();
                for (; n2 != 0; --n2) {
                    const uint32_t id = r.U16Be();
                    if (static_cast<int16_t>(id) <= 0xff) SetBit(m, 0x5c, id);
                }
                // 0x3e0638: `cmp x25, x12; b.hs` then `cmp x25, 2 * count (ldrsw); b.ge`.
                if (x + 2 >= c) break;
                if (static_cast<int64_t>(x + 2) >= 2 * static_cast<int64_t>(g.member_count)) break;
            }
        }
    }
    // 0x3e0680: GameClass+0x21524 |= 2 (the Freelancer job), then every member's stats, condition and full HP / MP.
    g.job_open[0] = static_cast<uint8_t>(g.job_open[0] | 2);
    for (int64_t k = 0; k < Count(g); ++k) {
        ab::MemberImage &ms = Member(g, k);
        uint8_t *m = ms.data();
        ab::SetJobStatus(g, ms, false);
        W32(m + 0x120, 0);
        std::memcpy(m + 0x118, m + 0x1f0, 8);
    }
    return file != nullptr;
}

// PARITY: VERIFIED GameClass::AddJp @ 0x3e7024..0x3e708c (emu_start)
bool AddJp(ab::GameState &g, int32_t member, int32_t jp) {
    // `smaddl x8, w1, #0x4c4, x0; ldrb [x8, #0x1a23c]; tbz #0` (the caller keeps member inside the roster).
    uint8_t *m = Member(g, member).data();
    if (m[0xbc] & 1) {
        const int32_t v = static_cast<int32_t>(static_cast<uint32_t>(ab::S32(m + 0xc0)) + static_cast<uint32_t>(jp));
        W32(m + 0xc0, static_cast<uint32_t>(std::max(0, std::min(0xff, v))));
    }
    return true;
}

}  // namespace ffd::game::start
