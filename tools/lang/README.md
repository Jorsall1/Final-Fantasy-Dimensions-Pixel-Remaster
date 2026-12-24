# tools/lang -- the languages (PHASE3.md)

- `texts.py <language>`: every text of main.obb in a language.
- `make_font.py <name> [--check]`: src/render/lang_font_<name>.inc from the fonts below, only the used characters. After any change of
  src/game/lang_<name>.inc, lang_<name>_help.inc, lang.cpp or the name page's letters: run it (block `lang_texts` checks it).
- `latin.py`: French's and Spanish's letters beside ASCII (accents, cedilla, ligatures, quotes, signs), made from the English font's letters; no download needed.
- `check_texts.py <name>`: every text of the port has its translation, no row is unused, the values' `{}` are all there.
- `lang_run.py lock | fit`: ENGLISH IS LOCKED (every frame against commit b954a43) / a language's pages (TEXT ROOM, glyphs, translations).
- `art_check.py <language>`: each picture that belongs to the language seen in play, none of another language's (its OWN table; blocks `ja_art`, `fr_art`).
- `name_ko.py <letters>`: a replay that picks Korean letters on the name page (block `lang_name_ko`).
- `tour.py <out> [--canary]`: English after a tour through all six languages = the run that never left it, every frame (block `lang_tour`).
- `frame_hash.c`: the shim that hashes the frames.
- `make_es.py`: Spanish (PHASE4.md): src/game/lang_es_texts.inc from joseas's fan translation as packed by FFDimensions-Recomp; `es_fixes.txt`: the texts changed for room.
- `places.py <language> <out>`: the widest names of places in the menu and the list of files (`place_maps.txt`: a map for each name; block `lang_places`).
- `licenses/`: the fonts' licences, shipped in the PC folder's assets/licenses/ (tools/win/folder_clean.py).

The fonts (not committed; build/scratch/fonts/, each download unpacked in a folder of its own):
- `fusion/10`: fusion-pixel-font-10px-proportional-bdf-v2026.11.10.zip from github.com/TakWolf/fusion-pixel-font/releases, sha256
  3ec138be29a4f4ad5869d19360a28cf50f91484a75c282fc8883c0998b8b8c8d (SIL OFL 1.1)
- `unifont`: unifont_jp-18.0.02.hex.gz, unifont-18.0.02.hex.gz from unifoundry.com/pub/unifont/unifont-18.0.02/font-builds/ (SIL OFL 1.1 /
  GPL 2+ with the font exception): only for a character Fusion lacks (none so far; three Chinese ones are put together
  from Fusion's own halves: make_font.py PARTS)
