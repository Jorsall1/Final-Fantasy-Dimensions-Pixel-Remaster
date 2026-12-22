// palette_cases.cpp -- the port side of tools/parity/emu_palette.py (Milestone 106): game/palette_ctrl.cpp and
// game/battle_palette.cpp.
//
// usage: palette_cases [--canary] <cases.bin> <out.bin>   (every value a LE int32; the layout is emu_palette.py's)
//
// This software may be modified and distributed under the terms of the MIT license.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "game/battle_palette.h"

namespace pal = ffd::game::pal;
namespace btl = ffd::game::btl;

namespace {

constexpr size_t kTexRec = 0x40, kObjRec = 0x100, kPartRec = 0x60;
constexpr uint64_t kBase = 0x10044d90, kObj = 0x60100000, kPart = 0x60200000, kList = 0x60300000;

struct In {
    std::vector<int32_t> v;
    size_t p = 0;
    int32_t I() {
        if (p >= v.size()) {
            std::fprintf(stderr, "palette_cases: input ends early\n");
            std::exit(3);
        }
        return v[p++];
    }
};

uint32_t Crc(uint32_t crc, const void *d, size_t n) {
    static uint32_t t[256];
    if (!t[1])
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = c & 1 ? 0xedb88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
    const uint8_t *p = static_cast<const uint8_t *>(d);
    crc = ~crc;
    for (size_t i = 0; i < n; ++i) crc = t[(crc ^ p[i]) & 0xff] ^ (crc >> 8);
    return ~crc;
}

struct H final : pal::Host {
    std::vector<pal::Tex> tex = std::vector<pal::Tex>(pal::kSlots);
    std::vector<int32_t> log;
    pal::Tex *GetTexture(int32_t id) override {
        return id < 0 || id >= pal::kSlots ? nullptr : &tex[static_cast<size_t>(id)];
    }
    void TexRelease(int32_t id) override {
        log.insert(log.end(), {1, id});
        *GetTexture(id) = pal::Tex{};
    }
    void LoadTexture(int32_t id, const char *name, bool icp) override {
        log.insert(log.end(), {icp ? 2 : 3, id * 1000 + static_cast<int32_t>(std::strlen(name))});
        GetTexture(id)->name = id + 1000;
    }
    void Memory(int32_t l) override { log.insert(log.end(), {4, l}); }
    void DbgFilter(int32_t id) override { log.insert(log.end(), {5, id}); }
};

void Put(uint8_t *p, const void *v, size_t n) { std::memcpy(p, v, n); }
template <typename T>
void Put(uint8_t *p, T v) {
    std::memcpy(p, &v, sizeof v);
}

}  // namespace

int main(int argc, char **argv) {
    bool canary = false;
    int a = 1;
    if (argc > 1 && std::string(argv[1]) == "--canary") canary = true, ++a;
    if (argc - a != 2) return 2;
    In in;
    std::FILE *f = std::fopen(argv[a], "rb");
    if (!f) return 2;
    std::fseek(f, 0, SEEK_END);
    in.v.resize(static_cast<size_t>(std::ftell(f)) / 4);
    std::fseek(f, 0, SEEK_SET);
    if (std::fread(in.v.data(), 4, in.v.size(), f) != in.v.size()) return 2;
    std::fclose(f);
    std::FILE *o = std::fopen(argv[a + 1], "wb");
    if (!o) return 2;
    const int32_t n = in.I();
    for (int32_t k = 0; k < n; ++k) {
        pal::Ctrl c;
        H h;
        const int32_t slots = in.I();
        for (int32_t i = 0; i < slots; ++i) {
            const size_t id = static_cast<size_t>(in.I());
            int32_t w[34], t[10];
            for (auto &x : w) x = in.I();
            for (auto &x : t) x = in.I();
            std::memcpy(static_cast<void *>(&c.w[id]), w, sizeof w);
            std::memcpy(static_cast<void *>(&h.tex[id]), t, sizeof t);
        }
        btl::Battle bt;
        bt.base = kBase;
        std::vector<uint8_t> obj(13 * kObjRec, 0), part(13 * 4 * kPartRec, 0), list(13 * 32, 0);
        bt.mem = {{kObj, obj.data(), obj.size()}, {kPart, part.data(), part.size()}, {kList, list.data(), list.size()}};
        const int32_t party = in.I();
        for (int i = 0; i < 13; ++i) {
            uint8_t *act = bt.Act(i);
            const size_t ui = static_cast<size_t>(i);
            act[0] = static_cast<uint8_t>(in.I());
            act[0x628] = static_cast<uint8_t>(in.I());
            act[0x62a] = static_cast<uint8_t>(in.I());
            for (size_t off : {0x14, 0xb4, 0xb8, 0xbc, 0xc0, 0x138, 0x140, 0x144, 0x14c, 0x1f8}) Put(act + off, in.I());
            Put(act + 0x648, kObj + ui * kObjRec);
            Put(&obj[ui * kObjRec + 0x98], kList + ui * 32);
            Put(&obj[ui * kObjRec + 0xa0], in.I());
            for (size_t j = 0; j < 4; ++j) {
                const size_t at = (ui * 4 + j) * kPartRec;
                Put(&list[ui * 32 + j * 8], kPart + at);
                Put(&part[at + 0x58], in.I());
            }
        }
        Put(&bt.b[0x7e9c], in.I());
        for (size_t i = 0; i < 12; ++i) Put(&bt.b[0x7ea0 + 8 * i], bt.ActPtr(in.I()));
        Put(&bt.b[0x81c0], in.I());
        for (size_t i = 0; i < 4; ++i) Put(&bt.b[0x81dc + 0x2c * i], in.I());
        btl::PalCtx p{bt, c, h};
        const int32_t ops = in.I();
        std::vector<int32_t> out;
        for (int32_t q = 0; q < ops; ++q) {
            const int32_t op = in.I();
            int32_t v[8];
            for (auto &x : v) x = in.I();
            int32_t r = 0;
            const auto act = [&](int32_t i) { return bt.Act(i); };
            switch (op) {
                case 0: pal::Init(c); break;
                case 1: pal::ReadResourceImageForPNG(c, h, "abc", v[0]); break;
                case 2: pal::DisposeImage(c, h, v[0]); break;
                case 3: pal::ReadResourceImageForICP(c, h, "abcde", v[0]); break;
                case 4: pal::InitPalChgWork(c, v[0]); break;
                case 5: pal::PaletteSync(c, h); break;
                case 6: r = pal::IsPaletteChange(c, v[0]); break;
                case 7: pal::SetPaletteChange(c, h, v[0], v[1], v[2], v[3], v[4], v[5] != 0); break;
                case 8: pal::SyncTextureColor(c, h, v[0]); break;
                case 9: r = pal::GetPaletteTime(c, v[0]); break;
                case 10: pal::ChangeOriginalPalette(c, v[0]); break;
                case 11: pal::PausePaletteChange(c, v[0]); break;
                case 12: pal::RestartPaletteChange(c, v[0]); break;
                case 13: pal::ResetPaletteChange(c, v[0]); break;
                case 14: pal::FlushPalette(c, v[0]); break;
                case 15: pal::SetOriginalPalette(c, h, v[0]); break;
                case 16: {
                    const pal::Env *e = pal::GetPaletteWork(c, v[0], v[1]);
                    r = e ? static_cast<int32_t>(reinterpret_cast<const uint8_t *>(e) -
                                                 reinterpret_cast<const uint8_t *>(c.w.data()))
                          : -1;
                    break;
                }
                case 17: pal::CreatePaletteFade(h, v[0], v[1], v[2], v[3]); break;
                case 18: pal::CreatePaletteMono(h, v[0], v[1], v[2], v[3]); break;
                case 19: pal::CreatePaletteEnvColor(h, v[0], v[1], v[2], v[3]); break;
                case 20: pal::SetPaletteColor(c, h, v[0], v[1], v[2], v[3], v[4], v[5]); break;
                case 21: pal::CreatePaletteChange(c, v[0], v[1]); break;
                case 22: pal::SetPaletteRotate(h, v[0], v[1]); break;
                case 23: r = pal::IsPaletteEventExec(c, v[0]); break;
                case 24: pal::SetPaletteEventAll(c, v[0], v[1], v[2], v[3], v[4], v[5], v[6] >> 1, v[6] & 1, v[7]); break;
                case 25: pal::SetPaletteEvent(c, v[0], v[1], v[2], v[3], v[4], v[5] != 0, v[6]); break;
                case 26: pal::ResetPaletteEvent(c, v[0]); break;
                case 27:
                    pal::PaletteExec(c, h);
                    if (canary) pal::PaletteExec(c, h);  // canary: the events step twice a tick
                    break;
                case 30: btl::SetStatusPal(p, act(v[0])); break;
                case 31: btl::SetPalRotate(p, act(v[0]), v[1], v[2]); break;
                case 32: btl::SetTargetPalNormal(p); break;
                case 33: btl::SetPaletteFade(p, act(v[0]), v[1]); break;
                case 34: btl::SetTargetPalFade(p, v[0]); break;
                case 35: btl::StartFlushPalette(p, act(v[0])); break;
                case 36: btl::BscSetPaletteNormal(p, v[0], party); break;
                case 37: btl::BscSetPaletteFade(p, v[0], v[1], v[2], v[3], v[4] != 0, party); break;
                case 38: btl::BscSetPaletteFade(p, act(v[0]), v[1], v[2], v[3], v[4] != 0); break;
                case 39: btl::SetBtlBgFadeEvent(p, v[0], v[1], v[2], v[3] != 0); break;
                case 40:
                    Put(&bt.b[0x154], v[0]);
                    btl::BgStatusFlash(p);
                    if (v[0] & 0xff) bt.b[0x20] = 1;
                    break;
                case 41: btl::StartFlushPalette(p, act(v[0])); break;  // ChrActionAttack's is the same loop
                case 42:
                case 43:
                case 44:
                case 45: {
                    uint8_t *ac = act(v[0]);
                    Put(ac + 0x514, v[1]);
                    int32_t parts = 0;
                    std::memcpy(&parts, &obj[static_cast<size_t>(v[0]) * kObjRec + 0xa0], 4);
                    for (int32_t j = 0; j < parts; ++j) {
                        int32_t id = 0;
                        std::memcpy(&id, &part[static_cast<size_t>(v[0] * 4 + j) * kPartRec + 0x58], 4);
                        if (op == 43) btl::PartPalette(p, ac, 2, id);
                        btl::PartPalette(p, ac, op == 42 ? 1 : op == 43 ? 3 : op == 44 ? 4 : 5, id);
                    }
                    break;
                }
                default: std::fprintf(stderr, "palette_cases: op %d\n", op); return 3;
            }
            out.push_back(r);
            out.push_back(static_cast<int32_t>(Crc(0, c.w.data(), sizeof c.w)));
            uint32_t tc = 0;
            for (const pal::Tex &t : h.tex) {
                uint8_t rec[kTexRec] = {};
                Put(rec + 4, t.name);
                Put(rec + 0x14, &t.env, sizeof t.env);
                tc = Crc(tc, rec, sizeof rec);
            }
            out.push_back(static_cast<int32_t>(tc));
            uint32_t ac = bt.b[0x20];
            for (int i = 0; i < 13; ++i) ac = ac * 31 + bt.Act(i)[0x62a];
            out.push_back(static_cast<int32_t>(ac));
            uint32_t lc = static_cast<uint32_t>(h.log.size());
            if (!h.log.empty()) lc = Crc(lc, h.log.data(), h.log.size() * 4);
            out.push_back(static_cast<int32_t>(lc));
            h.log.clear();
        }
        std::fwrite(out.data(), 4, out.size(), o);
    }
    std::fclose(o);
    return 0;
}
