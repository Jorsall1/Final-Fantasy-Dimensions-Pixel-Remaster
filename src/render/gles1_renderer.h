// gles1_renderer.h -- minimal GLES 1.x fixed-function renderer used during
// bring-up. It exercises exactly the subset libjniproxy.so imports
// (FUNCTION_MAP.md section 3): matrix stack (glMatrixMode / glLoadIdentity /
// glPushMatrix / glPopMatrix / glTranslatef / glLoadMatrixf), client arrays
// (glVertexPointer / glTexCoordPointer / glColorPointer), glTexEnvi,
// glAlphaFunc, glColor4f, glFog*, glDrawArrays. It is the seed for the
// MtxGraphics3D port.
//
// Textures follow the engine's calcUpper2Power convention: images are padded to
// power-of-two storage (GLES 1.1 has no NPOT) and sampled with GL_NEAREST so
// pixel art stays crisp.
//
// This software may be modified and distributed under the terms of the MIT license.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ffd::render {

struct Texture {
    unsigned int id = 0;
    int width = 0;   // image size
    int height = 0;
    int tex_w = 0;   // power-of-two storage size
    int tex_h = 0;
};

struct Color {
    float r = 1, g = 1, b = 1, a = 1;
};

// Next power of two >= v (engine: calcUpper2Power). Returns 1 for v <= 1.
int UpperPowerOfTwo(int v);

// One-time fixed-function state: blend, alpha test, texenv, fog off.
void InitState();

// Logs the GL version strings to stdout.
void LogGlInfo();

// Decode a texture container -- ICP (paletted, render/icp_image.h), INP, or a
// plain PNG -- and upload it as an RGBA texture (GL_NEAREST, clamp).
bool LoadTexture(const uint8_t *data, size_t size, Texture *out, std::string *error);
bool UploadRgba(const uint8_t *rgba, int width, int height, Texture *out);
// While `keep` is set, the picture of the last UploadRgba (width x height x RGBA) is kept in it.
void KeepUpload(std::vector<uint8_t> *keep);
// FFD_FLOOR_CHECK (tests): the uploaded pixels of `tex` (tex_w x tex_h).
bool ReadTexture(const Texture &tex, std::vector<uint8_t> *rgba);
// A sheet of cells of `cell` pixels laid out with a gutter of one pixel round each (its own edge pixels again): whatever rounds over a
// cell's edge reads the cell. Cell (c, r) starts at (c * (cell + 2) + 1, r * (cell + 2) + 1).
bool UploadWithGutters(const std::vector<uint8_t> &rgba, int width, int height, int cell, Texture *out);
void DestroyTexture(Texture *tex);

// Set viewport + a 2D orthographic projection, origin top-left, in pixels.
void Begin2D(int width, int height);
void Clear(const Color &c);

// The engine lays everything out on a fixed virtual screen (640x384: the
// touch scale in Java_..._render, 0x6f458) and MainScene::SetViewPort fits it
// to the device, which leaves bars on any other aspect ratio (the Android build
// fills them with the left/right/top/bottom.png border art).
//
// The port instead grows the virtual screen to the window's aspect ratio so
// the view always covers the whole window with no bars:
//   wider than 5:3   -> height stays 384, width = round(384 * aspect)
//   narrower than 5:3 -> width stays 640, height = round(640 / aspect)
// The original 640x384 layout becomes a "safe area" centred in that view
// (safe_x / safe_y); full-screen layers (sky, fades, maps) use vw x vh.
// integer_scale snaps the scale to a whole number of window pixels per
// virtual pixel (crisp pixel art), growing the view instead of letterboxing.
struct Viewport {
    int x = 0, y = 0, w = 0, h = 0;  // window rectangle (top-left origin)
    float scale = 1.f;               // window pixels per virtual pixel
    int vw = 0, vh = 0;              // virtual view size
    float safe_x = 0.f, safe_y = 0.f;  // offset of the base layout inside the view
    float edge_x = 0.f, edge_y = 0.f;  // (Android: cutout, round corners) windows that reach the view's sides end this far inside; 0 on the PC
};
Viewport ComputeView(int win_w, int win_h, int base_w, int base_h, bool integer_scale);
// A view at an explicit window-pixels-per-virtual-pixel scale (the field's
// integer-texel zoom). The view always covers the whole window.
Viewport ComputeViewAtScale(int win_w, int win_h, int base_w, int base_h, float scale);
// ComputeView with the base layout at least inset_x / inset_y window pixels from the sides (platform::ScreenInsets: a camera cutout,
// round corners); the view still covers the whole window. The same as ComputeView where the layout has that room anyway.
Viewport ComputeViewInside(int win_w, int win_h, int base_w, int base_h, int inset_x, int inset_y);
// The 16:9 picture (Settings: Screen Shape): every draw and read-back from here on is x / y drawing-surface pixels from the bottom left.
void SetOrigin(int x, int y);
// glViewport + ortho so draw calls use virtual coordinates (vp.vw x vp.vh).
void BeginVirtual(int win_h, const Viewport &vp);
// B7 (Milestone 101): the one pixel-snapping rule of every moving sprite (field layers / charas, battle actors /
// weapons / effects): a virtual coordinate snapped down to whole *window* pixels of the current BeginVirtual scale
// (floor(p * scale + 0.001) / scale), so interpolated positions move by whole output pixels on every scale.
float SnapPx(float p);
// The nearest whole window pixel: edges two pictures share (tiles, the copies of a backdrop), so both round to the same one.
float RoundPx(float p);
// FFD_SNAP_CANARY (tests): the edge rules of Milestone 123 and before: sprites on whole virtual pixels, tiles inset, no edge bias.
bool SnapCanary();

// Draws only between the virtual rows y0 and y1 (whole window pixels, RoundPx's) until ClipOff.
void ClipRows(int win_h, const Viewport &vp, float y0, float y1);
void ClipOff();
// T105 (Milestone 181): draws only inside the virtual rectangle x0..x1, y0..y1 (after the pushed transforms) until ClipOff.
void ClipRect(int win_h, const Viewport &vp, float x0, float y0, float x1, float y1);

// A GL context the system took away (Android): from KeepCopies on every texture's pixels are kept in memory too; RestoreTextures puts
// them into the new context under their old names (a captured picture comes back empty) and returns how many. CopyBytes: what they hold.
void KeepCopies();
int RestoreTextures();
size_t CopyBytes();

// Solid rectangle (MtxGraphics3D::FillRect).
void FillRect(float x, float y, float w, float h, const Color &c);

// Vertical gradient quad using a GL colour array (glColorPointer).
void FillGradient(float x, float y, float w, float h, const Color &top, const Color &bottom);
// Horizontal gradient: `left` at x, `right` at x + w.
void FillGradientH(float x, float y, float w, float h, const Color &left, const Color &right);
// Tests (Milestone 153, THE LEFTOVER SWEEP's end check): FFD_FRAME_LOG=1 prints each different gradient fill (two colours) once as
// "frame: gradient:<tag> x y w h"; the callers allowed a gradient (wipes, the screen filter, fog, sky, the Android screens) name
// themselves with a GradientTag for their scope; one without is "untagged" (an old window: tools/imode_menu/check_frames.py fails).
struct GradientTag {
    explicit GradientTag(const char *tag);
    ~GradientTag();
    GradientTag(const GradientTag &) = delete;
    GradientTag &operator=(const GradientTag &) = delete;
    const char *prev;
};
// A disc of `segments` triangles around (x, y): `inner` in the middle, `outer` on the rim.
void FillDisc(float x, float y, float rx, float ry, const Color &inner, const Color &outer, int segments);

// Textured quad, MODULATE texenv with `tint`. Use integer `scale` values for
// pixel art so GL_NEAREST keeps every texel square.
void DrawSprite(const Texture &tex, float x, float y, float scale, const Color &tint = {});

// Source rectangle (in image pixels) of a sprite sheet, e.g. one animation cell.
struct Rect {
    int x = 0, y = 0, w = 0, h = 0;
};

// Draw `src` of `tex` at (x, y), scaled. Clipped to the image; mirror_x flips
// horizontally (the engine's DrawImageEx flip flag).
void DrawSpriteRegion(const Texture &tex, const Rect &src, float x, float y, float scale, bool mirror_x = false,
                      const Color &tint = {});
// Draw `src` of `tex` stretched to w x h (MtxGraphics3D::DrawImageEx with
// independent x / y scales).
void DrawSpriteStretched(const Texture &tex, const Rect &src, float x, float y, float w, float h,
                         const Color &tint = {});

// Batched textured quads from one texture, drawn with a single glDrawArrays
// (GL_TRIANGLES over client arrays) -- the shape of MtxPrimitive /
// MtxGraphics3D::DrawPrimitive, which FieldClass::DrawMapChips fills with one
// quad per run of map chips. Source rects are in image pixels; destination
// size is free so a half-resolution override sheet can be drawn at 2x.
class SpriteBatch {
public:
    void Begin(const Texture &tex);
    // `inset` shrinks the source rect by that many texels on each side
    // (DrawMapChips samples chip (col*32 + 0.5 .. col*32 + 31.5) so scaled
    // chips never bleed into their neighbours).
    void Add(const Rect &src, float x, float y, float w, float h, bool flip_x = false, bool flip_y = false,
             float inset = 0.f);
    // By its edges (two quads with the same edge value share it exactly); `pad`: the texels round `src` that repeat its edge.
    void AddEdges(const Rect &src, float x0, float y0, float x1, float y1, float inset = 0.f, int pad = 0);
    void Flush(const Color &tint = {});  // Draw, then empty the batch
    void Draw(const Color &tint = {}) const;  // draw and keep the quads (a second pass)
    void Clear() {
        xy_.clear();
        uv_.clear();
        src_.clear();
    }
    size_t quads() const { return xy_.size() / 12; }

private:
    const Texture *tex_ = nullptr;
    std::vector<float> xy_, uv_;
    std::vector<Rect> src_;  // (FFD_BLEED_CHECK: each quad's cell)
};

// Test mode FFD_BLEED_CHECK=1 (B2): nothing is drawn but, added up in white, every pixel whose texel lies outside the cell its quad
// stands for: the frame stays black when no picture bleeds. BleedFrame counts the frame's lit pixels (call before SwapBuffers);
// BleedReport prints "bleed check: ..." and says whether there were none.
bool BleedCheck();
void BleedFrame(int win_w, int win_h);
bool BleedReport();

// Pop and log any pending GL errors. Returns how many there were.
int DrainGlErrors(const char *where);

// --- 3D field view (FieldClass::Set3DMode @ 0x3b5774) ----------------------
// A perspective camera over the map plane z = 0 in world pixels (x right,
// y down the map); the camera sits on the -z side. Matrices are column-major
// (glLoadMatrixf order).
struct Camera3D {
    float proj[16] = {};
    float view[16] = {};
    float vw = 0.f, vh = 0.f;  // virtual view size the camera renders into
    // World point -> virtual-view coordinates (origin top-left). `w` is the
    // clip-space w (the distance along the view axis); false if behind.
    bool Project(float x, float y, float z, float *sx, float *sy, float *w = nullptr) const;
};
// gluPerspective(fovy_deg, vw / vh, znear, zfar) * gluLookAt(eye, target, up).
Camera3D MakeCamera(float vw, float vh, float fovy_deg, float znear, float zfar, const float eye[3],
                    const float target[3], const float up[3]);
// glViewport like BeginVirtual, then load the camera's matrices.
void Begin3D(int win_h, const Viewport &vp, const Camera3D &cam);
// Linear fog (GL_FOG): eye distance `start` .. `end` toward `color`.
void SetFog(bool enable, float start = 0.f, float end = 1.f, const Color &color = {});
// Silhouette mode for every textured draw until turned off: RGB becomes
// `color` (texels ignored), alpha = texel alpha * color.a * tint alpha
// (GL_COMBINE: REPLACE rgb with the primary colour, MODULATE alpha). Drawing
// a sprite once normally and once as a fog-coloured silhouette with
// alpha = fog factor fogs billboards in screen space exactly like GL_FOG
// fogs the 3D chips (FieldScene::Draw3D).
void SetSilhouette(bool enable, const Color &color = {});
// The two colours MtxGraphics3D::BindTexture @ 0x3723ac draws a texture with (game/palette_ctrl.h), for every normal
// (non-silhouette) textured draw until reset: out = a * tint * texel + b * (1 - texel), alpha = a.a * tint alpha *
// texel alpha. b black: GL_MODULATE; else GL_BLEND with a as the environment colour and b as the primary one.
struct TexColors {
    Color a{1.f, 1.f, 1.f, 1.f}, b{0.f, 0.f, 0.f, 1.f};
};
void SetTexColors(const TexColors &c);
bool PlainTexColors();  // neither colour changes the texels
// Additive blending (GL_SRC_ALPHA, GL_ONE) for the draws until turned off:
// glows and light effects (the Android encounter ring).
void SetAdditive(bool enable);
// Milestone 97 (the effect pictures): MtxGraphics3D::SetBlendMode's eight modes (1 the default alpha blend), a
// textured quad from four corners (triangle-strip order: xy / uv 8 floats each), and coloured vertices (rgba 4 floats
// each) as a triangle fan / strip or a line loop.
void SetBlendMode(int mode);
void DrawTexturedQuadXY(const Texture &tex, const float *xy, const float *uv, const Color &tint);
void DrawColoredVerts(const float *xy, const float *rgba, int n, bool fan, bool lines);
// Modelview scale about (cx, cy) for the draws until PopTransform.
void PushScaleAbout(float cx, float cy, float scale);
void PushRotateAbout(float cx, float cy, float radians);  // (clockwise on the screen)
void PopTransform();
// Tests: where (x, y) lands under the scales pushed by PushScaleAbout; *k is multiplied by their scale.
void MapPoint(float *x, float *y, float *k);

// Read the current back buffer and write it as a PNG. Call before SwapBuffers.
// Draw every fixed-function state mix the port uses once, invisibly, so the
// driver builds its internal shaders at start-up instead of mid-game (call
// after InitState; leaves the 2D window projection set).
void WarmUp(int width, int height);

// Copy the viewport's window pixels into `tex` (created / resized as
// needed; POT storage, the image in the top-left corner, rows bottom-up as GL
// reads them). The engine's encounter effect draws the field into a screen
// texture the same way (FieldClass::CreateEncountEffectScreen).
bool CaptureView(int win_h, const Viewport &vp, Texture *tex);
// Draw a CaptureView texture over (x, y, w, h) in virtual units, flipped back
// upright, with linear filtering (it is scaled by fractions).
void DrawCapture(const Texture &tex, float x, float y, float w, float h, const Color &tint = {});
// The window's pixels (x, y from the top left), RGBA, the top row first.
bool ReadPixels(int win_h, int x, int y, int w, int h, std::vector<uint8_t> *out);
// How much of a picture the frame is: the mean brightness and the largest difference in a colour channel (0: one colour all over).
void FrameCover(int width, int height, float *mean, int *spread);
bool WriteScreenshot(const std::string &path, int width, int height, std::string *error);

}  // namespace ffd::render
