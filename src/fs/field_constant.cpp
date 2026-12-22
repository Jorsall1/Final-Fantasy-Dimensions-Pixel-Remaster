// field_constant.cpp -- see field_constant.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: GLUE field_constant.dat (every function has its own tag)

#include "fs/field_constant.h"

namespace ffd::fs {

namespace {
constexpr size_t kMinSize = 0xce;  // through the mini-map marker colours

// PARITY: GLUE-ADAPTER GetBuffToWord @ 0x3e1cb4 byte reader
int Word(const std::vector<uint8_t> &b, size_t o) {  // GetBuffToWord @ 0x3e1cb4
    return static_cast<int16_t>((b[o] << 8) | b[o + 1]);
}
}  // namespace

// PARITY: GLUE-ADAPTER field_constant.dat's bytes by name, at the offsets the VERIFIED readers use (SetMessage, InitObliqueInfo,
// InitMapZoomInfo, InitFog, Set3DFog)
bool FieldConstant::Parse(const std::vector<uint8_t> &b, std::string *error) {
    if (b.size() < kMinSize) {
        if (error) *error = "field_constant.dat: " + std::to_string(b.size()) + " bytes, need " + std::to_string(kMinSize);
        return false;
    }
    raw = b;
    msg_blink_mask = b[0x6b];
    msg_key_delay = b[0x6c];
    msg_scroll_ticks = b[0x6d];
    msg_instant = b[0x6e];
    msg_page_lines = b[0x70];
    oblique_min = b[0x9a];
    oblique_max = b[0x9b];
    oblique_default = b[0x9c];
    fog_angle = b[0x9e];
    zoom_min = Word(b, 0x9f);
    zoom_max = Word(b, 0xa1);
    zoom_default = Word(b, 0xa3);
    fog_r = b[0xa5];
    fog_g = b[0xa6];
    fog_b = b[0xa7];
    if (oblique_min > oblique_max || zoom_min <= 0 || zoom_min > zoom_max || fog_angle <= 0) {
        if (error) *error = "field_constant.dat: inconsistent camera limits";
        return false;
    }
    return true;
}

}  // namespace ffd::fs
