#!/usr/bin/env bash
# build.sh [exported game folder]: dist/FFD-PC-Builder/{FFD-PC-Builder.exe,game-files.pack}
set -euo pipefail; cd "$(dirname "$0")"
GAME=${1:-/mnt/c/Users/you/Desktop/FFD-pixel-remaster}; OUT=dist/FFD-PC-Builder; mkdir -p build "$OUT"
(cd src && x86_64-w64-mingw32-windres app.rc -O coff -o ../build/app.o)
x86_64-w64-mingw32-g++ -std=c++17 -O2 -Wall -Wextra -Werror -D_WIN32_WINNT=0x0A00 -municode -mwindows -static src/main.cpp src/core.cpp build/app.o \
  -o "$OUT/FFD-PC-Builder.exe" -lgdiplus -lshlwapi -lbcrypt -lcomctl32 -lole32 -lshell32 -luuid -lgdi32
x86_64-w64-mingw32-strip "$OUT/FFD-PC-Builder.exe"
python3 make_pack.py "$GAME" "$OUT/game-files.pack"
sed "s/$/\r/" README.txt > "$OUT/README.txt"
ls -la "$OUT"
