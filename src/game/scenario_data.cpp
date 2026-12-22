// scenario_data.cpp -- GameClass::LoadScenarioData (Milestone 88). See scenario_data.h.
//
// PARITY-FILE: VERIFIED emu_scen (tools/parity/emu_scen.py: the BE readers, the colour table and the image accessors run inside LoadScenarioData)
//
// This software may be modified and distributed under the terms of the MIT license.
#include "game/scenario_data.h"

#include <algorithm>
#include <cstring>

namespace ffd::game::scen {

bool g_scen_canary = false;

namespace {

// GameClass::_color_tbl @ 0x319a50 (27 RGBA words; the same table as battle_core's ColorTbl). The index is a data
// byte (boot_data.dat: 1 and 26); tools/parity/emu_scen.py keeps generated indices inside the table.
constexpr uint32_t kColorTbl[27] = {
    0xffffffff, 0xff,       0xff0000ff, 0xff00ff,   0xffff,     0xffff00ff, 0xff00ffff, 0xffffff,   0x808080ff,
    0xff8080ff, 0x80ff80ff, 0x8080ffff, 0xffff80ff, 0xff80ffff, 0x80ffffff, 0x800000ff, 0x8000ff,   0x80ff,
    0x808000ff, 0x800080ff, 0x8080ff,   0xf18b8cff, 0xff80ff,   0xff8000ff, 0x804000ff, 0x965042ff, 0x1c222aff};

int32_t Color(uint8_t i) { return static_cast<int32_t>(i < 27 ? kColorTbl[i] : 0); }

// `lsl w, w, #8; sxth; orr` (an s16 BE read, sign-extended high byte or'ed with the low byte).
int32_t S16Be(const uint8_t *p) {
    return static_cast<int32_t>(static_cast<int16_t>(static_cast<uint16_t>(p[0] << 8))) | p[1];
}
int32_t U32Be(const uint8_t *p) {
    return static_cast<int32_t>(static_cast<uint32_t>(p[0]) << 24 | static_cast<uint32_t>(p[1]) << 16 |
                                static_cast<uint32_t>(p[2]) << 8 | p[3]);
}

}  // namespace

int32_t ScenarioData::Word(int32_t off) const {
    int32_t v = 0;
    std::memcpy(&v, &m[static_cast<size_t>(off - kBase)], 4);
    return v;
}

void ScenarioData::SetWord(int32_t off, int32_t v) { std::memcpy(&m[static_cast<size_t>(off - kBase)], &v, 4); }

int32_t ScenarioData::Group(int32_t scenario) const {
    const std::vector<int32_t> &g = t[kGroupTable];
    return scenario >= 0 && static_cast<size_t>(scenario) < g.size() ? g[static_cast<size_t>(scenario)] : -1;
}

// PARITY: VERIFIED GameClass::LoadScenarioData @ 0x3def44..0x3df604 (emu_scen): GameClass+0x19fe0 (the scenario) /
// +0x19fe8 / +0x1a0e8 / +0x1a0ec = 0; the section's count, the twelve tables, each record's fields, the start data
// of the scenario +0x19fe0 (= 0); the reader cleared (NULL, -1); FieldClass+0xe470 / +0xe474 = the group of scenario
// +0x19fe0. The NULL-reader branch 0x3df578..0x3df598 (start data zeroed, colours -1) is dead: the reader is the
// argument, dereferenced at 0x3def90, and only _MALLOC / _sprintf run before the test.
void LoadScenarioData(ScenarioData &s, const uint8_t *boot) {
    s.SetWord(0x19fe0, 0);
    s.SetWord(0x19fe8, 0);
    s.SetWord(0x1a0ec, 0);
    s.SetWord(0x1a0e8, 0);
    int32_t off = 0;
    std::memcpy(&off, boot + 4, 4);
    s.reader_set = true;
    const uint8_t *d = boot;
    int32_t pos = off;
    const int32_t count = S16Be(d + pos);
    pos += 2;
    s.SetWord(0x19fdc, count);
    for (size_t k = 0; k < s.t.size(); ++k)
        s.t[k].assign(static_cast<size_t>(count > 0 ? count : 0) * (k < 3 ? 2 : 1), 0);
    for (int32_t i = 0; i < count; ++i) {
        const size_t idx = static_cast<size_t>(i);
        for (int k = 0; k < 4; ++k) pos += d[pos] + 1;  // four Pascal strings
        s.t[5][idx] = S16Be(d + pos);
        pos += 2;
        s.t[6][idx] = S16Be(d + pos);
        pos += 2;
        s.t[7][idx] = S16Be(d + pos);
        pos += 2;
        const uint8_t flags = d[pos++];
        const uint32_t bit = 1u << (static_cast<uint32_t>(i) & 31);
        if (flags & 0x80) s.SetWord(0x1a0e8, static_cast<int32_t>(static_cast<uint32_t>(s.Word(0x1a0e8)) | bit));
        if (flags & 0x08) s.SetWord(0x1a0ec, static_cast<int32_t>(static_cast<uint32_t>(s.Word(0x1a0ec)) | bit));
        s.t[11][idx] = flags;
        s.t[3][idx] = d[pos++];
        s.t[4][idx] = d[pos++];
        s.t[8][idx] = U32Be(d + pos);
        pos += 4;
        s.t[9][idx] = U32Be(d + pos);
        pos += 4;
        s.t[10][idx] = d[pos++];
        if (static_cast<uint32_t>(i) != static_cast<uint32_t>(s.Word(0x19fe0))) {
            pos += g_scen_canary ? 0x2d : 0x2e;
            continue;
        }
        // The scenario's start data.
        s.SetWord(0x1a0e4, flags);
        s.SetWord(0x1a0b0, S16Be(d + pos));
        s.SetWord(0x1a110, S16Be(d + pos + 2));
        s.SetWord(0x1a114, d[pos + 4]);
        s.sprintf_arg = d[pos + 4];
        const uint8_t *q = d + pos + 5;
        s.SetWord(0x1a0d4, q[0]);
        s.SetWord(0x1a0d8, q[1]);
        s.SetWord(0x1a0dc, q[2]);
        s.SetWord(0x1a0e0, q[3]);
        s.SetWord(0x1a0c0, q[4]);
        s.SetWord(0x1a0cc, q[5]);
        s.SetWord(0x1a0d0, U32Be(q + 6));
        s.SetWord(0x1a0c8, q[10]);
        s.SetWord(0x1a0c4, q[11]);
        s.SetWord(0x1a0ac, S16Be(q + 12));
        for (int k = 0; k < 8; ++k) s.SetWord(0x1a08c + 4 * k, q[14 + k]);
        s.SetWord(0x1a0b4, U32Be(q + 22));
        s.SetWord(0x1a0b8, U32Be(q + 26));
        s.SetWord(0x1a060, Color(q[30]));
        s.SetWord(0x1a064, Color(q[31]));
        s.SetWord(0x1a068, static_cast<int8_t>(q[32]));
        s.SetWord(0x1a074, q[33]);
        s.SetWord(0x1a078, q[34]);
        s.SetWord(0x1a06c, static_cast<int8_t>(q[35]));
        s.SetWord(0x1a07c, q[36]);
        s.SetWord(0x1a080, q[37]);
        s.SetWord(0x1a070, static_cast<int8_t>(q[38]));
        s.SetWord(0x1a084, q[39]);
        s.SetWord(0x1a088, q[40]);
        pos += 0x2e;
    }
    s.reader_set = false;
    s.reader_pos = -1;
    const int32_t g = s.t[3].empty() ? 0 : s.t[3][static_cast<size_t>(s.Word(0x19fe0))];
    s.field_e470 = g;
    s.field_e474 = g;
}

// PARITY: VERIFIED FieldClass::LoadData @ 0x3b1060..0x3b1138 and FieldClass::LoadMap @ 0x3b1cbc..0x3b1d54 (the same
// sequence; emu_scen runs both): the scenario check before the save's flags / the map's data are read. MATH_MAX
// @ 0x4380c0 is the signed max.
void SyncStory(StoryHost &h, int32_t e464, StoryWords &w) {
    int32_t loaded = w.g19fe8;
    if (e464 != loaded) {
        h.Sprintf(e464);
        w.g19fe0 = e464;
        h.LoadStoryGameData(w);
        loaded = w.g19fe8;
    }
    const int32_t a = std::max(w.g19fe0, loaded);
    w.g19fe4 = std::max(w.g19fe4, g_scen_canary ? loaded : a);
}

}  // namespace ffd::game::scen
