#pragma once
// member_ability.h -- MEMBER_STATUS ability / passive / spell-list code of
// GameClass, ported 1-to-1 on the original's raw record images so it can be
// compared byte for byte with libjniproxy.so under unicorn
// (tools/parity/emu_member.py).
//
//   GameClass::LoadMagicData       @ 0x3de088..0x3de4f4  (0x58-byte records)
//   GameClass::LoadJobData         @ 0x3de4f8..0x3de99c  (0x98-byte records)
//   GameClass::LoadCommandAbility  @ 0x3de9a0..0x3deba0  (0x30-byte records)
//   GameClass::LoadPassiveAbility  @ 0x3deba4..0x3dee18  (0x30-byte records)
//   GameClass::LoadItemData        @ 0x3ddbf4..          (0x60-byte records,
//                                     only +0x10 / +0x19 / +0x20 are read here)
//   LoadBootData @ 0x3dd2e0: boot_data section [0x28] copied raw to
//                                     GameClass+0x4de68 (the spell link table)
//   GameClass::IsMagicLearn          @ 0x3e3ed8..0x3e4004
//   GameClass::InitMemberAbilitySlot @ 0x3e3bc8..0x3e3dc8
//   GameClass::AddPassiveAbility     @ 0x3e6270..0x3e6648
//   GameClass::SetMemberPassiveAbility @ 0x3e5fdc..0x3e626c
//   GameClass::SetMemberMgcLearnParam @ 0x3e4b88..0x3e4ca4 (no call site in
//                                     the binary; ported for completeness)
//   GameClass::MakeListToCommand     @ 0x3e24a8..0x3e27a8
//   GameClass::MakeList_Mgc          @ 0x3e2820..0x3e2ac4
//
// MEMBER_STATUS (0x4c4 bytes; roster at GameClass+0x1a180) fields used:
//   +0x30 s8 roster index of the member whose learned bits count
//   +0x34 u8 job            +0x4e..+0x56 s16 equipment item ids
//   +0x5c 32 B learned spells       +0x9c 16 B learned abilities
//   +0x11c s32 MP            +0x120 s32 condition bits
//   +0x124 / +0x128 / +0x12c / +0x130 passive flag words (OR)
//   +0x138 + 4 k  s32 passive stat terms (k = passive +0x25 / +0x26;
//                 k 0x1a / 0x1b take the maximum, the rest add; +0x13c is
//                 k 1 = the Counter rate CheckCounter @ 0x38ed3c reads)
//   +0x264 u16[20] usable spells per school   +0x28c u16[20] school level masks
//   +0x2b4 32 B usable spells                 +0x2f4 s16 count + s16[6] job commands
//   +0x302 s16 count + s16[6] set abilities   +0x310 s16 count + s16[127] passives
//   +0x410 u16
#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace ffd::game::ability {

constexpr size_t kMemberSize = 0x4c4;
constexpr int kRosterSize = 24;
constexpr int kMaxItems = 0x280;
using MemberImage = std::array<uint8_t, kMemberSize>;

// The monster records (GameClass+0x34398, 0x50 bytes each; the name pointer at +0 stays empty) of boot_data.dat's section 9.
struct MonsterRecords {
    int32_t count = 0;
    std::vector<uint8_t> rec;
};
MonsterRecords LoadMonsterData(const std::vector<uint8_t> &boot);

// GameClass record tables, laid out byte for byte like the original's
// MALLOC'd arrays (bytes a loader never writes stay 0).
// GameClass::ReadLevelData @ 0x3ddb18: boot_data.dat's section [0x20]..[0x24], the level records as they are.
std::vector<uint8_t> ReadLevelData(const std::vector<uint8_t> &boot);

struct Tables {
    int magic_count = 0, job_count = 0, command_count = 0, passive_count = 0;
    std::vector<uint8_t> magic;    // GameClass+0x343c0 -> count * 0x58
    std::vector<uint8_t> jobs;     // GameClass+0x4ddd0 -> count * 0x98
    std::vector<uint8_t> command;  // GameClass+0x343e8 -> count * 0x30
    std::vector<uint8_t> passive;  // GameClass+0x34410 -> count * 0x30
    std::vector<uint8_t> items;    // GameClass+0x25380, 0x280 * 0x60 (+0x10..+0x5f as LoadItemData
                                   // writes them: +0x10 kind, +0x19 passive, +0x20 flags, +0x26 equip
                                   // flags, +0x38.. armour / weapon terms, +0x40.. stat bonuses, ...)
    std::vector<uint8_t> magic_link;  // GameClass+0x4de68 (section [0x28])
    // GameClass+0x4ddf0 count / [GameClass+0x4ddf8] the fusion records (LoadFusionData, section [0x1c]), 12 bytes:
    // s16 +0 the fusion spell, u8 +2 the rate (x/256), +4 / +6 and +8 / +0xa two {kind, id} pairs (1 a command /
    // ability, 2 a spell).
    int fusion_count = 0;
    std::vector<uint8_t> fusion;
    int monster_count = 0;
    std::vector<uint8_t> monsters;  // GameClass+0x34398 -> count * 0x50 (GetEnemyData)
    // GameClass+0x213f8 -> boot_data section [0x20]..[0x24], copied raw by
    // LoadBootData @ 0x3dd1cc..0x3dd1fc: 9-byte level records (+2 s8:u8 HP
    // 8.8, +4 s8:u8 MP 8.8, +6 u8 stat, +7 BE32 total EXP).
    std::vector<uint8_t> levels;

    bool Parse(const std::vector<uint8_t> &boot_data, std::string *error);
};

// GameClass::GetEnemyData @ 0x3e7938 / GetCommandAbilityData @ 0x3e27ac: the record's place in its table, for any id (the
// original checks nothing: base + id * size), and the record itself (zeroes for an id without one).
int64_t EnemyOffset(int32_t id);
int64_t CommandAbilityOffset(int32_t id);
const uint8_t *EnemyRecord(const Tables &t, int32_t id);
const uint8_t *CommandAbilityRecord(const Tables &t, int32_t id);

// The rest of the GameClass state these functions read and write.
struct GameState {
    const Tables *t = nullptr;
    int32_t bag = 0;  // GameClass+0x21730 (SetUseItemBagNo)
    // GameClass+0x21494 + bag * 0x20 (party-wide learned spells) and
    // +0x214f4 + bag * 0x10 (party-wide learned abilities).
    std::array<std::array<uint8_t, 0x20>, 3> party_magic{};
    std::array<std::array<uint8_t, 0x10>, 3> party_ability{};
    std::array<MemberImage, kRosterSize> roster{};  // GameClass+0x1a180
    // The bag MakeListToCommand walks: [GameClass+0x25338] item counts by
    // id, [GameClass+0x25340] the 0x280 bag slots (item ids).
    std::array<int32_t, kMaxItems> item_count{};
    std::array<int32_t, kMaxItems> item_order{};
    // GameClass+0x17650..+0x185bc: the menu list MakeList* build
    // (+0x17650 columns, +0x17654 count, +0x1766c s32[0x280] ids,
    // +0x1806c u16[0x280] icons, +0x1856c bits[0x280] enabled).
    static constexpr uint32_t kListBase = 0x17650, kListSize = 0x185bc - 0x17650;
    std::array<uint8_t, kListSize> list{};
    int32_t list_flag = 0;  // GameClass+0x185bc: MakeList's third argument
    // GameClass+0x19ec4: the shop FieldClass::ScriptShop @ 0x3bcc70 fills: [0] kind (+0, 1 magic), [1] count (+4),
    // [2..4] +8 / +0xc / +0x10, [5 + i] the 64 ids (+0x14 + 4 i).
    std::array<int32_t, 5 + 64> shop{};
    // GameClass+0x21528: CreateMemberSelectAbilityList's list (s32 count,
    // s32 ids[0x80]).
    std::array<uint8_t, 0x204> select_list{};
    // GameClass+0x185c0: the s64 sort keys SortMemberSelectAbilityList gives the select list (GameClass::QuickSort's).
    std::array<int64_t, 0x80> select_keys{};
    std::array<int32_t, 3> money{};                   // GameClass+0x21488 + bag * 4
    std::array<int32_t, 3> drop_rate{{100, 100, 100}};  // GameClass+0x169d4: EXP / gil / AP %
    int32_t party = 0;  // GameClass+0x21424: the current party
    // GameClass+0x21428: 3 parties x 8 slots of roster indices (-1 = empty).
    // A slot index of 8 reads the next party's slot 0 (and party 2 slot 8
    // reads money[0]), as the original's flat indexing does.
    std::array<int32_t, 24> party_slots{};
    std::array<int32_t, 8> stat_base{};   // GameClass+0x21400: SetMemberEquipStatus's copy of +0x1d4..+0x1ec
    std::array<uint8_t, 4> job_open{};    // GameClass+0x21524: the jobs the party has (bit per job)
    std::array<int32_t, 5> fixed_stats{};  // GameClass+0x4deb4: the stats +0x12c bit 3 forces
    int32_t menu_mode = 0;          // GameClass+0x175f8 (3 = field menu)
    int32_t member_count = 0;       // GameClass+0x1a17c: ReadStartData's chara_set.dat count (21)
    // MenuClass (GameClass+0x34460) +0x2b4: MenuClass::Equip's "the bag is full" flag.
    int32_t menu_bag_full = 0;
    bool teleport_enabled = false;  // FieldClass::IsTeleportEnabled()

    int32_t ListCount() const;
    int32_t ListItem(int i) const;
};

bool IsMagicLearn(const GameState &g, const MemberImage &m, int magic);
void InitMemberAbilitySlot(const GameState &g, MemberImage &m, bool reset_set);
void AddPassiveAbility(GameState &g, MemberImage &m, int passive);
void SetMemberPassiveAbility(GameState &g, MemberImage &m);
void SetMemberMgcLearnParam(const GameState &g, MemberImage &m);
// GameClass::AddMemberSlotAbility(MEMBER_STATUS &, int) @ 0x3e5e34..0x3e5fd8:
// sets passive `k` in the first free run of +0x302 set slots its cost
// (+0x10) fits (later slots hold -1, -2, ... markers). Returns the original's
// bool (false when no slot is free).
bool AddMemberSlotAbility(const GameState &g, MemberImage &m, int k);
// GameClass::SetJobStatus @ 0x3e1028..0x3e10d4 (the set-slot count part):
// +0x302 = job +0x24, + 2 for Freelancer (job 1) at job level >= 20 (+0xc5),
// + 1 per job-level reward (+0x54 kind 3, +0x68 value 1) up to the job level
// (+0xc4 + job, when job +0x91 bit 0) while the count is <= 5.
void SetJobSlotCount(const GameState &g, MemberImage &m);
// GameClass::SetMemberEquipStatus @ 0x3e4060..0x3e40bc: the passive terms
// are rebuilt from zero (+0x124 / +0x12c / +0x130 = 0, +0x128 = job +0x18,
// +0x138..+0x1b7 = 0), then SetMemberPassiveAbility, then the inlined
// SetMemberCommandAbility (0x3e40c0..0x3e418c).
void EquipStatusPassives(GameState &g, MemberImage &m);
// GameClass::SetMemberCommandAbility @ 0x3e664c: battle commands +0x412 / +0x414.
void SetMemberCommandAbility(const GameState &g, MemberImage &m);
// GameClass::CreateMemberSelectAbilityList @ 0x3e4ca8: GameState::select_list.
int CreateMemberSelectAbilityList(GameState &g, const MemberImage &m, bool all);
bool IsMemberAddApEnable(const GameState &g, const MemberImage &m);  // @ 0x3e6a28

// Milestone 88 (game/ability_slots.cpp, tools/parity/emu_abil.py): the Ability page's helpers.
bool IsAbilitySetCheck(const GameState &g, int32_t id);
bool IsSetMemberSlotAbility(const GameState &g, const MemberImage &m, int32_t s, int32_t id);
bool ReleaseMemberSlotAbility(const GameState &g, MemberImage &m, int32_t s);
bool IsEquipChangeAbility(const GameState &g, int32_t id);
bool CheckRemoveAbilityEquipChange(const GameState &g, const MemberImage &m, int32_t s, int32_t id);
void MakeList_AbilitySetCheck(GameState &g, const MemberImage &m);
void SortMemberSelectAbilityList(GameState &g, const MemberImage &m, int32_t mode);
int32_t IsSetMemberSlotAbilityToUpper(const GameState &g, MemberImage &m, int32_t s, int32_t id);
// MenuClass::MenuKeySelect (GameClass::KeyRepeat(mask) answers through key_repeat).
int32_t MenuKeySelect(const std::function<int32_t(int32_t)> &key_repeat, int32_t cur, int32_t vertical, int32_t n,
                      int32_t wrap);
// GameClass::SetDialogSelectSE: get_item1 = MenuWidget::GetItem([GameClass+0x4dee8], 1)'s +0xac (NULL: none).
void SetDialogSelectSE(bool has_widget, const std::function<int32_t *()> &get_item1, int32_t n);
extern bool g_slots_canary;  // emu_abil's canary: IsSetMemberSlotAbilityToUpper puts back one marker short
// GameClass::SetJobStatus(MEMBER_STATUS &, bool) @ 0x3e0f90..0x3e1524: the
// level (+0x114) from EXP, the set-slot count, the job's HP / MP / stats
// (+0x1b8.. base, +0x1d4.. with the job-level bonus), the job-level rewards
// of every job the party has (reset only), then SetMemberEquipStatus.
void SetJobStatus(GameState &g, MemberImage &m, bool reset);
// GameClass::SetMemberEquipStatus(MEMBER_STATUS &) @ 0x3e4040..0x3e4b84:
// passives and commands, then the final stats +0x1f0.., the equipment
// (+0x20c.. attack / accuracy / defence, hands +0x224..+0x242), HP / MP
// caps and the usable spells.
void SetMemberEquipStatus(GameState &g, MemberImage &m);
// The level index (0-based, = MEMBER_STATUS +0x114) a total EXP reaches:
// the loop SetJobStatus @ 0x3e0fe0 and LevelUp @ 0x3e6898 share.
int LevelForExp(const GameState &g, int32_t exp);
void AddExp(GameState &g, int32_t slot, int32_t exp);  // GameClass::AddExp @ 0x3e6930
bool LevelUp(GameState &g, int32_t slot);               // GameClass::LevelUp @ 0x3e6828
// GameClass::AddAp(int, int) @ 0x3e6a8c: JP for the party slot's current
// job, job levels gained (each reward in the menu list: 1 ability, 2 spell,
// 3 slot), true when at least one job level was gained.
bool AddAp(GameState &g, int32_t slot, int32_t ap);
int32_t CalcViewAtc(const MemberImage &m);  // GameClass::CalcViewAtc @ 0x3e672c
// The roster index in party slot `slot` (GameClass+0x21428 + party * 32 +
// slot * 4), -1 when empty or outside the modelled fields.
int32_t PartySlot(const GameState &g, int32_t slot);
// FieldClass::SetMemberHp(MEMBER_STATUS *, int, bool absolute) @ 0x3d02b8..0x3d032c:
// none for null or stone (+0x120 bit 6); HP (+0x118) = v (or HP + v) kept in
// [KO ? 0 : 1, +0x1f0]; a KO member brought to HP >= 1 loses bit 7.
void SetMemberHp(MemberImage *m, int32_t v, bool absolute);
// FieldClass::SetMemberMp(MEMBER_STATUS *, int, bool absolute) @ 0x3d59d4..0x3d5a20:
// none for null, KO or stone; MP (+0x11c) = v (or MP + v) kept in [0, +0x1f4].
void SetMemberMp(MemberImage *m, int32_t v, bool absolute);
// MoveScript opcode 0x13 (RECOVER, u8 member: -1 the whole party), the
// handler at 0x3d3088..0x3d3100 (one member: GetMemberPosition ->
// GetPartyMemberData, statuses & 0xffffdf02, HP 0 -> 1, SetMemberHp(9999,
// true), SetMemberMp(999, true)) and 0x3d51c0..0x3d527c (party slots 0..7,
// the same with the two calls inlined; MP only when not KO / stone).
void EventRecover(GameState &g, int32_t member);
void AddMoney(GameState &g, int32_t v);                              // @ 0x3e3334
int MakeListToCommand(GameState &g, const MemberImage &m, int command, bool all_learned, bool all_usable);
// The bool is ignored by the original (0x3e28bc: MakeListToCommand(m, cmd, false, true)).
int MakeList_Mgc(GameState &g, const MemberImage &m, int command, bool unused);

// Field readers.
inline int32_t S32(const uint8_t *p) {
    return static_cast<int32_t>(static_cast<uint32_t>(p[0]) | static_cast<uint32_t>(p[1]) << 8 |
                                static_cast<uint32_t>(p[2]) << 16 | static_cast<uint32_t>(p[3]) << 24);
}
inline int16_t S16(const uint8_t *p) { return static_cast<int16_t>(p[0] | p[1] << 8); }
inline void W32Le(uint8_t *p, uint32_t v) {
    for (int i = 0; i < 4; ++i) p[i] = static_cast<uint8_t>(v >> (8 * i));
}

}  // namespace ffd::game::ability
