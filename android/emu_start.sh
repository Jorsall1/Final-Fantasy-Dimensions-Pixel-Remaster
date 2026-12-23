#!/usr/bin/env bash
# emu_start.sh AVD PORT [emulator switches...]: starts an emulator without a window (KVM), ends when it has booted or died.
# Its pid: build/android/emu_<PORT>.pid (with -read-only one AVD can run several times, each on a port of its own); stop only that one.
export ANDROID_HOME=${ANDROID_HOME:-$HOME/Android/sdk}; export ANDROID_SDK_ROOT=$ANDROID_HOME; A=$ANDROID_HOME/platform-tools/adb
B=$(cd "$(dirname "$0")/.." && pwd)/build/android; avd=$1 port=$2; shift 2
# (swiftshader_indirect: the emulator program crashes on GLES 1.1, a null function in its translator)
[ -w /dev/kvm ] || { echo "no KVM"; exit 1; }
cd "$B" || exit 1
setsid nohup "$ANDROID_HOME/emulator/emulator" -avd "$avd" -port "$port" -no-window -no-audio -no-snapshot -no-boot-anim -accel on -no-metrics \
    -gpu "${EMU_GPU:-swangle}" "$@" >"emu_$port.log" 2>&1 </dev/null &
p=$!; echo $p >"emu_$port.pid"; t0=$SECONDS
while kill -0 $p 2>/dev/null; do
    [ "$("$A" -s "emulator-$port" shell getprop sys.boot_completed 2>/dev/null | tr -d '\r')" = 1 ] && { echo "$avd booted after $((SECONDS-t0)) s"; exit 0; }
    [ $((SECONDS-t0)) -gt 300 ] && { echo "$avd not booted in 5 min"; exit 1; }
    sleep 1
done
echo "$avd died"; tail -5 "emu_$port.log"; exit 1
