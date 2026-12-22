// pad_reach.h -- tests (Milestone 189, PHASE2.md T121 THE SYSTEMATIC CHECK): with FFD_CRAWL_LOG=1 the game prints what the pad fed
// the verified pages, once per distinct line, for tools/pad_reach.py's gate ("every input the original's pages accept is reachable by the
// pad, in every state size"):
//   reach: list <name> <n> <index>     the hand stood on entry <index> of a list of <n> entries (n from the verified state)
//   reach: view <page.sub> <kind> <index> <hand>
//                                      a row of the verified view (MenuView, ViewRow kind) was drawn; hand 1 = the hand is on it
//   reach: id <page> <off> <value>     a touch word the pad wrote (+0xba4..+0xbb8, the widget words) read by MenuFunc this tick
//   reach: key <page> <mask>           a verified page asked for key <mask> and the pad's key answered yes
// Presentation and logs only (ENHANCEMENT); nothing here is read back by the game.
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <cstdint>
#include <string>

namespace ffd::game::reach {

bool On();
void List(const char *name, int32_t index, int32_t n);
void View(const std::string &page, int32_t kind, int32_t index, bool hand);
void Id(int32_t page, int32_t off, int32_t value);
void KeyHit(int32_t page, int32_t mask);
void Skip(const char *name, int32_t index);  // "reach: skip <name> <index>": an entry the verified page has no row for (a covered slot)

}  // namespace ffd::game::reach
