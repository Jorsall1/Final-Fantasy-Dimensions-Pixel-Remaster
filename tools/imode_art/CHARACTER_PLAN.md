# Plan: redo the missing characters (DRAWN AND APPROVED 2026-12-15; to install in Phase 2: build/scratch/ch2/redraw/NNN_PP.png, 15 sheets; GIFs: FFD-pixel-remaster-project/GIFs)

Goal (user 2026-12-15): they look like the other i-mode characters; they may differ a little from the Android original for that.
Never edit an original i-mode sheet (CLAUDE.md): copy what is needed into the new, labelled file.

Why: the user finds the present ones "a little weird". The characters are 16 x 24 px; the i-mode artists redrew them (bigger head, wider
body, thick outline, simple 2 px high eyes), so halving the Android art gives thin figures with smudged faces, and the recreations show
the joins between their parts. Monsters and tiles look good to the user: leave them.

Characters (fldchr number): recreations 183, 189, 190, 197, 207; stand-ins 129, 131 (4 palettes), 166, 167, 168, 171.
Not started: 164 (dog). Objects, not characters: 174 (slot machine), 177 (pickaxe): too wide for the cell, Android art now.

State 2026-12-15: front views redrawn (redraw.py, pixel grids; output build/scratch/ch2/redraw/front). The user's choice: 131, 166, 168, 171, 183,
189, 190, 197, 207 = the new drawing (OK); 167 = the installed sheet stays as it is; 129: needs only 7 cells (3 front, 1 back, 3 side). Its side
views are recoloured copies of the real i-mode Dragoon, sheet 040 poses 12 / 11 / 13 (dragoon.py; user's idea). No dump has a standing front view:
the user chose B (DRAGOON3). 129 is COMPLETE (dragoon.py -> redraw/129_00.png, 7 cells; not installed): the model for the others. How the real
sheets walk: the head does not move; step 1 = one hand forward, the other leg back (rows 12..23 only); step 2 = step 1 mirrored.
Second run (user: better hair, long hair, cape): recolour2.py, every colour by hand, shade for shade; the Dragoon also has back steps
(ours: Android has one back pose). Recoloured copies (recolour2.py, on recolour.py's plan -> redraw/NNN_00.png; the approved front stays, steps / waves take only what the real sheet changes): 183 from 29
(front steps after 75), 189 and 190 from 50 (190's front steps after 75, scarf drawn; not 29: its cape shows); their ponytail is drawn and
swings in the walk (user: no tube), 197 from 79 (an elf: side heads from the human boy 52, ears tucked in everywhere; user: human ears), 207 steps from 76, eyes closed and the side face from 16; back, bun and side dress drawn (user: her hair is UP, round from behind; neckline and bodice as Android's). ALL 12 APPROVED by the user (2026-12-15, all poses): 129, 131, 164, 166, 167, 168, 171, 183, 189, 190, 197, 207; not installed yet. Drawn, waiting for the OK:
131 (_00.._03), 166, 168 by last_three.py; 167 Shango by shango.py: his side view is a sprite the user found
(build/scratch/art/found/, source not known yet: ask; it fits an i-mode cell, but pure black outline and about 20 colours on a 5-bit grid, no dump has it), used pixel
for pixel without its soft shadow; its two steps drawn around it; front, back and all other poses = the dark
version of shango_front.py with a new face (user: his face is HIDDEN: white eyes in the dark under the helmet, the tan mask around his mouth with the tusks, red bandana under it). 164 by cub.py: the real wolf 141
(its mother) copied, smaller (lines of pixels taken out) and in Android's brown (user: not a drawing of our own). Loader notes: 164 needs 24 px cells; 183's small second sheet (fldchr183_0_1) = poses already in 183_00.png. Pass over all seven done (183: the robe of 75 from
behind and beside; 171: cape beside him, the hem sways); animation: art-backup/characters-redrawn/all_animations.gif, 171 from 17:
complete, waiting for the user's OK. No real sheet fits 131 (81 / 22 only in part), 166, 168: their other poses must be drawn.
Left, cells (row, col) besides the front (0,0): 131, 189: (0,1-2) (1,0-2) (2,0-2); 207: also (2,3); 166, 168, 171, 190, 197: also (0,3) upside down,
(0,4) and (1,4) waves, (2,3) eyes closed; 183: those and 12 battle poses. Real sheets with the same cells: 22, 81, 181, 76, 15, 21, 17, 70, 118, 29, 50.
Before drawing a cell, look for a real i-mode pose to copy and recolour. Not installed. Next after the OK: back, side, walking frames and the other poses, in the same file.

Checked 2026-12-15 (do not repeat): the user's 23 Spriters Resource i-mode sheets (D:\FFD pixel remaster assets\new assests; copies in build/scratch/art/spriters). Every
sprite is in our dumps already (the NPC page: 1,420 of about 1,450 pixel for pixel, the rest = the same drawings touching or merged; all 101 job sheets of
the game use real art). Their Jinnai is our real 29 (with the cape, not 183), The Mask is our real 1. None of the 12 redone characters is on them. Credits
asked for by the sheets: Papaco, Stibius, PowerPanda, GuyPerfect.

Names (from the speakers in the event scripts, msgN.dat): 167 Shango, 166 Cocytus, 168 Imperio, 171 Azhar, 183 Jinnai, 189 / 190 Tobikage (plain
clothes / ninja), 129 a Dragoon in Abel and Ceres' scene (scenarios 1, 2), 131 casino dancers (Gardenia), 197 a Mysidian in Sophia's scene. 164 is a wolf CUB
(scenario 6 map 607, "protecting her cubs"; the adult is the real i-mode 141): it must be smaller than 141.

Size (user 2026-12-15): draw them BIGGER than the shrunk Android figure. The cell stays 16 x 24 px, but the figure fills it as the real
i-mode characters do: bigger head, wider body, thick outline. Measure head width, body width and height on the nearest real i-mode sheet
and match them; a figure thinner or smaller than that one is wrong.

Method
1. Do NOT shrink the Android sheet. Start from the closest real i-mode sheet, so head, body and outline are right:
   183 / 190: head 29, body 75. 189: head 50, body 83. 197: 79 without the elf ears. 207: head 16, body 181.
   129: body 57. 131: 81. 166: body 181 / 80. 167: body 95 / 57. 168: 116. 171: body 17 / 21.
2. Redraw hair, clothes and face pixel by pixel after the Android sheet; at most 15 colours; keep the i-mode eyes and skin tones.
   Known faults: 189's ponytail and 207's hair bun hardly show from behind; 190's belt; 183's battle poses are shrunk Android art.
3. Front view first, all 11 in one picture (Android | nearest i-mode | new): get the user's OK before the other poses.
4. Then back, side, walking frames, waves, bow (and battle poses where the sheet has them). An arm comes from ONE i-mode drawing.
5. Check with verify.py and a map that shows each one; keep the labels ("ffd-recreation" / "ffd-standin", the .txt lists).

Schedule and approval (user 2026-12-15)
- Phase 2, after the art connections; about one build for the 11, plus the user's rounds of feedback. Start only on the user's go-ahead.
- The user approves the 11 front views side by side (step 3) before any other pose is drawn. Expect more than one try for unusual hair
  (189's ponytail, 207's bun).
- Until then the present versions stay installed. Keep a copy of them before replacing, so any character can go back.
- Afterwards 164 (dog: start from the real i-mode dog, sheet 141) and the two objects 174 / 177 (need a small loader change first).
- They stay labelled as recreations: no dump has the original drawings. A real sheet from a new dump replaces them.

Searched again 2026-12-15, do not repeat: none of these is in any dump. All five scratchpads' archives unpack cleanly and all 1,468 "ic"
images and 52 GIFs in them were already extracted; Online is blank. The front view of each was compared with every i-mode picture (6 known
characters as a control: all found). Nearest, to start from: 183: 29; 189: 50; 207: 76 (closer than 16); 131: 51 / 81; 164: 141.
The 14 KB leftover in Gladiator's Hall (offset 707550) decodes to 81,801 bytes, 57% of them lost: no image header, looks like map data.

Also offered, no answer yet: touch up by hand the boss stand-ins Chaos Elgo (144_0: face, pink shading), the Emperor (143_0: face,
chest) and Elgo (152_0: gold and blue on the clothes).

Where things are
- Live: assets/imode_extract/sprites/characters/*/KKK_PP.png (80 x 144: cells of 16 x 24; lying pose 32 x 24 at 0,120).
- Scripts here: compose.py, waves.py, eyes.py (present versions), standins.py (list / build / remove), README.md (everything else).
- Android sheets: build/scratch/ch2/and/; pictures for the user: build/scratch/ch2/gallery/ (1_characters.png is the present state);
  backup of the old art: build/scratch/ch2/backup (install.sh --undo). build/ and assets/ are not committed.

## 2026-12-23 (user): six official fronts found, nine sheets replaced
FF5's old Android version (1.2.5) keeps i-mode Legends sprites as placeholders: fldchrN_0_1.dat, N 45..97, drawn at 2x (one row and one column of most
repeated once more), front view only, rows 0-20 of 24. Matched against every i-mode sheet: all known but six = our 129 (N 65), 131 (53), 166 (68), 171 (63),
188 (71), 207 (96). Installed: the front's rows 0-20 are those pixels, unchanged; rows 21-23, the steps and the other views are drawn to match (user: the lower
half, the mouse's feet, the side views of 166 and 188). 131_01..03: the same dancer in their own colours. No headband, 131_00 in the official blue. No full
sheet of the six in any dump, FF5 or Android file (searched by palette, known sprites as the control). Sources: build/scratch/ch2/redraw/; the replaced
sheets and the scripts: build/scratch/ff5_leftovers/. A real sheet from a new dump replaces them.

## 2026-12-24 (user): Azhar's (171) legs and walk
"Can we clean him up ... His legs", "his legs go inward": the steps (front, back, side), the standing boots and the swinging arms redrawn after i-mode's own caped sheet 017 (Nacht); only
rows 15-23 of the cells, his own colours; the official rows 0-20 of the standing front unchanged. Approved from a GIF beside Nacht. Sources and the sheet before: build/scratch/azhar/.
