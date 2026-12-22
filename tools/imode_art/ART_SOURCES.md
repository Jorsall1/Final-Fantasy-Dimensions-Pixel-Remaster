# Where the game's art comes from

Counted 2026-12-16 with `tools/imode_art/art_table.py` (the finished version of Milestone 127). Each colour version of a sheet counts as one
picture. The map tile numbers are a snapshot taken while Milestone 128 was recolouring tiles: they still change. To count again, run
`art_table.py ART.txt --maps MAPS.txt --android FOLDER` (its head explains the inputs; the test block `art` makes them).

## Groups

- **Original i-mode**: the i-mode game's own picture, unchanged.
- **Recoloured i-mode**: a real i-mode drawing in Android's colours, or put together from i-mode pieces.
- **Made by us**: no original was found. Most are converted from the Android picture into the i-mode style; a few are drawn by hand.
- **Kept Android**: Android's picture is shown, by the user's choice or because i-mode has no such picture.

## Summary

| | Total | Original i-mode | Recoloured i-mode | Made by us | Kept Android |
|---|---|---|---|---|---|
| All sprites | 1,609 | 1,265 (78.6%) | 160 (9.9%) | 165 (10.3%) | 19 (1.2%) |
| Map tiles | 14,576 | 7,299 (50.1%) | 5,126 (35.2%) | 2,144 (14.7%) | 7 (under 0.1%) |
| Everything | 16,185 | 8,564 (52.9%) | 5,286 (32.7%) | 2,309 (14.3%) | 26 (0.2%) |

A real i-mode drawing (original or recoloured): 88.6% of the sprites, 85.6% of everything.

## Sprites by kind

| | Total | Original i-mode | Recoloured i-mode | Made by us | Kept Android |
|---|---|---|---|---|---|
| Enemies | 607 | 429 (70.7%) | 77 (12.7%) | 99 (16.3%) | 2 (0.3%) |
| Characters and objects | 493 | 396 (80.3%) | 39 (7.9%) | 57 (11.6%) | 1 (0.2%) |
| Extra character poses | 147 | 146 (99.3%) | 1 (0.7%) | 0 | 0 |
| Weapons | 193 | 193 (100%) | 0 | 0 | 0 |
| Spell and hit effects | 105 | 53 (50.5%) | 32 (30.5%) | 9 (8.6%) | 11 (10.5%) |
| Small effects | 9 | 9 (100%) | 0 | 0 | 0 |
| Battle backgrounds | 47 | 33 (70.2%) | 11 (23.4%) | 0 | 3 (6.4%) |
| Sky and clouds | 8 | 6 (75.0%) | 0 | 0 | 2 (25.0%) |

## Not counted

- 124 pictures that stay Android by rule: logos, title, story pictures, credits, world map.
- 3 menu pictures (PHASE2.md STEP 3).
- 230 pictures the game never draws.

## Details

- File by file: `STAND-INS.txt` and `RECREATIONS.txt` beside the pictures in `assets/`.
- Kept Android, with the reasons: `KEEP` and `CHIP_KEEP` in `art_table.py`.
- The i-mode files found cover Chapters 1, 3, 4 and 5 and Gladiator's Hall (`README.md`).
