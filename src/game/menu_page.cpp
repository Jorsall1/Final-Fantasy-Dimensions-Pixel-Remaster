// menu_page.cpp -- see menu_page.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: VERIFIED emu_page (tools/parity/emu_page.py: unicorn, sequences on one state)

#include "game/menu_page.h"

#include <algorithm>

#include "game/battle_core.h"

namespace ffd::game::menucls {

bool g_page_canary = false;

namespace {

constexpr int32_t kGrey = static_cast<int32_t>(0x808080ffu), kLit = -1;
constexpr int32_t kOk = 0x64, kNo = 0x65, kBack = 0x67;  // GetDialogResult
constexpr int32_t kBackKey = 0x400000, kTouchBack = 0x186;

int32_t Add(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) + static_cast<uint32_t>(b)); }
int32_t Sub(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) - static_cast<uint32_t>(b)); }
int32_t Mul(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) * static_cast<uint32_t>(b)); }
int32_t Rem(int32_t a, int32_t n) { return n == 0 ? a : n == -1 ? 0 : a % n; }  // sdiv + msub
int32_t S16(const uint8_t *p) { return static_cast<int16_t>(p[0] | p[1] << 8); }
int32_t S32(const uint8_t *p) {
    return static_cast<int32_t>(static_cast<uint32_t>(p[0]) | static_cast<uint32_t>(p[1]) << 8 |
                                static_cast<uint32_t>(p[2]) << 16 | static_cast<uint32_t>(p[3]) << 24);
}

bool Key(Ctx &c, int32_t mask) { return c.h.Call(kKeyTrigger, {mask}) & 1; }
bool Repeat(Ctx &c, int32_t mask) { return c.h.Call(kKeyRepeat, {mask}) & 1; }
void Se(Ctx &c, int32_t n) { c.h.Call(kReserveSE, {n}); }
void Reset(Ctx &c) { c.h.Call(kResetWidget, {1, 1}); }
bool Back(Ctx &c) { return Key(c, kBackKey) || I32(c.menu.m, 0xba8) == kTouchBack; }
// GameClass::StartDialog(mode, NULL, system message n, 0x65, buttons, 1)
void Dialog(Ctx &c, int32_t n, int32_t mode, int32_t buttons) { c.h.Call(kStartDialog, {n, mode, 0x65, buttons, 1}); }

Menu::Choice *Item(Ctx &c, int32_t id) {  // MenuWidget::GetItem (nullptr: none)
    Menu::Choice &x = c.menu.choice[static_cast<size_t>(id - 0x1b4)];
    return x.on ? &x : nullptr;
}
void Light(Ctx &c, int32_t id, bool on) {
    Menu::Choice *x = Item(c, id);
    if (!x) return;
    x->b12 = on ? 1 : 0;
    x->w74 = on ? kLit : kGrey;
}

// The tune that plays, or the one reserved for the BGM channel.
int32_t CurrentTune(Ctx &c, int32_t now) {
    if (c.h.Call(kIsReserveTrack, {0}) & 1) return c.h.Call(kGetReserveSoundID, {0});
    return now;
}

struct Group {
    int32_t lo, hi;
    ConfigWord word;
};
constexpr Group kGroups[] = {{0x1b4, 0x1b7, kCfgPad},         {0x1b7, 0x1b9, kCfgMinimap},   {0x1b9, 0x1bb, kCfgBattleMode},
                             {0x1bb, 0x1bd, kCfgCursor},      {0x1bd, 0x1c3, kCfgBattleSpeed}, {0x1c3, 0x1c9, kCfgMessage},
                             {0x1cd, 0x1cf, kCfgScreen}};

// Config's items 0x1cf / 0x1d0: the tunes. False: the dialog "buy it first" is up.
bool PickTunes(Ctx &c, int32_t pick) {
    auto &cfg = c.menu.config;
    if (cfg[kCfgTunes] == 0 && pick == 1 && !(c.h.Call(kIsPaymentItemEnable, {5}) & 1)) {
        Light(c, 0x1cf, true);
        Light(c, 0x1d0, false);
        Dialog(c, 0x20d, 0, 2);
        SetI32(c.menu.m, 0x40, 2);
        return false;
    }
    if (pick == cfg[kCfgTunes]) return true;
    cfg[kCfgTunes] = pick;
    const int32_t tune = CurrentTune(c, c.menu.g104);
    if ((c.h.Call(kIsPaymentItemEnable, {5}) & 1) || (c.h.Call(kIsNoPaymentUseChipTuneBGM, {tune}) & 1))
        c.h.Call(kReserveBGM, {tune, 1});
    return true;
}

}  // namespace

// PARITY: VERIFIED MenuClass::ConfigFunc @ 0x4013d0..0x401968 (the table 0x319e2e); emu_page
void ConfigFunc(Ctx &c) {
    Image &m = c.menu.m;
    Host &h = c.h;
    auto &cfg = c.menu.config;
    h.Call(kReserveSoft, {0, 1});
    const int32_t wid = I32(m, 0xc20);
    if (wid == 0) return;
    const int32_t state = I32(m, 0x40);
    if (state == 1) {  // "Return to the title screen?"
        const int32_t r = h.Call(kGetDialogResult, {});
        if (r == kOk) {
            h.Call(kReserveBGM, {0, 0});
            h.Call(kSetWipe, {1, 0, 0});
        }
        if (r != kNo && r != kBack) return;
    }
    if (state == 2) {  // after the shop's dialog: the old sound is there now
        Light(c, 0x1cf, false);
        Light(c, 0x1d0, true);
        cfg[kCfgTunes] = 1;
        const int32_t tune = CurrentTune(c, c.menu.g104);
        if (h.Call(kIsNoPaymentUseChipTuneBGM, {tune}) & 1) h.Call(kReserveBGM, {tune, 1});
    }
    if (state == 1 || state == 2) {
        SetI32(m, 0x40, 0);
        h.Call(kSetRemainDialog, {0});
        return;
    }
    h.Call(kWidgetUpdate, {wid});
    if (const Menu::Choice *x = Item(c, 0x1d1); x && x->wa8 != cfg[kCfgBgmVolume]) {
        cfg[kCfgBgmVolume] = x->wa8;
        h.Call(kSetBGMVolume, {x->wa8});
    }
    if (const Menu::Choice *x = Item(c, 0x1d2); x && x->wa8 != cfg[kCfgSeVolume]) {
        cfg[kCfgSeVolume] = x->wa8;
        h.Call(kSetSEVolume, {x->wa8});
    }
    const Widget &w = c.menu.widget[static_cast<size_t>(wid) & 3];
    if (w.w40 == 1) {
        const int32_t id = w.w44;
        int32_t lo = 0, hi = 0;
        for (const Group &g : kGroups)
            if (id >= g.lo && id < g.hi) {
                lo = g.lo, hi = g.hi;
                cfg[g.word] = id - lo;
                if (g.word == kCfgScreen) h.Call(kSetFixScreen, {id != lo ? 1 : 0});
            }
        if (id == 0x1cf || id == 0x1d0) {
            if (!PickTunes(c, id - 0x1cf)) return;
            lo = 0x1cf, hi = 0x1d1;
        }
        if (id >= 0x18d && id <= 0x18f) {  // the page's tabs
            SetI32(m, 0x28, id - 0x18d);
            Reset(c);
        } else if (id == 0x1b1) {  // Help
            SetI32(m, 0x14, 11);
            return;
        } else if (id == 0x1b2) {  // Return to title
            Dialog(c, 0x34, 1, 2);
            h.Call(kSetRemainDialog, {1});
            SetI32(m, 0x40, 1);
            return;
        } else if (id == 0x1d1 || id == 0x1d2) {
            Se(c, 1);
        }
        for (int32_t i = lo; i < hi; ++i) Light(c, i, i == id);
    }
    if (I32(m, 0x40) != 0) return;
    if (Back(c)) {
        Se(c, 1);
        SetI32(m, 0x14, 0);
    }
}

// PARITY: VERIFIED MenuClass::SuspendFunc @ 0x401968..0x401b70; emu_page: "Quick save?" (message 0x27), the suspend image,
// "saved" (0x28) and the title, or "failed" (0x29) and the top page
void SuspendFunc(Ctx &c) {
    Image &m = c.menu.m;
    Host &h = c.h;
    const auto next = [&](int32_t state) {
        SetI32(m, 0x40, state);
        Reset(c);
    };
    switch (I32(m, 0x40)) {
        case 0:
            h.Call(kReserveSoft, {9, 1});
            Dialog(c, 0x27, 1, 2);
            h.Call(kSetRemainDialog, {1});
            h.Call(kSetDialogSelectSE, {0});
            next(1);
            break;
        case 1: {
            const int32_t r = h.Call(kGetDialogResult, {});
            if (r == kNo || r == kBack) {
                h.Call(kSetRemainDialog, {0});
                SetI32(m, 0x14, 0);
            } else if (r == kOk) {
                if (h.Call(kSaveSuspendData, {}) & 1) {
                    Se(c, 2);
                    Dialog(c, 0x28, 0, 0);
                    h.Call(kSetRemainDialog, {1});
                    next(2);
                } else {
                    Se(c, 3);
                    Dialog(c, 0x29, 0, 2);
                    SetI32(m, 0x14, 0);
                }
            }
            break;
        }
        case 2:
            h.Call(kReserveBGM, {0, 0});
            h.Call(kLoadSaveInfo, {});
            h.Call(kSetWipe, {1, 0, 0});
            break;
        default: break;
    }
}

// PARITY: VERIFIED MenuClass::SetHelp(int, int, int, bool) @ 0x405468..0x405538; emu_page
void SetHelp(Ctx &c, int32_t column, int32_t page, int32_t back, bool list) {
    Image &m = c.menu.m;
    c.h.Sprintf("SetHelp column=%d page=%d return=%d topStart=%d", {column, page, back, list ? 1 : 0});
    SetI32(m, 0x890, list ? 0 : column);
    SetI32(m, 0x894, list ? 0 : page);
    SetI32(m, 0x898, back);
    SetI32(m, 0x89c, list ? 1 : 0);
    SetI32(m, 0x88c, 0);
    SetI32(m, 0x888, list ? 1 : 2);
    SetI32(m, 0x8a0, std::max(list ? -6 : Sub(column, 6), 0));
    Reset(c);
    SetI32(m, 0x88c, I32(m, 0x888));
}

// PARITY: VERIFIED MenuClass::SetHelp() @ 0x405608..0x4056a4; emu_page
void SetHelp(Ctx &c) { SetHelp(c, 0, 0, 8, true); }
// PARITY: VERIFIED MenuClass::SetHelpDialog(int, int, bool) @ 0x405538..0x405608; emu_page
void SetHelpDialog(Ctx &c, int32_t column, int32_t page, bool list) { SetHelp(c, column, page, -1, list); }
// PARITY: VERIFIED MenuClass::SetHelpDialog() @ 0x4053cc..0x405468; emu_page
void SetHelpDialog(Ctx &c) { SetHelp(c, 0, 0, -1, true); }
// PARITY: VERIFIED MenuClass::HelpFuncStart @ 0x4056a4..0x405744; emu_page
bool HelpFuncStart(Ctx &c) {
    SetHelp(c);
    return false;
}

// PARITY: VERIFIED MenuClass::InitHelpReturn @ 0x3fa288..0x3fa30c; emu_page: back on the page the help was opened from
// (Config: its third tab)
void InitHelpReturn(Ctx &c) {
    Image &m = c.menu.m;
    const int32_t page = I32(m, 0x898);
    SetI32(m, 0x14, page);
    SetI32(m, 0x18, 0);
    SetI32(m, 0x10, page);
    c.h.Call(kInitMenuMode, {page, 0, 0});
    if (const int32_t next = I32(m, 0x44); next >= 0) {
        SetI32(m, 0x40, next);
        Reset(c);
    }
    SetI32(m, 0x44, -1);
    c.h.Call(kSetRemainDialog, {0});
    if (I32(m, 0x898) == 8) SetI32(m, 0x28, 2);
}

// PARITY: VERIFIED GameClass::GetHelpPageCount @ 0x3f3440..0x3f3470; emu_page: 17 lines a page
int32_t GetHelpPageCount(const Ctx &c, int32_t column) {
    return Add(c.menu.help_lines[static_cast<size_t>(column) & 15], g_page_canary ? 0 : 15) / 17;
}

// PARITY: VERIFIED GameClass::LoadHelp @ 0x3dd9b4..0x3ddb18; emu_page: the row's lines without its trailing empty ones
HelpText LoadHelp(const std::vector<std::pair<int16_t, int16_t>> &rows, const std::function<bool(int32_t)> &empty) {
    HelpText t;
    for (const auto &r : rows) {
        int32_t last = r.second;
        while (last >= r.first && empty(last)) --last;
        std::vector<int32_t> v;
        for (int32_t i = r.first; i <= last; ++i) v.push_back(i);
        v.push_back(-1);
        t.push_back(v);
    }
    return t;
}
// PARITY: VERIFIED GameClass::GetHelpMessageColumn @ 0x3f34c0..0x3f34ec; emu_page
int32_t GetHelpMessageColumn(const HelpText &t, int32_t column) {
    return column < static_cast<int32_t>(t.size()) ? t[static_cast<size_t>(column)][0] : -2;
}
// PARITY: VERIFIED GameClass::GetHelpMessageLine @ 0x3f34ec..0x3f353c; emu_page (17 lines a page; the first line is the title)
int32_t GetHelpMessageLine(const HelpText &t, int32_t column, int32_t page, int32_t line) {
    if (column >= static_cast<int32_t>(t.size())) return -2;
    const auto &v = t[static_cast<size_t>(column)];
    const int32_t i = page * 17 + line;
    return i < static_cast<int32_t>(v.size()) - 1 ? v[static_cast<size_t>(i + 1)] : -2;
}

// PARITY: VERIFIED MenuClass::HelpFuncPageReturn @ 0x405a58..0x405aa0; emu_page: to the list, or out when the help began on
// the page
bool HelpFuncPageReturn(Ctx &c) {
    Image &m = c.menu.m;
    Se(c, 1);
    const int32_t list = I32(m, 0x89c) & 1;
    SetI32(m, 0x88c, list);
    return list == 0;
}

// PARITY: VERIFIED MenuClass::HelpFuncPage @ 0x405928..0x405a58; emu_page
bool HelpFuncPage(Ctx &c) {
    Image &m = c.menu.m;
    if (Repeat(c, 0x150070)) {
        const int32_t dir = Repeat(c, 0x10010) ? -1 : 1;
        const int32_t n = GetHelpPageCount(c, I32(m, 0x890));
        if (Repeat(c, 0x100020) && Add(I32(m, 0x894), dir) == n) return HelpFuncPageReturn(c);
        if (GetHelpPageCount(c, I32(m, 0x890)) < 2) return false;
        SetI32(m, 0x894, Rem(Add(Add(n, dir), I32(m, 0x894)), n));
        Se(c, 1);
        return false;
    }
    return Back(c) && HelpFuncPageReturn(c);
}

// PARITY: VERIFIED MenuClass::HelpFuncColumn @ 0x405744..0x405928; emu_page (row 14 opens the privacy page)
bool HelpFuncColumn(Ctx &c) {
    Image &m = c.menu.m;
    if (Key(c, 0x100020) || I32(m, 0xba8) == Add(I32(m, 0x890), 0x4e20)) {
        if (I32(m, 0x890) == 14) c.h.Call(kWebTo, {});
        else SetI32(m, 0x88c, 2);
        Se(c, 1);
        return false;
    }
    if (Repeat(c, 0xa0104)) {
        const int32_t dir = Repeat(c, 0x20004) ? -1 : 1;
        const int32_t n = c.menu.help_columns;
        SetI32(m, 0x890, Rem(Add(Add(n, dir), I32(m, 0x890)), g_page_canary ? n + 1 : n));
        Se(c, 1);
        return false;
    }
    if (Back(c)) {
        Se(c, 1);
        SetI32(m, 0x88c, 0);
        if (I32(m, 0x898) == -1) return true;
        SetI32(m, 0x14, 12);
        return false;
    }
    if (const int32_t pick = I32(m, 0xbac); pick >= 0x4e20) SetI32(m, 0x890, Sub(pick, 0x4e20));
    return false;
}

// PARITY: VERIFIED MenuClass::HelpFunc @ 0x401dec..0x401f10; emu_page
bool HelpFunc(Ctx &c) {
    Image &m = c.menu.m;
    c.h.Call(kReserveSoft, {0, 1});
    if (I32(m, 0x888) != I32(m, 0x88c)) {
        SetI32(m, 0x888, I32(m, 0x88c));
        SetI32(m, 0x894, 0);
        Reset(c);
    }
    switch (I32(m, 0x888)) {
        case 0: return HelpFuncStart(c);  // (the same body, inlined)
        case 1: return HelpFuncColumn(c);
        case 2: return HelpFuncPage(c);
        default: return true;
    }
}

// PARITY: VERIFIED MenuClass::InitMemoryEditInfo @ 0x403818..0x403828; emu_page
void InitMemoryEditInfo(Ctx &c) { std::fill_n(c.menu.m.begin() + 0x868, 0x20, uint8_t{0}); }

// PARITY: VERIFIED MenuClass::CreateMemoryList @ 0x403a14..0x403c30; emu_page: the four members' models (0, 3, 1, 2) in
// the animators 8..11
void CreateMemoryList(Ctx &c) {
    Image &m = c.menu.m;
    InitMemoryEditInfo(c);
    static constexpr int32_t kMember[4] = {0, 3, 1, 2};
    for (int32_t i = 0; i < 4; ++i) {
        const size_t k = static_cast<size_t>(8 + i);
        const int32_t anm = I32(m, 0x748 + 8 * k);
        if (i > 0) SetI32(m, 0x86c, i);
        const int32_t model =
            c.h.Call(kReadPlayerJobModel, {kMember[i], anm, 0x13 + i, I32(m, 0x808 + 4 * k), 1, 0, 0, 1});
        c.h.Call(kSetAnimeID, {anm, 0x10});
        SetI32(m, 0x808 + 4 * k, model);
        SetI32(m, 0x54 + 4 * k, 8 + i);
        c.h.Call(kSetAnimeID, {anm, 0});
    }
    SetI32(m, 0x86c, 4);
}

// PARITY: VERIFIED MenuClass::UpdateMemoryParam @ 0x4038b0..0x403a14; emu_page: the items are used up, the party's five
// stats raised, every member's numbers made again
void UpdateMemoryParam(Ctx &c) {
    Image &m = c.menu.m;
    btl::AddItem(c.g, c.g.item_order[static_cast<size_t>(I32(m, 0x28))], Sub(0, I32(m, 0x884)));
    for (int32_t k = 0; k < 5; ++k)
        if (c.h.Call(kCheckMemory, {k}) & 1) c.h.Call(kSetMemory, {k, I32(m, 0x870 + 4 * static_cast<size_t>(k))});
    for (int32_t i = 0; i < c.g.member_count; ++i) c.h.Call(kSetMemberEquipStatusId, {i});
}

// PARITY: VERIFIED MenuClass::SetMemoryEditDialogConfirm @ 0x403828..0x403888; emu_page
void SetMemoryEditDialogConfirm(Ctx &c) {
    Dialog(c, 0x15c, 1, 2);
    c.h.Call(kSetDialogSelectSE, {2});
}

// PARITY: VERIFIED MenuClass::GetItemMemoryParam @ 0x403888..0x4038b0; emu_page
int32_t GetItemMemoryParam(Ctx &c, int32_t item) { return S16(GetItemData(c, item) + 0x38); }

// PARITY: VERIFIED MenuClass::IsItemDetailEnable @ 0x403c30..0x403c5c; emu_page
bool IsItemDetailEnable(const uint8_t *item) { return item && item[0x10] != 0xf && item[0x10] - 1u < 0x17u; }

// PARITY: VERIFIED MenuClass::InitWidget @ 0x406520..0x406578; emu_page
void InitWidget(Ctx &c, bool state) {
    Image &m = c.menu.m;
    std::fill_n(m.begin() + 0x8a4, 0x300, uint8_t{0});
    if (!state) return;
    std::fill_n(m.begin() + 0xba4, 0x14, uint8_t{0});
    m[0xbcc] = 0;
    std::fill_n(m.begin() + 0xbec, 0x18, uint8_t{0});
    SetI32(m, 0xc08, 0);
}

// PARITY: VERIFIED MenuClass::SetScroll @ 0x406650..0x4066d8; emu_page
void SetScroll(Ctx &c, int32_t layout, int32_t row_h, int32_t columns, int32_t w) {
    Image &m = c.menu.m;
    SetI32(m, 0xbec, layout);
    SetI32(m, 0xbf0, Add(c.h.Call(kGetLayoutDataParam, {layout, 3}), 2));
    SetI32(m, 0xbf8, Sub(c.h.Call(kGetLayoutDataParam, {layout, 7}), 4));
    SetI32(m, 0xbf4, row_h);
    SetI32(m, 0xbfc, columns);
    SetI32(m, 0xc00, w);
}

// PARITY: VERIFIED MenuClass::SetScrollPotision @ 0x411688..0x4116cc; emu_page
void SetScrollPotision(Ctx &c, int32_t v) {
    Image &m = c.menu.m;
    const int32_t max = Sub(Mul(I32(m, 0xbf4), I32(m, 0xbe8)), I32(m, 0xbf8));
    SetI32(m, 0xbe4, v);
    if (max < v) {
        SetI32(m, 0xbe4, max);
        SetI32(m, 0xc08, 0);
    }
    if (I32(m, 0xbe4) < 0) {
        SetI32(m, 0xbe4, 0);
        SetI32(m, 0xc08, 0);
    }
}

// PARITY: VERIFIED MenuClass::ShopItemDetailFunc @ 0x406344..0x406520; emu_page: the Save key (or its button 0x18b) on an
// item that has details opens them; true while they have the input
bool ShopItemDetailFunc(Ctx &c, int32_t item) {
    Image &m = c.menu.m;
    if (m[0x303]) {
        if (Key(c, kBackKey) || c.menu.touch10 || Key(c, -1)) {
            Se(c, 1);
            Reset(c);
            m[0x303] = 0;
        }
        return true;
    }
    if (c.g.shop[0] != 0) return false;  // (a magic shop)
    if (!IsItemDetailEnable(GetItemData(c, item))) return false;
    c.h.Call(kReserveSoft, {12, 1});
    if (!Key(c, 0x200000) && I32(m, 0xba8) != 0x18b) return false;
    Se(c, 1);
    InitWidget(c, true);
    c.h.Call(kAddWidget, {0x18b, 7});
    c.h.Call(kAddWidget, {kTouchBack, 7});
    SetScroll(c, 0x153, 0x2c, 1, 0x10000);
    m[0x303] = 1;
    SetI32(m, 0x304, item);
    return true;
}

// PARITY: VERIFIED emu_page: MenuClass::check_jobMaster @ 0x40290c..0x402968
bool CheckJobMaster(const uint8_t *member, int32_t job) {
    return member && (member[0xbc] & 1) && static_cast<int8_t>(member[0xc4 + static_cast<size_t>(job)]) > 0x13;
}

// PARITY: VERIFIED emu_page: MenuClass::check_jobAllMaster @ 0x402968..0x402a38: every job but the first two that the
// member may take
bool CheckJobAllMaster(Ctx &c, const uint8_t *member) {
    const auto &jobs = c.g.t->jobs;
    for (size_t j = 2; j < jobs.size() / 0x98; ++j)
        if ((jobs[j * 0x98 + 0x10] & member[0x32]) && !CheckJobMaster(member, static_cast<int32_t>(j))) return false;
    return true;
}

// PARITY: VERIFIED emu_page: MenuClass::check_equipAbility @ 0x403024..0x40303c
bool CheckEquipAbility(const Ctx &c, const uint8_t *member) { return I32(c.menu.m, 0x3d0) != (S32(member + 0x12c) & 7); }

// PARITY: VERIFIED MenuClass::IsAbilityChangeEnable @ 0x40303c..0x40305c; emu_page
bool IsAbilityChangeEnable(const uint8_t *member) { return (member[0xbc] & 1) || S16(member + 0x302) > 0; }

// PARITY: VERIFIED GameClass::GetLvParam @ 0x3e35d0..0x3e3694; emu_page
int32_t GetLvParam(const ability::GameState &g, int32_t level, int32_t kind) {
    const uint8_t *r = g.t->levels.data() + 9 * static_cast<std::ptrdiff_t>(level);
    switch (kind) {
        case 0: return static_cast<int8_t>(r[2]) * 256 + r[3];
        case 1: return static_cast<int8_t>(r[4]) * 256 + r[5];
        case 2: return r[6];
        case 3:
            return static_cast<int32_t>(static_cast<uint32_t>(r[7]) << 24 | static_cast<uint32_t>(r[8]) << 16 |
                                        static_cast<uint32_t>(r[9]) << 8 | r[10]);
        default: return 0;
    }
}

namespace {

std::string Pad(int32_t v, size_t n) {  // "%<n>d"
    std::string s = std::to_string(v);
    return s.size() < n ? std::string(n - s.size(), ' ') + s : s;
}

// One job of a member as the texts read it.
struct JobView {
    const uint8_t *m, *job;
    int32_t j;
    bool levels;        // the job has job levels (+0x91 bit 0)
    int32_t lv, top;    // the member's level in it, the highest it can reach now
    JobView(const ability::GameState &g, const uint8_t *member, int32_t k)
        : m(member), job(g.t->jobs.data() + static_cast<std::ptrdiff_t>(k) * 0x98), j(k), levels((job[0x91] & 1) != 0),
          lv(static_cast<int8_t>(m[0xc4 + k])), top(static_cast<int8_t>(m[0xd8 + k])) {}
    bool Grows() const { return levels && lv <= 19 && lv < top; }
    int32_t Have() const { return S16(m + 0xec + 2 * j); }
    int32_t Needs() const { return S16(job + 0x2c + 2 * lv); }
};

}  // namespace

// PARITY: VERIFIED GameClass::GetUserMemberString @ 0x3e7b88..0x3e7f7c (the table 0x3199dd); emu_page
std::string GetUserMemberString(const ability::GameState &g, const uint8_t *member, int32_t picked_job, int32_t k,
                                MemberNames &names) {
    static const std::string kNone = "----";
    constexpr int32_t kMaster = 0x69;
    if (!member || k < 0 || k > 0x23) return {};
    const int32_t own = member[0x34];
    const auto word = [member](size_t o) { return std::to_string(S32(member + o)); };
    const int32_t level = static_cast<int8_t>(member[0x114]);
    switch (k) {
        case kTextName: return names.Name();
        case kTextJob: return names.JobName(own);
        case kTextLevel: return std::to_string(level + 1);
        case kTextHp: return word(0x118);
        case kTextMaxHp: return word(0x1f0);
        case kTextMp: return word(0x11c);
        case kTextMaxMp: return word(0x1f4);
        case kTextExp: return word(0x38);
        case kTextExpToNext:
            return level > 0x61 ? names.System(0x77) : std::to_string(Sub(GetLvParam(g, level + 1, 3), S32(member + 0x38)));
        case kTextMasterPoints: return word(0xc0);
        case kTextAttack: {
            const int32_t str = S32(member + 0x1f8), lv = level + 1;
            const int32_t quarter = (lv + static_cast<int32_t>((static_cast<uint32_t>(lv) & 0xc000u) >> 14)) >> 2;
            const int32_t s = str < 100 ? str : static_cast<int32_t>((static_cast<uint32_t>(str) - 100u) >> 1) + 100;
            return std::to_string(Add(Add(Add(S32(member + 0x20c), quarter), s), 3));
        }
        case kTextJobLevel: case 10: {
            const JobView v(g, member, k == 10 ? picked_job : own);
            if (v.levels) return v.lv < 20 ? std::to_string(v.lv) : names.System(kMaster);
            return v.j == 1 && (member[0xbc] & 1) && static_cast<int8_t>(member[0xc5]) >= 20 ? names.System(kMaster) : "--";
        }
        case kTextJobPoints: case 11: {
            const JobView v(g, member, k == 11 ? picked_job : own);
            return v.Grows() ? std::to_string(v.Have()) : kNone;
        }
        case kTextJobNeeds: case 12: {
            const JobView v(g, member, k == 12 ? picked_job : own);
            return v.Grows() ? std::to_string(v.Needs()) : kNone;
        }
        case kTextJobToNext: {
            const JobView v(g, member, own);
            return v.Grows() ? std::to_string(v.Needs() - v.Have()) : kNone;
        }
        case kTextJobPair: case 14: {
            const JobView v(g, member, k == 14 ? picked_job : own);
            if (v.Grows()) return Pad(v.Have(), 4) + names.System(3) + Pad(v.Needs(), 4);
            return names.System(12) + names.System(3) + names.System(12);
        }
        case kTextJobOf20: case 18: {
            const JobView v(g, member, k == 18 ? picked_job : own);
            return v.levels ? Pad(v.lv, 2) + "/20" : kNone;
        }
        case kTextJobLevelMax: case 34: {
            const JobView v(g, member, k == 34 ? picked_job : own);
            return v.levels ? std::to_string(v.top) : "--";
        }
        default: return word(0x1f0 + 4 * static_cast<size_t>(k - kTextStat0));
    }
}

}  // namespace ffd::game::menucls
