// view_cases.cpp -- the port side of tools/parity/emu_view.py (Milestones 110 / 111): game/menu_view.cpp, menu_view_pages.cpp.
//
// usage: view_cases --counts <boot_data.dat>
//        view_cases [--canary | --canary-cursor] <boot_data.dat> <layout.dat> <cases.bin> <out.bin> <alt layout>
//
// This software may be modified and distributed under the terms of the MIT license.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "game/menu_view.h"
#include "game/save_view.h"

namespace mc = ffd::game::menucls;
namespace ab = ffd::game::ability;

namespace {

std::vector<uint8_t> Read(const char *path) {
    std::vector<uint8_t> b;
    if (FILE *f = std::fopen(path, "rb")) {
        uint8_t t[65536];
        for (size_t n; (n = std::fread(t, 1, sizeof t, f)) > 0;) b.insert(b.end(), t, t + n);
        std::fclose(f);
    }
    return b;
}

std::vector<int32_t> out;
int32_t Hash(const std::string &s) {
    uint32_t h = 5381;
    for (char c : s) h = h * 33u + static_cast<uint8_t>(c);
    return static_cast<int32_t>(h);
}

using Misc = std::map<int32_t, int32_t>;

struct Sink final : mc::ViewSink {
    void Op(mc::ViewOp op, std::initializer_list<int32_t> a) override {
        out.push_back(op);
        out.insert(out.end(), a);
    }
    void Text(mc::ViewOp op, const std::string &s, std::initializer_list<int32_t> a) override {
        out.push_back(op);
        out.push_back(Hash(s));
        out.insert(out.end(), a);
    }
};

struct Texts final : mc::ViewTexts {
    Misc &ms;
    const ab::GameState &g;
    const ffd::game::savebin::Slots &slots;
    Texts(Misc &m, const ab::GameState &state, const ffd::game::savebin::Slots &f) : ms(m), g(state), slots(f) {}
    std::string Raw(int32_t n) override { return "R" + std::to_string(n); }
    std::string System(int32_t n, int32_t v) override { return "S" + std::to_string(n) + ":" + std::to_string(v); }
    std::string Record(Table t, int32_t id, bool desc) override {
        return std::string(1, "IGCPJ"[t]) + std::to_string(id) + (desc ? "d" : "n");
    }
    std::string MapName(int32_t n) override { return "M" + std::to_string(n); }
    std::string RosterName(int32_t i) override { return "N" + std::to_string(i); }
    int64_t Index(const uint8_t *m) const {
        for (size_t i = 0; i < g.roster.size(); ++i)
            if (g.roster[i].data() == m) return static_cast<int64_t>(i);
        for (size_t i = 0; i < slots.info.size(); ++i)  // (a save file's record)
            for (size_t j = 0; j < 8; ++j)
                if (slots.info[i].status[j].data() == m) return static_cast<int64_t>(1000 + 8 * i + j);
        return -1;
    }
    std::string Member(const uint8_t *m, int32_t v, int32_t k) override {
        return "U" + std::to_string(k) + ":" + std::to_string(Index(m)) + ":" + std::to_string(v);
    }
    std::string ParseOneLine(const std::string &s) override { return "P(" + s + ")"; }
    std::vector<std::string> Wrap(const std::string &s, int32_t w, int32_t *sw, int32_t *sh) override {
        const int32_t k = (Hash(s) & 0xff) % 4;
        *sw = 5 * static_cast<int32_t>(s.size());
        *sh = 18 * k + 1;
        std::vector<std::string> r;
        for (int32_t i = 0; i < k; ++i) r.push_back(s + "/" + std::to_string(i) + "/" + std::to_string(w));
        return r;
    }
    int32_t Width(const std::string &s) override { return 7 * static_cast<int32_t>(s.size()) + (Hash(s) & 3); }
    int32_t GfxWidth(const std::string &s) override { return 30 * static_cast<int32_t>(s.size()) + (Hash(s) & 63); }
    int32_t WidthR(const std::string &s, int32_t w) override { return std::min(w, 5 * static_cast<int32_t>(s.size())); }
    int32_t FontSize() override { return ms[112]; }
    float LineSize() override { return static_cast<float>(ms[113]) / 4.f; }
    bool HasFont() override { return ms[111] != 0; }
    std::optional<std::string> HelpTitle(int32_t k) override {
        return (k & 7) == 5 ? std::optional<std::string>() : "H" + std::to_string(k);
    }
    std::optional<std::string> HelpLine(int32_t a, int32_t b, int32_t c) override {
        return (c & 7) == 3 ? std::optional<std::string>() : "L" + std::to_string(a) + ":" + std::to_string(b) + ":" + std::to_string(c);
    }
    std::string Story(int32_t n) override { return "Y" + std::to_string(n); }
};

struct H final : mc::Host {
    Misc &ms;
    explicit H(Misc &m) : ms(m) {}
    int32_t Call(mc::Fn f, std::initializer_list<int32_t>) override {
        out.push_back(f);
        return f == mc::kIsSaveEnabled ? ms[101] : 0;
    }
    void Sprintf(const char *, std::initializer_list<int32_t>) override { out.push_back(-98); }
};

struct MapWorld final : mc::ViewWorld {
    Misc &ms;
    mc::WorldMap w;
    std::vector<uint8_t> constants;
    MapWorld(Misc &m, const mc::Image &img) : ms(m) {
        const auto f = [&img](size_t o) {
            float v;
            std::memcpy(&v, &img[o], 4);
            return v;
        };
        w.tab = mc::I32(img, 0xc48), w.count = mc::I32(img, 0xc4c);
        for (size_t k = 0; k < 2; ++k) w.map[k] = mc::I32(img, 0xc50 + 4 * k), w.pos[k] = f(0xc58 + 4 * k), w.zoom[k] = f(0xc60 + 4 * k);
        w.list = ms[625], w.lf8 = ms[627];
        for (int32_t k = 0; k < ms[626]; ++k) w.rows.push_back(ms[630 + k]);
        for (int32_t k = 0; k < 8; ++k) {
            const int32_t b = 640 + 5 * k;
            w.places.push_back({ms[b], ms[b + 1], ms[b + 2], ms[b + 3], ms[b + 4], 0, 0, 0});
        }
        for (int32_t k = 0; k < 0x300; ++k) constants.push_back(static_cast<uint8_t>(ms[1000 + k]));
    }
    const mc::WorldMap &World() override { return w; }
    bool Picture(int32_t *a, int32_t *b) override {
        *a = ms[621], *b = ms[622];
        return ms[620] != 0;
    }
    const uint8_t *Constants() override { return constants.data(); }
    bool Flag(int32_t i) override { return ms[532] >> (i & 31) & 1; }
    bool CharaCell(int32_t id, int32_t *x, int32_t *y) override {
        *x = id * 7 % 50, *y = id * 3 % 40;
        return (ms[530] >> (id & 31) & 1) && (ms[531] >> (id & 31) & 1);
    }
    void PlayerCell(int32_t *x, int32_t *y) override { *x = ms[623], *y = ms[624]; }
};

// The save scene's names (emu_view.py's PLACES and scenario texts).
struct SaveNames final : mc::SaveTexts {
    Misc &ms;
    explicit SaveNames(Misc &m) : ms(m) {}
    std::optional<std::string> Scenario(Table t, int32_t n) override {
        if (t == kChapter) return "K" + std::to_string(n);
        const int32_t k = ms[(t == kTitle ? 2100 : 2120) + n];
        if (k == 0) return {};
        return k == 1 ? std::string() : (k == 2 && t == kSubtitle ? "B" : "T") + std::to_string(n);
    }
    int32_t Places() override { return ms[2003]; }
    std::string Place(int32_t n) override {
        static const std::array<std::string, 8> kPlaces{"", "Place one", "Abc\nDef", "one\ttwo\nthree", "\xc3\xa9\xc3\xa9\n\xe6\xbc\xa2\xe5\xad\x97x",
                                                        "a long name of a place\nand its second line", "\n", "x\n\ty"};
        return kPlaces[static_cast<size_t>(n & 7)];
    }
};

enum { kMenu, kMain, kStatus, kItem, kMagic, kAbility, kLayout, kLList, kLParam, kPTime, kMInfo, kEdge, kEdge5, kScroll, kIData,
       kMItem, kMHelp, kCursor, kVStr, kAWin, kMulti, kIDetail, kJob, kEquip, kHelp, kHCol, kHPage, kNameIn, kWorld, kShop, kShopTxt, kStMsg, kStMoney, kStCur,
       kSChara, kSBuy, kSInfo, kSErb, kSCount, kSConf, kSSeal, kSErs, kCur4, kCurB, kCur2, kMCur, kLCur, kSpr6, kSpr5, kSpr4, kSpr3, kConfig,
       kSaveScene, kSaveList, kSaveInfo, kSaveSlot, kDialog, kMSub2, kTitleAll };

void Run(const std::vector<int32_t> &in, const ab::Tables &t, const std::vector<uint8_t> &layout, const std::vector<uint8_t> &alt) {
    size_t at = 0;
    auto g = std::make_unique<ab::GameState>();
    auto menu = std::make_unique<mc::Menu>();
    g->t = &t;
    Misc ms;
    static auto slots = std::make_unique<ffd::game::savebin::Slots>();
    static bool dirty = true;
    if (dirty) *slots = {};
    dirty = false;
    for (size_t i = 0; i < 24; ++i) {
        menu->m[0x748 + 8 * i] = static_cast<uint8_t>(i + 1);
        g->roster[i].fill(0);
        g->roster[i][0x30] = static_cast<uint8_t>(i);
    }
    for (int32_t n = in[at++]; n > 0; --n, at += 4) {
        const int32_t sp = in[at], v = in[at + 2];
        const size_t off = static_cast<size_t>(in[at + 1]), z = static_cast<size_t>(in[at + 3]);
        if (sp == 6) {
            ms[in[at + 1]] = v;
            continue;
        }
        if (sp == 7) {  // GameClass+0x4e104 ..: the files' summaries and records
            dirty = true;
            uint8_t *q = off < 0x280 ? reinterpret_cast<uint8_t *>(&slots->info[off / 0x28].used) + off % 0x28
                                     : slots->info[(off - 0x480) / 0x2620].status[(off - 0x480) % 0x2620 / 0x4c4].data() + (off - 0x480) % 0x2620 % 0x4c4;
            std::memcpy(q, &v, z);
            continue;
        }
        uint8_t *p = sp == 0   ? menu->m.data() + off
                     : sp == 1 ? g->roster[off / 0x4c4].data() + off % 0x4c4
                     : sp == 2 ? g->list.data() + off
                     : sp == 3 ? g->select_list.data() + off
                     : sp == 4 ? reinterpret_cast<uint8_t *>(g->item_order.data()) + off
                               : reinterpret_cast<uint8_t *>(g->item_count.data()) + off;
        std::memcpy(p, &v, z);
    }
    mc::ViewState s;
    s.layout = ms[114] ? &alt : &layout;
    g->party = ms[0];
    for (int32_t i = 0; i < 24; ++i) g->party_slots[static_cast<size_t>(i)] = ms[10 + i];
    for (int32_t k = 0; k < 16; ++k) {
        s.value[static_cast<size_t>(k)] = ms[40 + k];
        if (ms[60 + k]) s.message[static_cast<size_t>(k)] = "c" + std::to_string(k);
    }
    s.member = g->roster[static_cast<size_t>(ms[80])].data();
    for (int32_t k = 0; k < 8; ++k) s.anm[static_cast<size_t>(k)] = ms[81 + k];
    s.ticks = ms[90], s.extra_rows = ms[91], s.map = ms[92], s.language = ms[93];
    s.play_ms = static_cast<int64_t>(static_cast<uint64_t>(static_cast<uint32_t>(ms[95])) << 32 | static_cast<uint32_t>(ms[94]));
    s.no_suspend = ms[96] & 1;
    g->bag = ms[98];
    g->money[static_cast<size_t>(ms[98])] = ms[97];
    g->menu_mode = ms[99];
    g->teleport_enabled = ms[100] & 1;
    menu->g42d01 = ms[102] & 1;
    menu->g4deb0 = ms[103];
    menu->active_party_count = ms[104];
    for (int32_t k = 0; k < 5; ++k) g->fixed_stats[static_cast<size_t>(k)] = ms[105 + k];
    menu->cmd_count = ms[110];
    std::memcpy(g->job_open.data(), &ms[115], 4);
    menu->m[0xc18] = ms[116] ? 2 : 0;
    for (int32_t k = 0; k < 8; ++k) menu->item.b0[static_cast<size_t>(k)] = ms[120 + k];
    menu->item.e0 = ms[128];
    for (int32_t k = 1; k < 9; ++k) menu->entry[static_cast<size_t>(k)].b14 = ms[130 + k] & 1;
    for (int32_t k = 0; k < 32; ++k) menu->cmd_list[static_cast<size_t>(k)] = ms[200 + k];
    for (int32_t k = 0; k < 256; ++k) menu->cmd_flags[static_cast<size_t>(k)] = ms[240 + k] & 1;
    menu->m[0xc20] = ms[841] ? 3 : 0;
    menu->config_active = ms[840];
    for (int32_t k = 0; k < 12; ++k)
        menu->config_button[static_cast<size_t>(k)] = {static_cast<uint8_t>(ms[800 + k]), static_cast<uint8_t>(ms[820 + k])};
    H host(ms);
    Sink sink;
    Texts texts(ms, *g, *slots);
    mc::Ctx c{*menu, *g, host};
    for (size_t k = 0; k < 3; ++k) g->shop[k] = ms[540 + static_cast<int32_t>(k)];
    for (size_t k = 0; k < 64; ++k) g->shop[5 + k] = ms[700 + static_cast<int32_t>(k)];
    for (size_t k = 0; k < 32; ++k) g->party_magic[static_cast<size_t>(ms[98])][k] = static_cast<uint8_t>(ms[570 + static_cast<int32_t>(k)]);
    if (ms[533]) s.name_prompt = "Q";
    s.small_help = ms.count(535) ? ms[535] : -1;
    MapWorld world(ms, menu->m);
    mc::View v{c, s, texts, sink, &world};
    ffd::game::saveflow::State flow;
    flow.mode = ms[2010], flow.state = ms[2011], flow.slot = ms[2012], flow.drag = ms[2013], flow.fade = ms[2014], flow.fade_tick = ms[2015];
    flow.scroll = ms[2016];
    SaveNames names(ms);
    mc::SaveView save{v, flow, *slots, names, {}, false, 0, 0, 0, 0, 0, 640, nullptr};
    for (size_t k = 0; k < 120; ++k) save.picture[k] = ms[2200 + static_cast<int32_t>(k)] != 0;
    save.panel = ms[2017] != 0, save.steps = ms[2018], save.scenarios = ms[2001], save.scenario_flags = ms[2002];
    save.clip_y = ms[2019], save.clip_h = ms[2020], save.text_width = ms[2021];
    save.read = [&](mc::SaveView &q, int32_t slot, bool load) {
        out.insert(out.end(), {90, slot, 0, 1, load});
        if (!(ms[2022] >> slot & 1)) return false;
        for (size_t k = 0; k < 8; ++k) q.picture[static_cast<size_t>(slot % 15 * 8) + k] = true;
        return true;
    };
    mc::Dialog dlg;
    dlg.type = ms[2030], dlg.dim = ms[2031] != 0, dlg.widget = ms[2032] != 0;
    if (ms[2033]) dlg.title = "dt";
    dlg.text = "dialog text";
    for (int32_t n = in[at++]; n > 0; --n, at += 8) {
        const int32_t op = in[at], *a = &in[at + 1];
        const uint8_t *mem = g->roster[static_cast<size_t>(((a[0] % 24) + 24) % 24)].data();
        out.insert(out.end(), {-1, op});
        int32_t ret = 0;
        switch (op) {
            case kMenu: mc::DrawMenu(v); break;
            case kMain: mc::DrawMainMenu(v, a[0]); break;
            case kStatus: mc::DrawStatus(v, mem, a[1]); break;
            case kItem: mc::DrawItem(v); break;
            case kMagic: mc::DrawMagic(v); break;
            case kAbility: mc::DrawAbility(v); break;
            case kLayout: mc::DrawLayoutData(v, a[0], a[1], a[2]); break;
            case kLList: mc::DrawLayoutDataList(v, a[0], a[1], a[2], a[3]); break;
            case kLParam: ret = mc::GetLayoutDataParam(s, a[0], a[1]); break;
            case kPTime: mc::DrawPlayTime(v, a[0], a[1], a[2], a[3] & 1); break;
            case kMInfo: mc::DrawMemberInfo(v, mem, a[1], a[2], a[3], a[4]); break;
            case kEdge: mc::DrawEdge(v, 0x8e + ((a[0] % 8) + 8) % 8); break;
            case kEdge5: mc::DrawEdge(v, a[0], a[1], a[2], a[3], a[4] & 1); break;
            case kScroll: mc::DrawScrollCursor(v); break;
            case kIData: mc::DrawItemData(v, a[0], a[1], a[2]); break;
            case kMItem: mc::DrawMenuItem(v, a[0], a[1], a[2], a[3], a[4]); break;
            case kMHelp: mc::DrawMagicHelp(v, a[0], a[1], a[2]); break;
            case kCursor: mc::DrawCursor(v, a[0], a[1], a[2], a[3], a[4] & 1); break;
            case kVStr: mc::DrawString(v, std::to_string(a[0]), a[1], a[2], a[3]); break;
            case kAWin: ret = mc::DrawAbilityWindow(v, mem, a[1], a[2], a[3], a[4] & 1, a[5] & 1, a[6] & 1); break;
            case kMulti: mc::DrawStringMultiLine(v, "c" + std::to_string(a[0]), a[1], a[2], a[3], a[4]); break;
            case kIDetail: mc::DrawItemDetail(v, a[0]); break;
            case kJob: mc::DrawJob(v); break;
            case kEquip: mc::DrawEquip(v); break;
            case kHelp: mc::DrawHelp(v); break;
            case kHCol: mc::DrawHelpColumn(v); break;
            case kHPage: mc::DrawHelpPage(v); break;
            case kNameIn: mc::DrawNameInput(v); break;
            case kWorld: mc::DrawWorldMap(v); break;
            case kShop: mc::DrawShop(v); break;
            case kShopTxt: mc::DrawShopTitles(v); break;
            case kStMsg: mc::DrawShopTopMessage(v); break;
            case kStMoney: mc::DrawShopTopMoney(v); break;
            case kStCur: mc::DrawShopTopCursor(v); break;
            case kSChara: mc::DrawShopChara(v); break;
            case kSBuy: mc::DrawShopItemBuy(v); break;
            case kSInfo: mc::DrawShopItemInfo(v); break;
            case kSErb: mc::DrawShopItemEtcRightBuy(v); break;
            case kSCount: mc::DrawShopItemCount(v); break;
            case kSConf: mc::DrawShopItemConfirm(v); break;
            case kSSeal: mc::DrawShopItemSeal(v); break;
            case kSErs: mc::DrawShopItemEtcRightSeal(v); break;
            case kCur4: mc::DrawCursor(v, a[0], a[1], a[2], a[3]); break;
            case kCurB: mc::DrawCursor(v, a[0], a[1], (a[2] & 1) != 0); break;
            case kCur2: mc::DrawCursor(v, a[0], a[1]); break;
            case kMCur: mc::DrawMoveCursor(v, a[0], a[1], a[2]); break;
            case kLCur: mc::DrawLayoutCursor(v, a[0], a[1], a[2]); break;
            case kSpr6: mc::DrawCursorSpr(v, a[0], a[1], a[2], a[3], a[4], (a[5] & 1) != 0); break;
            case kSpr5: mc::DrawCursorSpr(v, a[0], a[1], a[2], a[3], a[4]); break;
            case kSpr4: mc::DrawCursorSpr(v, a[0], a[1], a[2], (a[5] & 1) != 0); break;
            case kSpr3: mc::DrawCursorSpr(v, a[0], a[1], a[2]); break;
            case kConfig: mc::DrawConfig(v); break;
            case kSaveScene: mc::SaveSceneDraw(save); break;
            case kSaveList: mc::DrawSaveSlotList(save); break;
            case kSaveInfo: mc::DrawSaveSlotInfo(save, a[0] & 15); break;
            case kSaveSlot: ret = mc::DrawSaveSlot(save, a[0] % 15, (a[1] & 1) != 0); break;
            case kDialog: mc::DialogDraw(v, dlg); break;
            case kMSub2: mc::DrawMemberInfoSub2(v, mem, a[1], a[2], a[3]); break;
            case kTitleAll: ret = Hash(mc::CreateStoryTitleAll(save, a[0])); break;
            default: std::exit(4);
        }
        out.push_back(ret);
        out.insert(out.end(), {-2, s.value[0], static_cast<int32_t>(texts.Index(s.member)), s.anm[0], mc::I32(menu->m, 0x6cc),
                               mc::I32(menu->m, 0x6d0), mc::I32(menu->m, 0x6d4)});
        for (size_t k = 1; k < 9; ++k) out.insert(out.end(), {menu->entry[k].b8, menu->entry[k].b9});
        for (const auto &b : menu->config_button) out.push_back(b.b4);
    }
}

}  // namespace

int main(int argc, char **argv) {
    int i = 1;
    auto t = std::make_unique<ab::Tables>();
    std::string err;
    if (argc == 3 && !std::strcmp(argv[1], "--counts")) {
        if (!t->Parse(Read(argv[2]), &err)) return 2;
        std::printf("%d %d %d %d %d\n", t->magic_count, t->job_count, t->command_count, t->passive_count, t->fusion_count);
        return 0;
    }
    if (argc > i && !std::strcmp(argv[i], "--canary")) mc::g_view_canary = true, ++i;
    if (argc > i && !std::strcmp(argv[i], "--canary-cursor")) mc::g_cursor_canary = true, ++i;
    if (argc > i && !std::strcmp(argv[i], "--canary-save")) mc::g_save_canary = true, ++i;
    if (argc - i < 5 || !t->Parse(Read(argv[i]), &err)) {
        std::fprintf(stderr, "view_cases: %s\n", err.c_str());
        return 2;
    }
    const std::vector<uint8_t> layout = Read(argv[i + 1]), in = Read(argv[i + 2]), alt = Read(argv[i + 4]);
    FILE *fo = std::fopen(argv[i + 3], "wb");
    if (!fo) return 2;
    size_t p = 0;
    const auto word = [&] {
        int32_t v;
        std::memcpy(&v, &in[p], 4);
        p += 4;
        return v;
    };
    for (int32_t n = word(); n > 0; --n) {  // (the patched records)
        const int32_t k = word(), id = word(), off = word(), v = word();
        static constexpr int32_t kSize[5] = {0x60, 0x58, 0x30, 12, 0x98};
        std::vector<uint8_t> *const tab[5] = {&t->items, &t->magic, &t->passive, &t->fusion, &t->jobs};
        (*tab[k])[static_cast<size_t>(id * kSize[k] + off)] = static_cast<uint8_t>(v);
    }
    for (int32_t n = word(); n > 0; --n) {
        std::vector<int32_t> c(static_cast<size_t>(word()));
        std::memcpy(c.data(), &in[p], 4 * c.size());
        p += 4 * c.size();
        out.clear();
        Run(c, *t, layout, alt);
        const int32_t m = static_cast<int32_t>(out.size());
        std::fwrite(&m, 4, 1, fo);
        std::fwrite(out.data(), 4, out.size(), fo);
    }
    return std::fclose(fo) ? 2 : 0;
}
