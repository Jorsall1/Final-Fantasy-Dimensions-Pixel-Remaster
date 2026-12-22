// battle_windows.cpp -- see battle_windows.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: GLUE BattleClass image access

#include "game/battle_windows.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

namespace ffd::game::btl {

bool g_windows_canary = false;

namespace {

// PARITY: GLUE-ADAPTER little-endian image reads / writes
int32_t S32(const uint8_t *p) { return ability::S32(p); }
// PARITY: GLUE-ADAPTER little-endian image reads / writes
uint64_t U64(const uint8_t *p) {
    uint64_t v = 0;
    for (int i = 7; i >= 0; --i) v = v << 8 | p[i];
    return v;
}
// PARITY: GLUE-ADAPTER little-endian image reads / writes
float F32(const uint8_t *p) {
    float f;
    std::memcpy(&f, p, 4);
    return f;
}
// PARITY: GLUE-ADAPTER little-endian image reads / writes
void W32(uint8_t *p, int32_t v) {
    for (int i = 0; i < 4; ++i) p[i] = static_cast<uint8_t>(static_cast<uint32_t>(v) >> (8 * i));
}
// PARITY: GLUE-ADAPTER little-endian image reads / writes
void W64(uint8_t *p, uint64_t v) {
    for (int i = 0; i < 8; ++i) p[i] = static_cast<uint8_t>(v >> (8 * i));
}
// PARITY: GLUE-ADAPTER fcvtzs w, s: float -> s32, saturating (NaN 0)
int32_t FToI(float f) {
    if (f != f) return 0;
    if (f >= 2147483648.0f) return INT32_MAX;
    if (f <= -2147483648.0f) return INT32_MIN;
    return static_cast<int32_t>(f);
}
// PARITY: GLUE-ADAPTER 32-bit wrapping arithmetic (sdiv: x / 0 = 0)
int32_t Add(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) + static_cast<uint32_t>(b)); }
// PARITY: GLUE-ADAPTER 32-bit wrapping arithmetic (sdiv: x / 0 = 0)
int32_t Sub(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) - static_cast<uint32_t>(b)); }
// PARITY: GLUE-ADAPTER 32-bit wrapping arithmetic (sdiv: x / 0 = 0)
int32_t Mul(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) * static_cast<uint32_t>(b)); }
// PARITY: GLUE-ADAPTER 32-bit wrapping arithmetic (sdiv: x / 0 = 0)
int32_t Div(int32_t a, int32_t b) {
    if (b == 0) return 0;
    if (b == -1) return Sub(0, a);
    return a / b;
}
// PARITY: GLUE-ADAPTER the bytes a stored address resolves to (an image BTLACT, else Battle::mem)
const uint8_t *At(const Battle &bt, uint64_t p, size_t n) {
    const int k = bt.ActorOf(p);
    if (k >= 0) return &bt.b[kActBase + static_cast<size_t>(k) * kActSize];
    if (bt.ext_act && p == bt.ext_ptr) return bt.ext_act;
    return bt.Mem(p, n);
}
// PARITY: GLUE-ADAPTER the bytes a stored address resolves to
uint8_t *Actor(Battle &bt, uint64_t p) {
    const int k = bt.ActorOf(p);
    return k >= 0 ? &bt.b[kActBase + static_cast<size_t>(k) * kActSize] : bt.Mem(p, kActSize);
}
// PARITY: GLUE-ADAPTER slot i's BTLACT
const uint8_t *ActAt(const Battle &bt, int32_t i) { return &bt.b[kActBase + static_cast<size_t>(i) * kActSize]; }
// PARITY: GLUE-ADAPTER GameClass::GetColor @ 0x3dc444 (r << 24 | g << 16 | b << 8 | a, unmasked)
uint32_t GetColor(int32_t r, int32_t g, int32_t b, int32_t a) {
    return static_cast<uint32_t>(g) << 16 | static_cast<uint32_t>(r) << 24 | static_cast<uint32_t>(b) << 8 |
           static_cast<uint32_t>(a);
}
// PARITY: GLUE-ADAPTER the party's rows the image has room for
int32_t PartyRows(const Battle &bt) { return std::min(bt.party_slots, kActors); }

constexpr uint32_t kWhite = 0xffffffffu, kRed = 0xff0000ffu, kYellow = 0xffff00ffu;

// The seven bad status icons of +0xb4 (@ 0x318740).
struct MaskIcon {
    int32_t mask, icon;
};
constexpr MaskIcon kErrorIcons[7] = {{0x40, 57}, {2, 181}, {1, 52}, {4, 53}, {8, 54}, {0x10, 55}, {0x20, 56}};

// PARITY: GLUE-ADAPTER a small icon at whole pixels (GameClass::DrawIcon's constant arguments here)
void Icon(Gfx &g, int32_t icon, int32_t x, int32_t y) {
    g.DrawIcon(icon, static_cast<float>(x), static_cast<float>(y), 9, 0, 0xff, -0x100);
}

// One member's row, the part both parameter windows share: the frame, the name, HP / max HP, MP at the window's columns.
struct RowLayout {
    int32_t frame_x, frame_w, name, hp, slash, max_hp, mp;
};
// PARITY: VERIFIED the row of DrawPlayerParamWindow @ 0x388068..0x388334 / DrawPlayerParamWindowTargetMode @ 0x38783c..0x387b1c; emu_btlwin
const uint8_t *MemberRow(const Battle &bt, Gfx &g, const RowLayout &l, int32_t i, int32_t *top) {
    const uint8_t *B = bt.b.data();
    const uint64_t ap = U64(B + 0x6e20);
    const uint8_t *cur = B[0x6e0d] && ap ? At(bt, ap, kActSize) : nullptr;
    const bool acting = cur && i == S32(cur + 4);
    const int32_t step = Div(0x69, bt.party_slots), y = step * i;
    g.DrawBorderWindow(l.frame_x, y + 0x115, l.frame_w, step, 0xa0, acting ? 2 : 0);
    const uint8_t *a = ActAt(bt, i);
    if (!a[0]) return nullptr;
    const int32_t ty = y + 0x118;
    const std::string name = g.MemberName(S32(a + 0x10));
    if (acting) {
        g.GSetColor(0xffu, false);
        g.DrawString(name, l.name, ty, 9, false);
        g.GSetColor(GetColor(0xf8, 0xf8, 0, 0xff), false);
        g.DrawString(name, l.name - 1, y + 0x117, 9, false);
    } else {
        g.GSetColor(kWhite, true);
        g.DrawString(name, l.name, ty, 9, true);
    }
    g.GSetColor((a[0xb4] & 0x80) ? kRed : (a[0xbb] & 0x20) ? GetColor(0xf2, 0x65, 0x22, 0xff) : kWhite, true);
    g.DrawString(std::to_string(S32(a + 0x30)), l.hp, ty, 0xc, true);
    g.GSetColor(kWhite, true);
    g.DrawString("/", l.slash, ty, 9, true);
    g.DrawString(std::to_string(S32(a + 0x2c)), l.max_hp, ty, 0xc, true);
    g.GSetColor(kWhite, true);
    g.DrawString(std::to_string(S32(a + 0x38)), l.mp, ty, 0xc, true);
    *top = y;
    return a;
}

// PARITY: VERIFIED the tests a pick by key shares (0x3974c0 / 0x3975e4 / 0x39764c / 0x397778): there, shown, not down / away; emu_btlwin
bool CanPick(const uint8_t *a) {
    if (!a[0] || !U64(a + 0x648)) return false;
    const int32_t side = S32(a + 0x14);
    if (side == 1) return (a[0xb4] & 0xc0) == 0;
    if (side == 0) return (S32(a + 0xb8) & 0x20400) == 0;
    return true;
}

// PARITY: VERIFIED SetTargetBuf_*'s reset (+0x7e9c .. +0x7f07); emu_btlwin
void ClearTargets(uint8_t *B) { std::memset(B + 0x7e9c, 0, 0x6c); }

}  // namespace

// PARITY: VERIFIED BattleClass::DrawBtlBg @ 0x386d64..0x386f18 (GetTexture / DrawImageEx / MtxEfcCtrl::Draw leaves); emu_btlwin
void DrawBtlBg(const Battle &bt, Gfx &g) {
    const uint8_t *B = bt.b.data();
    const bool shaken = S32(B + 0xe4) & 1;
    const float dx = shaken ? static_cast<float>(S32(B + 0xe8)) : 0.f, dy = shaken ? static_cast<float>(S32(B + 0xec)) : 0.f;
    float scale = 1.f;
    uint32_t color = kWhite;
    if (S32(B + 0x6de8) == 1) {  // the fade in: from 125 % and half alpha to the plain picture in ten steps
        float r = static_cast<float>(Sub(0xa, S32(B + 0x6df0))) * 0.25f / 10.f;
        r = 0.25f < r ? 0.25f : r;  // MATH_MINF(0.25, r)
        r = 0.f > r ? 0.f : r;      // MATH_MAXF(0, r)
        scale = r + 1.f;
        const int32_t a = Add(Div(Mul(S32(B + 0x6df0), 0x80), 10), 0x80);
        color = static_cast<uint32_t>(std::min(0xff, a)) | 0xffffff00u;
    }
    bool loaded = false;
    int32_t size[2] = {0, 0};
    if (g.Texture(12, &loaded, size) && loaded) {
        const float w = static_cast<float>(Add(size[0], 4)), h = static_cast<float>(size[1]);
        const float x = dx + std::fma(-w, scale, 640.f) * 0.5f, y = dy + std::fma(-h, scale, 384.f) * 0.5f;
        const float f[8] = {static_cast<float>(FToI(x)), static_cast<float>(FToI(y)), scale * w, scale * h, 0.f, 0.f,
                            static_cast<float>(size[0]), h};
        g.DrawImageEx(12, f, 0, color, 9);
    }
    for (const size_t o : {size_t{0x28}, size_t{0x30}})
        if (const uint64_t e = U64(B + o)) g.EfcDraw(e);
    ScreenEffectDraw(g, B + 0x50, 0, 0, 0x280, 0x180);
}

// PARITY: VERIFIED BattleClass::ScreenEffectExec @ 0x386cd0..0x386d64 (BattleMain holds an inlined copy); emu_btlwin
void ScreenEffectExec(uint8_t *p) {
    int32_t f = S32(p);
    if (f & 0x20) {
        int32_t t = Sub(S32(p + 0x20), 1);
        if (S32(p + 0x20) >= 1) {
            W32(p + 0x20, t);
        } else if ((t = S32(p + 0x28)) == 0) {
            f &= ~0x30;
            W32(p, f);
        } else {
            const bool last = t <= 1;
            t = Sub(t, 1);
            W32(p + 0x28, t);
            W32(p + 0x20, S32(p + 0x24));
            if (last) {
                const int32_t was = f;
                f &= ~0x10;
                W32(p, f);
                if (t == 0) {
                    f = was & ~0x30;
                    W32(p, f);
                }
            }
        }
    }
    if (!(f & 2)) return;
    const int32_t t = S32(p + 0x14);
    if (t >= 1) {
        W32(p + 0x14, t - 1);
        return;
    }
    if (f & 4) {  // (bounce: the direction bit 3 turns, the time starts again)
        const int32_t v = (f & 8) ? f & ~1 : f;
        W32(p + 0x14, S32(p + 0x18));
        W32(p, v ^ 8);
    } else {
        W32(p, f & ~1);
    }
}

// PARITY: VERIFIED BattleClass::ScreenEffectDraw @ 0x387204..0x387360 (GetColor real); emu_btlwin
void ScreenEffectDraw(Gfx &g, const uint8_t *p, int32_t x, int32_t y, int32_t w, int32_t h) {
    const int32_t f = S32(p);
    const auto ch = [](int32_t c, int shift) { return static_cast<int32_t>(static_cast<uint32_t>(c) >> shift & 0xffu); };
    int32_t r, gr, b, a;
    if ((f & 0x20) && S32(p + 0x20) == 0) {  // the flash
        const int32_t c = S32(p + 0x1c);
        r = ch(c, 24), gr = ch(c, 16), b = ch(c, 8), a = 0xc0;
    } else {
        if (!(f & 2)) return;
        const int32_t c = S32(p + 4), n = S32(p + 0x18), left = std::max(S32(p + 0x14), 0);
        const int32_t t = (f & 8) ? left : Sub(n, left);
        r = ch(c, 24), gr = ch(c, 16), b = ch(c, 8), a = S32(p + 0xc);
        if (n >= 1) {
            const int32_t to = S32(p + 8), ta = S32(p + 0x10);
            r = Add(Div(Mul(t, ch(to, 24) - r), n), r);
            gr = Add(Div(Mul(t, ch(to, 16) - gr), n), gr);
            b = Add(Div(Mul(t, ch(to, 8) - b), n), b);
            a = Add(Div(Mul(Sub(ta, a), t), n), a);
        }
    }
    g.GSetColor(GetColor(r, gr, b, a), true);
    g.GFillRect(x, y, w, h);
}

// Per shown actor: the looping mark of a status it has just taken (+0x505, kind +0x838), and the doom count's two digits.
// PARITY: VERIFIED BattleClass::StatusDispDraw @ 0x386f3c..0x387204; emu_btlwin
void StatusDispDraw(const Battle &bt, Gfx &g) {
    const uint8_t *B = bt.b.data();
    bool loaded = false;
    int32_t size[2];
    const bool digits = g.Texture(2, &loaded, size);
    for (int32_t i = 0; i < kActors; ++i) {
        const uint8_t *a = ActAt(bt, i);
        if (!a[0] || (a[0xb4] & 0xc0) || (a[0xb9] & 4)) continue;
        const uint8_t *o = bt.Mem(U64(a + 0x648), 0xcc);
        if (!o || !o[0x8e]) continue;
        if (a[0x505] && a[0x834] && S32(a + 0x838) >= 0)
            g.DrawBtlStatusAnime(S32(a + 0x838), Add(S32(B), Mul(S32(a + 4), 2)),
                                 static_cast<float>(FToI(F32(o + 0xb8) + F32(o + 0xc4))),
                                 static_cast<float>(FToI(F32(o + 0xbc) + F32(o + 0xc8))), S32(o + 0x40) & 1, 0xff);
        if (!digits || !(a[0xb8] & 1) || a[0x504]) continue;
        const float w = F32(o + 0xb0), h = F32(o + 0xb4);
        int32_t x = FToI(static_cast<float>(FToI(F32(o + 0xb8))) - w * 0.5f);
        int32_t y = FToI(F32(o + 0xbc) + F32(o + 0xc8) + h * -0.5f);
        if (S32(a + 0x14) == 1) {
            y = Sub(y, 0x10);
            x = FToI(w * 0.5f + static_cast<float>(x) + -16.f);
        }
        const int32_t v = S32(a + 0x1f0), back = S32(B + 0x7de8) & 4, tens = v / 10 % 10;
        const int32_t left = back ? Add(x, 0x10) : x;  // (mirrored: the tens stand right of the units)
        const auto digit = [&](int32_t at, int32_t d) {
            const float f[8] = {static_cast<float>(at), static_cast<float>(y), 16.f, 16.f, static_cast<float>(d * 16), 0.f, 15.f, 15.f};
            g.DrawImageEx(2, f, back ? 1 : 0, kWhite, 9);
        };
        if (tens > 0) digit(left, tens);
        digit(Add(left, back ? -0x10 : 0x10), v % 10);
    }
}

// PARITY: VERIFIED BattleClass::TopMessageDraw @ 0x387360..0x3874c8; emu_btlwin
void TopMessageDraw(const Battle &bt, Gfx &g) {
    const uint8_t *B = bt.b.data();
    g.DrawWindow(0, 0, 0x280, 0x20, 0xa0);
    g.GSetColor(kWhite, false);
    const char *t = reinterpret_cast<const char *>(B + 0x7c6d);
    const std::string s(t, strnlen(t, 0x7d74 - 0x7c6d));
    const int32_t icon = S32(B + 0x7d74);
    if (icon < 1) return g.DrawString(s, 0x140, 0x10, 0x12, true);
    const int32_t iw = g.IconWidth(icon), w = g.StringWidth(s) + iw;
    const int32_t x = (0x27e - w < 0 ? 0x27f - w : 0x27e - w) >> 1;
    g.DrawIcon(icon, static_cast<float>(x), 16.f, 0x11, 0, 0xff, -0x100);
    g.DrawString(s, x + iw + 2, 0x10, 0x11, true);
}

// PARITY: VERIFIED BattleClass::DrawPlayerParamWindowTargetMode @ 0x38778c..0x387bc0; emu_btlwin
void DrawPlayerParamWindowTargetMode(const Battle &bt, Gfx &g) {
    g.DrawWindow(0, 0x113, 0x280, 0x6d, 0xa0);
    for (int32_t i = 0; i < PartyRows(bt); ++i) {
        int32_t y = 0;
        const uint8_t *a = MemberRow(bt, g, {2, 0x27a, 0xc, 0xac, 0xb0, 0xe4, 0x10e}, i, &y);
        if (!a) continue;
        DrawPlayerMagicStatusIcon(bt, g, a, 0x116, y + 0x118);
        DrawPlayerErrorStatusIcon(g, a, 0x176, y + 0x118);  // (inlined at 0x387b34)
        DrawPlayerErrorStatus2Msg(g, a, 0x1f8, y + 0x118);
    }
}

// PARITY: VERIFIED BattleClass::DrawPlayerParamWindow @ 0x387f48..0x388650; emu_btlwin
void DrawPlayerParamWindow(const Battle &bt, Gfx &g) {
    int32_t frame[4], bar[4];
    g.IconRect(0x88, frame);  // the gauge's frame and its inside
    g.IconRect(0x89, bar);
    const int32_t bx = bar[0] - frame[0] + 0x1a6, by = bar[1] - frame[1];
    g.DrawWindow(0xa8, 0x113, 0x1d8, 0x6d, 0xa0);
    const auto gauge = [&](int32_t y, int32_t w, uint32_t edge, uint32_t core) {
        g.GSetColor(edge, true);
        g.GFillRect(bx, by + y, w, bar[3]);
        g.GSetColor(core, true);
        g.GFillRect(bx, by + y + 1, w, bar[3] - 2);
    };
    const auto length = [&](const uint8_t *now, const uint8_t *full) {
        const int32_t v = Div(Mul(S32(now), bar[2]), S32(full));
        return std::min(bar[2], g_windows_canary ? Add(v, 1) : v);
    };
    for (int32_t i = 0; i < PartyRows(bt); ++i) {
        int32_t y = 0;
        const uint8_t *a = MemberRow(bt, g, {0xaa, 0x1d2, 0xb4, 0x140, 0x144, 0x178, 0x1a2}, i, &y);
        if (!a) continue;
        g.DrawIcon(0x88, 422.f, static_cast<float>(y + 0x11c), 9, 0, 0xff, -0x100);
        const bool charging = a[0xbe] & 0x30;  // (a command that waits: its own gauge over the full one)
        int32_t w = charging ? bar[2] : length(a + 0x408, a + 0x40c);
        if (w >= 1) {
            const int32_t speed = S32(a + 0x138);
            if (S32(a + 0x408) >= S32(a + 0x40c) && (a[0xbe] & 0x38)) {
                gauge(y + 0x11c, w, GetColor(0x28, 0x30, 0x90, 0xff), GetColor(0xf8, 0xe0, 0, 0xff));
            } else if (speed > 0x10) {  // haste
                gauge(y + 0x11c, w, GetColor(0xb4, 0x18, 0x18, 0xff), GetColor(0xf8, 0x30, 0x30, 0xff));
            } else if (speed == 0x10) {
                gauge(y + 0x11c, w, GetColor(0xd0, 0xd0, 0xd0, 0xff), GetColor(0xf8, 0xf8, 0xf0, 0xff));
            } else {  // slow
                gauge(y + 0x11c, w, GetColor(0x10, 0xa0, 0xa0, 0xff), GetColor(0x28, 0xf8, 0xf8, 0xff));
            }
            if (charging) {
                w = S32(a + 0x414) >= 1 ? length(a + 0x410, a + 0x414) : bar[2];
                if (w >= 1) gauge(y + 0x11c, w, GetColor(0, 0xf8, 0x78, 0xff), GetColor(0xf8, 0xf8, 0xf8, 0xff));
            }
        }
        DrawPlayerMagicStatusIcon(bt, g, a, 0x1de, y + 0x118);
    }
}

// PARITY: VERIFIED BattleClass::DrawSkillInfoWindow @ 0x387bc0..0x387f48 (the magic record's bytes from the table); emu_btlwin
void DrawSkillInfoWindow(const Battle &bt, Gfx &g) {
    const uint8_t *B = bt.b.data();
    g.DrawWindow(0, 0x113, 0x280, 0x19, 0xa0);
    g.GSetColor(kWhite, true);
    std::string name, text;
    bool has_name = false, has_text = false;
    const auto item = [&](int32_t id) {
        if (id < 1) return;
        name = g.ItemText(id, 0), text = g.ItemText(id, 1);
        has_name = has_text = true;
    };
    const uint64_t ap = U64(B + 0x6e20);
    if (const uint8_t *act = ap ? At(bt, ap, kActSize) : nullptr) {
        g.DrawString(g.MemberName(S32(act + 0x10)), 0x1c, 0x11f, 0x11, true);
        g.DrawString(g.SystemMessage(0x15), 0xe2, 0x11f, 0x11, true);
        g.DrawString(std::to_string(S32(act + 0x38)), 0x12a, 0x11f, 0x14, true);
        const int32_t page = S32(B + 0x6e18);
        const uint64_t wins = U64(B + 0x6e50);
        const uint8_t *win = nullptr;
        if (page == 4 || page == 5) {  // the equipment change: the worn piece or the list
            const uint8_t *menu = bt.Mem(U64(B + 0x6e70), 0x1a0);
            const uint8_t *sel = menu && U64(menu + 0x198) ? bt.Mem(U64(menu + 0x198), 12) : nullptr;
            const int32_t id = sel ? S32(sel + 8) : 0;
            if (id == 4) {
                win = bt.Mem(wins + 0x5a0, 0x100);
            } else if (id == 6) {
                const uint8_t *parts = bt.Mem(U64(B + 0x6e68), 0xb4);
                const uint32_t k = parts ? static_cast<uint32_t>(S32(parts + 0xb0)) : 3u;
                const uint8_t *m = k <= 2 ? bt.Mem(U64(act + 8), 0x54) : nullptr;
                if (m) item(ability::S16(m + 0x4e + 2 * k));
            }
        } else if ((page == 2 || page == 3) && wins) {
            win = bt.Mem(wins + static_cast<uint64_t>(static_cast<int64_t>(S32(act + 0x478)) * 0x120) + 0x120, 0x100);
        }
        if (win) {
            const int32_t sel = S32(win + 0xf8);
            const uint64_t list = U64(win + 0xc8);
            const uint8_t *row = sel >= 0 && list ? bt.Mem(list + static_cast<uint64_t>(sel) * 0x18, 0x18) : nullptr;
            const int32_t id = row ? S32(row + 0x10) : 0;
            if (page == 2) {
                if (id >= 1) {
                    const uint8_t *m = &bt.g->t->magic[static_cast<size_t>(id) * 0x58];
                    name = g.MagicText(id, 0), text = g.MagicText(id, 1);
                    has_name = has_text = true;
                    g.DrawString(g.SystemMessage(m[0x18] == 2 ? 0x8c : 0x8b), 0x174, 0x11f, 0x11, true);
                    g.DrawString(std::to_string(m[0x19]), 0x1e6, 0x11f, 0x14, true);
                }
            } else if (win[0xb8] && id == S32(win + 0xbc)) {  // the list's "take off" row
                text = g.SystemMessage(0x1e7), has_text = true;
            } else {
                item(id);
            }
        }
    }
    g.DrawWindow(0, 0x12c, 0x280, 0x54, 0xa0);
    g.GSetColor(kWhite, true);
    if (has_name) g.DrawString(name, 0x1c, 0x134, 9, true);
    if (has_text) g.DrawStringMultiLine(text, 0x1c, 0x150, 9, -1);
}

// PARITY: VERIFIED BattleClass::CalcEnemyGroup @ 0x39e274..0x39e418 (CheckEnemyPosition real); emu_btlwin
void CalcEnemyGroup(Battle &bt) {
    CheckEnemyPosition(bt);
    uint8_t *grp = bt.b.data() + 0x816c;
    for (size_t k = 0; k < 5; ++k) W32(grp + 8 * k, -1), W32(grp + 8 * k + 4, 0);
    int32_t hidden = 0, n = 0;
    for (int32_t i = 5; i < kActors; ++i) {
        const uint8_t *a = ActAt(bt, i);
        if (!a[0] || (a[0xb4] & 0xc0)) continue;
        if (a[0xba] & 1) {
            ++hidden;
            continue;
        }
        const int32_t id = S32(a + 0x10);
        for (size_t k = 0; k < 5; ++k) {
            uint8_t *e = grp + 8 * k;
            const bool same = S32(e) == id;
            if (!same && S32(e) != -1) continue;
            if (!same) W32(e, id), ++n;
            W32(e + 4, Add(S32(e + 4), 1));
            break;
        }
    }
    if (hidden >= 1) W32(grp + 8 * static_cast<size_t>(n), 0xdf), W32(grp + 8 * static_cast<size_t>(n) + 4, hidden);
}

// PARITY: VERIFIED BattleClass::DrawEnemyParamWindow @ 0x388654..0x388740; emu_btlwin
void DrawEnemyParamWindow(Battle &bt, Gfx &g) {
    CalcEnemyGroup(bt);
    g.DrawWindow(0, 0x113, 0xa8, 0x6d, 0xa0);
    g.GSetColor(kWhite, false);
    for (int32_t k = 0; k < 5; ++k) {
        const uint8_t *e = bt.b.data() + 0x816c + 8 * static_cast<size_t>(k);
        if (S32(e) == -1) continue;
        const int32_t y = 0x118 + 0x15 * k;
        g.DrawString(g.EnemyName(S32(e)), 6, y, 9, false);
        if (S32(e + 4) >= 2) g.DrawValueString(S32(e + 4), 0xa2, y, 0xc);
    }
}

// The spoils: Gil / EXP / job points at the top, then the members with their next level, the level-ups in yellow.
// PARITY: VERIFIED BattleClass::BattleScaduleWinDraw @ 0x3888a8..0x388d48; emu_btlwin
void BattleScaduleWinDraw(const Battle &bt, Gfx &g) {
    const uint8_t *B = bt.b.data();
    const int32_t st = S32(B + 0x6e00);
    if (st < 2 || S32(B + 0x6de8) == 3 || st == 0x12c) return;
    const int32_t x = (S32(B + 0x7de8) & 4) ? 0x10c : 0;  // (a back attack: the windows on the enemies' side)
    g.DrawWindow(x, 0x28, 0x174, 0x48, 0xa0);
    const int32_t points = S32(B + 0x7e0c);
    const int32_t y = points > 0 ? 0x38 : 0x42;
    g.GSetColor(kWhite, true);
    const auto line = [&](int32_t msg, int32_t v, int32_t ly) {
        g.DrawString(g.SystemMessage(msg), x | 0x10, ly, 0x11, false);
        g.DrawString(std::to_string(v), x + 0x164, ly, 0x14, false);
    };
    line(0x74, S32(B + 0x7e08), y);
    line(0x56, S32(B + 0x7e04), y + 0x14);
    if (points >= 1) line(0x67, points, y + 0x28);
    g.DrawWindow(x, 0x80, 0x174, 0x84, 0xa0);
    g.DrawString(g.SystemMessage(0x1e0), x + 0x94, 0x8c, 0x14, false);
    g.DrawString(g.SystemMessage(0x1de), x + 0xf8, 0x8c, 0x14, false);
    g.DrawString(g.SystemMessage(0x1df), x + 0x164, 0x8c, 0x14, false);
    g.GSetColor(kWhite, false);
    const int32_t who = S32(B + 0x6e04);
    for (int32_t i = 0; i < PartyRows(bt); ++i) {
        const uint8_t *a = ActAt(bt, i);
        if (!a[0]) continue;
        const uint64_t m = U64(a + 8);
        if (!m) return;
        const int32_t ry = 0xa0 + 0x14 * i;
        const bool level_up = st == 4 && i == who;
        g.GSetColor(level_up ? kYellow : kWhite, false);
        g.DrawString(level_up ? g.SystemMessage(0x1e1) : g.UserMemberString(m, 0x10), x + 0xf8, ry, 0x14, false);
        g.GSetColor(kWhite, false);
        uint32_t c = level_up ? kYellow : kWhite;
        if (st >= 0x66 && st <= 0x68 && i == who) {
            c = kYellow;
            g.GSetColor(kYellow, false);
            g.DrawString(g.SystemMessage(0x1e1), x + 0x164, ry, 0x14, false);
        } else {
            g.GSetColor(kWhite, false);
            g.DrawString(g.UserMemberString(m, 0x23), x + 0x164, ry, 0x14, false);
        }
        g.GSetColor(c, false);
        g.DrawString(g.MemberNameAt(m), x | 0x10, ry, 0x11, false);
    }
}

// An effect's icon stays while it lasts; with `time` left under +0x7de0 it blinks with the steps +0x7dbc.
// PARITY: VERIFIED BattleClass::IsMagicStatusIconDraw @ 0x396d14..0x396d38; emu_btlwin
bool IsMagicStatusIconDraw(const Battle &bt, int32_t time) {
    const uint8_t *B = bt.b.data();
    return S32(B + 0x7de0) <= time || (B[0x7dbc] & 1);
}

// PARITY: VERIFIED BattleClass::DrawPlayerMagicStatusIcon @ 0x3968cc..0x396d14; emu_btlwin
void DrawPlayerMagicStatusIcon(const Battle &bt, Gfx &g, const uint8_t *a, int32_t x, int32_t y) {
    const auto on = [&](size_t time) { return IsMagicStatusIconDraw(bt, S32(a + time)); };
    const auto level = [&](size_t at, size_t time, int32_t up, int32_t down) {  // a stat against its plain 0x20
        const int32_t v = S32(a + at);
        return v == 0x20 || !on(time) ? -1 : v > 0x20 ? up : down;
    };
    int32_t icon[7] = {-1, -1, -1, -1, -1, -1, -1};
    const int32_t f = S32(a + 0xb8), speed = S32(a + 0x138);
    icon[0] = level(0x140, 0x1b8, 0x70, 0x71);
    icon[1] = level(0x144, 0x1bc, 0x73, 0x72);
    icon[2] = level(0x14c, 0x1c0, 0x75, 0x74);
    if (f & 2) icon[3] = on(0x1b0) ? 0x77 : -1;  // stop
    else if (speed != 0x10 && on(0x1b4)) icon[3] = speed < 0x10 ? 0x78 : 0x76;
    if (!(a[0xb4] & 0xc0) && (f & 0x20) && on(0x1e0)) icon[4] = 0x79;
    if (f & 0x80) {  // (its time counts in quarters of the threshold)
        const int32_t q = S32(a + 0x1cc);
        const int32_t lim = Mul((q < 0 ? Add(q, 3) : q) >> 2, S32(bt.b.data() + 0x7de0));
        if (S32(bt.b.data() + 0x7de0) <= lim || (bt.b[0x7dbc] & 1)) icon[5] = bt.language == 2 ? 0xb4 : 0x7a;
    }
    if (S32(a + 0x220) >= 1)
        for (int k = 7; k >= 0; --k)
            if (a[0x224] & (1 << k)) icon[6] = 0x7b + k;
    for (int32_t k = 0; k < 7; ++k)
        if (icon[k] >= 0) Icon(g, icon[k], x + 14 * k, y);
}

// PARITY: VERIFIED BattleClass::DrawPlayerErrorStatusIcon @ 0x396d38..0x396de4 (the table @ 0x318740); emu_btlwin
void DrawPlayerErrorStatusIcon(Gfx &g, const uint8_t *a, int32_t x, int32_t y) {
    for (int32_t k = 0; k < 7; ++k)
        if (S32(a + 0xb4) & kErrorIcons[k].mask) Icon(g, kErrorIcons[k].icon, x + 14 * k, y);
}

// PARITY: ENHANCEMENT (T130, Milestone 192) read only: the icons DrawPlayerErrorStatusIcon would draw, in its order
std::vector<int32_t> ErrorStatusIcons(const uint8_t *a) {
    std::vector<int32_t> out;
    for (const MaskIcon &k : kErrorIcons)
        if (S32(a + 0xb4) & k.mask) out.push_back(k.icon);
    return out;
}

// PARITY: ENHANCEMENT (T130, Milestone 192) read only: every message of DrawPlayerErrorStatus2Msg's chain the actor has (not only the
// first), in the chain's order, KO's left out
std::vector<int32_t> ErrorStatusMessages(const uint8_t *a) {
    const int32_t s = S32(a + 0xb4), f = S32(a + 0xb8);
    const struct {
        int32_t word, mask, msg;
    } chain[] = {{f, 1, 0x127}, {s, 0x1000, 0x124}, {s, 0x800, 0x123}, {s, 0x200, 0x121}, {s, 0x4000, 0x126},
                 {s, 0x400, 0x122}, {s, 0x100, 0x120}, {f, 0x40, 0x152}};
    std::vector<int32_t> out;
    for (const auto &c : chain)
        if (c.word & c.mask) out.push_back(c.msg);
    return out;
}

// PARITY: ENHANCEMENT (T141, Milestone 201) read only: DrawPlayerMagicStatusIcon @ 0x3968cc's slots, every held mark (see the header)
std::vector<MagicMark> MagicStatusMarks(const Battle &bt, const uint8_t *a) {
    const uint8_t *B = bt.b.data();
    const auto on = [&](size_t time) { return IsMagicStatusIconDraw(bt, S32(a + time)); };
    std::vector<MagicMark> out;
    const auto level = [&](size_t at, size_t time, int32_t up, int32_t down) {
        const int32_t v = S32(a + at);
        if (v != 0x20) out.push_back({v > 0x20 ? up : down, on(time)});
    };
    const int32_t f = S32(a + 0xb8), speed = S32(a + 0x138);
    level(0x140, 0x1b8, 0x70, 0x71);
    level(0x144, 0x1bc, 0x73, 0x72);
    level(0x14c, 0x1c0, 0x75, 0x74);
    if (f & 2) out.push_back({0x77, on(0x1b0)});
    else if (speed != 0x10) out.push_back({speed < 0x10 ? 0x78 : 0x76, on(0x1b4)});
    if (!(a[0xb4] & 0xc0) && (f & 0x20)) out.push_back({0x79, on(0x1e0)});
    if (f & 0x80) {
        const int32_t q = S32(a + 0x1cc);
        const int32_t lim = Mul((q < 0 ? Add(q, 3) : q) >> 2, S32(B + 0x7de0));
        out.push_back({bt.language == 2 ? 0xb4 : 0x7a, S32(B + 0x7de0) <= lim || (B[0x7dbc] & 1)});
    }
    if (S32(a + 0x220) >= 1)
        for (int k = 0; k < 8; ++k)
            if (a[0x224] & (1 << k)) out.push_back({0x7b + k, true});
    return out;
}

// PARITY: GLUE-ADAPTER accessor (T130): the party window's row actor (MemberRow's ActAt, in use)
const uint8_t *PartyActAt(const Battle &bt, int32_t row) {
    if (row < 0 || row >= PartyRows(bt)) return nullptr;
    const uint8_t *a = ActAt(bt, row);
    return a[0] ? a : nullptr;
}

// PARITY: VERIFIED BattleClass::DrawPlayerErrorStatus2Msg @ 0x396de4..0x396ee4; emu_btlwin
void DrawPlayerErrorStatus2Msg(Gfx &g, const uint8_t *a, int32_t x, int32_t y) {
    const int32_t s = S32(a + 0xb4), f = S32(a + 0xb8);
    int32_t msg;
    if (s & 0x80) msg = 0x11f;
    else if (f & 1) msg = 0x127;
    else if (s & 0x1000) msg = 0x124;
    else if (s & 0x800) msg = 0x123;
    else if (s & 0x200) msg = 0x121;
    else if (s & 0x4000) msg = 0x126;
    else if (s & 0x400) msg = 0x122;
    else if (s & 0x100) msg = 0x120;
    else if (f & 0x40) msg = 0x152;
    else return;
    g.GSetColor(kWhite, true);
    g.DrawString(g.SystemMessage(msg), x, y, 9, true);
}

// The cursor's step of the two-column lists: -1 / 1 left and right, the row width +0x6fc4 up and down.
// PARITY: VERIFIED BattleClass::GetCursorMove @ 0x3959a4..0x395ad8 (KeyTrigger / KeyRepeat / ReserveSE(1) hooks); emu_btlwin
int32_t GetCursorMove(const Battle &bt, bool (*key)(void *, int32_t, bool), void *ctx, bool *se) {
    const auto hit = [&](int32_t mask) { return key(ctx, mask, false) || key(ctx, mask, true); };
    const int32_t row = S32(bt.b.data() + 0x6fc4);
    const int32_t v = hit(0x10010) ? -1 : hit(0x40040) ? 1 : hit(0x20004) ? Sub(0, row) : hit(0x80100) ? row : 0;
    *se = v != 0;
    return v;
}

// PARITY: VERIFIED BattleClass::MovePlayerTargetCursor @ 0x397450..0x3976c0; emu_btlwin
bool MovePlayerTargetCursor(Battle &bt, int32_t dir) {
    uint8_t *B = bt.b.data();
    const uint8_t *cur = At(bt, U64(B + 0x7c60), kActSize);
    const int32_t n = PartyRows(bt);
    if (!cur || n < 1) return false;
    const int32_t from = S32(cur + 4);
    int32_t best = -1, dist = 0x180;
    for (int32_t i = 0; i < n; ++i) {  // the nearest one above / below
        const uint8_t *a = ActAt(bt, i);
        if (i == from || !CanPick(a) || (dir != 1 && dir != 2)) continue;
        const int32_t d = dir == 2 ? Sub(S32(a + 0x640), S32(cur + 0x640)) : Sub(S32(cur + 0x640), S32(a + 0x640));
        if (d > 0 && d < dist) dist = d, best = i;
    }
    if (best < 0 && dir == 1) {  // round: from the other end
        for (int32_t i = n - 1; i >= 0 && best < 0; --i)
            if (i != from && CanPick(ActAt(bt, i))) best = i;
    } else if (best < 0 && dir == 2) {
        for (int32_t i = 0; i < n && best < 0; ++i)
            if (i != from && CanPick(ActAt(bt, i))) best = i;
    }
    if (best < 0) return false;
    W64(B + 0x7c60, bt.base + kActBase + static_cast<uint64_t>(best) * kActSize);
    return true;
}

// PARITY: VERIFIED BattleClass::MoveEnemyTargetCursor @ 0x3976c0..0x397850 (jump table 0x3184bb); emu_btlwin
bool MoveEnemyTargetCursor(Battle &bt, int32_t dir) {
    uint8_t *B = bt.b.data();
    const uint8_t *cur = At(bt, U64(B + 0x7c60), kActSize);
    if (!cur) return false;
    const int32_t from = S32(cur + 4), cx = S32(cur + 0x63c), cy = S32(cur + 0x640);
    const bool vertical = dir == 1 || dir == 2, horizontal = dir == 4 || dir == 8;
    int32_t best = -1, dist = 0x88000;
    for (int32_t i = 5; i < kActors; ++i) {
        const uint8_t *a = ActAt(bt, i);
        if (i == from || !CanPick(a)) continue;
        const int32_t x = S32(a + 0x63c), y = S32(a + 0x640);
        if (!(dir == 1 ? y < cy : dir == 2 ? y > cy : dir == 4 ? x < cx : dir == 8 && x > cx)) continue;
        const int32_t dx = Mul(Sub(x, cx), vertical ? 2 : 1), dy = Mul(Sub(y, cy), horizontal ? 2 : 1);
        const int32_t d = Add(Mul(dy, dy), Mul(dx, dx));
        if (d < dist) dist = d, best = i;
    }
    if (best < 0) return false;
    W64(B + 0x7c60, bt.base + kActBase + static_cast<uint64_t>(best) * kActSize);
    return true;
}

// PARITY: VERIFIED BattleClass::IsTargetModeEnable @ 0x397a04..0x397a70 (jump table 0x3184c3); emu_btlwin
bool IsTargetModeEnable(const Battle &bt, int32_t kind) {
    const uint8_t f = bt.b[0x7c50];
    switch (kind) {
        case 0: return f & 1;
        case 1: return f & 2;
        case 4: return f & 4;
        case 5: return f & 8;
        default: return true;
    }
}

// PARITY: VERIFIED BattleClass::SetTargetBuf_Atk @ 0x39de80..0x39df18; emu_btlwin
void SetTargetBufAtk(Battle &bt) {
    uint8_t *B = bt.b.data();
    ClearTargets(B);
    const int32_t n = S32(B + 0x7f08);
    if (n < 1) return;
    for (size_t i = 0; i < static_cast<size_t>(n); ++i) W64(B + 0x7ea0 + 8 * i, U64(B + 0x7f10 + 8 * i));
    W32(B + 0x7e9c, n);
}

// PARITY: VERIFIED BattleClass::SetTargetBuf_Refrec @ 0x39df18..0x39dff0; emu_btlwin
void SetTargetBufRefrec(Battle &bt) {
    uint8_t *B = bt.b.data();
    ClearTargets(B);
    const int32_t n = S32(B + 0x7f08);
    int32_t count = 0;
    for (int32_t i = 0; i < n; ++i) {
        const uint8_t *t = At(bt, U64(B + 0x7f10 + 8 * static_cast<size_t>(i)), kActSize);
        if (!t || !(t[0xbc] & 4)) continue;
        bool listed = false;
        for (int32_t j = 0; j < count && !listed; ++j) {  // (the entry's own target must be set: 0x39dfb4)
            if (!U64(B + 0x7f10 + 8 * static_cast<size_t>(j))) continue;
            const uint8_t *o = At(bt, U64(B + 0x7ea0 + 8 * static_cast<size_t>(j)), kActSize);
            listed = o && S32(o + 4) == S32(t + 4);
        }
        if (listed) continue;
        W64(B + 0x7ea0 + 8 * static_cast<size_t>(count), U64(B + 0x7f80 + 8 * static_cast<size_t>(i)));
        W32(B + 0x7e9c, ++count);
    }
}

// PARITY: VERIFIED BattleClass::SetTargetBuf_Last @ 0x39dff0..0x39e0e8; emu_btlwin
void SetTargetBufLast(Battle &bt, uint64_t act) {
    uint8_t *B = bt.b.data();
    ClearTargets(B);
    const int32_t n = S32(B + 0x7f08);
    for (size_t i = 0; n >= 1 && i < static_cast<size_t>(n); ++i) {
        const uint64_t p = U64(B + 0x7f10 + 8 * i);
        const uint8_t *t = At(bt, p, kActSize);
        W64(B + 0x7ea0 + 8 * i, t && (t[0xbc] & 4) ? U64(B + 0x7f80 + 8 * i) : p);
    }
    if (n < 1) return;
    W32(B + 0x7e9c, n);
    const uint8_t *from = act ? At(bt, act, kActSize) : nullptr;
    if (!from || (B[0x7df1] & 2)) return;
    for (size_t i = 0; i < static_cast<size_t>(n); ++i)  // who acted on it, and with what
        if (uint8_t *t = Actor(bt, U64(B + 0x7ea0 + 8 * i))) {
            W64(t + 0x4f0, act);
            W32(t + 0x4f8, S32(from + 0x418));
            W32(t + 0x4fc, S32(from + 0x46c));
        }
}

// PARITY: VERIFIED BattleClass::CalcYuukouTarget @ 0x39e154..0x39e274; emu_btlwin
int32_t CalcYuukouTarget(const Battle &bt) {
    const uint8_t *B = bt.b.data();
    int32_t n = 0;
    for (int32_t i = 0; i < S32(B + 0x7f08); ++i) {
        const uint64_t p = U64(B + 0x7f10 + 8 * static_cast<size_t>(i));
        const uint8_t *a = p ? At(bt, p, kActSize) : nullptr;
        n += a && !(a[0xb4] & 0xc0) && !(a[0xb9] & 0xc);
    }
    return n;
}

// PARITY: VERIFIED BattleClass::BSC_SetDrawFlag(BTLACT &, bool) @ 0x3ab968..0x3ab980; emu_btlwin
void BscSetDrawFlagOf(Battle &bt, const uint8_t *act, bool on) {
    if (!act || !act[0]) return;
    if (uint8_t *o = bt.Mem(U64(act + 0x648), 0x90)) o[0x8e] = on;
}

// PARITY: VERIFIED BattleClass::BSC_SetDrawFlag(int, bool) @ 0x3aacdc..0x3aadf4 (jump table 0x3185b8); emu_btlwin
void BscSetDrawFlag(Battle &bt, int32_t who, bool on) {
    const uint8_t *B = bt.b.data();
    if (who == 0) {  // the script's actor (the script entry +0x81c0's +0x81dc)
        const int64_t e = 0x81dc + static_cast<int64_t>(S32(B + 0x81c0)) * 0x2c;
        const int32_t k = e >= 0 && e + 4 <= static_cast<int64_t>(bt.b.size()) ? S32(B + e) : -1;
        if (k >= 0 && k < kActors) BscSetDrawFlagOf(bt, ActAt(bt, k), on);
    } else if (who == 3) {
        for (int32_t i = 0; i < S32(B + 0x7e9c); ++i)
            BscSetDrawFlagOf(bt, At(bt, U64(B + 0x7ea0 + 8 * static_cast<size_t>(i)), kActSize), on);
    } else {
        const int32_t end = who == 1 ? PartyRows(bt) : kActors;
        for (int32_t i = who == 2 ? 5 : 0; i < end; ++i) BscSetDrawFlagOf(bt, ActAt(bt, i), on);
    }
}

}  // namespace ffd::game::btl
