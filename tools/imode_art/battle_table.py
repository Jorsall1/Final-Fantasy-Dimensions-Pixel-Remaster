#!/usr/bin/env python3
"""The battle's Android cell -> i-mode cell tables (PHASE2.md STEP 2, P1 and DEFAULT SIZE), made from the two games' own anime data:
  battle_table.py --write    writes src/game/imode_battle_table.inc
  battle_table.py --check    the file is what the original data gives
Nothing here is chosen by eye except the RULES below (which point of the two drawings is put on the same spot)."""
import collections, math, struct, sys

import imode_anime as A

OUT = A.os.path.join(A.ROOT, "src/game/imode_battle_table.inc")

# ---- bodies: an Android sheet's 50 x 50 grid cell holds the i-mode cell at twice its size, from (9, 1) of the cell on (the fallen pose,
# 24 wide, from (1, 1)). Walking sheets 250 x 300 -> 80 x 144: the same grid, only i-mode's last row is fallen 24 / step 16 at x = 32.
# Job sheets 500 x 350 -> 112 x 48: cell k of anime entry 0:1 is cell k of i-mode's.
WALK, JOB = 0, 1


def bodies():
    out = []
    for r in range(6):
        for c in range(5):
            if r < 5: out.append((WALK, 50 * c + 9, 50 * r + 1, 16 * c, 24 * r, 16, 24))
    out += [(WALK, 1, 251, 0, 120, 24, 24), (WALK, 59, 251, 32, 120, 16, 24)]
    a, i = A.android_anime(0, 1), A.imode_anime(0, 1)
    for k, (x, y, w, h) in enumerate(i[0]):
        _, u, v, uw, vh = a[1][k]
        assert (uw, vh, w, h) == (48, 48, 16, 24)
        out.append((JOB, u + 8, v, x, y, w, h))
    return out


def body_of(table, sheet, u, v, w, h):
    """The entry whose grid cell holds the middle of an Android region."""
    cx, cy = (u + w / 2) // 50, (v + h / 2) // 50
    return next((b for b in table if b[0] == sheet and (b[1] // 50, b[2] // 50) == (cx, cy)), None)


def check_bodies(table):
    """Every cell of every body anime both games have: the i-mode anime shows the cell the table names (or the listed difference)."""
    seen, differ = 0, collections.Counter()
    for kind, n in ((0, 6), (1, 1)):
        for i in range(n):
            a, m = A.android_anime(kind, i), A.imode_anime(kind, i)
            for an, (fa, fm) in enumerate(zip(a[2], m[1])):
                if len(fa) != len(fm): continue
                for (_, pa), pm in zip(fa, fm):
                    if len(pa) != 1 or len(pm) != 1: continue
                    _, u, v, w, h = a[1][pa[0][0]]
                    b = body_of(table, JOB if (kind, i) == (0, 1) else WALK, u, v, w, h)
                    seen += 1
                    if b is None or b[3:] != m[0][pm[0][0]]: differ[(kind, i, an)] += 1
    return seen, differ


# ---- weapons and small effects -----------------------------------------------------------------------------------------------------
QUARTER, SPIN2, SPIN8, TIME, SIZE, UPRIGHT = range(6)
# RULES: anime entry 2:k -> per Android anime: (i-mode anime, "grip": both animes' own origin, "mid": the middles of both drawings, mode)
WEAPON = {
    0: [(1, "mid", QUARTER)], 1: [(1, "grip", QUARTER)], 2: [(0, "mid", QUARTER)], 3: [(1, "grip", QUARTER)],
    4: [(0, "mid", QUARTER), (1, "mid", QUARTER), (2, "mid", QUARTER)], 5: [(0, "mid", QUARTER), (1, "mid", UPRIGHT), (2, "mid", UPRIGHT)],
    6: [(0, "mid", QUARTER), (1, "mid", QUARTER)],
    7: [(0, "mid", SPIN2)], 8: [(0, "mid", SPIN2)],  # a flat disc: i-mode has its turning as two drawings, Android squashes and turns one
}
# 3:n -> {Android cell: (i-mode anime, frames, rule, mode)}
SMALL = {
    0: {1: (0, (0, 1, 2, 3), "grip", TIME), 0: (1, (0,), "grip", QUARTER)},
    1: {0: (0, (0, 1, 2, 3), "grip", TIME), 1: (1, (0,), "grip", QUARTER)},
    2: {0: (None, (0,), "mid", UPRIGHT)},            # Android moves single bubbles, i-mode a cloud of them: its large bubble (cell 0)
    3: {0: (0, tuple(range(8)), "mid", SPIN8)},      # the turning sword: eight drawings, 45 degrees apart
    4: {5: (1, (0,), "grip", QUARTER), 4: (1, (1,), "grip", QUARTER), 3: (1, (2,), "grip", QUARTER), 2: (1, (2,), "grip", QUARTER),
        1: (1, (3,), "grip", QUARTER), 0: (1, (3,), "grip", QUARTER), 6: (1, (4,), "grip", QUARTER), 7: (1, (5,), "grip", QUARTER),
        8: (0, (0, 1, 2), "grip", SIZE), 9: (0, (0, 1, 2), "grip", SIZE), 10: (0, (0, 1, 2), "grip", SIZE)},
}


def size(cell, flip):
    return (cell[3], cell[2]) if flip & 4 else (cell[2], cell[3])


def pieces(cells, parts, rule):
    """[(sx, sy, sw, sh, x, y, flip, alpha)]: i-mode pixels from the spot on."""
    out = [cells[c] + (float(x), float(y), f, al) for c, x, y, f, al in parts]
    if rule == "mid":
        x0, y0 = min(p[4] for p in out), min(p[5] for p in out)
        x1 = max(p[4] + size(p[:4], p[6])[0] for p in out)
        y1 = max(p[5] + size(p[:4], p[6])[1] for p in out)
        out = [p[:4] + (p[4] - (x0 + x1) / 2, p[5] - (y0 + y1) / 2) + p[6:] for p in out]
    return out


def weapon_kinds():
    """Weapon sheet -> anime entry 2:k (boot_data.dat section 12, BattleClass::IsWeaponAnimeSetOK). Sheet 0 belongs to things nobody
    attacks with; Android's picture of it is blank."""
    b = A.android_obb().read("boot_data.dat")
    off = struct.unpack_from("<16i", b)
    t, kinds = b[off[12]:off[13]], {}
    for r in range(t[0] << 8 | t[1]):
        for s in t[2 + 16 * r:18 + 16 * r]:
            if not s: break
            kinds[s - 1] = r
    kinds[0] = -1
    return [kinds[s] for s in range(17)]


def cells():
    """[(group, u, v, w, h, spot x, spot y (in the region), mode, [frame: pieces])]; group k = weapon entry 2:k, 16 + n = small effect 3:n"""
    out = []
    for k, rules in WEAPON.items():
        (_, ac, an), (ic, im) = A.android_anime(2, k), A.imode_anime(2, k)
        for a, (ia, rule, mode) in enumerate(rules):
            c, x, y = an[a][0][1][0][:3]
            _, u, v, w, h = ac[c]
            frames = im[ia] if mode == SPIN2 else im[ia][:1]
            spot = (-x, -y) if rule == "grip" else (w / 2, h / 2)
            out.append((k, u, v, w, h) + spot + (mode, [pieces(ic, f, rule) for f in frames]))
    for n, rules in SMALL.items():
        (_, ac, an), (ic, im) = A.android_anime(3, n), A.imode_anime(3, n)
        at = {p[0]: p for fr in an for _, ps in fr for p in ps}
        for c, (ia, fs, rule, mode) in sorted(rules.items()):
            _, u, v, w, h = ac[c]
            spot = (-at[c][1], -at[c][2]) if rule == "grip" else (w / 2, h / 2)
            parts = [im[ia][f] for f in fs] if ia is not None else [[(0, 0, 0, 0, 255)]]
            out.append((16 + n, u, v, w, h) + spot + (mode, [pieces(ic, p, rule) for p in parts]))
    return out


# ---- the weapon in the hand (effects 2:2..2:23) ------------------------------------------------------------------------------------
def runs(values):
    """[(first, end, value)] of a list, None left out"""
    out = []
    for t, v in enumerate(values):
        if out and out[-1][1] == t and out[-1][2] == v: out[-1][1] = t + 1
        else: out.append([t, t + 1, v])
    return [tuple(r) for r in out if r[2] is not None]


def place(layer, t):
    """i-mode pixels from the attacker's middle (class g, method a(g, ...): bits 4-5 / 6-7 = half the 16 x 24 body to a side)"""
    _, a, x, y = A.at_time(layer["places"], t)
    return x + (0, -8, 8)[a >> 4 & 3], y + (0, -12, 12)[a >> 6 & 3]


def hands():
    """[(effect, layer, first tick, end tick, piece)]: the piece placed from the attacker's middle, Android pixels.
    The weapon stands to the body as in i-mode's own frame (so it meets that drawing's hand); the body is at Android's place."""
    rows = []
    for e in range(2, 24):
        an, (n, layers) = A.AndroidEffect(2, e), A.imode_effect(2, e)
        aw = [i for i, l in enumerate(an.layers) if not l[0] and l[1] == 3 and l[2] == 2]
        ab = next(i for i, l in enumerate(an.layers) if not l[0] and l[1] == 3 and l[2] == 0)
        iw, ib = [l for l in layers if l["pack"] == 1], next(l for l in layers if l["pack"] == 0)
        body_a, body_i = runs([(an.at(ab, t) or [None])[0] for t in range(an.ticks)]), runs([A.at_time(ib["views"], t)[1] for t in range(n)])
        for nth, L in enumerate(aw):
            if e in (12, 13) and nth > 0: continue   # the harp's notes fly
            w = iw[0] if e == 2 else iw[nth]         # (2:2 has the sword twice: behind the body, then before it)
            cs, anims = A.imode_anime(2, w["entry"])
            shown = [(A.at_time(w["views"], t) or (0, None))[1] for t in range(n)]
            changes_i = [r[0] for r in runs([None if shown[t] is None else (shown[t],) + place(w, t) for t in range(n)])]
            changes_a = [r[0] for r in runs([an.at(L, t) for t in range(an.ticks)])]
            seg = lambda rs, t: next(i for i, r in enumerate(rs) if r[0] <= t < r[1])
            # the same number of changes, each in the same phase of the body: one by one; else by the share of the phase that is over
            paired = e != 2 and len(changes_a) == len(changes_i) and all(seg(body_a, x) == seg(body_i, y) for x, y in zip(changes_a, changes_i))
            first = None
            for t in range(an.ticks):
                now = an.at(L, t)
                if now is None: continue
                s = seg(body_a, t)
                if 16 <= e <= 21 and s > 0: break    # thrown: it flies on Android's way (the cell table)
                if paired:
                    ti = changes_i[max(i for i, x in enumerate(changes_a) if x <= t)]
                else:
                    (a0, a1, _), (i0, i1, _) = body_a[s], body_i[s]
                    ti = i0 + (t - a0) * (i1 - i0) // (a1 - a0)
                while shown[ti] is None: ti -= 1     # (i-mode hides it sooner: its last drawing stays)
                if e in (10, 11) and nth == 0: ti = 0  # the arrow: Android's motion from i-mode's first place
                (wx, wy), (bx, by), (_, ox, oy, _) = place(w, ti), place(ib, ti), an.at(ab, t)
                if e in (10, 11) and nth == 0:
                    first = first or now
                    ox, oy = ox + now[1] - first[1], oy + now[2] - first[2]
                parts = anims[shown[ti]][0]
                assert len(parts) == 1
                c, px, py, f, al = parts[0]
                row = (e, L, cs[c] + (round(2 * (wx - bx + px) + ox), round(2 * (wy - by + py) + oy), f, al))
                if rows and tuple(rows[-1][:2]) == row[:2] and rows[-1][3] == t and rows[-1][4] == row[2]: rows[-1][3] = t + 1
                else: rows.append([e, L, t, t + 1, row[2]])
    return [tuple(r) for r in rows]


def text():
    b = bodies()
    seen, differ = check_bodies(b)
    num = lambda v: "%g" % v
    o = ["// Made by tools/imode_art/battle_table.py from the two games' own anime data: do not edit (battle_table.py --write / --check).",
         "// Bodies: %d anime frames of both games compared; %d where i-mode's anime shows another pose than Android's (the drawing that" % (seen, sum(differ.values())),
         "// is Android's pose is shown): " + ", ".join("%d:%d anime %d" % k for k in sorted(differ)),
         "constexpr Body kBodies[] = {  // sheet, Android x, y, i-mode x, y, w, h"]
    o += ["    {%d, %d, %d, %d, %d, %d, %d}," % r for r in b]
    o += ["};", "constexpr int8_t kWeaponKind[] = {" + ", ".join(map(str, weapon_kinds())) + "};  // weapon sheet -> anime entry 2:k (-1 blank)"]
    ps, fs, cs = [], [], []
    for g, u, v, w, h, ax, ay, mode, frames in cells():
        cs.append("    {%d, %d, %d, %d, %d, %s, %s, %d, %d, %d}," % (g, u, v, w, h, num(ax), num(ay), mode, len(fs), len(frames)))
        for f in frames:
            fs.append("{%d, %d}" % (len(ps), len(f)))
            ps += ["    {%d, %d, %d, %d, %s, %s, %d, %d}," % (p[:4] + (num(p[4]), num(p[5])) + p[6:]) for p in f]
    o += ["constexpr Piece kPieces[] = {  // i-mode x, y, w, h; place from the spot (i-mode pixels), flip, alpha"] + ps + ["};"]
    o += ["constexpr Frame kFrames[] = {" + ", ".join(fs) + "};"]
    o += ["constexpr Cell kCells[] = {  // group, Android x, y, w, h, spot in it, mode, first frame, frames"] + cs + ["};"]
    o += ["constexpr Hand kHands[] = {  // effect 2:n, layer, ticks from / to, i-mode x, y, w, h, place from the attacker's middle (Android pixels), flip, alpha"]
    o += ["    {%d, %d, %d, %d, {%d, %d, %d, %d, %d, %d, %d, %d}}," % (r[:4] + r[4]) for r in hands()] + ["};", ""]
    return "\n".join(o)


if __name__ == "__main__":
    t = text()
    if sys.argv[1:] == ["--write"]:
        open(OUT, "w").write(t)
        print("battle_table: written,", t.count("\n"), "lines")
    elif sys.argv[1:] == ["--check"]:
        ok = open(OUT).read() == t
        print("battle_table:", "ok" if ok else "src/game/imode_battle_table.inc is not what the original data gives")
        sys.exit(not ok)
    else:
        sys.exit(__doc__)
