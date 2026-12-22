// member_cases.cpp -- the C++ side of tools/parity/emu_member.py: runs the
// port's game/member_ability.cpp on cases the emulator also runs.
//
//   member_cases --tables <boot_data.dat> <out.bin>
//       Tables::Parse, then the raw tables back to back:
//       magic, jobs, command, passive, items, magic_link (each u32 size + bytes).
//   member_cases --cases <boot_data.dat> <cases.bin> <out.bin>
//       Each case (little endian):
//         u32 op, s32 a1, a2, a3, s32 bag, u8 party_magic[3][32],
//         u8 party_ability[3][16], s32 learner_slot, u8 member[0x4c4],
//         u8 learner[0x4c4], s32 item_count[0x280], s32 item_order[0x280],
//         s32 menu_mode, s32 teleport, u8 list[0xf6c]
//       op 1 IsMagicLearn(a1)  2 InitMemberAbilitySlot(a1)  3 AddPassiveAbility(a1)
//          4 SetMemberPassiveAbility  5 SetMemberMgcLearnParam
//          6 MakeListToCommand(a1, a2, a3)  7 MakeList_Mgc(a1, a2)
//          8 AddMemberSlotAbility(a1)  9 SetJobStatus slot count  10 SetMemberEquipStatus prologue
//          (passives + command list)  11 SetMemberCommandAbility
//       Output per case: s32 ret, u8 member[0x4c4], u8 list[0xf6c].
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "game/member_ability.h"

namespace ab = ffd::game::ability;

namespace {

bool ReadFile(const char *path, std::vector<uint8_t> *out) {
    std::FILE *f = std::fopen(path, "rb");
    if (!f) return false;
    out->clear();
    uint8_t buf[65536];
    for (size_t n; (n = std::fread(buf, 1, sizeof buf, f)) > 0;) out->insert(out->end(), buf, buf + n);
    std::fclose(f);
    return true;
}

void PutBlob(std::FILE *f, const std::vector<uint8_t> &v) {
    const uint32_t n = static_cast<uint32_t>(v.size());
    std::fwrite(&n, 4, 1, f);
    if (n) std::fwrite(v.data(), 1, n, f);
}

struct Reader {
    const std::vector<uint8_t> &b;
    size_t p = 0;
    bool ok(size_t n) const { return p + n <= b.size(); }
    int32_t I32() {
        int32_t v = 0;
        std::memcpy(&v, &b[p], 4);
        p += 4;
        return v;
    }
    void Bytes(void *dst, size_t n) {
        std::memcpy(dst, &b[p], n);
        p += n;
    }
};

}  // namespace

int main(int argc, char **argv) {
    if (argc < 4) {
        std::fprintf(stderr, "usage: member_cases --tables boot out | --cases boot cases out\n");
        return 2;
    }
    std::vector<uint8_t> boot;
    if (!ReadFile(argv[2], &boot)) return 2;
    auto t = std::make_unique<ab::Tables>();
    std::string err;
    if (!t->Parse(boot, &err)) {
        std::fprintf(stderr, "parse: %s\n", err.c_str());
        return 3;
    }
    if (!std::strcmp(argv[1], "--tables")) {
        std::FILE *f = std::fopen(argv[3], "wb");
        if (!f) return 2;
        for (const auto *v : {&t->magic, &t->jobs, &t->command, &t->passive, &t->items, &t->magic_link}) PutBlob(f, *v);
        std::fclose(f);
        std::printf("tables: magic %d, jobs %d, command %d, passive %d\n", t->magic_count, t->job_count, t->command_count,
                    t->passive_count);
        return 0;
    }
    if (std::strcmp(argv[1], "--cases") || argc < 5) return 2;
    std::vector<uint8_t> in;
    if (!ReadFile(argv[3], &in)) return 2;
    std::FILE *out = std::fopen(argv[4], "wb");
    if (!out) return 2;
    Reader r{in};
    auto g = std::make_unique<ab::GameState>();
    g->t = t.get();
    constexpr size_t kCase = 4 * 5 + 96 + 48 + 4 + 2 * ab::kMemberSize + 8 * ab::kMaxItems + 8 + ab::GameState::kListSize;
    int cases = 0;
    while (r.ok(kCase)) {
        const int op = r.I32(), a1 = r.I32(), a2 = r.I32(), a3 = r.I32();
        g->bag = r.I32();
        for (auto &pm : g->party_magic) r.Bytes(pm.data(), pm.size());
        for (auto &pa : g->party_ability) r.Bytes(pa.data(), pa.size());
        const int slot = r.I32();
        ab::MemberImage m{}, learner{};
        r.Bytes(m.data(), m.size());
        r.Bytes(learner.data(), learner.size());
        for (auto &row : g->roster) row.fill(0);
        if (slot >= 0 && slot < ab::kRosterSize) g->roster[static_cast<size_t>(slot)] = learner;
        r.Bytes(g->item_count.data(), 4 * ab::kMaxItems);
        r.Bytes(g->item_order.data(), 4 * ab::kMaxItems);
        g->menu_mode = r.I32();
        g->teleport_enabled = r.I32() != 0;
        r.Bytes(g->list.data(), g->list.size());
        int32_t ret = 0;
        switch (op) {
            case 1: ret = ab::IsMagicLearn(*g, m, a1) ? 1 : 0; break;
            case 2: ab::InitMemberAbilitySlot(*g, m, a1 != 0); break;
            case 3: ab::AddPassiveAbility(*g, m, a1); break;
            case 4: ab::SetMemberPassiveAbility(*g, m); break;
            case 5: ab::SetMemberMgcLearnParam(*g, m); break;
            case 6: ret = ab::MakeListToCommand(*g, m, a1, a2 != 0, a3 != 0); break;
            case 7: ret = ab::MakeList_Mgc(*g, m, a1, a2 != 0); break;
            case 8: ret = ab::AddMemberSlotAbility(*g, m, a1) ? 1 : 0; break;
            case 9: ab::SetJobSlotCount(*g, m); break;
            case 10: ab::EquipStatusPassives(*g, m); break;
            case 11: ab::SetMemberCommandAbility(*g, m); break;
            default: return 4;
        }
        std::fwrite(&ret, 4, 1, out);
        std::fwrite(m.data(), 1, m.size(), out);
        std::fwrite(g->list.data(), 1, g->list.size(), out);
        ++cases;
    }
    std::fclose(out);
    std::printf("member_cases: %d cases\n", cases);
    return r.p == in.size() ? 0 : 5;
}
