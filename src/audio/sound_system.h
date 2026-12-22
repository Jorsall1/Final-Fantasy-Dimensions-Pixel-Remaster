// sound_system.h -- SoundCtrlClass / MtxSoundManager reconstruction: BGM and
// SE playback from main.obb plus the Java-side UI sounds from res/raw.
//
// The logic is the verified SoundCtrlClass (audio/sound_ctrl.h, Milestone 107): the game reserves sounds, Sync() runs
// SyncUpdate once per 30 Hz tick as GameClass::run does, and this class is its snd::Host: the player of each of the three
// channels (0 BGM and jingles, 1 SE, 2 the second SE) with the play state / volume the verified code sets, nothing else.
// Streaming (MtxSoundManager::UpdateSource) is the mixer's decoder here; a one-shot that has run out is stopped by the
// next UpdateSource, as there.
//
// Container: BGM / jingle files start with a 16-byte "mtxs" header
//   {char[4] "mtxs", u32 total_samples, u32 loop_start, u32 loop_end} (LE)
// followed by a plain Ogg Vorbis stream; SE files are bare Ogg Vorbis.
// Decoding uses stb_vorbis instead of the statically linked libvorbis 1.3.2.
//
// res/raw/{ok,cancel,select,failed}.ogg are played by the Java activity
// (MainActivity.playSound, reached through the playSound JNI helper @
// 0x419a80) for its native dialogs. The port has no Java dialogs, so the
// native UI navigation uses them: select = cursor move, ok = accept,
// cancel = back, failed = refused (disabled item).
//
// This software may be modified and distributed under the terms of the MIT license.

#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "audio/sound_ctrl.h"
#include "fs/obb_archive.h"
#include "fs/raw_resource.h"

namespace ffd::audio {

enum class UiSound : uint8_t { Ok, Cancel, Select, Failed, Count };

// Parsed "mtxs" BGM header. Returns false (and leaves *out zeroed) for a bare
// Ogg stream.
struct MtxsHeader {
    uint32_t total_samples = 0;
    uint32_t loop_start = 0;
    uint32_t loop_end = 0;
};
constexpr size_t kMtxsHeaderSize = 16;
bool ParseMtxsHeader(const uint8_t *data, size_t size, MtxsHeader *out);

struct Voice;

class SoundSystem final : private snd::Host {
public:
    SoundSystem();
    ~SoundSystem() override;
    SoundSystem(const SoundSystem &) = delete;
    SoundSystem &operator=(const SoundSystem &) = delete;

    // Opens the platform device (or the null device when mute). The archive
    // must outlive the SoundSystem.
    // buffer_frames: device callback size (0 = platform default).
    bool Init(const fs::ObbArchive &obb, const fs::DataRoot &root, bool mute, std::string *error,
              int buffer_frames = 0);
    void Shutdown();

    // SoundCtrlClass::Reserve* (the sound starts at the end of this tick); id 0 stops the channel. A jingle takes the
    // BGM's channel: the tune is gone until it is reserved again.
    void ReserveBgm(int id, bool force = false);
    void ReserveSe(int id) { snd::ReserveSE(ctl_, id); }
    void ReserveSe2(int id) { snd::ReserveSE2(ctl_, id); }
    void ReserveJingle(int id) { snd::ReserveJINGLE(ctl_, id); }
    void Stop(int ch, bool forget) { snd::Stop(ctl_, ch, forget); }
    // SoundCtrlClass::BGMFadeSet (event opcode 0x34): mode 1 in, 0 out and stop, over `ticks`.
    void FadeBgm(int mode, int ticks);
    void FadeInit() { snd::BGMFadeInit(ctl_); }
    bool IsPlayBgm() { return snd::IsPlayBGM(ctl_, *this); }
    bool IsPlayTrack(int ch) { return snd::IsPlayTrack(ctl_, *this, ch); }
    // GameClass::run's SyncUpdate, after the tick's game logic.
    void Sync();
    // Config: the volumes 0..100 (SetBGMVolume / SetSEVolume) and the BGM set (GameClass+0x1a144, 1 = the sndc files).
    void SetVolumes(int bgm, int se);
    void SetBgmOriginal(bool original);
    bool bgm_original() const { return ctl_.bgm_mode == 1; }
    void PlayUi(UiSound s);
    // T156 (ENHANCEMENT, Milestone 217; config.ini declick): a cut sound ramps to 0 over 5 ms instead of stopping on its last sample.
    void SetDeclick(bool on) { declick_ = on; }
    // T145 (ENHANCEMENT, Milestone 205; audio/mfi.h): i-mode's own sound -- snd.dat's entry (group, index), an MFi file read and
    // rendered once here (after Init: the device's rate). False with a message when the file is missing or the reader stops.
    bool LoadImodeSe(const std::string &snd_dat, int group, int index);
    // Plays it once on its own voice (the SE volume applies); false when none is loaded. Prints "audio: imode se <index>".
    bool PlayImodeSe();
    bool has_imode_se() const { return imode_pcm_ != nullptr; }

    // Null device only: mix `seconds` of audio on the calling thread so the
    // decoders still run (headless tests). No-op with a real device.
    void Pump(double seconds);

    // +0x54, the tune on channel 0 (0 while a jingle plays there).
    int bgm() const { return ctl_.I32(0x54); }
    // FFD_AUDIO_TRACE=<file>: per tick and channel what the verified logic ordered and what the mixer does.
    void Trace();
    bool is_null() const { return null_; }
    // Written by the mix callback (audio thread), read by the game thread.
    uint64_t mixed_frames() const { return mixed_frames_.load(std::memory_order_relaxed); }
    int peak() const { return peak_.load(std::memory_order_relaxed); }  // max |sample| mixed so far
    int voices_started() const { return voices_started_; }

    // --verify-audio: open every BGM (snd0_<id>.dat, id 1..bgm_loop count),
    // jump to one second before its loop end and decode `seconds` of audio
    // through the wrap. Looping tunes must keep producing sound past the loop
    // point (they must never end). Returns the number of failures.
    int VerifyBgmLoops(double seconds);

    // --audio-selftest (B3's follow-up, M148; null device): the verified commands -- start, Suspend / Resume (pause), BGMFadeSet out and
    // in, Stop, a jingle on the tune's channel, a one-shot SE -- each followed by the mixer, and the mixed samples of each channel
    // checked against what was ordered (sound / silence, the position held while paused, the gain's direction while fading).
    // Prints one line per step; returns the number of failures. Canary: FFD_AUDIO_CANARY=1 (a backend deaf to stop / pause).
    int SelfTest();

private:
    static void MixThunk(void *user, int16_t *out, int frames);
    void Mix(int16_t *out, int frames);
    std::shared_ptr<const std::vector<uint8_t>> LoadObb(const std::string &name);
    void Start(size_t slot, std::unique_ptr<Voice> v);
    void Declick(size_t slot, Voice *v);
    void RanOut(size_t slot, Voice *v);
    void AddTail(const std::vector<int32_t> &t, int have, const int32_t *last, int at);
    bool DeclickOn() const;

    // snd::Host: the channel's player.
    bool GetPlayState(int32_t src, int32_t *state) override;
    bool SetPlayState(int32_t src, int32_t state) override;
    void SetVolumeLevel(int32_t src, int32_t mb) override;
    void SetMute(int32_t src, bool on) override;
    void DestroyPlayer(int32_t src) override;
    void SetBufferList(int32_t src, const std::vector<int32_t> &bufs) override;
    void UpdateSource(int32_t src, bool start) override;
    bool LoadBuffer(int32_t buf, const std::string &name, int32_t type, int32_t cap) override;
    void ReleaseBuffer(int32_t buf) override;
    void InitBuffer(int32_t) override {}
    bool IsFileExist(const std::string &name) override;
    bool IsPaymentItemEnable(int32_t id) override;
    bool IsNoPaymentUseChipTuneBGM(int32_t id) override;
    bool LoadFlagTable(const char *name, std::vector<uint8_t> *raw) override;
    int64_t Now() override { return ticks_ * 100 / 3; }

    const fs::ObbArchive *obb_ = nullptr;
    bool inited_ = false;
    bool null_ = true;
    int rate_ = 44100;
    snd::State ctl_;
    int64_t ticks_ = 0;
    // What each channel's player was told (game thread).
    struct Player {
        int32_t state = snd::kStopped;
        int32_t mb = 0;
        bool mute = false;
        std::string name;
        bool audible = false;  // the log's last word on it
    };
    std::array<Player, snd::kChannels> player_;
    std::FILE *trace_ = nullptr, *stops_ = nullptr, *raw_ = nullptr;
    std::atomic<bool> declick_{false};
    std::vector<int32_t> tail_;  // T156: the cut sounds' ramps still to come out (under the audio lock)
    std::map<std::string, std::shared_ptr<const std::vector<uint8_t>>> cache_;
    std::array<std::shared_ptr<const std::vector<uint8_t>>, static_cast<size_t>(UiSound::Count)> ui_;
    // Slots 0..2: the channels' players; 3..4 the UI sounds; 5 i-mode's sound (T145).
    static constexpr size_t kVoices = 6, kUiSlot = 3, kUiSlots = 2, kImodeSlot = 5;
    std::shared_ptr<const std::vector<int16_t>> imode_pcm_;
    int imode_index_ = -1;
    std::array<std::unique_ptr<Voice>, kVoices> voices_;
    size_t next_ui_ = 0;
    std::vector<int32_t> acc_;
    std::vector<int16_t> pump_buf_;
    double pump_accum_ = 0.0;
    std::atomic<uint64_t> mixed_frames_{0};
    std::atomic<int> peak_{0};
    // The trace / self-test's measure of the mixed sound: each channel's max |sample| since the last read (under the audio lock).
    bool measure_ = false;
    std::array<int, snd::kChannels> ch_peak_{};
    std::vector<int32_t> one_;
    int voices_started_ = 0;
};

}  // namespace ffd::audio
