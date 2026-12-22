// pad_crawl.h -- tests (Milestone 184, PHASE2.md C3 THE PAD CRAWLER): FFD_CRAWL_LOG=1 prints what the pad crawler
// (tools/pad_crawl.py) needs to judge every key on every page, one line per event:
//   crawl: act <tick> <key> p|r          a key acting on the logic tick (p = pressed, r = the held key's repeat)
//   crawl: se <tick> <id>                a sound effect reserved on the tick (GameCore::PlaySe)
//   crawl: f <tick> <page> | <screens> | <hands> | <texts>
//                                        a drawn frame whose page, windows, hands or texts differ from the last one:
//                                        page = the field menu's "page.sub" (or "-"), screens = the i-mode boxes' screen names,
//                                        hands = "x,y" per hand before its bob ("none" = no hand), texts = a hash of the drawn texts
//                                        (string, row and colour, not the column: a scrolling marquee is the same text)
//   crawl: d <tick>                      a frame drawn on the tick with nothing changed (once per tick; Milestone 188)
// Presentation and logs only (ENHANCEMENT); nothing here is read back by the game.
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <cstdint>
#include <string>

namespace ffd::game::crawl {

bool On();
void Tick(uint64_t tick);                     // a logic tick begins (PadInput::BeginTick)
void Act(const char *key, bool repeat);       // a key acts on this tick
void Se(int id);                              // a sound effect reserved
void Page(const std::string &page);           // the field menu's page tag this frame
void Screen(const char *screen);              // an i-mode box drawn on `screen`
void Hand(float x, float y);                  // a hand drawn (its place before the bob)
void EndFrame();                              // the frame is drawn: print its line when it differs
// FFD_C3_CANARY=hidewrap (Milestone 188, C3 rule (c)'s canary): a list's wrap (padlist::Step) hides the hand for one frame
void Wrapped();

}  // namespace ffd::game::crawl
