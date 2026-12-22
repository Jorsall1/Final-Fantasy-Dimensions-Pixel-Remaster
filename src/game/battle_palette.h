// battle_palette.h -- BattleClass's users of PaletteCtrlClass (Milestone 106): the status colours and flashes of an
// actor's images, the battle script's fades, the background's fade.
//
// Verified 1:1 against libjniproxy.so under unicorn (tools/parity/emu_palette.py):
//   BattleClass::SetStatusPal(BTLACT &)                      @ 0x39ad48..0x39b114
//   BattleClass::SetPalRotate(BTLACT &, int, int)            @ 0x3a4984..0x3a4a4c
//   BattleClass::SetTargetPalNormal()                        @ 0x3a4a4c..0x3a4ab4
//   BattleClass::SetPaletteFade(BTLACT &, int)               @ 0x3a4ab4..0x3a4b60
//   BattleClass::SetTargetPalFade(int)                       @ 0x3a4b60..0x3a4c54
//   BattleClass::StartFlushPalette(BTLACT &)                 @ 0x3a4c54..0x3a4ce4
//   BattleClass::BSC_SetPaletteNormal(int)                   @ 0x3aa95c..0x3aaa70
//   BattleClass::BSC_SetPaletteFade(int x 4, bool)           @ 0x3aaa70..0x3aacdc
//   BattleClass::BSC_SetPaletteFade(BTLACT &, int x 3, bool) @ 0x3ab8c0..0x3ab968
//   BattleClass::SetBtlBgFadeEvent(int x 3, bool)            @ 0x389c74..0x389d00
// and the palette calls inside functions verified elsewhere (their arguments): CheckChrStatusInterval @ 0x3893b4..,
// ChrActionAttack @ 0x3a5a74.., EneActionReturn @ 0x3a7f84.., EneActionDead @ 0x3a815c.., EneActionBossDead @
// 0x3a84ac.., EneActionZanntetuDead @ 0x3a89ac...
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <cstdint>

#include "game/battle_core.h"
#include "game/palette_ctrl.h"

namespace ffd::game::btl {

struct PalCtx {
    Battle &bt;
    pal::Ctrl &c;
    pal::Host &h;
};

void SetStatusPal(PalCtx &p, uint8_t *act);
void SetPalRotate(PalCtx &p, uint8_t *act, int32_t colour, int32_t delay);
void SetTargetPalNormal(PalCtx &p);
void SetPaletteFade(PalCtx &p, uint8_t *act, int32_t colour);
void SetTargetPalFade(PalCtx &p, int32_t colour);
void StartFlushPalette(PalCtx &p, const uint8_t *act);
// `party`: the global g_ActivePartyCount (5).
void BscSetPaletteNormal(PalCtx &p, int32_t who, int32_t party);
void BscSetPaletteFade(PalCtx &p, int32_t who, int32_t colour, int32_t level, int32_t len, bool back, int32_t party);
void BscSetPaletteFade(PalCtx &p, const uint8_t *act, int32_t colour, int32_t level, int32_t len, bool back);
void SetBtlBgFadeEvent(PalCtx &p, int32_t colour, int32_t level, int32_t len, bool back);
// Hooks::PartPalette's forms on one image: 1 EneActionReturn, 2 / 3 EneActionDead, 4 EneActionBossDead, 5
// EneActionZanntetuDead.
void PartPalette(PalCtx &p, const uint8_t *act, int32_t form, int32_t id);
// CheckChrStatusInterval's flash of the background in the colour of every status bit of +0x154.
void BgStatusFlash(PalCtx &p);

}  // namespace ffd::game::btl
