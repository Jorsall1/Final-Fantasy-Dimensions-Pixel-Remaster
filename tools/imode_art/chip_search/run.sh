#!/bin/bash
# The search behind tools/imode_art/chip_table.txt (Milestone 126; ~5 minutes; results in build/scratch/m126, which a WSL restart keeps).
# Needs run_tests.sh's block `art` (Android sheets, maps.txt in build/test/art) and build/release/ffd.
#   comp.py  draws a map from the sheets      cand.py  all installed i-mode tiles and the used chips      seam.py  which chips are neighbours
#   icm2.py  candidates: only the SAME drawing (equal but for its colours), or the sheet's own genuine tileset at the same place
#   exp.py   chooses per chip: the colour steps to its neighbours as on Android, close colours, genuine tiles first; the lists at its
#            top (ACC, REJ, TFOK, PUT, FORCE, HAND) are the verdicts by eye      dump.py  writes chip_table.txt      frames.py  animated chips whole      view.py  before / now / Android
set -e
R=$(cd "$(dirname "$0")/../../.." && pwd); W=$R/build/scratch/m126; mkdir -p "$W/live" "$W/live2"; cd "$R"
FFD_ART_CANARY=chips-off SDL_VIDEODRIVER=offscreen build/release/ffd --data orig/android --imode-art --mute --dump-chip-atlases "$W/live" >/dev/null
cd "$(dirname "$0")"
python3 cand.py; python3 seam.py; python3 icm.py; python3 exp.py; python3 dump.py; cd "$R"; python3 tools/imode_art/chip_search/frames.py
