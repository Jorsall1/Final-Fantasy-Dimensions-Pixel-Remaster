// palette_ctrl.cpp -- PaletteCtrlClass (Milestone 106); see palette_ctrl.h.
//
// This software may be modified and distributed under the terms of the MIT license.
// PARITY-FILE: VERIFIED emu_palette (helpers)
#include "game/palette_ctrl.h"

#include <cmath>

#include "game/mtx_anm.h"
#include "game/mtx_efc.h"

namespace ffd::game::pal {

namespace {

int32_t Add(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) + static_cast<uint32_t>(b)); }
int32_t Sub(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) - static_cast<uint32_t>(b)); }
int32_t Mul(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) * static_cast<uint32_t>(b)); }
int32_t SDiv(int32_t a, int32_t d) { return d == 0 ? 0 : d == -1 ? Sub(0, a) : a / d; }
size_t U(int32_t id) { return static_cast<size_t>(id); }
// GetTexture(id) and its +4 word set: the loaded texture, or nullptr.
Tex *Loaded(Host &h, int32_t id) {
    Tex *t = h.GetTexture(id);
    return t && t->name ? t : nullptr;
}
float Level(int32_t v) { return static_cast<float>(v) / 255.f; }
// color4f::FromRGBA, then r, g, b times k.
void Scaled(float *c, int32_t rgba, float k) {
    mtx::Color4fFromRGBA(c, static_cast<uint32_t>(rgba));
    for (int i = 0; i < 3; ++i) c[i] *= k;
}
// The fade of CreatePaletteFade / CreatePaletteEnvColor (the same body).
void Fade(Host &h, int32_t id, int32_t colour, int32_t level) {
    Tex *t = Loaded(h, id);
    if (!t) return;
    const float k = static_cast<float>(level) / -255.f + 1.f;
    float c[4];
    mtx::Color4fFromRGBA(c, static_cast<uint32_t>(colour));
    t->env.mode = kBlend;
    for (int i = 0; i < 4; ++i) t->env.a[i] = std::fmaf(1.f - c[i], k, c[i]);
}

}  // namespace

// PARITY: VERIFIED PaletteCtrlClass::Init @ 0x413b5c (emu_palette): a bare `ret`
void Init(Ctrl &) {}

// PARITY: VERIFIED PaletteCtrlClass::ReadResourceImageForPNG @ 0x413b60..0x413bcc (emu_palette)
void ReadResourceImageForPNG(Ctrl &c, Host &h, const char *name, int32_t id) {
    DisposeImage(c, h, id);
    h.Memory(11);
    if (h.GetTexture(id)) h.LoadTexture(id, name, false);
    h.Memory(-1);
}

// PARITY: VERIFIED PaletteCtrlClass::DisposeImage @ 0x413bcc..0x413c44 (emu_palette): a loaded texture released, the
// record's defaults
void DisposeImage(Ctrl &c, Host &h, int32_t id) {
    if (Loaded(h, id)) h.TexRelease(id);
    c.w[U(id)] = Work{};
}

// PARITY: VERIFIED PaletteCtrlClass::ReadResourceImageForICP @ 0x413c44..0x413cc0 (emu_palette)
void ReadResourceImageForICP(Ctrl &c, Host &h, const char *name, int32_t id) {
    DisposeImage(c, h, id);
    h.Memory(11);
    if (h.GetTexture(id)) {
        h.LoadTexture(id, name, true);
        h.DbgFilter(id);
    }
    h.Memory(-1);
}

// PARITY: VERIFIED PaletteCtrlClass::InitPalChgWork @ 0x413cc0..0x413d04 (emu_palette)
void InitPalChgWork(Ctrl &c, int32_t id) { c.w[U(id)] = Work{}; }

// PARITY: VERIFIED PaletteCtrlClass::PaletteSync @ 0x413d04..0x413dd4 (emu_palette): every running change (bit 0, not
// paused) of a loaded texture: after `len` ticks the last repetition ends it and shows its colours unless +0x14 is set;
// an earlier one turns +0x14 over.
void PaletteSync(Ctrl &c, Host &h) {
    for (int32_t i = 0; i < kSlots; ++i) {
        Work &w = c.w[U(i)];
        if ((w.flags & 5) != 1) continue;
        Tex *t = Loaded(h, i);
        if (!t) continue;
        w.age = Add(w.age, 1);
        if (w.age < w.len) continue;
        if (w.reps == 1) {
            w.flags &= ~1;
            if (w.phase == 0) t->env = w.env[2];
            continue;
        }
        w.age = 0;
        w.phase ^= 1;
        if (w.reps != 0) w.reps = Sub(w.reps, 1);
    }
}

// PARITY: VERIFIED PaletteCtrlClass::IsPaletteChange @ 0x413dd4..0x413df4 (emu_palette)
bool IsPaletteChange(const Ctrl &c, int32_t id) { return (c.w[U(id)].flags & 5) == 1; }

// PARITY: VERIFIED PaletteCtrlClass::SetPaletteChange @ 0x413df4..0x413f70 (table 0x31a0fb; emu_palette): the new
// colours by mode: -1 the original's (always shown), 0..4 colour * texel, 7 the colour alone, 5 / 6 / other as they are; with ticks
// the change waits (PaletteSync shows it), without it shows at once.
void SetPaletteChange(Ctrl &c, Host &h, int32_t id, int32_t mode, int32_t colour, int32_t ticks, int32_t reps, bool apply) {
    Tex *t = Loaded(h, id);
    if (!t) return;
    Work &w = c.w[U(id)];
    Env &e = w.env[2];
    if (mode == -1) {
        e = Env{};
        apply = true;  // 0x413f2c
    } else if (mode >= 0 && mode <= 4) {
        e = Env{};
        e.mode = kBlend;
        mtx::Color4fFromRGBA(e.a, static_cast<uint32_t>(colour));
    } else if (mode == 7) {
        e.mode = kBlend;
        mtx::Color4fFromRGBA(e.a, static_cast<uint32_t>(colour));
        mtx::Color4fFromRGBA(e.b, static_cast<uint32_t>(colour));
    }
    if (ticks >= 1) {
        w.age = 0;
        w.len = ticks;
        w.reps = reps;
        w.flags |= 1;
        w.phase = apply ? 0 : 1;
    } else {
        t->env = e;
    }
}

// PARITY: VERIFIED PaletteCtrlClass::SyncTextureColor @ 0x413f70..0x413fc4 (emu_palette)
void SyncTextureColor(Ctrl &c, Host &h, int32_t id) {
    if (Tex *t = Loaded(h, id)) t->env = c.w[U(id)].env[2];
}

// PARITY: VERIFIED PaletteCtrlClass::GetPaletteTime @ 0x413fc4..0x414008 (emu_palette): the ticks left
int32_t GetPaletteTime(const Ctrl &c, int32_t id) {
    const Work &w = c.w[U(id)];
    if (!(w.flags & 1) || w.reps == 0) return 0;
    return Add(Mul(w.len, w.reps), Sub(w.len, w.age));
}

// PARITY: VERIFIED PaletteCtrlClass::ChangeOriginalPalette @ 0x414008 (emu_palette): a bare `ret`
void ChangeOriginalPalette(Ctrl &, int32_t) {}

// PARITY: VERIFIED PaletteCtrlClass::PausePaletteChange @ 0x41400c..0x414024 (emu_palette)
void PausePaletteChange(Ctrl &c, int32_t id) { c.w[U(id)].flags |= 4; }

// PARITY: VERIFIED PaletteCtrlClass::RestartPaletteChange @ 0x414024..0x41403c (emu_palette)
void RestartPaletteChange(Ctrl &c, int32_t id) { c.w[U(id)].flags &= ~4; }

// PARITY: VERIFIED PaletteCtrlClass::ResetPaletteChange @ 0x41403c..0x414078 (emu_palette): a running change ends at
// the next PaletteSync
void ResetPaletteChange(Ctrl &c, int32_t id) {
    Work &w = c.w[U(id)];
    if (!(w.flags & 1)) return;
    w.flags &= ~4;
    w.reps = 1;
    w.age = Sub(w.len, 1);
}

// PARITY: VERIFIED PaletteCtrlClass::FlushPalette @ 0x414078 (emu_palette): a bare `ret`
void FlushPalette(Ctrl &, int32_t) {}

// PARITY: VERIFIED PaletteCtrlClass::SetOriginalPalette @ 0x41407c..0x4140fc (emu_palette): a loaded texture's own
// colours, the record's defaults
void SetOriginalPalette(Ctrl &c, Host &h, int32_t id) {
    Tex *t = Loaded(h, id);
    if (!t) return;
    t->env = Env{};
    c.w[U(id)] = Work{};
}

// PARITY: VERIFIED PaletteCtrlClass::GetPaletteWork @ 0x4140fc..0x41414c (emu_palette)
Env *GetPaletteWork(Ctrl &c, int32_t type, int32_t id) {
    Work &w = c.w[U(id)];
    return type == 0 ? &w.env[1] : type == 2 ? &w.env[0] : type == 1 ? &w.env[2] : nullptr;
}

// PARITY: VERIFIED PaletteCtrlClass::CreatePaletteFade @ 0x41414c..0x4141f8 (emu_palette): colour A moves from white
// toward the colour by level / 255
void CreatePaletteFade(Host &h, int32_t id, int32_t, int32_t colour, int32_t level) { Fade(h, id, colour, level); }

// PARITY: VERIFIED PaletteCtrlClass::CreatePaletteMono @ 0x4141f8..0x414200 (emu_palette): only GetTexture(id)
void CreatePaletteMono(Host &h, int32_t id, int32_t, int32_t, int32_t) { h.GetTexture(id); }

// PARITY: VERIFIED PaletteCtrlClass::CreatePaletteEnvColor @ 0x414200..0x4142ac (emu_palette)
void CreatePaletteEnvColor(Host &h, int32_t id, int32_t, int32_t colour, int32_t level) { Fade(h, id, colour, level); }

// PARITY: VERIFIED PaletteCtrlClass::SetPaletteColor @ 0x4142ac..0x4143f8 (emu_palette; a type outside 0..2 writes
// through a null pointer in the original): the record's state of the type and the texture take both colours, each at
// its level; type 1's environment becomes GL_BLEND whatever the type.
void SetPaletteColor(Ctrl &c, Host &h, int32_t id, int32_t type, int32_t colour_a, int32_t level_a, int32_t colour_b,
                     int32_t level_b) {
    Tex *t = Loaded(h, id);
    Env *e = t ? GetPaletteWork(c, type, id) : nullptr;
    if (!e) return;
    c.w[U(id)].env[2].mode = kBlend;
    Scaled(e->a, colour_a, Level(level_a));
    Scaled(e->b, colour_b, Level(level_b));
    t->env.mode = kBlend;
    for (int i = 0; i < 4; ++i) {
        t->env.a[i] = e->a[i];
        t->env.b[i] = e->b[i];
    }
}

// PARITY: VERIFIED PaletteCtrlClass::CreatePaletteChange @ 0x4143f8 (emu_palette): a bare `ret`
void CreatePaletteChange(Ctrl &, int32_t, int32_t) {}

// PARITY: VERIFIED PaletteCtrlClass::SetPaletteRotate @ 0x4143fc..0x414404 (emu_palette): only GetTexture(id)
void SetPaletteRotate(Host &h, int32_t id, int32_t) { h.GetTexture(id); }

// PARITY: VERIFIED PaletteCtrlClass::IsPaletteEventExec @ 0x414404..0x41441c (emu_palette)
bool IsPaletteEventExec(const Ctrl &c, int32_t id) { return c.w[U(id)].event != 0; }

// PARITY: VERIFIED PaletteCtrlClass::SetPaletteEventAll @ 0x41441c..0x4144ec (emu_palette): the event toward both
// colours, each at its level
void SetPaletteEventAll(Ctrl &c, int32_t id, int32_t mode, int32_t colour_a, int32_t level_a, int32_t colour_b,
                        int32_t level_b, int32_t len, bool back, int32_t delay) {
    Work &w = c.w[U(id)];
    w.env[2].mode = kBlend;
    w.event = mode;
    Scaled(w.env[2].a, colour_a, Level(level_a));
    Scaled(w.env[2].b, colour_b, Level(level_b));
    w.age = 0;
    w.len = len;
    w.phase = back ? 1 : 0;
    w.delay = delay;
}

// PARITY: VERIFIED PaletteCtrlClass::SetPaletteEvent @ 0x4144ec..0x414614 (emu_palette): the event toward
// A = min(1, (colour * level + 1) / 2), B = colour * 0.4
void SetPaletteEvent(Ctrl &c, int32_t id, int32_t mode, int32_t colour, int32_t level, int32_t len, bool back,
                     int32_t delay) {
    Work &w = c.w[U(id)];
    const float k = Level(level);
    float v[4];
    mtx::Color4fFromRGBA(v, static_cast<uint32_t>(colour));
    Env &e = w.env[2];
    e.mode = kBlend;
    w.event = mode;
    for (int i = 0; i < 3; ++i) {
        e.a[i] = mtx::MathMinF(1.f, std::fmaf(v[i], k, 1.f) * 0.5f);
        e.b[i] = v[i] * 0.4f;
    }
    e.a[3] = v[3];
    e.b[3] = 1.f;
    w.age = 0;
    w.len = len;
    w.phase = back ? 1 : 0;
    w.delay = delay;
}

// PARITY: VERIFIED PaletteCtrlClass::ResetPaletteEvent @ 0x414614..0x414630 (emu_palette)
void ResetPaletteEvent(Ctrl &c, int32_t id) {
    Work &w = c.w[U(id)];
    w.event = w.age = w.len = w.phase = w.delay = 0;
}

// PARITY: VERIFIED PaletteCtrlClass::PaletteExec @ 0x414630..0x4147b0 (emu_palette): every event one tick on: its delay,
// then the texture between type 0's and type 1's colours at age * 255 / len (modes 1 / 2); mode 2 turns back at the
// end, another mode ends (the texture keeps the last colours).
void PaletteExec(Ctrl &c, Host &h) {
    for (int32_t i = 0; i < kSlots; ++i) {
        Work &w = c.w[U(i)];
        const int32_t mode = w.event;
        if (mode == 0) continue;
        if (w.delay >= 1) {
            w.delay = Sub(w.delay, 1);
            continue;
        }
        int32_t k = 0xff;
        if (w.len >= 1) {
            const int32_t q = SDiv(Mul(w.age, 0xff), w.len);
            k = w.phase == 0 ? q : Sub(0xff, q);
        }
        if (mode == 1 || mode == 2) {
            if (Tex *t = Loaded(h, i)) {
                const float f = Level(k);
                const Env &from = w.env[1], &to = w.env[2];
                t->env.mode = kBlend;
                for (int j = 0; j < 4; ++j) {
                    t->env.a[j] = std::fmaf(to.a[j] - from.a[j], f, from.a[j]);
                    t->env.b[j] = std::fmaf(to.b[j] - from.b[j], f, from.b[j]);
                }
            }
        }
        if (w.len < 1) continue;
        const int32_t age = w.age;
        w.age = Add(age, 1);
        if (age < w.len) continue;  // (the tick at age == len shows the end colours)
        if (mode == 2) {
            w.age = 0;
            w.phase = w.phase == 0 ? 1 : 0;
        } else {
            w.event = w.age = w.len = w.phase = w.delay = 0;
        }
    }
}

}  // namespace ffd::game::pal
