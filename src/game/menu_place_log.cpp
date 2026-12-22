// menu_place_log.cpp -- see menu_place_log.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: ENHANCEMENT test log of the port's menu placing

#include "game/menu_place_log.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <vector>

#include "render/bitmap_font.h"

namespace ffd::game::placelog {

namespace {

std::string g_page;
float g_ox = 0.f, g_oy = 0.f;
bool g_in = false;
std::vector<std::string> g_frame;  // this frame's lines; printed when the page's picture changed (a snapshot: what is drawn together)

void Put(const std::string &line) { g_frame.push_back(line); }
std::string F(float v) {
    char b[32];
    std::snprintf(b, sizeof b, "%g", std::round(v * 100.f) / 100.f);
    return b;
}
void Text(std::string_view text, float x, float y, int scale, const render::Color &c, bool shadow) {
    if (!g_in || text.empty()) return;
    // (where it lands, under a shrink-to-fit scale: k, the drawn left / top and its width)
    float dx = x, dy = y, k = 1.f;
    render::MapPoint(&dx, &dy, &k);
    const float dw = static_cast<float>(render::BitmapFont::TextWidth(text, scale)) * k;
    char col[8];
    const auto ch = [](float v) { return static_cast<unsigned>(std::lround(v * 255.f)) & 0xffu; };
    std::snprintf(col, sizeof col, "%02X%02X%02X", ch(c.r), ch(c.g), ch(c.b));
    std::string t(text);
    for (char &k : t)
        if (k == '\n') k = '|';
    Put("text " + F(x - g_ox) + " " + F(y - g_oy) + " " + col + (shadow ? " s " : " p ") + t + " @ " + F(dx - g_ox) + " " + F(dy - g_oy) + " " +
        F(dw) + " " + F(k * static_cast<float>(scale)));
}

}  // namespace

bool On() {
    static const bool on = std::getenv("FFD_MENU_PLACE") != nullptr;
    return on;
}
void Begin(const std::string &page, float ox, float oy) {
    if (!On()) return;
    g_page = page, g_ox = ox, g_oy = oy, g_in = true;
    g_frame.clear();
    render::BitmapFont::SetDrawHook(&Text);
}
void End() {
    if (!g_in) return;
    g_in = false;
    render::BitmapFont::SetDrawHook(nullptr);
    static std::map<std::string, std::vector<std::string>> last;
    static int frames = 0;
    std::vector<std::string> &l = last[g_page];
    if (l == g_frame) return;
    l = g_frame;
    std::printf("place: %s frame %d %s %s\n", g_page.c_str(), ++frames, F(g_ox).c_str(), F(g_oy).c_str());
    for (const std::string &x : g_frame) std::printf("place: %s %s\n", g_page.c_str(), x.c_str());
}
void Win(float x, float y, float w, float h) {
    if (g_in) Put("win " + F(x - g_ox) + " " + F(y - g_oy) + " " + F(w) + " " + F(h));
}
void Hand(float x, float y) {
    if (g_in) Put("hand " + F(x - g_ox) + " " + F(y - g_oy));
}

void Pic(int image, float x, float y, float scale) {
    if (g_in) Put("pic " + std::to_string(image) + " " + F(x - g_ox) + " " + F(y - g_oy) + " " + F(scale));
}
void Line(float x0, float y0, float x1, float y1) {
    if (g_in) Put("line " + F(x0 - g_ox) + " " + F(y0 - g_oy) + " " + F(x1 - g_ox) + " " + F(y1 - g_oy));
}

}  // namespace ffd::game::placelog
