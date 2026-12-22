// bringup_scene.h -- placeholder scene for the boot milestone. It proves the
// whole pipeline end to end before the decompiled engine (App / MainScene /
// GameClass) replaces it:
//   main.obb directory lookup -> XOR decode -> PNG decode -> POT texture
//   -> GL_NEAREST fixed-function sprite draw, plus the i-mode pixel-art set
//   from assets/imode/ and an input-driven cursor (keyboard, gamepad, touch,
//   or --replay).
//
// This software may be modified and distributed under the terms of the MIT license.

#pragma once

#include <string>

#include "fs/obb_archive.h"
#include "fs/raw_resource.h"
#include "platform/platform.h"
#include "render/gles1_renderer.h"

namespace ffd::game {

class BringupScene {
public:
    // Loads textures: logos from main.obb, the ICP mascots from res/raw (JNI
    // indices 1 and 2, as GameClass::ResourceDownloadExec does), and optional
    // i-mode art (missing i-mode PNGs are logged, not fatal).
    bool Init(const fs::ObbArchive &obb, const fs::DataRoot &root, const std::string &imode_dir,
              std::string *error);
    void Shutdown();

    void OnEvent(const platform::Event &ev);
    void Update(double dt);
    void Render(int width, int height);

    float cursor_x() const { return cursor_x_; }
    float cursor_y() const { return cursor_y_; }

private:
    render::Texture title_logo_;
    render::Texture se_logo_;
    render::Texture matrix_logo_;
    render::Texture imode_icons_;
    render::Texture chocobo_;  // res/raw index 1, ICP
    render::Texture moogle_;   // res/raw index 2, ICP
    bool held_[static_cast<int>(platform::Key::Count)] = {};
    bool confirm_flash_ = false;
    float cursor_x_ = 0.f, cursor_y_ = 0.f;  // in drawable pixels
    bool cursor_placed_ = false;
    double time_ = 0.0;
    int last_w_ = 0, last_h_ = 0;
};

}  // namespace ffd::game
