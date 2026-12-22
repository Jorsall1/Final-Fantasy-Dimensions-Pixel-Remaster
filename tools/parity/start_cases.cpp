// start_cases.cpp -- the C++ side of tools/parity/emu_start.py: runs the port's new-game member code
// (game/start_data.cpp, Milestone 89: GameClass::ReadStartData, GameClass::InitGameData's GameState part) on the cases
// the emulator also runs.
//
//   start_cases --levels <boot_data.dat>            prints the level table's record count and the job count
//   start_cases [--canary] <boot_data.dat> <cases.bin> <out.bin>
//       Each case (little endian): s32 op (1 ReadStartData, 2 InitGameData, 3 AddJp(start_member,
//       party1_member)), s32 level_cap, job_level_cap,
//       start_member, party1_member, party_word, bag_word, member_count, then the GameState: s32 bag, party,
//       party_slots[24], money[3], u8 party_magic[3][32], party_ability[3][16], job_open[4], s32 stat_base[8],
//       fixed_stats[5], u8 roster[24][0x4c4], list[GameState::kListSize]; u8 names[24][0x30]; u32 file size
//       (0xffffffff: LoadFile returned NULL) + the bytes.
//       Output per case: s32 ret, member_count, bag, party, party_slots[24], money[3], u8 party_magic, party_ability,
//       job_open[4], s32 stat_base[8], fixed_stats[5], u8 roster, list, s32 SetControlMember calls, last pos.
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "game/start_data.h"

namespace ab = ffd::game::ability;
namespace st = ffd::game::start;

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

void Put(std::FILE *f, int32_t v) { std::fwrite(&v, 4, 1, f); }

// (emu_start.py WORDS)
constexpr uint32_t kWords[][2] = {{0x169cc, 4}, {0x1a130, 0x30}, {0x1a170, 0xc}, {0x21420, 4}, {0x2172c, 3},
                                  {0x21734, 0x3c00}, {0x25348, 0x10}, {0x3447c, 4}, {0x34730, 8}, {0x42ce0, 4},
                                  {0x43534, 4}, {0x4bbb5, 1}, {0x350d0, 1}, {0x350d0 + 0xc70, 0x14}};

}  // namespace

int main(int argc, char **argv) {
    int a = 1;
    if (a < argc && !std::strcmp(argv[a], "--canary")) {
        st::g_start_canary = true;
        ++a;
    }
    const bool levels = a < argc && !std::strcmp(argv[a], "--levels");
    if (levels) ++a;
    if (argc - a < (levels ? 1 : 3)) {
        std::fprintf(stderr, "usage: start_cases [--canary] boot cases out | --levels boot\n");
        return 2;
    }
    std::vector<uint8_t> boot, in;
    if (!ReadFile(argv[a], &boot)) return 2;
    auto t = std::make_unique<ab::Tables>();
    std::string err;
    if (!t->Parse(boot, &err)) {
        std::fprintf(stderr, "parse: %s\n", err.c_str());
        return 3;
    }
    if (levels) {
        std::printf("%zu %d\n", t->levels.size() / 9, t->job_count);
        return 0;
    }
    if (!ReadFile(argv[a + 1], &in)) return 2;
    std::FILE *out = std::fopen(argv[a + 2], "wb");
    if (!out) return 2;
    Reader r{in};
    auto g = std::make_unique<ab::GameState>();
    g->t = t.get();
    constexpr size_t kHead = 4 * 8 + 4 * 2 + 4 * 24 + 4 * 3 + 96 + 48 + 4 + 4 * 8 + 4 * 5 +
                             ab::kRosterSize * ab::kMemberSize + ab::GameState::kListSize + 24 * 0x30 + 4;
    int cases = 0;
    while (r.ok(kHead)) {
        const int op = r.I32();
        st::StartWords w;
        w.level_cap = r.I32();
        w.job_level_cap = static_cast<uint8_t>(r.I32());
        w.start_member = r.I32();
        w.party1_member = r.I32();
        w.party = r.I32();
        w.bag = r.I32();
        g->member_count = r.I32();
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
        std::vector<std::string> names(24);
        for (auto &n : names) {
            char buf[0x30];
            r.Bytes(buf, sizeof buf);
            n.assign(buf, strnlen(buf, sizeof buf));
        }
        const uint32_t size = static_cast<uint32_t>(r.I32());
        std::vector<uint8_t> file;
        if (size != 0xffffffffu) {
            if (!r.ok(size)) return 4;
            file.resize(size + 16);  // (emu_core's LoadFile hook pads 16 zero bytes)
            r.Bytes(file.data(), size);
        }
        if (!r.ok(4)) return 4;
        const uint8_t fbyte = static_cast<uint8_t>(r.I32());
        st::GameWords gw;
        for (const auto &x : kWords) {
            if (!r.ok(x[1])) return 4;
            r.Bytes(gw.At(x[0]), x[1]);
        }
        gw.SetI64(0x25338, 0);
        gw.SetI64(0x25340, 0);
        std::vector<int32_t> vol, fix;
        st::NewGameHost host{[&vol](int32_t v) { vol.push_back(v); }, [&fix](bool on) { fix.push_back(on ? 1 : 0); }};
        int32_t ret = 0, calls = 0, last = -99;
        st::RosterMembers mem(*g);
        mem.control = [&](int32_t pos) {
            ++calls;
            last = pos;
        };
        if (op == 1) {
            ret = st::ReadStartData(*g, w, size == 0xffffffffu ? nullptr : file.data(), size, names) ? 1 : 0;
        } else if (op == 2) {
            st::InitGameData(*g, w, mem);
            st::InitGameDataWords(gw, w, fbyte, host);
        } else if (op == 3) {
            ret = st::AddJp(*g, w.start_member, w.party1_member) ? 1 : 0;
        } else {
            return 4;
        }
        Put(out, ret);
        Put(out, g->member_count);
        Put(out, g->bag);
        Put(out, g->party);
        for (int32_t v : g->party_slots) Put(out, v);
        for (int32_t v : g->money) Put(out, v);
        for (auto &pm : g->party_magic) std::fwrite(pm.data(), 1, pm.size(), out);
        for (auto &pa : g->party_ability) std::fwrite(pa.data(), 1, pa.size(), out);
        std::fwrite(g->job_open.data(), 1, g->job_open.size(), out);
        for (int32_t v : g->stat_base) Put(out, v);
        for (int32_t v : g->fixed_stats) Put(out, v);
        for (const auto &row : g->roster) std::fwrite(row.data(), 1, row.size(), out);
        std::fwrite(g->list.data(), 1, g->list.size(), out);
        Put(out, calls);
        Put(out, last);
        for (const auto &x : kWords) std::fwrite(gw.At(x[0]), 1, x[1], out);
        for (uint32_t o : {0x25338u, 0x25340u}) {
            const int64_t v = gw.I64(o);
            std::fwrite(&v, 8, 1, out);
        }
        Put(out, static_cast<int32_t>(vol.size()));
        Put(out, vol.size() > 0 ? vol[0] : 0);
        Put(out, vol.size() > 1 ? vol[1] : 0);
        Put(out, static_cast<int32_t>(fix.size()));
        Put(out, fix.empty() ? 0 : fix[0]);
        ++cases;
    }
    std::fclose(out);
    std::printf("start_cases: %d cases\n", cases);
    return r.p == in.size() ? 0 : 5;
}
