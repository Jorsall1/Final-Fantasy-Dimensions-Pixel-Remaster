// mtx_efc.cpp -- the effect player (Milestone 93): MtxEfcCtrl / MtxEfcData / KeyFrameParam / MtxEfcManager and the
// BattleClass effect starters, instruction for instruction from libjniproxy.so v1.2.0 (see mtx_efc.h). Verified by
// tools/parity/emu_efc.py.
//
// This software may be modified and distributed under the terms of the MIT license.

#include "game/mtx_efc.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace ffd::mtx {

bool g_efc_canary = false;
bool g_efcdraw_canary = false;

namespace {

constexpr uint32_t kSinDeg8[721] = {
#include "game/mtx_sindeg_table.inc"
};

// PARITY: GLUE-ADAPTER little-endian reads / writes at an address through the host (unmapped: reads 0, writes dropped)
struct M {
    Host &h;
    template <typename T> T Rd(uint64_t a) {
        T v{};
        if (const uint8_t *p = h.Read(a, sizeof(T))) std::memcpy(&v, p, sizeof(T));
        return v;
    }
    template <typename T> void Wr(uint64_t a, T v) {
        if (uint8_t *p = h.Write(a, sizeof(T))) std::memcpy(p, &v, sizeof(T));
    }
    uint8_t U8(uint64_t a) { return Rd<uint8_t>(a); }
    int16_t S16(uint64_t a) { return Rd<int16_t>(a); }
    uint16_t U16(uint64_t a) { return Rd<uint16_t>(a); }
    int32_t S32(uint64_t a) { return Rd<int32_t>(a); }
    uint32_t U32(uint64_t a) { return Rd<uint32_t>(a); }
    float F(uint64_t a) { return Rd<float>(a); }
    uint64_t P(uint64_t a) { return Rd<uint64_t>(a); }
    void W8(uint64_t a, uint8_t v) { Wr(a, v); }
    void W16(uint64_t a, uint16_t v) { Wr(a, v); }
    void W32(uint64_t a, uint32_t v) { Wr(a, v); }
    void WS32(uint64_t a, int32_t v) { Wr(a, v); }
    void WF(uint64_t a, float v) { Wr(a, v); }
    void W64(uint64_t a, uint64_t v) { Wr(a, v); }
    void Zero(uint64_t a, size_t n) {
        if (uint8_t *p = h.Write(a, n)) std::memset(p, 0, n);
    }
    void Copy(uint64_t dst, uint64_t src, size_t n) {
        uint8_t tmp[0x100] = {};
        if (const uint8_t *p = h.Read(src, n)) std::memcpy(tmp, p, n);
        if (uint8_t *q = h.Write(dst, n)) std::memcpy(q, tmp, n);
    }
    uint8_t *Ptr(uint64_t a, size_t n) { return h.Write(a, n); }
};

// PARITY: GLUE-ADAPTER fcvtzs w, s: float -> s32, saturating (NaN 0)
int32_t FToI(float f) {
    if (std::isnan(f)) return 0;
    if (f >= 2147483648.0f) return INT32_MAX;
    if (f <= -2147483648.0f) return INT32_MIN;
    return static_cast<int32_t>(f);
}
// PARITY: GLUE-ADAPTER fcvtzs w, s, #3: (f * 8) -> s32, saturating
int32_t FToIx8(float f) {
    const double v = static_cast<double>(f) * 8.0;
    if (std::isnan(v)) return 0;
    if (v >= 2147483648.0) return INT32_MAX;
    if (v <= -2147483648.0) return INT32_MIN;
    return static_cast<int32_t>(v);
}
// PARITY: GLUE-ADAPTER 32-bit wrapping / ARM integer helpers
int32_t AddS(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) + static_cast<uint32_t>(b)); }
// PARITY: GLUE-ADAPTER 32-bit wrapping / ARM integer helpers
int32_t SubS(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) - static_cast<uint32_t>(b)); }
// PARITY: GLUE-ADAPTER 32-bit wrapping / ARM integer helpers
int32_t MulS(int32_t a, int32_t b) {
    return static_cast<int32_t>(static_cast<uint32_t>(a) * static_cast<uint32_t>(b));
}
// sdiv (0 for a zero divisor; INT32_MIN / -1 wraps)
// PARITY: GLUE-ADAPTER 32-bit wrapping / ARM integer helpers
int32_t SDiv(int32_t a, int32_t b) {
    if (b == 0) return 0;
    if (a == INT32_MIN && b == -1) return INT32_MIN;
    return a / b;
}
// (v + (v < 0)) >> 1: the cinc / asr #1 halving (toward zero)
// PARITY: GLUE-ADAPTER 32-bit wrapping / ARM integer helpers
int32_t Half(int32_t v) { return SDiv(v, 2); }
// PARITY: GLUE-ADAPTER 32-bit wrapping / ARM integer helpers
float U2F(uint32_t u) {
    float f;
    std::memcpy(&f, &u, 4);
    return f;
}

// PARITY: VERIFIED the loop-frame walk CalcLoopFrame @ 0x36b3d8 and SetViewParam's two inlined copies share; emu_efc
int32_t LoopFrame(M &m, uint64_t d, uint64_t rec, int32_t t) {
    const int32_t nl = m.S16(rec + 6);
    if (nl < 1) return t;
    uint64_t lp = m.P(d + 0x30) + static_cast<uint64_t>(static_cast<int64_t>(m.S16(rec + 8)) * 6);
    for (uint32_t n = static_cast<uint32_t>(nl) & 0xffffu; n; --n, lp += 6) {
        const int32_t l0 = m.S16(lp);
        const int32_t rel = SubS(t, l0);
        if (rel < 0) return t;
        const int32_t len = SubS(m.S16(lp + 2), l0);
        if (len <= 0) continue;
        const int32_t end = m.S16(lp + 4);
        if (end >= 1 && t > end) continue;
        t = AddS(SubS(rel, MulS(SDiv(rel, len), len)), l0);
    }
    return t;
}

// PARITY: VERIFIED the key search CalcKeyIndex @ 0x36b474 and SetViewParam's inlined copies share: the key at the
// frame, else the one before it, -1 before the first; emu_efc
int32_t KeyIndex(M &m, uint64_t d, uint64_t rec, int32_t t) {
    const int32_t n = m.S16(rec + 2);
    if (n < 1) return -1;
    const int32_t start = m.S16(rec + 4);
    const uint64_t keys = m.P(d + 0x28);
    int32_t hi = AddS(start, static_cast<int32_t>(static_cast<uint32_t>(n) & 0xffffu)), lo = start;
    while (hi > lo) {
        const int32_t mid = Half(AddS(lo, hi));
        const int32_t c = SubS(m.S16(keys + static_cast<uint64_t>(static_cast<int64_t>(mid) * 6)), t);
        if (c > 0)
            hi = mid;
        else
            lo = AddS(mid, 1);
        if (c == 0) return mid;
    }
    return lo != start ? SubS(lo, 1) : -1;
}

// PARITY: VERIFIED the reset stores MtxEfcCtrl::Initialize @ 0x36cd90 / Release / Finalize / SetEffectData and the
// managers' inlined returns share; emu_efc
void Reset(M &m, uint64_t e) {
    m.W8(e + 0x1c, 0);
    m.Zero(e + 0x20, 0x10);
    m.W16(e + 0x1a, 1);
    m.WS32(e + 0x30, -1);
    m.W32(e + 0x3c, 0);
    m.WF(e + 0x34, 0.0f);
    m.WF(e + 0x38, 1.0f);
    m.W8(e + 0x40, 0);
    m.Zero(e + 0x48, 0x70);  // +0x48..+0xb7
    m.W64(e + 0xb8, 0);
    m.Zero(e + 0x100, 0x18);  // +0x100, +0x108, +0x110
    m.W32(e + 0x118, 0xffffffffu);
    m.W32(e + 0x11c, 0);
    m.Zero(e + 0x128, 0x40);
}

// PARITY: VERIFIED MtxEfcCtrl::Release's body (the frees, then Reset), which Finalize / SetEffectData inline; emu_efc
void ReleaseBody(EfcHost &h, M &m, uint64_t e) {
    if (m.U8(e + 0x40)) {
        if (const uint64_t p = m.P(e + 0x48)) h.Free(p);
    }
    if (const uint64_t s = m.P(e + 0x100)) {
        h.Free(s);
        m.W64(e + 0x100, 0);
    }
    if (const uint64_t k = m.P(e + 0x108)) h.Free(k);
    Reset(m, e);
}

// PARITY: VERIFIED a list unlink (tail, head, then the neighbours' links) as Finalize @ 0x36cf48 / FreeEfcCtrl / the
// managers do; emu_efc
void Unlink(M &m, uint64_t list, uint64_t x) {
    if (m.P(list + 8) == x) m.W64(list + 8, m.P(x + 0x10));
    if (m.P(list) == x) m.W64(list, m.P(x + 8));
    const uint64_t prev = m.P(x + 0x10), next = m.P(x + 8);
    if (prev) m.W64(prev + 8, next);
    if (next) m.W64(next + 0x10, prev);
}
// PARITY: VERIFIED MtxEfcManager::Exec @ 0x36d834..0x36d83c's free-list push (+8 = the old head, +0x10 = 0), as the
// managers' returns share; emu_efc
void PushFree(M &m, uint64_t list, uint64_t x) {
    m.W64(x + 8, m.P(list + 0x10));
    m.W64(x + 0x10, 0);
    m.W64(list + 0x10, x);
}
// PARITY: VERIFIED the pop-and-append EffectPlay @ 0x398138 inlines for an MtxEfcCtrl / MtxAnmCtrl (0 when the pool
// is empty); emu_efc
uint64_t PopAppend(M &m, uint64_t mgr) {
    const uint64_t x = m.P(mgr + 0x10);
    if (!x) return 0;
    m.W64(mgr + 0x10, m.P(x + 8));
    m.W64(x + 8, 0);
    uint64_t prev = 0;
    if (!m.P(mgr)) {
        m.W64(mgr, x);
    } else {
        prev = m.P(mgr + 8);
        m.W64(prev + 8, x);
    }
    m.W64(mgr + 8, x);
    m.W64(x + 0x10, prev);
    m.W8(x, 1);
    m.W16(x + 0x18, 0x101);
    return x;
}

}  // namespace

// PARITY: VERIFIED SinToDeg @ 0x368120..0x3681c0 (the 1/8-degree table at 0x317480, the quadrant folds); emu_efc
float SinToDeg(float deg) {
    int32_t v = FToIx8(deg);
    v = SubS(v, MulS(SDiv(v, 2880), 2880));
    {  // + 2880 * ceil(-v / 2880) for a negative v (the unsigned magic divide)
        const uint32_t a = static_cast<uint32_t>(std::max(v, 0) - static_cast<int64_t>(v));
        const bool ne = a != 0;
        uint32_t b = (a - (ne ? 1u : 0u)) >> 6;
        b = static_cast<uint32_t>((static_cast<uint64_t>(b) * 0x05b05b06u) >> 32);
        if (ne) b += 1;
        v = AddS(v, MulS(static_cast<int32_t>(b), 2880));
    }
    const uint32_t u = static_cast<uint32_t>(v);
    if (u <= 1440u) {
        const uint32_t i = u > 720u ? 1440u - u : u;
        return U2F(kSinDeg8[i]);
    }
    const uint32_t i = u < 2160u ? u - 1440u : 2880u - u;
    return -U2F(kSinDeg8[i <= 720u ? i : 0u]);
}

// PARITY: VERIFIED CosToDeg @ 0x3681c0 (SinToDeg of 90 - deg); emu_efc
float CosToDeg(float deg) { return SinToDeg(90.0f - deg); }

// PARITY: VERIFIED color4f::FromRGBA @ 0x367664 (r = rgba >> 24, g >> 16, b >> 8, a: each / 255); emu_efc
void Color4fFromRGBA(float *c, uint32_t rgba) {
    c[0] = static_cast<float>(rgba >> 24) / 255.0f;
    c[1] = static_cast<float>((rgba >> 16) & 0xffu) / 255.0f;
    c[2] = static_cast<float>((rgba >> 8) & 0xffu) / 255.0f;
    c[3] = static_cast<float>(rgba & 0xffu) / 255.0f;
}

// PARITY: VERIFIED MtxEfcEventCtrl::Initialize @ 0x36b0b0..0x36b0d8; emu_efc
void EfcEventInitialize(uint8_t *ev) {
    ev[0] = 0;
    std::memset(ev + 4, 0, 4);
    ev[8] = 0;
    ev[0x1c] = 0;
    for (size_t o : {size_t{0xc}, size_t{0x10}, size_t{0x14}, size_t{0x18}, size_t{0x20}, size_t{0x24}, size_t{0x28},
                     size_t{0x2c}}) {
        const float one = 1.0f;
        std::memcpy(ev + o, &one, 4);
    }
    ev[0x30] = 0;
    std::memset(ev + 0x34, 0, 4);
}

// PARITY: VERIFIED MtxEfcData::KeyFrameParam::Initialize @ 0x36b0d8..0x36b160 (+0x80..+0x8f and +0x94 untouched); emu_efc
void KfpInitialize(uint8_t *k) {
    std::memset(k, 0, 0x40);
    const uint32_t anchor = 0x1000100u;
    std::memcpy(k + 0x40, &anchor, 4);
    std::memset(k + 0x44, 0, 0x1c);  // +0x44 vector3 0, +0x50 0, +0x54 vector2 0, +0x5c 0
    const float one = 1.0f;
    for (size_t o = 0x60; o < 0x7c; o += 4) std::memcpy(k + o, &one, 4);  // +0x60 vector3 1, +0x6c color4f 1
    const int32_t i1 = 1;
    std::memcpy(k + 0x7c, &i1, 4);
    std::memset(k + 0x90, 0, 4);
    std::memset(k + 0x98, 0, 0x18);
    k[0xb0] = 0;
}

// PARITY: VERIFIED KeyFrameParam::Copy @ 0x36b160..0x36b19c (0xb4 bytes); emu_efc
void KfpCopy(uint8_t *k, const uint8_t *src) { std::memmove(k, src, kKfpSize); }

// PARITY: VERIFIED MtxEfcData::Initialize @ 0x36b19c..0x36b1c8; emu_efc
void EfcDataInitialize(uint8_t *d) {
    d[0] = 0;
    std::memset(d + 8, 0, 0x78);
}

// PARITY: VERIFIED MtxEfcData::SetData(char *, int) @ 0x36b1c8..0x36b27c (the block's offset table); emu_efc
void EfcDataSetData(uint8_t *d, Host &h, uint64_t buf, int32_t off) {
    M m{h};
    const uint64_t blk = buf + static_cast<uint64_t>(static_cast<int64_t>(off));
    const auto at = [&](int i) { return blk + static_cast<uint64_t>(static_cast<int64_t>(m.S32(blk + 4 * i))); };
    d[0] = 0;
    std::memset(d + 0x88, 0, 8);
    const auto put = [&](size_t o, uint64_t v) { std::memcpy(d + o, &v, 8); };
    put(8, blk);
    const uint64_t hdr = at(0);
    const int32_t frames = m.S32(hdr), layers = m.S32(hdr + 4);
    std::memcpy(d + 0x10, &frames, 4);
    std::memcpy(d + 0x14, &layers, 4);
    static constexpr int kIdx[14] = {1, 2, 3, 4, 13, 14, 15, 16, 17, 18, 19, 20, 22};
    for (int j = 0; j < 13; ++j) put(0x18 + 8 * static_cast<size_t>(j), at(kIdx[j]));
    const uint64_t cnt = at(23);
    const int32_t c = m.S32(cnt);
    std::memcpy(d + 0x80, &c, 4);
    if (c >= 1) put(0x88, cnt + 4);
}

// PARITY: VERIFIED MtxEfcData::Release @ 0x36b380..0x36b3d8 (_FREE of an owned block); emu_efc
void EfcDataRelease(Host &h, uint8_t *d) {
    if (d[0]) {
        uint64_t b;
        std::memcpy(&b, d + 8, 8);
        if (b) h.Free(b);
    }
    d[0] = 0;
    std::memset(d + 8, 0, 0x78);
}

// PARITY: VERIFIED MtxEfcData::CalcLoopFrame @ 0x36b3d8..0x36b474; emu_efc
int32_t EfcDataCalcLoopFrame(Host &h, uint64_t d, int32_t track, int32_t time) {
    M m{h};
    return LoopFrame(m, d, m.P(d + 0x20) + static_cast<uint64_t>(static_cast<int64_t>(track) * 10), time);
}

// PARITY: VERIFIED MtxEfcData::CalcKeyIndex @ 0x36b474..0x36b500; emu_efc
int32_t EfcDataCalcKeyIndex(Host &h, uint64_t d, int32_t track, int32_t time) {
    M m{h};
    return KeyIndex(m, d, m.P(d + 0x20) + static_cast<uint64_t>(static_cast<int64_t>(track) * 10), time);
}

// PARITY: VERIFIED MtxEfcData::CalcAnchorPosition @ 0x36b500..0x36b670 (byte 0 / 2: the x / y reference -- 0 the
// screen, 1 / 5 the base object, 2 / 6 the target, 3 / 4 their stored positions; bytes 1 / 3: the side); emu_efc
void EfcDataCalcAnchorPosition(Host &h, uint64_t d, uint32_t anchor, float *ox, float *oy) {
    M m{h};
    const int32_t w = m.S32(d + 0xb8), hh = m.S32(d + 0xbc);
    float s0 = static_cast<float>(-Half(w)), s1 = 0.0f, s2 = 0.0f;
    const int32_t b0 = static_cast<int8_t>(anchor & 0xffu);
    switch (b0) {
        case 0:
            s0 = s0 + static_cast<float>(Half(w));
            s2 = static_cast<float>(w);
            break;
        case 1: case 5: case 2: case 6: {
            const uint64_t o = m.P(d + ((b0 == 1 || b0 == 5) ? 0x90 : 0x98));
            if (o) {
                s0 = m.F(o + 0x1c) + s0;
                s2 = m.F(o + 0x64);
            }
            break;
        }
        case 3: case 4: {
            const uint64_t o = m.P(d + (b0 == 3 ? 0x90 : 0x98));
            if (o) {
                s0 = m.F(d + (b0 == 3 ? 0xa0 : 0xac)) + s0;
                s2 = m.F(o + 0x64);
            }
            break;
        }
        default:
            break;
    }
    float s3 = static_cast<float>(-Half(hh));
    const int32_t b2 = static_cast<int8_t>((anchor >> 16) & 0xffu);
    switch (b2) {
        case 0:
            s3 = s3 + static_cast<float>(Half(hh));
            s1 = static_cast<float>(hh);
            break;
        case 1: case 5: case 2: case 6: {
            const uint64_t o = m.P(d + ((b2 == 1 || b2 == 5) ? 0x90 : 0x98));
            if (o) {
                s3 = m.F(o + 0x20) + s3;
                s1 = m.F(o + 0x68);
            }
            break;
        }
        case 3: case 4: {
            const uint64_t o = m.P(d + (b2 == 3 ? 0x90 : 0x98));
            if (o) {
                s3 = m.F(d + (b2 == 3 ? 0xa4 : 0xb0)) + s3;
                s1 = m.F(o + 0x68);
            }
            break;
        }
        default:
            break;
    }
    const int32_t b1 = static_cast<int8_t>((anchor >> 8) & 0xffu) - 1, b3 = (static_cast<int32_t>(anchor) >> 24) - 1;
    s2 = s2 * static_cast<float>(b1);
    s1 = s1 * static_cast<float>(b3);
    s2 = s2 * 0.5f;
    s1 = s1 * 0.5f;
    *ox = s0 + s2;
    *oy = s3 + s1;
}

// PARITY: VERIFIED MtxEfcData::SetKeyViewParam @ 0x36b670..0x36b8f8 (track 0 by the layer kind: 1 an image cell,
// 3 / 4 a 16-byte value, 5 the sub-anime cell, 7 the 24-byte record; 1 the anchor, 2 the position, 3 the polar
// offset, 4 the colour, 5 the scale, 6 the rotation, 7 the value word); emu_efc
void EfcDataSetKeyViewParam(Host &h, uint64_t d, uint64_t k, int32_t kind, int32_t track, int32_t key) {
    M m{h};
    if (static_cast<uint32_t>(track) > 7u) return;
    const uint64_t keyp = m.P(d + 0x28) + static_cast<uint64_t>(static_cast<int64_t>(key) * 6);
    const int64_t v = m.S16(keyp + 4);
    const uint64_t blk = m.P(d + 8);
    const auto sub = [&](uint32_t o) { return blk + static_cast<uint64_t>(static_cast<int64_t>(m.S32(blk + o))); };
    switch (track) {
        case 0:
            switch (kind) {
                case 1: {
                    const uint64_t r = sub(0x18) + static_cast<uint64_t>(v * 0x18);
                    m.W32(k, m.U32(r));
                    m.Copy(k + 4, r + 4, 16);
                    m.W32(k + 0x14, m.U32(r + 0x14));
                    break;
                }
                case 3: case 4:
                    m.Copy(k, sub(kind == 3 ? 0x20 : 0x24) + static_cast<uint64_t>(v * 16), 16);
                    break;
                case 5: {
                    const uint64_t r = sub(0x28) + static_cast<uint64_t>(v * 0x14);
                    m.W32(k, m.U32(r));
                    m.W32(k + 4, m.U32(r + 4));
                    m.Copy(k + 8, r + 8, 12);
                    break;
                }
                case 7: {
                    const uint64_t r = sub(0x30) + static_cast<uint64_t>(v * 0x18);
                    const uint64_t x = m.P(r + 0x10);
                    m.Copy(k, r, 16);
                    m.W64(k + 0x10, x);
                    break;
                }
                default:
                    break;
            }
            break;
        case 1: {
            const uint32_t a = m.U32(m.P(d + 0x38) + static_cast<uint64_t>(v * 4));
            m.W32(k + 0x40, a);
            float x = 0, y = 0;
            EfcDataCalcAnchorPosition(h, d, a, &x, &y);
            m.WF(k + 0x98, x);
            m.WF(k + 0x9c, y);
            m.WF(k + 0xa0, 0.0f);
            m.W8(k + 0xb0, 1);
            break;
        }
        case 2:
            m.Copy(k + 0x44, m.P(d + 0x40) + static_cast<uint64_t>(v * 12), 12);
            break;
        case 3: {
            const uint64_t r = m.P(d + 0x48) + static_cast<uint64_t>(v * 12);
            m.W32(k + 0x50, m.U32(r));
            m.Copy(k + 0x54, r + 4, 8);
            break;
        }
        case 4:
            m.Copy(k + 0x6c, m.P(d + 0x60) + static_cast<uint64_t>(v * 16), 16);
            break;
        case 5:
            m.Copy(k + 0x60, m.P(d + 0x58) + static_cast<uint64_t>(v * 12), 12);
            break;
        case 6:
            m.W32(k + 0x5c, m.U32(m.P(d + 0x50) + static_cast<uint64_t>(v * 4)));
            break;
        case 7:
            m.W32(k + 0x7c, m.U32(m.P(d + 0x68) + static_cast<uint64_t>(v * 4)));
            break;
        default:
            break;
    }
}

// PARITY: VERIFIED MtxEfcData::SetKeyViewInterpolateParam @ 0x36b8f8..0x36bc78 (a linear blend toward the next key's
// value, or -- tracks 2..6 -- the next table entry; fused multiply-adds). PARITY-TODO(the mode != 1 path stores the
// original's uninitialised stack slots: nothing is stored here; no shipped key has such a mode); emu_efc
void EfcDataSetKeyViewInterpolateParam(Host &h, uint64_t d, uint64_t k, uint64_t layer, int32_t track, int32_t key,
                                       int32_t time) {
    M m{h};
    if (static_cast<uint32_t>(track) > 6u) return;
    const uint64_t keys = m.P(d + 0x28);
    const uint64_t kp = keys + static_cast<uint64_t>(static_cast<int64_t>(key) * 6);
    const uint64_t kn = keys + static_cast<uint64_t>((static_cast<int64_t>(key) + 1) * 6);
    const uint64_t blk = m.P(d + 8);
    float buf[8] = {};
    const float *src = buf;
    float table[8] = {};
    int count = 0;
    const int16_t kind = m.S16(layer + 2);
    switch (track) {
        case 0:
            if (kind == 7) {
                const uint64_t r = blk + static_cast<uint64_t>(static_cast<int64_t>(m.S32(blk + 0x30))) +
                                   static_cast<uint64_t>(static_cast<int64_t>(m.S16(kn + 4)) * 0x18);
                buf[0] = m.F(k + 8);
                buf[1] = static_cast<float>(m.S32(k + 0xc));
                buf[2] = m.F(k + 0x10);
                buf[3] = m.F(k + 0x14);
                buf[4] = m.F(r + 8);
                buf[5] = static_cast<float>(m.S32(r + 0xc));
                buf[6] = m.F(r + 0x10);
                buf[7] = m.F(r + 0x14);
                count = 4;
            } else if (kind == 5) {
                const uint64_t r = blk + static_cast<uint64_t>(static_cast<int64_t>(m.S32(blk + 0x28))) +
                                   static_cast<uint64_t>(static_cast<int64_t>(m.S16(kn + 4)) * 0x14);
                buf[0] = m.F(k + 8);
                buf[1] = m.F(k + 0xc);
                buf[2] = m.F(k + 0x10);
                buf[3] = m.F(r + 8);
                buf[4] = m.F(r + 0xc);
                buf[5] = m.F(r + 0x10);
                count = 3;
            } else {
                return;
            }
            break;
        case 1: {
            const uint32_t a = m.U32(m.P(d + 0x38) + static_cast<uint64_t>(static_cast<int64_t>(m.S16(kn + 4)) * 4));
            float x = 0, y = 0;
            EfcDataCalcAnchorPosition(h, d, a, &x, &y);
            buf[0] = m.F(k + 0x98);
            buf[1] = m.F(k + 0x9c);
            buf[2] = m.F(k + 0xa0);
            buf[3] = x;
            buf[4] = y;
            buf[5] = 0.0f;
            count = 3;
            break;
        }
        default: {  // 2..6: the value at the current key and the table entry after it
            static constexpr uint32_t kTab[7] = {0, 0, 0x40, 0x48, 0x60, 0x58, 0x50};
            static constexpr int kCount[7] = {0, 0, 3, 3, 4, 3, 1};
            count = kCount[track];
            const uint64_t at = m.P(d + kTab[track]) +
                                static_cast<uint64_t>(static_cast<int64_t>(m.S16(kp + 4)) * 4 * count);
            for (int i = 0; i < 2 * count; ++i) table[i] = m.F(at + 4 * static_cast<uint64_t>(i));
            src = table;
            break;
        }
    }
    if (m.U16(kp + 2) != 1) return;  // (the original stores its uninitialised stack slots; see above)
    float out[4] = {};
    const int32_t k0 = m.S16(kp);
    const float f = static_cast<float>(SubS(time, k0)) / static_cast<float>(SubS(m.S16(kn), k0));
    out[0] = std::fma(src[count] - src[0], f, src[0]);
    if (count != 1) {
        out[1] = std::fma(src[count + 1] - src[1], f, src[1]);
        out[2] = std::fma(src[count + 2] - src[2], f, src[2]);
        if (count != 3) out[3] = std::fma(src[7] - src[3], f, src[3]);
    }
    switch (track) {
        case 0:
            if (kind == 7) {
                m.WF(k + 8, out[0]);
                m.WS32(k + 0xc, FToI(out[1]));
                m.WF(k + 0x10, out[2]);
                m.WF(k + 0x14, out[3]);
            } else {
                m.WF(k + 8, out[0]);
                m.WF(k + 0xc, out[1]);
                m.WF(k + 0x10, out[2]);
            }
            break;
        case 1: case 2: case 3: case 5: {
            static constexpr uint32_t kDst[6] = {0, 0x98, 0x44, 0x50, 0, 0x60};
            m.WF(k + kDst[track], out[0]);
            m.WF(k + kDst[track] + 4, out[1]);
            m.WF(k + kDst[track] + 8, out[2]);
            break;
        }
        case 4:
            for (int i = 0; i < 4; ++i) m.WF(k + 0x6c + 4 * static_cast<uint64_t>(i), out[i]);
            break;
        case 6:
            m.WF(k + 0x5c, out[0]);
            break;
        default:
            break;
    }
}

// PARITY: VERIFIED MtxEfcData::SetViewParam @ 0x36bc78..0x36c5a4 (per object layer: the key-frame parameters of
// every track at the looped frame, the polar offset, the layer object's position / colour / rotation / scale /
// anime; then the event layer's colour flash (track 3) and sound (track 1) into the event record); emu_efc
void EfcDataSetViewParam(EfcHost &h, uint64_t d, uint64_t kfps, int32_t time, uint64_t efc, uint64_t ev, bool flag) {
    M m{h};
    uint8_t parent[kKfpSize] = {};
    KfpInitialize(parent);
    if (efc) {
        m.W64(d + 0x90, m.P(efc + 0x130));
        m.W64(d + 0x98, m.P(efc + 0x138));
        m.Copy(d + 0xa0, efc + 0x140, 12);
        m.Copy(d + 0xac, efc + 0x14c, 12);
        m.W64(d + 0xb8, m.P(efc + 0x110));
    } else {
        m.W64(d + 0xb0, 0);
        m.Zero(d + 0x90, 0x20);
        m.W64(d + 0xb8, 0);
    }
    int32_t count = m.S32(d + 0x14);
    if (count < 1) return;
    for (int64_t L = 0; L < count; L = L + 1, count = m.S32(d + 0x14)) {
        const uint64_t layers = m.P(d + 0x18);
        const uint64_t layer = layers + static_cast<uint64_t>(L * 16);
        if (m.U16(layer) != 0) continue;
        const uint64_t K = kfps + static_cast<uint64_t>(L * static_cast<int64_t>(kKfpSize));
        if (uint8_t *kp = m.Ptr(K, kKfpSize)) KfpInitialize(kp);
        bool any = false;
        const int32_t nt = m.S16(layer + 8);
        for (int32_t t = 0; t < nt; ++t) {
            const int32_t idx = AddS(t, m.S16(layer + 10));
            const uint64_t rec = m.P(d + 0x20) + static_cast<uint64_t>(static_cast<int64_t>(idx) * 10);
            const int32_t frame = LoopFrame(m, d, rec, time);
            const int32_t key = KeyIndex(m, d, rec, frame);
            if (key < 0) continue;
            if (flag && t == 1) continue;
            EfcDataSetKeyViewParam(h, d, K, m.S16(layer + 2), t, key);
            const uint64_t kp = m.P(d + 0x28) + static_cast<uint64_t>(static_cast<uint32_t>(key)) * 6;
            if (m.U16(kp + 2) != 0 && frame > m.S16(kp) && AddS(key, 1) < AddS(m.S16(rec + 4), m.S16(rec + 2)))
                EfcDataSetKeyViewInterpolateParam(h, d, K, layer, t, key, frame);
            if (t == 0) {
                m.WF(K + 0x94, static_cast<float>(m.S16(kp)));
                m.WF(K + 0x90, static_cast<float>(frame));
                any = true;
            }
        }
        // 0x36c0d0: the final position (+0xa4) = +0x44 plus the polar offset (angle +0x50, radii +0x54 / +0x58)
        m.Copy(K + 0xa4, K + 0x44, 8);
        m.W32(K + 0xac, m.U32(K + 0x4c));
        if (m.F(K + 0x54) != 0.0f) {
            const float c = CosToDeg(m.F(K + 0x50));
            m.WF(K + 0xa4, std::fma(c, m.F(K + 0x54), m.F(K + 0xa4)));
        }
        if (m.F(K + 0x58) != 0.0f) {
            const float s = SinToDeg(m.F(K + 0x50));
            m.WF(K + 0xa8, std::fma(-s, m.F(K + 0x58), m.F(K + 0xa8)));
        }
        if (efc && any) {
            const uint64_t obj = m.P(m.P(efc + 0x100) + static_cast<uint64_t>(L * 32) + 0x18);
            if (obj) {
                m.Copy(obj + 0x28, K + 0xa4, 8);
                m.W32(obj + 0x30, m.U32(K + 0xac));
                if (!flag) {
                    if (uint8_t *o = m.Ptr(obj + 0x28, 12)) {
                        uint8_t a[12];
                        std::memcpy(a, m.h.Read(K + 0x98, 12) ? m.h.Read(K + 0x98, 12) : a, 12);
                        Vector3Add(o, a);
                    }
                }
                if (m.U16(layers + static_cast<uint64_t>(L * 16) + 0xc) != 0) {
                    if (uint8_t *o = m.Ptr(obj + 0x28, 12)) {
                        Vector3Add(o, parent + 0x98);
                        Vector3Add(o, parent + 0xa4);
                    }
                }
                const int32_t sw = m.S32(d + 0xb8), sh = m.S32(d + 0xbc);
                m.W32(obj + 0x30, 0);
                m.WF(obj + 0x28, m.F(obj + 0x28) + static_cast<float>(Half(sw)));
                m.WF(obj + 0x2c, m.F(obj + 0x2c) + static_cast<float>(Half(sh)));
                m.Copy(obj + 0x44, K + 0x6c, 16);
                m.W32(obj + 0x54, m.U32(K + 0x5c));
                m.Copy(obj + 0x58, K + 0x60, 12);
                if (m.U16(layer + 2) == 3) {
                    const int32_t k0 = m.S32(K);
                    m.W8(obj + 0x8e, k0 == 1 ? 1 : 0);
                    m.WS32(obj + 0xf4, m.S16(K + 6));
                    float fr = static_cast<float>(m.S16(K + 8));
                    m.WF(obj + 0xf8, fr);
                    if (m.U16(K + 4) == 0) {
                        fr = std::fma(m.F(K + 0x90) - m.F(K + 0x94), m.F(K + 0xc), fr);
                        m.WF(obj + 0xf8, fr);
                    }
                    int32_t face = m.S16(K + 0xa);
                    m.WS32(obj + 0x40, face);
                    m.WS32(obj + 0xd0, face);
                    if (m.U8(obj + 0x170)) {
                        face ^= 1;
                        m.WS32(obj + 0x40, face);
                        m.WS32(obj + 0xd0, face);
                    }
                    if (k0 == 1) {
                        if (uint8_t *o = m.Ptr(obj, kObjSize)) ObjUpdateParam(o);
                    }
                }
            }
        }
        if (m.U16(m.P(d + 0x18) + static_cast<uint64_t>(L * 16) + 0xc) == 0) {
            if (const uint8_t *kp = m.h.Read(K, kKfpSize)) KfpCopy(parent, kp);
        }
    }
    // 0x36c2f8: the event layer (layer 0, type 1)
    if (!ev) return;
    const uint64_t l0 = m.P(d + 0x18);
    if (m.U16(l0) != 1) return;
    if (m.S16(l0 + 8) < 1) return;
    for (int32_t t = 0; t < m.S16(l0 + 8); ++t) {
        const int32_t idx = AddS(t, m.S16(l0 + 10));
        const uint64_t rec = m.P(d + 0x20) + static_cast<uint64_t>(static_cast<int64_t>(idx) * 10);
        const int32_t frame = LoopFrame(m, d, rec, time);
        const int32_t key = KeyIndex(m, d, rec, frame);
        if (key < 0) continue;
        const uint64_t keys = m.P(d + 0x28);
        const uint64_t kp = keys + static_cast<uint64_t>(static_cast<uint32_t>(key)) * 6;
        if (t == 3) {
            if (m.S16(kp) > time) continue;
            const uint64_t vals = m.P(d + 0x70);
            const uint64_t e = vals + static_cast<uint64_t>(static_cast<int64_t>(m.S16(kp + 4)) * 8);
            if (m.U32(e) != 0) continue;
            float c[4];
            Color4fFromRGBA(c, m.U32(e + 4));
            if (m.U16(kp + 2) != 0 && AddS(key, 1) < AddS(m.S16(rec + 4), m.S16(rec + 2)) && m.S16(kp) < time) {
                const uint64_t kn = m.P(d + 0x28) + static_cast<uint64_t>(static_cast<uint32_t>(AddS(key, 1))) * 6;
                const int32_t k0 = m.S16(kp);
                const float f = static_cast<float>(SubS(time, k0)) / static_cast<float>(SubS(m.S16(kn), k0));
                float n[4];
                Color4fFromRGBA(n, m.U32(m.P(d + 0x70) + static_cast<uint64_t>(static_cast<int64_t>(m.S16(kn + 4)) * 8) + 4));
                for (int i = 0; i < 4; ++i) c[i] = std::fma(n[i] - c[i], f, c[i]);
            }
            m.W8(ev + 0x1c, 1);
            for (int i = 0; i < 4; ++i) m.WF(ev + 0x20 + 4 * static_cast<uint64_t>(i), c[i]);
        } else if (t == 1) {
            if (m.S16(kp) != time) continue;
            m.W8(ev + 0x30, 1);
            m.WS32(ev + 0x34, m.S16(m.P(d + 0x78) + static_cast<uint64_t>(static_cast<int64_t>(m.S16(kp + 4)) * 2)));
        }
    }
}

// PARITY: VERIFIED MtxEfcCtrl::Initialize @ 0x36cd90..0x36ce00; emu_efc
void EfcInitialize(uint8_t *e) {
    e[0x1c] = 0;
    std::memset(e + 0x20, 0, 0x10);
    e[0x1a] = 1;
    e[0x1b] = 0;
    const int32_t m1 = -1;
    std::memcpy(e + 0x30, &m1, 4);
    std::memset(e + 0x3c, 0, 4);
    const float t0 = 0.0f, s1 = 1.0f;
    std::memcpy(e + 0x34, &t0, 4);
    std::memcpy(e + 0x38, &s1, 4);
    e[0x40] = 0;
    std::memset(e + 0x48, 0, 0x78);  // +0x48..+0xbf
    std::memset(e + 0x100, 0, 0x18);
    std::memcpy(e + 0x118, &m1, 4);
    std::memset(e + 0x11c, 0, 4);
    std::memset(e + 0x128, 0, 0x40);
}

// PARITY: VERIFIED MtxEfcCtrl::Finalize @ 0x36ce00..0x36d114 (each object layer's image reference, sub-animator
// and sub-effect back to its pool, then Release); emu_efc
void EfcFinalize(EfcHost &h, uint64_t e) {
    M m{h};
    for (int64_t L = 0; L < m.S32(e + 0x54); ++L) {
        const uint64_t layer = m.P(e + 0x58) + static_cast<uint64_t>(L * 16);
        if (m.U16(layer) != 0) continue;
        const int16_t kind = m.S16(layer + 2);
        const uint64_t slot = m.P(e + 0x100) + static_cast<uint64_t>(L * 32);
        if (kind == 2 || kind == 3) {
            const uint64_t a = m.P(slot + 8);
            if (!a || !m.U8(a + 0x18)) continue;
            uint64_t owner = m.P(a + 0xe8);
            if (!owner) continue;
            if (m.U8(a + 0x1b) && m.S32(a + 0xb0) >= 1) {
                for (int64_t i = 0; i < m.S32(a + 0xb0); ++i) {
                    const uint64_t tex = m.P(m.P(a + 0x28) + static_cast<uint64_t>(i * 8));
                    if (!tex) continue;
                    if (const uint64_t mgr = m.P(tex + 0x70)) h.FreeReferenceWork(mgr, tex);
                }
                if (!m.U8(a + 0x18)) continue;
                owner = m.P(a + 0xe8);
            }
            Unlink(m, owner, a);
            if (uint8_t *ap = m.Ptr(a, kAnmSize)) {
                AnmFinalize(h, ap);
                AnmInitialize(ap);
            }
            PushFree(m, owner, a);
        } else if (kind == 4) {
            const uint64_t s = m.P(slot + 0x10);
            if (!s || !m.U8(s + 0x18)) continue;
            const uint64_t owner = m.P(s + 0x120);
            if (!owner) continue;
            Unlink(m, owner, s);
            EfcFinalize(h, s);
            Reset(m, s);
            PushFree(m, owner, s);
        } else if (kind == 1) {
            const uint64_t tex = m.P(slot);
            if (!tex) continue;
            if (const uint64_t mgr = m.P(tex + 0x70)) h.FreeReferenceWork(mgr, tex);
        }
    }
    ReleaseBody(h, m, e);
}

// PARITY: VERIFIED MtxEfcCtrl::Release @ 0x36d114..0x36d1ec; emu_efc
void EfcRelease(EfcHost &h, uint64_t e) {
    M m{h};
    ReleaseBody(h, m, e);
}

// PARITY: VERIFIED MtxEfcCtrl::SetEffectData(char *, int) @ 0x36d1ec..0x36d3d4 (Release, the block's offset table
// into +0x40, _MALLOC of the layer slots and key-frame parameters, not cleared); emu_efc
void EfcSetEffectData(EfcHost &h, uint64_t e, uint64_t buf, int32_t off) {
    M m{h};
    ReleaseBody(h, m, e);
    if (!buf) return;
    if (uint8_t *d = m.Ptr(e + 0x40, 0x90)) EfcDataSetData(d, h, buf, off);
    const int32_t n = m.S32(e + 0x54);
    m.W64(e + 0x100, h.Malloc(MulS(n, 32)));
    m.W64(e + 0x108, h.Malloc(MulS(m.S32(e + 0x54), static_cast<int32_t>(kKfpSize))));
}

// PARITY: VERIFIED MtxEfcCtrl::SetEffectData(MtxEfcData *) @ 0x36d508..0x36d684 (a copy of the record, not owned);
// emu_efc
void EfcSetEffectDataD(EfcHost &h, uint64_t e, uint64_t data) {
    M m{h};
    ReleaseBody(h, m, e);
    if (!data) return;
    m.Copy(e + 0x40, data, 0xa0);
    m.Copy(e + 0xe0, data + 0xa0, 12);
    m.Copy(e + 0xec, data + 0xac, 12);
    m.W8(e + 0x40, 0);
    m.W64(e + 0xf8, m.P(data + 0xb8));
    const int32_t n = m.S32(e + 0x54);
    m.W64(e + 0x100, h.Malloc(MulS(n, 32)));
    m.W64(e + 0x108, h.Malloc(MulS(m.S32(e + 0x54), static_cast<int32_t>(kKfpSize))));
}

// PARITY: VERIFIED MtxEfcCtrl::SetImage / SetAnmCtrl / SetEfcCtrl / SetObjCtrl @ 0x36d684..0x36d744 (slot word
// `which`, inside the layer count, with data); emu_efc
void EfcSetSlot(Host &h, uint64_t e, int32_t layer, int32_t which, uint64_t p) {
    M m{h};
    const uint64_t s = m.P(e + 0x100);
    if (!s || layer < 0 || !m.P(e + 0x48) || m.S32(e + 0x54) <= layer) return;
    m.W64(s + static_cast<uint64_t>(layer) * 32 + 8 * static_cast<uint64_t>(which), p);
}

// PARITY: VERIFIED MtxEfcCtrl::SetBaseObj @ 0x36d744..0x36d770; emu_efc
void EfcSetBaseObj(Host &h, uint64_t e, uint64_t obj) {
    if (!obj) return;
    M m{h};
    m.W64(e + 0x130, obj);
    m.Copy(e + 0x140, obj + 0x28, 12);
}

// PARITY: VERIFIED MtxEfcCtrl::SetTargetObj @ 0x36d770..0x36d79c; emu_efc
void EfcSetTargetObj(Host &h, uint64_t e, uint64_t obj) {
    if (!obj) return;
    M m{h};
    m.W64(e + 0x138, obj);
    m.Copy(e + 0x14c, obj + 0x28, 12);
}

// PARITY: VERIFIED MtxEfcCtrl::Exec @ 0x36ccec..0x36cd44; emu_efc
void EfcExec(EfcHost &h, uint64_t e) {
    M m{h};
    if (!m.P(e + 0x48)) return;
    EfcDataSetViewParam(h, e + 0x40, m.P(e + 0x108), FToI(m.F(e + 0x34)), e, m.P(e + 0x128), m.U8(e + 0x1b) != 0);
    if (m.U8(e + 0x1a)) m.WF(e + 0x34, m.F(e + 0x38) + m.F(e + 0x34));
}

// PARITY: VERIFIED MtxEfcManager::Exec @ 0x36d79c..0x36d930 (each active effect: the event record, SetViewParam at
// the frame, the time step; an auto-release effect at its length goes back to its pool); emu_efc
void EfcManagerExec(EfcHost &h, uint64_t mgr, uint64_t ev) {
    M m{h};
    uint64_t next = m.P(mgr);
    while (next) {
        const uint64_t e = next;
        next = m.P(e + 8);
        if (!m.U8(e + 0x19)) continue;
        m.W64(e + 0x128, ev);
        if (m.P(e + 0x48)) {
            EfcDataSetViewParam(h, e + 0x40, m.P(e + 0x108), FToI(m.F(e + 0x34)), e, ev, m.U8(e + 0x1b) != 0);
            if (m.U8(e + 0x1a)) m.WF(e + 0x34, m.F(e + 0x38) + m.F(e + 0x34));
        }
        const uint64_t owner = m.P(e + 0x120);
        if (!owner) continue;
        if (!(m.F(e + 0x34) >= static_cast<float>(m.S32(e + 0x50)))) continue;
        if (!m.U8(e + 0x18) || m.U8(e + 0x1c)) continue;
        if (g_efc_canary) continue;
        Unlink(m, owner, e);
        EfcFinalize(h, e);
        Reset(m, e);
        PushFree(m, owner, e);
    }
}

// PARITY: VERIFIED MtxEfcManager::IsPlaying @ 0x36d9b4..0x36d9ec (an active, not held effect without +0x3c bit 0);
// emu_efc
bool EfcManagerIsPlaying(Host &h, uint64_t mgr) {
    M m{h};
    for (uint64_t e = m.P(mgr); e; e = m.P(e + 8))
        if (m.U8(e + 0x19) && !m.U8(e + 0x1c) && !(m.U8(e + 0x3c) & 1)) return true;
    return false;
}

// PARITY: VERIFIED MtxEfcManager::IsNotCheckPlaying @ 0x36d9ec..0x36da24 (the same with +0x3c bit 0); emu_efc
bool EfcManagerIsNotCheckPlaying(Host &h, uint64_t mgr) {
    M m{h};
    for (uint64_t e = m.P(mgr); e; e = m.P(e + 8))
        if (m.U8(e + 0x19) && !m.U8(e + 0x1c) && (m.U8(e + 0x3c) & 1)) return true;
    return false;
}

// ---------------------------------------------------------------------------------------------------------------
// BattleClass

// PARITY: VERIFIED BattleClass::EffectPlay(int, int, MtxObjCtrl *, MtxObjCtrl *, int, int, int) @ 0x3980a0..0x3988f4
// (an effect from the pool with btlefc's block; per object layer the image, the base / target object or a
// sub-animator (its parent's anime, a weapon, a monster or a pack anime with its images) or a sub-effect); emu_efc
uint64_t BtlEffectPlay(BtlEfcHost &h, int32_t type, int32_t id, uint64_t base, uint64_t target, int32_t variant,
                       int32_t layer, int32_t item) {
    M m{h};
    if (type < 0 || id < 0) return 0;
    const uint64_t pack = h.EfcPack();
    if (m.S32(pack) <= type) return 0;
    const int64_t toff = static_cast<int64_t>(AddS(MulS(type, 4), 4));
    if (m.S32(pack + static_cast<uint64_t>(static_cast<int64_t>(m.S32(pack + static_cast<uint64_t>(toff))))) <= id)
        return 0;
    const uint64_t mgr = h.EfcManager();
    const uint64_t e = PopAppend(m, mgr);
    if (!e) return 0;
    {
        const uint64_t p2 = h.EfcPack();
        const uint64_t sub = p2 + static_cast<uint64_t>(static_cast<int64_t>(m.S32(p2 + static_cast<uint64_t>(toff))));
        EfcSetEffectData(h, e, sub, m.S32(sub + static_cast<uint64_t>(static_cast<int64_t>(AddS(MulS(id, 4), 4)))));
    }
    EfcSetBaseObj(h, e, base);
    EfcSetTargetObj(h, e, target);
    m.WS32(e + 0x11c, layer);
    m.WS32(e + 0x110, 640);
    m.WS32(e + 0x114, 384);
    if (SubS(variant, 1) >= 0 && m.S32(e + 0xc0) >= variant) m.WS32(e + 0x118, SubS(variant, 1));
    bool base_used = false, target_used = false;
    for (int64_t L = 0; L < m.S32(e + 0x54); ++L) {
        const uint64_t lr = m.P(e + 0x58) + static_cast<uint64_t>(L * 16);
        const int32_t a = m.S16(lr + 4);
        if (a < 0) continue;
        const int32_t b = m.S16(lr + 6);
        if (b < 0) continue;
        if (m.U16(lr) != 0) continue;
        const int16_t kind = m.S16(lr + 2);
        const int32_t Li = static_cast<int32_t>(L);
        if (kind == 2 || kind == 3) {
            const int64_t bx = b;
            const uint32_t sw = static_cast<uint32_t>(a) & 0xffffu;
            if (sw == 0 || sw == 1) {  // the base / target object itself, then a child animator on its anime
                const bool tgt = sw == 1;
                bool &used = tgt ? target_used : base_used;
                const uint64_t obj = tgt ? target : base;
                if (!used) {
                    EfcSetSlot(h, e, Li, 3, obj);
                    used = true;
                    continue;
                }
                if (!obj) {
                    used = true;
                    continue;
                }
                const uint64_t amgr = h.AnmManager();
                const uint64_t an = PopAppend(m, amgr);
                if (!an) {
                    used = true;
                    continue;
                }
                if (uint8_t *ap = m.Ptr(an, kAnmSize)) {
                    uint8_t parent[kAnmSize] = {};
                    if (const uint8_t *pp = m.h.Read(obj + 0x70, kAnmSize)) std::memcpy(parent, pp, kAnmSize);
                    AnmSetParentData(h, ap, parent);
                }
                const uint64_t am2 = h.AnmManager();
                used = true;
                m.W64(an + 0xe8, am2);
                m.W16(an + 0x18, 1);
                m.W8(an + 0x1b, 0);
                EfcSetSlot(h, e, Li, 1, an);
                continue;
            }
            if (sw == 2) {  // the attacker's weapon
                int32_t wanim = -1, wpal = 0;
                if (item >= 1) {
                    if (const uint64_t it = h.ItemData(item)) {
                        wanim = m.S16(it + 0x4e);
                        wpal = m.S16(it + 0x50);
                    }
                }
                const uint64_t an = PopAppend(m, h.AnmManager());
                if (!an) continue;
                {
                    const uint64_t ap = h.AnmPack();
                    const uint64_t t = ap + static_cast<uint64_t>(static_cast<int64_t>(m.S32(ap + 0xc)));
                    if (uint8_t *p = m.Ptr(an, kAnmSize))
                        AnmSetAnimeData(h, p, t, m.S32(t + static_cast<uint64_t>(bx * 4) + 4));
                }
                const uint64_t am2 = h.AnmManager();
                m.W16(an + 0x18, 1);
                m.W64(an + 0xe8, am2);
                if (wanim >= 0 && h.IsWeaponAnimeSetOK(b, wanim)) {
                    const int32_t r = h.ReadWeaponImage(wanim, wpal);
                    if (r >= 0 && m.S32(an + 0xb0) >= 1) {
                        for (int32_t i = 0; i < m.S32(an + 0xb0); ++i) {
                            const uint64_t tex = h.GetTexture(r);
                            if (uint8_t *p = m.Ptr(an, kAnmSize)) AnmSetImageList(h, p, i, tex);
                        }
                    }
                }
                EfcSetSlot(h, e, Li, 1, an);
                continue;
            }
            if (sw == 5) {  // a monster anime: its images from the monster / chara files
                const uint64_t an = PopAppend(m, h.AnmManager());
                if (!an) continue;
                {
                    const uint64_t ap = h.AnmPack();
                    const uint64_t t = ap + static_cast<uint64_t>(static_cast<int64_t>(m.S32(ap + 0x18)));
                    if (uint8_t *p = m.Ptr(an, kAnmSize))
                        AnmSetAnimeData(h, p, t, m.S32(t + static_cast<uint64_t>(bx * 4) + 4));
                }
                m.W64(an + 0xe8, h.AnmManager());
                m.W16(an + 0x18, 1);
                for (int64_t i = 0; i < m.S32(an + 0xb0); ++i) {
                    const uint64_t list = m.P(an + 0xb8);
                    const int32_t v = m.S16(list + static_cast<uint64_t>(2 + 4 * i));
                    if (v < 0) continue;
                    const int32_t rid = static_cast<int32_t>((static_cast<uint32_t>(v) & 0xffffu) | 0x5000000u);
                    uint64_t ref = h.TexRefGet(rid);
                    if (!ref) ref = h.TexRefAlloc(rid);
                    if (!ref) continue;
                    const int32_t slot = m.S32(ref + 0x58);
                    if (slot < 0) continue;
                    const int32_t v2 = m.S16(list + static_cast<uint64_t>(2 + 4 * i));
                    if (SubS(v2, 0x200) >= 0)
                        h.LoadCharaImage(slot, SubS(v2, 0x200));
                    else
                        h.ReadResourceImageForICP(v2, slot);
                    const uint64_t tex = h.GetTexture(slot);
                    if (uint8_t *p = m.Ptr(an, kAnmSize)) AnmSetImageList(h, p, static_cast<int32_t>(i), tex);
                }
                EfcSetSlot(h, e, Li, 1, an);
                continue;
            }
            // 3, 4 and any other: pack table `a`'s anime b, its images from the pack buffer
            const uint64_t an = PopAppend(m, h.AnmManager());
            if (!an) continue;
            {
                const uint64_t ap = h.AnmPack();
                const uint64_t t = ap + static_cast<uint64_t>(static_cast<int64_t>(
                                            m.S32(ap + static_cast<uint64_t>(static_cast<int64_t>(a) * 4) + 4)));
                if (uint8_t *p = m.Ptr(an, kAnmSize))
                    AnmSetAnimeData(h, p, t, m.S32(t + static_cast<uint64_t>(bx * 4) + 4));
            }
            m.W64(an + 0xe8, h.AnmManager());
            m.W16(an + 0x18, 1);
            if (!(a == 6 && b == 0)) {
                for (int64_t i = 0; i < m.S32(an + 0xb0); ++i) {
                    const uint64_t en = m.P(an + 0xb8) + static_cast<uint64_t>(4 * i);
                    const int32_t r = h.ReadPackBufferImage(m.S16(en), m.S16(en + 2), 0);
                    if (r < 0) continue;
                    const uint64_t tex = h.GetTexture(r);
                    if (uint8_t *p = m.Ptr(an, kAnmSize)) AnmSetImageList(h, p, static_cast<int32_t>(i), tex);
                }
            }
            EfcSetSlot(h, e, Li, 1, an);
        } else if (kind == 4) {  // a sub-effect, held by this one (out of the manager's list)
            const uint64_t s = BtlEffectPlay(h, a, b, base, target, 0, layer, item);
            if (!s) continue;
            Unlink(m, h.EfcManager(), s);
            m.W16(s + 0x18, 1);
            m.W8(s + 0x1b, 1);
            m.W64(s + 0x110, 0);
            m.W64(s + 0x120, h.EfcManager());
            EfcSetSlot(h, e, Li, 2, s);
        } else if (kind == 1) {  // an image
            const int32_t r = h.ReadPackBufferImage(a, b, 0);
            if (r < 0) continue;
            EfcSetSlot(h, e, Li, 0, h.GetTexture(r));
        }
    }
    m.W64(e + 0x120, h.EfcManager());
    if (base && m.U8(base + 0x170)) m.WS32(e + 0x2c, 1);
    return e;
}

// PARITY: VERIFIED BattleClass::EffectPlay(int, int, BTLACT *, BTLACT *, int[, int]) @ 0x398edc..0x398fa0 (the
// actors' objects [+0x648], the actor's item +0x17c; +0x2c = 1 for a +0x83c actor); emu_efc
uint64_t BtlEffectPlayAct(BtlEfcHost &h, int32_t type, int32_t id, uint64_t act, uint64_t target, int32_t variant,
                          int32_t layer) {
    M m{h};
    const uint64_t bo = act ? m.P(act + 0x648) : 0, to = target ? m.P(target + 0x648) : 0;
    if (!act) return BtlEffectPlay(h, type, id, bo, to, variant, layer, -1);
    const uint64_t e = BtlEffectPlay(h, type, id, bo, to, variant, layer, m.S32(act + 0x17c));
    if (e && m.U8(act + 0x83c)) m.WS32(e + 0x2c, 1);
    return e;
}

// PARITY: VERIFIED BattleClass::FreeEfcCtrl @ 0x3988f4..0x39898c; emu_efc
void BtlFreeEfcCtrl(BtlEfcHost &h, uint64_t e) {
    M m{h};
    const uint64_t mgr = h.EfcManager();
    if (!m.U8(e + 0x18)) return;
    Unlink(m, mgr, e);
    EfcFinalize(h, e);
    if (uint8_t *p = m.Ptr(e, kEfcSize)) EfcInitialize(p);
    PushFree(m, mgr, e);
}

// PARITY: VERIFIED BattleClass::SetEfcData @ 0x398e80..0x398ec0; emu_efc
void BtlSetEfcData(BtlEfcHost &h, uint64_t e, int32_t type, int32_t id) {
    M m{h};
    const uint64_t p = h.EfcPack();
    const uint64_t sub = p + static_cast<uint64_t>(static_cast<int64_t>(
                                 m.S32(p + static_cast<uint64_t>(static_cast<int64_t>(AddS(MulS(type, 4), 4))))));
    EfcSetEffectData(h, e, sub, m.S32(sub + static_cast<uint64_t>(static_cast<int64_t>(AddS(MulS(id, 4), 4)))));
}

// PARITY: VERIFIED BattleClass::EfcCtrlWorkExec @ 0x386b1c..0x386b4c; emu_efc
void BtlEfcCtrlWorkExec(BtlEfcHost &h, uint64_t ev) {
    if (ev) {
        if (uint8_t *p = h.Write(ev, kEfcEventSize)) EfcEventInitialize(p);
    }
    EfcManagerExec(h, h.EfcManager(), ev);
}

namespace {
// PARITY: VERIFIED the effect's y clamp PlayDamageEfc @ 0x3a23e0 / PlayMissEfc / PlayStanEfc share (MATH_MINF(275 -
// h / 2 - 8, MATH_MAXF(16, y))); emu_efc
void ClampY(M &m, uint64_t e, uint64_t obj) {
    const float y = m.F(obj + 0x68) * -0.5f + 275.0f;  // (fmul then fadd: built without contraction)
    const float s8 = y + -8.0f;
    const float x = m.F(e + 0x140), z = m.F(e + 0x148), cur = m.F(e + 0x144);
    const float mx = 16.0f > cur ? 16.0f : cur;
    const float mn = s8 < mx ? s8 : mx;
    m.WF(e + 0x140, x);
    m.WF(e + 0x144, mn);
    m.WF(e + 0x148, z);
}
// PARITY: VERIFIED the +0x2c flag stores after EffectPlay in the miss / stun effects @ 0x3a25c0 (a null effect
// writes to address 0x2c in the original); emu_efc
void SideFlags(BtlEfcHost &h, M &m, uint64_t act, uint64_t e) {
    if (e && m.U8(act + 0x83c)) m.WS32(e + 0x2c, 1);
    const uint64_t obj = m.P(act + 0x648);
    if (m.U8(obj + 0x170)) m.W32(e + 0x2c, m.U32(e + 0x2c) & 0xfffffffeu);
    if (h.B8(0x7de8) & 4) m.W32(e + 0x2c, m.U32(e + 0x2c) | 1u);
}
// PARITY: VERIFIED PlayMissEfc @ 0x3a2574..0x3a273c / PlayStanEfc @ 0x3a273c..0x3a2904 (effect id 1 / 2, the
// word's cell x 8 / 80 and size 56 x 16 / 72 x 16, the language's row)
uint64_t MissStan(BtlEfcHost &h, uint64_t act, int32_t id, float x, float w, float hh) {
    M m{h};
    const uint64_t e = BtlEffectPlay(h, 0, id, m.P(act + 0x648), 0, -1, 7, m.S32(act + 0x17c));
    SideFlags(h, m, act, e);
    static constexpr int32_t kRow[6] = {0, 1, 2, 3, 4, -1};  // .rodata 0x3187b0
    for (int64_t L = 0; L < m.S32(e + 0x54); ++L) {
        if (m.U16(m.P(e + 0x58) + static_cast<uint64_t>(L * 16)) != 0) continue;
        const uint64_t an = m.P(m.P(e + 0x100) + static_cast<uint64_t>(8 + L * 32));
        m.W8(an + 0x1b, 0);
        const uint64_t tex = h.GetTexture(2);
        if (uint8_t *p = m.Ptr(an, kAnmSize)) AnmSetImageList(h, p, 0, tex);
        m.WF(an + 0x38, x);
        m.WF(an + 0x40, w);
        m.WF(an + 0x44, hh);
        m.W8(an + 0x34, 1);
        m.W8(an + 0x20, 1);
        const int32_t lang = h.Language();
        const int32_t row = lang >= 0 && lang < 6 ? kRow[lang] : 0;
        m.WF(an + 0x3c, static_cast<float>(AddS(MulS(row, 16), 0xb0)));
    }
    ClampY(m, e, m.P(act + 0x648));
    return e;
}
}  // namespace

// PARITY: VERIFIED BattleClass::PlayDamageEfc @ 0x3a22d0..0x3a2574 (effect 0 / 3 with the value's digits: one
// image animator per digit, the flags 0x10 (heal) / 0x20 (the second number)); emu_efc
uint64_t BtlPlayDamageEfc(BtlEfcHost &h, uint64_t act, bool first) {
    M m{h};
    const uint32_t bc = m.U32(act + 0xbc);
    int32_t flags;
    uint64_t vp;
    if (first) {
        if (!(bc & 0x10u)) return 0;
        flags = 0;
        vp = act + 0xc8;
    } else {
        if (!(bc & 0x20u)) return 0;
        flags = 0x20;
        vp = act + 0xd0;
    }
    if (!(bc & 0x30u)) return 0;
    int32_t v = m.S32(vp);
    const uint64_t e = BtlEffectPlay(h, 0, h.B8(0x7db3) ? 3 : 0, m.P(act + 0x648), 0, -1, 7, m.S32(act + 0x17c));
    if (e && m.U8(act + 0x83c)) m.WS32(e + 0x2c, 1);
    const uint64_t obj = m.P(act + 0x648);
    if (m.U8(obj + 0x170)) m.W32(e + 0x2c, m.U32(e + 0x2c) & 0xfffffffeu);
    if (h.B8(0x7de8) & 4)
        m.W32(e + 0x2c, m.U32(e + 0x2c) | 1u);
    else if (!e)
        return 0;
    ClampY(m, e, obj);
    const int32_t fl = v > 0 ? (flags | 0x10) : flags;
    v = v < 0 ? SubS(0, v) : v;
    int32_t digits = 1;
    int32_t div;
    if (v < 10) {
        div = 1;
    } else {
        uint32_t p = 10;
        do {
            p = p * 10u;
            ++digits;
        } while (v >= static_cast<int32_t>(p));
        div = static_cast<int32_t>(p / 10u);
    }
    const int32_t n = m.S32(e + 0x54);
    if (n < 1) return e;
    const float fflags = static_cast<float>(fl);
    const float x0 = static_cast<float>(SubS(static_cast<int32_t>(static_cast<uint32_t>(SubS(n, digits)) << 3), 8));
    for (int64_t L = 0; L < m.S32(e + 0x54); ++L) {
        if (m.U16(m.P(e + 0x58) + static_cast<uint64_t>(L * 16)) != 0) continue;
        const uint64_t an = m.P(m.P(e + 0x100) + static_cast<uint64_t>(8 + L * 32));
        m.W8(an + 0x1b, 0);
        if (static_cast<uint64_t>(L) > static_cast<uint64_t>(static_cast<uint32_t>(digits))) {
            if (uint8_t *p = m.Ptr(an, kAnmSize)) AnmSetImageList(h, p, 0, 0);
        } else {
            const int32_t q = SDiv(v, div);
            const int32_t digit = SubS(q, MulS(SDiv(q, 10), 10));
            const uint64_t tex = h.GetTexture(2);
            if (uint8_t *p = m.Ptr(an, kAnmSize)) AnmSetImageList(h, p, 0, tex);
            m.WF(an + 0x3c, fflags);
            m.WF(an + 0x40, 15.0f);
            m.WF(an + 0x44, 15.0f);
            m.W8(an + 0x34, 1);
            div = SDiv(div, 10);
            m.WF(an + 0x54, x0);
            m.WF(an + 0x38, static_cast<float>(MulS(digit, 16)));
        }
        m.W8(an + 0x20, 1);
    }
    return e;
}

// PARITY: VERIFIED BattleClass::PlayMissEfc @ 0x3a2574..0x3a273c; emu_efc
uint64_t BtlPlayMissEfc(BtlEfcHost &h, uint64_t act) { return MissStan(h, act, 1, 8.0f, 56.0f, 16.0f); }

// PARITY: VERIFIED BattleClass::PlayStanEfc @ 0x3a273c..0x3a2904; emu_efc
uint64_t BtlPlayStanEfc(BtlEfcHost &h, uint64_t act) { return MissStan(h, act, 2, 80.0f, 72.0f, 16.0f); }

// PARITY: VERIFIED BattleClass::PlayAttackMotion @ 0x3a3c58..0x3a3de8 (effect type 2: the hand's weapon motion on
// every target, kept at +0x180; the layer 2 + party slot for a party actor); emu_efc
void BtlPlayAttackMotion(BtlEfcHost &h, uint64_t act) {
    M m{h};
    const uint32_t b4 = m.U32(act + 0xb4);
    int32_t id = 0, variant = 0;
    if (b4 & 0x20u) {
        id = 0;
    } else if (b4 & 0x10u) {
        id = 1;
    } else {
        const int32_t hand = m.S32(act + 0x178);
        id = AddS(hand, 2);
        const uint64_t hp = act + static_cast<uint64_t>(static_cast<int64_t>(hand) * 4);
        if (m.S32(hp + 0x16c) != 0) {
            if (const uint64_t it = h.ItemData(m.S32(hp + 0x164))) {
                const int32_t w8 = m.S16(it + 0x56);
                variant = m.S16(it + 0x5a);
                id = AddS(AddS(m.S32(act + 0x178), MulS(w8, 2)), 2);
            }
        }
    }
    for (int32_t i = 0; i < h.B32(0x7e9c); ++i) {
        const int32_t side = m.S32(act + 0x14), slot = m.S32(act + 4);
        const int32_t layer = (side == 0 && slot < h.ActivePartyCount() && slot > -1) ? AddS(slot, 2) : 1;
        const uint64_t tgt = h.B64(0x7ea0 + 8 * static_cast<uint32_t>(i));
        const uint64_t to = tgt ? m.P(tgt + 0x648) : 0;
        const uint64_t e = BtlEffectPlay(h, 2, id, m.P(act + 0x648), to, variant, layer, m.S32(act + 0x17c));
        if (e && m.U8(act + 0x83c)) m.WS32(e + 0x2c, 1);
        m.W64(act + 0x180, e);
        const int32_t s2 = m.S32(act + 0x14);
        const bool bit = m.U8(m.P(act + 0x648) + 0x40) & 1;
        if ((s2 == 1 && !bit) || (s2 == 0 && bit)) m.WS32(e + 0x2c, 1);
    }
}

// PARITY: VERIFIED BattleClass::PlayAttackEffect @ 0x3a3de8..0x3a3f40 (effect type 4: the weapon's hit effect on each
// hit target, or the +0x81a8 override); emu_efc
void BtlPlayAttackEffect(BtlEfcHost &h, uint64_t act, bool all) {
    M m{h};
    int32_t id = 0, variant = -1;
    if (!(m.U8(act + 0xb4) & 0x30)) {
        const int32_t w = m.S32(act + 0x17c);
        if (w != 0) {
            const uint64_t it = h.ItemData(w);
            id = SubS(m.S16(it + 0x58), 1);
            if (id < 0) return;
            variant = m.S16(it + 0x5a);
        }
    }
    for (int32_t i = 0; i < h.B32(0x7e9c); ++i) {
        const uint64_t tgt = h.B64(0x7ea0 + 8 * static_cast<uint32_t>(i));
        if (!all && !(m.U16(tgt + 0xbc) & 0x3f0u)) continue;
        const uint64_t to = tgt ? m.P(tgt + 0x648) : 0;
        uint64_t e;
        if (h.B8(0x81a8))
            e = BtlEffectPlay(h, h.B32(0x81ac), h.B32(0x81b0), m.P(act + 0x648), to, h.B32(0x81b4), 7,
                              m.S32(act + 0x17c));
        else
            e = BtlEffectPlay(h, 4, id, m.P(act + 0x648), to, variant, 7, m.S32(act + 0x17c));
        if (!e) continue;
        if (m.U8(act + 0x83c)) m.WS32(e + 0x2c, 1);
        if (m.S32(tgt + 0x14) == 0) m.WS32(e + 0x2c, 1);
    }
}

// ---------------------------------------------------------------------------------------------------------------
// Milestone 94

namespace {
constexpr uint32_t kColorTbl[255] = {
#include "game/mtx_color_tbl.inc"
};

// PARITY: GLUE-ADAPTER little-endian word / float stores into a host byte image
void W32At(uint8_t *p, uint32_t v) { std::memcpy(p, &v, 4); }
// PARITY: GLUE-ADAPTER (as W32At)
void WFAt(uint8_t *p, float v) { std::memcpy(p, &v, 4); }
}  // namespace

// PARITY: VERIFIED the .rodata words at GameClass::_color_tbl @ 0x319a50 (ldr w, [tbl, u8 - 1, uxtw #2]); emu_efc
uint32_t ColorTblWord(uint32_t i) { return i < 255 ? kColorTbl[i] : 0; }

// PARITY: VERIFIED MtxParticle::Initialize @ 0x376f04..0x377030 (Finalize @ 0x377030..0x37715c stores the same:
// the d at 0x6f7a0 = {FLT_MAX - 1 ulp x 2, -(FLT_MAX - 1 ulp)}, 0x6f378 = {FLT_MAX', 0}, 0x6f3f0 = {1, 0}); emu_efc
void ParticleInitialize(uint8_t *p) {
    const uint32_t kHi = 0x7f7fffeeu, kLo = 0xff7fffeeu;
    for (uint32_t o : {0x1cu, 0x24u, 0x2cu, 0x3cu, 0x44u, 0x54u, 0x5cu, 0x70u, 0x88u, 0xa0u, 0xb4u, 0xbcu, 0xccu, 0xd4u,
                       0xe4u, 0xecu, 0x100u, 0x118u, 0x130u, 0x148u, 0x15cu, 0x164u, 0x174u, 0x17cu, 0x18cu, 0x194u})
        std::memset(p + o, 0, 8);
    for (uint32_t o : {0x78u, 0x90u, 0xa8u, 0x108u, 0x120u, 0x138u, 0x150u}) W32At(p + o, 0);
    for (uint32_t o : {0x34u, 0x4cu, 0x64u, 0xc4u, 0xdcu, 0xf4u, 0x16cu, 0x184u, 0x19cu}) {
        W32At(p + o, kHi);
        W32At(p + o + 4, kLo);
    }
    for (uint32_t o : {0x7cu, 0x94u, 0xacu}) {
        W32At(p + o, kHi);
        W32At(p + o + 4, 0);
    }
    for (uint32_t o : {0x10cu, 0x124u, 0x13cu, 0x154u}) {
        WFAt(p + o, 1.0f);
        W32At(p + o + 4, 0);
    }
    for (uint32_t o : {0x6cu, 0x84u, 0x9cu, 0xfcu, 0x114u, 0x12cu, 0x144u}) WFAt(p + o, 1.0f);
    std::memset(p + 0x1a8, 0, 0x24);  // +0x1a8..+0x1cb
}

// PARITY: VERIFIED MtxObjCtrl::Finalize @ 0x3767dc..0x37686c (MtxAnmCtrl::Release on +0x70, then the stores
// MtxObjCtrl::Initialize makes, MtxAnmCtrl::Initialize on +0x70 among them); emu_efc
void ObjFinalize(Host &h, uint8_t *o) {
    AnmRelease(h, o + 0x70);
    ObjInitialize(o);
}

// PARITY: VERIFIED BattleClass::PlayMagicStartEffect @ 0x3a4304..0x3a4350 (EffectPlay(3, id, obj, 0, -1, 7, +0x17c),
// +0x2c = 1 with +0x83c); emu_efc
uint64_t BtlPlayMagicStartEffect(BtlEfcHost &h, uint64_t act, int32_t id) {
    M m{h};
    const uint64_t e = BtlEffectPlay(h, 3, id, m.P(act + 0x648), 0, -1, 7, m.S32(act + 0x17c));
    if (e && m.U8(act + 0x83c)) m.WS32(e + 0x2c, 1);
    return e;
}

// PARITY: VERIFIED BattleClass::PlayActionEffect(int, BTLACT *, BTLACT *, int) @ 0x399574..0x399608 (effect type 1:
// act's object onto other's, or onto act's +0x448 target's with no other; no act: base 0 and item -1). DamageActionExec's
// hurt effect (0x38f294..0x38f36c, id = side != 0), ChrActionStart's fusion flash (0x3a5124..0x3a5218, id 6) and
// SetMagicTarget's reflect-all mark (0x3a428c..0x3a42d4, id 0x19) inline this call with other = 0, layer 7; emu_efc
uint64_t BtlPlayActionEffect(BtlEfcHost &h, int32_t id, uint64_t act, uint64_t other, int32_t layer) {
    M m{h};
    uint64_t base = 0, tgt = 0;
    if (other) {
        if (!act) return BtlEffectPlay(h, 1, id, 0, m.P(other + 0x648), -1, layer, -1);
        base = m.P(act + 0x648);
        tgt = m.P(other + 0x648);
    } else {
        const uint64_t o = m.P(act + 0x448);
        base = m.P(act + 0x648);
        tgt = o ? m.P(o + 0x648) : 0;
    }
    const uint64_t e = BtlEffectPlay(h, 1, id, base, tgt, -1, layer, m.S32(act + 0x17c));
    if (e && m.U8(act + 0x83c)) m.WS32(e + 0x2c, 1);
    return e;
}

namespace {
// PARITY: VERIFIED the palette loop PlayTargetMagicEffect @ 0x3a4728..0x3a47a8 and SetTargetPalRotate @
// 0x3a48f0..0x3a495c share: per image of the target's object (+0x98 list, +0xa0 count re-read), CreatePaletteFade(pal,
// 0, colour, 0xff), SetPaletteEvent(pal, 2, colour, 0xff, 8, true, delay), then the target's +0x62a = 1; emu_efc
void PalFadeLoop(BtlEfcHost &h, M &m, uint64_t t, uint64_t obj, int32_t colour, int32_t delay) {
    for (int64_t j = 0; j < m.S32(obj + 0xa0); ++j) {
        const int32_t pal = m.S32(m.P(m.P(obj + 0x98) + static_cast<uint64_t>(j) * 8) + 0x58);
        h.CreatePaletteFade(pal, 0, colour, 0xff);
        h.SetPaletteEvent(pal, 2, colour, 0xff, 8, true, delay);
        m.W8(t + 0x62a, 1);
    }
}
// PARITY: GLUE-ADAPTER BattleClass +0x7ea0 + 8 i (the target list's BTLACT *) through the host
uint64_t Target(BtlEfcHost &h, int64_t i) { return h.B64(static_cast<uint32_t>(0x7ea0 + 8 * i)); }
}  // namespace

// PARITY: VERIFIED BattleClass::SetTargetPalRotate @ 0x3a4874..0x3a4984 (the targets with a +0xbc 0x3f0 hit and an
// object image list; the count re-read after each such target); emu_efc
void BtlSetTargetPalRotate(BtlEfcHost &h, int32_t colour) {
    M m{h};
    int32_t n = h.B32(0x7e9c);
    for (int64_t i = 0; i < n; ++i) {
        const uint64_t t = Target(h, i);
        if (!(m.U16(t + 0xbc) & 0x3f0u)) continue;
        const uint64_t obj = m.P(t + 0x648);
        if (m.S32(obj + 0xa0) < 1) continue;
        PalFadeLoop(h, m, t, obj, colour, 0);
        n = h.B32(0x7e9c);
    }
}

// PARITY: VERIFIED BattleClass::PlayTargetMagicEffect @ 0x3a4414..0x3a4874 (the whole-party / whole-enemy effect on
// the first target (+0x48 / +0x4a, variant +0x4f / +0x50) when not every target reflects; otherwise each target's
// own effect (+0x46, +0x4e; staggered 3 frames apart with +0x56 bit 3) or the reflect effect (magic 0x15) on a
// reflecting one; the +0x52 palette fade on hit targets); emu_efc
void BtlPlayTargetMagicEffect(BtlEfcHost &h, uint64_t mgc, uint64_t caster, bool flag) {
    M m{h};
    const int32_t n = h.B32(0x7e9c);
    if (n < 1) return;
    int32_t refl = 0;
    for (int64_t i = 0; i < n; ++i) refl = AddS(refl, static_cast<int32_t>((m.U32(Target(h, i) + 0xbc) >> 2) & 1u));
    const uint64_t t0 = Target(h, 0);
    const int32_t side = m.S32(t0 + 0x14);
    bool each = false;  // [x29 - 4]
    int32_t whole = 0;
    uint8_t variant = 0;
    bool play = false;
    const auto pick = [&](int32_t w11, uint32_t var_off) {
        if (n <= 1 && m.S16(mgc + 0x46) > 0) {
            each = true;
        } else if (refl >= n) {
            each = false;
        } else {
            whole = w11;
            variant = m.U8(mgc + var_off);
            play = true;
        }
    };
    if (side == 0 && m.S16(mgc + 0x48) >= 1) {
        pick(m.S16(mgc + 0x48), 0x4f);
    } else {
        each = true;
        if (side == 1 && m.S16(mgc + 0x4a) >= 1) pick(m.S16(mgc + 0x4a), 0x50);
    }
    if (play) {
        const uint16_t f56 = m.U16(mgc + 0x56);
        const uint64_t e = BtlEffectPlay(h, 4, SubS(whole & 0xffff, 1), m.P(caster + 0x648), m.P(t0 + 0x648), variant,
                                         (f56 & 2u) ? 0 : 7, m.S32(caster + 0x17c));
        if (e && m.U8(caster + 0x83c)) m.WS32(e + 0x2c, 1);
        if ((h.B8(0x7de8) & 4u) && (m.U16(mgc + 0x56) & 4u)) m.WS32(e + 0x2c, 1);
        each = false;
        if (flag && m.U8(mgc + 0x52)) BtlSetTargetPalRotate(h, static_cast<int32_t>(ColorTblWord(m.U8(mgc + 0x52) - 1u)));
    }
    int32_t stagger = 0;  // w23
    for (int64_t i = 0; i < h.B32(0x7e9c); ++i) {
        const uint64_t t = Target(h, i);
        if (m.U8(t + 0xbc) & 4u) {  // 0x3a47bc: reflected
            const uint64_t rm = h.MgcData(0x15);
            const uint16_t f = m.U16(rm + 0x56);
            const int32_t w9 = m.S16(rm + 0x46);
            const uint64_t e = BtlEffectPlay(h, 4, SubS(w9, 1), m.P(caster + 0x648), m.P(t + 0x648), m.U8(rm + 0x4e),
                                             (f & 2u) ? 0 : 7, m.S32(caster + 0x17c));
            if (e && m.U8(caster + 0x83c)) m.WS32(e + 0x2c, 1);
            if (m.S32(t + 0x14) == 0 && !(m.U16(rm + 0x56) & 4u)) m.WS32(e + 0x2c, 1);
            if ((h.B8(0x7de8) & 4u) && (m.U16(rm + 0x56) & 4u)) m.WS32(e + 0x2c, 1);
            continue;
        }
        const int32_t s46 = m.S16(mgc + 0x46);
        if (!(each && s46 > 0)) continue;
        const uint16_t f56 = m.U16(mgc + 0x56);
        const uint64_t e = BtlEffectPlay(h, 4, SubS(s46 & 0xffff, 1), m.P(caster + 0x648), m.P(t + 0x648),
                                         m.U8(mgc + 0x4e), (f56 & 2u) ? 0 : 7, m.S32(caster + 0x17c));
        if (e && m.U8(caster + 0x83c)) m.WS32(e + 0x2c, 1);
        if (m.S32(t + 0x14) == 0 && !(m.U16(mgc + 0x56) & 4u)) m.WS32(e + 0x2c, 1);
        const uint8_t b = h.B8(0x7de8);
        const uint16_t f = m.U16(mgc + 0x56);
        if ((b & 4u) && (f & 4u)) m.WS32(e + 0x2c, 1);
        int32_t next = stagger;
        if ((f & 8u) && !g_efc_canary) {  // (the canary also drops the stagger)
            m.WF(e + 0x34, static_cast<float>(SubS(0, stagger)));
            next = AddS(stagger, 3);
        }
        if ((m.U16(t + 0xbc) & 0x3f0u) && flag) {
            if (const uint8_t c = m.U8(mgc + 0x52)) {
                const uint64_t obj = m.P(t + 0x648);
                if (m.S32(obj + 0xa0) >= 1)
                    PalFadeLoop(h, m, t, obj, static_cast<int32_t>(ColorTblWord(c - 1u)), stagger);
            }
        }
        stagger = next;
    }
}

namespace {
// PARITY: VERIFIED the MtxObjectAllocater reset InitEffectWork @ 0x382e3c..0x382f9c / ReleaseEffectWork's second
// loops inline: head / tail / free = 0, then each element (the array +0x20 and count +0x18 re-read after each
// Initialize) initialized and pushed on the free list; emu_efc
template <typename F> void PoolReset(M &m, uint64_t mgr, uint64_t stride, F init) {
    m.Zero(mgr, 0x18);
    if (m.S32(mgr + 0x18) < 1) return;
    uint64_t arr = m.P(mgr + 0x20);
    for (int64_t i = 0;;) {
        const uint64_t off = static_cast<uint64_t>(i) * stride;
        init(arr + off);
        arr = m.P(mgr + 0x20);
        ++i;
        const uint64_t x = arr + off;
        m.W64(x + 8, m.P(mgr + 0x10));
        m.W64(x + 0x10, 0);
        m.W64(mgr + 0x10, x);
        if (i >= m.S32(mgr + 0x18)) break;
    }
}
// PARITY: VERIFIED ReleaseEffectWork @ 0x3833ac..0x383440 (and its two copies): Finalize every allocated element
// (+0 set; the count re-read after each), then the reset above (skipped, with only the zeroing, for count < 1); emu_efc
template <typename Fin, typename Init> void PoolRelease(M &m, uint64_t mgr, uint64_t stride, Fin fin, Init init) {
    int32_t cnt = m.S32(mgr + 0x18);
    if (cnt < 1) {
        m.Zero(mgr, 0x18);
        return;
    }
    for (int64_t i = 0; i < cnt; ++i) {
        const uint64_t x = m.P(mgr + 0x20) + static_cast<uint64_t>(i) * stride;
        if (!m.U8(x)) continue;
        fin(x);
        cnt = m.S32(mgr + 0x18);
    }
    if (cnt < 1) {
        m.Zero(mgr, 0x18);
        return;
    }
    PoolReset(m, mgr, stride, init);
}
}  // namespace

// PARITY: VERIFIED BattleClass::InitEffectWork @ 0x382e18..0x382fac (InitReferenceWork(n, 0x200), then the animator,
// object, effect and particle pools reset); emu_efc
void BtlInitEffectWork(BtlEfcHost &h, int32_t n) {
    M m{h};
    h.InitReferenceWork(n, 0x200);
    PoolReset(m, h.AnmManager(), 0xf0, [&](uint64_t x) {
        if (uint8_t *p = m.Ptr(x, kAnmSize)) AnmInitialize(p);
    });
    PoolReset(m, h.ObjManager(), kObjSize, [&](uint64_t x) {
        if (uint8_t *p = m.Ptr(x, kObjSize)) ObjInitialize(p);
    });
    PoolReset(m, h.EfcManager(), kEfcSize, [&](uint64_t x) {
        if (uint8_t *p = m.Ptr(x, kEfcSize)) EfcInitialize(p);
    });
    PoolReset(m, h.ParticleManager(), kParticleSize, [&](uint64_t x) {
        if (uint8_t *p = m.Ptr(x, kParticleSize)) ParticleInitialize(p);
    });
}

// PARITY: VERIFIED BattleClass::ReleaseEffectWork @ 0x383398..0x3835a4 (the particle, effect and object pools:
// Finalize the allocated ones, then reset; the animators are left as they are); emu_efc
void BtlReleaseEffectWork(BtlEfcHost &h) {
    M m{h};
    const auto part = [&](uint64_t x) {
        if (uint8_t *p = m.Ptr(x, kParticleSize)) ParticleInitialize(p);
    };
    PoolRelease(m, h.ParticleManager(), kParticleSize, part, part);
    PoolRelease(
        m, h.EfcManager(), kEfcSize, [&](uint64_t x) { EfcFinalize(h, x); },
        [&](uint64_t x) {
            if (uint8_t *p = m.Ptr(x, kEfcSize)) EfcInitialize(p);
        });
    PoolRelease(
        m, h.ObjManager(), kObjSize,
        [&](uint64_t x) {
            if (uint8_t *p = m.Ptr(x, kObjSize)) ObjFinalize(h, p);
        },
        [&](uint64_t x) {
            if (uint8_t *p = m.Ptr(x, kObjSize)) ObjInitialize(p);
        });
}

// ===============================================================================================================
// Milestone 97: the effect pictures. MtxEfcData::Draw and its callers, the texture manager's reference work, the
// battle's two effect-image loaders and the sprite manager (emu_efc ops 60..79).

namespace {
// PARITY: GLUE-ADAPTER a 0x24-byte record read through the host (MtxEfcData::Draw's copy to MtxGraphics3D +0x5bc)
void EnvRecord(M &m, uint64_t a, uint8_t *out) {
    if (const uint8_t *p = m.h.Read(a, 0x24)) std::memcpy(out, p, 0x24);
    else std::memset(out, 0, 0x24);
}
// PARITY: GLUE-ADAPTER color4f image (4 floats)
struct C4 {
    float v[4];
};
// PARITY: GLUE-ADAPTER color4f::ToRGBA (VERIFIED Color4fToRGBA) on a C4
uint32_t Rgba(const C4 &c) {
    uint8_t b[16];
    std::memcpy(b, c.v, 16);
    return Color4fToRGBA(b);
}
}  // namespace

// PARITY: VERIFIED MtxEfcData::Draw @ 0x36c5a4..0x36ccec (the parent key-frame copy, the env colour per variant, each
// layer's matrix / blend / colour and its kind: 1 image, 3 anime, 4 sub-effect (its time and SetViewParam, then this
// draw on it), 5 rect, 7 circle); emu_efc
void EfcDataDraw(EfcHost &h, EfcGfx &g, uint64_t d, uint64_t refs, uint64_t kfps, uint64_t pos, uint64_t matrix,
                 int32_t flip, uint32_t colour, bool flag, int32_t variant) {
    M m{h};
    float px = m.F(pos), py = m.F(pos + 4);
    const float pz = m.F(pos + 8);
    C4 base;
    Color4fFromRGBA(base.v, colour);
    uint8_t par[kKfpSize] = {};  // the parent key-frame (KeyFrameParam::Initialize inlined)
    KfpInitialize(par);
    const auto pf = [&](size_t o) {
        float f;
        std::memcpy(&f, par + o, 4);
        return f;
    };
    g.PushMatrix();
    if (!flag) {
        px += static_cast<float>(Half(m.S32(d + 0xb8)));
        py += static_cast<float>(Half(m.S32(d + 0xbc)));
    }
    g.Translate(px, py, pz);
    const bool env = variant >= 0 && !flag;
    constexpr float kRad = 0.0174532924f;  // 0x3c8efa35
    for (int64_t i = 0; i < m.S32(d + 0x14); ++i) {
        const uint64_t L = m.P(d + 0x18) + static_cast<uint64_t>(i) * 16;
        if (m.U16(L)) continue;
        C4 c = base;
        const bool envi = env && m.S32(d + 0x80) > variant;
        if (envi) {
            uint8_t rec[0x24];
            EnvRecord(m, m.P(d + 0x88) + static_cast<uint64_t>(static_cast<int64_t>(variant) * 0x24), rec);
            g.SetEnvColor(rec);
        }
        const uint64_t k = kfps + static_cast<uint64_t>(i) * kKfpSize;
        const uint64_t slot = refs + static_cast<uint64_t>(i) * 0x20;
        g.PushMatrix();
        g.SetBlendMode(m.S32(k + 0x7c));
        const bool child = m.U16(L + 0xc) != 0;
        if (child && i >= 2) {
            if (!flag && par[0xb0]) g.Translate(pf(0x98), pf(0x9c), pf(0xa0));
            g.Flip(flip);
            g.Translate(pf(0xa4), pf(0xa8), pf(0xac));
            g.RotateRad(pf(0x5c) * kRad);
            g.Scale(pf(0x60), pf(0x64), pf(0x68), 1.0f);
            for (int j = 0; j < 4; ++j) c.v[j] = pf(0x6c + 4 * static_cast<size_t>(j)) * c.v[j];
        }
        if (!flag && m.U8(k + 0xb0)) g.Translate(m.F(k + 0x98), m.F(k + 0x9c), m.F(k + 0xa0));
        if ((!child || i == 0) && !g_efcdraw_canary) g.Flip(flip);
        if (matrix)
            g.SetTransposeMatrix(m.F(k + 0xa4), m.F(k + 0xa8), m.F(k + 0xac), matrix);
        else
            g.Translate(m.F(k + 0xa4), m.F(k + 0xa8), m.F(k + 0xac));
        g.RotateRad(m.F(k + 0x5c) * kRad);
        g.Scale(m.F(k + 0x60), m.F(k + 0x64), m.F(k + 0x68), 1.0f);
        for (int j = 0; j < 4; ++j) c.v[j] = m.F(k + 0x6c + 4 * static_cast<uint64_t>(j)) * c.v[j];
        const bool shown = m.S32(k) == 1;
        switch (m.S16(L + 2)) {
            case 1: {  // an image
                const uint64_t tex = m.P(slot);
                if (!shown || !tex || !(c.v[3] > 0.0f)) break;
                const float w = m.F(k + 0xc), hh = m.F(k + 0x10);
                g.DrawImageEx(tex, w * -0.5f, hh * -0.5f, w, hh, m.F(k + 4), m.F(k + 8), w, hh, m.S32(k + 0x14),
                              Rgba(c), 9);
                break;
            }
            case 4: {  // a sub-effect: its time from the key, its view parameters, then drawn here
                if (flag || !shown) break;
                const uint64_t s = m.P(slot + 0x10);
                if (!s || !(c.v[3] > 0.0f)) break;
                float t = static_cast<float>(m.S32(k + 8));
                if (!m.U16(k + 4)) t = std::fma(m.F(k + 0x90) - m.F(k + 0x94), m.F(k + 0xc), t);
                m.W32(s + 0x20, 0);
                m.WF(s + 0x34, t);
                m.W32(s + 0x24, 0);
                m.W32(s + 0x28, 0);
                m.WS32(s + 0x2c, m.S16(k + 6));
                m.W32(s + 0x30, Rgba(c));
                if (!m.P(s + 0x48)) break;
                EfcDataSetViewParam(h, s + 0x40, m.P(s + 0x108), FToI(m.F(s + 0x34)), s, m.P(s + 0x128),
                                    m.U8(s + 0x1b) != 0);
                if (m.U8(s + 0x1a)) m.WF(s + 0x34, m.F(s + 0x38) + m.F(s + 0x34));
                if (!m.P(s + 0x48)) break;
                EfcDataDraw(h, g, s + 0x40, m.P(s + 0x100), m.P(s + 0x108), s + 0x20, 0, m.S32(s + 0x2c),
                            m.U32(s + 0x30), m.U8(s + 0x1b) != 0, m.S32(s + 0x118));
                break;
            }
            case 3: {  // an anime
                const uint64_t a = m.P(slot + 8);
                if (!shown || !a || !(c.v[3] > 0.0f)) break;
                float t = static_cast<float>(m.S16(k + 8));
                if (!m.U16(k + 4)) t = std::fma(m.F(k + 0x90) - m.F(k + 0x94), m.F(k + 0xc), t);
                const int32_t id = m.S16(k + 6);
                m.WF(a + 0x88, t);
                m.W64(a + 0x48, 0);
                m.W32(a + 0x50, 0);
                m.WS32(a + 0x84, id);
                m.WS32(a + 0x60, m.S16(k + 0xa));
                m.W32(a + 0x64, Rgba(c));
                if (const uint8_t *p = m.Ptr(a, kAnmSize)) AnmDraw(h, g, p);
                break;
            }
            case 5: {  // a rectangle (+4: filled)
                if (!shown || !(c.v[3] > 0.0f)) break;
                g.SetColor(Rgba(c));
                const float w = m.F(k + 8), hh = m.F(k + 0xc);
                if (m.S32(k + 4))
                    g.FillRect(FToI(w * -0.5f), FToI(hh * -0.5f), FToI(w), FToI(hh));
                else
                    g.DrawRect(FToI(w * -0.5f), FToI(hh * -0.5f), FToI(w), FToI(hh));
                break;
            }
            case 7: {  // a circle (+4: filled, its centre / edge alphas +0x10 / +0x14)
                if (!shown || !(c.v[3] > 0.0f)) break;
                if (m.S32(k + 4)) {
                    C4 c1 = c, c2 = c;
                    c1.v[3] = m.F(k + 0x10) * c.v[3];
                    c2.v[3] = m.F(k + 0x14) * c.v[3];
                    const uint32_t r1 = Rgba(c1), r2 = Rgba(c2);
                    g.FillCircle(0, 0, m.F(k + 8), r1, r2, m.S32(k + 0xc));
                } else {
                    g.SetColor(Rgba(c));
                    g.DrawCircle(0, 0, m.F(k + 8), m.S32(k + 0xc));
                }
                break;
            }
            default: break;  // 2, 6 and others: nothing drawn
        }
        g.PopMatrix();
        if (!child) {
            if (const uint8_t *p = h.Read(k, kKfpSize)) std::memcpy(par, p, kKfpSize);
            else std::memset(par, 0, kKfpSize);
        }
        if (env && m.S32(d + 0x80) > variant) g.ResetEnvColorMode();
    }
    g.SetBlendMode(1);
    g.PopMatrix();
}

// PARITY: VERIFIED MtxEfcCtrl::Draw @ 0x36cd44..0x36cd90; emu_efc
void EfcDraw(EfcHost &h, EfcGfx &g, uint64_t e, uint64_t matrix) {
    M m{h};
    if (!m.P(e + 0x48)) return;
    EfcDataDraw(h, g, e + 0x40, m.P(e + 0x100), m.P(e + 0x108), e + 0x20, matrix, m.S32(e + 0x2c), m.U32(e + 0x30),
                m.U8(e + 0x1b) != 0, m.S32(e + 0x118));
}

// PARITY: VERIFIED MtxEfcManager::Draw @ 0x36d930..0x36d9b4 (the listed effects with +0x19 and data); emu_efc
void EfcManagerDraw(EfcHost &h, EfcGfx &g, uint64_t mgr, uint64_t matrix) {
    M m{h};
    for (uint64_t e = m.P(mgr); e; e = m.P(e + 8)) {
        if (!m.U8(e + 0x19) || !m.P(e + 0x48)) continue;
        EfcDataDraw(h, g, e + 0x40, m.P(e + 0x100), m.P(e + 0x108), e + 0x20, matrix, m.S32(e + 0x2c),
                    m.U32(e + 0x30), m.U8(e + 0x1b) != 0, m.S32(e + 0x118));
    }
}

// PARITY: VERIFIED MtxTextureManager::Get @ 0x37f1e0..0x37f20c (0 <= i < +8: the record, its +0x70 = the manager); emu_efc
uint64_t TexMgrGet(Host &h, uint64_t tm, int32_t i) {
    M m{h};
    if (i < 0 || m.S32(tm + 8) <= i) return 0;
    const uint64_t t = m.P(tm) + static_cast<uint64_t>(static_cast<uint32_t>(i)) * kTexSize;
    m.W64(t + 0x70, tm);
    return t;
}

// PARITY: VERIFIED MtxTextureManager::AllocReferenceWork @ 0x37f29c..0x37f2fc (the first free record of the range:
// +0x5c id, +0x60 = 1); emu_efc
uint64_t TexMgrAllocRef(Host &h, uint64_t tm, int32_t id) {
    M m{h};
    const int32_t lo = m.S32(tm + 0xc), hi = m.S32(tm + 0x10);
    if (lo > hi) return 0;
    uint64_t t = m.P(tm) + static_cast<uint64_t>(static_cast<int64_t>(lo)) * kTexSize;
    for (uint32_t n = static_cast<uint32_t>(SubS(hi, lo)) + 1u;; t += kTexSize) {
        if (m.S32(t + 0x60) <= 0) {
            m.W64(t + 0x70, tm);
            m.WS32(t + 0x5c, id);
            m.WS32(t + 0x60, 1);
            return t;
        }
        if (--n == 0) return 0;
    }
}

// PARITY: VERIFIED MtxTextureManager::GetReferenceWork @ 0x37f340..0x37f3a8 (the range's record with the id and a
// count >= 1: count + 1); emu_efc
uint64_t TexMgrGetRef(Host &h, uint64_t tm, int32_t id) {
    M m{h};
    const int32_t lo = m.S32(tm + 0xc), hi = m.S32(tm + 0x10);
    if (lo > hi) return 0;
    uint64_t t = m.P(tm) + static_cast<uint64_t>(static_cast<int64_t>(lo)) * kTexSize;
    for (uint32_t n = static_cast<uint32_t>(SubS(hi, lo)) + 1u;; t += kTexSize) {
        if (m.S32(t + 0x5c) == id && m.S32(t + 0x60) >= 1) {
            m.W64(t + 0x70, tm);
            m.WS32(t + 0x60, AddS(m.S32(t + 0x60), 1));
            return t;
        }
        if (--n == 0) return 0;
    }
}

// PARITY: VERIFIED MtxTexture::InitReferenceWork @ 0x37e070..0x37e078; emu_efc
void TexInitRef(Host &h, uint64_t tex) {
    M m{h};
    m.W32(tex + 0x5c, 0);
    m.W32(tex + 0x60, 0);
}

// PARITY: VERIFIED MtxTextureManager::FreeReferenceWork @ 0x37f2fc..0x37f340 (count - 1; at 0 Release and reset); emu_efc
void TexMgrFreeRef(EfcDrawHost &h, uint64_t, uint64_t tex) {
    M m{h};
    const int32_t n = SubS(m.S32(tex + 0x60), 1);
    m.WS32(tex + 0x60, n);
    if (n > 0) return;
    h.TexRelease(tex);
    TexInitRef(h, tex);
}

// PARITY: VERIFIED MtxTextureManager::InitReferenceWork(int, int) @ 0x37f20c..0x37f29c (+0xc = MATH_MAX(0, n),
// +0x10 = MATH_MIN(count - 1, m), each record in the range released and reset); emu_efc
void TexMgrInitRef(EfcDrawHost &h, uint64_t tm, int32_t n, int32_t mm) {
    M m{h};
    const int32_t lo = n > 0 ? n : 0;
    m.WS32(tm + 0xc, lo);
    const int32_t c1 = SubS(m.S32(tm + 8), 1);
    m.WS32(tm + 0x10, c1 < mm ? c1 : mm);
    if (lo > m.S32(tm + 0x10)) return;
    for (int64_t i = lo;; ++i) {
        const uint64_t t = m.P(tm) + static_cast<uint64_t>(i) * kTexSize;
        h.TexRelease(t);
        TexInitRef(h, t);
        if (i >= m.S32(tm + 0x10)) return;
    }
}

namespace {
// PARITY: VERIFIED MtxSpriteManager's node pop / append @ 0x37b708..0x37b788 (shared by SetTexture / SetAnime / SetObj /
// SetEffect and the Set*Manager loops @ 0x37b8ec..0x37b938): the free list's head to the list's tail; emu_efc
uint64_t SprPop(M &m, uint64_t s, int32_t type, uint64_t p, int32_t prio) {
    const uint64_t node = m.P(s + 0x10);
    if (!node) return 0;
    const uint64_t nx = m.P(node + 8);
    m.W64(node + 8, 0);
    const uint64_t head = m.P(s);
    m.W64(s + 0x10, nx);
    uint64_t prev = 0;
    if (!head) {
        m.W64(s, node);
    } else {
        prev = m.P(s + 8);
        m.W64(prev + 8, node);
    }
    m.W64(s + 8, node);
    m.W64(node + 0x10, prev);
    m.W8(node, 1);
    m.W16(node + 0x18, 0x101);
    m.WS32(node + 0x1c, type);
    m.W64(node + 0x20, p);
    m.WS32(node + 0x58, prio);
    return node;
}
}  // namespace

// PARITY: VERIFIED MtxSpriteManager::Reset @ 0x37b60c..0x37b658 (the list emptied; node i's next = node i - 1, the
// free list from the last node); emu_efc
void SprReset(Host &h, uint64_t s) {
    M m{h};
    const int32_t n = m.S32(s + 0x18);
    m.W64(s + 8, 0);
    m.W64(s + 0x10, 0);
    m.W64(s, 0);
    if (n < 1) return;
    const uint64_t arr = m.P(s + 0x20);
    uint64_t prev = 0;
    for (int64_t i = 0; i < n; ++i) {
        const uint64_t node = arr + static_cast<uint64_t>(i) * kSprNodeSize;
        m.W64(node + 8, prev);
        m.W64(node + 0x10, 0);
        prev = node;
    }
    m.W64(s + 0x10, prev);
}

// PARITY: VERIFIED MtxSpriteManager::Sort @ 0x37b658..0x37b704 (a node with a larger priority than its next is moved
// forward until it stops, then the walk restarts from the head); emu_efc
void SprSort(Host &h, uint64_t s) {
    M m{h};
    uint64_t head = m.P(s);
    if (!head) return;
    uint64_t tail = m.P(s + 8);
    uint64_t x = head;
    while (x) {
        uint64_t nx = m.P(x + 8);
        if (!nx) return;
        const int32_t pri = m.S32(x + 0x58);
        if (pri <= m.S32(nx + 0x58)) {
            x = nx;
            continue;
        }
        for (;;) {  // swap x with its next (nx) while x's priority is larger
            const uint64_t pv = m.P(x + 0x10), nn = m.P(nx + 8);
            if (x == head) {
                head = nx;
                m.W64(s, nx);
            }
            if (pv) m.W64(pv + 8, nx);
            if (nn) m.W64(nn + 0x10, x);
            m.W64(x + 8, nn);
            m.W64(x + 0x10, nx);
            m.W64(nx + 8, x);
            m.W64(nx + 0x10, pv);
            if (tail == nx) {
                tail = x;
                m.W64(s + 8, x);
            }
            nx = m.P(x + 8);
            if (!nx || pri <= m.S32(nx + 0x58)) break;
        }
        x = head;
    }
}

// PARITY: VERIFIED MtxSpriteManager::SetTexture @ 0x37b704..0x37b78c; emu_efc
bool SprSetTexture(Host &h, uint64_t s, uint64_t tex, const float *f, int32_t prio, int32_t a, int32_t b, int32_t c) {
    M m{h};
    if (!tex) return false;
    const uint64_t n = SprPop(m, s, 1, tex, prio);
    if (!n) return false;
    static constexpr uint8_t kOff[8] = {0x28, 0x2c, 0x34, 0x38, 0x3c, 0x40, 0x44, 0x48};
    for (int i = 0; i < 8; ++i) m.WF(n + kOff[i], f[i]);
    m.WS32(n + 0x4c, a);
    m.WS32(n + 0x50, b);
    m.WS32(n + 0x54, c);
    return true;
}

// PARITY: VERIFIED MtxSpriteManager::SetAnime @ 0x37b78c / SetObj @ 0x37b7f4 / SetEffect @ 0x37b85c (type 2 / 3 / 4); emu_efc
bool SprSetNode(Host &h, uint64_t s, int32_t type, uint64_t p, int32_t prio) {
    M m{h};
    if (!p) return false;
    return SprPop(m, s, type, p, prio) != 0;
}

// PARITY: VERIFIED MtxSpriteManager::SetAnimeManager @ 0x37b8c4 / SetObjctManager @ 0x37b940 / SetEffectManager
// @ 0x37b9bc (each linked element with +0x19; priority +0x98 / +0x160 / +0x11c; a full pool skips the rest); emu_efc
void SprSetManager(Host &h, uint64_t s, int32_t type, uint64_t mgr) {
    M m{h};
    const uint64_t po = type == 2 ? 0x98 : type == 3 ? 0x160 : 0x11c;
    for (uint64_t x = m.P(mgr); x; x = m.P(x + 8)) {
        if (!m.U8(x + 0x19)) continue;
        if (!m.P(s + 0x10)) continue;
        SprPop(m, s, type, x, m.S32(x + po));
    }
}

// PARITY: VERIFIED MtxSpriteManager::Draw @ 0x37ba38..0x37baf0 (per node by type: DrawImageEx, MtxAnmCtrl::Draw,
// MtxObjCtrl::Draw, MtxEfcCtrl::Draw(g, NULL)); emu_efc
void SprDraw(Host &h, SprSink &sink, uint64_t s) {
    M m{h};
    for (uint64_t n = m.P(s); n; n = m.P(n + 8)) {
        switch (m.S32(n + 0x1c)) {
            case 1: {
                const float f[8] = {m.F(n + 0x28), m.F(n + 0x2c), m.F(n + 0x34), m.F(n + 0x38),
                                    m.F(n + 0x3c), m.F(n + 0x40), m.F(n + 0x44), m.F(n + 0x48)};
                sink.Image(m.P(n + 0x20), f, m.S32(n + 0x4c), m.U32(n + 0x50), m.S32(n + 0x54));
                break;
            }
            case 2: sink.Anime(m.P(n + 0x20)); break;
            case 3: sink.Obj(m.P(n + 0x20)); break;
            case 4: sink.Effect(m.P(n + 0x20)); break;
            default: break;
        }
    }
}

// PARITY: VERIFIED MtxSpriteManager::Draw's per-type calls @ 0x37ba60..0x37badc; emu_efc
void SprDefaultSink::Image(uint64_t tex, const float *f, int32_t flip, uint32_t colour, int32_t mode) {
    g.DrawImageEx(tex, f[0], f[1], f[2], f[3], f[4], f[5], f[6], f[7], flip, colour, mode);
}
// PARITY: VERIFIED MtxSpriteManager::Draw's MtxAnmCtrl::Draw call @ 0x37bac0; emu_efc
void SprDefaultSink::Anime(uint64_t a) {
    if (uint8_t *p = h.Write(a, kAnmSize)) AnmDraw(h, g, p);
}
// PARITY: VERIFIED MtxSpriteManager::Draw's MtxObjCtrl::Draw call @ 0x37bad0; emu_efc
void SprDefaultSink::Obj(uint64_t o) {
    if (uint8_t *p = h.Write(o, kObjSize)) ObjDraw(h, g, p);
}
// PARITY: VERIFIED MtxSpriteManager::Draw's MtxEfcCtrl::Draw(g, NULL) call @ 0x37ba60; emu_efc
void SprDefaultSink::Effect(uint64_t e) { EfcDraw(h, g, e, 0); }

namespace {
// PARITY: VERIFIED the shared tail of ReadPackBufferImage @ 0x399000..0x399098 / ReadWeaponImage @ 0x399420..0x3994ac
// (the reference's slot, GetTexture, the image loaded while the slot's count <= 1; -1 without a reference: the
// original then reads record -1's count and loads into slot -1); emu_efc
int32_t LoadEfcImage(BtlEfcHost &h, int32_t id, int32_t a, int32_t b, int32_t c, bool weapon) {
    M m{h};
    const uint64_t tm = h.TextureManager();
    uint64_t ref = TexMgrGetRef(h, tm, id);
    if (!ref) ref = TexMgrAllocRef(h, h.TextureManager(), id);
    const int32_t slot = ref ? m.S32(ref + 0x58) : -1;
    if (!weapon) h.GetTexture(slot);
    const uint64_t t = m.P(h.TextureManager()) + static_cast<uint64_t>(static_cast<int64_t>(slot) * 0x78);
    if (m.S32(t + 0x60) <= 1) {
        char name[0x40];
        std::snprintf(name, sizeof name, "efcimg%d_%d_%d.dat", a, b, c);
        h.ReadResourceImage(name, slot);
    }
    return slot;
}
}  // namespace

// PARITY: VERIFIED BattleClass::ReadPackBufferImage @ 0x398fa0..0x3990a0 (id ((a + 1) << 24) | c << 16 | b,
// "efcimg%d_%d_%d.dat" (a, b, c)); emu_efc
int32_t BtlReadPackBufferImage(BtlEfcHost &h, int32_t a, int32_t b, int32_t c) {
    const uint32_t id = ((0x1000000u + (static_cast<uint32_t>(a) << 24)) | static_cast<uint32_t>(b)) |
                        static_cast<uint32_t>(c) << 16;
    return LoadEfcImage(h, static_cast<int32_t>(id), a, b, c, false);
}

// PARITY: VERIFIED BattleClass::ReadWeaponImage @ 0x3993d0..0x3994b4 (id a | b << 16 | 0x1000000, "efcimg0_%d_%d.dat";
// no GetTexture call); emu_efc
int32_t BtlReadWeaponImage(BtlEfcHost &h, int32_t a, int32_t b) {
    const uint32_t id = (static_cast<uint32_t>(a) | static_cast<uint32_t>(b) << 16) | 0x1000000u;
    return LoadEfcImage(h, static_cast<int32_t>(id), 0, a, b, true);
}

}  // namespace ffd::mtx
