// borderless_test.cpp -- platform/borderless.h on monitor layouts (PHASE2.md T13): the window covers its monitor, is never exactly its
// size, its GL origin (bottom left) is the monitor's, and the hidden row lies on no other monitor unless both sides are taken.
#include "../../src/platform/borderless.h"

#include <cstdio>

using namespace ffd::platform;

int main() {
    const ScreenRect a{0, 0, 3840, 2160}, above{0, -1440, 2560, 1440}, right{3840, 0, 1920, 1080}, left{-1920, 0, 1920, 1080}, below{0, 2160, 1920, 1080};
    const std::vector<std::vector<ScreenRect>> layouts = {{a}, {a, above}, {a, right}, {a, left}, {a, below}, {a, left, right, below}, {a, above, left, below},
                                                          {a, above, right}, {a, {2000, -1080, 1920, 1080}}, {a, a}};
    int bad = 0, n = 0;
    for (const auto &l : layouts) {
        for (size_t at = 0; at < l.size(); ++at, ++n) {
            const ScreenRect &m = l[at];
            const BorderlessPlace p = PlaceOnScreen(l, at, 1);
            const ScreenRect &w = p.window;
            const bool covers = w.x == m.x && w.y + w.h == m.y + m.h && w.w - p.right == m.w && w.h - p.top == m.h;
            const ScreenRect up{m.x, m.y - 1, m.w, 1}, side{m.x + m.w, m.y, 1, m.h}, &extra = p.top ? up : side;
            bool hit = false, u = false, s = false;
            for (size_t i = 0; i < l.size(); ++i)
                if (i != at) hit |= Overlap(l[i], extra), u |= Overlap(l[i], up), s |= Overlap(l[i], side);
            if (!covers || p.top + p.right != 1 || (hit && !(u && s))) ++bad, std::printf("FAILED: layout %zu, monitor %zu\n", static_cast<size_t>(&l - layouts.data()), at);
        }
    }
    const BorderlessPlace exact = PlaceOnScreen({a}, 0, 0);
    if (exact.window.w != a.w || exact.window.h != a.h) ++bad;
    std::printf("borderless: %d places, %d wrong\n", n, bad);
    return bad != 0;
}
