// flow_cases.cpp -- the C++ side of tools/parity/emu_flow.py: MenuClass's formation page, name input, end and small helpers
// (game/menu_flow.cpp, Milestone 112) on cases the emulator also runs.
//
//   flow_cases <cases.bin> <out.bin> [--canary]
//   Case (s32 unless noted): op, a[4], keys, repeat, item (bit 0 / 1: item 0 / 1 exists), w40, w48, w4c, d0, touch x, y (float bits),
//   touch10, text, end, party no, active, e3, save, default[32], typed[32] (bytes), slots[24], rows[24], looks[24], entries
//   [17][5] (bytes f, b4, b8, b9, bb) + 3, image[0xc70].
//   Output: result[4], n, calls[400], slots[24], rows[24], text, entries, c8 a, c8 b, p50, names[24][0x30], image.
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "game/menu_flow.h"

namespace ab = ffd::game::ability;
namespace mc = ffd::game::menucls;

namespace {

#pragma pack(push, 1)
struct Case {
    int32_t op, a[4], keys, repeat, item, w40, w48, w4c, d0, tx, ty, touch10, text, end, party, active, e3, save;
    char dflt[32], typed[32];
    int32_t slots[24], rows[24], looks[24];
    uint8_t entry[17][5], pad[3];
    uint8_t image[0xc70];
};
#pragma pack(pop)
constexpr int kCalls = 400;

int32_t Hash(const std::string &s) {
    uint32_t v = 0x811c9dc5u;
    for (unsigned char c : s) v = (v ^ c) * 0x01000193u;
    return static_cast<int32_t>(v & 0x7fffffffu);
}
int32_t Bits(float f) {
    int32_t v;
    std::memcpy(&v, &f, 4);
    return v;
}

struct CaseHost final : mc::Host {
    const Case &k;
    mc::Menu &menu;
    ab::GameState &g;
    std::vector<int32_t> calls;
    CaseHost(const Case &c, mc::Menu &m, ab::GameState &gs) : k(c), menu(m), g(gs) {}
    int32_t Call(mc::Fn f, std::initializer_list<int32_t> a) override {
        calls.push_back(f);
        calls.insert(calls.end(), a.begin(), a.end());
        const int32_t a0 = a.size() ? *a.begin() : 0, a1 = a.size() > 1 ? *(a.begin() + 1) : 0;
        switch (f) {
            case mc::kKeyTrigger: return (k.keys & a0) != 0;
            case mc::kKeyRepeat: return (k.repeat & a0) != 0;
            case mc::kGetItem: return (k.item >> a1) & 1;
            case mc::kReadPlayerJobModel: return 1000 + a0 % 0x1000 + static_cast<int32_t>(calls.size());
            case mc::kGetLayoutDataParam: return a0 * 10 + a1;
            case mc::kIsSaveEnabled: return k.save;
            case mc::kSaveMemberWord: return k.looks[static_cast<size_t>(a1)];
            case mc::kTextIsEnd: return k.end;
            case mc::kTextEnd: menu.text_input = false; return 0;
            case mc::kSwapPartyMember: {  // the members change places, both rows become 0
                int32_t *p = &g.party_slots[static_cast<size_t>(g.party) * 8];
                for (const int32_t s : {a0, a1})
                    if (p[s] >= 0) std::memset(g.roster[static_cast<size_t>(p[s])].data() + 0x134, 0, 4);
                std::swap(p[a0], p[a1]);
                return 0;
            }
            default: return 0;
        }
    }
    float CallF(mc::Fn f, std::initializer_list<int32_t>, float *y) override {
        calls.push_back(f);
        float x;
        std::memcpy(&x, &k.tx, 4);
        std::memcpy(y, &k.ty, 4);
        return x;
    }
    std::string InputText() override { return k.typed; }
    void Sprintf(const char *, std::initializer_list<int32_t>) override {}
};

}  // namespace

int main(int argc, char **argv) {
    if (argc < 3) return 2;
    mc::g_flow_canary = argc > 3;
    std::FILE *in = std::fopen(argv[1], "rb"), *out = std::fopen(argv[2], "wb");
    if (!in || !out) return 2;
    auto kp = std::make_unique<Case>();
    Case &k = *kp;
    auto t = std::make_unique<ab::Tables>();
    int n = 0;
    while (std::fread(&k, sizeof k, 1, in) == 1) {
        auto g = std::make_unique<ab::GameState>();
        g->t = t.get();
        g->party = k.party;
        std::memcpy(g->party_slots.data(), k.slots, sizeof k.slots);
        for (size_t i = 0; i < 24; ++i) {
            uint8_t *m = g->roster[i].data();
            std::memset(m, 0, ab::kMemberSize);
            std::snprintf(reinterpret_cast<char *>(m), 8, "M%zu", i);
            m[0x30] = static_cast<uint8_t>(i);
            std::memcpy(m + 0x134, &k.rows[i], 4);
            std::memcpy(m + 0x120, &k.looks[i], 4);
            m[0x12c] = static_cast<uint8_t>(k.looks[i] >> 8);
            m[0x302] = static_cast<uint8_t>(k.looks[i] >> 16 & 3);
            m[0x2f4] = static_cast<uint8_t>(i + 1);
            for (int32_t j = 0; j < 7; ++j) m[0x1d4 + 4 * static_cast<size_t>(j)] = static_cast<uint8_t>(i * 8 + static_cast<size_t>(j));
        }
        mc::Menu menu;
        std::memcpy(menu.m.data(), k.image, sizeof k.image);
        menu.widget[1].w40 = k.w40, menu.widget[1].w48 = k.w48, menu.widget[1].w4c = k.w4c;
        menu.item.d0 = k.d0;
        menu.item.c8 = menu.item1.c8 = 1;
        menu.item1.p50 = 5;
        for (int i = 0; i < 8; ++i) menu.item.b0[static_cast<size_t>(i)] = 1 + i, menu.item1.b0[static_cast<size_t>(i)] = 9 + i;
        for (size_t i = 0; i < 17; ++i)
            menu.entry[i].f = k.entry[i][0], menu.entry[i].b4 = k.entry[i][1], menu.entry[i].b8 = k.entry[i][2],
            menu.entry[i].b9 = k.entry[i][3], menu.entry[i].bb = k.entry[i][4];
        menu.touch10 = static_cast<uint8_t>(k.touch10);
        menu.text_input = k.text != 0;
        menu.name_default = k.dflt;
        menu.active_party_count = k.active;
        menu.e3_mode = static_cast<uint8_t>(k.e3);
        CaseHost h(k, menu, *g);
        mc::Ctx c{menu, *g, h};
        int32_t r[4] = {};
        const uint8_t *mem = g->roster[static_cast<size_t>(k.a[0] & 15)].data();
        const int32_t *a = k.a;
        switch (k.op) {
            case 0: mc::FormationFunc(c); break;
            case 1: r[0] = mc::NameInputFunc(c); break;
            case 2: mc::MenuEnd(c); break;
            case 3: mc::InitMenuItemCtrlSelectParam(c, a[0]); break;
            case 4: mc::ReadMenuImageAll(c, &k.slots[k.party * 8], a[0], a[1] & 1); break;
            case 5: mc::ReadMenuImage(c, a[0], a[1], a[2] & 1, a[3] & 3, (a[2] & 2) != 0, (a[2] & 4) != 0); break;
            case 6: mc::ReadMenuImage2(c, a[0] & 15, a[1], a[2] & 15); break;
            case 7: mc::ReadPartyEditImage(c); break;
            case 8: mc::ReleaseMenuImage(c, a[0] & 15); break;
            case 9: {
                const auto v = mc::WindowListData(c, a[0]);
                std::memcpy(r, v.data(), 16);
                break;
            }
            case 10: mc::SetJobStatusList(c, mem, a[1]); break;
            case 11: r[0] = static_cast<int32_t>(mc::EquipAbilityBits(mem)); break;
            case 12: r[0] = mc::IsSelect(c, a[0], a[1] & 1); break;
            case 13: mc::ScrollTo(c, a[0]); break;
            case 14: mc::InitHelpInfo(c); break;
            case 15: r[0] = mc::GetFreeSlotTop(mem); break;
            case 16: mc::SetProcess(c, a[0], a[1] & 1); break;
            case 17: mc::ChangeMode(c, a[0]); break;
            case 18: r[0] = mc::SetNameInputSelectStr(a[0]); break;
            case 19: mc::SetMenuAnimation(c, a[0] & 15, a[1]); break;
            case 20:
                r[0] = Hash(mc::GetFusionInfo(a[0], a[1] & 63, [](int32_t kind, int32_t id) {
                    return (kind == 1 ? "C" : "S") + std::to_string(id);
                }));
                break;
            case 21: {
                const auto p = mc::MenuAnimationPlace(a[1], a[2]);
                r[0] = Bits(p[0]), r[1] = Bits(p[1]);
                break;
            }
            case 22: r[0] = mc::GetMenuItemCtrl(c, a[0]); break;
            case 23: mc::UpdateMenuItemCtrl(c, a[0]); break;
            default: return 4;
        }
        const int32_t cnt = static_cast<int32_t>(h.calls.size());
        h.calls.resize(kCalls);
        std::fwrite(r, 4, 4, out);
        std::fwrite(&cnt, 4, 1, out);
        std::fwrite(h.calls.data(), 4, kCalls, out);
        std::fwrite(g->party_slots.data(), 4, 24, out);
        for (const auto &m : g->roster) std::fwrite(m.data() + 0x134, 4, 1, out);
        const int32_t tail[4] = {menu.text_input, menu.item.c8, menu.item1.c8, menu.item1.p50};
        std::fwrite(tail, 4, 4, out);
        for (const auto &e : menu.entry) {
            const uint8_t b[5] = {e.f, e.b4, e.b8, e.b9, e.bb};
            std::fwrite(b, 1, 5, out);
        }
        for (const auto &m : g->roster) std::fwrite(m.data(), 1, 0x30, out);
        std::fwrite(menu.m.data(), 1, menu.m.size(), out);
        ++n;
    }
    std::fclose(in);
    std::fclose(out);
    std::printf("flow_cases: %d cases\n", n);
    return 0;
}
