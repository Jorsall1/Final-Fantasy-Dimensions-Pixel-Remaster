// field_drawchara.cpp -- FieldClass::DrawChara (Milestone 92). See field_drawchara.h.
//
// This software may be modified and distributed under the terms of the MIT license.
#include "game/field_drawchara.h"

#include <climits>
#include <cmath>
#include <cstring>

namespace ffd::game::fielddraw {

namespace {

using fieldchr::Chara;

// PARITY: GLUE-ADAPTER wrapping 32-bit arithmetic (add / sub / mul / lsl)
int32_t Add(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) + static_cast<uint32_t>(b)); }
// PARITY: GLUE-ADAPTER (see above)
int32_t Sub(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) - static_cast<uint32_t>(b)); }
// PARITY: GLUE-ADAPTER (see above)
int32_t Mul(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) * static_cast<uint32_t>(b)); }
// PARITY: GLUE-ADAPTER (see above)
int32_t Shl(int32_t a, int s) { return static_cast<int32_t>(static_cast<uint32_t>(a) << s); }
// PARITY: GLUE-ADAPTER AArch64 sdiv / msub (x / 0 = 0, INT_MIN / -1 = INT_MIN)
int32_t Sdiv(int32_t a, int32_t b) {
    if (b == 0) return 0;
    if (a == INT_MIN && b == -1) return INT_MIN;
    return a / b;
}
// PARITY: GLUE-ADAPTER (see above)
int32_t Srem(int32_t a, int32_t b) { return Sub(a, Mul(Sdiv(a, b), b)); }
// PARITY: GLUE-ADAPTER fcvtzs w, s (saturating, NaN 0)
int32_t Cvt(float f) {
    if (std::isnan(f)) return 0;
    if (f >= 2147483648.0f) return INT32_MAX;
    if (f <= -2147483648.0f) return INT32_MIN;
    return static_cast<int32_t>(f);
}
constexpr auto FMin = mtx::MathMinF;
constexpr auto FMax = mtx::MathMaxF;
// PARITY: GLUE-ADAPTER little-endian image reads / writes
int32_t S32(const uint8_t *p) {
    int32_t v;
    std::memcpy(&v, p, 4);
    return v;
}
// PARITY: GLUE-ADAPTER (see above)
int16_t S16(const uint8_t *p) {
    int16_t v;
    std::memcpy(&v, p, 2);
    return v;
}
// PARITY: GLUE-ADAPTER (see above)
uint64_t U64(const uint8_t *p) {
    uint64_t v;
    std::memcpy(&v, p, 8);
    return v;
}
// PARITY: GLUE-ADAPTER (see above)
void W32(uint8_t *p, uint32_t v) { std::memcpy(p, &v, 4); }
// PARITY: GLUE-ADAPTER a stored pointer's bytes through the host (unmapped reads as zeros)
struct Ptr {
    mtx::Host &h;
    uint8_t zero[16] = {};
    const uint8_t *At(uint64_t a, size_t n) {
        const uint8_t *p = h.Read(a, n);
        return p ? p : zero;
    }
    int32_t S32At(uint64_t a) { return S32(At(a, 4)); }
    int16_t S16At(uint64_t a) { return S16(At(a, 2)); }
    uint16_t U16At(uint64_t a) { return static_cast<uint16_t>(S16(At(a, 2))); }
    uint8_t U8At(uint64_t a) { return At(a, 1)[0]; }
    uint64_t U64At(uint64_t a) { return U64(At(a, 8)); }
};
// PARITY: GLUE-ADAPTER ((alpha + (alpha < 0)) lsr 1) | 0xffffff00: `cinc; lsr #1; orr` (the half alpha colour)
uint32_t HalfColor(int32_t a) {
    return (static_cast<uint32_t>(Add(a, a < 0 ? 1 : 0)) >> 1) | 0xffffff00u;
}

// One screen axis of the outer DrawChara (0x3bff2c..0x3c0064): v + the shake, then minus the layer scroll and the
// fine scroll, wrapped by the layer's loop flag (msub: x % 0 = x).
// PARITY: VERIFIED part of FieldClass::DrawChara @ 0x3bfed0 (0x3bff2c..0x3c0064, emu_fdraw op 5)
int32_t Axis(Host &h, const View &v, const Chara &c, int32_t base, int32_t axis) {
    const int32_t layer = c.at(fieldchr::kLayer);
    int32_t p = base;
    if ((v.fl_flags & 2) || IsShakeTargetOfChara(v, c)) p = Add(axis ? v.shake_y : v.shake_x, p);
    const int32_t scroll = h.LayerScroll(layer, axis);
    const int32_t fine = Cvt(axis ? v.fine_y : v.fine_x);
    if (layer >= 0 && v.layer_count > layer) {
        const fieldchr::Layer &l = h.LayerAt(layer);
        if (axis ? l.loop_y : l.loop_x) {
            const int32_t span = Shl(axis ? v.map_h : v.map_w, 5);
            return Sub(Srem(Add(Sub(p, scroll), span), span), fine);
        }
    }
    return Sub(p, Add(scroll, fine));
}

}  // namespace

// PARITY: VERIFIED MtxAnmData::GetAnimeRect @ 0x369324..0x36952c (emu_fdraw op 0): the parts' bounding box over the
// anime's frames (valid cells and images only), from (FLT_MAX', -FLT_MAX') = (0x7f7fffee, 0xff7fffee); an anime
// outside the record gives 0, 0, 0, 0.
void GetAnimeRect(mtx::Host &h, const uint8_t *d, int32_t anim, float out[4]) {
    out[0] = out[1] = out[2] = out[3] = 0.f;
    if (anim < 0 || S32(d + 8) <= anim) return;
    Ptr m{h};
    uint32_t big = 0x7f7fffeeu, small = 0xff7fffeeu;
    float minx, miny, maxx, maxy;
    std::memcpy(&minx, &big, 4);
    std::memcpy(&maxx, &small, 4);
    miny = minx;
    maxy = maxx;
    const uint64_t rec = U64(d + 0x28) + (static_cast<uint64_t>(static_cast<uint32_t>(anim)) << 4);
    for (int32_t i = 0; i < m.S32At(rec); ++i) {
        const uint64_t fr = U64(d + 0x38) + static_cast<uint64_t>(static_cast<int64_t>(Add(m.S32At(rec + 4), i)) * 8);
        if (m.S16At(fr + 2) < 1) continue;
        for (int64_t j = 0; static_cast<int32_t>(j) < m.S16At(fr + 2); ++j) {
            const uint64_t pidx = static_cast<uint64_t>(j + m.S32At(fr + 4));
            const uint64_t part = U64(d + 0x40) + pidx * 20;
            const int32_t cell = m.S16At(part);
            if (cell < 0 || S32(d + 0xc) <= cell) continue;
            const uint64_t cr = U64(d + 0x20) + static_cast<uint64_t>(cell & 0xffff) * 10;
            const int32_t image = m.S16At(cr);
            if (image < 0 || S32(d + 0x10) < image) continue;
            const int32_t px = m.S16At(part + 2), py = m.S16At(part + 4);
            minx = FMin(minx, static_cast<float>(px));
            miny = FMin(miny, static_cast<float>(py));
            maxx = FMax(maxx, static_cast<float>(Add(m.S16At(cr + 6), px)));
            maxy = FMax(maxy, static_cast<float>(Add(m.S16At(cr + 8), py)));
        }
    }
    out[0] = minx;
    out[1] = miny;
    out[2] = maxx - minx;
    out[3] = maxy - miny;
}

// PARITY: VERIFIED FieldClass::IsShakeTargetOfChara @ 0x3c58ec..0x3c5940 (emu_fdraw op 1; IndexToOffset /
// IndexToBit of the slot +0x50 over the words at F+0xdaa4)
bool IsShakeTargetOfChara(const View &v, const Chara &c) {
    const int32_t slot = c.at(0x50);
    const int32_t word = (slot < 0 ? slot + 31 : slot) >> 5;
    const uint32_t bit = static_cast<uint32_t>(1) << (static_cast<uint32_t>(slot) & 31);
    return (v.shake_bits[word & 1] & bit) != 0;
}

// PARITY: VERIFIED FieldClass::Get3DAnimeAlphaOfPosition @ 0x3c0770..0x3c08cc (emu_fdraw op 2): the 3D field's
// fade with the screen row (Micro3DApp_sin of F+0xfa00, the wave F+0xf8c8, the scale F+0xfa14), 100 when outside.
int32_t Get3DAnimeAlphaOfPosition(Host &h, const View &v, int32_t layer, int32_t y) {
    const float sh = v.screen_h;
    const int32_t top = Add(h.LayerScroll(layer, 1), Cvt(sh * 0.5f));
    const int32_t s = h.Sin(v.fa00);
    int32_t w = Mul(v.f8c8, s);
    w = Add(w, w < 0 ? 1 : 0);
    w = Add(v.f8c8, w >> 13);
    const int32_t ih = Cvt(sh);
    int32_t r = Add(ih, 0x1f);
    if (!(ih < 0)) r = ih;
    r = static_cast<int32_t>(static_cast<uint32_t>(r) & 0xffffffe0u);
    w = Add(w, Cvt(sh * 0.5f));
    w = Add(w, Sub(ih, r));
    w = Add(w, static_cast<int32_t>(0x10u & ~(static_cast<uint32_t>(Cvt(sh * 0.03125f)) << 4)));
    w = Add(w, 0x20);
    w = Mul(w, v.fa14) >> 12;
    if (w < 0) w = Add(w, 0x1f);
    w = static_cast<int32_t>(static_cast<uint32_t>(w) & 0xffffffe0u);
    const int32_t edge = Sub(Sub(top, w), 0x20);
    int32_t d = Sub(y, edge);
    if (layer >= 0 && v.layer_count > layer && h.LayerAt(layer).loop_y) {
        const int32_t span = Shl(v.map_h, 5);
        d = Srem(Add(d, span), span);
    }
    if (d < 0) return 100;
    const int32_t q = Sub(top, edge) >> 2;
    if (d >= q) return 100;
    return Sdiv(Mul(d, 100), q);
}

// PARITY: VERIFIED FieldClass::DrawChara(..., int, int, int, int, int, matrix44*) @ 0x3c0340..0x3c0770 (emu_fdraw op 3)
// Get3DAnimeAlphaOfPosition (result unused), the 3D depth fade
// (UnProjectRatio1's w), the flag-0x8 animator, the translate / billboard, 1 / map scale unless flag 0x20, the
// animator's position zeroed, its textures bound (GL_NEAREST in 3D for +0x64 textures, else GL_LINEAR), then the
// animator drawn at alpha | 0xffffff00 -- in mode 1 twice: half alpha above the scissor line, full alpha below.
void DrawCharaAt(Host &h, Gfx &g, const View &v, const Chara &c, int32_t x, int32_t y, int32_t alpha, int32_t mode,
                 uint64_t matrix) {
    if (c.at(0x04) == -1) return;
    const float fx = static_cast<float>(x), fy = static_cast<float>(y);
    int32_t hgt = c.at(0x14);
    (void)Get3DAnimeAlphaOfPosition(h, v, c.at(fieldchr::kLayer), c.at(0x58));
    const int32_t flags = c.at(fieldchr::kFlags);
    float z = 0.f;
    int32_t a = alpha;
    const int32_t slot = c.at(0x50);
    if (v.mode3d == 1) {
        hgt = Sub(0, hgt);
        const float far = v.f9d4 + (v.f8bc - v.f9d4) * 0.5f;
        const float near = v.f8ac + (far - v.f8ac) * 0.5f;
        const float range = far - near;
        const float in[3] = {fx, fy, 0.f};
        float r[4];
        g.UnProjectRatio1(in, r);
        float t = FMin(FMax(r[3] - near, 0.f), range);
        t = (range - t) / range;
        z = static_cast<float>(hgt);
        a = Cvt(t * static_cast<float>(alpha));
    }
    if (flags & 8) {
        g.PushMatrix();
        g.Translate(fx, fy - static_cast<float>(c.at(0x38)), 0.f);
        if (!(flags & 0x20)) g.Scale(1.f / v.scale[0], 1.f / v.scale[1], 1.f / v.scale[2], 1.f);
        uint8_t *s = h.Anm2(slot);
        W32(s + 0x48, 0);
        W32(s + 0x4c, 0);
        W32(s + 0x50, 0);
        W32(s + 0x64, HalfColor(alpha));
        g.AnmDraw(h.Anm2Addr(slot));
        g.PopMatrix();
    }
    g.PushMatrix();
    if (matrix) g.SetTransposeMatrix(fx, fy, z, matrix);
    else g.Translate(fx, fy, z);
    if (!(flags & 0x20)) g.Scale(1.f / v.scale[0], 1.f / v.scale[1], 1.f / v.scale[2], 1.f);
    uint8_t *an = h.Anm(slot);
    std::memset(an + 0x48, 0, 12);
    Ptr m{h.Mem()};
    if (S32(an + 0x30) >= 1) {
        for (int64_t i = 0; i < static_cast<int64_t>(S32(an + 0x30)); ++i) {
            const uint64_t tex = m.U64At(U64(an + 0x28) + static_cast<uint64_t>(i) * 8);
            if (!tex || m.S32At(tex + 4) == 0) continue;
            g.BindTexture(tex);
            const bool nearest = m.U8At(tex + 0x64) != 0 && v.mode3d == 1;
            g.SetInterpolateFilter(tex, nearest ? 0x2600 : 0x2601, nearest ? 0x2600 : 0x2601);
        }
    }
    const uint64_t addr = h.AnmAddr(slot);
    if (mode == 1) {
        const float in[3] = {0.f, -16.f, 0.f};
        float p[3];
        g.UnProject(in, p);
        const float line = FMax(0.f, (g.Word(0x4cc) - p[1]) * g.Word(0x5b8));
        g.SetScissor(0, Cvt(line), 0x280, Cvt(384.f - line));
        W32(an + 0x64, HalfColor(a));
        g.AnmDraw(addr);
        g.ResetScissor();
        W32(an + 0x64, static_cast<uint32_t>(a) | 0xffffff00u);
        if (!(line <= 0.f)) {
            g.SetScissor(0, 0, 0x280, Cvt(line + 1.f));
            g.AnmDraw(addr);
            g.ResetScissor();
        }
    } else {
        W32(an + 0x64, static_cast<uint32_t>(a) | 0xffffff00u);
        g.AnmDraw(addr);
    }
    g.PopMatrix();
}

// PARITY: VERIFIED FieldClass::DrawCharaShadow @ 0x3c08cc..0x3c091c (emu_fdraw op 4): the flag-0x8 animator at
// (x, y, 0), half alpha.
void DrawCharaShadow(Host &h, Gfx &g, const Chara &c, int32_t x, int32_t y, int32_t alpha) {
    const int32_t slot = c.at(0x50);
    uint8_t *s = h.Anm2(slot);
    const float fx = static_cast<float>(x), fy = static_cast<float>(y);
    std::memcpy(s + 0x48, &fx, 4);
    std::memcpy(s + 0x4c, &fy, 4);
    W32(s + 0x50, 0);
    W32(s + 0x64, HalfColor(alpha));
    g.AnmDraw(h.Anm2Addr(slot));
}

// PARITY: VERIFIED FieldClass::DrawChara(MtxGraphics3D*, int*, matrix44*) @ 0x3bfed0..0x3c0340 (emu_fdraw op 5):
// GetAnimeRect of the animator's anime, the screen x (a looping layer also tries the copy one span to the right),
// the cull against +-F+0xc / +-F+0x10, the cell's chip flags (the attribute byte's effect flags, else the chip's
// own: 0x40 hides), alpha +0x6c * 255 / field_constant +0x58, mode = height < 16 and flag 0x100.
void DrawChara(Host &h, Gfx &g, const View &v, const Chara &c, uint64_t matrix) {
    namespace fc = fieldchr;
    const int32_t slot = c.at(0x50);
    const uint8_t *an = h.Anm(slot);
    float rect[4];
    GetAnimeRect(h.Mem(), an + 0xa0, S32(an + 0x84), rect);
    const float w = rect[2], hh = rect[3];
    int32_t x = Axis(h, v, c, Add(c.at(0x34), c.at(0x54)), 0);
    const int32_t y = Axis(h, v, c, Add(c.at(0x58), 0x10), 1);
    const int32_t oy = c.at(0x38);
    const int32_t layer = c.at(fc::kLayer);
    const int32_t height = c.at(0x14);
    if (layer >= 0 && v.layer_count > layer && h.LayerAt(layer).loop_x) {
        const float half = w * 0.5f;
        const float fx = static_cast<float>(x);
        if (half + fx < -v.screen_w || !(fx - half <= v.screen_w)) {
            int32_t p = Add(c.at(0x34), c.at(0x54));
            if ((v.fl_flags & 2) || IsShakeTargetOfChara(v, c)) p = Add(v.shake_x, p);
            const int32_t px = Cvt(w + static_cast<float>(p));
            const int32_t scroll = h.LayerScroll(layer, 0);
            const int32_t fine = Cvt(v.fine_x);
            int32_t nx;
            if (v.layer_count > layer && h.LayerAt(layer).loop_x) {
                const int32_t span = Shl(v.map_w, 5);
                nx = Sub(Srem(Add(Sub(px, scroll), span), span), fine);
            } else {
                nx = Sub(px, Add(scroll, fine));
            }
            const float t = static_cast<float>(nx) - w;
            const float back = static_cast<float>(Cvt(t)) - half;
            const bool hi = back > v.screen_w || std::isnan(back) || std::isnan(v.screen_w);
            x = hi ? x : Cvt(t);
        }
    }
    const float half = w * 0.5f;
    const float fx = static_cast<float>(x);
    const int32_t lift = v.mode3d == 1 ? 0 : height;
    if (half + fx < -v.screen_w) return;
    if (fx - half > v.screen_w) return;
    const int32_t sy = Sub(Add(oy, y), lift);
    const float vh = hh * 0.5f;
    const float fy = static_cast<float>(sy);
    if (vh + fy < -v.screen_h) return;
    if (fy - vh > v.screen_h) return;
    // The chip under the chara (its layer / cell): the attribute byte's effect flags, else the chip's flags.
    int32_t chip = 0, fl = 1;
    const int32_t cx = c.at(fc::kCx), cy = c.at(fc::kCy);
    if (layer >= 0 && cx >= 0 && v.layer_count > layer && cy >= 0 && v.map_w > cx && v.map_h > cy) {
        const fc::Layer &l = h.LayerAt(layer);
        const int32_t idx = Add(Mul(v.map_w, cy), cx);
        fl = l.has_attr ? static_cast<int32_t>(h.AttrEffect(l.attr[idx])) : 0;  // (w8 = the has_attr byte)
        chip = l.has_chips ? l.chips[idx] : 0;
    }
    const uint32_t own = h.ChipFlags(static_cast<uint32_t>(chip) >> 8, static_cast<uint32_t>(chip) & 0xff);
    if (fl == 0) fl = static_cast<int32_t>(own);
    if (fl & 0x40) return;
    const int32_t alpha = Sdiv(Sub(Shl(c.at(0x6c), 8), c.at(0x6c)), v.fconst58);
    const int32_t mode = (height < 0x10 ? 1 : 0) & (fl >> 8);
    DrawCharaAt(h, g, v, c, x, sy, alpha, mode, matrix);
}

}  // namespace ffd::game::fielddraw
