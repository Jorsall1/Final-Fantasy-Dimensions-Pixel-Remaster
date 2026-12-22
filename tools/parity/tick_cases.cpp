// tick_cases.cpp -- the C++ side of tools/parity/emu_tick.py: runs the port's field tick body, system menu button
// resets, battle pause mode, SetMapChange, FieldSceneInit and LoadStoryGameData (game/field_tick.cpp, Milestone 82) on
// the operation sequences the emulator also runs.
//
//   tick_cases [--canary] <cases.bin> <out.bin>
//   The case layout is emu_tick.py write_cases(); the output is one snapshot per operation (emu_tick.py read_snap):
//   the scalar fields (s32 x NSCALAR), the arrays (s32 x NARRAY), the s32 return value, then the call log (s32 n; per
//   call s32 kind, s32 nargs, args, s32 nstrings, strings as s32 length + bytes).
//   --canary: MoveMainProcess's button fade step is 0x1f (the harness must report mismatches).
#include <array>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "game/field_mode.h"

namespace fm = ffd::game::fieldmode;
namespace fc = ffd::game::fieldchr;
namespace fe = ffd::game::fieldev;
namespace ft = ffd::game::fieldtrig;

namespace {

constexpr int kNScalar = 70, kNRv = 24, kNPoke = 8, kNArg = 8;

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
    void Bytes(uint8_t *out, size_t n) {
        if (p + n <= b.size()) std::memcpy(out, &b[p], n);
        p += n;
    }
};

void Put(std::vector<uint8_t> &o, int32_t v) {
    const auto *c = reinterpret_cast<const uint8_t *>(&v);
    o.insert(o.end(), c, c + 4);
}

struct Logged {
    int32_t kind;
    std::vector<int32_t> args;
    std::vector<std::string> strs;
};

struct Op {
    int32_t op = 0;
    std::array<int32_t, kNArg> a{};
    std::array<std::array<int32_t, 2>, kNPoke> pokes{};
    std::array<int32_t, kNRv> rv{};
};

int32_t S(uint32_t v) { return static_cast<int32_t>(v); }

struct World {
    fm::State m;
    std::unique_ptr<fc::State> s = std::make_unique<fc::State>();
    ft::State trig;
    fe::State ev;
    uint32_t menu = 0;
    int32_t g19fe8 = 0, e470 = 0, e474 = 0;
    std::array<int32_t, 16> groups{};
    std::array<uint8_t, 256> fconst{};
    fm::Field F() { return fm::Field{m, *s, trig, ev, menu}; }

    int32_t *Word(int i) {
        fc::State::Ctl &t = s->ctl;
        switch (i) {
            case 0: return &t.c18;
            case 1: return &t.c20;
            case 2: return &t.c28;
            case 3: return &t.c2c;
            case 4: case 5: case 6: case 7: case 8: return &m.c50[static_cast<size_t>(i - 4)];
            case 9: return &m.c64;
            case 10: return &m.af0;
            case 11: return &t.e468;
            case 12: return &t.e46c;
            case 13: return &t.fbd0;
            case 16: return &m.view_chara;
            case 21: return &m.fc10;
            case 23: return &m.widget_item;
            case 24: return &m.widget40;
            case 25: return &m.widget44;
            case 33: return &t.config;
            case 34: return &t.keys;
            case 35: return &t.trig;
            case 38: return &m.chapter;
            case 41: return &trig.count;
            case 42: return &s->dc10;
            case 43: return &m.dc14;
            case 44: return &m.fb8c;
            case 45: return &m.fb90;
            case 46: return &m.fb94;
            case 50: return &m.eff50;
            case 52: case 53: case 54: case 55: case 56: case 57:
                return &m.node[static_cast<size_t>(1 + (i - 52) / 2)][static_cast<size_t>((i - 52) % 2)];
            case 58: case 59: case 60: return &m.mgr[static_cast<size_t>(i - 58)];
            case 62: return &m.g17608;
            case 63: return &m.pad08;
            case 65: return &m.f8ac[6];
            case 67: return &g19fe8;
            case 68: return &e470;
            case 69: return &e474;
            default: return nullptr;
        }
    }
    uint8_t *Byte(int i) {
        fc::State::Ctl &t = s->ctl;
        switch (i) {
            case 14: return &t.fc21;
            case 15: return &m.b5b1;
            case 20: return &m.fbf8;
            case 22: return &m.fc23;
            case 26: return &t.touch6;
            case 27: return &m.touch10;
            case 28: return &m.touch14;
            case 29: return &t.pad_a2;
            case 30: return &t.pad_a4;
            case 39: return &m.no_suspend;
            case 48: return &m.eff18;
            case 49: return &m.eff19;
            case 61: return &m.g169c8;
            case 64: return &m.pad_a0;
            default: return nullptr;
        }
    }
    uint32_t *Bits(int i) {
        switch (i) {
            case 17: case 18: case 19: return &m.fdim[static_cast<size_t>(i - 17)];
            case 31: case 32: return &m.pad_ac[static_cast<size_t>(i - 31)];
            case 36: return &m.app2c;
            case 37: return &m.app30;
            case 66: return &menu;
            default: return nullptr;
        }
    }
    int32_t Get(int i) {
        if (int32_t *w = Word(i)) return *w;
        if (uint8_t *b = Byte(i)) return *b;
        if (uint32_t *u = Bits(i)) return S(*u);
        if (i == 40) return m.menu_widget ? 1 : 0;
        if (i == 51) return m.eff128 ? 1 : 0;
        if (i == 47) return (m.fba8 || m.fbac) ? 1 : 0;
        return 0;
    }
    void Set(int i, int32_t v) {
        if (i >= 100) {
            // 100 + 4 e + {0 count, 1 root state, 2 root active, 3 root parallel}
            const int e = (i - 100) / 4, j = (i - 100) % 4;
            if (e < 0 || static_cast<size_t>(e) >= ev.counts.size()) return;
            fe::Info &in = ev.stacks[static_cast<size_t>(e)][0];
            if (j == 0) ev.counts[static_cast<size_t>(e)] = v;
            else if (j == 1) in.state = v;
            else if (j == 2) in.active = v;
            else in.parallel = v;
            return;
        }
        if (int32_t *w = Word(i)) *w = v;
        else if (uint8_t *b = Byte(i)) *b = static_cast<uint8_t>(v);
        else if (uint32_t *u = Bits(i)) *u = static_cast<uint32_t>(v);
        else if (i == 40) m.menu_widget = v != 0;
        else if (i == 51) m.eff128 = v ? 1 : 0;
        else if (i == 47) {
            m.fba8 = v ? 1 : 0;
            m.fbac = 0;
        }
    }
};

struct Host : fm::Host {
    std::vector<Logged> calls;
    const Op *op = nullptr;
    int k = 0;

    int32_t Call(fm::Fn f, std::initializer_list<int32_t> args) override {
        calls.push_back({static_cast<int32_t>(f), std::vector<int32_t>(args), {}});
        return Next();
    }
    int32_t Next() override { return op->rv[static_cast<size_t>(k++ % kNRv)]; }
    void Sprintf(const char *fmt, std::initializer_list<int32_t> ints,
                 std::initializer_list<const char *> strs) override {
        Logged c{1, std::vector<int32_t>(ints), {fmt}};
        for (const char *x : strs) c.strs.emplace_back(x ? x : "");
        calls.push_back(std::move(c));
    }
};

void PutButton(std::vector<uint8_t> &out, const fm::Button &b) {
    Put(out, b.c);
    Put(out, b.d);
    Put(out, b.w74);
    Put(out, b.wb0);
}

void ReadButton(Reader &r, fm::Button &b) {
    b.c = static_cast<uint8_t>(r.I32());
    b.d = static_cast<uint8_t>(r.I32());
    b.w74 = r.I32();
    b.wb0 = r.I32();
}

}  // namespace

int main(int argc, char **argv) {
    int ai = 1;
    if (ai < argc && std::strcmp(argv[ai], "--canary") == 0) {
        fm::g_tick_canary = true;
        ++ai;
    }
    if (argc - ai != 2) {
        std::fprintf(stderr, "usage: tick_cases [--canary] <cases.bin> <out.bin>\n");
        return 2;
    }
    std::vector<uint8_t> in;
    if (!ReadFile(argv[ai], &in)) {
        std::fprintf(stderr, "cannot read %s\n", argv[ai]);
        return 1;
    }
    Reader r{in};
    std::vector<uint8_t> out;
    const int32_t n_cases = r.I32();
    for (int32_t ci = 0; ci < n_cases; ++ci) {
        World w;
        fc::State &s = *w.s;
        const int32_t nmap = r.I32(), ncommon = r.I32();
        w.ev.map_count = nmap;
        w.ev.common_count = ncommon;
        const auto n = static_cast<size_t>(nmap + ncommon);
        w.ev.stacks.resize(n);
        w.ev.counts.resize(n);
        for (size_t e = 0; e < n; ++e) {
            w.ev.counts[e] = r.I32();
            w.ev.stacks[e][0].state = r.I32();
            w.ev.stacks[e][0].active = r.I32();
            w.ev.stacks[e][0].parallel = r.I32();
        }
        r.Bytes(w.fconst.data(), w.fconst.size());
        s.fconst = w.fconst.data();
        for (int i = 0; i < kNScalar; ++i) w.Set(i, r.I32());
        for (auto &c : s.c) c.at(0x14) = r.I32();
        for (auto &e : w.trig.e) {
            e.kind = r.I32();
            e.param = r.I32();
        }
        const int32_t mask = r.I32();
        for (size_t i = 0; i < 8; ++i) {
            w.m.btn_present[i] = (mask >> i) & 1;
            ReadButton(r, w.m.btn[i]);
        }
        for (auto &v : w.m.btn_id) v = r.I32();
        for (auto &v : w.m.btn_sync) v = static_cast<uint8_t>(r.I32());
        for (auto &v : w.m.btn_push) v = static_cast<uint8_t>(r.I32());
        ReadButton(r, w.m.src);
        ReadButton(r, w.m.btn_f0);
        for (auto &v : w.groups) v = r.I32();
        for (auto &v : w.m.dbb8) v = static_cast<uint32_t>(r.I32());
        for (auto &v : w.m.fc14) v = static_cast<uint32_t>(r.I32());
        for (auto &v : w.m.dbd0) v = static_cast<uint32_t>(r.I32());
        for (auto &v : w.m.f40) v = r.I32();
        Host h;
        const int32_t n_ops = r.I32();
        for (int32_t oi = 0; oi < n_ops; ++oi) {
            Op o;
            o.op = r.I32();
            for (auto &v : o.a) v = r.I32();
            for (auto &p : o.pokes) {
                p[0] = r.I32();
                p[1] = r.I32();
            }
            for (auto &v : o.rv) v = r.I32();
            for (const auto &p : o.pokes)
                if (p[0] >= 0) w.Set(p[0], p[1]);
            h.op = &o;
            h.k = 0;
            h.calls.clear();
            fm::Field f = w.F();
            const auto &a = o.a;
            int32_t ret = 0;
            switch (o.op) {
                case 1: fm::MoveMainProcess(h, f); break;
                case 2: fm::ResetSystemMenuState(h, f); break;
                case 3: fm::ResetSystemMenuButtonState(h, f, a[0], a[1]); break;
                case 4: ret = fm::IsScriptButtonSelectPushEnable(f) ? 1 : 0; break;
                case 5: fm::ModeBattlePause(h, f); break;
                case 6: fm::SetMapChange(h, f, a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7]); break;
                case 7: fm::FieldSceneInit(h, f); break;
                case 8: {
                    fm::Story g{w.m.chapter, w.g19fe8, w.groups.data(), w.e470, w.e474};
                    ret = fm::LoadStoryGameData(h, g) ? 1 : 0;
                    w.g19fe8 = g.g19fe8;
                    w.e470 = g.e470;
                    w.e474 = g.e474;
                    break;
                }
                default: break;
            }
            for (int i = 0; i < kNScalar; ++i) Put(out, w.Get(i));
            for (uint32_t v : w.m.dbb8) Put(out, S(v));
            for (uint32_t v : w.m.fc14) Put(out, S(v));
            for (uint32_t v : w.m.dbd0) Put(out, S(v));
            for (int32_t v : w.m.f40) Put(out, v);
            for (const auto &e : w.trig.e) {
                Put(out, e.kind);
                Put(out, e.param);
            }
            PutButton(out, w.m.src);
            PutButton(out, w.m.btn_f0);
            for (const fm::Button &b : w.m.btn) PutButton(out, b);
            Put(out, ret);
            Put(out, static_cast<int32_t>(h.calls.size()));
            for (const Logged &c : h.calls) {
                Put(out, c.kind);
                Put(out, static_cast<int32_t>(c.args.size()));
                for (int32_t v : c.args) Put(out, v);
                Put(out, static_cast<int32_t>(c.strs.size()));
                for (const std::string &x : c.strs) {
                    Put(out, static_cast<int32_t>(x.size()));
                    out.insert(out.end(), x.begin(), x.end());
                }
            }
        }
    }
    std::FILE *f = std::fopen(argv[ai + 1], "wb");
    if (!f) return 1;
    std::fwrite(out.data(), 1, out.size(), f);
    std::fclose(f);
    return 0;
}
