// imode_window.cpp -- see imode_window.h.
//
// This software may be modified and distributed under the terms of the MIT license.

#include "game/pad_crawl.h"
#include "game/imode_window.h"
#include "game/event_sweep.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <string>
#include <algorithm>
#include <tuple>

#include "game/imode_sys.h"
#include "game/text_room.h"

namespace ffd::game::imode {

namespace {
// PARITY: GLUE-ADAPTER a colour at the verified draw's alpha
render::Color Faded(render::Color c, float alpha) { return c.a *= alpha, c; }
const char *g_screen = nullptr;
}  // namespace

// PARITY: ENHANCEMENT test log scope
FrameScreen::FrameScreen(const char *screen) : prev(g_screen) { g_screen = screen; }
// PARITY: ENHANCEMENT test log scope
FrameScreen::~FrameScreen() { g_screen = prev; }

// PARITY: ENHANCEMENT test log (Milestone 153, THE LEFTOVER SWEEP's end check): FFD_FRAME_LOG=1 prints each different window / box / backdrop
// drawn once: "frame: <kind> x y w h" (kind imode = this box; gradient = a gradient fill, render/gles1_renderer's hook, with its tag)
void FrameLog(const char *kind, float x, float y, float w, float h) {
    static const bool on = std::getenv("FFD_FRAME_LOG") != nullptr;
    if (!on) return;
    static std::set<std::string> seen;
    char b[160];
    std::snprintf(b, sizeof b, "frame: %s %s %.0f %.0f %.0f %.0f\n", kind, g_screen ? g_screen : "other", x, y, w, h);
    if (seen.insert(b).second) std::fputs(b, stdout);
}

// PARITY: ENHANCEMENT i-mode's j.a(Graphics, x, y, w, h) (jar class j, build 1.7.0, bytecode 0..314), checked by tools/imode_menu/check_box.py
void BoxCalls(int x, int y, int w, int h, std::vector<BoxCall> *out) {
    out->clear();
    if (w <= 0 || h <= 0) return;
    static const bool canary = std::getenv("FFD_IMODE_BOX_CANARY") != nullptr;
    const auto rgb = [](int r, int g, int b) { return 0xff000000u | static_cast<uint32_t>(r) << 16 | static_cast<uint32_t>(g) << 8 | static_cast<uint32_t>(b); };
    for (int i = 0; i < 8; ++i) {
        const uint32_t c = rgb(56 - i * 40 / 7, 56 - i * 40 / 7, 160 - i * 72 / 7) + (canary && i == 3 ? 1u : 0u);
        out->push_back({'F', x + 3, y + 3 + (h - 6) * i / 8, w - 6, (h - 6 + 7) / 8, c});
    }
    static const int kBorder[3] = {180, 248, 120};  // j.n
    for (int i = 0; i < 3; ++i) {
        const uint32_t c = rgb(kBorder[i], kBorder[i], kBorder[i]);
        out->push_back({'L', x + 3, y + i, x + w - 3, y + i, c});
        out->push_back({'L', x + 3, y + h - 3 + i, x + w - 3, y + h - 3 + i, c});
        out->push_back({'L', x + i, y + 3, x + i, y + h - 3, c});
        out->push_back({'L', x + w - 3 + i, y + 3, x + w - 3 + i, y + h - 3, c});
    }
    out->push_back({'I', x, y, 0, 40, 0});
    out->push_back({'I', x + w - 4, y, 4, 40, 0});
    out->push_back({'I', x, y + h - 4, 0, 44, 0});
    out->push_back({'I', x + w - 4, y + h - 4, 4, 44, 0});
}

// PARITY: GLUE-ADAPTER an i-mode colour (AARRGGBB) for the renderer
render::Color Argb(uint32_t argb) {
    const auto f = [argb](int shift) { return static_cast<float>(argb >> shift & 0xffu) / 255.f; };
    return {f(16), f(8), f(0), f(24)};
}

// PARITY: GLUE-ADAPTER the verified view's colour (RRGGBBAA; Android's menu colours are i-mode's own values) for the renderer
render::Color TextColor(int32_t view_rgba, uint32_t fallback) {
    if (view_rgba == -1) return Argb(fallback);
    const uint32_t c = static_cast<uint32_t>(view_rgba);
    return Argb((c & 0xffu) << 24 | c >> 8);
}

// PARITY: GLUE-ADAPTER the layout rectangle on whole i-mode pixels
void BoxRect(float x, float y, float w, float h, int *ix, int *iy, int *iw, int *ih) {
    *ix = static_cast<int>(std::lround(x * 0.5f)), *iy = static_cast<int>(std::lround(y * 0.5f));
    *iw = static_cast<int>(std::lround((x + w) * 0.5f)) - *ix, *ih = static_cast<int>(std::lround((y + h) * 0.5f)) - *iy;
}

// PARITY: ENHANCEMENT (Milestone 154, PHASE2.md T34) a one-line box at the top of the view: the place-name banner, the battle's top bar,
// the menus' title / tab lines, the script button
bool IsTopBar(int iy, int ih) { return ih <= kTopBarMaxH && iy <= kTopBarMaxY; }

// PARITY: ENHANCEMENT the port's pixel backend for i-mode's box (one i-mode pixel = 2 x 2)
void DrawBox(GameCore &game, float x, float y, float w, float h, float alpha) {
    int ix = 0, iy = 0, iw = 0, ih = 0;
    BoxRect(x, y, w, h, &ix, &iy, &iw, &ih);
    FrameLog("imode", static_cast<float>(ix), static_cast<float>(iy), static_cast<float>(iw), static_cast<float>(ih));
    AddC1Known("window", x, y, x + w, y + h, game.view().vw, game.view().vh);  // (C1, M208: i-mode's box = MENUS = I-MODE, approved)
    textroom::Window(ix, iy, iw, ih, g_screen);
    crawl::Screen(g_screen);
    std::vector<BoxCall> calls;
    BoxCalls(ix, iy, iw, ih, &calls);
    static const bool log = std::getenv("FFD_IMODE_BOX_LOG") != nullptr;
    static std::set<std::tuple<int, int, int, int>> seen;
    if (log && seen.insert({ix, iy, iw, ih}).second) {
        std::string s = "imodebox: box " + std::to_string(ix) + " " + std::to_string(iy) + " " + std::to_string(iw) + " " + std::to_string(ih) + "\n";
        for (const BoxCall &c : calls) {
            char b[96];
            if (c.kind == 'I')
                std::snprintf(b, sizeof b, "imodebox: I %d %d %d %d 4 4 icon_all\n", c.a, c.b, c.c, c.d);
            else
                std::snprintf(b, sizeof b, "imodebox: %c %d %d %d %d %08X\n", c.kind, c.a, c.b, c.c, c.d, c.argb);
            s += b;
        }
        std::fputs(s.c_str(), stdout);
    }
    const render::Texture *icons = syspic::SheetArt(game.assets(), 0);
    const bool bar = IsTopBar(iy, ih);
    if (bar) {  // T34: one solid blue over the fill, opaque (the frame too); the jar's 8 bands are not drawn
        static const bool canary = std::getenv("FFD_TOPBAR_CANARY") != nullptr;
        alpha = std::min(1.f, alpha * 255.f / 200.f);  // (the banner's verified 0xc8 = fully shown -> opaque; a lower value still fades)
        const uint32_t blue = kTopBarBlue;
        render::FillRect(2.f * static_cast<float>(ix + 3), 2.f * static_cast<float>(iy + 3), 2.f * static_cast<float>(iw - 6),
                         2.f * static_cast<float>(ih - 6), Faded(Argb(blue), alpha));
        if (canary)  // one band left (band 0's blue over the fill's top rows) -> check_topbars.py must fail
            render::FillRect(2.f * static_cast<float>(ix + 3), 2.f * static_cast<float>(iy + 3), 2.f * static_cast<float>(iw - 6), 2.f * 2.f,
                             Argb(calls[0].argb));
        static const bool barlog = std::getenv("FFD_TOPBAR_LOG") != nullptr;
        static std::set<std::tuple<int, int, int, int, int, int>> bars;
        const render::Viewport &v = game.view();
        if (barlog && bars.insert({ix, iy, iw, ih, v.vw, v.vh}).second)
            std::printf("imodebar: %s %d %d %d %d view %d %d\n", g_screen ? g_screen : "other", ix, iy, iw, ih, v.vw, v.vh);
    }
    for (const BoxCall &c : calls) {
        switch (c.kind) {
            case 'F':
                if (bar) break;
                render::FillRect(2.f * static_cast<float>(c.a), 2.f * static_cast<float>(c.b), 2.f * static_cast<float>(c.c),
                                 2.f * static_cast<float>(c.d), Faded(Argb(c.argb), alpha));
                break;
            case 'L': {  // (horizontal or vertical; both ends drawn)
                const int x0 = std::min(c.a, c.c), y0 = std::min(c.b, c.d);
                render::FillRect(2.f * static_cast<float>(x0), 2.f * static_cast<float>(y0), 2.f * static_cast<float>(std::abs(c.c - c.a) + 1),
                                 2.f * static_cast<float>(std::abs(c.d - c.b) + 1), Faded(Argb(c.argb), alpha));
                break;
            }
            case 'I':
                if (icons)
                    render::DrawSpriteRegion(*icons, render::Rect{c.c, c.d, 4, 4}, 2.f * static_cast<float>(c.a), 2.f * static_cast<float>(c.b), 2.f,
                                             false, {1.f, 1.f, 1.f, alpha});
                break;
            default: break;  // (BoxCalls makes only F / L / I)
        }
    }
}

}  // namespace ffd::game::imode
