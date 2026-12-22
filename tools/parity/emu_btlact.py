#!/usr/bin/env python3
"""emu_btlact.py -- party BTLACT parity (game/battle_core.cpp).

Boots the original game data under unicorn (emu_core.Emu.boot runs the real
GameClass::LoadBootData), then runs random cases through the original
functions and the port (tools/parity/btlact_cases) and compares the return
value, the GameClass::Rand calls consumed, the whole 0x840-byte BTLACT (but
+0x648, the object-manager slot), the whole 24-member roster and the
CreateMemberSelectAbilityList list (GameClass+0x21528):
  1 BattleClass::SetMemberStatus      @ 0x396040 (CalcParamLimitAdjust x 5)
  2 BattleClass::SetBtlEquipParam     @ 0x3961ac (GetItemData / GetEnemyData)
  3 BattleClass::CalcMyTimer          @ 0x38a830
  4 BattleClass::AddDamageHP          @ 0x39e7f8
  5 BattleClass::SetBtlPlayerParam    @ 0x39ab30: SetJobStatus, SetMemberStatus,
                                        SetBtlPlayerAbility, CalcMyTimer,
                                        SetBtlEquipParam all real;
                                        SetBtlPlayerModel / SetStatusPal stubbed
                                        (presentation), GetObjManager a fake
                                        free list
  6 GameClass::CalcParamLimitAdjust   @ 0x3e6718
  7 BattleClass::SetNormalPhysicAttack @ 0x39f1fc (CalcPhysicAttackDmg,
                                        CalcElementPoint, CalcRevisionDmg,
                                        IsAtkRangeBack, AddDamageHP all real)
  8 BattleClass::CalcPhysicAttackDmg  @ 0x39eb9c
  9 BTLACT::Init                      @ 0x3ad380
 11 BattleClass::SetStartAction      @ 0x39ccbc (CheckEquipFlag,
                                        SetChrStatusNoDisp real)
 12 BattleClass::DamageActionExec    @ 0x38f0f8 (PlayMissEfc / PlayDamageEfc /
                                        PlayStanEfc / EffectPlay hooked: they
                                        return fake effect objects of chosen
                                        +0x50 lengths, calls recorded)
 13 BattleClass::SetChrStatusNoDisp  @ 0x3892bc (+0x188 = 0: the effect
                                        manager is presentation)
 14 BattleClass::SetUseWeaponParam   @ 0x3a0a50 (GetItemData real)
 15 FieldClass::SetMemberHp          @ 0x3d02b8
 16 FieldClass::SetMemberMp          @ 0x3d59d4
 17 MoveScript opcode 0x13 (RECOVER)  @ 0x3d3088 (one member; run from the
                                        handler to SetMemberMp's return through
                                        a prepared MoveScript frame) and
                                        @ 0x3d51c0 (-1: run to 0x3d58a8)
 18 BattleClass::ReflectionDamageOne @ 0x3a2904 (SetStartAction /
                                        SetChrStatusNoDisp / GetMgcData real;
                                        SetMagicStatus recorded; the other
                                        callees hooked and recorded)
 19 BattleClass::ReflectionDamage    @ 0x38f654 (13 actors in the image;
                                        CalcBattleFieldParam / CalcActivateParam
                                        hooked and recorded)
 20 BattleClass::CalcMagicDmg        @ 0x3a03c4 (every callee real)
 21 BattleClass::CalcMagicHpDamage   @ 0x3a0ba4
 22 BattleClass::CalcMagicMpDamage   @ 0x3a0e5c
 23 BattleClass::SetMagicDamage      @ 0x3a1314 (CalcBattleFieldParam recorded,
                                        SetAnimeID stubbed: presentation)
 24 BattleClass::ClearCommand        @ 0x39c30c (AddMenuQueue / AddCommandQueue
                                        real; queues of image actors)
 25 BattleClass::SetMagicStatus      @ 0x3a32c4
 26 BattleClass::ClsStatus           @ 0x3a2e54
 27 BattleClass::InitATBWait         @ 0x39b884
 28 BattleClass::ClsChrGuard         @ 0x39c0d4
 (Milestone 38: SetMagicStatus / ClsStatus / InitATBWait / ClsChrGuard run for
 real inside ops 10 / 18 / 19 too.)
 29 BattleClass::AddStatus           @ 0x3a2fd4 (on an image actor;
                                        CheckPlayerAutoCommand recorded)
 30 BattleClass::AddSlowlyStone      @ 0x38a760
 31 BattleClass::ClsDeadChrStatus    @ 0x39bf98
 (Milestone 39: AddStatus runs for real inside ops 18 / 19.)
 32 BattleClass::ResetAction         @ 0x39c798
 33 BattleClass::DeadBtlCharacter    @ 0x389d34 (AddEnemyDropData / ClsDeadChrStatus /
                                        ClearCommand / InitATBWait / SetStartAction
                                        real; the battle-script word from the
                                        case list; the sprite object's +0x8e from
                                        a5 bit 0; runs for real in ops 18 / 19 / 30)
 34 BattleClass::ReturnBtlCharacter  @ 0x39c23c (also for real inside ops 18 / 19)
 35 BattleClass::CheckMagicStatusInterval @ 0x38a308
 36 BattleClass::CheckChrStatusInterval   @ 0x389370 (13 image actors; the palette
                                        flash and SetChrWaitAnim presentation)
 37 BattleClass::CheckEnemyAutoAction @ 0x38c324
 38 BattleClass::CheckBattleEnd       @ 0x388ff0 (EndBattleMenu recorded)
 39 BattleClass::BattleScaduleMain    @ 0x38fd44 (the battle-script entry points,
                                        CheckPlayerAutoCommand, EndBattleMenu,
                                        CheckEnemyPosition recorded with results
                                        from the case list; every other callee
                                        real; GameClass+0x1a14c wait mode = a3)
 40 BattleClass::SetCommand          @ 0x38b220 (on an image actor; CalcMyTimer /
                                        GetCommandAbilityData / GetMgcData /
                                        ClsWaitEffect / AddCommandQueue real,
                                        SetChrWaitAnim recorded, _sprintf stubbed)
 41 BattleClass::ChrActionExec       @ 0x38f810 (the 18 action handlers,
                                        SetPlayerBasePos / MoveBasePos recorded;
                                        ResetAction / InitATBWait /
                                        AddEnemyDropData / SetStartAction real;
                                        GetSystemMessage gives "M<id>")
 42 BattleClass::BattleScadule       @ 0x385c1c (DamageActionExec /
                                        ReflectionDamage / ChrActionExec /
                                        BattleScaduleMain / CheckBattleEnd /
                                        StartTopMessage real; the Win / Lose /
                                        Escape / End / Telepo states recorded)
 43 BattleClass::SetPlayAction      @ 0x39bb04 (SetStartAction real)
 44 BattleClass::EneActionStart     @ 0x3a7c40
 45 BattleClass::ChrActionEnd       @ 0x3a7974 (MovePos recorded, its result from
                                        the case list; ResetAction / InitATBWait real)
 46 BattleClass::ChrActionStart     @ 0x3a4d70 (CheckInvokeFusion / MovePos /
                                        StartBattleScript recorded with results from
                                        the case list; LearnMagic /
                                        SetMemberEquipStatus skipped at their call
                                        sites; CheckEnemyPosition /
                                        EffectPlay recorded; the command records'
                                        +0 names point at "C<id>"; CheckEquipFlag /
                                        SetBtlPlayerAbility / SetPlayAction real)
 (Milestone 44: ops 41 / 42 run ChrActionStart / ChrActionEnd / EneActionStart
 for real.)
 47 BattleClass::ChrActionAttack    @ 0x3a59fc (PlayAttackMotion / PlayAttackEffect /
                                        PlayActionEffect recorded; SetAtkTargetBuf /
                                        CheckProtect / CheckClitical / SetUseWeaponParam /
                                        SetNormalPhysicAttack / SetStartAction / ResetAction
                                        real; BattleClass+8 points at a "T<i>" table)
 48 BattleClass::SetAtkTargetBuf    @ 0x39d838 (SetTarget / SetRandomTarget /
                                        CreateTargetIDList / GameClass::QuickSort real; the
                                        sprite objects' +0x64 / +0x68 size from a2)
 49 BattleClass::CheckProtect       @ 0x3a1c4c
 50 BattleClass::CheckClitical      @ 0x39e460 (MenuClass::IsBothHand real)
 51 BattleClass::SetTarget          @ 0x39d3f0
 52 BattleClass::SetRandomTarget    @ 0x39d62c
 53 BattleClass::CreateTargetIDList @ 0x38bfd0 (the id array is the act2 buffer)
 (Milestone 45: ops 41 / 42 run ChrActionAttack for real.)
 54 BattleClass::IsBtlWait          @ 0x384850 (GetTouchInfo a fake struct from a4,
                                        KeyRepeat / IsObjMoving / MtxEfcManager::IsPlaying
                                        from the case list, ReserveSE recorded)
 55 BattleClass::IsChrAction        @ 0x38ae78
 56 BattleClass::CheckPlayerAutoCommand @ 0x38b0e8 (StartBattleScript / EndBattleMenu
                                        recorded; SetCommand / GetCommandAbilityData real)
 57 BattleClass::TopMessageExec     @ 0x3868cc
 58 BattleClass::BtlBgExec          @ 0x386c1c (ShakeExec recorded: presentation)
 59 BattleClass::SetPlayerBasePos   @ 0x39b694 (GameClass+8 = a2)
 60 BattleClass::MoveBasePos        @ 0x391da8 (MovePos recorded, its result from the list)
 61 BattleClass::ChrActionMoveBasePos @ 0x3a7888 (action kind 16; ResetAction real,
                                        MovePos / SetChrWaitAnim recorded; op 41 runs it too)
 62 BattleClass::BattleMain        @ 0x384164 (CheckEscape / IsBtlWait / BattleScadule /
                                        StatusDispExec / StartBattleMenu / ShakeExec /
                                        BtlBgExec / TopMessageExec real; the menu widgets
                                        live in act2, the sprite objects in act; the
                                        managers / MenuWidget::Update / BattleMenuExec /
                                        the windows' open recorded; CalcMoveLength /
                                        CalcTouchMove / IsNotCheckPlaying /
                                        MtxEfcManager::Exec from the case list)
 63 BattleClass::ShakeExec         @ 0x386b60 (on +0x100; op 58 runs it on +0xe4)
 64 BattleClass::StatusDispExec    @ 0x386958 (GameClass::GetSin / MATH_MIN real)
 65 BattleClass::CheckEscape       @ 0x385814 (IsChrAction / IsEscapeOK real)
 66 BattleClass::IsEscapeOK        @ 0x38acb0
 67 BattleClass::StartBattleMenu   @ 0x38670c (ClsWaitEffect real, the six windows'
                                        virtual open recorded)
 (Milestone 46: CheckPlayerAutoCommand / SetPlayerBasePos / MoveBasePos run for real
 inside ops 18 / 19 / 29 / 39 / 41 / 42; the free-standing `act` buffer's address is
 passed to the port, so self pointers to it match.)
 74 BattleClass::EndBattleMenu      @ 0x38911c (SetCommand real; JobsMenuListControl::Release
                                        recorded; the cursor memory a5)
 75 BattleClass::CheckBattleMenuCommand @ 0x3921f8 (IsAbilityUse / GetItemData real; window 0's
                                        item list in the windows region)
 76 BattleClass::StartSelectCommand @ 0x393dec (StartBattleMenu / StartSelectTarget /
                                        EndBattleMenu real; StartBattleMenuSkill recorded)
 77 BattleClass::SetAutoModeCommand @ 0x38b70c (SetBtlPlayerAbility / IsAbilityUse /
                                        GameClass::IsUseMagic / GetMagicUseLostValue /
                                        IsItemSelectForCommand / CreateTargetIDList / SetCommand real;
                                        the bag counts [GameClass+0x25338] from the case)
 78 BattleClass::StartSelectTarget  @ 0x395ad8 (InitTargetCursor / SetFirstSelectID recorded)
 79 BattleClass::IsAbilityUse       @ 0x38be28
 80 BattleClass::GetMagicUseLostValue @ 0x39d214
 (Milestone 49: ops 62 / 72 run EndBattleMenu / CheckBattleMenuCommand / StartSelectCommand /
 SetAutoModeCommand / StartSelectTarget for real; every op calling EndBattleMenu too. The
 menu windows ([+0x6e50], 6 x 0x120, their vtable and item lists) are one compared region.)
 81..83 BattleScaduleWin / SetChrWaitAnim / SetChrStatusDisp (Milestone 50)
 84..93 the spell / item action (Milestone 51; see btlact_m51.py): IsMagicUse, CalcMagicUseLostValue,
        GameClass::AddItem, IsMagicHit, CheckRefrec, SetMagicHit, SetTargetMagicDamage,
        SetMagicTarget, ChrActionMagic, ChrActionMagicUse (ChrActionExec runs kinds 2 / 11 for real)
 EMU_OPS=a,b,.. runs only those ops; EMU_DBG=<case> prints that case's caster / target list.
 10 BattleClass::SetBtlEnemyParam     @ 0x39b1ac (SetBtlEquipParam real;
                                        SetMagicStatus recorded; the
                                        MtxAnmCtrl calls / SetBtlEnemyModel
                                        stubbed: presentation)
Ops 7 / 8 compare both BTLACTs (attacker, target), every op the bounds passed
to GameClass::Rand in order and the BattleClass image.

usage: emu_btlact.py <libjniproxy.so> <main.obb> <btlact_cases> [cases] [seed]
Exit 1 on any mismatch.
"""
import os
import mmap
import random
import struct
import zlib
import subprocess
import sys
import tempfile

import btlact_m51 as m51
import btlact_m52 as m52
import btlact_m53 as m53
import btlact_m54 as m54
import btlact_m55 as m55
import btlact_m63 as m63
import emu_core
from unicorn.arm64_const import UC_ARM64_REG_X8 as X8
from unicorn import UC_HOOK_MEM_WRITE
from unicorn.arm64_const import UC_ARM64_REG_S0, UC_ARM64_REG_X19, UC_ARM64_REG_X20
import obb as obbmod

G = emu_core.GAME
B = G + 0x44D90
MEMBER = 0x4C4
ROSTER = G + 0x1A180
ACT = 0x840
BSIZE = 0x8BD0
SEL = G + 0x21528
NAMES = {1: "SetMemberStatus", 2: "SetBtlEquipParam", 3: "CalcMyTimer", 4: "AddDamageHP",
         5: "SetBtlPlayerParam", 6: "CalcParamLimitAdjust", 7: "SetNormalPhysicAttack",
         8: "CalcPhysicAttackDmg", 9: "BTLACT::Init", 10: "SetBtlEnemyParam", 11: "SetStartAction",
         12: "DamageActionExec", 13: "SetChrStatusNoDisp", 14: "SetUseWeaponParam", 15: "SetMemberHp",
         16: "SetMemberMp", 17: "op 0x13 RECOVER", 18: "ReflectionDamageOne",
         19: "ReflectionDamage", 20: "CalcMagicDmg", 21: "CalcMagicHpDamage", 22: "CalcMagicMpDamage",
         23: "SetMagicDamage", 24: "ClearCommand", 25: "SetMagicStatus", 26: "ClsStatus", 27: "InitATBWait",
         28: "ClsChrGuard", 29: "AddStatus", 30: "AddSlowlyStone", 31: "ClsDeadChrStatus",
         32: "ResetAction", 33: "DeadBtlCharacter", 34: "ReturnBtlCharacter",
         35: "CheckMagicStatusInterval", 36: "CheckChrStatusInterval", 37: "CheckEnemyAutoAction",
         38: "CheckBattleEnd", 39: "BattleScaduleMain", 40: "SetCommand",
         41: "ChrActionExec", 42: "BattleScadule", 43: "SetPlayAction", 44: "EneActionStart",
         45: "ChrActionEnd", 46: "ChrActionStart", 47: "ChrActionAttack", 48: "SetAtkTargetBuf",
         49: "CheckProtect", 50: "CheckClitical", 51: "SetTarget", 52: "SetRandomTarget",
         53: "CreateTargetIDList", 54: "IsBtlWait", 55: "IsChrAction", 56: "CheckPlayerAutoCommand",
         57: "TopMessageExec", 58: "BtlBgExec", 59: "SetPlayerBasePos", 60: "MoveBasePos",
         61: "ChrActionMoveBasePos", 62: "BattleMain", 63: "ShakeExec", 64: "StatusDispExec",
         65: "CheckEscape", 66: "IsEscapeOK", 67: "StartBattleMenu", 68: "BattleScaduleLose",
         69: "BattleScaduleEscape", 70: "BattleScaduleEnd", 71: "BattleScaduelTelepo", 72: "BattleMenuExec",
         73: "MovePos", 74: "EndBattleMenu", 75: "CheckBattleMenuCommand", 76: "StartSelectCommand",
         77: "SetAutoModeCommand", 78: "StartSelectTarget", 79: "IsAbilityUse", 80: "GetMagicUseLostValue",
         81: "BattleScaduleWin", 82: "SetChrWaitAnim", 83: "SetChrStatusDisp"}
SYM = {
    1: "_ZN11BattleClass15SetMemberStatusER6BTLACTi",
    2: "_ZN11BattleClass16SetBtlEquipParamER6BTLACT",
    3: "_ZN11BattleClass11CalcMyTimerER6BTLACT",
    4: "_ZN11BattleClass11AddDamageHPEP6BTLACTi",
    5: "_ZN11BattleClass17SetBtlPlayerParamER6BTLACTi",
    6: "_ZN9GameClass20CalcParamLimitAdjustEi",
    7: "_ZN11BattleClass21SetNormalPhysicAttackER6BTLACTS1_b",
    8: "_ZN11BattleClass19CalcPhysicAttackDmgER6BTLACTS1_i",
    9: "_ZN6BTLACT4InitEv",
    10: "_ZN11BattleClass16SetBtlEnemyParamER6BTLACTiiii",
    "magic": "_ZN11BattleClass14SetMagicStatusER6BTLACTii",
    11: "_ZN11BattleClass14SetStartActionER6BTLACTib",
    12: "_ZN11BattleClass16DamageActionExecEv",
    13: "_ZN11BattleClass18SetChrStatusNoDispER6BTLACT",
    14: "_ZN11BattleClass17SetUseWeaponParamER6BTLACTi",
    15: "_ZN10FieldClass11SetMemberHpEP13MEMBER_STATUSib",
    16: "_ZN10FieldClass11SetMemberMpEP13MEMBER_STATUSib",
    18: "_ZN11BattleClass19ReflectionDamageOneER6BTLACT",
    19: "_ZN11BattleClass16ReflectionDamageEv",
    20: "_ZN11BattleClass12CalcMagicDmgER6BTLACTS1_",
    21: "_ZN11BattleClass17CalcMagicHpDamageER8MGC_DATAR6BTLACTS3_",
    22: "_ZN11BattleClass17CalcMagicMpDamageER8MGC_DATAR6BTLACTS3_",
    23: "_ZN11BattleClass14SetMagicDamageER6BTLACTS1_",
    24: "_ZN11BattleClass12ClearCommandER6BTLACT",
    25: "_ZN11BattleClass14SetMagicStatusER6BTLACTii",
    26: "_ZN11BattleClass9ClsStatusER6BTLACT",
    27: "_ZN11BattleClass11InitATBWaitER6BTLACT",
    28: "_ZN11BattleClass11ClsChrGuardER6BTLACT",
    29: "_ZN11BattleClass9AddStatusER6BTLACT",
    30: "_ZN11BattleClass14AddSlowlyStoneER6BTLACTi",
    31: "_ZN11BattleClass16ClsDeadChrStatusER6BTLACT",
    32: "_ZN11BattleClass11ResetActionER6BTLACT",
    33: "_ZN11BattleClass16DeadBtlCharacterER6BTLACTb",
    34: "_ZN11BattleClass18ReturnBtlCharacterER6BTLACT",
    35: "_ZN11BattleClass24CheckMagicStatusIntervalER6BTLACTi",
    36: "_ZN11BattleClass22CheckChrStatusIntervalEv",
    37: "_ZN11BattleClass20CheckEnemyAutoActionER6BTLACT",
    38: "_ZN11BattleClass14CheckBattleEndEv",
    39: "_ZN11BattleClass17BattleScaduleMainEv",
    40: "_ZN11BattleClass10SetCommandER6BTLACTi",
    41: "_ZN11BattleClass13ChrActionExecEv",
    42: "_ZN11BattleClass13BattleScaduleEv",
    43: "_ZN11BattleClass13SetPlayActionER6BTLACTi",
    44: "_ZN11BattleClass14EneActionStartER6BTLACT",
    45: "_ZN11BattleClass12ChrActionEndER6BTLACT",
    46: "_ZN11BattleClass14ChrActionStartER6BTLACT",
    47: "_ZN11BattleClass15ChrActionAttackER6BTLACT",
    48: "_ZN11BattleClass15SetAtkTargetBufEiP6BTLACTS1_i",
    49: "_ZN11BattleClass12CheckProtectER6BTLACTS1_",
    50: "_ZN11BattleClass13CheckCliticalER6BTLACT",
    51: "_ZN11BattleClass9SetTargetER6BTLACTi",
    52: "_ZN11BattleClass15SetRandomTargetEii",
    53: "_ZN11BattleClass18CreateTargetIDListEPiiiP6BTLACT",
    54: "_ZN11BattleClass9IsBtlWaitEv",
    55: "_ZN11BattleClass11IsChrActionEv",
    56: "_ZN11BattleClass22CheckPlayerAutoCommandER6BTLACT",
    57: "_ZN11BattleClass14TopMessageExecEv",
    58: "_ZN11BattleClass9BtlBgExecEv",
    59: "_ZN11BattleClass16SetPlayerBasePosER6BTLACT",
    60: "_ZN11BattleClass11MoveBasePosER6BTLACTib",
    61: "_ZN11BattleClass20ChrActionMoveBasePosER6BTLACT",
    62: "_ZN11BattleClass10BattleMainEv",
    63: "_ZN11BattleClass9ShakeExecEPi",
    64: "_ZN11BattleClass14StatusDispExecEv",
    65: "_ZN11BattleClass11CheckEscapeEv",
    66: "_ZN11BattleClass10IsEscapeOKEv",
    67: "_ZN11BattleClass15StartBattleMenuER6BTLACT",
    68: "_ZN11BattleClass17BattleScaduleLoseEv",
    69: "_ZN11BattleClass19BattleScaduleEscapeEv",
    70: "_ZN11BattleClass16BattleScaduleEndEv",
    71: "_ZN11BattleClass19BattleScaduelTelepoEv",
    72: "_ZN11BattleClass14BattleMenuExecEv",
    73: "_ZN11BattleClass7MovePosER6BTLACTiiii",
    74: "_ZN11BattleClass13EndBattleMenuEb",
    75: "_ZN11BattleClass22CheckBattleMenuCommandER6BTLACT",
    76: "_ZN11BattleClass18StartSelectCommandEb",
    77: "_ZN11BattleClass18SetAutoModeCommandER6BTLACT",
    78: "_ZN11BattleClass17StartSelectTargetEi",
    79: "_ZN11BattleClass12IsAbilityUseER6BTLACTi",
    80: "_ZN11BattleClass20GetMagicUseLostValueER6BTLACTR8MGC_DATA",
    81: "_ZN11BattleClass16BattleScaduleWinEv",
    82: "_ZN11BattleClass14SetChrWaitAnimER6BTLACT",
    83: "_ZN11BattleClass16SetChrStatusDispER6BTLACT",
    "efc_miss": "_ZN11BattleClass11PlayMissEfcER6BTLACT",
    "efc_dmg": "_ZN11BattleClass13PlayDamageEfcER6BTLACTb",
    "efc_stan": "_ZN11BattleClass11PlayStanEfcER6BTLACT",
    "efc_play": "_ZN11BattleClass10EffectPlayEiiP10MtxObjCtrlS1_iii",
    "anm_init": "_ZN10MtxAnmCtrl10InitializeEv",
    "anm_copy": "_ZN10MtxAnmCtrl13CopyAnimeDataEPS_",
    "anm_id": "_ZN10MtxAnmCtrl10SetAnimeIDEi",
    "enemy_model": "_ZN11BattleClass16SetBtlEnemyModelER6BTLACTiib",
    "rand": "_ZN9GameClass4RandEi",
    "objmgr": "_Z13GetObjManagerv",
    "model": "_ZN11BattleClass17SetBtlPlayerModelER6BTLACT",
    "pal": "_ZN11BattleClass12SetStatusPalER6BTLACT",
}
NAMES.update(m51.NAMES51)
NAMES.update(m52.NAMES52)
NAMES.update(m53.NAMES53)
NAMES.update(m54.NAMES54)
NAMES.update(m55.NAMES55)
NAMES.update(m63.NAMES63)
SYM.update(m51.SYM51)
SYM.update(m52.SYM52)
SYM.update(m53.SYM53)
SYM.update(m54.SYM54)
SYM.update(m55.SYM55)
SYM.update(m63.SYM63)


def main():
    so, obb_path, cases_bin = sys.argv[1:4]
    n_cases = int(sys.argv[4]) if len(sys.argv) > 4 else 1500
    rng = random.Random(int(sys.argv[5]) if len(sys.argv) > 5 else 32)
    e = emu_core.Emu(so)
    if e.boot(obb_path) != 1:
        print("emu_btlact: LoadBootData failed")
        return 1
    boot = obbmod.Obb(obb_path).read("boot_data.dat")
    with tempfile.TemporaryDirectory() as td:
        boot_path = os.path.join(td, "boot_data.dat")
        open(boot_path, "wb").write(boot)
        return run(e, cases_bin, boot_path, td, n_cases, rng)


def run(e, cases_bin, boot_path, td, n_cases, rng):
    roster0 = [bytes(e.uc.mem_read(ROSTER + i * MEMBER, MEMBER)) for i in range(24)]
    n_passive = e.r32(G + 0x34408)
    n_mon = e.r32(G + 0x343B8)
    mon_tab = e.r64(G + 0x34398)
    parts_mon = [i for i in range(n_mon) if struct.unpack("<b", e.uc.mem_read(mon_tab + i * 0x50 + 0x49, 1))[0] >= 1]
    party_slots = e.r32(e.r64(0x45CA60))
    slots_ptr = e.r64(0x45CA60)
    slots_now = [party_slots]
    kinds = [e.r8(G + 0x25380 + i * 0x60 + 0x10) for i in range(0x280)]
    weapons = [i for i in range(1, 0x280) if 1 <= kinds[i] <= 15]
    n_magic = 511  # the boot magic table (emu_magic: 511 records)
    mtab = e.r64(G + 0x343C0)
    recs = [bytes(e.uc.mem_read(mtab + i * 0x58, 0x58)) for i in range(n_magic)]
    status_magic = [i for i in range(1, n_magic) if struct.unpack_from("<I", recs[i], 0x38)[0] or recs[i][0x3E] in (1, 2, 3)
                    or struct.unpack_from("<h", recs[i], 0x34)[0] in (1, 2, 3, 4)]
    print("emu_btlact: %d magic records with statuses / status forms / recover kinds" % len(status_magic))
    counter_items = [i for i in range(1, 0x280) if struct.unpack("<H", e.uc.mem_read(G + 0x25380 + i * 0x60 + 0x26, 2))[0] & 0x8000]
    others = [i for i in range(1, 0x280) if not 1 <= kinds[i] <= 15]
    print("emu_btlact: party slots %d, %d weapons, %d monsters, mode GameClass+8 = %d" %
          (party_slots, len(weapons), n_mon, e.r32(G + 8)))

    state = {"rolls": [], "used": 0, "bounds": [], "status": [], "efc": [], "efc_used": 0, "calls": []}

    def h_rand(emu):
        n = emu.arg(1) & 0xFFFFFFFF
        n = n - (1 << 32) if n & 0x80000000 else n
        k = state["used"]
        state["used"] += 1
        state["bounds"].append(n)
        r = state["rolls"][k] if k < len(state["rolls"]) else 0
        return r % n if n > 0 else 0

    def h_magic(emu):
        st, turns = emu.arg(2) & 0xFFFFFFFF, emu.arg(3) & 0xFFFFFFFF
        state["status"].append(st * 100 + turns)
        return 0

    efc_obj = e.alloc(0x100 * 64)
    # Milestone 50: SetChrWaitAnim's wait effect (+0x188) and the effect manager its
    # release unlinks from (GetEfcManager; MtxEfcCtrl::Finalize / Initialize stubbed:
    # presentation). Both zeroed per case.
    wait_efc, old_efc, efc_mgr = e.alloc(0x100), e.alloc(0x100), e.alloc(0x40)
    e.hook(e.syms["_Z13GetEfcManagerv"], lambda emu: efc_mgr)
    # (Milestone 115: 497, every effect given back to the manager: ClsWaitEffect, SetChrStatusNoDisp, SetChrWaitAnim.)
    e.hook(e.syms["_ZN10MtxEfcCtrl8FinalizeEv"], lambda emu: (state["calls"].append(497), 0)[1])

    def held(a):
        """The actor's wait effect +0x188: an effect for a third of the actors (by their bytes: no random stream moves)."""
        return old_efc if zlib.crc32(bytes(a[0x20:0x100])) % 3 == 0 else 0
    e.stub("_ZN10MtxEfcCtrl10InitializeEv", 0)
    rng_efc = random.Random(7)

    def efc(kind):
        def fn(emu):
            if kind == 4.99 and e.uc.reg_read(emu_core.UC_ARM64_REG_LR) == 0x38A1B4:
                # Milestone 50: SetChrWaitAnim's wait effect: the case's object, null
                # when +0x194 (arg 2) is odd (498; the port's PlayWaitEfc).
                state["calls"].append(498)
                return 0 if emu.arg(2) & 1 else wait_efc
            if kind == 4.99 and e.uc.reg_read(emu_core.UC_ARM64_REG_LR) == 0x3A8460:
                # Milestone 52: EneActionBossDead's effect (9960; the port's PlayBossDeadEfc)
                state["calls"].append(9960)
                return boss_efc if next_v() > 0 else 0
            if kind == 4.99:  # the hurt effect: sometimes an object (its +0x2c is presentation)
                state["calls"].append(499)
                if rng_efc.random() < 0.5:
                    obj = efc_obj + 0x100 * 63
                    e.uc.mem_write(obj, bytes(0x100))
                    return obj
                return 0
            actor = (emu.arg(1) - B - 0x1A8) // ACT
            if kind == 2 and not emu.arg(2) & 1:
                kind_v = 3
            else:
                kind_v = kind
            state["calls"].append(int(kind_v) * 100 + actor)
            k = state["efc_used"]
            state["efc_used"] += 1
            v = state["efc"][k] if k < len(state["efc"]) else -1
            if v < 0:
                return 0
            obj = efc_obj + 0x100 * (k % 64)
            e.uc.mem_write(obj, bytes(0x100))
            e.w32(obj + 0x50, v)
            return obj
        return fn

    mgr, node = e.alloc(0x200), e.alloc(0x200)
    e.hook(e.syms[SYM["efc_miss"]], efc(1))
    e.hook(e.syms[SYM["efc_dmg"]], efc(2))
    e.hook(e.syms[SYM["efc_stan"]], efc(4))
    e.hook(e.syms[SYM["efc_play"]], efc(4.99))
    # Milestone 115: DamageActionExec's delays, scvtf s0, w8 before str s0, [x0, #0x34] (the battle sweep found the port
    # playing the second number at once: nothing here compared them).
    for at in (0x38F3B8, 0x38F4DC):
        e.hook_opt(at, lambda emu: state["calls"].append(
            100000 - struct.unpack("<i", struct.pack("<Q", emu.uc.reg_read(X8))[:4])[0]))

    def rec(code, ret_from_list=False):
        def fn(emu):
            state["calls"].append(code)
            if ret_from_list:
                k = state["efc_used"]
                state["efc_used"] += 1
                v = state["efc"][k] if k < len(state["efc"]) else -1
                return 1 if v > 0 else 0
            return 0
        return fn
    # DeadBtlCharacter's battle-script read: BufferControl::Get -> a fake buffer
    # (+4 = 0), GetBuffToLong -> 0, GetBuffToWord -> the next value of the case list
    # (the port's DeathScriptWord hook takes the same value; code 515).
    fake_buf = e.alloc(0x40, bytes(0x40))
    e.hook(e.syms["_ZN13BufferControl3GetEv"], lambda emu: fake_buf)
    e.hook(e.syms["_Z13GetBuffToLongPci"], lambda emu: 0)

    def h_word(emu):
        state["calls"].append(515)
        k = state["efc_used"]
        state["efc_used"] += 1
        return (state["efc"][k] if k < len(state["efc"]) else -1) & 0xFFFFFFFF
    e.hook(e.syms["_Z13GetBuffToWordPci"], h_word)
    for code, name, rl in ((516, "_ZN11BattleClass17StartBattleScriptEiR6BTLACTii", True),
                           (517, "_ZN11BattleClass16BattleScriptExecEv", True),
                           (519, "_ZN11BattleClass18CheckEnemyPositionEv", False),
                           (509, "_ZN11BattleClass18SetPlayerTransformER6BTLACT", False),
                           (511, "_ZN11BattleClass23SetEnemyTransformStatusER6BTLACTb", False),
                           (512, "_ZN11BattleClass20CalcBattleFieldParamEv", False),
                           (513, "_ZN11BattleClass17CalcActivateParamEb", False)):
        e.hook(e.syms[name], rec(code, rl))
    e.hook(e.syms[SYM["rand"]], h_rand)
    e.hook(e.syms[SYM["objmgr"]], lambda emu: mgr)
    # Milestone 48: MtxAnmCtrl::SetAnimeID runs for real (the sprite objects are mapped).
    for k in ("model", "pal", "anm_init", "anm_copy", "enemy_model"):
        e.stub(SYM[k], 0)
    # SetCommand's debug line returns null (unused); Milestone 52: ChrActionRibra's "%d/%d"
    # HP line (the call at 0x3a77c8) is formatted into a buffer.
    fmt_buf = e.alloc(0x100)

    def h_sprintf(emu):
        if e.uc.reg_read(emu_core.UC_ARM64_REG_LR) != 0x3A77CC:
            return 0
        text = e.format_c(e.cstr(emu.arg(1)), [emu.arg(2), emu.arg(3)]).encode("latin-1")[:0xFF] + b"\0"
        e.uc.mem_write(fmt_buf, text)
        return fmt_buf
    e.hook(e.syms["_ZN9GameClass8_sprintfEPKcz"], h_sprintf)
    n_cmd = e.r32(G + 0x343E4)  # LoadCommandAbility count (50)
    ctab = e.r64(G + 0x343E8)
    cflags = [e.r8(ctab + i * 0x30 + 0x12) for i in range(n_cmd)]
    print("emu_btlact: %d command records, +0x12 flags %s" % (n_cmd, sorted(set(cflags))))
    cmd_by_flag = {f: [i for i in range(n_cmd) if cflags[i] & f] for f in (1, 2, 4)}
    names_p = e.alloc(16 * n_cmd)
    for i in range(n_cmd):  # the record's +0 name: "C<id>" (the port's CommandName hook)
        e.uc.mem_write(names_p + 16 * i, b"C%d\0" % i)
        e.w64(ctab + i * 0x30, names_p + 16 * i)
    c24 = [struct.unpack("<H", e.uc.mem_read(ctab + i * 0x30 + 0x24, 2))[0] for i in range(n_cmd)]
    print("emu_btlact: command +0x24 flags %s, +0x26 %s, +0x28 %s" % (
        sorted(set(c24)), sorted(set(e.r8(ctab + i * 0x30 + 0x26) for i in range(n_cmd))),
        sorted(set(struct.unpack("<h", e.uc.mem_read(ctab + i * 0x30 + 0x28, 2))[0] for i in range(n_cmd)))))
    cmd_cover = [i for i in range(n_cmd) if c24[i] & 0x40]
    cmd_x10 = [i for i in range(n_cmd) if c24[i] & 0x10]  # BattleMenuExec's StartSelectCommand form
    c1e = [struct.unpack("<H", e.uc.mem_read(ctab + i * 0x30 + 0x1E, 2))[0] for i in range(n_cmd)]
    c20 = [e.r8(ctab + i * 0x30 + 0x20) for i in range(n_cmd)]
    cmd_magic = [i for i in range(n_cmd) if c1e[i] & 1 and not c20[i] & 1]  # SetAutoModeCommand's spell list
    cmd_item = [i for i in range(n_cmd) if c1e[i] & 1 and c20[i] & 1]       # ... its item list
    cmd_plain = [i for i in range(n_cmd) if not c1e[i] & 1]
    cmd_menu = [i for i in range(n_cmd) if e.r8(ctab + i * 0x30 + 0x25) & 4]  # StartSelectCommand's sub-menu
    cmd_tgt = [i for i in range(n_cmd) if e.r8(ctab + i * 0x30 + 0x1C) and i not in cmd_menu and not c1e[i] & 1]
    print("emu_btlact: commands: %d spell lists, %d item lists, %d plain, %d sub-menus, %d targeted" %
          (len(cmd_magic), len(cmd_item), len(cmd_plain), len(cmd_menu), len(cmd_tgt)))
    # Fusion results by the magic's +0x44 kind bits (6, 3, 2, 1, 0x10 alone, none).
    fusion_pool = []
    for test in (lambda f: f & 0x40, lambda f: f & 8, lambda f: f & 4, lambda f: f & 2,
                 lambda f: (f & 0x11) == 0x10 and not f & 0x4E, lambda f: not f & 0x4E and (f & 0x11) != 0x10):
        grp = [i for i in range(1, n_magic) if test(recs[i][0x44])]
        fusion_pool += grp[:1] + grp[1::max(1, len(grp) // 4)][:4]
    print("emu_btlact: %d cover commands, fusion results %s" % (len(cmd_cover), fusion_pool))
    # (Milestone 52: every ChrActionExec handler runs for real; Hooks::ChrAction is gone.)

    def act_rec(base):
        def fn(emu):
            state["calls"].append(base + (emu.arg(1) - B - 0x1A8) // ACT)
            return 0
        return fn
    # Milestone 46: the frame driver's callees. GetTouchInfo -> a fake struct (+6 /
    # +0x10 from the case's a4), 840 KeyRepeat, 842 IsObjMoving, 843
    # MtxEfcManager::IsPlaying (results from the case list), 850 + se ReserveSE,
    # 844 ShakeExec (presentation).
    touch_p = e.alloc(0x40, bytes(0x40))
    e.hook(e.syms["_Z12GetTouchInfov"], lambda emu: touch_p)
    e.hook(e.syms["_ZN9GameClass9KeyRepeatEi"], rec(840, True))
    e.hook(e.syms["_ZN13MtxObjManager11IsObjMovingEv"], rec(842, True))
    e.hook(e.syms["_ZN13MtxEfcManager9IsPlayingEv"], rec(843, True))
    # Milestone 47: ShakeExec runs for real. BattleMain's presentation callees (codes as
    # in btlact_cases.cpp): 861 MenuWidget::Update, 862 MtxEfcCtrl::Exec, 864 / 865 /
    # 866 the managers, 867 PaletteExec, 868 BattleMenuExec, 860 SoundCtrlClass::Stop,
    # 4000 + se ReserveSE2, 870 + k the windows' open; 845 / 846 the drag lengths and
    # 847 IsNotCheckPlaying from the list; 848 MtxEfcManager::Exec fills the event
    # record; 869 the tap byte (+0x14) cleared, 880 + v GameClass+0x1c = v.
    for code, name in ((861, "_ZN10MenuWidget6UpdateEv"), (862, "_ZN10MtxEfcCtrl4ExecEv"),
                       (864, "_ZN13MtxAnmManager4ExecEv"), (865, "_ZN13MtxObjManager4ExecEv"),
                       (866, "_ZN18MtxParticleManager4ExecEv"), (867, "_ZN16PaletteCtrlClass11PaletteExecEv"),
                       (860, "_ZN14SoundCtrlClass4StopEib")):
        e.hook(e.syms[name], rec(code))
    e.hook(e.syms["_ZN13MtxEfcManager17IsNotCheckPlayingEv"], rec(847, True))

    def next_v():
        k = state["efc_used"]
        state["efc_used"] += 1
        return state["efc"][k] if k < len(state["efc"]) else -1

    def h_len(code):
        def fn(emu):
            state["calls"].append(code)
            v = next_v() / 2.0
            e.uc.reg_write(UC_ARM64_REG_S0, struct.unpack("<I", struct.pack("<f", v))[0])
            return 0
        return fn
    e.hook(e.syms["_ZN13MtxTouchPanel14CalcMoveLengthEi"], h_len(845))
    e.hook(e.syms["_ZN8MenuItem13CalcTouchMoveEv"], h_len(846))

    def h_efcexec(emu):
        state["calls"].append(848)
        ev = emu.arg(1)
        a, b, c, d = next_v(), next_v(), next_v(), next_v()
        e.uc.mem_write(ev + 0x30, bytes([1 if a > 0 else 0]))
        e.uc.mem_write(ev + 0x34, struct.pack("<i", b))
        e.uc.mem_write(ev + 0x1C, bytes([1 if c > 0 else 0]))
        e.uc.mem_write(ev + 0x20, struct.pack("<ffff", d / 4.0, 0.5, 0.25, 1.0))
        return 0
    e.hook(e.syms["_ZN13MtxEfcManager4ExecEP15MtxEfcEventCtrl"], h_efcexec)

    def h_se2(emu):
        state["calls"].append(4000 + (emu.arg(1) & 0xFFFFFFFF))
        return 0
    e.hook(e.syms["_ZN14SoundCtrlClass10ReserveSE2Ei"], h_se2)
    WSIZE = 0xC00  # Milestone 49: the six windows, their vtable (+0x6c0) and item lists (+0x700..);
    # Milestone 53: the six target widgets at +0xa00 ([+0x6e70])
    win_base = e.alloc(WSIZE)
    win_vt = win_base + 6 * 0x120
    win_fn = e.syms["_ZN11BattleClass15BattleMenuSkillEv"]  # never reached otherwise: the open hook
    win_tmpl = bytearray(WSIZE)
    struct.pack_into("<Q", win_tmpl, 0x6C0 + 0x10, win_fn)
    for k in range(6):
        struct.pack_into("<Q", win_tmpl, 0x120 * k, win_vt)
    WLIST = {0: 0x700, 3: 0x880, 4: 0x900, 5: 0x980}
    counts_p = e.r64(G + 0x25338)  # the bag counts by item id
    print("emu_btlact: bag counts at %#x" % counts_p)

    def h_win(emu):
        if emu.arg(0) == B:  # BattleMenuExec's page 2 (BattleMenuSkill itself)
            state["calls"].append(902)
        else:
            state["calls"].append(870 + (emu.arg(0) - win_base) // 0x120)
        return 0
    def h_win_cb(uc, address, size, _):  # (Milestone 55: op 116 runs BattleMenuSkill itself)
        if e.arg(0) == B and state.get("op", 0) in m55.NAMES55:
            return
        e._ret(h_win(e))
    e.uc.hook_add(emu_core.UC_HOOK_CODE, h_win_cb, begin=win_fn, end=win_fn)
    e.uc.ctl_remove_cache(win_fn, win_fn + 4)

    def h_wr(uc, access, address, size, value, _):
        if state.get("op", 0) < 62:
            return
        if address == touch_p + 0x14:
            state["calls"].append(869)
        elif address == G + 0x1C:
            state["calls"].append(880 + (value & 0xFFFFFFFF))
    e.uc.hook_add(UC_HOOK_MEM_WRITE, h_wr, begin=touch_p + 0x14, end=touch_p + 0x14)
    e.uc.hook_add(UC_HOOK_MEM_WRITE, h_wr, begin=G + 0x1C, end=G + 0x1C)

    def h_se(emu):
        state["calls"].append(850 + (emu.arg(1) & 0xFFFFFFFF))
        return 0
    e.hook(e.syms["_ZN14SoundCtrlClass9ReserveSEEi"], h_se)
    # (Milestone 50: BattleScaduleWin and SetChrWaitAnim run for real.)

    # Milestone 48: BattleMenuExec's callees (codes as in btlact_cases.cpp) and
    # BattleScaduelTelepo's bars (900, x, y, w, h, layer; GetColor a constant).
    def h_flag(base, i=1):
        def fn(emu):
            state["calls"].append(base + (emu.arg(i) & 1))
            return 0
        return fn
    # Milestone 49: EndBattleMenu / StartSelectCommand / SetAutoModeCommand /
    # CheckBattleMenuCommand / StartSelectTarget run for real. 910 + k
    # JobsMenuListControl::Release on window k ([+0x6e50] + k * 0x120), 906 then v
    # InitTargetCursor(v).
    e.hook(e.syms["_ZN19JobsMenuListControl7ReleaseEv"],
           lambda emu: (state["calls"].append(910 + (emu.arg(0) - e.r64(B + 0x6E50)) // 0x120), 0)[1])

    def h_cursor(emu):
        state["calls"] += [906, s32a(emu.arg(1))]
        return 0
    e.hook(e.syms["_ZN9GameClass11ReserveSoftEii"], h_flag(8900, 2))
    e.hook(e.syms["_ZN9GameClass10KeyTriggerEi"], rec(892, True))
    # Milestone 55: the pages run for real in their own ops (114..121); the older BattleMenuExec
    # cases keep the records (Hooks::MenuPageOverride).
    def cond_not55(addr, fn):
        def cb(uc, address, size, _):
            if state.get("op", 0) in m55.NAMES55:
                return
            e._ret(fn(e))
        e.uc.hook_add(emu_core.UC_HOOK_CODE, cb, begin=addr, end=addr)
        e.uc.ctl_remove_cache(addr, addr + 4)
    for code, name in ((895, "_ZN11BattleClass21BattleMenuEquipChangeEv"), (898, "_ZN11BattleClass19SetBtlPlayerCommandEv"),
                       (901, "_ZN11BattleClass14BattleMenuMainEv"), (903, "_ZN11BattleClass14BattleMenuItemEv")):
        cond_not55(e.syms[name], rec(code, False))

    def s32a(v):
        v &= 0xFFFFFFFF
        return v - (1 << 32) if v & 0x80000000 else v

    def h_first(emu):
        state["calls"] += [904, s32a(emu.arg(1))]
        return 0
    e.hook(e.syms["_ZN19JobsMenuListControl16SetFirstSelectIDEi"], h_first)
    # Milestone 54: InitTargetCursor / StartBattleMenuSkill run for real in their own ops
    # (108..111); the older cases keep the records (Hooks::*Override).
    def cond_not54(addr, fn):
        def cb(uc, address, size, _):
            if state.get("op", 0) in m54.NAMES54 or state.get("op", 0) in m55.NAMES55:
                return
            e._ret(fn(e))
        e.uc.hook_add(emu_core.UC_HOOK_CODE, cb, begin=addr, end=addr)
        e.uc.ctl_remove_cache(addr, addr + 4)
    cond_not54(e.syms["_ZN11BattleClass16InitTargetCursorEi"], h_cursor)
    cond_not54(e.syms["_ZN11BattleClass20StartBattleMenuSkillEbb"], rec(896, False))
    e.hook(e.syms["_ZN9GameClass8GetColorEiiii"], lambda emu: 0xFF000000)

    def h_seltgt(emu):  # list value 3: the choice was cancelled (+0x7c4c cleared), false
        state["calls"].append(893)
        v = next_v()
        if v == 3:
            e.uc.mem_write(B + 0x7C4C, b"\0")
        return 1 if v > 0 and v != 3 else 0
    # Milestone 53: SelectTargetExec runs for real in its own ops (105..107); the older
    # BattleMain / BattleMenuExec cases keep the list stand-in (Hooks::SelectTargetOverride).
    def h_seltgt_cb(uc, address, size, _):
        if state.get("op", 0) in m53.NAMES53:
            return
        e._ret(h_seltgt(e))
    e.uc.hook_add(emu_core.UC_HOOK_CODE, h_seltgt_cb, begin=e.syms["_ZN11BattleClass16SelectTargetExecEv"],
                  end=e.syms["_ZN11BattleClass16SelectTargetExecEv"])
    e.uc.ctl_remove_cache(e.syms["_ZN11BattleClass16SelectTargetExecEv"], e.syms["_ZN11BattleClass16SelectTargetExecEv"] + 4)
    m53.install(e, state, B, next_v, s32a)

    def h_box(emu):
        state["calls"] += [900] + [s32a(emu.arg(i)) for i in range(1, 6)]
        return 0
    e.hook(e.syms["_ZN11SpriteClass7BoxFSetEiiiiii"], h_box)
    msg_p = e.alloc(0x20 * 0x400)

    def h_msg(emu):  # one buffer per id (BattleScaduleWin holds two messages at once)
        i = emu.arg(1) & 0xFFFFFFFF
        p = msg_p + 0x20 * (i & 0x3FF)
        e.uc.mem_write(p, b"M%d\0" % i)
        return p
    e.hook(e.syms["_ZN9GameClass16GetSystemMessageEi"], h_msg)
    # Milestone 44: the action handlers' callees. MovePos (740 + actor) and
    # CheckInvokeFusion (7000 + kind * 100 + actor) take their results from the
    # case list; LearnMagic (760) / SetMemberEquipStatus (761) are recorded.
    def h_move(emu):
        state["calls"].append(740 + (emu.arg(1) - B - 0x1A8) // ACT)
        k = state["efc_used"]
        state["efc_used"] += 1
        v = state["efc"][k] if k < len(state["efc"]) else -1
        return 1 if v > 0 else 0
    # (Milestone 48: MovePos runs for real on the mapped sprite objects; h_move unused)

    def h_fusion(emu):
        state["calls"].append(7000 + (emu.arg(2) & 0xFFFFFFFF) * 100 + (emu.arg(1) - B - 0x1A8) // ACT)
        k = state["efc_used"]
        state["efc_used"] += 1
        return (state["efc"][k] if k < len(state["efc"]) else -1) & 0xFFFFFFFF
    e.hook(e.syms["_ZN11BattleClass17CheckInvokeFusionER6BTLACTii"], h_fusion)
    # LearnMagic / SetMemberEquipStatus are skipped at ChrActionStart's call sites
    # only (SetBtlPlayerParam, op 5, runs SetMemberEquipStatus for real).
    def skip_call(code, site):
        def cb(uc, address, size, _):
            state["calls"].append(code)
            uc.reg_write(emu_core.UC_ARM64_REG_PC, site + 4)
        e.uc.hook_add(emu_core.UC_HOOK_CODE, cb, begin=site, end=site)
        e.uc.ctl_remove_cache(site, site + 4)
    # Milestone 45: ChrActionAttack's effect players (presentation) are recorded:
    # 770 + actor PlayAttackMotion, 780 / 800 + actor PlayAttackEffect(false /
    # true), 820 + target PlayActionEffect. BattleClass+8 (the battle message
    # table) points at "T<i>" strings in every case.
    e.hook(e.syms["_ZN11BattleClass16PlayAttackMotionER6BTLACT"], act_rec(770))

    def h_atkefc(emu):
        state["calls"].append((800 if emu.arg(2) & 1 else 780) + (emu.arg(1) - B - 0x1A8) // ACT)
        return 0
    e.hook(e.syms["_ZN11BattleClass16PlayAttackEffectER6BTLACTb"], h_atkefc)

    def h_actefc(emu):
        state["calls"].append(820 + (emu.arg(2) - B - 0x1A8) // ACT)
        return 0
    e.hook(e.syms["_ZN11BattleClass16PlayActionEffectEiP6BTLACTS1_i"], h_actefc)
    n_text = 256
    text_p = e.alloc(16 * n_text)
    text_tab = e.alloc(8 * n_text)
    for i in range(n_text):
        e.uc.mem_write(text_p + 16 * i, b"T%d\0" % i)
        e.w64(text_tab + 8 * i, text_p + 16 * i)
    # Milestone 50: BattleScaduleWin's texts. The records' +0 names ("J<job>", "G<magic>",
    # "P<passive>", as the port's hooks), the menu text table [GameClass+0x4de00] (entry
    # 0x150 from the case), the 0x388eb8 vsprintf helper formatted here, strstr /
    # __strcat_chk, ReserveBGM recorded (9200 + id).
    n_jobs = e.r32(G + 0x4DDC8)
    for tab, stride, n, ch in ((e.r64(G + 0x4DDD0), 0x98, n_jobs, b"J"), (mtab, 0x58, n_magic, b"G"),
                               (e.r64(G + 0x34410), 0x30, n_passive, b"P")):
        names = e.alloc(16 * n)
        for i in range(n):
            e.uc.mem_write(names + 16 * i, ch + b"%d\0" % i)
            e.w64(tab + i * stride, names + 16 * i)
    menu_tab, menu_txt = e.alloc(8 * 0x200, bytes(8 * 0x200)), e.alloc(0x80)
    e.w64(menu_tab + 8 * 0x150, menu_txt)
    e.w64(G + 0x4DE00, menu_tab)

    def h_fmt(emu):
        regs = [emu.arg(3), emu.arg(4), emu.arg(5)]
        text = e.format_c(e.cstr(emu.arg(2)), regs).encode("latin-1")[:0xFF] + b"\0"
        e.uc.mem_write(emu.arg(0), text)
        return len(text) - 1
    e.hook(0x388EB8, h_fmt)

    def h_strstr(emu):
        hay, needle = e.cstr(emu.arg(0)), e.cstr(emu.arg(1))
        k = hay.find(needle)
        return 0 if k < 0 else emu.arg(0) + len(hay[:k].encode("latin-1"))
    e.hooks["strstr"] = h_strstr

    def h_strcat(emu):
        d = emu.arg(0)
        n = len(e.cstr(d).encode("latin-1"))
        e.uc.mem_write(d + n, e.cstr(emu.arg(1)).encode("latin-1") + b"\0")
        return d
    e.hooks["__strcat_chk"] = h_strcat
    e.hook(e.syms["_ZN14SoundCtrlClass10ReserveBGMEib"],
           lambda emu: (state["calls"].append(9200 + (emu.arg(1) & 0xFFFFFFFF)), 0)[1])
    item26 = [struct.unpack("<H", e.uc.mem_read(G + 0x25380 + i * 0x60 + 0x26, 2))[0] for i in range(0x280)]
    both_items = [i for i in range(1, 0x280) if item26[i] & 1 and 1 <= kinds[i] <= 15]
    bit1_items = [i for i in range(1, 0x280) if item26[i] & 2 and not item26[i] & 1 and 1 <= kinds[i] <= 15]
    lure_items = [i for i in range(1, 0x280) if item26[i] & 0x4000]
    print("emu_btlact: %d two-handed weapons, %d bit-1 weapons, %d +0x4000 items" %
          (len(both_items), len(bit1_items), len(lure_items)))
    # Milestone 51: the spell action's presentation callees: 9300 + 20 * k + actor
    # PlayMagicStartEffect(act, k), 9700 + actor StartFlushPalette; the item records'
    # +0 names "I<id>" (the port's ItemName hook).
    e.hook(e.syms["_ZN11BattleClass20PlayMagicStartEffectER6BTLACTi"],
           lambda emu: (state["calls"].append(9300 + 20 * (emu.arg(2) & 0xFFFFFFFF) + (emu.arg(1) - B - 0x1A8) // ACT), 0)[1])
    e.hook(e.syms["_ZN11BattleClass17StartFlushPaletteER6BTLACT"], act_rec(9700))
    inames = e.alloc(16 * 0x280)
    for i in range(0x280):
        e.uc.mem_write(inames + 16 * i, b"I%d\0" % i)
        e.w64(G + 0x25380 + i * 0x60, inames + 16 * i)
    order_p = e.r64(G + 0x25340)  # the bag slots AddItem keeps
    ctx51 = m51.Ctx()
    ctx51.rng, ctx51.n_magic, ctx51.recs, ctx51.B = rng, n_magic, recs, B
    ctx51.item_ids = [i for i in range(1, 0x280) if kinds[i] != 0x19]
    ctx51.kind19 = [i for i in range(1, 0x280) if kinds[i] == 0x19]
    print("emu_btlact: bag slots at %#x, %d items, %d kind-0x19 items" % (order_p, len(ctx51.item_ids), len(ctx51.kind19)))
    # Milestone 54: the menu pages (btlact_m54: the widget hooks, the item store, operator new's slots)
    ctx54 = m54.Ctx()
    ctx54.rng, ctx54.B, ctx54.G, ctx54.ROSTER, ctx54.win_base = rng, B, G, ROSTER, win_base
    ctx54.n_cmd, ctx54.recs, ctx54.kinds, ctx54.n_jobs, ctx54.n_mon = n_cmd, recs, kinds, n_jobs, n_mon
    ctx54.c1e = c1e
    ctx54.c20 = [struct.unpack("<I", e.uc.mem_read(ctab + i * 0x30 + 0x20, 4))[0] for i in range(n_cmd)]
    ctx54.item26 = item26
    ctx54.c2c = [e.r8(ctab + i * 0x30 + 0x2C) for i in range(n_cmd)]
    ctx54.win_fn = win_fn
    m54.prepare(ctx54)
    m54.install(e, ctx54, state, {**m54.NAMES54, **m55.NAMES55})
    # Milestone 55: the menu pages' per-frame logic (btlact_m55: GetItem / GetStartPosition / the
    # move buttons; the Milestone 54 scene and hooks underneath)
    ctx55 = m55.Ctx()
    ctx55.rng, ctx55.B, ctx55.G, ctx55.win_base, ctx55.c24, ctx55.c1e = rng, B, G, win_base, c24, c1e
    ctx55.party_slots = party_slots
    m55.prepare(ctx55, ctx54)
    m55.install(e, ctx55, ctx54, state, next_v)
    print("emu_btlact: m55 %d item commands" % len(ctx55.cmd_items))
    print("emu_btlact: m54 %d commands fit the item store; %d / %d / %d / %d weapons / two-handed / shields / armour" %
          (len(ctx54.cmd_ok), len(ctx54.weapons), len(ctx54.two_hand), len(ctx54.shields), len(ctx54.armour)))
    # Milestone 52: the remaining handlers' presentation callees (codes as in btlact_cases.cpp):
    # 22000 + flag * 100 + actor PlayTargetMagicEffect; 20000 + form * 100 + palette the part
    # palettes (form by call site); 21000 + id ResetPaletteEvent (DisposeImage stubbed);
    # 9950 the death bursts' GetParticleManager (a free particle when the list value > 0);
    # 9960 EneActionBossDead's EffectPlay (the case's effect object when > 0). The sprite
    # parts region (btlact_m52.parts_blob) is fixed; BossDead's effect object +0x34 frame
    # comes from the case.
    e.hook(e.syms["_ZN11BattleClass21PlayTargetMagicEffectER8MGC_DATAR6BTLACTb"],
           lambda emu: (state["calls"].append(22000 + (emu.arg(3) & 1) * 100 + (emu.arg(2) - B - 0x1A8) // ACT), 0)[1])
    pal_form = {0x3A7FDC: 1, 0x3A81B8: 2, 0x3A81EC: 3, 0x3A8518: 4, 0x3A8A08: 5}

    def h_pal(emu):
        f = pal_form.get(e.uc.reg_read(emu_core.UC_ARM64_REG_LR))
        if f:
            state["calls"].append(20000 + f * 100 + (emu.arg(1) & 0xFFFFFFFF))
        return 0
    for name in ("_ZN16PaletteCtrlClass18SetPaletteEventAllEiiiiiiibi", "_ZN16PaletteCtrlClass15SetPaletteEventEiiiiibi",
                 "_ZN16PaletteCtrlClass15SetPaletteColorEiiiiii"):
        e.hook(e.syms[name], h_pal)

    def h_rpal(emu):
        if e.uc.reg_read(emu_core.UC_ARM64_REG_LR) == 0x3A7E7C:
            state["calls"].append(21000 + (emu.arg(1) & 0xFFFFFFFF))
        return 0
    e.hook(e.syms["_ZN16PaletteCtrlClass17ResetPaletteEventEi"], h_rpal)
    e.stub("_ZN16PaletteCtrlClass12DisposeImageEi", 0)
    pmgr, pnode, pnode2 = e.alloc(0x40), e.alloc(0x200), e.alloc(0x200)
    pops = [0]

    def h_pmgr(emu):  # (every other pop finds the active list non-empty: pnode2)
        e.uc.mem_write(pmgr, bytes(0x40))
        if e.uc.reg_read(emu_core.UC_ARM64_REG_LR) in (0x3A8320, 0x3A8774, 0x3A8B34):
            state["calls"].append(9950)
            e.uc.mem_write(pnode, bytes(0x200))
            e.uc.mem_write(pnode2, bytes(0x200))
            if next_v() > 0:
                e.w64(pmgr + 0x10, pnode)
                pops[0] += 1
                if pops[0] & 1:
                    e.w64(pmgr, pnode2)
                    e.w64(pmgr + 8, pnode2)
        return pmgr
    e.hook(e.syms["_Z18GetParticleManagerv"], h_pmgr)
    for name in ("SetSizeEff", "SetTextureUVEffff", "SetPositionEfff", "SetPositionVelocityEfff",
                 "SetPositionDecelerateEfff", "SetScaleEfff", "SetScaleVelocityEfff", "SetColorEffff",
                 "SetColorVelocityEffff"):
        sym = [k for k in e.syms if k.startswith("_ZN11MtxParticle") and k.endswith(name) and
               k[len("_ZN11MtxParticle"):].lstrip("0123456789") == name]
        e.stub(sym[0], 0)
    parts_p = e.alloc(m52.PSIZE)
    e.uc.mem_write(parts_p, m52.parts_blob(parts_p))
    boss_efc = e.alloc(0x100)
    ctx52 = m52.Ctx()
    ctx52.rng, ctx52.n_magic, ctx52.recs, ctx52.B = rng, n_magic, recs, B
    ctx52.parts_p, ctx52.boss_efc = parts_p, boss_efc
    print("emu_btlact: magic +0x52 / +0x53 ranges %s / %s" % (
        (min(r[0x52] for r in recs), max(r[0x52] for r in recs)), (min(r[0x53] for r in recs), max(r[0x53] for r in recs))))
    skip_call(760, 0x3A53E4)  # bl GameClass::LearnMagic
    skip_call(761, 0x3A53F4)  # bl GameClass::SetMemberEquipStatus
    act_p = e.alloc(ACT)
    act2_p = e.alloc(ACT)
    OBJ = 0x200  # Milestone 47: the 13 actors' sprite objects (BTLACT +0x648), one region
    obj_p = e.alloc(13 * OBJ)
    # (Milestone 48: every op compares the whole objects; the action handlers' home /
    # facing / layer / pose stores, MovePos and MtxObjCtrl::SetMove are ported.)
    line_p, field_p = e.alloc(16), e.alloc(0x100)
    ranges = {"SetNormalPhysicAttack": (0x39F1FC, 0x39F85C), "CalcPhysicAttackDmg": (0x39EB9C, 0x39F154),
              "SetBtlEnemyParam": (0x39B1AC, 0x39B57C), "SetStartAction": (0x39CCBC, 0x39CF6C),
              "DamageActionExec": (0x38F0F8, 0x38F654), "SetUseWeaponParam": (0x3A0A50, 0x3A0BA4),
              "SetMemberHp": (0x3D02B8, 0x3D0330), "SetMemberMp": (0x3D59D4, 0x3D5A24),
              "op 0x13 one member": (0x3D3088, 0x3D3104), "op 0x13 party": (0x3D51C0, 0x3D5280),
              "ReflectionDamageOne": (0x3A2904, 0x3A2D28), "ReflectionDamage": (0x38F654, 0x38F76C),
              "CalcMagicDmg": (0x3A03C4, 0x3A0A50), "CalcMagicHpDamage": (0x3A0BA4, 0x3A0E5C),
              "CalcMagicMpDamage": (0x3A0E5C, 0x3A106C + 0x14), "SetMagicDamage": (0x3A1314, 0x3A19FC),
              "ClearCommand": (0x39C30C, 0x39C4F8), "AddMenuQueue": (0x391C54, 0x391DA8),
              "AddCommandQueue": (0x391AE4, 0x391C34), "ClsWaitEffect": (0x39BEE4, 0x39BF98),
              "ClsChrGuard": (0x39C0D4, 0x39C194), "InitATBWait": (0x39B884, 0x39B9F8),
              "ClsStatus": (0x3A2E54, 0x3A2FD4), "SetMagicStatus": (0x3A32C4, 0x3A3778),
              "AddStatus": (0x3A2FD4, 0x3A32C4), "AddSlowlyStone": (0x38A760, 0x38A830),
              "ClsDeadChrStatus": (0x39BF98, 0x39C0D4), "ResetAction": (0x39C798, 0x39C920),
              "DeadBtlCharacter": (0x389D34, 0x389F40), "ReturnBtlCharacter": (0x39C23C, 0x39C30C),
              "CheckMagicStatusInterval": (0x38A308, 0x38A760), "CheckChrStatusInterval": (0x389370, 0x389C74),
              "CheckEnemyAutoAction": (0x38C324, 0x38C44C), "CheckBattleEnd": (0x388FF0, 0x38911C),
              "BattleScaduleMain": (0x38FD44, 0x390560), "SetCommand": (0x38B220, 0x38B578),
              "StartTopMessage": (0x38B074, 0x38B0E8), "ChrActionExec": (0x38F810, 0x38FD44),
              "BattleScadule": (0x385C1C, 0x3860F0), "SetPlayAction": (0x39BB04, 0x39BBEC),
              "EneActionStart": (0x3A7C40, 0x3A7D4C), "ChrActionEnd": (0x3A7974, 0x3A7C40),
              "ChrActionStart": (0x3A4D70, 0x3A59FC),
              "ChrActionAttack": (0x3A59FC, 0x3A62DC), "SetAtkTargetBuf": (0x39D838, 0x39DE80),
              "CheckProtect": (0x3A1C4C, 0x3A1E44), "CheckClitical": (0x39E460, 0x39E54C),
              "SetTarget": (0x39D3F0, 0x39D564), "SetRandomTarget": (0x39D62C, 0x39D838),
              "CreateTargetIDList": (0x38BFD0, 0x38C324), "QuickSort": (0x3E2D48, 0x3E2F30),
              "IsBothHand": (0x411064, 0x4110E4),
              "IsBtlWait": (0x384850, 0x384A8C), "IsChrAction": (0x38AE78, 0x38B074),
              "CheckPlayerAutoCommand": (0x38B0E8, 0x38B220), "TopMessageExec": (0x3868CC, 0x386958),
              "BtlBgExec": (0x386C1C, 0x386CD0), "SetPlayerBasePos": (0x39B694, 0x39B708),
              "MoveBasePos": (0x391DA8, 0x391E78), "ChrActionMoveBasePos": (0x3A7888, 0x3A7974),
              "BattleMain": (0x384164, 0x38484C), "ShakeExec": (0x386B60, 0x386C1C),
              "StatusDispExec": (0x386958, 0x386AF4), "CheckEscape": (0x385814, 0x385C1C),
              "IsEscapeOK": (0x38ACB0, 0x38AE78), "StartBattleMenu": (0x38670C, 0x3868CC),
              "GetSin": (0x3EAD5C, 0x3EADA4),
              "MovePos": (0x391FBC, 0x3920C4), "SetMove": (0x376D1C, 0x376D5C), "SetAnimeID": (0x369EF0, 0x369EF8),
              "BattleScaduleLose": (0x391168, 0x391278), "BattleScaduleEscape": (0x391278, 0x391498),
              "BattleScaduleEnd": (0x391498, 0x391508), "BattleScaduelTelepo": (0x391508, 0x391728),
              "BattleMenuExec": (0x3861D8, 0x386684),
              "EndBattleMenu": (0x38911C, 0x3892BC), "CheckBattleMenuCommand": (0x3921F8, 0x392330),
              "StartSelectCommand": (0x393DEC, 0x393E9C), "SetAutoModeCommand": (0x38B70C, 0x38BB80),
              "StartSelectTarget": (0x395AD8, 0x395C84), "IsAbilityUse": (0x38BE28, 0x38BF10),
              "GetMagicUseLostValue": (0x39D214, 0x39D394), "IsItemSelectForCommand": (0x3E2224, 0x3E2294),
              "IsUseMagic": (0x3EAA0C, 0x3EAA44),
              "BattleScaduleWin": (0x390560, 0x391168), "SetChrWaitAnim": (0x389F40, 0x38A274),
              "SetChrStatusDisp": (0x39BD1C, 0x39BE38)}
    ranges.update(m51.RANGES51)
    ranges.update(m52.RANGES52)
    ranges.update(m53.RANGES53)
    ranges.update(m54.RANGES54)
    ranges.update(m55.RANGES55)
    ranges.update(m63.RANGES63)
    ctx53 = m53.Ctx()
    ctx53.rng, ctx53.B, ctx53.win_base = rng, B, win_base
    seen = set()

    def h_cov(uc, addr, size, _):
        seen.add(addr)
    for lo, hi in ranges.values():
        e.uc.hook_add(emu_core.UC_HOOK_CODE, h_cov, begin=lo, end=hi - 1)
        e.uc.ctl_remove_cache(lo, hi)

    def s16(v):
        return struct.pack("<h", v)

    def member(k):
        m = bytearray(roster0[k])
        if rng.random() < 0.7:
            m[0x33] = rng.choice((0, 0, 1, 2, 5))
            for slot in range(2):
                pool = rng.choice((weapons, weapons, others))
                m[0x4E + 2 * slot:0x50 + 2 * slot] = s16(0 if rng.random() < 0.3 else rng.choice(pool))
            struct.pack_into("<i", m, 0x38, rng.choice((0, 50, 500, 5000, 200000)))
            struct.pack_into("<iiI", m, 0x118, rng.randrange(0, 900), rng.randrange(0, 200),
                             rng.choice((0, 0, 0x80, 0x10, rng.getrandbits(32))))
            struct.pack_into("<i", m, 0x134, rng.randrange(-5, 100))
            n = rng.randrange(7)
            m[0x302:0x304] = s16(n)
            for i in range(6):
                m[0x304 + 2 * i:0x306 + 2 * i] = s16(rng.randrange(1, n_passive) if i < n else 0)
            for o in (0x144, 0x148, 0x184, 0x1A0, 0x1A4):  # drain / MP on hit / revision / HP-scaled ATK
                if rng.random() < 0.3:
                    struct.pack_into("<i", m, o, rng.choice((0, 10, 25, 50, 100, rng.randrange(-50, 300))))
            for o in range(0x1F0, 0x264, 4):  # stale stats for SetMemberStatus alone
                if rng.random() < 0.3:
                    struct.pack_into("<i", m, o, rng.randrange(-50, 400))
        return bytes(m)

    def bits(p, mask=0xFFFFFFFF):
        v = 0
        for b in range(32):
            if rng.random() < p:
                v |= 1 << b
        return v & mask

    def battler(side, idx):
        a = bytearray(ACT)
        a[0] = 0 if rng.random() < 0.03 else 1
        struct.pack_into("<i", a, 0x4, rng.randrange(13))
        struct.pack_into("<Q", a, 0x8, ROSTER + idx * MEMBER)
        struct.pack_into("<ii", a, 0x10, idx if side == 0 else rng.randrange(n_mon), side)
        mx = rng.choice((1, 50, 300, 2000, 9999, 0))
        struct.pack_into("<iii", a, 0x28, rng.randrange(1, 100), mx, rng.randrange(0, mx + 1) if mx else rng.randrange(3))
        struct.pack_into("<ii", a, 0x34, rng.randrange(0, 1000), rng.randrange(0, 1000))
        struct.pack_into("<ii", a, 0x3C, rng.randrange(0, 160), rng.randrange(0, 160))
        struct.pack_into("<i", a, 0x4C, rng.choice((0, 5, 12, 40, 99, 180, 255, 1000)))
        struct.pack_into("<iiii", a, 0x50, rng.randrange(0, 9), rng.randrange(0, 256), rng.randrange(0, 256), rng.randrange(0, 256))
        for o in (0x6C, 0x70, 0x74, 0x78, 0x7C, 0x80, 0x88, 0x94, 0xAC, 0xB0, 0x224):
            struct.pack_into("<I", a, o, bits(0.08, 0x1FF) if rng.random() < 0.5 else 0)
        struct.pack_into("<I", a, 0x84, bits(0.1, 0xFF))
        struct.pack_into("<I", a, 0x8C, bits(0.1))
        struct.pack_into("<i", a, 0x90, rng.choice((0, 0, 20, 60, 100)))
        struct.pack_into("<i", a, 0xA0, rng.choice((0, 1, 1, 2)))
        struct.pack_into("<i", a, 0xA4, 0 if rng.random() < 0.8 else rng.randrange(1, 9))
        struct.pack_into("<i", a, 0xA8, rng.choice((100, 100, 0, 50, 150)))
        for o, p in ((0xB4, 0.05), (0xB8, 0.05), (0xBC, 0.05), (0xC0, 0.06), (0xC4, 0.05), (0xD8, 0.05), (0xE0, 0.05)):
            struct.pack_into("<I", a, o, bits(p))
        for o in (0xC8, 0xCC, 0xD0, 0xD4):
            struct.pack_into("<i", a, o, rng.choice((0, 0, rng.randrange(-12000, 12000), -9999, 10000)))
        struct.pack_into("<iii", a, 0x140, rng.choice((0x20, 0x20, 16, 48)), rng.choice((0x20, 0x20, 0, 64)),
                         rng.choice((100, 100, 0, 50, 150, 101)))
        a[0x154] = 1 if rng.random() < 0.05 else 0
        struct.pack_into("<i", a, 0x158, rng.randrange(-500, 5000))
        hands = rng.choice((1, 2, 3, 4, 32))
        struct.pack_into("<iiiiii", a, 0x15C, rng.randrange(2), hands, rng.choice(weapons + [0]), rng.choice(weapons + [0]),
                         rng.randrange(16), rng.randrange(16))
        struct.pack_into("<I", a, 0x1A4, bits(0.1))
        struct.pack_into("<i", a, 0x1DC, rng.choice((0, 1, 2, 3, -0x80000000)))
        for o in (0x200, 0x208, 0x210, 0x218, 0x240, 0x244, 0x248, 0x24C, 0x250, 0x258, 0x25C):
            struct.pack_into("<i", a, o, rng.choice((0, 0, 50, 100, 150, 200, -30)))
        struct.pack_into("<i", a, 0x220, rng.randrange(0, 5))
        a[0x630] = 1 if rng.random() < 0.6 else 0
        a[0x631] = 1 if rng.random() < 0.04 else 0
        if rng.random() < 0.5:  # a plain actor: no statuses, BTLACT::Init percentages
            for o in (0xB4, 0xB8, 0xBC, 0xC0, 0xC4, 0xA4, 0x84, 0x88):
                struct.pack_into("<I", a, o, 0)
            struct.pack_into("<iiii", a, 0x13C, 100, 0x20, 0x20, 100)
            struct.pack_into("<i", a, 0xA8, 100)
            a[0x154] = a[0x631] = 0
            if rng.random() < 0.5:
                for o in (0x6C, 0x70, 0x74, 0x78, 0x7C, 0xAC):
                    struct.pack_into("<I", a, o, 0)
        return a

    def tick_fields(a):  # the status counters CheckMagicStatusInterval / CheckChrStatusInterval read
        mx = rng.choice((1, 64, 300, 9999))
        struct.pack_into("<iiii", a, 0x2C, mx, rng.choice((1, mx, rng.randrange(1, mx + 1))), rng.choice((0, 30, 999)),
                         rng.randrange(0, 1000))
        struct.pack_into("<ii", a, 0x40, rng.randrange(0, 200), rng.randrange(0, 200))
        struct.pack_into("<I", a, 0xB4, rng.choice((0, 0, 0x100, 0x1000, 0x800, 1, 2, 3, 0x80, bits(0.08))))
        struct.pack_into("<I", a, 0xB8, bits(0.1) | rng.choice((0, 0x80, 0x40, 1, 2, 3, 0x20, 8, 0x10, 0x4000000)))
        struct.pack_into("<I", a, 0xBC, bits(0.05))
        struct.pack_into("<I", a, 0xC0, bits(0.08) | rng.choice((0, 4)))
        struct.pack_into("<I", a, 0x9C, bits(0.05) & 0x3FFFF if rng.random() < 0.2 else 0)
        struct.pack_into("<I", a, 0x98, bits(0.05) & 0x3FFFF)
        for o in (0x138, 0x140, 0x144, 0x14C):
            struct.pack_into("<i", a, o, rng.choice((0x10, 0x20, 0x18, 0x28, 8)))
        for o in (0x1B0, 0x1B4, 0x1B8, 0x1BC, 0x1C0, 0x1C8, 0x1CC, 0x1D0, 0x1D4, 0x1E0, 0x1E4, 0x1E8, 0x1EC, 0x1F0,
                  0x1F4, 0x1C4, 0x230, 0x1D8):
            struct.pack_into("<i", a, o, rng.choice((0, 1, 2, 3, 0x10, 0x11, 40, 1000, -1, -0x80000000)))
        for o in (0x22C, 0x234):
            struct.pack_into("<i", a, o, rng.choice((0, 1000, 50000, 0x1387F, 0x13880, 0x13888, 200000)))
        for o in (0x208, 0x244):
            struct.pack_into("<i", a, o, rng.choice((0, 0, 50, 150)))
        a[0x62F] = 1 if rng.random() < 0.1 else 0
        a[0x504] = rng.randrange(2)
        a[0x628] = rng.randrange(2)
        struct.pack_into("<i", a, 0x1F8, rng.choice((0, 10, 19, 19, 20)))  # slow stone near its end
        struct.pack_into("<Q", a, 0x188, held(a))

    ops = [1] * 3 + [2] * 3 + [3] * 3 + [4] * 3 + [5] * 5 + [6] + [7] * 14 + [8] * 8 + [9] * 2 + [10] * 6 + \
        [11] * 9 + [12] * 14 + [13] * 2 + [14] * 8 + [15] * 5 + [16] * 4 + [17] * 8 + [18] * 14 + [19] * 8 + [20] * 10 + [21] * 10 + [22] * 8 + [23] * 22 + [24] * 10 + [25] * 16 + [26] * 8 + [27] * 8 + [28] * 5 + [29] * 14 + [30] * 6 + [31] * 6 + [32] * 6 + [33] * 14 + [34] * 6 + [35] * 20 + [36] * 20 + [37] * 8 + [38] * 8 + [39] * 40 + [40] * 30 + [41] * 30 + [42] * 40 + \
        [43] * 10 + [44] * 12 + [45] * 25 + [46] * 70 + \
        [47] * 90 + [48] * 40 + [49] * 12 + [50] * 10 + [51] * 8 + [52] * 20 + [53] * 20 + \
        [54] * 20 + [55] * 10 + [56] * 25 + [57] * 10 + [58] * 12 + [59] * 6 + [60] * 12 + [61] * 12 + \
        [62] * 60 + [63] * 8 + [64] * 12 + [65] * 25 + [66] * 8 + [67] * 12 + \
        [68] * 10 + [69] * 25 + [70] * 6 + [71] * 12 + [72] * 60 + [73] * 20 + \
        [74] * 30 + [75] * 25 + [76] * 30 + [77] * 70 + [78] * 25 + [79] * 15 + [80] * 15
    # Milestone 50: the new ops come from their own seeded stream, inserted between the
    # cases above (each generated from its own seed, the main stream's state restored
    # after it), so the earlier ops' cases -- and their coverage -- stay as they were.
    ops50 = [81] * 70 + [82] * 40 + [83] * 15
    rng50 = random.Random(hash(rng.getstate()) & 0xFFFFFFFF)  # (no draw from the main stream)
    ctx51.bits = bits
    rng51 = random.Random(51)  # Milestone 51: ops 84..93, a third stream (btlact_m51.py)
    rng52 = random.Random(52)  # Milestone 52: ops 94..104, a fourth stream (btlact_m52.py)
    rng53 = random.Random(53)  # Milestone 53: ops 105..107, a fifth stream (btlact_m53.py)
    rng54 = random.Random(54)  # Milestone 54: ops 108..113, a sixth stream (btlact_m54.py)
    rng55 = random.Random(55)  # Milestone 55: ops 114..121, a seventh stream (btlact_m55.py)
    rng63 = random.Random(63)  # Milestone 63: ops 122..126, an eighth stream (btlact_m63.py)
    def f32(v):
        return struct.pack("<f", v)

    def main_state(op, bimg, act, act2, objs):
        """BattleMain's inputs: the menu widgets in act2 (W +0, M +0x60, the item
        array +0x120, items 0 / 1 / 3 at +0x140 / +0x200 / +0x2c0, the panel +0x380),
        the sprite objects in act (actor k's at +0x40 + k * 0x80), the windows."""
        struct.pack_into("<QQQQ", bimg, 0x6E38, act2_p, act2_p + 0x60, act2_p + 0x380, win_base)
        act2[0x18] = rng.choice((0, 0, 1))
        struct.pack_into("<iii", act2, 0x40, rng.choice((1, 1, 1, 0, 2)), rng.choice((100, 100, 100, 200, 0)),
                         rng.choice((-100, -100, 2, 0, 0, 1)))
        for off in (0x28, 0x2C, 0x58, 0x5C, 0x68, 0x6C):
            act2[0x60 + off:0x64 + off] = f32(rng.choice((0.0, 480.0, 586.0, 12.5, -3.25, rng.uniform(-600, 600))))
        struct.pack_into("<Q", act2, 0x60 + 0xB0, act2_p + 0x120)
        struct.pack_into("<QQQQ", act2, 0x120, act2_p + 0x140, act2_p + 0x200, 0, act2_p + 0x2C0)
        for it in (0x140, 0x200, 0x2C0):
            act2[it + 0x12] = rng.choice((0, 0, 1))
            struct.pack_into("<i", act2, it + 0xA8, rng.choice((8, 10, 8, 10, 0)))
        if op == 65:
            act2[0x2C0 + 0x12] = rng.choice((0, 1, 1))
        for k in range(13):
            o = 0x1A8 + k * ACT
            struct.pack_into("<Q", bimg, o + 0x648, obj_p + k * OBJ)
            bimg[o + 0x83D] = rng.randrange(2)
            bimg[o + 0x505] = rng.choice((0, 1, 1))
            if op in (62, 64):
                bimg[o] = 0 if rng.random() < 0.15 else 1
                struct.pack_into("<I", bimg, o + 0xB4, rng.choice((0, 0x2000, 0x2000, 0x2040, 0x80, bits(0.1))))
                struct.pack_into("<I", bimg, o + 0xB8, rng.choice((0, 0, 4, 0x400, bits(0.1))))
                struct.pack_into("<i", bimg, o + 0x14, rng.choice((0, 0, 1, 2)))
                struct.pack_into("<I", bimg, o + 0x1DC, bits(0.2))
                if op == 64:  # (op 62 keeps the slot: SetStartAction queues it)
                    struct.pack_into("<i", bimg, o + 0x4, rng.choice((k, k, rng.randrange(-50, 50), rng.getrandbits(31))))
        for k in range(13):  # the objects' +0xb4 widths (floats), +0x174 tint, +0x34.. / +0xc8 old values
            b = k * OBJ
            objs[b + 0xB4:b + 0xB8] = f32(rng.choice((0.0, 8.0, 24.0, 48.0, 100.0, -8.0, 7.9)))
            struct.pack_into("<I", objs, b + 0x174, rng.getrandbits(32) if rng.random() < 0.5 else 0)
            for o in (0x34, 0x38, 0x3C, 0xC8):
                struct.pack_into("<I", objs, b + o, rng.getrandbits(32) if rng.random() < 0.3 else 0)
        struct.pack_into("<i", bimg, 0x7DBC, rng.choice((0, 1, 7, 19, 20, rng.getrandbits(32) - (1 << 31))))
        for base in (0xE4, 0x100):  # the shakes
            struct.pack_into("<IiiiiII", bimg, base, rng.choice((0, 1, 3, 1, 2)), rng.choice((0, 0, 3, -2)),
                             rng.choice((0, 0, 4, -1)), rng.choice((-1, 0, 1, 5)), rng.choice((0, 1, 7)),
                             rng.choice((0, 3, 9)), rng.choice((0, 1, 4, 10)))
        if op == 63:
            return
        for base in (0x50, 0x7C, 0xA8):  # the flash timers
            struct.pack_into("<I", bimg, base, rng.choice((0, 0x22, 0x26, 0x2E, 0x20, 2, 6, bits(0.1))))
            for off in (0x14, 0x18, 0x20, 0x24, 0x28):
                struct.pack_into("<i", bimg, base + off, rng.choice((-1, 0, 0, 1, 1, 3, -0x80000000)))
        if op == 64:
            return
        # escape / menu state
        struct.pack_into("<i", bimg, 0x6DE8, rng.choice((0, 1, 2, 2, 2, 2, 3, 5)))
        struct.pack_into("<I", bimg, 0x6DFC, rng.choice((2, 2, 2, 2, 0, 1, 3)))
        struct.pack_into("<I", bimg, 0x7DEC, rng.choice((0, 0, 1, 3, 2, 1)) | (struct.unpack_from("<I", bimg, 0x7DEC)[0] & ~3 & 0xFFFFFFFF if op == 62 else 0))
        bimg[0x7DE8] = rng.choice((0, 0, 0x10))
        struct.pack_into("<iii", bimg, 0x7E80, rng.choice((0, 0, 0, 1)), rng.choice((0, 1, 5, 9)), rng.choice((1, 2, 6)))
        bimg[0x7DF0] = rng.choice((0, 0, 4, bimg[0x7DF0]))
        bimg[0x7C4C] = rng.choice((0, 0, 1))
        bimg[0x6E0D] = rng.choice((0, 0, 1))
        struct.pack_into("<i", bimg, 0x6E18, rng.choice((0, 1, 2)))
        bimg[0x7C6C] = rng.choice((0, 1))
        struct.pack_into("<i", bimg, 0x7D70, rng.choice((-1, -2, -3, 0, 1, 2, 5)))
        bimg[0x7D78] = rng.choice((0, 0, 1))
        bimg[0x7D79] = rng.randrange(2)
        struct.pack_into("<i", bimg, 0x7DA4, rng.choice((-1, 0, 1, 2, -0x80000000)))
        struct.pack_into("<ii", bimg, 0x7D88, rng.choice((0, 4, 8, 12)), rng.choice((0, 4, 8, 12)))
        bimg[0x7DB6] = rng.choice((0, 1))
        bimg[0x6E0C] = rng.choice((0, 1, 1))
        struct.pack_into("<QQ", bimg, 0x28, rng.choice((0, 0x1000)), rng.choice((0, 0x2000)))
        if op in (62, 65, 66):  # the party (slots 0..4) the escape counts
            for k in range(5):
                o = 0x1A8 + k * ACT
                bimg[o] = 0 if rng.random() < 0.15 else 1
                bimg[o + 0x504] = rng.choice((0, 0, 1))
                struct.pack_into("<I", bimg, o + 0xB4, rng.choice((0, 0, 0, 0x40, 0x80, 0x200, 0x1000, 0x400, bits(0.05))))
                struct.pack_into("<I", bimg, o + 0xB8, rng.choice((0, 0, 0, 2, 0x400, 0x20000, bits(0.05))))
        if op == 62 and rng.random() < 0.5:  # the menu queue's head: an actor ready for the menu
            head = rng.randrange(13)
            k = rng.randrange(5)
            o = 0x1A8 + k * ACT
            struct.pack_into("<ii", bimg, 0x7FE8, head, (head + 1 + rng.randrange(12)) % 13)
            struct.pack_into("<Q", bimg, 0x7FF0 + 8 * head, B + o)
            struct.pack_into("<I", bimg, o + 0xB4, rng.choice((0, 0, 0x40, 0x800)))
            bimg[o + 0xB8] = rng.choice((0, 0, 2))
            struct.pack_into("<i", bimg, o + 0x1B0, rng.choice((0, 0, 1)))
            bimg[o + 0xBE] |= rng.choice((8, 8, 0))
        # Milestone 48: BattleMenuExec runs for real under BattleMain (an open menu's
        # actor, the command, the remembered-command list)
        struct.pack_into("<Q", bimg, 0x6E20, rng.choice((0, B + 0x1A8 + rng.randrange(13) * ACT)))
        struct.pack_into("<i", bimg, 0x6E28, rng.randrange(n_cmd))
        struct.pack_into("<i", bimg, 0x6E80, rng.choice((0, 2)))

    def s32v(v):
        v &= 0xFFFFFFFF
        return v - (1 << 32) if v & 0x80000000 else v

    def obj_positions(op, bimg, objs, a2):
        """Milestone 48: the sprite objects' positions (+0x28 / +0x2c, at or near the
        home spots MovePos / the escape walk aim at), home +0x20, the animating
        byte +0x8e and, for ops 47 / 48 / 53, the +0x64 / +0x68 size."""
        for k in range(13):
            o, b = 0x1A8 + k * ACT, k * OBJ
            if op in (47, 48, 53):
                objs[b + 0x64:b + 0x6C] = struct.pack("<ff", float(a2 & 0xFFFF), float((a2 >> 16) & 0xFFFF))
            if rng.random() < 0.3:
                objs[b + 0x8E] = 1
            if rng.random() < 0.25:
                continue
            hx, hy = struct.unpack_from("<ii", bimg, o + 0x63C)
            slot = struct.unpack_from("<I", bimg, o + 4)[0]
            x = rng.choice((hx, s32v(slot * 12 + 0x178), s32v(slot * 12 + 0x190), 680, 680 + rng.randrange(-13, 14),
                            rng.randrange(-700, 700), hx + rng.randrange(-30, 30)))
            y = rng.choice((hy, hy, rng.randrange(-300, 300)))
            fx = float(x) if rng.random() < 0.9 else float(x) + rng.choice((0.25, -0.75, 0.5))
            objs[b + 0x28:b + 0x34] = struct.pack("<fff", fx, float(y), rng.choice((0.0, 0.0, 3.5)))
            objs[b + 0x20:b + 0x24] = struct.pack("<f", rng.choice((float(y), float(y), float(rng.randrange(-300, 300)))))
            if rng.random() < 0.2:
                objs[b + 0x178:b + 0x1A0] = bytes(rng.getrandbits(8) for _ in range(0x28))

    passive_ids = list(range(1, n_passive))
    exp_levels = None

    def win_state(bimg, roster, party, slots):
        """BattleScaduleWin: the step +0x6e00, the member +0x6e04 / reward +0x6e08 indices,
        the drops, the party actors (+4 the slot, +0x10 / +8 the member), members that can
        level up / gain job levels, the menu list, the language and the menu text."""
        step = rng.choice((0, 0, 0, 1, 1, 1, 2, 2, 3, 3, 3, 4, 5, 5, 100, 101, 101, 102, 102, 103, 103, 103,
                           104, 104, 200, 200, 201, 300, -1, 6, 150, 250, 0x69))
        struct.pack_into("<i", bimg, 0x6E00, step)
        # (+0x6e04 stays an actor index: the original reads any memory with others)
        struct.pack_into("<i", bimg, 0x6E04, rng.choice((0, 0, 1, 2, 3, 4, 5, rng.randrange(0, 9))))
        struct.pack_into("<i", bimg, 0x6E08, rng.choice((0, 0, 0, 1, 2, 3, 5, -1)))
        bimg[0x6E7B] = rng.choice((0, 1, 1))
        bimg[0x7DD4] = rng.choice((0, 0, 4, rng.getrandbits(8)))
        bimg[0x7DE9] = rng.choice((0, 0, 1, rng.getrandbits(8)))
        bimg[0x7DED] = rng.choice((0, 0, 8, rng.getrandbits(8)))
        for o in (0x7DF4, 0xA8):
            struct.pack_into("<I", bimg, o, bits(0.15))
        struct.pack_into("<i", bimg, 0x7DF8, rng.choice((0, 5, 10, 30, -3)))
        struct.pack_into("<i", bimg, 0x6DEC, rng.choice((0, 2)))
        bimg[0x7C6C] = rng.randrange(2)
        struct.pack_into("<iii", bimg, 0x7E04, rng.choice((0, 0, 1, 10, 150, 3000, 90000, -5)),
                         rng.choice((0, 0, 1, 50, 999, -2)), rng.choice((0, 0, 1, 5, 50, 300, 2000, -1)))
        struct.pack_into("<i", bimg, 0x7E2C, rng.choice((0, 0, 1, 3, -1)))
        for k in range(8):
            o = 0x1A8 + k * ACT
            mid = slots[party * 8 + k] if k < 8 and rng.random() < 0.9 else rng.randrange(24)
            if mid < 0 and rng.random() < 0.7:
                mid = rng.randrange(24)
                slots[party * 8 + k] = mid
            mid = mid if mid >= 0 else rng.randrange(24)
            bimg[o] = 0 if rng.random() < 0.12 else 1
            struct.pack_into("<i", bimg, o + 4, k if rng.random() < 0.95 else rng.choice((-1, 9, 3)))
            struct.pack_into("<Q", bimg, o + 8, ROSTER + mid * MEMBER)
            struct.pack_into("<ii", bimg, o + 0x10, mid, 0 if k < 5 else rng.choice((0, 1)))
            if rng.random() < 0.1:
                struct.pack_into("<i", bimg, o + 0x14, 1)
            struct.pack_into("<I", bimg, o + 0xB4, rng.choice((0, 0, 0, 0x400, 0x40, 0x80, bits(0.05))))
            bimg[o + 0xB9] = rng.choice((0, 0, 0, 4, 8))
            struct.pack_into("<I", bimg, o + 0xBC, rng.choice((0, 0x8000, bits(0.1))))
            struct.pack_into("<ii", bimg, o + 0x63C, rng.choice((400, 450, 0, rng.randrange(-500, 900))),
                             rng.choice((100, 150, rng.randrange(-200, 400))))
            m = bytearray(roster[mid])
            if rng.random() < 0.8:  # growth: low level / EXP, a job with job levels to gain
                job = rng.choice((2, 3, 4, 5, 6, 7, 8, 1, 0, 19)) if rng.random() < 0.9 else rng.randrange(n_jobs)
                m[0x34] = job
                m[0x114] = rng.choice((0, 0, 1, 4, 9, 30, 97, 98))
                struct.pack_into("<i", m, 0x38, rng.choice((0, 0, 5, 40, 100, 1000, 9000000)))
                m[0xC4 + job] = rng.choice((0, 0, 1, 2, 5, 19, 20))
                m[0xD8 + job] = rng.choice((5, 10, 20, 20, 0, 1))
                struct.pack_into("<H", m, 0xEC + 2 * job, rng.choice((0, 0, 5, 50, 300, 1500)))
                m[0x30] = rng.choice((mid, 0, rng.randrange(24)))
                m[0x9C:0xAC] = bytes(rng.getrandbits(8) if rng.random() < 0.2 else 0 for _ in range(16))
                m[0x5C:0x7C] = bytes(rng.getrandbits(8) if rng.random() < 0.2 else 0 for _ in range(32))
            roster[mid] = bytes(m)
        lang = rng.choice((0, 0, 5, 1, 2, 3))
        text = rng.choice((b"%s Job LV up!", b"Job level up: %s", b"Job LV up", b"", b"%s", b"%% %s %%"))
        money = (rng.choice((0, 0, 100, 99999990)), rng.choice((0, 7)), rng.choice((0, 3)))
        n = rng.choice((0, 0, 1, 1, 2, 3, 4, 6, 8, -1))
        lst = []
        for _ in range(8):
            ic = rng.choice((1, 1, 2, 2, 2, 3, 3, 0, 4, -1))
            if ic == 1:
                v = rng.choice(passive_ids)
            elif ic == 2:
                v = rng.randrange(1, n_magic)
            else:
                v = rng.choice((1, 1, 0, 2, 5))
            lst.append((v, ic))
        return (lang, text, money, n, lst)

    def wait_state(bimg, k, op):
        """SetChrWaitAnim / SetChrStatusDisp on image actor k: the status words, the
        pose / flag bytes, the wait effect fields, +0x7dec bit 0."""
        o = 0x1A8 + k * ACT
        bimg[o] = 0 if op == 83 and rng.random() < 0.1 else 1
        b4 = rng.choice((0, 0, 0x30, 0x10, 0x400, 0x80, 0x40, 0x1000, 0x800, 0x200, 8, 0x4000, 4, 2, 1, 0x100,
                         0x594F, 0x1EC0, bits(0.08), bits(0.2)))
        if rng.random() < 0.3:
            b4 |= rng.choice((0x400, 0x30, 0x80))
        b8 = rng.choice((0, 0, 0, 2, 0x20000, 0x20000001, 1, 0x100000, 0x800000, 0x1000000, 0x10000000,
                         1 << 29, 0x20002, bits(0.08)))
        struct.pack_into("<II", bimg, o + 0xB4, b4 & 0xFFFFFFFF, b8 & 0xFFFFFFFF)
        bimg[o + 0xBD] = rng.choice((0, 0, 0x80, rng.getrandbits(8)))
        bimg[o + 0xC1] = rng.choice((0, 0, 1))
        bimg[o + 0xC3] = rng.choice((0, 0, 0, 1))
        struct.pack_into("<i", bimg, o + 0x14, rng.choice((0, 0, 1, 1, 2)))
        bimg[o + 0x504] = rng.choice((0, 0, 1))
        for f in (0x628, 0x62A, 0x62B):
            bimg[o + f] = rng.choice((0, 0, 1))
        bimg[o + 0x629] = rng.choice((0, 0, 0, 0, 1))
        struct.pack_into("<i", bimg, o + 0x638, rng.choice((0, 2, 5, 11, 17)))
        struct.pack_into("<Q", bimg, o + 0x188, rng.choice((0, 0, old_efc)))
        struct.pack_into("<iii", bimg, o + 0x190, rng.choice((0, 1, 1, 5, -1)), rng.choice((0, 1, 2, 3)),
                         rng.choice((0, 4)))
        struct.pack_into("<i", bimg, o + 0x17C, rng.choice((0, 7)))
        struct.pack_into("<i", bimg, o + 0x838, rng.choice((0, 3)))
        bimg[0x7DEC] = rng.choice((0, 1, 1, rng.getrandbits(8)))

    def end_state(bimg):
        """BattleScaduleLose / Escape / End / Telepo: the step +0x6e00, the bars
        +0x6e04, the flags they test, the party they move."""
        struct.pack_into("<i", bimg, 0x6E00, rng.choice((0, 0, 0, 1, 1, 2, 2, 3, 4, -1)))
        struct.pack_into("<i", bimg, 0x6E04, rng.choice((0, 4, 112, 116, 120, 200, -8, rng.randrange(-1000, 1000))))
        struct.pack_into("<I", bimg, 0x7DEC, bits(0.1) | rng.choice((0, 0x800)))
        bimg[0x7DD4] = rng.choice((0, 2, rng.getrandbits(8)))
        bimg[0x7DE8] = rng.choice((0, 0x40, rng.getrandbits(8)))
        for o in (0x7DF4, 0x50, 0xA8):
            struct.pack_into("<I", bimg, o, bits(0.15))
        struct.pack_into("<i", bimg, 0x6DEC, rng.choice((0, 2, 5)))
        bimg[0x7C6C] = rng.randrange(2)
        bimg[0x7C4C] = rng.randrange(2)
        for k in range(5):
            o = 0x1A8 + k * ACT
            bimg[o] = 0 if rng.random() < 0.15 else 1
            struct.pack_into("<I", bimg, o + 0xB4, rng.choice((0, 0, 0, 0x40, 0x80, bits(0.05))))
            struct.pack_into("<I", bimg, o + 0xB8, rng.choice((0, 0, 0, 0x400, bits(0.05))))
            struct.pack_into("<i", bimg, o + 0x14, rng.choice((0, 0, 0, 1)))
            bimg[o + 0x628] = rng.randrange(2)

    def menu_state(bimg, roster):
        """BattleMenuExec: the page +0x6e18, the delays, the menu actor +0x6e20 (an
        image actor or null) and its flags, the menu queue, the target choice, the
        disabled-command bytes +0x6f84, the remembered command (+0x6e80 list,
        MEMBER_STATUS +0x494)."""
        struct.pack_into("<i", bimg, 0x6E18, rng.choice((0, 0, 0, 1, 1, 2, 3, 4, 5, 6, -1)))
        struct.pack_into("<i", bimg, 0x6E10, rng.randrange(-5, 100))
        struct.pack_into("<i", bimg, 0x7C68, rng.choice((-1, 0, 1, 5, -0x80000000)))
        struct.pack_into("<i", bimg, 0x6E30, rng.choice((0, 0, 0, 1, 1, 2, 3, -0x80000000)))
        struct.pack_into("<i", bimg, 0x6DFC, rng.choice((2, 2, 2, 2, 2, 1, 3)))
        k = rng.randrange(13)
        o = 0x1A8 + k * ACT
        struct.pack_into("<Q", bimg, 0x6E20, (B + o) if rng.random() < 0.95 else 0)
        struct.pack_into("<I", bimg, o + 0xB4, rng.choice((0, 0, 0, 0, 0x40, 0x800, bits(0.05))))
        struct.pack_into("<I", bimg, o + 0xB8, rng.choice((0, 0, 0, 2, 0x2000000, 0x2000000, bits(0.05))))
        struct.pack_into("<i", bimg, o + 0x1B0, rng.choice((0, 0, 0, 0, 1, -1)))
        bimg[o + 0xBE] = rng.choice((8, 8, 8, 8, 0, rng.getrandbits(8)))
        struct.pack_into("<i", bimg, o + 0x478, rng.choice((0, 0, 1, 2)))
        bimg[0x6E34] = rng.choice((0, 1, 1))
        head = rng.randrange(13)
        tail = rng.choice((head, (head + 1 + rng.randrange(12)) % 13, (head + 1 + rng.randrange(12)) % 13))
        struct.pack_into("<ii", bimg, 0x7FE8, head, tail)
        for j in range(13):
            q = rng.randrange(13)
            struct.pack_into("<Q", bimg, 0x7FF0 + 8 * j, (B + 0x1A8 + q * ACT) if rng.random() < 0.7 else 0)
            if rng.random() < 0.5:
                qo = 0x1A8 + q * ACT
                struct.pack_into("<I", bimg, qo + 0xB4, rng.choice((0, 0, 0x40, 0x800)))
                bimg[qo + 0xBE] |= rng.choice((8, 8, 0))
        bimg[0x7C4C] = rng.choice((0, 1))
        bimg[0x6E0D] = rng.choice((1, 1, 0))
        struct.pack_into("<i", bimg, 0x6E28, rng.choice(cmd_x10) if rng.random() < 0.3 else rng.randrange(n_cmd))
        for j in range(n_cmd):
            bimg[0x6F84 + j] = rng.choice((1, 1, 1, 0))
        for off in (0x7C54, 0x7C58, 0x7C5C):
            struct.pack_into("<i", bimg, off, rng.choice((-1, 0, 1, 2, 9, 11, 3, -5)))
        struct.pack_into("<Q", bimg, 0x7C60, rng.choice((0, B + 0x1A8 + rng.randrange(13) * ACT)))
        bimg[0x6E35] = 1 if rng.random() < 0.15 else 0  # auto-battle (Milestone 49: SetAutoModeCommand real)
        bimg[0x6E2D] = rng.randrange(2)
        n = rng.choice((0, 1, 3, 3, 6, 6, -1))
        vals = [rng.randrange(1, 20) for _ in range(8)]
        struct.pack_into("<i8i", bimg, 0x6E80, n, *vals)
        m = bytearray(roster[k])
        struct.pack_into("<h", m, 0x494, rng.choice((0, -1, vals[0], vals[0], vals[rng.randrange(8)], rng.randrange(1, 20), 0x7FFF)))
        roster[k] = bytes(m)

    def cmd_lists(bimg, roster, set494=True):
        """Milestone 49: every image actor's command list (+0x2b4, -1 terminated, count
        +0x2b0), its usable bytes +0x3b4, hands +0x164 / +0x168 and the member's
        remembered command (MEMBER_STATUS +0x494..+0x4bd)."""
        for k in range(13):
            o = 0x1A8 + k * ACT
            n = rng.choice((0, 1, 2, 3, 4, 5, 6, 8))
            ids = [rng.randrange(n_cmd) for _ in range(n)] + [-1] * (64 - n)
            struct.pack_into("<64i", bimg, o + 0x2B4, *ids)
            struct.pack_into("<i", bimg, o + 0x2B0, n if rng.random() < 0.9 else rng.randrange(0, 9))
            for j in range(64):
                bimg[o + 0x3B4 + j] = 1 if rng.random() < 0.6 else 0
            bimg[o + 0xBA] = rng.choice((0, 0, 2, 8, 10, rng.getrandbits(8)))
            struct.pack_into("<i", bimg, o + 0x1FC, rng.choice((0, 1, 2, 3, 5)))
            struct.pack_into("<ii", bimg, o + 0x164, rng.choice(weapons + weapons + [0, -1, 0x280, 0x2FF]),
                             rng.choice(weapons + [0, 0, 0x290]))
            struct.pack_into("<i", bimg, o + 0x478, rng.choice((0, 0, 1, 2)))
            struct.pack_into("<i", bimg, o + 0x38, rng.choice((0, 3, 10, 50, 999)))
            for j in range(4):  # the chosen targets: none or image actors
                struct.pack_into("<Q", bimg, o + 0x4A0 + 8 * j, rng.choice((0, B + 0x1A8 + rng.randrange(13) * ACT)))
            if rng.random() < 0.3:
                struct.pack_into("<I", bimg, o + 0xB4, rng.choice((0, 8, 0x20, 0x28, bits(0.1))))
        for k in range(13):
            m = bytearray(roster[k])
            mo = 0x1A8 + k * ACT
            own = [x for x in struct.unpack_from("<%dh" % 8, m, 0x414) if 1 <= x < n_cmd]
            kind = rng.random()
            pool = cmd_magic if kind < 0.35 else cmd_item if kind < 0.6 else cmd_plain
            c = rng.choice(pool) if pool and rng.random() < 0.7 else rng.choice(own) if own else rng.randrange(n_cmd)
            if rng.random() < 0.08:
                c = -1
            if set494:
                struct.pack_into("<h", m, 0x494, c)
                if 1 <= c and rng.random() < 0.75:  # one of the member's own commands (SetBtlPlayerAbility)
                    n412 = struct.unpack_from("<h", m, 0x412)[0]
                    n412 = n412 if 1 <= n412 <= 8 else 4
                    struct.pack_into("<h", m, 0x414 + 2 * rng.randrange(n412), c)
                    struct.pack_into("<h", m, 0x412, n412)
            else:
                c = struct.unpack_from("<h", m, 0x494)[0]
                c = c if 0 <= c < n_cmd else -1
            if c >= 0 and rng.random() < 0.7:  # the command in the actor's own list
                ids = list(struct.unpack_from("<64i", bimg, mo + 0x2B4))
                n = max(1, struct.unpack_from("<i", bimg, mo + 0x2B0)[0]) if rng.random() < 0.8 else 1
                n = min(n, 8)
                ids[rng.randrange(n)] = c
                for j in range(n):
                    if ids[j] < 0:
                        ids[j] = rng.randrange(n_cmd)
                struct.pack_into("<64i", bimg, mo + 0x2B4, *ids)
                struct.pack_into("<i", bimg, mo + 0x2B0, n)
                bimg[mo + 0x3B4 + c] = 1
            cnt = rng.choice((0, 1, 1, 2, 3, 4))
            struct.pack_into("<ii", m, 0x498, rng.randrange(-2, 5), cnt)
            spell = c in cmd_magic
            item = c in cmd_item
            who = m[0x30] if m[0x30] < 24 else k
            m[0x30] = who
            for j in range(4):
                if spell:
                    v = rng.choice((rng.randrange(1, n_magic), rng.randrange(1, 64), rng.choice(spell_t0), rng.choice(spell_lo),
                                    0, -3)) if rng.random() < 0.95 else 0
                elif item:
                    v = rng.choice(weapons + others) if rng.random() < 0.9 else rng.choice((0, 0x280, 0x7FF))
                else:
                    v = rng.randrange(-2, 60)
                struct.pack_into("<h", m, 0x4A0 + 2 * j, v)
                if spell and v >= 1 and rng.random() < 0.7:  # learned (IsUseMagic: roster[who] +0x2b4 bit)
                    rm = bytearray(roster[who]) if who != k else m
                    rm[0x2B4 + v // 8] |= 1 << (v & 7)
                    if who != k:
                        roster[who] = bytes(rm)
                m[0x4A8 + j] = rng.choice((0, 0, 1))
                if item and v >= 0x280:  # (GetItemData null: the hands test, never the bag read)
                    m[0x4A8 + j] = 1
                if item and 0 <= v < 0x280:
                    bag_ids.append(v)
                if item and m[0x4A8 + j] and rng.random() < 0.5:
                    struct.pack_into("<h", m, 0x4E + 2 * rng.randrange(2), v)
                struct.pack_into("<h", m, 0x4AC + 2 * j, rng.choice((0, 1, 4, 4, 5, 8, 9, 11, 2, 12, -1)))
                struct.pack_into("<h", m, 0x4B4 + 2 * j, rng.choice((rng.randrange(13), rng.randrange(13), -1, 13, 0x7FFF)))
                struct.pack_into("<h", m, 0x4BC + 2 * j, rng.randrange(-1, 6))
            for o in (0x190, 0x154, 0x194):
                struct.pack_into("<i", m, o, rng.choice((0, 0, 10, 50, 100, 150, -120, 300)))
            roster[k] = bytes(m)

    def wins_state(wins, roster, bimg):
        """Milestone 49: window 0's command item list and windows 3..5's target lists."""
        wins[:] = win_tmpl
        for w, lo in WLIST.items():
            struct.pack_into("<i", wins, 0x120 * w + 0xC0, rng.choice((0, 1, 1, 2, 3, 5)) if w else rng.choice((0, 1, 1, 7)))
            # Milestone 53: the list pointer at +0xc8 (a "<iQ" pack had put it at +0xc4, so every
            # list read went through a null +0xc8 before)
            struct.pack_into("<Q", wins, 0x120 * w + 0xC8, win_base + lo)
            for j in range(16 if w == 0 else 5):
                struct.pack_into("<IIiI", wins, lo + 0x18 * j, rng.getrandbits(32), rng.getrandbits(32),
                                 rng.choice((rng.randrange(-1, 6), rng.randrange(-1, 6), rng.getrandbits(31))), 0)

    bag_ids = []
    spell_t0 = [i for i in range(1, n_magic) if recs[i][0x18] not in (1, 2)]  # SetAutoModeCommand's 0x38b808
    spell_lo = [i for i in range(1, n_magic) if recs[i][0x18] in (1, 2) and recs[i][0x10] < 0x11]

    def items_state():
        pool = weapons + others
        out = [(rng.choice(bag_ids) if bag_ids and rng.random() < 0.7 else rng.choice(pool),
                rng.choice((0, 1, 1, 5, 99, -1))) for _ in range(8)]
        del bag_ids[:]
        return out

    if os.environ.get("EMU_OPS"):  # debugging: only these ops
        keep = {int(x) for x in os.environ["EMU_OPS"].split(",")}
        ops = [o for o in ops if o in keep]
    keep50 = {int(x) for x in os.environ["EMU_OPS"].split(",")} if os.environ.get("EMU_OPS") else None
    sched = []
    for _ in range(n_cases):
        if rng50.random() < 0.12:
            o50 = rng50.choice(ops50)
            if keep50 is None or o50 in keep50:
                sched.append((o50, rng50.getrandbits(64)))
        if rng51.random() < 0.15:
            o51 = rng51.choice(m51.OPS51)
            if keep50 is None or o51 in keep50:
                sched.append((o51, rng51.getrandbits(64)))
        if rng52.random() < 0.15:
            o52 = rng52.choice(m52.OPS52)
            if keep50 is None or o52 in keep50:
                sched.append((o52, rng52.getrandbits(64)))
        if rng53.random() < 0.12:
            o53 = rng53.choice(m53.OPS53)
            if keep50 is None or o53 in keep50:
                sched.append((o53, rng53.getrandbits(64)))
        if rng54.random() < 0.12:
            o54 = rng54.choice(m54.OPS54)
            if keep50 is None or o54 in keep50:
                sched.append((o54, rng54.getrandbits(64)))
        if rng55.random() < 0.15:
            o55 = rng55.choice(m55.OPS55)
            if keep50 is None or o55 in keep50:
                sched.append((o55, rng55.getrandbits(64)))
        if rng63.random() < 0.12:
            o63 = rng63.choice(m63.OPS63)
            if keep50 is None or o63 in keep50:
                sched.append((o63, rng63.getrandbits(64)))
        if ops:
            sched.append((0, 0))
    cases = []
    # (Milestone 54: the cases stream to the file as they are made: holding them all in one
    # bytearray as well as in `cases` ran the 40000-case run out of memory)
    cin, cout = os.path.join(td, "cases.bin"), os.path.join(td, "out.bin")
    blob = open(cin, "wb")
    ext54, off54 = {}, [0]
    off55 = [0]
    for op50, seed50 in sched:
        if op50:
            saved50 = rng.getstate()
            rng.seed(seed50)
            op = op50
        else:
            op = rng.choice(ops)
        a3 = a4 = a5 = 0
        slots_here = party_slots
        mover = (-1, bytes(0x58))
        roster = [member(k) for k in range(24)]
        a1, a2 = 0, rng.choice((0, 0, 1, 2))
        act = bytearray(ACT)
        for o in range(0, ACT, 4):
            if rng.random() < 0.08:
                struct.pack_into("<I", act, o, rng.getrandbits(32))
        idx = rng.randrange(24)
        side = 1 if op == 2 and rng.random() < 0.3 else 0
        struct.pack_into("<i", act, 0x4, rng.randrange(5))
        struct.pack_into("<ii", act, 0x10, rng.randrange(n_mon) if side else idx, side)
        struct.pack_into("<Q", act, 0x8, ROSTER + idx * MEMBER if rng.random() < 0.9 else ROSTER + rng.randrange(24) * MEMBER)
        struct.pack_into("<i", act, 0x68, rng.choice((0, 1, 10, 30, 99, 255, -5)))
        struct.pack_into("<I", act, 0xB8, rng.choice((0, 0x4000000, rng.getrandbits(32))))
        struct.pack_into("<I", act, 0xC0, rng.choice((0, 4, rng.getrandbits(32))))
        struct.pack_into("<i", act, 0x208, rng.choice((0, 50, 100, 150, -20)))
        struct.pack_into("<i", act, 0x250, rng.choice((0, 50, 100, 200)))
        struct.pack_into("<i", act, 0xC8, rng.randrange(-20000, 20000))
        if op == 5:  # SetBtlPlayerParam runs on a fresh BTLACT (BTLACT::Init): only the slot +4 is set
            act = bytearray(ACT)
            struct.pack_into("<i", act, 0x4, rng.randrange(5))
        if op in (1, 5):
            a1 = idx
        elif op == 4:
            a1 = rng.choice((rng.randrange(-200, 200), rng.randrange(-120000, 120000), 9999, -9999, 0))
        elif op == 6:
            a1 = rng.choice((rng.randrange(-300, 400), 100, 99, -0x80000000, 0x7FFFFFFF))
        act2 = bytearray(rng.getrandbits(8) if rng.random() < 0.02 else 0 for _ in range(ACT))
        objs = bytearray(13 * OBJ)
        if op in (7, 8):
            s_side = rng.choice((0, 0, 1, 1, 2)) if rng.random() < 0.97 else 0
            d_side = rng.choice((0, 1, 1)) if s_side != 1 else rng.choice((0, 0, 1))
            act = battler(s_side, idx)
            act2 = battler(d_side, rng.randrange(24))
            if rng.random() < 0.1:  # a target absorbing the weapon element (negative element point)
                el = 1 << rng.randrange(9)
                struct.pack_into("<II", act, 0xAC, el, 0)
                struct.pack_into("<I", act2, 0x7C, el)
                struct.pack_into("<i", act2, 0x148, rng.choice((100, 50, 0, 150)))
            sc0 = struct.unpack_from("<I", act, 0xC0)[0]
            if rng.random() < 0.15:  # the HP-drain passive (MEMBER_STATUS +0x144)
                sc0 |= 0x8000
                m = bytearray(roster[idx])
                struct.pack_into("<i", m, 0x144, rng.choice((10, 50, 100)))
                roster[idx] = bytes(m)
            if rng.random() < 0.08:  # the MP form, sometimes with a swap
                sc0 |= 0x20 | (0x80 if rng.random() < 0.5 else 0)
            if rng.random() < 0.04:  # no damage roll, the cuts skipped
                sc0 |= 1 << 25
                act[0xB9] |= 0x40
            if rng.random() < 0.08:  # the weapon's added status (Rand(99) < +0x90)
                sc0 |= 0x1000
                struct.pack_into("<I", act, 0x8C, bits(0.15))
                struct.pack_into("<i", act, 0x90, rng.choice((50, 99)))
                for o in (0xA4, 0x94):
                    struct.pack_into("<I", act2, o, 0)
                struct.pack_into("<I", act2, 0xB4, struct.unpack_from("<I", act2, 0xB4)[0] & ~0xC0 & 0xFFFFFFFF)
                struct.pack_into("<I", act2, 0xB8, struct.unpack_from("<I", act2, 0xB8)[0] & ~0xC00 & 0xFFFFFFFF)
            struct.pack_into("<I", act, 0xC0, sc0)
            if op == 7:
                a1 = 1 if rng.random() < 0.1 else 0
            else:
                a1 = rng.choice((100, 100, 0, 50, 150, -20))
        elif op in (15, 16):
            a1 = rng.randrange(24) if rng.random() < 0.9 else -1
            a3 = rng.choice((9999, 999, 0, -50, 30, rng.randrange(-20000, 20000)))
            a4 = rng.randrange(2)
        elif op == 17:
            a1 = -1 if rng.random() < 0.4 else rng.choice((rng.randrange(24), 30))
        elif op in (20, 21, 22, 23):  # a caster and a target
            reflect = False
            s_side = rng.choice((0, 0, 1))
            act = battler(s_side, idx)
            act2 = battler(rng.choice((0, 1, 1)), rng.randrange(24))
            mid = rng.randrange(1, n_magic)
            if rng.random() < 0.15:  # a magic with statuses / status forms / a recover kind
                mid = rng.choice(status_magic) if status_magic else mid
            if rng.random() < 0.5:  # a synthetic record over this magic, covering every form
                mrec = bytearray(recs[mid])
                mrec[0x10] = rng.randrange(0, 14)
                mrec[0x19] = rng.randrange(256)
                struct.pack_into("<hhhhhh", mrec, 0x22, rng.randrange(0, 7), rng.randrange(0, 6), rng.randrange(0, 4),
                                 rng.randrange(0, 10), rng.choice((0, 1, 10, 50, 120, 300, -5)), rng.choice((0, 1, 2, 4, 150, -3)))
                struct.pack_into("<hh", mrec, 0x32, rng.choice((0, 3, 10, 99, -4)), rng.randrange(0, 7))
                struct.pack_into("<I", mrec, 0x38, bits(0.12) & 0x3FFFF if rng.random() < 0.6 else 0)
                mrec[0x3D] = 1 << rng.randrange(8) if rng.random() < 0.6 else 0
                mrec[0x3E] = rng.randrange(0, 5)
                struct.pack_into("<HH", mrec, 0x40, bits(0.15) & 0xFFFF, bits(0.2) & 0xFFFF)
                struct.pack_into("<H", mrec, 0x56, bits(0.2) & 0xFFFF)
                if rng.random() < 0.2:  # the random-status form with every bit, so each pick comes up
                    mrec[0x3E] = 3
                    struct.pack_into("<H", mrec, 0x40, 0xFFFF)
                if rng.random() < 0.15:  # the reflect form: +0x42 bit 9, a magic action, target +0xc2 bit 4
                    struct.pack_into("<H", mrec, 0x42, struct.unpack_from("<H", mrec, 0x42)[0] | 0x200)
                    reflect = True
                mover = (mid, bytes(mrec))
            struct.pack_into("<i", act, 0x46C, mid)
            struct.pack_into("<i", act, 0x468, rng.choice((0, 0, 1, 2)))
            struct.pack_into("<i", act, 0x470, rng.choice(weapons + [1, 2, 3]))
            struct.pack_into("<i", act, 0x174, rng.choice((-1, -1, 0, 1)))
            if op == 23 and rng.random() < 0.1:  # status 0 against a +0x94 bit 13 party target (refused)
                mrec = bytearray(mover[1] if mover[0] >= 0 else recs[mid])
                struct.pack_into("<I", mrec, 0x38, struct.unpack_from("<I", mrec, 0x38)[0] | 1)
                struct.pack_into("<H", mrec, 0x42, struct.unpack_from("<H", mrec, 0x42)[0] & ~0x200 & 0xFFFF)
                mover = (mid, bytes(mrec))
                struct.pack_into("<i", act2, 0x14, 0)
                struct.pack_into("<I", act2, 0x94, struct.unpack_from("<I", act2, 0x94)[0] | 0x2000)
                struct.pack_into("<I", act2, 0x98, struct.unpack_from("<I", act2, 0x98)[0] & ~1 & 0xFFFFFFFF)
            if reflect:
                struct.pack_into("<i", act, 0x468, 1)
                struct.pack_into("<I", act2, 0xC0, struct.unpack_from("<I", act2, 0xC0)[0] | 0x100000)
            struct.pack_into("<i", act2, 0x60, rng.randrange(0, 300))
            struct.pack_into("<I", act2, 0x98, bits(0.1) & 0x3FFFF if rng.random() < 0.5 else 0)
            if rng.random() < 0.2:  # +0x94 bit 13: resists status 0
                struct.pack_into("<I", act2, 0x94, struct.unpack_from("<I", act2, 0x94)[0] | 0x2000)
            for b in (act, act2):
                struct.pack_into("<Q", b, 0x188, held(b))
                struct.pack_into("<ii", b, 0x14C, rng.choice((0x20, 0x20, 0x10, 0x40, 0x65)), rng.choice((100, 100, 50, 200)))
                b[0x632] = 0
            m = bytearray(roster[idx])
            struct.pack_into("<i", m, 0x198, rng.choice((0, 0, 20, 150, -150)))
            roster[idx] = bytes(m)
            a1 = mid
        elif op in (25, 26, 27, 28, 30, 31, 32, 33, 34, 35, 37):  # one actor with statuses and counters
            act = battler(rng.choice((0, 1)), idx)
            struct.pack_into("<Q", act, 0x188, held(act))
            mx = rng.choice((1, 16, 300, 9999))
            struct.pack_into("<ii", act, 0x2C, mx, rng.randrange(0, mx + 1))
            struct.pack_into("<I", act, 0xB4, rng.choice((0, 0x80, 0x40, 0xC0, 0x600, 0x1000, 0x800, 0x30, 0x400, 0x200,
                                                          bits(0.15))))
            struct.pack_into("<I", act, 0xDC, rng.choice((0xFFFFFFFF, 0x80, 0x40, bits(0.3))))
            struct.pack_into("<I", act, 0xB8, bits(0.12) | rng.choice((0, 0x200000, 0x800000, 0x3140000, 0x10000000, 1, 4, 0x80, 0x40)))
            struct.pack_into("<I", act, 0xBC, bits(0.08) | rng.choice((0, 0x80000000, 0x1000000)))
            struct.pack_into("<I", act, 0xC0, bits(0.1) | rng.choice((0, 4, 8, 0x10, 0x1C, 0x100, 0x100000)))
            struct.pack_into("<I", act, 0x98, bits(0.05) & 0x3FFFF)
            for o in (0x138, 0x140, 0x144, 0x14C):
                struct.pack_into("<i", act, o, rng.choice((8, 0x18, 0x20, 0x28, 0x30)))
            for o in (0x1B0, 0x1B4, 0x1B8, 0x1BC, 0x1C0, 0x1E0, 0x1E4, 0x1E8, 0x1F0, 0x204, 0x20C, 0x214, 0x238, 0x23C):
                struct.pack_into("<i", act, o, rng.choice((0, 1, 2, 5, 100, 5000, -0x80000000)))
            struct.pack_into("<i", act, 0x13C, rng.choice((100, 100, 50, 200)))
            act[0x504] = rng.randrange(2)
            a1 = rng.choice(list(range(18)) + [18, 40, -1]) if op == 25 else 0
            if op == 33:
                a1 = rng.randrange(2)
                struct.pack_into("<i", act, 0x18, rng.choice((-1, 0, 3, 7)))
                act[0x62F] = 1 if rng.random() < 0.05 else 0
                act[0x628] = rng.randrange(2)
                struct.pack_into("<i", act, 0xA4, rng.choice((0, 4, 6)))
                struct.pack_into("<I", act, 0xBC, struct.unpack_from("<I", act, 0xBC)[0] |
                                 rng.choice((0, 0x10000, 0x20000, 0x40000)))
                struct.pack_into("<i", act, 0x10, rng.randrange(n_mon) if struct.unpack_from("<i", act, 0x14)[0] else idx)
            if op in (32, 33):
                struct.pack_into("<i", act, 0x608, rng.choice((0, 1, 2, -1)))
            if op == 35:
                a1 = rng.choice(list(range(18)) + [-1, 18, 30])
                tick_fields(act)
            if op == 37:
                struct.pack_into("<I", act, 0xB4, rng.choice((0, 0x200, 0x400, 0x600, bits(0.1))))
                struct.pack_into("<i", act, 0x18, rng.choice((-1, 0, 4)))
            if op == 30:
                a1 = rng.choice((5, 5, 1, 20, -3))
                struct.pack_into("<i", act, 0x1F8, rng.choice((0, 10, 14, 15, 19, 20)))
            struct.pack_into("<I", act, 0x9C, bits(0.05) & 0x3FFFF if rng.random() < 0.3 else 0)
            a3 = rng.choice((0, 1, 3, 10, 99, 200, -5))
        elif op in (24, 29):
            a1 = rng.randrange(13)
        elif op == 18:  # an actor with pending changes
            act = battler(rng.choice((0, 1, 1, 2)), idx)
            struct.pack_into("<Q", act, 0x188, held(act))
            mx = rng.choice((1, 40, 300, 9999))
            struct.pack_into("<iii", act, 0x2C, mx, rng.choice((0, 1, mx, rng.randrange(0, mx + 1))), mx // 8)
            struct.pack_into("<ii", act, 0x34, rng.choice((0, 30, 999)), rng.randrange(0, 1000))
            for o in (0xC8, 0xCC, 0xD0, 0xD4):
                struct.pack_into("<i", act, o, rng.choice((0, 0, rng.randrange(-500, 500), -mx - 5, mx)))
            for o in (0xD8, 0xDC, 0xE0, 0xE4, 0xE8, 0x9C):
                struct.pack_into("<I", act, o, bits(0.06) if rng.random() < 0.4 else 0)
            for k in range(18):
                struct.pack_into("<i", act, 0xEC + 4 * k, rng.randrange(0, 30))
            struct.pack_into("<I", act, 0xB4, rng.choice((0, 0, 0x80, 0x40, 0xC0, 0x30, bits(0.05))))
            struct.pack_into("<I", act, 0xBC, bits(0.06) | rng.choice((0, 0, 0x1000, 0x4000, 0x10000)))
            act[0x504] = rng.randrange(2)
            act[0x506] = rng.randrange(2)
            act[0x632] = 1 if rng.random() < 0.1 else 0
            struct.pack_into("<i", act, 0x634, rng.randrange(-5, 500))
            struct.pack_into("<i", act, 0x134, rng.choice((0, 0, -1, rng.randrange(1, n_magic))))
            struct.pack_into("<i", act, 0x228, rng.choice((0, 1, 2, 5, -0x80000000)))
            if rng.random() < 0.15:  # stone cured by the hit (ClsStatus): the revival / model-restore path
                act[0] = 1
                struct.pack_into("<i", act, 0x14, 0)
                struct.pack_into("<I", act, 0xB4, 0x40)
                struct.pack_into("<I", act, 0xD8, 0x40)
                struct.pack_into("<I", act, 0xBC, struct.unpack_from("<I", act, 0xBC)[0] | 0x4000)
        elif op == 14:
            act = battler(rng.choice((0, 0, 0, 1)), idx)
            a1 = rng.choice((-1, -1, 0, 1, 2, 5))
            if rng.random() < 0.3:
                struct.pack_into("<I", act, 0xC0, struct.unpack_from("<I", act, 0xC0)[0] | 0x8000 | 0x30000)
            if rng.random() < 0.3:  # an item with the +0x26 bit 11 / 12 flags in a hand
                flagged = [i for i in range(1, 0x280) if struct.unpack("<H", e.uc.mem_read(G + 0x25380 + i * 0x60 + 0x26, 2))[0] & 0x1800]
                if flagged:
                    struct.pack_into("<i", act, 0x164 + 4 * rng.randrange(2), rng.choice(flagged))
                    struct.pack_into("<ii", act, 0x16C, rng.randrange(1, 16), rng.randrange(1, 16))
        elif op in (11, 13):
            struct.pack_into("<Q", act, 0x188, held(act))
            if op == 11:
                a1 = rng.choice((10, 10, 1, 2, 3, 7, 0))
                a3 = rng.randrange(2)
                struct.pack_into("<i", act, 0x4, rng.randrange(13))
                act[0] = 1
                struct.pack_into("<ii", act, 0x10, idx, 0 if rng.random() < 0.8 else 1)
                if counter_items and rng.random() < 0.5:  # equipment with flag 0x8000 (CheckEquipFlag)
                    m = bytearray(roster[idx])
                    struct.pack_into("<h", m, 0x4E + 2 * rng.randrange(5), rng.choice(counter_items))
                    roster[idx] = bytes(m)
                hands = rng.choice((1, 2, 3, 4, 32))
                struct.pack_into("<iiiiii", act, 0x15C, rng.randrange(2), hands, rng.choice(weapons + [0]),
                                 rng.choice(weapons + [0]), rng.randrange(16), rng.randrange(16))
        elif op == 10:
            a1 = rng.randrange(n_mon)
            a3, a4, a5 = rng.randrange(-50, 300), rng.randrange(-50, 300), rng.randrange(4)
            if a1 % 4 == 0 and parts_mon and a5 & 1:  # a multi-part monster placed dead (+0x628; no rng draw)
                a1 = parts_mon[a1 % len(parts_mon)]
        bimg = bytearray(BSIZE)
        struct.pack_into("<ii", bimg, 0x7DE0, rng.choice((1, 4, 8, 20)), 0)
        struct.pack_into("<i", bimg, 0x7E8C, rng.choice((1, 10, 60, 256, 1000)))
        bimg[0x7DF2] = rng.randrange(4)
        struct.pack_into("<i", bimg, 0x7E00, rng.randrange(8))
        for o in range(0x11C, 0x1E0, 4):  # the side parameter percentages
            if rng.random() < 0.15:
                struct.pack_into("<i", bimg, o, rng.choice((-50, 10, 25, 100)))
        if rng.random() < 0.1:  # the battle-wide element boost
            struct.pack_into("<iii", bimg, 0x154, bits(0.2, 0x1FF), rng.choice((50, 150, 200)), 1)
        efc_list = []
        party = rng.randrange(3)  # GameClass+0x21424: the game uses parties 0..2
        slots = [rng.randrange(24) if rng.random() < 0.6 else -1 for _ in range(24)]
        if op in (15, 16, 17):  # HP / MP / condition worth recovering
            for k in range(24):
                m = bytearray(roster[k])
                mx = rng.choice((0, 1, 50, 400, 9999))
                struct.pack_into("<iiI", m, 0x118, rng.choice((0, 0, 1, mx, rng.randrange(0, mx + 2))),
                                 rng.randrange(0, 1000), rng.choice((0, 0x80, 0x40, 0xC0, 0x2000, bits(0.15))))
                struct.pack_into("<ii", m, 0x1F0, mx, rng.choice((0, 30, 999, 5000)))
                roster[k] = bytes(m)
        if op == 11:  # the action queue: some taken slots, sometimes full
            struct.pack_into("<ii", bimg, 0x8130, rng.randrange(-3, 50), rng.randrange(0, 13))
            full = rng.random() < 0.1
            for k in range(13):
                v = rng.randrange(13) if (full or rng.random() < 0.4) else -1
                struct.pack_into("<i", bimg, 0x8138 + 4 * k, v)
            if rng.random() < 0.5:  # n other actors queued, then free slots (or the actor itself at n)
                n = rng.randrange(14)
                for k in range(13):
                    struct.pack_into("<i", bimg, 0x8138 + 4 * k, 100 + k if k < n else -1)
                if n < 13 and rng.random() < 0.6:
                    struct.pack_into("<i", bimg, 0x8138 + 4 * n, struct.unpack_from("<i", act, 4)[0])
            struct.pack_into("<I", bimg, 0x7DF0, bits(0.2))
            struct.pack_into("<I", bimg, 0x7DF4, bits(0.2))
        if op in (20, 21, 22, 23):  # the target list (+0x7f08 / +0x7f10) and its actors
            n_t = rng.choice((0, 1, 1, 2, 3, 4))
            struct.pack_into("<i", bimg, 0x7F08, n_t)
            for k in range(n_t):
                slot = rng.randrange(13)
                o = 0x1A8 + slot * ACT
                bimg[o] = 1
                struct.pack_into("<II", bimg, o + 0xB4, rng.choice((0, 0, 0x80, 0x40, bits(0.05))),
                                 rng.choice((0, 0, 0x400, bits(0.05))))
                struct.pack_into("<Q", bimg, 0x7F10 + 8 * k, 0 if rng.random() < 0.1 else B + o)
            struct.pack_into("<i", bimg, 0x11C, rng.choice((0, 0, 10, -20)))
        if op in (38, 39, 42, 62):  # thirteen actors with ATB / queue / status state
            for k in range(13):
                o = 0x1A8 + k * ACT
                a = bytearray(bimg[o:o + ACT])
                a[0] = 0 if rng.random() < 0.15 else 1
                struct.pack_into("<ii", a, 0x4, k, 0)
                struct.pack_into("<i", a, 0x14, 0 if k < 5 else 1)
                struct.pack_into("<i", a, 0x18, rng.choice((-1, 0, 2)))
                tick_fields(a)
                if rng.random() < 0.6:  # mostly quiet actors, so the ATB part runs
                    for f in (0xB4, 0xB8):
                        struct.pack_into("<I", a, f, 0 if rng.random() < 0.7 else bits(0.04))
                    for f in (0x1B0, 0x1D8, 0x1F4):
                        struct.pack_into("<i", a, f, rng.choice((0, 50)))
                bc = rng.choice((0, 0, 0x80000, 0x100000, 0x200000, 0x200000 | 0x20000000, 0x10000000)) | (bits(0.03) & ~0x00F80000)
                struct.pack_into("<I", a, 0xBC, bc & 0xFFFFFFFF)
                struct.pack_into("<iiii", a, 0x408, rng.randrange(0, 3000), rng.choice((1, 500, 2000, 4000)),
                                 rng.randrange(0, 300), rng.choice((1, 100, 400)))
                struct.pack_into("<i", a, 0x138, rng.choice((100, 100, 50, 200, 0)))
                for f in range(0x474, 0x4D4, 4):
                    struct.pack_into("<I", a, f, rng.getrandbits(32) if rng.random() < 0.5 else 0)
                struct.pack_into("<Q", a, 0x4F0, 0 if rng.random() < 0.7 else B + 0x1A8 + rng.randrange(13) * ACT)
                a[0x1A4] = rng.choice((0, 1))
                a[0x504] = rng.randrange(2)
                bimg[o:o + ACT] = a
            struct.pack_into("<I", bimg, 0x7DEC, rng.choice((0, 1, 1, 0x4000, bits(0.1))))
            bimg[0x7DE8] = rng.choice((0, 0x10))
            bimg[0x6E0D] = rng.randrange(2)
            bimg[0x7C4C] = rng.choice((0, 0, 1))
            struct.pack_into("<i", bimg, 0x6E18, rng.choice((0, 1, 2)))
            bimg[0x8B8C] = rng.choice((1, 1, 0))
            for k in range(13):
                bimg[0x8B8D + k] = rng.choice((1, 1, 0))
            struct.pack_into("<i", bimg, 0x8BC0, rng.choice((0, 0, 1, 3)))
            for side in range(2):
                struct.pack_into("<i", bimg, 0x130 + side * 0x18, rng.choice((0, 0, 50, -30)))
            struct.pack_into("<I", bimg, 0x7DF0, bits(0.1) & ~1 & 0xFFFFFFFF)
            efc_list = [rng.choice((-1, -1, -1, 0, 1)) for _ in range(60)]
            a3 = rng.choice((0, 0, 1))
            if rng.random() < 0.2:  # the first actors absent: the turn script's actor search goes on
                struct.pack_into("<i", bimg, 0x8BC0, rng.choice((1, 3)))
                bimg[0x8B8C] = 1
                for k in range(rng.randrange(13)):
                    bimg[0x1A8 + k * ACT] = 0
            if rng.random() < 0.25:  # a confused / berserk enemy at the command queue's head
                k = rng.randrange(5, 13)
                o = 0x1A8 + k * ACT
                bimg[o] = 1
                struct.pack_into("<I", bimg, o + 0xB4, rng.choice((0x200, 0x400, 0x600)))
                struct.pack_into("<I", bimg, o + 0xB8, 0)
                struct.pack_into("<i", bimg, o + 0x1B0, 0)
                struct.pack_into("<I", bimg, o + 0xBC, 0x200000)
                head = rng.randrange(13)
                struct.pack_into("<ii", bimg, 0x8058, head, (head + 1) % 13)
                struct.pack_into("<Q", bimg, 0x8060 + 8 * head, B + o)
            slots_here = rng.choice((5, 5, 1, 3))
        if op == 36:  # thirteen actors with status counters
            for k in range(13):
                o = 0x1A8 + k * ACT
                a = bytearray(bimg[o:o + ACT])
                a[0] = 0 if rng.random() < 0.1 else 1
                struct.pack_into("<ii", a, 0x4, k, 0)
                struct.pack_into("<i", a, 0x14, 0 if k < 5 else 1)
                tick_fields(a)
                bimg[o:o + ACT] = a
            struct.pack_into("<i", bimg, 0x15C, rng.choice((0, 0, 0, 1, 0x10, 0x11, 0x40)))
            struct.pack_into("<I", bimg, 0x154, bits(0.3) & 0xFF)
            for off in (0x14C, 0x150):
                struct.pack_into("<i", bimg, off, rng.choice((0, 1, 0x10, 0x11, 0x30)))
            for side in range(2):
                for off in (0x120, 0x124):
                    struct.pack_into("<i", bimg, off + side * 0x18, rng.choice((0, 0, 5, 20, -5, -20, -300)))
            bimg[0x6E7C] = rng.randrange(2)
        if op in (35, 36, 38, 39, 42, 62):
            struct.pack_into("<ii", bimg, 0x7DE0, rng.choice((1, 4, 8, 20)), 0)
            struct.pack_into("<i", bimg, 0x7E8C, rng.choice((1, 10, 60, 256)))
            n_t = rng.choice((0, 1, 2, 3))
            struct.pack_into("<i", bimg, 0x7F08, n_t)
            for k in range(n_t):
                slot = rng.randrange(13)
                struct.pack_into("<Q", bimg, 0x7F10 + 8 * k, B + 0x1A8 + slot * ACT)
                struct.pack_into("<Q", bimg, 0x7F80 + 8 * k, B + 0x1A8 + rng.randrange(13) * ACT)
                bimg[0x1A8 + slot * ACT + 0xBC] |= rng.choice((0, 4))
        if op in (24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 18, 19, 62):  # the two queues (entries: image actors or 0)
            for base_h, base_e in ((0x7FE8, 0x7FF0), (0x8058, 0x8060)):
                struct.pack_into("<ii", bimg, base_h, rng.randrange(13), rng.randrange(13))
                for k in range(13):
                    slot = rng.randrange(13)
                    struct.pack_into("<Q", bimg, base_e + 8 * k, 0 if rng.random() < 0.3 else B + 0x1A8 + slot * ACT)
                    o = 0x1A8 + slot * ACT
                    struct.pack_into("<ii", bimg, o + 0x4, slot if rng.random() < 0.8 else rng.randrange(13), 0)
                    struct.pack_into("<i", bimg, o + 0x14, rng.choice((0, 1)))
            struct.pack_into("<ii", bimg, 0x7DE0, rng.choice((1, 4, 8, 20)), 0)
            bimg[0x7DF1] = rng.randrange(4)
            if op in (24, 25, 26, 27, 28, 30, 31, 32, 33, 34):
                struct.pack_into("<i", act, 0x4, rng.randrange(13))
            if op in (18, 19, 29, 30, 32, 33, 34, 35, 36, 37, 38, 39, 41, 42, 62):  # the action queue ResetAction / SetStartAction use
                for k in range(13):
                    struct.pack_into("<i", bimg, 0x8138 + 4 * k, -1 if rng.random() < 0.5 else rng.randrange(13))
                struct.pack_into("<ii", bimg, 0x8130, rng.randrange(40), rng.randrange(14))
                efc_list = efc_list or [rng.choice((-1, -1, 0, 3)) for _ in range(40)]
            if op == 29:  # the actor AddStatus runs on, inside the image
                o = 0x1A8 + a1 * ACT
                a = bytearray(bimg[o:o + ACT])
                a[0] = 1
                struct.pack_into("<i", a, 0x4, a1)
                struct.pack_into("<i", a, 0x14, rng.choice((0, 1)))
                mx = rng.choice((1, 50, 9999))
                struct.pack_into("<ii", a, 0x2C, mx, rng.randrange(0, mx + 1))
                struct.pack_into("<i", a, 0x68, rng.choice((0, 5, 30, 99)))
                struct.pack_into("<I", a, 0xE4, rng.choice((0x80, 0x40, 0x100, 0x600C, 8, 0x400, 0x200, 3, 2, 1, 0x1000, 0x800,
                                                            0x30, 0x20, bits(0.12))))
                struct.pack_into("<I", a, 0xB4, rng.choice((0, 0x100, 0x20, 0x10, bits(0.08))))
                struct.pack_into("<I", a, 0xB8, bits(0.1) | rng.choice((0, 0x200000, 0x10000000)))
                struct.pack_into("<I", a, 0xBC, bits(0.08) | rng.choice((0, 0x80000, 0x100000, 0x200000)))
                struct.pack_into("<I", a, 0xC0, bits(0.1) | rng.choice((0, 4, 8, 0x10, 0x100000)))
                struct.pack_into("<i", a, 0x1F8, rng.choice((0, 10, 15, 19)))
                struct.pack_into("<I", a, 0x9C, bits(0.05) & 0x3FFFF if rng.random() < 0.3 else 0)
                struct.pack_into("<I", a, 0x98, bits(0.05) & 0x3FFFF)
                struct.pack_into("<Q", a, 0x188, held(a))
                struct.pack_into("<Q", a, 0x4F0, rng.choice((0, B + o, B + 0x1A8 + rng.randrange(13) * ACT)))
                bimg[o:o + ACT] = a
                struct.pack_into("<i", bimg, 0x7E8C, rng.choice((1, 10, 60, 256)))
        if op == 40:  # SetCommand on an image actor
            a1 = rng.randrange(13)
            o = 0x1A8 + a1 * ACT
            a = bytearray(bimg[o:o + ACT])
            a[0] = 0 if rng.random() < 0.05 else 1
            struct.pack_into("<i", a, 0x4, a1)
            struct.pack_into("<i", a, 0x14, rng.choice((0, 0, 1)))
            struct.pack_into("<i", a, 0x68, rng.choice((0, 1, 10, 30, 99, 255)))
            struct.pack_into("<I", a, 0xB4, rng.choice((0, 0, 0, 0, 0x40, 0x80, 0x200, 0x400, 0x600, 0x800, 0x1000,
                                                        bits(0.05))))
            struct.pack_into("<I", a, 0xB8, bits(0.06) | rng.choice((0, 0, 0x4000000, 0x3000000, 0x1000000, 0x100000,
                                                                     0x200000, 0x800000, 0x10000000, 2)))
            struct.pack_into("<I", a, 0xBC, bits(0.05) | rng.choice((0, 0, 0x80000, 0x200000, 0x100000)))
            struct.pack_into("<I", a, 0xC0, bits(0.06) | rng.choice((0, 4, 4, 0x100, 0x100000, 0x104)))
            for f in (0x208, 0x250):
                struct.pack_into("<i", a, f, rng.choice((0, 0, 50, 150)))
            struct.pack_into("<i", a, 0x1B0, rng.choice((0, 0, 0, 5, -1)))
            n = rng.choice((0, 1, 1, 2, 3, 4, -1))
            struct.pack_into("<i", a, 0x478, n)
            for k in range(6):
                struct.pack_into("<i", a, 0x47C + 4 * k, rng.randrange(n_magic))
            struct.pack_into("<i", a, 0x13C, rng.choice((100, 50)))
            struct.pack_into("<Q", a, 0x188, held(a))
            bimg[o:o + ACT] = a
            m = bytearray(roster[a1 % 24])
            struct.pack_into("<i", m, 0x14C, rng.choice((0, 0, 10, 50, 100, 150, -20)))
            roster[a1 % 24] = bytes(m)
            f = rng.choice((0, 1, 2, 4, 4))
            pool = cmd_by_flag.get(f) or list(range(n_cmd))
            a3 = rng.choice(pool) if f else rng.randrange(n_cmd)
            if rng.random() < 0.05:
                a3 = 3
            struct.pack_into("<i", bimg, 0x7E8C, rng.choice((1, 10, 60, 256)))
        if op in (41, 42, 62) and (op == 41 or rng.random() < 0.6):  # queued actions (+0x8138, +0x508 entries)
            for k in range(13):
                o = 0x1A8 + k * ACT
                a = bytearray(bimg[o:o + ACT])
                if op == 41:
                    a[0] = 0 if rng.random() < 0.1 else 1
                    struct.pack_into("<ii", a, 0x4, k, 0)
                    struct.pack_into("<i", a, 0x14, 0 if k < 5 else 1)
                    struct.pack_into("<i", a, 0x10, k if k < 5 else rng.randrange(n_mon))
                    struct.pack_into("<I", a, 0xB4, rng.choice((0, 0, 0, 0x40, 0x80, 0x400, bits(0.05))))
                    struct.pack_into("<I", a, 0xB8, rng.choice((0, 0, 0x400, 0x20000, 0x800, bits(0.05))))
                    struct.pack_into("<I", a, 0xA0, rng.choice((0, 1, 2, 3)))
                    struct.pack_into("<I", a, 0xA4, rng.choice((0, 4, 6)))
                    a[0x628] = rng.randrange(2)
                j = rng.randrange(8)
                struct.pack_into("<i", a, 0x608, j)
                for jj in range(8):
                    kind = rng.choice(list(range(34)) + [40, -1, 0, 1, 2, 3, 4, 15, 23, 26, 26])
                    struct.pack_into("<ii", a, 0x508 + 32 * jj, kind, rng.randrange(0, 50))
                a[0x504] = rng.randrange(2)
                a[0x506] = rng.randrange(2)
                struct.pack_into("<Q", a, 0x610, 0 if rng.random() < 0.6 else B + 0x1A8 + rng.randrange(13) * ACT)
                bimg[o:o + ACT] = a
            for k in range(13):
                struct.pack_into("<i", bimg, 0x8138 + 4 * k, -1 if rng.random() < 0.4 else rng.randrange(13))
            struct.pack_into("<ii", bimg, 0x8130, rng.randrange(0, 50), rng.choice((0, 1, 1, 3, -1)))
            struct.pack_into("<i", bimg, 0x6CE8, rng.choice((0, 0, 1)))
            struct.pack_into("<I", bimg, 0x7DF4, bits(0.2))
            struct.pack_into("<i", bimg, 0x7DF8, rng.choice((0, 1, 5)))
            struct.pack_into("<i", bimg, 0x7DE4, rng.choice((1, 2, 4, 16, -3)))
            efc_list = efc_list or [rng.choice((-1, -1, 0, 3)) for _ in range(40)]
        if op in (42, 62):  # BattleScadule's own state
            bimg[0x7DB0] = 0 if rng.random() < 0.7 else 1
            bimg[0x7DB4] = 1 if rng.random() < 0.2 else 0
            struct.pack_into("<i", bimg, 0x81C0, rng.choice((-1, -1, 0, 2)))
            for k in range(4):
                struct.pack_into("<i", bimg, 0x81D4 + 0x2C * k, rng.choice((-1, 0, 10, 60)))
            if rng.random() < 0.5:  # no action queued: the +0x6dfc state runs
                for k in range(13):
                    struct.pack_into("<i", bimg, 0x8138 + 4 * k, -1)
                struct.pack_into("<i", bimg, 0x81C0, -1)
            struct.pack_into("<I", bimg, 0x6DFC, rng.choice((0, 0, 1, 2, 2, 2, 3, 4, 5, 6, 7, 8)))
            struct.pack_into("<I", bimg, 0x7DE8, rng.choice((0, 1, 2, 4, 3, 6, 0x10)))
            struct.pack_into("<i", bimg, 0x7DE4, rng.choice((1, 2, 4, 16, -3)))
            struct.pack_into("<i", bimg, 0x7D70, rng.choice((-1, -1, 0, 5)))
            struct.pack_into("<I", bimg, 0x7DEC, struct.unpack_from("<I", bimg, 0x7DEC)[0] | rng.choice((0, 0x4000)))
            struct.pack_into("<I", bimg, 0x7DF0, bits(0.1) | rng.choice((0, 0x10000, 0x20000, 0x30000)))
        if op in (43, 44, 45, 46):  # the action handlers on image actor a1
            a1 = rng.randrange(5) if op != 43 and rng.random() < 0.7 else rng.randrange(13)
            steps = {43: (0,), 44: (0, 0, 1, 1, 2), 45: (0, 1, 2, 2, 3, 4),
                     46: (0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 100, 100, 200, 200, 200, 201, 202, 202, 203, 300, 301, 301,
                          500, 501, 502, 7)}[op]
            for k in range(13):
                o = 0x1A8 + k * ACT
                a = bytearray(bimg[o:o + ACT])
                a[0] = 1 if k == a1 or rng.random() < 0.8 else 0
                struct.pack_into("<ii", a, 0x4, k, 0)
                side = 0 if k < 5 else 1
                if k == a1 and rng.random() < 0.1:
                    side = 1 - side
                struct.pack_into("<i", a, 0x14, side)
                struct.pack_into("<i", a, 0x10, k if side == 0 else rng.randrange(n_mon))
                struct.pack_into("<I", a, 0xB4, rng.choice((0, 0, 0, 0, 0x40, 0x80, 0x400, 0x400, 0x200, 0x600, 0x1000,
                                                            0x10, 0x800, bits(0.05))))
                struct.pack_into("<I", a, 0xB8, rng.choice((0, 0, 0x800000, 0x800000, 2, 0x400, bits(0.05))))
                struct.pack_into("<I", a, 0xBC, rng.choice((0, 0, 0x8000, 0x8000000, 4, bits(0.05))))
                struct.pack_into("<I", a, 0xC0, rng.choice((0, 0, 0x4000000, 0x4000000, 0x14000000, 0x8000000,
                                                            bits(0.05))))
                struct.pack_into("<i", a, 0x1B0, rng.choice((0, 0, 0, 0, 3)))
                struct.pack_into("<i", a, 0x238, rng.choice((0, 1, 2, 2)))
                struct.pack_into("<i", a, 0x1FC, rng.choice((0, 5)))
                struct.pack_into("<iii", a, 0x418, rng.randrange(n_cmd), rng.choice((0, 0, 1, 2)),
                                 rng.choice((0, 0, 1, 2, 3, 4)))
                for jj in range(8):
                    struct.pack_into("<i", a, 0x424 + 4 * jj, rng.choice((0, 0, 1, rng.randrange(n_magic))))
                    struct.pack_into("<Q", a, 0x448 + 8 * jj, 0 if rng.random() < 0.3 else B + 0x1A8 + rng.randrange(13) * ACT)
                struct.pack_into("<i", a, 0x468, rng.randrange(4))
                struct.pack_into("<ii", a, 0x46C, rng.choice((-1, 0, 0, 1, rng.randrange(n_magic))), rng.randrange(-1, 20))
                struct.pack_into("<i", a, 0x474, rng.randrange(n_cmd))
                struct.pack_into("<i", a, 0x4D0, rng.randrange(4))
                n_c = rng.randrange(6)  # the command list (+0x2b4, -1 ends it)
                for jj in range(9):
                    struct.pack_into("<i", a, 0x2B4 + 4 * jj, rng.randrange(n_cmd) if jj < n_c else -1)
                a[0x62C] = 1 if rng.random() < 0.7 else 0
                a[0x62D] = 1 if rng.random() < 0.7 else 0
                a[0x62E] = rng.randrange(2)
                struct.pack_into("<ii", a, 0x63C, rng.randrange(0, 400), rng.randrange(0, 300))
                struct.pack_into("<i", a, 0x174, rng.randrange(5))
                a[0x504] = rng.randrange(2)
                j = rng.choice((0, 0, 1, 2, 3, 6, 7)) if k == a1 else rng.randrange(8)
                struct.pack_into("<i", a, 0x608, j)
                for jj in range(8):
                    kind = rng.choice((10, 17, 18, 1, 2, 0, -1))
                    struct.pack_into("<iii", a, 0x508 + 32 * jj, kind, rng.randrange(0, 50),
                                     rng.choice(steps) if k == a1 else rng.randrange(4))
                a[0x83C] = rng.randrange(2)
                if k == a1 and op == 46:
                    if rng.random() < 0.5:  # a plain party actor: the fusion check runs
                        struct.pack_into("<I", a, 0xB4, 0)
                    if rng.random() < 0.35 and cmd_cover:  # a command the cover helpers join
                        struct.pack_into("<i", a, 0x418, rng.choice(cmd_cover))
                        a[0xBF] &= 0xFE
                        struct.pack_into("<I", a, 0xC0, rng.choice((0x4000000, 0x4000000, 0x14000000, 0)))
                bimg[o:o + ACT] = a
            if op == 46 and rng.random() < 0.3:  # an equipped counter item (CheckEquipFlag 0x8000)
                m = bytearray(roster[a1 % 24])
                m[0x52:0x54] = s16(rng.choice(counter_items))
                roster[a1 % 24] = bytes(m)
            for k in range(13):
                struct.pack_into("<i", bimg, 0x8138 + 4 * k, -1 if rng.random() < 0.5 else rng.randrange(13))
            if rng.random() < 0.3:
                struct.pack_into("<i", bimg, 0x8138 + 4 * rng.randrange(13), a1)
            struct.pack_into("<ii", bimg, 0x8130, rng.randrange(0, 50), rng.choice((0, 1, 3, -1)))
            struct.pack_into("<i", bimg, 0x81C4, rng.choice((0, 1, 2, 10, 17, 18, 16)))
            struct.pack_into("<I", bimg, 0x6DFC, rng.choice((2, 2, 2, 1, 3)))
            struct.pack_into("<I", bimg, 0x7DEC, rng.choice((0, 0, 0, 0x400)))
            struct.pack_into("<I", bimg, 0x7DF0, bits(0.1))
            struct.pack_into("<I", bimg, 0x7DF4, bits(0.2))
            struct.pack_into("<i", bimg, 0x7DF8, rng.choice((0, 1, 5, 20)))
            struct.pack_into("<I", bimg, 0x50, bits(0.2))
            bimg[0x6E7C] = rng.randrange(2)
            bimg[0x7C6C] = rng.randrange(2)
            n_t = rng.choice((0, 1, 2, 3))
            struct.pack_into("<i", bimg, 0x7F08, n_t)
            for k in range(n_t):
                struct.pack_into("<Q", bimg, 0x7F10 + 8 * k, B + 0x1A8 + rng.randrange(13) * ACT)
                struct.pack_into("<Q", bimg, 0x7F80 + 8 * k, B + 0x1A8 + rng.randrange(13) * ACT)
            struct.pack_into("<Q", bimg, 0x7EA0, 0 if rng.random() < 0.4 else B + 0x1A8 + rng.randrange(13) * ACT)
            a3 = rng.choice((0, 1, 2, 10, 16, 17, 18))
            efc_list = [(lambda r, f: rng.choice((-1, 0, 1, 1, r, f, f)))(rng.randrange(1, n_magic), rng.choice(fusion_pool))
                        for _ in range(40)]
        if 47 <= op <= 53 or op in m51.NAMES51 or op in m52.NAMES52 or op in m63.NAMES63:  # Milestone 45: the attack / targeting scene on the 13 image actors
            a1 = rng.randrange(5) if rng.random() < 0.6 else rng.randrange(13)
            for k in range(13):
                o = 0x1A8 + k * ACT
                side = 0 if k < 5 else 1
                if rng.random() < 0.05:
                    side = rng.choice((1 - side, 2))
                a = battler(side if side < 2 else 0, k % 24 if side == 0 else rng.randrange(24))
                struct.pack_into("<i", a, 0x14, side)
                a[0] = 1 if k == a1 or rng.random() < 0.85 else 0
                struct.pack_into("<ii", a, 0x4, k if rng.random() < 0.95 else rng.randrange(13), 0)
                struct.pack_into("<I", a, 0xB4, rng.choice((0, 0, 0, 0, 0x40, 0x80, 0x20, 0x10, 0x30, 0x1000, 0x400,
                                                            bits(0.05))))
                struct.pack_into("<I", a, 0xB8, rng.choice((0, 0, 0, 0x20000000, 0x20000000, 0x2000000, 0x400,
                                                            0x20000, 0x800, 0x2, 0x2000400, bits(0.05))))
                struct.pack_into("<I", a, 0xBC, rng.choice((0, 0, 0, 4, 0x8000, 0x1000000, 0x8000000, bits(0.04))))
                struct.pack_into("<I", a, 0xC0, rng.choice((0, 0, 0x800, 0x800, 0x100, 0x900, bits(0.05))))
                struct.pack_into("<I", a, 0xC4, rng.choice((0, 0, 0, 0x40, 0x80, 1 << 5, 1 << 14, bits(0.1))))
                struct.pack_into("<I", a, 0xE0, rng.choice((0, 0, 0x20, 0x1000, bits(0.05))))
                mx = struct.unpack_from("<i", a, 0x2C)[0]
                struct.pack_into("<ii", a, 0x30, rng.choice((0, 1, 50, 999)), 0)
                struct.pack_into("<i", a, 0xC8, rng.choice((0, 0, -5000, -1, 10, 400)))
                struct.pack_into("<i", a, 0xA0, rng.choice((0, 0, 1, 2)))
                struct.pack_into("<i", a, 0x21C, rng.choice((0, 10, 50, 99, 100)))
                struct.pack_into("<i", a, 0x254, rng.randrange(n_text))
                struct.pack_into("<ii", a, 0x63C, rng.randrange(-50, 400), rng.randrange(-50, 300))
                if rng.random() < 0.4:
                    struct.pack_into("<i", a, 0x15C, 0)
                # +0x41c indexes the +0x434 kinds / the four +0x448 targets (+0x468 follows)
                struct.pack_into("<iii", a, 0x418, rng.randrange(n_cmd), rng.randrange(4), rng.choice((0, 1, 2)))
                for jj in range(5):
                    struct.pack_into("<i", a, 0x434 + 4 * jj, rng.choice(list(range(14)) + [0, 4, 4, 6, 12]))
                for jj in range(4):
                    struct.pack_into("<Q", a, 0x448 + 8 * jj, 0 if rng.random() < 0.25 else B + 0x1A8 + rng.randrange(13) * ACT)
                struct.pack_into("<ii", a, 0x46C, rng.choice((-1, 0, rng.randrange(n_magic))), rng.randrange(-1, 20))
                struct.pack_into("<QQ", a, 0x4E0, 0, 0)
                struct.pack_into("<Q", a, 0x188, held(a))
                a[0x504] = rng.randrange(2)
                a[0x506] = rng.randrange(2)
                a[0x628] = rng.randrange(2)
                j = rng.choice((0, 0, 1, 3, 7))
                struct.pack_into("<i", a, 0x608, j)
                for jj in range(8):
                    step = rng.choice((0, 0, 1, 1, 1, 1, 1, 2, 3, 3, 3, 4, 4, 5, 5, 500, 501, 501, 7))
                    struct.pack_into("<iiiiii", a, 0x508 + 32 * jj, rng.choice((1, 1, 10, 17)), rng.randrange(50), step,
                                     rng.choice((0, 0, 0, 1, 2)), rng.choice((0, 0, 3, 7, 14, 15, -2)),
                                     rng.choice((-1, -1, -1, rng.randrange(13))))
                bimg[o:o + ACT] = a
            for k in range(5):  # the cover passive (+0x140), the hands IsBothHand / the lure item read
                m = bytearray(roster[k])
                struct.pack_into("<i", m, 0x140, rng.choice((0, 0, 30, 100)))
                if rng.random() < 0.4 and both_items + bit1_items:
                    m[0x4E:0x52] = s16(rng.choice(both_items + bit1_items + [0])) + s16(rng.choice(both_items + bit1_items + [0]))
                m[0x12C] = rng.choice((0, 2, 2, 0xFF))
                if rng.random() < 0.2 and lure_items:
                    m[0x52:0x54] = s16(rng.choice(lure_items))
                roster[k] = bytes(m)
            n_t = rng.choice((0, 1, 1, 1, 2, 3))
            struct.pack_into("<i", bimg, 0x7F08, n_t)
            for k in range(max(1, n_t)):  # (+0x7f10[0] valid: the counterattack step reads it)
                struct.pack_into("<Q", bimg, 0x7F10 + 8 * k, B + 0x1A8 + rng.randrange(13) * ACT)
                struct.pack_into("<Q", bimg, 0x7F80 + 8 * k, B + 0x1A8 + rng.randrange(13) * ACT)
            plain = op in (48, 53) and rng.random() < 0.3
            if plain:  # plain actors: long target lists
                gone = rng.random() < 0.3
                ko = rng.choice((0.1, 0.5))
                for k in range(13):
                    o = 0x1A8 + k * ACT
                    bimg[o] = 0 if gone and k >= 5 else 1
                    struct.pack_into("<IIII", bimg, o + 0xB4, 0x80 if rng.random() < ko else 0, 0, 0, 0)
                    struct.pack_into("<i", bimg, o + 0x14, 0 if k < 5 else rng.choice((1, 1, 1, 0)))
                    struct.pack_into("<i", bimg, o + 0x4, k)
            for k in range(13):
                struct.pack_into("<i", bimg, 0x8138 + 4 * k, -1 if rng.random() < 0.5 else rng.randrange(13))
            struct.pack_into("<ii", bimg, 0x8130, rng.randrange(0, 50), rng.choice((0, 1, 3, -1)))
            struct.pack_into("<I", bimg, 0x7DF0, bits(0.1) | rng.choice((0, 0, 0x200)))
            struct.pack_into("<I", bimg, 0x7DF4, bits(0.2))
            struct.pack_into("<i", bimg, 0x7DF8, rng.choice((0, 1, 5, 20)))
            struct.pack_into("<i", bimg, 0x7DE4, rng.choice((1, 2, 4, 16, -3)))
            struct.pack_into("<i", bimg, 0x7D70, rng.choice((-1, 0, 5)))
            struct.pack_into("<i", bimg, 0x6CE8, rng.randrange(3))
            struct.pack_into("<I", bimg, 0x50, bits(0.2))
            struct.pack_into("<Q", bimg, 0x6E20, 0 if rng.random() < 0.5 else B + 0x1A8 + rng.randrange(13) * ACT)
            struct.pack_into("<Q", bimg, 0x7E90, 0 if rng.random() < 0.5 else B + 0x1A8 + rng.randrange(13) * ACT)
            if op == 51:  # a partly built list
                nb = rng.choice((0, 1, 2, 3, 13))  # (13: the scan's last entry)
                struct.pack_into("<i", bimg, 0x7E9C, nb)
                for k in range(nb):
                    struct.pack_into("<Q", bimg, 0x7EA0 + 8 * k, B + 0x1A8 + rng.randrange(13) * ACT)
            a2 = rng.choice((0, 0x00200020, 0x00400030, rng.randrange(256) | rng.randrange(256) << 16))
            if op == 48:
                a3 = rng.choice(list(range(14)) + [0, 3, 4, 4, 4, 6, 7, 7, 11, 12, 12, -1])
                a4 = rng.choice((-1, -1, rng.randrange(13), rng.randrange(13)))
                a5 = rng.choice((0, 0, 0, 1, 2, 4, 6, 8, 9, 0xE))
                if plain and rng.random() < 0.3:  # every actor a target (the 13-entry duplicate scan)
                    a3, a5 = 8, 6
            elif op == 49:
                a3 = rng.randrange(13)
                if rng.random() < 0.6:  # an enemy at a weak party member
                    a1 = rng.randrange(5, 13)
                    a3 = rng.randrange(5)
                    struct.pack_into("<I", bimg, 0x1A8 + a3 * ACT + 0xB8, 0x20000000 | rng.choice((0, 0, 0x400)))
                    struct.pack_into("<i", bimg, 0x1A8 + a1 * ACT + 0x14, 1)
                    struct.pack_into("<i", bimg, 0x1A8 + a3 * ACT + 0x14, 0)
                    if rng.random() < 0.5:  # several willing covers (the most-HP pick)
                        for k in range(5):
                            m = bytearray(roster[k])
                            struct.pack_into("<i", m, 0x140, 100)
                            roster[k] = bytes(m)
                            o = 0x1A8 + k * ACT
                            if k != a3:
                                struct.pack_into("<IIII", bimg, o + 0xB4, 0, 0, 0, 0)
                                bimg[o] = 1
            elif op == 50:
                if rng.random() < 0.7:
                    o = 0x1A8 + a1 * ACT
                    struct.pack_into("<I", bimg, o + 0xC0, struct.unpack_from("<I", bimg, o + 0xC0)[0] | 0x800)
                    struct.pack_into("<I", bimg, o + 0xB4, 0)
            elif op == 51:
                a3 = rng.choice((0, 0, 2, 4, 6, 8, 0xE))
            elif op == 52:
                a3 = rng.choice((0, 1, 2, 3))
                a4 = rng.choice((0, 0, 2, 4, 6, 8, 0xE))
            elif op == 53:
                a1 = rng.choice((-1, rng.randrange(13)))
                a3 = rng.choice((0, 1, 4, 4, 5, 8, 9, 9, 11, 2, 12, -1))
                a4 = rng.choice((0, 1, 2, 3, 4, 4, 8, 0xC, 0xF))
                if rng.random() < 0.2:  # an enemy-side actor in a party slot
                    o = 0x1A8 + rng.randrange(5) * ACT
                    struct.pack_into("<i", bimg, o + 0x14, 1)
                    bimg[o + 0xB4] = rng.choice((0, 0x40, 0x80))
            elif op == 47:
                o = 0x1A8 + a1 * ACT
                if rng.random() < 0.5:  # a critical-capable swing
                    struct.pack_into("<I", bimg, o + 0xC0, struct.unpack_from("<I", bimg, o + 0xC0)[0] | 0x800)
                    bimg[o + 0xB4] &= 0xCF
                if rng.random() < 0.3:  # an enemy at a weak party target with cover candidates
                    struct.pack_into("<i", bimg, o + 0x14, 1)
                    t = rng.randrange(5)
                    struct.pack_into("<i", bimg, o + 0x434 + 4 * struct.unpack_from("<i", bimg, o + 0x41C)[0], 9)
                    struct.pack_into("<Q", bimg, o + 0x448 + 8 * struct.unpack_from("<i", bimg, o + 0x41C)[0],
                                     B + 0x1A8 + t * ACT)
                    struct.pack_into("<I", bimg, 0x1A8 + t * ACT + 0xB8, 0x20000000)
                    struct.pack_into("<i", bimg, 0x1A8 + t * ACT + 0x14, 0)
                    bimg[0x1A8 + t * ACT] = 1
                if rng.random() < 0.3:  # one target that counters
                    t = rng.randrange(13)
                    struct.pack_into("<i", bimg, 0x7F08, 1)
                    struct.pack_into("<Q", bimg, 0x7F10, B + 0x1A8 + t * ACT)
                    to = 0x1A8 + t * ACT
                    struct.pack_into("<I", bimg, to + 0xC0, 0x100)
                    struct.pack_into("<i", bimg, to + 0x14, 1 - min(1, struct.unpack_from("<i", bimg, o + 0x14)[0]))
                    bimg[to + 0xB4] &= 0xDF
                    bimg[to + 0xBF] &= 0xFE
                    bimg[0x7DF1] &= 0xFD
            efc_list = [rng.choice((-1, 0, 1)) for _ in range(40)]
        if 54 <= op <= 61:  # Milestone 46: the frame driver's state
            def flags(pool, p=0.5):
                v = 0
                for b in pool:
                    if rng.random() < p:
                        v |= b
                return v
            if op == 54:
                struct.pack_into("<I", bimg, 0x7DF4, flags((1, 2, 4, 8, 0x10, 0x20, 0x100, 0x200, 0x400), 0.4) |
                                 (bits(0.05) if rng.random() < 0.2 else 0))
                bimg[0x38] = rng.randrange(2)
                bimg[0x3F] = rng.choice((0, 1, 0xFE, 0xFF))
                struct.pack_into("<i", bimg, 0x40, rng.choice((-1, 0, 0, 1, 5, -0x80000000)))
                struct.pack_into("<i", bimg, 0x7DF8, rng.choice((0, 1, 5, -1, -0x80000000, 0x7FFFFFFF)))
                bimg[0x50] = flags((1, 0x10, 2, 0x20, 0x40), 0.3)
                bimg[0xA8] = flags((1, 0x10, 2, 0x20, 0x40), 0.3)
                bimg[0x7C6C] = rng.randrange(2)
                struct.pack_into("<i", bimg, 0x7D70, rng.choice((-1, -1, 0, 5, -2)))
                bimg[0x7D78] = rng.randrange(2)
                bimg[0x7D79] = rng.randrange(2)
                bimg[0x20] = rng.choice((0, 0, 1, 0x80))
                a4 = rng.randrange(4)
            elif op == 55:
                bimg[0x7DB0] = 1 if rng.random() < 0.1 else 0
                bimg[0x7DB2] = 1 if rng.random() < 0.1 else 0
                struct.pack_into("<i", bimg, 0x8BC0, rng.choice((-1, 0, 1, 3)))
                struct.pack_into("<i", bimg, 0x8130, rng.choice((-1, -5, 0, 1, 5)))
                for k in range(13):
                    struct.pack_into("<i", bimg, 0x8138 + 4 * k, -1 if rng.random() < 0.6 else rng.randrange(13))
                    bimg[0x1A8 + k * ACT + 0x504] = 1 if rng.random() < 0.15 else 0
            elif op == 56:
                a1 = rng.randrange(13)
                o = 0x1A8 + a1 * ACT
                a = bytearray(bimg[o:o + ACT])
                a[0] = 1
                struct.pack_into("<i", a, 0x4, a1)
                struct.pack_into("<i", a, 0x14, rng.choice((0, 0, 1)))
                struct.pack_into("<i", a, 0x18, rng.choice((-1, 0, 3)))
                struct.pack_into("<i", a, 0x68, rng.choice((0, 1, 10, 30, 99, 255)))
                struct.pack_into("<I", a, 0xB4, rng.choice((0, 0x200, 0x400, 0x600, 0x200, 0x600, 0x240, 0x480, bits(0.08))))
                struct.pack_into("<I", a, 0xB8, bits(0.06) | rng.choice((0, 0, 0x4000000, 0x200000, 0x100000, 2)))
                struct.pack_into("<I", a, 0xBC, bits(0.05) | rng.choice((0, 0, 0x80000, 0x200000, 0x100000)))
                struct.pack_into("<I", a, 0xC0, bits(0.06) | rng.choice((0, 4, 4, 0x100, 0x100000)))
                struct.pack_into("<i", a, 0x1B0, rng.choice((0, 0, 0, 5)))
                n = rng.choice((0, 1, 1, 2))
                struct.pack_into("<i", a, 0x478, n)
                for k in range(6):
                    struct.pack_into("<i", a, 0x47C + 4 * k, rng.randrange(n_magic))
                struct.pack_into("<i", a, 0x13C, rng.choice((100, 50)))
                struct.pack_into("<Q", a, 0x188, held(a))
                n_c = rng.randrange(7)  # the command list (+0x2b4, -1 ends it)
                for jj in range(9):
                    struct.pack_into("<i", a, 0x2B4 + 4 * jj, rng.randrange(n_cmd) if jj < n_c else -1)
                bimg[o:o + ACT] = a
                struct.pack_into("<Q", bimg, 0x6E20, rng.choice((0, B + o, B + o, B + 0x1A8 + rng.randrange(13) * ACT)))
                m = bytearray(roster[a1 % 24])
                struct.pack_into("<i", m, 0x14C, rng.choice((0, 0, 10, 50, 100, 150, -20)))
                roster[a1 % 24] = bytes(m)
                struct.pack_into("<ii", bimg, 0x7DE0, rng.choice((1, 4, 8, 20)), 0)
                struct.pack_into("<i", bimg, 0x7E8C, rng.choice((1, 10, 60, 256)))
                struct.pack_into("<ii", bimg, 0x8058, rng.randrange(13), rng.randrange(13))
                for k in range(13):
                    struct.pack_into("<Q", bimg, 0x8060 + 8 * k, 0 if rng.random() < 0.6 else B + 0x1A8 + rng.randrange(13) * ACT)
            elif op == 57:
                struct.pack_into("<i", bimg, 0x7D70, rng.choice((-1, -2, -2, -3, -5, 0, 1, 1, 2, 7)))
                bimg[0x7C6C] = rng.randrange(2)
                a4 = rng.randrange(4)
            elif op == 58:
                struct.pack_into("<I", bimg, 0x50, flags((1, 2, 4, 8, 0x10, 0x20, 0x40), 0.5) | (bits(0.05) if rng.random() < 0.2 else 0))
                for off in (0x64, 0x68, 0x70, 0x74, 0x78):
                    struct.pack_into("<i", bimg, off, rng.choice((-1, 0, 0, 1, 1, 3, -0x80000000)))
            elif op in (59, 60, 61):
                a1 = rng.randrange(13)
                o = 0x1A8 + a1 * ACT
                if op == 61:  # the action entry's step (+0x510 + 32 * +0x608)
                    qi = rng.choice((0, 0, 1, 3))
                    struct.pack_into("<i", bimg, o + 0x608, qi)
                    struct.pack_into("<i", bimg, o + 0x510 + 32 * qi, rng.choice((0, 0, 0, 1, 1, 2, -1)))
                    struct.pack_into("<I", bimg, 0x7DF4, bits(0.1))
                struct.pack_into("<ii", bimg, o + 0x4, a1 if rng.random() < 0.9 else rng.randrange(-2, 40), 0)
                struct.pack_into("<i", bimg, o + 0x14, rng.choice((0, 0, 1, 2)))
                struct.pack_into("<i", bimg, o + 0xA0, rng.choice((0, 0, 1, 2, -1)))
                struct.pack_into("<I", bimg, o + 0xB4, rng.choice((0, 0x400, bits(0.1))))
                struct.pack_into("<I", bimg, o + 0xBC, rng.choice((0, 0x8000, bits(0.1))))
                struct.pack_into("<ii", bimg, o + 0x63C, rng.choice((0, 400, -30, rng.randrange(-500, 500), 0x1234567)),
                                 rng.choice((0, 100, -7, rng.randrange(-500, 500), 0x1234567)))
                a2 = rng.choice((0, 0, 1, 1, 2, -1))
                a3 = rng.choice((-1, 3, 0, 10))
                a4 = rng.randrange(2)
            efc_list = [rng.choice((-1, 0, 1)) for _ in range(40)]
        if 68 <= op <= 72:  # Milestone 48: the scheduler's end states, the command menu's frame
            main_state(62, bimg, act, act2, objs)
            if op == 72:
                menu_state(bimg, roster)
            else:
                end_state(bimg)
            if op == 69:
                slots_here = rng.choice((5, 5, 5, 1, 2, 3))
            efc_list = [rng.choice((-1, -1, 0, 1, 3, 3, -2, 1)) for _ in range(40)]
        m50 = (0, b"", (0, 0, 0), 0, [(0, 0)] * 8)
        if op == 81:  # Milestone 50: BattleScaduleWin
            main_state(62, bimg, act, act2, objs)
            m50 = win_state(bimg, roster, party, slots)
            slots_here = rng.choice((5, 5, 5, 5, 1, 2, 3, 4, 0))
            efc_list = [rng.choice((-1, 0, 1)) for _ in range(40)]
        elif op in (82, 83):
            main_state(62, bimg, act, act2, objs)
            a1 = rng.randrange(13)
            wait_state(bimg, a1, op)
        wins = bytearray(win_tmpl)
        items = [(0, 0)] * 8
        order51 = [0] * 16
        if op in m51.NAMES51:  # Milestone 51: the spell fields on the attack scene
            items51 = []
            a3, a4, a5, mover = m51.magic_scene(ctx51, op, bimg, roster, a1, items51, order51)
            items = items51
        if op in m63.NAMES63:  # Milestone 63: the script's attack callees on the spell scene
            items51 = []
            a3, a4, a5, mover = m63.scene(ctx51, op, bimg, roster, a1, items51, order51)
            items = items51
        frame52 = 0.0
        if op in m52.NAMES52:  # Milestone 52: the handler's fields, the parts, BossDead's effect
            a1, mover, efc_list, frame52 = m52.scene(ctx52, op, bimg, objs, roster, a1, party_slots)
        if op in (62, 72) or 74 <= op <= 80 or op in m53.NAMES53 or op in m54.NAMES54 or op in m55.NAMES55:  # Milestone 49: the command lists, windows, bag
            if op >= 74:
                main_state(62, bimg, act, act2, objs)
                menu_state(bimg, roster)
                efc_list = [rng.choice((-1, -1, 0, 1, 3, 3, -2, 1)) for _ in range(40)]
            cmd_lists(bimg, roster, op != 72)
            wins_state(wins, roster, bimg)
            items = items_state()
            mk = rng.randrange(13)
            if op in (74, 76, 78):  # the menu's actor
                struct.pack_into("<Q", bimg, 0x6E20, B + 0x1A8 + mk * ACT)
                bimg[0x6E0D] = rng.choice((1, 1, 1, 0))
                struct.pack_into("<i", bimg, 0x6DFC, rng.choice((2, 2, 2, 1)))
                bimg[0x1A8 + mk * ACT + 0xC3] = rng.choice((0, 0, 0x40, rng.getrandbits(8)))
            if op == 74:
                a3 = rng.choice((0, 1, 1, 1))
                if rng.random() < 0.1:
                    struct.pack_into("<Q", bimg, 0x6E20, 0)
                    a3 = 0
            elif op == 75:
                a1 = rng.randrange(13)
                if rng.random() < 0.5:
                    struct.pack_into("<Q", bimg, 0x6E20, B + 0x1A8 + a1 * ACT)
            elif op == 76:
                pools = [p for p in (cmd_menu, cmd_tgt, cmd_magic + cmd_item, cmd_plain) if p]
                struct.pack_into("<i", bimg, 0x6E28, rng.choice(rng.choice(pools)))
                a3 = rng.randrange(2)
            elif op == 77:
                a1 = rng.randrange(13)
                bimg[0x6E35] = rng.choice((1, 1, 1, 1, 0))
                o = 0x1A8 + a1 * ACT
                m = bytearray(roster[a1])
                r = rng.random()
                pool = cmd_magic if r < 0.55 else cmd_item if r < 0.85 else cmd_plain
                c = rng.choice(pool)
                struct.pack_into("<h", m, 0x494, c)
                n412 = struct.unpack_from("<h", m, 0x412)[0]
                n412 = n412 if 1 <= n412 <= 8 else 4
                struct.pack_into("<h", m, 0x414 + 2 * rng.randrange(n412), c)
                struct.pack_into("<h", m, 0x412, n412)
                cnt = rng.choice((0, 1, 1, 2, 2, 3, 4))
                struct.pack_into("<i", m, 0x49C, cnt)
                c18 = struct.unpack("<H", e.uc.mem_read(ctab + c * 0x30 + 0x18, 2))[0]
                b4s = [v for v in (0, 8, 0x20, 0x28) if not v & c18] or [0]
                struct.pack_into("<I", bimg, o + 0xB4, rng.choice(b4s) if rng.random() < 0.9 else rng.choice((8, 0x20)))
                for j in range(4):
                    if c in cmd_magic:
                        v = rng.choice((rng.randrange(1, n_magic), rng.choice(spell_t0), rng.choice(spell_lo), rng.choice(spell_lo)))
                        if j and rng.random() < 0.1:
                            v = 0
                        struct.pack_into("<h", m, 0x4A0 + 2 * j, v)
                        if v >= 1 and rng.random() < 0.85:
                            m[0x2B4 + v // 8] |= 1 << (v & 7)
                    elif c in cmd_item:
                        v = rng.choice(weapons + others)
                        struct.pack_into("<h", m, 0x4A0 + 2 * j, v)
                        m[0x4A8 + j] = rng.choice((0, 0, 1))
                        bag_ids.extend([v] * 3)
                m[0x30] = a1
                roster[a1] = bytes(m)
                struct.pack_into("<i", bimg, o + 0x38, rng.choice((0, 5, 50, 999, 999)))
                bimg[o + 0xC3] = rng.choice((0, 0, 0x40))
                struct.pack_into("<I", bimg, o + 0xC0, struct.unpack_from("<I", bimg, o + 0xC0)[0] & ~0x40000000 & 0xFFFFFFFF
                                 if rng.random() < 0.9 else struct.unpack_from("<I", bimg, o + 0xC0)[0])
                if rng.random() < 0.3:
                    struct.pack_into("<Q", bimg, 0x6E20, B + 0x1A8 + a1 * ACT)
                    bimg[0x6E0D] = 1
                    struct.pack_into("<i", bimg, 0x6DFC, 2)
            if op == 77:
                items = items_state()
            if op == 78:
                a3 = 0
                for b in (1, 2, 4, 8, 0x10, 0x20, 0x40, 0x80):
                    if rng.random() < 0.3:
                        a3 |= b
                if rng.random() < 0.1:
                    a3 = rng.getrandbits(16)
                bimg[0x6E2D] = rng.choice((0, 1, 1))
                if rng.random() < 0.5:  # the remembered spell / item matches (+0x47c == MEMBER +0x4a0)
                    o = 0x1A8 + mk * ACT
                    i = struct.unpack_from("<i", bimg, o + 0x478)[0]
                    struct.pack_into("<i", bimg, o + 0x47C + 4 * i, struct.unpack_from("<h", roster[mk], 0x4A0 + 2 * i)[0])
            elif op == 79:
                a1 = rng.randrange(13)
                a3 = rng.choice((32, 32, rng.randrange(n_cmd)))  # (32: the only +0x24 bit 11 command)
                o = 0x1A8 + a1 * ACT
                struct.pack_into("<I", bimg, o + 0xB4, rng.choice((0, 0, 8, 0x20, bits(0.1))))
            elif op == 80:
                a1 = rng.randrange(13)
                a3 = rng.randrange(1, n_magic)
                o = 0x1A8 + a1 * ACT
                bimg[o] = rng.choice((1, 1, 1, 0))
                struct.pack_into("<i", bimg, o + 0x14, rng.choice((0, 0, 0, 1)))
        if 62 <= op <= 67:  # Milestone 47: the frame driver's state
            main_state(op, bimg, act, act2, objs)
            if op in (62, 65):
                a3 = rng.choice((0, 0, 1))
            a4 = rng.randrange(16)
            if op == 65 and rng.random() < 0.2:  # the menu open on page 0 / 1 (0x385bf8)
                bimg[0x6E0D] = 1
                bimg[0x7C4C] = 0
                struct.pack_into("<i", bimg, 0x6E18, rng.choice((0, 1)))
            if op in (65, 66):
                slots_here = rng.choice((5, 5, 5, 1, 2, 3))
                if rng.random() < 0.8:  # nobody acting (IsChrAction false)
                    bimg[0x7DB0] = bimg[0x7DB2] = 0
                    struct.pack_into("<ii", bimg, 0x8BC0, 0, 0)
                    struct.pack_into("<i", bimg, 0x8130, -1)
                    for k in range(13):
                        struct.pack_into("<i", bimg, 0x8138 + 4 * k, -1)
                if rng.random() < 0.3:  # everyone held / gone
                    for k in range(5):
                        o = 0x1A8 + k * ACT
                        struct.pack_into("<I", bimg, o + 0xB8, rng.choice((0x400, 0x20000, 2)))
            if op == 67:
                a1 = rng.randrange(13)
                o = 0x1A8 + a1 * ACT
                struct.pack_into("<I", bimg, o + 0xB8, rng.choice((0, 1 << 21, 1 << 23, 1 << 28, 1 << 24, 0x3120000,
                                                                    0x10000, bits(0.15))))
                struct.pack_into("<I", bimg, o + 0xC0, rng.choice((0, 0x100, 1 << 20, bits(0.15))))
                struct.pack_into("<I", bimg, o + 0xBC, bits(0.1))
                for f in range(0x474, 0x4D4, 4):
                    struct.pack_into("<I", bimg, o + f, rng.getrandbits(32))
            efc_list = [rng.choice((-1, -1, 0, 1, 3, 10, 11, -11, -20, 4)) for _ in range(80)]
        if op == 19:  # thirteen actors, some with the +0xbc bit 10 the damage step sets
            efc_list = [rng.choice((-1, 0, 1)) for _ in range(40)]
            bimg[0x7DB4] = rng.randrange(2)
            bimg[0x7DB5] = rng.randrange(2)
            struct.pack_into("<i", bimg, 0x8130, rng.randrange(0, 50))
            struct.pack_into("<I", bimg, 0x7DF4, bits(0.2))
            for k in range(13):
                struct.pack_into("<i", bimg, 0x8138 + 4 * k, -1 if rng.random() < 0.7 else rng.randrange(13))
            for k in range(13):
                o = 0x1A8 + k * ACT
                a = bytearray(ACT)
                a[0] = 0 if rng.random() < 0.15 else 1
                struct.pack_into("<i", a, 0x4, k)
                struct.pack_into("<i", a, 0x14, 0 if k < 5 else 1)
                mx = rng.choice((1, 40, 300, 9999))
                struct.pack_into("<iii", a, 0x2C, mx, rng.choice((0, 1, mx, rng.randrange(0, mx + 1))), mx // 8)
                struct.pack_into("<ii", a, 0x34, rng.choice((0, 30, 999)), rng.randrange(0, 1000))
                for f in (0xC8, 0xCC, 0xD0, 0xD4):
                    struct.pack_into("<i", a, f, rng.choice((0, 0, rng.randrange(-500, 500), -mx - 5)))
                for f in (0xC4, 0xD8, 0xDC, 0xE0, 0xE4, 0xE8, 0x9C):
                    struct.pack_into("<I", a, f, bits(0.05) if rng.random() < 0.3 else 0)
                for j in range(18):
                    struct.pack_into("<i", a, 0xEC + 4 * j, rng.randrange(0, 30))
                struct.pack_into("<I", a, 0xB4, rng.choice((0, 0, 0x80, 0x40, bits(0.05))))
                struct.pack_into("<I", a, 0xBC, bits(0.08) | (0x400 if rng.random() < 0.6 else 0))
                struct.pack_into("<i", a, 0x134, rng.choice((0, 0, rng.randrange(1, n_magic))))
                a[0x504] = rng.randrange(2)
                a[0x629] = rng.randrange(2)
                bimg[o:o + ACT] = a
        if op == 18:
            efc_list = [rng.choice((-1, 0, 1)) for _ in range(8)]
            for k in range(13):  # the action queue SetStartAction(0x10) uses
                struct.pack_into("<i", bimg, 0x8138 + 4 * k, -1 if rng.random() < 0.7 else rng.randrange(13))
        if op == 12:  # thirteen actors with pending changes
            bimg[0x7DB0] = 0 if rng.random() < 0.08 else 1
            bimg[0x7DB1] = rng.randrange(2)
            bimg[0x6E7D] = 1 if rng.random() < 0.2 else 0
            for o in (0x7DF0, 0x7DF4):
                struct.pack_into("<I", bimg, o, bits(0.2))
            struct.pack_into("<i", bimg, 0x7DF8, rng.choice((0, 5, 30, -3)))
            for k in range(13):
                o = 0x1A8 + k * ACT
                a = bytearray(ACT)
                a[0] = 0 if rng.random() < 0.15 else 1
                bc = bits(0.08)
                bc |= rng.choice((0, 1, 2, 3, 0x10 | 1, 0x20 | 1, 0x8 | 1, 0x40 | 2, 0x60000000))
                if rng.random() < 0.15:
                    bc |= 0x40000000
                if rng.random() < 0.06:
                    bc |= 0x800
                struct.pack_into("<I", a, 0xBC, bc & 0xFFFFFFFF)
                for f in (0xB4, 0xB8, 0xC0, 0xE0, 0xE4, 0xD8, 0xDC):
                    struct.pack_into("<I", a, f, bits(0.05))
                for f in (0xC8, 0xCC, 0xD0, 0xD4):
                    struct.pack_into("<i", a, f, rng.choice((0, 0, rng.randrange(-9999, 9999))))
                struct.pack_into("<i", a, 0x1FC, rng.randrange(-5, 50))
                a[0x504] = rng.randrange(2)
                a[0x505] = rng.randrange(2)
                a[0x629] = rng.randrange(2)
                a[0x834] = rng.randrange(2)
                a[0x83C] = rng.randrange(2)
                if rng.random() < 0.3:  # +0x448: the BTLACT that hit this one (the hurt effect's source)
                    struct.pack_into("<Q", a, 0x448, B + 0x1A8 + rng.randrange(13) * ACT)
                bimg[o:o + ACT] = a
            efc_list = [rng.choice((-1, -1, 0, 1, 7, 20, 45, 61)) for _ in range(40)]
        bag = rng.randrange(3)
        pab = [bytes(rng.getrandbits(8) if rng.random() < 0.1 else 0 for _ in range(16)) for _ in range(3)]
        sel = bytes(rng.getrandbits(8) for _ in range(0x204))
        rolls = [rng.getrandbits(32) for _ in range(256)]  # enough for the random-ability loop
        if op != 10:
            if op not in (48, 73) and op not in m51.NAMES51 and op not in m63.NAMES63:
                a5 = rng.randrange(2)
            for buf in (act, act2):
                struct.pack_into("<Q", buf, 0x648, node)
            for k in range(13):  # Milestone 48: the image actors' own sprite objects in every op
                struct.pack_into("<Q", bimg, 0x1A8 + k * ACT + 0x648, obj_p + k * OBJ)
                # +0x8: every actor points at a MEMBER_STATUS (AddEnemyDropData reads the
                # party's; a null pointer would crash the original on the device)
                struct.pack_into("<Q", bimg, 0x1A8 + k * ACT + 0x8, ROSTER + (k % 24) * MEMBER)
            if op in (48, 53):  # some actors without a sprite object
                for k in range(13):
                    if rng.random() < 0.1:
                        struct.pack_into("<Q", bimg, 0x1A8 + k * ACT + 0x648, 0)
        if op != 10:
            obj_positions(op, bimg, objs, a2)
        if op == 73:  # MovePos(a1, x, y, frames, anim): targets near the object's position
            a1 = rng.randrange(13)
            ob = a1 * OBJ
            ox, oy = struct.unpack_from("<ff", objs, ob + 0x28)
            ox = int(ox) if abs(ox) < 1e9 else 0
            oy = int(oy) if abs(oy) < 1e9 else 0
            a3 = rng.choice((ox, ox, ox + rng.randrange(-40, 40), ox + rng.choice((-6, -5, 5, 6, 7, -7)),
                             rng.randrange(-1000, 1000), -0x80000000))
            a4 = rng.choice((oy, oy, oy + rng.randrange(-5, 5), rng.randrange(-500, 500)))
            a5 = rng.choice((-1, -1, -1, 0, 1, 5, 30, -3))
            a2 = rng.choice((0, 1, 9, 13, -1, -1))
        if op in m53.NAMES53:  # Milestone 53: the target window, its widget, the input
            a3, a4, a5, efc_list = m53.scene(ctx53, op, bimg, wins, objs, party_slots)
        if op in m54.NAMES54:  # Milestone 54: the menu pages, the bag, the stores
            a1, a3, a4, a5, x54 = m54.scene(ctx54, op, bimg, wins, roster, items, order51)
        x55 = None
        if op in m55.NAMES55:  # Milestone 55: the pages' widgets, input, queue, equipment
            a1, a3, a4, a5, efc_list, x54, x55 = m55.scene(ctx55, ctx54, op, bimg, wins, roster, items, order51, objs)
        if op not in m52.NAMES52:
            # Milestone 52: ChrActionProtection (kind 13, step 0) reads the actor at +0x4e8 and
            # +0x4e0 (null would read the ELF header at address 0): an actor with a kind-13 entry
            # (ResetAction drops back to the lower entries) gets itself there (deterministic: no
            # draw, the old cases' streams hold).
            for k in range(13):
                o = 0x1A8 + k * ACT
                if all(struct.unpack_from("<i", bimg, o + 0x508 + 32 * jj)[0] != 13 for jj in range(8)):
                    continue
                for f, fix in ((0x4E8, B + 0x1A8 + k * ACT), (0x4E0, 0)):
                    pv = struct.unpack_from("<Q", bimg, o + f)[0]
                    if pv and not (B + 0x1A8 <= pv < B + 0x1A8 + 13 * ACT and (pv - B - 0x1A8) % ACT == 0) or \
                            (f == 0x4E8 and not pv):
                        struct.pack_into("<Q", bimg, o + f, fix)
        struct.pack_into("<Q", bimg, 8, text_tab)  # BattleClass+8: the battle message table
        for k in range(13):  # +0x254 indexes it (ChrActionAttack): keep it inside
            bimg[0x1A8 + k * ACT + 0x254 + 1:0x1A8 + k * ACT + 0x254 + 4] = bytes(3)
        case = struct.pack("<iiiiiii", op, a1, a2, bag, a3, a4, a5) + b"".join(pab) + sel
        case += struct.pack("<QQQQQi", B, ROSTER, act_p, act2_p, obj_p, slots_here if op in (39, 42, 62, 65, 66, 69, 81) else party_slots)
        case += struct.pack("<i", len(rolls)) + struct.pack("<%dI" % len(rolls), *rolls)
        case += struct.pack("<i", len(efc_list)) + struct.pack("<%di" % len(efc_list), *efc_list)
        case += struct.pack("<i24i", party, *slots)
        case += struct.pack("<i", mover[0]) + mover[1]
        case += b"".join(roster) + bytes(act) + bytes(act2) + bytes(bimg) + bytes(objs)
        case += struct.pack("<Q", win_base) + bytes(wins) + b"".join(struct.pack("<ii", *it) for it in items)
        case += struct.pack("<Qi", wait_efc, m50[0]) + m50[1][:63].ljust(64, b"\0") + struct.pack("<3ii", *m50[2], m50[3])
        case += b"".join(struct.pack("<ii", *it) for it in m50[4])
        case += struct.pack("<16i", *order51)
        case += struct.pack("<QfQ", boss_efc, frame52, parts_p) + m52.parts_blob(parts_p)
        if op in m54.NAMES54 or op in m55.NAMES55:  # Milestone 54: the item store, operator new's slots, the globals
            case += struct.pack("<QQQii", ctx54.items_p, ctx54.newobj_p, ctx54.sb_vt, x54["adj"], x54["g169"])
            case += bytes(x54["items"]) + bytes(x54["newobj"])
            ext54[len(cases)] = x54
            x54["off"] = off54[0]
            off54[0] += m54.ISIZE + m54.NSIZE
        if x55 is not None:  # Milestone 55: GetItem's null flag, the scroll bar object, MenuClass +0x2b4
            case += struct.pack("<iQii", x55["gi"], ctx55.sb_obj, x55["bagfull"], x55["lang"])
            x54["m55"] = x55
            x55["off"] = off55[0]
            off55[0] += 4
        blob.write(case)
        # (Milestone 89: the images are kept zlib-compressed until their case runs: 40000 raw cases took ~13 GB.)
        cases.append((op, a1, a2, bag, pab, sel, rolls, zlib.compress(b"".join(roster), 1), zlib.compress(bytes(act), 1),
                      zlib.compress(bytes(bimg), 1), zlib.compress(bytes(act2), 1), (a3, a4, a5),
                      efc_list, (party, slots), mover, slots_here if op in (39, 42, 62, 65, 66, 69, 81) else party_slots,
                      zlib.compress(bytes(objs), 1), zlib.compress(bytes(wins), 1), items, m50, order51, frame52))
        if op50:
            rng.setstate(saved50)
    blob.close()
    # EMU_CANARY=1 runs the port's canary build (btlact_cases --canary: Rand shifted by one): it must mismatch.
    r = subprocess.run([cases_bin] + (["--canary"] if os.environ.get("EMU_CANARY") else []) + [boot_path, cin, cout],
                       capture_output=True, text=True)
    if r.returncode:
        print("emu_btlact: btlact_cases failed (%d): %s" % (r.returncode, r.stderr.strip()[-400:]))
        return 1
    port_f = open(cout, "rb")  # (mapped, not read: ~3 GB for 40000 cases)
    port = mmap.mmap(port_f.fileno(), 0, access=mmap.ACCESS_READ)
    port54 = open(cout + ".m54", "rb").read() if os.path.exists(cout + ".m54") else b""
    port55 = open(cout + ".m55", "rb").read() if os.path.exists(cout + ".m55") else b""
    REC50 = 12 + 8 + 4 * 24 + 2 * 24  # Milestone 50: money[3], the list's columns / count, ids, icons
    REC51 = 4 * 0x280 + 4 * 32  # Milestone 51: the bag counts and slots
    rec = 8 + 4 * 16 + 4 * 19 + 4 * 64 + 2 * ACT + 24 * MEMBER + 0x204 + BSIZE + 13 * OBJ + WSIZE + REC50 + REC51
    per, cover, mism = {}, {}, 0

    def call(op, a1, extra):
        if op == 7:
            e.call(SYM[op], B, act_p, act2_p, 1 if a1 else 0)
            return 0
        if op == 8:
            return e.call(SYM[op], B, act_p, act2_p, a1 & 0xFFFFFFFF) & 0xFFFFFFFF
        if op == 9:
            e.call(SYM[op], act_p)
            return 0
        if op == 10:
            e.call(SYM[op], B, act_p, a1, *[v & 0xFFFFFFFF for v in extra])
            return 0
        if op == 11:
            e.call(SYM[op], B, act_p, a1 & 0xFFFFFFFF, extra[0] & 1)
            return 0
        if op == 12:
            return e.call(SYM[op], B) & 0xFF
        if op == 13:
            e.call(SYM[op], B, act_p)
            return 0
        if op == 14:
            e.call(SYM[op], B, act_p, a1 & 0xFFFFFFFF)
            return 0
        if op in (15, 16):
            m = ROSTER + a1 * MEMBER if a1 >= 0 else 0
            e.call(SYM[op], 0, m, extra[0] & 0xFFFFFFFF, extra[1] & 1)
            return 0
        if op == 18:
            return e.call(SYM[op], B, act_p) & 0xFF
        if op == 19:
            return e.call(SYM[op], B) & 0xFF
        if op == 20:
            return e.call(SYM[op], B, act_p, act2_p) & 0xFFFFFFFF
        if op in (21, 22):
            e.call(SYM[op], B, mtab + a1 * 0x58, act_p, act2_p)
            return 0
        if op == 23:
            e.call(SYM[op], B, act_p, act2_p)
            return 0
        if op == 24:
            e.call(SYM[op], B, B + 0x1A8 + a1 * ACT)
            return 0
        if op == 25:
            return e.call(SYM[op], B, act_p, a1 & 0xFFFFFFFF, extra[0] & 0xFFFFFFFF) & 0xFF
        if op in (26, 27, 28, 31):
            e.call(SYM[op], B, act_p)
            return 0
        if op == 29:
            return e.call(SYM[op], B, B + 0x1A8 + a1 * ACT) & 0xFF
        if op == 30:
            return e.call(SYM[op], B, act_p, a1 & 0xFFFFFFFF) & 0xFF
        if op in (32, 34):
            e.call(SYM[op], B, act_p)
            return 0
        if op == 35:
            return e.call(SYM[op], B, act_p, a1 & 0xFFFFFFFF) & 0xFFFFFFFF
        if op == 36:
            return e.call(SYM[op], B) & 0xFF
        if op == 37:
            return e.call(SYM[op], B, act_p) & 0xFF
        if op == 38:
            return e.call(SYM[op], B) & 0xFF
        if op == 41:
            return e.call(SYM[op], B) & 0xFF
        if op == 43:
            e.call(SYM[op], B, B + 0x1A8 + a1 * ACT, extra[0] & 0xFFFFFFFF)
            return 0
        if op in (44, 45, 46, 47):
            e.call(SYM[op], B, B + 0x1A8 + a1 * ACT)
            return 0
        if op == 48:
            e.call(SYM[op], B, extra[0] & 0xFFFFFFFF, B + 0x1A8 + a1 * ACT,
                   B + 0x1A8 + extra[1] * ACT if extra[1] >= 0 else 0, extra[2] & 0xFFFFFFFF)
            return 0
        if op == 49:
            return e.call(SYM[op], B, B + 0x1A8 + a1 * ACT, B + 0x1A8 + extra[0] * ACT) & 0xFF
        if op == 50:
            return e.call(SYM[op], B, B + 0x1A8 + a1 * ACT) & 0xFF
        if op == 51:
            return e.call(SYM[op], B, B + 0x1A8 + a1 * ACT, extra[0] & 0xFFFFFFFF) & 0xFF
        if op == 52:
            return e.call(SYM[op], B, extra[0] & 0xFFFFFFFF, extra[1] & 0xFFFFFFFF) & 0xFF
        if op == 53:
            return e.call(SYM[op], B, act2_p, extra[0] & 0xFFFFFFFF, extra[1] & 0xFFFFFFFF,
                          B + 0x1A8 + a1 * ACT if a1 >= 0 else 0) & 0xFFFFFFFF
        if op in (54, 55):
            return e.call(SYM[op], B) & 0xFF
        if op in (57, 58):
            e.call(SYM[op], B)
            return 0
        if op == 56:
            return e.call(SYM[op], B, B + 0x1A8 + a1 * ACT) & 0xFF
        if op == 59:
            e.call(SYM[op], B, B + 0x1A8 + a1 * ACT)
            return 0
        if op == 60:
            return e.call(SYM[op], B, B + 0x1A8 + a1 * ACT, extra[0] & 0xFFFFFFFF, extra[1] & 1) & 0xFF
        if op == 61:
            e.call(SYM[op], B, B + 0x1A8 + a1 * ACT)
            return 0
        if op == 63:
            e.call(SYM[op], B, B + 0x100)
            return 0
        if op == 64:
            e.call(SYM[op], B)
            return 0
        if op in (65, 66):
            e.w32(G + 0x1A14C, extra[0])
            e.w32(slots_ptr, slots_now[0])
            r = e.call(SYM[op], B) & 0xFF
            e.w32(slots_ptr, party_slots)
            return r
        if op == 67:
            e.call(SYM[op], B, B + 0x1A8 + a1 * ACT)
            return 0
        if op == 73:
            return e.call(SYM[op], B, B + 0x1A8 + a1 * ACT, extra[0] & 0xFFFFFFFF, extra[1] & 0xFFFFFFFF,
                          extra[2] & 0xFFFFFFFF, a2 & 0xFFFFFFFF) & 0xFF
        if op == 74:
            e.call(SYM[op], B, extra[0] & 1)
            return 0
        if op == 75:
            e.call(SYM[op], B, B + 0x1A8 + a1 * ACT)
            return 0
        if op == 76:
            e.call(SYM[op], B, extra[0] & 1)
            return 0
        if op == 77:
            return e.call(SYM[op], B, B + 0x1A8 + a1 * ACT) & 0xFF
        if op == 78:
            e.call(SYM[op], B, extra[0] & 0xFFFFFFFF)
            return 0
        if op == 79:
            return e.call(SYM[op], B, B + 0x1A8 + a1 * ACT, extra[0] & 0xFFFFFFFF) & 0xFF
        if op == 80:
            return e.call(SYM[op], B, B + 0x1A8 + a1 * ACT, mtab + extra[0] * 0x58) & 0xFFFFFFFF
        if op in (82, 83, 89, 90, 92, 93) or op in m52.NAMES52:
            e.call(SYM[op], B, B + 0x1A8 + a1 * ACT)
            return 0
        if op in m55.NAMES55:
            return m55.call(e, ctx55, op, a1, extra)
        if op in m63.NAMES63:
            return m63.call(e, op, B, ACT, a1, extra)
        if op == 105:
            return e.call(SYM[op], B) & 0xFF
        if op == 107:
            e.call(SYM[op], B)
            return 0
        if op == 106:
            return e.call(SYM[op], B, extra[0] & 0xFFFFFFFF) & 0xFF
        if op == 108:
            return e.call(SYM[op], B, extra[0] & 0xFFFFFFFF) & 0xFF
        if op == 109:
            e.call(SYM[op], B, extra[0] & 1, extra[1] & 1)
            return 0
        if op == 110:
            e.call(SYM[op], B)
            return 0
        if op == 111:
            e.call(SYM[op], B, extra[0] & 0xFFFFFFFF, extra[1] & 1)
            return 0
        if op == 112:
            return e.call(SYM[op], G + 0x34460, extra[0] & 0xFFFFFFFF, extra[1] & 0xFFFFFFFF, extra[2] & 0xFFFFFFFF,
                          a1 & 1) & 0xFF
        if op == 113:
            return e.call(SYM[op], G + 0x34460, extra[0] & 0xFFFFFFFF, extra[1] & 0xFFFFFFFF) & 0xFF
        if op == 84:
            return e.call(SYM[op], B, B + 0x1A8 + a1 * ACT, extra[0] & 0xFFFFFFFF) & 0xFF
        if op == 85:
            return e.call(SYM[op], B, B + 0x1A8 + a1 * ACT, mtab + extra[0] * 0x58) & 0xFF
        if op == 86:
            return e.call(SYM[op], G, extra[0] & 0xFFFFFFFF, extra[1] & 0xFFFFFFFF) & 0xFFFFFFFF
        if op in (87, 88):
            return e.call(SYM[op], B, B + 0x1A8 + a1 * ACT, B + 0x1A8 + extra[1] * ACT, extra[2] & 1) & 0xFF
        if op == 91:
            e.call(SYM[op], B, B + 0x1A8 + a1 * ACT, mtab + extra[0] * 0x58)
            return 0
        if op in (39, 42, 62, 68, 69, 70, 71, 72, 81):
            e.w32(G + 0x1A14C, extra[0])
            e.w32(slots_ptr, slots_now[0])  # the party-slot count global (GOT 0x45ca60)
            e.call(SYM[op], B)
            e.w32(slots_ptr, party_slots)
            return 0
        if op == 40:
            e.call(SYM[op], B, B + 0x1A8 + a1 * ACT, extra[0] & 0xFFFFFFFF)
            return 0
        if op == 33:
            e.call(SYM[op], B, act_p, a1 & 1)
            return 0
        if op == 17:  # the opcode handler inside MoveScript: x20 the script line, x19 FieldClass
            e.uc.mem_write(line_p, bytes([0x13, a1 & 0xFF, 0, 0]))
            e.uc.reg_write(UC_ARM64_REG_X20, line_p)
            e.uc.reg_write(UC_ARM64_REG_X19, field_p)
            sp = emu_core.STACK - 0x1000
            e.uc.reg_write(emu_core.UC_ARM64_REG_SP, sp)
            e.w64(sp + 0x58, emu_core.RET)  # MoveScript's saved x30: the tail call returns here
            e.uc.reg_write(emu_core.UC_ARM64_REG_LR, emu_core.RET)
            stop = 0x3D58A8 if a1 == -1 else emu_core.RET
            e.uc.ctl_remove_cache(stop, stop + 4)
            e.uc.emu_start(0x3D3088, stop, timeout=20_000_000)
            return 0
        if op in (1, 4, 5):
            e.call(SYM[op], B, act_p, a1 & 0xFFFFFFFF)
            return 0
        if op == 2:
            e.call(SYM[op], B, act_p)
            return 0
        if op == 3:
            return e.call(SYM[op], B, act_p) & 0xFFFFFFFF
        return e.call(SYM[op], G, a1 & 0xFFFFFFFF) & 0xFFFFFFFF
    zero_counts = bytes(4 * 0x280)
    zero_list = bytes(0x185BC - 0x17650)
    zero_order = bytes(4 * 0x280)
    for i, (op, a1, a2, bag, pab, sel, rolls, roster, act, bimg, act2, extra, efc_list, ps, mover, sl, objs, wins,
            items, m50, order51, frame52) in enumerate(cases):
        roster_all = zlib.decompress(roster)
        roster = [roster_all[k * MEMBER:(k + 1) * MEMBER] for k in range(24)]
        act, bimg, act2, objs, wins = (zlib.decompress(x) for x in (act, bimg, act2, objs, wins))
        slots_now[0] = sl
        msave = None
        if mover[0] >= 0:
            msave = bytes(e.uc.mem_read(mtab + mover[0] * 0x58, 0x58))
            # (Milestone 51: the record keeps its +0 name, "G<id>" like the port's MagicName)
            e.uc.mem_write(mtab + mover[0] * 0x58, msave[:8] + mover[1][8:] if op in m51.NAMES51 or op in m52.NAMES52 or op in m63.NAMES63 else mover[1])
        e.w32(G + 0x21424, ps[0])
        e.uc.mem_write(G + 0x21428, struct.pack("<24i", *ps[1]))
        e.uc.mem_write(ROSTER, b"".join(roster))
        e.w32(G + 0x21730, bag)
        for k in range(3):
            e.uc.mem_write(G + 0x214F4 + 16 * k, pab[k])
        e.uc.mem_write(SEL, sel)
        e.uc.mem_write(G + 0x21400, bytes(32))
        e.uc.mem_write(G + 0x4DEB4, struct.pack("<5i", *[10] * 5))
        e.uc.mem_write(G + 0x21524, b"\x02\0\0\0")
        e.w32(G + 8, a2)
        e.w32(G + 0x1A158, extra[2] & 1 if op in (62, 72) or op >= 74 else 0)  # the cursor memory config
        e.uc.mem_write(win_base, wins)
        e.uc.mem_write(counts_p, zero_counts)
        for iid, cnt in items:
            e.w32(counts_p + 4 * iid, cnt)
        e.uc.mem_write(order_p, zero_order)
        e.uc.mem_write(order_p, struct.pack("<16i", *order51))
        e.uc.mem_write(boss_efc, bytes(0x100))
        e.uc.mem_write(boss_efc + 0x34, struct.pack("<f", frame52))
        e.uc.mem_write(act_p, act)
        e.uc.mem_write(act2_p, act2)
        e.uc.mem_write(B, bimg)
        e.uc.mem_write(obj_p, objs)
        e.uc.mem_write(mgr, bytes(0x200))
        e.uc.mem_write(node, bytes(0x200))
        for z in (wait_efc, old_efc):
            e.uc.mem_write(z, bytes(0x100))
        e.uc.mem_write(efc_mgr, bytes(0x40))
        if op == 82:  # the effect manager's list around the released effect (presentation memory)
            r50 = random.Random(i)
            e.w64(efc_mgr, old_efc if r50.random() < 0.5 else 0)
            e.w64(efc_mgr + 8, old_efc if r50.random() < 0.5 else 0)
            e.w64(old_efc + 8, wait_efc + 0x80 if r50.random() < 0.5 else 0)
            e.w64(old_efc + 0x10, wait_efc + 0xC0 if r50.random() < 0.5 else 0)
        e.w32(G + 0xC, m50[0])
        e.uc.mem_write(menu_txt, m50[1][:63].ljust(64, b"\0"))
        e.uc.mem_write(G + 0x21488, struct.pack("<3i", *m50[2]))
        e.uc.mem_write(G + 0x17650, zero_list)
        e.w32(G + 0x17654, m50[3])
        for j, (lid, lic) in enumerate(m50[4]):
            e.w32(G + 0x1766C + 4 * j, lid)
            e.uc.mem_write(G + 0x1806C + 2 * j, struct.pack("<H", lic & 0xFFFF))
        e.w64(mgr + 0x10, node)
        if op != 10:
            e.uc.mem_write(node + 0x8E, bytes([extra[2] & 1]))
        e.uc.mem_write(touch_p + 6, bytes([(extra[1] >> 1) & 1]))
        e.uc.mem_write(touch_p + 0x10, bytes([extra[1] & 1]))
        e.uc.mem_write(touch_p + 4, bytes([(extra[1] >> 2) & 1]))
        e.uc.mem_write(touch_p + 0x14, bytes([(extra[1] >> 3) & 1]))
        e.w32(touch_p + 8, extra[2] >> 1 if op in m53.NAMES53 or op in m55.NAMES55 else 0)
        if op in m54.NAMES54 or op in m55.NAMES55:
            x54 = ext54[i]
            e.uc.mem_write(ctx54.items_p, bytes(x54["items"]))
            e.uc.mem_write(ctx54.newobj_p, bytes(x54["newobj"]))
            e.w32(ctx54.adj_p, x54["adj"])
            e.w32(G + 0x169D0, x54["g169"])
            state["newobj"] = 0
        state["gi"] = 0
        if op in m55.NAMES55:
            x55 = ext54[i]["m55"]
            state["gi"] = x55["gi"]
            e.w32(G + m55.MENU + m55.BAGFULL, x55["bagfull"])
            e.w32(G + 0xC, x55["lang"])  # GameClass+0xc: the language (IsSmallFontUseLanguage)
        state["op"] = op
        if os.environ.get("EMU_DBG") and int(os.environ["EMU_DBG"]) == i:
            ao = 0x1A8 + a1 * ACT
            mid_d = struct.unpack_from("<i", bimg, ao + 0x46C)[0]
            print("dbg case %d op %d a1 %d +0x468 %d +0x46c %d mover %d step %d +36 %d" % (
                i, op, a1, struct.unpack_from("<i", bimg, ao + 0x468)[0], mid_d, mover[0],
                struct.unpack_from("<i", bimg, ao + 0x510 + 32 * struct.unpack_from("<i", bimg, ao + 0x608)[0])[0],
                e.r16s(mtab + mid_d * 0x58 + 0x36) if 0 <= mid_d < 600 else -999))
            print("dbg queue", struct.unpack_from("<13i", bimg, 0x8138), "acts", [
                (bimg[0x1A8 + k * ACT], struct.unpack_from("<i", bimg, 0x1A8 + k * ACT + 0x608)[0],
                 struct.unpack_from("<i", bimg, 0x1A8 + k * ACT + 0x508 + 32 * max(0, min(7, struct.unpack_from("<i", bimg, 0x1A8 + k * ACT + 0x608)[0])))[0],
                 hex(struct.unpack_from("<Q", bimg, 0x1A8 + k * ACT + 0x4E8)[0])) for k in range(13)])
            j_d = struct.unpack_from("<i", bimg, ao + 0x608)[0]
            print("dbg m52 j %d entry %s +0x7e9c %d +0x7ea0 %s" % (
                j_d, struct.unpack_from("<6i", bimg, ao + 0x508 + 32 * j_d), struct.unpack_from("<i", bimg, 0x7E9C)[0],
                [(struct.unpack_from("<Q", bimg, 0x7EA0 + 8 * k)[0] - B - 0x1A8) / ACT for k in range(3)]))
            n_d = struct.unpack_from("<i", bimg, 0x7F08)[0]
            print("dbg list", n_d, [((struct.unpack_from("<Q", bimg, 0x7F10 + 8 * k)[0] - B - 0x1A8) // ACT,
                                     (struct.unpack_from("<Q", bimg, 0x7F80 + 8 * k)[0] - B - 0x1A8) // ACT) for k in range(max(0, min(n_d, 14)))],
                  "bc", [hex(struct.unpack_from("<I", bimg, 0x1A8 + k * ACT + 0xBC)[0]) for k in range(13)],
                  "b8", [hex(struct.unpack_from("<I", bimg, 0x1A8 + k * ACT + 0xB8)[0]) for k in range(13)],
                  "side", [struct.unpack_from("<i", bimg, 0x1A8 + k * ACT + 0x14)[0] for k in range(13)],
                  "rolls", rolls[:6], "mover", mover[1].hex() if mover[0] >= 0 else None)
        if op in (47, 48, 53):  # the sprite object's size (CreateTargetIDList; the objects carry it too)
            e.uc.mem_write(node + 0x64, struct.pack("<ff", float(a2 & 0xFFFF), float((a2 >> 16) & 0xFFFF)))
        state["rolls"], state["used"], state["bounds"], state["status"] = rolls, 0, [], []
        state["efc"], state["efc_used"], state["calls"] = efc_list, 0, []
        ret = 0
        try:
            ret = call(op, a1, extra)
        except Exception as ex:  # noqa: BLE001 -- report the faulting case
            print("emu_btlact: case %d %s(%d, %d) faulted in the original: %s at pc %#x" %
                  (i, NAMES[op], a1, a2, ex, e.uc.reg_read(emu_core.UC_ARM64_REG_PC)))
            if os.environ.get("EMU_CALLS"):
                print("  calls", state["calls"], "lr %#x" % e.uc.reg_read(emu_core.UC_ARM64_REG_LR), "extra", extra)
            mism += 1
            if msave is not None:
                e.uc.mem_write(mtab + mover[0] * 0x58, msave)
            continue
        if False:
            pass
        if msave is not None:
            e.uc.mem_write(mtab + mover[0] * 0x58, msave)
        ret = ret - (1 << 32) if ret & 0x80000000 else ret
        e_act = bytearray(e.uc.mem_read(act_p, ACT))
        e_act2 = bytes(e.uc.mem_read(act2_p, ACT))
        e_ros = bytes(e.uc.mem_read(ROSTER, 24 * MEMBER))
        e_sel = bytes(e.uc.mem_read(SEL, 0x204))
        e_bat = bytes(e.uc.mem_read(B, BSIZE))
        p = port[i * rec:(i + 1) * rec]
        if i % 512 == 511 and hasattr(port, "madvise"):  # (drop the mapped pages already compared from the RSS)
            done = ((i + 1) * rec) & ~(mmap.PAGESIZE - 1)
            port.madvise(mmap.MADV_DONTNEED, 0, done)
        p_ret, p_used = struct.unpack_from("<ii", p, 0)
        p_bounds = list(struct.unpack_from("<16i", p, 8))
        p_st = struct.unpack_from("<19i", p, 8 + 64)
        o = 8 + 64 + 76
        p_cl = struct.unpack_from("<64i", p, o)
        o += 256
        p_act = bytearray(p[o:o + ACT])
        p_act2 = p[o + ACT:o + 2 * ACT]
        o += 2 * ACT
        p_ros = p[o:o + 24 * MEMBER]
        p_sel = p[o + 24 * MEMBER:o + 24 * MEMBER + 0x204]
        p_bat = p[o + 24 * MEMBER + 0x204:o + 24 * MEMBER + 0x204 + BSIZE]
        p_obj = p[o + 24 * MEMBER + 0x204 + BSIZE:o + 24 * MEMBER + 0x204 + BSIZE + 13 * OBJ]
        p_win = p[o + 24 * MEMBER + 0x204 + BSIZE + 13 * OBJ:o + 24 * MEMBER + 0x204 + BSIZE + 13 * OBJ + WSIZE]
        p_50 = p[o + 24 * MEMBER + 0x204 + BSIZE + 13 * OBJ + WSIZE:o + 24 * MEMBER + 0x204 + BSIZE + 13 * OBJ + WSIZE + REC50]
        p_51 = p[o + 24 * MEMBER + 0x204 + BSIZE + 13 * OBJ + WSIZE + REC50:]
        e_51 = bytes(e.uc.mem_read(counts_p, 4 * 0x280)) + bytes(e.uc.mem_read(order_p, 4 * 32))
        e_50 = bytes(e.uc.mem_read(G + 0x21488, 12)) + bytes(e.uc.mem_read(G + 0x17650, 8)) + \
            bytes(e.uc.mem_read(G + 0x1766C, 4 * 24)) + bytes(e.uc.mem_read(G + 0x1806C, 2 * 24))
        e.w32(G + 0xC, 0)
        e_win = bytes(e.uc.mem_read(win_base, WSIZE))
        e_obj = bytes(e.uc.mem_read(obj_p, 13 * OBJ))
        if p_obj != e_obj:
            dj = [j for j in range(len(p_obj)) if p_obj[j] != e_obj[j]][:6]
            obj_diff = "sprite object bytes %s" % [hex(j) for j in dj]
        else:
            obj_diff = None
        e_act[0x648:0x650] = p_act[0x648:0x650] = bytes(8)  # the object-manager slot (PLATFORM)
        diffs = [obj_diff] if obj_diff else []
        if p_51 != e_51:
            diffs.append("bag counts / slots words %s" % [hex(j) for j in range(0, len(e_51), 4) if p_51[j:j + 4] != e_51[j:j + 4]][:8])
        if p_50 != e_50:
            diffs.append("money / menu list bytes %s" % [hex(j) for j in range(len(e_50)) if p_50[j] != e_50[j]][:8])
            if os.environ.get("EMU_CALLS"):
                print("  list port", struct.unpack_from("<2i8i", p_50, 12), "emu", struct.unpack_from("<2i8i", e_50, 12))
        if op in m55.NAMES55:  # Milestone 55: MenuClass +0x2b4
            o55 = ext54[i]["m55"]["off"]
            pb, eb = struct.unpack_from("<i", port55, o55)[0], e.r32(G + m55.MENU + m55.BAGFULL)
            if pb != eb:
                diffs.append("MenuClass +0x2b4 port %d emu %d" % (pb, eb))
        if op in m54.NAMES54 or op in m55.NAMES55:  # Milestone 54: the item store and operator new's slots
            o54 = ext54[i]["off"]
            p54 = port54[o54:o54 + m54.ISIZE + m54.NSIZE]
            e54 = bytes(e.uc.mem_read(ctx54.items_p, m54.ISIZE)) + bytes(e.uc.mem_read(ctx54.newobj_p, m54.NSIZE))
            if p54 != e54:
                diffs.append("item store / new objects bytes %s" % [hex(j) for j in range(len(e54)) if j >= len(p54) or p54[j] != e54[j]][:6])
        if p_win != e_win:
            diffs.append("window bytes %s" % [hex(j) for j in range(WSIZE) if p_win[j] != e_win[j]][:6])
        e_bounds = (state["bounds"] + [0] * 16)[:16]
        if p_bounds != e_bounds:
            diffs.append("Rand bounds port %s emu %s" % (p_bounds[:p_used], state["bounds"]))
        if list(p_st[1:1 + p_st[0]]) != state["status"]:
            diffs.append("SetMagicStatus port %s emu %s" % (list(p_st[1:1 + p_st[0]]), state["status"]))
        if list(p_cl[1:1 + min(63, p_cl[0])]) != state["calls"][:63] or p_cl[0] != len(state["calls"]):
            diffs.append("effect calls port %s emu %s" % (list(p_cl[1:1 + p_cl[0]]), state["calls"]))
        if p_act2 != e_act2:
            dj = [j for j in range(0, ACT, 4) if p_act2[j:j + 4] != e_act2[j:j + 4]][:6]
            diffs.append("target BTLACT words %s" % ["%#x port %#x emu %#x" % (j, struct.unpack_from("<I", p_act2, j)[0],
                                                                              struct.unpack_from("<I", e_act2, j)[0]) for j in dj])
        # SetBtlEquipParam's scratch item pointers (+0x8198 / +0x81a0, absolute
        # item-table addresses) are not modelled (summary 32).
        p_bat = p_bat[:0x8198] + bytes(16) + p_bat[0x81A8:]
        e_bat = e_bat[:0x8198] + bytes(16) + e_bat[0x81A8:]
        if p_bat != e_bat:
            dj = [j for j in range(BSIZE) if p_bat[j] != e_bat[j]][:6 if not os.environ.get("EMU_CASE") else 60]
            diffs.append("BattleClass bytes %s" % ["%#x port %#x emu %#x was %#x" % (j, p_bat[j], e_bat[j], bimg[j]) for j in dj])
        if p_ret != ret:
            diffs.append("ret port %d emu %d" % (p_ret, ret))
        if p_used != state["used"]:
            diffs.append("rand calls port %d emu %d" % (p_used, state["used"]))
        if p_act != e_act:
            dj = [j for j in range(0, ACT, 4) if p_act[j:j + 4] != e_act[j:j + 4]][:6]
            diffs.append("BTLACT words %s" % ["%#x port %#x emu %#x" % (j, struct.unpack_from("<I", p_act, j)[0],
                                                                       struct.unpack_from("<I", e_act, j)[0]) for j in dj])
        if p_ros != e_ros:
            diffs.append("roster bytes %s" % [(j // MEMBER, hex(j % MEMBER)) for j in range(24 * MEMBER) if p_ros[j] != e_ros[j]][:6])
        if p_sel != e_sel:
            diffs.append("select list bytes %s" % [hex(j) for j in range(0x204) if p_sel[j] != e_sel[j]][:6])
        c = cover.setdefault(op, {})
        if op in (2, 5):
            mask = struct.unpack_from("<i", e_act, 0x160)[0]
            c["hands %d" % mask] = c.get("hands %d" % mask, 0) + 1
        if op == 5:
            c["timer set"] = c.get("timer set", 0) + (e_act[0xB4] & 1)
            c["critical"] = c.get("critical", 0) + bool(struct.unpack_from("<I", e_act, 0xB8)[0] & (1 << 29))
            c["random abilities"] = c.get("random abilities", 0) + (state["used"] > 0)
        if op == 7:
            tbc = struct.unpack_from("<I", e_act2, 0xBC)[0]
            key = "miss" if tbc & 2 and not struct.unpack_from("<I", act2, 0xBC)[0] & 2 else "hit"
            c[key] = c.get(key, 0) + 1
            c["roll"] = c.get("roll", 0) + (10000 in state["bounds"])
            c["status roll"] = c.get("status roll", 0) + (99 in state["bounds"])
            sc0 = struct.unpack_from("<I", act, 0xC0)[0]
            c["MP form"] = c.get("MP form", 0) + (key == "hit" and bool(sc0 & 0x20))
            c["swap"] = c.get("swap", 0) + (key == "hit" and bool(sc0 & 0x1FF80 & 0xFFFF00FF))
            c["src changed"] = c.get("src changed", 0) + (bytes(e_act) != act)
        if op == 8:
            c["negative"] = c.get("negative", 0) + (ret < 0)
            c["zero"] = c.get("zero", 0) + (ret == 0)
            c["positive"] = c.get("positive", 0) + (ret > 0)
        if op == 10:
            c["statuses"] = c.get("statuses", 0) + bool(state["status"])
            c["agi roll"] = c.get("agi roll", 0) + (state["used"] > 0)
        if op == 11:
            c["queue full"] = c.get("queue full", 0) + (-1 not in struct.unpack_from("<13i", bimg, 0x8138) and
                                                        struct.unpack_from("<i", act, 4)[0] not in struct.unpack_from("<13i", bimg, 0x8138))
            c["counter flag"] = c.get("counter flag", 0) + bool(struct.unpack_from("<I", e_bat, 0x7DF0)[0] & 0x10000 and
                                                               not struct.unpack_from("<I", bimg, 0x7DF0)[0] & 0x10000)
        if op == 12:
            c["shown"] = c.get("shown", 0) + (ret == 1)
            c["hurt"] = c.get("hurt", 0) + (499 in state["calls"])
            c["wait set"] = c.get("wait set", 0) + (struct.unpack_from("<i", e_bat, 0x7DF8)[0] != struct.unpack_from("<i", bimg, 0x7DF8)[0])
        if op == 4:
            c["over 9999"] = c.get("over 9999", 0) + (abs(struct.unpack_from("<i", e_act, 0xC8)[0]) >= 9999)
        t = per.setdefault(op, [0, 0])
        t[0] += 1
        if diffs:
            t[1] += 1
            mism += 1
            if mism <= 10:
                print("emu_btlact: MISMATCH case %d %s(%d, %d): %s" % (i, NAMES[op], a1, a2, "; ".join(diffs)))
                if os.environ.get("EMU_CALLS"):
                    print("  calls", state["calls"], "efc", efc_list[:6], "extra", extra)
                    if op in m54.NAMES54:
                        ma = struct.unpack_from("<Q", bimg, 0x6E20)[0] - B
                        print("  m54 kind %d count %d ids %s en %s act %#x c3 %#x b4 %#x mp %d who %d" % (
                            struct.unpack_from("<i", bimg, 0x6E18)[0], struct.unpack_from("<i", bimg, 0x6FC8)[0],
                            struct.unpack_from("<4i", bimg, 0x6FCC), bimg[0x79CC:0x79D0].hex(), ma, bimg[ma + 0xC3],
                            struct.unpack_from("<I", bimg, ma + 0xB4)[0], struct.unpack_from("<i", bimg, ma + 0x38)[0],
                            struct.unpack_from("<i", bimg, ma + 0x10)[0]))

    for op in sorted(per):
        cov = ", ".join("%s %d" % kv for kv in sorted(cover.get(op, {}).items()))
        print("emu_btlact: %-22s %5d cases, %d mismatches%s" % (NAMES[op], per[op][0], per[op][1],
                                                               " (" + cov + ")" if cov else ""))
    for name, (lo, hi) in ranges.items():
        n = (hi - lo) // 4
        hit = sum(1 for a in range(lo, hi, 4) if a in seen)
        missing = [hex(a) for a in range(lo, hi, 4) if a not in seen]
        if os.environ.get("EMU_MISSING"):
            print("emu_btlact: missing", name, " ".join(missing))
        # 0x39f7c0..0x39f7c8 cannot run (x25 == src is ruled out by the +0x4 check
        # before it); 0x39b210..0x39b218 is the object manager's list (PLATFORM).
        print("emu_btlact: coverage %-22s %d / %d instructions%s" % (name, hit, n,
              (" (not run: %s)" % " ".join(missing[:12])) if missing else ""))
    print("emu_btlact: %d cases, %d mismatches" % (len(cases), mism))
    return 1 if mism else 0


if __name__ == "__main__":
    sys.exit(main())
