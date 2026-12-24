// field_menu_view_pages.cpp -- the Job, Equip, shop, Help and world map pages drawn from the view model (Milestone 111):
// every text, number, icon, colour and cursor comes from the verified MenuClass draw functions (game/menu_view_pages.cpp);
// the placing is the port's, until the i-mode layouts (PHASE2.md). The world map's picture, marks and places stand exactly
// where DrawWorldMap puts them.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: ENHANCEMENT the port's placing of the verified view model (game/menu_view_pages.cpp, emu_view)

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "game/asset_override.h"
#include "game/field_menu.h"
#include "game/pad_list.h"
#include "game/pad_reach.h"
#include "game/field_menu_session.h"
#include "game/hand_cursor.h"
#include "game/imode_window.h"
#include "game/lang.h"
#include "game/menu_draw.h"
#include "game/menu_place_log.h"
#include "game/menu_t26.h"
#include "game/text_room.h"
#include "render/gles1_renderer.h"
#include "render/lang_font.h"

namespace ffd::game {

namespace {

namespace mc = menucls;
using Line = MenuView::Line;

constexpr float kRowH = 26.f;
const render::Color kWhite{1.f, 1.f, 1.f, 1.f};

float Float(int32_t bits) {
    float f;
    std::memcpy(&f, &bits, 4);
    return f;
}

}  // namespace

// The shop (page 13) in THE T26 STYLE (Milestone 153, PHASE2.md B3; the content: the verified ShopView, game/menu_view_pages.cpp).
// Places in i-mode pixels on the 320 x 192 screen (t26::Paint):
//   top      0,0,320,22: the shop's name (8, 6); Buy (130, 6) and Sell (185, 6) as two choices (the chosen one black + yellow + the hand);
//            "Gil" (230, 6) and the gil right-aligned at 312
//   help     0,24,320,40: the item's head (yellow, 8, 30) and its description wrapped at 166 px; at the right the amounts ("No. equipped",
//            "Number in inventory", the selling price: labels at 180, values right-aligned at 312) on the rows 30 / 41 / 52
//   members  0,66,46,126 (buying): each member's current job, side profile 1:1, the row's top 69 + 24 slot, the fit icon at (30, top + 10)
//   list     48,66,272,126 (buying, one column) or 0,66,320,126 (selling, two columns): rows 12 apart from 72, the icon at +22, the name at
//            +32 (the hand 17 before the icon, clear of the frame), the price / count right-aligned 8 inside the column
//   quantity 70,92,180,38 over the list: the icon + name (80, 99), "X n" right at 242, the total right at 242 on 112
//   detail   40,46,240,110 over the page: the item (yellow, 50, 54), "Equippable jobs" (grey, 50, 66), the jobs in three columns of 72 from 78
// PARITY: ENHANCEMENT the port's placing of the verified view model (game/menu_view_pages.cpp ShopView), THE T26 STYLE
void FieldMenu::DrawShop(GameCore &game, float ox, float oy) const {
    const imode::FrameScreen screen("shop");
    const MenuView v = ShopView(game);
    const t26::Paint P(game, ox, oy, age_);
    // The top window: the name, Buy / Sell, the gil. (TEXT ROOM, Milestone 154: every text 6 free i-mode px from the side frames -- x 9,
    // right edges 310 --, 3 from the top / bottom: the help box 44 tall for its three lines, the list below it from 70.)
    P.Box(0.f, 0.f, 320.f, 22.f);
    P.Text(v.RowText(mc::kRowTitle, 0), textroom::Canary("frame") ? 2.f : 9.f, 6.f, t26::White());  // (canary: into the frame)
    bool sell = false;
    for (int32_t i = 0; i < 2; ++i) {  // Buy (L) / Sell (R)
        const Line *r = v.FindRow(mc::kRowButton, i);
        if (!r || r->text.empty()) continue;
        if (i == 1) sell = r->cursor != 0;
        P.Row(r->text[0], i ? (lang::Spanish() ? 177.f : 185.f) : lang::Spanish() ? 118.f : lang::French() ? 122.f : 130.f, 6.f, ViewColor(r->color[0]), r->cursor);
    }
    if (const Line *r = v.FindRow(mc::kRowTitle, 1); r && r->text.size() >= 2) {
        P.Text(r->text[0], lang::Spanish() ? 219.f : 230.f, 6.f, t26::White());  // (PHASE4.md: "Comprar", "Vender", "Guiles" and eight digits)
        P.Right(r->text[1], 310.f, 6.f, t26::White());
    }
    // The help: the head, the description, "Owned" and "Equipped", the selling price.
    // T120 (9b) (Milestone 186, the user's rule): buying, the help box has two lines (24..57) -- the member column and the list below it
    // from 59 are taller, so the five fighting members' pictures fit inside their box; selling (or a selling price shown) keeps three
    // lines. FFD_T120_CANARY=shopbox: the old box (the fifth picture over the frame: TEXT ROOM's picframe).
    const Line *price = v.FindRow(mc::kRowAmount, 2);
    const bool tall = sell || (price && price->text.size() >= 2) || T120Canary("shopbox");
    const float hh = tall ? 44.f : 33.f, last = tall ? 52.f : 41.f, by = 26.f + hh;
    P.Box(0.f, 24.f, 320.f, hh);
    if (const Line *r = v.FindRow(mc::kRowHelp, 0); r && !r->text.empty()) {
        std::string head;
        for (size_t i = 0; i + 1 < r->text.size(); ++i)
            if (!r->text[i].empty() && (i == 0 || r->text[i] != r->text[0])) head += (head.empty() ? "" : "  ") + r->text[i];
        float y = 30.f;
        if (!head.empty()) P.Text(head, 9.f, y, ViewColor(static_cast<int32_t>(0xffcc00ffu))), y += 11.f;
        // (T105, Milestone 185: the box's last line holds the rest of a description that needs more lines, as one line clipped and
        //  scrolled -- game/text_room's one rule; it was cut after the third line. FFD_T105_CANARY=shopcut: the old cut)
        static const bool cut = [] { const char *c = std::getenv("FFD_T105_CANARY"); return c && std::string(c) == "shopcut"; }();
        // (FFD_T105_SHOP_LONG=1, block t105shop: the description five times -- a text longer than any shop's today, the rule's test input)
        static const bool longer = std::getenv("FFD_T105_SHOP_LONG") != nullptr;
        const std::string desc = OneLine(r->text.back());
        std::string text = desc;
        for (int k = 0; longer && k < 4; ++k) text += " " + desc;
        const std::vector<std::string> lines = t26::Paint::Wrap(text, 166.f);
        for (size_t k = 0; k < lines.size(); ++k, y += 11.f) {
            if (y > last) break;
            if (!cut && y + 11.f > last && k + 1 < lines.size()) {
                std::string rest;
                for (size_t j = k; j < lines.size(); ++j) rest += (rest.empty() ? "" : " ") + lines[j];
                std::printf("menu: shop help scrolls: %s\n", rest.c_str());
                P.Fit(rest, 9.f, y, 166.f, t26::White());
                break;
            }
            if (textroom::Canary("small"))  // (TEXT ROOM's canary: the help line at the small size -> check_textroom.py fails)
                game.assets().font.Draw(lines[k], P.X(9.f), P.Y(y), 1, t26::White(), menu::kShadow);
            else
                P.Text(lines[k], 9.f, y, t26::White());
            if (cut && y + 11.f > last && k + 1 < lines.size()) std::printf("menu: shop help cut: %s\n", lines[k + 1].c_str());
        }
    }
    for (const auto &[i, y] : {std::pair{1, 30.f}, std::pair{0, 41.f}, std::pair{2, 52.f}})
        if (const Line *r = v.FindRow(mc::kRowAmount, i); r && r->text.size() >= 2) {
            P.Text(r->text[0], 180.f, y, t26::White());
            P.Right(r->text[1], 310.f, y, t26::White());
        }
    // The members (buying): does the item fit them (better, worse, the same), or is it worn.
    // T120 (9b): only the fighting places 0..4 (the bench's marks stay computed by the verified view, not drawn); the five rows one pitch
    // apart, centred in the box (FFD_T120_CANARY=shopbench: the bench drawn too).
    float lx = 0.f;
    const float bh = 192.f - by;
    if (!sell) {
        P.Box(0.f, by, 46.f, bh);
        lx = 48.f;
        // (FFD_T120_CANARY=shopgap: one i-mode px closer -- two neighbours' cells touch: TEXT ROOM's picgap)
        const float kPitch = T120Canary("shopgap") ? 24.f : 25.f;
        const float first_top = by + std::floor((bh - 5.f * kPitch) * 0.5f);
        for (const FieldMenuMember &f : members_)
            if (const Line *r = v.FindRow(mc::kRowMember, f.slot); r && (f.slot < 5 || T120Canary("shopbench"))) {
                const float top = tall ? 73.f + 24.f * static_cast<float>(f.slot) : first_top + kPitch * static_cast<float>(f.slot);
                if (const looks::Pic look = Looks(f, "shop"); portrait_) portrait_(look.image, P.X(14.f), P.Y(top + 12.f), 1.f, look.palette);
                if (!r->icon.empty()) P.Icon(r->icon[0], 30.f, top + 10.f);
            }
    }
    // The list.
    const float lw = 320.f - lx;
    P.Box(lx, by, lw, bh);
    int32_t first = -1;
    const int32_t in_list = sell ? ability::S32(pages_->g->list.data() + 4) : pages_->g->shop[1];
    const int32_t in_view = ShopRows(sell) * (sell ? 2 : 1);
    const float arrows = t26::Paint::Arrows(in_list, in_view) ? t26::Paint::kArrowCol : 0.f;  // (T168: the arrows' column -- what stands at the right end, to the left)
    const auto cell = [&](const Line &r, int32_t k) {
        const float cw = sell ? lw * 0.5f : lw - arrows, cx = lx + (sell ? (cw - arrows) * static_cast<float>(k % 2) : 0.f);
        const float y = by + 7.f + 12.f * static_cast<float>(sell ? k / 2 : k);
        if (!r.icon.empty()) P.Icon(r.icon[0], cx + 22.f, y);
        if (r.text.size() > 1) P.Right(r.text.back(), cx + cw - 10.f, y, ViewColor(r.color.back()));
        if (lang::English()) return P.Row(r.text[0], cx + 32.f, y, ViewColor(r.color[0]), r.cursor, cx + 22.f);
        // (Milestone 222: a name longer than its room before the count: T105's one rule)
        const float room = cw - 42.f - (r.text.size() > 1 ? t26::Paint::W(r.text.back()) + 7.f : 0.f);
        P.RowFit(r.text[0], cx + 32.f, y, room, ViewColor(r.color[0]), r.cursor, cx + 22.f);
    };
    std::string shown;  // (T152's log: the cells as drawn)
    int32_t hand = -1;
    for (const Line &r : v.rows()) {
        if (r.kind != mc::kRowItem) continue;
        if (first < 0) first = r.index;
        const int32_t k = r.index - first;
        if (r.text.empty() || r.text[0].empty()) continue;
        cell(r, k);
        shown += " " + std::to_string(r.index) + ":" + r.text[0];
        if (r.cursor == 1) hand = r.index;
    }
    // T152: the rows below the sixth, from the same verified function six rows on (ShopNextView), down to the window's bottom (ShopRows);
    // at the list's end nothing (the verified view has no text past it; the buy list's end is the shop's count).
    // PARITY: ENHANCEMENT (T152) drawing only
    if (first >= 0 && arrows > 0.f) P.ListArrows(first > 0, first + in_view < in_list, by + 7.f, by + 7.f + 12.f * static_cast<float>(ShopRows(sell) - 1));
    if (first >= 0 && !T152Canary("lone")) {
        const int32_t cols = sell ? 2 : 1, from = first + 6 * cols + (sell ? 1 : 0), end = std::min(in_list, first + ShopRows(sell) * cols);
        if (from < end) {
            const MenuView next = ShopNextView(game);
            for (const Line &r : next.rows()) {
                if (r.kind != mc::kRowItem || r.index < from || r.index >= end || r.text.empty() || r.text[0].empty()) continue;
                cell(r, r.index - first);
                shown += " " + std::to_string(r.index) + ":" + r.text[0];
                if (r.cursor == 1) hand = r.index;
                if (reach::On()) reach::View("13." + std::to_string(Word(0x40)), r.kind, r.index, r.cursor == 1);  // (T121's gate sees it)
            }
        }
    }
    // (FFD_T152_LOG=1, tests: tools/check_t152.py) the list's cells as drawn, once per change
    if (static const bool log = std::getenv("FFD_T152_LOG") != nullptr; log) {
        static std::string last;
        const std::string line = std::string("t152: ") + (sell ? "sell" : "buy") + " first " + std::to_string(first) + " hand " + std::to_string(hand) +
                                 " of " + std::to_string(in_list) + " cells" + shown;
        if (line != last) std::printf("%s\n", line.c_str()), last = line;
    }
    // How many, for how much.
    if (const Line *r = v.FindRow(mc::kRowAmount, 3); r && !r->text.empty()) {
        P.Box(70.f, 92.f, 180.f, 38.f);
        if (!r->icon.empty()) P.Icon(r->icon[0], 80.f, 99.f);
        P.Text(r->text[0], 90.f, 99.f, t26::White());
        const size_t n = r->text.size();
        if (n >= 5) P.Right(r->text[1] + " " + r->text[2], 240.f, 99.f, t26::White());
        if (n >= 3) P.Right(r->text[n - 2] + " " + r->text[n - 1], 240.f, 112.f, t26::White());
    }
    DrawItemDetail(game, v, ox, oy);
}

namespace {
// PARITY: ENHANCEMENT (M155, TEXT ROOM AND ONE FONT) the help page's own view: the verified page (GetHelpPageCount: 17 data lines) at the
// one font size does not fit the screen, so its lines are wrapped at the port's glyph widths and the page's view scrolls with Up / Down
// (keys HelpFuncPage does not read: 0x150070). The scroll is the port's; the page, its lines and the page turns stay the verified code's.
constexpr float kHelpTop = 42.f, kHelpPitch = 22.f, kHelpWrap = 568.f;
constexpr int kHelpShown = 12;
struct HelpScroll {
    int32_t row = -1, page = -1;
    int top = 0, lines = 0;
} g_help;

// The page's lines as drawn: every data line wrapped (an empty one stays one empty line), with its colour.
std::vector<std::pair<std::string, render::Color>> HelpVisual(const MenuView &v) {
    std::vector<std::pair<std::string, render::Color>> out;
    std::string paragraph;
    render::Color colour = menu::kWhite;
    const auto flush = [&] {
        if (!paragraph.empty())
            for (const std::string &w : menu::WrapText(paragraph, kHelpWrap)) out.push_back({w, colour});
        paragraph.clear();
    };
    int last = -1;
    for (const Line &r : v.rows()) last = std::max(last, r.index);
    for (int i = 0; i <= last; ++i) {
        const Line *row = nullptr;
        for (const Line &r : v.rows())
            if (r.index == i) row = &r;
        if (!row || row->text.empty() || row->text[0].empty()) {
            flush();
            out.push_back({std::string(), menu::kWhite});
            continue;
        }
        // (a data line that goes on from the one before -- it starts with a small letter: the data's own break for Android's font --
        // joins it before the wrap, so the paragraph is wrapped once)
        const std::string &t = row->text[0];
        if (!paragraph.empty() && t[0] >= 'a' && t[0] <= 'z') paragraph += " " + t;
        else {
            flush();
            paragraph = t, colour = ViewColor(row->color[0]);
        }
        continue;
    }
    flush();
    while (!out.empty() && out.back().first.empty()) out.pop_back();
    return out;
}
}  // namespace

// PARITY: ENHANCEMENT the pad UI (M155): Up / Down scroll the help page's view (called each tick while the help is open)
void HelpScrollKeys(GameCore &game, const mc::Menu &menu) {
    const int32_t row = mc::I32(menu.m, 0x890), page = mc::I32(menu.m, 0x894);
    if (mc::I32(menu.m, 0x888) != 2 || row != g_help.row || page != g_help.page) {
        g_help.row = mc::I32(menu.m, 0x888) == 2 ? row : -1, g_help.page = page, g_help.top = 0;
        return;
    }
    PadInput &in = game.input();
    const int most = std::max(0, g_help.lines - kHelpShown);
    const int to = std::clamp(g_help.top + (in.Repeat(platform::Key::Down) ? 1 : 0) - (in.Repeat(platform::Key::Up) ? 1 : 0), 0, most);
    if (to != g_help.top) {
        g_help.top = to;
        game.PlayUi(audio::UiSound::Select);
        std::printf("menu: help scroll %d / %d\n", to, most);
    }
}

// The help's list or page. The lines shown are the port's: its scroll words stand for the list widget's.
void DrawHelpView(GameCore &game, const mc::Menu &image, ability::GameState &g, const mc::HelpText &help, int age) {
    constexpr int32_t kShown = 8, kLines = 17;
    const imode::FrameScreen screen("help");
    const float ox = std::floor(game.view().safe_x * 0.5f) * 2.f, oy = std::floor(game.view().safe_y * 0.5f) * 2.f;
    mc::Menu menu = image;
    const int32_t level = mc::I32(menu.m, 0x888), row = mc::I32(menu.m, 0x890), n = static_cast<int32_t>(help.size());
    const int32_t lines = row >= 0 && row < n ? static_cast<int32_t>(help[static_cast<size_t>(row)].size()) : 0;
    const bool page = level == 2;
    // (Milestone 188: the list's view by the scroll rule -- the margin on the way up only; it kept the hand on the bottom row going up)
    static int32_t list_top = 0;
    if (!page) list_top = padlist::ViewTop(list_top, row, kShown, n);
    const int32_t line = page ? 0x18 : 0x2c, top = page ? kLines * mc::I32(menu.m, 0x894) : list_top;
    mc::SetI32(menu.m, 0xbf4, line);
    mc::SetI32(menu.m, 0xbf8, line * (kLines - 2));  // (DrawHelpPage: two lines more)
    mc::SetI32(menu.m, 0xbe4, line * top);
    mc::SetI32(menu.m, 0xbe8, lines);
    mc::SetI32(menu.m, 0x10, 11);
    MenuViewSource src;
    src.help = &help;
    src.ticks = age;
    const MenuView v = RecordMenu(game, menu, g, src);
    LogMenuView(v, 11, level);
    menu::Clear(game);
    menu::Box(game, 0.f, 0.f, 640.f, menu::kBodyBottom);
    menu::Header(game, v.Text(page ? 0x17e : 0x17a), false);
    for (const Line &r : v.rows()) {
        if (r.text.empty()) continue;
        if (page) {
            continue;  // (below: the page's own view)
        } else {
            // (C2 "rows", Milestone 190: 36 = 18 i-mode px a row -- 37 drew the rows 18 / 19 apart on the i-mode grid; FFD_C2_CANARY=help: 37)
            static const bool help_canary = [] { const char *c = std::getenv("FFD_C2_CANARY"); return c && std::string(c) == "help"; }();
            // (Milestone 221: 2 i-mode px lower in a font with full-height characters: the first row's hand off the title's letters)
            const float cy = oy + 48.f + (render::langfont::Tall() || lang::Spanish() ? 4.f : 0.f) + (help_canary ? 37.f : 36.f) * static_cast<float>(r.index - top);
            if (r.cursor) menu::ChosenAt(game, r.text[0], ox + 60.f, std::floor(cy - 8.f), age);  // (THE T26 STYLE's chosen row)
            else PutText(game, r.text[0], ox + 60.f, cy, 540.f, ViewColor(r.color[0]));
        }
    }
    if (page) {
        const auto vis = HelpVisual(v);
        g_help.lines = static_cast<int>(vis.size());
        const int top_line = g_help.row == mc::I32(menu.m, 0x890) && g_help.page == mc::I32(menu.m, 0x894) ? g_help.top : 0;
        for (int i = 0; i < kHelpShown && top_line + i < g_help.lines; ++i) {
            const auto &[t, c] = vis[static_cast<size_t>(top_line + i)];
            if (!t.empty()) game.assets().font.Draw(t, ox + 24.f, oy + kHelpTop + kHelpPitch * static_cast<float>(i), 2, c, menu::kShadow);
        }
        if (g_help.lines > kHelpShown) menu::ScrollBar(600.f, kHelpTop - 6.f, 24.f, kHelpPitch * kHelpShown, g_help.lines, kHelpShown, top_line);
    }
    if (page)
        menu::TextRight(game, std::to_string(mc::I32(menu.m, 0x894) + 1) + " / " + std::to_string((lines + kLines - 2) / kLines), 470.f,
                        menu::kButtonY + 10.f, menu::kGrey);
    menu::BackButton(game);
}

void FieldMenu::DrawWorldMap(GameCore &game, float ox, float oy) const {
    struct Live final : mc::ViewWorld {
        const mc::WorldMap &w;
        mc::WorldHost &h;
        WorldMarks &m;
        Live(const mc::WorldMap &a, mc::WorldHost &b, WorldMarks &c) : w(a), h(b), m(c) {}
        const mc::WorldMap &World() override { return w; }
        bool Picture(int32_t *a, int32_t *b) override { return m.Constants() && h.ImageSize(a, b); }
        const uint8_t *Constants() override { return m.Constants(); }
        bool Flag(int32_t i) override { return m.Flag(i); }
        bool CharaCell(int32_t id, int32_t *x, int32_t *y) override { return m.CharaCell(id, x, y); }
        void PlayerCell(int32_t *x, int32_t *y) override { m.PlayerCell(x, y); }
    };
    const imode::FrameScreen screen("worldmap");
    const mc::WorldMap &w = pages_->world;
    menu::Clear(game);
    if (!world_ || !marks_) return;
    Live live(w, *world_, *marks_);
    MenuViewSource src = ViewSource(0);
    src.world = &live;
    const MenuView v = RecordMenu(game, pages_->menu, *pages_->g, src);
    if (!world_tex_) {
        world_tex_ = std::make_shared<LoadedTexture>();
        std::string why;
        if (!LoadTextureWithOverride(game.assets(), "sys_etc_img0_0.dat", world_tex_.get(), &why))
            std::printf("menu: sys_etc_img0_0.dat: %s\n", why.c_str());
    }
    const render::Texture &t = world_tex_->tex;
    constexpr float kView = 384.f;  // (the original's scissor)
    int32_t marks = 0, places = 0;
    for (const MenuView::Raw &r : v.map()) {
        if (r.op == mc::kVMapPicture && t.id) {  // the view cuts the picture: the part of it inside
            const float tx = static_cast<float>(t.width) / (static_cast<float>(r.a[4]) * Float(r.a[2]));
            const float ty = static_cast<float>(t.height) / (static_cast<float>(r.a[5]) * Float(r.a[3]));
            const render::Rect part{static_cast<int>(-Float(r.a[0]) * tx), static_cast<int>(-Float(r.a[1]) * ty),
                                    static_cast<int>(kView * tx), static_cast<int>(kView * ty)};
            render::DrawSpriteStretched(t, part, ox, oy, kView, kView);
        } else if (r.op == mc::kVGfxFill) {
            const float x0 = std::max(0.f, static_cast<float>(r.a[1])), y0 = std::max(0.f, static_cast<float>(r.a[2]));
            const float x1 = std::min(kView, static_cast<float>(r.a[1] + r.a[3])), y1 = std::min(kView, static_cast<float>(r.a[2] + r.a[4]));
            if (x1 > x0 && y1 > y0) render::FillRect(ox + x0, oy + y0, x1 - x0, y1 - y0, ViewColor(r.a[0])), ++places;
        } else if (r.op == mc::kVIconAt) {  // (anchor 0x22: the middle of its lower edge)
            int32_t iw = 0, ih = 0;
            MenuIconSize(game, r.a[0], &iw, &ih);
            const float px = std::floor(Float(r.a[1]) - static_cast<float>(iw) * 0.5f), py = std::floor(Float(r.a[2]) - static_cast<float>(ih));
            if (px >= 0.f && py >= 0.f && px + static_cast<float>(iw) <= kView && py + static_cast<float>(ih) <= kView)
                DrawMenuIcon(game, r.a[0], ox + px, oy + py), ++marks;
        } else if (r.op == mc::kVIconAnime) {
            const float px = Float(r.a[2]), py = Float(r.a[3]);
            if (px >= 0.f && py >= 0.f && px <= kView && py <= kView) cursor::DrawIconAnime(game, r.a[0], r.a[1], ox + px, oy + py), ++marks;
        }
    }
    static const bool log = std::getenv("FFD_MENU_VIEW") != nullptr;
    if (log && age_ % 24 == 0) std::printf("menu: world map draws %d places, %d marks\n", places, marks);
    // The menu part (THE T26 STYLE, M153; the port's design: i-mode has no such page): the tabs in one box, the shown one black + yellow
    // (as the Config's tabs), the places in one list window, the chosen one black + yellow + the hand, the others white.
    // (TEXT ROOM, Milestone 154: the tab bar 23 i-mode px -- the shown tab's yellow copy 1 px up keeps 6 free px --, the list window under it,
    // its rows 24 apart)
    menu::Box(game, 388.f, 0.f, 252.f, 46.f);
    for (int i = 0; i < 2; ++i) {
        const std::string t = menu::Msg(game, 0x1ea + i, i ? "Other" : "Towns");
        float x = std::floor((452.f + 126.f * static_cast<float>(i) - menu::TextW(t) * 0.5f) * 0.5f) * 2.f;
        if (!lang::English()) x = std::min(x, 618.f - menu::TextW(t));  // (Milestone 221: a longer word ends 6 free i-mode px before the frame)
        if (w.tab == i) menu::Chosen(game, t, x, 14.f, age_, menu::kFont, false);
        else menu::Text(game, t, x, 14.f, menu::kWhite);
    }
    // (C2 "winover", Milestone 190: the list window ends 2 i-mode px above the Back button -- it ran 2 px into it -- and its rows stand
    //  10 rows; FFD_C2_CANARY=worldmap: the old window)
    static const bool c2_canary = [] { const char *c = std::getenv("FFD_C2_CANARY"); return c && std::string(c) == "worldmap"; }();
    menu::Box(game, 388.f, 48.f, 252.f, c2_canary ? 292.f : menu::kButtonY - 4.f - 48.f);
    // (C2, M190: 10 rows -- 11 need 144 i-mode px of window with TEXT ROOM, 142 are left above the Back button; the canary: the old 11)
    const int32_t kShown = c2_canary ? 11 : 10;
    PageSession &s = *pages_;
    const int32_t n = static_cast<int32_t>(w.rows.size());
    // T72 (d) (Milestone 184): the view keeps one row of margin -- the row before the hand (and after it) stays in view while more
    // places lie that way; the grey arrows and the thumb (menu::ScrollBar) show that more rows lie above / below. FFD_T72_CANARY=margin:
    // the old view (the hand on the top row going up).
    static const bool margin_canary = [] { const char *c = std::getenv("FFD_T72_CANARY"); return c && std::string(c) == "margin"; }();
    const int32_t most = std::max(0, n - kShown);
    int32_t &top = s.world_top;
    // (Milestone 188, C3 rule (a): THE SCROLL RULE -- the margin on the way UP only; Down has none: padlist::ViewTop)
    if (margin_canary) top = std::clamp(w.lf8 - kShown + 1, 0, most);
    else if (w.lf8 >= 0) top = padlist::ViewTop(top, w.lf8, kShown, n);
    top = std::clamp(top, 0, most);
    // T72 (b) / (c), T105's rule: a name too long for its row is clipped at the window's text room (6 i-mode px before the right frame,
    // or before the scroll bar) and the chosen row's name scrolls side to side (textroom::Marquee); never squeezed.
    // (the window's right frame at 640: TEXT ROOM's 10 i-mode px with the frame -> 620; the scroll bar's column from 608 -> 604)
    // FFD_T72_CANARY=room: the clip at the frame (the text room's check must fail)
    static const bool room_canary = [] { const char *c = std::getenv("FFD_T72_CANARY"); return c && std::string(c) == "room"; }();
    const float tx = 432.f, room = (room_canary ? 640.f : n > kShown ? 604.f : 620.f) - tx;
    const double seconds = (static_cast<double>(age_) + game.clock().fraction()) / 30.0;
    for (int32_t i = top; i < n && i < top + kShown; ++i) {
        const float cy = oy + 70.f + 24.f * static_cast<float>(i - top);  // (11 rows inside the window, each with its room)
        const int32_t msg = w.places[static_cast<size_t>(w.rows[static_cast<size_t>(i)])].message;
        const std::string name = place_name_ ? place_name_(msg) : "";
        const bool chosen = i == w.lf8 && !s.world_back;
        const float nw = menu::TextW(name) + 2.f, y = std::floor(cy - 8.f);
        const float off = chosen && nw > room ? textroom::Marquee(nw, room, textroom::Since(name, tx, cy, seconds)) : 0.f;  // (T138)
        if (nw > room) textroom::ClipBegin(game.window_height(), game.view(), ox + tx - 2.f, y, room + 2.f);  // (the yellow copy's column)
        if (chosen) menu::ChosenAt(game, name, ox + tx - off, y, age_, menu::kFont, false);
        else game.assets().font.Draw(name, ox + tx, y, menu::kFont, menu::kWhite, menu::kShadow);
        if (nw > room) textroom::ClipEnd();
        if (chosen) {  // (the hand outside the clip, at 398: inside the window's frame)
            placelog::Hand(ox + tx - 34.f, y - 10.f);
            cursor::DrawListHand(game, ox + tx - 34.f, y - 10.f, age_, true, 0xff);
        }
    }
    if (n > kShown) menu::ScrollBar(608.f, 52.f, 24.f, c2_canary ? 284.f : 276.f, n, kShown, top);
    static int32_t logged[4] = {-9, -9, -9, -9};
    if (const int32_t now[4] = {w.tab, w.lf8, top, s.world_back ? 1 : 0}; !std::equal(now, now + 4, logged)) {
        std::copy(now, now + 4, logged);
        std::printf("menu: world map view tab %d place %d top %d of %d back %d\n", w.tab, w.lf8, top, n, now[3]);  // (block t72)
    }
    menu::BackButton(game, s.world_back, age_);
}

}  // namespace ffd::game
