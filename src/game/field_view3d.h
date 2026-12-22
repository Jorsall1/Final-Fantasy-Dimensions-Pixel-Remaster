// field_view3d.h -- the field's 3D view (world maps): view mode, camera tilt
// ("oblique"), map zoom, the perspective camera and the distance fog.
//
// Sources (libjniproxy.so v1.2.0, FieldClass):
//   View mode +0xaf0 (current) / +0xaf4 (next). InitViewMode @ 0x3baffc and
//     ReleaseMap @ 0x3b08d0 zero both (every map starts flat).
//     ChangeViewMode @ 0x3c3770 (script VIEW_MODE_CHANGE, 0x42) sets next =
//     (current != 1); SceneMain @ 0x3b02a4 applies next at the end of the
//     tick. Mode 1 = 3D: DrawMapField @ 0x3beb1c then calls Set3DMode and
//     Set3DFog instead of the flat ortho view. Nothing else sets the mode:
//     common event 261 toggles it when a map that allows saving anywhere (a
//     world map) is entered, then sets OBLIQUE 40 and MAP_ZOOM 0x40.
//   Oblique +0xfa00 {cur, start, target, age, frames}: InitObliqueInfo
//     @ 0x3c3480 (default field_constant +0x9c), SetOblique @ 0x3c378c
//     (target clamped to +0x9a..+0x9b; frames 0 = immediate), MoveOblique
//     @ 0x3c3590: cur += d * (age + 1) / frames - d * age / frames.
//     IsObliqueActive @ 0x3c1018: age < frames.
//   Map zoom +0xfa14, same layout: InitMapZoomInfo @ 0x3c34bc, SetMapZoom
//     @ 0x3c3814 (clamped to +0x9f..+0xa1), MoveMapZoom @ 0x3c3680. Script
//     MAP_ZOOM: zoom = byte * 16 + 0x800.
//   Set3DMode @ 0x3b5774 (w, h = the field view, FieldClass+0xc / +0x10,
//     640 x 384 scaled to the screen's aspect; the port keeps h = 384 for d
//     and the fog and widens the field of view for a taller virtual view):
//     scale = FieldClass+0x18 (1.125, SceneDraw @ 0x3b0328) * 4096 / zoom
//     (the flat view uses +0x14 = 1.0); d = (h / 2) / tan(22.5 deg), so the
//     target plane shows h world units; pitch = 90 - 0.75 * oblique (deg);
//     eye = (0, d cos pitch, -d sin pitch) around the look point, target 0,
//     Perspective(45, w / h, 1, 1024). Charas (DrawChara @ 0x3c0340, 3D
//     branch) are camera-facing billboards at their map position, scaled
//     back by 1 / scale: they keep their native size at the target plane.
//   Set3DFog @ 0x3bede4: linear fog from 386 (Init3DData @ 0x3af458) to
//     386 + sin(field_constant +0x9e deg) * h / 2 in eye distance, colour
//     field_constant +0xa5..+0xa7 with alpha min(oblique * 254 / +0x9e,
//     254) / 255 (far chips turn translucent as well as hazy).
//
// This software may be modified and distributed under the terms of the MIT license.

#pragma once

#include "fs/field_constant.h"
#include "game/field_mapdraw.h"
#include "game/field_scroll.h"
#include "game/mtx_math.h"
#include "render/gles1_renderer.h"

namespace ffd::game {

// The matrix calls of the verified camera functions that the port's renderer has no use for.
// PARITY: GLUE-ADAPTER
struct CameraNull : fielddraw::CameraGfx {
    void PushMatrix() override {}
    void PopMatrix() override {}
    void SetMatrixMode(int32_t) override {}
    void LoadIdentity() override {}
    void Ortho(float, float, float, float, float, float) override {}
    void Perspective(float, float, float, float) override {}
    void BuildUpVector(float[9], float) override {}
    void LookAt(const float[9]) override {}
    void UnProjectRatio1(const float[3], float out[4]) override { out[0] = out[1] = out[2] = 0.f, out[3] = 1.f; }
    void CalcTransposeMatrix(float[16]) override {}
    void MulFlip(float[16], int32_t) override {}
    void SetDepthTest(bool) override {}
    void SetFogEnable(bool) override {}
    void Scale(float, float, float, float) override {}
    void ViewPort(float, float, float[16]) override {}
    void GetMatrix(int32_t, float[16]) override {}
    void Invert(float[16]) override {}
    void DrawFar() override {}
    void Set3DFog() override {}
    void DrawBGLayerAnime() override {}
    void DrawMapAll() override {}
    void DrawEffect() override {}
    void DrawScreenFilter() override {}
};

class FieldView3D {
public:
    // Milestone 100: the view mode / oblique / zoom words are the verified FieldClass state (game/field_scroll.h:
    // +0xaf0 / +0xaf4, +0xfa00, +0xfa14), driven by the scene through fieldscr::SetOblique / MoveOblique / ...; this
    // class only reads them for the camera and the fog.
    // `fog`: FieldClass+0xf9d0, in the mode state's view block.
    void Init(const fs::FieldConstant &c, const fieldscr::State *view, const int32_t *fog) {
        k_ = c;
        v_ = view;
        fog_ = fog;
    }
    bool Busy() const { return ObliqueBusy() || ZoomBusy(); }
    bool ObliqueBusy() const { return fieldscr::IsObliqueActive(*v_); }  // +0xfa0c < +0xfa10
    bool ZoomBusy() const { return fieldscr::IsMapZoomActive(*v_); }     // +0xfa20 < +0xfa24

    bool is_3d() const { return v_ && fieldscr::IsViewMode3D(*v_); }
    int oblique() const { return v_ ? v_->obl[fieldscr::kCur] : 0; }
    int zoom() const { return v_ ? v_->zoom[fieldscr::kCur] : 0; }

    // The verified Set3DMode (game/field_mapdraw.h) for a vw x vh view at this tick's and the next tween step's
    // oblique / zoom and the look chara's height (z0 -> z1), blended by `alpha`: the camera, the scale, the far plane.
    void Update(int vw, int vh, float alpha, int z0, int z1);
    const render::Camera3D &camera() const { return cam_; }
    // The view's matrices over the map's pixels around the look point, with their inverses (the original's F+0xf8cc..0xf98c).
    struct Plane {
        mtx::GfxMatrices g;
        fielddraw::Camera c;
    };
    const Plane &plane() const { return plane_; }
    // Camera-to-target distance (F+0xf8ac): (h / 2) / tan(22.5 deg). A billboard at eye depth w draws at EyeDistance /
    // w of its native size.
    static float EyeDistance();
    // Map pixels -> world units around the look point (Set3DMode's scale).
    float MapScale() const { return scale_; }
    // Map pixels from the look point to the far edge of the ground (the view's upper half and 64 more).
    static float FarReach(int vh);
    // Set3DFog: enable GL fog for the 3D view.
    void ApplyFog(float alpha) const;
    // The same linear fog for a billboard at eye depth `w`: 0 = clear,
    // 1 = fully fog-coloured (GL_LINEAR: (w - start) / (end - start)).
    float FogAmount(float w) const;
    // Fog colour word FieldClass+0xf9d0 (fieldmode::State::f8ac, the one copy). Init3DData / InitInit (every map
    // change) set it to GameClass::GetColor(+0xa5, +0xa6, +0xa7, 0xff) @
    // 0x3dc444 = r << 24 | g << 16 | b << 8 | 0xff; FOG_CONTROL overwrites
    // it. Set3DFog @ 0x3bede4 feeds bits 16..23 / 8..15 / 0..7 to
    // glFogfv(GL_FOG_COLOR) as R / G / B, so field_constant's default
    // (192, 208, 255) renders as (208, 255, 255) and a script word 0xff588179
    // as (0x58, 0x81, 0x79). FogColor() is that colour (also the 3D view's
    // sky: everything past the far plane is fully fogged).
    uint32_t fog_word() const { return fog_ ? static_cast<uint32_t>(*fog_) : 0; }
    render::Color FogColor() const;
    // The view's row (virtual px) of the ground's far edge, the line DrawFar's sky meets; negative when the ground fills
    // the view (walking).
    float FarHorizonY(int vh) const;
    float HorizonRow(int vh) const { return static_cast<float>(vh) * 0.5f - far_row_; }  // the same row, negative above the view
    // The row where the ground first shows through the fog (above it the fog hides it all: its distance is past the fog's
    // end): HorizonRow at least, vh at most.
    float FogClearY(int vh) const;

private:
    struct FogState {
        float start, end, alpha;
    };
    FogState VerifiedFog(int32_t oblique) const;

    fs::FieldConstant k_;
    const int32_t *fog_ = nullptr;
    render::Camera3D cam_{};
    Plane plane_;
    float scale_ = 1.f, far_row_ = -1.f;  // far_row_: the far edge's height over the view's centre (px)
    const fieldscr::State *v_ = nullptr;
};

}  // namespace ffd::game
