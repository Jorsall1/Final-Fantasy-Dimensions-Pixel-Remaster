#!/usr/bin/env python3
"""check_bar_guide.py SHOT.png [--guide GUIDE.gif] -- the battle's bottom bar against the user's guide (PHASE2.md section 3, "BATTLE: THE
USER'S PICTURE WINS", Milestone 156): summary/design-battle-triangle/battle_bar_guide.gif, 1280 x 800, formation 117, Augustin / Diana /
Aigis / Gwendoly / Dusk, the command list open on Augustin (a White Mage: Attack / White Magic / Item). SHOT: the live game in the same
fight and state at 1280 x 800 (one i-mode px = 4 x 4 screen px).
Measured in both pictures on the i-mode grid: the frames' columns (the windows' edges and shared borders), the bottom frame; in each window
every text line's ink top (relative to the bar's top frame line: the guide has T29's black row above its bar, the live bar starts at the
field's end) and the x of every ink part (names, counts, commands, the hand, the triangle, the ATB gauges); the numbers' right edges (the
digits may differ: +-1 for a narrower digit's ink); the party window's colour beside the rows (no lighter band). 0 px off, else exit 1.
The guide's font has no descenders: only the tops and the x places are compared. Canaries (run_tests.sh block bar_guide):
FFD_ROW_CANARY=lit (the band back) / rowdown (the second party row 1 i-mode px down) -> must fail.
Milestone 191 (PHASE2.md T110 / T117): the windows' edges are THE FIXED BAR's (the party window's width per fight, the enemy box from the
game's longest enemy name, the command window the rest: tools/check_row.py's "windows" / "atb"), and the rows one even pitch (J3), so the
guide is compared PER WINDOW: the number of windows and of lines, each window's first line top, every line's first part x from its
window's left frame, the party's numbers' right edges and its gauge (x0, x1) from its window's right frame, the enemy counts' right
edges from theirs (the gauge: check_row.py); and in the live picture every window's lines one pitch apart (the guide's 10 / 11 is gone)."""
import sys
from PIL import Image

S = 4  # screen px per i-mode px at 1280 x 800


def measure(path):
    im = Image.open(path).convert("RGB")
    W, H = im.size
    px = im.load()
    y0 = 520
    gw, gh = W // S, (H - y0) // S
    cell = lambda x, y: px[x * S + 1, y0 + y * S + 1]
    bright = lambda c: c[0] > 200 and c[1] > 200 and c[2] > 200
    yellow = lambda c: c[0] > 200 and c[1] > 200 and c[2] < 90
    ink = lambda c: bright(c) or yellow(c)
    cols = [x for x in range(gw) if sum(bright(cell(x, y)) for y in range(gh)) > gh * 0.5]
    rows = [y for y in range(gh) if sum(bright(cell(x, y)) for x in range(gw)) > gw * 0.8]
    top = rows[0]
    out = {"cols": cols, "bottom": rows[-1] - top, "wins": []}
    for a, b in zip(cols, cols[1:]):
        if b - a <= 4:
            continue
        lines, cur = [], None
        for y in range(top + 2, rows[-1] - 1):
            if any(ink(cell(x, y)) for x in range(a + 2, b - 1)):
                cur = cur or [y, y]
                cur[1] = y
            elif cur:
                lines.append(cur)
                cur = None
        if cur:
            lines.append(cur)
        win = []
        for l0, l1 in lines:
            xs = [x for x in range(a + 2, b - 1) if any(ink(cell(x, y)) for y in range(l0, l1 + 1))]
            parts = []
            for x in xs:
                if parts and x <= parts[-1][1] + 4:
                    parts[-1][1] = x
                else:
                    parts.append([x, x])
            bt = next((y for y in range(l0, l1 + 1) if any(bright(cell(x, y)) for x in range(a + 2, b - 1))), l0)  # (white ink only: no yellow copy)
            win.append((l0 - top, [tuple(p) for p in parts], bt - top))
        out["wins"].append(((a, b), win))
    # (a) the band: the party window's fill between the names and the HP column on the first and third rows
    pa = cols[-2]
    # (M191: between the frame and the names -- T110's wider name column puts a number at the old pa + 57)
    out["fill"] = [cell(pa + 3, top + 6 + k) for k in (0, 2)] + [cell(pa + 3, top + 27 + k) for k in (0, 2)]
    return out


def main(argv):
    args = [a for a in argv[1:] if not a.startswith("--")]
    guide = "/mnt/c/Users/you/Desktop/FFD-pixel-remaster-project/summary/design-battle-triangle/battle_bar_guide.gif"
    if "--guide" in argv:
        guide = argv[argv.index("--guide") + 1]
        args = [a for a in args if a != guide]
    if not args:
        print(__doc__)
        return 2
    g, l = measure(guide), measure(args[0])
    bad = []
    if len(g["wins"]) != len(l["wins"]):
        bad.append("%d windows (guide %d)" % (len(l["wins"]), len(g["wins"])))
    names = ["enemy", "command", "party"]
    for k, (((ga0, ga1), gwin), ((la0, la1), lwin)) in enumerate(zip(g["wins"], l["wins"])):
        name = names[k] if k < 3 else str(k)
        if len(gwin) != len(lwin):
            bad.append("%s window: %d lines (guide %d)" % (name, len(lwin), len(gwin)))
            continue
        tops = [bt for lt, _, bt in lwin if not (name == "command" and lt > l["bottom"] - 12)][1 if name == "command" else 0:]  # (the hand's line)
        if len({b - a for a, b in zip(tops, tops[1:])}) > 1:
            bad.append("%s window: lines at %s, not one pitch apart" % (name, tops))
        for i, ((gt, gp, _), (lt, lp, _)) in enumerate(zip(gwin, lwin)):
            # (a line in the bar's lowest 12 i-mode px -- the triangle -- stands from the bottom frame, as in the guide)
            low = name == "command" and gt > g["bottom"] - 12
            if (i == 0 or low) and (gt - g["bottom"] if low else gt) != (lt - l["bottom"] if low else lt):
                bad.append("%s window line %d: top %d (guide %d)" % (name, i, lt, gt))
            if len(gp) != len(lp):
                bad.append("%s window line %d: %d parts %s (guide %d %s)" % (name, i, len(lp), lp, len(gp), gp))
                continue
            for j, (a, b) in enumerate(zip(gp, lp)):
                num = name == "party" and j in (1, 2) or name == "enemy" and j == len(gp) - 1 and j > 0
                if num:  # (the numbers: right edges from the window's right frame, +-1 for a narrower digit's ink)
                    if abs((a[1] - ga1) - (b[1] - la1)) > 1:
                        bad.append("%s window line %d: number right edge %d from the frame (guide %d)" % (name, i, b[1] - la1, a[1] - ga1))
                elif name == "party" and j == 3:
                    pass  # (T117, M191: the gauge is i-mode's frame now -- its place and fill: tools/check_row.py "atb")
                elif j == 0 and not low:
                    if a[0] - ga0 != b[0] - la0:
                        bad.append("%s window line %d part %d: x %d from the frame (guide %d)" % (name, i, j, b[0] - la0, a[0] - ga0))
    if l["fill"] != g["fill"]:
        bad.append("the party window's fill beside the rows %s (guide %s): a band?" % (l["fill"], g["fill"]))
    for b in bad[:20]:
        print("FAIL", b)
    print("check_bar_guide: %s against the guide: %s" % (args[0].split("/")[-1], "FAILED (%d)" % len(bad) if bad else "0 px off"))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
