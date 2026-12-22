#!/usr/bin/env bash
# windows_start_check.sh -- starts the exported ffd.exe on the real Windows through WSL interop (CLAUDE.md, final check (17)):
# muted, in a small window, with a save folder of its own (never the player's saves or config), one map and one battle; it must
# quit by itself with exit code 0. About half a minute. Run it after tools/build_windows.sh.
#
# --step4 (Milestone 168, PHASE2.md STEP 4 "on the Windows build"): also one STEP 4 replay on the real ffd.exe -- s4_kb_item (the Item
# page with the keyboard's keys through SDL's key events), its field trace checked against the original under the emulator here
# (tools/step4_menus.py --check, emu_fieldtick); no screenshots, every file in the check's own Temp folder.
#
# usage: tools/windows_start_check.sh [--step4] [folder of ffd.exe]
set -uo pipefail
STEP4=0
[[ "${1-}" == "--step4" ]] && { STEP4=1; shift; }
EXE_DIR=${1:-/mnt/c/Users/you/Desktop/FFD-pixel-remaster}
TMP_DIR=$(wslpath "$(cmd.exe /c 'echo %LOCALAPPDATA%' 2>/dev/null | tr -d '\r')")/Temp/ffd-start-check
[[ -x "$EXE_DIR/ffd.exe" ]] || { echo "windows start check: no $EXE_DIR/ffd.exe"; exit 1; }
rm -rf "$TMP_DIR"
mkdir -p "$TMP_DIR/saves"
bad=0
one() {  # one <name> <the log line that must be there> args...
    local name=$1 want=$2 log="$TMP_DIR/$1.log" rc=0
    shift 2
    (cd "$EXE_DIR" && FFD_LOG_FULL=1 FFD_SAVE_DIR=$(wslpath -w "$TMP_DIR/saves") WSLENV="FFD_LOG_FULL:FFD_SAVE_DIR${WSLENV:+:$WSLENV}" \
        timeout 90 ./ffd.exe "$@" --windowed --size 480x270 --mute --log "$(wslpath -w "$log")") >"$TMP_DIR/$name.out" 2>&1 || rc=$?
    cat "$TMP_DIR/$name.out" "$log" 2>/dev/null | tr -d '\r' >"$TMP_DIR/$name.all"
    if [[ $rc -ne 0 ]] || ! grep -qF "$want" "$TMP_DIR/$name.all"; then
        echo "FAIL windows start check: $name (exit $rc, '$want')"
        tail -5 "$TMP_DIR/$name.all"
        bad=1
    else
        echo "ok   windows start check: $name (exit 0)"
    fi
}
one map "scene: Field" --scene field --map 600 --no-encounters --auto-quit 600
one battle "battle: formation 1" --scene field --battle 1 --auto-quit 900
# (M176, T91) The exported folder holds every file the loaders / tables pick: ffd.exe's own --dump-art-sources (every main.obb picture
# as the PC's loader takes it: every hero x job x colour set's sheet ...) = the Linux build's from the repo's assets, column for column.
ROOT=$(cd "$(dirname "$0")/.." && pwd)
LINUX_FFD=""
for b in "$ROOT/build/debug/ffd" "$ROOT/build/release/ffd" "$ROOT/build/ffd"; do [[ -x $b ]] && { LINUX_FFD=$b; break; }; done
rc=0
(cd "$EXE_DIR" && FFD_SAVE_DIR=$(wslpath -w "$TMP_DIR/saves") WSLENV="FFD_SAVE_DIR${WSLENV:+:$WSLENV}" \
    timeout 120 ./ffd.exe --mute --dump-art-sources "$(wslpath -w "$TMP_DIR/dump_win.tsv")") >"$TMP_DIR/dump_win.out" 2>&1 || rc=$?
if [[ -n $LINUX_FFD ]]; then
    (cd "$ROOT" && SDL_VIDEODRIVER=offscreen ASAN_OPTIONS=detect_leaks=0 FFD_SAVE_DIR="$TMP_DIR/saves_linux" timeout 300 "$LINUX_FFD" --mute \
        --dump-art-sources "$TMP_DIR/dump_linux.tsv") >"$TMP_DIR/dump_linux.out" 2>&1
    # (the file as the folder names it: ffd.exe writes its folder's absolute path before assets/)
    norm() { awk -F'\t' 'BEGIN { OFS = "\t" } { gsub(/\\/, "/", $3); sub(/^.*\/?assets\//, "assets/", $3); print $1, $2, $3, $4, $5 }'; }
    tr -d '\r' <"$TMP_DIR/dump_win.tsv" 2>/dev/null | norm >"$TMP_DIR/dump_win.cut"
    norm <"$TMP_DIR/dump_linux.tsv" >"$TMP_DIR/dump_linux.cut" 2>/dev/null
    nwin=$(grep -c . "$TMP_DIR/dump_win.cut"); nand=$(awk -F'\t' '$2 == "android"' "$TMP_DIR/dump_win.cut" | grep -c .)
    if [[ $rc -eq 0 && $nwin -gt 1000 ]] && cmp -s "$TMP_DIR/dump_win.cut" "$TMP_DIR/dump_linux.cut"; then
        echo "ok   windows start check: art (ffd.exe's $nwin pictures from the exported folder = the repo's: $nand stay Android by the art table)"
    else
        echo "FAIL windows start check: art (exit $rc, $nwin pictures; the exported folder's picks differ from the repo's -- folder_clean.py --merge):"
        diff "$TMP_DIR/dump_linux.cut" "$TMP_DIR/dump_win.cut" | head -6
        bad=1
    fi
else
    echo "FAIL windows start check: art (no Linux build to compare with)"; bad=1
fi
if [[ $STEP4 -eq 1 ]]; then
    S4="$TMP_DIR/s4"
    mkdir -p "$S4"
    python3 "$ROOT/tools/step4_menus.py" --write "$S4" >"$S4/list.txt"
    IFS='|' read -r _ envs args < <(grep '^s4_kb_item|' "$S4/list.txt")
    grep -v ' screenshot ' "$S4/s4_kb_item.txt" >"$S4/s4_kb_item.win.txt"
    rc=0
    # shellcheck disable=SC2086
    (cd "$EXE_DIR" && FFD_SAVE_DIR=$(wslpath -w "$TMP_DIR/saves") FFD_ORIGINAL=1 FFD_MENU_OPS=1 FFD_VPAD=$(wslpath -w "$S4/s4_kb_item.keys") \
        FFD_FIELD_TRACE=$(wslpath -w "$S4/s4_kb_item.ft") WSLENV="FFD_SAVE_DIR:FFD_ORIGINAL:FFD_MENU_OPS:FFD_VPAD:FFD_FIELD_TRACE${WSLENV:+:$WSLENV}" \
        timeout 120 ./ffd.exe --scene field --no-encounters $args --replay "$(wslpath -w "$S4/s4_kb_item.win.txt")" --windowed --size 480x270 \
        --mute --log "$(wslpath -w "$S4/s4_kb_item.winlog")") >"$S4/s4_kb_item.out" 2>&1 || rc=$?
    cat "$S4/s4_kb_item.out" "$S4/s4_kb_item.winlog" 2>/dev/null | tr -d '\r' >"$S4/s4_kb_item.log"
    tr -d '\r' <"$S4/s4_kb_item.ft" >"$S4/s4_kb_item.ft.lf" && mv "$S4/s4_kb_item.ft.lf" "$S4/s4_kb_item.ft"
    env -u LD_PRELOAD PYTHONPATH="$ROOT/build/pylib:$ROOT/tools/parity" python3 "$ROOT/tools/parity/emu_fieldtick.py" \
        "$ROOT/orig/android/lib/arm64-v8a/libjniproxy.so" "$ROOT/orig/android/assets/main.obb" "$S4/s4_kb_item.ft" >"$S4/emu_fieldtick_s4_kb_item.log" 2>&1
    if [[ $rc -eq 0 ]] && env -u LD_PRELOAD PYTHONPATH="$ROOT/build/pylib" python3 "$ROOT/tools/step4_menus.py" --check "$S4" --only s4_kb_item; then
        echo "ok   windows start check: step4 s4_kb_item (exit 0, = the original's)"
    else
        echo "FAIL windows start check: step4 s4_kb_item (exit $rc)"
        tail -5 "$S4/s4_kb_item.log"
        bad=1
    fi
fi
[[ -z "$(find "$TMP_DIR/saves" -name 'ffd.log' 2>/dev/null)" ]] || true
exit $bad
