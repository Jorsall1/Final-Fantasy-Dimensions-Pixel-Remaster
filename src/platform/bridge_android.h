// bridge_android.h -- what the Android version's activity (android/java) and the native side tell each other, and Android's pads
// (Android only; platform_sdl.cpp uses it).
//
// This software may be modified and distributed under the terms of the MIT license.

#pragma once

#include <SDL.h>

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
// L2 / R2 sent as a button (SDL's 15 / 16) by a pad whose trigger is an axis: true and which trigger axis it counts for.
bool TriggerButton(SDL_JoystickID id, int button, bool down, int *axis);

}  // namespace ffd::platform::droid
