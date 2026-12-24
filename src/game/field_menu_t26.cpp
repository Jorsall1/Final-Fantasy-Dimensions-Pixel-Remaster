// field_menu_t26.cpp -- the field menu's pages in THE T26 STYLE (PHASE2.md section 3; Milestone 152, B2 of PHASE2.md's batches): Item,
// Magic/Skills, Ability, Job, Equipment, the formation and Status, arranged like the top page (T26, Milestone 151: field_menu.cpp DrawTop):
// one window per kind of content (the jar's box on black), plain lists, the chosen row black + yellow + the i-mode hand, portraits 1:1,
// a grey line between members. Every text, number, icon, colour and cursor comes from the verified views (game/menu_view.cpp, emu_view);
// only the places are the port's. Places in i-mode pixels on the 320 x 192 screen (t26::Paint); the windows of each page:
// (Milestone 156, TEXT ROOM AND ONE FONT: every text 6 i-mode px inside its window's frame (9 from its edge), 3 from top / bottom, lines
//  11 apart -- 9 after a line without a descender where noted --, the chosen row's yellow copy inside too; the places below are M156's.)
//   member head   0,0,320,33 (two lines: portrait, name / job / LV, HP / MP / marks)
//   help          0,145,320,47: three lines (the page's title, the help's head, the description wrapped)   [Magic, Ability]
//   Item          Use / Discard 0,0,80,44 (55: the memory editor); the description 82,0,238,44 (55); the bag 0,46,320,121 (two
//                 columns of nine rows); Back 230,169,90,23
//   Magic         head; the spells 0,35,320,108 (2 / 3 columns, 8 rows 12 apart); the help (sub 0: 0,145,187,47 + the commands
//                 189,145,131,47)
//   Ability       head; the job's abilities and the set ones 0,35,158,108; the list 160,35,160,108; the help
//   Job           head 0,0,320,44; the jobs 0,46,140,146 (one list, the verified 4 / 4 / 5 grid read row by row, 11 rows shown, scrolled to
//                 the hand); its info 142,46,178,(its lines) and the preview / levels under it to 192 (sub 0: the two commands
//                 142,46,178,35 and the help 142,83,178,109)
//   Equipment     head + the stats 0,0,320,56; the parts 0,58,170,110; the list 172,58,148,110; the help 0,170,320,22
//   formation     the eight places in two windows 0,0,159,157 / 161,0,159,157 (rows of 34); the game's help 0,159,320,33 (T106, M181)
//   Status        head 0,0,320,33 (name, the page's title); two windows 0,35,158,132 / 160,35,160,132, Equip OK 0,169,320,23 (the first
//                 page); the second page's two windows 0,35,158,157 / 160,35,160,157 (T106, M181: no key-hint box)
//   targets       (an item's / a spell's) the top page's party window 0,0,192,167 + what is used 194,0,126,192
// Canaries: FFD_T26_CANARY=yellow (game/menu_t26.cpp), pagemove (the Magic page's spells window 1 i-mode px right) -> check_pages.py fails.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: ENHANCEMENT the port's placing of the verified view model (game/menu_view.cpp, emu_view), THE T26 STYLE

#include <algorithm>
#include <utility>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#include <tuple>

#include "game/lang.h"
#include "render/lang_font.h"
#include "game/field_menu.h"
#include "game/field_menu_session.h"
#include "game/field_party.h"
#include "game/pad_list.h"
#include "game/imode_window.h"
#include "game/menu_draw.h"
#include "game/menu_place_log.h"
#include "game/menu_t26.h"
#include "game/text_room.h"

namespace ffd::game {

namespace {

namespace mc = menucls;
using Line = MenuView::Line;
using t26::Paint;

constexpr int32_t kShown = 8;  // a list's rows (StartPage's +0xbf8)
// TEXT ROOM AND ONE FONT (PHASE2.md section 3, Milestone 156): list rows 11 i-mode px apart (a descender's ink never touches the next
// line); the first row 7 below a window's top (the chosen row's yellow copy stands 1 higher: 6 free px), texts 9 from its left.
constexpr float kStep = 11.f;
constexpr int32_t kItemRows = 11;  // T103 (Milestone 181): the Item page's bag rows (two items a row) down to the bottom margin
constexpr float kRow = 12.f;  // (a list with a chosen row: its yellow copy 1 higher never touches a descender above)

render::Color C(int32_t view) { return imode::TextColor(view); }
render::Color RowC(const Line &r, size_t k) { return C(k < r.color.size() ? r.color[k] : -1); }

std::string Joined(const MenuView &v, std::initializer_list<int32_t> records) {
    std::string s;
    for (const int32_t id : records) {
        const std::string t = v.Text(id);
        if (!t.empty()) s += (s.empty() ? "" : " ") + t;
    }
    return s;
}
std::string Flat(const std::string &s) {
    std::string t = s;
    std::replace(t.begin(), t.end(), '\n', ' ');
    return t;
}
// The icons in lines from (x, y), at most `w` wide (9 i-mode px each); returns the lines used.
int Icons(const Paint &P, const std::vector<int32_t> &icons, float x, float y, float w, float step) {
    const int per = std::max(1, static_cast<int>(w / 9.f));
    for (size_t i = 0; i < icons.size(); ++i)
        P.Icon(icons[i], x + 9.f * static_cast<float>(static_cast<int>(i) % per), y + step * static_cast<float>(static_cast<int>(i) / per));
    return icons.empty() ? 0 : (static_cast<int>(icons.size()) + per - 1) / per;
}

// A list row: its icons from ax, its first text after them (chosen: black + yellow, the hand at ax - 17), the last right-aligned at rx.
void ListRow(const Paint &P, const Line &r, float ax, float y, float rx, int32_t cursor) {
    float tx = ax;
    for (const int32_t icon : r.icon) P.Icon(icon, tx, y), tx += 9.f;
    float room = rx - tx;
    if (r.text.size() > 1) P.Right(r.text.back(), rx, y, RowC(r, r.text.size() - 1)), room -= Paint::W(r.text.back()) + 7.f;  // (T60: 6 free px between texts)
    if (r.text.empty()) {
        if (cursor > 0) P.Hand(ax, y, cursor == 1 ? 0xff : cursor);
        return;
    }
    // (T105, Milestone 184: a name longer than its room -- before the row's right value and 6 free px (T60), or the row's right end -- is
    //  clipped there, the chosen row's scrolled: never over its value or the frame. FFD_T105_CANARY=rows: drawn whole)
    P.RowFit(r.text[0], tx, y, room, RowC(r, 0), cursor, ax);
}

}  // namespace

// The help window at the page's bottom, `w` wide: `lines` lines (11 apart: TEXT ROOM, M156), the texts given in order, a long one wrapped.
// PARITY: ENHANCEMENT the port's placing
void FieldMenu::T26Help(const Paint &P, int lines, const std::vector<std::pair<std::string, render::Color>> &texts, float w, float h) const {
    if (h <= 0.f) h = kStep * static_cast<float>(lines) + 11.f;
    const float y = 192.f - h;
    textroom::MayBeEmptyNext();  // (C2: the description of an empty slot / row is the verified view's blank)
    P.Box(0.f, y, w, h);
    // (T105, Milestone 181: what does not fit the window's lines is never drawn below it: the last line holds the rest as one line,
    //  clipped and scrolled -- game/text_room's one rule. FFD_T105_CANARY=wrap: the old wrap past the window)
    static const bool wrap = [] { const char *c = std::getenv("FFD_T105_CANARY"); return c && std::string(c) == "wrap"; }();
    std::vector<std::pair<std::string, render::Color>> all;
    for (const auto &[t, c] : texts)
        for (const std::string &l : Paint::Wrap(Flat(t), w - 19.f)) all.push_back({l, c});
    for (int k = 0; k < static_cast<int>(all.size()); ++k) {
        const float ly = y + 6.f + kStep * static_cast<float>(k);
        if (wrap || k < lines - 1 || static_cast<int>(all.size()) <= lines) {
            if (k == lines) std::printf("menu: help line over the window: %s\n", all[static_cast<size_t>(k)].first.c_str());
            P.Text(all[static_cast<size_t>(k)].first, 9.f, ly, all[static_cast<size_t>(k)].second);
            continue;
        }
        std::string rest;  // (the last line: everything from here, joined, in the colour of its first part)
        for (size_t j = static_cast<size_t>(k); j < all.size(); ++j) rest += (rest.empty() ? "" : " ") + all[j].first;
        P.Fit(rest, 9.f, ly, w - 19.f, all[static_cast<size_t>(k)].second);
        break;
    }
}

// T60 (Milestone 169, ENHANCEMENT layout): the member row's columns, even gaps sized from the longest texts the game shows -- a
// nine-letter name ("D. Knight", the new game's record 12; typed names have at most 6), four digits both sides of the "/", the labels
// "HP" / "MP", a two-digit level. `right`: the last column the maximum's cell may reach (its ink + shadow then end there).
//   wide (the top page's party window, the item / spell targets): name 38 | job = labels | the numbers ending at `right`; the gap after
//        the longest name = the gap between the label and the numbers.
//   narrow (the formation's 159-wide windows): "LV", the level, the label and the numbers spread on the second line with even gaps; the
//        job right-aligned at `right` (the most room after the name: the longest name (53 px) and the longest job ("White Mage", 59 px)
//        cannot stand on one line of this window with 6 free px -- 38 + 53 + 1 + 6 + 59 + 1 > 150: an open gap, PHASE2.md T60).
// FFD_TEXTROOM_CANARY=t60: the old places (job / labels 94, the current value at 149: "/" one px after a four-digit value).
// PARITY: ENHANCEMENT the port's placing (THE T26 STYLE)
FieldMenu::RowCols FieldMenu::EvenCols(float right, bool narrow) {
    const float name_end = 38.f + Paint::W("D. Knight") + 1.f, label = Paint::W("HP"), digits = std::max(Paint::W("8888"), Paint::W("----")), slash = Paint::W("/") + 1.f;
    RowCols c;
    c.slash = right - digits - slash;              // (the maximum's cell starts one "/" cell after it)
    const float nums = c.slash - digits - 1.f;     // the current value's first cell
    if (textroom::Canary("t60")) return narrow ? RowCols{88.f, 78.f, 88.f, 125.f} : RowCols{94.f, 78.f, 94.f, 151.f};
    if (!narrow) {
        c.label = c.job = std::floor((name_end + nums - label) * 0.5f);
        c.lv_r = 78.f;
        return c;
    }
    const float lv_end = 38.f + Paint::W("LV") + 1.f, gap = std::floor((nums - lv_end - 2.f * (label + 1.f)) / 3.f);
    c.lv_r = lv_end + gap + label;
    c.label = c.lv_r + 1.f + gap;
    if (lang::French()) c.label = nums - 7.f - label;  // (Milestone 222: after "Niv.99", 6 free px on both sides)
    c.job = right;
    c.job_right = true;
    return c;
}

// A member's row in THE T26 STYLE (the top page's party row, y0 its top; TEXT ROOM, M156): the portrait (1:1, its centre at (18 | 23 back
// row, y0 + 16)), name (38, y0 + 5), job (c.job, y0 + 5), LV (38, y0 + 16) and the level right-aligned at c.lv_r, HP / MP (c.label, y0 +
// 16 / 25): the current value right-aligned to the "/" at c.slash, the maximum straight after it (T60: "696/696", "1556/1556"); the status
// marks (38, y0 + 25).
// ids: the view's records of the name, job, LV, HP and MP labels (their values follow them).
// PARITY: ENHANCEMENT the port's placing (THE T26 STYLE)
void FieldMenu::T26Member(const Paint &P, const MenuView &v, const std::array<int32_t, 5> &ids, const FieldMenuMember &m, float y0,
                          const RowCols &c, bool picked, bool pic_only) const {
    const float px = StateOf(m).back_row && !T98Canary("row") ? 15.f : 10.f, scale = t26::Canary("scale") ? 0.72f : 1.f;
    const looks::Pic look = Looks(m, "menu");
    placelog::Pic(look.image, P.X(px + 8.f), P.Y(y0 + 16.f), scale);
    if (portrait_) portrait_(look.image, P.X(px + 8.f), P.Y(y0 + 16.f), scale, look.palette);  // (the 16 x 24 cell's centre)
    if (pic_only) return;
    const render::Color w = t26::White();
    const bool one_word = c.job_right && lang::French();  // (Milestone 222: "Niv.99" in the narrow window, 3 px further left with its name)
    const float nx = one_word ? 35.f : 38.f;
    if (picked) P.Chosen(v.Text(ids[0]), nx, y0 + 5.f, one_word ? nx - 1.f : -1.f);
    else P.Text(v.Text(ids[0]), nx, y0 + 5.f, w);
    if (c.job_right) P.Right(v.Text(ids[1]), c.job, y0 + 5.f, w);
    else P.Text(v.Text(ids[1]), c.job, y0 + 5.f, w);
    if (one_word) {
        P.Text(lang::Level(v.Text(ids[2]), v.Text(ids[2] + 1)), nx, y0 + 16.f, w);
    } else {
        P.Text(v.Text(ids[2]), 38.f, y0 + 16.f, w);
        P.Right(v.Text(ids[2] + 1), c.lv_r, y0 + 16.f, w);
    }
    const auto stat = [&](int32_t record, float iy) {  // its label, now, "/", the maximum
        P.Text(v.Text(record), c.label, iy, w);
        P.Right(v.Text(record + 1), c.slash - 1.f, iy, C(v.Color(record + 1)));
        P.Text(v.Text(record + 2), c.slash, iy, w);
        P.Text(v.Text(record + 3), c.slash + Paint::W("/") + 1.f, iy, w);
    };
    if (v.Find(0xd)) {  // T99 (Milestone 190): after Change, the verified DrawMemberInfo kind 1 -- JLV now / max (or "Mastered!"), AP now / next
        stat(0xd, y0 + 16.f);
        if (const MenuView::Entry *e = v.Find(0x11); e && !v.Find(0xe))  // (a mastered job: its yellow word over the value columns)
            P.Right(v.Text(0x11), c.slash + Paint::W("/") + 1.f + Paint::W("9999"), y0 + 16.f, C(e->color));
        stat(0x12, y0 + 25.f);
        static std::set<std::string> logged;
        const std::string row = v.Text(1) + ": " + v.Text(0xd) + " " + (v.Find(0xe) ? v.Text(0xe) + v.Text(0xf) + v.Text(0x10) : v.Text(0x11)) + " " +
                                v.Text(0x12) + " " + v.Text(0x13) + v.Text(0x14) + v.Text(0x15);
        if (logged.insert(row).second) std::printf("menu: t99 job rows %s\n", row.c_str());  // (block t99)
    } else {
        stat(ids[3], y0 + 16.f);
        stat(ids[4], y0 + 25.f);
    }
    float ix = nx;  // (the status marks under LV, as the top page)
    for (const int32_t icon : v.loose_icons()) DrawMenuIcon(P.game(), icon, P.X(ix), P.Y(y0 + 25.f)), ix += 9.f;
}

// The top page's party window (0,0,192,167; TEXT ROOM, M156: rows of 31, a grey line between members 2 below the row's top; T60: the
// columns of EvenCols(181, wide)): the target of an item or a spell too.
// PARITY: ENHANCEMENT the port's placing (T26's party window)
void FieldMenu::T26Party(const Paint &P, const std::vector<MenuView> &views, const std::function<bool(const FieldMenuMember &)> &picked) const {
    P.Box(0.f, 0.f, 192.f, 167.f);
    const RowCols cols = EvenCols(181.f, false);
    // T120 (5) (Milestone 186): more than five members -- the window shows five of them and scrolls with the hand (THE SCROLL RULE,
    // PHASE2.md C3 (a): moving Up keeps the row above the hand in view, Down has no margin, the ends wrap to the other end's view); a
    // blinking arrow at the window's top / bottom while members are hidden above / below (i-mode has no up / down arrow picture -- its
    // icon_all arrows 112,0 / 120,0 point left / right --: the menu's ScrollBar arrows, grey, blinking 15 ticks on / 15 off).
    // FFD_T120_CANARY=noarrow: no arrows; cap: no scroll (the first five).
    const int n = static_cast<int>(members_.size());
    int32_t hand = -1, picks = 0;
    for (int i = 0; i < n; ++i)
        if (picked(members_[static_cast<size_t>(i)])) hand = i, ++picks;
    int32_t top = 0;
    if (pages_ && n > 5 && !T120Canary("cap")) {
        int32_t &t = pages_->party_top;
        int32_t &was = pages_->party_hand;
        if (picks == 1 && hand != was) {
            t = padlist::ViewTop(t, hand, 5, n);  // (Up: the row above in view; Down: no margin -- the scroll rule, M188)
            was = hand;
        }
        t = std::clamp(t, 0, n - 5);
        top = t;
    }
    const int rows = std::min(n, 5);
    for (int r = 0; r < rows; ++r) {
        const float y0 = 2.f + 31.f * static_cast<float>(r);
        if (r > 0) P.Line(3.f, y0 + 2.f, 188.f);
        const size_t k = static_cast<size_t>(top + r);
        const FieldMenuMember &m = members_[k];
        const bool have = k < views.size();
        T26Member(P, have ? views[k] : MenuView{}, {1, 2, 3, 5, 9}, m, y0, cols, have && picked(m), !have);
    }
    const bool noarrow = T120Canary("noarrow");
    const bool up = top > 0 && !noarrow, down = top + rows < n && !noarrow;
    if (pages_) {
        static int32_t logged[3] = {-1, -1, -1};
        if (const int32_t now[3] = {top, n, hand}; !std::equal(now, now + 3, logged)) {
            std::copy(now, now + 3, logged);
            std::printf("menu: party window top %d of %d hand %d up %d down %d\n", top, n, hand, up ? 1 : 0, down ? 1 : 0);  // (block party8)
        }
    }
    if ((age_ / 15) % 2 != 0) return;
    for (int i = 0; i < 4; ++i) {  // (whole i-mode pixels: 1, 3, 5, 7 wide)
        const float fi = static_cast<float>(i);
        if (up) render::FillRect(P.X(96.f - fi), P.Y(1.f + fi), 2.f * (2.f * fi + 1.f), 2.f, menu::kGrey);
        if (down) render::FillRect(P.X(96.f - fi), P.Y(162.f - fi), 2.f * (2.f * fi + 1.f), 2.f, menu::kGrey);
    }
}

// The first shown row of the party window (T120 (5): the dimmed hand of a first pick follows the scroll).
// PARITY: ENHANCEMENT the port's placing
int32_t FieldMenu::PartyTop() const { return pages_ && members_.size() > 5 && !T120Canary("cap") ? pages_->party_top : 0; }

// The member a page is about (+0x38): the head window 0,0,320,33 (TEXT ROOM, M156: two lines) -- the portrait, name (38, 6), job, LV and
// the level; HP and MP side by side on the second line, the current value right-aligned to the "/", the maximum straight after it; the
// status marks from (218, 17). T60 (Milestone 169): the job at the party window's column (104: 12 free px after "D. Knight"), even gaps of
// 8 between the labels and four-digit values both sides of the "/" (HP 38, "/" 81; MP 118, "/" 161; LV 170, the level ending at 200).
// PARITY: ENHANCEMENT the port's placing
void FieldMenu::T26Head(const Paint &P, const MenuView &v, const std::array<int32_t, 5> &ids) const {
    P.Box(0.f, 0.f, 320.f, 33.f);
    const bool old = textroom::Canary("t60");
    for (const FieldMenuMember &m : members_) {
        if (m.slot != Word(0x38)) continue;
        T26Member(P, v, ids, m, 0.f, RowCols{}, false, true);
        const render::Color w = t26::White();
        P.Text(v.Text(ids[0]), 38.f, 6.f, w);
        P.Text(v.Text(ids[1]), old ? 94.f : 104.f, 6.f, w);
        P.Text(v.Text(ids[2]), old ? 160.f : lang::Spanish() ? 183.f : 170.f, 6.f, w);  // (PHASE4.md: after "Mago supremo")
        P.Right(v.Text(ids[2] + 1), old ? 196.f : lang::French() ? 211.f : lang::Spanish() ? 213.f : 200.f, 6.f, w);  // (Milestone 222: after "Niv.")
        const auto stat = [&](int32_t record, float lx, float sx) {
            P.Text(v.Text(record), lx, 17.f, w);
            P.Right(v.Text(record + 1), sx - 1.f, 17.f, C(v.Color(record + 1)));
            P.Text(v.Text(record + 2), sx, 17.f, w);
            P.Text(v.Text(record + 3), sx + Paint::W("/") + 1.f, 17.f, w);
        };
        stat(ids[3], 38.f, old ? 88.f : 81.f);
        stat(ids[4], old ? 128.f : 118.f, old ? 180.f : 161.f);
        float ix = 218.f;
        for (const int32_t icon : v.loose_icons()) DrawMenuIcon(P.game(), icon, P.X(ix), P.Y(17.f)), ix += 9.f;
    }
}

// The party as the target of an item or a spell: the top page's party window, the hand on the target (all: every member), and what is
// used in the window beside it (lines of the given colours, wrapped).
// PARITY: ENHANCEMENT the port's placing of DrawMemberInfo's views (THE T26 STYLE)
void FieldMenu::T26Targets(const Paint &P, bool all, int32_t slot, const std::vector<std::pair<std::string, render::Color>> &info) const {
    std::vector<MenuView> views;
    for (const FieldMenuMember &t : members_) views.push_back(RecordMember(P.game(), pages_->menu, *pages_->g, ViewSource(0), t.member, 0));
    T26Party(P, views, [&](const FieldMenuMember &t) { return all || t.slot == slot; });
    P.Box(194.f, 0.f, 126.f, 192.f);
    float y = 6.f;
    for (const auto &[t, c] : info)
        for (const std::string &l : Paint::Wrap(Flat(t), 107.f)) P.Text(l, 203.f, y, c), y += kStep;
}

// The help row of a page (kRowHelp 0): its texts before the last as one line, then the description.
static std::vector<std::pair<std::string, render::Color>> HelpTexts(const MenuView &v) {
    std::vector<std::pair<std::string, render::Color>> out;
    const Line *r = v.FindRow(mc::kRowHelp, 0);
    if (!r || r->text.empty()) return out;
    std::string head;
    for (size_t i = 0; i + 1 < r->text.size(); ++i)
        if (!r->text[i].empty()) head += (head.empty() ? "" : "  ") + r->text[i];
    if (!head.empty()) out.push_back({head, RowC(*r, 0)});
    out.push_back({r->text.back(), RowC(*r, r->text.size() - 1)});
    return out;
}

// Magic/Skills (DrawMagic's view): sub 0 the commands, 1 the spells, 2 / 3 the target.
// PARITY: ENHANCEMENT the port's placing of DrawMagic's view (THE T26 STYLE)
void FieldMenu::DrawMagicPage(GameCore &game, const MenuView &v, float ox, float oy) const {
    const Paint P(game, ox, oy, age_);
    const int32_t sub = Word(0x40);
    const Line *title = v.FindRow(mc::kRowTitle, 0);
    std::vector<std::pair<std::string, render::Color>> help;
    if (title && !title->text.empty()) help.push_back({title->text[0], RowC(*title, 0)});
    for (const auto &h : HelpTexts(v)) help.push_back(h);
    if (sub >= 2) return T26Targets(P, Word(0x2b4) == 1, Word(0x30), help);
    // (TEXT ROOM, M156: the page's title and the help's head share the help window's first line, so a two-line description still fits
    //  its three lines)
    if (help.size() >= 3) help[0].first += "   " + help[1].first, help.erase(help.begin() + 1);
    T26Head(P, v, {0x17, 0x18, 0x19, 0x1b, 0x1f});
    // The spells: the verified columns (2, or 3 for a list of levels), row by row; 8 rows 11 apart (TEXT ROOM, M156).
    const float wx = t26::Canary("pagemove") ? 1.f : 0.f;
    textroom::MayBeEmptyNext();  // (C2: a member without spells -- the verified list is empty)
    P.Box(wx, 35.f, 320.f, 108.f);
    const int32_t cols = ability::S32(pages_->g->list.data()) == 3 ? 3 : 2;
    const float cw = 312.f / static_cast<float>(cols);
    int32_t k = 0;
    for (const Line &r : v.rows()) {
        if (r.kind != mc::kRowSpell || k >= kShown * cols) continue;
        const float cx = 4.f + cw * static_cast<float>(k % cols), y = 42.f + kRow * static_cast<float>(k / cols);
        ListRow(P, r, cx + 21.f, y, cx + cw - 6.f, sub == 1 && r.cursor == 1 ? 1 : 0);
        ++k;
    }
    // The commands (one column, the verified order) beside the help while the view names them (sub 0; M156: under the spells, so the
    // spells keep their eight rows).
    const bool commands = std::any_of(v.rows().begin(), v.rows().end(), [](const Line &r) { return r.kind == mc::kRowCommand && !r.text.empty(); });
    T26Help(P, 3, help, commands ? 187.f : 320.f, 47.f);
    if (!commands) return;
    P.Box(189.f, 145.f, 131.f, 47.f);
    // C3 (Milestone 184, the pad crawler's find): a member with more than three commands (the playtester's Warrior: White / Black /
    // Summon / Battle Arts / ...) -- the window shows three, so the view follows the hand with one row of margin above and below
    // (T72 (d)'s rule: the row before the hand stays in view); the commands and their order stay the verified view's.
    // FFD_C3_CANARY=magiccmd: the first three only (tools/pad_crawl.py's "gone" fails on save_menu_1).
    std::vector<const Line *> cmds;
    for (const Line &r : v.rows())
        if (r.kind == mc::kRowCommand && !r.text.empty()) cmds.push_back(&r);
    int32_t at = 0;
    for (size_t i = 0; i < cmds.size(); ++i)
        if (cmds[i]->cursor == 1) at = static_cast<int32_t>(i);
    const int32_t n = static_cast<int32_t>(cmds.size());
    static const bool c3_canary = [] { const char *c = std::getenv("FFD_C3_CANARY"); return c && std::string(c) == "magiccmd"; }();
    // (Milestone 188: the scroll rule -- the margin on the way up only; it kept the hand on the middle row both ways)
    int32_t &cmd_top = pages_->magic_cmd_top;
    cmd_top = padlist::ViewTop(cmd_top, at, 3, n);
    const int32_t top = c3_canary ? 0 : cmd_top;
    for (int32_t i = top; i < std::min(n, top + 3); ++i) {
        const Line &r = *cmds[static_cast<size_t>(i)];
        ListRow(P, r, 214.f, 152.f + kRow * static_cast<float>(i - top), 310.f, r.cursor != 1 ? 0 : sub == 0 ? 1 : 0x80);
    }
}

// Ability (DrawAbility's view): the job's abilities and the set ones (with their titles), the list to set from, the help.
// PARITY: ENHANCEMENT the port's placing of DrawAbility's view (THE T26 STYLE)
void FieldMenu::DrawAbilityPage(GameCore &game, const MenuView &v, float ox, float oy) const {
    const Paint P(game, ox, oy, age_);
    const int32_t sub = Word(0x40);
    T26Head(P, v, {0x17, 0x18, 0x19, 0x1b, 0x1f});
    P.Right(v.Text(0x89), 310.f, 6.f, C(v.Color(0x89)));  // (the page's name)
    P.Box(0.f, 35.f, 158.f, 108.f);
    std::vector<const Line *> left;
    for (const auto &[title, kind] : {std::pair{0, mc::kRowAbility}, std::pair{1, mc::kRowSlot}}) {
        if (const Line *t = v.FindRow(mc::kRowTitle, title); t && !t->text.empty()) left.push_back(t);
        for (const Line &r : v.rows())
            if (r.kind == kind && !r.text.empty()) left.push_back(&r);
    }
    // (eight rows 11 apart; a longer list goes on in a second column: TEXT ROOM, M156)
    for (size_t i = 0; i < left.size(); ++i) {
        const Line &r = *left[i];
        const float y = 42.f + kRow * static_cast<float>(i % 8), dx = i >= 8 ? 75.f : 0.f;
        // (C2 "handover", Milestone 190: a title starts at its rows' marker column -- at the left room the hand of the row under it, 5
        //  i-mode px above that row's text, lay over the title's letters ("Ability"); FFD_C2_CANARY=title: at the left room again)
        static const bool title_canary = [] { const char *c = std::getenv("FFD_C2_CANARY"); return c && !std::strcmp(c, "title"); }();
        if (r.kind == mc::kRowTitle) P.AbilityHead(r.text[0], (title_canary ? 9.f : 25.f) + dx, y, RowC(r, 0));
        else ListRow(P, r, 25.f + dx, y, (i >= 8 || left.size() <= 8) ? 148.f : 73.f, r.cursor);
    }
    const bool list = sub == 1 || sub == 0x15;
    P.Box(160.f, 35.f, 160.f, 108.f);
    if (const Line *r = v.FindRow(mc::kRowHelp, 2)) {  // "Cannot change abilities."
        size_t i = 0;
        for (const std::string &l : Paint::Wrap(Flat(r->text[0]), 141.f)) P.Text(l, 169.f, 41.f + kStep * static_cast<float>(i++), RowC(*r, 0));
    } else {
        int32_t k = 0;
        for (const Line &r : v.rows())
            if (r.kind == mc::kRowItem && !r.text.empty() && k < kShown)
                ListRow(P, r, 185.f, 42.f + kRow * static_cast<float>(k++), 310.f, list && r.cursor == 1 ? 1 : 0);
    }
    T26Help(P, 3, HelpTexts(v), 320.f, 47.f);
}

// Item (DrawItem's view): Use / Discard, the description, the bag in two columns, Back; sub 4 who can wear an item, 6 the memory
// editor, 5 / 10 the target.
// PARITY: ENHANCEMENT the port's placing of DrawItem's view (THE T26 STYLE)
void FieldMenu::DrawItems(GameCore &game, const MenuView &v, float ox, float oy) const {
    const Paint P(game, ox, oy, age_);
    const PageSession &s = *pages_;
    const mc::Image &m = s.menu.m;
    const int32_t sub = mc::I32(m, 0x40);
    const bool held = sub == 1 && s.holding, tabs = sub == 2 || sub == 12;
    const std::string what = v.Text(0x96).empty() ? "" : v.Text(0x96) + "  x " + v.Text(0x97);
    // (T103: with the hand on the commands in sub mode 0, the command's own help -- system messages 128 / 130 / 129, as the original's
    //  tab mode (sub mode 2) shows it)
    const bool on_cmds = s.item_cmds && sub == 0;
    const std::string desc = on_cmds ? menu::Msg(game, 128 + (s.item_cmd == 0 ? 0 : s.item_cmd == 1 ? 2 : 1), "")
                                     : Flat(sub == 6 ? v.RowText(mc::kRowHelp, 0) : v.Text(0x98));
    if (sub == 5 || sub == 10) {
        std::vector<std::pair<std::string, render::Color>> info{{what, C(v.Color(0x96))}};
        if (!desc.empty()) info.push_back({desc, C(v.Color(0x98))});
        return T26Targets(P, m[0x2c4] != 0, mc::I32(m, 0x30), info);
    }
    // (TEXT ROOM, M156: the top windows as tall as three lines of the description -- four with the memory editor's item line --, the bag's
    //  nine rows 11 apart under them)
    // (T103, Milestone 181: three commands -- Use, Discard, Sort right under it (the verified tabs 0x93 / 0x95 / 0x94), 12 apart (THE T26
    //  pitch), the hand on the one chosen while the commands have the keys (PageSession::item_cmds); the windows 47 tall for their room.
    //  FFD_T103_CANARY=nosort: the Sort row left out -> block t103 fails)
    static const bool t103_nosort = [] { const char *c = std::getenv("FFD_T103_CANARY"); return c && std::string(c) == "nosort"; }();
    const bool cmds = s.item_cmds && (sub == 0 || sub == 12);
    const float th = sub == 6 ? 55.f : 47.f, bag = th + 2.f;
    P.Box(0.f, 0.f, 90.f, th);  // Use / Discard / Organize (T103: 90 wide for "Organize"'s room)
    // (the third row's word is the original's own: system message 122 "Organize", beside 121 "Use" / 123 "Discard")
    for (const auto &[record, iy, k] : {std::tuple{0x93, 7.f, 0}, std::tuple{0x95, 19.f, 1}, std::tuple{0x94, 31.f, 2}}) {
        if (record == 0x94 && t103_nosort) continue;
        const std::string word = record == 0x94 ? menu::Msg(game, 122, "Organize") : v.Text(record);
        if (word.empty()) continue;
        const bool on = mc::I32(m, 0x2bc) + 0x93 == record;
        const int32_t hand = cmds ? (s.item_cmd == k ? 1 : 0) : on && tabs ? 1 : 0;
        P.Row(word, 25.f, iy, on || cmds || record == 0x94 ? t26::White() : t26::Grey(), hand);  // (on the commands: all three choosable)
    }
    textroom::MayBeEmptyNext();  // (C2: an empty bag's row has no description -- the verified view's blank)
    P.Box(92.f, 0.f, 228.f, th);  // the description (the memory editor: the item and how many are left first)
    int k = 0;
    const int fit = sub == 6 ? 4 : 3;
    const auto line = [&](const std::string &l, const render::Color &c) {
        if (k == fit) std::printf("menu: description line over the window: %s\n", l.c_str());
        P.Text(l, 101.f, 6.f + kStep * static_cast<float>(k++), c);
    };
    if (sub == 6 && !what.empty()) line(what, C(v.Color(0x96)));
    for (const std::string &l : Paint::Wrap(desc, 209.f)) line(l, t26::White());
    textroom::MayBeEmptyNext();  // (C2: an empty bag -- the new game's)
    P.Box(0.f, bag, 320.f, 192.f - bag);  // (T103: down to the bottom margin -- no Back button, B is Back; 11 rows of the bag)
    if (sub == 4) {  // DrawItemDetail: the item, "Equippable jobs", the jobs
        if (const Line *r = v.FindRow(mc::kRowHelp, 1); r && r->text.size() >= 2) {
            P.Text(r->text[0], 9.f, bag + 6.f, RowC(*r, 0));
            P.Text(r->text[1], 9.f, bag + 6.f + kStep, RowC(*r, 1));
            for (size_t i = 2; i < r->text.size(); ++i)
                P.Text(r->text[i], 9.f + 104.f * static_cast<float>((i - 2) % 3), bag + 6.f + kStep * static_cast<float>(2 + (i - 2) / 3), RowC(*r, i));
        }
    } else if (sub == 6) {  // the memory editor: each stat, now, with the doses given, "+" the doses; then OK
        for (int32_t j = 0; j < 6; ++j) {
            const float y = bag + 7.f + kRow * static_cast<float>(j);
            const Line *now = v.FindRow(mc::kRowItem, 5 + j), *give = v.FindRow(mc::kRowItem, j);
            const int32_t cursor = j == mc::I32(m, 0x30) ? 1 : 0;
            if (j < 5 && now && give && now->text.size() >= 2 && !give->text.empty()) {
                P.Row(now->text[0], 25.f, y, RowC(*now, 0), cursor);
                P.Right(now->text[1], 80.f, y, t26::White());
                if (now->text.size() > 2) {
                    if (!now->icon.empty()) P.Icon(now->icon[0], 86.f, y);  // (the arrow)
                    P.Right(now->text[2], 115.f, y, RowC(*now, 2));
                }
                P.Right("+" + give->text.back(), 150.f, y, RowC(*give, give->text.size() - 1));
            } else if (j == 5) {
                P.Row("OK", 25.f, y, mc::I32(m, 0x884) > 0 ? t26::White() : t26::Grey(), cursor);
            }
        }
    } else {
        const int32_t places = mc::I32(m, 0x2c8);
        int32_t first = -1;
        const bool scrolls = Paint::Arrows(places, kItemRows * 2);  // (T168: the arrows' column -- the right column a little to the left)
        for (const Line &r : v.rows()) {
            if (r.kind != mc::kRowItem) continue;
            if (first < 0) first = r.index;
            const int32_t j = r.index - first;
            if (j >= kItemRows * 2 || r.index >= places) continue;
            const float cx = (scrolls ? 160.f - Paint::kArrowCol : 160.f) * static_cast<float>(j % 2), y = bag + 7.f + kRow * static_cast<float>(j / 2);
            const int32_t cursor = held ? (r.index == s.drop ? 1 : 0) : !tabs && !cmds && r.cursor == 1 ? 1 : 0;
            ListRow(P, r, cx + 25.f, y, cx + 150.f, cursor);
        }
        if (first >= 0 && scrolls) P.ListArrows(first > 0, first + kItemRows * 2 < places, bag + 7.f, bag + 7.f + kRow * static_cast<float>(kItemRows - 1));
    }
    // (T103, Milestone 181: no Back button -- B does Back; FFD_T103_CANARY=back draws it -> block t103 fails)
    if (const char *c = std::getenv("FFD_T103_CANARY"); c && std::string(c) == "back") {
        P.Box(230.f, 169.f, 90.f, 23.f);
        P.Text(menu::Msg(game, 440, "Back"), 263.f, 176.f, t26::White());
    }
}

// Status (DrawStatus's view): the first page's records by the line they stand on (two windows), the second's equipment, abilities and
// commands; Equip OK with what the job wears, and the port's hint line.
// PARITY: ENHANCEMENT the port's placing of DrawStatus's view (THE T26 STYLE; M138's i-mode look redone)
void FieldMenu::DrawStatus(GameCore &game, const MenuView &v, float ox, float oy) const {
    const Paint P(game, ox, oy, age_);
    const auto row_color = [&v](int32_t kind, int32_t index) {
        const Line *r = v.FindRow(kind, index);
        return C(r && !r->color.empty() ? r->color[0] : -1);
    };
    // (TEXT ROOM, M156: the head 33 tall, its two lines 11 apart; the windows' lines 11 apart after a descender, else 9: Paint::Step)
    P.Box(0.f, 0.f, 320.f, 33.f);
    for (const FieldMenuMember &m : members_)
        if (m.slot == Word(0x38)) {
            const float px = StateOf(m).back_row ? 15.f : 10.f;
            const looks::Pic look = Looks(m, "status");
            placelog::Pic(look.image, P.X(px + 8.f), P.Y(16.f), 1.f);
            if (portrait_) portrait_(look.image, P.X(px + 8.f), P.Y(16.f), 1.f, look.palette);
        }
    P.Text(v.Text(0xd3), 38.f, 6.f, C(v.Color(0xd3)));
    P.Text(v.Text(0xd2), 38.f, 17.f, C(v.Color(0xd2)));
    // (T106, Milestone 181: no key-hint line, the keys are the Controls page's; the second page's bottom box held only the hint, so its two
    //  windows reach the bottom margin; the first page keeps a box as tall as its Equip OK line, the windows grow down to it.
    //  FFD_T106_CANARY=status: the old hint box back)
    static const bool t106_canary = [] {
        const char *c = std::getenv("FFD_T106_CANARY");
        return c && std::string(c) == "status";
    }();
    const bool second = v.FindRow(mc::kRowEquip, 0) != nullptr;
    if (t106_canary) {
        P.Box(0.f, 35.f, 158.f, 121.f);
        P.Box(160.f, 35.f, 160.f, 121.f);
        P.Box(0.f, 158.f, 320.f, 34.f);
        P.Text("L / R: member   Left / Right: page", 9.f, 175.f, t26::Grey());
    } else {
        // (T97 (a) / C2, Milestone 190: the bottom box holds Equip OK only when its icons do not fit its line in the left window (more
        //  than 8: DrawStatus' records below); otherwise no box -- never an empty frame -- and both windows reach the bottom margin)
        bool bottom = false;
        if (!second)
            for (const auto &[id, e] : v.records())
                bottom = bottom || (id >= 0xd5 && id <= 0x107 && e.icon.size() > 8);
        if (std::getenv("FFD_T97_CANARY") && !std::strcmp(std::getenv("FFD_T97_CANARY"), "status")) bottom = !second;
        const float wh = second || !bottom ? 157.f : 132.f;
        P.Box(0.f, 35.f, 158.f, wh);
        P.Box(160.f, 35.f, 160.f, wh);
        if (bottom) P.Box(0.f, 169.f, 320.f, 23.f);
    }
    const auto row = [&](const Line &r, float lx, float y) {
        float tx = lx;
        for (const int32_t icon : r.icon) P.Icon(icon, tx, y), tx += 9.f;
        if (lang::English()) P.Text(r.text[0], tx, y, RowC(r, 0));
        else P.RowFit(r.text[0], tx, y, (lx < 160.f ? 149.f : 310.f) - tx, RowC(r, 0), 0);  // (Milestone 222: T105's rule: "Magie blanche niv. 1")
    };
    if (v.FindRow(mc::kRowEquip, 0)) {
        float y = 41.f;
        for (int32_t k = 0; k < 5; ++k) {  // the part's name, then the item's icon and name
            const Line *r = v.FindRow(mc::kRowEquip, k);
            if (!r || r->text.empty()) continue;
            P.Text(r->text[0], 9.f, y, RowC(*r, 0));
            if (!r->icon.empty()) P.Icon(r->icon[0], 54.f, y);
            if (r->text.size() > 1 && lang::English()) P.Text(r->text[1], 63.f, y, RowC(*r, 1));
            else if (r->text.size() > 1) P.RowFit(r->text[1], 63.f, y, 149.f - 63.f, RowC(*r, 1), 0);  // (Milestone 222: a longer name clipped, T105)
            y += std::max(Paint::Step(r->text[0]), r->text.size() > 1 ? Paint::Step(r->text[1]) : 0.f);
        }
        y += 4.f;
        P.Text(v.RowText(mc::kRowTitle, 2), 9.f, y, row_color(mc::kRowTitle, 2));
        y += Paint::Step(v.RowText(mc::kRowTitle, 2));
        for (int32_t i = 0; const Line *r = v.FindRow(mc::kRowCommand, i); ++i) {  // two in a line
            const bool one = lang::French() && !v.FindRow(mc::kRowCommand, 6);  // (Milestone 222: "Magie blanche": one in a line, six fit)
            row(*r, one ? 9.f : 9.f + 70.f * static_cast<float>(i % 2), y);
            if (one || i % 2 == 1 || !v.FindRow(mc::kRowCommand, i + 1)) y += kStep;
        }
        y = 41.f;
        for (const auto &[title, kind] : {std::pair{0, mc::kRowAbility}, std::pair{1, mc::kRowSlot}}) {
            const std::string t = v.RowText(mc::kRowTitle, title);
            if (t.empty()) continue;
            P.AbilityHead(t, 169.f, y, row_color(mc::kRowTitle, title));
            y += Paint::Step(t);
            for (const Line &r : v.rows())
                if (r.kind == kind && !r.text.empty()) row(r, 175.f, y), y += Paint::Step(r.text[0]);
        }
        return;
    }
    // The first page: the records by the line they stand on (two windows), a label and the values after it, right-aligned.
    struct Item {
        int32_t side, y, x, id;
    };
    std::vector<Item> items;
    for (const auto &[id, e] : v.records())
        if (id >= 0xd5 && id <= 0x107)
            items.push_back({LayoutParam(game, id, 2) >= 380, LayoutParam(game, id, 3), LayoutParam(game, id, 2), id});
    std::sort(items.begin(), items.end(), [](const Item &a, const Item &b) {
        return std::tie(a.side, a.y, a.x, a.id) < std::tie(b.side, b.y, b.x, b.id);
    });
    // (Milestone 221: in a font with full-height characters the right window's twelve lines of 11 do not fit above the Equip OK box: HP and MP
    //  stand under LV in the left one. Milestone 222: French, whose words mix letters with and without a descender, takes the same 11 a line)
    if (render::langfont::Tall() || lang::French()) {
        std::vector<int32_t> ys;
        int32_t first = -1;
        for (const Item &i : items) {
            if (!i.side && first < 0) first = i.y;
            if (i.side && (ys.empty() || ys.back() != i.y)) ys.push_back(i.y);
        }
        for (Item &i : items) {
            if (!i.side) i.y = i.y == first ? 0 : i.y + 10;
            else if (ys.size() > 1 && (i.y == ys[0] || i.y == ys[1])) i.y = i.y == ys[0] ? 1 : 2, i.side = 0;
        }
        std::sort(items.begin(), items.end(), [](const Item &a, const Item &b) { return std::tie(a.side, a.y, a.x, a.id) < std::tie(b.side, b.y, b.x, b.id); });
    }
    float cy[2] = {41.f, 41.f};
    for (size_t i = 0; i < items.size();) {
        size_t end = i + 1;
        while (end < items.size() && items[end].side == items[i].side && items[end].y == items[i].y) ++end;
        const int32_t side = items[i].side;
        const float lx = side ? 169.f : 9.f, rx = side ? 310.f : 148.f;
        if (const MenuView::Entry *e = v.Find(items[i + 1 < end ? i + 1 : i].id); e->icon.size() > 8) {  // Equip OK: the bottom window
            const float ey = t106_canary ? 164.f : 175.f;
            P.Text(v.Text(items[i].id), 9.f, ey, C(v.Color(items[i].id)));
            Icons(P, e->icon, 15.f + Paint::W(v.Text(items[i].id)), ey, 295.f - Paint::W(v.Text(items[i].id)), 10.f);
            i = end;
            continue;
        }
        float step = lang::French() ? 11.f : Paint::Step(v.Text(items[i].id));
        P.Text(v.Text(items[i].id), lx, cy[side], C(v.Color(items[i].id)));
        float right = rx;
        for (size_t k = end; k-- > i + 1;) {
            const MenuView::Entry *e = v.Find(items[k].id);
            for (size_t n = e->icon.size(); n-- > 0;) right -= 9.f, P.Icon(e->icon[n], right, cy[side]);
            const std::string t = v.Text(items[k].id);
            P.Right(t, right, cy[side], C(e->color));
            if (!t.empty()) right -= Paint::W(t) + 2.f, step = std::max(step, Paint::Step(t));
        }
        cy[side] += step;
        i = end;
    }
}

// Job (DrawJob's view): the member and the job now; the jobs (the verified 4 / 4 / 5 grid read row by row as one list); what the hand
// is on; the stats then / now or the levels; sub 0 the page's two commands.
// PARITY: ENHANCEMENT the port's placing of DrawJob's view (THE T26 STYLE)
void FieldMenu::DrawJobPage(GameCore &game, const MenuView &v, float ox, float oy) const {
    const Paint P(game, ox, oy, age_);
    const mc::Image &m = pages_->menu.m;
    const int32_t sub = mc::I32(m, 0x40);
    const render::Color w = t26::White();
    // The head (TEXT ROOM, M156: 44 tall, its three lines 11 apart).
    P.Box(0.f, 0.f, 320.f, 44.f);
    for (const FieldMenuMember &f : members_)
        if (f.slot == Word(0x38)) T26Member(P, MenuView{}, {}, f, 4.f, RowCols{}, false, true);
    P.Text(v.Text(0x48), 38.f, 6.f, w);
    P.Text(v.Text(0x49), 94.f, 6.f, w);  // (Milestone 166, TEXT ROOM: 88 -> 94 as T26Head's: a nine-letter name ran into the job)
    P.Text(Joined(v, {0x4c, 0x4d}), lang::Spanish() ? 173.f : 160.f, 6.f, C(v.Color(0x4c)));
    P.Right(v.Text(0x47), 310.f, 6.f, C(v.Color(0x47)));
    const bool master = !v.Text(0x53).empty();
    P.Text(master ? v.Text(0x53) : Joined(v, {0x4f, 0x50, 0x51, 0x52}), 38.f, 17.f, C(v.Color(master ? 0x53 : 0x4f)));
    if (!master) P.Text(Joined(v, {0x54, 0x55, 0x56, 0x57}), 160.f, 17.f, w);
    P.Text(v.Text(0x4e), 38.f, 28.f, w);
    if (const MenuView::Entry *e = v.Find(0x59)) Icons(P, e->icon, 44.f + Paint::W(v.Text(0x4e)), 28.f, 266.f - Paint::W(v.Text(0x4e)), 10.f);
    // The jobs: 11 of the 13 rows 12 apart at a time; the view scrolls to keep the hand's row (TEXT ROOM rule (4), M156).
    // (T97 (a) / C2 "empty", Milestone 190: the preview of a job change -- the verified view draws no job rows there -- has no list
    //  window either; FFD_T97_CANARY=jobbox: the empty box again)
    bool rows = false;
    for (const Line &r : v.rows()) rows = rows || r.kind == mc::kRowJob;
    static const bool jobbox = [] { const char *c = std::getenv("FFD_T97_CANARY"); return c && !std::strcmp(c, "jobbox"); }();
    if (rows || jobbox) P.Box(0.f, 46.f, 140.f, 146.f);
    // T150 (Milestone 212, ENHANCEMENT behind settings.all_jobs): with the other side's jobs the list holds up to 18; the verified
    // grid (DrawJob's JobGrid) draws its 13 cells only, so the rows past them are made here as JobGrid makes its rows (the level / the
    // top level, the master star, "--/--"; the hand on +0x28 while choosing) and the view scrolls over all of them.
    constexpr int32_t kVWhite = -1, kVGrey = static_cast<int32_t>(0x808080ffu), kVCyan = 0x00e9ffff;  // (menu_view_impl.h's view colours)
    std::vector<Line> rows_all(v.rows());
    const int32_t count = mc::I32(m, 0x3c0);
    if (count > 13 && game.assets().settings.all_jobs) {
        const ability::GameState &g = *pages_->g;
        const int32_t d = party::GetPartyMemberData(party::Table{const_cast<int32_t *>(&g.party), const_cast<int32_t *>(g.party_slots.data()), nullptr},
                                                    Word(0x38));
        const uint8_t *member = d >= 0 && d < ability::kRosterSize ? g.roster[static_cast<size_t>(d)].data() : nullptr;
        for (int32_t i = 13; member && i < count; ++i) {
            const int32_t job = mc::I32(m, 0x370 + 4 * static_cast<size_t>(i));
            Line r;
            r.kind = mc::kRowJob, r.index = i;
            r.cursor = sub == 1 && i == mc::I32(m, 0x28) ? 1 : 0;
            const auto s8 = [member](int32_t o) { return static_cast<int32_t>(static_cast<int8_t>(member[o])); };
            const bool master = (member[0xbc] & 1) && s8(0xc4 + job) >= 0x14;
            const bool levels = job >= 0 && static_cast<size_t>(job + 1) * 0x98 <= g.t->jobs.size() && (g.t->jobs[static_cast<size_t>(job) * 0x98 + 0x91] & 1);
            if (master) {
                r.icon = {0x87};
            } else if (!levels) {
                r.text = {"--/--"}, r.color = {kVWhite};
            } else {
                const int32_t lv = s8(0xc4 + job), top = s8(0xd8 + job);
                r.text = {std::to_string(lv), "/", std::to_string(top)};
                r.color = {lv >= top ? kVGrey : kVWhite, kVWhite, top < 0x14 ? kVCyan : kVGrey};
            }
            rows_all.push_back(r);
        }
    }
    const int32_t n_rows = std::max(13, count > 13 && game.assets().settings.all_jobs ? count : 13);
    int32_t hand = 0;
    for (const Line &r : rows_all)
        if (r.kind == mc::kRowJob && r.cursor == 1) hand = r.index;
    int32_t &job_top = pages_->job_top;  // (Milestone 188: the scroll rule, the margin on the way up only)
    job_top = padlist::ViewTop(job_top, hand, 11, n_rows);
    const int32_t first = job_top;
    for (const Line &r : rows_all) {
        if (r.kind != mc::kRowJob || r.index >= n_rows || r.index < first || r.index >= first + 11) continue;
        const float y = 53.f + kRow * static_cast<float>(r.index - first);
        const std::string name = PageName(game, 7, mc::I32(m, 0x370 + 4 * static_cast<size_t>(r.index)));
        P.Row(name, 25.f, y, w, r.cursor);
        std::string lv;
        for (const std::string &t : r.text) lv += t;
        P.Right(lv, 130.f, y, RowC(r, 0));
        if (!r.icon.empty()) P.Icon(r.icon[0], 120.f - Paint::W(lv), y);
    }
    if (sub == 0) {  // the page's two commands, the help
        P.Box(142.f, 46.f, 178.f, 35.f);
        for (int32_t i = 0; i < 2; ++i) {
            const Line *r = v.FindRow(mc::kRowButton, i);
            P.Row(v.Text(0x45 + i), 167.f, 53.f + kRow * static_cast<float>(i), C(v.Color(0x45 + i)), r ? r->cursor : 0);
        }
        P.Box(142.f, 83.f, 178.f, 109.f);
        int k = 0;
        for (const std::string &l : Paint::Wrap(Flat(v.Text(0x198)), 159.f)) P.Text(l, 151.f, 89.f + kStep * static_cast<float>(k++), w);
        return;
    }
    // (Milestone 158, T40: an EMPTY job list -- a member with no job yet -- has no row under the hand: the detail window stays empty,
    // never the record at +0x370[0], the developers' placeholder "Debugger".)
    if (mc::I32(m, 0x3c0) <= 0) {
        textroom::MayBeEmptyNext();  // (C2: T40's empty job list -- nothing to describe)
        P.Box(142.f, 46.f, 178.f, 146.f);
        return;
    }
    // What the hand is on: the job, JLV / AP (or its mastery), what it does, Equip OK and its kinds; then the stats with the job picked
    // (now -> then) or the job levels. Lines 11 apart after a descender, else 9 (Paint::Step); the two windows share the 146 px.
    std::vector<std::pair<std::string, render::Color>> info{{v.Text(0x5b), C(v.Color(0x5b))}};
    const bool top = !v.Text(0x63).empty();
    info.push_back({top ? v.Text(0x63) : Joined(v, {0x5d, 0x5f}) + "   " + Joined(v, {0x5e, 0x60, 0x61, 0x62}), C(v.Color(top ? 0x63 : 0x5d))});
    std::vector<std::string> lines;
    std::vector<render::Color> colors;
    for (const auto &[t, c] : info)
        for (const std::string &l : Paint::Wrap(Flat(t), 159.f)) lines.push_back(l), colors.push_back(c);
    for (const std::string &l : Paint::Wrap(Flat(v.Text(0x5c)), 159.f)) lines.push_back(l), colors.push_back(w);
    lines.push_back(v.Text(0x5a)), colors.push_back(w);
    const MenuView::Entry *kinds = v.Find(0x64);
    const float label = Paint::W(v.Text(0x5a)) + 6.f;  // (the kinds after "Equip OK", 17 a line)
    const int per = static_cast<int>((159.f - label) / 9.f);
    const int icon_lines = kinds && !kinds->icon.empty() ? (static_cast<int>(kinds->icon.size()) + per - 1) / per : 0;
    float info_h = 6.f;
    for (size_t i = 0; i + 1 < lines.size(); ++i) info_h += Paint::Step(lines[i]);
    info_h += 9.f + 10.f * static_cast<float>(std::max(0, icon_lines - 1)) + 7.f;
    P.Box(142.f, 46.f, 178.f, info_h);
    float y = 52.f;
    for (size_t i = 0; i < lines.size(); ++i) {
        P.Text(lines[i], 151.f, y, colors[i]);
        if (i + 1 < lines.size()) y += Paint::Step(lines[i]);
    }
    if (kinds) {
        const int n = static_cast<int>(kinds->icon.size());
        for (int i = 0; i < n; ++i) P.Icon(kinds->icon[static_cast<size_t>(i)], 151.f + label + 9.f * static_cast<float>(i % per), y + 10.f * static_cast<float>(i / per));
    }
    const float py = 46.f + info_h + 2.f;
    textroom::MayBeEmptyNext();  // (C2: the stats of a job the hand is not on a job of -- the verified view's blank)
    P.Box(142.f, py, 178.f, 192.f - py);
    float ly = py + 6.f;
    if (!v.Text(0x65).empty()) {
        const std::string a = v.Text(0x65) + "  " + Joined(v, {0x66, 0x67, 0x68}), b = v.Text(0x69) + "  " + Joined(v, {0x6a, 0x6b, 0x6c});
        P.Text(a, 151.f, ly, C(v.Color(0x65)));
        ly += Paint::Step(a);
        P.Text(b, 151.f, ly, C(v.Color(0x69)));
        ly += Paint::Step(b);
    }
    for (const Line &r : v.rows()) {
        if (r.kind == mc::kRowStat && r.text.size() >= 2) {  // two columns of four / three (caps and digits: 9 apart)
            const float x = 151.f + 82.f * static_cast<float>(r.index / 4), sy = ly + 9.f * static_cast<float>(r.index % 4);
            if (sy + 7.f > 192.f - 7.f) std::printf("menu: job stat over the window: %d\n", r.index);
            P.Text(v.Text(0x6d + r.index), x, sy, w);
            P.Right(r.text[0], x + 45.f, sy, w);
            if (!r.icon.empty()) P.Icon(r.icon[0], x + 48.f, sy);
            P.Right(r.text[1], x + 75.f, sy, RowC(r, 1));
        } else if (r.kind == mc::kRowLevel && r.text.size() >= 3) {  // "Lv. n", what it gives, the points or MASTER
            const int32_t k = r.index - mc::I32(m, 0xbe4) / std::max(1, mc::I32(m, 0xbf4));
            if (k < 0 || k >= 6) continue;
            const float sy = py + 6.f + kStep * static_cast<float>(k);
            if (sy + 9.f > 192.f - 7.f) std::printf("menu: job level row over the window: %d\n", k);
            std::string pts;
            for (size_t i = 3; i < r.text.size(); ++i) pts += (pts.empty() ? "" : " ") + r.text[i];
            P.Text(r.text[0] + " " + r.text[1], 151.f, sy, RowC(r, 0));
            P.Text(r.text[2], 193.f, sy, RowC(r, 2));
            P.Right(pts, 310.f, sy, RowC(r, r.text.size() - 1));
        }
    }
}

// Equipment (DrawEquip's view): the member, the ten stats now -> with the item under the hand; the five parts; the list; the help.
// PARITY: ENHANCEMENT the port's placing of DrawEquip's view (THE T26 STYLE)
void FieldMenu::DrawEquip(GameCore &game, float ox, float oy) const {
    int32_t sub = 0;
    const MenuView v = EquipView(game, &sub);
    const Paint P(game, ox, oy, age_);
    const render::Color w = t26::White();
    // (Milestone 221: a font with full-height characters needs 11 a line: the ten stats' window 10 taller, the lists' rows 11 apart in windows
    //  10 lower, their chosen row's yellow copy one px to the left only -- T57 (a)'s rule for rows without a free line)
    // (Milestone 222: French takes the same windows: its stats' words have descenders, and "Rapidité" / "Déf. magique" need the room the name
    //  has in English: the name, the job and the two-hands word stand under the portrait, the columns begin at 83 and 188)
    const bool long_words = lang::French(), tall = render::langfont::Tall() || long_words;
    const float line = tall ? 11.f : 9.f, down = tall ? 10.f : 0.f, step = tall ? 11.f : 12.f, first = tall ? 74.f : 65.f;
    P.flat = tall;
    P.Box(0.f, 0.f, 320.f, 56.f + down);
    for (const FieldMenuMember &f : members_)
        if (f.slot == Word(0x38)) T26Member(P, MenuView{}, {}, f, long_words ? 0.f : 2.f, RowCols{}, false, true);
    if (long_words) {
        P.Text(v.Text(0xaf), 9.f, 30.f, w);
        P.Text(v.Text(0xb0), 9.f, 41.f, w);
        P.Fit(v.Text(0xbc) + v.Text(0xbd), 9.f, 52.f, 68.f, t26::Grey());
    } else {
        P.Text(v.Text(0xaf), 38.f, 6.f, w);  // (TEXT ROOM, M156: 11 apart)
        P.Text(v.Text(0xb0), 38.f, 17.f, w);
        P.Text(v.Text(0xbc) + v.Text(0xbd), 38.f, 28.f, t26::Grey());
    }
    for (int32_t i = 0; i < 10; ++i) {  // two columns: the stat now, the arrow and the stat with the item under the hand
        const float sx = long_words ? (i < 5 ? 83.f : 188.f) : 112.f + 104.f * static_cast<float>(i / 5), sy = 6.f + line * static_cast<float>(i % 5);
        const float now = long_words ? (i < 5 ? 70.f : 94.f) : tall ? 62.f : 50.f;  // (the stat now, right of the column's longest label)
        P.Text(v.Text(0xb2 + i), sx, sy, w);
        P.Right(v.Text(0xbf + i), sx + now, sy, w);
        if (const Line *r = v.FindRow(mc::kRowStat, i); r && !r->text.empty()) {
            if (!r->icon.empty()) P.Icon(r->icon[0], sx + now + (long_words ? 2.f : 3.f), sy);
            P.Right(r->text[0], sx + (long_words ? now + 28.f : 92.f), sy, RowC(*r, 0));
        }
    }
    P.Box(0.f, 58.f + down, 170.f, 110.f - down);
    for (const Line &r : v.rows()) {
        if (r.kind != mc::kRowEquip || r.text.empty()) continue;
        const float y = first + step * static_cast<float>(r.index);
        P.Row(r.text[0], 25.f, y, RowC(r, 0), r.cursor);  // (12 apart, the first 7 under the top: TEXT ROOM)
        // (Milestone 180: the icon and the name 4 i-mode px further left -- "Knight's Armlet", reached on slot 5's page since T93, ended
        //  inside the 6 px room; place_moved.txt. Longer names: T105's scroll.)
        if (!r.icon.empty()) P.Icon(r.icon[0], 62.f, y);
        if (r.text.size() > 1) P.RowFit(r.text[1], 71.f, y, 160.f - 71.f, RowC(r, 1), 0);  // (T105, M184: clipped at the room)
    }
    (void)sub;
    textroom::MayBeEmptyNext();  // (C2: the part's candidates -- empty while no part is open or the bag holds none: the verified list)
    P.Box(172.f, 58.f + down, 148.f, 110.f - down);
    int32_t k = 0;
    for (const Line &r : v.rows()) {  // the count stands first in the original's order
        if (r.kind != mc::kRowItem || r.text.empty() || k >= 8) continue;
        const float y = first + step * static_cast<float>(k++);
        float tx = 197.f;
        for (const int32_t icon : r.icon) P.Icon(icon, tx, y), tx += 9.f;
        // (T105, Milestone 184: a name longer than its room before the count -- "Burning Knuckles 99" -- clipped there with 6 free px, the chosen one
        //  scrolled; FFD_T105_CANARY=rows: drawn whole, over the count)
        const float room = 310.f - (r.text.size() > 1 ? Paint::W(r.text[0]) + 7.f : 0.f) - tx;  // (T60: 6 free px between texts)
        P.RowFit(r.text.back(), tx, y, room, RowC(r, r.text.size() - 1), r.cursor, 197.f);
        if (r.text.size() > 1) P.Right(r.text[0], 310.f, y, RowC(r, 0));
    }
    T26Help(P, 1, {{v.Text(0xcd), C(v.Color(0xcd))}});
}

// The formation opened by an event's PARTY_EDIT (FormationFunc's words: +0x24 the place under the hand, +0x28 the first one picked).
// T116 / T75's ALSO (Milestone 183, the user's layout): two windows down to the screen's bottom, FIVE rows each, used or not -- left the
// active party's places 0..4, right the reserve's 5..7 (its last two rows always empty: the party has 8 places) --, rows of 37 i-mode px
// evenly spaced (a grey line between them), the member's row as the top page's; no help box (the keys: the Controls page / Help).
// (The top page's Row: DrawTop, T98.) FFD_T106_CANARY=formation: the old help box with its key line.
// PARITY: ENHANCEMENT the port's placing of the members' views (THE T26 STYLE)
void FieldMenu::DrawFormation(GameCore &game, float ox, float oy) const {
    const Paint P(game, ox, oy, age_);
    static const bool t106_canary = [] {
        const char *c = std::getenv("FFD_T106_CANARY");
        return c && std::string(c) == "formation";
    }();
    const TopViews &top = Top(game);
    const int32_t at = Word(0x24), first = Word(0x28);
    if (EventForm() && !std::exchange(form_drawn_, true)) std::printf("menu: formation first drawn with the hand on place %d\n", at);
    const RowCols cols = EvenCols(149.f, true);  // (T60, Milestone 169)
    constexpr float kPitch = 37.f;
    for (int32_t col = 0; col < 2; ++col) {
        const float wx = 161.f * static_cast<float>(col);
        if (col == 1) textroom::MayBeEmptyNext();  // (C2: the bench column -- empty when nobody waits on the bench)
        P.Box(wx, 0.f, 159.f, t106_canary ? 145.f : 192.f);
        for (int32_t row = 0; row < 5; ++row) {
            const int32_t i = col == 0 ? row : row < 3 ? 5 + row : -1;  // (the place on this row; -1: no place)
            const float y0 = 2.f + kPitch * static_cast<float>(row);
            if (row > 0) P.Line(wx + 3.f, y0 + 2.f, wx + 155.f);
            if (i < 0) continue;
            const Paint Q(game, ox + 2.f * wx, oy, age_);  // (the row's places from its window)
            bool someone = false;
            for (size_t k = 0; k < members_.size() && k < top.member.size(); ++k)
                if (members_[k].slot == i) {
                    T26Member(Q, top.member[k], {1, 2, 3, 5, 9}, members_[k], y0 + 2.f, cols, i == at, false);
                    someone = true;
                }
            const float hx = lang::French() ? 34.f : 38.f;  // (Milestone 222: the names stand 3 px further left)
            if (!someone && i == at) Q.Hand(hx, y0 + 7.f);
            if (i == first && i != at) Q.Hand(hx, y0 + 7.f, 0x80);
        }
    }
    if (!t106_canary) return;
    std::vector<std::pair<std::string, render::Color>> help;
    if (const Line *r = Top(game).menu.FindRow(mc::kRowHelp, 0); r && !r->text.empty()) help.push_back({r->text[0], RowC(*r, 0)});
    help.push_back({"Confirm: move / row   Left / Right: front / back", t26::Grey()});
    T26Help(P, 3, help);
}

}  // namespace ffd::game
