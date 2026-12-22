// menu_flow.cpp -- see menu_flow.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: GLUE MenuClass image access

#include "game/menu_flow.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "game/field_party.h"
#include "game/font_wrap.h"

namespace ffd::game::menucls {

bool g_flow_canary = false;

namespace {

// PARITY: GLUE-ADAPTER little-endian image reads / writes
int64_t P64(const Image &m, size_t off) {
    int64_t v;
    std::memcpy(&v, m.data() + off, 8);
    return v;
}
// PARITY: GLUE-ADAPTER little-endian image reads / writes
void SetP64(Image &m, size_t off, int64_t v) { std::memcpy(m.data() + off, &v, 8); }
// PARITY: GLUE-ADAPTER 32-bit wrapping arithmetic
int32_t Add(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) + static_cast<uint32_t>(b)); }
// PARITY: GLUE-ADAPTER 32-bit wrapping arithmetic
int32_t Sub(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) - static_cast<uint32_t>(b)); }
// PARITY: GLUE-ADAPTER 32-bit wrapping arithmetic
int32_t Mul(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) * static_cast<uint32_t>(b)); }
// PARITY: GLUE-ADAPTER animator i's id
int32_t Anm(const Image &m, int32_t i) { return static_cast<int32_t>(P64(m, 0x748 + 8 * static_cast<size_t>(i))); }
// PARITY: GLUE-ADAPTER word i of a table
size_t At(size_t table, int32_t i) { return table + 4 * static_cast<size_t>(i); }
// PARITY: GLUE-ADAPTER a member record
uint8_t *Mem(Ctx &c, int32_t id) {
    static std::array<uint8_t, ability::kMemberSize> none;
    if (id < 0 || id >= ability::kRosterSize) return none.data();
    return c.g.roster[static_cast<size_t>(id)].data();
}
// PARITY: GLUE-ADAPTER the party slot's member (the VERIFIED party functions on the state's party)
int32_t MemberID(Ctx &c, int32_t slot) { return party::GetPartyMemberID({&c.g.party, c.g.party_slots.data(), nullptr}, slot); }
// PARITY: GLUE-ADAPTER the party slot's member (the VERIFIED party functions on the state's party)
int32_t MemberData(Ctx &c, int32_t slot) { return party::GetPartyMemberData({&c.g.party, c.g.party_slots.data(), nullptr}, slot); }
// PARITY: GLUE-ADAPTER MEMBER_STATUS +0x134: the row (0 front, 1 back)
int32_t Row(Ctx &c, int32_t id) { return ability::S32(Mem(c, id) + 0x134); }
// PARITY: GLUE-ADAPTER MEMBER_STATUS +0x134: the row (0 front, 1 back)
void SetRow(Ctx &c, int32_t id, int32_t v) { std::memcpy(Mem(c, id) + 0x134, &v, 4); }
// PARITY: GLUE-ADAPTER the calls' short forms
void SE(Ctx &c, int32_t n) { c.h.Call(kReserveSE, {n}); }
// PARITY: GLUE-ADAPTER the calls' short forms
void Reset(Ctx &c) { c.h.Call(kResetWidget, {1, 1}); }
// PARITY: GLUE-ADAPTER the calls' short forms
bool Key(Ctx &c, int32_t mask) { return c.h.Call(kKeyTrigger, {mask}) & 1; }
// PARITY: GLUE-ADAPTER the calls' short forms
bool Repeat(Ctx &c, int32_t mask) { return c.h.Call(kKeyRepeat, {mask}) & 1; }
// PARITY: GLUE-ADAPTER an entry of a widget item by its id
WidgetEntry &Entry(Ctx &c, int32_t id) {
    static WidgetEntry none;
    none = {};
    return id >= 0 && id < static_cast<int32_t>(c.menu.entry.size()) ? c.menu.entry[static_cast<size_t>(id)] : none;
}
// PARITY: GLUE-ADAPTER ReadPlayerJobModel(member, animator, texture, the model id, 1, a, b, 1) and what every caller stores after it
int32_t Model(Ctx &c, int32_t member, int32_t i, int32_t texture, int32_t a, int32_t b, int32_t keep) {
    return c.h.Call(kReadPlayerJobModel, {member, Anm(c.menu.m, i), texture, I32(c.menu.m, At(0x808, i)), keep, a, b, 1});
}
// PARITY: GLUE-ADAPTER __strcpy_chk into the name buffer (+0x5b0, 0x25 bytes)
void SetName(Image &m, const std::string &s) {
    const size_t n = std::min<size_t>(s.size(), 0x24);
    std::memcpy(m.data() + 0x5b0, s.data(), n);
    m[0x5b0 + n] = 0;
}

}  // namespace

// The party's order and rows. Sub mode 0: the first member, 1: the second (+0x28 the first's place): another place swaps the
// two, the same one changes the row. A drag of a row (more than 24 units across) or Left / Right sets the row itself.
// PARITY: VERIFIED MenuClass::FormationFunc @ 0x400c74..0x4013d0 (FieldClass::SwapPartyMember a hook); emu_flow
void FormationFunc(Ctx &c) {
    Image &m = c.menu.m;
    if (I32(m, 0x40) > 1) return;
    c.h.Call(kReserveSoft, {0, 1});
    const int32_t wid = static_cast<int32_t>(P64(m, 0xc10));
    if (wid != 0) {
        c.h.Call(kGetItem, {wid, 0});
        const bool second = I32(m, 0x40) == 1;
        for (size_t i = 0; i < 8; ++i) {
            WidgetEntry &e = Entry(c, c.menu.item.b0[i]);
            e.b8 = e.f;
            e.b9 = second && I32(m, 0x28) == static_cast<int32_t>(i);
        }
        const Widget &w = c.menu.widget[static_cast<size_t>(wid) < c.menu.widget.size() ? static_cast<size_t>(wid) : 0];
        if (w.w40 == 1) {
            if ((c.h.Call(kGetItem, {wid, 0}) & 1) && c.menu.item.d0 == w.w48) {  // the row is dragged
                if (MemberID(c, w.w4c) == -1) return;
                const int32_t id = MemberData(c, w.w4c);
                float y = 0.f;
                const float x = c.h.CallF(kCalcTouchMove, {}, &y);
                if (!(std::fabs(y) < 24.f)) return;
                if (x < -24.f ? Row(c, id) != 1 : !(x > 24.f) || Row(c, id) != 0) return;
                SetRow(c, id, x < -24.f ? 0 : 1);
                SE(c, 1);
                return;
            }
            SetI32(m, 0x24, w.w48);
            if (I32(m, 0x40) == 0) {  // the first pick
                SE(c, 1);
                SetI32(m, 0x40, 1);
                SetI32(m, 0x28, I32(m, 0x24));
                Reset(c);
                return;
            }
            const int32_t a = I32(m, 0x24), b = I32(m, 0x28);
            if (MemberID(c, a) == -1 && MemberID(c, b) == -1) {  // two empty places
                SE(c, 3);
                InitMenuItemCtrlSelectParam(c, 0);
                return;
            }
            SE(c, 1);
            if (a == b) {
                const int32_t id = MemberID(c, a);
                SetRow(c, id, Row(c, id) ^ 1);
            } else {
                c.h.Call(kReserveSoft, {0, 0});
                SetI32(m, 0x48, 0);
                SetI32(m, 0x4c, Mul(std::abs(Sub(a, b)), 3));
                const int32_t ra = MemberID(c, a) != -1 ? Row(c, MemberID(c, a)) : 0;
                const int32_t rb = MemberID(c, b) != -1 ? Row(c, MemberID(c, b)) : 0;
                c.h.Call(kSwapPartyMember, {a, b});
                const int32_t t = I32(m, At(0x54, a));
                SetI32(m, At(0x54, a), I32(m, At(0x54, b)));
                SetI32(m, At(0x54, b), t);
                // Each member keeps the own row.
                if (MemberID(c, a) != -1) SetRow(c, MemberID(c, a), g_flow_canary ? ra : rb);
                if (MemberID(c, b) != -1) SetRow(c, MemberID(c, b), g_flow_canary ? rb : ra);
            }
            SetI32(m, 0x28, -1);
            SetI32(m, 0x40, 0);
            Reset(c);
            InitMenuItemCtrlSelectParam(c, 0);
            return;
        }
    }
    if (Key(c, 0x400000) || I32(m, 0xba8) == 0x186) {  // back
        const int32_t sub = I32(m, 0x40);
        if (sub == 1) {
            SE(c, 1);
            SetI32(m, 0x40, 0);
            SetI32(m, 0x28, -1);
            Reset(c);
        } else if (sub == 0) {
            SE(c, 1);
            SetI32(m, 0x14, 0);
        }
        return;
    }
    const auto step = [&](int32_t d) {
        SE(c, 1);
        SetI32(m, 0x24, Add(I32(m, 0x24), d) % 8);
    };
    const auto row = [&](int32_t to) {
        const int32_t id = MemberID(c, I32(m, 0x24));
        if (id == -1 || I32(m, 0x40) != 0 || Row(c, id) != (to ^ 1)) return;
        SE(c, 1);
        SetRow(c, id, to);
    };
    if (Repeat(c, 0x20004)) return step(7);
    if (Repeat(c, 0x80100)) return step(1);
    if (Key(c, 0x40040)) return row(1);
    if (Key(c, 0x10010)) return row(0);
    const int32_t at = I32(m, 0xbac);  // a touch over place n
    if (static_cast<uint32_t>(at) >> 3 == 0x9c4u) SetI32(m, 0x24, Sub(at, 0x4e20));
}

// PARITY: VERIFIED MenuClass::NameInputFunc @ 0x401c50..0x401dec (MtxTextInputControl hooks, Length_MLS real); emu_flow
bool NameInputFunc(Ctx &c) {
    Image &m = c.menu.m;
    const int32_t sub = I32(m, 0x40);
    if (sub == 1) {  // the text field is open
        if (c.menu.text_input) {
            c.h.Call(kTextUpdate, {});
            if (!(c.h.Call(kTextIsEnd, {}) & 1)) return false;
            const std::string t = c.h.InputText();
            if (font::Length_MLS(t.c_str()) <= 6) SetName(m, t);
            c.h.Call(kTextEnd, {});
        }
        SetI32(m, 0x40, 0);
        Reset(c);
        return false;
    }
    if (sub != 0) return false;
    const int32_t pick = I32(m, 0xba8);
    if (pick == 0x162) {  // Default
        SE(c, 1);
        SetName(m, c.menu.name_default);
    } else if (pick == 0x163) {  // OK
        const char *name = reinterpret_cast<const char *>(m.data() + 0x5b0);
        const size_t n = strnlen(name, 0x30);
        if (n == 0) {
            SE(c, 3);
            return false;
        }
        SE(c, 2);
        uint8_t *p = Mem(c, I32(m, 0x5e0));
        std::memcpy(p, name, n);
        p[n] = 0;
        return true;
    } else if (c.menu.touch10) {  // a tap on the name
        c.h.Call(kTextStart, {6});
        c.menu.text_input = true;
        SetI32(m, 0x40, 1);
        Reset(c);
    }
    return false;
}

// PARITY: VERIFIED MenuClass::MenuEnd @ 0x3f79f8..0x3f7b80 (MenuWidget, MtxAnmCtrl, DisposeImage, operator delete hooks); emu_flow
void MenuEnd(Ctx &c) {
    Image &m = c.menu.m;
    m[0] = 0;
    const auto id = [&m](size_t off) { return static_cast<int32_t>(P64(m, off)); };
    if (id(0xc40)) c.h.Call(kDelete, {id(0xc40)});  // the world map's lists
    for (const size_t off : {size_t{0xc30}, size_t{0xc28}})
        if (const int32_t w = id(off)) c.h.Call(kWidgetDtor, {w}), c.h.Call(kDelete, {w});
    std::memset(m.data() + 0xc28, 0, 0x38);
    const float one[4] = {1.f, 1.f, 0.f, 0.f};
    std::memcpy(m.data() + 0xc60, one, 16);
    for (int32_t i = 0; i < 22; ++i) ReleaseMenuImage(c, i);
    if (Anm(m, 22)) c.h.Call(kAnmRelease, {Anm(m, 22)});
    std::memset(m.data() + 0x748, 0, 0xc0);
    for (const size_t off : {size_t{0xc10}, size_t{0xc18}, size_t{0xc20}}) {
        const int32_t w = id(off);
        if (!w) continue;
        c.h.Call(kWidgetFinalize, {w});
        c.h.Call(kWidgetDtor, {w});
        c.h.Call(kDelete, {w});
        SetP64(m, off, 0);
    }
    c.h.Call(kReleaseMemoryList, {6});
}

// PARITY: VERIFIED MenuClass::InitMenuItemCtrlSelectParam @ 0x3f8b5c..0x3f8d10 (MenuWidget hooks); emu_flow
void InitMenuItemCtrlSelectParam(Ctx &c, int32_t k) {
    const int32_t wid = GetMenuItemCtrl(c, k);
    if (wid == 0) return;
    c.h.Call(kResetActiveItem, {wid});
    if (k != 0) return;
    const bool a = c.h.Call(kGetItem, {wid, 0}) & 1, b = c.h.Call(kGetItem, {wid, 1}) & 1;
    if (!a || !b) return;
    for (int32_t i = 0; i < 8; ++i) {
        WidgetEntry &p = Entry(c, c.menu.item.b0[static_cast<size_t>(i)]);
        p.f = p.b8 = p.b9 = 0;
        if (c.menu.active_party_count <= i) p.bb = 0;
        WidgetEntry &q = Entry(c, c.menu.item1.b0[static_cast<size_t>(i)]);
        q.f = q.b4 = 0;
    }
    c.menu.item1.p50 = 0;
    c.menu.item.c8 = 0;
    c.menu.item1.c8 = 0;
    c.h.Call(kSyncScroll, {});
}

// PARITY: VERIFIED MenuClass::UpdateMenuItemCtrl @ 0x3f8d10..0x3f8d2c; emu_flow
void UpdateMenuItemCtrl(Ctx &c, int32_t k) {
    if (const int32_t wid = GetMenuItemCtrl(c, k)) c.h.Call(kWidgetUpdate, {wid});
}

// PARITY: VERIFIED MenuClass::GetMenuItemCtrl @ 0x3f7c68..0x3f7c84; emu_flow
int32_t GetMenuItemCtrl(const Ctx &c, int32_t k) {
    return static_cast<uint32_t>(k) > 2u ? 0 : static_cast<int32_t>(P64(c.menu.m, 0xc10 + 8 * static_cast<size_t>(k)));
}

// PARITY: VERIFIED MenuClass::ReadMenuImage_All @ 0x3f8f74..0x3f907c (ReadPlayerJobModel a hook); emu_flow
void ReadMenuImageAll(Ctx &c, const int32_t *list, int32_t n, bool flag) {
    for (int32_t i = 0; i < n; ++i)
        if (list[i] != -1) ReadMenuImage(c, 0, i, true, 0, true, flag);
}

// PARITY: VERIFIED MenuClass::ReadMenuImage @ 0x3f92f8..0x3f93f8 (ReadPlayerJobModel a hook); emu_flow
void ReadMenuImage(Ctx &c, int32_t member, int32_t i, bool party, int32_t save, bool a, bool b) {
    if (member == -1) return;
    Image &m = c.menu.m;
    const int32_t id = party ? MemberID(c, i) : kSaveMemberBase + save * 8 + i % 8;
    const int32_t looks = party ? ability::S32(Mem(c, id) + 0x120) : c.h.Call(kSaveMemberWord, {save, i % 8, 0x120});
    const int32_t r = Model(c, id, i, i + 0xb, b, looks & 0x80, a);
    c.h.Call(kSetAnimeID, {Anm(m, i), 0});
    SetI32(m, At(0x808, i), r);
    SetI32(m, At(0x54, i), i);
}

// PARITY: VERIFIED MenuClass::ReadMenuImage2 @ 0x3fa200..0x3fa280 (ReadPlayerJobModel a hook); emu_flow
void ReadMenuImage2(Ctx &c, int32_t member, int32_t texture, int32_t i) {
    Image &m = c.menu.m;
    const int32_t r = Model(c, member, i, texture, 0, 0, 1);
    c.h.Call(kSetAnimeID, {Anm(m, i), 0x10});
    SetI32(m, At(0x808, i), r);
    SetI32(m, At(0x54, i), i);
}

// PARITY: VERIFIED MenuClass::ReadPartyEditImage @ 0x411568..0x411624 (ReadPlayerJobModel a hook); emu_flow
void ReadPartyEditImage(Ctx &c) {
    for (int32_t i = 0; i < ability::kRosterSize; ++i) {
        ReadMenuImage2(c, i, i + 0xb, i);
        c.h.Call(kSetAnimeID, {Anm(c.menu.m, i), 0});
    }
}

// PARITY: VERIFIED MenuClass::ReleaseMenuImage @ 0x3f7c00..0x3f7c60; emu_flow
void ReleaseMenuImage(Ctx &c, int32_t i) {
    c.h.Call(kDisposeImage, {i + 0xb});
    SetI32(c.menu.m, At(0x808, i), -1);
    if (const int32_t a = Anm(c.menu.m, i)) c.h.Call(kAnmRelease, {a});
}

// PARITY: VERIFIED MenuClass::set_windowListData @ 0x3f8ac0..0x3f8b5c; emu_flow
std::array<int32_t, 4> WindowListData(Ctx &c, int32_t record) {
    std::array<int32_t, 4> r{};
    const int32_t k[4] = {2, 3, 6, 7};
    for (size_t i = 0; i < 4; ++i) r[i] = c.h.Call(kGetLayoutDataParam, {record, k[i]});
    return r;
}

// PARITY: VERIFIED MenuClass::set_jobStatusList @ 0x4028b4..0x40290c; emu_flow
void SetJobStatusList(Ctx &c, const uint8_t *member, int32_t which) {
    std::memcpy(c.menu.m.data() + (which == 0 ? 0x308 : 0x33c), member + 0x1d4, 28);
}

// PARITY: VERIFIED MenuClass::set_equipAbility @ 0x403018..0x403024; emu_flow
uint32_t EquipAbilityBits(const uint8_t *member) { return member[0x12c] & 7u; }

// PARITY: VERIFIED MenuClass::IsSelect @ 0x4026c4..0x402750 (jump table 0x319e7d; IsSaveEnabled a hook); emu_flow
bool IsSelect(Ctx &c, int32_t command, bool now) {
    if (!((static_cast<uint32_t>(I32(c.menu.m, 0x1c)) >> (command & 31)) & 1)) return false;
    if (command < 1 || command > 10) return false;
    const bool demo = now && c.menu.e3_mode != 0;
    if (command == 9) return !demo;
    if (command == 10) return !demo && (c.h.Call(kIsSaveEnabled, {}) & 1);
    return true;
}

// PARITY: VERIFIED MenuClass::ScrollTo @ 0x4037e8..0x403818; emu_flow
void ScrollTo(Ctx &c, int32_t row) {
    Image &m = c.menu.m;
    const int32_t h = I32(m, 0xbf4), now = I32(m, 0xbe4), top = Mul(h, row), low = Sub(Add(top, h), I32(m, 0xbf8));
    if (now > top) SetI32(m, 0xbe4, top);
    else if (now < low) SetI32(m, 0xbe4, low);
}

// PARITY: VERIFIED MenuClass::InitHelpInfo @ 0x4053ac..0x4053cc; emu_flow
void InitHelpInfo(Ctx &c) {
    std::memset(c.menu.m.data() + 0x888, 0, 0x1c);
    SetI32(c.menu.m, 0x89c, 1);
}

// PARITY: VERIFIED MenuClass::GetFreeSlotTop @ 0x3f952c..0x3f9548; emu_flow
int32_t GetFreeSlotTop(const uint8_t *member) { return ability::S16(member + 0x302) < 1 ? 0 : ability::S16(member + 0x2f4); }

// PARITY: VERIFIED MenuClass::SetProcess @ 0x3f95fc..0x3f9610; emu_flow
void SetProcess(Ctx &c, int32_t sub, bool a) {
    SetI32(c.menu.m, 0x40, sub);
    c.h.Call(kResetWidget, {a, 1});
}

// PARITY: VERIFIED MenuClass::ChangeMode @ 0x3f7c60..0x3f7c68; emu_flow
void ChangeMode(Ctx &c, int32_t page) { SetI32(c.menu.m, 0x14, page); }

// PARITY: VERIFIED MenuClass::SetNameInputSelectStr @ 0x3fa280..0x3fa288; emu_flow
bool SetNameInputSelectStr(int32_t) { return true; }

// PARITY: VERIFIED MenuClass::Set_MenuAnimation @ 0x4110e4..0x4110f4; emu_flow
void SetMenuAnimation(Ctx &c, int32_t i, int32_t anime) { c.h.Call(kSetAnimeID, {Anm(c.menu.m, i), anime}); }

// PARITY: VERIFIED MenuClass::GetFusionInfo @ 0x410ffc..0x411064 (the records' names through `name`); emu_flow
std::string GetFusionInfo(int32_t kind, int32_t id, const std::function<std::string(int32_t, int32_t)> &name) {
    return kind == 1 || kind == 2 ? name(kind, id) : std::string();
}

// PARITY: VERIFIED MenuClass::Draw_MenuAnimation @ 0x409c00..0x409c30 (GameClass::DrawAnime a hook); emu_flow
std::array<float, 2> MenuAnimationPlace(int32_t x, int32_t y) { return {static_cast<float>(Add(x, 8)), static_cast<float>(Add(y, 12))}; }

}  // namespace ffd::game::menucls
