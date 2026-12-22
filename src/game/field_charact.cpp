// field_charact.cpp -- FieldClass's chara command / action core (Milestone 73). Addresses per function below and in
// field_charact.h.
// PARITY-FILE: VERIFIED emu_charact (tools/parity/emu_charact.py: unicorn op-sequence cases, 0 mismatches)
//
// This software may be modified and distributed under the terms of the MIT license.
#include "game/field_charact.h"

#include <algorithm>
#include <climits>
#include <cstring>

namespace ffd::game::fieldchr {

bool g_act_canary = false;
bool g_act_canary2 = false;

namespace {

struct CmdEntry {
    int32_t cmd;
    uint32_t word;
};
// s_CharaCommandTable @ 0x318d40 (0x44 entries).
constexpr CmdEntry kCmds[0x44] = {
    {0x0, 0xe4555002},  {0x1, 0xe4555012},  {0x2, 0xe4555022},  {0x3, 0xe4555032},  {0x4, 0xe4555042},
    {0x5, 0xe4555052},  {0x6, 0xe4555062},  {0x7, 0xe4555072},  {0x8, 0xe4555102},  {0x9, 0xe4555112},
    {0xa, 0xe4555122},  {0xb, 0xe4555123},  {0xc, 0xe4555127},  {0xd, 0xe4555128},  {0x10, 0xe4555001},
    {0x11, 0xe4555011}, {0x12, 0xe4555021}, {0x13, 0xe4555031}, {0x14, 0xe4555081}, {0x15, 0xe4555091},
    {0x16, 0xe4555081}, {0x17, 0xe4555091}, {0x18, 0xe4555081}, {0x19, 0xe4555091}, {0x1a, 0xe45550e1},
    {0x1b, 0xe45550f1}, {0x1c, 0xe4555101}, {0x1d, 0xe4555111}, {0x20, 0xe4505120}, {0x21, 0xe4515120},
    {0x22, 0xe4525120}, {0x23, 0xe4535120}, {0x24, 0xe4545120}, {0x25, 0xe4055120}, {0x26, 0xe4155120},
    {0x27, 0xe4255120}, {0x28, 0xe4355120}, {0x29, 0xe4455120}, {0x2a, 0xe0555120}, {0x2b, 0xe1555120},
    {0x2c, 0xe2555120}, {0x2d, 0xe3555120}, {0x30, 0xe4555124}, {0x31, 0xe4555120}, {0x32, 0xe4555124},
    {0x33, 0xe4555120}, {0x40, 0xe4550005}, {0x41, 0xe4551005}, {0x42, 0xe4552005}, {0x43, 0xe4553005},
    {0x44, 0xe4554005}, {0x45, 0xe4555126}, {0x80, 0x04555120}, {0x81, 0x14555120}, {0x82, 0x24555120},
    {0x83, 0x34555120}, {0x84, 0x44555120}, {0x85, 0x54555120}, {0x86, 0x64555120}, {0x87, 0x74555120},
    {0x88, 0x84555120}, {0x89, 0x94555120}, {0x8a, 0xa4555120}, {0x8b, 0xb4555120}, {0x8c, 0xc4555120},
    {0x8d, 0xd4555120}, {0x90, 0xe4555121}, {0x91, 0xe4555129},
};
// 0x318f60: the command flags (index 7 reads the next table's first word; no entry that applies flags uses it).
constexpr uint32_t kCmdFlags[8] = {0x100, 0x40, 0x2, 0x200, 0x400, 0x8, 0x10, 0xffffffffu};
// 0x318f7c: the turn counts of commands 0x14..0x19.
constexpr int32_t kTurnCounts[6] = {-1, 1, -2, 2, -4, 4};
// 0x318d18: action -> anime type.
constexpr int32_t kActionAnime[10] = {0, 1, 2, 1, 1, 4, 3, 2, 2, 5};
// 0x797e0: move dir -> 4-way dir.
constexpr int32_t kDir4[8] = {0, 1, 2, 3, 0, 1, 0, 1};
// 0x798c0: 4-way dir -> its two turn neighbours.
constexpr int32_t kTurn[8] = {2, 3, 3, 2, 1, 0, 0, 1};
// s_MoveDirToMoves @ 0x318900: dx[8] then dy[8].
constexpr int32_t kMoves[16] = {0, 0, -1, 1, -1, -1, 1, 1, -1, 1, 0, 0, -1, 1, -1, 1};
// s_AttributeEffectToFlags @ 0x318954.
constexpr int32_t kEffectFlags[19] = {0, 1, 2, 8, 4, 64, 128, 16, 32, 1280, 256, 512, 0, 0, 1024, 0, 2048, 4096, 8192};

int32_t Add(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) + static_cast<uint32_t>(b)); }
int32_t Sub(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) - static_cast<uint32_t>(b)); }
int32_t Mul(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) * static_cast<uint32_t>(b)); }
int32_t Shl(int32_t a, int n) { return static_cast<int32_t>(static_cast<uint32_t>(a) << n); }
int32_t Abs(int32_t a) { return a < 0 ? Sub(0, a) : a; }
// AArch64 sdiv: x / 0 = 0, INT_MIN / -1 = INT_MIN.
int32_t Div(int32_t a, int32_t b) {
    if (b == 0) return 0;
    if (a == INT_MIN && b == -1) return INT_MIN;
    return a / b;
}
int32_t Mod(int32_t a, int32_t b) { return Sub(a, Mul(Div(a, b), b)); }
int32_t Min(int32_t a, int32_t b) { return a < b ? a : b; }  // MATH_MIN @ 0x380664
int32_t Max(int32_t a, int32_t b) { return a > b ? a : b; }  // MATH_MAX @ 0x380670
// x / 32 rounded toward zero (add #0x1f / csel lt / asr #5).
int32_t Div32(int32_t a) { return (a < 0 ? Add(a, 31) : a) >> 5; }
// x rounded toward zero to a multiple of 32, | 16 (a cell's centre).
int32_t Centre(int32_t a) { return ((a < 0 ? Add(a, 31) : a) & ~31) | 16; }
int32_t Trunc32(int32_t a) { return (a < 0 ? Add(a, 31) : a) & ~31; }

int32_t Find(int32_t cmd) {
    for (int32_t i = 0; i < 0x44; ++i)
        if (kCmds[i].cmd == cmd) return i;
    return -1;
}
uint32_t Word(int32_t i) { return kCmds[i].word; }

Chara &C(State &s, int32_t k) { return s.c[static_cast<size_t>(k)]; }
const Chara &C(const State &s, int32_t k) { return s.c[static_cast<size_t>(k)]; }
int32_t &W(State &s, int32_t k, int32_t off) { return C(s, k).at(off); }
int32_t W(const State &s, int32_t k, int32_t off) { return C(s, k).at(off); }
int32_t FC(const State &s, int32_t off) { return s.fconst[off]; }
AnimCtrl &Anim(State &s, int32_t k) { return s.anim[static_cast<size_t>(W(s, k, 0x50))]; }
int32_t Cmd(const State &s, int32_t k, int32_t i) {
    return s.cmds[static_cast<size_t>(W(s, k, 0x50))][static_cast<size_t>(i)];
}
const Layer *LoopLayer(const Map &m, int32_t layer) {
    if (layer < 0 || m.layer_count <= layer) return nullptr;
    return &m.layers[static_cast<size_t>(layer)];
}
int32_t FlagsOf(int32_t k_flags_byte49, int bit) { return (k_flags_byte49 >> bit) & 1; }

// The state change prologue SetCharaState / SetCharaAppear / SetCharaHide inline (EndCharaStateEvent).
void LeaveEvent(State &s, int32_t k) {
    if (W(s, k, kState) == 4) EndCharaStateEvent(s, k);
}

// SetCharaCommand(c, PatternToWaitCommandOfAuto(c[0x3c]), false); c[0x44] = Rand(c[0x68]).
void AutoWait(ActHost &h, State &s, int32_t k) {
    SetCharaCommand(h, s, k, W(s, k, 0x3c) == 1 ? 0x45 : 0xb, false);
    W(s, k, kW44) = h.Rand(W(s, k, kW68));
}

// The pixel step MoveCharaActionOfWalk / OfJump share: x (y) moves by `to - from` from `pos`, wrapping on a
// looping layer, else clamped to [16, size * 32 - 16].
int32_t StepAxis(const Map &m, int32_t layer, bool loop, int32_t base, int32_t to, int32_t size) {
    (void)layer;
    if (loop) {
        const int32_t sz = Shl(size, 5);
        return Mod(Add(Add(base, to), sz), sz);
    }
    (void)m;
    return Min(Max(Add(base, to), 16), Sub(Shl(size, 5), 16));
}

}  // namespace

// PARITY: VERIFIED FieldClass::CompressPosition(int, int, int) @ 0x3cc72c..0x3cc738 (emu_charact)
int32_t CompressPosition(int32_t layer, int32_t x, int32_t y) {
    return static_cast<int32_t>(static_cast<uint32_t>(x) | static_cast<uint32_t>(layer) << 20 |
                                static_cast<uint32_t>(y) << 8);
}
// PARITY: VERIFIED FieldClass::CompressPosition(int, int, int, int, int) @ 0x3cc738..0x3cc74c (emu_charact)
int32_t CompressPosition(int32_t layer, int32_t x, int32_t y, int32_t z, int32_t turn) {
    return static_cast<int32_t>(static_cast<uint32_t>(CompressPosition(layer, x, y)) | static_cast<uint32_t>(z) << 16 |
                                static_cast<uint32_t>(turn) << 24);
}
// PARITY: VERIFIED FieldClass::CompressPosition(int, int, int, int) @ 0x3cc74c..0x3cc75c (emu_charact)
int32_t CompressPosition(int32_t layer, int32_t x, int32_t y, int32_t turn) {
    return static_cast<int32_t>(static_cast<uint32_t>(CompressPosition(layer, x, y)) |
                                static_cast<uint32_t>(turn) << 24);
}

// PARITY: VERIFIED GameClass::GetParabolaY @ 0x3ead34..0x3ead5c (emu_charact)
int32_t GetParabolaY(int32_t h, int32_t t, int32_t len) {
    if (len == 0) return -1;
    const int32_t ht = Mul(h, t);
    const int32_t a = Div(Sub(0, Shl(Mul(ht, t), 2)), len);
    return Div(Add(a, Shl(ht, 2)), len);
}

// PARITY: VERIFIED FieldClass::GetCommandFlags @ 0x3ba4dc..0x3ba514 (emu_charact)
int32_t GetCommandFlags(int32_t cmd) {
    const int32_t i = Find(cmd);
    return i < 0 ? 0 : static_cast<int32_t>(Word(i));
}

// PARITY: VERIFIED FieldClass::CommandToAction(int, int) @ 0x3ba514..0x3ba550 (emu_charact; the command is the
// second argument, the first is unused)
int32_t CommandToAction(int32_t cmd) {
    const int32_t i = Find(cmd);
    return i < 0 ? 0 : static_cast<int32_t>(Word(i) & 0xf);
}

// PARITY: VERIFIED FieldClass::IsCharaCommandSync @ 0x3b97a8..0x3b97e8 (emu_charact)
bool IsCharaCommandSync(int32_t cmd) { return CommandToAction(cmd) != 0; }

// PARITY: VERIFIED FieldClass::CommandToPose(int, int) @ 0x3ba818..0x3ba860 (emu_charact; the command is the second
// argument): only entries
// 0x2e..0x32 (commands 0x40..0x44) carry a pose.
int32_t CommandToPose(int32_t cmd) {
    const int32_t i = Find(cmd);
    if (i < 0x2e || i >= 0x33) return 0;
    return static_cast<int32_t>((Word(i) >> 12) & 0xf);
}

// PARITY: VERIFIED FieldClass::CommandToFrequency(int, int, int) @ 0x3ba860..0x3ba95c (emu_charact)
int32_t CommandToFrequency(const State &s, int32_t freq, int32_t def, int32_t cmd) {
    const int32_t i = Find(cmd);
    const int32_t kind = i < 0 ? 0 : static_cast<int32_t>((Word(i) >> 16) & 0xf);
    switch (kind) {
        case 0: return Min(Add(freq, 1), FC(s, 0x40) - 1);
        case 1: return Max(Sub(freq, 1), FC(s, 0x3f));
        case 2: return FC(s, 0x40) - 1;
        case 3: return FC(s, 0x3f);
        case 4: return def;
        default: return freq;
    }
}

// PARITY: VERIFIED FieldClass::CommandToAlpha(int, int) @ 0x3ba970..0x3baa5c (emu_charact)
int32_t CommandToAlpha(const State &s, int32_t alpha, int32_t cmd) {
    const int32_t i = Find(cmd);
    const int32_t kind = i < 0 ? 0 : static_cast<int32_t>((Word(i) >> 24) & 0xf);
    switch (kind) {
        case 0: return Min(Add(alpha, 1), FC(s, 0x58));
        case 1: return Max(Sub(alpha, 1), FC(s, 0x57));
        case 2: return FC(s, 0x58);
        case 3: return FC(s, 0x57);
        default: return alpha;
    }
}

// PARITY: VERIFIED FieldClass::CommandToFlags(int, int) @ 0x3baa5c..0x3baacc (emu_charact): an unknown command
// sets flag 0x100; entries 0x34..0x41 (commands 0x80..0x8d) set (bit 28 clear) or clear one flag; the rest keep.
int32_t CommandToFlags(int32_t flags, int32_t cmd) {
    const int32_t i = Find(cmd);
    if (i < 0) return static_cast<int32_t>(static_cast<uint32_t>(flags) | kCmdFlags[0]);
    if (i < 0x34 || i >= 0x42) return flags;
    const uint32_t w = Word(i), f = kCmdFlags[w >> 29];
    return static_cast<int32_t>((w >> 28) & 1 ? static_cast<uint32_t>(flags) & ~f : static_cast<uint32_t>(flags) | f);
}

// PARITY: VERIFIED FieldClass::CommandToSpeed(int, int, int) @ 0x3b9c34..0x3b9d30 (emu_charact)
int32_t CommandToSpeed(const State &s, int32_t speed, int32_t def, int32_t cmd) {
    const int32_t i = Find(cmd);
    const int32_t kind = i < 0 ? 0 : static_cast<int32_t>((Word(i) >> 20) & 0xf);
    switch (kind) {
        case 0: return Min(Add(speed, 1), FC(s, 0x33) - 1);
        case 1: return Max(Sub(speed, 1), FC(s, 0x32));
        case 2: return FC(s, 0x33) - 1;
        case 3: return FC(s, 0x32);
        case 4: return def;
        default: return speed;
    }
}

// PARITY: VERIFIED FieldClass::GetDirOfRelative @ 0x3ba75c..0x3ba7b4 (emu_charact): the 4-way dir from (x0, y0)
// toward (x1, y1); vertical when |dx| <= |dy|.
int32_t GetDirOfRelative(int32_t x0, int32_t y0, int32_t x1, int32_t y1) {
    const int32_t dx = Sub(x1, x0), dy = Sub(y1, y0);
    if (dx == 0) return dy >= 0 ? 1 : 0;
    const int32_t h = dx >= 0 ? 3 : 2;
    if (dy == 0) return h;
    return Abs(dx) <= Abs(dy) ? (dy >= 0 ? 1 : 0) : h;
}

// PARITY: VERIFIED FieldClass::GetDirOfRandom @ 0x3ba7b4..0x3ba818 (emu_charact)
int32_t GetDirOfRandom(ActHost &h, int32_t dir) {
    const int32_t r = h.Rand(3);
    if (r == 0) return 0;
    const int32_t d = Sub(r, dir != 0 ? 1 : 0);
    if (d == 0) return 1;
    return d == (dir != 1 ? 1 : 0) ? 2 : 0;
}

// PARITY: VERIFIED FieldClass::CommandToMoveDir(int, int, int, int) @ 0x3ba550..0x3ba75c (emu_charact)
int32_t CommandToMoveDir(ActHost &h, const State &s, int32_t dir, int32_t x, int32_t y, int32_t cmd) {
    const int32_t d4 = kDir4[dir];
    const int32_t i = Find(cmd);
    if (i < 0) return 0;
    const uint32_t w = Word(i) & 0xff0;
    const uint32_t kind = (w - 0x80) >> 4;
    if (kind > 10) return static_cast<int32_t>(w >> 4);
    const Chara &p = C(s, s.player);
    switch (kind) {
        case 0: return kTurn[d4 * 2];
        case 1: return kTurn[d4 * 2 + 1];
        case 2:
        case 3: return d4 ^ 1;
        case 4:
        case 5: return d4;
        case 6: return kTurn[d4 * 2 + h.Rand(2)];
        case 7: {
            const int32_t r = h.Rand(3);
            if (r == 0) return 0;
            const int32_t d = Sub(r, static_cast<int32_t>((0xaeull >> (static_cast<uint32_t>(dir) & 63)) & 1));
            if (d == 0) return 1;
            return d == static_cast<int32_t>((0x5dull >> (static_cast<uint32_t>(dir) & 63)) & 1) ? 2 : 0;
        }
        case 8: {  // toward the player
            const int32_t dx = Sub(p.at(kCx), x), dy = Sub(p.at(kCy), y);
            if (dx == 0 || (dy != 0 && Abs(dx) <= Abs(dy))) return dy >= 0 ? 1 : 0;
            return dx >= 0 ? 3 : 2;
        }
        case 9: {  // away from the player
            const int32_t dx = Sub(p.at(kCx), x), dy = Sub(p.at(kCy), y);
            if (dx == 0) return (dy >= 0 ? 1 : 0) ^ 1;
            const int32_t h4 = dx >= 0 ? 3 : 2;
            const int32_t v = Abs(dx) <= Abs(dy) ? (dy >= 0 ? 1 : 0) : h4;
            return (dy != 0 ? v : h4) ^ 1;
        }
        default: return dir;  // kind 10: keep
    }
}

// PARITY: VERIFIED FieldClass::GetCommandTurnCount @ 0x3bae1c..0x3bae40 (emu_charact)
int32_t GetCommandTurnCount(int32_t cmd) {
    const uint32_t i = static_cast<uint32_t>(cmd) - 0x14u;
    return i <= 5 ? kTurnCounts[i] : 0;
}

// PARITY: VERIFIED FieldClass::CalcCharaAnimeSpeed @ 0x3ba3f0..0x3ba4dc (emu_charact): -1 = GameClass+0x169cc,
// -2 = 1.5x of it (at least 1), bit 7 = the field constant table +0x11e, else the clamped table +0x37.
int32_t CalcCharaAnimeSpeed(const State &s, int32_t speed) {
    if (static_cast<uint32_t>(speed) >= 0xfffffffeu) {
        const int32_t v = s.g169cc;
        if (speed != -2) return v;
        return Max(1, Div(Mul(v, 3), 2));
    }
    if (speed & 0x80) return FC(s, 0x11e + (speed & 0xf));
    const int32_t i = Min(Max(speed, FC(s, 0x32)), FC(s, 0x34) - 1);
    return FC(s, 0x37 + i);
}

// PARITY: VERIFIED FieldClass::PatternToWaitCommandOfAuto @ 0x3b73b4..0x3b73c8 (emu_charact)
int32_t PatternToWaitCommandOfAuto(int32_t pattern) { return pattern == 1 ? 0x45 : 0xb; }

// PARITY: VERIFIED FieldClass::CommandToAction(int*, int) @ 0x3b99c0..0x3b99fc (emu_charact)
int32_t CommandToAction(const State &, int32_t, int32_t cmd) { return CommandToAction(cmd); }

// PARITY: VERIFIED FieldClass::CommandToMoveDir(int*, int) @ 0x3b9a30..0x3b9a44 (emu_charact)
int32_t CommandToMoveDir(ActHost &h, const State &s, int32_t k, int32_t cmd) {
    return CommandToMoveDir(h, s, W(s, k, kLook), W(s, k, kCx), W(s, k, kCy), cmd);
}

// PARITY: VERIFIED FieldClass::CommandToMoveDirOfLook @ 0x3b9b4c..0x3b9b60 (emu_charact)
int32_t CommandToMoveDirOfLook(ActHost &h, const State &s, int32_t k, int32_t cmd) {
    return CommandToMoveDir(h, s, W(s, k, kAnimDir), W(s, k, kCx), W(s, k, kCy), cmd);
}

// PARITY: VERIFIED FieldClass::WalkCommandToDirCommand @ 0x3b99fc..0x3b9a30 (emu_charact)
int32_t WalkCommandToDirCommand(ActHost &h, const State &s, int32_t k, int32_t cmd) {
    return kDir4[CommandToMoveDir(h, s, k, cmd)] + 0x10;
}

// PARITY: VERIFIED FieldClass::CommandToPose(int*, int) @ 0x3b9b60..0x3b9ba8 (emu_charact)
int32_t CommandToPose(const State &, int32_t, int32_t cmd) { return CommandToPose(cmd); }

// PARITY: VERIFIED FieldClass::CommandToFrequency(int*, int) @ 0x3b9ba8..0x3b9bbc (emu_charact)
int32_t CommandToFrequency(const State &s, int32_t k, int32_t cmd) {
    return CommandToFrequency(s, W(s, k, 0x40), W(s, k, 0xa8), cmd);
}

// PARITY: VERIFIED FieldClass::CommandToAlpha(int*, int) @ 0x3b9bbc..0x3b9bc4 (emu_charact)
int32_t CommandToAlpha(const State &s, const Chara &c, int32_t cmd) { return CommandToAlpha(s, c.at(0x6c), cmd); }

// PARITY: VERIFIED FieldClass::CommandToFlags(int*, int) @ 0x3b9bc4..0x3b9c34 (emu_charact)
int32_t CommandToFlags(const State &s, int32_t k, int32_t cmd) { return CommandToFlags(W(s, k, kFlags), cmd); }

// PARITY: VERIFIED FieldClass::CommandToSpeed(int*, int) @ 0x3ba95c..0x3ba970 (emu_charact)
int32_t CommandToSpeed(const State &s, int32_t k, int32_t cmd) {
    return CommandToSpeed(s, W(s, k, 0x30), W(s, k, 0xa4), cmd);
}

// PARITY: VERIFIED FieldClass::IsCharaFrequencyMax @ 0x3b94b4..0x3b94e8 (emu_charact)
bool IsCharaFrequencyMax(const State &s, int32_t k) { return W(s, k, 0x40) == FC(s, 0x40) - 1; }

// PARITY: VERIFIED FieldClass::IsCharaActionActive @ 0x3b7d7c..0x3b7d90 (emu_charact)
bool IsCharaActionActive(const State &s, int32_t k) { return W(s, k, kW44) < W(s, k, kW68); }

// PARITY: VERIFIED FieldClass::GetLayerOfPosition @ 0x3b922c..0x3b9330 (emu_charact): the cell's flags (the
// layer's attribute effect, else the chip's own flags; 1 off the map): 4 -> layer 0, 8 -> layer 1, 0x800 -> 2.
int32_t GetLayerOfPosition(Host &h, const State &s, int32_t layer, int32_t x, int32_t y) {
    const Map &m = s.map;
    int32_t f = 1;
    uint16_t chip = 0;
    if (layer >= 0 && x >= 0 && m.layer_count > layer && y >= 0 && m.width > x && m.height > y) {
        const Layer &l = m.layers[static_cast<size_t>(layer)];
        const int32_t idx = Add(Mul(m.width, y), x);
        f = l.has_attr ? kEffectFlags[l.attr[idx]] : 0;
        chip = l.has_chips ? l.chips[idx] : 0;
    }
    const int32_t own = h.ChipAttr(chip).flags;
    const int32_t v = f == 0 ? own : f;
    if (v & 4) return 0;
    if (v & 8) return 1;
    return (v & 0x800) ? 2 : layer;
}

// PARITY: VERIFIED FieldClass::GetAfterPositionOfWalk @ 0x3baacc..0x3babfc (emu_charact)
int32_t GetAfterPositionOfWalk(Host &h, const State &s, int32_t layer, int32_t x, int32_t y, int32_t dir) {
    const Map &m = s.map;
    const Layer *l = LoopLayer(m, layer);
    int32_t nx = Add(kMoves[dir], x);
    if (l && l->loop_x) nx = Mod(Add(nx, m.width), m.width);
    nx = Min(Max(nx, 0), m.width - 1);
    int32_t ny = Add(kMoves[dir + 8], y);
    if (l && l->loop_y) ny = Mod(Add(ny, m.height), m.height);
    ny = Min(Max(ny, 0), m.height - 1);
    return CompressPosition(GetLayerOfPosition(h, s, layer, nx, ny), nx, ny);
}

// PARITY: VERIFIED FieldClass::GetAfterPositionOfJump @ 0x3babfc..0x3bae1c (emu_charact): runs the chara's command
// list from `start` up to a 0x31 / 0x33 command: turns, walks (the walk step keeps the starting layer), rises
// (action 7) / falls (action 8) and the turn count (8 = none, clamped to 0..16).
int32_t GetAfterPositionOfJump(ActHost &h, const State &s, int32_t k, int32_t layer, int32_t x, int32_t y, int32_t z,
                               int32_t dir, int32_t start) {
    int32_t turn = 8, out_layer = layer;
    int64_t i = start;
    if (W(s, k, kCmdN) > start) {
        do {
            const int32_t cmd = Cmd(s, k, static_cast<int32_t>(i));
            if ((cmd & ~2) == 0x31) break;
            ++i;
            const int32_t e = Find(cmd);
            dir = CommandToMoveDir(h, s, dir, x, y, cmd);
            if (e >= 0) {
                const int32_t type = static_cast<int32_t>(Word(e) & 0xf);
                if (type == 8) {
                    z = Max(Sub(z, 1), 0);
                } else if (type == 7) {
                    z = Min(Add(z, 1), FC(s, 0x5b) - 1);
                } else if (type == 2) {
                    const int32_t p = GetAfterPositionOfWalk(h, s, layer, x, y, dir);
                    x = CompressToCellX(p);
                    y = CompressToCellY(p);
                    out_layer = CompressToLayer(p);
                }
            }
            turn = Min(Max(Add(GetCommandTurnCount(cmd), turn), 0), 16);
        } while (i < static_cast<int64_t>(W(s, k, kCmdN)));
    }
    return CompressPosition(out_layer, x, y, z, turn);
}

// PARITY: VERIFIED FieldClass::GetAfterPosition(int*, int, int, int, int, int, int, int) @ 0x3b9a60..0x3b9b4c
// (emu_charact)
int32_t GetAfterPosition(ActHost &h, const State &s, int32_t k, int32_t action, int32_t layer, int32_t x, int32_t y,
                         int32_t z, int32_t dir, int32_t start) {
    const int32_t pos = CompressPosition(layer, x, y);
    if (action == 4) return GetAfterPositionOfJump(h, s, k, layer, x, y, z, dir, start);
    if (action == 2) return GetAfterPositionOfWalk(h, s, layer, x, y, dir);
    return pos;
}

// PARITY: VERIFIED FieldClass::GetAfterPosition(int*) @ 0x3ba08c..0x3ba190 (emu_charact): where the chara's current
// action (walk 2 / jump 4) ends, from its start position +0x98.
int32_t GetAfterPosition(ActHost &h, const State &s, int32_t k) {
    const int32_t p = W(s, k, kPos);
    return GetAfterPosition(h, s, k, W(s, k, kAction), W(s, k, kLayer), CompressToCellX(p), CompressToCellY(p),
                            CompressToCellZ(p), W(s, k, kLook), W(s, k, kCmdI));
}

// PARITY: VERIFIED FieldClass::SetCharaAction @ 0x3b9d30..0x3ba08c (emu_charact; MtxAnmCtrl::SetAnimeID
// @ 0x369ef0 inlined: id, frame 0)
void SetCharaAction(ActHost &h, State &s, int32_t k, int32_t action, int32_t movedir, int32_t pose, int32_t freq,
                    int32_t speed, int32_t alpha, int32_t flags, int32_t cmd) {
    Chara &c = C(s, k);
    c.at(0x30) = speed;
    c.at(0x7c) = c.at(kAction);
    c.at(kW44) = 0;
    c.at(kFlags) = flags;
    c.at(0x80) = pose;
    c.at(kAction) = action;
    c.at(0x40) = freq;
    c.at(kW68) = 0;
    c.at(0x6c) = alpha;
    c.at(kPos) = CompressPosition(c.at(kLayer), c.at(kCx), c.at(kCy), Div32(c.at(0x14)), 0);
    if (c.at(kAction) == 4) {
        c.at(0x24) = cmd == 0x32 ? 0 : FC(s, 0x5a);
        const int32_t ap = GetAfterPosition(h, s, k);
        c.at(0x8c) = Sub(CompressToCellX(ap), CompressToCellX(c.at(kPos)));
        c.at(0x90) = Sub(CompressToCellY(ap), CompressToCellY(c.at(kPos)));
        c.at(0x20) = Sub(CompressToCellZ(ap), CompressToCellZ(c.at(kPos)));
        c.at(0x94) = CompressToTurnCount(ap) - 8;
    }
    c.at(kLook) = movedir;
    const int32_t d4 = kDir4[movedir];
    c.at(kDir) = d4;
    int32_t anim_dir = 0;
    if (FlagsOf(c.at(kFlags) >> 8, 0)) {
        anim_dir = c.at(kAnimDir);
    } else {
        c.at(kAnimDir) = d4;
        anim_dir = d4;
    }
    c.at(kAnimPrev) = anim_dir;
    int32_t act = c.at(kAction);
    if (static_cast<uint32_t>(act) <= 8 && ((1u << act) & 0x68u)) {
        c.at(kW68) = FC(s, 0x42 + c.at(0x40));
    } else {
        int32_t len = 0;
        if (static_cast<uint32_t>(act) <= 8 && ((1u << act) & 0x194u)) {
            len = CalcCharaAnimeSpeed(s, c.at(0x30));
            act = c.at(kAction);
        }
        c.at(kW68) = len;
        if (act == 0) return;
    }
    const int32_t t = kActionAnime[act];
    int32_t base = 0, top = 0;
    bool type5 = false;
    if (static_cast<uint32_t>(t - 2) < 3) {
        base = s.anime_tbl[Add(Add(t, Mul(c.at(0x9c), 9)), 2)];
    } else if (t == 5) {
        base = c.at(0xb4);
        type5 = true;
    } else if (t == 1) {
        base = c.at(0xb0);
        const int32_t v = Max(Sub(base, 1), 0);
        base = Add(base, Sub(v & ~3, v));
    }
    if (!type5 && static_cast<uint32_t>(t - 1) < 3) {
        top = s.anime_tbl[static_cast<int64_t>(c.at(0x9c)) * 9 + c.at(kAnimDir) + 7];
    } else if (!type5 && t == 4) {
        top = c.at(0x80);
    }
    if ((c.at(kFlags) >> 9) & 1) return;
    const int32_t id = Add(top, base);
    if (c.at(0x1c) != id) {
        AnimCtrl &a = Anim(s, k);
        const uint32_t frame = a.f88();
        a.set_id(id);
        a.set_f88(0);
        const float sp = static_cast<float>(FC(s, 0x4a + c.at(0x2c))) * 0.0625f;
        uint32_t spb;
        std::memcpy(&spb, &sp, 4);
        a.set_f94(spb);
        if (c.at(kFlags) & 0x10) a.set_f88(frame);
    }
    c.at(0xa0) = base;
    c.at(0x1c) = id;
}

// PARITY: VERIFIED FieldClass::SetCharaCommand @ 0x3b71f0..0x3b73b4 (emu_charact): the command's action, move dir,
// pose, frequency, alpha, flags and speed -> SetCharaAction. A speed of -1 / -2 falls back to +0xb8 unless
// `keep_speed`.
void SetCharaCommand(ActHost &h, State &s, int32_t k, int32_t cmd, bool keep_speed) {
    const int32_t action = CommandToAction(cmd);
    const int32_t movedir = CommandToMoveDir(h, s, W(s, k, kAnimDir), W(s, k, kCx), W(s, k, kCy), cmd);
    const int32_t pose = CommandToPose(cmd);
    const int32_t freq = CommandToFrequency(s, W(s, k, 0x40), W(s, k, 0xa8), cmd);
    const int32_t alpha = CommandToAlpha(s, W(s, k, 0x6c), cmd);
    const int32_t flags = CommandToFlags(W(s, k, kFlags), cmd);
    int32_t sp = W(s, k, 0x30);
    if (!keep_speed && static_cast<uint32_t>(sp) >= 0xfffffffeu) sp = W(s, k, 0xb8);
    const int32_t speed = CommandToSpeed(s, sp, W(s, k, 0xa4), cmd);
    SetCharaAction(h, s, k, action, movedir, pose, freq, speed, alpha, flags, cmd);
}

// PARITY: VERIFIED FieldClass::IsValidCharaCommand @ 0x3b97e8..0x3b99c0 (emu_charact): walk / jump commands must
// pass CheckMovePass; command 8 (toward the player) is invalid on the player's cell.
bool IsValidCharaCommand(ActHost &h, State &s, int32_t k, int32_t cmd) {
    const Chara &p = C(s, s.player);
    if (cmd == 8 && W(s, k, kCx) == p.at(kCx) && W(s, k, kCy) == p.at(kCy)) return false;
    const int32_t e = Find(cmd);
    const int32_t md = CommandToMoveDir(h, s, W(s, k, kLook), W(s, k, kCx), W(s, k, kCy), cmd);
    if (e < 0) return true;
    const int32_t type = static_cast<int32_t>(Word(e) & 0xf);
    if (type != 4 && type != 2) return true;
    const int32_t layer = W(s, k, kLayer), x = W(s, k, kCx), y = W(s, k, kCy), z = W(s, k, 0x14);
    const int32_t ci = W(s, k, kCmdI);
    int32_t pos = CompressPosition(layer, x, y);
    if (type == 4) pos = GetAfterPositionOfJump(h, s, k, layer, x, y, Div32(z), md, ci);
    else pos = GetAfterPositionOfWalk(h, s, layer, x, y, md);
    const int32_t dx = Sub(CompressToCellX(pos), W(s, k, kCx));
    const int32_t dy = Sub(CompressToCellY(pos), W(s, k, kCy));
    const int32_t l = CompressToLayer(pos);
    return CheckMovePass(h, s, k, l, W(s, k, kCx), W(s, k, kCy), dx, dy) == 0;
}

// PARITY: VERIFIED FieldClass::SetNextCharaCommand @ 0x3b73c8..0x3b75d8 (emu_charact): runs the chara's command list
// from +0x84: sync commands while an action (1 / 2 / 7 / 8, or a jump's sync step) is still on, else the first
// valid command; an invalid walk command turns the chara (passive_hit on the blocker) and skips when flag 0x2000
// is set, otherwise the chara waits (command 0xb).
void SetNextCharaCommand(ActHost &h, State &s, int32_t k) {
    int32_t i = W(s, k, kCmdI);
    if (i >= W(s, k, kCmdN)) return;
    for (;;) {
        const int32_t cmd = Cmd(s, k, i);
        const int32_t act = W(s, k, kAction);
        bool validate = true;
        bool skip = false;
        if (static_cast<uint32_t>(act) <= 8) {
            if ((1u << act) & 0x186u) {
                validate = false;
            } else if (act == 4) {
                const int32_t e = Find(cmd);
                if (e >= 0 && (Word(e) & 0xf)) skip = true;
                else validate = false;
            }
        }
        if (!skip && !validate) {
            if (!IsCharaFrequencyMax(s, k)) {
                SetCharaCommand(h, s, k, 0xb, false);
                return;
            }
        }
        if (!skip) {
            if (IsValidCharaCommand(h, s, k, cmd)) {
                W(s, k, kCmdI) = Add(W(s, k, kCmdI), 1);
                SetCharaCommand(h, s, k, cmd, false);
                if (W(s, k, kAction) != 0) return;
                i = W(s, k, kCmdI);
                if (i >= W(s, k, kCmdN)) return;
                continue;
            }
            const int32_t e = Find(cmd);
            if (e >= 0 && e <= 10) {
                const int32_t d = CommandToMoveDir(h, s, W(s, k, kLook), W(s, k, kCx), W(s, k, kCy), cmd);
                SetCharaCommand(h, s, k, kDir4[d] + 0x10, false);
                const int32_t d2 = CommandToMoveDir(h, s, W(s, k, kLook), W(s, k, kCx), W(s, k, kCy), cmd);
                MoveCharaPassiveHit(h, s, k, d2);
            }
            if (!((W(s, k, kFlags) >> 13) & 1) && !g_act_canary2) {
                SetCharaCommand(h, s, k, 0xb, false);
                return;
            }
            i = W(s, k, kCmdI);
        }
        i = Add(i, 1);
        W(s, k, kCmdI) = i;
        if (i >= W(s, k, kCmdN)) return;
    }
}

// PARITY: VERIFIED FieldClass::EndCharaStateEvent @ 0x3b7118..0x3b7128 (emu_charact)
void EndCharaStateEvent(State &s, int32_t k) {
    W(s, k, kCmdI) = 0;
    W(s, k, kCmdN) = 0;
    W(s, k, 0x70) = -1;
}

// PARITY: VERIFIED FieldClass::SetCharaState @ 0x3b6704..0x3b67dc (emu_charact): 1 wait / 3 control -> command
// 0x90, 2 auto -> the pattern's wait command and a random counter, 4 event -> the next command, 5 hide -> 0x91.
void SetCharaState(ActHost &h, State &s, int32_t k, int32_t state) {
    if (W(s, k, kState) == state) return;
    LeaveEvent(s, k);
    W(s, k, kState) = state;
    switch (state) {
        case 1:
        case 3: SetCharaCommand(h, s, k, 0x90, false); break;
        case 2: AutoWait(h, s, k); break;
        case 4: SetNextCharaCommand(h, s, k); break;
        case 5: SetCharaCommand(h, s, k, 0x91, false); break;
        default: break;
    }
}

// PARITY: VERIFIED FieldClass::SetCharaAppear @ 0x3b7034..0x3b70c4 (emu_charact)
void SetCharaAppear(ActHost &h, State &s, int32_t k) {
    W(s, k, kFlags) = W(s, k, kFlags) | 0x4c00;
    if (W(s, k, kState) == 2) return;
    LeaveEvent(s, k);
    W(s, k, kState) = 2;
    AutoWait(h, s, k);
}

// PARITY: VERIFIED FieldClass::SetCharaHide @ 0x3b70c4..0x3b7118 (emu_charact)
void SetCharaHide(ActHost &h, State &s, int32_t k) {
    const int32_t f = W(s, k, kFlags);
    const int32_t g = static_cast<int32_t>(static_cast<uint32_t>(f) & ~0x4c00u);
    W(s, k, kFlags) = (f & 4) ? (g | 0xc00) : g;
    if (W(s, k, kState) == 5) return;
    LeaveEvent(s, k);
    W(s, k, kState) = 5;
    SetCharaCommand(h, s, k, 0x91, false);
}

// PARITY: VERIFIED FieldClass::InitCharaStateWait @ 0x3b7128..0x3b7134 (emu_charact)
void InitCharaStateWait(ActHost &h, State &s, int32_t k) { SetCharaCommand(h, s, k, 0x90, false); }
// PARITY: VERIFIED FieldClass::InitCharaStateAuto @ 0x3b7134..0x3b7188 (emu_charact)
void InitCharaStateAuto(ActHost &h, State &s, int32_t k) { AutoWait(h, s, k); }
// PARITY: VERIFIED FieldClass::InitCharaStateControl @ 0x3b7188..0x3b7194 (emu_charact)
void InitCharaStateControl(ActHost &h, State &s, int32_t k) { SetCharaCommand(h, s, k, 0x90, false); }
// PARITY: VERIFIED FieldClass::InitCharaStateEvent @ 0x3b7194..0x3b7198 (emu_charact)
void InitCharaStateEvent(ActHost &h, State &s, int32_t k) { SetNextCharaCommand(h, s, k); }
// PARITY: VERIFIED FieldClass::InitCharaStateHide @ 0x3b7198..0x3b71a4 (emu_charact)
void InitCharaStateHide(ActHost &h, State &s, int32_t k) { SetCharaCommand(h, s, k, 0x91, false); }

// PARITY: VERIFIED FieldClass::SetCharaEventActionStart @ 0x3b71a4..0x3b71d8 (emu_charact)
void SetCharaEventActionStart(ActHost &h, State &s, int32_t k, int32_t owner, int32_t freq, int32_t flags,
                              int32_t count) {
    W(s, k, 0x70) = owner;
    W(s, k, 0x40) = freq;
    W(s, k, kCmdI) = 0;
    W(s, k, kCmdN) = count;
    W(s, k, kFlags) = W(s, k, kFlags) | flags;
    if (W(s, k, kState) == 4) return;
    W(s, k, kState) = 4;
    SetNextCharaCommand(h, s, k);
}

// PARITY: VERIFIED FieldClass::UpdateCharaAnimeDir @ 0x3b9330..0x3b9428 (emu_charact; SetAnimeID with the frame,
// speed and +0x60 kept)
void UpdateCharaAnimeDir(State &s, int32_t k) {
    Chara &c = C(s, k);
    const int32_t dir = c.at(kAnimDir);
    if (c.at(kAnimPrev) == dir) return;
    const int32_t t = kActionAnime[c.at(kAction)];
    int32_t top = 0;
    if (static_cast<uint32_t>(t - 1) < 3) top = s.anime_tbl[Add(Add(dir, Mul(c.at(0x9c), 9)), 7)];
    else if (t == 4) top = c.at(0x80);
    const int32_t id = Add(top, c.at(0xa0));
    c.at(0x1c) = id;
    c.at(kAnimPrev) = dir;
    if ((c.at(kFlags) >> 9) & 1) return;
    Anim(s, k).set_id(id);
}

// The z step MoveCharaAction (actions 7 / 8) and MoveCharaActionOfFly share.
static void FlyStep(State &s, int32_t k) {
    Chara &c = C(s, k);
    const int32_t len = c.at(kW68);
    const int32_t a = Min(c.at(kW44), len);
    const int32_t b = Min(Max(Sub(a, 1), 0), Sub(len, 1));
    int32_t d = Sub(Div(Shl(b, 5), len), Div(Shl(a, 5), len));
    if (c.at(kAction) == 7) d = Sub(0, d);
    c.at(0x14) = Add(d, c.at(0x14));
}

// PARITY: VERIFIED FieldClass::MoveCharaActionBefore @ 0x3b8cac..0x3b8cbc (emu_charact)
void MoveCharaActionBefore(State &s, int32_t k) { W(s, k, kW44) = Add(W(s, k, kW44), 1); }

// PARITY: VERIFIED FieldClass::MoveCharaActionOfFly @ 0x3b9124..0x3b9198 (emu_charact)
void MoveCharaActionOfFly(State &s, int32_t k) { FlyStep(s, k); }

// PARITY: VERIFIED FieldClass::MoveCharaActionOfWalk @ 0x3b8cbc..0x3b8e74 (emu_charact): the pixel position after
// counter / length of a one-cell step; the last frame snaps to the cell's centre.
void MoveCharaActionOfWalk(State &s, int32_t k) {
    Chara &c = C(s, k);
    const Map &m = s.map;
    const int32_t dir = c.at(kLook);
    const int32_t dx = kMoves[dir], dy = kMoves[dir + 8];
    const int32_t len = c.at(kW68);
    const int32_t a = Min(c.at(kW44), len);
    const int32_t b = Min(Max(Sub(a, 1), 0), Sub(len, 1));
    const int32_t dx32 = Shl(dx, 5), dy32 = Shl(dy, 5);
    const int32_t xb = Div(Mul(b, dx32), len), yb = Div(Mul(b, dy32), len);
    const int32_t xa = Div(Mul(a, dx32), len), ya = Div(Mul(a, dy32), len);
    const Layer *l = LoopLayer(m, c.at(kLayer));
    int32_t nx = StepAxis(m, c.at(kLayer), l && l->loop_x && !g_act_canary, Sub(c.at(0x54), xb), xa, m.width);
    int32_t ny = StepAxis(m, c.at(kLayer), l && l->loop_y, Sub(c.at(0x58), yb), ya, m.height);
    if (a == c.at(kW68)) {
        nx = Centre(nx);
        ny = Centre(ny);
    }
    c.at(0x54) = nx;
    c.at(0x58) = ny;
}

// PARITY: VERIFIED FieldClass::MoveCharaActionOfJump @ 0x3b8e74..0x3b9124 (emu_charact): the walk step over
// (+0x8c, +0x90) cells, the height (+0x20 cells, the parabola of +0x24) and the turns (+0x94) on the way.
void MoveCharaActionOfJump(State &s, int32_t k) {
    Chara &c = C(s, k);
    const Map &m = s.map;
    const int32_t dz32 = Shl(c.at(0x20), 5), dx32 = Shl(c.at(0x8c), 5), dy32 = Shl(c.at(0x90), 5);
    const int32_t len = c.at(kW68);
    const int32_t a = Min(c.at(kW44), len);
    const int32_t b = Min(Max(Sub(a, 1), 0), Sub(len, 1));
    const int32_t xb = Div(Mul(b, dx32), len), yb = Div(Mul(b, dy32), len), zb = Div(Mul(b, dz32), len);
    const int32_t pb = GetParabolaY(c.at(0x24), b, len);
    const int32_t xa = Div(Mul(a, dx32), len), ya = Div(Mul(a, dy32), len), za = Div(Mul(a, dz32), len);
    const int32_t pa = GetParabolaY(c.at(0x24), a, len);
    const Layer *l = LoopLayer(m, c.at(kLayer));
    int32_t nx = StepAxis(m, c.at(kLayer), l && l->loop_x, Sub(c.at(0x54), xb), xa, m.width);
    int32_t ny = StepAxis(m, c.at(kLayer), l && l->loop_y, Sub(c.at(0x58), yb), ya, m.height);
    const int32_t turns = c.at(0x94);
    const int32_t ta = Div(Mul(turns, a), len), tb = Div(Mul(turns, b), len);
    int32_t z = Add(Add(Sub(za, Add(pb, zb)), pa), c.at(0x14));
    if (ta != tb) {
        const int32_t dir = c.at(kAnimDir);
        const int32_t side = ta > 0 ? 1 : 0;
        int32_t d = dir;
        for (int32_t n = Abs(Sub(ta, tb)); n != 0; n = Sub(n, 1)) d = kTurn[static_cast<int64_t>(d) * 2 + side];
        if (!((c.at(kFlags) >> 8) & 1)) {
            c.at(kAnimDir) = d;
            c.at(kAnimPrev) = dir;
        }
    }
    if (a == len) {
        nx = Centre(nx);
        ny = Centre(ny);
        z = Trunc32(z);
    }
    c.at(0x54) = nx;
    c.at(0x58) = ny;
    c.at(0x14) = z;
}

// PARITY: VERIFIED FieldClass::MoveCharaActionAfter @ 0x3b9198..0x3b922c (emu_charact): the cell from the pixel
// position, the layer there, the anime dir, MtxAnmCtrl::Exec for an animated chara (flag 0x2).
void MoveCharaActionAfter(ActHost &h, State &s, int32_t k) {
    Chara &c = C(s, k);
    c.at(kCx) = Div32(c.at(0x54));
    c.at(kCy) = Div32(c.at(0x58));
    c.at(kLayer) = GetLayerOfPosition(h, s, c.at(kLayer), c.at(kCx), c.at(kCy));
    const int32_t slot = c.at(0x50);
    UpdateCharaAnimeDir(s, k);
    if (c.at(kFlags) & 2) h.AnimeExec(slot);
}

// PARITY: VERIFIED FieldClass::MoveCharaAction @ 0x3b7d90..0x3b7ecc (emu_charact): one frame of the action; true
// while the counter is below the length.
bool MoveCharaAction(ActHost &h, State &s, int32_t k) {
    Chara &c = C(s, k);
    c.at(kW44) = Add(c.at(kW44), 1);
    const int32_t act = c.at(kAction);
    if (static_cast<uint32_t>(act - 7) < 2) FlyStep(s, k);
    else if (act == 4) MoveCharaActionOfJump(s, k);
    else if (act == 2) MoveCharaActionOfWalk(s, k);
    MoveCharaActionAfter(h, s, k);
    return c.at(kW44) < c.at(kW68);
}

// The M72 command hooks, now the verified functions.
int32_t ActHost::GetAfterPosition(int32_t chara) { return fieldchr::GetAfterPosition(*this, St(), chara); }
void ActHost::SetNextCharaCommand(int32_t chara) { fieldchr::SetNextCharaCommand(*this, St(), chara); }
void ActHost::SetCharaState(int32_t chara, int32_t state) { fieldchr::SetCharaState(*this, St(), chara, state); }
void ActHost::MoveCharaAction(int32_t chara) { fieldchr::MoveCharaAction(*this, St(), chara); }

}  // namespace ffd::game::fieldchr
