// field_button.cpp -- see field_button.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: VERIFIED emu_mapload (tools/parity/emu_mapload.py: unicorn)

#include "game/field_button.h"

namespace ffd::game::fieldbtn {

bool g_canary = false;

// PARITY: VERIFIED FieldClass::AddScriptButton @ 0x3d5c54..0x3d5fa8; emu_mapload
void AddScriptButton(Host &h, Buttons &b, int32_t id, int32_t text, int32_t x, int32_t y, int32_t w, int32_t ht, bool push,
                     bool sync) {
    for (Button &k : b) {
        if (!k.present || k.id != id) continue;
        k.text = text;
        k.x = x, k.y = y, k.w = w, k.h = ht;
        k.push = push, k.sync = sync;
        return;
    }
    for (int32_t i = 0; i < kButtons; ++i) {
        Button &k = b[static_cast<size_t>(i)];
        if ((k.present || k.id >= 0) && !(g_canary && i == kButtons - 1)) continue;
        h.NewButton(i, id | kIdBit);
        k = Button{};
        k.present = k.owned = true;
        k.id = id;
        k.text = text;
        k.x = x, k.y = y, k.w = w, k.h = ht;
        k.wb0 = 0xc8;
        if (h.StringWidth(text) > w - 16) k.font = 14;
        k.push = push, k.sync = sync;
        h.AddItem(i);
        return;
    }
}

// PARITY: VERIFIED FieldClass::RemoveScriptButton @ 0x3d5fa8..0x3d6138; emu_mapload
void RemoveScriptButton(Host &h, Buttons &b, int32_t id) {
    for (int32_t i = 0; i < kButtons; ++i) {
        Button &k = b[static_cast<size_t>(i)];
        if (!k.present || k.id != id) continue;
        if (h.IsActiveItem(i)) h.ResetSelectState();
        h.RemoveItem(i);
        k = Button{};
        return;
    }
}

// PARITY: VERIFIED FieldClass::ReleaseScriptButton @ 0x3d635c..0x3d63e0; emu_mapload
void ReleaseScriptButton(Host &h, Buttons &b) {
    for (int32_t i = 0; i < kButtons; ++i) {
        Button &k = b[static_cast<size_t>(i)];
        if (!k.present || k.id < 0 || !k.owned) continue;
        h.RemoveItem(i);
        k = Button{};
    }
}

}  // namespace ffd::game::fieldbtn
