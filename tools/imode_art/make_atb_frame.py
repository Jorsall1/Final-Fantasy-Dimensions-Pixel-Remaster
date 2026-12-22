#!/usr/bin/env python3
"""make_atb_frame.py [--check] -- assets/imode_effects/sys_atb_frame.png: the battle bar's ATB gauge frame, mockup J3 (PHASE2.md T117,
the user's ART EXCEPTION of 2026-12-18 for this picture only: "You can edit the art for the ATB bar to elongate it ... Try to copy the
Android one-to-one"; the pick: "let's stay with J3, the middle one").
Made from i-mode's own frame btl_system (0, 64) 48 x 7 (its colours 9 / 8 / a = 208 / 184 / 144 grey, the 2-px corner cut, the inside
transparent): its 3-column end caps kept and its middle column (column 3) repeated, all 7 rows at i-mode's own height; the length is the
battle bar's (game/battle_system.cpp's Layout: the gauge between the MP column and the party window's text room, 26 i-mode px at the
guide's sizes). The game draws the caps and repeats the middle column for another length (its fallbacks: never under caps + 10 columns).
btl_system.png is never changed. Labelled "ffd-recreation" inside the PNG and in RECREATIONS.txt beside it.
--check: the installed file equals what this script makes (exit 1 otherwise)."""
import os
import sys

import numpy as np
from PIL import Image, PngImagePlugin

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
SRC = os.path.join(ROOT, "assets/imode/gladiators_hall_v1.7.0/btl_system.png")
OUT = os.path.join(ROOT, "assets/imode_effects/sys_atb_frame.png")
LENGTH = 26  # i-mode px (the guide's: MP column + 7 i-mode px .. the party window's inside right edge - 3)
LABEL = ("btl_system (0, 64)'s 48 x 7 ATB frame lengthened to the battle bar's gauge (" + str(LENGTH) + " x 7): its 3-px end caps kept, its "
         "middle column repeated, every pixel i-mode's (PHASE2.md T117, mockup J3; the user's art exception 2026-12-18); "
         "tools/imode_art/make_atb_frame.py")


def make():
    im = Image.open(SRC)
    assert im.mode == "P"
    a = np.array(im.convert("RGBA"))[64:71, 0:48].copy()
    idx = np.array(im)[64:71, 0:48]
    a[idx == 0] = (0, 0, 0, 0)  # (index 0 = the sheet's transparent colour: the inside shows the window)
    mid = a[:, 3:4]
    assert all(tuple(mid[r, 0, :3]) == ((184, 184, 184) if r in (0, 6) else (0, 0, 0)) for r in range(7)), "btl_system (0, 64) is not the ATB frame"
    return np.concatenate([a[:, 0:3], np.repeat(mid, LENGTH - 6, axis=1), a[:, 45:48]], axis=1)


def main():
    frame = make()
    if sys.argv[1:2] == ["--check"]:
        ok = os.path.exists(OUT) and np.array_equal(np.array(Image.open(OUT).convert("RGBA")), frame) and \
            "ffd-recreation" in Image.open(OUT).info
        print("make_atb_frame: " + ("the installed frame is the script's" if ok else "FAIL: " + os.path.relpath(OUT, ROOT) + " differs or is missing"))
        sys.exit(0 if ok else 1)
    info = PngImagePlugin.PngInfo()
    info.add_text("ffd-recreation", LABEL)
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    Image.fromarray(frame).save(OUT, pnginfo=info)
    lst = os.path.join(os.path.dirname(OUT), "RECREATIONS.txt")
    line = "sys_atb_frame.png: " + LABEL
    have = open(lst).read().splitlines() if os.path.exists(lst) else []
    have = [l for l in have if not l.startswith("sys_atb_frame.png:")] + [line]
    open(lst, "w").write("\n".join(have) + "\n")
    print("make_atb_frame: " + os.path.relpath(OUT, ROOT), frame.shape[1], "x", frame.shape[0])


main()
