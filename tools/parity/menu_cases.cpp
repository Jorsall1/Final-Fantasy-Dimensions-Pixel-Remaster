// menu_cases.cpp -- the C++ side of tools/parity/emu_menu.py: runs the port's MenuClass entry / dispatch, item page,
// status / shop dispatch, item / spell use and the GameClass HP / MP helpers (game/menu_class.cpp, Milestone 83) on
// the operation sequences the emulator also runs.
//
//   menu_cases [--canary] <cases.bin> <out.bin>
//   The case layout is emu_menu.py write_cases(); the output is one snapshot per operation (emu_menu.py read_snap):
//   s32 n + n state words, the s32 return value, then the call log (s32 n; per call s32 kind, s32 nargs, args, s32
//   nstrings, strings as s32 length + bytes).
//   --canary: UseMagic's random spread divides by 99 (the harness must report mismatches).
//   --canary84: ShopFuncItemSealItem's unit price is price / 3 (Milestone 84's canary).
#include <array>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "game/menu_class.h"

namespace mc = ffd::game::menucls;
namespace ab = ffd::game::ability;

namespace {

constexpr int kNRv = 48, kNPoke = 8, kNArg = 4, kNItems = 6, kNMagic = 4, kBagSnap = 64;
constexpr size_t kNCmdTab = 16, kNPas = 0x90, kNLink = 28;  // (menu_m86.py NCMDTAB / NPAS / NLINK)
constexpr size_t kNJob = 32;                                   // (menu_m87.py NJOB)
// (menu_m87.py RBLOB87 / POKE87)
constexpr size_t kRBlob87[3][2] = {{0x34, 1}, {0xbc, 0x34}, {0x1d4, 0x1c}};
constexpr size_t kPoke87[11][2] = {{0x34, 1}, {0xbc, 1}, {0xc0, 4}, {0xc5, 1}, {0x12c, 1}, {0x302, 2},
                                   {0x304, 2}, {0x306, 2}, {0x308, 2}, {0x30a, 2}, {0x2f4, 2}};
constexpr size_t kRosterOff[10] = {0x3c, 0x3e, 0x114, 0x118, 0x11c, 0x120, 0x1f0, 0x1f4, 0x204, 0x208};
constexpr int kRosterSize[10] = {2, 2, 1, 4, 4, 4, 4, 4, 4, 4};
// Milestone 84 (menu_m84.py): the roster's stats words besides the M83 ones.
constexpr size_t kStatOff[9] = {0x1f8, 0x1fc, 0x200, 0x20c, 0x210, 0x214, 0x218, 0x21c, 0x220};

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
    int32_t I32() {
        int32_t v = 0;
        if (p + 4 <= b.size()) std::memcpy(&v, &b[p], 4);
        p += 4;
        return v;
    }
    void Bytes(uint8_t *out, size_t n) {
        if (p + n <= b.size()) std::memcpy(out, &b[p], n);
        p += n;
    }
};

void Put(std::vector<uint8_t> &o, int32_t v) {
    const auto *c = reinterpret_cast<const uint8_t *>(&v);
    o.insert(o.end(), c, c + 4);
}

struct Logged {
    int32_t kind;
    std::vector<int32_t> args;
    std::vector<std::string> strs;
};

struct Op {
    int32_t op = 0;
    std::array<int32_t, kNArg> a{};
    std::array<std::array<int32_t, 2>, kNPoke> pokes{};
    std::array<int32_t, kNRv> rv{};
};

int32_t RosterGet(const ab::GameState &g, int m, int f) {
    const uint8_t *p = g.roster[static_cast<size_t>(m)].data() + kRosterOff[f];
    switch (kRosterSize[f]) {
        case 1: return static_cast<int8_t>(p[0]);
        case 2: return static_cast<int16_t>(p[0] | p[1] << 8);
        default: {
            int32_t v;
            std::memcpy(&v, p, 4);
            return v;
        }
    }
}
void RosterSet(ab::GameState &g, int m, int f, int32_t v) {
    uint8_t *p = g.roster[static_cast<size_t>(m)].data() + kRosterOff[f];
    std::memcpy(p, &v, static_cast<size_t>(kRosterSize[f]));
}

struct World {
    mc::Menu menu;
    std::unique_ptr<ab::GameState> g = std::make_unique<ab::GameState>();
    std::unique_ptr<ab::Tables> t = std::make_unique<ab::Tables>();
    std::array<int32_t, kNItems> item_ids{};
    std::array<int32_t, kNMagic> magic_ids{};

    void Poke(int32_t code, int32_t v) {
        const int32_t kind = code >> 16, x = code & 0xffff;
        switch (kind) {
            case 0: mc::SetI32(menu.m, static_cast<size_t>(x), v); break;
            case 1: menu.m[static_cast<size_t>(x)] = static_cast<uint8_t>(v); break;
            case 2: {
                mc::Widget &w = menu.widget[static_cast<size_t>(x / 3 + 1)];
                (x % 3 == 0 ? w.w40 : x % 3 == 1 ? w.w44 : w.w48) = v;
                break;
            }
            case 3: menu.touch10 = static_cast<uint8_t>(v); break;
            case 4: menu.g21420 = v; break;
            case 5: RosterSet(*g, x / 10, x % 10, v); break;
            case 6: g->item_order[static_cast<size_t>(x)] = v; break;
            case 7: g->item_count[static_cast<size_t>(x == 0 ? 0 : item_ids[static_cast<size_t>(x - 1)])] = v; break;
            case 8: SetList(x == 0 ? 4 : x == 1 ? 8 : 0x10, v); break;
            case 9:
                if (g->bag >= 0 && g->bag <= 2) g->money[static_cast<size_t>(g->bag)] = v;
                break;
            case 10: g->shop[static_cast<size_t>(x)] = v; break;
            case 11:  // (M85) the spell page count, +0x4deb0, IsDialogExec, +0x42d01
                if (x == 0) menu.cmd_count = v;
                else if (x == 1) menu.g4deb0 = v;
                else if (x == 2) menu.g4def0 = static_cast<uint8_t>(v);
                else menu.g42d01 = static_cast<uint8_t>(v);
                break;
            case 12: {  // (M85) a member's equipment word
                uint8_t *p = g->roster[static_cast<size_t>(x / 5)].data() + 0x4e + 2 * (x % 5);
                p[0] = static_cast<uint8_t>(v);
                p[1] = static_cast<uint8_t>(v >> 8);
                break;
            }
            case 13:  // (M86) GetTouchInfo() +6, g_ActivePartyCount
                if (x == 0) menu.touch6 = static_cast<uint8_t>(v);
                else menu.active_party_count = v;
                break;
            case 14:  // (M87) g_IsE3Mode, the jobs the party has
                if (x == 0) menu.e3_mode = static_cast<uint8_t>(v);
                else g->job_open[static_cast<size_t>(x - 1)] = static_cast<uint8_t>(v);
                break;
            case 16: g->item_order.fill(v); break;  // (M87) the whole bag holds item v
            case 15: {  // (M87) a roster field
                const size_t *f = kPoke87[x % 64];
                std::memcpy(g->roster[static_cast<size_t>(x / 64)].data() + f[0], &v, f[1]);
                break;
            }
            default: break;
        }
    }

    void SetList(size_t off, int32_t v) { std::memcpy(g->list.data() + off, &v, 4); }
    int32_t List(size_t off) const {
        int32_t v;
        std::memcpy(&v, g->list.data() + off, 4);
        return v;
    }

    void Snap(std::vector<int32_t> &v) const {
        v.clear();
        for (size_t o = 0; o < mc::kMenuSize; o += 4) v.push_back(mc::I32(menu.m, o));
        for (int w = 1; w <= 3; ++w) {
            const mc::Widget &x = menu.widget[static_cast<size_t>(w)];
            v.push_back(x.w40);
            v.push_back(x.w44);
            v.push_back(x.w48);
        }
        for (int32_t b : menu.item.b0) v.push_back(b);
        v.push_back(menu.item.e0);
        for (int i = 1; i <= 24; ++i) v.push_back(static_cast<int32_t>(menu.anm88[static_cast<size_t>(i)]));
        v.push_back(menu.touch10);
        v.push_back(menu.g21420);
        for (int m = 0; m < 24; ++m)
            for (int f = 0; f < 10; ++f) v.push_back(RosterGet(*g, m, f));
        for (int i = 0; i < kBagSnap; ++i) v.push_back(g->item_order[static_cast<size_t>(i)]);
        v.push_back(g->item_count[0]);
        for (int32_t id : item_ids) v.push_back(g->item_count[static_cast<size_t>(id)]);
        for (int32_t gil : g->money) v.push_back(gil);
        for (const auto &pm : g->party_magic)
            for (size_t o = 0; o < pm.size(); o += 4) {
                int32_t x;
                std::memcpy(&x, pm.data() + o, 4);
                v.push_back(x);
            }
        for (size_t o = 0; o < 28; o += 4) v.push_back(List(o));
        for (size_t o = 0x1c; o < 0x1c + 256; o += 4) v.push_back(List(o));
        for (size_t o = 0x1806c - 0x17650; o < 0x1806c - 0x17650 + 128; o += 4) v.push_back(List(o));
        for (size_t o = 0x1856c - 0x17650; o < 0x1856c - 0x17650 + 80; o += 4) v.push_back(List(o));
        v.push_back(g->list_flag);
        for (int m = 0; m < 24; ++m)
            for (int k = 0; k < 5; ++k) {
                const uint8_t *p = g->roster[static_cast<size_t>(m)].data() + 0x4e + 2 * k;
                v.push_back(static_cast<int16_t>(p[0] | p[1] << 8));
            }
        // (M86) the command pages: the count, the first 16 ids and flags, GameClass+0x4deb0.
        v.push_back(menu.cmd_count);
        for (int i = 0; i < 16; ++i) v.push_back(menu.cmd_list[static_cast<size_t>(i)]);
        for (int i = 0; i < 16; i += 4) {
            int32_t x;
            std::memcpy(&x, menu.cmd_flags.data() + i, 4);
            v.push_back(x);
        }
        v.push_back(menu.g4deb0);
        // (M87) the second item's current entry, the entries, the select list, the roster's job fields / set slots.
        v.push_back(menu.item1.e0);
        for (size_t i = 1; i <= 16; ++i) {
            const mc::WidgetEntry &e = menu.entry[i];
            v.push_back(e.f | e.b4 << 8 | e.b8 << 16);
        }
        for (size_t o = 0; o < 68; o += 4) {
            int32_t x;
            std::memcpy(&x, g->select_list.data() + o, 4);
            v.push_back(x);
        }
        for (int m = 0; m < 24; ++m) {
            const uint8_t *p = g->roster[static_cast<size_t>(m)].data();
            for (const auto &b : kRBlob87)
                for (size_t k = 0; k < b[1]; ++k) v.push_back(p[b[0] + k]);
            for (size_t k = 0; k < 0x1c; ++k) v.push_back(p[0x2f4 + k]);
        }
    }
};

struct RecHost final : mc::Host {
    const Op *op = nullptr;
    mc::Image *image = nullptr;
    ab::GameState *g = nullptr;
    int k = 0, news = 0, mallocs = 0;
    bool m85 = false;  // (M85 ops: the member changes land on filled party slots)
    bool m86 = false;  // (M86 ops: IsEquip runs for real)
    bool m87 = false;  // (M87 ops: ReadPlayerJobModel's log carries the member's job byte)
    mc::Menu *menu = nullptr;
    int32_t Filled(int32_t v) const {
        int32_t fs[8], n = 0;
        for (int i = 0; i < 8; ++i)
            if (g->party_slots[static_cast<size_t>(g->party * 8 + i)] != -1) fs[n++] = i;
        return n ? fs[static_cast<uint32_t>(v) % static_cast<uint32_t>(n)] : 0;
    }
    std::vector<Logged> log;
    int32_t Nxt() { return op->rv[static_cast<size_t>(k++ % kNRv)]; }
    int32_t Call(mc::Fn f, std::initializer_list<int32_t> args) override {
        if (m86 && f == mc::kIsEquip) {  // (emu_menu.py: IsEquip runs for real during M86 ops)
            const auto arg = [&args](size_t i) { return args.size() > i ? *(args.begin() + i) : 0; };
            mc::Ctx c{*menu, *g, *this};
            return mc::IsEquipChecked(c, arg(0), arg(1), arg(2), arg(3) != 0);
        }
        log.push_back(Logged{f, std::vector<int32_t>(args), {}});
        if (m87 && f == mc::kReadPlayerJobModel && args.size() && *args.begin() >= 0 && *args.begin() < 24)
            log.back().args.push_back(g->roster[static_cast<size_t>(*args.begin())][0x34]);
        const int32_t v = Nxt();
        // (emu_menu.py RESET12: ResetWidget rewrites the sub mode +0x40)
        if (f == mc::kResetWidget && v == 0xc0c) mc::SetI32(*image, 0x40, 12);
        // (emu_menu.py h_equip_id: SetMemberEquipStatus(int) writes the scripted value to the member's +0x214)
        if (f == mc::kSetMemberEquipStatusId && args.size() && *args.begin() >= 0 && *args.begin() < 24)
            std::memcpy(g->roster[static_cast<size_t>(*args.begin())].data() + 0x214, &v, 4);
        switch (f) {
            case mc::kNew: return news++ % 3 + 1;
            case mc::kMalloc: return mallocs++ % 24 + 1;
            case mc::kGetNextMemberPos: return m85 ? Filled(v) : static_cast<int32_t>(static_cast<uint32_t>(v) % 8u);
            case mc::kCalcPlayerIconTapIndex: return v >= 0 ? Filled(v) : v;
            default: return v;
        }
    }
    // (emu_menu.py h_touchpos: the scripted values as floats in s0 / s1)
    float CallF(mc::Fn f, std::initializer_list<int32_t> args, float *y) override {
        log.push_back(Logged{f, std::vector<int32_t>(args), {}});
        const float x = static_cast<float>(Nxt());
        if (y) *y = static_cast<float>(Nxt());
        return x;
    }
    void Sprintf(const char *fmt, std::initializer_list<int32_t> ints) override {
        log.push_back(Logged{1, std::vector<int32_t>(ints), {fmt}});
    }
};

}  // namespace

int main(int argc, char **argv) {
    int ai = 1;
    if (argc > 1 && std::strcmp(argv[1], "--canary") == 0) {
        mc::g_menu_canary = true;
        ++ai;
    } else if (argc > 1 && std::strcmp(argv[1], "--canary84") == 0) {
        mc::g_shop_canary = true;
        ++ai;
    } else if (argc > 1 && std::strcmp(argv[1], "--canary85") == 0) {
        mc::g_equip_canary = true;
        ++ai;
    } else if (argc > 1 && std::strcmp(argv[1], "--canary86") == 0) {
        mc::g_setup_canary = true;
        ++ai;
    } else if (argc > 1 && std::strcmp(argv[1], "--canary87") == 0) {
        mc::g_job_canary = true;
        ++ai;
    }
    if (argc - ai != 2) {
        std::fprintf(stderr, "usage: menu_cases [--canary] <cases.bin> <out.bin>\n");
        return 2;
    }
    std::vector<uint8_t> in;
    if (!ReadFile(argv[ai], &in)) return 2;
    Reader r{in};
    std::vector<uint8_t> out;
    std::vector<int32_t> snap;
    const int32_t ncases = r.I32();
    for (int32_t ci = 0; ci < ncases; ++ci) {
        World w;
        w.t->items.assign(0x280 * 0x60, 0);
        w.t->magic.assign(512 * 0x58, 0);
        w.g->t = w.t.get();
        w.g->party = r.I32();
        for (auto &s : w.g->party_slots) s = r.I32();
        for (int m = 0; m < 24; ++m)
            for (int f = 0; f < 10; ++f) RosterSet(*w.g, m, f, r.I32());
        for (auto &id : w.item_ids) id = r.I32();
        for (int32_t id : w.item_ids) r.Bytes(w.t->items.data() + static_cast<size_t>(id) * 0x60, 0x60);
        for (auto &id : w.magic_ids) id = r.I32();
        for (int32_t id : w.magic_ids) r.Bytes(w.t->magic.data() + static_cast<size_t>(id) * 0x58, 0x58);
        for (int i = 0; i < kBagSnap; ++i) w.g->item_order[static_cast<size_t>(i)] = r.I32();
        w.g->item_count[0] = r.I32();
        for (int32_t id : w.item_ids) w.g->item_count[static_cast<size_t>(id)] = r.I32();
        r.Bytes(w.menu.m.data(), mc::kMenuSize);
        for (int i = 1; i <= 3; ++i) {
            w.menu.widget[static_cast<size_t>(i)].w40 = r.I32();
            w.menu.widget[static_cast<size_t>(i)].w44 = r.I32();
            w.menu.widget[static_cast<size_t>(i)].w48 = r.I32();
        }
        for (auto &b : w.menu.item.b0) b = r.I32();
        w.menu.item.e0 = r.I32();
        for (int i = 1; i <= 24; ++i) w.menu.anm88[static_cast<size_t>(i)] = static_cast<uint32_t>(r.I32());
        w.menu.touch10 = static_cast<uint8_t>(r.I32());
        w.menu.g21420 = r.I32();
        // Milestone 84's state.
        for (int m = 0; m < 24; ++m) {
            uint8_t *p = w.g->roster[static_cast<size_t>(m)].data();
            for (int k = 0; k < 5; ++k) {
                const int32_t e = r.I32();
                p[0x4e + 2 * k] = static_cast<uint8_t>(e);
                p[0x4f + 2 * k] = static_cast<uint8_t>(e >> 8);
            }
            for (size_t off : kStatOff) {
                const int32_t x = r.I32();
                std::memcpy(p + off, &x, 4);
            }
            for (int k = 0; k < 32; ++k) {
                const int32_t e = r.I32();
                p[0x28c + 2 * k] = static_cast<uint8_t>(e);
                p[0x28d + 2 * k] = static_cast<uint8_t>(e >> 8);
            }
        }
        for (auto &x : w.g->shop) x = r.I32();
        w.SetList(4, r.I32());
        w.SetList(8, r.I32());
        w.SetList(0x10, r.I32());
        for (size_t k = 0; k < 64; ++k) w.SetList(0x1c + 4 * k, r.I32());
        for (auto &x : w.g->money) x = r.I32();
        w.g->bag = r.I32();
        for (auto &pm : w.g->party_magic) r.Bytes(pm.data(), pm.size());
        for (int i = 1; i <= 24; ++i) w.menu.anm84[static_cast<size_t>(i)] = r.I32();
        // Milestone 85's state.
        for (int m = 0; m < 24; ++m) {
            uint8_t *p = w.g->roster[static_cast<size_t>(m)].data();
            p[0x30] = static_cast<uint8_t>(r.I32());
            const int32_t lock = r.I32(), kinds = r.I32();
            std::memcpy(p + 0x58, &lock, 4);
            std::memcpy(p + 0x128, &kinds, 4);
            p[0x12c] = static_cast<uint8_t>(r.I32());
        }
        w.menu.cmd_count = r.I32();
        for (int i = 0; i < 16; ++i) w.menu.cmd_list[static_cast<size_t>(i)] = r.I32();  // (menu_m85.py NCMD)
        w.menu.g4deb0 = r.I32();
        w.menu.g4def0 = static_cast<uint8_t>(r.I32());
        w.menu.g42d01 = static_cast<uint8_t>(r.I32());
        w.SetList(0x1856c - 0x17650, r.I32());
        w.SetList(0x1856c - 0x17650 + 4, r.I32());
        // Milestone 86's state (menu_m86.py write_state).
        if (r.I32()) {
            w.t->magic_count = r.I32();
            w.t->command_count = r.I32();
            w.t->passive_count = r.I32();
            w.t->command.assign(kNCmdTab * 0x30, 0);
            w.t->passive.assign(kNPas * 0x30, 0);
            r.Bytes(w.t->command.data(), w.t->command.size());
            r.Bytes(w.t->passive.data(), w.t->passive.size());
            for (int m = 0; m < 24; ++m) {
                uint8_t *p = w.g->roster[static_cast<size_t>(m)].data();
                r.Bytes(p + 0x32, 2);
                r.Bytes(p + 0x5c, 0x50);
                r.Bytes(p + 0x2f4, 0x1c);
            }
            for (auto &pa : w.g->party_ability) r.Bytes(pa.data(), pa.size());
            w.g->menu_mode = r.I32();
            w.g->teleport_enabled = r.I32() != 0;
            w.menu.touch6 = static_cast<uint8_t>(r.I32());
            w.menu.active_party_count = r.I32();
            w.t->magic_link.assign(kNLink, 0);
            r.Bytes(w.t->magic_link.data(), kNLink);
        }
        // Milestone 87's state (menu_m87.py write_state).
        if (r.I32()) {
            w.t->job_count = r.I32();
            w.t->jobs.assign(kNJob * 0x98, 0);
            r.Bytes(w.t->jobs.data(), w.t->jobs.size());
            r.Bytes(w.g->job_open.data(), 4);
            for (int m = 0; m < 24; ++m) {
                uint8_t *p = w.g->roster[static_cast<size_t>(m)].data();
                for (const auto &b : kRBlob87) r.Bytes(p + b[0], b[1]);
            }
            w.menu.e3_mode = static_cast<uint8_t>(r.I32());
            for (mc::WidgetItem *it : {&w.menu.item, &w.menu.item1}) {
                it->ac = r.I32();
                it->f = static_cast<uint8_t>(r.I32());
                it->d8 = r.I32();
            }
            for (auto &b : w.menu.item1.b0) b = r.I32();
            w.menu.item1.e0 = r.I32();
            for (size_t i = 1; i <= 16; ++i) {
                w.menu.entry[i].f = static_cast<uint8_t>(r.I32());
                w.menu.entry[i].b4 = static_cast<uint8_t>(r.I32());
                w.menu.entry[i].b8 = static_cast<uint8_t>(r.I32());
            }
        }
        const int32_t nops = r.I32();
        for (int32_t oi = 0; oi < nops; ++oi) {
            Op o;
            o.op = r.I32();
            for (auto &a : o.a) a = r.I32();
            for (auto &p : o.pokes) {
                p[0] = r.I32();
                p[1] = r.I32();
            }
            for (auto &v : o.rv) v = r.I32();
            for (const auto &p : o.pokes)
                if (p[0] >= 0) w.Poke(p[0], p[1]);
            RecHost h;
            h.op = &o;
            h.image = &w.menu.m;
            h.g = w.g.get();
            h.m85 = o.op >= 39 && o.op <= 75;
            h.m86 = o.op >= 56 && o.op <= 75;
            h.m87 = o.op >= 63 && o.op <= 75;
            h.menu = &w.menu;
            mc::Ctx c{w.menu, *w.g, h};
            int32_t ret = 0;
            switch (o.op) {
                case 1: mc::MenuInit(c, o.a[0], o.a[1] & 1); break;
                case 2: ret = mc::MenuFunc(c); break;
                case 3: mc::UpdateMode(c); break;
                case 4: ret = mc::ItemFunc(c); break;
                case 5: mc::StatusFunc(c); break;
                case 6: ret = mc::ShopFunc(c); break;
                case 7: ret = mc::UseItem(c, o.a[0]); break;
                case 8:
                    ret = mc::ItemEffect(c, w.t->items.data() + static_cast<size_t>(o.a[0]) * 0x60, o.a[1], o.a[2]);
                    break;
                case 9: ret = mc::UseMagic(c, o.a[0], o.a[1] & 1); break;
                case 10: mc::AddHitPoint(*w.g, o.a[0], o.a[1]); break;
                case 11: mc::AddMagicPoint(*w.g, o.a[0], o.a[1]); break;
                case 12: mc::AddMaxHitPoint(c, o.a[0], o.a[1]); break;
                case 13: mc::AddMaxMagicPoint(c, o.a[0], o.a[1]); break;
                case 14: mc::SetPartyMemberJobStatus(c, o.a[0]); break;
                case 15: ret = mc::CalcTargetDivDamage(o.a[0], o.a[1], o.a[2]); break;
                case 16: ret = mc::GetPartyMemberIDList(*w.g, o.a[0]); break;
                case 17: {
                    const uint8_t *p = mc::GetItemData(c, o.a[0]);
                    ret = p ? static_cast<int32_t>((p - w.t->items.data()) / 0x60) : -1;
                    break;
                }
                case 18: ret = static_cast<int32_t>((mc::GetMgcData(c, o.a[0]) - w.t->magic.data()) / 0x58); break;
                // Milestone 84.
                case 19: mc::ShopInitInternal(c, o.a[0] & 1); break;
                case 20: ret = mc::GetItemSealPrice(w.t->items.data() + static_cast<size_t>(o.a[0]) * 0x60); break;
                case 21: ret = mc::IsShopProcessBuy(c); break;
                case 22: ret = mc::IsShopProcessSeal(c); break;
                case 23: mc::UpdateShopMemberAnimeOfItem(c, o.a[0], o.a[1]); break;
                case 24: mc::UpdateShopMemberAnimeOfMagic(c, o.a[0]); break;
                case 25: ret = mc::ShopFuncItemBuySelect(c); break;
                case 26: ret = mc::ShopFuncItemBuyItem(c); break;
                case 27: ret = mc::ShopFuncItemBuyMagic(c); break;
                case 28: ret = mc::ShopFuncItemBuyComplete(c); break;
                case 29: ret = mc::ShopFuncItemSealSelect(c); break;
                case 30: ret = mc::ShopFuncItemSealItem(c); break;
                case 31: ret = mc::ShopFuncItemSealComplete(c); break;
                case 32: mc::SetDialogMessage(c, o.a[0]); break;
                case 33: ret = mc::ShopItemNum(c, o.a[0], o.a[1]); break;
                case 34: ab::AddMoney(*w.g, o.a[0]); break;
                case 35: ret = mc::IsLearnMagicGlobal(*w.g, o.a[0]); break;
                case 36: mc::LearnMagicGlobal(*w.g, o.a[0]); break;
                case 37: ret = mc::GetListPageItemNum01(o.a[0], o.a[1]); break;
                case 38: ret = mc::MakeList(*w.g, o.a[0], o.a[1], o.a[2] & 1); break;
                // Milestone 85.
                case 39: mc::EquipFunc(c); break;
                case 40: ret = mc::EquipTakeOffAll(c, o.a[0]); break;
                case 41: ret = mc::IsEquipTakeOffAll(c, o.a[0]); break;
                case 42: ret = mc::UnEquip(c, o.a[0], o.a[1]); break;
                case 43: mc::MakeSort(c, o.a[0], o.a[1], o.a[2] & 1, o.a[3]); break;
                case 44: mc::CalcAfterEquipStatus(c, o.a[0], o.a[1], o.a[2]); break;
                case 45: mc::SetAfterEquipStatus(c, o.a[0]); break;
                case 46: ret = mc::MagicFunc(c); break;
                case 47:
                    ret = mc::IsPotencialMagic(w.g->roster[static_cast<size_t>(o.a[0])].data(),
                                               w.t->magic.data() + static_cast<size_t>(o.a[1]) * 0x58);
                    break;
                case 48: ret = mc::SelectMember(c, o.a[0], o.a[1]); break;
                case 49: ret = mc::IsItemSelect(c, o.a[0]); break;
                case 50: ret = mc::IsItemDelete(c, o.a[0], o.a[1] & 1); break;
                case 51: mc::CalcItemListSelectCount(c); break;
                case 52: ret = mc::GetMemberNum(*w.g); break;
                case 53: ret = mc::IsListSelect(*w.g, o.a[0]); break;
                case 54: mc::InitTempList(*w.g); break;
                case 55: ret = mc::GetNextMemberPos(*w.g, o.a[0], o.a[1]); break;
                // Milestone 86.
                case 56: mc::CreateMemberMenuCommand(c, o.a[0]); break;
                case 57: ret = mc::InitMenuMode(c, o.a[0], o.a[1] & 1, o.a[2] & 1); break;
                case 58: ret = mc::SetEquipStrong(c, o.a[0]); break;
                case 59: ret = mc::SetEquipStrongForAbility(c, o.a[0]); break;
                case 60: mc::MoveSlide(c); break;
                case 61: ret = mc::CalcPlayerIconTapIndex(c); break;
                case 62: ret = mc::ChangeCurrentMember(c, o.a[0]); break;
                // Milestone 87.
                case 63: ret = mc::MenuSelectFunc(c); break;
                case 64: ret = mc::JobFunc(c); break;
                case 65: ret = mc::AbilityFunc(c); break;
                case 66: mc::CreateJobList(c, o.a[0]); break;
                case 67: mc::CreateSelectAbilityList(c, o.a[0]); break;
                case 68: ret = mc::ChangeJob(c, o.a[0], o.a[1], o.a[2] & 1); break;
                case 69: ret = mc::ChangeJob(c, o.a[0], o.a[1]); break;
                case 70: ret = mc::IsJobAllMaster(c, o.a[0]); break;
                case 71: ret = mc::IsLearnJob(*w.g, o.a[0]); break;
                case 72: ret = mc::GetMemberJobLvMax(c, o.a[0]); break;
                case 73: mc::KeepJobStatus(c, o.a[0]); break;
                case 74: mc::BackJobStatus(c, o.a[0]); break;
                case 75: ret = mc::SetMemberSlotAbility(c, o.a[0], o.a[1], o.a[2]); break;
                default: break;
            }
            w.Snap(snap);
            Put(out, static_cast<int32_t>(snap.size()));
            for (int32_t v : snap) Put(out, v);
            Put(out, ret);
            Put(out, static_cast<int32_t>(h.log.size()));
            for (const Logged &l : h.log) {
                Put(out, l.kind);
                Put(out, static_cast<int32_t>(l.args.size()));
                for (int32_t a : l.args) Put(out, a);
                Put(out, static_cast<int32_t>(l.strs.size()));
                for (const std::string &s : l.strs) {
                    Put(out, static_cast<int32_t>(s.size()));
                    out.insert(out.end(), s.begin(), s.end());
                }
            }
        }
    }
    std::FILE *f = std::fopen(argv[ai + 1], "wb");
    if (!f) return 2;
    std::fwrite(out.data(), 1, out.size(), f);
    std::fclose(f);
    return 0;
}
