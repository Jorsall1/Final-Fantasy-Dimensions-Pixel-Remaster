#!/usr/bin/env bash
# T150 (Milestone 212): the 40 recoloured job sprites of the all-jobs cheat, made from i-mode's OFFICIAL job sheets (the user approved
# them job by job in chat, 2026-12-20; the approved files: build/scratch/alljobs/). Pure colour swaps: recolour.py, then alba_hair.py
# (Alba's blonde in Paladin / Memorist), then fixes.py (Sarah's Magus moon and eyes in the shared Magus yellow). Every PNG is labelled
# "ffd-recreation". The i-mode originals (assets/imode_extract/.../Postgame) are only read.
#   make_all.sh [OUT]       (default build/scratch/ch2/alljobs/; install_all.sh takes them from there, INSTALL_LIST.txt)
#   make_all.sh --compare   make into a scratch folder and compare pixel by pixel with the approved files
set -euo pipefail
cd "$(dirname "$0")/../../.."
T=tools/imode_art/alljobs
compare=0
OUT=build/scratch/ch2/alljobs/
if [[ "${1:-}" == --compare ]]; then compare=1; OUT=build/scratch/ch2/alljobs_compare/; rm -rf "$OUT"
elif [[ -n "${1:-}" ]]; then OUT="${1%/}/"; fi
export ALLJOBS_OUT="$OUT"
# label men women source-man source-woman: light jobs from Sol (0) / Sarah (3), dark jobs from Nacht (4) / Alba (5)
while read -r label men women sm sw; do
    python3 "$T/recolour.py" "$men" "$women" "$sm" "$sw" "$OUT${label,,}" "$label" >/dev/null
done <<'JOBS'
Dragoon 40 123 0 3
Bard 42 126 0 3
Memorist 44 143 0 3
Paladin 46 144 0 3
Seer 48 145 0 3
Ranger 41 124 4 5
Dark_Knight 43 132 4 5
Dancer 45 135 4 5
Ninja 47 142 4 5
Magus 49 146 4 5
JOBS
python3 "$T/alba_hair.py" >/dev/null
python3 "$T/fixes.py" >/dev/null
n=$(find "$OUT" -name '*.png' | wc -l)
echo "made $n recolours in $OUT"
if (( compare )); then
    python3 - "$OUT" <<'PY'
import sys, glob, os
import numpy as np
from PIL import Image
out = sys.argv[1]; bad = 0; n = 0
for p in sorted(glob.glob('build/scratch/alljobs/*/*.png')):
    q = out + os.path.relpath(p, 'build/scratch/alljobs/'); n += 1
    if not os.path.exists(q): print('missing', q); bad += 1; continue
    a, b = (np.asarray(Image.open(x).convert('RGBA')) for x in (p, q))
    if a.shape != b.shape or (a != b).any(): print('differs', q, int((a != b).any(2).sum()) if a.shape == b.shape else a.shape); bad += 1
print(f'{n - bad} of {n} pixel-equal to the approved files'); sys.exit(1 if bad or n != 40 else 0)
PY
fi
