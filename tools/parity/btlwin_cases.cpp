// btlwin_cases.cpp -- the C++ side of tools/parity/emu_btlwin.py: the port's battle windows, status marks, background and
// target steps (game/battle_windows.cpp, Milestone 112) on cases the emulator also runs.
//
//   btlwin_cases <boot_data.dat> <cases.bin> <out.bin>
//   Case: s32 op, a1, a2, language, party; s32 ext[16]; u64 battle, arena, objs; u8 arena[0x2000], objs[13][0x100],
//   battle[0x8bd0]. ext: 0..3 / 4..7 GetIconRect(0x88 / 0x89), 8 texture 2 set, 9 texture 12 set, 10 its +4, 11 / 12 its size,
//   13 / 14 the keys KeyTrigger / KeyRepeat answer.
//   Output: s32 result, n, calls[2400]; battle, objs, arena. The call codes: emu_btlwin.py.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "game/battle_windows.h"

namespace ab = ffd::game::ability;
namespace btl = ffd::game::btl;

namespace {

constexpr int kCalls = 2400;
constexpr size_t kArena = 0x2000, kObjs = 13 * 0x100;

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

struct Case {
    int32_t op, a1, a2, language, party, ext[16];
    uint64_t battle, arena, objs;
};

struct CaseGfx final : btl::Gfx {
    std::vector<int32_t> calls;
    const Case *c = nullptr;
    const btl::Battle *bt = nullptr;
    void Call(std::initializer_list<int32_t> v) { calls.insert(calls.end(), v.begin(), v.end()); }
    void GSetColor(uint32_t v, bool gfx) override { Call({gfx ? 7 : 8, static_cast<int32_t>(v)}); }
    void GFillRect(int32_t x, int32_t y, int32_t w, int32_t h) override { Call({9, x, y, w, h}); }
    void DrawWindow(int32_t x, int32_t y, int32_t w, int32_t h, int32_t a) override { Call({10, x, y, w, h, a}); }
    void DrawString(const std::string &s, int32_t x, int32_t y, int32_t al, bool gfx) override { Call({gfx ? 11 : 12, Hash(s), x, y, al}); }
    void DrawIcon(int32_t i, float x, float y, int32_t al, int32_t a, int32_t b, int32_t k) override {
        Call({13, i, Bits(x), Bits(y), al, a, b, k});
    }
    void DrawValueString(int32_t v, int32_t x, int32_t y, int32_t al) override { Call({14, v, x, y, al}); }
    void DrawBorderWindow(int32_t x, int32_t y, int32_t w, int32_t h, int32_t a, int32_t lit) override { Call({16, x, y, w, h, a, lit, 1, 0}); }
    void IconRect(int32_t icon, int32_t *r) override {
        Call({17, icon});
        for (int i = 0; i < 4; ++i) r[i] = c->ext[(icon == 0x89 ? 4 : 0) + i];
    }
    int32_t IconWidth(int32_t icon) override {
        Call({18, icon});
        return 10 + icon % 13;
    }
    int32_t StringWidth(const std::string &s) override {
        Call({19, Hash(s)});
        return static_cast<int32_t>(s.size()) * 9;
    }
    void DrawStringMultiLine(const std::string &s, int32_t x, int32_t y, int32_t al, int32_t n) override { Call({20, Hash(s), x, y, al, n}); }
    void DrawBtlStatusAnime(int32_t k, int32_t t, float x, float y, int32_t f, int32_t a) override { Call({21, k, t, Bits(x), Bits(y), f, a}); }
    bool Texture(int32_t slot, bool *loaded, int32_t *size) override {
        if (slot == 2) return c->ext[8] != 0;
        *loaded = c->ext[10] != 0;
        size[0] = c->ext[11], size[1] = c->ext[12];
        return c->ext[9] != 0;
    }
    void DrawImageEx(int32_t slot, const float *f, int32_t flip, uint32_t col, int32_t mode) override {
        Call({22, slot});
        for (int i = 0; i < 8; ++i) Call({Bits(f[i])});
        Call({flip, static_cast<int32_t>(col), mode});
    }
    void EfcDraw(uint64_t e) override { Call({23, static_cast<int32_t>(e - c->arena)}); }
    std::string SystemMessage(int32_t id) override { return "S" + std::to_string(id); }
    std::string MemberName(int32_t id) override { return "N" + std::to_string(id); }
    std::string MemberNameAt(uint64_t p) override {
        const uint8_t *m = bt->Mem(p, 8);
        return m ? std::string(reinterpret_cast<const char *>(m)) : std::string();
    }
    std::string UserMemberString(uint64_t p, int32_t k) override { return "U" + std::to_string(p - c->arena) + "_" + std::to_string(k); }
    std::string EnemyName(int32_t id) override { return "E" + std::to_string(id); }
    std::string ItemText(int32_t id, int32_t w) override { return (w ? "IT" : "I") + std::to_string(id); }
    std::string MagicText(int32_t id, int32_t w) override { return (w ? "MT" : "M") + std::to_string(id); }
};

struct NoHooks final : btl::Hooks {
    int Rand(int) override { return 0; }
    std::string SystemMessage(int) override { return {}; }
    const ab::MemberImage *Member(uint64_t) override { return nullptr; }
};

std::vector<uint8_t> ReadAll(const char *path) {
    std::vector<uint8_t> v;
    if (std::FILE *f = std::fopen(path, "rb")) {
        uint8_t buf[65536];
        for (size_t n; (n = std::fread(buf, 1, sizeof buf, f)) > 0;) v.insert(v.end(), buf, buf + n);
        std::fclose(f);
    }
    return v;
}

bool Key(void *ctx, int32_t mask, bool repeat) {
    auto *g = static_cast<CaseGfx *>(ctx);
    g->Call({repeat ? 31 : 30, mask});
    return (g->c->ext[repeat ? 14 : 13] & mask) != 0;
}

}  // namespace

int main(int argc, char **argv) {
    if (argc < 4) return 2;
    btl::g_windows_canary = std::getenv("EMU_WINDOWS_CANARY") != nullptr;
    auto t = std::make_unique<ab::Tables>();
    std::string err;
    if (!t->Parse(ReadAll(argv[1]), &err)) return 3;
    auto g = std::make_unique<ab::GameState>();
    g->t = t.get();
    std::FILE *in = std::fopen(argv[2], "rb"), *out = std::fopen(argv[3], "wb");
    if (!in || !out) return 2;
    auto bt = std::make_unique<btl::Battle>();
    NoHooks hooks;
    std::vector<uint8_t> arena(kArena), objs(kObjs);
    int n = 0;
    for (;;) {
        int32_t h[21];
        uint64_t b[3];
        if (std::fread(h, 4, 21, in) != 21 || std::fread(b, 8, 3, in) != 3) break;
        Case c{h[0], h[1], h[2], h[3], h[4], {}, b[0], b[1], b[2]};
        std::memcpy(c.ext, h + 5, sizeof c.ext);
        if (std::fread(arena.data(), 1, kArena, in) != kArena || std::fread(objs.data(), 1, kObjs, in) != kObjs ||
            std::fread(bt->b.data(), 1, bt->b.size(), in) != bt->b.size())
            return 4;
        bt->base = c.battle;
        bt->g = g.get();
        bt->h = &hooks;
        bt->language = c.language;
        bt->party_slots = c.party;
        bt->mem.clear();
        bt->mem.push_back({c.arena, arena.data(), arena.size()});
        bt->mem.push_back({c.objs, objs.data(), objs.size()});
        CaseGfx x;
        x.c = &c;
        x.bt = bt.get();
        int32_t r = 0;
        const bool on = c.a2 != 0;
        const uint8_t *act = bt->Act(c.a1 >= 0 && c.a1 < 13 ? c.a1 : 0);
        switch (c.op) {
            case 1: btl::DrawPlayerParamWindow(*bt, x); break;
            case 2: btl::DrawPlayerParamWindowTargetMode(*bt, x); break;
            case 3: btl::DrawSkillInfoWindow(*bt, x); break;
            case 4: btl::BattleScaduleWinDraw(*bt, x); break;
            case 5: btl::StatusDispDraw(*bt, x); break;
            case 6: btl::DrawBtlBg(*bt, x); break;
            case 7: btl::ScreenEffectDraw(x, bt->b.data() + 0x50, 1, 2, 3, 4); break;
            case 8: btl::TopMessageDraw(*bt, x); break;
            case 9: btl::DrawEnemyParamWindow(*bt, x); break;
            case 10: btl::DrawPlayerErrorStatusIcon(x, act, c.a2, 77); break;
            case 11: r = btl::MovePlayerTargetCursor(*bt, c.a1); break;
            case 12: r = btl::MoveEnemyTargetCursor(*bt, c.a1); break;
            case 13: {
                bool se = false;
                r = btl::GetCursorMove(*bt, Key, &x, &se);
                if (se) x.Call({32, 1});
                break;
            }
            case 14: r = btl::CalcYuukouTarget(*bt); break;
            case 15: btl::SetTargetBufAtk(*bt); break;
            case 16: btl::SetTargetBufRefrec(*bt); break;
            case 17: btl::SetTargetBufLast(*bt, on ? bt->ActPtr(c.a1) : 0); break;
            case 18: btl::BscSetDrawFlag(*bt, c.a1, on); break;
            case 19: btl::BscSetDrawFlagOf(*bt, act, on); break;
            case 20: btl::ScreenEffectExec(bt->b.data() + 0x50); break;
            case 21: r = btl::IsMagicStatusIconDraw(*bt, c.a1); break;
            case 22: r = btl::IsTargetModeEnable(*bt, c.a1); break;
            default: return 5;
        }
        const int32_t cnt = static_cast<int32_t>(x.calls.size());
        x.calls.resize(kCalls);
        std::fwrite(&r, 4, 1, out);
        std::fwrite(&cnt, 4, 1, out);
        std::fwrite(x.calls.data(), 4, kCalls, out);
        std::fwrite(bt->b.data(), 1, bt->b.size(), out);
        std::fwrite(objs.data(), 1, objs.size(), out);
        ++n;
    }
    std::fclose(in);
    std::fclose(out);
    std::printf("btlwin_cases: %d cases\n", n);
    return 0;
}
