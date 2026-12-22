// interp_probe.cpp -- see interp_probe.h.
// PARITY-FILE: ENHANCEMENT the B6 render-interpolation check (test instrumentation, no game state)
#include "game/interp_probe.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>

namespace ffd::game::interp {
namespace {

struct Last {
    uint64_t frame = ~0ull;
    uint64_t tick = 0;
    float drawn = 0.f, prev = 0.f, cur = 0.f;
};
struct Group {
    uint64_t samples = 0, moving = 0, repeats = 0, outside = 0, breaks = 0;
    float max_step = 0.f;
};

bool g_on = false;
uint64_t g_frame = 0, g_tick = 0;
float g_alpha = 0.f;
std::map<std::string, Last> g_last;
std::map<std::string, Group> g_groups;
int g_logged = 0;
double g_fpt = 2.0;
struct ScreenLast {
    uint64_t frame = ~0ull, tick = 0;
    float win[2] = {}, map[2] = {}, d[2] = {}, md[2] = {};
};
struct ScreenGroup {
    uint64_t checked = 0, screen_bad = 0, map_bad = 0, still = 0, tile_bad = 0;
    float max_screen_err = 0.f, max_map_err = 0.f;
};
std::map<std::string, ScreenLast> g_slast;
std::map<std::string, ScreenGroup> g_sgroups;

// The group: the channel name up to its first '#' or '.' (e.g. "actor#3.x" -> "actor").
std::string GroupOf(const std::string &c) {
    const size_t p = c.find_first_of("#.");
    return p == std::string::npos ? c : c.substr(0, p);
}

}  // namespace

void Enable() { g_on = true; }
bool Enabled() { return g_on; }

void BeginFrame(uint64_t tick, float alpha) {
    ++g_frame;
    g_tick = tick;
    g_alpha = alpha;
}

// PARITY: ENHANCEMENT the B6 render-interpolation check (port renderer instrumentation)
void Sample(const std::string &channel, float drawn, float prev, float cur, bool cut) {
    if (!g_on) return;
    Group &g = g_groups[GroupOf(channel)];
    ++g.samples;
    Last &l = g_last[channel];
    const float lo = std::min(prev, cur), hi = std::max(prev, cur);
    const bool moving = hi - lo > 1e-3f;
    // A frame inside the same tick as this channel's previous frame, both moving between the same two values.
    if (moving && l.frame + 1 == g_frame && l.tick == g_tick && l.prev == prev && l.cur == cur && g_alpha > 0.f) {
        ++g.moving;
        const float step = std::fabs(drawn - l.drawn);
        g.max_step = std::max(g.max_step, step);
        if (step < 1e-5f) {
            ++g.repeats;
            if (g_logged++ < 12)
                std::printf("interp: repeat %s at tick %llu alpha %.3f: %.3f (ticks %.3f -> %.3f)\n", channel.c_str(),
                            static_cast<unsigned long long>(g_tick), g_alpha, drawn, prev, cur);
        }
    }
    // The tick chain: on the first frame of the next tick, this tick's start value is the last tick's end value
    // (a sync that overwrote prev mid-tick leaves prev == cur: no interpolation at all). A change over 16 px is a
    // deliberate cut (a warp / map load), not a break.
    if (!cut && l.frame + 1 == g_frame && g_tick == l.tick + 1) {
        const float d = std::fabs(prev - l.cur);
        if (d > 1e-3f && d <= 16.f) {
            ++g.breaks;
            if (g_logged++ < 12)
                std::printf("interp: break %s at tick %llu: starts at %.3f, the last tick ended at %.3f\n",
                            channel.c_str(), static_cast<unsigned long long>(g_tick), prev, l.cur);
        }
    }
    if (drawn < lo - 1e-3f || drawn > hi + 1e-3f) {
        ++g.outside;
        if (g_logged++ < 12)
            std::printf("interp: outside %s at tick %llu alpha %.3f: %.3f not in [%.3f, %.3f]\n", channel.c_str(),
                        static_cast<unsigned long long>(g_tick), g_alpha, drawn, lo, hi);
    }
    l = {g_frame, g_tick, drawn, prev, cur};
}

void SetFramesPerTick(double f) { g_fpt = f > 0.0 ? f : 1.0; }

// PARITY: ENHANCEMENT the B7 screen-step check (port renderer instrumentation)
void ScreenPos(const std::string &chara, float win_x, float win_y, float map_x, float map_y, float d_x, float d_y,
               float md_x, float md_y, bool cut, bool tick_only) {
    if (!g_on) return;
    ScreenLast &l = g_slast[chara];
    const ScreenLast cur{g_frame, g_tick, {win_x, win_y}, {map_x, map_y}, {d_x, d_y}, {md_x, md_y}};
    // A map origin jump over a cell (16 virtual px at up to 8x) is a cut too (a map load before the first tick).
    cut = cut || std::fabs(map_x - l.map[0]) > 128.f || std::fabs(map_y - l.map[1]) > 128.f || (tick_only && l.tick != g_tick);
    if (!cut && l.frame + 1 == g_frame) {
        ScreenGroup &g = g_sgroups[chara == "hero" ? "hero" : chara.compare(0, 5, "actor") == 0 ? "actor" : "chara"];
        for (int a = 0; a < 2; ++a) {
            const float on = (cur.win[a] - cur.map[a]) - (l.win[a] - l.map[a]);
            if (cur.d[a] == 0.f && l.d[a] == 0.f) {  // (whatever the ground does: P12, the shake)
                ++g.still;
                if (std::fabs(on) > 1e-3f) {
                    ++g.tile_bad;
                    if (g_logged++ < 12)
                        std::printf("interp: tile offset %s axis %d at tick %llu: moved %.3f px against the map\n",
                                    chara.c_str(), a, static_cast<unsigned long long>(g_tick), on);
                }
            }
            if (l.d[a] != cur.d[a] || l.md[a] != cur.md[a] || g_alpha <= 0.f) continue;  // motion changed
            const float fpt = static_cast<float>(g_fpt);
            const float s_step = cur.win[a] - l.win[a], m_step = (cur.win[a] - cur.map[a]) - (l.win[a] - l.map[a]);
            const float s_err = std::fabs(s_step - (cur.d[a] + cur.md[a]) / fpt);
            const float m_err = std::fabs(m_step - cur.d[a] / fpt);
            ++g.checked;
            g.max_screen_err = std::max(g.max_screen_err, s_err);
            g.max_map_err = std::max(g.max_map_err, m_err);
            if (s_err > 1.001f) {
                ++g.screen_bad;
                if (g_logged++ < 12)
                    std::printf("interp: screen step %s axis %d at tick %llu alpha %.3f: %.2f px, want %.2f +/- 1\n",
                                chara.c_str(), a, static_cast<unsigned long long>(g_tick), g_alpha, s_step,
                                (cur.d[a] + cur.md[a]) / fpt);
            }
            if (m_err > 1.001f) {
                ++g.map_bad;
                if (g_logged++ < 12)
                    std::printf("interp: map step %s axis %d at tick %llu alpha %.3f: %.2f px, want %.2f +/- 1\n",
                                chara.c_str(), a, static_cast<unsigned long long>(g_tick), g_alpha, m_step,
                                cur.d[a] / fpt);
            }
        }
    }
    l = cur;
}

int Report() {
    if (!g_on) return 0;
    int bad = 0;
    for (const auto &[name, g] : g_sgroups) {
        std::printf("interp: screen %s: %llu steps checked, screen step err max %.2f px (%llu over 1), map step err "
                    "max %.2f px (%llu over 1), %llu still, %llu tile-offset changes\n",
                    name.c_str(), static_cast<unsigned long long>(g.checked), g.max_screen_err,
                    static_cast<unsigned long long>(g.screen_bad), g.max_map_err,
                    static_cast<unsigned long long>(g.map_bad), static_cast<unsigned long long>(g.still),
                    static_cast<unsigned long long>(g.tile_bad));
        bad += static_cast<int>(g.screen_bad + g.map_bad + g.tile_bad);
    }
    for (const auto &[name, g] : g_groups) {
        std::printf("interp: %s: %llu samples, %llu moving frames, %llu repeats, %llu outside, %llu breaks, max step "
                    "%.3f\n",
                    name.c_str(), static_cast<unsigned long long>(g.samples), static_cast<unsigned long long>(g.moving),
                    static_cast<unsigned long long>(g.repeats), static_cast<unsigned long long>(g.outside),
                    static_cast<unsigned long long>(g.breaks), g.max_step);
        bad += static_cast<int>(g.repeats + g.outside + g.breaks);
    }
    std::printf("interp: %llu rendered frames, check %s\n", static_cast<unsigned long long>(g_frame),
                bad ? "FAILED" : "passed");
    return bad;
}

bool CameraCanary() {
    static const bool on = [] {
        const char *e = std::getenv("FFD_INTERP_CANARY");
        return e && *e == '1';
    }();
    return on;
}

}  // namespace ffd::game::interp
