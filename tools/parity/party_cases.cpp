// party_cases.cpp -- the C++ side of tools/parity/emu_party.py (Milestone 59):
// runs the port's party table functions (game/field_party.cpp) on cases the
// emulator also runs.
//
//   party_cases [--canary] <cases.bin> <out.bin>
//       Each case (little endian):
//         u32 op, s32 a1, a2, a3, s32 party, s32 slots[24], u8 entry[4],
//         per member (24): s32 hp (+0x118), u32 cond (+0x120), s32 row (+0x134)
//       Output per case: s32 ret, s32 party, s32 slots[24], u8 entry[4],
//         the 24 x (hp, cond, row), s32 ncalls, s32 calls[16] (SetControlMember
//         pos -> 100 + pos; EntryError -> 0x40000000 | (member & 0xffffff) << 1 | entry).
//       --canary: a deliberately broken port (SetPartyMember(slot, member, row)
//         stores row ^ 1) that must produce mismatches.
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "game/field_party.h"

namespace pt = ffd::game::party;

namespace {

constexpr int kCalls = 16;

struct Image {
    std::array<int32_t, pt::kMembers> hp{}, row{};
    std::array<uint32_t, pt::kMembers> cond{};
};

struct Host : pt::Members {
    Image *im = nullptr;
    std::vector<int32_t> calls;
    static size_t I(int32_t id) { return static_cast<size_t>(id); }
    int32_t Row(int32_t id) const override { return im->row[I(id)]; }
    void SetRow(int32_t id, int32_t v) override { im->row[I(id)] = v; }
    uint32_t Cond(int32_t id) const override { return im->cond[I(id)]; }
    void SetCond(int32_t id, uint32_t v) override { im->cond[I(id)] = v; }
    int32_t Hp(int32_t id) const override { return im->hp[I(id)]; }
    void SetHp(int32_t id, int32_t v) override { im->hp[I(id)] = v; }
    void SetControlMember(int32_t pos) override { calls.push_back(100 + pos); }
    void EntryError(int32_t member, bool entry) override { calls.push_back(static_cast<int32_t>(0x40000000u | ((static_cast<uint32_t>(member) & 0xffffffu) << 1) | (entry ? 1u : 0u))); }
};

bool ReadFile(const char *path, std::vector<uint8_t> *out) {
    std::FILE *f = std::fopen(path, "rb");
    if (!f) return false;
    out->clear();
    uint8_t buf[65536];
    for (size_t n; (n = std::fread(buf, 1, sizeof buf, f)) > 0;) out->insert(out->end(), buf, buf + n);
    std::fclose(f);
    return true;
}

int32_t I32(const std::vector<uint8_t> &b, size_t &p) {
    int32_t v;
    std::memcpy(&v, &b[p], 4);
    p += 4;
    return v;
}

void Put(std::vector<uint8_t> &o, int32_t v) {
    uint8_t t[4];
    std::memcpy(t, &v, 4);
    o.insert(o.end(), t, t + 4);
}

}  // namespace

int main(int argc, char **argv) {
    int ai = 1;
    const bool canary = argc > 1 && std::strcmp(argv[1], "--canary") == 0;
    if (canary) ++ai;
    if (argc - ai != 2) {
        std::fprintf(stderr, "usage: party_cases [--canary] <cases.bin> <out.bin>\n");
        return 2;
    }
    std::vector<uint8_t> in;
    if (!ReadFile(argv[ai], &in)) return 2;
    constexpr size_t kRec = 4 * 5 + 4 * 24 + 4 + 12 * pt::kMembers;
    std::vector<uint8_t> out;
    for (size_t p = 0; p + kRec <= in.size();) {
        const int32_t op = I32(in, p), a1 = I32(in, p), a2 = I32(in, p), a3 = I32(in, p);
        int32_t party = I32(in, p);
        std::array<int32_t, 24> slots{};
        for (int32_t &s : slots) s = I32(in, p);
        std::array<uint8_t, 4> entry{};
        std::memcpy(entry.data(), &in[p], 4);
        p += 4;
        Image im;
        for (int k = 0; k < pt::kMembers; ++k) {
            im.hp[static_cast<size_t>(k)] = I32(in, p);
            im.cond[static_cast<size_t>(k)] = static_cast<uint32_t>(I32(in, p));
            im.row[static_cast<size_t>(k)] = I32(in, p);
        }
        const pt::Table t{&party, slots.data(), entry.data()};
        Host h;
        h.im = &im;
        int32_t ret = 0;
        switch (op) {
            case 1: ret = pt::GetPartyMemberID(t, a1); break;
            case 2: pt::SetPartyMemberID(t, a1, a2); break;
            case 3: ret = pt::GetUsePartyNumber(t); break;
            case 4: pt::SetUsePartyNumber(t, a1); break;
            case 5: ret = pt::GetPartyMemberData(t, a1); break;
            case 6: ret = pt::GetControlMemberPos(t); break;
            case 7: ret = pt::GetMemberNo(t, a1); break;
            case 8: pt::InitEntryPartyMember(t); break;
            case 9: pt::AddEntryPartyMember(t, h, a1); break;
            case 10: pt::SetEntryPartyMember(t, h, a1, a2 != 0); break;
            case 11: pt::SwapPartyMember(t, h, a1, a2); break;
            case 12: pt::RemovePartyMember(t, h, a1); break;
            case 13: pt::SetPartyMember(t, h, a1, a2); break;
            case 14: pt::SetPartyMember(t, h, a1, a2, canary ? (a3 ^ 1) : a3); break;
            case 15: ret = pt::GetPartyMemberFormation(t, h, a1); break;
            case 16: ret = pt::IsMemberExist(t, a1) ? 1 : 0; break;
            case 17: ret = pt::GetMemberPosition(t, a1); break;
            case 18: ret = pt::GetPartyEmptyPosition(t); break;
            case 19: pt::PartyMemberAway(t, h); break;
            case 20: ret = pt::IsMemberCondition(h, a1, static_cast<uint32_t>(a2)) ? 1 : 0; break;
            case 21: pt::SetMemberCondition(h, a1, static_cast<uint32_t>(a2), a3 != 0); break;
            default: std::fprintf(stderr, "party_cases: bad op %d\n", op); return 2;
        }
        Put(out, ret);
        Put(out, party);
        for (int32_t s : slots) Put(out, s);
        out.insert(out.end(), entry.begin(), entry.end());
        for (int k = 0; k < pt::kMembers; ++k) {
            Put(out, im.hp[static_cast<size_t>(k)]);
            Put(out, static_cast<int32_t>(im.cond[static_cast<size_t>(k)]));
            Put(out, im.row[static_cast<size_t>(k)]);
        }
        Put(out, static_cast<int32_t>(h.calls.size()));
        for (int k = 0; k < kCalls; ++k) Put(out, k < static_cast<int>(h.calls.size()) ? h.calls[static_cast<size_t>(k)] : 0);
    }
    std::FILE *f = std::fopen(argv[ai + 1], "wb");
    if (!f) return 2;
    std::fwrite(out.data(), 1, out.size(), f);
    std::fclose(f);
    return 0;
}
