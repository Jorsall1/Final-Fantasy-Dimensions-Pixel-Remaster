// mtx_particle.cpp -- see mtx_particle.h (Milestone 107).
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: VERIFIED the helpers; emu_scene
#include "game/mtx_particle.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "game/mtx_anm.h"
#include "game/mtx_efc.h"

namespace ffd::mtx {

bool g_particle_canary = false;

namespace {

float MaxF(float a, float b) { return a > b ? a : b; }  // MATH_MAXF @ fcsel gt
float MinF(float a, float b) { return a < b ? a : b; }  // MATH_MINF @ fcsel mi
float AbsF(float a) { return a > 0.f ? a : -a; }        // MATH_ABSF

int32_t FToI(float v) {  // fcvtzs
    if (std::isnan(v)) return 0;
    if (v >= 2147483648.f) return std::numeric_limits<int32_t>::max();
    if (v <= -2147483648.f) return std::numeric_limits<int32_t>::min();
    return static_cast<int32_t>(v);
}

// The pop of AllocParticleCtrl (inlined in the three spawns).
Particle *Take(ParticleManager &m) {
    const uint64_t p = AllocParticleCtrl(m);
    return p ? &m.At(p) : nullptr;
}

void Start(Particle &p, int32_t ticks, uint64_t tex) {
    p.SetI(0x1c, 1);
    p.SetI(0x20, ticks);
    p.SetQ(0x1a8, tex);
}

}  // namespace

// PARITY: VERIFIED MtxParticle::ParticelValue::Initialize @ 0x376e14..0x376e28 (emu_scene)
void RampInitialize(Particle &p, size_t at) {
    for (size_t i = 0; i < 16; i += 4) p.SetI(at + i, 0);
    p.SetI(at + 0x10, 0x7f7fffee);  // 0x6f7a0: 3.40282e38
    p.SetI(at + 0x14, static_cast<int32_t>(0xff7fffeeu));
}

// PARITY: VERIFIED MtxParticle::ParticelValue::AddValue @ 0x376e28..0x376e6c (emu_scene)
void RampAddValue(Particle &p, size_t at, float v) {
    p.SetF(at, MinF(p.F(at + 0x10), MaxF(p.F(at + 0x14), p.F(at) + v)));
}

// PARITY: VERIFIED MtxParticle::ParticelValue::Move @ 0x376e6c..0x376f04 (emu_scene): the value steps by the velocity, then
// the velocity grows by the acceleration or shrinks by the deceleration
void RampMove(Particle &p, size_t at) {
    p.SetF(at, MinF(p.F(at + 0x10), MaxF(p.F(at + 0x14), p.F(at + 4) + p.F(at))));
    const float d = p.F(at + 8) - p.F(at + 0xc);
    const float vel = p.F(at + 4);
    float up, down;
    if (d > 0.f) {
        up = d;
        down = -d;
    } else if (d < 0.f) {
        down = MinF(AbsF(vel), AbsF(p.F(at + 0xc)));
        up = -down;
    } else {
        return;
    }
    p.SetF(at + 4, vel + (vel >= 0.f ? up : down));
}

// PARITY: VERIFIED MtxParticle::Exec @ 0x37715c..0x377258 (emu_scene)
void ParticleExec(Particle &p) {
    if (p.I(0x1c8) > 0) return p.SetI(0x1c8, p.I(0x1c8) - 1);
    if (p.I(0x20) < 1) return;
    for (size_t at = 0x24; at <= 0x144; at += 0x18) RampMove(p, at);
    for (const size_t at : {0x15c, 0x174, 0x18c}) RampMove(p, at);
    if (!g_particle_canary)
        for (size_t i = 0; i < 3; ++i) p.SetF(0x28 + 0x18 * i, p.F(0x15c + 0x18 * i) + p.F(0x28 + 0x18 * i));
    p.SetI(0x20, p.I(0x20) - 1);
}

// PARITY: VERIFIED MtxParticle::Draw @ 0x377258..0x377360 (emu_scene): the texture's rectangle, its own size, centred
bool ParticleDraw(const Particle &p, ParticleQuad *q) {
    if (p.I(0x20) < 1 || p.I(0x1c) != 1 || !p.Q(0x1a8)) return false;
    q->tex = p.Q(0x1a8);
    q->w = p.F(0x1c0);
    q->h = p.F(0x1c4);
    q->x = p.F(0x24) - q->w * 0.5f;
    q->y = p.F(0x3c) - q->h * 0.5f;
    q->u = p.F(0x1b8);
    q->v = p.F(0x1bc);
    uint8_t c[16];
    for (size_t i = 0; i < 4; ++i) std::memcpy(c + 4 * i, &p.b[0xfc + 0x18 * i], 4);
    q->rgba = Color4fToRGBA(c);
    return true;
}

// PARITY: VERIFIED MtxParticle::SetPosition / Scale / Rotate / Gravity and their Velocity / Accelerate / Decelerate @ 0x377380..0x377440, 0x377490..0x3774d0 (emu_scene)
void ParticleSet(Particle &p, ParticleRamp group, size_t field, float x, float y, float z) {
    const float v[3] = {x, y, z};
    for (size_t i = 0; i < 3; ++i) p.SetF(group + 0x18 * i + 4 * field, v[i]);
}

// PARITY: VERIFIED MtxParticle::SetColor / SetColorVelocity / Accelerate / Decelerate @ 0x377440..0x377490 (emu_scene)
void ParticleSetColor(Particle &p, size_t field, float r, float g, float b, float a) {
    const float v[4] = {r, g, b, a};
    for (size_t i = 0; i < 4; ++i) p.SetF(kColor + 0x18 * i + 4 * field, v[i]);
}

// PARITY: VERIFIED MtxParticle::SetSize @ 0x377360..0x37736c (emu_scene)
void ParticleSetSize(Particle &p, float w, float h) {
    p.SetF(0x1b0, w);
    p.SetF(0x1b4, h);
}

// PARITY: VERIFIED MtxParticle::SetTextureUV @ 0x37736c..0x377380 (emu_scene)
void ParticleSetTextureUV(Particle &p, float u, float v, float w, float h) {
    p.SetF(0x1b8, u);
    p.SetF(0x1bc, v);
    p.SetF(0x1c0, w);
    p.SetF(0x1c4, h);
}

// PARITY: VERIFIED MtxObjectAllocater<MtxParticle>::Free @ 0x377530..0x3776b8 (emu_scene)
void ParticleManagerFree(ParticleManager &m, uint64_t p) {
    Particle &q = m.At(p);
    if (!q.b[0x18]) return;
    const uint64_t next = q.Q(8), prev = q.Q(0x10);
    if (m.tail == p) m.tail = prev;
    if (m.head == p) m.head = next;
    if (prev) m.At(prev).SetQ(8, next);
    if (next) m.At(next).SetQ(0x10, prev);
    ParticleInitialize(q.b.data());
    q.SetQ(8, m.free);
    q.SetQ(0x10, 0);
    m.free = p;
}

// PARITY: VERIFIED MtxParticleManager::Exec @ 0x3774d0..0x377530 (emu_scene; BattleClass::ParticleCtrlWorkExec @ 0x386b4c..0x386b60)
void ParticleManagerExec(ParticleManager &m) {
    for (uint64_t p = m.head, next; p; p = next) {
        next = m.At(p).Q(8);
        ParticleExec(m.At(p));
        if (m.At(p).I(0x20) <= 0) ParticleManagerFree(m, p);
    }
}

// PARITY: VERIFIED MtxParticleManager::Draw @ 0x3776b8..0x3776f0 (emu_scene; BattleClass::ParticleCtrlWorkDraw @ 0x386f18..0x386f3c)
void ParticleManagerDraw(const ParticleManager &m, const std::function<void(const ParticleQuad &)> &draw) {
    ParticleQuad q;
    for (uint64_t p = m.head; p; p = m.At(p).Q(8))
        if (ParticleDraw(m.At(p), &q)) draw(q);
}

// PARITY: VERIFIED BattleClass::InitParticleCtrlWork @ 0x383844..0x3838bc (emu_scene): every record on the free list
void InitParticleCtrlWork(ParticleManager &m) {
    m.head = m.tail = m.free = 0;
    for (size_t i = 0; i < m.rec.size(); ++i) {
        ParticleInitialize(m.rec[i].b.data());
        m.rec[i].SetQ(8, m.free);
        m.rec[i].SetQ(0x10, 0);
        m.free = i + 1;
    }
}

// PARITY: VERIFIED BattleClass::FreeParticleCtrlWork @ 0x3838bc..0x383980 (emu_scene)
void FreeParticleCtrlWork(ParticleManager &m) { InitParticleCtrlWork(m); }  // (Finalize of the used ones, then the same)

// PARITY: VERIFIED BattleClass::AllocParticleCtrl @ 0x398d90..0x398df0 (emu_scene)
uint64_t AllocParticleCtrl(ParticleManager &m) {
    const uint64_t p = m.free;
    if (!p) return 0;
    Particle &q = m.At(p);
    m.free = q.Q(8);
    q.SetQ(8, 0);
    uint64_t prev = 0;
    if (m.head) {
        prev = m.tail;
        m.At(prev).SetQ(8, p);
    } else {
        m.head = p;
    }
    m.tail = p;
    q.SetQ(0x10, prev);
    q.b[0] = 1;
    q.b[0x18] = q.b[0x19] = 1;
    return p;
}

// PARITY: VERIFIED BattleClass::EneActionDead's particles @ 0x3a8210..0x3a8350 (emu_scene): max(3, height / 8) strips that
// slide left for 20 ticks, the top one fastest
void SpawnDeadParticles(ParticleManager &m, uint64_t tex, int32_t tw, int32_t th, float x, float y) {
    const float h = static_cast<float>(th), w = static_cast<float>(tw);
    const int32_t n = std::max(3, FToI(h * 0.125f));
    const float s = w / 20.f;
    const float speed = (s + s) / -3.f / static_cast<float>(n);
    const float row = h / static_cast<float>(n);
    const float top = (y - h * 0.5f) + row * 0.5f;
    for (int32_t i = 0; i < n; ++i) {
        Particle *p = Take(m);
        if (!p) continue;
        Start(*p, 20, tex);
        ParticleSetSize(*p, w, row);
        ParticleSetTextureUV(*p, 0.f, std::fma(row, static_cast<float>(i), 0.f), w, row);
        ParticleSet(*p, kPosition, 0, x, std::fma(row, static_cast<float>(i), top), 0.f);
        ParticleSet(*p, kPosition, 1, speed * static_cast<float>(n - i), 0.f, 0.f);
    }
}

// PARITY: VERIFIED BattleClass::EneActionZanntetuDead's particles @ 0x3a8a28..0x3a8b5c (emu_scene): three slices drift
// apart sideways and fade for 60 ticks
void SpawnSlashParticles(ParticleManager &m, uint64_t tex, int32_t tw, int32_t th, float x, float y) {
    const float h = static_cast<float>(th), w = static_cast<float>(tw);
    const float row = h / 3.f, speed = w / 60.f;
    const float top = (y - h * 0.5f) + row * 0.5f;
    float fade;
    const uint32_t bits = 0xbc888889u;
    std::memcpy(&fade, &bits, 4);
    for (int32_t i = 0; i < 3; ++i) {
        Particle *p = Take(m);
        if (!p) continue;
        Start(*p, 60, tex);
        ParticleSetSize(*p, w, row);
        ParticleSetTextureUV(*p, 0.f, row * static_cast<float>(i), w, row);
        ParticleSet(*p, kPosition, 0, x, std::fma(row, static_cast<float>(i), top), 0.f);
        ParticleSet(*p, kPosition, 1, (i & 1) ? speed : -speed, 0.f, 0.f);
        ParticleSetColor(*p, 1, 0.f, 0.f, 0.f, fade);
    }
}

// PARITY: VERIFIED BattleClass::EneActionBossDead's dust @ 0x3a85b4..0x3a88a4 (emu_scene): 4 px tall bits of the picture's
// top line fly up and to the left for 20 ticks
void SpawnBossParticles(ParticleManager &m, const BossRow &r, const std::function<int32_t(int32_t)> &rand) {
    if (!(r.w > 0.f)) return;
    const float y = static_cast<float>(FToI(r.y - r.h * 0.5f));
    const int32_t x0 = FToI(r.shake + (r.x - r.w * 0.5f));
    const float step = static_cast<float>(r.step);
    int32_t at = 0;
    do {
        if (Particle *p = Take(m)) {
            Start(*p, 20, r.tex);
            ParticleSetSize(*p, step, 4.f);
            ParticleSetTextureUV(*p, static_cast<float>(at), r.v, step, 4.f);
            ParticleSet(*p, kPosition, 0, static_cast<float>(x0 + at), y, 0.f);
            const float vx = static_cast<float>(-100 - rand(200)) / 100.f;
            const float vy = static_cast<float>(-100 - rand(300)) / 100.f;
            ParticleSet(*p, kPosition, 1, vx, vy, 0.f);
            ParticleSet(*p, kPosition, 3, 0.01f, 0.01f, 0.f);
            ParticleSet(*p, kScale, 0, 1.f, 1.f, 1.f);
            ParticleSet(*p, kScale, 1, -0.02f, -0.02f, 0.f);
            ParticleSetColor(*p, 0, 1.f, 1.f, 1.f, 1.f);
            ParticleSetColor(*p, 1, 0.f, 0.f, 0.f, -0.04f);
        }
        at += r.step;
    } while (r.w > static_cast<float>(at));
}

}  // namespace ffd::mtx
