// ref_cases.cpp -- the port side of tools/parity/emu_ref.py (Milestone 102): the script reference kinds, the event
// info / map position readers and the event appear conditions (game/field_ref.cpp) on a generated world.
//
// usage: ref_cases [--canary] <cases.bin> <out.bin>
// Case (LE int32 unless noted): see emu_ref.py pack_case. Output per op: ret, oob, the call-log length, then per
// entry: id; id 0 (GameClass::_sprintf): the formatted text (length + bytes); else the argument count + arguments.
// The verified callees outside this module (GetPartyMemberID, GetPassFlags, GetVariable, ...) answer the same hash
// of their arguments as the emulator's hooks.
//
// This software may be modified and distributed under the terms of the MIT license.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "game/field_ref.h"

namespace fr = ffd::game::fieldref;
namespace fc = ffd::game::fieldchr;
namespace fv = ffd::game::fieldvar;
namespace fe = ffd::game::fieldev;

namespace {

constexpr int kChips = 0x300;
constexpr int kItems = 16;
constexpr int kBagBase = 0x100;
constexpr int kBag = 0x600;
constexpr int kEvBlob = 0x40;

// The callee ids (emu_ref.py CALLEES).
enum Callee {
    kSprintf = 0, kGetMemberNo, kIsAbilityLearn, kGetPartyMemberID, kGetControlMemberPos, kGetMemberNum, kGetMoney,
    kIsLearnJob, kIsLearnMagicGlobal, kKeyState, kKeyTrigger, kGetVariable, kGetEventActiveState, kGetPassFlags,
    kGetAppear, kGetSceneEffect, kGetItemData,
};

uint32_t Hash(uint32_t seed, int id, std::initializer_list<int32_t> args) {
    uint32_t h = seed ^ (static_cast<uint32_t>(id) * 0x9E3779B1u);
    for (int32_t a : args) h = (h * 1000003u) ^ static_cast<uint32_t>(a);
    h ^= h >> 13;
    h *= 0x5bd1e995u;
    h ^= h >> 15;
    return h;
}

struct Entry {
    int id;
    std::vector<int32_t> args;
    std::string text;
};

class Host : public fr::Host {
public:
    uint32_t seed = 0;
    std::vector<uint8_t> roster;
    fc::State chr;
    std::vector<fc::Layer> layers;
    std::vector<std::vector<uint16_t>> chips;
    std::vector<std::vector<uint8_t>> attr;
    std::vector<uint8_t> chip_rec;  // kChips x 0x28
    fv::State vars;
    fe::State ev;
    std::vector<std::vector<uint8_t>> evdata;  // [0] = index -1
    std::vector<uint8_t> fconst;
    std::vector<uint8_t> items;
    std::vector<int32_t> bag_slot, bag_count;
    int32_t dungeon[4] = {};
    int32_t memory[16] = {};
    int32_t battle = 0, repeat = 0, save = 0, timer = 0, b40 = 0, b44 = 0;
    int64_t play = 0;
    int32_t mapw[12] = {};
    int32_t dc58 = 0, dc5c = 0;
    std::vector<int32_t> enc;
    std::vector<Entry> log;

    void Sprintf(const char *fmt, const std::vector<int32_t> &ints, const char *str) override {
        std::string out;
        size_t k = 0;
        for (const char *p = fmt; *p; ++p) {
            if (p[0] == '%' && p[1] == 'd') {
                out += std::to_string(k < ints.size() ? ints[k] : 0);
                ++k;
                ++p;
            } else if (p[0] == '%' && p[1] == 's') {
                out += str ? str : "";
                ++p;
            } else {
                out += *p;
            }
        }
        log.push_back({kSprintf, {}, out});
    }
    int32_t Call(int id, std::initializer_list<int32_t> a) {
        log.push_back({id, std::vector<int32_t>(a), {}});
        return static_cast<int32_t>(Hash(seed, id, a));
    }
    const fv::State &Vars() override { return vars; }
    const fc::State &Charas() override { return chr; }
    const fe::State &Events() override { return ev; }
    const uint8_t *EventData(int32_t i) override {
        if (i < -1 || i + 1 >= static_cast<int32_t>(evdata.size())) {
            ++oob;
            return nullptr;
        }
        return evdata[static_cast<size_t>(i + 1)].data();
    }
    const uint8_t *FieldConstant() override { return fconst.data(); }
    const uint8_t *Roster() override { return roster.data(); }
    int32_t ChipWord(uint16_t chip, int32_t off) override {
        if (chip >= kChips) {
            ++oob;
            return 0;
        }
        int32_t v;
        std::memcpy(&v, &chip_rec[static_cast<size_t>(chip) * 0x28 + static_cast<size_t>(off)], 4);
        return v;
    }
    int32_t MapWord(int32_t off) override {
        if (off == 0xdc58) return dc58;
        if (off == 0xdc5c) return dc5c;
        return mapw[(off - 0xac0) / 4];
    }
    int32_t EncountWord(int32_t i) override {
        if (i < 0 || i >= static_cast<int32_t>(enc.size())) {
            ++oob;
            return 0;
        }
        return enc[static_cast<size_t>(i)];
    }
    int32_t TimerWord() override { return timer; }
    int32_t ScriptButton(int32_t off) override { return off == 0x40 ? b40 : b44; }
    int32_t DungeonWord(int32_t i) override { return dungeon[i]; }
    int32_t MemoryWord(int32_t i) override {
        if (i < 0 || i >= 16) {
            ++oob;
            return 0;
        }
        return memory[i];
    }
    int32_t BattleResultWord() override { return battle; }
    int64_t PlayTime() override { return play; }
    int32_t RepeatKeys() override { return repeat; }
    int32_t SaveResultWord() override { return save; }
    int32_t BagSlot(int32_t id) override { return BagAt(bag_slot, id); }
    int32_t BagCount(int32_t id) override { return BagAt(bag_count, id); }
    int32_t BagAt(const std::vector<int32_t> &v, int32_t id) {
        const int64_t i = static_cast<int64_t>(id) + kBagBase;
        if (i < 0 || i >= kBag) {
            ++oob;
            return 0;
        }
        return v[static_cast<size_t>(i)];
    }
    const uint8_t *GetItemData(int32_t id) override {
        log.push_back({kGetItemData, {id}, {}});
        return &items[static_cast<size_t>(((id % kItems) + kItems) % kItems) * 0x60];
    }
    int32_t GetMemberNo(int32_t m) override { return static_cast<int32_t>(static_cast<uint32_t>(Call(kGetMemberNo, {m})) % 10) - 1; }
    bool IsAbilityLearn(int32_t m, int32_t a) override { return Call(kIsAbilityLearn, {m, a}) & 1; }
    int32_t GetPartyMemberID(int32_t p) override {
        return static_cast<int32_t>(static_cast<uint32_t>(Call(kGetPartyMemberID, {p})) % 26) - 2;
    }
    int32_t GetControlMemberPos() override { return static_cast<int32_t>(static_cast<uint32_t>(Call(kGetControlMemberPos, {})) % 6); }
    int32_t GetMemberNum() override { return static_cast<int32_t>(static_cast<uint32_t>(Call(kGetMemberNum, {})) % 9); }
    int32_t GetMoney() override { return static_cast<int32_t>(static_cast<uint32_t>(Call(kGetMoney, {})) % 100000); }
    bool IsLearnJob(int32_t j) override { return Call(kIsLearnJob, {j}) & 1; }
    bool IsLearnMagicGlobal(int32_t m) override { return Call(kIsLearnMagicGlobal, {m}) & 1; }
    bool KeyState(int32_t m) override { return Call(kKeyState, {m}) & 1; }
    bool KeyTrigger(int32_t m) override { return Call(kKeyTrigger, {m}) & 1; }
    int32_t GetVariable(int32_t t, int32_t i) override {
        const uint32_t v = static_cast<uint32_t>(Call(kGetVariable, {t, i}));
        return (v & 0x100) ? static_cast<int32_t>(v) : static_cast<int32_t>(v % 21) - 10;
    }
    int32_t GetEventActiveState(int32_t id) override {
        return static_cast<int32_t>(static_cast<uint32_t>(Call(kGetEventActiveState, {id})) % 5);
    }
    int32_t GetPassFlags(int32_t k, int32_t l, int32_t x, int32_t y, int32_t m) override {
        return Call(kGetPassFlags, {k, l, x, y, m});
    }
    const uint8_t *GetAppearEventDataOfPosition(int32_t l, int32_t x, int32_t y) override {
        const uint32_t v = static_cast<uint32_t>(Call(kGetAppear, {l, x, y}));
        const uint32_t n = static_cast<uint32_t>(evdata.size() - 1);
        const uint32_t k = v % (n + 1);
        return k == 0 ? nullptr : evdata[k].data();
    }
    int32_t GetSceneEffectActive() override { return Call(kGetSceneEffect, {}) & 0x7f; }
};

struct Reader {
    std::vector<uint8_t> b;
    size_t p = 0;
    bool more() const { return p < b.size(); }
    int32_t I() {
        int32_t v = 0;
        std::memcpy(&v, &b[p], 4);
        p += 4;
        return v;
    }
    void Bytes(void *d, size_t n) {
        std::memcpy(d, &b[p], n);
        p += n;
    }
};

void Put(std::vector<uint8_t> &o, int32_t v) {
    const size_t at = o.size();
    o.resize(at + 4);
    std::memcpy(&o[at], &v, 4);
}

void ReadWorld(Reader &r, Host &h) {
    h.seed = static_cast<uint32_t>(r.I());
    h.roster.assign(fr::kRoster * fr::kMemberSize, 0);
    r.Bytes(h.roster.data(), h.roster.size());
    for (auto &c : h.chr.c) r.Bytes(c.w.data(), 0xc8);
    h.chr.player = r.I();
    for (auto &im : h.chr.img) {
        im.image = r.I();
        im.palette = r.I();
        im.refs = r.I();
    }
    h.chr.dc10 = r.I();
    h.chr.dc30 = static_cast<uint8_t>(r.I());
    h.chr.dc31 = static_cast<uint8_t>(r.I());
    const int32_t w = r.I(), hh = r.I(), nl = r.I();
    h.layers.assign(static_cast<size_t>(nl), fc::Layer{});
    h.chips.assign(static_cast<size_t>(nl), {});
    h.attr.assign(static_cast<size_t>(nl), {});
    for (int32_t i = 0; i < nl; ++i) {
        fc::Layer &l = h.layers[static_cast<size_t>(i)];
        l.has_chips = static_cast<uint8_t>(r.I());
        l.has_attr = static_cast<uint8_t>(r.I());
        l.loop_x = static_cast<uint8_t>(r.I());
        l.loop_y = static_cast<uint8_t>(r.I());
        h.chips[static_cast<size_t>(i)].assign(static_cast<size_t>(w * hh) + 1, 0);
        h.attr[static_cast<size_t>(i)].assign(static_cast<size_t>(w * hh) + 1, 0);
        r.Bytes(h.chips[static_cast<size_t>(i)].data(), static_cast<size_t>(w * hh) * 2);
        r.Bytes(h.attr[static_cast<size_t>(i)].data(), static_cast<size_t>(w * hh));
        l.chips = h.chips[static_cast<size_t>(i)].data();
        l.attr = h.attr[static_cast<size_t>(i)].data();
    }
    h.chr.map.width = w;
    h.chr.map.height = hh;
    h.chr.map.layer_count = nl;
    h.chr.map.layers = h.layers.data();
    h.chip_rec.assign(static_cast<size_t>(kChips) * 0x28, 0);
    r.Bytes(h.chip_rec.data(), h.chip_rec.size());
    r.Bytes(h.vars.m.data(), h.vars.m.size());
    h.vars.sys_flags = static_cast<uint32_t>(r.I());
    h.vars.chapter = r.I();
    h.ev = fe::State{};
    h.ev.map_count = r.I();
    h.ev.common_count = r.I();
    const int32_t n = h.ev.map_count + h.ev.common_count;
    h.evdata.assign(static_cast<size_t>(n + 1), std::vector<uint8_t>(kEvBlob));
    for (auto &d : h.evdata) r.Bytes(d.data(), kEvBlob);
    h.ev.counts.assign(static_cast<size_t>(n), 0);
    for (auto &c : h.ev.counts) c = r.I();
    h.ev.stacks.assign(static_cast<size_t>(n), {});
    for (auto &st : h.ev.stacks)
        for (fe::Info &in : st) {
            in.active = r.I();
            in.owner = r.I();
            in.common = r.I();
            in.state = r.I();
            in.parallel = r.I();
            in.script = r.I();
            in.line = r.I();
        }
    h.ev.r.script = r.I();
    h.ev.r.owner = r.I();
    h.fconst.assign(0x100, 0);
    r.Bytes(h.fconst.data(), 0x100);
    h.items.assign(kItems * 0x60, 0);
    r.Bytes(h.items.data(), h.items.size());
    h.bag_slot.assign(kBag, 0);
    h.bag_count.assign(kBag, 0);
    for (auto &v : h.bag_slot) v = r.I();
    for (auto &v : h.bag_count) v = r.I();
    for (auto &v : h.dungeon) v = r.I();
    for (auto &v : h.memory) v = r.I();
    h.battle = r.I();
    const uint32_t lo = static_cast<uint32_t>(r.I()), hi = static_cast<uint32_t>(r.I());
    h.play = static_cast<int64_t>(static_cast<uint64_t>(hi) << 32 | lo);
    h.repeat = r.I();
    h.save = r.I();
    for (auto &v : h.mapw) v = r.I();
    h.dc58 = r.I();
    h.dc5c = r.I();
    h.enc.assign(static_cast<size_t>(r.I()) * 6, 0);
    for (auto &v : h.enc) v = r.I();
    h.timer = r.I();
    h.b40 = r.I();
    h.b44 = r.I();
}

int32_t RunOp(Host &h, int op, const int32_t *a, const uint8_t *blob) {
    const fc::State &s = h.chr;
    switch (op) {
        case 0: return fr::MathMax(a[0], a[1]);
        case 1: return fr::GetMemory(h, a[0]);
        case 2: return fr::KeyRepeat(h, a[0]) ? 1 : 0;
        case 3: return fr::GetSaveSceneResultCode(h);
        case 4: return fr::ToMoveCellX(s, a[0], a[1], a[2]);
        case 5: return fr::ToMoveCellY(s, a[0], a[1], a[2]);
        case 6: return fr::GetChipIDOfPosition(s, a[0], a[1], a[2]);
        case 7: return fr::GetChipAttributeInfoOfPosition(s, a[0], a[1], a[2]);
        case 8: return fr::GetFloorAttributeOfPosition(h, s, a[0], a[1], a[2]);
        case 9: return fr::GetCurrentEventInfoLine(h, a[0]);
        case 10: return fr::GetPrevEventInfoID(h, a[0]);
        case 11: return fr::GetPrevEventInfoLine(h, a[0]);
        case 12: return fr::GetRootEventInfoID(h, a[0]);
        case 13: return fr::GetRootEventInfoLine(h, a[0]);
        case 14: return fr::GetReferenceChara(h, a[0], a[1], a[2]);
        case 15: return fr::GetReferenceParty(h, a[0], a[1], a[2]);
        case 16: return fr::GetReferenceEvent(h, a[0], a[1], a[2]);
        case 17: return fr::GetReferenceItem(h, a[0], a[1], a[2]);
        case 18: return fr::GetReferenceBattle(h, a[0], a[1], a[2]);
        case 19: return fr::GetReferenceEtc(h, a[0], a[1], a[2]);
        case 20: return fr::GetReferenceMapPosition(h, a[0], a[1], a[2]);
        case 21: return fr::GetReferencePosition(a[0], a[1], a[2]);
        case 22: return fr::GetReferenceMap(h, a[0], a[1], a[2]);
        case 23: return fr::CheckEventAppear(h, blob) ? 1 : 0;
        case 24: return fr::CheckEventAppearFlag(h, a[0], a[1], a[2]) ? 1 : 0;
        case 25: return fr::CheckEventAppearVariable(h, a[0], a[1], a[2], a[3]) ? 1 : 0;
        case 26: return fr::CheckEventAppearItem(h, a[0]) ? 1 : 0;
        case 27: return fr::CheckEventAppearMember(h, a[0]) ? 1 : 0;
        case 28: return fr::CheckEventAppearTimer(h, a[0], a[1]) ? 1 : 0;
        default: std::fprintf(stderr, "ref_cases: bad op %d\n", op); std::exit(3);
    }
}

}  // namespace

int main(int argc, char **argv) {
    int ai = 1;
    if (argc > ai && !std::strcmp(argv[ai], "--canary")) {
        fr::g_canary = true;
        ++ai;
    }
    if (argc - ai != 2) {
        std::fprintf(stderr, "usage: ref_cases [--canary] <cases.bin> <out.bin>\n");
        return 2;
    }
    Reader r;
    {
        FILE *f = std::fopen(argv[ai], "rb");
        if (!f) return 2;
        std::fseek(f, 0, SEEK_END);
        r.b.resize(static_cast<size_t>(std::ftell(f)));
        std::fseek(f, 0, SEEK_SET);
        if (std::fread(r.b.data(), 1, r.b.size(), f) != r.b.size()) return 2;
        std::fclose(f);
    }
    std::vector<uint8_t> out;
    Host h;
    while (r.more()) {
        ReadWorld(r, h);
        const int32_t nops = r.I();
        for (int32_t k = 0; k < nops; ++k) {
            const int32_t op = r.I();
            int32_t a[6];
            for (int32_t &v : a) v = r.I();
            uint8_t blob[kEvBlob];
            r.Bytes(blob, kEvBlob);
            h.log.clear();
            h.oob = 0;
            h.vars.oob = 0;
            const int32_t ret = RunOp(h, op, a, blob);
            Put(out, ret);
            Put(out, (h.oob || h.vars.oob) ? 1 : 0);
            Put(out, static_cast<int32_t>(h.log.size()));
            for (const Entry &e : h.log) {
                Put(out, e.id);
                if (e.id == kSprintf) {
                    Put(out, static_cast<int32_t>(e.text.size()));
                    out.insert(out.end(), e.text.begin(), e.text.end());
                } else {
                    Put(out, static_cast<int32_t>(e.args.size()));
                    for (int32_t v : e.args) Put(out, v);
                }
            }
        }
    }
    FILE *f = std::fopen(argv[ai + 1], "wb");
    if (!f) return 2;
    std::fwrite(out.data(), 1, out.size(), f);
    std::fclose(f);
    return 0;
}
