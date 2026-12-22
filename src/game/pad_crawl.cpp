// pad_crawl.cpp -- see pad_crawl.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: ENHANCEMENT test log of the pad crawler (C3)

#include "game/pad_crawl.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <set>
#include <string_view>
#include <vector>

#include "render/bitmap_font.h"
#include "render/gles1_renderer.h"

namespace ffd::game::crawl {

namespace {

uint64_t g_tick = 0;
std::string g_page = "-";
std::set<std::string> g_screens;
std::vector<std::pair<int, int>> g_hands;
size_t g_text_hash = 0;
std::string g_last;
int g_hide = 0;  // (FFD_C3_CANARY=hidewrap: frames whose hands are dropped)

void Text(std::string_view text, float, float y, int, const render::Color &c, bool) {
    // (the string, its row and colour: a marquee only moves the column; a picked option is drawn in another colour)
    const auto ch = [](float v) { return static_cast<size_t>(std::lround(v * 255.f)) & 0xffu; };
    g_text_hash = g_text_hash * 1000003u ^ std::hash<std::string_view>{}(text) ^ static_cast<size_t>(std::lround(y)) * 7919u ^
                  (ch(c.r) << 16 | ch(c.g) << 8 | ch(c.b)) * 31u;
}

}  // namespace

bool On() {
    static const bool on = [] {
        const bool v = std::getenv("FFD_CRAWL_LOG") != nullptr;
        if (v) render::BitmapFont::SetCrawlHook(&Text);
        return v;
    }();
    return on;
}

void Tick(uint64_t tick) {
    if (On()) g_tick = tick;
}
void Act(const char *key, bool repeat) {
    if (On()) std::printf("crawl: act %llu %s %c\n", static_cast<unsigned long long>(g_tick), key, repeat ? 'r' : 'p');
}
void Se(int id) {
    if (On()) std::printf("crawl: se %llu %d\n", static_cast<unsigned long long>(g_tick), id);
}
void Page(const std::string &page) {
    if (On()) g_page = page;
}
void Screen(const char *screen) {
    if (On()) g_screens.insert(screen ? screen : "other");
}
void Wrapped() {
    static const bool canary = [] { const char *c = std::getenv("FFD_C3_CANARY"); return c && std::string_view(c) == "hidewrap"; }();
    if (canary) g_hide = 2;  // (this frame -- the key's tick -- and the next one)
}

void Hand(float x, float y) {
    if (!On() || g_hide > 0) return;
    float k = 1.f;
    render::MapPoint(&x, &y, &k);  // (through the transform it is drawn under: the battle's target hands)
    g_hands.emplace_back(static_cast<int>(std::lround(x)), static_cast<int>(std::lround(y)));
}

void EndFrame() {
    if (!On()) return;
    std::string s = g_page + " |";
    for (const std::string &x : g_screens) s += " " + x;
    s += " |";
    if (g_hands.empty()) s += " none";
    for (const auto &[x, y] : g_hands) s += " " + std::to_string(x) + "," + std::to_string(y);
    char h[24];
    std::snprintf(h, sizeof h, " | %08zx", g_text_hash & 0xffffffffu);
    s += h;
    // (Milestone 188: a frame drawn with nothing changed prints "crawl: d <tick>" once per tick -- under load a tick can pass without a
    //  frame: the crawler then knows "unchanged" from "not drawn")
    static uint64_t drawn = ~0ull;
    if (s != g_last) std::printf("crawl: f %llu %s\n", static_cast<unsigned long long>(g_tick), s.c_str());
    else if (drawn != g_tick) std::printf("crawl: d %llu\n", static_cast<unsigned long long>(g_tick));
    drawn = g_tick;
    g_last = s;
    if (g_hide > 0) --g_hide;
    g_page = "-";
    g_screens.clear();
    g_hands.clear();
    g_text_hash = 0;
}

}  // namespace ffd::game::crawl
