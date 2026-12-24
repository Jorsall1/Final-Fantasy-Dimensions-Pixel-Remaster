// field_menu_name.cpp -- the name input's text field and page (MenuClass::NameInputFunc, VERIFIED in emu_flow, decides; its
// prompt and name: DrawNameInput's view). Android opens the system keyboard for the name (MtxTextInputControl); here a letter
// grid for the pad and the PC's keyboard stand for it: up to six characters, as StartInput asks.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: ENHANCEMENT the pad's letter grid (the name's rules are the verified page's)

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>

#include "audio/sound_system.h"
#include "game/field_menu.h"
#include "game/field_menu_session.h"
#include "game/imode_window.h"
#include "game/lang.h"
#include "game/menu_draw.h"
#include "game/pad_layout.h"
#include "game/text_room.h"
#include "platform/platform.h"
#include "render/bitmap_font.h"
#include "render/lang_font.h"

namespace ffd::game {

namespace {

using platform::Key;

constexpr int kRows = 5;
constexpr int kMax = 6;  // StartInput(the name, 6): characters
enum class Cmd { Page, Space, Delete, Default, Ok };
// One page of letters: five rows of one length, "　" (U+3000) = no letter there.
struct Page {
    const char *name;  // the page switch's label while another page shows
    const char *row[kRows];
};
constexpr Page kEnglish[] = {{"ABC", {"ABCDEFGHIJKLM", "NOPQRSTUVWXYZ", "abcdefghijklm", "nopqrstuvwxyz", "0123456789.-'"}}};
// (Milestone 221, PHASE3.md: the letters of system_message 213..222 / 225 / 226 -- the original's own kana keyboard -- in the syllabary's order)
constexpr Page kJapanese[] = {
    {"カナ", {"アカサタナハマヤラワガザダバパァャン", "イキシチニヒミ　リ　ギジヂビピィッヴ", "ウクスツヌフムユル　グズヅブプゥュ・", "エケセテネヘメ　レ　ゲゼデベペェ　ー", "オコソトノホモヨロヲゴゾドボポォョ！"}},
    {"かな", {"あかさたなはまやらわがざだばぱぁゃん", "いきしちにひみ　り　ぎじぢびぴぃっ　", "うくすつぬふむゆる　ぐずづぶぷぅゅ・", "えけせてねへめ　れ　げぜでべぺぇ　ー", "おこそとのほもよろをごぞどぼぽぉょ！"}},
    {"ABC", {"ABCDEFGHIJKLM", "NOPQRSTUVWXYZ", "abcdefghijklm", "nopqrstuvwxyz", "0123456789.-'"}}};

// (Milestone 222: the letters of the French texts; the accents in one page of their own)
constexpr Page kFrench[] = {{"ABC", {"ABCDEFGHIJKLM", "NOPQRSTUVWXYZ", "abcdefghijklm", "nopqrstuvwxyz", "0123456789.-'"}},
                            {"ÀÉÇ", {"ÀÂÄÇÉÈÊËÎÏÔÖŒ", "ÙÛÜ　　　　　　　　　　", "àâäçéèêëîïôöœ", "ùûü　　　　　　　　　　", "0123456789.-'"}}};

// (PHASE4.md: Spanish: its own letters in a page beside the English ones)
constexpr Page kSpanish[] = {{"ABC", {"ABCDEFGHIJKLM", "NOPQRSTUVWXYZ", "abcdefghijklm", "nopqrstuvwxyz", "0123456789.-'"}},
                             {"ÁÑÜ", {"ÁÉÍÓÚÜÑ　　　　　　", "　　　　　　　　　　　　　", "áéíóúüñ　　　　　　", "　　　　　　　　　　　　　", "0123456789.-'"}}};

// (Milestone 223: the characters of the game's own names in these languages -- the main characters' first, then the most frequent ones of its speakers --; any
// other character of the texts can be typed)
constexpr Page kChineseS[] = {{"字１", {"索尔艾吉斯达克塞拉纳哈特阿芭狄安娜格", "雷夫弗德多黑骑士玛托雅高文阵内菲亚假", "面男子大王之人的老主员小盗长兵声布希", "根海瓦音一丝乌凯利卢团女妃姆山巴帝戈", "旅水灵理田精美英野飞也代伊伯伽光兽博"}},
                              {"字２", {"厄古国塔屋店影摩松板比狼由皇矮罗者船", "萨蒂蛙行里青领首魔鸟丁不东中久亡亲们", "众优传作俘保僧儿兄八公冢冰制力加努卫", "历原受后和哲商土坦城备太奇奥妖姐娃孝", "学孩守宣家富尚岛崽川巫师幸幼庄库庭忍"}},
                              {"ABC", {"ABCDEFGHIJKLM", "NOPQRSTUVWXYZ", "abcdefghijklm", "nopqrstuvwxyz", "0123456789.-'"}}};
constexpr Page kChineseT[] = {{"字１", {"索爾艾吉斯達克塞拉納哈特阿芭狄安娜格", "雷夫弗德多黑騎士瑪托雅高文陣內菲亞假", "面男子大王之人的老長主員小盜兵布希根", "海瓦聲音一凱利團女妃姆山巴帝戈旅水烏", "理田盧精絲美英野靈飛也代伊伯伽光博厄"}},
                              {"字２", {"古國塔屋店影摩松比狼獸由皇矮羅者船蒂", "薩蛙行賊里闆青領首魔鳥丁不中久亚亡作", "俘保們備傳僧優兄兒八公内冨冰制力加努", "原受和哲商土坦城塚太奇奧妖姐娃孝孩學", "守宣家尚島崽川巫師幸幼庫庭後忍志性恩"}},
                              {"ABC", {"ABCDEFGHIJKLM", "NOPQRSTUVWXYZ", "abcdefghijklm", "nopqrstuvwxyz", "0123456789.-'"}}};
// (Korean: the letters, put together to syllables as they are picked, as a Korean keyboard does: AddJamo)
constexpr Page kKorean[] = {{"한글", {"ㄱㄴㄷㄹㅁㅂㅅㅇㅈㅊㅋㅌㅍ", "ㅎㄲㄸㅃㅆㅉ　　　　　　　", "ㅏㅑㅓㅕㅗㅛㅜㅠㅡㅣ　　　", "ㅐㅒㅔㅖㅘㅙㅚㅝㅞㅟㅢ　　", "0123456789.-'"}},
                            {"ABC", {"ABCDEFGHIJKLM", "NOPQRSTUVWXYZ", "abcdefghijklm", "nopqrstuvwxyz", "0123456789.-'"}}};

struct Keyboard {
    const Page *page;
    int pages;
    std::vector<Cmd> cmds;
};
// PARITY: ENHANCEMENT the letters of the language
const Keyboard &Keys() {
    static const Keyboard en{kEnglish, 1, {Cmd::Space, Cmd::Delete, Cmd::Default, Cmd::Ok}};
    static const Keyboard ja{kJapanese, 3, {Cmd::Page, Cmd::Space, Cmd::Delete, Cmd::Default, Cmd::Ok}};
    static const Keyboard fr{kFrench, 2, {Cmd::Page, Cmd::Space, Cmd::Delete, Cmd::Default, Cmd::Ok}};
    static const Keyboard es{kSpanish, 2, fr.cmds};
    static const Keyboard zhs{kChineseS, 3, ja.cmds}, zht{kChineseT, 3, ja.cmds}, ko{kKorean, 2, ja.cmds};
    switch (lang::Current()) {
        case fs::Language::Japanese: return ja;
        case fs::Language::French: return fr;
        case fs::Language::Spanish: return es;
        case fs::Language::ChineseS: return zhs;
        case fs::Language::ChineseT: return zht;
        case fs::Language::Korean: return ko;
        case fs::Language::English: default: return en;
    }
}
// PARITY: ENHANCEMENT the letter at a place ("" = none)
std::string LetterAt(const Keyboard &k, int page, int r, int c) {
    const std::string s = textroom::Letters(k.page[page].row[r], c, 1);
    return s == "　" ? std::string() : s;
}
int ColsOf(const Keyboard &k, int page) { return textroom::Glyphs(k.page[page].row[0]); }

// PARITY: ENHANCEMENT one UTF-8 character of three bytes and back (Hangul; 0: another one)
uint32_t CodeOf(const std::string &c) {
    if (c.size() != 3) return 0;
    const auto b = [&](size_t i) { return static_cast<uint32_t>(static_cast<unsigned char>(c[i])); };
    return (b(0) & 15u) << 12 | (b(1) & 63u) << 6 | (b(2) & 63u);
}
// PARITY: ENHANCEMENT see CodeOf
std::string Utf8(uint32_t u) { return {static_cast<char>(0xe0 | u >> 12), static_cast<char>(0x80 | (u >> 6 & 63u)), static_cast<char>(0x80 | (u & 63u))}; }

// A Korean letter `j` behind the name `t`: joined to its last syllable where the two make one (a first consonant and a vowel; a syllable and
// its last consonant, or the second half of a double one; a vowel after a last consonant takes that consonant along), else a letter of its own.
// PARITY: ENHANCEMENT the pad's Korean letters (Milestone 223)
std::string AddJamo(const std::string &t, const std::string &j) {
    static constexpr std::string_view kFirst = "ㄱㄲㄴㄷㄸㄹㅁㅂㅃㅅㅆㅇㅈㅉㅊㅋㅌㅍㅎ", kLast = "ㄱㄲㄳㄴㄵㄶㄷㄹㄺㄻㄼㄽㄾㄿㅀㅁㅂㅄㅅㅆㅇㅈㅊㅋㅌㅍㅎ";
    static constexpr struct { int a, b, both; } kDouble[] = {{1, 19, 3}, {4, 22, 5}, {4, 27, 6}, {8, 1, 9}, {8, 16, 10}, {8, 17, 11},
                                                             {8, 19, 12}, {8, 25, 13}, {8, 26, 14}, {8, 27, 15}, {17, 19, 18}};
    const auto place = [](std::string_view set, uint32_t u) {  // (-1: not in it)
        const size_t at = set.find(Utf8(u));
        return at == std::string_view::npos ? -1 : static_cast<int>(at / 3);
    };
    const int n = textroom::Glyphs(t);
    const uint32_t u = CodeOf(j), prev = n ? CodeOf(textroom::Letters(t, n - 1, 1)) : 0;
    const std::string head = n ? textroom::Letters(t, 0, n - 1) : std::string();
    const int vowel = u >= 0x314f && u <= 0x3163 ? static_cast<int>(u - 0x314f) : -1, last = place(kLast, u) + 1;
    const auto syllable = [](int first, int v, int end) { return Utf8(0xac00u + static_cast<uint32_t>((first * 21 + v) * 28 + end)); };
    if (vowel >= 0 && prev >= 0x3131 && prev <= 0x314e)
        if (const int first = place(kFirst, prev); first >= 0) return head + syllable(first, vowel, 0);
    if (prev >= 0xac00 && prev <= 0xd7a3) {
        const uint32_t s = prev - 0xac00;
        const int first = static_cast<int>(s / 588), v = static_cast<int>(s / 28 % 21), end = static_cast<int>(s % 28);
        if (vowel < 0 && end == 0 && last > 0) return head + syllable(first, v, last);
        for (const auto &d : kDouble) {
            if (vowel < 0 && end == d.a && last == d.b) return head + syllable(first, v, d.both);
            if (vowel >= 0 && end == d.both) return head + syllable(first, v, d.a) + syllable(place(kFirst, CodeOf(std::string(kLast.substr(static_cast<size_t>(d.b - 1) * 3, 3)))), vowel, 0);
        }
        if (vowel >= 0 && end > 0)
            return head + syllable(first, v, 0) + syllable(place(kFirst, CodeOf(std::string(kLast.substr(static_cast<size_t>(end - 1) * 3, 3)))), vowel, 0);
    }
    return t + j;
}
const render::Color kChosenYellow{248.f / 255.f, 248.f / 255.f, 0.f, 1.f};  // (THE T26 STYLE's chosen yellow)

}  // namespace

// MtxTextInputControl::StartInput(+0x5b0, 6): the hand starts at OK.
void StartLetters(PageSession &s) {
    s.letters.text = reinterpret_cast<const char *>(s.menu.m.data() + 0x5b0);
    s.letters.end = false;
    s.letters.row = kRows, s.letters.col = static_cast<int>(Keys().cmds.size()) - 1, s.letters.page = 0;
    platform::SetTextInput(true);
}

// MtxTextInputControl::Update: the keys.
void TickLetters(GameCore &game, PageSession &s) {
    PageSession::Letters &l = s.letters;
    PadInput &in = game.input();
    const Keyboard &k = Keys();
    const int kCols = ColsOf(k, l.page), kCmdCount = static_cast<int>(k.cmds.size());
    const auto add = [&](const std::string &c) {
        if (textroom::Glyphs(l.text) >= kMax) return game.PlayUi(audio::UiSound::Failed);
        if (c == " " && l.text.empty()) return;  // no leading space
        l.text += c;
        game.PlayUi(audio::UiSound::Select);
    };
    const auto letter = [&](const std::string &c) {
        const uint32_t u = CodeOf(c);
        if (u < 0x3131 || u > 0x3163) return add(c);  // (not a Korean letter)
        // (a syllable the font does not have is one no word uses: the letter stands alone and begins the next one -- "ik" + s, then u: "iksu")
        std::string t = AddJamo(l.text, c);
        for (int i = 0; i < textroom::Glyphs(t); ++i)
            if (const uint32_t x = CodeOf(textroom::Letters(t, i, 1)); x && !render::langfont::Find(x, false)) {
                t = l.text + c;
                break;
            }
        if (textroom::Glyphs(t) > kMax) return game.PlayUi(audio::UiSound::Failed);
        l.text = t;
        game.PlayUi(audio::UiSound::Select);
    };
    const auto erase = [&] {
        if (l.text.empty()) return game.PlayUi(audio::UiSound::Failed);
        l.text = textroom::Letters(l.text, 0, textroom::Glyphs(l.text) - 1);
        game.PlayUi(audio::UiSound::Cancel);
    };
    const auto leave = [&](int32_t pick) {
        while (!l.text.empty() && l.text.back() == ' ') l.text.pop_back();
        if (!lang::English()) std::printf("name entry: '%s'\n", l.text.c_str());
        l.end = true;
        l.pick = pick;
    };
    const auto turn = [&](int d) {
        l.page = (l.page + k.pages + d) % k.pages;
        if (l.row < kRows) l.col = std::min(l.col, ColsOf(k, l.page) - 1);
        while (l.row < kRows && LetterAt(k, l.page, l.row, l.col).empty()) --l.col;
        game.PlayUi(audio::UiSound::Select);
    };
    const pad::Row &pg = pad::Of(pad::Act::MenuPage);
    if (k.pages > 1 && (in.Pressed(pg.key) || in.Pressed(pg.key2))) return turn(in.Pressed(pg.key) ? -1 : 1);
    for (int i = 0, n = textroom::Glyphs(in.typed()); i < n; ++i) add(textroom::Letters(in.typed(), i, 1));  // (Enter = OK, Backspace = Delete)
    const bool left = in.Repeat(Key::Left);
    if (in.Repeat(Key::Up) || in.Repeat(Key::Down)) {
        do {
            l.row = (l.row + (in.Repeat(Key::Up) ? kRows : 1)) % (kRows + 1);
        } while (l.row < kRows && LetterAt(k, l.page, l.row, l.col).empty());
        if (l.row == kRows) l.col = std::min(l.col, kCmdCount - 1);
        game.PlayUi(audio::UiSound::Select);
    } else if (left || in.Repeat(Key::Right)) {
        const int n = l.row == kRows ? kCmdCount : kCols;
        do {
            l.col = (l.col + (left ? n - 1 : 1)) % n;
        } while (l.row < kRows && LetterAt(k, l.page, l.row, l.col).empty());
        game.PlayUi(audio::UiSound::Select);
    }
    if (in.Repeat(Key::Cancel)) erase();
    if (in.Pressed(Key::Menu)) return leave(0x162);
    if (in.Pressed(Key::Start)) return leave(0x163);
    if (!in.Pressed(Key::Confirm)) return;
    if (l.row < kRows) return letter(LetterAt(k, l.page, l.row, l.col));
    switch (k.cmds[static_cast<size_t>(l.col)]) {
        case Cmd::Page: return turn(1);
        case Cmd::Space: return add(" ");
        case Cmd::Delete: return erase();
        case Cmd::Default: return leave(0x162);
        case Cmd::Ok: default: return leave(0x163);  // (five commands: no other)
    }
}

void FieldMenu::DrawNamePage(GameCore &game, const MenuView &v, float ox, float oy) const {
    const PageSession::Letters &l = pages_->letters;
    render::BitmapFont::CountCursors(false);  // (the keyboard's letters stand alone)
    const render::BitmapFont &font = game.assets().font;
    const bool open = Word(0x40) == 1;
    const std::string name = open ? l.text : std::string(reinterpret_cast<const char *>(pages_->menu.m.data() + 0x5b0));
    const imode::FrameScreen screen("name");
    menu::Clear(game);
    // (M155, TEXT ROOM AND ONE FONT: the question's lines 22 apart from 14 under the box's top -- 6 i-mode px from the side frames --,
    //  the name's row under them, the box as tall as its lines; the letters' grid under it, the keys' hint in two lines below)
    std::string words;  // the question, its lines broken for the port's font
    for (const int32_t id : {0x15d, 0x15e})
        if (const MenuView::Entry *e = v.Find(id))
            for (const std::string &t : e->text) words += lang::BreakAnywhere() ? (words.empty() ? "" : "\n") + t : OneLine(t) + " ";
    std::vector<std::string> lines{""};
    const bool anywhere = lang::BreakAnywhere();
    if (anywhere) lines = lang::Wrap(words, 560.f);
    for (size_t at = 0; at < words.size() && !anywhere;) {
        const size_t end = std::min(words.find(' ', at), words.size());
        const std::string word = words.substr(at, end - at);
        if (!lines.back().empty() && menu::TextW(lines.back() + " " + word) > 560.f) lines.emplace_back();
        if (!word.empty()) lines.back() += (lines.back().empty() ? "" : " ") + word;
        at = end + 1;
    }
    // (T77, Milestone 176: the member's picture at the i-mode size -- 24 i-mode px tall -- beside the name's row, under the question's
    //  last line with 2 free i-mode px; the box grown to hold it with 3 free px over its frame. M155's box was name_top + 34 with the
    //  picture at 0.6.)
    const float name_top = 14.f + 22.f * static_cast<float>(lines.size()) + 4.f + 14.f, box_h = name_top + 46.f;
    DrawBox(game, ox + 20.f, oy, 600.f, box_h);
    float ly = oy + 24.f;
    for (const std::string &t : lines) PutText(game, t, ox + 38.f, ly, 564.f, menu::kWhite), ly += 22.f;
    for (const FieldMenuMember &m : members_)
        if (m.member == Word(0x5e0) && portrait_) portrait_(m.image, ox + 180.f, oy + name_top + 14.f, 1.f, 0);
    const Keyboard &k = Keys();
    const int kCols = ColsOf(k, l.page), kCmdCount = static_cast<int>(k.cmds.size()), letters = textroom::Glyphs(name);
    constexpr float kSlot = 26.f, kLine = 30.f;
    const float kCell = kCols > 13 ? 28.f : 38.f;
    const int slots = std::max(kMax, letters);  // (a default name may be longer)
    const float nx = ox + 220.f;
    for (int i = 0; i < slots; ++i) {  // one box a letter, the next one blinking
        const float sx = nx + kSlot * static_cast<float>(i);
        const bool next = open && i == letters && (l.age / 8) % 2 == 0;
        render::FillRect(sx + 3.f, oy + name_top + 20.f, kSlot - 6.f, 2.f, next ? kChosenYellow : menu::kGrey);
        if (i >= letters) continue;
        const std::string ch = textroom::Letters(name, i, 1);
        font.Draw(ch, std::floor(sx + (kSlot - menu::TextW(ch)) * 0.5f), oy + name_top, menu::kFont, menu::kWhite, menu::kShadow);
    }
    // (C3, Milestone 185: the hand never disappears -- on a letter row it stands in the grid's left margin pointing at the row, the
    //  chosen letter yellow; the grid 40 layout px in from the box so the hand clears the frame and the first letter)
    const float gx = ox + 80.f;
    float y = oy + box_h + 10.f;
    const float low = k.pages > 1 ? 4.f : 0.f;  // (Milestone 221: the commands 2 i-mode px lower, their hand off the kana above)
    const float grid_h = kLine * static_cast<float>(kRows) + 20.f + 28.f + low;
    DrawBox(game, ox + 40.f, y - 6.f, 560.f, grid_h);
    // (THE T26 STYLE, M153: the chosen letter / command black + yellow one i-mode pixel up-left; a letter's own hand would cover its
    //  neighbour in the 19 i-mode px grid: its row's hand stands in the margin (M185); the commands below have theirs)
    const auto cell = [&](const std::string &t, float x, float w, bool sel, bool hand) {
        const float tx = std::floor((x + (w - menu::TextW(t)) * 0.5f) * 0.5f) * 2.f, ty = y + 8.f;
        if (!sel) return font.Draw(t, tx, ty, menu::kFont, menu::kWhite, menu::kShadow);
        font.Draw(t, tx, ty, menu::kFont, {0.f, 0.f, 0.f, 1.f}, {0.f, 0.f, 0.f, 0.f});
        font.Draw(t, tx - 2.f, ty - 2.f, menu::kFont, kChosenYellow, {0.f, 0.f, 0.f, 0.f});
        if (hand) DrawHand(game, tx - 3.f, ty + 6.f, 1);
    };
    for (int r = 0; r < kRows; ++r, y += kLine) {
        for (int c = 0; c < kCols; ++c)
            cell(LetterAt(k, l.page, r, c), gx + kCell * static_cast<float>(c), kCell, open && l.row == r && l.col == c, false);
        if (open && l.row == r) DrawHand(game, gx - 2.f, y + 14.f, 1);
    }
    y += low;
    const float kCmdW = kCell * static_cast<float>(kCols) / static_cast<float>(kCmdCount);
    const auto word = [&](Cmd c) {
        switch (c) {
            case Cmd::Page: return std::string(k.page[(l.page + 1) % k.pages].name);
            case Cmd::Space: return lang::Tr("Space");
            case Cmd::Delete: return lang::Tr("Delete");
            case Cmd::Default: return lang::Tr("Default");
            case Cmd::Ok: default: return lang::Tr("OK");
        }
    };
    for (int c = 0; c < kCmdCount; ++c) cell(word(k.cmds[static_cast<size_t>(c)]), gx + kCmdW * static_cast<float>(c), kCmdW, open && l.row == kRows && l.col == c, true);
    if (!platform::PhoneRows())  // (Android: no keyboard)
        PutText(game, lang::Tr("Type, or pick letters."), ox + 56.f, oy + box_h + 4.f + grid_h + 16.f, 528.f, menu::kGrey);
    // (T106, Milestone 181: no key-hint line -- the keys are the Controls page's; the grid's commands do the same)
    render::BitmapFont::CountCursors(true);
}

}  // namespace ffd::game
