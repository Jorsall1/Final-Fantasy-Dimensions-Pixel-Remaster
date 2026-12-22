// pad_input.h -- native keyboard / gamepad / touch state for the game logic.
//
// The original engine is touch-only: MtxTouchPanel holds the touches, and the
// only key that reaches it is Android BACK (getKeyEvent bit 0x2, which
// MainScene::Run turns into GameClass+0x28 = 0x400000). Both reference
// wrappers fake touches for buttons: ffd-vita fakeInput() maps the D-pad to
// fixed screen coordinates (loader/main.c:1625), and ffd_nx synthesises
// touch points and the BACK bit (source/main.c:246-301). The native port
// instead gives scenes real directional / confirm / cancel input, sampled
// once per 30 Hz logic tick (GameClass::run), with menu auto-repeat.
//
// Several physical sources can hold one logical key (D-pad + stick +
// keyboard), so holds are counted, not toggled. A press and release between
// two ticks still registers as Pressed() on the next tick.
//
// This software may be modified and distributed under the terms of the MIT license.

#pragma once

#include <cstdint>
#include <string>

#include "platform/platform.h"

namespace ffd::game {

class PadInput {
public:
    // Auto-repeat at the 30 Hz logic rate: first repeat after 10 ticks
    // (333 ms), then every 3 ticks (100 ms).
    static constexpr int kRepeatDelay = 10;
    static constexpr int kRepeatInterval = 3;

    // Feed a platform event. Touch coordinates must already be in virtual
    // (640x384) space.
    void OnEvent(const platform::Event &ev);

    // Latch this tick's edges. Call once at the start of every logic tick.
    void BeginTick();

    bool Held(platform::Key k) const { return held_[Index(k)]; }
    bool Pressed(platform::Key k) const { return pressed_[Index(k)]; }
    // Pressed this tick, or auto-repeating while held.
    bool Repeat(platform::Key k) const { return repeat_[Index(k)]; }
    // Any of Confirm / Start pressed this tick.
    bool AnyConfirm() const;

    // Characters typed since the previous tick (platform::SetTextInput).
    const std::string &typed() const { return typed_; }
    bool TouchPressed() const { return touch_pressed_; }
    bool TouchDown() const { return touch_down_; }
    int touch_x() const { return touch_x_; }
    int touch_y() const { return touch_y_; }

private:
    static constexpr int kKeys = static_cast<int>(platform::Key::Count);
    static int Index(platform::Key k) { return static_cast<int>(k) < kKeys ? static_cast<int>(k) : 0; }

    int sources_[kKeys] = {};      // physical sources currently holding the key
    bool latched_[kKeys] = {};     // went down since the last tick
    bool held_[kKeys] = {};
    bool pressed_[kKeys] = {};
    bool repeat_[kKeys] = {};
    int hold_ticks_[kKeys] = {};
    unsigned long long ticks_ = 0;  // (FFD_KEY_LOG's tick count)

    bool touch_down_ = false;
    bool touch_latched_ = false;
    bool touch_pressed_ = false;
    int touch_x_ = 0, touch_y_ = 0;
    std::string typed_latch_, typed_;
};

}  // namespace ffd::game
