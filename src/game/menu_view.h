// menu_view.h -- what the menu pages show (Milestone 110): MenuClass's Draw functions as a log of draw commands, the
// "menu view model" the port's own pages read their texts, numbers, icons, colours and cursor places from.
//
// Verified 1:1 against libjniproxy.so under unicorn (tools/parity/emu_view.py: every command with its arguments, in order):
//   GameClass::DrawLayoutData(gfx, int, int, int) / (int, int, int) / DrawLayoutDataList @ 0x3e82a0 / 0x3e8bb4 / 0x3e8bd4
//   GameClass::GetLayoutDataParam(int, int)           @ 0x3e8c44..0x3e8d38
//   GameClass::DrawStringMultiLine (2) / DrawString (2) / DrawValueString @ 0x3e87f8, 0x3dd7d4 / 0x3e8948, 0x3e1850 / 0x3e9444
//   GameClass::DrawPlayTime(gfx, int, int, int, bool) @ 0x3e89fc..0x3e8bb4
//   GameClass::DrawCursor(int, int, int, int, bool)   @ 0x3e18d0..0x3e1998
//   GameClass::DrawMemberInfo / DrawMemberInfoSub     @ 0x3ef3f0..0x3ef828 / 0x3ef828..0x3efb64
//   MenuClass::DrawMenu / DrawMainMenu(int)           @ 0x409c50..0x409e80 / 0x409e80..0x40a70c
//   MenuClass::DrawStatus(MEMBER_STATUS *, int)       @ 0x40e7d0..0x40f06c
//   MenuClass::DrawItem / DrawItemDetail / DrawMenuItem / DrawItemData @ 0x40c080 / 0x409944 / 0x410a58 / 0x410c54
//   MenuClass::DrawMagic / DrawMagicHelp / DrawUseSelectChar           @ 0x40cf48 / 0x410cfc / 0x4107f4
//   MenuClass::DrawAbility / DrawAbilityWindow / DrawAbilityData       @ 0x40b7c4 / 0x4101e8 / 0x4100d4
//   MenuClass::DrawPlayerIconList / DrawLR / DrawEdge (2) / DrawScrollCursor
//                                                     @ 0x40fcc0 / 0x40f06c / 0x40fed4, 0x4062e4 / 0x40ffa4
// Milestone 111 (the hand cursor; game/menu_view_pages.cpp: the other pages):
//   GameClass::DrawCursor(4) / (x, y, bob) / (x, y) / DrawMoveCursor  @ 0x3e8fb4 / 0x3e903c / 0x3e9104 / 0x3e918c
//   GameClass::DrawCursorSpr (4) / DrawLayoutCursor   @ 0x3e8ddc, 0x3e8e64, 0x3e8ecc, 0x3e8f50 / 0x3e8064
//   MenuClass::DrawJob / DrawEquip / DrawWorldMap     @ 0x40a70c..0x40b7c4 / 0x40db44..0x40e7d0 / 0x40f640..0x40fcc0
//   MenuClass::DrawHelp / DrawHelpColumn / DrawHelpPage / DrawNameInput @ 0x405aa0 / 0x405abc / 0x405cdc / 0x40f4ac
//   MenuClass::DrawShop and its parts                 @ 0x407ca8..0x407eb0, 0x408324..0x409944
//
// layout.dat (GameClass+0x4de60): BE s16 count, then 14-byte records: +0 u8 kind, +1 s16 id, +3 s16 x, +5 s16 y, +7 u8 u,
// +8 u8 v, +9 s16 w, +0xb s16 h, +0xd u8 flags (bits 0-2 the x anchor 1 left / 2 centre / 4 right, bits 3-5 the y anchor
// 8 top / 0x10 middle / 0x20 bottom, bit 6 the text wraps in w, bit 7 the play time's ':' blinks).
// Kinds: 1 system message, 2 texture part, 3 window, 4 the user message, 5 a member text (GetUserMemberString), 6 the user
// animator, 7 play time, 8 user value, 9 layout cursor, 10 the 22 bits of a user value as icons, 11 an item, 12 the
// Equip page's numbers (MenuClass+0x308 / +0x33c), 13 a part of texture 1.
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <array>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string>
#include <vector>

#include "game/menu_class.h"
#include "game/menu_worldmap.h"

namespace ffd::game::menucls {

// The texts a page names.
class ViewTexts {
public:
    virtual ~ViewTexts() = default;
    virtual std::string Raw(int32_t n) = 0;                      // [GameClass+0x4de00][n]
    virtual std::string System(int32_t n, int32_t value) = 0;    // GameClass::GetSystemMessage(n) (value: user value 0)
    enum Table : int32_t { kItem, kMagic, kCommand, kPassive, kJob };
    virtual std::string Record(Table t, int32_t id, bool desc) = 0;  // the record's +0 (name) / +8 (description) text
    virtual std::string MapName(int32_t map) = 0;                // GameClass::GetMapName
    virtual std::string RosterName(int32_t member) = 0;          // MEMBER_STATUS +0
    virtual std::string Member(const uint8_t *member, int32_t user_value, int32_t k) = 0;  // GetUserMemberString
    virtual std::string ParseOneLine(const std::string &s) = 0;  // StrParseMessageOneLine
    // MtxFont::GetStringSizeR: the lines of s wrapped in w, and their height.
    virtual std::vector<std::string> Wrap(const std::string &s, int32_t w, int32_t *size_w, int32_t *size_h) = 0;
    virtual int32_t Width(const std::string &s) = 0;             // GameClass::stringWidth
    virtual int32_t GfxWidth(const std::string &s) = 0;          // MtxGraphics3D::GetStringWidth
    virtual int32_t WidthR(const std::string &s, int32_t w) = 0;  // MtxGraphics3D::GetStringWidthR
    virtual int32_t FontSize() = 0;                              // MtxGraphics3D::GetFontSize
    virtual float LineSize() = 0;                                // MtxFont +0x10
    virtual bool HasFont() = 0;                                  // [MtxGraphics3D+0x4b0]
    // Milestone 111. GetHelpMessageColumn / GetHelpMessageLine (no such line: NULL), FieldClass::GetMessageData.
    virtual std::optional<std::string> HelpTitle(int32_t /*column*/) { return {}; }
    virtual std::optional<std::string> HelpLine(int32_t /*column*/, int32_t /*page*/, int32_t /*line*/) { return {}; }
    virtual std::string Story(int32_t /*n*/) { return {}; }
};

// The draw commands (emu_view.py's codes) with their integer arguments.
enum ViewOp : int32_t {
    kVColor = 1,       // SetColor / setColor (rgba)
    kVFont = 2,        // MtxFont::SetSize(n, 0)
    kVText = 3,        // GameClass::drawString(text, x, y): the top left corner
    kVGfxText = 4,     // MtxGraphics3D::DrawString(text, x, y, anchor)
    kVImage = 5,       // DrawImage(texture, x, y, w, h, u, v)
    kVWindow = 6,      // GameClass::DrawWindow(x, y, w, h, alpha)
    kVBorder = 7,      // GameClass::DrawBorderWindow(x, y, w, h, alpha, lit, style, flag)
    kVFrame = 8,       // GameClass::DrawWindowFrame(style, x, y, w, h, alpha, colour)
    kVIcon = 9,        // GameClass::DrawIcon(icon, x, y, anchor, flip, alpha, colour)
    kVCell = 10,       // MtxAnmData::DrawUVData of the menu's cells (cell, x, y, anchor, flip, colour)
    kVAnm = 11,        // MtxAnmCtrl::Draw (animator id, x, y)
    kVSetAnime = 12,   // MtxAnmCtrl::SetAnimeID (animator id, n)
    kVLayoutCursor = 13,  // GameClass::DrawLayoutCursor(n, x, y)
    kVFill = 14,       // GameClass::FillRect(x, y, w, h)
    kVGfxFill = 15,    // MtxGraphics3D::FillRect with its own colour (rgba, x, y, w, h)
    kVScissor = 16,    // SetScissor(x, y, w, h)
    kVNoScissor = 17,
    kVBackground = 18,  // GameClass::DrawMenuBG
    kVWidget = 19,     // MenuClass::DrawWidget
    kVWidgetDraw = 20,  // MenuWidget::Draw of [MenuClass+0xc18]
    kVFace = 21,       // a member's head: (animator id, x, y, cell, colour)
    kVItemCtrl = 23,   // MenuClass::DrawMenuItemCtrl(n)
    // Milestone 111 (floats as their bits).
    kVShopBack = 24,   // MenuClass::DrawShopBg: windows (not ported; its texts: DrawShopTitles)
    kVIconAt = 25,     // GameClass::DrawIcon at a float place (icon, x, y, anchor, flip, alpha, colour)
    kVIconAnime = 26,  // GameClass::DrawIconAnime(anime, tick, x, y, anchor, flip, alpha, colour)
    kVMapPicture = 27,  // the world map's picture: Translate(x, y), Scale(sx, sy), DrawImage(texture 11, w, h)
    kVMapWidget = 28,  // MenuWidget::Draw of [MenuClass+0xc28] (0) / [+0xc30] (1)
    kVSprite = 29,     // SpriteClass::ImgUVSet's ten arguments
    kVGradient = 30,   // MtxGraphics3D::FillRect (x, y, w, h, its four corners' rgba) (Milestone 113)
};

class ViewSink {
public:
    virtual ~ViewSink() = default;
    virtual void Op(ViewOp op, std::initializer_list<int32_t> args) = 0;
    virtual void Text(ViewOp op, const std::string &s, std::initializer_list<int32_t> args) = 0;
    // What the next commands belong to (not part of the original; the port's pages find their content by it).
    virtual void Layout(int32_t /*record*/) {}              // a layout record (-1: after it)
    virtual void Row(int32_t /*kind*/, int32_t /*index*/) {}  // a row of a list (ViewRow), -1 after it
};
enum ViewRow : int32_t { kRowNone = -1, kRowItem, kRowSpell, kRowCommand, kRowAbility, kRowSlot, kRowTitle, kRowHelp, kRowButton, kRowEquip,
                         // Milestone 111: the Job page's grid, the level rewards, a stat now -> then, the shop's members, amounts,
                         // the world map's places / marks (the player: 0)
                         kRowJob, kRowLevel, kRowStat, kRowMember, kRowAmount, kRowPlace, kRowMark,
                         kRowSave };  // Milestone 113: a file of the save list

// The GameClass / global words the drawing reads or writes beside Menu and GameState.
struct ViewState {
    const std::vector<uint8_t> *layout = nullptr;  // layout.dat
    std::array<int32_t, 16> value{};               // GameClass+0x4df80 (SetUserValue)
    std::array<std::optional<std::string>, 16> message{};  // +0x4dfc0 (SetUserMessage)
    const uint8_t *member = nullptr;               // +0x4e040 (SetUserMember)
    std::array<int32_t, 8> anm{};                  // +0x4e048 (SetUserAnimation): animator ids
    int32_t ticks = 0;                             // +0x17540
    int32_t extra_rows = 0;                        // s_ListRowCountAdj (GOT 0x45ca80)
    int32_t map = 0;                               // FieldClass+0x5b4
    int32_t language = 0;                          // +0xc
    int64_t play_ms = 0;                           // +0x1a130
    bool no_suspend = false;                       // the byte [GOT 0x45cae8]
    int32_t small_help = -1;                       // GameClass+0x4de34: the help's row in the small font
    std::optional<std::string> name_prompt;        // [MenuClass+0x5e8] (the name input's question)
};

// What the world map page reads beside MenuClass (Milestone 111).
class ViewWorld {
public:
    virtual ~ViewWorld() = default;
    virtual const WorldMap &World() = 0;                    // MenuClass+0xc28..
    virtual bool Picture(int32_t *w, int32_t *h) = 0;       // GetTexture(11) +0x38 / +0x3c
    virtual const uint8_t *Constants() = 0;                 // field_constant.dat ([GameClass+0x44c90])
    virtual bool Flag(int32_t index) = 0;                   // FieldClass::IsFlagEnabled(0, index)
    // FieldClass::GetCharaOfEventID, IsCharaShow: the shown chara's cell (+0xc / +0x10).
    virtual bool CharaCell(int32_t event_id, int32_t *x, int32_t *y) = 0;
    virtual void PlayerCell(int32_t *x, int32_t *y) = 0;    // [FieldClass+0x9a68] +0xc / +0x10
};

struct View {
    Ctx &c;  // (DrawItem writes MenuClass+0x6cc.., DrawUseSelectChar the widget's entries)
    ViewState &s;
    ViewTexts &t;
    ViewSink &o;
    ViewWorld *world = nullptr;  // (DrawWorldMap)
};

int32_t GetLayoutDataParam(const ViewState &s, int32_t id, int32_t k);
void DrawLayoutData(View &v, int32_t id, int32_t dx, int32_t dy);
void DrawLayoutDataList(View &v, int32_t from, int32_t to, int32_t dx, int32_t dy);
void DrawString(View &v, const std::string &s, int32_t x, int32_t y, int32_t anchor);
void DrawStringMultiLine(View &v, const std::string &s, int32_t x, int32_t y, int32_t anchor, int32_t w);
void DrawPlayTime(View &v, int32_t seconds, int32_t x, int32_t y, bool colon);
void DrawCursor(View &v, int32_t x, int32_t y, int32_t flip, int32_t alpha, bool bob);
void DrawCursor(View &v, int32_t x, int32_t y, int32_t flip, int32_t alpha);
void DrawCursor(View &v, int32_t x, int32_t y, bool bob);
void DrawCursor(View &v, int32_t x, int32_t y);
void DrawMoveCursor(View &v, int32_t x, int32_t y, int32_t ticks);
void DrawLayoutCursor(View &v, int32_t n, int32_t x, int32_t y);  // 0 the hand, 1 up, 2 down, 3 left, 4 right
void DrawCursorSpr(View &v, int32_t x, int32_t y, int32_t a, int32_t b, int32_t c, bool bob);
void DrawCursorSpr(View &v, int32_t x, int32_t y, int32_t a, int32_t b, int32_t c);
void DrawCursorSpr(View &v, int32_t x, int32_t y, int32_t a, bool bob);
void DrawCursorSpr(View &v, int32_t x, int32_t y, int32_t a);
void DrawMemberInfo(View &v, const uint8_t *member, int32_t anm, int32_t x, int32_t y, int32_t kind);
void DrawMemberInfoSub(View &v, const uint8_t *member, int32_t anm, int32_t x, int32_t y);

void DrawMenu(View &v);
void DrawMainMenu(View &v, int32_t page);
void DrawStatus(View &v, const uint8_t *member, int32_t slot);
void DrawItem(View &v);
void DrawItemDetail(View &v, int32_t item);
void DrawMenuItem(View &v, int32_t item, int32_t count, int32_t x, int32_t y, int32_t anchor);  // item < 0: NULL
void DrawItemData(View &v, int32_t item, int32_t x, int32_t y);
void DrawMagic(View &v);
void DrawMagicHelp(View &v, int32_t magic, int32_t x, int32_t y);
void DrawUseSelectChar(View &v, bool all);
void DrawAbility(View &v);
int32_t DrawAbilityWindow(View &v, const uint8_t *member, int32_t x, int32_t y, int32_t sel, bool frame, bool content,
                          bool compact);
void DrawAbilityData(View &v, int32_t passive, int32_t x, int32_t y, int32_t color, int32_t anchor);  // < 0: NULL
void DrawPlayerIconList(View &v);
void DrawLR(View &v, int32_t record, bool always);
void DrawEdge(View &v, int32_t record);
void DrawEdge(View &v, int32_t x, int32_t y, int32_t w, int32_t h, bool style);
void DrawScrollCursor(View &v);

// Milestone 111 (game/menu_view_pages.cpp).
void DrawJob(View &v);
void DrawEquip(View &v);
void DrawHelp(View &v);
void DrawHelpColumn(View &v);
void DrawHelpPage(View &v);
void DrawNameInput(View &v);
void DrawConfig(View &v);  // Milestone 112 (lights the button whose help it shows)
void DrawWorldMap(View &v);
void DrawShop(View &v);
void DrawShopTitles(View &v);  // the texts of DrawShopBg (the shop's name, Buy / Sell and their colours), not its windows
void DrawShopTopMessage(View &v);
void DrawShopTopMoney(View &v);
void DrawShopTopCursor(View &v);
void DrawShopChara(View &v);
void DrawShopItemBuy(View &v);
void DrawShopItemSeal(View &v);
void DrawShopItemInfo(View &v);
void DrawShopItemEtcRightBuy(View &v);
void DrawShopItemEtcRightSeal(View &v);
void DrawShopItemCount(View &v);
void DrawShopItemConfirm(View &v);

extern bool g_cursor_canary;  // tools/parity: the hand does not bob
extern bool g_view_canary;  // tools/parity: a right-anchored layout text stands one pixel off

}  // namespace ffd::game::menucls
