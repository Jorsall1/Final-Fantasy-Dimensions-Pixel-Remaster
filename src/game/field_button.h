// field_button.h -- the script's on-screen buttons (SCRIPT_SYSTEM_BUTTON_SET / ERACE; Milestone 109). The shipped one is
// common event 280's "World Map" on the world maps.
//
// Verified 1:1 against libjniproxy.so under unicorn (tools/parity/emu_mapload.py):
//   FieldClass::AddScriptButton(int, char const*, int, int, int, int, bool, bool) @ 0x3d5c54..0x3d5fa8
//   FieldClass::RemoveScriptButton(int)                                           @ 0x3d5fa8..0x3d6138
//   FieldClass::ReleaseScriptButton()                                             @ 0x3d635c..0x3d63e0
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace ffd::game::fieldbtn {

constexpr int32_t kButtons = 8;
constexpr int32_t kIdBit = 0x10000;  // a script button's id in its widget ([FieldClass+0xfbd8] +0x44)

struct Button {
    bool present = false;        // [FieldClass+0xfc30 + 8 i]
    int32_t id = -1;             // +0xfc70 + 4 i
    uint8_t push = 0, sync = 0;  // +0xfc90 + i: it presses Confirm; +0xfc98 + i: it looks like the system button
    bool owned = false;          // the button's widget (+0x20)
    // The JobsMenuButton: +0xc / +0xd visible / enabled, +0x28 x, y, w, h, +0x70 the text size (0: the widget's own),
    // +0xb0, its text (a message number).
    uint8_t visible = 0, enabled = 0;
    int32_t x = 0, y = 0, w = 0, h = 0;
    int32_t font = 0, wb0 = 0;
    int32_t text = 0;
};
using Buttons = std::array<Button, kButtons>;

class Host {
public:
    virtual ~Host() = default;
    virtual int32_t StringWidth(int32_t text) = 0;  // MtxGraphics3D::GetStringWidth
    virtual void NewButton(int32_t slot, int32_t id) = 0;  // new JobsMenuButton(3, id, -1, ..)
    virtual void AddItem(int32_t slot) = 0;         // MenuWidget::AddItem([FieldClass+0xfbd8])
    virtual void RemoveItem(int32_t slot) = 0;      // MenuWidget::RemoveItem(its widget)
    virtual bool IsActiveItem(int32_t slot) = 0;    // its widget's active item is the button
    virtual void ResetSelectState() = 0;            // MenuWidget::ResetSelectState
};

// A button with the id takes the new text and place; else the first free slot gets a new, still hidden one.
void AddScriptButton(Host &h, Buttons &b, int32_t id, int32_t text, int32_t x, int32_t y, int32_t w, int32_t ht, bool push,
                     bool sync);
void RemoveScriptButton(Host &h, Buttons &b, int32_t id);
void ReleaseScriptButton(Host &h, Buttons &b);

extern bool g_canary;  // tools/parity: a full set replaces the last button

}  // namespace ffd::game::fieldbtn
