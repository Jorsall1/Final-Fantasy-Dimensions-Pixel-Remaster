// field_window.h -- what the field draws over the map (Milestone 107): the message window's name plate and text, the gil
// window, the field timer, the screen filter, and SceneDraw, the field's picture per mode.
//
// Verified 1:1 against libjniproxy.so under unicorn (tools/parity/emu_scene.py):
//   FieldClass::SceneDraw             @ 0x3b0328..0x3b0598
//   FieldClass::DrawMessageName       @ 0x3c52ac..0x3c53d4
//   FieldClass::DrawMessageText       @ 0x3c53d4..0x3c5724
//   FieldClass::DrawMessageIcon       @ 0x3c5724..0x3c5804 (no caller: DrawMessage has it inline)
//   FieldClass::DrawMessageWindow     @ 0x3c5804..0x3c5828 (no caller)
//   FieldClass::DrawMessageSelect     @ 0x3c58b0..0x3c58c8
//   FieldClass::DrawScreenFilter      @ 0x3ca2f8..0x3ca510
//   FieldClass::InitTimerInfo         @ 0x3ca510..0x3ca51c
//   FieldClass::MoveTimer             @ 0x3ca51c..0x3ca5e8
//   FieldClass::DrawTimer             @ 0x3ca5e8..0x3ca910
//   FieldClass::DrawMoneyWindow       @ 0x3ca910..0x3caa60
//   MenuClass::GetNumberString        @ 0x410630..0x4107f4
//
// Positions are the original's 640 x 384; the colours are GetColor's r << 24 | g << 16 | b << 8 | a.
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "game/field_msg.h"

namespace ffd::game::fieldwin {

class Gfx {
public:
    virtual ~Gfx() = default;
    virtual void FontSize(int32_t px) = 0;                                       // MtxFont::SetSize(px, false)
    virtual int32_t StringWidth(const std::optional<std::string> &s) = 0;        // GameClass::GetStringWidth
    virtual void Window(int32_t x, int32_t y, int32_t w, int32_t h, int32_t alpha) = 0;  // GameClass::DrawWindow
    // MtxGraphics3D::DrawString in `rgba`; anchor bits: 1 left, 2 centre, 4 right, 8 top, 0x10 middle.
    virtual void String(const std::optional<std::string> &s, int32_t x, int32_t y, int32_t anchor, int32_t rgba) = 0;
    virtual void Scissor(int32_t x, int32_t y, int32_t w, int32_t h) = 0;
    virtual void ResetScissor() = 0;
    virtual void FillRect(int32_t x, int32_t y, int32_t w, int32_t h, int32_t rgba) = 0;
    // The corner colours of FillRect(8 arguments): top left, top right, bottom left, bottom right.
    virtual void FillRect4(int32_t x, int32_t y, int32_t w, int32_t h, const int32_t (&c)[4]) = 0;
    virtual void FillCircle(int32_t x, int32_t y, float r, int32_t inner, int32_t outer, int32_t segments) = 0;
    virtual void Icon(int32_t id, float x, float y, int32_t a, int32_t b, int32_t c, int32_t d) = 0;  // GameClass::DrawIcon
    virtual std::string SystemMessage(int32_t id) = 0;                           // GameClass::GetSystemMessage
    virtual void SelectWidget() = 0;                                             // MenuWidget::Draw([F+0xfc00])
};

void DrawMessageName(Gfx &g, const fieldmsg::State &s, int32_t x, int32_t y);
void DrawMessageText(Gfx &g, const fieldmsg::Const &k, const fieldmsg::State &s, int32_t x, int32_t y);
void DrawMessageIcon(Gfx &g, const fieldmsg::Const &k, const fieldmsg::State &s, int32_t x, int32_t y);
void DrawMessageWindow(Gfx &g, int32_t x, int32_t y);
void DrawMessageSelect(Gfx &g, const fieldmsg::State &s);
// The first line DrawMessageText draws and its y (the port's tests and interpolation ask for it).
int32_t MessageTextY(const fieldmsg::Const &k, const fieldmsg::State &s, int32_t y);

// FieldClass+0xdb88: mode (0 off, 1 two side bands, 2 a ring), the colour, the strength (0..2).
struct Filter {
    int32_t mode = 0;
    int32_t rgba = 0;
    float strength = 0.f;
};
void DrawScreenFilter(Gfx &g, const Filter &f);

// FieldClass+0 / +4 / +8: bit 0 counting, 1 shown, 2 counts up, 3 the intro; ticks left; the intro's tick.
struct Timer {
    uint8_t flags = 0;
    int32_t ticks = 0;
    int32_t intro = 0;
};
struct TimerConst {
    uint8_t r = 0, g = 0, b = 0;  // field_constant +0x64..+0x66: a stopped timer's colour
    uint8_t blink = 0;            // +0x67
    int32_t limit = 0;            // +0x5f (big-endian s32)
};
void InitTimerInfo(Timer &t);
void MoveTimer(Timer &t, const TimerConst &k);
void DrawTimer(Gfx &g, const Timer &t, const TimerConst &k, int32_t mode_ticks);

void DrawMoneyWindow(Gfx &g, bool shown, int32_t pos, int32_t money);

// The digits are system messages 0xe6..0xef; `pad`: leading zeros.
std::string GetNumberString(Gfx &g, int32_t v, int32_t digits, bool pad);

// SceneDraw's words.
struct SceneWords {
    int32_t mode = 0;                 // +0xc18
    int32_t c38 = 0, c3c = 0;         // the menu pause's phase and tick
    uint8_t c40 = 0;                  // the fade in after a map load
    int32_t c44 = 0, c48 = 0;
    int32_t fb90 = 0, fb94 = 0, fb98 = 0, fb9c = 0;  // the encounter effect
};
class SceneGfx {
public:
    virtual ~SceneGfx() = default;
    virtual void DrawMainProcess() = 0;
    virtual void DrawFade() = 0;  // FieldClass::DrawFade(F+0x40)
    virtual void DrawEncountEffect(int32_t tick, int32_t length, int32_t a, int32_t b) = 0;
    virtual void DrawConnectCertify() = 0;
    virtual void FillBlack(int32_t alpha) = 0;  // the whole 640 x 384 screen
};
void SceneDraw(SceneGfx &g, const SceneWords &w);
// The view size SceneDraw stores at F+0xc / +0x10: the window's width / height over its scale (App+0x178 / +0x17c / +0x184).
void SceneViewSize(float w, float h, float scale, float *out_w, float *out_h);

extern bool g_canary;  // the menu pause fades over 6 ticks instead of 7

}  // namespace ffd::game::fieldwin
