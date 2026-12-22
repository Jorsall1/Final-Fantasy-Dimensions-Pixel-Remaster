// member_ability.cpp -- see member_ability.h. Every function cites its
// libjniproxy.so range and follows the ARM64 code step for step (same
// integer widths, signed / unsigned loads, loop bounds re-read where the
// original re-reads them).
//
// PARITY-FILE: GLUE MEMBER_STATUS byte access
#include "game/member_ability.h"

#include <algorithm>
#include <cstring>

namespace ffd::game::ability {
namespace {

constexpr size_t kMagicRec = 0x58, kJobRec = 0x98, kCmdRec = 0x30, kPasRec = 0x30, kItemRec = 0x60, kMonsterRec = 0x50;
constexpr uint32_t kListCount = 0x17654 - GameState::kListBase, kListCols = 0x17650 - GameState::kListBase,
                   kListItems = 0x1766c - GameState::kListBase, kListIcons = 0x1806c - GameState::kListBase,
                   kListBits = 0x1856c - GameState::kListBase;

// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
uint32_t U32Le(const std::vector<uint8_t> &b, size_t o) {
    return o + 4 <= b.size() ? static_cast<uint32_t>(b[o] | b[o + 1] << 8 | b[o + 2] << 16) | static_cast<uint32_t>(b[o + 3]) << 24
                             : 0;
}

// The loaders' byte cursor (GameClass+0x34448 / +0x34450 in the original):
// out-of-range reads give 0 instead of faulting.
struct Cursor {
    const std::vector<uint8_t> &b;
    size_t pos;
    uint8_t At(size_t o) const { return o < b.size() ? b[o] : 0; }
    uint8_t U8() { return At(pos++); }
    uint16_t Be16() {
        const uint16_t v = static_cast<uint16_t>(At(pos) << 8 | At(pos + 1));
        pos += 2;
        return v;
    }
    uint32_t Be32() {
        const uint32_t v = static_cast<uint32_t>(At(pos)) << 24 | static_cast<uint32_t>(At(pos + 1)) << 16 |
                           static_cast<uint32_t>(At(pos + 2)) << 8 | At(pos + 3);
        pos += 4;
        return v;
    }
    // The section's count: lsl #8, sxth, orr (a signed big-endian s16).
    int Count() {
        const int v = static_cast<int16_t>(static_cast<uint16_t>(At(pos) << 8)) | At(pos + 1);
        pos += 2;
        return v;
    }
    void SkipNames() {
        pos += 1 + At(pos);
        pos += 1 + At(pos);
    }
};

// PARITY: GLUE-ADAPTER a bounds-checked store into the original's memory
void Put8(std::vector<uint8_t> &v, size_t o, uint8_t x) { v[o] = x; }
// PARITY: GLUE-ADAPTER a bounds-checked store into the original's memory
void Put16(std::vector<uint8_t> &v, size_t o, uint16_t x) {
    v[o] = static_cast<uint8_t>(x);
    v[o + 1] = static_cast<uint8_t>(x >> 8);
}
// PARITY: GLUE-ADAPTER a bounds-checked store into the original's memory
void Put32(std::vector<uint8_t> &v, size_t o, uint32_t x) {
    for (int i = 0; i < 4; ++i) v[o + static_cast<size_t>(i)] = static_cast<uint8_t>(x >> (8 * i));
}

// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
uint16_t U16(const uint8_t *p) { return static_cast<uint16_t>(p[0] | p[1] << 8); }
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
uint32_t U32(const uint8_t *p) { return static_cast<uint32_t>(S32(p)); }
// PARITY: GLUE-ADAPTER a bounds-checked store into the original's memory
void W16(uint8_t *p, uint32_t v) {
    p[0] = static_cast<uint8_t>(v);
    p[1] = static_cast<uint8_t>(v >> 8);
}
// PARITY: GLUE-ADAPTER a bounds-checked store into the original's memory
void W32(uint8_t *p, uint32_t v) {
    for (int i = 0; i < 4; ++i) p[i] = static_cast<uint8_t>(v >> (8 * i));
}

// Table record accessors: out-of-range records read as zeros (the original
// would read whatever follows the MALLOC'd array; no reachable path does).
// PARITY: GLUE-ADAPTER an address or a record of the original's memory
const uint8_t *Rec(const std::vector<uint8_t> &tab, size_t stride, int64_t i) {
    static const std::array<uint8_t, 0x98> kZero{};
    if (i < 0 || static_cast<size_t>(i + 1) * stride > tab.size()) return kZero.data();
    return tab.data() + static_cast<size_t>(i) * stride;
}

// PARITY: GLUE-ADAPTER an address or a record of the original's memory
const uint8_t *Magic(const GameState &g, int64_t i) { return Rec(g.t->magic, kMagicRec, i); }
// PARITY: GLUE-ADAPTER an address or a record of the original's memory
const uint8_t *Cmd(const GameState &g, int64_t i) { return Rec(g.t->command, kCmdRec, i); }
// PARITY: GLUE-ADAPTER an address or a record of the original's memory
const uint8_t *Pas(const GameState &g, int64_t i) { return Rec(g.t->passive, kPasRec, i); }
// PARITY: GLUE-ADAPTER an address or a record of the original's memory
const uint8_t *Job(const GameState &g, int64_t i) { return Rec(g.t->jobs, kJobRec, i); }
// PARITY: GLUE-ADAPTER an address or a record of the original's memory
const uint8_t *Item(const GameState &g, int64_t i) { return Rec(g.t->items, kItemRec, i); }

// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
uint8_t Bag8(const std::array<std::array<uint8_t, 0x20>, 3> &a, int32_t bag, int64_t byte) {
    if (bag < 0 || bag > 2 || byte < 0 || byte >= 0x20) return 0;
    return a[static_cast<size_t>(bag)][static_cast<size_t>(byte)];
}
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
uint8_t Bag8(const std::array<std::array<uint8_t, 0x10>, 3> &a, int32_t bag, int64_t byte) {
    if (bag < 0 || bag > 2 || byte < 0 || byte >= 0x10) return 0;
    return a[static_cast<size_t>(bag)][static_cast<size_t>(byte)];
}

// PARITY: GLUE-ADAPTER an address or a record of the original's memory
const MemberImage &RosterOf(const GameState &g, const MemberImage &m) {
    // ldrsb x8, [m, #0x30]; madd x8, x8, #0x4c4, GameClass; + 0x1a180.
    static const MemberImage kZero{};
    const int idx = static_cast<int8_t>(m[0x30]);
    return idx >= 0 && idx < kRosterSize ? g.roster[static_cast<size_t>(idx)] : kZero;
}

// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
int32_t LGet(const GameState &g, uint32_t off) { return S32(g.list.data() + off); }
// PARITY: GLUE-ADAPTER a bounds-checked store into the original's memory
void LSet(GameState &g, uint32_t off, int32_t v) { W32(g.list.data() + off, static_cast<uint32_t>(v)); }

// list[count++] = v (the original's ldrsw / add / str count, str item).
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
void ListAppend(GameState &g, int32_t v) {
    const int32_t n = LGet(g, kListCount);
    LSet(g, kListCount, n + 1);
    if (n >= 0 && n < kMaxItems) W32(g.list.data() + kListItems + 4 * static_cast<uint32_t>(n), static_cast<uint32_t>(v));
}

}  // namespace

// PARITY: VERIFIED GameClass::LoadMonsterData @ 0x3df604..0x3df9d4 (emu_run): a name's length 0xff is an empty record
MonsterRecords LoadMonsterData(const std::vector<uint8_t> &boot) {
    const auto at = [&](size_t p) { return p < boot.size() ? boot[p] : uint8_t{0}; };
    size_t p = static_cast<size_t>(at(0x24)) | static_cast<size_t>(at(0x25)) << 8 | static_cast<size_t>(at(0x26)) << 16 |
               static_cast<size_t>(at(0x27)) << 24;
    constexpr size_t kRec = 0x50;
    MonsterRecords out;
    out.count = static_cast<int16_t>(at(p) << 8 | at(p + 1));
    p += 2;
    out.rec.assign(static_cast<size_t>(std::max(0, out.count)) * kRec, 0);
    for (int32_t i = 0; i < out.count; ++i) {
        uint8_t *r = &out.rec[static_cast<size_t>(i) * kRec];
        const uint8_t len = at(p++);
        if (len == 0xff) continue;
        p += len;
        const auto u8 = [&](size_t to) { r[to] = at(p++); };
        const auto be16 = [&](size_t to) { r[to + 1] = at(p), r[to] = at(p + 1), p += 2; };
        const auto be32 = [&](size_t to) {
            for (size_t k = 0; k < 4; ++k) r[to + 3 - k] = at(p++);
        };
        u8(0x8), u8(0x9);
        be32(0xc), be32(0x10), be32(0x14);  // HP, EXP, gil
        u8(0x18);                           // AP
        for (size_t k = 0; k < 0x12; ++k) u8(0x19 + k);
        be16(0x2c), u8(0x2e), be16(0x30);
        be32(0x34), be32(0x38);
        u8(0x3c);                           // the drop rate (x / 256)
        u8(0x3d), be16(0x40);               // the drops: weight, item
        u8(0x3e), be16(0x42);
        u8(0x3f), be16(0x44);
        be16(0x46), u8(0x48), u8(0x49), be16(0x4a), be16(0x4c);
    }
    return out;
}

// PARITY: VERIFIED GameClass::ReadLevelData @ 0x3ddb18..0x3ddbf4 (emu_leaf; LoadBootData @ 0x3dd1cc: -> GameClass+0x213f8)
std::vector<uint8_t> ReadLevelData(const std::vector<uint8_t> &boot) {
    const size_t from = U32Le(boot, 0x20), to = U32Le(boot, 0x24);
    if (from > to || to > boot.size()) return {};
    return {boot.begin() + static_cast<std::ptrdiff_t>(from), boot.begin() + static_cast<std::ptrdiff_t>(to)};
}
// PARITY: VERIFIED GameClass::GetEnemyData @ 0x3e7938..0x3e7954 (emu_leaf): the record's place
int64_t EnemyOffset(int32_t id) { return static_cast<int64_t>(id) * 0x50; }
// PARITY: VERIFIED GameClass::GetCommandAbilityData @ 0x3e27ac..0x3e27c8 (emu_leaf): the record's place
int64_t CommandAbilityOffset(int32_t id) { return static_cast<int64_t>(id) * 0x30; }
// PARITY: GLUE-ADAPTER the record in the port's table (emu_leaf: equal for every id that has one)
const uint8_t *EnemyRecord(const Tables &t, int32_t id) {
    static const uint8_t kZero[0x50] = {};
    const int64_t o = EnemyOffset(id);
    return o < 0 || static_cast<uint64_t>(o) + sizeof kZero > t.monsters.size() ? kZero : t.monsters.data() + o;
}
// PARITY: GLUE-ADAPTER the record in the port's table (emu_leaf: equal for every id that has one)
const uint8_t *CommandAbilityRecord(const Tables &t, int32_t id) {
    static const uint8_t kZero[0x30] = {};
    const int64_t o = CommandAbilityOffset(id);
    return o < 0 || static_cast<uint64_t>(o) + sizeof kZero > t.command.size() ? kZero : t.command.data() + o;
}

// PARITY: VERIFIED LoadMagicData @ 0x3de088 / LoadJobData @ 0x3de4f8 / LoadCommandAbility @ 0x3de9a0 / LoadPassiveAbility @ 0x3deba4 /
// LoadItemData @ 0x3ddbf4; emu_member tables (byte for byte)
// (Milestone 95: GameClass::LoadFusionData @ 0x3dee1c..0x3def44, the records compared in emu_fusion)
bool Tables::Parse(const std::vector<uint8_t> &b, std::string *error) {
    if (b.size() < 0x40) {
        if (error) *error = "boot_data.dat: too short";
        return false;
    }
    {  // LoadMagicData @ 0x3de088: section [0x08], 54 data bytes after two names.
        Cursor c{b, U32Le(b, 0x08)};
        magic_count = c.Count();
        magic.assign(static_cast<size_t>(std::max(0, magic_count)) * kMagicRec, 0);
        for (int i = 0; i < magic_count; ++i) {
            const size_t r = static_cast<size_t>(i) * kMagicRec;
            c.SkipNames();
            Put8(magic, r + 0x10, c.U8());
            Put8(magic, r + 0x11, c.U8());
            Put32(magic, r + 0x14, c.Be32());
            Put8(magic, r + 0x18, c.U8());
            Put8(magic, r + 0x19, c.U8());
            Put8(magic, r + 0x1a, c.U8());
            Put16(magic, r + 0x1c, c.Be16());
            Put16(magic, r + 0x1e, c.Be16());
            Put8(magic, r + 0x20, c.U8());
            Put8(magic, r + 0x44, c.U8());
            for (size_t k = 0; k < 11; ++k) {  // 0x3de1f4..0x3de26c
                if (k == 7) Put32(magic, r + 0x38, c.Be32());
                else if (k == 10) Put16(magic, r + 0x36, c.Be16());
                else Put16(magic, r + 0x22 + 2 * k, c.U8());
            }
            Put8(magic, r + 0x3c, c.U8());
            Put8(magic, r + 0x3d, c.U8());
            Put8(magic, r + 0x3e, c.U8());
            Put16(magic, r + 0x40, c.Be16());
            Put16(magic, r + 0x42, c.Be16());
            Put16(magic, r + 0x46, c.Be16());
            Put8(magic, r + 0x4e, c.U8());
            Put16(magic, r + 0x48, c.Be16());
            Put8(magic, r + 0x4f, c.U8());
            Put16(magic, r + 0x4a, c.Be16());
            Put8(magic, r + 0x50, c.U8());
            Put16(magic, r + 0x4c, c.U8());
            Put8(magic, r + 0x51, c.U8());
            Put8(magic, r + 0x52, c.U8());
            Put8(magic, r + 0x53, c.U8());
            Put8(magic, r + 0x54, c.U8());
            Put8(magic, r + 0x55, c.U8());
            Put16(magic, r + 0x56, c.Be16());
        }
    }
    {  // LoadItemData @ 0x3ddbf4: section [0x14]; ids >= 0x280 are skipped.
        Cursor c{b, U32Le(b, 0x14)};
        const int n = c.Count();
        items.assign(static_cast<size_t>(kMaxItems) * kItemRec, 0);
        constexpr size_t kItemFixed = 0x36;
        for (int i = 0; i < n && i < kMaxItems; ++i) {
            const size_t r = static_cast<size_t>(i) * kItemRec;
            c.SkipNames();
            const size_t d = c.pos;
            // 0x3ddcd4..0x3ddfc4: x25 = record + 0x38; every field as the
            // loader stores it (BE16 = rev / lsr #16; u8 widened to u16 by
            // ldrb / strh, s8 by ldrsb / strh).
            const auto be16 = [&](size_t k) { return static_cast<uint16_t>(c.At(d + k) << 8 | c.At(d + k + 1)); };
            const auto u8w = [&](size_t k) { return static_cast<uint16_t>(c.At(d + k)); };
            const auto s8w = [&](size_t k) { return static_cast<uint16_t>(static_cast<int16_t>(static_cast<int8_t>(c.At(d + k)))); };
            Put8(items, r + 0x10, c.At(d));
            Put32(items, r + 0x14, static_cast<uint32_t>(c.At(d + 1)) << 24 | static_cast<uint32_t>(c.At(d + 2)) << 16 |
                                       static_cast<uint32_t>(c.At(d + 3)) << 8 | c.At(d + 4));
            Put8(items, r + 0x18, c.At(d + 5));
            Put8(items, r + 0x19, c.At(d + 6));
            Put16(items, r + 0x1a, be16(7));
            Put16(items, r + 0x1c, be16(9));
            Put8(items, r + 0x1e, c.At(d + 11));
            Put8(items, r + 0x1f, c.At(d + 12));
            Put16(items, r + 0x20, be16(13));
            Put16(items, r + 0x22, be16(15));
            Put16(items, r + 0x24, be16(17));
            // +0x26 equipment flags (data bytes 19..20; bit 5 long range for
            // IsAtkRangeBack, bit 1 two-handed grip, bit 2 dual wield).
            Put16(items, r + 0x26, be16(19));
            Put8(items, r + 0x28, c.At(d + 21));  // sturb w10 twice: +0x28 and +0x29
            Put8(items, r + 0x29, c.At(d + 21));
            Put8(items, r + 0x2a, c.At(d + 22));
            Put8(items, r + 0x2b, c.At(d + 23));
            Put8(items, r + 0x2c, c.At(d + 24));
            Put16(items, r + 0x2e, be16(25));
            Put8(items, r + 0x30, c.At(d + 27));
            Put8(items, r + 0x31, c.At(d + 28));
            // 0x3dde4c..0x3dde68: ldrh / lsl #16 / rev, bfi byte 31 at bit 16.
            Put32(items, r + 0x34, static_cast<uint32_t>(c.At(d + 30)) | static_cast<uint32_t>(c.At(d + 29)) << 8 |
                                       static_cast<uint32_t>(c.At(d + 31)) << 16);
            for (size_t k = 0; k < 4; ++k) Put16(items, r + 0x38 + 2 * k, u8w(32 + k));
            for (size_t k = 0; k < 5; ++k) Put16(items, r + 0x40 + 2 * k, s8w(36 + k));  // STR..MND bonuses
            for (size_t k = 0; k < 7; ++k) Put16(items, r + 0x4a + 2 * k, u8w(41 + k));  // +0x4e sheet, +0x50 palette
            Put16(items, r + 0x58, be16(48));  // the hit effect + 1 (low byte)
            Put16(items, r + 0x5a, s8w(50));
            Put32(items, r + 0x5c, static_cast<uint32_t>(c.At(d + 52)) | static_cast<uint32_t>(c.At(d + 51)) << 8 |
                                       static_cast<uint32_t>(c.At(d + 53)) << 16);
            c.pos = d + kItemFixed;
        }
        // 0x3ddfe8..0x3de06c: the ids past the table's count are unused records (kind 0x19). (The shipped table fills all
        // 0x280.)
        for (int i = std::max(0, n); i < kMaxItems; ++i) Put8(items, static_cast<size_t>(i) * kItemRec + 0x10, 0x19);
    }
    {  // LoadJobData @ 0x3de4f8: section [0x18], 126 data bytes.
        Cursor c{b, U32Le(b, 0x18)};
        job_count = c.Count();
        jobs.assign(static_cast<size_t>(std::max(0, job_count)) * kJobRec, 0);
        for (int i = 0; i < job_count; ++i) {
            const size_t r = static_cast<size_t>(i) * kJobRec;
            c.SkipNames();
            Put8(jobs, r + 0x10, c.U8());
            Put8(jobs, r + 0x11, c.U8());
            Put8(jobs, r + 0x14, c.U8());
            Put8(jobs, r + 0x12, c.U8());
            Put8(jobs, r + 0x15, c.U8());
            Put32(jobs, r + 0x18, c.Be32());
            for (size_t k = 0; k < 7; ++k) Put8(jobs, r + 0x1d + k, c.U8());
            Put8(jobs, r + 0x1c, c.U8());
            Put8(jobs, r + 0x24, c.U8());
            for (size_t k = 0; k < 6; ++k) Put8(jobs, r + 0x25 + k, c.U8());  // command abilities
            for (size_t k = 0; k < 20; ++k) {
                Put16(jobs, r + 0x2c + 2 * k, c.Be16());
                Put8(jobs, r + 0x54 + k, c.U8());
                Put16(jobs, r + 0x68 + 2 * k, c.Be16());
            }
            Put8(jobs, r + 0x90, c.U8());
            Put8(jobs, r + 0x91, c.U8());
        }
    }
    {  // LoadCommandAbility @ 0x3de9a0: section [0x10], 25 data bytes.
        Cursor c{b, U32Le(b, 0x10)};
        command_count = c.Count();
        command.assign(static_cast<size_t>(std::max(0, command_count)) * kCmdRec, 0);
        for (int i = 0; i < command_count; ++i) {
            const size_t r = static_cast<size_t>(i) * kCmdRec;
            c.SkipNames();
            Put16(command, r + 0x10, c.Be16());
            Put8(command, r + 0x12, c.U8());
            Put16(command, r + 0x14, c.Be16());
            Put8(command, r + 0x16, c.U8());
            Put16(command, r + 0x18, c.Be16());
            Put16(command, r + 0x1a, c.Be16());
            Put8(command, r + 0x1c, c.U8());
            Put16(command, r + 0x1e, c.Be16());
            Put32(command, r + 0x20, c.Be32());
            Put16(command, r + 0x24, c.Be16());
            Put8(command, r + 0x26, c.U8());
            Put16(command, r + 0x28, c.Be16());
            Put8(command, r + 0x2a, c.U8());
            Put8(command, r + 0x2b, c.U8());
            Put8(command, r + 0x2c, c.U8());
        }
    }
    {  // LoadPassiveAbility @ 0x3deba4: section [0x0c], 24 data bytes.
        Cursor c{b, U32Le(b, 0x0c)};
        passive_count = c.Count();
        passive.assign(static_cast<size_t>(std::max(0, passive_count)) * kPasRec, 0);
        for (int i = 0; i < passive_count; ++i) {
            const size_t r = static_cast<size_t>(i) * kPasRec;
            c.SkipNames();
            for (size_t k = 0; k < 7; ++k) Put8(passive, r + 0x10 + k, c.U8());
            Put16(passive, r + 0x18, c.Be16());
            Put32(passive, r + 0x1c, c.Be32());
            Put16(passive, r + 0x20, c.Be16());
            Put16(passive, r + 0x22, c.Be16());
            Put8(passive, r + 0x24, c.U8());
            Put8(passive, r + 0x25, c.U8());
            Put8(passive, r + 0x27, c.U8());
            Put8(passive, r + 0x26, c.U8());
            Put8(passive, r + 0x28, c.U8());
            Put8(passive, r + 0x29, c.U8());
            Put8(passive, r + 0x2a, c.U8());
        }
    }
    {
        MonsterRecords m = LoadMonsterData(b);
        monster_count = m.count;
        monsters = std::move(m.rec);
    }
    if (std::vector<uint8_t> l = ReadLevelData(b); !l.empty()) levels = std::move(l);
    {  // GameClass::LoadFusionData @ 0x3dee1c..0x3def28: section [0x1c], a signed big-endian count, then 9-byte
       // records -> 12 bytes (_MALLOC zeroes +3): BE16 +0, u8 +2, u8 -> u16 +4, BE16 +6, u8 -> u16 +8, BE16 +0xa.
        Cursor c{b, U32Le(b, 0x1c)};
        fusion_count = c.Count();
        fusion.assign(static_cast<size_t>(std::max(0, fusion_count)) * 12, 0);
        for (int i = 0; i < fusion_count; ++i) {
            const size_t r = static_cast<size_t>(i) * 12;
            Put16(fusion, r + 0x0, c.Be16());
            Put8(fusion, r + 0x2, c.U8());
            Put16(fusion, r + 0x4, c.U8());
            Put16(fusion, r + 0x6, c.Be16());
            Put16(fusion, r + 0x8, c.U8());
            Put16(fusion, r + 0xa, c.Be16());
        }
    }
    {  // LoadBootData @ 0x3dd2e0..0x3dd300: memcpy(section [0x28]..[0x2c]) -> GameClass+0x4de68.
        const size_t lb = U32Le(b, 0x28), le = U32Le(b, 0x2c);
        if (lb <= le && le <= b.size()) magic_link.assign(b.begin() + static_cast<std::ptrdiff_t>(lb), b.begin() + static_cast<std::ptrdiff_t>(le));
    }
    if (magic_count <= 0 || job_count <= 0 || command_count <= 0 || passive_count <= 0) {
        if (error) *error = "boot_data.dat: empty ability tables";
        return false;
    }
    return true;
}

// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
int32_t GameState::ListCount() const { return S32(list.data() + kListCount); }
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
int32_t GameState::ListItem(int i) const {
    return i >= 0 && i < kMaxItems ? S32(list.data() + kListItems + 4 * static_cast<uint32_t>(i)) : 0;
}

// GameClass::IsMagicLearn(MEMBER_STATUS &, int) @ 0x3e3ed8..0x3e4004.
// PARITY: VERIFIED GameClass::IsMagicLearn @ 0x3e3ed8; emu_member
bool IsMagicLearn(const GameState &g, const MemberImage &m, int j) {
    if (j > 0xff) return false;
    const int idx = (j < 0 ? j + 7 : j) >> 3;  // csel / sbfx: j / 8 toward zero
    const uint8_t bit = static_cast<uint8_t>(1u << (j & 7));
    if (Bag8(g.party_magic, g.bag, idx) & bit) return true;  // GameClass+0x21494 + bag * 32
    if (idx >= 0 && idx < 0x20 && (m[0x5c + static_cast<size_t>(idx)] & bit)) return true;
    // smaddl: magic[j]+0x10 (school) - 1 must be 0..12.
    if (static_cast<uint32_t>(Magic(g, j)[0x10] - 1) > 0xc) return false;
    const std::vector<uint8_t> &l = g.t->magic_link;  // GameClass+0x4de68
    auto at = [&](size_t o) -> uint8_t { return o < l.size() ? l[o] : 0; };
    int n = static_cast<int8_t>(at(0)) << 8 | at(1);
    if (n < 1) return false;
    for (size_t e = 5; n > 0; e += 4, --n) {
        const int a = static_cast<int8_t>(at(e - 3)) << 8 | at(e - 2);
        if (a != j) continue;
        const int implied = static_cast<int8_t>(at(e - 1)) << 8 | at(e);
        if (IsMagicLearn(g, m, implied)) return true;
    }
    return false;
}

// GameClass::InitMemberAbilitySlot(MEMBER_STATUS &, bool) @ 0x3e3bc8..0x3e3dc8.
// PARITY: VERIFIED GameClass::InitMemberAbilitySlot @ 0x3e3bc8; emu_member
void InitMemberAbilitySlot(const GameState &g, MemberImage &m, bool reset_set) {
    const uint8_t *job = Job(g, m[0x34]);  // [GameClass+0x4ddd0] + job * 0x98
    std::memset(&m[0x2f4], 0, 8);          // str xzr, [m, #0x2f4]
    std::memset(&m[0x2fa], 0, 8);          // stur xzr, [m, #0x2fa]
    if (reset_set) {
        std::memset(&m[0x30c], 0, 4);
        std::memset(&m[0x304], 0, 8);
    }
    // Up to six job commands (+0x25..+0x2a), appended at the s16 count
    // +0x2f4 (0x3e3c08..0x3e3ccc: w8 tracks the stored count).
    int32_t w8 = 0;
    for (size_t k = 0x25; k <= 0x2a; ++k) {
        const uint8_t c = job[k];
        if (!c) continue;
        W16(&m[0x2f6 + 2 * static_cast<size_t>(static_cast<int16_t>(w8))], c);
        w8 = static_cast<int32_t>(U16(&m[0x2f4]) + 1u);
        W16(&m[0x2f4], static_cast<uint32_t>(w8));
    }
    // 0x3e3cd0: passive table entries the member or the party has learned
    // (bit k of GameClass+0x214f4 + bag * 16, or of +0x9c) with +0x24 bit 2
    // upgrade a job command of the same family (+0x14) to a higher level (+0x15).
    const int32_t count = g.t->passive_count;  // GameClass+0x34408
    const int64_t n = static_cast<int16_t>(w8);
    for (int64_t k = 0; k < count; ++k) {
        if (k > 0x7f) continue;
        const uint8_t bit = static_cast<uint8_t>(1u << (k & 7));
        if (!(Bag8(g.party_ability, g.bag, k >> 3) & bit) && !(m[0x9c + static_cast<size_t>(k >> 3)] & bit)) continue;
        const uint8_t *p = Pas(g, k);
        if (!(p[0x24] & 4)) continue;
        if (n < 1) continue;
        for (int64_t i = 0; i < n; ++i) {
            uint8_t *slot = &m[0x2f6 + 2 * static_cast<size_t>(i)];
            const uint8_t *q = Pas(g, S16(slot));
            if (p[0x14] != q[0x14]) continue;
            if (p[0x15] <= q[0x15]) continue;
            W16(slot, static_cast<uint32_t>(k));
        }
    }
}

// GameClass::AddPassiveAbility(MEMBER_STATUS &, int) @ 0x3e6270..0x3e6648.
// PARITY: VERIFIED GameClass::AddPassiveAbility @ 0x3e6270; emu_member
void AddPassiveAbility(GameState &g, MemberImage &m, int k) {
    if (k < 1) return;
    const uint8_t *p = Pas(g, static_cast<uint32_t>(k));  // umaddl: unsigned index
    const uint32_t cnt16 = U16(&m[0x310]);
    const int64_t n = static_cast<int16_t>(cnt16);
    const uint8_t grp = p[0x16];
    bool listed = false;
    if (grp != 0 && n >= 1) {
        // 0x3e62cc: x16 = the u16 count (zero-extended) drives the loop.
        bool replaced = false, same_group = false;
        for (uint32_t i = 0; i < cnt16; ++i) {
            uint8_t *slot = &m[0x312 + 2 * static_cast<size_t>(i)];
            const int32_t e = S16(slot);
            if (e == k) return;
            const uint8_t *q = Pas(g, e);
            if (grp == q[0x16]) {  // 0x3e6350: same group -> higher +0x18 wins
                if (S16(p + 0x18) > S16(q + 0x18)) W16(slot, static_cast<uint32_t>(k));
                same_group = true;
                break;
            }
            if (p[0x14] == q[0x14] && p[0x15] > q[0x15]) {
                replaced = true;
                W16(slot, static_cast<uint32_t>(k));
            }
        }
        listed = same_group || replaced;
    }
    if (!listed) {
        // 0x3e6378 (0x3e6384 directly when grp != 0 and n < 1).
        if (!(grp != 0 && n < 1) && static_cast<int16_t>(cnt16) > 0x7f) return;
        W16(&m[0x312 + 2 * static_cast<size_t>(n)], static_cast<uint32_t>(k));
        W16(&m[0x310], U16(&m[0x310]) + 1u);
    }
    // 0x3e6398: flag words.
    W32(&m[0x128], U32(&m[0x128]) | U32(p + 0x1c));
    W32(&m[0x124], U32(&m[0x124]) | static_cast<uint32_t>(static_cast<int32_t>(S16(p + 0x20))));
    W32(&m[0x12c], U32(&m[0x12c]) | static_cast<uint32_t>(static_cast<int32_t>(S16(p + 0x22))));
    W32(&m[0x130], U32(&m[0x130]) | p[0x24]);
    // Stat terms: +0x138 + 4 * kind (kind & 0xfe) == 0x1a -> MATH_MAX, else add.
    for (size_t pair = 0; pair < 2; ++pair) {
        const uint8_t kind = p[0x25 + pair], val = p[0x27 + pair];
        if (!kind) continue;
        uint8_t *t = &m[0x138 + 4 * static_cast<size_t>(kind)];
        if ((kind & 0xfe) == 0x1a) W32(t, static_cast<uint32_t>(std::max(S32(t), static_cast<int32_t>(val))));
        else W32(t, static_cast<uint32_t>(S32(t) + val));
    }
    if (grp == 0) return;
    // 0x3e64a0: school level masks from the command record of the group.
    const uint8_t *cg = Cmd(g, grp);
    const uint32_t mask = U32(cg + 0x20);
    for (uint32_t bit = 0; bit < 20; ++bit)
        if ((mask >> bit) & 1) W16(&m[0x28c + 2 * bit], U16(&m[0x28c + 2 * bit]) | U16(p + 0x18));
    if (g.t->passive_count < 4) return;
    for (int64_t j = 3; j < g.t->passive_count; ++j) {  // count re-read each pass (0x3e6538)
        if (j > 0x7f) continue;
        const uint8_t bit = static_cast<uint8_t>(1u << (j & 7));
        bool learned = (Bag8(g.party_ability, g.bag, j >> 3) & bit) != 0;
        if (!learned) learned = (RosterOf(g, m)[0x9c + static_cast<size_t>(j >> 3)] & bit) != 0;
        if (!learned || j == k) continue;
        const uint8_t *q = Pas(g, j);
        if (q[0x24] & 4) continue;
        if (grp != q[0x16]) continue;
        if (p[0x10] != q[0x10]) continue;
        // 0x3e65dc..0x3e6600: a 0x30-byte copy of command record grp onto
        // itself (x2 and x14 are both [GameClass+0x343e8] + grp * 0x30): no
        // effect. Then the same school mask ORs in this passive's level.
        for (uint32_t b = 0; b < 20; ++b)
            if ((mask >> b) & 1) W16(&m[0x28c + 2 * b], U16(&m[0x28c + 2 * b]) | U16(q + 0x18));
    }
}

// GameClass::SetMemberPassiveAbility(MEMBER_STATUS &) @ 0x3e5fdc..0x3e626c.
// PARITY: VERIFIED GameClass::SetMemberPassiveAbility @ 0x3e5fdc; emu_member
void SetMemberPassiveAbility(GameState &g, MemberImage &m) {
    W16(&m[0x410], 0);
    std::memset(&m[0x28c], 0, 0x28);
    std::memset(&m[0x310], 0, 0x100);
    AddPassiveAbility(g, m, 1);
    for (int64_t i = 0; i < S16(&m[0x2f4]); ++i) AddPassiveAbility(g, m, S16(&m[0x2f6 + 2 * static_cast<size_t>(i)]));
    for (int64_t i = 0; i < S16(&m[0x302]); ++i) AddPassiveAbility(g, m, S16(&m[0x304 + 2 * static_cast<size_t>(i)]));
    for (size_t slot = 0x4e; slot <= 0x56; slot += 2) {  // equipment: item +0x19
        const int64_t id = S16(&m[slot]);
        if (id != 0) AddPassiveAbility(g, m, Item(g, id)[0x19]);
    }
    // 0x3e617c: passives with +0x24 bit 0 and a group come with any learned
    // spell whose school (+0x10) is in the group's command mask.
    for (int64_t k = 0; k < g.t->passive_count; ++k) {
        const uint8_t *p = Pas(g, k);
        if (!(p[0x24] & 1)) continue;
        const uint8_t grp = p[0x16];
        if (!grp) continue;
        const int32_t mc = g.t->magic_count;
        if (mc < 1) continue;
        const uint32_t mask = U32(Cmd(g, grp) + 0x20);
        for (int32_t j = 0; j < mc; ++j) {
            if (!IsMagicLearn(g, RosterOf(g, m), j)) continue;
            if (!((mask >> (Magic(g, j)[0x10] & 31)) & 1)) continue;
            AddPassiveAbility(g, m, static_cast<int>(k));
            break;
        }
    }
}

// GameClass::SetMemberMgcLearnParam(MEMBER_STATUS &) @ 0x3e4b88..0x3e4ca4.
// PARITY: VERIFIED GameClass::SetMemberMgcLearnParam @ 0x3e4b88; emu_member
void SetMemberMgcLearnParam(const GameState &g, MemberImage &m) {
    std::memset(&m[0x2b4], 0, 0x40);  // +0x2b4..+0x2f3 (stp q0 x2 at +0x2b4, +0x2d4)
    std::memset(&m[0x264], 0, 0x28);
    for (int32_t j = 0; j < g.t->magic_count; ++j) {  // count re-read per learned spell
        if (!IsMagicLearn(g, RosterOf(g, m), j)) continue;
        const uint8_t *r = Magic(g, j);
        if (r[0x11] != 0) {
            const int32_t lvmask = S16(&m[0x28c + 2 * static_cast<size_t>(r[0x10])]);
            if (!((static_cast<uint32_t>(lvmask) >> ((r[0x11] - 1) & 31)) & 1)) continue;
        }
        m[0x2b4 + static_cast<size_t>(j >> 3)] |= static_cast<uint8_t>(1u << (j & 7));
        uint8_t *c = &m[0x264 + 2 * static_cast<size_t>(r[0x10])];
        W16(c, U16(c) + 1u);
    }
}

// GameClass::AddMemberSlotAbility(MEMBER_STATUS &, int) @ 0x3e5e34..0x3e5fd8.
// PARITY: VERIFIED GameClass::AddMemberSlotAbility @ 0x3e5e34; emu_member
bool AddMemberSlotAbility(const GameState &g, MemberImage &m, int k) {
    // Slot j of the s16 array at +0x304 (j is a 32-bit signed index in the
    // original; slots outside the image are not touched).
    auto slot = [&m](int64_t j) -> uint8_t * {
        const int64_t o = 0x304 + 2 * j;
        return o >= 0 && o + 2 <= static_cast<int64_t>(kMemberSize) ? &m[static_cast<size_t>(o)] : nullptr;
    };
    auto get = [&](int64_t j) -> int32_t { const uint8_t *p = slot(j); return p ? S16(p) : 0; };
    auto put = [&](int64_t j, uint32_t v) { if (uint8_t *p = slot(j)) W16(p, v); };
    const int32_t count = S16(&m[0x302]);
    if (count < 1) return false;
    const uint32_t count16 = static_cast<uint32_t>(count) & 0xffff;
    const uint8_t cost_s = Pas(g, k)[0x10];  // smaddl: signed k
    bool w8 = true;
    for (int64_t i = 0; i != count;) {
        if ((get(i) & 0xffff) == 0 && i + cost_s <= count) {
            if (k < 1) return w8;
            const uint32_t cost = Pas(g, static_cast<uint32_t>(k))[0x10];  // umaddl
            if (static_cast<int64_t>(cost) + i > count) return w8;
            if (cost == 0) {
                put(i, static_cast<uint32_t>(k));
                return w8;
            }
            // 0x3e5ecc: free the slots the new ability covers; a -n marker
            // frees its head n slots back and the head's later markers.
            for (uint32_t t = 0; t < cost; ++t) {
                int32_t v = get(i + t);
                if (v == 0) continue;
                v &= v >> 15;
                int32_t j = static_cast<int32_t>(static_cast<uint32_t>(i) + t + static_cast<uint32_t>(v));
                put(j, 0);
                for (++j; j < S16(&m[0x302]) && get(j) < 0; ++j) put(j, 0);
            }
            put(i, static_cast<uint32_t>(k));
            for (uint32_t t = 1; t < cost; ++t) put(i + t, static_cast<uint32_t>(-static_cast<int32_t>(t)));
            return w8;
        }
        ++i;
        w8 = static_cast<uint64_t>(i) < count16;
    }
    return w8;
}

// GameClass::SetJobStatus @ 0x3e1028..0x3e10d4 (set-slot count).
// PARITY: VERIFIED GameClass::SetJobStatus @ 0x3e1028..0x3e10d4; emu_member
void SetJobSlotCount(const GameState &g, MemberImage &m) {
    const uint8_t job = m[0x34];
    const uint8_t *j = Job(g, job);
    const int32_t levels = (j[0x91] & 1) ? static_cast<int8_t>(m[0xc4 + static_cast<size_t>(job)]) : 0;
    uint32_t n = j[0x24];
    W16(&m[0x302], n);
    if (job == 1 && static_cast<int8_t>(m[0xc5]) >= 0x14) {
        n += 2;
        W16(&m[0x302], n);
    }
    for (int32_t l = 0; l < levels; ++l) {
        if (j[0x54 + static_cast<size_t>(l)] != 3) continue;
        if (U16(j + 0x68 + 2 * static_cast<size_t>(l)) != 1 || static_cast<int16_t>(n) > 5) continue;
        ++n;
        W16(&m[0x302], n);
    }
}

// GameClass::SetMemberEquipStatus @ 0x3e4060..0x3e40bc.
// PARITY: VERIFIED GameClass::SetMemberEquipStatus @ 0x3e4060..0x3e40bc; emu_member
void EquipStatusPassives(GameState &g, MemberImage &m) {
    W32(&m[0x124], 0);
    W32(&m[0x130], 0);
    W32(&m[0x12c], 0);
    std::memset(&m[0x138], 0, 0x80);
    W32(&m[0x128], U32(Job(g, m[0x34]) + 0x18));
    SetMemberPassiveAbility(g, m);
    SetMemberCommandAbility(g, m);  // inlined copy @ 0x3e40c0..0x3e418c
}

// GameClass::SetMemberCommandAbility(MEMBER_STATUS &) @ 0x3e664c..0x3e6714
// (also inlined in SetMemberEquipStatus @ 0x3e40c0..0x3e418c): the battle
// command list +0x412 (s16 count) / +0x414 (s16 ids) is cleared (0x82 bytes),
// filled with the command group (+0x16) of every passive ability in +0x310 /
// +0x312 that has one, then 2 (Item), 3 (Defend), 4 (Change) are appended.
// PARITY: VERIFIED GameClass::SetMemberCommandAbility @ 0x3e664c; emu_member
void SetMemberCommandAbility(const GameState &g, MemberImage &m) {
    std::memset(&m[0x412], 0, 0x82);
    int32_t n = S16(&m[0x310]);
    uint32_t count = 0;  // w8
    if (n >= 1) {
        for (int64_t i = 0; i < n; ++i) {
            const uint8_t grp = Pas(g, S16(&m[0x312 + 2 * static_cast<size_t>(i)]))[0x16];
            if (!grp) continue;
            const int64_t at = 0x414 + 2 * static_cast<int64_t>(static_cast<int16_t>(count));
            if (at >= 0 && at + 2 <= static_cast<int64_t>(kMemberSize)) W16(&m[static_cast<size_t>(at)], grp);
            count = static_cast<uint32_t>(U16(&m[0x412])) + 1;
            W16(&m[0x412], count);
            n = static_cast<int16_t>(U16(&m[0x310]));  // ldrh w12; compared sxth
        }
    }
    const auto append = [&](int64_t idx, uint16_t v) {
        const int64_t at = 0x414 + 2 * idx;
        if (at >= 0 && at + 2 <= static_cast<int64_t>(kMemberSize)) W16(&m[static_cast<size_t>(at)], v);
    };
    W16(&m[0x412], count + 1);
    append(static_cast<int16_t>(count), 2);
    int64_t k = S16(&m[0x412]);
    W16(&m[0x412], static_cast<uint32_t>(k + 1));
    append(k, 3);
    k = S16(&m[0x412]);
    W16(&m[0x412], static_cast<uint32_t>(k + 1));
    append(k, 4);
}

// GameClass::CreateMemberSelectAbilityList(MEMBER_STATUS &, bool) @ 0x3e4ca8..0x3e4e3c.
// PARITY: VERIFIED GameClass::CreateMemberSelectAbilityList @ 0x3e4ca8; emu_btlcmd
int CreateMemberSelectAbilityList(GameState &g, const MemberImage &m, bool all) {
    g.select_list.fill(0);
    const int32_t n = g.t->passive_count;
    if (n < 4) return 0;
    const MemberImage &learner = RosterOf(g, m);
    uint8_t *sel = g.select_list.data();
    int32_t count = 0;  // w0
    for (int64_t i = 3; i < g.t->passive_count; ++i) {
        if (static_cast<uint64_t>(i) > 0x7f) continue;
        const int64_t byte = i >> 3;
        const uint8_t bit = static_cast<uint8_t>(1u << (i & 7));
        if (!(Bag8(g.party_ability, g.bag, byte) & bit) && !(learner[0x9c + static_cast<size_t>(byte)] & bit)) continue;
        const uint8_t *rec = Pas(g, i);
        if (rec[0x24] & 0xc) continue;
        const uint8_t grp = rec[0x14];
        if (grp && count >= 1) {
            bool done = false;
            for (int32_t j = 0; j < count; ++j) {
                uint8_t *slot = sel + 4 + 4 * static_cast<size_t>(j);
                const uint32_t v = U32(slot);
                if (static_cast<uint64_t>(i) == v) {
                    W32(slot, static_cast<uint32_t>(i));
                    done = true;
                    break;
                }
                const uint8_t *other = Pas(g, static_cast<int32_t>(v));
                if (grp != other[0x14] || rec[0x15] <= other[0x15]) continue;
                W32(slot, static_cast<uint32_t>(i));
                done = true;
                break;
            }
            if (done) continue;
        }
        if (all && rec[0x16] == 0) continue;
        if (count >= 0 && count < 0x80) W32(sel + 4 + 4 * static_cast<size_t>(count), static_cast<uint32_t>(i));
        count = S32(sel) + 1;
        W32(sel, static_cast<uint32_t>(count));
    }
    return count;
}

// GameClass::IsMemberAddApEnable(MEMBER_STATUS &) @ 0x3e6a28..0x3e6a88.
// PARITY: VERIFIED GameClass::IsMemberAddApEnable @ 0x3e6a28; emu_btlcmd (reward step)
bool IsMemberAddApEnable(const GameState &g, const MemberImage &m) {
    const uint8_t job = m[0x34];
    const uint8_t *j = Job(g, job);
    if (!(j[0x91] & 1)) return false;
    const int64_t lv = static_cast<int8_t>(m[0xc4 + job]);
    if (lv > 0x13) return false;
    if (lv >= static_cast<int8_t>(m[0xd8 + job])) return false;
    if (lv < -0x16) return false;  // outside the 0x98-byte record: never in game data
    return S16(j + 0x2c + 2 * lv) > 0;
}

// GameClass::AddMoney(int) @ 0x3e3334..0x3e338c: the current bag's gil,
// MATH_MIN(MATH_MAX(gil + v, 0), 99999999).
// PARITY: VERIFIED GameClass::AddMoney @ 0x3e3334; emu_btlcmd (reward step)
void AddMoney(GameState &g, int32_t v) {
    if (g.bag < 0 || g.bag > 2) return;
    int32_t &gil = g.money[static_cast<size_t>(g.bag)];
    const int32_t sum = static_cast<int32_t>(static_cast<uint32_t>(gil) + static_cast<uint32_t>(v));
    gil = std::min(std::max(sum, 0), 99999999);
}

// GameClass::MakeListToCommand(MEMBER_STATUS &, int, bool, bool) @ 0x3e24a8..0x3e27a8.
// PARITY: VERIFIED GameClass::MakeListToCommand @ 0x3e24a8; emu_member
int MakeListToCommand(GameState &g, const MemberImage &m, int command, bool all_learned, bool all_usable) {
    LSet(g, kListCount, 0);
    if (command == 0) return 0;
    const uint8_t *c = Cmd(g, command);
    const uint32_t flags = U16(c + 0x1e);
    const uint8_t extra = c[0x2c];
    const int32_t cols = (flags & 4) ? 3 : 2;
    const bool every = all_usable || !(flags & 0x2000);
    int32_t padded = 0;  // w26
    for (uint32_t bit = 0; bit < 20; ++bit) {
        if (!((U32(c + 0x20) >> bit) & 1)) continue;
        if (bit == 0) {
            // 0x3e26a8: the bag's items, by bag slot.
            for (int slot = 0; slot < kMaxItems; ++slot) {
                const int32_t id = g.item_order[static_cast<size_t>(slot)];
                if (id == 0) continue;
                if (id < 0 || id >= kMaxItems || g.item_count[static_cast<size_t>(id)] < 1) continue;
                const uint8_t *it = Item(g, id);
                const uint32_t f = U16(it + 0x20);
                uint32_t ok = 0;
                if ((flags & 0x100) && (f & 4)) ok = static_cast<uint32_t>(it[0x10]) - 0x18 < 0xffffffe9u;
                if (flags & 0x400) ok |= (f & 0x40) >> 6;
                if (flags & 0x800) ok |= (f & 0x80) >> 7;
                if (flags & 0x1000) ok |= (f & 0x100) >> 8;
                if (ok & 1) ListAppend(g, id);
            }
            continue;  // 0x3e2564: count stays as appended
        }
        const MemberImage &learner = RosterOf(g, m);
        for (int64_t j = 0; j < g.t->magic_count; ++j) {
            if (Magic(g, j)[0x10] != bit) continue;
            if (IsMagicLearn(g, learner, static_cast<int>(j)) || all_learned) {
                if (!every && !((m[0x2b4 + static_cast<size_t>(j >> 3)] >> (j & 7)) & 1)) continue;
                ListAppend(g, static_cast<int32_t>(j));
                padded = std::max(padded, LGet(g, kListCount));
            } else if (!(extra & 8)) {
                ListAppend(g, 0);  // an unlearned slot (w26 not raised)
            }
        }
        // 0x3e266c: pad to a whole row of `cols`, count = padded.
        while (padded % cols != 0) {
            if (padded >= 0 && padded < kMaxItems) W32(g.list.data() + kListItems + 4 * static_cast<uint32_t>(padded), 0);
            ++padded;
        }
        LSet(g, kListCount, padded);
    }
    return LGet(g, kListCount);
}

// GameClass::MakeList_Mgc(MEMBER_STATUS &, int, bool) @ 0x3e2820..0x3e2ac4.
// PARITY: VERIFIED GameClass::MakeList_Mgc @ 0x3e2820; emu_member
int MakeList_Mgc(GameState &g, const MemberImage &m, int command, bool /*unused: 0x3e28bc passes w3 = 0*/) {
    LSet(g, kListCols, 2);
    LSet(g, 0x1765c - GameState::kListBase, 0);
    LSet(g, 0x17660 - GameState::kListBase, 0);
    LSet(g, 0x17664 - GameState::kListBase, -1);
    LSet(g, kListCount, 0);
    LSet(g, 0x17658 - GameState::kListBase, 0);
    std::memset(g.list.data() + kListBits, 0, 0x50);
    std::memset(g.list.data() + (0x17668 - GameState::kListBase), 0, 0xa04);
    const int n = MakeListToCommand(g, m, command, false, true);
    LSet(g, kListCount, n);
    if (n < 1) return n;
    const uint8_t *c = Cmd(g, command);
    const uint32_t f = U32(c + 0x20);
    uint32_t icon = 0;
    if (f & 2) icon = 0x6a;
    else if (f & 4) icon = 0x6c;
    else if (f & 8) icon = 0x6e;
    else if (f & 1) return n;
    LSet(g, kListCols, (U16(c + 0x1e) & 4) ? 3 : 2);
    for (int i = 0; i < n; ++i) {
        const int32_t id = g.ListItem(i);
        if (i < kMaxItems) W16(g.list.data() + kListIcons + 2 * static_cast<uint32_t>(i), icon);
        const int idx = (id < 0 ? id + 7 : id) >> 3;
        if (idx < 0 || idx >= 0x20 || !((m[0x2b4 + static_cast<size_t>(idx)] >> (id & 7)) & 1)) continue;
        const uint8_t *r = Magic(g, id);
        if (!(r[0x20] & 1)) continue;
        if (S32(&m[0x11c]) < r[0x19]) continue;  // MP
        const uint32_t cond = U32(&m[0x120]);
        if (cond & 0xc8) continue;
        if (cond & 0x20) {
            if (r[0x3e] != 1 || !(U16(r + 0x40) & 0x20)) continue;
        }
        if (U16(r + 0x34) == 7 && (g.menu_mode != 3 || !g.teleport_enabled)) continue;
        uint8_t *w = g.list.data() + kListBits + static_cast<uint32_t>(i >> 5) * 4;
        W32(w, U32(w) | (1u << (i & 31)));
    }
    const int32_t cols = LGet(g, kListCols), cnt = LGet(g, kListCount);
    const int32_t r = cols ? cnt % cols : 0;
    if (r >= 1) LSet(g, kListCount, cnt + cols - r);
    return n;
}


// ---------------------------------------------------------------------------
// Party growth: SetJobStatus, SetMemberEquipStatus, AddExp, LevelUp, AddAp.
// ---------------------------------------------------------------------------
namespace {

// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
int32_t Be32At(const std::vector<uint8_t> &t, size_t o) {
    const auto at = [&](size_t k) -> uint32_t { return k < t.size() ? t[k] : 0; };
    return static_cast<int32_t>(at(o) << 24 | at(o + 1) << 16 | at(o + 2) << 8 | at(o + 3));
}
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
uint8_t TabAt(const std::vector<uint8_t> &t, size_t o) { return o < t.size() ? t[o] : 0; }

// Image byte access for offsets the original computes from table values
// (a reachable record never leaves the 0x4c4 bytes).
// PARITY: GLUE-ADAPTER an address or a record of the original's memory
bool InImage(int64_t off, int64_t n) { return off >= 0 && off + n <= static_cast<int64_t>(kMemberSize); }
// PARITY: GLUE-ADAPTER one ARM64 instruction (or its usual sequence) in C++
int32_t AddW(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) + static_cast<uint32_t>(b)); }
// PARITY: GLUE-ADAPTER one ARM64 instruction (or its usual sequence) in C++
int32_t MulW(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) * static_cast<uint32_t>(b)); }
// PARITY: GLUE-ADAPTER one ARM64 instruction (or its usual sequence) in C++
int32_t Div100(int32_t v) { return v / 100; }  // smull 0x51eb851f, asr #5, + sign: truncating

// A job record field at a signed offset (J + 0x2c + 2 * level with a
// negative level reads the record before, as the original does).
// PARITY: GLUE-ADAPTER an address or a record of the original's memory
const uint8_t *JobAt(const GameState &g, int job, int64_t off, int64_t n) {
    static const std::array<uint8_t, 8> kZero{};
    const int64_t at = static_cast<int64_t>(job) * static_cast<int64_t>(kJobRec) + off;
    if (at < 0 || at + n > static_cast<int64_t>(g.t->jobs.size())) return kZero.data();
    return g.t->jobs.data() + at;
}

// The menu list append AddAp makes: icon code (u16 at +0x1806c) and id
// (s32 at +0x1766c), then count + 1.
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btlact
void ListPut(GameState &g, uint16_t code, int32_t id) {
    const int32_t n = LGet(g, kListCount);
    if (n >= 0 && n < kMaxItems) {
        W16(g.list.data() + kListIcons + 2 * static_cast<uint32_t>(n), code);
        W32(g.list.data() + kListItems + 4 * static_cast<uint32_t>(n), static_cast<uint32_t>(id));
    }
    LSet(g, kListCount, n + 1);
}

// PARITY: GLUE-ADAPTER an address or a record of the original's memory
MemberImage *RosterAt(GameState &g, int64_t idx) {
    return idx >= 0 && idx < kRosterSize ? &g.roster[static_cast<size_t>(idx)] : nullptr;
}

}  // namespace

// PARITY: VERIFIED GameClass::LevelUp loop @ 0x3e6898..0x3e68d4 / SetJobStatus @ 0x3e0fe0..0x3e101c; emu_growth
int LevelForExp(const GameState &g, int32_t exp) {
    int l = 0;
    for (; l < 0x62; ++l)
        if (exp < Be32At(g.t->levels, static_cast<size_t>(l + 1) * 9 + 7)) break;
    return l;
}

// PARITY: VERIFIED GameClass::AddExp/LevelUp/AddAp party table @ 0x3e6964 / 0x3e6858 / 0x3e6ac8; emu_growth
int32_t PartySlot(const GameState &g, int32_t slot) {
    const int64_t fi = static_cast<int64_t>(g.party) * 8 + slot;
    if (fi >= 0 && fi < 24) return g.party_slots[static_cast<size_t>(fi)];
    if (fi >= 24 && fi < 27) return g.money[static_cast<size_t>(fi - 24)];  // GameClass+0x21488
    return -1;
}

// GameClass::SetJobStatus(MEMBER_STATUS &, bool) @ 0x3e0f90..0x3e1524.
// PARITY: VERIFIED GameClass::SetJobStatus @ 0x3e0f90..0x3e1524; emu_growth
void SetJobStatus(GameState &g, MemberImage &m, bool reset) {
    const int lv = LevelForExp(g, S32(&m[0x38]));
    m[0x114] = static_cast<uint8_t>(lv);
    SetJobSlotCount(g, m);  // 0x3e1028..0x3e10d4 (VERIFIED, emu_member)
    const uint8_t job = m[0x34];
    const uint8_t *j = Job(g, job);
    const int32_t jl = (j[0x91] & 1) ? static_cast<int8_t>(m[0xc4 + static_cast<size_t>(job)]) : 0;  // w22
    if (reset) InitMemberAbilitySlot(g, m, true);  // 0x3e10e8
    // 0x3e10f4..0x3e1224: level record lv (9 bytes), 8.8 fixed point.
    const std::vector<uint8_t> &t = g.t->levels;
    const size_t r = static_cast<size_t>(lv) * 9;
    const int32_t hp_raw = static_cast<int32_t>(static_cast<uint32_t>(static_cast<int8_t>(TabAt(t, r + 2))) << 16 |
                                                static_cast<uint32_t>(TabAt(t, r + 3)) << 8);
    const int32_t mp_raw = static_cast<int32_t>(static_cast<uint32_t>(static_cast<int8_t>(TabAt(t, r + 4))) << 16 |
                                                static_cast<uint32_t>(TabAt(t, r + 5)) << 8);
    const uint32_t st_raw = static_cast<uint32_t>(TabAt(t, r + 6)) << 8;
    const int32_t hp = std::max(1, Div100(MulW(hp_raw, j[0x1d])));
    W32(&m[0x1d4], static_cast<uint32_t>(hp));
    W32(&m[0x1b8], static_cast<uint32_t>(hp));
    const int32_t mp = std::max(1, Div100(MulW(mp_raw, j[0x1e])));
    W32(&m[0x1d8], static_cast<uint32_t>(mp));
    W32(&m[0x1bc], static_cast<uint32_t>(mp));
    int32_t st[5];
    for (size_t k = 0; k < 5; ++k) {
        st[k] = std::max<int32_t>(1, static_cast<int32_t>((st_raw * j[0x1f + k]) / 100u));  // umull, lsr #37
        if (k < 4) {
            W32(&m[0x1dc + 4 * k], static_cast<uint32_t>(st[k]));
            W32(&m[0x1c0 + 4 * k], static_cast<uint32_t>(st[k]));
        }
    }
    // 0x3e1228..0x3e1320: + level bonus (job level %) and the member's
    // chara_set bonuses (+0x3c..+0x4c, s16, << 8).
    for (size_t k = 0; k < 4; ++k) {
        const int32_t s = S32(&m[0x1dc + 4 * k]);
        const int32_t bonus = static_cast<int32_t>(static_cast<uint32_t>(S16(&m[0x44 + 2 * k])) << 8);
        W32(&m[0x1dc + 4 * k], static_cast<uint32_t>(AddW(AddW(Div100(MulW(s, jl)), s), bonus)));
        W32(&m[0x1c0 + 4 * k], static_cast<uint32_t>(AddW(S32(&m[0x1c0 + 4 * k]), bonus)));
    }
    const int32_t b4 = static_cast<int32_t>(static_cast<uint32_t>(S16(&m[0x4c])) << 8);
    W32(&m[0x1d0], static_cast<uint32_t>(AddW(st[4], b4)));
    W32(&m[0x1ec], static_cast<uint32_t>(AddW(AddW(st[4], b4), Div100(MulW(st[4], jl)))));
    const int32_t bhp = static_cast<int32_t>(static_cast<uint32_t>(AddW(S16(&m[0x3c]), S16(&m[0x40]))) << 8);
    W32(&m[0x1b8], static_cast<uint32_t>(AddW(bhp, S32(&m[0x1b8]))));
    W32(&m[0x1d4], static_cast<uint32_t>(AddW(AddW(bhp, hp), Div100(MulW(hp, jl)))));
    const int32_t bmp = static_cast<int32_t>(static_cast<uint32_t>(AddW(S16(&m[0x3e]), S16(&m[0x42]))) << 8);
    W32(&m[0x1d8], static_cast<uint32_t>(AddW(AddW(bmp, mp), Div100(MulW(mp, jl)))));
    W32(&m[0x1bc], static_cast<uint32_t>(AddW(bmp, S32(&m[0x1bc]))));
    // 0x3e1324..0x3e1388: >> 8, clamped 1..9999 (HP), 1..999 (MP), 1..255.
    for (size_t i = 0; i < 7; ++i) {
        const int32_t lim = i == 0 ? 9999 : i == 1 ? 999 : 255;
        W32(&m[0x1d4 + 4 * i], static_cast<uint32_t>(std::max(1, std::min(S32(&m[0x1d4 + 4 * i]) >> 8, lim))));
        W32(&m[0x1b8 + 4 * i], static_cast<uint32_t>(std::max(1, std::min(S32(&m[0x1b8 + 4 * i]) >> 8, lim))));
    }
    if (reset) {
        // 0x3e1390..0x3e14fc: every job the party has (GameClass+0x21524)
        // grants its rewards up to the member's level in it.
        for (int jb = 0; jb < 0x14; ++jb) {
            if (!((g.job_open[static_cast<size_t>(jb >> 3)] >> (jb & 7)) & 1)) continue;
            const uint8_t *jr = Job(g, jb);
            if (!(jr[0x91] & 1)) continue;
            const size_t lvo = 0xc4 + static_cast<size_t>(jb);
            if (static_cast<int8_t>(m[lvo]) < 1) continue;
            for (int64_t k = 0; k < static_cast<int8_t>(m[lvo]); ++k) {
                const uint8_t kind = jr[0x54 + k];
                const int32_t v = S16(jr + 0x68 + 2 * k);
                const int32_t byte = v / 8;
                const uint8_t bit = static_cast<uint8_t>(1u << (v & 7));
                if (kind == 2) {
                    if (IsMagicLearn(g, m, v) || v > 0xff) continue;
                    if (InImage(0x5c + byte, 1)) m[static_cast<size_t>(0x5c + byte)] |= bit;
                } else if (kind == 1) {
                    if (v > 0x7f) continue;
                    if (Bag8(g.party_ability, g.bag, byte) & bit) continue;
                    if (!InImage(0x9c + byte, 1)) continue;
                    uint8_t &mb = m[static_cast<size_t>(0x9c + byte)];
                    if (mb & bit) continue;
                    mb = static_cast<uint8_t>(mb | bit);
                    InitMemberAbilitySlot(g, m, false);
                    SetJobStatus(g, m, false);
                }
            }
        }
    }
    SetMemberEquipStatus(g, m);  // tail call @ 0x3e1524
}

// GameClass::SetMemberEquipStatus(MEMBER_STATUS &) @ 0x3e4040..0x3e4b84.
// PARITY: VERIFIED GameClass::SetMemberEquipStatus @ 0x3e4040..0x3e4b84; emu_growth
void SetMemberEquipStatus(GameState &g, MemberImage &m) {
    const int32_t lv1 = static_cast<int8_t>(m[0x114]) + 1;  // [sp+4] + 1
    EquipStatusPassives(g, m);                             // 0x3e4060..0x3e418c
    // 0x3e4190..0x3e4200: +0x12c bit 3 forces the five stats.
    if (m[0x12c] & 8)
        for (size_t k = 0; k < 5; ++k) W32(&m[0x1dc + 4 * k], static_cast<uint32_t>(std::min(0xff, g.fixed_stats[k])));
    // 0x3e4204..0x3e4258: final stats = job stats; GameClass+0x21400 keeps a copy.
    for (size_t k = 0; k < 7; ++k) {
        W32(&m[0x1f0 + 4 * k], U32(&m[0x1d4 + 4 * k]));
        g.stat_base[k] = S32(&m[0x1f0 + 4 * k]);
    }
    // 0x3e425c..0x3e431c: passive stat bonuses (+0x11 mask, +0x12 flat, +0x13 %).
    for (int64_t i = 0; i < S16(&m[0x310]); ++i) {
        const uint8_t *p = Pas(g, S16(&m[0x312 + 2 * static_cast<size_t>(i)]));
        for (size_t b = 0; b < 8; ++b) {
            if (!((p[0x11] >> b) & 1)) continue;
            uint8_t *f = &m[0x1f0 + 4 * b];
            W32(f, static_cast<uint32_t>(AddW(S32(f), p[0x12])));
            if (p[0x13]) W32(f, static_cast<uint32_t>(AddW(S32(f), std::max(1, Div100(MulW(g.stat_base[b], p[0x13]))))));
        }
    }
    // 0x3e4320..0x3e437c: the equipment terms start from zero.
    const int32_t e0 = S16(&m[0x4e]), e1 = S16(&m[0x50]);
    W32(&m[0x25c], U32(&m[0x124]));
    W32(&m[0x20c], 0);
    W32(&m[0x260], 0);
    std::memset(&m[0x214], 0, 0x24);
    std::memset(&m[0x23c], 0, 0x1c);
    bool no_weapon = true;  // [sp+8]
    // 0x3e4380..0x3e46ec: the five equipment slots.
    for (size_t k = 0; k < 5; ++k) {
        const uint16_t raw = U16(&m[0x4e + 2 * k]);
        if (!raw) continue;
        const int32_t id = static_cast<int16_t>(raw);
        const uint8_t *it = Item(g, id);
        const uint8_t kind = it[0x10];
        if (static_cast<uint32_t>(kind - 0x10) < 8) {  // armour
            for (size_t q = 0; q < 4; ++q)
                W32(&m[0x214 + 4 * q], static_cast<uint32_t>(AddW(S32(&m[0x214 + 4 * q]), S16(it + 0x38 + 2 * q))));
            W16(&m[0x246], U16(&m[0x246]) | it[0x29]);
            W16(&m[0x248], U16(&m[0x248]) | it[0x2a]);
            W16(&m[0x24a], U16(&m[0x24a]) | it[0x2b]);
            W16(&m[0x24c], U16(&m[0x24c]) | it[0x2c]);
            W16(&m[0x252], U16(&m[0x252]) | it[0x31]);
            W32(&m[0x25c], U32(&m[0x25c]) | static_cast<uint32_t>(static_cast<int32_t>(S16(it + 0x2e))));
            if (k <= 1) W16(&m[0x240 + 2 * k], kind);
        } else if (kind <= 0x19 && ((1u << kind) & 0x3000001u)) {  // kinds 0, 24, 25
            if (k <= 1) W16(&m[0x240 + 2 * k], kind);
        } else {  // a weapon
            no_weapon = false;
            if (k <= 1) {
                W16(&m[0x224 + 2 * k], U16(&m[0x224 + 2 * k]) + U16(it + 0x38));
                W16(&m[0x228 + 2 * k], U16(&m[0x228 + 2 * k]) + U16(it + 0x3a));
                W16(&m[0x230 + 2 * k], U16(&m[0x230 + 2 * k]) | it[0x31]);
                W16(&m[0x22c + 2 * k], U16(&m[0x22c + 2 * k]) | it[0x28]);
                W16(&m[0x23c + 2 * k], raw);
                W16(&m[0x238 + 2 * k], it[0x30]);
                W16(&m[0x234 + 2 * k], U16(&m[0x234 + 2 * k]) | U16(it + 0x2e));
                W16(&m[0x240 + 2 * k], kind);
            }
        }
        // 0x3e449c..0x3e4600: STR..MND bonuses (1..255), flags, a passive term.
        for (size_t q = 0; q < 5; ++q) {
            uint8_t *f = &m[0x1f8 + 4 * q];
            W32(f, static_cast<uint32_t>(std::min(0xff, std::max(1, AddW(S32(f), S16(it + 0x40 + 2 * q))))));
        }
        W32(&m[0x260], U32(&m[0x260]) | U32(it + 0x34));
        const uint16_t pk = U16(it + 0x4a);
        if (static_cast<int16_t>(pk) < 1) continue;
        const int64_t off = 0x138 + 4 * static_cast<int64_t>(pk);
        if (!InImage(off, 4)) continue;
        uint8_t *f = &m[static_cast<size_t>(off)];
        if ((pk & 0xfffe) == 0x1a) W32(f, static_cast<uint32_t>(std::max(S32(f), static_cast<int32_t>(S16(it + 0x4c)))));
        else W32(f, static_cast<uint32_t>(AddW(S32(f), S16(it + 0x4c))));
    }
    // 0x3e46f0..0x3e4978: the two hands' attack / accuracy.
    int32_t acc_sum = 0, hands = 0;
    const auto adj = [](int32_t v) {  // CalcParamLimitAdjust inlined: above 100 counts half
        return v < 100 ? v : static_cast<int32_t>((static_cast<uint32_t>(v - 100) >> 1) + 100);
    };
    for (size_t h = 0; h < 2; ++h) {
        const int32_t self = h == 0 ? e0 : e1, other = h == 0 ? e1 : e0;
        const uint16_t kind = U16(&m[0x240 + 2 * h]);
        bool counted = true;
        int32_t atk;  // w9
        int32_t a = AddW(adj(S32(&m[0x1f8])), lv1);
        a = a < 0 ? a + 7 : a;
        int32_t q = AddW(adj(S32(&m[0x1fc])), lv1);
        q = q < 0 ? q + 15 : q;
        if (static_cast<uint32_t>(kind - 1) <= 0xe) {
            atk = static_cast<int32_t>(U16(&m[0x224 + 2 * h]) + (static_cast<uint32_t>(a) >> 3) + 2);
            W16(&m[0x224 + 2 * h], static_cast<uint32_t>(atk));
            W16(&m[0x228 + 2 * h], U16(&m[0x228 + 2 * h]) + (static_cast<uint32_t>(q) >> 4));
            const uint32_t fl = U32(&m[0x12c]);
            if ((fl & 4) && other != 0) {  // dual wield: 3/4 each when both allow it
                if (static_cast<uint32_t>(Item(g, other)[0x10] - 1) <= 0xe && (U16(Item(g, self) + 0x26) & 4) &&
                    (U16(Item(g, other) + 0x26) & 4)) {
                    const int32_t x = 3 * static_cast<int16_t>(atk);
                    atk = (x < 0 ? x + 3 : x) >> 2;
                    W16(&m[0x224 + 2 * h], static_cast<uint32_t>(atk));
                }
            } else if ((fl & 2) && other == 0 && (U16(Item(g, self) + 0x26) & 2)) {  // two-handed grip: 3/2
                const int32_t x = 3 * static_cast<int16_t>(atk);
                atk = (x + (x < 0 ? 1 : 0)) >> 1;
                W16(&m[0x224 + 2 * h], static_cast<uint32_t>(atk));
            }
        } else if (!no_weapon) {
            W16(&m[0x23c + 2 * h], 0xffff);
            counted = false;
            atk = U16(&m[0x224 + 2 * h]);
        } else if (S16(&m[0x23c + 2 * h]) < 0 || h != m[0x33]) {
            counted = false;
            atk = U16(&m[0x224 + 2 * h]);
        } else {  // bare hands: the member's +0x33 hand
            W16(&m[0x240 + 2 * h], 0);
            atk = static_cast<int32_t>((static_cast<uint32_t>(a) >> 3) + 2);
            W16(&m[0x224 + 2 * h], static_cast<uint32_t>(atk));
            W16(&m[0x228 + 2 * h], (static_cast<uint32_t>(q) >> 4) + 0x50);
        }
        W16(&m[0x224 + 2 * h], static_cast<uint32_t>(std::max<int32_t>(0, static_cast<int16_t>(atk))));
        const int32_t acc = std::max<int32_t>(0, S16(&m[0x228 + 2 * h]));
        W16(&m[0x228 + 2 * h], static_cast<uint32_t>(acc));
        if (!counted) continue;
        acc_sum = AddW(acc_sum, static_cast<int16_t>(acc));
        ++hands;
        W32(&m[0x20c], static_cast<uint32_t>(AddW(S32(&m[0x20c]), S16(&m[0x224 + 2 * h]))));
        W16(&m[0x244], U16(&m[0x244]) | U16(&m[0x22c + 2 * h]));
        W16(&m[0x24e], U16(&m[0x24e]) | U16(&m[0x230 + 2 * h]));
        W32(&m[0x254], U32(&m[0x254]) | static_cast<uint32_t>(static_cast<int32_t>(S16(&m[0x234 + 2 * h]))));
    }
    // 0x3e497c..0x3e4a8c: averages and caps.
    if (hands > 1) acc_sum /= hands;
    acc_sum = std::max(0, acc_sum);
    W32(&m[0x20c], static_cast<uint32_t>(std::max(0, S32(&m[0x20c]))));
    W32(&m[0x210], static_cast<uint32_t>(acc_sum));
    for (size_t o : {0x214u, 0x21cu, 0x218u, 0x220u}) W32(&m[o], static_cast<uint32_t>(std::max(0, S32(&m[o]))));
    W32(&m[0x1f0], static_cast<uint32_t>(std::min(9999, S32(&m[0x1f0]))));
    W32(&m[0x1f4], static_cast<uint32_t>(std::min(999, S32(&m[0x1f4]))));
    for (size_t o = 0x1f8; o <= 0x208; o += 4) W32(&m[o], static_cast<uint32_t>(std::min(0xff, S32(&m[o]))));
    W32(&m[0x118], static_cast<uint32_t>(std::min(S32(&m[0x118]), S32(&m[0x1f0]))));
    W32(&m[0x11c], static_cast<uint32_t>(std::min(S32(&m[0x11c]), S32(&m[0x1f4]))));
    SetMemberMgcLearnParam(g, m);  // the same code, inlined @ 0x3e4a90..0x3e4b64
}

// GameClass::AddExp(int, int) @ 0x3e6930..0x3e6a24.
// PARITY: VERIFIED GameClass::AddExp @ 0x3e6930; emu_growth
void AddExp(GameState &g, int32_t slot, int32_t exp) {
    if (static_cast<uint32_t>(slot) > 8) return;
    const int32_t idx = PartySlot(g, slot);
    if (idx == -1) return;
    MemberImage *m = RosterAt(g, idx);
    if (!m) return;
    const int32_t v = AddW(S32(&(*m)[0x38]), exp);
    const int32_t cap = Be32At(g.t->levels, 0x62 * 9 + 7);  // MATH_MAX(0x62, 0): record 98
    W32(&(*m)[0x38], static_cast<uint32_t>(std::min(std::max(v, 0), cap)));
}

// GameClass::LevelUp(int) @ 0x3e6828..0x3e692c.
// PARITY: VERIFIED GameClass::LevelUp @ 0x3e6828; emu_growth
bool LevelUp(GameState &g, int32_t slot) {
    LSet(g, kListCount, 0);  // str wzr, [GameClass+0x17654]
    if (static_cast<uint32_t>(slot) > 7) return false;
    const int32_t idx = PartySlot(g, slot);
    if (idx == -1) return false;
    MemberImage *m = RosterAt(g, idx);
    if (!m) return false;  // idx > 0x17: level 0 against memory past the roster
    const int lv = LevelForExp(g, S32(&(*m)[0x38]));
    if (lv <= static_cast<int8_t>((*m)[0x114])) return false;
    SetJobStatus(g, *m, false);
    return true;
}

// GameClass::AddAp(int, int) @ 0x3e6a8c..0x3e6f58.
// PARITY: VERIFIED GameClass::AddAp @ 0x3e6a8c; emu_growth
bool AddAp(GameState &g, int32_t slot, int32_t ap) {
    if (static_cast<uint32_t>(slot) > 8) return false;
    const int32_t idx = PartySlot(g, slot);
    if (idx == -1) return false;
    MemberImage *mp = RosterAt(g, idx);
    if (!mp) return false;
    MemberImage &m = *mp;
    const uint8_t job = m[0x34];
    if (!(Job(g, job)[0x91] & 1)) return false;
    int32_t jl = static_cast<int8_t>(m[0xc4 + static_cast<size_t>(job)]);
    if (S16(JobAt(g, job, 0x2c + 2 * static_cast<int64_t>(jl), 2)) < 1) return false;
    LSet(g, kListCount, 0);
    uint8_t *apf = &m[0xec + 2 * static_cast<size_t>(job)];
    W16(apf, U16(apf) + static_cast<uint32_t>(ap));
    jl = static_cast<int8_t>(m[0xc4 + static_cast<size_t>(job)]);
    bool ret = false;
    size_t cur = job;  // x10: the job whose JP is cleared on the way out
    if (jl <= 0x13 && jl < static_cast<int8_t>(m[0xd8 + static_cast<size_t>(job)])) {
        for (;;) {
            const int64_t need_off = 0x2c + 2 * static_cast<int64_t>(jl);
            if (S16(JobAt(g, job, need_off, 2)) > S16(&m[0xec + 2 * cur])) return ret;  // not enough JP: kept
            const uint8_t kind = JobAt(g, job, 0x54 + jl, 1)[0];
            const int32_t v = S16(JobAt(g, job, 0x68 + 2 * static_cast<int64_t>(jl), 2));
            const int32_t byte = v / 8;
            const uint8_t bit = static_cast<uint8_t>(1u << (v & 7));
            MemberImage *learner = RosterAt(g, static_cast<int8_t>(m[0x30]));
            if (kind == 3) {
                ListPut(g, 3, v);
            } else if (kind == 2) {
                static const MemberImage kZero{};
                if (!IsMagicLearn(g, learner ? *learner : kZero, v)) {
                    ListPut(g, 2, v);
                    if (v <= 0xff && learner && InImage(0x5c + byte, 1)) (*learner)[static_cast<size_t>(0x5c + byte)] |= bit;
                }
            } else if (kind == 1) {
                bool add = v > 0x7f;
                if (!add && !(Bag8(g.party_ability, g.bag, byte) & bit) && learner && InImage(0x9c + byte, 1) &&
                    !((*learner)[static_cast<size_t>(0x9c + byte)] & bit))
                    add = true;
                if (add) {
                    ListPut(g, 1, v);
                    if (v <= 0x7f && learner) {
                        (*learner)[static_cast<size_t>(0x9c + byte)] |= bit;
                        InitMemberAbilitySlot(g, *learner, false);
                        SetJobStatus(g, *learner, false);
                    }
                }
            }
            // 0x3e6e98: the job level rises, its cost is paid.
            const size_t j2 = m[0x34];
            m[0xc4 + j2] = static_cast<uint8_t>(m[0xc4 + j2] + 1);
            uint8_t *a2 = &m[0xec + 2 * j2];
            W16(a2, U16(a2) - U16(JobAt(g, job, need_off, 2)));
            SetJobStatus(g, m, false);
            cur = m[0x34];
            jl = static_cast<int8_t>(m[0xc4 + cur]);
            ret = true;
            if (jl > 0x13 || jl >= static_cast<int8_t>(m[0xd8 + cur])) break;
        }
    }
    W16(&m[0xec + 2 * cur], 0);
    return ret;
}


// GameClass::CalcViewAtc(MEMBER_STATUS &) @ 0x3e672c..0x3e6760: the menu's
// Attack figure.
// PARITY: VERIFIED GameClass::CalcViewAtc @ 0x3e672c; emu_growth
int32_t CalcViewAtc(const MemberImage &m) {
    const int32_t lv1 = static_cast<int8_t>(m[0x114]) + 1;
    const int32_t q = AddW(lv1, static_cast<int32_t>((static_cast<uint32_t>(lv1) & 0xc000u) >> 14)) >> 2;
    const int32_t str = S32(&m[0x1f8]);
    const int32_t adj = str < 100 ? str : static_cast<int32_t>((static_cast<uint32_t>(str - 100) >> 1) + 100);
    return AddW(AddW(AddW(S32(&m[0x20c]), q), adj), 3);
}


// ---------------------------------------------------------------------------
// Milestone 35: the field recover (MoveScript opcode 0x13).

namespace {
// PARITY: GLUE-ADAPTER one ARM64 instruction (or its usual sequence) in C++
int32_t MathMax(int32_t a, int32_t b) { return a > b ? a : b; }  // MATH_MAX @ 0x380670
// PARITY: GLUE-ADAPTER one ARM64 instruction (or its usual sequence) in C++
int32_t MathMin(int32_t a, int32_t b) { return a < b ? a : b; }  // MATH_MIN @ 0x380664
// PARITY: GLUE-ADAPTER a bounds-checked read of the original's memory
uint32_t Cond(const MemberImage &m) { return static_cast<uint32_t>(S32(&m[0x120])); }
// PARITY: GLUE-ADAPTER a bounds-checked store into the original's memory
void SetCond(MemberImage &m, uint32_t v) { W32Le(&m[0x120], v); }
// GameClass::GetPartyMemberData(int) @ 0x3e3710: party slot 0..7 -> roster entry.
// PARITY: GLUE-ADAPTER an address or a record of the original's memory
MemberImage *PartyMemberData(GameState &g, int32_t slot) {
    if (static_cast<uint32_t>(slot) > 7) return nullptr;
    const int32_t k = PartySlot(g, slot);
    if (k == -1 || k < 0 || k >= kRosterSize) return nullptr;  // (other indices are outside the roster)
    return &g.roster[static_cast<size_t>(k)];
}
// FieldClass::GetMemberPosition(int) @ 0x3bd438: the party slot holding `member`.
// PARITY: GLUE-ADAPTER an address or a record of the original's memory
int32_t MemberPosition(const GameState &g, int32_t member) {
    if (member == -1) return -1;
    for (int32_t i = 0; i < 8; ++i)
        if (PartySlot(g, i) == member) return i;  // GameClass::GetPartyMemberID @ 0x3e20e8
    return -1;
}
}  // namespace

// PARITY: VERIFIED FieldClass::SetMemberHp @ 0x3d02b8..0x3d032c; emu_btlact
void SetMemberHp(MemberImage *m, int32_t v, bool absolute) {
    if (!m) return;
    const uint32_t c = Cond(*m);
    if (c & 0x40u) return;
    const int32_t want = absolute ? v : static_cast<int32_t>(static_cast<uint32_t>(S32(&(*m)[0x118])) + static_cast<uint32_t>(v));
    const int32_t hp = MathMin(MathMax(want, static_cast<int32_t>(1u & ~(c >> 7))), S32(&(*m)[0x1f0]));
    W32Le(&(*m)[0x118], static_cast<uint32_t>(hp));
    if (hp < 1) return;
    const uint32_t c2 = Cond(*m);
    if (!(c2 & 0x80u)) return;
    SetCond(*m, c2 & 0xffffff7fu);
    if (c2 & 0x40u) SetCond(*m, c2 & 0xffffdf42u);
}

// PARITY: VERIFIED FieldClass::SetMemberMp @ 0x3d59d4..0x3d5a20; emu_btlact
void SetMemberMp(MemberImage *m, int32_t v, bool absolute) {
    if (!m || ((*m)[0x120] & 0xc0)) return;
    const int32_t want = absolute ? v : static_cast<int32_t>(static_cast<uint32_t>(S32(&(*m)[0x11c])) + static_cast<uint32_t>(v));
    W32Le(&(*m)[0x11c], static_cast<uint32_t>(MathMin(MathMax(want, 0), S32(&(*m)[0x1f4]))));
}

// PARITY: VERIFIED MoveScript opcode 0x13 @ 0x3d3088..0x3d3100 / 0x3d51c0..0x3d527c; emu_btlact
void EventRecover(GameState &g, int32_t member) {
    if (member != -1) {
        MemberImage *m = PartyMemberData(g, MemberPosition(g, member));
        if (m) {
            SetCond(*m, Cond(*m) & 0xffffdf02u);
            if (S32(&(*m)[0x118]) == 0) W32Le(&(*m)[0x118], 1);
        }
        SetMemberHp(m, 9999, true);
        SetMemberMp(m, 999, true);
        return;
    }
    for (int32_t slot = 0; slot < 8; ++slot) {
        MemberImage *m = PartyMemberData(g, slot);
        if (!m) continue;
        SetCond(*m, Cond(*m) & 0xffffdf02u);
        if (S32(&(*m)[0x118]) == 0) W32Le(&(*m)[0x118], 1);
        const int32_t hp = MathMin(MathMax(9999, 1), S32(&(*m)[0x1f0]));
        const uint32_t c = Cond(*m);
        W32Le(&(*m)[0x118], static_cast<uint32_t>(hp));
        uint32_t w9 = c;
        if (hp >= 1 && (c & 0x80u)) {
            w9 = c & 0xffffff7fu;
            SetCond(*m, w9);
            if (c & 0x40u) {
                w9 = c & 0xffffdf42u;
                SetCond(*m, w9);
            }
        }
        if (w9 & 0xc0u) continue;
        W32Le(&(*m)[0x11c], static_cast<uint32_t>(MathMin(MathMax(999, 0), S32(&(*m)[0x1f4]))));
    }
}

}  // namespace ffd::game::ability
