// hand_cursor.h -- the hand cursor (Milestone 111): GameClass::DrawCursor's cell and the acting member's marker
// (GameClass::DrawBtlIconAnime's anime 1), drawn with the i-mode art. Where, which cell, the bob, the flip and the alpha
// come from the verified code (game/menu_view.cpp, game/battle_draw.cpp, game/mtx_anm.cpp); only the picture is replaced.
//
// The art table (checked by tools/parity/check_cursor_art.py against sysanm.dat):
//   sysanm.dat block 0, cell 0 (sysimg0, 30 x 30: the hand)               -> icon_all.png (8, 40) 16 x 16, twice its size,
//                                                                            centred in the cell's box
//   sysanm.dat block 1, cells 4 / 5 / 6 (sysimg1, 24 x 14: the marker)    -> icon_all.png (26, 49) 12 x 7, twice its size
// Without the i-mode files (or with i-mode art off) the Android cells are drawn.
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <cstdint>
#include <optional>
#include <utility>

#include "game/game_core.h"

namespace ffd::game::cursor {

// GameClass::DrawCursor: the hand's cell with its top left corner at (x, y) of the view.
void DrawHand(GameCore &game, float x, float y, int32_t flip = 0, int32_t alpha = 0xff);
// GameClass::DrawBtlIconAnime(1, time, flip, x, y, alpha).
void DrawMarker(GameCore &game, int32_t time, int32_t flip, float x, float y, int32_t alpha);
// A hand of the port's own lists: DrawCursor's cell at (x, y), with its bob at `ticks` (bob) or standing (the dimmed one).
void DrawListHand(GameCore &game, float x, float y, int32_t ticks, bool bob = true, int32_t alpha = 0xff);

// GameClass::DrawIconAnime(anime, time) of the menus' icons (sysanm.dat block 0): the Android art, the hand's cell in the i-mode art.
void DrawIconAnime(GameCore &game, int32_t anime, int32_t time, float x, float y);

// GameClass::DrawBtlStatusAnime (sysanm.dat block 3: the looping mark over an actor with a status): the Android art.
void DrawStatusAnime(GameCore &game, int32_t anime, int32_t time, int32_t flip, float x, float y, int32_t alpha);

// FFD_CURSOR_CHECK=1 (tests): every rendered frame, the cursors the verified state asks for against the ones drawn
// (cell, position, flip, alpha), and no '>' / '<' / 'v' in the pixel font. FFD_CURSOR_CANARY=1 drops the bob of what is
// drawn, 2 the flip: the check must fail.
// Where DrawMarker puts the marker's cell (none: no such frame).
std::optional<std::pair<float, float>> MarkerPlace(GameCore &game, int32_t time, int32_t flip, float x, float y);
enum Cell : int32_t { kHand = 0, kMarker = 1 };
bool Checking();
void Expect(Cell cell, float x, float y, int32_t flip, int32_t alpha);
void EndFrame(uint64_t tick);
int Report();  // "cursor check: ..."; the number of failures

}  // namespace ffd::game::cursor
