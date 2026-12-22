// sound_cases.cpp -- the port side of tools/parity/emu_sound.py (Milestone 107): audio/sound_ctrl.cpp.
//
// usage: sound_cases [--canary] <cases.bin> <out.bin>   (LE int32 values; the layout is emu_sound.py's pack())
//
// This software may be modified and distributed under the terms of the MIT license.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "audio/sound_ctrl.h"

namespace snd = ffd::audio::snd;

namespace {

struct In {
    std::vector<int32_t> v;
    size_t p = 0;
    int32_t I() {
        if (p >= v.size()) {
            std::fprintf(stderr, "sound_cases: input ends early\n");
            std::exit(3);
        }
        return v[p++];
    }
};

std::string Name(int32_t c) {  // 1000 chip + 100 kind + id
    if (c < 0) return "";
    return (c >= 1000 ? "sndc" : "snd") + std::to_string(c / 100 % 10) + "_" + std::to_string(c % 100) + ".dat";
}

int32_t Hash(const std::string &s) {
    uint32_t h = 5381;
    for (const char c : s) h = h * 33u + static_cast<uint8_t>(c);
    return static_cast<int32_t>(h);
}

int32_t Bits(float f) {
    int32_t v;
    std::memcpy(&v, &f, 4);
    return v;
}

struct H final : snd::Host {
    snd::State *s = nullptr;
    std::vector<int32_t> log, rv;
    size_t k = 0;
    std::vector<uint8_t> tab[2];
    bool tab_ok[2] = {};
    int32_t R() { return rv[k++ % rv.size()]; }
    void L(std::initializer_list<int32_t> x) { log.insert(log.end(), x); }
    bool GetPlayState(int32_t i, int32_t *st) override {
        const int32_t v = R();
        L({1, i});
        *st = 1 + v % 3;
        return v % 10 != 0;
    }
    bool SetPlayState(int32_t i, int32_t st) override {
        L({2, i, st});
        return R() % 10 != 0;
    }
    void SetVolumeLevel(int32_t i, int32_t mb) override { L({3, i, mb}); }
    void SetMute(int32_t i, bool on) override { L({4, i, on}); }
    void DestroyPlayer(int32_t i) override { L({5, i}); }
    void SetBufferList(int32_t i, const std::vector<int32_t> &b) override {
        L({6, i, static_cast<int32_t>(b.size())});
        for (const int32_t x : b) L({x});
        const int32_t v = R() % 10;
        snd::Source &q = s->src[static_cast<size_t>(i)];
        q.list = true;
        q.buf = b;
        q.playing = 0;
        q.player = v != 0;
        q.play_itf = q.volume_itf = v != 0;
    }
    void UpdateSource(int32_t i, bool start) override { L({7, i, start}); }
    bool LoadBuffer(int32_t b, const std::string &name, int32_t type, int32_t cap) override {
        L({8, b, Hash(name), type, cap});
        const int32_t v = R();
        snd::Buffer &q = s->Buf(b);
        if (v % 8 == 0) return false;
        q.type = type == 0 ? 1 : 2;
        q.name = name;
        q.chunks = v % 6;
        return true;
    }
    void ReleaseBuffer(int32_t b) override {
        L({9, b});
        s->Buf(b).type = 0;
        s->Buf(b).name.clear();
    }
    void InitBuffer(int32_t b) override { L({10, b}); }
    bool IsFileExist(const std::string &n) override {
        L({11, Hash(n)});
        return R() % 3 != 0;
    }
    bool IsPaymentItemEnable(int32_t id) override {
        L({12, id});
        return R() % 2 != 0;
    }
    bool IsNoPaymentUseChipTuneBGM(int32_t id) override {
        L({13, id});
        return R() % 2 != 0;
    }
    bool LoadFlagTable(const char *n, std::vector<uint8_t> *raw) override {
        L({14, Hash(n)});
        const size_t i = n[0] == 'b' ? 0 : 1;
        *raw = tab[i];
        return tab_ok[i];
    }
    int64_t Now() override {
        L({15});
        return 1000 + R();
    }
};

void ReadBuffer(In &in, snd::Buffer &b) {
    b.type = in.I();
    b.name = Name(in.I());
    b.owner = in.I();
    b.frames = in.I();
    b.rate = in.I();
    b.ch = in.I();
    b.bits = in.I();
    b.chunks = in.I();
}

}  // namespace

int main(int argc, char **argv) {
    int a = 1;
    if (argc > 1 && std::string(argv[1]) == "--canary") snd::g_canary = true, ++a;
    if (argc - a != 2) return 2;
    In in;
    std::FILE *f = std::fopen(argv[a], "rb");
    if (!f) return 2;
    std::fseek(f, 0, SEEK_END);
    in.v.resize(static_cast<size_t>(std::ftell(f)) / 4);
    std::fseek(f, 0, SEEK_SET);
    if (std::fread(in.v.data(), 4, in.v.size(), f) != in.v.size()) return 2;
    std::fclose(f);
    std::FILE *o = std::fopen(argv[a + 1], "wb");
    if (!o) return 2;
    const int32_t n = in.I();
    for (int32_t c = 0; c < n; ++c) {
        snd::State s;
        H h;
        h.s = &s;
        s.src.resize(3);
        s.buf.resize(6);
        snd::CacheCreate(s, 8);
        for (auto &q : s.src) {
            const int32_t vol = in.I();
            std::memcpy(&q.volume, &vol, 4);
            q.started = in.I();
            const int32_t nb = in.I();
            for (int32_t i = 0; i < 2; ++i) {
                const int32_t b = in.I();
                if (i < nb) q.buf.push_back(b);
            }
            q.list = nb > 0;
            q.player = in.I() != 0;
            q.play_itf = in.I() != 0;
            q.volume_itf = in.I() != 0;
            q.playing = static_cast<uint8_t>(in.I());
            q.loop = static_cast<uint8_t>(in.I());
            q.suspended = static_cast<uint8_t>(in.I());
            q.updated = in.I();
        }
        for (auto &b : s.buf) ReadBuffer(in, b);
        for (auto &b : s.cache) ReadBuffer(in, b);
        for (auto &v : s.cache_id) v = in.I();
        for (auto &v : s.cache_use) v = in.I();
        for (size_t i = 0; i < 0xd0; i += 4) s.Set32(i, in.I());
        s.bgm_mode = in.I();
        s.inited = in.I() != 0;
        s.cap = in.I();
        for (size_t t = 0; t < 2; ++t) {
            h.tab_ok[t] = in.I() != 0;
            const int32_t cnt = in.I();
            h.tab[t] = {static_cast<uint8_t>(cnt >> 8), static_cast<uint8_t>(cnt)};
            for (int32_t i = 0; i < cnt; ++i) h.tab[t].push_back(static_cast<uint8_t>(in.I()));
        }
        const int32_t ops = in.I();
        std::vector<int32_t> out;
        for (int32_t oi = 0; oi < ops; ++oi) {
            const int32_t op = in.I();
            int32_t v[5];
            for (auto &x : v) x = in.I();
            h.rv.assign(24, 0);
            for (auto &x : h.rv) x = in.I();
            h.k = 0;
            h.log.clear();
            int32_t r = 0;
            float fv;
            std::memcpy(&fv, &v[1], 4);
            switch (op) {
                case 0: r = snd::IsSetBuffer(s, v[0], v[1]); break;
                case 1: snd::SourceInitialize(s, v[0]); break;
                case 2: r = snd::SourceCreate(s, v[0]); break;
                case 3: snd::SourceRelease(s, h, v[0]); break;
                case 4: snd::SetBuffer(s, h, v[0], v[1]); break;
                case 5: r = snd::IsPlay(s, h, v[0]); break;
                case 6: r = snd::SourcePlay(s, h, v[0]); break;
                case 7: snd::SetVolume(s, h, v[0], fv); break;
                case 8: r = snd::SourceStop(s, h, v[0]); break;
                case 9: snd::SetLoop(s, v[0], v[1] & 1); break;
                case 10: snd::SourceSuspend(s, h, v[0]); break;
                case 11: snd::SourceResume(s, h, v[0]); break;
                case 12: r = snd::GetPlaySampleOffset(); break;
                case 13: r = snd::GetPlayByteOffset(); break;
                case 14: r = snd::IsPlaying(s, h, s.Buf(v[1]), v[1]); break;
                case 15: r = Bits(snd::GetPlayTime(s.Buf(v[1]))); break;
                case 16: snd::ManagerSuspend(s, h); break;
                case 17: snd::ManagerResume(s, h); break;
                case 18: r = snd::PlaySource(s, h, v[0]); break;
                case 19: r = snd::ManagerPlay(s, h, v[0], v[1], v[2] & 1, v[3]); break;
                case 20: r = snd::ManagerPlayIndex(s, h, v[0], v[1], v[2] & 1, v[3]); break;
                case 21: snd::RePlay(s, h, v[0]); break;
                case 22: snd::StopAllSound(s, h); break;
                case 23: snd::ManagerUpdate(s, h); break;
                case 24: r = snd::ManagerLoad(s, h, Name(v[2]), v[1], v[3], v[4]); break;
                case 25: r = snd::ManagerLoad(s, h, Name(v[2]), v[1], v[4]); break;
                case 26: snd::Unload(h, v[1]); break;
                case 27:  // Release / Finalize, then Create again
                case 28:
                    snd::CacheRelease(s, h);
                    if (v[0] & 1) snd::CacheInitialize(s);
                    r = snd::CacheCreate(s, 8);
                    break;
                case 29: r = snd::CacheLoad(s, h, Name(200 + v[0]), v[0], v[4], v[3] & 1); break;
                case 30: r = snd::CalcIndex(s, v[0]); break;
                case 31: r = snd::CalcFreeIndex(s, h); break;
                case 32: r = snd::GetSoundData(s, v[0]); break;
                case 33: snd::Init(s); break;
                case 34: snd::Release(s); break;
                case 35: {
                    r = snd::ReadResourceSound(s, h);
                    for (const auto *t : {&s.bgm_loop, &s.se_loop})
                        for (const uint8_t b : *t) r = static_cast<int32_t>(static_cast<uint32_t>(r) * 3u + b);
                    break;
                }
                case 36: snd::Suspend(s, h); break;
                case 37: snd::Resume(s, h); break;
                case 38: snd::EndUpdateThread(); break;
                case 39: r = snd::StartUpdateThread(); break;
                case 40: snd::BGMFadeInit(s); break;
                case 41: snd::BGMFadeSet(s, v[0], v[1]); break;
                case 42: r = snd::BGMFadeFunc(s, h); break;
                case 43: snd::Stop(s, v[0], v[1] & 1); break;
                case 44: snd::ResetBGMVolume(); break;
                case 45: snd::SyncUpdate(s, h); break;
                case 46: snd::Update(s, h); break;
                case 47: r = snd::UpdateChannel(s, h, v[0], v[1] & 1); break;
                case 48: r = snd::Play(s, h, v[0], v[1], v[2], v[3] & 1); break;
                case 49: snd::SetBGMVolume(s, h, v[0]); break;
                case 50: snd::SetVolume(s, h, v[0], v[1]); break;
                case 51: snd::SetSEVolume(s, h, v[0]); break;
                case 52: snd::SetVolumeAll(s, h, v[0]); break;
                case 53: snd::ReserveSE(s, v[0]); break;
                case 54: snd::ReserveSE2(s, v[0]); break;
                case 55: snd::ReserveBGM(s, v[0], v[1] & 1); break;
                case 56: snd::ReserveJINGLE(s, v[0]); break;
                case 57: r = snd::IsPlayBGM(s, h); break;
                case 58: r = snd::IsPlayTrack(s, h, v[0]); break;
                case 59: r = snd::IsReserveTrack(s, v[0]); break;
                case 60: r = snd::GetReserveSoundID(s, v[0]); break;
                case 61:  // SoundUpdateObject::Run
                    if (v[0]) snd::Update(s, h);
                    break;
                case 62:
                    snd::CacheInitialize(s);
                    r = snd::CacheLoad(s, h, "x", v[0], 0, false) * 4;
                    r += snd::CalcFreeIndex(s, h);
                    r += snd::CacheCreate(s, 8) * 16;
                    break;
                default: return 4;
            }
            std::vector<int32_t> t{r};
            for (const auto &q : s.src) {
                t.insert(t.end(), {Bits(q.volume), static_cast<int32_t>(q.started), static_cast<int32_t>(q.buf.size())});
                for (size_t i = 0; i < 2; ++i) t.push_back(i < q.buf.size() ? q.buf[i] : -1);
                t.insert(t.end(), {q.player, q.play_itf, q.volume_itf, q.playing, q.loop, q.suspended,
                                   static_cast<int32_t>(q.updated)});
            }
            t.push_back(s.m20 | s.m21 << 8);
            for (int32_t i = 0; i < 14; ++i) {
                const snd::Buffer &b = s.Buf(i < 6 ? i : 94 + i);
                t.insert(t.end(), {b.type, b.name.empty() ? 0 : Hash(b.name)});
            }
            for (size_t i = 0; i < 8; ++i) t.insert(t.end(), {s.cache_id[i], s.cache_use[i]});
            for (size_t i = 0; i < 0xd0; i += 4) t.push_back(i >= 0x94 && i < 0xb0 ? 0 : s.I32(i));
            t.push_back(static_cast<int32_t>(h.log.size()));
            t.insert(t.end(), h.log.begin(), h.log.end());
            out.push_back(static_cast<int32_t>(t.size()));
            out.insert(out.end(), t.begin(), t.end());
        }
        std::fwrite(out.data(), 4, out.size(), o);
    }
    std::fclose(o);
    return 0;
}
