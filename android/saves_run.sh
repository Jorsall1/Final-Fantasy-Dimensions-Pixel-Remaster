#!/usr/bin/env bash
# saves_run.sh APK "SERIAL PART..."...: saves.py's parts on several emulators side by side, one log after the other. Exit status 1 when one failed.
cd "$(dirname "$0")/.." || exit 1
apk=$1; shift; O=build/android/saves; mkdir -p $O; rm -f $O/emulator-*.log; pids=()
for g in "$@"; do set -- $g; s=$1; shift; timeout 170 python3 android/saves.py "$s" "$apk" "$@" >"$O/$s.log" 2>&1 & pids+=($!); done
bad=0; for p in "${pids[@]}"; do wait "$p" || bad=1; done
cat $O/emulator-*.log; exit $bad
