// mapload_cases.cpp -- the port side of tools/parity/emu_mapload.py (Milestone 109): game/field_mapload.cpp and
// game/field_button.cpp.
//
// usage: mapload_cases [--canary] <cases.bin> <out.bin>   (LE int32 values; the layout is emu_mapload.py's gen)
//
// This software may be modified and distributed under the terms of the MIT license.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "game/field_button.h"
#include "game/field_mapload.h"

namespace fl = ffd::game::fieldmap;
namespace fb = ffd::game::fieldbtn;

namespace {

struct In {
    std::vector<int32_t> v;
    size_t p = 0;
    int32_t I() {
        if (p >= v.size()) {
            std::fprintf(stderr, "mapload_cases: input ends early\n");
            std::exit(3);
        }
        return v[p++];
    }
};

std::vector<int32_t> out;
void L(std::initializer_list<int32_t> x) { out.insert(out.end(), x); }

int32_t Hash(const char *s) {
    uint32_t h = 5381;
    for (; *s; ++s) h = h * 33u + static_cast<uint8_t>(*s);
    return static_cast<int32_t>(h);
}

// Every word in emu_mapload.py's WORDS order.
template <class F>
void Each(fl::Words &w, F f) {
    const auto b = [&f](uint8_t &x) {
        int32_t v = x;
        f(v);
        x = static_cast<uint8_t>(v);
    };
    const auto a = [&f](auto &arr) {
        for (int32_t &x : arr) f(x);
    };
    b(w.b5b0), b(w.b5b1), b(w.b5b2);
    f(w.b5b4), f(w.ac0), a(w.ad0), a(w.dab0), a(w.dc10), f(w.layers), a(w.dc48), f(w.dc58), f(w.dc5c), f(w.d9d78), f(w.fbd0);
    b(w.fc23);
    f(w.e464), f(w.e468), f(w.e46c), a(w.trigger), a(w.msg), a(w.f8ac), a(w.size), a(w.mode);
    b(w.c40);
    a(w.c44), a(w.fbb0), a(w.faa0), a(w.fb8c), f(w.event_count), f(w.common_count), f(w.g19fe0), f(w.g19fe4), f(w.g19fe8);
}

struct H final : fl::Host {
    fl::Words &w;
    int32_t size = 0, count = 0, found = 1, story = 0, member = 0, animator = 0;
    std::array<int32_t, 64> id{}, image{}, c4{}, c48{};
    std::array<int32_t, 16> res{};
    std::vector<uint8_t> data;  // the event the single-event kinds use
    explicit H(fl::Words &x) : w(x) {}
    uint8_t EventByte(int32_t, int32_t off) override { return data[static_cast<size_t>(off)]; }
    int32_t CharaId(int32_t k) override { return id[static_cast<size_t>(k)]; }
    void Sprintf(const char *fmt, std::initializer_list<int32_t> v) override {
        L({1000, Hash(fmt)});
        out.insert(out.end(), v);
    }
    int32_t Call(fl::Fn f, std::initializer_list<int32_t> args) override {
        const int32_t a0 = args.size() ? *args.begin() : 0;
        const size_t k = static_cast<size_t>(a0);
        switch (f) {
            case fl::kEventCount: return count;
            case fl::kPlayerAnimator: return animator;
            case fl::kReleaseImageInfo:
                image[k] = -1;
                c4[k] = -1;
                c48[k] &= ~0x8000;
                return 0;
            case fl::kResourceImage: return res[k];
            case fl::kClearResourceImage: res[k] = 0; return 0;
            default: break;
        }
        out.push_back(f);
        out.insert(out.end(), args);
        switch (f) {
            case fl::kReadMap: return found;
            case fl::kMapInfoSize: return size;
            case fl::kLoadStory: w.g19fe8 = story; return 1;
            case fl::kGetControlMemberPos: return member;
            case fl::kGetColor: return static_cast<int32_t>(0x1234567);
            default: return 0;
        }
    }
};

struct BH final : fb::Host {
    int32_t active = 0, width = 0;
    int32_t StringWidth(int32_t t) override {
        L({200, t});
        return width;
    }
    void NewButton(int32_t, int32_t id) override { L({201, id}); }
    void AddItem(int32_t i) override { L({202, i}); }
    void RemoveItem(int32_t i) override { L({203, i}); }
    bool IsActiveItem(int32_t i) override { return i == active; }
    void ResetSelectState() override { L({204}); }
};

// A sequence of ops on eight slots.
void RunButtons(In &in) {
    fb::Buttons b;
    BH h;
    for (fb::Button &k : b) {
        k.present = in.I() != 0;
        k.id = in.I();
        k.push = static_cast<uint8_t>(in.I()), k.sync = static_cast<uint8_t>(in.I());
        const bool owned = in.I() != 0;
        k.owned = k.present && owned;
    }
    for (int32_t n = in.I(); n-- > 0;) {
        const int32_t op = in.I();
        int32_t a[9];
        for (int32_t &x : a) x = in.I();
        h.active = a[8], h.width = in.I();
        if (op == 0) fb::AddScriptButton(h, b, a[0], a[1], a[2], a[3], a[4], a[5], a[6] != 0, a[7] != 0);
        else if (op == 1) fb::RemoveScriptButton(h, b, a[0]);
        else fb::ReleaseScriptButton(h, b);
        for (const fb::Button &k : b) {
            L({k.present, k.id, k.push, k.sync});
            if (k.present && k.wb0) L({k.visible, k.enabled, k.x, k.y, k.w, k.h, k.font, k.wb0, k.text});
        }
    }
}

void Run(In &in) {
    const int32_t kind = in.I();
    if (kind == 15) return RunButtons(in);
    fl::Words w;
    Each(w, [&in](int32_t &x) { x = in.I(); });
    std::vector<uint8_t> fc(0x200);
    for (uint8_t &x : fc) x = static_cast<uint8_t>(in.I());
    H h(w);
    for (auto &b : w.block) {
        b.resize(static_cast<size_t>(in.I()));
        for (uint8_t &x : b) x = static_cast<uint8_t>(in.I());
    }
    for (auto *a : {&h.id, &h.image, &h.c4, &h.c48})
        for (int32_t &x : *a) x = in.I();
    for (int32_t &x : h.res) x = in.I();
    h.data.resize(0x40);
    for (uint8_t &x : h.data) x = static_cast<uint8_t>(in.I());
    for (int32_t *p : {&h.size, &h.count, &h.found, &h.story, &h.member, &h.animator}) *p = in.I();
    int32_t a[6];
    for (int32_t &x : a) x = in.I();
    fl::Ctx c{h, w, fc.data()};
    bool loaded = false;
    switch (kind) {
        case 0:
            loaded = fl::LoadMap(c, a[0], a[1], a[2], a[3], a[4], a[5] != 0);
            L({loaded ? 1 : 0});
            break;
        case 1: fl::InitEventData(c, 0, a[5] != 0); break;
        case 2: fl::ReloadEventData(c, 0); break;
        case 3: fl::Initialize(c); break;
        case 4: fl::InitMapInfo(c); break;
        case 5: fl::Init3DData(c); break;
        case 6: fl::InitCharaAnime(c); break;
        case 7: fl::InitShadow(c); break;
        case 8: fl::ReleaseProcess(c); break;
        case 9: fl::ReleaseMap(c); break;
        case 10: fl::ReleaseEvent(c); break;
        case 11: fl::ReleaseCommonEvent(c); break;
        case 12: fl::ReleaseOfInit(c); break;
        case 13: fl::FieldSceneEnd(c); break;
        default: fl::ReleaseOfEnd(c); break;
    }
    Each(w, [](int32_t &x) { out.push_back(x); });
    for (auto *p : {&h.image, &h.c4, &h.c48}) out.insert(out.end(), p->begin(), p->end());
    out.insert(out.end(), h.res.begin(), h.res.end());
    if (kind != 0)
        for (const auto &b : w.block) out.insert(out.end(), b.begin(), b.end());
    if (loaded) {
        L({static_cast<int32_t>(w.block[fl::kChipTable].size()), static_cast<int32_t>(w.event.size())});
        for (const fl::Event &e : w.event) {
            L({e.common, e.wait[0], e.wait[1], e.wait[2], e.count});
            out.insert(out.end(), e.stack.begin(), e.stack.end());
        }
    }
}

}  // namespace

int main(int argc, char **argv) {
    int i = 1;
    if (i < argc && std::strcmp(argv[i], "--canary") == 0) fl::g_canary = fb::g_canary = true, ++i;
    if (argc - i != 2) return 2;
    std::FILE *f = std::fopen(argv[i], "rb");
    if (!f) return 2;
    std::FILE *g = std::fopen(argv[i + 1], "wb");
    if (!g) return 2;
    int32_t n = 0, len = 0;
    if (std::fread(&n, 4, 1, f) != 1) return 2;
    while (n-- > 0) {
        In in;
        if (std::fread(&len, 4, 1, f) != 1) return 2;
        in.v.resize(static_cast<size_t>(len));
        if (std::fread(in.v.data(), 4, in.v.size(), f) != in.v.size()) return 2;
        out.clear();
        Run(in);
        const int32_t m = static_cast<int32_t>(out.size());
        std::fwrite(&m, 4, 1, g);
        std::fwrite(out.data(), 4, out.size(), g);
    }
    std::fclose(f);
    return std::fclose(g) == 0 ? 0 : 2;
}
