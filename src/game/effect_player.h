// effect_player.h -- `ffd --effect-play <plan> <log>` (a test tool): battle effects (btlefc_sp.dat) played one by one through the
// verified effect code, without a battle, and drawn as the game draws them (PHASE2.md STEP 2: every effect once with each art set).
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <string>

namespace ffd::game {

class GameCore;

// Each plan line "<kind> <id> <variant> <every> [folder]": the effect from its first tick to its last in the middle of the 640 x 384 screen;
// <every> > 0: a picture of every <every>-th tick to <folder>/<kind>_<id>_<tick>.png. The log has one line per different picture draw:
// "<kind> <id> <variant> <tick> <layer> <picture> <x y w h> <u v uw vh> <flip> <a b c d e f> <rgba> <blend> <env mode> <env rgba> <i-mode 1 / 0>".
bool PlayEffects(GameCore &game, const std::string &plan, const std::string &log);

// `ffd --strip-probe <width>x<height>[:<pictures>]` (P2): one monster picture of every height falls apart (the verified spawns and steps, kind 0 and 1),
// at three places between the pixels. At the first tick the strips are the whole picture pixel for pixel; at no tick a row is drawn
// twice or left out between two strips. FFD_STRIP_CANARY: each strip snapped alone.
bool ProbeStrips(GameCore &game, const std::string &size);

}  // namespace ffd::game
