// page_cases.cpp -- the port side of tools/parity/emu_page.py (Milestone 109): game/menu_page.cpp and
// game/menu_worldmap.cpp.
//
// usage: page_cases [--canary] <cases.bin> <out.bin>   (LE int32 values; the layout is emu_page.py's gen)
//
// This software may be modified and distributed under the terms of the MIT license.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "game/menu_page.h"
#include "game/menu_worldmap.h"

namespace mc = ffd::game::menucls;
namespace ab = ffd::game::ability;

namespace {

struct In {
    std::vector<int32_t> v;
    size_t p = 0;
    int32_t I() {
        if (p >= v.size()) {
            std::fprintf(stderr, "page_cases: input ends early\n");
            std::exit(3);
        }
        return v[p++];
    }
    float F() {
        const int32_t i = I();
        float f;
        std::memcpy(&f, &i, 4);
        return f;
    }
    void Bytes(std::vector<uint8_t> *b, size_t n) {
        b->resize(n);
        for (uint8_t &x : *b) x = static_cast<uint8_t>(I());
    }
};

std::vector<int32_t> out;
void L(std::initializer_list<int32_t> x) { out.insert(out.end(), x); }
int32_t Bits(float f) {
    int32_t v;
    std::memcpy(&v, &f, 4);
    return v;
}
int32_t Hash(const char *s) {
    uint32_t h = 5381;
    for (; *s; ++s) h = h * 33u + static_cast<uint8_t>(*s);
    return static_cast<int32_t>(h);
}

constexpr size_t kRv = 24, kFv = 16;

struct H final : mc::Host, mc::WorldHost {
    mc::WorldMap *w = nullptr;
    std::array<int32_t, kRv> rv{};
    std::array<float, kFv> fv{};
    size_t ri = 0, fi = 0;
    std::vector<std::vector<uint8_t>> ev;
    std::vector<int32_t> appears, cell;
    int32_t map_w = 0, map_h = 0, img_on = 0, img_w = 0, img_h = 0;
    Touch touch;
    int32_t Rv() { return rv[ri++ % kRv]; }
    int32_t Call(mc::Fn f, std::initializer_list<int32_t> a) override {
        out.push_back(f);
        out.insert(out.end(), a);
        switch (f) {
            case mc::kKeyTrigger: case mc::kKeyRepeat: case mc::kGetDialogResult: case mc::kIsReserveTrack:
            case mc::kGetReserveSoundID: case mc::kIsPaymentItemEnable: case mc::kIsNoPaymentUseChipTuneBGM:
            case mc::kSaveSuspendData: case mc::kCheckMemory: case mc::kReadPlayerJobModel: case mc::kGetLayoutDataParam:
                return Rv();
            case mc::kWorldListSelect:  // (SetFirstSelectID is the widget layer's: the harness stores +0xf8 on both sides)
                w->lf8 = *a.begin();
                return 0;
            default: return 0;
        }
    }
    float CallF(mc::Fn f, std::initializer_list<int32_t> a, float *y) override {
        out.push_back(f);
        out.insert(out.end(), a);
        const float x = fv[fi++ % kFv];
        if (y) *y = fv[fi++ % kFv];
        return x;
    }
    void Sprintf(const char *fmt, std::initializer_list<int32_t> v) override {
        L({1000, Hash(fmt)});
        out.insert(out.end(), v);
    }
    bool ImageSize(int32_t *a, int32_t *b) override {
        *a = img_w, *b = img_h;
        return img_on != 0;
    }
    int32_t EventCount() override { return static_cast<int32_t>(ev.size()); }
    const uint8_t *EventData(int32_t i) override { return ev[static_cast<size_t>(i)].data(); }
    bool EventAppears(int32_t i) override { return (appears[static_cast<size_t>(i)] & 1) != 0; }
    void EventCell(const uint8_t *d, int32_t *x, int32_t *y) override {
        for (size_t i = 0; i < ev.size(); ++i)
            if (ev[i].data() == d) *x = cell[i] & 0xff, *y = cell[i] >> 8 & 0xff;
    }
    void MapSize(int32_t *a, int32_t *b) override { *a = map_w, *b = map_h; }
    Touch GetTouch() override { return touch; }
};

struct Names final : mc::MemberNames {
    std::string Name() override { return "NAME"; }
    std::string JobName(int32_t j) override { return "J" + std::to_string(j); }
    std::string System(int32_t n) override {
        char b[16];
        std::snprintf(b, sizeof b, "m%x", static_cast<unsigned>(n));
        return b;
    }
};

bool Skip(size_t o) { return (o >= 0x748 && o < 0x808) || (o >= 0xc10 && o < 0xc28) || o >= 0xc28; }

void Run(In &in) {
    auto g = std::make_unique<ab::GameState>();
    auto t = std::make_unique<ab::Tables>();
    g->t = t.get();
    mc::Menu menu;
    for (size_t o = 0; o < 0xc10; o += 4)
        if (!Skip(o)) mc::SetI32(menu.m, o, in.I());
    for (size_t i = 0; i < 24; ++i) menu.m[0x748 + 8 * i] = static_cast<uint8_t>(i + 1);
    menu.m[0xc20] = static_cast<uint8_t>(in.I());
    for (int32_t &x : menu.config) x = in.I();
    for (auto &x : menu.choice) {
        x.on = static_cast<uint8_t>(in.I());
        x.b12 = static_cast<uint8_t>(in.I());
        x.w74 = in.I();
        x.wa8 = in.I();
    }
    menu.g104 = in.I();
    menu.help_columns = in.I();
    for (int32_t &x : menu.help_lines) x = in.I();
    t->items.assign(0x280 * 0x60, 0);
    std::array<int32_t, 6> ids{};
    for (int32_t &id : ids) {
        id = in.I();
        for (size_t k = 0; k < 0x60; ++k) t->items[static_cast<size_t>(id) * 0x60 + k] = static_cast<uint8_t>(in.I());
    }
    for (size_t i = 0; i < 64; ++i) g->item_order[i] = in.I();
    for (const int32_t id : ids) g->item_count[static_cast<size_t>(id)] = in.I();
    g->member_count = in.I();
    g->shop[0] = in.I();
    in.Bytes(&t->jobs, static_cast<size_t>(in.I()) * 0x98);
    std::vector<uint8_t> member;
    in.Bytes(&member, 0x4c4);
    const int32_t njob = static_cast<int32_t>(t->jobs.size() / 0x98);
    in.Bytes(&t->levels, 9 * 101 + 2);
    H h;
    h.map_w = in.I(), h.map_h = in.I();
    const int32_t events = in.I();
    for (int32_t i = 0; i < events; ++i) {
        std::vector<uint8_t> d;
        in.Bytes(&d, 0x40);
        h.ev.push_back(d);
        h.appears.push_back(in.I());
        h.cell.push_back(in.I());
    }
    mc::WorldMap w;
    h.w = &w;
    mc::InitWorldMap(w);
    mc::Ctx c{menu, *g, h};
    for (int32_t n = in.I(); n-- > 0;) {
        const int32_t op = in.I();
        int32_t a[4];
        for (int32_t &x : a) x = in.I();
        for (int32_t k = in.I(); k-- > 0;) {
            const size_t o = static_cast<size_t>(in.I());
            mc::SetI32(menu.m, o, in.I());
        }
        for (int32_t &x : h.rv) x = in.I();
        for (float &x : h.fv) x = in.F();
        h.ri = h.fi = 0;
        mc::Widget &cw = menu.widget[3];
        cw.w40 = in.I(), cw.w44 = in.I(), cw.w48 = in.I();
        for (auto &x : w.w) x.w40 = in.I(), x.w44 = in.I(), x.w48 = in.I(), x.b18 = static_cast<uint8_t>(in.I());
        h.img_on = in.I(), h.img_w = in.I(), h.img_h = in.I();
        h.touch.n = in.I();
        for (uint8_t *x : {&h.touch.b4, &h.touch.b5, &h.touch.b6, &h.touch.b10, &h.touch.b14}) *x = static_cast<uint8_t>(in.I());
        menu.touch10 = h.touch.b10;
        if (const int32_t poke = in.I()) {  // the picture moved / zoomed
            (void)poke;
            for (float *x : {&w.pos[0], &w.pos[1], &w.zoom[0], &w.zoom[1], &w.target[0], &w.target[1]}) *x = in.F();
        }
        const int32_t scroll[6] = {in.I(), in.I(), in.I(), in.I(), in.I(), in.I()};
        if (w.list) {  // (the list widget's own words: it scrolls by itself)
            w.le8 = scroll[0], w.lf8 = scroll[1];
            std::memcpy(w.lec, &scroll[2], 8);
            std::memcpy(w.l50, &scroll[4], 8);
            const int32_t rows = static_cast<int32_t>(w.rows.size());
            if (rows == 0) w.w[1].w40 = 0;
            else w.w[1].w48 %= rows;
        }
        int32_t r = 0;
        const bool b = (a[3] & 1) != 0;
        switch (op) {
            case 0: mc::ConfigFunc(c); break;
            case 1: mc::SuspendFunc(c); break;
            case 2: r = mc::HelpFunc(c); break;
            case 3: r = mc::HelpFuncColumn(c); break;
            case 4: r = mc::HelpFuncPage(c); break;
            case 5: r = mc::HelpFuncPageReturn(c); break;
            case 6: r = mc::HelpFuncStart(c); break;
            case 7: mc::SetHelp(c, a[0], a[1], a[2], b); break;
            case 8: mc::SetHelp(c); break;
            case 9: mc::SetHelpDialog(c, a[0], a[1], b); break;
            case 10: mc::SetHelpDialog(c); break;
            case 11: mc::InitHelpReturn(c); break;
            case 12: mc::CreateMemoryList(c); break;
            case 13: mc::UpdateMemoryParam(c); break;
            case 14: mc::InitMemoryEditInfo(c); break;
            case 15: mc::SetMemoryEditDialogConfirm(c); break;
            case 16: r = mc::GetItemMemoryParam(c, ids[static_cast<size_t>(a[0] & 0xffff) % 6]); break;
            case 17: r = mc::ShopItemDetailFunc(c, a[1] ? a[2] : ids[static_cast<size_t>(a[0] & 0xffff) % 6]); break;
            case 18:
                r = mc::IsItemDetailEnable(
                    a[1] ? nullptr : t->items.data() + static_cast<size_t>(ids[static_cast<size_t>(a[0] & 0xffff) % 6]) * 0x60);
                break;
            case 19: mc::InitWidget(c, b); break;
            case 20: mc::SetScroll(c, a[0], a[1], a[2], a[3]); break;
            case 21: mc::SetScrollPotision(c, a[0]); break;
            case 22: r = mc::CheckJobMaster(a[1] ? nullptr : member.data(), a[0] & 15); break;
            case 23: r = mc::CheckJobAllMaster(c, member.data()); break;
            case 24: r = mc::CheckEquipAbility(c, member.data()); break;
            case 25: r = mc::IsAbilityChangeEnable(member.data()); break;
            case 26: r = mc::GetHelpPageCount(c, a[0] & 15); break;
            case 27:
            case 28: mc::ReleaseWorldMap(c, w); break;
            case 29:
                if (!w.widget) mc::SetWorldMapParam(c, h, w);
                break;
            case 30:
                if (w.widget) mc::CreateWorldMapPlaceList(c, w, a[0] & 1 ? 1 : a[1] ? 2 : 0);
                break;
            case 31: r = mc::ExecWorldMap(c, h, w); break;
            case 32: {
                Names nm;
                if (njob > 0)
                    r = Hash(mc::GetUserMemberString(*g, a[3] % 16 == 5 ? nullptr : member.data(), (a[1] & 0xffff) % njob,
                                                     a[0], nm).c_str());
                break;
            }
            case 34: {
                std::vector<std::pair<int16_t, int16_t>> rows;
                for (int k = 0; k < 8; ++k) {
                    const int32_t v = h.rv[static_cast<size_t>(k)] & 31;
                    rows.emplace_back(static_cast<int16_t>(v), static_cast<int16_t>(v + (h.rv[static_cast<size_t>(8 + k)] & 31)));
                }
                const mc::HelpText tx = mc::LoadHelp(rows, [&h](int32_t i) { return h.rv[static_cast<size_t>(i % 24)] % 3 == 0; });
                for (const auto &v : tx) {
                    out.push_back(static_cast<int32_t>(v.size()));
                    out.insert(out.end(), v.begin(), v.end());
                }
                for (int k = 0; k < 10; ++k)
                    L({mc::GetHelpMessageColumn(tx, k), mc::GetHelpMessageLine(tx, k, 0, k * 3), mc::GetHelpMessageLine(tx, k, 1, k)});
                break;
            }
            default: r = mc::GetLvParam(*g, (a[1] & 0xffff) % 100, a[0]); break;
        }
        L({-1, op, r});
        for (size_t o = 0; o < 0xc10; o += 4)
            if (!Skip(o)) out.push_back(mc::I32(menu.m, o));
        out.insert(out.end(), menu.config.begin(), menu.config.end());
        for (const auto &x : menu.choice) L({x.b12, x.w74});
        for (size_t i = 0; i < 64; ++i) out.push_back(g->item_order[i]);
        for (const int32_t id : ids) out.push_back(g->item_count[static_cast<size_t>(id)]);
        L({w.widget, w.list_widget, w.list, w.places_made, w.tab, w.count, w.map[0], w.map[1]});
        for (const float x : {w.pos[0], w.pos[1], w.zoom[0], w.zoom[1], w.target[0], w.target[1]}) out.push_back(Bits(x));
        if (w.list) {
            L({w.le8, w.lf8, Bits(w.lec[0]), Bits(w.lec[1]), Bits(w.l50[0]), Bits(w.l50[1]), static_cast<int32_t>(w.rows.size())});
            out.insert(out.end(), w.rows.begin(), w.rows.end());
        }
        if (w.places_made)
            for (int32_t i = 0; i < w.count; ++i) {
                const mc::Place &p = w.places[static_cast<size_t>(i)];
                L({p.on, p.kind, p.message, p.x, p.y, p.w, p.h, p.order});
            }
    }
}

}  // namespace

int main(int argc, char **argv) {
    int i = 1;
    if (i < argc && std::strcmp(argv[i], "--canary") == 0) mc::g_page_canary = mc::g_world_canary = true, ++i;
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
