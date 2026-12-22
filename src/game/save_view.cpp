// save_view.cpp -- see save_view.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: VERIFIED emu_view (tools/parity/emu_view.py: unicorn, the whole command log)

#include "game/save_view.h"

#include <algorithm>

#include "game/font_wrap.h"
#include "game/menu_page.h"
#include "game/menu_view_impl.h"

namespace ffd::game::menucls {

using namespace view;

bool g_save_canary = false;

namespace {

constexpr int32_t kEdge = 0x182038ff, kMiddle = 0x505c9cff;  // the page's gradient, left to right and back

std::string One(View &v, int32_t message) { return v.t.ParseOneLine(v.t.Raw(message)); }

void SaveBackground(View &v) {
    v.o.Op(kVGradient, {0, 0, 320, 384, kEdge, kMiddle, kEdge, kMiddle});
    v.o.Op(kVGradient, {320, 0, 320, 384, kMiddle, kEdge, kMiddle, kEdge});
}

void Hand(View &v, int32_t y, int32_t color) { v.o.Op(kVCell, {0, CursorBob(v.s.ticks), y, 9, 0, color}); }

void White(View &v, int32_t record, int32_t dx, int32_t dy) {
    Color(v, kWhite);
    Layout(v, record, dx, dy);
}

}  // namespace

std::vector<std::string> SplitString(ViewTexts &t, const std::string &s, int32_t width) {
    std::vector<std::string> out;
    for (size_t at = 0; at < s.size();) {
        const char *const p = s.c_str() + at;
        size_t n = 0, used = 0;
        while (p[n]) {
            const int32_t c = font::GetUTF8Char(p + n);
            if (c == 9 || c == 10) {  // (the separator itself goes)
                used = n + 1;
                break;
            }
            const size_t next = n + static_cast<size_t>(font::GetUTF8Size(p + n));
            if (t.Width(std::string(p, next)) > width) break;
            n = used = next;
        }
        out.emplace_back(p, n);
        if (used == 0) break;  // (a character wider than the line: the original never ends)
        at += used;
    }
    return out;
}

std::string CreateStoryTitleAll(SaveView &s, int32_t n) {
    if (n < 0 || s.scenarios <= n) return "";
    const std::string title = s.t.Scenario(SaveTexts::kTitle, n).value_or(""), sub = s.t.Scenario(SaveTexts::kSubtitle, n).value_or("");
    if (!(static_cast<uint32_t>(s.scenario_flags) >> (n & 31) & 1) || sub.empty()) return title;
    return title == sub ? sub : title + " " + sub;
}

bool DrawSaveSlot(SaveView &s, int32_t slot, bool load) {
    View &v = s.v;
    const int32_t y = 0x58 * slot - s.flow.scroll;
    if (y < -0x58 || y >= s.clip_h) return false;
    const RowMark row(v, kRowSave, slot);
    DrawEdge(v, P(v, 0x11c, 2) + 2, y + P(v, 0x11c, 3) + 2, 0x250, 0x58, false);
    v.s.message[2] = One(v, 182) + Num(slot + 1);
    White(v, 0x120, 0, y);
    if (s.flow.state == 5 && s.flow.drag == slot) Hand(v, y + P(v, 0x120, 3) - 4, -0xc0 | static_cast<int32_t>(static_cast<uint32_t>(s.steps) << 7));
    if (s.flow.slot == slot) Hand(v, y + P(v, 0x120, 3) - 8, kWhite);
    const savebin::SlotInfo &f = s.slots.info[static_cast<size_t>(slot)];
    if (!f.used) {
        Layout(v, 0x122, 0, y);
        return false;
    }
    const size_t n = static_cast<size_t>(std::max(v.c.menu.active_party_count, 0)), place = static_cast<size_t>(slot % 15 * 8);
    const auto member = [&f](size_t i) { return f.status[i].data(); };
    bool missing = false, stopped = false;
    for (size_t i = 0; i < n; ++i) missing = missing || (member(i)[0x30] != 0xff && !s.picture[place + i]);
    if (missing && s.read) stopped = s.read(s, slot, load);
    const uint8_t *lead = nullptr;
    for (size_t i = 0; i < n; ++i) {
        if (member(i)[0x30] == 0xff) continue;
        if (!lead) v.s.member = lead = member(i);
        if (!s.picture[place + i]) continue;
        const int32_t anm = kSaveAnm + static_cast<int32_t>(place + i);
        v.o.Op(kVSetAnime, {anm, 0});
        v.s.anm[0] = anm;
        Layout(v, 0x136, 0x30 * static_cast<int32_t>(i), y);
    }
    Color(v, kWhite);
    const bool next = f.scenario == 0 && (f.w24 & 2) && !g_save_canary;  // (the prologue is done: chapter 1)
    v.s.message[0] = s.t.Scenario(SaveTexts::kChapter, next ? 1 : f.scenario).value_or("");
    Layout(v, 0x123, v.s.language == 1 ? -0x18 : v.s.language == 2 ? -0xc : 0, y);
    for (int32_t i = 0x126; i <= 0x129; ++i) Layout(v, i, 0, y);
    for (int32_t i = 0x12a; i <= 0x12c; ++i) White(v, i, 0, y);
    Color(v, HpColor(lead));
    Layout(v, 0x12d, 0, y);
    for (int32_t i = 0x12e; i <= 0x132; ++i) White(v, i, 0, y);
    if (CheckJobMaster(lead, lead[0x34])) {
        Layout(v, 0x135, 0, y);
    } else {
        Layout(v, 0x133, 0, y);
        Layout(v, 0x134, 0, y);
    }
    std::string place_name;
    if (f.map_name >= 1 && s.t.Places() > f.map_name)
        for (const std::string &part : SplitString(v.t, s.t.Place(f.map_name), s.text_width)) place_name += part;
    v.s.message[0] = place_name;
    Layout(v, 0x137, 0, y);
    v.s.value[0] = f.seconds;
    Layout(v, 0x138, 0, y);
    return stopped;
}

void DrawSaveSlotList(SaveView &s) {
    View &v = s.v;
    SaveBackground(v);
    Layout(v, 0x11c);
    Layout(v, 0x11d);
    WidgetLayer(v);
    const int32_t mode = s.flow.mode;
    v.s.message[0] = mode == 0 ? One(v, 177) : mode == 5 ? One(v, 248) : mode == 1 ? One(v, 178) : std::string();
    v.s.message[1] = mode == 0 ? v.t.Raw(485) : mode == 1 ? v.t.Raw(486) : mode == 5 ? One(v, 177) + One(v, 180) : std::string();
    Color(v, kWhite);
    Layout(v, 0x11e);
    Layout(v, 0x11f);
    if (s.flow.state == 0) return;
    v.o.Op(kVScissor, {0, s.clip_y, 640, s.clip_h});
    bool load = true;  // (one picture a frame)
    for (int32_t i = 0; i < 15; ++i) {
        const bool stopped = DrawSaveSlot(s, i, load);
        load = load && !stopped;
    }
    v.o.Op(kVNoScissor, {});
}

void DrawSaveSlotInfo(SaveView &s, int32_t slot) {
    static constexpr int32_t kAsk[7] = {53, 56, 58, 58, 42, 53, 403};  // 0x319d20, by mode
    View &v = s.v;
    SaveBackground(v);
    Layout(v, 0x2a);
    for (int32_t i = 0x139; i <= 0x13d; ++i) Layout(v, i);
    if (s.panel) v.o.Op(kVWidgetDraw, {});
    WidgetLayer(v);
    const int32_t mode = s.flow.mode;
    std::string title;
    if (mode == 0 || mode == 1 || mode == 5) title = One(v, 182) + Num(slot + 1);
    else if (mode == 2 || mode == 3) title = One(v, 250);
    Color(v, kWhite);
    v.s.message[0] = title;
    Layout(v, 0x13f);
    if (s.flow.state != 0x15) {
        Color(v, kGold);
        const bool del = s.flow.state == 2 || s.flow.state == 3;
        v.s.message[0] = One(v, del ? 474 : kAsk[static_cast<size_t>(std::clamp(mode, 0, 6))]);
        Layout(v, 0x141);
    }
    const savebin::SlotInfo &f = s.slots.info[static_cast<size_t>(slot)];
    const std::string place = f.map_name >= 1 && s.t.Places() > f.map_name ? s.t.Place(f.map_name) : std::string();
    const Box b = Rect(v, 0x14a);
    if (v.t.GfxWidth(place) > b.w) v.o.Text(kVGfxText, place, {b.x + (b.w < 0 ? b.w + 1 : b.w) / 2, b.y, 10});
    else v.o.Text(kVGfxText, place, {b.x, b.y, 9});
    Color(v, kWhite);
    v.s.value[0] = f.money;
    v.s.value[1] = f.seconds;
    for (int32_t i = 0x14b; i <= 0x14e; ++i) Layout(v, i);
}

void SaveSceneDraw(SaveView &s) {
    View &v = s.v;
    switch (s.flow.state) {  // 0x31996f
        case 0: case 1: case 4: case 5: case 0x15: case 0x32: case 0x34: DrawSaveSlotList(s); break;
        case 2: case 3: case 0xa: case 0x14: case 0x1e: case 0x64: DrawSaveSlotInfo(s, s.flow.slot); break;
        default:  // (no other state: the original clears the screen)
            Color(v, kWhite);
            v.o.Op(kVFill, {0, 0, 640, 384});
            break;
    }
    const int32_t n = s.flow.fade == 0 ? std::max(0, 7 - s.flow.fade_tick) : s.flow.fade == 2 ? std::min(7, s.flow.fade_tick) : 0;
    if (n * 255 >= 7) v.o.Op(kVGfxFill, {n * 255 / 7, 0, 0, 640, 384});
}

void DialogDraw(View &v, const Dialog &d) {
    if (d.dim) {
        Color(v, 0x80);
        v.o.Op(kVFill, {-1, -1, 642, 386});
    }
    Window(v, 96, 96, 448, 160);
    const int32_t y = (d.type == 1 ? 0x90 : 0xb0) + (d.title ? 0x10 : 0);
    Color(v, kWhite);
    if (d.title) v.o.Text(kVText, *d.title, {320 - (v.t.Width(*d.title) >> 1), 0x70});
    DrawStringMultiLine(v, d.text, 320, y, 0x12, 0x1b0);
    if (d.widget) v.o.Op(kVWidgetDraw, {});
    if (d.type != 1) v.o.Op(kVCell, {0x95, 491, (v.s.ticks >> 2 & 2) ^ 0xe3, 9, 0, -1});  // the tap mark
}

// DrawMemberInfoSub with its own copy of the code (the file page's member rows).
void DrawMemberInfoSub2(View &v, const uint8_t *member, int32_t anm, int32_t x, int32_t y) { DrawMemberInfoSub(v, member, anm, x, y); }

}  // namespace ffd::game::menucls
