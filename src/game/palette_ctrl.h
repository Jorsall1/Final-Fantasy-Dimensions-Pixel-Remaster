// palette_ctrl.h -- PaletteCtrlClass (GameClass+0x180, Milestone 106): the colour change of every texture slot, and
// BattleClass's users of it (game/battle_palette.cpp).
//
// 512 work records of 0x88 bytes, one per texture slot (GetTexture(id)), and the colour words of the slots' MtxTexture
// (+0x14 the texture environment, +0x18 / +0x28 two colours). MtxGraphics3D::BindTexture @ 0x3723ac draws with them:
// GL_MODULATE: texel * colour A; GL_BLEND: colour A * texel + colour B * (1 - texel) (A = GL_TEXTURE_ENV_COLOR times
// the draw colour, B = the primary colour). So B is the floor the dark texels rise to and A what the light ones keep.
//
// Two mechanisms share a record: the PALETTE change (SetPaletteChange / PaletteSync: the new colours appear at once
// after `len` ticks -- no gradual fade) and the event (SetPaletteEvent(All) / PaletteExec: a fade from type 0's
// colours to type 1's, once or back and forth).
//
// Verified 1:1 against libjniproxy.so under unicorn (tools/parity/emu_palette.py):
//   PaletteCtrlClass::Init / ReadResourceImageForPNG        @ 0x413b5c / 0x413b60..0x413bcc
//   DisposeImage / ReadResourceImageForICP                  @ 0x413bcc..0x413c44 / 0x413c44..0x413cc0
//   InitPalChgWork / PaletteSync / IsPaletteChange          @ 0x413cc0 / 0x413d04..0x413dd4 / 0x413dd4
//   SetPaletteChange(int x 5, bool)                         @ 0x413df4..0x413f70
//   SyncTextureColor / GetPaletteTime                       @ 0x413f70..0x413fc4 / 0x413fc4..0x414008
//   ChangeOriginalPalette / PausePaletteChange / Restart..  @ 0x414008 / 0x41400c / 0x414024
//   ResetPaletteChange / FlushPalette / SetOriginalPalette  @ 0x41403c / 0x414078 / 0x41407c..0x4140fc
//   GetPaletteWork / CreatePaletteFade / Mono / EnvColor    @ 0x4140fc / 0x41414c / 0x4141f8 / 0x414200..0x4142ac
//   SetPaletteColor / CreatePaletteChange / SetPaletteRotate @ 0x4142ac..0x4143f8 / 0x4143f8 / 0x4143fc
//   IsPaletteEventExec / SetPaletteEventAll                 @ 0x414404 / 0x41441c..0x4144ec
//   SetPaletteEvent / ResetPaletteEvent / PaletteExec       @ 0x4144ec..0x414614 / 0x414614 / 0x414630..0x4147b0
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <array>
#include <cstdint>

namespace ffd::game::pal {

constexpr int32_t kSlots = 0x200;
constexpr int32_t kModulate = 0x2100, kBlend = 0xbe2;  // GL_MODULATE, GL_BLEND

// A texture environment and its two colours (RGBA floats): the 0x24-byte state of a work record and of a texture.
struct Env {
    int32_t mode = kModulate;
    float a[4] = {1.f, 1.f, 1.f, 1.f};
    float b[4] = {0.f, 0.f, 0.f, 1.f};
};

// One work record (0x88 bytes, the original's layout).
struct Work {
    int32_t flags = 0;  // +0x00: bit 0 a change runs, bit 2 it is paused
    int32_t event = 0;  // +0x04: 0 none, 1 a fade once, 2 back and forth
    int32_t age = 0;    // +0x08
    int32_t len = 0;    // +0x0c
    int32_t reps = 0;   // +0x10: the change's repetitions left (0: without end)
    int32_t phase = 0;  // +0x14: the change: 1 nothing to show at the end; the event: 1 from type 1 to type 0
    int32_t delay = 0;  // +0x18: ticks before the event starts
    Env env[3];         // +0x1c (type 2), +0x40 (type 0: the event's start), +0x64 (type 1: its end, the change's colours)
};
static_assert(sizeof(Work) == 0x88);

// The MtxTexture words the class reads and writes.
struct Tex {
    int32_t name = 0;  // +0x04: the GL texture, 0 = not loaded
    Env env;           // +0x14
};

class Host {
public:
    virtual ~Host() = default;
    // GetTexture(id): nullptr outside the manager's table.
    virtual Tex *GetTexture(int32_t id) = 0;
    virtual void TexRelease(int32_t /*id*/) {}                          // MtxTexture::Release (resets the record)
    virtual void LoadTexture(int32_t /*id*/, const char * /*name*/, bool /*icp*/) {}  // LoadTextureFromICP / PNGFile
    virtual void Memory(int32_t /*list: 11 set, -1 reset*/) {}          // App::set / resetMemoryListType
    virtual void DbgFilter(int32_t /*id*/) {}                           // GameClass::SetDbgTextureFilter
};

struct Ctrl {
    std::array<Work, kSlots> w;
};

void Init(Ctrl &c);
void ReadResourceImageForPNG(Ctrl &c, Host &h, const char *name, int32_t id);
void DisposeImage(Ctrl &c, Host &h, int32_t id);
void ReadResourceImageForICP(Ctrl &c, Host &h, const char *name, int32_t id);
void InitPalChgWork(Ctrl &c, int32_t id);
void PaletteSync(Ctrl &c, Host &h);
bool IsPaletteChange(const Ctrl &c, int32_t id);
void SetPaletteChange(Ctrl &c, Host &h, int32_t id, int32_t mode, int32_t colour, int32_t ticks, int32_t reps, bool apply);
void SyncTextureColor(Ctrl &c, Host &h, int32_t id);
int32_t GetPaletteTime(const Ctrl &c, int32_t id);
void ChangeOriginalPalette(Ctrl &c, int32_t id);
void PausePaletteChange(Ctrl &c, int32_t id);
void RestartPaletteChange(Ctrl &c, int32_t id);
void ResetPaletteChange(Ctrl &c, int32_t id);
void FlushPalette(Ctrl &c, int32_t id);
void SetOriginalPalette(Ctrl &c, Host &h, int32_t id);
// The record's state of type 0 / 1 / 2, nullptr for another type.
Env *GetPaletteWork(Ctrl &c, int32_t type, int32_t id);
void CreatePaletteFade(Host &h, int32_t id, int32_t unused, int32_t colour, int32_t level);
void CreatePaletteMono(Host &h, int32_t id, int32_t, int32_t, int32_t);
void CreatePaletteEnvColor(Host &h, int32_t id, int32_t unused, int32_t colour, int32_t level);
void SetPaletteColor(Ctrl &c, Host &h, int32_t id, int32_t type, int32_t colour_a, int32_t level_a, int32_t colour_b,
                     int32_t level_b);
void CreatePaletteChange(Ctrl &c, int32_t, int32_t);
void SetPaletteRotate(Host &h, int32_t id, int32_t);
bool IsPaletteEventExec(const Ctrl &c, int32_t id);
void SetPaletteEventAll(Ctrl &c, int32_t id, int32_t mode, int32_t colour_a, int32_t level_a, int32_t colour_b,
                        int32_t level_b, int32_t len, bool back, int32_t delay);
void SetPaletteEvent(Ctrl &c, int32_t id, int32_t mode, int32_t colour, int32_t level, int32_t len, bool back,
                     int32_t delay);
void ResetPaletteEvent(Ctrl &c, int32_t id);
void PaletteExec(Ctrl &c, Host &h);

}  // namespace ffd::game::pal
