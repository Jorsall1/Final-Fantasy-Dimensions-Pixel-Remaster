// field_charinit.cpp -- FieldClass's chara record setup at map load (Milestone 75). Addresses per function below and
// in field_charinit.h.
// PARITY-FILE: VERIFIED emu_charact (tools/parity/emu_charact.py ops 71..73: unicorn op-sequence cases, 0 mismatches)
//
// This software may be modified and distributed under the terms of the MIT license.
#include "game/field_charinit.h"

namespace ffd::game::fieldchr {

namespace {

// 0x797e0: move dir -> 4-way dir.
constexpr int32_t kDir4[8] = {0, 1, 2, 3, 0, 1, 0, 1};

int32_t Shl5(int32_t a) { return static_cast<int32_t>(static_cast<uint32_t>(a) << 5); }
// x / 32 rounded toward zero (add #0x2f to x * 32 + 16 / csel lt / asr #5).
int32_t Div32(int32_t a) { return (a < 0 ? static_cast<int32_t>(static_cast<uint32_t>(a) + 31u) : a) >> 5; }

// The look update InitChara / InitPlayer / InitEventDataOfChara share: unless the chara never turns (flag 0x100),
// +0x60 = the new 4-way dir and +0x64 = the old one.
void Look(Chara &c, int32_t dir4) {
    if (c.at(kFlags) & 0x100) return;
    c.at(kAnimPrev) = c.at(kAnimDir);
    c.at(kAnimDir) = dir4;
}

}  // namespace

// PARITY: VERIFIED FieldClass::InitChara @ 0x3af570..0x3af6fc (emu_charact op 71)
// Each record k: its old slot's command list (FieldClass+0x7a68 + 0x80 * [+0x50]) and the record are zeroed, then
// ID / +4 / +0x4c / +0x70 = -1, slot +0x50 = k, the field_constant defaults, flags 0x443, pixel (16, 16), look 1.
// The player becomes record 0 ([+0x9a68]) with its anime control ([+0x9a70]).
void InitChara(State &s) {
    const uint8_t *fc = s.fconst;
    for (int32_t k = 0; k < kCharaMax; ++k) {
        Chara &c = s.c[static_cast<size_t>(k)];
        s.cmds[static_cast<size_t>(c.at(0x50))].fill(0);
        c.w.fill(0);
        c.at(0x4c) = -1;
        c.at(0x50) = k;
        c.at(0x70) = -1;
        c.at(0xb0) = 1;
        c.at(kId) = -1;
        c.at(0x04) = -1;
        c.at(0x30) = fc[0x35];
        c.at(0xa4) = fc[0x35];
        c.at(0xb8) = fc[0x35];
        c.at(0x40) = fc[0x41];
        c.at(0xa8) = fc[0x41];
        c.at(0x6c) = fc[0x59];
        c.at(0x2c) = fc[0x49];
        c.at(0x54) = 16;
        c.at(0x58) = 16;
        c.at(kFlags) = 0x443;
        c.at(kLayer) = 0;
        c.at(kCx) = 0;
        c.at(kCy) = 0;
        c.at(0x14) = 0;
        c.at(0x28) = fc[0x51];
        c.at(kPos) = CompressPosition(0, 0, 0, 0, 0);
        c.at(kLook) = 1;
        c.at(kDir) = 1;
        Look(c, 1);
    }
    s.player = 0;
    s.player_anim = s.c[0].at(0x50);
}

// PARITY: VERIFIED FieldClass::InitPlayer(int, int, int, int) @ 0x3b65c0..0x3b6704 (emu_charact op 72)
// The player record on (layer, x, y) facing `dir`: ID field_constant +0xb, speed +0x36 (also FieldClass+0xfc28),
// shown (0xc00); a record not yet in the control state enters it (an event state first drops its list) with
// command 0x90. FieldClass+0xfc20 = 0.
void InitPlayer(InitHost &h, State &s, int32_t layer, int32_t x, int32_t y, int32_t dir) {
    const int32_t k = s.player;
    Chara &c = s.c[static_cast<size_t>(k)];
    const uint8_t *fc = s.fconst;
    c.at(kId) = fc[0xb];
    c.at(0x30) = fc[0x36];
    c.at(0xa4) = fc[0x36];
    c.at(0xb8) = fc[0x36];
    s.ctl.fc28 = fc[0x36];
    const int32_t px = Shl5(x) | 16, py = Shl5(y) | 16;
    c.at(0x54) = px;
    c.at(0x58) = py;
    c.at(kFlags) |= 0xc00;
    c.at(kLayer) = layer;
    c.at(kCx) = Div32(px);
    c.at(kCy) = Div32(py);
    c.at(0x14) = 0;
    c.at(kPos) = CompressPosition(layer, c.at(kCx), c.at(kCy), 0, 0);
    c.at(kLook) = dir;
    const int32_t d4 = kDir4[dir];
    c.at(kDir) = d4;
    Look(c, d4);
    if (c.at(kState) != 3) {
        if (c.at(kState) == 4) {
            c.at(kCmdI) = 0;
            c.at(kCmdN) = 0;
            c.at(0x70) = -1;
        }
        c.at(kState) = 3;
        SetCharaCommand(h, s, k, 0x90, false);
    }
    s.ctl.fc20 = 0;
}

// PARITY: VERIFIED FieldClass::InitEventDataOfChara(char*) @ 0x3bc1d0..0x3bc3dc (emu_charact op 73)
// The first free record (ID -1) takes the event's chara: ID, its event index, the image, the cell (x + 0x39,
// y + 0x3a) at pixel (x * 32 + 16, y * 32 + 16) (9-bit cells), the look, the event's chara words and flags; it enters
// the hidden state (5) with command 0x91 unless it already is hidden.
int32_t InitEventDataOfChara(InitHost &h, State &s, const uint8_t *d) {
    int32_t k = 0;
    while (k < kCharaMax && s.c[static_cast<size_t>(k)].at(kId) != -1) ++k;
    if (k == kCharaMax) {
        h.SprintfId("InitEventDataOfChara() chara overflow. _id=%d", GetBuffToWord(d, 0));
        return -1;
    }
    Chara &c = s.c[static_cast<size_t>(k)];
    const int32_t id = GetBuffToWord(d, 0);
    c.at(kId) = id;
    c.at(0x4c) = h.EventIDToIndex(id);
    h.LoadCharaImage(k, GetBuffToWord(d, 0x2b), d[0x2d]);
    const int32_t x = d[2] + d[0x39], y = d[3] + d[0x3a];
    const int32_t dir = d[0x36];
    c.at(kLayer) = d[0x2e];
    c.at(kCx) = x;
    c.at(kCy) = y;
    c.at(0x14) = 0;
    c.at(0x54) = 0x10 | ((x & 0x1ff) << 5);
    c.at(0x58) = 0x10 | ((y & 0x1ff) << 5);
    c.at(kPos) = CompressPosition(d[0x2e], x, y, 0, 0);
    c.at(kLook) = dir;
    const int32_t d4 = kDir4[dir];
    c.at(kDir) = d4;
    Look(c, d4);
    c.at(0xac) = d[0x28];
    c.at(0xb0) = d[0x29];
    c.at(0xb4) = d[0x2a];
    c.at(0x1c) = d[0x29] - c.at(kAnimDir);
    c.at(0x30) = d[0x38];
    c.at(0x3c) = d[0x35];
    c.at(0x40) = d[0x3b];
    c.at(0x2c) = d[0x34];
    c.at(0x28) = d[0x33];
    c.at(0xb8) = d[0x38];
    c.at(0xa4) = d[0x38];
    c.at(0xa8) = d[0x3b];
    c.at(kW44) = 0;
    c.at(0x9c) = d[0x3c];
    int32_t f = d[0x37] | ((d[6] & 3) << 6);
    if (d[0x37] & 4) f |= 0xc00;
    c.at(kFlags) = f;
    if (c.at(kState) == 5) return k;
    if (c.at(kState) == 4) {
        c.at(0x70) = -1;
        c.at(kCmdN) = 0;
        c.at(kCmdI) = 0;
    }
    c.at(kState) = 5;
    SetCharaCommand(h, s, k, 0x91, false);
    return k;
}

}  // namespace ffd::game::fieldchr
