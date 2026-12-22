// field_party.cpp -- the party table (see field_party.h). Every function is a
// 1-to-1 port of the cited libjniproxy.so range, verified by
// tools/parity/emu_party.py (unicorn, 0 mismatches, full instruction coverage).
#include "game/field_party.h"

namespace ffd::game::party {

namespace {
// The flat slot index the original computes: GameClass+0x21428 +
// (ldrsw party) * 0x20 + slot * 4. Indices outside the 3 x 8 table address
// the money words / other GameClass fields in the original: not modelled
// (reads give -1, writes are dropped); the callers keep party in 0..2.
// PARITY: VERIFIED GameClass party table indexing @ 0x3e20e8..0x3e2104 (add x8, x0, party, lsl #5); emu_party
int64_t Flat(const Table &t, int32_t slot) { return static_cast<int64_t>(*t.party) * kSlots + slot; }
// PARITY: GLUE-ADAPTER the modelled 3 x 8 extent of GameClass+0x21428
bool InTable(int64_t fi) { return fi >= 0 && fi < static_cast<int64_t>(kParties) * kSlots; }
}  // namespace

// PARITY: VERIFIED GameClass::GetPartyMemberID @ 0x3e20e8..0x3e210c; emu_party
int32_t GetPartyMemberID(const Table &t, int32_t slot) {
    const int64_t fi = Flat(t, slot);
    if (fi == -1) return *t.party;  // (the word before the table, GameClass+0x21424: MEMBER_ENTRY with a place of -1 reads it)
    return InTable(fi) ? t.slots[fi] : -1;
}

// PARITY: VERIFIED GameClass::SetPartyMemberID @ 0x3e3390..0x3e33b4; emu_party
void SetPartyMemberID(const Table &t, int32_t slot, int32_t id) {
    const int64_t fi = Flat(t, slot);
    if (InTable(fi)) t.slots[fi] = id;
}

// PARITY: VERIFIED GameClass::GetUsePartyNumber @ 0x3e32a4..0x3e32b4; emu_party
int32_t GetUsePartyNumber(const Table &t) { return *t.party; }

// PARITY: VERIFIED GameClass::SetUsePartyNumber @ 0x3e32b4..0x3e32c4; emu_party
void SetUsePartyNumber(const Table &t, int32_t n) { *t.party = n; }

// PARITY: VERIFIED GameClass::GetPartyMemberData @ 0x3e3710..0x3e375c; emu_party
int32_t GetPartyMemberData(const Table &t, int32_t slot) {
    if (static_cast<uint32_t>(slot) > 7u) return -1;  // cmp w1, #7; b.hi -> nullptr
    const int32_t id = GetPartyMemberID(t, slot);     // (uxtw slot: 0..7 here)
    return id == -1 ? -1 : id;                        // GameClass+0x1a180 + id * 0x4c4
}

// PARITY: VERIFIED GameClass::GetControlMemberPos @ 0x3f3314..0x3f3410; emu_party
int32_t GetControlMemberPos(const Table &t) {
    for (int32_t i = 0; i < 7; ++i)
        if (GetPartyMemberID(t, i) != -1) return i;
    return GetPartyMemberID(t, 7) == -1 ? 0 : 7;  // csel w0, wzr, #7, eq
}

// PARITY: VERIFIED GameClass::GetMemberNo @ 0x3ea6d4..0x3ea7d0; emu_party
int32_t GetMemberNo(const Table &t, int32_t member) {
    for (int32_t i = 0; i < kSlots; ++i)
        if (GetPartyMemberID(t, i) == member) return i;
    return -1;  // csinv w0, #7, wzr, eq
}

// PARITY: VERIFIED FieldClass::InitEntryPartyMember @ 0x3bd00c..0x3bd04c; emu_party
void InitEntryPartyMember(const Table &t) {
    t.entry[0] = 0;
    t.entry[1] = 0;
    t.entry[2] = 0;
}

// PARITY: VERIFIED FieldClass::AddEntryPartyMember @ 0x3bd04c..0x3bd0c4; emu_party
void AddEntryPartyMember(const Table &t, Members &m, int32_t member) {
    if (static_cast<uint32_t>(member) >= 0x18u) {  // cmp w1, #0x18; b.lo
        m.EntryError(member, true);
        return;
    }
    const uint32_t u = static_cast<uint32_t>(member);
    t.entry[u >> 3] = static_cast<uint8_t>(t.entry[u >> 3] | (1u << (u & 7)));
}

// PARITY: VERIFIED FieldClass::SetEntryPartyMember @ 0x3bd0c4..0x3bd15c; emu_party
void SetEntryPartyMember(const Table &t, Members &m, int32_t member, bool entry) {
    if (static_cast<uint32_t>(member) >= 0x18u) {
        m.EntryError(member, entry);
        return;
    }
    const uint32_t u = static_cast<uint32_t>(member);
    const uint8_t bit = static_cast<uint8_t>(1u << (u & 7));
    t.entry[u >> 3] = static_cast<uint8_t>(entry ? (t.entry[u >> 3] | bit) : (t.entry[u >> 3] & ~bit));
}

// PARITY: VERIFIED FieldClass::SwapPartyMember @ 0x3bd15c..0x3bd278; emu_party
void SwapPartyMember(const Table &t, Members &m, int32_t a, int32_t b) {
    if ((static_cast<uint32_t>(a) | static_cast<uint32_t>(b)) > 7u) return;  // orr; cmp #7; b.hi
    const int32_t ma = GetPartyMemberID(t, a);
    const int32_t mb = GetPartyMemberID(t, b);
    SetPartyMember(t, m, a, -1, 0);
    SetPartyMember(t, m, b, -1, 0);
    // Slot a was just emptied (SetPartyMember(a, -1, 0) always stores -1: a <= 7
    // and GetMemberPosition(-1) = -1), so ra is always 0: 0x3bd1f4..0x3bd208 are
    // dead. rb reads a row only when a == b (slot b now holds mb).
    const int32_t ra = GetPartyMemberID(t, a) != -1 ? m.Row(GetPartyMemberData(t, a)) : 0;
    SetPartyMember(t, m, a, mb, ra);
    const int32_t rb = GetPartyMemberID(t, b) != -1 ? m.Row(GetPartyMemberData(t, b)) : 0;
    SetPartyMember(t, m, b, ma, rb);
}

// PARITY: VERIFIED FieldClass::RemovePartyMember @ 0x3bd278..0x3bd284; emu_party
void RemovePartyMember(const Table &t, Members &m, int32_t slot) { SetPartyMember(t, m, slot, -1, 0); }

// PARITY: VERIFIED FieldClass::SetPartyMember(int, int) @ 0x3bd284..0x3bd2f4; emu_party
void SetPartyMember(const Table &t, Members &m, int32_t slot, int32_t member) {
    // The new member takes the row of the slot's current member. (slot > 7
    // with a member at the flat index: the original reads +0x134 through
    // GetPartyMemberData's nullptr and faults; the port reads row 0.)
    int32_t row = 0;
    if (GetPartyMemberID(t, slot) != -1) {
        const int32_t d = GetPartyMemberData(t, slot);
        row = d == -1 ? 0 : m.Row(d);
    }
    SetPartyMember(t, m, slot, member, row);
}

// PARITY: VERIFIED FieldClass::SetPartyMember(int, int, int) @ 0x3bd2f4..0x3bd3c8; emu_party
void SetPartyMember(const Table &t, Members &m, int32_t slot, int32_t member, int32_t row) {
    if (static_cast<uint32_t>(slot) > 7u) return;
    if (GetMemberPosition(t, member) != -1) return;  // already in the party
    SetPartyMemberID(t, slot, member);
    if (GetPartyMemberID(t, slot) != -1) m.SetRow(GetPartyMemberData(t, slot), row);
    if (GetControlMemberPos(t) >= slot) m.SetControlMember(GetControlMemberPos(t));  // cmp; b.ge (signed)
}

// PARITY: VERIFIED FieldClass::GetPartyMemberFormation @ 0x3bd3c8..0x3bd41c; emu_party
int32_t GetPartyMemberFormation(const Table &t, const Members &m, int32_t slot) {
    if (GetPartyMemberID(t, slot) == -1) return 0;
    const int32_t d = GetPartyMemberData(t, slot);
    return d == -1 ? 0 : m.Row(d);  // (d == -1: the original faults, as in SetPartyMember(int, int))
}

// PARITY: VERIFIED FieldClass::IsMemberExist @ 0x3bd41c..0x3bd438; emu_party
bool IsMemberExist(const Table &t, int32_t member) { return GetMemberPosition(t, member) != -1; }

// PARITY: VERIFIED FieldClass::GetMemberPosition @ 0x3bd438..0x3bd558; emu_party
int32_t GetMemberPosition(const Table &t, int32_t member) {
    if (member == -1) return -1;
    for (int32_t i = 0; i < kSlots; ++i)
        if (GetPartyMemberID(t, i) == member) return i;
    return -1;
}

// PARITY: VERIFIED FieldClass::GetPartyEmptyPosition @ 0x3bd558..0x3bd660; emu_party
int32_t GetPartyEmptyPosition(const Table &t) {
    for (int32_t i = 0; i < kSlots; ++i)
        if (GetPartyMemberID(t, i) == -1) return i;
    return -1;
}

// PARITY: VERIFIED FieldClass::PartyMemberAway @ 0x3bd660..0x3bd944; emu_party
void PartyMemberAway(const Table &t, Members &m) {
    // w21 = no party member has condition bit 0x80 (KO) or 0x40 (stone).
    bool none = true;
    for (int32_t slot = 0; slot < kSlots; ++slot) {
        const int32_t d = GetPartyMemberData(t, slot);
        if (d != -1) none = none && !IsMemberCondition(m, d, 0xc0);
    }
    if (none) return;
    // Otherwise every member's 0xc0 bits are cleared (SetMemberCondition(d, 0xc0, false)).
    for (int32_t slot = 0; slot < kSlots; ++slot) {
        const int32_t d = GetPartyMemberData(t, slot);
        if (d != -1) SetMemberCondition(m, d, 0xc0, false);
    }
}

// PARITY: VERIFIED FieldClass::IsMemberCondition(MEMBER_STATUS *, int) @ 0x3d0014..0x3d0024; emu_party
bool IsMemberCondition(const Members &m, int32_t id, uint32_t bits) { return (m.Cond(id) & bits) != 0; }

// PARITY: VERIFIED FieldClass::SetMemberCondition(MEMBER_STATUS *, int, bool) @ 0x3d5a84..0x3d5adc; emu_party
void SetMemberCondition(Members &m, int32_t id, uint32_t bits, bool set) {
    if (id == -1) return;  // cbz x1
    const uint32_t c = set ? (m.Cond(id) | bits) : (m.Cond(id) & ~bits);
    m.SetCond(id, c);
    if (c & 0xc0u) {
        m.SetCond(id, c & 0xffffdfc2u);  // mov w9, #-0x203e
        if (c & 0x80u) m.SetHp(id, 0);
        return;
    }
    if (m.Hp(id) == 0) m.SetHp(id, 1);
}

}  // namespace ffd::game::party
