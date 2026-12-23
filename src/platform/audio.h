// audio.h -- PCM output boundary (platform side of SoundCtrlClass /
// MtxSoundManager).
//
// The original engine renders through OpenSL ES buffer queues fed from its
// own Ogg Vorbis decoder (libjniproxy.so statically links libvorbis 1.3.2).
// ffd_nx (tools/ffd_nx/source/opensles.c) shims OpenSL ES onto one SDL2 audio
// device: S16 stereo, a mixer callback summing every active player into an
// int32 accumulator and clamping. The port keeps that shape without the
// OpenSL ES layer: the game supplies one mix callback, the platform owns the
// device.
//
// A "null" device (requested with mute, or used automatically when no audio
// driver is available, e.g. headless CI) never opens hardware. The game then
// pulls PCM itself through the same callback (see audio::SoundSystem::Pump), so
// decoding and mixing are still exercised and testable without sound.
//
// This software may be modified and distributed under the terms of the MIT license.

#pragma once

#include <cstdint>

namespace ffd::platform {

// Fill `frames` interleaved stereo S16 frames. Runs on the audio thread for
// a real device, or on the caller's thread for the null device.
using AudioMixFn = void (*)(void *user, int16_t *out, int frames);

struct AudioParams {
    int rate = 44100;     // ffd_nx opensles.c ensure_device(44100)
    // Frames per callback. ffd_nx uses 1024 (23 ms); the PC port defaults to
    // 2048 (46 ms) so a busy desktop has to delay the audio thread twice as
    // long before the device runs dry. --audio-buffer overrides it.
    int buffer = 2048;
    bool mute = false;    // force the null device
};

// Open the device and start calling `mix`. Returns the rate actually in use.
// Never fails: falls back to the null device (AudioIsNull() == true).
int AudioOpen(const AudioParams &params, AudioMixFn mix, void *user);
void AudioClose();
bool AudioIsNull();

// Silence and stop the mixing, or go on where it stopped (platform::Held).
void AudioHold(bool on);

// Serialise game-thread changes against the mix callback.
void AudioLock();
void AudioUnlock();

// The output device went away (headphones unplugged, the Windows default
// device changed): platform_sdl.cpp calls this from the event pump with
// SDL_AUDIODEVICEREMOVED's device id. If it is ours, reopen the system
// default device at the same rate so the music keeps playing.
void AudioOnDeviceRemoved(uint32_t device);

// Callback timing, for stutter diagnosis (real device only; zeros otherwise).
// Stream lag = how far the callbacks have fallen behind real time, measured
// against their best point. An underrun is counted when the lag exceeds one
// buffer (the device played out everything queued: an audible gap).
struct AudioStats {
    uint64_t callbacks = 0;
    uint64_t late = 0;          // underrun episodes so far
    double period_ms = 0.0;     // one buffer of frames at the device rate
    double last_late_gap_ms = 0.0;  // callback gap when the last underrun was seen
    double max_gap_ms = 0.0;    // longest gap between callbacks
    double max_mix_ms = 0.0;    // longest time spent inside the mix callback
    double max_lag_ms = 0.0;    // worst stream lag behind real time (vs. its best);
                                // nearing period_ms means the device nearly ran dry
    int frames = 0;             // frames requested per callback (SDL may vary)
};
AudioStats GetAudioStats();

}  // namespace ffd::platform
