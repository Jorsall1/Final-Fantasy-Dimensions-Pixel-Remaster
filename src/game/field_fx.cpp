// field_fx.cpp -- FieldClass's scene presentation state (Milestone 103); see field_fx.h.
//
// This software may be modified and distributed under the terms of the MIT license.
// PARITY-FILE: VERIFIED emu_fieldfx (helpers)
#include "game/field_fx.h"

#include <cmath>
#include <cstring>

#include "game/battle_core.h"
#include "game/field_charact.h"
#include "game/field_chartick.h"
#include "game/mtx_efc.h"

namespace ffd::game::fieldfx {

namespace {

int32_t Add(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) + static_cast<uint32_t>(b)); }
int32_t Sub(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) - static_cast<uint32_t>(b)); }
int32_t Mul(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) * static_cast<uint32_t>(b)); }
int32_t Shl(int32_t a, int32_t n) { return static_cast<int32_t>(static_cast<uint32_t>(a) << n); }
// sdiv: x / 0 = 0, INT_MIN / -1 = INT_MIN.
int32_t SDiv(int32_t a, int32_t d) {
    if (d == 0) return 0;
    if (d == -1) return Sub(0, a);
    return a / d;
}
// sdiv + msub.
int32_t SMod(int32_t a, int32_t d) { return Sub(a, Mul(SDiv(a, d), d)); }
// (v + (v < 0 ? 2^n - 1 : 0)) >> n: the compiler's signed / 2^n.
int32_t SDivPow2(int32_t v, int n) { return (v < 0 ? Add(v, (1 << n) - 1) : v) >> n; }
int32_t MathMax(int32_t a, int32_t b) { return a > b ? a : b; }  // MATH_MAX @ 0x380670 (VERIFIED in field_ref.cpp)

// The triangle wave of MoveShake (0x3c5b74.. / 0x3c5d24..): q = max(1, period / 4).
int32_t Triangle(int32_t t, int32_t amp, int32_t q) {
    if (t <= q) return SDiv(Mul(t, amp), q);  // subs + b.le: the signed compare
    const int32_t back = Sub(Shl(q, 1), t);
    if (Shl(q, 1) >= t) return Sub(amp, SDiv(Mul(Sub(t, q), amp), q));
    const int32_t q3 = Add(q, Shl(q, 1));
    if (t <= q3) return SDiv(Mul(back, amp), q);
    return Sub(SDiv(Mul(Sub(t, q3), amp), q), amp);
}

// The parabola wave (0x3c5be0.. / 0x3c5cc0..): h = max(1, period / 2); the second half bounces downward.
int32_t Parabola(int32_t t, int32_t amp, int32_t period) {
    const int32_t half = MathMax(1, SDivPow2(period, 1));
    if (t > half) return Sub(0, fieldchr::GetParabolaY(amp, Sub(t, half), half));
    return fieldchr::GetParabolaY(amp, t, half);
}

}  // namespace

// PARITY: VERIFIED FieldClass::InitShakeInfo @ 0x3c58c8..0x3c58ec (emu_fieldfx op 1): every word 0, mode -1.
void InitShakeInfo(Shake &s) {
    s.w.fill(0);
    s.w[0] = -1;
}

// PARITY: VERIFIED FieldClass::ScriptShake @ 0x3c5940..0x3c5a80 (emu_fieldfx op 1): the SHAKE line's mode [1], wave
// [2], length word@3, amplitudes [5] / [8], periods word@6 / word@9, wait [0xb], flags [0xc] and the chara list
// ([0xd] ids from 0xe): the age, offsets and chara bits restart; the wait is dropped for an endless shake. (The
// counter reset at 0x3c5a48 is dead: mode is a byte, never -1.)
void ScriptShake(Host &h, Shake &s, const uint8_t *line) {
    s.w[0] = line[1];
    s.w[1] = line[2];
    s.w[2] = line[0xc];
    s.w[4] = 0;
    s.w[5] = fieldchr::GetBuffToWord(line, 3);
    s.w[6] = s.w[7] = 0;
    s.w[8] = line[5];
    s.w[9] = line[8];
    s.w[10] = fieldchr::GetBuffToWord(line, 6);
    s.w[11] = fieldchr::GetBuffToWord(line, 9);
    s.w[12] = line[0xb] != 0 ? 1 : 0;
    s.w[13] = s.w[14] = 0;
    for (int32_t i = 0; i < line[0xd]; ++i) {
        int32_t slot = 0;
        if (!h.CharaSlotOfEventID(line[0xe + i], &slot)) continue;
        const int32_t word = SDivPow2(slot, 5);           // IndexToOffset (unchecked: 0 / 1 for slots 0..63)
        const uint32_t bit = 1u << (static_cast<uint32_t>(slot) & 31);  // IndexToBit
        s.w[static_cast<size_t>(13 + word) & 15] |= static_cast<int32_t>(bit);
    }
    if (s.w[12] == 1 && s.w[5] == 0) s.w[12] = 0;
}

// PARITY: VERIFIED FieldClass::MoveShake @ 0x3c5a80..0x3c5e30 (emu_fieldfx op 1): the counter step (mod
// 0x7fffffff), the amplitude (mode 0 grows with the age, 2 shrinks, 1 constant; 0 / 2 with no length end the shake
// at once), the wave at (counter mod period) on each axis (0 triangle, 1 GetSin, 2 GetParabolaY, 3 Rand(2 amp + 1) -
// amp; another wave keeps the last offset), both offsets halved; at the length mode 0 turns constant and endless,
// others end (every word 0, mode -1); both add trigger 0xf (shake_end).
void MoveShake(Host &h, Shake &s) {
    auto &w = s.w;
    const int32_t mode = w[0];
    if (mode == -1) return;
    const int32_t c = static_cast<int32_t>(static_cast<int64_t>(Add(w[3], 1)) % 0x7fffffff);
    w[3] = c;
    int32_t ax = 0, ay = 0;
    if (mode == 0 || mode == 2) {
        if (w[5] == 0) {
            InitShakeInfo(s);
            return;
        }
        const int32_t d = mode == 2 ? Sub(w[5], w[4]) : w[4];
        ax = SDiv(Mul(d, w[8]), w[5]);
        ay = SDiv(Mul(w[9], d), w[5]);
    } else if (mode == 1) {
        ax = w[8];
        ay = w[9];
    }
    int32_t x = w[6], y = 0;
    const uint32_t wave = static_cast<uint32_t>(w[1]);
    if (wave > 3) {
        y = w[7];
    } else {
        const int32_t tx = SMod(c, w[10]), ty = SMod(c, w[11]);
        switch (wave) {
            case 0:
                x = Triangle(tx, ax, MathMax(1, SDivPow2(w[10], 2)));
                w[6] = x;
                y = Triangle(ty, ay, MathMax(1, SDivPow2(w[11], 2)));
                break;
            case 1:
                x = Mul(btl::GetSin(SDiv(Shl(tx, 8), w[10])), ax) >> 8;
                w[6] = x;
                y = Mul(btl::GetSin(SDiv(Shl(ty, 8), w[11])), ay) >> 8;
                break;
            case 2:
                x = Parabola(tx, ax, w[10]);
                w[6] = x;
                y = Parabola(ty, ay, w[11]);
                break;
            default:
                x = Sub(h.Rand(Shl(ax, 1) | 1), ax);
                w[6] = x;
                y = Sub(h.Rand(Shl(ay, 1) | 1), ay);
                break;
        }
    }
    w[6] = SDivPow2(w[6], 1);
    w[7] = SDivPow2(y, 1);
    (void)x;
    if (w[5] != 0 && w[4] >= w[5]) {
        if (w[0] == 0) {
            w[5] = 0;
            w[0] = 1;
        } else {
            InitShakeInfo(s);
        }
        h.AddTrigger(0xf, 0);
        return;
    }
    w[4] = Add(w[4], 1);
}

// PARITY: VERIFIED FieldClass::InitFadeInfo @ 0x3c5e30..0x3c5e44 (emu_fieldfx op 2)
void InitFadeInfo(Fade &f) { f.w.fill(0); }

// PARITY: VERIFIED FieldClass::SetFade @ 0x3c5e44..0x3c5e70 (emu_fieldfx op 2): state / next 1, the type and mode,
// the colour only for mode 0, the counter = the length for a fade-in (type 1), else 0.
void SetFade(Fade &f, int32_t type, int32_t mode, int32_t color, int32_t length) {
    f.w[2] = type;
    f.w[3] = mode;
    f.w[4] = 0;
    f.w[6] = length;
    f.w[0] = f.w[1] = 1;
    if (mode == 0) f.w[4] = color;
    f.w[5] = type == 1 ? length : 0;
}

// PARITY: VERIFIED FieldClass::MoveFade @ 0x3c5e70..0x3c5f60 (emu_fieldfx op 2): the state takes the next one; state
// 1 asks for 2; in state 2 type 0 counts up to the length (then next 3, triggers 5 and 4), type 1 down to 0 (then the
// block clears, triggers 6 and 4); the flash counter +0x3c counts down and adds trigger 0xd at 0.
void MoveFade(Host &h, Fade &f) {
    auto &w = f.w;
    int32_t s = w[0];
    if (s != w[1]) {
        s = w[1];
        w[0] = s;
    }
    if (s == 2) {
        if (w[2] == 1) {
            w[5] = Sub(w[5], 1);
            if (w[5] == 0) {
                w.fill(0);
                h.AddTrigger(6, 0);
                h.AddTrigger(4, 0);
            }
        } else if (w[2] == 0) {
            w[5] = Add(w[5], 1);
            if (w[5] == w[6]) {
                w[1] = 3;
                h.AddTrigger(5, 0);
                h.AddTrigger(4, 0);
            }
        }
    } else if (s == 1) {
        w[1] = 2;
    }
    const int32_t n = w[8];
    if (n < 1) return;  // subs + b.lt (n - 1 < 0)
    w[8] = n - 1;
    if (w[8] == 0) h.AddTrigger(0xd, 0);
}

// PARITY: VERIFIED MoveScript FLASH @ 0x3d3870..0x3d38b4 (emu_fieldfx op 2): the colour and 2 * the s8 count.
void ScriptFlash(Fade &f, const uint8_t *line) {
    f.w[7] = GetColor(line[1], line[2], line[3], 0xff);
    f.w[8] = Shl(static_cast<int8_t>(line[4]), 1);
}

// PARITY: VERIFIED MoveScript FADE / FLASH / SHAKE @ 0x3d3804..0x3d38dc + 0x3d46d8..0x3d46e0 / 0x3d4b90..0x3d4b9c
// (emu_fieldfx op 1): SetFade(type [1], mode [2], GetColor([3..6]), length word@7) waiting (kind 3, fade end) with
// byte 9; FLASH always waits (kind 12); ScriptShake waits (kind 14) when its wait flag stays set.
bool MoveScriptFx(Host &h, Shake &s, Fade &f, const uint8_t *line, int32_t wait[6]) {
    int32_t kind = 0;
    switch (line[0]) {
        case 0x2a:
            SetFade(f, line[1], line[2], GetColor(line[3], line[4], line[5], line[6]), fieldchr::GetBuffToWord(line, 7));
            if (line[9] != 0) kind = 3;
            break;
        case 0x2b:
            ScriptFlash(f, line);
            kind = 12;
            break;
        case 0x2c:
            ScriptShake(h, s, line);
            if (s.w[12] == 1) kind = 14;
            break;
        default:
            return false;
    }
    if (kind != 0) {
        const int32_t w[6] = {1, kind, 0, 1, 0x20100, 0};
        std::memcpy(wait, w, sizeof(w));
    }
    return true;
}

// PARITY: VERIFIED GameClass::GetColor @ 0x3dc444..0x3dc458 (emu_fieldfx op 2)
int32_t GetColor(int32_t r, int32_t g, int32_t b, int32_t a) {
    return static_cast<int32_t>((static_cast<uint32_t>(r) << 24) | (static_cast<uint32_t>(g) << 16) |
                                (static_cast<uint32_t>(b) << 8) | static_cast<uint32_t>(a));
}

// PARITY: VERIFIED FieldClass::DrawFade @ 0x3c5f60..0x3c608c (emu_fieldfx op 2, on F+0x1c): a wipe (mode - 1) or a
// 640 x 384 fill of the colour at alpha (colour & 0xff) * counter / length (from 1); then the flash fill while the
// flash counter >= 1 has a bit of field_constant byte 0x69.
void DrawFade(FadeGfx &g, const Fade &f, uint8_t fc69) {
    const auto &w = f.w;
    if (w[0] != 0) {
        if (w[3] != 0) {
            g.DrawWipe(Sub(w[3], 1), w[5], w[6], w[2] == 0);
        } else {
            const int32_t a = SDiv(Mul(w[4] & 0xff, w[5]), w[6]);
            if (a >= 1) {
                const uint32_t c = static_cast<uint32_t>(w[4]);
                g.SetColor(GetColor(static_cast<int32_t>(c >> 24), static_cast<int32_t>((c >> 16) & 0xff),
                                    static_cast<int32_t>((c >> 8) & 0xff), a));
                g.FillRect(0, 0, 0x280, 0x180);
            }
        }
    }
    if (w[8] >= 1 && (w[8] & fc69) != 0) {
        g.SetColor(w[7]);
        g.FillRect(0, 0, 0x280, 0x180);
    }
}

namespace {

// fcvtzs (saturating, NaN -> 0).
int32_t FToI(float f) {
    if (f != f) return 0;
    if (f >= 2147483648.f) return 0x7fffffff;
    if (f <= -2147483648.f) return static_cast<int32_t>(0x80000000u);
    return static_cast<int32_t>(f);
}

float Bits2F(uint32_t u) {
    float f;
    std::memcpy(&f, &u, 4);
    return f;
}

}  // namespace

// PARITY: VERIFIED GameClass::DrawWipe @ 0x3dc248..0x3dc444 (emu_fieldfx op 7; with GameClass::setColor @ 0x3ad5b4 /
// fillRect @ 0x3ad5e0): v = the counter (in) or length - counter; mode 2 a black fill at alpha 255 v / length, mode 1
// white; mode 0 the curtains: an opaque band from the top to y = 268.8 v / length - 76.8 with a 78-row fade below
// it, and one from 460.8 - 268.8 v / length to the bottom with a 78-row fade above it.
void DrawWipe(WipeGfx &g, int32_t mode, int32_t counter, int32_t length, bool in) {
    const int32_t v = in ? counter : Sub(length, counter);
    if (mode == 2 || mode == 1) {
        const int32_t a = SDiv(Sub(Shl(v, 8), v), length);
        g.SetColor(mode == 1 ? static_cast<int32_t>(static_cast<uint32_t>(a) | 0xffffff00u) : a);
        g.FillRect(0, 0, 0x280, 0x180);
        return;
    }
    if (mode != 0) return;
    const float k = Bits2F(0x43866666u);   // 268.8
    const float off = Bits2F(0xc2999998u); // -76.8
    const float d = static_cast<float>(v) * k / static_cast<float>(length);
    g.SetColor(0xff);
    const int32_t y = FToI(d + off);
    if (y >= 1) g.FillRect4(0, -1, 0x280, Add(y, 2), 0xff, 0xff, 0xff, 0xff);
    g.FillRect4(0, Sub(y, 1), 0x280, 0x4e, 0xff, 0xff, 0, 0);
    const int32_t y2 = FToI(Bits2F(0x43e66666u) - d);  // 460.8
    if (y2 <= 0x17f) g.FillRect4(0, Sub(y2, 1), 0x280, Sub(0x182, y2), 0xff, 0xff, 0xff, 0xff);
    g.FillRect4(0, FToI((static_cast<float>(y2) + off) + -1.f), 0x280, 0x4e, 0, 0, 0xff, 0xff);
}

// PARITY: VERIFIED FieldClass::GetSceneEffectActive @ 0x3c0f64..0x3c1018 (emu_fieldfx op 3): 1 message open, 2 a
// message with flag 8, 4 sentence, 8 fade, 0x10 shake, 0x20 oblique tween, 0x40 zoom tween.
int32_t GetSceneEffectActive(const SceneWords &w) {
    int32_t r = w.msg_state != 0 ? 1 : 0;
    if ((w.msg_flags & 8) != 0 && w.msg_state != 0) r |= 2;
    if (w.sentence) r |= 4;
    if (w.fade_state != 0) r |= 8;
    if (w.shake_mode != -1) r |= 0x10;
    if (w.obl_age < w.obl_frames) r |= 0x20;
    if (w.zoom_age < w.zoom_frames) r |= 0x40;
    return r;
}

// PARITY: VERIFIED GameClass::IndexSort @ 0x3eaef8..0x3eafa4 (emu_fieldfx op 4): pairwise swaps (i < j) of the keys
// and the indexes whenever (keys[i] < keys[j]) != ascending (so equal keys swap too).
void IndexSort(int32_t *keys, int32_t n, int32_t *idx, bool ascending) {
    for (int32_t i = 0; i < n; ++i) {
        for (int32_t j = i + 1; j < n; ++j) {
            if ((keys[i] < keys[j]) == ascending) continue;
            const int32_t k = keys[i];
            keys[i] = keys[j];
            keys[j] = k;
            const int32_t t = idx[i];
            idx[i] = idx[j];
            idx[j] = t;
        }
    }
}

namespace {

// One screen axis of SortIndexOfChara's 3D key (0x3bfc30..0x3bfc88 / 0x3bfd08..0x3bfd70): pos minus the layer's
// scroll and the fine scroll, wrapped on a looping layer.
int32_t SortAxis(SortHost &h, const SortView &v, int32_t layer, int32_t axis, int32_t pos) {
    const int32_t sc = h.LayerScroll(layer, axis);
    const int32_t fine = static_cast<int32_t>(axis ? v.fine_y : v.fine_x);
    if (layer >= 0 && layer < v.layer_count) {
        const fieldchr::Layer &L = h.LayerAt(layer);
        if (axis ? L.loop_y : L.loop_x) {
            const int32_t span = Shl(axis ? v.map_h : v.map_w, 5);
            return Sub(SMod(Add(Sub(pos, sc), span), span), fine);
        }
    }
    return Sub(pos, Add(sc, fine));
}

// FieldClass::IsShakeTargetOfChara (VERIFIED in game/field_drawchara.cpp) on SortView's bits.
bool ShakeTarget(const SortView &v, int32_t slot) {
    const int32_t word = SDivPow2(slot, 5);
    return (v.shake_bits[word & 1] & (1u << (static_cast<uint32_t>(slot) & 31))) != 0;
}

}  // namespace

// PARITY: VERIFIED FieldClass::SortIndexOfChara @ 0x3bf95c..0x3bfebc (emu_fieldfx op 4): every slot -1 / key
// 0x0fffffff; the field effects (0x4000000 | i, key +0x11c << 16, | 0xffff unless 3D); the enabled layers (0x2000000 |
// j, key j - the layer count, + j * 0x30000 above the split +0xdc2c); the charas with both draw bits 0xc00 whose chip
// (or, with attributes, its attribute effect) lacks 0x40 (0x1000000 | k, key: 2D the feet row +0x58 + 16 (+ the
// shake) + field_constant[0x52 + type]; 3D the depth (1 - UnProjectRatio z / w) * 4096 + that byte + the layer, culled
// outside 0..1) plus the band << 16 (0x1000: 7, 0x80: 4, 0x2000: 1, else 1 or 3 * layer + 1 with GameClass+8 == 1);
// then IndexSort ascending.
void SortIndexOfChara(SortHost &h, const SortView &v, int32_t idx[kSortMax]) {
    int32_t keys[kSortMax];
    for (int32_t i = 0; i < kSortMax; ++i) {
        idx[i] = -1;
        keys[i] = 0x0fffffff;
    }
    int32_t n = 0;
    for (int32_t i = 0; i < v.effect_count; ++i, ++n) {
        idx[n] = i | kSortEffect;
        const int32_t k = h.EffectKey(i);
        keys[n] = v.mode3d == 1 ? Shl(k, 16) : (Shl(k, 16) | 0xffff);
    }
    for (int32_t j = 0; j < v.layer_count; ++j) {
        if (!h.LayerAt(j).has_chips) continue;
        idx[n] = j | kSortLayer;
        keys[n] = Add(j, Sub(j > v.split ? Mul(j, 0x30000) : 0, v.layer_count));
        ++n;
    }
    for (int32_t k = 0; k < 0x40; ++k) {
        const fieldchr::Chara &c = h.CharaAt(k);
        if ((~c.at(0x48) & 0xc00) != 0) continue;
        const int32_t layer = c.at(0x08), cx = c.at(0x0c), cy = c.at(0x10);
        uint32_t chip = 0;
        uint32_t eff = 1;
        if (layer >= 0 && cx >= 0 && layer < v.layer_count && cy >= 0 && cx < v.map_w && cy < v.map_h) {
            const fieldchr::Layer &L = h.LayerAt(layer);
            const int32_t cell = Add(Mul(v.map_w, cy), cx);
            eff = L.has_attr ? h.AttrEffect(L.attr[cell]) : 0;
            chip = L.has_chips ? L.chips[cell] : 0;
        }
        const uint32_t cf = h.ChipFlags(chip >> 8, chip & 0xff);
        const uint32_t flags = eff == 0 ? cf : eff;
        if (flags & 0x40) continue;
        const bool shakes = (v.fl0 & 2) || ShakeTarget(v, c.at(0x50));
        const int8_t bias = h.ConstByte(Add(c.at(0x28), 0x52));
        int32_t key;
        if (v.mode3d == 1) {
            int32_t px = Add(c.at(0x34), c.at(0x54));
            if (shakes) px = Add(v.shake_x, px);
            const int32_t sx = SortAxis(h, v, layer, 0, px);
            int32_t py = Add(c.at(0x58), 0x10);
            if (shakes) py = Add(v.shake_y, py);
            const int32_t sy = Add(c.at(0x38), SortAxis(h, v, c.at(0x08), 1, py));
            const float in[3] = {v.scale_x * static_cast<float>(sx), v.scale_y * static_cast<float>(sy),
                                 static_cast<float>(Sub(0, c.at(0x14)))};
            float out[4] = {0.f, 0.f, 0.f, 0.f};
            h.UnProjectRatio(in, out);
            const float r = out[2] / out[3];
            if (r < 0.f || r > 1.f) continue;
            const float d = (1.f - r) * 4096.f;
            int32_t di;
            if (d != d) di = 0;
            else if (d >= 2147483648.f) di = 0x7fffffff;
            else if (d <= -2147483648.f) di = static_cast<int32_t>(0x80000000u);
            else di = static_cast<int32_t>(d);
            key = Add(Add(bias, di), c.at(0x08));
        } else {
            int32_t py = Add(c.at(0x58), 0x10);
            if (shakes) py = Add(v.shake_y, py);
            key = Add(py, bias);
        }
        int32_t band = v.g8 == 1 ? Add(Mul(c.at(0x08), 3), 1) : 1;
        if (flags & 0x1000) band = 7;
        else if (flags & 0x80) band = 4;
        else if (flags & 0x2000) band = 1;
        idx[n] = k | kSortChara;
        keys[n] = Add(key, Shl(band, 16));
        ++n;
    }
    IndexSort(keys, kSortMax, idx, true);
}

// PARITY: VERIFIED FieldClass::DrawMapAll @ 0x3bef08..0x3bf080 (emu_fieldfx op 4): the sorted list up to the first
// -1, depth test off before each entry: an effect's MtxEfcCtrl::Draw, an enabled layer's DrawMapChips at its scroll
// record's +0x28 / +0x2c (j below the layer count), a chara's DrawChara; depth test off at the end.
void DrawMapAll(SortHost &h, MapAllGfx &g, const SortView &v) {
    int32_t idx[kSortMax];
    SortIndexOfChara(h, v, idx);
    for (int32_t i = 0; i < kSortMax && idx[i] != -1; ++i) {
        g.SetDepthTest(false);
        const int32_t kind = static_cast<int32_t>(static_cast<uint32_t>(idx[i]) & 0xff000000u);
        const int32_t e = idx[i] & 0xffffff;
        if (kind == kSortEffect) {
            g.DrawEffect(e);
        } else if (kind == kSortLayer) {
            if (v.layer_count > e && h.LayerAt(e).has_chips) g.DrawMapChips(e, g.ScrollCur(e, 0), g.ScrollCur(e, 1));
        } else if (kind == kSortChara) {
            g.DrawChara(e);
        }
    }
    g.SetDepthTest(false);
}

// PARITY: VERIFIED FieldClass::CallItemEvent @ 0x3d1d94..0x3d1ef0 (emu_fieldfx op 5): system flags
// field_constant[0x23] and [0x25] + item set; CallCommonEvent(word@0xc | [0x18]); MoveEvent(the index of that event
// id among the common + map events, or -1, true); CallCommonEvent(word@0xc | [0x17]).
void CallItemEvent(ItemEventHost &h, const uint8_t *fconst, int32_t item) {
    const uint32_t b1 = fconst[0x23];
    h.OrFlagWord(static_cast<int32_t>(b1 >> 5), 1u << (b1 & 31));
    const int32_t b2 = Add(fconst[0x25], item);
    h.OrFlagWord(SDivPow2(b2, 5), 1u << (static_cast<uint32_t>(b2) & 31));
    const int32_t id = fieldchr::GetBuffToWord(fconst, 0xc) | fconst[0x18];
    h.CallCommonEvent(id);
    int32_t found = -1;
    for (int32_t i = 0; i < Add(h.GetCommonEventCount(), h.MapEventCount()); ++i) {
        if (h.GetEventID(i) == id) {
            found = i;
            break;
        }
    }
    h.MoveEvent(found, true);
    h.CallCommonEvent(fieldchr::GetBuffToWord(fconst, 0xc) | fconst[0x17]);
}

// PARITY: VERIFIED FieldClass::InitFog @ 0x3c3418..0x3c3480 (emu_fieldfx op 8)
void InitFog(Fog &f, const uint8_t *fconst) {
    f.color = GetColor(fconst[0xa5], fconst[0xa6], fconst[0xa7], 0xff);
    f.w.fill(0);
}

// PARITY: VERIFIED Micro3DApp_sin @ 0x3ad088..0x3ad0b4 (emu_fieldfx op 8)
int32_t Micro3DSin(int32_t a) { return FToI(std::sin(static_cast<float>(a) * Bits2F(0x3c8efa35u)) * 4096.f); }

// PARITY: VERIFIED MATH_MIN @ 0x380664..0x380670 (emu_fieldfx op 8)
int32_t MathMin(int32_t a, int32_t b) { return a < b ? a : b; }

// PARITY: VERIFIED FieldClass::Set3DFog @ 0x3bede4..0x3bef08 (emu_fieldfx op 8): the fog end = start + (sin(fc[0x9e])
// * (int) (field_h / 2)) >> 12 (kept at +0xf9d4), linear fog from start, the colour's bytes 2 / 1 / 0 / 255 and the
// alpha min(oblique * 254 / fc[0x9e], 254) / 255.
void Set3DFog(FogGfx &g, Fog &f, const uint8_t *fconst, float start, float field_h, int32_t oblique) {
    const int32_t s = Micro3DSin(fconst[0x9e]);
    const float end = start + static_cast<float>(Mul(s, FToI(field_h * 0.5f)) >> 12);
    std::memcpy(&f.w[0], &end, 4);
    g.SetFogEnable(true);
    g.SetFogLinear(start, end);
    const uint32_t c = static_cast<uint32_t>(f.color);
    const float k = 255.f;
    const int32_t a = MathMin(SDiv(Mul(oblique, 0xfe), fconst[0x9e]), 0xfe);
    g.SetFogColor(static_cast<float>((c >> 16) & 0xff) / k, static_cast<float>((c >> 8) & 0xff) / k,
                  static_cast<float>(c & 0xff) / k, static_cast<float>(a) / k);
}

const int32_t kEncountTables[16] = {0, 0, 0, 0, 8, 15, 15, 15, 15, 15, 30, 15, 1, 1, 2, 0};

// PARITY: VERIFIED FieldClass::SetEncountEffect(int) @ 0x3c1264..0x3c12bc / (int, int) @ 0x3c12bc..0x3c1314 (the same
// body; emu_fieldfx op 6): the type, counter 0, length times[type] * 3 / 2, the fade start, the flags.
void SetEncountEffect(Encount &e, int32_t type) {
    const size_t t = static_cast<size_t>(type) & 7;
    e.w[0] = type;
    e.w[1] = 0;
    e.w[2] = SDivPow2(Mul(kEncountTables[8 + t], 3), 1);
    e.w[3] = kEncountTables[t];
    e.w[4] = kEncountTables[4 + t];
    e.w[5] = 0;
}

// PARITY: VERIFIED FieldClass::MoveEncountEffect @ 0x3b5c5c..0x3b5c70 (emu_fieldfx op 6)
void MoveEncountEffect(Encount &e) { e.w[1] = Add(e.w[1], 1); }

// PARITY: VERIFIED MATH_ABSF @ 0x3806a0..0x3806b0 (emu_fieldfx op 6): fneg unless > 0.
float MathAbsF(float v) { return v > 0.f ? v : -v; }

// PARITY: VERIFIED FieldClass::DrawEncountEffect(MtxGraphics3D*, int, int, int, int, int) @ 0x3c13fc..0x3c16ec
// (emu_fieldfx op 6): the map zoomed by 1 + 0.6 t + 0.8 |sin(360 t)| (t = counter / length) with the hero's 0xc00
// bits hidden while flag 2 is set; then (flag 2, hero drawn) the hero alone: 3D Set3DMode, else the 2D ortho of the
// view (scale vector = F+0x14, fine scroll = the view centre, the transposed matrix -> F+0xdbd0) and DrawChara at
// scale F+0xdbc4 (the scale vector 1 while it draws); DrawFade, the effect, and (flag 8) the white fill at
// 255 (counter - start) / (length - start).
void DrawEncountEffect(EncountGfx &g, EncountView &v, int32_t counter, int32_t length, int32_t flags, int32_t fade) {
    g.SetDepthTest(false);
    const int32_t deg = SDiv(Mul(counter, 0x168), length);
    float t = static_cast<float>(counter) / static_cast<float>(length);
    if (t != t) {  // 0 / 0: the ARM default NaN (0x7fc00000; x86 makes 0xffc00000), which the fmadds carry on
        const uint32_t dn = 0x7fc00000u;
        std::memcpy(&t, &dn, 4);
    }
    const float base = std::fmaf(t, 0.6f, 1.f);  // fmadd (0x3f19999a)
    const int32_t mask = static_cast<int32_t>(static_cast<uint32_t>(v.fb9c) << 30) >> 31;
    const int32_t hide = v.player_flags & mask & 0xc00;
    v.player_flags ^= hide;
    const float s = MathAbsF(::ffd::mtx::SinToDeg(static_cast<float>(deg)));
    g.DrawMapField(std::fmaf(s, 0.8f, base));  // fmadd (0x3f4ccccd)
    v.player_flags |= hide;
    if ((flags & 2) && (v.player_flags & 0xc00) == 0xc00) {
        g.PushMatrix();
        if (v.mode3d == 1) {
            g.Set3DMode();
        } else {
            v.scale[0] = v.scale[1] = v.scale[2] = v.s14;
            g.SetMatrixMode(1);
            g.LoadIdentity();
            g.Ortho(v.w * -0.5f, v.w * 0.5f, v.h * 0.5f, v.h * -0.5f, 0.f, 1024.f);
            g.SetMatrixMode(0);
            g.LoadIdentity();
            v.fine[2] = 0.f;
            v.fine[0] = v.w * 0.5f;
            v.fine[1] = v.h * 0.5f;
            g.CalcTransposeMatrix(v.mtx);
        }
        for (int i = 0; i < 3; ++i) v.save[i] = v.scale[i];
        v.scale[0] = v.scale[1] = v.scale[2] = 1.f;
        g.Scale(v.save[0], v.save[1], v.save[2], 1.f);
        g.DrawPlayer();
        for (int i = 0; i < 3; ++i) v.scale[i] = v.save[i];
        g.PopMatrix();
    }
    g.DrawFade();
    if (v.efc) g.DrawEfc();
    if ((flags & 8) && Sub(counter, fade) >= 1) {
        const int32_t d = Sub(counter, fade);
        const int32_t a = SDiv(Sub(Shl(d, 8), d), Sub(length, fade));
        g.SetColorWord(GetColor(0xff, 0xff, 0xff, a));
        g.FillRect(0, 0, 0x280, 0x180);
    }
    g.SetDepthTest(true);
}

// PARITY: VERIFIED FieldClass::DrawEncountEffect(MtxGraphics3D*) @ 0x3b5d10..0x3b5d24 (emu_fieldfx op 6): the block's
// counter, length, flags and fade start.
void DrawEncountEffect(EncountGfx &g, EncountView &v, const Encount &e) {
    DrawEncountEffect(g, v, e.w[1], e.w[2], e.w[4], e.w[3]);
}

}  // namespace ffd::game::fieldfx
