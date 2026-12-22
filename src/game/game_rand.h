// game_rand.h -- the one random source the original uses for everything
// (GetRand @ 0x380768 / GameClass::Rand @ 0x3ec754).
//
// GetRand seeds libc srand() once with the wall clock in milliseconds
// (clock_gettime: sec * 1000 + nsec / 1000000) and returns rand(); bionic's
// rand() is BSD random() (TYPE_3, x^31 + x^3 + 1 additive feedback, seeded
// through the 16807 Park-Miller LCG with 310 discarded outputs), which is
// reproduced here bit for bit so the port does not depend on the host libc.
// GameClass::Rand(n) = (GetRand() & 0x7fffffff) % n, 0 when n == 0.
//
// Automated runs (--replay / --auto-quit) seed a fixed value so tests are
// deterministic; interactive play seeds from the clock like the original.
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once
#include <cstdint>

namespace ffd::game {

// Seed explicitly (tests); otherwise the first call seeds from the clock.
void SeedGameRand(uint32_t seed);
// GetRand @ 0x380768: libc rand() (0 .. 0x7fffffff).
int32_t GetRand();
// Its seed, taken once: the clock's milliseconds (no clock: 0).
uint32_t RandSeed(int64_t sec, int64_t nsec);
// GameClass::Rand @ 0x3ec754: uniform in [0, n); 0 when n == 0.
int GameRand(int n);
// The random() state (test traces: tools/parity/emu_ticks.py continues the original's rand() from it): the 31 words,
// the front / rear indices; false when not seeded yet.
bool GameRandState(int32_t words[31], int *front, int *rear);

}  // namespace ffd::game
