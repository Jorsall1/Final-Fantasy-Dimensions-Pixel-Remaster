// interp_probe.h -- Playtest bug B6 (Milestone 99): the render-interpolation check.
//
// The logic runs at the verified 30 Hz; the renderer draws at the display rate and interpolates every moving
// position between the last two ticks. With --interp-check, the draw code reports, per rendered frame, each
// interpolated channel (the camera, the player chara, the battle actors, the effects, the message scroll): the
// value drawn and the two ticks' values it lies between. Report() checks that inside a tick whose two values differ
// the drawn value changes on every rendered frame (no repeats) and stays within the two ticks' values.
//
// PARITY: ENHANCEMENT test instrumentation of the port's renderer (no game state)
#pragma once

#include <cstdint>
#include <string>

namespace ffd::game::interp {

// --interp-check: sampling on (off by default: Sample() is then one branch).
void Enable();
bool Enabled();
// Per rendered frame, before the scene's draw: the logic tick count and the interpolation fraction.
void BeginFrame(uint64_t tick, float alpha);
// One channel's value this frame: `drawn` (before pixel snapping), `prev` / `cur` the last two ticks' values.
// `cut`: this tick starts a deliberate cut (a camera target switch, a map load): the tick chain is not checked.
void Sample(const std::string &channel, float drawn, float prev, float cur, bool cut = false);
// Prints one "interp: <group> ..." line per channel group and "interp: check passed|FAILED"; returns the number of
// failures (repeats + values outside their two ticks).
int Report();

// B7 (Milestone 101): the drawn screen positions. Per rendered frame, a chara's snapped window position (win), the
// map origin's (map: the snapped camera, negated) and the per-tick deltas of the chara (d) and of the map (md), all in
// window pixels. Report() checks, for frames inside a constant motion (the same deltas as the last frame):
//   - "screen step": the chara's step on screen is within 1 px of the constant (d + md) / frames-per-tick;
//   - "map step": its step against the map is within 1 px of d / frames-per-tick;
//   - "tile offset": a chara standing still (d == 0) keeps its exact offset to the map.
// `cut`: the camera jumped this tick (a map load, a look switch): this frame starts a new chain. `tick_only`: steps
// are compared only inside one tick (a battle actor's cell, and so its offset, may change on each tick).
void ScreenPos(const std::string &chara, float win_x, float win_y, float map_x, float map_y, float d_x, float d_y,
               float md_x, float md_y, bool cut = false, bool tick_only = false);
// Rendered frames per 30 Hz tick (--render-hz / 30): the constant step's divisor.
void SetFramesPerTick(double f);

// FFD_INTERP_CANARY=1: the field camera drops its interpolation (draws the latest tick's position); the check must
// then find repeated camera positions. FFD_INTERP_CANARY=2 (field_scene.cpp): the pre-B6 per-sync prev update.
bool CameraCanary();

}  // namespace ffd::game::interp
