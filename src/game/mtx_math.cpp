// mtx_math.cpp -- see mtx_math.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: VERIFIED (emu_lib)
#include "game/mtx_math.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "game/mtx_efc.h"

namespace ffd::mtx {

bool g_math_canary = false;

namespace {
constexpr float kToDeg = 57.2957802f, kToRad = 0.0174532924f;  // 0x42652ee1, 0x3c8efa35

// PARITY: VERIFIED fmadd (Milestone 114, emu_lib: every function of this file)
float Fma(float a, float b, float c) { return std::fmaf(a, b, c); }
// PARITY: VERIFIED the length of a vector as every function here takes it (emu_lib)
float Len(const float v[3]) { return std::sqrt(Fma(v[2], v[2], Fma(v[0], v[0], v[1] * v[1]))); }
// PARITY: VERIFIED 1 / length, 0 for a zero vector (emu_lib)
float Inv(float len) { return len > 0.f ? 1.f / len : 0.f; }
}  // namespace

// PARITY: VERIFIED matrix44::Identity @ 0x36407c..0x3640a0 (emu_lib)
M44 Identity() { return {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f}; }

// PARITY: VERIFIED matrix44::Transpose @ 0x3640a0..0x3640ec (emu_lib)
void Transpose(float m[16]) {
    for (int r = 0; r < 4; ++r)
        for (int c = r + 1; c < 4; ++c) std::swap(m[r * 4 + c], m[c * 4 + r]);
}

// PARITY: VERIFIED matrix44::Invert @ 0x3640ec..0x3643fc (emu_lib)
void Invert(float m[16]) {
    float a[16];
    std::copy(m, m + 16, a);
    M44 inv = Identity();
    for (int c = 0; c < 4; ++c) {
        int p = c;
        for (int k = c + 1; k < 4; ++k)
            if (std::fabs(a[c * 4 + k]) > std::fabs(a[c * 4 + p])) p = k;
        if (a[p * 4 + c] == 0.f) {
            const M44 id = Identity();
            std::copy(id.begin(), id.end(), m);
            return;
        }
        for (int r = 0; r < 4; ++r) {
            std::swap(a[r * 4 + p], a[r * 4 + c]);
            std::swap(inv[static_cast<size_t>(r * 4 + p)], inv[static_cast<size_t>(r * 4 + c)]);
        }
        const float d = a[c * 4 + c];
        for (int r = 0; r < 4; ++r) {
            a[r * 4 + c] /= d;
            inv[static_cast<size_t>(r * 4 + c)] /= d;
        }
        for (int i = 0; i < 4; ++i) {
            if (i == c) continue;
            const float k = a[c * 4 + i];
            for (int r = 0; r < 4; ++r) {
                a[r * 4 + i] = Fma(-a[r * 4 + c], k, a[r * 4 + i]);
                float &q = inv[static_cast<size_t>(r * 4 + i)];
                q = Fma(-inv[static_cast<size_t>(r * 4 + c)], k, q);
            }
        }
    }
    std::copy(inv.begin(), inv.end(), m);
}

// PARITY: VERIFIED matrix44::Mul(matrix44&) @ 0x364628..0x364708 (emu_lib)
void Mul(float m[16], const float by[16]) {
    float out[16];
    for (int c = 0; c < 4; ++c)
        for (int r = 0; r < 4; ++r) {
            float s = 0.f;
            for (int k = 0; k < 4; ++k) s = Fma(m[k * 4 + r], by[c * 4 + k], s);
            out[c * 4 + r] = s;
        }
    std::copy(out, out + 16, m);
}

// PARITY: VERIFIED matrix44::Scale @ 0x36473c..0x36475c (emu_lib)
M44 Scale(float x, float y, float z, float w) {
    M44 m{};
    m[0] = x, m[5] = y, m[10] = z, m[15] = w;
    return m;
}

// PARITY: VERIFIED matrix44::RotateRad @ 0x36475c..0x364950 (emu_lib): about the axis, by the sine table
M44 RotateRad(const float axis[3], float rad) {
    const float k = Inv(Len(axis)), deg = rad * kToDeg, s = SinToDeg(deg), c = SinToDeg(90.f - deg), t = 1.f - c;
    const float x = axis[0] * k, y = axis[1] * k, z = axis[2] * k;
    const float xt = x * t, yt = y * t, xs = x * s, ys = y * s, zs = z * s;
    M44 m{};
    m[0] = Fma(t, x * x, c), m[1] = Fma(xt, y, zs), m[2] = Fma(xt, z, -ys);
    m[4] = Fma(xt, y, -zs), m[5] = Fma(t, y * y, c), m[6] = Fma(yt, z, xs);
    m[8] = Fma(xt, z, ys), m[9] = Fma(yt, z, -xs), m[10] = Fma(t, z * z, c);
    m[15] = 1.f;
    return m;
}

// PARITY: VERIFIED matrix44::ViewPort @ 0x3651d4..0x36521c (emu_lib)
M44 ViewPort(float x, float y, float w, float h) {
    M44 m = Identity();
    m[0] = w * 0.5f, m[5] = h * -0.5f;
    m[12] = w * 0.5f + x, m[13] = h * 0.5f + y;
    return m;
}

// PARITY: VERIFIED matrix44::Perspective @ 0x36530c..0x3654bc (emu_lib)
M44 Perspective(float fovy_deg, float aspect, float n, float f) {
    const float deg = fovy_deg * 0.5f * kToRad * kToDeg, e = SinToDeg(90.f - deg) / SinToDeg(deg);
    M44 m{};
    m[0] = e / aspect, m[5] = e, m[10] = -(n + f) / (f - n), m[11] = -1.f;
    m[14] = f * -2.f * n / (f - n);
    return m;
}

// PARITY: VERIFIED matrix44::LookAt @ 0x3654bc..0x365720 (emu_lib; 0x365724 / 0x365790 only pass their arguments on)
M44 LookAt(const float eye[3], const float target[3], const float up[3]) {
    const float d[3] = {eye[0] - target[0], eye[1] - target[1], eye[2] - target[2]};
    const float k = Inv(Len(d)), z[3] = {d[0] * k, d[1] * k, d[2] * k};
    float x[3] = {Fma(up[1], z[2], z[1] * -up[2]), Fma(up[2], z[0], z[2] * -up[0]), Fma(up[0], z[1], z[0] * -up[1])};
    const float kx = Inv(Len(x));
    for (float &v : x) v *= kx;
    float y[3] = {Fma(z[1], x[2], x[1] * -z[2]), Fma(z[2], x[0], x[2] * -z[0]), Fma(z[0], x[1], x[0] * -z[1])};
    const float ky = Inv(Len(y));
    for (float &v : y) v *= ky;
    const float ey = g_math_canary ? 0.f : eye[1];
    M44 m{};
    const float *axis[3] = {x, y, z};
    for (size_t r = 0; r < 3; ++r) {
        for (size_t c = 0; c < 3; ++c) m[c * 4 + r] = axis[r][c] + 0.f;  // (+ 0: the product with the translation)
        m[12 + r] = Fma(-axis[r][2], eye[2], Fma(-axis[r][1], ey, Fma(-axis[r][0], eye[0], 0.f))) + 0.f;
    }
    m[15] = 1.f;
    return m;
}

// PARITY: VERIFIED CalcFlipMatrix(int) @ 0x36845c..0x3684e4 (emu_lib): 1 / 2 / 3 the mirrors, 4..7 the quarter turns
M44 FlipMatrix(int32_t flip) {
    constexpr float k[8][4] = {{1.f, 0.f, 0.f, 1.f}, {-1.f, 0.f, 0.f, 1.f}, {1.f, 0.f, 0.f, -1.f}, {-1.f, 0.f, 0.f, -1.f},
                               {0.f, -1.f, 1.f, 0.f}, {0.f, 1.f, 1.f, 0.f}, {0.f, -1.f, -1.f, 0.f}, {0.f, 1.f, -1.f, 0.f}};
    const float *q = k[flip >= 1 && flip <= 7 ? flip : 0];
    M44 m = Identity();
    m[0] = q[0], m[1] = q[1], m[4] = q[2], m[5] = q[3];
    return m;
}

// PARITY: VERIFIED vector4::Mul(matrix44&) @ 0x36400c..0x364060 (emu_lib)
void MulVec4(float v[4], const float m[16]) {
    float out[4];
    for (int r = 0; r < 4; ++r) out[r] = Fma(m[12 + r], v[3], Fma(m[8 + r], v[2], Fma(m[r], v[0], m[4 + r] * v[1])));
    std::copy(out, out + 4, v);
}

// PARITY: VERIFIED camera3D::BuildUpVector @ 0x365d14..0x365f80 (emu_lib): right = direction x world up (z when it looks along
// y), up = right x direction
void BuildUpVector(float cam[9], float angle) {
    const float v[3] = {cam[3] - cam[0], cam[4] - cam[1], cam[5] - cam[2]};
    const float k = Inv(Len(v)), d[3] = {v[0] * k, v[1] * k, v[2] * k};
    const bool along_y = std::fabs(std::fabs(d[0]) - 0.f) + std::fabs(std::fabs(d[1]) - 1.f) + std::fabs(std::fabs(d[2]) - 0.f) < 0.001f;
    const float uy = along_y ? 0.f : 1.f, uz = along_y ? 1.f : 0.f;
    const float a = uz * -d[0], b = uy * -d[2], c = d[1] * -0.f;
    const float rx = Fma(-d[1], uz, -b), ry = Fma(-d[2], 0.f, -a), rz = Fma(-d[0], uy, -c);
    const float kr = Inv(std::sqrt(Fma(rz, rz, Fma(rx, rx, ry * ry))));
    const float r[3] = {kr * rx, kr * ry, kr * rz};
    float up[3] = {Fma(d[1], r[2], r[1] * -d[2]), Fma(d[2], r[0], r[2] * -d[0]), Fma(d[0], r[1], r[0] * -d[1])};
    const float ku = Inv(Len(up));
    for (int i = 0; i < 3; ++i) cam[6 + i] = up[i] * ku;
    if (angle == 0.f) return;
    const M44 m = RotateRad(d, angle * kToRad);
    const float u[3] = {cam[6], cam[7], cam[8]};
    for (size_t i = 0; i < 3; ++i) cam[6 + i] = m[12 + i] + Fma(u[2], m[8 + i], Fma(u[0], m[i], u[1] * m[4 + i]));
}

// PARITY: VERIFIED MtxGraphics3D::CalcTransposeMatrix @ 0x3714bc..0x371518 (emu_lib)
M44 GfxMatrices::CalcTransposeMatrix() const {
    M44 t = m[static_cast<size_t>(mode)];
    Transpose(t.data());
    t[3] = t[7] = t[11] = t[12] = t[13] = t[14] = 0.f;
    t[15] = 1.f;
    return t;
}

// PARITY: VERIFIED MtxGraphics3D::UnProjectRatio @ 0x37452c..0x3745a8 (emu_lib)
void GfxMatrices::UnProjectRatio(const float p[3], float out[4]) const {
    out[0] = p[0], out[1] = p[1], out[2] = p[2], out[3] = 1.f;
    MulVec4(out, m[0].data());
    MulVec4(out, m[1].data());
}

// PARITY: VERIFIED MtxGraphics3D::UnProjectRatio1 @ 0x3745a8..0x374630 (emu_lib)
void GfxMatrices::UnProjectRatio1(const float p[3], float out[4]) const {
    UnProjectRatio(p, out);
    for (int i = 0; i < 3; ++i) out[i] /= out[3];
}

// PARITY: VERIFIED MtxGraphics3D::UnProject @ 0x374480..0x37452c (emu_lib): about the whole-number middle of the destination
void GfxMatrices::UnProject(const float p[3], float out[3]) const {
    float v[4];
    UnProjectRatio1(p, v);
    for (size_t i = 0; i < 2; ++i) {
        const float half = std::trunc(size[i] * 0.5f);
        out[i] = Fma(half, v[i], half);
    }
    out[2] = v[2];
}

// PARITY: VERIFIED MtxGraphics3D::Project @ 0x374630..0x3746cc (emu_lib)
void Project(const float p[2], const float ratio[4], const float viewport[16], const float proj[16], const float model[16], float out[4]) {
    float v[4] = {p[0], p[1], 0.f, 1.f};
    MulVec4(v, viewport);
    v[0] *= ratio[3], v[1] *= ratio[3];
    v[2] = ratio[2], v[3] = ratio[3];
    MulVec4(v, proj);
    MulVec4(v, model);
    std::copy(v, v + 4, out);
}

}  // namespace ffd::mtx
