#!/usr/bin/env bash
# emu_ready.sh PORT SKIN APK [emulator switches...]: an ffd35 emulator of that screen size (e.g. 1080x2400) with ANGLE and the APK, ready for tests.
# Without a camera cutout and round corners (the picture equals the PC's); CUTOUT=1 keeps the profile's (128 px, corners 28).
# GPU mode host: four times faster than emu_start.sh's swangle and the same pictures.
export EMU_GPU=${EMU_GPU:-host}
cd "$(dirname "$0")/.." || exit 1
port=$1 skin=$2 apk=$3; shift 3; s=emulator-$port; A=${ANDROID_HOME:-$HOME/Android/sdk}/platform-tools/adb
android/emu_start.sh "${AVD:-ffd35}" "$port" -read-only -skin "$skin" "$@" || exit 1
"$A" -s "$s" root >/dev/null; sleep 2; timeout 30 "$A" -s "$s" wait-for-device
for i in $(seq 20); do "$A" -s "$s" shell pm path android >/dev/null 2>&1 && break; sleep 1; done
"$A" -s "$s" shell 'settings put global angle_gl_driver_selection_pkgs com.ffd.pixelremaster; settings put global angle_gl_driver_selection_values angle
 settings put secure immersive_mode_confirmations confirmed; settings put system accelerometer_rotation 0'
"$A" -s "$s" install -r -t "$apk" | tail -1
# (all files access as after the first start's page, which would stand before every test; ACCESS=ask: not yet given)
[ "${ACCESS-}" = ask ] || "$A" -s "$s" shell appops set --uid com.ffd.pixelremaster MANAGE_EXTERNAL_STORAGE allow
# (the system enables its profile's overlay some seconds after the boot: until it stays off)
cut() { "$A" -s "$s" shell dumpsys window displays | grep -m1 -c 'mDisplayCutout=DisplayCutout{insets=Rect(0, 0 - 0, 0)'; }
[ -n "${CUTOUT-}" ] || for i in $(seq 15); do
    "$A" -s "$s" shell cmd overlay disable com.android.internal.emulation.pixel_6; sleep 1; [ "$(cut)" = 1 ] && sleep 1 && [ "$(cut)" = 1 ] && break
done
echo "ready: cutout free $(cut)"
