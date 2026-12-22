# Building from source

Most people do not need this: use the builder from **Releases**.

The source holds no game data. You need your own files:

| Put here | What |
|---|---|
| `orig/android/assets/main.obb` | from `split_asset_pack.apk` of version 1.2.0 |
| `orig/android/res/raw/` | from `base.apk` |
| `orig/android/lib/arm64-v8a/libjniproxy.so` | from `split_config.arm64_v8a.apk` (only for the parity checks) |
| `assets/` | the i-mode art; without it the game uses the Android pictures |
| `assets/icon/ffd.ico` | any icon file (only for the Windows build) |

**Linux**

    sudo apt install cmake ninja-build g++ libsdl2-dev
    cmake -S . -B build/release -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build build/release
    ./build/release/ffd

**Windows (cross-compiled from Linux)**: MinGW-w64 and the SDL2 MinGW development package in `tools/sdk/`, then use `cmake/toolchain-mingw64.cmake`
(see `tools/build_windows.sh`).

**Tests**: `tools/run_tests.sh`. Some parts need files that are not published here (test saves, the i-mode originals), so the whole suite will not pass from a fresh copy.
Paths such as `/mnt/c/Users/you/...` in the scripts have to be set to your own.

`builder/` is the source of the PC builder. Its two pictures and its icon are not included.
