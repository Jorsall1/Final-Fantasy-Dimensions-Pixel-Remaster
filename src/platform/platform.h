// platform.h -- OS / window / GL-context / input boundary for FF Dimensions.
//
// Everything outside src/platform/ talks to the OS only through this header
// (plus src/platform/gl.h for the GL entry points themselves).
// Implementations: platform_sdl.cpp (PC: SDL2 + desktop GL compat or GLES 1.1).
// Switch 1/2 and Android get their own implementation files later; src/ stays
// unchanged.
//
// This software may be modified and distributed under the terms of the MIT license.

#pragma once

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace ffd::platform {

// Which fixed-function API the context speaks. Both expose the GLES 1.x
// subset libjniproxy.so uses (matrix stack, client arrays, glTexEnv, fog,
// alpha test); see gl.h for the few entry points that differ by name.
enum class GlApi : uint8_t {
    DesktopCompat,  // OpenGL 2.1 compatibility profile (Windows / Linux desktop)
    Gles1,          // OpenGL ES 1.1 (Linux GLES hosts, Switch, Android)
};

// A message in a window of its own, before the game's window exists (a start that cannot go on).
void ShowError(const char *title, const std::string &text);

struct InitParams {
    const char *title = "Final Fantasy Dimensions";
    int width = 1280;   // windowed size (also the size Esc returns to)
    int height = 720;
    bool vsync = true;
    // Borderless desktop fullscreen (SDL_WINDOW_FULLSCREEN_DESKTOP) at the
    // current monitor's native resolution. Esc toggles it at run time.
    bool fullscreen = false;
};

// Create the window and a fixed-function GL context, make it current.
// Tries desktop GL 2.1 compat first, then GLES 1.1.
// Returns false (after logging the reason to stderr) on failure.
bool Init(const InitParams &params);

// Destroy the GL context and window. Safe to call after a failed Init().
void Shutdown();

GlApi GetGlApi();

// ---------------------------------------------------------------------------
// Input. Platform events are translated into these logical events so the game
// never sees SDL. Keyboard and gamepad map to Key; mouse maps to touch index 0
// (the engine's MtxTouchPanel model: DOWN=0, MOVE=1, UP=2 per ffd_nx main.c).

enum class Key : uint8_t {
    Up,
    Down,
    Left,
    Right,
    Confirm,  // A / Enter / Z
    Cancel,   // B / X key / Backspace (Esc is the fullscreen toggle, not Cancel)
    Menu,     // Y / Tab / C
    Start,    // Start / Space
    Select,   // Back / V: world map 2D <-> 3D view (the Android view-mode button)
    L,        // left shoulder / Q: previous page (config)
    R,        // right shoulder / E: next page (config)
    LT,       // left trigger (past half way) / A: one target / all (battle)
    RT,       // right trigger / D: the same
    X,        // the left face button (Xbox X, PlayStation Square, Switch Y: by place) / S
    Count,
};

enum class EventType : uint8_t {
    Quit,
    KeyDown,
    KeyUp,
    TouchDown,
    TouchMove,
    TouchUp,
    ToggleFullscreen,  // Esc (keyboard); handled by the host loop, not the game
    Text,              // one typed character (SetTextInput on)
};

struct Event {
    EventType type = EventType::Quit;
    Key key = Key::Count;  // KeyDown / KeyUp
    int touch_index = 0;   // Touch*
    int x = 0;             // Touch*, drawable pixels
    int y = 0;
    int ch = 0;            // Text: the character (0x20..0x7e, a two-byte letter 0x80..0x7ff)
};

// Pop one pending OS event. Returns false when the queue is empty.
bool PollEvent(Event *out);

// Text entry (the name input screen): while on, typed printable characters
// arrive as EventType::Text and the letter / digit / space keys stop acting
// as Confirm / Cancel / Menu / Start / Select (Enter, Backspace, the arrows
// and the gamepad still do).
void SetTextInput(bool on);

// The kind of the pad in use (the last one that sent a button or a push; else the first plugged in): the help page's
// and the key labels' names (place, not letter: the same Key on every kind).
enum class PadKind : uint8_t { None, Xbox, PlayStation, Switch };
PadKind CurrentPad();

// T11 (Milestone 149) button remapping. The ten buttons Confirm, Cancel, Menu, X, Start, Select, L, R, LT, RT each have one pad
// source and one keyboard key, both changeable; the directions, the D-pad / left stick, the arrows, Enter (Confirm), Backspace
// (Cancel), Tab (Menu) and Esc (the window) are fixed, so menus can always be worked. A source given to a button that another
// one had swaps the two (no button ever lacks a source). Pad sources by SDL's controller names ("a", "b", "x", "y", "back",
// "start", "leftshoulder", "rightshoulder", "lefttrigger", "righttrigger", "leftstick", "rightstick", "guide", "misc1",
// "paddle1".."paddle4", "touchpad"), keys by SDL's key names ("Z", "Space", "Left Shift").
bool IsRemappable(Key k);
std::string PadBinding(Key k);
// The Android version's on-screen buttons (android/java TouchPad.java; elsewhere nothing). SetTouchRows: the settings, at every frame (told on when they change).
void SetTouchRows(bool off, int opacity, bool vibration, const std::string &layout, const std::string &hint);
bool TakeTouchOn();              // true once: a finger was held on the screen while they were off
void TouchEdit(bool on);         // the editor: buttons are dragged, not pressed; other touches come as TouchDown / TouchUp
void TouchSize(int d);           // the picked button a step larger / smaller
void TouchReset();
bool TouchPicked(int *key, int *step);  // the picked button: the Key whose letter it shows (-1: the D-pad), its size 1 .. 10; false: none
std::string TouchLayout();       // the places and sizes, for config.ini
bool OnTouchPad();  // Android without a pad: every button is named by its first place (the on-screen letters move with the jobs)
std::string KeyBinding(Key k);
std::string DefaultPadBinding(Key k);
std::string DefaultKeyBinding(Key k);
// False for an unknown or fixed name (nothing changes). Every key the change touches is released.
bool SetPadBinding(Key k, const std::string &name);
bool SetKeyBinding(Key k, const std::string &name);
void ResetBindings(bool pad, bool keyboard);
// Capture: while on, the next pad button / trigger (pad = true) or keyboard key (not a fixed one) goes to TakeCapture, not
// to the game. TakeCapture is true once, with the name.
void BeginCapture(bool pad);
void EndCapture();
bool TakeCapture(std::string *name);

// T10 (Milestone 149) the Display rows: borderless (true) or a window of w x h; the vsync wish (ApplySwapInterval).
void SetFullscreen(bool on);
void SetWindowedSize(int w, int h);
void SetVsync(bool on);
// The usable size of the window's monitor (0 x 0 unknown).
void GetDisplaySize(int *w, int *h);

// The Android version (platform/bridge_android.cpp); everywhere else: false / 0 / nothing. FFD_PHONE=1 (tests): its rows on Linux too.
bool PhoneRows();                  // its Settings: Screen Shape in place of Screen / Window size, no keyboard page
// Picture pixels the texts and windows keep from the left / right and top / bottom (a camera cutout), and the round corners' radius
// (FFD_INSETS=x,y,radius: tests).
void ScreenInsets(int *x, int *y, int *corner);
void WantRate(int cap);            // the FPS Cap: asks Android for the screen mode that suits it
bool Held();                       // the game stands still and silent: no focus, a call, the pad in use gone (until it is back or a button)
bool TakeResumed();                // true once after the app was away (Android stops its thread meanwhile)
bool TakeContextLost();            // true once after the GL context had to be made anew (its textures are gone)
void LoseContext();                // tests: does that now

// Name <-> Key, for --replay scripts ("up", "confirm", ...). Case-insensitive.
const char *KeyName(Key key);
bool KeyFromName(const std::string &name, Key *out);

// ---------------------------------------------------------------------------

// Present the back buffer.
void SwapBuffers();

// Borderless desktop fullscreen <-> windowed (InitParams width x height).
// Returns the new state (true = fullscreen).
bool ToggleFullscreen();
bool IsFullscreen();
// Vsync (InitParams::vsync): (re)apply the swap interval; Init and
// ToggleFullscreen call it. GetSwapInterval: what the driver accepted
// (1 vsync, -1 adaptive, 0 off). GetDisplayRefreshHz: the window's display
// refresh rate (SDL reports whole Hz), 0 if unknown.
void ApplySwapInterval();
int GetSwapInterval();
double GetDisplayRefreshHz();

// Current drawable size in pixels (may differ from the requested size, e.g. HiDPI).
void GetDrawableSize(int *width, int *height);
// Settings: Screen Shape 16:9 -- the picture is the largest 16:9 area in the middle, black around it (GetDrawableSize, the mouse and
// PictureOrigin follow); PictureOrigin: its place on the drawing surface, from the bottom left.
void SetWide169(bool on);
void PictureOrigin(int *x, int *y);

// Monotonic high-resolution clock in seconds (SDL_GetPerformanceCounter),
// for delta-time and frame pacing. Sub-microsecond on every PC platform.
double NowSeconds();
// The clock's origin: NowSeconds() 0 = this raw performance counter value, `freq` counts a second (T62's screen probe aligns with it).
void ClockOrigin(uint64_t *counter, uint64_t *freq);

// Sleep until NowSeconds() >= deadline: coarse OS sleep while more than
// ~2 ms remain, then a yield-spin for the rest, so the wake-up error stays
// well under a millisecond (plain SDL_Delay can overshoot by 1-15 ms).
void SleepUntil(double deadline);

// The null device's path ("NUL" / "/dev/null"): T56's quiet log sends the ordinary lines there.
const char *NullDevicePath();
// The names of the process's environment variables (T56: a FFD_*_LOG / *TRACE* switch wants the full log).
std::vector<std::string> EnvironmentNames();

// Directory holding the executable, with a trailing separator ("" if unknown).
std::string GetBasePath();

// Where saves live, with a trailing separator: $FFD_SAVE_DIR if set (tests),
// else "save/" next to the executable (portable, like the assets folder).
std::string GetSaveDir();
// Whole-file binary I/O (false on any error); RemoveFile ignores a missing file.
bool ReadFileBytes(const std::string &path, std::vector<uint8_t> *out);
bool WriteFileBytes(const std::string &path, const std::vector<uint8_t> &bytes);
void RemoveFile(const std::string &path);

// Open a data file for reading (Android: the "assets/" paths are inside the APK, platform/assets_android.h).
std::FILE *OpenRead(const std::string &path);

// Whether a regular file / directory exists at path.
bool FileExists(const std::string &path);
bool DirExists(const std::string &path);

// Create a directory and its parents. Returns true if it exists afterwards.
bool MakeDirs(const std::string &path);

}  // namespace ffd::platform
