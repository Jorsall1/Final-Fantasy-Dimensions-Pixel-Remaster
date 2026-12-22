#!/usr/bin/env python3
"""Checks what the battle draws for its i-mode pictures (game/imode_battle.cpp) against the original data itself, not against the game's
table (battle_table.py only made that table; nothing of it is used here):
  check_battle_art.py --requests <file>   every body cell x every sheet, every weapon sheet x cell x turn, every tick of every weapon
                                          effect, every small effect, every monster: the calls for `ffd --art-probe <file> <out>`
  check_battle_art.py <out or log>...     judges a probe's answers or the live game's FFD_ART_LOG; --live: a log (no complete set asked)
Rules: one i-mode pixel = 2 x 2 Android pixels times the zoom of the verified draw; a body shows exactly one cell, the one i-mode's
anime of the same number shows; a weapon in the hand stands to the body as in a frame of i-mode's own effect; a monster stands on
Android's lowest row, middle on middle; a weapon's picture is the one with its own palette."""
import collections, io, math, os, re, struct, sys

import numpy as np
from PIL import Image

import imode_anime as A

ROOT = A.ROOT
EX = os.path.join(ROOT, "assets/imode_extract/sprites/battle_effects")
# i-mode's anime 5 (the other hand raised) shows the raised arm of column 4, Android's the one of column 3; i-mode's sheet has both
# drawings at Android's places: the one that is Android's pose is right.
OTHER_POSE = {(0, 0, 5): (48, 96, 16, 24), (0, 2, 5): (48, 96, 16, 24), (1, 0, 5): (48, 96, 16, 24)}
BODY_ENTRIES = [(0, 0), (0, 1), (0, 2), (1, 0)]  # the party's and the human enemies' entries: complete in both games


def bodies():
    """{(job sheet?, Android region): i-mode cell} from the animes of the same number"""
    out = {}
    for kind, i in BODY_ENTRIES:
        (_, ac, an), (ic, im) = A.android_anime(kind, i), A.imode_anime(kind, i)
        for k, (fa, fm) in enumerate(zip(an, im)):
            if k in (13, 17) and (kind, i) != (0, 1): continue  # (the walk cycles start on another step; the jobs' only with its first frame)
            for (_, pa), pm in list(zip(fa, fm))[k == 13:]:
                if len(pa) != 1 or len(pm) != 1: continue
                r, c = ac[pa[0][0]][1:], OTHER_POSE.get((kind, i, k), ic[pm[0][0]])
                key = ((kind, i) == (0, 1), r)
                assert out.setdefault(key, c) == c, (kind, i, k, r, c, out[key])
    return out


def walk_rest():
    """The regions left (walk cycles, half bodies, the other entries): the cell at the same place of the sheet."""
    out = {}
    for kind, i in [(0, n) for n in range(6)] + [(1, 0)]:
        a = A.android_anime(kind, i)
        for fr in a[2]:
            for _, ps in fr:
                for p in ps: out[((kind, i) == (0, 1), a[1][p[0]][1:])] = None
    return out


BODY = bodies()


def weapon_kind():
    b = A.android_obb().read("boot_data.dat")
    off = struct.unpack_from("<16i", b)
    t = b[off[12]:off[13]]
    return {s - 1: r for r in range(t[0] << 8 | t[1]) for s in t[2 + 16 * r:18 + 16 * r] if s}


KIND = weapon_kind()
obb_read = A.functools.lru_cache(None)(lambda n: A.android_obb().read(n))
names = lambda pat: sorted(e for e in A.android_obb().files if re.fullmatch(pat, e))


def decode(b):
    if b[:3] != b"ICP": return Image.open(io.BytesIO(b[4:])).convert("RGBA")
    w, h, tw, th = struct.unpack("<4h", b[4:12])
    a = np.array(Image.open(io.BytesIO(b[12:])).convert("RGB")).reshape(-1, 3)
    s = np.empty_like(a)
    for c in range(3): s[:, a[0][c]] = a[:, c]
    s = s.reshape(-1)[4:]
    return Image.fromarray(s[:1024].reshape(256, 4)[s[1024:1024 + tw * th]].reshape(th, tw, 4), "RGBA").crop((0, 0, w, h))


def box(im):
    return im.getchannel("A").point(lambda v: 255 if v > 127 else 0).getbbox()


def requests(path):
    out = []
    add = lambda n, r, flip=0, m=(1, 0, 0, 1), hold=(-1, -1, 0), at=(0, 0): out.append(
        "%s %g %g %g %g %g %g %g %g %d %g %g %g %g %d %d %d" % ((n,) + at + r[2:] + r + (flip,) + m + hold))
    regions = {**walk_rest(), **BODY}
    for n in names(r"fldchr\d+_\d+\.dat"):
        w, h = decode_size(obb_read(n))
        k, p = n[6:-4].split("_")
        files = [f for pat in ("assets/imode/*/sp/field_sprites/z11_%03d%s.png" % (int(k), "" if p == "0" else "_pal" + p), "assets/imode_extract/sprites/characters/*/%03d_%02d.png" % (int(k), int(p)))
                 for f in A.glob.glob(os.path.join(ROOT, pat))]
        if any(Image.open(f).size == ((80, 144) if w == 250 else (112, 48)) for f in files) and (w, h) in ((250, 300), (500, 350)):
            for (job, r) in regions:
                if job == (w == 500) and r[0] + r[2] <= w:
                    add(n, r)
                    if n in ("fldchr13_0.dat", "fldchr30_0.dat"): add(n, r, m=(-1, 0, 0, 1)), add(n, r, 1)
    turns = [(math.cos(t), -math.sin(t), math.sin(t), math.cos(t)) for t in map(math.radians, (0, 30, 45, 90, 100, 120, 135, 180, 225, 270, 315))]
    for n in names(r"efcimg0_\d+_\d+\.dat"):
        s = int(n[7:].split("_")[1])
        if s not in KIND or s == 0: continue
        for c in A.android_anime(2, KIND[s])[1]:
            for t in turns if n.endswith("_0.dat") else turns[:1]:
                add(n, c[1:], m=t), add(n, c[1:], m=(-t[0], t[1], -t[2], t[3]))
    for e in range(2, 24):
        an = A.AndroidEffect(2, e)
        for L, l in enumerate(an.layers):
            if l[0] or l[1] != 3 or l[2] != 2: continue
            for s in (x for x in KIND if KIND[x] == l[3] and x):
                for t in range(an.ticks):
                    v = an.at(L, t)
                    if v is None: continue
                    _, cells, ans = A.android_anime(2, l[3])
                    c = cells[ans[v[0]][0][1][0][0]]
                    add("efcimg0_%d_0.dat" % s, c[1:], hold=(e, L, t)), add("efcimg0_%d_0.dat" % s, c[1:], m=(-1, 0, 0, 1), hold=(e, L, t))
    for n in names(r"efcimg1_\d+_\d+\.dat"):
        for c in A.android_anime(3, int(n.split("_")[1]))[1]:
            for t in range(8): add(n, c[1:], hold=(-1, -1, t)), add(n, c[1:], m=(0.5, 0, 0, 0.5), hold=(-1, -1, t)), add(n, c[1:], m=(4, 0, 0, 4), hold=(-1, -1, t))
            for m in turns: add(n, c[1:], m=m)
    for n in names(r"mon\d+_\d+\.dat"):
        w, h = decode_size(obb_read(n))
        if n.startswith("mon129_"): continue  # (Android's picture is empty)
        add(n, (0, 0, w, h)), add(n, (0, 0, w, h), m=(-1, 0, 0, 1)), add(n, (0, h // 3, w, h // 4)), add(n, (w // 4, 0, w // 2, h))
    open(path, "w").write("\n".join(out) + "\n")
    print("check_battle_art: %d requests" % len(out))


def decode_size(b):
    if b[:3] == b"ICP": return struct.unpack("<2h", b[4:8])
    return struct.unpack(">2I", b[20:28])


class Bad(Exception):
    pass


def need(ok, why):
    if not ok: raise Bad(why)


def rect(q):
    """source (x, y, w, h) and the drawn corners of a quad"""
    u, v = [p[0] for p in q], [p[1] for p in q]
    return (min(u), min(v), max(u) - min(u), max(v) - min(v)), [(p[2], p[3]) for p in q]


def sides(c):
    return math.dist(c[0], c[1]), math.dist(c[0], c[2])


near = lambda a, b, e=0.06: abs(a - b) <= e
same = lambda a, b: all(near(x, y) for x, y in zip(a, b))


def scaled(q, zx, zy, why="size"):
    """The quad's sides are twice its source's, whichever way it is turned."""
    s, c = rect(q)
    w, h = sides(c)
    turned = not near(q[0][1], q[1][1], 0.01)  # (v changes along the top side)
    sw, sh = (s[3], s[2]) if turned else (s[2], s[3])
    need(near(w, 2 * sw * zx) and near(h, 2 * sh * zy), "%s: %.1f x %.1f for %g x %g i-mode pixels, zoom %.2f" % (why, w, h, sw, sh, zx))
    return s, c


def orient(q):
    """How the source lies in the drawn quad: the drawn directions of the source's x and y (unit steps)."""
    (u0, v0, x0, y0), (u1, v1, x1, y1), (u2, v2, x2, y2) = q[:3]
    sgn = lambda v: (v > 0.01) - (v < -0.01)
    ex, ey = (sgn(x1 - x0), sgn(y1 - y0)), (sgn(x2 - x0), sgn(y2 - y0))
    du, dv = (sgn(u1 - u0), sgn(u2 - u0)), (sgn(v1 - v0), sgn(v2 - v0))
    return tuple(tuple(ex[k] * d[0] + ey[k] * d[1] for k in (0, 1)) for d in (du, dv))


FLIPS = {}  # i-mode flip code -> orientation: mirror left-right, top-bottom, then a quarter turn to the left (x, y) -> (y, -x)
for f in range(8):
    sx, sy = (-1 if f & 1 else 1, 0), (0, -1 if f & 2 else 1)
    FLIPS[f] = tuple((p[1], -p[0]) if f & 4 else p for p in (sx, sy))


def in_hand(e, L, t):
    """Is this layer the weapon in the hand? Not the notes (the weapon layers after the harp's), not a thrown one once the arm went down."""
    an = A.AndroidEffect(2, e)
    weapons = [i for i, l in enumerate(an.layers) if not l[0] and l[1] == 3 and l[2] == 2]
    if KIND_5(an, L): return L == weapons[0]
    body = next(i for i, l in enumerate(an.layers) if not l[0] and l[1] == 3 and l[2] == 0)
    thrown = an.layers[L][6] != 0  # (it hangs on a moving spot of its own)
    return not thrown or an.at(body, t)[0] == an.at(body, 0)[0]


KIND_5 = lambda an, L: an.layers[L][3] == 5  # the harp's anime entry


def hand(e, L, t, kind, quads, mirror):
    """An i-mode frame of effect 2:e whose weapon shows this piece, as far from the body as drawn here from Android's body."""
    need(len(quads) == 1, "%d weapons in the hand" % len(quads))
    s, c = scaled(quads[0], 1, 1)
    an, (n, layers) = A.AndroidEffect(2, e), A.imode_effect(2, e)
    ab = next(i for i, l in enumerate(an.layers) if not l[0] and l[1] == 3 and l[2] == 0)
    ib = next(l for l in layers if l["pack"] == 0)
    x0, y0 = min(p[0] for p in c), min(p[1] for p in c)
    if mirror: x0 = -max(p[0] for p in c)
    way = orient(quads[0])
    if mirror: way = tuple((-p[0], p[1]) for p in way)
    phase = len({an.at(ab, k)[0] for k in range(t + 1)}) - 1
    body = an.at(ab, t)
    half = lambda a, sh, size: (0, -size, size)[a >> sh & 3]
    arrow = e in (10, 11) and next(i for i, l in enumerate(an.layers) if l[2] == 2 and not l[0]) == L
    for w in (l for l in layers if l["pack"] == 1):
        cells, anims = A.imode_anime(2, w["entry"])
        seen = []
        for k in range(n):
            b = A.at_time(ib["views"], k)[1]
            if not seen or seen[-1] != b: seen.append(b)
            v = A.at_time(w["views"], k)
            if v is None or v[1] is None or (len(seen) - 1 != min(phase, len({q[1] for q in ib["views"]}) - 1) and not arrow): continue
            _, a, wx, wy = A.at_time(w["places"], k)
            _, a2, bx, by = A.at_time(ib["places"], k)
            cell, px, py, fl, _ = anims[v[1]][0][0]
            if not same(s, cells[cell]) or way != FLIPS[fl]: continue
            x = 2 * (wx + half(a, 4, 8) - bx - half(a2, 4, 8) + px) + body[1]
            y = 2 * (wy + half(a, 6, 12) - by - half(a2, 6, 12) + py) + body[2]
            if arrow and near(y0, y, 0.6): return  # (the arrow flies Android's way)
            if near(x0, x, 0.6) and near(y0, y, 0.6): return
    raise Bad("no i-mode frame holds it so (from the body's middle %.0f, %.0f, source %s)" % (x0, y0, s))


MON = {}


def monster(name, src, r, m, quads, at):
    if name not in MON:
        MON[name] = (box(decode(obb_read(name + ".dat"))), box(Image.open(os.path.join(ROOT, "assets/imode_battle", src)).convert("RGBA")),
                     decode_size(obb_read(name + ".dat")))
    ab, ib, (w, h) = MON[name]
    iw, ih = ib[2] - ib[0], ib[3] - ib[1]
    need(abs((at[0] + iw / 2) * 2 - (ab[0] + ab[2]) / 2) <= 1.5, "middle at %g, Android's at %g" % (2 * at[0] + iw, (ab[0] + ab[2]) / 2))
    need(abs((at[1] + ih) * 2 - ab[3]) <= 1 or 2 * ih > ab[3], "lowest row at %d, Android's at %d" % (2 * (at[1] + ih), ab[3]))
    need(len(quads) == 1, "%d pictures" % len(quads))
    s, c = scaled(quads[0], math.hypot(m[0], m[2]), math.hypot(m[1], m[3]))
    need(near(s[0] * 2, r[0]) and near(s[1] * 2, r[1]), "region from %s for %s" % (s, r))
    for k, full in ((2, w), (3, h)):
        end = r[k - 2] + r[k] >= full
        left = min(r[k], full - r[k - 2])  # (a summon's anime asks for more than the picture has)
        need(near(s[k] * 2, left) or (end and -0.01 <= s[k] * 2 - left <= 2.01), "region %s for %s" % (s, r))


def judge(line):
    head, tail = line.split(" :", 1)
    f = head.split()
    name, src = f[0], f[1]
    x, y, w, h, u, v, uw, vh = map(float, f[2:10])
    flip, (a, b, d, e), (effect, layer, tick, known, bx, by, held) = int(f[10]), map(float, f[11:15]), map(int, f[15:22])
    quads = [[tuple(map(float, p.split(","))) for p in q.split()] for q in tail.split(" @")[0].split(";") if q.strip()]
    need(known, "no cell for region %g %g %g %g" % (u, v, uw, vh))
    r, zoom, mirror = (u, v, uw, vh), (math.hypot(a, d) * w / uw, math.hypot(b, e) * h / vh), a * e - b * d < 0
    if name.startswith(("fldchr", "ffdalljobs")):  # (M212, T150: "ffdalljobs<job>_<set>" = an all-jobs recolour, a job's battle sheet)
        need(len(quads) == 1, "%d bodies" % len(quads))
        s, c = scaled(quads[0], *zoom)
        job = JOB.setdefault(name, name.startswith("ffdalljobs") or decode_size(obb_read(name + ".dat"))[0] == 500)
        want = BODY.get((job, tuple(map(int, r))))
        if want is None:
            col, row = int(u + uw / 2) // 50, int(v + vh / 2) // 50
            whole = next((c for (j, q), c in BODY.items() if j == job and (q[0] // 50, q[1] // 50) == (col, row)), (16 * col, 24 * row, 16, 24))
            need(whole[0] <= s[0] + 0.01 and s[0] + s[2] <= whole[0] + whole[2] + 0.01 and whole[1] <= s[1] + 0.01 and s[1] + s[3] <= whole[1] + whole[3] + 0.01,
                 "shows %s, the cell is %s" % (s, whole))
        else:
            need(same(s, want) or (vh < 48 and s[0] == want[0]), "shows %s, i-mode's anime shows %s" % (s, want))
            mid = sum(p[0] for p in c) / 4
            need(near(mid, (a * w + b * h) / 2 + 0.0, 0.3), "middle %.1f off" % mid)
            # T30 (c), Milestone 173: i-mode composes no pose at draw time -- its anime draws every body pose as ONE cell at one anchor
            # (-8, -12: the feet on the same row; t30_poses.py proves it from the data); so the cell's lowest row stands on the box's.
            if b == 0 and d == 0 and e > 0 and orient(quads[0])[1][1] > 0:
                need(near(max(p[1] for p in c), e * h, 0.3), "feet at %.1f, the box's bottom %.1f" % (max(p[1] for p in c), e * h))
        return "body"
    if name.startswith("efcimg2"): return "effect"  # (check_effect_art.py)
    if name.startswith("mon"):
        monster(name, src, r, (a * w / uw, b, d, e * h / vh), quads, (bx, by))
        return "monster"
    _, sheet, pal = name.split("_")
    group, sheet, pal = name[6], int(sheet), int(pal)
    own = "g%s_%03d_%02d.png" % (group, sheet, pal)
    have = any(os.path.exists(os.path.join(EX, c, own)) for c in os.listdir(EX))
    need(src == (own if have else "g%s_%03d_00.png" % (group, sheet)), "colours of %s" % src)
    if not have: NO_PALETTE.add(name)
    if group == "0" and sheet not in KIND or (group, sheet) == ("0", 0):
        return "blank"
    if effect >= 0: need(held == in_hand(effect, layer, tick), "in the hand: %d, by the data %d" % (held, in_hand(effect, layer, tick)))
    if held:
        hand(effect, layer, tick, KIND[sheet], quads, mirror)
        return "hand"
    cells = A.imode_anime(2, KIND[sheet])[0] if group == "0" else A.imode_anime(3, sheet)[0]
    need(quads and (group == "1" or len(quads) == 1), "%d pieces" % len(quads))
    ring = 1.0  # the rings: i-mode's own sizes; only past the largest drawing they grow with the draw
    if (group, sheet) == ("1", 4) and uw == 144:
        cs, an = A.imode_anime(3, 4)
        most = max(2 * max(-2 * p[1] for p in fr) for fr in an[0] if fr)
        if 144 * zoom[0] > 1.2 * most: ring = 144 * zoom[0] / most
    flat = group == "0" and KIND[sheet] in (7, 8) or (group, sheet) == ("1", 4) and uw == 144
    for q in quads:
        s, _ = scaled(q, *((ring, ring) if flat else zoom))
        need(any(same(s, c) for c in cells), "source %s is no cell of i-mode's" % (s,))
        need(any(0 in o for o in orient(q)), "turned off the grid")
    return "weapon" if group == "0" else "small"


JOB, NO_PALETTE = {}, set()


def main(files, live):
    count, bad = collections.Counter(), []
    for path in files:
        for line in open(path):
            if " :" not in line: continue
            try: count[judge(line)] += 1
            except Bad as x: bad.append("%s: %s" % (line.split(" :")[0], x))
    for b in bad[:12]: print("  " + b)
    print("check_battle_art: %s; %d wrong" % (", ".join("%d %s" % (v, k) for k, v in sorted(count.items())), len(bad)))
    if not live:
        print("check_battle_art: weapon colours in no i-mode dump:", ", ".join(sorted(NO_PALETTE)))
        for k in ("body", "hand", "weapon", "small", "monster"): bad += [k] * (not count[k])
        bad += ["palettes"] * (len(NO_PALETTE) != 11)
    return bool(bad) or not count


if __name__ == "__main__":
    if sys.argv[1:2] == ["--requests"]: requests(sys.argv[2])
    else: sys.exit(main([a for a in sys.argv[1:] if a != "--live"], "--live" in sys.argv))
