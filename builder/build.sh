#!/usr/bin/env bash
# build.sh [exported PC game folder]: build/builder/FFD-PC-Builder/{FFD-PC-Builder.exe,game-files.pack,android-files.pack,README.txt}
# First android/build.sh (release): the Android pack is that APK without the game's data and without its signature. The PC game folder is only read.
# Pictures and stb_image.h are not in git (src/{art.png,logo.png,logo.jpg,builder.ico}): copied from the PC builder's folder when missing.
set -euo pipefail; cd "$(dirname "$0")"; R=$PWD/..
GAME=${1:-/mnt/c/Users/you/Desktop/FFD-pixel-remaster}; B=$R/build/builder; OUT=$B/FFD-PC-Builder; mkdir -p "$OUT"
for f in art.png logo.png logo.jpg builder.ico; do [[ -f src/$f ]] || cp ~/projects/ffd-builder/src/$f src/; done
(cd src && x86_64-w64-mingw32-windres app.rc -O coff -o "$B/app.o")
x86_64-w64-mingw32-g++ -std=c++17 -O2 -Wall -Wextra -Werror -D_WIN32_WINNT=0x0A00 -municode -mwindows -static -I"$R/third_party/stb" src/main.cpp src/core.cpp src/apk.cpp "$B/app.o" \
  -o "$OUT/FFD-PC-Builder.exe" -lgdiplus -lshlwapi -lbcrypt -lcrypt32 -lcomctl32 -lole32 -lshell32 -luuid -lgdi32
x86_64-w64-mingw32-strip "$OUT/FFD-PC-Builder.exe"
[[ -n ${EXE_ONLY-} ]] && exit 0
python3 make_pack.py "$GAME" "$OUT/game-files.pack"
python3 make_android_pack.py "$R/build/android/ffd-release.apk" "$OUT/game-files.pack" "$OUT/android-files.pack"
sed "s/$/\r/" README.txt > "$OUT/README.txt"
if grep -laF -e "$HOME" -e "$(whoami)" "$OUT"/*; then echo "a path or name of this PC is in the builder (the files above)" >&2; exit 1; fi
ls -la "$OUT"
