// battle_core.h -- BattleClass code ported instruction for instruction onto
// byte images of the original structures (BattleClass, BTLACT), so every
// function here runs bit-identical to libjniproxy.so under unicorn
// (tools/parity/emu_btlcmd.py).
//
//   BattleClass   image of this+0 .. this+kBattleSize (0x8bd0); the 13 BTLACTs sit at
//                 this+0x1a8 + i * 0x840 (5 party slots, then 8 enemies).
//   BTLACT        0x840 bytes: +0 present, +4 member id (AddExp), +0x8
//                 MEMBER_STATUS * (party), +0x10 member / monster id, +0x14
//                 side (0 party, 1 enemy), +0xb4..+0xc0 status / flag words,
//                 +0x2b0 command count, +0x2b4 s32 command ids[64], +0x3b4
//                 u8 enabled[64], +0x3f4 / +0x3f8 the random-ability picks,
//                 +0x4f0 the BTLACT * that last hit this one.
//
// Pointers stored inside the images (BTLACT +0x8, +0x4f0, +0x448) keep the
// original's absolute values; Battle::base is the address the BattleClass
// image stands for, so a BTLACT pointer converts to an actor index.
//
// This software may be modified and distributed under the terms of the MIT license.

#pragma once

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

#include "game/member_ability.h"

namespace ffd::game::btl {

constexpr size_t kActSize = 0x840;
constexpr int kActors = 13;
constexpr size_t kActBase = 0x1a8;
constexpr size_t kBattleSize = 0x8bd0;  // through the scheduler's script flags (+0x8b8c..+0x8bc3)
constexpr int kPartySlots = 5;  // the global int GOT[0x45ca60] points at

// The callees these functions reach that are not ported (or are platform
// work). Each default is the original's neutral result.
struct Hooks {
    virtual ~Hooks() = default;
    virtual int Rand(int n) = 0;  // GameClass::Rand @ 0x3ec754
    // BTLACT +0x8: the MEMBER_STATUS * a party actor points at (nullptr: none).
    virtual const ability::MemberImage *Member(uint64_t ptr) = 0;
    // PARITY-TODO(BattleClass::StartBattleScript @ 0x3a7e6c..: the battle-script
    // VM): false = the actor has no reaction script.
    virtual bool StartBattleScript(int /*actor*/) { return false; }
    virtual bool BattleScriptExec() { return false; }  // PARITY-TODO(BattleClass::BattleScriptExec)
    // After btl::SetStartAction (BattleClass::SetStartAction @ 0x39ccbc) has
    // queued the actor's action on the image (10 = counterattack), the
    // port's battle flow is told here.
    virtual void SetStartAction(int /*actor*/, int /*action*/, bool /*flag*/) {}
    virtual std::string SystemMessage(int id) = 0;  // GameClass::GetSystemMessage
    // DamageActionExec's effect players (presentation): the effect object's
    // +0x50 length in frames, or -1 for no object (the original's null).
    virtual int PlayMissEfc(int /*actor*/) { return -1; }                 // @ 0x3a2574
    virtual int PlayDamageEfc(int /*actor*/, bool /*first*/, int32_t /*delay*/) { return -1; }  // @ 0x3a22d0
    // (delay: DamageActionExec's w26, the stun effect's start time -w26 @ 0x38f3b0, a store on the effect)
    virtual int PlayStanEfc(int /*actor*/, int32_t /*delay*/) { return -1; }  // @ 0x3a273c
    // EffectPlay @ 0x3980a0 (1, side, ..., 7, +0x17c): the hurt effect on an
    // actor whose pending HP / MP change is negative (presentation).
    virtual void PlayHurtEfc(int /*actor*/) {}
    // ReflectionDamageOne's callees that are not ported yet; each default is
    // the neutral (nothing happens / false).
    // DeadBtlCharacter's inputs that are not BTLACT data: the battle script's
    // death word for script `id` (BufferControl / GetBuffToLong / GetBuffToWord;
    // >= 0: the script takes over the death) and whether the actor's sprite
    // object is still animating ([+0x648] +0x8e).
    virtual int32_t DeathScriptWord(int32_t /*id*/) { return -1; }  // PARITY-TODO(the battle-script data)
    virtual bool ObjectAnimating(const uint8_t * /*act*/) { return false; }  // presentation state
    virtual void ObjectStop(const uint8_t * /*act*/) {}  // DeadBtlCharacter's object +0x8e = 0 (presentation)
    // BattleScaduleMain / CheckBattleEnd / CheckEnemyAutoAction callees not ported:
    // StartBattleScript(0, act, kind, arg) @ 0x38b578 (false: no script runs),
    // the battle menu's close @ 0x38911c, CheckEnemyPosition @ 0x3919a4 and the
    // battle script's auto-action word (>= 0: the script decides).
    virtual bool StartScript(uint8_t * /*act*/, int /*kind*/, int /*arg*/) { return false; }  // PARITY-TODO(the battle-script VM)
    virtual int32_t AutoActionScriptWord(int32_t /*id*/) { return -1; }  // PARITY-TODO(the battle-script data)
    virtual void SetPlayerTransform(uint8_t * /*act*/) {}              // PARITY-TODO(@ 0x39b9f8)
    virtual void SetEnemyTransformStatus(uint8_t * /*act*/, bool /*flag*/) {}  // PARITY-TODO(@ 0x39bbec)
    // ReserveSE2(0x2d) and SetBtlPlayerModel @ 0x39a580: sound / presentation.
    virtual void ReserveSE2(int /*se*/) {}
    virtual void CalcActivateParam(bool /*flag*/) {}   // PARITY-TODO(@ 0x3a2d28)
    // (Milestone 52: every ChrActionExec handler is ported; Hooks::ChrAction is gone.)
    virtual void SetAnimeID(uint8_t * /*act*/, int /*id*/) {}       // MtxAnmCtrl on [+0x648] +0x70 (presentation)
    // Milestone 44: the action handlers' callees that are not ported.
    // BattleClass::MovePos(BTLACT &, x, y, frames, anim) @ 0x391fbc..0x3920c0 moves
    // the actor's sprite object (presentation); true while it is moving. The
    // sprite's home stores before it ([+0x648] +0x1c / +0x20 as floats, +0x24 = 0)
    // and its facing after it ([+0x648] +0x40) are presentation too.
    virtual bool MovePos(uint8_t * /*act*/, int /*x*/, int /*y*/, int /*frames*/, int /*anim*/) { return false; }
    virtual void SetObjectHome(uint8_t * /*act*/, float /*x*/, float /*y*/) {}
    virtual void SetObjectFlip(uint8_t * /*act*/, bool /*flip*/) {}
    // EffectPlay(1, 6, act obj, target obj, -1, 7, +0x17c) @ 0x3980a0 (and its
    // +0x2c = 1 with +0x83c): the fusion's flash (presentation).
    virtual void PlayFusionEfc(uint8_t * /*act*/) {}
    // BattleClass::CheckInvokeFusion(BTLACT &, int kind, int id) @ 0x3a2028..0x3a2244:
    // the fusion spell a command / ability pair invokes, or -1.
    virtual int32_t CheckInvokeFusion(uint8_t * /*act*/, int /*kind*/, int32_t /*id*/) { return -1; }  // btl::CheckInvokeFusion
    virtual void LearnMagic(int32_t /*member*/, int32_t /*magic*/) {}  // GameClass::LearnMagic @ 0x3e6fdc (btl::LearnMagicIdx)
    virtual void SetMemberEquipStatus(uint64_t /*member_ptr*/) {}      // GameClass::SetMemberEquipStatus @ 0x3e4040 (ability::)
    // StartBattleScript(1, act, 4, arg) @ 0x38b578: a command's own script (the
    // result is not used).
    virtual void StartCommandScript(uint8_t * /*act*/, int /*arg*/) {}  // PARITY-TODO(the battle-script VM)
    // The command record's +0 name (a char * in the original's table).
    virtual std::string CommandName(int32_t /*cmd*/) { return std::string(); }
    // Milestone 45: ChrActionAttack's / the targeting code's callees that are
    // presentation (the sprite, its palette and the effect players).
    // ChrActionAttack @ 0x3a5a74..0x3a5ad8: PaletteCtrlClass::SetPaletteEventAll on
    // every part of the actor's sprite (the hit flash).
    virtual void AttackPalette(uint8_t * /*act*/) {}
    virtual void SetStatusPal(uint8_t * /*act*/) {}                    // @ 0x39ad48
    virtual void PlayAttackMotion(uint8_t * /*act*/) {}                // @ 0x3a3c58 (+0x180 the effect object)
    virtual void PlayAttackEffect(uint8_t * /*act*/, bool /*flag*/) {}  // @ 0x3a3de8
    virtual void PlayActionEffect(int /*id*/, uint8_t * /*act*/, uint8_t * /*other*/, int /*arg*/) {}  // @ 0x399574
    virtual void SetObjectLayer(uint8_t * /*act*/, int /*v*/) {}       // [+0x648] +0x160
    // BattleClass+8: the battle message table (char *[]), e.g. a counter's name
    // at BTLACT +0x254.
    virtual std::string BattleText(int32_t /*idx*/) { return std::string(); }
    // CreateTargetIDList's sprite reads: whether the actor has a sprite object
    // (+0x648 != null) and the object's +0x64 / +0x68 size (floats).
    virtual bool SpriteBox(const uint8_t * /*act*/, float *w, float *h) {
        *w = *h = 0.0f;
        return true;
    }
    // Milestone 46: the frame driver's callees (IsBtlWait, TopMessageExec,
    // BtlBgExec). Input / presentation state, each default the neutral one:
    // GetTouchInfo()'s bytes (+6 held, +0x10 tapped), GameClass::KeyRepeat,
    // SoundCtrlClass::ReserveSE, MtxObjManager::IsObjMoving (a sprite still
    // walking), MtxEfcManager::IsPlaying (an effect still playing) and
    // BattleClass::ShakeExec(int *) on the screen shake at BattleClass+0xe4.
    virtual uint8_t TouchByte(int /*off*/) { return 0; }
    virtual bool KeyRepeat(int /*key*/) { return false; }
    virtual void ReserveSE(int /*se*/) {}
    virtual bool ObjMoving() { return false; }
    virtual bool EfcPlaying() { return false; }
    // Milestone 47: BattleMain's callees that are presentation / platform work
    // (BattleClass::ShakeExec is ported now). Each default is the neutral one.
    // MenuWidget::Update on [+0x6e38]; MtxTouchPanel::CalcMoveLength(0) (the drag
    // length); MenuItem::CalcTouchMove on [+0x6e40]; GetTouchInfo()+off = 0 (the
    // consumed tap); SoundCtrlClass::Stop(ch, false); GameClass+0x1c = v;
    // MtxEfcManager::IsNotCheckPlaying; MtxEfcCtrl::Exec on BattleClass +0x28 (0) /
    // +0x30 (1); MtxAnmManager / MtxObjManager / MtxParticleManager::Exec;
    // MtxEfcManager::Exec(MtxEfcEventCtrl *) fills the 0x38-byte event record
    // `ev` (+0x1c / +0x20 the background colour, +0x30 / +0x34 a sound);
    // PaletteCtrlClass::PaletteExec; the six battle-menu windows' virtual +0x10
    // (open) at [+0x6e50] + k * 0x120.
    virtual void MenuWidgetUpdate() {}
    virtual float CalcMoveLength() { return 0.0f; }
    virtual float CalcTouchMove() { return 0.0f; }
    virtual void ClearTouchByte(int /*off*/) {}
    virtual void SoundStop(int /*ch*/) {}
    virtual void SetGameWord1c(int32_t /*v*/) {}
    virtual bool EfcNotCheckPlaying() { return false; }
    virtual void EfcCtrlExec(int /*which*/) {}
    virtual void AnmManagerExec() {}
    virtual void ObjManagerExec() {}
    virtual void ParticleManagerExec() {}
    virtual void EfcManagerExec(uint8_t * /*ev*/) {}
    virtual void PaletteExec() {}
    virtual void BgStatusFlash() {}  // CheckChrStatusInterval @ 0x3893b4: the background's flash (slot 12)
    virtual void OpenMenuWindow(int /*k*/) {}
    // Milestone 48: BattleMenuExec's callees (the menu pages, the target choice, the
    // auto command, input) and BattleScaduelTelepo's bars. Each default is the
    // neutral one. GameClass::ReserveSoft(0, flag); GameClass::KeyTrigger;
    // SelectTargetExec (true: a target was chosen); StartBattleMenuSkill /
    // BattleMenuMain / BattleMenuSkill / BattleMenuItem / BattleMenuEquipChange;
    // SetBtlPlayerCommand (@ 0x393e9c: the command window's widgets only, presentation);
    // (Milestone 49: SetAutoModeCommand / CheckBattleMenuCommand / StartSelectCommand are ported)
    // JobsMenuListControl::SetFirstSelectID on [+0x6e50]; SpriteClass::BoxFSet(x, y,
    // w, h, layer, GameClass::GetColor(0, 0, 0, 0xff)) on GameClass+0x11180.
    virtual void ReserveSoft(int /*a*/, bool /*flag*/) {}
    virtual bool KeyTrigger(int /*key*/) { return false; }
    // (Milestone 53: SelectTargetExec is ported. -1 runs btl::SelectTargetExec; the parity
    // harness's BattleMain / BattleMenuExec cases answer 0 / 1 from their list instead.)
    virtual int SelectTargetOverride() { return -1; }
    // (Milestone 54: StartBattleMenuSkill is ported. false runs btl::StartBattleMenuSkill; the
    // parity harness's older cases record the call and answer true instead.)
    virtual bool StartBattleMenuSkillOverride(bool /*a*/, bool /*b*/) { return false; }
    // (Milestone 55: SetBtlPlayerCommand and the pages BattleMenuMain / Skill / Item /
    // EquipChange are ported. false runs the port; the parity harness's older BattleMenuExec
    // cases record the call instead. page: 0 SetBtlPlayerCommand, else the +0x6e18 page 1..5.)
    virtual bool MenuPageOverride(int /*page*/) { return false; }
    virtual void SetFirstSelectID(int /*i*/) {}
    virtual void BoxFSet(int /*x*/, int /*y*/, int /*w*/, int /*h*/, int /*layer*/) {}
    // Milestone 49: the menu windows' item lists (JobsMenuListControl::Release @ 0x3f3bc4 on
    // [BattleClass+0x6e50] + k * 0x120: frees +0xc8, then the window's virtual reset) and the
    // target cursor (BattleClass::InitTargetCursor(int)); presentation.
    virtual void MenuListRelease(int /*k*/) {}
    // (Milestone 54: BattleClass::InitTargetCursor(int) @ 0x396ee4 is ported. false runs
    // btl::InitTargetCursor; the parity harness's older cases record the call instead.)
    virtual bool InitTargetCursorOverride(int /*v*/) { return false; }
    // Milestone 50: BattleScaduleWin's / SetChrWaitAnim's callees that are text, sound
    // or presentation. The records' +0 names (GetJobData / GetMgcData /
    // GetPassiveAbilityData: char * in the original's tables), the menu text table
    // [GameClass+0x4de00][idx], SoundCtrlClass::ReserveBGM(id, false), the wait effect
    // (EffectPlay(+0x190, +0x194, obj, null, +0x198, 7, +0x17c) @ 0x3980a0: the
    // MtxEfcCtrl * or 0) and its release (GetEfcManager's list unlink, MtxEfcCtrl::
    // Finalize / Initialize on BTLACT +0x188).
    virtual std::string JobName(int32_t /*job*/) { return std::string(); }
    virtual std::string MagicName(int32_t /*id*/) { return std::string(); }
    virtual std::string PassiveName(int32_t /*id*/) { return std::string(); }
    virtual std::string MenuText(int32_t /*idx*/) { return std::string(); }
    virtual void ReserveBGM(int /*id*/) {}
    virtual uint64_t PlayWaitEfc(uint8_t * /*act*/, int32_t /*a*/, int32_t /*b*/, int32_t /*c*/, int32_t /*d*/) { return 0; }
    virtual void EfcRelease(uint64_t /*efc*/) {}
    // Milestone 51: the spell / item action's presentation callees. The item record's
    // +0 name (GetItemData: char * in the original's table); StartFlushPalette @
    // 0x3a4c54 (PaletteCtrlClass::SetPaletteEventAll on the sprite's palettes);
    // PlayMagicStartEffect(act, school - 1) @ 0x3a4304 (EffectPlay(3, ..)); the
    // reflect-all target's EffectPlay(1, 0x19, obj, [+0x448] obj, -1, 7, +0x17c) in
    // SetMagicTarget @ 0x3a42bc (the returned effect's +0x2c is presentation).
    virtual std::string ItemName(int32_t /*id*/) { return std::string(); }
    virtual void StartFlushPalette(uint8_t * /*act*/) {}
    virtual void PlayMagicStartEffect(uint8_t * /*act*/, int32_t /*k*/) {}
    virtual void PlayTargetEfc(uint8_t * /*act*/) {}
    // Milestone 52: the remaining action handlers' presentation callees.
    // BattleClass::PlayTargetMagicEffect(MGC_DATA &, BTLACT &, bool) @ 0x3a4414..0x3a4874
    // (the spell's effects on the +0x7ea0 targets, their palette fades and +0x62a
    // marks; magic = the actor's +0x46c record).
    virtual void PlayTargetMagicEffect(int32_t /*magic*/, uint8_t * /*act*/, bool /*flag*/) {}
    // The PaletteCtrlClass calls on each sprite part's palette (part +0x58): form 1
    // EneActionReturn's SetPaletteEventAll, 2 / 3 EneActionDead's SetPaletteColor /
    // SetPaletteEventAll, 4 EneActionBossDead's SetPaletteEvent, 5
    // EneActionZanntetuDead's SetPaletteEvent.
    virtual void PartPalette(uint8_t * /*act*/, int /*form*/, int32_t /*pal*/) {}
    // EneActionTransform: PaletteCtrlClass::ResetPaletteEvent + DisposeImage on palette
    // `id`, MtxAnmCtrl::CopyAnimeData(obj +0x70, act +0x650 + k * 0xf0).
    virtual void ResetPalette(int32_t /*id*/) {}
    virtual void CopyAnime(uint8_t * /*act*/, int32_t /*k*/) {}
    // The death bursts' GetParticleManager pops: true when a free particle was taken
    // (EneActionBossDead then draws Rand(200) / Rand(300) for its velocity).
    virtual bool NewParticle() { return false; }
    // Milestone 107: the same bursts with their values (VERIFIED in game/mtx_particle.cpp, emu_scene's slices): kind 0
    // EneActionDead, 1 EneActionZanntetuDead, 2 one row of EneActionBossDead's dust (`step` pixels apart, rolling
    // Rand(200) / Rand(300) per particle). False: the caller only counts them through NewParticle.
    virtual bool SpawnParticles(int /*kind*/, uint8_t * /*act*/, int32_t /*step*/) { return false; }
    // EneActionBossDead step 0: EffectPlay(6, 0x30, obj, obj, -1, 7, +0x17c) (the effect
    // object or 0; its +0x2c = 1 with +0x83c is presentation) and step 1's read of
    // that object's +0x34 frame (a float).
    virtual uint64_t PlayBossDeadEfc(uint8_t * /*act*/) { return 0; }
    virtual float EfcFrame(uint64_t /*efc*/) { return 0.0f; }
    // Milestone 53: the target window's widget / touch-panel callees (presentation and
    // input; each default the neutral one). MenuWidget::Update / ResetSelectState on the
    // target widget [+0x6e70] + k * 0x50; JobsMenuListControl::SetViewEnableItemID(i) on
    // window k ([+0x6e50] + k * 0x120); MtxTouchPanel::StartTouchRectCheck / SetTouchRect
    // (x, y, w, h, id) / GetHitStartTouchRectID(0) (10000: the background rects) /
    // CalcMovePosition(0) (the drag vector); GetTouchInfo()'s s32 words (+8 the held frames).
    virtual void TargetWidgetUpdate(int /*k*/) {}
    virtual void ResetSelectState(int /*k*/) {}
    virtual void SetViewEnableItemID(int /*k*/, int32_t /*i*/) {}
    virtual void StartTouchRectCheck() {}
    virtual void SetTouchRect(float /*x*/, float /*y*/, float /*w*/, float /*h*/, int32_t /*id*/) {}
    virtual int32_t HitStartTouchRectID() { return -1; }
    virtual void CalcMovePosition(float *dx, float *dy) { *dx = *dy = 0.0f; }
    virtual int32_t TouchWord(int /*off*/) { return 0; }
    // Milestone 54: the menu pages' widget callees (presentation; each default the neutral
    // one). The windows' item stores are read and written through Battle::mem.
    // MenuWidget::Finalize / Initialize on widget [+0x6e70] + k * 0x50;
    // JobsMenuListControl::Create(n) on window `win` (frees the old list, the virtual
    // Initialize, +0xc0 = n, +0xc8 = n fresh 0x18-byte items {0, -1, null, -1, -1});
    // JobsMenuListItem::SetMessage(s) on the item at `item` (its +8 copy) and the _FREE of
    // its +8; operator new(0xc0 / 0xb8) for the widgets' items (the address or 0);
    // the JobsMenuButton(a, id, b, msg, x, y, w, h) / JobsMenuScrollBar(list, a, b, x, y, w,
    // h) / JobsMenuEquipList(act, hand) constructors on that object; MenuWidget::AddItem on
    // widget k; JobsMenuListControl::SetScrollPosition({x, y}) (virtual +0x70); the
    // scroll bar's virtual Update (+0x58); the monster record's +0 name (GetEnemyData).
    virtual void WidgetFinalize(int /*k*/) {}
    virtual void WidgetInitialize(int /*k*/) {}
    virtual void ListCreate(uint64_t /*win*/, int32_t /*n*/) {}
    virtual void SetListMessage(uint64_t /*item*/, const std::string & /*s*/) {}
    virtual void FreeListMessage(uint64_t /*item*/) {}
    virtual uint64_t NewMenuObject(uint64_t /*size*/) { return 0; }
    virtual void MenuButton(uint64_t /*p*/, int32_t /*a*/, int32_t /*id*/, int32_t /*b*/, const std::string * /*msg*/,
                            int32_t /*x*/, int32_t /*y*/, int32_t /*w*/, int32_t /*h*/) {}
    virtual void MenuScrollBar(uint64_t /*p*/, uint64_t /*list*/, int32_t /*a*/, int32_t /*b*/, int32_t /*x*/,
                               int32_t /*y*/, int32_t /*w*/, int32_t /*h*/) {}
    virtual void MenuEquipList(uint64_t /*p*/, uint64_t /*act*/, int32_t /*hand*/) {}
    virtual void WidgetAddItem(int /*k*/, uint64_t /*item*/) {}
    virtual void ListSetScroll(uint64_t /*win*/, float /*x*/, float /*y*/) {}
    virtual void MenuItemUpdate(uint64_t /*p*/) {}
    virtual std::string EnemyName(int32_t /*id*/) { return std::string(); }
    // Milestone 55: the menu pages' per-frame callees (input and presentation; each default
    // the neutral one). MenuWidget::GetItem(idx) on widget k ([+0x6e70] + k * 0x50: the item
    // address or 0; item 3 / 4 the list window, 8 the scroll bar); MtxTouchPanel::
    // GetStartPosition(0) (the touch's start point); the JobsMenuMoveButton(type, a, x, y, w)
    // constructor on an operator new object.
    virtual uint64_t WidgetGetItem(int /*k*/, int32_t /*idx*/) { return 0; }
    virtual void TouchStartPosition(float *x, float *y) { *x = *y = 0.0f; }
    virtual void MenuMoveButton(uint64_t /*p*/, int32_t /*type*/, int32_t /*a*/, int32_t /*x*/, int32_t /*y*/,
                                int32_t /*w*/) {}
    // Milestone 56: the battle setup chain's callees (InitBtl and what it runs). GetObjManager's
    // free-list pop (SetBtlPlayerParam / SetBtlEnemyParam: the sprite object's address, or 0
    // for an empty list; the manager's list links are platform work); FieldClass::
    // SetPartyMember(slot, member) @ 0x3bd284 (a guest joins the field party: VERIFIED, game/field_party.cpp);
    // the battle background's palette load (snprintf "btlbg%d_%d.dat" +
    // PaletteCtrlClass::ReadResourceImageForICP(path, 12): presentation); the battle script's
    // opening word for script `id` (BufferControl::Get / GetBuffToLong / GetBuffToWord on
    // GameClass+0x4df38: >= 0 runs StartScript on every actor: PARITY-TODO(the script data));
    // SetStatusPal @ 0x39ad48 (AppearBtlCharacter's palette refresh: presentation).
    virtual uint64_t NewObject() { return 0; }
    virtual void SetPartyMember(int32_t /*slot*/, int32_t /*member*/) {}  // FieldClass::SetPartyMember @ 0x3bd284 (field_party.cpp)
    virtual void ReadBtlBgImage(int32_t /*bg*/, int32_t /*pal*/) {}
    virtual int32_t InitScriptWord(int32_t /*id*/) { return -1; }  // PARITY-TODO(the battle-script data)
    // BattleSceneInit @ 0x382878's read of the same script's word +8 (Milestone 63: its own hook; the
    // default answers as InitScriptWord, which the parity harnesses serve).
    virtual int32_t SceneScriptWord(int32_t id) { return InitScriptWord(id); }
    // (Milestone 56: CalcBattleFieldParam / CheckEnemyPosition are ported. false runs the port;
    // the parity harness's older emu_btlact cases record the call instead.)
    virtual bool CalcBattleFieldParamOverride() { return false; }
    virtual bool CheckEnemyPositionOverride() { return false; }
    // Milestone 57: BattleScene / EndBattle's callees. FreeMem: _FREE (the +0x7d80 list);
    // AnmRelease: MtxAnmCtrl::Release on BTLACT +0x650 (which 0) / +0x740 (which 1);
    // PaletteRelease: PaletteCtrlClass::ResetPaletteEvent + DisposeImage on ids 12..0x1ff (one
    // call for the whole run); ReleaseMemoryList: App::releaseMemoryList; ModeChange:
    // GameClass::ModeChange (the battle's exit). (GameClass::GetColor is inlined: r<<24|g<<16|b<<8|a.)
    virtual void FreeMem(uint64_t /*p*/) {}
    virtual void AnmRelease(uint8_t * /*act*/, int /*which*/) {}
    // Milestone 65: SetBtlEnemyModel / SetBtlPlayerModel / ReadBtlPlayerModel's presentation callees
    // (image slot `slot`; an animator by its address: BTLACT +0x650 / +0x740, or [+0x648] +0x70).
    // GameClass::LoadCharaImage(slot, image, pal, false) (true: loaded);
    // PaletteCtrlClass::ReadResourceImageForICP(name, slot); PaletteCtrlClass::ResetPaletteEvent /
    // DisposeImage(slot); MtxAnmCtrl::Initialize / SetAnimeData(table, word) / SetImageList(i, tex);
    // GetTexture(slot) (the MtxTexture's address: +0x38 / +0x3c its s32 width / height through
    // Battle::mem; 0 = none).
    virtual bool LoadCharaImage(int32_t /*slot*/, int32_t /*image*/, int32_t /*pal*/) { return false; }
    virtual void ReadResourceImageForICP(const std::string & /*name*/, int32_t /*slot*/) {}
    virtual void PaletteResetEvent(int32_t /*slot*/) {}
    virtual void PaletteDisposeImage(int32_t /*slot*/) {}
    virtual void AnmInitialize(uint64_t /*anim*/) {}
    // MtxAnmCtrl::CopyAnimeData(MtxAnmCtrl *src) on the animator at `dst` (Milestone 96: SetBtlEnemyParam's object
    // animator from the model animator SetBtlEnemyModel filled).
    virtual void AnmCopyAnimeData(uint64_t /*dst*/, uint64_t /*src*/) {}
    virtual void AnmSetAnimeData(uint64_t /*anim*/, uint64_t /*table*/, int32_t /*word*/) {}
    virtual void AnmSetImageList(uint64_t /*anim*/, int32_t /*i*/, uint64_t /*tex*/) {}
    virtual uint64_t GetTexture(int32_t /*slot*/) { return 0; }
    virtual void PaletteRelease() {}
    virtual void ReleaseMemoryList(int /*k*/) {}
    virtual void ModeChange(int32_t /*mode*/) {}
    // The parity harness's BattleScene cases record its callees instead of running them (which: 0
    // InitBtl, 2 BattleMain, 3 IsBtlWait (the value), 4 EndBattle); -1 runs the real one.
    virtual int32_t SceneOverride(int /*which*/) { return -1; }
    // BattleSceneInit's callees: BattleClass::InitEffectWork(n) (the texture / animation / object /
    // effect / particle managers' reset), BufferControl::Load on the battle-script buffer, the
    // MenuWidget (kind 0) / MenuItem (kind 1) constructors, the item list's virtual slot 2,
    // JobsMenuItemListControl::Create / SetSize, MenuWidget::AddItem on [+0x6e38], and the two
    // vtables it stores (0 JobsMenuItemListControl, 1 JobsMenuListControl). Operator new / new[]
    // are NewMenuObject.
    virtual void InitEffectWork(int /*n*/) {}
    virtual bool ScriptBufferLoad() { return false; }
    virtual void MenuCtor(uint64_t /*p*/, int /*kind*/) {}
    virtual void MenuItemInit(uint64_t /*p*/) {}
    virtual void ItemListCreate(uint64_t /*p*/, int32_t /*n*/) {}
    virtual void ItemListSetSize(uint64_t /*p*/, int32_t /*x*/, int32_t /*y*/, int32_t /*w*/, int32_t /*h*/) {}
    virtual void MainWidgetAddItem(uint64_t /*item*/) {}
    virtual uint64_t VTable(int /*which*/) { return 0; }
    // Milestone 58: BattleSceneEnd's callees. BattleClass::ReleaseEffectWork, BufferControl::Release
    // (the battle-script buffer), MenuWidget::Finalize / ~MenuWidget / ~MenuItem,
    // JobsMenuListControl::Release, operator delete / delete[] (addresses as stored).
    virtual void ReleaseEffectWork() {}
    virtual void ScriptBufferRelease() {}
    virtual void MenuWidgetFinalize(uint64_t /*p*/) {}
    virtual void MenuWidgetDtor(uint64_t /*p*/) {}
    virtual void MenuItemDtor(uint64_t /*p*/) {}
    virtual void ListControlRelease(uint64_t /*p*/) {}
    virtual void OperatorDelete(uint64_t /*p*/) {}
    virtual void OperatorDeleteArray(uint64_t /*p*/) {}
    // Milestone 60: the battle-script helpers' callees (game/battle_script.cpp). FieldClass::IsFlagEnabled
    // (kind, idx) @ 0x3cc634 / FieldClass::SetFlag(kind, idx, v) @ 0x3cc284 on GameClass+0x350d0 (the
    // field's script flags, kinds 2 / 4: the VERIFIED fieldvar functions in the game).
    virtual bool FieldFlag(int /*kind*/, int32_t /*idx*/) { return false; }
    virtual void SetFieldFlag(int /*kind*/, int32_t /*idx*/, bool /*v*/) {}
    // The parity harness records BSC_SetParamValue's tail calls instead of running them (which: 0
    // SetChrWaitAnim, 1 SetPlayerBasePos; both VERIFIED in emu_btlact). false runs the port.
    virtual bool ScriptCalleeOverride(int /*which*/, uint8_t * /*act*/) { return false; }
    // Milestone 61: BattleScriptExec / BSC_SetAction / BSC_SetTarget's callees that are VERIFIED
    // elsewhere (emu_btlact / emu_btlinit); the parity harness records them instead of running them
    // (which: 0 SetCommand(act, a), 1 ResetAction, 2 ClearCommand, 3 ClsChrGuard, 4 ClsWaitEffect,
    // 5 InitATBWait, 6 SetAtkTargetBuf(a kind, act, p target, b flags), 7 SetPlayAction(act, a),
    // 8 SetStartAction(act, a, b), 9 CheckEnemyPosition). false runs the port.
    virtual bool ExecCalleeOverride(int /*which*/, uint8_t * /*act*/, int32_t /*a*/, int32_t /*b*/, uint64_t /*p*/) {
        return false;
    }
    // Milestone 62 adds (same rule) 10 SetUseWeaponParam(act, a), 11 MoveBasePos(act, a frames, b keep),
    // 12 MovePos(act, a x, b y, p frames, -1), 13 AddMenuQueue(act), 14 DeadBtlCharacter(act, b),
    // 15 SetBtlPlayerParam(act, a member), 16 SetChrStatusNoDisp(act).
    // Milestone 63 adds 17 SetTargetNormalPhysicAttack(act, b flag), 18 SetTargetNormalMagicAttack(act,
    // a power, b = flag | neg << 1), 19 SetActionMagicAttack(act).
    // BattleScriptExec part 2's other callees: ScriptFx runs the presentation calls and the game-logic
    // callees that are not ported yet (which: btl::ScriptFxId in game/battle_script.h; p a second actor
    // or an effect object's address; v the int arguments) and returns the callee's result (EffectPlay: the
    // MtxEfcCtrl * or 0). ScriptMessage(idx): GameClass::StrParseMessageOneLine on the battle message
    // table entry [BattleClass+8][idx] (system_message.dat section 3, the battle text);
    // EfcManagerAddr: GetEfcManager()'s address for op 54's effect release (0: no mapped effects).
    virtual uint64_t ScriptFx(int /*which*/, uint8_t * /*act*/, uint64_t /*p*/, std::initializer_list<int32_t> /*v*/) {
        return 0;
    }
    virtual std::string ScriptMessage(int32_t /*idx*/) { return std::string(); }
    // Milestone 64: StartBottomMessage @ 0x397c48 is ported (btl::StartBottomMessage); its callees:
    // StrLineCount: GameClass::CalcStrLineCount(font, line, -1) (the font's wrap, presentation);
    // Malloc: _MALLOC(n) (the +0x7d80 line list, an address bt.Mem maps or 0);
    // CreateStrParseMessage: GameClass::CreateStrParseMessage(font, line, -1, list) (writes the lines'
    // char * into the list). App::setMemoryListType(5) / resetMemoryListType around them hold no state.
    virtual int32_t StrLineCount(const std::string & /*line*/) { return 0; }
    virtual uint64_t Malloc(int32_t /*n*/) { return 0; }
    virtual void CreateStrParseMessage(const std::string & /*line*/, uint64_t /*list*/) {}
    virtual uint64_t EfcManagerAddr() { return 0; }
};

// Milestone 58: the MtxGraphics3D the battle's draw functions take (+0x4ac the current colour, which
// BattleSceneDraw / BattleDraw store directly) and every draw callee they reach. The defaults draw
// nothing; the game implements them (battle_system.cpp), the parity harness records them.
struct Gfx {
    uint32_t color = 0xffffffffu;  // MtxGraphics3D +0x4ac
    virtual ~Gfx() = default;
    // MtxGraphics3D (FillRect uses `color`).
    virtual void SetDepthTest(bool /*on*/) {}
    virtual void PushMatrix() {}
    virtual void PopMatrix() {}
    virtual void Flip(int /*f*/) {}
    virtual void Translate(float /*x*/, float /*y*/, float /*z*/) {}
    virtual void FillRect(int32_t /*x*/, int32_t /*y*/, int32_t /*w*/, int32_t /*h*/) {}
    // GameClass's draw helpers: SetColor(gfx, c) / SetColor(c), FillRect, DrawWindow(gfx, x, y, w, h,
    // alpha), DrawString(gfx, s, x, y, align) / DrawString(s, x, y, align), DrawIcon(gfx, icon, x, y,
    // align, a, b, c), DrawValueString(v, x, y, align), DrawBtlIconAnime(gfx, kind, frame, flip, x, y,
    // alpha) (its last int argument is never set by these callers).
    virtual void GSetColor(uint32_t /*c*/, bool /*with_gfx*/) {}
    virtual void GFillRect(int32_t /*x*/, int32_t /*y*/, int32_t /*w*/, int32_t /*h*/) {}
    virtual void DrawWindow(int32_t /*x*/, int32_t /*y*/, int32_t /*w*/, int32_t /*h*/, int32_t /*a*/) {}
    virtual void DrawString(const std::string & /*s*/, int32_t /*x*/, int32_t /*y*/, int32_t /*align*/,
                            bool /*with_gfx*/) {}
    virtual void DrawIcon(int32_t /*icon*/, float /*x*/, float /*y*/, int32_t /*align*/, int32_t /*a*/, int32_t /*b*/,
                          int32_t /*c*/) {}
    virtual void DrawValueString(int32_t /*v*/, int32_t /*x*/, int32_t /*y*/, int32_t /*align*/) {}
    virtual void DrawBtlIconAnime(int32_t /*kind*/, int32_t /*frame*/, int32_t /*flip*/, float /*x*/, float /*y*/,
                                  int32_t /*alpha*/) {}
    // Milestone 64 (BottomMsgDraw): MtxFont::SetSize(size, false) on the MtxGraphics3D's font (+0x4b0; the
    // original skips a null font, so that check is the implementation's) and GameClass::GetIconSize(icon)
    // (its two outputs are unused by the caller).
    virtual void FontSetSize(int32_t /*size*/) {}
    virtual void GetIconSize(int32_t /*icon*/) {}
    // MtxParticleManager::Draw, MtxSpriteManager Reset / SetAnimeManager / SetObjctManager / SetEffect /
    // Sort / Draw; EfcHead: GetEfcManager()'s first MtxEfcCtrl (+8 next, +0x19 shown, +0x11c layer),
    // read through Battle::mem.
    virtual void ParticleDraw() {}
    virtual void SpriteReset() {}
    virtual void SpriteSetAnimeManager() {}
    virtual void SpriteSetObjctManager() {}
    virtual void SpriteSetEffect(uint64_t /*efc*/, int32_t /*layer*/) {}
    virtual void SpriteSort() {}
    virtual void SpriteDraw() {}
    virtual uint64_t EfcHead() { return 0; }
    // The BattleClass / MenuWidget draws not ported yet (PARITY-TODO each): DrawBtlBg @ 0x386d64,
    // StatusDispDraw @ 0x386f3c, ScreenEffectDraw @ 0x387204 (`off` the BattleClass offset of its int[]
    // argument), TopMessageDraw @ 0x387360, BottomMsgDraw @ 0x3874cc (ported: btl::BottomMsgDraw; the leaf stays
    // so BattleDraw's harness keeps recording it), DrawPlayerParamWindowTargetMode @
    // 0x38778c, DrawSkillInfoWindow @ 0x387bc0, DrawPlayerParamWindow @ 0x387f48, DrawEnemyParamWindow @
    // 0x388654, BattleScaduleWinDraw @ 0x3888a8, SelectTargetDraw @ 0x396300, MenuWidget::Draw @ 0x4138e4
    // (the widget's address) and GameClass::GetCommandAbilityData (called, its result unused).
    virtual void DrawBtlBg() {}
    virtual void StatusDispDraw() {}
    virtual void ScreenEffectDraw(int32_t /*off*/, int32_t /*x*/, int32_t /*y*/, int32_t /*w*/, int32_t /*h*/) {}
    virtual void TopMessageDraw() {}
    virtual void BottomMsgDraw() {}
    virtual void DrawPlayerParamWindowTargetMode() {}
    virtual void DrawSkillInfoWindow() {}
    virtual void DrawPlayerParamWindow() {}
    virtual void DrawEnemyParamWindow() {}
    virtual void BattleScaduleWinDraw() {}
    // Milestone 96: SelectTargetDraw is ported (btl::SelectTargetDraw); true skips it (emu_btldraw stubs it in the
    // original and records the call).
    virtual bool SelectTargetDrawOverride() { return false; }
    // GameClass::DrawCursor(x, y, flip, alpha) @ 0x3dc5cc (the hand cursor; DrawTargetCursor's leaf).
    virtual void DrawCursor(int32_t /*x*/, int32_t /*y*/, int32_t /*flip*/, int32_t /*alpha*/) {}
    // SelectTargetDraw's store of the single target's BTLACT into BattleClass+0x7c60 (a state write in the draw:
    // the live game applies it once per tick, as the original's draw runs once per logic step).
    virtual void SetTargetAct(uint64_t /*act*/) {}
    virtual void MenuWidgetDraw(uint64_t /*widget*/) {}
    virtual void GetCommandAbilityData(int32_t /*id*/) {}
    // Strings: GameClass::GetSystemMessage(id), [GameClass+0x4de00][idx], GetItemData(id) +0 (the name).
    virtual std::string SystemMessage(int32_t /*id*/) { return std::string(); }
    virtual std::string MenuText(int32_t /*idx*/) { return std::string(); }
    virtual std::string ItemName(int32_t /*id*/) { return std::string(); }
    // Milestone 112 (battle_windows.cpp). GameClass::DrawBorderWindow(gfx, x, y, w, h, alpha, lit, 1, false),
    // GetIconRect(icon): x, y, w, h; GetIconSize's width, stringWidth, DrawStringMultiLine(gfx, s, x, y, align, n),
    // DrawBtlStatusAnime(gfx, kind, frame, x, y, flip, alpha); GetTexture(slot) (none: false; `size` its +0x38 /
    // +0x3c, `loaded` its +4) and MtxGraphics3D::DrawImageEx on it; MtxEfcCtrl::Draw(gfx, NULL).
    virtual void DrawBorderWindow(int32_t /*x*/, int32_t /*y*/, int32_t /*w*/, int32_t /*h*/, int32_t /*a*/, int32_t /*lit*/) {}
    virtual void IconRect(int32_t /*icon*/, int32_t *r) { r[0] = r[1] = r[2] = r[3] = 0; }
    virtual int32_t IconWidth(int32_t /*icon*/) { return 0; }
    virtual int32_t StringWidth(const std::string & /*s*/) { return 0; }
    virtual void DrawStringMultiLine(const std::string & /*s*/, int32_t /*x*/, int32_t /*y*/, int32_t /*align*/, int32_t /*n*/) {}
    virtual void DrawBtlStatusAnime(int32_t /*kind*/, int32_t /*frame*/, float /*x*/, float /*y*/, int32_t /*flip*/, int32_t /*a*/) {}
    virtual bool Texture(int32_t /*slot*/, bool * /*loaded*/, int32_t * /*size*/) { return false; }
    virtual void DrawImageEx(int32_t /*slot*/, const float * /*x y w h u v uw vh*/, int32_t /*flip*/, uint32_t /*colour*/, int32_t /*mode*/) {}
    virtual void EfcDraw(uint64_t /*efc*/) {}
    // The member record +0x1a180 + id * 0x4c4's name; the name at a BTLACT's +8; GameClass::SetUserMember(*that) and
    // GetUserMemberString(k) on it; GetEnemyData(id)'s name; GetItemData / GetMgcData(id)'s name (0) and text (1).
    virtual std::string MemberName(int32_t /*id*/) { return std::string(); }
    virtual std::string MemberNameAt(uint64_t /*member*/) { return std::string(); }
    virtual std::string UserMemberString(uint64_t /*member*/, int32_t /*k*/) { return std::string(); }
    virtual std::string EnemyName(int32_t /*id*/) { return std::string(); }
    virtual std::string ItemText(int32_t /*id*/, int32_t /*which*/) { return std::string(); }
    virtual std::string MagicText(int32_t /*id*/, int32_t /*which*/) { return std::string(); }
};

struct Battle {
    std::vector<uint8_t> b = std::vector<uint8_t>(kBattleSize, 0);
    uint64_t base = 0;  // the address of BattleClass+0 the stored pointers use
    uint64_t roster_base = 0;  // the address of GameClass+0x1a180 (BTLACT +0x8 pointers)
    int32_t game_mode = 0;     // GameClass+0x8 (SetBtlPlayerParam's layout: 0 / 1)
    int32_t party_slots = kPartySlots;
    int32_t wait_mode = 0;   // GameClass+0x1a14c: the config's battle mode (0 wait, 1 active)
    int32_t cursor_memory = 0;  // GameClass+0x1a158: the config's cursor location (1 remember)
    int32_t language = 0;       // GameClass+0xc (BattleScaduleWin's reward lines: 0 / 5 no space)
    // Milestone 54: the global s_ListRowCountAdj (GOT 0x45ca80: the list rows' height
    // divisor - 5) and GameClass+0x169d0 (the skill window's +0x18).
    int32_t list_row_adj = 0;
    int32_t game_169d0 = 0;
    // Milestone 56: InitBtl's config reads, GameClass+0x1a150 (the battle speed index: table
    // 0x318780) and +0x1a154 (table 0x318798).
    int32_t speed_idx = 0;
    int32_t config_154 = 0;
    // Milestone 57: BattleSceneInit's GameClass reads, +0x17608 (copied to +0x8bb0, EndBattle's
    // ModeChange) and +0x1a17c (the roster count its cursor-memory loops walk).
    int32_t game_17608 = 0;
    int32_t roster_count = 0;
    // Milestone 58: GameClass+0x17568 (the frame counter the pause icon blinks on).
    int32_t game_17568 = 0;
    // Milestone 60: BufferControl::Get() on GameClass+0x4df38 (the battle-script buffer, bsc.dat): its
    // bytes and the address the original's stored pointer (BattleClass+0x81b8) holds; 0 = not loaded.
    const uint8_t *bsc = nullptr;
    size_t bsc_size = 0;
    uint64_t bsc_addr = 0;
    // Milestone 65: [GameClass+0x4dea0], btlanm_sp.dat (LoadBootData @ 0x3dd464): its bytes and address
    // (the battle models' animation table); app_188: [App]+0x188 (the App object the global at GOT 0x45ca58
    // points to, +0 the GameClass *): the 8 bytes the animators' +0x78 take.
    const uint8_t *btlanm = nullptr;
    size_t btlanm_size = 0;
    uint64_t btlanm_addr = 0;
    uint64_t app_188 = 0;
    ability::GameState *g = nullptr;
    Hooks *h = nullptr;
    // Milestone 67: an observer CalcPhysicAttackDmg calls on entry (src, dst, power) before
    // anything else; it must not change state. Null in the game unless FFD_DUMP_PHYS is set
    // (tools/parity/emu_spar.py re-runs the original on the dumped images).
    void (*phys_probe)(const Battle &, const uint8_t *, const uint8_t *, int32_t) = nullptr;
    // A BTLACT outside the 13 image slots (the parity harness's free-standing
    // actor) and the address it stands for, so its self pointer (+0x4a0,
    // the queues) keeps the original's value. Null in the game.
    uint8_t *ext_act = nullptr;
    uint64_t ext_ptr = 0;
    // Objects outside the image that stored pointers reach: the battle menu's
    // widgets ([+0x6e38] MenuWidget, [+0x6e40] the command MenuItem list, its
    // +0xb0 item pointers, [+0x6e48] the panel) and the actors' sprite objects
    // (BTLACT +0x648). An address resolves to bytes here; BattleMain /
    // StatusDispExec / CheckEscape read and write them like the original.
    struct Region {
        uint64_t addr;
        uint8_t *p;
        size_t n;
    };
    std::vector<Region> mem;
    uint8_t *Mem(uint64_t addr, size_t n) const {
        for (const Region &r : mem)
            if (addr >= r.addr && addr - r.addr + n <= r.n) return r.p + (addr - r.addr);
        return nullptr;
    }

    uint8_t *Act(int i) { return &b[kActBase + static_cast<size_t>(i) * kActSize]; }
    // A stored BTLACT * -> actor index, or -1.
    int ActorOf(uint64_t ptr) const;
    uint64_t ActPtr(int i) const { return base + kActBase + static_cast<uint64_t>(i) * kActSize; }
};

// BattleClass::SetBtlPlayerAbility(BTLACT &) @ 0x38bb80..0x38be24.
void SetBtlPlayerAbility(ability::GameState &g, Hooks &h, uint8_t *act);
// BattleClass::CheckEquipFlag(BTLACT &, int) @ 0x39cfa4..0x39d10c.
bool CheckEquipFlag(const ability::GameState &g, const uint8_t *act, uint32_t flag);
// BattleClass::IsAtkRangeBack(BTLACT &) @ 0x39e98c..0x39eac0: true when the
// rows matter for this attacker's physical attack.
bool IsAtkRangeBack(const ability::GameState &g, Hooks &h, const uint8_t *act);
// BattleClass::CheckCounter() @ 0x38ed3c..0x38f0ec: true when a counter (or
// a reaction script) started.
bool CheckCounter(Battle &bt);
// BattleClass::InitDropData() @ 0x39c920.
void InitDropData(Battle &bt);
// BattleClass::AddDropExp / AddDropGil / AddDropAP(int) @ 0x39c950 / 0x39c9ac / 0x39ca08.
void AddDropExp(Battle &bt, int32_t v);
void AddDropGil(Battle &bt, int32_t v);
void AddDropAP(Battle &bt, int32_t v);
// BattleClass::AddDropItem(int) @ 0x39ca60..0x39cbbc.
void AddDropItem(Battle &bt, int32_t item);
// BattleClass::AddEnemyDropData(BTLACT &) @ 0x39c4f8..0x39c794.
void AddEnemyDropData(Battle &bt, const uint8_t *act);
// BattleClass::BattleScaduleWin() state 1 @ 0x390760..0x391088: the reward
// step (passive bonuses, gil + AddMoney, the EXP share, JP). Runs with
// BattleClass+0x6e00 == 1 and leaves the next state there.
void WinRewardStep(Battle &bt);

// GameClass::CalcParamLimitAdjust(int) @ 0x3e6718: above 100 counts half.
int32_t CalcParamLimitAdjust(int32_t v);
// BattleClass::SetMemberStatus(BTLACT &, int) @ 0x396040..0x3961a8: the
// party actor's battle stats from MEMBER_STATUS `member` (+0x8 pointer,
// +0x28 level, +0x2c.. HP / MP / STR / VIT / INT / MND / ATK / ACC / DEF..,
// +0x68 AGI, +0x6c.. element / status words, +0x9c).
void SetMemberStatus(Battle &bt, uint8_t *act, int32_t member);
// BattleClass::SetBtlEquipParam(BTLACT &) @ 0x3961ac..0x3962fc: the hands
// (+0x15c dual, +0x160 hand mask, +0x164 / +0x168 item ids, +0x16c / +0x170
// weapon kinds). The two item pointers it leaves at BattleClass+0x8198 /
// +0x81a0 are scratch past the modelled image (not kept).
void SetBtlEquipParam(Battle &bt, uint8_t *act);
// BattleClass::CalcMyTimer(BTLACT &) @ 0x38a830..0x38a904: the ATB wait.
int32_t CalcMyTimer(const Battle &bt, const uint8_t *act);
// BattleClass::AddDamageHP(BTLACT *, int) @ 0x39e7f8..0x39e894: +0xbc flags,
// +0xc8 the pending HP change (capped 9999, or 99999 with BattleClass+0x7df2
// bit 0, halving the part above 9999).
void AddDamageHP(const Battle &bt, uint8_t *act, int32_t dmg);
// BattleClass::SetBtlPlayerParam(BTLACT &, int) @ 0x39ab30..0x39ad44, its
// data part. The object slot (+0x648, GetObjManager), SetBtlPlayerModel @
// 0x39a580 and SetStatusPal @ 0x39ad48 are presentation (PLATFORM in the port).
void SetBtlPlayerParam(Battle &bt, uint8_t *act, int32_t member);

// BTLACT::Init() @ 0x3ad380..0x3ad5a8, its data stores (the byte-image form the emu_btlact harness checks).
void InitAct(uint8_t *act);
// BTLACT::Init() whole (Milestone 96): the data stores, then MtxAnmCtrl::Initialize on the two model animators
// (+0x650 / +0x740) through Hooks::AnmInitialize (emu_ticks found the live animators left zero).
void InitAct(Battle &bt, uint8_t *act);
// BattleClass::CalcPhysicAttackDmg(BTLACT &src, BTLACT &dst, int power)
// @ 0x39eb9c..0x39f150 on BTLACT images: the attack multiplier (party: STR /
// level / the HP-scaled passives MEMBER_STATUS +0x1a0 / +0x1a4; monsters the
// record byte * 64, times power %), CalcElementPoint, the killer bits
// (+0x84 / +0x88), the defence, Rand(max(128, ATK * 64 / 20)), the target's
// +0x144 / +0x148 / VIT' cuts, CalcRevisionDmg, the rows (IsAtkRangeBack) and
// defend. Negative = the target is healed (absorbing element).
int32_t CalcPhysicAttackDmg(Battle &bt, uint8_t *src, uint8_t *dst, int32_t power);
// BattleClass::SetNormalPhysicAttack(BTLACT &src, BTLACT &dst, bool)
// @ 0x39f1fc..0x39f858: one physical swing. Early misses (+0xbc bit 1), the
// hit roll Rand(10000), the +0x1a4 hit flags, the damage (absorb / drain
// / MP swaps), the pending HP (+0xc8) / MP (+0xd0) changes on both actors,
// the on-hit passives (HP drain, MP on damage taken), the added status roll
// Rand(99) (+0xe0 / +0xc4) and the +0xbc bit 29 marks.
void SetNormalPhysicAttack(Battle &bt, uint8_t *src, uint8_t *dst, bool flag);
// BattleClass::SetBtlEnemyParam(BTLACT &, int monster, int x, int y, int flags)
// @ 0x39b1ac..0x39b578, its data part: InitAct, the monster record's stats
// (+0x28.. level, HP, ATK..MEVA, AGI + Rand(range), elements, +0x84..+0x9c),
// the status / flag bits, BattleClass+0x7e00 (flags bit 0 clear) or the
// dead-on-arrival form (bit 0), SetBtlEquipParam and the starting statuses
// (Hooks::SetMagicStatus, 10 turns). The object slot (+0x648) pops from
// Hooks::NewObject; on a mapped object the half size (+0xb0 / +0xb4) is added
// to the layout position (+0x63c / +0x640) and the dead-on-arrival pose set
// (Milestone 56). SetBtlEnemyModel and the animators are presentation (PLATFORM).
void SetBtlEnemyParam(Battle &bt, uint8_t *act, int32_t monster, int32_t x, int32_t y, int32_t flags);

// Milestone 65: the battle models.
// BattleClass::ReadBtlPlayerModel(MEMBER_STATUS, MtxAnmCtrl &, slot, cur, b5, b6, flags) @ 0x39a6e8..0x39a89c:
// the party model word (pal << 24 | image-pal << 16 | image) from the status (+0xb4 bit 5 / bit 4: the
// toad / mini models), the override (+0xb0: +0xb2 / +0xb4 / +0xb5), the job's (+0x34, job level +0x31:
// job +0x11 / +0x14) or the member's own (+0xb6 / +0xb8 / +0xba); on a change the palette slot is
// reset, the chara image loaded and the animator re-pointed. Returns the new word (or `cur`).
int32_t ReadBtlPlayerModel(Battle &bt, const ability::MemberImage &m, uint64_t anim, int32_t slot, int32_t cur, bool b5,
                           bool b6, int32_t flags);
// BattleClass::SetBtlPlayerModel(BTLACT &) @ 0x39a580..0x39a6e8: a party actor's model (+0x628 = 1;
// +0x1c / +0x20 / +0x24 and the object's layer / size words on a change).
void SetBtlPlayerModel(Battle &bt, uint8_t *act);
// BattleClass::SetBtlEnemyModel(BTLACT &, image, pal, swap) @ 0x39a89c..0x39ab30: the monster image
// (>= 0x200: a chara image) into animator +0x830 (or the other one with `swap`), +0x20 / +0x24, the
// animator's frame size (parted: 32 x 48 and the btlanm_sp.dat animation; else the texture's), the
// object's size and layer.
void SetBtlEnemyModel(Battle &bt, uint8_t *act, int32_t image, int32_t pal, bool swap);
// The callers' entry: Hooks::ExecCalleeOverride 20 (act, image, pal, swap) / 21 (act) first (true: the
// harness recorded or stubbed it), else the port above.
void CallSetBtlEnemyModel(Battle &bt, uint8_t *act, int32_t image, int32_t pal, bool swap);
void CallSetBtlPlayerModel(Battle &bt, uint8_t *act);

// BattleClass::SetChrStatusNoDisp(BTLACT &) @ 0x3892bc..0x38936c, data part:
// +0x834 = 0, the +0x188 effect released (to the effect manager: PLATFORM)
// and cleared, +0x505 = 0.
void SetChrStatusNoDisp(Battle &bt, uint8_t *act);
// BattleClass::SetStartAction(BTLACT &, int action, bool keep) @ 0x39ccbc..0x39cf68:
// BattleClass+0x7df4 |= 8; the actor's slot (+0x4) joins the queue at
// +0x8138 (13 s32, -1 free; +0x8134 counts new entries; a full queue
// returns at once); a counter (10) with equip flag 0x8000 sets +0x7df0 bit
// 16; +0x504 = 1, +0x508.. the action, +0x50c the serial (+0x8130 + 1),
// +0x608 = 0; without `keep`, SetChrStatusNoDisp.
void SetStartAction(Battle &bt, uint8_t *act, int32_t action, bool keep);
// BattleClass::DamageActionExec() @ 0x38f0f8..0x38f650, data part: with
// +0x7db0 set, the hurt marks (+0xbc bit 3 with a negative +0xc8 / +0xd0:
// SetChrStatusNoDisp, +0x629, +0x7db6), the
// effect waits folded into +0x7df4 bit 1 / +0x7df8, then every hit actor's
// pending changes moved on (+0xc8 -> +0xcc, +0xd0 -> +0xd4, +0xd8 -> +0xdc,
// +0xe0 -> +0xe4) and its +0xbc / +0xc0 / +0xb8 / +0x1fc bits; returns
// whether the damage display runs (+0x7db1 and a hit / +0x504 actor).
int32_t DamageActionExec(Battle &bt);

// BattleClass::SetUseWeaponParam(BTLACT &, int hand) @ 0x3a0a50..0x3a0ba0:
// +0x174 = hand, +0xc0 bits 16 / 17 cleared, +0x178 the hand used
// (-1: the first hand holding a weapon kind), +0x17c its item (none when
// the actor is +0xb4 & 0x30 or the hand is empty) and, with +0xc0 bit 15,
// the item's +0x26 bits 11 / 12 -> +0xc0 bits 17 / 16; a party actor then
// takes that hand's ATK / ACC / element / status words from MEMBER_STATUS
// (+0x224.. per hand, or the +0x20c.. totals for -1 / hand >= 2).
void SetUseWeaponParam(Battle &bt, uint8_t *act, int32_t hand);

// BattleClass::ReflectionDamageOne(BTLACT &) @ 0x3a2904..0x3a2d24: the
// pending changes land. +0xcc / +0xd4 / +0xdc / +0xe4 take +0xc8 / +0xd0 /
// +0xd8 / +0xe0 (which clear); HP (+0x30) += +0xcc (or the +0x634 override
// with +0x632) kept in 0..max (+0x1a4 bit 9 and +0x1ac count a hit), MP
// (+0x38) += +0xd4 kept in 0..+0x34; then the status clear / add, the KO
// and stone revivals, the starting statuses (+0xe8 / +0xec, +0x9c), the
// +0x228 reflect count, the +0x134 magic's reflect fields, +0xb8 bit 29
// (HP <= max / 8), death or transform, and the next action
// (SetStartAction(0x10)). Returns whether the actor's step goes on.
int32_t ReflectionDamageOne(Battle &bt, uint8_t *act);
// BattleClass::ReflectionDamage() @ 0x38f654..0x38f768: ReflectionDamageOne
// for every present actor with +0xbc bit 10 (+0x629 = 0 first); then for
// all 13 slots +0xc4..+0xeb and +0x134 cleared, +0xbc &= 0x5ffcf000 and the
// word +0xec + 4 * slot cleared; CalcBattleFieldParam / CalcActivateParam
// (hooks); +0x8130 restored; +0x7df4 bit 3 when a step goes on and +0x7db5.
int32_t ReflectionDamage(Battle &bt);

// BattleClass::CalcMagicDmg(BTLACT &src, BTLACT &dst) @ 0x3a03c4..0x3a0a4c on
// BTLACT images: the VERIFIED ffd::game::CalcMagicDamage (battle_formula.cpp)
// fed from the images (magic GetMgcData(src+0x46c), BattleClass+0x11c /
// +0x7f08 / +0x7f10 targets) with its callees the VERIFIED image functions
// (GetCharacterParam(act, 4, k), CalcElementPoint(dst, e, true),
// CalcRevisionDmg(src, d, false), SetUseWeaponParam + CalcPhysicAttackDmg,
// GetItemData +0x1e). The +0xb8 / +0xc0 flag bits land in the image first,
// as the original stores them before its callees read the words.
int32_t CalcMagicDmg(Battle &bt, uint8_t *src, uint8_t *dst);
// BattleClass::CalcMagicHpDamage(MGC_DATA &, BTLACT &src, BTLACT &dst) @
// 0x3a0ba4..0x3a0e58 / CalcMagicMpDamage @ 0x3a0e5c..0x3a1068: CalcMagicDmg,
// the drain pair (+0x42 bit 1 with the +0x84 bit 7 reflect), the kind (+0x24:
// 1 damage, 2 drain, 3 gravity-style "to 1" via +0x632 / +0x634, 4 the src
// marks), the pending +0xc8 (HP, 9999 / 99999 cap) or +0xd0 (MP, +0xc8 pulled
// into -999..999) changes and the +0xbc bit 29 marks. `mg` is the 0x58-byte
// magic record.
void CalcMagicHpDamage(Battle &bt, const uint8_t *mg, uint8_t *src, uint8_t *dst);
void CalcMagicMpDamage(Battle &bt, const uint8_t *mg, uint8_t *src, uint8_t *dst);
// BattleClass::SetMagicDamage(BTLACT &src, BTLACT &dst) @ 0x3a1314..0x3a19f8: one
// spell on one target (magic GetMgcData(src+0x46c)): the +0x42 bit 6 /
// bit 9 reflect forms, the +0x1a4 hit flags, the +0x34 full-recover kinds
// (9999 HP / 999 MP / both / the revive reset), the +0x22 effect (1 HP:
// CalcMagicHpDamage, 2 MP: CalcMagicMpDamage, 3 the field effect, 4 +0x134,
// 5 BattleClass+0x7db8), the +0x3e status forms (1 fixed, 2 the +0xd8
// clears, 3 one random status of the +0x40 mask: Rand(count)), and the
// +0x38 statuses with their +0x32 turns (halved over several live targets,
// Rand(100) for status 16) into +0xe8 / +0xec.
void SetMagicDamage(Battle &bt, uint8_t *src, uint8_t *dst);

// The status layer (Milestone 38). The two ring queues hold absolute BTLACT
// pointers: the menu queue +0x7ff0 (13, head +0x7fe8, tail +0x7fec), the
// command queue +0x8060 (head +0x8058, tail +0x805c), scratch +0x80c8.
void AddMenuQueue(Battle &bt, uint64_t act_ptr);     // @ 0x391c54: not enemies, not twice
void AddCommandQueue(Battle &bt, uint64_t act_ptr);  // @ 0x391ae4: not twice
// BattleClass::ClearCommand(BTLACT &) @ 0x39c30c: the command state reset
// (+0xa8 = 100, +0xb0, +0xb8 / +0xbc / +0xc0 masks, +0x418.., +0x468 = 0,
// +0x46c / +0x470 = -1) and both queues rebuilt without the actor.
void ClearCommand(Battle &bt, uint8_t *act);
void ClsWaitEffect(Battle &bt, uint8_t *act);               // @ 0x39bee4: +0x188 / +0x190 / +0x198 cleared
void ClsChrGuard(Battle &bt, uint8_t *act);     // @ 0x39c0d4: the guard / wait statuses off
// BattleClass::InitATBWait(BTLACT &) @ 0x39b884: the haste / +0x20c / +0x214
// counts, +0x408 = 0, +0x40c = max(1, CalcMyTimer * +0x13c / 100), +0x13c =
// 100, the +0x238 (stop) and +0x23c counts.
void InitATBWait(Battle &bt, uint8_t *act);
// BattleClass::ClsStatus(BTLACT &) @ 0x3a2e54: the +0xdc cures of +0xb4 (KO:
// HP back, max for enemies / +0xbc bit 31, else max / 16 + Rand(max / 16)).
void ClsStatus(Battle &bt, uint8_t *act);
// BattleClass::SetMagicStatus(BTLACT &, int status, int turns) @ 0x3a32c4:
// status 0..17 (table 0x318503) with its counters (turns * BattleClass+0x7de0);
// +0x98 immunities; returns whether it took.
int32_t SetMagicStatus(Battle &bt, uint8_t *act, int32_t status, int32_t turns);

// BattleClass::ClsDeadChrStatus(BTLACT &) @ 0x39bf98..0x39c0d0: +0x408 = 0,
// ClsChrGuard, the haste / +0x20c / +0x214 counts off, the +0xb4 statuses a
// KO / stone clears, the BTLACT::Init percentages, +0xa8 = 100, +0xb8 /
// +0xbc masks, +0x1b0..+0x25f cleared, the +0x9c permanent statuses again.
void ClsDeadChrStatus(Battle &bt, uint8_t *act);
// BattleClass::AddSlowlyStone(BTLACT &, int) @ 0x38a760..0x38a82c: the slow
// petrification (+0xb4 bit 8, +0x1f8 count to 20, +0x1f4 = timer * 5 / 4);
// at 20 the actor turns to stone (enemies: DeadBtlCharacter). Returns 1 then.
int32_t AddSlowlyStone(Battle &bt, uint8_t *act, int32_t n);
// BattleClass::AddStatus(BTLACT &) @ 0x3a2fd4..0x3a32c0: the +0xe4 statuses
// a hit adds to +0xb4 (KO: HP 0; stone; slow stone; 0x600c; stop / sleep with
// their counts and ClearCommand / CheckPlayerAutoCommand; 3 with +0x1d8;
// 0x1800 with +0x1c4 / +0x22c / +0x230 / +0x234; 0x30 toggled). Returns 1
// only when slow stone kills an enemy.
int32_t AddStatus(Battle &bt, uint8_t *act);

// BattleClass::ResetAction(BTLACT &) @ 0x39c798..0x39c91c: the actor leaves the
// action queue (+0x8138 slot = -1, +0x8134 - 1), its current +0x508 entry
// (+0x608) is cleared, +0x504 / +0x506 (with BattleClass+0x6ce8) and
// +0x7df0 bit 16 reset.
void ResetAction(Battle &bt, uint8_t *act);
// BattleClass::DeadBtlCharacter(BTLACT &, bool) @ 0x389d34..0x389f3c: a death:
// the battle-script word (+0xbc bit 28), an enemy's drops (AddEnemyDropData),
// its dying action (SetStartAction 0x17 / 0x18 / 0x19 / 0x1b) or ResetAction,
// BattleClass+0x7e00 - 1 / +0x7dec bit 14, then HP 0, ClsDeadChrStatus, KO,
// ClearCommand, InitATBWait.
void DeadBtlCharacter(Battle &bt, uint8_t *act, bool flag);

// BattleClass::ReturnBtlCharacter(BTLACT &) @ 0x39c23c..0x39c308: a revival:
// KO off, an enemy back in BattleClass+0x7e00 (+0x7dec bit 14, action 0x16),
// a party member +0x638 = 0 (action 0x10); SetStartAction, ClsDeadChrStatus,
// +0xb8 bit 29 (HP <= max / 8), ClearCommand, InitATBWait.
void ReturnBtlCharacter(Battle &bt, uint8_t *act);

// BattleClass::CheckMagicStatusInterval(BTLACT &, int status) @ 0x38a308..0x38a75c
// (table 0x318107): one status's per-tick count (the stat steps back to
// x1, the +0xb8 bits off, the +0x1c8 regen heal, the +0x1d0 poison loss with
// death, the +0x1ec / +0x1f0 doom count). Returns 0 nothing, 1 ended, 2 died,
// 3 healed.
int32_t CheckMagicStatusInterval(Battle &bt, uint8_t *act, int32_t status);
// BattleClass::CheckChrStatusInterval() @ 0x389370..0x389c70: the status tick
// for all 13 actors (the BattleClass+0x15c field flash, the +0x14c / +0x150
// side HP / MP ticks from +0x120 / +0x124, the +0x9c permanent statuses, the
// 18 CheckMagicStatusInterval counts, slow stone, the +0x1c4 / +0x230 and
// poison (+0x1d8) counters). Returns whether the damage display / an action
// must run.
int32_t CheckChrStatusInterval(Battle &bt);

// BattleClass::CheckEnemyAutoAction(BTLACT &) @ 0x38c324..0x38c448: a confused /
// berserk enemy's own action (Rand(9999) < 7000: 6, else 2) unless its battle
// script decides; +0x434 / +0x448 / +0x41c, BattleClass+0x81c4 = 1. Returns 1 then.
int32_t CheckEnemyAutoAction(Battle &bt, uint8_t *act);
// BattleClass::CheckBattleEnd() @ 0x388ff0..0x389118: no living party member
// (+0x7dec bit 9, +0x6dfc = 4) or no living enemy (+0x7dec bit 8, +0x6dfc = 3,
// SetChrStatusNoDisp on the party slots); returns 1 when the battle ends.
int32_t CheckBattleEnd(Battle &bt);
// BattleClass::BattleScaduleMain() @ 0x38fd44..0x39055c: one scheduler frame:
// the wait-mode / menu holds, the battle scripts, CheckCounter, CheckBattleEnd,
// CheckChrStatusInterval, then the command queue's head starts its action
// (enemies: CheckEnemyAutoAction / SetStartAction(0x12); party: the chosen
// command, SetStartAction(10)) or, if none is ready, every actor's ATB
// counter (+0x408 / +0x40c, +0x410 / +0x414) fills and the full ones join the
// menu (party) or command (enemies) queue.
void BattleScaduleMain(Battle &bt);
// BattleClass::SetCommand(BTLACT &, int cmd) @ 0x38b220..0x38b578: the chosen
// command (+0x474) and its wait (+0x414 = CalcMyTimer, or BattleClass+0x7de0
// << 4, or the spells' cast time, x the command record's +0x10 %, at least a
// quarter with +0xb5 & 6, cut by the member's +0x14c %), +0x410 = 0, +0x13c,
// +0xbc bit 20; the wait / guard bits cleared; with no wait left the actor
// joins the command queue at once (+0xbc bits 20 -> 21).
void SetCommand(Battle &bt, uint8_t *act, int32_t cmd);
// BattleClass::StartTopMessage(const char *, int frames) @ 0x38b074..0x38b0e4: the
// top message (+0x7c6c = 1, the text at +0x7c6d, +0x7d70 = max(1, frames *
// +0x7de4 / 16) or the frames as given when < 1, +0x7d74 = -1).
void StartTopMessage(Battle &bt, const std::string &msg, int32_t frames);
// BattleClass::ChrActionExec() @ 0x38f810..0x38fd40: every queued actor
// (+0x8138) whose current +0x508 entry is due (serial >= +0x8130) runs its
// action step (every handler ported since Milestone 52; the inline kinds 0 / 3 / 4
// / 15 / 23 / 26 here). Returns whether any action ran.
int32_t ChrActionExec(Battle &bt);
// BattleClass::BattleScadule() @ 0x385c1c..0x3860ec: the battle's frame:
// DamageActionExec, ReflectionDamage, then ChrActionExec / BattleScriptExec
// while an action is queued, else the +0x6dfc state (0 the opening message,
// 1 the wait poses, 2 BattleScaduleMain, 3 BattleScaduleWin, 4..7 Lose / Escape /
// End / Telepo).
void BattleScadule(Battle &bt);

// The action handlers (Milestone 44). Each runs one step of the actor's current
// +0x508 entry (+0x608 index, 32 bytes: +0 kind, +4 serial, +8 step).
// BattleClass::SetPlayAction(BTLACT &, int kind) @ 0x39bb04..0x39bbec: a queued
// actor (+0x8138) moves on to its next entry (+0x608 + 1: kind, serial
// +0x8130 + 1); otherwise SetStartAction(act, kind, false).
void SetPlayAction(Battle &bt, uint8_t *act, int32_t kind);
// BattleClass::EneActionStart(BTLACT &) @ 0x3a7c40..0x3a7d4c: step 0 plays the
// enemy's chosen action (+0x81c4); step 1 turns the entry into ChrActionEnd (0x11).
void EneActionStart(Battle &bt, uint8_t *act);
// BattleClass::ChrActionEnd(BTLACT &) @ 0x3a7974..0x3a7c40 (table 0x318530):
// 0 the damage targets and display, 1 the damage step (+0x7db4), 2 the wait
// poses and the walk home, 3 the action's state cleared (ResetAction,
// InitATBWait, SetChrWaitAnim).
void ChrActionEnd(Battle &bt, uint8_t *act);
// BattleClass::ChrActionStart(BTLACT &) @ 0x3a4d70..0x3a59fc (tables 0x318516 /
// 0x31851e): a party command's steps (0..3 the start, the fusion check and
// the command's action; 100 / 300 / 301 the repeats; 200..203 the cover
// helpers, the walk home and the end; 500..502 the fusion flash).
void ChrActionStart(Battle &bt, uint8_t *act);

// The physical attack and its targeting (Milestone 45). The target lists hold
// absolute BTLACT pointers: the build list +0x7ea0 (count +0x7e9c), the
// action's targets +0x7f10 (count +0x7f08), the cover list +0x7f80.
// MenuClass::IsBothHand(int hand, int member) @ 0x411064..0x4110e4: the item in
// hand 0 / 1 (MEMBER_STATUS +0x4e) is two-handed (item +0x26 bit 0) or a
// bit-1 item held by a member with +0x12c bit 1.
bool IsBothHand(const ability::GameState &g, int32_t hand, int32_t member);
// BattleClass::CheckClitical(BTLACT &) @ 0x39e460..0x39e54c: Rand(10000) under
// 500 (party with a weapon: 300, 800 with a two-handed one).
bool CheckClitical(Battle &bt, const uint8_t *act);
// BattleClass::CheckProtect(BTLACT &src, BTLACT &dst) @ 0x3a1c4c..0x3a1e44: an
// enemy hits a weak (+0xb8 bit 29) party member; a party member with the
// cover passive (MEMBER_STATUS +0x140 %, Rand(100)) and the most HP goes to
// +0x7f80 (count +0x7f78).
bool CheckProtect(Battle &bt, const uint8_t *src, const uint8_t *dst);
// BattleClass::SetTarget(BTLACT &, int flags) @ 0x39d3f0..0x39d564: appends the
// actor (pointer `p`) to +0x7ea0 unless already there, gone (+0xb8 &
// 0x20400), KO / stone without flags bit 1 / bit 2 or a party member with
// +0xb8 bit 11.
bool SetTarget(Battle &bt, uint64_t p, int32_t flags);
// BattleClass::SetRandomTarget(int side, int flags) @ 0x39d62c..0x39d838: one
// target of the party (0) or the enemies: a provoker at once, else a
// +0x4000-equip holder at Rand(100) < 50, else a Rand(weights) pick (3 for
// +0xa0 == 0, 2 otherwise).
int32_t SetRandomTarget(Battle &bt, int32_t side, int32_t flags);
// BattleClass::CreateTargetIDList(int *ids, int kind, int flags, BTLACT *) @
// 0x38bfd0..0x38c324 (table 0x318120): the target ids for a menu kind
// (party slots, the enemies sorted by their sprites' screen position through
// GameClass::QuickSort @ 0x3e2d48, the -2 / -4 / -6 entries). `out` gets the
// s32 ids (little endian); returns their count.
int32_t CreateTargetIDList(Battle &bt, uint8_t *out, int32_t kind, int32_t flags, uint64_t act_ptr);
// BattleClass::SetAtkTargetBuf(int kind, BTLACT *act, BTLACT *target, int flags)
// @ 0x39d838..0x39de80 (table 0x3184d0): the action's targets for a target
// kind (0..12) into +0x7f10 / +0x7f08, flags into +0x7e98.
void SetAtkTargetBuf(Battle &bt, int32_t kind, uint8_t *act, uint64_t target, int32_t flags);
// BattleClass::ChrActionAttack(BTLACT &) @ 0x3a59fc..0x3a62dc (table 0x318526):
// 0 the flash, 1 the targets, cover, the counter-block roll, the critical
// and one SetNormalPhysicAttack per target; 2 / 3 / 4 / 5 the added-status
// messages, the second hand and the counterattack check; 500 / 501 the
// counterattack.
void ChrActionAttack(Battle &bt, uint8_t *act);

// Milestone 46: the frame driver around BattleScadule (BattleClass::BattleMain
// @ 0x384164 calls BattleScadule only while IsBtlWait is false), the auto
// command, the top message timer, the background flash timer, the row-change
// positions.
int32_t IsBtlWait(Battle &bt);                          // @ 0x384850
int32_t IsChrAction(const Battle &bt);                  // @ 0x38ae78
int32_t CheckPlayerAutoCommand(Battle &bt, uint8_t *act);  // @ 0x38b0e8
void TopMessageExec(Battle &bt);                        // @ 0x3868cc
void BtlBgExec(Battle &bt);                             // @ 0x386c1c
void SetPlayerBasePos(Battle &bt, uint8_t *act);        // @ 0x39b694
int32_t MoveBasePos(Battle &bt, uint8_t *act, int32_t frames, bool keep_flip);  // @ 0x391da8
void ChrActionMoveBasePos(Battle &bt, uint8_t *act);    // @ 0x3a7888 (action kind 16)

// Milestone 47: the frame driver itself and its callees.
// BattleClass::ShakeExec(int *) @ 0x386b60..0x386c18: a screen / sprite shake
// (+0 flags, +4 / +8 the offsets, +0xc / +0x10 the Rand ranges, +0x14 the
// frame count, +0x18 the period).
void ShakeExec(Battle &bt, uint8_t *s);
// GameClass::GetSin(int) @ 0x3ead5c (the 65-entry quarter table at 0x319c3c,
// 256 steps a turn, 256 = 1.0).
int32_t GetSin(int32_t v);
// BattleClass::IsEscapeOK() @ 0x38acb0..0x38ae24: some living party member can
// still act (not +0xb4 & 0x1ec0 / +0xb8 bit 1) and is not held (+0xb8 &
// 0x20400); never with +0x7de8 bit 4 (no escape).
int32_t IsEscapeOK(const Battle &bt);
// BattleClass::CheckEscape() @ 0x385814..0x385c1c: the escape command item
// ([[+0x6e40] +0xb0][3] +0x12): the first press starts the attempt (+0x7dec
// bit 0, +0x7e84 = 0), held it counts +0x7e84 up to +0x7e88 and switches the
// battle to state 5; released it ends the attempt (returns 1). With no one
// able to run, the system message 0xff tops the screen (+0x7dec bit 1).
int32_t CheckEscape(Battle &bt);
// BattleClass::StatusDispExec() @ 0x386958..0x386af0: every actor's sprite
// object (+0x648) status tint (+0x174), the stop / sleep wobble (+0xc8, and
// BTLACT +0x644 from GameClass::GetSin).
void StatusDispExec(Battle &bt);
// BattleClass::StartBattleMenu(BTLACT &) @ 0x38670c..0x386874: the command
// menu opens on the actor (+0x6e0d, +0x6e20, the +0x6fcc / +0x79cc lists, the
// +0x474.. command fields cleared, the wait / guard bits off).
void StartBattleMenu(Battle &bt, uint8_t *act);
// BattleClass::BattleMain() @ 0x384164..0x384850: one battle frame. The menu
// widgets and the run button, CheckEscape, IsBtlWait gating BattleScadule,
// the wait poses, the +0x7d78 tap counter, the menu queue's head opening the
// command menu (BattleMenuExec while open), the top message, StatusDispExec,
// the effect / sprite managers, ShakeExec on +0x100 and the sprites' shake
// offsets, BtlBgExec, the two flash timers at +0x7c / +0xa8, the frame count.
void BattleMain(Battle &bt);

// Milestone 48: the sprite walk, the scheduler's end states (BattleScadule's
// +0x6dfc states 4..7; +0x6e00 the step) and the command menu's frame.
// BattleClass::MovePos(BTLACT &, x, y, frames, anim) @ 0x391fbc..0x3920c0: the
// actor's sprite object ([+0x648]) walks from its +0x28 / +0x2c position to
// (x, y) over `frames` (-1: |dx| / 6; < 1 placed at once) with
// MtxObjCtrl::SetMove @ 0x376d1c, facing (+0x40) and walk pose 13
// (MtxAnmCtrl::SetAnimeID @ 0x369ef0). Returns 1 when it moved or was placed.
int32_t MovePos(Battle &bt, uint8_t *act, int32_t x, int32_t y, int32_t frames, int32_t anim);
// BattleClass::BattleScaduleLose() @ 0x391168..0x391274: the defeat message
// (system message 0xfd), the fade (30 frames), then +0x6dec = 4.
void BattleScaduleLose(Battle &bt);
// BattleClass::BattleScaduleEscape() @ 0x391278..0x391494: the party runs off to
// x = 680 (SetMove over |dx| / 12 frames, pose 13), SE 11, the fade (15 frames),
// then +0x6dec = 4.
void BattleScaduleEscape(Battle &bt);
// BattleClass::BattleScaduleEnd() @ 0x391498..0x391504: the fade (15 frames), then
// +0x6dec = 4.
void BattleScaduleEnd(Battle &bt);
// BattleClass::BattleScaduelTelepo() @ 0x391508..0x391724: SE2 0x2b and the
// flash, the fade, the black bars (+0x6e04 += 4 to 120), then +0x6dec = 4.
void BattleScaduelTelepo(Battle &bt);
// BattleClass::BattleMenuExec() @ 0x3861d8..0x386684: one frame of the open
// command menu (+0x6e20 the actor, +0x6e18 the page, +0x6e30 the delay, +0x7c4c
// the target choice): closes it when the actor can no longer act, passes the
// turn on with the cancel key, stores a chosen command's targets (+0x478 /
// +0x490 / +0x4a0 / +0x4c0) and runs the page (Hooks).
void BattleMenuExec(Battle &bt);

// Milestone 49: the command menu's logic layer.
// BattleClass::IsAbilityUse(BTLACT &, int cmd) @ 0x38be28..0x38bf0c: the command is not
// sealed by a +0xb4 status (record +0x18), not out of uses (+0x24 bit 11 / +0xba bit 3 /
// +0x1fc > 2) and, with a weapon mask (+0x1a), a hand holds such a weapon kind.
int32_t IsAbilityUse(Battle &bt, const uint8_t *act, int32_t cmd);
// BattleClass::CheckInvokeFusion(BTLACT &, int kind, int id) @ 0x3a2028..0x3a2244: the fusion spell a party actor's
// command (kind 1) or spell (kind 2) invokes with a partner the member can use now, each unlearned fusion rolling
// Rand(256) against its rate; -1 when none.
int32_t CheckInvokeFusion(Battle &bt, const uint8_t *act, int32_t kind, int32_t id);
// GameClass::LearnMagic(int member, int magic) @ 0x3e6fdc: the member's learned-spell bit (+0x5c..) for magic <= 0xff.
void LearnMagicIdx(ability::GameState &g, int32_t member, int32_t magic);
// BattleClass::GetMagicUseLostValue(BTLACT &, MGC_DATA &) @ 0x39d214..0x39d394: a spell's
// MP cost (+0x19) with the member's +0x190 / +0x154 / +0x194 percentages.
int32_t GetMagicUseLostValue(Battle &bt, const uint8_t *act, const uint8_t *mg);
// GameClass::IsItemSelectForCommand(COMMANDABILITY_DATA &, ITEM_DATA &, bool) @ 0x3e2224.
bool IsItemSelectForCommand(const uint8_t *cmd, const uint8_t *item, bool flag);
// BattleClass::EndBattleMenu(bool) @ 0x38911c..0x3892bc: closes the command menu; with
// `flag` the chosen command is set (SetCommand) and, with the cursor memory on, kept in
// the member's MEMBER_STATUS +0x494..+0x4bd.
void EndBattleMenu(Battle &bt, bool flag);
// BattleClass::CheckBattleMenuCommand(BTLACT &) @ 0x3921f8..0x392330: the menu's command
// list (+0x6e80 count, +0x6e84 ids) and which are usable (+0x6f84[id]), copied into
// window 0's item list.
void CheckBattleMenuCommand(Battle &bt, uint8_t *act);
// BattleClass::StartSelectTarget(int kind) @ 0x395ad8..0x395c84: the target choice opens
// (+0x7c4c, +0x7c50 kind, +0x7c60, +0x7c68), on the remembered target when +0x6e2d.
void StartSelectTarget(Battle &bt, int32_t kind);
// BattleClass::StartSelectCommand(bool) @ 0x393dec..0x393e9c: the chosen command's next
// step (the sub-menu, the skill list, the target choice or the menu's end).
void StartSelectCommand(Battle &bt, bool flag);
// BattleClass::SetAutoModeCommand(BTLACT &) @ 0x38b70c..0x38bb80: with auto-battle on
// (+0x6e35) the member repeats its remembered command (MEMBER_STATUS +0x494..) when
// still possible, else attacks (or defends). Returns 1 when it chose.
int32_t SetAutoModeCommand(Battle &bt, uint8_t *act);

// Milestone 50: the victory states and the wait pose.
// BattleClass::BattleScaduleWin() @ 0x390560..0x391168 (jump table 0x3183da; +0x6e00 the
// step): 0 the walk home and the fanfare, 1 the victory pose and WinRewardStep, 2 /
// 3 / 5 / 104 AddExp + LevelUp per member, 4 / 100 / 101 AddAp, 102 the job-level
// line, 103 one line per reward, 200 / 201 / 300 the fade and the end (+0x6dec).
void BattleScaduleWin(Battle &bt);
// BattleClass::SetChrStatusDisp(BTLACT &) @ 0x39bd1c..0x39be38: the status icon
// (+0x834 shown, +0x838 the icon) from +0xb4 / +0xb8, +0x505 = 1.
void SetChrStatusDisp(Battle &bt, uint8_t *act);
// BattleClass::SetChrWaitAnim(BTLACT &) @ 0x389f40..0x38a274: the actor's idle pose
// (+0x638, or the status poses 1 / 3 / 9 / 10 / 13) and facing on the sprite object,
// the wait effect (+0x188) and the status icon.
void SetChrWaitAnim(Battle &bt, uint8_t *act);

// Milestone 51: the spell / item action (ChrActionExec kinds 2 and 11) and its targeting.
// BattleClass::IsMagicUse(BTLACT &, int magic) @ 0x38bf10..0x38bf7c: silence (+0xb4 bit 3, the spell's +0x20 bit 5 = not
// while silenced), toad (+0xb4 bit 5: only spells with +0x20 bit 6; kind >= 0x11 always) -- M202: the comment said bit 5 = silence.
int32_t IsMagicUse(Battle &bt, const uint8_t *act, int32_t magic);
// BattleClass::CalcMagicUseLostValue(BTLACT &, MGC_DATA &) @ 0x39d394..0x39d3ec: pays the
// MP cost (+0x18 kinds 1 / 2) from +0x38; 0 when it is short.
int32_t CalcMagicUseLostValue(Battle &bt, uint8_t *act, const uint8_t *mg);
// GameClass::AddItem(int id, int n) @ 0x3e3188..0x3e3264: the bag count (0..99) and its
// slot list; returns the part of n that did not fit (kind 0x19 items: all of it).
int32_t AddItem(ability::GameState &g, int32_t id, int32_t n);
// BattleClass::IsMagicHit(BTLACT &src, BTLACT &dst, bool) @ 0x3a01f0..0x3a03c0: the
// spell's hit test (status / reflect / KO forms, then Rand(9999) against the +0x1a
// accuracy with the field level revision or GetCharacterParam 3 / 4).
int32_t IsMagicHit(Battle &bt, const uint8_t *src, const uint8_t *dst, bool flag);
// BattleClass::CheckRefrec(BTLACT &src, BTLACT &dst) @ 0x3a00b4..0x3a01ec: Reflect bounces
// the spell to a random actor of the other side (+0x7f80 slot, +0xbc bit 2).
int32_t CheckRefrec(Battle &bt, const uint8_t *src, uint8_t *dst);
// BattleClass::SetMagicHit(BTLACT &) @ 0x3a1080..0x3a1154: +0xbc bit 0 (hit) / bit 1
// (miss) on every target in +0x7f10 (or its reflected one).
void SetMagicHit(Battle &bt, uint8_t *src);
// BattleClass::SetTargetMagicDamage(BTLACT &) @ 0x3a11b0..0x3a1310: SetMagicDamage on every
// hit target, then the +0x7ea0 list and the targets' last-attacker fields.
void SetTargetMagicDamage(Battle &bt, uint8_t *src);
// Milestone 63: the battle script's attack callees (BattleScriptExec op 110 subs 0..3).
// BattleClass::CalcNormalMagicAttackDmg(BTLACT &src, BTLACT &dst, bool, int power) @
// 0x39f9d0..0x39fc94: the script's magic damage (negative = damage, positive = recovery).
int32_t CalcNormalMagicAttackDmg(Battle &bt, const uint8_t *src, const uint8_t *dst, bool flag, int32_t power);
// BattleClass::SetNormalMagicAttack(BTLACT &, BTLACT &, bool, bool neg, int) @ 0x39fd44..0x39ff5c:
// the miss mark or the pending HP change (and its drain form).
void SetNormalMagicAttack(Battle &bt, uint8_t *src, uint8_t *dst, bool flag, bool neg, int32_t power);
// BattleClass::SetTargetNormalPhysicAttack(BTLACT &, bool) @ 0x39f85c..0x39f998 /
// SetTargetNormalMagicAttack(BTLACT &, bool, bool, int) @ 0x39ff5c..0x3a00b0: the +0x7ea0 hit
// list from +0x7f10, the last-attacker fields, then SetNormalPhysicAttack / SetNormalMagicAttack
// on each listed target.
void SetTargetNormalPhysicAttack(Battle &bt, uint8_t *src, bool flag);
void SetTargetNormalMagicAttack(Battle &bt, uint8_t *src, bool flag, bool neg, int32_t power);
// BattleClass::SetActionMagicAttack(BTLACT &) @ 0x3a1ad8..0x3a1c48: the same list, then
// IsMagicHit / SetMagicDamage on every +0x7f10 target.
void SetActionMagicAttack(Battle &bt, uint8_t *src);
// BattleClass::SetMagicTarget(BTLACT &, MGC_DATA &) @ 0x3a4078..0x3a4300: the spell's
// targets (SetAtkTargetBuf), or the reflect-all form onto a +0xb8 bit 28 actor.
void SetMagicTarget(Battle &bt, uint8_t *src, const uint8_t *mg);
// BattleClass::ChrActionMagic(BTLACT &) @ 0x3a62dc..0x3a6a30 (steps 0 / 1 / 2 / 100 /
// 101 / 400 / 500): the spell or item use, its name line, the MP cost and the item.
void ChrActionMagic(Battle &bt, uint8_t *act);
// BattleClass::ChrActionMagicUse(BTLACT &) @ 0x3a6a34..0x3a7014 (steps 0 / 1 / 2 / 100 /
// 200 / 201; jump table 0x31852c): the spell's effect stage.
void ChrActionMagicUse(Battle &bt, uint8_t *act);

// Milestone 52: the remaining ChrActionExec handlers (kinds 12, 13, 14, 21, 22, 24, 25,
// 27, 29, 32, 33).
// BattleClass::ChrActionPlayMagicEffect(BTLACT &) @ 0x3a7018..0x3a7354 (steps 0 / 1 / 100
// / 101): the spell's screen flash (+0x50.. / +0xe4.. / +0x100..) and its effect.
void ChrActionPlayMagicEffect(Battle &bt, uint8_t *act);
// BattleClass::ChrActionProtection(BTLACT &) @ 0x3a7358..0x3a7534: the cover step in
// front of +0x4e8 and back.
void ChrActionProtection(Battle &bt, uint8_t *act);
// BattleClass::ChrActionRibra(BTLACT &) @ 0x3a7538..0x3a7884: Libra's HP and weakness lines.
void ChrActionRibra(Battle &bt, uint8_t *act);
// BattleClass::EneActionTransform(BTLACT &) @ 0x3a7d4c..0x3a7f34: the flicker between the
// two forms (+0x830).
void EneActionTransform(Battle &bt, uint8_t *act);
// BattleClass::EneActionReturn(BTLACT &) @ 0x3a7f38..0x3a8068: a fallen enemy comes back.
void EneActionReturn(Battle &bt, uint8_t *act);
// BattleClass::EneActionDead(BTLACT &) @ 0x3a806c..0x3a83d4: the enemy's death dissolve.
void EneActionDead(Battle &bt, uint8_t *act);
// BattleClass::EneActionBossDead(BTLACT &) @ 0x3a83d8..0x3a8960 (jump table 0x318534): the
// boss's death (effect, shake, sink).
void EneActionBossDead(Battle &bt, uint8_t *act);
// BattleClass::EneActionZanntetuDead(BTLACT &) @ 0x3a8964..0x3a8c28: the Zantetsuken death.
void EneActionZanntetuDead(Battle &bt, uint8_t *act);
// BattleClass::EneActionSwap(BTLACT &) @ 0x3a8c2c..0x3a8ffc: the enemies of the other form
// (+0xbc bit 26) blink, then trade places with the living ones.
void EneActionSwap(Battle &bt, uint8_t *act);
// BattleClass::ActionMyExprosion(BTLACT &) @ 0x3a9000..0x3a91b0: the self-destruct.
void ActionMyExprosion(Battle &bt, uint8_t *act);
// BattleClass::ActionChainExprosion(BTLACT &) @ 0x3a91b4..0x3a95b4: the chain explosion
// (runs SetPlayAction / SetStartAction on a by-value BTLACT copy, like the original).
void ActionChainExprosion(Battle &bt, uint8_t *act);

// Milestone 53: the target window.
// BattleClass::SetSelectTarget(int id) @ 0x397a70..0x397af0: +0x7c5c = id; -6 / -4 / -2
// (all / all enemies / all allies) set +0x7c54 = 8 / 5 / 1 (11 with +0x7c58 == 11); an
// actor id 0..12 sets +0x7c60 = that BTLACT and +0x7c54 = 0 (party) or 4. Always true.
bool SetSelectTarget(Battle &bt, int32_t id);
// BattleClass::ChangeTargetOne_or_All() @ 0x397af4..0x397c44: the tap on the selected
// "all" entry swaps to the remembered single entry (+0xe8) and back.
void ChangeTargetOne_or_All(Battle &bt);
// BattleClass::SelectTargetExec() @ 0x393434..0x393dec: one frame of the target choice
// (cancel key, the window's widget result, touch rects on the actors' sprites, the drag
// between entries). True when a target was chosen (+0x7c54 / +0x7c5c / +0x7c60 set).
bool SelectTargetExec(Battle &bt);

// Milestone 54: the menu pages' data (the target / skill / item / equipment lists).
// MenuClass::IsPartEquip(int part, int member) @ 0x404b38..0x404bd8.
bool MenuIsPartEquip(const ability::GameState &g, int32_t part, int32_t member);
// MenuClass::IsEquip(int item, int part, int member, bool flag) @ 0x4111bc..0x411564.
bool MenuIsEquip(const ability::GameState &g, int32_t item, int32_t part, int32_t member, bool flag);
// BattleClass::InitTargetCursor(int kind) @ 0x396ee4..0x3973c4: the target window k + 3's
// list (CreateTargetIDList ids, names) and widgets. Always true.
bool InitTargetCursor(Battle &bt, int32_t kind);
// BattleClass::CheckBattleMenuSkill() @ 0x392954..0x392f5c: the page's enabled bytes
// (+0x79cc) and the window's items (kind +0x6e18: 2 spells, 3 items, 4 / 5 equipment).
void CheckBattleMenuSkill(Battle &bt);
// BattleClass::StartBattleMenuEquipChange(int hand, bool flag) @ 0x392f60..0x3933a0.
void StartBattleMenuEquipChange(Battle &bt, int32_t hand, bool flag);
// BattleClass::StartBattleMenuSkill(bool fresh, bool keep) @ 0x392344..0x392930.
void StartBattleMenuSkill(Battle &bt, bool fresh, bool keep);

// Milestone 55: the menu pages' per-frame logic.
// BattleClass::SetBtlPlayerCommand() @ 0x393e9c..0x3940e4: the command window's list and buttons.
void SetBtlPlayerCommand(Battle &bt);
// BattleClass::BattleMenuMain() @ 0x39410c..0x3949d4: the command page (picks, pass turn, touch).
void BattleMenuMain(Battle &bt);
// BattleClass::BattleMenuSkill() @ 0x3949d8..0x394f30: the spell / ability list page.
void BattleMenuSkill(Battle &bt);
// BattleClass::BattleMenuItem() @ 0x394f34..0x3954b8: the item list page.
void BattleMenuItem(Battle &bt);
// BattleClass::BattleMenuEquipChange() @ 0x3954bc..0x3959a4: the hand-equipment page.
void BattleMenuEquipChange(Battle &bt);
// BattleClass::IsMenuQueueSetting(BTLACT &) @ 0x395cb0..0x395e28: the actor's slot is queued.
bool IsMenuQueueSetting(const Battle &bt, const uint8_t *act);
// BattleClass::SelectItem(BTLACT &, int id, bool flag) @ 0x395efc..0x39603c (the BTLACT is unused).
bool SelectItem(Battle &bt, int32_t id, bool flag);
// MenuClass::Equip(int item, int part, int member) @ 0x404c94..0x404e90.
bool MenuEquip(ability::GameState &g, int32_t item, int32_t part, int32_t member);
// GameClass::QuickSort(int *ids, int l, int r) @ 0x3e2d48..0x3e2f30: ids[l..r] sorted by the s64 keys (GameClass+0x185c0),
// ascending; `nkeys` is the extent of both arrays (entries past it read key 0x7fffffff / id -1).
void QuickSort(int64_t *key, int32_t *ids, int32_t l, int32_t r, int nkeys);

// Milestone 56: the battle setup chain.
// BattleClass::InitBtl() @ 0x383e2c..0x384160: the image's reset, the speed tables, the party and
// enemy actors, the surprise roll, the opening script, the layout, the ATB start. Returns true.
bool InitBtl(Battle &bt);
// BattleClass::InitBtlPlayerParam() @ 0x399798..0x399a44 (the guest list at +0x8bb8).
void InitBtlPlayerParam(Battle &bt);
// BattleClass::InitBtlEnemyParam() @ 0x399a48..0x399ac4 (the formation at +0x6cec / +0x6cf0).
void InitBtlEnemyParam(Battle &bt);
// BattleClass::InitBtlStatus() @ 0x399ac8..0x399f1c: the surprise roll (+0x7de8) and +0x7e88.
void InitBtlStatus(Battle &bt);
// BattleClass::AppearBtlCharacter() @ 0x399f20..0x39a34c: the actors' home positions / entry walk.
void AppearBtlCharacter(Battle &bt);
// BattleClass::SetStartATB() @ 0x39a350..0x39a538: +0x7e8c and each actor's opening gauge.
void SetStartATB(Battle &bt);
// BattleClass::InitBaseTimer() @ 0x39b758..0x39b880: +0x7e8c = max(1, the party's average AGI).
void InitBaseTimer(Battle &bt);
// BattleClass::CheckEnemyPosition() @ 0x3919a4..0x391ae0: +0xa0 = 1 for an enemy overlapped.
void CheckEnemyPosition(Battle &bt);
// BattleClass::CalcBattleFieldParam() @ 0x391728..0x391914: the field effects (+0x11c / +0x160).
void CalcBattleFieldParam(Battle &bt);

// Milestone 57: the battle frame's outer state machine and the exit.
// BattleClass::BattleScene() @ 0x383b08..0x383e28 (jump table 0x3180e8 on +0x6de8; +0x6dec the next
// state): 0 InitBtl, 1 the fade-in (enemy sprite colour +0xd4 over 10 frames), 2 BattleMain and the
// pause key, 3 BattleResult (after IsBtlWait), 4 EndBattle, 5 paused (a tap resumes).
void BattleScene(Battle &bt);
// BattleClass::BattleSceneInit() @ 0x382470..0x382d24: the battle scene's reset (queues, lists,
// flags, the damage / script tables when the script buffer loads), the members' remembered
// commands / targets, the script check, and the menu objects (the [+0x6e38] widget with the command
// item list and its four buttons, the [+0x6e48] name button, the six windows [+0x6e50], the six
// target widgets [+0x6e70]).
void BattleSceneInit(Battle &bt);
// BattleClass::GetBtlEndType() @ 0x388f78..0x388fec: 0x200 no party member standing, 0x100 no enemy,
// else +0x7dec & 0x400.
int32_t GetBtlEndType(const Battle &bt);
// BattleClass::BattleResult() @ 0x384a8c..0x384b7c: +0x6df4 step 0 the drop items into the bag and
// the fade (+0x38 / +0x3c), 2 the fade counter, 100 -> state 4.
void BattleResult(Battle &bt);
// BattleClass::EndBattle() @ 0x384b80..0x384fd4: frees the +0x7d80 list, writes the party's HP / MP
// / condition back into MEMBER_STATUS (with the post-battle recovery passives +0x174 / +0x178 and
// the party's +0x17c / +0x180), releases the sprites' animations and the palettes, the field BGM,
// GameClass::ModeChange(+0x8bb0).
void EndBattle(Battle &bt);

// Milestone 58 (battle_draw.cpp): the battle scene's teardown and draw.
// BattleClass::BattleSceneEnd() @ 0x38310c..0x38330c: frees the +0x7d80 list, +0x7d78 = 0x100, the
// effect work and the script buffer, +0x8bb8 = 0, +0x6e35 = the auto button's +0x12, then the menu
// objects: the [+0x6e38] widget, the six [+0x6e70] target widgets, the six [+0x6e50] windows.
void BattleSceneEnd(Battle &bt);
// BattleClass::BattleSceneDraw(MtxGraphics3D *) @ 0x384fd8..0x385240 (jump table 0x3180ee): by
// +0x6de8, 0 white, 1 the fade-in over BattleDraw, 2 BattleDraw, 3 + BattleResultDraw, 5 the pause.
void BattleSceneDraw(const Battle &bt, Gfx &g);
// BattleClass::BattleDraw(MtxGraphics3D *) @ 0x385244..0x3855c8: the background, the two sprite
// passes (effects of layer <= 6, then >= 7), the status popups, the tint, the screen effects, the
// messages, the acting member's cursor, the parameter windows, the menu and the win window.
void BattleDraw(const Battle &bt, Gfx &g);
// BattleClass::BattleResultDraw(MtxGraphics3D *) @ 0x3855cc..0x385810: the title, the drop items
// (two columns) and the fade.
void BattleResultDraw(const Battle &bt, Gfx &g);
// BattleClass::BottomMsgDraw(MtxGraphics3D *) @ 0x3874cc..0x387704: the bottom window, up to four lines
// of the +0x7d80 list from +0x7d8c, then the page arrow (icon 0x95) once the +0x7da4 wait is over.
void BottomMsgDraw(const Battle &bt, Gfx &g);
// BattleClass::BattleMenuDraw(MtxGraphics3D *) @ 0x388740..0x3888a4 (jump table 0x318102): the
// target choice, else the page's windows and widget.
void BattleMenuDraw(const Battle &bt, Gfx &g);
// BattleClass::DrawMenuActCursor(MtxGraphics3D *) @ 0x387704..0x387788.
void DrawMenuActCursor(const Battle &bt, Gfx &g);
// BattleClass::DrawBattleMenuMain / Skill / Item / EquipChange(MtxGraphics3D *) @ 0x396754 /
// 0x39675c / 0x3967c4 / 0x39684c.
void DrawBattleMenuMain(const Battle &bt, Gfx &g);
void DrawBattleMenuSkill(const Battle &bt, Gfx &g);
void DrawBattleMenuItem(const Battle &bt, Gfx &g);
void DrawBattleMenuEquipChange(const Battle &bt, Gfx &g);
// Milestone 96 (playtest B1). BattleClass::SelectTargetDraw(MtxGraphics3D *) @ 0x396300..0x396754: the target
// widget (k + 3 of the acting member's +0x478), then the cursors on the selected window entry's targets: all 13
// (-6), the party (-2; with +0x7c58 == 11 the acting member skipped), the enemies (-4) each blinking by
// ((slot + +0x7dbc) % 3) * 255 / 2, or the one target (+0x7c60 = its BTLACT) at full alpha.
void SelectTargetDraw(const Battle &bt, Gfx &g);
// BattleClass::DrawTargetCursor(int slot, int alpha) @ 0x397850..0x397a04: the hand cursor left of the actor's
// sprite object (+0xb8 - max(48, +0xb0) / 2, at least 6, bobbing ((slot + +0x7dbc) / 4) % 4 pixels; an enemy + 8;
// +0xbc - 12), mirrored on a back attack (+0x7de8 bit 2: x = 488 - x); none for a hidden / KO'd target.
void DrawTargetCursor(const Battle &bt, Gfx &g, int32_t slot, int32_t alpha);
// The parity canary (tools/parity/btldraw_cases with EMU_TARGET_CANARY=1): DrawTargetCursor drops its bob.
extern bool g_target_canary;

// Field offsets the port's battle reads back.
constexpr size_t kDropExp = 0x7e04, kDropGil = 0x7e08, kDropAp = 0x7e0c;
constexpr size_t kDropItemCount = 0x7e2c, kDropItems = 0x7e30, kDropItemNums = 0x7e58;
constexpr size_t kWinState = 0x6e00;

// GameClass::_color_tbl @ 0x319a50 (27 RGBA words; 0 past the table).
uint32_t ColorTable(uint32_t i);

}  // namespace ffd::game::btl
