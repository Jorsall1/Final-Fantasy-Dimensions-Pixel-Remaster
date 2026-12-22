// field_menu.h -- the in-game main menu (MenuClass top page), opened from the
// field with the Menu button (gamepad Y / keyboard Tab or C).
//
// Layout (Android v1.2.0, measured in the 640 x 384 layout):
//   party panel   x 1..374, five 66-unit rows: portrait frame (battle stand
//                 pose; a back-row member's portrait sits further right),
//                 name / job, LV, HP cur / max, MP cur / max
//   command grid  x 379..637, 2 x 5 buttons of 128 x 53:
//                 Job, Ability / Item, Magic/Skills / Equipment, Status /
//                 Row, Config / Quick Save, Save (system_message table 0
//                 ids 23..32)
//   info box      x 379..637, y 280..334: Time (ids 115) and Gil (116)
//   bottom bar    Change (448) pill on the left, Back (440) on the right
// The original is touch-driven (MenuClass::TouchDown and friends); the port
// drives it with the D-pad: the hand cursor walks the command grid, Confirm
// opens a page, Cancel / Menu goes back.
//
// Pages: Job / Ability / Magic/Skills (field_menu_pages.cpp), Item /
// Equipment (field_menu_items.cpp), Status, Row, Change, Config, Quick Save,
// Save. The hand also reaches the Change / Back buttons (down from the
// grid) and the party panel (left from the grid: Confirm toggles the row).
//
// This software may be modified and distributed under the terms of the MIT license.

#pragma once

#include <array>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "game/battle_system.h"
#include "game/job_looks.h"
#include "game/config_screen.h"
#include "game/save_screen.h"
#include "game/field_event.h"
#include "game/field_name_input.h"
#include "game/game_core.h"
#include "game/menu_class.h"
#include "game/menu_view_live.h"
#include "game/menu_worldmap.h"

namespace ffd::game {

namespace t26 { class Paint; }  // game/menu_t26.h
struct PageSession;  // field_menu_session.h: the menu's MenuClass / GameClass images

struct FieldMenuMember {
    int member = -1;       // chara_set.dat member id
    int slot = 0;          // party slot
    int image = -1;        // field chara image (portrait)
    std::string name;
};

// What the world map shows of the field's charas (the ship, the airship, the player; game/menu_view.h ViewWorld).
class WorldMarks {
public:
    virtual ~WorldMarks() = default;
    virtual const uint8_t *Constants() = 0;
    virtual bool Flag(int32_t index) = 0;
    virtual bool CharaCell(int32_t event_id, int32_t *x, int32_t *y) = 0;
    virtual void PlayerCell(int32_t *x, int32_t *y) = 0;
};

// The shop's lists: the rows they show (their view words, LayoutWords, and the drawing, DrawShop) -- down to the window's bottom like the Item
// page (user 2026-12-22): 10 buying, 9 selling. Tests: FFD_T152_CANARY=lone: 6 and the lone cell of a seventh; =old: 6 and 7 (until then).
bool T152Canary(const char *what);
int32_t ShopRows(bool selling);

class FieldMenu {
public:
    // A member's MEMBER_STATUS record decoded (BattleSystem::View; the default before Bind).
    PartyMemberState StateOf(const FieldMenuMember &m) const;
    using PortraitFn = std::function<void(int image, float cx, float cy, float scale, int palette)>;
    using SwapFn = std::function<void(int slot_a, int slot_b)>;
    // Save to a save.bin slot: 0..14, or 15 (Quick Save, the suspend image); false + message on failure.
    using SaveFn = std::function<bool(int slot, std::string *error)>;

    // MenuClass::MenuInit(page, true) (FieldClass::ModeMenuPause): 0 the top page, 7 the formation, 11 the help, 13 the shop
    // (the event system's shop words), 15 the name input, 16 the world map; below 0 only the members (a save point).
    void Open(GameCore &game, int32_t page, std::vector<FieldMenuMember> members, int play_seconds, PortraitFn portrait, SwapFn swap,
              SaveFn save, bool save_allowed);
    // Quick Save asks the field to return to the title (FieldClass quick save
    // = SaveResumeData + back to the title).
    bool quit_to_title() const { return quit_to_title_; }
    // SAVE opcode (save points): open straight on the file list; the menu
    // closes when it is left.
    void OpenSaveWindow(GameCore &game, int32_t mode = 0);  // GameClass::StartSaveScene's mode: 5 after a cleared scenario
    void CloseSave() { save_screen_.Close(), active_ = false; }  // EndSaveScene from outside (GameClass::EndScene)
    // GetSaveSceneResultCode after it: 1 = left without saving.
    int32_t save_result() const { return save_screen_.result_code(); }
    // The bag / gil (script state) and the member states / item table.
    // FieldClass::IsTeleportEnabled (VERIFIED, game/field_scroll.cpp) at the menu's opening: MakeList_Mgc lists
    // Teleport (magic 7) in the field menu only when it is set.
    void set_teleport_enabled(bool on) { teleport_enabled_ = on; }
    void set_form_member(int32_t member) { form_member_ = member; }  // T120 (2): the deck hero talked to (before Open(page 7))
    // FieldClass::CallItemEvent (VERIFIED, game/field_fx.cpp): the field runs a field spell's / item's event.
    void set_item_event(std::function<void(int)> fn) { item_event_ = std::move(fn); }
    // The script's menu pages (FieldClass::ModeMenuPause -> MenuClass::MenuInit): 16 the world map, 11 the help.
    void set_world(menucls::WorldHost *h, WorldMarks *marks, std::function<std::string(int)> place_name) {
        world_ = h;
        marks_ = marks;
        place_name_ = std::move(place_name);
    }
    void set_help(int32_t column, int32_t page, bool list) { help_column_ = column, help_page_ = page, help_list_ = list; }
    // NAME_INPUT: FieldClass::SetMenuNameInput's words (VERIFIED, game/field_name_input.cpp); `named` takes the new name.
    void set_name_input(const nameinput::Data &d, std::function<void(int32_t, const std::string &)> named) {
        name_input_ = d;
        named_ = std::move(named);
    }
    void Bind(EventSystem *vm, BattleSystem *battle) {
        vm_ = vm;
        battle_ = battle;
    }
    bool active() const { return active_; }
    int32_t open_page() const { return open_page_; }           // (the same)
    int32_t top_hand() const;                                  // (the same: the top page's command under the hand, -1 on another page)
    bool save_open() const { return save_screen_.active(); }  // (tests: the auto-player)
    std::string CoverText() const;  // (tests, FFD_COVER_LOG, T108: what the menu draws this frame and DrawMenu's fade level 0..5)
    // One 30 Hz tick; false once the menu has closed.
    bool Tick(GameCore &game);
    void Draw(GameCore &game, float alpha) const;
    void Rename(const std::function<std::string(int)> &name) {  // (Milestone 221: the language changed while the menu is open)
        for (FieldMenuMember &m : members_) m.name = name(m.member);
        top_.reset();
    }
    void set_map_name(std::string s) { map_name_ = std::move(s); }  // GameClass::GetMapName(FieldClass+0x5b4)
    void set_play_seconds(int s) { play_seconds_ = s; }

private:
    void OpenSaveScreen(GameCore &game, bool from_menu, bool clear = false);
    // Milestone 112: the whole menu is one session of the verified MenuClass::MenuInit / MenuFunc / MenuEnd (field_menu_pages.cpp).
    void StartMenu(GameCore &game, int32_t page);
    void TickPage(GameCore &game);
    bool PadKeys(GameCore &game);       // the pad as the touch picks the page reads; false: the tick is the pad's own
    void PadMemberKeys(GameCore &game, int32_t cur, bool hover);  // T101 (Milestone 181)
    void PadTopKeys(GameCore &game);
    void PadFormKeys(GameCore &game);  // T98 / T116 / T75's ALSO (Milestone 183): the formation's places by the pad
    bool EventForm() const { return open_page_ == 7; }
    static bool T120Canary(const char *what);
    int32_t PartyTop() const;  // T120 (5): the party window's first shown member  // FFD_T120_CANARY (block party8's canaries)
    static bool T98Canary(const char *what);  // FFD_T98_CANARY=page (the Row page as before) / row (the back row not shown)  // the formation opened by an event (PARTY_EDIT), not the top page's Row
    // T120 (Milestone 186): the two-column party page -- an event's PARTY_EDIT, or the top page's Row with more than five members
    bool TwoColumnForm() const { return Word(0x10) == 7 && (EventForm() || members_.size() > 5); }
    void TakeBack(GameCore &game, int32_t page, int32_t sub);
    void DropOtherSideJobs(GameCore &game, menucls::Ctx &c);  // (T150)  // the images' changes -> the live records, the bag, the gil
    void CloseMenu();
    void LogPage();
    void LogJobList(bool open);  // (Milestone 164: the Job page's list, t33_learn.py)
    std::string job_list_logged_;
    int32_t Word(size_t off) const;     // MenuClass+off
    looks::Pic Looks(const FieldMenuMember &m, const char *page) const;  // the member's picture (T66: the job's; the top page's Change flips it)
    void DrawTop(GameCore &game, float ox, float oy) const;
    void DrawTopButtons(GameCore &game, float ox, float oy, bool members) const;  // (T97 (a): Change / Back, also without the place window)
    void DrawFormation(GameCore &game, float ox, float oy) const;
    void DrawNamePage(GameCore &game, const MenuView &v, float ox, float oy) const;  // field_menu_name.cpp
    void DrawPage(GameCore &game, float ox, float oy) const;
    std::string PageName(GameCore &game, int table, int id) const;
    std::shared_ptr<PageSession> pages_;
    menucls::Image image_{};            // MenuClass between two visits (the original's object stays)
    nameinput::Data name_input_;
    std::function<void(int32_t, const std::string &)> named_;
    // Milestone 109 (field_menu_more.cpp): the pad's keys for the item page's and the world map's touch picks.
    bool PadItemKeys(GameCore &game);
    void PadListKeys(GameCore &game, const char *name, int32_t cur, int32_t n, int32_t cols, const std::function<bool(int32_t)> &filled);
    void PadWrapPick(GameCore &game, const char *name, int32_t cur, int32_t first, int32_t last, int32_t base);
    void PadUpMargin(int32_t row);
    void PadWorldKeys(GameCore &game);
    void DrawWorldMap(GameCore &game, float ox, float oy) const;
    menucls::WorldHost *world_ = nullptr;
    WorldMarks *marks_ = nullptr;
    std::function<std::string(int)> place_name_;
    mutable std::shared_ptr<LoadedTexture> world_tex_;  // sys_etc_img0_0.dat (the page's picture)
    int32_t help_column_ = 0, help_page_ = 0;
    bool help_list_ = true;
    // Milestone 110: the pages' content from the verified draw functions (game/menu_view_live.h).
    struct TopViews {
        MenuView menu;                 // DrawMainMenu
        std::vector<MenuView> member;  // DrawMemberInfo of each members_ entry
        std::unique_ptr<MenuView> place;  // (T129) DrawMainMenu at the top page's sub mode 0, while a member is picked
    };
    MenuViewSource ViewSource(int32_t extra_rows) const;
    const TopViews &Top(GameCore &game) const;
    // Milestone 152 (field_menu_t26.cpp): THE T26 STYLE's pieces and pages.
    void T26Help(const t26::Paint &P, int lines, const std::vector<std::pair<std::string, render::Color>> &texts, float w = 320.f,
                 float h = 0.f) const;
    // T60 (Milestone 169): a member row's columns (i-mode px from the row's window): the job, the level's right edge, the HP / MP labels and
    // the "/" (the current value right-aligned to it, the maximum straight after it); job_right: the job right-aligned at `job`.
    struct RowCols {
        float job = 0.f, lv_r = 0.f, label = 0.f, slash = 0.f;
        bool job_right = false;
    };
    static RowCols EvenCols(float right, bool narrow);
    void T26Member(const t26::Paint &P, const MenuView &v, const std::array<int32_t, 5> &ids, const FieldMenuMember &m, float y0,
                   const RowCols &c, bool picked, bool pic_only) const;
    void T26Party(const t26::Paint &P, const std::vector<MenuView> &views, const std::function<bool(const FieldMenuMember &)> &picked) const;
    void T26Head(const t26::Paint &P, const MenuView &v, const std::array<int32_t, 5> &ids) const;
    void T26Targets(const t26::Paint &P, bool all, int32_t slot, const std::vector<std::pair<std::string, render::Color>> &info) const;
    void DrawAbilityPage(GameCore &game, const MenuView &v, float ox, float oy) const;
    void DrawMagicPage(GameCore &game, const MenuView &v, float ox, float oy) const;
    void DrawItemDetail(GameCore &game, const MenuView &v, float ox, float oy) const;  // (the shop's, B3)
    void DrawJobPage(GameCore &game, const MenuView &v, float ox, float oy) const;
    mutable std::unique_ptr<TopViews> top_;
    std::string map_name_;
    // Equipment / Shop pages (field_menu_items.cpp).
    void DrawItems(GameCore &game, const MenuView &v, float ox, float oy) const;
    void DrawEquip(GameCore &game, float ox, float oy) const;
    void DrawShop(GameCore &game, float ox, float oy) const;
    MenuView EquipView(GameCore &game, int32_t *sub) const;  // (field_menu_items.cpp: the sessions' images)
    MenuView ShopView(GameCore &game) const;
    // The shop list's view six rows further on (the verified DrawShopItemBuy / Seal on a copy of the menu image): the rows below the sixth,
    // which the verified page does not emit.
    MenuView ShopNextView(GameCore &game) const;
    std::string ItemName(GameCore &game, int id) const;
    EventSystem *vm_ = nullptr;
    bool teleport_enabled_ = false;
    BattleSystem *battle_ = nullptr;
    void DrawBox(GameCore &game, float x, float y, float w, float h) const;  // i-mode's window (game/imode_window.h)
    void DrawHand(GameCore &game, float x, float cy, int32_t cursor = 1) const;
    void DrawStatus(GameCore &game, const MenuView &v, float ox, float oy) const;

    bool active_ = false;
    int age_ = 0;
    std::vector<FieldMenuMember> members_;
    int play_seconds_ = 0;
    PortraitFn portrait_;
    const GameAssets *assets_ = nullptr;  // (T66 / T73: config.ini menu_job_looks)
    SwapFn swap_;
    std::function<void(int)> item_event_;
    SaveFn save_;
    bool save_allowed_ = false;
    bool quit_to_title_ = false;
    bool save_only_ = false;  // opened by a save point: close after the save window
    int32_t open_page_ = 0;   // the page MenuInit opened (7: an event's PARTY_EDIT)
    int32_t form_member_ = -1;  // T120 (2): the hero talked to (the deck's PARTY_EDIT: the hand starts on them), -1 none
    mutable bool form_drawn_ = true;  // (the event's party page: its first picture's hand is in the log -- tools/check_party8.py)
    SaveScreen save_screen_;      // Save: the file list
    ConfigScreen config_screen_;  // Config 1..3
    // T108 (M182): the tick Config closes the verified page is still Config's (ConfigFunc's back is read by the next MenuFunc): Config's
    // picture stands until that tick has run, never a frame of neither page (the black flash)
    bool alljobs_drop_ = false;  // (T150: the Config's all-jobs row went off: the other-side jobs become Jobless on the next page tick)
    bool config_held_ = false, save_held_ = false;  // (the same for the save screen: its close left one frame of the top page without its place window)
};

}  // namespace ffd::game
