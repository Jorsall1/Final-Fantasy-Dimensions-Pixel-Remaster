// audio_sdl.cpp -- SDL2 implementation of platform/audio.h.
//
// Device setup follows ffd_nx opensles.c ensure_device(): AUDIO_S16SYS,
// 2 channels, 1024-frame callback, opened with SDL_OpenAudioDevice and
// unpaused immediately.
//
// This software may be modified and distributed under the terms of the MIT license.

#include "platform/audio.h"

#include <SDL.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>

namespace ffd::platform {

namespace {

SDL_AudioDeviceID g_dev = 0;
SDL_AudioSpec g_have{};  // the spec the device was opened with
bool g_subsystem = false;
AudioMixFn g_mix = nullptr;
void *g_user = nullptr;

// Callback timing (GetAudioStats). Written only by the audio thread; the
// game thread reads the atomics.
std::atomic<uint64_t> g_callbacks{0}, g_late{0};
std::atomic<double> g_last_late_gap{0.0}, g_max_gap{0.0}, g_max_mix{0.0};
std::atomic<int> g_frames{0};
Uint64 g_prev_cb = 0;  // audio thread only
// Stream lag: how late each callback is against the audio delivered so far
// (t_first + frames / rate), relative to the earliest it has ever been. When
// it grows past the buffered audio the device runs dry.
Uint64 g_first_cb = 0;
uint64_t g_delivered = 0;
double g_min_late = 0.0;
// Test hook: FFD_TEST_AUDIO_STALL_MS=N stalls callback #100 for N ms, to
// check that the underrun report fires (a real device only).
int g_test_stall_ms = 0;
std::atomic<double> g_max_lag{0.0};

double Ms(Uint64 ticks) { return 1000.0 * static_cast<double>(ticks) / static_cast<double>(SDL_GetPerformanceFrequency()); }

void SDLCALL Callback(void *, Uint8 *stream, int len) {
    const Uint64 t0 = SDL_GetPerformanceCounter();
    const int frames = len / 4;  // S16 stereo
    if (g_test_stall_ms > 0 && g_callbacks.load(std::memory_order_relaxed) == 100)
        SDL_Delay(static_cast<Uint32>(g_test_stall_ms));
    if (g_mix) g_mix(g_user, reinterpret_cast<int16_t *>(stream), frames);
    else std::memset(stream, 0, static_cast<size_t>(len));
    const Uint64 t1 = SDL_GetPerformanceCounter();
    g_frames.store(frames, std::memory_order_relaxed);
    const double mix = Ms(t1 - t0);
    if (mix > g_max_mix.load(std::memory_order_relaxed)) g_max_mix.store(mix, std::memory_order_relaxed);
    if (!g_first_cb) {
        g_first_cb = t0;
        g_delivered = 0;
        g_min_late = 0.0;
    } else if (g_have.freq > 0) {
        const double late = Ms(t0 - g_first_cb) - 1000.0 * static_cast<double>(g_delivered) / g_have.freq;
        g_min_late = std::min(g_min_late, late);
        const double lag = late - g_min_late;
        if (lag > g_max_lag.load(std::memory_order_relaxed)) g_max_lag.store(lag, std::memory_order_relaxed);
        // Behind by more than one buffer: the device played out everything
        // queued and the listener heard a gap. The device then restarts from
        // the late point, so that becomes the new baseline.
        if (lag > 1000.0 * frames / g_have.freq) {
            g_last_late_gap.store(g_prev_cb ? Ms(t0 - g_prev_cb) : 0.0, std::memory_order_relaxed);
            g_late.fetch_add(1, std::memory_order_release);
            g_min_late = late;
        }
    }
    g_delivered += static_cast<uint64_t>(frames);
    if (g_prev_cb) {
        const double gap = Ms(t0 - g_prev_cb);
        if (gap > g_max_gap.load(std::memory_order_relaxed)) g_max_gap.store(gap, std::memory_order_relaxed);
    }
    g_prev_cb = t0;
    g_callbacks.fetch_add(1, std::memory_order_relaxed);
}

}  // namespace

int AudioOpen(const AudioParams &params, AudioMixFn mix, void *user) {
    AudioClose();
    g_mix = mix;
    g_user = user;
    if (params.mute) {
        std::printf("audio: null device (muted)\n");
        return params.rate;
    }
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
        std::printf("audio: null device (SDL audio unavailable: %s)\n", SDL_GetError());
        return params.rate;
    }
    g_subsystem = true;
    SDL_AudioSpec want, have;
    SDL_zero(want);
    want.freq = params.rate;
    want.format = AUDIO_S16SYS;
    want.channels = 2;
    want.samples = static_cast<Uint16>(params.buffer);
    want.callback = Callback;
    g_dev = SDL_OpenAudioDevice(nullptr, 0, &want, &have, SDL_AUDIO_ALLOW_FREQUENCY_CHANGE);
    if (!g_dev) {
        std::printf("audio: null device (SDL_OpenAudioDevice: %s)\n", SDL_GetError());
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        g_subsystem = false;
        return params.rate;
    }
    g_have = have;
    g_prev_cb = g_first_cb = 0;
    if (const char *e = SDL_getenv("FFD_TEST_AUDIO_STALL_MS")) g_test_stall_ms = SDL_atoi(e);
    std::printf("audio: %s, %d Hz, %d frames\n", SDL_GetCurrentAudioDriver(), have.freq, have.samples);
    SDL_PauseAudioDevice(g_dev, 0);
    return have.freq;
}

void AudioClose() {
    if (g_dev) {
        SDL_CloseAudioDevice(g_dev);
        g_dev = 0;
    }
    if (g_subsystem) {
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        g_subsystem = false;
    }
    g_mix = nullptr;
    g_user = nullptr;
}

bool AudioIsNull() { return g_dev == 0; }

void AudioOnDeviceRemoved(uint32_t device) {
    if (!g_dev || device != g_dev) return;
    std::printf("audio: output device removed, reopening the default device\n");
    SDL_CloseAudioDevice(g_dev);
    g_dev = 0;
    // Same rate / format as before (no frequency change: the mixer's
    // resampling steps were computed for it; SDL converts if needed).
    SDL_AudioSpec want = g_have, have;
    want.callback = Callback;
    want.userdata = nullptr;
    g_prev_cb = g_first_cb = 0;
    g_dev = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    if (!g_dev) {
        std::printf("audio: reopen failed (%s); continuing silent\n", SDL_GetError());
        return;
    }
    SDL_PauseAudioDevice(g_dev, 0);
}

AudioStats GetAudioStats() {
    AudioStats s;
    if (!g_dev) return s;
    s.late = g_late.load(std::memory_order_acquire);
    s.callbacks = g_callbacks.load(std::memory_order_relaxed);
    s.frames = g_frames.load(std::memory_order_relaxed);
    s.period_ms = g_have.freq > 0 ? 1000.0 * (s.frames ? s.frames : g_have.samples) / g_have.freq : 0.0;
    s.last_late_gap_ms = g_last_late_gap.load(std::memory_order_relaxed);
    s.max_gap_ms = g_max_gap.load(std::memory_order_relaxed);
    s.max_mix_ms = g_max_mix.load(std::memory_order_relaxed);
    s.max_lag_ms = g_max_lag.load(std::memory_order_relaxed);
    return s;
}

void AudioHold(bool on) {
    if (!g_dev) return;
    SDL_PauseAudioDevice(g_dev, on ? 1 : 0);
    SDL_LockAudioDevice(g_dev);
    g_prev_cb = g_first_cb = 0;  // (the pause is no underrun)
    SDL_UnlockAudioDevice(g_dev);
}

void AudioLock() {
    if (g_dev) SDL_LockAudioDevice(g_dev);
}

void AudioUnlock() {
    if (g_dev) SDL_UnlockAudioDevice(g_dev);
}

}  // namespace ffd::platform
