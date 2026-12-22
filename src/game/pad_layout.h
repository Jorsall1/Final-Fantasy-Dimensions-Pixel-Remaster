// pad_layout.h -- the port's one table of buttons (PHASE2.md T5 / T7, Milestone 147).
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: ENHANCEMENT the pad / keyboard layout (Android: touch only). Every place that reads one of these
// actions asks this table for its key; the controls page (Config -> Help) and every key label drawn in the game come
// from the same rows, so the page, the labels and what a button does cannot differ. The buttons only press the
// original's own buttons / widgets / key words; what they do stays the verified code's.

#pragma once

#include <string>
#include <vector>

#include "platform/platform.h"

namespace ffd::game::pad {

enum class Act : int {
    // Field
    Move, Talk, Dash, FieldMenu, SaveShortcut, WorldMap, MiniMap, FieldPause, FieldChoice,
    // Battle
    BtlChoose, BtlBack, NextChara, AutoBattle, RunAway, OneAll, TargetSide, BtlPage, BtlPause,
    // Menus
    MenuMove, MenuSide, MenuChoose, MenuBack, MenuPage, RemoveAll, Optimum, HelpPages, ItemMove,
    // T119 (6), Milestone 194: the page-only keys (each read by one page's pad code; tools/check_controls.py holds every read site)
    MenuBackY, MenuChange, ListSort, ItemSort, ItemTabs, ShopDetail, SaveDelete, NameDefault, NameOk, SettingsTab, TitleStart,
    // Everywhere (keyboard only)
    FullScreen,
    Count,
};

enum class Group : int { Field, Battle, Menus };

struct Row {
    Act act;
    Group group;
    platform::Key key, key2;  // key2: a second key (Count = none); `both`: held together, else either
    bool both;
    const char *what;         // a few words
};

// The rows in the page's order.
const std::vector<Row> &Rows();
const Row &Of(Act a);
// The action's key (the first one).
platform::Key KeyOf(Act a);

// A key's name on the pad in use (place, not letter: Xbox names without a pad) and on the keyboard.
std::string PadName(platform::Key k, platform::PadKind kind);
// T11: a pad source's name (platform.h's SDL names) on the pad kind, by place.
std::string SourceName(const std::string &src, platform::PadKind kind);
std::string KeyboardName(platform::Key k);
// "LB / RB", "LB + RB", "D-pad": the row's buttons; the keyboard's the same way ("" for a pad-only key).
std::string PadLabel(const Row &r, platform::PadKind kind);
std::string KeyboardLabel(const Row &r);
// The label drawn beside a button in the game: the pad's name with the keyboard's ("Select / V").
std::string Label(Act a);

const char *GroupName(Group g);

// T7: the game's help pages (message table 2) where a line speaks of the touch screen: the port's own line with the pad's / keyboard's
// way (English in every language; the data file stays). Only lines that are not empty (the pages' layout stays). False: the original's.
bool HelpPadLine(int line, std::string *out);
// T35 (Milestone 170): a table-0 system message naming a touch action -> the pad's / keyboard's line (false: the original's).
bool SystemPadLine(int id, std::string *out);

}  // namespace ffd::game::pad
