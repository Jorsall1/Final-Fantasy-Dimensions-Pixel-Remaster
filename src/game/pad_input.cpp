// pad_input.cpp -- see pad_input.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: ENHANCEMENT native keyboard / gamepad input (Android: touch only)

#include "game/pad_crawl.h"
#include "game/pad_input.h"
#include "game/lang.h"
#include "render/lang_font.h"

#include <cstdio>
#include <cstdlib>

namespace ffd::game {

using platform::EventType;
using platform::Key;

// Test canary (Milestone 163, STEP 4 "take one key mapping out"): FFD_KEY_CANARY=<key name> (platform::KeyName, e.g. down) -- that
// key never reaches the game (block t33m must fail: the shop's last row is never reached).
static bool DroppedKey(Key k) {
    static const Key dropped = [] {
        Key out = Key::Count;
        if (const char *c = std::getenv("FFD_KEY_CANARY")) platform::KeyFromName(c, &out);
        return out;
    }();
    return k == dropped;
}

void PadInput::OnEvent(const platform::Event &ev) {
    if ((ev.type == EventType::KeyDown || ev.type == EventType::KeyUp) && DroppedKey(ev.key)) return;
    switch (ev.type) {
        case EventType::Text:
            if (ev.ch >= 0x20 && ev.ch <= 0x7e && typed_latch_.size() < 64) typed_latch_ += static_cast<char>(ev.ch);
            // (Milestone 222: a French keyboard's accented letters, as UTF-8)
            if (ev.ch >= 0xc0 && ev.ch < 0x800 && typed_latch_.size() < 64 && lang::Current() == fs::Language::French && render::langfont::Find(static_cast<uint32_t>(ev.ch), false))
                typed_latch_ += {static_cast<char>(0xc0 | ev.ch >> 6), static_cast<char>(0x80 | (ev.ch & 0x3f))};
            // (Milestone 223: what an input method writes -- kana, Chinese characters, Hangul --, where the language's font has the character)
            if (ev.ch >= 0x3041 && ev.ch < 0x10000 && typed_latch_.size() < 64 && render::langfont::Tall() && render::langfont::Find(static_cast<uint32_t>(ev.ch), false))
                typed_latch_ += {static_cast<char>(0xe0 | ev.ch >> 12), static_cast<char>(0x80 | (ev.ch >> 6 & 0x3f)), static_cast<char>(0x80 | (ev.ch & 0x3f))};
            break;
        case EventType::KeyDown:
            if (ev.key < Key::Count) {
                const int i = Index(ev.key);
                ++sources_[i];
                latched_[i] = true;
            }
            break;
        case EventType::KeyUp:
            if (ev.key < Key::Count) {
                const int i = Index(ev.key);
                if (sources_[i] > 0) --sources_[i];
            }
            break;
        case EventType::TouchDown:
            touch_down_ = true;
            touch_latched_ = true;
            touch_x_ = ev.x;
            touch_y_ = ev.y;
            break;
        case EventType::TouchMove:
            touch_x_ = ev.x;
            touch_y_ = ev.y;
            break;
        case EventType::TouchUp:
            touch_down_ = false;
            break;
        case EventType::Quit:
        case EventType::ToggleFullscreen:
            break;
    }
}

void PadInput::BeginTick() {
    typed_.swap(typed_latch_);
    typed_latch_.clear();
    // PARITY: ENHANCEMENT test log (Milestone 147, T9: block pad): FFD_KEY_LOG=1 prints each key's press and release as the ticks see them
    static const bool key_log = std::getenv("FFD_KEY_LOG") != nullptr;
    ++ticks_;
    crawl::Tick(ticks_);
    for (int i = 0; i < kKeys; ++i) {
        const bool was = held_[i];
        held_[i] = sources_[i] > 0 || latched_[i];
        if (key_log && (held_[i] != was || (latched_[i] && was)))
            std::printf("keys: tick %llu %c%s\n", static_cast<unsigned long long>(ticks_), held_[i] && (latched_[i] || !was) ? '+' : '-',
                        platform::KeyName(static_cast<Key>(i)));
        pressed_[i] = latched_[i];
        if (pressed_[i]) crawl::Act(platform::KeyName(static_cast<Key>(i)), false);
        latched_[i] = false;
        if (pressed_[i]) {
            hold_ticks_[i] = 0;
            repeat_[i] = true;
        } else if (held_[i]) {
            ++hold_ticks_[i];
            repeat_[i] = hold_ticks_[i] >= kRepeatDelay && (hold_ticks_[i] - kRepeatDelay) % kRepeatInterval == 0;
            if (repeat_[i]) crawl::Act(platform::KeyName(static_cast<Key>(i)), true);
        } else {
            hold_ticks_[i] = 0;
            repeat_[i] = false;
        }
    }
    touch_pressed_ = touch_latched_;
    touch_latched_ = false;
}

bool PadInput::AnyConfirm() const { return Pressed(Key::Confirm) || Pressed(Key::Start); }

}  // namespace ffd::game
