// field_menu_pages.cpp -- the live menu: one session of the verified MenuClass from MenuInit to MenuEnd (game/menu_class.cpp and
// its pages) on a MenuClass image and a GameClass image of the live records (BattleSystem::MenuState). MenuFunc runs once a
// tick and switches the pages itself (UpdateMode -> InitMenuMode): the top page and its member pick (MenuSelectFunc), Job,
// Ability, Item, Magic/Skills, Equipment, Status, the formation (FormationFunc), Config, Quick Save, Save; the script's formation,
// shop, name input, help and world map open on their own page. After every tick the records, the bag, the gil and the party go
// back to the live game. The pad stands for the touch picks the pages read (PadKeys, field_menu_more.cpp).
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: GLUE MenuClass host for the live menu (MenuFunc and every page VERIFIED: emu_menu, emu_page, emu_flow); the
// drawing: field_menu.cpp, field_menu_view.cpp, field_menu_view_pages.cpp, field_menu_name.cpp.

#include <cstdlib>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <set>
#include <utility>

#include "audio/sound_system.h"
#include "game/all_jobs.h"
#include "game/field_party.h"
#include "game/battle_core.h"
#include "game/field_menu.h"
#include "game/field_menu_session.h"
#include "game/field_script.h"
#include "game/game_rand.h"
#include "game/game_run.h"
#include "game/menu_class.h"
#include "game/lang.h"
#include "game/menu_draw.h"
#include "game/pad_list.h"
#include "game/pad_reach.h"
#include "game/menu_flow.h"
#include "game/save_bin.h"
#include "game/text_host.h"
#include "game/text_parse.h"

namespace ffd::game {

namespace {

using platform::Key;

// STEP 4 (Milestone 167): FFD_MENU_OPS=1 logs each menu action as one "menuop:" line (tools/step4_menus.py replays them on the original:
// tools/parity/ability_expect.py); FFD_MENU_FN_CANARY=<name> takes that menu function out (the check must fail).
// PARITY: ENHANCEMENT test log (observer)
bool MenuOps() {
    static const bool on = std::getenv("FFD_MENU_OPS") != nullptr;
    return on;
}
// PARITY: ENHANCEMENT test canary switch
bool MenuFnCanary(const char *name) {
    static const char *const v = std::getenv("FFD_MENU_FN_CANARY");
    return v && std::strcmp(v, name) == 0;
}
// T38 (Milestone 169): the menu's Quick Save keeps the game going (config.ini quick_save_keep, default on; FFD_ORIGINAL=1 clears it).
// FFD_T38_CANARY=ignored: the setting ignored (the quick save goes to the title: block t38 must fail).
// PARITY: ENHANCEMENT the port's setting
bool QuickSaveKeeps(GameCore &game) {
    static const bool canary = std::getenv("FFD_T38_CANARY") != nullptr;
    return game.assets().settings.quick_save_keep && !canary;
}

constexpr int kScale = 2;
constexpr float kRowH = 26.f;
constexpr int kListRows = 8;
constexpr int kItemListRows = 11;  // T103 (Milestone 181): the Item page's bag down to the bottom margin
const char *const kSlotNames[fs::kEquipSlots] = {"R.Hand", "L.Hand", "Head", "Body", "Accessory"};
const render::Color kWhite{1.f, 1.f, 1.f, 1.f};
const render::Color kShadow{0.f, 0.f, 0.f, 0.6f};
const render::Color kGrey{0.62f, 0.64f, 0.72f, 1.f};

}  // namespace

// PARITY: GLUE-ADAPTER the widget layer's calls (CLAUDE.md UI: not ported)
bool PresentationCall(menucls::Fn f) {
    switch (f) {
        case menucls::kReserveSoft: case menucls::kResetWidget: case menucls::kMoveWidget: case menucls::kWidgetUpdate:
        case menucls::kAnmExec: case menucls::kSetAnimeID: case menucls::kInitMenuItemCtrl: case menucls::kMoveSlide:
        case menucls::kChangeCurrentMember:  // (a swipe over the member: 0, none)
        case menucls::kSetRemainDialog: case menucls::kAddWidget: case menucls::kGetLayoutDataParam:
        case menucls::kGetItem:  // (the touch targets' entries)
        // The Android pictures and models (the port draws its own), the allocator's lists.
        case menucls::kReadMenuImageAll: case menucls::kDisposeImage: case menucls::kReadPlayerJobModel:
        case menucls::kSetParentData: case menucls::kAnmInitialize: case menucls::kAnmRelease:
        case menucls::kSetMemoryListType: case menucls::kResetMemoryListType:
        // The widget objects' life, SetFixScreen, the world map's widgets (PadWorldKeys stands for them).
        case menucls::kWidgetFinalize: case menucls::kWidgetDtor: case menucls::kDelete: case menucls::kWidgetCtor:
        case menucls::kWidgetInitialize: case menucls::kSetFixScreen: case menucls::kIsReserveTrack:
        case menucls::kSetBGMVolume: case menucls::kSetSEVolume:  // (ConfigScreen::ApplySettings)
        case menucls::kResetActiveItem: case menucls::kSyncScroll: case menucls::kCalcTouchMove:  // (no finger on a row)
        case menucls::kReleaseMemoryList:
            return true;
        default: return f >= menucls::kUpdateWidgetId && f <= menucls::kReadWorldImage;
    }
}
// PARITY: GLUE-ADAPTER
int32_t UnhandledCall(const char *host, menucls::Fn f) {
    static std::set<int32_t> seen;
    if (!PresentationCall(f) && seen.insert(f).second) std::printf("menu host: unhandled call %d (%s)\n", f, host);
    return 0;
}

// PARITY: GLUE-ADAPTER pad -> GameClass key masks
bool MenuPad(PadInput &in, int32_t mask, bool repeat) {
    const auto k = [&in, repeat](Key key) { return repeat ? in.Repeat(key) : in.Pressed(key); };
    return ((mask & 0x100000) && k(Key::Confirm)) || ((mask & 0x20000) && k(Key::Up)) ||
           ((mask & 0x80000) && k(Key::Down)) || ((mask & 0x10000) && k(Key::Left)) ||
           ((mask & 0x40000) && k(Key::Right)) || ((mask & 0x400000) && k(Key::Cancel)) ||
           ((mask & 0x200000) && k(Key::Menu)) || ((mask & 0x82) == 0x82 && k(Key::L)) ||
           ((mask & 0x208) == 0x208 && k(Key::R));
}

// PARITY: ENHANCEMENT test switch (T152, Milestone 213; block t152)
bool T152Canary(const char *what) {
    static const char *const c = std::getenv("FFD_T152_CANARY");
    return c && !std::strcmp(c, what);
}

// PARITY: ENHANCEMENT the port's list sizes (field_menu.h)
int32_t ShopRows(bool selling) {
    if (T152Canary("lone")) return 6;
    if (T152Canary("old")) return selling ? 7 : 6;
    return selling ? 9 : 10;
}

namespace {

// The columns the Magic page draws its spells in (GameClass+0x17650).
// PARITY: ENHANCEMENT the port's list sizes
int32_t SpellColumns(const ability::GameState &g) { return ability::S32(g.list.data()) == 3 ? 3 : 2; }

// ResetWidget's list words for the port's lists: +0xbf4 the row's height, +0xbf8 the view's, +0xbfc the columns.
// PARITY: ENHANCEMENT the port's list sizes
void LayoutWords(menucls::Image &m, int32_t list_cols) {
    const int32_t page = menucls::I32(m, 0x10);
    menucls::SetI32(m, 0xbf4, static_cast<int32_t>(kRowH));
    // (T76, Milestone 181: the Equipment list's view 8 rows -- the rows DrawEquip draws since THE T26 STYLE; at 9 the hand on the ninth
    //  row, reached by a held Down, was not drawn. FFD_T76_CANARY=1: 9 again -> block t76 fails)
    static const bool t76_canary = [] { const char *c = std::getenv("FFD_T76_CANARY"); return c && *c == '1'; }();
    // (T152: the shop's lists fill their box, field_menu_view_pages.cpp; selling = sub mode 6..8, set before its ResetWidget)
    const bool selling = page == 13 && menucls::I32(m, 0x40) >= 6 && menucls::I32(m, 0x40) <= 8;
    menucls::SetI32(m, 0xbf8, static_cast<int32_t>(kRowH) * (page == 5 ? (t76_canary ? 9 : 8) : page == 13 ? ShopRows(selling) : page == 3 ? kItemListRows : kListRows));
    // (T103, Milestone 181: the Item page's bag 11 rows -- its window down to the bottom margin, no Back button)
    menucls::SetI32(m, 0xbfc, page == 4 && padlist::Canary() != 1 ? list_cols : page == 3 || page == 4 || page == 13 ? 2 : 1);
}

// PARITY: ENHANCEMENT test switch (Milestone 158, T40) FFD_T40_CANARY=1: the pad confirms on the empty job list again (block t40's canary).
static bool T40Canary() {
    static const bool on = [] { const char *e = std::getenv("FFD_T40_CANARY"); return e && *e == '1'; }();
    return on;
}

// Milestone 165, T33 (f) (3) (4): the Magic page's spell list as MakeList_Mgc left it -- the member, the command, the columns, each row's
// spell id and its "castable" bit (the list's +0x1856c bits) -- once per new list, for tools/t33_magic.py (the original's list:
// tools/parity/magic_list_expect.py).
// PARITY: ENHANCEMENT log line
void LogMagicList(const ability::GameState &g, const menucls::Menu &mn, int32_t member, int32_t command) {
    static std::string last;
    std::string cmds;
    for (int32_t k = 0; k < mn.cmd_count && k < 64; ++k) cmds += " " + std::to_string(mn.cmd_list[static_cast<size_t>(k)]);
    const uint8_t *l = g.list.data();
    const int32_t cols = ability::S32(l), n = ability::S32(l + 4);
    std::string ids;
    for (int32_t k = 0; k < n && k < 64; ++k) {
        const uint32_t w = static_cast<uint32_t>(ability::S32(l + (0x1856c - ability::GameState::kListBase) + 4 * static_cast<uint32_t>(k >> 5)));
        ids += " " + std::to_string(g.ListItem(k)) + ":" + std::to_string((w >> (k & 31)) & 1);
    }
    char line[1024];
    std::snprintf(line, sizeof line, "menu: Magic list: member %d commands [%s ] command %d cols %d (%d rows) mode %d tp %d [%s ]\n",
                  member, cmds.c_str(), command, cols, n, g.menu_mode, g.teleport_enabled ? 1 : 0, ids.c_str());
    if (last == line) return;
    last = line;
    std::fputs(line, stdout);
}

// PARITY: GLUE-ADAPTER MenuClass host for the live pages (widgets / touch / the member models / the dialog widget are not
// ported; the page functions and their GameClass callees run the verified ports)
struct LivePageHost final : menucls::Host {
    GameCore *game = nullptr;
    std::pair<int32_t, int32_t> *t127_reset_ = nullptr;  // (T127's canary: the members a swap moved this step)
    PageSession *s = nullptr;
    menucls::Ctx *c = nullptr;
    const alljobs::PartyMagic *party_magic = nullptr;        // (T185) every party's learnt list
    menucls::WorldHost *world = nullptr;                     // the field (the world map page)
    std::function<bool(std::string *)> save_suspend;         // GameClass::SaveSuspendData
    bool save_enabled = false;                               // FieldClass::IsSaveEnabled
    bool list_pick = false;                                  // the d-pad is the list's touch pick this tick (PadListKeys)
    bool picks = false;                                      // the top page: its pad keys are picks (PadTopKeys)
    std::function<void(int32_t, int32_t)> swap;              // FieldClass::SwapPartyMember on the live party
    // The keys: L + R, the buttons, the d-pad (MenuPad). The top page's Select is its Change button, Menu goes back there.
    bool KeyOn(int32_t mask, bool repeat) const {
        const int32_t page = menucls::I32(c->menu.m, 0x10);
        if (page == 0 && (mask & 0x200000)) return game->input().Pressed(Key::Select) && !picks;
        if (page == 0 && (mask & 0x400000) && game->input().Pressed(Key::Menu)) return true;
        if (picks) return false;
        if (list_pick) mask &= ~0xf0000;
        // (Milestone 152, THE T26 STYLE: the Job page's jobs are drawn as one list, the verified 4 / 4 / 5 grid read row by row; Up / Down
        // step it as the grid's Left / Right do -- the previous / next job --, Left / Right still do. ENHANCEMENT: the pad's keys only.)
        // (Milestone 158, T40: the original's JobFunc picks the list's row 0 on Confirm with no length check -- emu_menu's directed
        // job_empty cases --; its touch UI had no row to tap on an EMPTY list, the pad's Confirm did: the placeholder job 0
        // "Debugger" was previewed and set. The pad never confirms a row that is not in the list: the denied sound instead.
        // ENHANCEMENT: the pad's keys only; FFD_T40_CANARY=1 = the old feed.)
        if (page == 1 && (mask & 0x100020) && menucls::I32(c->menu.m, 0x3c0) <= 0 && !T40Canary()) {
            const int32_t sub = menucls::I32(c->menu.m, 0x40);
            if ((sub == 1 || sub == 2) && game->input().Pressed(Key::Confirm)) {
                if (!repeat && sub == 1) {
                    game->PlaySe(3);
                    std::printf("menu: Job list empty: Confirm refused\n");
                }
                mask &= ~0x100020;
                if (!mask) return false;
            }
        }
        if (page == 1 && menucls::I32(c->menu.m, 0x40) == 1) {
            PadInput &in = game->input();
            const auto k = [&in, repeat](Key key) { return repeat ? in.Repeat(key) : in.Pressed(key); };
            if (mask & 0xa0000) return false;
            if ((mask & 0x10000) && k(Key::Up)) return true;
            if ((mask & 0x40000) && k(Key::Down)) return true;
        }
        return MenuPad(game->input(), mask, repeat);
    }
    bool Valid(int32_t id) const { return id >= 0 && id < ability::kRosterSize; }
    ability::MemberImage &Rec(int32_t id) { return s->g->roster[static_cast<size_t>(id)]; }
    int parent_sets = 0;  // (T150: SetParentData calls this tick)
    bool AllJobs() const { return game->assets().settings.all_jobs; }
    int32_t Call(menucls::Fn f, std::initializer_list<int32_t> args) override {
        const int32_t a0 = args.size() ? *args.begin() : 0;
        const auto arg = [&args](size_t i) { return args.size() > i ? *(args.begin() + i) : 0; };
        ability::GameState &g = *s->g;
        switch (f) {
            case menucls::kKeyTrigger:
            case menucls::kKeyRepeat: {
                const bool on = KeyOn(a0, f == menucls::kKeyRepeat);
                if (on) reach::KeyHit(menucls::I32(c->menu.m, 0x10), a0);  // (T121's log, M189)
                return on;
            }
            case menucls::kRand: return GameRand(a0);
            case menucls::kReserveSE:
            case menucls::kReserveSE2:
                if (a0 == 3) s->failed = true;
                if (f == menucls::kReserveSE) game->PlaySe(a0);
                else game->PlaySe2(a0);
                return 0;
            // The page dispatch (MenuFunc) and the page entry (UpdateMode).
            // T150 (Milestone 212, ENHANCEMENT behind settings.all_jobs; game/all_jobs.h): the verified page setup (InitMenuMode: the Job
            // page's CreateJobList, the Magic page's CreateMemberMenuCommand), CreateJobList and CreateMemberMenuCommand run with the main
            // members' side masks widened (both sides); JobFunc's own CreateJobList calls (another member, L / R) are its direct calls: when
            // one ran (SetParentData, CreateJobList's last call), the list is made again widened, as the same call would have made it.
            case menucls::kInitMenuMode: {
                int32_t r = 0;
                {
                    const alljobs::Widen w(g, AllJobs());
                    r = menucls::InitMenuMode(*c, a0, arg(1) != 0, arg(2) != 0);
                }
                if (AllJobs())  // T157 (Milestone 218, ENHANCEMENT): the Job page's ChangeJob runs in here; the story's named skills come with it
                    for (const alljobs::Starter &x : alljobs::MissingStarters(g, *party_magic)) {  // (after Widen: it asks the members' own sides)
                        if (ability::IsMagicLearn(g, g.roster[static_cast<size_t>(x.member)], x.skill)) continue;  // (T185: the party in play has it)
                        btl::LearnMagicIdx(g, x.member, x.skill);
                        alljobs::LogStarter("job", x);
                    }
                return r;
            }
            case menucls::kJobFunc: {
                const int before = parent_sets;
                const int32_t r = menucls::JobFunc(*c);
                if (parent_sets != before && AllJobs()) {
                    const alljobs::Widen w(g, true);
                    const int32_t d = party::GetPartyMemberData(party::Table{&g.party, g.party_slots.data(), nullptr},
                                                                menucls::I32(c->menu.m, 0x38));
                    if (d >= 0) menucls::CreateJobList(*c, d);
                }
                return r;
            }
            case menucls::kSetParentData: ++parent_sets; return 0;  // (the job models' parent: presentation; T150 counts it)
            case menucls::kAbilityFunc: return menucls::AbilityFunc(*c);
            case menucls::kMagicFunc: return menucls::MagicFunc(*c);
            case menucls::kEquipFunc: menucls::EquipFunc(*c); return 0;
            case menucls::kCreateJobList: {
                const alljobs::Widen w(g, AllJobs());  // (T150)
                menucls::CreateJobList(*c, a0);
                return 0;
            }
            case menucls::kChangeJob: return menucls::ChangeJob(*c, a0, arg(1));
            case menucls::kCreateSelectAbilityList: menucls::CreateSelectAbilityList(*c, a0); return 0;
            case menucls::kCreateMemberMenuCommand: {
                const alljobs::Widen w(g, AllJobs());  // (T150)
                menucls::CreateMemberMenuCommand(*c, a0);
                return 0;
            }
            case menucls::kSetEquipStrong:
                if (MenuOps()) std::printf("menuop: S%d\n", a0), s->op_logged = true;
                return menucls::SetEquipStrong(*c, a0);
            case menucls::kIsEquip:  // (the shop asks for every member and row each tick: without the log line)
                return menucls::I32(c->menu.m, 0x10) == 13 ? btl::MenuIsEquip(g, a0, arg(1), arg(2), arg(3) != 0)
                                                          : menucls::IsEquipChecked(*c, a0, arg(1), arg(2), arg(3) != 0);
            case menucls::kGetNextMemberPos: return menucls::GetNextMemberPos(g, a0, arg(1));
            case menucls::kMakeListMgc: {
                if (!Valid(a0)) return 0;
                const int n = ability::MakeList_Mgc(g, Rec(a0), arg(1), arg(2) != 0);
                // (Milestone 165 canary, FFD_MAGIC_CANARY=1: every spell shown grey, as a broken "castable" check would -- t33_magic.py must fail)
                static const bool canary = std::getenv("FFD_MAGIC_CANARY") != nullptr;
                if (canary) std::memset(g.list.data() + (0x1856c - ability::GameState::kListBase), 0, 0x50);
                // (Milestone 217 canary, FFD_T154_CANARY=droprow: an other-side job's list loses its last row -- tools/t154_jobs.py must fail)
                static const bool drop = std::getenv("FFD_T154_CANARY") != nullptr;
                if (drop && alljobs::OtherSide(g, Rec(a0).data()) && ability::S32(g.list.data() + 4) > 0) {
                    const int32_t rows = ability::S32(g.list.data() + 4) - 1;
                    std::memcpy(g.list.data() + 4, &rows, 4);
                }
                LogMagicList(g, c->menu, a0, arg(1));
                return n;
            }
            case menucls::kSetJobStatus:
                if (Valid(a0)) ability::SetJobStatus(g, Rec(a0), arg(1) != 0);
                return 0;
            case menucls::kSetMemberEquipStatus:
            case menucls::kSetMemberEquipStatusId:
                if (Valid(a0)) ability::SetMemberEquipStatus(g, Rec(a0));
                return 0;
            case menucls::kCalcViewAtc: return Valid(a0) ? ability::CalcViewAtc(Rec(a0)) : 0;
            case menucls::kStartDialog: {
                // GameClass::GetSystemMessage (VERIFIED) on the session's user values: "Really discard <ite<usv15>>?"
                LiveTextHost tags;
                tags.game = game;
                tags.user_value = [this](int32_t i) { return i >= 0 && i < 16 ? s->user[static_cast<size_t>(i)] : 0; };
                // T38 (Milestone 169, ENHANCEMENT behind settings.quick_save_keep): the quick save's "saved" message 0x28 ("Continue playing
                // with the "Resume" command." -- it speaks of the title) becomes the normal Save's "Save complete." (54), existing text only.
                const int32_t id = s->in_suspend && a0 == 0x28 && QuickSaveKeeps(*game) ? 54 : a0;
                std::string text = text::GetSystemMessage(tags, menu::Msg(*game, id, "..."));
                // T112 (Milestone 190, ENHANCEMENT behind settings.quick_save_keep; FFD_ORIGINAL = the original's message): Quick Save's
                // question 0x27 (the original's "WARNING Selecting "Resume" ... will delete your quicksave data.") says what it overwrites:
                // the one suspend slot (save.bin slot 15) that the Autosave entry and Resume read. The File saves' message is not touched.
                // FFD_T112_CANARY=shared: the original's text stays -> block t38's check fails.
                static const bool t112_canary = std::getenv("FFD_T112_CANARY") != nullptr;
                if (s->in_suspend && a0 == 0x27 && QuickSaveKeeps(*game) && !t112_canary)
                    text = lang::Tr("This will save over the current auto save data. Continue anyway?");
                s->dialog.Start(*game, arg(1), text, arg(4) != 0);
                c->menu.g4def0 = 1;
                std::printf("menu: dialog %d: %s\n", id, text.c_str());
                if (a0 == 0x32) s->full_dialog = true;
                return 0;
            }
            case menucls::kSetUserValue:
                if (static_cast<uint32_t>(a0) < s->user.size()) s->user[static_cast<size_t>(a0)] = arg(1);
                return 0;
            case menucls::kGetSystemMessage: return 0;  // (kStartDialog names its message itself)
            case menucls::kGetDialogResult:
                // T158 (Milestone 218, ENHANCEMENT, a menu that no key leaves): Discard on a story item -- the verified IsItemDelete refuses it
                // (SE 3) without a question but answers true, and ItemFunc's sub mode 3 waits for the question's answer (0x3fe348): with no
                // dialog answered before (the word GameClass+0x4df10 still 0) for ever, in the original too. No dialog open and none answered
                // = "No": back to the list. FFD_T158_CANARY=wait: the original's wait -> block t158 fails.
                if (s->dialog.result() == 0 && !s->dialog.open() && menucls::I32(c->menu.m, 0x10) == 3 && menucls::I32(c->menu.m, 0x40) == 3) {
                    static const bool canary = [] { const char *e = std::getenv("FFD_T158_CANARY"); return e && !std::strcmp(e, "wait"); }();
                    if (!canary) {
                        std::printf("menu: a story item is not discarded\n");
                        return 0x65;
                    }
                }
                return s->dialog.result();
            case menucls::kSetDialogSelectSE: s->dialog.set_select_se(a0); return 0;
            case menucls::kCallItemEvent: s->event = a0; return 0;
            case menucls::kSelectMember: return menucls::SelectMember(*c, a0, arg(1));  // (StatusFunc's)
            case menucls::kCalcPlayerIconTapIndex: return -1;  // (no touch: no icon tap)
            case menucls::kReadPlayerJobModel: return -1;
            case menucls::kNew: return ++s->widgets;  // (MenuInit's three widgets and 24 animators: ids only)
            case menucls::kMalloc: return ++s->anms;
            // Milestone 109: the item page, Quick Save, Help and the world map.
            case menucls::kIsItemSelect: return menucls::IsItemSelect(*c, a0);
            case menucls::kIsItemDelete: return menucls::IsItemDelete(*c, a0, arg(1) != 0);
            case menucls::kCalcItemListSelectCount: menucls::CalcItemListSelectCount(*c); return 0;
            case menucls::kSortItem:
                if (MenuOps()) std::printf("menuop: O%d\n", c->menu.g21420), s->op_logged = true;
                if (MenuFnCanary("sort")) return 0;  // (FFD_MENU_FN_CANARY=sort: the menu function taken out; the STEP 4 check must fail)
                SortBag();
                return 0;
            case menucls::kIsSaveEnabled: return save_enabled;
            case menucls::kCreateMemoryList: menucls::CreateMemoryList(*c); return 0;
            case menucls::kUpdateMemoryParam: {
                if (MenuOps()) {  // (Milestone 168, STEP 4: J<place>:<count>:<the five values +0x870..>, ability_expect.py's UpdateMemoryParam)
                    const menucls::Image &mi = c->menu.m;
                    std::printf("menuop: J%d:%d", menucls::I32(mi, 0x28), menucls::I32(mi, 0x884));
                    for (size_t k = 0; k < 5; ++k) std::printf(":%d", menucls::I32(mi, 0x870 + 4 * k));
                    std::printf("\n");
                    s->op_logged = true;
                }
                menucls::UpdateMemoryParam(*c);
                return 0;
            }
            case menucls::kSetMemoryEditDialogConfirm: menucls::SetMemoryEditDialogConfirm(*c); return 0;
            case menucls::kGetMemory: return g.fixed_stats[static_cast<size_t>(a0) % 5];
            case menucls::kCheckMemory: return gmain::CheckMemory(g.fixed_stats.data(), a0 % 5);
            case menucls::kSetMemory: {  // GameClass::SetMemory (VERIFIED, game/field_script.cpp)
                fieldscript::Inventory inv{};
                inv.memory = g.fixed_stats;
                fieldscript::SetMemory(inv, a0 % 5, arg(1));
                g.fixed_stats = inv.memory;
                return 0;
            }
            case menucls::kSuspendFunc:  // (T38: the adapter's below see the calls of the verified SuspendFunc)
                s->in_suspend = true;
                menucls::SuspendFunc(*c);
                s->in_suspend = false;
                return 0;
            case menucls::kSaveSuspendData: {
                std::string why;
                const bool ok = save_suspend && save_suspend(&why);
                std::printf("menu: quick save%s%s\n", ok ? "d" : " failed: ", why.c_str());
                return ok ? 1 : 0;
            }
            case menucls::kLoadSaveInfo: return 0;  // (the save list: SaveStore reads save.bin again itself)
            case menucls::kReserveBGM:
                if (s->in_suspend && QuickSaveKeeps(*game)) return 0;  // (T38: the field's music plays on)
                if (a0 == 0) game->PlayBgm(0);
                return 0;
            case menucls::kSetWipe:
                // T38 (Milestone 169, ENHANCEMENT): after the quick save's message closes, SuspendFunc's state 2 asks for the title; with
                // settings.quick_save_keep the menu goes back to its top page instead (as after its "failed" message: +0x14 = 0), the
                // same map, music, party and place, no wipe. The suspend data written are the same bytes.
                if (s->in_suspend && a0 == 1 && QuickSaveKeeps(*game)) {
                    menucls::SetI32(c->menu.m, 0x14, 0);
                    menucls::SetI32(c->menu.m, 0x40, 0);
                    std::printf("menu: quick save, keep playing\n");
                    return 0;
                }
                s->to_title = a0 == 1;
                return 0;
            case menucls::kHelpFunc: return menucls::HelpFunc(*c);
            case menucls::kSetWorldMapParam:
                menucls::InitWorldMap(s->world);
                if (world) menucls::SetWorldMapParam(*c, *world, s->world);
                return 0;
            case menucls::kExecWorldMap: return world ? menucls::ExecWorldMap(*c, *world, s->world) : 1;
            case menucls::kWorldListSelect: s->world.lf8 = a0; return 0;  // (JobsMenuListControl::SetFirstSelectID)
            // Milestone 112: the top page, the formation, Equip, the shop, the name input.
            case menucls::kMenuSelectFunc: return menucls::MenuSelectFunc(*c);
            case menucls::kFormationFunc: menucls::FormationFunc(*c); return 0;
            case menucls::kNameInputFunc:
                s->named = menucls::NameInputFunc(*c);  // (the name is in the member's record)
                return s->named;
            case menucls::kConfigFunc: return 0;  // (ConfigScreen runs ConfigFunc on its own session: FieldMenu::Tick)
            case menucls::kShopBuySelect: return menucls::ShopFuncItemBuySelect(*c);
            case menucls::kShopBuyItem: return menucls::ShopFuncItemBuyItem(*c);
            case menucls::kShopBuyMagic: return menucls::ShopFuncItemBuyMagic(*c);
            case menucls::kShopSealSelect: return menucls::ShopFuncItemSealSelect(*c);
            case menucls::kShopSealItem: return menucls::ShopFuncItemSealItem(*c);
            case menucls::kShopSealComplete: return menucls::ShopFuncItemSealComplete(*c);
            case menucls::kShopItemDetailFunc: return menucls::ShopItemDetailFunc(*c, a0);  // (Menu: the Save key)
            case menucls::kStartSaveScene: s->save = true; return 0;
            case menucls::kResetWidget: LayoutWords(c->menu.m, SpellColumns(*s->g)); return 0;
            case menucls::kSwapPartyMember: {
                int32_t *p = &g.party_slots[static_cast<size_t>(g.party) * 8];
                const int32_t a = a0 & 7, b = arg(1) & 7;
                // (T127, Milestone 192: the verified FormationFunc reads both rows before this call and writes them back after it --
                // each member keeps its own row through a swap, the original's; FFD_T127_CANARY=reset undoes that after the step.)
                for (const int32_t k : {p[a], p[b]})  // (both rows become 0: party::SwapPartyMember, VERIFIED)
                    if (Valid(k)) std::memset(Rec(k).data() + 0x134, 0, 4);
                std::swap(p[a], p[b]);
                if (swap) swap(a, b);
                if (t127_reset_) *t127_reset_ = {p[a], p[b]};
                return 0;
            }
            case menucls::kTextStart: StartLetters(*s); return 0;
            case menucls::kTextUpdate: TickLetters(*game, *s); return 0;
            case menucls::kTextIsEnd: return s->letters.end;
            case menucls::kTextEnd: platform::SetTextInput(c->menu.text_input = false); return 0;
            // ChangeCurrentMember 0 (no swipe), MoveSlide / ResetWidget / ReserveSoft / SetAnimeID / the models
            // (presentation), SetRemainDialog.
            default: return UnhandledCall("page", f);
        }
    }
    // GameClass::SortItem (VERIFIED, game/field_script.cpp) on the session's bag (category GameClass+0x21420).
    void SortBag() {
        struct Items final : fieldscript::Host {
            const ability::GameState &g;
            explicit Items(const ability::GameState &x) : g(x) {}
            const uint8_t *Item(int32_t id) override { return g.t->items.data() + static_cast<size_t>(id) * 0x60; }
            int32_t Call(fieldscript::Fn, std::initializer_list<int32_t>) override { return 0; }  // (SortItem asks for items only)
            int32_t Var(int32_t) override { return 0; }
            uint8_t *Member(int32_t) override { return nullptr; }
            int32_t MemberCount() override { return 0; }
            party::Table Party() override { return {}; }
            const uint8_t *Levels() override { return nullptr; }
            int32_t CharaWord(int32_t, int32_t) override { return 0; }
            int32_t ChipImage(int32_t) override { return -1; }
        } h(*s->g);
        fieldscript::Inventory inv{};
        inv.count[0] = s->g->item_count;
        inv.order[0] = s->g->item_order;
        inv.sort_mode = c->menu.g21420;
        fieldscript::SortItem(h, inv, 0);
        s->g->item_count = inv.count[0];
        s->g->item_order = inv.order[0];
    }
    std::string InputText() override { return s->letters.text; }
    void Sprintf(const char *fmt, std::initializer_list<int32_t> ints) override {
        if (std::strncmp(fmt, "SetHelp", 7) != 0) std::printf("menu: %s (%d)\n", fmt, ints.size() ? *ints.begin() : 0);
    }
};

// PARITY: GLUE-ADAPTER a word of the GameClass list image
int32_t L32(const ability::GameState &g, uint32_t off) {  // GameClass+0x17650 + off (the menu list)
    return ability::S32(g.list.data() + off);
}

}  // namespace

// PARITY: GLUE-ADAPTER message lookup
std::string FieldMenu::PageName(GameCore &game, int table, int id) const {
    const GameAssets &a = game.assets();
    std::string s(a.PairName(static_cast<size_t>(table), id));
    return s.empty() ? "#" + std::to_string(id) : s;
}

// MenuClass::MenuInit(page, true) (VERIFIED) on the live records: the party, the bags, the gil, the spells known to all, the
// script's shop / name / help words, the commands the story allows (+0x1c).
// PARITY: GLUE-ADAPTER the live state -> the GameClass image
void FieldMenu::StartMenu(GameCore &game, int32_t page) {
    pages_.reset();
    if (!vm_ || !battle_) return;
    std::array<int, 8> party{};
    for (int i = 0; i < 8; ++i) party[static_cast<size_t>(i)] = vm_->PartySlot(i);
    auto s = std::make_shared<PageSession>();
    s->g = battle_->MenuState(party);
    if (!s->g) return;
    ability::GameState &g = *s->g;
    g.menu_mode = 3;  // (the field menu)
    g.teleport_enabled = teleport_enabled_;  // FieldClass::IsTeleportEnabled (Milestone 100)
    g.bag = 0;
    g.money[0] = vm_->money();
    for (int id = 1; id < ability::kMaxItems; ++id) g.item_count[static_cast<size_t>(id)] = vm_->ItemCount(id);
    s->counts = g.item_count;
    g.item_order = vm_->inventory().order[static_cast<size_t>(vm_->bag_no())];
    const auto &mem = vm_->inventory().memory;
    std::copy(mem.begin(), mem.end(), g.fixed_stats.begin());
    g.party_magic[0] = vm_->global_magic();
    g.shop = vm_->words().shop;
    menucls::Menu &menu = s->menu;
    menu.m = image_;
    menucls::Image &m = menu.m;
    if (page == 11) {
        s->help = LoadHelpLive(game);
        menu.help_columns = static_cast<int32_t>(s->help.size());
        for (size_t i = 0; i < s->help.size() && i < menu.help_lines.size(); ++i) menu.help_lines[i] = static_cast<int32_t>(s->help[i].size());
    }
    if (page == 15) {  // MenuClass::Set_NameInputData (VERIFIED, game/field_name_input.cpp)
        const std::string name = name_input_.text.substr(0, 0x24);
        std::memcpy(m.data() + 0x5b0, name.c_str(), name.size() + 1);
        menu.name_default = name_input_.dflt.value_or("");
        menucls::SetI32(m, 0x5e0, name_input_.member);
        menucls::SetI32(m, 0x5e4, name_input_.flag);
    }
    menucls::SetI32(m, 0x1c, static_cast<int32_t>(vm_->MenuFlags()));  // (the menu's commands: MENU_FLAGS_CONTROL)
    LivePageHost host;
    host.game = &game;
    host.s = s.get();
    host.world = world_;
    host.party_magic = &vm_->inventory().magic;
    menucls::Ctx c{menu, g, host};
    host.c = &c;
    menucls::MenuInit(c, page, true);
    if (page == 11) menucls::SetHelpDialog(c, help_column_, help_page_, help_list_);  // (the script's HELP)
    // T120 (2), door B: the hand on the hero talked to, before the page's first picture (user 2026-12-22: it stood on the first member while
    // the page faded in, then jumped -- the page's keys run only after the fade). FFD_T120_CANARY=hand: left on place 0.
    if (const int32_t member = std::exchange(form_member_, -1); page == 7 && member >= 0 && !T120Canary("hand"))
        for (const FieldMenuMember &x : members_)
            if (x.member == member) {
                menucls::SetI32(m, 0x24, x.slot);
                std::printf("menu: formation hand on %s (place %d)\n", x.name.c_str(), x.slot);
                break;
            }
    form_drawn_ = false;
    s->sort_ab = menucls::I32(m, 0x2d0), s->sort_eq = menucls::I32(m, 0x2d4), s->models = menucls::I32(m, 0x5f0);
    pages_ = std::move(s);
    LogPage();
}

// Milestone 164, T33 (e): the Job page's list -- its job ids in its order (MenuClass +0x370, +0x3c0 entries) and the member -- when the page
// opens, and again when it is another member's list (L / R), for tools/t33_learn.py.
// PARITY: ENHANCEMENT log line
void FieldMenu::LogJobList(bool open) {
    const menucls::Image &m = pages_->menu.m;
    const char *name = "?";
    int32_t d = -1;
    for (const FieldMenuMember &x : members_)
        if (x.slot == Word(0x38)) name = x.name.c_str(), d = x.member;
    std::string ids;
    for (int32_t k = 0; k < menucls::I32(m, 0x3c0) && k < 20; ++k) ids += " " + std::to_string(menucls::I32(m, 0x370 + 4 * k));
    char line[256];
    std::snprintf(line, sizeof line, "menu: Job page: %s (%d jobs) [%s ] member %d\n", name, menucls::I32(m, 0x3c0), ids.c_str(), d);
    if (!open && job_list_logged_ == line) return;
    job_list_logged_ = line;
    std::fputs(line, stdout);
}

// Milestone 166 (PHASE2.md T33 (g) (3)): the Ability page's list (CreateMemberSelectAbilityList's ids, each with IsAbilitySetCheck's bit)
// and the member's slots (+0x302 count, +0x304 ids), printed whenever they change (tools/t33_abil.py compares them with the original's).
static std::string ability_list_logged;  // (cleared while no Ability page is open: each opening prints its list)
// PARITY: ENHANCEMENT log line
static void LogAbilityList(const ability::GameState &g, int32_t d) {
    std::string &last = ability_list_logged;
    if (d < 0 || d >= ability::kRosterSize) return;
    const ability::MemberImage &r = g.roster[static_cast<size_t>(d)];
    std::string line = "menu: Ability list: member " + std::to_string(d) + " [";
    const int32_t n = ability::S32(g.select_list.data());
    for (int32_t k = 0; k < n && k < 0x7f; ++k) {
        const int32_t id = ability::S32(g.select_list.data() + 4 + 4 * static_cast<size_t>(k));
        line += " " + std::to_string(id) + ":" + (ability::IsAbilitySetCheck(g, id) ? "1" : "0");
    }
    line += " ] slots [";
    for (int k = 0; k < ability::S16(&r[0x302]) && k < 8; ++k) line += " " + std::to_string(ability::S16(&r[0x304 + 2 * static_cast<size_t>(k)]));
    line += " ]";
    if (line == last) return;
    last = line;
    std::printf("%s\n", line.c_str());
}

// The log names a page when it opens (the replays read it).
// PARITY: ENHANCEMENT log line
void FieldMenu::LogPage() {
    PageSession &s = *pages_;
    const menucls::Image &m = s.menu.m;
    const int32_t page = Word(0x10);
    if (page == 5 && s.g) {  // (Milestone 168, STEP 4: the part's list as MakeSort left it, printed when it changes; step4_menus.py's Z ops)
        static std::string last_equip;
        const ability::GameState &g = *s.g;
        std::string line;
        for (const FieldMenuMember &x : members_)
            if (x.slot == Word(0x38)) line = "menu: Equip list: member " + std::to_string(x.member) + " part " + std::to_string(Word(0x2c)) + " [";
        for (int32_t k = 0; k < g.ListCount() && k < 0x7f && !line.empty(); ++k) line += " " + std::to_string(g.ListItem(k));
        if (!line.empty() && (line += " ]") != last_equip) std::printf("%s\n", (last_equip = line).c_str());
    }
    if (page == 2 && s.g) {
        for (const FieldMenuMember &x : members_)
            if (x.slot == Word(0x38)) LogAbilityList(*s.g, x.member);
    } else {
        ability_list_logged.clear();
    }
    if (s.shown == page) {  // (T5 (e), Milestone 152: L / R -- LB / RB -- the previous / next member of the page)
        if ((page == 1 || page == 2 || page == 4 || page == 5 || page == 6) && Word(0x38) != s.shown_member) {
            const char *who = "none";  // (T93, Milestone 180: the head's member by slot; "none" = the empty head)
            for (const FieldMenuMember &x : members_)
                if (x.slot == Word(0x38)) std::printf("menu: page %d member -> %s\n", page, x.name.c_str()), who = x.name.c_str();
            std::printf("menu: head page %d slot %d %s\n", page, Word(0x38), who);
        }
        s.shown_member = Word(0x38);
        if (page == 1) LogJobList(false);  // (Milestone 164: the list again once it is another member's)
        // (P4, Milestone 152: which of the Job page's two commands opened the job list: +0x24 0 Change jobs, 1 Max JLV up)
        if (page == 1 && Word(0x40) == 1 && s.shown_sub == 0) std::printf("menu: Job page command %d\n", Word(0x24));
        s.shown_sub = Word(0x40);
        return;
    }
    s.shown = page;
    s.shown_member = Word(0x38);
    s.shown_sub = Word(0x40);
    const ability::GameState &g = *s.g;
    const char *name = "?";
    int32_t d = -1;
    for (const FieldMenuMember &x : members_)
        if (x.slot == Word(0x38)) name = x.name.c_str(), d = x.member;
    switch (page) {
        case 1: LogJobList(true); break;
        case 2:
            std::printf("menu: Ability page: %s (%d abilities, %d slots)\n", name, ability::S32(g.select_list.data()),
                        d >= 0 ? ability::S16(&g.roster[static_cast<size_t>(d)][0x302]) : 0);
            break;
        case 3: {
            std::printf("menu: Item page (%d rows)\n", menucls::I32(m, 0xbe8));
            // (T103, Milestone 181: the bag's places of the items IsItemDelete refuses -- item +0x26 bit 8, the story items -- for block t103)
            std::string keys;
            for (int32_t i = 0; i < ability::kMaxItems && s.g; ++i)
                if (const int32_t id = s.g->item_order[static_cast<size_t>(i)]; id > 0 && id < ability::kMaxItems &&
                    (s.g->t->items[static_cast<size_t>(id) * 0x60 + 0x26] & 8))
                    keys += " " + std::to_string(i) + ":" + std::to_string(id);
            std::printf("menu: Item page story items at:%s\n", keys.c_str());
            break;
        }
        case 4:
            std::printf("menu: Magic/Skills page: %s (%d commands, %d spells)\n", name, s.menu.cmd_count, L32(g, 4));
            // (Milestone 165: the list InitMenuMode made for the first command, which MenuInit builds without the host call)
            if (d >= 0 && s.menu.cmd_count >= 1)
                LogMagicList(g, s.menu, d, s.menu.cmd_list[static_cast<size_t>(std::clamp(menucls::I32(m, 0x28), 0, 255))]);
            break;
        case 5: std::printf("menu: Equipment page: %s\n", name); break;
        case 6: std::printf("menu: Status page: %s\n", name); break;
        case 7:
            std::printf("menu: formation page (%s)\n", EventForm() ? "event" : TwoColumnForm() ? "top page Row, two columns" : "top page Row");
            break;
        case 11: std::printf("menu: help page (%d rows)\n", s.menu.help_columns); break;
        case 13: std::printf("shop: open (%s, %d entries)\n", g.shop[0] ? "magic" : "items", g.shop[1]); break;
        case 15: std::printf("menu: name input for member %d (\"%s\")\n", name_input_.member, name_input_.text.c_str()); break;
        case 16: std::printf("menu: world map page (%d places, %zu on the list)\n", s.world.count, s.world.rows.size()); break;
        default: break;
    }
}

// One tick of MenuClass::MenuFunc (VERIFIED); MenuEnd once it has faded out.
// PARITY: GLUE-ADAPTER the dialog, the pad's picks, the overlays the pages ask for (the save list, Config)
void FieldMenu::TickPage(GameCore &game) {
    if (!pages_ || !vm_ || !battle_) {
        active_ = false;
        return;
    }
    PageSession &s = *pages_;
    menucls::Image &m = s.menu.m;
    if (s.dialog.open()) {  // (GameClass::MainFunc: the dialog runs instead of the menu)
        if (!s.dialog.Tick(game)) {
            s.menu.g4def0 = 0;
            std::printf("menu: dialog -> %s\n", s.dialog.result() == 0x64 ? "yes" : "no");
        }
        return;
    }
    for (size_t o = 0xba4; o < 0xbbc; o += 4) menucls::SetI32(m, o, 0);  // (no touch picks)
    m[0xbcc] = 0;
    s.menu.touch10 = 0;
    s.menu.widget[1] = {};
    if (Word(0x10) != 3) {  // (T103: the Item page opens on its commands)
        s.item_seen = false;
        // T144 (Milestone 204): the hand on Use from the Item page's FIRST drawn frame -- the commands are set while another page
        // is open, not only once the page has settled (PadItemKeys runs only then; the frames before drew the leftover list hand).
        // FFD_T144_CANARY=1: the old place only (block t144 catches the list frame). FFD_T103_CANARY=list keeps its list opening.
        static const bool t144_old = [] {
            const char *c = std::getenv("FFD_T144_CANARY"), *l = std::getenv("FFD_T103_CANARY");
            return (c && *c == '1') || (l && std::string(l) == "list");
        }();
        if (!t144_old) s.item_cmds = true, s.item_cmd = 0;
    }
    if (Word(4) == 1 && Word(0x10) == Word(0x14) && !PadKeys(game)) return;
    s.failed = false;
    LivePageHost host;
    host.game = &game;
    host.s = &s;
    host.world = world_;
    host.party_magic = &vm_->inventory().magic;
    host.save_enabled = save_allowed_;
    host.save_suspend = [this](std::string *why) { return save_ && save_(savebin::kSuspendSlot, why); };
    host.list_pick = std::exchange(s.list_pick, false);
    host.picks = (Word(0x10) == 0 && Word(0x40) == 0) || std::exchange(s.keys_off, false);  // (T103: the Item page's commands)
    host.swap = [this](int32_t a, int32_t b) {
        const auto name = [this](int32_t slot) {
            for (const FieldMenuMember &x : members_)
                if (x.slot == slot) return x.name.c_str();
            return "-";
        };
        std::printf("menu: change %s <-> %s\n", name(a), name(b));
        if (MenuOps()) std::printf("menuop: X%d:%d\n", a, b), pages_->op_logged = true;
        if (swap_) swap_(a, b);
        for (FieldMenuMember &x : members_) x.slot = x.slot == a ? b : x.slot == b ? a : x.slot;
        std::sort(members_.begin(), members_.end(), [](const FieldMenuMember &x, const FieldMenuMember &y) { return x.slot < y.slot; });
    };
    menucls::Ctx c{s.menu, *s.g, host};
    host.c = &c;
    if (std::exchange(alljobs_drop_, false)) DropOtherSideJobs(game, c);  // (T150)
    const int32_t page = Word(0x10), sub = Word(0x40), command = Word(0x20);
    if (reach::On()) {  // (T121, Milestone 189: the touch words the pad wrote, as MenuFunc reads them this tick)
        for (int32_t o = 0xba4; o < 0xbbc; o += 4) reach::Id(page, o, Word(o));
        for (size_t k = 0; k < s.menu.widget.size(); ++k)
            if (s.menu.widget[k].w40) reach::Id(page, static_cast<int32_t>(0x1000 + 0x10 * k + s.menu.widget[k].w44), s.menu.widget[k].w48 + 1);
        if (page == 16) {
            for (size_t k = 0; k < 2; ++k)
                if (s.world.w[k].w40) reach::Id(page, static_cast<int32_t>(0x2000 + 0x10 * k + s.world.w[k].w44), s.world.w[k].w48 + 1);
        }
    }
    // T127's canary (Milestone 192, FFD_T127_CANARY=reset): the swapped members' rows reset to the front after the verified step
    static const bool t127_canary = [] { const char *e = std::getenv("FFD_T127_CANARY"); return e && !std::strcmp(e, "reset"); }();
    std::pair<int32_t, int32_t> swapped{-1, -1};
    if (t127_canary) host.t127_reset_ = &swapped;
    const bool done = menucls::MenuFunc(c);
    for (const int32_t k : {swapped.first, swapped.second})
        if (k >= 0 && k < ability::kRosterSize) std::memset(s.g->roster[static_cast<size_t>(k)].data() + 0x134, 0, 4);
    if (page == 0 && sub == 0 && s.failed) std::printf("menu: command %d is off\n", command);
    TakeBack(game, page, sub);
    LogPage();
    if (s.event >= 0) {  // MagicFunc's field spell (MenuFunc closes the menu)
        // Milestone 103: the verified FieldClass::CallItemEvent on the field's event VM (as MagicFunc / ItemFunc call it).
        std::printf("menu: field spell item event %d\n", s.event);
        if (item_event_ && !MenuFnCanary("event")) item_event_(s.event);  // (FFD_MENU_FN_CANARY=event: block step4_c's canary)
        s.event = -1;
    }
    if (s.to_title) {  // (SuspendFunc after its "saved" message)
        quit_to_title_ = true;
        return CloseMenu();
    }
    if (done) {
        menucls::ReleaseWorldMap(c, s.world);
        menucls::MenuEnd(c);
        return CloseMenu();
    }
    if (std::exchange(s.save, false)) OpenSaveScreen(game, true);
    if (Word(0x10) == 8 && Word(0x14) == 8) config_screen_.Open(game, true);
}

// PARITY: GLUE-ADAPTER the session ends; log line
void FieldMenu::CloseMenu() {
    if (pages_) {
        std::printf(pages_->shown == 13 ? "shop: close\n" : "menu: close\n");
        image_ = pages_->menu.m;
    }
    pages_.reset();
    active_ = false;
}

// T150 (Milestone 212): the all-jobs option went off in the Config -- every main member in an other-side job becomes Jobless through the
// verified GameClass::ChangeJob(m, 1) @ 0x3e0f74 on the menu's image (the Job page's own change: the equipment into the bag, SetJobStatus);
// TakeBack hands the records and the bag over as for a change on the Job page. The message names them (the menu's dialog, OK).
// PARITY: ENHANCEMENT (behind settings.all_jobs / all_jobs_drop; FFD_T150_CANARY=kept: nothing changed -> block t150 fails)
void FieldMenu::DropOtherSideJobs(GameCore &game, menucls::Ctx &c) {
    const GameAssets &a = game.assets();
    std::string text;
    for (const int32_t id : alljobs::OtherSideMembers(c.g)) {
        const int job = c.g.roster[static_cast<size_t>(id)][0x34];
        std::string name = vm_ ? vm_->MemberName(id) : std::string();
        if (name.empty()) name = std::string(a.messages.Get(4, id, a.language));
        const std::string line = name + ": " + PageName(game, 7, job) + " -> " + PageName(game, 7, alljobs::kJobless);
        std::printf("menu: all jobs off: %s\n", line.c_str());
        alljobs::LogRecord("before", id, c.g.roster[static_cast<size_t>(id)].data());
        if (!alljobs::Canary("kept")) {  // (the Job page's change: ChangeJob, then SetEquipStrong's optimal equipment)
            menucls::ChangeJob(c, id, alljobs::kJobless);
            menucls::SetEquipStrong(c, id);
        }
        alljobs::LogRecord("after", id, c.g.roster[static_cast<size_t>(id)].data());
        text += (text.empty() ? "" : "\n") + line;
    }
    if (!text.empty()) pages_->dialog.Start(game, 0, text, true);
}

// PARITY: GLUE-ADAPTER the GameClass image -> the live records / EventSystem bag / gil / spells, the changes' log lines
void FieldMenu::TakeBack(GameCore &game, int32_t page, int32_t sub) {
    PageSession &s = *pages_;
    ability::GameState &g = *s.g;
    const menucls::Image &m = s.menu.m;
    const auto name_of = [this](int32_t id) {
        for (const FieldMenuMember &x : members_)
            if (x.member == id) return x.name;
        return std::string("member ") + std::to_string(id);
    };
    const int32_t tgt = Word(0x30), by = Word(0x38);
    const FieldMenuMember *target = nullptr, *caster = nullptr;
    for (const FieldMenuMember &x : members_) {
        if (x.slot == tgt) target = &x;
        if (x.slot == by) caster = &x;
    }
    const int hp_before = target ? StateOf(*target).hp : 0;
    const bool op_logged = std::exchange(s.op_logged, false);
    std::string ops;  // (FFD_MENU_OPS: the action this tick did, from what it changed; the host's own calls log theirs)
    bool roster_changed = false;
    for (int32_t id = 0; id < ability::kRosterSize; ++id) {
        const ability::MemberImage &now = g.roster[static_cast<size_t>(id)];
        const ability::MemberImage was = battle_->Record(id);
        if (now == was) continue;
        roster_changed = true;
        if (MenuOps() && !op_logged) {
            int put = -1, put_part = -1, off = 0, off_part = -1;
            for (int k = 0; k < fs::kEquipSlots; ++k) {
                const int a = ability::S16(&now[0x4e + 2 * static_cast<size_t>(k)]);
                if (a == ability::S16(&was[0x4e + 2 * static_cast<size_t>(k)])) continue;
                if (a > 0 && put < 0) put = a, put_part = k;
                if (a <= 0) ++off, off_part = off_part < 0 ? k : off_part;
            }
            if (page == 5 && menucls::I32(m, 0xba8) == 0xa9) {
                // (the K op: below, also when nothing could be taken off)
            } else if (page == 5 && put > 0) ops += "menuop: E" + std::to_string(put) + ":" + std::to_string(put_part) + ":" + std::to_string(id) + "\n";
            else if (page == 5 && off > 0) ops += "menuop: R" + std::to_string(off_part) + ":" + std::to_string(id) + "\n";
            if (page == 7 && ability::S32(&now[0x134]) != ability::S32(&was[0x134]))
                ops += "menuop: W" + std::to_string(id) + ":" + std::to_string(ability::S32(&now[0x134])) + "\n";
        }
        const std::string name = name_of(id);
        battle_->TakeMenuRecord(g, id);
        const PartyMemberState v = battle_->View(id);
        if (ability::S32(&now[0x134]) != ability::S32(&was[0x134]))
            std::printf("menu: %s -> %s row\n", name.c_str(), ability::S32(&now[0x134]) ? "back" : "front");
        // T128 (Milestone 192, a test log): Max JLV up's result (the verified JobFunc's sub mode 10: a job's max level +0xd8 + job + 1, JP
        // +0xc0 - 1). FFD_T128_CANARY=jp: the JP given back (block t128 must fail).
        static const bool t128_canary = [] { const char *e = std::getenv("FFD_T128_CANARY"); return e && !std::strcmp(e, "jp"); }();
        for (size_t j = 0; j < 0x21; ++j)
            if (now[0xd8 + j] != was[0xd8 + j]) {
                if (t128_canary) std::memcpy(g.roster[static_cast<size_t>(id)].data() + 0xc0, &was[0xc0], 4);
                std::printf("menu: %s job %s max JLV %d -> %d (JP %d -> %d)\n", name.c_str(), PageName(game, 7, static_cast<int>(j)).c_str(),
                            static_cast<int8_t>(was[0xd8 + j]), static_cast<int8_t>(now[0xd8 + j]), ability::S32(&was[0xc0]),
                            ability::S32(&now[0xc0]));
            }
        const int job_was = was[0x34], job_now = now[0x34];
        if (job_was != job_now) {
            const auto w = [&now](size_t o) { return ability::S32(&now[o]); };
            std::printf("menu: %s job %s -> %s (HP %d/%d MP %d/%d stats %d/%d/%d/%d/%d slots %d)\n", name.c_str(),
                        PageName(game, 7, job_was).c_str(), PageName(game, 7, job_now).c_str(), v.hp, v.max_hp, v.mp,
                        v.max_mp, w(0x1dc), w(0x1e0), w(0x1e4), w(0x1e8), w(0x1ec), ability::S16(&now[0x302]));
        }
        if (std::memcmp(&was[0x2f4], &now[0x2f4], 0x1c) != 0) {
            std::string list;
            for (int k = 0; k < ability::S16(&now[0x302]); ++k) {
                const int a = ability::S16(&now[0x304 + 2 * static_cast<size_t>(k)]);
                list += (k ? ", " : "") + (a > 0 ? PageName(game, 9, a) : a < 0 ? std::string("~") : std::string("-"));
            }
            std::printf("menu: %s abilities: %s\n", name.c_str(), list.c_str());
        }
        bool worn = false;
        for (size_t k = 0; k < static_cast<size_t>(fs::kEquipSlots); ++k) {
            const int a = ability::S16(&now[0x4e + 2 * k]);
            if (a == ability::S16(&was[0x4e + 2 * k])) continue;
            worn = true;
            std::printf("menu: %s equips %s in %s (ATK %d DEF %d)\n", name.c_str(), a > 0 ? ItemName(game, a).c_str() : "nothing",
                        kSlotNames[k], v.view_attack, v.defence);
        }
        if (worn && Word(0x10) == 5)
            std::printf("menu: %s equip page shows ATK %d DEF %d\n", name.c_str(), menucls::I32(m, 0x324), menucls::I32(m, 0x32c));
    }
    if (std::exchange(s.named, false) && named_)
        named_(Word(0x5e0), reinterpret_cast<const char *>(g.roster[static_cast<size_t>(Word(0x5e0))].data()));
    // The bag with its order, the party's fixed stats, the gil, the spells known to all.
    auto &inv = vm_->inventory();
    const size_t bag = static_cast<size_t>(vm_->bag_no());
    const auto had = s.counts;
    inv.count[bag] = s.counts = g.item_count;
    inv.order[bag] = g.item_order;
    if (!std::equal(inv.memory.begin(), inv.memory.end(), g.fixed_stats.begin())) {
        std::copy(g.fixed_stats.begin(), g.fixed_stats.end(), inv.memory.begin());
        std::printf("menu: the party's stats are now %d %d %d %d %d\n", inv.memory[0], inv.memory[1], inv.memory[2],
                    inv.memory[3], inv.memory[4]);
    }
    const int32_t gil = std::abs(g.money[0] - vm_->money());
    if (g.money[0] != vm_->money()) vm_->AddMoney(g.money[0] - vm_->money());
    g.money[0] = vm_->money();
    for (int k = 0; k < 256; ++k)
        if (((g.party_magic[0][static_cast<size_t>(k) >> 3] >> (k & 7)) & 1) && !vm_->MagicGlobal(k)) vm_->LearnMagicGlobal(k);
    const int32_t now = Word(0x40);
    // (Milestone 168: an item with an event -- UseItem's CallItemEvent, used up by +0x20 bit 4 -- is V<id>; a field spell's cast F<magic>:<caster>)
    // (EquipFunc's remove all -- K, also refused by a full bag --, and a piece the full bag refused: r<part>:<member> on Remove, else
    // e<item>:<part>:<member>; Milestone 168)
    const bool full = std::exchange(s.full_dialog, false);
    if (MenuOps() && !op_logged && page == 5 && menucls::I32(m, 0xba8) == 0xa9) ops += "menuop: K" + std::to_string(Word(0x38)) + "\n";
    else if (MenuOps() && !op_logged && page == 5 && full && menucls::I32(m, 0xba8) != 0xa8 && caster) {
        const int32_t row = g.ListItem(L32(g, 8));
        ops += (row > 0 ? "menuop: e" + std::to_string(row) + ":" : std::string("menuop: r")) + std::to_string(Word(0x2c)) + ":" +
               std::to_string(caster->member) + "\n";
    }
    // (the lists' sort: Y<old>:<new>:<member> AbilityFunc's SortMemberSelectAbilityList, Z<part>:<member>:<+0x2d4> EquipFunc's MakeSort; Milestone 168)
    if (MenuOps() && page == 2 && menucls::I32(m, 0x2d0) != s.sort_ab && caster)
        ops += "menuop: Y" + std::to_string(s.sort_ab) + ":" + std::to_string(menucls::I32(m, 0x2d0)) + ":" + std::to_string(caster->member) + "\n";
    if (MenuOps() && page == 5 && menucls::I32(m, 0x2d4) != s.sort_eq && caster)
        ops += "menuop: Z" + std::to_string(Word(0x2c)) + ":" + std::to_string(caster->member) + ":" + std::to_string(menucls::I32(m, 0x2d4)) + "\n";
    s.sort_ab = menucls::I32(m, 0x2d0), s.sort_eq = menucls::I32(m, 0x2d4);
    if (const int32_t look = menucls::I32(m, 0x5f0); look != s.models)  // (ToggleModels: the Job / top page's Change; Milestone 168)
        std::printf("menu: page %d Change: the models' look %d -> %d\n", page, std::exchange(s.models, look), look);
    int32_t used = 0;  // (the item whose count fell this tick)
    for (int32_t id = 1; id < ability::kMaxItems && !used; ++id)
        if (g.item_count[static_cast<size_t>(id)] < had[static_cast<size_t>(id)]) used = id;
    if (MenuOps() && !op_logged && s.event >= 0 && page == 3)
        ops += "menuop: V" + std::to_string(used ? used : g.item_order[static_cast<size_t>(Word(0x28)) % ability::kMaxItems]) + "\n";
    else if (MenuOps() && !op_logged && s.event >= 0 && page == 4)
        ops += "menuop: F" + std::to_string(g.ListItem(L32(g, 8))) + ":" + std::to_string(Word(0x38)) + "\n";
    else if (MenuOps() && !op_logged && page == 3 && sub != 6) {
        const int32_t gone = used;
        if (sub == 5 && (gone || roster_changed)) {
            const int32_t id = gone ? gone : g.item_order[static_cast<size_t>(Word(0x28)) % ability::kMaxItems];
            ops += "menuop: U" + std::to_string(id) + ":" + std::to_string(Word(0x30)) + ":" + std::to_string(menucls::I32(m, 0x2b4)) + ":" +
                   std::to_string(Word(0x38)) + "\n";
        } else if (gone) {
            ops += "menuop: D" + std::to_string(gone) + "\n";
        } else if (sub == 5 && now == 5 && s.failed) {  // (ItemEffect refused: ReserveSE 3, nothing used)
            ops += "menuop: u" + std::to_string(g.item_order[static_cast<size_t>(Word(0x28)) % ability::kMaxItems]) + ":" +
                   std::to_string(Word(0x30)) + ":" + std::to_string(menucls::I32(m, 0x2b4)) + ":" + std::to_string(Word(0x38)) + "\n";
        }
    }
    // (MagicFunc's cast: UseMagic took effect -> G; refused (ReserveSE 3, the page stays) -> g, which the original must refuse too)
    if (MenuOps() && page == 4 && sub == 2 && (now == 3 || (now == 2 && s.failed)))
        ops += std::string("menuop: ") + (now == 3 ? "G" : "g") + std::to_string(g.ListItem(L32(g, 8))) + ":" + std::to_string(Word(0x30)) + ":" +
               std::to_string(menucls::I32(m, 0x2b4)) + ":" + std::to_string(Word(0x38)) + "\n";
    if (!ops.empty()) std::fputs(ops.c_str(), stdout);
    if (page == 3) {
        for (int32_t id = 1; id < ability::kMaxItems; ++id) {
            const size_t k = static_cast<size_t>(id);
            if (g.item_count[k] >= had[k]) continue;
            if (sub == 5 && target) {
                const PartyMemberState v = StateOf(*target);
                std::printf("menu: used %s on %s (HP %d/%d MP %d/%d)\n", ItemName(game, id).c_str(),
                            menucls::I32(m, 0x2b4) ? "the party" : target->name.c_str(), v.hp, v.max_hp, v.mp, v.max_mp);
            } else {
                std::printf("menu: %d x %s left the bag\n", had[k] - g.item_count[k], ItemName(game, id).c_str());
            }
        }
    } else if (page == 13) {
        for (int32_t id = 1; id < ability::kMaxItems; ++id) {
            const int32_t n = g.item_count[static_cast<size_t>(id)] - had[static_cast<size_t>(id)];
            if (n == 0) continue;
            // (Milestone 168, STEP 4: the shop's buy B<id>:<n> / sell N<id>:<n>, replayed with the original's prices by ability_expect.py)
            if (MenuOps()) std::printf("menuop: %c%d:%d\n", n > 0 ? 'B' : 'N', id, std::abs(n));
            std::printf("shop: %s %d x %s for %d gil (gil %d)\n", n > 0 ? "bought" : "sold", std::abs(n), ItemName(game, id).c_str(), gil,
                        menucls::GetMoney(g));
        }
        if (sub == 3 && now == 5) std::printf("shop: learned spell %d for %d gil (gil %d)\n", Word(0x2c), gil, menucls::GetMoney(g));
    } else if (page == 4 && sub == 2 && caster && target) {
        const std::string spell = PageName(game, 8, g.ListItem(L32(g, 8)));
        if (now == 3 && menucls::I32(m, 0x2b4)) {
            std::printf("menu: %s casts %s on the party (%d MP left)\n", caster->name.c_str(), spell.c_str(), StateOf(*caster).mp);
        } else if (now == 3) {
            std::printf("menu: %s casts %s on %s: %+d HP (%d MP left)\n", caster->name.c_str(), spell.c_str(), target->name.c_str(),
                        StateOf(*target).hp - hp_before, StateOf(*caster).mp);
        } else if (now == 2 && s.failed) {
            std::printf("menu: %s casts %s on %s: no effect\n", caster->name.c_str(), spell.c_str(), target->name.c_str());
        }
    }
}

// PARITY: GLUE-ADAPTER the page's view (game/menu_view.cpp) -> its placing (field_menu_view*.cpp)
void FieldMenu::DrawPage(GameCore &game, float ox, float oy) const {
    if (!pages_ || !battle_) return;
    const PageSession &s = *pages_;
    const auto view = [&](int32_t extra_rows) {
        MenuView v = RecordMenu(game, pages_->menu, *pages_->g, ViewSource(extra_rows));
        const int32_t pg = menucls::I32(s.menu.m, 0x10);
        LogMenuView(v, pg, menucls::I32(s.menu.m, pg == 6 ? 0x3ec : 0x40));
        return v;
    };
    switch (menucls::I32(s.menu.m, 0x10)) {
        case 0: case 9: case 10: DrawTop(game, ox, oy); break;
        case 5: DrawEquip(game, ox, oy); break;
        case 7:  // T98 (Milestone 183): the top page's Row is drawn on the top page; an event's PARTY_EDIT keeps its two columns -- and
                 // T120 (Milestone 186) the Row with more than five members (FFD_T120_CANARY=row6: the top page's Row then too)
            if ((TwoColumnForm() && !T120Canary("row6")) || T98Canary("page")) DrawFormation(game, ox, oy);
            else DrawTop(game, ox, oy);
            break;
        case 13: DrawShop(game, ox, oy); break;
        case 15: DrawNamePage(game, view(0), ox, oy); break;
        case 2: DrawAbilityPage(game, view(kListRows - 5), ox, oy); break;
        case 3: DrawItems(game, view(kItemListRows - 6), ox, oy); break;  // (T103: the bag's 11 rows)
        case 4: DrawMagicPage(game, view(kListRows - 5), ox, oy); break;
        case 6: DrawStatus(game, view(0), ox, oy); break;
        case 1: DrawJobPage(game, view(0), ox, oy); break;
        case 11: DrawHelpView(game, s.menu, *s.g, s.help, age_); break;
        case 16: DrawWorldMap(game, ox, oy); break;
        default: break;
    }
}

}  // namespace ffd::game
