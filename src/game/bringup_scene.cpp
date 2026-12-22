// bringup_scene.cpp -- see bringup_scene.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: ENHANCEMENT bring-up / test scene (--bringup)

#include "game/bringup_scene.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "fs/raw_resource.h"

namespace ffd::game {

namespace {

bool LoadObbPng(const fs::ObbArchive &obb, const char *name, render::Texture *out, std::string *error) {
    std::vector<uint8_t> bytes;
    if (!obb.Read(name, &bytes)) {
        if (error) *error = std::string("main.obb: missing ") + name;
        return false;
    }
    std::string why;
    if (!render::LoadTexture(bytes.data(), bytes.size(), out, &why)) {
        if (error) *error = std::string(name) + ": " + why;
        return false;
    }
    std::printf("texture: %-16s %4dx%-4d (POT %dx%d) from main.obb\n", name, out->width, out->height, out->tex_w,
                out->tex_h);
    return true;
}

// res/raw texture through its JNI index (loadRawResourceBuffer -> ICP decode).
bool LoadRawTexture(const fs::DataRoot &root, int jni_index, render::Texture *out, std::string *error) {
    fs::RawResource r;
    std::vector<uint8_t> bytes;
    if (!fs::RawResourceFromJniIndex(jni_index, &r) || !fs::LoadRawResource(root, r, &bytes)) {
        if (error) *error = "res/raw: cannot load index " + std::to_string(jni_index);
        return false;
    }
    const char *name = fs::RawResourceFileName(r);
    std::string why;
    if (!render::LoadTexture(bytes.data(), bytes.size(), out, &why)) {
        if (error) *error = std::string(name) + ": " + why;
        return false;
    }
    std::printf("texture: %-16s %4dx%-4d (POT %dx%d) from res/raw[%d] (ICP)\n", name, out->width, out->height,
                out->tex_w, out->tex_h, jni_index);
    return true;
}

// Mascot sheets are a grid of 50x50 cells; row 0 is the front-facing idle loop.
constexpr int kMascotCell = 50;
constexpr int kMascotIdleFrames = 3;
constexpr double kMascotFps = 6.0;

render::Rect MascotCell(int column, int row) {
    return render::Rect{column * kMascotCell, row * kMascotCell, kMascotCell, kMascotCell};
}

int FitScale(int avail_w, int avail_h, int w, int h) {
    if (w <= 0 || h <= 0) return 1;
    return std::max(1, std::min(avail_w / w, avail_h / h));
}

}  // namespace

bool BringupScene::Init(const fs::ObbArchive &obb, const fs::DataRoot &root, const std::string &imode_dir,
                        std::string *error) {
    if (!LoadObbPng(obb, "TitleLogo.png", &title_logo_, error)) return false;
    if (!LoadRawTexture(root, static_cast<int>(fs::RawResource::RChocobo), &chocobo_, error)) return false;
    if (!LoadRawTexture(root, static_cast<int>(fs::RawResource::Moogle), &moogle_, error)) return false;
    if (!LoadObbPng(obb, "SQUAREENIX.png", &se_logo_, error)) return false;
    if (!LoadObbPng(obb, "MATRIX.png", &matrix_logo_, error)) return false;

    // i-mode pixel art (tools/extract_imode.py output): optional.
    const std::string icons = imode_dir + "chapter1_v1.0.0/icon_all.png";
    std::vector<uint8_t> bytes;
    std::string why;
    if (!imode_dir.empty() && fs::ReadWholeFile(icons, &bytes) &&
        render::LoadTexture(bytes.data(), bytes.size(), &imode_icons_, &why)) {
        std::printf("texture: %-16s %4dx%-4d (POT %dx%d) from %s\n", "icon_all.png", imode_icons_.width,
                    imode_icons_.height, imode_icons_.tex_w, imode_icons_.tex_h, icons.c_str());
    } else {
        std::printf("texture: i-mode icon_all.png not found (run tools/extract_imode.py)%s%s\n",
                    why.empty() ? "" : ": ", why.c_str());
    }
    return true;
}

void BringupScene::Shutdown() {
    render::DestroyTexture(&title_logo_);
    render::DestroyTexture(&se_logo_);
    render::DestroyTexture(&matrix_logo_);
    render::DestroyTexture(&imode_icons_);
    render::DestroyTexture(&chocobo_);
    render::DestroyTexture(&moogle_);
}

void BringupScene::OnEvent(const platform::Event &ev) {
    using platform::EventType;
    switch (ev.type) {
        case EventType::KeyDown:
        case EventType::KeyUp:
            if (ev.key < platform::Key::Count) {
                const bool down = ev.type == EventType::KeyDown;
                held_[static_cast<int>(ev.key)] = down;
                if (ev.key == platform::Key::Confirm && down) confirm_flash_ = !confirm_flash_;
            }
            break;
        case EventType::TouchDown:
        case EventType::TouchMove:
            cursor_x_ = static_cast<float>(ev.x);
            cursor_y_ = static_cast<float>(ev.y);
            cursor_placed_ = true;
            break;
        default:
            break;
    }
}

void BringupScene::Update(double dt) {
    time_ += dt;
    // 240 px/s, delta-time based (not frame-locked like the original's 30 FPS).
    const float step = static_cast<float>(240.0 * dt);
    using platform::Key;
    if (held_[static_cast<int>(Key::Left)]) cursor_x_ -= step;
    if (held_[static_cast<int>(Key::Right)]) cursor_x_ += step;
    if (held_[static_cast<int>(Key::Up)]) cursor_y_ -= step;
    if (held_[static_cast<int>(Key::Down)]) cursor_y_ += step;
    if (last_w_ > 0) {
        cursor_x_ = std::clamp(cursor_x_, 0.f, static_cast<float>(last_w_ - 1));
        cursor_y_ = std::clamp(cursor_y_, 0.f, static_cast<float>(last_h_ - 1));
    }
}

void BringupScene::Render(int width, int height) {
    if (!cursor_placed_) {
        cursor_x_ = width * 0.5f;
        cursor_y_ = height * 0.62f;
        cursor_placed_ = true;
    }
    last_w_ = width;
    last_h_ = height;

    const render::GradientTag tag("bringup");  // (the pipeline test scene, not the game)
    render::Begin2D(width, height);
    render::Clear({0.f, 0.f, 0.f, 1.f});
    render::FillGradient(0.f, 0.f, static_cast<float>(width), static_cast<float>(height), {0.05f, 0.07f, 0.20f, 1.f},
                         {0.00f, 0.00f, 0.02f, 1.f});

    // Title logo: largest integer scale that fits the top 55%.
    const int ts = FitScale(width * 9 / 10, height * 55 / 100, title_logo_.width, title_logo_.height);
    const float tx = std::floor((width - title_logo_.width * ts) * 0.5f);
    const float ty = std::floor(height * 0.04f);
    render::DrawSprite(title_logo_, tx, ty, static_cast<float>(ts));

    // Publisher / developer splash screens (full-screen 640x384 images in the
    // original) as thumbnails in the bottom corners. Not pixel art, so a
    // fractional scale is fine here.
    const float thumb = std::min(width * 0.30f / static_cast<float>(se_logo_.width),
                                 height * 0.30f / static_cast<float>(se_logo_.height));
    const float th = se_logo_.height * thumb;
    render::DrawSprite(se_logo_, 16.f, std::floor(height - th - 16.f), thumb);
    render::DrawSprite(matrix_logo_, std::floor(width - matrix_logo_.width * thumb - 16.f),
                       std::floor(height - th - 16.f), thumb);

    // i-mode sprite sheet, integer-scaled nearest-neighbour, bottom centre.
    if (imode_icons_.id) {
        const int is = FitScale(width * 35 / 100, height * 30 / 100, imode_icons_.width, imode_icons_.height);
        render::DrawSprite(imode_icons_, std::floor((width - imode_icons_.width * is) * 0.5f),
                           std::floor(height - imode_icons_.height * is - 16.f), static_cast<float>(is));
    }

    // ICP mascots (res/raw), integer-scaled, idle loop at a fixed 6 fps of
    // game time so the animation rate is independent of the render rate.
    const int ms = std::max(1, std::min(height / 4 / kMascotCell, 4));
    const int frame = static_cast<int>(time_ * kMascotFps) % kMascotIdleFrames;
    const float my = std::floor(height * 0.5f - kMascotCell * ms * 0.5f);
    render::DrawSpriteRegion(moogle_, MascotCell(frame, 0), std::floor(width * 0.08f), my, static_cast<float>(ms));
    render::DrawSpriteRegion(chocobo_, MascotCell(frame, 0), std::floor(width * 0.92f - kMascotCell * ms), my,
                             static_cast<float>(ms));

    // Input cursor: pulsing square, colour toggled by Confirm.
    const float pulse = 0.6f + 0.4f * static_cast<float>(std::sin(time_ * 6.0));
    const render::Color top = confirm_flash_ ? render::Color{1.f, 0.85f, 0.2f, 1.f} : render::Color{0.3f, 1.f, 0.5f, 1.f};
    const render::Color bot{top.r * pulse, top.g * pulse, top.b * pulse, 1.f};
    render::FillGradient(cursor_x_ - 8.f, cursor_y_ - 8.f, 16.f, 16.f, top, bot);
}

}  // namespace ffd::game
