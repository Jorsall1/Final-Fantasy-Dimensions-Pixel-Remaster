// menu_view_pages.cpp -- the view model of the Job, Equip, Help, name input, world map and shop pages (see menu_view.h).
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: VERIFIED emu_view (tools/parity/emu_view.py: unicorn, the whole command log)

#include <algorithm>
#include <cmath>
#include <cstring>

#include "game/menu_view_impl.h"

namespace ffd::game::menucls {

using namespace view;

namespace {

constexpr int32_t kRaised = 0x4aff4aff, kLowered = static_cast<int32_t>(0xfe423affu), kLoweredEquip = static_cast<int32_t>(0xff423affu);

int32_t ListWord(View &v, size_t off) { return S32(v.c.g.list.data() + off); }  // GameClass+0x17650 + off
int32_t Half(int32_t n) { return n / 2; }
bool Master(const uint8_t *m, int32_t job) { return (m[0xbc] & 1) && S8(m + 0xc4 + job) >= 0x14; }
std::string ItemName(View &v, int32_t id) { return v.t.Record(ViewTexts::kItem, id, false); }
std::string MagicName(View &v, int32_t id) { return v.t.Record(ViewTexts::kMagic, id, false); }
std::string JobName(View &v, int32_t id) { return v.t.Record(ViewTexts::kJob, id, false); }
void SetMessage(View &v, int32_t k, std::optional<std::string> s) { v.s.message[static_cast<size_t>(k)] = std::move(s); }
int32_t ShopId(View &v, int32_t i) { return i >= 0 && i < 64 ? v.c.g.shop[5 + static_cast<size_t>(i)] : 0; }
void Scissor(View &v) { v.o.Op(kVScissor, {0, W(v, 0xbf0), 0x280, W(v, 0xbf8)}); }
void NoScissor(View &v) { v.o.Op(kVNoScissor, {}); }
int32_t Bits(float f) {
    int32_t v;
    std::memcpy(&v, &f, sizeof v);
    return v;
}
int32_t ToI(float f) {  // fcvtzs
    if (std::isnan(f)) return 0;
    return f >= 2147483648.f ? INT32_MAX : f <= -2147483648.f ? INT32_MIN : static_cast<int32_t>(f);
}

// The job page's preview (sub mode 2, +0x2c == 0): the job now -> the one picked, the stats with each.
void JobPreview(View &v, const uint8_t *member) {
    const int32_t job = member[0x34], pick = W(v, 0x370 + 4 * static_cast<size_t>(W(v, 0x28)));
    SetMessage(v, 0, JobName(v, job));
    Layout(v, 0x65);
    SetMessage(v, 1, JobName(v, pick));
    Layout(v, 0x69);
    if (Master(member, job)) {
        Color(v, kYellow);
        Layout(v, 0x68);
    } else {
        Color(v, kWhite);
        DrawLayoutDataList(v, 0x66, 0x67, 0, 0);
    }
    if (Master(member, pick)) {
        Color(v, kYellow);
        Layout(v, 0x6c);
    } else {
        Color(v, kWhite);
        v.s.value[0] = pick;
        DrawLayoutDataList(v, 0x6a, 0x6b, 0, 0);
    }
    Color(v, kWhite);
    DrawLayoutDataList(v, 0x6d, 0x73, 0, 0);
    for (int32_t k = 0; k < 7; ++k) {
        const RowMark mark(v, kRowStat, k);
        const int32_t y = P(v, 0x6d + k, 3), now = W(v, 0x308 + 4 * static_cast<size_t>(k)), then = W(v, 0x33c + 4 * static_cast<size_t>(k));
        v.s.value[0] = now;
        v.s.value[1] = then;
        Color(v, kWhite);
        Layout(v, 0x74, 0, y);
        if (now != then) Color(v, now < then ? kRaised : kLowered);
        Icon(v, now < then ? 0x84 : now > then ? 0x85 : 0x83, P(v, 0x75, 2), y, 0xa);
        Layout(v, 0x76, 0, y);
    }
}

// The jobs, four / four / five in a line.
void JobGrid(View &v, const uint8_t *member) {
    static constexpr int32_t kLine[3][2] = {{66, 162}, {66, 219}, {2, 276}};  // 0x319fb4
    for (int32_t i = 0; i < W(v, 0x3c0); ++i) {
        if (i > 12) continue;
        const int32_t line = i < 4 ? 0 : i < 8 ? 1 : 2;
        const int32_t x = kLine[line][0] + 127 * (i - 4 * line), y = kLine[line][1], cy = y + 0x1c;
        const int32_t job = W(v, 0x370 + 4 * static_cast<size_t>(i));
        const RowMark mark(v, kRowJob, i);
        Border(v, x, y, 0x7f, 0x39);
        v.o.Op(kVAnm, {Anm(v, 8 + i), x + 0x1e, cy});
        if (Master(member, job)) {
            Icon(v, 0x87, x + 0x50, cy, 0x12);
        } else if (!(Job(v, job)[0x91] & 1)) {
            DrawString(v, "--/--", x + 0x53, cy, 0x12);
        } else {
            const int32_t lv = S8(member + 0xc4 + job), top = S8(member + 0xd8 + job);
            Color(v, lv >= top ? kGrey : kWhite);
            DrawString(v, Num(lv), x + 0x4c, cy, 0x14);
            Color(v, kWhite);
            DrawString(v, "/", x + 0x50, cy, 0x11);
            Color(v, top < 0x14 ? kCyan : kGrey);
            DrawString(v, Num(top), x + 0x70, cy, 0x14);
        }
        if (Sub(v) == 1 && i == W(v, 0x28)) DrawCursor(v, x - 8, y + 0xc, 0, 0xff, true);
    }
}

// What each level of the job gives (sub mode 2, +0x2c == 1).
void JobLevelList(View &v, const uint8_t *member, int32_t job, int32_t lv) {
    Scissor(v);
    const uint8_t *r = Job(v, job);
    for (int32_t k = 0; k < 6; ++k) {
        const int32_t scroll = W(v, 0xbe4), line = W(v, 0xbf4), n = k + Div(scroll, line);
        if (n > 0x13) break;
        const RowMark mark(v, kRowLevel, n);
        std::string text = v.t.Raw(0x68);
        if (W(v, 0x6c8) > n) {
            text = v.t.Raw(0x6f);
            const int32_t kind = r[0x54 + n], id = S16(r + 0x68 + 2 * n);
            if (kind == 1) text = v.t.Record(ViewTexts::kPassive, id, false);
            else if (kind == 2) text = MagicName(v, id);
            else if (kind == 3 && id == 1) text = v.t.Raw(0x12);
        }
        const int32_t y = 0x20 * k + Partial(scroll, line);
        v.s.value[0] = n + 1;
        SetMessage(v, 0, text);
        Color(v, lv < n ? kGrey : kWhite);
        DrawLayoutDataList(v, 0x7c, 0x7d, 0, y);
        Layout(v, 0x7e, 0, y);
        if (lv > n) {
            Color(v, kYellow);
            Layout(v, 0x82, 0, y);
        } else {
            v.s.value[0] = n == lv ? S16(member + 0xec + 2 * job) : 0;
            v.s.value[1] = S16(r + 0x2c + 2 * n);
            DrawLayoutDataList(v, 0x7f, 0x81, 0, y);
        }
    }
    NoScissor(v);
    DrawScrollCursor(v);
}

}  // namespace

void DrawJob(View &v) {
    const int32_t slot = W(v, 0x38), dx = W(v, 0xbd4);
    const uint8_t *member = PartyMember(v, slot);
    Background(v);
    Layout(v, 0x41, dx);
    Layout(v, 0x42);
    if (Sub(v) == 2) DrawLayoutDataList(v, 0x196, 0x197, 0, 0);
    else Layout(v, 0x44);
    WidgetLayer(v);
    v.s.member = member;
    Color(v, kWhite);
    Color(v, kWhite);
    Layout(v, 0x47);
    DrawLayoutDataList(v, 0x48, 0x49, dx, 0);
    Layout(v, 0x4e, dx);
    const bool changes = member[0xbc] & 1;
    if (Master(member, member[0x34])) {
        Color(v, kYellow);
        Layout(v, 0x53, dx);
    } else {
        Color(v, kWhite);
        DrawLayoutDataList(v, 0x4f, 0x52, dx, 0);
        Color(v, kWhite);
        DrawLayoutDataList(v, 0x54, 0x57, dx, 0);
    }
    v.s.anm[0] = Anm(v, W(v, 0x54 + 4 * static_cast<size_t>(slot)));
    Layout(v, 0x58, dx);
    v.s.value[0] = S32(Job(v, member[0x34]) + 0x18);
    Layout(v, 0x59, dx);
    if (changes) {
        Color(v, kCyan);
        DrawLayoutDataList(v, 0x4c, 0x4d, dx, 0);
    }
    const int32_t sub = Sub(v);
    if (sub == 2) {
        Color(v, kWhite);
        if (W(v, 0x2c) == 0) JobPreview(v, member);
    }
    const int32_t job = changes ? W(v, 0x370 + 4 * static_cast<size_t>(W(v, 0x28))) : member[0x34];
    const int32_t lv = Job(v, job)[0x91] & 1 ? S8(member + 0xc4 + job) : 0;
    Color(v, kWhite);
    if (sub == 0) {
        SetMessage(v, 0, v.t.Raw(0x6a + W(v, 0x24)));
        SetMessage(v, 1, v.t.Raw(0x6c + W(v, 0x24)));
        Layout(v, 0x198);
    } else {
        SetMessage(v, 0, JobName(v, job));
        SetMessage(v, 1, v.t.Record(ViewTexts::kJob, job, true));
        DrawLayoutDataList(v, 0x5b, 0x5c, 0, 0);
        v.s.value[0] = job;
        if (Master(member, job)) {
            Color(v, kYellow);
            Layout(v, 0x63);
        } else {
            Color(v, kWhite);
            DrawLayoutDataList(v, 0x5d, 0x62, 0, 0);
        }
        Color(v, kWhite);
        Layout(v, 0x5a);
        v.s.value[0] = S32(Job(v, job) + 0x18);
        Layout(v, 0x64);
    }
    if (sub < 2 || sub == 10) {
        DrawLR(v, 0x41, false);
        if (changes) {
            JobGrid(v, member);
        } else {
            Color(v, kWhite);
            Layout(v, 0x7b);
        }
    } else if (sub == 2 && W(v, 0x2c) == 1) {
        JobLevelList(v, member, job, lv);
    } else if (sub == 2 && W(v, 0x2c) == 0) {
        v.s.anm[0] = Anm(v, 22);
        v.s.anm[1] = Anm(v, 8 + W(v, 0x28));
        DrawLayoutDataList(v, 0x77, 0x78, 0, 0);
    }
    if (Sub(v) == 0) {  // Change / Ability over the dimmed jobs
        const Box b = Rect(v, 0x44);
        Color(v, 0x80);
        v.o.Op(kVFill, {b.x, b.y, b.w, b.h});
        Layout(v, 0x43);
        WidgetLayer(v);
        Border(v, Rect(v, 0x45));
        Border(v, Rect(v, 0x46));
        Color(v, changes ? kWhite : kGrey);
        DrawLayoutDataList(v, 0x45, 0x46, 0, 0);
        const int32_t at = W(v, 0x24) + 0x45;
        const RowMark mark(v, kRowButton, W(v, 0x24));
        DrawCursor(v, P(v, at, 2), P(v, at, 3) + Half(P(v, at, 7)) - 0x10, 0, 0xff, true);
    }
    DrawPlayerIconList(v);
}

namespace {

// The text a sort order shows (g_EquipSortMessageList: three for each part).
std::string SortMessage(View &v) {
    static constexpr int32_t kMessage[15] = {64, 65, 69, 64, 65, 69, 67, 68, 69, 67, 68, 69, 67, 68, 69};
    const int32_t i = 3 * W(v, 0x2c) + W(v, 0x2d4);
    return System(v, i >= 0 && i < 15 ? kMessage[i] : 0);
}

// The five parts and what is worn.
void EquipParts(View &v, const uint8_t *member) {
    const uint8_t *r = v.c.g.roster[static_cast<size_t>(std::clamp(S8(member + 0x30), 0, ability::kRosterSize - 1))].data();
    // A two-handed weapon (item +0x26 bit 0; bit 1 without the two-hand passive +0x12c bit 1) greys the other hand.
    const auto two_hands = [&](int32_t part) {
        const int32_t item = S16(r + 0x4e + 2 * part);
        if (item == 0) return false;
        const int32_t f = Item(v, item)[0x26];
        return (f & 1) || ((r[0x12c] & 2) && (f & 2));
    };
    for (int32_t k = 0; k < 5; ++k) {
        const RowMark mark(v, kRowEquip, k);
        Border(v, P(v, 0xa2, 2) + 0x5a, P(v, 0xa2, 3) + 2 + 0x2c * k, 0xdc, 0x2c);
        const bool off = (S32(r + 0x58) >> k & 1) || (k < 2 && two_hands(1 - k));
        Color(v, off ? kGrey : kWhite);
        SetMessage(v, 0, v.t.Raw(k < 2 && two_hands(k) ? 0x49 : 0x4a + k));
        Layout(v, 0xaa + k);
        if (const int32_t item = S16(member + 0x4e + 2 * k)) {
            v.s.value[0] = item;
            Layout(v, 0xbe, 0, 0x2c * k);
        }
    }
}

// The stats with the item under the cursor beside the ones now.
void EquipCompare(View &v) {
    for (int32_t id = 0xbf; id <= 0xc8; ++id) {
        const RowMark mark(v, kRowStat, id - 0xbf);
        const int32_t dx = P(v, id, 2) - P(v, 0xbf, 2), dy = P(v, id, 3) - P(v, 0xbf, 3);
        const size_t k = 4 * static_cast<size_t>(P(v, id, 1));
        const int32_t now = W(v, 0x308 + k), then = W(v, 0x33c + k);
        Icon(v, now < then ? 0x84 : now > then ? 0x85 : 0x83, P(v, 0xc9, 2) + dx, P(v, 0xc9, 3) + dy, 9);
        Color(v, now < then ? kRaised : now > then ? kLoweredEquip : kWhite);
        v.s.value[0] = then;
        Font(v, 14);
        Layout(v, 0xcc, dx, dy);
        Font(v, 16);
    }
}

// The bag's items for the part (GameClass+0x17650's list).
void EquipRows(View &v, const Box &b, bool picking) {
    for (int32_t i = 0; i <= v.s.extra_rows + 5; ++i) {
        const int32_t scroll = W(v, 0xbe4), line = W(v, 0xbf4), at = i + Div(scroll, line);
        if (at >= ListWord(v, 4)) continue;
        const RowMark mark(v, kRowItem, at);
        const int32_t y = b.y + Half(line) + line * i + Partial(scroll, line);
        const bool on = IsListSelect(v.c.g, at);
        Color(v, on ? kWhite : kGrey);
        std::string text;
        if (const int32_t id = v.c.g.ListItem(at)) {
            if (const int32_t icon = KindIcon(Item(v, id)[0x10])) Icon(v, icon + !on, b.x + 0x1f, y, 0x11);
            DrawString(v, Num(BagCount(v, id)), b.x + 0xfc, y, 0x14);
            text = ItemName(v, id);
        } else if (ListWord(v, 0) != 4) {
            text = v.t.Raw(0x71);
        }
        DrawString(v, text, b.x + 0x37, y, 0x11);
    }
    if (picking) {
        const int32_t line = W(v, 0xbf4);
        const RowMark mark(v, kRowItem, ListWord(v, 0xc));
        DrawCursor(v, b.x - 1, b.y + Half(line) + ListWord(v, 0xc) * line - W(v, 0xbe4) - 0x10, 0, 0xff, true);
    }
}

}  // namespace

void DrawEquip(View &v) {
    const int32_t slot = W(v, 0x38), dx = W(v, 0xbd4), sub = Sub(v);
    const uint8_t *member = PartyMember(v, slot);
    v.s.member = member;
    Background(v);
    Layout(v, 0xa4, dx);
    Layout(v, 0xa5);
    Layout(v, 0xa2);
    Layout(v, 0xa3);
    WidgetLayer(v);
    v.s.anm[0] = Anm(v, W(v, 0x54 + 4 * static_cast<size_t>(slot)));
    Color(v, kWhite);
    Layout(v, 0xa6);
    DrawLayoutDataList(v, 0xaf, 0xb1, dx, 0);
    Font(v, 14);
    DrawLayoutDataList(v, 0xb2, 0xbb, dx, 0);
    Font(v, 16);
    if (const int32_t f = member[0x12c]; f & 6) Layout(v, f & 2 ? 0xbc : 0xbd, dx);
    EquipParts(v, member);
    Color(v, kWhite);
    Font(v, 14);
    DrawLayoutDataList(v, 0xbf, 0xc8, dx, 0);
    Font(v, 16);

    const bool parts = sub == 1 || sub == 10, picking = sub == 2 || sub == 11;  // (10 / 11: the sort order)
    std::string help;
    if (parts || picking) {
        const RowMark mark(v, kRowEquip, W(v, 0x2c));
        const int32_t step = P(v, 0xab, 3) - P(v, 0xaa, 3), y = W(v, 0x2c) * step + P(v, 0xbe, 3) - 8;
        DrawCursor(v, P(v, 0xbe, 2) - 0x20, y, 0, parts ? 0xff : 0x40 | (W(v, 0x18) & 1) << 7, parts);
    }
    if (picking && IsListSelect(v.c.g, W(v, 0x30))) EquipCompare(v);
    if (sub == 1) {
        const int32_t id = GetPartyMemberIDList(v.c.g, slot);
        const int32_t item = S16(v.c.g.roster[static_cast<size_t>(std::clamp(id, 0, ability::kRosterSize - 1))].data() + 0x4e + 2 * W(v, 0x2c));
        if (item) help = v.t.Record(ViewTexts::kItem, item, true);
    } else if (sub == 2) {
        if (const int32_t item = v.c.g.ListItem(W(v, 0x30))) help = v.t.Record(ViewTexts::kItem, item, true);
    } else if (parts || picking) {
        help = SortMessage(v);
    }

    const Box b = Rect(v, 0xa3);
    Scissor(v);
    if (parts || picking) EquipRows(v, b, picking);
    for (int32_t k = 0; k <= v.s.extra_rows + 5; ++k) {
        const int32_t line = W(v, 0xbf4);
        Border(v, b.x + 2, b.y + 2 + line * k + Partial(W(v, 0xbe4), line), 0x114, line);
    }
    if (!picking) v.o.Op(kVGfxFill, {0x7f, b.x + 2, b.y + 2, 0x114, W(v, 0xbf4) * (v.s.extra_rows + 5)});
    NoScissor(v);
    if (!help.empty()) {
        Color(v, kWhite);
        Font(v, 14);
        SetMessage(v, 0, help);
        Layout(v, 0xcd);
        Font(v, 16);
    }
    if (sub != 2 && !(v.c.menu.g4deb0 & 2)) DrawLR(v, 0xa4, false);
    DrawPlayerIconList(v);
}

void DrawHelp(View &v) {
    const uint32_t level = static_cast<uint32_t>(W(v, 0x888));
    if (level < 2) DrawHelpColumn(v);
    else if (level == 2) DrawHelpPage(v);
}

void DrawHelpColumn(View &v) {
    Background(v);
    Layout(v, 0x179);
    Color(v, kWhite);
    WidgetLayer(v);
    Layout(v, 0x17a);
    Scissor(v);
    const Box b = Rect(v, 0x179);
    for (int32_t i = 0; i < 8; ++i) {
        const int32_t scroll = W(v, 0xbe4), line = W(v, 0xbf4), column = i + Div(scroll, line), y = 0x2c * i + Partial(scroll, line);
        const RowMark mark(v, kRowItem, column);
        const std::optional<std::string> title = v.t.HelpTitle(column);
        Border(v, b.x + 2, b.y + 2 + y, 0x24c, 0x2c);
        SetMessage(v, 0, title);
        Color(v, kWhite);
        Layout(v, 0x17b, 0x20, y + 8);
        if (column == W(v, 0x890)) Layout(v, 0x17c, 0, y);
    }
    NoScissor(v);
}

void DrawHelpPage(View &v) {
    Background(v);
    Layout(v, 0x179);
    Color(v, kWhite);
    WidgetLayer(v);
    const int32_t column = W(v, 0x890);
    SetMessage(v, 0, v.t.HelpTitle(column));
    Layout(v, 0x17e);
    const bool small = column == v.s.small_help;
    if (small) Font(v, 12);
    Scissor(v);
    const int32_t line = W(v, 0xbf4), n = Div(W(v, 0xbf8), line);
    for (int32_t i = 0; i <= n + 1; ++i) {
        if (i >= W(v, 0xbe8)) continue;
        const RowMark mark(v, kRowHelp, i);
        const int32_t scroll = W(v, 0xbe4);
        SetMessage(v, 0, v.t.HelpLine(column, 0, i + Div(scroll, line)));
        Layout(v, 0x17f, 0x20, 4 + 0x18 * i + Partial(scroll, line));
    }
    NoScissor(v);
    if (small) Font(v, 16);
}

// The Config page: its records, the hand's row +0x28 and the help of the button under a finger or the hand: the twelve rows
// {first, last choice, its message, the row's button} @ 0x319fcc; the button becomes the lit one.
// PARITY: VERIFIED MenuClass::DrawConfig @ 0x40f1d0..0x40f4ac (MenuWidget::Draw / DrawWidget leaves); emu_view
void DrawConfig(View &v) {
    struct Row {
        int32_t lo, hi, message, button;
    };
    static constexpr Row kRows[12] = {{465, 465, 514, 423}, {466, 466, 515, 424}, {436, 438, 516, 425}, {439, 440, 166, 426},
                                      {441, 442, 162, 427}, {443, 444, 165, 428}, {445, 450, 163, 429}, {451, 456, 164, 430},
                                      {461, 462, 517, 431}, {463, 464, 518, 432}, {433, 433, 167, 433}, {434, 434, 168, 434}};
    Background(v);
    DrawLayoutDataList(v, 0x19a, 0x19b, 0, 0);
    WidgetLayer(v);
    Color(v, kWhite);
    Layout(v, static_cast<int32_t>(static_cast<uint32_t>(W(v, 0x28)) + 0x19cu));
    if (W(v, 0xc20) == 0) return;  // (the MenuWidget)
    v.o.Op(kVWidgetDraw, {});
    auto &buttons = v.c.menu.config_button;
    const auto at = [&](int32_t id) -> Menu::ConfigButton & { return buttons[static_cast<size_t>(id - 0x1a7)]; };
    int32_t lit = -1, message = -1;
    for (const Row &r : kRows)
        if (at(r.button).on && at(r.button).b4) lit = r.button, message = r.message;
    const int32_t active = v.c.menu.config_active;
    for (const Row &r : kRows) {
        if (active < 0) break;
        if ((active < r.lo || active > r.hi) && active != r.button) continue;
        if (!at(r.button).on || lit == r.button) continue;
        for (auto &b : buttons)
            if (b.on) b.b4 = 0;
        at(r.button).b4 = 1;
        message = r.message;
    }
    if (message < 0) return;
    Color(v, kWhite);
    SetMessage(v, 0, System(v, message));
    Layout(v, 0x1a1);
}

void DrawNameInput(View &v) {
    Background(v);
    Layout(v, 0x15b);
    Color(v, kWhite);
    SetMessage(v, 0, v.s.name_prompt);
    DrawLayoutDataList(v, 0x15d, 0x15e, 0, 0);
    Layout(v, 0x161);
    v.s.anm[0] = Anm(v, 0);
    Layout(v, 0x15f);
    const Box b = Rect(v, 0x160);
    v.o.Op(kVFill, {b.x, b.y + b.h, b.w, 1});
    const uint8_t *p = M(v).data() + 0x5b0;  // the name so far
    v.o.Text(kVGfxText, std::string(p, std::find(p, p + 0x38, 0)), {b.x, b.y + Half(b.h), 0x11});
    WidgetLayer(v);
}

void DrawWorldMap(View &v) {
    ViewWorld &h = *v.world;
    const WorldMap &w = h.World();
    int32_t iw = 0, ih = 0;
    if (h.Picture(&iw, &ih)) {
        const float sx = 384.f / static_cast<float>(iw) * w.zoom[0], sy = 384.f / static_cast<float>(ih) * w.zoom[1];
        v.o.Op(kVScissor, {0, 0, 0x180, 0x180});
        v.o.Op(kVMapPicture, {Bits(w.pos[0] + 0.f), Bits(w.pos[1] + 0.f), Bits(sx), Bits(sy), iw, ih});
        int32_t pick = -1;
        if (w.list && w.lf8 >= 0 && w.lf8 < static_cast<int32_t>(w.rows.size())) pick = w.rows[static_cast<size_t>(w.lf8)];
        // A cell's place: 18 pixels of border around the map's cells.
        const float cw = static_cast<float>(iw - 0x24) / static_cast<float>(w.map[0]);
        const float ch = static_cast<float>(ih - 0x24) / static_cast<float>(w.map[1]);
        const auto px = [&](int32_t x) { return std::fma(std::fma(static_cast<float>(x), cw, 18.f), sx, w.pos[0]); };
        const auto py = [&](int32_t y) { return std::fma(std::fma(static_cast<float>(y), ch, 18.f), sy, w.pos[1]); };
        const uint8_t *k = h.Constants();
        const auto color = [k](int32_t kind) {
            const uint8_t *c = k + 0xbf + 3 * kind;
            return static_cast<int32_t>(static_cast<uint32_t>(c[0]) << 24 | static_cast<uint32_t>(c[1]) << 16 |
                                        static_cast<uint32_t>(c[2]) << 8 | 0xffu);
        };
        const int32_t kind = w.tab == 0 ? 2 : w.tab == 1 ? 3 : -1;
        bool picked = false;
        for (int32_t i = 0; i < w.count; ++i) {
            const Place &p = w.places[static_cast<size_t>(i)];
            if (!(p.on & 0xff) || p.kind != kind) continue;
            if (i == pick) {
                picked = true;
                continue;
            }
            const RowMark mark(v, kRowPlace, i);
            v.o.Op(kVGfxFill, {color(kind), ToI(px(p.x)), ToI(py(p.y)), ToI(w.zoom[0] + w.zoom[0]), ToI(w.zoom[1] + w.zoom[1])});
        }
        const int32_t t = v.s.ticks / 6 % 4;
        if (t < 2)  // the ship and the airship (their flags and charas)
            for (int32_t i = 1; i <= 2; ++i) {
                int32_t x = 0, y = 0;
                if (!k[0x128 + i] || !h.Flag(k[0x126] + i) || !h.CharaCell(k[0x127] + i, &x, &y)) continue;
                const RowMark mark(v, kRowMark, i);
                v.o.Op(kVIconAt, {i == 1 ? 167 : 166, Bits(px(x)), Bits(py(y)), 0x22, 0, 0xff, kTint});
            }
        if (t <= 2) {
            int32_t x = 0, y = 0;
            h.PlayerCell(&x, &y);
            const RowMark mark(v, kRowMark, 0);
            v.o.Op(kVIconAt, {0xa5, Bits(px(x)), Bits(py(y)), 0x22, 0, 0xff, kTint});
        }
        if (picked) {
            const Place &p = w.places[static_cast<size_t>(pick)];
            const float x = px(p.x), y = py(p.y);
            const RowMark mark(v, kRowPlace, pick);
            if (v.s.ticks / 8 % 4 <= 2)
                v.o.Op(kVGfxFill, {color(p.kind), ToI(x - 2.f), ToI(y - 2.f), ToI(w.zoom[0] + w.zoom[0] + 4.f),
                                   ToI(w.zoom[1] + w.zoom[1] + 4.f)});
            v.o.Op(kVIconAnime, {1, v.s.ticks, Bits(x), Bits(y), 9, 0, 0xff, kTint});
        }
        NoScissor(v);
    }
    Window(v, 0x184, 0x2c, 0xfc, 0x124);
    v.o.Op(kVMapWidget, {0});
    v.o.Op(kVMapWidget, {1});
}

// --- The shop -----------------------------------------------------------------------------------------------------------

void DrawShopTitles(View &v) {
    const int32_t sub = Sub(v), side = W(v, 0x20);
    const bool open = sub == 0 || sub == 6;  // (the lists: both words are lit)
    Color(v, kWhite);
    const Box t = Rect(v, 0x14f), b = Rect(v, 0x151);
    {
        const RowMark mark(v, kRowTitle, 0);
        DrawString(v, v.t.Story(v.c.g.shop[2]), t.x + Half(t.w), t.y + 6, 0xa);
    }
    const int32_t y = b.y + Half(b.h);
    for (int32_t i = 0; i < 2; ++i) {
        const RowMark mark(v, kRowButton, i);
        const bool dim = !open && side != i;
        Color(v, dim || (i == 1 && M(v)[0x300] == 0) ? kGrey : kWhite);
        DrawString(v, v.t.Raw(0xc8 + i), b.x + 0x75 + 0xe7 * i, y, 0x12);
    }
}

void DrawShopTopMessage(View &v) { Color(v, kWhite); }

void DrawShopTopMoney(View &v) {
    const Box b = Rect(v, 0x152);
    const int32_t y = b.y + Half(b.h);
    const RowMark mark(v, kRowTitle, 1);
    Color(v, kWhite);
    Font(v, 14);
    DrawString(v, v.t.Raw(0x74), b.x + 0xc, y, 0x11);
    DrawString(v, Num(GetMoney(v.c.g)), b.x + 0x9a, y, 0x14);
    Font(v, 16);
}

void DrawShopTopCursor(View &v) {
    const Box b = Rect(v, 0x151);
    const RowMark mark(v, kRowButton, W(v, 0x20));
    DrawCursor(v, W(v, 0x20) * 0xe7 + b.x + 4, b.y + Half(b.h) - 0x10, 0, W(v, 0x18) & 1 ? 0x40 : 0xc0, false);
}

void DrawShopChara(View &v) {
    static constexpr int32_t kBob[4] = {0, 1, 2, 2};  // 0x6f9a0
    const Box b = Rect(v, 0x154);
    const int32_t n = v.c.menu.active_party_count;
    if (n < 1) return;
    const int32_t step = Div(b.h - 6, 2 * n), bob = kBob[W(v, 0x18) % 8 / 2 & 3];
    for (int32_t i = 0; i < n; ++i) {
        if (GetPartyMemberIDList(v.c.g, i) == -1) continue;
        const RowMark mark(v, kRowMember, i);
        const int32_t y = b.y + step + 2 * step * i;
        v.o.Op(kVAnm, {Anm(v, W(v, 0x54 + 4 * static_cast<size_t>(i))), b.x + 0x20, y + 5});
        switch (W(v, 0x2dc + 4 * static_cast<size_t>(i))) {  // worn, better, worse, the same
            case 1: Icon(v, 0xaa, b.x + 0x34, y + 2, 9); break;
            case 2: Icon(v, 0x93, b.x + 0x34, y - bob - 4, 9); break;
            case 3: Icon(v, 0x94, b.x + 0x34, y + bob + 8, 9); break;
            case 4: Icon(v, 0x92, b.x + 0x34, y, 9); break;
            default: break;
        }
    }
}

void DrawShopItemBuy(View &v) {
    const Box b = Rect(v, 0x153);
    const int32_t scroll = W(v, 0xbe4), line = W(v, 0xbf4), first = Div(scroll, line), dy = Partial(scroll, line);
    Scissor(v);
    for (int32_t i = 0; i < 6; ++i) Border(v, b.x + 2, b.y + 2 + 0x2c * i + dy, 0x1ec, 0x2c);
    for (int32_t i = 0; i < 6 && i < v.c.g.shop[1]; ++i) {
        const int32_t id = ShopId(v, i + first), y = b.y + dy + 0x10 + 0x2c * i;
        const RowMark mark(v, kRowItem, i + first);
        std::string name;
        int32_t icon = 0, price = 0;
        if (v.c.g.shop[0] != 0) {
            const uint8_t *r = Magic(v, id);
            Color(v, IsLearnMagicGlobal(v.c.g, id) ? kGrey : kWhite);
            name = MagicName(v, id), icon = 0x68 + 2 * r[0x10], price = S32(r + 0x14);
        } else {
            const uint8_t *r = Item(v, id);
            Color(v, kWhite);
            name = ItemName(v, id), icon = KindIcon(r[0x10]), price = S32(r + 0x14);
        }
        DrawString(v, name, b.x + 0x3e, y, 9);
        if (icon) Icon(v, icon, b.x + 0x26, y, 9);
        DrawString(v, Num(price), b.x + 0x1d0, y, 0xc);
        if (i + first == W(v, 0x24)) DrawCursor(v, b.x + 2, y - 8, 0, 0xff, true);
    }
    NoScissor(v);
}

void DrawShopItemInfo(View &v) {
    const Box b = Rect(v, 0x156);
    const int32_t sub = Sub(v), cur = W(v, 0x24);
    const RowMark mark(v, kRowHelp, 0);
    Font(v, 14);
    if (v.c.g.shop[0] != 0 && !(sub >= 6 && sub <= 8)) {
        if (const int32_t id = ShopId(v, cur)) {
            const uint8_t *r = Magic(v, id);
            const int32_t x = b.x + b.w - 0x98, school = r[0x10];
            Color(v, kWhite);
            std::string label, cost;
            if (school >= 1 && school <= 3) {
                label = v.t.Raw(0x87 + school) + v.t.Raw(0x1f7) + v.t.Raw(0xe6 + r[0x11]);
                DrawString(v, label, x, b.y + 3, 9);
            }
            Color(v, kWhite);
            if (r[0x18] == 1 || r[0x18] == 2) label = v.t.Raw(0x8a + r[0x18]), cost = Num(r[0x19]);  // (else the school's text again)
            DrawString(v, label, x, b.y + 0x15, 9);
            DrawString(v, cost, b.x + b.w - 0x10, b.y + 0x15, 0xc);
            DrawStringMultiLine(v, v.t.Record(ViewTexts::kMagic, id, true), b.x + 0xa, b.y + 0x14, 0x11, b.w - 0xa8);
        }
    } else {
        const int32_t id = static_cast<uint32_t>(sub) < 6 ? ShopId(v, cur) : v.c.g.ListItem(cur);
        Color(v, kWhite);
        DrawStringMultiLine(v, v.t.Record(ViewTexts::kItem, id, true), b.x + 0xc, b.y + Half(b.h), 0x11, -1);
    }
    Font(v, 16);
}

namespace {

// "Owned n" (and "Worn n" above it) at the right of the help window.
void ShopOwned(View &v, int32_t owned, bool wearable, int32_t worn) {
    const Box b = Rect(v, 0x156);
    const int32_t right = b.x + b.w, y = b.y + Half(b.h) + (wearable ? 7 : 0);
    const int32_t x = right - std::max(v.t.GfxWidth(v.t.Raw(0xcc)), v.t.GfxWidth(v.t.Raw(0xd1))) - 0x29;
    {
        const RowMark mark(v, kRowAmount, 0);
        DrawString(v, v.t.Raw(0xcc), x, y, 0x11);
        DrawString(v, Num(owned), right - 9, y, 0x14);
    }
    if (wearable) {
        const RowMark mark(v, kRowAmount, 1);
        DrawString(v, v.t.Raw(0xd1), x, y - 0x12, 0x11);
        DrawString(v, Num(worn), right - 9, y - 0x12, 0x14);
    }
    Font(v, 16);
}

}  // namespace

void DrawShopItemEtcRightBuy(View &v) {
    if (v.c.g.shop[0] == 1) return;
    const int32_t id = W(v, 0x2c);
    Color(v, kWhite);
    Font(v, 14);
    ShopOwned(v, id == -1 ? 0 : BagCount(v, id), M(v)[0x302] != 0, W(v, 0x2fc));
}

void DrawShopItemEtcRightSeal(View &v) {
    const int32_t id = W(v, 0x2c), kind = Item(v, id)[0x10];
    const int32_t price = GetItemSealPrice(Item(v, id));
    Color(v, kWhite);
    Font(v, 14);
    const Box b = Rect(v, 0x158);
    const int32_t y = b.y + Half(b.h);
    {
        const RowMark mark(v, kRowAmount, 2);
        DrawString(v, v.t.Raw(0xcf), b.x + 5, y, 0x11);
        DrawString(v, Num(price), b.x + b.w - 5, y, 0x14);
    }
    const bool wearable = kind != 0xf && kind >= 1 && kind <= 0x17;
    int32_t worn = 0;
    if (wearable)
        for (int32_t p = 0; p < 8; ++p) {
            const int32_t m = GetPartyMemberIDList(v.c.g, p);
            if (m == -1) continue;
            for (int32_t k = 0; k < 5; ++k) worn += S16(v.c.g.roster[static_cast<size_t>(m)].data() + 0x4e + 2 * k) == id;
        }
    ShopOwned(v, id == -1 ? 0 : BagCount(v, id), wearable, worn);
}

void DrawShopItemCount(View &v) {
    const int32_t id = W(v, 0x2c), dx = Sub(v) == 7 || Sub(v) == 8 ? -0x60 : 0;
    const RowMark mark(v, kRowAmount, 3);
    if (const int32_t icon = KindIcon(Item(v, id)[0x10])) Icon(v, icon, dx + 0xcc, 0xa4, 9);
    Color(v, kWhite);
    DrawString(v, ItemName(v, id), dx + 0xe4, 0xa4, 9);
    Color(v, kWhite);
    DrawString(v, v.t.Raw(0xd0), dx + 0x1d8, 0xa4, 9);
    DrawString(v, Num(W(v, 0x28)), dx + 0x200, 0xa4, 0xc);
    Color(v, kWhite);
    DrawString(v, Num(W(v, 0x30)), dx + 0x1f0, 0xe8, 0xc);
    DrawString(v, v.t.Raw(0xcb), dx + 0x1f0, 0xe8, 9);
}

void DrawShopItemConfirm(View &v) {
    const int32_t id = W(v, 0x2c);
    const RowMark mark(v, kRowAmount, 3);
    Icon(v, 0x68 + 2 * Magic(v, id)[0x10], 0xcc, 0xa4, 9);
    Color(v, kWhite);
    DrawString(v, MagicName(v, id), 0xe4, 0xa4, 9);
    Color(v, kWhite);
    DrawString(v, Num(W(v, 0x30)), 0x1f0, 0xe8, 0xc);
    DrawString(v, v.t.Raw(0xcb), 0x1f0, 0xe8, 9);
}

void DrawShopItemSeal(View &v) {
    const Box b = Rect(v, 0x157);
    Scissor(v);
    const int32_t cols = W(v, 0xbfc);
    if (cols >= 0)
        for (int32_t i = 0; i <= cols * 6; ++i) {
            const int32_t scroll = W(v, 0xbe4), line = W(v, 0xbf4), r = Div(i, cols);
            const int32_t x = b.x + 0x120 + 0x126 * (i - cols * r), y = b.y + 2 + line * r + Partial(scroll, line);
            const int32_t at = cols * Div(scroll, line) + i;
            const RowMark mark(v, kRowItem, at);
            Border(v, x - 0x11e, y, 0x126, 0x2c);
            if (at >= ListWord(v, 4)) continue;
            std::string name;
            int32_t count = 0;
            if (const int32_t id = v.c.g.ListItem(at); (ListWord(v, 0) & ~1) == 4 && id) name = ItemName(v, id), count = BagCount(v, id);
            const bool on = IsListSelect(v.c.g, at);
            if (const int32_t icon = S16(v.c.g.list.data() + 0xa1c + 2 * at)) Icon(v, icon + !on, x - 0xff, y + 0x10, 9);
            Color(v, on ? kWhite : kGrey);
            DrawString(v, name, x - 0xe6, y + 0x10, 9);
            if (count != -1) DrawString(v, Num(count), x, y + 0x10, 0xc);
            if (at == ListWord(v, 8)) DrawCursor(v, x - 0x11e, y + 8, 0, 0xff, true);
        }
    NoScissor(v);
}

void DrawShop(View &v) {
    v.o.Op(kVShopBack, {});
    DrawShopTopMessage(v);
    DrawShopTopMoney(v);
    DrawShopTopCursor(v);
    switch (Sub(v)) {
        case 0:
            DrawShopChara(v);
            DrawShopItemBuy(v);
            DrawShopItemInfo(v);
            DrawShopItemEtcRightBuy(v);
            break;
        case 2: case 4:
            DrawShopChara(v);
            DrawShopItemCount(v);
            DrawShopItemInfo(v);
            DrawShopItemEtcRightBuy(v);
            break;
        case 3: case 5:
            DrawShopChara(v);
            DrawShopItemConfirm(v);
            DrawShopItemInfo(v);
            break;
        case 6:
            DrawShopItemSeal(v);
            DrawShopItemInfo(v);
            DrawShopItemEtcRightSeal(v);
            break;
        case 7: case 8:
            DrawShopItemCount(v);
            DrawShopItemInfo(v);
            DrawShopItemEtcRightSeal(v);
            break;
        default: break;
    }
    if (M(v)[0x303]) DrawItemDetail(v, W(v, 0x304));
}

}  // namespace ffd::game::menucls
