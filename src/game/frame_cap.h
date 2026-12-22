// frame_cap.h -- the FPS Cap of T10 (PHASE2.md T10, "SMOOTH ON EVERY MONITOR"; Milestone 149).
//
// With vsync on every picture stays up for the same number of refreshes: n = the monitor's rate / the cap, rounded down, at least 1
// (a rate within 0.1 Hz of a whole number counts as that number: 59.94 = 60). So the cap becomes the monitor's rate / n: 60 gives
// 60 on 60 / 120 / 240 Hz, 72 on 144, 75 on 75, 82.5 on 165, 100 on 100; 120 gives 120 on 120 / 240, 144 on 144, 165 on 165;
// uncapped = the monitor's rate. The Pacer holds a picture n refreshes by sleeping after the swap until just past the (n-1)th
// refresh; the swap then waits for the n-th. Vsync off: absolute deadlines at exactly the cap (uncapped: none).
// Rendering only: the logic stays at the fixed 30 Hz (game/present_clock.h).
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: ENHANCEMENT the port's frame cap (presentation only)

#pragma once

namespace ffd::game::framecap {

// The refreshes each picture stays up (1 for uncapped or an unknown rate).
int Refreshes(double cap, double hz);
// The pictures a second the cap gives (0: no limit).
double Effective(double cap, double hz, bool vsync);

class Pacer {
public:
    // Called right after the swap returned at `now` (it took `swap` seconds): the time to sleep until (0: none). cap 0 = uncapped.
    // Milestone 150 (measured on the Windows build): with vsync on the swap may not wait for the refresh (an occluded or unshown
    // window, a driver that ignores the interval); when none of the last 8 swaps waited a tenth of a refresh, the rule's rate is
    // held by absolute deadlines instead (uncapped: the monitor's rate); one swap that waits again goes back to the refresh rule.
    // T37 (Milestone 170): capped with n > 1 refreshes a picture, every picture has an absolute slot n refreshes after the last one,
    // whether the swap waits or returns early (a compositor's queue); see frame_cap.cpp.
    double After(double now, double cap, double hz, bool vsync, double swap = 1.0);

private:
    double next_ = 0.0;     // the next absolute deadline (vsync off, or a swap that does not wait)
    unsigned waited_ = 0;   // the last 8 swaps: bit set = it waited for the refresh
    int seen_ = 0;
    double slot_ = 0.0;  // T37: the refresh the next capped picture is meant for (vsync on, n > 1)
    double late_ = 0.0;  // the latest swap return against its slot over the current 16 pictures
    int obs_ = 0;
};

// --pacing-sim (T10): `seconds` of a monitor at `hz` with the pacer at `cap` (vsync on: every picture held the same number of
// refreshes after a 1 s warm-up, the logic 30.00 +/- 0.05 ticks a second, the presented steps even; vsync off: the rate within
// 0.5 % of the cap). One "pacing-sim: cap" line; returns the failed checks. FFD_CAP_CANARY=1: the pacer without the rule (plain
// deadlines at 1 / cap under vsync) -> 60 on 144 must fail.
// waits = false: vsync on but the swap returns at once (the rate must still be the rule's; FFD_CAP_CANARY=trust: the pacer
// trusting the swap -> these cases must fail).
// early (T37, Milestone 170): 1 = the swap returns 0..1 refresh before the refresh it shows the picture on (a compositor's queue),
// 2 = half the swaps wait, half return early; each picture must still be held n refreshes (FFD_CAP_CANARY=old: Milestone 150's pacer,
// a sleep counted from the swap's return -> these cases must fail).
int RunCapSim(double hz, double cap, bool vsync, double seconds = 20.0, bool waits = true, int early = 0);

}  // namespace ffd::game::framecap
