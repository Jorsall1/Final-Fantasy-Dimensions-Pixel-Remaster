// script_cases.cpp -- the port side of tools/parity/emu_script.py (Milestone 105): MoveScriptMain and its helpers
// (game/field_script.cpp) on a generated world.
//
// usage: script_cases [--canary] <cases.bin> <out.bin>
// File: the item table (0x280 * 0x60), the level table (s32 size + bytes), then the cases (see emu_script.py pack()).
// Output per case: s32 size, then the state, the members, the result block, the return value and the call log.
//
// This software may be modified and distributed under the terms of the MIT license.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "game/field_script.h"

namespace fs = ffd::game::fieldscript;

namespace {

constexpr int kMembers = 24, kRec = 0x4c4, kVars = 512;

struct Reader {
    std::vector<uint8_t> b;
    size_t p = 0;
    bool ok() const { return p < b.size(); }
    void Bytes(void *d, size_t n) {
        if (p + n > b.size()) std::exit(4);
        std::memcpy(d, &b[p], n);
        p += n;
    }
    int32_t I() {
        int32_t v = 0;
        Bytes(&v, 4);
        return v;
    }
};

// The scripted answers of the hooked functions (the same mix in emu_script.py answer()).
uint32_t Mix(uint32_t seed, int32_t fn, int32_t a0) {
    uint32_t x = seed ^ (static_cast<uint32_t>(fn) * 0x9E3779B1u);
    x ^= static_cast<uint32_t>(a0) * 0x85EBCA6Bu;
    x *= 0xC2B2AE35u;
    return x ^ (x >> 15);
}

class CaseHost : public fs::Host {
public:
    uint32_t seed = 0;
    std::vector<int32_t> log;
    std::vector<uint8_t> members = std::vector<uint8_t>(kMembers * kRec);
    std::vector<uint8_t> items, levels;
    int32_t vars[kVars];
    int32_t party_no = 0, slots[24], chara[64][3], chips[2], count = 0;
    uint8_t entry[3] = {};
    int32_t Call(fs::Fn f, std::initializer_list<int32_t> a) override {
        log.push_back(f);
        log.push_back(static_cast<int32_t>(a.size()));
        log.insert(log.end(), a.begin(), a.end());
        const uint32_t x = Mix(seed, f, a.size() ? *a.begin() : 0);
        switch (f) {
            case fs::kRand: return *a.begin() > 0 ? static_cast<int32_t>(x % static_cast<uint32_t>(*a.begin())) : 0;
            case fs::kScriptSentence: return static_cast<int32_t>(x % 4) - 1;
            case fs::kEventIDToIndex: return static_cast<int32_t>(x % 40) - 1;
            case fs::kIsMessageActive: case fs::kIsEventActorActionActive: case fs::kIsLearnJob: case fs::kEquip:
            case fs::kUnEquip: case fs::kPalIsChange: case fs::kIsImgWorkSet: return static_cast<int32_t>(x & 1);
            default: return 0;
        }
    }
    int32_t Var(int32_t i) override {
        if (i < 0 || i >= kVars) std::exit(5);
        return vars[i];
    }
    uint8_t *Member(int32_t m) override {
        if (m < 0 || m >= kMembers) std::exit(6);
        return &members[static_cast<size_t>(m) * kRec];
    }
    int32_t MemberCount() override { return count; }
    ffd::game::party::Table Party() override { return {&party_no, slots, entry}; }
    const uint8_t *Item(int32_t id) override {
        if (id < 0 || id >= fs::kItems) std::exit(7);
        return &items[static_cast<size_t>(id) * 0x60];
    }
    const uint8_t *Levels() override { return levels.data() + 9 * 128; }
    int32_t CharaWord(int32_t k, int32_t off) override { return chara[k][off == 0 ? 0 : off == 4 ? 1 : 2]; }
    int32_t ChipImage(int32_t k) override { return chips[k]; }
};

}  // namespace

int main(int argc, char **argv) {
    int a = 1;
    if (argc > a && !std::strcmp(argv[a], "--canary")) {
        fs::g_canary = true;
        ++a;
    }
    if (argc - a != 2) return 2;
    Reader r;
    FILE *f = std::fopen(argv[a], "rb");
    if (!f) return 2;
    std::fseek(f, 0, SEEK_END);
    r.b.resize(static_cast<size_t>(std::ftell(f)));
    std::fseek(f, 0, SEEK_SET);
    if (std::fread(r.b.data(), 1, r.b.size(), f) != r.b.size()) return 2;
    std::fclose(f);
    FILE *o = std::fopen(argv[a + 1], "wb");
    if (!o) return 2;
    static CaseHost h;
    h.items.resize(fs::kItems * 0x60);
    r.Bytes(h.items.data(), h.items.size());
    h.levels.resize(static_cast<size_t>(r.I()));
    r.Bytes(h.levels.data(), h.levels.size());
    while (r.ok()) {
        static fs::Words w;
        static fs::Inventory v;
        w = fs::Words{};
        v = fs::Inventory{};
        h.log.clear();
        const int32_t op = r.I();
        int32_t arg[6];
        r.Bytes(arg, sizeof arg);
        h.seed = static_cast<uint32_t>(r.I());
        h.count = r.I();
        v.sort_mode = r.I();
        h.party_no = r.I();
        r.Bytes(h.slots, sizeof h.slots);
        r.Bytes(v.money.data(), 12);
        for (auto &t : v.magic) r.Bytes(t.data(), t.size());
        for (auto &t : v.ability) r.Bytes(t.data(), t.size());
        v.bag = r.I();
        for (auto &t : v.count) r.Bytes(t.data(), sizeof t);
        for (auto &t : v.order) r.Bytes(t.data(), sizeof t);
        r.Bytes(v.memory.data(), 20);
        r.Bytes(v.degeon.data(), 16);
        r.Bytes(h.members.data(), h.members.size());
        r.Bytes(h.vars, sizeof h.vars);
        r.Bytes(h.chara, sizeof h.chara);
        r.Bytes(h.chips, sizeof h.chips);
        int32_t fw[3];  // F+0x00 / +0x04 / +0x08
        r.Bytes(fw, sizeof fw);
        w.timer = static_cast<uint8_t>(fw[0]);
        w.timer_len = fw[1];
        w.timer_count = fw[2];
        const int32_t fc = r.I();
        w.fc21 = static_cast<uint8_t>(fc);
        w.fc22 = static_cast<uint8_t>(fc >> 8);
        w.key_trigger = 0x55aa;
        w.param.fill(0x5a5a5a5a);
        w.shop.fill(0x11111111);
        w.palette.fill(static_cast<uint32_t>(r.I()));
        w.money_window = w.map_name = 3;
        int32_t res[17];
        r.Bytes(res, sizeof res);
        uint8_t line[0x200] = {};
        const int32_t ln = r.I();
        r.Bytes(line, static_cast<size_t>(ln));
        uint8_t item[0x60];
        r.Bytes(item, sizeof item);
        fs::Ctx c{h, w, v};
        int32_t ret = 0;
        const auto M = [&](int32_t m) { return m < 0 ? nullptr : h.Member(m); };
        switch (op) {
            case 0: ret = fs::MoveScriptMain(c, line, res) ? 1 : 0; break;
            case 1: fs::SetMemberHp(M(arg[0]), arg[1], arg[2] != 0); break;
            case 2: fs::SetMemberMp(M(arg[0]), arg[1], arg[2] != 0); break;
            case 3: fs::SetMemberCondition(M(arg[0]), arg[1], arg[2] != 0, arg[3] != 0); break;
            case 4: fs::SetLV(c, arg[0], arg[1]); break;
            case 5:
            case 6: fs::LearnAbility(c, arg[0], arg[1]); break;
            case 7: fs::ForgetAbility(c, arg[0], arg[1]); break;
            case 8: fs::ForgetMagic(c, arg[0], arg[1]); break;
            case 9: ret = fs::IsLearnAbilityGlobal(v, arg[0]) ? 1 : 0; break;
            case 10: fs::LearnAbilityGlobal(c, arg[0]); break;
            case 11: fs::ForgetAbilityGlobal(c, arg[0]); break;
            case 12: fs::SetMemory(v, arg[0], arg[1]); break;
            case 13: fs::SetPartyMemoryParam(c, arg[0], arg[1], arg[2] != 0); break;
            case 14: fs::AddMoney(v, arg[0]); break;
            case 15: ret = fs::AddItem(h, v, arg[0], arg[1]); break;
            case 16: ret = fs::CalcSortValue(item, arg[0], arg[1]); break;
            case 17: fs::SortItem(h, v, arg[0]); break;
            case 18: fs::SortItem(h, v, v.bag); break;
            case 19: fs::SortItemBagAll(h, v); break;
            case 20: fs::MargePartyData(h, v); break;
            case 21: fs::InitPaletteChange(c); break;
            case 22: fs::InitPaletteChangeTarget(w); break;
            case 23: ret = fs::IsPaletteChangeTargetEnabled(w, arg[0]) ? 1 : 0; break;
            case 24: ret = fs::GetPaletteChangeControlID(w); break;
            case 25: fs::UpdatePaletteChange(c, arg[0], arg[1], arg[2]); break;
            case 26: fs::SetMemberLevel(c, arg[0], arg[1], arg[2] != 0); break;
            case 27: ret = fs::SetPaletteChange(c, arg[0], arg[1], arg[2], arg[3], arg[4], arg[5]); break;
            default: return 3;
        }
        std::vector<uint8_t> out;
        const auto put = [&](const void *d, size_t n) {
            const uint8_t *q = static_cast<const uint8_t *>(d);
            out.insert(out.end(), q, q + n);
        };
        const auto I = [&](int32_t x) { put(&x, 4); };
        I(ret);
        put(res, sizeof res);
        put(v.money.data(), 12);
        for (auto &t : v.magic) put(t.data(), t.size());
        for (auto &t : v.ability) put(t.data(), t.size());
        I(v.bag);
        put(v.memory.data(), 20);
        put(v.degeon.data(), 16);
        I(w.timer), I(w.timer_len), I(w.timer_count);
        I(w.money_window), I(w.map_name), I(w.map_name_id), I(w.encount_ratio), I(w.encount_bgm), I(w.bgm);
        I(w.filter_mode), I(w.filter_color), I(w.filter_alpha), I(w.filter_f4), I(w.filter_f5), I(w.filter_f8);
        I(w.filter_color2), I(w.filter_alpha2), I(w.fog), I(w.fc21), I(w.fc22), I(w.fca0), I(w.fca4), I(w.fca8);
        I(w.battle_request), I(static_cast<int32_t>(w.key_trigger));
        put(w.shop.data(), sizeof w.shop);
        put(w.palette.data(), sizeof w.palette);
        put(w.param.data(), sizeof w.param);
        for (auto &t : v.count) put(t.data(), sizeof t);
        for (auto &t : v.order) put(t.data(), sizeof t);
        put(h.members.data(), h.members.size());
        I(static_cast<int32_t>(h.log.size()));
        put(h.log.data(), h.log.size() * 4);
        const int32_t n = static_cast<int32_t>(out.size());
        std::fwrite(&n, 4, 1, o);
        std::fwrite(out.data(), 1, out.size(), o);
    }
    std::fclose(o);
    return 0;
}
