#!/usr/bin/env bash
# build.sh -- the Android version's APK, with the command-line tools only (no Gradle).
#
# usage: android/build.sh [release|debug] [ABI...]     default: release arm64-v8a -> build/android/ffd-release.apk
#        debug: debuggable (android/emu.py's switches work), else the same; x86_64 is for the emulator only
#
# Needs ~/Android/sdk (platforms;android-35, build-tools;35.0.0, ndk;28.2.13676358), ~/Android/src/sdl/SDL2-2.32.10 (SDL's release
# source) and a JDK. The signing key: ~/projects/ffd-android-keys/ (outside git; made once, never replaced).
set -euo pipefail
cd "$(dirname "$0")/.."
KIND=release
case "${1-}" in release|debug) KIND=$1; shift ;; esac
ABIS=("$@"); [[ ${#ABIS[@]} -gt 0 ]] || ABIS=(arm64-v8a)
SDK=${ANDROID_HOME:-$HOME/Android/sdk}; BT=$SDK/build-tools/35.0.0; JAR=$SDK/platforms/android-35/android.jar
NDK=$SDK/ndk/28.2.13676358; SDL=$HOME/Android/src/sdl/SDL2-2.32.10
KEYS=$HOME/projects/ffd-android-keys; JAVA=${JAVA_HOME:-$HOME/.local/opt/jdk21}/bin
MIN=26; TARGET=35; CODE=$(cat android/VERSION); NAME=1.0.1  # (NAME: the public release, the same as the builder's; CODE grows with every APK)
B=$PWD/build/android; W=$B/$KIND; rm -rf "$W"; mkdir -p "$W/res" "$W/gen" "$W/classes" "$W/root"

for abi in "${ABIS[@]}"; do
    flags=(-G Ninja -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" -DANDROID_ABI="$abi" -DANDROID_PLATFORM=android-$MIN
           -DANDROID_STL=c++_static -DANDROID_SUPPORT_FLEXIBLE_PAGE_SIZES=ON -DCMAKE_BUILD_TYPE=Release
           -DCMAKE_C_FLAGS="-ffile-prefix-map=$HOME=." -DCMAKE_CXX_FLAGS="-ffile-prefix-map=$HOME=.")  # (no path of this PC in the app)
    if [[ ! -f $B/sdl-$abi/lib/libSDL2.so ]]; then
        cmake -S "$SDL" -B "$B/sdl-build-$abi" "${flags[@]}" -DCMAKE_INSTALL_PREFIX="$B/sdl-$abi" -DSDL_STATIC=OFF -DSDL_TEST=OFF >/dev/null
        cmake --build "$B/sdl-build-$abi" --target install >/dev/null
    fi
    cmake -S . -B "$B/ffd-$abi" "${flags[@]}" -DFFD_GLES1=ON -DFFD_WERROR=OFF -DCMAKE_FIND_ROOT_PATH="$B/sdl-$abi" -DSDL2_DIR="$B/sdl-$abi/lib/cmake/SDL2" >/dev/null
    cmake --build "$B/ffd-$abi"
    mkdir -p "$W/root/lib/$abi"
    for so in "$B/sdl-$abi/lib/libSDL2.so" "$B/ffd-$abi/libmain.so"; do
        "$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-strip" --strip-unneeded -o "$W/root/lib/$abi/$(basename "$so")" "$so"
    done
done

cp -r android/res/. "$W/res/"
python3 android/make_icon.py "$W/res"
"$BT/aapt2" compile --dir "$W/res" -o "$W/res.zip"
debuggable=(); [[ $KIND == debug ]] && debuggable=(--debug-mode)
"$BT/aapt2" link -o "$W/base.apk" -I "$JAR" --manifest android/AndroidManifest.xml --java "$W/gen" --min-sdk-version $MIN \
    --target-sdk-version $TARGET --version-code "$CODE" --version-name "$NAME" "${debuggable[@]}" "$W/res.zip"
find "$SDL/android-project/app/src/main/java" android/java "$W/gen" -name '*.java' >"$W/sources"
"$JAVA/javac" -nowarn -Xlint:-options -source 8 -target 8 -bootclasspath "$JAR:$BT/core-lambda-stubs.jar" -d "$W/classes" @"$W/sources"
"$BT/d8" --release --min-api $MIN --lib "$JAR" --output "$W/root" $(find "$W/classes" -name '*.class')
if grep -rlaF -e "$HOME" -e "$(whoami)" "$W/root" "$W/base.apk"; then echo "a path or name of this PC is in the app (the files above)" >&2; exit 1; fi
python3 android/pack_apk.py "$W/base.apk" "$W/unsigned.apk" "$W/root"
"$BT/zipalign" -f -P 16 4 "$W/unsigned.apk" "$W/aligned.apk"

if [[ ! -f $KEYS/loop.jks ]]; then
    mkdir -p "$KEYS"; chmod 700 "$KEYS"
    (umask 077; head -c 24 /dev/urandom | base64 | tr -d '/+=\n' >"$KEYS/loop.pass")
    "$JAVA/keytool" -genkeypair -keystore "$KEYS/loop.jks" -alias ffd -keyalg RSA -keysize 3072 -validity 18250 -dname "CN=FFD Pixel Remaster" \
        -storepass:file "$KEYS/loop.pass" -keypass:file "$KEYS/loop.pass"
fi
"$BT/apksigner" sign --ks "$KEYS/loop.jks" --ks-pass "file:$KEYS/loop.pass" --v4-signing-enabled false --out "$B/ffd-$KIND.apk" "$W/aligned.apk"
"$BT/apksigner" verify --min-sdk-version $MIN "$B/ffd-$KIND.apk"
rm -f "$W/unsigned.apk" "$W/aligned.apk"
ls -l "$B/ffd-$KIND.apk"
