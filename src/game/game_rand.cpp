// game_rand.cpp -- see game_rand.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: VERIFIED GameClass::Rand @ 0x3ec754 -> bionic random(); check_rand (3 seeds x 100000)
#include "game/game_rand.h"

#include <array>
#include <chrono>

namespace ffd::game {
namespace {

// BSD random() TYPE_3 state (deg 31, sep 3), as bionic / glibc keep it.
struct RandomState {
    std::array<int32_t, 31> r{};
    int f = 3, b = 0;
    bool seeded = false;
};
RandomState g_state;

// PARITY: VERIFIED random() TYPE_3 step; check_rand
int32_t Next(RandomState &s) {
    // random_r: *fptr += *rptr; result = (uint32)*fptr >> 1.
    const uint32_t v = static_cast<uint32_t>(s.r[static_cast<size_t>(s.f)]) +
                       static_cast<uint32_t>(s.r[static_cast<size_t>(s.b)]);
    s.r[static_cast<size_t>(s.f)] = static_cast<int32_t>(v);
    if (++s.f >= 31) s.f = 0;
    if (++s.b >= 31) s.b = 0;
    return static_cast<int32_t>(v >> 1);
}

// PARITY: VERIFIED srandom(); check_rand
void Seed(RandomState &s, uint32_t seed) {
    // srandom_r: Park-Miller 16807 (Schrage) fill, then 310 discards.
    int32_t word = static_cast<int32_t>(seed == 0 ? 1 : seed);
    s.r[0] = word;
    for (size_t i = 1; i < 31; ++i) {
        const int32_t hi = word / 127773, lo = word % 127773;
        word = 16807 * lo - 2836 * hi;
        if (word < 0) word += 2147483647;
        s.r[i] = word;
    }
    s.f = 3;
    s.b = 0;
    for (int i = 0; i < 310; ++i) Next(s);
    s.seeded = true;
}

}  // namespace

void SeedGameRand(uint32_t seed) { Seed(g_state, seed); }

// PARITY: VERIFIED GetRand @ 0x380768..0x380830: the seed (emu_lib)
uint32_t RandSeed(int64_t sec, int64_t nsec) {
    return static_cast<uint32_t>(sec) * 1000u + static_cast<uint32_t>(nsec / 1000000 % 1000);
}

// PARITY: VERIFIED GetRand @ 0x380768..0x380830 (emu_lib: srand() once, then rand(); check_rand: the numbers)
int32_t GetRand() {
    if (!g_state.seeded) {
        const auto now = std::chrono::system_clock::now().time_since_epoch();
        const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(now).count();
        Seed(g_state, RandSeed(ns / 1000000000, ns % 1000000000));
    }
    return Next(g_state);
}

bool GameRandState(int32_t words[31], int *front, int *rear) {
    for (size_t i = 0; i < 31; ++i) words[i] = g_state.r[i];
    *front = g_state.f;
    *rear = g_state.b;
    return g_state.seeded;
}

int GameRand(int n) {
    if (n == 0) return 0;
    const int32_t v = GetRand() & 0x7fffffff;
    return static_cast<int>(v % n);  // sdiv / msub: C truncation, n < 0 keeps the sign rules
}

}  // namespace ffd::game
