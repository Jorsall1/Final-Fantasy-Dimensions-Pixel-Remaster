#!/usr/bin/env bash
# settings_measure.sh -- T10 (Milestone 150): the Display rows measured on the real PC (PHASE2.md T10, "every setting verified to work").
# Starts the exported ffd.exe through WSL interop 12 times (~4 s each, muted, its own save folder: never the player's saves or config):
# Screen Borderless / Windowed x FPS Cap 60 / 120 / Uncapped x VSync On / Off, each from a config.ini read as at a normal start
# (FFD_MEASURE_ROWS=1) with --pacing-test (the real clock). Prints the table: the window the game opened, the swap interval the driver
# took, the pictures a second and the logic steps a second, and the result:
#   FPS Cap 60 / 120: that rate (+-3 %; with VSync On: the cap's whole number of refreshes, game/frame_cap), Uncapped + VSync On: the
#   monitor's rate; Uncapped + VSync Off: above the monitor's rate, or "not testable here, forced by the driver" when the driver keeps the
#   swap interval at 1 (never "passed"); every run 30 logic steps a second (+-1); Borderless = the monitor's resolution, Windowed = 960x540.
# The ffd.exe window shows on the screen for these ~50 s (a measurement that needs the real PC: CLAUDE.md, as few and as short as possible).
#
# usage: tools/win/settings_measure.sh [folder of ffd.exe] [> table]
set -uo pipefail
EXE_DIR=${1:-/mnt/c/Users/you/Desktop/FFD-pixel-remaster}
TMP_DIR=$(wslpath "$(cmd.exe /c 'echo %LOCALAPPDATA%' 2>/dev/null | tr -d '\r')")/Temp/ffd-settings-measure
[[ -x "$EXE_DIR/ffd.exe" ]] || { echo "settings measure: no $EXE_DIR/ffd.exe"; exit 1; }
rm -rf "${TMP_DIR:?}"
mkdir -p "$TMP_DIR"
printf '10 press right 100000\n' >"$TMP_DIR/walk.txt"
for scr in borderless windowed; do
    for cap in 60 120 uncapped; do
        for vs in on off; do
            n="${scr}_${cap}_${vs}"
            mkdir -p "$TMP_DIR/$n"
            printf 'fps_cap = %s\nvsync = %s\nscreen = %s\nwindow_size = 960x540\n' "$cap" "$vs" "$scr" >"$TMP_DIR/$n/config.ini"
            (cd "$EXE_DIR" && FFD_SAVE_DIR=$(wslpath -w "$TMP_DIR/$n") FFD_MEASURE_ROWS=1 WSLENV="FFD_SAVE_DIR:FFD_MEASURE_ROWS${WSLENV:+:$WSLENV}" \
                timeout 60 ./ffd.exe --pacing-test --run-seconds 4 --scene field --no-encounters --mute --replay "$(wslpath -w "$TMP_DIR/walk.txt")" \
                --log "$(wslpath -w "$TMP_DIR/$n.log")") >"$TMP_DIR/$n.out" 2>&1
            echo "rc=$?" >>"$TMP_DIR/$n.out"
        done
    done
done
python3 - "$TMP_DIR" <<'PY'
import os, re, sys
d = sys.argv[1]
bad = 0
print(f'{"screen":<10} {"cap":<8} {"vsync":<5} {"window":<28} {"swap":<4} {"Hz":>4} {"fps":>7} {"steps/s":>7}  result')
for scr in ('borderless', 'windowed'):
    for cap in ('60', '120', 'uncapped'):
        for vs in ('on', 'off'):
            n = f'{scr}_{cap}_{vs}'
            t = ''
            for f in (f'{d}/{n}.log', f'{d}/{n}.out'):
                if os.path.exists(f):
                    t += open(f, errors='replace').read().replace('\r', '')
            win = re.search(r'^window: (.*?) \(', t, re.M)
            vline = re.search(r'^video: vsync \w+ \(swap interval (-?\d+)\), display (\d+) Hz', t, re.M)
            fps = re.search(r'^pacing: rendered ([\d.]+) fps', t, re.M)
            steps = re.search(r'^pacing: ([\d.]+) logic ticks per real second', t, re.M)
            si, hz = (int(vline.group(1)), int(vline.group(2))) if vline else (None, 0)
            f = float(fps.group(1)) if fps else 0.0
            r = float(steps.group(1)) if steps else 0.0
            w = win.group(1) if win else '-'
            res, why = True, []
            if not (29 <= r <= 31):
                res = False; why.append('logic rate')
            if scr == 'windowed' and '960x540' not in w:
                res = False; why.append('window size')
            if scr == 'borderless' and 'borderless' not in w:
                res = False; why.append('not borderless')
            if cap in ('60', '120'):
                want = float(cap)
                if not abs(f - want) <= 0.03 * want:
                    res = False; why.append(f'fps not {cap}')
                verdict = 'ok' if res else 'FAIL ' + ', '.join(why)
            elif vs == 'on' or si != 0:
                if vs == 'off' and si != 0:  # the driver kept VSync on
                    verdict = 'not testable here, forced by the driver (swap interval %d)' % si
                    if not (hz and abs(f - hz) <= 0.05 * hz):
                        verdict += '; FAIL fps not the monitor rate'; res = False
                    elif res is False:
                        verdict += '; FAIL ' + ', '.join(why)
                else:
                    if not (hz and abs(f - hz) <= 0.05 * hz):
                        res = False; why.append('fps not the monitor rate')
                    verdict = 'ok' if res else 'FAIL ' + ', '.join(why)
            else:
                if not (hz and f > hz * 1.05):
                    res = False; why.append('not above the monitor rate')
                verdict = 'ok' if res else 'FAIL ' + ', '.join(why)
            bad += 0 if res else 1
            print(f'{scr:<10} {cap:<8} {vs:<5} {w:<28} {si if si is not None else "-":<4} {hz:>4} {f:>7.1f} {r:>7.2f}  {verdict}')
print(f'settings measure: {bad} failed')
sys.exit(1 if bad else 0)
PY
