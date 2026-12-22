# i-mode sprites not created yet

Counted 2026-12-15. No real i-mode picture was found for these, and we have not finished one. Written by tools/imode_art/not_created.py.

| Kind | Not created |
|---|---|
| Characters | 0 |
| Enemies | 0 |
| Field objects | 1 (on purpose) |
| Spell and hit effects | 0 (27 recoloured i-mode sheets, 15 new ones; 96 and 101 are already pixel art) |
| Battle backgrounds | 1 (3 pictures) |

The names describe the picture. Which spell uses which effect has not been checked.

## Field objects

| File | What | Why not |
|---|---|---|
| fldchr174_0 | Slot machine | Android's is kept: user's choice |

## Spell and hit effects (efcimg2_N)

### Solid things (best to do first): 1

| No. | What | Android size | Files | Note |
|---|---|---|---|---|
| 96 | Tiny figure | 10 x 14 | 1 | already pixel art, stays |

### Glow, fire, lightning, light: 0

| No. | What | Android size | Files | Note |
|---|---|---|---|---|

### Smoke, water, full-screen textures (hardest): 1

| No. | What | Android size | Files | Note |
|---|---|---|---|---|
| 101 | Grey swirl texture | 120 x 120 | 8 | already pixel art, stays |

## Battle backgrounds

| File | Colours | What | Now |
|---|---|---|---|
| btlbg19 | 3 | Whirlpool (dark, light, blue) | Android's is kept: user's choice |

## Recoloured i-mode sheets chosen for effects (user 2026-12-15; effects_recoloured.py): no new drawings, wired in Phase 2

The same kind of drawing: 12

- 108 Green drops, ripples: g2_019
- 136 Claw marks: g2_006
- 109 Blue flames: g2_052
- 121 Blue lightning: g2_013
- 122 Yellow burst: g2_033
- 110 Blue burst: g2_033
- 139 Red sparks: g2_033
- 142 White darts: g2_005
- 135 Red cuts: g2_008
- 116 Staves, sword: g2_069, g2_070
- 114 Star, heart, notes: g2_065, g2_067, g2_068, g2_088
- 120 Purple fan: g2_083

Related drawings: 15

- 98 Blue crest / wing: g1_001
- 115 Skull pile: g2_075
- 145 Rocks: g2_028, g2_044
- 144 Ground cracks: g2_056
- 146 Glowing cracks: g2_056
- 105 Smoke puffs: g2_016
- 107 Glass bubble: g2_021
- 123 White lightning: g2_014
- 133 Blue beam: g2_032
- 134 Gold beam: g2_061
- 143 Fire pillar: g2_023
- 112 Fire lance: g2_009
- 138 Light streaks: g2_002
- 125 Blue moons: g2_020, g2_067
- 100 White discs, ice: g2_057

Nothing close, made in effects_new.py, approved (96 and 101 are already pixel art in i-mode's format and stay): 17

- 96 Tiny figure, 101 Grey swirl texture, 106 Orange sparks, 111 White sparkles, 119 White beam, 124 Grey sphere, 126 White rings, 127 Wave, 130 Falling streaks, 131 Fire dragon, 132 Lava ball, 140 Dark star burst, 141 White fan of light, 148 Rings, dark orb, 149 Crescent, 150 Cloud texture, 151 Water texture

Backgrounds: 17 from i-mode 18_1 and 1 from i-mode 0_0: build/scratch/ch2/round7/backgrounds. 17 (5 colours) APPROVED by the user 2026-12-15, so it is not listed above; the 3 snowfields (1), made from i-mode map tiles: APPROVED too. 19 (whirlpool): nothing close.

## Not missing, only not connected yet (Phase 2)

- Battle background 18: the real i-mode picture is in assets (btlbg18_0, 18_1) and matches Android's 18 (same sky, same thorny edge).
  The game shows the grassland 0_0 instead: ImodeBattleBgStem in src/game/asset_override.cpp, `case 18`.
- Effects 153 and 154 (crystal sets): made, build/scratch/ch2/round6/effects (glow.py), half of Android's size.
- 108 of the 154 effects have i-mode art: 96 under the same number, 12 under another one (README.md, fourth round).
- Our finished sheets: redraw, round4, round5, round6 and staged/backgrounds in build/scratch/ch2 (PHASE2.md section 4).

## Android on purpose

Boot logos, title, chapter cards, story pictures (efcimg3), game over, ending, credits, the world map picture.
