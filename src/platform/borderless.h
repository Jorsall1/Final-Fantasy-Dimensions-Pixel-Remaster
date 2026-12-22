// borderless.h -- where a borderless window lies that the desktop compositor keeps (Milestone 130, PHASE2.md T13).
// A window of exactly the monitor's size is taken as exclusive full screen by the OpenGL driver on Windows: it goes round the
// compositor, so screen recorders see a still picture, and the display switches over (black for recorders) at every change of focus.
// One row or column more, outside the monitor, keeps the window composed. It lies above the monitor, or right of it when another
// monitor is above: there the GL origin (bottom left) stays the monitor's corner, so the picture is the same pixel for pixel. With
// monitors on both sides it lies above (a black line of one pixel at the edge of that monitor).
#pragma once

#include <cstddef>
#include <vector>

namespace ffd::platform {

struct ScreenRect {
    int x = 0, y = 0, w = 0, h = 0;
};

struct BorderlessPlace {
    ScreenRect window;
    int top = 0, right = 0;  // the hidden rows / columns
};

inline bool Overlap(const ScreenRect &a, const ScreenRect &b) {
    return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
}

// `screens`: every monitor (a mirrored one counts once for Windows); `at`: the game's; `extra`: how many rows, 0 = the exact window.
inline BorderlessPlace PlaceOnScreen(const std::vector<ScreenRect> &screens, size_t at, int extra) {
    const ScreenRect &m = screens[at];
    bool above = false, right = false;
    for (size_t i = 0; i < screens.size(); ++i) {
        if (i == at) continue;
        above = above || Overlap(screens[i], {m.x, m.y - extra, m.w, extra});
        right = right || Overlap(screens[i], {m.x + m.w, m.y, extra, m.h});
    }
    if (above && !right) return {{m.x, m.y, m.w + extra, m.h}, 0, extra};
    return {{m.x, m.y - extra, m.w, m.h + extra}, extra, 0};
}

}  // namespace ffd::platform
