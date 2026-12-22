#!/usr/bin/env python3
"""Which i-mode drawing the game shows for each piece of Android's spell / hit effect pictures (efcimg2_<n>_0; PHASE2.md STEP 2):
  effect_table.py --write    writes src/game/imode_effect_table.inc
  effect_table.py --check    the file is what the rules and the original data give; every picture an effect can show has a rule
  effect_table.py --stays    the pieces without an i-mode drawing of the same thing (Android's stays), with the reason
By eye are only the RULES (which frame is the same drawing; contact sheets: summary/m122-effects). Both games number these animes alike
(btlanm_sp.dat 4:<n> = z07 4:<n>); cells, parts, places and sizes come from the two games' data."""
import functools, glob, math, os, sys

import numpy as np
from PIL import Image

import check_battle_art as C
import imode_anime as A

ROOT = A.ROOT
OUT = os.path.join(ROOT, "src/game/imode_effect_table.inc")
EX = os.path.join(ROOT, "assets/imode_extract/sprites/battle_effects")
ART = os.path.join(ROOT, "assets/imode_effects")
CHAPTERS = ["Postgame", "Chapter_5", "Chapter_4", "Chapter_3", "Chapter_1"]  # the newest first, as the loader

# How a drawing follows the verified draw: FREE its turn, zoom and flip; TIME the same, a frame every second tick; SIZE the frame nearest
# to the size asked for, not zoomed; TILE side by side over the whole rectangle (a backdrop).
FREE, TIME, SIZE, TILE = range(4)

# RULES: Android anime entry 4:<n> -> {cell: drawing}. A drawing: "<i-mode entry>/<anime>.<frame>", "<entry>/k<cell>", "<entry>/<anime>.<frame>:<length of its bars>", "<entry>/r<x>,<y>,<w>,<h>"
# (one object of a cell that holds several); then "@foot" / "@head": lowest / highest rows on one line (else middle on middle), "~<degrees>": turned first
# (clockwise: the two drawings point different ways), "*time" / "*size" / "*tile", "%": as see-through
# as Android's picture (its densest tenth; i-mode's mist and beams are solid). "-": another piece's drawing holds it. A text in
# brackets: no i-mode drawing of the same thing, the reason.
seq = lambda e, a, frames, first=0, tail="": {first + i: "%d/%s.%s%s" % (e, a, f, tail) for i, f in enumerate(frames)}
GLOW = "(a soft round glow: i-mode draws none)"


def explosion():
    return {**seq(25, 0, "012345"), 6: "25/1.2"}


def streak():  # i-mode has it lying, Android standing: the bright end goes down
    return seq(0, 1, "01234", tail="~-90")


def drop():
    return {0: "1/0.1", 1: "-", 2: "-", 3: "-", 4: "1/0.2", 5: "1/0.2", 6: "1/0.3", 7: "1/0.4"}


def bolt():
    return {0: "43/7.0", 1: "43/0.0", 2: "43/6.0", 3: "43/10.3", 4: "43/10.8", 5: "43/10.8", 6: "(a ring lying flat: i-mode draws it standing only)"}


def comet():
    return seq(2, 0, "123444")


def claws():
    return seq(7, 0, "011223344")


def burst():  # i-mode draws the streak and the star it ends in together
    return {0: "6/0.0", 1: "6/0.0~-25", 2: "6/0.0~-30", 3: "6/0.0~-35", 4: "6/k4", 5: "6/k4", 6: "6/k4", 7: "6/k6", 8: "6/k6", 9: "6/k1", 10: "6/k2", 11: "6/k3", 12: "6/k3", 13: "6/k5"}


def star():
    return seq(61, 0, "012234")


def splash():
    return {0: "48/k0", 1: "48/k1", 2: "48/k2", 3: "48/k3", 4: "48/k4", 5: "48/k5", 6: "48/k6", 7: "48/k7", 8: "(wide ripples on water: i-mode draws none)"}


RULES = {
    0: streak(), 1: drop(), 2: comet(), 3: seq(3, 0, "011222344"), 4: {k: "4/k%d" % v for k, v in enumerate((0, 0, 1, 1, 2, 2))},
    5: seq(5, 0, "01122334"), 6: burst(), 7: claws(), 8: seq(8, 0, "122334"), 13: {0: "13/0.0,0.1,0.2,0.3*time"},
    14: {k: "14/k0" for k in range(4)},
    15: {0: "16/16.0~158@foot", 1: "16/15.0~158@foot", 2: "16/15.0~158@foot", 3: "16/15.1~158@foot", 4: "16/15.1~158@foot", 5: "16/15.2~158@foot", 6: "16/15.3~158@foot", 7: "16/15.4~158@foot",
         8: "15/0.0%", 9: "(frost spraying from the ground: i-mode draws none)", **seq(16, 0, "554322100", 10)},
    17: {0: "17/k0", 1: "17/k2", 2: "17/k1"}, 19: {0: "19/0.0", 1: "19/0.4", 2: "19/0.7"}, 24: {0: "24/0.4"}, 25: explosion(),
    26: {0: "69/k0,k1,k2,k3*time", 1: "(single faint sparks)"}, 27: {**seq(27, 0, "0123456"), 7: "(a faint haze)"}, 28: seq(28, 0, "3345566777"),
    29: {0: "(a star of soft light rays: i-mode draws none)", 1: "29/2.11@foot%", 2: "29/2.11@head%"},
    31: {0: "31/k9~-35", 1: "31/k10~-60", 2: "31/0.4", 3: "31/0.2"}, 33: {k: "33/0.0,0.1,0.2,0.3*time%" for k in range(6)},
    35: {0: "35/0.0", 1: "35/0.1", 2: "35/2.2", 3: "(a ring of fine rays: i-mode draws none)"}, 40: seq(40, 3, "44567", tail="%"), 43: bolt(),
    44: {0: "44/k0", 1: "44/1.0", 2: "44/1.1", 5: "44/1.1", 6: "44/1.2", 7: "44/1.2", 8: "44/1.3", 9: "44/1.4"}, 45: {0: "45/" + ",".join("0.%d" % f for f in range(10)) + "*size%"},
    46: {0: "46/0.4", 1: "46/0.3", 2: "46/0.4", 3: "46/0.5", 4: "46/0.6", 5: "46/0.9", 6: "46/0.7", 7: "46/0.8"},
    50: {0: "50/0.0", 4: "50/1.0", 1: "50/1.2", 2: "50/1.3", 3: "50/1.5"}, 52: {0: "52/k1", 1: "52/k0~45"}, 54: {0: "54/k2~-90%", 1: "54/k0~-90%"},
    58: {0: "58/1.0", 1: "58/1.0", 2: "58/2.0", 3: "58/2.0", 4: "58/2.1", 5: "58/2.1", 6: "58/2.2", 7: "58/2.3"}, 59: {0: "59/1.1", 1: "59/1.2"},
    61: star(), 63: {**seq(63, 0, "23456"), 5: "63/3.0", 6: "63/3.1", 7: "63/3.1", 8: "63/3.2", 9: "63/3.3", 10: "63/2.1"}, 65: {0: "65/0.1"},
    78: seq(78, 0, "012345678"), 80: {0: "80/0.0"}, 81: {0: "81/r15,25,5,23", 1: "81/r15,50,5,23"},
    84: {0: GLOW, 1: GLOW, 2: "(soft rays in a ring: i-mode draws none)", 3: "(a clock face of bars: i-mode draws none)", 4: "(a plain disc of light: i-mode draws none)", 5: GLOW},
    87: {k: "87/r3,0,7,1" for k in range(3)}, 89: {0: "89/0.0", 1: "89/1.0", 2: "89/2.0", 3: "(the full moon: i-mode draws a crescent only)"},
    91: {k: "91/%d.0" % k for k in range(6)}, 93: {0: "93/0.0"}, 95: {0: "95/0.0"},
    97: {0: "97/0.0", 1: "97/1.0", 4: "97/2.0", 2: "97/3.0", 3: "97/4.0", 5: "(seen from behind: i-mode's sheet has no such pose)"},
    104: {0: "38/k0,k1,k2,k3,k4*size"}, 105: explosion(), 106: {0: "83/0.0"},
    107: {**seq(26, 0, "01234", tail="@foot"), 5: "-", 6: "-", 7: "26/0.5", 8: "26/0.6", 12: "26/1.0", 9: "26/1.1", 10: "26/1.2", 11: "26/1.3", 13: "26/1.4"},
    108: {**seq(27, 0, "0123456"), 7: "(a faint haze)"}, 109: None, 111: {0: "9/0.3~-135", 1: "(a thin flare: i-mode's flame has none)"},
    112: {0: "76/0.0*tile", 1: "76/1.0@foot%"}, 113: {0: "68/k0", 1: "66/k0", 2: "67/k1", 3: "67/k0", 4: "88/k6"}, 114: {0: "75/1.1@foot"}, 115: splash(), 116: splash(),
    118: {0: "70/k0~-45", 1: "70/k1", 2: "71/k1"},
    119: {**{k: "72/0.%d@foot" % min(11, k * 12 // 19) for k in range(20)}, 20: "72/1.2", 21: "72/r39,17,7,6", 22: "72/r20,17,7,6"},
    120: explosion(), 121: star(), 122: bolt(), 125: {0: "90/k0", 1: "90/k1", 2: "90/k2"},
    129: {k: "21/k%d" % v for k, v in enumerate((5, 0, 1, 2, 3, 4, 0, 1, 2, 3))}, 130: {0: "29/k6", 1: "29/2.11:136@foot"}, 131: {0: "29/k6", 1: "29/2.11:136@foot"},
    132: seq(25, 0, "012345"), 133: drop(), 134: claws(), 135: {0: "1/0.0", 1: "1/0.0", 2: "1/0.1", 3: "1/0.1", 4: "1/0.4"}, 136: burst(), 137: comet(),
    138: {0: "22/k1"}, 139: {k: "57/k%d" % v for k, v in enumerate((4, 3, 3, 3, 5, 5, 5, 5))}, 140: {0: "41/0.0", 1: "41/0.0", 2: "17/k2", 3: "17/k0"},
    141: {0: "57/k5", 1: "(thin lines of light: i-mode draws none)"}, 142: {0: "ship/0", 1: "ship/1"},
}
RULES[109] = RULES[46]
SHIP = "assets/imode/chapter1_v1.0.0/sp/field_sprites/z11_077.png"  # the airship of the field: its side views, the golden one in grey * gold


@functools.lru_cache(None)
def android_rgba(n):
    b = C.obb_read("efcimg2_%d_0.dat" % n)
    if b[:4] == b"\x89PNG": return np.array(Image.open(C.io.BytesIO(b)).convert("RGBA"))
    return np.array(C.decode(b))


def native(g):
    """The genuine sheet's colours {palette: file}, from the newest build that has each."""
    out = {}
    for c in reversed(CHAPTERS):
        for f in sorted(glob.glob(os.path.join(EX, c, "g2_%03d_*.png" % g))): out[int(f[-6:-4])] = os.path.relpath(f, ROOT)
    return out


@functools.lru_cache(None)
def half():
    """The pictures whose installed sheet has Android's layout at half size."""
    out = {}
    for f in glob.glob(os.path.join(ART, "efcimg2_*_0.png")):
        n = int(os.path.basename(f).split("_")[1])
        w, h = Image.open(f).size
        assert (2 * w, 2 * h) == android_rgba(n).shape[1::-1], f
        out[n] = os.path.relpath(f, ROOT)
    return out


@functools.lru_cache(None)
def used():
    """{Android picture: [anime entries]} of the layers btlefc_sp.dat's effects can show (nothing else names an efcimg2 picture; EffectPlay
    and the object animes always load palette 0: mtx_efc.cpp, ReadPackBufferImage's callers)."""
    entries = set()
    for pack in A.android_pack("btlefc_sp.dat"):
        for b in pack:
            if not b: continue
            o = A.struct.unpack_from("<24i", b)
            for i in range(A.struct.unpack_from("<i", b, o[0] + 4)[0]):
                l = A.struct.unpack_from("<8h", b, o[1] + 16 * i)
                if not l[0] and l[1] == 3 and l[2] >= 2: entries.add((l[2], l[3]))
    out = {}
    for e in sorted(entries):
        a = A.android_anime(*e) if e[1] < len(A.android_pack("btlanm_sp.dat")[e[0]]) else None
        for t, n in (a[0] if a else []):
            if t == 2 and e not in out.setdefault(n, []): out[n].append(e)
    return out


def source(n, e):
    """The sheet for Android picture n drawn from i-mode entry 4:e: (key, recoloured file or None, g2 number)"""
    g = A.imode_anime_images(4, e)[0]
    g = 12 if g is None else g[1]
    f = os.path.join(ART, "efcimg2_%d_0__g2_%03d.png" % (n, g))
    return ("r%d_%d" % (n, g), os.path.relpath(f, ROOT), g) if os.path.exists(f) else ("g%d" % g, None, g)


def parts_of(e, what):
    cells, anims = A.imode_anime(4, e)
    if what[0] == "k": return [cells[int(what[1:])] + (0.0, 0.0, 0, 255, None)]
    if what[0] == "r": return [tuple(map(int, what[1:].split(","))) + (0.0, 0.0, 0, 255, None)]
    what, _, long = what.partition(":")  # (a beam i-mode draws as plain bars of any length, by code: at most so long)
    a, f = map(int, what.split("."))
    out = []
    for c, x, y, flip, alpha in anims[a][f]:
        if isinstance(c, tuple) and long and c[1] > int(long): c, y = (c[0], int(long)) + c[2:], y + c[1] - int(long)
        if isinstance(c, tuple): out.append((0, 0, c[0], c[1], float(x), float(y), 0, alpha, c[2:]))
        else: out.append(cells[c] + (float(x), float(y), flip, alpha, None))
    return out


@functools.lru_cache(None)
def sheet_alpha(path):
    return np.array(Image.open(os.path.join(ROOT, path)).convert("RGBA").getchannel("A")) > 127


def opaque(alpha):
    ys, xs = np.nonzero(alpha)
    return None if len(xs) == 0 else (int(xs.min()), int(ys.min()), int(xs.max()) + 1, int(ys.max()) + 1)


def extent(parts, path, turn=0):
    """The box of a frame's opaque pixels after its turn, and the way back: (x0, y0, x1, y1)."""
    cs, sn = math.cos(math.radians(turn)), math.sin(math.radians(turn))
    xs, ys = [], []
    for sx, sy, sw, sh, x, y, flip, _, rgb in parts:
        on = np.ones((sh, sw), bool) if rgb else sheet_alpha(path)[sy:sy + sh, sx:sx + sw]
        v, u = np.nonzero(on)
        if not len(u): continue
        for du in (0, 1):
            for dv in (0, 1):
                a, b = u + du, v + dv
                if flip & 1: a = sw - a
                if flip & 2: b = sh - b
                if flip & 4: a, b = b, sw - a
                a, b = a + x, b + y
                xs.append(a * cs - b * sn), ys.append(a * sn + b * cs)
    if not xs: return (0.0, 0.0, 0.0, 0.0)
    xs, ys = np.concatenate(xs), np.concatenate(ys)
    return (float(xs.min()), float(ys.min()), float(xs.max()), float(ys.max()))


def spot_of(n, r):
    """The box of what Android's region shows (its faint rim left out)."""
    a = android_rgba(n)[r[1]:r[1] + r[3], r[0]:r[0] + r[2], 3]
    for limit in (64, 16, 0):
        b = opaque(a > limit)
        if b: return b
    return (0, 0, r[2], r[3])


def table():
    """-> sheets {key: (recoloured file or "", g2 number)}, rows [(n, region, key or None, spot, mode, turn, [frames], reason)]"""
    sheets, rows, seen = {}, [], {}
    for n, entries in sorted(used().items()):
        if n in half(): continue
        for t, e in entries:
            if t != 4 or e not in RULES and e != 16 and e != 69: raise SystemExit("effect_table: no rule for anime %d:%d (efcimg2_%d)" % (t, e, n))
            rule = RULES[{16: 15, 69: 26}.get(e, e)]
            _, cells, animes = A.android_anime(4, e)
            shown = {p[0] for a in animes for _, ps in a for p in ps}
            for c, (im, *r) in enumerate(cells):
                r = tuple(r)
                if c not in shown: continue
                if c not in rule: raise SystemExit("effect_table: no rule for anime 4:%d cell %d" % (e, c))
                if seen.setdefault((n, r), rule[c]) != rule[c]: raise SystemExit("effect_table: two rules for efcimg2_%d %s" % (n, r))
                rows.append(row(sheets, n, r, rule[c]))
    out, have = [], set()
    for r in rows:
        if r[:2] not in have: out.append(r)
        have.add(r[:2])
    return sheets, out


def row(sheets, n, r, what):
    if what[0] == "(": return (n, r, None, (0, 0), FREE, 0, [], what[1:-1])
    if what == "-": return (n, r, "-", (0, 0), FREE, 0, [], "")
    box = spot_of(n, r)
    seen = android_rgba(n)[r[1]:r[1] + r[3], r[0]:r[0] + r[2], 3]
    dense = 1.0
    if "%" in what:
        what = what.replace("%", "")
        dense = round(float(np.percentile(seen[seen > 8], 90)) / 255, 2)
    if what.startswith("ship/"):
        sheets["ship"] = (SHIP, -1)
        key, path, mode, turn, foot, head = "ship", SHIP, FREE, 0, False, False
        frames = [[(32, int(what[5:]) * 40, 48, 40, 0.0, 0.0, 0, 255, None)]]
    else:
        e, rest = what.split("/")
        mode = FREE
        for k, m in (("*time", TIME), ("*size", SIZE), ("*tile", TILE)):
            if rest.endswith(k): rest, mode = rest[:-len(k)], m
        rest, _, turn = rest.partition("~")
        foot = "@foot" in rest + turn
        head = "@head" in rest + turn
        rest, turn = (v.replace("@foot", "").replace("@head", "") for v in (rest, turn))
        turn = int(turn or 0)
        key, path, g = source(n, int(e))
        sheets[key] = (path or "", g)
        path = path or native(g)[0]
        frames = [parts_of(int(e), f) for f in ([rest] if rest[0] == "r" else rest.split(","))]
    spot = ((box[0] + box[2]) / 2, box[3] if foot else box[1] if head else (box[1] + box[3]) / 2)
    placed = []
    for f in frames:
        b = extent(f, path, turn)
        tx, ty = (b[0] + b[2]) / 2, b[3] if foot else b[1] if head else (b[1] + b[3]) / 2
        cs, sn = math.cos(math.radians(turn)), math.sin(math.radians(turn))
        cx, cy = round((tx * cs + ty * sn) * 4) / 4, round((ty * cs - tx * sn) * 4) / 4  # (the same spot before the turn)
        placed.append([p[:4] + (p[4] - cx, p[5] - cy, p[6], round(p[7] * dense), p[8]) for p in f])
    return (n, r, key, spot, mode, turn, placed, "")


def text():
    sheets, rows = table()
    num = lambda v: "%g" % v
    keys = sorted(sheets)
    o = ["// Made by tools/imode_art/effect_table.py from the two games' own anime data and its rules: do not edit (--write / --check).",
         "constexpr ESheet kESheets[] = {  // a file under assets/ (\"\": the genuine sheet g2_<number> in all its colours), number"]
    o += ['    {"%s", %d},  // %d' % (sheets[k][0].replace("assets/", "", 1), sheets[k][1], i) for i, k in enumerate(keys)]
    ps, fs, cs = [], [], []
    for n, r, key, spot, mode, turn, frames, why in rows:
        s = -1 if key is None else -2 if key == "-" else keys.index(key)
        wide = spot_of(n, r)
        cs.append("    {%d, %d, %d, %d, %d, %d, %s, %s, %d, %d, %d, %d, %d},%s" % ((n,) + r + (s, num(spot[0]), num(spot[1]), wide[2] - wide[0], mode, turn, len(fs), len(frames), "  // " + why if why else "")))
        for f in frames:
            fs.append("{%d, %d}" % (len(ps), len(f)))
            ps += ["    {%d, %d, %d, %d, %s, %s, %d, %d, %s}," % (p[:4] + (num(p[4]), num(p[5])) + p[6:8] + ("-1" if p[8] is None else "0x%02x%02x%02x" % p[8],)) for p in f]
    o += ["};", "constexpr EPiece kEPieces[] = {  // i-mode x, y, w, h; place from the spot (i-mode pixels), flip, alpha, a plain colour"] + ps + ["};"]
    o += ["constexpr Frame kEFrames[] = {"] + ["    " + ", ".join(fs[i:i + 12]) + "," for i in range(0, len(fs), 12)] + ["};"]
    o += ["constexpr ECell kECells[] = {  // Android picture, x, y, w, h, sheet (-1 Android's stays, -2 nothing), spot in it, its width, mode, turn, first frame, frames"] + cs + ["};"]
    o += ["constexpr int16_t kEHalf[] = {" + ", ".join(map(str, sorted(set(half()) & set(used())))) + "};  // Android's layout at half size", ""]
    return "\n".join(o)


if __name__ == "__main__":
    if sys.argv[1:] == ["--write"]:
        t = text()
        open(OUT, "w").write(t)
        print("effect_table: written,", t.count("\n"), "lines")
    elif sys.argv[1:] == ["--check"]:
        ok = open(OUT).read() == text()
        print("effect_table:", "ok" if ok else "src/game/imode_effect_table.inc is not what the rules and the original data give")
        sys.exit(not ok)
    elif sys.argv[1:] == ["--stays"]:
        for n, r, key, *_, why in table()[1]:
            if key is None: print("efcimg2_%d_0 %d,%d %dx%d: %s" % ((n,) + r + (why,)))
    else:
        sys.exit(__doc__)
