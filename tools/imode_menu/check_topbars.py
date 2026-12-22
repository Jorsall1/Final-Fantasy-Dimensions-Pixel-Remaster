#!/usr/bin/env python3
"""check_topbars.py -- PHASE2.md T34 (Milestone 154): every thin top bar is ONE solid opaque blue, its grey border and corners opaque.

  check_topbars.py SCREEN PNG LOG [SCREEN PNG LOG ...]
      LOG holds the run's "imodebar: <screen> ix iy iw ih view vw vh" lines (FFD_TOPBAR_LOG=1, game/imode_window); PNG is a screenshot of that
      run taken while the bar of SCREEN (banner, battle, shop, config, ...) is fully shown. One sample per i-mode pixel (its centre; the
      renderer scales with GL_NEAREST), at any window size:
        - the three border lines (outer to inner 180, 248, 120) and the opaque pixels of the four corner pieces (icon_all (0,40) (4,40) (0,44)
          (4,44), build 1.7.0) exactly their colours: nothing of the map through them;
        - the fill's first and last row and its first and last 5 columns (the text's room: PHASE2.md section 3) exactly the one blue
          (the jar's band 3, RGB 39 39 130): opaque, no bands -- except under a menu hand standing in the bar ("imodebar-hand: x y w h",
          its cell with the bob);
        - no fill pixel has the colour of any of the jar's other 7 bands.
Canary: FFD_TOPBAR_CANARY=1 (band 0 left over the fill's top rows) -> must fail."""
import os, re, sys

from PIL import Image

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
BLUE = (39, 39, 130)
BANDS = [(56 - i * 40 // 7, 56 - i * 40 // 7, 160 - i * 72 // 7) for i in range(8)]
BORDER = [180, 248, 120]


def icon_cells():
    im = Image.open(os.path.join(ROOT, "assets/imode/gladiators_hall_v1.7.0/icon_all.png")).convert("RGBA")
    return {k: [[im.getpixel((sx + i, sy + j)) for i in range(4)] for j in range(4)] for k, (sx, sy) in
            {"tl": (0, 40), "tr": (4, 40), "bl": (0, 44), "br": (4, 44)}.items()}


def check(screen, png, log):
    bars = [l.split()[1:] for l in open(log, errors="replace") if l.startswith("imodebar: ")]
    bars = [b for b in bars if b[0] == screen]
    if not bars:
        return [f"{png}: no {screen} bar in {log}"]
    hands = [tuple(int(v) for v in l.split()[1:5]) for l in open(log, errors="replace") if l.startswith("imodebar-hand: ")]
    in_hand = lambda i, j: any(hx <= i < hx + hw and hy <= j < hy + hh for hx, hy, hw, hh in hands)
    im = Image.open(png).convert("RGB")
    W, H = im.size
    bad = []
    for b in bars:
        x, y, w, h, vw, vh = (int(b[i]) for i in (1, 2, 3, 4, 6, 7))
        sx, sy = W / float(vw), H / float(vh)  # (screen px per layout px)

        def at(i, j):
            return im.getpixel((min(W - 1, int((i + 0.5) * 2 * sx)), min(H - 1, int((j + 0.5) * 2 * sy))))
        errs = []
        for k in range(3):
            g = (BORDER[k],) * 3
            for i in range(x + 4, x + w - 4):
                for j in (y + k, y + h - 3 + k):
                    if at(i, j) != g: errs.append(("border", i, j, at(i, j)))
            for j in range(y + 4, y + h - 4):
                for i in (x + k, x + w - 3 + k):
                    if at(i, j) != g: errs.append(("border", i, j, at(i, j)))
        cells = icon_cells()
        for k, (cx, cy) in {"tl": (x, y), "tr": (x + w - 4, y), "bl": (x, y + h - 4), "br": (x + w - 4, y + h - 4)}.items():
            for j in range(4):
                for i in range(4):
                    c = cells[k][j][i]
                    if c[3] == 255 and at(cx + i, cy + j) != c[:3]: errs.append(("corner", cx + i, cy + j, at(cx + i, cy + j)))
        corner = lambda i, j: (i < x + 4 or i >= x + w - 4) and (j < y + 4 or j >= y + h - 4)
        for j in range(y + 3, y + h - 3):
            for i in range(x + 3, x + w - 3):
                if corner(i, j): continue
                c = at(i, j)
                edge = j in (y + 3, y + h - 4) or i < x + 8 or i >= x + w - 8
                if edge and c != BLUE and not in_hand(i, j): errs.append(("fill", i, j, c))
                elif c != BLUE and c in BANDS: errs.append(("band", i, j, c))
        print(f"topbar {screen} {x} {y} {w} {h} view {vw}x{vh} png {W}x{H}: {len(errs)} wrong pixels" + (f", first {errs[:3]}" if errs else ""))
        if errs: bad.append(f"{png}: {screen} bar {len(errs)} wrong pixels")
    return bad


def main():
    a = sys.argv[1:]
    if not a or len(a) % 3:
        sys.exit(__doc__)
    bad = []
    for k in range(0, len(a), 3):
        bad += check(*a[k:k + 3])
    print(f"topbars: {len(a) // 3} screenshots, " + ("FAILED: " + "; ".join(bad) if bad else "every bar one solid blue, border and corners opaque: passed"))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
