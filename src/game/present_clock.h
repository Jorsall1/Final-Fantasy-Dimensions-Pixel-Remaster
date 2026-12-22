// present_clock.h -- Playtest bug B7 (Milestone 101): the PC presentation clock.
//
// The logic runs at the original's 30 Hz (MainScene::Run @ 0x3f678c's 33.333 ms gate, one GameClass::run step per
// accepted frame; verified M93). On the PC the renderer draws at the display rate, so the presentation needs a clock
// that decides, per rendered frame, how many logic ticks to run and how far between the last two ticks to draw:
//   - a fixed-step accumulator kept in exact integer units (1/3 ns: one 30 Hz step = 100,000,000 units), so
//     60 s of frames always run exactly 1800 ticks, evenly spaced, with no floating-point drift;
//   - fraction = accumulator / step, monotonic within a tick;
//   - VsyncCadence: when the frames are vsync-locked (requested, or forced by the driver while the app asked for
//     none), the measured present interval (noisy: swap-return timing) is replaced by the whole number of display
//     periods it spans (phase-locked on the measured clock), with a slow drift correction, so every frame advances
//     the picture by the same time.
// FFD_FRAME_GATE_CANARY=1 replaces the accumulator by the old frame gate (MainScene::Run's: tick when the clock is
// within 8.333 ms of the next 33.333 ms slot, next = max(next + 33.333, now), no catch-up; the fraction = the time
// since the last accepted tick): the B7 pacing simulation must then fail.
//
// PARITY: ENHANCEMENT presentation clock (the logic step itself is the verified 30 Hz GameClass::run step)
#pragma once

#include <cstdint>

namespace ffd::game {

class PresentClock {
public:
    // Exact units: 1 unit = 1/3 ns, so a 1/30 s step is exactly 1e8 units.
    static constexpr int64_t kUnitsPerSecond = 3'000'000'000;
    static constexpr int64_t kStepUnits = kUnitsPerSecond / 30;
    // Never spiral after a hitch: at most this many ticks of catch-up per frame.
    static constexpr int kMaxCatchUp = 8;

    PresentClock();
    // Feeds one rendered frame's interval (seconds; already clamped by the caller); returns the ticks to run now.
    int Feed(double dt_seconds);
    // How far the picture is between the last two ticks: [0, 1).
    double fraction() const;
    // FFD_TICK_CANARY (M93): the step rate doubled (the real-time pacing check must reject it).
    void set_rate_scale(int s) { rate_scale_ = s; }
    bool gate_canary() const { return gate_; }

private:
    int64_t acc_ = 0;  // accumulator (units)
    int rate_scale_ = 1;
    // The old frame gate (canary only).
    bool gate_ = false;
    int64_t now_ = 0, next_ = 0, last_tick_ = 0;
};

// Vsync cadence: turns a measured present interval into the presented one.
class VsyncCadence {
public:
    // real_dt: the measured interval; hz: the display's refresh rate (0 = unknown); vsync_on: the swap interval the
    // driver reports (a driver may force vsync while reporting 0: the cadence then locks on its own once the
    // intervals cluster on whole periods).
    double Smooth(double real_dt, double hz, bool vsync_on);
    bool locked() const { return locked_; }

private:
    double drift_ = 0.0;   // measured minus presented time (locked)
    double meas_t_ = 0.0;  // the measured present time (mod 1024 periods), for the phase
    // Lock detection for a driver-forced vsync: the present times' phases on the display period (see Smooth).
    static constexpr int kWindow = 64;
    double win_c_[kWindow] = {}, win_s_[kWindow] = {}, win_dt_[kWindow] = {};
    int win_n_ = 0, win_i_ = 0;
    bool locked_ = false;
    bool rate_canary_ = false;  // FFD_CADENCE_CANARY=1: locks without the rate condition (P6's bug)
    bool k1_canary_ = false;    // FFD_CADENCE_CANARY=k1: every frame at least one period (T61's bug)

public:
    VsyncCadence();
};

}  // namespace ffd::game

namespace ffd::game {
// --pacing-sim (B7 test): feeds 60 s of synthetic present times through VsyncCadence + PresentClock -- vsync at
// the display rate `hz` (swap-return jitter +/- 1.2 ms, a missed vsync every 600 frames; `reported` = false: a
// driver-forced vsync the swap interval does not report) or uncapped on an `hz` display (intervals 1.5..4.5 ms,
// +/- 0.05 ms measurement jitter) -- and checks: 30.00 +/- 0.05 ticks/s over the 60 s; each frame's
// presented time step equals its real present interval within 10%; the fraction is monotonic inside a tick; ticks
// are spaced 33.333 ms +/- one frame interval. Prints one "pacing-sim:" line; returns the number of failed checks.
// uncapped and `reported`: the driver says vsync but does not wait for it. `fps` > 0 (P6): uncapped at about that many frames a second (intervals +/- 30%, jitter +/- 2% of one): the
// steps a second and the cadence staying free are what it checks, beside the rest.
int RunPacingSim(double hz, bool uncapped, bool reported, double seconds = 60.0, double fps = 0.0, bool early = false);
}  // namespace ffd::game
