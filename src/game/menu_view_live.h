// menu_view_live.h -- the menu pages' view model on the live game: the verified draw functions (game/menu_view.h) run on the
// page's images every frame and their commands are kept by the layout record or list row they belong to. The port's pages
// (field_menu*.cpp) take every text, number, icon, colour and cursor place from here; only the placing is the port's.
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "game/game_core.h"
#include "game/menu_page.h"
#include "game/menu_view.h"
#include "game/save_view.h"

namespace ffd::game {

class MenuView final : public menucls::ViewSink {
public:
    struct Entry {  // a layout record's content
        std::vector<std::string> text;
        std::vector<int32_t> icon;
        int32_t color = -1;
    };
    struct Line {
        int32_t kind = 0, index = 0;
        std::vector<std::string> text;
        std::vector<int32_t> color;  // one for each text
        std::vector<int32_t> record;  // ... and the layout record it belongs to (-1: none)
        std::vector<int32_t> anm;     // the animators drawn
        std::vector<int32_t> icon;
        int32_t cursor = 0;          // 1 the hand, else the dimmed (blinking) one's alpha
    };
    // The text of layout record `id` ("" when the page does not draw it) and its colour.
    std::string Text(int32_t id) const;
    const Entry *Find(int32_t id) const;
    int32_t Color(int32_t id) const;
    const std::map<int32_t, Entry> &records() const { return records_; }
    const std::vector<Line> &rows() const { return rows_; }
    const Line *FindRow(int32_t kind, int32_t index) const;
    std::string RowText(int32_t kind, int32_t index, size_t k = 0) const;
    std::string RowRecord(int32_t kind, int32_t index, int32_t record, int32_t *color = nullptr) const;  // that record's text in the row
    int texts() const { return texts_; }
    // The world map's picture, marks and places (DrawWorldMap), as they come.
    struct Raw {
        menucls::ViewOp op;
        std::vector<int32_t> a;
    };
    const std::vector<Raw> &map() const { return map_; }
    // Commands outside every record and row: the map's name (DrawMainMenu), a member's status icons (DrawMemberInfo*).
    const std::string &loose_text() const { return loose_text_; }
    const std::vector<int32_t> &loose_icons() const { return loose_icons_; }

    void Op(menucls::ViewOp op, std::initializer_list<int32_t> a) override;
    void Text(menucls::ViewOp op, const std::string &s, std::initializer_list<int32_t> a) override;
    void Layout(int32_t record) override { record_ = record; }
    void Row(int32_t kind, int32_t index) override;

private:
    std::map<int32_t, Entry> records_;
    std::vector<Line> rows_;
    int32_t record_ = -1, row_ = -1, color_ = -1;
    int texts_ = 0;
    std::string loose_text_;
    std::vector<int32_t> loose_icons_;
    std::vector<Raw> map_;
};

struct MenuViewSource {
    menucls::ViewWorld *world = nullptr;             // the world map page
    const menucls::HelpText *help = nullptr;         // the help page
    std::function<std::string(int32_t)> story;       // FieldClass::GetMessageData (the shop's name)
    std::function<std::string(int32_t)> member_name;  // MEMBER_STATUS +0 of roster index n
    bool own_names = false;                          // ... from the member's record (a save file's)
    std::string map_name;
    std::optional<std::string> name_prompt;          // the name input's question
    int play_seconds = 0;
    int ticks = 0;
    bool save_enabled = false;
    int32_t extra_rows = 0;  // s_ListRowCountAdj: the rows of the page's list beyond the original's 5 (6: Item)
};

// MenuClass::DrawMenu on the images (the page is menu's +0x10).
MenuView RecordMenu(GameCore &game, menucls::Menu &menu, ability::GameState &g, const MenuViewSource &src);
// GameClass::DrawMemberInfo of roster index `member` (kind 0: HP / MP, 1: job level / points).
MenuView RecordMember(GameCore &game, menucls::Menu &menu, ability::GameState &g, const MenuViewSource &src, int32_t member,
                      int32_t kind);

// MenuClass::DrawShop on the images, with the texts of DrawShopBg.
MenuView RecordShop(GameCore &game, menucls::Menu &menu, ability::GameState &g, const MenuViewSource &src);

// The save scene and the dialog (Milestone 113, game/save_view.h): the draw on a SaveView with the live texts (the names of the
// scenarios and places: system_message.dat tables 11 / 10).
MenuView RecordSave(GameCore &game, const saveflow::State &flow, const std::function<void(menucls::SaveView &)> &draw);
MenuView RecordDialog(GameCore &game, const menucls::Dialog &d, int ticks);

int32_t LayoutParam(GameCore &game, int32_t record, int32_t k);  // GameClass::GetLayoutDataParam
render::Color ViewColor(int32_t rgba);
// An icon of the menus (sysanm.dat's cells on sysimg0 / sysimg1), its top left corner at (x, y) of the page.
void DrawMenuIcon(GameCore &game, int32_t icon, float x, float y, float alpha = 1.f);
void MenuIconSize(GameCore &game, int32_t icon, int32_t *w, int32_t *h);
// T71 (Milestone 194, ENHANCEMENT, presentation): a symbol cell beside the pixel font at the font's size -- i-mode's drawing at one layout
// px per i-mode px (Android's cell at half size without the art). Top left at (x, y); returns its drawn height (w: its width). draw false: size only.
int32_t DrawMenuIconSmall(GameCore &game, int32_t icon, float x, float y, int32_t *w, bool draw = true);
void MenuIconRect(GameCore &game, int32_t icon, int32_t *r);  // GameClass::GetIconRect: its x, y, w, h in sysimg0_0.dat

}  // namespace ffd::game
