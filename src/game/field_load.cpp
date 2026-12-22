// field_load.cpp -- see field_load.h.
//
// This software may be modified and distributed under the terms of the MIT license.
#include "game/field_load.h"

#include <algorithm>

namespace ffd::game::fieldload {

bool g_canary = false;

namespace {
// PARITY: GLUE-ADAPTER big-endian s16 (GetBuffToWord / RomReadShortBig)
int32_t Word(const uint8_t *p) { return static_cast<int16_t>(p[0] << 8 | p[1]); }
// PARITY: GLUE-ADAPTER little-endian s32
int32_t Le32(const uint8_t *p) {
    return static_cast<int32_t>(static_cast<uint32_t>(p[0]) | static_cast<uint32_t>(p[1]) << 8 |
                                static_cast<uint32_t>(p[2]) << 16 | static_cast<uint32_t>(p[3]) << 24);
}
}  // namespace

// PARITY: VERIFIED FieldClass::LoadChipImage @ 0x3bb5e0..0x3bb768 (the same image still loaded: nothing; -1: the slot
// is emptied; a missing palette falls back to palette 0's file); emu_fieldefc
void LoadChipImage(ChipHost &h, ChipImage &c, int32_t slot, int32_t image, int32_t palette) {
    if (c.image == image && c.palette == palette && c.disposed == 0) return;
    if (image == -1) {
        c.image = -1;
        return;
    }
    c.image = image;
    c.palette = palette;
    c.disposed = 0;
    h.LoadTexture(slot, image, palette, !h.FileExists(image, palette));
}

// PARITY: VERIFIED FieldClass::LoadChipAttribute @ 0x3bb8e8..0x3bba68: per chip a big-endian u32 and u24: {slot << 8 |
// i, pass bits 0..7, flags (22..0 of the u24), bits 8 (1), 9 (3), 11 (15), 15 (7), the battle background 18 (63) and its
// variant 24 (15), the terrain 28, the u24's bit 23}; then u8, u8 (& 0x1f, >> 5 & 3); emu_fieldefc
void LoadChipAttribute(const uint8_t *capk, int32_t slot, int32_t block, std::vector<ChipAttr> &out,
                       std::array<int32_t, 4> &tail) {
    const uint8_t *p = capk + Le32(capk + 4 + 4 * block);
    const int32_t n = Word(p);
    p += 2;
    out.clear();
    for (int32_t i = 0; i < n; ++i, p += 7) {
        const uint32_t v = static_cast<uint32_t>(p[0]) << 24 | static_cast<uint32_t>(p[1]) << 16 |
                           static_cast<uint32_t>(p[2]) << 8 | p[3];
        const uint32_t x = static_cast<uint32_t>(p[4]) << 16 | static_cast<uint32_t>(p[5]) << 8 | p[6];
        ChipAttr a;
        const auto s = [](uint32_t u) { return static_cast<int32_t>(u); };
        a.w = {s((static_cast<uint32_t>(slot) << 8) + static_cast<uint32_t>(i)), s(v & 0xff), s(x & 0x7fffff),
               s(v >> 8 & 1), s(v >> 9 & 3), s(v >> 11 & 15), s(v >> 15 & 7), s(v >> 18 & 63), s(v >> 24 & 15),
               s(v >> 28), s(x >> 23 & 1)};
        out.push_back(a);
    }
    tail = {p[0], p[1] & 0x1f, p[1] >> 5 & 3, n};
}

// PARITY: VERIFIED FieldClass::LoadEncountData @ 0x3bb768..0x3bb8d8 ({s16 formation, u8 weight, u8 x, y, w, h}, the
// corners clamped with MATH_MAX(v, 0) then MATH_MIN(v, size - 1)); emu_fieldefc
void LoadEncountData(const uint8_t *map, int32_t off, int32_t count, int32_t map_w, int32_t map_h,
                     std::vector<std::array<int32_t, 6>> &out) {
    out.clear();
    const auto fit = [](int32_t v, int32_t size) { return std::min(std::max(v, 0), size - 1); };
    for (int32_t i = 0; i < count; ++i, off += 7) {
        const uint8_t *p = map + off;
        const int32_t x0 = fit(p[3], map_w), y0 = fit(p[4], map_h);
        out.push_back({Word(p), p[2], x0, y0, fit(p[5] + x0 - (g_canary ? 0 : 1), map_w), fit(p[6] + y0 - 1, map_h)});
    }
}

// PARITY: VERIFIED BattleClass::InitAppearEnemy @ 0x382418..0x382448; emu_fieldefc
void InitAppearEnemy(Encount &e) {
    e.count = 0;
    for (auto &r : e.enemy) r.fill(-1);
}

// PARITY: VERIFIED BattleClass::LoadFormation @ 0x3aba3c..0x3abcd0 (the scenario's u16 offsets; {u8 auto off, s16 script,
// u8 n, n x {s16 monster, x, y, u8 flags}, u8 guests, {u8 slot, u8 member, s16} x max(n, 1) when not 0}); emu_fieldefc
void LoadFormation(Encount &e, const uint8_t *form, int32_t scenario, int32_t id, int32_t party_count) {
    InitAppearEnemy(e);
    e.formation = id;
    const uint8_t *sub = form + Le32(form + 4 + 4 * scenario);
    const int32_t off = Word(sub + 2 * id);
    if (off == 0) return;
    const uint8_t *p = sub + off;
    if (*p++) e.auto_off = true;
    e.script = Word(p);
    p += 2;
    for (int32_t n = *p++; n != 0; --n, p += 7) {
        if (e.count > 7) continue;
        e.enemy[static_cast<size_t>(e.count)] = {Word(p), Word(p + 2), Word(p + 4), p[6]};
        ++e.count;
    }
    const int32_t g = *p++;
    if (g == 0) return;
    e.guests = true;
    e.guest.assign(static_cast<size_t>(party_count), {-1, 0});
    for (int32_t n = g; n != 0; --n, p += 4)
        if (p[0] < party_count) e.guest[p[0]] = {p[1], Word(p + 2)};
}

// PARITY: VERIFIED FieldClass::ScriptEncount @ 0x3bcd6c..0x3bd00c: seven references: the formation, the background and
// its palette, the surprise type (1..3 -> the bits 1 / 2 / 4 @ 0x318f94), the battle BGM, the field BGM (the same: it
// keeps playing), flags (bit 0 clear: no surprise rolls 0x10; bit 1: losing is no game over); emu_fieldefc
void ScriptEncount(EncountHost &h, const uint8_t *line, Encount &e, std::array<int32_t, 9> &work) {
    e.w[4] = 0;
    e.w[9] = 0;
    work.fill(0);
    for (size_t i = 0; i < 7; ++i) work[i] = h.ReferenceIndex(line[1 + 3 * i] != 0, Word(line + 2 + 3 * i));
    e.w[1] = work[1];
    e.w[2] = work[2];
    e.w[3] = work[4];
    if (!(work[6] & 1)) e.w[9] |= 0x10;
    if ((work[6] & 2) && !g_canary) e.w[4] |= 2;
    if (work[4] == work[5]) e.w[4] |= 4;
    if (h.ReferenceBattle(0, 0, 2) == 1) {
        e.w[9] |= 8;
        e.w[4] |= 8;
    }
    e.w[5] = e.w[6] = 0;
    e.w[0] = work[0];
    if (work[3] >= 1 && work[3] <= 3) e.w[9] |= 1 << (work[3] - 1);
    InitAppearEnemy(e);
    h.LoadFormation(e, e.w[0]);
}

// PARITY: VERIFIED FieldClass::SetMapChange @ 0x3afde4..0x3aff88: LoadMap's arguments, the main mode 3 (with a wipe, or
// at once), the field mode 0x10000 + kind (0 select, 1 load, 2 continue, 3 reload); emu_fieldefc
void SetMapChange(MapChangeHost &h, MapChange &m, int32_t kind, int32_t map, int32_t layer, int32_t x, int32_t y,
                  int32_t dir, bool keep, bool wipe) {
    m.w = {map, layer, x, y, dir, keep != g_canary ? 1 : 0};
    if (!h.ModeCheck(3)) {
        if (wipe)
            h.SetWipe(3, 0, 3);
        else
            h.ModeChange(3);
    }
    m.mode = static_cast<int32_t>(static_cast<uint32_t>(kind) + 0x10000u);
    m.param = 0;
}
// PARITY: VERIFIED FieldClass::SetMapChangeSelect(int, bool) @ 0x3afd50..0x3afd90 = FieldMapStart @ 0x3afd10; emu_fieldefc
void SetMapChangeSelect(MapChangeHost &h, MapChange &m, int32_t map, bool wipe) {
    SetMapChange(h, m, 0, map, -1, 0, 0, 0, false, wipe);
}
// PARITY: VERIFIED FieldClass::SetMapChangeSelect(int x5) @ 0x3b1994..0x3b19d0; emu_fieldefc
void SetMapChangeSelect(MapChangeHost &h, MapChange &m, int32_t map, int32_t layer, int32_t x, int32_t y, int32_t dir) {
    SetMapChange(h, m, 0, map, layer, x, y, dir, false, false);
}
// PARITY: VERIFIED FieldClass::SetMapChangeLoad @ 0x3b19d0..0x3b1a0c; emu_fieldefc
void SetMapChangeLoad(MapChangeHost &h, MapChange &m, int32_t map, int32_t layer, int32_t x, int32_t y, int32_t dir) {
    SetMapChange(h, m, 1, map, layer, x, y, dir, false, false);
}
// PARITY: VERIFIED FieldClass::SetMapChangeContinue @ 0x3b1a0c..0x3b1a48; emu_fieldefc
void SetMapChangeContinue(MapChangeHost &h, MapChange &m, int32_t map, int32_t layer, int32_t x, int32_t y,
                          int32_t dir) {
    SetMapChange(h, m, 2, map, layer, x, y, dir, true, false);
}
// PARITY: VERIFIED FieldClass::SetMapChangeReload @ 0x3b1a48..0x3b1a84; emu_fieldefc
void SetMapChangeReload(MapChangeHost &h, MapChange &m, int32_t map) {
    SetMapChange(h, m, 3, map, -1, 0, 0, 0, true, false);
}
// PARITY: VERIFIED FieldClass::FieldMapLoad @ 0x3afd90..0x3afdd4; emu_fieldefc
void FieldMapLoad(MapChangeHost &h, MapChange &m, int32_t map, const int32_t p[4]) {
    SetMapChange(h, m, 1, map, p[0], p[1], p[2], p[3], false, true);
}
// PARITY: VERIFIED FieldClass::FieldMapContinue @ 0x3aff88..0x3affcc; emu_fieldefc
void FieldMapContinue(MapChangeHost &h, MapChange &m, int32_t map, const int32_t p[4]) {
    SetMapChange(h, m, 2, map, p[0], p[1], p[2], p[3], true, true);
}

}  // namespace ffd::game::fieldload
