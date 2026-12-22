// mtx_math.h -- the engine's matrix and camera maths (Milestone 114): matrix44, camera3D, CalcFlipMatrix and MtxGraphics3D's
// projections, bit for bit (the same fused operations in the same order).
//
// Verified 1:1 against libjniproxy.so under unicorn (tools/parity/emu_lib.py, lib_cases.cpp):
//   matrix44: Identity 0x36407c, Transpose 0x3640a0, Invert 0x3640ec..0x3643fc, Copy 0x364400, Mul 0x364628..0x364708,
//     Scale 0x36473c, RotateRad 0x36475c..0x364950, ViewPort 0x3651d4, Perspective 0x36530c..0x3654bc,
//     LookAt 0x3654bc..0x365720 (its forms with 9 floats 0x365724, with a camera3D 0x365790)
//   camera3D::BuildUpVector @ 0x365d14..0x365f80, CalcFlipMatrix(int) @ 0x36845c..0x3684e4, vector4::Mul(matrix44&) @ 0x36400c
//   MtxGraphics3D: CalcTransposeMatrix 0x3714bc, UnProject 0x374480, UnProjectRatio 0x37452c, UnProjectRatio1 0x3745a8,
//     Project 0x374630
//
// A matrix is 16 floats in GL's order (m[12..14] the translation).
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace ffd::mtx {

using M44 = std::array<float, 16>;

M44 Identity();
void Transpose(float m[16]);
// The inverse by elimination, the pivot sought along the row. A matrix whose pivot is 0 gives the identity (its pivot test reads
// [pivot column][row]: kept).
void Invert(float m[16]);
void Mul(float m[16], const float by[16]);  // m = m * by
M44 Scale(float x, float y, float z, float w);
M44 RotateRad(const float axis[3], float rad);
M44 ViewPort(float x, float y, float w, float h);
M44 Perspective(float fovy_deg, float aspect, float n, float f);
M44 LookAt(const float eye[3], const float target[3], const float up[3]);
M44 FlipMatrix(int32_t flip);
void MulVec4(float v[4], const float m[16]);  // v = m * v
// camera3D::BuildUpVector on {eye, target, up}: the up vector of the view direction, turned by `angle` degrees about it.
void BuildUpVector(float cam[9], float angle);

// MtxGraphics3D's two current matrices (+0x1c the model view, +0x5c the projection).
struct GfxMatrices {
    std::array<M44, 2> m{Identity(), Identity()};
    int32_t mode = 0;                      // +0x18
    std::array<float, 2> size{640.f, 384.f};  // +0x4c8 the destination's size

    float *cur() { return m[static_cast<size_t>(mode)].data(); }
    // The current matrix's rotation turned back: what keeps a billboard facing the camera.
    M44 CalcTransposeMatrix() const;
    void UnProject(const float p[3], float out[3]) const;        // the point's place in the destination (y up), its depth
    void UnProjectRatio(const float p[3], float out[4]) const;   // clip coordinates
    void UnProjectRatio1(const float p[3], float out[4]) const;  // ... over w
};
// The way back: a destination's point at a depth (an UnProjectRatio) through the three inverted matrices.
void Project(const float p[2], const float ratio[4], const float viewport[16], const float proj[16], const float model[16], float out[4]);

extern bool g_math_canary;  // tools/parity: LookAt forgets the eye's height

}  // namespace ffd::mtx
