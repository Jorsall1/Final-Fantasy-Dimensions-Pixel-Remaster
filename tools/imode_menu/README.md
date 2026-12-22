# i-mode menu reference

Reference material for the Phase 2 i-mode menus (rules: CLAUDE.md, "MENUS = I-MODE" and "i-mode window box"). Read from the jar of build
1.7.0 (Gladiator's Hall). Live since M138: the box is game/imode_window (the top page and Status); run_tests.sh's block `imode_look` runs
check_box.py (the live boxes against the jar's routine under the Java harness, harness/), check_place.py (places before / after, the look)
and colors.py (the colours the jar draws with).

## The window box: class `j`, method `a(Graphics, x, y, w, h)`
Nothing is drawn when w <= 0 or h <= 0. All divisions are integer divisions.

1. Fill, i = 0..7: `fillRect(x+3, y+3 + (h-6)*i/8, w-6, (h-6+7)/8)`, RGB `(56 - i*40/7, 56 - i*40/7, 160 - i*72/7)`.
2. Border, i = 0..2, grey 180, 248, 120 (`j.n`), each with `drawLine` (both ends included):
   top `(x+3, y+i)-(x+w-3, y+i)`, bottom `(x+3, y+h-3+i)-(x+w-3, y+h-3+i)`,
   left `(x+i, y+3)-(x+i, y+h-3)`, right `(x+w-3+i, y+3)-(x+w-3+i, y+h-3)`.
3. Corners: 4x4 pieces of image slot `j.a[0]`, source (0,40) (4,40) (0,44) (4,44) -> top left, top right, bottom left,
   bottom right.

Wrapper used by most screens: `j.f(x, y, w, h)`.

## Window rectangles seen at its call sites (x, y, w, h; screen 240 wide)
| Caller | Rectangles |
|---|---|
| `j.c(Graphics)` | 4,0,232,56; a second one with computed values |
| `j.b(Graphics)` | 20,128,200,64; 20,138,200,44 |
| `j.D()` | 0,0,240,24; 0,24,240,48; 0,72,240,248 |
| `c.d(Graphics)` / `c.e(Graphics)` | 117,184,123,136 / 0,184,117,136 |
| `c.l()` | 0,0,240,24; 0,24,240,80 |
| `c.u()` | 0,160,240,96; 0,256,240,40 |
| `c.v()` | 0,160,240,26; 0,186,240,70; 0,256,240,40 |
| `c.w()` | 0,160,160,136; 160,160,80,136 |
| `c.c()` | 0,0,92,136; 92,0,72,50; 0,136,240,24; 0,296,240,36 |

`j.F()`, `o` and `t` also draw boxes with computed sizes. This list is not complete.

## Battle party window and ATB bar: class `c` (battle; it loads `bem.dat`), method `d(Graphics)`
- Window: 117,184,123,136. Five rows, i = 0..4, with y = 194 + 25*i + 1.
- Grey (0x808080) line from (119, y-2) to (236, y-2) above each row.
- Member name at (122, y) (last argument 9 = its flags).
- ATB frame: image slot `j.a[1]` (btl_system), source (0,64) 48x7, drawn at (187, y+13). Its inside is transparent.
- `c.e(Graphics)` draws the enemy window beside it: 0,184,117,136.

The changing parts are in `c.class`, method `b(Graphics)` (offsets 0x324..0x6a7, read 2026-12-15 from the bytecode, not yet run in a harness), same rows and y:
- Numbers: `b.j` right-aligned at x 212, `b.l` right-aligned at x 236, both at y (expected HP and MP: confirm). Flags: 9 = left | top, 10 = centre | top, 12 = right | top.
- ATB fill: x 190, width = min(42, b.ar * 42 / b.as); 3 rows from y+15, then a 1-row highlight at y+16. Colours (fill / highlight):
  full (ar >= as) and b.K & 0x380000: 40,48,144 / 248,224,0; else by b.X (16 = normal; expected the speed): > 16: 180,24,24 / 248,48,48;
  < 16: 16,160,160 / 40,248,248; = 16: 208,208,208 / 248,248,240.
- b.K & 0x300000: the bar is full (42), and over it min(42, b.at * 42 / b.au) (42 if b.au <= 0) in 0,248,120 / 248,248,248.
- The member who is choosing (`c.a`): the name again in black at (122, y) and in 248,248,0 at (121, y-1).

## Confirmed (M138)
- Image slot `j.a[0]` is `icon_all`: j's loader calls `r.a("icon_all.bmp", 0)`, `r.a("btl_system.bmp", 1)`, `r.a("se_logo.bmp", 2)`,
  `r.a("matrix.bmp", 4)` (j.class, the method with tableswitch on P, offsets 240..261).
- The box routine run in the JVM (harness/BoxLog.java) gives exactly the calls above; the port's game/imode_window.cpp the same (check_box.py).
- Behind the menu windows i-mode clears the screen black: o.b(Graphics) sets FF000000 and fills 0, 0, 240, 320.
- The colours Android's verified menu view names (808080 off, F26522 HP under an eighth, 00E9FF, FFCC00, FE423A, 4AFF4A) are i-mode's own
  values (colors.py lists them in o / j); a text the view gives no colour is white FFFFFF, i-mode's most used.

## Not confirmed yet
- Which screen each caller is (dialogue, menu page, shop, battle): read it from the code, do not go by the size.
- Whether the other five builds draw the box the same way.

## Text colours
Text takes the last colour set by `j.j(0xAARRGGBB)` (or `j.a(Graphics, argb)`), then `j.a(String, x, y, flags)`; that routine
makes one `drawString` call, so it draws no shadow. Values seen before drawing (what each is used for must be read at its
caller; the same call also sets line and fill colours):

| RGB | Note |
|---|---|
| FFFFFF | by far the most used (111 places) |
| 808080 | grey: 21 places, some of them separator lines |
| F26522 | orange, chosen by a comparison (5 places) |
| FFFF00, FFCC00 | yellow, gold |
| 00E9FF, 4AFF4A, FE423A, 00FF00, FF0000 | class `o` |

Palette `j.a[I` (27 entries, index 0..26; battle message text picks its colour by index, `c.D()`; battle effects use it too):
FFFFFF 000000 FF0000 00FF00 0000FF FFFF00 FF00FF 00FFFF 808080 FF8080 80FF80 8080FF FFFF80 FF80FF 80FFFF 800000 008000
000080 808000 800080 008080 F18B8C 00FF80 FF8000 804000 965042 1C222A

Text with several lines (`j.b(Graphics, String, ...)`) is spaced 14 px per line.

## Text and art
- Text is drawn with the phone's own font (the tallest of four sizes that is <= 12 px); the game ships no font.
- `icon_all` holds the hand cursor, item / weapon / armour / magic icons (normal and dimmed), arrows, HP / MP and other labels.
  No window-frame image was found in the system, misc, logo and icon sheets.

## Tools
- `read_jar.py <class> ["method"]`: lists a class's methods or one method's bytecode (Python only, no Java).
- `window_box.py W H OUT.png [SCALE]`: draws the box from the recipe. Write its output to build/scratch/.
- `colors.py`: the opaque colours the jar's code draws with (constants passed to its calls, and loaded by ldc).
- `harness/`: the jar's own drawing code in a JVM with stub DoJa classes (harness/README.md); `check_box.py LOG...`: the game's boxes
  (FFD_IMODE_BOX_LOG=1) against it.
- `check_place.py compare|look`: the pages' places before / after their i-mode look (place_before_<replay>.txt, place_moved.txt) and the
  look (plain texts, the jar's colours, inside the frames, 6 i-mode pixels between texts on a line); FFD_MENU_PLACE=1 (game/menu_place_log.h).
