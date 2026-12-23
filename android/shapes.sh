#!/usr/bin/env bash
# shapes.sh [OUT] -- the Android version's pictures in every screen shape on Linux (FFD_PHONE=1), one sheet per scene.
cd "$(dirname "$0")/.." || exit 1
O=${1:-$PWD/build/android/shapes}; mkdir -p "$O"; export SDL_VIDEODRIVER=offscreen FFD_PHONE=1 FFD_ORIGINAL=
# 16:9 18:9 19.5:9 20:9 21:9 16:10 4:3 1:1, a foldable's inner screen, and handhelds
SIZES=${SIZES:-1920x1080 1280x720 2160x1080 2340x1080 2400x1080 2520x1080 1920x1200 1280x960 640x480 720x720 1080x1080 2208x1840}
declare -A ARG=([title]="--scene game" [field]="--scene field --map 400 --pos 16,30 --no-encounters --party 0,6,1,7" [world]="--scene field --map 1 --no-encounters"
                [battle]="--scene field --battle 1" [shop]="--scene field --map 2517 --pos 4,6 --gil 5000 --no-encounters"
                [card]="--scene field --chapter 4 --map 208 --start-event 2 --no-encounters" [credits]="--scene field --chapter 14 --map 1426 --no-encounters"
                [spell]="--scene field --battle 5 --party 1 --magic 1,2,3,25,26,27")
play() { case $1 in
    title) printf '%s\n' '400 screenshot title' '420 press start' '470 screenshot title_menu' '480 press up' '500 press confirm' '560 screenshot settings' '561 quit' ;;
    field) printf '%s\n' '90 screenshot field' '160 press menu' '240 screenshot menu' '250 press down' '270 press confirm' '330 screenshot menu2' '340 quit' ;;
    world) printf '%s\n' '60 screenshot world' '61 quit' ;;
    battle) printf '%s\n' '30 screenshot battle_in' '110 screenshot battle' '111 quit' ;;
    shop) printf '%s\n' '60 press up' '80 press confirm' '160 press confirm' '260 press confirm' '360 screenshot shop' '361 quit' ;;
    card) printf '%s\n' '300 press confirm' '580 screenshot card' '581 quit' ;;
    credits) printf '%s\n' '300 screenshot credits' '301 quit' ;;
    spell) printf '%s\n' '320 screenshot spell_in' '442 press down' '450 press confirm' '458 press down' '462 press down' '466 press down' '468 screenshot spells' '470 press confirm' \
                  '476 press confirm' '538 screenshot spell_cast' '614 screenshot spell_hit' '615 quit' ;;
esac; }
one() { local z=$1 p=$2 d=$O/$1/$2; rm -rf "$d"; mkdir -p "$d"
    play "$p" | sed -E "s#screenshot (.*)#screenshot $d/\1.png#" >"$d/replay.txt"
    FFD_SAVE_DIR=$d/save/ timeout 100 ./build/release/ffd ${ARG[$p]} --mute --windowed --size "$z" --replay "$d/replay.txt" >"$d/log.txt" 2>&1 || echo "FAIL $z $p"; }
export -f one play; export O; declare -p ARG >"$O/args.sh"
for z in $SIZES; do for p in ${PLAYS:-"${!ARG[@]}"}; do echo "$z $p"; done; done | xargs -P 8 -L 1 bash -c 'source "$O/args.sh"; one "$0" "$1"'
find "$O" -name '*.png' -path '*x*' | wc -l
