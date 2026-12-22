#!/usr/bin/env bash
# Copies the recovered i-mode monsters, colour fixes and chips into assets/ (backup first; --undo restores it).
# assets/ is not committed. Rerunning build_imode_battle.py / build_imode_chips.py overwrites these: run this again after.
set -euo pipefail
cd "$(dirname "$0")/../.."
S=build/scratch/ch2/staged S2=build/scratch/ch2/staged2 R=build/scratch/ch2/real_characters/assets N=build/scratch/ch2/standins_v2/assets B=build/scratch/ch2/backup
if [[ "${1:-}" == --undo ]]; then
    while read -r f; do rm -f -- "$f"; done < "$B/added.txt"
    cp -a "$B/assets/." assets/
    echo "restored"; exit 0
fi
[[ -e "$B/added.txt" ]] && { echo "already installed (backup in $B)"; exit 1; }
mkdir -p "$B/assets/imode_battle" "$B/assets/imode_chips"; : > "$B/added.tmp"
put() { if [[ -e "$2" ]]; then cp -a "$2" "$B/$2"; else echo "$2" >> "$B/added.tmp"; fi; }
for f in "$S"/monsters/*.png "$S"/shared/*.png; do put "$f" "assets/imode_battle/$(basename "$f")"; done
for f in "$S"/chips/* "$S2"/chips/*; do put "$f" "assets/imode_chips/$(basename "$f")"; done
for T in "$R" "$N"; do   # recoloured characters; stand-ins (standins.py build)
    while read -r f; do mkdir -p "$B/assets/$(dirname "$f")"; put "$T/$f" "assets/$f"; done < <(cd "$T" && find . -type f -printf "%P\n")
done
sort -u -o "$B/added.tmp" "$B/added.tmp"
mv "$B/added.tmp" "$B/added.txt"
cp "$S"/monsters/*.png "$S"/shared/*.png assets/imode_battle/
cp "$S"/chips/* assets/imode_chips/
cp "$S2"/chips/* assets/imode_chips/   # twins.py + finish2.py: holds the staged chips too
cp -r "$R"/. assets/
cp -r "$N"/. assets/
cp build/scratch/ch2/final/imode_chips/* assets/imode_chips/   # after fix_chips.py and fix_atlas.py
echo "installed: $(wc -l < "$B/added.txt") new files, $(find "$B/assets" -type f | wc -l) replaced (backed up)"
