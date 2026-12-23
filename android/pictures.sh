#!/usr/bin/env bash
# pictures.sh -- the same short plays on the PC build (Linux, offscreen) and in the emulator, the pictures compared at the same ticks.
#
# usage: android/pictures.sh pc [SIZE]            the PC's pictures (build/release/ffd; default 1280x720, the emulator's screen)
#        android/pictures.sh gles1                the same with the Linux GLES 1.1 build (cmake -B build/gles1 -DFFD_GLES1=ON), compared with pc
#        android/pictures.sh emu SERIAL [PLAY...]  the plays in the emulator (the debug APK installed), then the comparison
# Plays: title, field, world (the 3D-able world map), battle. Output: build/android/pics/{pc,SERIAL}/<play>/.
set -uo pipefail
cd "$(dirname "$0")/.."
O=$PWD/build/android/pics; mkdir -p "$O"
declare -A ARG=([title]="--scene game" [field]="--scene field --map 400 --pos 16,30 --no-encounters --party 0,6,1,7"
                [world]="--scene field --map 1 --no-encounters" [battle]="--scene field --battle 1")
play() {
    case $1 in
        title) printf '%s\n' '40 screenshot se.png' '400 screenshot title.png' '420 press start' '470 screenshot title_menu.png' '480 press down 60' \
                   '560 press up' '680 press up' '690 press confirm' '1240 screenshot opening.png' '1250 quit' ;;
        field) printf '%s\n' '60 screenshot field.png' '70 key up down' '130 key up up' '140 screenshot walked.png' '160 press menu' \
                   '240 screenshot menu.png' '250 press down' '270 press confirm' '330 screenshot menu2.png' '340 quit' ;;
        world) printf '%s\n' '60 screenshot world.png' '70 key left down' '110 key left up' '150 screenshot world_walk.png' '160 quit' ;;
        battle) for f in $(seq 60 20 600); do echo "$f press confirm"; done
                printf '%s\n' '30 screenshot battle_in.png' '110 screenshot battle.png' '320 screenshot battle_hit.png' '610 quit' ;;
    esac
}
if [[ ${1-} == pc || ${1-} == gles1 ]]; then
    bin=release; [[ $1 == gles1 ]] && bin=gles1
    for p in "${!ARG[@]}"; do
        ( d=$O/$1/$p; rm -rf "$d"; mkdir -p "$d"; play "$p" | sed "s#screenshot #screenshot $d/#" >"$d/replay.txt"
          FFD_SAVE_DIR=$d/save/ SDL_VIDEODRIVER=offscreen ./build/$bin/ffd ${ARG[$p]} --mute --size "${2:-1280x720}" --replay "$d/replay.txt" >"$d/log.txt" 2>&1
          echo "$1 $p: exit $?, $(find "$d" -name '*.png' | wc -l) pictures" ) &
    done
    wait
    [[ $1 == gles1 ]] && for s in "$O"/pc/*/*.png; do python3 android/emu.py compare "$s" "${s/\/pc\//\/gles1\/}"; done
    exit 0
fi
serial=${2:?emu SERIAL}; shift 2; [[ $# -gt 0 ]] || set -- title field world battle
for p in "$@"; do
    d=$O/$serial/$p; rm -rf "$d"; mkdir -p "$d"; play "$p" >"$d/replay.txt"
    python3 android/emu.py run "$serial" "$d" -- ${ARG[$p]} --mute --replay "$d/replay.txt" || { echo "FAIL $p"; tail -3 "$d/log.txt"; }
    grep -E "^frames:" "$d/log.txt"
    for s in "$d"/*.png; do [[ -f $s ]] && python3 android/emu.py compare "$O/pc/$p/$(basename "$s")" "$s"; done
done
