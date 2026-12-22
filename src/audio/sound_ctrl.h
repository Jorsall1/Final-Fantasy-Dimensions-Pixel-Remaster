// sound_ctrl.h -- the sound logic of the original (Milestone 107): SoundCtrlClass (GameClass+0xb0: three channels, 0 BGM
// and jingles, 1 SE, 2 the second SE), the sources of MtxSoundManager it plays on, and the SE cache MtxSoundDataManager.
//
// Verified 1:1 against libjniproxy.so under unicorn (tools/parity/emu_sound.py, tools/parity/sound_cases.cpp):
//   SoundCtrlClass     0x419b8c..0x41a8fc, 0x41a9a0..0x41aa6c (all of it; the thread object's Run included)
//   MtxSoundSource     IsSetBuffer 0x378a58, SetBuffer 0x378ab0, IsPlay 0x378ed0, Initialize 0x378f64, Create 0x378f88,
//                      Release 0x378f98, Play 0x3793e8, SetVolume 0x3794e8, Stop 0x3795a8, SetLoop 0x379650,
//                      Suspend 0x379658, Resume 0x37970c, GetPlaySampleOffset / GetPlayByteOffset 0x379794 / 0x37979c
//   MtxSoundBuffer     IsPlaying 0x378dfc, GetPlayTime 0x378dc4
//   MtxSoundManager    Suspend 0x379b28, Resume 0x379c3c, Play 0x379d18 / 0x37a04c, PlaySource 0x379ef4, RePlay 0x37a09c,
//                      StopAllSound 0x37a188, Update 0x37a8fc, LoadSoundData 0x37a948 / 0x37aa18, UnloadSoundData 0x37aba4
//   MtxSoundDataManager 0x37b0b8..0x37b604 (all of it)
//
// How a request travels: Reserve* only notes it; once per game step GameClass::run calls SyncUpdate, which copies the
// requests and runs Update: the channel is stopped (always, also for id 0), the file loaded, the source started.
// **A jingle is played on channel 0: it replaces the BGM** (and clears +0x54, the running tune's id, so the same tune can be
// reserved again). When a requested tune is the one in +0x54, ReserveBGM does nothing unless forced.
//
// Not here (the platform backend, audio/sound_system.cpp): the OpenSL ES player objects, MtxSoundBuffer's decoding and the
// streaming queue (MtxSoundSource::SetBufferList, MtxSoundManager::UpdateSource).
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace ffd::audio::snd {

constexpr int32_t kStopped = 1, kPaused = 2, kPlaying = 3;  // SL_PLAYSTATE_*
constexpr int32_t kChannels = 3;                            // MtxSoundManager::Initialize(3, 6)
constexpr int32_t kManagerBuffers = 6, kCacheBuffers = 8;   // MtxSoundDataManager::Create(8)
constexpr int32_t kCacheBase = 100;                         // buffer ids: 0..5 the manager's, 100.. the SE cache's

// MtxSoundBuffer (0x90 bytes): what the control code reads.
struct Buffer {
    int32_t type = 0;      // +0 (0 empty, 1 whole in memory, 2 streamed)
    std::string name;      // +8 (empty: NULL)
    int32_t owner = -1;    // +0x10 the source (-1: NULL; 1.2.0 never sets it)
    int32_t frames = 0, rate = 0, ch = 0, bits = 0;  // +0x18 / +0x1c / +0x20 / +0x24
    int32_t chunks = 0;    // +0x2c
};

// MtxSoundSource (0x60 bytes).
struct Source {
    float volume = 1.f;          // +0
    int64_t started = 0;         // +8
    bool list = false;           // +0x10 != NULL
    std::vector<int32_t> buf;    // the buffer ids (+0x18 of them)
    bool player = false;         // +0x30 the player object
    bool play_itf = false;       // +0x38
    bool volume_itf = false;     // +0x48
    uint8_t playing = 0;         // +0x50
    uint8_t loop = 0;            // +0x51
    uint8_t suspended = 0;       // +0x52
    int64_t updated = 0;         // +0x58
};

// The outside: the OpenSL ES player of a source, files, the clock.
class Host {
public:
    virtual ~Host() = default;
    virtual bool GetPlayState(int32_t src, int32_t *state) = 0;    // SLPlayItf::GetPlayState; false: an error
    virtual bool SetPlayState(int32_t src, int32_t state) = 0;     // SLPlayItf::SetPlayState
    virtual void SetVolumeLevel(int32_t src, int32_t mb) = 0;      // SLVolumeItf::SetVolumeLevel (millibel)
    virtual void SetMute(int32_t src, bool on) = 0;                // SLVolumeItf::SetMute
    virtual void DestroyPlayer(int32_t src) = 0;                   // SLObjectItf::Destroy
    virtual void SetBufferList(int32_t src, const std::vector<int32_t> &bufs) = 0;  // fills Source's list / player words
    virtual void UpdateSource(int32_t src, bool start) = 0;        // MtxSoundManager::UpdateSource
    virtual bool LoadBuffer(int32_t buf, const std::string &name, int32_t type, int32_t cap) = 0;  // MtxSoundBuffer::LoadData
    virtual void ReleaseBuffer(int32_t buf) = 0;                   // MtxSoundBuffer::Release
    virtual void InitBuffer(int32_t buf) = 0;                      // MtxSoundBuffer::Initialize
    virtual bool IsFileExist(const std::string &name) = 0;
    virtual bool IsPaymentItemEnable(int32_t id) = 0;              // GameClass::IsPaymentItemEnable
    virtual bool IsNoPaymentUseChipTuneBGM(int32_t id) = 0;        // GameClass::IsNoPaymentUseChipTuneBGM
    virtual bool LoadFlagTable(const char *name, std::vector<uint8_t> *raw) = 0;  // GameClass::CreateDataBuffer
    virtual int64_t Now() = 0;                                     // GetCurrentTimeMillis
};

// MtxSoundManager + MtxSoundDataManager + SoundCtrlClass's words.
struct State {
    std::vector<Source> src;       // MtxSoundManager +0 / +8
    std::vector<Buffer> buf;       // +0x10 / +0x18
    uint8_t m20 = 0, m21 = 0;      // +0x20 running, +0x21 suspended
    std::vector<Buffer> cache;     // MtxSoundDataManager +0 / +8
    std::vector<int32_t> cache_id, cache_use;  // +0x10 / +0x18
    std::array<uint8_t, 0xd0> w{};             // SoundCtrlClass
    std::vector<uint8_t> se_loop, bgm_loop;    // +0x98 (+0x94 entries) / +0xa8 (+0xa0)
    int32_t bgm_mode = 0;          // GameClass+0x1a144 (1: the chiptune set)
    bool inited = false;           // GameClass+0x17520
    int32_t cap = -1;              // [GOT 0x45cc08] LoadData's size argument

    int32_t I32(size_t o) const {
        int32_t v;
        std::memcpy(&v, &w[o], 4);
        return v;
    }
    void Set32(size_t o, int32_t v) { std::memcpy(&w[o], &v, 4); }
    Buffer &Buf(int32_t id) {
        return id >= kCacheBase ? cache[static_cast<size_t>(id - kCacheBase)] : buf[static_cast<size_t>(id)];
    }
};

// MtxSoundSource.
bool IsSetBuffer(const State &s, int32_t src, int32_t buf);
void SourceInitialize(State &s, int32_t src);
bool SourceCreate(const State &s, int32_t src);
void SourceRelease(State &s, Host &h, int32_t src);
void SetBuffer(State &s, Host &h, int32_t src, int32_t buf);  // buf < 0: NULL
bool IsPlay(const State &s, Host &h, int32_t src);
bool SourcePlay(State &s, Host &h, int32_t src);
int32_t VolumeLevel(float v);  // SetVolume's millibel value
void SetVolume(State &s, Host &h, int32_t src, float v);
bool SourceStop(State &s, Host &h, int32_t src);
void SetLoop(State &s, int32_t src, bool on);
void SourceSuspend(State &s, Host &h, int32_t src);
void SourceResume(State &s, Host &h, int32_t src);
int32_t GetPlaySampleOffset();
int32_t GetPlayByteOffset();
// MtxSoundBuffer.
bool IsPlaying(const State &s, Host &h, const Buffer &b, int32_t id);
float GetPlayTime(const Buffer &b);
// MtxSoundManager.
void ManagerSuspend(State &s, Host &h);
void ManagerResume(State &s, Host &h);
bool PlaySource(State &s, Host &h, int32_t src);
bool ManagerPlay(State &s, Host &h, int32_t src, int32_t buf, bool loop, int32_t intro);   // intro < 0: NULL
bool ManagerPlayIndex(State &s, Host &h, int32_t src, int32_t buf, bool loop, int32_t intro);
void RePlay(State &s, Host &h, int32_t src);
void StopAllSound(State &s, Host &h);
void ManagerUpdate(State &s, Host &h);
bool ManagerLoad(State &s, Host &h, const std::string &name, int32_t buf, int32_t type, int32_t cap);
bool ManagerLoad(State &s, Host &h, const std::string &name, int32_t buf, int32_t cap);
void Unload(Host &h, int32_t buf);
// MtxSoundDataManager.
void CacheInitialize(State &s);
void CacheRelease(State &s, Host &h);  // Finalize @ 0x37b0c8 stores the same
bool CacheCreate(State &s, int32_t n);
bool CacheLoad(State &s, Host &h, const std::string &name, int32_t id, int32_t cap, bool with_manager);
int32_t CalcIndex(const State &s, int32_t id);
int32_t CalcFreeIndex(const State &s, Host &h);
int32_t GetSoundData(const State &s, int32_t id);  // the buffer id or -1
// SoundCtrlClass.
void Init(State &s);
void Release(State &s);
bool ReadResourceSound(State &s, Host &h);
void Suspend(State &s, Host &h);
void Resume(State &s, Host &h);
void EndUpdateThread();
bool StartUpdateThread();
void ResetBGMVolume();
void BGMFadeInit(State &s);
void BGMFadeSet(State &s, int32_t mode, int32_t ticks);
bool BGMFadeFunc(State &s, Host &h);
void Stop(State &s, int32_t ch, bool forget);
void SyncUpdate(State &s, Host &h);
void Update(State &s, Host &h);
bool UpdateChannel(State &s, Host &h, int32_t ch, bool on);
bool Play(State &s, Host &h, int32_t ch, int32_t kind, int32_t id, bool unused);
void SetBGMVolume(State &s, Host &h, int32_t v);
void SetVolume(State &s, Host &h, int32_t v, int32_t ch);
void SetSEVolume(State &s, Host &h, int32_t v);
void SetVolumeAll(State &s, Host &h, int32_t v);
void ReserveSE(State &s, int32_t id);
void ReserveSE2(State &s, int32_t id);
void ReserveBGM(State &s, int32_t id, bool force);
void ReserveJINGLE(State &s, int32_t id);
bool IsPlayBGM(const State &s, Host &h);
bool IsPlayTrack(const State &s, Host &h, int32_t ch);
uint8_t IsReserveTrack(const State &s, int32_t ch);
int32_t GetReserveSoundID(const State &s, int32_t ch);

// The canary (tools/parity): a jingle leaves the running tune's id.
extern bool g_canary;

}  // namespace ffd::audio::snd
