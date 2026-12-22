// growth_cases.cpp -- the C++ side of tools/parity/emu_growth.py: runs the
// port's party-growth code (game/member_ability.cpp: SetJobStatus,
// SetMemberEquipStatus, AddExp, LevelUp, AddAp) on cases the emulator also runs.
//
//   growth_cases --tables <boot_data.dat> <out.bin>
//       Tables::Parse, then the raw item and level tables (u32 size + bytes each).
//   growth_cases --cases <boot_data.dat> <cases.bin> <out.bin>
//       Each case (little endian):
//         u32 op, s32 a1, a2, s32 bag, s32 party, s32 party_slots[24],
//         s32 money[3], u8 party_magic[3][32], u8 party_ability[3][16],
//         u8 job_open[4], s32 stat_base[8], s32 fixed_stats[5],
//         u8 roster[24][0x4c4], u8 list[0xf6c]
//       op 1 SetJobStatus(roster[a1], a2)  2 SetMemberEquipStatus(roster[a1])
//          3 AddExp(a1, a2)  4 LevelUp(a1)  5 AddAp(a1, a2)  6 CalcViewAtc(roster[a1])
//       Output per case: s32 ret, u8 roster[24][0x4c4], u8 list[0xf6c], s32 stat_base[8].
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
        std::fprintf(stderr, "usage: growth_cases --tables boot out | --cases boot cases out\n");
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
        PutBlob(f, t->items);
        PutBlob(f, t->levels);
        std::fclose(f);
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
    constexpr size_t kCase = 4 * 5 + 4 * 24 + 4 * 3 + 96 + 48 + 4 + 4 * 8 + 4 * 5 + ab::kRosterSize * ab::kMemberSize +
                             ab::GameState::kListSize;
    int cases = 0;
    while (r.ok(kCase)) {
        const int op = r.I32(), a1 = r.I32(), a2 = r.I32();
        g->bag = r.I32();
        g->party = r.I32();
        for (auto &v : g->party_slots) v = r.I32();
        for (auto &v : g->money) v = r.I32();
        for (auto &pm : g->party_magic) r.Bytes(pm.data(), pm.size());
        for (auto &pa : g->party_ability) r.Bytes(pa.data(), pa.size());
        r.Bytes(g->job_open.data(), g->job_open.size());
        for (auto &v : g->stat_base) v = r.I32();
        for (auto &v : g->fixed_stats) v = r.I32();
        for (auto &row : g->roster) r.Bytes(row.data(), row.size());
        r.Bytes(g->list.data(), g->list.size());
        int32_t ret = 0;
        switch (op) {
            case 1: ab::SetJobStatus(*g, g->roster[static_cast<size_t>(a1)], a2 != 0); break;
            case 2: ab::SetMemberEquipStatus(*g, g->roster[static_cast<size_t>(a1)]); break;
            case 3: ab::AddExp(*g, a1, a2); break;
            case 4: ret = ab::LevelUp(*g, a1) ? 1 : 0; break;
            case 5: ret = ab::AddAp(*g, a1, a2) ? 1 : 0; break;
            case 6: ret = ab::CalcViewAtc(g->roster[static_cast<size_t>(a1)]); break;
            default: return 4;
        }
        std::fwrite(&ret, 4, 1, out);
        for (const auto &row : g->roster) std::fwrite(row.data(), 1, row.size(), out);
        std::fwrite(g->list.data(), 1, g->list.size(), out);
        for (int32_t v : g->stat_base) std::fwrite(&v, 4, 1, out);
        ++cases;
    }
    std::fclose(out);
    std::printf("growth_cases: %d cases\n", cases);
    return r.p == in.size() ? 0 : 5;
}
