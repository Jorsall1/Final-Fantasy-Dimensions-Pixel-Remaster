// event_cases.cpp -- the C++ side of tools/parity/emu_event.py: runs the port's event VM tick and boot checks
// (game/field_eventvm.cpp, Milestone 71) on the operation sequences the emulator also runs.
//
//   event_cases [--canary] <cases.bin> <out.bin>
//   The case layout is emu_event.py write_cases(); the output is one snapshot per operation: s32 n, n state ints
//   (emu_event.py snap()), s32 return value, then the call log (s32 n; per call s32 kind, s32 nargs, args,
//   s32 nstrings, strings).
//   --canary: MoveEventScript's mode 3 advances two lines (the harness must report mismatches).
#include <cstdio>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

#include "game/field_eventvm.h"

namespace fe = ffd::game::fieldev;
namespace ft = ffd::game::fieldtrig;

namespace {

constexpr int kLineSz = 20, kDataSz = 0x30, kMw = 8, kSceneCap = 64;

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
        for (size_t i = 0; i < n; ++i) out[i] = p + i < b.size() ? b[p + i] : 0;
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
    int32_t key = 0, lock = 0, main = 0, scene = 0;
    int32_t mw[kMw][3] = {};
};

int32_t S16(const uint8_t *p) {
    int16_t v;
    std::memcpy(&v, p, 2);
    return v;
}

struct Case {
    int32_t m = 0, c = 0;
    std::vector<std::array<uint8_t, kDataSz>> data;
    std::vector<std::vector<std::array<uint8_t, kLineSz>>> lines;
    fe::State s;
    ft::State trig;
    std::array<fe::Chara, 64> charas{};
    std::array<int32_t, 64> cflags{};
    int32_t player = 0, pid = 0;
    int32_t e9ac = 0;  // FieldClass+0xe9ac (work variable 0)
    std::vector<Op> ops;
};

struct H : fe::Host {
    Case &c;
    const Op *op = nullptr;
    int32_t oi = 0, mw_i = 0, main_i = 0, scene_i = 0;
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
    const uint8_t *EventData(int32_t i) override { return c.data[static_cast<size_t>(i)].data(); }
    int32_t LineCount(int32_t i) override { return static_cast<int32_t>(c.lines[static_cast<size_t>(i)].size()); }
    const uint8_t *Line(int32_t i, int32_t line) override {
        return c.lines[static_cast<size_t>(i)][static_cast<size_t>(line)].data();
    }
    void MoveScript(const uint8_t *b, fe::Result &r) override {
        Log(2, {r.script, r.owner, r.event_id, r.line, r.mode, b[0]});
        Lines(b);
        if (b[1] == 0xee) return;
        r.mode = static_cast<int8_t>(b[1]);
        r.goto_line = S16(b + 2);
        r.if_line = S16(b + 4);
        r.call = b[6];
        r.call_script = b[7];
        r.call_line = S16(b + 8);
        r.r450 = b[18];
        r.wait = b[10];
        r.wait_kind = b[11];
        r.wait_counter = S16(b + 12);
        r.next = b[14];
        r.next_mode = S16(b + 15);
        r.next_force = b[17];
    }
    void Lines(const uint8_t *b) {  // emu_event.py's MoveScript hook: work variable 0 = it * 3 + op
        c.e9ac = static_cast<int32_t>(static_cast<uint32_t>(c.e9ac) * 3u + b[0]);
    }
    bool MoveWait(ft::Wait &w, fe::Result &r) override {
        Log(3, {w.param, w.kind, w.counter, r.mode});
        const int32_t k = mw_i++;
        const int32_t busy = k < kMw ? op->mw[k][0] : 0, setg = k < kMw ? op->mw[k][1] : 0,
                      val = k < kMw ? op->mw[k][2] : 0;
        if (!busy) {
            w.kind = 0;
            w.counter = 0;
            if (setg) {
                r.mode = 1;
                r.goto_line = val;
                r.if_line = 0;
            }
        }
        return busy != 0;
    }
    bool CheckEventAppear(const uint8_t *d) override {
        const int32_t v = (d[0x10] >> (oi & 7)) & 1;
        Log(4, {DataIndex(d), v});
        return v != 0;
    }
    ft::State &Triggers() override { return c.trig; }
    bool IsUpdateNextMainMode() override {
        const int32_t k = main_i++;
        const int32_t v = k < 31 ? (op->main >> k) & 1 : 0;
        Log(5, {v});
        return v != 0;
    }
    bool IsUpdateNextSceneChange() override {
        const int32_t k = scene_i++;
        const int32_t v = (k >= op->scene || k >= kSceneCap) ? 1 : 0;
        Log(6, {v});
        return v != 0;
    }
    void SetNextMode(int32_t mode, int32_t owner) override { Log(7, {mode, owner}); }
    void Sprintf(const char *fmt, const std::vector<int32_t> &ints, const char *str) override {
        std::vector<Str> strs{std::string(fmt)};
        if (str) strs.push_back(std::string(str));
        Log(1, ints, strs);
    }
    int32_t CharaOfEventID(int32_t id) override {
        const int32_t k = (id & 0xff) % 5 == 4 ? -1 : (id & 63);
        Log(8, {id, k});
        return k;
    }
    bool IsCharaFlags(int32_t k, int32_t mask) override {
        const int32_t v = k >= 0 && (c.cflags[static_cast<size_t>(k)] & mask) ? 1 : 0;
        Log(9, {k, mask, v});
        return v != 0;
    }
    void SetCharaAppear(int32_t k) override {
        Log(10, {k});
        if (k >= 0) c.cflags[static_cast<size_t>(k)] |= 0x4000;
    }
    void SetCharaHide(int32_t k) override {
        Log(11, {k});
        if (k >= 0) c.cflags[static_cast<size_t>(k)] &= ~0x4000;
    }
    bool KeyTrigger(int32_t mask) override {
        Log(12, {mask});
        return op->key != 0;
    }
    bool BootLocked() override { return op->lock != 0; }
    int32_t PlayerCharaID() override { return c.pid; }
    fe::Chara *PlayerChara() override { return &c.charas[static_cast<size_t>(c.player)]; }
    fe::Chara *CharaAt(int32_t k) override { return &c.charas[static_cast<size_t>(k)]; }
    int32_t ResultVariable() override { return c.e9ac; }
};

void Snapshot(std::vector<uint8_t> &out, const Case &c, int32_t ret, const std::vector<Call> &calls) {
    std::vector<int32_t> v;
    const fe::State &s = c.s;
    v.push_back(s.map_count);
    v.push_back(s.common_count);
    for (int k = 0; k < 6; ++k) v.push_back(s.ptrs ? 1 : 0);
    if (s.ptrs) {
        for (int32_t i = 0; i < s.map_count + s.common_count; ++i) {
            v.push_back(s.counts[static_cast<size_t>(i)]);
            for (const fe::Info &in : s.stacks[static_cast<size_t>(i)])
                for (int32_t x : {in.active, in.owner, in.common, in.state, in.parallel, in.script, in.line})
                    v.push_back(x);
            const ft::Wait &w = s.waits[static_cast<size_t>(i)];
            v.push_back(w.param);
            v.push_back(w.kind);
            v.push_back(w.counter);
        }
    }
    int32_t r[17];
    std::memcpy(r, &s.r, sizeof r);
    for (int32_t x : r) v.push_back(x);
    for (int32_t x : s.f400) v.push_back(x);
    for (int32_t x : s.f46c) v.push_back(x);
    v.push_back(c.trig.count);
    for (const ft::Entry &e : c.trig.e) {
        v.push_back(e.kind);
        v.push_back(e.param);
    }
    for (int32_t x : c.cflags) v.push_back(x);
    v.push_back(c.e9ac);
    Put(out, static_cast<int32_t>(v.size()));
    for (int32_t x : v) Put(out, x);
    Put(out, ret);
    Put(out, static_cast<int32_t>(calls.size()));
    for (const Call &cl : calls) {
        Put(out, cl.kind);
        Put(out, static_cast<int32_t>(cl.args.size()));
        for (int32_t a : cl.args) Put(out, a);
        Put(out, static_cast<int32_t>(cl.strs.size()));
        for (const Str &s2 : cl.strs) PutStr(out, s2);
    }
}

int32_t RunOp(H &h, Case &c, const Op &o) {
    fe::State &s = c.s;
    const int32_t *a = o.a;
    auto info = [&]() -> fe::Info & {
        const int32_t k = a[1] < 0 ? 0 : a[1] > 9 ? 9 : a[1];
        return s.stacks[static_cast<size_t>(a[0])][static_cast<size_t>(k)];
    };
    auto data = [&]() { return c.data[static_cast<size_t>(a[0])].data(); };
    switch (o.op) {
        case 1: fe::InitEvent(s); return 0;
        case 2: fe::InitEventInfo(s); return 0;
        case 3: fe::PushEventInfo(h, s, a[0], a[1], a[2], a[3], a[4]); return 0;
        case 4: fe::PushEventInfo(h, s, info()); return 0;
        case 5: fe::PushEventInfo(h, s, a[0], a[2], a[3]); return 0;
        case 6: fe::PushEventInfo(h, s, a[0], a[2], a[3], a[4]); return 0;
        case 7: {
            const fe::Info *p = fe::PopEventInfo(s, a[0]);
            if (!p) return -1;
            return a[0] * 10 + static_cast<int32_t>(p - s.stacks[static_cast<size_t>(a[0])].data());
        }
        case 8: return fe::IsRootEventActive(s, a[0]);
        case 9: return fe::CheckEventActive(h, s, a[0]);
        case 10: return fe::CheckSyncEventActive(s);
        case 11: fe::SetEventState(info(), a[2]); return 0;
        case 12: fe::InitWaitInfo(s); return 0;
        case 13: return static_cast<int32_t>(&fe::GetWaitInfo(s, a[0]) - s.waits.data());
        case 14: return fe::CheckEventWait(s);
        case 15: return fe::IsWaitActive(s.waits[static_cast<size_t>(a[0])]);
        case 16: fe::SetWait(s.waits[static_cast<size_t>(a[0])], a[2], a[3]); return 0;
        case 17: fe::EndWait(s.waits[static_cast<size_t>(a[0])]); return 0;
        case 18: fe::SetEventWait(s, info(), a[2], a[3]); return 0;
        case 19: return fe::CheckEventAppear(h, a[0]);
        case 20: return fe::IsUpdateEventAppear(s, a[0]);
        case 21: return fe::IsEventAppearObserved(s, a[0]);
        case 22: fe::UpdateEventAppear(h, s); return 0;
        case 23: fe::UpdateEventAppear(h, a[0], (a[1] & 1) != 0); return 0;
        case 24: return fe::IsAppearEvent(h, s, a[0]);
        case 25: return fe::IsAppearEventCallOnly(data());
        case 26: return fe::IsAppearEventSelect(h, data());
        case 27: return fe::IsAppearEventActiveHit(h, data());
        case 28: return fe::IsAppearEventPassiveHit(h, data());
        case 29: return fe::IsAppearEventAuto(h, s, data());
        case 30: return fe::IsAppearEventParallel(h, s, data());
        case 31: return fe::IsAppearEventRangeInAlways(h, data());
        case 32: return fe::IsAppearEventRangeInSelect(h, data());
        case 33: return fe::CheckStartEvent(h, s, a[0]);
        case 34: return fe::IsPlayerMoveEnd(h);
        case 35: return fe::GetEventActiveState(h, s, a[0]);
        case 36: fe::CheckRangeEvent(h, s); return 0;
        case 37: fe::StartEvent(h, s, a[0]); return 0;
        case 38: return fe::MoveEventScript(h, s, info());
        case 39: return fe::MoveEventWait(h, s, info());
        case 40: return fe::MoveEvent(h, s, a[0], (a[1] & 1) != 0);
        case 41: return fe::MoveEventSingle(h, s, a[0]);
        case 42: fe::MoveEvent(h, s); return 0;
        case 43: return fe::GetEventCount(s);
        case 44: return fe::GetCommonEventCount(s);
        case 45: return fe::GetTotalEventCount(s);
        case 46: return fe::GetEventInfoStackCount(s, a[0]);
        case 47: return h.DataIndex(fe::GetEventData(h, a[0]));
        case 48: return fe::GetEventID(h, a[0]);
        case 49: return fe::GetEventID(data());
        case 50: return fe::GetEventBootCondition(h, a[0]);
        case 51: return fe::EventIDToIndex(h, s, a[0]);
        case 52: fe::CallCommonEvent(h, s, a[0]); return 0;
        case 53: return fe::GetResultCommonEvent(h, s, a[0]);
        default: return 0;
    }
}

}  // namespace

int main(int argc, char **argv) {
    int ai = 1;
    if (ai < argc && std::strcmp(argv[ai], "--canary") == 0) {
        fe::g_canary = true;
        ++ai;
    }
    if (argc - ai != 2) {
        std::fprintf(stderr, "usage: event_cases [--canary] <cases.bin> <out.bin>\n");
        return 2;
    }
    std::vector<uint8_t> in;
    if (!ReadFile(argv[ai], &in)) {
        std::fprintf(stderr, "event_cases: cannot read %s\n", argv[ai]);
        return 1;
    }
    Reader r{in};
    std::vector<uint8_t> out;
    const int32_t n = r.I32();
    for (int32_t ci = 0; ci < n; ++ci) {
        Case c;
        c.m = r.I32();
        c.c = r.I32();
        const int32_t t = c.m + c.c;
        c.s.map_count = c.m;
        c.s.common_count = c.c;
        c.data.resize(static_cast<size_t>(t));
        c.lines.resize(static_cast<size_t>(t));
        c.s.stacks.resize(static_cast<size_t>(t));
        c.s.counts.resize(static_cast<size_t>(t));
        c.s.waits.resize(static_cast<size_t>(t));
        for (int32_t i = 0; i < t; ++i) {
            const size_t ui = static_cast<size_t>(i);
            r.Bytes(c.data[ui].data(), kDataSz);
            c.lines[ui].resize(static_cast<size_t>(r.I32()));
            for (auto &ln : c.lines[ui]) r.Bytes(ln.data(), kLineSz);
            c.s.counts[ui] = r.I32();
            for (fe::Info &inf : c.s.stacks[ui]) {
                inf.active = r.I32();
                inf.owner = r.I32();
                inf.common = r.I32();
                inf.state = r.I32();
                inf.parallel = r.I32();
                inf.script = r.I32();
                inf.line = r.I32();
            }
            ft::Wait &w = c.s.waits[ui];
            w.param = r.I32();
            w.kind = r.I32();
            w.counter = r.I32();
        }
        int32_t res[17];
        for (int32_t &x : res) x = r.I32();
        std::memcpy(&c.s.r, res, sizeof res);
        for (int32_t &x : c.s.f400) x = r.I32();
        for (int32_t &x : c.s.f46c) x = r.I32();
        c.trig.count = r.I32();
        for (int32_t k = 0; k < c.trig.count; ++k) {
            c.trig.e[static_cast<size_t>(k)].kind = r.I32();
            c.trig.e[static_cast<size_t>(k)].param = r.I32();
        }
        for (fe::Chara &ch : c.charas) {
            ch.id = r.I32();
            ch.layer = r.I32();
            ch.cx = r.I32();
            ch.cy = r.I32();
            ch.w44 = r.I32();
            ch.w50 = r.I32();
            ch.w68 = r.I32();
        }
        for (int32_t &x : c.cflags) x = r.I32();
        c.player = r.I32();
        c.pid = r.I32();
        c.e9ac = r.I32();
        c.ops.resize(static_cast<size_t>(r.I32()));
        for (Op &o : c.ops) {
            o.op = r.I32();
            for (int32_t &x : o.a) x = r.I32();
            o.key = r.I32();
            o.lock = r.I32();
            o.main = r.I32();
            o.scene = r.I32();
            for (auto &mw : o.mw)
                for (int32_t &x : mw) x = r.I32();
        }
        H h(c);
        for (size_t oi = 0; oi < c.ops.size(); ++oi) {
            h.op = &c.ops[oi];
            h.oi = static_cast<int32_t>(oi);
            h.mw_i = h.main_i = h.scene_i = 0;
            h.calls.clear();
            const int32_t ret = RunOp(h, c, c.ops[oi]);
            Snapshot(out, c, ret, h.calls);
            if (c.s.ptrs)  // emu_event.py: the state-4 caller copies a scene change leaves behind -> state 1
                for (size_t i = 0; i < c.s.counts.size(); ++i)
                    for (int32_t k = 0; k < c.s.counts[i] && k < 10; ++k)
                        if (c.s.stacks[i][static_cast<size_t>(k)].state == 4) c.s.stacks[i][static_cast<size_t>(k)].state = 1;
        }
    }
    std::FILE *f = std::fopen(argv[ai + 1], "wb");
    if (!f) return 1;
    std::fwrite(out.data(), 1, out.size(), f);
    std::fclose(f);
    return 0;
}
