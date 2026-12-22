// btlact_cases.cpp -- the C++ side of tools/parity/emu_btlact.py: runs the
// port's party BTLACT code (game/battle_core.cpp: SetBtlPlayerParam,
// SetMemberStatus, SetBtlEquipParam, CalcMyTimer, AddDamageHP,
// CalcParamLimitAdjust; Milestone 33: SetNormalPhysicAttack,
// CalcPhysicAttackDmg, BTLACT::Init, SetBtlEnemyParam) on cases the emulator
// also runs.
//
//   btlact_cases <boot_data.dat> <cases.bin> <out.bin>
//   Each case (little endian):
//     s32 op, a1, a2, bag, a3, a4, a5; u8 party_ability[3][16];
//     u8 select_list[0x204]; u64 battle_base, roster_base; s32 party_slots;
//     s32 n_rand, u32 rand[n]; s32 n_efc, s32 efc[n] (effect lengths, -1 none);
//     s32 party, s32 party_slots[24]; s32 magic_id (-1 none), u8 magic[0x58]: a
//     synthetic record written over that magic for the case (restored after);
//     u8 roster[24][0x4c4]; u8 act[0x840];
//     u8 act2[0x840]; u8 battle[0x8bd0]
//   op 1 SetMemberStatus(act, a1)  2 SetBtlEquipParam(act)  3 CalcMyTimer(act)
//      4 AddDamageHP(act, a1)  5 SetBtlPlayerParam(act, a1) with GameClass+8 = a2
//      6 CalcParamLimitAdjust(a1)  7 SetNormalPhysicAttack(act, act2, a1 != 0)
//      8 CalcPhysicAttackDmg(act, act2, a1)  9 InitAct(act)
//      10 SetBtlEnemyParam(act, a1, a3, a4, a5)  11 SetStartAction(act, a1, a3 != 0)
//      12 DamageActionExec()  13 SetChrStatusNoDisp(act)  14 SetUseWeaponParam(act, a1)
//      15 SetMemberHp(roster[a1] or null for -1, a3, a4 != 0)  16 SetMemberMp(same)
//      17 EventRecover(a1) (MoveScript opcode 0x13)  18 ReflectionDamageOne(act)
//      19 ReflectionDamage()  20 CalcMagicDmg(act, act2) (ret)  21 CalcMagicHpDamage(magic a1, act, act2)
//      22 CalcMagicMpDamage(magic a1, act, act2)  23 SetMagicDamage(act, act2)
//      24 ClearCommand(image actor a1)  25 SetMagicStatus(act, a1, a3) (ret)  26 ClsStatus(act)
//      27 InitATBWait(act)  28 ClsChrGuard(act)  29 AddStatus(image actor a1) (ret)
//      30 AddSlowlyStone(act, a1) (ret)  31 ClsDeadChrStatus(act)  32 ResetAction(act)
//      33 DeadBtlCharacter(act, a1 != 0); a5 bit 0 = the sprite object's +0x8e (not op 10)
//      34 ReturnBtlCharacter(act)  35 CheckMagicStatusInterval(act, a1) (ret)  36 CheckChrStatusInterval() (ret)
//      37 CheckEnemyAutoAction(act) (ret)  38 CheckBattleEnd() (ret)  39 BattleScaduleMain() with wait mode a3
//      40 SetCommand(image actor a1, a3)  41 ChrActionExec() (ret)  42 BattleScadule() with wait mode a3
//      43 SetPlayAction(image actor a1, a3)  44 EneActionStart(image actor a1)
//      45 ChrActionEnd(image actor a1)  46 ChrActionStart(image actor a1)
//      47 ChrActionAttack(image actor a1)  48 SetAtkTargetBuf(a3, image actor a1, image actor a4 or
//      null, a5)  49 CheckProtect(image actors a1, a3) (ret)  50 CheckClitical(image actor a1) (ret)
//      51 SetTarget(image actor a1, a3) (ret)  52 SetRandomTarget(a3, a4) (ret)
//      53 CreateTargetIDList(act2 as the id array, a3, a4, image actor a1 or null) (ret)
//      (47 / 48 / 53: the sprite objects' size a2 = w | h << 16)
//      54 IsBtlWait() (ret)  55 IsChrAction() (ret)  56 CheckPlayerAutoCommand(image actor a1) (ret)
//      57 TopMessageExec()  58 BtlBgExec()  59 SetPlayerBasePos(image actor a1) with GameClass+8 = a2
//      60 MoveBasePos(image actor a1, a3, a4 != 0) (ret); ops 54 / 57: the touch bytes from a4
//      61 ChrActionMoveBasePos(image actor a1)
//      62 BattleMain() with wait mode a3  63 ShakeExec(battle +0x100)  64 StatusDispExec()
//      65 CheckEscape() (ret) with wait mode a3  66 IsEscapeOK() (ret)  67 StartBattleMenu(image actor a1)
//      68 BattleScaduleLose()  69 BattleScaduleEscape()  70 BattleScaduleEnd()  71 BattleScaduelTelepo()
//      72 BattleMenuExec() (cursor memory a5)  73 MovePos(image actor a1, a3, a4, a5, a2) (ret)
//      74 EndBattleMenu(a3 != 0)  75 CheckBattleMenuCommand(image actor a1)  76 StartSelectCommand(a3 != 0)
//      77 SetAutoModeCommand(image actor a1) (ret)  78 StartSelectTarget(a3)
//      79 IsAbilityUse(image actor a1, a3) (ret)  80 GetMagicUseLostValue(image actor a1, magic a3) (ret)
//      (ops 72 / 74..80: the cursor memory a5)
//      81 BattleScaduleWin()  82 SetChrWaitAnim(image actor a1)  83 SetChrStatusDisp(image actor a1)
//      84 IsMagicUse(image actor a1, a3) (ret)  85 CalcMagicUseLostValue(image actor a1, magic a3) (ret)
//      86 AddItem(a3, a4) (ret)  87 IsMagicHit(image actors a1, a4, a5 & 1) (ret)
//      88 CheckRefrec(image actors a1, a4) (ret)  89 SetMagicHit(image actor a1)
//      90 SetTargetMagicDamage(image actor a1)  91 SetMagicTarget(image actor a1, magic a3)
//      92 ChrActionMagic(image actor a1)  93 ChrActionMagicUse(image actor a1)
//      94..104 the Milestone 52 handlers on image actor a1: ChrActionPlayMagicEffect,
//      ChrActionProtection, ChrActionRibra, EneActionTransform, EneActionReturn, EneActionDead,
//      EneActionBossDead, EneActionZanntetuDead, EneActionSwap, ActionMyExprosion,
//      ActionChainExprosion
//      105 SelectTargetExec() (ret)  106 SetSelectTarget(a3) (ret)  107 ChangeTargetOne_or_All()
//      108 InitTargetCursor(a3) (ret)  109 StartBattleMenuSkill(a3 & 1, a4 & 1)  110 CheckBattleMenuSkill()
//      111 StartBattleMenuEquipChange(a3, a4 & 1)  112 MenuClass::IsEquip(a3, a4, a5, a1 & 1) (ret)
//      113 MenuClass::IsPartEquip(a3, a4) (ret)
//      114 SetBtlPlayerCommand()  115 BattleMenuMain()  116 BattleMenuSkill()  117 BattleMenuItem()
//      118 BattleMenuEquipChange()  119 IsMenuQueueSetting(image actor a1) (ret)  120 SelectItem(a3, a4 & 1)
//      (ret)  121 MenuClass::Equip(a3, a4, a5) (ret)
//      122 CalcNormalMagicAttackDmg(image actors a1, a4, a5 & 1, a3) (ret)
//      123 SetNormalMagicAttack(image actors a1, a4, a5 & 1, a5 & 2, a3)
//      124 SetTargetNormalPhysicAttack(image actor a1, a5 & 1)
//      125 SetTargetNormalMagicAttack(image actor a1, a5 & 1, a5 & 2, a3)  126 SetActionMagicAttack(image actor a1)
//      (Milestone 55: ops 114..121 carry the Milestone 54 ext, then s32 GetItem's null flag, u64 the
//      scroll bar object, s32 MenuClass +0x2b4, s32 GameClass+0xc (+0x2b4 written to <out.bin>.m55 per case); touch word +8 =
//      a5 >> 1; operator new hands out 16 slots)
//      (Milestone 54: ops 108..113 add, after the sprite parts, u64 the item store / operator new's
//      slots / the scroll bars' vtable, s32 s_ListRowCountAdj, GameClass+0x169d0, u8 store[0x2400],
//      u8 slots[0x600]; both regions are written to <out.bin>.m54 per case)
//      (Milestone 53: the target widgets at windows +0xa00 ([+0x6e70]); touch word +8 = a5 >> 1)
//      (Milestone 52: after the bag slots, u64 BossDead's effect object, f32 its +0x34 frame,
//      u64 the sprite parts' address and u8 parts[0x1a0] (mapped; objects' +0x98 point at it))
//      (Milestone 51: after the menu list, s32 the bag slots [GameClass+0x25340][0..16); the
//      output adds the bag counts [0x280] and slots [0..32))
//      (Milestone 50: after the bag pairs, u64 the wait effect object, s32 GameClass+0xc, char[64]
//      the menu text [0x150], s32 money[3], s32 the menu list count and (id, icon) x 8; the output
//      adds money[3], the list's columns / count, ids[24], icons[24])
//      (Milestone 49: after the objects, u64 the windows' address, u8 windows[0xc00 from Milestone 53; 0xa00 before] (mapped
//      from op 62 on, also in the output after the objects), s32 (item id, bag count) x 8)
//      (Milestone 48: the sprite objects are mapped in every op; act2 from op 62 on)
//      (Milestone 47: after the act address, u64 the addresses `act2` and the sprite objects
//      (13 x 0x200 bytes, after the battle image in the case and the output) stand for;
//      ops 62..67 map act2 (the menu widgets) and the objects as Battle::mem; the touch
//      bytes +0x10 / +6 / +4 / +0x14 are a4 bits 0..3; 64 call records)
//      (Milestone 46: after battle_base / roster_base, u64 the address `act` stands for)
//   Output per case: s32 ret, s32 rand_used, s32 rand_n[16], s32 n_status,
//     s32 status[18] (SetMagicStatus ids), s32 n_efc_calls, s32 efc_calls[15]
//     (kind * 100 + actor: 1 miss, 2 damage first, 3 damage second, 4 stun, 499 hurt), u8 act[0x840], u8 act2[0x840],
//     u8 roster[24][0x4c4], u8 select_list[0x204], u8 battle[0x8bd0], u8 objects[13][0x200].
#include <cstdio>
#include <algorithm>
#include <cstring>
#include <initializer_list>
#include <memory>
#include <string>
#include <vector>

#include "game/battle_core.h"
#include "game/member_ability.h"

namespace ab = ffd::game::ability;
namespace btl = ffd::game::btl;

namespace {

// --canary: a deliberately broken port (every Rand(n > 1) answer shifted by one); it must mismatch.
bool g_canary = false;

bool ReadFile(const char *path, std::vector<uint8_t> *out) {
    std::FILE *f = std::fopen(path, "rb");
    if (!f) return false;
    out->clear();
    if (std::fseek(f, 0, SEEK_END) == 0) {  // (one allocation: the 40000-case input is ~3 GB)
        const long n = std::ftell(f);
        if (n > 0) out->reserve(static_cast<size_t>(n));
        std::fseek(f, 0, SEEK_SET);
    }
    uint8_t buf[65536];
    for (size_t n; (n = std::fread(buf, 1, sizeof buf, f)) > 0;) out->insert(out->end(), buf, buf + n);
    std::fclose(f);
    return true;
}

struct Reader {
    const std::vector<uint8_t> &b;
    size_t p = 0;
    bool ok(size_t n) const { return p + n <= b.size(); }
    int32_t I32() {
        int32_t v = 0;
        if (ok(4)) std::memcpy(&v, &b[p], 4);
        p += 4;
        return v;
    }
    uint64_t U64() {
        uint64_t v = 0;
        if (ok(8)) std::memcpy(&v, &b[p], 8);
        p += 8;
        return v;
    }
    void Bytes(void *dst, size_t n) {
        if (ok(n)) std::memcpy(dst, &b[p], n);
        p += n;
    }
};

struct CaseHooks : btl::Hooks {
    std::vector<uint32_t> rolls;
    std::vector<int32_t> bounds, statuses, efc, calls;
    size_t efc_used = 0;
    int NextEfc() { return efc_used < efc.size() ? efc[efc_used++] : -1; }
    int PlayMissEfc(int actor) override { calls.push_back(100 + actor); return NextEfc(); }
    // (Milestone 115: 100000 + the delay stored in the effect's +0x34: the second number, the stun)
    int Waits(int r, int32_t delay) { if (r >= 0) calls.push_back(100000 + delay); return r; }
    int PlayDamageEfc(int actor, bool first, int32_t delay) override {
        calls.push_back((first ? 200 : 300) + actor);
        return first ? NextEfc() : Waits(NextEfc(), delay);
    }
    int PlayStanEfc(int actor, int32_t delay) override { calls.push_back(400 + actor); return Waits(NextEfc(), delay); }
    void EfcRelease(uint64_t) override { calls.push_back(497); }
    void PlayHurtEfc(int) override { calls.push_back(499); }
    // ReflectionDamageOne's unported callees: 501 DeadBtlCharacter, 502 SetChrWaitAnim,
    // 503 ClsStatus, 504 AddStatus (its result from the effect list: > 0 true),
    // 505 ReturnBtlCharacter, 506 InitATBWait, 509 SetPlayerTransform,
    // 510 ClsChrGuard, 511 SetEnemyTransformStatus.
    // DeadBtlCharacter's non-BTLACT inputs: the script word (515, from the effect
    // list) and the sprite object's +0x8e (`anim`, cleared by ObjectStop).
    bool anim = false;
    int32_t DeathScriptWord(int32_t) override { calls.push_back(515); return NextEfc(); }
    bool ObjectAnimating(const uint8_t *) override { return anim; }
    void ObjectStop(const uint8_t *) override { anim = false; }
    // The battle-script / menu callees of the scheduler: 516 StartBattleScript (both
    // forms), 517 BattleScriptExec, 518 EndBattleMenu, 519 CheckEnemyPosition,
    // 515 the auto-action script word; results from the effect list.
    bool StartScript(uint8_t *, int, int) override { calls.push_back(516); return NextEfc() > 0; }
    bool StartBattleScript(int) override { calls.push_back(516); return NextEfc() > 0; }
    bool BattleScriptExec() override { calls.push_back(517); return NextEfc() > 0; }
    bool CheckEnemyPositionOverride() override { calls.push_back(519); return true; }
    int32_t AutoActionScriptWord(int32_t) override { calls.push_back(515); return NextEfc(); }
    void SetPlayerTransform(uint8_t *) override { calls.push_back(509); }
    void SetEnemyTransformStatus(uint8_t *, bool) override { calls.push_back(511); }
    bool CalcBattleFieldParamOverride() override { calls.push_back(512); return true; }
    void CalcActivateParam(bool) override { calls.push_back(513); }
    size_t used = 0;
    uint64_t roster_base = 0;
    ab::GameState *g = nullptr;
    // Milestone 65: SetBtlEnemyModel / SetBtlPlayerModel are stubbed in the original here (VERIFIED in
    // emu_btlmodel): the port skips them too.
    bool ExecCalleeOverride(int which, uint8_t *, int32_t, int32_t, uint64_t) override { return which == 20 || which == 21; }
    int Rand(int n) override {
        const uint32_t r = used < rolls.size() ? rolls[used] : 0;
        ++used;
        bounds.push_back(n);
        const int v = n > 0 ? static_cast<int>(r % static_cast<uint32_t>(n)) : 0;
        return g_canary && n > 1 ? (v + 1) % n : v;  // the mutation canary (Milestone 63)
    }
    const ab::MemberImage *Member(uint64_t ptr) override {
        if (ptr < roster_base) return nullptr;
        const uint64_t d = ptr - roster_base;
        if (d % ab::kMemberSize || d / ab::kMemberSize >= static_cast<uint64_t>(ab::kRosterSize)) return nullptr;
        return &g->roster[static_cast<size_t>(d / ab::kMemberSize)];
    }
    std::string SystemMessage(int id) override { return "M" + std::to_string(id); }
    // ChrActionExec's handlers (10000 + kind * 100 + actor), BattleScadule's states
    // (530 + state). (Milestone 46: SetPlayerBasePos / MoveBasePos /
    // CheckPlayerAutoCommand run for real.)
    const uint8_t *act0 = nullptr;
    int ActIdx(const uint8_t *a) const { return static_cast<int>((a - act0) / static_cast<ptrdiff_t>(btl::kActSize)); }
    // Milestone 44: the action handlers' callees. 740 + actor MovePos and 7000 +
    // kind * 100 + actor CheckInvokeFusion (results from the effect list), 760
    // LearnMagic, 761 SetMemberEquipStatus, 516 StartBattleScript (its result is
    // consumed, not used), 499 the fusion flash's EffectPlay. The command names
    // are "C<id>" on both sides.
    bool MovePos(uint8_t *a, int, int, int, int) override { calls.push_back(740 + ActIdx(a)); return NextEfc() > 0; }
    int32_t CheckInvokeFusion(uint8_t *a, int kind, int32_t) override {
        calls.push_back(7000 + kind * 100 + ActIdx(a));
        return NextEfc();
    }
    void LearnMagic(int32_t, int32_t) override { calls.push_back(760); }
    void SetMemberEquipStatus(uint64_t) override { calls.push_back(761); }
    void StartCommandScript(uint8_t *, int) override { calls.push_back(516); NextEfc(); }
    void PlayFusionEfc(uint8_t *) override { calls.push_back(499); }
    std::string CommandName(int32_t cmd) override { return "C" + std::to_string(cmd); }
    // Milestone 45: 770 + actor PlayAttackMotion, 780 / 800 + actor
    // PlayAttackEffect(false / true), 820 + actor PlayActionEffect; the battle
    // message table (BattleClass+8) holds "T<i>"; the sprite object is the image's
    // +0x648 pointer, its +0x64 / +0x68 size (floats) the case's.
    void PlayAttackMotion(uint8_t *a) override { calls.push_back(770 + ActIdx(a)); }
    void PlayAttackEffect(uint8_t *a, bool flag) override { calls.push_back((flag ? 800 : 780) + ActIdx(a)); }
    void PlayActionEffect(int, uint8_t *a, uint8_t *, int) override { calls.push_back(820 + ActIdx(a)); }
    std::string BattleText(int32_t idx) override { return "T" + std::to_string(idx); }
    // Milestone 46: the frame driver's callees. The touch struct's +6 / +0x10
    // bytes from the case (a4 bits 1 / 0); 840 KeyRepeat, 842 IsObjMoving, 843
    // MtxEfcManager::IsPlaying (results from the effect list), 850 + se
    // ReserveSE, 844 ShakeExec.
    int touch = 0;
    uint8_t TouchByte(int off) override {
        return off == 0x10 ? (touch & 1) : off == 6 ? ((touch >> 1) & 1) : off == 4 ? ((touch >> 2) & 1)
                                                                             : off == 0x14 ? ((touch >> 3) & 1) : 0;
    }
    bool KeyRepeat(int) override { calls.push_back(840); return NextEfc() > 0; }
    void ReserveSE(int se) override { calls.push_back(850 + se); }
    bool ObjMoving() override { calls.push_back(842); return NextEfc() > 0; }
    bool EfcPlaying() override { calls.push_back(843); return NextEfc() > 0; }
    // Milestone 47: ShakeExec runs for real (Rand). BattleMain's callees: 861
    // MenuWidget::Update, 862 MtxEfcCtrl::Exec, 864 / 865 / 866 the anim / object /
    // particle managers, 867 PaletteExec, 868 BattleMenuExec, 860 Stop, 869 the
    // tap consumed (+0x14), 870 + k the menu windows' open, 880 + v GameClass+0x1c
    // = v, 4000 + se ReserveSE2; 845 / 846 CalcMoveLength / CalcTouchMove and 847
    // IsNotCheckPlaying take their results from the effect list (floats: v / 2),
    // 848 MtxEfcManager::Exec fills its record from four list values.
    void MenuWidgetUpdate() override { calls.push_back(861); }
    float CalcMoveLength() override { calls.push_back(845); return static_cast<float>(NextEfc()) / 2.0f; }
    float CalcTouchMove() override { calls.push_back(846); return static_cast<float>(NextEfc()) / 2.0f; }
    void ClearTouchByte(int off) override {
        calls.push_back(869);
        if (off == 0x14) touch &= ~8;
    }
    void SoundStop(int) override { calls.push_back(860); }
    void SetGameWord1c(int32_t v) override { calls.push_back(880 + v); }
    bool EfcNotCheckPlaying() override { calls.push_back(847); return NextEfc() > 0; }
    void EfcCtrlExec(int) override { calls.push_back(862); }
    void AnmManagerExec() override { calls.push_back(864); }
    void ObjManagerExec() override { calls.push_back(865); }
    void ParticleManagerExec() override { calls.push_back(866); }
    void PaletteExec() override { calls.push_back(867); }
    // Milestone 48: BattleMenuExec's callees: 8900 + flag ReserveSoft, 891
    // SetAutoModeCommand / 892 KeyTrigger / 893 SelectTargetExec (results from the
    // effect list), 894 CheckBattleMenuCommand, 895 BattleMenuEquipChange, 896
    // StartBattleMenuSkill, 897 + flag StartSelectCommand, 898 SetBtlPlayerCommand,
    // 901 / 902 / 903 BattleMenuMain / Skill / Item, 904 then i SetFirstSelectID;
    // 900 then x, y, w, h, layer BoxFSet.
    void ReserveSoft(int, bool flag) override { calls.push_back(8900 + flag); }
    bool KeyTrigger(int) override { calls.push_back(892); return NextEfc() > 0; }
    // (list value 3: the choice was cancelled: +0x7c4c cleared, false)
    uint8_t *bimg = nullptr;
    int SelectTargetOverride() override {
        calls.push_back(893);
        const int v = NextEfc();
        if (v == 3) bimg[0x7c4c] = 0;
        return v > 0 && v != 3 ? 1 : 0;
    }
    int op = 0;
    bool Op54() const { return op >= 108 && op <= 121; }  // (Milestone 55: ops 114..121 use the same scene)
    bool StartBattleMenuSkillOverride(bool, bool) override {
        if (Op54()) return false;  // Milestone 54: the port runs (ops 108..111)
        calls.push_back(896);
        return true;
    }
    // (Milestone 55: the pages are ported; BattleMenuExec's cases record 898 SetBtlPlayerCommand,
    // 901 / 902 / 903 BattleMenuMain / Skill / Item, 895 BattleMenuEquipChange instead)
    bool MenuPageOverride(int page) override {
        calls.push_back(page == 0 ? 898 : page == 1 ? 901 : page == 2 ? 902 : page == 3 ? 903 : 895);
        return true;
    }
    void SetFirstSelectID(int i) override {
        calls.push_back(904);
        calls.push_back(i);
    }
    void BoxFSet(int x, int y, int w, int hh, int layer) override {
        for (int v : {900, x, y, w, hh, layer}) calls.push_back(v);
    }
    void OpenMenuWindow(int k) override { calls.push_back(870 + k); }
    // Milestone 49: EndBattleMenu / CheckBattleMenuCommand / StartSelectCommand /
    // SetAutoModeCommand / StartSelectTarget run for real; 910 + k the window lists'
    // Release, 906 then v InitTargetCursor(v).
    void MenuListRelease(int k) override { calls.push_back(910 + k); }
    bool InitTargetCursorOverride(int v) override {
        if (Op54()) return false;
        calls.push_back(906);
        calls.push_back(v);
        return true;
    }
    void ReserveSE2(int se) override { calls.push_back(4000 + se); }
    void EfcManagerExec(uint8_t *ev) override {
        calls.push_back(848);
        const int a = NextEfc(), b = NextEfc(), c = NextEfc(), d = NextEfc();
        ev[0x30] = a > 0 ? 1 : 0;
        std::memcpy(ev + 0x34, &b, 4);
        ev[0x1c] = c > 0 ? 1 : 0;
        const float col[4] = {static_cast<float>(d) / 4.0f, 0.5f, 0.25f, 1.0f};
        std::memcpy(ev + 0x20, col, 16);
    }
    // Milestone 50: SetChrWaitAnim / BattleScaduleWin run for real. 498 the wait
    // effect's EffectPlay (the case's object, or null when +0x194 is odd), 9200 + id
    // ReserveBGM; the records' names "J<job>" / "G<magic>" / "P<passive>", the menu
    // text [0x150] from the case.
    uint64_t wait_efc = 0;
    std::string menu_text;
    uint64_t PlayWaitEfc(uint8_t *, int32_t, int32_t b, int32_t, int32_t) override {
        calls.push_back(498);
        return (b & 1) ? 0 : wait_efc;
    }
    void ReserveBGM(int id) override { calls.push_back(9200 + id); }
    // Milestone 51: the item names "I<id>"; 9300 + 20 * k + actor PlayMagicStartEffect,
    // 9700 + actor StartFlushPalette, 499 the reflect-all target's EffectPlay.
    std::string ItemName(int32_t i) override { return "I" + std::to_string(i); }
    void PlayMagicStartEffect(uint8_t *a, int32_t k) override { calls.push_back(9300 + 20 * k + ActIdx(a)); }
    void StartFlushPalette(uint8_t *a) override { calls.push_back(9700 + ActIdx(a)); }
    void PlayTargetEfc(uint8_t *) override { calls.push_back(499); }
    // Milestone 52: 22000 + flag * 100 + actor PlayTargetMagicEffect, 20000 + form * 100 +
    // palette the part palettes, 21000 + id ResetPalette, 9950 a particle pop and 9960
    // EneActionBossDead's effect (results from the effect list), the effect's +0x34 frame
    // from the case.
    uint64_t boss_efc = 0;
    float boss_frame = 0.0f;
    void PlayTargetMagicEffect(int32_t, uint8_t *a, bool flag) override { calls.push_back(22000 + (flag ? 100 : 0) + ActIdx(a)); }
    void PartPalette(uint8_t *, int form, int32_t pal) override { calls.push_back(20000 + form * 100 + pal); }
    void ResetPalette(int32_t id) override { calls.push_back(21000 + id); }
    bool NewParticle() override { calls.push_back(9950); return NextEfc() > 0; }
    uint64_t PlayBossDeadEfc(uint8_t *) override { calls.push_back(9960); return NextEfc() > 0 ? boss_efc : 0; }
    float EfcFrame(uint64_t efc) override { return efc == boss_efc ? boss_frame : 0.0f; }
    std::string JobName(int32_t j) override { return "J" + std::to_string(j); }
    std::string MagicName(int32_t i) override { return "G" + std::to_string(i); }
    std::string PassiveName(int32_t i) override { return "P" + std::to_string(i); }
    std::string MenuText(int32_t idx) override { return idx == 0x150 ? menu_text : std::string(); }
    // Milestone 53: 861 the target widget's Update, 9400 + k ResetSelectState, 9410 + k then
    // i SetViewEnableItemID, 9420 StartTouchRectCheck, 9421 then RectHash(x, y, w, h, id)
    // SetTouchRect, 9422 GetHitStartTouchRectID and 9423 CalcMovePosition (results from the
    // effect list: the id; dx / 2, dy / 2); the touch word +8 from a5 >> 1 (ops 105..107).
    int32_t touch8 = 0;
    static int32_t RectHash(float x, float y, float w, float hh, int32_t id) {
        const auto bits = [](float f) {
            uint32_t u;
            std::memcpy(&u, &f, 4);
            return u;
        };
        const auto rotl = [](uint32_t v, int n) { return v << n | v >> (32 - n); };
        const uint32_t v = bits(x) ^ rotl(bits(y), 7) ^ rotl(bits(w), 13) ^ rotl(bits(hh), 19) ^
                           static_cast<uint32_t>(id) * 0x9e3779b1u;
        return static_cast<int32_t>(v & 0x7fffffffu);
    }
    void TargetWidgetUpdate(int) override { calls.push_back(861); }
    void ResetSelectState(int k) override { calls.push_back(9400 + k); }
    void SetViewEnableItemID(int k, int32_t i) override {
        calls.push_back(9410 + k);
        calls.push_back(i);
    }
    void StartTouchRectCheck() override { calls.push_back(9420); }
    void SetTouchRect(float x, float y, float w, float hh, int32_t id) override {
        calls.push_back(9421);
        calls.push_back(RectHash(x, y, w, hh, id));
    }
    int32_t HitStartTouchRectID() override {
        calls.push_back(9422);
        return NextEfc();
    }
    void CalcMovePosition(float *dx, float *dy) override {
        calls.push_back(9423);
        *dx = static_cast<float>(NextEfc()) / 2.0f;
        *dy = static_cast<float>(NextEfc()) / 2.0f;
    }
    int32_t TouchWord(int off) override { return off == 8 ? touch8 : 0; }
    // Milestone 54: the menu pages' widgets (codes as in btlact_m54.py): 9460 / 9466 + k
    // MenuWidget::Finalize / Initialize, 9430 + k then n Create (the item store, CAP items per
    // window), 9440 then the text hash SetMessage, 9441 _FREE, 9450 / 9451 / 9452 then an
    // argument hash the button / scroll bar / equipment list constructors, 9500 + k then the
    // address AddItem, 9510 then the address the scroll bar's Update, 9520 + k then a hash
    // SetScrollPosition; operator new hands out 0xc0-byte slots; "E<id>" monster names.
    static constexpr int kCap = 0x40;
    btl::Battle *bt = nullptr;
    uint64_t win_ptr = 0, items_ptr = 0, newobj_ptr = 0, sb_vt = 0;
    int newobj = 0;
    static int32_t Fnv(std::initializer_list<uint32_t> vals) {
        uint32_t v = 0x811c9dc5u;
        for (uint32_t x : vals) v = (v ^ x) * 0x01000193u;
        return static_cast<int32_t>(v & 0x7fffffffu);
    }
    static int32_t SHash(const std::string &str) {
        uint32_t v = 0x811c9dc5u;
        for (unsigned char ch : str) v = (v ^ ch) * 0x01000193u;
        return static_cast<int32_t>(v & 0x7fffffffu);
    }
    static uint32_t U(int64_t v) { return static_cast<uint32_t>(v); }
    void WidgetFinalize(int k) override { calls.push_back(9460 + k); }
    void WidgetInitialize(int k) override { calls.push_back(9466 + k); }
    void ListCreate(uint64_t win, int32_t n) override {
        const int64_t k = static_cast<int64_t>(win - win_ptr) / 0x120;
        calls.push_back(static_cast<int32_t>(9430 + k));
        calls.push_back(n);
        if (uint8_t *p = bt->Mem(win + 0xc0, 4)) std::memcpy(p, &n, 4);
        const uint64_t lst = items_ptr + static_cast<uint64_t>(k) * kCap * 0x18;
        if (uint8_t *p = bt->Mem(win + 0xc8, 8)) std::memcpy(p, &lst, 8);
        for (int i = 0; i < std::min(n, kCap); ++i)
            if (uint8_t *q = bt->Mem(lst + static_cast<uint64_t>(i) * 0x18, 0x18)) {
                std::memset(q, 0, 0x18);
                std::memset(q + 4, 0xff, 4);
                std::memset(q + 0x10, 0xff, 8);
            }
    }
    void SetListMessage(uint64_t, const std::string &str) override {
        calls.push_back(9440);
        calls.push_back(SHash(str));
    }
    void FreeListMessage(uint64_t) override { calls.push_back(9441); }
    uint64_t NewMenuObject(uint64_t) override {
        const int i = newobj++;
        return i < 16 ? newobj_ptr + static_cast<uint64_t>(i) * 0xc0 : 0;
    }
    void MenuButton(uint64_t, int32_t a, int32_t id, int32_t b, const std::string *msg, int32_t x, int32_t y, int32_t w,
                    int32_t hh) override {
        calls.push_back(9450);
        calls.push_back(Fnv({U(a), U(id), U(b), U(msg ? SHash(*msg) : 0), U(x), U(y), U(w), U(hh)}));
    }
    void MenuScrollBar(uint64_t p, uint64_t list, int32_t a, int32_t b, int32_t x, int32_t y, int32_t w,
                       int32_t hh) override {
        calls.push_back(9451);
        calls.push_back(Fnv({U(static_cast<int64_t>(list)), U(a), U(b), U(x), U(y), U(w), U(hh)}));
        if (uint8_t *q = bt->Mem(p, 8)) std::memcpy(q, &sb_vt, 8);
    }
    void MenuEquipList(uint64_t, uint64_t act, int32_t hand) override {
        calls.push_back(9452);
        calls.push_back(Fnv({U(static_cast<int64_t>(act)), U(hand)}));
    }
    void WidgetAddItem(int k, uint64_t item) override {
        calls.push_back(9500 + k);
        calls.push_back(static_cast<int32_t>(item & 0x7fffffffu));
    }
    void ListSetScroll(uint64_t win, float x, float y) override {
        uint32_t bx, by;
        std::memcpy(&bx, &x, 4);
        std::memcpy(&by, &y, 4);
        calls.push_back(static_cast<int32_t>(9520 + static_cast<int64_t>(win - win_ptr) / 0x120));
        calls.push_back(Fnv({bx, by}));
    }
    void MenuItemUpdate(uint64_t p) override {
        calls.push_back(9510);
        calls.push_back(static_cast<int32_t>(p & 0x7fffffffu));
    }
    std::string EnemyName(int32_t id) override { return "E" + std::to_string(id); }
    // Milestone 55 (codes as in btlact_m55.py): 9530 + k then idx MenuWidget::GetItem (window k for
    // idx 3 / 4, the scroll bar object for 8; 0 when `gi`), 9424 GetStartPosition (x / 2, y / 2 from
    // the effect list), 9453 then an argument hash the JobsMenuMoveButton constructor.
    int32_t gi = 0;
    uint64_t sb_obj = 0;
    uint64_t WidgetGetItem(int k, int32_t idx) override {
        calls.push_back(9530 + k);
        calls.push_back(idx);
        if (gi) return 0;
        return idx == 8 ? sb_obj : win_ptr + static_cast<uint64_t>(k) * 0x120;
    }
    void TouchStartPosition(float *x, float *y) override {
        calls.push_back(9424);
        *x = static_cast<float>(NextEfc()) / 2.0f;
        *y = static_cast<float>(NextEfc()) / 2.0f;
    }
    void MenuMoveButton(uint64_t, int32_t type, int32_t a, int32_t x, int32_t y, int32_t w) override {
        calls.push_back(9453);
        calls.push_back(Fnv({U(type), U(a), U(x), U(y), U(w)}));
    }
    float box_w = 0, box_h = 0;
    bool SpriteBox(const uint8_t *a, float *w, float *h) override {
        uint64_t p = 0;
        std::memcpy(&p, a + 0x648, 8);
        *w = box_w;
        *h = box_h;
        return p != 0;
    }
};

}  // namespace

int main(int argc, char **argv) {
    if (argc > 1 && std::strcmp(argv[1], "--canary") == 0) {
        g_canary = true;
        --argc;
        ++argv;
    }
    if (argc < 4) {
        std::fprintf(stderr, "usage: btlact_cases [--canary] boot_data.dat cases.bin out.bin\n");
        return 2;
    }
    std::vector<uint8_t> boot, in;
    if (!ReadFile(argv[1], &boot) || !ReadFile(argv[2], &in)) return 2;
    auto t = std::make_unique<ab::Tables>();
    std::string err;
    if (!t->Parse(boot, &err)) {
        std::fprintf(stderr, "parse: %s\n", err.c_str());
        return 3;
    }
    std::FILE *out = std::fopen(argv[3], "wb");
    if (!out) return 2;
    Reader r{in};
    auto g = std::make_unique<ab::GameState>();
    g->t = t.get();
    g->fixed_stats.fill(10);  // InitGameData @ 0x3dfd2c (the emulator's boot value)
    g->job_open[0] = 2;       // ReadStartData @ 0x3e0688
    auto bt = std::make_unique<btl::Battle>();
    std::vector<uint8_t> act(btl::kActSize), act2(btl::kActSize), objs(13 * 0x200), wins(0xc00), parts(0x1a0);
    // Milestone 54: the item store (6 windows x 0x40 items) and operator new's slots (8 x 0xc0)
    std::vector<uint8_t> items54(6 * 0x40 * 0x18), newobj54(16 * 0xc0);
    std::FILE *out54 = std::fopen((std::string(argv[3]) + ".m54").c_str(), "wb");
    if (!out54) return 2;
    std::FILE *out55 = std::fopen((std::string(argv[3]) + ".m55").c_str(), "wb");
    if (!out55) return 2;
    int cases = 0;
    while (r.ok(4)) {
        const int op = r.I32(), a1 = r.I32(), a2 = r.I32();
        g->bag = r.I32();
        const int a3 = r.I32(), a4 = r.I32(), a5 = r.I32();
        for (auto &pa : g->party_ability) r.Bytes(pa.data(), pa.size());
        r.Bytes(g->select_list.data(), g->select_list.size());
        CaseHooks h;
        h.g = g.get();
        bt->base = r.U64();
        h.roster_base = r.U64();
        bt->ext_ptr = r.U64();
        const uint64_t act2_ptr = r.U64();
        const uint64_t obj_ptr = r.U64();
        bt->party_slots = r.I32();
        const int nr = r.I32();
        for (int i = 0; i < nr; ++i) h.rolls.push_back(static_cast<uint32_t>(r.I32()));
        const int ne = r.I32();
        for (int i = 0; i < ne; ++i) h.efc.push_back(r.I32());
        g->party = r.I32();
        for (auto &v : g->party_slots) v = r.I32();
        const int32_t mo = r.I32();
        uint8_t mrec[0x58];
        r.Bytes(mrec, sizeof mrec);
        uint8_t msave[0x58] = {};
        const bool mover = mo >= 0 && static_cast<size_t>(mo + 1) * 0x58 <= t->magic.size();
        if (mover) {
            std::memcpy(msave, t->magic.data() + static_cast<size_t>(mo) * 0x58, 0x58);
            std::memcpy(t->magic.data() + static_cast<size_t>(mo) * 0x58, mrec, 0x58);
        }
        for (auto &m : g->roster) r.Bytes(m.data(), m.size());
        r.Bytes(act.data(), act.size());
        r.Bytes(act2.data(), act2.size());
        r.Bytes(bt->b.data(), bt->b.size());
        r.Bytes(objs.data(), objs.size());
        const uint64_t win_ptr = r.U64();  // Milestone 49: the menu windows ([+0x6e50]) and their lists
        r.Bytes(wins.data(), wins.size());
        g->item_count.fill(0);  // [GameClass+0x25338]: eight (id, count) pairs
        for (int i = 0; i < 8; ++i) {
            const int32_t id = r.I32(), cnt = r.I32();
            if (id >= 0 && id < ab::kMaxItems) g->item_count[static_cast<size_t>(id)] = cnt;
        }
        // Milestone 50: u64 the wait effect object, s32 GameClass+0xc, char menu_text[64],
        // s32 money[3], s32 list count, (s32 id, s32 icon) x 8 (the menu list GameClass+0x17654..).
        h.wait_efc = r.U64();
        bt->language = r.I32();
        char mt[64] = {};
        r.Bytes(mt, sizeof mt);
        mt[63] = 0;
        h.menu_text = mt;
        for (auto &m : g->money) m = r.I32();
        g->list.fill(0);
        const int32_t ln = r.I32();
        ab::W32Le(g->list.data() + (0x17654 - ab::GameState::kListBase), static_cast<uint32_t>(ln));
        for (int i = 0; i < 8; ++i) {
            const int32_t id = r.I32(), ic = r.I32();
            ab::W32Le(g->list.data() + (0x1766c - ab::GameState::kListBase) + 4 * i, static_cast<uint32_t>(id));
            g->list[(0x1806c - ab::GameState::kListBase) + 2 * i] = static_cast<uint8_t>(ic);
            g->list[(0x1806c - ab::GameState::kListBase) + 2 * i + 1] = static_cast<uint8_t>(ic >> 8);
        }
        g->item_order.fill(0);  // Milestone 51: the bag slots [GameClass+0x25340]
        for (int i = 0; i < 16; ++i) g->item_order[static_cast<size_t>(i)] = r.I32();
        h.boss_efc = r.U64();  // Milestone 52: BossDead's effect object, its frame, the sprite parts
        {
            const int32_t fb = r.I32();
            std::memcpy(&h.boss_frame, &fb, 4);
        }
        const uint64_t parts_ptr = r.U64();
        r.Bytes(parts.data(), parts.size());
        h.op = op;
        const bool op54 = h.Op54();
        uint64_t items_ptr = 0, newobj_ptr = 0;
        if (op54) {  // Milestone 54: u64 the item store, operator new's slots, the scroll bars' vtable;
            // s32 s_ListRowCountAdj, GameClass+0x169d0; u8 store[0x2400], u8 slots[0x600]
            items_ptr = r.U64();
            newobj_ptr = r.U64();
            h.sb_vt = r.U64();
            bt->list_row_adj = r.I32();
            bt->game_169d0 = r.I32();
            r.Bytes(items54.data(), items54.size());
            r.Bytes(newobj54.data(), newobj54.size());
        }
        const bool op55 = op >= 114 && op <= 121;
        if (op55) {  // Milestone 55: s32 GetItem's null flag, u64 the scroll bar object, s32 MenuClass +0x2b4
            h.gi = r.I32();
            h.sb_obj = r.U64();
            g->menu_bag_full = r.I32();
            bt->language = r.I32();  // GameClass+0xc (IsSmallFontUseLanguage)
        }
        h.bt = bt.get();
        h.win_ptr = win_ptr;
        h.items_ptr = items_ptr;
        h.newobj_ptr = newobj_ptr;
        if (!r.ok(0)) break;
        g->stat_base.fill(0);
        bt->g = g.get();
        bt->h = &h;
        h.act0 = bt->Act(0);
        h.bimg = bt->b.data();
        bt->roster_base = h.roster_base;
        bt->ext_act = act.data();
        bt->mem.clear();
        if (op >= 62) bt->mem.push_back({act2_ptr, act2.data(), act2.size()});  // the menu widgets
        bt->mem.push_back({obj_ptr, objs.data(), objs.size()});  // the sprite objects the image points at
        if (op >= 62) bt->mem.push_back({win_ptr, wins.data(), wins.size()});
        bt->mem.push_back({parts_ptr, parts.data(), parts.size()});  // the sprite parts ([obj +0x98])
        if (op54) {
            bt->mem.push_back({items_ptr, items54.data(), items54.size()});
            bt->mem.push_back({newobj_ptr, newobj54.data(), newobj54.size()});
        }
        bt->cursor_memory = (op == 62 || op == 72 || op >= 74) ? (a5 & 1) : 0;
        h.touch = a4;
        h.touch8 = (op >= 105 && op <= 107) || op55 ? a5 >> 1 : 0;
        bt->game_mode = a2;
        h.anim = op != 10 && (a5 & 1);
        if (op == 48 || op == 53 || op == 47) {  // the sprite size: a2 = w | h << 16
            h.box_w = static_cast<float>(a2 & 0xffff);
            h.box_h = static_cast<float>((a2 >> 16) & 0xffff);
        }
        int32_t ret = 0;
        switch (op) {
            case 1: btl::SetMemberStatus(*bt, act.data(), a1); break;
            case 2: btl::SetBtlEquipParam(*bt, act.data()); break;
            case 3: ret = btl::CalcMyTimer(*bt, act.data()); break;
            case 4: btl::AddDamageHP(*bt, act.data(), a1); break;
            case 5: btl::SetBtlPlayerParam(*bt, act.data(), a1); break;
            case 6: ret = btl::CalcParamLimitAdjust(a1); break;
            case 7: btl::SetNormalPhysicAttack(*bt, act.data(), act2.data(), a1 != 0); break;
            case 8: ret = btl::CalcPhysicAttackDmg(*bt, act.data(), act2.data(), a1); break;
            case 9: btl::InitAct(act.data()); break;
            case 10: btl::SetBtlEnemyParam(*bt, act.data(), a1, a3, a4, a5); break;
            case 11: btl::SetStartAction(*bt, act.data(), a1, a3 != 0); break;
            case 12: ret = btl::DamageActionExec(*bt); break;
            case 13: btl::SetChrStatusNoDisp(*bt, act.data()); break;
            case 14: btl::SetUseWeaponParam(*bt, act.data(), a1); break;
            case 15:
            case 16: {
                ab::MemberImage *m = a1 >= 0 && a1 < ab::kRosterSize ? &g->roster[static_cast<size_t>(a1)] : nullptr;
                if (op == 15) ab::SetMemberHp(m, a3, a4 != 0);
                else ab::SetMemberMp(m, a3, a4 != 0);
                break;
            }
            case 17: ab::EventRecover(*g, a1); break;
            case 18: ret = btl::ReflectionDamageOne(*bt, act.data()); break;
            case 19: ret = btl::ReflectionDamage(*bt); break;
            case 20: ret = btl::CalcMagicDmg(*bt, act.data(), act2.data()); break;
            case 21:
            case 22: {
                const uint8_t *mg = t->magic.data() + static_cast<size_t>(a1) * 0x58;
                if (op == 21) btl::CalcMagicHpDamage(*bt, mg, act.data(), act2.data());
                else btl::CalcMagicMpDamage(*bt, mg, act.data(), act2.data());
                break;
            }
            case 23: btl::SetMagicDamage(*bt, act.data(), act2.data()); break;
            case 24: btl::ClearCommand(*bt, bt->Act(a1)); break;
            case 25: ret = btl::SetMagicStatus(*bt, act.data(), a1, a3); break;
            case 26: btl::ClsStatus(*bt, act.data()); break;
            case 27: btl::InitATBWait(*bt, act.data()); break;
            case 28: btl::ClsChrGuard(*bt, act.data()); break;
            case 29: ret = btl::AddStatus(*bt, bt->Act(a1)); break;
            case 30: ret = btl::AddSlowlyStone(*bt, act.data(), a1); break;
            case 31: btl::ClsDeadChrStatus(*bt, act.data()); break;
            case 32: btl::ResetAction(*bt, act.data()); break;
            case 33: btl::DeadBtlCharacter(*bt, act.data(), a1 != 0); break;
            case 34: btl::ReturnBtlCharacter(*bt, act.data()); break;
            case 35: ret = btl::CheckMagicStatusInterval(*bt, act.data(), a1); break;
            case 36: ret = btl::CheckChrStatusInterval(*bt); break;
            case 37: ret = btl::CheckEnemyAutoAction(*bt, act.data()); break;
            case 38: ret = btl::CheckBattleEnd(*bt); break;
            case 39:
                bt->wait_mode = a3;
                btl::BattleScaduleMain(*bt);
                break;
            case 40: btl::SetCommand(*bt, bt->Act(a1), a3); break;
            case 41: ret = btl::ChrActionExec(*bt); break;
            case 42:
                bt->wait_mode = a3;
                btl::BattleScadule(*bt);
                break;
            case 43: btl::SetPlayAction(*bt, bt->Act(a1), a3); break;
            case 44: btl::EneActionStart(*bt, bt->Act(a1)); break;
            case 45: btl::ChrActionEnd(*bt, bt->Act(a1)); break;
            case 46: btl::ChrActionStart(*bt, bt->Act(a1)); break;
            case 47: btl::ChrActionAttack(*bt, bt->Act(a1)); break;
            case 48:
                btl::SetAtkTargetBuf(*bt, a3, bt->Act(a1), a4 >= 0 ? bt->ActPtr(a4) : 0, a5);
                break;
            case 49: ret = btl::CheckProtect(*bt, bt->Act(a1), bt->Act(a3)); break;
            case 50: ret = btl::CheckClitical(*bt, bt->Act(a1)); break;
            case 51: ret = btl::SetTarget(*bt, bt->ActPtr(a1), a3); break;
            case 52: ret = btl::SetRandomTarget(*bt, a3, a4); break;
            case 53: ret = btl::CreateTargetIDList(*bt, act2.data(), a3, a4, a1 >= 0 ? bt->ActPtr(a1) : 0); break;
            case 54: ret = btl::IsBtlWait(*bt); break;
            case 55: ret = btl::IsChrAction(*bt); break;
            case 56: ret = btl::CheckPlayerAutoCommand(*bt, bt->Act(a1)); break;
            case 57: btl::TopMessageExec(*bt); break;
            case 58: btl::BtlBgExec(*bt); break;
            case 59: btl::SetPlayerBasePos(*bt, bt->Act(a1)); break;
            case 60: ret = btl::MoveBasePos(*bt, bt->Act(a1), a3, a4 != 0); break;
            case 61: btl::ChrActionMoveBasePos(*bt, bt->Act(a1)); break;
            case 62:
                bt->wait_mode = a3;
                btl::BattleMain(*bt);
                break;
            case 63: btl::ShakeExec(*bt, bt->b.data() + 0x100); break;
            case 64: btl::StatusDispExec(*bt); break;
            case 65:
                bt->wait_mode = a3;
                ret = btl::CheckEscape(*bt);
                break;
            case 66: ret = btl::IsEscapeOK(*bt); break;
            case 67: btl::StartBattleMenu(*bt, bt->Act(a1)); break;
            case 68: btl::BattleScaduleLose(*bt); break;
            case 69: btl::BattleScaduleEscape(*bt); break;
            case 70: btl::BattleScaduleEnd(*bt); break;
            case 71: btl::BattleScaduelTelepo(*bt); break;
            case 72: btl::BattleMenuExec(*bt); break;
            case 73: ret = btl::MovePos(*bt, bt->Act(a1), a3, a4, a5, a2); break;
            case 74: btl::EndBattleMenu(*bt, a3 != 0); break;
            case 75: btl::CheckBattleMenuCommand(*bt, bt->Act(a1)); break;
            case 76: btl::StartSelectCommand(*bt, a3 != 0); break;
            case 77: ret = btl::SetAutoModeCommand(*bt, bt->Act(a1)); break;
            case 78: btl::StartSelectTarget(*bt, a3); break;
            case 79: ret = btl::IsAbilityUse(*bt, bt->Act(a1), a3); break;
            case 80: {
                const uint8_t *mg = a3 >= 0 && static_cast<size_t>(a3 + 1) * 0x58 <= t->magic.size()
                                        ? t->magic.data() + static_cast<size_t>(a3) * 0x58
                                        : nullptr;
                ret = mg ? btl::GetMagicUseLostValue(*bt, bt->Act(a1), mg) : 0;
                break;
            }
            case 81: btl::BattleScaduleWin(*bt); break;
            case 82: btl::SetChrWaitAnim(*bt, bt->Act(a1)); break;
            case 83: btl::SetChrStatusDisp(*bt, bt->Act(a1)); break;
            case 84: ret = btl::IsMagicUse(*bt, bt->Act(a1), a3); break;
            case 85: ret = btl::CalcMagicUseLostValue(*bt, bt->Act(a1), t->magic.data() + static_cast<size_t>(a3) * 0x58); break;
            case 86: ret = btl::AddItem(*g, a3, a4); break;
            case 87: ret = btl::IsMagicHit(*bt, bt->Act(a1), bt->Act(a4), (a5 & 1) != 0); break;
            case 88: ret = btl::CheckRefrec(*bt, bt->Act(a1), bt->Act(a4)); break;
            case 89: btl::SetMagicHit(*bt, bt->Act(a1)); break;
            case 90: btl::SetTargetMagicDamage(*bt, bt->Act(a1)); break;
            case 91: btl::SetMagicTarget(*bt, bt->Act(a1), t->magic.data() + static_cast<size_t>(a3) * 0x58); break;
            case 92: btl::ChrActionMagic(*bt, bt->Act(a1)); break;
            case 93: btl::ChrActionMagicUse(*bt, bt->Act(a1)); break;
            case 94: btl::ChrActionPlayMagicEffect(*bt, bt->Act(a1)); break;
            case 95: btl::ChrActionProtection(*bt, bt->Act(a1)); break;
            case 96: btl::ChrActionRibra(*bt, bt->Act(a1)); break;
            case 97: btl::EneActionTransform(*bt, bt->Act(a1)); break;
            case 98: btl::EneActionReturn(*bt, bt->Act(a1)); break;
            case 99: btl::EneActionDead(*bt, bt->Act(a1)); break;
            case 100: btl::EneActionBossDead(*bt, bt->Act(a1)); break;
            case 101: btl::EneActionZanntetuDead(*bt, bt->Act(a1)); break;
            case 102: btl::EneActionSwap(*bt, bt->Act(a1)); break;
            case 103: btl::ActionMyExprosion(*bt, bt->Act(a1)); break;
            case 104: btl::ActionChainExprosion(*bt, bt->Act(a1)); break;
            case 105: ret = btl::SelectTargetExec(*bt); break;
            case 106: ret = btl::SetSelectTarget(*bt, a3); break;
            case 107: btl::ChangeTargetOne_or_All(*bt); break;
            case 108: ret = btl::InitTargetCursor(*bt, a3); break;
            case 109: btl::StartBattleMenuSkill(*bt, (a3 & 1) != 0, (a4 & 1) != 0); break;
            case 110: btl::CheckBattleMenuSkill(*bt); break;
            case 111: btl::StartBattleMenuEquipChange(*bt, a3, (a4 & 1) != 0); break;
            case 112: ret = btl::MenuIsEquip(*g, a3, a4, a5, (a1 & 1) != 0); break;
            case 113: ret = btl::MenuIsPartEquip(*g, a3, a4); break;
            case 114: btl::SetBtlPlayerCommand(*bt); break;
            case 115: btl::BattleMenuMain(*bt); break;
            case 116: btl::BattleMenuSkill(*bt); break;
            case 117: btl::BattleMenuItem(*bt); break;
            case 118: btl::BattleMenuEquipChange(*bt); break;
            case 119: ret = btl::IsMenuQueueSetting(*bt, bt->Act(a1)); break;
            case 120: ret = btl::SelectItem(*bt, a3, (a4 & 1) != 0); break;
            case 121: ret = btl::MenuEquip(*g, a3, a4, a5); break;
            case 122: ret = btl::CalcNormalMagicAttackDmg(*bt, bt->Act(a1), bt->Act(a4), (a5 & 1) != 0, a3); break;
            case 123: btl::SetNormalMagicAttack(*bt, bt->Act(a1), bt->Act(a4), (a5 & 1) != 0, (a5 & 2) != 0, a3); break;
            case 124: btl::SetTargetNormalPhysicAttack(*bt, bt->Act(a1), (a5 & 1) != 0); break;
            case 125: btl::SetTargetNormalMagicAttack(*bt, bt->Act(a1), (a5 & 1) != 0, (a5 & 2) != 0, a3); break;
            case 126: btl::SetActionMagicAttack(*bt, bt->Act(a1)); break;
            default: return 4;
        }
        if (mover) std::memcpy(t->magic.data() + static_cast<size_t>(mo) * 0x58, msave, 0x58);
        const int32_t used = static_cast<int32_t>(h.used);
        std::fwrite(&ret, 4, 1, out);
        std::fwrite(&used, 4, 1, out);
        int32_t nb[16] = {}, st[19] = {};
        for (size_t i = 0; i < h.bounds.size() && i < 16; ++i) nb[i] = h.bounds[i];
        st[0] = static_cast<int32_t>(h.statuses.size());
        for (size_t i = 0; i < h.statuses.size() && i < 18; ++i) st[1 + i] = h.statuses[i];
        std::fwrite(nb, 4, 16, out);
        std::fwrite(st, 4, 19, out);
        int32_t cl[64] = {};
        cl[0] = static_cast<int32_t>(h.calls.size());
        for (size_t i = 0; i < h.calls.size() && i < 63; ++i) cl[1 + i] = h.calls[i];
        std::fwrite(cl, 4, 64, out);
        std::fwrite(act.data(), 1, act.size(), out);
        std::fwrite(act2.data(), 1, act2.size(), out);
        for (const auto &m : g->roster) std::fwrite(m.data(), 1, m.size(), out);
        std::fwrite(g->select_list.data(), 1, g->select_list.size(), out);
        std::fwrite(bt->b.data(), 1, bt->b.size(), out);
        std::fwrite(objs.data(), 1, objs.size(), out);
        std::fwrite(wins.data(), 1, wins.size(), out);
        std::fwrite(g->money.data(), 4, 3, out);  // Milestone 50: money, the list head
        std::fwrite(g->list.data() + (0x17650 - ab::GameState::kListBase), 1, 8, out);
        std::fwrite(g->list.data() + (0x1766c - ab::GameState::kListBase), 1, 4 * 24, out);
        std::fwrite(g->list.data() + (0x1806c - ab::GameState::kListBase), 1, 2 * 24, out);
        std::fwrite(g->item_count.data(), 4, g->item_count.size(), out);  // Milestone 51: the bag
        std::fwrite(g->item_order.data(), 4, 32, out);
        if (op54) {
            std::fwrite(items54.data(), 1, items54.size(), out54);
            std::fwrite(newobj54.data(), 1, newobj54.size(), out54);
        }
        if (op55) std::fwrite(&g->menu_bag_full, 4, 1, out55);
        ++cases;
    }
    std::fclose(out);
    std::fclose(out54);
    std::fclose(out55);
    std::printf("btlact_cases: %d cases\n", cases);
    return r.p == in.size() ? 0 : 5;
}
