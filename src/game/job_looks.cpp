// job_looks.cpp -- see job_looks.h.
//
// This software may be modified and distributed under the terms of the MIT license.
#include "game/job_looks.h"

#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <utility>

#include "game/game_core.h"
#include "game/game_run.h"

namespace ffd::game::looks {

namespace {
// The picture the VERIFIED ReadPlayerJobModel loads (its CalcPlayerJobModelPattern inlined): image and palette of its LoadCharaImage.
// PARITY: GLUE-ADAPTER
Pic Read(const uint8_t *m, const uint8_t *jobs, bool job) {
    struct Picture final : gmain::LookHost {
        Pic p;
        void ResetPalette(int32_t) override {}  // (the pages' pictures are their own textures, by image and palette)
        void DisposeImage(int32_t) override {}
        bool LoadCharaImage(int32_t, int32_t i, int32_t pal, bool) override { return p = {i, pal}, true; }
        bool SetAnime(int32_t) override { return true; }
        void SetSize() override {}
        void SetImage(int32_t) override {}
    } h;
    gmain::ReadPlayerJobModel(h, m, jobs, 0, -1, false, job, 0, false);
    return h.p;
}
}  // namespace

// PARITY: ENHANCEMENT T66: the verified ReadPlayerJobModel's picture for battle (job on)
Pic JobLook(const uint8_t *m, const uint8_t *jobs) { return Read(m, jobs, true); }

// PARITY: ENHANCEMENT T66: the verified ReadPlayerJobModel's picture without the job (the pages' walking look)
Pic WalkLook(const uint8_t *m, const uint8_t *jobs) { return Read(m, jobs, false); }

// PARITY: ENHANCEMENT T66 / T73 (config.ini menu_job_looks; FFD_T66_CANARY=walk: the job setting draws the walking look)
Pic PageLook(const GameAssets &a, const uint8_t *m, const uint8_t *jobs, bool change) {
    static const bool canary = [] {
        const char *c = std::getenv("FFD_T66_CANARY");
        return c && std::string(c) == "walk";
    }();
    const bool job = a.settings.menu_looks_original ? change : a.settings.menu_job_looks;
    return job && !canary ? JobLook(m, jobs) : WalkLook(m, jobs);
}

// PARITY: ENHANCEMENT T73 (FFD_T73_CANARY=reset: the choice is not kept -- back to on at every opening, as M175's first T66)
void Change(GameAssets &a) {
    GameSettings &st = a.settings;
    if (st.menu_looks_original) return;
    st.menu_job_looks = !st.menu_job_looks;
    SaveSettings(st);
    std::printf("menu: job looks %s (Change)\n", st.menu_job_looks ? "on" : "off");
}

namespace {
// PARITY: ENHANCEMENT test log
std::FILE *LogFile() {
    static std::FILE *const f = std::getenv("FFD_LOOK_LOG") ? std::fopen(std::getenv("FFD_LOOK_LOG"), "w") : nullptr;
    return f;
}
}  // namespace

// PARITY: ENHANCEMENT test log
bool LogOn() { return LogFile() != nullptr; }

// PARITY: ENHANCEMENT test log
void Log(const char *page, int32_t member, Pic p, const std::string &file) {
    std::FILE *const f = LogFile();
    if (!f) return;
    static std::map<std::pair<std::string, int32_t>, std::string> last;
    size_t slash = file.find_last_of("/\\");
    if (slash != std::string::npos && slash >= 8 && file.compare(slash - 8, 8, "/alljobs") == 0) slash -= 8;  // (T150: "alljobs/<sheet>_<set>.png")
    char line[256];
    std::snprintf(line, sizeof line, "look %s %d %d %d %s\n", page, member, p.image, p.palette,
                  file.empty() ? "-" : file.substr(slash == std::string::npos ? 0 : slash + 1).c_str());
    std::string &l = last[{page, member}];
    if (l == line) return;
    l = line;
    std::fputs(line, f);
    std::fflush(f);
}

}  // namespace ffd::game::looks
