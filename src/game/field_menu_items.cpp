// field_menu_items.cpp -- the views of the Equipment page and the shop (their logic: the menu's session, field_menu_pages.cpp;
// their placing: field_menu_view_pages.cpp) and the items' names.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: GLUE-ADAPTER the verified draw functions' views of the session

#include <string>

#include "game/field_menu.h"
#include "game/field_menu_session.h"
#include "game/menu_class.h"

namespace ffd::game {

// PARITY: GLUE-ADAPTER message lookup
std::string FieldMenu::ItemName(GameCore &game, int id) const {
    if (id <= 0) return "";
    const GameAssets &a = game.assets();
    std::string s(a.PairName(6, id));
    return s.empty() ? "Item " + std::to_string(id) : s;
}

// DrawEquip's view of the session (nine rows: the original's five and four more).
// PARITY: GLUE-ADAPTER
MenuView FieldMenu::EquipView(GameCore &game, int32_t *sub) const {
    *sub = Word(0x40);
    const MenuView v = RecordMenu(game, pages_->menu, *pages_->g, ViewSource(9 - 5));
    LogMenuView(v, 5, *sub);
    return v;
}

// DrawShop's view of the session.
// PARITY: GLUE-ADAPTER
MenuView FieldMenu::ShopView(GameCore &game) const {
    const MenuView v = RecordShop(game, pages_->menu, *pages_->g, ViewSource(0));
    LogMenuView(v, 13, Word(0x40));
    return v;
}

// T152 (Milestone 213, the user's request): the sell list shows SEVEN whole rows (its view words, LayoutWords: 7 rows while selling), but the
// verified DrawShopItemSeal emits six rows and the next row's first cell (cols * 6 + 1, Android's scissor cuts the rest). The seventh row's
// right cell comes from the same verified function on a COPY of the menu image whose scroll (+0xbe4) is one row (+0xbf4) further on: its
// cell at index first + 13 is drawn exactly as the page draws a cell (name, count, white / grey, kind icon, the hand). Nothing is written to
// the session.
// PARITY: ENHANCEMENT (T152) drawing only
MenuView FieldMenu::ShopSellNextView(GameCore &game) const {
    menucls::Menu copy = pages_->menu;
    menucls::SetI32(copy.m, 0xbe4, menucls::I32(copy.m, 0xbe4) + menucls::I32(copy.m, 0xbf4));
    return RecordShop(game, copy, *pages_->g, ViewSource(0));
}

}  // namespace ffd::game
