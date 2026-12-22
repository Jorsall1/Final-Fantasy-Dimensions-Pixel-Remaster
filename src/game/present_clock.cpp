// present_clock.cpp -- see present_clock.h.
// PARITY-FILE: ENHANCEMENT the B7 presentation clock (no game state)
#include "game/present_clock.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace ffd::game {

PresentClock::PresentClock() {
    const char *e = std::getenv("FFD_FRAME_GATE_CANARY");
    gate_ = e && *e == '1';
}

// PARITY: ENHANCEMENT fixed-step presentation accumulator (one verified 30 Hz logic step per kStepUnits)
int PresentClock::Feed(double dt_seconds) {
    if (!(dt_seconds > 0.0)) return 0;
    const int64_t du = static_cast<int64_t>(std::llround(dt_seconds * static_cast<double>(kUnitsPerSecond))) *
                       rate_scale_;
    if (gate_) {
        // The old frame gate (canary): MainScene::Run's slot test, 8.333 ms early window, no catch-up.
        now_ += du;
        const int64_t early = kStepUnits / 4;
        if (now_ >= next_ - early) {
            next_ = std::max(next_ + kStepUnits, now_);
            last_tick_ = now_;
            return 1;
        }
        return 0;
    }
    acc_ += du;
    int n = 0;
    while (acc_ >= kStepUnits && n < kMaxCatchUp) {
        acc_ -= kStepUnits;
        ++n;
    }
    if (acc_ >= kStepUnits) acc_ = kStepUnits - 1;  // a hitch longer than the catch-up: drop the rest
    return n;
}

double PresentClock::fraction() const {
    if (gate_) return std::min(0.999, static_cast<double>(now_ - last_tick_) / static_cast<double>(kStepUnits));
    return static_cast<double>(acc_) / static_cast<double>(kStepUnits);
}

VsyncCadence::VsyncCadence() {
    const char *e = std::getenv("FFD_CADENCE_CANARY");
    rate_canary_ = e && *e == '1';
    k1_canary_ = e && std::string(e) == "k1";
}

// PARITY: ENHANCEMENT vsync cadence (presentation timing only)
double VsyncCadence::Smooth(double real_dt, double hz, bool vsync_on) {
    if (hz < 20.0 || real_dt <= 0.0) {
        drift_ = 0.0;
        locked_ = false;
        win_n_ = 0;
        return real_dt;
    }
    const double period = 1.0 / hz;
    // Lock detection (a driver may force vsync while the app asked for none): the phase of each measured present
    // time on the display's period. Vsync-locked presents cluster on one phase (the swap-return jitter spreads it a
    // little: +/- 1.2 ms at 240 Hz still gives ~0.53); free-running frames spread over every phase (~0.13). Locked
    // when the phases' mean resultant length over the last kWindow frames reaches 0.45, unlocked below 0.3.
    // P6: and only while the window's mean interval is at least 0.75 of a period. A forced vsync never presents
    // faster than the display; at thousands of frames a second the whole window lasts about one refresh, so its
    // phases lie together without any vsync, and locking would give every frame a whole period of time.
    meas_t_ = std::fmod(meas_t_ + real_dt, period * 1024.0);
    const double ph = 2.0 * 3.14159265358979323846 * std::fmod(meas_t_, period) / period;
    win_c_[win_i_] = std::cos(ph), win_s_[win_i_] = std::sin(ph), win_dt_[win_i_] = real_dt;
    win_i_ = (win_i_ + 1) % kWindow;
    win_n_ = std::min(win_n_ + 1, kWindow);
    double c = 0.0, sn = 0.0, span = 0.0;
    for (int i = 0; i < win_n_; ++i) c += win_c_[i], sn += win_s_[i], span += win_dt_[i];
    const bool display_rate = rate_canary_ || span >= 0.75 * period * win_n_;
    bool lock = false;
    if (vsync_on) {
        // The driver reports vsync: believed, unless a whole window shows frames faster than the display (vsync
        // forced off in the driver's panel, or a wrong refresh rate).
        lock = win_n_ < kWindow || display_rate;
    } else {
        const double r = std::sqrt(c * c + sn * sn) / kWindow;
        lock = win_n_ == kWindow && display_rate && (locked_ ? r >= 0.3 : r >= 0.45);
    }
    if (lock != locked_) drift_ = 0.0;
    locked_ = lock;
    if (!locked_) return real_dt;
    // Locked: the present times are whole periods apart and the measured times telescope (a late swap return is
    // followed by an early one). Keep the measured-minus-presented time as drift_, present the whole number of
    // periods nearest to it, and feed 5% of the remainder back, so the long-run rate is the real one (e.g. a
    // 59.94 Hz panel reported as 60) while every frame advances the picture by (almost exactly) whole periods.
    // T61 (Milestone 171, measured on the user's PC: in a borderless window ~10 % of the swaps return at once, so frames come
    // faster than the display): a frame that came before its refresh gets no period (k = 0: it shares the refresh with the next
    // one), and a re-baseline never hands out time the frames did not take -- before, every frame got at least one period and
    // the logic ran ~9.5 % fast (32.85 ticks/s). FFD_CADENCE_CANARY=k1: the old rule.
    drift_ += real_dt;
    const double k = std::max(k1_canary_ ? 1.0 : 0.0, std::round(drift_ / period));
    drift_ -= k * period;
    if (std::fabs(drift_) > 2.0 * period) {  // re-baseline (a stall, a mode switch)
        const double out = k * period + drift_;
        drift_ = 0.0;
        return k1_canary_ ? std::max(out, period) : std::max(out, 0.0);
    }
    const double feed = drift_ * 0.05;
    drift_ -= feed;
    return k * period + feed;
}

}  // namespace ffd::game

namespace ffd::game {

// PARITY: ENHANCEMENT B7 pacing simulation (test of the presentation clock)
int RunPacingSim(double hz, bool uncapped, bool reported, double seconds, double fps, bool early) {
    uint32_t rng = 0x2545f491u;
    const auto uni = [&rng](double lo, double hi) {
        rng = rng * 1664525u + 1013904223u;
        return lo + (hi - lo) * static_cast<double>(rng >> 8) / static_cast<double>(1u << 24);
    };
    const bool vsync = !uncapped;
    // (early: the measured times are the swaps' own returns, 0.2 ms of noise)
    const double period = vsync ? 1.0 / hz : 0.0, jit = vsync ? (early ? 0.0002 : 0.0012) : fps > 0.0 ? 0.02 / fps : 0.00005;
    const double un_lo = fps > 0.0 ? 0.7 / fps : 0.0015, un_hi = fps > 0.0 ? 1.3 / fps : 0.0045;
    const double step_s = 1.0 / 30.0;
    PresentClock clock;
    VsyncCadence cad;
    double t = 0.0, m_last = 0.0, p_last = 0.0, t_last = 0.0, frac_last = 0.0, t_tick_last = -1.0;
    uint64_t ticks = 0, frames = 0, ticks_at_1s = 0, nonmono = 0;
    double t_at_1s = -1.0, max_err = 0.0, max_err_rel = 0.0, sp_lo = 1e9, sp_hi = 0.0, max_frame = 0.0;
    for (uint64_t k = 1; t < seconds + 1.0; ++k) {
        // (early, T61: vsync, but ~15 % of the swaps return at once -- the PC's borderless window -- so a frame takes 0.4 ms)
        const double dt_true = vsync && early && uni(0.0, 1.0) < 0.15 ? 0.0004 : vsync ? period * ((k % 600 == 0) ? 2.0 : 1.0) : uni(un_lo, un_hi);
        t += dt_true;
        const double m = t + uni(-jit, jit);
        double raw = m - m_last;
        m_last = m;
        raw = std::clamp(raw, 0.0, 0.1);
        const double dt = cad.Smooth(raw, hz, reported);
        const int n = clock.Feed(dt);
        ticks += static_cast<uint64_t>(n);
        const double frac = clock.fraction();
        const double p = (static_cast<double>(ticks) + frac) * step_s;
        ++frames;
        if (t >= 1.0) {  // after a 1 s warm-up
            if (t_at_1s < 0.0) {
                t_at_1s = t;
                ticks_at_1s = ticks;
            } else {
                const double err = std::fabs((p - p_last) - dt_true);
                max_err = std::max(max_err, err);
                max_err_rel = std::max(max_err_rel, err / dt_true);
                if (n == 0 && (early ? frac < frac_last : frac <= frac_last)) ++nonmono;  // (early: a frame sharing its refresh may stand)
                if (n > 0) {
                    if (t_tick_last >= 0.0) {
                        sp_lo = std::min(sp_lo, t - t_tick_last);
                        sp_hi = std::max(sp_hi, t - t_tick_last);
                    }
                    t_tick_last = t;
                }
                max_frame = std::max(max_frame, dt_true);
            }
        }
        p_last = p, t_last = t, frac_last = frac;
    }
    const double rate = static_cast<double>(ticks - ticks_at_1s) / (t_last - t_at_1s);
    int bad = 0;
    bad += std::fabs(rate - 30.0) > 0.05;
    bad += !early && max_err_rel > 0.10;  // (early: a 0.4 ms frame shares its refresh, the step error is meant)
    bad += nonmono > 0;
    bad += uncapped && cad.locked();  // uncapped frames must never be mistaken for a forced vsync
    bad += !early && (sp_lo < step_s - max_frame - 1e-6 || sp_hi > step_s + max_frame + 1e-6);
    std::printf("pacing-sim: %s%s Hz: %llu frames, %.3f ticks/s over %.1f s, presented-step error max %.3f ms (%.1f%% of "
                "the frame), cadence %s, fraction non-monotonic %llu, tick spacing %.2f..%.2f ms, check %s\n",
                vsync ? (early ? "vsync, swaps returning at once, " : reported ? "vsync " : "forced vsync ") : (reported ? "ignored vsync on " : "uncapped on "), std::to_string(static_cast<int>(hz)).c_str(),
                static_cast<unsigned long long>(frames), rate, t_last - t_at_1s, max_err * 1e3, max_err_rel * 100.0, cad.locked() ? "locked" : "free",
                static_cast<unsigned long long>(nonmono), sp_lo * 1e3, sp_hi * 1e3, bad ? "FAILED" : "passed");
    return bad;
}

}  // namespace ffd::game
