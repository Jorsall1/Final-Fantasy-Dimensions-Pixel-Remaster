// field_window.cpp -- see field_window.h (Milestone 107).
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: VERIFIED the helpers; emu_scene
#include "game/field_window.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

#include "game/battle_core.h"

namespace ffd::game::fieldwin {

bool g_canary = false;

namespace {

int32_t Add(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) + static_cast<uint32_t>(b)); }
int32_t Sub(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) - static_cast<uint32_t>(b)); }
int32_t Mul(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) * static_cast<uint32_t>(b)); }
int32_t Div(int32_t a, int32_t b) { return b == 0 ? 0 : b == -1 ? Sub(0, a) : a / b; }  // sdiv
int32_t Half(int32_t v) { return (v < 0 ? v + 1 : v) >> 1; }                             // cinc lt; asr 1
int32_t FToI(float v) {
    if (std::isnan(v)) return 0;
    if (v >= 2147483648.f) return std::numeric_limits<int32_t>::max();
    if (v <= -2147483648.f) return std::numeric_limits<int32_t>::min();
    return static_cast<int32_t>(v);
}
int32_t Color(int32_t r, int32_t g, int32_t b, int32_t a) {  // GameClass::GetColor
    return static_cast<int32_t>(static_cast<uint32_t>(r) << 24 | static_cast<uint32_t>(g) << 16 | static_cast<uint32_t>(b) << 8 |
                                static_cast<uint32_t>(a));
}
// A box of `box` with `used` inside: what is left, or half of it.
int32_t Align(int32_t box, int32_t used, bool half) {
    const int32_t r = Sub(box, used);
    return half ? (r < 0 ? r + 1 : r) >> 1 : r;
}

}  // namespace

// PARITY: VERIFIED FieldClass::DrawMessageName @ 0x3c52ac..0x3c53d4 (emu_scene): a plate over the window, the name centred
void DrawMessageName(Gfx &g, const fieldmsg::State &s, int32_t x, int32_t y) {
    if (!s.name || s.name->empty()) return;
    g.FontSize(0x14);
    const int32_t w = std::max(Add(g.StringWidth(s.name), 0x30), 0xa0);
    if (s.pos == 1) y = Sub(y, 0x24);
    else if (s.pos == 0) y = Sub(y, 0x5c);
    x = Add(x, 0x50);
    g.Window(x, y, w, 0x24, 0xc8);
    g.String(s.name, Add(x, Half(w)), Add(y, 0x12), 0x12, -1);
    g.FontSize(0x10);
}

int32_t MessageTextY(const fieldmsg::Const &k, const fieldmsg::State &s, int32_t y) {
    return Add(s.state == 2 ? Add(Div(Mul(s.timer, -0x50), k.scroll_ticks), 0xc) : 0xc, y);
}

// PARITY: VERIFIED FieldClass::DrawMessageText @ 0x3c53d4..0x3c5724 (emu_scene): the window, the page's finished lines (state 2
// scrolls them up), then in state 1 the line being typed
void DrawMessageText(Gfx &g, const fieldmsg::Const &k, const fieldmsg::State &s, int32_t x, int32_t y) {
    g.Window(Add(x, 0x50), y, 0x1e0, 0x5c, 0xc8);
    int32_t ty = MessageTextY(k, s, y);
    g.Scissor(Add(x, 0x52), Add(y, 8), 0x1dc, 0x4d);
    g.FontSize(0x14);
    const int32_t first = Mul(s.page, k.page_lines);
    const int32_t end = std::min(Add(first, s.shown), s.count);
    if (s.align & 0x60) {
        const int32_t used = std::min(Mul(Sub(end, first), 24), 0x44);
        ty = Add(ty, Align(0x44, used, (s.align & 0x20) != 0));
    }
    const auto line = [&s](int32_t i) { return s.lines[static_cast<size_t>(i)]; };
    const auto left = [&](int32_t w) { return s.align & 6 ? Add(Align(0x18c, w, (s.align & 2) != 0), 0x7a) : 0x7a; };
    for (int32_t i = first; i < end; ++i, ty = Add(ty, 24)) {
        const auto t = line(i);
        g.String(t, left(g.StringWidth(t)), ty, 9, -1);
    }
    if (s.state == 1) {
        const auto t = line(end);
        const int32_t tx = left(g.StringWidth(t));
        const std::string full = t.value_or("");
        // (+0x35c is the last byte shown, not a count: 0x3c5668 copies one more)
        if (s.chars < static_cast<int32_t>(full.size())) g.String(full.substr(0, static_cast<size_t>(s.chars) + 1), tx, ty, 9, -1);
        else g.String(t, tx, ty, 9, -1);
    }
    g.FontSize(0x10);
    g.ResetScissor();
}

// PARITY: VERIFIED FieldClass::DrawMessageIcon @ 0x3c5724..0x3c5804 (emu_scene; no caller in 1.2.0)
void DrawMessageIcon(Gfx &g, const fieldmsg::Const &k, const fieldmsg::State &s, int32_t x, int32_t y) {
    if (s.state != 3) return;
    const int32_t up = (s.timer & k.blink_mask) == 0 ? 2 : 0;
    g.Icon(0x95, static_cast<float>(Add(x, 0x220)), static_cast<float>(Add(Add(y, up), 0x56)), 0x24, 0, 0xc8, -0x100);
}

// PARITY: VERIFIED FieldClass::DrawMessageWindow @ 0x3c5804..0x3c5828 (emu_scene; no caller in 1.2.0)
void DrawMessageWindow(Gfx &g, int32_t x, int32_t y) { g.Window(Add(x, 0x50), y, 0x1e0, 0x5c, 0xc8); }

// PARITY: VERIFIED FieldClass::DrawMessageSelect @ 0x3c58b0..0x3c58c8 (emu_scene)
void DrawMessageSelect(Gfx &g, const fieldmsg::State &s) {
    if (s.flags & 8) g.SelectWidget();
}

// PARITY: VERIFIED FieldClass::DrawScreenFilter @ 0x3ca2f8..0x3ca510 (emu_scene): a strength up to 1 widens it, above 1 a
// second layer darkens it
void DrawScreenFilter(Gfx &g, const Filter &f) {
    if (f.mode == 0) return;
    const float wide = 1.f < f.strength ? 1.f : f.strength;
    const float over = f.strength + -1.f;
    const float pos = 0.f > over ? 0.f : over;
    const float second = 1.f < pos ? 1.f : pos;
    const int32_t clear = static_cast<int32_t>(static_cast<uint32_t>(f.rgba) & 0xffffff00u);
    const float a = static_cast<float>(f.rgba & 0xff);
    if (f.mode == 2) {
        float r;
        const uint32_t bits = 0x43be9728u;  // 381.18
        std::memcpy(&r, &bits, 4);
        g.FillCircle(0x140, 0xc0, r, clear, clear | FToI(wide * a), 0x10);
        if (!(second > 0.f)) return;
        const int32_t a2 = FToI(second * a);
        if (a2 >= 1) g.FillCircle(0x140, 0xc0, r, clear, clear | a2, 0x10);
        return;
    }
    if (f.mode != 1) return;
    const int32_t band = FToI(wide * 320.f);
    const auto sides = [&](int32_t c) {
        g.FillRect4(-1, -1, Add(band, 2), 0x182, {c, clear, c, clear});
        g.FillRect4(Sub(0x27f, band), -1, Add(band, 2), 0x182, {clear, c, clear, c});
    };
    sides(f.rgba);
    if (!(second > 0.f)) return;
    const int32_t a2 = FToI(second * a);
    if (a2 >= 1) sides(clear | a2);
}

// PARITY: VERIFIED FieldClass::InitTimerInfo @ 0x3ca510..0x3ca51c (emu_scene)
void InitTimerInfo(Timer &t) { t = Timer{}; }

// PARITY: VERIFIED FieldClass::MoveTimer @ 0x3ca51c..0x3ca5e8 (emu_scene)
void MoveTimer(Timer &t, const TimerConst &k) {
    if (!(t.flags & 2)) return;
    if (t.flags & 1) {
        t.ticks = std::min(std::max(Add(t.ticks, t.flags & 4 ? 1 : -1), 0), k.limit);
        if (t.ticks == 0 || t.ticks == k.limit) t.flags = static_cast<uint8_t>(t.flags & 0xfe);
    }
    if (!(t.flags & 8)) return;
    t.intro = Add(t.intro, 1);
    if (t.intro == 0xf) t.flags = static_cast<uint8_t>((t.flags & 0xf7) | 1);
}

// PARITY: VERIFIED FieldClass::DrawTimer @ 0x3ca5e8..0x3ca910 (emu_scene): it opens in the middle, flashes and slides to the
// corner in 15 ticks, then shows minutes : seconds
void DrawTimer(Gfx &g, const Timer &t, const TimerConst &k, int32_t mode_ticks) {
    if (!(t.flags & 2)) return;
    const bool runs = t.flags & 1;
    int32_t box = Color(0, 0, 0, 0x80);
    int32_t text = runs ? -1 : Color(k.r, k.g, k.b, 0xff);
    int32_t x = 0x22e, y = 0x16e, w = 0x52;
    if (t.flags & 8) {
        const uint32_t n = static_cast<uint32_t>(t.intro);
        if (n <= 4) {
            w = static_cast<int32_t>(n * 0x52 / 5);
            x = (0x280 - w) >> 1;
            y = 0xb7;
        } else if (n <= 9) {
            const int32_t v = static_cast<int32_t>(n - 5);
            text = Color(v * 0x33, v * 0x33, v * 0x33, 0xff);
            const int32_t s = btl::GetSin((v << 7) / 5);
            const int32_t l = Sub(static_cast<int32_t>(static_cast<uint32_t>(s) << 8), s) >> 8;
            box = Color(l, l, l, 0x80);
            x = 0x117;
            y = 0xb7;
        } else {
            text = -1;
            if (n <= 14) {
                x = static_cast<int32_t>((n - 10) * 0x117 / 5) + 0x117;
                y = static_cast<int32_t>((n - 10) * 0xb7 / 5) + 0xb7;
            }
        }
    }
    g.FillRect(x, y, w, 0x12, box);
    if (t.intro < 5) return;
    if (!runs || (mode_ticks & k.blink)) g.String(g.SystemMessage(5), Add(x, 0x21), Add(y, 1), 9, text);
    g.String(GetNumberString(g, t.ticks / 900, 2, true), Add(x, 1), Add(y, 1), 9, text);
    g.String(GetNumberString(g, t.ticks / 15 % 60, 2, true), Add(x, 0x31), Add(y, 1), 9, text);
}

// PARITY: VERIFIED FieldClass::DrawMoneyWindow @ 0x3ca910..0x3caa60 (emu_scene; SpriteClass::GetFontH is the constant 12):
// "%d %s" with system message 0xcb, right-aligned in a 168 x 36 window beside the message window
void DrawMoneyWindow(Gfx &g, bool shown, int32_t pos, int32_t money) {
    if (!shown) return;
    const std::string text = std::to_string(money) + " " + g.SystemMessage(0xcb);
    const int32_t font = 12, h = font + 0x18;
    const int32_t y = pos == 1 ? 0x10c - font : pos == 0 ? 0x5c : 0;
    g.Window(0x28, y, font * 9 + 0x3c, h, 0xc8);
    g.String(text, font * 9 + 0x4c, y + Half(h), 0x14, -1);
}

// PARITY: VERIFIED MenuClass::GetNumberString @ 0x410630..0x4107f4 (emu_scene)
std::string GetNumberString(Gfx &g, int32_t v, int32_t digits, bool pad) {
    std::string out = v < 0 ? "-" : "";
    int32_t div = 1;
    for (int32_t i = 1; i < digits; ++i) div = Mul(div, 10);
    bool seen = pad;
    for (int32_t i = 1; i <= digits; ++i, div /= 10) {
        const int32_t d = Div(v, div) % 10;
        if (d != 0) seen = true;
        if (d != 0 || seen || i == digits) out += g.SystemMessage(Add(d, 0xe6));
    }
    return out;
}

// PARITY: VERIFIED FieldClass::SceneDraw @ 0x3b0328..0x3b0598 (emu_scene; jump table 0x31885c)
void SceneDraw(SceneGfx &g, const SceneWords &w) {
    const int32_t span = g_canary ? 6 : 7;
    switch (static_cast<uint32_t>(Sub(w.mode, 0x10000)) >> 16) {
        case 0: g.DrawFade(); break;
        case 1: case 5: case 15: g.DrawMainProcess(); break;
        case 2: {  // the menu pause: 7 ticks to black, the menu, 7 ticks back
            int32_t a = 0;
            if (w.c38 != 1) {
                g.DrawMainProcess();
                if (w.c38 == 2) a = std::max(0, Sub(span, w.c3c));
                else if (w.c38 == 0) a = std::min(span, w.c3c);
                else break;
                a = Mul(a, 255);
                if (a < 7) break;
                a /= span;
            } else {
                a = 0xff;
            }
            g.FillBlack(a);
            break;
        }
        case 3:
            if (static_cast<uint32_t>(Sub(w.mode, 0x40000)) < 2) g.DrawMainProcess();
            else if (w.mode == 0x40002) g.DrawEncountEffect(w.fb90, w.fb94, w.fb9c, w.fb98);
            break;
        case 4:
            g.DrawMainProcess();
            if (w.mode == 0x50001) g.DrawConnectCertify();
            break;
        default: break;
    }
    if (!w.c40) return;
    const int32_t a = Div(Mul(std::max(0, Sub(w.c48, w.c44)), 255), w.c48);
    if (a >= 1) g.FillBlack(a);
}

// The head of SceneDraw @ 0x3b0338..0x3b03a4.
void SceneViewSize(float w, float h, float scale, float *out_w, float *out_h) {
    *out_w = static_cast<float>(FToI(w * 640.f / scale));
    *out_h = static_cast<float>(FToI(h * 384.f / scale));
}

}  // namespace ffd::game::fieldwin
