// leaf_cases.cpp -- the port's side of tools/parity/emu_leaf.py (Milestone 118): the last seven functions that were never compared on
// their own.
//
// usage: leaf_cases <boot_data.dat> <in> <out> [--canary]
//   in: s32 op, s32 a, s32 b ...; out per case: s32 words, then bytes: u32 length + data
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "fs/battle_data.h"
#include "fs/event_data.h"
#include "game/member_ability.h"
#include "game/mtx_anm.h"

namespace {

std::vector<uint8_t> File(const char *path) {
    std::vector<uint8_t> b;
    if (std::FILE *f = std::fopen(path, "rb")) {
        uint8_t buf[65536];
        for (size_t n; (n = std::fread(buf, 1, sizeof buf, f)) > 0;) b.insert(b.end(), buf, buf + n);
        std::fclose(f);
    }
    return b;
}
void Put(std::FILE *f, const void *p, size_t n) {
    const uint32_t len = static_cast<uint32_t>(n);
    std::fwrite(&len, 4, 1, f);
    std::fwrite(p, 1, n, f);
}

}  // namespace

int main(int argc, char **argv) {
    if (argc < 4) return 2;
    const bool canary = argc > 4;
    namespace ab = ffd::game::ability;
    const std::vector<uint8_t> boot = File(argv[1]), in = File(argv[2]);
    ab::Tables t;
    std::string why;
    if (!t.Parse(boot, &why)) return 3;
    ffd::fs::LevelTable levels;
    levels.Load(t.levels);
    std::FILE *out = std::fopen(argv[3], "wb");
    if (!out) return 2;
    for (size_t at = 0; at + 12 <= in.size(); at += 12) {
        int32_t w[3];
        std::memcpy(w, &in[at], 12);
        float a, b;
        std::memcpy(&a, &w[1], 4);
        std::memcpy(&b, &w[2], 4);
        switch (w[0]) {
            case 0: {  // ReadLevelData: the bytes
                const std::vector<uint8_t> l = ab::ReadLevelData(boot);
                Put(out, l.data(), l.size() - (canary ? 1 : 0));
                break;
            }
            case 1: {  // the port's fields of a level's record
                const ffd::fs::LevelRecord &l = levels.Get(w[1]);
                const int64_t v[5] = {l.hp, l.mp, l.stat, l.exp, levels.max_level()};
                Put(out, v, sizeof v);
                break;
            }
            case 2: case 3: {  // a record's place, and the record (w[2]: the table has one)
                const int32_t id = w[1] + (canary ? 1 : 0);
                const int64_t o = w[0] == 2 ? ab::CommandAbilityOffset(id) : ab::EnemyOffset(id);
                Put(out, &o, sizeof o);
                if (w[2]) Put(out, w[0] == 2 ? ab::CommandAbilityRecord(t, id) : ab::EnemyRecord(t, id), w[0] == 2 ? 0x30 : 0x50);
                break;
            }
            case 4: {
                const char *s = ffd::fs::BootConditionName(canary ? w[1] & 7 : w[1]);
                Put(out, s, std::strlen(s));
                break;
            }
            case 5: case 6: {
                const float r = w[0] == 5 ? ffd::mtx::MathMinF(a, b) : canary ? (a < b ? b : a) : ffd::mtx::MathMaxF(a, b);
                Put(out, &r, 4);
                break;
            }
            default: return 4;
        }
    }
    return std::fclose(out) ? 2 : 0;
}
