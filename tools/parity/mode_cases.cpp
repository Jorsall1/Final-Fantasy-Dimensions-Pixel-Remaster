// mode_cases.cpp -- the C++ side of tools/parity/emu_mode.py: runs the port's field mode machine (game/field_mode.cpp,
// Milestone 81) on the operation sequences the emulator also runs.
//
//   mode_cases [--canary] <cases.bin> <out.bin>
//   The case layout is emu_mode.py write_cases(); the output is one snapshot per operation (emu_mode.py read_snap):
//   the scalar fields (s32 x NSCALAR), the arrays (s32 x NARRAY), the s32 return value, then the call log (s32 n; per
//   call s32 kind, s32 nargs, args, s32 nstrings, strings as s32 length + bytes).
//   --canary: ModeMenuPause's fades end at 6 ticks (the harness must report mismatches).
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

constexpr int kNScalar = 38, kNRv = 16, kNPoke = 8;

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
    std::array<int32_t, 2> a{};
    std::array<std::array<int32_t, 2>, kNPoke> pokes{};
    std::array<int32_t, kNRv> rv{};
};

struct World {
    fm::State m;
    std::unique_ptr<fc::State> s = std::make_unique<fc::State>();
    ft::State trig;
    fe::State ev;
    uint32_t menu = 0;
    std::array<uint8_t, 256> fconst{};
    fm::Field F() { return fm::Field{m, *s, trig, ev, menu}; }
    fc::Chara &P() { return s->c[static_cast<size_t>(s->player)]; }

    // The scalar fields (emu_mode.py SCALARS).
    int32_t Get(int i) {
        fc::State::Ctl &t = s->ctl;
        switch (i) {
            case 0: return t.c18;
            case 1: return m.c1c;
            case 2: return t.c20;
            case 3: return m.c24;
            case 4: return t.c28;
            case 5: return t.c2c;
            case 6: return m.c30;
            case 7: return m.c34;
            case 8: return m.c38;
            case 9: return m.c3c;
            case 10: return m.c40;
            case 11: return m.c44;
            case 12: return m.c48;
            case 13: return m.c4c;
            case 14: case 15: case 16: case 17: case 18: return m.c50[static_cast<size_t>(i - 14)];
            case 19: return m.c64;
            case 20: return m.af0;
            case 21: return m.af4;
            case 22: return m.b5b0;
            case 23: return m.fba8;
            case 24: return m.fbac;
            case 25: return m.fc22;
            case 26: return m.dc14;
            case 27: return s->dc31;
            case 28: return s->dc36;
            case 29: return t.touch6;
            case 30: return m.touch14;
            case 31: return t.pad_a2;
            case 32: return t.pad_a4;
            case 33: return static_cast<int32_t>(menu);
            case 34: return m.menu_widget ? 1 : 0;
            case 35: return trig.count;
            case 36: return P().at(0x74);
            case 37: return P().at(0x78);
            default: return 0;
        }
    }
    void Set(int i, int32_t v) {
        fc::State::Ctl &t = s->ctl;
        const auto b = static_cast<uint8_t>(v);
        switch (i) {
            case 0: t.c18 = v; break;
            case 1: m.c1c = v; break;
            case 2: t.c20 = v; break;
            case 3: m.c24 = v; break;
            case 4: t.c28 = v; break;
            case 5: t.c2c = v; break;
            case 6: m.c30 = v; break;
            case 7: m.c34 = v; break;
            case 8: m.c38 = v; break;
            case 9: m.c3c = v; break;
            case 10: m.c40 = b; break;
            case 11: m.c44 = v; break;
            case 12: m.c48 = v; break;
            case 13: m.c4c = v; break;
            case 14: case 15: case 16: case 17: case 18: m.c50[static_cast<size_t>(i - 14)] = v; break;
            case 19: m.c64 = v; break;
            case 20: m.af0 = v; break;
            case 21: m.af4 = v; break;
            case 22: m.b5b0 = b; break;
            case 23: m.fba8 = v; break;
            case 24: m.fbac = v; break;
            case 25: m.fc22 = b; break;
            case 26: m.dc14 = v; break;
            case 27: s->dc31 = b; break;
            case 28: s->dc36 = b; break;
            case 29: t.touch6 = b; break;
            case 30: m.touch14 = b; break;
            case 31: t.pad_a2 = b; break;
            case 32: t.pad_a4 = b; break;
            case 33: menu = static_cast<uint32_t>(v); break;
            case 34: m.menu_widget = v != 0; break;
            case 35: trig.count = v; break;
            case 36: P().at(0x74) = v; break;
            case 37: P().at(0x78) = v; break;
            default: {
                // 100 + 4 e + {0 count, 1 root state, 2 root active, 3 root parallel}
                const int e = (i - 100) / 4, j = (i - 100) % 4;
                if (e < 0 || static_cast<size_t>(e) >= ev.counts.size()) break;
                fe::Info &in = ev.stacks[static_cast<size_t>(e)][0];
                if (j == 0) ev.counts[static_cast<size_t>(e)] = v;
                else if (j == 1) in.state = v;
                else if (j == 2) in.active = v;
                else in.parallel = v;
                break;
            }
        }
    }
};

struct Host : fm::Host {
    World *w = nullptr;
    std::vector<Logged> calls;
    const Op *op = nullptr;
    int k = 0;

    int32_t Call(fm::Fn f, std::initializer_list<int32_t> args) override {
        if (f == fm::kInitInit) {
            fm::Field fd = w->F();
            fm::InitInit(*this, fd);
            return 0;
        }
        calls.push_back({static_cast<int32_t>(f), std::vector<int32_t>(args), {}});
        return op->rv[static_cast<size_t>(k++ % kNRv)];
    }
    void Sprintf(const char *fmt, std::initializer_list<int32_t> ints,
                 std::initializer_list<const char *> strs) override {
        Logged c{1, std::vector<int32_t>(ints), {fmt}};
        for (const char *s : strs) c.strs.emplace_back(s ? s : "");
        calls.push_back(std::move(c));
    }
};

}  // namespace

int main(int argc, char **argv) {
    int ai = 1;
    if (ai < argc && std::strcmp(argv[ai], "--canary") == 0) {
        fm::g_canary = true;
        ++ai;
    }
    if (argc - ai != 2) {
        std::fprintf(stderr, "usage: mode_cases [--canary] <cases.bin> <out.bin>\n");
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
        s.player = r.I32();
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
        for (auto &v : w.m.w340) v = r.I32();
        for (auto &v : w.m.wb24) v = r.I32();
        for (auto &v : w.m.f8ac) v = r.I32();
        for (auto &im : s.img) im.image = r.I32();
        for (auto &c : s.c) c.at(0x04) = r.I32();
        for (auto &c : s.c) c.at(0x48) = r.I32();
        for (auto &e : w.trig.e) {
            e.kind = r.I32();
            e.param = r.I32();
        }
        const int32_t mask = r.I32();
        for (size_t i = 0; i < 8; ++i) {
            w.m.btn_present[i] = (mask >> i) & 1;
            fm::Button &b = w.m.btn[i];
            b.c = static_cast<uint8_t>(r.I32());
            b.d = static_cast<uint8_t>(r.I32());
            b.w74 = r.I32();
            b.wb0 = r.I32();
        }
        for (auto &v : w.m.btn_id) v = r.I32();
        for (auto &v : w.m.btn_sync) v = static_cast<uint8_t>(r.I32());
        w.m.src.c = static_cast<uint8_t>(r.I32());
        w.m.src.d = static_cast<uint8_t>(r.I32());
        w.m.src.w74 = r.I32();
        w.m.src.wb0 = r.I32();
        Host h;
        h.w = &w;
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
                case 1: ret = fm::GetMode(f); break;
                case 2: ret = fm::GetPrevMode(f); break;
                case 3: ret = fm::GetMainMode(f); break;
                case 4: ret = fm::GetSubMode(f); break;
                case 5: ret = fm::GetSubMode(a[0]); break;
                case 6: ret = fm::IsUpdateNextMainMode(f); break;
                case 7: ret = fm::IsUpdateMainMode(a[0], a[1]); break;
                case 8: ret = fm::IsUpdateNextSceneChange(f); break;
                case 9: fm::UpdateMode(h, f); break;
                case 10: fm::InitInit(h, f); break;
                case 11: fm::InitMain(f); break;
                case 12: fm::InitMenuPause(h, f); break;
                case 13: fm::InitBattlePause(f); break;
                case 14: fm::InitConnectPause(f); break;
                case 15: fm::InitScenePause(f); break;
                case 16: fm::InitEnd(f); break;
                case 17: fm::UpdateSoftkey(h, f); break;
                case 18: ret = fm::IsUpdateSoftkeyOfModeMain(f); break;
                case 19: fm::ModeInit(h, f); break;
                case 20: fm::ModeMain(h, f); break;
                case 21: fm::ModeMenuPause(h, f); break;
                case 22: ret = fm::IsRootEventWait(f, a[0]); break;
                case 23: ret = fm::IsMenuChangeVisible(h, f); break;
                case 24: ret = fm::IsSaveMenuVisible(h, f); break;
                case 25: fm::SyncScriptButton(h, f); break;
                case 26: fm::FieldScene(h, f); break;
                default: break;
            }
            for (int i = 0; i < kNScalar; ++i) Put(out, w.Get(i));
            for (int32_t v : w.m.w340) Put(out, v);
            for (int32_t v : w.m.wb24) Put(out, v);
            for (int32_t v : w.m.f8ac) Put(out, v);
            for (const auto &im : s.img) Put(out, im.image);
            for (const auto &c : s.c) Put(out, c.at(0x04));
            for (const auto &c : s.c) Put(out, c.at(0x48));
            for (const auto &e : w.trig.e) {
                Put(out, e.kind);
                Put(out, e.param);
            }
            for (const fm::Button &b : w.m.btn) {
                Put(out, b.c);
                Put(out, b.d);
                Put(out, b.w74);
                Put(out, b.wb0);
            }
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
