#!/usr/bin/env python3
"""make_sys_standin.py -- assets/imode_effects/sys_standin.png: the English MISS!! and STUN in i-mode's style (user 2026-12-16, option 3:
i-mode has these words in Japanese only, btl_system's ミス!! and スタン). Made as i-mode makes its words: letters 5 pixels tall, strokes one
pixel wide, one column between letters, a one-pixel outline in i-mode's dark (33, 33, 33); MISS!! in ミス!!'s white, STUN in スタン's
yellow (both colours read from btl_system.png). Labelled "ffd-standin" inside the PNG and in STAND-INS.txt beside it.
Layout (game/imode_sys_table.inc, tools/imode_art/sys_table.py): MISS!! in (0, 0, 28, 8), STUN in (0, 8, 36, 8).
(Milestone 142, PHASE2.md T23) AUTO in (0, 16, 17, 7): the auto battle's mark (no i-mode picture has one; user 2026-12-16), the same letters, face
btl_system's light magenta (255, 5, 247; user's choice); drawn by game/battle_system.cpp's AutoMark (not an Android cell).
"""
import os

import numpy as np
from PIL import Image, PngImagePlugin

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT = os.path.join(ROOT, "assets/imode_effects/sys_standin.png")
GLYPHS = {
    "M": ["X...X", "XX.XX", "X.X.X", "X...X", "X...X"],
    "I": ["X", "X", "X", "X", "X"],
    "S": ["XXX", "X..", "XXX", "..X", "XXX"],
    "!": ["X", "X", "X", ".", "X"],
    "T": ["XXX", ".X.", ".X.", ".X.", ".X."],
    "U": ["X.X", "X.X", "X.X", "X.X", "XXX"],
    "N": ["X..X", "XX.X", "X.XX", "X..X", "X..X"],
    "A": [".X.", "X.X", "XXX", "X.X", "X.X"],
    "O": ["XXX", "X.X", "X.X", "X.X", "XXX"],
}
MAGENTA = (255, 5, 247)  # (T23) btl_system's magenta digit row
DARK = (33, 33, 33)


def colour(x, y, w, h):
    """The face colour of an i-mode word (its colour that is not the outline)."""
    im = np.array(Image.open(os.path.join(ROOT, "assets/imode/gladiators_hall_v1.7.0/btl_system.png")).convert("RGBA"))
    c = im[y:y + h, x:x + w].reshape(-1, 4)
    faces = [tuple(p[:3]) for p in c if p[3] and tuple(p[:3]) != DARK]
    return max(set(faces), key=faces.count)


def word(text, face):
    cols = []
    for k, ch in enumerate(text):
        if k: cols.append(["."] * 5)
        g = GLYPHS[ch]
        cols += [[g[r][c] for r in range(5)] for c in range(len(g[0]))]
    w = len(cols) + 2
    a = np.zeros((7, w, 4), np.uint8)
    on = np.zeros((7, w), bool)
    for c, col in enumerate(cols):
        for r, v in enumerate(col): on[r + 1, c + 1] = v == "X"
    edge = np.zeros_like(on)
    for dy in (-1, 0, 1):
        for dx in (-1, 0, 1):
            edge |= np.roll(np.roll(on, dy, 0), dx, 1)
    a[edge] = (*DARK, 255)
    a[on] = (*face, 255)
    return a


def main():
    sheet = np.zeros((24, 40, 4), np.uint8)
    im = np.array(Image.open(os.path.join(ROOT, "assets/imode/gladiators_hall_v1.7.0/btl_system.png")).convert("RGB")).reshape(-1, 3)
    assert (im == MAGENTA).all(-1).any(), "btl_system has no (255, 5, 247)"
    auto = word("AUTO", MAGENTA)
    assert auto.shape[1] == 17
    sheet[16:23, 0:17] = auto
    miss, stun = word("MISS!!", colour(0, 48, 16, 8)), word("STUN", colour(48, 64, 32, 8))
    sheet[0:7, 0:miss.shape[1]] = miss
    sheet[8:15, 0:stun.shape[1]] = stun
    info = PngImagePlugin.PngInfo()
    info.add_text("ffd-standin", "drawn new in the i-mode style after Android sysimg1_0.dat's English MISS!! and STUN: i-mode has them in Japanese only "
                  "(btl_system's ミス!! / スタン, whose letter size, outline and colours it uses); user 2026-12-16. "
                  "AUTO (Milestone 142, T23): the auto battle's mark, i-mode has none; the same letters in btl_system's magenta; user 2026-12-16")
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    Image.fromarray(sheet).save(OUT, pnginfo=info)
    lst = os.path.join(os.path.dirname(OUT), "STAND-INS.txt")
    line = "sys_standin.png: drawn new in the i-mode style (MISS!! / STUN in English) after Android sysimg1_0.dat; tools/imode_art/make_sys_standin.py"
    line2 = "sys_standin.png (0, 16, 17, 7): AUTO, the auto battle's mark (T23, user 2026-12-16), drawn new in the same style; i-mode has no such picture"
    have = open(lst).read().splitlines()
    for l in (line, line2):
        if l not in have: open(lst, "a").write(l + "\n")
    print("make_sys_standin: " + os.path.relpath(OUT, ROOT), miss.shape[1], "x 7 and", stun.shape[1], "x 7")


main()
