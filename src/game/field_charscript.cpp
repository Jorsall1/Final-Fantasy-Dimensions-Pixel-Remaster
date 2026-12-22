// field_charscript.cpp -- FieldClass's chara record writers and the MoveScript chara opcodes (Milestone 76); see
// field_charscript.h for the address list.
// PARITY-FILE: VERIFIED emu_charact (tools/parity/emu_charact.py ops 74..81: unicorn op-sequence cases, 0 mismatches;
// Milestone 78 adds QUIT_TITLE / GAME_CLEAR / EVENT_ANIME_CHANGE and ReadScriptVariableParamsOfShort)
//
// This software may be modified and distributed under the terms of the MIT license.
#include "game/field_charscript.h"

#include <algorithm>

namespace ffd::game::fieldchr {

bool g_script_canary = false;

namespace {

// 0x797e0: move dir -> 4-way dir (the index is the caller's dir word, unchecked; callers pass 0..7).
constexpr int32_t kDir4[8] = {0, 1, 2, 3, 0, 1, 0, 1};

int32_t Add(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) + static_cast<uint32_t>(b)); }
int32_t Shl(int32_t a, int n) { return static_cast<int32_t>(static_cast<uint32_t>(a) << n); }

// `bfi w, x, #5, #27` over 0x10, then the round-toward-zero `asr #5` (x * 32 + 16 >= 0 -> x; negative -> +0x1f).
int32_t PixelCentre(int32_t cell) { return Shl(cell, 5) | 0x10; }
int32_t PixelToCell(int32_t px) { return (px < 0 ? Add(px, 0x1f) : px) >> 5; }

// The common tail of both SetCharaPosition overloads.
void SetPositionWords(State &s, int32_t k, int32_t layer, int32_t x, int32_t y, int32_t dir, int32_t z, int32_t zw) {
    Chara &c = s.c[static_cast<size_t>(k)];
    const int32_t px = PixelCentre(x), py = PixelCentre(y);
    const int32_t cx = PixelToCell(px), cy = PixelToCell(py);
    c.at(0x54) = px;
    c.at(0x58) = py;
    c.at(kLayer) = layer;
    c.at(kCx) = cx;
    c.at(kCy) = cy;
    c.at(0x14) = zw;
    c.at(kPos) = CompressPosition(layer, cx, cy, z, 0);
    c.at(kLook) = dir;
    const int32_t d4 = kDir4[dir & 7];
    c.at(kDir) = d4;
    if (!(c.at(kFlags) & 0x100)) {  // ldrb +0x49; tbnz #0
        c.at(kAnimPrev) = c.at(kAnimDir);
        c.at(kAnimDir) = d4;
    }
}

// A script parameter byte, or the work variable it names when `var` is set.
int32_t Param(ScriptHost &h, const uint8_t *l, int32_t i, bool var) { return var ? h.WorkVariable(l[i]) : l[i]; }

void ClearParams(int32_t *p) { std::fill(p, p + 10, 0); }

// GetBuffToLong(char *, int) @ 0x38219c: big-endian u32.
int32_t BuffToLong(const uint8_t *b, int32_t off) {
    const uint8_t *p = b + off;
    return static_cast<int32_t>(static_cast<uint32_t>(p[0]) << 24 | static_cast<uint32_t>(p[1]) << 16 |
                                static_cast<uint32_t>(p[2]) << 8 | p[3]);
}

}  // namespace

// PARITY: VERIFIED FieldClass::SetCharaPosition(int*, int, int, int, int) @ 0x3b6508..0x3b65a8 (emu_charact): z = 0.
void SetCharaPosition(State &s, int32_t k, int32_t layer, int32_t x, int32_t y, int32_t dir) {
    SetPositionWords(s, k, layer, x, y, dir, 0, 0);
}

// PARITY: VERIFIED FieldClass::SetCharaPosition(int*, int, int, int, int, int) @ 0x3b6f38..0x3b6fdc (emu_charact):
// +0x14 = z * 32, +0x98 = CompressPosition(layer, cell x, cell y, z, 0).
void SetCharaPosition(State &s, int32_t k, int32_t layer, int32_t x, int32_t y, int32_t dir, int32_t z) {
    SetPositionWords(s, k, layer, x, y, dir, z, Shl(z, 5));
}

// PARITY: VERIFIED FieldClass::SetCharaLookDir(int*, int) @ 0x3b7004..0x3b7018 (emu_charact): not with flag 0x100.
void SetCharaLookDir(Chara &c, int32_t dir) {
    if (c.at(kFlags) & 0x100) return;
    c.at(kAnimPrev) = c.at(kAnimDir);
    c.at(kAnimDir) = dir;
}

// PARITY: VERIFIED FieldClass::SetCharaLookDir(int*, int, bool) @ 0x3b7018..0x3b7034 (emu_charact): `force` turns a
// flag-0x100 chara too.
void SetCharaLookDir(Chara &c, int32_t dir, bool force) {
    if ((c.at(kFlags) & 0x100) && !force) return;
    c.at(kAnimPrev) = c.at(kAnimDir);
    c.at(kAnimDir) = dir;
}

// PARITY: VERIFIED FieldClass::SetLookChara(int*) @ 0x3bb8d8..0x3bb8e8 (emu_charact): +0x9d78 = the chara's +0x50.
void SetLookChara(State &s, int32_t k) { s.look = s.c[static_cast<size_t>(k)].at(0x50); }

// PARITY: VERIFIED FieldClass::GetCharaCommands(int*) @ 0x3b1788..0x3b179c (emu_charact, through op 81)
int32_t *GetCharaCommands(State &s, int32_t k) {
    const int32_t slot = s.c[static_cast<size_t>(k)].at(0x50);
    return s.cmds[0].data() + static_cast<ptrdiff_t>(slot) * 32;
}

// PARITY: VERIFIED FieldClass::InitCharaCommands(int*) @ 0x3bae5c..0x3bae84 (emu_charact): 32 zero words.
void InitCharaCommands(State &s, int32_t k) { std::fill(GetCharaCommands(s, k), GetCharaCommands(s, k) + 32, 0); }

// PARITY: VERIFIED FieldClass::IsEventActorActionActive(int) @ 0x3c1ff4..0x3c2044 (emu_charact): a used chara (flag
// 0x800) owned by event `id` (+0x70) in the event state (+0x74 == 4).
bool IsEventActorActionActive(const State &s, int32_t id) {
    bool r = false;
    for (const Chara &c : s.c)
        if ((c.at(kFlags) & 0x800) && c.at(0x70) == id) r = r || c.at(kState) == 4;
    return r;
}

// PARITY: VERIFIED FieldClass::ReadScriptVariableParamsOfShort @ 0x3d5944..0x3d59d4 (emu_charact op 81, GAME_CLEAR)
void ReadScriptVariableParamsOfShort(ScriptHost &h, const uint8_t *l, int32_t start, int32_t count, int32_t *out) {
    if (count < 1) return;
    const uint32_t bits = l[start];
    for (int32_t i = 0; i < count; ++i) {
        const int32_t v = GetBuffToWord(l, Add(start, Add(1, 2 * i)));
        out[i] = ((bits >> (i & 31)) & 1) ? h.WorkVariable(v) : v;
    }
}

// PARITY: VERIFIED MoveScript EVENT_ANIME_CHANGE @ 0x3d3f70..0x3d404c, 0x3d55ac..0x3d5728 (emu_charact op 81): the
// chara's anime data block (+0xac), image / palette and anime type from the script (mode 0), member `source`'s look
// (mode 1: GameClass + source * 0x4c4 + 0x1a236.., unchecked; mode 2: GetPartyMemberData(source)) or chara `source`'s
// (mode 3); any other mode gives zeros. A clear take-mask bit (0 block, 1 image, 2 palette, 3 type) keeps the chara's
// own. Then LoadCharaImage, command 0x90, +0xac / +0x1c / +0xa0 / +0x60 / +0x64, SetCharaAnimeControl and
// UpdateCharaAnimeChanged.
static void EventAnimeChange(ScriptHost &h, State &s, const uint8_t *l, int32_t *params) {
    const int32_t mode = l[1], mask = l[2], vf = l[3];
    ClearParams(params);
    for (int32_t i = 0; i < 5; ++i) params[i] = Param(h, l, 4 + i, (vf >> i) & 1);
    const int32_t k = GetCharaOfEventID(s, params[0]);
    if (k < 0) return;  // the original reads through NULL (generator: the ID is loaded)
    Chara &c = s.c[static_cast<size_t>(k)];
    int32_t set = 0, image = 0, palette = 0, type = 0;
    switch (mode) {
        case 0:
            set = params[1];
            image = params[2];
            palette = params[3];
            type = params[4];
            break;
        case 1:
        case 2: {
            const MemberLook m = mode == 1 ? h.MemberLookAt(params[1]) : h.PartyMemberLook(params[1]);
            set = m.set;
            image = m.image;
            palette = m.palette;
            type = c.at(0x1c);
            break;
        }
        case 3: {
            const int32_t k2 = GetCharaOfEventID(s, params[1]);
            if (k2 < 0) return;  // the original reads through NULL (generator: the ID is loaded)
            const Chara &src = s.c[static_cast<size_t>(k2)];
            const ImageInfo &in = CharaImageInfo(s, src.at(0x04));
            image = in.image;
            palette = in.palette;
            set = src.at(0xac);
            type = src.at(0x1c);
            break;
        }
        default: break;
    }
    const ImageInfo &own = CharaImageInfo(s, c.at(0x04));
    if (!(mask & 1)) set = c.at(0xac);
    if (!(mask & 2)) image = own.image;
    if (!(mask & 4)) palette = own.palette;
    if (!(mask & 8)) type = c.at(0x1c);
    LoadCharaImage(h, s, k, image, palette);
    SetCharaCommand(h, s, k, 0x90, false);
    c.at(0xac) = set;
    c.at(0x1c) = type;
    c.at(0xa0) = CharaAnimeTypeToTop(type);
    const int32_t dir = CharaAnimeTypeToDir(type);
    c.at(kAnimDir) = dir;
    c.at(kAnimPrev) = dir;
    SetCharaAnimeControl(h, s, k);
    UpdateCharaAnimeChanged(h, s, k);
}

// PARITY: VERIFIED FieldClass::MoveScript @ 0x3d292c chara opcode handlers (emu_charact op 81; ranges in the header)
// PARITY: VERIFIED FieldClass::IsMapFlags(int) @ 0x3b63d8..0x3b63ec (emu_mapchg)
bool IsMapFlags(const State &s, int32_t mask) { return (s.dc28 & mask) != 0; }

// PARITY: VERIFIED FieldClass::IsLayerEnable(int) @ 0x3b63ec..0x3b6428 (emu_mapchg): the layer record's +0 byte
bool IsLayerEnable(const State &s, int32_t layer) {
    if (layer < 0 || s.map.layer_count <= layer) return false;
    return s.map.layers[layer].has_chips != 0;
}

// PARITY: VERIFIED FieldClass::IsLayerAttributeEnable(int) @ 0x3b6428..0x3b6464 (emu_mapchg): the +2 byte
bool IsLayerAttributeEnable(const State &s, int32_t layer) {
    if (layer < 0 || s.map.layer_count <= layer) return false;
    return s.map.layers[layer].has_attr != 0;
}

// PARITY: VERIFIED FieldClass::IsEventStartEnabled @ 0x3d2260..0x3d2274 (emu_mapchg)
bool IsEventStartEnabled(const State &s) { return s.dc35 == 0; }

bool g_mapchg_canary = false;

// PARITY: VERIFIED MoveScript MAP_WRITE (0x2f) @ 0x3d3914..0x3d3a48 (emu_mapchg): [1] width, [2] height, then
// ReadScriptVariableParamsOfShort(4, 4) -> layer, x, y, value. Rows outer, columns inner; layers 0..2 store the u16
// chip (when IsLayerEnable), layers > 2 store the byte into layer % 3's attribute array (when
// IsLayerAttributeEnable). The original has no map bounds check (a cell outside the map writes outside the array);
// the port skips such a cell instead (the shipped scripts never write outside their map).
static void MapWrite(ScriptHost &h, State &s, const uint8_t *l, int32_t *params) {
    const int32_t w = l[1], ht = l[2];
    ClearParams(params);
    ReadScriptVariableParamsOfShort(h, l, 4, 4, params);
    for (int32_t dy = 0; dy < ht; ++dy)
        for (int32_t dx = 0; dx < w; ++dx) {
            const int32_t layer = params[0];
            const int64_t idx = static_cast<int64_t>(s.map.width) * (dy + params[2] + (g_mapchg_canary ? 1 : 0)) +
                                params[1] + dx;
            const int64_t cells = static_cast<int64_t>(s.map.width) * s.map.height;
            if (layer > 2) {
                const int32_t li = static_cast<int32_t>(static_cast<uint32_t>(layer) % 3u);
                if (!IsLayerAttributeEnable(s, li)) continue;
                Layer &L = s.map.layers[li];
                if (L.attr && idx >= 0 && idx < cells) L.attr[idx] = static_cast<uint8_t>(params[3]);
            } else {
                if (!IsLayerEnable(s, layer)) continue;
                Layer &L = s.map.layers[layer];
                if (L.chips && idx >= 0 && idx < cells) L.chips[idx] = static_cast<uint16_t>(params[3]);
            }
        }
}

// PARITY: VERIFIED MoveScript MAP_FLAGS_CHANGE (0x64) @ 0x3d40e4..0x3d429c (emu_mapchg): word [1] mask, word [3]
// values; for each mask bit i (0..9) the flag kMapFlagBit[i] (table 0x319524) is set when the value has it, else
// cleared; then the flag's side effect: 0x4 +0xdc2c, 0x10 / 0x20 layer 0's rates (+0x08 / +0x0c), 0x40 layer 1's,
// 0x80 / 0x100 / 0x200 / 0x800 / 0x1000 / 0x2000 the bytes +0xdc32 / +0xdc30 / +0xdc33 / +0xdc31 / +0xdc34 / +0xdc35.
// The rate stores of a map with fewer layers write past the layer table in the original; the port skips them.
static void MapFlagsChange(State &s, const uint8_t *l) {
    static constexpr int32_t kMapFlagBit[10] = {0x4, 0x10, 0x40, 0x20, 0x800, 0x100, 0x200, 0x80, 0x1000, 0x2000};
    const int32_t mask = GetBuffToWord(l, 1), value = GetBuffToWord(l, 3);
    auto rate = [&](int32_t layer, int32_t v) {
        if (layer < s.map.layer_count && s.map.layers) {
            s.map.layers[layer].rate_x = v;
            s.map.layers[layer].rate_y = v;
        }
    };
    for (int32_t i = 0; i < 10; ++i) {
        if (!((static_cast<uint32_t>(mask) >> i) & 1)) continue;
        const int32_t bit = kMapFlagBit[i];
        s.dc28 = (bit & value) ? (s.dc28 | bit) : (s.dc28 & ~bit);
        switch (bit) {
            case 0x4:
                s.dc2c = 0;
                if (IsMapFlags(s, 4)) s.dc2c = 1;
                break;
            case 0x10: rate(0, (s.dc28 >> 4) & 1 ? 16 : 0); break;
            case 0x20: rate(0, (s.dc28 >> 5) & 1 ? 8 : 16); break;
            case 0x40: rate(1, (s.dc28 >> 6) & 1 ? 16 : 0); break;
            case 0x80: s.dc32 = IsMapFlags(s, 0x80); break;
            case 0x100: s.dc30 = IsMapFlags(s, 0x100); break;
            case 0x200: s.dc33 = IsMapFlags(s, 0x200); break;
            case 0x800: s.dc31 = IsMapFlags(s, 0x800); break;
            case 0x1000: s.dc34 = IsMapFlags(s, 0x1000); break;
            case 0x2000: s.dc35 = IsMapFlags(s, 0x2000); break;
            default: break;
        }
    }
}

bool MoveScriptChara(ScriptHost &h, State &s, const uint8_t *l, int32_t event_id, int32_t *params,
                     int32_t *result) {
    switch (l[0]) {
        case kOpQuitTitle:  // 0x3d3edc: d0 = {1, 0x100000} at +0x38, 1 at +0x40
            result[3] = 1;
            result[4] = 0x100000;
            result[5] = 1;
            return true;
        case kOpGameClear:  // 0x3d3ef4
            ClearParams(params);
            ReadScriptVariableParamsOfShort(h, l, 1, 5, params);
            s.dc10 = params[0];
            SetCharaPosition(s, s.player, params[1], params[2], params[3], params[4]);
            result[0] = 1;   // q0 0x6fb90 = {1, 20, 0, 1} at +0x2c
            result[1] = 20;
            result[2] = 0;
            result[3] = 1;
            result[4] = 0x30006;  // d1 0x6f780 = {0x30006, 1} at +0x3c
            result[5] = 1;
            return true;
        case kOpEventAnime:  // 0x3d3f70
            EventAnimeChange(h, s, l, params);
            return true;
        case kOpMapWrite:  // 0x3d3914 (Milestone 98)
            MapWrite(h, s, l, params);
            return true;
        case kOpMapFlags:  // 0x3d40e4 (Milestone 98)
            MapFlagsChange(s, l);
            return true;
        case kOpLookChara: {  // 0x3d3370
            ClearParams(params);
            params[0] = Param(h, l, 2, (l[1] & 1) != 0);
            const int32_t k = GetCharaOfEventID(s, params[0]);
            if (k >= 0) SetLookChara(s, k);
            return true;
        }
        case kOpCharaSpeed: {  // 0x3d33d8
            const int32_t id = l[1];
            int32_t level = l[2];
            const int32_t k = GetCharaOfEventID(s, id);
            if (k < 0) {
                h.SprintfId("MoveScript() error chara_speed. event-_id=%d", id);
                return true;
            }
            Chara &c = s.c[static_cast<size_t>(k)];
            const int32_t player_id = s.fconst[0xb];
            if (level == 0xff) {  // 0x3d553c: the default speed
                c.at(0x30) = -1;
                if (id != player_id) return true;
                s.g169cc = s.fconst[0x11e];
                level = c.at(0x30);
            } else {
                if (!(level & 0x80)) level = std::min(std::max(level, static_cast<int32_t>(s.fconst[0x32])),
                                                      static_cast<int32_t>(s.fconst[0x34]) - 1);
                c.at(0x30) = level;
                if (id != player_id) return true;
            }
            s.g169cc = CalcCharaAnimeSpeed(s, level);  // 0x3d5580
            return true;
        }
        case kOpCharaPosition: {  // 0x3d3474
            const int32_t mask = l[1], vf = l[2];
            ClearParams(params);
            for (int32_t i = 0; i < 6; ++i) params[i] = Param(h, l, 3 + i, (vf >> i) & 1);
            // GetCharaOfEventID is not checked here: the original reads through NULL for an unknown ID (the
            // generator only passes loaded IDs; the port stops).
            const int32_t k = GetCharaOfEventID(s, params[0]);
            if (k < 0) return true;
            const Chara &c = s.c[static_cast<size_t>(k)];
            const int32_t z = c.at(0x14);
            if (!(mask & 1)) params[1] = c.at(kLayer);
            if (!(mask & 2)) params[2] = c.at(kCx);
            if (!(mask & 4)) params[3] = c.at(kCy);
            if (!(mask & 8)) params[4] = c.at(kLook);
            if (!(mask & 0x10)) params[5] = PixelToCell(z);
            params[2] = std::min(std::max(params[2], 0), s.map.width - 1);
            if (!g_script_canary) params[3] = std::min(std::max(params[3], 0), s.map.height - 1);
            SetCharaPosition(s, k, params[1], params[2], params[3], params[4], params[5]);
            return true;
        }
        case kOpCharaVisible:  // 0x3d35e8
        case kOpCharaHit: {    // 0x3d3618
            const int32_t id = l[1];
            const int32_t k = GetCharaOfEventID(s, id);
            if (k < 0) {
                h.SprintfId(l[0] == kOpCharaVisible ? "MoveScript() error chara_visible. event-_id=%d"
                                                    : "MoveScript() error chara_hit. event-_id=%d",
                            id);
                return true;
            }
            SetCharaFlags(s.c[static_cast<size_t>(k)], l[0] == kOpCharaVisible ? 0x400 : 0x40, l[2] != 0);
            return true;
        }
        case kOpCharaOffsetX:  // 0x3d2af4
        case kOpCharaOffsetY: {
            const int32_t id = l[1];
            const int32_t v = GetBuffToWord(l, 2);
            const int32_t k = GetCharaOfEventID(s, id);
            if (k < 0) {
                h.SprintfId("MoveScript() error chara_offset. event-_id=%d", id);
                return true;
            }
            s.c[static_cast<size_t>(k)].at(l[0] == kOpCharaOffsetX ? 0x34 : 0x38) = v;
            return true;
        }
        case kOpCharaAction: {  // 0x3d4308
            const int32_t fl = l[3];
            const int32_t id = Param(h, l, 1, (fl & 4) != 0);
            const int32_t freq = l[2], n = l[4];
            const int32_t k = GetCharaOfEventID(s, id);
            if (k < 0) return true;
            InitCharaCommands(s, k);
            for (int32_t i = 0; i < n; ++i) GetCharaCommands(s, k)[i] = l[5 + i];
            SetCharaEventActionStart(h, s, k, event_id, freq, (fl & 3) << 12, n);
            return true;
        }
        case kOpCharaParam: {  // 0x3d48c8
            ClearParams(params);
            params[0] = Param(h, l, 2, (l[1] & 1) != 0);
            const uint32_t v = static_cast<uint32_t>(BuffToLong(l, 3));
            const int32_t k = GetCharaOfEventID(s, params[0]);
            if (k < 0) {
                h.SprintfId("MoveScript() null pointer chara_param_change. eventID=%d", params[0]);
                return true;
            }
            Chara &c = s.c[static_cast<size_t>(k)];
            const uint32_t on = v >> 8, val = v >> 19;
            for (int32_t i = 0; i < 11; ++i) {
                const uint32_t bit = 1u << i;
                if (bit & on) SetCharaFlags(c, static_cast<int32_t>(bit), (bit & val) != 0);
            }
            int32_t pos = 7;
            if (v & 1) c.at(0x3c) = l[pos++];
            if (v & 2) c.at(0x30) = l[pos++];
            if (v & 4) c.at(0x40) = l[pos++];
            if (v & 8) SetCharaLookDir(c, l[pos++], ((v >> 16) & 1) != 0);
            if (v & 0x10) c.at(0x2c) = l[pos++];
            if (v & 0x20) c.at(0x28) = l[pos++];
            if (v & 0x40) c.at(0x9c) = l[pos++];
            if (v & 0x80) c.at(0x6c) = l[pos];
            return true;
        }
        default: return false;
    }
}

}  // namespace ffd::game::fieldchr
