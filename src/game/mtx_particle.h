// mtx_particle.h -- MtxParticle / MtxParticleManager (Milestone 107): the quads a dying monster falls apart into.
//
// Verified 1:1 against libjniproxy.so under unicorn (tools/parity/emu_scene.py): MtxParticle 0x376e14..0x3774d0 (the value
// ramps, Exec, Draw, every setter; Initialize / Finalize are mtx::ParticleInitialize, emu_efc), MtxParticleManager::Exec
// 0x3774d0, MtxObjectAllocater<MtxParticle>::Free 0x377530, Draw 0x3776b8, BattleClass::InitParticleCtrlWork 0x383844,
// FreeParticleCtrlWork 0x3838bc, ParticleCtrlWorkExec / Draw 0x386b4c / 0x386f18, AllocParticleCtrl 0x398d90, and the
// spawns inside EneActionDead (0x3a8210..0x3a8350), EneActionBossDead (0x3a85b4..0x3a88a4), EneActionZanntetuDead
// (0x3a8a28..0x3a8b5c).
//
// The record keeps the original's bytes (0x1d0); its pointers are record numbers + 1 (0: NULL) and the texture (+0x1a8) a
// caller's handle. +0x1c visible, +0x20 ticks left, +0x1c8 delay, 16 ramps of 6 floats {value, velocity, acceleration,
// deceleration, max, min}: position +0x24 / +0x3c / +0x54, scale +0x6c.., rotation +0xb4.., colour +0xfc.., gravity
// +0x15c / +0x174 / +0x18c; the size +0x1b0 and the texture rectangle +0x1b8. **Scale and rotation are never drawn.**
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <array>
#include <cstdint>
#include <cstring>
#include <functional>
#include <vector>

namespace ffd::mtx {

constexpr size_t kParticleRec = 0x1d0;
enum ParticleRamp : size_t {  // offsets of the first ramp of each group
    kPosition = 0x24, kScale = 0x6c, kRotate = 0xb4, kColor = 0xfc, kGravity = 0x15c
};

struct Particle {
    std::array<uint8_t, kParticleRec> b{};
    float F(size_t o) const {
        float v;
        std::memcpy(&v, &b[o], 4);
        return v;
    }
    void SetF(size_t o, float v) { std::memcpy(&b[o], &v, 4); }
    int32_t I(size_t o) const {
        int32_t v;
        std::memcpy(&v, &b[o], 4);
        return v;
    }
    void SetI(size_t o, int32_t v) { std::memcpy(&b[o], &v, 4); }
    uint64_t Q(size_t o) const {
        uint64_t v;
        std::memcpy(&v, &b[o], 8);
        return v;
    }
    void SetQ(size_t o, uint64_t v) { std::memcpy(&b[o], &v, 8); }
};

// DrawImageEx(texture, x, y, w, h, u, v, uw, vh, 0, rgba, anchor 9).
struct ParticleQuad {
    uint64_t tex = 0;
    float x = 0, y = 0, w = 0, h = 0, u = 0, v = 0;
    uint32_t rgba = 0;
};

// MtxParticleManager: the running list (head +0, tail +8), the free list (+0x10), the records (+0x18 / +0x20).
struct ParticleManager {
    uint64_t head = 0, tail = 0, free = 0;
    std::vector<Particle> rec;
    Particle &At(uint64_t p) { return rec[static_cast<size_t>(p - 1)]; }
    const Particle &At(uint64_t p) const { return rec[static_cast<size_t>(p - 1)]; }
};

void RampInitialize(Particle &p, size_t at);
void RampAddValue(Particle &p, size_t at, float v);
void RampMove(Particle &p, size_t at);
void ParticleExec(Particle &p);
bool ParticleDraw(const Particle &p, ParticleQuad *q);
// Set<group><field>: field 0 the value, 1 velocity, 2 acceleration, 3 deceleration; SetColor* has a 4th ramp.
void ParticleSet(Particle &p, ParticleRamp group, size_t field, float x, float y, float z);
void ParticleSetColor(Particle &p, size_t field, float r, float g, float b, float a);
void ParticleSetSize(Particle &p, float w, float h);
void ParticleSetTextureUV(Particle &p, float u, float v, float w, float h);

void ParticleManagerExec(ParticleManager &m);
void ParticleManagerFree(ParticleManager &m, uint64_t p);
void ParticleManagerDraw(const ParticleManager &m, const std::function<void(const ParticleQuad &)> &draw);
void InitParticleCtrlWork(ParticleManager &m);
void FreeParticleCtrlWork(ParticleManager &m);
uint64_t AllocParticleCtrl(ParticleManager &m);  // 0: none free

// The spawns. `tex` is the monster's picture (tw x th pixels), x / y its object's position (+0x28 / +0x2c).
void SpawnDeadParticles(ParticleManager &m, uint64_t tex, int32_t tw, int32_t th, float x, float y);
void SpawnSlashParticles(ParticleManager &m, uint64_t tex, int32_t tw, int32_t th, float x, float y);
// One row of a sinking boss; w / h its object's drawn size (+0xb0 / +0xb4), v the row's texture line (+0xac), shake +0xc4.
struct BossRow {
    uint64_t tex = 0;
    float x = 0, y = 0, w = 0, h = 0, v = 0, shake = 0;
    int32_t step = 4;
};
void SpawnBossParticles(ParticleManager &m, const BossRow &r, const std::function<int32_t(int32_t)> &rand);

extern bool g_particle_canary;  // the canary: no gravity

}  // namespace ffd::mtx
