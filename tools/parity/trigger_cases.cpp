// trigger_cases.cpp -- the C++ side of tools/parity/emu_trigger.py: runs the port's trigger queue and event
// waits (game/field_trigger.cpp, Milestone 70) on the operation sequences the emulator also runs.
//
//   trigger_cases [--canary] <cases.bin> <out.bin>
//   The case layout is emu_trigger.py write_cases(); the output is one snapshot per operation: s32 count,
//   32 x 2 s32 pairs, the wait block (3), the registry +0x10..+0x18 (3), the player chara (16 fields),
//   App+0x30, byte GameClass+0x169c8, s32 return value, a string (s32 length, -1 = none), then the call
//   log (s32 n; per call s32 kind, s32 nargs, args, s32 nstrings, strings).
//   --canary: CheckTrigger ignores the param (the harness must report mismatches).
#include <cstdio>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

#include "game/field_trigger.h"

namespace ft = ffd::game::fieldtrig;

namespace {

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
    float F32() {
        const int32_t v = I32();
        float f;
        std::memcpy(&f, &v, 4);
        return f;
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

constexpr int32_t kKeys[8] = {0x20004, 0x80100, 0x10010, 0x40040, 0x100020, 0, 0x200000, 0x400000};

// emu_trigger.py compress_hash().
int32_t CompressHash(const int32_t (&a)[5]) {
    uint32_t v = 0;
    for (int32_t x : a) v = v * 0x2fu + static_cast<uint32_t>(x);
    return static_cast<int32_t>(v ^ 0x5a5au);
}

struct Op {
    int32_t op = 0, a0 = 0, a1 = 0;
    int32_t kt = 0, ks = 0, press = 0;
    float tx = 0, ty = 0;
    int32_t pal = 0, bgm = 0, dmg = 0, active = 0, evid = 0;
    bool has_wait = false;
    int32_t wait[3] = {};
    bool has_seed = false;
    int32_t seed[2] = {};
};

struct Host : ft::Host {
    int32_t scen = 0;
    ft::MapView map;
    int32_t layers[8][4] = {};
    std::vector<ft::Chara> charas;
    std::vector<int32_t> owner, cstate;
    int32_t player = 0;
    std::vector<int32_t> shake;
    int32_t select[8] = {};
    int32_t keyflags = 0;
    uint8_t flash = 0;
    const Op *op = nullptr;
    std::vector<Call> calls;

    void Log(int32_t kind, std::vector<int32_t> a = {}, std::vector<Str> s = {}) {
        calls.push_back({kind, std::move(a), std::move(s)});
    }
    void Overflow(const char *name, int32_t param) override {
        Log(1, {param}, {std::string("AddTrigger() overflow type=%s param=%d"), std::string(name)});
    }
    static int32_t Bit(int32_t key, int32_t ans) {
        for (int k = 0; k < 8; ++k)
            if (kKeys[k] == key) return (ans >> k) & 1;
        return 0;
    }
    bool KeyTrigger(int32_t key) override {
        Log(2, {key});
        return Bit(key, op->kt) != 0;
    }
    bool KeyState(int32_t key) override {
        Log(3, {key});
        return Bit(key, op->ks) != 0;
    }
    void AddKeyState(int32_t mask) override { Log(4, {mask}); }
    bool TouchPress() override { return op->press != 0; }
    void OrKeyFlags(int32_t bits) override { keyflags |= bits; }
    void GameAddTrigger(int32_t bits) override { Log(8, {bits}); }
    int32_t Scenario() override { return scen; }
    void TouchPosition(float *x, float *y) override {
        Log(6, {0});
        *x = op->tx;
        *y = op->ty;
    }
    ft::MapView Map() override { return map; }
    ft::Chara *FindChara(int32_t id) override {
        for (auto &c : charas)
            if (c.id == id) return &c;
        return nullptr;
    }
    ft::Chara *PlayerChara() override { return &charas[static_cast<size_t>(player)]; }
    bool IsShakeTargetOfChara(const ft::Chara &c) override {
        const int32_t k = static_cast<int32_t>(&c - charas.data());
        Log(9, {k});
        return shake[static_cast<size_t>(k)] != 0;
    }
    int32_t LayerScrollX(int32_t l) override { return layers[l & 7][0]; }
    int32_t LayerScrollY(int32_t l) override { return layers[l & 7][1]; }
    bool LayerLoopX(int32_t l) override { return layers[l & 7][2] != 0; }
    bool LayerLoopY(int32_t l) override { return layers[l & 7][3] != 0; }
    int32_t CompressPosition(int32_t a, int32_t b, int32_t c, int32_t d, int32_t e) override {
        Log(10, {a, b, c, d, e});
        const int32_t v[5] = {a, b, c, d, e};
        return CompressHash(v);
    }
    bool IsPaletteChange(int32_t id) override {
        Log(11, {id});
        return op->pal != 0;
    }
    bool IsPlayBGM() override {
        Log(12);
        return op->bgm != 0;
    }
    bool CharaActionRunning(int32_t o) override {
        bool any = false;
        for (size_t k = 0; k < charas.size(); ++k)
            any = any || ((charas[k].flags49 & 8) && owner[k] == o && cstate[k] == 4);
        return any;
    }
    int32_t SelectValue(int32_t i) override { return select[i & 7]; }
    void SetVariable(int32_t t, int32_t i, int32_t v) override { Log(13, {t, i, v}); }
    bool IsDamagedFloor() override {
        Log(14);
        return op->dmg & 1;
    }
    void DamagedFloor() override { Log(15); }
    bool IsDiseaseDamageEnabled() override {
        Log(16);
        return (op->dmg >> 2) & 1;
    }
    bool IsDamagedPoison() override {
        Log(17);
        return (op->dmg >> 3) & 1;
    }
    void DamagedPoison() override { Log(18); }
    void SetDamageFlash() override { flash = 1; }
    bool IsMovePlayerActive() override {
        Log(19);
        return op->active != 0;
    }
    int32_t GetEventID(const char *ev) override {
        Log(20, {}, {std::string(ev)});
        return op->evid;
    }
};

}  // namespace

int main(int argc, char **argv) {
    int ai = 1;
    if (ai < argc && std::strcmp(argv[ai], "--canary") == 0) {
        ft::g_canary = true;
        ++ai;
    }
    if (argc - ai != 2) {
        std::fprintf(stderr, "usage: trigger_cases [--canary] <cases.bin> <out.bin>\n");
        return 2;
    }
    std::vector<uint8_t> in;
    if (!ReadFile(argv[ai], &in)) {
        std::fprintf(stderr, "cannot read %s\n", argv[ai]);
        return 2;
    }
    Reader r{in};
    std::vector<uint8_t> out;
    const int32_t n_cases = r.I32();
    for (int32_t ci = 0; ci < n_cases; ++ci) {
        Host h;
        h.scen = r.I32();
        h.map.map_no = r.I32();
        h.map.screen_w = r.F32();
        h.map.screen_h = r.F32();
        h.map.flags = static_cast<uint8_t>(r.I32());
        h.map.shake_x = r.I32();
        h.map.shake_y = r.I32();
        h.map.map_w = r.I32();
        h.map.map_h = r.I32();
        h.map.layer_count = r.I32();
        h.map.scroll_x = r.F32();
        h.map.scroll_y = r.F32();
        h.keyflags = r.I32();
        for (auto &l : h.layers)
            for (int32_t &v : l) v = r.I32();
        h.charas.resize(64);
        h.owner.resize(64);
        h.cstate.resize(64);
        for (size_t k = 0; k < 64; ++k) {
            ft::Chara &c = h.charas[k];
            c.id = r.I32();
            c.layer = r.I32();
            c.cx = r.I32();
            c.cy = r.I32();
            c.cz = r.I32();
            c.dir = r.I32();
            c.ox = r.I32();
            c.flags49 = static_cast<uint8_t>(r.I32());
            c.px = r.I32();
            c.py = r.I32();
            c.prev_dir = r.I32();
            c.dir60 = r.I32();
            c.dir64 = r.I32();
            c.pos98 = r.I32();
            h.owner[k] = r.I32();
            h.cstate[k] = r.I32();
        }
        h.player = r.I32();
        h.shake.resize(64);
        for (int32_t &v : h.shake) v = r.I32();
        for (int32_t &v : h.select) v = r.I32();
        ft::State s;
        s.count = r.I32();
        for (int32_t k = 0; k < s.count; ++k) {
            s.e[static_cast<size_t>(k)].kind = r.I32();
            s.e[static_cast<size_t>(k)].param = r.I32();
        }
        ft::Wait w;
        w.param = r.I32();
        w.kind = r.I32();
        w.counter = r.I32();
        ft::Registry reg;
        reg.positive = r.I32();
        reg.value = r.I32();
        reg.r18 = r.I32();
        const int32_t n_ops = r.I32();
        for (int32_t oi = 0; oi < n_ops; ++oi) {
            Op o;
            o.op = r.I32();
            o.a0 = r.I32();
            o.a1 = r.I32();
            o.kt = r.I32();
            o.ks = r.I32();
            o.press = r.I32();
            o.tx = r.F32();
            o.ty = r.F32();
            o.pal = r.I32();
            o.bgm = r.I32();
            o.dmg = r.I32();
            o.active = r.I32();
            o.evid = r.I32();
            o.has_wait = r.I32() != 0;
            for (int32_t &v : o.wait) v = r.I32();
            o.has_seed = r.I32() != 0;
            o.seed[0] = r.I32();
            o.seed[1] = r.I32();
            h.op = &o;
            h.calls.clear();
            if (o.has_wait) w = {o.wait[0], o.wait[1], o.wait[2]};
            if (o.has_seed && s.count < 32) {
                s.e[static_cast<size_t>(s.count)] = {o.seed[0], o.seed[1]};
                ++s.count;
            }
            int32_t ret = 0;
            Str rs;
            switch (o.op) {
                case 1: ft::InitTriggerInfo(s); break;
                case 2: ft::AddTrigger(h, s, o.a0, o.a1); break;
                case 3: {
                    const int32_t pair[2] = {o.a0, o.a1};
                    ft::AddTrigger(h, s, pair);
                    break;
                }
                case 4: ft::RemoveTrigger(s, o.a0); break;
                case 5: ret = static_cast<int32_t>(ft::GetTriggerInfo(s, o.a0) - s.e.data()); break;
                case 6: rs = std::string(ft::GetTriggerName(o.a0)); break;
                case 7: ret = ft::CheckTrigger(s, o.a0, o.a1); break;
                case 8: ft::MoveTrigger(s); break;
                case 9: ft::SetTriggerWaitEnd(h, s, o.a0); break;
                case 10: ft::SetTriggerSelectEnd(h, s, o.a0); break;
                case 11: ft::SetTriggerBattleEnd(h, s, o.a0); break;
                case 12: ft::SetTriggerPaletteEnd(h, s, o.a0); break;
                case 13: ft::SetTriggerEffectEnd(h, s, o.a0); break;
                case 14: ft::SetTriggerActorMoveEnd(h, s, o.a0); break;
                case 15: ft::SetTriggerActorActionAllEnd(h, s, o.a0); break;
                case 16: ft::SetTriggerActiveHit(h, s, o.a0); break;
                case 17: ft::SetTriggerPassiveHit(h, s, o.a0); break;
                case 18: ft::SetTriggerRangeInTrigger(h, s, o.a0); break;
                case 19: ft::SetTriggerRangeInAlways(h, s, o.a0); break;
                case 20: ft::SetTriggerRangeInSelect(h, s, o.a0); break;
                case 21: ft::SetTriggerEventSelect(h, s, o.a0); break;
                case 22: ft::SetTriggerSoundEnd(h, s); break;
                case 23: ft::SetTriggerKeyTrigger(h, s); break;
                case 24: ft::SetTriggerKeyPush(h, s); break;
                case 25: ft::MovePlayerOfTrigger(h); break;
                case 26: ret = ft::IsMovePlayerActiveOfTrigger(h, s); break;
                case 27: ret = ft::IsAppearEventRangeInTrigger(h, s, "EV"); break;
                case 28: ft::SetRegistryPositive(reg, o.a0); break;
                case 29: ft::UpdateWait(h, s, w); break;
                case 30: ret = ft::MoveWait(h, s, w, reg); break;
                default: break;
            }
            Put(out, s.count);
            for (const auto &e : s.e) {
                Put(out, e.kind);
                Put(out, e.param);
            }
            Put(out, w.param);
            Put(out, w.kind);
            Put(out, w.counter);
            Put(out, reg.positive);
            Put(out, reg.value);
            Put(out, reg.r18);
            const ft::Chara &p = h.charas[static_cast<size_t>(h.player)];
            const int32_t pf[16] = {p.id, p.layer, p.cx, p.cy, p.cz, p.dir, p.ox, p.flags49, p.px, p.py, p.prev_dir,
                                    p.dir60, p.dir64, p.pos98, h.owner[static_cast<size_t>(h.player)],
                                    h.cstate[static_cast<size_t>(h.player)]};
            for (int32_t v : pf) Put(out, v);
            Put(out, h.keyflags);
            Put(out, h.flash);
            Put(out, ret);
            PutStr(out, rs);
            Put(out, static_cast<int32_t>(h.calls.size()));
            for (const Call &c : h.calls) {
                Put(out, c.kind);
                Put(out, static_cast<int32_t>(c.args.size()));
                for (int32_t v : c.args) Put(out, v);
                Put(out, static_cast<int32_t>(c.strs.size()));
                for (const Str &x : c.strs) PutStr(out, x);
            }
        }
    }
    std::FILE *f = std::fopen(argv[ai + 1], "wb");
    if (!f) return 2;
    std::fwrite(out.data(), 1, out.size(), f);
    std::fclose(f);
    return 0;
}
