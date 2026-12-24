// main.cpp -- FF Dimensions native entry point.
//
// Boots the platform layer and a GLES 1.x fixed-function context, mounts
// main.obb + res/raw/, and runs the bring-up scene until the decompiled engine
// (JNI init / render / touch entry points, FUNCTION_MAP.md section 2) replaces it.
//
// Automated test loop flags (CLAUDE.md):
//   --auto-quit <frames>   exit with status 0 after rendering N frames
//   --replay <script.txt>  feed scripted input (see src/test/replay.h)
//   --screenshot <png>     write the last rendered frame before exiting
// Others:
//   --data <dir>           data root (main.obb + res/raw/); default: search
//   --verify-audio         decode every BGM through its loop point and exit
//   --audio-selftest       the sound backend against the verified commands (null device; B3's follow-up) and exit
//   --mfi-check <wav>      T145: read i-mode's encounter sound (snd.dat 2:8), print every event, render it to <wav> and exit
//                          (looping tunes must never end)
//   --verify-obb           decode and validate every main.obb entry at boot,
//                          including a full ICP/INP texture decode
//   --dump-raw <dir>       write the decoded res/raw textures as PNGs and exit
//   --dump-texture <names> <dir>
//                          decode comma-separated main.obb textures (ICP, INP,
//                          PNG) to <dir>/<name>.png and exit
//   --log <file>           write stdout + stderr to <file> (interactive runs on
//                          Windows default to ffd.log next to ffd.exe, so a
//                          double-clicked game still leaves a log)
//   --dump-chip-atlases <dir>
//                          write every mc*.dat sheet's hybrid i-mode atlas
//                          (what the field draws) as <dir>/<name>.png plus
//                          <name>.txt ('A' chip from main.obb, 'I' i-mode)
//   --dump-art-sources <file>
//   --field-probe <out>
//   --art-probe <in> <out>
//   --strip-probe <w>x<h>[:<n>] a dying monster's strips against the whole picture (game/effect_player.h)
//   --effect-play <plan> <log>  battle effects one by one (game/effect_player.h)
//                          write where the live loader takes every main.obb
//                          picture from (tools/imode_art/art_table.py)
//   --audit-events <file> classify every map's event script lines (Handled /
//                          Stub / Missing opcodes, unmodelled references); exit 2
//                          when chapter 0 uses anything missing
//   --dump-maps <file>     write every map's chip layers as text (one map per
//                          line, see DumpMaps) for tools/build_imode_chips.py
//   --scene game|field|bringup
//                          game: the decompiled boot -> title -> field flow
//                          (default); field: start on the field map directly;
//                          bringup: the pipeline test scene (ICP mascots,
//                          i-mode sheet, input cursor)
//   --size <W>x<H>         windowed at this size (any aspect ratio fills the
//                          window with no bars)
//   --windowed             start in a 1280x720 window
//   --fullscreen           start in borderless desktop fullscreen (the default
//                          for interactive runs; --auto-quit / --replay runs
//                          default to a 1280x720 window so screenshots are
//                          reproducible). Esc toggles fullscreen <-> window.
//   --chapter <n>          with --scene field: the chapter (mpkh<n>.dat, msg<n>.dat;
//                          default 0, the Prologue) whose --map opens
//   --map <id>             with --scene field: the map to open
//                          (default 1, the Prologue world map; New Game from
//                          the title opens map 0, the opening event)
//   --start-event <id>     with --scene field: run that event once the map
//                          has loaded (automated tests of single events)
//   --battle <id>          with --scene field: start battle formation <id>
//   --no-encounters        random battles off (walking tests)
//   --gil <n>              with --scene field: start with n gil (shop tests)
//   --var <t>:<i>=<v>      with --scene field: set event variable t:i to v (as --flag; Milestone 162: the airship, 3:90..95)
//   --flag <t>:<i>=<v>     with --scene field: set event flag t:i to v before the map's events run (repeatable;
//                          story-state tests, e.g. the map 600 stairs replay)
//   --item <id>[:<n>]      with --scene field: start with n of item id (repeatable)
//   --magic <id>,...       with --scene field: party-wide learned spells
//   --jobs <id>,...        with --scene field: jobs the party has (JOB_CONTROL)
//   --hp <member>:<hp>     with --scene field: a member's current HP (item / spell tests)
//   --name <member>:<name> with --scene field: a name the player typed (tests)
//   --row <member>:<row>   with --scene field: a member's row (MEMBER_STATUS +0x134; what a join script's
//                          MEMBER_ENTRY row gives, e.g. 6:1 for Diana, when --party skips the script)
//   --pos <x>,<y>          with --scene field: start cell on --map (entrance / event tests)
//   --oblique <deg>        with --scene field: 3D view tilt once the map enters 3D (airship view tests)
//                          (form.bin, chapter 0) once the map has loaded
//   --pixel-perfect        whole-number view scale (crisp pixels; the view
//                          grows instead of letterboxing)
//   --android-art          use the Android main.obb art for map chips and
//                          field characters (default: the i-mode pixel art
//                          from assets/imode/ whenever that folder exists)
//   --imode-art            accepted for compatibility (i-mode art is the default)
//   --mute                 null audio device (decoders still run; for CI).
//                          --auto-quit / --replay runs are muted by default
//   --audio                real audio output even in --auto-quit / --replay runs
//   --no-vsync             no vsync (uncapped unless --fps is given)
//   --vsync                keep vsync in --replay / --auto-quit runs (normally off)
//   --audio-buffer N       audio callback size in frames (power of two, default 2048)
//   --fps <N>              cap the render rate at N Hz with a high-precision
//                          limiter (performance counter + spin), e.g. with
//                          --no-vsync on variable-refresh displays
//   --pacing-test          ignore the fixed automated-run time step and use the
//                          real clock, to measure frame pacing (see the
//                          "pacing:" line printed at exit)
//   --render-hz <N>        rendered frames per second of a deterministic (replay)
//                          run (default 60; replay frame numbers count frames)
//   --interp-check         B6: check every interpolated position per rendered
//                          frame ("interp:" lines at exit)
//   --frame-log <path>     B7: one CSV line per rendered frame (present time,
//                          measured / presented interval, ticks run, tick,
//                          interpolation fraction)
//   --render-jitter <ms>   B7: deterministic runs measure each --render-hz frame
//                          with +/- ms of swap-return jitter, smoothed by the
//                          vsync cadence like a real vsync run
//   --run-seconds <N>      B7: quit after N seconds of real time
//   --pacing-sim           B7: the presentation-clock simulation (60 s each at
//                          vsync 60 / 144 / 240, forced vsync 240, uncapped up to 20,000 fps);
//                          exits 0 when every check passes
//
// Exit codes: 0 ok, 1 platform/GL init, 2 bad arguments, 3 data/asset error,
//             4 GL errors during the run, 5 screenshot failed.
//
// This software may be modified and distributed under the terms of the MIT license.

#include <algorithm>
#include <cmath>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "fs/obb_archive.h"
#include "fs/raw_resource.h"
#include "game/log_mode.h"
#include "game/event_sweep.h"
#include "game/pad_list.h"
#include "game/bringup_scene.h"
#include "audio/mfi.h"
#include "audio/sound_system.h"
#include "fs/event_data.h"
#include "fs/map_data.h"
#include "game/asset_override.h"
#include "game/field_event.h"
#include "game/hand_cursor.h"
#include "game/effect_player.h"
#include "game/imode_battle.h"
#include "game/imode_field.h"
#include "game/interp_probe.h"
#include "game/game_core.h"
#include "game/lang.h"
#include "game/frame_prof.h"
#include "game/game_rand.h"
#include "platform/audio.h"
#include "platform/platform.h"
#include "render/gles1_renderer.h"
#include "render/icp_image.h"
#include "test/replay.h"
#include "game/frame_cap.h"

#if defined(_WIN32) || defined(__ANDROID__)
#include <SDL_main.h>  // SDL2main supplies WinMain and forwards to main(); Android: SDL's activity calls main() (as SDL_main)
#endif

namespace {

enum ExitCode : int {
    kExitOk = 0,
    kExitInit = 1,
    kExitArgs = 2,
    kExitData = 3,
    kExitGlErrors = 4,
    kExitScreenshot = 5,
};

struct Options {
    long auto_quit = -1;  // frames; -1 = run until closed
    std::string replay_path;
    std::string screenshot_path;
    std::string data_dir;
    std::string dump_raw_dir;
    std::string dump_tex_names;
    std::string dump_tex_dir;
    std::string dump_maps_path;
    std::string audit_events_path;
    std::string dump_events_path;
    std::string dump_messages_path;
    std::string dump_atlas_dir;
    std::string dump_art_path;
    std::string probe_in, probe_out;  // --art-probe
    std::string probe_field;          // --field-probe
    std::string play_in, play_out;    // --effect-play
    std::string strip_size;           // --strip-probe
    std::string log_path;  // --log; interactive Windows runs default to <exe dir>/ffd.log
    bool verify_obb = false;
    bool verify_audio = false;
    bool audio_selftest = false;
    std::string mfi_check;  // (T145: --mfi-check <wav>)
    bool bringup = false;
    bool start_field = false;
    bool vsync = true;
    bool force_vsync = false;  // --vsync: keep vsync in automated runs too
    bool mute = false;
    bool force_audio = false;
    bool imode_art = true;        // default on when assets/imode/ exists
    bool pixel_perfect = false;
    int fullscreen = -1;          // -1 auto, 0 windowed, 1 fullscreen
    bool pacing_test = false;
    bool interp_check = false;
    std::string frame_log;       // --frame-log (B7)
    double render_jitter = 0.0;  // --render-jitter (B7), seconds
    bool pacing_sim = false;     // --pacing-sim (B7)
    double run_seconds = 0.0;    // --run-seconds (B7): quit after this much real time  // --interp-check: the B6 render-interpolation check (game/interp_probe.h)
    double render_hz = 60.0;    // --render-hz: rendered frames per second of deterministic (replay) runs
    double fps_cap = 0.0;
    int audio_buffer = 0;  // --audio-buffer frames (0 = platform default)
    int width = 1280;
    int height = 720;
    bool size_given = false;  // --size (T10: wins over config.ini's window size for this run)
    int field_map = 1;
    int field_chapter = 0;
    int field_event = -1;
    int field_battle = -1;
    int field_oblique = -1;
    int field_x = -1, field_y = -1;
    bool no_encounters = false;
    int start_gil = 0;
    std::vector<std::array<int, 3>> start_flags;
    std::vector<std::array<int, 3>> start_vars;
    std::vector<std::pair<int, int>> start_items;
    std::vector<int> start_magic;
    std::vector<int> start_jobs;
    std::vector<std::pair<int, int>> start_hp;
    std::vector<std::array<int, 3>> start_word;
    std::vector<std::pair<int, int>> start_row;
    std::vector<std::pair<int, std::string>> start_name;
    std::vector<std::array<int, 4>> start_job;  // MEMBER, JOB, LEVEL (the cap +0xd8), the current level +0xc4 (-1: kept)
    std::vector<std::array<int, 3>> start_ability;
    std::vector<int> start_party;
    std::vector<std::vector<int>> start_groups;
};

void Usage(const char *argv0) {
    std::fprintf(stderr,
                 "usage: %s [--auto-quit N] [--replay script.txt] [--screenshot out.png]\n"
                 "          [--data DIR] [--verify-obb] [--dump-raw DIR] [--dump-texture N1,N2 DIR]\n"
                 "          [--dump-maps FILE] [--dump-events FILE] [--dump-messages FILE]\n"
                 "          [--scene game|field|bringup] [--size WxH] [--pixel-perfect]\n"
                 "          [--windowed | --fullscreen] [--android-art] [--mute] [--audio]\n"
                 "          [--no-vsync] [--vsync] [--fps N] [--pacing-test] [--render-hz N] [--interp-check]\n"
                 "          [--audio-buffer FRAMES]\n"
                 "          [--chapter N] [--map ID] [--start-event ID] [--battle FORMATION] [--no-encounters]\n",
                 argv0);
}

bool ParseLong(const char *s, long min, long *out) {
    char *end = nullptr;
    const long v = std::strtol(s, &end, 10);
    if (!end || *end != '\0' || end == s || v < min) return false;
    *out = v;
    return true;
}

bool ParseArgs(int argc, char **argv, Options *o) {
    for (int i = 1; i < argc; ++i) {
        const char *a = argv[i];
        auto next = [&](const char **v) {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "%s needs a value\n", a);
                return false;
            }
            *v = argv[++i];
            return true;
        };
        const char *v = nullptr;
        if (!std::strcmp(a, "--auto-quit")) {
            if (!next(&v) || !ParseLong(v, 1, &o->auto_quit)) {
                std::fprintf(stderr, "--auto-quit expects a frame count >= 1\n");
                return false;
            }
        } else if (!std::strcmp(a, "--replay")) {
            if (!next(&v)) return false;
            o->replay_path = v;
        } else if (!std::strcmp(a, "--screenshot")) {
            if (!next(&v)) return false;
            o->screenshot_path = v;
        } else if (!std::strcmp(a, "--data")) {
            if (!next(&v)) return false;
            o->data_dir = v;
        } else if (!std::strcmp(a, "--dump-raw")) {
            if (!next(&v)) return false;
            o->dump_raw_dir = v;
        } else if (!std::strcmp(a, "--dump-texture")) {
            if (!next(&v)) return false;
            o->dump_tex_names = v;
            if (!next(&v)) return false;
            o->dump_tex_dir = v;
        } else if (!std::strcmp(a, "--log")) {
            if (!next(&v)) return false;
            o->log_path = v;
        } else if (!std::strcmp(a, "--dump-chip-atlases")) {
            if (!next(&v)) return false;
            o->dump_atlas_dir = v;
        } else if (!std::strcmp(a, "--dump-art-sources")) {
            if (!next(&v)) return false;
            o->dump_art_path = v;
        } else if (!std::strcmp(a, "--art-probe")) {
            if (!next(&v)) return false;
            o->probe_in = v;
            if (!next(&v)) return false;
            o->probe_out = v;
        } else if (!std::strcmp(a, "--field-probe")) {
            if (!next(&v)) return false;
            o->probe_field = v;
        } else if (!std::strcmp(a, "--pad-probe")) {  // (tests: game/pad_list.h)
            std::exit(ffd::game::padlist::Probe());
        } else if (!std::strcmp(a, "--strip-probe")) {
            if (!next(&v)) return false;
            o->strip_size = v;
        } else if (!std::strcmp(a, "--effect-play")) {
            if (!next(&v)) return false;
            o->play_in = v;
            if (!next(&v)) return false;
            o->play_out = v;
        } else if (!std::strcmp(a, "--dump-messages")) {
            if (!next(&v)) return false;
            o->dump_messages_path = v;
        } else if (!std::strcmp(a, "--dump-events")) {
            if (!next(&v)) return false;
            o->dump_events_path = v;
        } else if (!std::strcmp(a, "--audit-events")) {
            if (!next(&v)) return false;
            o->audit_events_path = v;
        } else if (!std::strcmp(a, "--dump-maps")) {
            if (!next(&v)) return false;
            o->dump_maps_path = v;
        } else if (!std::strcmp(a, "--scene")) {
            if (!next(&v) || (std::strcmp(v, "game") && std::strcmp(v, "bringup") && std::strcmp(v, "field"))) {
                std::fprintf(stderr, "--scene expects game, field or bringup\n");
                return false;
            }
            o->bringup = !std::strcmp(v, "bringup");
            o->start_field = !std::strcmp(v, "field");
        } else if (!std::strcmp(a, "--mute")) {
            o->mute = true;
        } else if (!std::strcmp(a, "--audio")) {
            o->force_audio = true;
        } else if (!std::strcmp(a, "--imode-art")) {
            o->imode_art = true;
        } else if (!std::strcmp(a, "--android-art")) {
            o->imode_art = false;
        } else if (!std::strcmp(a, "--windowed")) {
            o->fullscreen = 0;
        } else if (!std::strcmp(a, "--fullscreen")) {
            o->fullscreen = 1;
        } else if (!std::strcmp(a, "--chapter")) {
            long c = 0;
            if (!next(&v) || !ParseLong(v, 0, &c) || c > 63) {
                std::fprintf(stderr, "--chapter expects 0..63\n");
                return false;
            }
            o->field_chapter = static_cast<int>(c);
        } else if (!std::strcmp(a, "--map")) {
            long m = 0;
            if (!next(&v) || !ParseLong(v, 0, &m) || m > 65535) {
                std::fprintf(stderr, "--map expects a map id 0..65535\n");
                return false;
            }
            o->field_map = static_cast<int>(m);
        } else if (!std::strcmp(a, "--start-event")) {
            long ev = 0;
            if (!next(&v) || !ParseLong(v, 0, &ev) || ev > 32767) {
                std::fprintf(stderr, "--start-event expects an event id 0..32767\n");
                return false;
            }
            o->field_event = static_cast<int>(ev);
        } else if (!std::strcmp(a, "--battle")) {
            long id = 0;
            if (!next(&v) || !ParseLong(v, 0, &id) || id > 4095) {
                std::fprintf(stderr, "--battle expects a formation id 0..4095\n");
                return false;
            }
            o->field_battle = static_cast<int>(id);
        } else if (!std::strcmp(a, "--no-encounters")) {
            o->no_encounters = true;
        } else if (!std::strcmp(a, "--flag")) {
            if (!next(&v)) return false;
            int t = 0, i = 0, val = 0;
            if (std::sscanf(v, "%d:%d=%d", &t, &i, &val) != 3) {
                std::fprintf(stderr, "--flag expects <type>:<index>=<value>\n");
                return false;
            }
            o->start_flags.push_back({t, i, val});
        } else if (!std::strcmp(a, "--var")) {
            if (!next(&v)) return false;
            int t = 0, i = 0, val = 0;
            if (std::sscanf(v, "%d:%d=%d", &t, &i, &val) != 3) {
                std::fprintf(stderr, "--var expects <type>:<index>=<value>\n");
                return false;
            }
            o->start_vars.push_back({t, i, val});
        } else if (!std::strcmp(a, "--gil")) {
            if (!next(&v)) return false;
            o->start_gil = std::max(0, std::atoi(v));
        } else if (!std::strcmp(a, "--item")) {
            if (!next(&v)) return false;
            int id = 0, n = 1;
            if (std::sscanf(v, "%d:%d", &id, &n) < 1 || id <= 0 || id >= 1024) {
                std::fprintf(stderr, "--item expects ID[:COUNT]\n");
                return false;
            }
            o->start_items.push_back({id, n});
        } else if (!std::strcmp(a, "--hp")) {
            // --hp MEMBER:HP: a member's current HP after a --scene field start (item / spell tests).
            if (!next(&v)) return false;
            int id = -1, hp = 0;
            if (std::sscanf(v, "%d:%d", &id, &hp) != 2 || id < 0 || id >= 24) {
                std::fprintf(stderr, "--hp expects MEMBER:HP\n");
                return false;
            }
            o->start_hp.push_back({id, hp});
        } else if (!std::strcmp(a, "--member-word")) {
            // --member-word MEMBER:OFFSET:VALUE (Milestone 160, T33 (c) tests): a 32-bit word of the member's record after a --scene field
            // start, e.g. +0x38 the EXP (a level up in the next battle), +0xc0 the job's JP. An offset 2 past a multiple of 4: one s16
            // (Milestone 174, T63: the equipment slots +0x4e..+0x56, the right hand +0x4e and the left +0x50).
            if (!next(&v)) return false;
            int id = -1, off = 0, val = 0;
            if (std::sscanf(v, "%d:%i:%d", &id, &off, &val) != 3 || id < 0 || id >= 24 || off < 0 || off > 0x4c0 || (off & 1)) {
                std::fprintf(stderr, "--member-word expects MEMBER:OFFSET:VALUE (offset even, below 0x4c4; 2 mod 4: an s16)\n");
                return false;
            }
            o->start_word.push_back({id, off, val});
        } else if (!std::strcmp(a, "--job") || !std::strcmp(a, "--ability")) {
            // --job MEMBER:JOB:LEVEL the member has the job at that level; --ability MEMBER:SLOT:ID sets a slot's ability (tests).
            // (Milestone 159: --job MEMBER:JOB:LEVEL:CURRENT also sets the job level reached, +0xc4 + job: T33's Freelancer at 20 = 6 slots.)
            const bool job = a[2] == 'j';
            if (!next(&v)) return false;
            std::array<int, 4> x{0, 0, 0, -1};
            const int got = std::sscanf(v, "%d:%d:%d:%d", &x[0], &x[1], &x[2], &x[3]);
            if (got < 3 || (got == 4 && (!job || x[3] < 0 || x[3] > 99)) || x[0] < 0 || x[0] >= 24 || x[1] < 0 || x[1] > 0x13) {
                std::fprintf(stderr, "%s expects MEMBER:%s\n", a, job ? "JOB:LEVEL[:CURRENT]" : "SLOT:ID");
                return false;
            }
            if (job) o->start_job.push_back(x);
            else o->start_ability.push_back({x[0], x[1], x[2]});
        } else if (!std::strcmp(a, "--name")) {
            // --name MEMBER:NAME: a name the player typed (tests).
            if (!next(&v)) return false;
            const char *colon = std::strchr(v, ':');
            const int id = std::atoi(v);
            if (!colon || id < 0 || id >= 24) {
                std::fprintf(stderr, "--name expects MEMBER:NAME\n");
                return false;
            }
            o->start_name.emplace_back(id, colon + 1);
        } else if (!std::strcmp(a, "--row")) {
            if (!next(&v)) return false;
            int id = -1, row = 0;
            if (std::sscanf(v, "%d:%d", &id, &row) != 2 || id < 0 || id >= 24) {
                std::fprintf(stderr, "--row expects MEMBER:ROW\n");
                return false;
            }
            o->start_row.push_back({id, row});
        } else if (!std::strcmp(a, "--magic")) {
            // --magic ID,...: party-wide learned spells (MAGIC_CONTROL flag 2).
            if (!next(&v)) return false;
            for (const char *p = v; *p;) {
                const int id = std::atoi(p);
                if (id <= 0 || id > 0xff) {
                    std::fprintf(stderr, "--magic expects spell ids 1..255\n");
                    return false;
                }
                o->start_magic.push_back(id);
                while (*p && *p != ',') ++p;
                if (*p == ',') ++p;
            }
        } else if (!std::strcmp(a, "--jobs")) {
            // --jobs ID,...: jobs the party has (JOB_CONTROL flag 1, GameClass::LearnJob); -ID forgets one (GameClass::ForgetJob: the
            // prologue's state, no job at all -- T40's empty job list).
            if (!next(&v)) return false;
            for (const char *p = v; *p;) {
                const int id = std::atoi(p);
                if (id < -0x13 || id > 0x13 || (id == 0 && *p == '-')) {
                    std::fprintf(stderr, "--jobs expects job ids 0..19 (-1..-19 forget one)\n");
                    return false;
                }
                o->start_jobs.push_back(id);
                while (*p && *p != ',') ++p;
                if (*p == ',') ++p;
            }
        } else if (!std::strcmp(a, "--party")) {
            // --party M0,M1,...: party members for a --scene field start (tests); up to the party's 8 places, -1 an empty place
            // (M183: the reserve places 5..7 and gaps, as the formation leaves them -- block t93's gap run).
            if (!next(&v)) return false;
            o->start_party.clear();
            for (const char *p = v; *p;) {
                char *end = nullptr;
                const long m = std::strtol(p, &end, 10);
                if (end == p || m < -1 || m > 63 || o->start_party.size() >= 8) {
                    std::fprintf(stderr, "--party expects up to 8 member ids (-1: an empty place), e.g. 0,6\n");
                    return false;
                }
                o->start_party.push_back(static_cast<int>(m));
                p = *end == ',' ? end + 1 : end;
            }
        } else if (!std::strcmp(a, "--party-group")) {
            // --party-group G:M0,...,M7 (tests, Milestone 189, T120 (6)): party group G's (0..2) eight places (-1 an empty place), as
            // PARTY_INFO_SWAP's groups hold them; the last --party-group given is the group in use (SetUsePartyNumber + InitControlMember)
            if (!next(&v)) return false;
            char *end = nullptr;
            const long g = std::strtol(v, &end, 10);
            std::vector<int> row{static_cast<int>(g)};
            bool ok = end != v && *end == ':' && g >= 0 && g <= 2;
            for (const char *p = ok ? end + 1 : v; ok && *p;) {
                const long m = std::strtol(p, &end, 10);
                ok = end != p && m >= -1 && m <= 63 && row.size() < 9;
                row.push_back(static_cast<int>(m));
                p = *end == ',' ? end + 1 : end;
            }
            if (!ok) {
                std::fprintf(stderr, "--party-group expects G:M0,...,M7 (group 0..2, up to 8 member ids, -1 an empty place)\n");
                return false;
            }
            o->start_groups.push_back(row);
        } else if (!std::strcmp(a, "--pos")) {
            long x = 0, y = 0;
            char *end = nullptr;
            if (!next(&v) || (x = std::strtol(v, &end, 10), *end != ',') || !ParseLong(end + 1, 0, &y) || y > 4095 || x < 0 ||
                x > 4095) {
                std::fprintf(stderr, "--pos expects X,Y (cells)\n");
                return false;
            }
            o->field_x = static_cast<int>(x);
            o->field_y = static_cast<int>(y);
        } else if (!std::strcmp(a, "--oblique")) {
            long deg = 0;
            if (!next(&v) || !ParseLong(v, 0, &deg) || deg > 90) {
                std::fprintf(stderr, "--oblique expects a tilt 0..90\n");
                return false;
            }
            o->field_oblique = static_cast<int>(deg);
        } else if (!std::strcmp(a, "--pacing-test")) {
            o->pacing_test = true;
        } else if (!std::strcmp(a, "--interp-check")) {
            o->interp_check = true;
        } else if (!std::strcmp(a, "--run-seconds")) {
            long n = 0;
            if (!next(&v) || !ParseLong(v, 1, &n) || n > 3600) {
                std::fprintf(stderr, "--run-seconds expects 1..3600\n");
                return false;
            }
            o->run_seconds = static_cast<double>(n);
        } else if (!std::strcmp(a, "--pacing-sim")) {
            o->pacing_sim = true;
        } else if (!std::strcmp(a, "--frame-log")) {
            if (!next(&v)) return false;
            o->frame_log = v;
        } else if (!std::strcmp(a, "--render-jitter")) {
            long n = 0;
            if (!next(&v) || !ParseLong(v, 0, &n) || n > 4) {
                std::fprintf(stderr, "--render-jitter expects 0..4 (ms)\n");
                return false;
            }
            o->render_jitter = static_cast<double>(n) * 1e-3;
        } else if (!std::strcmp(a, "--render-hz")) {
            long n = 0;
            if (!next(&v) || !ParseLong(v, 30, &n) || n > 1000) {
                std::fprintf(stderr, "--render-hz expects 30..1000\n");
                return false;
            }
            o->render_hz = static_cast<double>(n);
        } else if (!std::strcmp(a, "--fps")) {
            long fps = 0;
            if (!next(&v) || !ParseLong(v, 10, &fps) || fps > 1000) {
                std::fprintf(stderr, "--fps expects 10..1000\n");
                return false;
            }
            o->fps_cap = static_cast<double>(fps);
        } else if (!std::strcmp(a, "--pixel-perfect")) {
            o->pixel_perfect = true;
        } else if (!std::strcmp(a, "--mfi-check") && i + 1 < argc) {
            o->mfi_check = argv[++i];
        } else if (!std::strcmp(a, "--audio-selftest")) {
            o->audio_selftest = true;
        } else if (!std::strcmp(a, "--verify-audio")) {
            o->verify_audio = true;
        } else if (!std::strcmp(a, "--verify-obb")) {
            o->verify_obb = true;
        } else if (!std::strcmp(a, "--audio-buffer")) {
            long n = 0;
            if (!next(&v) || !ParseLong(v, 256, &n) || n > 16384 || (n & (n - 1))) {
                std::fprintf(stderr, "--audio-buffer expects a power of two in 256..16384 (frames)\n");
                return false;
            }
            o->audio_buffer = static_cast<int>(n);
        } else if (!std::strcmp(a, "--vsync")) {
            o->force_vsync = true;
        } else if (!std::strcmp(a, "--no-vsync")) {
            o->vsync = false;

        } else if (!std::strcmp(a, "--size")) {
            if (!next(&v) || std::sscanf(v, "%dx%d", &o->width, &o->height) != 2 || o->width < 64 ||
                o->height < 64 || o->width > 16384 || o->height > 16384) {
                std::fprintf(stderr, "--size expects WxH (64..16384)\n");
                return false;
            }
            if (o->fullscreen < 0) o->fullscreen = 0;  // an explicit size means a window
            o->size_given = true;
        } else if (!std::strcmp(a, "--help") || !std::strcmp(a, "-h")) {
            return false;
        } else {
            std::fprintf(stderr, "unknown argument: %s\n", a);
            return false;
        }
    }
    return true;
}

// Load and validate the three res/raw resources the engine requests through
// loadRawResourceBuffer (JNI index order: fs/raw_resource.h). The ICP textures
// get a full palette decode; with dump_dir set they are also written as PNGs.
bool LoadRawResources(const ffd::fs::DataRoot &root, const std::string &dump_dir) {
    using ffd::fs::RawResource;
    bool ok = true;
    for (int i = 0; i < static_cast<int>(RawResource::Count); ++i) {
        RawResource r;
        if (!ffd::fs::RawResourceFromJniIndex(i, &r)) return false;
        std::vector<uint8_t> bytes;
        const char *name = ffd::fs::RawResourceFileName(r);
        if (!ffd::fs::LoadRawResource(root, r, &bytes) || bytes.empty()) {
            std::fprintf(stderr, "res/raw: cannot load %s\n", name);
            ok = false;
            continue;
        }
        if (ffd::render::ClassifyTexture(bytes.data(), bytes.size()) != ffd::render::TexContainer::Icp) {
            std::printf("res/raw[%d]: %-14s %6zu bytes (anmb2; format not decoded yet)\n", i, name, bytes.size());
            continue;
        }
        ffd::render::IcpImage icp;
        std::string why;
        if (!ffd::render::DecodeIcp(bytes.data(), bytes.size(), &icp, &why)) {
            std::fprintf(stderr, "res/raw: %s: %s\n", name, why.c_str());
            ok = false;
            continue;
        }
        const ffd::render::IcpHeader &h = icp.header;
        std::printf("res/raw[%d]: %-14s %6zu bytes (ICP%u %dx%d in %dx%d PALETTE8_RGBA8)\n", i, name, bytes.size(),
                    h.variant, h.width, h.height, h.tex_w, h.tex_h);
        if (!dump_dir.empty()) {
            std::vector<uint8_t> rgba;
            icp.ToRgba(true, &rgba);
            const std::string out = dump_dir + "/" + name;
            if (!ffd::render::WritePng(out, rgba.data(), h.width, h.height, &why)) {
                std::fprintf(stderr, "dump: %s\n", why.c_str());
                ok = false;
            } else {
                std::printf("dump: %s\n", out.c_str());
            }
        }
    }
    return ok;
}

// --verify-obb deep check: every texture container must fully decode.
bool CheckObbTexture(const ffd::fs::ObbEntry &, const std::string &, const std::vector<uint8_t> &data,
                     std::string *why) {
    using ffd::render::TexContainer;
    const TexContainer kind = ffd::render::ClassifyTexture(data.data(), data.size());
    if (kind != TexContainer::Icp && kind != TexContainer::Inp) return true;
    std::vector<uint8_t> rgba;
    int w = 0, h = 0;
    return ffd::render::DecodeTextureRgba(data.data(), data.size(), &rgba, &w, &h, why);
}

// --dump-texture: decode named main.obb textures to PNG.
bool DumpObbTextures(const ffd::fs::ObbArchive &obb, const std::string &names, const std::string &dir) {
    bool ok = true;
    size_t pos = 0;
    while (pos <= names.size()) {
        const size_t comma = std::min(names.find(',', pos), names.size());
        const std::string name = names.substr(pos, comma - pos);
        pos = comma + 1;
        if (name.empty()) continue;
        std::vector<uint8_t> bytes, rgba;
        int w = 0, h = 0;
        std::string why;
        if (!obb.Read(name, &bytes) ||
            !ffd::render::DecodeTextureRgba(bytes.data(), bytes.size(), &rgba, &w, &h, &why) ||
            !ffd::render::WritePng(dir + "/" + name + ".png", rgba.data(), w, h, &why)) {
            std::fprintf(stderr, "dump-texture: %s: %s\n", name.c_str(), why.empty() ? "not in main.obb" : why.c_str());
            ok = false;
            continue;
        }
        std::printf("dump-texture: %s %dx%d\n", name.c_str(), w, h);
    }
    return ok;
}

// --dump-maps: per map one line
//   map <chapter> <id> <w> <h> <img0> <pal0> <img1> <pal1> <layers> far <0|1> <anime> <palette>
//   then per layer one line: L <index> <hex u16 chips, 4 digits each, row-major>
//   (empty layers: "L <index> -").
bool DumpMaps(const ffd::fs::ObbArchive &obb, const std::string &path) {
    std::FILE *f = std::fopen(path.c_str(), "w");
    if (!f) {
        std::fprintf(stderr, "--dump-maps: cannot write %s\n", path.c_str());
        return false;
    }
    size_t maps = 0;
    for (int ch = 0; ch < 64; ++ch) {
        if (!obb.Find("mpkh" + std::to_string(ch) + ".dat")) continue;
        ffd::fs::MapPackIndex index;
        std::string err;
        if (!index.Load(obb, ch, &err)) continue;
        for (const ffd::fs::MapPackEntry &e : index.entries()) {
            std::vector<uint8_t> bytes;
            ffd::fs::MapInfo m;
            if (!index.ReadMap(obb, e.map_id, &bytes, &err) || !ffd::fs::ParseMapInfo(bytes, &m, &err)) continue;
            std::fprintf(f, "map %d %d %d %d %d %d %d %d %zu far %d %d %d\n", ch, e.map_id, m.width, m.height,
                         m.chip_image[0], m.chip_palette[0], m.chip_image[1], m.chip_palette[1], m.layers.size(),
                         m.far ? 1 : 0, m.far_anime, m.far_palette);
            for (size_t l = 0; l < m.layers.size(); ++l) {
                std::fprintf(f, "L %zu ", l);
                if (!m.layers[l].has_chips) {
                    std::fputs("-\n", f);
                    continue;
                }
                for (uint16_t c : m.layers[l].chips) std::fprintf(f, "%04x", c);
                std::fputc('\n', f);
            }
            ++maps;
        }
    }
    std::fclose(f);
    std::printf("dump-maps: %zu maps -> %s\n", maps, path.c_str());
    return true;
}

// --dump-messages: every system_message.dat table in English (table,
// message, text; tables 5..9 as name | description pairs), for reverse
// engineering message ids (battle results, abilities, magic).
bool DumpMessages(const ffd::fs::ObbArchive &obb, const std::string &path) {
    std::vector<uint8_t> data;
    ffd::fs::MessageTables tables;
    std::string err;
    if (!obb.Read("system_message.dat", &data) || !tables.Parse(data, &err)) {
        std::fprintf(stderr, "--dump-messages: system_message.dat: %s\n", err.c_str());
        return false;
    }
    std::FILE *f = std::fopen(path.c_str(), "w");
    if (!f) {
        std::fprintf(stderr, "--dump-messages: cannot write %s\n", path.c_str());
        return false;
    }
    const auto en = ffd::fs::Language::English;
    for (size_t t = 0; t < tables.table_count(); ++t) {
        const bool pairs = t >= 5 && t <= 9;
        const size_t n = pairs ? tables.message_count(t) / 2 : tables.message_count(t);
        for (size_t m = 0; m < n; ++m) {
            const int id = static_cast<int>(m);
            if (pairs)
                std::fprintf(f, "%zu %d %s | %s\n", t, id, std::string(tables.GetPair(t, id, en, 0)).c_str(),
                             std::string(tables.GetPair(t, id, en, 1)).c_str());
            else
                std::fprintf(f, "%zu %d %s\n", t, id, std::string(tables.Get(t, id, en)).c_str());
        }
    }
    std::fclose(f);
    std::printf("dump-messages: %zu tables -> %s\n", tables.table_count(), path.c_str());
    return true;
}

// --dump-events: every event script of every map (chapter, map, header,
// one line per script line: opcode name + operand bytes), for reverse
// engineering (which events ENCOUNT, SAVE, ...).
bool DumpEvents(const ffd::fs::ObbArchive &obb, const std::string &path) {
    std::FILE *f = std::fopen(path.c_str(), "w");
    if (!f) {
        std::fprintf(stderr, "--dump-events: cannot write %s\n", path.c_str());
        return false;
    }
    size_t events = 0;
    for (int ch = 0; ch < 64; ++ch) {
        if (!obb.Find("mpkh" + std::to_string(ch) + ".dat")) continue;
        ffd::fs::MapPackIndex index;
        std::string err;
        if (!index.Load(obb, ch, &err)) continue;
        for (const ffd::fs::MapPackEntry &e : index.entries()) {
            std::vector<uint8_t> bytes;
            std::vector<ffd::fs::EventData> evs;
            if (!index.ReadMap(obb, e.map_id, &bytes, &err) || !ffd::fs::ParseMapEvents(bytes, &evs, &err)) continue;
            for (const ffd::fs::EventData &ev : evs) {
                std::fprintf(f, "event %d %d %d at (%d,%d) %dx%d boot %s type %d layer %d image %d palette %d block %d anime %d\n", ch, e.map_id,
                             ev.id(), ev.x(), ev.y(), ev.w(), ev.h(), ffd::fs::BootConditionName(ev.boot()), ev.type(),
                             ev.layer(), ev.chara_image(), ev.hdr[0x2d], ev.hdr[0x28], ev.hdr[0x29]);
                // (T118, Milestone 203: the whole header after "hdr" -- tools/t118/appear.py reads the appear slots at +9 and the
                // movement pattern at +0x35 from it)
                std::fprintf(f, "  hdr ");
                for (const uint8_t b : ev.hdr) std::fprintf(f, "%02x", b);
                std::fputc('\n', f);
                for (size_t i = 0; i < ev.lines.size(); ++i) {
                    const std::vector<uint8_t> &l = ev.lines[i];
                    std::fprintf(f, "  %3zu %s:", i, ffd::game::ScriptOpName(l.empty() ? 0 : l[0]));
                    for (size_t k = 1; k < l.size(); ++k) std::fprintf(f, " %02x", l[k]);
                    std::fputc('\n', f);
                }
                ++events;
            }
        }
    }
    std::fclose(f);
    std::printf("dump-events: %zu events -> %s\n", events, path.c_str());
    return true;
}

// --audit-events: every chapter's maps and common events, each script line
// classified by EventSystem::Support (Handled / Stub / Missing), plus the
// GetReference kinds IF / VARIABLE lines read that nothing models yet.
// Writes a per-map report; returns false when any Missing opcode or
// unmodelled reference (kind / type / index, EventSystem::ReferenceModelled)
// is used anywhere in the game.
bool AuditEvents(const ffd::fs::ObbArchive &obb, const std::string &path) {
    using Support = ffd::game::EventSystem::OpSupport;
    std::FILE *f = std::fopen(path.c_str(), "w");
    if (!f) {
        std::fprintf(stderr, "--audit-events: cannot write %s\n", path.c_str());
        return false;
    }
    using ES = ffd::game::EventSystem;
    const auto s16 = [](const std::vector<uint8_t> &l, size_t i) {
        return i + 1 < l.size() ? static_cast<int>(static_cast<int16_t>((l[i] << 8) | l[i + 1])) : 0;
    };
    const auto s32 = [](const std::vector<uint8_t> &l, size_t i) {
        return i + 3 < l.size() ? static_cast<int>(static_cast<uint32_t>(l[i] << 24 | l[i + 1] << 16 | l[i + 2] << 8 | l[i + 3]))
                                : 0;
    };
    size_t maps = 0, events = 0, lines = 0;
    std::map<int, size_t> missing_total, stub_total, ref_total;
    bool prologue_ok = true, all_ok = true;
    for (int ch = 0; ch < 64; ++ch) {
        if (!obb.Find("mpkh" + std::to_string(ch) + ".dat")) continue;
        ffd::fs::MapPackIndex index;
        std::string err;
        if (!index.Load(obb, ch, &err)) continue;
        for (const ffd::fs::MapPackEntry &e : index.entries()) {
            std::vector<uint8_t> bytes;
            std::vector<ffd::fs::EventData> evs;
            if (!index.ReadMap(obb, e.map_id, &bytes, &err) || !ffd::fs::ParseMapEvents(bytes, &evs, &err)) {
                std::fprintf(f, "map %d %d: PARSE ERROR %s\n", ch, e.map_id, err.c_str());
                if (ch == 0) prologue_ok = false;
                continue;
            }
            ++maps;
            std::map<int, size_t> missing, stub, refs;
            for (const ffd::fs::EventData &ev : evs) {
                ++events;
                for (const std::vector<uint8_t> &l : ev.lines) {
                    if (l.empty()) continue;
                    ++lines;
                    const int op = l[0];
                    const Support sup = ffd::game::EventSystem::Support(op);
                    if (sup == Support::Missing) ++missing[op];
                    if (sup == Support::Stub) ++stub[op];
                    // IF (0x3d, ScriptIf @ 0x3ccd10): [1] variable bits, left
                    // kind [3], type s16 @6 (bit 1), index s32 @8 (bit 2);
                    // right kind [0xd], type @0x10 (bit 4), index @0x12 (bit
                    // 5). VARIABLE (0x03): kind [1], [2] bits, type @0xb (bit
                    // 4), index s32 @0xd (bit 5). The key is kind * 1000 + type.
                    const auto check = [&](int kind, int type, int index, bool tv, bool iv) {
                        if (!ES::ReferenceModelled(kind, type, index, tv, iv)) ++refs[kind * 1000 + (tv ? 999 : std::clamp(type, 0, 998))];
                    };
                    if (op == ffd::game::kOpIf && l.size() > 0x15) {
                        const int vf = l[1];
                        check(l[3], s16(l, 6), s32(l, 8), (vf >> 1) & 1, (vf >> 2) & 1);
                        check(l[0xd], s16(l, 0x10), s32(l, 0x12), (vf >> 4) & 1, (vf >> 5) & 1);
                    } else if (op == ffd::game::kOpVariable && l.size() > 0x10) {
                        const int vf = l[2];
                        check(l[1], s16(l, 0xb), s32(l, 0xd), (vf >> 4) & 1, (vf >> 5) & 1);
                    }
                }
            }
            if (missing.empty() && stub.empty() && refs.empty()) continue;
            std::fprintf(f, "map %d %d (%zu events):", ch, e.map_id, evs.size());
            for (const auto &kv : missing) {
                std::fprintf(f, " MISSING %s x%zu", ffd::game::ScriptOpName(kv.first), kv.second);
                missing_total[kv.first] += kv.second;
            }
            for (const auto &kv : stub) {
                std::fprintf(f, " stub %s x%zu", ffd::game::ScriptOpName(kv.first), kv.second);
                stub_total[kv.first] += kv.second;
            }
            for (const auto &kv : refs) {
                std::fprintf(f, " REF %d.%d x%zu", kv.first / 1000, kv.first % 1000, kv.second);
                ref_total[kv.first] += kv.second;
            }
            std::fputc('\n', f);
            if (ch == 0 && (!missing.empty() || !refs.empty())) prologue_ok = false;
            if (!missing.empty() || !refs.empty()) all_ok = false;
        }
    }
    std::fprintf(f, "\ntotal: %zu maps, %zu events, %zu lines\n", maps, events, lines);
    std::printf("audit-events: %zu maps, %zu events, %zu lines\n", maps, events, lines);
    for (const auto &kv : missing_total) {
        std::fprintf(f, "missing opcode 0x%02x %s: %zu lines\n", kv.first, ffd::game::ScriptOpName(kv.first), kv.second);
        std::printf("audit-events: missing opcode 0x%02x %s: %zu lines\n", kv.first, ffd::game::ScriptOpName(kv.first),
                    kv.second);
    }
    for (const auto &kv : stub_total)
        std::fprintf(f, "stub opcode 0x%02x %s: %zu lines\n", kv.first, ffd::game::ScriptOpName(kv.first), kv.second);
    for (const auto &kv : ref_total) {
        std::fprintf(f, "unmodelled reference kind %d type %d: %zu lines\n", kv.first / 1000, kv.first % 1000, kv.second);
        std::printf("audit-events: unmodelled reference kind %d type %d: %zu lines\n", kv.first / 1000, kv.first % 1000,
                    kv.second);
    }
    std::fclose(f);
    std::printf("audit-events: chapter 0 (Prologue / Lux) %s\n", prologue_ok ? "complete" : "INCOMPLETE");
    size_t ref_lines = 0;
    for (const auto &kv : ref_total) ref_lines += kv.second;
    std::printf("audit-events: all chapters %s: %zu missing opcodes, %zu unmodelled reference reads -> %s\n",
                all_ok ? "complete" : "INCOMPLETE", missing_total.size(), ref_lines, path.c_str());
    return all_ok;
}

// --dump-chip-atlases: the field's hybrid chip atlases (game/asset_override.h).
bool DumpChipAtlases(const ffd::fs::ObbArchive &obb, const std::string &dir, const std::string &imode_dir,
                     const std::string &chips_dir, const std::string &assets_root) {
    ffd::game::GameAssets a;
    a.assets_root = assets_root;
    a.obb = &obb;
    a.imode_dir = imode_dir;
    a.imode_chips_dir = chips_dir;
    a.imode_art = true;
    size_t n = 0;
    for (const ffd::fs::ObbEntry &e : obb.entries()) {
        int img = 0, pal = 0;
        char tail = 0;
        if (std::sscanf(e.name.c_str(), "mc%d_%d.da%c", &img, &pal, &tail) != 3 || tail != 't') continue;
        for (int maps = 0; maps == 0 || ffd::game::ChipMapSetName(maps); ++maps) {
            std::string name = e.name;
            if (maps > 0) {  // the sheet as a map set shows it: mc27_0@3_500+3_505.dat.png
                int ch = 0, id = 0;
                if (std::sscanf(ffd::game::ChipMapSetName(maps), "%d_%d", &ch, &id) != 2 || ffd::game::ChipMapSet(e.name, ch, id) != maps) continue;
                name.insert(name.find('.'), std::string("@") + ffd::game::ChipMapSetName(maps));
            }
            ffd::game::ChipAtlas atlas;
            if (!ffd::game::BuildChipAtlas(a, e.name, &atlas, maps)) break;
            std::string why;
            if (!ffd::render::WritePng(dir + "/" + name + ".png", atlas.rgba.data(), atlas.width, atlas.height, &why)) {
                std::fprintf(stderr, "dump-chip-atlases: %s\n", why.c_str());
                return false;
            }
            std::string mask;
            for (bool android : atlas.from_android) mask += android ? 'A' : 'I';
            if (std::FILE *f = std::fopen((dir + "/" + name + ".txt").c_str(), "w")) {
                std::fprintf(f, "%s\n", mask.c_str());
                std::fclose(f);
            }
            ++n;
        }
    }
    std::printf("dump-chip-atlases: %zu atlases -> %s\n", n, dir.c_str());
    return true;
}

// --art-probe <in> <out>: the battle's i-mode pictures, call by call (game/imode_battle.h; tools/imode_art/check_battle_art.py).
bool ProbeBattleArt(const ffd::fs::ObbArchive &obb, const ffd::game::GameCore::Options &o, const std::string &in, const std::string &out) {
    ffd::game::GameAssets a;
    a.obb = &obb;
    a.imode_dir = o.imode_dir;
    a.override_dir = o.override_dir;
    a.imode_battle_dir = o.imode_battle_dir;
    a.imode_extract_dir = o.imode_extract_dir;
    a.assets_root = o.assets_root;
    a.imode_art = o.imode_art;
    return in.empty() ? ffd::game::iart::FieldProbe(a, out) : ffd::game::iart::Probe(a, in, out);
}

// --dump-art-sources: one line per main.obb picture, as the live loader (LoadTextureWithOverride) takes it: name,
// "imode" / "user" / "android", the file, its size, the draw scale; for a chip sheet the 256 chips (A / I) last.
bool DumpArtSources(const ffd::fs::ObbArchive &obb, const ffd::game::GameCore::Options &o, const std::string &path) {
    ffd::game::GameAssets a;
    a.obb = &obb;
    a.imode_dir = o.imode_dir;
    a.override_dir = o.override_dir;
    a.imode_chips_dir = o.imode_chips_dir;
    a.imode_battle_dir = o.imode_battle_dir;
    a.imode_extract_dir = o.imode_extract_dir;
    a.assets_root = o.assets_root;
    a.imode_art = o.imode_art;
    std::FILE *f = std::fopen(path.c_str(), "w");
    if (!f) return false;
    size_t n = 0, bad = 0;
    for (const ffd::fs::ObbEntry &e : obb.entries()) {
        std::vector<uint8_t> bytes;
        if (!obb.Read(e.name, &bytes) || ffd::render::ClassifyTexture(bytes.data(), bytes.size()) == ffd::render::TexContainer::Unknown)
            continue;
        ffd::game::LoadedTexture t;
        std::string why;
        if (!ffd::game::LoadTextureWithOverride(a, e.name, &t, &why)) {
            std::fprintf(stderr, "dump-art-sources: %s: %s\n", e.name.c_str(), why.c_str());
            ++bad;
            continue;
        }
        static constexpr const char *kKinds[] = {"android", "user", "imode"};
        std::fprintf(f, "%s\t%s\t%s\t%d\t%d\t%d\t", e.name.c_str(), kKinds[static_cast<size_t>(t.kind)], t.source.c_str(),
                     t.tex.width, t.tex.height, t.draw_scale);
        ffd::game::ChipAtlas atlas;
        if (t.kind == ffd::game::OverrideKind::Imode && e.name.compare(0, 2, "mc") == 0 && ffd::game::BuildChipAtlas(a, e.name, &atlas))
            for (bool android : atlas.from_android) std::fputc(android ? 'A' : 'I', f);
        std::fputc('\n', f);
        ffd::render::DestroyTexture(&t.tex);
        ++n;
    }
    std::fclose(f);
    std::printf("dump-art-sources: %zu pictures -> %s\n", n, path.c_str());
    return bad == 0;
}

// Script research aids for --verify-obb (see FUNCTION_MAP.md):
//   FFD_SCAN_OPCODE=<n>   print every script line whose opcode is n
//   FFD_SCAN_OPCODE=-<id> print every line of chapter 0 event <id>
//   FFD_SCAN_HEADERS=1    print chapter 0's common events: boot condition
//                         and appear slot 0 (flag type:index = value)
void ScanEvent(int chapter, int map_id, const ffd::fs::EventData &ev) {
    if (std::getenv("FFD_SCAN_HEADERS") && chapter == 0 && map_id == ffd::fs::kCommonEventMapId)
        std::printf("scan: common %d boot %s type %d slot0 %d: flag %d:%d = %d\n", ev.id(),
                    ffd::fs::BootConditionName(ev.boot()), ev.type(), ev.hdr[9], ev.hdr[10],
                    ffd::fs::ReadS16Be(&ev.hdr[11]), ev.hdr[13]);
    const char *scan = std::getenv("FFD_SCAN_OPCODE");
    if (!scan) return;
    const int want = std::atoi(scan);
    for (size_t li = 0; li < ev.lines.size(); ++li) {
        const auto &l = ev.lines[li];
        const bool hit = want < 0 ? chapter == 0 && ev.id() == -want : !l.empty() && l[0] == want;
        if (!hit) continue;
        std::printf("scan: ch %d map %d ev %d line %zu:", chapter, map_id, ev.id(), li);
        for (uint8_t b : l) std::printf(" %02x", b);
        std::printf("\n");
    }
}

// --verify-obb: every map of every chapter (mpkh<N>.dat) must parse with
// LoadMapInfo consuming exactly its declared length, and capk.dat must load.
bool VerifyMaps(const ffd::fs::ObbArchive &obb) {
    size_t maps = 0, failures = 0, chapters = 0, events_total = 0, lines_total = 0;
    for (int ch = 0; ch < 64; ++ch) {
        if (!obb.Find("mpkh" + std::to_string(ch) + ".dat")) continue;
        ++chapters;
        ffd::fs::MapPackIndex index;
        std::string err;
        if (!index.Load(obb, ch, &err)) {
            std::fprintf(stderr, "maps: chapter %d: %s\n", ch, err.c_str());
            ++failures;
            continue;
        }
        for (const ffd::fs::MapPackEntry &e : index.entries()) {
            std::vector<uint8_t> bytes;
            ffd::fs::MapInfo info;
            ++maps;
            std::vector<ffd::fs::EventData> events;
            if (!index.ReadMap(obb, e.map_id, &bytes, &err) || !ffd::fs::ParseMapInfo(bytes, &info, &err) ||
                !ffd::fs::ParseMapEvents(bytes, &events, &err)) {
                std::fprintf(stderr, "maps: chapter %d map %d: %s\n", ch, e.map_id, err.c_str());
                ++failures;
                continue;
            }
            events_total += events.size();
            for (const auto &ev : events) {
                lines_total += ev.lines.size();
                ScanEvent(ch, e.map_id, ev);
            }
        }
    }
    ffd::fs::ChipAttributeTable attrs;
    std::string err;
    if (!attrs.Load(obb, &err)) {
        std::fprintf(stderr, "maps: %s\n", err.c_str());
        ++failures;
    }
    std::printf("maps verify: %zu chapters, %zu maps, %zu capk blocks, %zu failures\n", chapters, maps,
                attrs.block_count(), failures);
    std::printf("events verify: %zu events, %zu script lines (every map's event block consumed exactly)\n",
                events_total, lines_total);
    return failures == 0;
}

// assets/<sub>/ next to the executable, in the working directory, or one up.
std::string FindAssetDir(const char *sub) {
    const std::string base = ffd::platform::GetBasePath();
    const std::string rel = std::string("assets/") + sub + "/";
    for (const std::string &c : {base + rel, rel, base + "../" + rel}) {
        if (ffd::platform::DirExists(c)) return c;
    }
    return {};
}

std::string FindImodeDir() { return FindAssetDir("imode"); }

// i-mode's sounds (T145): the newest build's snd.dat (tools/imode_snd/extract_snd.py), "" when absent.
std::string FindImodeSndDat() {
    const std::string d = FindImodeDir();
    const std::string p = d.empty() ? std::string() : d + "gladiators_hall_v1.7.0/snd.dat";
    return !p.empty() && ffd::platform::FileExists(p) ? p : std::string();
}

// PARITY: ENHANCEMENT test tooling (T145, Milestone 205): --mfi-check <wav>. Prints the reader's every event ("mfi: E ...", which
// tools/t145/check_mfi.py compares with its own reading of the file) and its totals, renders the sound at 44100 Hz into <wav>.
int MfiCheck(const std::string &wav) {
    namespace mfi = ffd::audio::mfi;
    const std::string path = FindImodeSndDat();
    std::vector<uint8_t> snd, mld;
    if (path.empty() || !ffd::fs::ReadWholeFile(path, &snd) || !mfi::SndDatEntry(snd, 2, 8, &mld)) {
        std::printf("mfi: no snd.dat entry 2:8 (%s)\n", path.empty() ? "no snd.dat" : path.c_str());
        return 1;
    }
    mfi::Song song;
    std::string why;
    if (!mfi::Parse(mld.data(), mld.size(), &song, &why)) {
        std::printf("mfi: the reader stopped: %s\n", why.c_str());
        return 1;
    }
    for (const mfi::Event &e : song.events)
        std::printf("mfi: E %u %d %d %s %d %d %d %d\n", e.tick, e.track, e.channel, mfi::KindName(e.kind), e.a, e.b, e.c, e.d);
    std::printf("mfi: file %zu bytes, read %zu; version %s; %d tracks, ends", mld.size(), song.bytes_read, song.version.c_str(),
                song.tracks);
    for (uint32_t t : song.track_end) std::printf(" %u", t);
    std::printf("; length %u ticks, the notes end at %u\n", song.length_ticks, song.notes_end);
    for (size_t k = 0; k < static_cast<size_t>(mfi::Kind::Count); ++k)
        if (song.count[k]) std::printf("mfi: %d x %s\n", song.count[k], mfi::KindName(static_cast<mfi::Kind>(k)));
    constexpr int kRate = 44100;
    const std::vector<int16_t> pcm = mfi::Render(song, kRate);
    int peak = 0;
    for (int16_t s : pcm) peak = std::max(peak, std::abs(static_cast<int>(s)));
    std::printf("mfi: rendered %zu frames (%.0f ms), peak %d\n", pcm.size() / 2, 1000.0 * static_cast<double>(pcm.size() / 2) / kRate,
                peak);
    std::FILE *f = std::fopen(wav.c_str(), "wb");
    if (!f) return 1;
    auto u32 = [&](uint32_t v) { const uint8_t b[4] = {uint8_t(v), uint8_t(v >> 8), uint8_t(v >> 16), uint8_t(v >> 24)}; std::fwrite(b, 1, 4, f); };
    auto u16 = [&](uint16_t v) { const uint8_t b[2] = {uint8_t(v), uint8_t(v >> 8)}; std::fwrite(b, 1, 2, f); };
    const uint32_t bytes = static_cast<uint32_t>(pcm.size() * 2);
    std::fwrite("RIFF", 1, 4, f), u32(36 + bytes), std::fwrite("WAVEfmt ", 1, 8, f), u32(16), u16(1), u16(2), u32(kRate),
        u32(kRate * 4), u16(4), u16(16), std::fwrite("data", 1, 4, f), u32(bytes);
    for (int16_t s : pcm) u16(static_cast<uint16_t>(s));
    std::fclose(f);
    return song.bytes_read == mld.size() && song.notes_end <= song.length_ticks && peak > 0 ? 0 : 1;
}

// The assets/ folder itself (holds assets/<lang>/TitleLogo.png).
std::string FindAssetRoot() {
    const std::string base = ffd::platform::GetBasePath();
    for (const std::string &c : {base + "assets/", std::string("assets/"), base + "../assets/"}) {
        if (ffd::platform::DirExists(c)) return c;
    }
    return {};
}

}  // namespace

// The vsync state as applied (platform::ApplySwapInterval), for ffd.log.
void LogVsync(bool wanted) {
    const int si = ffd::platform::GetSwapInterval();
    const double hz = ffd::platform::GetDisplayRefreshHz();
    ffd::logmode::Key("video: vsync %s (swap interval %d), display %.0f Hz%s\n",
                si == 1 ? "on" : si < 0 ? "adaptive" : "off", si, hz,
                !wanted && si != 0 ? " -- vsync off was requested, but the driver keeps it on (NVIDIA Control "
                                     "Panel 'Vertical sync' / AMD 'Wait for Vertical Refresh' override)"
                                   : "");
}

// Delta time locked to the display under vsync. A vsynced frame really lasts
// a whole number of refresh periods, but the measured time between two
// loop iterations jitters by a few hundred microseconds (scheduler, driver
// queueing), which moves the interpolated scroll unevenly: visible judder on
// a flat frame-time graph. Within 25 % of k periods the step is exactly k
// periods; the remainder is fed back slowly (5 % a frame) so game time never
// drifts from the wall clock, and anything far off (a real hitch, an
// external limiter such as RivaTuner at a non-multiple rate, vsync off) uses
// the measured time.

int main(int argc, char **argv) {
    // Line-buffered so logs survive a sanitizer abort or a crash mid-run.
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    Options opt;
    if (!ParseArgs(argc, argv, &opt)) {
        Usage(argv[0]);
        return kExitArgs;
    }
    if (opt.pacing_sim) {
        int bad = 0;
        bad += ffd::game::RunPacingSim(60.0, false, true);
        bad += ffd::game::RunPacingSim(144.0, false, true);
        bad += ffd::game::RunPacingSim(240.0, false, true);
        bad += ffd::game::RunPacingSim(240.0, false, false);
        bad += ffd::game::RunPacingSim(240.0, true, false);
        bad += ffd::game::RunPacingSim(60.0, true, false);
        // P6: no vsync at thousands of frames a second (the cadence must never take them for a forced vsync).
        for (const double hz : {60.0, 120.0, 144.0, 240.0})
            for (const double fps : {4000.0, 8000.0, 20000.0}) bad += ffd::game::RunPacingSim(hz, true, false, 60.0, fps);
        for (const double hz : {60.0, 240.0}) bad += ffd::game::RunPacingSim(hz, true, true, 60.0, 4000.0);
        // T10 (Milestone 149): the FPS Cap's rule on simulated monitors (each picture the same number of refreshes), vsync on and off.
        for (const double hz : {59.94, 60.0, 75.0, 100.0, 120.0, 144.0, 165.0, 240.0})
            for (const double cap : {60.0, 120.0, 0.0}) bad += ffd::game::framecap::RunCapSim(hz, cap, true);
        for (const double cap : {60.0, 120.0}) bad += ffd::game::framecap::RunCapSim(144.0, cap, false);
        // (Milestone 150, measured on the Windows build: vsync on but the swap returns at once -> the rule's rate by deadlines)
        for (const double hz : {60.0, 144.0, 240.0})
            for (const double cap : {60.0, 120.0, 0.0}) bad += ffd::game::framecap::RunCapSim(hz, cap, true, 60.0, false);
        // T37 (Milestone 170): a compositor's swap that returns before the refresh (always / half the time)
        for (const int early : {1, 2})
            for (const double hz : {60.0, 120.0, 144.0, 165.0, 240.0})
                for (const double cap : {30.0, 60.0, 120.0, 144.0, 0.0}) bad += ffd::game::framecap::RunCapSim(hz, cap, true, 20.0, true, early);
        // T61 (Milestone 171, measured on the user's 240 Hz PC: in a borderless window ~10 % of the swaps return at once): every cap
        // and uncapped, each picture its own refresh(es), none replaced in its refresh, the logic 30.00 ticks/s through the cadence;
        // and the cadence alone with frames that come at once (it never gives a frame time it did not take).
        for (const double hz : {60.0, 120.0, 144.0, 240.0})
            for (const double cap : {60.0, 120.0, 0.0}) bad += ffd::game::framecap::RunCapSim(hz, cap, true, 20.0, true, 3);
        for (const double hz : {60.0, 144.0, 240.0}) bad += ffd::game::RunPacingSim(hz, false, true, 60.0, 0.0, true);
        std::printf("pacing-sim: %s\n", bad ? "FAILED" : "passed");
        return bad ? kExitArgs : kExitOk;
    }

    ffd::test::ReplayScript replay;
    std::string err;
    if (!opt.replay_path.empty()) {
        if (!replay.Load(opt.replay_path, &err)) {
            std::fprintf(stderr, "%s\n", err.c_str());
            return kExitArgs;
        }
        std::printf("replay: %zu actions through frame %llu\n", replay.size(),
                    static_cast<unsigned long long>(replay.last_frame()));
    }
    // Automated runs step a fixed 1/60 s per frame so results are reproducible.
    const bool automated = opt.auto_quit > 0 || !opt.replay_path.empty();
    // GetRand seeds from the clock (game_rand.h); automated runs use a fixed
    // seed so replays and their expectations are reproducible.
    if (automated) ffd::game::SeedGameRand(std::getenv("FFD_RAND_SEED") ? static_cast<uint32_t>(std::strtoul(std::getenv("FFD_RAND_SEED"), nullptr, 0)) : 0x2545f491u);
#if defined(_WIN32)
    if (opt.log_path.empty() && !automated) opt.log_path = ffd::platform::GetBasePath() + "ffd.log";
#elif defined(__ANDROID__)
    if (const char *home = std::getenv("FFD_HOME"); home && opt.log_path.empty()) opt.log_path = std::string(home) + "/ffd.log";
#endif
    if (!opt.log_path.empty()) {
        // Truncate, then both streams append (one shared end of file).
        if (std::FILE *f = std::fopen(opt.log_path.c_str(), "w")) std::fclose(f);
        if (std::freopen(opt.log_path.c_str(), "a", stdout)) {
            std::setvbuf(stdout, nullptr, _IOLBF, 0);
            if (std::freopen(opt.log_path.c_str(), "a", stderr)) std::setvbuf(stderr, nullptr, _IONBF, 0);
        }
    }
    {  // T56 (Milestone 170): the quiet log in play (game/log_mode.h)
        ffd::game::GameSettings ini;
        if (!std::getenv("FFD_DEFAULT_SETTINGS")) ffd::game::LoadSettings(&ini);
        ffd::logmode::Setup(automated, ini.debug_log);
    }
    const bool deterministic = automated && !opt.pacing_test;
    if (opt.interp_check) ffd::game::interp::Enable();
    ffd::game::interp::SetFramesPerTick(opt.render_hz / 30.0);

    // Data first: no point opening a window without it.
    ffd::fs::DataRoot root;
    if (!ffd::fs::FindDataRoot(opt.data_dir, &root, &err)) {
        std::fprintf(stderr, "%s\n", err.c_str());
#if defined(__ANDROID__)
        ffd::platform::ShowError("Final Fantasy Dimensions", "The game's data is missing in this app.\n\nPlease build the APK again with the FFD PC Builder from "
                                                             "your own Android files and install it over this one. Your saves are kept.");
#else
        if (argc == 1)  // (started by the player, no option: say it in a window instead of just closing)
            ffd::platform::ShowError("Final Fantasy Dimensions", "The game's data is missing (assets/main.obb).\n\nPlease build the game with the "
                                                                 "FFD PC Builder from your own Android files, and keep ffd.exe in the folder it made.");
#endif
        return kExitData;
    }
    std::printf("data root: %s\n", root.root.c_str());

    ffd::fs::ObbArchive obb;
    if (!obb.Open(root.obb_path, &err)) {
        std::fprintf(stderr, "main.obb: %s\n", err.c_str());
        return kExitData;
    }
    std::printf("main.obb: %llu bytes, %zu blocks, %zu entries\n", static_cast<unsigned long long>(obb.file_size()),
                obb.block_count(), obb.entries().size());
    if (opt.verify_obb) {
        ffd::fs::ObbVerifyReport rep;
        const bool ok = obb.VerifyAll(&rep, CheckObbTexture);
        std::printf("main.obb verify: %zu entries, %llu bytes decoded, %zu failures\n", rep.entries_read,
                    static_cast<unsigned long long>(rep.bytes_read), rep.failures);
        for (const auto &[sig, n] : rep.signatures) std::printf("  %-6s %zu\n", sig.c_str(), n);
        if (!ok || !VerifyMaps(obb)) return kExitData;
    }
    if (!opt.dump_maps_path.empty()) return DumpMaps(obb, opt.dump_maps_path) ? kExitOk : kExitData;
    if (!opt.audit_events_path.empty()) return AuditEvents(obb, opt.audit_events_path) ? kExitOk : kExitData;
    if (!opt.dump_events_path.empty()) return DumpEvents(obb, opt.dump_events_path) ? kExitOk : kExitData;
    if (!opt.mfi_check.empty()) return MfiCheck(opt.mfi_check) == 0 ? kExitOk : kExitData;  // (T145)
    if (!opt.dump_messages_path.empty()) return DumpMessages(obb, opt.dump_messages_path) ? kExitOk : kExitData;
    if (!opt.dump_atlas_dir.empty()) {
        if (!ffd::platform::MakeDirs(opt.dump_atlas_dir)) return kExitArgs;
        return DumpChipAtlases(obb, opt.dump_atlas_dir, FindImodeDir(), FindAssetDir("imode_chips"), FindAssetRoot()) ? kExitOk
                                                                                                      : kExitData;
    }
    if (!opt.dump_tex_dir.empty()) {
        if (!ffd::platform::MakeDirs(opt.dump_tex_dir)) return kExitArgs;
        return DumpObbTextures(obb, opt.dump_tex_names, opt.dump_tex_dir) ? kExitOk : kExitData;
    }
    if (!opt.dump_raw_dir.empty() && !ffd::platform::MakeDirs(opt.dump_raw_dir)) {
        std::fprintf(stderr, "--dump-raw: cannot create %s\n", opt.dump_raw_dir.c_str());
        return kExitArgs;
    }
    if (!LoadRawResources(root, opt.dump_raw_dir)) return kExitData;
    if (!opt.dump_raw_dir.empty()) return kExitOk;

    ffd::platform::InitParams params;
    params.width = opt.width;
    params.height = opt.height;
    params.vsync = opt.vsync && (!automated || opt.force_vsync);
    params.fullscreen = opt.fullscreen < 0 ? !automated : opt.fullscreen == 1;
    // T10 (Milestone 149): config.ini's Display rows, read before the window opens; a command-line option wins for this run and
    // is not written. Replays / --auto-quit runs ignore them (FFD_PORT_ROWS=1: read and logged there, the window stays the test's).
    // (T10, Milestone 150: FFD_MEASURE_ROWS=1, tools/win/settings_measure.sh: an --auto-quit --pacing-test run takes config.ini's Display
    // rows as a normal start does: the window, VSync and the FPS Cap applied, so the Windows build can be measured per row)
    const bool measure_rows = std::getenv("FFD_MEASURE_ROWS") != nullptr;
    const bool port_rows = !automated || measure_rows || std::getenv("FFD_PORT_ROWS") != nullptr;
    ffd::game::GameSettings disp;
    disp.port_rows = port_rows;
    if (port_rows && !std::getenv("FFD_DEFAULT_SETTINGS")) ffd::game::LoadSettings(&disp);
    disp.Clamp();
    if (port_rows)
        ffd::logmode::Key("video: config.ini rows: screen %s, window %dx%d, fps cap %s, vsync %s\n", disp.windowed ? "windowed" : "borderless",
                    disp.window_w, disp.window_h, disp.fps_cap ? std::to_string(disp.fps_cap).c_str() : "uncapped", disp.vsync ? "on" : "off");
    // (FFD_CONFIG_CANARY=cap, tests: the FPS Cap row never applied -> block settings must fail)
    const bool cap_canary = std::getenv("FFD_CONFIG_CANARY") && std::string(std::getenv("FFD_CONFIG_CANARY")) == "cap";
    if (port_rows && (!automated || measure_rows)) {
        if (!opt.size_given) params.width = disp.window_w, params.height = disp.window_h;
        if (opt.fullscreen < 0) params.fullscreen = !disp.windowed;
        if (opt.vsync) params.vsync = disp.vsync;
    }
    // (the applied state of the rows; a command line's choice stays until its row is changed)
    struct Applied {
        bool windowed;
        int w, h, cap;
        bool vsync;
    } applied{!params.fullscreen, disp.window_w, disp.window_h, cap_canary ? 0 : disp.fps_cap, disp.vsync};  // (the canary: the row ignored)
    bool cap_from_cli = opt.fps_cap > 0.0 || (automated && !measure_rows);
    if (!ffd::platform::Init(params)) return kExitInit;
    ffd::render::LogGlInfo();
    ffd::platform::WantRate(static_cast<int>(cap_from_cli ? opt.fps_cap : applied.cap));
    {
        int dw = 0, dh = 0;
        ffd::platform::GetDrawableSize(&dw, &dh);
        ffd::logmode::Key("window: %s %dx%d (Esc toggles borderless fullscreen / %dx%d window)\n",
                    ffd::platform::IsFullscreen() ? "borderless fullscreen" : "windowed", dw, dh, params.width,
                    params.height);
        LogVsync(params.vsync);
    }
    ffd::render::InitState();
    // (Android may take the GL context away while the game is in the background. FFD_GL_LOSE=<frame>, tests: it goes there)
    const char *const lose_at = std::getenv("FFD_GL_LOSE");
    if (ffd::platform::PhoneRows() || lose_at) ffd::render::KeepCopies();
    bool applied_wide = port_rows && disp.wide_169;
    ffd::platform::SetWide169(applied_wide);
    bool held = false;
    {
        int dw = 0, dh = 0;
        ffd::platform::GetDrawableSize(&dw, &dh);
        const double t0 = ffd::platform::NowSeconds();
        ffd::render::WarmUp(dw, dh);
        std::printf("video: GL state warm-up %.1f ms\n", (ffd::platform::NowSeconds() - t0) * 1e3);
    }

    int exit_code = kExitOk;
    // Audio: SoundCtrlClass / MtxSoundManager (src/audio/). Deterministic
    // runs keep it null too, so CI never depends on an audio driver.
    ffd::audio::SoundSystem sound;
    if (!opt.bringup && !sound.Init(obb, root, opt.mute || (deterministic && !opt.force_audio), &err, opt.audio_buffer)) {
        std::fprintf(stderr, "audio: %s\n", err.c_str());
        ffd::platform::Shutdown();
        return kExitData;
    }
    if (!opt.bringup) {  // T145: i-mode's encounter sound (Classic's; game/original_fixes.h ImodeEncounterSound)
        const std::string snd_dat = FindImodeSndDat();
        if (snd_dat.empty()) std::printf("audio: imode se: no snd.dat (tools/imode_snd/extract_snd.py)\n");
        else sound.LoadImodeSe(snd_dat, 2, 8);
    }
    if (opt.audio_selftest) {  // ENHANCEMENT test tooling (B3's follow-up): the backend against the verified sound commands
        sound.SetDeclick(std::getenv("FFD_SELFTEST_DECLICK") != nullptr);  // (T156: block t156's jingle / Stop / tune over a tune)
        const int failures = sound.SelfTest();
        sound.Shutdown();
        ffd::platform::Shutdown();
        return failures == 0 ? kExitOk : kExitData;
    }
    if (opt.verify_audio) {
        const int failures = sound.VerifyBgmLoops(3.0);
        sound.Shutdown();
        ffd::platform::Shutdown();
        return failures == 0 ? kExitOk : kExitData;
    }
    // Exactly one of the two is active (--scene).
    ffd::game::BringupScene bringup;
    ffd::game::GameCore game;
    ffd::game::GameCore::Options gopt;
    gopt.imode_dir = FindImodeDir();
    gopt.override_dir = FindAssetDir("override");
    gopt.imode_chips_dir = FindAssetDir("imode_chips");
    gopt.imode_battle_dir = FindAssetDir("imode_battle");
    gopt.imode_extract_dir = FindAssetDir("imode_extract");
    gopt.assets_root = FindAssetRoot();
    gopt.imode_art = opt.imode_art && !gopt.imode_dir.empty();
    gopt.integer_scale = opt.pixel_perfect;
    gopt.port_rows = port_rows;
    gopt.sound = &sound;
    gopt.first_scene = opt.start_field ? ffd::game::SceneId::Field : ffd::game::SceneId::Boot;
    gopt.field_map = opt.field_map;
    gopt.field_chapter = opt.field_chapter;
    gopt.field_event = opt.field_event;
    gopt.field_battle = opt.field_battle;
    gopt.field_oblique = opt.field_oblique;
    gopt.field_x = opt.field_x;
    gopt.field_y = opt.field_y;
    gopt.no_encounters = opt.no_encounters;
    gopt.start_gil = opt.start_gil;
    gopt.start_flags = opt.start_flags;
    gopt.start_vars = opt.start_vars;
    gopt.start_items = opt.start_items;
    gopt.start_magic = opt.start_magic;
    gopt.start_jobs = opt.start_jobs;
    gopt.start_hp = opt.start_hp;
    gopt.start_word = opt.start_word;
    gopt.start_row = opt.start_row;
    gopt.start_name = opt.start_name;
    gopt.start_job = opt.start_job;
    gopt.start_ability = opt.start_ability;
    gopt.start_party = opt.start_party;
    gopt.start_groups = opt.start_groups;
    if (!opt.dump_art_path.empty()) {
        const bool dumped = DumpArtSources(obb, gopt, opt.dump_art_path);
        sound.Shutdown();
        ffd::platform::Shutdown();
        return dumped ? kExitOk : kExitData;
    }
    if (!opt.probe_in.empty() || !opt.probe_field.empty()) {  // (--field-probe <out>: game/imode_field.h's table, tick by tick)
        const bool done = ProbeBattleArt(obb, gopt, opt.probe_in, opt.probe_in.empty() ? opt.probe_field : opt.probe_out);
        sound.Shutdown();
        ffd::platform::Shutdown();
        return done ? kExitOk : kExitData;
    }
    if (gopt.imode_art) {
        ffd::logmode::Key("[ART] Using i-Mode pixel-art overrides (%s, GL_NEAREST)\n", gopt.imode_dir.c_str());
        if (!gopt.imode_chips_dir.empty())
            std::printf("[ART] i-Mode chip atlases from the map renders: %s\n", gopt.imode_chips_dir.c_str());
        if (!gopt.imode_battle_dir.empty())
            std::printf("[ART] i-Mode monster sprites: %s\n", gopt.imode_battle_dir.c_str());
    } else {
        ffd::logmode::Key("[ART] Using Android main.obb art (%s)\n",
                    opt.imode_art ? "assets/imode/ not found" : "--android-art");
    }
    const bool ok = opt.bringup ? bringup.Init(obb, root, FindImodeDir(), &err) : game.Init(obb, root, gopt, &err);
    if (!ok) {
        std::fprintf(stderr, "scene: %s\n", err.c_str());
        bringup.Shutdown();
        game.Shutdown();
        sound.Shutdown();
        ffd::platform::Shutdown();
        return kExitData;
    }
    if (!opt.play_in.empty() || !opt.strip_size.empty()) {
        const bool done = !opt.bringup && (opt.play_in.empty() ? ffd::game::ProbeStrips(game, opt.strip_size) : ffd::game::PlayEffects(game, opt.play_in, opt.play_out));
        game.Shutdown();
        sound.Shutdown();
        ffd::platform::Shutdown();
        return done ? kExitOk : kExitData;
    }
    auto on_event = [&](const ffd::platform::Event &ev) {
        if (ev.type == ffd::platform::EventType::ToggleFullscreen) {
            const bool fs = ffd::platform::ToggleFullscreen();
            int dw = 0, dh = 0;
            ffd::platform::GetDrawableSize(&dw, &dh);
            ffd::logmode::Key("window: Esc -> %s %dx%d\n", fs ? "borderless fullscreen" : "windowed", dw, dh);
            LogVsync(params.vsync);
            if (port_rows && !opt.bringup) game.assets().settings.windowed = applied.windowed = !fs;  // (T10: the Screen row follows)
            return;
        }
        if (opt.bringup) bringup.OnEvent(ev);
        else game.OnEvent(ev);
    };
    // Frame pacing: every frame's real wall-clock delta (performance counter).
    // A "spike" is a frame that took more than 1.5x the target interval
    // (--fps cap, else the run's median frame time).
    std::vector<double> frame_times;
    frame_times.reserve(1 << 16);  // grows: the summary covers the whole run

    int gl_errors = ffd::render::DrainGlErrors("init");
    std::vector<ffd::test::ReplayAction> actions;
    ffd::game::VsyncCadence cadence;
    std::FILE *frame_log = opt.frame_log.empty() ? nullptr : std::fopen(opt.frame_log.c_str(), "w");
    if (frame_log) std::fprintf(frame_log, "frame,present_ms,measured_ms,presented_ms,ticks_run,tick,fraction,locked\n");
    uint32_t jitter_rng = 0x2545f491u;
    double jitter_last = 0.0;  // --render-jitter: the last frame's measurement offset
    std::vector<double> present_dts;  // B7 frame-time report: the presented intervals
    double last = ffd::platform::NowSeconds();
    ffd::game::framecap::Pacer pacer;  // T10: the FPS Cap
    // Milestone 93: the real-time logic rate (--pacing-test): ticks per real second after a 1 s warm-up.
    const double loop_t0 = last;
    if (frame_log) {  // (T62, Milestone 173: the frame log's 0 on the raw counter -- QueryPerformanceCounter on Windows -- for the screen probe)
        uint64_t qpc = 0, freq = 1;
        ffd::platform::ClockOrigin(&qpc, &freq);
        std::printf("pacing: frame log origin counter %llu freq %llu at %.6f s\n", static_cast<unsigned long long>(qpc), static_cast<unsigned long long>(freq), loop_t0);
    }
    double rate_t1 = -1.0;
    uint64_t rate_ticks1 = 0, rate_frames1 = 0;
    // B7: the clock's position (ticks + fraction) at the 1 s mark and at the last frame, with the times they stand for.
    double rate_pos1 = 0.0, rate_pos_end = 0.0, rate_t_end = 0.0;
    uint64_t frame = 0;
    uint64_t audio_late_seen = 0;  // underruns already logged
    double work_sum = 0.0;         // (the Android version's average, for weak chips)
    double work_max = 0.0;         // slowest update + draw (hitch report)
    double dt_avg = 0.0, last_work = 0.0, last_swap = 0.0;  // spike report
    int spikes_logged = 0;
    uint64_t hitches = 0;
    for (bool running = true; running; ++frame) {
        ffd::platform::Event ev;
        while (ffd::platform::PollEvent(&ev)) {
            if (ev.type == ffd::platform::EventType::Quit) running = false;
            on_event(ev);
        }

        if (lose_at && frame == std::strtoull(lose_at, nullptr, 10)) ffd::platform::LoseContext();
        if (ffd::platform::TakeContextLost()) {
            ffd::render::InitState();
            const double t0 = ffd::platform::NowSeconds();
            const int n = ffd::render::RestoreTextures();
            std::printf("video: a new GL context: %d textures again (%.1f MB, %.0f ms)\n", n, static_cast<double>(ffd::render::CopyBytes()) / 1e6,
                        (ffd::platform::NowSeconds() - t0) * 1e3);
        }
        // (Android) the app was away: its thread stood in PollEvent, so no hold was seen. The time away is no frame's.
        const auto say_hold = [&](bool on) {
            std::printf("video: %s at tick %llu, %llu sound frames\n", on ? "held" : "goes on", static_cast<unsigned long long>(opt.bringup ? 0 : game.ticks()),
                        static_cast<unsigned long long>(sound.mixed_frames()));
        };
        if (ffd::platform::TakeResumed() && running) {
            if (!held) say_hold(true), ffd::platform::AudioHold(false), say_hold(false);
            last = ffd::platform::NowSeconds();
        }
        // (Android) no focus, a call, the pad in use gone: the last picture stays, no step, no sound, until it is over.
        if (running && ffd::platform::Held() != held) {
            held = !held;
            ffd::platform::AudioHold(held);
            say_hold(held);
        }
        if (held && running && !opt.bringup) {
            int w = 0, h = 0, px = 0, py = 0;
            ffd::platform::GetDrawableSize(&w, &h);
            ffd::platform::PictureOrigin(&px, &py);
            ffd::render::SetOrigin(px, py);
            game.Render(w, h);
            ffd::platform::SwapBuffers();
            ffd::platform::SleepUntil(ffd::platform::NowSeconds() + 0.05);
            last = ffd::platform::NowSeconds();
            --frame;  // (no frame of the game's)
            continue;
        }

        std::vector<std::string> shots;
        replay.ActionsFor(frame, &actions);
        for (const auto &a : actions) {
            switch (a.kind) {
                case ffd::test::ReplayAction::Kind::Input: on_event(a.event); break;
                case ffd::test::ReplayAction::Kind::Screenshot: shots.push_back(a.path); break;
                case ffd::test::ReplayAction::Kind::Quit: running = false; break;
            }
        }
        if (opt.auto_quit > 0 && frame + 1 >= static_cast<uint64_t>(opt.auto_quit)) running = false;

        // High-precision delta time. The logic still ticks at a fixed 30 Hz
        // (GameCore::Advance accumulator); rendering interpolates between
        // ticks, so any refresh rate (60/120/144/240 Hz) scrolls evenly.
        const double now = ffd::platform::NowSeconds();
        if (opt.run_seconds > 0.0 && now - loop_t0 >= opt.run_seconds) running = false;
        const double real_dt = now - last;
        last = now;
        ffd::logmode::Frame(now, opt.bringup ? 0 : game.ticks());  // (T56: the quiet log's flush every few seconds)
        if (frame > 0 && frame_times.size() < (1u << 22)) frame_times.push_back(real_dt);
        // Spike report: a frame over 2.5x the running average (and over
        // 8 ms), with last frame's CPU work and swap time, so ffd.log shows
        // whether the game (work) or the driver / compositor (swap) stalled.
        if (frame > 30 && real_dt > 0.008 && real_dt > dt_avg * 2.5 && spikes_logged < 200) {
            ++spikes_logged;
            std::printf("spike: frame %llu took %.1f ms (average %.2f ms; work %.1f ms, swap %.1f ms), tick %llu\n",
                        static_cast<unsigned long long>(frame), real_dt * 1e3, dt_avg * 1e3, last_work * 1e3,
                        last_swap * 1e3, static_cast<unsigned long long>(opt.bringup ? 0 : game.ticks()));
        }
        if (frame > 0) dt_avg = frame <= 2 ? real_dt : dt_avg + (std::min(real_dt, 0.1) - dt_avg) * 0.05;
        // (--render-hz: a deterministic run at another display rate; replay frame numbers count rendered frames)
        // FFD_COVER_LOG=<file> (tests, P9: tools/parity/check_flash.py): every frame's tick, brightness, colour spread and what the game shows
        // (the event sweep, which draws nothing: every tick, -1 for the picture).
        static std::FILE *const cover_log = std::getenv("FFD_COVER_LOG") && !opt.bringup ? std::fopen(std::getenv("FFD_COVER_LOG"), "w") : nullptr;
        static const bool evt_sweep = std::getenv("FFD_EVT_SWEEP") && !std::getenv("FFD_EVT_SHOTS") && !std::getenv("FFD_EVT_DRAW");  // (FFD_EVT_DRAW: every frame drawn, M219's samples)
        double dt = deterministic ? 1.0 / opt.render_hz : real_dt;
        double measured = real_dt;
        if (deterministic && opt.render_jitter > 0.0) {
            // B7: a vsync run at --render-hz whose swap returns jitter (the measured interval telescopes).
            jitter_rng = jitter_rng * 1664525u + 1013904223u;
            const double j = (static_cast<double>(jitter_rng >> 8) / static_cast<double>(1u << 24) * 2.0 - 1.0) *
                             opt.render_jitter;
            measured = dt + (frame > 0 ? j - jitter_last : 0.0);
            jitter_last = j;
            dt = cadence.Smooth(measured, opt.render_hz, true);
        }
        if (!deterministic)
            dt = cadence.Smooth(real_dt, ffd::platform::GetDisplayRefreshHz(), ffd::platform::GetSwapInterval() != 0);
        // FFD_FRAME_GATE_CANARY: the old frame gate ran on the raw measured times (no cadence).
        if (!opt.bringup && game.clock().gate_canary()) dt = measured;
        if (dt > 0.1) dt = 0.1;  // clamp: hitches / debugger stops never fast-forward the game
        if (dt < 0.0) dt = 0.0;

        int w = 0, h = 0, px = 0, py = 0;
        ffd::platform::GetDrawableSize(&w, &h);
        ffd::platform::PictureOrigin(&px, &py);
        ffd::render::SetOrigin(px, py);
        const double work_t0 = ffd::platform::NowSeconds();
        double t_adv = work_t0, t_draw = work_t0, t_pump = work_t0;  // (T62 (d): the hitch line's parts)
        if (opt.bringup) {
            bringup.Update(dt);
            bringup.Render(w, h);
        } else {
            const int ran = game.Advance(dt);
            t_adv = ffd::platform::NowSeconds();
            if (evt_sweep)  // FFD_EVT_SWEEP: the ticks without drawing each of them (it ends the process itself)
                for (int k = 0; k < 400; ++k) {
                    game.Advance(1.0 / 30.0), sound.Pump(1.0 / 30.0);
                    if (cover_log) std::fprintf(cover_log, "%llu 0 -1 -1 %s\n", static_cast<unsigned long long>(game.ticks()), game.CoverState().c_str());
                }
            if (frame_log) {  // (T62, Milestone 173: the loading moments -- a map load, the battle in / out -- with their time, for t62_check.py)
                const std::string cs = game.CoverState();
                std::vector<std::string> f;
                for (size_t at = 0, e; at < cs.size(); at = e + 1) {
                    e = cs.find(' ', at);
                    if (e == std::string::npos) e = cs.size();
                    f.push_back(cs.substr(at, e - at));
                }
                const std::string key = f[0] + (f.size() > 4 ? " map " + f[3] + ":" + f[4] : "") +
                                        (f.size() > 4 && f.back().find('b') != std::string::npos ? " battle" : "");
                static std::string last_key;
                if (key != last_key) std::printf("pacing: scene %s from %.3f ms tick %llu\n", key.c_str(), (now - loop_t0) * 1e3, static_cast<unsigned long long>(game.ticks()));
                last_key = key;
            }
            if (frame_log)
                std::fprintf(frame_log, "%llu,%.3f,%.3f,%.3f,%d,%llu,%.4f,%d\n", static_cast<unsigned long long>(frame),
                             (now - loop_t0) * 1e3, measured * 1e3, dt * 1e3, ran,
                             static_cast<unsigned long long>(game.ticks()), game.fraction(), cadence.locked() ? 1 : 0);
            if (frame > 0 && present_dts.size() < (1u << 22)) present_dts.push_back(dt);
            if (rate_t1 < 0.0 && now - loop_t0 >= 1.0) {
                rate_t1 = now;
                rate_ticks1 = game.ticks();
                rate_frames1 = frame;
                rate_pos1 = static_cast<double>(game.ticks()) + game.fraction();
            }
            rate_pos_end = static_cast<double>(game.ticks()) + game.fraction();
            rate_t_end = now;
            t_draw = ffd::platform::NowSeconds();
            game.Render(w, h);
            t_pump = ffd::platform::NowSeconds();
            sound.Pump(dt);  // null device only
            // Stutter diagnosis: report each audio underrun with the game
            // tick and this frame's time, so the log shows what coincided.
            const ffd::platform::AudioStats as = ffd::platform::GetAudioStats();
            if (as.late > audio_late_seen) {
                std::printf("audio: underrun #%llu: %.1f ms between callbacks (period %.1f ms, %d frames), tick %llu, "
                            "scene %s, frame time %.1f ms\n",
                            static_cast<unsigned long long>(as.late), as.last_late_gap_ms, as.period_ms, as.frames,
                            static_cast<unsigned long long>(game.ticks()), ffd::game::SceneName(game.scene()),
                            real_dt * 1000.0);
                audio_late_seen = as.late;
            }
        }
        const double t_gl = ffd::platform::NowSeconds();
        gl_errors += ffd::render::DrainGlErrors("frame");
        // Hitch report: CPU time of this frame's update + draw submission
        // (not the swap / vsync wait). Over 8 ms it cannot hold 120 Hz, so it
        // is logged with the tick and scene to find the cause.
        const double work = ffd::platform::NowSeconds() - work_t0;
        last_work = work;
        work_max = std::max(work_max, work), work_sum += work;
        if (work > 0.008 && !opt.bringup) {
            ++hitches;
            const double ms = 1e3;  // (T62 (d): logic ticks, the bookkeeping before the draw, the draw's submission, sound + logs, GL errors)
            std::printf("hitch: frame %llu work %.1f ms, tick %llu, scene %s (advance %.1f, log %.1f, draw %.1f, pump %.1f, glerr %.1f)\n",
                        static_cast<unsigned long long>(frame), work * ms, static_cast<unsigned long long>(game.ticks()),
                        ffd::game::SceneName(game.scene()), (t_adv - work_t0) * ms, (t_draw - t_adv) * ms, (t_pump - t_draw) * ms,
                        (t_gl - t_pump) * ms, (work_t0 + work - t_gl) * ms);
            if (work > 0.02 && !opt.bringup) std::printf("hitch: frame %llu draw parts:%s\n", static_cast<unsigned long long>(frame), ffd::game::prof::Parts(0.5).c_str());
        }

        if (!running && !opt.screenshot_path.empty()) shots.push_back(opt.screenshot_path);
        // FFD_EVT_SHOTS=<folder>:<ticks> (tests, the event sweep's long runs): a picture every so many ticks.
        if (static const char *const every = std::getenv("FFD_EVT_SHOTS"); every && !opt.bringup) {
            static uint64_t next_shot = 0;
            const char *colon = std::strrchr(every, ':');
            const uint64_t step = colon ? std::strtoull(colon + 1, nullptr, 10) : 0;
            if (step > 0 && game.ticks() >= next_shot) {
                next_shot = game.ticks() + step;
                char name[32];
                std::snprintf(name, sizeof name, "/t%06llu.png", static_cast<unsigned long long>(game.ticks()));
                shots.push_back(std::string(every, colon) + name);
            }
        }
        if (std::string p = ffd::game::TakeC1Shot(); !p.empty()) shots.push_back(p);  // (C1, M207: FFD_C1_SHOTS)
        if (std::getenv("FFD_EVT_SWEEP") && !opt.bringup)  // (Milestone 164: the plan's "shot" step)
            if (std::string p = ffd::game::TakeSweepShot(); !p.empty()) shots.push_back(p);
        for (const std::string &path : shots) {
            if (ffd::render::WriteScreenshot(path, w, h, &err)) {
                std::printf("screenshot: %s (%dx%d, frame %llu)\n", path.c_str(), w, h,
                            static_cast<unsigned long long>(frame));
            } else {
                std::fprintf(stderr, "screenshot: %s\n", err.c_str());
                exit_code = kExitScreenshot;
            }
        }
        if (ffd::render::BleedCheck()) ffd::render::BleedFrame(w, h);
        if (cover_log && !evt_sweep) {
            float mean = 0.f;
            int spread = 0;
            ffd::render::FrameCover(w, h, &mean, &spread);
            std::fprintf(cover_log, "%llu %.3f %.2f %d %s\n", static_cast<unsigned long long>(game.ticks()), game.fraction(), static_cast<double>(mean), spread, game.CoverState().c_str());
        }
        const double swap_t0 = ffd::platform::NowSeconds();
        ffd::platform::SwapBuffers();
        last_swap = ffd::platform::NowSeconds() - swap_t0;
        // T10 (Milestone 149): the Config's Display rows applied at once (FFD_PORT_ROWS test runs: logged only, the test's window stays).
        if (port_rows && !opt.bringup) {
            const ffd::game::GameSettings &st = game.assets().settings;
            if (st.windowed != applied.windowed) {
                applied.windowed = st.windowed;
                if (!automated) ffd::platform::SetFullscreen(!st.windowed);
                ffd::logmode::Key("video: screen %s (Config)\n", st.windowed ? "windowed" : "borderless");
            }
            if (st.window_w != applied.w || st.window_h != applied.h) {
                applied.w = st.window_w, applied.h = st.window_h;
                if (!automated) ffd::platform::SetWindowedSize(st.window_w, st.window_h);
                ffd::logmode::Key("video: window size %dx%d (Config)\n", st.window_w, st.window_h);
            }
            if (ffd::platform::PhoneRows()) {  // (the on-screen buttons: Settings, Controls)
                if (ffd::platform::TakeTouchOn() && st.touch_off) {
                    game.assets().settings.touch_off = false;
                    game.assets().settings.port_rows_changed = true;
                    ffd::game::SaveSettings(game.assets().settings);
                    ffd::logmode::Key("touch buttons: back (held)\n");
                }
                ffd::platform::SetTouchRows(st.touch_off, st.touch_opacity, st.touch_vibration, st.touch_layout, ffd::game::lang::PhoneText(ffd::game::lang::kTouchHint));
            }
            if (st.wide_169 != applied_wide) {
                applied_wide = st.wide_169;
                ffd::platform::SetWide169(applied_wide);
                int dw = 0, dh = 0;
                ffd::platform::GetDrawableSize(&dw, &dh);
                ffd::logmode::Key("video: screen shape %s: %dx%d (Config)\n", applied_wide ? "16:9" : "full", dw, dh);
            }
            if (st.vsync != applied.vsync) {
                applied.vsync = params.vsync = st.vsync;
                if (!automated) ffd::platform::SetVsync(st.vsync);
                ffd::logmode::Key("video: vsync %s (Config)\n", st.vsync ? "on" : "off");
                LogVsync(params.vsync);
            }
            if (st.fps_cap != applied.cap && !cap_canary) {
                applied.cap = st.fps_cap;
                ffd::platform::WantRate(st.fps_cap);
                cap_from_cli = automated;
                const double hz = ffd::platform::GetDisplayRefreshHz();
                ffd::logmode::Key("video: fps cap %s (Config): %.1f pictures a second on %.0f Hz\n",
                            st.fps_cap ? std::to_string(st.fps_cap).c_str() : "uncapped",
                            ffd::game::framecap::Effective(st.fps_cap, hz, ffd::platform::GetSwapInterval() != 0), hz);
            }
        }
        // The cap: the command line's --fps, else the FPS Cap row (T10's rule: each picture the same number of refreshes).
        double cap = cap_from_cli ? opt.fps_cap : static_cast<double>(applied.cap);
        // (Android: never more than the screen shows: its compositor drops the others, they only cost the battery)
        if (const double hz = ffd::platform::GetDisplayRefreshHz(); ffd::platform::PhoneRows() && cap > hz && hz > 0.0) cap = hz;
        // (Milestone 150: with vsync the pacer runs uncapped too: it holds the monitor's rate when the swap does not wait)
        const bool vsync_now = ffd::platform::GetSwapInterval() != 0;
        if ((cap > 0.0 || vsync_now) && !(deterministic && !cap_from_cli)) {
            const double t = ffd::platform::NowSeconds();
            const double until = pacer.After(t, cap, ffd::platform::GetDisplayRefreshHz(), vsync_now, last_swap);
            if (until > t) ffd::platform::SleepUntil(until);
        }
    }
    if (frame_times.size() > 8) {
        std::vector<double> sorted(frame_times.begin() + 4, frame_times.end());  // skip warm-up
        std::sort(sorted.begin(), sorted.end());
        double sum = 0.0;
        for (double t : sorted) sum += t;
        const double median = sorted[sorted.size() / 2];
        const double target = opt.fps_cap > 0.0 ? 1.0 / opt.fps_cap : median;
        size_t spikes = 0;
        for (double t : sorted) spikes += t > target * 1.5 ? 1 : 0;
        std::printf("pacing: %zu frames, target %.3f ms, mean %.3f ms, median %.3f ms, max %.3f ms, spikes %zu\n",
                    sorted.size(), target * 1e3, sum / static_cast<double>(sorted.size()) * 1e3, median * 1e3,
                    sorted.back() * 1e3, spikes);
        // B6 frame-time report: the rendered rate and the 1% low (the mean rate of the slowest 1% of frames).
        {
            const size_t n1 = std::max<size_t>(1, sorted.size() / 100);
            double slow = 0.0;
            for (size_t i = sorted.size() - n1; i < sorted.size(); ++i) slow += sorted[i];
            std::printf("pacing: rendered %.1f fps, 1%% low %.1f fps (%zu frames)\n",
                        static_cast<double>(sorted.size()) / sum, static_cast<double>(n1) / slow, n1);
        }
        // B7: the present-interval spread (measured at the swap) and the presented one (after the vsync cadence):
        // p1 / p99 / stdev in ms. A judder-free run has a presented spread of ~0 at a fixed refresh rate.
        const auto spread = [](std::vector<double> v, const char *what) {
            if (v.size() < 8) return;
            std::sort(v.begin(), v.end());
            double m = 0.0, q = 0.0;
            for (double x : v) m += x;
            m /= static_cast<double>(v.size());
            for (double x : v) q += (x - m) * (x - m);
            std::printf("pacing: %s interval mean %.3f ms, p1 %.3f, p99 %.3f, stdev %.3f ms\n", what, m * 1e3,
                        v[v.size() / 100] * 1e3, v[v.size() - 1 - v.size() / 100] * 1e3,
                        std::sqrt(q / static_cast<double>(v.size())) * 1e3);
            size_t near = 0;  // (T37: the share of intervals within 1 ms of the mean, as an overlay's frame-time line shows them)
            for (double x : v) near += std::fabs(x - m) <= 0.001;
            std::printf("pacing: %s intervals within 1 ms of the mean: %.2f%% of %zu\n", what,
                        100.0 * static_cast<double>(near) / static_cast<double>(v.size()), v.size());
        };
        spread(sorted, "present");
        if (present_dts.size() > 8) spread(std::vector<double>(present_dts.begin() + 4, present_dts.end()), "presented");
        if (ffd::platform::PhoneRows() && frame) std::printf("work: a frame costs %.2f ms (update + draw, average)\n", work_sum * 1e3 / static_cast<double>(frame));
        std::printf("work: slowest frame %.2f ms (update + draw), %llu over 8 ms\n", work_max * 1e3,
                    static_cast<unsigned long long>(hitches));
    }

    if (opt.bringup) {
        std::printf("frames: %llu, cursor: (%.1f, %.1f), GL errors: %d\n", static_cast<unsigned long long>(frame),
                    bringup.cursor_x(), bringup.cursor_y(), gl_errors);
    } else {
        const ffd::render::Viewport &v = game.view();
        std::printf("view: %dx%d window -> %dx%d virtual, scale %.3f, safe area at (%.0f,%.0f)\n", v.w, v.h, v.vw,
                    v.vh, v.scale, v.safe_x, v.safe_y);
        std::printf("audio: bgm %d, %d voices started, %llu frames mixed, peak %d\n", sound.bgm(),
                    sound.voices_started(), static_cast<unsigned long long>(sound.mixed_frames()), sound.peak());
        if (!sound.is_null()) {
            const ffd::platform::AudioStats as = ffd::platform::GetAudioStats();
            std::printf("audio: %llu callbacks of %d frames (period %.1f ms), %llu underruns, longest gap %.1f ms, "
                        "slowest mix %.2f ms, worst stream lag %.1f ms\n",
                        static_cast<unsigned long long>(as.callbacks), as.frames, as.period_ms,
                        static_cast<unsigned long long>(as.late), as.max_gap_ms, as.max_mix_ms, as.max_lag_ms);
        }
        if (opt.pacing_test && rate_t1 >= 0.0 && !opt.bringup) {
            const double span = ffd::platform::NowSeconds() - rate_t1;
            if (span > 0.0)
                std::printf("pacing: %.2f logic ticks per real second (%llu ticks in %.2f s, %.1f rendered frames per second)\n",
                            static_cast<double>(game.ticks() - rate_ticks1) / span,
                            static_cast<unsigned long long>(game.ticks() - rate_ticks1), span,
                            static_cast<double>(frame - rate_frames1) / span);
            // B7: the presentation clock's own rate (ticks + fraction per second of the frame clock it was fed).
            if (rate_t_end > rate_t1)
                std::printf("pacing: clock %.3f ticks per real second over %.2f s\n",
                            (rate_pos_end - rate_pos1) / (rate_t_end - rate_t1), rate_t_end - rate_t1);
        }
        ffd::logmode::Key("frames: %llu, ticks: %llu, scene: %s, GL errors: %d\n", static_cast<unsigned long long>(frame),
                    static_cast<unsigned long long>(game.ticks()), ffd::game::SceneName(game.scene()), gl_errors);
    }
    ffd::game::interp::Report();
    if (ffd::render::BleedCheck() && !ffd::render::BleedReport() && exit_code == kExitOk) exit_code = kExitGlErrors;
    ffd::game::cursor::Report();
    if (frame_log) std::fclose(frame_log);
    bringup.Shutdown();
    game.Shutdown();
    sound.Shutdown();
    ffd::platform::Shutdown();
    if (exit_code == kExitOk && gl_errors > 0) exit_code = kExitGlErrors;
    return exit_code;
}
