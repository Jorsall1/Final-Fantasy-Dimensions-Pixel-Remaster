// field_view3d.cpp -- see field_view3d.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: GLUE-ADAPTER the verified Set3DMode / Set3DFog (game/field_mapdraw.cpp, game/field_fx.cpp) -> the port's
// camera; the view mode / oblique / zoom words are the verified game/field_scroll.cpp state (Milestone 100)

#include "game/field_view3d.h"

#include "game/field_fx.h"
#include "game/mtx_math.h"

#include <algorithm>
#include <cmath>

namespace ffd::game {

namespace {
constexpr int kFieldH = 384;  // FieldClass+0x10 (SceneDraw: 0x6f458[1])
constexpr float kPi = 3.14159265f;
// The verified fieldfx::Set3DFog's outputs (game/field_fx.cpp, Milestone 103).
// PARITY: GLUE-ADAPTER the VERIFIED Set3DFog's values for the renderer
struct FogOut final : fieldfx::FogGfx {
    float start = 0.f, end = 0.f, a = 0.f;
    void SetFogEnable(bool) override {}
    void SetFogLinear(float s, float e) override { start = s, end = e; }
    void SetFogColor(float, float, float, float alpha) override { a = alpha; }
};
}  // namespace

// PARITY: GLUE-ADAPTER the verified FieldClass::Set3DFog @ 0x3bede4 (game/field_fx.cpp) on the 3D view: start
// F+0xf8ac (the eye's distance, which Set3DMode writes before every Set3DFog), the 384-row field, the oblique tween's
// value; its fog end and colour alpha.
FieldView3D::FogState FieldView3D::VerifiedFog(int32_t oblique) const {
    FogOut o;
    const float start = EyeDistance();
    if (k_.raw.size() < 0xa8) return {start, start, 1.f};
    fieldfx::Fog f;
    f.color = static_cast<int32_t>(fog_word());
    fieldfx::Set3DFog(o, f, k_.raw.data(), start, static_cast<float>(kFieldH), oblique);
    return {o.start, o.end, o.a};
}

namespace {
// What Set3DMode computes, on the VERIFIED matrices (game/mtx_math.h): the eye / target / up, and the ground point it puts the
// far plane at.
// PARITY: GLUE-ADAPTER
struct ModeOut final : CameraNull {
    mtx::GfxMatrices g;
    float cam[9] = {}, extra = 0.f;   // extra: world units a taller view than 384 adds to the far point
    float depth = 1024.f, up = 0.f;   // of the far point, along and across the view axis
    void SetMatrixMode(int32_t m) override { g.mode = m; }
    void LoadIdentity() override { g.m[static_cast<size_t>(g.mode)] = mtx::Identity(); }
    void Perspective(float fovy, float aspect, float n, float f) override { mtx::Mul(g.cur(), mtx::Perspective(fovy, aspect, n, f).data()); }
    void BuildUpVector(float c[9], float angle) override { mtx::BuildUpVector(c, angle); }
    void LookAt(const float c[9]) override {
        std::copy(c, c + 9, cam);
        mtx::Mul(g.cur(), mtx::LookAt(c, c + 3, c + 6).data());
    }
    void UnProjectRatio1(const float p[3], float out[4]) override {
        const float q[3] = {p[0], p[1] - extra, p[2]};
        g.UnProjectRatio1(q, out);
        depth = out[3];
        up = out[1] * depth / g.m[1][5];
    }
    void CalcTransposeMatrix(float out[16]) override {
        const mtx::M44 t = g.CalcTransposeMatrix();
        std::copy(t.begin(), t.end(), out);
    }
    void MulFlip(float m[16], int32_t flip) override { mtx::Mul(m, mtx::FlipMatrix(flip).data()); }
};
}  // namespace

// PARITY: GLUE-ADAPTER the verified Set3DMode @ 0x3b5774; ENHANCEMENT: the blend between two ticks, and a view taller
// than the original's 384 rows sees further (the far point moves with the view's height) under a wider field of view
void FieldView3D::Update(int vw, int vh, float alpha, int z0, int z1) {
    const float t = std::clamp(alpha, 0.f, 1.f);
    ModeOut o[2];
    fielddraw::Camera c[2];
    for (int i = 0; i < 2; ++i) {
        c[i].mode3d = 1;
        c[i].oblique = i ? fieldscr::NextTweenValue(v_->obl) : v_->obl[fieldscr::kCur];
        c[i].zoom = std::max(1, i ? fieldscr::NextTweenValue(v_->zoom) : v_->zoom[fieldscr::kCur]);
        c[i].look_z = i ? z1 : z0;
        o[i].extra = static_cast<float>(std::max(0, vh - kFieldH)) * 0.5f * c[i].scale3d * 4096.f / static_cast<float>(c[i].zoom);
        fielddraw::Set3DMode(o[i], c[i]);
    }
    const auto mix = [t](float a, float b) { return a + (b - a) * t; };
    scale_ = mix(c[0].scale[0], c[1].scale[0]);
    float eye[3], target[3], up[3];  // (up: BuildUpVector's, half turned: north)
    for (int i = 0; i < 3; ++i) {
        eye[i] = mix(o[0].cam[i], o[1].cam[i]);
        target[i] = mix(o[0].cam[3 + i], o[1].cam[3 + i]);
        up[i] = mix(o[0].cam[6 + i], o[1].cam[6 + i]);
    }
    const float h = static_cast<float>(std::max(1, vh)), depth = mix(o[0].depth, o[1].depth);
    const float fovy = 2.f * std::atan(h * 0.5f / EyeDistance()) * 180.f / kPi;
    far_row_ = mix(o[0].up, o[1].up) / depth * EyeDistance();
    cam_ = render::MakeCamera(static_cast<float>(vw), h, fovy, 1.f, depth, eye, target, up);
    // DrawMapField: Scale(the map's scale), then the verified SetFieldInvertMatrix on the matrices the view is drawn with.
    struct Inverse final : CameraNull {
        mtx::GfxMatrices &g;
        explicit Inverse(mtx::GfxMatrices &x) : g(x) {}
        void ViewPort(float w, float hh, float out[16]) override { Put(mtx::ViewPort(0.f, 0.f, w, hh), out); }
        void GetMatrix(int32_t i, float out[16]) override { Put(g.m[static_cast<size_t>(i)], out); }
        void Invert(float m[16]) override { mtx::Invert(m); }
        static void Put(const mtx::M44 &m, float out[16]) { std::copy(m.begin(), m.end(), out); }
    } inv(plane_.g);
    std::copy_n(cam_.view, 16, plane_.g.m[0].begin());
    std::copy_n(cam_.proj, 16, plane_.g.m[1].begin());
    plane_.g.size = {static_cast<float>(vw), h};
    mtx::Mul(plane_.g.m[0].data(), mtx::Scale(scale_, scale_, scale_, 1.f).data());
    plane_.c.w = static_cast<float>(vw), plane_.c.h = h;
    fielddraw::SetFieldInvertMatrix(inv, plane_.c);
}

float FieldView3D::EyeDistance() {
    static const float d = [] {
        CameraNull g;
        fielddraw::Camera c;
        fielddraw::Set3DMode(g, c);
        return c.distance;
    }();
    return d;
}

float FieldView3D::FarReach(int vh) { return static_cast<float>(std::max(kFieldH, vh)) * 0.5f + 64.f; }

// PARITY: GLUE-ADAPTER the projection of Set3DMode's far point (F+0xf8b0) as a row of the port's view
float FieldView3D::FarHorizonY(int vh) const {
    const float y = HorizonRow(vh);
    return y > 0.f ? y : -1.f;
}

// PARITY: ENHANCEMENT the verified Set3DFog's end as a row of the port's view. On the ground the distance w along the view axis and
// row * w both grow evenly towards the far edge, so two points give every row.
float FieldView3D::FogClearY(int vh) const {
    const float hy = HorizonRow(vh), low = static_cast<float>(vh);
    const float end = VerifiedFog(v_->obl[fieldscr::kCur]).end;
    float sx = 0.f, y0 = 0.f, y1 = 0.f, w0 = 0.f, w1 = 0.f;
    if (!cam_.Project(0.f, 0.f, 0.f, &sx, &y0, &w0) || !cam_.Project(0.f, -scale_, 0.f, &sx, &y1, &w1) || w1 - w0 <= 1e-6f) return std::min(hy, low);
    const float n = (end - w0) / (w1 - w0);
    return std::min(std::max((y0 * w0 + n * (y1 * w1 - y0 * w0)) / end, hy), low);
}

// PARITY: GLUE-ADAPTER GL_LINEAR over the verified Set3DFog's distances, for the billboards drawn in view space
float FieldView3D::FogAmount(float w) const {
    const FogState f = VerifiedFog(v_->obl[fieldscr::kCur]);
    if (!(f.end > f.start)) return w >= f.start ? 1.f : 0.f;
    return std::clamp((w - f.start) / (f.end - f.start), 0.f, 1.f);
}

// PARITY: GLUE-ADAPTER the verified Set3DFog's colour bytes 2 / 1 / 0 (game/field_fx.cpp) as a renderer colour
render::Color FieldView3D::FogColor() const {
    // Set3DFog: (w >> 16 & 0xff, w >> 8 & 0xff, w & 0xff) / 255.
    const uint32_t c = fog_word();
    return {static_cast<float>((c >> 16) & 0xff) / 255.f, static_cast<float>((c >> 8) & 0xff) / 255.f, static_cast<float>(c & 0xff) / 255.f, 1.f};
}

// PARITY: PLATFORM glFog state
void FieldView3D::ApplyFog(float alpha) const {
    // The verified colour alpha at this tick's oblique value and at the tween's next one (ENHANCEMENT: blended).
    const FogState f0 = VerifiedFog(v_->obl[fieldscr::kCur]);
    const FogState f1 = VerifiedFog(fieldscr::NextTweenValue(v_->obl));
    render::Color c = FogColor();
    c.a = std::max(0.f, f0.alpha + (f1.alpha - f0.alpha) * std::clamp(alpha, 0.f, 1.f));
    render::SetFog(true, f0.start, f0.end, c);
}

}  // namespace ffd::game
