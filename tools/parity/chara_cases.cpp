// chara_cases.cpp -- the C++ side of tools/parity/emu_chara.py: runs the port's field chara lookups, CheckMovePass
// and chara event producers (game/field_chara.cpp, Milestone 72) on the operation sequences the emulator also runs.
//
//   chara_cases [--canary] <cases.bin> <out.bin>
//   The case layout is emu_chara.py write_cases(); the output is one snapshot per operation: s32 n, n state ints
//   (emu_chara.py snap()), s32 return value, then the call log (s32 n; per call s32 kind, s32 nargs, args,
//   s32 nstrings, strings).
//   --canary: CheckMovePass's chara scan skips the GetAfterPosition check (the harness must report mismatches).
#include <array>
#include <cstdio>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

#include "game/field_chara.h"

namespace fc = ffd::game::fieldchr;
namespace ft = ffd::game::fieldtrig;

namespace {

constexpr int kDataSz = 0x30, kWords = 0xc8 / 4;
constexpr int32_t kNoChange = 0x7fffffff;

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
    int32_t I32() {
        int32_t v = 0;
        if (p + 4 <= b.size()) std::memcpy(&v, &b[p], 4);
        p += 4;
        return v;
    }
    void Bytes(void *out, size_t n) {
        auto *o = static_cast<uint8_t *>(out);
        for (size_t i = 0; i < n; ++i) o[i] = p + i < b.size() ? b[p + i] : 0;
        p += n;
    }
};

using Str = std::optional<std::string>;

void Put(std::vector<uint8_t> &o, int32_t v) {
    const auto *c = reinterpret_cast<const uint8_t *>(&v);
    o.insert(o.end(), c, c + 4);
}
void PutStr(std::vector<uint8_t> &o, const Str &s) {
    if (!s) {
        Put(o, -1);
        return;
    }
    Put(o, static_cast<int32_t>(s->size()));
    o.insert(o.end(), s->begin(), s->end());
}

struct Call {
    int32_t kind;
    std::vector<int32_t> args;
    std::vector<Str> strs;
};

struct Op {
    int32_t op = 0;
    int32_t a[6] = {};
    int32_t mca = kNoChange;
};

struct Case {
    std::vector<std::vector<uint16_t>> chips;
    std::vector<std::vector<uint8_t>> attr;
    std::vector<fc::Layer> layers;
    std::array<fc::Attr, 32> recs{};
    std::vector<std::array<uint8_t, kDataSz>> data;
    fc::State s;
    std::array<int32_t, 64> after{};
    int32_t after_null = 0;
    ft::State trig;
    std::vector<Op> ops;
};

struct H : fc::Host {
    Case &c;
    const Op *op = nullptr;
    int32_t oi = 0;
    std::vector<Call> calls;
    explicit H(Case &cs) : c(cs) {}
    void Log(int32_t kind, std::vector<int32_t> args, std::vector<Str> strs = {}) {
        calls.push_back({kind, std::move(args), std::move(strs)});
    }
    int32_t DataIndex(const uint8_t *d) const {
        for (size_t i = 0; i < c.data.size(); ++i)
            if (d == c.data[i].data()) return static_cast<int32_t>(i);
        return -1;
    }
    fc::Attr ChipAttr(uint16_t chip) override { return c.recs[static_cast<size_t>(16 * (chip >> 8) + (chip & 15))]; }
    int32_t GetAfterPosition(int32_t k) override {
        Log(2, {k});
        return k < 0 ? c.after_null : c.after[static_cast<size_t>(k)];
    }
    int32_t MapEventCount() override { return static_cast<int32_t>(c.data.size()); }
    const uint8_t *MapEventData(int32_t i) override { return c.data[static_cast<size_t>(i)].data(); }
    bool CheckEventAppear(const uint8_t *d) override {
        const int32_t v = (d[0x10] >> (oi & 7)) & 1;
        Log(3, {DataIndex(d), v});
        return v != 0;
    }
    ft::State &Triggers() override { return c.trig; }
    void Sprintf(const char *fmt, int32_t param, const char *name) override {
        Log(1, {param}, {Str(fmt), name ? Str(name) : Str()});
    }
    void SetNextCharaCommand(int32_t k) override {
        Log(4, {k});
        int32_t &w = c.s.c[static_cast<size_t>(k)].at(fc::kCmdI);
        w = static_cast<int32_t>(static_cast<uint32_t>(w) + 1u);
    }
    void SetCharaState(int32_t k, int32_t state) override {
        Log(5, {k, state});
        c.s.c[static_cast<size_t>(k)].at(fc::kState) = state;
    }
    void MoveCharaAction(int32_t k) override {
        Log(6, {k});
        if (op->mca != kNoChange) c.s.c[static_cast<size_t>(k)].at(fc::kW44) = op->mca;
    }
};

void Snap(std::vector<uint8_t> &o, const Case &c, int32_t ret, const std::vector<Call> &calls) {
    Put(o, 64 * kWords + 1 + 64);
    for (const fc::Chara &ch : c.s.c)
        for (int32_t v : ch.w) Put(o, v);
    Put(o, c.trig.count);
    for (const ft::Entry &e : c.trig.e) {
        Put(o, e.kind);
        Put(o, e.param);
    }
    Put(o, ret);
    Put(o, static_cast<int32_t>(calls.size()));
    for (const Call &cl : calls) {
        Put(o, cl.kind);
        Put(o, static_cast<int32_t>(cl.args.size()));
        for (int32_t a : cl.args) Put(o, a);
        Put(o, static_cast<int32_t>(cl.strs.size()));
        for (const Str &s : cl.strs) PutStr(o, s);
    }
}

int32_t RunOp(H &h, Case &c, const Op &o) {
    fc::State &s = c.s;
    const int32_t *a = o.a;
    auto ch = [&](int32_t k) -> fc::Chara & { return s.c[static_cast<size_t>(k)]; };
    switch (o.op) {
        case 1: return fc::GetCharaOfLook(s);
        case 2: return fc::GetCharaOfEmpty(s);
        case 3: return fc::GetCharaOfPosition(s, a[0], a[1], a[2]);
        case 4: return fc::IsCharaFlags(ch(a[0]), a[1]);
        case 5: return fc::GetCharaOfEventID(s, a[0]);
        case 6: return fc::GetCharaOfLookAt(h, s, a[0]);
        case 7: return fc::GetCharaOfMoveDirAt(h, s, a[0], a[1]);
        case 8: return fc::CheckMovePass(h, s, a[0], a[1], a[2], a[3], a[4], a[5]);
        case 9: fc::SetCharaFlags(ch(a[0]), a[1], (a[2] & 1) != 0); return 0;
        case 10: fc::SetCharaFlagsDisabled(ch(a[0]), a[1]); return 0;
        case 11: fc::SetCharaFlagsEnabled(ch(a[0]), a[1]); return 0;
        case 12: return fc::GetOwnerCharaState(s, a[0]);
        case 13: fc::MoveCharaEvent(h, s, a[0]); return 0;
        case 14: fc::MoveCharaPassiveHit(h, s, a[0]); return 0;
        case 15: return fc::IsCharaActionMove(ch(a[0]));
        case 16: return fc::IsSelectedEvent(h, s, a[0], a[1]);
        case 17: fc::MoveCharaActiveHit(h, s, a[0]); return 0;
        case 18: return fc::IsCharaActionWalkEnd(ch(a[0]));
        case 19: return fc::HasNextCharaCommand(ch(a[0]));
        case 20: fc::MoveCharaPassiveHit(h, s, a[0], a[1]); return 0;
        case 21: return fc::IsCharaActionWait(ch(a[0]));
        case 22: fc::SelectedEvent(h, s, a[0]); return 0;
        case 23: return fc::DirToMoveFlag(a[0]);
        case 24: return fc::DirToHitFlag(a[0]);
        case 25: return fc::DirToPassFlag(a[0]);
        case 26: return fc::IsCharaActionSync(ch(a[0]));
        case 27: return fc::HasNextCharaCommand(a[0], a[1]);
        case 28: return fc::IsCharaActionSync(a[0]);
        case 29: return fc::IsCharaStateEvent(ch(a[0]));
        case 30: return fc::EventOptionToCharaFlags(a[0]);
        case 31: return fc::CompressToCellX(a[0]);
        case 32: return fc::CompressToCellY(a[0]);
        case 33: return fc::CompressToLayer(a[0]);
        case 34: return fc::CompressToTurnCount(a[0]);
        case 35: return fc::CompressToCellZ(a[0]);
        case 36: return h.DataIndex(fc::GetAppearEventDataOfPosition(h, s, a[0], a[1], a[2]));
        default: return 0;
    }
}

}  // namespace

int main(int argc, char **argv) {
    int ai = 1;
    if (ai < argc && !std::strcmp(argv[ai], "--canary")) {
        fc::g_canary = true;
        ++ai;
    }
    if (argc - ai != 2) {
        std::fprintf(stderr, "usage: chara_cases [--canary] <cases.bin> <out.bin>\n");
        return 2;
    }
    std::vector<uint8_t> in;
    if (!ReadFile(argv[ai], &in)) {
        std::fprintf(stderr, "chara_cases: cannot read %s\n", argv[ai]);
        return 1;
    }
    Reader r{in};
    std::vector<uint8_t> out;
    const int32_t n = r.I32();
    for (int32_t ci = 0; ci < n; ++ci) {
        Case c;
        fc::Map &m = c.s.map;
        m.width = r.I32();
        m.height = r.I32();
        m.layer_count = r.I32();
        const size_t cells = static_cast<size_t>(m.width) * static_cast<size_t>(m.height);
        c.chips.resize(static_cast<size_t>(m.layer_count));
        c.attr.resize(static_cast<size_t>(m.layer_count));
        c.layers.resize(static_cast<size_t>(m.layer_count));
        for (size_t l = 0; l < c.layers.size(); ++l) {
            fc::Layer &ly = c.layers[l];
            ly.has_chips = static_cast<uint8_t>(r.I32());
            ly.has_attr = static_cast<uint8_t>(r.I32());
            ly.loop_x = static_cast<uint8_t>(r.I32());
            ly.loop_y = static_cast<uint8_t>(r.I32());
            c.chips[l].resize(cells);
            r.Bytes(c.chips[l].data(), cells * 2);
            c.attr[l].resize(cells);
            r.Bytes(c.attr[l].data(), cells);
            ly.chips = c.chips[l].data();
            ly.attr = c.attr[l].data();
        }
        m.layers = c.layers.data();
        for (fc::Attr &rec : c.recs) {
            rec.pass = r.I32();
            rec.flags = r.I32();
        }
        c.data.resize(static_cast<size_t>(r.I32()));
        for (auto &d : c.data) r.Bytes(d.data(), kDataSz);
        for (fc::Chara &ch : c.s.c)
            for (int32_t &v : ch.w) v = r.I32();
        c.s.player = r.I32();
        c.s.look = r.I32();
        for (int32_t &v : c.after) v = r.I32();
        c.after_null = r.I32();
        c.trig.count = r.I32();
        for (int32_t k = 0; k < c.trig.count; ++k) {
            c.trig.e[static_cast<size_t>(k)].kind = r.I32();
            c.trig.e[static_cast<size_t>(k)].param = r.I32();
        }
        c.ops.resize(static_cast<size_t>(r.I32()));
        for (Op &o : c.ops) {
            o.op = r.I32();
            for (int32_t &v : o.a) v = r.I32();
            o.mca = r.I32();
        }
        H h(c);
        for (size_t oi = 0; oi < c.ops.size(); ++oi) {
            h.op = &c.ops[oi];
            h.oi = static_cast<int32_t>(oi);
            h.calls.clear();
            const int32_t ret = RunOp(h, c, c.ops[oi]);
            Snap(out, c, ret, h.calls);
        }
    }
    std::FILE *f = std::fopen(argv[ai + 1], "wb");
    if (!f) return 1;
    std::fwrite(out.data(), 1, out.size(), f);
    std::fclose(f);
    return 0;
}
