# The pixel art and how original it is

Every picture the game uses from the i-mode side has a category. The full list, file by file, is in [art_list.csv](art_list.csv).

| Category | Files | What it means |
|---|---:|---|
| **Original** | 1,841 | A real i-mode picture, unchanged |
| **Recreation** | 230 | Made from real i-mode drawings: recoloured, or put together from several of them |
| **Stand-in** | 158 | i-mode had no picture we know of. Made from the Android picture, or newly drawn, in the i-mode style |
| **Tile sheet** | 167 | Map tiles, put together tile by tile (next table) |

An original i-mode picture is never edited. Recreations and stand-ins are separate files and carry a label inside the PNG (`ffd-recreation` or `ffd-standin`) that says how they were
made, so they can be replaced if the real picture turns up.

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
