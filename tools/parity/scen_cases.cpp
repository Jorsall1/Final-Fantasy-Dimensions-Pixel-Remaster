// scen_cases.cpp -- the C++ side of tools/parity/emu_scen.py: runs the port's GameClass::LoadScenarioData
// (game/scenario_data.cpp, Milestone 88) on the cases the emulator also runs.
//
//   scen_cases [--canary] <cases.bin> <out.bin>
//       Each case (little endian): u32 n, u8 boot[n], u8 image[0x154] (GameClass+0x19fdc.. before the call).
//       Output per case: u8 image[0x154], s32 count, then tables 3..11 (count s32 each), u8 reader_set,
//       s32 reader_pos, s32 e470, s32 e474, s32 sprintf_arg.
//   scen_cases [--canary] --story <cases.bin> <out.bin>
//       SyncStory: each case s32 e464, 19fe0, 19fe4, 19fe8, the scripted +0x19fe8 LoadStoryGameData leaves.
//       Output per case: s32 19fe0, 19fe4, 19fe8, s32 sprintf (-1 none), s32 LoadStoryGameData calls.
#include <cstdio>
#include <cstring>
#include <vector>

#include "game/scenario_data.h"

namespace scen = ffd::game::scen;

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

void Put32(std::FILE *f, int32_t v) { std::fwrite(&v, 4, 1, f); }

}  // namespace

int main(int argc, char **argv) {
    int a = 1;
    if (a < argc && !std::strcmp(argv[a], "--canary")) {
        scen::g_scen_canary = true;
        ++a;
    }
    if (a < argc && !std::strcmp(argv[a], "--story")) {
        ++a;
        if (argc - a < 2) return 2;
        std::vector<uint8_t> in;
        if (!ReadFile(argv[a], &in)) return 2;
        std::FILE *out = std::fopen(argv[a + 1], "wb");
        if (!out) return 2;
        struct H final : scen::StoryHost {
            int32_t next = 0, sprintf_arg = -1, calls = 0;
            void Sprintf(int32_t s) override { sprintf_arg = s; }
            void LoadStoryGameData(scen::StoryWords &w) override {
                ++calls;
                w.g19fe8 = next;
            }
        };
        size_t n = 0;
        for (; n + 20 <= in.size(); n += 20) {
            int32_t v[5];
            std::memcpy(v, &in[n], 20);
            H h;
            h.next = v[4];
            scen::StoryWords w{v[1], v[2], v[3]};
            scen::SyncStory(h, v[0], w);
            const int32_t o[5] = {w.g19fe0, w.g19fe4, w.g19fe8, h.sprintf_arg, h.calls};
            std::fwrite(o, 4, 5, out);
        }
        std::fclose(out);
        return n == in.size() ? 0 : 5;
    }
    if (argc - a < 2) {
        std::fprintf(stderr, "usage: scen_cases [--canary] cases.bin out.bin\n");
        return 2;
    }
    std::vector<uint8_t> in;
    if (!ReadFile(argv[a], &in)) return 2;
    std::FILE *out = std::fopen(argv[a + 1], "wb");
    if (!out) return 2;
    size_t p = 0;
    int cases = 0;
    constexpr size_t kImage = scen::kEnd - scen::kBase;
    while (p + 4 <= in.size()) {
        uint32_t n = 0;
        std::memcpy(&n, &in[p], 4);
        p += 4;
        if (p + n + kImage > in.size()) return 5;
        std::vector<uint8_t> boot(in.begin() + static_cast<long>(p), in.begin() + static_cast<long>(p + n));
        p += n;
        scen::ScenarioData s;
        std::memcpy(s.m.data(), &in[p], kImage);
        p += kImage;
        scen::LoadScenarioData(s, boot.data());
        std::fwrite(s.m.data(), 1, kImage, out);
        const int32_t count = s.count();
        Put32(out, count);
        for (size_t k = 3; k < 12; ++k)
            for (int32_t i = 0; i < count; ++i) Put32(out, s.t[k][static_cast<size_t>(i)]);
        const uint8_t rs = s.reader_set ? 1 : 0;
        std::fwrite(&rs, 1, 1, out);
        Put32(out, s.reader_pos);
        Put32(out, s.field_e470);
        Put32(out, s.field_e474);
        Put32(out, s.sprintf_arg);
        ++cases;
    }
    std::fclose(out);
    std::printf("scen_cases: %d cases\n", cases);
    return p == in.size() ? 0 : 5;
}
