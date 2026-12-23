#!/usr/bin/env bash
# saves_test.sh [SAVE.BIN] -- the rules of the two save places (src/platform/saves_android.cpp) on the PC, then the canary, which must fail.
cd "$(dirname "$0")/../.." || exit 1
O=build/android/saves_test; mkdir -p "$O/run"; save=${1:-tools/fixtures/t66_playtest_save.bin}
g++ -std=c++20 -pthread -O1 -Wall -Wextra -Werror -Isrc -o "$O/t" android/test/saves_test.cpp src/platform/saves_android.cpp || exit 1
"$O/t" "$save" "$O/run" || exit 1
FFD_SAVES_CANARY=1 "$O/t" "$save" "$O/run" | grep -q '^FAIL  CANARY' && echo "canary fails as it must" || { echo "THE CANARY PASSED"; exit 1; }
