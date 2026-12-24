// bridge_android.cpp -- the native end of android/java (GameActivity, GamePads); see bridge_android.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: PLATFORM the Android version's screen, calls and pads

#include "platform/bridge_android.h"

#include <jni.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <string>

namespace ffd::platform::droid {

namespace {

std::atomic<float> g_hz{0.f};
std::atomic<int> g_inset[5];
std::atomic<bool> g_call{false}, g_pads{false};
std::mutex g_said_lock;
std::string g_said;  // the activity's lines, until the game's thread logs them
jclass g_class = nullptr;
jmethodID g_want_rate = nullptr, g_poll_pads = nullptr, g_pad_opened = nullptr, g_touch_names = nullptr, g_touch_rows = nullptr, g_touch_command = nullptr, g_touch_layout = nullptr;
std::atomic<int> g_touch_pick{-1}, g_touch_step{4};
std::atomic<bool> g_touch_on{false};

struct Pad {
    int value[SDL_CONTROLLER_AXIS_MAX] = {};
    bool button[2] = {};  // L2 / R2 as buttons
    bool own[2] = {};     // ... which SDL's mapping already turns into the trigger
};
std::map<SDL_JoystickID, Pad> g_pad;

// A generic pad's numbered buttons (BUTTON_1 = SDL's 20 ...), in the order most of them have: A B X Y L R, then with trigger axes
// Select Start and the sticks, without them L2 R2 first. Everything can be changed on the remap page.
std::string Numbered(int axes) {
    std::string m = "a:b20,b:b21,x:b22,y:b23,leftshoulder:b24,rightshoulder:b25,dpup:b11,dpdown:b12,dpleft:b13,dpright:b14,";
    m += axes >= 6 ? "back:b26,start:b27,leftstick:b28,rightstick:b29,lefttrigger:a4,righttrigger:a5,"
                   : "lefttrigger:b26,righttrigger:b27,back:b28,start:b29,leftstick:b30,rightstick:b31,";
    if (axes >= 2) m += "leftx:a0,lefty:a1,";
    if (axes >= 4) m += "rightx:a2,righty:a3,";
    return m;
}

void Remove(std::string *m, const char *key) {
    const size_t at = m->find(std::string(",") + key + ":");
    if (at == std::string::npos) return;
    const size_t end = m->find(',', at + 1);
    m->erase(at + 1, end == std::string::npos ? std::string::npos : end - at);
}

}  // namespace

double RefreshHz() { return static_cast<double>(g_hz.load()); }

void Insets(int *l, int *t, int *r, int *b, int *corner) {
    int *const out[] = {l, t, r, b, corner};
    for (int i = 0; i < 5; ++i) *out[i] = g_inset[i].load();
}

bool InCall() { return g_call.load(); }

void WantRate(int cap) {
    auto *env = static_cast<JNIEnv *>(SDL_AndroidGetJNIEnv());
    if (env && g_want_rate) env->CallStaticVoidMethod(g_class, g_want_rate, static_cast<jint>(cap));
}

void TouchNames(const std::string &names) {
    auto *env = static_cast<JNIEnv *>(SDL_AndroidGetJNIEnv());
    if (!env || !g_touch_names) return;
    jstring s = env->NewStringUTF(names.c_str());
    env->CallStaticVoidMethod(g_class, g_touch_names, s);
    env->DeleteLocalRef(s);
}

void TouchRows(bool off, int opacity, bool vibration, const std::string &layout, const std::string &hint) {
    auto *env = static_cast<JNIEnv *>(SDL_AndroidGetJNIEnv());
    if (!env || !g_touch_rows) return;
    // (the hint as UTF-16: NewStringUTF takes no four-byte letters and the texts are ours)
    jstring l = env->NewStringUTF(layout.c_str()), h = env->NewStringUTF(hint.c_str());
    env->CallStaticVoidMethod(g_class, g_touch_rows, static_cast<jboolean>(off), static_cast<jint>(opacity), static_cast<jboolean>(vibration), l, h);
    if (env->ExceptionCheck()) env->ExceptionClear();
    env->DeleteLocalRef(l), env->DeleteLocalRef(h);
}

void TouchCommand(int what) {
    auto *env = static_cast<JNIEnv *>(SDL_AndroidGetJNIEnv());
    if (env && g_touch_command) env->CallStaticVoidMethod(g_class, g_touch_command, static_cast<jint>(what));
}

std::string TouchLayout() {
    auto *env = static_cast<JNIEnv *>(SDL_AndroidGetJNIEnv());
    if (!env || !g_touch_layout) return {};
    auto s = static_cast<jstring>(env->CallStaticObjectMethod(g_class, g_touch_layout));
    std::string out;
    if (const char *t = s ? env->GetStringUTFChars(s, nullptr) : nullptr) out = t, env->ReleaseStringUTFChars(s, t);
    if (s) env->DeleteLocalRef(s);
    return out;
}

bool TakeTouchOn() { return g_touch_on.exchange(false); }

int TouchPickedAt(int *step) {
    *step = g_touch_step.load();
    return g_touch_pick.load();
}

void PollPads() {
    {
        const std::lock_guard<std::mutex> lock(g_said_lock);
        if (!g_said.empty()) std::fputs(g_said.c_str(), stdout), g_said.clear();
    }
    if (!g_pads.exchange(false)) return;
    auto *env = static_cast<JNIEnv *>(SDL_AndroidGetJNIEnv());
    if (env && g_poll_pads) env->CallStaticVoidMethod(g_class, g_poll_pads);
}

SDL_JoystickID OpenPad(int index) {
    const SDL_JoystickID id = SDL_JoystickGetDeviceInstanceID(index);
    if (id < 0 || SDL_GameControllerFromInstanceID(id)) return -1;
    const SDL_JoystickGUID guid = SDL_JoystickGetDeviceGUID(index);
    char hex[33];
    SDL_JoystickGetGUIDString(guid, hex, sizeof hex);
    // (SDL's Android GUID ends with the button and axis masks; the axis mask's 0x4000 is GamePads': axes 2 / 3 are the triggers)
    const unsigned buttons = guid.data[12] | guid.data[13] << 8, axes = guid.data[14] | guid.data[15] << 8;
    const char *name = SDL_JoystickNameForIndex(index);
    std::string map;
    if (SDL_IsGameController(index)) {
        if (char *m = SDL_GameControllerMappingForDeviceIndex(index)) map = m, SDL_free(m);
        if (map.empty()) return -1;
        if (map.back() != ',') map += ',';
        const std::string was = map;
        if ((axes & 0x4000) && map.find("lefttrigger:") == std::string::npos) {
            Remove(&map, "rightx"), Remove(&map, "righty");
            map += "lefttrigger:a2,righttrigger:a3,";
        } else if (map.find("lefttrigger:") == std::string::npos && (buttons & 0x8000)) {
            map += "lefttrigger:b15,righttrigger:b16,";
        }
        if (map == was) map.clear();
        else map.replace(0, map.find(','), hex);  // (this device's own entry, also where SDL's is a common one)
    } else {
        SDL_Joystick *j = SDL_JoystickOpen(index);
        const int nb = j ? SDL_JoystickNumButtons(j) : 0, na = j ? SDL_JoystickNumAxes(j) : 0;
        if (nb >= 24) {  // (BUTTON_1..4 at least: GamePads gives a device without a pad's buttons none at all)
            std::string clean = name ? name : "pad";
            std::replace(clean.begin(), clean.end(), ',', ' ');
            map = std::string(hex) + "," + clean + "," + Numbered(na);
        }
        if (j) SDL_JoystickClose(j);
        if (map.empty()) {
            std::printf("pad: \"%s\" is none (no buttons)\n", name ? name : "?");
            return -1;
        }
    }
    if (!map.empty() && SDL_GameControllerAddMapping(map.c_str()) < 0) std::fprintf(stderr, "pad: mapping refused: %s\n", SDL_GetError());
    SDL_GameController *c = SDL_GameControllerOpen(index);
    if (!c) {
        std::fprintf(stderr, "pad: \"%s\" cannot be opened: %s\n", name ? name : "?", SDL_GetError());
        return -1;
    }
    Pad &p = g_pad[id];
    p = Pad{};
    if (auto *env = static_cast<JNIEnv *>(SDL_AndroidGetJNIEnv()); env && g_pad_opened) env->CallStaticVoidMethod(g_class, g_pad_opened, static_cast<jint>(index));
    const SDL_GameControllerAxis trig[2] = {SDL_CONTROLLER_AXIS_TRIGGERLEFT, SDL_CONTROLLER_AXIS_TRIGGERRIGHT};
    for (int i = 0; i < 2; ++i) p.own[i] = SDL_GameControllerGetBindForAxis(c, trig[i]).bindType == SDL_CONTROLLER_BINDTYPE_BUTTON;
    std::printf("pad: \"%s\" %04x:%04x, buttons %04x, axes %04x%s\n", name ? name : "?", SDL_JoystickGetDeviceVendor(index), SDL_JoystickGetDeviceProduct(index), buttons, axes,
                map.empty() ? "" : ", mapping completed");
    return id;
}

void ClosePad(SDL_JoystickID id) { g_pad.erase(id); }

int Axis(SDL_JoystickID id, int axis, int value) {
    if (axis < 0 || axis >= SDL_CONTROLLER_AXIS_MAX) return value;
    const auto it = g_pad.find(id);
    if (it != g_pad.end()) it->second.value[axis] = value;
    int best = 0;
    for (const auto &[k, p] : g_pad) {
        int v = p.value[axis];
        if (axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT && p.button[0]) v = 32767;
        if (axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT && p.button[1]) v = 32767;
        if (std::abs(v) > std::abs(best)) best = v;
    }
    return best;
}

bool TriggerButton(SDL_JoystickID id, int button, bool down, int *axis) {
    const auto it = g_pad.find(id);
    if (it == g_pad.end() || (button != 15 && button != 16)) return false;
    const int side = button - 15;
    if (it->second.own[side]) return false;
    it->second.button[side] = down;
    *axis = side ? SDL_CONTROLLER_AXIS_TRIGGERRIGHT : SDL_CONTROLLER_AXIS_TRIGGERLEFT;
    return true;
}

}  // namespace ffd::platform::droid

using namespace ffd::platform;

extern "C" {

JNIEXPORT void JNICALL Java_com_ffd_pixelremaster_GameActivity_nativeSetup(JNIEnv *env, jclass c) {
    droid::g_class = static_cast<jclass>(env->NewGlobalRef(c));
    droid::g_want_rate = env->GetStaticMethodID(c, "wantRate", "(I)V");
    droid::g_poll_pads = env->GetStaticMethodID(c, "pollPads", "()V");
    droid::g_pad_opened = env->GetStaticMethodID(c, "padOpened", "(I)V");
    droid::g_touch_names = env->GetStaticMethodID(c, "touchNames", "(Ljava/lang/String;)V");
    droid::g_touch_rows = env->GetStaticMethodID(c, "touchRows", "(ZIZLjava/lang/String;Ljava/lang/String;)V");
    droid::g_touch_command = env->GetStaticMethodID(c, "touchCommand", "(I)V");
    droid::g_touch_layout = env->GetStaticMethodID(c, "touchLayout", "()Ljava/lang/String;");
}

JNIEXPORT void JNICALL Java_com_ffd_pixelremaster_GameActivity_nativeRefresh(JNIEnv *, jclass, jfloat hz) { droid::g_hz.store(hz); }

JNIEXPORT void JNICALL Java_com_ffd_pixelremaster_GameActivity_nativeInsets(JNIEnv *, jclass, jint l, jint t, jint r, jint b, jint corner) {
    const int v[] = {l, t, r, b, corner};
    for (int i = 0; i < 5; ++i) droid::g_inset[i].store(v[i]);
}

JNIEXPORT void JNICALL Java_com_ffd_pixelremaster_GameActivity_nativeCall(JNIEnv *, jclass, jboolean on) { droid::g_call.store(on == JNI_TRUE); }

JNIEXPORT void JNICALL Java_com_ffd_pixelremaster_GameActivity_nativePadsChanged(JNIEnv *, jclass) { droid::g_pads.store(true); }

// A button of the on-screen pad (100 / 101: the triggers; platform_sdl.cpp TouchKey): SDL's queue takes events from any thread.
JNIEXPORT void JNICALL Java_com_ffd_pixelremaster_GameActivity_nativeTouch(JNIEnv *, jclass, jint source, jboolean down) {
    SDL_Event ev;
    SDL_zero(ev);
    ev.type = down ? SDL_CONTROLLERBUTTONDOWN : SDL_CONTROLLERBUTTONUP;
    ev.cbutton.which = droid::kTouchPad;
    ev.cbutton.button = static_cast<Uint8>(source);
    ev.cbutton.state = down ? SDL_PRESSED : SDL_RELEASED;
    SDL_PushEvent(&ev);
}

// The editor of the on-screen pad: the picked button and its size; a touch beside the buttons (surface pixels); the buttons asked back.
JNIEXPORT void JNICALL Java_com_ffd_pixelremaster_GameActivity_nativeTouchPicked(JNIEnv *, jclass, jint button, jint step) {
    droid::g_touch_pick.store(button), droid::g_touch_step.store(step);
}
JNIEXPORT void JNICALL Java_com_ffd_pixelremaster_GameActivity_nativeTouchTap(JNIEnv *, jclass, jint x, jint y, jboolean down) {
    SDL_Event ev;
    SDL_zero(ev);
    ev.type = SDL_USEREVENT;
    ev.user.code = droid::kTouchTap;
    ev.user.windowID = down ? 1 : 0;
    ev.user.data1 = reinterpret_cast<void *>(static_cast<intptr_t>(x)), ev.user.data2 = reinterpret_cast<void *>(static_cast<intptr_t>(y));
    SDL_PushEvent(&ev);
}
JNIEXPORT void JNICALL Java_com_ffd_pixelremaster_GameActivity_nativeTouchOn(JNIEnv *, jclass) { droid::g_touch_on.store(true); }

// The activity's lines for the game's log (sizes, screen modes).
JNIEXPORT void JNICALL Java_com_ffd_pixelremaster_GameActivity_nativeLog(JNIEnv *env, jclass, jstring s) {
    if (const char *t = env->GetStringUTFChars(s, nullptr)) {
        const std::lock_guard<std::mutex> lock(droid::g_said_lock);
        droid::g_said += t, droid::g_said += '\n';
        env->ReleaseStringUTFChars(s, t);
    }
}

}  // extern "C"
