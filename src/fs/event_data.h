// event_data.h -- field event scripts (after the map info in every mpk map)
// and the per-chapter script message files (msg<N>.dat).
//
// Sources (libjniproxy.so v1.2.0):
//   FieldClass::LoadMap @ 0x3b1bd4: after LoadMapInfo, the event block starts
//     at map + 4 + info_len: u8 event_count (stored at +0x1928), then
//     FieldClass::LoadEventData @ 0x3bba78 reads each event as
//       0x3f header bytes (copied verbatim), s16 BE line count (+0x3f),
//       then that many lines, each u8 length + bytes (StringArray::set).
//   FieldClass::LoadCommonEvent @ 0x3af2c0: the chapter's common events are
//     map id GetBuffToWord(field_constant.dat, 0x8d) = 10000 in the same
//     pack set, same layout (GetBuffToLong(map, 0) = info length; count at
//     +4+len). Their ids start at 256.
//   Header fields (GetAppearEventDataOfPosition @ 0x3cfaa4,
//   InitEventData @ 0x3bbc84, CheckEventAppear @ 0x3d07e8):
//     +0  s16 id                 +2 x, +3 y, +4 w, +5 h (cells)
//     +6  option bits (bit 0 = hit: blocks movement, EventOptionToCharaFlags
//         maps (opt & 3) << 6 into the chara flags; 0x40 = hit)
//     +7  type (0 = a chara/NPC driven by the event, else a static area)
//     +8  boot condition (GetBootConditionName @ 0x3d0788):
//         0 call_only, 1 select, 2 active_hit, 3 passive_hit, 4 auto,
//         5 parallel, 6 range_in_trigger, 7 range_in_always, 8 range_in_select
//     +9  six appear-condition slots (s_AppearIndexMaxs = {4,4,8,2,2,5}),
//         each an enable byte + data: flag, flag, variable, item, member,
//         timer -> CheckEventAppear
//     +0x2b s16 chara image (fldchr<N>), +0x2d palette, +0x2e layer,
//     +0x2f mini-map marker type
//   GetBuffToWord @ 0x3e1cb4 is a signed big-endian s16.
//
//   msg<chapter>.dat (FieldClass::GetMessageData / GetMessageNameData):
//     u16 BE message_count, then per message 6 languages x {text, speaker},
//     each record u16 BE length, bytes, NUL (the system_message.dat record).
//
// This software may be modified and distributed under the terms of the MIT license.

#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "fs/message_table.h"
#include "fs/obb_archive.h"

namespace ffd::fs {

constexpr size_t kEventHeaderSize = 0x3f;
constexpr int kCommonEventMapId = 10000;  // field_constant.dat +0x8d
constexpr int kCommonEventIdBase = 256;

enum class BootCondition : uint8_t {
    CallOnly = 0,
    Select = 1,
    ActiveHit = 2,
    PassiveHit = 3,
    Auto = 4,
    Parallel = 5,
    RangeInTrigger = 6,
    RangeInAlways = 7,
    RangeInSelect = 8,
};
const char *BootConditionName(int boot);

inline int ReadS16Be(const uint8_t *p) { return static_cast<int16_t>((p[0] << 8) | p[1]); }
inline int ReadS32Be(const uint8_t *p) {
    return static_cast<int32_t>((static_cast<uint32_t>(p[0]) << 24) | (p[1] << 16) | (p[2] << 8) | p[3]);
}

struct EventData {
    std::array<uint8_t, kEventHeaderSize> hdr{};
    std::vector<std::vector<uint8_t>> lines;

    int id() const { return ReadS16Be(&hdr[0]); }
    int x() const { return hdr[2]; }
    int y() const { return hdr[3]; }
    int w() const { return hdr[4]; }
    int h() const { return hdr[5]; }
    int option() const { return hdr[6]; }
    bool hit() const { return (hdr[6] & 1) != 0; }
    int type() const { return hdr[7]; }
    bool is_chara() const { return hdr[7] == 0; }
    int boot() const { return hdr[8]; }
    int chara_image() const { return ReadS16Be(&hdr[0x2b]); }
    int chara_palette() const { return hdr[0x2d]; }
    int layer() const { return hdr[0x2e]; }
    // DrawMiniMapOfEvent @ 0x3cb21c: mini-map marker type (0 = none).
    int minimap_point() const { return hdr[0x2f]; }
    // InitEventDataOfChara @ 0x3bc1d0: a chara stands at (x + [0x39],
    // y + [0x3a]) and faces s_CharaDirTable[0x36] (0x797e0: up, down, left,
    // right, up, down, up, down).
    int chara_x() const { return hdr[2] + hdr[0x39]; }
    int chara_y() const { return hdr[3] + hdr[0x3a]; }
    int chara_dir() const {
        static constexpr int kDir[8] = {0, 1, 2, 3, 0, 1, 0, 1};
        return kDir[hdr[0x36] & 7];
    }
};

// The event block of one mpk map (bytes from MapPackIndex::ReadMap). Every
// byte of the map must be consumed: `error` is set on any mismatch.
bool ParseMapEvents(const std::vector<uint8_t> &map, std::vector<EventData> *out, std::string *error);

// msg<chapter>.dat.
class ScriptMessages {
public:
    bool Parse(const std::vector<uint8_t> &bytes, std::string *error);
    std::string_view Text(int id, Language lang) const { return Get(id, lang, 0); }
    std::string_view Speaker(int id, Language lang) const { return Get(id, lang, 1); }
    size_t size() const { return records_.size() / (kLanguages * 2); }

private:
    std::string_view Get(int id, Language lang, int which) const;
    std::vector<std::string> records_;
};

}  // namespace ffd::fs
