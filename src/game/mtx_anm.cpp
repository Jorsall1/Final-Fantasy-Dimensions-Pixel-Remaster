// mtx_anm.cpp -- the animation player: MtxAnmCtrl, MtxAnmData, MtxObjCtrl and their managers (see mtx_anm.h).
//
// This software may be modified and distributed under the terms of the MIT license.

#include "game/mtx_anm.h"

#include <cmath>
#include <cstring>

// PARITY-FILE: VERIFIED MtxAnmCtrl / MtxAnmData / MtxObjCtrl (emu_anm)

namespace ffd::mtx {

bool g_anm_canary = false;

namespace {

// PARITY: GLUE-ADAPTER little-endian image reads / writes
int32_t S32(const uint8_t *p) {
    int32_t v;
    std::memcpy(&v, p, 4);
    return v;
}
// PARITY: GLUE-ADAPTER little-endian image reads / writes
uint32_t U32(const uint8_t *p) { return static_cast<uint32_t>(S32(p)); }
// PARITY: GLUE-ADAPTER little-endian image reads / writes
int16_t S16(const uint8_t *p) {
    int16_t v;
    std::memcpy(&v, p, 2);
    return v;
}
// PARITY: GLUE-ADAPTER little-endian image reads / writes
uint64_t U64(const uint8_t *p) {
    uint64_t v;
    std::memcpy(&v, p, 8);
    return v;
}
// PARITY: GLUE-ADAPTER little-endian image reads / writes
float F32(const uint8_t *p) {
    float v;
    std::memcpy(&v, p, 4);
    return v;
}
// PARITY: GLUE-ADAPTER little-endian image reads / writes
void W32(uint8_t *p, uint32_t v) { std::memcpy(p, &v, 4); }
// PARITY: GLUE-ADAPTER little-endian image reads / writes
void W64(uint8_t *p, uint64_t v) { std::memcpy(p, &v, 8); }
// PARITY: GLUE-ADAPTER little-endian image reads / writes
void WF(uint8_t *p, float v) { std::memcpy(p, &v, 4); }
// PARITY: GLUE-ADAPTER fcvtzs w, s: float -> s32, saturating (NaN 0)
int32_t FToI(float f) {
    if (std::isnan(f)) return 0;
    if (f >= 2147483648.0f) return INT32_MAX;
    if (f <= -2147483648.0f) return INT32_MIN;
    return static_cast<int32_t>(f);
}
// PARITY: GLUE-ADAPTER a stored pointer's bytes through the host (unmapped reads as zeros)
struct Ptr {
    Host &h;
    uint8_t zero[32] = {};
    const uint8_t *At(uint64_t a, size_t n) {
        const uint8_t *p = h.Read(a, n);
        return p ? p : zero;
    }
    int32_t S32At(uint64_t a) { return S32(At(a, 4)); }
    int16_t S16At(uint64_t a) { return S16(At(a, 2)); }
    uint64_t U64At(uint64_t a) { return U64(At(a, 8)); }
};

// PARITY: VERIFIED MtxAnmCtrl::Initialize @ 0x369800..0x369878 (the stores every reset shares: Finalize, Release,
// both SetAnimeData, CopyAnimeData, SetParentData); emu_anm
void Reset(uint8_t *a) {
    W64(a + 0x28, 0);
    W32(a + 0x30, 0);
    a[0x1e] = 1;
    a[0x1f] = 0;
    a[0x20] = 1;
    W32(a + 0x1a, 0x101);
    WF(a + 0x68, 1.0f);  // the q at 0x6f840: {1, 1, 1, 0}
    WF(a + 0x6c, 1.0f);
    WF(a + 0x70, 1.0f);
    WF(a + 0x74, 0.0f);
    a[0x34] = 0;
    std::memset(a + 0x48, 0, 0x18);  // +0x48..+0x5f
    W32(a + 0x60, 0);
    W32(a + 0x64, 0xffffffffu);
    WF(a + 0x78, 1.0f);
    WF(a + 0x7c, 1.0f);
    WF(a + 0x80, 1.0f);
    W32(a + 0x84, 0);
    W32(a + 0x88, 0);
    W32(a + 0x8c, 0xffffffffu);
    std::memset(a + 0xad, 0, 8);
    WF(a + 0x90, -1.0f);  // the d at 0x6f558: {-1, 1}
    WF(a + 0x94, 1.0f);
    std::memset(a + 0xa0, 0, 0x10);
    W32(a + 0x98, 0);
    W64(a + 0xe8, 0);
    std::memset(a + 0xb8, 0, 0x30);
}

// PARITY: VERIFIED MtxAnmCtrl::Finalize @ 0x369878 / Release @ 0x369914 (the shared _FREE + reset); emu_anm
void FreeReset(Host &h, uint8_t *a) {
    const uint64_t p = U64(a + 0x28);
    if (p) h.Free(p);
    Reset(a);
}

// PARITY: VERIFIED MtxAnmData::Draw's anime / loop / frame walk @ 0x368e48..0x368f40 (CalcLoopFrame inlined, then
// the frame walk with b.mi); emu_anm. Returns the frame record index (first + i), or -1 when nothing is drawn.
int32_t DrawFrame(Ptr &m, const uint8_t *d, int32_t anim, int32_t time) {
    if (anim < 0 || S32(d + 8) <= anim) return -1;
    const uint64_t rec = U64(d + 0x28) + (static_cast<uint64_t>(static_cast<uint32_t>(anim)) << 4);
    int32_t t = time;
    int64_t n = m.S32At(rec + 8);
    if (n >= 1) {
        uint64_t l = U64(d + 0x30) + static_cast<uint64_t>(static_cast<int64_t>(m.S32At(rec + 0xc)) * 6);
        for (; n != 0; --n, l += 6) {
            const int32_t start = m.S16At(l);
            const int32_t rel = static_cast<int32_t>(static_cast<uint32_t>(t) - static_cast<uint32_t>(start));
            if (static_cast<int64_t>(t) - start < 0) break;  // subs; b.lt
            const int32_t len = static_cast<int32_t>(static_cast<uint32_t>(m.S16At(l + 2)) - static_cast<uint32_t>(start));
            if (len <= 0) continue;
            const int32_t until = m.S16At(l + 4);
            if (until >= 1 && t > until) continue;
            t = static_cast<int32_t>(static_cast<uint32_t>(rel % len) + static_cast<uint32_t>(start));
        }
    }
    const int32_t count = m.S32At(rec);
    const int32_t first = m.S32At(rec + 4);
    int32_t idx;
    if (count <= 1) {
        idx = 0;
    } else {
        idx = count - 1;
        const uint64_t f = U64(d + 0x38) + (static_cast<uint64_t>(static_cast<int64_t>(first)) << 3);
        for (int64_t i = 0; i != static_cast<int64_t>(static_cast<uint32_t>(count - 1)); ++i) {
            t = static_cast<int32_t>(static_cast<uint32_t>(t) - static_cast<uint32_t>(m.S16At(f + 8 * i)));
            if (t < 0) {  // b.mi
                idx = static_cast<int32_t>(i);
                break;
            }
        }
    }
    return static_cast<int32_t>(static_cast<uint32_t>(first) + static_cast<uint32_t>(idx));
}

}  // namespace

// PARITY: VERIFIED MATH_MINF(float, float) @ 0x380688..0x380694 (emu_leaf: fcsel mi, a NaN gives b)
float MathMinF(float a, float b) { return a < b ? a : b; }
// PARITY: VERIFIED MATH_MAXF(float, float) @ 0x380694..0x3806a0 (emu_leaf: fcsel gt, a NaN gives b)
float MathMaxF(float a, float b) { return a > b ? a : b; }

// PARITY: VERIFIED color4f::ToRGBA @ 0x3676b8..0x36770c (fcvtzs of r / g / b / a * 255, r << 24 | g << 16 |
// b << 8 | a; ushl by the d at 0x6f6b8 = {16, 8}); emu_anm
uint32_t Color4fToRGBA(const uint8_t *c) {
    const float k = 255.0f;
    const uint32_t g = static_cast<uint32_t>(FToI(F32(c + 4) * k)) << 16;
    const uint32_t b = static_cast<uint32_t>(FToI(F32(c + 8) * k)) << 8;
    const uint32_t r = static_cast<uint32_t>(FToI(F32(c) * k));
    const uint32_t a = static_cast<uint32_t>(FToI(F32(c + 0xc) * k));
    return (g | r << 24) | b | a;
}

// PARITY: VERIFIED color4b::Mul @ 0x3672ec..0x3673c8 (each byte MATH_MIN(0xff, MATH_MAX(0, a * b * 0x8081 >> 23)));
// emu_anm
void Color4bMul(uint8_t *c, const uint8_t *o) {
    for (int i = 0; i < 4; ++i) {
        const uint32_t v = static_cast<uint32_t>(o[i]) * c[i] * 0x8081u >> 23;
        const int32_t mx = static_cast<int32_t>(v) > 0 ? static_cast<int32_t>(v) : 0;
        c[i] = static_cast<uint8_t>(mx < 0xff ? mx : 0xff);
    }
}

// PARITY: VERIFIED vector3::Add @ 0x363d58..0x363d7c; emu_anm
void Vector3Add(uint8_t *v, const uint8_t *o) {
    WF(v, F32(o) + F32(v));
    WF(v + 4, F32(o + 4) + F32(v + 4));
    WF(v + 8, F32(o + 8) + F32(v + 8));
}

// PARITY: VERIFIED MtxAnmData::Initialize @ 0x368d54..0x368d70; emu_anm
void AnmDataInitialize(uint8_t *d) {
    std::memset(d, 0, 0x10);
    std::memset(d + 0xd, 0, 8);
    std::memset(d + 0x18, 0, 0x30);
}

// PARITY: VERIFIED MtxAnmData::SetData(char *, int) @ 0x368d70..0x368dc8; emu_anm
void AnmDataSetData(Host &h, uint8_t *d, uint64_t buf, int32_t off) {
    Ptr m{h};
    const uint64_t blk = buf + static_cast<uint64_t>(static_cast<int64_t>(off));
    W64(d, blk);
    const uint64_t hdr = blk + static_cast<uint64_t>(static_cast<int64_t>(m.S32At(blk)));
    W32(d + 8, static_cast<uint32_t>(m.S32At(hdr)));
    W32(d + 0xc, static_cast<uint32_t>(static_cast<int32_t>(m.S16At(hdr + 4))));
    W32(d + 0x10, static_cast<uint32_t>(static_cast<int32_t>(m.S16At(hdr + 6))));
    W64(d + 0x18, hdr + 8);
    for (int k = 0; k < 5; ++k)  // cells, animes, loops, frames, parts
        W64(d + 0x20 + 8 * k, blk + static_cast<uint64_t>(static_cast<int64_t>(m.S32At(blk + 4 + 4 * k))));
}

// PARITY: VERIFIED MtxAnmData::SetData(MtxAnmData &) @ 0x368dc8..0x368e04; emu_anm
void AnmDataSetDataRef(uint8_t *d, const uint8_t *src) {
    std::memcpy(d + 8, src + 8, 8);
    std::memcpy(d, src, 8);
    std::memcpy(d + 0x10, src + 0x10, 4);
    std::memcpy(d + 0x18, src + 0x18, 0x30);
}

// PARITY: VERIFIED MtxAnmData::CalcLoopFrame @ 0x3691ec..0x369278; emu_anm
int32_t AnmDataCalcLoopFrame(Host &h, const uint8_t *d, int32_t anim, int32_t time) {
    Ptr m{h};
    const uint64_t rec = U64(d + 0x28) + static_cast<uint64_t>(static_cast<int64_t>(anim) << 4);
    int64_t n = m.S32At(rec + 8);
    if (n < 1) return time;
    int32_t t = time;
    uint64_t l = U64(d + 0x30) + static_cast<uint64_t>(static_cast<int64_t>(m.S32At(rec + 0xc)) * 6);
    for (; n != 0; --n, l += 6) {
        const int32_t start = m.S16At(l);
        if (static_cast<int64_t>(t) - start < 0) break;
        const int32_t rel = static_cast<int32_t>(static_cast<uint32_t>(t) - static_cast<uint32_t>(start));
        const int32_t len = static_cast<int32_t>(static_cast<uint32_t>(m.S16At(l + 2)) - static_cast<uint32_t>(start));
        if (len <= 0) continue;
        const int32_t until = m.S16At(l + 4);
        if (until >= 1 && t > until) continue;
        t = static_cast<int32_t>(static_cast<uint32_t>(rel % len) + static_cast<uint32_t>(start));
    }
    return t;
}

// PARITY: VERIFIED MtxAnmData::CalcFrameIndex @ 0x369278..0x3692d8 (no loop step: the frame walk only); emu_anm
int32_t AnmDataCalcFrameIndex(Host &h, const uint8_t *d, int32_t anim, int32_t time) {
    Ptr m{h};
    const uint64_t rec = U64(d + 0x28) + static_cast<uint64_t>(static_cast<int64_t>(anim) << 4);
    const int32_t count = m.S32At(rec);
    if (count < 2) return 0;
    const uint64_t f = U64(d + 0x38) + (static_cast<uint64_t>(static_cast<int64_t>(m.S32At(rec + 4))) << 3);
    int32_t t = time;
    for (int64_t i = 0; i != static_cast<int64_t>(static_cast<uint32_t>(count - 1)); ++i) {
        t = static_cast<int32_t>(static_cast<uint32_t>(t) - static_cast<uint32_t>(m.S16At(f + 8 * i)));
        if (t < 0) return static_cast<int32_t>(i);
    }
    return count - 1;
}

// PARITY: VERIFIED MtxAnmData::Draw @ 0x368e04..0x3691ec (the frame walk, each part's cell / image checks, the
// colour, the matrix and DrawImageEx calls); emu_anm
void AnmDataDraw(Host &h, AnmGfx &g, const uint8_t *d, uint64_t images, int32_t anim, int32_t time, float px,
                 float py, float pz, int32_t flip, uint32_t color) {
    Ptr m{h};
    const int32_t fi = DrawFrame(m, d, anim, time);
    if (fi < 0 && (anim < 0 || S32(d + 8) <= anim)) return;
    g.PushMatrix();
    g.Translate(px, py, pz);
    g.Flip(flip);
    const uint64_t fr = U64(d + 0x38) + (static_cast<uint64_t>(static_cast<int64_t>(fi)) << 3);
    const int32_t parts = m.S16At(fr + 2);
    if (parts >= 1) {
        uint8_t crev[4];
        const uint32_t cr = __builtin_bswap32(color);
        std::memcpy(crev, &cr, 4);
        for (int64_t p = 0; p < parts; ++p) {
            const int64_t pi = p + m.S32At(fr + 4);
            const uint64_t pt = U64(d + 0x40) + static_cast<uint64_t>(pi * 20);
            const int32_t cell = m.S16At(pt);
            if (cell < 0 || S32(d + 0xc) <= cell) continue;
            const uint64_t c = U64(d + 0x20) + static_cast<uint64_t>(static_cast<uint16_t>(cell)) * 10;
            const int32_t img = m.S16At(c);
            if (img < 0 || S32(d + 0x10) < img) continue;
            const uint64_t tex = m.U64At(images + 8 * static_cast<uint64_t>(static_cast<uint16_t>(img)));
            if (!tex) continue;
            uint8_t col[4];
            const uint32_t pw = __builtin_bswap32(U32(m.At(pt + 0xc, 4)));
            std::memcpy(col, &pw, 4);
            if (color != 0xffffffffu) Color4bMul(col, crev);
            g.PushMatrix();
            g.Translate(static_cast<float>(m.S16At(pt + 2)), static_cast<float>(m.S16At(pt + 4)), 0.0f);
            g.RotateRad(F32(m.At(pt + 0x10, 4)) * 0.0174532924f);
            const float w = static_cast<float>(m.S16At(c + 6)), hh = static_cast<float>(m.S16At(c + 8));
            const float u = static_cast<float>(m.S16At(c + 2)), v = static_cast<float>(m.S16At(c + 4));
            const int32_t pflip = m.S16At(pt + 0xa);
            uint32_t rgba;
            std::memcpy(&rgba, col, 4);
            rgba = __builtin_bswap32(rgba);  // color4b::ToRGBA
            if (d[0x14]) g.DrawImageEx(tex, 0.f, 0.f, w, hh, u + 0.5f, v + 0.5f, w + -1.0f, hh + -1.0f, pflip, rgba, 9);
            else g.DrawImageEx(tex, 0.f, 0.f, w, hh, u, v, w, hh, pflip, rgba, 9);
            g.PopMatrix();
        }
    }
    g.PopMatrix();
}

// PARITY: VERIFIED MtxAnmCtrl::Initialize @ 0x369800..0x369878; emu_anm
void AnmInitialize(uint8_t *a) { Reset(a); }
// PARITY: VERIFIED MtxAnmCtrl::Finalize @ 0x369878..0x369914; emu_anm
void AnmFinalize(Host &h, uint8_t *a) { FreeReset(h, a); }
// PARITY: VERIFIED MtxAnmCtrl::Release @ 0x369914..0x3699b0; emu_anm
void AnmRelease(Host &h, uint8_t *a) { FreeReset(h, a); }

// PARITY: VERIFIED MtxAnmCtrl::SetAnimeData(char *, int) @ 0x3699b0..0x369aec (MtxAnmData::SetData inlined; the
// image list _MALLOC(image max * 8), uninitialised); emu_anm
void AnmSetAnimeData(Host &h, uint8_t *a, uint64_t buf, int32_t off) {
    FreeReset(h, a);
    if (!buf) return;
    a[0x20] = 0;
    AnmDataSetData(h, a + 0xa0, buf, off);
    W64(a + 0x28, h.Malloc(static_cast<int32_t>(U32(a + 0xb0) << 3)));
    W32(a + 0x30, U32(a + 0xb0));
}

// PARITY: VERIFIED MtxAnmCtrl::SetAnimeData(MtxAnmData *) @ 0x369aec..0x369be8; emu_anm
void AnmSetAnimeDataD(Host &h, uint8_t *a, const uint8_t *data) {
    FreeReset(h, a);
    if (!data) return;
    std::memcpy(a + 0xa0, data, kAnmDataSize);
    a[0x20] = 0;
    W64(a + 0x28, h.Malloc(static_cast<int32_t>(U32(a + 0xb0) << 3)));
    W32(a + 0x30, U32(a + 0xb0));
}

// PARITY: VERIFIED MtxAnmCtrl::CopyAnimeData @ 0x369be8..0x369db0 (the type, the rect / vectors / scale, the
// frame words, the MtxAnmData, a new image list with the source's pointers); emu_anm
void AnmCopyAnimeData(Host &h, uint8_t *a, const uint8_t *src) {
    FreeReset(h, a);
    if (!src) return;
    a[0x20] = src[0x20];
    a[0x34] = src[0x34];
    std::memcpy(a + 0x38, src + 0x38, 0x10);  // Rectf
    std::memcpy(a + 0x48, src + 0x48, 0xc);   // vector3 x 3
    std::memcpy(a + 0x54, src + 0x54, 0xc);
    std::memcpy(a + 0x68, src + 0x68, 0xc);
    std::memcpy(a + 0x74, src + 0x74, 4);
    std::memcpy(a + 0x78, src + 0x78, 0xc);
    std::memcpy(a + 0x60, src + 0x60, 8);
    std::memcpy(a + 0x88, src + 0x88, 4);
    std::memcpy(a + 0x84, src + 0x84, 4);
    std::memcpy(a + 0x8c, src + 0x8c, 4);
    std::memcpy(a + 0x90, src + 0x90, 8);
    std::memcpy(a + 0x98, src + 0x98, 4);
    std::memcpy(a + 0xa0, src + 0xa0, kAnmDataSize);
    const int32_t n = S32(src + 0x30);
    W32(a + 0x30, static_cast<uint32_t>(n));
    const uint64_t list = h.Malloc(static_cast<int32_t>(static_cast<uint32_t>(n) << 3));
    W64(a + 0x28, list);
    if (n < 1) return;
    Ptr m{h};
    const uint64_t from = U64(src + 0x28);
    for (int64_t i = 0; i < n; ++i) {
        const uint64_t v = m.U64At(from + 8 * static_cast<uint64_t>(i));
        if (uint8_t *w = h.Write(U64(a + 0x28) + 8 * static_cast<uint64_t>(i), 8)) W64(w, v);
    }
}

// PARITY: VERIFIED MtxAnmCtrl::SetParentData @ 0x369db0..0x369e68 (reset, then CopyAnimeData); emu_anm
void AnmSetParentData(Host &h, uint8_t *a, const uint8_t *src) {
    FreeReset(h, a);
    if (src) AnmCopyAnimeData(h, a, src);
}

// PARITY: VERIFIED MtxAnmCtrl::SetImageList @ 0x369e68..0x369ef0 (type 0: slot i < +0xb0 of a list; type 1: a
// one-entry list made on demand, slot 0); emu_anm
void AnmSetImageList(Host &h, uint8_t *a, int32_t i, uint64_t tex) {
    if (i < 0) return;
    const int8_t type = static_cast<int8_t>(a[0x20]);
    uint64_t at = 0;
    if (type == 0) {
        if (S32(a + 0xb0) <= i || !U64(a + 0x28)) return;
        at = U64(a + 0x28) + 8 * static_cast<uint64_t>(static_cast<uint32_t>(i));
    } else if (type == 1) {
        if (!U64(a + 0x28)) {
            W64(a + 0x28, h.Malloc(8));
            W32(a + 0x30, 1);
        }
        at = U64(a + 0x28);
    } else {
        return;
    }
    if (uint8_t *w = h.Write(at, 8)) W64(w, tex);
}

// PARITY: VERIFIED MtxAnmCtrl::SetAnimeID @ 0x369ef0..0x369ef8 (`stp w1, wzr, [x0, #0x84]`); emu_anm
void AnmSetAnimeID(uint8_t *a, int32_t id) {
    W32(a + 0x84, static_cast<uint32_t>(id));
    W32(a + 0x88, 0);
}

// PARITY: VERIFIED MtxAnmCtrl::Exec @ 0x369ef8..0x369f14; emu_anm
void AnmExec(uint8_t *a) {
    if (a[0x1a]) WF(a + 0x88, F32(a + 0x94) + F32(a + 0x88));
}

// PARITY: VERIFIED MtxAnmCtrl::Draw @ 0x369f14..0x36a0a4 (the position + offset, flip, rotation, the two scales;
// type 0 MtxAnmData::Draw with the forced id or the id and the frame's fcvtzs, type 1 its one image); emu_anm
void AnmDraw(Host &h, AnmGfx &g, const uint8_t *a) {
    if (!a[0x1e]) return;
    uint8_t v[12];
    std::memcpy(v, a + 0x48, 12);
    Vector3Add(v, a + 0x54);
    const int32_t flip = S32(a + 0x60);
    g.PushMatrix();
    g.Translate(F32(v), F32(v + 4), 0.0f);
    g.Flip(flip);
    g.RotateRad(F32(a + 0x74) * 0.0174532924f);
    g.Scale(F32(a + 0x78), F32(a + 0x7c), F32(a + 0x80), 1.0f);
    g.Scale(F32(a + 0x68), F32(a + 0x6c), F32(a + 0x70), 1.0f);
    const int8_t type = static_cast<int8_t>(a[0x20]);
    if (type == 0) {
        if (U64(a + 0xa0)) {
            const int32_t id = S32(a + 0x8c) >= 0 ? S32(a + 0x8c) : S32(a + 0x84);
            AnmDataDraw(h, g, a + 0xa0, U64(a + 0x28), id, FToI(F32(a + 0x88)), 0.f, 0.f, 0.f, 0,
                        U32(a + 0x64));
        }
    } else if (type == 1) {
        Ptr m{h};
        const uint64_t list = U64(a + 0x28);
        const uint64_t tex = list ? m.U64At(list) : 0;
        if (tex && m.S32At(tex + 4) != 0) {
            const float w = F32(a + 0x40), hh = F32(a + 0x44);
            g.DrawImageEx(tex, w * -0.5f, hh * -0.5f, w, hh, F32(a + 0x38), F32(a + 0x3c), w, hh, 0, U32(a + 0x64), 9);
        }
    }
    g.PopMatrix();
}

// PARITY: VERIFIED MtxAnmManager::Exec @ 0x36a0a4..0x36a0dc (the linked animators with +0x19 and +0x1a); emu_anm
void AnmManagerExec(const std::vector<uint8_t *> &list) {
    for (uint8_t *a : list)
        if (a[0x19] && a[0x1a]) WF(a + 0x88, F32(a + 0x94) + F32(a + 0x88));
}

// PARITY: VERIFIED MtxObjCtrl::Initialize @ 0x376758..0x3767dc (MtxAnmCtrl::Initialize on +0x70); emu_anm
void ObjInitialize(uint8_t *o) {
    std::memset(o + 0x3c, 0, 8);
    for (int k = 0; k < 4; ++k) WF(o + 0x44 + 4 * k, 1.0f);
    o[0x1a] = 1;
    std::memset(o + 0x1c, 0, 0x20);
    WF(o + 0x54, 0.0f);  // the q at 0x6fa00: {0, 1, 1, 1}
    WF(o + 0x58, 1.0f);
    WF(o + 0x5c, 1.0f);
    WF(o + 0x60, 1.0f);
    W64(o + 0x68, 0);
    W32(o + 0x64, 0);
    Reset(o + 0x70);
    o[0x178] = 0;
    o[0x170] = 0;
    W32(o + 0x19c, 0xffffffffu);
    W32(o + 0x160, 0);
    W32(o + 0x174, 0);
    std::memset(o + 0x1a0, 0, 0x10);
    W32(o + 0x1b0, 0);
    std::memset(o + 0x17c, 0, 0x20);
}

// PARITY: VERIFIED MtxObjCtrl::UpdateParam @ 0x3768fc..0x37695c (the animator's position, flip, colour,
// rotation and scale from the object's); emu_anm
void ObjUpdateParam(uint8_t *o) {
    std::memcpy(o + 0xb8, o + 0x28, 8);
    std::memcpy(o + 0xc0, o + 0x30, 4);
    Vector3Add(o + 0xb8, o + 0x34);
    if (!g_anm_canary) std::memcpy(o + 0xd0, o + 0x40, 4);
    W32(o + 0xd4, Color4fToRGBA(o + 0x44));
    std::memcpy(o + 0xe4, o + 0x54, 4);
    std::memcpy(o + 0xd8, o + 0x58, 12);
}

// PARITY: VERIFIED MtxObjCtrl::Exec @ 0x37695c..0x376a58 (UpdateParam inlined, the SetMove step with fused
// multiply-adds, the anime after the move, MtxAnmCtrl::Exec, the tick counter); emu_anm
void ObjExec(uint8_t *o) {
    if (o[0x1a]) {
        ObjUpdateParam(o);
        if (o[0x178]) {
            const int32_t step = S32(o + 0x17c), steps = S32(o + 0x180);
            if (step < steps) {
                const int32_t n = step + 1;
                float t = static_cast<float>(n) / static_cast<float>(steps);
                if (std::isnan(t)) {  // 0 / 0: AArch64's default NaN (0x7fc00000; x86 makes 0xffc00000)
                    const uint32_t dn = 0x7fc00000u;
                    std::memcpy(&t, &dn, 4);
                }
                W32(o + 0x17c, static_cast<uint32_t>(n));
                const float x0 = F32(o + 0x184), y0 = F32(o + 0x188), z0 = F32(o + 0x18c);
                const float dx = F32(o + 0x190) - x0, dy = F32(o + 0x194) - y0, dz = F32(o + 0x198) - z0;
                WF(o + 0x28, std::fma(dx, t, x0));
                WF(o + 0x2c, std::fma(dy, t, y0));
                WF(o + 0x30, std::fma(dz, t, z0));
            } else {
                o[0x178] = 0;
                const int32_t id = S32(o + 0x19c);
                if (id >= 0) {
                    AnmSetAnimeID(o + 0x70, id);
                    W32(o + 0x19c, 0xffffffffu);
                }
            }
        }
        AnmExec(o + 0x70);
    }
    W32(o + 0x1b0, U32(o + 0x1b0) + 1);
}

// PARITY: VERIFIED MtxObjCtrl::Draw @ 0x376a58..0x376cd8 (no after-images: the animator; +0x174 & 3 = n: n + 1
// draws at x + 0 / 12 / 24 / 36 with the alpha scaled by 0x5858b0 >> 23, or a quarter / a half by the tick
// counter mod n + 1, then the position and colour back); emu_anm
void ObjDraw(Host &h, AnmGfx &g, uint8_t *o) {
    const int32_t n = S32(o + 0x174) & 3;
    uint8_t *a = o + 0x70;
    if (n == 0) {
        AnmDraw(h, g, a);
        return;
    }
    const int32_t k = n + 1;
    uint8_t saved[12];
    std::memcpy(saved, o + 0xb8, 12);
    const uint32_t c = U32(o + 0xd4);
    const uint32_t alpha = c & 0xff;
    const uint32_t quarter = (c >> 2) & 0x3f, half = (c >> 1) & 0x7f, rgb = c & 0xffffff00u;
    auto draw_at = [&](float dx, uint32_t col, bool add_first) {
        uint8_t v[12];
        std::memcpy(v, saved, 12);
        const float x = F32(saved);
        WF(v, add_first ? x + dx : dx + x);
        std::memcpy(o + 0xb8, v, 12);
        W32(o + 0xd4, col);
        std::memcpy(o + 0xe4, o + 0x54, 4);
        AnmDraw(h, g, a);
    };
    draw_at(0.0f, rgb | (alpha * 0x5858b0u) >> 23, true);
    const auto pick = [&](int32_t r) {
        const int32_t cnt = S32(o + 0x1b0);
        const int32_t m = cnt - cnt / k * k;
        return (m == r ? quarter : half) | rgb;
    };
    draw_at(12.0f, pick(1), true);
    if (n != 1) {
        draw_at(24.0f, pick(2), true);
        if (n != 2) draw_at(36.0f, pick(3), true);
    }
    std::memcpy(o + 0xb8, saved, 12);
    W32(o + 0xd4, c);
    std::memcpy(o + 0xe4, o + 0x54, 4);
}

// PARITY: VERIFIED MtxObjManager::Exec @ 0x376d5c..0x376d98 (the linked objects with +0x19); emu_anm
void ObjManagerExec(const std::vector<uint8_t *> &list) {
    for (uint8_t *o : list)
        if (o[0x19]) ObjExec(o);
}

// PARITY: VERIFIED MtxObjManager::IsObjMoving @ 0x376de0..0x376e14; emu_anm
bool ObjManagerIsMoving(const std::vector<const uint8_t *> &list) {
    for (const uint8_t *o : list)
        if (o[0x19] && o[0x178]) return true;
    return false;
}

// PARITY: GLUE-ADAPTER the renderer's view of an animator: AnmDraw's id / time choice and MtxAnmData::Draw's frame walk
// (the VERIFIED DrawFrame) as values
AnmShown AnmShownState(Host &h, const uint8_t *a) {
    AnmShown s;
    s.flip = S32(a + 0x60);
    uint8_t v[12];
    std::memcpy(v, a + 0x48, 12);
    Vector3Add(v, a + 0x54);
    s.x = F32(v);
    s.y = F32(v + 4);
    s.visible = a[0x1e] != 0;
    s.anime = S32(a + 0x8c) >= 0 ? S32(a + 0x8c) : S32(a + 0x84);
    s.time = FToI(F32(a + 0x88));
    if (!s.visible || static_cast<int8_t>(a[0x20]) != 0 || !U64(a + 0xa0)) return s;
    Ptr m{h};
    s.frame = DrawFrame(m, a + 0xa0, s.anime, s.time);
    return s;
}

}  // namespace ffd::mtx
