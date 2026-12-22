#!/usr/bin/env python3
"""Judges `ffd --field-probe OUT` (every field anime whose sheet has i-mode's own layout, tick by tick) from the two games' files, not from
imode_field_table.inc: the drawing Android's frame walk is at, i-mode's parts of it (sheet cell, place, flip, alpha), one i-mode pixel
2 x 2, and that each i-mode drawing gets its share of Android's time. Poses: fldchr<k>_<p>_1 pixel for pixel in fldchr<k>_<p>.

usage: check_field_art.py PROBE.txt | --poses | --sheet OUT.png"""
import collections, functools, glob, os, re, struct, sys
from PIL import Image

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import imode_anime as A  # noqa: E402
import field_table as F  # noqa: E402  (the rules only: SHEETS, OTHER, MOVED, GREY, POSES; and the readers of both files)
from check_battle_art import decode, names  # noqa: E402


class Bad(Exception):
    pass


def need(ok, why):
    if not ok: raise Bad(why)


def android_frame(frames, loops, t):
    """MtxAnmData::Draw's walk @ 0x368e48"""
    for a, b, until in loops:
        if t < a: break
        if b > a and not (until >= 1 and t > until): t = (t - a) % (b - a) + a
    for i, (d, _) in enumerate(frames[:-1]):
        t -= d
        if t < 0: return i
    return len(frames) - 1


def corners(p, cells, move, grey):
    """i-mode's part -> its four corners as (sheet x, sheet y, x, y) sets, x2"""
    c, x, y, flip, alpha = p
    cx, cy, cw, ch = cells[c]
    out = set()
    for dx in (0, 1):
        for dy in (0, 1):  # the sheet's corner, then mirror, upside down, a quarter turn to the left
            u, v = (1 - dx if flip & 1 else dx), (1 - dy if flip & 2 else dy)
            px, py = (v * ch, cw - u * cw) if flip & 4 else (u * cw, v * ch)
            out.add((cx + dx * cw, cy + dy * ch + grey, 2 * (x + move[0] + px), 2 * (y + move[1] + py)))
    return out, alpha


@functools.lru_cache(None)
def row(image, block, anime):
    ib = F.SHEETS[image][3][block]
    n = F.OTHER.get((image, block, anime), (anime,))[0]
    if image in (151, 163) and anime == 0 or image == 200 and anime == 0: return None
    return F.imode_block(ib)[0], F.imode_block(ib)[1][n][0]


def judge(name, source, block, anime, ticks):
    """ticks: {tick: quads}"""
    image, palette = map(int, re.findall(r"\d+", name)[:2])
    _, sw, sh, _ = F.SHEETS[image]
    src = palette if (image, palette) not in F.RECOLOUR else F.RECOLOUR[image, palette]
    files = ["z11_%03d%s.png" % (image, "_pal%d" % src if src else ""), "%03d_%02d.png" % (image, src)]
    real = glob.glob(os.path.join(ROOT, "assets/imode/*/sp/field_sprites", files[0]))
    need(source == files[0 if real else 1], "drawn from %s%s" % (source, ", i-mode has its own" if real else ""))
    acells, animes = F.android_block(block)
    frames, loops = animes[anime]
    r = row(image, block, anime)
    grey = sh if (image, block, anime) in F.GREY else 0
    if r is None:
        need(not any(ticks.values()), "something is drawn where both games draw nothing")
        return
    cells, iframes = r
    shown = []
    for t in sorted(ticks):
        quads = ticks[t]
        hits = []
        for k, (_, parts) in enumerate(iframes):
            parts = [p for p in parts if cells[p[0]][0] < sw and cells[p[0]][1] < sh]
            if len(parts) != len(quads): continue
            move = None
            ok = True
            for p, (q, alpha) in zip(parts, quads):
                want, a = corners(p, cells, (0, 0), grey)
                got = {tuple(round(v, 2) for v in c) for c in q}
                d = {(g[2] - w[2], g[3] - w[3]) for g in got for w in want if g[:2] == w[:2]}
                if abs(alpha - a / 255) > 0.01 or len(d) != 1 or {g[:2] for g in got} != {w[:2] for w in want} or move not in (None, *d): ok = False; break
                move = next(iter(d))
            if ok and (move in (None, (0.0, 0.0)) or (image, block, anime) in F.MOVED): hits.append((k, move))
        need(hits, "tick %d: no drawing of i-mode's anime" % t)
        a = android_frame(frames, loops, t)
        if len(iframes) == len([0 for i in range(len(frames)) if i in {android_frame(frames, loops, x) for x in range(64)}]):
            need(a in [k for k, _ in hits], "tick %d: i-mode's drawing %s at Android's %d" % (t, hits, a))
        if (image, block, anime) in F.MOVED:  # the middle over the whole anime
            m = hits[0][1]
            i, b = F.union(iframes, cells, 2), F.union(frames, acells, 1)
            need(all(abs((i[k] + i[k + 2]) / 2 + m[k] - (b[k] + b[k + 2]) / 2) <= 2 for k in (0, 1)), "its middle is off by %s" % (m,))
        shown.append([k for k, _ in hits])
    # every drawing has its turn, in order
    last = 0
    seen = set()
    for hits in shown:
        now = [k for k in hits if k >= last] or [0] * (0 in hits)
        need(now or min(hits) < last, "out of order: %s after %d" % (hits, last))
        last = now[0] if now else min(hits)
        seen |= set(hits)
    need(len(seen) == len(iframes), "i-mode's drawings %s never shown" % sorted(set(range(len(iframes))) - seen))


def poses():
    n = 0
    for f in names(r"fldchr\d+_\d+_1\.dat"):
        m = re.fullmatch(r"fldchr(\d+)_(\d+)_1\.dat", f)
        a, b = decode(A.android_obb().read(f)), decode(A.android_obb().read("fldchr%s_%s.dat" % m.groups()))
        kind = "job" if b.size[0] == 500 else "wolf" if m[1] == "141" else "lute" if m[1] == "26" else "walk"
        if b.size[0] < 250: continue  # (179, the ball: nobody looks like it)
        for i in range(5):
            c = a.crop((50 * i, 0, 50 * i + 50, 48))
            if c.getchannel("A").getbbox() is None:
                need(i >= len(F.POSES[kind]), "%s: picture %d is empty" % (f, i))
                continue
            col, r = F.POSES[kind][i]
            d = b.crop((50 * col, 50 * r, 50 * col + 50, 50 * r + 48))
            pa, pd = c.load(), d.load()
            off = sum(1 for y in range(48) for x in range(50) if (pa[x, y] != pd[x, y]) and (pa[x, y][3] or pd[x, y][3]))
            need(off < 40, "%s picture %d is not cell %d, %d (%d pixels differ)" % (f, i, col, r, off))
            n += 1
    return n


def sheet(out):
    """Contact sheet: each row's drawings, i-mode's above Android's"""
    from PIL import ImageDraw
    rows, B = [], A.android_obb()
    for image, (pals, sw, sh, blocks) in F.SHEETS.items():
        p = (pals or (0,))[0]
        src = F.RECOLOUR.get((image, p), p)
        f = glob.glob(os.path.join(ROOT, "assets/imode/*/sp/field_sprites/z11_%03d%s.png" % (image, "_pal%d" % src if src else ""))) or glob.glob(os.path.join(ROOT, "assets/imode_extract/sprites/characters/*/%03d_%02d.png" % (image, src)))
        im = next(i for i in (Image.open(x).convert("RGBA") for x in f) if i.size == (sw, sh))
        an = decode(B.read("fldchr%d_%d.dat" % (image, p)))
        for r in F.build():
            if r[0] != image or not any(ps for _, ps in r[8]) or image in (86, 141, 164) and r[2] not in (2, 3, 5, 6): continue
            rows.append((image, p, r, im, an, sh))
    W, H = 1600, 130
    per = 12
    pic = Image.new("RGB", (W, 2 * H * len(rows)), (96, 112, 104))
    d = ImageDraw.Draw(pic)
    for n, (image, p, r, im, an, sh) in enumerate(rows):
        y = 2 * H * n
        d.text((2, y + 2), "fldchr%d_%d block %d anime %d" % (image, p, r[1], r[2]), fill="white")
        for k, (_, ps) in enumerate(r[8][:per]):
            for sx, sy, w, h, px, py, flip, al in ps:
                q = im.crop((sx, sy % sh, sx + w, sy % sh + h))
                if sy >= sh: q = Image.merge("RGBA", (*[q.convert("L")] * 3, q.getchannel("A")))
                if flip & 1: q = q.transpose(Image.FLIP_LEFT_RIGHT)
                if flip & 2: q = q.transpose(Image.FLIP_TOP_BOTTOM)
                if flip & 4: q = q.transpose(Image.ROTATE_90)
                q = q.resize((2 * q.width, 2 * q.height), Image.NEAREST)
                pic.paste(q, (70 + 130 * k + 2 * px, y + 96 + 2 * py), q)
        cells, animes = F.android_block(r[1])
        for k, (_, ps) in enumerate(animes[r[2]][0][:per]):
            for c in ps:
                x0, y0, w, h = cells[c[0]]
                q = an.crop((x0, y0, x0 + w, y0 + h))
                if c[5] & 1: q = q.transpose(Image.FLIP_LEFT_RIGHT)
                if c[5] & 2: q = q.transpose(Image.FLIP_TOP_BOTTOM)
                if c[5] & 4: q = q.transpose(Image.ROTATE_90)
                pic.paste(q, (70 + 130 * k + c[1], y + H + 96 + c[2]), q)
        d.line((0, y, W, y), fill="black")
    pic.save(out)
    print(out, pic.size)


def main(path):
    rows, bad = collections.defaultdict(dict), []
    for line in open(path):
        head, tail = line.split(" :", 1)
        name, source, block, anime, tick = head.split()
        quads = []
        for q in tail.split(";"):
            v = q.split()
            if v: quads.append(([tuple(map(float, c.split(","))) for c in v[:4]], float(v[4])))
        rows[name, source, int(block), int(anime)][int(tick)] = quads
    for (name, source, block, anime), ticks in rows.items():
        try: judge(name, source, block, anime, ticks)
        except Bad as e: bad.append("%s block %d anime %d: %s" % (name, block, anime, e))
    try: n = poses()
    except Bad as e: n, _ = 0, bad.append(str(e))
    for b in bad[:12]: print("  " + b)
    print("check_field_art: %d animes of %d pictures, %d ticks, %d poses; %d wrong" % (len(rows), len({k[0] for k in rows}), sum(map(len, rows.values())), n, len(bad)))
    return bool(bad) or len({k[0].split("_")[0] for k in rows}) != len(F.SHEETS)


if __name__ == "__main__":
    if sys.argv[1] == "--sheet": sheet(sys.argv[2])
    else: sys.exit(main(sys.argv[1]))
