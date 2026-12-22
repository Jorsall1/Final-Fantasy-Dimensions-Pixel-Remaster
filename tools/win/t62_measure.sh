#!/usr/bin/env bash
# t62_measure.sh -- T62 (Milestone 173): no stutter in long play on the PC (PHASE2.md T62). The exported ffd.exe on the real PC (borderless,
# VSync On, muted, its own save folder in the temp folder: never the player's saves or config), at FPS Cap uncapped / 60 / 120, two legs each:
#   castle  Castle Lux (map 600): the statue event, the stairs -> map 700 (a map change), walking with encounters on (battles in / out), the menu
#   world   the world map: a battle at once (in / out), walking on the tilted world map, the menu
# Beside each run tools/win/capture_probe.exe (Desktop Duplication only: CAPTURE_DXGI_ONLY) logs every picture Windows puts on the screen with
# its present counter; the game writes its frame log (--pacing-test: the real clock) and its scene changes. tools/win/t62_check.py judges
# both (calibration, the gates of PHASE2.md T62 (c)). The window shows on the screen during the runs (~4 minutes); it waits for a quiet
# machine (no run_tests / sweep / ffd.exe) first.
# usage: tools/win/t62_measure.sh [folder of ffd.exe] [caps, default "uncapped 60 120"] [legs, default "castle world"]
set -uo pipefail
cd "$(dirname "$0")/../.."
EXE_DIR=${1:-/mnt/c/Users/you/Desktop/FFD-pixel-remaster}
CAPS=${2:-uncapped 60 120}
LEGS=${3:-castle world}
PROBE=build/win/capture_probe.exe
mkdir -p build/win
[[ $PROBE -nt tools/win/capture_probe.cpp ]] || x86_64-w64-mingw32-g++ -std=c++17 -O2 -Wall -static tools/win/capture_probe.cpp -o $PROBE \
    -ld3d11 -ldxgi -lruntimeobject -lole32 -lwinmm -luser32 || exit 1
[[ -x "$EXE_DIR/ffd.exe" ]] || { echo "t62: no $EXE_DIR/ffd.exe"; exit 1; }
T=$(wslpath "$(cd /mnt/c && cmd.exe /c 'echo %LOCALAPPDATA%' 2>/dev/null | tr -d '\r')")/Temp/ffd-t62
rm -rf "${T:?}"; mkdir -p "$T"
cp -f $PROBE "$T/"
# A quiet machine (PHASE2.md T62 (e)): no test pool, sweep or game running.
for i in $(seq 1 60); do
    busy=$(pgrep -f '^(/usr/bin/)?(bash|python3) [^ ]*(run_tests\.sh|battle_sweep\.py|event_sweep\.py)' | head -1)
    tasklist.exe 2>/dev/null | grep -qi '^ffd.exe' && busy=ffd
    [[ -z "$busy" ]] && break
    echo "t62: waiting for a quiet machine ($busy)"; sleep 10
done
[[ -z "${busy:-}" ]] || { echo "t62: the machine is not quiet: stop"; exit 1; }
hz=240  # (the user's laptop; the frames per tick of each cap from it: the replay counts frames)
for cap in $CAPS; do
    case $cap in uncapped) k=$((hz / 30)) ;; *) k=$((cap / 30)) ;; esac
    for leg in $LEGS; do
        n="${cap}_$leg"; mkdir -p "$T/$n"
        printf 'fps_cap = %s\nvsync = on\nscreen = borderless\n' "$cap" >"$T/$n/config.ini"
        # (the plan in 30 Hz ticks, times k frames)
        if [[ $leg == castle ]]; then
            secs=58
            args=(--scene field --map 600 --flag 1:151=1 --start-event 7)
            { for t in $(seq 30 12 750); do echo "$((t * k)) press confirm"; done
              echo "$((860 * k)) press left $((6 * k))"
              for t in $(seq 960 80 1500); do echo "$((t * k)) press left $((36 * k))"; echo "$(((t + 40) * k)) press right $((36 * k))"; done
              for t in $(seq 970 15 1520); do echo "$((t * k)) press confirm"; done
              echo "$((1560 * k)) press menu"; echo "$((1620 * k)) press down"; echo "$((1640 * k)) press cancel"; echo "$((1660 * k)) press cancel"
              echo "$((1720 * k)) quit"; } | sort -n >"$T/$n/plan.txt"
        else
            secs=42
            args=(--scene field --battle 1)
            { for t in $(seq 60 12 700); do echo "$((t * k)) press confirm"; done
              echo "$((760 * k)) press right $((90 * k))"; echo "$((860 * k)) press down $((90 * k))"
              echo "$((980 * k)) press menu"; echo "$((1040 * k)) press cancel"; echo "$((1060 * k)) press cancel"
              echo "$((1200 * k)) quit"; } | sort -n >"$T/$n/plan.txt"
        fi
        echo "== $n (k $k)"
        (cd "$EXE_DIR" && CAPTURE_DXGI_ONLY=1 FFD_LOG_FULL=1 FFD_SAVE_DIR=$(wslpath -w "$T/$n") FFD_MEASURE_ROWS=1 \
            WSLENV="CAPTURE_DXGI_ONLY:FFD_LOG_FULL:FFD_SAVE_DIR:FFD_MEASURE_ROWS${WSLENV:+:$WSLENV}" \
            timeout $((secs + 40)) "$T/capture_probe.exe" "$(wslpath -w "$T/$n/probe")" $((secs + 4)) - "$(wslpath -w "$EXE_DIR/ffd.exe")" \
            --pacing-test --run-seconds $secs "${args[@]}" --mute --replay "$(wslpath -w "$T/$n/plan.txt")" \
            --frame-log "$(wslpath -w "$T/$n/frames.csv")" --log "$(wslpath -w "$T/$n/game.log")") >"$T/$n/probe.out" 2>&1
        mkdir -p "build/win/t62/$n"
        cp -f "$T/$n/frames.csv" "$T/$n/game.log" "$T/$n/probe.dxgi.times" "$T/$n/probe.out" "$T/$n/plan.txt" "build/win/t62/$n/" 2>/dev/null
        python3 tools/win/t62_check.py "build/win/t62/$n" --cap "$cap" | tee "build/win/t62/$n/check.txt"
    done
done
