#!/usr/bin/env bash
# Installs the fourth round's i-mode art into assets/ (Odin, Sworddancer, hand, fan, 173 chips); --undo restores the old files.
# Made by round4_monsters.py and round4_tiles.py (write). Refuses to run while run_tests.sh runs. assets/ is not committed.
set -euo pipefail
cd "$(dirname "$0")/../.."
N=build/scratch/ch2/round4 B=build/scratch/ch2/round4_backup C=assets/imode_extract/sprites/characters
if pgrep -f 'bash .*tools/run_tests\.sh' >/dev/null; then echo "run_tests.sh is running: install between test runs"; exit 1; fi
if [[ "${1:-}" == --undo ]]; then cp -a "$B/assets/." assets/; rm -rf "$B"; echo "restored"; exit 0; fi
[[ -e "$B" ]] && { echo "already installed (backup in $B)"; exit 1; }
n=0
put() { mkdir -p "$B/$(dirname "$2")"; cp -a "$2" "$B/$2"; cp "$1" "$2"; n=$((n+1)); }
for f in "$N"/imode_battle/*.png; do put "$f" "assets/imode_battle/$(basename "$f")"; done
for f in "$N"/imode_chips/*; do put "$f" "assets/imode_chips/$(basename "$f")"; done
for f in "$N"/characters/Postgame/*.png; do put "$f" "$C/Postgame/$(basename "$f")"; done
cp -a --parents assets/imode_battle/STAND-INS.txt "$C/STAND-INS.txt" "$B/"
sed -i '/^mon131_0\.png/d' assets/imode_battle/STAND-INS.txt
sed -i '/^Postgame\/173_00\.png\|^Postgame\/185_00\.png/d' "$C/STAND-INS.txt"
echo "installed $n files (backup in $B)"
