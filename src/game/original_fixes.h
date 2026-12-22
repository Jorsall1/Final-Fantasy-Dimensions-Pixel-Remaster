// game/original_fixes.h -- fixes of the ORIGINAL game's own faults (CLAUDE.md "T8's fixes in game/original_fixes.cpp").
// PARITY: ENHANCEMENT: beside the verified code, never inside it; each behind its setting; off (the original's behaviour) under
// FFD_ORIGINAL=1, so every harness, replay trace and sweep sees the original.
#pragma once

#include <cstdint>

#include "game/field_chara.h"

namespace ffd::game::fixes {

// T85 (Milestone 178): the walk speed after a vehicle. The original's MoveCharaControl saves +0x30 into +0xb8 before every control
// step (SaveSpeed), so a step taken while riding (the airship's 0x81..0x84, the chocobo's 4, the ship's 6) leaves the RIDE's speed in
// +0xb8; the getting-off script's CHARA_SPEED_CHANGE <player> 0xff ("the default speed": +0x30 = -1 -> +0xb8) then gives the ride's
// speed back, and the party walks at the vehicle's speed until the next map load (traced: the original does it too, 0 mismatches).
// The fix: the first script speed change of the player starts it; the 0xff that follows puts the walk's speed back into +0xb8: the map's
// own one, as InitPlayer gave it at the last map start (T159, Milestone 219: before, +0xb8 at the boarding, which a direction held
// through the take-off's end had already overwritten with the take-off's 4; FFD_T85_CANARY=stepfoot = that way, block t159 fails). FFD_T85_CANARY=off: the fix does nothing (block t85 fails).
// T137 (Milestone 197): a map load (InitPlayer -- also a Load / Resume / Autosave / suspend image that puts the party ON a vehicle) arms
// it with the speed InitPlayer itself just gave (+0xb8 = field_constant +0x36, FieldClass::InitPlayer @ 0x3b65c0): the boarding was
// never seen then, and the ride's speed changes that follow (the restored ride, the ship's gangway 2) must not be taken for the walk.
// FFD_T85_CANARY=boarding: M178's boarding-only fix (a load forgets it; block t85's load cases fail).
struct WalkSpeedKeep {
    bool pending = false;
    int32_t foot = 0, map_walk = 0;
    void Armed(int32_t walk);  // after InitPlayer: the map's own walk speed
    // Around the verified CHARA_SPEED_CHANGE (line[0] == 0x1f): Before() ahead of it, After() behind it.
    void Before(const fieldchr::State &s, const uint8_t *line);
    void After(fieldchr::State &s, const uint8_t *line);
};

// T143 (Milestone 204): ONE ENCOUNTER SOUND. The battle-start script (common event 262's SE_PLAY 8) starts sound 8 on the SE channel and
// ~2 ticks later FieldClass::ModeBattlePause @ 0x3b37dc reserves it again on SE2 (variable 5,1 <= 1): two copies out of step, an echo
// (the original does it too: emu_fieldtick's sound orders 0 mismatches). True = drop ModeBattlePause's SE2 `id`: the fix is on, it is
// sound 8, and the SE channel's last order was sound 8 within kEncounterWindow ticks (this encounter's). An encounter whose script
// played no sound 8 keeps the SE2 one: every encounter has exactly one. FFD_T143_CANARY=1: never dropped (block t143 fails).
inline constexpr uint64_t kEncounterWindow = 30;  // (1 s: the script's SE 8 comes ~2 ticks before; a later encounter is many ticks on)
bool EncounterSoundOnce(bool on, int id, int se_last, uint64_t since_se8, bool se8_seen);
// T145 (Milestone 205): Battle Transition "Classic" plays i-mode's own encounter sound (snd.dat group 2 entry 8: i-mode's
// ModeBattlePause twin plays it once, s.b(8)) instead of Android's sound 8 -- true when the setting is on, Classic is chosen and the
// sound is loaded. FFD_T145_CANARY=1: never (Classic plays Android's 8).
bool ImodeEncounterSound(bool on, bool classic, bool loaded);

}  // namespace ffd::game::fixes
