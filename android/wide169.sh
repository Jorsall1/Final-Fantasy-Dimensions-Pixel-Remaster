#!/usr/bin/env bash
# wide169.sh [compare] -- Screen Shape 16:9 on Linux: the middle of a phone's screen equals the PC's picture of that size pixel for pixel, (the game's own screenshot: the picture alone; the black bars: android/screens.py on the real screen).
# Canary: the middle read one pixel beside -> must differ.
cd "$(dirname "$0")/.." || exit 1
O=$PWD/build/android/wide169; [[ ${1-} == compare ]] || rm -rf "$O"; mkdir -p "$O"; export SDL_VIDEODRIVER=offscreen FFD_PORT_ROWS=1
play() { case $1 in
    title) printf '%s\n' '420 press start' '470 screenshot a.png' '471 quit' ;;
    field) printf '%s\n' '90 screenshot a.png' '160 press menu' '240 screenshot b.png' '241 quit' ;;
    world) printf '%s\n' '60 screenshot a.png' '61 quit' ;;
    battle) printf '%s\n' '30 screenshot a.png' '110 screenshot b.png' '111 quit' ;;
esac; }
declare -A ARG=([title]="--scene game" [field]="--scene field --map 400 --pos 16,30 --no-encounters --party 0,6,1,7" [world]="--scene field --map 1 --no-encounters" [battle]="--scene field --battle 1")
one() {  # DIR SIZE PLAY PHONE
    mkdir -p "$1/save"; play "$3" | sed "s#screenshot #screenshot $1/#" >"$1/r.txt"
    [[ $4 == 1 ]] && export FFD_PHONE=1 && printf 'screen_shape = 16:9\n' >"$1/save/config.ini"
    FFD_SAVE_DIR=$1/save/ timeout 100 nice ./build/release/ffd ${ARG[$3]} --mute --windowed --size "$2" --replay "$1/r.txt" >"$1/log.txt" 2>&1 || echo "FAIL $1"
}
[[ ${1-} == compare ]] || for p in "${!ARG[@]}"; do
    for z in 1920x1080 2560x1440 2208x1242; do one "$O/pc_${z}_$p" $z $p 0 & done
    for z in 2400x1080 3120x1440 2208x1840 1920x1080; do one "$O/ph_${z}_$p" $z $p 1 & done
    wait
done
python3 - "$O" <<'P'
import glob, sys
import numpy as np
from PIL import Image
O, bad, n, canary, most = sys.argv[1], 0, 0, 0, 0
for ph, pc in (("2400x1080", "1920x1080"), ("3120x1440", "2560x1440"), ("2208x1840", "2208x1242"), ("1920x1080", "1920x1080")):
    for f in sorted(glob.glob(f"{O}/pc_{pc}_*/*.png")):
        a = np.asarray(Image.open(f).convert("RGB")).astype(int); b = np.asarray(Image.open(f.replace(f"pc_{pc}", f"ph_{ph}")).convert("RGB")).astype(int)
        y, x = (b.shape[0] - a.shape[0]) // 2, (b.shape[1] - a.shape[1]) // 2
        m = b[y:y + a.shape[0], x:x + a.shape[1]]
        d = int((np.abs(a - m).max(2) > 0).sum())
        rest = b.copy(); rest[y:y + a.shape[0], x:x + a.shape[1]] = 0
        wrong = d > 1e-5 * a.shape[0] * a.shape[1] or rest.any()  # (the tilted world map: a few pixels' rounding at another place of the screen)
        bad += wrong; n += 1; most = max(most, d)
        canary += (np.abs(a[:, 1:] - m[:, :-1]).max(2) > 0).any()
        if wrong: print("FAIL", f.split("/")[-2:], ph, d, "pixels differ; bars", "NOT BLACK" if rest.any() else "black")
print(f"16:9: {n} pictures, {bad} bad, at most {most} pixels differ; canary found in {canary}")
sys.exit(bool(bad) or canary != n or n < 20)
P
