// bscexec_cases.cpp -- the C++ side of tools/parity/emu_bscexec.py: runs the port's BSC_SetTarget,
// BSC_SetAction, BattleScriptExec (part 1) and GameClass::IsAbilityLearn / IsMagicLearn (int, int)
// (game/battle_script.cpp, Milestone 61) on cases the emulator also runs.
//
//   bscexec_cases [--canary] <boot_data.dat> <bsc.dat> <cases.bin> <out.bin>
//   cases.bin (little endian): header u64 battle_base, roster_base, code_addr, objs_addr, menu_addr,
//     list_addr, tbl_addr, efc_addr, bsc_addr, heap_addr; u8 roster[24][0x4c4]; then per case: s32 op, a1, a2, party_slots, bag,
//     money[3], flag_ret, rand_val, rand_raw, efc_ret, msg_salt, ex[6]; s32 counts[0x280], order[0x280];
//     u8 party_magic[3][0x20], party_ability[3][0x10]; u8 code[0x400], battle[0x8bd0], objs[13][0x200],
//     menu[0x100], list[0x80], tbl[0x80], efc[0x440], heap[0x400], roster[24][0x4c4]
//   Output per case: u64 ret, s32 n_calls, s32 calls[128], u8 battle[0x8bd0], objs, menu, list, tbl, efc, heap,
//     s32 counts[0x280], order[0x280], money[3], u8 roster[24][0x4c4].
//   Calls: 1 n Rand, 2 kind idx IsFlagEnabled, 3 kind idx v SetFlag, 4 / 5 actor SetChrWaitAnim /
//     SetPlayerBasePos, 10 + which actor a b target (Hooks::ExecCalleeOverride; 16 SetAtkTargetBuf
//     is act, kind, flags, target; which >= 10: 70 + which actor a b p), 20 p _FREE; Milestone 62:
//     50 len hash StartBottomMessage, 51 idx StrParseMessageOneLine, 52 / 53 id ReserveBGM / ReserveSE2,
//     54 actor SetStatusPal, 55 slot member FieldClass::SetPartyMember, 56 bg pal the btlbg palette,
//     60 + ScriptFxId actor p n v..., 99 an unexpected unmapped sprite-object hook; Milestone 64 (the
//     StartBottomMessage port replaces the 50 record): 57 len hash CalcStrLineCount, 58 n _MALLOC,
//     59 len hash list CreateStrParseMessage (list: 1 the heap region, 0 null, -2 other).
//   Ops 9 (StartBattleScript once / twice on the real bsc.dat, then BattleScriptExec for ex[2] frames while
//   the depth is >= 0; ret = the first start's result | the second's << 1 | frames run << 8) and 10
//   (StartBottomMessage on a generated line) are tools/parity/bscexec_m64.py's.
//   --canary: a deliberately broken port (SetAtkTargetBuf sees kind + 1; op 12's message line is the next
//   index's; the Rand answers are
//   shifted by one, which moves op 101 / BSC_GetValue 5 picks).
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "game/battle_core.h"
#include "game/battle_script.h"
#include "game/member_ability.h"

namespace ab = ffd::game::ability;
namespace btl = ffd::game::btl;

namespace {

constexpr int kCalls = 128;
constexpr size_t kCode = 0x400, kObj = 0x200, kMenu = 0x100, kList = 0x80, kTbl = 0x80, kEfc = 0x440, kHeap = 0x400;
constexpr int32_t kLinesRule = 7;

bool ReadFile(const char *path, std::vector<uint8_t> *out) {
    std::FILE *f = std::fopen(path, "rb");
    if (!f) return false;
    out->clear();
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

// The message text both sides serve for battle message idx (GameClass::StrParseMessageOneLine).
std::string MsgText(int32_t idx, int32_t salt) {
    const int32_t n = ((salt + idx * 7) % 200 + 200) % 200;
    if ((salt + idx) % 13 == 0) return std::string();
    return "Msg" + std::to_string(idx) + ":" + std::string(static_cast<size_t>(n), static_cast<char>('a' + (salt + idx) % 26));
}
int32_t Fnv(const std::string &s) {
    uint32_t h = 2166136261u;
    for (unsigned char c : s) h = (h ^ c) * 16777619u;
    return static_cast<int32_t>(h & 0x7fffffffu);
}
// CalcStrLineCount's answer (bscexec_m64.line_count).
int32_t LineCount(const std::string &t, int32_t salt) {
    if (t.empty()) return salt % 2;
    return 1 + static_cast<int32_t>((t.size() + static_cast<size_t>(salt)) % kLinesRule);
}

struct CaseHooks : btl::Hooks {
    uint64_t roster_base = 0, efc_addr = 0, efc_ret = 0, heap_addr = 0;
    uint8_t *heap = nullptr;
    int32_t msg_salt = 0;
    int32_t flag_ret = 0, rand_val = 0, rand_raw = 0;
    bool canary = false;
    ab::GameState *g = nullptr;
    btl::Battle *bt = nullptr;
    std::vector<int32_t> calls;
    struct Spin {};
    void Call(std::initializer_list<int32_t> v) {
        if (calls.size() > (1u << 20)) throw Spin{};  // a script that never yields (op 9 drops the case)
        calls.insert(calls.end(), v.begin(), v.end());
    }
    int32_t ActorOf(uint64_t p) const {
        if (p == 0) return -1;
        const uint64_t a0 = bt->base + btl::kActBase;
        if (p < a0 || (p - a0) % btl::kActSize || (p - a0) / btl::kActSize >= 13) return -2;
        return static_cast<int32_t>((p - a0) / btl::kActSize);
    }
    int32_t ActorOf(const uint8_t *act) const {
        return act ? static_cast<int32_t>((act - bt->Act(0)) / static_cast<ptrdiff_t>(btl::kActSize)) : -1;
    }
    int Rand(int n) override {
        Call({1, n});
        if (rand_raw) return rand_val;
        const int r = n > 0 ? rand_val % n : 0;
        return canary && n > 1 ? (r + 1) % n : r;
    }
    const ab::MemberImage *Member(uint64_t ptr) override {
        if (ptr < roster_base) return nullptr;
        const uint64_t d = ptr - roster_base;
        if (d % ab::kMemberSize || d / ab::kMemberSize >= static_cast<uint64_t>(ab::kRosterSize)) return nullptr;
        return &g->roster[static_cast<size_t>(d / ab::kMemberSize)];
    }
    std::string SystemMessage(int id) override { return "S" + std::to_string(id); }
    bool FieldFlag(int kind, int32_t idx) override {
        Call({2, kind, idx});
        return flag_ret != 0;
    }
    void SetFieldFlag(int kind, int32_t idx, bool v) override { Call({3, kind, idx, v ? 1 : 0}); }
    bool ScriptCalleeOverride(int which, uint8_t *act) override {
        Call({4 + which, ActorOf(act)});
        return true;
    }
    bool ExecCalleeOverride(int which, uint8_t *act, int32_t a, int32_t b, uint64_t p) override {
        if (which == 20) {  // Milestone 65: SetBtlEnemyModel (VERIFIED in emu_btlmodel), recorded as before
            Call({68, ActorOf(act), 0, 3, a, b, static_cast<int32_t>(p)});
        } else if (which == 21) {  // SetBtlPlayerModel (emu_btlmodel)
            Call({69, ActorOf(act), 0, 0});
        } else if (which == 6) {
            Call({16, ActorOf(act), canary ? a + 1 : a, b, ActorOf(p)});
        } else if (which >= 10) {
            Call({70 + which, ActorOf(act), a, b, static_cast<int32_t>(p)});
        } else {
            Call({10 + which, ActorOf(act), a, b, 0});
            if (which == 1) act[0x504] = 0;  // the harness's ResetAction stub (both sides)
        }
        return true;
    }
    void FreeMem(uint64_t p) override { Call({20, static_cast<int32_t>(p & 0x7fffffff)}); }
    // Milestone 62.
    int32_t PVal(uint64_t p) const {
        if (p == 0) return 0;
        const int32_t k = ActorOf(p);
        if (k >= 0) return 1000 + k;
        if (p >= efc_addr && p < efc_addr + kEfc) return 0x10000 + static_cast<int32_t>(p - efc_addr);
        return -2;
    }
    uint64_t ScriptFx(int which, uint8_t *act, uint64_t p, std::initializer_list<int32_t> v) override {
        Call({60 + which, ActorOf(act), PVal(p), static_cast<int32_t>(v.size())});
        calls.insert(calls.end(), v.begin(), v.end());
        return which == static_cast<int>(btl::ScriptFxId::kEffectPlay) ? efc_ret : 0;
    }
    std::string ScriptMessage(int32_t idx) override {
        Call({51, idx});
        return MsgText(canary ? idx + 1 : idx, msg_salt);
    }
    int32_t StrLineCount(const std::string &line) override {
        Call({57, static_cast<int32_t>(line.size()), Fnv(line)});
        return LineCount(line, msg_salt);
    }
    uint64_t Malloc(int32_t n) override {
        Call({58, n});
        return heap_addr;
    }
    void CreateStrParseMessage(const std::string &line, uint64_t list) override {
        Call({59, static_cast<int32_t>(line.size()), Fnv(line), list == heap_addr ? 1 : list == 0 ? 0 : -2});
        if (list != heap_addr) return;
        const int32_t k = LineCount(line, msg_salt);
        for (int32_t j = 0; j < k && j < static_cast<int32_t>(kHeap / 8) - 1; ++j) {
            const uint64_t v = 0x30000000u + 0x100u * static_cast<uint32_t>(j);
            std::memcpy(heap + 8 * j, &v, 8);
        }
    }
    uint64_t EfcManagerAddr() override { return efc_addr; }
    void ReserveBGM(int id) override { Call({52, id}); }
    void ReserveSE2(int id) override { Call({53, id}); }
    void SetStatusPal(uint8_t *act) override { Call({54, ActorOf(act)}); }
    void SetPartyMember(int32_t slot, int32_t member) override { Call({55, slot, member}); }
    void ReadBtlBgImage(int32_t bg, int32_t pal) override { Call({56, bg, pal}); }
    void SetObjectHome(uint8_t *, float, float) override { Call({99, 1}); }
    void SetObjectFlip(uint8_t *, bool) override { Call({99, 2}); }
    void SetAnimeID(uint8_t *, int) override { Call({99, 3}); }
};

}  // namespace

int main(int argc, char **argv) {
    int ai = 1;
    const bool canary = argc > 1 && std::strcmp(argv[1], "--canary") == 0;
    if (canary) ++ai;
    if (argc - ai < 4) {
        std::fprintf(stderr, "usage: bscexec_cases [--canary] boot_data.dat bsc.dat cases.bin out.bin\n");
        return 2;
    }
    std::vector<uint8_t> boot, bsc, in;
    if (!ReadFile(argv[ai], &boot) || !ReadFile(argv[ai + 1], &bsc) || !ReadFile(argv[ai + 2], &in)) return 2;
    auto t = std::make_unique<ab::Tables>();
    std::string err;
    if (!t->Parse(boot, &err)) {
        std::fprintf(stderr, "parse: %s\n", err.c_str());
        return 3;
    }
    std::FILE *out = std::fopen(argv[ai + 3], "wb");
    if (!out) return 2;
    Reader r{in};
    auto g = std::make_unique<ab::GameState>();
    g->t = t.get();
    auto bt = std::make_unique<btl::Battle>();
    bt->base = r.U64();
    const uint64_t roster_base = r.U64();
    const uint64_t code_addr = r.U64(), objs_addr = r.U64(), menu_addr = r.U64(), list_addr = r.U64();
    const uint64_t tbl_addr = r.U64(), efc_addr = r.U64(), bsc_addr = r.U64(), heap_addr = r.U64();
    for (auto &m : g->roster) r.Bytes(m.data(), m.size());
    std::vector<uint8_t> code(kCode), objs(13 * kObj), menu(kMenu), list(kList), tbl(kTbl), efc(kEfc), heap(kHeap);
    bt->mem = {{objs_addr, objs.data(), objs.size()}, {menu_addr, menu.data(), menu.size()},
               {list_addr, list.data(), list.size()}, {tbl_addr, tbl.data(), tbl.size()},
               {efc_addr, efc.data(), efc.size()}, {heap_addr, heap.data(), heap.size()}};
    int cases = 0;
    while (r.ok(4)) {
        CaseHooks h;
        h.roster_base = roster_base;
        h.canary = canary;
        h.heap_addr = heap_addr;
        h.heap = heap.data();
        const int op = r.I32();
        const int32_t a1 = r.I32(), a2 = r.I32();
        bt->party_slots = r.I32();
        g->bag = r.I32();
        for (auto &v : g->money) v = r.I32();
        h.flag_ret = r.I32();
        h.rand_val = r.I32();
        h.rand_raw = r.I32();
        h.efc_ret = static_cast<uint64_t>(static_cast<uint32_t>(r.I32()));
        if (h.efc_ret) h.efc_ret += efc_addr;
        h.msg_salt = r.I32();
        h.efc_addr = efc_addr;
        int32_t ex[6];
        for (auto &v : ex) v = r.I32();
        for (auto &v : g->item_count) v = r.I32();
        for (auto &v : g->item_order) v = r.I32();
        for (auto &bag : g->party_magic) r.Bytes(bag.data(), bag.size());
        for (auto &bag : g->party_ability) r.Bytes(bag.data(), bag.size());
        r.Bytes(code.data(), code.size());
        r.Bytes(bt->b.data(), bt->b.size());
        r.Bytes(objs.data(), objs.size());
        r.Bytes(menu.data(), menu.size());
        r.Bytes(list.data(), list.size());
        r.Bytes(tbl.data(), tbl.size());
        r.Bytes(efc.data(), efc.size());
        r.Bytes(heap.data(), heap.size());
        for (auto &m : g->roster) r.Bytes(m.data(), m.size());
        if (!r.ok(0)) break;
        // Op 9 runs on the real bsc.dat (StartBattleScript points +0x81b8 at it); the others on the case code.
        bt->bsc = op == 9 ? bsc.data() : code.data();
        bt->bsc_size = op == 9 ? bsc.size() : code.size();
        bt->bsc_addr = op == 9 ? bsc_addr : code_addr;
        h.g = g.get();
        h.bt = bt.get();
        bt->g = g.get();
        bt->h = &h;
        bt->roster_base = roster_base;
        uint64_t ret = 0;
        switch (op) {
            case 1: ret = btl::BscSetTarget(*bt, a1); break;
            case 2: ret = btl::BscSetAction(*bt, a1, a2); break;
            case 3: ret = btl::BattleScriptExec(*bt); break;
            case 4: ret = btl::IsAbilityLearnIdx(*g, a1, a2); break;
            case 5: ret = btl::IsMagicLearnIdx(*g, a1, a2); break;
            case 6: ret = btl::BattleScriptExec(*bt); break;
            case 7: btl::BscSetEventStartParam(*bt, a1, ex[0] != 0, ex[1] != 0); break;
            case 8:
                ret = btl::BscSetEffect(*bt, a1, a2, bt->Act(ex[0]), bt->base + btl::kActBase + static_cast<uint64_t>(ex[1]) * btl::kActSize,
                                        ex[2], ex[3]);
                break;
            case 9: try {
                const bool s1 = btl::StartBattleScript(*bt, a1, bt->Act(ex[1]), ex[0], a2);
                const bool s2 = ex[3] >= 0 && btl::StartBattleScript(*bt, ex[3], bt->Act(ex[1]), ex[5], ex[4]);
                int32_t f = 0;
                for (; f < ex[2]; ++f) {
                    int32_t d;
                    std::memcpy(&d, &bt->b[0x81c0], 4);
                    if (d < 0) break;
                    btl::BattleScriptExec(*bt);
                }
                ret = (s1 ? 1u : 0u) | (s2 ? 2u : 0u) | static_cast<uint64_t>(f) << 8;
                break;
            } catch (const CaseHooks::Spin &) {
                std::fprintf(stderr, "spin case %d\n", cases);
                h.calls.clear();
                ret = ~uint64_t{0};
                break;
            }
            case 10: {
                std::string t;
                for (int32_t j = 0; j < a2; ++j) t.push_back(static_cast<char>(0x41 + (a1 + 3 * j) % 26));
                btl::StartBottomMessage(*bt, t);
                break;
            }
            default: return 4;
        }
        const int32_t nc = static_cast<int32_t>(h.calls.size());
        std::fwrite(&ret, 8, 1, out);
        std::fwrite(&nc, 4, 1, out);
        for (int i = 0; i < kCalls; ++i) {
            const int32_t v = i < nc ? h.calls[static_cast<size_t>(i)] : 0;
            std::fwrite(&v, 4, 1, out);
        }
        std::fwrite(bt->b.data(), 1, bt->b.size(), out);
        std::fwrite(objs.data(), 1, objs.size(), out);
        std::fwrite(menu.data(), 1, menu.size(), out);
        std::fwrite(list.data(), 1, list.size(), out);
        std::fwrite(tbl.data(), 1, tbl.size(), out);
        std::fwrite(efc.data(), 1, efc.size(), out);
        std::fwrite(heap.data(), 1, heap.size(), out);
        std::fwrite(g->item_count.data(), 4, g->item_count.size(), out);
        std::fwrite(g->item_order.data(), 4, g->item_order.size(), out);
        std::fwrite(g->money.data(), 4, g->money.size(), out);
        for (auto &m : g->roster) std::fwrite(m.data(), 1, m.size(), out);
        ++cases;
    }
    std::fclose(out);
    std::printf("bscexec_cases: %d cases\n", cases);
    return r.p == in.size() ? 0 : 5;
}
