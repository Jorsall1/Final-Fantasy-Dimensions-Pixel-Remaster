#!/usr/bin/env python3
"""src/game/imode_field_table.inc: which i-mode pixels stand for each frame of the field sheets whose i-mode sheet has another layout,
from both games' own files: Android's field_anm.dat (block / anime / frame) and i-mode's field animes (scratchpad pack 5, entry 19), which
number blocks and animes alike. The event data of both games (the same map and cell) settled the rows of OTHER.

usage: field_table.py --write | --check | --md"""
import functools, glob, os, re, struct, sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import imode_anime as A  # noqa: E402
OUT = os.path.join(ROOT, "src/game/imode_field_table.inc")

# image: (Android palettes, i-mode sheet w, h, Android block -> i-mode block)
SHEETS = {
    61: (None, 144, 112, {12: 12}), 161: (None, 144, 112, {12: 12}), 64: (None, 32, 16, {54: 7}), 65: (None, 32, 16, {54: 7}),
    85: (None, 64, 24, {13: 13}), 86: (None, 48, 24, {1: 1}), 92: (None, 48, 16, {18: 18}), 93: (None, 40, 40, {14: 14, 41: 41}),
    94: (None, 32, 32, {15: 15}), 99: (None, 16, 24, {16: 16}), 133: ((1,), 16, 16, {7: 7}),
    138: (None, 56, 24, {24: 24}), 141: (None, 72, 72, {25: 25}), 151: (None, 48, 16, {51: 18}), 163: (None, 48, 16, {58: 18}),
    164: (None, 72, 72, {25: 25}), 177: (None, 125, 150, {7: 7}), 199: (None, 120, 40, {45: 45}), 200: (None, 96, 32, {46: 46}),
    206: (None, 88, 32, {49: 49}), 211: (None, 16, 24, {10: 10}), 212: (None, 16, 16, {7: 7})}
# (image, Android block, anime) -> i-mode anime, where the numbers differ: why
OTHER = {
    (61, 12, 7): (1, "Android's extra step between the lowered head and the raised one: i-mode goes straight to the raised one"),
    (161, 12, 7): (1, "the same"),
    (85, 13, 3): (1, "the light without its disc: i-mode draws one light"),
    (92, 18, 1): (0, "the camp fire: i-mode's only one"),
    (94, 15, 6): (1, "the same nine events of one map (Android 11:2640, i-mode Gladiator's Hall) have anime 6 / 1"),
    (99, 16, 4): (1, "more falling stars: i-mode has one kind"),
    (151, 51, 1): (0, "i-mode's events: block 18, anime 0"), (163, 58, 1): (0, "i-mode's events: block 18, anime 0"),
    (199, 45, 3): (0, "the stone statue: the standing one in greys"),
    (200, 46, 1): (0, "i-mode has the turning whirl only")}
# Android puts these at another place than i-mode (whirl: on the cell, not above it; lying lightning: from the cell to the right): middle on middle
MOVED = {(94, 15, 5), (200, 46, 1)}
TIMES = {(163, 58, 1): (15, 19, 24)}  # Android lets the rock rest for 15 ticks, then it glints
UNUSED = {(93, 14, 4)}  # no event and no script of the game shows it, i-mode has none: no row (drawn, it would be counted as missing)
# Android anime -> the extra copy of the sheet without its colours (made in memory, below the sheet)
GREY = {(199, 45, 3)}
# the i-mode sheet of another palette, with the colours Android changes between the two (in memory)
RECOLOUR = {(133, 1): 0}


@functools.lru_cache(None)
def android_block(k):
    b = A.android_obb().read("field_anm.dat")
    u = struct.unpack_from
    n = u("<i", b)[0]
    off = [u("<i", b, 4 + 4 * i)[0] for i in range(n)] + [len(b)]
    e = b[off[k]:off[k + 1]]
    o = u("<6i", e)
    na, nc, _ = u("<ihh", e, o[0])
    cells = [u("<5h", e, o[1] + 10 * i)[1:] for i in range(nc)]
    out = []
    for i in range(na):
        nf, first, nl, fl = u("<4i", e, o[2] + 16 * i)
        frames = []
        for f in range(nf):
            d, c, fp = u("<hhi", e, o[4] + 8 * (first + f))
            frames.append((d, [u("<6hIf", e, o[5] + 20 * (fp + q)) for q in range(c)]))
        out.append((frames, [u("<3h", e, o[3] + 6 * (fl + j)) for j in range(nl)]))
    return cells, out


def imode_bytes(k):
    for b in A.BUILDS:
        p = A.X.pack_entries(A._scratchpad(b)[5][19])
        if k < len(p) and p[k]:
            return p[k]
    raise KeyError(k)


@functools.lru_cache(None)
def imode_block(k):
    """-> cells, [(frames [(steps, parts)], loop first frame, loop last frame)]"""
    b = imode_bytes(k)
    cells, animes = A.anime_of(b)
    q, out = A.u16(b, 4), []
    for i, frames in enumerate(animes):
        at = q + A.u16(b, q + 1 + 2 * i)
        steps = [b[at + A.u16(b, at + 3 + 2 * f)] for f in range(b[at])]
        out.append((list(zip(steps, frames)), b[at + 1], b[at + 2]))
    return cells, out


def box(parts, cells, zoom):
    q = None
    for p in parts:
        w, h = cells[p[0]][2:4]
        flip = p[5] if len(p) > 6 else p[3]
        if flip & 4: w, h = h, w
        r = (p[1] * zoom, p[2] * zoom, (p[1] + w) * zoom, (p[2] + h) * zoom)
        q = r if q is None else (min(q[0], r[0]), min(q[1], r[1]), max(q[2], r[2]), max(q[3], r[3]))
    return q


def union(frames, cells, zoom):
    bs = [b for b in (box(p, cells, zoom) for _, p in frames) if b]
    return (min(b[0] for b in bs), min(b[1] for b in bs), max(b[2] for b in bs), max(b[3] for b in bs)) if bs else None


def build():
    """-> [(image, block, anime, i-mode block, i-mode anime, loop start, loop length, moved, [(until, [part])])]; part = (sheet x, y, w, h,
    x, y, flip, alpha), places in i-mode pixels from the chara's point"""
    rows = []
    for image, (_, sw, sh, blocks) in SHEETS.items():
        for ab, ib in blocks.items():
            acells, aan = android_block(ab)
            icells, ian = imode_block(ib)
            for n, (aframes, loops) in enumerate(aan):
                if (image, ab, n) in UNUSED: continue
                m = OTHER.get((image, ab, n), (n,))[0]
                if (image, ab) in ((151, 51), (163, 58)) and n == 0: aframes, m = [(1, [])], None
                if image == 200 and n == 0: m = None
                if m is not None and m >= len(ian):
                    raise SystemExit(f"field_table: image {image} block {ab} anime {n}: i-mode has none")
                iframes, first, last = ian[m] if m is not None else ([(1, [])], 0, 0)
                if loops:  # (a frame after the loop's end is never reached)
                    t = 0
                    aframes = [f for f in aframes if (t := t + f[0]) <= loops[0][1]]
                total = sum(d for d, _ in aframes)
                start, loop = (loops[0][0], loops[0][1] - loops[0][0]) if loops else (0, 0)
                assert not loops or (len(loops) == 1 and loops[0][2] == 0 and loops[0][1] == total), (image, ab, n)
                move = (0, 0)
                if (image, ab, n) in MOVED:
                    a, i = union(aframes, acells, 1), union(iframes, icells, 2)
                    move = tuple(int(round((a[k] + a[k + 2] - i[k] - i[k + 2]) / 4)) for k in (0, 1))
                if (image, ab, n) in TIMES: ends = TIMES[image, ab, n]
                elif len(iframes) == len(aframes):
                    ends, t = [], 0
                    for d, _ in aframes: t += d; ends.append(t)
                else:
                    # another number of drawings: i-mode's own lengths (one step = two ticks) fitted to Android's loop, or to the nearest
                    # whole number of its loops; what comes before the loop to what comes before it
                    cut = first if last > first and start else 0
                    parts = [(0, start, iframes[:cut]), (start, total - start, iframes[cut:])]
                    if loop:
                        own = 2 * sum(s for s, _ in parts[1][2])
                        loop *= max(1, round(own / loop))
                        parts[1] = (start, loop, parts[1][2])
                    ends = []
                    for at, length, fr in parts:
                        s, t = sum(x for x, _ in fr), 0
                        for x, _ in fr: t += x; ends.append(at + int(length * t / s + 0.5))
                steps = []
                for until, (_, parts) in zip(ends, iframes):
                    out = []
                    for c, x, y, flip, alpha in parts:
                        cx, cy, cw, ch = icells[c]
                        if cx >= sw or cy >= sh: continue  # (outside the sheet: nothing is there)
                        assert cx + cw <= sw and cy + ch <= sh, (image, ab, n, icells[c])
                        out.append((cx, cy + (sh if (image, ab, n) in GREY else 0), cw, ch, x + move[0], y + move[1], flip, alpha))
                    steps.append((until, out))
                rows.append((image, ab, n, ib, m, start if loop else 0, loop, move, steps))
    return rows


SKY = {3: (240, 160), 4: (144, 72)}  # feimg<n> and the size of i-mode's picture


def sky():
    """The parts of i-mode's sky block (pack 5, entry 16, number 2): the back picture, then the cloud strips from the far one to the near one"""
    cells, animes = A.anime_of(A.X.pack_entries(A._scratchpad(A.BUILDS[0])[5][16])[2])
    return [[tuple(cells[c]) + (x, y, flip, alpha) for c, x, y, flip, alpha in a[0]] for a in animes]


# The five 50 x 48 pictures of fldchr<k>_<p>_1 in the sheets of fldchr<k>_<p> (pixel for pixel Android's: poses() checks it), whose i-mode
# cells battle_table.py has: walking sheet, job sheet, wolf.
POSES = {"walk": ((0, 0), (0, 3), (4, 3), (0, 5), (4, 4)), "job": ((0, 0), (0, 0), (6, 0), (0, 0), (0, 1)), "wolf": ((0, 0),),
         "lute": ((0, 0), (0, 2), (4, 3), (0, 5), (4, 4))}  # (26: his second picture is the one walking to the left)


def text():
    rows = build()
    sheets, animes, steps, parts = [], [], [], []
    for image, (pals, w, h, _) in SHEETS.items():
        for p in pals or (-1,):
            src = RECOLOUR.get((image, p), -1)
            sheets.append(f"    {{{image}, {p}, {src}, {w}, {h}, {int((image, p) in RECOLOUR)}, {int(any(g[0] == image for g in GREY))}}},")
    for image, ab, n, _, _, start, loop, _, st in rows:
        animes.append(f"    {{{image}, {ab}, {n}, {start}, {loop}, {len(steps)}, {len(st)}}},")
        for until, ps in st:
            steps.append(f"    {{{until}, {len(parts)}, {len(ps)}}},")
            parts += ["    {%d, %d, %d, %d, %d, %d, %d, %d}," % p for p in ps]
    sky_layers = []
    for ps in sky():
        sky_layers.append(f"    {{0, {len(parts)}, {len(ps)}}},")
        parts += ["    {%d, %d, %d, %d, %d, %d, %d, %d}," % p for p in ps]
    cells = {"walk": lambda c, r: BODY[c, r], "job": lambda c, r: JOB[c, r], "lute": lambda c, r: BODY[c, r], "wolf": lambda c, r: (24 * c, 24 * r, 24, 24)}
    poses = ["    {%d, %d, %d, %d, %d, %d}," % ((k, i) + cells[n](*c)) for k, n in enumerate(POSES) for i, c in enumerate(POSES[n])]
    o = ["// Made by tools/imode_art/field_table.py from both games' files: do not edit.",
         "constexpr FieldSheet kFieldSheets[] = {  // image, Android palette (-1 any), i-mode palette (-1 the same), w, h, recoloured, grey copy"] + sheets + ["};",
         "constexpr FieldAnime kFieldAnimes[] = {  // image, Android block, anime, loop start, loop length (0: the last step stays), first step, steps"] + animes + ["};",
         "constexpr FieldStep kFieldSteps[] = {  // until this tick, first part, parts"] + steps + ["};",
         "constexpr FieldStep kSkyLayers[] = {  // (0), first part, parts: the back picture, the cloud strips"] + sky_layers + ["};",
         "constexpr FieldPart kFieldParts[] = {  // sheet x, y, w, h, place, flip, alpha"] + parts + ["};",
         "constexpr PoseCell kPoses[] = {  // sheet kind (0 walking, 1 job, 2 wolf, 3 walking, sheet 26), picture of fldchr<k>_<p>_1, i-mode x, y, w, h"] + poses + ["};", ""]
    return "\n".join(o)


def bodies(kind):
    """battle_table.py's cells: (Android column, row) -> i-mode x, y, w, h"""
    inc = open(os.path.join(ROOT, "src/game/imode_battle_table.inc")).read()
    out = {}
    for m in re.findall(r"\{(\d+), (\d+), (\d+), (\d+), (\d+), (\d+), (\d+)\},", inc[inc.index("kBodies"):inc.index("};", inc.index("kBodies"))]):
        v = list(map(int, m))
        if v[0] == kind: out[v[1] // 50, v[2] // 50] = tuple(v[3:])
    return out


BODY, JOB = bodies(0), bodies(1)


def markdown():
    print("| Sheet | Android block -> i-mode block | Animes whose number differs (why) | Moved (i-mode pixels) |\n|---|---|---|---|")
    rows = build()
    for image, (pals, _, _, blocks) in SHEETS.items():
        o = "; ".join(f"{k[2]} -> {v[0]}: {v[1]}" for k, v in OTHER.items() if k[0] == image)
        mv = "; ".join(f"{r[2]}: {r[7][0]}, {r[7][1]}" for r in rows if r[0] == image and r[7] != (0, 0))
        print(f"| {image}{'_' + '/'.join(map(str, pals)) if pals else ''} | {', '.join(f'{a} -> {b}' for a, b in blocks.items())} | {o} | {mv} |")


if __name__ == "__main__":
    if "--write" in sys.argv: open(OUT, "w").write(text())
    elif "--check" in sys.argv:
        if open(OUT).read() != text(): sys.exit("field_table: imode_field_table.inc is not what both games' files give (run --write)")
        print("field table ok")
    else: markdown()
