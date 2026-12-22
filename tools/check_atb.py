#!/usr/bin/env python3
"""check_atb.py SHOT.png LOG [--scale S] -- T117 (Milestone 191, PHASE2.md, the user's pick J3): the ATB gauges in a battle screenshot
against i-mode's frame. LOG: the same run's FFD_ROW_LOG output (its last "atbrow" lines: each gauge's x, y, length in view px). SCALE:
screen px per view px (2 at 1280 x 800 / 1280 x 768, 1 at 640 x 384). The view's offset in the screen is found (the one where every
frame matches).
Per gauge, every pixel of its 7 i-mode rows (each i-mode px = 2 view px):
  frame   the caps and the top / bottom lines = assets/imode_effects/sys_atb_frame.png (tools/imode_art/make_atb_frame.py: btl_system
          (0, 64)'s own colours), the middle column repeated to the length; its transparent inside left to what is under it
  fill    rows 2..4 from column 3: a run from the left of the verified colours -- rows 2 / 4 one edge colour, row 3 its core colour (the pair
          one of the verified DrawPlayerParamWindow's: ready / Haste / normal / Slow / charging) -- then nothing of them to the right cap
Exit 1 on any difference. Canaries (run_tests.sh block t117): FFD_ROW_CANARY=atbswap -> the pair check fails."""
import os
import re
import sys

from PIL import Image

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
FRAME = os.path.join(ROOT, "assets/imode_effects/sys_atb_frame.png")
PAIRS = {((0x28, 0x30, 0x90), (0xf8, 0xe0, 0x00)): "ready", ((0xb4, 0x18, 0x18), (0xf8, 0x30, 0x30)): "haste",
         ((0xd0, 0xd0, 0xd0), (0xf8, 0xf8, 0xf0)): "normal", ((0x10, 0xa0, 0xa0), (0x28, 0xf8, 0xf8)): "slow",
         ((0x00, 0xf8, 0x78), (0xf8, 0xf8, 0xf8)): "charging"}
EDGES = {e for e, _ in PAIRS}


def main(argv):
    args = [a for a in argv[1:] if not a.startswith("--")]
    scale = int(argv[argv.index("--scale") + 1]) if "--scale" in argv else 2
    args = [a for a in args if not (("--scale" in argv) and a == str(scale))]
    if len(args) < 2:
        print(__doc__)
        return 2
    shot = Image.open(args[0]).convert("RGB")
    px, W, H = shot.load(), shot.size[0], shot.size[1]
    rows = []
    for line in open(args[1], errors="replace"):
        if line.startswith("rowframe "):
            rows = []
        elif line.startswith("atbrow "):
            f = line.split()
            rows.append((int(f[1]), float(f[2]), float(f[3]), int(float(f[4]))))
    if not rows:
        print("check_atb: FAIL: no atbrow lines in " + args[1])
        return 1
    fr = Image.open(FRAME).convert("RGBA")
    fw = fr.size[0]
    u = 2 * scale  # screen px per i-mode px

    def frame_px(col, r, n):  # the frame's pixel at i-mode column `col` of an n-column gauge
        c = col if col < 3 else fw - (n - col) if col >= n - 3 else 3
        return fr.getpixel((c, r))

    def at(x, y, ox, oy, col, r):
        sx, sy = int((x + ox) * scale) + col * u + u // 2, int((y + oy) * scale) + r * u + u // 2
        return px[sx, sy] if 0 <= sx < W and 0 <= sy < H else None

    best = None
    for ox in range(0, 200, 2):
        for oy in range(0, 60, 1):
            ok = True
            for _, x, y, ln in rows:
                n = ln // 2
                for col in (0, 1, 2, 3, n - 1):
                    for r in range(7):
                        p = frame_px(col, r, n)
                        if p[3] and at(x, y, ox, oy, col, r) != p[:3]:
                            ok = False
                            break
                    if not ok:
                        break
                if not ok:
                    break
            if ok:
                best = (ox, oy)
                break
        if best:
            break
    if best is None:
        print("check_atb: FAIL: no place where the gauges' frames match sys_atb_frame.png")
        return 1
    ox, oy = best
    bad, seen = [], set()
    for k, x, y, ln in rows:
        n = ln // 2
        for col in range(n):
            for r in range(7):
                p = frame_px(col, r, n)
                if p[3] and at(x, y, ox, oy, col, r) != p[:3]:
                    bad.append("gauge %d: frame pixel (%d, %d) %s, the frame's %s" % (k, col, r, at(x, y, ox, oy, col, r), p[:3]))
        edge = [at(x, y, ox, oy, col, 2) for col in range(3, n - 3)]
        core = [at(x, y, ox, oy, col, 3) for col in range(3, n - 3)]
        low = [at(x, y, ox, oy, col, 4) for col in range(3, n - 3)]
        filled = 0
        while filled < len(edge) and edge[filled] in EDGES:
            filled += 1
        if filled:
            pair = (edge[0], core[0])
            if pair not in PAIRS:
                bad.append("gauge %d: colours %s / %s are none of the verified pairs" % (k, edge[0], core[0]))
            else:
                seen.add(PAIRS[pair])
            for c in range(filled):
                if edge[c] != edge[0] or low[c] != edge[0] or core[c] != core[0]:
                    bad.append("gauge %d: fill column %d rows 2..4 %s %s %s (want %s %s %s)" % (k, c + 3, edge[c], core[c], low[c], edge[0], core[0], edge[0]))
                    break
        if any(e in EDGES and e == edge[0] for e in edge[filled:]) if filled else False:
            bad.append("gauge %d: fill colour after its end" % k)
    for b in bad[:12]:
        print("check_atb: FAIL " + b)
    print("check_atb: %s: %d gauges at view offset %s, fills %s: %s" % (os.path.basename(args[0]), len(rows), best, sorted(seen),
                                                                        "FAILED (%d)" % len(bad) if bad else "ok"))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
