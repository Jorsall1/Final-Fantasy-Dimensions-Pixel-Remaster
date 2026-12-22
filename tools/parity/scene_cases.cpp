// scene_cases.cpp -- the port side of tools/parity/emu_scene.py (Milestone 107): game/field_window.cpp,
// game/field_pause.cpp and game/mtx_particle.cpp.
//
// usage: scene_cases [--canary] <cases.bin> <out.bin>   (LE int32 values; the layouts are emu_scene.py's gen_* functions)
//
// This software may be modified and distributed under the terms of the MIT license.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "game/field_mode.h"
#include "game/field_window.h"
#include "game/mtx_particle.h"

namespace fw = ffd::game::fieldwin;
namespace fm = ffd::game::fieldmode;
namespace msg = ffd::game::fieldmsg;
namespace mtx = ffd::mtx;

namespace {

struct In {
    std::vector<int32_t> v;
    size_t p = 0;
    int32_t I() {
        if (p >= v.size()) {
            std::fprintf(stderr, "scene_cases: input ends early\n");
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
    std::string S() {
        std::string s(static_cast<size_t>(I()), ' ');
        for (char &c : s) c = static_cast<char>(I());
        return s;
    }
};

int32_t Hash(const std::string &s) {
    uint32_t h = 5381;
    for (const char c : s) h = h * 33u + static_cast<uint8_t>(c);
    return static_cast<int32_t>(h);
}
int32_t Bits(float f) {
    int32_t v;
    std::memcpy(&v, &f, 4);
    return v;
}

std::vector<int32_t> out;
void L(std::initializer_list<int32_t> x) { out.insert(out.end(), x); }

struct Gfx final : fw::Gfx {
    bool font = true;
    void FontSize(int32_t px) override {
        if (font) L({1, px});
    }
    int32_t StringWidth(const std::optional<std::string> &s) override {
        L({2, Hash(*s)});
        return static_cast<int32_t>(static_cast<uint32_t>(Hash(*s)) % 430u);
    }
    void Window(int32_t x, int32_t y, int32_t w, int32_t h, int32_t a) override { L({3, x, y, w, h, a}); }
    void String(const std::optional<std::string> &s, int32_t x, int32_t y, int32_t an, int32_t c) override {
        L({4, Hash(*s), x, y, an, c});
    }
    void Scissor(int32_t x, int32_t y, int32_t w, int32_t h) override { L({5, x, y, w, h}); }
    void ResetScissor() override { L({6}); }
    void FillRect(int32_t x, int32_t y, int32_t w, int32_t h, int32_t c) override { L({7, x, y, w, h, c}); }
    void FillRect4(int32_t x, int32_t y, int32_t w, int32_t h, const int32_t (&c)[4]) override {
        L({8, x, y, w, h, c[0], c[1], c[2], c[3]});
    }
    void FillCircle(int32_t x, int32_t y, float r, int32_t a, int32_t b, int32_t n) override { L({9, x, y, Bits(r), a, b, n}); }
    void Icon(int32_t id, float x, float y, int32_t a, int32_t b, int32_t c, int32_t d) override {
        L({10, id, Bits(x), Bits(y), a, b, c, d});
    }
    std::string SystemMessage(int32_t id) override {
        char b[16];
        std::snprintf(b, sizeof b, "%x.", static_cast<uint32_t>(id));
        return b;
    }
    void SelectWidget() override { L({11}); }
};

struct SceneGfx final : fw::SceneGfx {
    void DrawMainProcess() override { L({20}); }
    void DrawFade() override { L({21}); }
    void DrawEncountEffect(int32_t a, int32_t b, int32_t c, int32_t d) override { L({22, a, b, c, d}); }
    void DrawConnectCertify() override { L({23}); }
    void FillBlack(int32_t a) override { L({7, 0, 0, 0x280, 0x180, a}); }
};

struct ModeHost final : fm::Host {
    std::vector<int32_t> rv;
    size_t k = 0;
    int32_t Call(fm::Fn f, std::initializer_list<int32_t> a) override {
        L({30, f});
        L(a);
        return rv[k++ % rv.size()];
    }
    void Sprintf(const char *fmt, std::initializer_list<int32_t> i, std::initializer_list<const char *> s) override {
        L({31, Hash(fmt)});
        for (const char *x : s) L({Hash(x)});
        L(i);
    }
};

void Modes(In &in) {
    auto s = std::make_unique<ffd::game::fieldchr::State>();
    fm::State m;
    ffd::game::fieldtrig::State trig;
    ffd::game::fieldev::State ev;
    fm::Field f{m, *s, trig, ev, 0};
    ModeHost h;
    s->ctl.c18 = in.I();
    s->ctl.c20 = in.I();
    s->ctl.c28 = in.I();
    s->ctl.c2c = in.I();
    m.c1c = in.I();
    m.connect = in.I();
    m.connect_next = in.I();
    m.fca8 = in.I();
    trig.count = in.I();
    const int32_t n = in.I();
    for (int32_t i = 0; i < n; ++i) {
        const int32_t op = in.I();
        h.rv = {in.I(), in.I(), in.I()};
        h.k = 0;
        int32_t r = 0;
        switch (op) {
            case 0: fm::ModeConnectPause(h, f); break;
            case 1: fm::ModeScenePause(h, f); break;
            case 2: fm::ModeEnd(h, f); break;
            case 3: r = fm::MoveConnect(h, f); break;
            case 4: r = fm::ConnectResultToMode(f); break;
            case 5: r = fm::MoveScenePause(h, f); break;
            case 6: r = fm::IsSoundPlay(h); break;
            default: std::exit(4);
        }
        L({r, s->ctl.c18, s->ctl.c20, s->ctl.c28, s->ctl.c2c, m.c1c, m.connect, m.connect_next, m.fca8, trig.count});
        for (size_t q = 0; q < 32; ++q) L({trig.e[q].kind, trig.e[q].param});
        // (the harness moves the request in between two steps)
        if (in.I()) {
            m.c1c = s->ctl.c18;
            s->ctl.c18 = s->ctl.c20;
        }
    }
}

void Window(In &in) {
    Gfx g;
    const int32_t op = in.I();
    g.font = in.I() != 0;
    msg::State s;
    msg::Const k;
    const int32_t x = in.I(), y = in.I();
    s.state = in.I();
    s.flags = in.I();
    s.align = in.I();
    s.page = in.I();
    s.shown = in.I();
    s.chars = in.I();
    s.timer = in.I();
    s.pos = in.I();
    s.count = in.I();
    k.blink_mask = static_cast<uint8_t>(in.I());
    k.scroll_ticks = static_cast<uint8_t>(in.I());
    k.page_lines = static_cast<uint8_t>(in.I());
    s.name = in.S();
    const int32_t n = in.I();
    for (int32_t i = 0; i < n; ++i) s.lines.emplace_back(in.S());
    const int32_t shown = in.I(), money = in.I();
    switch (op) {
        case 0: fw::DrawMessageName(g, s, x, y); break;
        case 1: fw::DrawMessageText(g, k, s, x, y); break;
        case 2: fw::DrawMessageIcon(g, k, s, x, y); break;
        case 3: fw::DrawMessageWindow(g, x, y); break;
        case 4: fw::DrawMessageSelect(g, s); break;
        case 5: fw::DrawMoneyWindow(g, shown != 0, s.pos, money); break;
        default: std::exit(4);
    }
}

void Timer(In &in) {
    Gfx g;
    fw::Timer t;
    fw::TimerConst k;
    t.flags = static_cast<uint8_t>(in.I());
    t.ticks = in.I();
    t.intro = in.I();
    k.r = static_cast<uint8_t>(in.I());
    k.g = static_cast<uint8_t>(in.I());
    k.b = static_cast<uint8_t>(in.I());
    k.blink = static_cast<uint8_t>(in.I());
    k.limit = in.I();
    int32_t ticks = in.I();
    const int32_t n = in.I();
    for (int32_t i = 0; i < n; ++i) {
        const int32_t op = in.I();
        if (op == 0) fw::MoveTimer(t, k);
        else if (op == 1) fw::DrawTimer(g, t, k, ticks);
        else fw::InitTimerInfo(t);
        ++ticks;
        L({t.flags, t.ticks, t.intro});
    }
}

struct Pool {
    mtx::ParticleManager m;
    void Put(const mtx::ParticleQuad &q) {
        L({40, static_cast<int32_t>(q.tex), Bits(q.x), Bits(q.y), Bits(q.w), Bits(q.h), Bits(q.u), Bits(q.v),
           static_cast<int32_t>(q.rgba)});
    }
};

void Particles(In &in) {
    Pool p;
    p.m.rec.resize(static_cast<size_t>(in.I()));
    mtx::InitParticleCtrlWork(p.m);
    const int32_t n = in.I();
    for (int32_t i = 0; i < n; ++i) {
        const int32_t op = in.I();
        int32_t v[9];
        for (auto &x : v) x = in.I();
        const auto f = [&v](size_t k) {
            float r;
            std::memcpy(&r, &v[k], 4);
            return r;
        };
        const uint64_t at = static_cast<uint64_t>(v[0] + 1);
        switch (op) {
            case 0: mtx::InitParticleCtrlWork(p.m); break;
            case 1: mtx::FreeParticleCtrlWork(p.m); break;
            case 2: L({static_cast<int32_t>(mtx::AllocParticleCtrl(p.m))}); break;
            case 3: mtx::ParticleManagerExec(p.m); break;
            case 4: mtx::ParticleManagerDraw(p.m, [&](const mtx::ParticleQuad &q) { p.Put(q); }); break;
            case 5:  // (a running one only: +0x18 stays set on a free record, a second Free would tie the list in a knot)
                for (uint64_t q = p.m.head; q; q = p.m.At(q).Q(8))
                    if (q == at) {
                        mtx::ParticleManagerFree(p.m, at);
                        break;
                    }
                break;
            case 6: mtx::SpawnDeadParticles(p.m, 7, v[1], v[2], f(3), f(4)); break;
            case 7: mtx::SpawnSlashParticles(p.m, 8, v[1], v[2], f(3), f(4)); break;
            case 8: {
                mtx::BossRow r;
                r.tex = 9;
                r.step = v[1];
                r.x = f(2), r.y = f(3), r.w = f(4), r.h = f(5), r.v = f(6), r.shake = f(7);
                int32_t k = v[8];
                mtx::SpawnBossParticles(p.m, r, [&k](int32_t lim) {
                    L({41, lim});
                    k = (k * 37 + 11) % 10007;
                    return k % lim;
                });
                break;
            }
            case 9: {  // a setter: v[1] the group (0..3, 4 gravity, 5 colour, 6 size, 7 uv), v[2] the field
                mtx::Particle &q = p.m.At(at);
                static constexpr mtx::ParticleRamp kG[5] = {mtx::kPosition, mtx::kScale, mtx::kRotate, mtx::kGravity, mtx::kGravity};
                if (v[1] < 4) mtx::ParticleSet(q, kG[v[1]], static_cast<size_t>(v[2]), f(3), f(4), f(5));
                else if (v[1] == 5) mtx::ParticleSetColor(q, static_cast<size_t>(v[2]), f(3), f(4), f(5), f(6));
                else if (v[1] == 6) mtx::ParticleSetSize(q, f(3), f(4));
                else mtx::ParticleSetTextureUV(q, f(3), f(4), f(5), f(6));
                break;
            }
            case 10: mtx::RampAddValue(p.m.At(at), static_cast<size_t>(0x24 + 0x18 * v[1]), f(3)); break;
            case 11: mtx::RampInitialize(p.m.At(at), static_cast<size_t>(0x24 + 0x18 * v[1])); break;
            case 12: p.m.At(at).SetI(static_cast<size_t>(v[1]), v[2]); break;  // a poke
            case 13: mtx::RampMove(p.m.At(at), static_cast<size_t>(0x24 + 0x18 * v[1])); break;
            default: std::exit(4);
        }
        L({static_cast<int32_t>(p.m.head), static_cast<int32_t>(p.m.tail), static_cast<int32_t>(p.m.free)});
        for (const auto &q : p.m.rec)
            for (size_t o = 0; o < mtx::kParticleRec; o += 4) L({q.I(o)});
    }
}

}  // namespace

int main(int argc, char **argv) {
    int a = 1;
    if (argc > 1 && std::string(argv[1]) == "--canary") fw::g_canary = mtx::g_particle_canary = true, ++a;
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
    for (int32_t c = 0; c < n; ++c) {
        out.clear();
        const int32_t kind = in.I();
        switch (kind) {
            case 0: Modes(in); break;
            case 1: Window(in); break;
            case 2: Timer(in); break;
            case 3: {
                Gfx g;
                fw::Filter q;
                q.mode = in.I();
                q.rgba = in.I();
                q.strength = in.F();
                fw::DrawScreenFilter(g, q);
                break;
            }
            case 4: {
                SceneGfx g;
                fw::SceneWords w;
                w.mode = in.I();
                w.c38 = in.I();
                w.c3c = in.I();
                w.c40 = static_cast<uint8_t>(in.I());
                w.c44 = in.I();
                w.c48 = in.I();
                w.fb90 = in.I();
                w.fb94 = in.I();
                w.fb98 = in.I();
                w.fb9c = in.I();
                const float vw = in.F(), vh = in.F(), sc = in.F();
                fw::SceneDraw(g, w);
                float x = 0, y = 0;
                fw::SceneViewSize(vw, vh, sc, &x, &y);
                L({Bits(x), Bits(y)});
                break;
            }
            case 5: {
                Gfx g;
                const int32_t v = in.I(), d = in.I(), p = in.I();
                L({Hash(fw::GetNumberString(g, v, d, p != 0))});
                break;
            }
            case 6: Particles(in); break;
            default: return 4;
        }
        const int32_t len = static_cast<int32_t>(out.size());
        std::fwrite(&len, 4, 1, o);
        std::fwrite(out.data(), 4, out.size(), o);
    }
    std::fclose(o);
    return 0;
}
