// field_menu_more.cpp -- the pad's keys for the menu's pages (the session and the tick: field_menu_pages.cpp):
//   Item         MenuClass::ItemFunc: the list, use on a member / the party, details, sort, discard, moving an item,
//                the party's fixed stats (the memory edit).
//   Quick Save   MenuClass::SuspendFunc (dialogs only).
//   Help         MenuClass::HelpFunc (the script's HELP; Config opens the same page itself).
//   World map    MenuClass::ExecWorldMap (the script's VIEW_WORLD_MAP).
// The drawing is the port's. Pad keys stand in for the touch picks the pages read:
//   Item         Select sorts, Start switches between use and discard, R picks an item up and puts it down, Menu shows
//                the details (the original's Save key).
//   World map    Up / Down pick a place, L / R the list, Confirm zooms.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: GLUE pad keys for the live pages (the pages' logic VERIFIED in emu_menu / emu_page)

#include <algorithm>
#include <cstring>
#include <cstdlib>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>

#include "audio/sound_system.h"
#include "game/job_looks.h"
#include "game/pad_layout.h"
#include "game/field_menu.h"
#include "game/field_menu_session.h"
#include "game/menu_draw.h"
#include "game/pad_crawl.h"
#include "game/pad_list.h"
#include "game/pad_reach.h"

namespace ffd::game {

namespace {

using platform::Key;

constexpr int32_t kTouchRow = 0x4e20;  // a touch pick: list entry n
constexpr int32_t kTabUse = 0x93, kTabSort = 0x94, kTabDiscard = 0x95;

}  // namespace

// PARITY: GLUE-ADAPTER system_message.dat tables 13 / 2 -> the verified GameClass::LoadHelp
menucls::HelpText LoadHelpLive(GameCore &game) {
    const GameAssets &a = game.assets();
    // PARITY: ENHANCEMENT test log (Milestone 147, T7: block pad): FFD_HELP_DUMP=1 prints every help line as it is shown
    if (std::getenv("FFD_HELP_DUMP"))
        for (int32_t i = 0; i < 400; ++i)
            if (const std::string l = HelpLine(game, i); !l.empty()) std::printf("help: %d %s\n", i, l.c_str());
    return menucls::LoadHelp(a.help_rows, [&game](int32_t i) { return HelpLine(game, i).empty(); });
}

// PARITY: GLUE-ADAPTER message lookup (table 2)
std::string HelpLine(GameCore &game, int32_t line) {
    const GameAssets &a = game.assets();
    if (line < 0) return std::string();
    // PARITY: ENHANCEMENT (Milestone 147, T7) a line of the touch screen: the pad's own (game/pad_layout.cpp HelpPadLine)
    std::string own(a.messages.Get(2, line, a.language));
    if (std::string pad_line; !own.empty() && pad::HelpPadLine(line, &pad_line)) return pad_line;
    return own;
}

// The d-pad in a page's list of several columns: the entry the hand goes to (game/pad_list.h) as a touch on its row. The empty cells that
// fill the last row are no entries.
// PARITY: ENHANCEMENT the pad UI: the keys as the pages' own touch picks (the VERIFIED page functions decide)
void FieldMenu::PadListKeys(GameCore &game, const char *name, int32_t cur, int32_t n, int32_t cols, const std::function<bool(int32_t)> &filled) {
    PageSession &s = *pages_;
    PadInput &in = game.input();
    const padlist::Dir d = padlist::DirOf(in.Repeat(Key::Up), in.Repeat(Key::Down), in.Repeat(Key::Left), in.Repeat(Key::Right));
    if (reach::On()) {  // (T121, M189: the hand's entry every tick, the keys or not)
        int32_t k = n;
        while (k > 1 && !filled(k - 1)) --k;
        reach::List(name, cur, k);
    }
    if (d == padlist::Dir::None || in.Pressed(Key::Confirm) || in.Pressed(Key::Cancel)) return;
    while (n > 1 && !filled(n - 1)) --n;
    reach::List(name, cur, n);  // (T121, M189)
    const int32_t to = padlist::Step(cur, n, cols, d);
    padlist::Log(name, d, n, cols, cur, to);
    if (d == padlist::Dir::Up && to < cur) PadUpMargin(to / std::max(1, cols));
    s.list_pick = true;
    if (to != cur) menucls::SetI32(s.menu.m, 0xba8, kTouchRow + to);
}

// C3 rule (a) "wrap" (Milestone 188) on a list whose verified page steps the hand by the Up / Down keys and stops at its ends (the Magic
// page's commands, MagicFunc 0x3ff258; the Ability page's set slots, AbilityFunc 0x3fddfc): Up on the first place / Down on the last is
// the page's own touch pick of the other end (`base` + place: the original's tap on that row), the keys not fed that tick.
// PARITY: ENHANCEMENT the pad UI: the keys as the pages' own touch picks (the VERIFIED page functions decide)
void FieldMenu::PadWrapPick(GameCore &game, const char *name, int32_t cur, int32_t first, int32_t last, int32_t base) {
    PageSession &s = *pages_;
    PadInput &in = game.input();
    reach::List(name, cur - first, last - first + 1);  // (T121, M189)
    if (last <= first || in.Pressed(Key::Confirm) || in.Pressed(Key::Cancel)) return;
    const bool up = in.Repeat(Key::Up) && !in.Repeat(Key::Down), down = in.Repeat(Key::Down) && !in.Repeat(Key::Up);
    const bool list = std::strcmp(name, "magiccmd") != 0 && std::strcmp(name, "slots") != 0;  // (the +0xbe4 lists, not the windows)
    if (list && up && cur > first && cur <= last) PadUpMargin(cur - 1);  // (the verified key moves it one up: the row above it in view)
    if (padlist::NoWrapCanary()) return;
    const int32_t to = up && cur == first ? last : down && cur == last ? first : -1;
    if (to < 0) return;
    padlist::Log(name, up ? padlist::Dir::Up : padlist::Dir::Down, last + 1, 1, cur, to);
    crawl::Wrapped();
    s.list_pick = true;
    menucls::SetI32(s.menu.m, 0xba8, base + to);
}

// THE SCROLL RULE (Milestone 188) on the lists whose view is the verified list scroll +0xbe4 (rows +0xbf4 high: the Item / Magic / Ability /
// Equipment lists, the shop's buy and sell lists): on the way UP the row above the hand's row stays in view -- the pad drags the list one
// row early (the widget's drag sets +0xbe4 in the original; the verified ScrollTo / Scroll then keep it: the row is in view). Down: no
// margin (the verified keep-in-view as it is). FFD_C3_CANARY=upmargin: no drag (the crawler's margin_up must fire).
// PARITY: ENHANCEMENT the pad UI: the list's drag as the touch widget's (the VERIFIED page functions decide)
void FieldMenu::PadUpMargin(int32_t row) {
    static const bool canary = [] { const char *c = std::getenv("FFD_C3_CANARY"); return c && std::string(c) == "upmargin"; }();
    menucls::Image &m = pages_->menu.m;
    const int32_t h = menucls::I32(m, 0xbf4);
    if (canary || h <= 0 || row <= 0) return;
    if (menucls::I32(m, 0xbe4) > (row - 1) * h) menucls::SetI32(m, 0xbe4, (row - 1) * h);
}

// PARITY: ENHANCEMENT test accessor (the auto-player's Quick Save)
int32_t FieldMenu::top_hand() const { return active_ && pages_ && Word(0x10) == 0 && Word(0x40) == 0 ? Word(0x20) : -1; }

// The pad for the page that is open.
// PARITY: ENHANCEMENT the pad UI: the keys as the pages' own touch picks (the VERIFIED page functions decide)
bool FieldMenu::PadKeys(GameCore &game) {
    PageSession &s = *pages_;
    menucls::Image &m = s.menu.m;
    PadInput &in = game.input();
    switch (Word(0x10)) {
        case 0:
            if (Word(0x40) == 0) PadTopKeys(game);
            else if (Word(0x40) == 1) PadMemberKeys(game, Word(0x38), true);
            break;
        case 11: HelpScrollKeys(game, s.menu); break;  // (M155)
        case 1:  // P4 (Milestone 152): "Change jobs" / "Max JLV up" stand one above the other: Up / Down tap the other one (+0xba8 0x45 / 0x46;
                 // the verified JobFunc's state 0 reads only Left / Right). FFD_P4_CANARY=1: not mapped (block job_list must fail).
            if (Word(0x40) == 0 && (in.Repeat(Key::Up) || in.Repeat(Key::Down)) && !(std::getenv("FFD_P4_CANARY") && *std::getenv("FFD_P4_CANARY")))
                menucls::SetI32(m, 0xba8, 0x45 + (1 - (Word(0x24) & 1)));
            break;
        case 2:  // (Milestone 166, T33 (g) (3): the Ability list's Confirm with the slot and the row AbilityFunc reads in this tick; log only)
            if (Word(0x40) == 1) PadWrapPick(game, "abilities", Word(0x2c), 0, Word(0xbe8) - 1, 0x4e20);  // (M188: the list wraps)
            if (Word(0x40) == 0 && s.g) {  // (M188: the set slots wrap -- the cursor's reachable places)
                for (const FieldMenuMember &x : members_)
                    if (x.slot == Word(0x38) && x.member >= 0 && x.member < ability::kRosterSize) {
                        const uint8_t *p = s.g->roster[static_cast<size_t>(x.member)].data();
                        const int32_t jc = ability::S16(p + 0x2f4), total = ability::S16(p + 0x302) + jc;
                        int32_t last = total - 1;
                        while (last > jc && ability::S16(p + 0x304 + 2 * (last - jc)) < 0) --last;  // (a slot a wider ability covers)
                        for (int32_t k = jc; k < last; ++k)  // (T121's log, M189: the covered slots inside -- no row, AbilityFunc steps over them)
                            if (ability::S16(p + 0x304 + 2 * (k - jc)) < 0) reach::Skip("slots", k);
                        PadWrapPick(game, "slots", Word(0x28), 0, last, 0x2710);
                    }
            }
            if (Word(0x40) == 1 && in.Pressed(Key::Confirm) && s.g) {
                for (const FieldMenuMember &x : members_)
                    if (x.slot == Word(0x38) && x.member >= 0 && x.member < ability::kRosterSize)
                        std::printf("menu: Ability confirm member %d slot %d row %d\n", x.member,
                                    Word(0x28) - ability::S16(&s.g->roster[static_cast<size_t>(x.member)][0x2f4]), Word(0x2c));
            }
            break;
        case 3: return PadItemKeys(game);
        case 4: {  // the spells: the columns the page draws
            const ability::GameState &g = *s.g;
            const int32_t cols = ability::S32(g.list.data()) == 3 ? 3 : 2;
            if (padlist::Canary() != 1) menucls::SetI32(m, 0xbfc, cols);
            if (Word(0x40) == 2 && Word(0x2b4) == 0) PadMemberKeys(game, Word(0x30), false);  // (T101: the target, "one")
            if (Word(0x40) == 0) PadWrapPick(game, "magiccmd", Word(0x28), 0, s.menu.cmd_count - 1, 0x4e20);  // (M188: the commands wrap)
            if (Word(0x40) == 1)
                PadListKeys(game, "magic", ability::S32(g.list.data() + 8), g.ListCount(), cols, [&g](int32_t i) { return g.ListItem(i) > 0; });
            break;
        }
        case 5:  // the optimum button (0xa8); T5 (h) (Milestone 147): X / Square the "remove all" button (0xa9, EquipTakeOffAll)
            menucls::SetI32(m, 0xba8, in.Pressed(pad::KeyOf(pad::Act::Optimum))     ? 0xa8
                                      : in.Pressed(pad::KeyOf(pad::Act::RemoveAll)) ? 0xa9
                                                                                    : 0);
            // (M188: the list of what can be worn wraps -- EquipFunc's list 0x4005xx, its rows +0xbe8, a tap = 0x4e20 + row)
            if (Word(0x40) == 2 && Word(0xba8) == 0 && s.g) PadWrapPick(game, "equip", ability::S32(s.g->list.data() + 8), 0, Word(0xbe8) - 1, 0x4e20);
            break;
        case 7: PadFormKeys(game); break;  // (T98 / T116, Milestone 183)
        case 13:  // Buy / Sell
            menucls::SetI32(m, 0xba8, in.Pressed(Key::L) ? 0x2710 : in.Pressed(Key::R) ? 0x2711 : 0);
            if (Word(0x40) == 0 && Word(0xba8) == 0 && s.g && s.g->shop.size() > 1)  // (M188: the shop's list wraps, ShopFuncItemBuySelect)
                PadWrapPick(game, "shop", Word(0x24), 0, s.g->shop[1] - 1, 0x4e20);
            if (Word(0x40) == 6 && Word(0xba8) == 0) {  // the bag
                const ability::GameState &g = *s.g;
                PadListKeys(game, "sell", ability::S32(g.list.data() + 8), g.ListCount(), 2, [&g](int32_t i) { return g.ListItem(i) > 0; });
            }
            break;
        case 15:  // the text field is open until OK or Default is picked, the button's tap follows
            ++s.letters.age;
            if (Word(0x40) != 0) break;
            if (const int32_t pick = std::exchange(s.letters.pick, 0)) menucls::SetI32(m, 0xba8, pick);
            else s.menu.touch10 = 1;
            break;
        case 16: PadWorldKeys(game); break;
        default: break;
    }
    return true;
}

// The top page (T26, Milestone 151: one column): the hand walks the ten commands in the old grid's order (row by row); the place under it
// is a touch over the command (+0xbac), Confirm its tap (+0xba8: 0x33 + n, 0x187 Change, 0x186 Back). Select is Change, Start Back.
// T100 (Milestone 183, the user's wish): Up / Down on the commands wrap (Save <-> Job); Left on any command -> Back (the nearer button),
// Left on Back -> Change, Right on Change -> Back, Right on Back -> the command the hand left (Job if none); Up / Down on a button do
// nothing (the hand stays: never lost). FFD_T100_CANARY=left (Left ignored on the commands) / wrap (the ends go to Back, as before).
// PARITY: ENHANCEMENT the pad UI: the keys as the pages' own touch picks (the VERIFIED page functions decide)
void FieldMenu::PadTopKeys(GameCore &game) {
    static const std::string canary = [] { const char *c = std::getenv("FFD_T100_CANARY"); return std::string(c ? c : ""); }();
    PageSession &s = *pages_;
    menucls::Image &m = s.menu.m;
    PadInput &in = game.input();
    constexpr int32_t kLast = 9, kChange = 10, kBack = 11;
    const int32_t now = s.bar != 0 ? s.bar : Word(0x20);
    reach::List("top", now, kBack + 1);  // (T121, M189: the ten commands, Change, Back)
    int32_t next = now;
    const bool up = in.Repeat(Key::Up), down = in.Repeat(Key::Down), left = in.Repeat(Key::Left), right = in.Repeat(Key::Right);
    if (now == kChange) {
        if (right) next = kBack;
    } else if (now == kBack) {
        if (left) next = kChange;
        else if (right) next = std::clamp(s.bar_from, 0, kLast);
    } else {
        const bool wrap = canary != "wrap";
        if (up) next = now == 0 ? (wrap ? kLast : kBack) : now - 1;
        else if (down) next = now == kLast ? (wrap ? 0 : kBack) : now + 1;
        else if (left && canary != "left") next = kBack, s.bar_from = now;
    }
    if (next != now) {
        game.PlayUi(audio::UiSound::Select);
        s.bar = next >= kChange ? next : 0;
        if (next < kChange) menucls::SetI32(m, 0xbac, 0x33 + next);
        std::printf("menu: top hand %d -> %d\n", now, next);  // (block t100's check)
        return;
    }
    if (in.Pressed(Key::Confirm)) {
        std::printf("menu: top pick %d\n", now);  // (the replays' check of which command they reach: T26's one column)
        menucls::SetI32(m, 0xba8, now == kChange ? 0x187 : now == kBack ? 0x186 : 0x33 + now);
        if (now == kChange) looks::Change(game.assets());  // (T73: the choice kept in config.ini menu_job_looks)
    }
    else if (in.Pressed(Key::Select)) std::printf("menu: top pick %d\n", 10), menucls::SetI32(m, 0xba8, 0x187), looks::Change(game.assets());
    else if (in.Pressed(Key::Start) || in.Pressed(Key::Cancel)) menucls::SetI32(m, 0xba8, 0x186);
}

// The formation (MenuClass::FormationFunc, VERIFIED: +0x24 the place under the hand, +0x28 the first pick, sub mode +0x40). The pad's d-pad
// is a touch over a place (+0xbac = 0x4e20 + place: FormationFunc's own hover), the verified Up / Down / Left / Right not fed that tick;
// Confirm taps the place under the hand (the widget FormationFunc reads: first pick, then swap / same place = row change).
// - T98 (Milestone 183, the top page's Row: no page of its own, drawn on the top page): Up / Down step the members the party window draws
//   (every member: five or fewer here, wrapping); Left / Right stay the verified row keys (front / back of the member under the hand).
// - T116 / T75's ALSO (Milestone 183, an event's PARTY_EDIT): two columns of five rows -- left places 0..4 (the active party), right 5..7 (the
//   reserve; its rows 4 and 5 drawn empty) --, Up / Down within the column (wrapping over the column's places), Left / Right to the other
//   column at the same row (the right's last place below its third row).
// - T120 (Milestone 186, the user's rules; T116's bench limit DELETED: every move FormationFunc allows is allowed, the original's):
//   ONE PAGE, TWO DOORS -- the top page's Row with more than five members opens the same two-column page (TwoColumnForm; the count read at
//   each opening); the airship deck's PARTY_EDIT opens it with the hand on the hero talked to (form_member_, the first tick: the page's
//   hover touch). (T127, Milestone 192: T120 (8)'s bench row lock DELETED -- a second A on the same bench member is the verified row
//   change, as the original's.) FFD_T116_CANARY=skip (Left / Right ignored); FFD_T120_CANARY=hand (the deck's hand left on place 0);
//   FFD_T127_CANARY=lock (the old lock put back: the bench's row refused -> block t127 must fail).
// PARITY: ENHANCEMENT the pad UI: the keys as the page's own touch picks (the VERIFIED FormationFunc decides)
void FieldMenu::PadFormKeys(GameCore &game) {
    static const std::string canary = [] { const char *c = std::getenv("FFD_T116_CANARY"); return std::string(c ? c : ""); }();
    static const std::string t120 = [] { const char *c = std::getenv("FFD_T120_CANARY"); return std::string(c ? c : ""); }();
    static const bool t127_lock = [] { const char *c = std::getenv("FFD_T127_CANARY"); return c && !std::strcmp(c, "lock"); }();
    PageSession &s = *pages_;
    PadInput &in = game.input();
    const int32_t at = Word(0x24);
    if (reach::On()) {  // (T121, M189: the place under the hand among the places the page walks)
        if (TwoColumnForm()) reach::List("form2", at, 8);
        else
            for (size_t i = 0; i < members_.size(); ++i)
                if (members_[i].slot == at) reach::List("form", static_cast<int32_t>(i), static_cast<int32_t>(members_.size()));
    }
    if (form_member_ >= 0) {  // (door B: the hand on the hero talked to)
        const int32_t member = std::exchange(form_member_, -1);
        for (const FieldMenuMember &x : members_)
            if (x.member == member && x.slot != at && t120 != "hand") {
                menucls::SetI32(s.menu.m, 0xbac, 0x4e20 + x.slot);
                s.list_pick = true;
                std::printf("menu: formation hand on %s (place %d)\n", x.name.c_str(), x.slot);
                return;
            }
    }
    if (in.Pressed(Key::Confirm)) {
        const int32_t first = Word(0x28);
        if (Word(0x40) == 1 && first == at && at >= 5 && t127_lock) {
            game.PlaySe(3);
            std::printf("menu: formation row of the bench place %d refused\n", at);
            return;
        }
        s.menu.widget[1] = {1, 0, at, 0};
        return;
    }
    if (in.Pressed(Key::Cancel)) return;
    const int dy = in.Repeat(Key::Up) ? -1 : in.Repeat(Key::Down) ? 1 : 0;
    const int dx = in.Repeat(Key::Left) ? -1 : in.Repeat(Key::Right) ? 1 : 0;
    int32_t to = at;
    if (!TwoColumnForm()) {
        if (dy == 0) return;  // (Left / Right: the verified row keys)
        const int n = static_cast<int>(members_.size());
        if (n <= 0) return;
        int k = -1;
        for (int i = 0; i < n; ++i)
            if (members_[static_cast<size_t>(i)].slot == at) k = i;
        to = members_[static_cast<size_t>(k < 0 ? (dy > 0 ? 0 : n - 1) : (k + dy + n) % n)].slot;
    } else {
        if (dy == 0 && (dx == 0 || canary == "skip")) {
            if (dx != 0) s.list_pick = true;  // (the canary: the key eaten, no move)
            return;
        }
        const bool right = at >= 5;
        if (dy != 0) to = right ? 5 + (at - 5 + dy + 3) % 3 : (at + dy + 5) % 5;
        else to = right ? (at - 5) : std::min(at, 2) + 5;  // (the same row on the other side; below the right's third row: its last)
    }
    s.list_pick = true;  // (the verified d-pad keys not fed this tick)
    if (to == at) return;
    menucls::SetI32(s.menu.m, 0xbac, 0x4e20 + to);
    game.PlaySe(1);  // (FormationFunc's own step plays SE 1)
    std::printf("menu: formation hand %d -> %d\n", at, to);
}

// T101 (Milestone 181): the top page's member pick (MenuSelectFunc's sub mode 1). The verified Up / Down step GetNextMemberPos over the
// party's eight slots (Mod 8, empty ones skipped) -- with more than five members Up on the first row went to slot 7 and Down on the fifth to
// slot 5, rows the page does not draw (T26's five): the hand was lost. The pad steps the DRAWN rows instead, wrapping (Up on the first ->
// the last, Down on the last -> the first), as a touch over the row (+0xbac = 0x4e20 + slot: the verified hover). FFD_T101_CANARY=1: the
// keys fed as before (block t101 must fail).
// PARITY: ENHANCEMENT the pad UI: the keys as the page's own touch picks (the VERIFIED MenuSelectFunc decides)
// The same for the target pickers drawn in the party window (T26Targets: the first five members) -- Item's (sub mode 5, +0x30) and
// Magic's (sub mode 2, +0x30), "one" target only: the touch on the member's row (+0xba8 = 0x4e20 + slot, the verified ItemFunc / MagicFunc
// select it and play their sound). `hover`: the top page's +0xbac hover; else the +0xba8 pick.
// PARITY: ENHANCEMENT the pad UI: the keys as the page's own touch picks (the VERIFIED MenuSelectFunc / ItemFunc / MagicFunc decide)
void FieldMenu::PadMemberKeys(GameCore &game, int32_t cur, bool hover) {
    static const bool canary = [] { const char *c = std::getenv("FFD_T101_CANARY"); return c && *c == '1'; }();
    PageSession &s = *pages_;
    PadInput &in = game.input();
    const int d = in.Repeat(Key::Up) ? -1 : in.Repeat(Key::Down) ? 1 : 0;
    // T120 (4) / (5) (Milestone 186): every member of the party table (places 0..7), the party window scrolling (T26Party);
    // FFD_T120_CANARY=cap: the first five only (block party8 fails)
    static const bool cap = [] { const char *c = std::getenv("FFD_T120_CANARY"); return c && std::string(c) == "cap"; }();
    const int n = cap ? std::min(static_cast<int>(members_.size()), 5) : static_cast<int>(members_.size());
    if (reach::On())  // (T121, M189: the member under the hand among the n the pad walks)
        for (int i = 0; i < n; ++i)
            if (members_[static_cast<size_t>(i)].slot == cur) reach::List(hover ? "member" : "target", i, n);
    if (canary || d == 0 || in.Pressed(Key::Confirm) || in.Pressed(Key::Cancel)) return;
    if (n <= 0) return;
    int at = -1;
    for (int i = 0; i < n; ++i)
        if (members_[static_cast<size_t>(i)].slot == cur) at = i;
    const int to = at < 0 ? (d > 0 ? 0 : n - 1) : (at + d + n) % n;
    const int32_t slot = members_[static_cast<size_t>(to)].slot;
    s.list_pick = true;  // (the verified Up / Down not fed this tick)
    if (to == at) return;  // (one member: no move, as the verified step)
    menucls::SetI32(s.menu.m, hover ? 0xbac : 0xba8, 0x4e20 + slot);
    // T74 (Milestone 184): the hover on the top page plays the cursor sound (SE 1: MenuSelectFunc's own touch sound); the target pickers'
    // pick (+0xba8) gets ItemFunc's / MagicFunc's own sound from the verified code. FFD_T74_CANARY=1: silent (tools/pad_crawl.py fails).
    static const bool t74_canary = [] { const char *c = std::getenv("FFD_T74_CANARY"); return c && *c == '1'; }();
    if (hover && !t74_canary) game.PlaySe(1);
    std::printf("menu: %s pick %d -> %d (slot %d)\n", hover ? "member" : "target", at, to, slot);
}

// The item page's touch picks from the pad. False: the key only moved the item being held.
// PARITY: ENHANCEMENT the pad UI: the keys as the pages' own touch picks (the VERIFIED page functions decide)
bool FieldMenu::PadItemKeys(GameCore &game) {
    PageSession &s = *pages_;
    menucls::Image &m = s.menu.m;
    PadInput &in = game.input();
    const int32_t sub = menucls::I32(m, 0x40);
    // T103 (Milestone 181): the page opens with the hand on its commands -- Use, Discard, Sort (the verified ItemFunc's tabs 0x93 / 0x95 /
    // 0x94 as touch picks): Up / Down (wrapping) choose, Confirm on Use / Discard puts the hand on the list with that tab (the verified
    // Use / Discard flows: IsItemSelect, IsItemDelete's refusal of the story items), on Sort runs the verified SortItem (sub mode 12; the
    // next tick back to the list's state, the hand stays on Sort); Cancel goes back to the top page (the Back touch 0x186). On the list,
    // Cancel puts the hand back on the commands. FFD_T103_CANARY=list: the page opens on the list as before (block t103 fails).
    static const bool t103_list = [] { const char *c = std::getenv("FFD_T103_CANARY"); return c && std::string(c) == "list"; }();
    if (!std::exchange(s.item_seen, true) && sub == 0 && !t103_list) {
        s.item_cmds = true;
        s.item_cmd = 0;
        std::printf("menu: item commands open\n");
    }
    if (s.item_pending && sub == 0) {  // (picked while the sorted list's message showed)
        menucls::SetI32(m, 0xba8, std::exchange(s.item_pending, 0));
        if (menucls::I32(m, 0xba8) != 0x186) s.item_cmds = false;
        s.keys_off = true;
        return true;
    }
    if (s.item_cmds && (sub == 0 || sub == 12)) {
        reach::List("itemcmd", s.item_cmd, 3);  // (T121, M189)
        static constexpr int32_t kTab[3] = {kTabUse, kTabDiscard, kTabSort};
        static const char *const kName[3] = {"Use", "Discard", "Sort"};
        const int d = in.Repeat(Key::Up) ? -1 : in.Repeat(Key::Down) ? 1 : 0;
        if (d != 0) {
            s.item_cmd = (s.item_cmd + d + 3) % 3;
            game.PlayUi(audio::UiSound::Select);
            std::printf("menu: item command %s\n", kName[s.item_cmd]);
            return false;
        }
        const bool pick = in.Pressed(Key::Confirm), back = in.Pressed(Key::Cancel);
        if (!pick && !back) return false;
        const int32_t touch = back ? 0x186 : kTab[s.item_cmd];
        if (pick) std::printf("menu: item command %s picked\n", kName[s.item_cmd]);
        s.keys_off = true;
        if (sub == 12 && touch != kTabSort) {  // (ItemFunc's sub mode 12 -- "Organized ..." -- ends on a touch: back to the list first)
            s.menu.touch10 = 1;
            s.item_pending = touch;
            return true;
        }
        menucls::SetI32(m, 0xba8, touch);
        if (touch == kTabUse || touch == kTabDiscard) s.item_cmds = false;
        return true;
    }
    if (sub == 0 && !s.holding && in.Pressed(Key::Cancel) && !t103_list) {
        s.item_cmds = true;
        s.item_cmd = menucls::I32(m, 0x2bc) == 2 ? 1 : 0;
        game.PlayUi(audio::UiSound::Select);
        std::printf("menu: item commands (back from the list)\n");
        return false;
    }
    if (sub == 1 && s.holding) {
        const int32_t rows = menucls::I32(m, 0x2c8), src = menucls::I32(m, 0x2c);
        const padlist::Dir d = padlist::DirOf(in.Repeat(Key::Up), in.Repeat(Key::Down), in.Repeat(Key::Left), in.Repeat(Key::Right));
        const int32_t to = padlist::Step(s.drop, rows, 2, d);
        padlist::Log("item-held", d, rows, 2, s.drop, to);
        if (to != s.drop) {
            s.drop = to;
            game.PlayUi(audio::UiSound::Select);
        }
        const bool put = in.Pressed(Key::Confirm) || in.Pressed(pad::KeyOf(pad::Act::ItemMove)), back = in.Pressed(Key::Cancel);
        if (!put && !back) return false;
        menucls::SetI32(m, 0xbb8, kTouchRow + (put ? s.drop : src));
        s.holding = false;
        if (put && s.drop != src) std::printf("menu: item moved from place %d to %d\n", src, s.drop);
        return true;
    }
    if (sub == 0) {
        const auto filled = [&s](int32_t i) { return i >= 0 && i < ability::kMaxItems && s.g->item_order[static_cast<size_t>(i)] != 0; };
        PadListKeys(game, "item", menucls::I32(m, 0x28), menucls::I32(m, 0x2c8), 2, filled);
        if (in.Pressed(Key::Select)) menucls::SetI32(m, 0xba8, kTabSort);
        else if (in.Pressed(Key::Start)) menucls::SetI32(m, 0xba8, menucls::I32(m, 0x2bc) == 2 ? kTabUse : kTabDiscard);
        else if (in.Pressed(pad::KeyOf(pad::Act::ItemMove))) {  // (T5 (e), Milestone 152: X / Square; R was the move before)
            s.drop = menucls::I32(m, 0x28);
            menucls::SetI32(m, 0xba4, kTouchRow + s.drop);
            menucls::SetI32(m, 0xbb4, 0x1e);  // (held for 30 ticks)
            s.holding = true;
        }
    } else if (sub == 5 && m[0x2c4] == 0) {  // (T101: the target, "one")
        PadMemberKeys(game, menucls::I32(m, 0x30), false);
    } else if (sub == 12) {
        if (in.Pressed(Key::Select)) menucls::SetI32(m, 0xba8, kTabSort);
    } else if (sub == 6) {  // the memory edit: - / + of the stat under the cursor
        const int32_t row = menucls::I32(m, 0x30);
        const int d = in.Repeat(Key::Left) ? 0 : in.Repeat(Key::Right) ? 1 : -1;
        if (d >= 0 && row < 5) menucls::SetI32(m, 0xbb0, kTouchRow + 2 * row + d);
    }
    return true;
}

// The world map's widgets from the pad: w[0] the two lists' tabs, w[1] the list (2: the row +0x48).
// PARITY: ENHANCEMENT the pad UI: the keys as the pages' own touch picks (the VERIFIED page functions decide)
// T72 (a) (Milestone 184, ENHANCEMENT): the place list and the Back button are one loop -- Down on the last place puts the hand on Back,
// Down on Back on the first place (the list at its top); Up the same backwards (the first place -> Back -> the last). Confirm on Back is
// the Back widget's tap (w[1] = 1: the verified ExecWorldMap closes the page) with the cancel key's SE 1. FFD_T72_CANARY=skip: the old
// wrap past Back (tools/pad_crawl.py's world map check fails).
void FieldMenu::PadWorldKeys(GameCore &game) {
    static const bool t72_skip = [] { const char *c = std::getenv("FFD_T72_CANARY"); return c && std::string(c) == "skip"; }();
    menucls::WorldMap &w = pages_->world;
    PageSession &s = *pages_;
    PadInput &in = game.input();
    w.w[0] = w.w[1] = {};
    const int32_t n = static_cast<int32_t>(w.rows.size());
    const int32_t d = in.Repeat(Key::Up) ? -1 : in.Repeat(Key::Down) ? 1 : 0;
    reach::List(w.tab == 0 ? "world0" : "world1", s.world_back ? n : w.lf8, n + 1);  // (T121, M189: the places, then Back)
    const bool zoom = in.Pressed(Key::Confirm);
    if (in.Pressed(Key::L) || in.Pressed(Key::R)) {
        w.w[0] = {1, w.tab == 0 ? 2 : 1, 0, 0};
        s.world_back = false, s.world_top = 0;
        game.PlayUi(audio::UiSound::Select);
        return;
    }
    if (s.world_back) {
        if (zoom) {
            w.w[1] = {1, 1, 0, 0};
            game.PlaySe(1);
            std::printf("menu: world map back\n");
        } else if (d != 0 && n > 0) {
            s.world_back = false;
            w.lf8 = d > 0 ? 0 : n - 1;
            w.w[1] = {1, 2, w.lf8, 0};
            game.PlayUi(audio::UiSound::Select);
            std::printf("menu: world map place %d\n", w.lf8);
        }
        return;
    }
    if (n > 0 && d != 0 && !t72_skip && ((d > 0 && w.lf8 == n - 1) || (d < 0 && w.lf8 == 0))) {
        s.world_back = true;
        game.PlayUi(audio::UiSound::Select);
        std::printf("menu: world map hand on Back\n");
        return;
    }
    if (n > 0 && (d != 0 || (zoom && w.lf8 >= 0))) {
        w.lf8 = w.lf8 < 0 ? 0 : (w.lf8 + d + n) % n;
        w.w[1] = {1, 2, w.lf8, 0};
        game.PlayUi(audio::UiSound::Select);
        if (d != 0) std::printf("menu: world map place %d: %s\n", w.lf8, place_name_ ? place_name_(w.places[static_cast<size_t>(
                                                                     w.rows[static_cast<size_t>(w.lf8)])].message).c_str() : "?");
    }
    if (zoom) {
        const float z = w.zoom[0] < 1.5f ? 2.f : w.zoom[0] < 3.f ? 3.5f : 1.f;
        w.zoom[0] = w.zoom[1] = z;
    }
}

}  // namespace ffd::game
