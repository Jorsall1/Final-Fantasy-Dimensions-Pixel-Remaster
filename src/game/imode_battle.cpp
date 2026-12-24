// imode_battle.cpp -- see imode_battle.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: ENHANCEMENT the i-mode pictures of the verified battle draws

#include "game/imode_battle.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

#include "game/imode_effects.h"
#include "render/gles1_renderer.h"

namespace ffd::game::iart {

Quad MakeQuad(const render::Texture &t, const float s[4], float x, float y, float w, float h, int flip, const Affine &m, float alpha) {
    Quad q;
    q.alpha = alpha;
    const float tw = static_cast<float>(t.tex_w), th = static_cast<float>(t.tex_h);
    for (int k = 0; k < 4; ++k) {
        const float dx = static_cast<float>(k & 1), dy = static_cast<float>(k >> 1);
        q.xy[2 * k] = m.a * (x + dx * w) + m.b * (y + dy * h) + m.c;
        q.xy[2 * k + 1] = m.d * (x + dx * w) + m.e * (y + dy * h) + m.f;
        float u = flip & 4 ? 1.f - dy : dx, v = flip & 4 ? dx : dy;
        if (flip & 1) u = 1.f - u;
        if (flip & 2) v = 1.f - v;
        q.uv[2 * k] = (s[0] + u * s[2]) / tw;
        q.uv[2 * k + 1] = (s[1] + v * s[3]) / th;
    }
    return q;
}

namespace {

struct Body {
    int16_t sheet, ax, ay, x, y, w, h;
};
struct Piece {
    int16_t sx, sy, sw, sh;
    float x, y;
    int16_t flip, alpha;
};
struct Frame {
    int16_t first, count;
};
struct Cell {
    int16_t group, u, v, w, h;
    float spot_x, spot_y;
    int16_t mode, first, frames;
};
struct Hand {
    int16_t effect, layer, from, to;
    Piece piece;
};
enum Mode : int16_t {
    kQuarter,  // turned with the draw, in quarter turns
    kSpin2,    // two drawings of a flat disc: they alternate every eighth turn
    kSpin8,    // eight drawings, an eighth of a turn apart
    kTime,     // a moving drawing: a frame every second tick (the i-mode game's steps), never turned
    kSize,     // growing rings: the drawing nearest to the size the draw asks for
    kUpright,  // never turned
};
#include "game/imode_battle_table.inc"

Count g_count;
long g_weapon_draws = 0;  // (Milestone 214: WeaponDraws, never reset)

// The test canaries (FFD_ART_CANARY): "cell" = the strike pose cut at Android's column, "width" = monsters at Android's width, "hand" =
// the weapon at Android's place.
bool Canary(const char *what) {
    static const char *const c = std::getenv("FFD_ART_CANARY");
    return c && !std::strcmp(c, what);
}

void Apply(const Affine &m, float x, float y, float *out) {
    out[0] = m.a * x + m.b * y + m.c;
    out[1] = m.d * x + m.e * y + m.f;
}

Quad MakePiece(const LoadedTexture &t, const Piece &p, float scale, const Affine &m) {
    const float s[4] = {static_cast<float>(p.sx), static_cast<float>(p.sy), static_cast<float>(p.sw), static_cast<float>(p.sh)};
    const float w = 2.f * (p.flip & 4 ? s[3] : s[2]), h = 2.f * (p.flip & 4 ? s[2] : s[3]);
    return MakeQuad(t.tex, s, scale * p.x, scale * p.y, w, h, p.flip, m, static_cast<float>(p.alpha) / 255.f);
}

const Cell *FindCell(int group, const Call &c) {
    for (const Cell &e : kCells)
        if (e.group == group && std::fabs(c.u - e.u) < 1.f && std::fabs(c.v - e.v) < 1.f && std::fabs(c.uw - e.w) < 1.5f &&
            std::fabs(c.vh - e.h) < 1.5f)
            return &e;
    return nullptr;
}

// FFD_ART_LOG=<file>: each different draw once: picture, its file, region, rectangle, matrix, effect, then the quads' source
// rectangles (picture pixels) and corners from the rectangle's corner (a weapon in the hand: from the attacker's middle).
std::FILE *Log() {
    static std::FILE *const f = [] {
        const char *p = std::getenv("FFD_ART_LOG");
        return p && *p ? std::fopen(p, "w") : nullptr;
    }();
    return f;
}
std::set<std::string> &LogSeen() {
    static std::set<std::string> seen;
    return seen;
}
std::string Describe(const LoadedTexture &t, const Call &c, const Affine &m, const Hold &h, bool held, const std::vector<Quad> &qs, bool known) {
    char b[256];
    std::snprintf(b, sizeof b, "%s %s %g %g %g %g %g %g %g %g %d %.4f %.4f %.4f %.4f %d %d %d %d %d %d %d :", t.name.c_str(),
                  t.source.substr(t.source.rfind('/') + 1).c_str(), static_cast<double>(c.x), static_cast<double>(c.y),
                  static_cast<double>(c.w), static_cast<double>(c.h), static_cast<double>(c.u), static_cast<double>(c.v),
                  static_cast<double>(c.uw), static_cast<double>(c.vh), c.flip, static_cast<double>(m.a), static_cast<double>(m.b),
                  static_cast<double>(m.d), static_cast<double>(m.e), h.effect, h.layer, h.effect >= 0 ? h.tick : c.tick, known ? 1 : 0, t.box_x, t.box_y, held ? 1 : 0);
    std::string s = b;
    float o[2];
    if (held) o[0] = h.at.c, o[1] = h.at.f;
    else Apply(m, c.x, c.y, o);
    for (const Quad &q : qs) {
        const render::Texture &from = q.tex ? *q.tex : t.tex;
        for (int k = 0; k < 4; ++k) {
            std::snprintf(b, sizeof b, " %.2f,%.2f,%.2f,%.2f", static_cast<double>(q.uv[2 * k] * static_cast<float>(from.tex_w)),
                          static_cast<double>(q.uv[2 * k + 1] * static_cast<float>(from.tex_h)), static_cast<double>(q.xy[2 * k] - o[0]),
                          static_cast<double>(q.xy[2 * k + 1] - o[1]));
            s += b;
        }
        s += " ;";
    }
    if (t.layout == ArtLayout::Effect) {  // per quad its sheet, palette (-1 the grey one, -2 a plain colour), own colour or the draw's; then the asked colour
        for (const Quad &q : qs) {
            const std::string from = t.effect ? t.effect->Name(q.tex) : "";
            std::snprintf(b, sizeof b, " @%s %d %.3f %.3f %.3f %.2f", from.empty() ? "android#0" : from.c_str(), q.painted ? 1 : 0, static_cast<double>(q.paint[0]),
                          static_cast<double>(q.paint[1]), static_cast<double>(q.paint[2]), static_cast<double>(q.alpha));
            s += b;
        }
        std::snprintf(b, sizeof b, " @ask %.3f %.3f %.3f %d", static_cast<double>(c.tint[0]), static_cast<double>(c.tint[1]), static_cast<double>(c.tint[2]), c.env_mode);
        s += b;
    }
    return s;
}

// A region of a picture whose pixels lie at Android's places, every one 2 x 2 (bodies: one cell of it).
void Region(const LoadedTexture &t, const Call &c, const Affine &m, const float at[2], const float px[4], std::vector<Quad> *out) {
    const float x0 = std::max(c.u, at[0]), y0 = std::max(c.v, at[1]);
    const float x1 = std::min(c.u + c.uw, at[0] + 2.f * px[2]), y1 = std::min(c.v + c.vh, at[1] + 2.f * px[3]);
    if (x1 <= x0 || y1 <= y0) return;
    const float kx = c.w / c.uw, ky = c.h / c.vh;
    float lx = (x0 - c.u) * kx, ly = (y0 - c.v) * ky;
    const float lw = (x1 - x0) * kx, lh = (y1 - y0) * ky;
    if (c.flip & 1) lx = c.w - lx - lw;
    if (c.flip & 2) ly = c.h - ly - lh;
    const float s[4] = {px[0] + (x0 - at[0]) * 0.5f, px[1] + (y0 - at[1]) * 0.5f, (x1 - x0) * 0.5f, (y1 - y0) * 0.5f};
    out->push_back(MakeQuad(t.tex, s, c.x + lx, c.y + ly, lw, lh, c.flip & 3, m, 1.f));
}

void Sheet(const LoadedTexture &t, const Cell &e, const Call &c, const Affine &m, std::vector<Quad> *out) {
    const float kx = c.w / c.uw, ky = c.h / c.vh;
    float px = e.spot_x * kx, py = e.spot_y * ky;
    if (c.flip & 1) px = c.w - px;
    if (c.flip & 2) py = c.h - py;
    float p[2];
    Apply(m, c.x + px, c.y + py, p);
    const bool mirror = ((m.a * m.e - m.b * m.d < 0.f) != ((c.flip & 1) != 0)) != ((c.flip & 2) != 0);
    // The draw's turn, its mirror taken off first (a picture flipped both ways is turned by half).
    const float side = m.a * m.e - m.b * m.d < 0.f ? -1.f : 1.f;
    float turn = std::atan2(side * m.d, side * m.a);
    if (c.flip & 2) turn += 3.14159265f;
    const int eighth = static_cast<int>(std::lround(turn / 0.785398163f)) & 7, quarter = static_cast<int>(std::lround(turn / 1.57079633f)) & 3;
    float sx = std::hypot(m.a, m.d) * kx, sy = std::hypot(m.b, m.e) * ky;
    int frame = 0, turned = 0;
    switch (e.mode) {
        case kQuarter: turned = quarter; break;
        case kSpin2: frame = eighth % 2, sx = sy = 1.f; break;
        case kSpin8: frame = eighth; break;
        case kTime: frame = c.tick / 2; break;
        case kSize: {
            // the ring nearest to the size asked for; only past the largest one it grows with the draw (effect 6:44's wave over the whole field)
            const float want = static_cast<float>(e.w) * sx;
            float best = 1e9f, got = 1.f;
            for (int i = 0; i < e.frames; ++i) {
                const Frame &f = kFrames[e.first + i];
                float far = 0.f;
                for (int k = 0; k < f.count; ++k) far = std::max(far, -2.f * kPieces[f.first + k].x);
                const float off = std::fabs(2.f * far - want);
                if (off < best) best = off, frame = i, got = 2.f * far;
            }
            sx = sy = want > 1.2f * got && !Canary("ring") ? want / got : 1.f;
            break;
        }
        default: break;
    }
    static constexpr float kCos[4] = {1, 0, -1, 0}, kSin[4] = {0, 1, 0, -1};
    const float cs = kCos[turned], sn = kSin[turned], mx = mirror ? -sx : sx;
    const Affine w{cs * mx, -sn * sy, p[0], sn * mx, cs * sy, p[1]};
    const Frame &f = kFrames[e.first + std::max(0, frame) % e.frames];
    for (int k = 0; k < f.count; ++k) out->push_back(MakePiece(t, kPieces[f.first + k], 2.f, w));
}

}  // namespace

bool BodyCell(ArtLayout layout, float u, float v, float uw, float vh, int cell[4], float at[2]) {
    const int sheet = layout == ArtLayout::Walk ? 0 : layout == ArtLayout::Job ? 1 : -1;
    const int col = static_cast<int>(u + uw * 0.5f) / 50, row = static_cast<int>(v + vh * 0.5f) / 50;
    for (const Body &b : kBodies) {
        if (b.sheet != sheet || b.ax / 50 != col || b.ay / 50 != row) continue;
        cell[0] = b.x, cell[1] = b.y, cell[2] = b.w, cell[3] = b.h;
        if (row == 5 && col == 1 && Canary("cell")) cell[0] = 16;
        at[0] = b.ax, at[1] = b.ay;
        return true;
    }
    return false;
}

bool Place(const LoadedTexture &t, const Call &call, const Affine &m, const Hold &hold, bool snap, std::vector<Quad> *out, bool *was_held) {
    out->clear();
    Call c = call;
    if (c.u != std::floor(c.u) && c.w > c.uw) c.u -= 0.5f, c.v -= 0.5f, c.uw += 1.f, c.vh += 1.f;  // (MtxAnmData's half-texel flag)
    bool known = false, weapon = false, held = false;
    switch (t.layout) {
        case ArtLayout::Walk: case ArtLayout::Job: {
            int cell[4];
            float at[2];
            if (!(known = BodyCell(t.layout, c.u, c.v, c.uw, c.vh, cell, at))) break;
            const float px[4] = {static_cast<float>(cell[0]), static_cast<float>(cell[1]), static_cast<float>(cell[2]), static_cast<float>(cell[3])};
            Region(t, c, m, at, px, out);
            if (Canary("feet"))  // (T30 (c)'s canary: the body one i-mode pixel above the feet's row)
                for (Quad &q : *out)
                    for (int k = 1; k < 8; k += 2) q.xy[k] -= 2.f;
            break;
        }
        case ArtLayout::Half: {
            // (a picture of an odd size ends half an i-mode pixel after Android's: the last column / row is whole)
            const float w = static_cast<float>(t.tex.width), h = static_cast<float>(t.tex.height), at[2] = {0.f, 0.f}, px[4] = {0.f, 0.f, w, h};
            if (Canary("width")) break;
            known = true;
            Call g = c;
            const float kx = c.w / c.uw, ky = c.h / c.vh;
            if (c.u + c.uw > static_cast<float>(t.logic_w) - 0.01f && 2.f * w > c.u + c.uw) g.uw = 2.f * w - c.u;
            if (c.v + c.vh > static_cast<float>(t.logic_h) - 0.01f && 2.f * h > c.v + c.vh) g.vh = 2.f * h - c.v;
            g.w = g.uw * kx, g.h = g.vh * ky;
            if (c.flip & 1) g.x -= g.w - c.w;
            if (c.flip & 2) g.y -= g.h - c.h;
            Region(t, g, m, at, px, out);
            break;
        }
        case ArtLayout::Weapon: case ArtLayout::Small: {
            weapon = t.layout == ArtLayout::Weapon;
            const int kinds = static_cast<int>(sizeof kWeaponKind);
            const int group = !weapon ? 16 + t.sheet : t.sheet >= 0 && t.sheet < kinds ? kWeaponKind[t.sheet] : -1;
            if (weapon && group < 0) return true;  // (Android's picture is blank: nothing is drawn)
            const Cell *e = FindCell(group, c);
            if (!(known = e != nullptr)) break;
            if (weapon && hold.effect >= 0 && !Canary("hand"))
                for (const Hand &r : kHands)
                    if (r.effect == hold.effect && r.layer == hold.layer && r.from <= hold.tick && hold.tick < r.to) {
                        held = true;
                        out->push_back(MakePiece(t, r.piece, 1.f, hold.at));
                        break;
                    }
            if (!held) Sheet(t, *e, c, m, out);
            break;
        }
        case ArtLayout::Effect: {
            bool android = false;
            if (!t.effect || !(known = PlaceEffect(*t.effect, c, m, out, &android))) break;
            ++g_count.effects;
            if (!android) break;
            ++g_count.stays;
            const float s[4] = {c.u, c.v, c.uw, c.vh};
            out->push_back(MakeQuad(t.tex, s, c.x, c.y, c.w, c.h, c.flip & 3, m, 1.f));
            break;
        }
        case ArtLayout::Region: {
            // T173 (user 2026-12-23): a person who only walks (Cid beside Argy, 6:120 / 6:123; the Devoted Wife, 11:225): the sheet is the first three rows of the walking sheet
            // with the battle poses. A pose it does not have (hurt, down): nothing, as Android's sheet is empty there too.
            int cell[4];
            float at[2];
            if (!ShortWalk(t) || Canary("short") || !BodyCell(ArtLayout::Walk, c.u, c.v, c.uw, c.vh, cell, at)) break;
            known = true;
            if (cell[0] + cell[2] > t.tex.width || cell[1] + cell[3] > t.tex.height) break;
            const float px[4] = {static_cast<float>(cell[0]), static_cast<float>(cell[1]), static_cast<float>(cell[2]), static_cast<float>(cell[3])};
            Region(t, c, m, at, px, out);
            break;
        }
        case ArtLayout::Field: case ArtLayout::Pose: case ArtLayout::Sky: break;
    }
    if (!known) {  // the region at the picture's own ratio
        const float rx = t.logic_w > 0 ? static_cast<float>(t.tex.width) / static_cast<float>(t.logic_w) : 1.f;
        const float ry = t.logic_h > 0 ? static_cast<float>(t.tex.height) / static_cast<float>(t.logic_h) : 1.f;
        const float s[4] = {c.u * rx, c.v * ry, c.uw * rx, c.vh * ry};
        out->push_back(MakeQuad(t.tex, s, c.x, c.y, c.w, c.h, c.flip & 3, m, 1.f));
    }
    ++g_count.drawn;
    if (weapon) ++g_count.weapons, ++g_weapon_draws;
    if (t.layout == ArtLayout::Small) ++g_count.small;
    if (!known) ++g_count.missing;
    if (was_held) *was_held = held;
    if (std::FILE *f = Log()) {
        std::set<std::string> &seen = LogSeen();
        const std::string line = Describe(t, c, m, weapon ? hold : Hold{}, held, *out, known);
        if (seen.insert(line).second) std::fprintf(f, "%s\n", line.c_str()), std::fflush(f);
    }
    if (snap && !out->empty()) {  // B7: the shared snapping rule, once for all the pieces
        const float *q = (*out)[0].xy;
        const float x = std::min(q[0], q[6]), y = std::min(q[1], q[7]);
        const float dx = render::SnapPx(x) - x, dy = render::SnapPx(y) - y;
        for (Quad &e : *out)
            for (int k = 0; k < 8; k += 2) e.xy[k] += dx, e.xy[k + 1] += dy;
    }
    return known;
}

void NoteRegion(const LoadedTexture &t, const Call &c, const float px[4]) {
    std::FILE *const f = t.kind == OverrideKind::Imode ? Log() : nullptr;
    if (!f) return;
    const Affine m{1.f, 0.f, 0.f, 0.f, 1.f, 0.f};
    const std::string line = Describe(t, c, m, Hold{}, false, {MakeQuad(t.tex, px, c.x, c.y, c.w, c.h, c.flip & 3, m, 1.f)}, false);
    if (LogSeen().insert(line).second) std::fprintf(f, "%s\n", line.c_str()), std::fflush(f);
}
const Count &Drawn() { return g_count; }
long WeaponDraws() { return g_weapon_draws; }
void ArtLogMark(const std::string &mark) {
    if (std::FILE *f = Log()) std::fprintf(f, "# %s\n", mark.c_str()), std::fflush(f), LogSeen().clear();
}

Count TakeCount() {
    const Count c = g_count;
    g_count = Count{};
    return c;
}

bool Probe(const GameAssets &a, const std::string &in, const std::string &out) {
    std::ifstream f(in);
    std::FILE *o = std::fopen(out.c_str(), "w");
    if (!f || !o) {
        if (o) std::fclose(o);
        return false;
    }
    std::map<std::string, LoadedTexture> all;
    bool ok = true;
    for (std::string line; std::getline(f, line);) {
        std::istringstream s(line);
        std::string name, why;
        Call c;
        Affine m;
        Hold h;
        if (!(s >> name >> c.x >> c.y >> c.w >> c.h >> c.u >> c.v >> c.uw >> c.vh >> c.flip >> m.a >> m.b >> m.d >> m.e >> h.effect >> h.layer >> h.tick))
            continue;
        c.tick = h.tick;
        for (float &v : c.tint)
            if (!(s >> v)) v = 1.f;  // (optional: the draw's colour)
        h.at = {m.a, m.b, 0.f, m.d, m.e, 0.f};
        auto it = all.find(name);
        if (it == all.end()) {
            it = all.emplace(name, LoadedTexture{}).first;
            if (!LoadTextureWithOverride(a, name, &it->second, &why)) std::fprintf(stderr, "art probe: %s\n", why.c_str()), ok = false;
        }
        const LoadedTexture &t = it->second;
        if (!t.tex.id) continue;
        std::vector<Quad> qs;
        bool held = false;
        const bool known = Knows(t) && Place(t, c, m, h, false, &qs, &held);
        std::fprintf(o, "%s\n", Describe(t, c, m, h, held, qs, known).c_str());
    }
    for (auto &kv : all) render::DestroyTexture(&kv.second.tex);
    std::fclose(o);
    return ok;
}

}  // namespace ffd::game::iart
