// bridge_android.h -- what the Android version's activity (android/java) and the native side tell each other, and Android's pads
// (Android only; platform_sdl.cpp uses it).
//
// This software may be modified and distributed under the terms of the MIT license.

#pragma once

#include <SDL.h>

#include <string>

namespace ffd::platform::droid {

// From the activity (its own thread writes, the game's reads).
double RefreshHz();                        // the screen's rate now (0: not told yet)
void Insets(int *l, int *t, int *r, int *b, int *corner);  // drawing-surface pixels: cutouts; the corners' radius
bool InCall();                             // the phone rings or a call runs
void WantRate(int cap);

// A pad was plugged in, taken away or changed: SDL looks at once, not at its next 3 s round. Call from the event loop.
void PollPads();

// A device SDL lists as a joystick: opened when it is a pad (its missing trigger / numbered buttons added to SDL's mapping).
SDL_JoystickID OpenPad(int index);  // -1: none, or known already
void ClosePad(SDL_JoystickID id);
// An axis event -> the value that counts: of all pads the one pushed furthest (a drifting built-in stick never lets go what another
// pad holds), a trigger's button as a full pull (triggers as an axis, as a button or as both: one press).
int Axis(SDL_JoystickID id, int axis, int value);
// The on-screen buttons (TouchPad.java) come as this pad's own SDL controller events; no device stands behind it.
constexpr SDL_JoystickID kTouchPad = 0x46464400;
// The letter each on-screen button shows (one digit per button: whose letter).
void TouchNames(const std::string &names);
void TouchRows(bool off, int opacity, bool vibration, const std::string &layout, const std::string &hint);
void TouchCommand(int what);     // 0 / 1 the editor off / on, 2 / 3 smaller / larger, 4 reset
std::string TouchLayout();
bool TakeTouchOn();
int TouchPickedAt(int *step);    // TouchPad's number of the picked button (10: the D-pad; -1: none)
constexpr int kTouchTap = 0x46464401;  // (SDL_USEREVENT's code: a touch beside the buttons while they are edited; data1 / data2 the place, windowID 1 down)
// L2 / R2 sent as a button (SDL's 15 / 16) by a pad whose trigger is an axis: true and which trigger axis it counts for.
bool TriggerButton(SDL_JoystickID id, int button, bool down, int *axis);

}  // namespace ffd::platform::droid
