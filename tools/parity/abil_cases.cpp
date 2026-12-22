// abil_cases.cpp -- the C++ side of tools/parity/emu_abil.py: runs the port's Ability page helpers
// (game/ability_slots.cpp, Milestone 88) on the cases the emulator also runs.
//
//   abil_cases [--canary] <boot_data.dat> <cases.bin> <out.bin>
//       Each case (little endian): s32 op, a1, a2, a3, a4, s32 keys[2] (KeyRepeat's answers), s32 widget, item, ac
//       (SetDialogSelectSE: [GameClass+0x4dee8] set, GetItem(1) set, its +0xac), s32 patches[3][3] (passive id,
//       byte offset, value; id -1 none), u8 member[0x4c4], u8 select_list[0x204], u8 bits[0x50] (GameClass+0x1856c),
//       s64 keys[0x80] (GameClass+0x185c0).
//       Output per case: s32 ret, u8 member[0x4c4], u8 select_list[0x204], u8 bits[0x50], s64 keys[0x80],
//       s32 key masks[2] (0 = not asked), s32 ac, s32 get_item calls.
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

}  // namespace

int main(int argc, char **argv) {
    int a = 1;
    if (a < argc && !std::strcmp(argv[a], "--canary")) {
        ab::g_slots_canary = true;
        ++a;
    }
    if (argc - a < 3) {
        std::fprintf(stderr, "usage: abil_cases [--canary] boot cases out\n");
        return 2;
    }
    std::vector<uint8_t> boot, in;
    if (!ReadFile(argv[a], &boot) || !ReadFile(argv[a + 1], &in)) return 2;
    auto t = std::make_unique<ab::Tables>();
    std::string err;
    if (!t->Parse(boot, &err)) {
        std::fprintf(stderr, "parse: %s\n", err.c_str());
        return 3;
    }
    std::FILE *out = std::fopen(argv[a + 2], "wb");
    if (!out) return 2;
    constexpr size_t kBits = 0x1856c - ab::GameState::kListBase;
    constexpr size_t kCase = 4 * (5 + 2 + 3 + 9) + ab::kMemberSize + 0x204 + 0x50 + 8 * 0x80;
    size_t p = 0;
    int cases = 0;
    auto g = std::make_unique<ab::GameState>();
    g->t = t.get();
    while (p + kCase <= in.size()) {
        int32_t v[19];
        std::memcpy(v, &in[p], sizeof v);
        p += sizeof v;
        ab::MemberImage m;
        std::memcpy(m.data(), &in[p], m.size());
        p += m.size();
        std::memcpy(g->select_list.data(), &in[p], 0x204);
        p += 0x204;
        std::memcpy(g->list.data() + kBits, &in[p], 0x50);
        p += 0x50;
        std::memcpy(g->select_keys.data(), &in[p], 8 * 0x80);
        p += 8 * 0x80;
        // the passive table patches (undone after the case)
        uint8_t saved[3] = {};
        for (int k = 0; k < 3; ++k) {
            const int32_t id = v[10 + 3 * k], off = v[11 + 3 * k];
            if (id < 0) continue;
            uint8_t &b = t->passive[static_cast<size_t>(id) * 0x30 + static_cast<size_t>(off)];
            saved[k] = b;
            b = static_cast<uint8_t>(v[12 + 3 * k]);
        }
        const int32_t op = v[0], a1 = v[1], a2 = v[2], a3 = v[3], a4 = v[4];
        int32_t masks[2] = {0, 0}, nkey = 0, ac = v[9], items = 0;
        int32_t ret = 0;
        switch (op) {
            case 1: ab::SortMemberSelectAbilityList(*g, m, a1); break;
            case 2: ab::MakeList_AbilitySetCheck(*g, m); break;
            case 3: ret = ab::IsAbilitySetCheck(*g, a1); break;
            case 4: ret = ab::IsSetMemberSlotAbility(*g, m, a1, a2); break;
            case 5: ret = ab::IsSetMemberSlotAbilityToUpper(*g, m, a1, a2); break;
            case 6: ret = ab::ReleaseMemberSlotAbility(*g, m, a1); break;
            case 7: ret = ab::IsEquipChangeAbility(*g, a1); break;
            case 8: ret = ab::CheckRemoveAbilityEquipChange(*g, m, a1, a2); break;
            case 9:
                ret = ab::MenuKeySelect(
                    [&](int32_t mask) {
                        const int32_t r = nkey < 2 ? v[5 + nkey] : 0;
                        if (nkey < 2) masks[nkey] = mask;
                        ++nkey;
                        return r;
                    },
                    a1, a2, a3, a4);
                break;
            case 10:
                ab::SetDialogSelectSE(v[7] != 0,
                                      [&]() -> int32_t * {
                                          ++items;
                                          return v[8] ? &ac : nullptr;
                                      },
                                      a1);
                break;
            default: return 4;
        }
        for (int k = 2; k >= 0; --k) {
            const int32_t id = v[10 + 3 * k], off = v[11 + 3 * k];
            if (id >= 0) t->passive[static_cast<size_t>(id) * 0x30 + static_cast<size_t>(off)] = saved[k];
        }
        std::fwrite(&ret, 4, 1, out);
        std::fwrite(m.data(), 1, m.size(), out);
        std::fwrite(g->select_list.data(), 1, 0x204, out);
        std::fwrite(g->list.data() + kBits, 1, 0x50, out);
        std::fwrite(g->select_keys.data(), 8, 0x80, out);
        std::fwrite(masks, 4, 2, out);
        std::fwrite(&ac, 4, 1, out);
        std::fwrite(&items, 4, 1, out);
        ++cases;
    }
    std::fclose(out);
    std::printf("abil_cases: %d cases\n", cases);
    return p == in.size() ? 0 : 5;
}
