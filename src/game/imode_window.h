// imode_window.h -- the i-mode game's own window box (PHASE2.md STEP 3; tools/imode_menu/README.md, "The window box"): class j, method
// a(Graphics, x, y, w, h) of build 1.7.0 (Gladiator's Hall), drawn at the port's own rectangles (LAYOUT STAYS, LOOK CHANGES):
//   8 blue bands  fillRect(x+3, y+3 + (h-6)*i/8, w-6, (h-6+7)/8), RGB (56 - i*40/7, 56 - i*40/7, 160 - i*72/7), i = 0..7
//   3-line border grey j.n = 180, 248, 120: top, bottom, left, right lines (both ends drawn)
//   4 corners     icon_all (j.a[0], loaded by j's r.a("icon_all.bmp", 0)) 4x4 at (0,40) (4,40) (0,44) (4,44)
// One i-mode pixel = 2 x 2 layout pixels; a rectangle's edges snap to the nearest whole i-mode pixel (at most 1 layout pixel).
// Check: FFD_IMODE_BOX_LOG=1 prints each different box once ("imodebox: box x y w h", then its calls, i-mode pixels); tools/imode_menu/
// check_box.py runs the same rectangles through the jar's own routine (harness/BoxLog.java) and compares: 0 mismatches.
// Canary: FFD_IMODE_BOX_CANARY=1 (band 3's blue one higher) -> must fail.
// Text colours: i-mode's j.a(String, x, y, flags) is one drawString in the colour set before (no shadow); the menus' colours are the ones the
// verified view names (Android's menu colours are i-mode's own values: FFFFFF, 808080, F26522, FFCC00, 00E9FF, 4AFF4A, FE423A, ...).
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <cstdint>
#include <vector>

#include "game/game_core.h"
#include "render/gles1_renderer.h"

namespace ffd::game::imode {

// One call of the routine, in i-mode pixels: 'F' fillRect(a, b, c, d), 'L' drawLine(a, b)-(c, d), 'I' drawImage(icon_all, a, b, src c, d, 4 x 4).
struct BoxCall {
    char kind;
    int a, b, c, d;
    uint32_t argb;  // F / L: the colour set before it
};
// PARITY: ENHANCEMENT i-mode's j.a(Graphics, x, y, w, h) (jar class j, build 1.7.0), checked against the jar under the Java harness
void BoxCalls(int x, int y, int w, int h, std::vector<BoxCall> *out);

// The box at the port's rectangle (layout pixels, absolute), snapped to whole i-mode pixels; `alpha` < 1 only where the verified draw
// passes one (the place-name banner's window, DrawMapName's 0xc8).
void DrawBox(GameCore &game, float x, float y, float w, float h, float alpha = 1.f);
// T34 (Milestone 154, user 2026-12-17): every one-line box at the top of the view (inside height <= 24 i-mode px, top <= 36: the place-name
// banner, the battle's top bar, the menus' title and tab lines, the script button) is a TOP BAR: its fill is ONE solid blue (the jar's band
// 3, the band behind the text: RGB 39 39 130), and the whole bar -- fill, the 3 grey lines, the corner pieces -- is opaque (the banner's
// verified window alpha 0xc8 is Android's window's, not i-mode's bar). The taller windows keep the jar's 8 bands. FFD_TOPBAR_LOG=1 prints
// "imodebar: <screen> ix iy iw ih view vw vh" once per bar (tools/imode_menu/check_topbars.py checks a screenshot's pixels);
// FFD_TOPBAR_CANARY=1 leaves one band (band 0) over the fill's top rows -> the check must fail.
constexpr int kTopBarMaxH = 24, kTopBarMaxY = 36;
constexpr uint32_t kTopBarBlue = 0xff272782u;  // (56 - 3 * 40 / 7, 56 - 3 * 40 / 7, 160 - 3 * 72 / 7)
bool IsTopBar(int iy, int ih);
// The rectangle DrawBox draws for a layout rectangle, in i-mode pixels.
void BoxRect(float x, float y, float w, float h, int *ix, int *iy, int *iw, int *ih);
// FFD_FRAME_LOG=1: "frame: <kind> x y w h" once per different line (THE LEFTOVER SWEEP's end check, tools/imode_menu/check_frames.py).
void FrameLog(const char *kind, float x, float y, float w, float h);
// The screen the boxes drawn in its scope belong to (the log's "frame: imode <screen> ..."; THE LEFTOVER SWEEP's inventory).
struct FrameScreen {
    explicit FrameScreen(const char *screen);
    ~FrameScreen();
    FrameScreen(const FrameScreen &) = delete;
    FrameScreen &operator=(const FrameScreen &) = delete;
    const char *prev;
};

// i-mode's text colours (README "Text colours"): white, the most used; grey 808080.
constexpr uint32_t kTextWhite = 0xffffffffu, kTextGrey = 0xff808080u;
// A text colour of the verified view (RRGGBBAA, -1: none) as i-mode draws it (no shadow); `fallback` (AARRGGBB) when the view names none.
render::Color TextColor(int32_t view_rgba, uint32_t fallback = kTextWhite);
render::Color Argb(uint32_t argb);

}  // namespace ffd::game::imode
