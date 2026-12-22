// imode_sys.h -- the pictures of the system sheets (sysimg0_0: the menu icons; sysimg1_0: the battle's digits, status marks, MISS / STUN)
// in i-mode's own drawing (user 2026-12-16: "all menu icons and status use i-mode"). The verified draws keep picking the Android cell
// (sysanm.dat's cells, PlayDamageEfc @ 0x3a22d0's digits, PlayMissEfc / PlayStanEfc's word rows); the table (imode_sys_table.inc, written
// by tools/imode_art/sys_table.py, every picture's state in tools/imode_art/sys_cells.txt) names the i-mode drawing for that cell:
// icon_all.png / btl_system.png (the newest build's) or the labelled stand-in (assets/imode_effects/sys_standin.png: the English MISS!! /
// STUN). One i-mode pixel = 2 x 2, the drawing centred on the Android drawing, the verified flip and matrix. Cells without an entry
// (window pieces i-mode draws by code, pictures i-mode does not have) stay Android's; sys_cells.txt says why for each.
// Check: FFD_SYSCELL_LOG=1 prints each picture drawn and from which sheet ("syscell: sysimg<s> x y w h imode [its drawing x y w h] | android");
// tools/imode_art/sys_table.py --check <log>. Canaries: FFD_SYSCELL_CANARY=1 (Android's sheet everywhere), FFD_DIGIT_CANARY=1
// (the next digit's drawing; tools/imode_art/check_digits.py).
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <array>
#include <string>

#include "game/asset_override.h"
#include "render/gles1_renderer.h"

namespace ffd::game::syspic {

// The system sheet a texture is (0 sysimg0_0, 1 sysimg1_0), -1: another picture.
int SheetOf(const LoadedTexture &t);

// The i-mode drawing for the region (u, v, w, h) of Android system sheet `sheet`.
struct Hit {
    const render::Texture *tex = nullptr;
    float src[4] = {0, 0, 0, 0};  // the drawing in `tex`'s pixels
    float box[4] = {0, 0, 0, 0};  // where it goes, relative to the Android box's top left corner (Android pixels; 2 x 2 per i-mode pixel)
};
// True: draw `hit` (the region is one the table has and the i-mode art is on). Logs the region (FFD_SYSCELL_LOG) either way.
bool Find(const GameAssets &a, int sheet, float u, float v, float w, float h, Hit *hit);

// The usual case: the region drawn unturned at (x, y) (its top left corner; mirror: mirrored inside the Android box) -- i-mode's drawing
// when the table has one, else Android's `android` texture. Returns whether i-mode's was drawn.
bool DrawRegion(const GameAssets &a, int sheet, const render::Texture &android, const render::Rect &src, float x, float y, bool mirror,
                const render::Color &c);
// C2 (Milestone 190): the last DrawRegion's drawn box (layout px: x, y, w, h), for the layout check's icons.
std::array<float, 4> LastBox();

// The i-mode sheet itself (0 icon_all, 1 btl_system, 2 the stand-in), null when its file is missing.
const render::Texture *SheetArt(const GameAssets &a, int art);

// FFD_CARD_LOG=<file> (tests, Milestone 221, block ja_art): each picture that belongs to one language, once a run, as it is drawn: the effects'
// efcimg3 sheets (the title, the chapter cards), the headings of icon_all, the MISS / STUN words. Lines are appended (many runs, one file).
void CardLog(const std::string &what);

// For a picture drawn by its own table (the hand, the marker: game/hand_cursor): only the log line.
// drawn: the i-mode drawing (x y w h; logged with it), null for a picture drawn by its own table.
void Note(int sheet, const render::Rect &src, bool imode, const float *drawn = nullptr);

}  // namespace ffd::game::syspic
