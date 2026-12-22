// lib_cases.cpp -- the port side of tools/parity/emu_lib.py (Milestone 114): game/mtx_math.cpp, game/sprite_list.cpp,
// render/icp_image.cpp, fs/rom_reader.h, game/game_rand.cpp's seed.
//
// usage: lib_cases <in.bin> <out.bin> [--canary]
// In: per case s32 op, s32 n, n words. Out: s32 n, n words.
//
// This software may be modified and distributed under the terms of the MIT license.
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "fs/rom_reader.h"
#include "game/game_rand.h"
#include "game/mtx_math.h"
#include "game/sprite_list.h"
#include "platform/platform.h"
#include "render/icp_image.h"

namespace ffd::platform {
bool MakeDirs(const std::string &) { return false; }  // (icp_image.cpp's WritePng: not used here)
}  // namespace ffd::platform

namespace mx = ffd::mtx;
namespace sp = ffd::game::sprites;

namespace {

using Words = std::vector<int32_t>;

float F(int32_t v) {
    float f;
    std::memcpy(&f, &v, 4);
    return f;
}
int32_t B(float f) {
    int32_t v;
    std::memcpy(&v, &f, 4);
    return v;
}

struct LogGfx final : sp::Gfx {
    Words &log;
    const int32_t *tex;  // 4 textures: name, w, h
    LogGfx(Words &l, const int32_t *t) : log(l), tex(t) {}
    static int32_t Id(const std::string &s) { return std::atoi(s.c_str()); }
    bool TextureSize(int32_t t, int32_t *w, int32_t *h) override {
        const int32_t *r = tex + 3 * (t & 3);
        *w = r[1], *h = r[2];
        return r[0] != 0;
    }
    void Image(int32_t t, float x, float y, float w, float h, float u, float v, float uw, float vh, int32_t flip, int32_t alpha) override {
        log.insert(log.end(), {1, t, B(x), B(y), B(w), B(h), B(u), B(v), B(uw), B(vh), flip, alpha});
    }
    void Color(int32_t c) override { log.insert(log.end(), {2, c}); }
    void Rect(int32_t x, int32_t y, int32_t w, int32_t h) override { log.insert(log.end(), {3, x, y, w, h}); }
    void FillRect(int32_t x, int32_t y, int32_t w, int32_t h) override { log.insert(log.end(), {4, x, y, w, h}); }
    void Text(const std::string &s, int32_t x, int32_t y, int32_t a) override { log.insert(log.end(), {5, Id(s), x, y, a}); }
    void TextBreak(const std::string &s, int32_t x, int32_t y, int32_t a) override { log.insert(log.end(), {6, Id(s), x, y, a, -1}); }
};

void Sprites(const Words &in, Words &out) {  // 12 words of textures, then {call, 10 args}
    sp::List l;
    l.Init();
    LogGfx g(out, in.data());
    for (size_t i = 12; i + 11 <= in.size(); i += 11) {
        const int32_t *a = &in[i + 1];
        const std::string s = std::to_string(a[0]);
        switch (in[i]) {
            case 0: l.StrBreakSet(s, a[1], a[2], a[3], a[4]); break;
            case 1: l.StrBreakSet(s, a[1], a[2], a[3], a[4], a[5]); break;
            case 2: l.StrSet(s, a[1], a[2], a[3], a[4]); break;
            case 3: l.StrSet(s, a[1], a[2], a[3], a[4], a[5]); break;
            case 4: l.ImgSet(a[0], a[1], a[2], a[3]); break;
            case 5: l.ImgSet(a[0], a[1], a[2], a[3], a[4], a[5]); break;
            case 6: l.ImgUVSet(a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7]); break;
            case 7: l.ImgUVSet(a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], a[8], a[9]); break;
            case 8: l.BoxSet(a[0], a[1], a[2], a[3], a[4], a[5]); break;
            case 9: l.BoxFSet(a[0], a[1], a[2], a[3], a[4], a[5]); break;
            case 10: l.Reset(); break;
            case 11: l.Draw(g); break;
            default: break;
        }
        out.push_back(l.last());
    }
    out.push_back(sp::List::kFontH);
}

void Cells(int32_t op, const Words &in, Words &out) {  // n cells x 5, 2 images, then the call
    const int32_t n = in[0];
    std::vector<sp::Cell> cells;
    const auto s16 = [](int32_t v) { return static_cast<int16_t>(v); };
    for (int32_t i = 0; i < n; ++i) {
        const int32_t *c = &in[static_cast<size_t>(1 + 5 * i)];
        cells.push_back({s16(c[0]), s16(c[1]), s16(c[2]), s16(c[3]), s16(c[4])});
    }
    const int32_t *a = &in[static_cast<size_t>(1 + 5 * n)];
    const std::vector<uint8_t> loaded{static_cast<uint8_t>(a[0]), static_cast<uint8_t>(a[1])};
    a += 2;
    if (op == 22 || op == 23) {  // GetIconRect / GetIconSize
        int32_t r[4] = {-7, -7, -7, -7};
        const bool ok = sp::GetUVDataSize(cells, a[0], r);
        if (op == 22) out = {ok, r[0], r[1], r[2], r[3]};
        else out = {ok, r[2], r[3]};
        return;
    }
    const sp::IconCall c = sp::DrawIcon(a[0], F(a[1]), F(a[2]), a[3], a[4], a[5], a[6]);
    sp::CellDraw d;
    if (sp::DrawUVData(cells, loaded, c.id, c.x, c.y, c.color, c.anchor, c.flip, &d))
        out = {d.image, B(d.x), B(d.y), 0, 0, 0, B(d.w), B(d.h), B(d.u), B(d.v), B(d.w), B(d.h), d.flip, d.color, d.anchor};
}

void Run(int32_t op, const Words &in, Words &out) {
    float f[64] = {};
    for (size_t i = 0; i < in.size() && i < 64; ++i) f[i] = F(in[i]);
    const auto put = [&](const float *p, size_t n) {
        for (size_t i = 0; i < n; ++i) out.push_back(B(p[i]));
    };
    mx::GfxMatrices g;
    std::copy(f, f + 16, g.m[0].begin());
    std::copy(f + 16, f + 32, g.m[1].begin());
    g.size = {f[35], f[36]};
    float v[4];
    switch (op) {
        case 0: mx::Invert(f), put(f, 16); break;
        case 1: mx::Mul(f, f + 16), put(f, 16); break;
        case 2: mx::Transpose(f), put(f, 16); break;
        case 3: put(mx::Identity().data(), 16); break;
        case 4: put(mx::Scale(f[0], f[1], f[2], f[3]).data(), 16); break;
        case 5: put(mx::RotateRad(f, f[3]).data(), 16); break;
        case 6: put(mx::ViewPort(f[0], f[1], f[2], f[3]).data(), 16); break;
        case 7: put(mx::Perspective(f[0], f[1], f[2], f[3]).data(), 16); break;
        case 8: case 9: case 10: put(mx::LookAt(f, f + 3, f + 6).data(), 16); break;
        case 11: put(mx::FlipMatrix(in[0]).data(), 16); break;
        case 12: mx::MulVec4(f, f + 4), put(f, 4); break;
        case 13: mx::BuildUpVector(f, f[9]), put(f, 9); break;
        case 14:
            g.mode = in[32] & 1;
            put(g.CalcTransposeMatrix().data(), 16);
            break;
        case 15: g.UnProject(f + 32, v), put(v, 3); break;
        case 16: g.UnProjectRatio(f + 32, v), put(v, 4); break;
        case 17: g.UnProjectRatio1(f + 32, v), put(v, 4); break;
        case 18: mx::Project(f, f + 2, f + 6, f + 22, f + 38, v), put(v, 4); break;
        case 19: put(f, 16); break;  // Copy
        case 20: Sprites(in, out); break;
        case 21: case 22: case 23: Cells(op, in, out); break;
        case 24: case 25: case 26: {
            const sp::IconCall c = op == 24   ? sp::DrawIconAnime(in[0], in[1], f[2], f[3], in[4], in[5], in[6])
                                   : op == 25 ? sp::DrawBtlIconAnime(in[0], in[1], f[2], f[3], in[4], in[5])
                                              : sp::DrawBtlStatusAnime(in[0], in[1], f[2], f[3], in[4], in[5]);
            out = {c.block, c.id, c.time, B(c.x), B(c.y), 0, c.flip, c.color};
            break;
        }
        case 27: {  // the reader: n words of buffer, then {call, arg}
            const size_t n = static_cast<size_t>(in[0]);
            ffd::fs::RomReader r(reinterpret_cast<const uint8_t *>(&in[2]), n * 4);
            r.Skip(static_cast<size_t>(in[1]));
            for (size_t i = 2 + n; i + 2 <= in.size(); i += 2) {
                int32_t x = 0;
                switch (in[i]) {
                    case 0: x = r.U8(); break;
                    case 1: x = r.Bool(); break;
                    case 2: x = static_cast<uint16_t>(r.S16()); break;
                    case 3: x = static_cast<int32_t>(r.U32()); break;
                    case 4: r.Skip(static_cast<size_t>(in[i + 1])); break;
                    case 5: r.Bytes(&x, static_cast<size_t>(in[i + 1])); break;
                    default: break;
                }
                out.push_back(x);
                out.push_back(static_cast<int32_t>(r.pos()));
            }
            break;
        }
        case 28: {  // an ICP: the header's 12 bytes, then the carrier's pixels
            ffd::render::IcpHeader h;
            const uint8_t *d = reinterpret_cast<const uint8_t *>(in.data());
            uint8_t head[12 + 8];
            std::memcpy(head, d, 12);
            const uint8_t sig[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
            std::memcpy(head + 12, sig, 8);
            std::string why;
            if (!ffd::render::ParseIcpHeader(head, sizeof head, &h, &why)) {
                out = {0};
                break;
            }
            ffd::render::IcpImage img;
            if (!ffd::render::DecodeIcpPixels(h, d + 12, in.size() - 3, &img, &why)) {
                out = {-1};
                break;
            }
            out = {1, h.width, h.height, h.tex_w, h.tex_h, h.variant & 1, static_cast<int32_t>(img.palette.size() + img.indices.size())};
            std::vector<uint8_t> all = img.palette;
            all.insert(all.end(), img.indices.begin(), img.indices.end());
            all.resize((all.size() + 3) & ~size_t{3});
            const size_t at = out.size();
            out.resize(at + all.size() / 4);
            std::memcpy(&out[at], all.data(), all.size());
            break;
        }
        case 29: out = {static_cast<int32_t>(ffd::game::RandSeed(static_cast<int64_t>(static_cast<uint32_t>(in[0])) | static_cast<int64_t>(in[1]) << 32, in[2]))}; break;
        default: break;
    }
}

}  // namespace

int main(int argc, char **argv) {
    if (argc < 3) return 2;
    mx::g_math_canary = sp::g_canary = argc > 3;
    std::FILE *in = std::fopen(argv[1], "rb"), *out = std::fopen(argv[2], "wb");
    if (!in || !out) return 2;
    int32_t head[2];
    while (std::fread(head, sizeof head, 1, in) == 1) {
        Words w(static_cast<size_t>(head[1])), r;
        if (head[1] && std::fread(w.data(), 4, w.size(), in) != w.size()) return 3;
        Run(head[0], w, r);
        const int32_t n = static_cast<int32_t>(r.size());
        std::fwrite(&n, 4, 1, out);
        std::fwrite(r.data(), 4, r.size(), out);
    }
    return std::fclose(out) ? 2 : 0;
}
