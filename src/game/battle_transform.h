// battle_transform.h -- the frog / mini / toad changes of a battle actor's looks, the battlefield's element and the weapon
// pictures inside effects (Milestone 110: hooks that did nothing in the live battle before).
//
// Verified 1:1 against libjniproxy.so under unicorn (tools/parity/emu_btltrans.py):
//   BattleClass::SetPlayerTransform(BTLACT &)            @ 0x39b9f8..0x39ba64
//   BattleClass::SetEnemyTransformStatus(BTLACT &, bool) @ 0x39bbec..0x39bd1c
//   BattleClass::CalcActivateParam(bool)                 @ 0x3a2d28..0x3a2e54
//   BattleClass::IsWeaponAnimeSetOK(int, int)            @ 0x399150..0x399368
//   BattleClass::SetBtlBgEffect(int, int, int, int)      @ 0x397eec..0x397ffc
//   BattleClass::PlayThrowItemEffect(BTLACT &, BTLACT &) @ 0x3a3f40..0x3a4054
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <cstddef>
#include <cstdint>

#include "game/battle_core.h"

namespace ffd::game::btl {

// A party member whose statuses changed its looks (BTLACT +0xbc bit 14): the sound, the model again.
void SetPlayerTransform(Battle &bt, uint8_t *act);
// A monster's: the picture of its statuses (frog, mini, ... or its own) into its second animator, then the change's action
// (0x15, EneActionTransform; now: without the wait).
void SetEnemyTransformStatus(Battle &bt, uint8_t *act, bool now);

struct ActivateHost {
    virtual ~ActivateHost() = default;
    virtual bool BackgroundLoaded() = 0;  // GetTexture(12) with its GL name
    virtual void SetPaletteEvent(int32_t id, int32_t mode, int32_t colour, int32_t level, int32_t len, bool back, int32_t delay) = 0;
};
// The spell that changes the battlefield's element (+0x7db8): +0x154 the elements, +0x158 the rate, +0x15c the time left,
// a flash of the background in each element's colour.
void CalcActivateParam(Battle &bt, ActivateHost &h, bool wait);

// boot_data.dat's section [0x30] (GameClass+0x4df78): s16 count, then 16 bytes for each effect weapon: the effects (+1) that
// show the attacker's own weapon, 0 ends the row.
bool IsWeaponAnimeSetOK(const uint8_t *table, size_t size, int32_t row, int32_t anime);

// The effect player as these two use it.
struct EffectHost {
    virtual ~EffectHost() = default;
    virtual uint8_t *At(uint64_t a, size_t n) = 0;  // the effects and their manager, the BTLACTs (nullptr: not mapped)
    virtual uint64_t Manager() = 0;                 // GetEfcManager(): +0 the last effect, +8 the first, +0x10 the free list
    virtual uint64_t EffectPlay(int32_t type, int32_t id, uint64_t base, uint64_t target, int32_t variant, int32_t layer,
                                int32_t item) = 0;
    virtual void Finalize(uint64_t e) = 0;    // MtxEfcCtrl::Finalize
    virtual void Initialize(uint64_t e) = 0;  // MtxEfcCtrl::Initialize
};
// The battle script's background effect `slot` (+0x28 + 8 slot): the one there ends, the new one lasts (looping).
bool SetBtlBgEffect(Battle &bt, EffectHost &h, int32_t slot, int32_t type, int32_t id, int32_t variant);
// A thrown item (BTLACT +0x470): its flight and its hit on every target.
void PlayThrowItemEffect(Battle &bt, EffectHost &h, uint8_t *act);

extern bool g_trans_canary;  // tools/parity: the field's element lasts half as long

}  // namespace ffd::game::btl
