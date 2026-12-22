// run_cases.cpp -- the port side of tools/parity/emu_run.py (Milestone 114): game/game_run.cpp and LoadMonsterData.
//
// usage: run_cases <in.bin> <out.bin> [--canary]
// In: per case s32 op, s32 n, n words. Out: s32 n, n words.
//
// This software may be modified and distributed under the terms of the MIT license.
#include <cstdio>
#include <cstring>
#include <set>
#include <string>
#include <vector>

#include "game/game_run.h"
#include "game/member_ability.h"

namespace gm = ffd::game::gmain;

namespace {

using Words = std::vector<int32_t>;

int64_t S64(const int32_t *p) {
    int64_t v;
    std::memcpy(&v, p, 8);
    return v;
}
void Put64(Words &o, int64_t v) {
    o.push_back(static_cast<int32_t>(v));
    o.push_back(static_cast<int32_t>(v >> 32));
}

// GameClass::run: the state's 30 words, then the answers: [0] textures, [1] the manager's size, [2] font, [3] font texture,
// [4] Initialize, [5] saved, [6] the steps that ask for a redraw (bits), [7] the next runs a step sets, [8] its mode, [9..] the clock.
void RunCase(const Words &in, Words &out) {
    gm::State s;
    gm::Run r;
    const int32_t *w = in.data();
    s.ready = static_cast<uint8_t>(w[0]), s.blank = static_cast<uint8_t>(w[1]), s.mode = w[2], s.ticks = w[3], s.held = w[4], s.trig = w[5];
    s.has_sys = static_cast<uint8_t>(w[6]), s.sys_size = w[7], s.sys_dirty = static_cast<uint8_t>(w[8]), s.redraw = static_cast<uint8_t>(w[9]);
    r.pad_held = w[10], r.pad_trig = w[11], r.new_held = w[12], r.new_trig = w[13], r.count = w[14], r.pace = w[15], r.due = w[16];
    r.repeat = w[17], r.repeat_key = w[18], r.repeat_wait = w[19], r.second = w[20], r.last_second = w[21], r.second_steps = w[22], r.fps = w[23];
    r.fast = static_cast<uint8_t>(w[24]), r.textures = w[25], r.last_ms = S64(w + 26), r.play_ms = S64(w + 28);
    struct Host final : gm::RunHost {
        gm::State &s;
        gm::Run &r;
        const int32_t *a;
        Words &log;
        size_t t = 0;
        int steps = 0;
        Host(gm::State &x, gm::Run &y, const int32_t *p, Words &l) : s(x), r(y), a(p), log(l) {}
        int64_t Now() override { return S64(a + 9 + 2 * (t++ % 16)); }
        int32_t Call(gm::RunFn fn, std::initializer_list<int32_t> v) override {
            switch (fn) {  // what the original reads without a call
                case gm::kRunTextureCount: return a[1];
                case gm::kRunHasFont: return a[2];
                case gm::kRunFontTexture: return a[2] ? a[3] : 0;
                default: break;
            }
            log.push_back(fn);
            log.insert(log.end(), v);
            switch (fn) {
                case gm::kRunRecreate: return a[0];
                case gm::kRunInitialize: return a[4];
                case gm::kRunSaveSystem: return a[5];
                case gm::kRunMainFunc:  // a step: it sees the keys, sets the next mode, count and redraw
                    log.insert(log.end(), {s.held, s.trig, r.repeat, s.ticks});
                    s.mode = a[8] + steps % 3;
                    r.count = a[7];
                    if (a[6] >> (steps & 31) & 1) s.redraw = 1;
                    ++steps;
                    return 0;
                default: return 0;
            }
        }
    } h(s, r, w + 30, out);
    const bool ok = gm::RunStep(h, s, r);
    out.insert(out.end(), {ok, s.ready, s.blank, s.mode, s.ticks, s.held, s.trig, s.has_sys, s.sys_size, s.sys_dirty, s.redraw, r.pad_held, r.pad_trig,
                           r.new_held, r.new_trig, r.count, r.pace, r.due, r.repeat, r.repeat_key, r.repeat_wait, r.second, r.last_second,
                           r.second_steps, r.fps, r.fast, r.textures});
    Put64(out, r.last_ms);
    Put64(out, r.play_ms);
}

void Boot(const Words &in, Words &out) {  // loaded, scenario, again, then the answers' bits
    gm::BootWords w;
    w.loaded = static_cast<uint8_t>(in[0]), w.scenario = in[1];
    w.story = -5, w.rate = {-5, -5, -5, -5};
    struct Host final : gm::BootHost {
        int32_t bits;
        Words &log;
        Host(int32_t b, Words &l) : bits(b), log(l) {}
        int32_t Call(gm::BootFn fn, std::initializer_list<int32_t> a) override {
            log.push_back(fn);
            log.insert(log.end(), a);
            const int32_t n = a.size() ? *a.begin() : 0;
            const auto b = [&](int32_t i) { return bits >> i & 1; };
            switch (fn) {
                case gm::kBootSound: return b(0);
                case gm::kBootLoad: return n == 0 ? 1 : b(n);             // 1..7
                case gm::kBootSection: return b(8 + (n - 10) / 2);        // 8..10
                case gm::kBootPurchase: return b(11);
                case gm::kBootStory: return b(12);
                case gm::kBootStart: return b(13);
                case gm::kBootField: return b(14);
                default: return 0;
            }
        }
    } h(in[3], out);
    const bool ok = gm::LoadBootData(h, w, in[2] & 1);
    out.insert(out.end(), {ok, w.loaded, w.scenario, w.story, w.rate[0], w.rate[1], w.rate[2], w.rate[3]});
}

void Names(const Words &in, Words &out) {
    struct Host final : gm::NameHost {
        Words &log;
        explicit Host(Words &l) : log(l) {}
        void Set(gm::NameOf of, int32_t record, int32_t field, int32_t text) override { log.insert(log.end(), {of, record, field, text}); }
        void LoadHelp() override { log.insert(log.end(), {99}); }
    } h(out);
    gm::SettingMessageData(h, {in[0], in[1], in[2], in[3], in[4], in[5], in[6]});
}

const uint8_t *Bytes(const Words &in, size_t at) { return reinterpret_cast<const uint8_t *>(&in[at]); }

void Run(int32_t op, const Words &in, Words &out) {
    constexpr size_t kMember = 0x4c4 / 4;
    switch (op) {
        case 0: RunCase(in, out); break;
        case 1: Boot(in, out); break;
        case 2: Names(in, out); break;
        case 3: {
            std::vector<uint8_t> d(Bytes(in, 0), Bytes(in, 0) + in.size() * 4);
            const auto m = ffd::game::ability::LoadMonsterData(d);
            out.push_back(m.count);
            const size_t at = out.size();
            out.resize(at + m.rec.size() / 4);
            if (!m.rec.empty()) std::memcpy(&out[at], m.rec.data(), m.rec.size());
            break;
        }
        case 4: {
            struct Host final : gm::InitHost {
                Words &log;
                explicit Host(Words &l) : log(l) {}
                void Create(Pool p, int32_t n) override { log.insert(log.end(), {p, n}); }
                void MemberNo(int32_t m, int32_t n) override { log.insert(log.end(), {100 + m, n}); }
            } h(out);
            gm::InitWords w;
            gm::Init(h, w);
            out.insert(out.end(), {w.width, w.dialog, w.b1a160, w.b1a1b0});
            out.insert(out.end(), w.party.begin(), w.party.end());
            out.insert(out.end(), {w.count, w.b17520, w.ba0, w.b175f0, w.i17568, w.i175f4});
            break;
        }
        case 5: {  // the pattern: walk, job, flags, fallen, the member, 20 job records
            const gm::Look l = gm::CalcPlayerJobModelPattern(Bytes(in, 4), Bytes(in, 4 + kMember), in[0] & 1, in[1] & 1, in[2], in[3] & 1);
            out = {l.pattern, l.image, l.palette};
            break;
        }
        case 6: {  // ... slot, now (-2: its own key), texture, patterns
            struct Host final : gm::LookHost {
                Words &log;
                bool tex;
                int32_t n;
                Host(Words &l, bool t, int32_t k) : log(l), tex(t), n(k) {}
                void ResetPalette(int32_t s) override { log.insert(log.end(), {1, s}); }
                void DisposeImage(int32_t s) override { log.insert(log.end(), {2, s}); }
                bool LoadCharaImage(int32_t s, int32_t i, int32_t p, bool second) override {
                    log.insert(log.end(), {3, s, i, p, second});
                    return tex;
                }
                bool SetAnime(int32_t p) override {
                    if (p >= n) return false;
                    log.insert(log.end(), {4, p});
                    return true;
                }
                void SetSize() override { log.insert(log.end(), {5}); }
                void SetImage(int32_t s) override { log.insert(log.end(), {6, s}); }
            } h(out, in[6] & 1, in[7]);
            const uint8_t *m = Bytes(in, 8), *jobs = Bytes(in, 8 + kMember);
            const int32_t now = in[5] == -2 ? gm::CalcPlayerJobModelPattern(m, jobs, in[0] & 1, in[1] & 1, in[2], in[3] & 1).Key() : in[5];
            out.push_back(gm::ReadPlayerJobModel(h, m, jobs, in[4], now, in[0] & 1, in[1] & 1, in[2], in[3] & 1));
            break;
        }
        case 7: {  // image, palette, second, the palette's file exists
            struct Host final : gm::FileHost {
                bool yes;
                explicit Host(bool y) : yes(y) {}
                bool Exists(const std::string &) override { return yes; }
            } h(in[3] & 1);
            const std::string s = gm::CharaImageFile(h, in[0], in[1], in[2] & 1);
            for (const char c : s) out.push_back(c);
            break;
        }
        case 8: {  // member, kind, index, GetMemberNo, the record
            int32_t bad = -1;
            const int32_t v = gm::GetCharaData(Bytes(in, 4), in[0], in[1], in[2], in[3], &bad);
            out = {v, bad};
            break;
        }
        case 9: {  // the party's bits: call, a, b, 32 words
            std::vector<uint8_t> b(Bytes(in, 3), Bytes(in, 3) + 128);
            int32_t r = 0;
            gm::State s;
            s.mode = in[2];
            switch (in[0]) {
                case 0: gm::LearnJob(b.data(), in[1]); break;
                case 1: gm::ForgetJob(b.data(), in[1]); break;
                case 2: gm::ForgetMagicGlobal(b.data(), in[2], in[1]); break;
                case 3: r = gm::ModeCheck(s, in[1]); break;
                case 4: r = gm::CheckMemory(&in[3], in[1]); break;
                default: break;
            }
            out.resize(33);
            out[0] = r;
            std::memcpy(&out[1], b.data(), 128);
            break;
        }
        case 10: {  // field_constant's bytes 4..11, the two slots
            struct Host final : gm::ShadowHost {
                Words &log;
                const int32_t *slot;
                Host(Words &l, const int32_t *s) : log(l), slot(s) {}
                int32_t LoadResourceImage(int32_t i, int32_t p) override {
                    log.insert(log.end(), {1, i, p});
                    return *slot++;
                }
                void Animator(int32_t i, int32_t rec, int32_t tex, int32_t anime) override { log.insert(log.end(), {2, i, rec, tex, anime}); }
            } h(out, &in[3]);
            gm::LoadShadow(h, Bytes(in, 0));
            break;
        }
        default: break;
    }
}

}  // namespace

int main(int argc, char **argv) {
    if (argc < 3) return 2;
    gm::g_run_canary = argc > 3;
    std::FILE *in = std::fopen(argv[1], "rb"), *out = std::fopen(argv[2], "wb");
    if (!in || !out) return 2;
    int32_t head[2];
    while (std::fread(head, sizeof head, 1, in) == 1) {
        Words w(static_cast<size_t>(head[1])), r;
        if (head[1] && std::fread(w.data(), 4, w.size(), in) != w.size()) return 3;
        Run(head[0], w, r);
        const int32_t n = static_cast<int32_t>(r.size());
        std::fwrite(&n, 4, 1, out);
        std::fwrite(r.data(), 4, r.size(), out);
    }
    return std::fclose(out) ? 2 : 0;
}
