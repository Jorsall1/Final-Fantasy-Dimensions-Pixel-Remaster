// text_room.cpp -- see text_room.h.
//
// This software may be modified and distributed under the terms of the MIT license.

#include "game/text_room.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <regex>
#include <set>
#include <string>
#include <vector>

#include "render/bitmap_font.h"
#include "render/gles1_renderer.h"

namespace ffd::game::textroom {

namespace {
struct Win {
    int x, y, w, h;
    std::string screen;
    size_t first_text;  // texts drawn before it are not its
    bool moving = false;  // T39: its text block moves (NoCentreNext)
    bool may_empty = false;  // C2: MayBeEmptyNext
};
bool g_no_centre = false, g_may_empty = false;
struct Ink {
    std::string text;
    int l, t, r, b;  // i-mode px, inclusive
    bool scale_ok;
    int win;  // -1: in no window
    int ct = 0, cb = 0;  // T39: the line's cell, i-mode px: "Ag"'s ink at the same place (cap top .. descender bottom, shadow too)
    int pen = 0;  // C2: the pen's x (i-mode px): a list column's rows start at the same pen x whatever their first letter
    int pen_y = 0;  // C2: the line's top (i-mode px), for the letters' own boxes
    bool shadow = false;
};
std::vector<Win> g_wins;
std::vector<Ink> g_texts;
bool g_clip = false;  // T105: the ink of the texts drawn now is cut at [g_clip_l, g_clip_r] (i-mode px)
int g_clip_l = 0, g_clip_r = 0;
struct Pic {
    std::string source;
    int l, t, r, b;  // i-mode px, inclusive
    bool scale_ok, imode;
    size_t wins;  // windows drawn before it
};
std::vector<Pic> g_pics;
struct Box {
    int l, t, r, b;  // i-mode px, inclusive
    size_t wins = 0, texts = 0;  // windows / texts drawn before it
};
std::vector<Box> g_hands, g_icons;  // C2 (Milestone 190)
uint64_t g_tick = 0;  // C2: the logic tick of the frame being checked
unsigned long long g_count = 0, g_bad = 0, g_pictures = 0;

// PARITY: ENHANCEMENT test log
void Report(const char *kind, const Ink &a, const Win &w) {
    static std::set<std::string> seen;
    char b[320];
    std::snprintf(b, sizeof b, "textroom: %s %s '%s' ink %d %d %d %d win %d %d %d %d\n", w.screen.c_str(), kind, a.text.c_str(), a.l, a.t, a.r,
                  a.b, w.x, w.y, w.w, w.h);
    if (seen.insert(b).second) {
        ++g_bad;
        std::fputs(b, stdout);
    }
}

// T60's "gap" / "slash" rules: the menu pages; T67 (Milestone 175): the Load / Save / Resume pages too.
// PARITY: ENHANCEMENT test log
bool GapScreen(const std::string &screen) { return screen == "menu" || screen == "save"; }

// PARITY: ENHANCEMENT test log
void Summary() { std::printf("textroom: %llu texts in windows, %llu violations, %llu pictures in windows\n", g_count, g_bad, g_pictures); }

// PARITY: ENHANCEMENT test hook: every text drawn (render::BitmapFont's check hook)
void OnText(std::string_view text, float x, float y, int scale, const render::Color &, bool shadow) {
    float k = 1.f;
    render::MapPoint(&x, &y, &k);
    const float px = static_cast<float>(scale) * k;  // layout px per font px
    const bool scale_ok = std::fabs(px - 2.f) < 0.01f;
    size_t from = 0;
    for (int line = 0; from <= text.size(); ++line) {
        const size_t nl = text.find('\n', from);
        const std::string_view one = text.substr(from, nl == std::string_view::npos ? std::string_view::npos : nl - from);
        int l = 0, t = 0, r = 0, b = 0;
        if (render::BitmapFont::InkBox(one, &l, &t, &r, &b)) {
            if (shadow) ++r, ++b;
            const float ly = y + static_cast<float>(line * render::BitmapFont::kCellH) * px;
            const auto ip = [](float v) { return static_cast<int>(std::floor(v * 0.5f + 0.001f)); };
            int il = ip(x + static_cast<float>(l) * px), ir = ip(x + static_cast<float>(r + 1) * px) - 1;
            if (g_clip) {  // (T105: what the clip lets through)
                il = std::max(il, g_clip_l), ir = std::min(ir, g_clip_r);
                if (il > ir) {
                    if (nl == std::string_view::npos) break;
                    from = nl + 1;
                    continue;
                }
            }
            g_texts.push_back({std::string(one), il, ip(ly + static_cast<float>(t) * px), ir, ip(ly + static_cast<float>(b + 1) * px) - 1, scale_ok, -1});
            g_texts.back().pen = ip(x), g_texts.back().pen_y = ip(ly), g_texts.back().shadow = shadow;
            int cl = 0, ct = 0, cr = 0, cb = 0;
            if (render::BitmapFont::InkBox("Ag", &cl, &ct, &cr, &cb)) {
                if (shadow) ++cb;
                g_texts.back().ct = ip(ly + static_cast<float>(ct) * px), g_texts.back().cb = ip(ly + static_cast<float>(cb + 1) * px) - 1;
            }
        }
        if (nl == std::string_view::npos) break;
        from = nl + 1;
    }
}
}  // namespace

// PARITY: ENHANCEMENT (Milestone 158, T39) the screens whose boxes hold a text block centred up and down (not the menu pages' lists)
bool VCentred(const std::string &screen) {
    static const std::set<std::string> kScreens{"dialog", "fieldwin", "sentence", "choice", "pause"};  // (the banner: its own ink rule, check_frames.py, M153)
    return kScreens.count(screen) != 0;
}

// PARITY: ENHANCEMENT test switch
bool On() {
    static const bool on = std::getenv("FFD_TEXTROOM_LOG") != nullptr;
    return on;
}

// PARITY: ENHANCEMENT test switch
bool Canary(const char *name) {
    static const char *c = std::getenv("FFD_TEXTROOM_CANARY");
    return c && !std::strcmp(c, name);
}

// PARITY: ENHANCEMENT test log
void NoCentreNext() { g_no_centre = On(); }
// PARITY: ENHANCEMENT test log
void MayBeEmptyNext() { g_may_empty = On(); }

// PARITY: ENHANCEMENT test log
void Window(int x, int y, int w, int h, const char *screen) {
    if (!On()) return;
    static bool hooked = false;
    if (!hooked) {
        hooked = true;
        render::BitmapFont::SetCheckHook(&OnText);
        std::atexit(&Summary);
    }
    g_wins.push_back({x, y, w, h, screen ? screen : "other", g_texts.size(), g_no_centre, g_may_empty});
    g_no_centre = g_may_empty = false;
}

// PARITY: ENHANCEMENT test log (T77)
void Picture(float x, float y, float w, float h, float px, bool imode, std::string_view source) {
    if (!On()) return;
    float x1 = x + w, y1 = y + h, k = 1.f, k1 = 1.f;
    render::MapPoint(&x, &y, &k);
    render::MapPoint(&x1, &y1, &k1);
    const auto ip = [](float v) { return static_cast<int>(std::floor(v * 0.5f + 0.001f)); };
    const size_t slash = source.find_last_of('/');
    g_pics.push_back({std::string(slash == std::string_view::npos ? source : source.substr(slash + 1)), ip(x), ip(y), ip(x1) - 1, ip(y1) - 1,
                      std::fabs(px * k - 2.f) < 0.01f, imode, g_wins.size()});
}

// PARITY: ENHANCEMENT test log (C2, Milestone 190): a layout box in i-mode px
static Box MapBox(float x, float y, float w, float h) {
    float x1 = x + w, y1 = y + h, k = 1.f, k1 = 1.f;
    render::MapPoint(&x, &y, &k);
    render::MapPoint(&x1, &y1, &k1);
    const auto ip = [](float v) { return static_cast<int>(std::floor(v * 0.5f + 0.001f)); };
    return {ip(x), ip(y), ip(x1 - 0.01f), ip(y1 - 0.01f), g_wins.size(), g_texts.size()};
}
// PARITY: ENHANCEMENT test log (C2)
void Hand(float x, float y, float w, float h) {
    if (On()) g_hands.push_back(MapBox(x, y, w, h));
}
// PARITY: ENHANCEMENT test log (C2)
void Icon(float x, float y, float w, float h) {
    if (On()) g_icons.push_back(MapBox(x, y, w, h));
}

// PARITY: ENHANCEMENT test log (T77: the member pictures' rules)
static void CheckPictures() {
    std::vector<int> win(g_pics.size(), -1);
    for (size_t p = 0; p < g_pics.size(); ++p) {
        const Pic &a = g_pics[p];
        const Ink ink{a.source, a.l, a.t, a.r, a.b, true, -1};
        const int cx = (a.l + a.r) / 2, cy = (a.t + a.b) / 2;
        for (int i = static_cast<int>(std::min(a.wins, g_wins.size())) - 1; i >= 0 && win[p] < 0; --i) {
            const Win &w = g_wins[static_cast<size_t>(i)];
            if (cx >= w.x && cx < w.x + w.w && cy >= w.y && cy < w.y + w.h) win[p] = i;
        }
        if (win[p] < 0) {
            for (const Win &w : g_wins)
                if (w.screen == "save" || w.screen == "menu" || w.screen == "shop") {
                    Report("picoutside", ink, w);
                    break;
                }
            continue;
        }
        const Win &w = g_wins[static_cast<size_t>(win[p])];
        ++g_pictures;
        if (!a.imode) Report("picandroid", ink, w);
        if (!a.scale_ok) Report("picscale", ink, w);
        // (the frame's 3 lines are x .. x + 2 and x + w - 3 .. x + w - 1: the picture inside them)
        if (a.l < w.x + 3 || a.r > w.x + w.w - 4 || a.t < w.y + 3 || a.b > w.y + w.h - 4) Report("picframe", ink, w);
        for (size_t q = 0; q < p; ++q) {
            const Pic &b = g_pics[q];
            if (win[q] == win[p] && a.l <= b.r && b.l <= a.r && a.t <= b.b && b.t <= a.b) Report("picover", ink, w);
            // (T120 (9b) NO TWO TOUCH, Milestone 187: two pictures of one window above each other keep at least one i-mode px of
            //  clear space between their cells -- the ink lies inside the cell, so the ink keeps it too)
            else if (win[q] == win[p] && a.l <= b.r && b.l <= a.r && (a.t == b.b + 1 || b.t == a.b + 1)) Report("picgap", ink, w);
        }
    }
}

// PARITY: ENHANCEMENT test log (Milestone 179, T88): a row of buttons under a window -- two or more boxes at most kButtonMaxH tall at the
// same top and height, the window above 2 i-mode px over them (its bottom + 2 = their top) and across them -- is even: the boxes equally
// wide ("buttons" width), 2 px apart ("buttons" gap), the row's outer edges the window's ("buttons" edge), each label centred left /
// right within 1 px ("buttons" centre). Not the battle's windows (T22's own design). FFD_TEXTROOM_CANARY=buttons: the first box of each
// row 1 px narrower here (the check must fail).
static void Buttons() {
    constexpr int kButtonMaxH = 26;
    std::vector<bool> done(g_wins.size(), false);
    for (size_t i = 0; i < g_wins.size(); ++i) {
        const Win &w0 = g_wins[i];
        if (done[i] || w0.h > kButtonMaxH || w0.screen == "battle") continue;
        std::vector<size_t> row;
        for (size_t j = i; j < g_wins.size(); ++j) {
            const Win &w = g_wins[j];
            if (!done[j] && w.y == w0.y && w.h == w0.h && w.screen == w0.screen) {
                bool twin = false;  // (the same box drawn twice in a frame is one)
                for (size_t k : row) twin = twin || (g_wins[k].x == w.x && g_wins[k].w == w.w);
                done[j] = true;
                if (!twin) row.push_back(j);
            }
        }
        if (row.size() < 2) continue;
        std::sort(row.begin(), row.end(), [](size_t a, size_t b) { return g_wins[a].x < g_wins[b].x; });
        std::vector<Win> r;
        for (size_t k : row) r.push_back(g_wins[k]);
        if (Canary("buttons")) r[0].w -= 1;
        const Win *above = nullptr;
        for (const Win &w : g_wins)
            if (w.screen == w0.screen && w.h > kButtonMaxH && w.y + w.h + 2 == w0.y && w.x <= r.front().x + 2 &&
                w.x + w.w >= r.back().x + r.back().w - 2)
                above = &w;
        if (!above) continue;
        std::string names;
        for (size_t k : row)
            for (const Ink &a : g_texts)
                if (a.win == static_cast<int>(k) && names.find(a.text) == std::string::npos) names += (names.empty() ? "" : " | ") + a.text;
        const auto report = [&](const char *what, int l, int rr, const Win &w) {
            Ink a;
            a.text = std::string(what) + " " + names.substr(0, 100);
            a.l = l, a.t = w0.y, a.r = rr, a.b = w0.y + w0.h - 1, a.scale_ok = true, a.win = -1;
            Report("buttons", a, w);
        };
        const int left = r.front().x, right = r.back().x + r.back().w - 1;
        for (size_t k = 1; k < r.size(); ++k) {
            if (r[k].w != r[0].w) report("width", left, right, *above);
            if (r[k].x - (r[k - 1].x + r[k - 1].w) != 2) report("gap", left, right, *above);
        }
        if (r.front().x != above->x || r.back().x + r.back().w != above->x + above->w) report("edge", left, right, *above);
        for (size_t k : row) {  // (a chosen label's yellow copy, 1 px up-left of the first drawn text, is left out)
            int l = 1 << 30, rr = -(1 << 30);
            std::set<std::string> drawn;
            for (const Ink &a : g_texts)
                if (a.win == static_cast<int>(k) && drawn.insert(a.text).second) l = std::min(l, a.l), rr = std::max(rr, a.r);
            const Win &b = g_wins[k];
            if (l <= rr && std::abs((l - b.x) - (b.x + b.w - 1 - rr)) > 1) report("centre", l, rr, b);
        }
    }
}


// PARITY: ENHANCEMENT (Milestone 181, T105) the scroll of a text too long for its room: hold 1 s, 40 layout px (20 i-mode px) a second to
// the end, hold 1 s, back to the start
float Marquee(float text_w, float room_w, double seconds) {
    if (text_w <= room_w) return 0.f;
    static const bool frozen = [] { const char *c = std::getenv("FFD_T105_CANARY"); return c && std::string(c) == "frozen"; }();
    if (frozen) return 0.f;
    const double over = static_cast<double>(text_w - room_w), run = over / 40.0, cycle = 1.0 + run + 1.0;
    const double t = std::fmod(std::max(0.0, seconds), cycle);
    const double off = t < 1.0 ? 0.0 : t < 1.0 + run ? (t - 1.0) * 40.0 : over;
    return static_cast<float>(std::floor(off * 0.5) * 2.0);  // (whole i-mode px)
}

// PARITY: ENHANCEMENT (Milestone 181, T105) THE ONE RULE's drawing: one line, clipped to its room, scrolled
void FitLine(const render::BitmapFont &font, int win_h, const render::Viewport &vp, const std::string &text, float x, float y, float room_w,
             int scale, const render::Color &color, const render::Color &shadow, double seconds) {
    const float w = static_cast<float>(render::BitmapFont::TextWidth(text, scale)) + 2.f;  // (the shadow's column)
    if (w <= room_w) return font.Draw(text, x, y, scale, color, shadow);
    const float off = Marquee(w, room_w, Since(text, x, y, seconds));  // (T138: from its start)
    render::ClipRect(win_h, vp, x, y - 4.f, x + room_w, y + 24.f);
    if (On()) {
        float cx0 = x, cy = y, k = 1.f, cx1 = x + room_w;
        render::MapPoint(&cx0, &cy, &k);
        float cy1 = y;
        render::MapPoint(&cx1, &cy1, &k);
        g_clip = true, g_clip_l = static_cast<int>(std::floor(cx0 * 0.5f + 0.001f)), g_clip_r = static_cast<int>(std::floor(cx1 * 0.5f + 0.001f)) - 1;
        std::printf("textroom: scroll '%s' room %d offset %d\n", text.c_str(), static_cast<int>(room_w / 2.f), static_cast<int>(off / 2.f));
    }
    font.Draw(text, x - off, y, scale, color, shadow);
    g_clip = false;
    render::ClipOff();
}

// PARITY: ENHANCEMENT (Milestone 184, T72 / T105) the same clip for a caller that draws its own text (a chosen row's two copies)
void ClipBegin(int win_h, const render::Viewport &vp, float x, float y, float room_w) {
    render::ClipRect(win_h, vp, x, y - 4.f, x + room_w, y + 24.f);
    if (!On()) return;
    float cx0 = x, cy = y, k = 1.f, cx1 = x + room_w, cy1 = y;
    render::MapPoint(&cx0, &cy, &k);
    render::MapPoint(&cx1, &cy1, &k);
    g_clip = true, g_clip_l = static_cast<int>(std::floor(cx0 * 0.5f + 0.001f)), g_clip_r = static_cast<int>(std::floor(cx1 * 0.5f + 0.001f)) - 1;
}
// PARITY: ENHANCEMENT (Milestone 193, T110 / T117) whole letters: the count
int Glyphs(std::string_view t) {
    int n = 0;
    for (const char c : t) n += (static_cast<unsigned char>(c) & 0xc0) != 0x80;
    return n;
}
// PARITY: ENHANCEMENT (Milestone 193, T110 / T117) whole letters: the cut
std::string Letters(std::string_view t, int from, int n) {
    std::string out;
    int k = -1;
    for (const char c : t) {
        if ((static_cast<unsigned char>(c) & 0xc0) != 0x80) ++k;
        if (k >= from + n) break;
        if (k >= from) out += c;
    }
    return out;
}
// PARITY: ENHANCEMENT (Milestone 193, T110 / T117) whole letters: the hover scroll's step (T105's speed, one letter at a time)
int LetterShift(int over, double seconds) {
    if (over <= 0) return 0;
    const double run = 0.3 * over, cycle = 1.0 + run + 1.0, t = std::fmod(std::max(0.0, seconds), cycle);
    return t < 1.0 ? 0 : t < 1.0 + run ? std::min(over, static_cast<int>((t - 1.0) / 0.3) + 1) : over;
}
namespace {
struct SinceEntry {
    double start = 0.0;
    uint64_t frame = 0;
};
std::map<std::string, SinceEntry> g_since;
uint64_t g_frame = 1;  // (EndFrame counts the drawn frames)
}  // namespace

// PARITY: ENHANCEMENT (Milestone 197, T138) see the header
double Since(const std::string &text, float x, float y, double seconds) {
    static const bool canary = [] { const char *c = std::getenv("FFD_T138_CANARY"); return c && std::string(c) == "global"; }();
    static const bool log = std::getenv("FFD_T138_LOG") != nullptr;  // ("t138: start '<text>' <x>,<y> <returned seconds>": block t138)
    const std::string key = text + '\x01' + std::to_string(static_cast<int>(std::lround(x))) + ',' + std::to_string(static_cast<int>(std::lround(y)));
    auto it = g_since.find(key);
    if (it == g_since.end() || it->second.frame + 1 < g_frame || seconds < it->second.start) {
        SinceEntry &e = g_since[key];
        e.start = seconds;
        e.frame = g_frame;
        if (log) std::printf("t138: start '%s' %.0f,%.0f %.3f\n", text.c_str(), x, y, canary ? seconds : 0.0);
        return canary ? seconds : 0.0;
    }
    it->second.frame = g_frame;
    return canary ? seconds : seconds - it->second.start;
}

// PARITY: ENHANCEMENT (Milestone 184) the clip's end
void ClipEnd() {
    g_clip = false;
    render::ClipOff();
}


// T106 (Milestone 181): a key / button hint ("B / X: back", "L / R: member", "Confirm: move") -- the keys live on the Controls page's
// table (its cells have no "key: what" form) and the game's own help pages only.
// PARITY: ENHANCEMENT test log
bool KeyHint(const std::string &t) {
    static const std::regex re(
        R"((^|\s)(A|B|X|Y|Z|Q|E|V|L|R|LB|RB|LT|RT|Up|Down|Left|Right|Confirm|Cancel|Back|Menu|Start|Select|Esc|Enter|Tab)( / [A-Za-z]+)*: )");
    return t.find(": ") != std::string::npos && std::regex_search(t, re);
}

// C2 (Milestone 190, PHASE2.md THE AUTOMATIC CHECKERS): the layout rules over the frame's rectangles (windows, texts, pictures, icons,
// hands). FFD_LAYOUT_LOG=1: each frame's rectangles once per different frame (the survey). Canaries (FFD_C2_CANARY): handover = every
// hand 4 i-mode px right, empty = an extra empty window on every menu frame, winover = every second window 4 px left, rows = a list
// column's last row 1 px down.
// PARITY: ENHANCEMENT test log
static bool C2Canary(const char *name) {
    static const char *c = std::getenv("FFD_C2_CANARY");
    return c && !std::strcmp(c, name);
}
// PARITY: ENHANCEMENT test log
static void Layout() {
    const auto inside = [](int cx, int cy, const Win &w) { return cx >= w.x && cx < w.x + w.w && cy >= w.y && cy < w.y + w.h; };
    const auto meet = [](int l, int t, int r, int b, int l2, int t2, int r2, int b2) { return l <= r2 && l2 <= r && t <= b2 && t2 <= b; };
    const auto holder = [&](int cx, int cy) -> int {
        for (int i = static_cast<int>(g_wins.size()) - 1; i >= 0; --i)
            if (inside(cx, cy, g_wins[static_cast<size_t>(i)])) return i;
        return -1;
    };
    if (g_wins.empty()) return;
    if (C2Canary("handover"))
        for (Box &h : g_hands) h.l += 4, h.r += 4;
    if (C2Canary("empty") && g_wins.front().screen == "menu") g_wins.push_back({1, 1, 20, 20, "menu", g_texts.size(), false, false});
    if (C2Canary("winover") && g_wins.size() > 1 && g_wins[1].screen == g_wins[0].screen) g_wins[1].x = g_wins[0].x + g_wins[0].w - 4;
    // (a hand, text or icon under a window drawn after it -- a question over a page -- is hidden: not on screen, not checked)
    const auto hidden = [&](int cx, int cy, size_t wins_before) {
        for (size_t i = wins_before; i < g_wins.size(); ++i)
            if (inside(cx, cy, g_wins[i])) return true;
        return false;
    };
    const auto text_hidden = [&](size_t k) {
        const Ink &a = g_texts[k];
        for (const Win &w : g_wins)
            if (w.first_text > k && inside((a.l + a.r) / 2, (a.t + a.b) / 2, w)) return true;
        return false;
    };
    // (1) "handover": a hand's cell over a text's ink in a window or over an icon (T97 (b): the hand left of the icon, never on it)
    for (const Box &h : g_hands) {
        if (hidden((h.l + h.r) / 2, (h.t + h.b) / 2, h.wins)) continue;
        const int w = holder((h.l + h.r) / 2, (h.t + h.b) / 2);
        if (w < 0) continue;  // (a hand in no window -- the world map's map part, exact to Android, pointing at its marker -- is left out)
        const Win &at = g_wins[static_cast<size_t>(w < 0 ? 0 : w)];
        const std::string hand = "hand " + std::to_string(h.l) + " " + std::to_string(h.t) + " over ";
        // (the hand's own pixels -- icon_all's 16 x 16 cell 8,40 -- against each letter's ink box: a text whose box only reaches the
        //  hand's empty corner, or whose other letters stand there, is not under it)
        static const char *kMask[16] = {".....####.......", "....######......", "...###########..", ".#.############.", "################",
                                        "###############.", "##############..", "############....", "############....", "###########.....",
                                        "###########.....", ".#.#######......", "...###########..", "################", "###############.",
                                        ".########......."};
        const auto under = [&](int l, int t, int r, int b) {
            for (int y = std::max(t, h.t); y <= std::min(b, h.t + 15); ++y)
                for (int x = std::max(l, h.l); x <= std::min(r, h.l + 15); ++x)
                    if (kMask[y - h.t][x - h.l] == '#') return true;
            return false;
        };
        for (size_t k = 0; k < g_texts.size(); ++k) {
            const Ink &a = g_texts[k];
            if (a.win < 0 || !meet(h.l, h.t, h.r, h.b, a.l, a.t, a.r, a.b) || text_hidden(k)) continue;
            bool hit = false;
            for (size_t c = 0, n = 1; c < a.text.size() && !hit; c += n) {
                n = 1;
                while (c + n < a.text.size() && (static_cast<unsigned char>(a.text[c + n]) & 0xc0) == 0x80) ++n;  // (one character)
                int l = 0, t = 0, r = 0, b = 0;
                if (!render::BitmapFont::InkBox(std::string_view(a.text).substr(c, n), &l, &t, &r, &b)) continue;
                const int x0 = a.pen + render::BitmapFont::TextWidth(std::string_view(a.text).substr(0, c), 1);
                hit = under(x0 + l, a.pen_y + t, x0 + r + (a.shadow ? 1 : 0), a.pen_y + b + (a.shadow ? 1 : 0));
            }
            if (hit) Report("handover", Ink{hand + a.text, a.l, a.t, a.r, a.b, true, a.win}, at);
        }
        for (const Box &i : g_icons)
            if (under(i.l, i.t, i.r, i.b) && !hidden((i.l + i.r) / 2, (i.t + i.b) / 2, i.wins))
                Report("handover", Ink{hand + "icon", i.l, i.t, i.r, i.b, true, w}, at);
    }
    // (2) "empty": a window with no text, picture, icon, hand or window of its own inside it in every frame of 8 logic ticks (T97 (a):
    // never an empty frame; a window opening or closing -- its box first, its texts a few ticks later -- is not one; ticks, not frames:
    // the same at 30, 60, 240 Hz or uncapped). The world map's map part,
    // the battle's windows (gauges and the battlefield's own drawing) are not rectangles of this log: left out.
    static std::map<std::string, uint64_t> streak, now;  // (the logic tick each window's emptiness began)
    now.clear();
    for (size_t i = 0; i < g_wins.size(); ++i) {
        const Win &w = g_wins[i];
        if (w.screen == "battle" || w.screen == "worldmap" || w.screen == "other" || w.may_empty) continue;
        bool any = false;
        for (const Ink &a : g_texts) any = any || inside((a.l + a.r) / 2, (a.t + a.b) / 2, w);
        for (const Pic &p : g_pics) any = any || inside((p.l + p.r) / 2, (p.t + p.b) / 2, w);
        for (const Box &b : g_icons) any = any || inside((b.l + b.r) / 2, (b.t + b.b) / 2, w);
        for (const Box &b : g_hands) any = any || inside((b.l + b.r) / 2, (b.t + b.b) / 2, w);
        for (size_t j = 0; j < g_wins.size(); ++j)
            any = any || (j != i && inside(g_wins[j].x + g_wins[j].w / 2, g_wins[j].y + g_wins[j].h / 2, w) && g_wins[j].w * g_wins[j].h < w.w * w.h);
        if (any) continue;
        const std::string key = w.screen + " " + std::to_string(w.x) + " " + std::to_string(w.y) + " " + std::to_string(w.w) + " " + std::to_string(w.h);
        const uint64_t since = now[key] = streak.count(key) ? streak[key] : g_tick;
        if (g_tick >= since + 8) Report("empty", Ink{"", w.x, w.y, w.x + w.w - 1, w.y + w.h - 1, true, static_cast<int>(i)}, w);
    }
    streak.swap(now);
    // (3) "winover": two windows of one screen in a frame that overlap with neither holding the other
    for (size_t i = 0; i < g_wins.size(); ++i)
        for (size_t j = i + 1; j < g_wins.size(); ++j) {
            const Win &a = g_wins[i], &b = g_wins[j];
            // (a window of another screen over a page -- a question, a message, a picker -- is the original's stack: only one screen's
            //  own windows are held to this)
            if (a.screen != b.screen || !meet(a.x, a.y, a.x + a.w - 1, a.y + a.h - 1, b.x, b.y, b.x + b.w - 1, b.y + b.h - 1)) continue;
            // (the battle bar's neighbours share their 3-line border -- T22 / T28's design: one starts 3 i-mode px before the other ends)
            const int ox = std::min(a.x + a.w, b.x + b.w) - std::max(a.x, b.x);
            const int oy = std::min(a.y + a.h, b.y + b.h) - std::max(a.y, b.y);
            if (a.screen == "battle" && ((ox <= 3 && a.y == b.y) || (oy <= 3 && ox > 3))) continue;  // (side by side or one above the other)
            const bool a_holds = b.x >= a.x && b.y >= a.y && b.x + b.w <= a.x + a.w && b.y + b.h <= a.y + a.h;
            const bool b_holds = a.x >= b.x && a.y >= b.y && a.x + a.w <= b.x + b.w && a.y + a.h <= b.y + b.h;
            if (!a_holds && !b_holds)
                Report("winover", Ink{b.screen + " " + std::to_string(b.x) + "," + std::to_string(b.y) + " " + std::to_string(b.w) + "x" + std::to_string(b.h),
                                      b.x, b.y, b.x + b.w - 1, b.y + b.h - 1, true, static_cast<int>(j)}, a);
        }
    // (4) "rows": the rows of one list column (texts of one window drawn from the same pen x) evenly spaced: see the runs below
    for (size_t i = 0; i < g_wins.size(); ++i) {
        std::map<int, std::set<int>> cols;
        for (const Ink &a : g_texts)
            if (a.win == static_cast<int>(i)) cols[a.pen].insert(a.ct);
        for (auto &[l, tops] : cols) {
            if (tops.size() < 4) continue;  // (a list: four rows or more -- T26's three-line member block is its own, final design)
            std::vector<int> t(tops.begin(), tops.end());
            if (C2Canary("rows")) t.back() += 1;
            int m = 1 << 30;
            for (size_t k = 1; k < t.size(); ++k) m = std::min(m, t[k] - t[k - 1]);
            // (the rows of one list stand back to back -- each step at most the smallest + 1 i-mode px; a longer step starts another
            //  block: an empty row, the next member's block, a title. Every run of four rows or more has ONE step: 11 / 11 / 10 / 11 fails.
            //  Blocks of two or three lines -- T26's member rows 11 / 9, a file's lines -- are their pages' own design and checks)
            bool even = true;
            for (size_t a = 0; a + 1 < t.size() && even;) {
                size_t b = a;
                while (b + 1 < t.size() && t[b + 1] - t[b] <= m + 1) ++b;
                if (b - a >= 3)
                    for (size_t k = a + 1; k <= b; ++k) even = even && t[k] - t[k - 1] == t[a + 1] - t[a];
                a = b + 1;
            }
            if (!even) {
                std::string steps;
                for (size_t k = 1; k < t.size(); ++k) steps += (k > 1 ? "/" : "") + std::to_string(t[k] - t[k - 1]);
                Report("rows", Ink{"col " + std::to_string(l) + " steps " + steps, l, t.front(), l, t.back(), true, static_cast<int>(i)}, g_wins[i]);
            }
        }
    }
}

// PARITY: ENHANCEMENT test log
void EndFrame(uint64_t tick) {
    ++g_frame;  // (T138: Since()'s frames)
    if (g_since.size() > 512)
        for (auto it = g_since.begin(); it != g_since.end();) it = it->second.frame + 1 < g_frame ? g_since.erase(it) : std::next(it);
    if (!On()) return;
    g_tick = tick;
    CheckPictures();
    for (Ink &a : g_texts) {
        if (KeyHint(a.text)) {  // (T106: on every screen but the game's own help pages; in a window or not)
            const int cx = (a.l + a.r) / 2, cy = (a.t + a.b) / 2;
            const Win *at = g_wins.empty() ? nullptr : &g_wins.front();
            for (const Win &w : g_wins)
                if (cx >= w.x && cx < w.x + w.w && cy >= w.y && cy < w.y + w.h) at = &w;
            if (at && at->screen != "help") Report("keyhint", a, *at);
        }
    }
    for (Ink &a : g_texts) {
        const int cx = (a.l + a.r) / 2, cy = (a.t + a.b) / 2;
        for (int i = static_cast<int>(g_wins.size()) - 1; i >= 0; --i) {
            const Win &w = g_wins[static_cast<size_t>(i)];
            if (static_cast<size_t>(&a - g_texts.data()) < w.first_text) continue;
            if (cx >= w.x && cx < w.x + w.w && cy >= w.y && cy < w.y + w.h) {
                a.win = i;
                break;
            }
        }
        if (a.win < 0) {
            // T66 (b) (Milestone 175): on the Load / Save / Resume pages every text stands in a window (a member's row below the members'
            // window was drawn over the black background); "outside" names the page's first window
            for (const Win &w : g_wins)
                if (w.screen == "save") {
                    Report("outside", a, w);
                    break;
                }
            continue;
        }
        ++g_count;
        const Win &w = g_wins[static_cast<size_t>(a.win)];
        if (!a.scale_ok) Report("scale", a, w);
        // T79 (Milestone 176): on the Load / Save / Resume pages a file's name keeps its space ("File 3"): no word of three or more letters
        // runs straight into a digit
        if (w.screen == "save")
            for (size_t i = 3; i < a.text.size(); ++i)
                if (std::isdigit(static_cast<unsigned char>(a.text[i])) && std::isalpha(static_cast<unsigned char>(a.text[i - 1])) &&
                    std::isalpha(static_cast<unsigned char>(a.text[i - 2])) && std::isalpha(static_cast<unsigned char>(a.text[i - 3]))) {
                    Report("nospace", a, w);
                    break;
                }
        // (Milestone 156, PHASE2.md section 3 "BATTLE: THE USER'S PICTURE WINS": the battle's windows -- not its top bar -- keep the rooms
        //  of the user's guide battle_bar_guide.gif: the ink, shadow and the chosen row's yellow copy inside the frame's 3 lines with 2 free
        //  i-mode px at the sides and the top, the ink inside the frame at the bottom (the guide's fifth row stands 1 px over its frame))
        const bool guide = w.screen == "battle" && !(w.y <= 36 && w.h <= 24);
        const int side_l = guide ? 5 : 9, side_r = guide ? 6 : 10, top = guide ? 5 : 6, bottom = guide ? 4 : 7;
        if (a.l < w.x + side_l || a.r > w.x + w.w - side_r || a.t < w.y + top || a.b > w.y + w.h - bottom) Report("room", a, w);
    }
    // T39 (Milestone 158): each window's text block centred up and down: the room above its first ink equals the room below its last
    // (+-1 i-mode px). FFD_TEXTROOM_VC=1 prints every window's two gaps once (the survey); the gated screens: VCentred().
    {
        static const bool survey = std::getenv("FFD_TEXTROOM_VC") != nullptr;
        std::vector<int> top(g_wins.size(), 1 << 30), bot(g_wins.size(), -(1 << 30));
        std::vector<std::set<int>> rows(g_wins.size());
        for (const Ink &a : g_texts)
            if (a.win >= 0) top[static_cast<size_t>(a.win)] = std::min(top[static_cast<size_t>(a.win)], a.ct),
                            bot[static_cast<size_t>(a.win)] = std::max(bot[static_cast<size_t>(a.win)], a.cb),
                            rows[static_cast<size_t>(a.win)].insert(a.ct);
        for (size_t i = 0; i < g_wins.size(); ++i) {
            if (top[i] > bot[i]) continue;
            const Win &w = g_wins[i];
            const int gt = top[i] - w.y, gb = w.y + w.h - 1 - bot[i], lines = static_cast<int>(rows[i].size());
            if (survey) {
                static std::set<std::string> seen;
                char b[200];
                std::snprintf(b, sizeof b, "textroom: vgap %s %d lines %d %d win %d %d %d %d\n", w.screen.c_str(), lines, gt, gb, w.x, w.y, w.w, w.h);
                if (seen.insert(b).second) std::fputs(b, stdout);
            }
            // (the dialogue's window holds pages of 1..3 lines: its full pages are centred, the shorter ones start on the same first line)
            const bool page = w.screen == "fieldwin" && w.h >= 40;
            // T109 (M182): a one-line banner-like window (the pause box, the place-name banner, the battle's one-line bars and result
            // banners: one row, at most 24 i-mode px tall) holds its text LEVEL: the ink's room above and below inside the frame (3 i-mode
            // px) equal to 1 i-mode px (the cell rule above lets capitals sit high); FFD_TEXTROOM_LEVEL=1 prints every such window's rooms.
            static const bool level_all = std::getenv("FFD_TEXTROOM_LEVEL") && *std::getenv("FFD_TEXTROOM_LEVEL") == '2';  // (the survey: any height)
            // (T109's field part, Milestone 194: the field's one-line windows too -- the speaker's name box, the gil box)
            const bool level = lines == 1 && w.h <= 24 && (w.screen == "pause" || w.screen == "banner" || w.screen == "battle" || w.screen == "fieldwin");
            if ((level || (lines == 1 && level_all)) && !w.moving) {
                int it = 1 << 30, ib = -(1 << 30), il = 1 << 30, ir = -(1 << 30);
                std::string all;
                for (const Ink &a : g_texts)
                    if (a.win == static_cast<int>(i)) it = std::min(it, a.t), ib = std::max(ib, a.b), il = std::min(il, a.l), ir = std::max(ir, a.r),
                                                      all += (all.empty() ? "" : " | ") + a.text;
                const int lt = it - (w.y + 3), lb = (w.y + w.h - 1 - 3) - ib, ll = il - (w.x + 3), lr = (w.x + w.w - 1 - 3) - ir;
                static const bool level_log = std::getenv("FFD_TEXTROOM_LEVEL") != nullptr;
                if (level_log) {
                    static std::set<std::string> seen;
                    char b[260];
                    std::snprintf(b, sizeof b, "textroom: level %s '%s' above %d below %d left %d right %d win %d %d %d %d\n", w.screen.c_str(),
                                  all.substr(0, 60).c_str(), lt, lb, ll, lr, w.x, w.y, w.w, w.h);
                    if (seen.insert(b).second) std::fputs(b, stdout);
                }
                if (level && std::abs(lt - lb) > 1) Report("level", Ink{all.substr(0, 120), il, it, ir, ib, true, static_cast<int>(i)}, w);
            }
            // (a one-line banner under the ink rule above is not held to the cell rule: capitals centred by ink sit 1 px under the cell's middle)
            if (VCentred(w.screen) && !level && !w.moving && (!page || lines == 3) && std::abs(gt - gb) > 1) {
                std::string all;
                for (const Ink &a : g_texts)
                    if (a.win == static_cast<int>(i)) all += (all.empty() ? "" : " | ") + a.text;
                Report("vcentre", Ink{all.substr(0, 120), top[i], top[i], bot[i], bot[i], true, static_cast<int>(i)}, w);
            }
        }
    }
    for (size_t i = 0; i < g_texts.size(); ++i)
        for (size_t j = i + 1; j < g_texts.size(); ++j) {
            const Ink &a = g_texts[i], &b = g_texts[j];
            if (a.win < 0 || a.win != b.win) continue;
            // T60 (Milestone 169): on the menu pages two texts of one line keep at least 6 free i-mode px between their inks (as from a side
            // frame); the "/" between a current value and its maximum is one text with them (its rule: "slash" below); a chosen row's
            // copies (the same text 1 px apart) are one text.
            const bool copy = a.text == b.text && std::abs(a.l - b.l) <= 2;
            if (!copy && std::abs(a.ct - b.ct) <= 1 && GapScreen(g_wins[static_cast<size_t>(a.win)].screen) && a.text != "/" && b.text != "/") {
                const Ink &l = a.l <= b.l ? a : b, &r = a.l <= b.l ? b : a;
                if (r.l - l.r - 1 < 6) Report("gap", r, g_wins[static_cast<size_t>(a.win)]);
            }
            if (a.text == b.text) continue;
            // (pieces of one line -- the same top, e.g. "120" "/" "300" -- may stand side by side; they must not overlap. Two lines must not
            // touch: at least 1 free px between their inks, shadows included.)
            const bool one_line = std::abs(a.ct - b.ct) <= 1;  // (one line: the same cell -- "----" has its ink mid-line; M190)
            // (Milestone 156: the battle's windows keep the guide's row step -- the original's 21 = 10 / 11 i-mode px -- and its chosen
            //  row's yellow copy one i-mode px up: there two lines' letters may meet, a descender's 1-px shadow lie under the next line's
            //  top, the letters never overlap; a bar of five rows has no room for 11 px after a descender)
            const bool guide = g_wins[static_cast<size_t>(a.win)].screen == "battle";
            const int m = guide && !one_line ? -1 : one_line ? 0 : 1;
            if (a.l <= b.r + m && b.l <= a.r + m && a.t <= b.b + m && b.t <= a.b + m) {
                Ink both = a;  // (M190: the pair named)
                both.text = a.text + "' / '" + b.text;
                Report("touch", both, g_wins[static_cast<size_t>(a.win)]);
            }
        }
    // T60 (c): every "/" on a menu page stands straight between its two values -- the nearest text on its line on each side at most 2 free
    // i-mode px away (as in one text "1556/1556"; the current value right-aligned to it, the maximum straight after it).
    for (const Ink &s : g_texts) {
        if (s.win < 0 || s.text != "/" || !GapScreen(g_wins[static_cast<size_t>(s.win)].screen)) continue;
        int left = 1 << 30, right = 1 << 30;
        for (const Ink &o : g_texts)
            if (&o != &s && o.win == s.win && std::abs(o.ct - s.ct) <= 1) {  // (one line: the same cell top -- "----" has its ink mid-line)
                if (o.r < s.l) left = std::min(left, s.l - o.r - 1);
                if (o.l > s.r) right = std::min(right, o.l - s.r - 1);
            }
        if ((left != (1 << 30) && left > 2) || (right != (1 << 30) && right > 2)) Report("slash", s, g_wins[static_cast<size_t>(s.win)]);
    }
    Buttons();
    Layout();
    g_wins.clear();
    g_texts.clear();
    g_hands.clear();
    g_icons.clear();
    g_pics.clear();
}

}  // namespace ffd::game::textroom
