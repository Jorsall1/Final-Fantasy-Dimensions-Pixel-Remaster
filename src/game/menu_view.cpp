// menu_view.cpp -- see menu_view.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: VERIFIED emu_view (tools/parity/emu_view.py: unicorn, the whole command log)

#include "game/menu_view.h"

#include <algorithm>
#include <cstdio>

#include "game/menu_page.h"
#include "game/menu_view_impl.h"

namespace ffd::game::menucls {

bool g_view_canary = false;
bool g_cursor_canary = false;

namespace view {

constexpr size_t kRecord = 14;

int32_t S32(const uint8_t *p) { return ability::S32(p); }
int32_t S16(const uint8_t *p) { return ability::S16(p); }
int32_t S8(const uint8_t *p) { return static_cast<int8_t>(*p); }
int32_t Div(int32_t a, int32_t b) { return b == 0 ? 0 : b == -1 ? static_cast<int32_t>(0u - static_cast<uint32_t>(a)) : a / b; }
// What is left of the scroll's last whole row: n / d * d - n.
int32_t Partial(int32_t n, int32_t d) { return Div(n, d) * d - n; }
std::string Num(int32_t v) { return std::to_string(v); }

int32_t P(const View &v, int32_t id, int32_t k) { return GetLayoutDataParam(v.s, id, k); }
Box Rect(const View &v, int32_t id) { return {P(v, id, 2), P(v, id, 3), P(v, id, 6), P(v, id, 7)}; }

Image &M(View &v) { return v.c.menu.m; }
int32_t W(View &v, size_t off) { return I32(v.c.menu.m, off); }
int32_t Sub(View &v) { return W(v, 0x40); }
int32_t Anm(View &v, int32_t i) { return W(v, 0x748 + 8 * static_cast<size_t>(i)); }
void Color(View &v, int32_t c) { v.o.Op(kVColor, {c}); }
void Font(View &v, int32_t n) {
    if (v.t.HasFont()) v.o.Op(kVFont, {n});
}
void Message(View &v, const std::string &s) { v.s.message[0] = s; }
std::string System(View &v, int32_t n) { return v.t.System(n, v.s.value[0]); }
void Background(View &v) { v.o.Op(kVBackground, {}); }
void WidgetLayer(View &v) { v.o.Op(kVWidget, {}); }
void Border(View &v, int32_t x, int32_t y, int32_t w, int32_t h, int32_t lit, int32_t style) {
    v.o.Op(kVBorder, {x, y, w, h, 0xff, lit, style, 0});
}
void Border(View &v, const Box &b) { Border(v, b.x, b.y, b.w, b.h); }
void Window(View &v, int32_t x, int32_t y, int32_t w, int32_t h) { v.o.Op(kVWindow, {x, y, w, h, 0xff}); }
void Icon(View &v, int32_t icon, int32_t x, int32_t y, int32_t anchor) {
    v.o.Op(kVIcon, {icon, x, y, anchor, 0, 0xff, kTint});
}
void Cell(View &v, int32_t cell, int32_t x, int32_t y, int32_t flip = 0, int32_t color = -1) {
    v.o.Op(kVCell, {cell, x, y, 9, flip, color});
}
void Layout(View &v, int32_t id, int32_t dx, int32_t dy) { DrawLayoutData(v, id, dx, dy); }
int32_t Blink(View &v) { return 0x40 | (W(v, 0x18) & 1) << 7; }

const uint8_t *Rec(const std::vector<uint8_t> &t, size_t size, int32_t id) {  // (no bounds check in the original)
    static const std::array<uint8_t, 0x98> kZero{};
    const int64_t at = static_cast<int64_t>(id) * static_cast<int64_t>(size);
    return at >= 0 && at + static_cast<int64_t>(size) <= static_cast<int64_t>(t.size()) ? t.data() + at : kZero.data();
}
const uint8_t *Job(View &v, int32_t id) { return Rec(v.c.g.t->jobs, 0x98, id); }
const uint8_t *Passive(View &v, int32_t id) { return Rec(v.c.g.t->passive, 0x30, id); }
const uint8_t *Item(View &v, int32_t id) { return Rec(v.c.g.t->items, 0x60, id); }
const uint8_t *Magic(View &v, int32_t id) { return Rec(v.c.g.t->magic, 0x58, id); }
int32_t BagId(View &v, int32_t i) {  // [GameClass+0x25340][i]
    return i >= 0 && i < ability::kMaxItems ? v.c.g.item_order[static_cast<size_t>(i)] : 0;
}
int32_t BagCount(View &v, int32_t id) {  // [GameClass+0x25338][id]
    return id >= 0 && id < ability::kMaxItems ? v.c.g.item_count[static_cast<size_t>(id)] : 0;
}
int32_t Memory(View &v, int32_t k) { return v.c.g.fixed_stats[static_cast<size_t>(k)]; }
const uint8_t *PartyMember(View &v, int32_t slot) {  // GetPartyMemberData
    if (static_cast<uint32_t>(slot) > 7) return nullptr;
    const int32_t id = GetPartyMemberIDList(v.c.g, slot);
    return id >= 0 && id < ability::kRosterSize ? v.c.g.roster[static_cast<size_t>(id)].data() : nullptr;
}
int32_t SelectId(View &v, int32_t i) {  // GameClass+0x2152c + 4 i: the select list
    const int64_t at = 4 + 4 * static_cast<int64_t>(i);
    return at >= 0 && at + 4 <= static_cast<int64_t>(v.c.g.select_list.size()) ? S32(&v.c.g.select_list[static_cast<size_t>(at)]) : 0;
}
int32_t Command(View &v, int32_t i) {  // [GameClass+0x34440][i]
    return i >= 0 && i < 256 ? v.c.menu.cmd_list[static_cast<size_t>(i)] : 0;
}

// The item kinds' icons ([GOT 0x45cb60], 25 bytes).
int32_t KindIcon(int32_t kind) {
    static constexpr uint8_t kIcon[25] = {58, 60, 62, 64, 66, 68, 70, 72, 74, 76, 78, 80, 82,
                                          84, 86, 88, 90, 92, 94, 96, 98, 100, 102, 104, 110};
    return kind >= 0 && kind < 25 ? kIcon[kind] : 0;
}

// A member's animation: 9 down, 3 weak (HP under an eighth), 0 standing.
int32_t HealthAnime(const uint8_t *m) {
    const int32_t hp = S32(m + 0x118);
    if (hp == 0 || (m[0x120] & 0x80)) return 9;
    return hp > S32(m + 0x1f0) / 8 ? 0 : 3;
}
int32_t HpColor(const uint8_t *m) {
    const int32_t hp = S32(m + 0x118);
    return hp == 0 ? kRed : hp <= S32(m + 0x1f0) / 8 ? kOrange : kWhite;
}
bool JobLevels(View &v, int32_t job) { return Job(v, job)[0x91] & 1; }

struct Status {
    int32_t bit, cell;
};
constexpr Status kStatus[6] = {{1, 52}, {4, 53}, {8, 54}, {16, 55}, {32, 56}, {64, 57}};  // 0x319cf0

// 3 2 1 0, four ticks each.
int32_t CursorBob(int32_t ticks) { return 3 - (g_cursor_canary ? 0 : ticks % 16 / 4); }

}  // namespace view

using namespace view;

int32_t GetLayoutDataParam(const ViewState &s, int32_t id, int32_t k) {
    if (id < 0 || !s.layout || s.layout->size() < 2) return -1;
    const std::vector<uint8_t> &d = *s.layout;
    const int32_t n = static_cast<int8_t>(d[0]) * 256 | d[1];
    const size_t at = 2 + kRecord * static_cast<size_t>(id);
    if (n <= id || static_cast<uint32_t>(k) > 8 || at + kRecord > d.size()) return -1;
    const uint8_t *r = d.data() + at;
    const auto be = [r](size_t o) { return static_cast<int32_t>(static_cast<int8_t>(r[o])) * 256 | r[o + 1]; };
    switch (k) {
        case 0: return r[0];
        case 1: return be(1);
        case 2: return be(3);
        case 3: return be(5);
        case 4: return r[7];
        case 5: return r[8];
        case 6: return be(9);
        case 7: return be(11);
        default: return r[13];
    }
}

// GameClass::DrawString (its two overloads): bits 1 / 2 centre / right by the text's width, 4 / 5 middle / bottom by the font size.
void DrawString(View &v, const std::string &s, int32_t x, int32_t y, int32_t anchor) {
    if (anchor & 2) x -= v.t.Width(s) >> 1;
    else if (anchor & 4) x -= v.t.Width(s);
    if (anchor & 0x10) y -= v.t.FontSize() / 2;
    else if (anchor & 0x20) y -= v.t.FontSize();
    v.o.Text(kVText, s, {x, y});
}

void DrawStringMultiLine(View &v, const std::string &s, int32_t x, int32_t y, int32_t anchor, int32_t w) {
    if (!v.t.HasFont()) return;
    int32_t tw = 0, th = 0;
    const std::vector<std::string> lines = v.t.Wrap(s, w, &tw, &th);
    if (lines.empty()) return;
    if (anchor & 0x10) y -= th >> 1;
    else if (anchor & 0x20) y -= th;
    const int32_t step = static_cast<int32_t>(v.t.LineSize()) + 2;
    for (size_t i = 0; i < lines.size(); ++i)
        DrawString(v, lines[i], x, step * static_cast<int32_t>(i) + y, 8 | (anchor & 7));
}

void DrawPlayTime(View &v, int32_t seconds, int32_t x, int32_t y, bool colon) {
    const int32_t t = std::min(seconds, 0x57e3f);
    char buf[16];
    std::snprintf(buf, sizeof buf, "%02d", t / 60 % 60);
    x -= v.t.Width(buf);
    v.o.Text(kVText, buf, {x, y});
    const std::string c = v.t.Raw(4);
    if ((v.s.ticks & 0xc) || colon) v.o.Text(kVText, c, {x - v.t.Width(c), y});
    const std::string h = Num(t / 3600);
    v.o.Text(kVText, h, {x - (v.t.Width(c) + v.t.Width(h)), y});
}

void DrawCursor(View &v, int32_t x, int32_t y, int32_t flip, int32_t alpha, bool bob) {
    DrawCursor(v, bob ? x + CursorBob(v.s.ticks) : x, y, flip, alpha);
}
void DrawCursor(View &v, int32_t x, int32_t y, int32_t flip, int32_t alpha) {
    Cell(v, 0, x, y, flip, static_cast<int32_t>(static_cast<uint32_t>(alpha) | 0xffffff00u));
}
void DrawCursor(View &v, int32_t x, int32_t y, bool bob) { Cell(v, 0, bob ? x + CursorBob(v.s.ticks) : x, y); }
void DrawCursor(View &v, int32_t x, int32_t y) { Cell(v, 0, x, y); }
void DrawMoveCursor(View &v, int32_t x, int32_t y, int32_t ticks) { Cell(v, 0, x + CursorBob(ticks), y); }

void DrawLayoutCursor(View &v, int32_t n, int32_t x, int32_t y) {
    static constexpr int32_t kCell[5] = {0, 6, 4, 8, 10};  // the hand; up, down, left, right
    if (n == 0) Cell(v, 0, x + CursorBob(v.s.ticks), y);
    else if (static_cast<uint32_t>(n) <= 4) Cell(v, kCell[n] | (v.s.ticks >> 3 & 1), x, y);
}

// The sprite overloads (no caller in 1.2.0): image 8's 16 x 16 cell at u = 0x28, stepping 2 / 0 every 8 ticks.
void DrawCursorSpr(View &v, int32_t x, int32_t y, int32_t a, int32_t b, int32_t c, bool bob) {
    if (bob) x += static_cast<int32_t>(2u & ~(static_cast<uint32_t>(v.s.ticks) >> 2));
    DrawCursorSpr(v, x, y, a, b, c);
}
void DrawCursorSpr(View &v, int32_t x, int32_t y, int32_t a, int32_t b, int32_t c) {
    v.o.Op(kVSprite, {1, x, y, 8, 0x28, 0x10, 0x10, a, b, c});
}
void DrawCursorSpr(View &v, int32_t x, int32_t y, int32_t a, bool bob) { DrawCursorSpr(v, x, y, a, 0, 0xff, bob); }
void DrawCursorSpr(View &v, int32_t x, int32_t y, int32_t a) { DrawCursorSpr(v, x, y, a, 0, 0xff); }

void DrawLayoutData(View &v, int32_t id, int32_t dx, int32_t dy) {
    if (P(v, id, 0) < 0) return;
    const uint8_t *r = v.s.layout->data() + 2 + kRecord * static_cast<size_t>(id);
    const int32_t arg = P(v, id, 1), flags = r[13], anchor = flags & 0x3f;
    const int32_t w = r[9] << 8 | r[10], h = P(v, id, 7);
    int32_t x = (r[3] << 8 | r[4]) + dx, y = P(v, id, 3) + dy;  // (x and w unsigned here)
    if ((flags & 7) == 2) x += w >> 1;
    else if ((flags & 7) == 4) x += w;
    if ((flags & 0x38) == 0x10) y += h / 2;
    else if ((flags & 0x38) == 0x20) y += h;
    if (g_view_canary && (flags & 7) == 4) ++x;
    v.o.Layout(id);
    const auto text = [&](const std::string &s) {
        if (flags & 0x40) DrawStringMultiLine(v, s, x, y, anchor, w);
        else DrawString(v, s, x, y, anchor);
    };
    const auto value = [&] { return v.s.value[static_cast<size_t>(arg & 15)]; };
    switch (r[0]) {
        case 1: text(v.t.Raw(arg)); break;
        case 2: v.o.Op(kVImage, {arg, x, y, w, h, r[7], r[8]}); break;
        case 3: v.o.Op(kVWindow, {x, y, w, h, 0xff}); break;
        case 4:
            if (const auto &m = v.s.message[static_cast<size_t>(arg & 15)]) text(*m);
            break;
        case 5: text(v.t.Member(v.s.member, v.s.value[0], arg)); break;
        case 6:
            if (const int32_t a = v.s.anm[static_cast<size_t>(arg & 7)]) v.o.Op(kVAnm, {a, x, y});
            break;
        case 7: DrawPlayTime(v, value(), x, y, !(flags & 0x80)); break;
        case 8: DrawString(v, Num(value()), x, y, anchor); break;
        case 9: v.o.Op(kVLayoutCursor, {arg, x, y}); break;
        case 10:
            for (int32_t bit = 0, at = x; bit < 22; ++bit)
                if (static_cast<uint32_t>(value()) >> bit & 1) {
                    Cell(v, 0x3c + 2 * bit, at, y);
                    at += 16;
                }
            break;
        case 11: {
            const int32_t item = value();
            if (item < 1) break;
            // (an id past the table: GetItemData's NULL, read by the original)
            const int32_t kind = Item(v, item)[0x10];
            if (kind != 0x19) Cell(v, KindIcon(kind), x, y);
            v.o.Text(kVText, v.t.Record(ViewTexts::kItem, item, false), {x + 0x18, y - v.t.FontSize() / 2 + 8});
            break;
        }
        case 12: text(Num(W(v, (arg < 13 ? 0x308u : 0x33cu) + 4 * static_cast<size_t>(arg % 13)))); break;
        case 13: {
            static constexpr int32_t kPart[4][4] = {{136, 48, 29, 8}, {168, 48, 23, 8}, {128, 0, 8, 8}, {160, 40, 29, 8}};  // 0x319bfc
            const int32_t *q = kPart[arg & 3];
            v.o.Op(kVImage, {1, x, y, q[2], q[3], q[0], q[1]});
            break;
        }
        default: break;
    }
    v.o.Layout(-1);
}

void DrawLayoutDataList(View &v, int32_t from, int32_t to, int32_t dx, int32_t dy) {
    for (int32_t i = from; i <= to; ++i) DrawLayoutData(v, i, dx, dy);
}

void DrawMemberInfoSub(View &v, const uint8_t *member, int32_t anm, int32_t x, int32_t y) {
    v.s.member = member;
    const int32_t tx = x + 0x1e;
    Color(v, kWhite);
    for (int32_t i = 0x17; i <= 0x1a; ++i) Layout(v, i, tx, y);
    Color(v, kWhite);
    Layout(v, 0x1b, tx, y);
    Color(v, HpColor(member));
    Layout(v, 0x1c, tx, y);
    for (int32_t i = 0x1d; i <= 0x22; ++i) {
        Color(v, kWhite);
        Layout(v, i, tx, y);
    }
    v.o.Op(kVSetAnime, {anm, HealthAnime(member)});
    v.s.anm[0] = anm;
    Layout(v, 0x23, x, y);
    for (int32_t i = 0; i < 6; ++i)
        if (S32(member + 0x120) & kStatus[i].bit)
            Cell(v, kStatus[i].cell, ((i % 3 * 16 - 0x70) & 0xf0) + x, i / 3 * 22 + y + 8);
}

void DrawMemberInfo(View &v, const uint8_t *member, int32_t anm, int32_t x, int32_t y, int32_t kind) {
    v.s.member = member;
    Color(v, kWhite);
    for (int32_t i = 1; i <= 4; ++i) Layout(v, i, x, y);
    if (kind == 0) {
        Color(v, kWhite);
        Layout(v, 5, x, y);
        Color(v, HpColor(member));
        Layout(v, 6, x, y);
        for (int32_t i = 7; i <= 12; ++i) {
            Color(v, kWhite);
            Layout(v, i, x, y);
        }
    } else if (kind == 1) {
        const bool master = CheckJobMaster(member, member[0x34]);
        for (int32_t i = 0xd; i < 0x16; ++i) {
            if (i >= 0xe && i <= 0x10 && master) continue;
            if (i == 0x11 && !master) continue;
            Color(v, i == 0x11 ? kYellow : kWhite);
            Layout(v, i, x, y);
        }
    }
    if (anm) {
        const int32_t row = S32(member + 0x134) * 16;
        v.o.Op(kVSetAnime, {anm, HealthAnime(member)});
        v.o.Op(kVFrame, {0x99, 8, y + 8, 0x48, 0x38, 0xff, kTint});
        v.o.Op(kVFrame, {0x1c, 9 + row, y + 9, 0x36, 0x36, 0xff, kTint});
        v.s.anm[0] = anm;
        Layout(v, 0x16, row, y);
    }
    for (int32_t i = 0; i < 6; ++i)
        if (S32(member + 0x120) & kStatus[i].bit) Cell(v, kStatus[i].cell, x + 0x60 + 16 * i, y + 0x30);
}

void DrawMenu(View &v) {
    const int32_t page = W(v, 0x10);
    switch (page) {
        case 0: case 7: case 9:
            DrawMainMenu(v, page);
            v.o.Op(kVItemCtrl, {0});
            break;
        case 2: DrawAbility(v); break;
        case 3: DrawItem(v); break;
        case 4: DrawMagic(v); break;
        case 6:
            DrawStatus(v, PartyMember(v, W(v, 0x38)), W(v, 0x38));
            DrawLR(v, 0xd0, false);
            break;
        case 10: Background(v); break;
        case 1: DrawJob(v); break;
        case 5: DrawEquip(v); break;
        case 8: DrawConfig(v); break;
        case 11: DrawHelp(v); break;
        case 13: DrawShop(v); break;
        case 15: DrawNameInput(v); break;
        case 16: DrawWorldMap(v); break;
        default: break;
    }
    const int32_t phase = W(v, 4), t = W(v, 8);  // the page's fade in / out
    const int32_t a = phase == 2 ? std::min(5, t) : phase == 0 ? std::max(0, 5 - t) : 0;
    if (a >= 1) v.o.Op(kVGfxFill, {a * 0x33, 0, 0, 0x280, 0x180});
}

namespace {

// The ten commands of the top page.
void MainButtons(View &v) {
    for (int32_t i = 0; i < 10; ++i) {
        bool on = W(v, 0x1c) >> i & 2;
        if (on && i >= 8) on = !v.s.no_suspend;
        if (on && i == 9) on = v.c.h.Call(kIsSaveEnabled, {}) & 1;
        const RowMark mark(v, kRowButton, i);
        Color(v, on ? kWhite : kGrey);
        Layout(v, 0x33 + i);
        Border(v, Rect(v, 0x33 + i));
    }
}

}  // namespace

void DrawMainMenu(View &v, int32_t page) {
    Background(v);
    Layout(v, 0x2a);
    const bool pick = page == 0 && Sub(v) == 1;
    const int32_t frame = page == 7 ? 0x2d : pick ? 0x2f : 0x2b;
    Layout(v, frame);
    Layout(v, frame + 1);
    WidgetLayer(v);
    if (page == 7) {
        const Box b = Rect(v, 0x2d);
        v.o.Op(kVScissor, {b.x, b.y, b.w, b.h});
        MainButtons(v);
        Color(v, 0x80);
        v.o.Op(kVFill, {b.x, b.y, b.w, b.h});
        v.o.Op(kVNoScissor, {});
        const Box q = Rect(v, 0x3e);
        if (v.s.language == 1 || v.s.language == 2) Font(v, 12);  // IsSmallFontUseLanguage
        Color(v, kGold);
        const RowMark mark(v, kRowHelp, 0);
        const std::string s = v.t.Raw(0x23);
        const int32_t tw = v.t.WidthR(s, q.w);
        DrawStringMultiLine(v, s, q.x + q.w / 2 - tw / 2, q.y + q.h / 2, 0x11, q.w);
        Font(v, 16);
        return;
    }
    if (pick) {  // "Choose a member"
        Color(v, kWhite);
        Message(v, v.t.Raw(0x17 + W(v, 0x20)));
        Layout(v, 0x31);
        return;
    }
    const int32_t blink = Blink(v);
    MainButtons(v);
    Color(v, kWhite);
    v.s.value[0] = GetMoney(v.c.g);
    DrawLayoutDataList(v, 0x25, 0x27, 0, 0);
    const std::string map = v.t.MapName(v.s.map);
    Color(v, kWhite);
    const Box q = Rect(v, 0x24);
    if (v.t.GfxWidth(map) > q.w) v.o.Text(kVGfxText, map, {q.x + q.w / 2, q.y, 0xa});
    else v.o.Text(kVGfxText, map, {q.x, q.y, 9});
    Color(v, kWhite);
    v.s.value[0] = static_cast<int32_t>(v.s.play_ms / 1000);
    Layout(v, 0x29);
    if (page != 0) return;
    const Box b = Rect(v, W(v, 0x20) + 0x33);
    const bool run = Sub(v) == 0;
    const RowMark mark(v, kRowButton, W(v, 0x20));
    DrawCursor(v, b.x - 8, b.y + b.h / 2 - 0x10, 0, run ? 0xff : blink, run);
}

void DrawPlayerIconList(View &v) {
    int32_t n = v.c.menu.active_party_count;
    for (int32_t i = n; i <= 7; ++i)
        if (GetPartyMemberIDList(v.c.g, i) != -1) n = i + 1;
    for (int32_t i = 0; i < n; ++i) {
        const int32_t x = 0x296 - 0x2c * (n - i), id = GetPartyMemberIDList(v.c.g, i);
        const bool cur = id != -1 && i == W(v, 0x38);
        Border(v, x - 0x16, 0, 0x2c, 0x18, cur, 1);
        if (id == -1) continue;
        const int32_t a = Anm(v, W(v, 0x54 + 4 * static_cast<size_t>(i)));
        v.o.Op(kVFace, {a, x, 12, id == 0xb ? 0x13 : 0x12, cur ? -1 : -0x80});
    }
}

void DrawLR(View &v, int32_t record, bool always) {
    const Box b = Rect(v, record);
    if (!always && GetMemberNum(v.c.g) < 2) return;
    const int32_t y = b.y + b.h / 2 - 8, dim = (W(v, 0x18) & 0xc) == 0;
    Icon(v, dim | 8, b.x + 2, y, 9);
    Icon(v, dim | 10, b.x + b.w - 0x12, y, 9);
}

void DrawEdge(View &v, int32_t record) { Border(v, Rect(v, record)); }
void DrawEdge(View &v, int32_t x, int32_t y, int32_t w, int32_t h, bool style) { Border(v, x, y, w, h, 0, style); }

void DrawScrollCursor(View &v) {
    const Box b = Rect(v, W(v, 0xbec));
    const int32_t x = b.x + b.w / 2 + (M(v)[0xc02] & 1 ? -0x28 : -0x10);
    if (W(v, 0xbe4) >= 1) v.o.Op(kVLayoutCursor, {1, x, b.y + 4});
    if (W(v, 0xbe4) < W(v, 0xbf4) * W(v, 0xbe8) - W(v, 0xbf8)) v.o.Op(kVLayoutCursor, {2, x, b.y + b.h - 12});
}

void DrawAbilityData(View &v, int32_t passive, int32_t x, int32_t y, int32_t color, int32_t anchor) {
    Color(v, color);
    std::string name;
    if (passive >= 0) {
        const uint8_t *r = Passive(v, passive);
        if (r[0x2a] & 1) Icon(v, 0x86, x, y, anchor);
        if (!(r[0x24] & 2)) Icon(v, r[0x10] + 0x95, x + 6, y, anchor);
        name = v.t.Record(ViewTexts::kPassive, passive, false);
    } else {
        name = v.t.Raw(9);
    }
    DrawString(v, name, x + 0x18, y, anchor);
}

int32_t DrawAbilityWindow(View &v, const uint8_t *member, int32_t x, int32_t y, int32_t sel, bool frame, bool content,
                          bool compact) {
    int32_t at = -1;
    const auto head = [&](int32_t message, int32_t h) {
        Color(v, kWhite);
        Font(v, 12);
        const RowMark mark(v, kRowTitle, message == 0x18);
        DrawString(v, v.t.Raw(message), x + 0x3d, y + h - 7, 0xa);
        if (!compact) Font(v, 16);
    };
    const int32_t n = S16(member + 0x2f4);
    if (n >= 1) {  // the job's own abilities
        const int32_t rh = compact ? 0x14 : 0x48 / n, h = rh * n + 4;
        if (frame) Window(v, x, y, 0x158, h);
        if (content) {
            head(0x1d2, h / 2);
            const int32_t half = static_cast<int8_t>(rh + (rh >> 7 & 1)) >> 1;
            for (int32_t i = 0, ry = y + 2; i < n; ++i, ry += rh) {
                const RowMark mark(v, kRowAbility, i);
                Border(v, x + 0x74, ry, 0xe2, rh, 0, compact);
                DrawAbilityData(v, S16(member + 0x2f6 + 2 * i), x + 0x80, ry + half, kGold, 0x11);
                if (i == sel) at = ry + half;
            }
        }
        y += h;
    }
    const int32_t slots = S16(member + 0x302);
    if (slots < 1) return at;
    const int32_t rh = compact ? 0x14 : 0x2a, h = rh * slots + 4;
    if (frame) Window(v, x, y, 0x158, h);
    if (!content) return at;
    head(0x18, h >> 1);
    for (int32_t k = 0; k < slots;) {
        const RowMark mark(v, kRowSlot, k);
        const int32_t id = S16(member + 0x304 + 2 * k), cost = id >= 1 ? Passive(v, id)[0x10] : 1;
        const int32_t ry = k * rh + y + 2, mid = ry + (cost * rh >> 1);
        Border(v, x + 0x74, ry, 0xe2, cost * rh, 0, compact);
        DrawAbilityData(v, id >= 1 ? id : -1, x + 0x80, mid, kWhite, 0x11);
        if (k + S16(member + 0x2f4) == sel) at = mid;
        if (cost == 0) break;  // PARITY: GLUE-ADAPTER (no passive costs 0: the original would loop for ever)
        k += cost;
    }
    return at;
}

void DrawStatus(View &v, const uint8_t *member, int32_t slot) {
    const int32_t anm = Anm(v, slot), dx = W(v, 0xbd4);
    v.s.member = member;
    v.s.anm[0] = anm;
    Background(v);
    Layout(v, 0xd0, dx);
    WidgetLayer(v);
    Color(v, kWhite);
    Message(v, System(v, W(v, 0x3ec) + 0x97));
    Layout(v, 0xd2);
    Layout(v, 0xd3, dx);
    v.o.Op(kVSetAnime, {anm, HealthAnime(member)});
    Layout(v, 0xd4, dx);
    const int32_t job = member[0x34];
    if (W(v, 0x3ec) == 0) {
        const int32_t lv = S8(member + 0xc4 + job);
        for (int32_t id = 0xd5; id <= 0x106; ++id) {
            Color(v, kWhite);
            int32_t draw = id;
            if (id == 0xdc) {
                Color(v, kCyan);
            } else if (id == 0xde) {  // the job's points: mastered, no job levels, or points / needed
                Layout(v, 0xde, dx);
                if ((member[0xbc] & 1) && lv >= 0x14) {
                    Color(v, kYellow);
                    draw = 0x107;
                } else if (!JobLevels(v, job)) {
                    draw = 0xe2;
                } else if (lv >= 0x14) {
                    Color(v, kYellow);
                    draw = 0x107;
                } else {
                    Layout(v, 0xdf, dx);
                    Layout(v, 0xe0, dx);
                    Color(v, member[0xd8 + job] == 0x14 ? kGrey : kCyan);
                    draw = 0xe1;
                }
                id = 0xe2;
            } else if (id == 0xe7 || id == 0xe8) {  // the job level
                if (!JobLevels(v, job) || lv < 1) continue;
                if (id == 0xe8) {
                    v.s.value[0] = lv;
                    Message(v, System(v, 0x5b));
                }
            } else if (id == 0xea) {
                Color(v, HpColor(member));
            } else if (id >= 0xf2 && id <= 0xfa && !(id & 1)) {  // a stat against the job's own
                const size_t k = 4 * static_cast<size_t>((id - 0xf2) / 2 + 2);
                const int32_t d = S32(member + 0x1f0 + k) - S32(member + 0x1d4 + k);
                if (d) Color(v, d > 0 ? kGreen : kRed);
            } else if (id == 0x106) {
                v.s.value[0] = S32(Job(v, job) + 0x18);
            }
            Layout(v, draw, dx);
        }
    } else if (W(v, 0x3ec) == 1) {  // the equipment, the abilities, the battle commands
        DrawLayoutDataList(v, 0x115, 0x116, dx, 0);
        Font(v, 12);
        const Box b = Rect(v, 0x115);
        const uint8_t *r = v.c.g.roster[static_cast<size_t>(std::clamp(S8(member + 0x30), 0, ability::kRosterSize - 1))].data();
        // A hand next to a two-handed weapon (item +0x26 bit 0; bit 1 without the two-hand passive +0x12c bit 1).
        const auto two_hands = [&](int32_t part) {
            const int32_t item = S16(r + 0x4e + 2 * part);
            if (item == 0) return false;
            const int32_t f = Item(v, item)[0x26];
            return (f & 1) || ((r[0x12c] & 2) && (f & 2));
        };
        for (int32_t k = 0; k < 5; ++k) {
            const RowMark mark(v, kRowEquip, k);
            Border(v, b.x + 0x74 + dx, b.y + 2 + 0x14 * k, 0xe2, 0x14, 0, 1);
            const bool off = (S32(r + 0x58) >> k & 1) || (k < 2 && two_hands(1 - k));
            Color(v, off ? kGrey : kWhite);
            Message(v, v.t.Raw(k < 2 && two_hands(k) ? 0x49 : 0x4a + k));
            Layout(v, 0x10f + k, dx);
            if (const int32_t item = S16(member + 0x4e + 2 * k)) {
                v.s.value[0] = item;
                Layout(v, 0x114, dx, 0x14 * k);
            }
        }
        Font(v, 16);
        DrawAbilityWindow(v, member, dx + b.x, b.y + b.h + 0x10, -1, true, true, true);
        const Box q = Rect(v, 0x116);
        for (int32_t y = 0x12; y != 0xee; y += 0x14) Border(v, q.x + 2 + dx, q.y + y, q.w - 4, 0x14, 0, 1);
        Color(v, kWhite);
        Font(v, 12);
        const int32_t cx = q.x + q.w / 2 + dx;
        {
            const RowMark mark(v, kRowTitle, 2);
            DrawString(v, v.t.Raw(0x5a), cx, q.y + 10, 0x12);
        }
        for (int32_t i = 0; i < S16(member + 0x412); ++i) {
            const RowMark mark(v, kRowCommand, i);
            DrawString(v, v.t.Record(ViewTexts::kCommand, S16(member + 0x414 + 2 * i), false), cx, q.y + 0x1c + 0x14 * i, 0x12);
        }
        Font(v, 16);
    }
    DrawPlayerIconList(v);
}

void DrawMenuItem(View &v, int32_t item, int32_t count, int32_t x, int32_t y, int32_t anchor) {
    if (item < 0) return;
    const uint8_t *r = Item(v, item);
    const int32_t flags = r[0x20] | r[0x21] << 8, kind = r[0x10];
    bool on = false;
    if (flags & 8) {
        on = (M(v)[0x1d] & 4) && (v.c.h.Call(kIsSaveEnabled, {}) & 1);
    } else {
        const bool locked = (flags & 2) && v.c.menu.g42d01 != 0;
        if (flags & 1) {
            const int32_t use = r[0x18];
            on = use != 0 && !locked;
            if (use == 0xd || use == 0xe) on = on && v.c.g.menu_mode == 3;
            if (use == 0xe) on = on && v.c.g.teleport_enabled;
        } else {
            on = kind <= 0x17 && kind != 0 && kind != 0xf && !locked;
        }
    }
    if (const int32_t icon = KindIcon(kind)) Icon(v, icon + !on, x + 0x1d, y, anchor);
    Color(v, on ? kWhite : kGrey);
    DrawString(v, v.t.Record(ViewTexts::kItem, item, false), x + 0x35, y, (anchor & 0x38) | 1);
    DrawString(v, Num(count), x + 0x118, y, (anchor & 0x38) | 4);  // DrawValueString
}

void DrawItemData(View &v, int32_t item, int32_t x, int32_t y) {
    if (const int32_t icon = KindIcon(Item(v, item)[0x10])) Icon(v, icon, x, y, 9);
    Color(v, kWhite);
    DrawString(v, v.t.Record(ViewTexts::kItem, item, false), x + 0x18, y, 9);
}

void DrawItemDetail(View &v, int32_t item) {
    const uint8_t *r = Item(v, item);
    const int32_t kind = r[0x10];
    Color(v, 0x80);
    v.o.Op(kVFill, {0, 0, 0x280, 0x180});
    Window(v, 0x68, 0x70, 0x1a0, 0xca);
    if (const int32_t icon = KindIcon(kind)) Icon(v, icon, 0x80, 0x80, 9);
    Color(v, kWhite);
    const RowMark mark(v, kRowHelp, 1);
    DrawString(v, v.t.Record(ViewTexts::kItem, item, false), 0x98, 0x80, 9);
    DrawString(v, v.t.Raw(0x75), 0x80, 0x9c, 9);
    int32_t n = 0;
    for (int32_t j = 0; j < 0x14; ++j) {  // who can wear it: the learnt jobs, three in a line
        const uint8_t *job = Job(v, j);
        if (!IsLearnJob(v.c.g, j) || !(job[0x91] & 2)) continue;
        Color(v, kWhite);
        const bool fits = kind != 0 && kind <= 0x17 && kind != 0xf && (static_cast<uint32_t>(S32(job + 0x18)) >> (kind - 1) & 1) &&
                          (S32(r + 0x5c) == 0 || (S32(r + 0x5c) >> j & 1));
        if (!fits) Color(v, kGrey);
        DrawString(v, v.t.Record(ViewTexts::kJob, j, false), n % 3 * 0x80 + 0x80, 0xb8 + 0x14 * (n / 3), 9);
        ++n;
    }
}

void DrawUseSelectChar(View &v, bool all) {
    if (W(v, 0xc18) == 0) return;
    const WidgetItem &it = v.c.menu.item;
    for (const int32_t e : it.b0) {
        if (e == 0) continue;
        WidgetEntry &x = v.c.menu.entry[static_cast<size_t>(e)];
        x.b8 = x.b14 && !all && it.e0 == e;
        x.b9 = x.b14 && all;
    }
    v.o.Op(kVWidgetDraw, {});
}

namespace {

// DrawItem's sub mode 6: the memory editor (the party's five stats, the item's doses).
void MemoryHead(View &v) {
    Background(v);
    DrawLayoutDataList(v, 0x168, 0x16a, 0, 0);
    Layout(v, 0x16b);
    WidgetLayer(v);
    Color(v, kWhite);
    const int32_t item = BagId(v, W(v, 0x28));
    Font(v, 14);
    Message(v, v.t.Record(ViewTexts::kItem, item, false));
    Layout(v, 0x96);
    const Box b = Rect(v, 0x98);
    const RowMark mark(v, kRowHelp, 0);
    DrawStringMultiLine(v, v.t.ParseOneLine(v.t.Record(ViewTexts::kItem, item, true)), b.x, b.y + b.h / 2, 0x11, b.w);
    Font(v, 16);
}

void MemoryRows(View &v) {
    const int32_t item = BagId(v, W(v, 0x28)), dose = S16(Item(v, item) + 0x38);
    const auto given = [&](int32_t k) { return W(v, 0x870 + 4 * static_cast<size_t>(k)); };
    const Box b = Rect(v, 0x168);
    for (int32_t k = 0, y = 0; k < 5; ++k, y += 0x32) {
        const RowMark mark(v, kRowItem, k);
        Border(v, b.x + 2, b.y + 2 + y, b.w - 4, 0x32);
        const bool full = Memory(v, k) + given(k) + dose - 0xff >= dose;
        Color(v, kWhite);
        if (given(k) >= 1) DrawString(v, v.t.Raw(0x1d8), 0x1b4, y + 0x6d, 0x12);
        if (!full) DrawString(v, v.t.Raw(7), 0x23c, y + 0x6d, 0x12);
        Color(v, full ? kGrey : kWhite);
        Message(v, System(v, 0x5c + k));
        Layout(v, 0x16d, 0, y);
        Color(v, kWhite);
        Layout(v, 0x16e, 0, y);
        Message(v, Num(std::min(given(k), 0xff - Memory(v, k))));
        Layout(v, 0x16f, 0, y);
    }
    const int32_t dx = P(v, 0x177, 2), step = P(v, 0x177, 3);
    for (int32_t k = 0, y = 0; k < 5; ++k, y += step) {
        const RowMark mark(v, kRowItem, 5 + k);
        Message(v, System(v, 0x5c + k));
        Layout(v, 0x16d, -dx, y);
        Message(v, Num(Memory(v, k)));
        Layout(v, 0x174, 0, y);
        if (given(k) == 0) continue;
        Icon(v, 0x84, P(v, 0x176, 2) + 4, P(v, 0x176, 3) + y, 10);
        Color(v, kGreen);
        Message(v, Num(std::min(Memory(v, k) + given(k), 0xff)));
        Layout(v, 0x175, 0, y);
        Color(v, kWhite);
    }
    Color(v, kWhite);
    v.s.value[0] = BagCount(v, item) - W(v, 0x884);
    Layout(v, 0x97);
}

// The bag's rows, two in a line.
void ItemRows(View &v, int32_t blink) {
    v.o.Op(kVScissor, {0, W(v, 0xbf0), 0x280, W(v, 0xbf8)});
    const Box b = Rect(v, 0x8e);
    const int32_t rh = Div(b.h - 4, v.s.extra_rows + 6), half = rh / 2, sub = Sub(v);
    const int32_t scroll = W(v, 0xbe4), line = W(v, 0xbf4);
    for (int32_t i = 0; i < v.s.extra_rows * 2 + 0xe; ++i) {
        const int32_t at = i + Div(scroll, line) * 2, x = (i & 1) * 0x126 + b.x, y = i / 2 * rh + b.y + Partial(scroll, line) + 2;
        const RowMark mark(v, kRowItem, at);
        Border(v, x + 2, y, 0x126, rh);
        if (const int32_t id = BagId(v, at); id >= 1) DrawMenuItem(v, id, BagCount(v, id), x + 2, y + half, 0x11);
        if (sub == 0xc || sub == 2) continue;
        if (sub == 1 && at == W(v, 0x2c)) DrawCursor(v, x, y + half - 0xc, 0, blink, false);
        if (at == W(v, 0x28)) DrawCursor(v, x - 2, y + half - 0x10, 0, 0xff, true);
    }
    v.o.Op(kVNoScissor, {});
}

}  // namespace

void DrawItem(View &v) {
    SetI32(M(v), 0x6cc, 0x50);
    SetI32(M(v), 0x6d0, 0x55);
    SetI32(M(v), 0x6d4, 0x53);
    Background(v);
    Color(v, kWhite);
    Layout(v, 0x92);
    const int32_t sub = Sub(v);
    const bool list = (sub >= 0 && sub <= 4) || sub == 0xc || sub == 0xd, target = sub == 5 || sub == 0xa;
    if (list || target) {
        DrawLayoutDataList(v, list ? 0x8e : 0x90, list ? 0x8f : 0x91, 0, 0);
        WidgetLayer(v);
    } else if (sub == 6) {
        MemoryHead(v);
    }
    const int32_t blink = Blink(v);
    WidgetLayer(v);
    if (list) {  // the tabs (use, sort, discard) and the bag
        Layout(v, 0x93);
        Layout(v, 0x95);
        Border(v, Rect(v, 0x93));
        Border(v, Rect(v, 0x95));
        const Box b = Rect(v, W(v, 0x2bc) + 0x93);
        const bool tabs = sub == 2 || sub == 0xc;
        DrawCursor(v, b.x, b.y + b.h / 2 - 0x10, 0, tabs ? 0xff : blink, tabs);
        ItemRows(v, blink);
    }
    if (target) DrawUseSelectChar(v, M(v)[0x2c4] & 1);
    else if (sub == 6) MemoryRows(v);
    if (sub == 2 || sub == 0xc) {
        Color(v, kWhite);
        Message(v, System(v, sub == 2 ? W(v, 0x2bc) + 0x80 : W(v, 0x2cc) + 0x3d));
        Layout(v, 0x98);
    } else if (const int32_t id = BagId(v, W(v, 0x28)); sub != 6 && id >= 1) {
        Font(v, 14);
        Color(v, kWhite);
        if (target) {
            Message(v, v.t.Record(ViewTexts::kItem, id, false));
            v.s.value[0] = BagCount(v, id);
            DrawLayoutDataList(v, 0x96, 0x97, 0, 0);
        }
        Message(v, v.t.Record(ViewTexts::kItem, id, true));
        Layout(v, 0x98);
        Font(v, 16);
    }
    if (sub == 4)
        if (const int32_t id = BagId(v, W(v, 0x28)); id >= 1) DrawItemDetail(v, id);
}

void DrawAbility(View &v) {
    const int32_t slot = W(v, 0x38), dx = W(v, 0xbd4), sub = Sub(v);
    const uint8_t *member = PartyMember(v, slot);
    Background(v);
    Layout(v, 0x86, dx);
    DrawLayoutDataList(v, 0x87, 0x88, 0, 0);
    Color(v, kWhite);
    Layout(v, 0x89);
    const int32_t own = S16(member + 0x2f4), slots = S16(member + 0x302);
    int32_t wy = 0x50;
    if (own >= 1) {
        const int32_t h = 0x48 / own * own;
        Window(v, 0, 0x50, 0x158, h + 4);
        wy = h + 0x54;
    }
    if (slots >= 1) Window(v, 0, wy, 0x158, slots * 0x2a + 4);
    WidgetLayer(v);
    const int32_t at = DrawAbilityWindow(v, member, 0, 0x50, W(v, 0x28), false, true, false);
    if (at >= 1 && sub <= 0x15) {
        const int32_t cur = W(v, 0x28);
        const RowMark mark(v, cur < own ? kRowAbility : kRowSlot, cur < own ? cur : cur - own);
        if (sub == 0 || sub == 2 || sub == 0x14) DrawCursor(v, 0x60, at - 8, 0, 0xff, true);
        else if (!(W(v, 0x18) & 1)) DrawCursor(v, 0x60, at - 8, 0, 0x40, false);
    }
    const Box b = Rect(v, 0x87);
    if ((member[0xbc] & 1) || slots >= 1) {  // what can be set
        const int32_t rows = v.s.extra_rows + 5, rh = Div(b.h - 4, rows), half = rh / 2;
        const int32_t scroll = W(v, 0xbe4), line = W(v, 0xbf4);
        v.o.Op(kVScissor, {0, W(v, 0xbf0), 0x280, W(v, 0xbf8)});
        if (rows >= 0) {
            int32_t y = b.y + 2 + Partial(scroll, line);
            for (int32_t k = -1; k == -1 || k < rows; ++k, y += rh) {
                const int32_t i = k + Div(scroll, line);
                const RowMark mark(v, kRowItem, i + 1);
                Border(v, b.x + 2, y, 0xf8, rh);
                if (W(v, 0xbe8) <= i + 1) continue;
                Color(v, kWhite);
                if (i == -1) {
                    DrawString(v, v.t.Raw(0x71), b.x + 0x26, half + y, 0x11);
                } else {
                    const int32_t id = SelectId(v, i);
                    DrawAbilityData(v, id, b.x + 0xe, half + y, ability::IsAbilitySetCheck(v.c.g, id) ? kGrey : kWhite, 0x11);
                }
            }
        }
        if (sub == 1 || sub == 0x15) {
            const RowMark mark(v, kRowItem, W(v, 0x2c));
            DrawCursor(v, b.x - 0x12, b.y + half + W(v, 0x2c) * rh - scroll - 0x10, 0, 0xff, true);
        } else {
            v.o.Op(kVGfxFill, {0x7f, b.x + 2, b.y + 2, 0xf8, rows * rh});
        }
        v.o.Op(kVNoScissor, {});
    } else {
        Color(v, kWhite);
        const RowMark mark(v, kRowHelp, 2);
        DrawStringMultiLine(v, v.t.Raw(0x2c), b.x + b.w / 2, b.y + b.h / 2, 0x12, -1);
    }
    DrawMemberInfoSub(v, PartyMember(v, slot), Anm(v, W(v, 0x54 + 4 * static_cast<size_t>(slot))), dx, 0x18);
    if (!(v.c.menu.g4deb0 & 3) && (sub == 0 || sub == 0x14)) DrawLR(v, 0x86, false);
    Font(v, 14);
    const Box q = Rect(v, 0x88);
    const RowMark mark(v, kRowHelp, 0);
    if (sub == 0x14 || sub == 0x15) {  // the sort order
        Color(v, kWhite);
        DrawString(v, v.t.Raw(W(v, 0x2d0) + 0x46), q.x + 8, q.y + q.h / 2, 0x11);
    } else {
        int32_t id = 0;
        if (sub == 0) {
            const int32_t cur = W(v, 0x28);
            id = cur < own ? S16(member + 0x2f6 + 2 * cur) : S16(member + 0x304 + 2 * (cur - own));
        } else if (sub == 1 && W(v, 0x2c) != 0) {
            id = SelectId(v, W(v, 0x2c) - 1);
        }
        Color(v, kWhite);
        std::string desc;
        if (id >= 1) {
            const uint8_t *r = Passive(v, id);
            desc = v.t.Record(ViewTexts::kPassive, id, true);
            if (!(r[0x24] & 2)) {  // "cost n" in the corner
                DrawString(v, v.t.Raw(0x72), q.w + q.x - 0x34, q.y + q.h - 0x14, 0xc);
                DrawString(v, v.t.Raw(0xe6 + r[0x10] % 10), q.w + q.x - 0x1c, q.y + q.h - 0x14, 9);
            }
        }
        DrawStringMultiLine(v, desc, q.x + 8, q.y + 8, 9, q.w - 0x10);
    }
    Font(v, 16);
    DrawPlayerIconList(v);
}

void DrawMagicHelp(View &v, int32_t magic, int32_t x, int32_t y) {
    if (magic == 0) return;
    const uint8_t *r = Magic(v, magic);
    const RowMark mark(v, kRowHelp, 0);
    Color(v, kWhite);
    Font(v, 14);
    const int32_t ty = y + 4;
    DrawString(v, v.t.Record(ViewTexts::kMagic, magic, false), x + 0xc, ty, 9);
    const int32_t school = r[0x10];
    if (school >= 1 && school <= 3) {  // "White Magic LV n"
        DrawString(v, v.t.Raw(0x87 + school) + v.t.Raw(0x1f7) + v.t.Raw(0xe6 + r[0x11]), x + 0x154, ty, 9);
    } else if (school == 0x10) {  // a fusion: what it is made of
        const uint8_t *f = nullptr;
        for (int32_t i = 0; i < v.c.g.t->fusion_count && !f; ++i)
            if (S16(&v.c.g.t->fusion[12 * static_cast<size_t>(i)]) == magic) f = &v.c.g.t->fusion[12 * static_cast<size_t>(i)];
        if (f) {
            const auto part = [&](const uint8_t *p) {
                const int32_t kind = S16(p), id = S16(p + 2);
                return kind == 1 ? v.t.Record(ViewTexts::kCommand, id, false) : kind == 2 ? v.t.Record(ViewTexts::kMagic, id, false)
                                                                                          : std::string();
            };
            Color(v, kWhite);
            DrawString(v, part(f + 4), x + 0x1b8, ty, 0xc);
            DrawString(v, v.t.Raw(7), x + 0x1cc, ty, 0xa);
            DrawString(v, part(f + 8), x + 0x1e0, ty, 9);
        }
    }
    Color(v, kWhite);
    std::string cost;
    if (r[0x18] == 1 || r[0x18] == 2) {  // MP / HP
        cost = Num(r[0x19]);
        DrawString(v, v.t.Raw(0x8a + r[0x18]), x + 0xb4, ty, 9);
    }
    DrawString(v, cost, x + 0x118, ty, 0xc);
    DrawStringMultiLine(v, v.t.Record(ViewTexts::kMagic, magic, true), x + 0xc, y + 0x16, 9, 0x23c);
    Font(v, 16);
}

namespace {

// DrawMagic: the spells of the picked command (GameClass+0x17650's list), in two or three columns.
void SpellRows(View &v) {
    const ability::GameState &g = v.c.g;
    const auto list = [&g](uint32_t off) { return S32(g.list.data() + (off - ability::GameState::kListBase)); };
    const Box b = Rect(v, 0x9b);
    Window(v, b.x, b.y, b.w, b.h);
    WidgetLayer(v);
    v.o.Op(kVScissor, {0, W(v, 0xbf0), 0x280, W(v, 0xbf8)});
    const int32_t rh = Div(b.h - 4, v.s.extra_rows + 5), half = rh / 2;
    const int32_t cols = list(0x17650) == 3 ? 3 : 2, cw = 0x24c / cols;
    const int32_t scroll = Sub(v) == 1 ? W(v, 0xbe4) : 0;
    for (int32_t k = 0; k < (v.s.extra_rows + 6) * cols; ++k) {
        const int32_t x = k % cols * cw, y = k / cols * rh + b.y, i = Div(scroll, rh) * cols + k;
        const RowMark mark(v, kRowSpell, i);
        Border(v, b.x + 2 + x, y + Partial(scroll, W(v, 0xbf4)) + 2, cw, rh);
        if (i >= list(0x17654)) continue;
        const int32_t ty = y + half + Partial(scroll, rh), id = g.ListItem(i);
        if (id != 0) {
            const int32_t icon = S16(g.list.data() + (0x1806c - 0x17650) + 2 * static_cast<size_t>(i));
            const bool on = IsListSelect(g, i);
            if (icon) Icon(v, icon + !on, x + 0x1f, ty, 0x11);
            Color(v, on ? kWhite : kGrey);
            DrawString(v, v.t.Record(ViewTexts::kMagic, id, false), x + 0x37, ty, 0x11);
        }
        if (i == list(0x17658)) DrawCursor(v, x - 1, ty - 0x10, 0, 0xff, true);
    }
    v.o.Op(kVNoScissor, {});
}

// DrawMagic's sub mode 0: the member's commands over the dimmed spells.
void CommandRows(View &v) {
    const Menu &menu = v.c.menu;
    DrawLR(v, 0x9a, false);
    const Box under = Rect(v, 0x9b), b = Rect(v, 0x9d);
    Color(v, 0x80);
    v.o.Op(kVFill, {under.x, under.y, under.w, under.h});
    Window(v, b.x, b.y, b.w, b.h);
    WidgetLayer(v);
    v.o.Op(kVScissor, {0, W(v, 0xbf0), 0x280, W(v, 0xbf8)});
    const int32_t n = menu.cmd_count, rows = v.s.extra_rows + 5, rh = Div(b.h - 4, rows), half = rh / 2;
    const int32_t scroll = W(v, 0xbe4), line = W(v, 0xbf4), top = b.y + Partial(scroll, line);
    if (rows >= 0)
        for (int32_t k = -1; k == -1 || k < rows; ++k) Border(v, b.x + 2, top + 2 + (k + 1) * rh, 0xc4, rh);
    Color(v, kWhite);
    if (rows >= 0)
        for (int32_t i = 0; i == 0 || i - 1 < rows; ++i) {
            const int32_t at = i + Div(scroll, line), y = top + half + i * rh;
            if (at >= n) break;
            const RowMark mark(v, kRowCommand, at);
            const int32_t id = Command(v, at);
            if (menu.cmd_flags[static_cast<size_t>(id & 0xff)]) Icon(v, 0x92, b.x + 0x1f, y, 0x11);
            DrawString(v, v.t.Record(ViewTexts::kCommand, id, false), b.x + 0x37, y, 0x11);
        }
    if (n >= 1) {
        const RowMark mark(v, kRowCommand, W(v, 0x28));
        DrawCursor(v, b.x - 1, b.y + half + W(v, 0x28) * rh - scroll - 0x10, 0, 0xff, true);
    }
    v.o.Op(kVNoScissor, {});
    const Box q = Rect(v, 0x9c);
    Color(v, kWhite);
    const RowMark mark(v, kRowHelp, 0);
    DrawStringMultiLine(v, v.t.Record(ViewTexts::kCommand, Command(v, W(v, 0x28)), true), q.x + 0xc, q.y + 6, 9, q.w - 0x18);
}

}  // namespace

void DrawMagic(View &v) {
    const int32_t slot = W(v, 0x38), sub = Sub(v);
    const uint8_t *member = PartyMember(v, slot);
    Background(v);
    if (sub >= 2) {
        Layout(v, 0x9a);
        Layout(v, 0x9f);
    } else {
        Layout(v, 0x9a, W(v, 0xbd4));
        Layout(v, 0x9b);
        Layout(v, 0x9c);
    }
    Color(v, kWhite);
    WidgetLayer(v);
    if (sub <= 1) {
        DrawMemberInfoSub(v, member, Anm(v, W(v, 0x54 + 4 * static_cast<size_t>(slot))), W(v, 0xbd4), 0x18);
        SpellRows(v);
    }
    std::string title;
    if (sub == 0) {
        title = v.t.Raw(0x1a);
        CommandRows(v);
    } else if (sub >= 1) {
        title = v.t.Record(ViewTexts::kCommand, Command(v, W(v, 0x28)), false);
        if (sub == 1) DrawLR(v, 0x9a, false);
        const Box b = Rect(v, sub == 1 ? 0x9c : 0x9a);
        DrawMagicHelp(v, v.c.g.ListItem(S32(v.c.g.list.data() + 8)), b.x, b.y);
        if (sub >= 2) {
            DrawUseSelectChar(v, W(v, 0x2b4) == 1);
            title += "  " + v.t.RosterName(S8(member + 0x30));
        }
    }
    const Box b = Rect(v, 0x99);
    Color(v, kWhite);
    {
        const RowMark mark(v, kRowTitle, 0);
        DrawString(v, title, b.x + 0xc, b.y + b.h / 2, 0x11);
    }
    DrawPlayerIconList(v);
}

}  // namespace ffd::game::menucls
