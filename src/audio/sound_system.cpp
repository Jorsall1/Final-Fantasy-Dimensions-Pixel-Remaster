// sound_system.cpp -- see sound_system.h.
//
// Mixing follows ffd_nx opensles.c audio_callback(): every active voice is
// summed into an int32 accumulator, then clamped to S16. Voices decode with
// stb_vorbis straight from the in-memory file and resample linearly to the
// device rate (BGM is 44.1 kHz, SE 22.05 kHz, res/raw 44.1 kHz mono).
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: PLATFORM audio output (Android: OpenSL ES + libvorbis)

#include "audio/sound_system.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "audio/mfi.h"
#include "fs/raw_resource.h"
#include "platform/audio.h"

// stb_vorbis is compiled in audio/stb_vorbis_impl.cpp; this is the API only.
#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"

namespace ffd::audio {

namespace {

uint32_t LoadLe32(const uint8_t *p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

constexpr const char *kUiFiles[] = {"ok.ogg", "cancel.ogg", "select.ogg", "failed.ogg"};
static_assert(sizeof(kUiFiles) / sizeof(kUiFiles[0]) == static_cast<size_t>(UiSound::Count));

constexpr float kHeadroom = 0.70f;  // the three channels, the mix clamps
constexpr float kUiGain = 0.80f;
constexpr int kDecodeChunk = 1024;
constexpr int kCallbackFrames = 1024;  // platform audio callback size  // frames per stb_vorbis call
constexpr int kDeclickFrames = 220;    // T156: a cut sound's ramp to 0 (5 ms at 44.1 kHz)

}  // namespace

bool ParseMtxsHeader(const uint8_t *data, size_t size, MtxsHeader *out) {
    *out = {};
    if (size < kMtxsHeaderSize || std::memcmp(data, "mtxs", 4) != 0) return false;
    out->total_samples = LoadLe32(data + 4);
    out->loop_start = LoadLe32(data + 8);
    out->loop_end = LoadLe32(data + 12);
    return true;
}

// One playing Ogg stream (MtxSoundSource + its buffer queue).
struct Voice {
    std::shared_ptr<const std::vector<uint8_t>> file;  // keeps the memory alive
    stb_vorbis *vorbis = nullptr;
    int src_rate = 44100;
    bool loop = false;
    uint32_t loop_start = 0, loop_end = 0;  // samples; loop_end 0 = stream end
    uint32_t pos = 0;                       // source frames decoded so far
    float gain = 1.f;
    bool running = false;                   // SL_PLAYSTATE_PLAYING
    bool mute = false;
    double step = 1.0;                      // src_rate / device rate
    double frac = 0.0;
    int16_t cur[2] = {0, 0}, nxt[2] = {0, 0};
    std::vector<int16_t> buf;               // decoded stereo frames
    size_t buf_pos = 0, buf_len = 0;
    bool done = false;
    int seek_fallbacks = 0;                 // stb_vorbis_seek failures (decode-forward used)
    std::shared_ptr<const std::vector<int16_t>> pcm;  // T145: a rendered sound (no decoder), stereo frames
    int32_t last[2] = {0, 0};               // T156: the last mixed frame
    int end_at = 0;                         // T156: the frame of the last MixInto call at which it ran out

    ~Voice() {
        if (vorbis) stb_vorbis_close(vorbis);
    }

    // Position the decoder at source frame `sample`. stb_vorbis_seek can fail
    // on some streams (no granule position near the target page); then
    // restart from the top and decode forward, so a loop never ends the tune.
    bool SeekTo(uint32_t sample) {
        buf_pos = buf_len = 0;
        if (stb_vorbis_seek(vorbis, sample)) {
            pos = sample;
            return true;
        }
        ++seek_fallbacks;
        if (!stb_vorbis_seek_start(vorbis)) return false;
        pos = 0;
        while (pos < sample) {
            const int want = static_cast<int>(std::min<uint32_t>(static_cast<uint32_t>(kDecodeChunk), sample - pos));
            const int got = stb_vorbis_get_samples_short_interleaved(vorbis, 2, buf.data(), want * 2);
            if (got <= 0) return false;
            pos += static_cast<uint32_t>(got);
        }
        return true;
    }

    // Next source frame into nxt; false at the end of a one-shot stream.
    bool Advance() {
        if (!vorbis) {  // (T145: the rendered i-mode sound)
            if (!pcm || buf_pos * 2 + 1 >= pcm->size()) return false;
            cur[0] = nxt[0];
            cur[1] = nxt[1];
            nxt[0] = (*pcm)[buf_pos * 2];
            nxt[1] = (*pcm)[buf_pos * 2 + 1];
            ++buf_pos;
            return true;
        }
        if (buf_pos >= buf_len) {
            if (loop && loop_end > loop_start && pos >= loop_end && !SeekTo(loop_start)) return false;
            int want = kDecodeChunk;
            if (loop && loop_end > loop_start && pos < loop_end)
                want = static_cast<int>(std::min<uint32_t>(static_cast<uint32_t>(want), loop_end - pos));
            int got = stb_vorbis_get_samples_short_interleaved(vorbis, 2, buf.data(), want * 2);
            if (got <= 0) {
                if (!loop) return false;
                // Stream end before the loop end (or no loop end): wrap to the
                // loop start; failing that, to the top of the stream.
                if (!SeekTo(loop_start) && !SeekTo(0)) return false;
                got = stb_vorbis_get_samples_short_interleaved(vorbis, 2, buf.data(), want * 2);
                if (got <= 0) return false;
            }
            buf_len = static_cast<size_t>(got);
            pos += static_cast<uint32_t>(buf_len);
            buf_pos = 0;
        }
        cur[0] = nxt[0];
        cur[1] = nxt[1];
        nxt[0] = buf[buf_pos * 2];
        nxt[1] = buf[buf_pos * 2 + 1];
        ++buf_pos;
        return true;
    }

    void MixInto(int32_t *acc, int frames) {
        const float g = gain;
        for (int i = 0; i < frames && !done; ++i) {
            while (frac >= 1.0) {
                frac -= 1.0;
                if (!Advance()) {
                    done = true;
                    break;
                }
            }
            if (done) {
                end_at = i;
                break;
            }
            const float t = static_cast<float>(frac);
            for (int c = 0; c < 2; ++c) {
                const float s = static_cast<float>(cur[c]) + (static_cast<float>(nxt[c]) - cur[c]) * t;
                last[c] = static_cast<int32_t>(s * g);
                acc[i * 2 + c] += last[c];
            }
            frac += step;
        }
    }
};

namespace {

// Open an Ogg stream (optionally behind an mtxs header) as a Voice.
std::unique_ptr<Voice> OpenVoice(std::shared_ptr<const std::vector<uint8_t>> file, int device_rate, bool want_loop,
                                 float gain, std::string *why) {
    if (!file || file->empty()) {
        *why = "empty file";
        return nullptr;
    }
    MtxsHeader mh;
    const bool has_header = ParseMtxsHeader(file->data(), file->size(), &mh);
    const size_t skip = has_header ? kMtxsHeaderSize : 0;
    int err = 0;
    stb_vorbis *v = stb_vorbis_open_memory(file->data() + skip, static_cast<int>(file->size() - skip), &err, nullptr);
    if (!v) {
        *why = "stb_vorbis error " + std::to_string(err);
        return nullptr;
    }
    auto voice = std::make_unique<Voice>();
    voice->file = std::move(file);
    voice->vorbis = v;
    const stb_vorbis_info info = stb_vorbis_get_info(v);
    voice->src_rate = static_cast<int>(info.sample_rate);
    voice->loop = want_loop;
    if (has_header && mh.loop_end > mh.loop_start) {
        voice->loop_start = mh.loop_start;
        voice->loop_end = mh.loop_end;
    }
    voice->gain = gain;
    voice->step = static_cast<double>(voice->src_rate) / static_cast<double>(device_rate);
    voice->buf.resize(static_cast<size_t>(kDecodeChunk) * 2);
    // Prime cur/nxt so the first output frame is the first source frame.
    voice->frac = 0.0;
    if (!voice->Advance()) {
        *why = "no audio frames";
        return nullptr;
    }
    voice->cur[0] = voice->nxt[0];
    voice->cur[1] = voice->nxt[1];
    return voice;
}

}  // namespace

SoundSystem::SoundSystem() = default;
SoundSystem::~SoundSystem() { Shutdown(); }

bool SoundSystem::Init(const fs::ObbArchive &obb, const fs::DataRoot &root, bool mute, std::string *error,
                       int buffer_frames) {
    Shutdown();
    obb_ = &obb;
    ctl_ = snd::State{};  // GameClass::init / Initialize: 3 sources, 6 buffers, an SE cache of 8
    ctl_.src.resize(snd::kChannels);
    ctl_.buf.resize(snd::kManagerBuffers);
    snd::CacheInitialize(ctl_);
    snd::CacheCreate(ctl_, snd::kCacheBuffers);
    snd::Init(ctl_);
    snd::BGMFadeInit(ctl_);
    snd::ReadResourceSound(ctl_, *this);
    player_ = {};
    ticks_ = 0;
    if (ctl_.bgm_loop.empty()) {
        if (error) *error = "main.obb: missing bgm_loop.dat";
        return false;
    }
    for (size_t i = 0; i < ui_.size(); ++i) {
        auto data = std::make_shared<std::vector<uint8_t>>();
        if (!fs::ReadWholeFile(root.raw_dir + kUiFiles[i], data.get()) || data->empty()) {
            if (error) *error = std::string("res/raw: cannot load ") + kUiFiles[i];
            return false;
        }
        ui_[i] = std::move(data);
    }
    platform::AudioParams p;
    p.mute = mute;
    if (buffer_frames > 0) p.buffer = buffer_frames;
    rate_ = platform::AudioOpen(p, &SoundSystem::MixThunk, this);
    null_ = platform::AudioIsNull();
    inited_ = true;
    if (const char *t = std::getenv("FFD_AUDIO_TRACE")) trace_ = std::fopen(t, "w");
    measure_ = trace_ != nullptr;
    // (T156's tests: every stop of a sounding voice "<output frame> <slot> cut|end <last L> <last R>", and the mix itself, raw S16 stereo)
    if (const char *t = std::getenv("FFD_AUDIO_STOPS")) stops_ = std::fopen(t, "w");
    if (const char *t = std::getenv("FFD_AUDIO_RAW")) raw_ = std::fopen(t, "wb");
    std::printf("audio: %zu BGM loop flags, %zu SE loop flags, %zu UI sounds, %s output\n", ctl_.bgm_loop.size(),
                ctl_.se_loop.size(), ui_.size(), null_ ? "null" : "device");
    return true;
}

void SoundSystem::Shutdown() {
    if (!inited_) return;
    platform::AudioClose();  // stops the callback before voices go away
    for (auto &v : voices_) v.reset();
    cache_.clear();
    inited_ = false;
    if (trace_) std::fclose(trace_);
    trace_ = nullptr;
    if (stops_) std::fclose(stops_);
    if (raw_) std::fclose(raw_);
    stops_ = raw_ = nullptr;
    tail_.clear();
}

std::shared_ptr<const std::vector<uint8_t>> SoundSystem::LoadObb(const std::string &name) {
    auto it = cache_.find(name);
    if (it != cache_.end()) return it->second;
    auto data = std::make_shared<std::vector<uint8_t>>();
    if (!obb_ || !obb_->Read(name, data.get())) return nullptr;
    // BGM streams are large (2-3 MB); only SE / jingles stay cached.
    if (name.rfind("snd0_", 0) != 0 && name.rfind("sndc0_", 0) != 0) cache_.emplace(name, data);
    return data;
}

void SoundSystem::Start(size_t slot, std::unique_ptr<Voice> v) {
    if (v) ++voices_started_;
    std::unique_ptr<Voice> old;
    platform::AudioLock();
    if (Voice *o = voices_[slot].get()) Declick(slot, o);
    old = std::move(voices_[slot]);
    voices_[slot] = std::move(v);
    platform::AudioUnlock();
    // `old` (and its decoder) is freed here, outside the audio lock.
}

// T156 (Milestone 217): a voice that stops while it sounds goes on for kDeclickFrames, ramped to 0, beside whatever starts at the same
// sample. Output only: the voice is stopped for everybody else at once. Under the audio lock.
// PARITY: ENHANCEMENT (config.ini declick; the audio backend only)
void SoundSystem::Declick(size_t slot, Voice *v) {
    if (!v->running || v->done || v->mute) return;
    const bool sounding = v->last[0] != 0 || v->last[1] != 0;
    if (stops_)
        std::fprintf(stops_, "%llu %zu cut %d %d\n", static_cast<unsigned long long>(mixed_frames_.load(std::memory_order_relaxed)), slot,
                     v->last[0], v->last[1]);
    if (!sounding || !DeclickOn()) return;
    const int32_t l = v->last[0], r = v->last[1];
    std::vector<int32_t> t(static_cast<size_t>(kDeclickFrames) * 2, 0);
    v->end_at = kDeclickFrames;
    v->MixInto(t.data(), kDeclickFrames);
    if (v->end_at == 0) v->last[0] = l, v->last[1] = r;
    AddTail(t, v->done ? v->end_at : kDeclickFrames, v->last, 0);
}

// The ramp over `t` (its first `have` frames are the sound, the rest holds the last frame), added to the pending tail from `at` on.
// PARITY: ENHANCEMENT
void SoundSystem::AddTail(const std::vector<int32_t> &t, int have, const int32_t *last, int at) {
    const size_t need = static_cast<size_t>(at + kDeclickFrames) * 2;
    if (tail_.size() < need) tail_.resize(need, 0);
    for (int i = 0; i < kDeclickFrames; ++i)
        for (int c = 0; c < 2; ++c) {
            const int32_t s = i < have ? t[static_cast<size_t>(i) * 2 + static_cast<size_t>(c)] : last[c];
            tail_[static_cast<size_t>(at + i) * 2 + static_cast<size_t>(c)] += s * (kDeclickFrames - i) / (kDeclickFrames + 1);
        }
}

// PARITY: ENHANCEMENT (FFD_T156_CANARY=cut: the setting on, the ramp off -> block t156 must fail)
bool SoundSystem::DeclickOn() const {
    static const bool cut = [] { const char *c = std::getenv("FFD_T156_CANARY"); return c && !std::strcmp(c, "cut"); }();
    return declick_ && !cut;
}

// ---------------------------------------------------------------------------
// The channels' players (snd::Host)

bool SoundSystem::GetPlayState(int32_t src, int32_t *state) {
    *state = player_[static_cast<size_t>(src)].state;
    return true;
}

bool SoundSystem::SetPlayState(int32_t src, int32_t state) {
    // The B3 canary (tools/run_tests.sh): a backend that ignores stop must fail the audio trace's check.
    static const bool deaf = std::getenv("FFD_AUDIO_CANARY") != nullptr;
    const size_t i = static_cast<size_t>(src);
    Player &p = player_[i];
    p.state = state;
    if (deaf && state != snd::kPlaying) return true;  // (M148: deaf to pause too)
    platform::AudioLock();
    if (Voice *v = voices_[i].get()) {
        v->loop = ctl_.src[i].loop != 0;  // (SetLoop comes before the start)
        if (state == snd::kStopped) Declick(i, v);
        v->running = state == snd::kPlaying;
        if (state == snd::kStopped) v->done = true;  // (a stopped player never starts again without a new buffer list)
    }
    platform::AudioUnlock();
    if (state != snd::kPlaying || !voices_[i]) return true;
    const Voice &v = *voices_[i];
    const std::string &n = p.name;
    const int id = std::atoi(n.c_str() + n.find('_') + 1);
    if (i > 0) std::printf("audio: se %d%s\n", id, v.loop ? " (loop)" : "");
    else if (n.rfind("snd1_", 0) == 0 || n.rfind("sndc1_", 0) == 0) std::printf("audio: jingle %d (%s)\n", id, n.c_str());
    else
        std::printf("audio: bgm %d (%s, %d Hz, %s %u..%u)\n", id, n.c_str(), v.src_rate, v.loop ? "loop" : "once", v.loop_start,
                    v.loop_end);
    return true;
}

// Millibel -> the voice's gain.
void SoundSystem::SetVolumeLevel(int32_t src, int32_t mb) {
    const size_t i = static_cast<size_t>(src);
    player_[i].mb = mb;
    const float g = mb <= -9600 ? 0.f : std::pow(10.f, static_cast<float>(mb) / 2000.f) * kHeadroom;
    platform::AudioLock();
    if (voices_[i]) voices_[i]->gain = g;
    platform::AudioUnlock();
}

void SoundSystem::SetMute(int32_t src, bool on) {
    player_[static_cast<size_t>(src)].mute = on;
    platform::AudioLock();
    if (Voice *v = voices_[static_cast<size_t>(src)].get()) v->mute = on;
    platform::AudioUnlock();
}

void SoundSystem::DestroyPlayer(int32_t src) {
    const size_t i = static_cast<size_t>(src);
    player_[i].state = snd::kStopped;
    static const bool deaf = std::getenv("FFD_AUDIO_CANARY") != nullptr;
    if (deaf) return;
    Start(i, nullptr);
}

// MtxSoundSource::SetBufferList: a new player, stopped, on the buffer's file.
void SoundSystem::SetBufferList(int32_t src, const std::vector<int32_t> &bufs) {
    const size_t i = static_cast<size_t>(src);
    snd::Source &q = ctl_.src[i];
    q.list = true;
    q.buf = bufs;
    q.playing = 0;
    const std::string &name = ctl_.Buf(bufs.back()).name;
    std::string why;
    auto v = OpenVoice(LoadObb(name), rate_, false, 0.f, &why);
    if (!v) std::printf("audio: %s failed: %s\n", name.c_str(), why.c_str());
    q.player = q.play_itf = q.volume_itf = v != nullptr;
    player_[i].name = name;
    player_[i].state = snd::kStopped;
    Start(i, std::move(v));
}

// MtxSoundManager::UpdateSource: the decoding runs in the mixer; what is left is the end of a one-shot, whose player the
// original stops when its queue has run dry.
void SoundSystem::UpdateSource(int32_t src, bool) {
    const size_t i = static_cast<size_t>(src);
    const snd::Source &q = ctl_.src[i];
    if (!q.player || !q.playing || !q.list || q.suspended || q.loop) return;
    platform::AudioLock();
    const bool end = !voices_[i] || voices_[i]->done;
    platform::AudioUnlock();
    if (end && snd::IsPlay(ctl_, *this, src)) snd::SourceStop(ctl_, *this, src);
}

bool SoundSystem::LoadBuffer(int32_t buf, const std::string &name, int32_t type, int32_t) {
    if (!LoadObb(name)) {
        std::printf("audio: %s is not in main.obb\n", name.c_str());
        return false;
    }
    snd::Buffer &b = ctl_.Buf(buf);
    b.type = type == 0 ? 1 : 2;
    b.name = name;
    b.chunks = 3;
    return true;
}

void SoundSystem::ReleaseBuffer(int32_t buf) {
    ctl_.Buf(buf).type = 0;
    ctl_.Buf(buf).name.clear();
}

bool SoundSystem::IsFileExist(const std::string &name) { return obb_ && obb_->Find(name); }
// The chiptune set (purchase item 5) is a PC setting: always owned.
bool SoundSystem::IsPaymentItemEnable(int32_t id) { return id == 5; }
bool SoundSystem::IsNoPaymentUseChipTuneBGM(int32_t) { return true; }

bool SoundSystem::LoadFlagTable(const char *name, std::vector<uint8_t> *raw) {
    if (!obb_ || !obb_->Read(name, raw) || raw->size() < 2) return false;
    return raw->size() >= 2 + (static_cast<size_t>((*raw)[0]) << 8 | (*raw)[1]);
}

// ---------------------------------------------------------------------------

void SoundSystem::ReserveBgm(int id, bool force) { snd::ReserveBGM(ctl_, id, force); }

void SoundSystem::SetVolumes(int bgm, int se) {
    if (ctl_.src.empty()) return;
    snd::SetBGMVolume(ctl_, *this, std::clamp(bgm, 0, 100));
    snd::SetSEVolume(ctl_, *this, std::clamp(se, 0, 100));
}

// MenuClass::ConfigFunc @ 0x401458..0x4014d0 / 0x4017a0..0x401818: the tune that plays (or is about to) starts again from
// the other set.
void SoundSystem::SetBgmOriginal(bool original) {
    if (original == bgm_original()) return;
    ctl_.bgm_mode = original ? 1 : 0;
    std::printf("audio: bgm mode %s\n", original ? "original (chiptune)" : "arrange");
    if (!inited_) return;
    const int32_t id = snd::IsReserveTrack(ctl_, 0) ? snd::GetReserveSoundID(ctl_, 0) : bgm();
    if (id > 0) ReserveBgm(id, true);
}

void SoundSystem::FadeBgm(int mode, int ticks) {
    if (!inited_) return;
    snd::BGMFadeSet(ctl_, mode, ticks);
    std::printf("audio: bgm fade %s over %d ticks\n", mode == 1 ? "in" : "out", ctl_.I32(0x70));
}

void SoundSystem::Sync() {
    if (!inited_) return;
    ++ticks_;
    snd::SyncUpdate(ctl_, *this);
    static constexpr const char *kWhat[snd::kChannels] = {"bgm", "se", "se"};
    for (int32_t i = 0; i < snd::kChannels; ++i) {
        Player &p = player_[static_cast<size_t>(i)];
        const bool on = snd::IsPlay(ctl_, *this, i);
        // (a one-shot that ran out is no "stop")
        if (p.audible && !on && ctl_.I32(0x78 + 4 * static_cast<size_t>(i)) == 0) std::printf("audio: %s stop\n", kWhat[i]);
        p.audible = on;
    }
    if (trace_) Trace();
}

// One line per tick: per channel the ordered state (play state, millibel, tune) and what the mixer plays.
void SoundSystem::Trace() {
    std::fprintf(trace_, "%lld", static_cast<long long>(ticks_));
    platform::AudioLock();
    for (size_t i = 0; i < snd::kChannels; ++i) {
        const Player &p = player_[i];
        const Voice *v = voices_[i].get();
        const bool want = p.state == snd::kPlaying, is = v && v->running && !v->done;
        std::fprintf(trace_, " | %d %d %s : %d %.4f %d", want, p.mb, p.name.empty() ? "-" : p.name.c_str(), is,
                     v ? static_cast<double>(v->mute ? 0.f : v->gain) : 0.0, v ? v->done : 1);
        // (M148: the channel's mixed samples since the last line, max |sample|; "-" with a real device, whose thread mixes ahead)
        if (null_) std::fprintf(trace_, " %d", ch_peak_[i]);
        else std::fputs(" -", trace_);
        ch_peak_[i] = 0;
    }
    platform::AudioUnlock();
    std::fprintf(trace_, " | 54=%d fade=%d\n", ctl_.I32(0x54), ctl_.I32(0x68));
}

// PARITY: ENHANCEMENT native UI navigation sounds (res/raw ok / cancel / select)
void SoundSystem::PlayUi(UiSound s) {
    const size_t i = static_cast<size_t>(s);
    if (!inited_ || i >= ui_.size()) return;
    std::string why;
    auto v = OpenVoice(ui_[i], rate_, false, kUiGain, &why);
    if (!v) {
        std::printf("audio: ui %s failed: %s\n", kUiFiles[i], why.c_str());
        return;
    }
    std::printf("audio: ui %s\n", kUiFiles[i]);
    const float se = static_cast<float>(ctl_.I32(0x48)) / 100.f;  // (the config's SE volume)
    v->gain *= std::pow(10.f, static_cast<float>(snd::VolumeLevel(se)) / 2000.f);
    v->running = true;
    Start(kUiSlot + next_ui_, std::move(v));
    next_ui_ = (next_ui_ + 1) % kUiSlots;
}

// PARITY: ENHANCEMENT T145 (Milestone 205): i-mode's own sound, read from snd.dat (audio/mfi.h)
bool SoundSystem::LoadImodeSe(const std::string &snd_dat, int group, int index) {
    imode_pcm_.reset();
    if (!inited_) return false;
    std::vector<uint8_t> snd, mld;
    if (!fs::ReadWholeFile(snd_dat, &snd) || snd.empty()) {
        std::printf("audio: imode se: cannot read %s\n", snd_dat.c_str());
        return false;
    }
    if (!mfi::SndDatEntry(snd, group, index, &mld)) {
        std::printf("audio: imode se: %s has no entry %d:%d\n", snd_dat.c_str(), group, index);
        return false;
    }
    mfi::Song song;
    std::string why;
    if (!mfi::Parse(mld.data(), mld.size(), &song, &why)) {
        std::printf("audio: imode se %d:%d: the MFi reader stopped: %s\n", group, index, why.c_str());
        return false;
    }
    auto pcm = std::make_shared<std::vector<int16_t>>(mfi::Render(song, rate_));
    if (pcm->empty()) {
        std::printf("audio: imode se %d:%d: rendered nothing\n", group, index);
        return false;
    }
    imode_pcm_ = std::move(pcm);
    imode_index_ = index;
    std::printf("audio: imode se %d:%d loaded (MFi %s, %zu events, %u ticks, %.0f ms at %d Hz)\n", group, index,
                song.version.c_str(), song.events.size(), song.length_ticks,
                1000.0 * static_cast<double>(imode_pcm_->size() / 2) / rate_, rate_);
    return true;
}

// PARITY: ENHANCEMENT T145 (Milestone 205)
bool SoundSystem::PlayImodeSe() {
    if (!inited_ || !imode_pcm_) return false;
    auto v = std::make_unique<Voice>();
    v->pcm = imode_pcm_;
    v->step = 1.0;  // (rendered at the device's rate)
    const float se = static_cast<float>(ctl_.I32(0x48)) / 100.f;  // (the config's SE volume, as the UI sounds)
    v->gain = std::pow(10.f, static_cast<float>(snd::VolumeLevel(se)) / 2000.f);
    if (!v->Advance()) return false;
    v->cur[0] = v->nxt[0];
    v->cur[1] = v->nxt[1];
    v->running = true;
    std::printf("audio: imode se %d\n", imode_index_);
    Start(kImodeSlot, std::move(v));
    return true;
}

namespace {

// Sample-exactness check for one BGM (device rate == stream rate only): the
// mixer at step 1.0 must reproduce the decoded stream one frame late, through
// the loop point too. Returns the number of mismatching frames (printing the
// first), or -1 if the comparison does not apply.
// PARITY: ENHANCEMENT --verify-audio test tooling
long CompareWithReference(const std::shared_ptr<const std::vector<uint8_t>> &file, int rate, bool loop,
                          size_t id, double seconds) {
    MtxsHeader mh;
    const bool has_header = ParseMtxsHeader(file->data(), file->size(), &mh);
    const size_t skip = has_header ? kMtxsHeaderSize : 0;
    int channels = 0, src_rate = 0;
    short *pcm = nullptr;
    const int total = stb_vorbis_decode_memory(file->data() + skip, static_cast<int>(file->size() - skip), &channels,
                                               &src_rate, &pcm);
    if (total <= 0 || !pcm) return -1;
    std::unique_ptr<short, void (*)(void *)> hold(pcm, std::free);
    if (src_rate != rate) return -1;
    auto frame = [&](long i, int c) -> int { return pcm[static_cast<size_t>(i) * channels + (channels == 1 ? 0 : c)]; };
    const uint32_t ls = has_header && mh.loop_end > mh.loop_start ? mh.loop_start : 0;
    const uint32_t le = has_header && mh.loop_end > mh.loop_start ? std::min<uint32_t>(mh.loop_end, total)
                                                                  : static_cast<uint32_t>(total);
    const int n = static_cast<int>(seconds * rate);
    long bad = 0;
    // Two windows: from the start, and from 5 s before the loop end.
    const uint32_t starts[2] = {0, le > static_cast<uint32_t>(5 * rate) ? le - static_cast<uint32_t>(5 * rate) : 0};
    for (int w = 0; w < (loop ? 2 : 1); ++w) {
        std::string why;
        auto v = OpenVoice(file, rate, loop, 1.f, &why);
        if (!v) return -1;
        if (w == 1 && !v->SeekTo(starts[1])) return -1;
        if (w == 1) {  // re-prime cur/nxt as OpenVoice does
            v->Advance();
            v->cur[0] = v->nxt[0];
            v->cur[1] = v->nxt[1];
        }
        std::vector<int32_t> acc(static_cast<size_t>(n) * 2, 0);
        v->MixInto(acc.data(), n);
        // OpenVoice primes cur = nxt = the first frame, so output frame i
        // (i >= 1) is source frame i - 1.
        long src = starts[w];
        for (int i = 1; i < n; ++i) {
            if (loop && src >= static_cast<long>(le)) src = ls;
            if (!loop && src >= total) break;
            for (int c = 0; c < 2; ++c) {
                if (std::abs(acc[static_cast<size_t>(i) * 2 + c] - frame(src, c)) > 1) {
                    if (!bad)
                        std::printf("audio verify: bgm %zu: frame %ld (window %d, output %d) is %d, decoder says %d\n",
                                    id, src, w, i, acc[static_cast<size_t>(i) * 2 + c], frame(src, c));
                    ++bad;
                    break;
                }
            }
            ++src;
        }
    }
    return bad;
}

}  // namespace

// PARITY: ENHANCEMENT --verify-audio test tooling
int SoundSystem::VerifyBgmLoops(double seconds) {
    int failures = 0, checked = 0, loops = 0;
    double worst_all = 0.0;
    int exact = 0;
    for (size_t id = 1; id < ctl_.bgm_loop.size(); ++id) {
        const std::string name = "snd0_" + std::to_string(id) + ".dat";
        if (!obb_ || !obb_->Find(name)) continue;
        const bool loop = ctl_.bgm_loop[id] != 0;
        std::string why;
        auto v = OpenVoice(LoadObb(name), rate_, loop, kHeadroom, &why);
        ++checked;
        if (!v) {
            std::printf("audio verify: bgm %zu: %s\n", id, why.c_str());
            ++failures;
            continue;
        }
        const long bad = CompareWithReference(LoadObb(name), rate_, loop, id, 10.0);
        if (bad > 0) {
            std::printf("audio verify: bgm %zu: %ld frames differ from the reference decode\n", id, bad);
            ++failures;
        } else if (bad == 0) {
            ++exact;
        } else {
            std::printf("audio verify: bgm %zu: not compared (stream rate differs from %d Hz)\n", id, rate_);
        }
        const uint32_t total = static_cast<uint32_t>(stb_vorbis_stream_length_in_samples(v->vorbis));
        const uint32_t end = v->loop_end > v->loop_start ? std::min(v->loop_end, total) : total;
        const uint32_t start = end > static_cast<uint32_t>(v->src_rate) ? end - static_cast<uint32_t>(v->src_rate) : 0;
        if (!v->SeekTo(start)) {
            std::printf("audio verify: bgm %zu: seek to %u failed\n", id, start);
            ++failures;
            continue;
        }
        const int frames = static_cast<int>(seconds * rate_);
        std::vector<int32_t> acc(static_cast<size_t>(frames) * 2, 0);
        // Mix in device-callback sized chunks and time each one: a chunk that
        // takes longer than its own playback time is an audible stutter.
        double worst_ms = 0.0;
        for (int at = 0; at < frames; at += kCallbackFrames) {
            const int n = std::min(kCallbackFrames, frames - at);
            const auto t0 = std::chrono::steady_clock::now();
            v->MixInto(acc.data() + static_cast<size_t>(at) * 2, n);
            worst_ms = std::max(worst_ms, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
        }
        const double budget_ms = 1000.0 * kCallbackFrames / rate_;
        if (worst_ms > 0.5 * budget_ms || v->seek_fallbacks)
            std::printf("audio verify: bgm %zu slowest %d-frame mix %.2f ms (budget %.2f ms), %d seek fallbacks\n", id,
                        kCallbackFrames, worst_ms, budget_ms, v->seek_fallbacks);
        worst_all = std::max(worst_all, worst_ms);
        // Energy in the part after the wrap point (the last half second).
        int64_t energy = 0;
        for (size_t i = acc.size() - static_cast<size_t>(rate_); i < acc.size(); ++i) energy += acc[i] < 0 ? -acc[i] : acc[i];
        if (loop) {
            ++loops;
            if (v->done || energy == 0) {
                std::printf("audio verify: bgm %zu loop %u..%u (stream %u): %s after the loop point\n", id,
                            v->loop_start, v->loop_end, total, v->done ? "ended" : "silent");
                ++failures;
            }
        }
    }
    std::printf("audio verify: %d BGM checked, %d looping, %d failures, %d sample-exact vs the reference decode, "
                "slowest callback-sized mix %.2f ms\n",
                checked, loops, failures, exact, worst_all);
    return failures;
}

// PARITY: ENHANCEMENT --audio-selftest test tooling (B3's follow-up, M148): the backend against the verified commands, by the mixed samples.
int SoundSystem::SelfTest() {
    if (!inited_ || !null_) {
        std::printf("audio selftest: needs the null device\n");
        return 1;
    }
    measure_ = true;
    int failures = 0;
    std::array<int, snd::kChannels> pk{};
    const auto read = [&]() {
        platform::AudioLock();
        pk = ch_peak_;
        ch_peak_.fill(0);
        platform::AudioUnlock();
    };
    const auto tick = [&](int n) {
        for (int i = 0; i < n; ++i) {
            Sync();
            Pump(1.0 / 30.0);
        }
    };
    const auto pos = [&]() -> long { return voices_[0] ? static_cast<long>(voices_[0]->pos) : -1; };
    const auto gain = [&]() -> double { return voices_[0] && !voices_[0]->done ? static_cast<double>(voices_[0]->gain) : 0.0; };
    const auto step = [&](const char *what, bool ok, const std::string &detail) {
        std::printf("audio selftest: %-36s %s (%s)\n", what, ok ? "ok  " : "FAIL", detail.c_str());
        if (!ok) ++failures;
    };
    const auto str = [](long a, long b) { return std::to_string(a) + " -> " + std::to_string(b); };

    // 1. A tune starts: channel 0 sounds and moves on.
    ReserveBgm(18);
    read();
    long p0 = pos();
    tick(30);
    read();
    step("start (bgm 18)", pk[0] > 0 && pos() > p0 && player_[0].name == "snd0_18.dat",
         player_[0].name + ", peak " + std::to_string(pk[0]) + ", pos " + str(p0, pos()));
    // 2. MtxSoundManager::Suspend: every playing player paused -- silence, the position held.
    // (the app's pause: the game's ticks stand still, only the mixer runs)
    // (SoundCtrlClass::Suspend's body when GameClass+0x17520 is set; the port never sets it: the app's pause is not live, FUNCTION_MAP M107)
    snd::ManagerSuspend(ctl_, *this);
    p0 = pos();
    read();
    for (int i = 0; i < 15; ++i) Pump(1.0 / 30.0);
    read();
    step("pause (MtxSoundManager::Suspend)", pk[0] == 0 && pos() == p0 && player_[0].state == snd::kPaused,
         "peak " + std::to_string(pk[0]) + ", pos " + str(p0, pos()));
    // 3. MtxSoundManager::Resume: on from the held position.
    snd::ManagerResume(ctl_, *this);
    tick(15);
    read();
    step("resume (MtxSoundManager::Resume)", pk[0] > 0 && pos() > p0 && player_[0].state == snd::kPlaying,
         "peak " + std::to_string(pk[0]) + ", pos " + str(p0, pos()));
    // 4. BGMFadeSet out over 30 ticks: the gain never rises, then the channel stops and is silent.
    FadeBgm(0, 30);
    double g0 = gain(), gl = g0;
    bool down = true;
    for (int i = 0; i < 45; ++i) {
        tick(1);
        const double g = gain();
        down = down && g <= gl + 1e-6;
        gl = g;
    }
    read();
    tick(5);
    read();
    step("fade out (BGMFadeSet 0, 30)", down && g0 > 0.0 && !IsPlayBgm() && pk[0] == 0,
         "gain " + std::to_string(g0) + " -> " + std::to_string(gl) + ", then peak " + std::to_string(pk[0]));
    // 5. A tune faded in: the gain never falls and ends above its start; it sounds.
    // (a tune's start clears the fade: the fade in is set once the tune runs, as event opcode 0x34 after a tune's opcode)
    ReserveBgm(18, true);
    tick(1);
    FadeBgm(1, 30);
    tick(1);
    g0 = gl = gain();
    bool up = true;
    for (int i = 0; i < 40; ++i) {
        tick(1);
        const double g = gain();
        up = up && g + 1e-6 >= gl;
        gl = g;
    }
    read();
    step("fade in (BGMFadeSet 1, 30)", up && gl > g0 && pk[0] > 0,
         "gain " + std::to_string(g0) + " -> " + std::to_string(gl) + ", peak " + std::to_string(pk[0]));
    // 6. A jingle takes the tune's channel: it alone sounds, to its end; then the channel is silent.
    ReserveJingle(3);
    tick(10);
    read();
    const bool jingle = player_[0].name == "snd1_3.dat" && pk[0] > 0;
    int n = 0;
    while (IsPlayTrack(0) && n < 900) tick(1), ++n;
    tick(2);
    read();
    tick(10);
    read();
    step("jingle (snd1_3) to its end", jingle && n < 900 && pk[0] == 0,
         player_[0].name + ", " + std::to_string(n + 10) + " ticks, then peak " + std::to_string(pk[0]));
    // 7. Stop: silence from the next tick on.
    ReserveBgm(18, true);
    tick(30);
    Stop(0, false);
    tick(2);
    read();
    tick(10);
    read();
    step("stop", pk[0] == 0 && !IsPlayBgm(), "peak " + std::to_string(pk[0]));
    // 8. A one-shot SE on channel 1 sounds, then runs out.
    ReserveSe(1);
    tick(10);
    read();
    const int se = pk[1];
    n = 0;
    while (IsPlayTrack(1) && n < 300) tick(1), ++n;
    tick(2);
    read();
    tick(10);
    read();
    step("se 1 (one-shot)", se > 0 && n < 300 && pk[1] == 0, "peak " + std::to_string(se) + ", then " + std::to_string(pk[1]));
    std::printf("audio selftest: %d failure(s)\n", failures);
    return failures;
}

void SoundSystem::MixThunk(void *user, int16_t *out, int frames) { static_cast<SoundSystem *>(user)->Mix(out, frames); }

void SoundSystem::Mix(int16_t *out, int frames) {
    if (frames <= 0) return;
    acc_.assign(static_cast<size_t>(frames) * 2, 0);
    for (size_t k = 0; k < voices_.size(); ++k) {
        Voice *v = voices_[k].get();
        if (!v || !v->running || v->done || v->mute) continue;
        // (tools/playthrough.py's long silent runs: a tune that loops never ends, so nothing in the game waits for it -- not decoded. The one-shots are:
        // the scripts wait for their ends)
        static const bool no_loops = std::getenv("FFD_AUDIO_NO_LOOPS") != nullptr;
        if (no_loops && null_ && !measure_ && v->loop) continue;
        if (!measure_ || k >= snd::kChannels) {
            v->MixInto(acc_.data(), frames);
            RanOut(k, v);
            continue;
        }
        // (FFD_AUDIO_TRACE / --audio-selftest: the channel's own samples, then into the mix)
        one_.assign(acc_.size(), 0);
        v->MixInto(one_.data(), frames);
        int pk = ch_peak_[k];
        for (size_t i = 0; i < one_.size(); ++i) {
            acc_[i] += one_[i];
            pk = std::max(pk, one_[i] < 0 ? -one_[i] : one_[i]);
        }
        ch_peak_[k] = pk;
        RanOut(k, v);
    }
    if (!tail_.empty()) {  // (T156)
        const size_t m = std::min(tail_.size(), acc_.size());
        for (size_t i = 0; i < m; ++i) acc_[i] += tail_[i];
        tail_.erase(tail_.begin(), tail_.begin() + static_cast<std::ptrdiff_t>(m));
    }
    int peak = peak_.load(std::memory_order_relaxed);
    for (size_t i = 0; i < acc_.size(); ++i) {
        const int32_t s = std::clamp<int32_t>(acc_[i], -32768, 32767);
        out[i] = static_cast<int16_t>(s);
        peak = std::max(peak, s < 0 ? -s : s);
    }
    if (raw_) std::fwrite(out, 4, static_cast<size_t>(frames), raw_);
    peak_.store(peak, std::memory_order_relaxed);
    mixed_frames_.fetch_add(static_cast<uint64_t>(frames), std::memory_order_relaxed);
}

// T156: a one-shot whose data ended inside this mix: its last frame goes to 0 over the same ramp.
// PARITY: ENHANCEMENT
void SoundSystem::RanOut(size_t slot, Voice *v) {
    if (!v->done || (v->last[0] == 0 && v->last[1] == 0)) return;
    if (stops_)
        std::fprintf(stops_, "%llu %zu end %d %d\n",
                     static_cast<unsigned long long>(mixed_frames_.load(std::memory_order_relaxed)) + static_cast<unsigned long long>(v->end_at),
                     slot, v->last[0], v->last[1]);
    if (DeclickOn()) AddTail({}, 0, v->last, v->end_at);
}

void SoundSystem::Pump(double seconds) {
    if (!inited_ || !null_ || !(seconds > 0.0)) return;
    pump_accum_ += seconds * rate_;
    const int frames = static_cast<int>(pump_accum_);
    if (frames <= 0) return;
    pump_accum_ -= frames;
    pump_buf_.resize(static_cast<size_t>(frames) * 2);
    Mix(pump_buf_.data(), frames);
}

}  // namespace ffd::audio
