// frame_cap.cpp -- see frame_cap.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: ENHANCEMENT the port's frame cap (presentation only)

#include "game/frame_cap.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "game/present_clock.h"

namespace ffd::game::framecap {

namespace {
bool Canary() {  // FFD_CAP_CANARY=1 (or any other word): the pacer without the refresh rule
    static const bool on = std::getenv("FFD_CAP_CANARY") != nullptr && std::string(std::getenv("FFD_CAP_CANARY")) != "trust" &&
                           std::string(std::getenv("FFD_CAP_CANARY")) != "old" &&
                           std::string(std::getenv("FFD_CAP_CANARY")) != "t61";
    return on;
}
bool OldCanary() {  // FFD_CAP_CANARY=old: Milestone 150's pacer (a sleep counted from the swap's return) -> the early swaps' cases fail
    static const bool on = std::getenv("FFD_CAP_CANARY") != nullptr && std::string(std::getenv("FFD_CAP_CANARY")) == "old";
    return on;
}
bool T61OldCanary() {  // FFD_CAP_CANARY=t61: Milestone 170's pacer (no slots for one refresh a picture) -> the at-once swaps' cases fail
    static const bool on = std::getenv("FFD_CAP_CANARY") != nullptr && std::string(std::getenv("FFD_CAP_CANARY")) == "t61";
    return on;
}
bool TrustCanary() {  // FFD_CAP_CANARY=trust: the swap always taken to wait (Milestone 149's pacer)
    static const bool on = std::getenv("FFD_CAP_CANARY") != nullptr && std::string(std::getenv("FFD_CAP_CANARY")) == "trust";
    return on;
}
}  // namespace

// PARITY: ENHANCEMENT T10's rule
int Refreshes(double cap, double hz) {
    if (cap <= 0.0 || hz <= 0.0) return 1;
    const double r = std::round(hz);
    const double rate = std::fabs(hz - r) < 0.1 ? r : hz;
    return std::max(1, static_cast<int>(std::floor(rate / cap + 1e-9)));
}

// PARITY: ENHANCEMENT T10's rule
double Effective(double cap, double hz, bool vsync) {
    if (vsync && hz > 0.0) return hz / Refreshes(cap, hz);
    return cap;
}

// PARITY: ENHANCEMENT the pacer
double Pacer::After(double now, double cap, double hz, bool vsync, double swap) {
    if (vsync && hz > 0.0 && !Canary()) {
        const int n = Refreshes(cap, hz);
        const double p = 1.0 / hz, step = n * p;
        waited_ = (waited_ << 1u | (swap >= 0.1 / hz ? 1u : 0u)) & 0xffu;
        if (seen_ < 8) ++seen_;
        const bool waits = seen_ < 8 || waited_ != 0 || TrustCanary();
        // T61 (Milestone 171): uncapped (and a cap of one refresh a picture) too -- on the user's PC ~10 % of the swaps in a
        // borderless window return at once, and the next picture then came before the refresh (288 pictures a second on 240 Hz,
        // two in one refresh). Every picture gets its own refresh's slot, as T37's caps do.
        if (((cap > 0.0 && n > 1) || !T61OldCanary()) && !OldCanary() && !TrustCanary()) {
            // T37 (Milestone 170): every capped picture meant for a refresh `slot_`, the slots exactly n refreshes apart (absolute
            // deadlines, never a sleep counted from the swap's return: a compositor's swap may return before its refresh). The
            // phase stays the first picture's; only a picture shown clearly after its slot (a swap of the last 16 returned more than
            // half a refresh after it) moves the slots by that once. (Measured on the user's PC, M170: its swaps return ~0.65
            // refresh before the refresh every time, so a correction toward the earliest-looking return made a short picture
            // every 16.)
            next_ = 0.0;
            if (slot_ > 0.0 && now - slot_ < 2.0 * step && slot_ - now < 2.0 * step) {
                late_ = obs_ == 0 ? now - slot_ : std::max(late_, now - slot_);
                if (++obs_ >= 16) {
                    if (late_ > 0.5 * p) slot_ += late_;
                    obs_ = 0;
                }
                slot_ += step;
            } else {
                slot_ = now + step, obs_ = 0;  // (the first picture, or far off: start again from now)
            }
            return slot_ - 0.9 * p;  // (woken a tenth of a refresh after the slot's previous refresh: the picture is ready before the slot)
        }
        slot_ = 0.0, obs_ = 0;
        if (waits) {  // the swap waits for the refresh: n refreshes a picture
            next_ = 0.0;
            return cap <= 0.0 || n <= 1 ? 0.0 : now + (static_cast<double>(n - 1) + 0.2) / hz;
        }
        // (it does not: the same rate by absolute deadlines, n / hz apart)
        next_ = next_ <= 0.0 ? now + n / hz : next_ + n / hz;
        if (next_ < now - 0.05) next_ = now;
        return next_;
    }
    if (cap <= 0.0) return next_ = 0.0;
    // (vsync off, or the canary: absolute deadlines, no drift; far behind: start again from now)
    next_ = next_ <= 0.0 ? now + 1.0 / cap : next_ + 1.0 / cap;
    if (next_ < now - 0.05) next_ = now;
    return next_;
}

// PARITY: ENHANCEMENT test tooling (--pacing-sim)
int RunCapSim(double hz, double cap, bool vsync, double seconds, bool waits, int early) {
    uint32_t rng = 0x9e3779b9u;
    const auto uni = [&rng](double lo, double hi) {
        rng = rng * 1664525u + 1013904223u;
        return lo + (hi - lo) * static_cast<double>(rng >> 8) / static_cast<double>(1u << 24);
    };
    const double period = 1.0 / hz;
    Pacer pacer;
    PresentClock clock;
    VsyncCadence cad;
    double t = 0.0, t_prev = 0.0, shown_prev = 0.0;
    int64_t vb = 0;
    uint64_t frames = 0, ticks = 0, ticks_1s = 0, frames_1s = 0;
    double t_1s = -1.0, max_err_rel = 0.0;
    int held_lo = 1 << 30, held_hi = 0, discards = 0;
    double swap = 0.0;
    while (t < seconds) {
        const double dl = pacer.After(t, cap, hz, vsync, swap);
        const double start = std::max(t, dl);
        const double submit = start + uni(0.0008, std::min(0.003, period * 0.55));
        double shown = submit;
        bool at_once = false;
        if (vsync && waits) {
            int64_t v = static_cast<int64_t>(std::ceil(submit / period - 1e-9));
            if (early == 3 && v <= vb) {  // (T61: a picture that overtakes the queued one replaces it: two pictures in one refresh)
                v = vb;
                if (t_1s >= 0.0) ++discards;
            } else {
                if (v <= vb) v = vb + 1;
                const int held = static_cast<int>(v - vb);
                vb = v;
                if (t_1s >= 0.0) held_lo = std::min(held_lo, held), held_hi = std::max(held_hi, held);
            }
            shown = static_cast<double>(v) * period;
            at_once = early == 3 && uni(0.0, 1.0) < 0.15;
        }
        double back = at_once ? submit + uni(0.0001, 0.0004) : shown + (vsync && waits ? uni(0.0, 0.0006) : 0.0);  // (the swap's return)
        if (vsync && waits && (early == 1 || early == 2)) {  // T37: a compositor's swap returns 0..1 refresh before the refresh it shows the picture on
            const double u = early == 2 && uni(0.0, 1.0) < 0.5 ? 0.0 : uni(0.0, 1.0);
            back = std::max(submit, shown - u * period);
        }
        swap = back - submit;
        t = back;
        const double dt = early == 1 || early == 2 ? std::clamp(shown - shown_prev, 0.0, 0.1)  // (early: the clock fed by the shown pictures; ticks checked as before)
                                : cad.Smooth(std::clamp(t - t_prev, 0.0, 0.1), vsync ? hz : 0.0, vsync);
        t_prev = t;
        ticks += static_cast<uint64_t>(clock.Feed(dt));
        ++frames;
        if (t >= 1.0) {
            if (t_1s < 0.0) {
                t_1s = t, ticks_1s = ticks, frames_1s = frames;
            } else {
                const double real = shown - shown_prev;
                if (real > 0.0) max_err_rel = std::max(max_err_rel, std::fabs(dt - real) / real);
            }
        }
        shown_prev = shown;
    }
    const double span = t - t_1s;
    const double tick_rate = static_cast<double>(ticks - ticks_1s) / span, fps = static_cast<double>(frames - frames_1s) / span;
    const int n = Refreshes(cap, hz);
    int bad = 0;
    bad += std::fabs(tick_rate - 30.0) > 0.05;
    if (vsync && waits) {
        bad += held_lo != held_hi || held_lo != (cap > 0.0 ? n : 1);
        bad += max_err_rel > 0.10;
    } else if (vsync) {  // (the swap does not wait: the rule's rate all the same, uncapped = the monitor's)
        const double want = hz / n;
        bad += std::fabs(fps - want) > want * 0.005;
    } else if (cap > 0.0) {
        bad += std::fabs(fps - cap) > cap * 0.005;
    }
    if (early) bad -= max_err_rel > 0.10;  // (the presented-step error is the cadence's, which early swaps do not feed)
    bad += discards > 0;  // (T61: never two pictures in one refresh)
    std::printf("pacing-sim: cap %s on %.2f Hz, vsync %s: %.2f fps (rule %.2f), each picture %d..%d refreshes, %.3f ticks/s, "
                "presented-step error %.1f%%, %d pictures replaced in their refresh, check %s\n",
                cap > 0.0 ? std::to_string(static_cast<int>(cap)).c_str() : "uncapped", hz,
                vsync ? (!waits ? "on (the swap does not wait)" : early == 1 ? "on (the swap returns early)" : early == 2 ? "on (half the swaps return early)" : early == 3 ? "on (15% of the swaps return at once)" : "on") : "off", fps,
                Effective(cap, hz, vsync), vsync && waits ? held_lo : 0, vsync && waits ? held_hi : 0, tick_rate, max_err_rel * 100.0,
                discards, bad ? "FAILED" : "passed");
    return bad;
}

}  // namespace ffd::game::framecap
