// menu_job.cpp -- MenuClass's top menu (MenuSelectFunc), the Job page (JobFunc, CreateJobList, keep_jobStatus /
// back_jobStatus, GetMemberJobLvMax), the Ability page (AbilityFunc, CreateSelectAbilityList) and the GameClass job /
// slot helpers they call (ChangeJob, IsJobAllMaster, IsLearnJob, SetMemberSlotAbility) (Milestone 87). See
// menu_class.h; verified by tools/parity/emu_menu.py (ops 63..76, tools/parity/menu_m87.py).
//
// PARITY-FILE: VERIFIED emu_menu (tools/parity/emu_menu.py ops 63..76: unicorn op-sequence cases)
//
// This software may be modified and distributed under the terms of the MIT license.
#include <cstring>

#include "game/field_party.h"
#include "game/menu_class.h"

namespace ffd::game::menucls {

bool g_job_canary = false;

namespace {

using ability::GameState;

int32_t Add(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) + static_cast<uint32_t>(b)); }
int32_t Sub(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) - static_cast<uint32_t>(b)); }
int32_t Mul(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) * static_cast<uint32_t>(b)); }
int32_t Max(int32_t a, int32_t b) { return a > b ? a : b; }  // MATH_MAX
int32_t Min(int32_t a, int32_t b) { return a < b ? a : b; }  // MATH_MIN
// C's % on 32-bit ints (sdiv + msub); the callers' divisors are never 0 / -1 with INT_MIN.
int32_t Rem(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<int64_t>(a) % b); }

party::Table Party(GameState &g) { return party::Table{&g.party, g.party_slots.data(), nullptr}; }
int32_t MemberID(GameState &g, int32_t slot) { return party::GetPartyMemberID(Party(g), slot); }      // @ 0x3e20e8
int32_t MemberData(GameState &g, int32_t slot) { return party::GetPartyMemberData(Party(g), slot); }  // @ 0x3e3710

// MEMBER_STATUS bytes of roster record `id`.
// PARITY: GLUE-ADAPTER the roster image's extent (the party slots hold -1 / 0..23)
uint8_t *Mem(GameState &g, int64_t id) {
    static ability::MemberImage scratch{};
    if (id < 0 || id >= ability::kRosterSize) {
        scratch.fill(0);
        return scratch.data();
    }
    return g.roster[static_cast<size_t>(id)].data();
}
int32_t R32(const uint8_t *p, int64_t o) {
    int32_t v;
    std::memcpy(&v, p + o, 4);
    return v;
}
void W32(uint8_t *p, int64_t o, int32_t v) { std::memcpy(p + o, &v, 4); }
// The record as a MEMBER_STATUS (Mem's record or its scratch).
ability::MemberImage &MemRef(GameState &g, int64_t id) { return *reinterpret_cast<ability::MemberImage *>(Mem(g, id)); }
int16_t RS16(const uint8_t *p, int64_t o) { return static_cast<int16_t>(p[o] | p[o + 1] << 8); }
void W16(uint8_t *p, int64_t o, int32_t v) {
    p[o] = static_cast<uint8_t>(v);
    p[o + 1] = static_cast<uint8_t>(v >> 8);
}

// A record of a GameClass table image (ability::Tables).
// PARITY: GLUE-ADAPTER the table image's extent (records past it read as zeros; the game's ids stay inside)
const uint8_t *Rec(const std::vector<uint8_t> &t, size_t stride, int64_t i) {
    static const std::array<uint8_t, 0x100> kZero{};
    if (i < 0 || static_cast<size_t>(i + 1) * stride > t.size()) return kZero.data();
    return t.data() + static_cast<size_t>(i) * stride;
}
const uint8_t *Job(const GameState &g, int64_t job) { return Rec(g.t->jobs, 0x98, job); }  // GameClass::GetJobData
const uint8_t *Pas(const GameState &g, int64_t id) { return Rec(g.t->passive, 0x30, id); }

// MenuClass image words at a computed offset (the job list +0x370 + 4 k, the anm slots +0x748 + 8 k).
// PARITY: GLUE-ADAPTER the image's extent (the callers' cursors stay inside the object)
int32_t At(const Image &m, int64_t off) {
    if (off < 0 || off + 4 > static_cast<int64_t>(kMenuSize)) return 0;
    return I32(m, static_cast<size_t>(off));
}
void SetAt(Image &m, int64_t off, int32_t v) {
    if (off < 0 || off + 4 > static_cast<int64_t>(kMenuSize)) return;
    SetI32(m, static_cast<size_t>(off), v);
}
int64_t P64(const Image &m, int64_t off) {
    if (off < 0 || off + 8 > static_cast<int64_t>(kMenuSize)) return 0;
    uint64_t v = 0;
    for (int i = 7; i >= 0; --i) v = v << 8 | m[static_cast<size_t>(off + i)];
    return static_cast<int64_t>(v);
}
// The anm object id in slot k (+0x748 + 8 k); emu_menu logs a pointer that is no anm object as 999.
// PARITY: GLUE-ADAPTER the harness's object ids (the slots hold ids, 0 NULL)
int32_t Anm(const Image &m, int64_t k) {
    const int64_t v = P64(m, 0x748 + 8 * k);
    if (k >= 0 && k < 24) return static_cast<int32_t>(v);
    return v == 0 ? 0 : 999;
}
// GameClass+0x2152c + 4 i: CreateMemberSelectAbilityList's ids.
// PARITY: GLUE-ADAPTER the list image's extent (the cursor stays inside the list)
int32_t SelectId(const GameState &g, int64_t i) {
    if (i < 0 || 8 + 4 * i > static_cast<int64_t>(g.select_list.size())) return 0;
    return R32(g.select_list.data(), 4 + 4 * i);
}
int32_t JobAt(const Image &m, int64_t k) { return At(m, 0x370 + 4 * k); }  // the job list +0x370 (+0x3c0 entries)

bool Key(Ctx &c, int32_t mask) { return c.h.Call(kKeyTrigger, {mask}) & 1; }
bool Rep(Ctx &c, int32_t mask) { return c.h.Call(kKeyRepeat, {mask}) & 1; }
void SE(Ctx &c, int32_t n) { c.h.Call(kReserveSE, {n}); }
void Reset(Ctx &c) { c.h.Call(kResetWidget, {1, 1}); }
// GameClass::StartDialog(a, NULL, system message n, 0x65, b, true) through the table [GameClass+0x4de00].
void Dialog(Ctx &c, int32_t n, int32_t b) { c.h.Call(kStartDialog, {n, 0, 0x65, b, 1}); }

// The job models' release (JobFunc @ 0x3fcfe4 / CreateJobList @ 0x3f91dc): PaletteCtrlClass::DisposeImage(0x13 + k),
// +0x828 + 4 k = -1 and the anm slot 8 + k released (k < 14).
void ReleaseJobModels(Ctx &c) {
    Image &m = c.menu.m;
    for (int32_t k = 0; k < 14; ++k) {
        c.h.Call(kDisposeImage, {k + 0x13});
        SetI32(m, 0x828 + 4 * static_cast<size_t>(k), -1);
        const int32_t anm = Anm(m, 8 + k);
        if (anm != 0) c.h.Call(kAnmRelease, {anm});
    }
}

// The member change's page re-entry (AbilityFunc @ 0x3fd7b8 / 0x3fd9a8): the list of member slot `slot`, the cursor
// on its first set slot.
void AbilityEnter(Ctx &c, int32_t slot) {
    Image &m = c.menu.m;
    SetI32(m, 0x38, slot);
    const int32_t d = MemberData(c.g, slot);
    CreateSelectAbilityList(c, d);
    const uint8_t *p = Mem(c.g, d);
    SetI32(m, 0x28, RS16(p, 0x302) >= 1 ? RS16(p, 0x2f4) : 0);
}

// The top menu's model reload on the menu key (MenuSelectFunc @ 0x3fc8b4 / 0x3fc98c).
void ToggleModels(Ctx &c) {
    Image &m = c.menu.m;
    SE(c, 1);
    SetI32(m, 0x5f0, I32(m, 0x5f0) ^ 1);
    const int32_t mode = I32(m, 0x5f0);
    for (int32_t i = 0; i < 8; ++i)
        if (GetPartyMemberIDList(c.g, i) != -1) ReloadMemberModel(c, i, mode == 1 ? 1 : 0);
}

// The optimum equipment after an ability change (AbilityFunc @ 0x3fdbb0 / 0x3fe000).
void AbilityStrong(Ctx &c, int32_t d) {
    if (!SetEquipStrongForAbility(c, d)) return;
    c.h.Call(kSetMemberEquipStatus, {d});
    c.h.Call(kSetJobStatus, {d, 0});
    c.h.Call(kSetMemberEquipStatus, {d});
    SetI32(c.menu.m, 0x14, 5);
}

}  // namespace

// PARITY: VERIFIED GameClass::IsLearnJob @ 0x3e3dcc..0x3e3e00; emu_menu
bool IsLearnJob(const GameState &g, int32_t job) {
    if (static_cast<uint32_t>(job) > 0x13u) return false;
    return (g.job_open[static_cast<size_t>(job) >> 3] >> (job & 7)) & 1;
}

// PARITY: VERIFIED GameClass::IsJobAllMaster @ 0x3e3a6c..0x3e3af8; emu_menu
bool IsJobAllMaster(Ctx &c, int32_t member) {
    const uint8_t *m = Mem(c.g, member);
    if (!(m[0xbc] & 1)) return false;
    const int32_t n = c.g.t->job_count;
    for (int32_t i = 0; i < n; ++i) {
        const uint8_t *j = Job(c.g, i);
        if (!(j[0x91] & 1) || !(j[0x10] & m[0x32])) continue;
        if (static_cast<int8_t>(m[0xc4 + i]) < 0x14) return false;
    }
    return true;
}

// PARITY: VERIFIED MenuClass::GetMemberJobLvMax @ 0x402a38..0x402b8c; emu_menu
int32_t GetMemberJobLvMax(Ctx &c, int32_t job) {
    int32_t best = 0;
    for (int32_t i = 0; i < 8; ++i) {
        const int32_t d = MemberData(c.g, i);
        if (d == -1) continue;
        const int32_t v = static_cast<int8_t>(Mem(c.g, d)[0xc4 + static_cast<int64_t>(job)]);
        best = i == 0 ? Max(v, 0) : (best < v ? v : best);
    }
    return best;
}

// PARITY: VERIFIED MenuClass::keep_jobStatus @ 0x402750..0x4027a8; emu_menu
void KeepJobStatus(Ctx &c, int32_t member) {
    Image &m = c.menu.m;
    uint8_t *p = Mem(c.g, member);
    for (int32_t k = 0; k < 5; ++k) SetI32(m, 0x694 + 4 * static_cast<size_t>(k), RS16(p, 0x4e + 2 * k));
    for (int32_t k = 0; k < 6; ++k) SetI32(m, 0x6a8 + 4 * static_cast<size_t>(k), RS16(p, 0x304 + 2 * k));
    SetI32(m, 0x6c0, R32(p, 0x118));
    SetI32(m, 0x6c4, R32(p, 0x11c));
    for (int32_t k = 0; k < 5; ++k) W16(p, 0x4e + 2 * k, 0);
}

// PARITY: VERIFIED MenuClass::back_jobStatus @ 0x4027a8..0x4028b4 (SetMemberSlotAbility real); emu_menu
void BackJobStatus(Ctx &c, int32_t member) {
    Image &m = c.menu.m;
    uint8_t *p = Mem(c.g, member);
    W16(p, 0x56, I32(m, 0x6a4));
    for (int32_t k = 0; k < 4; ++k) W16(p, 0x4e + 2 * k, I32(m, 0x694 + 4 * static_cast<size_t>(k)));
    for (int32_t k = 0; k < 6; ++k) {
        const int32_t id = I32(m, 0x6a8 + 4 * static_cast<size_t>(k));
        if (id != 0) SetMemberSlotAbility(c, member, k, id);
    }
    W32(p, 0x118, I32(m, 0x6c0));
    W32(p, 0x11c, I32(m, 0x6c4));
    c.h.Call(kSetMemberEquipStatus, {member});
}

// PARITY: VERIFIED GameClass::SetMemberSlotAbility @ 0x3e1528..0x3e1680; emu_menu
bool SetMemberSlotAbility(Ctx &c, int32_t member, int32_t slot, int32_t id) {
    if (slot < 0 || id < 1) return false;
    uint8_t *p = Mem(c.g, member);
    const uint32_t size = Pas(c.g, static_cast<uint32_t>(id))[0x10];  // (umaddl: the id unsigned)
    if (Add(static_cast<int32_t>(size), slot) > RS16(p, 0x302)) return false;
    const int64_t base = slot;
    if (size == 0) {
        W16(p, 0x304 + 2 * base, id);
        return true;
    }
    // 0x3e158c: free the slots it covers (a negative entry is the offset back to its ability's first slot).
    for (int64_t k = 0; k < static_cast<int64_t>(size); ++k) {
        const int64_t x = k + base;
        const int16_t v = RS16(p, 0x304 + 2 * x);
        if (v == 0) continue;
        int32_t head = Add(static_cast<int32_t>(x), v < 0 ? v : 0);
        W16(p, 0x304 + 2 * static_cast<int64_t>(head), 0);
        head = Add(head, 1);
        if (head >= RS16(p, 0x302)) continue;
        for (int64_t y = head;;) {
            if (RS16(p, 0x304 + 2 * y) >= 0) break;
            W16(p, 0x304 + 2 * y, 0);
            ++y;
            if (y >= RS16(p, 0x302)) break;
        }
    }
    W16(p, 0x304 + 2 * base, id);
    for (int64_t k = 1; k < static_cast<int64_t>(size); ++k) W16(p, 0x304 + 2 * (base + k), static_cast<int32_t>(-k));
    return true;
}

// PARITY: VERIFIED GameClass::ChangeJob(MEMBER_STATUS &, int, bool) @ 0x3e394c..0x3e3a6c (SetJobStatus hooked); emu_menu
bool ChangeJob(Ctx &c, int32_t member, int32_t job, bool unequip) {
    GameState &g = c.g;
    uint8_t *p = Mem(g, member);
    if (unequip) {
        for (int64_t k = 0; k < 5; ++k) {
            const int16_t id = RS16(p, 0x4e + 2 * k);
            if (Rec(g.t->items, 0x60, id)[0x10] != 0x19) {
                // [GameClass+0x25338][id] (the counts) / [GameClass+0x25340] (the 0x280 bag slots).
                static int32_t dummy;
                dummy = 0;
                int32_t &cnt = id >= 0 && id < ability::kMaxItems ? g.item_count[static_cast<size_t>(id)] : dummy;
                const int32_t old = cnt;
                const int32_t v = Max(Min(Add(old, 1), 0x63), 0);
                cnt = v;
                if (v == 0) {
                    for (int32_t &s : g.item_order)
                        if (s == id) {
                            s = 0;
                            break;
                        }
                } else if (old == 0) {
                    for (int32_t &s : g.item_order)
                        if (s == 0) {
                            s = id;
                            break;
                        }
                }
            }
            W16(p, 0x4e + 2 * k, 0);
        }
    }
    p[0x34] = static_cast<uint8_t>(job);
    c.h.Call(kSetJobStatus, {member, 1});
    return true;
}

// PARITY: VERIFIED GameClass::ChangeJob(MEMBER_STATUS &, int) @ 0x3e0f74..0x3e0f90; emu_menu
bool ChangeJob(Ctx &c, int32_t member, int32_t job) {
    ChangeJob(c, member, job, true);
    return true;
}

// PARITY: VERIFIED MenuClass::CreateJobList @ 0x3f907c..0x3f92f8; emu_menu
void CreateJobList(Ctx &c, int32_t member) {
    Image &m = c.menu.m;
    GameState &g = c.g;
    uint8_t *p = Mem(g, member);
    SetI32(m, 0x3c0, 0);
    if (!(p[0xbc] & 1)) return;
    // 0x3f9110: the jobs the party has that the member may take.
    if (g.t->job_count >= 2) {
        for (int64_t i = 1; i < g.t->job_count; ++i) {
            if (!IsLearnJob(g, static_cast<int32_t>(i))) continue;
            if (!(Job(g, i)[0x10] & p[0x32])) continue;
            SetAt(m, 0x370 + 4 * static_cast<int64_t>(I32(m, 0x3c0)), static_cast<int32_t>(i));
            SetI32(m, 0x3c0, I32(m, 0x3c0) + 1);
        }
        // 0x3f9160: sorted by the job record's +0x90 (the swap keeps the scan going with the new pivot).
        if (I32(m, 0x3c0) >= 2) {
            for (int64_t a = 0; a < static_cast<int64_t>(I32(m, 0x3c0)) - 1; ++a) {
                for (int64_t b = a; b < I32(m, 0x3c0); ++b) {
                    const int32_t jb = JobAt(m, b), ja = JobAt(m, a);
                    if (Job(g, jb)[0x90] >= Job(g, ja)[0x90]) continue;
                    SetAt(m, 0x370 + 4 * a, jb);
                    SetAt(m, 0x370 + 4 * b, ja);
                }
            }
        }
    }
    ReleaseJobModels(c);
    // 0x3f9220: the job models (the member wears each job in turn).
    SetI32(m, 0x74, 0);
    const uint8_t job = p[0x34];
    int32_t cur = -1;  // w23: the member's own job's anm slot
    for (int64_t k = 0; k < I32(m, 0x3c0); ++k) {
        const int32_t j = JobAt(m, k);
        if (j == job) {
            cur = static_cast<int32_t>(k) + 8;
            SetI32(m, 0x74, static_cast<int32_t>(k));
        }
        p[0x34] = static_cast<uint8_t>(j);
        const int32_t r = c.h.Call(kReadPlayerJobModel, {member, Anm(m, 8 + k), static_cast<int32_t>(k) + 0x13,
                                                         At(m, 0x828 + 4 * k), 0, 1, 0, 1});
        SetAt(m, 0x828 + 4 * k, r);
        c.h.Call(kSetAnimeID, {Anm(m, 8 + k), 0});
    }
    p[0x34] = job;
    c.h.Call(kSetParentData, {Anm(m, 22), Anm(m, cur)});
    m[0x3c4] = 0;
}

// PARITY: VERIFIED MenuClass::CreateSelectAbilityList @ 0x3f93f8..0x3f952c (CreateMemberSelectAbilityList real); emu_menu
void CreateSelectAbilityList(Ctx &c, int32_t member) {
    Image &m = c.menu.m;
    GameState &g = c.g;
    uint8_t *p = Mem(g, member);
    ability::CreateMemberSelectAbilityList(g, *reinterpret_cast<const ability::MemberImage *>(p), false);
    ability::SortMemberSelectAbilityList(g, MemRef(g, member), Max(I32(m, 0x2d0), 0));
    SetI32(m, 0xbe4, 0);
    SetI32(m, 0x2c, 0);
    SetI32(m, 0xbe8, R32(g.select_list.data(), 0) + 1);
    ability::MakeList_AbilitySetCheck(g, MemRef(g, member));
    SetI32(m, 0x3d0, R32(p, 0x12c) & 7);
    c.menu.g4deb0 &= ~2;
    const int32_t n = RS16(p, 0x302);
    for (int32_t k = 0; k < n; ++k) SetAt(m, 0x3d4 + 4 * k, RS16(p, 0x304 + 2 * k));
}

// PARITY: VERIFIED MenuClass::MenuSelectFunc @ 0x3fc4e8..0x3fcc5c; emu_menu
bool MenuSelectFunc(Ctx &c) {
    Image &m = c.menu.m;
    GameState &g = c.g;
    const int32_t sub = I32(m, 0x40);
    const auto open = [&]() {  // 0x3fcbc4: the page +0x20 + 1
        SetI32(m, 0x14, Add(I32(m, 0x20), 1));
        return false;
    };
    if (sub == 0) {
        c.h.Call(kReserveSoft, {9, 1});
        if (Key(c, 0x100020) || static_cast<uint32_t>(Sub(I32(m, 0xba8), 0x33)) <= 9u) {
            // 0x3fc560: the command +0x20 (bit +0x20 + 1 of +0x1c: enabled).
            const int32_t cmd = I32(m, 0x20);
            bool ok = (static_cast<uint32_t>(I32(m, 0x1c)) >> (static_cast<uint32_t>(cmd + 1) & 31)) & 1;
            if (ok && static_cast<uint32_t>(cmd) >= 8u) {
                if (cmd == 9) ok = c.menu.e3_mode == 0 && (c.h.Call(kIsSaveEnabled, {}) & 1);
                else ok = cmd == 8 && c.menu.e3_mode == 0;
            }
            if (!ok) {
                SE(c, 3);
                return false;
            }
            SE(c, 1);
            if ((0x3c4ull >> (static_cast<uint32_t>(I32(m, 0x20)) & 63)) & 1) return open();
            SetI32(m, 0x40, 1);
            Reset(c);
            SetI32(m, 0x38, c.h.Call(kGetNextMemberPos, {0, 1}));
            return false;
        }
        if (Key(c, 0x200000) || I32(m, 0xba8) == 0x187) {
            ToggleModels(c);
            return false;
        }
        if (Key(c, 0x400000) || I32(m, 0xba8) == 0x186) {
            SE(c, 1);
            return true;
        }
        int32_t next;
        if (Rep(c, 0x20004)) {
            SE(c, 1);
            next = Add(I32(m, 0x20), 9);
        } else if (Rep(c, 0x80100)) {
            SE(c, 1);
            next = Add(I32(m, 0x20), 1);
        } else {
            const int32_t v = Sub(I32(m, 0xbac), 0x33);
            if (static_cast<uint32_t>(v) <= 9u) SetI32(m, 0x20, v);
            return false;
        }
        SetI32(m, 0x20, Rem(next, 10));
        return false;
    }
    if (sub != 1) return false;
    // 0x3fc5d4: the member pick.
    const int32_t wid = static_cast<int32_t>(P64(m, 0xc10));
    c.h.Call(kReserveSoft, {9, 1});
    int32_t pos = I32(m, 0x38);  // w23
    bool stay = false;           // w22: no page opens
    bool picked = false;
    if (wid != 0) {
        c.h.Call(kGetItem, {wid, 0});
        c.h.Call(kGetItem, {wid, 1});
        WidgetItem &a = c.menu.item, &b = c.menu.item1;
        const auto ent = [&c](int32_t id) -> WidgetEntry & {
            static WidgetEntry dummy;
            dummy = WidgetEntry{};
            return id >= 0 && id < static_cast<int32_t>(c.menu.entry.size()) ? c.menu.entry[static_cast<size_t>(id)]
                                                                                : dummy;
        };
        const auto tab = [](const WidgetItem &it, int64_t i) {
            return i >= 0 && i < 8 ? it.b0[static_cast<size_t>(i)] : 0;
        };
        const int32_t n = a.ac;
        if (n >= 1) {
            // 0x3fc640: the first entry both lists can show becomes current (unless already).
            for (int64_t i = 0; i < n; ++i) {
                const int32_t eb = tab(b, i);
                if (!(a.f != 0 && ent(tab(a, i)).f != 0)) {
                    if (b.f == 0 || ent(eb).f == 0) continue;
                    if (a.f == 0) a.e0 = tab(a, i);
                }
                if (b.f == 0) b.e0 = tab(b, i);
                if (a.d8 != 0) a.e0 = a.d8;
                if (b.d8 != 0) b.e0 = b.d8;
                break;
            }
            for (int64_t i = 0; i < n; ++i) {
                ent(tab(a, i)).b8 = a.e0 == tab(a, i);
                ent(tab(b, i)).b4 = b.e0 == tab(b, i);
            }
        }
        const Widget &w = c.menu.widget[static_cast<size_t>(wid) < c.menu.widget.size() ? wid : 0];
        if (w.w40 == 1) {
            const bool none = MemberID(g, w.w48) == -1;
            stay = none;
            if (!none) pos = w.w48;
            picked = true;
        }
    }
    if (!picked) {
        bool go = Key(c, 0x100020);
        if (!go) {
            const int32_t v = I32(m, 0xba8);
            go = (static_cast<uint32_t>(v) >> 4) == 0x4e2u && MemberID(g, v & 7) != -1;
        }
        if (go) {  // 0x3fc760
            SE(c, 1);
            if (pos != I32(m, 0x38)) SetI32(m, 0x38, pos);
            return open();
        }
        if (Key(c, 0x200000) || I32(m, 0xba8) == 0x187) {
            ToggleModels(c);
        } else if (Key(c, 0x400000) || I32(m, 0xba8) == 0x186) {
            SE(c, 1);
            const int32_t first = I32(m, 0xc);
            if (first == 7 || first == 0) {
                SetI32(m, 0x40, 0);
                Reset(c);
            } else {
                SetI32(m, 0x14, first);
            }
        } else if (Rep(c, 0x20004)) {
            pos = c.h.Call(kGetNextMemberPos, {Sub(pos, 1), -1});
        } else if (Rep(c, 0x80100)) {
            pos = c.h.Call(kGetNextMemberPos, {Add(pos, 1), 1});
        } else {
            const int32_t v = I32(m, 0xbac);
            if ((static_cast<uint32_t>(v) >> 4) == 0x4e2u && MemberID(g, v & 7) != -1) pos = Rem(Sub(v, 0x4e20), 8);
        }
        stay = true;
    }
    // 0x3fcba0.
    if (pos != I32(m, 0x38)) SetI32(m, 0x38, pos);
    if (stay) return false;
    return open();
}

// PARITY: VERIFIED MenuClass::JobFunc @ 0x3fcc5c..0x3fd5b8 (jump table 0x319dd2); emu_menu
bool JobFunc(Ctx &c) {
    Image &m = c.menu.m;
    GameState &g = c.g;
    const int32_t slot = I32(m, 0x38);  // w21
    const int32_t d = MemberData(g, slot);
    uint8_t *p = Mem(g, d);
    c.h.Call(kReserveSoft, {0, 1});
    switch (static_cast<uint32_t>(I32(m, 0x40))) {
        case 0: {  // 0x3fccd0: the command (+0x24: 0 change, 1 master)
            if (Key(c, 0x100020) || I32(m, 0xba8) == Add(I32(m, 0x24), 0x45)) {
                if (!(p[0xbc] & 1)) {
                    SE(c, 3);
                    return false;
                }
                SE(c, 1);
                SetI32(m, 0x40, 1);
                Reset(c);
                return false;
            }
            const int32_t v = I32(m, 0xba8);
            if (static_cast<uint32_t>(Sub(v, 0x45)) <= 1u) {
                SE(c, 1);
                SetI32(m, 0x24, Sub(I32(m, 0xba8), 0x45));
                return false;
            }
            if (SelectMember(c, 1, 0x41)) {  // 0x3fcfd4: back to the top (the job models released)
                if (I32(m, 0x14) == 1) return false;
                ReleaseJobModels(c);
                c.h.Call(kAnmRelease, {Anm(m, 22)});
                return false;
            }
            const int32_t now = I32(m, 0x38);
            if (slot != now) {  // 0x3fd418
                CreateJobList(c, MemberData(g, now));
                SetI32(m, 0x28, 0);
                return false;
            }
            if (Rep(c, 0x50050)) {
                SE(c, 1);
                SetI32(m, 0x24, Rem(Add(I32(m, 0x24), 1), 2));
            }
            return false;
        }
        case 1: {  // 0x3fcd24: the job list
            if (IsJobAllMaster(c, d) && p[0xc5] == 0) {  // 0x3fcf90: the all-master notice
                if (I32(m, 0xbd0) != 0) {
                    SelectMember(c, 1, 0x41);
                    return false;
                }
                p[0xc5] = 0x14;
                c.h.Call(kGetSystemMessage, {0x1e2});
                c.h.Call(kGetSystemMessage, {0x1e3});
                c.h.Call(kStartDialog, {0x1e3, 0, 0x65, 0, 1});
                SE(c, 2);
                c.h.Call(kSetJobStatus, {d, 0});
                return false;
            }
            if (Key(c, 0x400000) || I32(m, 0xba8) == 0x186) {
                SE(c, 1);
                SetI32(m, 0x40, 0);
                Reset(c);
                return false;
            }
            bool pick;  // 0x3fd0a8: the job under the cursor is chosen
            if (SelectMember(c, 1, 0x41)) {
                pick = true;
            } else {
                pick = I32(m, 0xba8) == Add(I32(m, 0x28), 0x4e20);
            }
            if (pick) {
                const int32_t job = JobAt(m, I32(m, 0x28));
                const uint8_t *jd = Job(g, job);
                const int32_t cmd = I32(m, 0x24);
                if (cmd == 1) {  // 0x3fd2f0: master the job (a job point)
                    if (R32(p, 0xc0) < 1 || !(jd[0x91] & 1) || static_cast<int8_t>(p[0xd8 + static_cast<int64_t>(job)]) > 0x13) {
                        SE(c, 3);
                        return false;
                    }
                    c.h.Call(kSetUserValue, {0, job});
                    SE(c, 1);
                    c.h.Call(kGetSystemMessage, {0x6e});
                    c.h.Call(kStartDialog, {0x6e, 1, 0x64, 2, 1});
                    ability::SetDialogSelectSE(c.menu.g4dee8 != 0, [] { return static_cast<int32_t *>(nullptr); }, 2);
                    SetI32(m, 0x40, 10);
                    Reset(c);
                    return false;
                }
                if (cmd != 0) return false;
                if (!(p[0xbc] & 1)) {
                    SE(c, 3);
                    return false;
                }
                // 0x3fd0e4: the change preview (the stats under the new job, then back).
                SE(c, 1);
                SetI32(m, 0x40, 2);
                Reset(c);
                SetI32(m, 0x2c, 0);
                SetI32(m, 0x30, 0);
                SetI32(m, 0xbe4, 0);
                const int32_t hp = R32(p, 0x118);
                for (int32_t k = 0; k < 7; ++k) SetI32(m, 0x308 + 4 * static_cast<size_t>(k), R32(p, 0x1d4 + 4 * k));
                const int32_t mp = R32(p, 0x11c);
                KeepJobStatus(c, d);
                const uint8_t own = p[0x34];
                ChangeJob(c, d, JobAt(m, I32(m, 0x28)));
                for (int32_t k = 0; k < 7; ++k) SetI32(m, 0x33c + 4 * static_cast<size_t>(k), R32(p, 0x1d4 + 4 * k));
                ChangeJob(c, d, own);
                BackJobStatus(c, d);
                W32(p, 0x118, Min(hp, R32(p, 0x1f0)));
                W32(p, 0x11c, Min(mp, R32(p, 0x1f4)));
                const int32_t cur = I32(m, 0x28);
                c.h.Call(kSetAnimeID, {Anm(m, 8 + static_cast<int64_t>(cur)), JobAt(m, cur) == p[0x34] ? 0 : 0xe});
                return false;
            }
            const int32_t now = I32(m, 0x38);  // 0x3fd388
            if (slot != now) {
                if (!(Mem(g, MemberData(g, now))[0xbc] & 1)) {
                    SetI32(m, 0x40, 0);
                    Reset(c);
                    return false;
                }
                CreateJobList(c, MemberData(g, I32(m, 0x38)));
                SetI32(m, 0x28, 0);
                return false;
            }
            const int32_t n = I32(m, 0x3c0);
            if (n < 2) return false;
            if (Rep(c, 0x40040)) {
                SE(c, 1);
                SetI32(m, 0x28, Rem(Add(I32(m, 0x28), 1), g_job_canary ? n - 1 : I32(m, 0x3c0)));
                return false;
            }
            if (Rep(c, 0x10010)) {
                SE(c, 1);
                const int32_t w8 = I32(m, 0x28);
                SetI32(m, 0x28, Sub(w8, 1));
                if (w8 <= 0) SetI32(m, 0x28, Sub(I32(m, 0x3c0), 1));
                return false;
            }
            int32_t to;  // w20
            bool check = true;  // (the 0x3fd594 no-move check)
            const int32_t w8 = I32(m, 0x28);
            if (Rep(c, 0x20004)) {  // up a row (4 jobs a row, 3 rows)
                const int32_t cnt = I32(m, 0x3c0);
                if (w8 <= 3) {
                    const int32_t w11 = cnt > 8 ? Add(w8, 8) : w8;
                    const bool lt = (Add(w8, 8) < cnt && cnt > 8) || cnt < 5;
                    const int32_t w10 = lt ? w11 : Add(w8, 4);
                    to = cnt > w10 ? w10 : w8;
                } else if (static_cast<uint32_t>(w8) > 7u) {
                    to = Sub(static_cast<uint32_t>(w8) < 11u ? w8 : 11, 4);
                } else {
                    to = Sub(w8, 4);
                    check = false;
                }
            } else if (Rep(c, 0x80100)) {  // down a row
                const int32_t cnt = I32(m, 0x3c0);
                if (w8 <= 3) {
                    const int32_t w10 = Add(w8, 4);
                    to = cnt > w10 ? w10 : w8;
                } else if (static_cast<uint32_t>(w8) > 7u) {
                    to = Sub(static_cast<uint32_t>(w8) < 11u ? w8 : 11, 8);
                } else {
                    const int32_t w10 = Add(w8, 4);
                    to = cnt > w10 ? w10 : Sub(w8, 4);
                    check = false;
                }
            } else {
                const int32_t v = I32(m, 0xba8);
                if (v < 0x4e20 || v >= Add(I32(m, 0x3c0), 0x4e20)) return false;
                SE(c, 1);
                SetI32(m, 0x28, Sub(I32(m, 0xba8), 0x4e20));
                return false;
            }
            if (check && to == w8) return false;
            SE(c, 1);
            SetI32(m, 0x28, to);
            return false;
        }
        case 2: {  // 0x3fcd7c: the change preview
            if (Key(c, 0x100020) || I32(m, 0xba8) == 0x189) {
                SetI32(m, 0x3c8, 0);
                if (JobAt(m, I32(m, 0x28)) == p[0x34]) {
                    SE(c, 3);
                    return false;
                }
                if (EquipTakeOffAll(c, I32(m, 0x38))) {
                    SE(c, 3);
                    Dialog(c, 0x32, 2);
                    return false;
                }
                SE(c, 1);
                SetI32(m, 0x14, 2);
                SetI32(m, 0x44, 2);
                return false;
            }
            const bool lr = Key(c, 0x50050);
            if ((lr || I32(m, 0xba8) == 0x188) && I32(m, 0x3c0) >= 1) {
                const int32_t job = JobAt(m, I32(m, 0x28));
                if (job < 2) return false;
                SetI32(m, 0x6c8, GetMemberJobLvMax(c, job));
                SetI32(m, 0xbe4, 0);  // (the 8-byte constant 0x6f3a0: {0, 20})
                SetI32(m, 0xbe8, 20);
                SE(c, 1);
                SetI32(m, 0x2c, I32(m, 0x2c) ^ 1);
                return false;
            }
            if (Key(c, 0x400000) || I32(m, 0xba8) == 0x186) {
                SE(c, 1);
                SetI32(m, 0x40, 1);
                Reset(c);
                c.h.Call(kSetAnimeID, {Anm(m, 8 + static_cast<int64_t>(I32(m, 0x28))), 0});
            }
            return false;
        }
        case 10: {  // 0x3fcdd4: the master dialog's answer
            const int32_t r = c.h.Call(kGetDialogResult, {});
            if (r == 0x67 || r == 0x65) {
                SetI32(m, 0x40, 1);
                Reset(c);
            } else if (r == 0x64) {
                uint8_t &lv = p[0xd8 + static_cast<int64_t>(JobAt(m, I32(m, 0x28)))];
                lv = static_cast<uint8_t>(lv + 1);
                SetI32(m, 0x40, 1);
                W32(p, 0xc0, Sub(R32(p, 0xc0), 1));
                Reset(c);
            }
            return false;
        }
        default: return false;
    }
}

// PARITY: VERIFIED MenuClass::AbilityFunc @ 0x3fd5b8..0x3fe0c0 (jump table 0x319ddd); emu_menu
bool AbilityFunc(Ctx &c) {
    Image &m = c.menu.m;
    GameState &g = c.g;
    int32_t w21 = I32(m, 0x38);
    int32_t d = MemberData(g, w21);
    uint8_t *p = Mem(g, d);
    if (c.menu.g4def0 & 1) return false;  // GameClass::IsDialogExec
    const uint32_t sub = static_cast<uint32_t>(I32(m, 0x40));
    const auto any_key = [&c]() { return Key(c, 0x7f03fe) || c.menu.touch10 != 0; };
    const auto sort = [&](int32_t page) {  // 0x3fd67c: the sort order, then page `page`
        SE(c, 1);
        const int32_t s = Rem(Add(I32(m, 0x2d0), 1), 3);
        SetI32(m, 0x2d0, s);
        ability::SortMemberSelectAbilityList(g, MemRef(g, d), s);
        ability::MakeList_AbilitySetCheck(g, MemRef(g, d));
        SetI32(m, 0xbe4, 0);
        SetI32(m, 0x2c, 0);
        SetI32(m, 0x40, page);
        Reset(c);
        return false;
    };
    const auto tail = [&]() {  // 0x3fdce8
        if (I32(m, 0x40) == 0x15 && I32(m, 0x14) == 2) {
            SetI32(m, 0x40, 1);
            Reset(c);
        }
        return false;
    };
    const auto busy = [&]() {  // 0x3fdb14: the bag cannot take the equipment
        SE(c, 3);
        Dialog(c, 0x32, 2);
        return tail();
    };
    const auto done = [&]() {  // 0x3fdc9c
        c.h.Call(kSetMemberEquipStatus, {d});
        ability::MakeList_AbilitySetCheck(g, MemRef(g, d));
        SetI32(m, 0x40, 0);
        Reset(c);
        return tail();
    };
    switch (sub) {
        case 22:  // 0x3fd79c: back from the optimum dialog
            c.h.Call(kSetRemainDialog, {0});
            SetI32(m, 0x38, I32(m, 0x3c));
            AbilityEnter(c, I32(m, 0x3c));
            SetI32(m, 0x40, 0);
            Reset(c);
            return false;
        case 23: SetI32(m, 0x14, 0); return false;
        case 20:
            if (!any_key()) return false;
            [[fallthrough]];
        case 0: break;
        case 21:
            if (!any_key()) return false;
            [[fallthrough]];
        case 1: {  // 0x3fd6f4: the ability list
            c.h.Call(kReserveSoft, {0x12, 1});
            if (Key(c, 0x200000) || I32(m, 0xba8) == 0x18a) return sort(0x15);
            if (Key(c, 0x100020) || I32(m, 0xba8) == Add(I32(m, 0x2c), 0x4e20)) {
                SE(c, 1);
                const int32_t cur = I32(m, 0x2c);
                const int32_t s = Sub(I32(m, 0x28), RS16(p, 0x2f4));  // w21: the set slot
                if (cur == 0) {  // 0x3fd9d8: remove the slot's ability
                    const int16_t v = RS16(p, 0x304 + 2 * static_cast<int64_t>(s));
                    if (v < 1) {
                        SE(c, 3);
                        return tail();
                    }
                    if (ability::IsEquipChangeAbility(g, static_cast<uint16_t>(v)) &&
                        !IsEquipTakeOffAll(c, static_cast<int8_t>(p[0x30])))
                        return busy();
                    ability::ReleaseMemberSlotAbility(g, MemRef(g, d), s);
                    return done();
                }
                const int32_t id = SelectId(g, Sub(cur, 1));
                if (ability::IsAbilitySetCheck(g, id)) {
                    SE(c, 3);
                    return tail();
                }
                if (ability::IsEquipChangeAbility(g, id) ||
                    ability::IsEquipChangeAbility(g, RS16(p, 0x304 + 2 * static_cast<int64_t>(s)))) {
                    if (!IsEquipTakeOffAll(c, static_cast<int8_t>(p[0x30]))) return busy();
                }
                if (ability::IsSetMemberSlotAbility(g, MemRef(g, d), s, id)) {
                    if (ability::CheckRemoveAbilityEquipChange(g, MemRef(g, d), s, id) &&
                        !IsEquipTakeOffAll(c, static_cast<int8_t>(p[0x30])))
                        return busy();
                    SetMemberSlotAbility(c, d, s, id);
                    return done();
                }
                const int32_t up = ability::IsSetMemberSlotAbilityToUpper(g, MemRef(g, d), s, id);
                if (up < 0 || !SetMemberSlotAbility(c, d, up, id)) {
                    SE(c, 3);
                    return tail();
                }
                SetI32(m, 0x28, Add(up, RS16(p, 0x2f4)));
                return done();
            }
            if (Key(c, 0x400000) || I32(m, 0xba8) == 0x186) {
                SE(c, 1);
                SetI32(m, 0x40, 0);
                Reset(c);
                return tail();
            }
            const int32_t t = Sub(I32(m, 0xba8), 0x2710);
            if (static_cast<uint32_t>(t) >> 4 <= 0x270u) {  // a slot tap
                SetI32(m, 0x28, t);
                SE(c, 1);
                SetI32(m, 0x40, 0);
                Reset(c);
                return tail();
            }
            const int32_t was = I32(m, 0x2c);  // 0x3fdf18: the list cursor
            int32_t now = ability::MenuKeySelect([&c](int32_t k) { return c.h.Call(kKeyRepeat, {k}); }, was, 1, I32(m, 0xbe8), 0);
            SetI32(m, 0x2c, now);
            if (I32(m, 0xba8) >= 0x4e20) {
                now = Sub(I32(m, 0xba8), 0x4e20);
                SetI32(m, 0x2c, now);
            }
            if (was == now) return tail();
            SE(c, 1);
            const int32_t row = I32(m, 0x2c), h = I32(m, 0xbf4), top = I32(m, 0xbe4);
            int32_t to = Mul(h, row);
            if (top <= to) {
                to = Sub(Add(Mul(h, row), h), I32(m, 0xbf8));
                if (top >= to) return tail();
            }
            SetI32(m, 0xbe4, to);
            return tail();
        }
        default: return false;
    }
    // 0x3fd648: the set slots (sub 0).
    if (Key(c, 0x200000) || I32(m, 0xba8) == 0x18a) return sort(0x14);
    bool w22;
    if (c.menu.g4deb0 & 3) {  // 0x3fd80c: no member change
        c.h.Call(kReserveSoft, {0x12, 0xe});
        if (Key(c, 0x100020) || I32(m, 0xba8) == Add(I32(m, 0x28), 0x2710)) {
            w22 = true;
        } else if (Key(c, 0x400000) || I32(m, 0xba8) == 0x186) {  // 0x3fdc00: back (the bag takes the equipment)
            if (EquipTakeOffAll(c, I32(m, 0x38))) {
                SE(c, 3);
                Dialog(c, 0x32, 2);
            } else {
                SE(c, 1);
                SetI32(m, 0x14, 5);
                SetI32(m, 0x44, 3);
                c.menu.g4deb0 |= 2;
            }
            w22 = false;
        } else {
            w22 = false;
        }
    } else {
        c.h.Call(kReserveSoft, {0x12, 1});
        if (GetMemberNum(g) >= 2) c.h.Call(kMoveSlide, {});
        if (Key(c, 0x100020) || I32(m, 0xba8) == Add(I32(m, 0x28), 0x2710)) {
            w22 = true;
        } else {
            w22 = false;
            if (Key(c, 0x400000) || I32(m, 0xba8) == 0x186) {  // 0x3fdd34: back
                SE(c, 1);
                if (I32(m, 0x3d0) != (R32(p, 0x12c) & 7)) {
                    AbilityStrong(c, d);
                } else {
                    c.h.Call(kSetJobStatus, {d, 0});
                    SetI32(m, 0x14, 0);
                }
            } else if (Rep(c, 0x82)) {
                w21 = c.h.Call(kGetNextMemberPos, {Sub(I32(m, 0x38), 1), -1});
            } else if (Rep(c, 0x208)) {
                w21 = c.h.Call(kGetNextMemberPos, {Add(I32(m, 0x38), 1), 1});
            } else if (I32(m, 0xbd0) == 4) {
                const int32_t step = I32(m, 0xbd8);
                w21 = c.h.Call(kGetNextMemberPos, {Sub(I32(m, 0x38), step), Sub(0, step)});
            } else {
                const int32_t r = c.h.Call(kCalcPlayerIconTapIndex, {});
                if (r >= 0) {
                    w21 = r;
                } else {
                    const int32_t step = c.h.Call(kChangeCurrentMember, {0x86});
                    if (step != 0) w21 = c.h.Call(kGetNextMemberPos, {Add(I32(m, 0x38), step), step});
                }
            }
        }
        // 0x3fd968: the member change.
        if (w21 != I32(m, 0x38)) {
            SE(c, 1);
            SetI32(m, 0x3c, w21);
            if (I32(m, 0x3d0) != (R32(p, 0x12c) & 7)) {
                AbilityStrong(c, d);
            } else {
                AbilityEnter(c, w21);
                d = MemberData(g, w21);
                p = Mem(g, d);
            }
            Reset(c);
        }
    }
    // 0x3fdd8c.
    if (I32(m, 0x40) == 0x14 && I32(m, 0x14) == 2) {
        SetI32(m, 0x40, 0);
        Reset(c);
    }
    if (w22) {
        SE(c, 1);
        if (I32(m, 0x28) < RS16(p, 0x2f4)) {
            SE(c, 3);
            return false;
        }
        SetI32(m, 0x40, 1);
        Reset(c);
        return false;
    }
    // 0x3fddfc: the slot cursor (skipping the slots a wider ability covers).
    const int32_t cur = I32(m, 0x28);
    int32_t step;
    if (Rep(c, 0x20004)) {
        step = -1;
    } else if (Rep(c, 0x80100)) {
        step = 1;
    } else {
        const int32_t t = Sub(I32(m, 0xba8), 0x2710);
        if (static_cast<uint32_t>(t) >> 4 > 0x270u) return false;
        step = Sub(t, I32(m, 0x28));
        if (step == 0) return false;
    }
    if (cur < 0) return false;
    const int64_t jc = RS16(p, 0x2f4), total = static_cast<int64_t>(RS16(p, 0x302)) + jc;
    const int64_t st = step, c0 = cur;
    int64_t off = 0, to;
    for (;;) {
        to = c0 + off;
        if (to >= total) break;
        const int64_t x13 = off;
        const int64_t t = c0 + st + off;
        if (t < 0 || t >= total || t < jc) {
            to = t;
            break;
        }
        const int16_t v = RS16(p, 0x304 + 2 * (c0 + st - jc) + 2 * x13);
        off = x13 + st;
        if (v >= 0) {
            to = t;
            break;
        }
    }
    const int32_t w22i = static_cast<int32_t>(to);
    if (w22i < 0 || static_cast<int32_t>(total) <= w22i || I32(m, 0x28) == w22i) return false;
    const int32_t rel = Sub(w22i, static_cast<int32_t>(jc));
    if (rel >= 0 && RS16(p, 0x304 + 2 * static_cast<int64_t>(rel)) < 0) return false;
    SE(c, 1);
    SetI32(m, 0x28, w22i);
    return false;
}

}  // namespace ffd::game::menucls
