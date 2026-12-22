// save_data.cpp -- see save_data.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: ENHANCEMENT reader of the port's old save files (the live saves are the original's: game/save_bin.cpp)

#include "game/save_data.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "platform/platform.h"

namespace ffd::game {

namespace {

constexpr char kMagic[4] = {'F', 'F', 'D', 'S'};
constexpr uint32_t kVersion = 10;     // 5: + party portrait images; 6: + learned magic / abilities / jobs, JP;
                                       // 7: + item bags / rosters (PARTY_INFO_SWAP), entry mask, memory, member jobs
                                       // 8: + member set-ability slots (+0x302 / +0x304)
                                       // 9: + the FieldClass flag / variable region (all six groups), flag
                                       //    type 5, +0xdc36
                                       // 10: + the MEMBER_STATUS records (24 x 0x4c4) and their count
constexpr uint32_t kOldestVersion = 4;
constexpr uint32_t kMaxString = 256;
constexpr uint32_t kMaxMembers = 64;

class Reader {
public:
    explicit Reader(const std::vector<uint8_t> &b) : b_(b) {}
    bool ok() const { return ok_; }
    uint8_t U8() { return Need(1) ? b_[pos_++] : 0; }
    uint32_t U32() {
        if (!Need(4)) return 0;
        uint32_t v = 0;
        for (int i = 0; i < 4; ++i) v |= static_cast<uint32_t>(b_[pos_++]) << (8 * i);
        return v;
    }
    int I32() { return static_cast<int>(U32()); }
    uint64_t U64() {
        const uint64_t lo = U32();
        return lo | (static_cast<uint64_t>(U32()) << 32);
    }
    std::string Str() {
        const uint32_t n = U32();
        if (n > kMaxString || !Need(n)) return ok_ = false, std::string();
        std::string s(reinterpret_cast<const char *>(b_.data() + pos_), n);
        pos_ += n;
        return s;
    }
    bool AtEnd() const { return pos_ == b_.size(); }

private:
    bool Need(size_t n) {
        if (!ok_ || b_.size() - pos_ < n) ok_ = false;
        return ok_;
    }
    const std::vector<uint8_t> &b_;
    size_t pos_ = 0;
    bool ok_ = true;
};

void GetMemberV6(Reader &r, PartyMemberState *m) {
    for (uint8_t &b : m->magic_bits) b = r.U8();
    for (uint8_t &b : m->ability_bits) b = r.U8();
    m->jp = r.I32();
}

// Version 7: the member's job (MEMBER_STATUS +0x34), job levels (+0xc4 + job)
// and job points (s16 +0xec + 2 job).
void GetMemberV7(Reader &r, PartyMemberState *m) {
    m->job = r.I32();
    for (int &v : m->job_level) v = r.I32();
    for (int &v : m->job_point) v = r.I32();
}

// Version 8: the condition bits (+0x120) and the set-ability slots (+0x302 / +0x304).
void GetMemberV8(Reader &r, PartyMemberState *m) {
    m->condition = r.U32();
    m->slots_set = r.U8() != 0;
    m->slot_count = r.I32();
    for (int &v : m->slots) v = r.I32();
}

void GetBag(Reader &r, EventSystem::Snapshot::Bag *b) {
    for (int &n : b->items) n = r.I32();
    b->money = r.I32();
    for (uint8_t &v : b->global_magic) v = r.U8();
    for (uint8_t &v : b->global_ability) v = r.U8();
}

PartyMemberState GetMember(Reader &r) {
    PartyMemberState m;
    m.member = r.I32();
    m.level = r.I32();
    m.hp = r.I32();
    m.max_hp = r.I32();
    m.attack = r.I32();
    m.defence = r.I32();
    m.agility = r.I32();
    m.accuracy = r.I32();
    m.mp = r.I32();
    m.max_mp = r.I32();
    m.back_row = r.U8() != 0;
    m.counter_rate = r.I32();
    m.exp = r.I32();
    for (int &e : m.equip) e = r.I32();
    return m;
}

}  // namespace

namespace {
bool DecodeSave(const std::vector<uint8_t> &bytes, SaveGame *out, std::string *error) {
    const auto fail = [&](const char *why) {
        if (error) *error = why;
        return false;
    };
    if (bytes.size() < 8 || std::memcmp(bytes.data(), kMagic, 4) != 0) return fail("not an FFD save");
    Reader r(bytes);
    for (int i = 0; i < 4; ++i) r.U8();
    const uint32_t version = r.U32();
    if (version < kOldestVersion || version > kVersion) return fail("save version mismatch");
    SaveGame s;
    s.chapter = r.I32();
    s.map = r.I32();
    s.layer = r.I32();
    s.x = r.I32();
    s.y = r.I32();
    s.dir = r.I32();
    s.play_ticks = r.U64();
    s.battle_wait = r.U8() != 0;
    s.encount_effect = r.I32();
    s.view_3d = r.U8() != 0;
    s.oblique = r.I32();
    s.zoom = r.I32();
    EventSystem::Snapshot &e = s.script;
    for (auto &type : e.vars)
        for (int &v : type) v = r.I32();
    for (auto &type : e.flags)
        for (uint32_t &v : type) v = r.U32();
    for (int &m : e.party) m = r.I32();
    for (std::string &n : e.names) n = r.Str();
    for (int &n : e.items) n = r.I32();
    e.money = r.I32();
    for (int &v : e.dungeon_return) v = r.I32();
    e.current_bgm = r.I32();
    const uint32_t n = r.U32();
    if (n > kMaxMembers) return fail("save: too many members");
    for (uint32_t i = 0; i < n && r.ok(); ++i) s.members.push_back(GetMember(r));
    if (version >= 5) {
        for (int &img : s.party_images) img = r.I32();
        s.leader_name = r.Str();
    }
    if (version >= 6) {
        for (uint8_t &b : e.global_magic) b = r.U8();
        for (uint8_t &b : e.global_ability) b = r.U8();
        for (uint8_t &b : e.jobs) b = r.U8();
        for (PartyMemberState &m : s.members) GetMemberV6(r, &m);
    }
    if (version >= 7) {
        for (auto &b : e.bags) GetBag(r, &b);
        for (auto &ro : e.rosters)
            for (int &m : ro) m = r.I32();
        e.bag_no = r.I32();
        e.party_no = r.I32();
        e.entry_mask = r.U32();
        for (int &v : e.memory) v = r.I32();
        for (PartyMemberState &m : s.members) GetMemberV7(r, &m);
        e.has_bags = true;
        if (version >= 8)
            for (PartyMemberState &m : s.members) GetMemberV8(r, &m);
        if (version >= 9) {
            for (uint8_t &b : e.region) b = r.U8();
            e.sys_flags = r.U32();
            e.dc36 = r.U8();
            e.has_region = true;
        }
        if (version >= 10) {
            s.member_count = r.I32();
            for (auto &rec : s.records)
                for (uint8_t &b : rec) b = r.U8();
            s.has_records = true;
        }
        if (e.bag_no < 0 || e.bag_no > 2 || e.party_no < 0 || e.party_no > 2) return fail("save: bad party group");
    }
    if (!r.ok()) return fail("save truncated");
    if (!r.AtEnd()) return fail("save has trailing bytes");
    if (s.map < 0 || s.map > 65535 || s.dir < 0 || s.dir > 3) return fail("save: bad position");
    *out = std::move(s);
    return true;
}
}  // namespace

std::string OldSavePath(int slot) {
    if (slot == kQuickSlot) return platform::GetSaveDir() + "quick.dat";
    if (slot < 0) return platform::GetSaveDir() + "save.dat";
    char name[32];
    std::snprintf(name, sizeof name, "file%02d.dat", std::clamp(slot, 0, kSaveFiles - 1) + 1);
    return platform::GetSaveDir() + name;
}

std::vector<int> OldSaves() {
    std::vector<int> v;
    for (int i = -1; i < kSaveFiles; ++i)
        if (platform::FileExists(OldSavePath(i))) v.push_back(i);
    if (platform::FileExists(OldSavePath(kQuickSlot))) v.push_back(kQuickSlot);
    return v;
}

bool ReadOldSave(int slot, SaveGame *out, std::string *error) {
    std::vector<uint8_t> bytes;
    if (!platform::ReadFileBytes(OldSavePath(slot), &bytes)) {
        if (error) *error = "cannot read it";
        return false;
    }
    return DecodeSave(bytes, out, error);
}

void RetireOldSave(int slot) {
    const std::string path = OldSavePath(slot);
    std::vector<uint8_t> bytes;
    if (platform::ReadFileBytes(path, &bytes) && platform::WriteFileBytes(path + ".old", bytes)) platform::RemoveFile(path);
}

}  // namespace ffd::game
