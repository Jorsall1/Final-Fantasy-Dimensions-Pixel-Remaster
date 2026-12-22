// palette_live.h -- the verified PaletteCtrlClass (game/palette_ctrl.h) for the live game: the work records, the colour
// words of the texture slots, and what the renderer draws a slot with, blended between two ticks while a fade runs.
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "game/palette_ctrl.h"
#include "render/gles1_renderer.h"

namespace ffd::game {

// PARITY: GLUE-ADAPTER the texture slots' colour words (GetTexture(id)) for the verified PaletteCtrlClass
struct PaletteLive final : pal::Host {
    pal::Ctrl c;
    std::array<pal::Tex, pal::kSlots> tex, prev;
    static bool In(int32_t id) { return id >= 0 && id < pal::kSlots; }
    pal::Tex *GetTexture(int32_t id) override { return In(id) ? &tex[static_cast<size_t>(id)] : nullptr; }
    void TexRelease(int32_t id) override {
        if (In(id)) tex[static_cast<size_t>(id)] = prev[static_cast<size_t>(id)] = pal::Tex{};
    }
    // ReadResourceImageForICP(name, id): the record's defaults, then the slot holds a texture.
    void Loaded(int32_t id) {
        if (!In(id)) return;
        pal::DisposeImage(c, *this, id);
        TexRelease(id);
        tex[static_cast<size_t>(id)].name = prev[static_cast<size_t>(id)].name = 1;
    }
    // FieldClass::LoadChipImage's LoadTextureFromICPFile: only the texture's own colours, the record stays.
    void LoadedPlain(int32_t id) {
        TexRelease(id);
        if (In(id)) tex[static_cast<size_t>(id)].name = prev[static_cast<size_t>(id)].name = 1;
    }
    void Dispose(int32_t id) {
        if (In(id)) pal::DisposeImage(c, *this, id);
    }
    // GameClass's records start zeroed: each takes the defaults when its slot first loads or is disposed of.
    PaletteLive() { std::memset(static_cast<void *>(c.w.data()), 0, sizeof c.w); }
    void Clear() {
        std::memset(static_cast<void *>(c.w.data()), 0, sizeof c.w);
        tex.fill({});
        prev.fill({});
    }
    void StepPrev() { prev = tex; }
    // BindTexture's colours of a slot (GL_MODULATE = B black). A running fade is drawn between its last two ticks (B6);
    // a PALETTE change shows at once, as in the original.
    render::TexColors At(int32_t id, float alpha) const {
        render::TexColors o;
        // (T89 (b), Milestone 180) FFD_T89B_CANARY=palette: the slots' colours not drawn -> block t89b's palette check fails
        static const bool canary = [] { const char *e = std::getenv("FFD_T89B_CANARY"); return e && !std::strcmp(e, "palette"); }();
        if (!In(id) || canary) return o;
        const size_t i = static_cast<size_t>(id);
        const pal::Env &e = tex[i].env, &p = prev[i].env;
        const float t = c.w[i].event != 0 && prev[i].name ? alpha : 1.f;
        const auto mix = [&](const float *a, const float *b, bool blend_b) {
            return blend_b ? std::array<float, 4>{a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t,
                                                  a[2] + (b[2] - a[2]) * t, a[3] + (b[3] - a[3]) * t}
                           : std::array<float, 4>{0.f, 0.f, 0.f, 1.f};
        };
        const std::array<float, 4> a = mix(p.a, e.a, true);
        const std::array<float, 4> b = mix(p.b, e.b, e.mode == pal::kBlend);
        o.a = {a[0], a[1], a[2], a[3]};
        o.b = {b[0], b[1], b[2], b[3]};
        return o;
    }
    // The trace's text (tools/parity/emu_ticks.py, emu_fieldtick.py): every slot whose work record or texture colours
    // differ from the defaults, as " slot:<crc of the record>.<crc of the colours>".
    // PARITY: ENHANCEMENT test tooling (observer)
    std::string TraceText(int32_t first) const {
        const auto crc = [](const void *v, size_t n) {
            const uint8_t *p = static_cast<const uint8_t *>(v);
            uint32_t x = ~0u;
            for (size_t i = 0; i < n; ++i) {
                x ^= p[i];
                for (int k = 0; k < 8; ++k) x = (x >> 1) ^ (0xEDB88320u & (0u - (x & 1u)));
            }
            return ~x;
        };
        const pal::Work w0{};
        const pal::Env e0{};
        std::string out;
        for (int32_t i = first; i < pal::kSlots; ++i) {
            const pal::Work &w = c.w[static_cast<size_t>(i)];
            const pal::Env &e = tex[static_cast<size_t>(i)].env;
            static const pal::Work zero = [] {
                pal::Work z;
                std::memset(static_cast<void *>(&z), 0, sizeof z);
                return z;
            }();
            const bool fresh = std::memcmp(&w, &zero, sizeof w) == 0 || std::memcmp(&w, &w0, sizeof w) == 0;
            if (fresh && std::memcmp(&e, &e0, sizeof e) == 0) continue;
            char b[48];
            std::snprintf(b, sizeof b, " %d:%08x.%08x", i, crc(fresh ? &w0 : &w, sizeof w), crc(&e, sizeof e));
            out += b;
        }
        return out;
    }
};

// Draws with a slot's colours while it lives.
// PARITY: GLUE-ADAPTER
struct TexColorScope {
    explicit TexColorScope(const render::TexColors &c) { render::SetTexColors(c); }
    ~TexColorScope() { render::SetTexColors({}); }
    TexColorScope(const TexColorScope &) = delete;
    TexColorScope &operator=(const TexColorScope &) = delete;
};

}  // namespace ffd::game
