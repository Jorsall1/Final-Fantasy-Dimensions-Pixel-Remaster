// field_chara.cpp -- FieldClass's field chara lookups, CheckMovePass and the chara event producers (Milestone 72).
// Addresses per function below and in field_chara.h.
// PARITY-FILE: VERIFIED emu_chara (tools/parity/emu_chara.py: unicorn op-sequence cases, 0 mismatches)
//
// This software may be modified and distributed under the terms of the MIT license.
#include "game/field_chara.h"

#include <climits>

namespace ffd::game::fieldchr {

bool g_canary = false;

namespace {

// s_MoveDirToMoves @ 0x318900 (dx[8] then dy[8] from index 8) with the 8 rodata words before it
// (0x3188e0..0x318900), for the original's unchecked dir -5.
constexpr int32_t kMovesWide[24] = {1310720,     336855060,   -1819078656, -1819044973, -1827302509, -1819045082,
                                    -1819067757, 19859,       0,           0,           -1,          1,
                                    -1,          -1,          1,           1,           -1,          1,
                                    0,           0,           -1,          1,           -1,          1};
// s_AttributeEffectToFlags @ 0x318954 (19 entries; the attribute bytes index it unchecked).
constexpr int32_t kEffectFlags[19] = {0, 1, 2, 8, 4, 64, 128, 16, 32, 1280, 256, 512, 0, 0, 1024, 0, 2048, 4096, 8192};

int32_t Add(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) + static_cast<uint32_t>(b)); }
int32_t Sub(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) - static_cast<uint32_t>(b)); }
int32_t Mul(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) * static_cast<uint32_t>(b)); }
// cneg: the 32-bit two's complement absolute value (INT_MIN stays INT_MIN).
int32_t Abs(int32_t a) { return a < 0 ? Sub(0, a) : a; }
// sdiv + msub: a - (a / b) * b with AArch64's sdiv (x / 0 = 0, INT_MIN / -1 = INT_MIN).
int32_t ArmMod(int32_t a, int32_t b) {
    int32_t q = 0;
    if (b == 0) q = 0;
    else if (a == INT_MIN && b == -1) q = INT_MIN;
    else q = a / b;
    return Sub(a, Mul(q, b));
}
// GetBuffToWord @ 0x382128: a signed big-endian s16.
int32_t BuffToWord(const uint8_t *p) {
    return static_cast<int32_t>(static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(p[0]))) << 8 | p[1]);
}
bool InUse(const Chara &c) { return (c.at(kFlags) >> 11) & 1; }
// bics wzr, mask, flags: every bit of `mask` set.
bool AllFlags(int32_t flags, int32_t mask) { return (static_cast<uint32_t>(mask) & ~static_cast<uint32_t>(flags)) == 0; }
const Layer &Lay(const Map &m, int32_t l) { return m.layers[static_cast<size_t>(l)]; }
int32_t Effect(uint8_t a) { return kEffectFlags[a]; }

// The in-use chara standing on (layer, x, y): the scan GetCharaOfPosition, GetCharaOfLookAt,
// GetCharaOfMoveDirAt, MoveCharaActiveHit and MoveCharaPassiveHit inline.
int32_t CharaAt(const State &s, int32_t layer, int32_t x, int32_t y) {
    for (int32_t i = 0; i < kCharaMax; ++i) {
        const Chara &c = s.c[static_cast<size_t>(i)];
        if (!InUse(c)) continue;
        if (c.at(kLayer) != layer || c.at(kCx) != x || c.at(kCy) != y) continue;
        return i;
    }
    return -1;
}

// The trigger queue append the producers inline (AddTrigger @ 0x3b4234's body).
void Trigger(Host &h, int32_t kind, int32_t param, const char *name) {
    fieldtrig::State &t = h.Triggers();
    if (t.count >= 32) {
        h.Sprintf("AddTrigger() overflow type=%s param=%d", param, name);
        return;
    }
    t.e[static_cast<size_t>(t.count)] = {kind, param};
    t.count = t.count + 1;
}

// The cell flags of (layer, x, y) IsSelectedEvent / SelectedEvent inline: out of the map (or a bad layer) -> 1;
// else the layer's attribute effect, or the chip's own flags when that is 0.
int32_t CellFlags(Host &h, const Map &m, int32_t layer, int32_t x, int32_t y) {
    int32_t f = 1;
    uint16_t chip = 0;
    if (layer >= 0 && x >= 0 && m.layer_count > layer && y >= 0 && m.width > x && m.height > y) {
        const Layer &l = Lay(m, layer);
        const int32_t idx = Add(Mul(m.width, y), x);
        f = l.has_attr ? Effect(l.attr[idx]) : 0;
        chip = l.has_chips ? l.chips[idx] : 0;
    }
    const int32_t own = h.ChipAttr(chip).flags;
    return f == 0 ? own : f;
}

// IsSelectedEvent / SelectedEvent: the cell in front of chara k toward `dir`; a counter cell (flag 0x20) looks
// one cell further (wrapping on a looping layer).
const uint8_t *SelectTarget(Host &h, const State &s, const Chara &c, int32_t dir) {
    const Map &m = s.map;
    const int32_t dx = MoveDirX(dir), dy = MoveDirY(dir);
    const int32_t layer = c.at(kLayer);
    int32_t x = Add(c.at(kCx), dx), y = Add(c.at(kCy), dy);
    if (CellFlags(h, m, layer, x, y) & 0x20) {
        if (layer >= 0 && m.layer_count > layer) {
            const Layer &l = Lay(m, layer);
            x = l.loop_x ? ArmMod(Add(Add(x, dx), m.width), m.width) : Add(x, dx);
            y = l.loop_y ? ArmMod(Add(Add(y, dy), m.height), m.height) : Add(y, dy);
        } else {
            x = Add(x, dx);
            y = Add(y, dy);
        }
    }
    return GetAppearEventDataOfPosition(h, s, layer, x, y);
}

}  // namespace

// PARITY: VERIFIED s_MoveDirToMoves @ 0x318900 (emu_chara; emu_charact op 70 for dir -5)
// The original indexes the table without a bounds check. MoveCharaControl hands IsSelectedEvent dir -5 when the
// slide pad's diagonal gives no dir flag (SetMoveCharaControlParam returns command 0xb, 0xb - 0x10 = -5): x then
// reads the rodata word at 0x3188ec. The 8 words before the table (0x3188e0..0x318900) are kept for that.
int32_t MoveDirX(int32_t dir) { return kMovesWide[dir + 8]; }
int32_t MoveDirY(int32_t dir) { return kMovesWide[dir + 16]; }

// PARITY: VERIFIED FieldClass::SetCharaFlagsDisabled @ 0x3b64e8 (emu_chara)
void SetCharaFlagsDisabled(Chara &c, int32_t mask) {
    c.at(kFlags) = static_cast<int32_t>(static_cast<uint32_t>(c.at(kFlags)) & ~static_cast<uint32_t>(mask));
}

// PARITY: VERIFIED FieldClass::SetCharaFlagsEnabled @ 0x3b64f8 (emu_chara)
void SetCharaFlagsEnabled(Chara &c, int32_t mask) { c.at(kFlags) = c.at(kFlags) | mask; }

// PARITY: VERIFIED FieldClass::SetCharaFlags @ 0x3b6f14 (emu_chara)
void SetCharaFlags(Chara &c, int32_t mask, bool on) {
    if (on) SetCharaFlagsEnabled(c, mask);
    else SetCharaFlagsDisabled(c, mask);
}

// PARITY: VERIFIED FieldClass::IsCharaFlags @ 0x3b6870 (emu_chara)
bool IsCharaFlags(const Chara &c, int32_t mask) { return AllFlags(c.at(kFlags), mask); }

// PARITY: VERIFIED FieldClass::GetOwnerCharaState @ 0x3b71d8 (emu_chara)
int32_t GetOwnerCharaState(const State &s, int32_t k) { return s.player == k ? 3 : 2; }

// PARITY: VERIFIED FieldClass::IsCharaActionMove @ 0x3b8008 (emu_chara): actions 1, 2, 4, 7, 8.
bool IsCharaActionMove(const Chara &c) {
    const uint32_t a = static_cast<uint32_t>(c.at(kAction)) - 1u;
    return a < 8u && ((0xcbu >> a) & 1u);
}

// PARITY: VERIFIED FieldClass::IsCharaActionWalkEnd @ 0x3b8530 (emu_chara)
bool IsCharaActionWalkEnd(const Chara &c) { return c.at(kAction) == 2 && c.at(kW44) == c.at(kW68); }

// PARITY: VERIFIED FieldClass::HasNextCharaCommand(int*) @ 0x3b8558 (emu_chara)
bool HasNextCharaCommand(const Chara &c) { return c.at(kCmdI) < c.at(kCmdN); }

// PARITY: VERIFIED FieldClass::HasNextCharaCommand(int, int) @ 0x3b9a54 (emu_chara)
bool HasNextCharaCommand(int32_t i, int32_t n) { return i < n; }

// PARITY: VERIFIED FieldClass::IsCharaActionWait @ 0x3b8710 (emu_chara)
bool IsCharaActionWait(const Chara &c) { return c.at(kAction) == 1; }

// PARITY: VERIFIED FieldClass::IsCharaActionSync(int*) @ 0x3b9a44 (emu_chara)
bool IsCharaActionSync(const Chara &c) { return c.at(kAction) != 0; }

// PARITY: VERIFIED FieldClass::IsCharaActionSync(int) @ 0x3bae40 (emu_chara)
bool IsCharaActionSync(int32_t action) { return action != 0; }

// PARITY: VERIFIED FieldClass::IsCharaStateEvent @ 0x3bae4c (emu_chara)
bool IsCharaStateEvent(const Chara &c) { return c.at(kState) == 4; }

// PARITY: VERIFIED FieldClass::EventOptionToCharaFlags @ 0x3bc644 (emu_chara): option bits 0-1 -> 0x40 / 0x80.
int32_t EventOptionToCharaFlags(int32_t option) { return (option & 3) << 6; }

// PARITY: VERIFIED FieldClass::DirToMoveFlag @ 0x3b9784 (emu_chara)
int32_t DirToMoveFlag(int32_t dir) { return static_cast<int32_t>(1u << (static_cast<uint32_t>(dir) & 31u)); }

// PARITY: VERIFIED FieldClass::DirToHitFlag @ 0x3b9790 (emu_chara)
int32_t DirToHitFlag(int32_t dir) { return static_cast<int32_t>(0x10u << (static_cast<uint32_t>(dir) & 31u)); }

// PARITY: VERIFIED FieldClass::DirToPassFlag @ 0x3b979c (emu_chara)
int32_t DirToPassFlag(int32_t dir) { return static_cast<int32_t>(1u << (static_cast<uint32_t>(dir) & 31u)); }

// PARITY: VERIFIED FieldClass::CompressToCellX @ 0x3cc75c (emu_chara)
int32_t CompressToCellX(int32_t pos) { return pos & 0xff; }
// PARITY: VERIFIED FieldClass::CompressToCellY @ 0x3cc764 (emu_chara)
int32_t CompressToCellY(int32_t pos) { return (pos >> 8) & 0xff; }
// PARITY: VERIFIED FieldClass::CompressToLayer @ 0x3cc76c (emu_chara)
int32_t CompressToLayer(int32_t pos) { return (pos >> 20) & 0xf; }
// PARITY: VERIFIED FieldClass::CompressToTurnCount @ 0x3cc774 (emu_chara)
int32_t CompressToTurnCount(int32_t pos) { return (pos >> 24) & 0xf; }
// PARITY: VERIFIED FieldClass::CompressToCellZ @ 0x3cc77c (emu_chara)
int32_t CompressToCellZ(int32_t pos) { return (pos >> 16) & 0xf; }

// PARITY: VERIFIED FieldClass::GetCharaOfLook @ 0x3b67dc (emu_chara): FieldClass+0x9d78, unchecked.
int32_t GetCharaOfLook(const State &s) { return s.look; }

// PARITY: VERIFIED FieldClass::GetCharaOfEmpty @ 0x3b67f8 (emu_chara)
int32_t GetCharaOfEmpty(const State &s) {
    for (int32_t i = 0; i < kCharaMax; ++i)
        if (s.c[static_cast<size_t>(i)].at(kId) == -1) return i;
    return -1;
}

// PARITY: VERIFIED FieldClass::GetCharaOfPosition @ 0x3b6820 (emu_chara)
int32_t GetCharaOfPosition(const State &s, int32_t layer, int32_t x, int32_t y) { return CharaAt(s, layer, x, y); }

// PARITY: VERIFIED FieldClass::GetCharaOfEventID @ 0x3b6880 (emu_chara)
int32_t GetCharaOfEventID(const State &s, int32_t id) {
    for (int32_t i = 0; i < kCharaMax; ++i)
        if (s.c[static_cast<size_t>(i)].at(kId) == id) return i;
    return -1;
}

// PARITY: VERIFIED FieldClass::GetAppearEventDataOfPosition @ 0x3cfaa4 (emu_chara)
const uint8_t *GetAppearEventDataOfPosition(Host &h, const State &s, int32_t layer, int32_t x, int32_t y) {
    for (int32_t i = 0; i < h.MapEventCount(); ++i) {
        const uint8_t *d = h.MapEventData(i);
        int32_t el = 0, ex = 0, ey = 0;
        if (d[7]) {
            el = d[0x2e];
            ex = d[2];
            ey = d[3];
        } else {
            // A chara event stands where its chara will be (GetAfterPosition of GetCharaOfEventID(GetEventID)).
            const int32_t p = h.GetAfterPosition(GetCharaOfEventID(s, BuffToWord(d)));
            el = (p >> 20) & 0xf;
            ex = p & 0xff;
            ey = (p >> 8) & 0xff;
        }
        const int32_t w = d[7] ? d[4] : 1, ht = d[7] ? d[5] : 1;
        if (ey > y || ex > x) continue;
        if ((el & 0xf) != layer) continue;
        if (!(ex + w > x) || !(ey + ht > y)) continue;
        if (h.CheckEventAppear(d)) return d;
    }
    return nullptr;
}

// PARITY: VERIFIED FieldClass::CheckMovePass @ 0x3b6a14 (emu_chara)
// 0 pass, 1 blocked (map edge, chip pass masks, cell flags, a solid event), 2 a chara stands on (or walks into)
// the cell. A chara missing any of flags 0xc40 passes everywhere.
int32_t CheckMovePass(Host &h, const State &s, int32_t k, int32_t layer, int32_t x, int32_t y, int32_t dx,
                      int32_t dy) {
    const Chara &c = s.c[static_cast<size_t>(k)];
    if (!AllFlags(c.at(kFlags), 0xc40)) return 0;
    const Map &m = s.map;
    const bool lvalid = layer >= 0 && m.layer_count > layer;
    const int32_t nx = lvalid && Lay(m, layer).loop_x ? ArmMod(Add(Add(dx, x), m.width), m.width) : Add(dx, x);
    const int32_t ny = lvalid && Lay(m, layer).loop_y ? ArmMod(Add(Add(dy, y), m.height), m.height) : Add(dy, y);
    if (nx < 0 || ny < 0 || nx >= m.width || ny >= m.height) return 1;

    bool blocked = false;
    const int32_t ddx = Sub(nx, x), ddy = Sub(ny, y);
    if (ddx != 0 || ny != y) {
        // The step's direction: 0 up, 1 down, 2 left, 3 right (the longer axis; vertical on a tie).
        int32_t d = 0;
        if (ddx == 0 || (ddy != 0 && static_cast<uint32_t>(Abs(ddx)) <= static_cast<uint32_t>(Abs(ddy))))
            d = ddy >= 0 ? 1 : 0;
        else
            d = ddx >= 0 ? 3 : 2;
        uint16_t from = 0;
        const bool here = layer >= 0 && x >= 0 && m.layer_count > layer && y >= 0 && m.width > x && m.height > y;
        if (here && Lay(m, layer).has_chips) from = Lay(m, layer).chips[Add(Mul(m.width, y), x)];
        int32_t exits = h.ChipAttr(from).pass;
        uint16_t to = 0;
        if (layer >= 0) {
            if (here) {
                // A passable cell (flag 2) can be left in every direction.
                const Layer &l = Lay(m, layer);
                const int32_t idx = Add(Mul(m.width, y), x);
                int32_t f = l.has_attr ? Effect(l.attr[idx]) : 0;
                const uint16_t chip = l.has_chips ? l.chips[idx] : 0;
                if (f == 0) f = h.ChipAttr(chip).flags;
                if (f & 2) exits = 0xf;
            }
            if (m.layer_count > layer && Lay(m, layer).has_chips) to = Lay(m, layer).chips[Add(Mul(m.width, ny), nx)];
        }
        blocked = !((static_cast<uint32_t>(exits) >> d) & 1u) ||
                  !((static_cast<uint32_t>(h.ChipAttr(to).pass) >> (d ^ 1)) & 1u);
    }
    int32_t flags = 1;
    if (lvalid) {
        const Layer &l = Lay(m, layer);
        const int32_t idx = Add(Mul(m.width, ny), nx);
        const int32_t f = l.has_attr ? Effect(l.attr[idx]) : 0;
        const uint16_t chip = l.has_chips ? l.chips[idx] : 0;
        flags = f == 0 ? h.ChipAttr(chip).flags : f;
    }
    if (flags & 2) {
        blocked = false;
    } else if (flags & 1) {
        blocked = true;
    } else if (const uint8_t *ev = GetAppearEventDataOfPosition(h, s, layer, nx, ny)) {
        // Another event's solid (option bit 0) non-chara event.
        const int32_t id = c.at(kId);
        if (id != BuffToWord(ev) && ev[7] != 0 && (ev[6] & 1)) blocked = true;
    }
    // Flag 0x200 stops everyone but the player.
    if (s.player != k && (flags & 0x200)) return 1;
    if (blocked) return 1;
    for (int32_t i = 0; i < kCharaMax; ++i) {
        const Chara &o = s.c[static_cast<size_t>(i)];
        int32_t r = 0;
        if (i != k && AllFlags(o.at(kFlags), 0xc40)) {
            if (o.at(kCx) == nx && o.at(kCy) == ny) r = o.at(kLayer) == layer ? 2 : 0;
            const uint32_t a = static_cast<uint32_t>(o.at(kAction));
            if (!g_canary && a <= 8u && ((1u << a) & 0x196u)) {
                // A moving chara also holds the cell it walks / jumps into.
                const int32_t p = h.GetAfterPosition(i);
                if (CompressToCellX(p) == nx && CompressToCellY(p) == ny && CompressToLayer(p) == layer) r = 2;
            }
        }
        if (r != 0) return r;
    }
    return 0;
}

// PARITY: VERIFIED FieldClass::GetCharaOfLookAt @ 0x3b68a8 (emu_chara)
int32_t GetCharaOfLookAt(Host &h, const State &s, int32_t k) {
    return GetCharaOfMoveDirAt(h, s, k, s.c[static_cast<size_t>(k)].at(kDir));
}

// PARITY: VERIFIED FieldClass::GetCharaOfMoveDirAt @ 0x3b6960 (emu_chara)
int32_t GetCharaOfMoveDirAt(Host &h, const State &s, int32_t k, int32_t dir) {
    const Chara &c = s.c[static_cast<size_t>(k)];
    const int32_t dx = MoveDirX(dir), dy = MoveDirY(dir);
    if (CheckMovePass(h, s, k, c.at(kLayer), c.at(kCx), c.at(kCy), dx, dy) != 2) return -1;
    return CharaAt(s, c.at(kLayer), Add(c.at(kCx), dx), Add(c.at(kCy), dy));
}

// PARITY: VERIFIED FieldClass::IsSelectedEvent @ 0x3b820c (emu_chara): an appearing event in front of chara k
// toward `dir` whose ID some chara carries.
bool IsSelectedEvent(Host &h, const State &s, int32_t k, int32_t dir) {
    const uint8_t *ev = SelectTarget(h, s, s.c[static_cast<size_t>(k)], dir);
    if (!ev) return false;
    return GetCharaOfEventID(s, BuffToWord(ev)) >= 0;
}

// PARITY: VERIFIED FieldClass::SelectedEvent @ 0x3b892c (emu_chara): the event in front of chara k (toward its
// look direction) gets the event_select trigger; its chara (flag 1, not 0x100) turns to face chara k.
void SelectedEvent(Host &h, State &s, int32_t k) {
    const Chara &c = s.c[static_cast<size_t>(k)];
    const uint8_t *ev = SelectTarget(h, s, c, c.at(kLook));
    if (!ev) return;
    Trigger(h, fieldtrig::kEventSelect, BuffToWord(ev), "event_select");
    const int32_t t = GetCharaOfEventID(s, BuffToWord(ev));
    if (t < 0) return;
    Chara &o = s.c[static_cast<size_t>(t)];
    const int32_t f = o.at(kFlags);
    if (!(f & 1)) return;
    const int32_t ddx = Sub(c.at(kCx), o.at(kCx)), ddy = Sub(c.at(kCy), o.at(kCy));
    int32_t d = 0;
    if (ddx == 0 || (ddy != 0 && Abs(ddx) <= Abs(ddy))) d = ddy >= 0 ? 1 : 0;
    else d = ddx >= 0 ? 3 : 2;
    if (f & 0x100) return;
    const int32_t old = o.at(kAnimDir);
    o.at(kAnimDir) = d;
    o.at(kAnimPrev) = old;
}

// PARITY: GLUE-ADAPTER (Milestone 162, T53) SelectedEvent's target, read only: the appearing event the confirm key would
// select in front of chara k (toward its look direction), or none; the pad asks it before A presses a script button.
const uint8_t *SelectedEventTarget(Host &h, const State &s, int32_t k) {
    const Chara &c = s.c[static_cast<size_t>(k)];
    return SelectTarget(h, s, c, c.at(kLook));
}

// PARITY: VERIFIED FieldClass::MoveCharaActiveHit @ 0x3b83e0 (emu_chara): chara k walks into a chara whose
// action is not a move / wait (1, 2, 4, 7, 8) and still runs -> active_hit with that chara's ID.
void MoveCharaActiveHit(Host &h, const State &s, int32_t k) {
    const Chara &c = s.c[static_cast<size_t>(k)];
    const int32_t dir = c.at(kDir);
    const int32_t dx = MoveDirX(dir), dy = MoveDirY(dir);
    if (CheckMovePass(h, s, k, c.at(kLayer), c.at(kCx), c.at(kCy), dx, dy) != 2) return;
    const int32_t t = CharaAt(s, c.at(kLayer), Add(c.at(kCx), dx), Add(c.at(kCy), dy));
    if (t < 0) return;
    const Chara &o = s.c[static_cast<size_t>(t)];
    const uint32_t a = static_cast<uint32_t>(o.at(kAction));
    if (a <= 8u && ((1u << a) & 0x196u)) return;
    if (o.at(kW44) >= o.at(kW68)) return;
    Trigger(h, fieldtrig::kActiveHit, o.at(kId), "active_hit");
}

// PARITY: VERIFIED FieldClass::MoveCharaPassiveHit(int*, int) @ 0x3b85d8 (emu_chara): chara k bumps into the
// waiting player -> passive_hit with chara k's ID.
void MoveCharaPassiveHit(Host &h, const State &s, int32_t k, int32_t dir) {
    const Chara &c = s.c[static_cast<size_t>(k)];
    const int32_t dx = MoveDirX(dir), dy = MoveDirY(dir);
    int32_t t = -1;
    if (CheckMovePass(h, s, k, c.at(kLayer), c.at(kCx), c.at(kCy), dx, dy) == 2)
        t = CharaAt(s, c.at(kLayer), Add(c.at(kCx), dx), Add(c.at(kCy), dy));
    if (t != s.player || s.c[static_cast<size_t>(t)].at(kAction) != 1) return;
    Trigger(h, fieldtrig::kPassiveHit, c.at(kId), "passive_hit");
}

// PARITY: VERIFIED FieldClass::MoveCharaPassiveHit(int*) @ 0x3b8000 (emu_chara)
void MoveCharaPassiveHit(Host &h, const State &s, int32_t k) {
    MoveCharaPassiveHit(h, s, k, s.c[static_cast<size_t>(k)].at(kDir));
}

// PARITY: VERIFIED FieldClass::MoveCharaEvent @ 0x3b7c84 (emu_chara): an event-driven chara runs its command
// list; when the action and the list are both done -> actor_move_end with its +0x50 param.
void MoveCharaEvent(Host &h, State &s, int32_t k) {
    Chara &c = s.c[static_cast<size_t>(k)];
    if (!(c.at(kW44) < c.at(kW68))) {
        if (HasNextCharaCommand(c)) h.SetNextCharaCommand(k);
        else h.SetCharaState(k, s.player == k ? 3 : 2);
    }
    h.MoveCharaAction(k);
    if (c.at(kW44) < c.at(kW68)) return;
    if (HasNextCharaCommand(c)) return;
    Trigger(h, fieldtrig::kActorMoveEnd, c.at(kW50), "actor_move_end");
}

}  // namespace ffd::game::fieldchr
