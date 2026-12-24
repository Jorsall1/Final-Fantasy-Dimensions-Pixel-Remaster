// platform_sdl.cpp -- PC implementation of platform.h using SDL2 and a
// fixed-function GL context (desktop GL 2.1 compat, or GLES 1.1 with FFD_GLES1).
//
// This software may be modified and distributed under the terms of the MIT license.

#include "platform.h"
#include "audio.h"
#include "borderless.h"

#include <SDL.h>
#if defined(__ANDROID__)
#include "assets_android.h"
#include "bridge_android.h"
#include "saves_android.h"
#endif

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <map>
#include <system_error>
#include <vector>
#if !defined(_WIN32)
#include <unistd.h>  // (environ: T56)
#endif

namespace ffd::platform {

namespace {

SDL_Window *g_window = nullptr;
SDL_GLContext g_context = nullptr;
bool g_sdl_inited = false;
GlApi g_api = GlApi::DesktopCompat;
std::deque<Event> g_queue;
[[maybe_unused]] bool g_mouse_down = false;
bool g_fullscreen = false;
int g_windowed_w = 1280, g_windowed_h = 720;
bool g_vsync_wanted = true;

int g_swap_interval = 0;  // what the driver accepted
bool g_wide169 = false;   // SetWide169
bool g_context_lost = false, g_resumed = false;
// Held() (Android): the pad in use went away; a call's hold ended by a button.
[[maybe_unused]] bool g_pad_gone = false, g_call_skip = false;

SDL_JoystickID g_last_pad = -1;  // the pad that sent the last button / axis (its names on the help page)  // the buttons each pad holds (bit = SDL button)

#if defined(__ANDROID__)
bool InputHeld() { return g_pad_gone || (droid::InCall() && !g_call_skip); }
// A pad came (SDL tells it once or twice): the one that ends the wait is the one in use.
void PadFound(int index) {
    if (const SDL_JoystickID id = droid::OpenPad(index); id >= 0 && g_pad_gone) g_last_pad = id, g_pad_gone = false;
}
// A button while the game is held: it goes on, the button does nothing else (its release then finds nothing held).
bool WakeHeld() {
    if (!InputHeld()) return false;
    g_pad_gone = false, g_call_skip = droid::InCall();
    return true;
}
#endif

// Borderless on Windows: one hidden row / column outside the monitor (borderless.h: recorders, no switching of the display).
// FFD_SCREEN_EXTRA=0: the exact window (the canary of tools/win/record_check.sh).
int g_extra_top = 0, g_extra_right = 0;

int ScreenExtra() {
#if defined(_WIN32)
    static const int n = [] {
        const char *e = std::getenv("FFD_SCREEN_EXTRA");
        return e ? std::clamp(std::atoi(e), 0, 8) : 1;
    }();
    return n;
#else
    return 0;
#endif
}

// The window's place for borderless on a display.
SDL_Rect BorderlessRect(int display) {
    std::vector<ScreenRect> screens;
    for (int i = 0; i < std::max(1, SDL_GetNumVideoDisplays()); ++i) {
        SDL_Rect b{0, 0, 1280, 720};
        SDL_GetDisplayBounds(i, &b);
        screens.push_back({b.x, b.y, b.w, b.h});
    }
    const size_t at = static_cast<size_t>(display) < screens.size() ? static_cast<size_t>(display) : 0;
    const BorderlessPlace p = PlaceOnScreen(screens, at, ScreenExtra());
    g_extra_top = p.top, g_extra_right = p.right;
    return {p.window.x, p.window.y, p.window.w, p.window.h};
}

void PlaceBorderless() {
    const SDL_Rect r = BorderlessRect(std::max(0, SDL_GetWindowDisplayIndex(g_window)));
    int x = 0, y = 0, w = 0, h = 0;
    SDL_GetWindowPosition(g_window, &x, &y);
    SDL_GetWindowSize(g_window, &w, &h);
    if (w != r.w || h != r.h) SDL_SetWindowSize(g_window, r.w, r.h);
    if (x != r.x || y != r.y) SDL_SetWindowPosition(g_window, r.x, r.y);
}

// Left stick as a D-pad: each direction is a separate source that emits a
// KeyDown when the axis passes kStickPress and a KeyUp when it falls back
// under kStickRelease (hysteresis, so a resting stick never chatters).
// Matches ffd_nx main.c, which ORs the left stick into the D-pad.
constexpr int kStickPress = 16000;
constexpr int kStickRelease = 9000;
constexpr int kTriggerPress = 16384;  // (past half way; the same way back as the stick: one press a pull)
bool g_stick_held[6] = {};  // up, down, left, right, the two triggers
constexpr Key kStickKeys[6] = {Key::Up, Key::Down, Key::Left, Key::Right, Key::LT, Key::RT};
std::map<SDL_JoystickID, uint32_t> g_pad_buttons;
// PARITY: PLATFORM test canary (Milestone 147, T9): FFD_PAD_CANARY=map sends the pad's X as Y (Menu), =release drops the
// first button's release (block pad must fail on each)
const char *PadCanary() {
    static const char *const c = std::getenv("FFD_PAD_CANARY");
    return c ? c : "";
}

void StickAxis(int value, Key negative, Key positive, int neg_slot, int pos_slot);

constexpr const char *kKeyNames[] = {"up", "down", "left", "right", "confirm", "cancel", "menu", "start", "select", "l", "r", "lt", "rt", "x"};
static_assert(sizeof(kKeyNames) / sizeof(kKeyNames[0]) == static_cast<size_t>(Key::Count));

bool TryCreateContext(int profile, int major, int minor) {
    SDL_GL_ResetAttributes();
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, profile);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, major);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, minor);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
    g_context = SDL_GL_CreateContext(g_window);
    return g_context != nullptr;
}

bool g_text_input = false;

// T11 (Milestone 149): the remappable buttons' pad sources (SDL buttons; kTrigL / kTrigR the triggers' axes) and keys.
constexpr int kTrigL = 100, kTrigR = 101, kNoSource = -1;
constexpr Key kRemap[] = {Key::Confirm, Key::Cancel, Key::Menu, Key::X, Key::Start, Key::Select, Key::L, Key::R, Key::LT, Key::RT};
int DefaultPadSource(Key k) {
    switch (k) {
        case Key::Confirm: return SDL_CONTROLLER_BUTTON_A;
        case Key::Cancel: return SDL_CONTROLLER_BUTTON_B;
        case Key::Menu: return SDL_CONTROLLER_BUTTON_Y;
        case Key::X: return SDL_CONTROLLER_BUTTON_X;
        case Key::Start: return SDL_CONTROLLER_BUTTON_START;
        case Key::Select: return SDL_CONTROLLER_BUTTON_BACK;
        case Key::L: return SDL_CONTROLLER_BUTTON_LEFTSHOULDER;
        case Key::R: return SDL_CONTROLLER_BUTTON_RIGHTSHOULDER;
        case Key::LT: return kTrigL;
        case Key::RT: return kTrigR;
        default: return kNoSource;
    }
}
SDL_Keycode DefaultKeycode(Key k) {
    switch (k) {
        case Key::Confirm: return SDLK_z;
        case Key::Cancel: return SDLK_x;
        case Key::Menu: return SDLK_c;
        case Key::X: return SDLK_s;
        case Key::Start: return SDLK_SPACE;
        case Key::Select: return SDLK_v;
        case Key::L: return SDLK_q;
        case Key::R: return SDLK_e;
        case Key::LT: return SDLK_a;
        case Key::RT: return SDLK_d;
        default: return SDLK_UNKNOWN;
    }
}
int g_pad_src[static_cast<size_t>(Key::Count)];
SDL_Keycode g_key_code[static_cast<size_t>(Key::Count)];
bool g_binds_init = false;
void InitBinds() {
    if (g_binds_init) return;
    g_binds_init = true;
    for (size_t i = 0; i < static_cast<size_t>(Key::Count); ++i)
        g_pad_src[i] = DefaultPadSource(static_cast<Key>(i)), g_key_code[i] = DefaultKeycode(static_cast<Key>(i));
}
bool IsFixedKeycode(SDL_Keycode c) {
    return c == SDLK_ESCAPE || c == SDLK_UP || c == SDLK_DOWN || c == SDLK_LEFT || c == SDLK_RIGHT || c == SDLK_RETURN ||
           c == SDLK_BACKSPACE || c == SDLK_TAB || c == SDLK_UNKNOWN;
}
bool IsDpadButton(int b) {
    return b == SDL_CONTROLLER_BUTTON_DPAD_UP || b == SDL_CONTROLLER_BUTTON_DPAD_DOWN || b == SDL_CONTROLLER_BUTTON_DPAD_LEFT ||
           b == SDL_CONTROLLER_BUTTON_DPAD_RIGHT;
}
#if defined(__ANDROID__)
// The on-screen pad (TouchPad.java, in its order): each button presses the key its place is bound to and shows the letter of that key's first place, so
// "A" always chooses wherever it lies (user 2026-12-23). A key bound to something only a real pad has (a stick's click) takes a place left over.
constexpr int kTouchSources[] = {SDL_CONTROLLER_BUTTON_A, SDL_CONTROLLER_BUTTON_B, SDL_CONTROLLER_BUTTON_X, SDL_CONTROLLER_BUTTON_Y, kTrigL,
                                 SDL_CONTROLLER_BUTTON_LEFTSHOULDER, kTrigR, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, SDL_CONTROLLER_BUTTON_BACK, SDL_CONTROLLER_BUTTON_START};
constexpr int kTouchCount = static_cast<int>(sizeof kTouchSources / sizeof *kTouchSources);
std::map<int, Key> g_touch_held;
bool g_touch_edit = false;  // the editor is open: only then a touch beside the buttons counts
Key KeyOfSource(int src);
void TouchKeys(Key (&out)[kTouchCount]) {
    std::vector<Key> left;
    for (const Key k : kRemap)
        if (std::find(std::begin(kTouchSources), std::end(kTouchSources), g_pad_src[static_cast<size_t>(k)]) == std::end(kTouchSources)) left.push_back(k);
    size_t at = 0;
    for (int i = 0; i < kTouchCount; ++i) {
        out[i] = KeyOfSource(kTouchSources[i]);
        if (out[i] == Key::Count && at < left.size()) out[i] = left[at++];
    }
}
void TellTouchPad() {
    Key keys[kTouchCount];
    TouchKeys(keys);
    std::string names;  // (one character per place: the number of the button whose letter it shows)
    for (const Key k : keys)
        names += static_cast<char>('0' + (std::find(std::begin(kTouchSources), std::end(kTouchSources), DefaultPadSource(k)) - std::begin(kTouchSources)));
    droid::TouchNames(names);
}
bool TouchKey(int src, Key *out) {
    switch (src) {
        case SDL_CONTROLLER_BUTTON_DPAD_UP: *out = Key::Up; return true;
        case SDL_CONTROLLER_BUTTON_DPAD_DOWN: *out = Key::Down; return true;
        case SDL_CONTROLLER_BUTTON_DPAD_LEFT: *out = Key::Left; return true;
        case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: *out = Key::Right; return true;
        default: break;
    }
    Key keys[kTouchCount];
    TouchKeys(keys);
    for (int i = 0; i < kTouchCount; ++i)
        if (kTouchSources[i] == src && keys[i] != Key::Count) return *out = keys[i], true;
    return false;
}
#endif
// The button a pad source / key presses (Count: none).
Key KeyOfSource(int src) {
    InitBinds();
    for (const Key k : kRemap)
        if (g_pad_src[static_cast<size_t>(k)] == src) return k;
    return Key::Count;
}
Key KeyOfKeycode(SDL_Keycode c) {
    InitBinds();
    for (const Key k : kRemap)
        if (g_key_code[static_cast<size_t>(k)] == c) return k;
    return Key::Count;
}
std::string SourceName(int src) {
    if (src == kTrigL) return SDL_GameControllerGetStringForAxis(SDL_CONTROLLER_AXIS_TRIGGERLEFT);
    if (src == kTrigR) return SDL_GameControllerGetStringForAxis(SDL_CONTROLLER_AXIS_TRIGGERRIGHT);
    const char *n = src >= 0 ? SDL_GameControllerGetStringForButton(static_cast<SDL_GameControllerButton>(src)) : nullptr;
    return n ? n : "";
}
int SourceFromName(const std::string &name) {
    if (name == SourceName(kTrigL)) return kTrigL;
    if (name == SourceName(kTrigR)) return kTrigR;
    const SDL_GameControllerButton b = SDL_GameControllerGetButtonFromString(name.c_str());
    return b == SDL_CONTROLLER_BUTTON_INVALID || IsDpadButton(b) ? kNoSource : static_cast<int>(b);
}
// Capture (T11).
int g_capture = 0;  // 0 off, 1 pad, 2 keyboard
std::string g_captured;
bool g_has_capture = false;
void ReleaseAll();

bool MapKeycode(SDL_Keycode code, Key *out) {
    // Typing a name: printable keys are text, not buttons.
    if (g_text_input && code >= SDLK_SPACE && code <= SDLK_z) return false;
    if (g_text_input && code == SDLK_RETURN) {  // Enter finishes the typed text
        *out = Key::Start;
        return true;
    }
    switch (code) {  // (fixed: T11's way out of every menu)
        case SDLK_UP: *out = Key::Up; return true;
        case SDLK_DOWN: *out = Key::Down; return true;
        case SDLK_LEFT: *out = Key::Left; return true;
        case SDLK_RIGHT: *out = Key::Right; return true;
        case SDLK_RETURN: *out = Key::Confirm; return true;
        case SDLK_BACKSPACE: *out = Key::Cancel; return true;
        case SDLK_TAB: *out = Key::Menu; return true;
        default: break;
    }
    const Key k = KeyOfKeycode(code);
    if (k == Key::Count) return false;
    *out = k;
    return true;
}

bool MapButton(Uint8 button, Key *out) {
    switch (button) {
        case SDL_CONTROLLER_BUTTON_DPAD_UP: *out = Key::Up; return true;
        case SDL_CONTROLLER_BUTTON_DPAD_DOWN: *out = Key::Down; return true;
        case SDL_CONTROLLER_BUTTON_DPAD_LEFT: *out = Key::Left; return true;
        case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: *out = Key::Right; return true;
        default: break;
    }
    const Key k = KeyOfSource(button);
    if (k == Key::Count) return false;
    *out = k;
    return true;
}

// Window coordinates -> drawable pixels (differs on HiDPI).
[[maybe_unused]] void ToDrawable(int wx, int wy, int *dx, int *dy) {
    int ww = 1, wh = 1, pw = 1, ph = 1;
    SDL_GetWindowSize(g_window, &ww, &wh);
    SDL_GL_GetDrawableSize(g_window, &pw, &ph);
    *dx = ww > 0 ? wx * pw / ww : wx;
    *dy = (wh > 0 ? wy * ph / wh : wy) - g_extra_top;
    if (g_wide169) {  // (a place in the picture; on the bars: outside it)
        int w = 0, h = 0;
        GetDrawableSize(&w, &h);
        *dx -= (pw - g_extra_right - w) / 2, *dy -= (ph - g_extra_top - h) / 2;
    }
}

void StickEdge(int slot, bool held, Key key) {
    if (g_stick_held[slot] == held) return;
    g_stick_held[slot] = held;
    Event out;
    out.type = held ? EventType::KeyDown : EventType::KeyUp;
    out.key = key;
    g_queue.push_back(out);
}

void StickAxis(int value, Key negative, Key positive, int neg_slot, int pos_slot) {
    const int neg_threshold = g_stick_held[neg_slot] ? kStickRelease : kStickPress;
    const int pos_threshold = g_stick_held[pos_slot] ? kStickRelease : kStickPress;
    StickEdge(neg_slot, value <= -neg_threshold, negative);
    StickEdge(pos_slot, value >= pos_threshold, positive);
}

// A pad taken away or the window losing the focus: every key that pad (or every pad: which < 0) holds is released,
// so nobody keeps walking (SDL sends no controller events to a window without the focus).
void ReleasePads(SDL_JoystickID which) {
#if defined(__ANDROID__)
    if (which < 0) {
        for (const auto &[src, k] : g_touch_held) {
            Event out;
            out.type = EventType::KeyUp;
            out.key = k;
            g_queue.push_back(out);
        }
        g_touch_held.clear();
    }
#endif
    for (auto it = g_pad_buttons.begin(); it != g_pad_buttons.end();) {
        if (which >= 0 && it->first != which) {
            ++it;
            continue;
        }
        for (int b = 0; b < 32; ++b) {
            Key key;
            if (!((it->second >> b) & 1u) || !MapButton(static_cast<Uint8>(b), &key)) continue;
            Event out;
            out.type = EventType::KeyUp;
            out.key = key;
            g_queue.push_back(out);
        }
        it = g_pad_buttons.erase(it);
    }
    for (int slot = 0; slot < 6; ++slot) {
        const Key k = slot == 4 ? KeyOfSource(kTrigL) : slot == 5 ? KeyOfSource(kTrigR) : kStickKeys[slot];
        if (k == Key::Count) g_stick_held[slot] = false;
        else StickEdge(slot, false, k);
    }
}

void TriggerAxis(int value, int src, int slot) {
    const bool held = value >= (g_stick_held[slot] ? kStickRelease : kTriggerPress);
    if (g_capture == 1 && held && !g_stick_held[slot]) {  // (T11: taken by the capture; its release then changes nothing)
        g_captured = SourceName(src), g_has_capture = true, g_capture = 0;
        return;
    }
    const Key key = KeyOfSource(src);
    if (key == Key::Count) {
        g_stick_held[slot] = held;
        return;
    }
    StickEdge(slot, held, key);
}

void AxisMoved(int axis, int value) {
    if (axis == SDL_CONTROLLER_AXIS_LEFTX) StickAxis(value, Key::Left, Key::Right, 2, 3);
    if (axis == SDL_CONTROLLER_AXIS_LEFTY) StickAxis(value, Key::Up, Key::Down, 0, 1);
    if (axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT) TriggerAxis(value, kTrigL, 4);
    if (axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT) TriggerAxis(value, kTrigR, 5);
}

// T11: a changed binding releases every remappable button (a held one would otherwise keep its old key down).
void ReleaseAll() {
    ReleasePads(-1);
    for (const Key k : kRemap) {
        Event out;
        out.type = EventType::KeyUp;
        out.key = k;
        g_queue.push_back(out);
    }
}

void Translate(const SDL_Event &ev) {
    Event out;
    Key key;
    switch (ev.type) {
        case SDL_QUIT:
            out.type = EventType::Quit;
            g_queue.push_back(out);
            break;
        case SDL_WINDOWEVENT:
            if (ev.window.event == SDL_WINDOWEVENT_FOCUS_LOST) ReleasePads(-1);
            // Double-clicking the title bar (or the maximise button) re-enters
            // borderless fullscreen instead of maximising the bordered window.
            if (ev.window.event == SDL_WINDOWEVENT_MAXIMIZED && !g_fullscreen) {
                SDL_RestoreWindow(g_window);
                out.type = EventType::ToggleFullscreen;
                g_queue.push_back(out);
            }
            // (borderless follows its monitor: another resolution, a monitor taken away)
            if (g_fullscreen && ScreenExtra() > 0 &&
                (ev.window.event == SDL_WINDOWEVENT_FOCUS_GAINED || ev.window.event == SDL_WINDOWEVENT_DISPLAY_CHANGED ||
                 ev.window.event == SDL_WINDOWEVENT_RESTORED))
                PlaceBorderless();
            break;
        case SDL_DISPLAYEVENT:
            if (g_fullscreen && ScreenExtra() > 0) PlaceBorderless();
            break;
        case SDL_KEYDOWN:
        case SDL_KEYUP:
#if defined(__ANDROID__)  // (Select / Start sent by a device of their own beside the pad: SDL gives them as these keys)
            if (ev.type == SDL_KEYDOWN && ev.key.repeat == 0 && WakeHeld()) break;
            if (ev.key.repeat == 0 && (ev.key.keysym.scancode == SDL_SCANCODE_ESCAPE || ev.key.keysym.scancode == SDL_SCANCODE_MENU)) {
                out.type = ev.type == SDL_KEYDOWN ? EventType::KeyDown : EventType::KeyUp;
                out.key = ev.key.keysym.scancode == SDL_SCANCODE_ESCAPE ? Key::Select : Key::Start;
                g_queue.push_back(out);
                break;
            }
#endif
            // Esc is reserved for the window: borderless fullscreen <-> windowed.
            if (ev.key.keysym.sym == SDLK_ESCAPE) {
                if (ev.type == SDL_KEYDOWN && ev.key.repeat == 0) {
                    out.type = EventType::ToggleFullscreen;
                    g_queue.push_back(out);
                }
                break;
            }
            if (g_capture == 2 && ev.type == SDL_KEYDOWN && ev.key.repeat == 0 && !IsFixedKeycode(ev.key.keysym.sym)) {
                g_captured = SDL_GetKeyName(ev.key.keysym.sym), g_has_capture = true, g_capture = 0;
                break;
            }
            if (ev.key.repeat == 0 && MapKeycode(ev.key.keysym.sym, &key)) {
                out.type = ev.type == SDL_KEYDOWN ? EventType::KeyDown : EventType::KeyUp;
                out.key = key;
                g_queue.push_back(out);
            }
            break;
        case SDL_AUDIODEVICEREMOVED:
            if (!ev.adevice.iscapture) AudioOnDeviceRemoved(ev.adevice.which);
            break;
        case SDL_TEXTINPUT:
            if (!g_text_input) break;
            for (const char *c = ev.text.text; *c; ++c) {
                uint32_t u = static_cast<unsigned char>(*c);
                if (u >= 0xc2 && u <= 0xdf && (static_cast<unsigned char>(c[1]) & 0xc0) == 0x80)
                    u = (u & 0x1f) << 6 | (static_cast<unsigned char>(*++c) & 0x3f);  // (a two-byte letter: French's accents, Milestone 222)
                else if (u >= 0xe0 && u <= 0xef && (static_cast<unsigned char>(c[1]) & 0xc0) == 0x80 && (static_cast<unsigned char>(c[2]) & 0xc0) == 0x80) {
                    u = (u & 0xf) << 12 | (static_cast<unsigned char>(c[1]) & 0x3fu) << 6 | (static_cast<unsigned char>(c[2]) & 0x3fu);  // (three bytes: Milestone 223)
                    c += 2;
                } else if (u < 0x20 || u > 0x7e) continue;  // else ASCII only (the English font's range)
                out.type = EventType::Text;
                out.ch = u;
                g_queue.push_back(out);
            }
            break;
        case SDL_CONTROLLERBUTTONDOWN:
        case SDL_CONTROLLERBUTTONUP:
            g_last_pad = ev.cbutton.which;
#if defined(__ANDROID__)
            if (ev.cbutton.which == droid::kTouchPad) {
                const int src = ev.cbutton.button;
                if (ev.type == SDL_CONTROLLERBUTTONUP) {
                    const auto it = g_touch_held.find(src);
                    if (it == g_touch_held.end()) break;
                    out.type = EventType::KeyUp, out.key = it->second;
                    g_touch_held.erase(it);
                    g_queue.push_back(out);
                    break;
                }
                if (WakeHeld()) break;
                if (g_capture == 1 && !IsDpadButton(src)) {
                    g_captured = SourceName(src), g_has_capture = true, g_capture = 0;
                    break;
                }
                if (g_touch_held.count(src) || !TouchKey(src, &key)) break;
                g_touch_held[src] = key;
                out.type = EventType::KeyDown, out.key = key;
                g_queue.push_back(out);
                break;
            }
            if (ev.type == SDL_CONTROLLERBUTTONDOWN && WakeHeld()) break;
#endif
            if (g_capture == 1 && ev.type == SDL_CONTROLLERBUTTONDOWN && !IsDpadButton(ev.cbutton.button)) {
                g_captured = SourceName(ev.cbutton.button), g_has_capture = true, g_capture = 0;
                break;  // (its release finds no held bit: nothing is sent)
            }
            if (MapButton(ev.cbutton.button, &key)) {
                const uint32_t bit = 1u << (ev.cbutton.button & 31);
                uint32_t &held = g_pad_buttons[ev.cbutton.which];
                if (ev.type == SDL_CONTROLLERBUTTONDOWN) {
                    if (held & bit) break;  // (no second down without an up)
                    held |= bit;
                } else {
                    if (!(held & bit)) break;  // (released already: the pad was taken away / the focus lost)
                    held &= ~bit;
                    static bool dropped = false;
                    if (!std::strcmp(PadCanary(), "release") && !dropped) {
                        dropped = true;
                        break;
                    }
                }
                if (key == Key::X && !std::strcmp(PadCanary(), "map")) key = Key::Menu;
                out.type = ev.type == SDL_CONTROLLERBUTTONDOWN ? EventType::KeyDown : EventType::KeyUp;
                out.key = key;
                g_queue.push_back(out);
            }
            break;
        case SDL_CONTROLLERAXISMOTION:
            if (ev.caxis.value > kStickRelease || ev.caxis.value < -kStickRelease) g_last_pad = ev.caxis.which;
#if defined(__ANDROID__)
            AxisMoved(ev.caxis.axis, droid::Axis(ev.caxis.which, ev.caxis.axis, ev.caxis.value));
            break;
        case SDL_JOYBUTTONDOWN:
        case SDL_JOYBUTTONUP: {  // (a trigger sent as a button too: bridge_android.h)
            int axis = 0;
            if (!droid::TriggerButton(ev.jbutton.which, ev.jbutton.button, ev.type == SDL_JOYBUTTONDOWN, &axis)) break;
            g_last_pad = ev.jbutton.which;
            AxisMoved(axis, droid::Axis(-1, axis, 0));
            break;
        }
        case SDL_JOYDEVICEADDED:
            PadFound(ev.jdevice.which);
            break;
        case SDL_USEREVENT:  // (the on-screen pad's editor: a touch on its window)
            if (ev.user.code != droid::kTouchTap || (ev.user.windowID && !g_touch_edit)) break;
            out.type = ev.user.windowID ? EventType::TouchDown : EventType::TouchUp;
            ToDrawable(0, 0, &out.x, &out.y);  // (the picture's corner on the surface)
            out.x += static_cast<int>(reinterpret_cast<intptr_t>(ev.user.data1)), out.y += static_cast<int>(reinterpret_cast<intptr_t>(ev.user.data2));
            g_queue.push_back(out);
            break;
        case SDL_APP_DIDENTERFOREGROUND:
            ApplySwapInterval();  // (the drawing surface is a new one)
            g_resumed = true;
            break;
        case SDL_RENDER_DEVICE_RESET:
            g_context = SDL_GL_GetCurrentContext(), g_context_lost = true;
            ApplySwapInterval();
            break;
#else
            AxisMoved(ev.caxis.axis, ev.caxis.value);
            break;
#endif
        case SDL_CONTROLLERDEVICEREMOVED:
            ReleasePads(ev.cdevice.which);
#if defined(__ANDROID__)
            droid::ClosePad(ev.cdevice.which);
            std::printf("pad: gone%s\n", ev.cdevice.which == g_last_pad ? " (the one in use: the game waits)" : "");
            if (ev.cdevice.which == g_last_pad) g_pad_gone = true, g_last_pad = -1;
#endif
            if (SDL_GameController *c = SDL_GameControllerFromInstanceID(ev.cdevice.which)) SDL_GameControllerClose(c);
            break;
        case SDL_CONTROLLERDEVICEADDED:
            // Kept open for the process lifetime; SDL_Quit closes it.
#if defined(__ANDROID__)
            PadFound(ev.cdevice.which);
#else
            if (SDL_IsGameController(ev.cdevice.which)) {
                SDL_GameControllerOpen(ev.cdevice.which);
            }
#endif
            break;
#if !defined(__ANDROID__)  // (the Android version: touches are the on-screen pad's, TouchPad.java)
        case SDL_MOUSEBUTTONDOWN:
        case SDL_MOUSEBUTTONUP:
            if (ev.button.button == SDL_BUTTON_LEFT) {
                g_mouse_down = ev.type == SDL_MOUSEBUTTONDOWN;
                out.type = g_mouse_down ? EventType::TouchDown : EventType::TouchUp;
                ToDrawable(ev.button.x, ev.button.y, &out.x, &out.y);
                g_queue.push_back(out);
            }
            break;
        case SDL_MOUSEMOTION:
            if (g_mouse_down) {
                out.type = EventType::TouchMove;
                ToDrawable(ev.motion.x, ev.motion.y, &out.x, &out.y);
                g_queue.push_back(out);
            }
            break;
#endif
        default:
            break;
    }
}


// ---------------------------------------------------------------------------
// PARITY: PLATFORM test driver (Milestone 147, T9): FFD_VPAD=<plan> attaches SDL virtual game controllers and sets their buttons /
// axes by frame (the count of presented frames), so the tests go through SDL's own controller events, Translate, MapButton and
// StickAxis -- the real controller path, not the key table. Plan lines: "<frame> plug xbox|ps|switch", "<frame> unplug",
// "<frame> button <a|b|x|y|back|guide|start|ls|rs|lb|rb|up|down|left|right> down|up", "<frame> axis <lx|ly|rx|ry|lt|rt> <value>"
// (the controller's value: sticks -32768..32767, triggers 0..32767), "<frame> focus" (the window loses the focus), "<frame> key <SDL key
// name> down|up" (Milestone 149: a keyboard key through SDL's events, Translate and MapKeycode).
struct VpadLine {
    uint64_t frame = 0;
    std::string cmd, a, b;
};
std::vector<VpadLine> g_vpad;
size_t g_vpad_at = 0;
uint64_t g_frames = 0;
int g_vpad_index = -1;  // the attached virtual device's index (-1: none)

void VpadLoad() {
    const char *path = std::getenv("FFD_VPAD");
    if (!path || !*path) return;
    std::FILE *f = std::fopen(path, "r");
    if (!f) {
        std::fprintf(stderr, "vpad: cannot open %s\n", path);
        return;
    }
    char line[256];
    while (std::fgets(line, sizeof line, f)) {
        char c[32] = {}, a[32] = {}, b[32] = {};
        unsigned long long fr = 0;
        if (line[0] == '#' || std::sscanf(line, "%llu %31s %31s %31s", &fr, c, a, b) < 2) continue;
        g_vpad.push_back({fr, c, a, b});
    }
    std::fclose(f);
    std::stable_sort(g_vpad.begin(), g_vpad.end(), [](const VpadLine &x, const VpadLine &y) { return x.frame < y.frame; });
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    std::printf("vpad: %zu plan lines\n", g_vpad.size());
}

int VpadIndexOf(const char *const *names, int n, const std::string &s) {
    for (int i = 0; i < n; ++i)
        if (s == names[i]) return i;
    return -1;
}

void VpadStep() {
    static const char *const kButtons[] = {"a", "b", "x", "y", "back", "guide", "start", "ls", "rs", "lb", "rb", "up", "down", "left", "right"};
    static const char *const kAxes[] = {"lx", "ly", "rx", "ry", "lt", "rt"};
    for (; g_vpad_at < g_vpad.size() && g_vpad[g_vpad_at].frame <= g_frames; ++g_vpad_at) {
        const VpadLine &l = g_vpad[g_vpad_at];
        SDL_Joystick *j = g_vpad_index >= 0 ? SDL_JoystickFromInstanceID(SDL_JoystickGetDeviceInstanceID(g_vpad_index)) : nullptr;
        if (l.cmd == "plug") {
            SDL_VirtualJoystickDesc d;
            SDL_zero(d);
            d.version = SDL_VIRTUAL_JOYSTICK_DESC_VERSION;
            d.type = SDL_JOYSTICK_TYPE_GAMECONTROLLER;
            d.naxes = 6, d.nbuttons = 15;
            d.vendor_id = l.a == "ps" ? 0x054c : l.a == "switch" ? 0x057e : 0x045e;
            d.product_id = l.a == "ps" ? 0x09cc : l.a == "switch" ? 0x2009 : 0x028e;
            d.name = l.a == "ps" ? "vpad PS4" : l.a == "switch" ? "vpad Switch Pro" : "vpad Xbox 360";
            g_vpad_index = SDL_JoystickAttachVirtualEx(&d);
            if (g_vpad_index >= 0 && (j = SDL_JoystickOpen(g_vpad_index)) != nullptr)  // (the device's own handle; the game opens its controller)
                for (int ax = 4; ax < 6; ++ax) SDL_JoystickSetVirtualAxis(j, ax, -32768);  // (triggers at rest)
            std::printf("vpad: frame %llu plug %s -> %d\n", static_cast<unsigned long long>(g_frames), l.a.c_str(), g_vpad_index);
        } else if (l.cmd == "unplug" && g_vpad_index >= 0) {
            if (j) SDL_JoystickClose(j);
            SDL_JoystickDetachVirtual(g_vpad_index);
            g_vpad_index = -1;
            std::printf("vpad: frame %llu unplug\n", static_cast<unsigned long long>(g_frames));
        } else if (l.cmd == "button" && j) {
            const int b = VpadIndexOf(kButtons, 15, l.a);
            if (b >= 0) SDL_JoystickSetVirtualButton(j, b, l.b == "down" ? SDL_PRESSED : SDL_RELEASED);
        } else if (l.cmd == "axis" && j) {
            const int ax = VpadIndexOf(kAxes, 6, l.a);
            long v = std::strtol(l.b.c_str(), nullptr, 10);
            if (ax >= 4) v = v * 2 - 32768;  // (a trigger's 0..32767 is the joystick's whole range)
            if (ax >= 0) SDL_JoystickSetVirtualAxis(j, ax, static_cast<Sint16>(std::clamp(v, -32768L, 32767L)));
        } else if (l.cmd == "key") {  // (T11: "<frame> key <SDL key name> down|up": a keyboard key through SDL's own events)
            SDL_Event ev;
            SDL_zero(ev);
            ev.type = l.b == "down" ? SDL_KEYDOWN : SDL_KEYUP;
            ev.key.state = l.b == "down" ? SDL_PRESSED : SDL_RELEASED;
            ev.key.keysym.sym = SDL_GetKeyFromName(l.a.c_str());
            ev.key.keysym.scancode = SDL_GetScancodeFromKey(ev.key.keysym.sym);
            ev.key.windowID = g_window ? SDL_GetWindowID(g_window) : 0;
            SDL_PushEvent(&ev);
        } else if (l.cmd == "focus") {
            SDL_Event ev;
            SDL_zero(ev);
            ev.type = SDL_WINDOWEVENT;
            ev.window.event = SDL_WINDOWEVENT_FOCUS_LOST;
            ev.window.windowID = g_window ? SDL_GetWindowID(g_window) : 0;
            SDL_PushEvent(&ev);
        }
    }
}

}  // namespace

// T62 (d) (Milestone 175, diagnostics): FFD_GL_DEBUG=1 -- the driver's own messages (GL_KHR_debug / GL 4.3 debug output: performance
// warnings, recompiles, buffer moves) printed with the time since start, to tell what the driver does at a stall. Off by default.
namespace {
// (x86-64 / arm64: one calling convention, so no APIENTRY)
using DebugProc = void(*)(unsigned, unsigned, unsigned, unsigned, int, const char *, const void *);
void OnGlDebug(unsigned source, unsigned type, unsigned id, unsigned severity, int, const char *msg, const void *) {
    std::printf("gl debug: %.3f s source 0x%x type 0x%x id %u severity 0x%x: %s\n", NowSeconds(), source, type, id, severity, msg ? msg : "");
}
void GlDebugLog() {
    if (!std::getenv("FFD_GL_DEBUG")) return;
    using Callback = void(*)(DebugProc, const void *);
    using Control = void(*)(unsigned, unsigned, unsigned, int, const unsigned *, unsigned char);
    auto cb = reinterpret_cast<Callback>(SDL_GL_GetProcAddress("glDebugMessageCallback"));
    auto ctl = reinterpret_cast<Control>(SDL_GL_GetProcAddress("glDebugMessageControl"));
    if (!cb) cb = reinterpret_cast<Callback>(SDL_GL_GetProcAddress("glDebugMessageCallbackARB"));
    if (!ctl) ctl = reinterpret_cast<Control>(SDL_GL_GetProcAddress("glDebugMessageControlARB"));
    if (!cb) {
        std::printf("gl debug: no glDebugMessageCallback\n");
        return;
    }
    using Enable = void(*)(unsigned);
    if (auto en = reinterpret_cast<Enable>(SDL_GL_GetProcAddress("glEnable"))) en(0x92E0 /* GL_DEBUG_OUTPUT */);
    cb(&OnGlDebug, nullptr);
    if (ctl) ctl(0x1100 /* GL_DONT_CARE */, 0x1100, 0x1100, 0, nullptr, 1);  // (every message, notifications too)
    std::printf("gl debug: on\n");
}
}  // namespace

bool Init(const InitParams &params) {
    // Per-monitor DPI awareness (Windows): without it a 125-200 % desktop
    // scale virtualises the window, and borderless fullscreen came out
    // cropped / mis-sized. Drawable size is then real pixels everywhere.
    SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2");
    // The pad by PLACE (T5 (g)): the bottom / right / left / top buttons are A / B / X / Y on every kind (a Switch pad too).
    SDL_SetHint(SDL_HINT_GAMECONTROLLER_USE_BUTTON_LABELS, "0");
#if defined(__ANDROID__)
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
    SDL_SetHint(SDL_HINT_ACCELEROMETER_AS_JOYSTICK, "0");  // (the phone's tilt is no pad)
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI, "0");  // (every pad through Android's own input: no USB permission question, none listed twice)
#endif
    VpadLoad();
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS | SDL_INIT_GAMECONTROLLER) != 0) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return false;
    }
    g_sdl_inited = true;

    g_windowed_w = params.width;
    g_windowed_h = params.height;
    Uint32 flags = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI;
    SDL_Rect place{SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, params.width, params.height};
    if (params.fullscreen && ScreenExtra() > 0) {
        flags = (flags & ~static_cast<Uint32>(SDL_WINDOW_RESIZABLE)) | SDL_WINDOW_BORDERLESS;
        place = BorderlessRect(0);
    } else if (params.fullscreen) {
        flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
    }
    g_window = SDL_CreateWindow(params.title, place.x, place.y, place.w, place.h, flags);
    if (!g_window) {
        std::fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        Shutdown();
        return false;
    }

#if defined(FFD_GLES1) && FFD_GLES1
    g_api = GlApi::Gles1;
    if (!TryCreateContext(SDL_GL_CONTEXT_PROFILE_ES, 1, 1)) {
        std::fprintf(stderr, "SDL_GL_CreateContext (GLES 1.1) failed: %s\n", SDL_GetError());
        Shutdown();
        return false;
    }
#else
    g_api = GlApi::DesktopCompat;
    if (!TryCreateContext(SDL_GL_CONTEXT_PROFILE_COMPATIBILITY, 2, 1) &&
        !TryCreateContext(SDL_GL_CONTEXT_PROFILE_COMPATIBILITY, 1, 1)) {
        std::fprintf(stderr, "SDL_GL_CreateContext (GL compat) failed: %s\n", SDL_GetError());
        Shutdown();
        return false;
    }
#endif

    g_fullscreen = ScreenExtra() > 0 ? params.fullscreen
                                     : (SDL_GetWindowFlags(g_window) & SDL_WINDOW_FULLSCREEN_DESKTOP) == SDL_WINDOW_FULLSCREEN_DESKTOP;
    // SDL2 starts with text input on (desktop): off until a name screen asks.
    SDL_StopTextInput();
    g_text_input = false;
    g_vsync_wanted = params.vsync;
    ApplySwapInterval();
    GlDebugLog();
    return true;
}

void ApplySwapInterval() {
    // Vsync: interval 1 (wait for every vblank, no tearing). Some drivers
    // only offer adaptive sync (-1: tears when a frame is late) or none.
    // Re-applied after every fullscreen change: some drivers reset the
    // interval when the window's swap chain is recreated.
    if (!g_window) return;
    if (g_vsync_wanted) {
        if (SDL_GL_SetSwapInterval(1) != 0 && SDL_GL_SetSwapInterval(-1) != 0) SDL_GL_SetSwapInterval(0);
    } else {
        SDL_GL_SetSwapInterval(0);
    }
    g_swap_interval = SDL_GL_GetSwapInterval();
}

int GetSwapInterval() { return g_swap_interval; }

double GetDisplayRefreshHz() {
    if (!g_window) return 0.0;
#if defined(__ANDROID__)
    if (const double hz = droid::RefreshHz(); hz > 0.0) return hz;  // (SDL's is a whole number, told only when the surface changes)
#endif
    SDL_DisplayMode mode;
    const int display = SDL_GetWindowDisplayIndex(g_window);
    if (display < 0 || SDL_GetCurrentDisplayMode(display, &mode) != 0 || mode.refresh_rate <= 0) return 0.0;
    return static_cast<double>(mode.refresh_rate);
}

void Shutdown() {
    if (g_context) {
        SDL_GL_DeleteContext(g_context);
        g_context = nullptr;
    }
    if (g_window) {
        SDL_DestroyWindow(g_window);
        g_window = nullptr;
    }
    if (g_sdl_inited) {
        SDL_Quit();
        g_sdl_inited = false;
    }
    g_queue.clear();
}

GlApi GetGlApi() { return g_api; }

bool PollEvent(Event *out) {
    if (!g_vpad.empty()) VpadStep();
#if defined(__ANDROID__)
    droid::PollPads();
#endif
    if (g_queue.empty()) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            Translate(ev);
        }
    }
    if (g_queue.empty()) {
        return false;
    }
    *out = g_queue.front();
    g_queue.pop_front();
    static const bool key_log = std::getenv("FFD_KEY_LOG") != nullptr;  // (tests: android/pads.py)
    if (key_log && (out->type == EventType::KeyDown || out->type == EventType::KeyUp))
        std::printf("key: %s %s\n", KeyName(out->key), out->type == EventType::KeyDown ? "down" : "up");
    return true;
}

void SetTextInput(bool on) {
    if (on == g_text_input) return;
    g_text_input = on;
#if defined(__ANDROID__)
    return;  // (the name page by the pad; Android's keyboard never opens)
#endif
    if (on) SDL_StartTextInput();
    else SDL_StopTextInput();
}

PadKind CurrentPad() {
    SDL_GameController *c = g_last_pad >= 0 ? SDL_GameControllerFromInstanceID(g_last_pad) : nullptr;
    if (!c && SDL_WasInit(SDL_INIT_GAMECONTROLLER)) {  // (none used yet: the first one plugged in)
        for (int i = 0; i < SDL_NumJoysticks() && !c; ++i)
            if (SDL_IsGameController(i)) c = SDL_GameControllerFromInstanceID(SDL_JoystickGetDeviceInstanceID(i));
    }
    if (!c) return PhoneRows() ? PadKind::Xbox : PadKind::None;  // (Android: the pages name a pad's buttons, never a keyboard's)
    switch (SDL_GameControllerGetType(c)) {
        case SDL_CONTROLLER_TYPE_PS3:
        case SDL_CONTROLLER_TYPE_PS4:
        case SDL_CONTROLLER_TYPE_PS5: return PadKind::PlayStation;
        case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO: return PadKind::Switch;
        default: return PadKind::Xbox;
    }
}

const char *KeyName(Key key) {
    const auto i = static_cast<size_t>(key);
    return i < static_cast<size_t>(Key::Count) ? kKeyNames[i] : "?";
}

bool KeyFromName(const std::string &name, Key *out) {
    std::string lower(name);
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    for (size_t i = 0; i < static_cast<size_t>(Key::Count); ++i) {
        if (lower == kKeyNames[i]) {
            *out = static_cast<Key>(i);
            return true;
        }
    }
    return false;
}

void SwapBuffers() {
    if (g_window) {
        // SDL's offscreen driver (the tests) never hands a frame to the GL driver at a swap: the commands of every
        // frame pile up in memory (250 to 500 KB each). Flush there; a real window's swap does it itself.
        static void (*const flush)() = [] {
            const char *driver = SDL_GetCurrentVideoDriver();
            return driver && std::strcmp(driver, "offscreen") == 0
                       ? reinterpret_cast<void (*)()>(SDL_GL_GetProcAddress("glFlush")) : nullptr;
        }();
        if (flush) flush();
        SDL_GL_SwapWindow(g_window);
    }
    ++g_frames;
}

bool ToggleFullscreen() {
    if (!g_window) return false;
    if (ScreenExtra() > 0) {  // (never SDL's full screen: the display must not switch over)
        const int display = std::max(0, SDL_GetWindowDisplayIndex(g_window));
        g_fullscreen = !g_fullscreen;
        SDL_RestoreWindow(g_window);
        SDL_SetWindowBordered(g_window, g_fullscreen ? SDL_FALSE : SDL_TRUE);
        SDL_SetWindowResizable(g_window, g_fullscreen ? SDL_FALSE : SDL_TRUE);
        if (g_fullscreen) {
            PlaceBorderless();
        } else {
            g_extra_top = g_extra_right = 0;
            SDL_SetWindowSize(g_window, g_windowed_w, g_windowed_h);
            const int centred = static_cast<int>(SDL_WINDOWPOS_CENTERED_DISPLAY(static_cast<unsigned>(display)));
            SDL_SetWindowPosition(g_window, centred, centred);
        }
        ApplySwapInterval();
        return g_fullscreen;
    }
    if (g_fullscreen) {
        if (SDL_SetWindowFullscreen(g_window, 0) != 0) {
            std::fprintf(stderr, "window: leaving fullscreen failed: %s\n", SDL_GetError());
            return g_fullscreen;
        }
        SDL_RestoreWindow(g_window);
        SDL_SetWindowSize(g_window, g_windowed_w, g_windowed_h);
        SDL_SetWindowPosition(g_window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
        g_fullscreen = false;
    } else {
        if (SDL_SetWindowFullscreen(g_window, SDL_WINDOW_FULLSCREEN_DESKTOP) != 0) {
            std::fprintf(stderr, "window: borderless fullscreen failed: %s\n", SDL_GetError());
            return g_fullscreen;
        }
        g_fullscreen = true;
    }
    ApplySwapInterval();
    return g_fullscreen;
}

bool IsFullscreen() { return g_fullscreen; }

// ---------------------------------------------------------------------------
// T10 / T11 (Milestone 149): the Display rows and the button remapping.

void SetFullscreen(bool on) {
    if (g_window && on != g_fullscreen) ToggleFullscreen();
}

void SetWindowedSize(int w, int h) {
    g_windowed_w = std::max(64, w), g_windowed_h = std::max(64, h);
    if (!g_window || g_fullscreen) return;
    const int display = std::max(0, SDL_GetWindowDisplayIndex(g_window));
    SDL_SetWindowSize(g_window, g_windowed_w, g_windowed_h);
    const int centred = static_cast<int>(SDL_WINDOWPOS_CENTERED_DISPLAY(static_cast<unsigned>(display)));
    SDL_SetWindowPosition(g_window, centred, centred);
}

void SetVsync(bool on) {
    g_vsync_wanted = on;
    ApplySwapInterval();
}

void GetDisplaySize(int *w, int *h) {
    *w = *h = 0;
    if (!g_window) return;
    SDL_Rect r;
    if (SDL_GetDisplayUsableBounds(std::max(0, SDL_GetWindowDisplayIndex(g_window)), &r) == 0) *w = r.w, *h = r.h;
}

void SetTouchRows(bool off, int opacity, bool vibration, const std::string &layout, const std::string &hint) {
#if defined(__ANDROID__)
    static std::string told;
    const std::string now = std::to_string(off) + "|" + std::to_string(opacity) + "|" + std::to_string(vibration) + "|" + layout + "|" + hint;
    if (now == told) return;
    told = now;
    std::printf("touch rows: %s, opacity %d, vibration %s, layout \"%s\"\n", off ? "off" : "auto", opacity, vibration ? "on" : "off", layout.c_str());
    droid::TouchRows(off, opacity, vibration, layout, hint);
#else
    (void)off, (void)opacity, (void)vibration, (void)layout, (void)hint;
#endif
}
#if defined(__ANDROID__)
bool TakeTouchOn() { return droid::TakeTouchOn(); }
void TouchEdit(bool on) {
    g_touch_edit = on;
    droid::TouchCommand(on ? 1 : 0);
    if (on) return;
    Event up;  // (a finger the game still believes in would walk the player: the field's touch control)
    up.type = EventType::TouchUp;
    g_queue.push_back(up);
}
void TouchSize(int d) { droid::TouchCommand(d < 0 ? 2 : 3); }
void TouchReset() { droid::TouchCommand(4); }
std::string TouchLayout() { return droid::TouchLayout(); }
bool TouchPicked(int *key, int *step) {
    const int at = droid::TouchPickedAt(step);
    if (at < 0 || at > kTouchCount) return false;
    *key = -1;
    if (at < kTouchCount) {
        Key keys[kTouchCount];
        TouchKeys(keys);
        *key = static_cast<int>(keys[at]);
    }
    return true;
}
#else
bool TakeTouchOn() { return false; }
void TouchEdit(bool) {}
void TouchSize(int) {}
void TouchReset() {}
std::string TouchLayout() { return {}; }
bool TouchPicked(int *, int *) { return false; }
#endif

// No real pad: the on-screen one, whose letters move with their jobs (TellTouchPad).
bool OnTouchPad() {
#if defined(__ANDROID__)
    for (int i = 0; i < SDL_NumJoysticks(); ++i)
        if (SDL_IsGameController(i)) return false;
    return true;
#else
    return false;
#endif
}

bool IsRemappable(Key k) { return DefaultPadSource(k) != kNoSource; }

std::string PadBinding(Key k) {
    InitBinds();
    return IsRemappable(k) ? SourceName(g_pad_src[static_cast<size_t>(k)]) : "";
}

std::string KeyBinding(Key k) {
    InitBinds();
    return IsRemappable(k) ? std::string(SDL_GetKeyName(g_key_code[static_cast<size_t>(k)])) : "";
}

std::string DefaultPadBinding(Key k) { return IsRemappable(k) ? SourceName(DefaultPadSource(k)) : ""; }
std::string DefaultKeyBinding(Key k) { return IsRemappable(k) ? std::string(SDL_GetKeyName(DefaultKeycode(k))) : ""; }

bool SetPadBinding(Key k, const std::string &name) {
    InitBinds();
    const int src = SourceFromName(name);
    if (!IsRemappable(k) || src == kNoSource) return false;
    int &mine = g_pad_src[static_cast<size_t>(k)];
    if (mine == src) return true;
    const Key other = KeyOfSource(src);
    if (other != Key::Count) g_pad_src[static_cast<size_t>(other)] = mine;  // (the swap)
    mine = src;
    ReleaseAll();
#if defined(__ANDROID__)
    TellTouchPad();
#endif
    return true;
}

bool SetKeyBinding(Key k, const std::string &name) {
    InitBinds();
    const SDL_Keycode code = SDL_GetKeyFromName(name.c_str());
    if (!IsRemappable(k) || IsFixedKeycode(code)) return false;
    SDL_Keycode &mine = g_key_code[static_cast<size_t>(k)];
    if (mine == code) return true;
    const Key other = KeyOfKeycode(code);
    if (other != Key::Count) g_key_code[static_cast<size_t>(other)] = mine;
    mine = code;
    ReleaseAll();
    return true;
}

void ResetBindings(bool pad, bool keyboard) {
    InitBinds();
    for (const Key k : kRemap) {
        if (pad) g_pad_src[static_cast<size_t>(k)] = DefaultPadSource(k);
        if (keyboard) g_key_code[static_cast<size_t>(k)] = DefaultKeycode(k);
    }
    ReleaseAll();
#if defined(__ANDROID__)
    TellTouchPad();
#endif
}

void BeginCapture(bool pad) {
    g_capture = pad ? 1 : 2;
    g_has_capture = false;
    g_captured.clear();
}

void EndCapture() { g_capture = 0; }

bool TakeCapture(std::string *name) {
    if (!g_has_capture) return false;
    g_has_capture = false;
    *name = g_captured;
    return true;
}

void GetDrawableSize(int *width, int *height) {
    if (g_window) {
        SDL_GL_GetDrawableSize(g_window, width, height);
        *width = std::max(1, *width - g_extra_right);  // (the hidden row / column is not part of the picture)
        *height = std::max(1, *height - g_extra_top);
        if (g_wide169) {
            if (*width * 9 > *height * 16) *width = *height * 16 / 9;
            else *height = *width * 9 / 16;
        }
    } else {
        *width = 0;
        *height = 0;
    }
}

// ---------------------------------------------------------------------------
// The Android version (platform.h).

bool PhoneRows() {
#if defined(__ANDROID__)
    return true;
#else
    static const bool on = std::getenv("FFD_PHONE") != nullptr;
    return on;
#endif
}

void SetWide169(bool on) { g_wide169 = on; }

void PictureOrigin(int *x, int *y) {
    *x = *y = 0;
    if (!g_wide169 || !g_window) return;
    int w = 0, h = 0, sw = 0, sh = 0;
    GetDrawableSize(&w, &h);
    SDL_GL_GetDrawableSize(g_window, &sw, &sh);
    sw -= g_extra_right, sh -= g_extra_top;
    *x = (sw - w) / 2;
    *y = sh - h - (sh - h) / 2;  // (an odd row: below the picture)
}

void ScreenInsets(int *x, int *y, int *corner) {
    *x = *y = *corner = 0;
    static const char *const test = std::getenv("FFD_INSETS");
    if (test) {
        std::sscanf(test, "%d,%d,%d", x, y, corner);
        return;
    }
#if defined(__ANDROID__)
    int l = 0, t = 0, r = 0, b = 0, px = 0, py = 0, w = 0, h = 0;
    droid::Insets(&l, &t, &r, &b, corner);
    if (!(l | t | r | b | *corner)) return;
    PictureOrigin(&px, &py);
    GetDrawableSize(&w, &h);
    // (the same on both sides: the picture stays in the middle and does not jump when the phone is turned over)
    *x = std::clamp(std::max(l, r) - px, 0, w / 8), *y = std::clamp(std::max(t, b) - py, 0, h / 8);
    if (px > 0 || py > 0) *corner = std::max(0, *corner - std::max(px, py));  // (16:9: the bars take the corners, or most of them)
#endif
}

void WantRate([[maybe_unused]] int cap) {
#if defined(__ANDROID__)
    droid::WantRate(cap);
#endif
}

bool Held() {
#if defined(__ANDROID__)
    if (!droid::InCall()) g_call_skip = false;
    return InputHeld() || (g_window && !(SDL_GetWindowFlags(g_window) & SDL_WINDOW_INPUT_FOCUS));
#else
    return false;
#endif
}

bool TakeResumed() {
    const bool yes = g_resumed;
    g_resumed = false;
    return yes;
}

bool TakeContextLost() {
    const bool lost = g_context_lost;
    g_context_lost = false;
    return lost;
}

void LoseContext() {
    if (!g_window || !g_context) return;
    SDL_GL_DeleteContext(g_context);
    g_context = SDL_GL_CreateContext(g_window);
    g_context_lost = g_context != nullptr;
    ApplySwapInterval();
}

namespace {
Uint64 ClockStart() {
    static const Uint64 start = SDL_GetPerformanceCounter();
    return start;
}
}  // namespace

double NowSeconds() {
    static const Uint64 start = ClockStart();
    static const double inv_freq = 1.0 / static_cast<double>(SDL_GetPerformanceFrequency());
    return static_cast<double>(SDL_GetPerformanceCounter() - start) * inv_freq;
}

void ClockOrigin(uint64_t *counter, uint64_t *freq) {
    *counter = ClockStart();
    *freq = SDL_GetPerformanceFrequency();
}

void SleepUntil(double deadline) {
    constexpr double kSpinWindow = 0.002;  // SDL_Delay granularity margin
    for (;;) {
        const double left = deadline - NowSeconds();
        if (left <= 0.0) return;
        if (left > kSpinWindow) {
            SDL_Delay(static_cast<Uint32>((left - kSpinWindow) * 1000.0));
        } else {
            SDL_Delay(0);  // yield, then re-check the counter
        }
    }
}

void ShowError(const char *title, const std::string &text) { SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title, text.c_str(), nullptr); }

std::string GetBasePath() {
    std::string out;
    if (char *p = SDL_GetBasePath()) {
        out = p;
        SDL_free(p);
    }
    return out;
}

const char *NullDevicePath() {
#if defined(_WIN32)
    return "NUL";
#else
    return "/dev/null";
#endif
}

std::vector<std::string> EnvironmentNames() {
    std::vector<std::string> out;
#if defined(_WIN32)
    char **env = _environ;
#else
    char **env = environ;
#endif
    for (char **e = env; e && *e; ++e) {
        const char *eq = std::strchr(*e, '=');
        if (eq && eq[1]) out.emplace_back(*e, static_cast<size_t>(eq - *e));
    }
    return out;
}

std::string GetSaveDir() {
    std::string dir;
    if (const char *env = std::getenv("FFD_SAVE_DIR"); env && *env) dir = env;
    else dir = GetBasePath() + "save";
    if (!dir.empty() && dir.back() != '/' && dir.back() != '\\') dir += '/';
    return dir;
}

bool ReadFileBytes(const std::string &path, std::vector<uint8_t> *out) {
#if defined(__ANDROID__)
    if (saves::IsSave(path)) saves::Start();
#endif
    std::FILE *f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    out->clear();
    uint8_t buf[65536];
    size_t n = 0;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) out->insert(out->end(), buf, buf + n);
    const bool ok = !std::ferror(f);
    std::fclose(f);
    return ok;
}

bool WriteFileBytes(const std::string &path, const std::vector<uint8_t> &bytes) {
#if defined(__ANDROID__)
    if (saves::IsSave(path)) return saves::Write(bytes);
#endif
    // Write to a temporary name, then replace: a crash mid-save keeps the old file.
    const std::string tmp = path + ".tmp";
    std::FILE *f = std::fopen(tmp.c_str(), "wb");
    if (!f) return false;
    const bool ok = std::fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
    if (std::fclose(f) != 0 || !ok) {
        std::remove(tmp.c_str());
        return false;
    }
    std::error_code ec;
    std::filesystem::rename(tmp, path, ec);
    if (ec) {
        std::remove(tmp.c_str());
        return false;
    }
    return true;
}

void RemoveFile(const std::string &path) {
    std::error_code ec;
    std::filesystem::remove(path, ec);
}

std::FILE *OpenRead(const std::string &path) {
#if defined(__ANDROID__)
    if (apk::IsAsset(path)) return apk::Open(path);
#endif
    return std::fopen(path.c_str(), "rb");
}

bool FileExists(const std::string &path) {
#if defined(__ANDROID__)
    if (apk::IsAsset(path)) return apk::FileExists(path);
#endif
    std::error_code ec;
    return std::filesystem::is_regular_file(path, ec);
}

bool DirExists(const std::string &path) {
#if defined(__ANDROID__)
    if (apk::IsAsset(path)) return apk::DirExists(path);
#endif
    std::error_code ec;
    return std::filesystem::is_directory(path, ec);
}

bool MakeDirs(const std::string &path) {
    if (path.empty()) {
        return true;
    }
    std::error_code ec;
    std::filesystem::create_directories(path, ec);
    return std::filesystem::is_directory(path, ec);
}

}  // namespace ffd::platform
