#!/usr/bin/env bash
# build_windows.sh -- cross-compile ffd.exe (Release, MinGW-w64) and export it
# with SDL2.dll and assets/ to the Windows desktop folder (CLAUDE.md).
#
# usage: tools/build_windows.sh [DEST]   (default /mnt/c/Users/you/Desktop/FFD-pixel-remaster)
#        tools/build_windows.sh --dry-run [DEST]   what the folder's cleanup would copy / move (no build, nothing changed)
#
# Export layout: DEST/ffd.exe, DEST/SDL2.dll, and DEST/assets/: exactly tools/win/pc_files.txt (tools/win/folder_clean.py maps each to
# its source: main.obb and res/raw/ from orig/android/, the rest from assets/), DEST/assets/override/README.txt (the player's own
# replacement pictures go there).
set -euo pipefail
cd "$(dirname "$0")/.."
if [[ ${1-} == --dry-run ]]; then
    exec python3 tools/win/folder_clean.py --install "${2:-/mnt/c/Users/you/Desktop/FFD-pixel-remaster}" --dry-run
fi
DEST=${1:-/mnt/c/Users/you/Desktop/FFD-pixel-remaster}
BUILD=build/win64

SDK=$(ls -d tools/sdk/SDL2-*/x86_64-w64-mingw32 2>/dev/null | sort -V | tail -1 || true)
if [[ -z "$SDK" ]]; then
    echo "SDL2 MinGW SDK missing: unpack SDL2-devel-2.30.x-mingw.tar.gz into tools/sdk/" >&2
    exit 1
fi

cmake -S . -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-mingw64.cmake >/dev/null
cmake --build "$BUILD"
x86_64-w64-mingw32-strip "$BUILD/ffd.exe"

[[ -d assets/imode ]] || python3 -I tools/extract_imode.py
# English title logo (game_core.h: efcimg3_39_0.dat) as assets/en/TitleLogo.png.
if [[ ! -f assets/en/TitleLogo.png ]]; then
    mkdir -p assets/en build/logo
    ASAN_OPTIONS=detect_leaks=0 ./build/debug/ffd --dump-texture efcimg3_39_0.dat build/logo >/dev/null
    cp build/logo/efcimg3_39_0.dat.png assets/en/TitleLogo.png
fi

mkdir -p "$DEST/assets"
cp -f "$BUILD/ffd.exe" "$SDK/bin/SDL2.dll" "$DEST/"
# (M148, T19) Exactly the files of tools/win/pc_files.txt (what the game opens or a loader / table can name: folder_clean.py), copied
# when changed (main.obb, ~200 MB, only when its size or time differs); every other file under assets/ and beside ffd.exe is MOVED to
# DEST/../FFD-pixel-remaster-removed-<date>/ with a README.txt. Never touched: save/, ffd.log, assets/override/.
python3 tools/win/folder_clean.py --install "$DEST"
mkdir -p "$DEST/assets/override"
cat >"$DEST/assets/override/README.txt" <<'TXT'
Drop PNG replacements for main.obb textures here, named after the entry
without ".dat", e.g. mc0_0.png (world map chips) or fldchr4_0.png (Sol).
Sheets keep the original grid layout at any whole-number cell size:
  mc*_*.png      16 x 16 grid of chips (32 px originals, 16 px i-mode)
  fldchr*_*.png  5 x 6 grid of character cells (50 px originals)
They are drawn with nearest-neighbour filtering (no smoothing).
Run ffd.exe --imode-art to use the extracted i-mode art in assets/imode/.
TXT

# Every approved picture (INSTALL_LIST.txt) is in the export, unchanged, and none that was turned down.
tools/imode_art/install_all.sh --check "$DEST"

echo "exported to $DEST:"
( cd "$DEST" && find . -maxdepth 2 | sort | sed 's/^/  /' )
echo "DLL imports of ffd.exe:"
x86_64-w64-mingw32-objdump -p "$DEST/ffd.exe" | grep "DLL Name" | sed 's/^/  /'
