// btldraw_cases.cpp -- the C++ side of tools/parity/emu_btldraw.py: runs the port's battle scene draw and
// teardown (game/battle_draw.cpp, Milestone 58) on cases the emulator also runs.
//
//   btldraw_cases <boot_data.dat> <cases.bin> <out.bin>
//   Each case (little endian):
//     s32 op, game_17568; u32 gfx_color; u64 battle_base, arena_base, obj_base, efc_head;
//     u8 arena[0x2000]; u8 objs[13][0x100]; u8 battle[0x8bd0]
//   op 1 BattleSceneDraw 2 BattleDraw 3 BattleResultDraw 4 BattleMenuDraw 5 DrawMenuActCursor
//      6..9 DrawBattleMenuMain / Skill / Item / EquipChange 10 BattleSceneEnd
//   Output per case: s32 gfx_color, s32 n_calls, s32 0, s32 calls[160], u8 battle[0x8bd0], u8 arena[0x2000].
//   Calls (codes as emu_btldraw records them; floats as raw bits, strings FNV-hashed, addresses as
//   arena offsets): 1 on SetDepthTest, 2 PushMatrix, 3 PopMatrix, 4 f Flip, 5 x y z Translate,
//   6 x y w h colour MtxGraphics3D::FillRect, 7 c / 8 c GameClass::SetColor (gfx / no gfx),
//   9 x y w h GameClass::FillRect, 10 x y w h a DrawWindow, 11 / 12 s x y align DrawString (gfx / no gfx),
//   13 icon x y align a b c DrawIcon, 14 v x y align DrawValueString, 15 kind frame flip x y a
//   DrawBtlIconAnime, 16 particles, 17 sprite Reset, 18 SetAnimeManager, 19 SetObjctManager,
//   20 efc layer SetEffect, 21 Sort, 22 sprite Draw, 30 DrawBtlBg, 31 StatusDispDraw, 32 off x y w h
//   ScreenEffectDraw, 33 TopMessageDraw, 34 BottomMsgDraw, 35 DrawPlayerParamWindowTargetMode,
//   36 DrawSkillInfoWindow, 37 DrawPlayerParamWindow, 38 DrawEnemyParamWindow, 39 BattleScaduleWinDraw,
//   40 SelectTargetDraw (stubbed; op 12 runs it), 43 x y flip alpha GameClass::DrawCursor, 41 w MenuWidget::Draw, 42 id GetCommandAbilityData, 50 p _FREE (low 31 bits),
//   51 ReleaseEffectWork, 52 BufferControl::Release, 53 w MenuWidget::Finalize, 54 w ~MenuWidget,
//   55 w ~MenuItem, 56 w JobsMenuListControl::Release, 57 p operator delete, 58 p operator delete[].
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "game/battle_core.h"
#include "game/member_ability.h"

namespace ab = ffd::game::ability;
namespace btl = ffd::game::btl;

namespace {

constexpr size_t kObjSize = 0x100, kArenaSize = 0x2000;
constexpr int kCalls = 160;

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

int32_t SHash(const std::string &str) {
    uint32_t v = 0x811c9dc5u;
    for (unsigned char ch : str) v = (v ^ ch) * 0x01000193u;
    return static_cast<int32_t>(v & 0x7fffffffu);
}
int32_t Bits(float f) {
    int32_t v;
    std::memcpy(&v, &f, 4);
    return v;
}

struct Rec {
    std::vector<int32_t> calls;
    uint64_t arena = 0;
    void Call(std::initializer_list<int32_t> v) { calls.insert(calls.end(), v.begin(), v.end()); }
    int32_t Off(uint64_t p) const { return static_cast<int32_t>(static_cast<uint32_t>(p - arena)); }
};

struct CaseGfx : btl::Gfx {
    Rec *r = nullptr;
    uint64_t efc_head = 0;
    btl::Battle *bt = nullptr;
    bool direct_std = false;  // op 12 runs SelectTargetDraw itself (else op 40 records the stubbed call)
    void DrawCursor(int32_t x, int32_t y, int32_t f, int32_t a) override { r->Call({43, x, y, f, a}); }
    void SetTargetAct(uint64_t act) override {
        for (int i = 0; i < 8; ++i) bt->b[0x7c60 + static_cast<size_t>(i)] = static_cast<uint8_t>(act >> (8 * i));
    }
    void SetDepthTest(bool on) override { r->Call({1, on ? 1 : 0}); }
    void PushMatrix() override { r->Call({2}); }
    void PopMatrix() override { r->Call({3}); }
    void Flip(int f) override { r->Call({4, f}); }
    void Translate(float x, float y, float z) override { r->Call({5, Bits(x), Bits(y), Bits(z)}); }
    void FillRect(int32_t x, int32_t y, int32_t w, int32_t h) override {
        r->Call({6, x, y, w, h, static_cast<int32_t>(color)});
    }
    void GSetColor(uint32_t c, bool with_gfx) override { r->Call({with_gfx ? 7 : 8, static_cast<int32_t>(c)}); }
    void GFillRect(int32_t x, int32_t y, int32_t w, int32_t h) override { r->Call({9, x, y, w, h}); }
    void DrawWindow(int32_t x, int32_t y, int32_t w, int32_t h, int32_t a) override { r->Call({10, x, y, w, h, a}); }
    void DrawString(const std::string &s, int32_t x, int32_t y, int32_t align, bool with_gfx) override {
        r->Call({with_gfx ? 11 : 12, SHash(s), x, y, align});
    }
    void DrawIcon(int32_t icon, float x, float y, int32_t align, int32_t a, int32_t b, int32_t c) override {
        r->Call({13, icon, Bits(x), Bits(y), align, a, b, c});
    }
    void DrawValueString(int32_t v, int32_t x, int32_t y, int32_t align) override { r->Call({14, v, x, y, align}); }
    void DrawBtlIconAnime(int32_t kind, int32_t frame, int32_t flip, float x, float y, int32_t a) override {
        r->Call({15, kind, frame, flip, Bits(x), Bits(y), a});
    }
    void ParticleDraw() override { r->Call({16}); }
    void SpriteReset() override { r->Call({17}); }
    void SpriteSetAnimeManager() override { r->Call({18}); }
    void SpriteSetObjctManager() override { r->Call({19}); }
    void SpriteSetEffect(uint64_t efc, int32_t layer) override { r->Call({20, r->Off(efc), layer}); }
    void SpriteSort() override { r->Call({21}); }
    void SpriteDraw() override { r->Call({22}); }
    uint64_t EfcHead() override { return efc_head; }
    void DrawBtlBg() override { r->Call({30}); }
    void StatusDispDraw() override { r->Call({31}); }
    void ScreenEffectDraw(int32_t off, int32_t x, int32_t y, int32_t w, int32_t h) override {
        r->Call({32, off, x, y, w, h});
    }
    void FontSetSize(int32_t size) override { r->Call({59, size}); }
    void GetIconSize(int32_t icon) override { r->Call({60, icon}); }
    void TopMessageDraw() override { r->Call({33}); }
    void BottomMsgDraw() override { r->Call({34}); }
    void DrawPlayerParamWindowTargetMode() override { r->Call({35}); }
    void DrawSkillInfoWindow() override { r->Call({36}); }
    void DrawPlayerParamWindow() override { r->Call({37}); }
    void DrawEnemyParamWindow() override { r->Call({38}); }
    void BattleScaduleWinDraw() override { r->Call({39}); }
    bool SelectTargetDrawOverride() override {
        if (direct_std) return false;
        r->Call({40});
        return true;
    }
    void MenuWidgetDraw(uint64_t w) override { r->Call({41, r->Off(w)}); }
    void GetCommandAbilityData(int32_t id) override { r->Call({42, id}); }
    std::string SystemMessage(int32_t id) override { return "S" + std::to_string(id); }
    std::string MenuText(int32_t idx) override { return "MT" + std::to_string(idx); }
    std::string ItemName(int32_t id) override { return "I" + std::to_string(id); }
};

struct CaseHooks : btl::Hooks {
    Rec *r = nullptr;
    int Rand(int) override { return 0; }
    const ab::MemberImage *Member(uint64_t) override { return nullptr; }
    std::string SystemMessage(int id) override { return "S" + std::to_string(id); }
    void FreeMem(uint64_t p) override { r->Call({50, static_cast<int32_t>(p & 0x7fffffffu)}); }
    void ReleaseEffectWork() override { r->Call({51}); }
    void ScriptBufferRelease() override { r->Call({52}); }
    void MenuWidgetFinalize(uint64_t p) override { r->Call({53, r->Off(p)}); }
    void MenuWidgetDtor(uint64_t p) override { r->Call({54, r->Off(p)}); }
    void MenuItemDtor(uint64_t p) override { r->Call({55, r->Off(p)}); }
    void ListControlRelease(uint64_t p) override { r->Call({56, r->Off(p)}); }
    void OperatorDelete(uint64_t p) override { r->Call({57, r->Off(p)}); }
    void OperatorDeleteArray(uint64_t p) override { r->Call({58, r->Off(p)}); }
};

}  // namespace

int main(int argc, char **argv) {
    if (argc < 4) {
        std::fprintf(stderr, "usage: btldraw_cases boot_data.dat cases.bin out.bin\n");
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
    btl::g_target_canary = std::getenv("EMU_TARGET_CANARY") != nullptr;
    std::FILE *out = std::fopen(argv[3], "wb");
    if (!out) return 2;
    Reader r{in};
    auto g = std::make_unique<ab::GameState>();
    g->t = t.get();
    auto bt = std::make_unique<btl::Battle>();
    std::vector<uint8_t> objs(btl::kActors * kObjSize), arena(kArenaSize);
    int cases = 0;
    while (r.ok(4)) {
        Rec rec;
        CaseGfx gfx;
        CaseHooks h;
        gfx.r = h.r = &rec;
        gfx.bt = bt.get();
        const int op = r.I32();
        bt->game_17568 = r.I32();
        gfx.color = static_cast<uint32_t>(r.I32());
        bt->base = r.U64();
        rec.arena = r.U64();
        const uint64_t obj_base = r.U64();
        gfx.efc_head = r.U64();
        r.Bytes(arena.data(), arena.size());
        r.Bytes(objs.data(), objs.size());
        r.Bytes(bt->b.data(), bt->b.size());
        if (!r.ok(0)) break;
        bt->g = g.get();
        bt->h = &h;
        bt->mem.clear();
        bt->mem.push_back({rec.arena, arena.data(), arena.size()});
        bt->mem.push_back({obj_base, objs.data(), objs.size()});
        switch (op) {
            case 1: btl::BattleSceneDraw(*bt, gfx); break;
            case 2: btl::BattleDraw(*bt, gfx); break;
            case 3: btl::BattleResultDraw(*bt, gfx); break;
            case 4: btl::BattleMenuDraw(*bt, gfx); break;
            case 5: btl::DrawMenuActCursor(*bt, gfx); break;
            case 6: btl::DrawBattleMenuMain(*bt, gfx); break;
            case 7: btl::DrawBattleMenuSkill(*bt, gfx); break;
            case 8: btl::DrawBattleMenuItem(*bt, gfx); break;
            case 9: btl::DrawBattleMenuEquipChange(*bt, gfx); break;
            case 10: btl::BattleSceneEnd(*bt); break;
            case 11: btl::BottomMsgDraw(*bt, gfx); break;
            case 12: btl::SelectTargetDraw(*bt, gfx); break;
            default: return 4;
        }
        const int32_t head[3] = {static_cast<int32_t>(gfx.color), static_cast<int32_t>(rec.calls.size()), 0};
        std::fwrite(head, 4, 3, out);
        for (int i = 0; i < kCalls; ++i) {
            const int32_t v = i < static_cast<int>(rec.calls.size()) ? rec.calls[static_cast<size_t>(i)] : 0;
            std::fwrite(&v, 4, 1, out);
        }
        std::fwrite(bt->b.data(), 1, bt->b.size(), out);
        std::fwrite(arena.data(), 1, arena.size(), out);
        ++cases;
    }
    std::fclose(out);
    std::printf("btldraw_cases: %d cases\n", cases);
    return r.p == in.size() ? 0 : 5;
}
