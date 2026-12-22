// btlend_cases.cpp -- the C++ side of tools/parity/emu_btlend.py: runs the port's battle frame
// state machine and exit (game/battle_core.cpp, Milestone 57) on cases the emulator also runs.
//
//   btlend_cases <boot_data.dat> <cases.bin> <out.bin>
//   Each case (little endian):
//     s32 op, party_slots, key (KeyTrigger's result), touch (GetTouchInfo +0x10), btl_wait;
//     u64 battle_base, roster_base, menu_base, obj_base;
//     s32 script_load (BufferControl::Load), script_word, cursor_memory, roster_count, game_17608;
//     u64 arena_base, vt_item, vt_win; u8 arena[0x1000] (operator new's bump arena, 16-aligned);
//     s32 counts[0x280], order[0x280] (the bag); u8 roster[24][0x4c4]; u8 menu[0x400];
//     u8 objs[13][0x100]; u8 battle[0x8bd0]
//   op 1 BattleScene  2 GetBtlEndType  3 BattleResult  4 EndBattle  5 BattleSceneInit
//   Output per case: s32 ret, s32 n_calls, s32 calls[64], s32 counts[0x280], s32 order[0x280],
//     u8 roster[24][0x4c4], u8 menu[0x400], u8 objs[13][0x100], u8 battle[0x8bd0], u8 arena[0x1000].
//   Calls (codes as emu_btlend records them): 1 flag ReserveSoft, 2 key KeyTrigger, 3 se ReserveSE,
//     4 ch SoundCtrlClass::Stop, 5 id ReserveBGM, 10 InitBtl, 12 BattleMain, 13 IsBtlWait,
//     14 EndBattle, 20 p _FREE (low 31 bits), 21 2k+which MtxAnmCtrl::Release, 22 the palette run
//     (ResetPaletteEvent + DisposeImage on 12..0x1ff), 23 k App::releaseMemoryList, 24 mode ModeChange,
//     7 id the script word, 30 n InitEffectWork, 31 BufferControl::Load, 32 size operator new / new[],
//     33 / 34 off the MenuWidget / MenuItem constructor, 35 off the item list's virtual slot 2,
//     36 n JobsMenuItemListControl::Create (+0xb0 = arena + 0xf00), 37 h SetSize, 38 h JobsMenuButton, 39 off MenuWidget::AddItem,
//     40 k a window's virtual slot 2, 41 k a target widget's MenuWidget::Initialize.
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "game/battle_core.h"
#include "game/member_ability.h"

namespace ab = ffd::game::ability;
namespace btl = ffd::game::btl;

namespace {

constexpr size_t kMenuSize = 0x400, kObjSize = 0x100, kArenaSize = 0x1000;
constexpr int kCalls = 64;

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
        if (ok(4)) std::memcpy(&v, &b[p], 4);
        p += 4;
        return v;
    }
    uint64_t U64() {
        uint64_t v = 0;
        if (ok(8)) std::memcpy(&v, &b[p], 8);
        p += 8;
        return v;
    }
    void Bytes(void *dst, size_t n) {
        if (ok(n)) std::memcpy(dst, &b[p], n);
        p += n;
    }
};

int32_t Fnv(std::initializer_list<uint32_t> vals) {
    uint32_t v = 0x811c9dc5u;
    for (uint32_t x : vals) v = (v ^ x) * 0x01000193u;
    return static_cast<int32_t>(v & 0x7fffffffu);
}
uint32_t SHash(const std::string &str) {
    uint32_t v = 0x811c9dc5u;
    for (unsigned char ch : str) v = (v ^ ch) * 0x01000193u;
    return v & 0x7fffffffu;
}

struct CaseHooks : btl::Hooks {
    uint64_t roster_base = 0;
    int32_t key = 0, touch = 0, btl_wait = 0;
    int32_t script_load = 0, script_word = -1;
    uint64_t arena = 0, arena_next = 0, vt_item = 0, vt_win = 0;
    ab::GameState *g = nullptr;
    btl::Battle *bt = nullptr;
    std::vector<int32_t> calls;
    void Call(std::initializer_list<int32_t> v) { calls.insert(calls.end(), v.begin(), v.end()); }
    int Rand(int) override { return 0; }
    const ab::MemberImage *Member(uint64_t ptr) override {
        if (ptr < roster_base) return nullptr;
        const uint64_t d = ptr - roster_base;
        if (d % ab::kMemberSize || d / ab::kMemberSize >= static_cast<uint64_t>(ab::kRosterSize)) return nullptr;
        return &g->roster[static_cast<size_t>(d / ab::kMemberSize)];
    }
    std::string SystemMessage(int id) override { return "S" + std::to_string(id); }
    std::string MenuText(int32_t idx) override { return "MT" + std::to_string(idx); }
    int32_t InitScriptWord(int32_t id) override {
        Call({7, id});
        return script_word;
    }
    void InitEffectWork(int n) override { Call({30, n}); }
    bool ScriptBufferLoad() override {
        Call({31});
        return script_load != 0;
    }
    uint64_t NewMenuObject(uint64_t size) override {
        Call({32, static_cast<int32_t>(size)});
        const uint64_t p = arena_next;
        arena_next += (size + 15) & ~uint64_t{15};
        return p;
    }
    int32_t Off(uint64_t p) const { return static_cast<int32_t>(p - arena); }
    void MenuCtor(uint64_t p, int kind) override { Call({33 + kind, Off(p)}); }
    void MenuItemInit(uint64_t p) override { Call({35, Off(p)}); }
    void ItemListCreate(uint64_t p, int32_t n) override {  // the item array at arena +0xf00 into +0xb0
        Call({36, n});
        if (uint8_t *q = bt->Mem(p + 0xb0, 8)) {
            const uint64_t a = arena + 0xf00;
            std::memcpy(q, &a, 8);
        }
    }
    void ItemListSetSize(uint64_t, int32_t x, int32_t y, int32_t w, int32_t hh) override {
        Call({37, Fnv({static_cast<uint32_t>(x), static_cast<uint32_t>(y), static_cast<uint32_t>(w), static_cast<uint32_t>(hh)})});
    }
    void MenuButton(uint64_t p, int32_t a, int32_t id, int32_t b, const std::string *msg, int32_t x, int32_t y, int32_t w,
                    int32_t hh) override {
        Call({38, Fnv({static_cast<uint32_t>(Off(p)), static_cast<uint32_t>(a), static_cast<uint32_t>(id), static_cast<uint32_t>(b),
                       msg ? SHash(*msg) : 0u, static_cast<uint32_t>(x), static_cast<uint32_t>(y), static_cast<uint32_t>(w),
                       static_cast<uint32_t>(hh)})});
    }
    void MainWidgetAddItem(uint64_t item) override { Call({39, Off(item)}); }
    void OpenMenuWindow(int k) override { Call({40, k}); }
    void WidgetInitialize(int k) override { Call({41, k}); }
    uint64_t VTable(int which) override { return which ? vt_win : vt_item; }
    void ReserveSoft(int, bool flag) override { Call({1, flag ? 1 : 0}); }
    bool KeyTrigger(int k) override {
        Call({2, k});
        return key != 0;
    }
    void ReserveSE(int se) override { Call({3, se}); }
    void SoundStop(int ch) override { Call({4, ch}); }
    uint8_t TouchByte(int off) override { return off == 0x10 ? static_cast<uint8_t>(touch) : 0; }
    void ReserveBGM(int id) override { Call({5, id}); }
    int32_t SceneOverride(int which) override {
        Call({10 + which});
        return which == 3 ? btl_wait : 0;
    }
    void FreeMem(uint64_t p) override { Call({20, static_cast<int32_t>(p & 0x7fffffffu)}); }
    void AnmRelease(uint8_t *a, int which) override {
        Call({21, static_cast<int32_t>((a - bt->Act(0)) / static_cast<ptrdiff_t>(btl::kActSize)) * 2 + which});
    }
    void PaletteRelease() override { Call({22}); }
    void ReleaseMemoryList(int k) override { Call({23, k}); }
    void ModeChange(int32_t m) override { Call({24, m}); }
};

}  // namespace

int main(int argc, char **argv) {
    if (argc < 4) {
        std::fprintf(stderr, "usage: btlend_cases boot_data.dat cases.bin out.bin\n");
        return 2;
    }
    std::vector<uint8_t> boot, in;
    if (!ReadFile(argv[1], &boot) || !ReadFile(argv[2], &in)) return 2;
    auto t = std::make_unique<ab::Tables>();
    std::string err;
    if (!t->Parse(boot, &err)) {
        std::fprintf(stderr, "parse: %s\n", err.c_str());
        return 3;
    }
    std::FILE *out = std::fopen(argv[3], "wb");
    if (!out) return 2;
    Reader r{in};
    auto g = std::make_unique<ab::GameState>();
    g->t = t.get();
    auto bt = std::make_unique<btl::Battle>();
    std::vector<uint8_t> menu(kMenuSize), objs(btl::kActors * kObjSize), arena(kArenaSize);
    int cases = 0;
    while (r.ok(4)) {
        CaseHooks h;
        const int op = r.I32();
        bt->party_slots = r.I32();
        h.key = r.I32();
        h.touch = r.I32();
        h.btl_wait = r.I32();
        bt->base = r.U64();
        h.roster_base = r.U64();
        const uint64_t menu_base = r.U64(), obj_base = r.U64();
        h.script_load = r.I32();
        h.script_word = r.I32();
        bt->cursor_memory = r.I32();
        bt->roster_count = r.I32();
        bt->game_17608 = r.I32();
        h.arena = h.arena_next = r.U64();
        h.vt_item = r.U64();
        h.vt_win = r.U64();
        r.Bytes(arena.data(), arena.size());
        for (auto &v : g->item_count) v = r.I32();
        for (auto &v : g->item_order) v = r.I32();
        for (auto &m : g->roster) r.Bytes(m.data(), m.size());
        r.Bytes(menu.data(), menu.size());
        r.Bytes(objs.data(), objs.size());
        r.Bytes(bt->b.data(), bt->b.size());
        if (!r.ok(0)) break;
        h.g = g.get();
        h.bt = bt.get();
        bt->g = g.get();
        bt->h = &h;
        bt->roster_base = h.roster_base;
        bt->mem.clear();
        bt->mem.push_back({menu_base, menu.data(), menu.size()});
        bt->mem.push_back({obj_base, objs.data(), objs.size()});
        bt->mem.push_back({h.arena, arena.data(), arena.size()});
        int32_t ret = 0;
        switch (op) {
            case 1: btl::BattleScene(*bt); break;
            case 2: ret = btl::GetBtlEndType(*bt); break;
            case 3: btl::BattleResult(*bt); break;
            case 4: btl::EndBattle(*bt); break;
            case 5: btl::BattleSceneInit(*bt); break;
            default: return 4;
        }
        const int32_t nc = static_cast<int32_t>(h.calls.size());
        std::fwrite(&ret, 4, 1, out);
        std::fwrite(&nc, 4, 1, out);
        for (int i = 0; i < kCalls; ++i) {
            const int32_t v = i < nc ? h.calls[static_cast<size_t>(i)] : 0;
            std::fwrite(&v, 4, 1, out);
        }
        std::fwrite(g->item_count.data(), 4, g->item_count.size(), out);
        std::fwrite(g->item_order.data(), 4, g->item_order.size(), out);
        for (const auto &m : g->roster) std::fwrite(m.data(), 1, m.size(), out);
        std::fwrite(menu.data(), 1, menu.size(), out);
        std::fwrite(objs.data(), 1, objs.size(), out);
        std::fwrite(bt->b.data(), 1, bt->b.size(), out);
        std::fwrite(arena.data(), 1, arena.size(), out);
        ++cases;
    }
    std::fclose(out);
    std::printf("btlend_cases: %d cases\n", cases);
    return r.p == in.size() ? 0 : 5;
}
