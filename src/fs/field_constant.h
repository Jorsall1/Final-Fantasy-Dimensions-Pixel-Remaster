// field_constant.dat -- field tuning constants (306 bytes in main.obb),
// loaded by GameClass::LoadBootData @ 0x3dd3c8 and read through the
// GameClass+0x44c90 / FieldClass+0xfbc0 pointers with plain byte reads and
// GetBuffToWord (big-endian s16).
//
// Fields decoded so far (all verified against their readers):
//   +0x0b  u8   chara id meaning "the player" (0x7d)
//   +0x8d  s16  common-event map id (10000, LoadCommonEvent @ 0x3af2c0)
//   +0x9a  u8   oblique min        SetOblique @ 0x3c378c (MATH_MAX)
//   +0x9b  u8   oblique max        (MATH_MIN)
//   +0x9c  u8   oblique default    InitObliqueInfo @ 0x3c3480 (40)
//   +0x9e  u8   fog angle / ramp   Set3DFog @ 0x3bede4: fog end =
//               386 + sin(deg) * h / 2; fog alpha = min(oblique * 254 /
//               this, 254) / 255  (70)
//   +0x9f  s16  map zoom min       SetMapZoom @ 0x3c3814 (2048 = x2 in)
//   +0xa1  s16  map zoom max       (4096)
//   +0xa3  s16  map zoom default   InitMapZoomInfo @ 0x3c34bc (3072)
//   +0xa5  u8 x3 fog colour r, g, b  InitFog @ 0x3c3418 (192, 208, 255)
//
// This software may be modified and distributed under the terms of the MIT license.

#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace ffd::fs {

struct FieldConstant {
    int oblique_min = 0, oblique_max = 90, oblique_default = 40;
    int fog_angle = 70;
    // The message window (FieldClass::SetMessage / MoveMessage / DrawMessage, game/field_msg.h): +0x6b the
    // page arrow's bob mask, +0x6c ticks before a key turns the page, +0x6d scroll ticks, +0x6e the
    // "whole page at once" speed, +0x70 lines per page.
    uint8_t msg_blink_mask = 8, msg_key_delay = 2, msg_scroll_ticks = 12, msg_instant = 0, msg_page_lines = 3;
    int zoom_min = 2048, zoom_max = 4096, zoom_default = 3072;
    uint8_t fog_r = 192, fog_g = 208, fog_b = 255;
    std::vector<uint8_t> raw;  // the whole file ([GameClass+0x44c90]: the chara records read it by offset)
    bool Parse(const std::vector<uint8_t> &bytes, std::string *error);
};

}  // namespace ffd::fs
