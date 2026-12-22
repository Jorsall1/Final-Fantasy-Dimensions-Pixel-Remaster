// check_rand.cpp -- GetRand parity: the port's BSD random() (game_rand.cpp) must equal
// libc random() bit for bit (bionic and glibc share the TYPE_3 algorithm).
// Built and run by tools/run_tests.sh.
#include <initializer_list>
#include "game/game_rand.h"
#include <cstdio>
#include <cstdlib>
int main(){ for (unsigned seed : {1u, 12345u, 0x2545f491u}) { ffd::game::SeedGameRand(seed); srandom(seed); for(int i=0;i<100000;++i){ long a=ffd::game::GetRand(), b=random(); if(a!=b){printf("seed %u mismatch at %d: %ld %ld\n",seed,i,a,b);return 1;} } } puts("random() parity OK (3 seeds x 100000)"); }
