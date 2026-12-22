#!/usr/bin/env python3
"""The last of the map tiles that did not fit their neighbours (Milestone 133, the sweep of every map; PHASE2.md P7 "LEFT"). Works on top of recolour.py's sheets.

GROUND   A chip with a tree, a path or a wall on it holds the plain ground's drawing too, pixel for pixel, but the recoloured chips had it in slightly other colours: a
         square round every trunk. Where most pixels of a colour lie on one colour of the plain ground beside the chip (the chip its neighbours on the maps are), the colour
         becomes that one; where that finds nothing, the pixels that are the plain ground's on Android are ours' too. Shadows stay (Android's picture has them darker). Only recoloured
         chips and stand-ins change, never a tile of i-mode's own, and only where the colour steps to the neighbours do not grow.
AGAIN    75_2 drawn from i-mode's trees after all (by eye: the measure liked the flat old ones). 27_0's water, grass and shore from 25_1, all in the sheet's one colour table.
BROWN    The grass at the mountains' feet (9_1, 40_0): i-mode's tile is brown there because its forest was; the same drawing in the green of the sheet beside it.
VOID     61_1, 61_3: the dark beyond the cliffs was black between coloured pieces. One colour, Android's.
PICTURE  62_0 (the old map) and 53_0's table: pieces of other tiles lay in one whole picture: all of it is a stand-in from Android's now.
ON MAPS  Rows for one map only (chip_table.py): 3:500 / 3:505, whose shore i-mode paints with its world map's tiles, and 0:2900's path.
24_0:33  i-mode's own ledge (its maps have none in those places, so the proof had chosen plain grass); 26_0 and 58_0 get it recoloured.

usage (repository's root): ground.py LIVE        LIVE = ffd --dump-chip-atlases of the game before (Milestone 132: git's chip_table.txt and chip_redone.txt, kept beside the
                                                 pictures in round7/redone_m131). Writes round7/redone, chip_redone.txt, chip_table.txt and the .inc; then recolour.py --install"""
import collections, os, shutil, sys
sys.path[:0] = [os.path.dirname(os.path.abspath(__file__))]
import recolour as R, numpy as np, chip_table as ct, chip_proof as cp
import pixelate as P  # noqa: E402
from PIL import Image, PngImagePlugin
BEFORE = 'build/scratch/ch2/round7/redone_m131'
SETS = 'imode_extract/tilesets/mobile/'
SEA, GROVE = '3_500+3_505', '0_2900'
# 27_0 on the wreck's maps: the tile of i-mode's world map (entry000_pal1) its pictures show there; the chips the ship hides there: the same thing's other cells
SHORE = {0: 1, 15: 1, 16: 185, 28: 211, 31: 204, 32: 140, 44: 198, 48: 140, 51: 185, 54: 195, 76: 140, 89: 182, 92: 211, 121: 198, 124: 198, 218: 140}  # (the first of three frames; the ground has one)
DARK, SHARE = 9, .7
SURE = {((63, 1), 94), ((63, 1), 95)}  # (by eye: the green trees' feet in 12:1612)
half = lambda a: a.astype(float).reshape(16, 2, 16, 2, -1).mean((1, 3))
lum = lambda a: a[..., :3].astype(float) @ R.LUM


def text(f): return ''.join(open(f).read().split()) if os.path.exists(f) else '0' * 256


class Work:
    def __init__(self, live):
        self.D, self.E = R.Data(live), ct.Steps(R.AND, live, R.MAPS); self.new = collections.defaultdict(dict); self.shown = R.shown(self.D); self.nb = collections.defaultdict(collections.Counter)
        for (s, c, t, e, _), n in self.E.pairs.items():
            s, t = R.sheet(ct.base(s)), R.sheet(ct.base(t)); self.nb[s, c][t, e] += n; self.nb[t, e][s, c] += n

    def tile(self, s, c): return self.new[s].get(c, self.D.live(s)[c])

    def real(self, s, c):
        """the chip shows a tile of i-mode's own as it is"""
        if c in self.new[s]: return False
        r = self.D.rows.get((s, c))
        if r is None: return text(f'assets/imode_chips/{R.name(s)}.txt')[c] in '123' or c in self.shown.get(s, ())
        return r[0].startswith('imode_extract') or text('assets/' + r[0][:-3] + 'txt')[r[1] % 256] in '123' or c in self.shown.get(s, ())

    def plain(self, q):
        """the chip as a plain ground: whole, even, beside itself on the maps"""
        s, c = q
        if s[0] < 0 or c >= len(self.D.live(s)): return None
        t, a = self.tile(s, c), self.D.android(s)[c]
        if not (t[..., 3] > 0).all() or not (a[..., 3] > 127).all() or self.nb[q][q] < 4 or lum(a).reshape(4, 8, 4, 8).mean((1, 3)).std() > 5: return None
        return t if 4 <= len(np.unique(t.reshape(-1, 4), axis=0)) <= 16 else None


def table(pairs, share):
    """colour -> the colour that lies on most of its pixels, over pairs of tiles"""
    n = collections.defaultdict(collections.Counter)
    for x, y in pairs:
        for p, q in zip(x[..., :3][x[..., 3] > 0].tolist(), y[..., :3][x[..., 3] > 0].tolist()): n[tuple(p)][tuple(q)] += 1
    return {p: v.most_common(1)[0][0] for p, v in n.items() if v.most_common(1)[0][1] >= share * sum(v.values()) and sum(v.values()) >= 3}


def through(x, t, near=0):
    """the tile's colours through a table; near: a colour without an entry takes the change of the nearest one within this distance"""
    y = x.copy()
    for q in np.unique(x[x[..., 3] > 0][:, :3], axis=0):
        k = tuple(q.tolist()); v = t.get(k)
        if v is None and near and t:
            p = min(t, key=lambda p: np.abs(np.array(p) - q).sum())
            if np.abs(np.array(p) - q).sum() <= near: v = np.clip(q + np.array(t[p], int) - np.array(p), 0, 255)
        if v is not None: y[(x[..., :3] == q).all(-1) & (x[..., 3] > 0), :3] = v
    return y


def again(W):
    D, E = W.D, W.E; s = (75, 2); src, main = R.Twins(D).source(s, False)
    E.own(R.name(s), {c: D.live(p)[k] for c, (p, k, _) in src.items() if p == main}); old, best, _ = R.fit(D, E, s, src, 0, 8); E.owns.pop(R.name(s)); E.E.pop(R.name(s), None)
    R.tell(D, s, old, best, True); W.new[s].update({c: x for c, x in best[4].items() if D.use[s, c] and src[c][0][0] in (13, 24, 63) and c not in (156, 159, 222, 223, 238, 239)})  # (28_0 has other shrubs; the crowns' edges are dark bars in this drawing)
    W.src = {c: src[c] for c in W.new[s]}
    # 27_0: the table its chips from 25_1 were drawn with
    s, d = (27, 0), (25, 1); line = next(l for l in open(BEFORE + '/chip_redone.txt') if l.startswith('mc27_0 ')); cs = [int(c.split('=')[0]) for c in line.split()[3].split(':')[1].split(',')]
    t = table([(D.live(d)[c], D.live(s)[c]) for c in cs], .4); g = table([(D.live((24, 1))[36], D.live((26, 0))[36])], .6); t.update(g); print('its grass:', g)  # (the grass: the same drawing as the sheet beside it)
    A = lambda q, c: half(D.android(q)[c])
    for c in cs: W.new[s][c] = through(D.live(d)[c], t, 60)
    for c in (28, 29, 30, 32, 33, 34, 38, 39, 40, 41, 42, 43, 44, 45, 46, 54, 55, 56, 76, 77, 78, 92, 93, 94):
        x = D.live(d)[c]
        if D.genuine(d, c) and (x[..., 3] > 0).any() and np.corrcoef(lum(A(d, c)).ravel(), lum(A(s, c)).ravel())[0, 1] > .8: W.new[s][c] = through(x, t, 60)
    for c in (*range(83, 92), 108, 109, 110, 124, 125, 126): W.new[s][c] = through(D.live(d)[c], t, 60)
    W.new[s][15] = D.live((26, 0))[36]  # (Android: the same tile)
    for c in (218, 219, 220): W.new[s][c] = W.new[s][76 + c - 218]
    print('27_0 from 25_1:', len(t), 'colours;', sorted(W.new[s]))


def brown(W):
    D = W.D; done = 0
    for s, f, g in (((9, 1), 'Chapter_3/entry009_pal1.png', (24, 0)), ((40, 0), 'Chapter_5/entry040_pal0.png', (13, 1))):
        T = cp.tileset(SETS + f); t = table([(T[c], D.live(g)[36]) for c in (173, 190, 191, 206)], .5); t = {k: v for k, v in t.items() if max(k) - min(k) <= 10 and k[0] >= k[2]}  # (the browns; the rock is bluish)
        for c in (170, 171, 172, 173, 174, 175, 186, 187, 188, 189, 190, 191, 206, 207):
            if D.use[s, c] and (T[c][..., 3] > 0).any(): W.new[s][c] = through(T[c], t); done += 1
    x = D.live((13, 1))[36].copy(); b = D.live((13, 1))[195]; m = b[..., 3] > 0; x[m] = b[m]; W.new[13, 1][197] = x  # (5:400's shrub on grass, brown too: i-mode's own shrub on its own grass)
    print('brown ground:', done, 'chips', t)


def picture(W):
    D = W.D
    for s in ((61, 1), (61, 3)): x = D.live(s)[255].copy(); x[..., :3] = np.round(half(D.android(s)[255])[..., :3].mean((0, 1))); W.new[s][255] = x
    s = (62, 0); a = np.array(Image.open(f'{R.AND}/mc62_0.dat.png').convert('RGBA')); h = P.half(a, n=48)  # (one palette for the whole picture)
    for c in range(len(D.android(s))):
        x = h[c // 16 * 16:c // 16 * 16 + 16, c % 16 * 16:c % 16 * 16 + 16]
        if D.use[s, c] and x.any(): W.new[s][c] = x
    s = (53, 0); used = {int(v) & 255 for k in ((7, 350), (7, 399)) for L in D.maps[k]['L'] for v in L[(L > 0) & (L < 256)]}
    for c in used:
        a = half(D.android(s)[c]); n = np.abs(a[..., :3] - D.live(s)[c][..., :3]).mean()
        if n > 5: x = np.zeros((16, 16, 4), np.uint8); x[..., :3] = np.round(a[..., :3]); x[..., 3] = 255; W.new[s][c] = x; print('53_0:', c, round(float(n), 1), end=' ')
    print('| 62_0:', len(W.new[62, 0]), 'chips')


def ledge(W):
    D = W.D; T = cp.tileset(SETS + 'Chapter_3/entry024_pal0.png')[33]
    for s in ((26, 0), (58, 0)):
        t = table([(D.live((24, 0))[c], D.live(s)[c]) for c in (30, 32, 34, 35, 36, 37, 38)], .5); W.new[s][33] = through(T, t, 60)
    # 38_1:140, the grass in the shadow at a wall's foot (7:510, 7:511): the ground's own pixels, as much darker as Android's
    a, g, x = half(D.android((38, 1))[140]), half(D.android((24, 0))[36]), D.live((38, 1))[140].copy(); m = (a[..., 1] > a[..., 2] + 8) & (x[..., 1] > x[..., 2].astype(int) + 8)
    x[m, :3] = np.round(D.live((24, 0))[36][m][:, :3] * (a[m][:, :3].mean(0) / g[..., :3].mean((0, 1)))); W.new[38, 1][140] = x


def ground(W):
    D, E = W.D, W.E; n = cells = worse = 0
    for s, l in W.new.items(): E.keep(R.name(s), l)
    for s in sorted({q[0] for q in W.nb if q[0][0] >= 0}):
        k = R.name(s); got = {}
        if s in ((62, 0), (53, 0)): continue
        for c in range(min(256, len(D.live(s)))):
            if not D.use[s, c] or W.real(s, c): continue
            t = W.tile(s, c); best, op = None, t[..., 3] > 0; a = half(D.android(s)[c])
            for q, m in W.nb[s, c].most_common(12):
                g = W.plain(q) if q != (s, c) else None
                if g is None: continue
                d = np.abs(a[..., :3] - half(D.android(q[0])[q[1]])[..., :3]).mean(-1); near = d < DARK; at = table([(t, g)], SHARE)
                at = {p: v for p, v in at.items() if near[(t[..., :3] == p).all(-1) & op].mean() >= .25}
                same = op & (d < 4) & (a[..., 3] > 250)
                if same.any() and np.abs(t[same][:, :3].astype(float) - g[same][:, :3]).mean() > 20: same[:] = False  # (another drawing)
                px = sum(int(((t[..., :3] == p).all(-1) & op).sum()) for p in at); whole = len(set(at.values())) >= 4 and px >= 50
                if not whole and same.sum() < 50: continue
                x = through(t, at) if whole else t.copy(); v = m ** .5 * max(px, same.sum())
                if not whole: x[same, :3] = g[same][:, :3]  # (else the drawing stays whole: a crack in the paving)
                if best is None or v > best[0]: best = v, x
            if best and np.abs(best[1][..., :3].astype(float) - t[..., :3]).sum() / 3 > 60: got[c] = best[1]
        for (b, c), f in ct.animated().items():  # animated chips with all their frames or not at all
            fr = [x for x in range(c, c + f) if x < len(D.live(s))]
            if b == s[0] and f > 1 and any(x in got for x in fr) and not all(x in got for x in fr):
                if ct.flicker(np.stack([got.get(x, W.tile(s, x)) for x in fr])) > ct.flicker(np.stack([W.tile(s, x) for x in fr])) + 2: [got.pop(x, None) for x in fr]
        if not got: continue
        base = np.stack([W.tile(s, c) for c in range(len(D.live(s)))]); big = lambda z: z.repeat(2, 1).repeat(2, 2); was = E.sheet(k, big(base)); z = base.copy()
        for c, x in got.items(): z[c] = x
        now = E.sheet(k, big(z))
        for c in [c for c in got if (s, c) not in SURE and now.get(c, 0) > was.get(c, 0) + .3]: got.pop(c); worse += 1
        W.new[s].update(got); E.keep(k, got); n += len(got); cells += sum(D.use[s, c] for c in got)
        print(f'{k}:{len(got)}', end=' ')
    print('\nground:', n, 'chips,', cells, 'cells;', worse, 'left as they were (no better)')


def write(W):
    D = W.D; shutil.copytree(BEFORE, R.OUT, dirs_exist_ok=True); lines = open(BEFORE + '/chip_redone.txt').readlines(); note = {l.split()[0]: l.rstrip('\n') for l in lines if l[0] != '#'}
    files = {R.name(s): l for s, l in W.new.items() if l}
    t = table([(D.live((13, 1))[36], D.live((2, 1))[97]), (D.live((13, 1))[12], D.live((2, 1))[97])], .5); t = {p: v for p, v in t.items() if p[1] >= p[0]}  # (the greens; the path's browns stay)
    files['mc13_1@' + GROVE] = {c: through(D.live((13, 1))[c], t) for c in sorted({int(v) & 255 for L in D.maps[0, 2900]['L'] for v in L[(L > 255) & (L < 512)]})}
    for k, l in sorted(files.items()):
        p = f'{R.OUT}/{k}'; a = np.zeros((256, 256, 4), np.uint8); mask = list('0' * 256); info = PngImagePlugin.PngInfo(); own = k in ('mc62_0', 'mc53_0')
        lab = ('ffd-standin', 'made from') if own else ('ffd-recreation', "i-mode's drawing in the colours of"); lab = lab[0], f"{lab[1]} Android's {ct.base(k)} (tools/imode_art/chip_search/ground.py)"
        if k in note: im = Image.open(p + '.png'); a = np.array(im.convert('RGBA')); mask = list(open(p + '.txt').read()); lab = 'ffd-recreation', im.info['ffd-recreation'] + '; ground.py'
        for c, x in l.items(): y, z = divmod(c, 16); a[y * 16:y * 16 + 16, z * 16:z * 16 + 16] = x; mask[c] = '8' if own else '5'
        info.add_text(*lab); Image.fromarray(a).save(p + '.png', pnginfo=info); open(p + '.txt', 'w').write(''.join(mask))
        if k == 'mc75_2':  # (the drawing behind it, for chip_table.py's second reference)
            by = collections.defaultdict(list); [by[q].append(f'{c}={j}') for c, (q, j, _) in sorted(W.src.items())]; note[k] = 'mc75_2 - @ ' + ' '.join(f'{R.name(q)[2:]}:' + ','.join(by[q]) for q in sorted(by, key=lambda q: -len(by[q])))
        w = note.get(k, k + ' -').split(); w[1] = R.sha(p + '.png'); note[k] = ' '.join(w + ['g:' + ','.join(map(str, sorted(l)))])
    open(ct.REDONE, 'w').write(''.join(l for l in lines if l[0] == '#') + '# g: the chips Milestone 133 changed on top (chip_search/ground.py)\n' + ''.join(note[k] + '\n' for k in sorted(note, key=ct.key)))
    rows = {(R.name(s), c): v for (s, c), v in D.rows.items() if c not in W.new.get(s, ())}; rows['mc24_0', 33] = SETS + 'Chapter_3/entry024_pal0.png', 33
    rows.update({('mc27_0@' + SEA, c + j): (SETS + 'Chapter_1/entry000_pal1.png', x + j * (x > 1)) for c, x in SHORE.items() for j in range(1 if c == 15 else 3)})
    ct.save(rows, [f'{k} * {R.REL}{k}.png\n' for k in sorted(note, key=ct.key)])
    print(len(files), 'sheets changed;', len(D.rows), '->', len(rows), 'rows and', len(note), 'sheet lines')


def main(live):
    for f in (ct.TXT, ct.REDONE):  # (the tables of Milestone 132)
        if not os.path.exists(f'{BEFORE}/{os.path.basename(f)}'): shutil.copy(f, BEFORE)
        shutil.copy(f'{BEFORE}/{os.path.basename(f)}', f)
    out, R.OUT = R.OUT, BEFORE; R.install(); R.OUT = out  # (and its pictures: the masks in assets/ say which chips a sheet draws)
    W = Work(live); again(W); brown(W); picture(W); ledge(W); ground(W); write(W)


if __name__ == '__main__': main(sys.argv[1]) if len(sys.argv) == 2 else sys.exit(__doc__)
