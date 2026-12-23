// gles1_renderer.cpp -- see gles1_renderer.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: PLATFORM OpenGL / GLES1 renderer

#include "render/gles1_renderer.h"

#include <array>
#include <map>
#include <cstdlib>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <utility>

#include "platform/gl.h"
#include "platform/platform.h"
#include "render/icp_image.h"

namespace ffd::render {

namespace {

const char *GlString(GLenum e) {
    const GLubyte *s = glGetString(e);
    return s ? reinterpret_cast<const char *>(s) : "(null)";
}

}  // namespace

int UpperPowerOfTwo(int v) {
    int p = 1;
    while (p < v && p < (1 << 30)) p <<= 1;
    return p;
}

void InitState() {
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_LIGHTING);
    glDisable(GL_FOG);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    // Fully transparent texels never touch the depth/colour buffers, as in the
    // engine's sprite path (glAlphaFunc import).
    glEnable(GL_ALPHA_TEST);
    glAlphaFunc(GL_GREATER, 0.0f);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    // Fog parameters are configured but left disabled; field scenes enable it.
    const GLfloat fog_color[4] = {0.f, 0.f, 0.f, 1.f};
    glFogf(GL_FOG_MODE, static_cast<GLfloat>(GL_LINEAR));
    glFogfv(GL_FOG_COLOR, fog_color);
}

void LogGlInfo() {
    std::printf("GL_API:      %s\n",
                platform::GetGlApi() == platform::GlApi::Gles1 ? "OpenGL ES 1.1" : "OpenGL compat");
    std::printf("GL_VERSION:  %s\n", GlString(GL_VERSION));
    std::printf("GL_RENDERER: %s\n", GlString(GL_RENDERER));
    std::printf("GL_VENDOR:   %s\n", GlString(GL_VENDOR));
#ifdef NDEBUG
    std::printf("build:       Release (optimized)\n");  // B6: the Windows export must be a Release build
#else
    std::printf("build:       Debug\n");
#endif
}

namespace {
std::vector<uint8_t> *g_keep = nullptr;
std::map<unsigned int, std::vector<uint8_t>> g_uploads;  // (FFD_FLOOR_CHECK only)
}  // namespace
bool ReadTexture(const Texture &tex, std::vector<uint8_t> *rgba) {
    const auto it = g_uploads.find(tex.id);
    if (it == g_uploads.end()) return false;
    *rgba = it->second;
    return true;
}
void KeepUpload(std::vector<uint8_t> *keep) { g_keep = keep; }

namespace {
struct Copy {
    int w = 0, h = 0;
    std::vector<uint8_t> rgba;  // (empty: a captured picture: only its size)
};
bool g_copies_on = false;
std::unordered_map<unsigned int, Copy> g_copies;
int g_org_x = 0, g_org_y = 0;  // SetOrigin
}  // namespace

void KeepCopies() { g_copies_on = true; }

size_t CopyBytes() {
    size_t n = 0;
    for (const auto &[id, c] : g_copies) n += c.rgba.size();
    return n;
}

int RestoreTextures() {
    for (const auto &[id, c] : g_copies) {
        const bool captured = c.rgba.empty();
        glBindTexture(GL_TEXTURE_2D, id);  // (a new context has no names in use: the same name again, the scenes keep theirs)
        const GLint filter = captured ? GL_LINEAR : GL_NEAREST;
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        const GLint format = captured ? GL_RGB : GL_RGBA;
        glTexImage2D(GL_TEXTURE_2D, 0, format, c.w, c.h, 0, static_cast<GLenum>(format), GL_UNSIGNED_BYTE, captured ? nullptr : c.rgba.data());
    }
    glBindTexture(GL_TEXTURE_2D, 0);
    DrainGlErrors("RestoreTextures");
    return static_cast<int>(g_copies.size());
}

void SetOrigin(int x, int y) { g_org_x = x, g_org_y = y; }

bool UploadWithGutters(const std::vector<uint8_t> &rgba, int width, int height, int cell, Texture *out) {
    if (cell <= 0 || rgba.size() < static_cast<size_t>(width) * static_cast<size_t>(height) * 4) return false;
    const int nc = width / cell, nr = height / cell, pitch = cell + 2, w = nc * pitch, h = nr * pitch;
    std::vector<uint8_t> px(static_cast<size_t>(w) * static_cast<size_t>(h) * 4);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const int sx = x / pitch * cell + std::clamp(x % pitch - 1, 0, cell - 1), sy = y / pitch * cell + std::clamp(y % pitch - 1, 0, cell - 1);
            std::memcpy(&px[static_cast<size_t>(y * w + x) * 4], &rgba[static_cast<size_t>(sy * width + sx) * 4], 4);
        }
    return UploadRgba(px.data(), w, h, out);
}

bool UploadRgba(const uint8_t *rgba, int width, int height, Texture *out) {
    if (width <= 0 || height <= 0) return false;
    if (g_keep) g_keep->assign(rgba, rgba + static_cast<size_t>(width) * static_cast<size_t>(height) * 4);
    Texture t;
    t.width = width;
    t.height = height;
    t.tex_w = UpperPowerOfTwo(width);
    t.tex_h = UpperPowerOfTwo(height);

    // Pad into POT storage; the padding is transparent black.
    std::vector<uint8_t> pot(static_cast<size_t>(t.tex_w) * t.tex_h * 4, 0);
    for (int y = 0; y < height; ++y) {
        std::memcpy(&pot[static_cast<size_t>(y) * t.tex_w * 4], rgba + static_cast<size_t>(y) * width * 4,
                    static_cast<size_t>(width) * 4);
    }

    GLuint id = 0;
    glGenTextures(1, &id);
    glBindTexture(GL_TEXTURE_2D, id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, t.tex_w, t.tex_h, 0, GL_RGBA, GL_UNSIGNED_BYTE, pot.data());
    glBindTexture(GL_TEXTURE_2D, 0);
    t.id = id;
    *out = t;
    static const bool hold = std::getenv("FFD_FLOOR_CHECK") != nullptr;
    if (hold) g_uploads[id] = pot;
    if (g_copies_on) g_copies[id] = {t.tex_w, t.tex_h, std::move(pot)};
    return DrainGlErrors("UploadRgba") == 0;
}

bool LoadTexture(const uint8_t *data, size_t size, Texture *out, std::string *error) {
    std::vector<uint8_t> rgba;
    int w = 0, h = 0;
    if (!DecodeTextureRgba(data, size, &rgba, &w, &h, error)) return false;
    const bool ok = UploadRgba(rgba.data(), w, h, out);
    if (!ok && error) *error = "texture upload failed";
    return ok;
}

void DestroyTexture(Texture *tex) {
    if (tex->id) {
        GLuint id = tex->id;
        glDeleteTextures(1, &id);
        g_copies.erase(id);
    }
    *tex = Texture{};
}

void Begin2D(int width, int height) {
    glViewport(g_org_x, g_org_y, width, height);
    // The engine builds its own matrices (matrix44) and hands them over with
    // glLoadMatrixf; it never imports glOrthof. Same here: column-major ortho,
    // l=0 r=width t=0 b=height n=-1 f=1.
    const GLfloat sx = 2.0f / static_cast<GLfloat>(width > 0 ? width : 1);
    const GLfloat sy = -2.0f / static_cast<GLfloat>(height > 0 ? height : 1);
    const GLfloat proj[16] = {sx, 0, 0, 0, 0, sy, 0, 0, 0, 0, -1, 0, -1, 1, 0, 1};
    glMatrixMode(GL_PROJECTION);
    glLoadMatrixf(proj);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
}

Viewport ComputeView(int win_w, int win_h, int base_w, int base_h, bool integer_scale) {
    Viewport vp;
    if (win_w <= 0 || win_h <= 0 || base_w <= 0 || base_h <= 0) return vp;
    vp.w = win_w;
    vp.h = win_h;
    if (integer_scale) {
        // Largest whole scale at which the base layout still fits; the view
        // takes whatever window area that leaves (always >= base size).
        const int s = std::max(1, std::min(win_w / base_w, win_h / base_h));
        vp.scale = static_cast<float>(s);
        vp.vw = std::max(base_w, (win_w + s - 1) / s);
        vp.vh = std::max(base_h, (win_h + s - 1) / s);
    } else {
        const double aspect = static_cast<double>(win_w) / static_cast<double>(win_h);
        const double base_aspect = static_cast<double>(base_w) / static_cast<double>(base_h);
        if (aspect >= base_aspect) {
            vp.vh = base_h;
            vp.vw = std::max(base_w, static_cast<int>(std::lround(base_h * aspect)));
        } else {
            vp.vw = base_w;
            vp.vh = std::max(base_h, static_cast<int>(std::lround(base_w / aspect)));
        }
        vp.scale = static_cast<float>(win_h) / static_cast<float>(vp.vh);
    }
    vp.safe_x = std::floor(static_cast<float>(vp.vw - base_w) * 0.5f);
    vp.safe_y = std::floor(static_cast<float>(vp.vh - base_h) * 0.5f);
    return vp;
}

Viewport ComputeViewAtScale(int win_w, int win_h, int base_w, int base_h, float scale) {
    Viewport vp;
    if (win_w <= 0 || win_h <= 0 || !(scale > 0.f)) return vp;
    vp.w = win_w;
    vp.h = win_h;
    vp.scale = scale;
    vp.vw = static_cast<int>(std::ceil(static_cast<float>(win_w) / scale));
    vp.vh = static_cast<int>(std::ceil(static_cast<float>(win_h) / scale));
    vp.safe_x = std::floor(static_cast<float>(vp.vw - base_w) * 0.5f);
    vp.safe_y = std::floor(static_cast<float>(vp.vh - base_h) * 0.5f);
    return vp;
}

Viewport ComputeViewInside(int win_w, int win_h, int base_w, int base_h, int inset_x, int inset_y) {
    const Viewport plain = ComputeView(win_w, win_h, base_w, base_h, false);
    const float ix = static_cast<float>(inset_x), iy = static_cast<float>(inset_y);
    if (plain.safe_x * plain.scale >= ix && plain.safe_y * plain.scale >= iy) return plain;
    const float s = std::min((static_cast<float>(win_w) - 2.f * ix) / static_cast<float>(base_w), (static_cast<float>(win_h) - 2.f * iy) / static_cast<float>(base_h));
    return s > 0.f ? ComputeViewAtScale(win_w, win_h, base_w, base_h, s) : plain;
}

namespace {
float g_snap_scale = 1.f;  // BeginVirtual's window pixels per virtual pixel (SnapPx)

// At half scales an edge can lie exactly on a row of pixel centres; which side draws them, and from which texel, was the driver's
// rounding: the line fragments beside sprites (B2). Everything is drawn this part of a window pixel up and to the left, so a centre is
// always inside one quad and one texel. (GPUs place corners to 1/256 of a pixel.)
constexpr float kEdgeBias = 1.f / 32.f;

// At a free scale (the tilted view, zooms) a GPU's rounding of the corners may still step over a cell's edge by a hair: the
// corners' texture coordinates lie that part of a texel inside.
void Inside(const Texture &tex, const float *uv, float out[8]) {
    const float e = SnapCanary() ? 0.f : 1.f / 512.f;
    for (int a = 0; a < 2; ++a) {
        const float mid = 0.25f * (uv[a] + uv[2 + a] + uv[4 + a] + uv[6 + a]), d = e / static_cast<float>(std::max(1, a ? tex.tex_h : tex.tex_w));
        for (int i = a; i < 8; i += 2) out[i] = uv[i] < mid ? uv[i] + d : uv[i] > mid ? uv[i] - d : uv[i];
    }
}

struct Bleed {
    std::map<std::pair<int, int>, Texture> masks;  // a black cell of w x h in a white frame
    uint64_t frames = 0, lit = 0, quads = 0, bad_frames = 0;
} g_bleed;

// The quad's mask in place of its picture: `uv` of `tex` -> the mask's, `cell` grown by `pad`.
const Texture &MaskOf(const Texture &tex, Rect cell, int pad, const float *uv, int n, std::vector<float> *muv) {
    cell = {cell.x - pad, cell.y - pad, cell.w + 2 * pad, cell.h + 2 * pad};
    Texture &m = g_bleed.masks[{cell.w, cell.h}];
    if (!m.id) {
        const int w = cell.w + 4, h = cell.h + 4;
        std::vector<uint8_t> px(static_cast<size_t>(w) * static_cast<size_t>(h) * 4, 255);
        for (int y = 2; y < h - 2; ++y)
            for (int x = 2; x < w - 2; ++x) std::memset(&px[static_cast<size_t>(y * w + x) * 4], 0, 3);
        UploadRgba(px.data(), w, h, &m);
    }
    for (int i = 0; i < n; i += 2) {
        muv->push_back((uv[i] * static_cast<float>(tex.tex_w) - static_cast<float>(cell.x - 2)) / static_cast<float>(m.tex_w));
        muv->push_back((uv[i + 1] * static_cast<float>(tex.tex_h) - static_cast<float>(cell.y - 2)) / static_cast<float>(m.tex_h));
    }
    return m;
}
// The cell a quad's texture coordinates stand for: whole texels (a half texel inside an edge belongs to it).
Rect CellOf(const Texture &tex, const float *uv, int n) {
    float lo[2] = {1e9f, 1e9f}, hi[2] = {-1e9f, -1e9f};
    for (int i = 0; i < n; ++i) {
        const float v = uv[i] * static_cast<float>(i % 2 ? tex.tex_h : tex.tex_w);
        lo[i % 2] = std::min(lo[i % 2], v), hi[i % 2] = std::max(hi[i % 2], v);
    }
    const int x = static_cast<int>(std::floor(lo[0] + 0.02f)), y = static_cast<int>(std::floor(lo[1] + 0.02f));
    return {x, y, std::max(1, static_cast<int>(std::ceil(hi[0] - 0.02f)) - x), std::max(1, static_cast<int>(std::ceil(hi[1] - 0.02f)) - y)};
}
void DrawMask(const Texture &tex, const Rect &cell, int pad, const float *xy, const float *uv, int corners, GLenum shape) {
    std::vector<float> muv;
    const Texture &m = MaskOf(tex, cell, pad, uv, 2 * corners, &muv);
    ++g_bleed.quads;
    glDisable(GL_FOG);
    glDisable(GL_ALPHA_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, m.id);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glVertexPointer(2, GL_FLOAT, 0, xy);
    glTexCoordPointer(2, GL_FLOAT, 0, muv.data());
    glDrawArrays(shape, 0, corners);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
    glBindTexture(GL_TEXTURE_2D, 0);
    glDisable(GL_TEXTURE_2D);
}
}  // namespace

bool SnapCanary() {
    static const bool on = std::getenv("FFD_SNAP_CANARY") != nullptr;
    return on;
}
bool BleedCheck() {
    static const bool on = std::getenv("FFD_BLEED_CHECK") != nullptr;
    return on;
}
void BleedFrame(int win_w, int win_h) {
    std::vector<uint8_t> px;
    ReadPixels(win_h, 0, 0, win_w, win_h, &px);
    uint64_t lit = 0;
    for (size_t i = 0; i < px.size(); i += 4) {
        if (!(px[i] | px[i + 1] | px[i + 2])) continue;
        if (!lit++ && g_bleed.bad_frames < 8)
            std::printf("bleed check: frame %llu: a texel of another cell at (%zu,%zu)\n", static_cast<unsigned long long>(g_bleed.frames),
                        i / 4 % static_cast<size_t>(win_w), i / 4 / static_cast<size_t>(win_w));
    }
    ++g_bleed.frames;
    g_bleed.lit += lit, g_bleed.bad_frames += lit > 0;
}
bool BleedReport() {
    std::printf("bleed check: %llu frames, %llu quads: %llu pixels from outside their cell, in %llu frames\n", static_cast<unsigned long long>(g_bleed.frames),
                static_cast<unsigned long long>(g_bleed.quads), static_cast<unsigned long long>(g_bleed.lit), static_cast<unsigned long long>(g_bleed.bad_frames));
    return g_bleed.frames > 0 && g_bleed.quads > 0 && g_bleed.lit == 0;
}
float RoundPx(float p) { return std::round(p * g_snap_scale) / g_snap_scale; }

float SnapPx(float p) { return std::floor(p * g_snap_scale + 0.001f) / g_snap_scale; }

void BeginVirtual(int win_h, const Viewport &vp) {
    g_snap_scale = vp.scale > 0.f ? vp.scale : 1.f;
    glViewport(g_org_x + vp.x, g_org_y + win_h - (vp.y + vp.h), vp.w, vp.h);  // GL origin is bottom-left
    // With integer_scale the window may be a few pixels smaller than
    // vw * scale; map exactly window-pixels / scale so texels stay square.
    const float ext_w = static_cast<float>(vp.w) / (vp.scale > 0.f ? vp.scale : 1.f);
    const float ext_h = static_cast<float>(vp.h) / (vp.scale > 0.f ? vp.scale : 1.f);
    const GLfloat sx = 2.0f / (ext_w > 0.f ? ext_w : 1.f);
    const GLfloat sy = -2.0f / (ext_h > 0.f ? ext_h : 1.f);
    const float bias = SnapCanary() ? 0.f : 2.f * kEdgeBias;
    const GLfloat proj[16] = {sx, 0, 0, 0, 0, sy, 0, 0, 0, 0, -1, 0,
                              -1.f - bias / static_cast<float>(std::max(vp.w, 1)), 1.f + bias / static_cast<float>(std::max(vp.h, 1)), 0, 1};
    glMatrixMode(GL_PROJECTION);
    glLoadMatrixf(proj);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
}

void ClipRows(int win_h, const Viewport &vp, float y0, float y1) {
    const int a = std::clamp(static_cast<int>(std::lround(y0 * vp.scale)), 0, vp.h), b = std::clamp(static_cast<int>(std::lround(y1 * vp.scale)), a, vp.h);
    glScissor(g_org_x + vp.x, g_org_y + win_h - (vp.y + b), vp.w, b - a);
    glEnable(GL_SCISSOR_TEST);
}

void ClipOff() { glDisable(GL_SCISSOR_TEST); }

// PARITY: ENHANCEMENT (Milestone 181, T105) a clip rectangle for a text that scrolls inside its window
void ClipRect(int win_h, const Viewport &vp, float x0, float y0, float x1, float y1) {
    float k = 1.f;
    MapPoint(&x0, &y0, &k);
    MapPoint(&x1, &y1, &k);
    const int l = std::clamp(static_cast<int>(std::lround(x0 * vp.scale)), 0, vp.w), r = std::clamp(static_cast<int>(std::lround(x1 * vp.scale)), l, vp.w);
    const int a = std::clamp(static_cast<int>(std::lround(y0 * vp.scale)), 0, vp.h), b = std::clamp(static_cast<int>(std::lround(y1 * vp.scale)), a, vp.h);
    glScissor(g_org_x + vp.x + l, g_org_y + win_h - (vp.y + b), r - l, b - a);
    glEnable(GL_SCISSOR_TEST);
}

void FillRect(float x, float y, float w, float h, const Color &c) { FillGradient(x, y, w, h, c, c); }

void Clear(const Color &c) {
    if (BleedCheck()) glClearColor(0.f, 0.f, 0.f, 1.f);
    else glClearColor(c.r, c.g, c.b, c.a);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}

namespace {

// Quad (x, y, w, h) with per-corner colours: top-left, top-right,
// bottom-left, bottom-right.
void FillQuad4(float x, float y, float w, float h, const Color &tl, const Color &tr, const Color &bl, const Color &br) {
    if (BleedCheck()) return;
    const GLfloat verts[8] = {x, y, x + w, y, x, y + h, x + w, y + h};
    const GLfloat cols[16] = {tl.r, tl.g, tl.b, tl.a, tr.r, tr.g, tr.b, tr.a,
                              bl.r, bl.g, bl.b, bl.a, br.r, br.g, br.b, br.a};
    glDisable(GL_TEXTURE_2D);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    glVertexPointer(2, GL_FLOAT, 0, verts);
    glColorPointer(4, GL_FLOAT, 0, cols);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glDisableClientState(GL_COLOR_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
    glColor4f(1.f, 1.f, 1.f, 1.f);  // colour arrays leave current colour undefined
}

}  // namespace

namespace {
const char *g_gradient_tag = nullptr;
// PARITY: ENHANCEMENT test log (FFD_FRAME_LOG)
void LogGradient(float x, float y, float w, float h, const Color &a, const Color &b) {
    static const bool on = std::getenv("FFD_FRAME_LOG") != nullptr;
    if (!on || (a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a)) return;  // (a plain fill: FillRect)
    static std::set<std::string> seen;
    char line[160];
    std::snprintf(line, sizeof line, "frame: gradient:%s %.0f %.0f %.0f %.0f\n", g_gradient_tag ? g_gradient_tag : "untagged", x, y, w, h);
    if (seen.insert(line).second) std::fputs(line, stdout);
}
}  // namespace

GradientTag::GradientTag(const char *tag) : prev(g_gradient_tag) { g_gradient_tag = tag; }
GradientTag::~GradientTag() { g_gradient_tag = prev; }

void FillGradient(float x, float y, float w, float h, const Color &top, const Color &bottom) {
    LogGradient(x, y, w, h, top, bottom);
    FillQuad4(x, y, w, h, top, top, bottom, bottom);
}

void FillGradientH(float x, float y, float w, float h, const Color &left, const Color &right) {
    LogGradient(x, y, w, h, left, right);
    FillQuad4(x, y, w, h, left, right, left, right);
}

void FillDisc(float x, float y, float rx, float ry, const Color &inner, const Color &outer, int segments) {
    if (BleedCheck()) return;
    std::vector<GLfloat> verts{x, y}, cols{inner.r, inner.g, inner.b, inner.a};
    for (int i = 0; i <= segments; ++i) {
        const float a = 6.2831853f * static_cast<float>(i) / static_cast<float>(segments);
        verts.insert(verts.end(), {x + rx * std::cos(a), y + ry * std::sin(a)});
        cols.insert(cols.end(), {outer.r, outer.g, outer.b, outer.a});
    }
    glDisable(GL_TEXTURE_2D);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    glVertexPointer(2, GL_FLOAT, 0, verts.data());
    glColorPointer(4, GL_FLOAT, 0, cols.data());
    glDrawArrays(GL_TRIANGLE_FAN, 0, segments + 2);
    glDisableClientState(GL_COLOR_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
    glColor4f(1.f, 1.f, 1.f, 1.f);
}

namespace {

bool g_silhouette = false;
Color g_silhouette_color;
TexColors g_colors;

// MODULATE (normal) or the silhouette combiner, with the primary colour.
void ApplyTexEnv(const Color &tint) {
    if (!g_silhouette) {
        const Color &a = g_colors.a, &b = g_colors.b;
        if (b.r > 0.f || b.g > 0.f || b.b > 0.f) {
            const GLfloat env[4] = {tint.r * a.r, tint.g * a.g, tint.b * a.b, 1.f};
            glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_BLEND);
            glTexEnvfv(GL_TEXTURE_ENV, GL_TEXTURE_ENV_COLOR, env);
            glColor4f(b.r, b.g, b.b, tint.a * a.a);
            return;
        }
        glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
        glColor4f(tint.r * a.r, tint.g * a.g, tint.b * a.b, tint.a * a.a);
        return;
    }
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_COMBINE);
    glTexEnvi(GL_TEXTURE_ENV, GL_COMBINE_RGB, GL_REPLACE);
    glTexEnvi(GL_TEXTURE_ENV, GL_SRC0_RGB, GL_PRIMARY_COLOR);
    glTexEnvi(GL_TEXTURE_ENV, GL_OPERAND0_RGB, GL_SRC_COLOR);
    glTexEnvi(GL_TEXTURE_ENV, GL_COMBINE_ALPHA, GL_MODULATE);
    glTexEnvi(GL_TEXTURE_ENV, GL_SRC0_ALPHA, GL_TEXTURE);
    glTexEnvi(GL_TEXTURE_ENV, GL_OPERAND0_ALPHA, GL_SRC_ALPHA);
    glTexEnvi(GL_TEXTURE_ENV, GL_SRC1_ALPHA, GL_PRIMARY_COLOR);
    glTexEnvi(GL_TEXTURE_ENV, GL_OPERAND1_ALPHA, GL_SRC_ALPHA);
    glColor4f(g_silhouette_color.r, g_silhouette_color.g, g_silhouette_color.b, g_silhouette_color.a * tint.a);
}

void RestoreTexEnv() {
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glColor4f(1.f, 1.f, 1.f, 1.f);
}

// Textured quad of size (w, h) at (x, y) with UVs (u0, v0)-(u1, v1).
void DrawTexturedQuad(const Texture &tex, float x, float y, float w, float h, float u0, float v0, float u1, float v1,
                      const Color &tint) {
    // Local-space quad; placement goes through the matrix stack.
    const GLfloat verts[8] = {0, 0, w, 0, 0, h, w, h};
    const GLfloat whole[8] = {u0, v0, u1, v0, u0, v1, u1, v1};
    GLfloat uvs[8];
    Inside(tex, whole, uvs);

    glPushMatrix();
    glTranslatef(x, y, 0.f);
    if (BleedCheck()) {
        DrawMask(tex, CellOf(tex, uvs, 8), 0, verts, uvs, 4, GL_TRIANGLE_STRIP);
        glPopMatrix();
        return;
    }

    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, tex.id);
    ApplyTexEnv(tint);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glVertexPointer(2, GL_FLOAT, 0, verts);
    glTexCoordPointer(2, GL_FLOAT, 0, uvs);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
    glBindTexture(GL_TEXTURE_2D, 0);
    glDisable(GL_TEXTURE_2D);
    RestoreTexEnv();
    glPopMatrix();
}

}  // namespace

void DrawSprite(const Texture &tex, float x, float y, float scale, const Color &tint) {
    DrawSpriteRegion(tex, Rect{0, 0, tex.width, tex.height}, x, y, scale, false, tint);
}

void DrawSpriteRegion(const Texture &tex, const Rect &src, float x, float y, float scale, bool mirror_x,
                      const Color &tint) {
    if (!tex.id || !(scale > 0.f) || tex.tex_w <= 0 || tex.tex_h <= 0) return;
    const int x0 = std::clamp(src.x, 0, tex.width), y0 = std::clamp(src.y, 0, tex.height);
    const int x1 = std::clamp(src.x + src.w, 0, tex.width), y1 = std::clamp(src.y + src.h, 0, tex.height);
    if (x1 <= x0 || y1 <= y0) return;
    const float tw = static_cast<float>(tex.tex_w), th = static_cast<float>(tex.tex_h);
    float u0 = static_cast<float>(x0) / tw, u1 = static_cast<float>(x1) / tw;
    if (mirror_x) std::swap(u0, u1);
    DrawTexturedQuad(tex, x, y, static_cast<float>(x1 - x0) * scale, static_cast<float>(y1 - y0) * scale, u0,
                     static_cast<float>(y0) / th, u1, static_cast<float>(y1) / th, tint);
}

void DrawSpriteStretched(const Texture &tex, const Rect &src, float x, float y, float w, float h,
                         const Color &tint) {
    if (!tex.id || !(w > 0.f) || !(h > 0.f) || tex.tex_w <= 0 || tex.tex_h <= 0) return;
    const int x0 = std::clamp(src.x, 0, tex.width), y0 = std::clamp(src.y, 0, tex.height);
    const int x1 = std::clamp(src.x + src.w, 0, tex.width), y1 = std::clamp(src.y + src.h, 0, tex.height);
    if (x1 <= x0 || y1 <= y0) return;
    const float tw = static_cast<float>(tex.tex_w), th = static_cast<float>(tex.tex_h);
    DrawTexturedQuad(tex, x, y, w, h, static_cast<float>(x0) / tw, static_cast<float>(y0) / th,
                     static_cast<float>(x1) / tw, static_cast<float>(y1) / th, tint);
}

void SpriteBatch::Begin(const Texture &tex) {
    tex_ = &tex;
    Clear();
}

void SpriteBatch::Add(const Rect &src, float x, float y, float w, float h, bool flip_x, bool flip_y, float inset) {
    if (!flip_x && !flip_y) return AddEdges(src, x, y, x + w, y + h, inset);
    if (!tex_ || !tex_->id || tex_->tex_w <= 0 || tex_->tex_h <= 0) return;
    const float tw = static_cast<float>(tex_->tex_w), th = static_cast<float>(tex_->tex_h);
    float u0 = (static_cast<float>(src.x) + inset) / tw, u1 = (static_cast<float>(src.x + src.w) - inset) / tw;
    float v0 = (static_cast<float>(src.y) + inset) / th, v1 = (static_cast<float>(src.y + src.h) - inset) / th;
    if (flip_x) std::swap(u0, u1);
    if (flip_y) std::swap(v0, v1);
    const float x1 = x + w, y1 = y + h;
    const float q[12] = {x, y, x1, y, x, y1, x1, y, x1, y1, x, y1};
    const float t[12] = {u0, v0, u1, v0, u0, v1, u1, v0, u1, v1, u0, v1};
    xy_.insert(xy_.end(), q, q + 12);
    uv_.insert(uv_.end(), t, t + 12);
    if (BleedCheck()) src_.push_back(src);
}

void SpriteBatch::AddEdges(const Rect &src, float x0, float y0, float x1, float y1, float inset, int pad) {
    if (!tex_ || !tex_->id || tex_->tex_w <= 0 || tex_->tex_h <= 0) return;
    const float tw = static_cast<float>(tex_->tex_w), th = static_cast<float>(tex_->tex_h);
    const float u0 = (static_cast<float>(src.x) + inset) / tw, u1 = (static_cast<float>(src.x + src.w) - inset) / tw;
    const float v0 = (static_cast<float>(src.y) + inset) / th, v1 = (static_cast<float>(src.y + src.h) - inset) / th;
    const float q[12] = {x0, y0, x1, y0, x0, y1, x1, y0, x1, y1, x0, y1};
    const float t[12] = {u0, v0, u1, v0, u0, v1, u1, v0, u1, v1, u0, v1};
    xy_.insert(xy_.end(), q, q + 12);
    uv_.insert(uv_.end(), t, t + 12);
    if (BleedCheck()) src_.push_back({src.x - pad, src.y - pad, src.w + 2 * pad, src.h + 2 * pad});
}

void SpriteBatch::Flush(const Color &tint) {
    Draw(tint);
    Clear();
}

void SpriteBatch::Draw(const Color &tint) const {
    if (BleedCheck()) {
        for (size_t i = 0; tex_ && i < src_.size(); ++i) DrawMask(*tex_, src_[i], 0, &xy_[12 * i], &uv_[12 * i], 6, GL_TRIANGLES);
        return;
    }
    if (tex_ && tex_->id && !xy_.empty()) {
        glEnable(GL_TEXTURE_2D);
        glBindTexture(GL_TEXTURE_2D, tex_->id);
        ApplyTexEnv(tint);
        glEnableClientState(GL_VERTEX_ARRAY);
        glEnableClientState(GL_TEXTURE_COORD_ARRAY);
        glVertexPointer(2, GL_FLOAT, 0, xy_.data());
        glTexCoordPointer(2, GL_FLOAT, 0, uv_.data());
        glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(xy_.size() / 2));
        glDisableClientState(GL_TEXTURE_COORD_ARRAY);
        glDisableClientState(GL_VERTEX_ARRAY);
        glBindTexture(GL_TEXTURE_2D, 0);
        glDisable(GL_TEXTURE_2D);
        RestoreTexEnv();
    }
}

int DrainGlErrors(const char *where) {
    int n = 0;
    for (GLenum e = glGetError(); e != GL_NO_ERROR && n < 32; e = glGetError()) {
        std::fprintf(stderr, "GL error 0x%04x at %s\n", static_cast<unsigned>(e), where);
        ++n;
    }
    return n;
}

bool CaptureView(int win_h, const Viewport &vp, Texture *tex) {
    if (!tex || vp.w <= 0 || vp.h <= 0) return false;
    const int tw = UpperPowerOfTwo(vp.w), th = UpperPowerOfTwo(vp.h);
    if (!tex->id || tex->tex_w != tw || tex->tex_h != th) {
        DestroyTexture(tex);
        GLuint id = 0;
        glGenTextures(1, &id);
        glBindTexture(GL_TEXTURE_2D, id);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, tw, th, 0, GL_RGB, GL_UNSIGNED_BYTE, nullptr);
        if (g_copies_on) g_copies[id] = {tw, th, {}};
        tex->id = id;
        tex->tex_w = tw;
        tex->tex_h = th;
    }
    tex->width = vp.w;
    tex->height = vp.h;
    glBindTexture(GL_TEXTURE_2D, tex->id);
    glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, g_org_x + vp.x, g_org_y + win_h - (vp.y + vp.h), vp.w, vp.h);
    glBindTexture(GL_TEXTURE_2D, 0);
    return DrainGlErrors("CaptureView") == 0;
}

void DrawCapture(const Texture &tex, float x, float y, float w, float h, const Color &tint) {
    if (BleedCheck()) return;
    if (!tex.id || tex.tex_w <= 0 || tex.tex_h <= 0) return;
    const GLfloat u1 = static_cast<GLfloat>(tex.width) / static_cast<GLfloat>(tex.tex_w);
    const GLfloat v1 = static_cast<GLfloat>(tex.height) / static_cast<GLfloat>(tex.tex_h);
    // Rows are bottom-up: the top of the quad samples v1.
    const GLfloat verts[8] = {x, y, x + w, y, x, y + h, x + w, y + h};
    const GLfloat uvs[8] = {0.f, v1, u1, v1, 0.f, 0.f, u1, 0.f};
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, tex.id);
    glColor4f(tint.r, tint.g, tint.b, tint.a);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glVertexPointer(2, GL_FLOAT, 0, verts);
    glTexCoordPointer(2, GL_FLOAT, 0, uvs);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
    glBindTexture(GL_TEXTURE_2D, 0);
    glColor4f(1.f, 1.f, 1.f, 1.f);
}

bool ReadPixels(int win_h, int x, int y, int w, int h, std::vector<uint8_t> *out) {
    const size_t stride = static_cast<size_t>(w) * 4;
    std::vector<uint8_t> px(stride * static_cast<size_t>(h));
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(g_org_x + x, g_org_y + win_h - y - h, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    out->resize(px.size());
    for (int r = 0; r < h; ++r) std::memcpy(&(*out)[static_cast<size_t>(r) * stride], &px[static_cast<size_t>(h - 1 - r) * stride], stride);
    return DrainGlErrors("glReadPixels") == 0;
}

void FrameCover(int width, int height, float *mean, int *spread) {
    std::vector<uint8_t> px(static_cast<size_t>(width) * 4 * static_cast<size_t>(height));
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(g_org_x, g_org_y, width, height, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    uint64_t sum = 0;
    std::array<int, 3> lo{255, 255, 255}, hi{0, 0, 0};
    uint64_t n = 0;
    for (size_t i = 0; i < px.size(); i += 4 * 7)  // (every seventh pixel)
        for (size_t c = 0; c < 3; ++c) {
            const int v = px[i + c];
            sum += static_cast<uint64_t>(v), ++n, lo[c] = std::min(lo[c], v), hi[c] = std::max(hi[c], v);
        }
    *mean = n == 0 ? 0.f : static_cast<float>(static_cast<double>(sum) / static_cast<double>(n));
    *spread = std::max({hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2], 0});
}

bool WriteScreenshot(const std::string &path, int width, int height, std::string *error) {
    if (width <= 0 || height <= 0) {
        if (error) *error = "empty framebuffer";
        return false;
    }
    const size_t stride = static_cast<size_t>(width) * 4;
    std::vector<uint8_t> px(stride * height);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(g_org_x, g_org_y, width, height, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    if (DrainGlErrors("glReadPixels") != 0) {
        if (error) *error = "glReadPixels failed";
        return false;
    }
    // GL rows are bottom-up; force opaque alpha so viewers don't show holes.
    std::vector<uint8_t> flipped(px.size());
    for (int y = 0; y < height; ++y) {
        std::memcpy(&flipped[static_cast<size_t>(y) * stride], &px[static_cast<size_t>(height - 1 - y) * stride],
                    stride);
    }
    for (size_t i = 3; i < flipped.size(); i += 4) flipped[i] = 0xFF;

    return WritePng(path, flipped.data(), width, height, error);
}

// ---------------------------------------------------------------------------
// 3D field view

namespace {

void MatMul(const float a[16], const float b[16], float out[16]) {  // out = a * b (column-major)
    float r[16];
    for (int c = 0; c < 4; ++c)
        for (int rr = 0; rr < 4; ++rr) {
            float v = 0.f;
            for (int k = 0; k < 4; ++k) v += a[k * 4 + rr] * b[c * 4 + k];
            r[c * 4 + rr] = v;
        }
    std::memcpy(out, r, sizeof(r));
}

void MatVec(const float m[16], const float v[4], float out[4]) {
    for (int rr = 0; rr < 4; ++rr)
        out[rr] = m[rr] * v[0] + m[4 + rr] * v[1] + m[8 + rr] * v[2] + m[12 + rr] * v[3];
}

}  // namespace

Camera3D MakeCamera(float vw, float vh, float fovy_deg, float znear, float zfar, const float eye[3],
                    const float target[3], const float up[3]) {
    Camera3D c;
    c.vw = vw;
    c.vh = vh;
    const float f = 1.f / std::tan(fovy_deg * 3.14159265f / 360.f);
    const float aspect = vh > 0.f ? vw / vh : 1.f;
    std::memset(c.proj, 0, sizeof(c.proj));
    c.proj[0] = f / aspect;
    c.proj[5] = f;
    c.proj[10] = (zfar + znear) / (znear - zfar);
    c.proj[11] = -1.f;
    c.proj[14] = 2.f * zfar * znear / (znear - zfar);
    float fw[3] = {target[0] - eye[0], target[1] - eye[1], target[2] - eye[2]};
    const auto norm = [](float v[3]) {
        const float l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
        if (l > 0.f) {
            v[0] /= l;
            v[1] /= l;
            v[2] /= l;
        }
    };
    norm(fw);
    float s[3] = {fw[1] * up[2] - fw[2] * up[1], fw[2] * up[0] - fw[0] * up[2], fw[0] * up[1] - fw[1] * up[0]};
    norm(s);
    const float u[3] = {s[1] * fw[2] - s[2] * fw[1], s[2] * fw[0] - s[0] * fw[2], s[0] * fw[1] - s[1] * fw[0]};
    const float v[16] = {s[0], u[0], -fw[0], 0.f, s[1], u[1], -fw[1], 0.f, s[2], u[2], -fw[2], 0.f,
                         -(s[0] * eye[0] + s[1] * eye[1] + s[2] * eye[2]),
                         -(u[0] * eye[0] + u[1] * eye[1] + u[2] * eye[2]),
                         fw[0] * eye[0] + fw[1] * eye[1] + fw[2] * eye[2], 1.f};
    std::memcpy(c.view, v, sizeof(v));
    return c;
}

bool Camera3D::Project(float x, float y, float z, float *sx, float *sy, float *w) const {
    float pv[16];
    MatMul(proj, view, pv);
    const float p[4] = {x, y, z, 1.f};
    float clip[4];
    MatVec(pv, p, clip);
    if (w) *w = clip[3];
    if (clip[3] <= 1e-4f) return false;
    *sx = (clip[0] / clip[3] + 1.f) * 0.5f * vw;
    *sy = (1.f - clip[1] / clip[3]) * 0.5f * vh;
    return true;
}

void Begin3D(int win_h, const Viewport &vp, const Camera3D &cam) {
    glViewport(g_org_x + vp.x, g_org_y + win_h - (vp.y + vp.h), vp.w, vp.h);
    glMatrixMode(GL_PROJECTION);
    glLoadMatrixf(cam.proj);
    glMatrixMode(GL_MODELVIEW);
    glLoadMatrixf(cam.view);
}

void SetFog(bool enable, float start, float end, const Color &color) {
    if (!enable) {
        glDisable(GL_FOG);
        return;
    }
    const GLfloat c[4] = {color.r, color.g, color.b, color.a};
    glFogf(GL_FOG_MODE, static_cast<GLfloat>(GL_LINEAR));
    glFogf(GL_FOG_START, start);
    glFogf(GL_FOG_END, end);
    glFogfv(GL_FOG_COLOR, c);
    glEnable(GL_FOG);
}

void SetTexColors(const TexColors &c) { g_colors = c; }
bool PlainTexColors() {
    const Color &a = g_colors.a, &b = g_colors.b;
    return a.r == 1.f && a.g == 1.f && a.b == 1.f && a.a == 1.f && b.r == 0.f && b.g == 0.f && b.b == 0.f;
}

void SetAdditive(bool enable) { glBlendFunc(GL_SRC_ALPHA, enable ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA); }

// MtxGraphics3D::SetBlendMode @ 0x370884's table (0x318098): 0 off, 1 / 3 alpha, 2 additive, 4 multiply,
// 5 / 6 / 7 inverting.
void SetBlendMode(int mode) {
    static constexpr GLenum kSrc[8] = {GL_SRC_ALPHA, GL_SRC_ALPHA, GL_SRC_ALPHA, GL_SRC_ALPHA, GL_ZERO,
                                       GL_ONE_MINUS_DST_COLOR, GL_ONE_MINUS_DST_COLOR, GL_ONE_MINUS_DST_COLOR};
    static constexpr GLenum kDst[8] = {GL_ONE_MINUS_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA,
                                       GL_SRC_COLOR, GL_ZERO, GL_ONE, GL_ONE_MINUS_SRC_ALPHA};
    if (mode < 0 || mode > 7) return;
    if (mode == 0) {
        glDisable(GL_BLEND);
        return;
    }
    glEnable(GL_BLEND);
    glBlendFunc(kSrc[mode], kDst[mode]);
}

void DrawTexturedQuadXY(const Texture &tex, const float *xy, const float *whole, const Color &tint) {
    if (!tex.id) return;
    float uv[8];
    Inside(tex, whole, uv);
    if (BleedCheck()) return DrawMask(tex, CellOf(tex, uv, 8), 0, xy, uv, 4, GL_TRIANGLE_STRIP);
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, tex.id);
    ApplyTexEnv(tint);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glVertexPointer(2, GL_FLOAT, 0, xy);
    glTexCoordPointer(2, GL_FLOAT, 0, uv);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
    glBindTexture(GL_TEXTURE_2D, 0);
    glDisable(GL_TEXTURE_2D);
    RestoreTexEnv();
}

void DrawColoredVerts(const float *xy, const float *rgba, int n, bool fan, bool lines) {
    if (n < 2 || BleedCheck()) return;
    glDisable(GL_TEXTURE_2D);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    glVertexPointer(2, GL_FLOAT, 0, xy);
    glColorPointer(4, GL_FLOAT, 0, rgba);
    glDrawArrays(lines ? GL_LINE_LOOP : fan ? GL_TRIANGLE_FAN : GL_TRIANGLE_STRIP, 0, n);
    glDisableClientState(GL_COLOR_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
}

void SetSilhouette(bool enable, const Color &color) {
    g_silhouette = enable;
    g_silhouette_color = color;
}

void WarmUp(int width, int height) {
    // Fixed-function GL is emulated with generated shaders: desktop drivers
    // (NVIDIA measured: 12-96 ms) build one the first time a state mix is
    // drawn, and the stall lands in a later SwapBuffers. Draw every mix the
    // port uses once, invisibly (alpha 0 fails the alpha test), so no scene
    // pays for it later: textured MODULATE and the silhouette combiner,
    // untextured flat and gradient fills, each with fog off and on.
    if (width <= 0 || height <= 0) return;
    static const uint8_t kTexel[4 * 4] = {255, 255, 255, 255, 255, 255, 255, 255,
                                          255, 255, 255, 255, 255, 255, 255, 255};
    Texture tex;
    if (!UploadRgba(kTexel, 2, 2, &tex)) return;
    Begin2D(width, height);
    const Color clear{0.f, 0.f, 0.f, 0.f};
    for (int fog = 0; fog < 2; ++fog) {
        SetFog(fog != 0, 0.f, 1.f, clear);
        for (int sil = 0; sil < 2; ++sil) {
            SetSilhouette(sil != 0, clear);
            DrawSpriteRegion(tex, {0, 0, 2, 2}, 0.f, 0.f, 1.f, false, clear);
            SpriteBatch batch;
            batch.Begin(tex);
            batch.Add({0, 0, 2, 2}, 0.f, 0.f, 2.f, 2.f);
            batch.Flush(clear);
        }
        SetSilhouette(false);
        FillRect(0.f, 0.f, 2.f, 2.f, clear);
        const GradientTag tag("warmup");
        FillGradient(0.f, 0.f, 2.f, 2.f, clear, {0.f, 0.f, 0.f, 0.001f});
    }
    SetFog(false);
    glFinish();
    DestroyTexture(&tex);
}

// The scales pushed (tests: MapPoint, where a text drawn under them lands; a rotation pushes none).
static std::vector<std::array<float, 3>> g_scales;
void MapPoint(float *x, float *y, float *k) {
    for (size_t i = g_scales.size(); i-- > 0;) {
        const auto &t = g_scales[i];
        *x = t[0] + t[2] * (*x - t[0]), *y = t[1] + t[2] * (*y - t[1]), *k *= t[2];
    }
}

void PushScaleAbout(float cx, float cy, float scale) {
    g_scales.push_back({cx, cy, scale});
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glTranslatef(cx, cy, 0.f);
    glScalef(scale, scale, 1.f);
    glTranslatef(-cx, -cy, 0.f);
}

void PushRotateAbout(float cx, float cy, float radians) {
    g_scales.push_back({0.f, 0.f, 1.f});
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glTranslatef(cx, cy, 0.f);
    glRotatef(radians * 57.29578f, 0.f, 0.f, 1.f);
    glTranslatef(-cx, -cy, 0.f);
}

void PopTransform() {
    if (!g_scales.empty()) g_scales.pop_back();
    glMatrixMode(GL_MODELVIEW);
    glPopMatrix();
}

}  // namespace ffd::render
