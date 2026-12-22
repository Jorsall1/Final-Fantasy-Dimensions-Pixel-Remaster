// job_looks.h -- T66 (Milestone 175, PHASE2.md T66 (a)): the member pictures of the menu and Load / Save pages in the CURRENT job's look.
//
// The original draws its menu pages' members in their walking looks (MEMBER_STATUS +0xb6 / +0xb8: ReadPlayerJobModel with the top page's
// Change, MenuClass+0x5f0, off) and its Load / Save pages likewise (ReadSaveSceneSlotImage: +0xb6 / +0xb8); battle draws the job's look
// (SetBtlPlayerModel @ 0x39a580 passes ReadBtlPlayerModel job = 1). The user asked for the job's look on every page (T66): config.ini
// menu_job_looks = on (default) draws the picture battle draws, by the VERIFIED CalcPlayerJobModelPattern with job on; the top page's Change
// flips the setting and writes it (T73: kept over closing the menu, Load, battles). Under FFD_ORIGINAL (settings.menu_looks_original)
// Android's pages: the walking looks, the Change of +0x5f0. The field keeps the walking look (FieldClass::SetControlMember
// @ 0x3bd9b8 reads +0xb6 / +0xb8; i-mode's job sheets hold battle poses only, no walking rows).
//
// FFD_LOOK_LOG=<file> (tests: tools/check_t66.py): "look <page> <member> <image> <palette> <file>" per drawn member picture (once per
// change) and "look battle <member> <image> <palette> <file>" per battle model load.
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <cstdint>
#include <string>

namespace ffd::game {
struct GameAssets;
}

namespace ffd::game::looks {

struct Pic {
    int32_t image = -1;
    int32_t palette = 0;
};

// The member's picture in battle: CalcPlayerJobModelPattern(m, jobs, walk off, job on, no frog / mini flags, not fallen).
Pic JobLook(const uint8_t *m, const uint8_t *jobs);
// The walking look (+0xb6 / +0xb8; the member's own look +0xb2 / +0xb4 when +0xb0 is set): what the original's pages draw.
Pic WalkLook(const uint8_t *m, const uint8_t *jobs);
// (jobs: the job table, never null: the verified function reads the job's row either way)
// The look a page draws: menu_job_looks (T73: Change flips it) -> the job's, else the walking one; under FFD_ORIGINAL the original's.
// Change (T73): the top page's Change was fed -- flip menu_job_looks and write config.ini (nothing under FFD_ORIGINAL).
void Change(GameAssets &a);
Pic PageLook(const GameAssets &a, const uint8_t *m, const uint8_t *jobs, bool change);
// FFD_LOOK_LOG (tests): one line per (page, member) whenever its picture changes.
void Log(const char *page, int32_t member, Pic p, const std::string &file);
bool LogOn();

}  // namespace ffd::game::looks
