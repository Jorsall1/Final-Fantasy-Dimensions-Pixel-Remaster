// field_effect.cpp -- see field_effect.h.
//
// This software may be modified and distributed under the terms of the MIT license.
#include "game/field_effect.h"

#include <climits>
#include <cmath>
#include <cstring>

#include "game/battle_core.h"
#include "game/field_drawchara.h"

namespace ffd::game::fieldefc {

bool g_canary = false;

namespace {

// Typed access to the host's address space (unmapped: reads 0, writes dropped).
struct M {
    Host &h;
    uint64_t f;
    explicit M(Host &host) : h(host), f(host.Field()) {}
    template <class T> T Rd(uint64_t a) {
        T v{};
        if (const uint8_t *p = h.Read(a, sizeof(T))) std::memcpy(&v, p, sizeof(T));
        return v;
    }
    template <class T> void Wr(uint64_t a, T v) {
        if (uint8_t *p = h.Write(a, sizeof(T))) std::memcpy(p, &v, sizeof(T));
    }
    uint8_t U8(uint64_t a) { return Rd<uint8_t>(a); }
    int16_t S16(uint64_t a) { return Rd<int16_t>(a); }
    int32_t S32(uint64_t a) { return Rd<int32_t>(a); }
    uint32_t U32(uint64_t a) { return Rd<uint32_t>(a); }
    float F(uint64_t a) { return Rd<float>(a); }
    uint64_t P(uint64_t a) { return Rd<uint64_t>(a); }
    void Zero(uint64_t a, size_t n) {
        if (uint8_t *p = h.Write(a, n)) std::memset(p, 0, n);
    }
    uint64_t Info(uint64_t i) const { return f + 0x64 + 0x30 * i; }
    uint64_t Act(int32_t i) { return h.Btl() + kActBase + kActSize * static_cast<uint64_t>(static_cast<int64_t>(i)); }
    uint8_t *Anm(uint64_t a) { return h.Write(a, mtx::kAnmSize); }
};

// PARITY: GLUE-ADAPTER 32-bit wrapping / ARM integer helpers
int32_t Add(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) + static_cast<uint32_t>(b)); }
// PARITY: GLUE-ADAPTER 32-bit wrapping / ARM integer helpers
int32_t Sub(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) - static_cast<uint32_t>(b)); }
// PARITY: GLUE-ADAPTER 32-bit wrapping / ARM integer helpers
int32_t Mul(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) * static_cast<uint32_t>(b)); }
// PARITY: GLUE-ADAPTER 32-bit wrapping / ARM integer helpers
int32_t Shl(int32_t a, int n) { return static_cast<int32_t>(static_cast<uint32_t>(a) << n); }
// PARITY: GLUE-ADAPTER sdiv (0 for a zero divisor; INT32_MIN / -1 wraps)
int32_t SDiv(int32_t a, int32_t b) {
    if (b == 0) return 0;
    if (a == INT32_MIN && b == -1) return INT32_MIN;
    return a / b;
}
// PARITY: GLUE-ADAPTER sdiv + msub: the remainder toward zero (a for a zero divisor)
int32_t SMod(int32_t a, int32_t b) { return Sub(a, Mul(SDiv(a, b), b)); }
// PARITY: GLUE-ADAPTER fcvtzs w, s: float -> s32, saturating (NaN 0)
int32_t FToI(float v) {
    if (std::isnan(v)) return 0;
    if (v >= 2147483648.0f) return INT32_MAX;
    if (v <= -2147483648.0f) return INT32_MIN;
    return static_cast<int32_t>(v);
}
// PARITY: GLUE-ADAPTER scvtf s, w
float IToF(int32_t v) { return static_cast<float>(v); }
// PARITY: GLUE-ADAPTER big-endian s16 (GetBuffToWord)
int32_t Word(const uint8_t *p) { return static_cast<int16_t>(p[0] << 8 | p[1]); }

// PARITY: VERIFIED the anchor stores SetEffect @ 0x3c8740..0x3c87b4 and SetEffectActor @ 0x3c8a1c share; emu_fieldefc
void PlaceActor(M &m, uint64_t act, int32_t x, int32_t y) {
    const uint64_t o = AllocObjCtrl(m.h);
    m.Wr<uint64_t>(act + 0x648, o);
    if (!o) return;
    const float fx = IToF(x), fy = IToF(y);
    m.Wr<uint8_t>(o + 0x18, 0);
    m.Wr<int32_t>(o + 0x30, 0);
    m.Wr<uint8_t>(act, 1);
    m.Wr(o + 0x28, fx), m.Wr(o + 0x2c, fy);
    m.Wr(o + 0x1c, fx), m.Wr(o + 0x20, fy);
    m.Wr<int32_t>(o + 0x24, 0);
    m.Wr(o + 0x64, 32.0f), m.Wr(o + 0x68, 48.0f);
}

// PARITY: VERIFIED the loop GetEffectState @ 0x3c7cc0 / 0x3c7d14 and GetEffectActorState @ 0x3c7f54 share: the first
// listed effect on the actor's object: 2 before its end, 1 at it, 3 none; emu_fieldefc
int32_t ActorState(M &m, uint64_t act) {
    if (!act) return 3;
    for (uint64_t e = m.P(m.h.EfcManager()); e; e = m.P(e + 8)) {
        const uint64_t o = m.P(act + 0x648);
        if (m.P(e + 0x130) != o && m.P(e + 0x138) != o) continue;
        const float t = m.F(e + 0x34), n = IToF(m.S32(e + 0x50));
        return !(t >= n) ? 2 : 1;  // fcmp; lt (unordered counts)
    }
    return 3;
}

// PARITY: VERIFIED the state step MoveEffect() @ 0x3c77a0..0x3c780c and UpdateEffectsActive @ 0x3c7994 share; emu_fieldefc
void StepStates(M &m) {
    for (uint64_t i = 0; i < kInfos; ++i) {
        const uint64_t info = m.Info(i);
        if (m.S32(info) == 0) continue;
        const int32_t st = GetEffectState(m.h, info);
        if (m.S32(info) == 1) {
            if (st != 1) m.h.SetTriggerEffectEnd(static_cast<int32_t>(i));
            m.Wr(info, st);
        }
        if (st == 3) RemoveEffect(m.h, info);
    }
}

// PARITY: VERIFIED the info block's clears (InitEffect / InitEffectInfos / ReleaseEffect); emu_fieldefc
void ClearInfos(M &m) {
    m.Zero(m.f + 0x64, 0x270);
    m.Zero(m.f + 0x2d8, 0x68);
}

// PARITY: VERIFIED SetParentData(the field animes [F+0xb00] + anime * 0xf0) + SetAnimeID(id), as LoadFar @ 0x3c9400,
// SetFarAnime, LoadBGLayerAnime and SetBGLayerAnime inline it; emu_fieldefc
void SetAnime(M &m, uint64_t anm, int32_t anime, int32_t id) {
    const uint64_t src = m.P(m.f + 0xb00) + static_cast<uint64_t>(static_cast<int64_t>(anime) * 0xf0);
    uint8_t *a = m.Anm(anm);
    if (!a) return;
    mtx::AnmSetParentData(m.h, a, m.Anm(src));
    mtx::AnmSetAnimeID(a, id);
}
// PARITY: VERIFIED MtxAnmData::GetAnimeRect truncated into four words; emu_fieldefc
void StoreRect(M &m, uint64_t anm, int32_t id, uint64_t dst) {
    float r[4] = {};
    if (const uint8_t *a = m.Anm(anm)) fielddraw::GetAnimeRect(m.h, a + 0xa0, id, r);
    for (uint64_t k = 0; k < 4; ++k) m.Wr(dst + 4 * k, FToI(r[k]));
}
// PARITY: VERIFIED operator new + MtxAnmCtrl::Initialize (InitFar, InitBGLayerAnime); emu_fieldefc
uint64_t NewAnime(M &m) {
    const uint64_t a = m.h.Malloc(static_cast<int32_t>(mtx::kAnmSize));
    if (uint8_t *p = m.Anm(a)) mtx::AnmInitialize(p);
    return a;
}
// PARITY: VERIFIED MtxAnmCtrl::Release + _FREE + NULL (ReleaseFar, ReleaseBGLayerAnime); emu_fieldefc
void DropAnime(M &m, uint64_t at) {
    const uint64_t a = m.P(at);
    if (!a) return;
    if (uint8_t *p = m.Anm(a)) mtx::AnmRelease(m.h, p);
    m.h.Free(a);
    m.Wr<uint64_t>(at, 0);
}

}  // namespace

// ---------------------------------------------------------------------------------------------------------------------
// BattleClass's object work

// PARITY: VERIFIED BattleClass::InitBtlAct @ 0x3835c0..0x3836dc (BTLACT::Init on the 13 records, +4 = the index; the
// field's effects lend them); emu_fieldefc
void InitBtlAct(Host &h) {
    M m(h);
    for (int32_t i = 0; i < kInfos; ++i) {
        const uint64_t a = m.Act(i);
        if (uint8_t *p = h.Write(a, kActSize)) {
            btl::InitAct(p);
            mtx::AnmInitialize(p + 0x650);
            mtx::AnmInitialize(p + 0x740);
        }
        m.Wr(a + 4, i);
    }
}

// PARITY: VERIFIED BattleClass::AllocObjCtrl @ 0x398bc0..0x398c20 (MtxObjectAllocater<MtxObjCtrl>::Pop: the free list's
// head appended to the used list); emu_fieldefc
uint64_t AllocObjCtrl(Host &h) {
    M m(h);
    const uint64_t mgr = h.ObjManager(), o = m.P(mgr + 0x10);
    if (!o) return 0;
    const uint64_t next = m.P(o + 8);
    m.Wr<uint64_t>(o + 8, 0);
    const uint64_t head = m.P(mgr);
    m.Wr(mgr + 0x10, next);
    uint64_t tail = 0;
    if (head) {
        tail = m.P(mgr + 8);
        m.Wr(tail + 8, o);
    } else {
        m.Wr(mgr, o);
    }
    m.Wr(mgr + 8, o);
    m.Wr(o + 0x10, tail);
    m.Wr<uint8_t>(o, 1);
    m.Wr<uint16_t>(o + 0x18, 0x101);
    return o;
}

// PARITY: VERIFIED BattleClass::FreeObjCtrl @ 0x398c20..0x398cb8 (only with +0x18 set: unlinked, Finalize, Initialize,
// pushed on the free list); emu_fieldefc
void FreeObjCtrl(Host &h, uint64_t o) {
    M m(h);
    const uint64_t mgr = h.ObjManager();
    if (!m.U8(o + 0x18)) return;
    if (m.P(mgr + 8) == o) m.Wr(mgr + 8, m.P(o + 0x10));
    if (m.P(mgr) == o) m.Wr(mgr, m.P(o + 8));
    const uint64_t prev = m.P(o + 0x10);
    if (prev) m.Wr(prev + 8, m.P(o + 8));
    if (const uint64_t next = m.P(o + 8)) m.Wr(next + 0x10, prev);
    if (uint8_t *p = h.Write(o, mtx::kObjSize)) {
        mtx::ObjFinalize(h, p);
        mtx::ObjInitialize(p);
    }
    const uint64_t fr = m.P(mgr + 0x10);
    m.Wr(mgr + 0x10, o);
    m.Wr(o + 8, fr);
    m.Wr<uint64_t>(o + 0x10, 0);
}

// PARITY: VERIFIED BattleClass::ObjCtrlWorkExec @ 0x386b08..0x386b1c (MtxObjManager::Exec @ 0x376d5c: the list's
// objects with +0x19 step); emu_fieldefc
void ObjCtrlWorkExec(Host &h) {
    M m(h);
    for (uint64_t o = m.P(h.ObjManager()); o;) {
        const bool on = m.U8(o + 0x19) != 0;
        const uint64_t next = m.P(o + 8);
        if (on)
            if (uint8_t *p = h.Write(o, mtx::kObjSize)) mtx::ObjExec(p);
        o = next;
    }
}

// PARITY: VERIFIED BattleClass::ObjCtrlWorkDraw @ 0x398ccc..0x398cf0 (MtxObjManager::Draw @ 0x376d98); emu_fieldefc
void ObjCtrlWorkDraw(Host &h, Gfx &g) {
    M m(h);
    for (uint64_t o = m.P(h.ObjManager()); o; o = m.P(o + 8))
        if (m.U8(o + 0x19)) g.DrawObj(o);
}

// ---------------------------------------------------------------------------------------------------------------------
// The anchors' screen positions

// PARITY: VERIFIED FieldClass::ToScreenX @ 0x3b5f94..0x3b6000 (the layer's scroll record and the fine scroll; a layer
// that loops wraps at the map's width); emu_fieldefc
int32_t ToScreenX(Host &h, int32_t layer, int32_t x, float fine) {
    M m(h);
    const int32_t s = m.S32(m.P(m.f + 0xdba8) + static_cast<uint64_t>(static_cast<int64_t>(layer) * 0x30));
    const int32_t fi = FToI(fine);
    if (layer >= 0 && layer < m.S32(m.f + 0xdc38) &&
        m.U8(m.P(m.f + 0xdc40) + static_cast<uint64_t>(layer) * 0x28 + 3)) {
        const int32_t w = Shl(m.S32(m.f + 0xdc18), 5);
        return Sub(SMod(Add(Sub(x, s), w), w), fi);
    }
    return Sub(x, Add(s, fi));
}
// PARITY: VERIFIED FieldClass::ToScreenY @ 0x3b6064..0x3b60d0; emu_fieldefc
int32_t ToScreenY(Host &h, int32_t layer, int32_t y, float fine) {
    M m(h);
    const int32_t s = m.S32(m.P(m.f + 0xdba8) + static_cast<uint64_t>(static_cast<int64_t>(layer) * 0x30) + 4);
    const int32_t fi = FToI(fine);
    if (layer >= 0 && layer < m.S32(m.f + 0xdc38) &&
        m.U8(m.P(m.f + 0xdc40) + static_cast<uint64_t>(layer) * 0x28 + 4)) {
        const int32_t w = Shl(m.S32(m.f + 0xdc1c), 5);
        return Sub(SMod(Add(Sub(y, s), w), w), fi);
    }
    return Sub(y, Add(s, fi));
}

namespace {
// PARITY: VERIFIED the shake test of GetCharaAnimePositionX @ 0x3b9444 / Y @ 0x3b9488: FL+0x00 bit 1, or FieldClass::IsShakeTargetOfChara
// @ 0x3c58ec (the chara's slot bit in F+0xdaa4); emu_fieldefc
bool Shaken(M &m, uint64_t chara) {
    if (m.U8(m.f + 0xda78) & 2) return true;
    fielddraw::View v;
    for (uint64_t i = 0; i < 2; ++i) v.shake_bits[i] = m.S32(m.f + 0xdaa4 + 4 * i);
    fieldchr::Chara c;
    c.at(0x50) = m.S32(chara + 0x50);
    return fielddraw::IsShakeTargetOfChara(v, c);
}
}  // namespace

// PARITY: VERIFIED FieldClass::GetCharaAnimePositionX @ 0x3b9428..0x3b9470 (+0x34 + +0x54 + the shake); emu_fieldefc
int32_t GetCharaAnimePositionX(Host &h, uint64_t c) {
    M m(h);
    const int32_t x = Add(m.S32(c + 0x34), m.S32(c + 0x54));
    return Shaken(m, c) ? Add(m.S32(m.f + 0xda88), x) : x;
}
// PARITY: VERIFIED FieldClass::GetCharaAnimePositionY @ 0x3b9470..0x3b94b4 (+0x58 + 16 + the shake); emu_fieldefc
int32_t GetCharaAnimePositionY(Host &h, uint64_t c) {
    M m(h);
    const int32_t y = Add(m.S32(c + 0x58), 0x10);
    return Shaken(m, c) ? Add(m.S32(m.f + 0xda8c), y) : y;
}

// ---------------------------------------------------------------------------------------------------------------------
// The effect infos

// PARITY: VERIFIED FieldClass::GetEffectActor @ 0x3c75e8..0x3c7620 (0 past the 13 records); emu_fieldefc
uint64_t GetEffectActor(Host &h, int32_t i) { return static_cast<uint32_t>(i) > 0xc ? 0 : M(h).Act(i); }

// PARITY: VERIFIED FieldClass::InitEffectInfos @ 0x3c76b0..0x3c76f4; emu_fieldefc
void InitEffectInfos(Host &h) {
    M m(h);
    ClearInfos(m);
}

// PARITY: VERIFIED FieldClass::InitEffect @ 0x3c7620..0x3c76b0 (ReleaseEffectWork, InitBtlAct, InitEffectWork(0x7f), the
// infos cleared); emu_fieldefc
void InitEffect(Host &h) {
    mtx::BtlReleaseEffectWork(h);
    InitBtlAct(h);
    mtx::BtlInitEffectWork(h, 0x7f);
    InitEffectInfos(h);
}

// PARITY: VERIFIED FieldClass::ReleaseEffect @ 0x3c76f4..0x3c7754; emu_fieldefc
void ReleaseEffect(Host &h) {
    mtx::BtlReleaseEffectWork(h);
    InitEffectInfos(h);
}

// PARITY: VERIFIED FieldClass::MoveEffect() @ 0x3c7754..0x3c7858: the anchors follow (MoveEffects), the effects and
// objects step, the infos' states (an added effect's first change adds trigger 0x10, a vanished one is removed), then
// the manager's list is copied for the draw order (+0xdc60, count +0xe460); emu_fieldefc
void MoveEffect(Host &h) {
    M m(h);
    MoveEffects(h);
    mtx::BtlEfcCtrlWorkExec(h, 0);
    ObjCtrlWorkExec(h);
    StepStates(m);
    int32_t n = 0;
    for (uint64_t e = m.P(h.EfcManager()); e; e = m.P(e + 8)) {
        m.Wr(m.f + 0xdc60 + 8 * static_cast<uint64_t>(n), e);
        ++n;
    }
    m.Wr(m.f + 0xe460, n);
}

// PARITY: VERIFIED FieldClass::MoveEffects @ 0x3c7858..0x3c7980 (the 13 infos in use); emu_fieldefc
void MoveEffects(Host &h) {
    M m(h);
    for (uint64_t i = 0; i < kInfos; ++i)
        if (m.S32(m.Info(i)) != 0) MoveEffectInfo(h, m.Info(i));
}

// PARITY: VERIFIED FieldClass::UpdateEffectsActive @ 0x3c7980..0x3c7a14 (no caller in 1.2.0); emu_fieldefc
void UpdateEffectsActive(Host &h) {
    M m(h);
    StepStates(m);
}

// PARITY: VERIFIED FieldClass::DrawEffect @ 0x3c7a14..0x3c7a30 (the anchors' objects: no anime, nothing drawn); emu_fieldefc
void DrawEffect(Host &h, Gfx &g) { ObjCtrlWorkDraw(h, g); }

// PARITY: VERIFIED FieldClass::MoveEffect(int*) @ 0x3c7a30..0x3c7c3c: both anchors: with flags (4 << k) and (0x10 << k)
// at the chara info[3 + k] (its drawn position, + its +0x38 offset, - 16, the jump +0x14 as height: y in 2D, z in the 3D
// view), else at info's position less the fine scroll; times the view scale +0xdbb8; emu_fieldefc
void MoveEffectInfo(Host &h, uint64_t info) {
    M m(h);
    for (uint64_t k = 0; k < 2; ++k) {
        const uint32_t fl = m.U32(info + 8) >> k;
        const float fine_x = m.F(m.f + 0xfc14), fine_y = m.F(m.f + 0xfc18);
        const float sx = m.F(m.f + 0xdbb8), sy = m.F(m.f + 0xdbbc);
        float x, y, z = 0.0f;
        uint64_t at;
        if ((fl & 4) && (fl & 0x10)) {
            const uint64_t c = m.f + 0xc68 + static_cast<uint64_t>(static_cast<int64_t>(m.S32(info + 0xc + 4 * k)) * 0xc8);
            const int32_t ai = m.S32(info + 0x14 + 4 * k);
            at = (static_cast<uint32_t>(ai) <= 0xc ? m.Act(ai) : 0) + 0x648;
            const int32_t ix = ToScreenX(h, m.S32(c + 8), GetCharaAnimePositionX(h, c), fine_x);
            const int32_t iy = ToScreenY(h, m.S32(c + 8), GetCharaAnimePositionY(h, c), fine_y);
            const int32_t jump = m.S32(c + 0x14);
            const bool v3 = m.S32(m.f + 0xaf0) == 1;  // IsViewMode3D
            const int32_t yy = Sub(Sub(Add(iy, m.S32(c + 0x38)), v3 ? 0 : jump), g_canary ? 0 : 0x10);
            x = sx * IToF(ix);
            y = sy * IToF(yy);
            if (v3) z = IToF(Sub(0, jump));
        } else {
            const int32_t ai = m.S32(info + 0x14 + 4 * k);
            at = m.Act(ai) + 0x648;
            x = IToF(FToI((IToF(m.S32(info + 0x20 + 8 * k)) - fine_x) * sx));
            y = IToF(FToI((IToF(m.S32(info + 0x24 + 8 * k)) - fine_y) * sy));
        }
        const uint64_t o = m.P(at);
        m.Wr(o + 0x1c, x), m.Wr(o + 0x20, y), m.Wr(o + 0x24, z);
        m.Wr(o + 0x28, x), m.Wr(o + 0x2c, y), m.Wr(o + 0x30, z);
    }
}

// PARITY: VERIFIED FieldClass::GetEffectState @ 0x3c7c3c..0x3c7d88: both anchors' states: 1 when either effect is at
// its end, else 2 when either plays, else 3 (gone); emu_fieldefc
int32_t GetEffectState(Host &h, uint64_t info) {
    M m(h);
    const int32_t a = ActorState(m, GetEffectActor(h, m.S32(info + 0x14)));
    const int32_t b = ActorState(m, GetEffectActor(h, m.S32(info + 0x18)));
    if (a == 1 || b == 1) return 1;
    return a == 2 || b == 2 ? 2 : 3;
}

// PARITY: VERIFIED FieldClass::GetEffectActorState @ 0x3c7f40..0x3c7fac; emu_fieldefc
int32_t GetEffectActorState(Host &h, uint64_t act) {
    M m(h);
    return ActorState(m, act);
}

// PARITY: VERIFIED FieldClass::IsEffectObjectActorActive @ 0x3c8a64..0x3c8ac0 (a layer of the effect holds the object);
// emu_fieldefc
bool IsEffectObjectActorActive(Host &h, uint64_t efc, uint64_t obj) {
    M m(h);
    const int32_t n = m.S32(efc + 0x54);
    const uint64_t slots = m.P(efc + 0x100);
    for (int32_t i = 0; i < n; ++i)
        if (m.P(slots + 0x18 + 0x20 * static_cast<uint64_t>(i)) == obj) return true;
    return false;
}

// PARITY: VERIFIED FieldClass::ReleaseEffectActor @ 0x3c88e4..0x3c8980 (the anchor's object released -- by the effect
// itself when one of its layers holds it -- and BTLACT::Init); emu_fieldefc
void ReleaseEffectActor(Host &h, uint64_t efc, uint64_t act) {
    if (!act) return;
    M m(h);
    const uint64_t o = m.P(act + 0x648);
    m.Wr<uint8_t>(o + 0x18, 1);
    if (!IsEffectObjectActorActive(h, efc, o)) FreeObjCtrl(h, o);
    if (uint8_t *p = h.Write(act, kActSize)) {
        btl::InitAct(p);
        mtx::AnmInitialize(p + 0x650);
        mtx::AnmInitialize(p + 0x740);
    }
}

// PARITY: VERIFIED FieldClass::RemoveEffect @ 0x3c7d88..0x3c7f40 (the info freed, both anchors released, the effect put
// past its end with auto-release, so the next Exec returns it); emu_fieldefc
void RemoveEffect(Host &h, uint64_t info) {
    M m(h);
    const uint64_t slot = m.f + 0x2d8 + 8 * static_cast<uint64_t>(static_cast<int64_t>(m.S32(info + 4)));
    m.Wr<int32_t>(info, 0);
    const uint64_t efc = m.P(slot);
    for (uint64_t k = 0; k < 2; ++k) ReleaseEffectActor(h, efc, GetEffectActor(h, m.S32(info + 0x14 + 4 * k)));
    if (efc) {
        m.Wr<uint8_t>(efc + 0x18, 1);
        m.Wr(efc + 0x34, IToF(Add(m.S32(efc + 0x50), 1)));
    }
    m.Wr<uint64_t>(slot, 0);
}

// PARITY: VERIFIED FieldClass::GetEmptyEffectActorIndex() @ 0x3c8528..0x3c8640; emu_fieldefc
int32_t GetEmptyEffectActorIndex(Host &h) { return GetEmptyEffectActorIndex(h, 0); }
// PARITY: VERIFIED FieldClass::GetEmptyEffectActorIndex(int) @ 0x3c8640..0x3c8690 (the first free record from `from`,
// -1 none); emu_fieldefc
int32_t GetEmptyEffectActorIndex(Host &h, int32_t from) {
    M m(h);
    for (int32_t i = from; i <= 0xc; ++i)
        if (!m.U8(m.Act(i))) return i;
    return -1;
}

// PARITY: VERIFIED FieldClass::GetEffectInfoOfObserveID @ 0x3c8980..0x3c89c8 (in use, not flag 2); emu_fieldefc
uint64_t GetEffectInfoOfObserveID(Host &h, int32_t id) {
    M m(h);
    for (uint64_t i = 0; i < kInfos; ++i) {
        const uint64_t info = m.Info(i);
        if (m.S32(info) != 0 && !(m.U8(info + 8) & 2) && m.S32(info + 0x1c) == id) return info;
    }
    return 0;
}

// PARITY: VERIFIED FieldClass::SetEffectActor @ 0x3c89e4..0x3c8a64 (no caller in 1.2.0); emu_fieldefc
void SetEffectActor(Host &h, uint64_t act, int32_t x, int32_t y) {
    M m(h);
    PlaceActor(m, act, x, y);
}

// PARITY: VERIFIED FieldClass::SetEffect @ 0x3c8690..0x3c88e4: the two anchor objects (none left: the info is removed),
// a type 7 card's id in the device language's column of the 13 x 6 table @ 0x319024, BattleClass::EffectPlay on the
// anchors, auto-release from flag 2; emu_fieldefc
void SetEffect(Host &h, uint64_t info, int32_t type, int32_t id, int32_t variant, int32_t layer, int32_t xa, int32_t ya,
               int32_t xb, int32_t yb) {
    static constexpr int32_t kLang[13][6] = {
        {5, 8, 9, 6, 7, 145},           {10, 13, 14, 11, 12, 146},      {15, 18, 19, 16, 17, 147},
        {20, 23, 24, 21, 22, 148},      {25, 28, 29, 26, 27, 149},      {89, 92, 93, 90, 91, 150},
        {94, 97, 98, 95, 96, 151},      {99, 102, 103, 100, 101, 152},  {104, 107, 108, 105, 106, 153},
        {109, 112, 113, 110, 111, 154}, {114, 117, 118, 115, 116, 155}, {119, 122, 123, 120, 121, 156},
        {124, 127, 128, 125, 126, 157},
    };
    M m(h);
    const uint64_t a = GetEffectActor(h, m.S32(info + 0x14)), b = GetEffectActor(h, m.S32(info + 0x18));
    PlaceActor(m, a, xa, ya);
    PlaceActor(m, b, xb, yb);
    m.Wr(info + 0x20, xa), m.Wr(info + 0x24, ya);
    m.Wr(info + 0x28, xb), m.Wr(info + 0x2c, yb);
    if (!m.U8(a) || !m.U8(b)) {
        RemoveEffect(h, info);
        return;
    }
    if (type == 7) {
        const int32_t lang = h.Language();
        bool found = false;
        for (const auto &row : kLang) {
            for (int32_t v : row) found = found || v == id;
            if (!found) continue;
            id = lang >= 0 && lang < 6 ? row[lang] : 0;  // (the table's only valid columns)
            break;
        }
    }
    const uint64_t e = mtx::BtlEffectPlayAct(h, type, id, a, b, variant, layer);
    if (!e) return;
    const uint8_t auto_release = static_cast<uint8_t>(m.U8(info + 8) >> 1 & 1);
    m.Wr(e + 0x18, auto_release);
    m.Wr(m.f + 0x2d8 + 8 * static_cast<uint64_t>(static_cast<int64_t>(m.S32(info + 4))), e);
}

// PARITY: VERIFIED FieldClass::AddEffect(int x12) @ 0x3c7ff8..0x3c83e8: the first free info and two free anchor
// records; flags without 4 / 8 become 1; flag 2 drops the observe id; cells -> pixels (0x100 / 0x200), world -> screen
// unless 0x1000 / 0x2000; emu_fieldefc
uint64_t AddEffect(Host &h, int32_t type, int32_t id, int32_t flags, int32_t variant, int32_t layer, int32_t chara_a,
                   int32_t chara_b, int32_t xa, int32_t ya, int32_t xb, int32_t yb, int32_t observe) {
    M m(h);
    int32_t i = 0;
    while (i < kInfos && m.S32(m.Info(static_cast<uint64_t>(i))) != 0) ++i;
    if (i == kInfos) return 0;
    const int32_t first = GetEmptyEffectActorIndex(h);
    if (first < 0 || first == 0xc) return 0;  // (the 13th record alone never starts a pair)
    const int32_t second = GetEmptyEffectActorIndex(h, first + 1);
    if (second < 0) return 0;
    const uint64_t info = m.Info(static_cast<uint64_t>(i));
    const int32_t fl = (flags & 0xc) ? flags : 1;
    const auto cell = [](int32_t v) { return static_cast<int32_t>(static_cast<uint32_t>(v) << 5 | 0x10u); };
    if (fl & 0x100) xa = cell(xa), ya = cell(ya);
    if (fl & 0x200) xb = cell(xb), yb = cell(yb);
    m.Wr<int32_t>(info, 1);
    m.Wr(info + 4, i);
    m.Wr(info + 8, fl);
    m.Wr(info + 0xc, chara_a), m.Wr(info + 0x10, chara_b);
    m.Wr(info + 0x14, first), m.Wr(info + 0x18, second);
    m.Wr(info + 0x1c, (fl & 2) ? 0 : observe);
    if (!(fl & 0x1000)) {
        xa = ToScreenX(h, 0, xa, m.F(m.f + 0xfc14));
        ya = ToScreenY(h, 0, ya, m.F(m.f + 0xfc18));
    }
    if (!(fl & 0x2000)) {
        xb = ToScreenX(h, 0, xb, m.F(m.f + 0xfc14));
        yb = ToScreenY(h, 0, yb, m.F(m.f + 0xfc18));
    }
    SetEffect(h, info, type, id, variant, layer, xa, ya, xb, yb);
    return info;
}

// PARITY: VERIFIED FieldClass::AddEffect(int x5) @ 0x3c7fac..0x3c7ff8 (no caller in 1.2.0); emu_fieldefc
uint64_t AddEffect5(Host &h, int32_t type, int32_t id, int32_t x, int32_t y, int32_t observe) {
    return AddEffect(h, type, id, 1, -1, -1, 0, 0, x, y, 0, 0, observe);
}
// PARITY: VERIFIED FieldClass::AddEffect(int x5, int*, int*, int) @ 0x3c83e8..0x3c843c (two charas); emu_fieldefc
uint64_t AddEffectCC(Host &h, int32_t type, int32_t id, int32_t flags, int32_t variant, int32_t layer, uint64_t a,
                     uint64_t b, int32_t observe) {
    M m(h);
    return AddEffect(h, type, id, flags, variant, layer, m.S32(a + 0x50), m.S32(b + 0x50), m.S32(a + 0x54),
                     Sub(m.S32(a + 0x58), 0x18), m.S32(b + 0x54), Sub(m.S32(b + 0x58), 0x18), observe);
}
// PARITY: VERIFIED FieldClass::AddEffect(int x5, int*, int x3) @ 0x3c843c..0x3c848c (a chara, a point); emu_fieldefc
uint64_t AddEffectCP(Host &h, int32_t type, int32_t id, int32_t flags, int32_t variant, int32_t layer, uint64_t a,
                     int32_t xb, int32_t yb, int32_t observe) {
    M m(h);
    return AddEffect(h, type, id, flags, variant, layer, m.S32(a + 0x50), -1, m.S32(a + 0x54),
                     Sub(m.S32(a + 0x58), 0x18), xb, yb, observe);
}
// PARITY: VERIFIED FieldClass::AddEffect(int x7, int*, int) @ 0x3c848c..0x3c84dc (a point, a chara); emu_fieldefc
uint64_t AddEffectPC(Host &h, int32_t type, int32_t id, int32_t flags, int32_t variant, int32_t layer, int32_t xa,
                     int32_t ya, uint64_t b, int32_t observe) {
    M m(h);
    return AddEffect(h, type, id, flags, variant, layer, -1, m.S32(b + 0x50), xa, ya, m.S32(b + 0x54),
                     Sub(m.S32(b + 0x58), 0x18), observe);
}
// PARITY: VERIFIED FieldClass::AddEffect(int x10) @ 0x3c84dc..0x3c8528 (two points); emu_fieldefc
uint64_t AddEffectPP(Host &h, int32_t type, int32_t id, int32_t flags, int32_t variant, int32_t layer, int32_t xa,
                     int32_t ya, int32_t xb, int32_t yb, int32_t observe) {
    return AddEffect(h, type, id, flags, variant, layer, -1, -1, xa, ya, xb, yb, observe);
}

// PARITY: VERIFIED MoveScript EFFECT @ 0x3d3668..0x3d3740 (+ 0x3d4ff4..0x3d5080, 0x3d54bc..0x3d553c, 0x3d57f0..0x3d58a8)
// / EFFECT_STOP @ 0x3d3740..0x3d377c: line {op, type, id, observe, layer, variant, kind a, s16 a0, s16 a1, kind b,
// s16 b0, s16 b1, flags}: kind 0 the chara of event a0 / b0, else the point (+ half the view - 640 x 384) with the flag
// bits 0x10 << 4 kind / 0x20 << 4 kind; flag 1 waits for trigger 0x10 of the info (kind 15); emu_fieldefc
bool MoveScriptEffect(Host &h, const uint8_t *l, int32_t wait[6]) {
    M m(h);
    if (l[0] == 0x26) {
        if (const uint64_t info = GetEffectInfoOfObserveID(h, l[1])) RemoveEffect(h, info);
        return true;
    }
    if (l[0] != 0x25) return false;
    const int32_t type = l[1], id = l[2], observe = l[3], layer = l[4], variant = l[5], ka = l[6], kb = l[0xb];
    const int32_t a0 = Word(l + 7), a1 = Word(l + 9), b0 = Word(l + 0xc), b1 = Word(l + 0xe);
    const int32_t flags =
        static_cast<int32_t>(0x20u << ((kb << 2) & 31) | 0x10u << ((ka << 2) & 31) | l[0x10]);
    const float ox = (m.F(m.f + 0xc) + -640.0f) * 0.5f, oy = (m.F(m.f + 0x10) + -384.0f) * 0.5f;
    const auto px = [&](int32_t v) { return FToI(ox + IToF(v)); };
    const auto py = [&](int32_t v) { return FToI(oy + IToF(v)); };
    uint64_t info = 0;
    if (ka == 0 && kb == 0) {
        const uint64_t a = h.CharaOfEventID(a0), b = h.CharaOfEventID(b0);
        info = AddEffectCC(h, type, id, flags, variant, layer, a, b, observe);
    } else if (ka == 0) {
        info = AddEffectCP(h, type, id, flags, variant, layer, h.CharaOfEventID(a0), px(b0), py(b1), observe);
    } else if (kb == 0) {
        info = AddEffectPC(h, type, id, flags, variant, layer, px(a0), py(a1), h.CharaOfEventID(b0), observe);
    } else {
        info = AddEffectPP(h, type, id, flags, variant, layer, px(a0), py(a1), px(b0), py(b1), observe);
    }
    if (info && (m.U8(info + 8) & 1)) {
        wait[0] = 1;
        wait[1] = 15;
        wait[2] = m.S32(info + 4);
        wait[3] = 1;
        wait[4] = 0x20100;
        wait[5] = 0;
    }
    return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// The field images

// PARITY: VERIFIED FieldClass::InitResourceInfo @ 0x3aefbc..0x3af0f4 (both tables dropped, the 16 image slots' numbers);
// emu_fieldefc
void InitResourceInfo(Host &h) {
    M m(h);
    m.Wr<int32_t>(m.f + 0xaf8, 0);
    if (const uint64_t a = m.P(m.f + 0xb00)) {
        h.Free(a);
        m.Wr<uint64_t>(m.f + 0xb00, 0);
    }
    const uint64_t b = m.P(m.f + 0xb10);
    m.Wr<int32_t>(m.f + 0xb08, 0);
    if (b) {
        h.Free(b);
        m.Wr<uint64_t>(m.f + 0xb10, 0);
    }
    m.Zero(m.f + 0xb18, 0x100);
    for (int32_t i = 0; i < 16; ++i) m.Wr(m.f + 0xb18 + 0x10 * static_cast<uint64_t>(i), i);
}

// PARITY: VERIFIED FieldClass::LoadResource @ 0x3af0f4..0x3af28c (feanm.dat: one animator per block; feefc.dat: one
// effect per block; an empty block stays Initialize'd); emu_fieldefc
void LoadResource(Host &h) {
    M m(h);
    const uint64_t anm = h.FieldAnimeFile(), efc = h.FieldEffectFile();
    const int32_t na = m.S32(anm);
    m.Wr(m.f + 0xaf8, na);
    if (na >= 1) {
        const uint64_t t = h.Malloc(Mul(na, 0xf0));
        m.Wr(m.f + 0xb00, t);
        for (int32_t i = 0; i < na; ++i) {
            const uint64_t at = anm + 4 + 4 * static_cast<uint64_t>(i);
            uint8_t *a = m.Anm(t + 0xf0 * static_cast<uint64_t>(i));
            if (!a) continue;
            mtx::AnmInitialize(a);
            const int32_t off = m.S32(at);
            if (off >= 1 && m.S32(at + 4) > off) mtx::AnmSetAnimeData(h, a, anm, off);
        }
    }
    const int32_t ne = m.S32(efc);
    m.Wr(m.f + 0xb08, ne);
    if (ne < 1) return;
    const uint64_t t = h.Malloc(Shl(ne, 3));
    m.Wr(m.f + 0xb10, t);
    for (int32_t i = 0; i < ne; ++i) {
        const uint64_t at = efc + 4 + 4 * static_cast<uint64_t>(i);
        const uint64_t e = h.Malloc(static_cast<int32_t>(mtx::kEfcSize));
        const int32_t off = m.S32(at);
        if (uint8_t *p = h.Write(e, mtx::kEfcSize)) mtx::EfcInitialize(p);
        if (off >= 1 && m.S32(at + 4) > off) mtx::EfcSetEffectData(h, e, efc, off);
        m.Wr(t + 8 * static_cast<uint64_t>(i), e);
    }
}

// PARITY: VERIFIED FieldClass::ReleaseResource @ 0x3b0708..0x3b07d8; emu_fieldefc
void ReleaseResource(Host &h) {
    M m(h);
    for (int32_t i = 0; i < m.S32(m.f + 0xaf8); ++i)
        if (uint8_t *a = m.Anm(m.P(m.f + 0xb00) + 0xf0 * static_cast<uint64_t>(i))) mtx::AnmRelease(h, a);
    if (const uint64_t a = m.P(m.f + 0xb00)) {
        h.Free(a);
        m.Wr<uint64_t>(m.f + 0xb00, 0);
    }
    m.Wr<int32_t>(m.f + 0xaf8, 0);
    for (int32_t i = 0; i < m.S32(m.f + 0xb08); ++i) {
        const uint64_t at = m.P(m.f + 0xb10) + 8 * static_cast<uint64_t>(i);
        const uint64_t e = m.P(at);
        if (!e) continue;
        mtx::EfcRelease(h, e);
        h.Free(e);
        m.Wr<uint64_t>(at, 0);
    }
    if (const uint64_t b = m.P(m.f + 0xb10)) {
        h.Free(b);
        m.Wr<uint64_t>(m.f + 0xb10, 0);
    }
    m.Wr<int32_t>(m.f + 0xb08, 0);
}

// PARITY: VERIFIED FieldClass::LoadResourceImage(int, int) @ 0x3bc9ac..0x3bcc58 (the 16 slots F+0xb18: +0 slot, +4
// image, +8 palette, +0xc uses; a loaded image counts another use; -1 when full); emu_fieldefc
int32_t LoadResourceImage(Host &h, int32_t image, int32_t palette) {
    M m(h);
    const uint64_t t = m.f + 0xb18;
    for (uint64_t i = 0; i < 16; ++i) {
        const uint64_t r = t + 0x10 * i;
        if (m.S32(r + 0xc) == 0 || m.S32(r + 4) != image || m.S32(r + 8) != palette) continue;
        m.Wr(r + 0xc, Add(m.S32(r + 0xc), 1));
        return m.S32(r);
    }
    for (uint64_t i = 0; i < 16; ++i) {
        const uint64_t r = t + 0x10 * i;
        if (m.S32(r + 0xc) != 0) continue;
        m.Wr<int32_t>(r + 0xc, 1);
        m.Wr(r + 4, image);
        m.Wr(r + 8, palette);
        h.ReadFieldImage(image, palette, Add(m.S32(r), 0x6f));
        return m.S32(r);
    }
    return -1;
}

// PARITY: VERIFIED FieldClass::LoadBGLayerImage @ 0x3c9d44..0x3c9de4 = LoadFarImage @ 0x3c94d0..0x3c9570 (the image list
// of the field anime [F+0xb00] + anime * 0xf0: GetTexture(slot + 0x6f)); emu_fieldefc
void LoadAnimeImages(Host &h, int32_t anime, int32_t palette) {
    M m(h);
    const uint64_t a = m.P(m.f + 0xb00) + static_cast<uint64_t>(static_cast<int64_t>(anime) * 0xf0);
    for (int32_t i = 0; i < m.S32(a + 0xb0); ++i) {
        const int32_t image = m.S16(m.P(a + 0xb8) + 4 * static_cast<uint64_t>(i) + 2);
        const uint64_t tex = h.GetTexture(Add(LoadResourceImage(h, image, palette), 0x6f));
        if (uint8_t *p = m.Anm(a)) mtx::AnmSetImageList(h, p, i, tex);
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// The background layer anime (F+0xdb48)

// PARITY: VERIFIED FieldClass::InitBGLayerAnime @ 0x3c9cb0..0x3c9d08; emu_fieldefc
void InitBGLayerAnime(Host &h) {
    M m(h);
    m.Wr(m.f + 0xdb60, NewAnime(m));
    m.Zero(m.f + 0xdb68, 0x20);
}
// PARITY: VERIFIED FieldClass::ReleaseBGLayerAnime @ 0x3c9d08..0x3c9d44; emu_fieldefc
void ReleaseBGLayerAnime(Host &h) {
    M m(h);
    DropAnime(m, m.f + 0xdb60);
}
// PARITY: VERIFIED FieldClass::SetBGLayerAnime @ 0x3c9de4..0x3c9e7c (no caller in 1.2.0); emu_fieldefc
void SetBGLayerAnime(Host &h, int32_t i, int32_t anime) {
    M m(h);
    const uint64_t a = m.P(m.f + 0xdb60 + static_cast<uint64_t>(static_cast<int64_t>(i) * 8));
    SetAnime(m, a, anime, i);
    StoreRect(m, a, i, m.f + 0xdb70 + static_cast<uint64_t>(static_cast<int64_t>(i) * 0x20));
}
// PARITY: VERIFIED FieldClass::LoadBGLayerAnime @ 0x3c9e7c..0x3c9f7c; emu_fieldefc
void LoadBGLayerAnime(Host &h, int32_t anime, int32_t palette) {
    M m(h);
    LoadAnimeImages(h, anime, palette);
    const uint64_t a = m.P(m.f + 0xdb60);
    SetAnime(m, a, anime, 0);
    StoreRect(m, a, 0, m.f + 0xdb70);
}
// PARITY: VERIFIED FieldClass::MoveBGLayerAnime @ 0x3c9f7c..0x3c9fdc (the scroll less the map's speed, wrapped at the
// map's size; the anime's step); emu_fieldefc
void MoveBGLayerAnime(Host &h) {
    M m(h);
    const uint64_t d = m.f + 0xdb48, a = m.P(d + 0x18);
    if (!m.U8(d) || !a || !m.P(a + 0xa0)) return;
    const int32_t w = Shl(m.S32(m.f + 0xdc18), 5), hh = Shl(m.S32(m.f + 0xdc1c), 5);
    const int32_t cut = g_canary ? 32 : 0;
    m.Wr(d + 0x38, SMod(Sub(Add(m.S32(d + 0x38), w), m.S32(d + 0xc)), Sub(w, cut)));
    m.Wr(d + 0x3c, SMod(Sub(Add(m.S32(d + 0x3c), hh), m.S32(d + 0x10)), Sub(hh, cut)));
    if (uint8_t *p = m.Anm(a)) mtx::AnmExec(p);
}
// PARITY: VERIFIED FieldClass::DrawBGLayerAnime @ 0x3c9fdc..0x3ca2dc: the anime tiled over the view; each row's column
// range is the view's edges projected at the row's depth; the tile is stretched by one pixel against seams; emu_fieldefc
void DrawBGLayerAnime(Host &h, Gfx &g) {
    M m(h);
    const uint64_t d = m.f + 0xdb48;
    if (!m.U8(d)) return;
    g.SetDepthTest(false);
    const uint64_t a = m.P(d + 0x18);
    if (!a || !m.P(a + 0xa0)) return;
    const int32_t th = m.S32(d + 0x34), tw = m.S32(d + 0x30);
    const float fh = IToF(th), fw = IToF(tw);
    const float oy = m.F(m.f + 0xfc18) + IToF(m.S32(d + 0x3c));
    const float reach = m.F(m.f + 0x10) * 0.5f + fh;
    const int32_t r0 = FToI((oy - reach) / fh), r1 = FToI((oy + reach) / fh);
    if (r0 >= r1) return;
    const float sx = m.F(d + 0x70), sy = m.F(d + 0x74);
    const float kx = sx * IToF(Add(tw, 1)) / fw, ky = sy * IToF(Add(th, 1)) / fh;
    const float ox = m.F(m.f + 0xfc14) + IToF(m.S32(d + 0x38));
    const float row_h = sy * fh;
    for (int32_t r = r0; r != r1; ++r) {
        const float y = (IToF(Mul(r, th)) - oy) * m.F(d + 0x74);
        float top[3] = {0.0f, y, 0.0f}, bottom[3] = {0.0f, row_h + y, 0.0f};
        g.UnProject(top);
        const float ty = top[1];
        g.UnProject(bottom);
        const float by = bottom[1];
        if (ty < 0.0f) continue;
        if (by > IToF(g.GetDestinationHeight())) continue;
        const float at[3] = {0.0f, y, 0.0f};
        float ratio[4] = {};
        g.UnProjectRatio(at, ratio);
        const float left[2] = {0.0f, ty}, right[2] = {m.F(m.f + 0xc), ty};
        const float x0 = g.ProjectX(left, ratio), x1 = g.ProjectX(right, ratio);
        const int32_t c0 = FToI(((ox + x0) - fw) / fw), c1 = FToI(((ox + x1) + fw) / fw);
        if (c0 > c1) continue;
        int32_t x = Mul(tw, c0);
        for (int32_t n = Add(Sub(c1, c0), 1); n != 0; --n, x = Add(x, tw)) {
            const float px = (IToF(x) - ox) * m.F(d + 0x70);
            g.PushMatrix();
            g.Translate(px, y, 0.0f);
            g.Scale(kx, ky, 0.0f, 1.0f);
            m.Wr<uint8_t>(a + 0xb4, 1);
            g.DrawAnime(a);
            m.Wr<uint8_t>(a + 0xb4, 0);
            g.PopMatrix();
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// The far backdrop (F+0xdaf8 / +0xdb00)

// PARITY: VERIFIED FieldClass::InitFar @ 0x3c923c..0x3c92c4; emu_fieldefc
void InitFar(Host &h) {
    M m(h);
    for (uint64_t i = 0; i < 3; ++i) m.Wr(m.f + 0xdb00 + 8 * i, NewAnime(m));
    m.Zero(m.f + 0xdb18, 0x30);
}
// PARITY: VERIFIED FieldClass::ReleaseFar @ 0x3c92c4..0x3c9338; emu_fieldefc
void ReleaseFar(Host &h) {
    M m(h);
    for (uint64_t i = 0; i < 3; ++i) DropAnime(m, m.f + 0xdb00 + 8 * i);
}
// PARITY: VERIFIED FieldClass::GetFarAnime @ 0x3c9338..0x3c9348; emu_fieldefc
uint64_t GetFarAnime(Host &h, int32_t i) {
    M m(h);
    return m.P(m.f + 0xdb00 + static_cast<uint64_t>(static_cast<int64_t>(i) * 8));
}
// PARITY: VERIFIED FieldClass::GetFarAnimeLayerCount @ 0x3c9348..0x3c9364 (the first animator's anime count); emu_fieldefc
int32_t GetFarAnimeLayerCount(Host &h) {
    M m(h);
    const uint64_t a = m.P(m.f + 0xdb00);
    return a ? m.S32(a + 0xa8) : 0;
}
// PARITY: VERIFIED FieldClass::LoadFar @ 0x3c9364..0x3c94d0 (the images, then one animator per anime of the block: the
// back layer 0, the strips 1..); emu_fieldefc
void LoadFar(Host &h, int32_t anime, int32_t palette) {
    M m(h);
    LoadAnimeImages(h, anime, palette);
    const uint64_t a = m.P(m.f + 0xdb00);
    SetAnime(m, a, anime, 0);
    StoreRect(m, a, 0, m.f + 0xdb20);
    for (int32_t i = 1; i < GetFarAnimeLayerCount(h); ++i) SetAnime(m, GetFarAnime(h, i), anime, i);
}
// PARITY: VERIFIED FieldClass::SetFarAnime @ 0x3c9570..0x3c95f8 (no caller in 1.2.0); emu_fieldefc
void SetFarAnime(Host &h, int32_t i, int32_t anime) {
    M m(h);
    const uint64_t a = GetFarAnime(h, i);
    SetAnime(m, a, anime, i);
    if (i == 0) StoreRect(m, a, 0, m.f + 0xdb20);
}
// PARITY: VERIFIED FieldClass::MoveFarAnime @ 0x3c978c..0x3c97dc; emu_fieldefc
void MoveFarAnime(Host &h) {
    M m(h);
    for (int32_t i = 0; i < GetFarAnimeLayerCount(h); ++i)
        if (uint8_t *p = m.Anm(GetFarAnime(h, i))) mtx::AnmExec(p);
}
// PARITY: VERIFIED FieldClass::MoveFar @ 0x3c95f8..0x3c9650; emu_fieldefc
void MoveFar(Host &h) {
    MoveFarScroll(h);
    MoveFarAnime(h);
}

namespace {
// PARITY: VERIFIED one axis of MoveFarScroll @ 0x3c9678..0x3c96b0 (the camera's step since the last tick, across a map
// loop); emu_fieldefc
int32_t FarStep(int32_t cur, int32_t old, int32_t size) {
    const int32_t d = Sub(cur, old), span = Shl(size, 5);
    const int32_t abs = d < 0 ? Sub(0, d) : d;  // cneg (the flags are the subtraction's: see FarStep's caller)
    if (abs <= Sub(span, 0x20)) return d;
    return old < 0 ? Sub(cur, Add(span, old)) : Sub(Add(span, cur), old);
}
}  // namespace

// PARITY: VERIFIED FieldClass::MoveFarScroll @ 0x3c9650..0x3c978c: the camera's steps summed (+0xdb18); strip i's
// offset is the sum modulo its travel (field_constant[0x98] * layers, halved per strip, times the back layer's size;
// twice that downwards); emu_fieldefc
void MoveFarScroll(Host &h) {
    M m(h);
    const uint64_t d = m.f + 0xdb00, a = m.P(d);
    const int32_t n = a ? m.S32(a + 0xa8) : 0;
    if (n < 2) return;
    const uint64_t rec = m.P(m.f + 0xdba8);
    const int32_t x = Add(FarStep(m.S32(rec), m.S32(rec + 0x20), m.S32(m.f + 0xdc18)), m.S32(d + 0x18));
    const int32_t y = Add(FarStep(m.S32(rec + 4), m.S32(rec + 0x24), m.S32(m.f + 0xdc1c)), m.S32(d + 0x1c));
    const int32_t w = m.S32(d + 0x28), hh = m.S32(d + 0x2c);
    int32_t k = Mul(n, h.FieldConstant()[0x98]);
    for (int32_t i = 1; i < n; ++i) {
        if (!g_canary) k = SDiv(k, 2);
        const uint64_t i4 = 4 * static_cast<uint64_t>(i);
        m.Wr(d + 0x30 + i4, SMod(x, Mul(w, k)));
        m.Wr(d + 0x3c + i4, SMod(y, Shl(Mul(k, hh), 1)));
    }
    m.Wr(d + 0x18, x);
    m.Wr(d + 0x1c, y);
}

// PARITY: VERIFIED FieldClass::DrawFar @ 0x3c97dc..0x3c991c (no backdrop: the map colour +0xdc24 over 640 x 384; else
// the back layer at the fine scroll and the strips); emu_fieldefc
void DrawFar(Host &h, Gfx &g) {
    M m(h);
    if (!m.U8(m.f + 0xdaf8)) {
        g.SetColor(m.U32(m.f + 0xdc24));
        g.FillRect(FToI(-m.F(m.f + 0xfc14)), FToI(-m.F(m.f + 0xfc18)), 0x280, 0x180);
        return;
    }
    int32_t k = Mul(GetFarAnimeLayerCount(h), h.FieldConstant()[0x98]);
    for (int32_t i = 0; i < GetFarAnimeLayerCount(h); ++i) {
        const uint64_t a = GetFarAnime(h, i), i4 = 4 * static_cast<uint64_t>(i);
        if (i == 0)
            DrawFarOfBack(h, g, a);
        else
            DrawFarOfFore(h, g, a, m.S32(m.f + 0xdb30 + i4), m.S32(m.f + 0xdb3c + i4), k);
        k = SDiv(k, 2);
    }
}
// PARITY: VERIFIED FieldClass::DrawFarOfBack @ 0x3c991c..0x3c9934; emu_fieldefc
void DrawFarOfBack(Host &h, Gfx &g, uint64_t a) {
    M m(h);
    m.Wr(a + 0x48, -m.F(m.f + 0xfc14));
    m.Wr(a + 0x4c, -m.F(m.f + 0xfc18));
    g.DrawAnime(a);
}
// PARITY: VERIFIED FieldClass::DrawFarOfFore @ 0x3c9934..0x3c9cb0 (the strip's copies on a 3 x 3 grid of the back
// layer's size that touch its 2 x 2 area); emu_fieldefc
void DrawFarOfFore(Host &h, Gfx &g, uint64_t a, int32_t x, int32_t y, int32_t k) {
    M m(h);
    const int32_t w = m.S32(m.f + 0xdb28), hh = m.S32(m.f + 0xdb2c);
    if (w == 0 || hh == 0) return;
    const int32_t ax = SMod(Add(SDiv(x, k), w), w), ay = SMod(Add(SDiv(y, Shl(k, 1)), hh), hh);
    const int32_t w2 = Shl(w, 1), h2 = Shl(hh, 1);
    for (int32_t r = 0; r < 3; ++r) {
        const int32_t py = Add(Sub(ay, hh), Mul(r, hh));
        if (Add(py, hh) < 0 || py >= h2) continue;
        for (int32_t c = 0; c < 3; ++c) {
            const int32_t px = Sub(Mul(c, w), ax);
            if (Add(px, w) < 0 || px >= w2) continue;
            m.Wr(a + 0x48, IToF(px) - m.F(m.f + 0xfc14));
            m.Wr(a + 0x4c, IToF(py) - m.F(m.f + 0xfc18));
            g.DrawAnime(a);
        }
    }
}

}  // namespace ffd::game::fieldefc
