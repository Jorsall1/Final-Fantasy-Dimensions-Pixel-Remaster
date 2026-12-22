#!/usr/bin/env bash
# t37_measure.sh -- T37 (Milestone 170): the FPS Cap's rate on the real PC as an overlay sees it (PHASE2.md T37). Starts the exported
# ffd.exe through WSL interop 2 times (~5 s each, muted, its own save folder: never the player's saves or config): borderless, VSync On,
# FPS Cap 60 / 120 (FFD_MEASURE_ROWS=1, --pacing-test: the real clock) and prints each run's time between presents (every present,
# measured at the swap's return): the mean against the rule's n / Hz (within 0.5 %) and the share within 1 ms of the mean (>= 99 %).
# The window shows on the screen for these ~15 s (a measurement that needs the real PC: CLAUDE.md, as few and as short as possible).
# T61 (Milestone 171): the third run, FPS Cap "uncapped" (the pacer's no-sleep path: the driver's vsync paces it), checked from the
# frame log: (a) mean = one refresh within 0.5 %; (b) >= 99 % of frames within 1 ms of one refresh; (c) evenness: frames shown 2+
# refreshes <= 0.5 % and never two in a row, none under half a refresh, the logic at 30.00 ticks/s; prints the worst 5 frame times.
# usage: tools/win/t37_measure.sh [folder of ffd.exe] [caps, default "60 120 uncapped"]
set -uo pipefail
EXE_DIR=${1:-/mnt/c/Users/you/Desktop/FFD-pixel-remaster}
CAPS=${2:-60 120 uncapped}
TMP_DIR=$(wslpath "$(cmd.exe /c 'echo %LOCALAPPDATA%' 2>/dev/null | tr -d '\r')")/Temp/ffd-t37-measure
[[ -x "$EXE_DIR/ffd.exe" ]] || { echo "t37 measure: no $EXE_DIR/ffd.exe"; exit 1; }
rm -rf "${TMP_DIR:?}"; mkdir -p "$TMP_DIR"
printf '10 press right 100000\n' >"$TMP_DIR/walk.txt"
bad=0
for cap in $CAPS; do  # (config.ini's FPS Cap rows: 60 / 120 / uncapped; 30 is no choice)
    n="cap_$cap"; mkdir -p "$TMP_DIR/$n"
    printf 'fps_cap = %s\nvsync = on\nscreen = borderless\nwindow_size = 960x540\n' "$cap" >"$TMP_DIR/$n/config.ini"
    (cd "$EXE_DIR" && FFD_LOG_FULL=1 FFD_SAVE_DIR=$(wslpath -w "$TMP_DIR/$n") FFD_MEASURE_ROWS=1 WSLENV="FFD_LOG_FULL:FFD_SAVE_DIR:FFD_MEASURE_ROWS${WSLENV:+:$WSLENV}" \
        timeout 60 ./ffd.exe --pacing-test --run-seconds 5 --scene field --no-encounters --mute --replay "$(wslpath -w "$TMP_DIR/walk.txt")" \
        --frame-log "$(wslpath -w "$TMP_DIR/$n.csv")" --log "$(wslpath -w "$TMP_DIR/$n.log")") >"$TMP_DIR/$n.out" 2>&1
    t=$(tr -d '\r' <"$TMP_DIR/$n.log")
    hz=$(grep -oP '^video: vsync \w+ \(swap interval -?\d+\), display \K[\d.]+' <<<"$t" | head -1)
    mean=$(grep -oP '^pacing: present interval mean \K[\d.]+' <<<"$t" | head -1)
    near=$(grep -oP '^pacing: present intervals within 1 ms of the mean: \K[\d.]+' <<<"$t" | head -1)
    if [[ $cap == uncapped ]]; then
        clock=$(grep -oP '^pacing: clock \K[\d.]+' <<<"$t" | head -1)
        if ! python3 - "${hz:-0}" "${clock:-0}" "$TMP_DIR/$n.csv" <<'PY'
import csv, sys
hz, clock = float(sys.argv[1]), float(sys.argv[2])
rows = [r for r in csv.DictReader(open(sys.argv[3], newline="")) if float(r["present_ms"]) >= 1000.0]  # (the 1 s warm-up of the pacing lines: the window opens)
d = [float(r["measured_ms"]) for r in rows]
if hz <= 0 or len(d) < 100:
    print("uncapped: no refresh rate (%s Hz) or too few frames (%d): FAIL" % (hz, len(d))); sys.exit(1)
one = 1000.0 / hz
mean = sum(d) / len(d)
near = 100.0 * sum(abs(x - one) <= 1.0 for x in d) / len(d)
long_ = [x >= 1.5 * one for x in d]
two = 100.0 * sum(long_) / len(d)
row = any(a and b for a, b in zip(long_, long_[1:]))
short = sum(x < 0.5 * one for x in d)
ok = abs(mean - one) <= 0.005 * one and near >= 99.0 and two <= 0.5 and not row and short == 0 and abs(clock - 30.0) < 0.05
print("uncapped on %.0f Hz: one refresh %.3f ms, mean %.3f ms, %.2f%% within 1 ms, %.2f%% shown 2+ refreshes%s, %d under half a refresh, "
      "logic %.3f ticks/s, worst 5: %s: %s" % (hz, one, mean, near, two, " (two in a row)" if row else "", short, clock,
                                                ", ".join("%.3f" % x for x in sorted(d)[-5:]), "ok" if ok else "FAIL"))
sys.exit(0 if ok else 1)
PY
        then bad=1; fi
        continue
    fi
    if ! python3 - "$cap" "${hz:-0}" "${mean:-0}" "${near:-0}" <<'PY'
import math, sys
cap, hz, mean, near = (float(x) for x in sys.argv[1:])
r = round(hz)
rate = r if abs(hz - r) < 0.1 else hz
n = max(1, math.floor(rate / cap + 1e-9)) if hz > 0 else 1
want = 1000.0 * n / hz if hz > 0 else 0.0
ok = hz > 0 and abs(mean - want) <= 0.005 * want and near >= 99.0
print(f"cap {cap:.0f} on {hz:.0f} Hz: n {n}, mean {mean:.3f} ms (rule {want:.3f}), {near:.2f}% within 1 ms: {'ok' if ok else 'FAIL'}")
sys.exit(0 if ok else 1)
PY
    then bad=1; fi
done
exit $bad
