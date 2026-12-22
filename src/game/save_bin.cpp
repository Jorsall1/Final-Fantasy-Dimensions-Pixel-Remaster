// save_bin.cpp -- see save_bin.h.
//
// This software may be modified and distributed under the terms of the MIT license.

#include "game/save_bin.h"

#include <algorithm>
#include <cstring>

#include "game/field_eventvm.h"
#include "game/scenario_data.h"

namespace ffd::game::savebin {

bool g_canary = false;

namespace {

using ability::MemberImage;

// s_SaveFlagTypes @ 0x318b3c / s_SaveVariableTypes @ 0x318b5c: {type, one array per group}.
constexpr int32_t kFlagTypes[4][2] = {{1, 1}, {2, 0}, {3, 1}, {4, 1}};
constexpr int32_t kVariableTypes[3][2] = {{1, 1}, {3, 0}, {4, 1}};

// s_ResumeSaveInfos @ 0x318b74: per word of a chara record {0 byte / 1 short / 2 long, unsigned or not applied}.
constexpr int8_t kResume[50][2] = {
    {1, 0}, {0, 1}, {0, 1}, {0, 1}, {0, 1}, {1, 0}, {0, 1}, {0, 1}, {1, 0}, {0, 1}, {0, 1}, {0, 1}, {0, 1},
    {0, 0}, {0, 0}, {0, 1}, {0, 1}, {0, 1}, {2, 0}, {0, 1}, {0, 1}, {1, 0}, {1, 0}, {0, 1}, {0, 1}, {0, 1},
    {0, 1}, {0, 1}, {1, 0}, {0, 1}, {0, 1}, {0, 1}, {0, 1}, {0, 1}, {0, 1}, {1, 0}, {1, 0}, {0, 0}, {2, 0},
    {0, 1}, {0, 1}, {0, 1}, {0, 1}, {0, 1}, {0, 1}, {0, 1}, {0, 1}, {0, 1}, {0, 1}, {0, 1}};

// PARITY: GLUE-ADAPTER byte / word accessor
uint8_t U8(int32_t v) { return static_cast<uint8_t>(v); }
// PARITY: GLUE-ADAPTER byte / word accessor
int32_t S8(uint8_t v) { return static_cast<int8_t>(v); }
// PARITY: GLUE-ADAPTER byte / word accessor
int32_t S16(const uint8_t *p) { return static_cast<int16_t>(p[0] << 8 | p[1]); }
// PARITY: GLUE-ADAPTER byte / word accessor
int32_t S32(const uint8_t *p) {
    return static_cast<int32_t>(static_cast<uint32_t>(p[0]) << 24 | static_cast<uint32_t>(p[1]) << 16 |
                                static_cast<uint32_t>(p[2]) << 8 | p[3]);
}
// PARITY: GLUE-ADAPTER byte / word accessor
void P16(uint8_t *p, int32_t v) { p[0] = U8(v >> 8), p[1] = U8(v); }
// PARITY: GLUE-ADAPTER byte / word accessor
void P32(uint8_t *p, int32_t v) { P16(p, v >> 16), P16(p + 2, v); }

// PARITY: GLUE-ADAPTER byte / word accessor
int32_t M32(const MemberImage &m, size_t off) {
    int32_t v;
    std::memcpy(&v, &m[off], 4);
    return v;
}
// PARITY: GLUE-ADAPTER byte / word accessor
void W32(MemberImage &m, size_t off, int32_t v) { std::memcpy(&m[off], &v, 4); }
// PARITY: GLUE-ADAPTER byte / word accessor
int32_t M16(const MemberImage &m, size_t off) {
    int16_t v;
    std::memcpy(&v, &m[off], 2);
    return v;
}
// PARITY: GLUE-ADAPTER byte / word accessor
void W16(MemberImage &m, size_t off, int32_t v) {
    const int16_t s = static_cast<int16_t>(v);
    std::memcpy(&m[off], &s, 2);
}

// GetFlagValue / GetReferenceVariable on the saved types read the region only (no host word is reached).
// PARITY: GLUE-ADAPTER no outside word is reached by the saved types
struct NoHost final : fieldvar::Host {
    void Sprintf(const char *, const std::vector<int32_t> &, const char *) override {}
    int32_t Rand(int32_t) override { return 0; }
    int32_t GetReferenceChara(int32_t, int32_t, int32_t) override { return 0; }
    int32_t GetReferenceParty(int32_t, int32_t, int32_t) override { return 0; }
    int32_t GetReferenceEvent(int32_t, int32_t, int32_t) override { return 0; }
    int32_t GetReferenceItem(int32_t, int32_t, int32_t) override { return 0; }
    int32_t GetReferenceBattle(int32_t, int32_t, int32_t) override { return 0; }
    int32_t GetReferenceEtc(int32_t, int32_t, int32_t) override { return 0; }
    int32_t GetReferenceMapPosition(int32_t, int32_t, int32_t) override { return 0; }
    int32_t GetReferenceMap(int32_t, int32_t, int32_t) override { return 0; }
    int32_t EncountWord(int32_t) override { return 0; }
    void SetMemberLook(int32_t, uint8_t, int16_t) override {}
    int32_t GetMemberNo(int32_t) override { return 0; }
    int32_t GetControlMemberPos() override { return 0; }
    int32_t GetPartyMemberID(int32_t) override { return 0; }
    void InitControlMember() override {}
};

// The loop SaveData and LoadData share: each saved type, in every group for the ones kept per group (the group register
// +0xe474 walks 0..5 and comes back to +0xe470).
// PARITY: VERIFIED FieldClass::SaveData @ 0x3b0bac / LoadData @ 0x3b1060: their group loop (emu_save)
template <typename Fn>
void EachGroup(fieldvar::State &v, const int32_t t[2], Fn fn) {
    if (!t[1]) return fn(t[0]);
    for (int32_t g = 0; g < fieldvar::kGroups; ++g) {
        v.SetWord(fieldvar::kGroup, g);
        fn(t[0]);
    }
    v.SetWord(fieldvar::kGroup, v.Word(fieldvar::kGroupDefault));
}

// PARITY: VERIFIED GameClass::SetGameData @ 0x3f1414 / GetGameData @ 0x3f1528: the sum loops (emu_save)
int32_t Sum(const uint8_t *p, int32_t n) {
    uint32_t v = 0;
    for (int32_t i = 0; i < n; ++i) v += p[i];
    return static_cast<int32_t>(v & 0xff);
}

// PARITY: GLUE-ADAPTER byte / word accessor
int32_t SlotPos(int32_t slot) { return kSlotBase + slot * kSlotSize; }

// new_byte + loadSaveFile + memcpy: `n` bytes of save.bin (a short file reads as 0: the original's is always whole)
// PARITY: GLUE-ADAPTER a host call
std::vector<uint8_t> Read(Host &h, int32_t pos, int32_t n) {
    const std::vector<uint8_t> f = h.LoadFile();
    std::vector<uint8_t> b(static_cast<size_t>(n));
    for (size_t i = 0; i < b.size() && static_cast<size_t>(pos) + i < f.size(); ++i) b[i] = f[static_cast<size_t>(pos) + i];
    return b;
}

// PARITY: VERIFIED GameClass::SaveGameData @ 0x3ede80 / LoadGameData @ 0x3ee164: the last slot, inlined in both (emu_save)
void Remember(System &y, int32_t slot) {
    if (S8(y.b[0xd]) == static_cast<int8_t>(slot)) return;
    y.b[0xd] = U8(slot);
    y.dirty = 1;
}

}  // namespace

// PARITY: VERIFIED FieldClass::SaveData(char *, int) @ 0x3b0bac..0x3b1060 (emu_save op 1)
void SaveData(const Game &s, uint8_t *buf, int32_t pos) {
    NoHost h;
    fieldvar::State &v = s.v;
    for (const auto &t : kFlagTypes)
        EachGroup(v, t, [&](int32_t type) {
            for (int32_t i = 0; i < fieldvar::GetFlagSize(type); ++i, pos += 4) P32(buf + pos, fieldvar::GetFlagValue(h, v, type, i));
        });
    for (const auto &t : kVariableTypes)
        EachGroup(v, t, [&](int32_t type) {
            for (int32_t i = 0; i < fieldvar::GetVariableSize(type); ++i, pos += 4)
                P32(buf + pos, fieldvar::GetReferenceVariable(h, v, 0, type, i));
        });
    // The field timer: kept only when it has bit 3 (which the image drops; bit 0 = running is set).
    buf[pos] = (s.timer_flags & 8) ? static_cast<uint8_t>((s.timer_flags & ~8) | 1) : 0;
    P32(buf + pos + 1, s.timer);
}

// PARITY: VERIFIED FieldClass::LoadData(char *, int) @ 0x3b1060..0x3b15bc (emu_save op 2)
void LoadData(Host &h, Game &s, const uint8_t *buf, int32_t pos) {
    struct Story final : scen::StoryHost {
        Host &h;
        Game &s;
        Story(Host &host, Game &g) : h(host), s(g) {}
        void Sprintf(int32_t) override {}
        void LoadStoryGameData(scen::StoryWords &w) override {
            s.w19fe0 = w.g19fe0, s.w19fe4 = w.g19fe4, s.w19fe8 = w.g19fe8;
            h.LoadStoryGameData(s);
            w.g19fe0 = s.w19fe0, w.g19fe4 = s.w19fe4, w.g19fe8 = s.w19fe8;
        }
    } story(h, s);
    scen::StoryWords w;
    w.g19fe0 = s.w19fe0, w.g19fe4 = s.w19fe4, w.g19fe8 = s.w19fe8;
    scen::SyncStory(story, s.v.Word(fieldvar::kE464), w);
    s.w19fe0 = w.g19fe0, s.w19fe4 = w.g19fe4, s.w19fe8 = w.g19fe8;
    for (const auto &t : kFlagTypes)
        EachGroup(s.v, t, [&](int32_t type) {
            for (int32_t i = 0; i < fieldvar::GetFlagSize(type); ++i, pos += 4) fieldvar::SetFlagValue(s.v, type, i, S32(buf + pos));
        });
    for (const auto &t : kVariableTypes)
        EachGroup(s.v, t, [&](int32_t type) {
            for (int32_t i = 0; i < fieldvar::GetVariableSize(type); ++i, pos += 4) fieldvar::SetVariable(s.v, type, i, S32(buf + pos));
        });
    s.timer_flags = buf[pos];
    s.timer = S32(buf + pos + 1);
}

// PARITY: VERIFIED FieldClass::SaveResumeData(char *, int) @ 0x3b15bc..0x3b1788 (emu_save op 3)
void SaveResumeData(const Game &s, uint8_t *buf, int32_t pos) {
    for (size_t c = 0; c < 64; ++c)
        for (size_t i = 0; i < 50; ++i) {
            const int32_t v = s.chara[c * 50 + i];
            if (kResume[i][0] == 0) buf[pos++] = U8(v);
            else if (kResume[i][0] == 1) P16(buf + pos, v), pos += 2;
            else P32(buf + pos, v), pos += 4;
        }
    for (size_t c = 0; c < 64; ++c) {
        const size_t list = static_cast<size_t>(s.chara[c * 50 + 0x50 / 4]) & 63;  // (the record's own list, 0..63)
        for (size_t i = 0; i < 32; ++i) buf[pos++] = U8(s.commands[list * 32 + i]);
    }
    buf[pos] = U8(s.look);
}

// PARITY: VERIFIED FieldClass::LoadResumeData(char *, int) @ 0x3b179c..0x3b1994 (emu_save op 4)
void LoadResumeData(Game &s, const uint8_t *buf, int32_t pos) {
    for (size_t c = 0; c < 64; ++c)
        for (size_t i = 0; i < 50; ++i) {
            int32_t &v = s.chara[c * 50 + i];
            const bool plain = kResume[i][1] == 0;
            if (kResume[i][0] == 0) {
                v = plain ? S8(buf[pos]) : buf[pos];
                ++pos;
            } else if (kResume[i][0] == 1) {
                if (plain) v = S16(buf + pos);
                pos += 2;
            } else {
                if (plain) v = S32(buf + pos);
                pos += 4;
            }
        }
    for (size_t c = 0; c < 64; ++c) {
        const size_t list = static_cast<size_t>(s.chara[c * 50 + 0x50 / 4]) & 63;
        for (size_t i = 0; i < 32; ++i) s.commands[list * 32 + i] = buf[pos++];
    }
    s.look = buf[pos];
}

// PARITY: VERIFIED GameClass::SetMemberData(MEMBER_STATUS &, char *, int) @ 0x3f08ac..0x3f0d20 (emu_save op 5)
void SetMemberData(const MemberImage &m, uint8_t *buf, int32_t pos) {
    uint8_t *b = buf + pos;
    const char *name = reinterpret_cast<const char *>(m.data());
    const size_t n = strnlen(name, m.size());
    b[0x1761] = static_cast<uint8_t>(n);
    std::memcpy(b + 0x1762, name, n);
    b[0x1791] = m[0x34];
    b[0x1792] = m[0x134];
    P32(b + 0x1793, M32(m, 0x38));
    P16(b + 0x1797, M16(m, 0x118));
    P16(b + 0x1799, M16(m, 0x11c));
    P16(b + 0x179b, M16(m, 0x3c));
    P16(b + 0x179d, M16(m, 0x3e));
    const uint32_t cond = static_cast<uint32_t>(M32(m, 0x120));
    b[0x179f] = static_cast<uint8_t>(((cond >> 12) & 2) | cond);
    if (S8(m[0x30]) <= 7) {  // the eight members with jobs: level, job levels, job points
        b[0x17e1] = m[0xc0];
        std::copy_n(&m[0xc4], 40, b + 0x17e2);
        for (size_t i = 0; i < 20; ++i) P16(b + 0x180a + 2 * i, M16(m, 0xec + 2 * i));
    }
    for (size_t i = 0; i < 5; ++i) P16(b + 0x17a0 + 2 * i, M16(m, 0x4e + 2 * i));  // the equipment
    b[0x17aa] = m[0x58];
    for (size_t i = 0; i < 6; ++i) b[0x17ab + i] = U8(std::max(M16(m, 0x304 + 2 * i), 0));  // (a wide ability's tail: 0)
    std::copy_n(&m[0x5c], 0x20, b + 0x17b1);
    std::copy_n(&m[0x9c], 0x10, b + 0x17d1);
}

// PARITY: VERIFIED GameClass::ReadMemberData(MEMBER_STATUS &, char *, int) @ 0x3f0274..0x3f08ac (emu_save op 6)
void ReadMemberData(ability::GameState &g, MemberImage &m, const uint8_t *buf, int32_t pos) {
    const uint8_t *b = buf + pos;
    const size_t len = b[0x1761];  // (__strcpy_chk aborts past 0x30 bytes: a damaged name is cut here)
    for (size_t i = 0; i < 0x30; ++i) {
        m[i] = i < len && i < 0x2f ? b[0x1762 + i] : 0;
        if (!m[i]) break;
    }
    m[0x34] = b[0x1791];
    W32(m, 0x134, b[0x1792]);
    W32(m, 0x38, S32(b + 0x1793));
    const int32_t hp = S16(b + 0x1797), mp = S16(b + 0x1799);
    W32(m, 0x118, hp);
    W32(m, 0x11c, mp);
    W16(m, 0x3c, S16(buf + 0x179b));  // (the original's slip: the first member's two words, whatever `pos` is)
    W16(m, 0x3e, S16(buf + 0x179d));
    const int32_t cond = b[0x179f];
    W32(m, 0x120, (cond & 2) ? (cond & ~2) | 0x2000 : cond);
    if (S8(m[0x30]) <= 7) {
        W32(m, 0xc0, b[0x17e1]);
        std::copy_n(b + 0x17e2, 40, &m[0xc4]);
        for (size_t i = 0; i < 20; ++i)
            W16(m, 0xec + 2 * i, g_canary ? b[0x180a + 2 * i] | b[0x180b + 2 * i] << 8 : S16(b + 0x180a + 2 * i));
    }
    m[0x34] = b[0x1791];
    ability::SetJobStatus(g, m, true);
    for (size_t i = 0; i < 5; ++i) W16(m, 0x4e + 2 * i, S16(b + 0x17a0 + 2 * i));
    W32(m, 0x58, b[0x17aa]);
    // The set abilities, laid out again: one of n slots takes slot i (its id) and i + 1 .. i + n - 1 (-1, -2, ..); an
    // ability it covers loses all its slots.
    const auto slot = [&](int32_t i) { return static_cast<size_t>(0x304 + 2 * i); };
    for (int32_t i = 0; i < 6; ++i) {
        const int32_t id = b[0x17ab + i];
        if (!id) continue;
        const int32_t n = g.t->passive[static_cast<size_t>(id) * 0x30 + 0x10], count = M16(m, 0x302);
        if (i + n > count) continue;
        for (int32_t k = 0; k < n; ++k) {
            const int32_t old = M16(m, slot(i + k));
            if (!old) continue;
            int32_t at = i + k + std::min(old, 0);
            W16(m, slot(at), 0);
            for (++at; at < M16(m, 0x302) && M16(m, slot(at)) < 0; ++at) W16(m, slot(at), 0);
        }
        W16(m, slot(i), id);
        for (int32_t k = 1; k < n; ++k) W16(m, slot(i + k), -k);
    }
    std::copy_n(b + 0x17b1, 0x20, &m[0x5c]);
    std::copy_n(b + 0x17d1, 0x10, &m[0x9c]);
    ability::InitMemberAbilitySlot(g, m, false);
    ability::SetJobStatus(g, m, false);
    W32(m, 0x118, std::min(hp, M32(m, 0x1f0)));
    W32(m, 0x11c, std::min(mp, M32(m, 0x1f4)));
}

// PARITY: VERIFIED GameClass::SetGameData(char *) @ 0x3f0d20..0x3f149c (emu_save op 7)
void SetGameData(Host &h, const Game &s, uint8_t *b) {
    const ability::GameState &g = s.g;
    b[0] = 3;
    P32(b + 3, static_cast<int32_t>(s.play_ms / 1000));
    for (size_t i = 0; i < 3; ++i) P32(b + 7 + 4 * i, g.money[i]);
    b[0x13] = U8(s.w19fe0);
    b[0x14] = U8(s.w19fe4);
    P16(b + 1, s.w1a170);
    P16(b + 0x15, s.w1a178);
    P16(b + 0x17, s.w1a174);
    for (size_t i = 0; i < 5; ++i) b[0x19 + i] = U8(s.config[i]);
    b[0x1e] = U8(s.bgm);
    b[0x1f] = U8(s.ae8);
    b[0x20] = U8(g.bag);
    for (size_t k = 0; k < 3; ++k)
        for (size_t i = 0; i < kItems; ++i) {
            b[0x21 + k * 0x780 + i] = U8(s.count[k][i]);
            P16(b + 0x2a1 + k * 0x780 + 2 * i, s.order[k][i]);
        }
    b[0x16a1] = U8(g.party);
    for (size_t p = 0; p < 3; ++p) {
        for (size_t i = 0; i < 8; ++i) b[0x16a2 + p * 8 + i] = U8(g.party_slots[p * 8 + i]);
        std::copy(g.party_magic[p].begin(), g.party_magic[p].end(), b + 0x16c8 + p * 0x20);
        std::copy(g.party_ability[p].begin(), g.party_ability[p].end(), b + 0x1728 + p * 0x10);
    }
    for (size_t i = 0; i < 3; ++i) b[0x16c0 + i] = s.entry[i];
    for (size_t i = 0; i < 5; ++i) b[0x16c3 + i] = U8(g.fixed_stats[i]);
    for (size_t i = 0; i < 3; ++i) b[0x1758 + i] = g.job_open[i];
    for (int32_t i = 0; i < 24; ++i) SetMemberData(g.roster[static_cast<size_t>(i)], b, i * kMemberStep);
    P16(b + 0x2af9, s.map_name);  // (GetGameData reads it two bytes later)
    P16(b + 0x2bfa, s.map);
    b[0x2c0a] = U8(s.chara[2]);  // the hero's record: layer, x, y, direction
    b[0x2c12] = U8(s.chara[3]);
    b[0x2c1a] = U8(s.chara[4]);
    b[0x2c22] = U8(s.chara[6]);
    SaveData(s, b, 0x2c2a);
    P16(b + 0x3ad4, s.degeon[0]);
    b[0x3ad6] = U8(s.degeon[3]);
    b[0x3ad7] = U8(s.degeon[1]);
    b[0x3ad8] = U8(s.degeon[2]);
    b[0x3ad9] = U8(s.ad0);
    b[0x3ada] = 1;
    b[0x3adb] = U8(s.bgm_volume);
    b[0x3adc] = U8(s.se_volume);
    b[0x3add] = U8(s.w1a140);
    b[0x3ade] = U8(s.fix_screen);
    b[0x3adf] = U8(s.w1a144);
    int32_t t[6];
    h.Time(t);
    for (size_t i = 0; i < 6; ++i) b[0x3ae0 + i] = U8(t[i]);
    b[0x3b5b] = static_cast<uint8_t>(Sum(b, 0x3b5b));
}

// PARITY: VERIFIED GameClass::GetGameData(char *) @ 0x3f149c..0x3f1c8c (emu_save op 8)
bool GetGameData(Host &h, Game &s, const uint8_t *b) {
    ability::GameState &g = s.g;
    if (b[0] != 3 || b[0x3b5b] != Sum(b, 0x3b5b)) return false;
    s.play_ms = static_cast<int64_t>(S32(b + 3)) * 1000;
    for (size_t i = 0; i < 3; ++i) g.money[i] = S32(b + 7 + 4 * i);
    s.v.SetWord(fieldvar::kE464, S8(b[0x13]));
    s.w19fe4 = S8(b[0x14]);
    s.w1a170 = S16(b + 1);
    s.w1a178 = S16(b + 0x15);
    s.w1a174 = S16(b + 0x17);
    for (size_t i = 0; i < 5; ++i) s.config[i] = S8(b[0x19 + i]);
    s.bgm = S8(b[0x1e]);
    s.ae8 = S8(b[0x1f]);
    g.bag = S8(b[0x20]);
    for (size_t k = 0; k < 3; ++k)
        for (size_t i = 0; i < kItems; ++i) {
            s.count[k][i] = b[0x21 + k * 0x780 + i];
            s.order[k][i] = S16(b + 0x2a1 + k * 0x780 + 2 * i);
        }
    g.party = S8(b[0x16a1]);
    for (size_t p = 0; p < 3; ++p) {
        for (size_t i = 0; i < 8; ++i) g.party_slots[p * 8 + i] = S8(b[0x16a2 + p * 8 + i]);
        std::copy_n(b + 0x16c8 + p * 0x20, 0x20, g.party_magic[p].begin());
        std::copy_n(b + 0x1728 + p * 0x10, 0x10, g.party_ability[p].begin());
    }
    for (size_t i = 0; i < 3; ++i) s.entry[i] = b[0x16c0 + i];
    for (size_t i = 0; i < 5; ++i) g.fixed_stats[i] = b[0x16c3 + i];
    for (size_t i = 0; i < 3; ++i) g.job_open[i] = b[0x1758 + i];
    for (int32_t i = 0; i < 24; ++i) ReadMemberData(g, g.roster[static_cast<size_t>(i)], b, i * kMemberStep);
    s.map_name = S16(b + 0x2afb);  // (SetGameData writes it at 0x2af9: always 0 here)
    s.map = S16(b + 0x2bfa);
    s.chara[2] = b[0x2c0a];
    s.chara[3] = b[0x2c12];
    s.chara[4] = b[0x2c1a];
    s.chara[6] = b[0x2c22];
    LoadData(h, s, b, 0x2c2a);
    s.degeon = {S16(b + 0x3ad4), b[0x3ad7], b[0x3ad8], b[0x3ad6]};
    s.ad0 = b[0x3ad9];
    if (b[0x3ada] == 1) {
        s.bgm_volume = b[0x3adb];
        s.se_volume = b[0x3adc];
        s.w1a140 = b[0x3add];
        s.fix_screen = b[0x3ade];
        s.w1a144 = b[0x3adf];
        h.SetVolumes(s.bgm_volume, s.se_volume, s.fix_screen != 0);
    }
    return true;
}

// PARITY: VERIFIED GameClass::LoadSaveSlotInfo(int, char *) @ 0x3f1ea8..0x3f21a4 (emu_save op 9)
bool LoadSaveSlotInfo(Game &s, Slots &t, int32_t slot, const uint8_t *b) {
    SlotInfo &f = t.info[static_cast<size_t>(slot)];
    f.used = f.scenario = f.flags = f.w24 = 0;
    if (!b) return false;
    if (b[0] == 0) return true;
    if (b[0] != 3) return false;
    f.used = 1;
    f.scenario_max = b[0x14];
    int32_t last = std::min(std::max<int32_t>(b[0x13], b[0x14]), s.w19fdc - 1);
    // the last scenario up to it whose word has bit 4
    for (int32_t i = s.w19fdc - 1; i >= 0; --i)
        if (last >= i && (s.scenario_flags[i] & 0x10)) {
            last = i;
            break;
        }
    f.scenario = last;
    f.flags = S16(b + 1);
    f.w20 = S16(b + 0x15);
    f.w24 = S16(b + 0x17);
    f.seconds = S32(b + 3);
    f.money = S32(b + 7 + 4 * S8(b[0x20]));
    f.map_name = S16(b + 0x2af9);
    const uint8_t *ids = b + 0x16a2 + 8 * S8(b[0x16a1]);
    for (size_t i = 0; i < 8; ++i) {
        const int32_t id = S8(ids[i]);
        MemberImage &m = f.status[i];
        f.member[i] = id;
        m[0x30] = U8(id);
        if (id == -1) continue;
        const MemberImage &live = s.g.roster[static_cast<size_t>(id)];  // (its fixed data: +0x40..+0x4d, +0xbc)
        std::copy_n(&live[0x40], 14, &m[0x40]);
        std::copy_n(&live[0xbc], 4, &m[0xbc]);
        ReadMemberData(s.g, m, b, id * kMemberStep);
    }
    return true;
}

// PARITY: VERIFIED GameClass::LoadSaveSlotInfo(int) @ 0x3f1db0..0x3f1ea4 (emu_save op 10)
bool LoadSaveSlotInfo(Host &h, Game &s, Slots &t, int32_t slot) {
    const std::vector<uint8_t> b = Read(h, SlotPos(slot), slot > 14 ? kSuspendSize : kSlotSize);
    return LoadSaveSlotInfo(s, t, slot, b.data());
}

// PARITY: VERIFIED GameClass::LoadSaveInfo @ 0x3e0c3c..0x3e0df0 (emu_save op 11)
bool LoadSaveInfo(Host &h, Game &s, Slots &t) {
    InitSystemSaveBuffer(h, t.sys);
    if (t.sys.b[5] == 3) {
        for (int32_t i = 0; i < kSlots; ++i) LoadSaveSlotInfo(h, s, t, i);
        return true;
    }
    for (int32_t i = 0; i < kSlots; ++i) {  // a new file: every slot is empty
        SlotInfo &f = t.info[static_cast<size_t>(i)];
        f.used = f.scenario = f.flags = f.w24 = 0;
        const uint8_t zero = 0;
        h.WriteFile(SlotPos(i), &zero, 1);
    }
    t.sys.b[5] = 3;  // (it was not 3: the second test @ 0x3e0da0 is always true)
    t.sys.dirty = 1;
    return true;
}

// PARITY: VERIFIED GameClass::IsSaveEnable() @ 0x3e0e08..0x3e0f00 (emu_save op 12): any of the slots 0..14
bool IsSaveEnable(const Slots &t) {
    for (size_t i = 0; i < 15; ++i)
        if (t.info[i].used) return true;
    return false;
}

// PARITY: VERIFIED GameClass::IsSusupendSaveEnable() @ 0x3e0df0..0x3e0e08 (emu_save op 12)
bool IsSusupendSaveEnable(const Slots &t) { return t.info[kSuspendSlot].used != 0; }

// PARITY: VERIFIED GameClass::SaveGameData(int) @ 0x3eddd4..0x3edef0 (emu_save op 13)
bool SaveGameData(Host &h, Game &s, Slots &t, int32_t slot) {
    std::vector<uint8_t> b(kSlotSize);
    s.w1a170 &= ~1;
    s.w1a178 |= static_cast<int32_t>(1u << (s.w19fe0 & 31));
    SetGameData(h, s, b.data());
    if (!h.WriteFile(SlotPos(slot), b.data(), kSlotSize)) return false;
    if (slot != kSuspendSlot) Remember(t.sys, slot);
    LoadSaveSlotInfo(h, s, t, slot);
    return true;
}

// PARITY: VERIFIED GameClass::SwapSaveData(int, int) @ 0x3edef0..0x3ee09c (emu_save op 14)
bool SwapSaveData(Host &h, Game &s, Slots &t, int32_t a, int32_t b) {
    if (static_cast<uint32_t>(a | b) > 0xf) return false;
    const std::vector<uint8_t> x = Read(h, SlotPos(a), kSlotSize), y = Read(h, SlotPos(b), kSlotSize);
    h.WriteFile(SlotPos(a), y.data(), kSlotSize);
    h.WriteFile(SlotPos(b), x.data(), kSlotSize);
    LoadSaveSlotInfo(h, s, t, a);
    LoadSaveSlotInfo(h, s, t, b);
    return true;
}

// PARITY: VERIFIED GameClass::LoadGameData(int) @ 0x3ee09c..0x3ee190 (emu_save op 15)
bool LoadGameData(Host &h, Game &s, Slots &t, int32_t slot) {
    const std::vector<uint8_t> b = Read(h, SlotPos(slot), kSlotSize);
    if (!GetGameData(h, s, b.data())) return false;
    if (slot != kSuspendSlot) Remember(t.sys, slot);
    return true;
}

// PARITY: VERIFIED GameClass::SaveSuspendData @ 0x3f1c8c..0x3f1db0 (emu_save op 16)
bool SaveSuspendData(Host &h, Game &s) {
    std::vector<uint8_t> b(kSuspendSize);
    s.w1a170 &= ~1;
    s.w1a178 |= static_cast<int32_t>(1u << (s.w19fe0 & 31));
    SetGameData(h, s, b.data());
    SaveResumeData(s, b.data(), kSlotSize);
    b[0x5a9c] = static_cast<uint8_t>(Sum(b.data() + 1, 0x5a9b));  // (bytes 1..0x5a9b; nothing reads it)
    return h.WriteFile(SlotPos(kSuspendSlot), b.data(), kSuspendSize);
}

// PARITY: VERIFIED GameClass::LoadSuspendData @ 0x3ee190..0x3ee270 (emu_save op 17)
bool LoadSuspendData(Host &h, Game &s) {
    const std::vector<uint8_t> b = Read(h, SlotPos(kSuspendSlot), kSuspendSize);
    if (!GetGameData(h, s, b.data())) return false;
    LoadResumeData(s, b.data(), kSlotSize);
    return true;
}

// PARITY: VERIFIED GameClass::DeleteSaveData(int) @ 0x3ee270..0x3ee314 (emu_save op 18)
bool DeleteSaveData(Host &h, Slots &t, int32_t slot) {
    if (static_cast<uint32_t>(slot) > 0xf) return false;
    const uint8_t zero = 0;
    h.WriteFile(SlotPos(slot), &zero, 1);
    SlotInfo &f = t.info[static_cast<size_t>(slot)];
    f.used = f.scenario = f.flags = f.w24 = 0;
    return true;
}

// PARITY: VERIFIED GameClass::InitSystemSaveBuffer @ 0x3d9864..0x3d9934 (emu_save op 19)
void InitSystemSaveBuffer(Host &h, System &y) {
    if (y.loaded) return;
    const std::vector<uint8_t> b = Read(h, 0, 0x40);
    std::copy(b.begin(), b.end(), y.b.begin());
    y.loaded = true;
}

// PARITY: VERIFIED GameClass::FlushSystemSave @ 0x3d8590..0x3d8600 (emu_save op 20)
bool FlushSystemSave(Host &h, System &y) {
    if (!y.dirty) return true;
    if (!y.loaded || !h.WriteFile(0, y.b.data(), 0x40)) return false;
    y.dirty = 0;
    return true;
}

// PARITY: VERIFIED GameClass::Save(int, int) @ 0x3d9a04..0x3d9a9c (emu_save op 21)
bool Save(Host &h, System &y, int32_t pos, int32_t value) {
    if (pos > 0x3f) {
        const uint8_t v = U8(value);
        return h.WriteFile(pos, &v, 1);
    }
    uint8_t &b = y.b[static_cast<size_t>(pos)];
    if (b != U8(value)) b = U8(value), y.dirty = 1;
    return true;
}

// PARITY: VERIFIED GameClass::GetSystemSave(int) @ 0x3eaea8..0x3eaebc (emu_save op 21)
int32_t GetSystemSave(const System &y, int32_t pos) { return y.b[static_cast<size_t>(pos)]; }

}  // namespace ffd::game::savebin
