// menu_view_live.cpp -- see menu_view_live.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: GLUE-ADAPTER the texts (system_message.dat), the page's words and the pixel font for the verified draw
// functions (game/menu_view.cpp); no game-behaviour decision here.

#include "game/menu_view_live.h"
#include "game/text_room.h"
#include "game/imode_sys.h"
#include "game/field_menu_session.h"
#include "game/pad_layout.h"

#include <cmath>

#include "game/sprite_list.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>

#include "game/menu_page.h"
#include "game/save_live.h"
#include "game/text_host.h"
#include "render/bitmap_font.h"

namespace ffd::game {

namespace {

namespace mc = menucls;

// PARITY: GLUE-ADAPTER the message tables, the names and the port's font for the VERIFIED view model
struct LiveTexts final : mc::ViewTexts {
    GameCore &game;
    const ability::GameState &g;
    const MenuViewSource &src;
    mc::ViewState &s;
    LiveTexts(GameCore &gc, const ability::GameState &state, const MenuViewSource &source, mc::ViewState &vs)
        : game(gc), g(state), src(source), s(vs) {}

    std::string Raw(int32_t n) override {
        if (std::string pad_line; pad::SystemPadLine(n, &pad_line)) return pad_line;  // PARITY: ENHANCEMENT (T35)
        return std::string(game.assets().Msg(n));
    }
    // The system messages the menus show name the user value / message only.
    // PARITY: GLUE-ADAPTER the menu's user values / messages (SetUserValue / SetUserMessage) for the VERIFIED tag parser
    LiveTextHost Host() const {
        LiveTextHost h;
        h.game = &game;
        h.user_value = [&v = s](int32_t i) { return i >= 0 && i < 16 ? v.value[static_cast<size_t>(i)] : 0; };
        h.user_message = [&v = s](int32_t i) { return i >= 0 && i < 16 ? text::CStr(v.message[static_cast<size_t>(i)]) : text::CStr(); };
        h.member_name = src.member_name;
        return h;
    }
    std::string System(int32_t n, int32_t) override {
        LiveTextHost h = Host();
        return text::GetSystemMessage(h, Raw(n));
    }
    std::string ParseOneLine(const std::string &t) override {
        LiveTextHost h = Host();
        return text::StrParseMessageOneLine(h, t);
    }
    std::string Record(Table t, int32_t id, bool desc) override {
        static constexpr size_t kTable[5] = {6, 8, 5, 9, 7};  // items, magic, commands, passives, jobs
        const GameAssets &a = game.assets();
        return a.PairName(kTable[t], id, desc ? 1 : 0);
    }
    std::string MapName(int32_t) override { return src.map_name; }
    std::string RosterName(int32_t member) override { return src.member_name ? src.member_name(member) : std::string(); }
    std::string Member(const uint8_t *member, int32_t value, int32_t k) override {
        // PARITY: GLUE-ADAPTER the names GetUserMemberString asks for
        struct Names final : mc::MemberNames {
            LiveTexts &t;
            int32_t id;
            Names(LiveTexts &x, int32_t i) : t(x), id(i) {}
            const uint8_t *record = nullptr;
            std::string Name() override {
                if (t.src.own_names && record)
                    return t.game.assets().SavedName(id, {reinterpret_cast<const char *>(record), strnlen(reinterpret_cast<const char *>(record), 0x2f)});
                return t.RosterName(id);
            }
            std::string JobName(int32_t job) override { return t.Record(kJob, job, false); }
            std::string System(int32_t n) override { return t.System(n, 0); }
        } names(*this, member ? static_cast<int8_t>(member[0x30]) : -1);
        names.record = member;
        return mc::GetUserMemberString(g, member, value, k, names);
    }
    // (The port places and wraps the texts itself: one line here.)
    std::vector<std::string> Wrap(const std::string &t, int32_t, int32_t *w, int32_t *h) override {
        *w = Width(t);
        *h = FontSize();
        std::string one = t;
        std::replace(one.begin(), one.end(), '\n', ' ');
        return {one};
    }
    int32_t Width(const std::string &t) override { return render::BitmapFont::TextWidth(t, 2); }
    int32_t GfxWidth(const std::string &t) override { return Width(t); }
    int32_t WidthR(const std::string &t, int32_t w) override { return std::min(w, Width(t)); }
    int32_t FontSize() override { return 16; }
    float LineSize() override { return 16.f; }
    bool HasFont() override { return true; }
    std::optional<std::string> Help(int32_t line) const {
        if (line == -2) return {};
        return ffd::game::HelpLine(game, line);  // (table 2; T7's pad lines in place of the touch screen's)
    }
    std::optional<std::string> HelpTitle(int32_t column) override {
        return src.help ? Help(mc::GetHelpMessageColumn(*src.help, column)) : std::nullopt;
    }
    std::optional<std::string> HelpLine(int32_t column, int32_t page, int32_t line) override {
        return src.help ? Help(mc::GetHelpMessageLine(*src.help, column, page, line)) : std::nullopt;
    }
    std::string Story(int32_t n) override { return src.story ? src.story(n) : std::string(); }
};

// PARITY: GLUE-ADAPTER IsSaveEnabled for the view model
struct LiveHost final : mc::Host {
    const MenuViewSource &src;
    explicit LiveHost(const MenuViewSource &s) : src(s) {}
    int32_t Call(mc::Fn f, std::initializer_list<int32_t>) override { return f == mc::kIsSaveEnabled && src.save_enabled; }
    void Sprintf(const char *, std::initializer_list<int32_t>) override {}
};

const std::vector<uint8_t> &LayoutData(GameCore &game) {  // GameClass+0x4de60 (LoadMessageData's layout.dat)
    static std::vector<uint8_t> data;
    if (data.empty() && game.assets().obb && !game.assets().obb->Read("layout.dat", &data)) {
        std::printf("menu: layout.dat: not in the archive\n");
        data.assign(2, 0);
    }
    return data;
}

template <class Fn>
MenuView Record(GameCore &game, mc::Menu &menu, ability::GameState &g, const MenuViewSource &src, Fn draw) {
    MenuView out;
    mc::ViewState s;
    s.layout = &LayoutData(game);
    s.ticks = src.ticks;
    s.extra_rows = src.extra_rows;
    s.name_prompt = src.name_prompt;
    s.play_ms = static_cast<int64_t>(src.play_seconds) * 1000;
    LiveTexts texts(game, g, src, s);
    LiveHost host(src);
    mc::Ctx c{menu, g, host};
    mc::View v{c, s, texts, out, src.world};
    draw(v);
    return out;
}

}  // namespace

const MenuView::Entry *MenuView::Find(int32_t id) const {
    const auto it = records_.find(id);
    return it == records_.end() ? nullptr : &it->second;
}
std::string MenuView::Text(int32_t id) const {
    const Entry *e = Find(id);
    std::string s;
    if (!e) return s;
    if (id == 0x29 && e->text.size() >= 2)  // (the play time is drawn from the right: minutes, the blinking ':', hours)
        return e->text.back() + (e->text.size() == 3 ? e->text[1] : " ") + e->text[0];
    for (const std::string &t : e->text) s += t;
    return s;
}
int32_t MenuView::Color(int32_t id) const {
    const Entry *e = Find(id);
    return e ? e->color : -1;
}
const MenuView::Line *MenuView::FindRow(int32_t kind, int32_t index) const {
    for (const Line &r : rows_)
        if (r.kind == kind && r.index == index) return &r;
    return nullptr;
}
std::string MenuView::RowText(int32_t kind, int32_t index, size_t k) const {
    const Line *r = FindRow(kind, index);
    return r && k < r->text.size() ? r->text[k] : std::string();
}

std::string MenuView::RowRecord(int32_t kind, int32_t index, int32_t record, int32_t *color) const {
    const Line *r = FindRow(kind, index);
    std::string s;
    for (size_t i = 0; r && i < r->text.size(); ++i) {
        if (r->record[i] != record) continue;
        if (s.empty() && color) *color = r->color[i];
        s = record == 0x138 ? r->text[i] + s : s + r->text[i];  // (the play time is drawn from the right)
    }
    return s;
}

void MenuView::Row(int32_t kind, int32_t index) {
    row_ = -1;
    if (kind < 0) return;
    for (size_t i = 0; i < rows_.size(); ++i)
        if (rows_[i].kind == kind && rows_[i].index == index) row_ = static_cast<int32_t>(i);
    if (row_ >= 0) return;
    rows_.push_back({});
    rows_.back().kind = kind;
    rows_.back().index = index;
    row_ = static_cast<int32_t>(rows_.size()) - 1;
}

void MenuView::Op(mc::ViewOp op, std::initializer_list<int32_t> a) {
    const int32_t *v = a.begin();
    if (op == mc::kVColor) color_ = v[0];
    if (op == mc::kVMapPicture || op == mc::kVIconAt || op == mc::kVIconAnime ||
        (op == mc::kVGfxFill && row_ >= 0 && rows_[static_cast<size_t>(row_)].kind == mc::kRowPlace))
        map_.push_back({op, a});
    if (op == mc::kVLayoutCursor && v[0] == 0 && row_ >= 0) rows_[static_cast<size_t>(row_)].cursor = 1;
    if (op == mc::kVAnm && row_ >= 0) rows_[static_cast<size_t>(row_)].anm.push_back(v[0]);
    if (op != mc::kVIcon && op != mc::kVCell) return;
    Line *r = row_ >= 0 ? &rows_[static_cast<size_t>(row_)] : nullptr;
    if (op == mc::kVCell && v[0] == 0) {  // DrawCursor
        if (r) r->cursor = (v[5] & 0xff) == 0xff ? 1 : v[5] & 0xff;
        return;
    }
    if (record_ >= 0) records_[record_].icon.push_back(v[0]);
    if (r) r->icon.push_back(v[0]);
    if (record_ < 0 && !r && op == mc::kVCell) loose_icons_.push_back(v[0]);  // (not the L / R arrows, DrawIcon's)
}

void MenuView::Text(mc::ViewOp, const std::string &s, std::initializer_list<int32_t>) {
    ++texts_;
    if (record_ >= 0) {
        Entry &e = records_[record_];
        e.text.push_back(s);
        e.color = color_;
    }
    if (record_ < 0 && row_ < 0) loose_text_ = s;
    if (row_ >= 0) {
        Line &r = rows_[static_cast<size_t>(row_)];
        r.text.push_back(s);
        r.color.push_back(color_);
        r.record.push_back(record_);
    }
}

MenuView RecordMenu(GameCore &game, mc::Menu &menu, ability::GameState &g, const MenuViewSource &src) {
    return Record(game, menu, g, src, [](mc::View &v) { mc::DrawMenu(v); });
}

MenuView RecordShop(GameCore &game, mc::Menu &menu, ability::GameState &g, const MenuViewSource &src) {
    return Record(game, menu, g, src, [](mc::View &v) {
        mc::DrawShopTitles(v);
        mc::DrawShop(v);
    });
}

MenuView RecordMember(GameCore &game, mc::Menu &menu, ability::GameState &g, const MenuViewSource &src, int32_t member,
                      int32_t kind) {
    if (member < 0 || member >= ability::kRosterSize) return {};
    const uint8_t *m = g.roster[static_cast<size_t>(member)].data();
    return Record(game, menu, g, src, [m, kind](mc::View &v) { mc::DrawMemberInfo(v, m, 0, 0, 0, kind); });
}

MenuView RecordSave(GameCore &game, const saveflow::State &flow, const std::function<void(mc::SaveView &)> &draw) {
    struct Names final : mc::SaveTexts {
        const GameAssets &a;
        explicit Names(const GameAssets &x) : a(x) {}
        std::optional<std::string> Scenario(Table t, int32_t n) override {  // SettingMessageData @ 0x3dd5bc: table 11's three texts
            return std::string(a.messages.GetField(11, n, a.language, 3, t == kTitle ? 1 : t == kSubtitle ? 2 : 0));
        }
        int32_t Places() override { return 0x7fffffff; }  // (the message table answers "" past its end)
        std::string Place(int32_t n) override { return std::string(a.messages.Get(10, n, a.language)); }
    } names(game.assets());
    auto menu = std::make_unique<mc::Menu>();
    auto g = std::make_unique<ability::GameState>();
    SaveStore &store = game.saves();
    g->t = store.base().g.t;  // (the jobs' tables: LoadSaveInfo ran)
    MenuViewSource src;
    src.ticks = static_cast<int>(game.ticks());
    src.own_names = true;
    return Record(game, *menu, *g, src, [&](mc::View &v) {
        v.s.language = static_cast<int32_t>(game.assets().language);
        mc::SaveView s{v, flow, store.slots, names, {}, false, 0, 0, 0, 0, 0, 640, nullptr};
        s.scenarios = store.scenarios().count();
        s.scenario_flags = store.scenarios().Word(0x1a0ec);
        s.steps = static_cast<int32_t>(game.ticks());
        draw(s);
    });
}

MenuView RecordDialog(GameCore &game, const mc::Dialog &d, int ticks) {
    auto menu = std::make_unique<mc::Menu>();
    auto g = std::make_unique<ability::GameState>();
    MenuViewSource src;
    src.ticks = ticks;
    return Record(game, *menu, *g, src, [&d](mc::View &v) { mc::DialogDraw(v, d); });
}

int32_t LayoutParam(GameCore &game, int32_t record, int32_t k) {
    mc::ViewState s;
    s.layout = &LayoutData(game);
    return mc::GetLayoutDataParam(s, record, k);
}

render::Color ViewColor(int32_t rgba) {
    const uint32_t c = static_cast<uint32_t>(rgba);
    const auto f = [c](int shift) { return static_cast<float>(c >> shift & 0xff) / 255.f; };
    return {f(24), f(16), f(8), f(0)};
}

// MtxAnmData::DrawUVData of GameClass+0x4de58 (sysanm.dat's first block: s32 offset of the header {s32 animes, s16 cells,
// s16 images}, s32 offset of the cells {s16 image, x, y, w, h}).
static const std::vector<sprites::Cell> &MenuCells(GameCore &game) {
    static std::vector<sprites::Cell> cells;
    if (cells.empty()) {
        std::vector<uint8_t> d;
        cells.resize(1);
        if (game.assets().obb && game.assets().obb->Read("sysanm.dat", &d) && d.size() > 0x40) {
            const size_t blk = static_cast<size_t>(ability::S32(&d[4]));
            const size_t head = blk + static_cast<size_t>(ability::S32(&d[blk])), at = blk + static_cast<size_t>(ability::S32(&d[blk + 4]));
            const size_t n = static_cast<size_t>(ability::S16(&d[head + 4]));
            if (at + 10 * n <= d.size()) {
                cells.resize(n);
                for (size_t i = 0; i < n; ++i) {
                    const auto v = [&](size_t k) { return static_cast<int16_t>(ability::S16(&d[at + 10 * i + 2 * k])); };
                    cells[i] = {v(0), v(1), v(2), v(3), v(4)};
                }
            }
        }
    }
    return cells;
}

// PARITY: GLUE-ADAPTER GameClass::GetIconRect (VERIFIED sprites::GetUVDataSize; no such icon: the callers' zeros)
void MenuIconRect(GameCore &game, int32_t icon, int32_t *r) {
    std::fill(r, r + 4, 0);
    sprites::GetUVDataSize(MenuCells(game), icon, r);
}

// PARITY: GLUE-ADAPTER GameClass::GetIconSize
void MenuIconSize(GameCore &game, int32_t icon, int32_t *w, int32_t *h) {
    int32_t r[4];
    MenuIconRect(game, icon, r);
    *w = r[2], *h = r[3];
}

// PARITY: GLUE-ADAPTER GameClass::DrawIcon (VERIFIED sprites::DrawIcon / DrawUVData) on the port's sheet. Image 1: five cells of the
// touch pad and the scroll bar, no page's content
void DrawMenuIcon(GameCore &game, int32_t icon, float x, float y, float alpha) {
    static const std::vector<uint8_t> loaded{1, 0};
    const sprites::IconCall c = sprites::DrawIcon(icon, x, y, 0, 0, static_cast<int32_t>(std::lround(alpha * 255.f)), -1);
    sprites::CellDraw d;
    if (!sprites::DrawUVData(MenuCells(game), loaded, c.id, c.x, c.y, c.color, c.anchor, c.flip, &d)) return;
    syspic::DrawRegion(game.assets(), 0, game.assets().sysimg0, {static_cast<int>(d.u), static_cast<int>(d.v), static_cast<int>(d.w), static_cast<int>(d.h)},
                       d.x, d.y, false, ViewColor(d.color));  // (i-mode's drawing when the table has one: game/imode_sys.h)
    if (textroom::On()) {  // (C2: the icon's drawn box for the layout rules)
        const auto b = syspic::LastBox();
        textroom::Icon(b[0], b[1], b[2], b[3]);
    }
}

// PARITY: ENHANCEMENT T71 (Milestone 194): the title's (C) sign at the pixel font's size (the same cell, i-mode's drawing at 1 x; no new picture)
int32_t DrawMenuIconSmall(GameCore &game, int32_t icon, float x, float y, int32_t *w, bool draw) {
    static const std::vector<uint8_t> loaded{1, 0};
    const sprites::IconCall c = sprites::DrawIcon(icon, 0, 0, 0, 0, 255, -1);
    sprites::CellDraw d;
    *w = 0;
    if (!sprites::DrawUVData(MenuCells(game), loaded, c.id, c.x, c.y, c.color, c.anchor, c.flip, &d)) return 0;
    const render::Rect src{static_cast<int>(d.u), static_cast<int>(d.v), static_cast<int>(d.w), static_cast<int>(d.h)};
    syspic::Hit hit;
    if (syspic::Find(game.assets(), 0, d.u, d.v, d.w, d.h, &hit)) {
        *w = static_cast<int32_t>(hit.src[2]);
        if (draw) {
            render::DrawSpriteRegion(*hit.tex, {static_cast<int>(hit.src[0]), static_cast<int>(hit.src[1]), static_cast<int>(hit.src[2]), static_cast<int>(hit.src[3])},
                                     render::SnapPx(x), render::SnapPx(y), 1.f, false, ViewColor(d.color));
        }
        return static_cast<int32_t>(hit.src[3]);
    }
    *w = src.w / 2;
    if (draw && game.assets().sysimg0.id) render::DrawSpriteRegion(game.assets().sysimg0, src, render::SnapPx(x), render::SnapPx(y), 0.5f, false, ViewColor(d.color));
    return src.h / 2;
}

}  // namespace ffd::game
