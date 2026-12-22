#!/usr/bin/env python3
"""Judges what the game draws for the spell / hit effect pictures (game/imode_effects.cpp) by the pixels of both games' original files:
  check_effect_art.py --requests <file>   every piece of every efcimg2 picture an effect shows x matrices x colours, for `ffd --art-probe`
  check_effect_art.py <probe answers>     judges them: the rule's frame (effect_table.RULES names it, nothing else is taken from that table's
                                          places), one i-mode pixel = 2 x 2 under the verified matrix, the middle / foot / head of the drawn
                                          pixels where Android's are, mirrored and turned as the draw asks, the palette nearest to the asked hue
  check_effect_art.py --live <n> <log>    the same for an FFD_ART_LOG, every n-th draw
  check_effect_art.py --plan <file>       all effects of btlefc_sp.dat for `ffd --effect-play`; --played <log>: every picture was shown"""
import collections, math, os, sys

import numpy as np
from PIL import Image

import check_battle_art as C
import effect_table as T
import imode_anime as A

need, Bad = C.need, C.Bad
TURNS = [(1, 0, 0, 1), (-1, 0, 0, 1), (0.5, 0, 0, 0.5), (1.5, 0, 0, 0.75), (0, -1, 1, 0), (0.7071, -0.7071, 0.7071, 0.7071), (-0.6, 0.8, 0.8, 0.6)]
TINTS = [(1, 1, 1), (1, 0.25, 0.1), (0.2, 0.5, 1), (0.4, 1, 0.4), (0.7, 0.2, 1)]


def rules():
    """{(picture, region): (Android anime entry, rule)} without the generator's places"""
    out = {}
    for n, entries in T.used().items():
        if n in T.half(): continue
        for _, e in entries:
            _, cells, animes = A.android_anime(4, e)
            shown = {p[0] for a in animes for _, ps in a for p in ps}
            for c in shown: out[(n, cells[c][1:])] = T.RULES[{16: 15, 69: 26}.get(e, e)][c]
    return out


RULE = rules()
WHOLE = {n for n, _ in RULE} - {n for (n, _), v in RULE.items() if v[0] != "("}  # no piece of it has an i-mode drawing: loaded from Android


def requests(path):
    out = []
    for (n, r), _ in sorted(RULE.items()):
        for k, m in enumerate(TURNS):
            for c in TINTS if k == 0 else TINTS[:1]:
                out.append("efcimg2_%d_0.dat %g %g %g %g %g %g %g %g 0 %g %g %g %g -1 -1 %d %g %g %g" % ((n, -r[2] / 2, -r[3] / 2, r[2], r[3]) + r + m + (2 * k,) + c))
    open(path, "w").write("\n".join(out) + "\n")
    print("check_effect_art: %d requests, %d pieces of %d pictures" % (len(out), len(RULE), len({n for n, _ in RULE})))


def hue(px):
    """The hue of pixels (n x 4), the strongest part 1; greys: white"""
    px = px.reshape(-1, 4).astype(float)
    s = px[:, :3].max(1) - px[:, :3].min(1)
    w = px[:, 3] * s
    if px[:, 3].sum() <= 0 or w.sum() / 255 / px[:, 3].sum() < 0.06: return np.ones(3)
    v = (w[:, None] * px[:, :3]).sum(0)
    return v / v.max()


@A.functools.lru_cache(None)
def pixels(path): return np.array(Image.open(os.path.join(T.ROOT, path)).convert("RGBA"))


def expected(n, rule, tick):
    """(sheet file or None for the genuine ones, number, frames' parts, modes)"""
    for k in ("%", "@foot", "@head"): rule = rule.replace(k, "")
    mode = next((k for k in ("time", "size", "tile") if rule.endswith("*" + k)), "")
    rule = rule.split("*")[0]
    rule, _, turn = rule.partition("~")
    if rule.startswith("ship/"): return T.SHIP, -1, [[(32, 40 * int(rule[5:]), 48, 40, 0, 0, 0, 255, None)]], mode, 0
    e, what = rule.split("/")
    _, path, g = T.source(n, int(e))
    frames = [T.parts_of(int(e), f) for f in ([what] if what[0] == "r" else what.split(","))]
    return path, g, frames, mode, int(turn or 0)


def judge(line):
    head, tail = line.split(" :", 1)
    f = head.split()
    n, r = int(f[0].split("_")[1]), tuple(int(float(v)) for v in f[6:10])
    x, y, w, h = map(float, f[2:6])
    (a, b, d, e), tick, known = map(float, f[11:15]), int(f[17]), int(f[18])
    # The call's own flip and stretch go into the matrix: cell pixels from the region's corner -> place from the rectangle's.
    flip, kx, ky = int(f[10]), w / r[2], h / r[3]
    ox, oy = (a * w if flip & 1 else 0) + (b * h if flip & 2 else 0), (d * w if flip & 1 else 0) + (e * h if flip & 2 else 0)
    a, d, b, e = a * kx * (-1) ** (flip & 1), d * kx * (-1) ** (flip & 1), b * ky * (-1) ** (flip >> 1 & 1), e * ky * (-1) ** (flip >> 1 & 1)
    tail, *notes = tail.split(" @")
    quads = [[tuple(map(float, p.split(","))) for p in q.split()] for q in tail.split(";") if q.strip()]
    if n in T.half():  # Android's layout at half size: the same region of the sheet made for it
        need(known and f[1] == "efcimg2_%d_0.png" % n and len(quads) == 1, "not its half-size sheet")
        s, c = C.rect(quads[0])
        need(all(abs(2 * s[k] - r[k]) < 0.1 for k in (0, 1)) and all(-0.1 < 2 * s[k] - min(r[k], T.android_rgba(n).shape[3 - k] - r[k - 2]) < 1.2 for k in (2, 3)), "region %s for %s" % (s, r))
        return "half-size sheet"
    if n in WHOLE:
        need(not known and f[1] == f[0] + ".dat", "not Android's own picture")
        return "stays Android"
    need(known, "not in the table")
    rule, ask = RULE[(n, r)], [float(v) for v in notes[-1].split()[1:4]]
    if rule == "-":
        need(not quads, "drawn although another piece holds it")
        return "held by another piece"
    if rule[0] == "(":
        need(len(quads) == 1 and notes[0].startswith("android#0 0"), "not Android's own picture")
        s, _ = C.rect(quads[0])
        need(C.same(s, r), "Android's region %s for %s" % (s, r))
        return "stays Android"
    path, g, frames, mode, turn = expected(n, rule, tick)
    need(quads, "nothing drawn")
    if min(math.hypot(a, d), math.hypot(b, e)) < 0.05: return "too small to measure"
    parts = None
    for k, fr in enumerate(frames):
        if mode == "time" and k != tick // 2 % len(frames): continue
        want = [(0, 0, 2, 2) if p[8] else p[:4] for p in fr]
        got = [C.rect(q)[0] for q in quads]
        if mode == "tile":
            if all(any(C.near(s[0], v[0]) and C.near(s[1], v[1]) and s[2] <= v[2] + 0.06 and C.near(s[3], v[3]) for v in want) for s in got): parts = fr
        elif len(got) == len(want) and all(C.same(s, v) for s, v in zip(got, want)): parts = fr
    need(parts is not None, "not the rule's frame (%s): %s" % (rule, [C.rect(q)[0] for q in quads][:3]))
    # Every drawn opaque pixel's corners, back through the verified matrix (the log's corners start at the rectangle's own corner).
    sheet = pixels(path or T.native(g)[min(T.native(g))])
    det = a * e - b * d
    xs, ys = [], []
    for q, p in zip(quads, parts * (len(quads) if mode == "tile" else 1)):
        (u0, v0, x0, y0), (u1, v1, x1, y1), (u2, v2, x2, y2) = q[:3]
        m = np.linalg.solve(np.array([[u0, v0, 1], [u1, v1, 1], [u2, v2, 1]]), np.array([[x0, y0], [x1, y1], [x2, y2]]))  # picture pixel -> place
        area = abs(m[0, 0] * m[1, 1] - m[0, 1] * m[1, 0])
        flips = ((p[6] & 1) + (p[6] >> 1 & 1)) % 2  # (the quarter turn keeps the hand)
        need((m[0, 0] * m[1, 1] - m[0, 1] * m[1, 0] < 0) == ((det < 0) != bool(flips)), "mirrored the wrong way")
        sw, sh = C.rect(q)[0][2:]
        full = area if not p[8] else area * sw * sh / (p[2] * p[3])
        if mode == "": need(abs(full - 4 * abs(det)) < 0.05 * max(1, abs(det)), "one i-mode pixel is %.2f for %.2f" % (full, 4 * abs(det)))
        sx, sy, pw, ph = (int(round(v)) for v in C.rect(q)[0])
        on = np.ones((ph, pw), bool) if p[8] else sheet[sy:sy + ph, sx:sx + pw, 3] > 127
        v, u = np.nonzero(on)
        for du in (0, 1):
            for dv in (0, 1):
                c = np.stack([u + sx + du, v + sy + dv, np.ones(len(u))], 1) @ m - (ox, oy)
                xs.append((c[:, 0] * e - c[:, 1] * b) / det), ys.append((c[:, 1] * a - c[:, 0] * d) / det)
    xs, ys = np.concatenate(xs), np.concatenate(ys)
    al = T.android_rgba(n)[r[1]:r[1] + r[3], r[0]:r[0] + r[2], 3]
    box = next(bb for bb in (T.opaque(al > t) for t in (64, 16, 0)) if bb)
    if mode != "tile":
        need(abs((xs.min() + xs.max()) / 2 - (box[0] + box[2]) / 2) < 0.8, "middle at x %.1f, Android's %.1f" % ((xs.min() + xs.max()) / 2, (box[0] + box[2]) / 2))
        at, own = (ys.max(), box[3]) if "@foot" in rule else (ys.min(), box[1]) if "@head" in rule else ((ys.min() + ys.max()) / 2, (box[1] + box[3]) / 2)
        need(abs(at - own) < 0.8, "y %.1f, Android's %.1f" % (at, own))
        if len(parts) == 1 and not parts[0][8]:  # the way it points
            want = math.radians(turn - (90 if parts[0][6] & 4 else 0))
            s = -1 if parts[0][6] & 1 else 1
            vx, vy = s * math.cos(want), s * math.sin(want)
            tx, ty = a * vx + b * vy, d * vx + e * vy
            got = m[0]
            need((got[0] * tx + got[1] * ty) > 0.995 * math.hypot(*got) * math.hypot(tx, ty), "turned the wrong way")
    if mode == "size":
        wide, zoom = xs.max() - xs.min(), math.hypot(a, d)
        sizes = [2 * (max(p[4] + p[2] for p in fr) - min(p[4] for p in fr)) for fr in frames]
        asked = (box[2] - box[0]) * zoom
        near = min(abs(s - asked) for s in sizes)
        need(asked > 1.2 * max(sizes) or abs(wide * zoom - asked) <= near + 3, "not the size nearest to the asked one: %.0f for %.0f" % (wide * zoom, asked))
    # The colours.
    if notes[-1].split()[4] != "0": return "another colour variant"
    for note, p in zip(notes[:-1], parts):
        src, painted, *rest = note.split()
        paint = [float(v) for v in rest[:3]]
        if p[8]: continue
        name, pal = src.split("#")
        if path and path != T.SHIP:
            need(name == os.path.basename(path) and painted == "0", "sheet %s, not %s in the draw's colour" % (src, os.path.basename(path)))
            continue
        want = hue(T.android_rgba(n)[r[1]:r[1] + r[3], r[0]:r[0] + r[2]]) * ask
        top = want.max()
        if top <= 0:  # a black shadow: black in any palette
            need(max(paint) < 0.01, "a black one drawn in colour")
            continue
        files = {0: path} if path else T.native(g)
        dist = {k: np.linalg.norm(want / top - hue(np.concatenate([pixels(v)[q[1]:q[1] + q[3], q[0]:q[0] + q[2]].reshape(-1, 4) for fr in frames for q in fr if not q[8]])))
                for k, v in files.items()}
        best = min(dist.values())
        if abs(best - 0.4) < 0.01: continue  # (a hair's breadth between the two)
        if best < 0.4: need(int(pal) >= 0 and dist[int(pal)] < best + 0.01 and max(abs(v - top) for v in paint) < 0.01, "palette %s, nearest is %.2f away, its own %.2f" % (pal, best, dist.get(int(pal), 9)))
        else: need(pal == "-1" and max(abs(u - v) for u, v in zip(paint, want)) < 0.01, "palette %s for a hue no palette has (%s)" % (pal, np.round(want, 2)))
    return "genuine sheet" if not path or path == T.SHIP else "recoloured sheet"


def main(files, step=1):
    count, bad, k = collections.Counter(), [], 0
    for path in files:
        for line in open(path):
            if " :" not in line or not line.startswith("efcimg2_"): continue
            k += 1
            if k % step: continue
            try: count[judge(line)] += 1
            except Bad as x: bad.append("%s: %s" % (line.split(" :")[0], x))
    for b in bad[:12]: print("  " + b)
    print("check_effect_art: %s; %d wrong" % (", ".join("%d %s" % (v, k) for k, v in sorted(count.items())), len(bad)))
    kinds = ("genuine sheet", "recoloured sheet", "stays Android", "held by another piece")
    return bool(bad) or any(not count[k] for k in kinds) and step == 1


def plan(path):
    P = A.android_pack("btlefc_sp.dat")
    out = ["%d %d -1 0" % (k, i) for k in range(len(P)) for i in range(len(P[k])) if P[k][i]]
    open(path, "w").write("\n".join(out) + "\n")
    print("check_effect_art: %d effects" % len(out))


def played(path):
    seen, android, total = set(), collections.Counter(), 0
    for line in open(path):
        f = line.split()
        if not f[5].startswith("efcimg2_"): continue
        n, r = int(f[5].split("_")[1]), tuple(int(float(v)) for v in f[10:14])
        seen.add(n)
        total += 1
        if (f[-1] == "1") == (n in WHOLE): android[n] += 1
    missing = set(T.used()) - seen
    print("check_effect_art: %d draws of %d pictures; wrong loader answer: %s; never shown: %s" % (total, len(seen), dict(android) or "none", sorted(missing) or "none"))
    return bool(missing) or bool(android)


if __name__ == "__main__":
    a = sys.argv[1:]
    if a[:1] == ["--requests"]: requests(a[1])
    elif a[:1] == ["--plan"]: plan(a[1])
    elif a[:1] == ["--played"]: sys.exit(played(a[1]))
    elif a[:1] == ["--live"]: sys.exit(main(a[2:], int(a[1])))
    elif a: sys.exit(main(a))
    else: sys.exit(__doc__)
