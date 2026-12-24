// effect_player.cpp -- see effect_player.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: ENHANCEMENT test tool: the verified effect code without a battle

#include "game/effect_player.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <set>
#include <sstream>
#include <utility>
#include <vector>

#include "game/battle_system.h"
#include "game/field_effect_live.h"
#include "game/game_core.h"
#include "game/mtx_particle.h"
#include "render/gles1_renderer.h"

namespace ffd::game {

bool PlayEffects(GameCore &game, const std::string &plan, const std::string &log) {
    std::ifstream in(plan);
    std::FILE *out = std::fopen(log.c_str(), "w");
    std::string why;
    FieldEffects fx;
    bool ok = in && out && fx.Open(game, &why);
    if (!why.empty()) std::fprintf(stderr, "effect play: %s\n", why.c_str());
    if (ok) fx.InitReferenceWork(0x40, 0x1ff);  // (the field keeps a few slots for effects, a battle many)
    // (T180: FFD_EFFECT_VIEW=WxH -- on a view of that size, as a battle on a wide screen draws them)
    int ww = 640, wh = 384;
    if (const char *e = std::getenv("FFD_EFFECT_VIEW")) std::sscanf(e, "%dx%d", &ww, &wh);
    int played = 0, missing = 0;
    long images = 0;
    for (std::string line; ok && std::getline(in, line);) {
        std::istringstream s(line);
        int kind = 0, id = 0, variant = 0, every = 0;
        std::string folder;
        if (!(s >> kind >> id >> variant >> every)) continue;
        s >> folder;
        if (!fx.PlayEncount(id, kind, variant)) {
            std::fprintf(stderr, "effect play: no effect %d:%d\n", kind, id);
            continue;
        }
        ++played;
        int32_t ticks = fx.S32(fx.encount() + 0x50);
        for (int32_t t = 0; t < ticks; ++t) {
            fx.ExecEncount();
            game.BeginView(ww, wh);
            render::Clear({0.2f, 0.2f, 0.3f, 1.f});
            EffectGfx g;
            fx.Bind(g);
            const float vw = static_cast<float>(game.view().vw), vh = static_cast<float>(game.view().vh);
            g.m.c = vw * 0.5f, g.m.f = vh * 0.5f;
            if (ww != 640 || wh != 384) g.screen = {vw * 0.5f, vh * 0.5f, vw, vh};
            g.observe = [&](const LoadedTexture &p, const iart::Call &c, uint32_t colour, int layer, bool art) {
                ++images;
                std::fprintf(out, "%d %d %d %d %d %s %g %g %g %g %g %g %g %g %d %.4f %.4f %.2f %.4f %.4f %.2f %08x %d %d %.3f,%.3f,%.3f,%.3f %d\n", kind, id, variant,
                             static_cast<int>(t), layer, p.name.c_str(), static_cast<double>(c.x), static_cast<double>(c.y), static_cast<double>(c.w),
                             static_cast<double>(c.h), static_cast<double>(c.u), static_cast<double>(c.v), static_cast<double>(c.uw), static_cast<double>(c.vh),
                             c.flip, static_cast<double>(g.m.a), static_cast<double>(g.m.b), static_cast<double>(g.m.c), static_cast<double>(g.m.d),
                             static_cast<double>(g.m.e), static_cast<double>(g.m.f), colour, g.blend, static_cast<int>(g.env_mode), static_cast<double>(g.env[0]),
                             static_cast<double>(g.env[1]), static_cast<double>(g.env[2]), static_cast<double>(g.env[3]), art ? 1 : 0);
            };
            g.shape_log = [&](const float *q, float al) {
                std::printf("effect shape %d:%d tick %d: %.0f %.0f %.0f %.0f alpha %.3f blend %d\n", kind, id, static_cast<int>(t), static_cast<double>(q[0]), static_cast<double>(q[1]),
                            static_cast<double>(q[6]), static_cast<double>(q[7]), static_cast<double>(al), g.blend);
            };
            fx.BeginFrame(1.f);
            fx.DrawEncount(g, false);
            fx.EndFrame();
            missing += g.miss;
            if (every > 0 && t % every == 0 && !folder.empty())
                render::WriteScreenshot(folder + "/" + std::to_string(kind) + "_" + std::to_string(id) + "_" + std::to_string(t) + ".png", ww, wh, &why);
        }
        fx.FreeEncount();
    }
    if (out) std::fclose(out);
    std::printf("effect play: %d effects, %ld pictures drawn, %d without a picture\n", played, images, missing);
    return ok && played > 0;
}

bool ProbeStrips(GameCore &game, const std::string &size) {
    int ww = 0, wh = 0, most = 1 << 20;
    if (std::sscanf(size.c_str(), "%dx%d:%d", &ww, &wh, &most) < 2 || ww <= 0 || wh <= 0) return false;
    std::set<int> heights;
    int pictures = 0, cases = 0, unlike = 0, twice = 0, gaps = 0;
    for (const fs::ObbEntry &entry : game.assets().obb->entries()) {
        const std::string &name = entry.name;
        int mon = 0, pal = 0, w = 0, h = 0;
        std::string why;
        if (pictures >= most) break;
        if (std::sscanf(name.c_str(), "mon%d_%d.dat", &mon, &pal) != 2 || !BattleSystem::AndroidImageSize(game, name, &w, &h) || !heights.insert(h).second) continue;
        LoadedTexture pic, plain;
        if (!LoadTextureWithOverride(game.assets(), name, &pic, &why)) continue;
        const std::vector<uint8_t> white(16, 255);
        if (!render::UploadRgba(white.data(), 2, 2, &plain.tex)) return false;
        ++pictures;
        for (const float off : {0.f, 0.5f, 0.3f})
            for (const int kind : {0, 1}) {
                const float x = 320.f + off, y = 192.f + off;
                EffectGfx g;
                const LoadedTexture *shown = &pic;
                g.texture = [&](uint64_t) { return shown; };
                g.logic = [&](uint64_t) { return std::pair<int, int>{w, h}; };
                const auto frame = [&](const std::function<void()> &draw, std::vector<uint8_t> *out) {
                    game.BeginView(ww, wh);
                    render::Clear({0.f, 0.f, 0.f, 1.f});
                    draw();
                    render::SetBlendMode(1);
                    render::ReadPixels(wh, 0, 0, ww, wh, out);
                };
                std::vector<uint8_t> whole, strips;
                const float fw = static_cast<float>(w), fh = static_cast<float>(h);
                frame([&] { g.DrawImageEx(1, x - fw * 0.5f, y - fh * 0.5f, fw, fh, 0, 0, fw, fh, 0, 0xffffffffu, 9); }, &whole);
                mtx::ParticleManager m;
                m.rec.resize(0x200);
                mtx::InitParticleCtrlWork(m);
                if (kind) mtx::SpawnSlashParticles(m, 1, w, h, x, y);
                else mtx::SpawnDeadParticles(m, 1, w, h, x, y);
                const auto draw = [&] { mtx::ParticleManagerDraw(m, [&](const mtx::ParticleQuad &q) { g.DrawStrip(q, 0.f, 0.f); }); };
                frame(draw, &strips);
                ++cases;
                if (strips != whole) ++unlike, std::printf("strip probe: %s (%dx%d) at +%.1f, burst %d: unlike the whole picture\n", name.c_str(), w, h, static_cast<double>(off), kind);
                // The same strips in a plain dark grey, added up: a pixel drawn twice is twice as bright, a dark one inside a column is a gap.
                shown = &plain;
                for (int t = 0; t < (kind ? 60 : 20); t += kind ? 13 : 6) {
                    std::vector<uint8_t> sum;
                    frame([&] {
                        render::SetBlendMode(2);
                        mtx::ParticleManagerDraw(m, [&](mtx::ParticleQuad q) {
                            q.rgba = 0x202020ffu;
                            g.DrawStrip(q, 0.f, 0.f);
                        });
                    }, &sum);
                    int two = 0, hole = 0;
                    for (int cx = 0; cx < ww; ++cx) {
                        int last = -1;
                        for (int cy = 0; cy < wh; ++cy) {
                            const int v = sum[(static_cast<size_t>(cy) * static_cast<size_t>(ww) + static_cast<size_t>(cx)) * 4];
                            two += v > 0x30;
                            if (v > 0x10 && last >= 0 && cy - last > 1 && cy - last < 4) ++hole;  // (a longer pause: the strips between slid away)
                            if (v > 0x10) last = cy;
                        }
                    }
                    twice += two > 0, gaps += hole > 0;
                    for (int k = 0; k < (kind ? 13 : 6); ++k) mtx::ParticleManagerExec(m);
                }
                shown = &pic;
            }
        render::DestroyTexture(&pic.tex);
        render::DestroyTexture(&plain.tex);
    }
    std::printf("strip probe %dx%d: %d pictures, %d deaths: %d unlike the whole picture, %d ticks with a row drawn twice, %d with a row left out\n", ww, wh, pictures, cases,
                unlike, twice, gaps);
    return pictures > 0 && !unlike && !twice && !gaps;
}

}  // namespace ffd::game
