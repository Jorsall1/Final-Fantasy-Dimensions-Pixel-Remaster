// sound_ctrl.cpp -- see sound_ctrl.h (Milestone 107).
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: VERIFIED the helpers; emu_sound
#include "audio/sound_ctrl.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace ffd::audio::snd {

bool g_canary = false;

namespace {

Source &Src(State &s, int32_t i) { return s.src[static_cast<size_t>(i)]; }
const Source &Src(const State &s, int32_t i) { return s.src[static_cast<size_t>(i)]; }
int32_t Count(const State &s) { return static_cast<int32_t>(s.src.size()); }

// fcvtzs (saturating).
int32_t FToI(float v) {
    if (std::isnan(v)) return 0;
    if (v >= 2147483648.f) return std::numeric_limits<int32_t>::max();
    if (v <= -2147483648.f) return std::numeric_limits<int32_t>::min();
    return static_cast<int32_t>(v);
}

// The player object goes, the list with it (the head of Release / SetBufferList / Play).
void Drop(State &s, Host &h, int32_t i) {
    Source &q = Src(s, i);
    if (q.player) h.DestroyPlayer(i);
    q.player = q.play_itf = false;  // (+0x48, the volume interface, stays)
    q.list = false;
    q.buf.clear();
    q.playing = 0;
}

// The shared body of Stop / RePlay / StopAllSound / Play: with a player and a list, stop unless it is stopped.
bool StopPlayer(State &s, Host &h, int32_t i) {
    int32_t st = 0;
    if (!h.GetPlayState(i, &st)) return false;
    if (st != kStopped && !h.SetPlayState(i, kStopped)) return false;
    Src(s, i).playing = 0;
    Src(s, i).started = 0;
    return true;
}

uint8_t *Byte(State &s, size_t o) { return &s.w[o]; }

// The fade step (BGMFadeFunc; Update has it inline): true when the fade is over or none runs.
bool FadeStep(State &s, Host &h) {
    const int32_t mode = s.I32(0x68);
    if (mode == -1) return false;
    const int32_t n = static_cast<int32_t>(static_cast<uint32_t>(s.I32(0x6c)) + 1u);
    s.Set32(0x6c, n);
    const int32_t len = s.I32(0x70);
    float num;
    if (mode == 1) {
        if (n >= len) {
            s.Set32(0x68, -1);
            return true;
        }
        num = static_cast<float>(n);
    } else {
        const int32_t left = static_cast<int32_t>(static_cast<uint32_t>(len) - static_cast<uint32_t>(n));
        if (static_cast<int64_t>(len) - n <= 0) {
            if (mode == 0) {
                s.Set32(0x10, 0);
                *Byte(s, 0) = 1;
                s.Set32(4, -1);
            }
            s.Set32(0x68, -1);
            return true;
        }
        num = static_cast<float>(left);
    }
    const float v = num / static_cast<float>(len) * static_cast<float>(s.I32(0x44)) / 100.f;
    SetVolume(s, h, 0, v);
    return false;
}

void ChannelVolume(State &s, Host &h, int32_t ch, int32_t v) {
    s.Set32(0x44 + 4 * static_cast<size_t>(ch), v);
    SetVolume(s, h, ch, static_cast<float>(v) / 100.f);
}

std::string FileName(const char *head, int32_t kind, int32_t id) {  // "snd%d_%d.dat" @ 0x71dcd, "sndc%d_%d.dat" @ 0x70143
    return head + std::to_string(kind) + "_" + std::to_string(id) + ".dat";
}

// The u16 BE count, then one byte per id: != 0.
void Flags(const std::vector<uint8_t> &raw, std::vector<uint8_t> *out) {
    const size_t n = raw.size() >= 2 ? static_cast<size_t>(raw[0] << 8 | raw[1]) : 0;
    out->assign(n, 0);
    for (size_t i = 0; i < n; ++i) (*out)[i] = raw[2 + i] != 0;
}

}  // namespace

// PARITY: VERIFIED MtxSoundSource::IsSetBuffer @ 0x378a58..0x378ab0 (emu_sound)
bool IsSetBuffer(const State &s, int32_t src, int32_t buf) {
    const auto &b = Src(s, src).buf;
    return std::find(b.begin(), b.end(), buf) != b.end();
}

// PARITY: VERIFIED MtxSoundSource::Initialize @ 0x378f64..0x378f88 (emu_sound)
void SourceInitialize(State &s, int32_t src) {
    // (+0x58 stays: the q0 stores end at +0x52)
    const int64_t upd = Src(s, src).updated;
    Src(s, src) = Source{};
    Src(s, src).updated = upd;
}

// PARITY: VERIFIED MtxSoundSource::Create @ 0x378f88..0x378f98 (emu_sound)
bool SourceCreate(const State &s, int32_t src) { return Src(s, src).player; }

// PARITY: VERIFIED MtxSoundSource::Release @ 0x378f98..0x378ffc (emu_sound)
void SourceRelease(State &s, Host &h, int32_t src) { Drop(s, h, src); }

// PARITY: VERIFIED MtxSoundSource::SetBuffer @ 0x378ab0..0x378b64 (emu_sound)
void SetBuffer(State &s, Host &h, int32_t src, int32_t buf) {
    if (buf >= 0) h.SetBufferList(src, {buf});
    else Drop(s, h, src);
}

// PARITY: VERIFIED MtxSoundSource::IsPlay @ 0x378ed0..0x378f64 (emu_sound)
bool IsPlay(const State &s, Host &h, int32_t src) {
    const Source &q = Src(s, src);
    if (!q.player || !q.play_itf || !q.list) return false;
    int32_t st = 0;
    return h.GetPlayState(src, &st) && st == kPlaying;
}

// PARITY: VERIFIED MtxSoundSource::Play @ 0x3793e8..0x3794e8 (emu_sound): five tries, the volume set before each
bool SourcePlay(State &s, Host &h, int32_t src) {
    Source &q = Src(s, src);
    if (!q.player || !q.list) return false;
    for (int k = 0; k < 5; ++k) {
        SetVolume(s, h, src, q.volume);
        if (h.SetPlayState(src, kPlaying)) {
            q.playing = 1;
            q.started = h.Now();
            return true;
        }
    }
    return false;
}

// The millibel value inside MtxSoundSource::SetVolume @ 0x379510..0x379570: -1000 ln 2 / ln(1 / (1 - v)), v in 0.01..1.
// 1.0 -> 0, 0.5 -> -1000 (a third of the amplitude), 0.01 -> muted.
int32_t VolumeLevel(float v) {
    const float m = 0.01f > v ? 0.01f : v;      // MATH_MAXF(0.01, v)
    const float n = 1.f < m ? 1.f : m;                            // MATH_MINF(1, ..)
    const float l = static_cast<float>(std::log(static_cast<double>(1.f / (1.f - n))));
    float ln2;
    const uint32_t bits = 0x3f317218u;
    std::memcpy(&ln2, &bits, 4);
    return std::min(std::max(-0x7fff, FToI(ln2 / l * -1000.f)), 0x7ffe);
}

// PARITY: VERIFIED MtxSoundSource::SetVolume @ 0x3794e8..0x3795a8 (emu_sound)
void SetVolume(State &s, Host &h, int32_t src, float v) {
    Source &q = Src(s, src);
    q.volume = v;
    if (!q.player || !q.volume_itf) return;
    h.SetVolumeLevel(src, VolumeLevel(v));
    h.SetMute(src, false);
}

// PARITY: VERIFIED MtxSoundSource::Stop @ 0x3795a8..0x379650 (emu_sound)
bool SourceStop(State &s, Host &h, int32_t src) {
    const Source &q = Src(s, src);
    if (!q.player || !q.list) return true;
    return StopPlayer(s, h, src);
}

// PARITY: VERIFIED MtxSoundSource::SetLoop @ 0x379650..0x379658 (emu_sound)
void SetLoop(State &s, int32_t src, bool on) { Src(s, src).loop = on; }

// PARITY: VERIFIED MtxSoundSource::Suspend @ 0x379658..0x37970c (emu_sound)
void SourceSuspend(State &s, Host &h, int32_t src) {
    Source &q = Src(s, src);
    int32_t st = 0;
    if (!q.player || !q.play_itf || !q.list) return;
    if (!h.GetPlayState(src, &st) || st != kPlaying) return;
    if (!h.GetPlayState(src, &st) || !h.SetPlayState(src, kPaused)) return;
    q.suspended = 1;
}

// PARITY: VERIFIED MtxSoundSource::Resume @ 0x37970c..0x379794 (emu_sound)
void SourceResume(State &s, Host &h, int32_t src) {
    Source &q = Src(s, src);
    if (q.player && q.suspended) {
        int32_t st = 0;
        if (!h.GetPlayState(src, &st) || !h.SetPlayState(src, kPlaying)) return;
    }
    q.suspended = 0;
}

// PARITY: VERIFIED MtxSoundSource::GetPlaySampleOffset @ 0x379794..0x37979c (emu_sound)
int32_t GetPlaySampleOffset() { return 0; }
// PARITY: VERIFIED MtxSoundSource::GetPlayByteOffset @ 0x37979c..0x3797a4 (emu_sound)
int32_t GetPlayByteOffset() { return 0; }

// PARITY: VERIFIED MtxSoundBuffer::IsPlaying @ 0x378dfc..0x378ed0 (emu_sound)
bool IsPlaying(const State &s, Host &h, const Buffer &b, int32_t id) {
    if (!b.type || b.owner < 0) return false;
    const Source &q = Src(s, b.owner);
    if (!IsSetBuffer(s, b.owner, id) || !q.player || !q.play_itf) return false;
    int32_t st = 0;
    return h.GetPlayState(b.owner, &st) && st == kPlaying;
}

// PARITY: VERIFIED MtxSoundBuffer::GetPlayTime @ 0x378dc4..0x378dfc (emu_sound)
float GetPlayTime(const Buffer &b) {
    if (!b.frames) return 0.f;
    return static_cast<float>(b.frames) / static_cast<float>(b.rate) / static_cast<float>(b.ch) / static_cast<float>(b.bits);
}

// PARITY: VERIFIED MtxSoundManager::Suspend @ 0x379b28..0x379c3c (emu_sound)
void ManagerSuspend(State &s, Host &h) {
    for (int32_t i = 0; i < Count(s); ++i) SourceSuspend(s, h, i);
    s.m20 = 0;
    s.m21 = 1;
}

// PARITY: VERIFIED MtxSoundManager::Resume @ 0x379c3c..0x379d18 (emu_sound)
void ManagerResume(State &s, Host &h) {
    for (int32_t i = 0; i < Count(s); ++i) SourceResume(s, h, i);
    s.m20 = 1;
    s.m21 = 0;
}

// PARITY: VERIFIED MtxSoundManager::PlaySource @ 0x379ef4..0x37a04c (emu_sound): fill the queue (up to 3 chunks), start
bool PlaySource(State &s, Host &h, int32_t src) {
    if (src < 0 || Count(s) <= src) return false;
    Source &q = Src(s, src);
    if (!q.player || !q.list) return false;
    uint32_t n = 0;
    for (const int32_t b : q.buf) n += static_cast<uint32_t>(s.Buf(b).chunks);
    for (int32_t k = std::min(static_cast<int32_t>(n), 3); k >= 1; --k) {
        q.updated = 0;
        h.UpdateSource(src, false);
    }
    return SourcePlay(s, h, src);
}

// PARITY: VERIFIED MtxSoundManager::Play(int, MtxSoundBuffer*, bool, MtxSoundBuffer*) @ 0x379d18..0x379ef4 (emu_sound):
// the source starts anew with the buffer (the intro buffer first) and keeps its volume
bool ManagerPlay(State &s, Host &h, int32_t src, int32_t buf, bool loop, int32_t intro) {
    if (src < 0 || buf < 0 || Count(s) <= src) return false;
    Source &q = Src(s, src);
    const float v = q.volume;
    if (q.player && q.list) StopPlayer(s, h, src);
    Drop(s, h, src);
    if (intro >= 0) h.SetBufferList(src, {intro, buf});
    else h.SetBufferList(src, {buf});
    SetVolume(s, h, src, v);
    q.loop = loop;
    return PlaySource(s, h, src);
}

// PARITY: VERIFIED MtxSoundManager::Play(int, int, bool, int) @ 0x37a04c..0x37a09c (emu_sound)
bool ManagerPlayIndex(State &s, Host &h, int32_t src, int32_t buf, bool loop, int32_t intro) {
    const int32_t n = static_cast<int32_t>(s.buf.size());
    if (src < 0 || buf < 0 || Count(s) <= src || n <= buf) return false;
    return ManagerPlay(s, h, src, buf, loop, n > intro && intro > -1 ? intro : -1);
}

// PARITY: VERIFIED MtxSoundManager::RePlay @ 0x37a09c..0x37a188 (emu_sound)
void RePlay(State &s, Host &h, int32_t src) {
    if (src < 0 || Count(s) <= src) return;
    const Source &q = Src(s, src);
    if (q.player && q.list) StopPlayer(s, h, src);
    PlaySource(s, h, src);
}

// PARITY: VERIFIED MtxSoundManager::StopAllSound @ 0x37a188..0x37a270 (emu_sound)
void StopAllSound(State &s, Host &h) {
    for (int32_t i = 0; i < Count(s); ++i)
        if (Src(s, i).player && Src(s, i).list) StopPlayer(s, h, i);
}

// PARITY: VERIFIED MtxSoundManager::Update @ 0x37a8fc..0x37a948 (emu_sound)
void ManagerUpdate(State &s, Host &h) {
    for (int32_t i = 0; i < Count(s); ++i) h.UpdateSource(i, true);
}

// PARITY: VERIFIED MtxSoundManager::LoadSoundData(char const*, int, SoundBufferType, int, MtxFileManager*) @ 0x37aa18..0x37aaf4 (emu_sound): a file already there is kept
bool ManagerLoad(State &s, Host &h, const std::string &name, int32_t buf, int32_t type, int32_t cap) {
    const Buffer &b = s.Buf(buf);
    if (b.type && !b.name.empty() && b.name == name) return true;
    h.ReleaseBuffer(buf);
    return h.LoadBuffer(buf, name, type, cap);
}

// PARITY: VERIFIED MtxSoundManager::LoadSoundData(char const*, int, int, MtxFileManager*) @ 0x37a948..0x37aa18 (emu_sound)
bool ManagerLoad(State &s, Host &h, const std::string &name, int32_t buf, int32_t cap) {
    return ManagerLoad(s, h, name, buf, 0, cap);
}

// PARITY: VERIFIED MtxSoundManager::UnloadSoundData @ 0x37aba4..0x37abb4 (emu_sound)
void Unload(Host &h, int32_t buf) { h.ReleaseBuffer(buf); }

// PARITY: VERIFIED MtxSoundDataManager::Initialize @ 0x37b0b8..0x37b0c8 (emu_sound)
void CacheInitialize(State &s) {
    s.cache.clear();
    s.cache_id.clear();
    s.cache_use.clear();
}

// PARITY: VERIFIED MtxSoundDataManager::Release @ 0x37b150..0x37b1d8 (emu_sound; Finalize @ 0x37b0c8..0x37b150 the same): the count word stays
void CacheRelease(State &s, Host &h) {
    for (size_t i = 0; i < s.cache.size(); ++i) h.ReleaseBuffer(kCacheBase + static_cast<int32_t>(i));
    s.cache.clear();
    s.cache_id.clear();
    s.cache_use.clear();
}

// PARITY: VERIFIED MtxSoundDataManager::Create @ 0x37b1d8..0x37b2a4 (emu_sound)
bool CacheCreate(State &s, int32_t n) {
    if (n < 0) return false;
    s.cache.assign(static_cast<size_t>(n), Buffer{});
    s.cache_id.assign(static_cast<size_t>(n), -1);
    s.cache_use.assign(static_cast<size_t>(n), 0);
    return true;
}

// PARITY: VERIFIED MtxSoundDataManager::CalcIndex @ 0x37b4e8..0x37b520 (emu_sound)
int32_t CalcIndex(const State &s, int32_t id) {
    const auto it = std::find(s.cache_id.begin(), s.cache_id.end(), id);
    return it == s.cache_id.end() ? -1 : static_cast<int32_t>(it - s.cache_id.begin());
}

// PARITY: VERIFIED MtxSoundDataManager::CalcFreeIndex @ 0x37b520..0x37b5b8 (emu_sound): the least used slot not playing
int32_t CalcFreeIndex(const State &s, Host &h) {
    int32_t best = -1, use = 0x7fffffff;
    for (size_t i = 0; i < s.cache.size(); ++i) {
        if (s.cache_use[i] >= use) continue;
        if (IsPlaying(s, h, s.cache[i], kCacheBase + static_cast<int32_t>(i))) continue;
        best = static_cast<int32_t>(i);
        use = s.cache_use[i];
    }
    return best;
}

// PARITY: VERIFIED MtxSoundDataManager::LoadSoundData @ 0x37b2a4..0x37b4e8 (emu_sound): a hit counts up; else the least used
// slot (its sources drop it when it is a whole-file buffer)
bool CacheLoad(State &s, Host &h, const std::string &name, int32_t id, int32_t cap, bool with_manager) {
    if (s.cache.empty()) return false;
    const int32_t hit = CalcIndex(s, id);
    if (hit >= 0 && s.cache[static_cast<size_t>(hit)].type == 1) {
        int32_t &u = s.cache_use[static_cast<size_t>(hit)];
        u = static_cast<int32_t>(static_cast<uint32_t>(u) + 1u);
        return true;
    }
    const int32_t at = CalcFreeIndex(s, h);
    if (at < 0) return false;
    const size_t i = static_cast<size_t>(at);
    const int32_t bid = kCacheBase + at;
    const bool same = s.cache[i].type && !s.cache[i].name.empty() && s.cache[i].name == name;
    if (!same) {
        if (s.cache[i].type == 1 && with_manager)
            for (int32_t k = 0; k < Count(s); ++k)
                if (IsSetBuffer(s, k, bid)) SetBuffer(s, h, k, -1);
        h.ReleaseBuffer(bid);
        h.InitBuffer(bid);
        if (!h.LoadBuffer(bid, name, 0, cap)) return false;
    }
    s.cache_id[i] = id;
    s.cache_use[i] = 1;
    return true;
}

// PARITY: VERIFIED MtxSoundDataManager::GetSoundData @ 0x37b5b8..0x37b604 (emu_sound)
int32_t GetSoundData(const State &s, int32_t id) {
    const int32_t i = CalcIndex(s, id);
    return i < 0 ? -1 : kCacheBase + i;
}

// PARITY: VERIFIED SoundCtrlClass::Init @ 0x419b8c..0x419c0c (emu_sound)
void Init(State &s) {
    for (size_t i = 0; i < 3; ++i) {
        s.w[i] = s.w[0x1c + i] = s.w[0x1f + i] = s.w[0x3c + i] = s.w[0x3f + i] = s.w[0x74 + i] = 0;
        s.Set32(4 + 4 * i, -1);
        s.Set32(0x10 + 4 * i, -1);
        s.Set32(0x24 + 4 * i, -1);
        s.Set32(0x30 + 4 * i, -1);
        s.Set32(0x44 + 4 * i, 100);
        s.Set32(0x78 + 4 * i, 0);
    }
    s.Set32(0x50, -1);
    s.Set32(0x54, 0);
    s.Set32(0x58, 0);
    s.Set32(0x68, -1);
    s.Set32(0x6c, 0);
    s.Set32(0x70, 0);
    s.w[0x84] = s.w[0xb0] = s.w[0xc8] = s.w[0xc9] = 0;
    std::fill(s.w.begin() + 0xb8, s.w.begin() + 0xc8, static_cast<uint8_t>(0));
}

// PARITY: VERIFIED SoundCtrlClass::release @ 0x419c0c..0x419c38 (emu_sound)
void Release(State &s) { s.se_loop.clear(); }

// PARITY: VERIFIED SoundCtrlClass::ReadResourceSound @ 0x419c38..0x419f3c (emu_sound): bgm_loop.dat and se_setting.dat
bool ReadResourceSound(State &s, Host &h) {
    s.se_loop.clear();
    std::vector<uint8_t> raw;
    if (h.LoadFlagTable("bgm_loop.dat", &raw)) Flags(raw, &s.bgm_loop);
    if (h.LoadFlagTable("se_setting.dat", &raw)) Flags(raw, &s.se_loop);
    return true;
}

// PARITY: VERIFIED SoundCtrlClass::Suspend @ 0x419f3c..0x419f78 (emu_sound)
void Suspend(State &s, Host &h) {
    if (s.inited) ManagerSuspend(s, h);
}

// PARITY: VERIFIED SoundCtrlClass::EndUpdateThread @ 0x419f78..0x419f7c (emu_sound)
void EndUpdateThread() {}

// PARITY: VERIFIED SoundCtrlClass::Resume @ 0x419f7c..0x419fb8 (emu_sound)
void Resume(State &s, Host &h) {
    if (s.inited) ManagerResume(s, h);
}

// PARITY: VERIFIED SoundCtrlClass::StartUpdateThread @ 0x419fb8..0x419fc0 (emu_sound)
bool StartUpdateThread() { return true; }

// PARITY: VERIFIED SoundCtrlClass::BGMFadeInit @ 0x419fc0..0x419fcc (emu_sound)
void BGMFadeInit(State &s) { s.Set32(0x68, -1); }

// PARITY: VERIFIED SoundCtrlClass::BGMFadeSet @ 0x419fcc..0x419fe0 (emu_sound)
void BGMFadeSet(State &s, int32_t mode, int32_t ticks) {
    s.Set32(0x68, mode);
    s.Set32(0x6c, 0);
    if (ticks != -1) s.Set32(0x70, ticks);
}

// PARITY: VERIFIED SoundCtrlClass::BGMFadeFunc @ 0x419fe0..0x41a0a8 (emu_sound): mode 1 in, 0 out and stop, others out
bool BGMFadeFunc(State &s, Host &h) { return FadeStep(s, h); }

// PARITY: VERIFIED SoundCtrlClass::Stop @ 0x41a0a8..0x41a0d4 (emu_sound)
void Stop(State &s, int32_t ch, bool forget) {
    const size_t c = static_cast<size_t>(ch);
    s.w[c] = 1;
    s.Set32(4 + 4 * c, -1);
    s.Set32(0x10 + 4 * c, 0);
    if (ch == 0 && forget) s.Set32(0x54, 0);
}

// PARITY: VERIFIED SoundCtrlClass::ResetBGMVolume @ 0x41a0d4..0x41a0d8 (emu_sound)
void ResetBGMVolume() {}

// PARITY: VERIFIED SoundCtrlClass::SyncUpdate @ 0x41a0d8..0x41a190 (emu_sound): the requests move to the update's copy; a
// reserved tune other than the running one plays; with no tune wanted but the source still sounding, stop again next time
void SyncUpdate(State &s, Host &h) {
    if (!s.w[0x84]) {
        const int32_t kind = s.I32(4);
        int32_t id = s.I32(0x10);
        if (kind == 0 && s.I32(0x54) != id) s.w[0] = 1;
        s.Set32(0x24, kind);
        s.w[0x1f] = s.w[0];
        s.w[0] = 0;
        s.Set32(0x30, id);
        s.w[0x3c] = s.w[0x1c];
        if (id == 0 && IsPlay(s, h, 0)) s.w[0] = 1;
        for (size_t c = 1; c < 3; ++c) {
            s.w[0x1f + c] = s.w[c];
            s.w[c] = 0;
            s.w[0x3c + c] = s.w[0x1c + c];
            s.Set32(0x24 + 4 * c, s.I32(4 + 4 * c));
            s.Set32(0x30 + 4 * c, s.I32(0x10 + 4 * c));
        }
        s.w[0x84] = 1;
    }
    Update(s, h);
}

// PARITY: VERIFIED SoundCtrlClass::Update @ 0x41a190..0x41a3ac (emu_sound; SoundUpdateObject::Run @ 0x41aa5c..0x41aa6c calls
// it): the copied requests play, the sources stream, the late volume (+0x50) and the fade step
void Update(State &s, Host &h) {
    if (s.w[0xc8]) return;
    s.w[0xc9] = 1;
    for (int32_t ch = 0; ch < 3; ++ch) {
        if (s.w[0x84]) UpdateChannel(s, h, ch, true);
        h.UpdateSource(ch, true);
    }
    s.w[0x84] = 0;
    const int32_t v = s.I32(0x50);
    if (v != -1) {
        ChannelVolume(s, h, 0, v);
        s.Set32(0x50, -1);
    }
    FadeStep(s, h);
    s.w[0xc9] = 0;
}

// PARITY: VERIFIED SoundCtrlClass::UpdateChannel @ 0x41a3ac..0x41a45c (emu_sound): a failed request is tried again
bool UpdateChannel(State &s, Host &h, int32_t ch, bool on) {
    if (!on) return true;
    const size_t c = static_cast<size_t>(ch);
    if (!s.w[0x1f + c]) return true;
    s.w[0x3f + c] = 1;
    const bool ok = Play(s, h, ch, s.I32(0x24 + 4 * c), s.I32(0x30 + 4 * c), false);
    if (ok) {
        s.Set32(0x78 + 4 * c, s.I32(0x30 + 4 * c));
        if (ch == 0) {
            const int64_t t = h.Now();
            std::memcpy(&s.w[0x60], &t, 8);
        }
    } else {
        s.w[c] = 1;
    }
    s.w[0x3f + c] = 0;
    return ok;
}

// PARITY: VERIFIED SoundCtrlClass::Play @ 0x41a45c..0x41a71c (emu_sound): kind 0 BGM, 1 jingle, 2 SE; "sndc" files with the
// chiptune set (paid or one of the free tunes); +0x54 = the tune on channel 0, 0 for a jingle / SE
bool Play(State &s, Host &h, int32_t ch, int32_t kind, int32_t id, bool) {
    const size_t c = static_cast<size_t>(ch);
    if (!SourceStop(s, h, ch)) return false;
    if (id == 0) {
        if (ch == 0) s.Set32(0x54, 0);
        return true;
    }
    bool loop = false;
    const auto flag = [id](const std::vector<uint8_t> &t) { return static_cast<size_t>(id) < t.size() && t[static_cast<size_t>(id)]; };
    if (kind == 0) loop = id < 1 || s.bgm_loop.empty() || static_cast<size_t>(id) >= s.bgm_loop.size() || flag(s.bgm_loop);
    else if (kind == 2) loop = id >= 0 && flag(s.se_loop);
    if (ch == 0) s.Set32(0x68, -1);
    std::string name = FileName("snd", kind, id);
    if (kind != 2 && s.bgm_mode == 1 && (h.IsPaymentItemEnable(5) || h.IsNoPaymentUseChipTuneBGM(id))) {
        const std::string chip = FileName("sndc", kind, id);
        if (h.IsFileExist(chip)) name = chip;
    }
    SetVolume(s, h, ch, static_cast<float>(s.I32(0x44 + 4 * c)) / 100.f);
    if (kind == 2) {
        if (!CacheLoad(s, h, name, id, s.cap, true)) return false;
        const int32_t b = GetSoundData(s, id);
        if (b >= 0 && !ManagerPlay(s, h, ch, b, loop, -1)) return false;
    } else {
        const int32_t b = ch * 2 + 1;
        if (!ManagerLoad(s, h, name, b, 3, s.cap)) return false;
        if (!ManagerPlayIndex(s, h, ch, b, loop, -1)) return false;
    }
    s.w[0x74 + c] = 1;
    if (ch == 0) s.Set32(0x54, kind == 0 || (g_canary && kind == 1) ? id : 0);
    return true;
}

// PARITY: VERIFIED SoundCtrlClass::SetBGMVolume @ 0x41a71c..0x41a754 (emu_sound)
void SetBGMVolume(State &s, Host &h, int32_t v) { ChannelVolume(s, h, 0, v); }

// PARITY: VERIFIED SoundCtrlClass::SetVolume(int, int) @ 0x41a754..0x41a7ac (emu_sound)
void SetVolume(State &s, Host &h, int32_t v, int32_t ch) {
    if (static_cast<uint32_t>(ch) <= 2) ChannelVolume(s, h, ch, v);
}

// PARITY: VERIFIED SoundCtrlClass::SetSEVolume @ 0x41a7ac..0x41a810 (emu_sound)
void SetSEVolume(State &s, Host &h, int32_t v) {
    ChannelVolume(s, h, 1, v);
    ChannelVolume(s, h, 2, v);
}

// PARITY: VERIFIED SoundCtrlClass::SetVolume(int) @ 0x41a810..0x41a888 (emu_sound)
void SetVolumeAll(State &s, Host &h, int32_t v) {
    for (int32_t ch = 0; ch < 3; ++ch) ChannelVolume(s, h, ch, v);
}

namespace {
void Reserve(State &s, size_t ch, int32_t kind, int32_t id, bool req) {
    s.Set32(0x10 + 4 * ch, id);
    s.w[0x1c + ch] = 0;
    s.w[ch] = req;
    s.Set32(4 + 4 * ch, kind);
}
}  // namespace

// PARITY: VERIFIED SoundCtrlClass::ReserveSE @ 0x41a888..0x41a8a4 (emu_sound)
void ReserveSE(State &s, int32_t id) { Reserve(s, 1, 2, id, true); }
// PARITY: VERIFIED SoundCtrlClass::ReserveSE2 @ 0x41a8a4..0x41a8c0 (emu_sound)
void ReserveSE2(State &s, int32_t id) { Reserve(s, 2, 2, id, true); }
// PARITY: VERIFIED SoundCtrlClass::ReserveBGM @ 0x41a8c0..0x41a8e4 (emu_sound)
void ReserveBGM(State &s, int32_t id, bool force) { Reserve(s, 0, 0, id, force || s.I32(0x54) != id); }
// PARITY: VERIFIED SoundCtrlClass::ReserveJINGLE @ 0x41a8e4..0x41a8fc (emu_sound)
void ReserveJINGLE(State &s, int32_t id) { Reserve(s, 0, 1, id, true); }

// PARITY: VERIFIED SoundCtrlClass::IsPlayBGM @ 0x41a9a0..0x41a9dc (emu_sound)
bool IsPlayBGM(const State &s, Host &h) { return IsPlayTrack(s, h, 0); }

// PARITY: VERIFIED SoundCtrlClass::IsPlayTrack @ 0x41a9dc..0x41aa34 (emu_sound): requested, starting or sounding
bool IsPlayTrack(const State &s, Host &h, int32_t ch) {
    const size_t c = static_cast<size_t>(ch);
    return s.w[c] || s.w[0x1f + c] || s.w[0x3f + c] || IsPlay(s, h, ch);
}

// PARITY: VERIFIED SoundCtrlClass::IsReserveTrack @ 0x41aa34..0x41aa3c (emu_sound)
uint8_t IsReserveTrack(const State &s, int32_t ch) { return s.w[static_cast<size_t>(ch)]; }
// PARITY: VERIFIED SoundCtrlClass::GetReserveSoundID @ 0x41aa3c..0x41aa48 (emu_sound)
int32_t GetReserveSoundID(const State &s, int32_t ch) { return s.I32(0x10 + 4 * static_cast<size_t>(ch)); }

}  // namespace ffd::audio::snd
