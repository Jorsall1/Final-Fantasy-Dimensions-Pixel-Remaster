#!/usr/bin/env bash
# record_check.sh -- what screen recorders see of the Windows build in borderless full screen (PHASE2.md T13), on the real PC: the game
# walks in front for some seconds while tools/win/capture_probe.cpp records with Desktop Duplication and Windows Graphics Capture.
# It covers the user's screen: run it only when the window or present code changed, never while a game runs (it looks and stops).
#
# usage: tools/win/record_check.sh <folder of ffd.exe + SDL2.dll (the assets: the export folder)> <run>...
#   run: walk | start | focus | esc, or canary-<run> (FFD_SCREEN_EXTRA=0: the old window of exactly the screen's size)
#   walk: the hero walks; start: from before the start until the title; focus: walking, the front changes four times; esc: the picture on the
#   screen against the game's own screenshot, pixel for pixel, then Esc to the window and back.
set -uo pipefail
cd "$(dirname "$0")/../.."
EXE_DIR=$1; shift
PROBE=build/win/capture_probe.exe
mkdir -p build/win
[[ $PROBE -nt tools/win/capture_probe.cpp ]] || x86_64-w64-mingw32-g++ -std=c++17 -O2 -Wall -static tools/win/capture_probe.cpp -o $PROBE \
    -ld3d11 -ldxgi -lruntimeobject -lole32 -lwinmm -luser32 || exit 1
T=$(wslpath "$(cd /mnt/c && cmd.exe /c 'echo %LOCALAPPDATA%' 2>/dev/null | tr -d '\r')")/Temp/ffd-record
mkdir -p "$T/saves"
cp -f $PROBE "$T/"
tasklist.exe | grep -qiE '^(ffd|obs64)' && { echo "record check: the game or OBS runs: stop"; exit 1; }
who=$("$T/capture_probe.exe" --who | tr -d '\r')
echo "$who"
[[ "$who" == *"(full screen)"* && "$who" != *explorer.exe* ]] && { echo "record check: a full-screen program is in front: stop"; exit 1; }
for c in $(seq 10 60 12000); do echo "$c press right 28"; echo "$((c + 30)) press left 28"; done >"$T/plan-walk.txt"
for r in "$@"; do
    extra=1; kind=${r#canary-}
    [[ "$r" == canary-* ]] && extra=0
    extra=${FFD_SCREEN_EXTRA_TRY:-$extra}
    args=(--scene field --map 1 --no-encounters --pacing-test --replay "$(wslpath -w "$T/plan-walk.txt")") secs=8 focus=-
    case $kind in
        start) args=(); secs=13 ;;
        focus) secs=12 focus=3000,4500,7000,8500 ;;
    esac
    shot=0
    if [[ $kind == esc ]]; then
        # (stands still: the screen and the game's own screenshot are the same picture; then Esc to the window and back)
        printf '%s\n' "150 screenshot $(wslpath -m "$T/esc.png")" '210 escape' '300 escape' '420 quit' >"$T/plan-esc.txt"
        args=(--scene field --map 1 --no-encounters --pacing-test --replay "$(wslpath -w "$T/plan-esc.txt")") secs=8 shot=3600
    fi
    rm -f "$T/$r".*
    echo "== $r (extra $extra)"
    (cd /mnt/c/Users/you/Desktop/FFD-pixel-remaster && CAPTURE_SHOT_MS=$shot FFD_SCREEN_EXTRA=$extra FFD_SAVE_DIR=$(wslpath -w "$T/saves") WSLENV=CAPTURE_SHOT_MS:FFD_SCREEN_EXTRA:FFD_SAVE_DIR \
        timeout 60 "$T/capture_probe.exe" "$(wslpath -w "$T/$r")" $((secs + 2)) $focus "$(wslpath -w "$EXE_DIR/ffd.exe")" \
        "${args[@]}" --mute --vsync --fullscreen --run-seconds $secs --frame-log "$(wslpath -w "$T/$r.frames")" --log "$(wslpath -w "$T/$r.log")") 2>&1 | tr -d '\r' | tee "$T/$r.report"
    python3 - "$T/$r.frames" <<'P'
import sys
r = [l.split(",") for l in open(sys.argv[1]).read().split()[1:]]
t = [float(x[1]) for x in r]

skip = [b - a for a, b in zip(t, t[1:]) if a - t[0] > 1500]
skip.sort()
if skip:
    q = lambda p: skip[min(len(skip) - 1, int(p * len(skip)))]
    print("frames: %d after 1.5 s, ms between: median %.2f, 1%% %.2f, 99%% %.2f, longest %.2f" % (len(skip), q(.5), q(.01), q(.99), skip[-1]))
P
    grep -E "^(window|video: vsync)" "$T/$r.log" | tr -d '\r'
    [[ $kind == esc ]] && python3 - "$T/esc.png" "$T/$r.dxgi.full" <<'P'
import struct, sys
import numpy as np
from PIL import Image
a = np.asarray(Image.open(sys.argv[1]).convert("RGB")).astype(int)
b = open(sys.argv[2], "rb").read()
w, h = struct.unpack_from("<2I", b)
b = np.frombuffer(b, np.uint8, w * h * 4, 8).reshape(h, w, 4)[:, :, 2::-1].astype(int)
if a.shape != b.shape: sys.exit("picture: FAILED -- the game %s, the screen %s" % (a.shape, b.shape))
d = np.abs(a - b).max(2) > 2
# (not the game's: Windows' thin border round a captured screen, the frame-rate overlay in the corner, the mouse pointer)
d[:6] = d[-6:] = False
d[:, :6] = d[:, -6:] = False
d[: h // 6, : w // 5] = False
ys, xs = np.nonzero(d)
pointer = d.any() and xs.max() - xs.min() < 64 and ys.max() - ys.min() < 64
print("picture: %s -- %dx%d, %d pixels differ%s" % ("ok" if pointer or not d.any() else "FAILED", w, h, d.sum(), " (the mouse pointer)" if pointer else ""))
P
done
