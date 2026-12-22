# i-mode art search (2026-12-15): what was found, where, and what is missing

Where each kind of picture comes from, with the counts: ART_SOURCES.md.

Dumps: "Chapter 1" = scenario 0; "Chapter 3 / 4 / 5" = scenarios 3 / 4 / 5 (Ranger, Bard, Dark Knight); Gladiator's Hall = 15
(every map id of a dump is in that scenario). Scenario 2 (Dragoon = i-mode chapter 2) and 6-14 have no dump. The Online scratchpad is
blank. Gladiator's Hall holds the tails of two partly overwritten files of its own release (probably maps), nothing else unread.

Generated art (build/scratch/ch2/staged, not committed): `tools/build_imode_extra.py` (monsters, shared, characters),
`tiles.py` + `tiles2.py` (chips). `install.sh` copies monsters, shared and chips to assets/ with a backup (`--undo`).
"Recoloured" sheets are i-mode drawings in Android's colours, not original i-mode palettes.
The search scripts here read build/scratch/ch2 (Android images from `ffd --dump-texture`, maps.txt from `--dump-maps`).

INSTALLED (Milestone 120, PHASE2.md STEP 1): `install_all.sh` put the 177 approved pictures of INSTALL_LIST.txt into assets/ (--undo, --check [export folder]);
`art_table.py` gives every Android picture its group (real / recoloured / ours / stays Android / exempt) and compares it with what the live loader takes
(`ffd --dump-art-sources`); `not_wired.txt` = installed, not drawn yet (STEP 2). Run after install.sh; round4_install.sh is contained in it: do not run it again.

EFFECTS (Milestone 122): `effect_table.py` (which i-mode frame stands for each piece of an efcimg2 picture: RULES; --write / --check / --stays), `check_effect_art.py`
(the judge; `ffd --art-probe`, `ffd --effect-play`). Battle sprites (M121): `battle_table.py`, `check_battle_art.py`.

FIELD (Milestone 123): `field_table.py` (i-mode's frame for each field anime; --write / --check / --md), `check_field_art.py` (the judge of `ffd --field-probe`; --sheet: contact sheet).

## Found, needs wiring (code; the state of 2026-12-15, all but the icons done since)
| Android | i-mode | Note |
|---|---|---|
| efcimg0_T_P (weapons) | sprites/battle_effects/*/g0_TTT_PP.png | 182 sheets, 121 looks; asset_override.cpp uses palette 0 for all |
| efcimg1 / efcimg2 | g1_ / g2_ same numbers | 80 effects already the same art; 53 redrawn with another frame layout: need the i-mode animation data; ids 94+ mostly absent (58 effects) |
| feimg0..4 | sprites/field_effects 000..004 | shadows, sky (3 palettes), clouds; sizes differ (sky 320x120 vs 240x160). feimg5 / 6: none |
| fldchrK_P_1 (5 poses, 50 px cells) | z11_KKK (80x144), cells of 16x24 | standing 0, side 21, crouch 19, fallen = 32x24 at (0,120), arm raised 24; by vote over 43 sheets, check per sheet. 103 job sheets have a 112x48 sheet (7x2 cells): cells not assigned. 179 / 183: none |
| sysimg0_0 icons | icon_all.png, 8 px cells | icon_map.json, read by eye |
| fldchr 61, 161, 141, 85, 86, 92, 93, 94, 99, 138, 151, 163, 199, 200, 206, 211, 212, 30 | z11_ same number | other cell layout: needs a cell table |
| fldchr 11_3..6, 57_5, 59_5..7, 107_1, 113_2, 125_1, 119_0 | staged/characters | recoloured / re-laid, ready once the loader has a place for them |
| btlbg10_1, 11_2, 8_3 | staged/backgrounds | drafts: 10_1 (pink torches) and 11_2 (mountains too red) need a touch-up |

## Not found in any dump (Android art stays)
81 of 547 monster sheets (Dragoon: Arachne 7_0, Creature 133_0, Death Claw 39_0, Sacred Dragon 46_0, Vata 98_0); 67 field sheets; btlbg 1, 17, 19;
tileset 50 (Dancer, 33% of its map cells) and parts of 63, 39, 71, 53, 72.

## Second round (2026-12-15): twins and i-mode style art
- `twins.py` + `finish2.py`: an Android chip with the same pixels (up to palette and mirror) as one that has i-mode art takes that art
  recoloured: 485 chips (staged2/chips, mask '7'; installed by install.sh). Tile cells without i-mode art: 5.4% -> 2.7% (Dancer 33% -> 19%).
- Chara 196 = cells of chara 1 (staged2/characters). 197 is NOT 79 recoloured (human / elf ears, missing poses): rejected.
- `pixelate.py`: i-mode STYLE sheets made from Android art (half size, 15 colours) for every picture no dump has: staged2/style_monsters,
  style_characters, style_chips (mask '8'). Not i-mode art; against 110 real pairs a median of 76% of the pixels agree. Installed 2026-12-15 (user OK) as labelled stand-ins: `standins.py`.

## Third round (2026-12-15): recreations and the check against Android
- RECREATIONS (user: a separate label): charas 183, 189, 190, 197, 207 put together from real i-mode heads and bodies in their own
  colours (`compose.py`; PNG text "ffd-recreation", RECREATIONS.txt). 1-to-1 i-mode drawings carry no label.
- `verify.py`: every installed sheet against its Android sheet (empty frames, size, outline, colour). `sweep_maps.py`: one map per pair
  of tile sheets, live, against --android-art.
- `fix_atlas.py`: chips with another sheet's colours or picture (teal squares in the red forests, tan in the World of Nil, two-tone
  tents). Chips read off the i-mode maps (mask 1) and sheets with a genuine i-mode palette stay, also where i-mode is darker.
- build_imode_chips.py brings the old chips back: then run fix_atlas.py again, or copy build/scratch/ch2/final.
- Open: scenario 15 map 2500 has orange rock tiles where Android has tree tops (read off the i-mode map: check in the jar);
  fldchr176 (the BAR sign) stays Android.

## Fourth round (2026-12-15): every missing picture against every i-mode picture (do not repeat)
All images in the five scratchpads were already extracted (1,468 "ic", 52 GIF). Compared in any colour and mirrored, with known pairs as a
control; looked at by eye. Pictures, scripts and tile_candidates.txt: build/scratch/art/search_2026-12-15 (not committed).
- Monsters (103 stand-in sheets): mon131 = m093 (same rider and horse; the sword is a separate part on m093's sheet). mon161 = m113
  recoloured (known). The others: not found (known pairs score about 0.85, these about 0.30).
- Field: 173 (hand) = the hand in icon_all; 185 (fan) = z04_2_83 (simpler drawing); 184 (airship): front / back views = z11_077.
  Close, not the same: 164 (dog) ~ z11_141; 9_3 (castle) ~ z11_009; 129 ~ z11_040 (the Dragoon job: a better guide than 57).
- Effects (efcimg2): 94 = z11_180 (identical). Same drawing in other colours or slightly redrawn: 102 and 147 (z11_077), 103 and 104
  (z04_2_35), 113 (2_62), 117 (2_79), 118 (2_78), 128 (2_90), 129 (2_60), 137 (2_2), 152 (z04_0_12). Only partly: 112 (2_0), 116 (2_69),
  142 (2_58). Frame layouts differ: check each.
- Tiles: 279 stand-in chips (tile_candidates.txt) look like an i-mode tile in another colour; by eye well over half are right (crates, snowy
  trees, lava, dunes, walls, ropes, rocks, INN sign), the rest only share the shading. Confirm each, then recolour as twins.py does.
  Chips still marked 0 (Android): the maps use only two of them, once each (mc0_0 59 and 60).
- UI: the small digits of sysimg1 are in btl_system (wired 2026-12-16 with every menu icon and status mark: game/imode_sys, sys_table.py, sys_cells.txt; MISS / STUN: make_sys_standin.py). Window pieces and other sysimg cells: no match (the i-mode draws its windows by code).
- What has no i-mode version yet, real or ours: NOT_CREATED.md (not_created.py).
- Battle backgrounds 1, 17, 19: not found. Story pictures and title cards (efcimg3): exempt; a few Japanese chapter labels match.
- Made from it (round4_monsters.py, round4_tiles.py, round4_install.sh; build/scratch/ch2/round4): mon131 (only i-mode pixels), mon161 (NOT used, user 2026-12-15: the stand-in stays; i-mode
  113 recoloured, the sword arm from Android: label "ffd-recreation"), 173, 185, 173 of the 279 chips (106 rejected by eye). 184 stays a
  stand-in: a ship turning into an airship, i-mode has the last of its 4 frames only.
- `check_grid.py <folder>`: SHARP: the pictures of FFD_GRID_SHOTS=<folder>:<every>: every colour edge of a flat map on the i-mode pixel grid (Milestone 124, block `sharp`).
- `chip_search/odd_frames.py` (Milestone 213, T151, THE ODD FRAME): an animated chip's part that stands still in all of Android's frames stands still in ours; --fix writes chip_table rows (each odd chip's frames drawn as its frame closest to Android's shape), --check is block art_chips' gate; `chip_odd.txt` = i-mode's own motions kept.
