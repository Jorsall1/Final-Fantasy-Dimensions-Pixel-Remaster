// pad_layout.cpp -- see pad_layout.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: ENHANCEMENT the pad / keyboard layout (PHASE2.md T5 / T7)

#include "game/pad_layout.h"
#include "game/lang.h"

#include <cstdlib>
#include <string>

namespace ffd::game::pad {

using platform::Key;
using platform::PadKind;

namespace {

constexpr Key kNone = Key::Count;

// PARITY: ENHANCEMENT the table (T5's layout: the Pixel Remasters'; T3's dash)
const std::vector<Row> kRows = {
    {Act::Move, Group::Field, Key::Up, kNone, false, "Walk"},
    {Act::Talk, Group::Field, Key::Confirm, kNone, false, "Talk / check / board or land the airship"},
    {Act::Dash, Group::Field, Key::Cancel, kNone, false, "Dash (hold) / go inside the airship"},
    {Act::FieldMenu, Group::Field, Key::Menu, kNone, false, "Menu"},
    {Act::SaveShortcut, Group::Field, Key::X, kNone, false, "Save (where saving is allowed)"},
    {Act::WorldMap, Group::Field, Key::Select, kNone, false, "World map (also on the airship / flying)"},
    {Act::MiniMap, Group::Field, Key::LT, Key::RT, false, "Mini map: normal / large / off"},
    {Act::FieldPause, Group::Field, Key::Start, kNone, false, "Pause"},
    {Act::FieldChoice, Group::Field, Key::Start, Key::Menu, false, "A question: Start chooses, Y backs out"},  // (field_scene.cpp's choice keys)
    {Act::BtlChoose, Group::Battle, Key::Confirm, kNone, false, "Choose"},
    {Act::BtlBack, Group::Battle, Key::Cancel, kNone, false, "Back"},
    {Act::NextChara, Group::Battle, Key::Menu, kNone, false, "Next character"},
    {Act::AutoBattle, Group::Battle, Key::X, kNone, false, "Auto battle on / off"},
    {Act::RunAway, Group::Battle, Key::L, Key::R, true, "Run away (hold both)"},
    {Act::OneAll, Group::Battle, Key::LT, Key::RT, false, "Target: one / all"},
    {Act::TargetSide, Group::Battle, Key::Left, Key::Right, false, "Target: enemies / party"},
    {Act::BtlPage, Group::Battle, Key::L, Key::R, false, "Lists: page up / down"},
    {Act::BtlPause, Group::Battle, Key::Start, kNone, false, "Pause"},
    {Act::MenuMove, Group::Menus, Key::Up, kNone, false, "Move the hand"},
    {Act::MenuSide, Group::Menus, Key::Left, Key::Right, false, "Change / Back (top menu), other column"},  // (T100 / T116, M183)
    {Act::MenuChoose, Group::Menus, Key::Confirm, kNone, false, "Choose"},
    {Act::MenuBack, Group::Menus, Key::Cancel, kNone, false, "Back"},
    {Act::MenuPage, Group::Menus, Key::L, Key::R, false, "Pages / tabs"},
    {Act::RemoveAll, Group::Menus, Key::X, kNone, false, "Equip: remove all"},
    {Act::Optimum, Group::Menus, Key::Start, kNone, false, "Equip: optimum"},
    {Act::HelpPages, Group::Menus, Key::Select, kNone, false, "Help: the game's help pages"},
    {Act::ItemMove, Group::Menus, Key::X, kNone, false, "Item: pick up / put down (move)"},
    {Act::MenuBackY, Group::Menus, Key::Menu, kNone, false, "Back too: top menu, save / load, questions, Settings"},
    {Act::MenuChange, Group::Menus, Key::Select, Key::Menu, false, "Change: on the top menu / while picking a member"},
    {Act::ListSort, Group::Menus, Key::Menu, kNone, false, "Magic / Ability: sort"},
    {Act::ItemSort, Group::Menus, Key::Select, kNone, false, "Item: sort"},
    {Act::ItemTabs, Group::Menus, Key::Start, kNone, false, "Item: Use / Discard; top menu: close"},
    {Act::ShopDetail, Group::Menus, Key::Menu, kNone, false, "Shop: the item's details"},
    {Act::SaveDelete, Group::Menus, Key::Select, kNone, false, "Save / Load: delete a file"},
    {Act::NameDefault, Group::Menus, Key::Menu, kNone, false, "Name entry: Default"},
    {Act::NameOk, Group::Menus, Key::Start, kNone, false, "Name entry: OK"},
    {Act::SettingsTab, Group::Menus, Key::Select, kNone, false, "Settings: next tab"},
    {Act::TitleStart, Group::Menus, Key::Start, kNone, false, "Title: start / choose"},
    {Act::FullScreen, Group::Menus, kNone, kNone, false, "Full screen on / off"},
};

}  // namespace

// PARITY: ENHANCEMENT accessor
const std::vector<Row> &Rows() { return kRows; }

// PARITY: ENHANCEMENT accessor
const Row &Of(Act a) { return kRows[static_cast<size_t>(a)]; }

// PARITY: ENHANCEMENT accessor
Key KeyOf(Act a) { return Of(a).key; }

// PARITY: ENHANCEMENT (Milestone 149, T11) FFD_REMAP_CANARY=labels: the labels read the default table, not the bindings (block remap must fail)
static bool LabelCanary() {
    static const bool on = [] {
        const char *c = std::getenv("FFD_REMAP_CANARY");
        return c && std::string(c) == "labels";
    }();
    return on;
}

// PARITY: ENHANCEMENT a pad source's name by place (the bottom button is A on Xbox, Cross on PlayStation, B on Switch)
std::string SourceName(const std::string &src, PadKind kind) {
    const bool ps = kind == PadKind::PlayStation, sw = kind == PadKind::Switch;
    if (src == "a") return ps ? lang::Tr("Cross") : sw ? "B" : "A";
    if (src == "b") return ps ? lang::Tr("Circle") : sw ? "A" : "B";
    if (src == "y") return ps ? lang::Tr("Triangle") : sw ? "X" : "Y";
    if (src == "x") return ps ? lang::Tr("Square") : sw ? "Y" : "X";
    if (src == "start") return ps ? "Options" : sw ? "+" : "Start";
    if (src == "back") return ps ? "Share" : sw ? "-" : "Back";
    if (src == "guide") return ps ? "PS" : sw ? "Home" : "Guide";
    if (src == "leftshoulder") return ps ? "L1" : sw ? "L" : "LB";
    if (src == "rightshoulder") return ps ? "R1" : sw ? "R" : "RB";
    if (src == "lefttrigger") return ps ? "L2" : sw ? "ZL" : "LT";
    if (src == "righttrigger") return ps ? "R2" : sw ? "ZR" : "RT";
    if (src == "leftstick") return ps ? "L3" : "LS";
    if (src == "rightstick") return ps ? "R3" : "RS";
    if (src == "misc1") return sw ? "Capture" : "Share";
    if (src == "touchpad") return lang::Tr("Touchpad");
    if (src.rfind("paddle", 0) == 0) return "P" + src.substr(6);
    return src;
}

// PARITY: ENHANCEMENT the names: the button's present pad source (T11), by place
std::string PadName(Key k, PadKind kind) {
    switch (k) {
        case Key::Up: return lang::Tr("Up");
        case Key::Down: return lang::Tr("Down");
        case Key::Left: return lang::Tr("Left");
        case Key::Right: return lang::Tr("Right");
        case Key::Count: return "";
        default: break;
    }
    return SourceName(LabelCanary() || platform::OnTouchPad() ? platform::DefaultPadBinding(k) : platform::PadBinding(k), kind);
}

// PARITY: ENHANCEMENT the keyboard's names: the button's present key (T11; platform_sdl.cpp MapKeycode)
std::string KeyboardName(Key k) {
    switch (k) {
        case Key::Up: return lang::Tr("Up");
        case Key::Down: return lang::Tr("Down");
        case Key::Left: return lang::Tr("Left");
        case Key::Right: return lang::Tr("Right");
        case Key::Count: return "";
        default: break;
    }
    return LabelCanary() ? platform::DefaultKeyBinding(k) : platform::KeyBinding(k);
}

// PARITY: ENHANCEMENT a row's buttons as words
std::string PadLabel(const Row &r, PadKind kind) {
    if (r.act == Act::Move || r.act == Act::MenuMove) return lang::Tr("D-pad / left stick");
    if (r.key == kNone) return "";
    std::string s = PadName(r.key, kind);
    if (r.key2 != kNone) s += (r.both ? " + " : " / ") + PadName(r.key2, kind);
    return s;
}

// PARITY: ENHANCEMENT a row's keys as words
std::string KeyboardLabel(const Row &r) {
    if ((r.act == Act::Move || r.act == Act::MenuMove) && !platform::PhoneRows()) return lang::Tr("Arrows");
    if (platform::PhoneRows()) return "";  // (Android: a controller only)
    if (r.act == Act::FullScreen) return "Esc";
    std::string s = KeyboardName(r.key);
    if (r.key == Key::Confirm) s += " / Enter";
    if (r.key == Key::Cancel) s += " / Backspace";
    if (r.key == Key::Menu) s += " / Tab";
    if (r.key2 != kNone) s += (r.both ? " + " : " / ") + KeyboardName(r.key2);
    return s;
}

// PARITY: ENHANCEMENT the label beside a drawn button
std::string Label(Act a) {
    const Row &r = Of(a);
    return PadLabel(r, platform::CurrentPad()) + (platform::PhoneRows() ? "" : " / " + KeyboardName(r.key));
}

// PARITY: ENHANCEMENT accessor
const char *GroupName(Group g) { return g == Group::Field ? "Field" : g == Group::Battle ? "Battle" : "Menus"; }

// PARITY: ENHANCEMENT the pad's buttons and the keyboard's (Android: the pad's alone)
static std::string Both(const Row &r) { return PadLabel(r, platform::CurrentPad()) + (platform::PhoneRows() ? "" : " / " + KeyboardLabel(r)); }

// PARITY: ENHANCEMENT (Milestone 147, T7) the help lines of the touch screen, with the pad's / keyboard's way (labels from the table)
bool HelpPadLine(int line, std::string *out) {
    static const bool t35_canary = std::getenv("FFD_T35_CANARY") != nullptr;  // (T35: one touch line back -> block pad_menus must fail)
    if (t35_canary && line == 12) return false;
    const std::string ok = Label(Act::Talk), menu = Label(Act::FieldMenu), save = Label(Act::SaveShortcut), btn = Label(Act::WorldMap);
    const std::string next = Label(Act::NextChara), run = Both(Of(Act::RunAway));
    const std::string one_all = Both(Of(Act::OneAll));
    const std::string dash = Label(Act::Dash);
    const std::string map = Both(Of(Act::MiniMap));
    const char *const phone = platform::PhoneRows() ? lang::PhoneHelp(line) : nullptr;  // (Android: no keyboard, no mouse)
    if (phone || !lang::English()) {  // (Milestone 221, PHASE3.md: the language's own lines; one it does not replace is the data's)
        const char *t = phone ? phone : lang::HelpLine(line);
        if (!t) return false;
        *out = t;
        const std::pair<const char *, const std::string *> kName[] = {{"{talk}", &ok}, {"{menu}", &menu}, {"{save}", &save}, {"{world}", &btn},
                                                                      {"{next}", &next}, {"{run}", &run}, {"{oneall}", &one_all}, {"{dash}", &dash}, {"{map}", &map}};
        for (const auto &[name, value] : kName)
            if (const size_t at = out->find(name); at != std::string::npos) out->replace(at, std::string(name).size(), *value);
        return true;
    }
    switch (line) {
        // (T35, Milestone 170: no touch words and no Control row any more: the movement page names the pad / keyboard and the mouse)
        case 2: *out = "There are two ways to make your character move."; return true;
        case 4: *out = "Pad and Keyboard"; return true;
        case 5: *out = "The D-pad or the left stick moves your character"; return true;
        case 6: *out = "(keyboard: the arrow keys). Hold " + dash + " to dash"; return true;
        case 7: *out = "in towns and dungeons; with Always Dash on (Config),"; return true;
        case 8: *out = "holding it walks instead. The keys can be changed in"; return true;
        case 9: *out = "Config's Controls tab."; return true;
        case 11: *out = "Mouse"; return true;
        case 12: *out = "A click shows a directional pad where you clicked;"; return true;
        case 13: *out = "holding the click on the pad moves your character."; return true;
        case 15: *out = "Walker and Mini Map"; return true;  // (T126, M192: the first in the party's order walks; no lead key)
        case 16: *out = "The first member of the party's order walks."; return true;
        case 17: *out = map + ": the mini map normal / large / off."; return true;
        // (T58, Milestone 163: no buttons are drawn on the airship; the keys are said here)
        // (T87, Milestone 179: on a vehicle the keys go by where you stand; B goes inside the airship)
        case 21: *out = "On a vehicle: " + ok + " sets off and lands; on the"; return true;
        case 22: *out = "airship " + dash + " goes inside. " + btn + ": World Map."; return true;
        case 23: *out = "(No buttons are shown on the airship.)"; return true;
        case 26: *out = "Face the person or object and press " + ok + "."; return true;
        case 29: *out = "Press " + menu + " to open the menu."; return true;
        case 30: *out = "(" + save + ": save, where saving is allowed.)"; return true;
        case 60: *out = "When another character's gauge is full, press " + next; return true;
        case 61: *out = "to give the turn to the next ready character and so"; return true;
        case 62: *out = "change the order of action. (A click on a character"; return true;
        case 63: *out = "with the mouse works too.)"; return true;
        case 66: *out = "Hold " + run + " together to have the party attempt to flee"; return true;
        case 67: *out = "from battle; letting go stops the attempt. (Escape in the"; return true;
        case 68: *out = "command list: hold " + ok + " on it.)"; return true;
        case 69: *out = "Note that it may take some time to flee, and there are"; return true;
        case 91: *out = "When casting a spell, " + one_all + " switch between one target"; return true;
        case 92: *out = "and all targets. Left / Right go from the enemies to the"; return true;
        case 93: *out = "party and back; pressed on past the last column, they"; return true;
        case 94: *out = "select all of that side, where the magic allows"; return true;
        case 95: *out = "it to affect all targets."; return true;
        case 109: *out = "hand. To change them, choose the equipped item with " + ok; return true;
        case 110: *out = "and then choose a different item."; return true;
        default: return false;
    }
}

// PARITY: ENHANCEMENT (Milestone 170, T35) system_message table 0's lines that name a touch action, with the pad's / keyboard's way.
// The other languages' ids for T12: the same ids (35) in each language's table 0.
bool SystemPadLine(int id, std::string *out) {
    switch (id) {
        case 35: *out = lang::Tr("Another place: swap. The same place: change rows."); return true;  // (the page's key line names the keys)
        default: return false;  // (every other message: the original's own text)
    }
}

}  // namespace ffd::game::pad
