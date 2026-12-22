# The pixel art and how original it is

Every picture the game uses from the i-mode side has a category. The full list, file by file, is in [art_list.csv](art_list.csv).

| Category | Files | What it means |
|---|---:|---|
| **Original** | 1,841 | A real i-mode picture, unchanged |
| **Recreation** | 230 | Made from real i-mode drawings (recoloured, or put together from several of them), or drawn new in their style |
| **Stand-in** | 158 | We have no i-mode picture of it. Nearly all are made from the Android picture, brought to the i-mode style |
| **Tile sheet** | 167 | Map tiles, put together tile by tile (next table) |

An original i-mode picture is never edited. Recreations and stand-ins are separate files and carry a label inside the PNG (`ffd-recreation` or `ffd-standin`) that says how they were
made, so they can be replaced if the real picture turns up.

## Examples

### Jobs

![All eight heroes in all their jobs](images/jobs.png)

Each hero in every job. The first two groups are official i-mode sprites. The last group is new: 40 **recreations**, recoloured from i-mode's own job sprites. In the original, the two
parties each have five jobs of their own; the option "Characters Can Use All Jobs" lets everyone use all of them, and these sprites are for that.

The job names above the last two groups fit Sol, Aigis, Dusk and Sarah. For Nacht, Alba, Diana and Glaive the two groups are the other way round: Ranger, Dark Knight, Dancer, Ninja and
Magus are their own, and Dragoon, Bard, Memorist, Paladin and Seer are the new ones.

### Recreated characters

![Fifteen recreated characters](images/recreated_characters.png)

Characters whose i-mode sheets we do not have. All are **recreations**:

- **Drawn new in the i-mode style:** 131 (four colours), 166 and 168.
- **Partly from real i-mode sprites, recoloured, the rest drawn new:** 129, 171, 183, 189, 190, 197 and 207.
- **A recoloured real i-mode sprite:** 148.
- **167 (Shango):** the side view is a sprite found online, source unknown; the other poses were drawn around it. If you know who made it, please open an issue.

### Monsters

![Monsters: the Android picture beside ours](images/monster_stand_ins.png)

The Android picture on the left, ours on the right.

- **Stand-ins,** made from the Android picture: 98, 125, 126, 127, 130, 140, 141, 142, 143, 144, 145, 146, 153 and 162.
- **Recreations,** made of real i-mode pixels only: 131 (i-mode's Odin with his own sword) and 80 (i-mode's drawing, its pieces placed as on Android).

## Map tiles

| Tile | Count |
|---|---:|
| i-mode's own tile, unchanged | 16,500 |
| i-mode's drawing in corrected colours | 9,007 |
| Stand-in made from the Android tile | 2,917 |

The places in the sheets that no i-mode tile fills keep Android's.

## What stays Android

The title, chapter logos, intro, ending and credits, the world map picture in the menu and a few single pictures. These come from your own copy of the game.

## Do you have more i-mode files?

Chapters or versions that are missing here would let us replace recreations and stand-ins with the real thing. Please open an issue.
