// battle_draw.cpp -- the battle scene's teardown and draw (BattleClass::BattleSceneEnd, BattleSceneDraw,
// BattleDraw, BattleResultDraw, BattleMenuDraw, DrawMenuActCursor, DrawBattleMenu*), Milestone 58. Every
// function is checked against the original under unicorn by tools/parity/emu_btldraw.py (the callees
// recorded as call streams, the BattleClass image and the MtxGraphics3D colour compared).
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: GLUE BattleClass image access

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>

#include "game/battle_core.h"

namespace ffd::game::btl {

namespace {

// PARITY: GLUE-ADAPTER little-endian image reads / writes
int32_t S32(const uint8_t *p) { return ability::S32(p); }
// PARITY: GLUE-ADAPTER little-endian image reads / writes
uint64_t U64(const uint8_t *p) {
    uint64_t v = 0;
    for (int i = 7; i >= 0; --i) v = v << 8 | p[i];
    return v;
}
// PARITY: GLUE-ADAPTER little-endian image reads / writes
float F32(const uint8_t *p) {
    float f;
    std::memcpy(&f, p, 4);
    return f;
}
// PARITY: GLUE-ADAPTER little-endian image reads / writes
void W16(uint8_t *p, uint16_t v) {
    p[0] = static_cast<uint8_t>(v);
    p[1] = static_cast<uint8_t>(v >> 8);
}
// PARITY: GLUE-ADAPTER little-endian image reads / writes
void W64(uint8_t *p, uint64_t v) {
    for (int i = 0; i < 8; ++i) p[i] = static_cast<uint8_t>(v >> (8 * i));
}
// PARITY: GLUE-ADAPTER fcvtzs w, s: float -> s32, saturating (NaN 0)
int32_t FToI(float f) {
    if (f != f) return 0;
    if (f >= 2147483648.0f) return INT32_MAX;
    if (f <= -2147483648.0f) return INT32_MIN;
    return static_cast<int32_t>(f);
}
// PARITY: GLUE-ADAPTER the bytes a stored address resolves to (an image BTLACT, else Battle::mem)
const uint8_t *At(const Battle &bt, uint64_t p, size_t n) {
    const int k = bt.ActorOf(p);
    if (k >= 0) return &bt.b[kActBase + static_cast<size_t>(k) * kActSize];
    if (bt.ext_act && p == bt.ext_ptr) return bt.ext_act;
    return bt.Mem(p, n);
}
// PARITY: GLUE-ADAPTER GameClass::GetColor @ 0x3dc444 (r << 24 | g << 16 | b << 8 | a, unmasked)
uint32_t GetColor(int32_t r, int32_t g, int32_t b, int32_t a) {
    return static_cast<uint32_t>(g) << 16 | static_cast<uint32_t>(r) << 24 | static_cast<uint32_t>(b) << 8 |
           static_cast<uint32_t>(a);
}

// BattleDraw's two MtxSpriteManager::SetEffect walks over GetEfcManager()'s list (0x385478 /
// 0x3854a8): every shown (+0x19) effect of layer (+0x11c) <= 6, then >= 7.
// PARITY: VERIFIED BattleClass::BattleDraw's effect-list loops @ 0x385470..0x38549c / 0x3854a0..0x3854cc; emu_btldraw
void EfcPass(const Battle &bt, Gfx &g, bool upper) {
    for (uint64_t e = g.EfcHead(); e != 0;) {
        const uint8_t *p = bt.Mem(e, 0x120);
        if (!p) break;
        if (p[0x19]) {
            const int32_t layer = S32(p + 0x11c);
            if (upper ? layer >= 7 : layer <= 6) g.SpriteSetEffect(e, S32(p + 0x11c));
        }
        e = U64(p + 8);
    }
}

// The acting member's cursor (DrawMenuActCursor's body, inlined in BattleDraw at 0x3854d8): the
// sprite object's position (+0xb8 + +0xc4, +0xbc + +0xc8 truncated), mirrored around 0x1ea on a
// back attack (+0x7de8 bit 2).
// PARITY: VERIFIED BattleClass::DrawMenuActCursor @ 0x387714..0x387784 (BattleDraw 0x3854d8..0x385544); emu_btldraw
void ActCursor(const Battle &bt, Gfx &g) {
    const uint8_t *B = bt.b.data();
    const uint64_t ap = U64(B + 0x6e20);
    if (!ap) return;
    const uint8_t *a = At(bt, ap, kActSize);
    if (!a) return;
    const uint8_t *o = bt.Mem(U64(a + 0x648), 0xcc);
    if (!o || !o[0x8e]) return;
    const int32_t flags = S32(B + 0x7de8);
    const int32_t x = FToI(F32(o + 0xb8) + F32(o + 0xc4));
    const int32_t y = FToI(F32(o + 0xbc) + F32(o + 0xc8));
    const int32_t fx = (flags & 4) == 0 ? x : static_cast<int32_t>(0x1eau - static_cast<uint32_t>(x));
    g.DrawBtlIconAnime(1, S32(B + 0x6e10), (flags >> 2) & 1, static_cast<float>(fx), static_cast<float>(y), 0xa0);
}

// PARITY: GLUE-ADAPTER [+0x6e70] + k * 0x50 (the target widgets) / the acting BTLACT's +0x478 widget
uint64_t TargetWidget(const Battle &bt) {
    const uint8_t *B = bt.b.data();
    const uint8_t *a = At(bt, U64(B + 0x6e20), kActSize);
    const int64_t k = a ? S32(a + 0x478) : 0;
    return U64(B + 0x6e70) + static_cast<uint64_t>(k * 0x50) + 0x50;
}

}  // namespace

// PARITY: VERIFIED BattleClass::BattleSceneEnd @ 0x38310c..0x38330c (_FREE, the effect work, the script
// buffer, MenuWidget::Finalize / ~MenuWidget / ~MenuItem, JobsMenuListControl::Release, operator delete /
// delete[] hooks); emu_btldraw
void BattleSceneEnd(Battle &bt) {
    uint8_t *B = bt.b.data();
    Hooks &h = *bt.h;
    W16(B + 0x7d78, 0x100);
    for (int64_t i = 0; i < S32(B + 0x7d88); ++i) {
        uint8_t *slot = bt.Mem(U64(B + 0x7d80) + static_cast<uint64_t>(8 * i), 8);
        if (!slot) continue;
        const uint64_t p = U64(slot);
        if (!p) continue;
        h.FreeMem(p);
        W64(slot, 0);
    }
    if (const uint64_t list = U64(B + 0x7d80)) h.FreeMem(list);
    std::memset(B + 0x7d80, 0, 0x10);
    h.ReleaseEffectWork();
    h.ScriptBufferRelease();
    W64(B + 0x8bb8, 0);
    {  // +0x6e35 = [[[+0x6e40] +0xb0] +8] +0x12 (the auto button's state)
        const uint8_t *menu = bt.Mem(U64(B + 0x6e40), 0xb8);
        const uint8_t *items = menu ? bt.Mem(U64(menu + 0xb0), 0x10) : nullptr;
        const uint8_t *item = items ? bt.Mem(U64(items + 8), 0x13) : nullptr;
        B[0x6e35] = item ? item[0x12] : 0;
    }
    const uint64_t main = U64(B + 0x6e38);
    h.MenuWidgetFinalize(main);
    if (main) {
        h.MenuWidgetDtor(main);
        h.OperatorDelete(main);
    }
    for (int k = 0; k < 6; ++k) h.MenuWidgetFinalize(U64(B + 0x6e70) + 0x50 * static_cast<uint64_t>(k));
    if (const uint64_t w = U64(B + 0x6e70)) {
        const uint8_t *c = bt.Mem(w - 8, 8);
        const uint64_t n = c ? U64(c) : 0;
        for (uint64_t i = n; i > 0; --i) h.MenuWidgetDtor(w + (i - 1) * 0x50);
        h.OperatorDeleteArray(w - 8);
    }
    for (int k = 0; k < 6; ++k) h.ListControlRelease(U64(B + 0x6e50) + 0x120 * static_cast<uint64_t>(k));
    if (const uint64_t w = U64(B + 0x6e50)) {
        const uint8_t *c = bt.Mem(w - 8, 8);
        const uint64_t n = c ? U64(c) : 0;
        for (uint64_t i = n; i > 0; --i) h.MenuItemDtor(w + (i - 1) * 0x120);
        h.OperatorDeleteArray(w - 8);
    }
}

// PARITY: VERIFIED BattleClass::BattleSceneDraw @ 0x384fd8..0x385240 (jump table 0x3180ee; MATH_MIN /
// MATH_MAX / GetColor inlined); emu_btldraw
void BattleSceneDraw(const Battle &bt, Gfx &g) {
    const uint8_t *B = bt.b.data();
    const uint32_t state = static_cast<uint32_t>(S32(B + 0x6de8));
    switch (state) {
        case 0:
            g.color = 0xffffffffu;
            g.FillRect(0, 0, 0x280, 0x180);
            break;
        case 1: {
            // (10 - +0x6df0) * 255 / 10 (32-bit, truncating), clamped to 0..255.
            const uint32_t d = 10u - static_cast<uint32_t>(S32(B + 0x6df0));
            const int32_t v = static_cast<int32_t>((d << 8) - d) / 10;
            const int32_t a = std::max(0, std::min(0xff, v));
            BattleDraw(bt, g);
            g.color = GetColor(0xff, 0xff, 0xff, a);
            g.FillRect(0, 0, 0x280, 0x180);
            break;
        }
        case 2: BattleDraw(bt, g); break;
        case 3:
            BattleDraw(bt, g);
            BattleResultDraw(bt, g);
            break;
        case 5: {
            BattleDraw(bt, g);
            g.GSetColor(GetColor(0, 0, 0, 0xa0), true);
            g.GFillRect(0, 0, 0x280, 0x180);
            g.DrawWindow(0xf0, 0xa8, 0xa0, 0x30, 0xa0);
            g.GSetColor(0xffffffffu, true);
            g.DrawString(g.MenuText(0x13), 0x140, 0xc0, 0x12, true);  // [GameClass+0x4de00] +0x98
            const int32_t t = bt.game_17568 / 8;
            g.DrawIcon(t % 2 + 4, 397.0f, 213.0f, 0x24, 0, 0xa0, -0x100);
            break;
        }
        default: break;  // 4 and > 5: nothing
    }
}

// PARITY: VERIFIED BattleClass::BattleDraw @ 0x385244..0x3855c8 (the managers / BattleClass leaf draws hooks); emu_btldraw
void BattleDraw(const Battle &bt, Gfx &g) {
    const uint8_t *B = bt.b.data();
    g.SetDepthTest(false);
    g.DrawBtlBg();
    g.SetDepthTest(false);
    g.PushMatrix();
    if (B[0x7de8] & 4) {  // a back attack mirrors the field
        g.Flip(1);
        g.Translate(-490.0f, 0.0f, 0.0f);
    }
    g.ParticleDraw();
    g.SpriteReset();
    g.SpriteSetAnimeManager();
    g.SpriteSetObjctManager();
    EfcPass(bt, g, false);
    g.SpriteSort();
    g.SpriteDraw();
    if (S32(B + 0x6de8) > 1) g.StatusDispDraw();
    g.SpriteReset();
    EfcPass(bt, g, true);
    g.SpriteSort();
    g.SpriteDraw();
    g.PopMatrix();
    const float ta = F32(B + 0xe0);
    if (ta > 0.0f) {  // the screen tint (+0xd4 r, +0xd8 g, +0xdc b, +0xe0 a)
        const int32_t gg = FToI(F32(B + 0xd8) * 255.0f), r = FToI(F32(B + 0xd4) * 255.0f);
        const int32_t b = FToI(F32(B + 0xdc) * 255.0f), a = FToI(ta * 255.0f);
        g.color = static_cast<uint32_t>(gg) << 16 | static_cast<uint32_t>(r) << 24 | static_cast<uint32_t>(b) << 8 |
                  static_cast<uint32_t>(a);
        g.FillRect(0, 0, 0x280, 0x180);
    }
    g.ScreenEffectDraw(0x7c, 0, 0, 0x280, 0x180);
    if (B[0x7c6c]) g.TopMessageDraw();
    if (B[0x7d78]) {
        g.BottomMsgDraw();
    } else {
        if (B[0x6e0d]) ActCursor(bt, g);
        if (B[0x7c4c]) {
            g.DrawPlayerParamWindowTargetMode();
        } else if (B[0x6e0d] && static_cast<uint32_t>(S32(B + 0x6e18)) - 2u <= 3u) {
            g.DrawSkillInfoWindow();
        } else {
            g.DrawPlayerParamWindow();
            g.DrawEnemyParamWindow();
        }
        if (B[0x6e0c] && B[0x6e0d] && S32(B + 0x6dfc) == 2) BattleMenuDraw(bt, g);
    }
    g.MenuWidgetDraw(U64(B + 0x6e38));
    if (S32(B + 0x6dfc) == 3) g.BattleScaduleWinDraw();
    g.ScreenEffectDraw(0xa8, 0, 0, 0x280, 0x180);
    g.SetDepthTest(true);
}

// PARITY: GLUE-ADAPTER the NUL-terminated text at a stored char * (Battle::mem; "" when unmapped)
static std::string CStrAt(const Battle &bt, uint64_t p) {
    std::string s;
    for (uint64_t i = 0; i < 0x400; ++i) {
        const uint8_t *c = bt.Mem(p + i, 1);
        if (!c || !*c) break;
        s.push_back(static_cast<char>(*c));
    }
    return s;
}

// PARITY: VERIFIED BattleClass::BottomMsgDraw @ 0x3874cc..0x387704 (DrawWindow / MtxFont::SetSize / SetColor /
// DrawString / GetIconSize / DrawIcon hooks); emu_btldraw op 11
void BottomMsgDraw(const Battle &bt, Gfx &g) {
    const uint8_t *B = bt.b.data();
    g.DrawWindow(0, 0x113, 0x280, 0x6d, 0xff);
    g.FontSetSize(0x14);
    g.GSetColor(0xffffffffu, false);
    for (int64_t j = 0; j < 4; ++j) {
        const int64_t i = static_cast<int64_t>(S32(B + 0x7d8c)) + j;  // ldursw + j; the compare is 32-bit
        if (!(static_cast<int32_t>(static_cast<uint32_t>(i)) < S32(B + 0x7d88))) break;
        const uint8_t *slot = bt.Mem(U64(B + 0x7d80) + static_cast<uint64_t>(i) * 8u, 8);
        g.DrawString(slot ? CStrAt(bt, U64(slot)) : std::string(), 0x78, 0x11f + 0x16 * static_cast<int32_t>(j), 9,
                     true);
    }
    g.FontSetSize(0x10);
    if (B[0x7d79] || S32(B + 0x7da4) > 0) return;
    if (!B[0x7da8] && (!U64(B + 0x7d80) || !(S32(B + 0x7d8c) < S32(B + 0x7d88)))) return;
    g.GetIconSize(0x95);
    const int32_t v = S32(B + 0x7d9c);
    const uint32_t adj = static_cast<uint32_t>(v < 0 ? v + 7 : v);  // add #7 / csel lt, then bic .. lsr #2
    const int32_t y = static_cast<int32_t>(2u & ~(adj >> 2)) + 0x17a;
    g.DrawIcon(0x95, 580.0f, static_cast<float>(y), 0x24, 0, 0xff, -0x100);
}

// PARITY: VERIFIED BattleClass::BattleResultDraw @ 0x3855cc..0x385810 (GetItemData's kind byte from the item table, its name through Gfx::ItemName); emu_btldraw
void BattleResultDraw(const Battle &bt, Gfx &g) {
    const uint8_t *B = bt.b.data();
    g.DrawWindow(0, 0, 0x280, 0x20, 0xa0);
    g.GSetColor(0xffffffffu, false);
    g.DrawString(g.SystemMessage(0x108), 0x140, 0x10, 0x12, false);
    g.DrawWindow(0x30, 0x35, 0x220, 0xc8, 0xa0);
    for (int i = 0; i < 10; ++i) {
        const int32_t id = S32(B + kDropItems + 4 * static_cast<size_t>(i));
        const int32_t n = S32(B + kDropItemNums + 4 * static_cast<size_t>(i));
        if (id < 1 || n < 1) continue;
        const int32_t x = (i & 1) == 0 ? 0x48 : 0x158;
        if (static_cast<uint32_t>(id) > 0x27fu) continue;
        const int32_t y = (i >> 1) * 0x27 + 0x48;
        const uint8_t kind = bt.g->t->items[static_cast<size_t>(id) * 0x60 + 0x10];
        g.GSetColor(0xffffffffu, true);
        if (kind < 0x18) g.DrawIcon(kind * 2 + 0x3a, static_cast<float>(x), static_cast<float>(y), 0x11, 0, 0xff, -0x100);
        g.DrawString(g.ItemName(id), x + 0x10, y, 0x11, true);
        g.DrawValueString(n, x + 0xe0, y, 0x14);
    }
    const int32_t fade = S32(B + 0x6df8);
    if (fade > 0) {
        g.GSetColor(GetColor(0, 0, 0, fade), true);
        g.GFillRect(0, 0, 0x280, 0x180);
    }
}

// PARITY: VERIFIED BattleClass::BattleMenuDraw @ 0x388740..0x3888a4 (jump table 0x318102); emu_btldraw
void BattleMenuDraw(const Battle &bt, Gfx &g) {
    const uint8_t *B = bt.b.data();
    if (B[0x7c4c]) {
        if (!g.SelectTargetDrawOverride()) SelectTargetDraw(bt, g);
        return;
    }
    switch (S32(B + 0x6e18)) {
        case 1:
            if (S32(B + 0x6e30) <= 0) g.MenuWidgetDraw(U64(B + 0x6e70));
            break;
        case 2:
            g.DrawWindow(0, 0x38, 0x280, 0xd8, 0xa0);
            g.MenuWidgetDraw(TargetWidget(bt));
            break;
        case 3:
            g.GetCommandAbilityData(S32(B + 0x6e28));
            g.DrawWindow(0, 0x38, 0x280, 0xd8, 0xa0);
            g.MenuWidgetDraw(TargetWidget(bt));
            break;
        case 4:
        case 5:
            g.DrawWindow(0, 0x38, 0x280, 0x29, 0xa0);
            g.DrawWindow(0, 0x5f, 0x280, 0xad, 0xa0);
            g.MenuWidgetDraw(U64(B + 0x6e70) + 0x190);
            break;
        default: break;
    }
}

// PARITY: VERIFIED BattleClass::DrawMenuActCursor @ 0x387704..0x387788; emu_btldraw
void DrawMenuActCursor(const Battle &bt, Gfx &g) {
    if (bt.b[0x6e0d]) ActCursor(bt, g);
}

// PARITY: VERIFIED BattleClass::DrawBattleMenuMain @ 0x396754..0x396758; emu_btldraw
void DrawBattleMenuMain(const Battle &bt, Gfx &g) { g.MenuWidgetDraw(U64(bt.b.data() + 0x6e70)); }

// PARITY: VERIFIED BattleClass::DrawBattleMenuSkill @ 0x39675c..0x3967c0; emu_btldraw
void DrawBattleMenuSkill(const Battle &bt, Gfx &g) {
    g.DrawWindow(0, 0x38, 0x280, 0xd8, 0xa0);
    g.MenuWidgetDraw(TargetWidget(bt));
}

// PARITY: VERIFIED BattleClass::DrawBattleMenuItem @ 0x3967c4..0x396848; emu_btldraw
void DrawBattleMenuItem(const Battle &bt, Gfx &g) {
    g.GetCommandAbilityData(S32(bt.b.data() + 0x6e28));
    g.DrawWindow(0, 0x38, 0x280, 0xd8, 0xa0);
    g.MenuWidgetDraw(TargetWidget(bt));
}

// PARITY: VERIFIED BattleClass::DrawBattleMenuEquipChange @ 0x39684c..0x3968c8; emu_btldraw
void DrawBattleMenuEquipChange(const Battle &bt, Gfx &g) {
    g.DrawWindow(0, 0x38, 0x280, 0x29, 0xa0);
    g.DrawWindow(0, 0x5f, 0x280, 0xad, 0xa0);
    g.MenuWidgetDraw(U64(bt.b.data() + 0x6e70) + 0x190);
}

bool g_target_canary = false;

// PARITY: VERIFIED BattleClass::DrawTargetCursor(int, int) @ 0x397850..0x397a04 (GameClass::DrawCursor a hook);
// emu_ticks (the traced battles' target choice, draw calls compared every step)
void DrawTargetCursor(const Battle &bt, Gfx &g, int32_t slot, int32_t alpha) {
    if (alpha == 0) return;
    const uint8_t *B = bt.b.data();
    // (smaddl: any slot; every caller passes 0..12)
    if (slot < 0 || slot >= kActors) return;
    const uint8_t *a = B + kActBase + static_cast<size_t>(slot) * kActSize;
    const uint64_t op = U64(a + 0x648);
    if (!a[0] || !op) return;
    const uint8_t *o = bt.Mem(op, 0xc0);
    if (!o) return;
    const int32_t side = S32(a + 0x14);
    int32_t x, y;
    bool fixed = false;
    if (side == 1) {  // 0x3978ec
        if (a[0xb4] & 0xc0) return;
        if (a[0xb9] & 4) {  // 0x3979f4: the object's +0x1c / +0x20
            x = FToI(F32(o + 0x1c)) + 8;
            y = FToI(F32(o + 0x20));
            fixed = true;
        }
    } else if (side == 0) {
        if (static_cast<uint32_t>(S32(a + 0xb8)) & 0x20400u) return;
    }
    if (!fixed) {  // 0x397910
        int32_t half = std::max(0x30, FToI(F32(o + 0xb0)));
        half = (half < 0 ? half + 1 : half) >> 1;
        x = std::max(6, FToI(F32(o + 0xb8) - static_cast<float>(half)));
        const int32_t t = static_cast<int32_t>(static_cast<uint32_t>(S32(a + 4)) + static_cast<uint32_t>(S32(B + 0x7dbc)));
        if (!g_target_canary) x += (t / 4) % 4;  // (C truncation, as the csel / asr / and pair)
        y = FToI(F32(o + 0xbc));
        if (side == 1) x += 8;
    }
    if (B[0x7de8] & 4)
        g.DrawCursor(0x1e8 - x, y - 0xc, 1, alpha);
    else
        g.DrawCursor(x - 0xe, y - 0xc, 0, alpha);
}

namespace {
// SelectTargetDraw's blink: ((slot + +0x7dbc) % 3) * 255, halved as a signed 16-bit value (sbfx #1, #15).
// PARITY: VERIFIED the original's own steps, shared by its callers; emu_btldraw
int32_t TargetBlink(const Battle &bt, int32_t slot) {
    const int32_t v = static_cast<int32_t>(static_cast<uint32_t>(slot) + static_cast<uint32_t>(S32(bt.b.data() + 0x7dbc))) % 3;
    const int32_t w = v * 255;
    return static_cast<int16_t>(w) / 2;
}
}  // namespace

// PARITY: VERIFIED BattleClass::SelectTargetDraw(MtxGraphics3D *) @ 0x396300..0x396754 (MenuWidget::Draw,
// DrawTargetCursor; g_ActivePartyCount @ 0x4649fc = 5); emu_ticks (draw calls compared every traced step)
void SelectTargetDraw(const Battle &bt, Gfx &g) {
    const uint8_t *B = bt.b.data();
    if (S32(B + 0x7c68) > 0) return;
    const uint8_t *m = At(bt, U64(B + 0x6e20), kActSize);
    const int64_t k = m ? S32(m + 0x478) : 0;
    g.MenuWidgetDraw(U64(B + 0x6e70) + static_cast<uint64_t>(k * 0x50) + 0xf0);
    const uint64_t win = U64(B + 0x6e50) + static_cast<uint64_t>((k + 3) * 0x120);
    const uint8_t *w = bt.Mem(win, 0x100);
    const int32_t sel = w ? S32(w + 0xf8) : -1;
    if (sel < 0) return;
    const uint8_t *row = bt.Mem(U64(w + 0xc8) + static_cast<uint64_t>(static_cast<int64_t>(sel) * 0x18), 0x18);
    const int32_t id = row ? S32(row + 0x10) : 0;
    constexpr int32_t kActiveParty = 5;  // g_ActivePartyCount
    if (id == -2) {  // 0x396414
        if (S32(B + 0x7c58) == 0xb) {
            for (int32_t i = 0; i < kActiveParty; ++i) {
                const uint8_t *cur = At(bt, U64(B + 0x6e20), kActSize);
                if (U64(B + 0x6e20) && cur && i == S32(cur + 4)) continue;
                DrawTargetCursor(bt, g, i, TargetBlink(bt, i));
            }
        } else {
            for (int32_t i = 0; i < kActiveParty; ++i) DrawTargetCursor(bt, g, i, TargetBlink(bt, i));
        }
    } else if (id == -4) {  // 0x3964ac
        for (int32_t i = 5; i <= 12; ++i) DrawTargetCursor(bt, g, i, TargetBlink(bt, i));
    } else if (id == -6) {  // 0x3963b8
        for (int32_t i = 0; i < 13; ++i) DrawTargetCursor(bt, g, i, TargetBlink(bt, i));
    } else if (static_cast<uint32_t>(id) <= 12u) {  // 0x3966bc
        const size_t ao = kActBase + static_cast<size_t>(id) * kActSize;
        g.SetTargetAct(bt.base + ao);
        DrawTargetCursor(bt, g, S32(B + ao + 4), 0xff);
    }
}

}  // namespace ffd::game::btl
