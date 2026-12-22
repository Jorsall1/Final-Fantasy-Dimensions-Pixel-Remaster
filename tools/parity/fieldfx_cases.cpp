// fieldfx_cases.cpp -- the port side of tools/parity/emu_fieldfx.py (Milestone 103): game/field_fx.cpp (the shake,
// the fade / flash block, GetSceneEffectActive, SortIndexOfChara / IndexSort / DrawMapAll, CallItemEvent).
//
// usage: fieldfx_cases [--canary] <cases.bin> <out.bin>   (every value a LE int32; the layout is emu_fieldfx.py's)
//
// This software may be modified and distributed under the terms of the MIT license.
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "game/field_fx.h"

namespace fx = ffd::game::fieldfx;
namespace fc = ffd::game::fieldchr;

namespace {

bool g_canary = false;

struct In {
    std::vector<int32_t> v;
    size_t p = 0;
    int32_t I() {
        if (p >= v.size()) {
            std::fprintf(stderr, "fieldfx_cases: input ends early\n");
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
};

std::vector<int32_t> out;
void O(int32_t x) { out.push_back(x); }

// The log: entries of 6 words.
std::vector<std::array<int32_t, 6>> logv;
void L(int32_t k, int32_t a = 0, int32_t b = 0, int32_t c = 0, int32_t d = 0, int32_t e = 0) {
    logv.push_back({k, a, b, c, d, e});
}
void FlushLog() {
    O(static_cast<int32_t>(logv.size()));
    for (const auto &e : logv)
        for (int32_t x : e) O(x);
    logv.clear();
}

struct FxHost final : fx::Host, fx::FadeGfx {
    std::vector<int32_t> rands;
    size_t ri = 0;
    int32_t ids[16][2] = {};
    void AddTrigger(int32_t kind, int32_t param) override { L(1, kind, param); }
    int32_t Rand(int32_t n) override {
        L(2, n);
        const uint32_t raw = ri < rands.size() ? static_cast<uint32_t>(rands[ri++]) : 0u;
        return n > 0 ? static_cast<int32_t>(raw % static_cast<uint32_t>(n)) : 0;
    }
    bool CharaSlotOfEventID(int32_t id, int32_t *slot) override {
        L(7, id);
        for (auto &e : ids)
            if (e[0] == id && e[1] != -999) {
                *slot = e[1];
                return true;
            }
        return false;
    }
    void DrawWipe(int32_t mode, int32_t counter, int32_t length, bool in) override { L(3, mode, counter, length, in); }
    void SetColor(int32_t color) override { L(4, color); }
    void FillRect(int32_t x, int32_t y, int32_t w, int32_t h) override { L(5, x, y, w, h); }
};

void CaseShakeFade(In &in) {
    FxHost h;
    fx::Shake s;
    fx::Fade f;
    for (auto &w : s.w) w = in.I();
    for (auto &w : f.w) w = in.I();
    const uint8_t fc69 = static_cast<uint8_t>(in.I());
    const int32_t nr = in.I();
    for (int32_t i = 0; i < nr; ++i) h.rands.push_back(in.I());
    for (auto &e : h.ids) {
        e[0] = in.I();
        e[1] = in.I();
    }
    fx::SceneWords sw;
    sw.msg_state = in.I();
    sw.msg_flags = in.I();
    sw.obl_age = in.I();
    sw.obl_frames = in.I();
    sw.zoom_age = in.I();
    sw.zoom_frames = in.I();
    sw.sentence = in.I() != 0;
    const int32_t nops = in.I();
    for (int32_t k = 0; k < nops; ++k) {
        const int32_t op = in.I();
        int32_t a[16];
        for (auto &x : a) x = in.I();
        int32_t wait[6] = {0x5a5a5a5a, 0x5a5a5a5a, 0x5a5a5a5a, 0x5a5a5a5a, 0x5a5a5a5a, 0x5a5a5a5a};
        switch (op) {
            case 0: fx::InitShakeInfo(s); break;
            case 1: {
                uint8_t line[64];
                std::memcpy(line, a, 64);
                fx::MoveScriptFx(h, s, f, line, wait);
                break;
            }
            case 2:
                fx::MoveShake(h, s);
                if (g_canary && s.w[1] == 0) s.w[6] = s.w[6] + 1;  // canary: the triangle wave one pixel off
                break;
            case 3: fx::InitFadeInfo(f); break;
            case 4: fx::SetFade(f, a[0], a[1], a[2], a[3]); break;
            case 5: fx::MoveFade(h, f); break;
            case 6: fx::DrawFade(h, f, fc69); break;
            case 7:
                sw.fade_state = f.w[0];
                sw.shake_mode = s.w[0];
                L(6, fx::GetSceneEffectActive(sw));
                break;
            default: std::fprintf(stderr, "fieldfx_cases: op %d\n", op); std::exit(3);
        }
        for (int32_t w : s.w) O(w);
        for (int32_t w : f.w) O(w);
        for (int32_t w : wait) O(w);
        FlushLog();
    }
}

struct SortH final : fx::SortHost, fx::MapAllGfx {
    std::vector<int32_t> keys;
    fc::Layer layers[4];
    std::vector<uint16_t> chips[4];
    std::vector<uint8_t> attr[4];
    int32_t scroll[8][12] = {};
    int32_t chipflags[2][256] = {};
    int32_t effect[32] = {};
    fc::Chara charas[64];
    int8_t fconst[512] = {};
    std::vector<float> ratios;
    size_t ri = 0;
    int32_t EffectKey(int32_t i) override { return keys.at(static_cast<size_t>(i)); }
    const fc::Layer &LayerAt(int32_t j) override { return layers[j & 3]; }
    int32_t LayerScroll(int32_t layer, int32_t axis) override { return scroll[(layer + 1) & 7][axis]; }
    uint32_t ChipFlags(uint32_t hi, uint32_t lo) override { return static_cast<uint32_t>(chipflags[hi & 1][lo & 255]); }
    uint32_t AttrEffect(uint8_t a) override { return static_cast<uint32_t>(effect[a & 31]); }
    const fc::Chara &CharaAt(int32_t k) override { return charas[k & 63]; }
    int8_t ConstByte(int32_t off) override { return fconst[off & 511]; }
    void UnProjectRatio(const float v[3], float o[4]) override {
        int32_t b[3];
        std::memcpy(b, v, 12);
        L(10, b[0], b[1], b[2]);
        o[0] = o[1] = 0.f;
        o[2] = ri < ratios.size() ? ratios[ri++] : 0.f;
        o[3] = 1.f;
    }
    void SetDepthTest(bool on) override { L(11, on); }
    void DrawEffect(int32_t i) override { L(12, i); }
    void DrawChara(int32_t k) override { L(13, k); }
    void DrawMapChips(int32_t j, int32_t x, int32_t y) override { L(14, j, x, y); }
    int32_t ScrollCur(int32_t j, int32_t axis) override { return scroll[(j + 1) & 7][10 + axis]; }
};

void CaseSort(In &in) {
    static SortH h;
    h = SortH{};
    fx::SortView v;
    v.mode3d = in.I();
    v.effect_count = in.I();
    v.fl0 = static_cast<uint8_t>(in.I());
    v.shake_x = in.I();
    v.shake_y = in.I();
    v.shake_bits[0] = static_cast<uint32_t>(in.I());
    v.shake_bits[1] = static_cast<uint32_t>(in.I());
    v.map_w = in.I();
    v.map_h = in.I();
    v.split = in.I();
    v.layer_count = in.I();
    v.scale_x = in.F();
    v.scale_y = in.F();
    v.fine_x = in.F();
    v.fine_y = in.F();
    v.g8 = in.I();
    for (int32_t i = 0; i < v.effect_count; ++i) h.keys.push_back(in.I());
    const int32_t cells = 256;
    for (int32_t j = 0; j < 4; ++j) {
        fc::Layer &L0 = h.layers[j];
        L0.has_chips = static_cast<uint8_t>(in.I());
        L0.has_attr = static_cast<uint8_t>(in.I());
        L0.loop_x = static_cast<uint8_t>(in.I());
        L0.loop_y = static_cast<uint8_t>(in.I());
        h.chips[j].resize(cells);
        h.attr[j].resize(cells);
        for (auto &c : h.chips[j]) c = static_cast<uint16_t>(in.I());
        for (auto &c : h.attr[j]) c = static_cast<uint8_t>(in.I());
        L0.chips = h.chips[j].data();
        L0.attr = h.attr[j].data();
    }
    for (auto &r : h.scroll)
        for (auto &w : r) w = in.I();
    for (auto &r : h.chipflags)
        for (auto &w : r) w = in.I();
    for (auto &w : h.effect) w = in.I();
    for (auto &c : h.charas)
        for (auto &w : c.w) w = in.I();
    for (auto &b : h.fconst) b = static_cast<int8_t>(in.I());
    const int32_t nr = in.I();
    for (int32_t i = 0; i < nr; ++i) h.ratios.push_back(in.F());
    if (g_canary) v.split = v.split + 1;  // canary: the layer split one layer higher
    fx::DrawMapAll(h, h, v);
    FlushLog();
}

struct ItemH final : fx::ItemEventHost {
    uint32_t flags[16] = {};
    int32_t common = 0, map = 0;
    std::vector<int32_t> ids;
    void OrFlagWord(int32_t i, uint32_t bits) override { flags[i & 15] |= bits; }
    void CallCommonEvent(int32_t id) override { L(20, id); }
    int32_t GetCommonEventCount() override { return common; }
    int32_t MapEventCount() override { return map; }
    int32_t GetEventID(int32_t i) override {
        L(21, i);
        return i >= 0 && static_cast<size_t>(i) < ids.size() ? ids[static_cast<size_t>(i)] : -1;
    }
    void MoveEvent(int32_t i, bool go) override { L(22, i, go); }
};

void CaseItem(In &in) {
    ItemH h;
    for (auto &w : h.flags) w = static_cast<uint32_t>(in.I());
    uint8_t fconst[0x40];
    for (auto &b : fconst) b = static_cast<uint8_t>(in.I());
    const int32_t item = in.I();
    h.common = in.I();
    h.map = in.I();
    const int32_t n = in.I();
    for (int32_t i = 0; i < n; ++i) h.ids.push_back(in.I());
    fx::CallItemEvent(h, fconst, item);
    for (uint32_t w : h.flags) O(static_cast<int32_t>(w));
    FlushLog();
}

int32_t Bits(float f) {
    int32_t i;
    std::memcpy(&i, &f, 4);
    return i;
}

struct EncG final : fx::EncountGfx {
    float mtx[16] = {};
    int32_t color = 0;
    void SetDepthTest(bool on) override { L(11, on); }
    void DrawMapField(float z) override { L(30, Bits(z)); }
    void PushMatrix() override { L(31); }
    void PopMatrix() override { L(32); }
    void Set3DMode() override { L(33); }
    void SetMatrixMode(int32_t m) override { L(34, m); }
    void LoadIdentity() override { L(35); }
    void Ortho(float l, float r, float b, float t, float n, float f) override {
        L(36, Bits(l), Bits(r), Bits(b), Bits(t), Bits(n));
        L(36, Bits(f));
    }
    void CalcTransposeMatrix(float out[16]) override {
        L(37);
        std::memcpy(out, mtx, sizeof(mtx));
    }
    void Scale(float x, float y, float z, float w) override { L(38, Bits(x), Bits(y), Bits(z), Bits(w)); }
    void DrawPlayer() override { L(13, player); }
    void DrawFade() override { L(39); }
    void DrawEfc() override { L(12, 0); }
    void SetColorWord(int32_t c) override { color = c; }
    void FillRect(int32_t x, int32_t y, int32_t w, int32_t h) override { L(40, x, y, w, h, color); }
    int32_t player = 0;
};

void CaseEncount(In &in) {
    EncG g;
    fx::Encount e;
    fx::EncountView v;
    for (auto &w : e.w) w = in.I();
    v.w = in.F();
    v.h = in.F();
    v.s14 = in.F();
    v.mode3d = in.I();
    v.player_flags = in.I();
    for (auto &f : v.scale) f = in.F();
    for (auto &f : v.save) f = in.F();
    for (auto &f : v.mtx) f = in.F();
    for (auto &f : v.fine) f = in.F();
    v.efc = in.I() != 0;
    g.player = in.I();
    for (auto &f : g.mtx) f = in.F();
    const int32_t nops = in.I();
    for (int32_t k = 0; k < nops; ++k) {
        const int32_t op = in.I(), a0 = in.I(), a1 = in.I(), a2 = in.I(), a3 = in.I();
        v.fb9c = e.w[4];
        if (op == 0) fx::SetEncountEffect(e, a0);
        else if (op == 1) fx::MoveEncountEffect(e);
        else if (op == 2) fx::DrawEncountEffect(g, v, e);
        else fx::DrawEncountEffect(g, v, a0, a1, a2, a3);
        if (g_canary && op == 0) e.w[2] += 1;  // canary: the transition one tick longer
        for (int32_t w : e.w) O(w);
        O(v.player_flags);
        for (float f : v.scale) O(Bits(f));
        for (float f : v.save) O(Bits(f));
        for (float f : v.mtx) O(Bits(f));
        for (float f : v.fine) O(Bits(f));
        FlushLog();
    }
}

struct WipeG final : fx::WipeGfx {
    int32_t color = 0x5a5a5a5a;
    void SetColor(int32_t c) override { color = c; }
    void FillRect(int32_t x, int32_t y, int32_t w, int32_t h) override { L(40, x, y, w, h, color); }
    void FillRect4(int32_t x, int32_t y, int32_t w, int32_t h, int32_t tl, int32_t tr, int32_t bl, int32_t br) override {
        L(42, x, y, w, h);
        L(43, tl, tr, bl, br);
    }
};

void CaseWipe(In &in) {
    const int32_t n = in.I();
    for (int32_t k = 0; k < n; ++k) {
        WipeG g;
        const int32_t mode = in.I(), counter = in.I(), length = in.I(), inn = in.I();
        fx::DrawWipe(g, mode, counter, length, inn != 0);
        if (g_canary && mode == 0) L(42, 0, 0);  // canary: one more curtain call
        O(g.color);
        FlushLog();
    }
}

struct FogG final : fx::FogGfx {
    void SetFogEnable(bool on) override { L(50, on); }
    void SetFogLinear(float a, float b) override { L(51, Bits(a), Bits(b)); }
    void SetFogColor(float r, float g, float b, float a) override { L(52, Bits(r), Bits(g), Bits(b), Bits(a)); }
};

void CaseFog(In &in) {
    uint8_t fc[0x100];
    for (auto &b : fc) b = static_cast<uint8_t>(in.I());
    const float start = in.F(), h = in.F();
    const int32_t obl = in.I();
    fx::Fog f;
    f.color = in.I();
    for (auto &w : f.w) w = in.I();
    const int32_t init = in.I();
    if (init) fx::InitFog(f, fc);
    FogG g;
    fx::Set3DFog(g, f, fc, start, h, obl);
    if (g_canary && fc[0x9e] == 7) f.w[0] ^= 1;  // canary: the fog end one ulp off
    O(f.color);
    for (int32_t w : f.w) O(w);
    FlushLog();
}

}  // namespace

int main(int argc, char **argv) {
    int a = 1;
    if (a < argc && std::strcmp(argv[a], "--canary") == 0) {
        g_canary = true;
        ++a;
    }
    if (argc - a != 2) {
        std::fprintf(stderr, "usage: fieldfx_cases [--canary] <cases.bin> <out.bin>\n");
        return 2;
    }
    FILE *fi = std::fopen(argv[a], "rb");
    if (!fi) return 2;
    In in;
    int32_t x;
    while (std::fread(&x, 4, 1, fi) == 1) in.v.push_back(x);
    std::fclose(fi);
    const int32_t n = in.I();
    for (int32_t c = 0; c < n; ++c) {
        const int32_t kind = in.I();
        if (kind == 1) CaseShakeFade(in);
        else if (kind == 4) CaseSort(in);
        else if (kind == 5) CaseItem(in);
        else if (kind == 6) CaseEncount(in);
        else if (kind == 7) CaseWipe(in);
        else if (kind == 8) CaseFog(in);
        else {
            std::fprintf(stderr, "fieldfx_cases: kind %d\n", kind);
            return 3;
        }
    }
    FILE *fo = std::fopen(argv[a + 1], "wb");
    if (!fo) return 2;
    std::fwrite(out.data(), 4, out.size(), fo);
    std::fclose(fo);
    return 0;
}
